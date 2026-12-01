// Copyright (c) 2014-2015 The Dash developers
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "masternode-payments.h"
#include "adam.h"
#include "llmq.h"
#include "chainparams.h"
#include "base58.h"
#include "evo/deterministicmns.h"
#include "masternode.h"
#include "masternode-sync.h"
#include "sync.h"
#include "util.h"
#include "utilmoneystr.h"
#include "core_io.h"

#include <limits>
#include <map>

bool IsBlockValueValid(int nHeight, CAmount nExpectedValue, CAmount nMinted)
{
    // No superblock, regular check
    return nMinted <= nExpectedValue;
}

CScript BuildProtocolBurnScript()
{
    return CScript() << OP_RETURN << std::vector<unsigned char>(PROTOCOL_BURN_TAG, PROTOCOL_BURN_TAG + sizeof(PROTOCOL_BURN_TAG));
}

bool IsProtocolBurnScript(const CScript& script)
{
    static const CScript burnScript = BuildProtocolBurnScript();
    return script == burnScript;
}

bool IsUtxoHygieneActive(int nHeight)
{
    return Params().GetConsensus().NetworkUpgradeActive(nHeight, Consensus::UPGRADE_UTXO_HYGIENE);
}

CAmount GetBlockBaseTreasurySplit(int nHeight)
{
    return (nHeight > 1) ? (CMasternode::GetBlockValue(nHeight) * 7 / 100) : 0;
}

CAmount GetEpochBaseTreasuryPayout(int nHeight)
{
    const Consensus::Params& consensus = Params().GetConsensus();
    if (!consensus.NetworkUpgradeActive(nHeight, Consensus::UPGRADE_UTXO_HYGIENE)) {
        return GetBlockBaseTreasurySplit(nHeight);
    }
    const int nInterval = consensus.nTreasuryPayoutInterval;
    if (nHeight <= 1 || nInterval <= 0 || (nHeight % nInterval) != 0) {
        return 0;
    }
    const int nActHeight = consensus.vUpgrades[Consensus::UPGRADE_UTXO_HYGIENE].nActivationHeight;
    const int64_t nStart64 = std::max<int64_t>(std::max<int64_t>(nActHeight, 2), (int64_t)nHeight - (int64_t)nInterval + 1);
    if (nStart64 > nHeight) {
        return 0;
    }
    unsigned __int128 sum128 = 0;
    int64_t h = nStart64;
    while (h <= nHeight) {
        const int64_t period = (h - 2) / 259200;
        const int64_t periodEnd = std::min<int64_t>(nHeight, 2 + (period + 1) * 259200 - 1);
        const CAmount valStart = CMasternode::GetBlockValue((int)h);
        const CAmount valEnd = CMasternode::GetBlockValue((int)periodEnd);
        if (valStart == valEnd) {
            const CAmount perBlockSplit = (valStart * 7) / 100;
            sum128 += (unsigned __int128)perBlockSplit * (unsigned __int128)(periodEnd - h + 1);
        } else {
            for (int64_t subH = h; subH <= periodEnd; ++subH) {
                sum128 += (unsigned __int128)GetBlockBaseTreasurySplit((int)subH);
            }
        }
        h = periodEnd + 1;
    }
    if (sum128 > (unsigned __int128)consensus.nMaxMoneyOut) {
        return consensus.nMaxMoneyOut;
    }
    return (CAmount)sum128;
}

CAmount GetExpectedBlockMintLimit(int nHeight, const CModelDBlockAccounting* pAccounting)
{
    const CAmount nBlockValActual = CMasternode::GetBlockValue(nHeight);
    const bool fRewardLedger = (pAccounting && pAccounting->fRewardLedgerActive) || rewardledger::IsRewardLedgerActive(nHeight);
    if (!IsUtxoHygieneActive(nHeight) && !fRewardLedger) {
        return nBlockValActual;
    }
    const CAmount nBaseTreasury = GetBlockBaseTreasurySplit(nHeight);
    const CAmount nEpochTreasury = GetEpochBaseTreasuryPayout(nHeight);
    __int128 limit128 = (__int128)nBlockValActual - (__int128)nBaseTreasury + (__int128)nEpochTreasury;
    if (pAccounting && pAccounting->fRewardLedgerActive) {
        if (pAccounting->fHasModelDPayment) {
            limit128 -= (__int128)pAccounting->nTotalDeferredCredits;
        }
        limit128 += (__int128)pAccounting->flushes.nTotalFlushed + (__int128)pAccounting->flushes.nTotalDustBurned;
    }
    return (limit128 > 0) ? (CAmount)limit128 : 0;
}

static void CoalescePayments(
    const std::vector<std::pair<CScript, CAmount>>& vIn,
    std::vector<std::pair<CScript, CAmount>>& vOut)
{
    vOut.clear();
    std::map<CScript, size_t> scriptToIdx;
    for (const auto& entry : vIn) {
        if (entry.first.empty() || entry.second <= 0) {
            continue;
        }
        auto it = scriptToIdx.find(entry.first);
        if (it == scriptToIdx.end()) {
            scriptToIdx.emplace(entry.first, vOut.size());
            vOut.push_back(entry);
        } else {
            const __int128 combined = (__int128)vOut[it->second].second + (__int128)entry.second;
            assert(combined <= (__int128)std::numeric_limits<CAmount>::max());
            vOut[it->second].second = (CAmount)combined;
        }
    }
}

static void AppendDip3OrDirectPayment(
    const dip3::CDeterministicMNList* pDip3List,
    const CPubKey& ownerKey,
    const CScript& fallbackScript,
    CAmount nTotalAmt,
    std::vector<std::pair<CScript, CAmount>>& vOut)
{
    if (nTotalAmt <= 0) return;
    if (pDip3List && ownerKey.IsValid()) {
        const dip3::CDeterministicMN* dmn = pDip3List->GetMNByOwner(ownerKey);
        if (dmn && !dmn->state.scriptPayout.empty()) {
            if (dmn->state.nOperatorReward > 0 && dmn->state.nOperatorReward <= 10000 &&
                !dmn->state.scriptOperatorPayout.empty()) {
                CTxDestination opDest;
                if (ExtractDestination(dmn->state.scriptOperatorPayout, opDest)) {
                    CAmount nOpAmt = (CAmount)(((__int128)nTotalAmt * dmn->state.nOperatorReward) / 10000);
                    CAmount nOwnerAmt = nTotalAmt - nOpAmt;
                    if (nOwnerAmt > 0) {
                        vOut.push_back(std::make_pair(dmn->state.scriptPayout, nOwnerAmt));
                    }
                    if (nOpAmt > 0) {
                        vOut.push_back(std::make_pair(dmn->state.scriptOperatorPayout, nOpAmt));
                    }
                    return;
                }
            }
            vOut.push_back(std::make_pair(dmn->state.scriptPayout, nTotalAmt));
            return;
        }
    }
    if (!fallbackScript.empty()) {
        vOut.push_back(std::make_pair(fallbackScript, nTotalAmt));
    }
}

static bool GetModelDPassiveMasternodePayee(int nBlockHeight, const CBlockIndex* pindexPrev, CScript& payeeOut, const CCoinsViewCache* pView = nullptr, CPubKey* pWinnerOwnerOut = nullptr)
{
    payeeOut.clear();
    if (pWinnerOwnerOut) *pWinnerOwnerOut = CPubKey();
    if (!pindexPrev) return false;
    const CCoinsViewCache* coinsView = pView ? pView : pcoinsTip;

    std::vector<std::pair<COutPoint, CPubKey>> vActiveMns;
    dip3::CDeterministicMNList mnList;
    const bool fUseDip3 = (deterministicMNManager != nullptr);
    {
        LOCK(cs_main);
        std::set<COutPoint> seenOutpoints;
        if (fUseDip3) {
            mnList = deterministicMNManager->GetListForBlock(pindexPrev);
            for (const auto& dmn : mnList.GetValidMNs()) {
                if (dmn.state.pubKeyOwner.IsValid() && seenOutpoints.insert(dmn.collateralOutpoint).second) {
                    vActiveMns.push_back(std::make_pair(dmn.collateralOutpoint, dmn.state.pubKeyOwner));
                }
            }
        }
        std::sort(vActiveMns.begin(), vActiveMns.end());
        if (!vActiveMns.empty()) {
            uint256 seed = GetAdamSeed(pindexPrev);
            size_t winIdx = seed.GetUint64(0) % vActiveMns.size();
            const COutPoint& winOutpoint = vActiveMns[winIdx].first;
            const CPubKey& winOwner = vActiveMns[winIdx].second;
            if (pWinnerOwnerOut) *pWinnerOwnerOut = winOwner;
            if (fUseDip3) {
                const dip3::CDeterministicMN* dmn = mnList.GetMNByCollateral(winOutpoint);
                if (dmn && !dmn->state.scriptPayout.empty()) {
                    payeeOut = dmn->state.scriptPayout;
                    return true;
                }
            }
            if (coinsView) {
                Coin coin;
                if (coinsView->GetCoin(winOutpoint, coin) && !coin.IsSpent() &&
                    coin.out.nValue == CMasternode::GetMasternodeNodeCollateral(nBlockHeight)) {
                    payeeOut = coin.out.scriptPubKey;
                    return true;
                }
            }
        }
    }

    std::vector<CPubKey> vOnChainPool = GetAdamMinerPool(nBlockHeight - 1, coinsView);
    if (vOnChainPool.empty()) return false;
    uint256 seed = GetAdamSeed(pindexPrev);
    size_t winIdx = seed.GetUint64(0) % vOnChainPool.size();
    const CPubKey& winKey = vOnChainPool[winIdx];
    if (pWinnerOwnerOut) *pWinnerOwnerOut = winKey;
    if (fUseDip3) {
        const dip3::CDeterministicMN* dmn = mnList.GetMNByOwner(winKey);
        if (dmn && !dmn->state.scriptPayout.empty()) {
            payeeOut = dmn->state.scriptPayout;
            return true;
        }
    }
    if (winKey.IsValid()) {
        payeeOut = GetScriptForDestination(winKey.GetID());
        return true;
    }
    return false;
}

static void ComputeModelDValidatorSeatPayments(
    int nBlockHeight,
    CAmount nBlockVal,
    CAmount nPartSplitTotal,
    const std::vector<CPubKey>& vCommitteeMiners,
    const std::vector<CPubKey>& vSolvedMiners,
    const CCoinsViewCache* coinsView,
    const CBlockIndex* pindexPrev,
    std::vector<std::pair<CScript, CAmount>>& vPaymentsOut,
    CAmount& nPaidPartTotalOut)
{
    vPaymentsOut.clear();
    nPaidPartTotalOut = 0;

    dip3::CDeterministicMNList dip3List;
    const dip3::CDeterministicMNList* pDip3List = nullptr;
    if (deterministicMNManager && pindexPrev) {
        dip3List = deterministicMNManager->GetListForBlock(pindexPrev);
        pDip3List = &dip3List;
    }

    auto resolveValidatorPayeeScript = [&](const CPubKey& minerKey) -> CScript {
        if (pDip3List && minerKey.IsValid()) {
            const dip3::CDeterministicMN* dmn = pDip3List->GetMNByOwner(minerKey);
            if (dmn && !dmn->state.scriptPayout.empty()) {
                return dmn->state.scriptPayout;
            }
        }
        if (minerKey.IsValid()) {
            return GetScriptForDestination(minerKey.GetID());
        }
        return CScript();
    };

    const size_t nCommitteeSlots = std::max<size_t>(1, vCommitteeMiners.size());
    const CAmount nSeatBase = nPartSplitTotal / (CAmount)nCommitteeSlots;
    const CAmount nSeatRem = nPartSplitTotal % (CAmount)nCommitteeSlots;
    for (size_t idx = 0; idx < vSolvedMiners.size(); ++idx) {
        const CPubKey& minerKey = vSolvedMiners[idx];
        CScript minerScript = resolveValidatorPayeeScript(minerKey);
        if (!minerScript.empty() || (pDip3List && minerKey.IsValid() && pDip3List->GetMNByOwner(minerKey) != nullptr)) {
            const bool fGiveRem = (vSolvedMiners.size() >= nCommitteeSlots) && (idx + 1 == vSolvedMiners.size());
            const CAmount amt = nSeatBase + (fGiveRem ? nSeatRem : 0);
            AppendDip3OrDirectPayment(pDip3List, minerKey, minerScript, amt, vPaymentsOut);
            nPaidPartTotalOut += amt;
        }
    }
}

static CScript ResolveCollateralOrPubKeyScript(
    const CPubKey& pubKey,
    const COutPoint* pPreferOutpoint,
    int nBlockHeight,
    const CCoinsViewCache* coinsView)
{
    if (coinsView) {
        LOCK(cs_main);
        Coin coin;
        const CAmount nColAmt = CMasternode::GetMasternodeNodeCollateral(nBlockHeight);
        if (pPreferOutpoint && !pPreferOutpoint->IsNull() &&
            coinsView->GetCoin(*pPreferOutpoint, coin) && !coin.IsSpent() &&
            coin.out.nValue == nColAmt) {
            return coin.out.scriptPubKey;
        }
    }
    if (pubKey.IsValid()) {
        return GetScriptForDestination(pubKey.GetID());
    }
    return CScript();
}

bool IsLlmqReceiptRequired(int nBlockHeight, const CBlockIndex* pindexPrev, dip3::CDeterministicMNList* pPrevDip3Out)
{
    const Consensus::Params& consensus = Params().GetConsensus();
    if (!consensus.NetworkUpgradeActive(nBlockHeight, Consensus::UPGRADE_LLMQ_RECEIPT)) {
        return false;
    }
    if (!pindexPrev || !pindexPrev->pprev) {
        return false;
    }
    const int nPrevHeight = nBlockHeight - 1;
    if (!IsModelDActive(nPrevHeight)) {
        return false;
    }
    if (!Params().IsRegTestNet() && nPrevHeight <= consensus.nAdamQuorumEnforcementHeight) {
        return false;
    }
    if (!deterministicMNManager || !pindexPrev->pprev->phashBlock ||
        !deterministicMNManager->HasListForBlock(pindexPrev->pprev->GetBlockHash())) {
        return false;
    }
    dip3::CDeterministicMNList prevList = deterministicMNManager->GetListForBlock(pindexPrev->pprev);
    if (prevList.GetValidMNs().size() < 5) {
        return false;
    }
    if (pPrevDip3Out) {
        *pPrevDip3Out = std::move(prevList);
    }
    return true;
}

static void ComputeModelDLlmqPayments(
    int nBlockHeight,
    const CBlockIndex* pindexPrev,
    const CCoinsViewCache* coinsView,
    const dip3::CDeterministicMNList* pDip3List,
    CAmount nLLMQSplitTotal,
    std::vector<std::pair<CScript, CAmount>>& vLlmqPaymentsOut,
    CAmount& nPaidLlmqTotalOut,
    const llmq::CQuorum* pReceiptQuorumPrev = nullptr,
    const dip3::CDeterministicMNList* pPrevDip3List = nullptr,
    const llmq::CQuorumSignature* pReceiptSig = nullptr)
{
    vLlmqPaymentsOut.clear();
    nPaidLlmqTotalOut = 0;

    if (pReceiptQuorumPrev != nullptr && pReceiptSig != nullptr) {
        const size_t nQuorumCount = pReceiptQuorumPrev->members.size();
        if (nQuorumCount == 0) {
            return;
        }
        std::vector<size_t> vSignedIndices = pReceiptSig->GetSignerIndices(nQuorumCount);
        if (vSignedIndices.empty()) {
            return;
        }
        const CAmount nLLMQPaymentPerMember = nLLMQSplitTotal / (CAmount)nQuorumCount;
        const CAmount nLLMQRemainder = nLLMQSplitTotal % (CAmount)nQuorumCount;
        for (size_t pos = 0; pos < vSignedIndices.size(); ++pos) {
            const llmq::CQuorumMember& member = pReceiptQuorumPrev->members[vSignedIndices[pos]];
            const dip3::CDeterministicMNList* pRoutingList = nullptr;
            if (pDip3List && member.pubKeyMasternode.IsValid() && pDip3List->GetMNByOwner(member.pubKeyMasternode) != nullptr) {
                pRoutingList = pDip3List;
            } else if (pPrevDip3List && member.pubKeyMasternode.IsValid() && pPrevDip3List->GetMNByOwner(member.pubKeyMasternode) != nullptr) {
                pRoutingList = pPrevDip3List;
            }
            CScript fallbackScript = ResolveCollateralOrPubKeyScript(member.pubKeyMasternode, &member.collateralOutpoint, nBlockHeight, coinsView);
            if (!fallbackScript.empty() || pRoutingList != nullptr) {
                const bool fGiveRem = (vSignedIndices.size() == nQuorumCount) && (pos + 1 == vSignedIndices.size());
                const CAmount memberAmt = nLLMQPaymentPerMember + (fGiveRem ? nLLMQRemainder : 0);
                AppendDip3OrDirectPayment(pRoutingList, member.pubKeyMasternode, fallbackScript, memberAmt, vLlmqPaymentsOut);
                nPaidLlmqTotalOut += memberAmt;
            }
        }
        return;
    }

    // Witness-isolated deterministic header-committed full-quorum distribution (pre-UPGRADE_LLMQ_RECEIPT or bootstrap < 5 MNs).
    llmq::CQuorum quorum = llmq::GetActiveQuorum(nBlockHeight, pindexPrev, coinsView);
    std::vector<std::pair<CPubKey, CScript>> vLlmqBasePayees;
    for (const auto& member : quorum.members) {
        CScript fallbackScript = ResolveCollateralOrPubKeyScript(member.pubKeyMasternode, &member.collateralOutpoint, nBlockHeight, coinsView);
        if (!fallbackScript.empty() || (pDip3List && member.pubKeyMasternode.IsValid() && pDip3List->GetMNByOwner(member.pubKeyMasternode) != nullptr)) {
            vLlmqBasePayees.push_back(std::make_pair(member.pubKeyMasternode, fallbackScript));
        }
    }
    if (!vLlmqBasePayees.empty()) {
        const CAmount nLLMQPaymentPerMember = nLLMQSplitTotal / (CAmount)vLlmqBasePayees.size();
        const CAmount nLLMQRemainder = nLLMQSplitTotal % (CAmount)vLlmqBasePayees.size();
        for (size_t idx = 0; idx < vLlmqBasePayees.size(); ++idx) {
            const CAmount memberAmt = nLLMQPaymentPerMember + (idx == vLlmqBasePayees.size() - 1 ? nLLMQRemainder : 0);
            AppendDip3OrDirectPayment(pDip3List, vLlmqBasePayees[idx].first, vLlmqBasePayees[idx].second, memberAmt, vLlmqPaymentsOut);
            nPaidLlmqTotalOut += memberAmt;
        }
    }
}

static bool MatchExpectedPayees(
    const CTransaction& txNew,
    std::vector<bool>& vOutUsed,
    const std::vector<std::pair<CScript, CAmount>>& vExpected,
    const char* pszLabel,
    bool fLogMissing)
{
    for (size_t idx = 0; idx < vExpected.size(); ++idx) {
        const CScript& expectedScript = vExpected[idx].first;
        const CAmount expectedAmt = vExpected[idx].second;
        bool found = false;
        if (!expectedScript.empty()) {
            for (size_t outIdx = 0; outIdx < txNew.vout.size(); ++outIdx) {
                if (!vOutUsed[outIdx] &&
                    txNew.vout[outIdx].scriptPubKey == expectedScript &&
                    txNew.vout[outIdx].nValue == expectedAmt) {
                    vOutUsed[outIdx] = true;
                    found = true;
                    break;
                }
            }
        }
        if (!found) {
            if (fLogMissing) {
                LogPrintf("IsBlockPayeeValid : Missing %s payment of %s to script %s\n",
                          pszLabel, FormatMoney(expectedAmt).c_str(), HexStr(expectedScript).c_str());
            }
            return false;
        }
    }
    return true;
}

namespace {

struct EvaluatedModelDBlock {
    bool fPoS{false};
    bool fUtxoHygiene{false};
    bool fRewardLedgerActive{false};
    const CTransaction* pTxNew{nullptr};
    CBlockIndex* pindexPrev{nullptr};

    CAmount nBlockValActual{0};
    CAmount nTreasurySplit{0};
    CAmount nBlockVal{0};
    CAmount nMNSplit{0};
    CAmount nLLMQSplitTotal{0};
    CAmount nPartSplitTotal{0};
    CAmount nUnclaimedPartSplit{0};

    bool hasModelDPayment{false};
    bool hasActiveValidatorSplit{false};
    bool fRequireCoordPosPayment{false};
    bool fRequireLlmqReceipt{false};
    size_t nReceiptOutIdx{std::numeric_limits<size_t>::max()};

    std::vector<std::pair<CScript, CAmount>> vPassiveMnPayments;
    std::vector<std::pair<CScript, CAmount>> vLlmqPayments;
    std::vector<std::pair<CScript, CAmount>> vExpectedPartPayments;
    std::vector<std::vector<std::pair<CScript, CAmount>>> vEligibleCoordPayOptions;
};

bool EvaluateBlockModelDSplits(
    const CBlock& block,
    int nBlockHeight,
    const CBlockIndex* pindexPrevOverride,
    const CCoinsViewCache* pView,
    EvaluatedModelDBlock& out,
    bool fLogErrors,
    std::string* pStrErrOut)
{
    LOCK(cs_main);
    const CCoinsViewCache* coinsView = pView ? pView : pcoinsTip;
    out = EvaluatedModelDBlock();
    out.fPoS = block.IsProofOfStake();
    out.fUtxoHygiene = IsUtxoHygieneActive(nBlockHeight);
    out.fRewardLedgerActive = rewardledger::IsRewardLedgerActive(nBlockHeight);

    if (nBlockHeight > 1 || IsAdamValidatorSplitActive(nBlockHeight)) {
        if (block.vtx.size() < (out.fPoS ? 2 : 1)) {
            if (pStrErrOut) *pStrErrOut = "missing-coinbase-or-coinstake";
            return false;
        }
    }
    out.pTxNew = (block.vtx.size() >= (out.fPoS ? 2 : 1)) ? &(out.fPoS ? block.vtx[1] : block.vtx[0]) : nullptr;

    if (pindexPrevOverride) {
        out.pindexPrev = const_cast<CBlockIndex*>(pindexPrevOverride);
    } else if (IsAdamValidatorSplitActive(nBlockHeight) && (g_fAdamStateInitialized || Params().IsRegTestNet())) {
        auto it = mapBlockIndex.find(block.hashPrevBlock);
        if (it != mapBlockIndex.end()) {
            out.pindexPrev = it->second;
        }
    }

    out.nBlockValActual = CMasternode::GetBlockValue(nBlockHeight);
    out.nTreasurySplit = (nBlockHeight > 1) ? (out.nBlockValActual * 7 / 100) : 0;
    out.nBlockVal = out.nBlockValActual - out.nTreasurySplit;
    out.nMNSplit = out.nBlockVal * 10 / 100;
    out.nLLMQSplitTotal = out.nBlockVal * 10 / 100;
    out.nPartSplitTotal = out.nBlockVal * 60 / 100;

    CScript expectedMnPayee;
    CPubKey passiveWinnerOwner;
    out.hasModelDPayment = IsModelDActive(nBlockHeight) &&
        (g_fAdamStateInitialized || Params().IsRegTestNet()) &&
        out.pindexPrev &&
        GetModelDPassiveMasternodePayee(nBlockHeight, out.pindexPrev, expectedMnPayee, coinsView, &passiveWinnerOwner);

    dip3::CDeterministicMNList dip3List;
    const dip3::CDeterministicMNList* pDip3List = nullptr;
    if (deterministicMNManager && out.pindexPrev) {
        dip3List = deterministicMNManager->GetListForBlock(out.pindexPrev);
        pDip3List = &dip3List;
    }

    if (out.hasModelDPayment) {
        CAmount nPaidLlmqTotal = 0;
        AppendDip3OrDirectPayment(pDip3List, passiveWinnerOwner, expectedMnPayee, out.nMNSplit, out.vPassiveMnPayments);

        dip3::CDeterministicMNList prevDip3List;
        out.fRequireLlmqReceipt = IsLlmqReceiptRequired(nBlockHeight, out.pindexPrev, &prevDip3List);
        if (out.fRequireLlmqReceipt) {
            if (!out.pTxNew) {
                if (pStrErrOut) *pStrErrOut = "missing-txnew-for-ktlq";
                return false;
            }
            llmq::CQuorumSignature qsigReceipt;
            bool fFoundReceipt = false;
            if (!llmq::ExtractLlmqReceiptFromTx(*out.pTxNew, qsigReceipt, fFoundReceipt, &out.nReceiptOutIdx) || !fFoundReceipt) {
                if (fLogErrors) {
                    LogPrintf("%s : Missing or malformed KTLQ receipt in block %s (height %d)\n",
                              __func__, block.GetHash().ToString().c_str(), nBlockHeight);
                }
                if (pStrErrOut) *pStrErrOut = "missing-or-malformed-ktlq";
                return false;
            }
            const llmq::CQuorum quorumPrev = llmq::GetActiveQuorum(nBlockHeight - 1, out.pindexPrev->pprev, nullptr);
            if (quorumPrev.members.empty() ||
                !qsigReceipt.Verify(out.pindexPrev->GetBlockHash(), quorumPrev, out.pindexPrev->pprev, BLSDomain::LLMQ_BLOCK, out.pindexPrev->nHeight)) {
                if (fLogErrors) {
                    LogPrintf("%s : Invalid KTLQ receipt quorum signature in block %s (height %d)\n",
                              __func__, block.GetHash().ToString().c_str(), nBlockHeight);
                }
                if (pStrErrOut) *pStrErrOut = "invalid-ktlq-signature";
                return false;
            }
            ComputeModelDLlmqPayments(
                nBlockHeight, out.pindexPrev, coinsView, pDip3List, out.nLLMQSplitTotal,
                out.vLlmqPayments, nPaidLlmqTotal, &quorumPrev, &prevDip3List, &qsigReceipt);
        } else {
            ComputeModelDLlmqPayments(nBlockHeight, out.pindexPrev, coinsView, pDip3List, out.nLLMQSplitTotal, out.vLlmqPayments, nPaidLlmqTotal);
        }

        uint256 hashAdamSeed = GetAdamSeed(out.pindexPrev);
        std::vector<CPubKey> vMiners;
        std::vector<CPubKey> vStandbyMiners;
        CPubKey coordinator;
        SelectAdamNodes(hashAdamSeed, Params().GetConsensus(), vMiners, coordinator, nBlockHeight, coinsView, &vStandbyMiners);

        out.hasActiveValidatorSplit = true;
        const std::vector<CPubKey>& vBlockCommittee = block.vAdamMiners;
        std::vector<std::vector<unsigned char>> vBlockCommitteeSols(
            block.vAdamSolutions.begin(),
            block.vAdamSolutions.begin() + std::min(block.vAdamSolutions.size(), vBlockCommittee.size()));

        const int64_t nBlockTimeDiff = std::max<int64_t>(0, block.GetBlockTime() - out.pindexPrev->GetBlockTime());
        if (!vBlockCommittee.empty() && vBlockCommittee != vMiners) {
            if (!ValidateAdamCommitteeForTime(
                    block.hashPrevBlock, hashAdamSeed, nBlockHeight, nBlockTimeDiff,
                    block.nBits, block.nVersion, vBlockCommittee, vBlockCommitteeSols,
                    vMiners, vStandbyMiners, nullptr, nullptr, coinsView)) {
                if (fLogErrors) {
                    LogPrintf("%s : Invalid standby validator substitution in block %s\n", __func__, block.GetHash().ToString().c_str());
                }
                if (pStrErrOut) *pStrErrOut = "invalid-standby-substitution";
                return false;
            }
        }

        std::vector<CPubKey> vActivePartMiners;
        for (size_t i = 0; i < vMiners.size(); ++i) {
            const CPubKey& seatMiner = (i < vBlockCommittee.size() && vBlockCommittee[i].IsValid()) ? vBlockCommittee[i] : vMiners[i];
            if (i < vBlockCommitteeSols.size() && !vBlockCommitteeSols[i].empty()) {
                int standbyPoolIdx = -1;
                if (seatMiner != vMiners[i]) {
                    for (size_t s = 0; s < vStandbyMiners.size(); ++s) {
                        if (vStandbyMiners[s] == seatMiner) {
                            standbyPoolIdx = (int)vMiners.size() + (int)s;
                            break;
                        }
                    }
                }
                if (VerifyAdamSolution(block.hashPrevBlock, hashAdamSeed, seatMiner, vBlockCommitteeSols[i], block.nBits, block.nVersion, nBlockHeight, (int)i, coinsView) ||
                    (standbyPoolIdx >= 0 && VerifyAdamSolution(block.hashPrevBlock, hashAdamSeed, seatMiner, vBlockCommitteeSols[i], block.nBits, block.nVersion, nBlockHeight, standbyPoolIdx, coinsView))) {
                    vActivePartMiners.push_back(seatMiner);
                }
            }
        }

        CAmount nPaidPartTotal = 0;
        ComputeModelDValidatorSeatPayments(
            nBlockHeight, out.nBlockVal, out.nPartSplitTotal, vMiners, vActivePartMiners,
            coinsView, out.pindexPrev, out.vExpectedPartPayments, nPaidPartTotal);

        out.nUnclaimedPartSplit = (out.nPartSplitTotal - nPaidPartTotal) + (out.nLLMQSplitTotal - nPaidLlmqTotal);

        if (out.fPoS) {
            const CAmount nCoordPoSShare = out.nBlockVal * 3 / 100;
            if (nCoordPoSShare > 0) {
                std::vector<CPubKey> vEligibleCoords;
                const bool fAllowRot = (nBlockTimeDiff >= ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS);
                const uint256 hashBlock = block.GetHash();
                auto addCoordCandidate = [&](const CPubKey& k) {
                    if (k.IsValid() && std::find(vEligibleCoords.begin(), vEligibleCoords.end(), k) == vEligibleCoords.end()) {
                        vEligibleCoords.push_back(k);
                    }
                };
                if (!block.vAdamCoordinatorSig.empty()) {
                    if (coordinator.IsValid() && VerifyAdamCoordinatorSig(block, coordinator, &hashBlock, nBlockHeight, out.pindexPrev)) {
                        addCoordCandidate(coordinator);
                    } else if (fAllowRot && !block.vAdamMiners.empty()) {
                        const std::map<CPubKey, std::vector<unsigned char>> emptySolutions;
                        const std::vector<CPubKey>& vFbMiners = !vMiners.empty() ? vMiners : block.vAdamMiners;
                        CPubKey activeFb, prevFb;
                        int rotIdx = 0;
                        if (GetAdamFallbackCoordinatorForSlot(hashAdamSeed, nBlockHeight, nBlockTimeDiff, vFbMiners, emptySolutions, activeFb, prevFb, rotIdx, out.pindexPrev)) {
                            if (activeFb.IsValid() && VerifyAdamCoordinatorSig(block, activeFb, &hashBlock, nBlockHeight, out.pindexPrev)) {
                                addCoordCandidate(activeFb);
                            } else if (prevFb.IsValid() && VerifyAdamCoordinatorSig(block, prevFb, &hashBlock, nBlockHeight, out.pindexPrev)) {
                                addCoordCandidate(prevFb);
                            }
                        }
                    }
                } else {
                    addCoordCandidate(coordinator);
                    if (fAllowRot && !block.vAdamMiners.empty()) {
                        const std::map<CPubKey, std::vector<unsigned char>> emptySolutions;
                        const std::vector<CPubKey>& vFbMiners = !vMiners.empty() ? vMiners : block.vAdamMiners;
                        CPubKey activeFb, prevFb;
                        int rotIdx = 0;
                        if (GetAdamFallbackCoordinatorForSlot(hashAdamSeed, nBlockHeight, nBlockTimeDiff, vFbMiners, emptySolutions, activeFb, prevFb, rotIdx, out.pindexPrev)) {
                            addCoordCandidate(activeFb);
                            addCoordCandidate(prevFb);
                        }
                    }
                }
                for (const auto& ck : vEligibleCoords) {
                    std::vector<std::pair<CScript, CAmount>> vOpt;
                    CScript fbScript = ResolveCollateralOrPubKeyScript(ck, nullptr, nBlockHeight, coinsView);
                    AppendDip3OrDirectPayment(pDip3List, ck, fbScript, nCoordPoSShare, vOpt);
                    if (!vOpt.empty()) {
                        out.vEligibleCoordPayOptions.push_back(std::move(vOpt));
                    }
                }
                out.fRequireCoordPosPayment = coordinator.IsValid() || !out.vEligibleCoordPayOptions.empty();
            }
        }
    }

    return true;
}

} // namespace

bool ComputeBlockRewardLedgerAccounting(
    const CBlock& block,
    int nBlockHeight,
    const CBlockIndex* pindexPrev,
    const CCoinsViewCache* pView,
    CModelDBlockAccounting& out,
    const rewardledger::CRewardLedgerManager* pLedger,
    bool fIncludeFlushes,
    std::string* pStrErrOut)
{
    out = CModelDBlockAccounting();
    EvaluatedModelDBlock eval;
    if (!EvaluateBlockModelDSplits(block, nBlockHeight, pindexPrev, pView, eval, false, pStrErrOut)) {
        return false;
    }

    out.fRewardLedgerActive = eval.fRewardLedgerActive;
    out.fHasModelDPayment = eval.hasModelDPayment;
    out.nBaseTreasurySplit = eval.nTreasurySplit;
    out.nEpochTreasuryPayout = (eval.fUtxoHygiene || eval.fRewardLedgerActive)
        ? GetEpochBaseTreasuryPayout(nBlockHeight)
        : eval.nTreasurySplit;

    const bool hasBurn = eval.fRewardLedgerActive || eval.fUtxoHygiene || !Params().GetConsensus().mBurnAddresses.empty();
    out.nUnclaimedBurnSplit = hasBurn ? (eval.nUnclaimedPartSplit / 2) : 0;
    out.nUnclaimedTreasurySplit = eval.nUnclaimedPartSplit - out.nUnclaimedBurnSplit;

    if (eval.fRewardLedgerActive && eval.hasModelDPayment) {
        std::vector<std::pair<CScript, CAmount>> vRawCredits;
        vRawCredits.insert(vRawCredits.end(), eval.vPassiveMnPayments.begin(), eval.vPassiveMnPayments.end());
        vRawCredits.insert(vRawCredits.end(), eval.vLlmqPayments.begin(), eval.vLlmqPayments.end());
        vRawCredits.insert(vRawCredits.end(), eval.vExpectedPartPayments.begin(), eval.vExpectedPartPayments.end());
        if (eval.fPoS && eval.fRequireCoordPosPayment) {
            if (eval.vEligibleCoordPayOptions.empty()) {
                if (pStrErrOut) *pStrErrOut = "missing-pos-coordinator-signature";
                return false;
            }
            vRawCredits.insert(vRawCredits.end(), eval.vEligibleCoordPayOptions[0].begin(), eval.vEligibleCoordPayOptions[0].end());
        }
        if (out.nUnclaimedTreasurySplit > 0) {
            const CScript treasuryScript = GetScriptForDestination(DecodeDestination(Params().DeveloperFundAddress()));
            vRawCredits.emplace_back(treasuryScript, out.nUnclaimedTreasurySplit);
        }
        CoalescePayments(vRawCredits, out.vCreditedPayments);
        for (const auto& item : out.vCreditedPayments) {
            out.nTotalDeferredCredits += item.second;
        }
    }

    if (eval.fRewardLedgerActive && fIncludeFlushes && pLedger) {
        pLedger->SelectFlushesForHeight(nBlockHeight, out.flushes);
    }
    out.nTotalProtocolBurn = out.nUnclaimedBurnSplit + out.flushes.nTotalDustBurned;
    return true;
}

bool IsBlockPayeeValid(const CBlock& block, int nBlockHeight, const CCoinsViewCache* pView)
{
    LOCK(cs_main);
    EvaluatedModelDBlock eval;
    if (!EvaluateBlockModelDSplits(block, nBlockHeight, nullptr, pView, eval, true, nullptr)) {
        return false;
    }

    const bool fPoS = eval.fPoS;
    const bool fUtxoHygiene = eval.fUtxoHygiene;
    const bool fRewardLedger = eval.fRewardLedgerActive;
    const CTransaction* pTxNew = eval.pTxNew;
    const CBlockIndex* pindexPrev = eval.pindexPrev;
    const CAmount nBlockValActual = eval.nBlockValActual;
    const CAmount nTreasurySplit = eval.nTreasurySplit;
    const CAmount nBlockVal = eval.nBlockVal;
    const CAmount nMNSplit = eval.nMNSplit;
    const CAmount nLLMQSplitTotal = eval.nLLMQSplitTotal;
    const CAmount nPartSplitTotal = eval.nPartSplitTotal;
    const CAmount nUnclaimedPartSplit = eval.nUnclaimedPartSplit;
    const bool hasModelDPayment = eval.hasModelDPayment;

    rewardledger::CRewardFlushSelection ledgerFlushes;
    if (fRewardLedger && rewardLedgerManager) {
        rewardLedgerManager->SelectFlushesForHeight(nBlockHeight, ledgerFlushes);
    }

    auto isScheduledFlushOutput = [&](const CTxOut& out) -> bool {
        if (!fRewardLedger) {
            return false;
        }
        for (const auto& fl : ledgerFlushes.vFlushes) {
            if (fl.first == out.scriptPubKey && fl.second == out.nValue) {
                return true;
            }
        }
        return false;
    };

    std::vector<bool> vOutUsed(pTxNew ? pTxNew->vout.size() : 0, false);
    if (eval.fRequireLlmqReceipt && eval.nReceiptOutIdx < vOutUsed.size()) {
        vOutUsed[eval.nReceiptOutIdx] = true;
    }
    if ((fUtxoHygiene || fRewardLedger) && pTxNew && pTxNew->vout.size() > (fPoS ? 1U : 0U)) {
        const size_t nProducerOutIdx = fPoS ? 1 : 0;
        vOutUsed[nProducerOutIdx] = true;
        if (fPoS) {
            for (size_t splitIdx = 2; splitIdx < pTxNew->vout.size(); ++splitIdx) {
                if (pTxNew->vout[splitIdx].scriptPubKey == pTxNew->vout[1].scriptPubKey &&
                    pTxNew->vout[splitIdx].nValue > nBlockValActual &&
                    !isScheduledFlushOutput(pTxNew->vout[splitIdx])) {
                    vOutUsed[splitIdx] = true;
                } else {
                    break;
                }
            }
        }
    }

    // Validate Developer Treasury and Protocol Burn splits for all blocks starting after block 1
    if (nBlockHeight > 1 && pTxNew) {
        const CTransaction& txNew = *pTxNew;
        const bool hasBurn = fRewardLedger || fUtxoHygiene || !Params().GetConsensus().mBurnAddresses.empty();
        const CAmount nUnclaimedBurn = hasBurn ? (nUnclaimedPartSplit / 2) : 0;
        const CAmount nExpectedBurn = nUnclaimedBurn + ledgerFlushes.nTotalDustBurned;
        const CAmount nExpectedTreasury = fRewardLedger
            ? GetEpochBaseTreasuryPayout(nBlockHeight)
            : ((fUtxoHygiene ? GetEpochBaseTreasuryPayout(nBlockHeight) : nTreasurySplit) + (nUnclaimedPartSplit - nUnclaimedBurn));

        // Validate Treasury output
        if (nExpectedTreasury > 0) {
            bool foundTreasury = false;
            CScript treasuryScript = GetScriptForDestination(DecodeDestination(Params().DeveloperFundAddress()));
            for (size_t outIdx = 0; outIdx < txNew.vout.size(); ++outIdx) {
                if (!vOutUsed[outIdx] && txNew.vout[outIdx].scriptPubKey == treasuryScript && txNew.vout[outIdx].nValue == nExpectedTreasury) {
                    vOutUsed[outIdx] = true;
                    foundTreasury = true;
                    break;
                }
            }
            if (!foundTreasury) {
                LogPrintf("%s : Missing or invalid Developer Treasury payment of %s to address %s\n",
                          __func__, FormatMoney(nExpectedTreasury).c_str(), Params().DeveloperFundAddress().c_str());
                return false;
            }
        }

        // Validate automatic Protocol Burn output (50% of nUnclaimedPartSplit + ledger dust prunes)
        if (nExpectedBurn > 0) {
            bool foundBurn = false;
            CScript burnScript;
            std::string strBurnLabel = "OP_RETURN:KTBRN";
            if (fUtxoHygiene || fRewardLedger) {
                burnScript = BuildProtocolBurnScript();
            } else {
                strBurnLabel = Params().GetConsensus().mBurnAddresses.begin()->first;
                burnScript = GetScriptForDestination(DecodeDestination(strBurnLabel));
            }
            for (size_t outIdx = 0; outIdx < txNew.vout.size(); ++outIdx) {
                if (!vOutUsed[outIdx] && txNew.vout[outIdx].scriptPubKey == burnScript && txNew.vout[outIdx].nValue == nExpectedBurn) {
                    vOutUsed[outIdx] = true;
                    foundBurn = true;
                    break;
                }
            }
            if (!foundBurn) {
                LogPrintf("%s : Missing or invalid Protocol Burn payment of %s to %s\n",
                          __func__, FormatMoney(nExpectedBurn).c_str(), strBurnLabel.c_str());
                return false;
            }
        }
    }

    auto validateRewardLedgerFlushes = [&](const CTransaction& txCheck) -> bool {
        if (eval.fRequireCoordPosPayment && eval.vEligibleCoordPayOptions.empty()) {
            LogPrintf("%s : Missing PoS coordinator signature / candidate in block %s\n", __func__, block.GetHash().ToString().c_str());
            return false;
        }
        std::vector<std::pair<CScript, CAmount>> vRemainingFlushes = ledgerFlushes.vFlushes;
        if (!fPoS && !txCheck.vout.empty()) {
            const CAmount nBaseProducer = (eval.hasActiveValidatorSplit && hasModelDPayment)
                ? (nBlockVal - (nMNSplit + nLLMQSplitTotal + nPartSplitTotal))
                : (nBlockValActual - nTreasurySplit);
            for (auto it = vRemainingFlushes.begin(); it != vRemainingFlushes.end(); ++it) {
                if (it->first == txCheck.vout[0].scriptPubKey) {
                    if (txCheck.vout[0].nValue >= nBaseProducer + it->second) {
                        vRemainingFlushes.erase(it);
                    }
                    break;
                }
            }
        }
        return MatchExpectedPayees(txCheck, vOutUsed, vRemainingFlushes, "reward ledger flush", true);
    };

    if (!IsAdamValidatorSplitActive(nBlockHeight)) {
        if (fRewardLedger && !ledgerFlushes.vFlushes.empty()) {
            if (!pTxNew || !validateRewardLedgerFlushes(*pTxNew)) {
                return false;
            }
        }
        return true;
    }

    if (!pTxNew) {
        return false;
    }
    const CTransaction& txNew = *pTxNew;

    // ADAM validator & Model D active/participant payments validation (deterministic on-chain consensus state)
    if (IsAdamValidatorSplitActive(nBlockHeight) && (g_fAdamStateInitialized || Params().IsRegTestNet())) {
        if (!pindexPrev) {
            LogPrintf("%s : Failed to find parent block index for block %s\n", __func__, block.GetHash().ToString().c_str());
            return false;
        } else if (eval.hasActiveValidatorSplit) {
            const size_t nProducerOutIdx = txNew.IsCoinStake() ? 1 : 0;
            if (nProducerOutIdx < vOutUsed.size()) {
                vOutUsed[nProducerOutIdx] = true;
                if (txNew.IsCoinStake()) {
                    for (size_t splitIdx = 2; splitIdx < pTxNew->vout.size(); ++splitIdx) {
                        if (pTxNew->vout[splitIdx].scriptPubKey == pTxNew->vout[1].scriptPubKey &&
                            pTxNew->vout[splitIdx].nValue > nBlockValActual &&
                            !isScheduledFlushOutput(pTxNew->vout[splitIdx])) {
                            vOutUsed[splitIdx] = true;
                        } else {
                            break;
                        }
                    }
                }
            }

            if (fRewardLedger) {
                if (!validateRewardLedgerFlushes(txNew)) {
                    return false;
                }
            } else if (fUtxoHygiene) {
                auto matchCoalesced = [&](const std::vector<std::pair<CScript, CAmount>>& vRaw, std::vector<bool>& vUsed, bool fLogMissing) -> bool {
                    std::vector<std::pair<CScript, CAmount>> vCoalesced;
                    CoalescePayments(vRaw, vCoalesced);
                    if (!fPoS && !txNew.vout.empty()) {
                        const CAmount nBaseProducer = hasModelDPayment
                            ? (nBlockVal - (nMNSplit + nLLMQSplitTotal + nPartSplitTotal))
                            : 0;
                        for (auto it = vCoalesced.begin(); it != vCoalesced.end(); ++it) {
                            if (it->first == txNew.vout[0].scriptPubKey) {
                                if (txNew.vout[0].nValue < nBaseProducer + it->second) {
                                    if (fLogMissing) {
                                        LogPrintf("%s : Underpaid coalesced PoW producer coinbase output (actual=%s vs min=%s)\n",
                                                  __func__, FormatMoney(txNew.vout[0].nValue).c_str(), FormatMoney(nBaseProducer + it->second).c_str());
                                    }
                                    return false;
                                }
                                vCoalesced.erase(it);
                                break;
                            }
                        }
                    }
                    return MatchExpectedPayees(txNew, vUsed, vCoalesced, "coalesced Model D", fLogMissing);
                };

                std::vector<std::pair<CScript, CAmount>> vBaseRaw;
                if (hasModelDPayment) {
                    vBaseRaw.insert(vBaseRaw.end(), eval.vPassiveMnPayments.begin(), eval.vPassiveMnPayments.end());
                    vBaseRaw.insert(vBaseRaw.end(), eval.vLlmqPayments.begin(), eval.vLlmqPayments.end());
                }
                vBaseRaw.insert(vBaseRaw.end(), eval.vExpectedPartPayments.begin(), eval.vExpectedPartPayments.end());

                if (!eval.fRequireCoordPosPayment) {
                    if (!matchCoalesced(vBaseRaw, vOutUsed, true)) {
                        return false;
                    }
                } else {
                    bool foundCoord = false;
                    for (const auto& coordOpt : eval.vEligibleCoordPayOptions) {
                        std::vector<std::pair<CScript, CAmount>> vCombined = vBaseRaw;
                        vCombined.insert(vCombined.end(), coordOpt.begin(), coordOpt.end());
                        std::vector<bool> vTryUsed = vOutUsed;
                        if (matchCoalesced(vCombined, vTryUsed, false)) {
                            vOutUsed = std::move(vTryUsed);
                            foundCoord = true;
                            break;
                        }
                    }
                    if (!foundCoord) {
                        LogPrintf("%s : Missing coalesced PoS coordinator / Model D payment in block %s\n", __func__, block.GetHash().ToString().c_str());
                        return false;
                    }
                }
            } else {
                if (hasModelDPayment) {
                    if (!MatchExpectedPayees(txNew, vOutUsed, eval.vPassiveMnPayments, "passive masternode", true)) {
                        return false;
                    }
                    if (!MatchExpectedPayees(txNew, vOutUsed, eval.vLlmqPayments, "LLMQ", true)) {
                        return false;
                    }
                }

                if (!MatchExpectedPayees(txNew, vOutUsed, eval.vExpectedPartPayments, "validator participant", true)) {
                    return false;
                }

                if (eval.fRequireCoordPosPayment) {
                    bool foundCoord = false;
                    for (const auto& coordOpt : eval.vEligibleCoordPayOptions) {
                        std::vector<bool> vTryUsed = vOutUsed;
                        if (MatchExpectedPayees(txNew, vTryUsed, coordOpt, "PoS coordinator", false)) {
                            vOutUsed = std::move(vTryUsed);
                            foundCoord = true;
                            break;
                        }
                    }
                    if (!foundCoord) {
                        LogPrintf("%s : Missing PoS coordinator payment in block %s\n", __func__, block.GetHash().ToString().c_str());
                        return false;
                    }
                }
            }
        } else if (fRewardLedger && !ledgerFlushes.vFlushes.empty()) {
            if (!validateRewardLedgerFlushes(txNew)) {
                return false;
            }
        }
    }

    return true;
}


void FillBlockPayee(CMutableTransaction& txNew, const CBlockIndex* pindexPrev, bool fProofOfStake, const std::vector<CPubKey>* pvValidMiners, const CPubKey* pCoordinatorKey, const llmq::CQuorumSignature* pPrevQuorumSigOverride)
{
    if (!pindexPrev) return;

    int nHeight = pindexPrev->nHeight + 1;
    const bool fUtxoHygiene = IsUtxoHygieneActive(nHeight);
    const bool fRewardLedger = rewardledger::IsRewardLedgerActive(nHeight);
    rewardledger::CRewardFlushSelection ledgerFlushes;
    if (fRewardLedger && rewardLedgerManager) {
        rewardLedgerManager->SelectFlushesForHeight(nHeight, ledgerFlushes);
    }

    // Calculate Developer Treasury split
    CAmount nBlockValActual = CMasternode::GetBlockValue(nHeight);
    CAmount nTreasurySplit = GetBlockBaseTreasurySplit(nHeight);
    CAmount nUnclaimedPartSplit = 0;

    bool hasPayment = true;
    bool fHaveLlmqReceipt = false;
    llmq::CQuorumSignature qsigLlmqReceipt;
    CScript payee;
    CPubKey passiveWinnerOwner;

    if (IsModelDActive(nHeight)) {
        if (!GetModelDPassiveMasternodePayee(nHeight, pindexPrev, payee, pcoinsTip, &passiveWinnerOwner)) {
            LogPrint(BCLog::MASTERNODE,"CreateNewBlock: Failed to detect on-chain masternode to pay\n");
            hasPayment = false;
        }
    } else {
        hasPayment = false;
    }

    if (hasPayment) {

        if (IsModelDActive(nHeight)) {
            CAmount nBlockVal = nBlockValActual - nTreasurySplit;
            CAmount nMNSplit = nBlockVal * 10 / 100; // Masternode passive winner gets 10%
            CAmount nLLMQSplitTotal = nBlockVal * 10 / 100; // LLMQ members share 10%
            CAmount nPartSplitTotal = nBlockVal * 60 / 100; // Validator participants share 60% (4.00% equal share across 15 seats: 8 MN + 2 Coin-Lock + 5 Open PoW)
            CAmount totalMasternodePayments = nMNSplit;

            dip3::CDeterministicMNList dip3List;
            const dip3::CDeterministicMNList* pDip3List = nullptr;
            if (deterministicMNManager && pindexPrev) {
                dip3List = deterministicMNManager->GetListForBlock(pindexPrev);
                pDip3List = &dip3List;
            }

            std::vector<std::pair<CScript, CAmount>> vAllModelDPayments;

            // 0. Passive Masternode Split (10%, split if operator reward configured)
            AppendDip3OrDirectPayment(pDip3List, passiveWinnerOwner, payee, nMNSplit, vAllModelDPayments);

            // 1. LLMQ Quorum Split (10% total; signer-only from prev block when KTLQ receipt is active)
            std::vector<std::pair<CScript, CAmount>> vLlmqPayments;
            CAmount nPaidLlmqTotal = 0;
            dip3::CDeterministicMNList prevDip3List;
            const bool fRequireLlmqReceipt = IsLlmqReceiptRequired(nHeight, pindexPrev, &prevDip3List);
            if (fRequireLlmqReceipt) {
                const llmq::CQuorum quorumPrev = llmq::GetActiveQuorum(nHeight - 1, pindexPrev->pprev, nullptr);
                if (!quorumPrev.members.empty()) {
                    if (pPrevQuorumSigOverride != nullptr) {
                        if (pPrevQuorumSigOverride->Verify(pindexPrev->GetBlockHash(), quorumPrev, pindexPrev->pprev, BLSDomain::LLMQ_BLOCK, pindexPrev->nHeight)) {
                            qsigLlmqReceipt = *pPrevQuorumSigOverride;
                            fHaveLlmqReceipt = true;
                        }
                    } else {
                        fHaveLlmqReceipt = llmq::BuildBestPrevBlockQuorumSignature(pindexPrev, quorumPrev, qsigLlmqReceipt);
                    }
                }
                if (fHaveLlmqReceipt) {
                    ComputeModelDLlmqPayments(
                        nHeight, pindexPrev, pcoinsTip, pDip3List, nLLMQSplitTotal,
                        vLlmqPayments, nPaidLlmqTotal, &quorumPrev, &prevDip3List, &qsigLlmqReceipt);
                } else {
                    LogPrintf("FillBlockPayee: Failed to assemble verified lag-1 KTLQ receipt at height %d\n", nHeight);
                }
            } else {
                ComputeModelDLlmqPayments(nHeight, pindexPrev, pcoinsTip, pDip3List, nLLMQSplitTotal, vLlmqPayments, nPaidLlmqTotal);
            }
            vAllModelDPayments.insert(vAllModelDPayments.end(), vLlmqPayments.begin(), vLlmqPayments.end());
            totalMasternodePayments += nPaidLlmqTotal;

            // 2. Participant Validators Split (60% total)
            uint256 hashAdamSeed = GetAdamSeed(pindexPrev);
            std::vector<CPubKey> vMiners;
            CPubKey coordinator;
            SelectAdamNodes(hashAdamSeed, Params().GetConsensus(), vMiners, coordinator, nHeight, pcoinsTip);
            const std::vector<CPubKey>& vEffectivePartMiners = pvValidMiners ? *pvValidMiners : vMiners;

            std::vector<std::pair<CScript, CAmount>> vPartPayments;
            CAmount nPaidPartTotal = 0;
            ComputeModelDValidatorSeatPayments(
                nHeight, nBlockVal, nPartSplitTotal, vMiners, vEffectivePartMiners,
                pcoinsTip, pindexPrev, vPartPayments, nPaidPartTotal);
            vAllModelDPayments.insert(vAllModelDPayments.end(), vPartPayments.begin(), vPartPayments.end());

            // 3. PoS Signing Coordinator Share (3% of net pool; 17% remains with staker in Model D)
            CAmount nCoordPoSShare = 0;
            if (fProofOfStake) {
                const CPubKey& effectiveCoord = (pCoordinatorKey && pCoordinatorKey->IsValid()) ? *pCoordinatorKey : coordinator;
                if (effectiveCoord.IsValid()) {
                    nCoordPoSShare = nBlockVal * 3 / 100;
                    CScript coordFbScript = ResolveCollateralOrPubKeyScript(effectiveCoord, nullptr, nHeight, pcoinsTip);
                    AppendDip3OrDirectPayment(pDip3List, effectiveCoord, coordFbScript, nCoordPoSShare, vAllModelDPayments);
                }
            }

            nUnclaimedPartSplit = (nPartSplitTotal - nPaidPartTotal) + (nLLMQSplitTotal - nPaidLlmqTotal);
            const CAmount totalModelDSplits = nMNSplit + nLLMQSplitTotal + nPartSplitTotal;
            totalMasternodePayments = nMNSplit + nPaidLlmqTotal + nPaidPartTotal + nCoordPoSShare;

            std::vector<std::pair<CScript, CAmount>> vPayOutputs;
            if (fRewardLedger) {
                vPayOutputs = ledgerFlushes.vFlushes;
            } else {
                vPayOutputs = vAllModelDPayments;
                if (fUtxoHygiene) {
                    std::vector<std::pair<CScript, CAmount>> vCoalesced;
                    CoalescePayments(vAllModelDPayments, vCoalesced);
                    vPayOutputs = std::move(vCoalesced);
                }
            }

            if (fProofOfStake) {
                // 4. Create outputs and subtract from staker
                unsigned int i = txNew.vout.size();
                size_t nExtraCount = vPayOutputs.size();
                txNew.vout.resize(i + nExtraCount);
                for (size_t idx = 0; idx < vPayOutputs.size(); ++idx) {
                    txNew.vout[i + idx].scriptPubKey = vPayOutputs[idx].first;
                    txNew.vout[i + idx].nValue = vPayOutputs[idx].second;
                }

                CAmount totalAmountToSubtract = totalModelDSplits + nCoordPoSShare + nTreasurySplit;
                unsigned int outputs = i - 1;
                CAmount splitToSubtract = totalAmountToSubtract / outputs;
                CAmount remainderToSubtract = totalAmountToSubtract - (splitToSubtract * outputs);
                for (unsigned int j = 1; j <= outputs; j++) {
                    txNew.vout[j].nValue -= splitToSubtract;
                }
                txNew.vout[outputs].nValue -= remainderToSubtract;
            } else {
                CAmount nProducerAmt = nBlockVal - totalModelDSplits; // Exactly 20% (nCoordSplit)
                if ((fUtxoHygiene || fRewardLedger) && !txNew.vout.empty()) {
                    for (auto it = vPayOutputs.begin(); it != vPayOutputs.end(); ++it) {
                        if (it->first == txNew.vout[0].scriptPubKey) {
                            nProducerAmt += it->second;
                            vPayOutputs.erase(it);
                            break;
                        }
                    }
                }
                size_t nSize = 1 + vPayOutputs.size();
                txNew.vout.resize(nSize);
                for (size_t idx = 0; idx < vPayOutputs.size(); ++idx) {
                    txNew.vout[1 + idx].scriptPubKey = vPayOutputs[idx].first;
                    txNew.vout[1 + idx].nValue = vPayOutputs[idx].second;
                }
                txNew.vout[0].nValue = nProducerAmt;
            }

            CTxDestination address1;
            ExtractDestination(payee, address1);
            LogPrint(BCLog::MASTERNODE,"Model D payment: passive MN %s to %s, total splits %s\n", 
                     FormatMoney(nMNSplit).c_str(), EncodeDestination(address1).c_str(), FormatMoney(totalMasternodePayments).c_str());
        }
    } else {
        // If there is no payee detected, we still need to subtract treasury from miner/staker
        if (fProofOfStake) {
            if (txNew.vout.size() >= 2) {
                unsigned int outputs = txNew.vout.size() - 1;
                CAmount tfSplit = nTreasurySplit / outputs;
                CAmount tfRemainder = nTreasurySplit - (tfSplit * outputs);
                for (unsigned int j = 1; j <= outputs; j++) {
                    txNew.vout[j].nValue -= tfSplit;
                }
                txNew.vout[outputs].nValue -= tfRemainder;
            }
        } else {
            txNew.vout[0].nValue = nBlockValActual - nTreasurySplit;
        }
        if (fRewardLedger && !ledgerFlushes.vFlushes.empty()) {
            if (!fProofOfStake && !txNew.vout.empty()) {
                for (auto it = ledgerFlushes.vFlushes.begin(); it != ledgerFlushes.vFlushes.end(); ++it) {
                    if (it->first == txNew.vout[0].scriptPubKey) {
                        txNew.vout[0].nValue += it->second;
                        ledgerFlushes.vFlushes.erase(it);
                        break;
                    }
                }
            }
            for (const auto& fOut : ledgerFlushes.vFlushes) {
                txNew.vout.emplace_back(fOut.second, fOut.first);
            }
        }
    }

    // Append Developer Treasury and Protocol Burn outputs
    if (nHeight > 1) {
        const bool hasBurn = fRewardLedger || fUtxoHygiene || !Params().GetConsensus().mBurnAddresses.empty();
        const CAmount nUnclaimedBurn = hasBurn ? (nUnclaimedPartSplit / 2) : 0;
        const CAmount nProtocolBurnSplit = nUnclaimedBurn + ledgerFlushes.nTotalDustBurned;
        const CAmount nUnclaimedTreasurySplit = nUnclaimedPartSplit - nUnclaimedBurn;
        const CAmount nTreasuryOutVal = fRewardLedger
            ? GetEpochBaseTreasuryPayout(nHeight)
            : ((fUtxoHygiene ? GetEpochBaseTreasuryPayout(nHeight) : nTreasurySplit) + nUnclaimedTreasurySplit);

        if (nTreasuryOutVal > 0) {
            CTxOut outTreasury;
            outTreasury.scriptPubKey = GetScriptForDestination(DecodeDestination(Params().DeveloperFundAddress()));
            outTreasury.nValue = nTreasuryOutVal;
            txNew.vout.push_back(outTreasury);
        }

        if (nProtocolBurnSplit > 0) {
            CTxOut outBurn;
            if (fUtxoHygiene || fRewardLedger) {
                outBurn.scriptPubKey = BuildProtocolBurnScript();
            } else {
                const std::string& strBurnAddr = Params().GetConsensus().mBurnAddresses.begin()->first;
                outBurn.scriptPubKey = GetScriptForDestination(DecodeDestination(strBurnAddr));
            }
            outBurn.nValue = nProtocolBurnSplit;
            txNew.vout.push_back(outBurn);
        }
    }

    if (fHaveLlmqReceipt) {
        txNew.vout.emplace_back(0, llmq::BuildLlmqReceiptScript(qsigLlmqReceipt));
    }
}

