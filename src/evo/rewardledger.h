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

    std::map<CScript, CAccruedRewardEntry> mapEntries;
    std::set<std::pair<int, CScript>> setThresholdReady;
    std::set<std::tuple<CAmount, int, CScript>> setBelowThresholdByBalance;
    std::set<std::pair<int, CScript>> setByLastCreditSpendable;
    std::set<std::pair<int, CScript>> setByLastCreditDust;

    // Ephemeral undo records used strictly during VerifyDB (fMemoryOnly = true)
    std::map<uint256, CRewardLedgerUndo> mapMemoryVerifyUndos;
    bool fVerifyDirty{false};

    void ClearInMemoryState();
    void LoadFromDB();
    void IndexInsert(const CScript& script, const CAccruedRewardEntry& entry);
    void IndexErase(const CScript& script, const CAccruedRewardEntry& entry);
    void RealignThresholdIndex(CAmount nNewThreshold);
    void ApplyChangesInMemory(const CRewardLedgerDiff& diff);
    void ApplyUndoInMemory(const CRewardLedgerUndo& undo);

public:
    CRewardLedgerManager(size_t nCacheSize = 4 << 20, bool fMemory = false, bool fWipe = false);

    uint256 GetTipBlockHash() const;
    int GetTipHeight() const;
    bool IsTipAlignedForParent(int nHeight, const uint256& prevBlockHash) const;
    CAmount GetTotalAccrued() const;
    size_t GetAccountCount() const;
    bool GetEntry(const CScript& scriptPubKey, CAccruedRewardEntry& entryOut) const;
    void ForEachEntry(const std::function<void(const CScript&, const CAccruedRewardEntry&)>& fn) const;
    void GetPendingQueueCounts(int nNextHeight, size_t& nThresholdReadyOut, size_t& nInactivityReadyOut) const;

    void SelectFlushesForHeight(int nHeight, CRewardFlushSelection& out) const;

    bool PrepareBlock(const uint256& blockHash,
                      const uint256& prevBlockHash,
                      int nHeight,
                      const std::vector<std::pair<CScript, CAmount>>& vCredits,
                      const CRewardFlushSelection& flushes,
                      CRewardLedgerDiff& diffOut,
                      std::string* pStrErr = nullptr) const;

    bool CommitBlock(const CRewardLedgerDiff& diff, bool fSync, bool fMemoryOnly = false);
    bool UndoBlock(const uint256& blockHash, const uint256& expectedPrevHash, bool fMemoryOnly = false);
    bool PruneUndos(const std::vector<uint256>& vPruneHashes);
    bool ReloadFromDiskIfDirty();
};

} // namespace rewardledger

extern std::unique_ptr<rewardledger::CRewardLedgerManager> rewardLedgerManager;

#endif // KRISTATECH_EVO_REWARDLEDGER_H
