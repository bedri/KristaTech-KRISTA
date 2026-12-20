# KTIP-0016: Architectural Simplification & 3-Tier Role Separation (`v2.3.0.0` / `v2.3.1.0`, `PROTOCOL_VERSION = 71009`)

- **KTIP**: 0016
- **Title**: Dead Upgrade Cleanup, 3-Tier Role Separation (`MN / Coin-Lock / Free Entry`), `10 KRISTA` PoW-Lock Deprecation & `45 / 35 / 20` Model D Rebalance (`M < 25` Early-MN Ramp-In)
- **Author**: KristaTech Core Developers
- **Status**: Implemented (`v2.3.0.0` initial `71008`; refined in **`v2.3.1.0`**, `PROTOCOL_VERSION = 71009`, `MIN_PEER_PROTO_VERSION = 71009`)
- **Type**: Consensus, Protocol & Architecture Upgrade
- **Created**: 2026-12-01 (Updated 2026-12-03 for `v2.3.1.0`)
- **Supersedes / Updates**: Partially supersedes [KTIP-0006](./KTIP-0006_Model_D.md), [KTIP-0009](./KTIP-0009_Miner_Registration_Dual_Track.md), and [KTIP-0015](./KTIP-0015_Reward_Ledger.md)

> [!NOTE]
> **Current Baseline (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`):** Subsequent releases extend this KTIP-0016 architecture with `nAdamQuorumResilienceHeight = 16600` (Mainnet; `1` Testnet/Regtest) — adding LLMQ mid-epoch turnover fallback (`src/llmq.cpp`: tops up from currently valid MNs if epoch snapshot survivors `< 5`) and excluding inactive/PoSe-banned MN owner keys from the ADAM miner pool (`src/adam/adam_registration.cpp`, `GetAdamMinerPoolSnapshot`) — and `CWallet::SweepExpiredCoinLockRegistrations` (`v2.6.0.0`, `96feddaf9`), which auto-abandons expired unconfirmed pure self-send `TX_ADAM_COINLOCK` transactions in the wallet.

---

## Abstract

KTIP-0016 implements a clean two-phase architectural simplification (`v2.3.0.0`, consolidated in **`v2.3.1.0`** with `PROTOCOL_VERSION = 71009`, `MIN_PEER_PROTO_VERSION = 71009`; Genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` strictly unchanged):

1. **Phase 1 — Dead Upgrade Elimination & `15 -> 3` Epoch Consolidation:** Removes `7` legacy always-active / zero-branch `Consensus::UpgradeIndex` entries, consolidates the remaining `15` entries down to **`3`** (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`), and removes `12+` obsolete activation height/quota/weight fields from [src/consensus/params.h](../../src/consensus/params.h), [src/consensus/upgrades.cpp](../../src/consensus/upgrades.cpp), and [src/chainparams.cpp](../../src/chainparams.cpp), reducing combinatorial state complexity across consensus, P2P, RPC, and Qt UI.
2. **Phase 2 — Strict 3-Tier Role Separation, `45 / 35 / 20` Balance & `M < 25` Early-MN LLMQ Ramp-In:** Separates Masternodes (`4,200 KRISTA`) cleanly out of the ADAM miner committee and removes the redundant `10 KRISTA` Funded `PoW-Lock` tier (`bad-txns-powlock-deprecated`), leaving three distinct, non-overlapping network roles:
   - **Masternodes (`4,200 KRISTA`, KTDIP3):** Responsible exclusively for dynamic `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQ signing (`floor(2N/3)+1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`; lag-1 `"KTLQ"` receipt at **`202+` on Mainnet** and `201+` on Testnet/Regtest when `M >= 5`), Passive Masternode selection (`10%`), and PoBLS Coordinator coordination (`Primary` + `45s` XOR-ranked fallback; `3%` PoS Coordinator share) — commanding up to **`45%`** steady-state net Model D rewards (`10%` Passive MN + up to `35%` Signer-Only LLMQ, plus `3%` PoS Coordinator). When active valid KTDIP3 MNs **`M < 25`**, the LLMQ pool scales linearly as **`35% * max(1, M) / 25`** and shifts the unused share 1:1 into ADAM miner seats (`0%` extra inflation).
   - **Coin-Lock Miners (`250 KRISTA` CLTV, `100+` conf inputs, max `1` tx/block, `1` output/tx):** Hold **`5`** dedicated seats in the **`10`-seat** ADAM miner committee (`17.5%` base net rewards, `3.50%+` / `0.55335000+ KRISTA` per solved seat in Period 0).
   - **Free Entry Miners (`0 KRISTA` HashX11KVS adaptive `15–19 bit` Mainnet PoW at `15 / 35 / 70 / 110`, `20`-block challenge freshness, `240`-block lease [`50` blocks on Testnet/Regtest post-ModelD], cap `150`, `nZeroCoinOwnerAuthHeight = 6500` Mainnet / `1` Testnet & Regtest from `v2.4.0.0`, always open):** Hold **`5`** permanent permissionless seats in the **`10`-seat** ADAM miner committee (`17.5%` base net rewards, `3.50%+` / `0.55335000+ KRISTA` per solved seat in Period 0).

---

## Motivation

Prior to KTIP-0016 (`v2.2.0.0`), KristaTech carried `22` `Consensus::UpgradeIndex` entries (`7` historically always-active gates plus `15` legacy epochs) alongside a 4-tier `15`-seat (`8 MN + 2 Coin-Lock + 3 PoW-Lock + 2 Free`) ADAM committee in which Masternodes occupied both LLMQ quorums and 8 ADAM mining seats simultaneously, while `10 KRISTA` Funded `PoW-Lock` fragmented miner onboarding and required parallel validation, adaptive difficulty curves, mempool policies, and UI cards.

KTIP-0016 simplifies these overlapping layers without weakening KristaTech's core security guarantees:
- **Zero Overlap Between Finality and Cooperative Mining:** Masternodes focus 100% on deterministic quorum finality (`LLMQ`), Coordinator sequencing (`PoBLS`), and governance, while cooperative `17`-algorithm `3`-permutation ADAM mining belongs strictly to non-MN miners (`Coin-Lock` and `Free Entry`).
- **Simpler `0 -> 250 -> 4,200 KRISTA` Progression Ladder:** Removing the intermediate `10 KRISTA` step lets newcomers mine with zero coins (`5` permanent Free Entry seats at cap `150`, upgraded from `2 -> 4 -> 5`) and upgrade smoothly to a `250 KRISTA` dedicated Coin-Lock seat (`5` seats) or a `4,200 KRISTA` Masternode (`45%` steady-state net pool share via `10%` Passive + `35%` LLMQ, plus `3%` PoS Coordinator share), while the `M < 25` LLMQ ramp-in eliminates early-whale dominance and boosts bootstrap/late-joiner accumulation without inflation.
- **Zero-Compromise Core Security Preserved:** The `17`-algorithm `3`-permutation ADAM puzzle (`4,080` V12 permutations), `PoS + live self-renewing PoL (1x–3x)` staking kernel, `45s -> 60s -> 120s` PoBLS coordinator/standby/relaxation timers, `2/3` BFT LLMQ quorum thresholds (`floor(2N/3)+1`), BIP-141/143/144/341 SegWit/Taproot, BIP-324 v2 transport, MESCAL smart contracts, Sentry relay topology, and KTIP-0015 `rewarddb` accrued reward ledger (`4.20000000 KRISTA` Period 0 threshold) remain fully intact.

---

## Specification

### 1. Phase 1: Removed Upgrade Gates & Legacy Parameters

- **Consolidated `Consensus::UpgradeIndex` (`22 -> 15 -> 3` Entries Total):**
  - First removed `7` legacy always-active entries (`UPGRADE_HARDENING_V1`, `UPGRADE_HARDENING_V2`, `UPGRADE_HARDENING_V3`, `UPGRADE_HARDENING_V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`), then consolidated the remaining `15` entries down to **`3`** (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`, `MAX_NETWORK_UPGRADES`) across [src/consensus/params.h](../../src/consensus/params.h), [src/consensus/upgrades.cpp](../../src/consensus/upgrades.cpp), and [src/chainparams.cpp](../../src/chainparams.cpp) — removing `12` additional legacy flags (`UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, `UPGRADE_POMBL`) with **zero Mainnet/Testnet consensus drift and zero chain reset**:
  - **`BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE` = `0`):** Base network plus permanent Block-1 rules (`nHeight >= 1` directly): SegWit/Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` compact blocks), UTXO Hygiene (`OP_RETURN <"KTBRN">` zero-UTXO burn, `240`-block epoch base treasury), Adaptive Registration PoW (`HashX11KVS`, `15–19` bit Mainnet / `12–16` Testnet / `8–12` Regtest at `15 / 35 / 70 / 110`, `20`-block challenge freshness, `240`-block lease [`50` blocks on Testnet/Regtest post-ModelD], cap `150`), KTDIP3 Deterministic Masternodes (`protx`, BLS12-381), and KTIP-0015 Deterministic Accrued Reward Ledger (`rewarddb`).
  - **`UPGRADE_MODELD` (`"ModelD"`, height `200` on Mainnet, Testnet, and Regtest):** Unified Block-200 Hybrid Transition Epoch absorbing PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2, P2PKH block signatures, Stake Min Depth v2 (`600` confs Mainnet -> PoS live at `#602+`; `30` Testnet; `2` Regtest), `10`-seat ADAM/PoMBL cooperative mining, PoBLS coordinator handover, and KTIP-0016 Model D (`45/35/20` steady-state + `M < 25` LLMQ ramp-in) economics. Lag-1 `"KTLQ"` LLMQ quorum receipts activate at **`202+` on Mainnet** (`201+` on Testnet/Regtest) when `M >= 5`. Also sets `nAdamQuorumEnforcementHeight = 200` (Mainnet; `0` Testnet/Regtest) and `nTreasuryGovernanceStartHeight = 200` (Mainnet/Testnet; `100` Regtest).
  - **`UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NO_ACTIVATION_HEIGHT` = `-1`):** Standard test/upgrade harness placeholder.
- **Removed Obsolete Fields/Helpers:** `nAdamDualTrackHeight`, `nAdamThresholdBootstrapLimit`, `nAdamCoordWeightV2Height`, `nAdamOpenEntryHeight`, `nLlmqWitnessIsolationHeight`, `IsAdamDualTrackActive`, `IsAdamOpenEntryActive`, `IsLlmqWitnessIsolated`, `ADAM_COORD_WEIGHT_*`, `ADAM_MODELD_MASTERNODE_TRACK_QUOTA`, `ADAM_MODELD_COLLATERALIZED_TRACK_QUOTA`, `ADAM_MODELD_OPEN_POW_TRACK_QUOTA`, `ADAM_MODELD_ZERO_COIN_OPEN_SEATS`, `ADAM_MODELD_MAX_CONSENSUS_THRESHOLD`, and `ADAM_MIN_RELAXED_THRESHOLD_BOOTSTRAP`.

---

### 2. Phase 2: 3-Tier Role Separation & Consensus Rules

#### A. Masternodes (`4,200 KRISTA`, KTDIP3)
- **Committee Exclusion:** Active Masternodes (`masternodeKeys` from `CDeterministicMNManager`) are excluded from `minerPool` inside `SelectAdamNodes` ([src/adam/adam_election.cpp](../../src/adam/adam_election.cpp)) and never appear in `block.vAdamMiners` or standby miner lists.
- **LLMQ Participation & Up to `35%` Reward Share (`M < 25` Ramp-In):** Masternodes form dynamic `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQs (`floor(2N/3)+1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`) and share up to **`35%`** of net Model D rewards equally (`LLMQ_eff / N`), paid strictly to previous block `"KTLQ"` signers (`IsLlmqReceiptRequired` at **`202+` Mainnet** / `201+` Testnet & Regtest) via `rewarddb`. Under `ComputeModelDNetSplits` ([src/masternode-payments.cpp](../../src/masternode-payments.cpp)), when valid active KTDIP3 MNs `M < MODEL_D_LLMQ_RAMP_MNS` (`25`), `LLMQ_eff = 35% * max(1, M) / 25` and `(35% - LLMQ_eff)` transfers 1:1 to the ADAM miner pool.
- **Passive MN Selection (`10%`):** One valid Active Masternode per block wins the deterministic `10%` passive split (`GetModelDPassiveMasternodePayee`).
- **PoBLS Coordinator Election & Fallback (`45s -> 60s -> 120s`):**
  - `SelectAdamNodes` selects the primary Coordinator uniformly via `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` over `vrfMaturedKeys` Active Masternodes (`ADAM_VRF_KEY_MATURITY = 100` blocks; falling back to all Active MNs if none are matured, and falling back to Coin-Lock -> Bootstrap -> Free Entry miners only during cold start when `0` Active MNs exist).
  - After `ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45s`, `GetAdamFallbackCoordinatorCandidates` ([src/adam/adam_election.cpp](../../src/adam/adam_election.cpp)) constructs XOR-ranked fallback Coordinator candidates from valid Active Masternodes when `>= 2` Active MNs exist (falling back to non-MN miners only when `< 2` MNs exist).
- **Updated On-Chain PoSe Scoring ([src/evo/deterministicmns.cpp](../../src/evo/deterministicmns.cpp)):**
  - Because MNs no longer mine ADAM seats, committee/standby displacement in `vAdamMiners` no longer affects MN PoSe scores.
  - Verified `"KTLQ"` lag-1 LLMQ signers (`vVerifiedLlmqSigners`) and the active signing Coordinator (`signingCoordKey`) each recover **`-5` PoSe penalty**.
  - Only a missed primary Coordinator replaced on-chain (`missedPrimaryCoordKey`) accrues **`+5` PoSe penalty** (with `0` penalty for LLMQ non-signers, preserving delay resilience; `nPoseReviveCooldownBlocks = 120` on Mainnet, `12` on Testnet/Regtest).

#### B. 10-Seat ADAM Miner Committee (`5` Coin-Lock + `5` Free Entry)
- **`ADAM_MODELD_MINERS_COUNT = 10`** ([src/consensus/params.h](../../src/consensus/params.h)):
  - **Coin-Lock (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`, `250 KRISTA` CLTV, `100+` conf inputs, max `1` tx/block, `1` output/tx):** `5` dedicated seats (`17.5%` base net pool, `3.50%` / `0.55335000 KRISTA` steady-state or up to `6.86%` / `1.08456600 KRISTA` during early-MN ramp-in per solved seat in Period 0).
  - **Free Entry (`ADAM_MODELD_FREE_TRACK_QUOTA = 5`, `0 KRISTA`, adaptive `HashX11KVS` `15–19 bit` Mainnet / `12–16` Testnet / `8–12` Regtest at `15 / 35 / 70 / 110` thresholds, `20`-block challenge freshness, `240`-block lease [`50` blocks on Testnet/Regtest post-ModelD], cap `150`, `nZeroCoinOwnerAuthHeight = 6500` Mainnet / `1` Testnet & Regtest in `v2.4.0.0`, always open):** `5` permanent seats (`17.5%` base net pool, `3.50%` / `0.55335000 KRISTA` steady-state or up to `6.86%` during early-MN ramp-in per solved seat in Period 0; at full `150` cap steady-state = `96` hits/day = `53.12 KRISTA`/day vs `22.77` previously).
- **Bidirectional Spillover & Quorum Thresholds (`v2.4.1.0` Emergency Liveness):** Unused seats in either miner track spill deterministically to the other miner track cleanly up to `10` seats. Committee signature threshold is `nAdamThresholdModelD = 5` (Mainnet & Regtest; `3` Testnet), relaxing by `1` every `60s` after `120s` down to `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3` (`<120s: 5`, `120–179s: 4`, `180–299s: 3`). Starting at `nAdamEmergencyLivenessHeight = 12165` on Mainnet (`1` on Testnet/Regtest; `v2.4.1.0`, `PROTOCOL_VERSION = 71012`), if a stall persists past `ADAM_EMERGENCY_LIVENESS_TIMEOUT_SECS = 300s`, the threshold continues relaxing by `1` every `60s` (`300–359s: 2`, `360–419s: 1`, `>=420s: 0`) and `SelectAdamNodes` operates with `< 3` non-MN miners whenever Active Masternodes exist to secure Coordinator VRF/signature and `2/3` BFT LLMQ finality; wallets/nodes holding Masternodes are likewise permitted to hold and auto-renew a separate non-MN ADAM miner key.
- **LLMQ Fallback Bootstrap Cap (`< 5` MNs):** If `< 5` Active MNs exist, `ElectQuorumMembers` ([src/llmq.cpp](../../src/llmq.cpp)) guarantees all real MNs first and caps fallback Coin-Lock seats at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` before Bootstrap/Zero-Coin candidates.

#### C. Deprecation of `10 KRISTA` Funded `PoW-Lock`
- Non-zero `MatchPoWLockRegistration` outputs are rejected unconditionally with `"bad-txns-powlock-deprecated"` across `CheckTransaction` ([src/consensus/tx_verify.cpp](../../src/consensus/tx_verify.cpp)), `AcceptToMemoryPoolWorker`, `CheckBlock`, and `ConnectBlock` ([src/main.cpp](../../src/main.cpp)), ignored in `ExtractBlockMinerRegEntries` ([src/adam/adam_registration.cpp](../../src/adam/adam_registration.cpp)), and removed from `CreateNewBlock`, `AutoRegisterMiner`, RPC helpers, and Qt Miner Hub cards (`POW_LOCK_*` and `GetMinerPoWLimit` deleted).
- `MatchPoWLockRegistration` is retained exclusively for `0 KRISTA` Free Entry Zero-Coin PoW registration (`IsZeroCoinPoWTransaction`).

---

### 3. Rebalanced Model D Block Reward Split (`45 / 35 / 20` Steady-State & `M < 25` Ramp-In)

After deducting the fixed **`7%`** stateless `240`-block epoch Base Developer Treasury (`GetBlockBaseTreasurySplit` / `GetEpochBaseTreasuryPayout`), Period 0 emits **`17.00 KRISTA` Gross / `15.81 KRISTA` Net** per block (`2,880` blocks/day, `-2.15%` decay every `259,200` blocks):

| Allocation | Steady Share (`M >= 25`) | Period 0 / Block (`15.81 KRISTA` Net) | Period 0 / Day (`2,880` blks) | Settlement Path (`rewarddb`) |
|---|---|---|---|---|
| **Passive Masternode** | **`10.00%`** | `1.58100000 KRISTA` | `4,553.28 KRISTA` | Accrued in `rewarddb` (`4.20000000 KRISTA` threshold) |
| **Signer-Only LLMQ Quorum** | **`35.00%`** (ramps `M/25` for `M < 25`) | `5.53350000 KRISTA` (`35% / N` at `M >= 25`) | `15,936.48 KRISTA` | Accrued in `rewarddb` (`"KTLQ"` signers only) |
| **ADAM Miner Committee (`10` Seats)** | **`35.00%`** (`17.5%` CL + `17.5%` Free) + LLMQ ramp surplus | `5.53350000 KRISTA` (`0.55335000` / seat at `M >= 25`) | `15,936.48 KRISTA` | Accrued in `rewarddb` (`!vAdamSolutions[i].empty()`) |
| **Block Producer (PoW / PoS)** | **`20.00%` + `100%` tx fees** | `3.16200000 KRISTA` (PoS: `17%` Staker `2.68770000` + fees; `3%` Coordinator `0.47430000`) | `9,106.56 KRISTA` | PoW `20%` (`vout[0]` folding) & PoS `17%` immediate; PoS Coord `3%` accrued |
| **Unclaimed LLMQ / Miner Slots** | `50%` Burn / `50%` Treasury | Dynamic | Dynamic | Burn immediate `OP_RETURN <"KTBRN">`; Treasury accrued |

**Zero-Inflation Early-MN Ramp-In Schedule (`ComputeModelDNetSplits`, Period 0 `15.81 KRISTA` Net):**

| Active Valid MNs (`M`) | Effective LLMQ % | Effective LLMQ Pool / Blk | Effective ADAM % (`10` Seats) | Period 0 / Seat (`15.81 * ADAM% / 10`) | Total (`MN + LLMQ + ADAM + Prod`) |
|---|---|---|---|---|---|
| `M = 0..1` | `1.40%` (`1/25`) | `0.22134000 KRISTA` | `68.60%` | `1.08456600 KRISTA` (`6.86%`) | `100%` (`0%` inflation) |
| `M = 5` | `7.00%` (`5/25`) | `1.10670000 KRISTA` | `63.00%` | `0.99603000 KRISTA` (`6.30%`) | `100%` (`0%` inflation) |
| `M = 10` | `14.00%` (`10/25`) | `2.21340000 KRISTA` | `56.00%` | `0.88536000 KRISTA` (`5.60%`) | `100%` (`0%` inflation) |
| `M = 20` | `28.00%` (`20/25`) | `4.42680000 KRISTA` | `42.00%` | `0.66402000 KRISTA` (`4.20%`) | `100%` (`0%` inflation) |
| `M = 24` | `33.60%` (`24/25`) | `5.31216000 KRISTA` | `36.40%` | `0.57548400 KRISTA` (`3.64%`) | `100%` (`0%` inflation) |
| **`M >= 25` (Steady)** | **`35.00%`** | **`5.53350000 KRISTA`** | **`35.00%`** | **`0.55335000 KRISTA` (`3.50%`)** | **`100%` (`0%` inflation)** |

> **KTIP-0015 `rewarddb` Parameters (Active Block `1+`):** Period 0 flush threshold `4.20000000 KRISTA` (`max(0.01, GetBlockValue * 21 / 85)`), `2,880`-block (`24h`) inactivity flush (`>= 0.0001 KRISTA`), `259,200`-block (`90d`) sub-dust burn prune, max `16` flushes/block, 1-block-lag FIFO.

---

### 4. Reference Code Footprint Baseline (`v2.3.0.0` Consolidation -> `v2.3.1.0` Refinement)

The `v2.3.0.0` 3-enum consolidation baseline reduced ADAM/consensus/payment code vs `v2.2.0.0`, and `v2.3.1.0` adds `ComputeModelDNetSplits` and ramp-in telemetry on top:

| Component / File | `v2.3.0.0` Lines (`wc -l`) | Change vs `v2.2.0.0` Baseline |
|---|---|---|
| [src/adam/](../../src/adam/) (`cache` `558`, `election` `654`, `pos_coord` `132`, `puzzle` `364`, `registration` `1,065`) | **`2,773`** | `-335` lines (`-10.8%` vs `3,108`) |
| [src/miner_autoreg.cpp](../../src/miner_autoreg.cpp) | **`573`** | `-68` lines (vs `641`; removed PoW-Lock / OpenEntry state) |
| [src/miner.cpp](../../src/miner.cpp) | **`3,022`** | `-34` lines (vs `3,056`) |
| [src/main.cpp](../../src/main.cpp) | **`5,302`** | `-127` lines (vs `5,429`) |
| [src/llmq.cpp](../../src/llmq.cpp) | **`1,244`** | `-12` lines (vs `1,256`) |
| [src/consensus/](../../src/consensus/) (`params.h` `201`, `params.cpp` `36`, `upgrades.cpp` `143`, `tx_verify.cpp` `170`) | **`550`** | `-120` lines (vs `670`; removed `19` legacy `UpgradeIndex` flags across `22 -> 15 -> 3` consolidation & obsolete height gates) |
| [src/evo/deterministicmns.cpp](../../src/evo/deterministicmns.cpp) | **`1,057`** | `+27` lines (vs `1,030`; unified coordinator/`KTLQ` PoSe scoring) |
| [src/masternode-payments.cpp](../../src/masternode-payments.cpp) | **`1,102`** (`+30` in `v2.3.1.0`) | `ComputeModelDNetSplits` (`45/35/20` + `M < 25` ramp-in) |
| [src/validation_adam.cpp](../../src/validation_adam.cpp) | **`494`** | `-12` lines (vs `506`; simplified coordinator fallback resolution) |

---

## Reference Implementation

- Version & protocol bump (`2.3.1.0`, `PROTOCOL_VERSION = 71009`, `MIN_PEER_PROTO_VERSION = 71009`): [configure.ac](../../configure.ac), [src/config/kristatech-config.h](../../src/config/kristatech-config.h), [src/version.h](../../src/version.h).
- Cleaned upgrades & parameters (`5+5` quotas): [src/consensus/params.h](../../src/consensus/params.h), [src/consensus/params.cpp](../../src/consensus/params.cpp), [src/consensus/upgrades.cpp](../../src/consensus/upgrades.cpp), [src/chainparams.cpp](../../src/chainparams.cpp).
- 3-tier election & registration (`cap 150`, `15/35/70/110`): [src/adam.h](../../src/adam.h), [src/adam/adam_election.cpp](../../src/adam/adam_election.cpp), [src/adam/adam_registration.cpp](../../src/adam/adam_registration.cpp), [src/miner_autoreg.cpp](../../src/miner_autoreg.cpp), [src/consensus/tx_verify.cpp](../../src/consensus/tx_verify.cpp), [src/main.cpp](../../src/main.cpp), [src/validation_adam.cpp](../../src/validation_adam.cpp).
- LLMQ, PoSe & `45 / 35 / 20` (`M < 25` ramp-in) rewards: [src/llmq.cpp](../../src/llmq.cpp), [src/evo/deterministicmns.cpp](../../src/evo/deterministicmns.cpp), [src/masternode-payments.h](../../src/masternode-payments.h), [src/masternode-payments.cpp](../../src/masternode-payments.cpp).
- RPC & Qt UI (`MinerHubWidget`, `StatsWidget`, `DashboardWidget`, `MasterNodesWidget`, `TransactionRecord`): [src/rpc/mining.cpp](../../src/rpc/mining.cpp), [src/rpc/blockchain.cpp](../../src/rpc/blockchain.cpp), [src/qt/transactionrecord.cpp](../../src/qt/transactionrecord.cpp), [src/qt/kristatech/minerhubwidget.cpp](../../src/qt/kristatech/minerhubwidget.cpp).
