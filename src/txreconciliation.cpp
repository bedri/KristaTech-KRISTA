// Copyright (c) 2020-2024 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "txreconciliation.h"

#include "crypto/common.h"
#include "crypto/sha256.h"
#include "hash.h"
#include "random.h"
#include "utiltime.h"

#include <algorithm>
#include <cstring>
#include <limits>
#include <unordered_map>
#include <unordered_set>

erlay::TxReconciliationTracker g_txreconciliation;

namespace erlay {

void ComputeReconSaltKeys(uint64_t salt1, uint64_t salt2, uint64_t& k0Out, uint64_t& k1Out)
{
    const uint64_t low = std::min(salt1, salt2);
    const uint64_t high = std::max(salt1, salt2);

    static const char TAG[] = "Tx Relay Salting";
    unsigned char tagHash[CSHA256::OUTPUT_SIZE];
    CSHA256().Write(reinterpret_cast<const unsigned char*>(TAG), sizeof(TAG) - 1).Finalize(tagHash);

    unsigned char leSalts[16];
    WriteLE64(leSalts, low);
    WriteLE64(leSalts + 8, high);

    unsigned char digest[CSHA256::OUTPUT_SIZE];
    CSHA256()
        .Write(tagHash, sizeof(tagHash))
        .Write(tagHash, sizeof(tagHash))
        .Write(leSalts, sizeof(leSalts))
        .Finalize(digest);

    k0Out = ReadLE64(digest);
    k1Out = ReadLE64(digest + 8);
}

uint32_t ComputeShortTxId(uint64_t k0, uint64_t k1, const uint256& wtxid)
{
    const uint64_t h = CSipHasher(k0, k1).Write(wtxid.begin(), 32).Finalize();
    return static_cast<uint32_t>(h & 0xffffffffULL);
}

void TxReconciliationTracker::CompleteRoundAndEraseSnapshot(PeerReconState& peer)
{
    for (const uint256& wtxid : peer.round_snapshot) {
        peer.recon_set.erase(wtxid);
    }
    peer.round_snapshot.clear();
    peer.round_state = RoundState::IDLE;
    peer.last_capacity = 0;
    peer.extended_once = false;
    ++peer.round_id;
}

uint64_t TxReconciliationTracker::PreRegisterPeer(NodeId peer_id)
{
    const uint64_t salt = GetRand(std::numeric_limits<uint64_t>::max());
    return PreRegisterPeerWithSalt(peer_id, salt);
}

uint64_t TxReconciliationTracker::PreRegisterPeerWithSalt(NodeId peer_id, uint64_t local_salt)
{
    LOCK(m_cs);
    PeerReconState& st = m_peers[peer_id];
    st = PeerReconState{};
    st.local_salt = local_salt;
    return local_salt;
}

bool TxReconciliationTracker::RegisterPeer(NodeId peer_id, bool is_peer_inbound, uint32_t peer_recon_version, uint64_t remote_salt)
{
    if (peer_recon_version < 1) {
        return false;
    }

    LOCK(m_cs);
    auto it = m_peers.find(peer_id);
    if (it == m_peers.end() || it->second.registered) {
        return false;
    }

    PeerReconState& st = it->second;
    st.recon_version = std::min(TXRECON_VERSION, peer_recon_version);
    st.we_initiate = !is_peer_inbound;
    st.registered = true;
    st.round_state = RoundState::IDLE;
    st.next_recon_time_us = 0;
    st.round_start_time_us = 0;
    ComputeReconSaltKeys(st.local_salt, remote_salt, st.k0, st.k1);
    return true;
}

void TxReconciliationTracker::ForgetPeer(NodeId peer_id)
{
    LOCK(m_cs);
    m_peers.erase(peer_id);
}

bool TxReconciliationTracker::IsPeerRegistered(NodeId peer_id) const
{
    LOCK(m_cs);
    auto it = m_peers.find(peer_id);
    return (it != m_peers.end() && it->second.registered);
}

bool TxReconciliationTracker::AddTxToReconcile(NodeId peer_id, const uint256& wtxid, int64_t eligible_time_us)
{
    LOCK(m_cs);
    auto it = m_peers.find(peer_id);
    if (it == m_peers.end() || !it->second.registered) {
        return false;
    }
    PeerReconState& st = it->second;
    if (st.recon_set.size() >= MAX_ERLAY_RECON_SET_SIZE) {
        return false;
    }
    if (ComputeShortTxId(st.k0, st.k1, wtxid) == 0) {
        // Short ID 0 is reserved/invalid in GF(2^32) PinSketch -> fall back to standard INV.
        return false;
    }
    st.recon_set.emplace(wtxid, eligible_time_us);
    return true;
}

void TxReconciliationTracker::RemoveTxFromReconcile(NodeId peer_id, const uint256& wtxid)
{
    LOCK(m_cs);
    auto it = m_peers.find(peer_id);
    if (it == m_peers.end() || !it->second.registered) {
        return;
    }
    it->second.recon_set.erase(wtxid);
}

size_t TxReconciliationTracker::GetReconSetSize(NodeId peer_id) const
{
    LOCK(m_cs);
    auto it = m_peers.find(peer_id);
    if (it == m_peers.end() || !it->second.registered) {
        return 0;
    }
    return it->second.recon_set.size();
}

bool TxReconciliationTracker::MaybeBeginReconciliation(NodeId peer_id, int64_t now_us, uint16_t& set_size_out, uint16_t& q_out)
{
    LOCK(m_cs);
    auto it = m_peers.find(peer_id);
    if (it == m_peers.end() || !it->second.registered || !it->second.we_initiate) {
        return false;
    }
    PeerReconState& st = it->second;

    if (st.round_state != RoundState::IDLE) {
        if ((now_us - st.round_start_time_us) > ERLAY_ROUND_TIMEOUT_US) {
            st.round_state = RoundState::IDLE;
            st.round_snapshot.clear();
            st.last_capacity = 0;
            st.extended_once = false;
            ++st.round_id;
        } else {
            return false;
        }
    }

    if (now_us < st.next_recon_time_us || st.recon_set.empty()) {
        return false;
    }

    st.round_snapshot.clear();
    for (const auto& kv : st.recon_set) {
        if (kv.second <= 0 || kv.second <= now_us) {
            st.round_snapshot.push_back(kv.first);
        }
    }
    if (st.round_snapshot.empty()) {
        return false;
    }
    st.round_state = RoundState::AWAITING_SKETCH;
    st.round_start_time_us = now_us;
    st.next_recon_time_us = now_us + ERLAY_RECON_INTERVAL_US;
    st.last_capacity = 0;
    st.extended_once = false;
    ++st.round_id;

    set_size_out = static_cast<uint16_t>(std::min<size_t>(st.round_snapshot.size(), 65535U));
    q_out = ERLAY_DEFAULT_Q;
    return true;
}

bool TxReconciliationTracker::BeginReconciliationNow(NodeId peer_id, uint16_t& set_size_out, uint16_t& q_out, uint16_t q_override, int64_t now_us)
{
    LOCK(m_cs);
    auto it = m_peers.find(peer_id);
    if (it == m_peers.end() || !it->second.registered || !it->second.we_initiate) {
        return false;
    }
    PeerReconState& st = it->second;
    if (st.round_state != RoundState::IDLE || st.recon_set.empty()) {
        return false;
    }

    const int64_t effective_now = (now_us >= 0) ? now_us : GetTimeMicros();
    st.round_snapshot.clear();
    for (const auto& kv : st.recon_set) {
        if (kv.second <= 0 || kv.second <= effective_now) {
            st.round_snapshot.push_back(kv.first);
        }
    }
    if (st.round_snapshot.empty()) {
        return false;
    }
    st.round_state = RoundState::AWAITING_SKETCH;
    st.round_start_time_us = effective_now;
    st.last_capacity = 0;
    st.extended_once = false;
    ++st.round_id;

    set_size_out = static_cast<uint16_t>(std::min<size_t>(st.round_snapshot.size(), 65535U));
    q_out = q_override;
    return true;
}

ReconResult TxReconciliationTracker::RespondToReqRecon(
    NodeId peer_id,
    uint16_t remote_set_size,
    uint16_t q,
    std::vector<unsigned char>& sketch_out,
    std::vector<uint256>& flood_fallback_out,
    int64_t now_us)
{
    sketch_out.clear();
    flood_fallback_out.clear();

    uint64_t local_k0 = 0;
    uint64_t local_k1 = 0;
    size_t cap = 0;
    std::vector<uint256> snapshot;

    {
        LOCK(m_cs);
        auto it = m_peers.find(peer_id);
        if (it == m_peers.end() || !it->second.registered || it->second.we_initiate) {
            return ReconResult::PROTOCOL_ERROR;
        }
        PeerReconState& st = it->second;
        if (q > ERLAY_MAX_Q) {
            return ReconResult::PROTOCOL_ERROR;
        }

        const int64_t effective_now = (now_us >= 0) ? now_us : GetTimeMicros();
        if (st.round_state != RoundState::IDLE) {
            if ((effective_now - st.round_start_time_us) > ERLAY_ROUND_TIMEOUT_US) {
                CompleteRoundAndEraseSnapshot(st);
            } else {
                return ReconResult::PROTOCOL_ERROR;
            }
        }

        if (st.last_inbound_recon_time_us > 0 &&
            effective_now >= st.last_inbound_recon_time_us &&
            (effective_now - st.last_inbound_recon_time_us) < ERLAY_INBOUND_MIN_INTERVAL_US) {
            return ReconResult::RATE_LIMITED;
        }

        st.round_snapshot.clear();
        for (const auto& kv : st.recon_set) {
            if (kv.second <= 0 || kv.second <= effective_now) {
                st.round_snapshot.push_back(kv.first);
            }
        }
        const size_t localSize = st.round_snapshot.size();
        const size_t remoteSize = static_cast<size_t>(remote_set_size);

        if (localSize == 0) {
            st.last_inbound_recon_time_us = effective_now;
            CompleteRoundAndEraseSnapshot(st);
            return ReconResult::FLOOD_FALLBACK;
        }

        if (remoteSize == 0) {
            st.last_inbound_recon_time_us = effective_now;
            flood_fallback_out = st.round_snapshot;
            CompleteRoundAndEraseSnapshot(st);
            return ReconResult::FLOOD_FALLBACK;
        }

        const size_t diff = (localSize > remoteSize) ? (localSize - remoteSize) : (remoteSize - localSize);
        const uint64_t extra = (static_cast<uint64_t>(q) * (localSize + remoteSize) + 32767ULL) / 32768ULL;
        cap = std::max<size_t>(1, diff + static_cast<size_t>(extra));

        if (cap > MAX_ERLAY_SKETCH_CAPACITY) {
            st.last_inbound_recon_time_us = effective_now;
            flood_fallback_out = st.round_snapshot;
            CompleteRoundAndEraseSnapshot(st);
            return ReconResult::FLOOD_FALLBACK;
        }

        st.last_capacity = cap;
        st.extended_once = false;
        st.round_start_time_us = effective_now;
        st.last_inbound_recon_time_us = effective_now;
        st.round_state = RoundState::RESPONDING;
        ++st.round_id;
        local_k0 = st.k0;
        local_k1 = st.k1;
        snapshot = st.round_snapshot;
    }

    PinSketch32 sketch(cap);
    for (const uint256& wtxid : snapshot) {
        sketch.Add(ComputeShortTxId(local_k0, local_k1, wtxid));
    }

    sketch_out = sketch.Serialize();
    return ReconResult::OK;
}

ReconResult TxReconciliationTracker::RespondToReqSketchExt(
    NodeId peer_id,
    std::vector<unsigned char>& sketch_out,
    std::vector<uint256>& flood_fallback_out)
{
    sketch_out.clear();
    flood_fallback_out.clear();

    uint64_t local_k0 = 0;
    uint64_t local_k1 = 0;
    size_t newCap = 0;
    std::vector<uint256> snapshot;

    {
        LOCK(m_cs);
        auto it = m_peers.find(peer_id);
        if (it == m_peers.end() || !it->second.registered || it->second.we_initiate) {
            return ReconResult::PROTOCOL_ERROR;
        }
        PeerReconState& st = it->second;
        if (st.round_state != RoundState::RESPONDING || st.extended_once) {
            return ReconResult::PROTOCOL_ERROR;
        }

        newCap = std::min(MAX_ERLAY_SKETCH_CAPACITY, std::max(st.last_capacity + 1, st.last_capacity * 2));
        if (newCap <= st.last_capacity) {
            flood_fallback_out = st.round_snapshot;
            CompleteRoundAndEraseSnapshot(st);
            return ReconResult::FLOOD_FALLBACK;
        }

        st.last_capacity = newCap;
        st.extended_once = true;
        ++st.round_id;
        local_k0 = st.k0;
        local_k1 = st.k1;
        snapshot = st.round_snapshot;
    }

    PinSketch32 sketch(newCap);
    for (const uint256& wtxid : snapshot) {
        sketch.Add(ComputeShortTxId(local_k0, local_k1, wtxid));
    }

    sketch_out = sketch.Serialize();
    return ReconResult::OK;
}

ReconResult TxReconciliationTracker::ProcessSketch(
    NodeId peer_id,
    const std::vector<unsigned char>& remote_sketch_bytes,
    std::vector<uint256>& vMissingForRemoteOut,
    std::vector<uint32_t>& vAskShortIdsOut,
    std::vector<uint256>& vFloodFallbackOut)
{
    vMissingForRemoteOut.clear();
    vAskShortIdsOut.clear();
    vFloodFallbackOut.clear();

    uint64_t local_k0 = 0;
    uint64_t local_k1 = 0;
    size_t cap = 0;
    uint64_t expected_round_id = 0;
    bool was_awaiting_sketch = false;
    std::vector<uint256> snapshot;

    {
        LOCK(m_cs);
        auto it = m_peers.find(peer_id);
        if (it == m_peers.end() || !it->second.registered || !it->second.we_initiate) {
            return ReconResult::PROTOCOL_ERROR;
        }
        PeerReconState& st = it->second;
        if (st.round_state != RoundState::AWAITING_SKETCH && st.round_state != RoundState::AWAITING_EXTENSION) {
            return ReconResult::PROTOCOL_ERROR;
        }

        if (remote_sketch_bytes.empty()) {
            vFloodFallbackOut = st.round_snapshot;
            CompleteRoundAndEraseSnapshot(st);
            return ReconResult::FLOOD_FALLBACK;
        }
        if ((remote_sketch_bytes.size() % 4) != 0) {
            return ReconResult::PROTOCOL_ERROR;
        }
        cap = remote_sketch_bytes.size() / 4;
        if (cap == 0 || cap > MAX_ERLAY_SKETCH_CAPACITY) {
            return ReconResult::PROTOCOL_ERROR;
        }
        if (st.round_state == RoundState::AWAITING_EXTENSION) {
            const size_t maxExtCap = std::min(MAX_ERLAY_SKETCH_CAPACITY, std::max(st.last_capacity + 1, st.last_capacity * 2));
            if (cap <= st.last_capacity || cap > maxExtCap) {
                return ReconResult::PROTOCOL_ERROR;
            }
        }

        local_k0 = st.k0;
        local_k1 = st.k1;
        expected_round_id = st.round_id;
        was_awaiting_sketch = (st.round_state == RoundState::AWAITING_SKETCH);
        snapshot = st.round_snapshot;
    }

    PinSketch32 remoteSketch;
    if (!remoteSketch.Deserialize(remote_sketch_bytes.data(), remote_sketch_bytes.size())) {
        return ReconResult::PROTOCOL_ERROR;
    }

    PinSketch32 localSketch(cap);
    std::unordered_map<uint32_t, std::vector<uint256>> localByShortId;
    localByShortId.reserve(snapshot.size());
    for (const uint256& wtxid : snapshot) {
        const uint32_t sid = ComputeShortTxId(local_k0, local_k1, wtxid);
        localSketch.Add(sid);
        localByShortId[sid].push_back(wtxid);
    }

    if (!remoteSketch.Merge(localSketch)) {
        return ReconResult::PROTOCOL_ERROR;
    }

    std::vector<uint32_t> diffIds;
    const bool decoded = remoteSketch.Decode(diffIds);

    std::vector<uint256> missingForRemote;
    std::vector<uint32_t> askShortIds;
    if (decoded) {
        for (uint32_t sid : diffIds) {
            auto locIt = localByShortId.find(sid);
            if (locIt != localByShortId.end()) {
                for (const uint256& wtxid : locIt->second) {
                    missingForRemote.push_back(wtxid);
                }
            } else {
                askShortIds.push_back(sid);
            }
        }
    }

    LOCK(m_cs);
    auto it = m_peers.find(peer_id);
    if (it == m_peers.end() || !it->second.registered || !it->second.we_initiate ||
        it->second.round_id != expected_round_id) {
        return ReconResult::PROTOCOL_ERROR;
    }
    PeerReconState& st = it->second;

    if (decoded) {
        vMissingForRemoteOut = std::move(missingForRemote);
        vAskShortIdsOut = std::move(askShortIds);
        CompleteRoundAndEraseSnapshot(st);
        return ReconResult::OK;
    }

    if (was_awaiting_sketch && cap < MAX_ERLAY_SKETCH_CAPACITY) {
        st.round_state = RoundState::AWAITING_EXTENSION;
        st.last_capacity = cap;
        ++st.round_id;
        return ReconResult::NEED_EXTENSION;
    }

    vFloodFallbackOut = st.round_snapshot;
    CompleteRoundAndEraseSnapshot(st);
    return ReconResult::FLOOD_FALLBACK;
}

ReconResult TxReconciliationTracker::ProcessReconcilDiff(
    NodeId peer_id,
    bool success,
    const std::vector<uint32_t>& ask_shortids,
    std::vector<uint256>& vWtxidsToAnnounceOut)
{
    vWtxidsToAnnounceOut.clear();

    LOCK(m_cs);
    auto it = m_peers.find(peer_id);
    if (it == m_peers.end() || !it->second.registered || it->second.we_initiate) {
        return ReconResult::PROTOCOL_ERROR;
    }
    PeerReconState& st = it->second;
    if (st.round_state != RoundState::RESPONDING) {
        return ReconResult::PROTOCOL_ERROR;
    }
    if (ask_shortids.size() > MAX_ERLAY_RECON_SET_SIZE) {
        return ReconResult::PROTOCOL_ERROR;
    }

    if (!success) {
        vWtxidsToAnnounceOut = st.round_snapshot;
    } else if (!ask_shortids.empty()) {
        std::unordered_map<uint32_t, std::vector<uint256>> localByShortId;
        localByShortId.reserve(st.round_snapshot.size());
        for (const uint256& wtxid : st.round_snapshot) {
            localByShortId[ComputeShortTxId(st.k0, st.k1, wtxid)].push_back(wtxid);
        }
        std::unordered_set<uint32_t> seenAsks;
        seenAsks.reserve(ask_shortids.size());
        for (uint32_t sid : ask_shortids) {
            if (!seenAsks.insert(sid).second) {
                continue;
            }
            auto locIt = localByShortId.find(sid);
            if (locIt != localByShortId.end()) {
                for (const uint256& wtxid : locIt->second) {
                    vWtxidsToAnnounceOut.push_back(wtxid);
                }
            }
        }
    }

    CompleteRoundAndEraseSnapshot(st);
    return ReconResult::OK;
}

} // namespace erlay
