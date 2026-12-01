# KTIP-0016: Architectural Simplification & 3-Tier Role Separation (`v2.3.0.0`, `PROTOCOL_VERSION = 71008`)

- **KTIP**: 0016
- **Title**: Dead Upgrade Cleanup, 3-Tier Role Separation (`MN / Coin-Lock / Free Entry`), `10 KRISTA` PoW-Lock Deprecation & `50 / 30 / 20` Model D Rebalance
- **Author**: KristaTech Core Developers
- **Status**: Implemented (`v2.3.0.0`, `PROTOCOL_VERSION = 71008`, `MIN_PEER_PROTO_VERSION = 71008`)
- **Type**: Consensus, Protocol & Architecture Upgrade
- **Created**: 2026-12-01
- **Supersedes / Updates**: Partially supersedes [KTIP-0006](./KTIP-0006_Model_D.md), [KTIP-0009](./KTIP-0009_Miner_Registration_Dual_Track.md), and [KTIP-0015](./KTIP-0015_Reward_Ledger.md)

---

## Abstract

KTIP-0016 implements a clean two-phase architectural simplification prior to public launch (`v2.3.0.0`, `PROTOCOL_VERSION = 71008`, `MIN_PEER_PROTO_VERSION = 71008`), with **zero chain reset** (Genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` strictly unchanged):

1. **Phase 1 — Dead Upgrade Elimination & `15 -> 3` Epoch Consolidation:** Removes `7` legacy always-active / zero-branch `Consensus::UpgradeIndex` entries, consolidates the remaining `15` entries down to **`3`** (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`), and removes `12+` obsolete activation height/quota/weight fields from [src/consensus/params.h](../../src/consensus/params.h), [src/consensus/upgrades.cpp](../../src/consensus/upgrades.cpp), and [src/chainparams.cpp](../../src/chainparams.cpp), reducing combinatorial state complexity across consensus, P2P, RPC, and Qt UI.
2. **Phase 2 — Strict 3-Tier Role Separation & `50 / 30 / 20` Economic Rebalance:** Separates Masternodes (`4,200 KRISTA`) cleanly out of the ADAM miner committee and removes the redundant `10 KRISTA` Funded `PoW-Lock` tier (`bad-txns-powlock-deprecated`), leaving three distinct, non-overlapping network roles:
   - **Masternodes (`4,200 KRISTA`, KTDIP3):** Responsible exclusively for dynamic `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQ signing (`floor(2N/3)+1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`; lag-1 `"KTLQ"` receipt at `201+`), Passive Masternode selection (`10%`), and PoBLS Coordinator coordination (`Primary` + `45s` XOR-ranked fallback; `3%` PoS Coordinator share) — commanding **`50%`** of net Model D rewards (`10%` Passive MN + `40%` Signer-Only LLMQ, plus `3%` PoS Coordinator).
   - **Coin-Lock Miners (`250 KRISTA` CLTV, `100+` conf inputs, max `1` tx/block, `1` output/tx):** Hold `6` dedicated seats in the **`10`-seat** ADAM miner committee (`18%` of net rewards, `3.00%` / `0.47430000 KRISTA` per solved seat in Period 0).
   - **Free Entry Miners (`0 KRISTA` HashX11KVS adaptive `15–19 bit` Mainnet PoW, `20`-block challenge freshness, `240`-block lease, cap `240`, always open):** Hold `4` permanent permissionless seats in the **`10`-seat** ADAM miner committee (`12%` of net rewards, `3.00%` / `0.47430000 KRISTA` per solved seat in Period 0).

---

## Motivation

Prior to KTIP-0016 (`v2.2.0.0`), KristaTech carried `22` `Consensus::UpgradeIndex` entries (`7` historically always-active gates plus `15` legacy epochs) alongside a 4-tier `15`-seat (`8 MN + 2 Coin-Lock + 3 PoW-Lock + 2 Free`) ADAM committee in which Masternodes occupied both LLMQ quorums and 8 ADAM mining seats simultaneously, while `10 KRISTA` Funded `PoW-Lock` fragmented miner onboarding and required parallel validation, adaptive difficulty curves, mempool policies, and UI cards.

KTIP-0016 simplifies these overlapping layers without weakening KristaTech's core security guarantees:
- **Zero Overlap Between Finality and Cooperative Mining:** Masternodes focus 100% on deterministic quorum finality (`LLMQ`), Coordinator sequencing (`PoBLS`), and governance, while cooperative `17`-algorithm `3`-permutation ADAM mining belongs strictly to non-MN miners (`Coin-Lock` and `Free Entry`).
- **Simpler `0 -> 250 -> 4,200 KRISTA` Progression Ladder:** Removing the intermediate `10 KRISTA` step lets new users mine with zero coins (`4` permanent seats, doubled from `2`) and upgrade directly to a `250 KRISTA` dedicated Coin-Lock seat (`6` seats, tripled from `2`) or a `4,200 KRISTA` Masternode (`50%` net pool share, plus `3%` PoS Coordinator share).
- **Zero-Compromise Core Security Preserved:** The `17`-algorithm `3`-permutation ADAM puzzle (`4,080` V12 permutations), `PoS + live self-renewing PoL (1x–3x)` staking kernel, `45s -> 60s -> 120s` PoBLS coordinator/standby/relaxation timers, `2/3` BFT LLMQ quorum thresholds (`floor(2N/3)+1`), BIP-141/143/144/341 SegWit/Taproot, BIP-324 v2 transport, MESCAL smart contracts, Sentry relay topology, and KTIP-0015 `rewarddb` accrued reward ledger (`4.20000000 KRISTA` Period 0 threshold) remain fully intact.

---

## Specification

### 1. Phase 1: Removed Upgrade Gates & Legacy Parameters

- **Consolidated `Consensus::UpgradeIndex` (`22 -> 15 -> 3` Entries Total):**
  - First removed `7` legacy always-active entries (`UPGRADE_HARDENING_V1`, `UPGRADE_HARDENING_V2`, `UPGRADE_HARDENING_V3`, `UPGRADE_HARDENING_V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`), then consolidated the remaining `15` entries down to **`3`** (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`, `MAX_NETWORK_UPGRADES`) across [src/consensus/params.h](../../src/consensus/params.h), [src/consensus/upgrades.cpp](../../src/consensus/upgrades.cpp), and [src/chainparams.cpp](../../src/chainparams.cpp) — removing `12` additional legacy flags (`UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, `UPGRADE_POMBL`) with **zero Mainnet/Testnet consensus drift and zero chain reset**:
  - **`BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE` = `0`):** Base network plus permanent Block-1 rules (`nHeight >= 1` directly): SegWit/Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` compact blocks), UTXO Hygiene (`OP_RETURN <"KTBRN">` zero-UTXO burn, `240`-block epoch base treasury), Adaptive Registration PoW (`HashX11KVS`, `15–19` bit Mainnet / `12–16` Testnet / `8–12` Regtest, `20`-block challenge freshness, `240`-block lease, cap `240`), KTDIP3 Deterministic Masternodes (`protx`, BLS12-381), and KTIP-0015 Deterministic Accrued Reward Ledger (`rewarddb`).
  - **`UPGRADE_MODELD` (`"ModelD"`, height `200` on Mainnet, Testnet, and Regtest):** Unified Block-200 Hybrid Transition Epoch absorbing PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2, P2PKH block signatures, Stake Min Depth v2 (`600` confs Mainnet -> PoS live at `#601+`; `30` Testnet; `2` Regtest), `10`-seat ADAM/PoMBL cooperative mining, PoBLS coordinator handover, and KTIP-0016 Model D (`50/30/20`) economics. Lag-1 `"KTLQ"` LLMQ quorum receipts auto-activate at `UPGRADE_MODELD + 1` (`201`) via `IsModelDActive(nHeight - 1)`. Also sets `nAdamQuorumEnforcementHeight = 200` (Mainnet; `0` Testnet/Regtest) and `nTreasuryGovernanceStartHeight = 200` (Mainnet/Testnet; `100` Regtest).
  - **`UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NO_ACTIVATION_HEIGHT` = `-1`):** Standard test/upgrade harness placeholder.
- **Removed Obsolete Fields/Helpers:** `nAdamDualTrackHeight`, `nAdamThresholdBootstrapLimit`, `nAdamCoordWeightV2Height`, `nAdamOpenEntryHeight`, `nLlmqWitnessIsolationHeight`, `IsAdamDualTrackActive`, `IsAdamOpenEntryActive`, `IsLlmqWitnessIsolated`, `ADAM_COORD_WEIGHT_*`, `ADAM_MODELD_MASTERNODE_TRACK_QUOTA`, `ADAM_MODELD_COLLATERALIZED_TRACK_QUOTA`, `ADAM_MODELD_OPEN_POW_TRACK_QUOTA`, `ADAM_MODELD_ZERO_COIN_OPEN_SEATS`, `ADAM_MODELD_MAX_CONSENSUS_THRESHOLD`, and `ADAM_MIN_RELAXED_THRESHOLD_BOOTSTRAP`.

---

### 2. Phase 2: 3-Tier Role Separation & Consensus Rules

#### A. Masternodes (`4,200 KRISTA`, KTDIP3)
- **Committee Exclusion:** Active Masternodes (`masternodeKeys` from `CDeterministicMNManager`) are excluded from `minerPool` inside `SelectAdamNodes` ([src/adam/adam_election.cpp](../../src/adam/adam_election.cpp)) and never appear in `block.vAdamMiners` or standby miner lists.
- **LLMQ Participation & `40%` Reward Share:** Masternodes form dynamic `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQs (`floor(2N/3)+1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`) and share **`40%`** of net Model D rewards equally (`40% / N`), paid strictly to previous block `"KTLQ"` signers (`IsLlmqReceiptRequired` / `IsModelDActive(nHeight - 1)` at `201+`) via `rewarddb`.
- **Passive MN Selection (`10%`):** One valid Active Masternode per block wins the deterministic `10%` passive split (`GetModelDPassiveMasternodePayee`).
- **PoBLS Coordinator Election & Fallback (`45s -> 60s -> 120s`):**
  - `SelectAdamNodes` selects the primary Coordinator uniformly via `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` over `vrfMaturedKeys` Active Masternodes (`ADAM_VRF_KEY_MATURITY = 100` blocks; falling back to all Active MNs if none are matured, and falling back to Coin-Lock -> Bootstrap -> Free Entry miners only during cold start when `0` Active MNs exist).
  - After `ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45s`, `GetAdamFallbackCoordinatorCandidates` ([src/adam/adam_election.cpp](../../src/adam/adam_election.cpp)) constructs XOR-ranked fallback Coordinator candidates from valid Active Masternodes when `>= 2` Active MNs exist (falling back to non-MN miners only when `< 2` MNs exist).
- **Updated On-Chain PoSe Scoring ([src/evo/deterministicmns.cpp](../../src/evo/deterministicmns.cpp)):**
  - Because MNs no longer mine ADAM seats, committee/standby displacement in `vAdamMiners` no longer affects MN PoSe scores.
  - Verified `"KTLQ"` lag-1 LLMQ signers (`vVerifiedLlmqSigners`) and the active signing Coordinator (`signingCoordKey`) each recover **`-5` PoSe penalty**.
  - Only a missed primary Coordinator replaced on-chain (`missedPrimaryCoordKey`) accrues **`+5` PoSe penalty** (with `0` penalty for LLMQ non-signers, preserving delay resilience; `nPoseReviveCooldownBlocks = 120` on Mainnet, `12` on Testnet/Regtest).

#### B. 10-Seat ADAM Miner Committee (`6` Coin-Lock + `4` Free Entry)
- **`ADAM_MODELD_MINERS_COUNT = 10`** ([src/consensus/params.h](../../src/consensus/params.h)):
  - **Coin-Lock (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 6`, `250 KRISTA` CLTV, `100+` conf inputs, max `1` tx/block, `1` output/tx):** `6` dedicated seats (`18%` net pool, `3.00%` / `0.47430000 KRISTA` per solved seat in Period 0).
  - **Free Entry (`ADAM_MODELD_FREE_TRACK_QUOTA = 4`, `0 KRISTA`, adaptive `HashX11KVS` `15–19 bit` Mainnet / `12–16` Testnet / `8–12` Regtest, `20`-block challenge freshness, `240`-block lease, cap `240`, always open):** `4` permanent seats (`12%` net pool, `3.00%` / `0.47430000 KRISTA` per solved seat in Period 0).
- **Bidirectional Spillover & Quorum Thresholds:** Unused seats in either miner track spill deterministically to the other miner track cleanly up to `10` seats. Committee signature threshold is `nAdamThresholdModelD = 5` (Mainnet & Regtest; `3` Testnet), relaxing by `1` every `60s` after `120s` down to `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`.
- **LLMQ Fallback Bootstrap Cap (`< 5` MNs):** If `< 5` Active MNs exist, `ElectQuorumMembers` ([src/llmq.cpp](../../src/llmq.cpp)) guarantees all real MNs first and caps fallback Coin-Lock seats at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` before Bootstrap/Zero-Coin candidates.

#### C. Deprecation of `10 KRISTA` Funded `PoW-Lock`
- Non-zero `MatchPoWLockRegistration` outputs are rejected unconditionally with `"bad-txns-powlock-deprecated"` across `CheckTransaction` ([src/consensus/tx_verify.cpp](../../src/consensus/tx_verify.cpp)), `AcceptToMemoryPoolWorker`, `CheckBlock`, and `ConnectBlock` ([src/main.cpp](../../src/main.cpp)), ignored in `ExtractBlockMinerRegEntries` ([src/adam/adam_registration.cpp](../../src/adam/adam_registration.cpp)), and removed from `CreateNewBlock`, `AutoRegisterMiner`, RPC helpers, and Qt Miner Hub cards (`POW_LOCK_*` and `GetMinerPoWLimit` deleted).
- `MatchPoWLockRegistration` is retained exclusively for `0 KRISTA` Free Entry Zero-Coin PoW registration (`IsZeroCoinPoWTransaction`).

---

### 3. Rebalanced Model D Block Reward Split (`50 / 30 / 20` of `93%` Net Pool)

After deducting the fixed **`7%`** stateless `240`-block epoch Base Developer Treasury (`GetBlockBaseTreasurySplit` / `GetEpochBaseTreasuryPayout`), Period 0 emits **`17.00 KRISTA` Gross / `15.81 KRISTA` Net** per block (`2,880` blocks/day, `-2.15%` decay every `259,200` blocks):

| Allocation | Share of `93%` Net Pool | Period 0 / Block (`15.81 KRISTA` Net) | Period 0 / Day (`2,880` blks) | Settlement Path (`rewarddb`) |
|---|---|---|---|---|
| **Passive Masternode** | **`10.00%`** | `1.58100000 KRISTA` | `4,553.28 KRISTA` | Accrued in `rewarddb` (`4.20000000 KRISTA` threshold) |
| **Signer-Only LLMQ Quorum** | **`40.00%`** | `6.32400000 KRISTA` (`40% / N`) | `18,213.12 KRISTA` | Accrued in `rewarddb` (`"KTLQ"` signers only) |
| **ADAM Miner Committee (`10` Seats)** | **`30.00%`** (`18%` CL + `12%` Free) | `4.74300000 KRISTA` (`0.47430000 KRISTA` / solved seat) | `13,659.84 KRISTA` | Accrued in `rewarddb` (`!vAdamSolutions[i].empty()`) |
| **Block Producer (PoW / PoS)** | **`20.00%` + `100%` tx fees** | `3.16200000 KRISTA` (PoS: `17%` Staker `2.68770000` + fees; `3%` Coordinator `0.47430000`) | `9,106.56 KRISTA` | PoW `20%` (`vout[0]` folding) & PoS `17%` immediate; PoS Coord `3%` accrued |
| **Unclaimed LLMQ / Miner Slots** | `50%` Burn / `50%` Treasury | Dynamic | Dynamic | Burn immediate `OP_RETURN <"KTBRN">`; Treasury accrued |

> **KTIP-0015 `rewarddb` Parameters (Active Block `1+`):** Period 0 flush threshold `4.20000000 KRISTA` (`max(0.01, GetBlockValue * 21 / 85)`), `2,880`-block (`24h`) inactivity flush (`>= 0.0001 KRISTA`), `259,200`-block (`90d`) sub-dust burn prune, max `16` flushes/block, 1-block-lag FIFO.

---

### 4. Measured Code Footprint Metrics (`v2.3.0.0`)

Actual `wc -l` measurements on current `v2.3.0.0` source files compared against the `v2.2.0.0` baseline:

| Component / File | Lines (`wc -l`) | Change vs `v2.2.0.0` Baseline |
|---|---|---|
| [src/adam/](../../src/adam/) (`cache` `558`, `election` `654`, `pos_coord` `132`, `puzzle` `364`, `registration` `1,065`) | **`2,773`** | `-335` lines (`-10.8%` vs `3,108`) |
| [src/miner_autoreg.cpp](../../src/miner_autoreg.cpp) | **`573`** | `-68` lines (vs `641`; removed PoW-Lock / OpenEntry state) |
| [src/miner.cpp](../../src/miner.cpp) | **`3,022`** | `-34` lines (vs `3,056`) |
| [src/main.cpp](../../src/main.cpp) | **`5,302`** | `-127` lines (vs `5,429`) |
| [src/llmq.cpp](../../src/llmq.cpp) | **`1,244`** | `-12` lines (vs `1,256`) |
| [src/consensus/](../../src/consensus/) (`params.h` `201`, `params.cpp` `36`, `upgrades.cpp` `143`, `tx_verify.cpp` `170`) | **`550`** | `-120` lines (vs `670`; removed `19` legacy `UpgradeIndex` flags across `22 -> 15 -> 3` consolidation & obsolete height gates) |
| [src/evo/deterministicmns.cpp](../../src/evo/deterministicmns.cpp) | **`1,057`** | `+27` lines (vs `1,030`; unified coordinator/`KTLQ` PoSe scoring) |
| [src/masternode-payments.cpp](../../src/masternode-payments.cpp) | **`1,102`** | `-117` lines (vs `1,219`; rebalanced `10/40/30/20` Model D split & consolidated upgrade checks) |
| [src/validation_adam.cpp](../../src/validation_adam.cpp) | **`494`** | `-12` lines (vs `506`; simplified coordinator fallback resolution) |

---

## Reference Implementation

- Version & protocol bump (`2.3.0.0`, `PROTOCOL_VERSION = 71008`, `MIN_PEER_PROTO_VERSION = 71008`): [configure.ac](../../configure.ac), [src/config/kristatech-config.h](../../src/config/kristatech-config.h), [src/version.h](../../src/version.h).
- Cleaned upgrades & parameters: [src/consensus/params.h](../../src/consensus/params.h), [src/consensus/params.cpp](../../src/consensus/params.cpp), [src/consensus/upgrades.cpp](../../src/consensus/upgrades.cpp), [src/chainparams.cpp](../../src/chainparams.cpp).
- 3-tier election & registration: [src/adam.h](../../src/adam.h), [src/adam/adam_election.cpp](../../src/adam/adam_election.cpp), [src/adam/adam_registration.cpp](../../src/adam/adam_registration.cpp), [src/miner_autoreg.cpp](../../src/miner_autoreg.cpp), [src/consensus/tx_verify.cpp](../../src/consensus/tx_verify.cpp), [src/main.cpp](../../src/main.cpp), [src/validation_adam.cpp](../../src/validation_adam.cpp).
- LLMQ, PoSe & `50 / 30 / 20` rewards: [src/llmq.cpp](../../src/llmq.cpp), [src/evo/deterministicmns.cpp](../../src/evo/deterministicmns.cpp), [src/masternode-payments.cpp](../../src/masternode-payments.cpp).
- RPC & Qt UI (`MinerHubWidget`, `StatsWidget`, `DashboardWidget`, `MasternodesWidget`, `TopBar`): [src/rpc/mining.cpp](../../src/rpc/mining.cpp), [src/rpc/blockchain.cpp](../../src/rpc/blockchain.cpp), [src/qt/kristatech/minerhubwidget.cpp](../../src/qt/kristatech/minerhubwidget.cpp).
