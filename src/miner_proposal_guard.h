// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTA_MINER_PROPOSAL_GUARD_H
#define KRISTA_MINER_PROPOSAL_GUARD_H

#include "chainparams.h"
#include "consensus/adam_state_machine.h"
#include "pubkey.h"
#include "uint256.h"
#include "utiltime.h"

#include <map>
#include <mutex>
#include <utility>

static constexpr int64_t PROPOSAL_SLOT_LEASE_SECS =
    Consensus::AdamStateMachine::FALLBACK_COORDINATOR_SLOT_SECS;

struct AcceptedRemoteReqEntry {
    uint256 requestId;
    int64_t nTime{0};
    AcceptedRemoteReqEntry() = default;
    AcceptedRemoteReqEntry(const uint256& reqIn, int64_t timeIn)
        : requestId(reqIn), nTime(timeIn) {}
};

static std::mutex cs_active_proposal;
static std::map<std::pair<uint256, CPubKey>, int64_t> mapInFlightParentCoord;
static std::map<std::pair<uint256, CPubKey>, int64_t> mapProducedParentCoord;
static std::map<std::pair<uint256, CPubKey>, AcceptedRemoteReqEntry> mapAcceptedRemoteReqId;

static void PruneParentCoordMap(
    std::map<std::pair<uint256, CPubKey>, int64_t>& targetMap,
    const uint256& keepParentHash,
    int64_t now,
    int64_t maxAgeSecs,
    size_t maxEntries = 256)
{
    if (targetMap.size() <= maxEntries) {
        return;
    }
    for (auto it = targetMap.begin(); it != targetMap.end(); ) {
        if (it->first.first != keepParentHash && (now - it->second) > maxAgeSecs) {
            it = targetMap.erase(it);
        } else {
            ++it;
        }
    }
    while (targetMap.size() > maxEntries) {
        auto oldestIt = targetMap.end();
        for (auto it = targetMap.begin(); it != targetMap.end(); ++it) {
            if (it->first.first == keepParentHash) continue;
            if (oldestIt == targetMap.end() || it->second < oldestIt->second) {
                oldestIt = it;
            }
        }
        if (oldestIt == targetMap.end()) {
            break;
        }
        targetMap.erase(oldestIt);
    }
}

static bool IsParentBlockProducedOrInFlight(const uint256& parentHash, const CPubKey& coordKey)
{
    std::lock_guard<std::mutex> lock(cs_active_proposal);
    const int64_t now = GetTime();
    const auto key = std::make_pair(parentHash, coordKey);
    auto itProduced = mapProducedParentCoord.find(key);
    if (itProduced != mapProducedParentCoord.end()) {
        if ((now - itProduced->second) < PROPOSAL_SLOT_LEASE_SECS) {
            return true;
        }
        mapProducedParentCoord.erase(itProduced);
    }
    auto it = mapInFlightParentCoord.find(key);
    if (it != mapInFlightParentCoord.end()) {
        if ((now - it->second) < 15) {
            return true;
        }
        mapInFlightParentCoord.erase(it);
    }
    return false;
}

static void ReleaseParentBlockInFlight(const uint256& parentHash)
{
    std::lock_guard<std::mutex> lock(cs_active_proposal);
    for (auto it = mapInFlightParentCoord.begin(); it != mapInFlightParentCoord.end(); ) {
        if (it->first.first == parentHash) {
            it = mapInFlightParentCoord.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = mapProducedParentCoord.begin(); it != mapProducedParentCoord.end(); ) {
        if (it->first.first == parentHash) {
            it = mapProducedParentCoord.erase(it);
        } else {
            ++it;
        }
    }
    for (auto it = mapAcceptedRemoteReqId.begin(); it != mapAcceptedRemoteReqId.end(); ) {
        if (it->first.first == parentHash) {
            it = mapAcceptedRemoteReqId.erase(it);
        } else {
            ++it;
        }
    }
}

struct ActiveProposalGuard {
    uint256 parentHash;
    CPubKey coordKey;
    bool fEngaged{false};
    bool fAcquired{false};
    bool fSucceeded{false};

    ActiveProposalGuard() = default;

    bool Acquire(const uint256& parentHashIn, const CPubKey& coordKeyIn)
    {
        parentHash = parentHashIn;
        coordKey = coordKeyIn;
        fEngaged = true;
        std::lock_guard<std::mutex> lock(cs_active_proposal);
        const int64_t now = GetTime();
        const auto key = std::make_pair(parentHash, coordKey);
        auto itProduced = mapProducedParentCoord.find(key);
        if (itProduced != mapProducedParentCoord.end()) {
            if ((now - itProduced->second) < PROPOSAL_SLOT_LEASE_SECS) {
                fAcquired = false;
                return false;
            }
            mapProducedParentCoord.erase(itProduced);
        }
        auto it = mapInFlightParentCoord.find(key);
        if (it != mapInFlightParentCoord.end()) {
            if ((now - it->second) < 15) {
                fAcquired = false;
                return false;
            }
            mapInFlightParentCoord.erase(it);
        }
        PruneParentCoordMap(mapInFlightParentCoord, parentHash, now, 60);
        mapInFlightParentCoord[key] = now;
        fAcquired = true;
        return true;
    }

    void MarkSucceeded()
    {
        fSucceeded = true;
        if (fEngaged && fAcquired && !Params().IsRegTestNet()) {
            std::lock_guard<std::mutex> lock(cs_active_proposal);
            const int64_t now = GetTime();
            PruneParentCoordMap(mapProducedParentCoord, parentHash, now, PROPOSAL_SLOT_LEASE_SECS);
            mapProducedParentCoord[std::make_pair(parentHash, coordKey)] = now;
        }
    }

    void MarkBroadcastAttempted()
    {
        MarkSucceeded();
        if (fEngaged && fAcquired && !Params().IsRegTestNet()) {
            std::lock_guard<std::mutex> lock(cs_active_proposal);
            mapInFlightParentCoord.erase(std::make_pair(parentHash, coordKey));
        }
    }

    ~ActiveProposalGuard()
    {
        if (fEngaged && fAcquired && !fSucceeded) {
            std::lock_guard<std::mutex> lock(cs_active_proposal);
            mapInFlightParentCoord.erase(std::make_pair(parentHash, coordKey));
        }
    }
};

#endif // KRISTA_MINER_PROPOSAL_GUARD_H
