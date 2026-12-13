// Copyright (c) 2020-2024 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_TXRECONCILIATION_H
#define KRISTATECH_TXRECONCILIATION_H

#include "minisketch_erlay.h"
#include "net.h"
#include "sync.h"
#include "uint256.h"

#include <cstddef>
#include <cstdint>
#include <map>
#include <set>
#include <vector>

namespace erlay {

/** Supported BIP-330 Erlay negotiation version. */
static constexpr uint32_t TXRECON_VERSION = 1;

/** Hard upper bound on per-peer queued wtxids to prevent memory bloat. */
static constexpr size_t MAX_ERLAY_RECON_SET_SIZE = 4096;

/** Number of outbound full-relay peers that still receive direct low-latency flooding. */
static constexpr size_t ERLAY_FLOOD_OUTBOUND_TARGET = 8;

/** Reconciliation cadence for outbound initiator peers (microseconds). */
static constexpr int64_t ERLAY_RECON_INTERVAL_US = 2 * 1000000LL;

/** Randomized per-peer trickle delays before newly relayed wtxids enter reconciliation sets. */
static constexpr int ERLAY_INBOUND_TRICKLE_AVG_SECS = 5;
static constexpr int ERLAY_OUTBOUND_TRICKLE_AVG_SECS = 2;

/** In-flight reconciliation round expiry timeout (microseconds). */
static constexpr int64_t ERLAY_ROUND_TIMEOUT_US = 30 * 1000000LL;

/** Minimum cooldown between inbound REQRECON rounds (microseconds). */
static constexpr int64_t ERLAY_INBOUND_MIN_INTERVAL_US = 1500000LL;

/** Fixed-point capacity scaling factor q * 2^15 (0x0800 ~= 0.0625). */
static constexpr uint16_t ERLAY_DEFAULT_Q = 0x0800;

/** Max fixed-point q coefficient accepted from peers (1.0 = 0x8000). */
static constexpr uint16_t ERLAY_MAX_Q = 0x8000;

/** Result of advancing a reconciliation round. */
enum class ReconResult {
    OK,
    PROTOCOL_ERROR,
    RATE_LIMITED,
    NEED_EXTENSION,
    FLOOD_FALLBACK
};

/** Compute BIP-330 symmetric SipHash keys (k0, k1) from local & remote 64-bit salts. */
void ComputeReconSaltKeys(uint64_t salt1, uint64_t salt2, uint64_t& k0Out, uint64_t& k1Out);

/** Compute 32-bit BIP-330 short transaction ID over a wtxid using SipHash-2-4(k0, k1). */
uint32_t ComputeShortTxId(uint64_t k0, uint64_t k1, const uint256& wtxid);

/**
 * Thread-safe BIP-330 Erlay peer & reconciliation-set coordinator.
 * All locking of m_cs is strictly leaf-level (never acquires cs_main, mempool.cs, or node locks).
 */
class TxReconciliationTracker
{
public:
    enum class RoundState {
        IDLE,
        AWAITING_SKETCH,
        AWAITING_EXTENSION,
        RESPONDING
    };

private:
    struct PeerReconState {
        uint64_t local_salt{0};
        uint64_t k0{0};
        uint64_t k1{0};
        uint32_t recon_version{0};
        bool registered{false};
        bool we_initiate{false};

        std::map<uint256, int64_t> recon_set;
        RoundState round_state{RoundState::IDLE};
        int64_t next_recon_time_us{0};
        int64_t round_start_time_us{0};
        int64_t last_inbound_recon_time_us{0};
        uint64_t round_id{0};
        size_t last_capacity{0};
        bool extended_once{false};
        std::vector<uint256> round_snapshot;
    };

    mutable RecursiveMutex m_cs;
    std::map<NodeId, PeerReconState> m_peers GUARDED_BY(m_cs);

    static void CompleteRoundAndEraseSnapshot(PeerReconState& peer);

public:
    uint64_t PreRegisterPeer(NodeId peer_id);
    uint64_t PreRegisterPeerWithSalt(NodeId peer_id, uint64_t local_salt);

    bool RegisterPeer(NodeId peer_id, bool is_peer_inbound, uint32_t peer_recon_version, uint64_t remote_salt);
    void ForgetPeer(NodeId peer_id);
    bool IsPeerRegistered(NodeId peer_id) const;

    /** Queue a wtxid for reconciliation with peer_id; returns false if caller must flood normally. */
    bool AddTxToReconcile(NodeId peer_id, const uint256& wtxid, int64_t eligible_time_us = 0);
    void RemoveTxFromReconcile(NodeId peer_id, const uint256& wtxid);
    size_t GetReconSetSize(NodeId peer_id) const;

    /** Initiate a periodic reconciliation round if peer is outbound initiator and due. */
    bool MaybeBeginReconciliation(NodeId peer_id, int64_t now_us, uint16_t& set_size_out, uint16_t& q_out);

    /** Deterministic initiation helper bypassing interval timers (primarily for unit tests). */
    bool BeginReconciliationNow(NodeId peer_id, uint16_t& set_size_out, uint16_t& q_out, uint16_t q_override = ERLAY_DEFAULT_Q, int64_t now_us = -1);

    ReconResult RespondToReqRecon(
        NodeId peer_id,
        uint16_t remote_set_size,
        uint16_t q,
        std::vector<unsigned char>& sketch_out,
        std::vector<uint256>& flood_fallback_out,
        int64_t now_us = -1);

    ReconResult RespondToReqSketchExt(
        NodeId peer_id,
        std::vector<unsigned char>& sketch_out,
        std::vector<uint256>& flood_fallback_out);

    ReconResult ProcessSketch(
        NodeId peer_id,
        const std::vector<unsigned char>& remote_sketch_bytes,
        std::vector<uint256>& vMissingForRemoteOut,
        std::vector<uint32_t>& vAskShortIdsOut,
        std::vector<uint256>& vFloodFallbackOut);

    ReconResult ProcessReconcilDiff(
        NodeId peer_id,
        bool success,
        const std::vector<uint32_t>& ask_shortids,
        std::vector<uint256>& vWtxidsToAnnounceOut);
};

} // namespace erlay

extern erlay::TxReconciliationTracker g_txreconciliation;

#endif // KRISTATECH_TXRECONCILIATION_H
