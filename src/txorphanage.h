// Copyright (c) 2018-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_TXORPHANAGE_H
#define BITCOIN_TXORPHANAGE_H

#include "primitives/block.h"
#include "primitives/transaction.h"
#include "sync.h"
#include "uint256.h"

#include <cstdint>
#include <map>
#include <set>
#include <vector>

typedef int NodeId;

/** Expiration time for orphan transactions in seconds. */
static constexpr int64_t ORPHAN_TX_EXPIRE_TIME = 20 * 60;
/** Minimum time between orphan transactions expire time checks in seconds. */
static constexpr int64_t ORPHAN_TX_EXPIRE_INTERVAL = 5 * 60;
/** Maximum serialized byte size of a single orphan transaction. */
static constexpr unsigned int MAX_ORPHAN_TX_SERIALIZED_SIZE = 20000;

/**
 * Bounded orphan transaction store indexed by wtxid with outpoint dependency
 * lookup, block-confirmation cleanup, time expiration, and per-peer fair eviction.
 */
class TxOrphanage
{
public:
    struct OrphanTx {
        CTransaction tx;
        NodeId fromPeer{0};
        int64_t nTimeExpire{0};
        size_t list_pos{0};
    };

private:
    mutable RecursiveMutex m_cs;

    typedef std::map<uint256, OrphanTx> OrphanMap;
    OrphanMap m_orphans GUARDED_BY(m_cs);
    std::vector<OrphanMap::iterator> m_orphan_list GUARDED_BY(m_cs);
    std::map<uint256, std::set<uint256>> m_orphans_by_txid GUARDED_BY(m_cs);
    std::map<COutPoint, std::set<uint256>> m_outpoint_to_orphan_wtxid GUARDED_BY(m_cs);
    std::map<NodeId, std::set<uint256>> m_peer_orphans GUARDED_BY(m_cs);

    int EraseTxLocked(const uint256& wtxid) EXCLUSIVE_LOCKS_REQUIRED(m_cs);

public:
    bool AddTx(const CTransaction& tx, NodeId peer);
    int EraseTx(const uint256& wtxid);
    void EraseForPeer(NodeId peer);
    void EraseForBlock(const CBlock& block);
    unsigned int LimitOrphans(unsigned int max_orphans, int64_t nNow = -1);

    bool HaveTx(const uint256& wtxid) const;
    bool HaveTxFromTxid(const uint256& txid) const;
    bool GetTx(const uint256& wtxid, CTransaction& tx_out, NodeId& peer_out) const;
    void AddChildrenToWorkSet(const CTransaction& tx, std::set<uint256>& orphan_work_set) const;
    bool GetRandomOrphan(CTransaction& tx_out) const;

    size_t Size() const;
    size_t PeerOrphanCount(NodeId peer) const;
    size_t OutpointIndexSize() const;
    void Clear();
};

extern TxOrphanage g_txorphanage;

#endif // BITCOIN_TXORPHANAGE_H
