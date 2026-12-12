// Copyright (c) 2020-2024 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_INDEX_COINSTATSINDEX_H
#define KRISTATECH_INDEX_COINSTATSINDEX_H

#include "amount.h"
#include "chain.h"
#include "crypto/muhash.h"
#include "dbwrapper.h"
#include "serialize.h"
#include "sync.h"
#include "uint256.h"
#include "undo.h"

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <string>

static constexpr size_t DEFAULT_COINSTATS_INDEX_CACHE = 4 << 20; //!< 4 MiB LevelDB cache

struct CoinStatsEntry {
    uint256 muhash;
    uint64_t txouts{0};
    uint64_t bogo_size{0};
    CAmount total_amount{0};
    CAmount total_subsidy{0};
    CAmount total_unspendable_amount{0};

    ADD_SERIALIZE_METHODS;

    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action)
    {
        READWRITE(muhash);
        READWRITE(txouts);
        READWRITE(bogo_size);
        READWRITE(total_amount);
        READWRITE(total_subsidy);
        READWRITE(total_unspendable_amount);
    }
};

/**
 * Persistent LevelDB index tracking UTXO set statistics and rolling MuHash3072
 * commitments at every active block height (-coinstatsindex).
 */
class CoinStatsIndex
{
public:
    struct Summary {
        std::string name{"coinstatsindex"};
        bool synced{false};
        int best_block_height{0};
    };

private:
    std::unique_ptr<CDBWrapper> m_db;

    mutable RecursiveMutex m_cs;
    const CBlockIndex* m_best_block_index{nullptr};
    MuHash3072 m_muhash;
    uint64_t m_txouts{0};
    uint64_t m_bogo_size{0};
    CAmount m_total_amount{0};
    CAmount m_total_subsidy{0};
    CAmount m_total_unspendable_amount{0};
    std::atomic<bool> m_synced{false};

    bool ApplyBlockStatsDelta(const CBlock& block, int nHeight, const CBlockUndo& block_undo, bool fConnect);
    CoinStatsEntry SnapshotCurrentEntry() const;
    bool LoadUndoForIndex(const CBlockIndex* pindex, const CBlock& block, CBlockUndo& undoOut) const;

public:
    CoinStatsIndex(size_t n_cache_size = DEFAULT_COINSTATS_INDEX_CACHE, bool f_memory = false, bool f_wipe = false);
    ~CoinStatsIndex();

    bool Init(const CChain& chain, const std::function<bool()>& check_interrupt = nullptr);
    bool WriteBlock(const CBlock& block, const CBlockIndex* pindex, const CBlockUndo* pblock_undo = nullptr);
    bool UndoBlock(const CBlock& block, const CBlockIndex* pindex, const CBlockUndo* pblock_undo = nullptr);

    bool LookupStats(const CBlockIndex* pindex, CoinStatsEntry& stats_out) const;

    int GetBestBlockHeight() const;
    bool IsSynced() const { return m_synced.load(std::memory_order_acquire); }
    Summary GetSummary() const;

    void Flush();
};

/** Global UTXO stats / MuHash index (null when -coinstatsindex is disabled). */
extern std::unique_ptr<CoinStatsIndex> g_coinstats_index;

#endif // KRISTATECH_INDEX_COINSTATSINDEX_H
