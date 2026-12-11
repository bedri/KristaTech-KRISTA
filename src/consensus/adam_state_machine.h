// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTA_CONSENSUS_ADAM_STATE_MACHINE_H
#define KRISTA_CONSENSUS_ADAM_STATE_MACHINE_H

#include <cstdint>

namespace Consensus {
namespace AdamStateMachine {

// Single source of truth for ADAM / PoBLS liveness escalation and LLMQ slot timing.
static constexpr int64_t FALLBACK_COORDINATOR_TIMEOUT_SECS = 45;
static constexpr int64_t FALLBACK_COORDINATOR_SLOT_SECS = 30;
static constexpr int64_t COMMITTEE_FALLBACK_TIMEOUT_SECS = 60;
static constexpr int64_t COMMITTEE_FALLBACK_SLOT_SECS = 30;
static constexpr int64_t THRESHOLD_RELAXATION_TIMEOUT_SECS = 120;
static constexpr int64_t THRESHOLD_RELAXATION_SLOT_SECS = 60;
static constexpr int64_t EMERGENCY_LIVENESS_TIMEOUT_SECS = 300;

// LLMQ anti-equivocation & slot-aligned view-change timing invariants.
static constexpr int64_t QUORUM_EQUIVOCATION_GUARD_SECS = 25;
static constexpr int64_t QUORUM_MIN_SLOT_SETTLE_SECS = 15;
static constexpr int64_t QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90;

static_assert(FALLBACK_COORDINATOR_TIMEOUT_SECS < COMMITTEE_FALLBACK_TIMEOUT_SECS,
              "Coordinator fallback timeout (45s) must trigger before committee standby fallback (60s)");
static_assert(COMMITTEE_FALLBACK_TIMEOUT_SECS < THRESHOLD_RELAXATION_TIMEOUT_SECS,
              "Committee standby fallback (60s) must trigger before quorum threshold relaxation (120s)");
static_assert(THRESHOLD_RELAXATION_TIMEOUT_SECS < EMERGENCY_LIVENESS_TIMEOUT_SECS,
              "Quorum threshold relaxation (120s) must precede emergency liveness relaxation (300s)");
static_assert(QUORUM_MIN_SLOT_SETTLE_SECS < QUORUM_EQUIVOCATION_GUARD_SECS,
              "Quorum slot settle time (15s) must be shorter than anti-equivocation guard (25s)");
static_assert(QUORUM_EQUIVOCATION_GUARD_SECS < FALLBACK_COORDINATOR_SLOT_SECS,
              "Quorum equivocation guard (25s) must finish within a PoBLS fallback slot (30s)");

enum class AdamLivenessPhase {
    PRIMARY = 0,
    COORD_FALLBACK = 1,
    COMMITTEE_FALLBACK = 2,
    THRESHOLD_RELAXATION = 3
};

inline constexpr AdamLivenessPhase ClassifyAdamLivenessPhase(int64_t nTimeElapsed)
{
    return (nTimeElapsed < FALLBACK_COORDINATOR_TIMEOUT_SECS)
        ? AdamLivenessPhase::PRIMARY
        : (nTimeElapsed < COMMITTEE_FALLBACK_TIMEOUT_SECS)
            ? AdamLivenessPhase::COORD_FALLBACK
            : (nTimeElapsed < THRESHOLD_RELAXATION_TIMEOUT_SECS)
                ? AdamLivenessPhase::COMMITTEE_FALLBACK
                : AdamLivenessPhase::THRESHOLD_RELAXATION;
}

inline constexpr int64_t ComputeAdamProposalSlot(int64_t nParentBlockTime, int64_t nProposalBlockTime)
{
    return (nProposalBlockTime <= nParentBlockTime)
        ? 0
        : (((nProposalBlockTime - nParentBlockTime) < FALLBACK_COORDINATOR_TIMEOUT_SECS)
            ? 0
            : (1 + (((nProposalBlockTime - nParentBlockTime) - FALLBACK_COORDINATOR_TIMEOUT_SECS) / FALLBACK_COORDINATOR_SLOT_SECS)));
}

} // namespace AdamStateMachine
} // namespace Consensus

#endif // KRISTA_CONSENSUS_ADAM_STATE_MACHINE_H
