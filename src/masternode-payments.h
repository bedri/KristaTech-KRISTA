// Copyright (c) 2014-2015 The Dash developers
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef MASTERNODE_PAYMENTS_H
#define MASTERNODE_PAYMENTS_H

#include "amount.h"
#include "evo/rewardledger.h"
#include "primitives/block.h"
#include "primitives/transaction.h"
#include "pubkey.h"

#include <cstdint>
#include <map>
#include <string>
#include <utility>
#include <vector>

class CBlockIndex;
class CCoinsViewCache;
namespace dip3 { class CDeterministicMNList; }
namespace llmq { class CQuorumSignature; }

static constexpr uint8_t PROTOCOL_BURN_TAG[5] = {'K', 'T', 'B', 'R', 'N'};
static constexpr size_t MODEL_D_LLMQ_RAMP_MNS = 25;

void ComputeModelDNetSplits(CAmount nBlockVal, size_t nActiveMNs, CAmount& nMNSplitOut, CAmount& nLLMQSplitOut, CAmount& nPartSplitOut);

struct CModelDBlockAccounting {
    bool fRewardLedgerActive{false};
    bool fHasModelDPayment{false};
    CAmount nBaseTreasurySplit{0};
    CAmount nEpochTreasuryPayout{0};
    CAmount nUnclaimedBurnSplit{0};
    CAmount nUnclaimedTreasurySplit{0};
    CAmount nTotalDeferredCredits{0};
    std::vector<std::pair<CScript, CAmount>> vCreditedPayments;
    std::map<CScript, rewardledger::CRewardBreakdown> mapCreditBreakdowns;
    rewardledger::CRewardFlushSelection flushes;
    CAmount nTotalProtocolBurn{0};
};

CScript BuildProtocolBurnScript();
bool IsProtocolBurnScript(const CScript& script);
bool IsUtxoHygieneActive(int nHeight);
CAmount GetBlockBaseTreasurySplit(int nHeight);
CAmount GetEpochBaseTreasuryPayout(int nHeight);
CAmount GetExpectedBlockMintLimit(int nHeight, const CModelDBlockAccounting* pAccounting = nullptr);

bool ComputeBlockRewardLedgerAccounting(
    const CBlock& block,
    int nBlockHeight,
    const CBlockIndex* pindexPrev,
    const CCoinsViewCache* pView,
    CModelDBlockAccounting& out,
    const rewardledger::CRewardLedgerManager* pLedger = nullptr,
    bool fIncludeFlushes = true,
    std::string* pStrErrOut = nullptr,
    bool fSkipLlmqSigVerify = false);

void BackfillRewardBreakdownHistory();

bool IsLlmqReceiptRequired(int nBlockHeight, const CBlockIndex* pindexPrev, dip3::CDeterministicMNList* pPrevDip3Out = nullptr);
bool IsBlockPayeeValid(const CBlock& block, int nBlockHeight, const CCoinsViewCache* pView = nullptr);
bool IsBlockValueValid(int nHeight, CAmount nExpectedValue, CAmount nMinted);
void FillBlockPayee(CMutableTransaction& txNew, const CBlockIndex* pindexPrev, bool fProofOfStake, const std::vector<CPubKey>* pvValidMiners = nullptr, const CPubKey* pCoordinatorKey = nullptr, const llmq::CQuorumSignature* pPrevQuorumSigOverride = nullptr);

#endif // MASTERNODE_PAYMENTS_H
