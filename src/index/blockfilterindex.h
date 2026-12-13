// Copyright (c) 2018-2024 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_INDEX_BLOCKFILTERINDEX_H
#define KRISTATECH_INDEX_BLOCKFILTERINDEX_H

#include "blockfilter.h"
#include "chain.h"
#include "dbwrapper.h"
#include "sync.h"
#include "uint256.h"
#include "undo.h"

#include <atomic>
#include <cstddef>
#include <functional>
#include <memory>
#include <string>
#include <vector>

static constexpr size_t DEFAULT_FILTER_INDEX_CACHE = 4 << 20; //!< 4 MiB LevelDB cache

/**
 * Persistent LevelDB index of BIP-157/158 compact block filters and chained
 * filter headers. Keeps pace with chainActive through Init/SyncToTip on startup
 * and WriteBlock/RewindTo during block connection and disconnection.
 */
class BlockFilterIndex
{
public:
    struct Summary {
        std::string name;
        bool synced{false};
        int best_block_height{-1};
    };

private:
    const BlockFilterType m_filter_type;
    const std::string m_name;
    std::unique_ptr<CDBWrapper> m_db;

    mutable RecursiveMutex m_cs;
    const CBlockIndex* m_best_block_index{nullptr};
    uint256 m_best_filter_header;
    std::atomic<bool> m_synced{false};

    bool ReadFilterFromDB(const uint256& block_hash, BlockFilter& filter_out) const;
    bool ReadHashAndHeaderFromDB(const uint256& block_hash, uint256& filter_hash_out, uint256& filter_header_out) const;

public:
    BlockFilterIndex(BlockFilterType filter_type, size_t n_cache_size = DEFAULT_FILTER_INDEX_CACHE,
                     bool f_memory = false, bool f_wipe = false);
    ~BlockFilterIndex();

    BlockFilterType GetFilterType() const { return m_filter_type; }
    const std::string& GetName() const { return m_name; }

    /**
     * Initialize DB state and catch up to the current active chain tip.
     * Fails if required historical blocks or undo data have already been pruned.
     */
    bool Init(const CChain& chain, const std::function<bool()>& check_interrupt = nullptr);

    /**
     * Index a newly connected block (with optional pre-loaded undo data).
     */
    bool WriteBlock(const CBlock& block, const CBlockIndex* pindex, const CBlockUndo* pblock_undo = nullptr);

    /**
     * Rewind the index back to pindex_target (exclusive of disconnected blocks).
     */
    bool RewindTo(const CBlockIndex* pindex_target);

    bool LookupFilter(const CBlockIndex* pindex, BlockFilter& filter_out) const;
    bool LookupFilterHeader(const CBlockIndex* pindex, uint256& header_out) const;
    bool LookupFilterByHash(const uint256& block_hash, int height, BlockFilter& filter_out) const;
    bool LookupFilterHeaderByHash(const uint256& block_hash, int height, uint256& header_out) const;
    bool LookupFilterHashByHash(const uint256& block_hash, int height, uint256& hash_out) const;
    bool LookupFilterRange(int start_height, const CBlockIndex* stop_index, std::vector<BlockFilter>& filters_out) const;
    bool LookupFilterHashRange(int start_height, const CBlockIndex* stop_index, std::vector<uint256>& hashes_out) const;

    int GetBestBlockHeight() const;
    bool IsSynced() const { return m_synced.load(std::memory_order_acquire); }
    Summary GetSummary() const;

    void Flush();
};

/** Global basic compact block filter index (null when -blockfilterindex is disabled). */
extern std::unique_ptr<BlockFilterIndex> g_blockfilter_index;

/** Retrieve an initialized filter index by type, or nullptr if disabled/unsupported. */
BlockFilterIndex* GetBlockFilterIndex(BlockFilterType filter_type);

#endif // KRISTATECH_INDEX_BLOCKFILTERINDEX_H
