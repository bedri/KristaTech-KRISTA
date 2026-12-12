// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_EVO_REWARDLEDGER_H
#define KRISTATECH_EVO_REWARDLEDGER_H

#include "amount.h"
#include "dbwrapper.h"
#include "script/script.h"
#include "serialize.h"
#include "sync.h"
#include "uint256.h"

#include <functional>
#include <map>
#include <memory>
#include <set>
#include <tuple>
#include <utility>
#include <vector>

namespace rewardledger {

bool IsRewardLedgerActive(int nHeight);
CAmount GetRewardFlushThreshold(int nHeight);

class CAccruedRewardEntry {
public:
    CAmount nBalance{0};
    int nFirstCreditHeight{0};
    int nLastCreditHeight{0};

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(nBalance);
        READWRITE(nFirstCreditHeight);
        READWRITE(nLastCreditHeight);
    }

    bool operator==(const CAccruedRewardEntry& o) const {
        return nBalance == o.nBalance &&
               nFirstCreditHeight == o.nFirstCreditHeight &&
               nLastCreditHeight == o.nLastCreditHeight;
    }
    bool operator!=(const CAccruedRewardEntry& o) const { return !(*this == o); }
};

/** Non-consensus per-category reward attribution tracked alongside rewarddb accruals/flushes. */
struct CRewardBreakdown {
    CAmount nPassiveMn{0};
    CAmount nLlmq{0};
    CAmount nAdam{0};
    CAmount nCoordPos{0};
    CAmount nTreasury{0};

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(nPassiveMn);
        READWRITE(nLlmq);
        READWRITE(nAdam);
        READWRITE(nCoordPos);
        READWRITE(nTreasury);
    }

    CAmount Total() const {
        return nPassiveMn + nLlmq + nAdam + nCoordPos + nTreasury;
    }
    bool IsZero() const {
        return nPassiveMn == 0 && nLlmq == 0 && nAdam == 0 && nCoordPos == 0 && nTreasury == 0;
    }
    bool HasNegative() const {
        return nPassiveMn < 0 || nLlmq < 0 || nAdam < 0 || nCoordPos < 0 || nTreasury < 0;
    }
    void Add(const CRewardBreakdown& o) {
        nPassiveMn += o.nPassiveMn;
        nLlmq += o.nLlmq;
        nAdam += o.nAdam;
        nCoordPos += o.nCoordPos;
        nTreasury += o.nTreasury;
    }
    bool operator==(const CRewardBreakdown& o) const {
        return nPassiveMn == o.nPassiveMn &&
               nLlmq == o.nLlmq &&
               nAdam == o.nAdam &&
               nCoordPos == o.nCoordPos &&
               nTreasury == o.nTreasury;
    }
    bool operator!=(const CRewardBreakdown& o) const { return !(*this == o); }
};

class CRewardBreakdownUndoEntry {
public:
    CScript scriptPubKey;
    bool fHadPrevious{false};
    CRewardBreakdown prevBreakdown;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(*(CScriptBase*)(&scriptPubKey));
        READWRITE(fHadPrevious);
        if (fHadPrevious) {
            READWRITE(prevBreakdown);
        }
    }
};

class CRewardBreakdownUndo {
public:
    uint256 prevAttrTipBlockHash;
    std::vector<CRewardBreakdownUndoEntry> vEntries;
    std::vector<CScript> vFlushedScripts;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(prevAttrTipBlockHash);
        READWRITE(vEntries);
        READWRITE(vFlushedScripts);
    }
};

struct CRewardBreakdownChange {
    CScript scriptPubKey;
    bool fWrite{false};
    CRewardBreakdown newBreakdown;
};

struct CRewardFlushSelection {
    std::vector<std::pair<CScript, CAmount>> vFlushes;
    std::vector<std::pair<CScript, CAmount>> vDustPrunes;
    CAmount nTotalFlushed{0};
    CAmount nTotalDustBurned{0};
};

class CRewardLedgerUndoEntry {
public:
    CScript scriptPubKey;
    bool fHadPrevious{false};
    CAccruedRewardEntry prevEntry;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(*(CScriptBase*)(&scriptPubKey));
        READWRITE(fHadPrevious);
        if (fHadPrevious) {
            READWRITE(prevEntry);
        }
    }
};

class CRewardLedgerUndo {
public:
    uint256 prevTipBlockHash;
    int prevTipHeight{-1};
    CAmount prevTotalAccrued{0};
    std::vector<CRewardLedgerUndoEntry> vEntries;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(prevTipBlockHash);
        READWRITE(prevTipHeight);
        READWRITE(prevTotalAccrued);
        READWRITE(vEntries);
    }
};

struct CRewardLedgerChange {
    CScript scriptPubKey;
    bool fWrite{false};
    CAccruedRewardEntry newEntry;
};

struct CRewardLedgerDiff {
    uint256 blockHash;
    int nHeight{-1};
    CAmount nNewTotalAccrued{0};
    std::vector<CRewardLedgerChange> vChanges;
    CRewardLedgerUndo undo;

    // Non-consensus reward breakdown updates applied alongside consensus diff
    bool fHasBreakdownUpdates{false};
    bool fAdvanceAttrTip{false};
    std::vector<CRewardBreakdownChange> vBreakdownChanges;
    std::vector<std::pair<CScript, CRewardBreakdown>> vFlushedBreakdowns;
    CRewardBreakdownUndo breakdownUndo;
};

struct CRewardLedgerTipMeta {
    uint256 tipBlockHash;
    int tipHeight{-1};
    CAmount nTotalAccrued{0};

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(tipBlockHash);
        READWRITE(tipHeight);
        READWRITE(nTotalAccrued);
    }
};

class CRewardLedgerManager {
private:
    mutable RecursiveMutex cs;
    std::unique_ptr<CDBWrapper> db;

    uint256 tipBlockHash;
    int tipHeight{-1};
    CAmount nTotalAccrued{0};
    CAmount nIndexedThreshold{0};
    uint256 attrTipBlockHash;

    std::map<CScript, CAccruedRewardEntry> mapEntries;
    std::map<CScript, CRewardBreakdown> mapBreakdowns;
    std::set<std::pair<int, CScript>> setThresholdReady;
    std::set<std::tuple<CAmount, int, CScript>> setBelowThresholdByBalance;
    std::set<std::pair<int, CScript>> setByLastCreditSpendable;
    std::set<std::pair<int, CScript>> setByLastCreditDust;

    // Ephemeral undo records used strictly during VerifyDB (fMemoryOnly = true)
    std::map<uint256, CRewardLedgerUndo> mapMemoryVerifyUndos;
    std::map<uint256, CRewardBreakdownUndo> mapMemoryVerifyBreakdownUndos;
    std::map<std::pair<uint256, CScript>, CRewardBreakdown> mapMemoryVerifyFlushedBreakdowns;
    bool fVerifyDirty{false};

    void ClearInMemoryState();
    void LoadFromDB();
    void IndexInsert(const CScript& script, const CAccruedRewardEntry& entry);
    void IndexErase(const CScript& script, const CAccruedRewardEntry& entry);
    void RealignThresholdIndex(CAmount nNewThreshold);
    void ApplyChangesInMemory(const CRewardLedgerDiff& diff);
    void ApplyUndoInMemory(const CRewardLedgerUndo& undo);
    void ApplyBreakdownUndoInMemory(const CRewardBreakdownUndo& bUndo, const uint256& undoneBlockHash);

public:
    CRewardLedgerManager(size_t nCacheSize = 4 << 20, bool fMemory = false, bool fWipe = false);

    uint256 GetTipBlockHash() const;
    int GetTipHeight() const;
    uint256 GetAttrTipBlockHash() const;
    bool IsTipAlignedForParent(int nHeight, const uint256& prevBlockHash) const;
    CAmount GetTotalAccrued() const;
    size_t GetAccountCount() const;
    bool GetEntry(const CScript& scriptPubKey, CAccruedRewardEntry& entryOut) const;
    bool GetAccruedBreakdown(const CScript& scriptPubKey, CRewardBreakdown& out) const;
    bool GetFlushBreakdown(const uint256& blockHash, const CScript& scriptPubKey, CRewardBreakdown& out) const;
    void ForEachEntry(const std::function<void(const CScript&, const CAccruedRewardEntry&)>& fn) const;
    void GetPendingQueueCounts(int nNextHeight, size_t& nThresholdReadyOut, size_t& nInactivityReadyOut) const;

    void SelectFlushesForHeight(int nHeight, CRewardFlushSelection& out) const;

    bool PrepareBlock(const uint256& blockHash,
                      const uint256& prevBlockHash,
                      int nHeight,
                      const std::vector<std::pair<CScript, CAmount>>& vCredits,
                      const CRewardFlushSelection& flushes,
                      CRewardLedgerDiff& diffOut,
                      std::string* pStrErr = nullptr,
                      const std::map<CScript, CRewardBreakdown>* pCreditBreakdowns = nullptr) const;

    bool ApplyBackfill(const uint256& expectedTipHash,
                       const std::map<CScript, CRewardBreakdown>& liveBreakdowns,
                       const std::vector<std::tuple<uint256, CScript, CRewardBreakdown>>& flushedBreakdowns);

    bool CommitBlock(const CRewardLedgerDiff& diff, bool fSync, bool fMemoryOnly = false);
    bool UndoBlock(const uint256& blockHash, const uint256& expectedPrevHash, bool fMemoryOnly = false);
    bool PruneUndos(const std::vector<uint256>& vPruneHashes);
    bool ReloadFromDiskIfDirty();

    void ExportSnapshotState(CRewardLedgerTipMeta& metaOut,
                             std::vector<std::pair<CScript, CAccruedRewardEntry>>& entriesOut) const;
    bool ImportSnapshotState(const CRewardLedgerTipMeta& meta,
                             const std::vector<std::pair<CScript, CAccruedRewardEntry>>& entries);
};

/** Compute canonical deterministic hash over Reward Ledger metadata and sorted entries. */
uint256 ComputeRewardLedgerStateHash(
    const CRewardLedgerTipMeta& meta,
    const std::vector<std::pair<CScript, CAccruedRewardEntry>>& entries);

} // namespace rewardledger

extern std::unique_ptr<rewardledger::CRewardLedgerManager> rewardLedgerManager;

#endif // KRISTATECH_EVO_REWARDLEDGER_H
