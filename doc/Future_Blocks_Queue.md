# Future Blocks Queue *(Retired / Removed in `v2.0.0.1` / `PROTOCOL_VERSION = 71001`)*

> **Status: RETIRED / REMOVED.** The speculative `mapFutureBlocks` queue (`CFutureBlock`, `IsFutureBlockPreVerified`, `ProcessFutureBlocks`) was removed in `v2.0.0.1` (`PROTOCOL_VERSION = 71001`). Nodes retain standard `MaxFutureBlockTime()` clock-drift bounds; headers arriving transiently with `time-too-new` simply skip `AddInventoryKnown` so peers naturally re-announce once the local clock advances.
>
> **Current `v2.4.0.0` Alignment (`PROTOCOL_VERSION = 71011` / `MIN_PEER_PROTO_VERSION = 71010`):** Speculative queuing remains permanently retired in `v2.4.0.0` (`SHMN_OFFER_PROTO_VERSION = 71011`). Time Protocol v2 (`15`-second slots, `FutureBlockTimeDrift = 14s`) is unified under `Consensus::UPGRADE_MODELD` (height `200` on Mainnet, Testnet, and Regtest), while permanent Block-1 rules reside in `Consensus::BASE_NETWORK` (`ALWAYS_ACTIVE = 0`). Transient clock drift is resolved via natural P2P re-announcement alongside the `45s -> 60s -> 120s` PoBLS fallback coordinator handover (`4,200 KRISTA` Active Masternodes).

---

# Future Blocks Queue (Historical Reference)

This document describes the **Future Blocks Queue** mechanism originally developed for the KRISTA blockchain network (prior to its retirement in `v2.0.0.1` / `PROTOCOL_VERSION = 71001`) to prevent block progression deadlocks caused by clock drift between nodes.

---

## 1. Background and Problem Statement

KRISTA utilizes the **Time Protocol V2** standard for block timing (unified under `UPGRADE_MODELD` at height `200` on Mainnet, Testnet, and Regtest in `v2.4.0.0` / `PROTOCOL_VERSION = 71011`). Under this protocol:
- Block generation is aligned to fixed 15-second time slots.
- For a block to be accepted by other nodes, its timestamp must not be further than 14 seconds (`nTimeSlotLength - 1`) in the future compared to the validating node's local adjusted time.
- If a block or block header exceeds this threshold, it is rejected during validation with the error `time-too-new`.

### Deadlock Scenario
When natural clock drifts of more than 15 seconds occur between nodes, a node with a lagging clock will temporarily reject a valid block produced by a node with a leading clock as `time-too-new`.

According to Bitcoin/PIVX P2P protocol rules, once a block header is rejected, the sending peer does not re-broadcast it, and the receiving node does not automatically re-request it. If the node that is deterministically elected as the next block's coordinator is stuck due to this rejection, it cannot produce the next block, causing a permanent deadlock across the network.

---

## 2. Architectural Solution: Future Blocks Queue

To ensure the network can heal itself without relying on strict NTP clock synchronization or changing consensus rules, blocks that fail validation with a `time-too-new` reject reason are stored in a temporary in-memory queue.

### Components

1. **CFutureBlock Structure and mapFutureBlocks:**
   Deferred blocks or block headers are stored in `mapFutureBlocks` along with the sending peer's address:
   ```cpp
   struct CFutureBlock {
       CBlock block;
       std::string peerAddr;
   };
   std::map<uint256, CFutureBlock> mapFutureBlocks;
   ```

2. **HEADERS & BLOCK Cryptographic Pre-Verification (`SEC-04` / `R42-F1` / `IsFutureBlockPreVerified`):**
   If a block or header fails validation with `"time-too-new"` and its timestamp is within `GetAdjustedTime() + 300` seconds (5 minutes — enforced identically on both `HEADERS` and `BLOCK` messages), the peer is not punished or disconnected. Before inserting into `mapFutureBlocks`, `ProcessMessage` requires a known parent `pindexPrev` in `mapBlockIndex` (parentless orphan future headers/blocks are rejected) and calls `IsFutureBlockPreVerified(header, pindexPrev)` (`src/main.cpp`) to verify cryptographic authenticity before queueing:
   - Enforces `header.GetBlockTime() > pindexPrev->MinPastBlockTime()`.
   - For `block.nVersion >= 11`: enforces `1..512`-byte bounds on `vAdamCoordinatorSig` and `vAdamVRFProof`, verifies `VerifySelfContainedBLSSignedData` over `GetAdamSeed(pindexPrev)` and `header.GetHash()` with matching `vrfBlsPk == coordBlsPk` (or registered **KTDIP3** operator BLS authentication via `VerifyAdamOrDip3Signature` / `VerifyDip3OperatorBLS` once former `UPGRADE_DIP3` was active — in `v2.3.1.0`, KTDIP3 is permanently active from Block `1` under `BASE_NETWORK`), and verified coordinator ownership (`VerifyAdamVRFProof` + `VerifyAdamCoordinatorSig`) against the pre-`v2.3.1.0` validator pool `GetAdamMinerPool(nCandidateHeight - 1, ...)` *(note: in `v2.3.1.0` under KTIP-0016 strict 3-tier role separation, `SelectAdamNodes` selects PoBLS Coordinators exclusively from matured `4,200 KRISTA` Active Masternodes when present and excludes MNs from the `10`-seat non-MN miner committee)*.
   - For `block.nVersion >= 12`: enforces `vQuorumSig <= 4096` bytes, and whenever `IsModelDActive(nCandidateHeight)` (`UPGRADE_MODELD` at height `200` on Mainnet, Testnet, and Regtest, with lag-1 `"KTLQ"` LLMQ receipts auto-activating at `UPGRADE_MODELD + 1 = 201`) is active, deserializes compact `llmq::CQuorumSignature` (`FORMAT_COMPACT_AGG_BLS = 0x02` flat `99B`, or `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03`) and verifies `qsig.Verify(header.GetHash(), llmq::GetActiveQuorum(...), ...)` (dynamic active-MN-scaled BFT 2/3 supermajority `llmq::GetQuorumThreshold(N) = floor(2N/3) + 1`, introduced historically under former `UPGRADE_HARDENING_V4` Height `1` and permanent under `BASE_NETWORK` / `UPGRADE_MODELD` in `v2.3.1.0`: `4-of-5`, `7-of-9`, `8-of-11`, or `11-of-15`, superseding pre-V4 `3-of-5..8-of-15`).
   - Header-only `HEADERS` messages never overwrite an existing full `CBlock` (`!vtx.empty()`) in `mapFutureBlocks`, while an incoming full `BLOCK` upgrades an existing header-only entry in-place. `AlreadyHave(MSG_BLOCK)` returns `true` for queued full blocks, while `pfrom->AddInventoryKnown(inv)` is deferred until `ProcessFutureBlocks` invokes `ProcessNewBlock` so any entry evicted before maturity can be re-announced cleanly.

3. **Bounded Capacity & Furthest-Timestamp Eviction (`64` Entries):**
   `mapFutureBlocks` is strictly capped at **64 entries** (`mapFutureBlocks.size() >= 64`). If the queue is full, the entry with the furthest-future timestamp (`max_element`) is evicted only if the incoming block has a closer timestamp; otherwise, the incoming block is dropped.

4. **ProcessFutureBlocks Loop:**
   During periodic message processing (`ProcessFutureBlocks`), the node checks the queue. When the local clock advances such that a deferred block's timestamp becomes valid (`block.nTime <= MaxFutureBlockTime()`), it is removed from the queue and processed (`GETDATA` for header-only entries or `ProcessNewBlock` for full blocks).

5. **Stale Entry Pruning:**
   In addition to the `+300s` admission ceiling and `64`-entry cap, parentless entries (`hashPrevBlock` missing from `mapBlockIndex`) whose block timestamp has aged more than 1 hour (`GetAdjustedTime() - block.nTime > 3600`) are automatically pruned.

---

## 3. Advantages

- **Consensus Compliance:** Block verification is still strictly bound by the same consensus time limits; no rules are modified.
- **Independence:** Prevents deadlock even if NTP services are disabled or misconfigured on some nodes.
- **Network Stability:** Avoids unnecessary DoS banning and peer disconnections.
