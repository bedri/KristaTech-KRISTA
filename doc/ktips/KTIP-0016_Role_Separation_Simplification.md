# KTIP-0016: Architectural Simplification & 3-Tier Role Separation (`v2.3.0.0`, `PROTOCOL_VERSION = 71008`)

- **KTIP**: 0016
- **Title**: Dead Upgrade Cleanup, 3-Tier Role Separation (`MN / Coin-Lock / Free Entry`), `10 KRISTA` PoW-Lock Deprecation & `50 / 30 / 20` Model D Rebalance
- **Author**: KristaTech Core Developers
- **Status**: Implemented (`v2.3.0.0`, `PROTOCOL_VERSION = 71008`)
- **Type**: Consensus, Protocol & Architecture Upgrade
- **Created**: 2026-12-01
- **Supersedes / Updates**: Partially supersedes [KTIP-0006](./KTIP-0006_Model_D.md) and [KTIP-0009](./KTIP-0009_Miner_Registration_Dual_Track.md)

---

## Abstract

KTIP-0016 implements a clean two-phase architectural simplification prior to public launch (`v2.3.0.0`, `PROTOCOL_VERSION = 71008`):

1. **Phase 1 — Dead Upgrade & Legacy Branch Elimination:** Removes 7 always-active / zero-branch `Consensus::UpgradeIndex` entries and 12+ obsolete activation height/quota/weight fields from [src/consensus/params.h](../../src/consensus/params.h), [src/consensus/upgrades.cpp](../../src/consensus/upgrades.cpp), and [src/chainparams.cpp](../../src/chainparams.cpp), reducing combinatorial state complexity across consensus, P2P, RPC, and Qt UI.
2. **Phase 2 — Strict 3-Tier Role Separation & `50 / 30 / 20` Economic Rebalance:** Separates Masternodes (`4,200 KRISTA`) cleanly out of the ADAM miner committee and removes the redundant `10 KRISTA` Funded `PoW-Lock` tier (`bad-txns-powlock-deprecated`), leaving three distinct, non-overlapping network roles:
   - **Masternodes (`4,200 KRISTA`, KTDIP3):** Responsible exclusively for `5 -> 9 -> 11 -> 15` BFT LLMQ signing (`"KTLQ"` 1-block lag receipt), Passive Masternode selection (`10%`), and PoBLS Coordinator coordination (`Primary` + `45s` XOR-ranked fallback; `3%` PoS Coordinator share) — commanding **`50%`** of net Model D rewards (`10%` Passive MN + `40%` Signer-Only LLMQ, plus `3%` PoS Coordinator).
   - **Coin-Lock Miners (`250 KRISTA` CLTV, `100+` conf inputs):** Hold `6` dedicated seats in the **`10`-seat** ADAM miner committee (`18%` of net rewards, `3.00%` / `0.4743 KRISTA` per solved seat in Period 0).
   - **Free Entry Miners (`0 KRISTA` HashX11KVS adaptive `15–19 bit` PoW, cap `240`):** Hold `4` permanent permissionless seats in the **`10`-seat** ADAM miner committee (`12%` of net rewards, `3.00%` / `0.4743 KRISTA` per solved seat in Period 0).

---

## Motivation

Prior to KTIP-0016 (`v2.2.0.0`), KristaTech carried 7 historically always-active upgrade gates alongside a 4-tier `15`-seat (`8 MN + 2 Coin-Lock + 3 PoW-Lock + 2 Free`) ADAM committee in which Masternodes occupied both LLMQ quorums and 8 ADAM mining seats simultaneously, while `10 KRISTA` Funded `PoW-Lock` fragmented miner onboarding and required parallel validation, adaptive difficulty curves, mempool policies, and UI cards.

KTIP-0016 simplifies these overlapping layers without weakening KristaTech's core security guarantees:
- **Zero Overlap Between Finality and Cooperative Mining:** Masternodes focus 100% on deterministic quorum finality (`LLMQ`), Coordinator sequencing (`PoBLS`), and governance, while cooperative `17`-algorithm `3`-permutation ADAM mining belongs strictly to non-MN miners (`Coin-Lock` and `Free Entry`).
- **Simpler `0 -> 250 -> 4,200 KRISTA` Progression Ladder:** Removing the intermediate `10 KRISTA` step lets new users mine with zero coins (`4` permanent seats, doubled from `2`) and upgrade directly to a `250 KRISTA` dedicated Coin-Lock seat (`6` seats, tripled from `2`) or a `4,200 KRISTA` Masternode (`50%` net pool share).
- **Zero-Compromise Core Security Preserved:** The `17`-algorithm `3`-permutation ADAM puzzle (`4,080` V12 permutations), `PoS + live self-renewing PoL (1x–3x)` staking kernel, `45s -> 60s -> 120s` PoBLS coordinator/standby/relaxation timers, `2/3` BFT LLMQ quorum thresholds (`floor(2N/3)+1`), and KTIP-0015 `rewarddb` accrued reward ledger (`4.20 KRISTA` Period 0 threshold) remain fully intact.

---

## Specification

### 1. Phase 1: Removed Upgrade Gates & Legacy Parameters

- **Removed `Consensus::UpgradeIndex` Entries (Phase 1 + `15 -> 3` Consolidation):**
  - First removed 7 legacy entries (`UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`), then consolidated the remaining 15 entries down to **3** (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`, `MAX_NETWORK_UPGRADES`) across [src/consensus/params.h](../../src/consensus/params.h), [src/consensus/upgrades.cpp](../../src/consensus/upgrades.cpp), and [src/chainparams.cpp](../../src/chainparams.cpp) with **zero Mainnet/Testnet consensus drift and zero chain reset**:
  - **`BASE_NETWORK` (`ALWAYS_ACTIVE` = `0`):** Base network plus permanent Block-1 rules (`nHeight >= 1` directly: SegWit/Taproot, UTXO Hygiene `OP_RETURN <"KTBRN">` & epoch base treasury, Adaptive Registration PoW, and KTIP-0015 Reward Ledger — absorbing `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, and `UPGRADE_REWARD_LEDGER`).
  - **`UPGRADE_MODELD` (`200` across Mainnet, Testnet, and Regtest):** Unified Hybrid Transition Epoch absorbing `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, `UPGRADE_POMBL`, and `UPGRADE_MODELD`, with lag-1 `"KTLQ"` quorum receipts (`UPGRADE_LLMQ_RECEIPT`) auto-activating at `UPGRADE_MODELD + 1` (`201`) via `IsModelDActive(nHeight - 1)`.
  - **`UPGRADE_TESTDUMMY` (`NO_ACTIVATION_HEIGHT` = `-1`):** Standard test/upgrade harness placeholder.
- **Removed Obsolete Fields/Helpers:** `nAdamDualTrackHeight`, `nAdamThresholdBootstrapLimit`, `nAdamCoordWeightV2Height`, `nAdamOpenEntryHeight`, `nLlmqWitnessIsolationHeight`, `IsAdamDualTrackActive`, `IsAdamOpenEntryActive`, `IsLlmqWitnessIsolated`, `ADAM_COORD_WEIGHT_*`, `ADAM_MODELD_MASTERNODE_TRACK_QUOTA`, `ADAM_MODELD_COLLATERALIZED_TRACK_QUOTA`, `ADAM_MODELD_OPEN_POW_TRACK_QUOTA`, `ADAM_MODELD_ZERO_COIN_OPEN_SEATS`, `ADAM_MODELD_MAX_CONSENSUS_THRESHOLD`, and `ADAM_MIN_RELAXED_THRESHOLD_BOOTSTRAP`.

---

### 2. Phase 2: 3-Tier Role Separation & Consensus Rules

#### A. Masternodes (`4,200 KRISTA`, KTDIP3)
- **Committee Exclusion:** Active Masternodes (`masternodeKeys` from `CDeterministicMNManager`) are excluded from `minerPool` inside `SelectAdamNodes` ([src/adam/adam_election.cpp](../../src/adam/adam_election.cpp)) and never appear in `block.vAdamMiners` or standby miner lists.
- **LLMQ Participation & `40%` Reward Share:** Masternodes form dynamic `5 -> 9 -> 11 -> 15` BLS12-381 LLMQs (`floor(2N/3)+1` threshold) and share **`40%`** of net Model D rewards equally (`40% / N`), paid strictly to previous block `"KTLQ"` signers (`UPGRADE_LLMQ_RECEIPT`) via `rewarddb`.
- **Passive MN Selection (`10%`):** One valid Active Masternode per block wins the deterministic `10%` passive split (`GetModelDPassiveMasternodePayee`).
- **PoBLS Coordinator Election & Fallback (`45s -> 60s -> 120s`):**
  - `SelectAdamNodes` selects the primary Coordinator uniformly via `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` over `vrfMaturedKeys` Active Masternodes (`ADAM_VRF_KEY_MATURITY = 100` blocks; falling back to all Active MNs if none are matured, and falling back to Coin-Lock -> Bootstrap -> Free Entry miners only during cold start when `0` Active MNs exist).
  - After `ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45s`, `GetAdamFallbackCoordinatorCandidates` ([src/adam/adam_election.cpp](../../src/adam/adam_election.cpp)) constructs XOR-ranked fallback Coordinator candidates from valid Active Masternodes when `>= 2` Active MNs exist (falling back to non-MN miners only when `< 2` MNs exist).
- **Updated On-Chain PoSe Scoring ([src/evo/deterministicmns.cpp](../../src/evo/deterministicmns.cpp)):**
  - Because MNs no longer mine ADAM seats, committee/standby displacement in `vAdamMiners` no longer affects MN PoSe scores.
  - Verified `"KTLQ"` lag-1 LLMQ signers (`vVerifiedLlmqSigners`) and the active signing Coordinator (`signingCoordKey`) each recover **`-5` PoSe penalty**.
  - Only a missed primary Coordinator replaced on-chain (`missedPrimaryCoordKey`) accrues **`+5` PoSe penalty** (with `0` penalty for LLMQ non-signers, preserving delay resilience).

#### B. 10-Seat ADAM Miner Committee (`6` Coin-Lock + `4` Free Entry)
- **`ADAM_MODELD_MINERS_COUNT = 10`** ([src/consensus/params.h](../../src/consensus/params.h)):
  - **Coin-Lock (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 6`, `250 KRISTA` CLTV, `100+` conf inputs, max `1` tx/block, `1` output/tx):** `6` dedicated seats (`18%` net pool, `3.00%`/seat).
  - **Free Entry (`ADAM_MODELD_FREE_TRACK_QUOTA = 4`, `0 KRISTA` adaptive `HashX11KVS` PoW, cap `240`, always open):** `4` permanent seats (`12%` net pool, `3.00%`/seat).
- **Bidirectional Spillover & Quorum Thresholds:** Unused seats in either miner track spill deterministically to the other miner track cleanly up to `10` seats. Committee signature threshold is `nAdamThresholdModelD = 5` (Mainnet & Regtest; `3` Testnet), relaxing by `1` every `60s` after `120s` down to `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`.
- **LLMQ Fallback Bootstrap Cap (`< 5` MNs):** If `< 5` Active MNs exist, `ElectQuorumMembers` ([src/llmq.cpp](../../src/llmq.cpp)) guarantees all real MNs first and caps fallback Coin-Lock seats at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` before Bootstrap/Zero-Coin candidates.

#### C. Deprecation of `10 KRISTA` Funded `PoW-Lock`
- Non-zero `MatchPoWLockRegistration` outputs are rejected unconditionally with `"bad-txns-powlock-deprecated"` across `CheckTransaction` ([src/consensus/tx_verify.cpp](../../src/consensus/tx_verify.cpp)), `AcceptToMemoryPoolWorker`, `CheckBlock`, and `ConnectBlock` ([src/main.cpp](../../src/main.cpp)), ignored in `ExtractBlockMinerRegEntries` ([src/adam/adam_registration.cpp](../../src/adam/adam_registration.cpp)), and removed from `CreateNewBlock`, `AutoRegisterMiner`, RPC helpers, and Qt Miner Hub cards (`POW_LOCK_*` and `GetMinerPoWLimit` deleted).
- `MatchPoWLockRegistration` is retained exclusively for `0 KRISTA` Free Entry Zero-Coin PoW registration (`IsZeroCoinPoWTransaction`).

---

### 3. Rebalanced Model D Block Reward Split (`50 / 30 / 20` of `93%` Net Pool)

After deducting the fixed **`7%`** stateless epoch Developer Treasury (`GetBlockBaseTreasurySplit`):

| Allocation | Share of `93%` Net Pool | Period 0 (`17.00 KRISTA` Gross / `15.81 KRISTA` Net) | Settlement Path (`rewarddb`) |
|---|---|---|---|
| **Passive Masternode** | **`10.00%`** | `1.58100000 KRISTA` | Accrued in `rewarddb` (`4.20 KRISTA` threshold) |
| **Signer-Only LLMQ Quorum** | **`40.00%`** | `6.32400000 KRISTA` (`40% / N`) | Accrued in `rewarddb` (`"KTLQ"` signers only) |
| **ADAM Miner Committee (`10` Seats)** | **`30.00%`** (`18%` CL + `12%` Free) | `4.74300000 KRISTA` (`0.47430000 KRISTA` / solved seat) | Accrued in `rewarddb` (`!vAdamSolutions[i].empty()`) |
| **Block Producer (PoW / PoS)** | **`20.00%` + tx fees** | `3.16200000 KRISTA` (PoS: `17%` Staker `2.6877` + fees; `3%` Coordinator `0.4743` accrued) | PoW `20%` & PoS `17%` immediate; PoS Coord `3%` accrued |
| **Unclaimed LLMQ / Miner Slots** | `50%` Burn / `50%` Treasury | Dynamic | Burn immediate `OP_RETURN <"KTBRN">`; Treasury accrued |

---

### 4. Measured Code Footprint Metrics (`v2.3.0.0`)

Actual `wc -l` measurements after KTIP-0016 implementation:

| Component / File | Lines (`wc -l`) | Change vs `v2.2.0.0` Baseline |
|---|---|---|
| [src/adam/](../../src/adam/) (`cache` `558`, `election` `654`, `pos_coord` `132`, `puzzle` `364`, `registration` `1,065`) | **`2,773`** | `-335` lines (`-10.8%` vs `3,108`) |
| [src/miner_autoreg.cpp](../../src/miner_autoreg.cpp) | **`573`** | `-60` lines (removed PoW-Lock / OpenEntry state) |
| [src/miner.cpp](../../src/miner.cpp) | **`3,024`** | `-32` lines |
| [src/main.cpp](../../src/main.cpp) | **`5,304`** | `-61` lines |
| [src/llmq.cpp](../../src/llmq.cpp) | **`1,244`** | `-12` lines |
| [src/consensus/](../../src/consensus/) (`params.h` `209`, `params.cpp` `36`, `upgrades.cpp` `192`, `tx_verify.cpp` `170`) | **`607`** | Removed 7 `UpgradeIndex` flags & obsolete height gates |
| [src/evo/deterministicmns.cpp](../../src/evo/deterministicmns.cpp) | **`1,057`** | Unified coordinator/KTLQ PoSe scoring |
| [src/masternode-payments.cpp](../../src/masternode-payments.cpp) | **`1,207`** | Rebalanced `10/40/30/20` Model D split |
| [src/validation_adam.cpp](../../src/validation_adam.cpp) | **`494`** | Simplified coordinator fallback resolution |

---

## Reference Implementation

- Version & protocol bump (`2.3.0.0`, `71008`): [configure.ac](../../configure.ac), [src/config/kristatech-config.h](../../src/config/kristatech-config.h), [src/version.h](../../src/version.h).
- Cleaned upgrades & parameters: [src/consensus/params.h](../../src/consensus/params.h), [src/consensus/params.cpp](../../src/consensus/params.cpp), [src/consensus/upgrades.cpp](../../src/consensus/upgrades.cpp), [src/chainparams.cpp](../../src/chainparams.cpp).
- 3-tier election & registration: [src/adam.h](../../src/adam.h), [src/adam/adam_election.cpp](../../src/adam/adam_election.cpp), [src/adam/adam_registration.cpp](../../src/adam/adam_registration.cpp), [src/miner_autoreg.cpp](../../src/miner_autoreg.cpp), [src/consensus/tx_verify.cpp](../../src/consensus/tx_verify.cpp), [src/main.cpp](../../src/main.cpp), [src/validation_adam.cpp](../../src/validation_adam.cpp).
- LLMQ, PoSe & `50 / 30 / 20` rewards: [src/llmq.cpp](../../src/llmq.cpp), [src/evo/deterministicmns.cpp](../../src/evo/deterministicmns.cpp), [src/masternode-payments.cpp](../../src/masternode-payments.cpp).
- RPC & Qt UI (`MinerHubWidget`, `StatsWidget`, `DashboardWidget`, `MasternodesWidget`, `TopBar`): [src/rpc/mining.cpp](../../src/rpc/mining.cpp), [src/rpc/blockchain.cpp](../../src/rpc/blockchain.cpp), [src/qt/kristatech/minerhubwidget.cpp](../../src/qt/kristatech/minerhubwidget.cpp).
