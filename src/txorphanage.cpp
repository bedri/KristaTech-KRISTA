// Copyright (c) 2018-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "txorphanage.h"

#include "logging.h"
#include "random.h"
#include "serialize.h"
#include "utiltime.h"

TxOrphanage g_txorphanage;

bool TxOrphanage::AddTx(const CTransaction& tx, NodeId peer)
{
    LOCK(m_cs);

    const uint256& wtxid = tx.GetWitnessHash();
    if (m_orphans.count(wtxid)) {
        return false;
    }

    // Ignore large transactions to bound orphan memory overhead.
    const unsigned int sz = GetSerializeSize(tx, SER_NETWORK, CTransaction::CURRENT_VERSION);
    if (sz > MAX_ORPHAN_TX_SERIALIZED_SIZE) {
        LogPrint(BCLog::MEMPOOL, "ignoring large orphan tx (size: %u, wtxid: %s)\n", sz, wtxid.ToString());
        return false;
    }

    auto emplaceRes = m_orphans.emplace(wtxid, OrphanTx{tx, peer, GetTime() + ORPHAN_TX_EXPIRE_TIME, m_orphan_list.size()});
    assert(emplaceRes.second);
    m_orphan_list.push_back(emplaceRes.first);

    m_orphans_by_txid[tx.GetHash()].insert(wtxid);
    for (const CTxIn& txin : tx.vin) {
        m_outpoint_to_orphan_wtxid[txin.prevout].insert(wtxid);
    }
    m_peer_orphans[peer].insert(wtxid);

    LogPrint(BCLog::MEMPOOL, "stored orphan tx %s (wtxid %s, mapsz %u prevsz %u)\n",
             tx.GetHash().ToString(), wtxid.ToString(),
             static_cast<unsigned int>(m_orphans.size()),
             static_cast<unsigned int>(m_outpoint_to_orphan_wtxid.size()));
    return true;
}

int TxOrphanage::EraseTxLocked(const uint256& wtxid)
{
    OrphanMap::iterator it = m_orphans.find(wtxid);
    if (it == m_orphans.end()) {
        return 0;
    }

    const uint256 txid = it->second.tx.GetHash();
    auto itTxid = m_orphans_by_txid.find(txid);
    if (itTxid != m_orphans_by_txid.end()) {
        itTxid->second.erase(wtxid);
        if (itTxid->second.empty()) {
            m_orphans_by_txid.erase(itTxid);
        }
    }

    for (const CTxIn& txin : it->second.tx.vin) {
        auto itPrev = m_outpoint_to_orphan_wtxid.find(txin.prevout);
        if (itPrev == m_outpoint_to_orphan_wtxid.end()) {
            continue;
        }
        itPrev->second.erase(wtxid);
        if (itPrev->second.empty()) {
            m_outpoint_to_orphan_wtxid.erase(itPrev);
        }
    }

    auto itPeer = m_peer_orphans.find(it->second.fromPeer);
    if (itPeer != m_peer_orphans.end()) {
        itPeer->second.erase(wtxid);
        if (itPeer->second.empty()) {
            m_peer_orphans.erase(itPeer);
        }
    }

    const size_t old_pos = it->second.list_pos;
    if (old_pos + 1 != m_orphan_list.size()) {
        m_orphan_list[old_pos] = m_orphan_list.back();
        m_orphan_list[old_pos]->second.list_pos = old_pos;
    }
    m_orphan_list.pop_back();

    m_orphans.erase(it);
    return 1;
}

int TxOrphanage::EraseTx(const uint256& wtxid)
{
    LOCK(m_cs);
    return EraseTxLocked(wtxid);
}

void TxOrphanage::EraseForPeer(NodeId peer)
{
    LOCK(m_cs);
    auto itPeer = m_peer_orphans.find(peer);
    if (itPeer == m_peer_orphans.end()) {
        return;
    }
    const std::vector<uint256> toErase(itPeer->second.begin(), itPeer->second.end());
    int nErased = 0;
    for (const uint256& wtxid : toErase) {
        nErased += EraseTxLocked(wtxid);
    }
    if (nErased > 0) {
        LogPrint(BCLog::MEMPOOL, "Erased %d orphan tx from peer %d\n", nErased, peer);
    }
}

void TxOrphanage::EraseForBlock(const CBlock& block)
{
    LOCK(m_cs);
    if (m_orphans.empty()) {
        return;
    }

    std::vector<uint256> vOrphanErase;
    for (const CTransaction& ptx : block.vtx) {
        const uint256 txid = ptx.GetHash();
        auto itTxid = m_orphans_by_txid.find(txid);
        if (itTxid != m_orphans_by_txid.end()) {
            vOrphanErase.insert(vOrphanErase.end(), itTxid->second.begin(), itTxid->second.end());
        }
        for (const auto& txin : ptx.vin) {
            auto itByPrev = m_outpoint_to_orphan_wtxid.find(txin.prevout);
            if (itByPrev != m_outpoint_to_orphan_wtxid.end()) {
                vOrphanErase.insert(vOrphanErase.end(), itByPrev->second.begin(), itByPrev->second.end());
            }
        }
    }

    int nErased = 0;
    for (const uint256& wtxid : vOrphanErase) {
        nErased += EraseTxLocked(wtxid);
    }
    if (nErased > 0) {
        LogPrint(BCLog::MEMPOOL, "Erased %d orphan tx included or conflicted by block\n", nErased);
    }
}

unsigned int TxOrphanage::LimitOrphans(unsigned int max_orphans, int64_t nNow)
{
    LOCK(m_cs);
    unsigned int nEvicted = 0;
    const int64_t now = (nNow >= 0) ? nNow : GetTime();

    // First prune any expired orphans
    std::vector<uint256> expired;
    for (const auto& kv : m_orphans) {
        if (kv.second.nTimeExpire <= now) {
            expired.push_back(kv.first);
        }
    }
    for (const uint256& wtxid : expired) {
        nEvicted += static_cast<unsigned int>(EraseTxLocked(wtxid));
    }

    // Fair per-peer eviction: repeatedly evict from the peer holding the most orphans
    // so an abusive peer cannot evict honest peers' orphans.
    while (m_orphans.size() > max_orphans && !m_peer_orphans.empty()) {
        auto worstPeer = m_peer_orphans.begin();
        for (auto it = m_peer_orphans.begin(); it != m_peer_orphans.end(); ++it) {
            if (it->second.size() > worstPeer->second.size()) {
                worstPeer = it;
            }
        }
        if (worstPeer->second.empty()) {
            break;
        }
        const size_t idx = static_cast<size_t>(GetRand(worstPeer->second.size()));
        auto itVictim = worstPeer->second.begin();
        std::advance(itVictim, idx);
        const uint256 victimWtxid = *itVictim;
        nEvicted += static_cast<unsigned int>(EraseTxLocked(victimWtxid));
    }

    return nEvicted;
}

bool TxOrphanage::HaveTx(const uint256& wtxid) const
{
    LOCK(m_cs);
    return m_orphans.count(wtxid) != 0;
}

bool TxOrphanage::HaveTxFromTxid(const uint256& txid) const
{
    LOCK(m_cs);
    auto it = m_orphans_by_txid.find(txid);
    return it != m_orphans_by_txid.end() && !it->second.empty();
}

bool TxOrphanage::GetTx(const uint256& wtxid, CTransaction& tx_out, NodeId& peer_out) const
{
    LOCK(m_cs);
    auto it = m_orphans.find(wtxid);
    if (it == m_orphans.end()) {
        return false;
    }
    tx_out = it->second.tx;
    peer_out = it->second.fromPeer;
    return true;
}

void TxOrphanage::AddChildrenToWorkSet(const CTransaction& tx, std::set<uint256>& orphan_work_set) const
{
    LOCK(m_cs);
    const uint256 txid = tx.GetHash();
    for (unsigned int i = 0; i < tx.vout.size(); ++i) {
        auto itByPrev = m_outpoint_to_orphan_wtxid.find(COutPoint(txid, i));
        if (itByPrev != m_outpoint_to_orphan_wtxid.end()) {
            for (const uint256& childWtxid : itByPrev->second) {
                orphan_work_set.insert(childWtxid);
            }
        }
    }
}

bool TxOrphanage::GetRandomOrphan(CTransaction& tx_out) const
{
    LOCK(m_cs);
    if (m_orphan_list.empty()) {
        return false;
    }
    const size_t pos = static_cast<size_t>(GetRand(m_orphan_list.size()));
    tx_out = m_orphan_list[pos]->second.tx;
    return true;
}

size_t TxOrphanage::Size() const
{
    LOCK(m_cs);
    return m_orphans.size();
}

size_t TxOrphanage::PeerOrphanCount(NodeId peer) const
{
    LOCK(m_cs);
    auto it = m_peer_orphans.find(peer);
    return (it == m_peer_orphans.end()) ? 0 : it->second.size();
}

size_t TxOrphanage::OutpointIndexSize() const
{
    LOCK(m_cs);
    return m_outpoint_to_orphan_wtxid.size();
}

void TxOrphanage::Clear()
{
    LOCK(m_cs);
    m_orphans.clear();
    m_orphan_list.clear();
    m_orphans_by_txid.clear();
    m_outpoint_to_orphan_wtxid.clear();
    m_peer_orphans.clear();
}
