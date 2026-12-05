// Copyright (c) 2011-2014 The Bitcoin developers
// Copyright (c) 2014-2015 The Dash developers
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "transactionrecord.h"

#include "base58.h"
#include "timedata.h"
#include "wallet/wallet.h"
#include "main.h"
#include "masternode.h"
#include "masternode-payments.h"
#include "adam.h"
#include "evo/deterministicmns.h"
#include "evo/rewardledger.h"
#include "key_io.h"
#include "pubkey.h"
#include "script/standard.h"

#include <algorithm>
#include <mutex>
#include <set>
#include <stdint.h>

std::string TransactionRecord::getValueOrReturnEmpty(const std::map<std::string, std::string>& mapValue, const std::string& key)
{
    const auto& it = mapValue.find(key);
    return it != mapValue.end() ? it->second : "";
}

static bool IsKnownMasternodePayoutScript(const CWallet* wallet, const CScript& scriptPubKey)
{
    if (scriptPubKey.empty()) {
        return false;
    }

    if (deterministicMNManager) {
        uint256 tipHash;
        {
            TRY_LOCK(cs_main, lockMain);
            if (lockMain && chainActive.Tip()) {
                tipHash = chainActive.Tip()->GetBlockHash();
            }
        }

        static std::mutex cs_dip3_payout_cache;
        static uint256 s_cachedDip3Tip;
        static std::set<CScript> s_cachedDip3Scripts;

        if (!tipHash.IsNull()) {
            std::lock_guard<std::mutex> lock(cs_dip3_payout_cache);
            if (s_cachedDip3Tip == tipHash) {
                if (s_cachedDip3Scripts.count(scriptPubKey) > 0) {
                    return true;
                }
                // Still fall through to wallet local MN metadata check below
                goto check_wallet_meta;
            }
        }

        const dip3::CDeterministicMNList dip3List = deterministicMNManager->GetListAtChainTip();
        std::set<CScript> scripts;
        for (const auto& kv : dip3List.mapMNs) {
            const dip3::CDeterministicMN& dmn = kv.second;
            if (!dmn.state.scriptPayout.empty()) {
                scripts.insert(dmn.state.scriptPayout);
            }
            for (const auto& payee : dmn.state.vPayees) {
                if (!payee.scriptPubKey.empty()) {
                    scripts.insert(payee.scriptPubKey);
                }
            }
            if (!dmn.state.scriptOperatorPayout.empty()) {
                scripts.insert(dmn.state.scriptOperatorPayout);
            }
            if (dmn.state.pubKeyOwner.IsValid()) {
                scripts.insert(GetScriptForDestination(dmn.state.pubKeyOwner.GetID()));
                if (dmn.state.fTaprootCollateral && dmn.state.pubKeyOwner.IsCompressed() && dmn.state.pubKeyOwner.size() == 33) {
                    const CXOnlyPubKey q(dmn.state.pubKeyOwner.begin() + 1, 32);
                    scripts.insert(GetScriptForDestination(WitnessV1Taproot(q)));
                }
            }
        }

        bool foundInDip3 = false;
        {
            std::lock_guard<std::mutex> lock(cs_dip3_payout_cache);
            s_cachedDip3Tip = !tipHash.IsNull() ? tipHash : dip3List.blockHash;
            s_cachedDip3Scripts = std::move(scripts);
            foundInDip3 = (s_cachedDip3Scripts.count(scriptPubKey) > 0);
        }
        if (foundInDip3) {
            return true;
        }
    }

check_wallet_meta:
    if (wallet) {
        for (const CMasternodeWalletRecord& rec : wallet->GetAllMasternodeMeta()) {
            if (!rec.strPayoutAddress.empty()) {
                CTxDestination dest = DecodeDestination(rec.strPayoutAddress);
                if (IsValidDestination(dest) && GetScriptForDestination(dest) == scriptPubKey) {
                    return true;
                }
            }
            if (!rec.collateralOutpoint.IsNull()) {
                LOCK(wallet->cs_wallet);
                const CWalletTx* colWtx = wallet->GetWalletTx(rec.collateralOutpoint.hash);
                if (colWtx && rec.collateralOutpoint.n < colWtx->vout.size() &&
                    colWtx->vout[rec.collateralOutpoint.n].scriptPubKey == scriptPubKey) {
                    return true;
                }
            }
        }
    }

    return false;
}

static TransactionRecord::Type ClassifyRewardType(int nHeight, const CAmount& nValue, const CScript* pOutScript = nullptr, const CWallet* wallet = nullptr)
{
    if (!IsModelDActive(nHeight)) {
        return TransactionRecord::MNReward;
    }

    CAmount nBlockValActual = CMasternode::GetBlockValue(nHeight);
    CAmount nTreasurySplit = (nHeight > 1) ? (nBlockValActual * 7 / 100) : 0;
    CAmount nBlockVal = nBlockValActual - nTreasurySplit;

    CAmount nMNSplit = nBlockVal * 10 / 100;
    if (nValue == nMNSplit) {
        return TransactionRecord::MNReward;
    }

    auto matchesLlmqSplit = [nValue](CAmount nLlmqTotal) {
        if (nLlmqTotal <= 0) return false;
        for (int qSize = 3; qSize <= 15; ++qSize) {
            CAmount llmqBase = nLlmqTotal / qSize;
            CAmount llmqRem = nLlmqTotal % qSize;
            if (nValue == llmqBase || (llmqRem > 0 && nValue == llmqBase + llmqRem)) {
                return true;
            }
        }
        return false;
    };

    auto matchesAdamSeat = [nValue](CAmount nPartTotal) {
        if (nPartTotal <= 0) return false;
        const int seats = Consensus::Params::ADAM_MODELD_MINERS_COUNT;
        const CAmount seatBase = nPartTotal / seats;
        const CAmount seatRem = nPartTotal % seats;
        return (nValue == seatBase || (seatRem > 0 && nValue == seatBase + seatRem));
    };

    const bool isMnPayout = (pOutScript != nullptr) && IsKnownMasternodePayoutScript(wallet, *pOutScript);

    // KTIP-0016 strict 3-tier role separation: Masternodes never earn ADAM miner seats,
    // so check MN/LLMQ payouts first for MN scripts (resolving overlaps like 35%/10 == ADAM 3.50%).
    if (isMnPayout) {
        CAmount nDummyMn = 0, nLlmqSteady = 0, nDummyPart = 0;
        ComputeModelDNetSplits(nBlockVal, MODEL_D_LLMQ_RAMP_MNS, nDummyMn, nLlmqSteady, nDummyPart);
        if (matchesLlmqSplit(nLlmqSteady)) {
            return TransactionRecord::LlmqReward;
        }
        for (size_t nMNs = 1; nMNs < MODEL_D_LLMQ_RAMP_MNS; ++nMNs) {
            CAmount nLlmqRamp = 0;
            ComputeModelDNetSplits(nBlockVal, nMNs, nDummyMn, nLlmqRamp, nDummyPart);
            if (matchesLlmqSplit(nLlmqRamp)) {
                return TransactionRecord::LlmqReward;
            }
        }
        return TransactionRecord::MNReward;
    }

    // For non-MN scripts, match ADAM committee seat payouts (steady and M < 25 ramp-in)
    // before general LLMQ split matching so ramp-in LLMQ quotients cannot shadow ADAM seats.
    CAmount nDummyMn = 0, nLlmqSteady = 0, nPartSteady = 0;
    ComputeModelDNetSplits(nBlockVal, MODEL_D_LLMQ_RAMP_MNS, nDummyMn, nLlmqSteady, nPartSteady);
    if (matchesAdamSeat(nPartSteady)) {
        return TransactionRecord::AdamReward;
    }
    for (size_t nMNs = 1; nMNs < MODEL_D_LLMQ_RAMP_MNS; ++nMNs) {
        CAmount nLlmqRamp = 0, nPartRamp = 0;
        ComputeModelDNetSplits(nBlockVal, nMNs, nDummyMn, nLlmqRamp, nPartRamp);
        if (matchesAdamSeat(nPartRamp)) {
            return TransactionRecord::AdamReward;
        }
    }

    if (matchesLlmqSplit(nLlmqSteady)) {
        return TransactionRecord::LlmqReward;
    }
    for (size_t nMNs = 1; nMNs < MODEL_D_LLMQ_RAMP_MNS; ++nMNs) {
        CAmount nLlmqRamp = 0, nPartRamp = 0;
        ComputeModelDNetSplits(nBlockVal, nMNs, nDummyMn, nLlmqRamp, nPartRamp);
        if (matchesLlmqSplit(nLlmqRamp)) {
            return TransactionRecord::LlmqReward;
        }
    }

    return TransactionRecord::AdamReward;
}

static bool AppendRewardLedgerSplitRecords(
    const CWallet* wallet,
    const CWalletTx& wtx,
    unsigned int nOut,
    const CTxOut& txout,
    isminetype mine,
    const std::string& addressStr,
    int blockHeight,
    bool fIsPoWProducerOut,
    QList<TransactionRecord>& parts)
{
    if (!rewardLedgerManager || wtx.hashBlock.IsNull()) {
        return false;
    }

    rewardledger::CRewardBreakdown bd;
    if (!rewardLedgerManager->GetFlushBreakdown(wtx.hashBlock, txout.scriptPubKey, bd)) {
        return false;
    }
    const CAmount nAttributed = bd.Total();
    if (nAttributed <= 0 || nAttributed > txout.nValue) {
        return false;
    }

    if (fIsPoWProducerOut) {
        for (unsigned int k = 1; k < wtx.vout.size(); ++k) {
            if (wtx.vout[k].scriptPubKey == txout.scriptPubKey && wtx.vout[k].nValue == nAttributed) {
                return false;
            }
        }
    }

    CAmount nGenAmt = 0;
    CAmount nMnAmt = bd.nPassiveMn + bd.nCoordPos;
    CAmount nLlmqAmt = bd.nLlmq;
    CAmount nAdamAmt = bd.nAdam;
    CAmount nTreasuryAmt = bd.nTreasury;

    const CAmount nRemainder = txout.nValue - nAttributed;
    if (nRemainder > 0) {
        if (fIsPoWProducerOut) {
            if (IsKnownMasternodePayoutScript(wallet, txout.scriptPubKey)) {
                nMnAmt += nRemainder;
            } else {
                nGenAmt += nRemainder;
            }
        } else {
            const TransactionRecord::Type fallbackType = (blockHeight >= 0)
                ? ClassifyRewardType(blockHeight, txout.nValue, &txout.scriptPubKey, wallet)
                : TransactionRecord::MNReward;
            if (fallbackType == TransactionRecord::LlmqReward) {
                nLlmqAmt += nRemainder;
            } else if (fallbackType == TransactionRecord::AdamReward) {
                nAdamAmt += nRemainder;
            } else {
                nMnAmt += nRemainder;
            }
        }
    }

    const uint256& hash = wtx.GetHash();
    const qint64 txTime = wtx.GetTxTime();
    const unsigned int txSize = wtx.GetTotalSize();
    const bool fWatch = (mine & ISMINE_WATCH_ONLY) != 0;
    int nextSubIdx = 0;

    auto pushPart = [&](TransactionRecord::Type partType, CAmount amt) {
        if (amt <= 0) {
            return;
        }
        TransactionRecord sub(hash, txTime, txSize);
        sub.idx = static_cast<int>(nOut);
        sub.subIdx = nextSubIdx++;
        sub.fLedgerAttributed = true;
        sub.type = partType;
        sub.credit = amt;
        sub.involvesWatchAddress = fWatch;
        sub.address = addressStr;
        parts.append(sub);
    };

    pushPart(TransactionRecord::Generated, nGenAmt);
    pushPart(TransactionRecord::MNReward, nMnAmt);
    pushPart(TransactionRecord::LlmqReward, nLlmqAmt);
    pushPart(TransactionRecord::AdamReward, nAdamAmt);
    pushPart(TransactionRecord::RecvWithAddress, nTreasuryAmt);

    return nextSubIdx > 0;
}

static void AppendCoinStakeSplitOutput(
    const CWallet* wallet,
    const CWalletTx& wtx,
    unsigned int nOut,
    const CTxOut& txout,
    isminetype mine,
    int blockHeight,
    QList<TransactionRecord>& parts)
{
    std::string addressStr;
    CTxDestination address;
    if (ExtractDestination(txout.scriptPubKey, address)) {
        addressStr = EncodeDestination(address);
    }
    if (AppendRewardLedgerSplitRecords(wallet, wtx, nOut, txout, mine, addressStr, blockHeight, false, parts)) {
        return;
    }

    TransactionRecord sub(wtx.GetHash(), wtx.GetTxTime(), wtx.GetTotalSize());
    sub.idx = static_cast<int>(nOut);
    sub.involvesWatchAddress = mine & ISMINE_WATCH_ONLY;
    sub.address = addressStr;
    sub.type = (blockHeight >= 0)
        ? ClassifyRewardType(blockHeight, txout.nValue, &txout.scriptPubKey, wallet)
        : TransactionRecord::MNReward;
    sub.credit = txout.nValue;
    parts.append(sub);
}

bool TransactionRecord::decomposeCoinStake(const CWallet* wallet, const CWalletTx& wtx,
        const CAmount& nCredit, const CAmount& nDebit, bool fZSpendFromMe,
        QList<TransactionRecord>& parts)
{
    // Return if it's not a coinstake
    if (!wtx.IsCoinStake()) {
        return false;
    }

    const uint256& hash = wtx.GetHash();
    bool foundMine = false;

    int blockHeight = -1;
    {
        TRY_LOCK(cs_main, lockMain);
        if (lockMain) {
            BlockMap::iterator mi = mapBlockIndex.find(wtx.hashBlock);
            if (mi != mapBlockIndex.end() && mi->second != nullptr) {
                blockHeight = mi->second->nHeight;
            }
        }
    }

    if (nDebit > 0 && wtx.vout.size() > 1 && wallet->IsMine(wtx.vout[1])) {
        // Staker's own stake output(s) start at vout[1] (and may span consecutive equal-script split outputs)
        const isminetype stakeMine = wallet->IsMine(wtx.vout[1]);
        unsigned int nStakeOutEnd = 1;
        CAmount nStakeOutSum = wtx.vout[1].nValue;
        for (unsigned int k = 2; k < wtx.vout.size() && nStakeOutSum < nDebit; ++k) {
            if (!wallet->IsMine(wtx.vout[k])) break;
            if (wtx.vout[k].scriptPubKey != wtx.vout[1].scriptPubKey) break;
            if (std::llabs(wtx.vout[k].nValue - wtx.vout[1].nValue) > 100) break;
            nStakeOutEnd = k;
            nStakeOutSum += wtx.vout[k].nValue;
        }

        TransactionRecord stakeSub(hash, wtx.GetTxTime(), wtx.GetTotalSize());
        stakeSub.idx = 1;
        stakeSub.involvesWatchAddress = stakeMine & ISMINE_WATCH_ONLY;
        CTxDestination stakeAddr;
        if (ExtractDestination(wtx.vout[1].scriptPubKey, stakeAddr)) {
            stakeSub.address = EncodeDestination(stakeAddr);
        }
        stakeSub.type = TransactionRecord::StakeMint;
        stakeSub.credit = std::max<CAmount>(0, nStakeOutSum - nDebit);
        parts.append(stakeSub);
        foundMine = true;

        for (unsigned int nOut = nStakeOutEnd + 1; nOut < wtx.vout.size(); ++nOut) {
            const isminetype mine = wallet->IsMine(wtx.vout[nOut]);
            if (!mine) continue;
            AppendCoinStakeSplitOutput(wallet, wtx, nOut, wtx.vout[nOut], mine, blockHeight, parts);
        }
    } else {
        for (unsigned int nOut = 1; nOut < wtx.vout.size(); nOut++) {
            isminetype mine = wallet->IsMine(wtx.vout[nOut]);
            if (mine) {
                AppendCoinStakeSplitOutput(wallet, wtx, nOut, wtx.vout[nOut], mine, blockHeight, parts);
                foundMine = true;
            }
        }
    }

    // Fallback if none of the outputs is mine, but we somehow have this transaction in the wallet
    if (!foundMine) {
        TransactionRecord sub(hash, wtx.GetTxTime(), wtx.GetTotalSize());
        if (nDebit > 0) {
            sub.type = TransactionRecord::StakeMint;
            sub.credit = std::max((CAmount)0, nCredit - nDebit);
        } else {
            sub.type = TransactionRecord::MNReward;
            sub.credit = std::max((CAmount)0, nCredit);
        }
        parts.append(sub);
    }

    return true;
}

bool TransactionRecord::decomposeCoinBase(const CWallet* wallet, const CWalletTx& wtx,
        QList<TransactionRecord>& parts)
{
    // Return if it's not a coinbase
    if (!wtx.IsCoinBase()) {
        return false;
    }

    const uint256& hash = wtx.GetHash();
    int blockHeight = -1;
    {
        TRY_LOCK(cs_main, lockMain);
        if (lockMain) {
            BlockMap::iterator mi = mapBlockIndex.find(wtx.hashBlock);
            if (mi != mapBlockIndex.end() && mi->second != nullptr) {
                blockHeight = mi->second->nHeight;
            }
        }
    }

    for (unsigned int nOut = 0; nOut < wtx.vout.size(); nOut++) {
        const CTxOut& txout = wtx.vout[nOut];
        isminetype mine = wallet->IsMine(txout);
        if (mine) {
            std::string addressStr;
            CTxDestination address;
            if (ExtractDestination(txout.scriptPubKey, address) && IsMine(*wallet, address)) {
                addressStr = EncodeDestination(address);
            }
            if (AppendRewardLedgerSplitRecords(wallet, wtx, nOut, txout, mine, addressStr, blockHeight, (nOut == 0), parts)) {
                continue;
            }

            TransactionRecord sub(hash, wtx.GetTxTime(), wtx.GetTotalSize());
            sub.idx = (int) nOut; // vout index
            sub.credit = txout.nValue;
            sub.involvesWatchAddress = mine & ISMINE_WATCH_ONLY;
            sub.address = addressStr;

            if (nOut == 0) {
                // Miner reward or MN Coordinator reward
                sub.type = IsKnownMasternodePayoutScript(wallet, txout.scriptPubKey)
                    ? TransactionRecord::MNReward
                    : TransactionRecord::Generated;
            } else {
                // Masternode or other block reward splits
                sub.type = (blockHeight >= 0)
                    ? ClassifyRewardType(blockHeight, txout.nValue, &txout.scriptPubKey, wallet)
                    : TransactionRecord::MNReward;
            }
            parts.append(sub);
        }
    }

    return true;
}

/**
 * Decompose a credit transaction into a record for each received output.
 */
bool TransactionRecord::decomposeCreditTransaction(const CWallet* wallet, const CWalletTx& wtx, QList<TransactionRecord>& parts)
{
    TransactionRecord sub(wtx.GetHash(), wtx.GetTxTime(), wtx.GetTotalSize());
    for (unsigned int nOut = 0; nOut < wtx.vout.size(); nOut++) {
        const CTxOut& txout = wtx.vout[nOut];
        isminetype mine = wallet->IsMine(txout);
        if (mine) {
            CTxDestination address;
            sub.idx = (int) nOut; // vout index
            sub.credit = txout.nValue;
            sub.involvesWatchAddress = mine & ISMINE_WATCH_ONLY;
            if (ExtractDestination(txout.scriptPubKey, address) && IsMine(*wallet, address)) {
                // Received by KRISTA Address
                sub.type = TransactionRecord::RecvWithAddress;
                sub.address = EncodeDestination(address);
            } else {
                // Received by IP connection (deprecated features), or a multisignature or other non-simple transaction
                sub.type = TransactionRecord::RecvFromOther;
                sub.address = getValueOrReturnEmpty(wtx.mapValue, "from");
            }
            if (wtx.IsCoinBase()) {
                // Generated
                sub.type = TransactionRecord::Generated;
            }

            parts.append(sub);
        }
    }
    return true;
}

bool TransactionRecord::decomposeSendToSelfTransaction(const CWalletTx& wtx, const CAmount& nCredit,
                                                       const CAmount& nDebit, bool involvesWatchAddress,
                                                       QList<TransactionRecord>& parts)
{
    // Payment to self tx is presented as a single record.
    TransactionRecord sub(wtx.GetHash(), wtx.GetTxTime(), wtx.GetTotalSize());
    // Payment to self by default
    sub.type = TransactionRecord::SendToSelf;
    sub.address = "";

    // Label for payment to self
    CTxDestination address;
    if (!wtx.vout.empty() && ExtractDestination(wtx.vout[0].scriptPubKey, address)) {
        sub.address = EncodeDestination(address);
    }

    CAmount nChange = wtx.GetChange();

    sub.debit = -(nDebit - nChange);
    sub.credit = nCredit - nChange;
    sub.involvesWatchAddress = involvesWatchAddress;
    parts.append(sub);
    return true;
}

bool TransactionRecord::decomposeMinerRegistrationTransaction(const CWallet* wallet, const CWalletTx& wtx,
                                                              const CAmount& nDebit,
                                                              QList<TransactionRecord>& parts)
{
    bool found = false;
    CAmount nTxFee = (nDebit > 0) ? (nDebit - wtx.GetValueOut()) : 0;
    unsigned int txSize = wtx.GetTotalSize();
    const uint256& txHash = wtx.GetHash();
    const int64_t txTime = wtx.GetTxTime();

    for (unsigned int nOut = 0; nOut < wtx.vout.size(); nOut++) {
        const CTxOut& txout = wtx.vout[nOut];
        CPubKey pubkey;
        int64_t lockTime = 0;
        CKeyID pubkeyHash;
        std::vector<unsigned char> nonce;
        uint256 challenge;
        bool isCoinLock = MatchCoinLockRegistration(txout.scriptPubKey, pubkey, lockTime, pubkeyHash);
        bool isPoWLock = MatchPoWLockRegistration(txout.scriptPubKey, nonce, challenge, pubkey, lockTime, pubkeyHash);
        if (isCoinLock || isPoWLock) {
            isminetype mine = wallet->IsMine(txout);
            if (mine || nDebit > 0) {
                TransactionRecord sub(txHash, txTime, txSize);
                sub.idx = (int)nOut;
                sub.type = TransactionRecord::MinerRegistration;
                sub.address = EncodeDestination(pubkeyHash);
                sub.involvesWatchAddress = (mine & ISMINE_WATCH_ONLY);

                CAmount nValue = txout.nValue;
                if (nDebit > 0) {
                    if (nTxFee > 0) {
                        nValue += nTxFee;
                        nTxFee = 0;
                    }
                    sub.debit = -nValue;
                    sub.credit = 0;
                } else {
                    sub.credit = nValue;
                    sub.debit = 0;
                }

                parts.append(sub);
                found = true;
            }
        }
    }
    return found;
}

/**
 * Decompose wtx outputs in records.
 */
bool TransactionRecord::decomposeDebitTransaction(const CWallet* wallet, const CWalletTx& wtx,
                                                  const CAmount& nDebit, bool involvesWatchAddress,
                                                  QList<TransactionRecord>& parts)
{
    // Return early if there are no outputs.
    if (wtx.vout.empty()) {
        return false;
    }

    CAmount nTxFee = nDebit - wtx.GetValueOut();
    unsigned int txSize = wtx.GetTotalSize();
    const uint256& txHash = wtx.GetHash();
    const int64_t txTime = wtx.GetTxTime();

    for (unsigned int nOut = 0; nOut < wtx.vout.size(); nOut++) {
        const CTxOut& txout = wtx.vout[nOut];

        if (wallet->IsMine(txout)) {
            // Ignore parts sent to self, as this is usually the change
            // from a transaction sent back to our own address.
            continue;
        }

        // Create record
        TransactionRecord sub(txHash, txTime, txSize);
        sub.idx = (int) nOut;
        sub.involvesWatchAddress = involvesWatchAddress;

        CTxDestination address;
        if (ExtractDestination(txout.scriptPubKey, address)) {
            //This is most likely only going to happen when resyncing deterministic wallet without the knowledge of the
            //private keys that the change was sent to. Do not display a "sent to" here.
            
            // Sent to KRISTA Address
            sub.type = TransactionRecord::SendToAddress;
            sub.address = EncodeDestination(address);
        } else {
            // Sent to IP, or other non-address transaction like OP_EVAL
            sub.type = TransactionRecord::SendToOther;
            sub.address = getValueOrReturnEmpty(wtx.mapValue, "to");
        }
        
        CAmount nValue = txout.nValue;
        /* Add fee to first output */
        if (nTxFee > 0) {
            nValue += nTxFee;
            nTxFee = 0;
        }
        sub.debit = -nValue;

        parts.append(sub);
    }
    return true;
}

/*
 * Decompose CWallet transaction to model transaction records.
 */
QList<TransactionRecord> TransactionRecord::decomposeTransaction(const CWallet* wallet, const CWalletTx& wtx)
{
    QList<TransactionRecord> parts;
    if (wtx.vout.empty()) {
        return parts;
    }
    CAmount nCredit = wtx.GetCredit(ISMINE_ALL);
    CAmount nDebit = wtx.GetDebit(ISMINE_ALL);
    bool fZSpendFromMe = false;

    // Decompose coinstake if needed (if it's not a coinstake, the method will no perform any action).
    if (decomposeCoinStake(wallet, wtx, nCredit, nDebit, fZSpendFromMe, parts)) {
        return parts;
    }

    // Decompose coinbase if needed
    if (decomposeCoinBase(wallet, wtx, parts)) {
        return parts;
    }

    // Decompose miner registration if any output is a coin-lock or zero-coin pow registration
    if (decomposeMinerRegistrationTransaction(wallet, wtx, nDebit, parts)) {
        return parts;
    }

    // Credit/Debit decomposing flow
    CAmount nNet = nCredit - nDebit;

    // Check if the tx is credit and decompose it.
    if (nNet > 0) {
        // Decouple credit tx
        if (decomposeCreditTransaction(wallet, wtx, parts)) {
            return parts;
        }
    }

    // As the tx is not credit, need to check if all the inputs and outputs are from and to this wallet.
    // If it's true, then it's a sendToSelf. If not, then it's an outgoing tx.

    bool involvesWatchAddress = false;
    isminetype fAllFromMe = ISMINE_SPENDABLE;
    for (const CTxIn& txin : wtx.vin) {
        isminetype mine = wallet->IsMine(txin);
        if (mine & ISMINE_WATCH_ONLY) involvesWatchAddress = true;
        if (fAllFromMe > mine) fAllFromMe = mine;
    }

    isminetype fAllToMe = ISMINE_SPENDABLE;
    for (const CTxOut& txout : wtx.vout) {
        isminetype mine = wallet->IsMine(txout);
        if (mine & ISMINE_WATCH_ONLY) involvesWatchAddress = true;
        if (fAllToMe > mine) fAllToMe = mine;
    }

    // Check if this tx is purely a payment to self.
    if (fAllFromMe && fAllToMe) {
        // Single record for sendToSelf.
        if (decomposeSendToSelfTransaction(wtx, nCredit, nDebit, involvesWatchAddress, parts)) {
            return parts;
        }
    }

    // Check if the tx is debit and decompose it.
    if (fAllFromMe) {
        if (decomposeDebitTransaction(wallet, wtx, nDebit, involvesWatchAddress, parts)) {
            return parts;
        }
    }

    // if we get to this point, we have a mixed debit transaction, can't break down payees.
    TransactionRecord record(wtx.GetHash(), wtx.GetTxTime(), wtx.GetTotalSize(), TransactionRecord::Other, "", nNet, 0);
    record.involvesWatchAddress = involvesWatchAddress;
    parts.append(record);
    return parts;
}

bool TransactionRecord::ExtractAddress(const CScript& scriptPubKey, std::string& addressStr) {
    CTxDestination address;
    if (!ExtractDestination(scriptPubKey, address)) {
        // this shouldn't happen..
        addressStr = "No available address";
        return false;
    } else {
        addressStr = EncodeDestination(
                address,
                CChainParams::PUBKEY_ADDRESS
        );
        return true;
    }
}


void TransactionRecord::updateStatus(const CWalletTx& wtx)
{
    AssertLockHeld(cs_main);
    int chainHeight = chainActive.Height();

    CBlockIndex *pindex = nullptr;
    // Find the block the tx is in
    BlockMap::iterator mi = mapBlockIndex.find(wtx.hashBlock);
    if (mi != mapBlockIndex.end())
        pindex = (*mi).second;

    const CScript* pOutScript = (idx >= 0 && static_cast<size_t>(idx) < wtx.vout.size())
        ? &wtx.vout[idx].scriptPubKey
        : nullptr;
    if (pindex != nullptr && !fLedgerAttributed) {
        if (wtx.IsCoinBase() && idx == 0 &&
            (type == TransactionRecord::Generated || type == TransactionRecord::MNReward)) {
            type = (pOutScript && IsKnownMasternodePayoutScript(pwalletMain, *pOutScript))
                ? TransactionRecord::MNReward
                : TransactionRecord::Generated;
        } else if (type == TransactionRecord::MNReward ||
                   type == TransactionRecord::LlmqReward ||
                   type == TransactionRecord::AdamReward) {
            type = ClassifyRewardType(pindex->nHeight, credit, pOutScript, pwalletMain);
        }
    }

    // Determine transaction status

    // Update time if needed
    int64_t nTxTime = wtx.GetTxTime();
    if (time != nTxTime) time = nTxTime;

    // Sort order, unrecorded transactions sort to the top (abandoned transactions sort to the bottom)
    status.sortKey = strprintf("%010d-%01d-%010u-%03d-%02d",
        (pindex ? pindex->nHeight : (wtx.isAbandoned() ? 0 : std::numeric_limits<int>::max())),
        (wtx.IsCoinBase() ? 1 : 0),
        time,
        idx,
        subIdx);

    bool fConflicted = false;
    int depth = 0;
    bool isTrusted = wtx.IsTrusted(depth, fConflicted);
    int nBlocksToMaturity = (wtx.IsCoinBase() || wtx.IsCoinStake()) ? std::max(0, (Params().GetConsensus().nCoinbaseMaturity + 1) - depth) : 0;
    const bool fSyncing = IsInitialBlockDownload();

    status.countsForBalance = isTrusted && !(nBlocksToMaturity > 0);
    status.cur_num_blocks = chainHeight;
    status.depth = depth;
    status.fSyncing = fSyncing;
    status.fAbandoned = wtx.isAbandoned();

    if (!IsFinalTx(wtx, chainHeight + 1)) {
        if (wtx.nLockTime < LOCKTIME_THRESHOLD) {
            status.status = TransactionStatus::OpenUntilBlock;
            status.open_for = wtx.nLockTime - chainHeight;
        } else {
            status.status = TransactionStatus::OpenUntilDate;
            status.open_for = wtx.nLockTime;
        }
    }
    // For generated transactions, determine maturity
    else if (type == TransactionRecord::Generated ||
            type == TransactionRecord::StakeMint ||
            type == TransactionRecord::MNReward ||
            type == TransactionRecord::LlmqReward ||
            type == TransactionRecord::AdamReward) {

        if (nBlocksToMaturity > 0) {
            status.status = TransactionStatus::Immature;
            status.matures_in = nBlocksToMaturity;

            if (status.depth < 0 || fConflicted) {
                status.status = TransactionStatus::NotAccepted;
            }
        } else {
            status.status = TransactionStatus::Confirmed;
            status.matures_in = 0;
        }
    } else {
        if ((status.depth < 0 || fConflicted) && !fSyncing && (status.depth < 0 || wtx.isAbandoned())) {
            status.status = TransactionStatus::Conflicted;
        } else if (status.depth <= 0) {
            status.status = TransactionStatus::Unconfirmed;
        } else if (status.depth < RecommendedNumConfirmations) {
            status.status = TransactionStatus::Confirming;
        } else {
            status.status = TransactionStatus::Confirmed;
        }
    }
}

bool TransactionRecord::statusUpdateNeeded()
{
    AssertLockHeld(cs_main);
    int chainHeight = chainActive.Height();
    if (status.fSyncing && !IsInitialBlockDownload())
        return true;
    if (status.cur_num_blocks == chainHeight)
        return false;
    if (status.status == TransactionStatus::Confirmed && chainHeight > status.cur_num_blocks && status.cur_num_blocks > 0) {
        status.depth += (chainHeight - status.cur_num_blocks);
        status.cur_num_blocks = chainHeight;
        return false;
    }
    return true;
}

QString TransactionRecord::getTxID() const
{
    return QString::fromStdString(hash.ToString());
}

int TransactionRecord::getOutputIndex() const
{
    return idx;
}

bool TransactionRecord::isCoinStake() const
{
    return (type == TransactionRecord::StakeMint || type == TransactionRecord::Generated || type == TransactionRecord::MNReward || type == TransactionRecord::LlmqReward || type == TransactionRecord::AdamReward);
}

bool TransactionRecord::isNull() const
{
    return hash.IsNull() || size == 0;
}

std::string TransactionRecord::statusToString(){
    switch (status.status){
        case TransactionStatus::Confirmed:
            return "Confirmed";
        case TransactionStatus::OpenUntilDate:
            return "OpenUntilDate";
        case TransactionStatus::OpenUntilBlock:
            return "OpenUntilBlock";
        case TransactionStatus::Unconfirmed:
            return status.fSyncing ? "Syncing..." : "Unconfirmed";
        case TransactionStatus::Confirming:
            return "Confirming";
        case TransactionStatus::Conflicted:
            if (status.fSyncing) return "Syncing...";
            return status.fAbandoned ? "Abandoned" : "Conflicted";
        case TransactionStatus::Immature:
            return "Immature";
        case TransactionStatus::NotAccepted:
            return "Not Accepted";
        default:
            return "No status";
    }
}
