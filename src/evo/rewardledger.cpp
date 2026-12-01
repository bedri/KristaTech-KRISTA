// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "evo/rewardledger.h"

#include "chainparams.h"
#include "masternode.h"
#include "util.h"

#include <algorithm>
#include <limits>
#include <set>

std::unique_ptr<rewardledger::CRewardLedgerManager> rewardLedgerManager;

namespace rewardledger {

bool IsRewardLedgerActive(int nHeight)
{
    return nHeight >= 0 && Params().GetConsensus().NetworkUpgradeActive(nHeight, Consensus::UPGRADE_REWARD_LEDGER);
}

CAmount GetRewardFlushThreshold(int nHeight)
{
    const Consensus::Params& consensus = Params().GetConsensus();
    const CAmount nFloor = std::max<CAmount>(1, consensus.nRewardFlushFloor);
    if (nHeight < 0 || consensus.nRewardFlushNumerator <= 0 || consensus.nRewardFlushDenominator <= 0) {
        return nFloor;
    }
    // Height 0/1 have 0 miner subsidy by schedule; evaluate initial Period 0 threshold at height 2.
    const int nEffHeight = (nHeight <= 1) ? 2 : nHeight;
    const CAmount nBlockVal = CMasternode::GetBlockValue(nEffHeight);
    if (nBlockVal <= 0) {
        return nFloor;
    }
    const unsigned __int128 raw = ((unsigned __int128)nBlockVal * (unsigned __int128)consensus.nRewardFlushNumerator) /
                                  (unsigned __int128)consensus.nRewardFlushDenominator;
    const CAmount nScaled = (raw > (unsigned __int128)consensus.nMaxMoneyOut)
        ? consensus.nMaxMoneyOut
        : (CAmount)raw;
    return std::max(nFloor, nScaled);
}

void CRewardLedgerManager::ClearInMemoryState()
{
    tipBlockHash.SetNull();
    tipHeight = -1;
    nTotalAccrued = 0;
    nIndexedThreshold = GetRewardFlushThreshold(1);
    mapEntries.clear();
    setThresholdReady.clear();
    setBelowThresholdByBalance.clear();
    setByLastCreditSpendable.clear();
    setByLastCreditDust.clear();
    mapMemoryVerifyUndos.clear();
    fVerifyDirty = false;
}

void CRewardLedgerManager::IndexInsert(const CScript& script, const CAccruedRewardEntry& entry)
{
    if (entry.nBalance <= 0) {
        return;
    }
    if (entry.nBalance >= nIndexedThreshold) {
        setThresholdReady.emplace(entry.nFirstCreditHeight, script);
    } else {
        setBelowThresholdByBalance.emplace(entry.nBalance, entry.nFirstCreditHeight, script);
    }
    const CAmount nMinInact = Params().GetConsensus().nRewardMinInactivityFlush;
    if (entry.nBalance >= nMinInact) {
        setByLastCreditSpendable.emplace(entry.nLastCreditHeight, script);
    } else {
        setByLastCreditDust.emplace(entry.nLastCreditHeight, script);
    }
}

void CRewardLedgerManager::IndexErase(const CScript& script, const CAccruedRewardEntry& entry)
{
    if (entry.nBalance <= 0) {
        return;
    }
    if (entry.nBalance >= nIndexedThreshold) {
        setThresholdReady.erase(std::make_pair(entry.nFirstCreditHeight, script));
    } else {
        setBelowThresholdByBalance.erase(std::make_tuple(entry.nBalance, entry.nFirstCreditHeight, script));
    }
    const CAmount nMinInact = Params().GetConsensus().nRewardMinInactivityFlush;
    if (entry.nBalance >= nMinInact) {
        setByLastCreditSpendable.erase(std::make_pair(entry.nLastCreditHeight, script));
    } else {
        setByLastCreditDust.erase(std::make_pair(entry.nLastCreditHeight, script));
    }
}

void CRewardLedgerManager::RealignThresholdIndex(CAmount nNewThreshold)
{
    if (nNewThreshold == nIndexedThreshold) {
        return;
    }
    if (nNewThreshold < nIndexedThreshold) {
        while (!setBelowThresholdByBalance.empty()) {
            auto lastIt = std::prev(setBelowThresholdByBalance.end());
            if (std::get<0>(*lastIt) < nNewThreshold) {
                break;
            }
            const int firstHeight = std::get<1>(*lastIt);
            const CScript script = std::get<2>(*lastIt);
            setBelowThresholdByBalance.erase(lastIt);
            setThresholdReady.emplace(firstHeight, script);
        }
        nIndexedThreshold = nNewThreshold;
        return;
    }

    // Rare backward crossing of a decay boundary during UndoBlock: rebuild threshold partition.
    setThresholdReady.clear();
    setBelowThresholdByBalance.clear();
    nIndexedThreshold = nNewThreshold;
    for (const auto& kv : mapEntries) {
        if (kv.second.nBalance >= nIndexedThreshold) {
            setThresholdReady.emplace(kv.second.nFirstCreditHeight, kv.first);
        } else {
            setBelowThresholdByBalance.emplace(kv.second.nBalance, kv.second.nFirstCreditHeight, kv.first);
        }
    }
}

void CRewardLedgerManager::LoadFromDB()
{
    ClearInMemoryState();
    if (!db) {
        return;
    }

    CRewardLedgerTipMeta meta;
    if (db->Read(std::make_pair('M', std::string("tip")), meta)) {
        tipBlockHash = meta.tipBlockHash;
        tipHeight = meta.tipHeight;
        nTotalAccrued = meta.nTotalAccrued;
    }
    nIndexedThreshold = GetRewardFlushThreshold(std::max(1, tipHeight));

    CAmount nScannedSum = 0;
    std::unique_ptr<CDBIterator> it(db->NewIterator());
    it->Seek('R');
    while (it->Valid()) {
        std::pair<char, CScript> key;
        if (!it->GetKey(key) || key.first != 'R') {
            break;
        }
        CAccruedRewardEntry entry;
        if (it->GetValue(entry) && entry.nBalance > 0) {
            mapEntries.emplace(key.second, entry);
            IndexInsert(key.second, entry);
            nScannedSum += entry.nBalance;
        }
        it->Next();
    }
    if (nScannedSum != nTotalAccrued) {
        LogPrintf("CRewardLedgerManager: Adjusting accrued total from %lld to scanned sum %lld on load\n",
                  (long long)nTotalAccrued, (long long)nScannedSum);
        nTotalAccrued = nScannedSum;
    }
}

CRewardLedgerManager::CRewardLedgerManager(size_t nCacheSize, bool fMemory, bool fWipe)
{
    db.reset(new CDBWrapper(GetDataDir() / "rewarddb", nCacheSize, fMemory, fWipe));
    LOCK(cs);
    LoadFromDB();
}

uint256 CRewardLedgerManager::GetTipBlockHash() const
{
    LOCK(cs);
    return tipBlockHash;
}

int CRewardLedgerManager::GetTipHeight() const
{
    LOCK(cs);
    return tipHeight;
}

bool CRewardLedgerManager::IsTipAlignedForParent(int nHeight, const uint256& prevBlockHash) const
{
    LOCK(cs);
    if (nHeight <= 0 || !IsRewardLedgerActive(nHeight)) {
        return true;
    }
    if (IsRewardLedgerActive(nHeight - 1)) {
        return !prevBlockHash.IsNull() && tipBlockHash == prevBlockHash;
    }
    return tipBlockHash.IsNull();
}

CAmount CRewardLedgerManager::GetTotalAccrued() const
{
    LOCK(cs);
    return nTotalAccrued;
}

size_t CRewardLedgerManager::GetAccountCount() const
{
    LOCK(cs);
    return mapEntries.size();
}

bool CRewardLedgerManager::GetEntry(const CScript& scriptPubKey, CAccruedRewardEntry& entryOut) const
{
    LOCK(cs);
    auto it = mapEntries.find(scriptPubKey);
    if (it == mapEntries.end()) {
        return false;
    }
    entryOut = it->second;
    return true;
}

void CRewardLedgerManager::ForEachEntry(const std::function<void(const CScript&, const CAccruedRewardEntry&)>& fn) const
{
    LOCK(cs);
    for (const auto& kv : mapEntries) {
        fn(kv.first, kv.second);
    }
}

void CRewardLedgerManager::GetPendingQueueCounts(int nNextHeight, size_t& nThresholdReadyOut, size_t& nInactivityReadyOut) const
{
    LOCK(cs);
    const CAmount nThresh = GetRewardFlushThreshold(nNextHeight);
    nThresholdReadyOut = 0;
    if (nThresh == nIndexedThreshold) {
        nThresholdReadyOut = setThresholdReady.size();
    } else if (nThresh < nIndexedThreshold) {
        nThresholdReadyOut = setThresholdReady.size();
        for (auto rit = setBelowThresholdByBalance.rbegin(); rit != setBelowThresholdByBalance.rend(); ++rit) {
            if (std::get<0>(*rit) < nThresh) {
                break;
            }
            ++nThresholdReadyOut;
        }
    } else {
        for (const auto& item : setThresholdReady) {
            auto it = mapEntries.find(item.second);
            if (it != mapEntries.end() && it->second.nBalance >= nThresh) {
                ++nThresholdReadyOut;
            }
        }
    }

    nInactivityReadyOut = 0;
    const int nInactBlocks = Params().GetConsensus().nRewardInactivityFlushBlocks;
    if (nInactBlocks > 0) {
        for (const auto& item : setByLastCreditSpendable) {
            if ((nNextHeight - item.first) < nInactBlocks) {
                break;
            }
            auto it = mapEntries.find(item.second);
            if (it != mapEntries.end() && it->second.nBalance < nThresh) {
                ++nInactivityReadyOut;
            }
        }
    }
}

void CRewardLedgerManager::SelectFlushesForHeight(int nHeight, CRewardFlushSelection& out) const
{
    out = CRewardFlushSelection();
    if (!IsRewardLedgerActive(nHeight)) {
        return;
    }

    LOCK(cs);
    const Consensus::Params& consensus = Params().GetConsensus();
    const size_t nMax = static_cast<size_t>(std::max(1, consensus.nRewardMaxFlushesPerBlock));
    const CAmount nThresh = GetRewardFlushThreshold(nHeight);

    std::set<CScript> setSelected;

    // Tier 0: Threshold-ready entries ordered strictly by (nFirstCreditHeight ASC, scriptPubKey ASC)
    if (nThresh == nIndexedThreshold) {
        for (const auto& item : setThresholdReady) {
            if (out.vFlushes.size() >= nMax) {
                break;
            }
            const auto itEntry = mapEntries.find(item.second);
            if (itEntry != mapEntries.end() && itEntry->second.nBalance >= nThresh) {
                out.vFlushes.emplace_back(item.second, itEntry->second.nBalance);
                out.nTotalFlushed += itEntry->second.nBalance;
                setSelected.insert(item.second);
            }
        }
    } else if (nThresh < nIndexedThreshold) {
        std::vector<std::tuple<int, CScript, CAmount>> vCandidates;
        for (const auto& item : setThresholdReady) {
            if (vCandidates.size() >= nMax) {
                break;
            }
            const auto itEntry = mapEntries.find(item.second);
            if (itEntry != mapEntries.end() && itEntry->second.nBalance >= nThresh) {
                vCandidates.emplace_back(item.first, item.second, itEntry->second.nBalance);
            }
        }
        for (auto rit = setBelowThresholdByBalance.rbegin(); rit != setBelowThresholdByBalance.rend(); ++rit) {
            if (std::get<0>(*rit) < nThresh) {
                break;
            }
            vCandidates.emplace_back(std::get<1>(*rit), std::get<2>(*rit), std::get<0>(*rit));
        }
        std::sort(vCandidates.begin(), vCandidates.end(),
                  [](const std::tuple<int, CScript, CAmount>& a, const std::tuple<int, CScript, CAmount>& b) {
                      if (std::get<0>(a) != std::get<0>(b)) {
                          return std::get<0>(a) < std::get<0>(b);
                      }
                      return std::get<1>(a) < std::get<1>(b);
                  });
        for (const auto& cand : vCandidates) {
            if (out.vFlushes.size() >= nMax) {
                break;
            }
            const CScript& scr = std::get<1>(cand);
            if (setSelected.insert(scr).second) {
                out.vFlushes.emplace_back(scr, std::get<2>(cand));
                out.nTotalFlushed += std::get<2>(cand);
            }
        }
    } else {
        for (const auto& item : setThresholdReady) {
            if (out.vFlushes.size() >= nMax) {
                break;
            }
            const auto itEntry = mapEntries.find(item.second);
            if (itEntry != mapEntries.end() && itEntry->second.nBalance >= nThresh) {
                out.vFlushes.emplace_back(item.second, itEntry->second.nBalance);
                out.nTotalFlushed += itEntry->second.nBalance;
                setSelected.insert(item.second);
            }
        }
    }

    // Tier 1: Inactivity-triggered spendable flushes ordered by (nLastCreditHeight ASC, scriptPubKey ASC)
    const int nInactBlocks = consensus.nRewardInactivityFlushBlocks;
    if (nInactBlocks > 0 && out.vFlushes.size() < nMax) {
        for (const auto& item : setByLastCreditSpendable) {
            if (out.vFlushes.size() >= nMax) {
                break;
            }
            if ((nHeight - item.first) < nInactBlocks) {
                break;
            }
            if (setSelected.count(item.second) > 0) {
                continue;
            }
            const auto itEntry = mapEntries.find(item.second);
            if (itEntry != mapEntries.end() && itEntry->second.nBalance >= consensus.nRewardMinInactivityFlush) {
                out.vFlushes.emplace_back(item.second, itEntry->second.nBalance);
                out.nTotalFlushed += itEntry->second.nBalance;
                setSelected.insert(item.second);
            }
        }
    }

    // Tier 2: Sub-dust inactivity burn prune (folded into OP_RETURN <"KTBRN">)
    const int nDustBlocks = consensus.nRewardDustPruneBlocks;
    if (nDustBlocks > 0) {
        for (const auto& item : setByLastCreditDust) {
            if (out.vDustPrunes.size() >= nMax) {
                break;
            }
            if ((nHeight - item.first) < nDustBlocks) {
                break;
            }
            if (setSelected.count(item.second) > 0) {
                continue;
            }
            const auto itEntry = mapEntries.find(item.second);
            if (itEntry != mapEntries.end() && itEntry->second.nBalance > 0 &&
                itEntry->second.nBalance < consensus.nRewardMinInactivityFlush) {
                out.vDustPrunes.emplace_back(item.second, itEntry->second.nBalance);
                out.nTotalDustBurned += itEntry->second.nBalance;
                setSelected.insert(item.second);
            }
        }
    }
}

bool CRewardLedgerManager::PrepareBlock(const uint256& blockHash,
                                        const uint256& prevBlockHash,
                                        int nHeight,
                                        const std::vector<std::pair<CScript, CAmount>>& vCredits,
                                        const CRewardFlushSelection& flushes,
                                        CRewardLedgerDiff& diffOut,
                                        std::string* pStrErr) const
{
    LOCK(cs);
    diffOut = CRewardLedgerDiff();
    diffOut.blockHash = blockHash;
    diffOut.nHeight = nHeight;
    diffOut.undo.prevTipBlockHash = tipBlockHash;
    diffOut.undo.prevTipHeight = tipHeight;
    diffOut.undo.prevTotalAccrued = nTotalAccrued;

    if (!prevBlockHash.IsNull() && IsRewardLedgerActive(nHeight - 1)) {
        if (tipBlockHash != prevBlockHash) {
            if (pStrErr) {
                *pStrErr = strprintf("rewarddb tip mismatch: expected %s, actual %s",
                                     prevBlockHash.ToString(), tipBlockHash.ToString());
            }
            return false;
        }
    } else if (!IsRewardLedgerActive(nHeight - 1) && !tipBlockHash.IsNull()) {
        if (pStrErr) {
            *pStrErr = strprintf("rewarddb unexpected non-null tip %s before activation height %d",
                                 tipBlockHash.ToString(), nHeight);
        }
        return false;
    }

    std::set<CScript> setFlushed;
    std::set<CScript> setTouched;
    __int128 nFlushedOrBurned128 = 0;

    auto validateRemoval = [&](const std::vector<std::pair<CScript, CAmount>>& vItems, const char* pszKind) -> bool {
        for (const auto& item : vItems) {
            if (!setFlushed.insert(item.first).second) {
                if (pStrErr) *pStrErr = strprintf("duplicate %s script in reward ledger", pszKind);
                return false;
            }
            auto it = mapEntries.find(item.first);
            if (it == mapEntries.end() || it->second.nBalance != item.second || item.second <= 0) {
                if (pStrErr) *pStrErr = strprintf("%s script missing or balance mismatch in reward ledger", pszKind);
                return false;
            }
            setTouched.insert(item.first);
            nFlushedOrBurned128 += (__int128)item.second;
        }
        return true;
    };

    if (!validateRemoval(flushes.vFlushes, "flush") ||
        !validateRemoval(flushes.vDustPrunes, "dust-prune")) {
        return false;
    }

    std::map<CScript, CAmount> mapCredits;
    __int128 nCredited128 = 0;
    for (const auto& credit : vCredits) {
        if (credit.first.empty() || credit.second <= 0) {
            continue;
        }
        const __int128 nextSum = (__int128)mapCredits[credit.first] + (__int128)credit.second;
        if (nextSum > (__int128)std::numeric_limits<CAmount>::max()) {
            if (pStrErr) *pStrErr = "reward ledger credit overflow";
            return false;
        }
        mapCredits[credit.first] = (CAmount)nextSum;
        setTouched.insert(credit.first);
        nCredited128 += (__int128)credit.second;
    }

    const __int128 nNewTotal128 = (__int128)nTotalAccrued - nFlushedOrBurned128 + nCredited128;
    if (nNewTotal128 < 0 || nNewTotal128 > (__int128)Params().GetConsensus().nMaxMoneyOut) {
        if (pStrErr) *pStrErr = "reward ledger total balance out of range";
        return false;
    }
    diffOut.nNewTotalAccrued = (CAmount)nNewTotal128;

    diffOut.vChanges.reserve(setTouched.size());
    diffOut.undo.vEntries.reserve(setTouched.size());

    for (const CScript& script : setTouched) {
        auto prevIt = mapEntries.find(script);
        const bool fHadPrev = (prevIt != mapEntries.end());

        CRewardLedgerUndoEntry undoEntry;
        undoEntry.scriptPubKey = script;
        undoEntry.fHadPrevious = fHadPrev;
        if (fHadPrev) {
            undoEntry.prevEntry = prevIt->second;
        }
        diffOut.undo.vEntries.push_back(std::move(undoEntry));

        const bool fWasCleared = (setFlushed.count(script) > 0);
        const CAmount nBaseBal = (fHadPrev && !fWasCleared) ? prevIt->second.nBalance : 0;
        const auto credIt = mapCredits.find(script);
        const CAmount nAddBal = (credIt != mapCredits.end()) ? credIt->second : 0;
        const __int128 nFinal128 = (__int128)nBaseBal + (__int128)nAddBal;
        if (nFinal128 < 0 || nFinal128 > (__int128)Params().GetConsensus().nMaxMoneyOut) {
            if (pStrErr) *pStrErr = "reward ledger per-script balance out of range";
            return false;
        }
        const CAmount nFinalBal = (CAmount)nFinal128;

        CRewardLedgerChange chg;
        chg.scriptPubKey = script;
        if (nFinalBal > 0) {
            chg.fWrite = true;
            chg.newEntry.nBalance = nFinalBal;
            chg.newEntry.nFirstCreditHeight = (fHadPrev && !fWasCleared) ? prevIt->second.nFirstCreditHeight : nHeight;
            chg.newEntry.nLastCreditHeight = nHeight;
        } else {
            chg.fWrite = false;
        }
        diffOut.vChanges.push_back(std::move(chg));
    }

    return true;
}

void CRewardLedgerManager::ApplyChangesInMemory(const CRewardLedgerDiff& diff)
{
    for (const auto& chg : diff.vChanges) {
        auto it = mapEntries.find(chg.scriptPubKey);
        if (it != mapEntries.end()) {
            IndexErase(chg.scriptPubKey, it->second);
            if (!chg.fWrite) {
                mapEntries.erase(it);
            }
        }
        if (chg.fWrite) {
            mapEntries[chg.scriptPubKey] = chg.newEntry;
            IndexInsert(chg.scriptPubKey, chg.newEntry);
        }
    }
    tipBlockHash = diff.blockHash;
    tipHeight = diff.nHeight;
    nTotalAccrued = diff.nNewTotalAccrued;
    RealignThresholdIndex(GetRewardFlushThreshold(std::max(1, tipHeight)));
}

void CRewardLedgerManager::ApplyUndoInMemory(const CRewardLedgerUndo& undo)
{
    for (const auto& undoEntry : undo.vEntries) {
        auto it = mapEntries.find(undoEntry.scriptPubKey);
        if (it != mapEntries.end()) {
            IndexErase(undoEntry.scriptPubKey, it->second);
            mapEntries.erase(it);
        }
        if (undoEntry.fHadPrevious && undoEntry.prevEntry.nBalance > 0) {
            mapEntries[undoEntry.scriptPubKey] = undoEntry.prevEntry;
            IndexInsert(undoEntry.scriptPubKey, undoEntry.prevEntry);
        }
    }
    tipBlockHash = undo.prevTipBlockHash;
    tipHeight = undo.prevTipHeight;
    nTotalAccrued = undo.prevTotalAccrued;
    RealignThresholdIndex(GetRewardFlushThreshold(std::max(1, tipHeight)));
}

bool CRewardLedgerManager::CommitBlock(const CRewardLedgerDiff& diff, bool fSync, bool fMemoryOnly)
{
    LOCK(cs);
    if (fMemoryOnly) {
        mapMemoryVerifyUndos[diff.blockHash] = diff.undo;
        fVerifyDirty = true;
        ApplyChangesInMemory(diff);
        return true;
    }

    if (db) {
        CDBBatch batch;
        for (const auto& chg : diff.vChanges) {
            if (chg.fWrite) {
                batch.Write(std::make_pair('R', chg.scriptPubKey), chg.newEntry);
            } else {
                batch.Erase(std::make_pair('R', chg.scriptPubKey));
            }
        }
        batch.Write(std::make_pair('U', diff.blockHash), diff.undo);
        CRewardLedgerTipMeta meta;
        meta.tipBlockHash = diff.blockHash;
        meta.tipHeight = diff.nHeight;
        meta.nTotalAccrued = diff.nNewTotalAccrued;
        batch.Write(std::make_pair('M', std::string("tip")), meta);
        if (!db->WriteBatch(batch, fSync)) {
            return false;
        }
    }

    ApplyChangesInMemory(diff);
    return true;
}

bool CRewardLedgerManager::UndoBlock(const uint256& blockHash, const uint256& expectedPrevHash, bool fMemoryOnly)
{
    LOCK(cs);
    if (tipBlockHash != blockHash) {
        if (fMemoryOnly) {
            fVerifyDirty = true;
            return false;
        }
        return error("CRewardLedgerManager::UndoBlock: tip mismatch (tip=%s vs undo=%s)",
                     tipBlockHash.ToString(), blockHash.ToString());
    }
    CRewardLedgerUndo undo;
    bool fFoundUndo = false;
    auto memIt = mapMemoryVerifyUndos.find(blockHash);
    if (memIt != mapMemoryVerifyUndos.end()) {
        undo = memIt->second;
        fFoundUndo = true;
    } else if (db && db->Read(std::make_pair('U', blockHash), undo)) {
        fFoundUndo = true;
    }

    if (!fFoundUndo) {
        if (fMemoryOnly) {
            // VerifyDB depth exceeded pruned undo history; leave disk intact and reload at end of VerifyDB.
            fVerifyDirty = true;
            return false;
        }
        return error("CRewardLedgerManager::UndoBlock: missing undo entry for block %s", blockHash.ToString());
    }

    const uint256 resolvedPrevHash = undo.prevTipBlockHash;
    if (undo.prevTipHeight >= 0 && !expectedPrevHash.IsNull() && resolvedPrevHash != expectedPrevHash) {
        return error("CRewardLedgerManager::UndoBlock: prev hash mismatch (undo=%s vs expected=%s)",
                     resolvedPrevHash.ToString(), expectedPrevHash.ToString());
    }

    if (fMemoryOnly) {
        mapMemoryVerifyUndos.erase(blockHash);
        fVerifyDirty = true;
        ApplyUndoInMemory(undo);
        return true;
    }

    if (db) {
        CDBBatch batch;
        for (const auto& undoEntry : undo.vEntries) {
            if (undoEntry.fHadPrevious && undoEntry.prevEntry.nBalance > 0) {
                batch.Write(std::make_pair('R', undoEntry.scriptPubKey), undoEntry.prevEntry);
            } else {
                batch.Erase(std::make_pair('R', undoEntry.scriptPubKey));
            }
        }
        batch.Erase(std::make_pair('U', blockHash));
        CRewardLedgerTipMeta meta;
        meta.tipBlockHash = resolvedPrevHash;
        meta.tipHeight = undo.prevTipHeight;
        meta.nTotalAccrued = undo.prevTotalAccrued;
        batch.Write(std::make_pair('M', std::string("tip")), meta);
        if (!db->WriteBatch(batch, true)) {
            return false;
        }
    }

    ApplyUndoInMemory(undo);
    return true;
}

bool CRewardLedgerManager::PruneUndos(const std::vector<uint256>& vPruneHashes)
{
    if (vPruneHashes.empty()) {
        return true;
    }
    LOCK(cs);
    if (!db) {
        return true;
    }
    CDBBatch batch;
    bool fAny = false;
    for (const uint256& h : vPruneHashes) {
        if (!h.IsNull() && h != tipBlockHash) {
            batch.Erase(std::make_pair('U', h));
            fAny = true;
        }
    }
    return fAny ? db->WriteBatch(batch, false) : true;
}

bool CRewardLedgerManager::ReloadFromDiskIfDirty()
{
    LOCK(cs);
    if (!fVerifyDirty) {
        return true;
    }
    LoadFromDB();
    return true;
}

} // namespace rewardledger
