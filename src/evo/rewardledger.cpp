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
    return nHeight >= 1;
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
    attrTipBlockHash.SetNull();
    mapEntries.clear();
    mapBreakdowns.clear();
    setThresholdReady.clear();
    setBelowThresholdByBalance.clear();
    setByLastCreditSpendable.clear();
    setByLastCreditDust.clear();
    mapMemoryVerifyUndos.clear();
    mapMemoryVerifyBreakdownUndos.clear();
    mapMemoryVerifyFlushedBreakdowns.clear();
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

    // Non-consensus reward breakdown state (optional; backfilled if missing)
    if (!db->Read(std::make_pair('A', std::string("attr_tip")), attrTipBlockHash)) {
        attrTipBlockHash.SetNull();
    }
    std::unique_ptr<CDBIterator> itBd(db->NewIterator());
    itBd->Seek('B');
    while (itBd->Valid()) {
        std::pair<char, CScript> key;
        if (!itBd->GetKey(key) || key.first != 'B') {
            break;
        }
        CRewardBreakdown bd;
        if (itBd->GetValue(bd) && !bd.IsZero() && !bd.HasNegative()) {
            auto entryIt = mapEntries.find(key.second);
            if (entryIt != mapEntries.end() && bd.Total() <= entryIt->second.nBalance) {
                mapBreakdowns[key.second] = bd;
            }
        }
        itBd->Next();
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

uint256 CRewardLedgerManager::GetAttrTipBlockHash() const
{
    LOCK(cs);
    return attrTipBlockHash;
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

bool CRewardLedgerManager::GetAccruedBreakdown(const CScript& scriptPubKey, CRewardBreakdown& out) const
{
    LOCK(cs);
    auto it = mapBreakdowns.find(scriptPubKey);
    if (it == mapBreakdowns.end() || it->second.IsZero() || it->second.HasNegative()) {
        return false;
    }
    out = it->second;
    return true;
}

bool CRewardLedgerManager::GetFlushBreakdown(const uint256& blockHash, const CScript& scriptPubKey, CRewardBreakdown& out) const
{
    out = CRewardBreakdown();
    if (blockHash.IsNull() || scriptPubKey.empty()) {
        return false;
    }
    LOCK(cs);
    if (fVerifyDirty) {
        auto memIt = mapMemoryVerifyFlushedBreakdowns.find(std::make_pair(blockHash, scriptPubKey));
        if (memIt != mapMemoryVerifyFlushedBreakdowns.end()) {
            if (memIt->second.IsZero() || memIt->second.HasNegative()) {
                return false;
            }
            out = memIt->second;
            return true;
        }
    }
    if (db && db->Read(std::make_pair('F', std::make_pair(blockHash, scriptPubKey)), out)) {
        if (!out.IsZero() && !out.HasNegative()) {
            return true;
        }
    }
    out = CRewardBreakdown();
    return false;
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
                                        std::string* pStrErr,
                                        const std::map<CScript, CRewardBreakdown>* pCreditBreakdowns) const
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

    diffOut.fHasBreakdownUpdates = true;
    diffOut.fAdvanceAttrTip = (nHeight == 1 || (!prevBlockHash.IsNull() && attrTipBlockHash == prevBlockHash)) &&
                              (pCreditBreakdowns != nullptr || vCredits.empty());
    diffOut.breakdownUndo.prevAttrTipBlockHash = attrTipBlockHash;
    diffOut.breakdownUndo.vEntries.reserve(setTouched.size());
    for (const auto& fl : flushes.vFlushes) {
        auto bdIt = mapBreakdowns.find(fl.first);
        if (bdIt != mapBreakdowns.end() &&
            !bdIt->second.IsZero() &&
            !bdIt->second.HasNegative() &&
            bdIt->second.Total() <= fl.second) {
            diffOut.vFlushedBreakdowns.emplace_back(fl.first, bdIt->second);
            diffOut.breakdownUndo.vFlushedScripts.push_back(fl.first);
        }
    }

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

        // Non-consensus category breakdown update for this script
        auto prevBdIt = mapBreakdowns.find(script);
        const bool fHadPrevBd = (prevBdIt != mapBreakdowns.end());

        CRewardBreakdownUndoEntry bdUndoEntry;
        bdUndoEntry.scriptPubKey = script;
        bdUndoEntry.fHadPrevious = fHadPrevBd;
        if (fHadPrevBd) {
            bdUndoEntry.prevBreakdown = prevBdIt->second;
        }
        diffOut.breakdownUndo.vEntries.push_back(std::move(bdUndoEntry));

        CRewardBreakdown newBd;
        if (fHadPrevBd && !fWasCleared) {
            newBd = prevBdIt->second;
        }
        if (pCreditBreakdowns != nullptr) {
            auto credBdIt = pCreditBreakdowns->find(script);
            if (credBdIt != pCreditBreakdowns->end() && !credBdIt->second.HasNegative()) {
                const __int128 passive128 = (__int128)newBd.nPassiveMn + credBdIt->second.nPassiveMn;
                const __int128 llmq128 = (__int128)newBd.nLlmq + credBdIt->second.nLlmq;
                const __int128 adam128 = (__int128)newBd.nAdam + credBdIt->second.nAdam;
                const __int128 coord128 = (__int128)newBd.nCoordPos + credBdIt->second.nCoordPos;
                const __int128 treas128 = (__int128)newBd.nTreasury + credBdIt->second.nTreasury;
                const __int128 maxCAmount = (__int128)std::numeric_limits<CAmount>::max();
                if (passive128 <= maxCAmount && llmq128 <= maxCAmount &&
                    adam128 <= maxCAmount && coord128 <= maxCAmount && treas128 <= maxCAmount) {
                    newBd.nPassiveMn = (CAmount)passive128;
                    newBd.nLlmq = (CAmount)llmq128;
                    newBd.nAdam = (CAmount)adam128;
                    newBd.nCoordPos = (CAmount)coord128;
                    newBd.nTreasury = (CAmount)treas128;
                } else {
                    newBd = CRewardBreakdown();
                }
            }
        }

        const __int128 bdTotal128 = (__int128)newBd.nPassiveMn + newBd.nLlmq +
                                    newBd.nAdam + newBd.nCoordPos + newBd.nTreasury;
        const bool fWriteBd = (nFinalBal > 0 && !newBd.IsZero() && !newBd.HasNegative() &&
                               bdTotal128 > 0 && bdTotal128 <= (__int128)nFinalBal);
        if (fWriteBd || fHadPrevBd) {
            CRewardBreakdownChange bdChg;
            bdChg.scriptPubKey = script;
            bdChg.fWrite = fWriteBd;
            if (fWriteBd) {
                bdChg.newBreakdown = newBd;
            }
            diffOut.vBreakdownChanges.push_back(std::move(bdChg));
        }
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

    if (diff.fHasBreakdownUpdates) {
        for (const auto& bdChg : diff.vBreakdownChanges) {
            if (bdChg.fWrite) {
                mapBreakdowns[bdChg.scriptPubKey] = bdChg.newBreakdown;
            } else {
                mapBreakdowns.erase(bdChg.scriptPubKey);
            }
        }
        if (diff.fAdvanceAttrTip) {
            attrTipBlockHash = diff.blockHash;
        }
    }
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

void CRewardLedgerManager::ApplyBreakdownUndoInMemory(const CRewardBreakdownUndo& bUndo, const uint256& undoneBlockHash)
{
    for (const auto& bdUndoEntry : bUndo.vEntries) {
        mapBreakdowns.erase(bdUndoEntry.scriptPubKey);
        if (bdUndoEntry.fHadPrevious &&
            !bdUndoEntry.prevBreakdown.IsZero() &&
            !bdUndoEntry.prevBreakdown.HasNegative()) {
            auto entryIt = mapEntries.find(bdUndoEntry.scriptPubKey);
            if (entryIt != mapEntries.end() && bdUndoEntry.prevBreakdown.Total() <= entryIt->second.nBalance) {
                mapBreakdowns[bdUndoEntry.scriptPubKey] = bdUndoEntry.prevBreakdown;
            }
        }
    }
    if (fVerifyDirty) {
        for (const CScript& flScript : bUndo.vFlushedScripts) {
            mapMemoryVerifyFlushedBreakdowns.erase(std::make_pair(undoneBlockHash, flScript));
        }
    }
    attrTipBlockHash = bUndo.prevAttrTipBlockHash;
}

bool CRewardLedgerManager::CommitBlock(const CRewardLedgerDiff& diff, bool fSync, bool fMemoryOnly)
{
    LOCK(cs);
    if (fMemoryOnly) {
        mapMemoryVerifyUndos[diff.blockHash] = diff.undo;
        if (diff.fHasBreakdownUpdates) {
            mapMemoryVerifyBreakdownUndos[diff.blockHash] = diff.breakdownUndo;
            for (const auto& fb : diff.vFlushedBreakdowns) {
                mapMemoryVerifyFlushedBreakdowns[std::make_pair(diff.blockHash, fb.first)] = fb.second;
            }
        }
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

        if (diff.fHasBreakdownUpdates) {
            for (const auto& bdChg : diff.vBreakdownChanges) {
                if (bdChg.fWrite) {
                    batch.Write(std::make_pair('B', bdChg.scriptPubKey), bdChg.newBreakdown);
                } else {
                    batch.Erase(std::make_pair('B', bdChg.scriptPubKey));
                }
            }
            for (const auto& fb : diff.vFlushedBreakdowns) {
                batch.Write(std::make_pair('F', std::make_pair(diff.blockHash, fb.first)), fb.second);
            }
            batch.Write(std::make_pair('V', diff.blockHash), diff.breakdownUndo);
            if (diff.fAdvanceAttrTip) {
                batch.Write(std::make_pair('A', std::string("attr_tip")), diff.blockHash);
            }
        }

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

    CRewardBreakdownUndo bUndo;
    bool fFoundBreakdownUndo = false;
    auto memBdIt = mapMemoryVerifyBreakdownUndos.find(blockHash);
    if (memBdIt != mapMemoryVerifyBreakdownUndos.end()) {
        bUndo = memBdIt->second;
        fFoundBreakdownUndo = true;
    } else if (db && db->Read(std::make_pair('V', blockHash), bUndo)) {
        fFoundBreakdownUndo = true;
    }

    if (fMemoryOnly) {
        mapMemoryVerifyUndos.erase(blockHash);
        mapMemoryVerifyBreakdownUndos.erase(blockHash);
        fVerifyDirty = true;
        ApplyUndoInMemory(undo);
        if (fFoundBreakdownUndo) {
            ApplyBreakdownUndoInMemory(bUndo, blockHash);
        } else {
            for (const auto& undoEntry : undo.vEntries) {
                auto bdIt = mapBreakdowns.find(undoEntry.scriptPubKey);
                if (bdIt != mapBreakdowns.end() &&
                    (!undoEntry.fHadPrevious || undoEntry.prevEntry.nBalance <= 0 ||
                     bdIt->second.Total() > undoEntry.prevEntry.nBalance)) {
                    mapBreakdowns.erase(bdIt);
                }
            }
            if (attrTipBlockHash == blockHash) {
                attrTipBlockHash.SetNull();
            }
        }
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

        if (fFoundBreakdownUndo) {
            for (const auto& bdUndoEntry : bUndo.vEntries) {
                auto entryIt = std::find_if(undo.vEntries.begin(), undo.vEntries.end(),
                    [&](const CRewardLedgerUndoEntry& ue) { return ue.scriptPubKey == bdUndoEntry.scriptPubKey; });
                const bool fEntryValid = (entryIt != undo.vEntries.end() && entryIt->fHadPrevious &&
                                          bdUndoEntry.prevBreakdown.Total() <= entryIt->prevEntry.nBalance);
                if (bdUndoEntry.fHadPrevious &&
                    !bdUndoEntry.prevBreakdown.IsZero() &&
                    !bdUndoEntry.prevBreakdown.HasNegative() &&
                    fEntryValid) {
                    batch.Write(std::make_pair('B', bdUndoEntry.scriptPubKey), bdUndoEntry.prevBreakdown);
                } else {
                    batch.Erase(std::make_pair('B', bdUndoEntry.scriptPubKey));
                }
            }
            for (const CScript& flScript : bUndo.vFlushedScripts) {
                batch.Erase(std::make_pair('F', std::make_pair(blockHash, flScript)));
            }
            batch.Erase(std::make_pair('V', blockHash));
            if (!bUndo.prevAttrTipBlockHash.IsNull()) {
                batch.Write(std::make_pair('A', std::string("attr_tip")), bUndo.prevAttrTipBlockHash);
            } else {
                batch.Erase(std::make_pair('A', std::string("attr_tip")));
            }
        } else {
            for (const auto& undoEntry : undo.vEntries) {
                auto bdIt = mapBreakdowns.find(undoEntry.scriptPubKey);
                if (bdIt != mapBreakdowns.end() &&
                    (!undoEntry.fHadPrevious || undoEntry.prevEntry.nBalance <= 0 ||
                     bdIt->second.Total() > undoEntry.prevEntry.nBalance)) {
                    batch.Erase(std::make_pair('B', undoEntry.scriptPubKey));
                }
            }
            if (attrTipBlockHash == blockHash) {
                batch.Erase(std::make_pair('A', std::string("attr_tip")));
            }
        }

        if (!db->WriteBatch(batch, true)) {
            return false;
        }
    }

    ApplyUndoInMemory(undo);
    if (fFoundBreakdownUndo) {
        ApplyBreakdownUndoInMemory(bUndo, blockHash);
    } else {
        for (const auto& undoEntry : undo.vEntries) {
            auto bdIt = mapBreakdowns.find(undoEntry.scriptPubKey);
            if (bdIt != mapBreakdowns.end() &&
                (!undoEntry.fHadPrevious || undoEntry.prevEntry.nBalance <= 0 ||
                 bdIt->second.Total() > undoEntry.prevEntry.nBalance)) {
                mapBreakdowns.erase(bdIt);
            }
        }
        if (attrTipBlockHash == blockHash) {
            attrTipBlockHash.SetNull();
        }
    }
    return true;
}

bool CRewardLedgerManager::ApplyBackfill(
    const uint256& expectedTipHash,
    const std::map<CScript, CRewardBreakdown>& liveBreakdowns,
    const std::vector<std::tuple<uint256, CScript, CRewardBreakdown>>& flushedBreakdowns)
{
    LOCK(cs);
    if (tipBlockHash != expectedTipHash) {
        return false;
    }

    std::map<CScript, CRewardBreakdown> validatedLive;
    for (const auto& kv : liveBreakdowns) {
        if (kv.second.IsZero() || kv.second.HasNegative()) {
            continue;
        }
        auto entryIt = mapEntries.find(kv.first);
        if (entryIt != mapEntries.end() && kv.second.Total() <= entryIt->second.nBalance) {
            validatedLive.emplace(kv.first, kv.second);
        }
    }

    if (db) {
        CDBBatch batch;
        for (const auto& oldKv : mapBreakdowns) {
            if (validatedLive.count(oldKv.first) == 0) {
                batch.Erase(std::make_pair('B', oldKv.first));
            }
        }
        for (const auto& kv : validatedLive) {
            batch.Write(std::make_pair('B', kv.first), kv.second);
        }
        for (const auto& item : flushedBreakdowns) {
            const uint256& blkHash = std::get<0>(item);
            const CScript& scr = std::get<1>(item);
            const CRewardBreakdown& bd = std::get<2>(item);
            if (!blkHash.IsNull() && !scr.empty() && !bd.IsZero() && !bd.HasNegative()) {
                batch.Write(std::make_pair('F', std::make_pair(blkHash, scr)), bd);
            }
        }
        batch.Write(std::make_pair('A', std::string("attr_tip")), tipBlockHash);
        if (!db->WriteBatch(batch, true)) {
            return false;
        }
    }

    mapBreakdowns = std::move(validatedLive);
    attrTipBlockHash = tipBlockHash;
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
            batch.Erase(std::make_pair('V', h));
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

void CRewardLedgerManager::ExportSnapshotState(
    CRewardLedgerTipMeta& metaOut,
    std::vector<std::pair<CScript, CAccruedRewardEntry>>& entriesOut) const
{
    LOCK(cs);
    metaOut.tipBlockHash = tipBlockHash;
    metaOut.tipHeight = tipHeight;
    metaOut.nTotalAccrued = nTotalAccrued;
    entriesOut.assign(mapEntries.begin(), mapEntries.end());
}

bool CRewardLedgerManager::ImportSnapshotState(
    const CRewardLedgerTipMeta& meta,
    const std::vector<std::pair<CScript, CAccruedRewardEntry>>& entries)
{
    if (meta.nTotalAccrued < 0) {
        return false;
    }

    __int128 runningSum = 0;
    for (size_t i = 0; i < entries.size(); ++i) {
        const auto& kv = entries[i];
        if (kv.first.empty() || kv.second.nBalance <= 0) {
            return false;
        }
        if (i > 0 && !(entries[i - 1].first < kv.first)) {
            return false;
        }
        runningSum += kv.second.nBalance;
    }
    if (runningSum != static_cast<__int128>(meta.nTotalAccrued)) {
        return false;
    }

    LOCK(cs);
    if (db) {
        CDBBatch batch;
        {
            std::unique_ptr<CDBIterator> itR(db->NewIterator());
            itR->Seek('R');
            while (itR->Valid()) {
                std::pair<char, CScript> key;
                if (!itR->GetKey(key) || key.first != 'R') {
                    break;
                }
                batch.Erase(key);
                itR->Next();
            }
        }
        {
            std::unique_ptr<CDBIterator> itB(db->NewIterator());
            itB->Seek('B');
            while (itB->Valid()) {
                std::pair<char, CScript> key;
                if (!itB->GetKey(key) || key.first != 'B') {
                    break;
                }
                batch.Erase(key);
                itB->Next();
            }
        }
        for (const char prefix : {'U', 'V'}) {
            std::unique_ptr<CDBIterator> itH(db->NewIterator());
            itH->Seek(prefix);
            while (itH->Valid()) {
                std::pair<char, uint256> key;
                if (!itH->GetKey(key) || key.first != prefix) {
                    break;
                }
                batch.Erase(key);
                itH->Next();
            }
        }
        {
            std::unique_ptr<CDBIterator> itF(db->NewIterator());
            itF->Seek('F');
            while (itF->Valid()) {
                std::pair<char, std::pair<uint256, CScript>> key;
                if (!itF->GetKey(key) || key.first != 'F') {
                    break;
                }
                batch.Erase(key);
                itF->Next();
            }
        }
        batch.Erase(std::make_pair('A', std::string("attr_tip")));
        batch.Write(std::make_pair('M', std::string("tip")), meta);
        for (const auto& kv : entries) {
            batch.Write(std::make_pair('R', kv.first), kv.second);
        }
        if (!db->WriteBatch(batch, /*fSync=*/true)) {
            return false;
        }
    }

    ClearInMemoryState();
    tipBlockHash = meta.tipBlockHash;
    tipHeight = meta.tipHeight;
    nTotalAccrued = meta.nTotalAccrued;
    nIndexedThreshold = GetRewardFlushThreshold(std::max(1, tipHeight));
    for (const auto& kv : entries) {
        mapEntries.emplace(kv.first, kv.second);
        IndexInsert(kv.first, kv.second);
    }
    return true;
}

uint256 ComputeRewardLedgerStateHash(
    const CRewardLedgerTipMeta& meta,
    const std::vector<std::pair<CScript, CAccruedRewardEntry>>& entries)
{
    CHashWriter ss(SER_DISK, CLIENT_VERSION);
    ss << meta;
    WriteCompactSize(ss, entries.size());
    for (const auto& kv : entries) {
        ss << *(const CScriptBase*)(&kv.first);
        ss << kv.second;
    }
    return ss.GetHash();
}

} // namespace rewardledger
