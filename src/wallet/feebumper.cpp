// Copyright (c) 2017-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "wallet/feebumper.h"

#include "consensus/tx_verify.h"
#include "evo/deterministicmns.h"
#include "main.h"
#include "net.h"
#include "policy/policy.h"
#include "policy/rbf.h"
#include "policy/truc_policy.h"
#include "script/sign.h"
#include "script/standard.h"
#include "tinyformat.h"
#include "txmempool.h"
#include "util.h"
#include "utilmoneystr.h"
#include "wallet/wallet.h"
#include "wallet/walletdb.h"

#include <algorithm>
#include <set>

namespace feebumper {

namespace {

bool FindSpentOutput(const CWallet& wallet, const COutPoint& prevout, CTxOut& outRet)
{
    auto it = wallet.mapWallet.find(prevout.hash);
    if (it != wallet.mapWallet.end() && prevout.n < it->second.vout.size()) {
        outRet = it->second.vout[prevout.n];
        return true;
    }
    if (pcoinsTip) {
        LOCK(mempool.cs);
        CCoinsViewMemPool viewMemPool(pcoinsTip, mempool);
        CCoinsViewCache view(&viewMemPool);
        const Coin& coin = view.AccessCoin(prevout);
        if (!coin.IsSpent()) {
            outRet = coin.out;
            return true;
        }
    }
    return false;
}

int64_t EstimateSignedVSize(const CWallet& wallet, const CMutableTransaction& cand, const std::vector<CTxOut>& spentOuts)
{
    CMutableTransaction dummy = cand;
    for (size_t i = 0; i < dummy.vin.size(); ++i) {
        dummy.vin[i].scriptSig.clear();
        dummy.vin[i].scriptWitness.SetNull();
        SignatureData sigdata;
        if (ProduceSignature(DummySignatureCreator(&wallet), spentOuts[i].scriptPubKey, sigdata)) {
            UpdateTransaction(dummy, static_cast<unsigned int>(i), sigdata);
        }
    }
    const CTransaction txConst(dummy);
    return GetVirtualTransactionSize(txConst, 0);
}

} // namespace

Result CreateRateBumpTransaction(CWallet& wallet,
                                 const uint256& txid,
                                 const BumpFeeOptions& options,
                                 std::vector<std::string>& errors,
                                 CAmount& oldFee,
                                 CAmount& newFee,
                                 CMutableTransaction& mtx)
{
    errors.clear();
    oldFee = 0;
    newFee = 0;

    LOCK2(cs_main, wallet.cs_wallet);

    auto itWtx = wallet.mapWallet.find(txid);
    if (itWtx == wallet.mapWallet.end()) {
        errors.push_back("Invalid or non-wallet transaction id");
        return Result::INVALID_ADDRESS_OR_KEY;
    }

    const CWalletTx& wtx = itWtx->second;
    if (wtx.IsCoinBase() || wtx.IsCoinStake() || IsZeroCoinPoWTransaction(wtx)) {
        errors.push_back("Transaction type cannot be fee-bumped");
        return Result::INVALID_REQUEST;
    }
    auto itSp = wtx.mapValue.find("silent_payment");
    if (itSp != wtx.mapValue.end() && itSp->second == "1") {
        errors.push_back("Silent Payment transactions cannot be fee-bumped (outputs are input-dependent)");
        return Result::INVALID_REQUEST;
    }

    {
        std::vector<unsigned char> payload;
        bool fMalformed = false;
        if (dip3::ExtractProTxPayload(wtx, payload, fMalformed) != dip3::PROTX_NONE || fMalformed) {
            errors.push_back("Special deterministic masternode transactions cannot be fee-bumped");
            return Result::INVALID_REQUEST;
        }
    }

    for (const CTxOut& out : wtx.vout) {
        CPubKey regPk;
        int64_t regLock = 0;
        CKeyID regKid;
        if (MatchCoinLockRegistration(out.scriptPubKey, regPk, regLock, regKid)) {
            errors.push_back("Coin-Lock registration transactions cannot be fee-bumped");
            return Result::INVALID_REQUEST;
        }
    }

    if (wtx.GetDepthInMainChain() != 0) {
        errors.push_back("Transaction has been mined, or is conflicted with a mined transaction");
        return Result::WALLET_ERROR;
    }

    if (wtx.isAbandoned()) {
        errors.push_back("Transaction is abandoned");
        return Result::INVALID_REQUEST;
    }

    int64_t oldVSize = 0;
    {
        LOCK(mempool.cs);
        auto itMempool = mempool.mapTx.find(txid);
        if (!wtx.InMempool() || itMempool == mempool.mapTx.end()) {
            errors.push_back("Transaction is not in mempool");
            return Result::WALLET_ERROR;
        }
        const bool fFullRBF = GetBoolArg("-mempoolfullrbf", DEFAULT_MEMPOOL_FULL_RBF);
        if (!IsReplaceableByPolicy(wtx, mempool, fFullRBF)) {
            errors.push_back("Transaction is not BIP 125 replaceable");
            return Result::INVALID_REQUEST;
        }
        if (itMempool->GetCountWithDescendants() > 1) {
            errors.push_back("Transaction has descendants in the mempool");
            return Result::MISC_ERROR;
        }
        oldFee = itMempool->GetFee();
        oldVSize = static_cast<int64_t>(itMempool->GetTxSize());
    }

    if (oldVSize <= 0) {
        errors.push_back("Unable to determine original transaction virtual size");
        return Result::MISC_ERROR;
    }

    std::vector<CTxOut> origSpentOuts;
    origSpentOuts.reserve(wtx.vin.size());
    std::set<COutPoint> usedOutpoints;
    for (const CTxIn& txin : wtx.vin) {
        if (wallet.IsMine(txin) != ISMINE_SPENDABLE) {
            errors.push_back("Transaction contains inputs that don't belong to this wallet");
            return Result::WALLET_ERROR;
        }
        CTxOut prevOut;
        if (!FindSpentOutput(wallet, txin.prevout, prevOut)) {
            errors.push_back("Unable to find spent output for wallet input");
            return Result::WALLET_ERROR;
        }
        origSpentOuts.push_back(prevOut);
        usedOutpoints.insert(txin.prevout);
    }

    int changeIndex = -1;
    for (size_t i = 0; i < wtx.vout.size(); ++i) {
        if (wallet.IsChange(wtx.vout[i])) {
            changeIndex = static_cast<int>(i);
            break;
        }
    }

    CMutableTransaction cand(wtx);
    for (size_t i = 0; i < cand.vin.size(); ++i) {
        cand.vin[i].scriptSig.clear();
        cand.vin[i].scriptWitness.SetNull();
        if ((cand.vin[i].nSequence & CTxIn::SEQUENCE_LOCKTIME_DISABLE_FLAG) == 0) {
            // Preserve BIP-68 relative locktime (< MAX_BIP125_RBF_SEQUENCE already signals RBF).
            if (!options.replaceable) {
                errors.push_back("Cannot mark BIP-68 relative-locktime transaction non-replaceable");
                return Result::INVALID_PARAMETER;
            }
        } else {
            cand.vin[i].nSequence = options.replaceable ? MAX_BIP125_RBF_SEQUENCE : (CTxIn::SEQUENCE_FINAL - 1);
        }
    }

    const CFeeRate oldFeeRate(oldFee, static_cast<size_t>(oldVSize));
    const CFeeRate minFloor = std::max(CWallet::minTxFee, ::minRelayTxFee);
    CFeeRate targetFeeRate(0);
    if (options.feeRate.GetFeePerK() > 0) {
        targetFeeRate = options.feeRate;
    } else {
        const int maxTarget = static_cast<int>(LONG_BLOCK_PERIODS * LONG_SCALE);
        const int targetBlocks = options.confTarget > 0 ? options.confTarget : static_cast<int>(nTxConfirmTarget);
        if (targetBlocks < 1 || targetBlocks > maxTarget) {
            errors.push_back(strprintf("Invalid conf_target, must be between 1 and %d", maxTarget));
            return Result::INVALID_PARAMETER;
        }
        CFeeRate estRate = mempool.estimateSmartFee(targetBlocks, nullptr, options.estimateConservative);
        const CFeeRate minBumpRate(oldFeeRate.GetFeePerK() + std::max<CAmount>(::incrementalRelayFee.GetFeePerK(), 1000));
        targetFeeRate = std::max({estRate, minFloor, minBumpRate});
    }

    if (targetFeeRate < minFloor) {
        errors.push_back(strprintf("Fee rate (%s/kB) is below minimum relay fee (%s/kB)",
                                   FormatMoney(targetFeeRate.GetFeePerK()), FormatMoney(minFloor.GetFeePerK())));
        return Result::INVALID_PARAMETER;
    }

    auto computeDesiredFee = [&](int64_t vsize, CAmount& reqMinFeeOut, CAmount& desiredFeeOut) -> bool {
        reqMinFeeOut = oldFee + ::incrementalRelayFee.GetFee(vsize);
        const CAmount byRate = targetFeeRate.GetFee(vsize);
        if (options.feeRate.GetFeePerK() > 0) {
            if (CFeeRate(byRate, static_cast<size_t>(vsize)) <= oldFeeRate || byRate < reqMinFeeOut) {
                errors.push_back(strprintf("Insufficient fee rate: requires at least %s total fee (> %s old fee)",
                                           FormatMoney(reqMinFeeOut), FormatMoney(oldFee)));
                return false;
            }
            desiredFeeOut = byRate;
            return true;
        }
        desiredFeeOut = std::max(byRate, reqMinFeeOut);
        if (CFeeRate(desiredFeeOut, static_cast<size_t>(vsize)) <= oldFeeRate) {
            desiredFeeOut = oldFeeRate.GetFee(vsize) + 1;
            if (CFeeRate(desiredFeeOut, static_cast<size_t>(vsize)) <= oldFeeRate) {
                desiredFeeOut += std::max<CAmount>(1, vsize / 1000 + 1);
            }
            desiredFeeOut = std::max(desiredFeeOut, reqMinFeeOut);
        }
        return true;
    };

    std::vector<CTxOut> spentOuts = origSpentOuts;
    int64_t estVSize = EstimateSignedVSize(wallet, cand, spentOuts);
    CAmount reqMinFee = 0;
    CAmount desiredFee = 0;
    if (!computeDesiredFee(estVSize, reqMinFee, desiredFee)) {
        return Result::INVALID_PARAMETER;
    }

    CAmount delta = desiredFee - oldFee;
    const CAmount existingChange = (changeIndex >= 0) ? cand.vout[changeIndex].nValue : 0;

    CReserveKey changeReserve(&wallet);
    bool reservedNewChangeKey = false;
    if (changeIndex >= 0 && existingChange >= delta) {
        const CAmount remChange = existingChange - delta;
        CTxOut checkChange(remChange, cand.vout[changeIndex].scriptPubKey);
        if (!checkChange.IsDust(::minRelayTxFee)) {
            cand.vout[changeIndex].nValue = remChange;
            newFee = desiredFee;
        } else {
            // Dust remainder is absorbed into the fee by dropping the change output.
            if (cand.vout.size() <= 1) {
                errors.push_back("Cannot drop the only output as dust when fee-bumping");
                return Result::WALLET_ERROR;
            }
            cand.vout.erase(cand.vout.begin() + changeIndex);
            newFee = desiredFee + remChange;
            estVSize = EstimateSignedVSize(wallet, cand, spentOuts);
        }
    } else {
        // Need an additional confirmed, unlocked spendable coin.
        std::vector<COutput> vCoins;
        wallet.AvailableCoins(&vCoins, nullptr, ALL_COINS, true);
        std::vector<COutput> candidates;
        for (const COutput& out : vCoins) {
            if (!out.fSpendable || out.nDepth < 1 || !out.tx) {
                continue;
            }
            const COutPoint op(out.tx->GetHash(), static_cast<uint32_t>(out.i));
            if (usedOutpoints.count(op) || wallet.IsLockedCoin(op.hash, op.n)) {
                continue;
            }
            if (IsZeroCoinPoWTransaction(*out.tx)) {
                continue;
            }
            candidates.push_back(out);
        }
        std::sort(candidates.begin(), candidates.end(), [](const COutput& a, const COutput& b) {
            return a.Value() < b.Value();
        });

        CScript changeScript;
        if (changeIndex >= 0) {
            changeScript = cand.vout[changeIndex].scriptPubKey;
        } else if (wallet.IsWalletFlagSet(WALLET_FLAG_DESCRIPTORS)) {
            CTxDestination descChangeDest;
            std::string descErr;
            const std::string changeType = GetArg("-changetype", GetArg("-addresstype", "legacy"));
            if (!wallet.GetNewDescriptorDestination(changeType, /*internal=*/true, descChangeDest, descErr)) {
                errors.push_back(descErr.empty() ? "Unable to allocate descriptor change destination" : descErr);
                return Result::WALLET_ERROR;
            }
            changeScript = GetScriptForDestination(descChangeDest);
            changeIndex = static_cast<int>(cand.vout.size());
            cand.vout.emplace_back(0, changeScript);
        } else {
            CPubKey pkChange;
            if (!changeReserve.GetReservedKey(pkChange, true)) {
                errors.push_back("Unable to allocate change key from keypool");
                return Result::WALLET_ERROR;
            }
            changeScript = GetScriptForDestination(pkChange.GetID());
            reservedNewChangeKey = true;
            changeIndex = static_cast<int>(cand.vout.size());
            cand.vout.emplace_back(0, changeScript);
        }

        const uint32_t extraSeq = options.replaceable ? MAX_BIP125_RBF_SEQUENCE : (CTxIn::SEQUENCE_FINAL - 1);
        CAmount addedValue = 0;
        bool funded = false;
        for (const COutput& coin : candidates) {
            const COutPoint op(coin.tx->GetHash(), static_cast<uint32_t>(coin.i));
            cand.vin.emplace_back(op, CScript(), extraSeq);
            spentOuts.push_back(coin.tx->vout[coin.i]);
            usedOutpoints.insert(op);
            addedValue += coin.Value();

            estVSize = EstimateSignedVSize(wallet, cand, spentOuts);
            if (!computeDesiredFee(estVSize, reqMinFee, desiredFee)) {
                return Result::INVALID_PARAMETER;
            }
            const CAmount neededTotal = desiredFee - oldFee;
            if (existingChange + addedValue >= neededTotal) {
                const CAmount remChange = existingChange + addedValue - neededTotal;
                CTxOut checkChange(remChange, changeScript);
                if (!checkChange.IsDust(::minRelayTxFee)) {
                    cand.vout[changeIndex].nValue = remChange;
                    newFee = desiredFee;
                } else {
                    if (cand.vout.size() <= 1) {
                        errors.push_back("Cannot drop the only output as dust when fee-bumping");
                        return Result::WALLET_ERROR;
                    }
                    cand.vout.erase(cand.vout.begin() + changeIndex);
                    reservedNewChangeKey = false;
                    newFee = desiredFee + remChange;
                    estVSize = EstimateSignedVSize(wallet, cand, spentOuts);
                }
                funded = true;
                break;
            }
        }

        if (!funded) {
            errors.push_back("Insufficient funds to bump transaction fee");
            return Result::WALLET_ERROR;
        }
    }

    const int64_t finalVSize = std::max<int64_t>(estVSize, 1);
    const CAmount finalReqMinFee = oldFee + ::incrementalRelayFee.GetFee(finalVSize);
    if (newFee <= oldFee || newFee < finalReqMinFee || CFeeRate(newFee, static_cast<size_t>(finalVSize)) <= oldFeeRate) {
        errors.push_back("Unable to create replacement meeting BIP-125 fee rules");
        return Result::MISC_ERROR;
    }

    if (maxTxFee > 0 && newFee > maxTxFee) {
        errors.push_back(strprintf("New fee (%s) exceeds -maxtxfee (%s)", FormatMoney(newFee), FormatMoney(maxTxFee)));
        return Result::WALLET_ERROR;
    }

    if (cand.nVersion == TRUC_VERSION) {
        CMutableTransaction dummy(cand);
        for (size_t i = 0; i < dummy.vin.size(); ++i) {
            SignatureData sigdata;
            if (ProduceSignature(DummySignatureCreator(&wallet), spentOuts[i].scriptPubKey, sigdata)) {
                UpdateTransaction(dummy, static_cast<unsigned int>(i), sigdata);
            }
        }
        if (GetTransactionWeight(CTransaction(dummy)) > TRUC_MAX_WEIGHT) {
            errors.push_back("Replacement transaction exceeds TRUC maximum weight");
            return Result::WALLET_ERROR;
        }
    }

    for (CTxIn& txin : cand.vin) {
        txin.scriptSig.clear();
        txin.scriptWitness.SetNull();
    }
    if (reservedNewChangeKey) {
        changeReserve.KeepKey();
    }
    mtx = std::move(cand);
    return Result::OK;
}

bool SignTransaction(CWallet& wallet, CMutableTransaction& mtx)
{
    LOCK2(cs_main, wallet.cs_wallet);
    std::vector<CTxOut> spentOutputs;
    spentOutputs.reserve(mtx.vin.size());
    for (const CTxIn& txin : mtx.vin) {
        CTxOut prevOut;
        if (!FindSpentOutput(wallet, txin.prevout, prevOut)) {
            return false;
        }
        spentOutputs.push_back(prevOut);
    }

    const CTransaction txConst(mtx);
    PrecomputedTransactionData precom(txConst);
    precom.Init(txConst, std::vector<CTxOut>(spentOutputs));

    for (size_t i = 0; i < mtx.vin.size(); ++i) {
        const CTxOut& prevOut = spentOutputs[i];
        int witVer = 0;
        std::vector<unsigned char> witProg;
        const bool isTaproot = prevOut.scriptPubKey.IsWitnessProgram(witVer, witProg) && witVer == 1 && witProg.size() == 32;
        const int nHashType = isTaproot ? 0 /* SIGHASH_DEFAULT */ : SIGHASH_ALL;
        SignatureData sigdata;
        if (!ProduceSignature(TransactionSignatureCreator(&wallet, &txConst, static_cast<unsigned int>(i), prevOut.nValue, precom, nHashType),
                              prevOut.scriptPubKey, sigdata)) {
            return false;
        }
        UpdateTransaction(mtx, static_cast<unsigned int>(i), sigdata);
    }
    return true;
}

Result CommitTransaction(CWallet& wallet,
                         const uint256& txid,
                         CMutableTransaction&& mtx,
                         std::vector<std::string>& errors,
                         uint256& bumpedTxid)
{
    errors.clear();
    LOCK2(cs_main, wallet.cs_wallet);

    auto itOld = wallet.mapWallet.find(txid);
    if (itOld == wallet.mapWallet.end()) {
        errors.push_back("Transaction not found in wallet");
        return Result::MISC_ERROR;
    }

    CWalletTx wtxNew(&wallet, CTransaction(mtx));
    wtxNew.mapValue = itOld->second.mapValue;
    wtxNew.mapValue.erase("replaced_by_txid");
    wtxNew.mapValue["replaces_txid"] = txid.GetHex();

    CReserveKey reservekey(&wallet);
    const CWallet::CommitResult commitRes = wallet.CommitTransaction(wtxNew, reservekey, g_connman.get());
    if (commitRes.status != CWallet::CommitStatus::OK) {
        errors.push_back(commitRes.ToString());
        return Result::WALLET_ERROR;
    }

    bumpedTxid = wtxNew.GetHash();
    auto itNew = wallet.mapWallet.find(bumpedTxid);
    if (itNew != wallet.mapWallet.end()) {
        CWalletTx& newWtx = itNew->second;
        newWtx.mapValue["replaces_txid"] = txid.GetHex();
        newWtx.mapValue.erase("replaced_by_txid");
        newWtx.MarkDirty();
        if (wallet.fFileBacked) {
            CWalletDB(wallet.strWalletFile).WriteTx(newWtx);
        }
        wallet.NotifyTransactionChanged(&wallet, bumpedTxid, CT_UPDATED);
    }
    itOld = wallet.mapWallet.find(txid);
    if (itOld != wallet.mapWallet.end()) {
        CWalletTx& oldWtx = itOld->second;
        oldWtx.mapValue["replaced_by_txid"] = bumpedTxid.GetHex();
        oldWtx.MarkDirty();
        if (wallet.fFileBacked) {
            CWalletDB(wallet.strWalletFile).WriteTx(oldWtx);
        }
        wallet.NotifyTransactionChanged(&wallet, txid, CT_UPDATED);
    }

    return Result::OK;
}

} // namespace feebumper
