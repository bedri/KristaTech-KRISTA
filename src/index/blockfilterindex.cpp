// Copyright (c) 2018-2024 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "index/blockfilterindex.h"

#include "main.h"
#include "primitives/block.h"
#include "util.h"

#include <utility>

namespace {

static constexpr char DB_BEST_BLOCK = 'B';
static constexpr char DB_FILTER_DATA = 'f';
static constexpr char DB_FILTER_HEADER = 'h';
static constexpr int SYNC_BATCH_FLUSH_INTERVAL = 256;

struct FilterHeaderPair {
    uint256 filter_hash;
    uint256 filter_header;

    ADD_SERIALIZE_METHODS;

    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action)
    {
        READWRITE(filter_hash);
        READWRITE(filter_header);
    }
};

} // namespace

std::unique_ptr<BlockFilterIndex> g_blockfilter_index;

BlockFilterIndex* GetBlockFilterIndex(BlockFilterType filter_type)
{
    if (filter_type == BlockFilterType::BASIC) {
        return g_blockfilter_index.get();
    }
    return nullptr;
}

BlockFilterIndex::BlockFilterIndex(BlockFilterType filter_type, size_t n_cache_size,
                                 bool f_memory, bool f_wipe)
    : m_filter_type(filter_type),
      m_name(BlockFilterTypeName(filter_type))
{
    const fs::path path = GetDataDir() / "indexes" / "blockfilter" / m_name;
    if (!f_memory) {
        TryCreateDirectory(path);
    }
    m_db.reset(new CDBWrapper(path, n_cache_size, f_memory, f_wipe));
}

BlockFilterIndex::~BlockFilterIndex() = default;

bool BlockFilterIndex::ReadFilterFromDB(const uint256& block_hash, BlockFilter& filter_out) const
{
    std::vector<unsigned char> encoded;
    if (!m_db || !m_db->Read(std::make_pair(DB_FILTER_DATA, block_hash), encoded)) {
        return false;
    }
    try {
        filter_out = BlockFilter(m_filter_type, block_hash, std::move(encoded), /*skip_decode_check=*/true);
    } catch (const std::exception&) {
        return false;
    }
    return true;
}

bool BlockFilterIndex::ReadHashAndHeaderFromDB(const uint256& block_hash, uint256& filter_hash_out,
                                               uint256& filter_header_out) const
{
    FilterHeaderPair pair;
    if (!m_db || !m_db->Read(std::make_pair(DB_FILTER_HEADER, block_hash), pair)) {
        return false;
    }
    filter_hash_out = pair.filter_hash;
    filter_header_out = pair.filter_header;
    return true;
}

bool BlockFilterIndex::Init(const CChain& chain, const std::function<bool()>& check_interrupt)
{
    if (!m_db) {
        return false;
    }

    const CBlockIndex* pindex_best = nullptr;
    uint256 best_header;

    {
        LOCK(m_cs);
        CBlockLocator locator;
        if (m_db->Read(DB_BEST_BLOCK, locator) && !locator.IsNull()) {
            pindex_best = FindForkInGlobalIndex(chain, locator);
            while (pindex_best) {
                uint256 unused_hash;
                if (ReadHashAndHeaderFromDB(pindex_best->GetBlockHash(), unused_hash, best_header)) {
                    break;
                }
                pindex_best = pindex_best->pprev;
            }
        }

        m_best_block_index = pindex_best;
        m_best_filter_header = best_header;
        m_synced.store(false, std::memory_order_release);
    }

    const int tip_height = chain.Height();
    int next_height = pindex_best ? (pindex_best->nHeight + 1) : 0;

    if (tip_height < next_height) {
        LOCK(m_cs);
        m_synced.store(true, std::memory_order_release);
        return true;
    }

    LogPrintf("BlockFilterIndex(%s): syncing from height %d to %d\n", m_name, next_height, tip_height);

    CDBBatch batch;
    int batched_count = 0;
    uint256 prev_header = best_header;
    const CBlockIndex* last_indexed = pindex_best;

    for (int h = next_height; h <= tip_height; ++h) {
        if (check_interrupt && check_interrupt()) {
            LogPrintf("BlockFilterIndex(%s): interrupted during initial sync at height %d\n", m_name, h);
            return false;
        }

        const CBlockIndex* pindex = chain[h];
        if (!pindex) {
            return error("%s: missing chain entry at height %d", __func__, h);
        }

        if (!(pindex->nStatus & BLOCK_HAVE_DATA)) {
            return error("%s: cannot build %s filter at height %d because block data is pruned",
                         __func__, m_name, h);
        }

        CBlock block;
        if (!ReadBlockFromDisk(block, pindex)) {
            return error("%s: failed to read block %d (%s)", __func__, h, pindex->GetBlockHash().ToString());
        }

        CBlockUndo block_undo;
        if (h > 0) {
            const CDiskBlockPos pos = pindex->GetUndoPos();
            if (!pos.IsNull()) {
                if (!UndoReadFromDisk(block_undo, pos, pindex->pprev->GetBlockHash())) {
                    return error("%s: failed to read undo data for block %d (%s)",
                                 __func__, h, pindex->GetBlockHash().ToString());
                }
            } else if (block.vtx.size() > 1) {
                return error("%s: missing undo data for non-genesis block %d (%s)",
                             __func__, h, pindex->GetBlockHash().ToString());
            }
        }

        BlockFilter filter(m_filter_type, block, block_undo);
        const uint256 block_hash = pindex->GetBlockHash();
        const uint256 filter_hash = filter.GetHash();
        const uint256 filter_header = filter.ComputeHeader(prev_header);

        batch.Write(std::make_pair(DB_FILTER_DATA, block_hash), filter.GetEncodedFilter());
        batch.Write(std::make_pair(DB_FILTER_HEADER, block_hash), FilterHeaderPair{filter_hash, filter_header});

        prev_header = filter_header;
        last_indexed = pindex;
        ++batched_count;

        if (batched_count >= SYNC_BATCH_FLUSH_INTERVAL || h == tip_height) {
            batch.Write(DB_BEST_BLOCK, chain.GetLocator(last_indexed));
            if (!m_db->WriteBatch(batch, h == tip_height)) {
                return error("%s: failed to write batch at height %d", __func__, h);
            }
            batch.Clear();
            batched_count = 0;

            LOCK(m_cs);
            m_best_block_index = last_indexed;
            m_best_filter_header = prev_header;
        }
    }

    {
        LOCK(m_cs);
        m_synced.store(true, std::memory_order_release);
    }

    LogPrintf("BlockFilterIndex(%s): synced to height %d\n", m_name, tip_height);
    return true;
}

bool BlockFilterIndex::WriteBlock(const CBlock& block, const CBlockIndex* pindex, const CBlockUndo* pblock_undo)
{
    if (!m_db || !pindex) {
        return false;
    }

    CBlockUndo local_undo;
    const CBlockUndo* undo_ptr = pblock_undo;
    if (!undo_ptr) {
        if (pindex->nHeight > 0) {
            const CDiskBlockPos pos = pindex->GetUndoPos();
            if (!pos.IsNull()) {
                if (!UndoReadFromDisk(local_undo, pos, pindex->pprev->GetBlockHash())) {
                    return error("%s: failed to read undo data at height %d", __func__, pindex->nHeight);
                }
            } else if (block.vtx.size() > 1) {
                return error("%s: missing undo data at height %d", __func__, pindex->nHeight);
            }
        }
        undo_ptr = &local_undo;
    }

    LOCK(m_cs);

    uint256 prev_header;
    if (pindex->nHeight > 0) {
        if (!pindex->pprev) {
            return error("%s: missing pprev at height %d", __func__, pindex->nHeight);
        }
        if (m_best_block_index == pindex->pprev) {
            prev_header = m_best_filter_header;
        } else {
            uint256 unused_hash;
            if (!ReadHashAndHeaderFromDB(pindex->pprev->GetBlockHash(), unused_hash, prev_header)) {
                return error("%s: missing previous filter header at height %d", __func__, pindex->nHeight - 1);
            }
        }
    }

    BlockFilter filter(m_filter_type, block, *undo_ptr);
    const uint256 block_hash = pindex->GetBlockHash();
    const uint256 filter_hash = filter.GetHash();
    const uint256 filter_header = filter.ComputeHeader(prev_header);

    CDBBatch batch;
    batch.Write(std::make_pair(DB_FILTER_DATA, block_hash), filter.GetEncodedFilter());
    batch.Write(std::make_pair(DB_FILTER_HEADER, block_hash), FilterHeaderPair{filter_hash, filter_header});
    batch.Write(DB_BEST_BLOCK, chainActive.GetLocator(pindex));

    if (!m_db->WriteBatch(batch, /*fSync=*/false)) {
        return error("%s: failed writing block filter at height %d", __func__, pindex->nHeight);
    }

    m_best_block_index = pindex;
    m_best_filter_header = filter_header;
    m_synced.store(true, std::memory_order_release);
    return true;
}

bool BlockFilterIndex::RewindTo(const CBlockIndex* pindex_target)
{
    if (!m_db) {
        return false;
    }

    LOCK(m_cs);

    if (m_best_block_index == pindex_target) {
        return true;
    }

    CDBBatch batch;
    const CBlockIndex* pwalk = m_best_block_index;
    while (pwalk && pwalk != pindex_target) {
        const uint256 hash = pwalk->GetBlockHash();
        batch.Erase(std::make_pair(DB_FILTER_DATA, hash));
        batch.Erase(std::make_pair(DB_FILTER_HEADER, hash));
        if (pindex_target && pwalk->nHeight <= pindex_target->nHeight) {
            break;
        }
        pwalk = pwalk->pprev;
    }

    uint256 target_header;
    if (pindex_target) {
        uint256 unused_hash;
        if (!ReadHashAndHeaderFromDB(pindex_target->GetBlockHash(), unused_hash, target_header)) {
            return error("%s: missing filter header for target height %d", __func__, pindex_target->nHeight);
        }
        batch.Write(DB_BEST_BLOCK, chainActive.GetLocator(pindex_target));
    } else {
        batch.Erase(DB_BEST_BLOCK);
    }

    if (!m_db->WriteBatch(batch, /*fSync=*/true)) {
        return error("%s: failed rewinding block filter index", __func__);
    }

    m_best_block_index = pindex_target;
    m_best_filter_header = target_header;
    return true;
}

bool BlockFilterIndex::LookupFilter(const CBlockIndex* pindex, BlockFilter& filter_out) const
{
    if (!pindex) {
        return false;
    }
    LOCK(m_cs);
    if (!m_best_block_index || pindex->nHeight > m_best_block_index->nHeight) {
        return false;
    }
    return ReadFilterFromDB(pindex->GetBlockHash(), filter_out);
}

bool BlockFilterIndex::LookupFilterHeader(const CBlockIndex* pindex, uint256& header_out) const
{
    if (!pindex) {
        return false;
    }
    LOCK(m_cs);
    if (!m_best_block_index || pindex->nHeight > m_best_block_index->nHeight) {
        return false;
    }
    uint256 unused_hash;
    return ReadHashAndHeaderFromDB(pindex->GetBlockHash(), unused_hash, header_out);
}

bool BlockFilterIndex::LookupFilterByHash(const uint256& block_hash, int height, BlockFilter& filter_out) const
{
    if (height < 0) {
        return false;
    }
    LOCK(m_cs);
    if (!m_best_block_index || height > m_best_block_index->nHeight) {
        return false;
    }
    return ReadFilterFromDB(block_hash, filter_out);
}

bool BlockFilterIndex::LookupFilterHeaderByHash(const uint256& block_hash, int height, uint256& header_out) const
{
    if (height < 0) {
        return false;
    }
    LOCK(m_cs);
    if (!m_best_block_index || height > m_best_block_index->nHeight) {
        return false;
    }
    uint256 unused_hash;
    return ReadHashAndHeaderFromDB(block_hash, unused_hash, header_out);
}

bool BlockFilterIndex::LookupFilterHashByHash(const uint256& block_hash, int height, uint256& hash_out) const
{
    if (height < 0) {
        return false;
    }
    LOCK(m_cs);
    if (!m_best_block_index || height > m_best_block_index->nHeight) {
        return false;
    }
    uint256 unused_header;
    return ReadHashAndHeaderFromDB(block_hash, hash_out, unused_header);
}

bool BlockFilterIndex::LookupFilterRange(int start_height, const CBlockIndex* stop_index,
                                         std::vector<BlockFilter>& filters_out) const
{
    if (start_height < 0 || !stop_index || stop_index->nHeight < start_height) {
        return false;
    }

    LOCK(m_cs);
    if (!m_best_block_index || stop_index->nHeight > m_best_block_index->nHeight) {
        return false;
    }

    const int count = stop_index->nHeight - start_height + 1;
    std::vector<BlockFilter> result(count);

    const CBlockIndex* pwalk = stop_index;
    for (int i = count - 1; i >= 0; --i) {
        if (!pwalk || !ReadFilterFromDB(pwalk->GetBlockHash(), result[i])) {
            return false;
        }
        pwalk = pwalk->pprev;
    }

    filters_out = std::move(result);
    return true;
}

bool BlockFilterIndex::LookupFilterHashRange(int start_height, const CBlockIndex* stop_index,
                                             std::vector<uint256>& hashes_out) const
{
    if (start_height < 0 || !stop_index || stop_index->nHeight < start_height) {
        return false;
    }

    LOCK(m_cs);
    if (!m_best_block_index || stop_index->nHeight > m_best_block_index->nHeight) {
        return false;
    }

    const int count = stop_index->nHeight - start_height + 1;
    std::vector<uint256> result(count);

    const CBlockIndex* pwalk = stop_index;
    for (int i = count - 1; i >= 0; --i) {
        uint256 unused_header;
        if (!pwalk || !ReadHashAndHeaderFromDB(pwalk->GetBlockHash(), result[i], unused_header)) {
            return false;
        }
        pwalk = pwalk->pprev;
    }

    hashes_out = std::move(result);
    return true;
}

int BlockFilterIndex::GetBestBlockHeight() const
{
    LOCK(m_cs);
    return m_best_block_index ? m_best_block_index->nHeight : -1;
}

BlockFilterIndex::Summary BlockFilterIndex::GetSummary() const
{
    LOCK(m_cs);
    Summary summary;
    summary.name = m_name;
    summary.synced = m_synced.load(std::memory_order_acquire);
    summary.best_block_height = m_best_block_index ? m_best_block_index->nHeight : 0;
    return summary;
}

void BlockFilterIndex::Flush()
{
    if (m_db) {
        m_db->Sync();
    }
}
