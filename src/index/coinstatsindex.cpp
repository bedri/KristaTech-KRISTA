// Copyright (c) 2020-2024 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "index/coinstatsindex.h"

#include "main.h"
#include "primitives/block.h"
#include "util.h"

#include <utility>

namespace {

static constexpr char DB_BEST_BLOCK = 'B';
static constexpr char DB_MUHASH_STATE = 'M';
static constexpr char DB_BLOCK_STATS = 'S';
static constexpr int COINSTATS_BATCH_INTERVAL = 256;

struct RunningCoinStatsState {
    uint256 best_block_hash;
    MuHash3072 muhash;
    CoinStatsEntry entry;

    ADD_SERIALIZE_METHODS;

    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action)
    {
        READWRITE(best_block_hash);
        READWRITE(muhash);
        READWRITE(entry);
    }
};

} // namespace

std::unique_ptr<CoinStatsIndex> g_coinstats_index;

CoinStatsIndex::CoinStatsIndex(size_t n_cache_size, bool f_memory, bool f_wipe)
{
    const fs::path path = GetDataDir() / "indexes" / "coinstats";
    if (!f_memory) {
        TryCreateDirectory(path);
    }
    m_db.reset(new CDBWrapper(path, n_cache_size, f_memory, f_wipe));
}

CoinStatsIndex::~CoinStatsIndex() = default;

bool CoinStatsIndex::LoadUndoForIndex(const CBlockIndex* pindex, const CBlock& block, CBlockUndo& undoOut) const
{
    undoOut.vtxundo.clear();
    if (!pindex || pindex->nHeight <= 0) {
        return true;
    }
    const CDiskBlockPos pos = pindex->GetUndoPos();
    if (!pos.IsNull()) {
        if (!pindex->pprev || !UndoReadFromDisk(undoOut, pos, pindex->pprev->GetBlockHash())) {
            return error("%s: failed to read undo data for block %d (%s)",
                         __func__, pindex->nHeight, pindex->GetBlockHash().ToString());
        }
        return true;
    }
    if (block.vtx.size() > 1) {
        return error("%s: missing undo data for non-genesis block %d (%s)",
                     __func__, pindex->nHeight, pindex->GetBlockHash().ToString());
    }
    return true;
}

bool CoinStatsIndex::ApplyBlockStatsDelta(const CBlock& block, int nHeight, const CBlockUndo& block_undo, bool fConnect)
{
    // Height 0 (genesis): ConnectBlock skips inserting genesis coinbase outputs into pcoinsTip.
    if (nHeight == 0) {
        return true;
    }

    if (block.vtx.size() > 1 && block_undo.vtxundo.size() != block.vtx.size() - 1) {
        return error("%s: undo tx count mismatch at height %d (vtx=%u, vtxundo=%u)",
                     __func__, nHeight,
                     static_cast<unsigned int>(block.vtx.size()),
                     static_cast<unsigned int>(block_undo.vtxundo.size()));
    }

    CAmount block_in_value = 0;
    CAmount block_out_value = 0;
    CAmount block_unspendable = 0;

    for (size_t txIdx = 0; txIdx < block.vtx.size(); ++txIdx) {
        const CTransaction& tx = block.vtx[txIdx];
        const uint256& txid = tx.GetHash();
        const bool fCoinBase = tx.IsCoinBase();
        const bool fCoinStake = tx.IsCoinStake();

        for (size_t outIdx = 0; outIdx < tx.vout.size(); ++outIdx) {
            const CTxOut& txout = tx.vout[outIdx];
            block_out_value += txout.nValue;
            if (txout.scriptPubKey.IsUnspendable()) {
                block_unspendable += txout.nValue;
                continue;
            }
            const COutPoint outpoint(txid, static_cast<uint32_t>(outIdx));
            const Coin coin(txout, nHeight, fCoinBase, fCoinStake);
            ApplyCoinToMuHash(m_muhash, outpoint, coin, fConnect);
            if (fConnect) {
                ++m_txouts;
                m_bogo_size += GetCoinBogoSize(txout.scriptPubKey);
                m_total_amount += txout.nValue;
            } else {
                --m_txouts;
                m_bogo_size -= GetCoinBogoSize(txout.scriptPubKey);
                m_total_amount -= txout.nValue;
            }
        }

        if (txIdx > 0) {
            const CTxUndo& txUndo = block_undo.vtxundo[txIdx - 1];
            if (txUndo.vprevout.size() != tx.vin.size()) {
                return error("%s: undo input count mismatch at height %d tx %u",
                             __func__, nHeight, static_cast<unsigned int>(txIdx));
            }
            for (size_t inIdx = 0; inIdx < tx.vin.size(); ++inIdx) {
                const CTxIn& txin = tx.vin[inIdx];
                const Coin& prevout = txUndo.vprevout[inIdx];
                // Skip null prevouts / Zero-Coin PoW inputs matching UpdateCoins() in main.cpp
                if (txin.prevout.IsNull() || prevout.IsSpent()) {
                    continue;
                }
                block_in_value += prevout.out.nValue;
                ApplyCoinToMuHash(m_muhash, txin.prevout, prevout, !fConnect);
                if (fConnect) {
                    --m_txouts;
                    m_bogo_size -= GetCoinBogoSize(prevout.out.scriptPubKey);
                    m_total_amount -= prevout.out.nValue;
                } else {
                    ++m_txouts;
                    m_bogo_size += GetCoinBogoSize(prevout.out.scriptPubKey);
                    m_total_amount += prevout.out.nValue;
                }
            }
        }
    }

    const CAmount subsidy_delta = block_out_value - block_in_value;
    if (fConnect) {
        m_total_subsidy += subsidy_delta;
        m_total_unspendable_amount += block_unspendable;
    } else {
        m_total_subsidy -= subsidy_delta;
        m_total_unspendable_amount -= block_unspendable;
    }

    return true;
}

CoinStatsEntry CoinStatsIndex::SnapshotCurrentEntry() const
{
    CoinStatsEntry entry;
    entry.muhash = m_muhash.GetHash();
    entry.txouts = m_txouts;
    entry.bogo_size = m_bogo_size;
    entry.total_amount = m_total_amount;
    entry.total_subsidy = m_total_subsidy;
    entry.total_unspendable_amount = m_total_unspendable_amount;
    return entry;
}

bool CoinStatsIndex::Init(const CChain& chain, const std::function<bool()>& check_interrupt)
{
    if (!m_db) {
        return false;
    }

    const CBlockIndex* pindex_best = nullptr;
    {
        LOCK(m_cs);
        m_synced.store(false, std::memory_order_release);
        m_best_block_index = nullptr;
        m_muhash = MuHash3072();
        m_txouts = 0;
        m_bogo_size = 0;
        m_total_amount = 0;
        m_total_subsidy = 0;
        m_total_unspendable_amount = 0;

        CBlockLocator locator;
        RunningCoinStatsState running;
        if (m_db->Read(DB_BEST_BLOCK, locator) && !locator.IsNull() &&
            m_db->Read(DB_MUHASH_STATE, running)) {
            const CBlockIndex* pindex_fork = FindForkInGlobalIndex(chain, locator);
            const CBlockIndex* pindex_saved = nullptr;
            if (!running.best_block_hash.IsNull()) {
                auto it = mapBlockIndex.find(running.best_block_hash);
                if (it != mapBlockIndex.end()) {
                    pindex_saved = it->second;
                }
            }

            m_muhash = running.muhash;
            m_txouts = running.entry.txouts;
            m_bogo_size = running.entry.bogo_size;
            m_total_amount = running.entry.total_amount;
            m_total_subsidy = running.entry.total_subsidy;
            m_total_unspendable_amount = running.entry.total_unspendable_amount;
            m_best_block_index = pindex_saved;

            // If an offline reorg moved chainActive onto a sibling fork, unwind back to fork ancestor.
            while (m_best_block_index && m_best_block_index != pindex_fork) {
                const CBlockIndex* pwalk = m_best_block_index;
                if (!(pwalk->nStatus & BLOCK_HAVE_DATA)) {
                    return error("%s: cannot rewind coinstatsindex across pruned block %d", __func__, pwalk->nHeight);
                }
                CBlock block;
                if (!ReadBlockFromDisk(block, pwalk)) {
                    return error("%s: failed to read block %d during rewind", __func__, pwalk->nHeight);
                }
                CBlockUndo undo;
                if (!LoadUndoForIndex(pwalk, block, undo)) {
                    return false;
                }
                if (!ApplyBlockStatsDelta(block, pwalk->nHeight, undo, /*fConnect=*/false)) {
                    return false;
                }
                m_db->Erase(std::make_pair(DB_BLOCK_STATS, pwalk->GetBlockHash()));
                m_best_block_index = pwalk->pprev;
            }

            if (m_best_block_index != pindex_fork) {
                return error("%s: coinstatsindex DB out of sync with chain; please restart with -reindex", __func__);
            }

            if (pindex_saved && pindex_saved != m_best_block_index) {
                RunningCoinStatsState updated;
                updated.best_block_hash = m_best_block_index ? m_best_block_index->GetBlockHash() : uint256();
                updated.muhash = m_muhash;
                updated.entry = SnapshotCurrentEntry();
                CDBBatch rewindBatch;
                if (m_best_block_index) {
                    rewindBatch.Write(DB_BEST_BLOCK, chain.GetLocator(m_best_block_index));
                    rewindBatch.Write(DB_MUHASH_STATE, updated);
                } else {
                    rewindBatch.Erase(DB_BEST_BLOCK);
                    rewindBatch.Erase(DB_MUHASH_STATE);
                }
                if (!m_db->WriteBatch(rewindBatch, true)) {
                    return error("%s: failed to persist rewound coinstats state", __func__);
                }
            }

            pindex_best = m_best_block_index;
        }
    }

    const int tip_height = chain.Height();
    const int next_height = pindex_best ? (pindex_best->nHeight + 1) : 0;

    if (tip_height < next_height) {
        LOCK(m_cs);
        m_synced.store(true, std::memory_order_release);
        return true;
    }

    LogPrintf("CoinStatsIndex: syncing from height %d to %d\n", next_height, tip_height);

    CDBBatch batch;
    int batched_count = 0;

    for (int h = next_height; h <= tip_height; ++h) {
        if (check_interrupt && check_interrupt()) {
            LogPrintf("CoinStatsIndex: interrupted during initial sync at height %d\n", h);
            return false;
        }

        const CBlockIndex* pindex = chain[h];
        if (!pindex) {
            return error("%s: missing chain entry at height %d", __func__, h);
        }
        if (!(pindex->nStatus & BLOCK_HAVE_DATA)) {
            return error("%s: cannot build coinstats index at height %d because block data is unavailable",
                         __func__, h);
        }

        CBlock block;
        if (!ReadBlockFromDisk(block, pindex)) {
            return error("%s: failed to read block %d (%s)", __func__, h, pindex->GetBlockHash().ToString());
        }

        CBlockUndo block_undo;
        if (!LoadUndoForIndex(pindex, block, block_undo)) {
            return false;
        }

        CoinStatsEntry entry;
        {
            LOCK(m_cs);
            if (!ApplyBlockStatsDelta(block, h, block_undo, /*fConnect=*/true)) {
                return false;
            }
            m_best_block_index = pindex;
            entry = SnapshotCurrentEntry();
        }

        batch.Write(std::make_pair(DB_BLOCK_STATS, pindex->GetBlockHash()), entry);
        ++batched_count;

        if (batched_count >= COINSTATS_BATCH_INTERVAL || h == tip_height) {
            LOCK(m_cs);
            RunningCoinStatsState state;
            state.best_block_hash = pindex->GetBlockHash();
            state.muhash = m_muhash;
            state.entry = entry;
            batch.Write(DB_BEST_BLOCK, chain.GetLocator(pindex));
            batch.Write(DB_MUHASH_STATE, state);
            if (!m_db->WriteBatch(batch, h == tip_height)) {
                return error("%s: failed writing coinstats batch at height %d", __func__, h);
            }
            batch.Clear();
            batched_count = 0;
        }
    }

    {
        LOCK(m_cs);
        m_synced.store(true, std::memory_order_release);
    }

    LogPrintf("CoinStatsIndex: synced to height %d\n", tip_height);
    return true;
}

bool CoinStatsIndex::WriteBlock(const CBlock& block, const CBlockIndex* pindex, const CBlockUndo* pblock_undo)
{
    if (!m_db || !pindex) {
        return false;
    }

    CBlockUndo local_undo;
    const CBlockUndo* undo_ptr = pblock_undo;
    if (!undo_ptr) {
        if (!LoadUndoForIndex(pindex, block, local_undo)) {
            return false;
        }
        undo_ptr = &local_undo;
    }

    LOCK(m_cs);
    if (pindex->nHeight > 0 && pindex->pprev != m_best_block_index) {
        return error("%s: non-contiguous block write at height %d", __func__, pindex->nHeight);
    }

    const MuHash3072 saved_muhash = m_muhash;
    const uint64_t saved_txouts = m_txouts;
    const uint64_t saved_bogo_size = m_bogo_size;
    const CAmount saved_total_amount = m_total_amount;
    const CAmount saved_total_subsidy = m_total_subsidy;
    const CAmount saved_total_unspendable_amount = m_total_unspendable_amount;
    const CBlockIndex* saved_best_block_index = m_best_block_index;

    auto rollbackInMemoryState = [&]() {
        m_muhash = saved_muhash;
        m_txouts = saved_txouts;
        m_bogo_size = saved_bogo_size;
        m_total_amount = saved_total_amount;
        m_total_subsidy = saved_total_subsidy;
        m_total_unspendable_amount = saved_total_unspendable_amount;
        m_best_block_index = saved_best_block_index;
    };

    if (!ApplyBlockStatsDelta(block, pindex->nHeight, *undo_ptr, /*fConnect=*/true)) {
        rollbackInMemoryState();
        return false;
    }

    const CoinStatsEntry entry = SnapshotCurrentEntry();
    RunningCoinStatsState state;
    state.best_block_hash = pindex->GetBlockHash();
    state.muhash = m_muhash;
    state.entry = entry;

    CDBBatch batch;
    batch.Write(std::make_pair(DB_BLOCK_STATS, pindex->GetBlockHash()), entry);
    batch.Write(DB_BEST_BLOCK, chainActive.GetLocator(pindex));
    batch.Write(DB_MUHASH_STATE, state);
    if (!m_db->WriteBatch(batch, /*fSync=*/false)) {
        rollbackInMemoryState();
        return error("%s: failed writing coinstats entry at height %d", __func__, pindex->nHeight);
    }

    m_best_block_index = pindex;
    m_synced.store(true, std::memory_order_release);
    return true;
}

bool CoinStatsIndex::UndoBlock(const CBlock& block, const CBlockIndex* pindex, const CBlockUndo* pblock_undo)
{
    if (!m_db || !pindex) {
        return false;
    }

    CBlockUndo local_undo;
    const CBlockUndo* undo_ptr = pblock_undo;
    if (!undo_ptr) {
        if (!LoadUndoForIndex(pindex, block, local_undo)) {
            return false;
        }
        undo_ptr = &local_undo;
    }

    LOCK(m_cs);
    if (m_best_block_index != pindex) {
        return error("%s: expected best block %s, got %s",
                     __func__,
                     m_best_block_index ? m_best_block_index->GetBlockHash().ToString() : "null",
                     pindex->GetBlockHash().ToString());
    }

    const MuHash3072 saved_muhash = m_muhash;
    const uint64_t saved_txouts = m_txouts;
    const uint64_t saved_bogo_size = m_bogo_size;
    const CAmount saved_total_amount = m_total_amount;
    const CAmount saved_total_subsidy = m_total_subsidy;
    const CAmount saved_total_unspendable_amount = m_total_unspendable_amount;
    const CBlockIndex* saved_best_block_index = m_best_block_index;

    auto rollbackInMemoryState = [&]() {
        m_muhash = saved_muhash;
        m_txouts = saved_txouts;
        m_bogo_size = saved_bogo_size;
        m_total_amount = saved_total_amount;
        m_total_subsidy = saved_total_subsidy;
        m_total_unspendable_amount = saved_total_unspendable_amount;
        m_best_block_index = saved_best_block_index;
    };

    if (!ApplyBlockStatsDelta(block, pindex->nHeight, *undo_ptr, /*fConnect=*/false)) {
        rollbackInMemoryState();
        return false;
    }

    const CBlockIndex* next_best = pindex->pprev;

    CDBBatch batch;
    batch.Erase(std::make_pair(DB_BLOCK_STATS, pindex->GetBlockHash()));
    if (next_best) {
        RunningCoinStatsState state;
        state.best_block_hash = next_best->GetBlockHash();
        state.muhash = m_muhash;
        state.entry = SnapshotCurrentEntry();
        batch.Write(DB_BEST_BLOCK, chainActive.GetLocator(next_best));
        batch.Write(DB_MUHASH_STATE, state);
    } else {
        batch.Erase(DB_BEST_BLOCK);
        batch.Erase(DB_MUHASH_STATE);
    }

    if (!m_db->WriteBatch(batch, /*fSync=*/true)) {
        rollbackInMemoryState();
        return error("%s: failed rewinding coinstats index at height %d", __func__, pindex->nHeight);
    }

    m_best_block_index = next_best;
    return true;
}

bool CoinStatsIndex::LookupStats(const CBlockIndex* pindex, CoinStatsEntry& stats_out) const
{
    if (!pindex || !m_db) {
        return false;
    }
    LOCK(m_cs);
    if (!m_best_block_index || pindex->nHeight > m_best_block_index->nHeight) {
        return false;
    }
    return m_db->Read(std::make_pair(DB_BLOCK_STATS, pindex->GetBlockHash()), stats_out);
}

int CoinStatsIndex::GetBestBlockHeight() const
{
    LOCK(m_cs);
    return m_best_block_index ? m_best_block_index->nHeight : -1;
}

CoinStatsIndex::Summary CoinStatsIndex::GetSummary() const
{
    LOCK(m_cs);
    Summary summary;
    summary.name = "coinstatsindex";
    summary.synced = m_synced.load(std::memory_order_acquire);
    summary.best_block_height = m_best_block_index ? m_best_block_index->nHeight : 0;
    return summary;
}

void CoinStatsIndex::Flush()
{
    if (m_db) {
        m_db->Sync();
    }
}
