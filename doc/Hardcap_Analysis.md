# KRISTA Blockchain: Hard Cap & Economic Security Analysis Report (Revised Final Version)

**Protocol Specification:** KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`)  
**Authoritative KTIPs:** [KTIP-0006](./ktips/KTIP-0006_Model_D.md), [KTIP-0014](./ktips/KTIP-0014_Deterministic_Masternodes.md), [KTIP-0015](./ktips/KTIP-0015_Reward_Ledger.md), [KTIP-0016](./ktips/KTIP-0016_Role_Separation_Simplification.md)

This report has been revised in light of the **210 Million KRISTA** maximum supply limit (Hard Cap), **2.15% quarterly (~90 days) decay** rate, **4,200 KRISTA** flat masternode collateral, unified **17 KRISTA** fixed-start emission model, **KTIP-0015** accrued reward ledger (`rewarddb`), and **KTIP-0016** `45 / 35 / 20` Model D security budget under strict `3`-tier role separation (`0 -> 250 -> 4,200 KRISTA`). This structure maximizes early liquidity for quorum and masternode formation while preserving the 210M scarcity cap over a 45+ year active tail without any chain reset (`Genesis hash`, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` unchanged).

---

## 1. Executive Summary

The tokenomics parameters chosen for the KRISTA blockchain follow global standards like Litecoin (84M) and Bitcoin (21M), establishing high investor confidence while spreading the reward lifecycle over many decades:
1. **Selected Hard Cap:** **210,000,000 (210 Million) KRISTA** (exactly 10 times that of Bitcoin).
2. **Extended Reward Lifecycle (2.15% Decay):** Starting cleanly from **17 KRISTA** at Block 2, the quarterly (~90 days / `259,200` blocks) decay rate is **2.15%**. As a result, block rewards decline smoothly without arbitrary step-downs, and **block rewards remain active for 45+ years**.
3. **Masternode Collateral:** Locked to a flat **4,200 KRISTA** under KTDIP3 (`protx`, BLS12-381) in proportion to the supply.
4. **Uniform 17 KRISTA Launch & Unified `UPGRADE_MODELD` Activation (Block 200):** Eliminates any `40 -> 30 -> 20` step-down shock while minting **3,383 KRISTA** by Block 200 (unified `UPGRADE_MODELD = 200` across Mainnet, Testnet, and Regtest, consolidating PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2, P2PKH block signatures, Stake Min Depth v2, `10`-seat ADAM/PoMBL cooperative mining, PoBLS coordinator handover with `v2.4.0.0` Best-Kernel PoS [`STAKE_SCAN_BATCH_SIZE = 256`], `800 ms` `ThreadPoSCoordAuction`, and `2,500 ms` ADAM slot priority, plus KTIP-0016 `45/35/20` Model D with `"KTLQ"` receipts enforcing at Block `202+` on Mainnet / `201+` on Testnet & Regtest) and scaling organically to **84,983 KRISTA** (`79,034.19 KRISTA` net, supporting **18.82 masternodes** at `4,200 KRISTA` each) by Block 5,000 (~42 hours post-launch).
5. **KTIP-0016 `45 / 35 / 20` Security Budget & KTIP-0015 `rewarddb`:** After the fixed **`7%`** stateless `240`-block epoch Base Treasury (`1.19000000 KRISTA`/block in Period 0), the **`93%`** net pool (`15.81000000 KRISTA`/block) allocates **`45%`** steady-state to Masternode finality (`10%` Passive MN `1.5810` + `35%` Signer-Only LLMQ `5.5335`; while active MNs `M < 25`, LLMQ scales as `35% * max(1, M) / 25` and shifts the unused fraction `1:1` to the ADAM miner pool), **`35%`** steady-state to the `10`-seat non-MN ADAM miner committee (`5.5335`: `5` Coin-Lock `17.5%` + `5` Free Entry `17.5%`, `0.55335`/seat; legacy `10 KRISTA` PoW-Lock deprecated), and **`20%`** to the Block Producer (`3.1620` + `100%` tx fees: PoW `20%` or PoS `17%` Staker `2.6877` + `3%` Coordinator `0.4743`), with deferred payouts accrued cleanly in `rewarddb` (`4.20000000 KRISTA` Period 0 flush threshold) and unclaimed slots split `50%` immediate zero-UTXO `OP_RETURN <"KTBRN">` burn / `50%` accrued treasury. KTIP-0013 Rev 3 Trustless Shared Masternodes operate on top of the same `4,200 KRISTA` tier with `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, and `0xfffffffd` instant cooperative exit.

---

## 2. Tokenomics Model Comparison Matrix

The details of the newly designed 210M model are summarized below:

| Parameter / Metric | Old Model (100M Baseline) | Newly Selected Model (210M - 17 KRISTA Unified) |
| :--- | :---: | :---: |
| **Maximum Supply (Hard Cap)** | 100,000,000 KRISTA | **210,000,000 KRISTA** |
| **Starting Block Reward (Block 2+)** | 50 KRISTA | **17 KRISTA** (No Premine — Blocks 0–1 = 0 KRISTA) |
| **Cumulative Emission Through Height 5,000 (~42h)** | 250,000 KRISTA | **84,983 KRISTA** (`79,034.19` net = 18.82 MNs) |
| **Period Decay Rate** | 5.00% | **2.15% (Every ~90 days / 259,200 blocks)** |
| **Asymptotic Limit (Actual Supply)** | 98,995,900 KRISTA | **204,948,837 KRISTA** |
| **Ratio to Hard Cap (%)** | 99.00% | **97.59%** |
| **Buffer / Gap Reserve** | 1,004,100 KRISTA | **5,051,163 KRISTA** (`2.41%`) |
| **Masternode Collateral** | 250 KRISTA | **4,200 KRISTA** |
| **Time to 90% Saturation** | 11.5 Years | **29.0 Years** (`365d`) / **29.4 Years** (`4Q`) *(26.1 yrs to 90% asymptote)* |
| **Time to 95% Saturation** | 15.5 Years | **41.2 Years** (`365d`) / **41.7 Years** (`4Q`) *(34.0 yrs to 95% asymptote)* |

> [!TIP]
> **Gap Reserve Advantage:** The **5.05 Million KRISTA** (`5,051,163 KRISTA`) difference between the 204.95M asymptote limit and the 210M hard cap guarantees that block rewards will never hit a strict cutoff shock, allowing a smooth transition for the network to rely on transaction fees.

---

## 3. Long-Term Time Saturation and Supply Simulation

The supply and reward distribution of the network over a 100-year period based on the new 210M parameters (verified against `CMasternode::GetBlockValue` 128-bit integer decay from Block 2, where `period = (nHeight - 2) / 259200`):

* **Launch & Early Consensus Activation (Blocks 0 – 5,000 / Period 0):**
  - Block Reward: **Blocks 0–1: 0 KRISTA | Blocks 2–259,201 (Period 0): 17 KRISTA** (`BASE_NETWORK = 0` enforces Block-1 SegWit/Taproot, UTXO Hygiene `OP_RETURN <"KTBRN">` & `240`-block epoch base treasury, Adaptive Registration PoW `HashX11KVS`, KTDIP3, and KTIP-0015 `rewarddb`).
  - Circulating Supply at Block 200 (Unified `UPGRADE_MODELD` = `200`, `nAdamQuorumEnforcementHeight` = `200`, `nTreasuryGovernanceStartHeight` = `200`): **3,383 KRISTA** (`3,146.19 KRISTA` net after the `7.0%` stateless `240`-block epoch Base Developer Treasury; `"KTLQ"` LLMQ quorum receipts are enforced from Block **`202+`** on Mainnet via `nPrevHeight > nAdamQuorumEnforcementHeight` (Block **`201+`** on Testnet/Regtest), and Mainnet `600`-block PoS maturity unlocks Block `2` coinbases at Block **`602+`**).
  - Circulating Supply by Height 5,000 (~42 hours): **84,983 KRISTA** (`79,034.19 KRISTA` net, supporting **18.82 masternodes** under the `4,200 KRISTA` collateral requirement — **~3.76x** the initial `5`-MN BFT LLMQ threshold and exceeding the full `15`-MN LLMQ quorum tier).
* **End of Year 1 (Block 1,036,801 [4Q] / Block 1,051,199 [365d]):**
  - Block Reward: **15.93 KRISTA** (`Period 3`, 4Q) / **15.58 KRISTA** (`Period 4`, 365d)
  - Circulating Supply: **17,065,278 KRISTA** (`4Q`, 8.13% of Hard Cap) / **17,289,663 KRISTA** (`365d`, 8.23% of Hard Cap)
* **End of Year 2 (Block 2,073,601 [4Q] / Block 2,102,399 [365d]):**
  - Block Reward: **14.60 KRISTA** (`Period 7`, 4Q) / **14.29 KRISTA** (`Period 8`, 365d)
  - Circulating Supply: **32,709,598 KRISTA** (`4Q`, 15.58% of Hard Cap) / **33,121,030 KRISTA** (`365d`, 15.77% of Hard Cap)
* **End of Year 5 (Block 5,184,001 [4Q] / Block 5,255,999 [365d]):**
  - Block Reward: **11.25 KRISTA** (`Period 19`, 4Q) / **11.01 KRISTA** (`Period 20`, 365d)
  - Circulating Supply: **72,251,546 KRISTA** (`4Q`, 34.41% of Hard Cap) / **73,044,021 KRISTA** (`365d`, 34.78% of Hard Cap)
* **End of Year 10 (Block 10,368,001 [4Q] / Block 10,511,999 [365d]):**
  - Block Reward: **7.28 KRISTA** (`Period 39`, 4Q) / **7.13 KRISTA** (`Period 40`, 365d)
  - Circulating Supply: **119,031,925 KRISTA** (`4Q`, 56.68% of Hard Cap) / **120,058,141 KRISTA** (`365d`, 57.17% of Hard Cap)
* **End of Year 20 (Block 20,736,001 [4Q] / Block 21,023,999 [365d]):**
  - Block Reward: **3.05 KRISTA** (`Period 79`, 4Q) / **2.92 KRISTA** (`Period 81`, 365d)
  - Circulating Supply: **168,931,479 KRISTA** (`4Q`, 80.44% of Hard Cap) / **169,790,038 KRISTA** (`365d`, 80.85% of Hard Cap)
* **Year 29.0 (`365d`) / 29.4 (`4Q`) (Block 30,451,596):**
  - **90% Hard Cap Milestone:** Circulating supply reaches **189,000,000 KRISTA** (90.00% of Hard Cap), and the block reward declines to **1.34 KRISTA** *(90% of the 204.95M asymptote, `184,453,953 KRISTA`, is reached at Year 26.1 / Block 27,460,198 with a `1.74 KRISTA` block reward)*.
* **Year 41.2 (`365d`) / 41.7 (`4Q`) (Block 43,259,214):**
  - **95% Hard Cap Milestone:** Circulating supply reaches **199,500,000 KRISTA** (95.00% of Hard Cap), and the block reward declines to **0.46 KRISTA** *(95% of the 204.95M asymptote, `194,701,395 KRISTA`, is reached at Year 34.0 / Block 35,726,730 with a `0.87 KRISTA` block reward)*.
* **End of Year 100 (Block 103,680,001 [4Q] / Block 105,119,999 [365d]):**
  - Block Reward: **0.0029 KRISTA** (`Period 399`, 4Q) / **0.0026 KRISTA** (`Period 405`, 365d)
  - Circulating Supply: **204,914,483 KRISTA** (`4Q`, 97.58% of Hard Cap, 99.98% of Asymptote)

---

## 4. Economic Security, KTIP-0016 (`45 / 35 / 20`) Budget & `rewarddb` Rationales

1. **Ultra-Long-Term Incentives & `L-1` Supply Invariance:** Smooth quarterly decay (`2.15%` from Period 0 at `17 KRISTA`) eliminates abrupt bootstrap step-downs while sustaining meaningful block incentives for decades. Because `CMasternode::GetBlockValue` is height-pure (`L-1`, decoupled from mutable `nMoneySupply`), permanent `OP_RETURN <"KTBRN">` burns reduce circulating supply without ever re-opening emission headroom under the `210M` hard cap.
2. **Scarcity and Reputation Protection:** The 210M supply limit is in line with reputable projects like Bitcoin and Litecoin and permanently protects scarcity with a `5.05M` (`5,051,163 KRISTA`, `2.41%`) gap reserve.
3. **Quorum Stability & Predictable Launch:** The flat `4,200 KRISTA` collateral requirement paired with **17 KRISTA** fixed Block 2+ emission activates `UPGRADE_MODELD` cleanly at Block `200` (Mainnet, Testnet, and Regtest, with `"KTLQ"` quorum enforcement at `202+` Mainnet / `201+` Testnet & Regtest and Mainnet PoS live at `#602+`) and scales organically to **18.82 masternode capacity** within the first ~42 hours (Height `5,000`), stabilizing dynamic `5 -> 9 -> 11 -> 15` BFT LLMQ quorums (`floor(2N/3)+1`) alongside `M < 25` early-MN LLMQ ramp-in without artificial bootstrap cliffs.
4. **KTIP-0016 Strict 3-Tier Role Separation (`0 -> 250 -> 4,200 KRISTA`) & `45 / 35 / 20` Security Budget:** Masternodes (`4,200 KRISTA`, KTDIP3) are strictly excluded from the ADAM miner committee (`SelectAdamNodes`) and focus exclusively on BFT LLMQ signing, Passive MN payout, and PoBLS Coordinator sequencing (`Primary` via `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` over matured Active MNs, `45s` XOR-ranked fallback when `>= 2` MNs exist; PoSe `-5` recovery for `"KTLQ"` signers & active signing Coordinator, `+5` penalty ONLY for missed primary Coordinator replaced on-chain, `0` penalty for LLMQ non-signers, `nPoseReviveCooldownBlocks = 120`). Meanwhile, the `10`-seat ADAM miner committee (`ADAM_MODELD_MINERS_COUNT = 10`, threshold `5` relaxing by `1` every `60s` after `120s` down to `3`, `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` when `< 5` MNs) reserves **`5` seats (`17.5%`)** for `250 KRISTA` Coin-Lock CLTV miners (`100+` conf inputs, max `1` tx/block, `1` output/tx) and **`5` seats (`17.5%`)** for permissionless `0 KRISTA` Free Entry miners (`HashX11KVS` `15–19 bit` Mainnet / `12–16` Testnet / `8–12` Regtest, `20`-block freshness, `240`-block lease, cap 150) with bidirectional spillover; the legacy `10 KRISTA` `PoW-Lock` tier is permanently removed (`"bad-txns-powlock-deprecated"`).

### Period 0 Security Budget Breakdown (`93%` Net Pool = `15.81000000 KRISTA`/Block, `2,880` Blocks/Day)

*(Deducting the fixed `7%` stateless `240`-block epoch Base Developer Treasury = `1.19000000 KRISTA`/block, `3,427.20 KRISTA`/day.)*

| Role / Security Pool | Share of `93%` Net Pool | Period 0 / Block | Period 0 / Day (`2,880` Blocks) | Settlement (`rewarddb` / Direct) |
| :--- | :---: | :---: | :---: | :--- |
| **Passive Masternode** | **`10.00%`** | `1.58100000 KRISTA` | `4,553.28 KRISTA` | Accrued in `rewarddb` |
| **Signer-Only LLMQ Quorum (`5 -> 9 -> 11 -> 15`)** | **`35.00%`** steady-state (`M >= 25`; `35% * max(1, M) / 25` when `M < 25`, shifting remainder `1:1` to ADAM; `eff / N` per `"KTLQ"` signer) | `5.53350000 KRISTA` | `15,936.48 KRISTA` | Accrued in `rewarddb` |
| **ADAM `10`-Seat Miner Committee (`5` CL + `5` Free)** | **`35.00%`** (`17.5%` CL + `17.5%` Free) | `5.53350000 KRISTA` (`0.55335000`/seat) | `15,936.48 KRISTA` | Accrued in `rewarddb` |
| **Block Producer (PoW / PoS + `100%` fees)** | **`20.00%`** *(PoS: `17%` Staker + `3%` Coord)* | `3.16200000 KRISTA` *(`2.6877` + `0.4743`)* | `9,106.56 KRISTA` *(`7,740.576` + `1,365.984`)* | PoW `20%` (`vout[0]`) & PoS `17%` direct; PoS Coord `3%` accrued |
| **Unclaimed LLMQ / Miner Slots** | `50%` Burn / `50%` Treasury | Dynamic | Dynamic | `50%` immediate `OP_RETURN <"KTBRN">`; `50%` Accrued Treasury (`rewarddb`) |

### KTIP-0015 `rewarddb` & Consolidated `3`-Enum Consensus (`v2.6.0.0`)
* **KTIP-0015 `rewarddb` Ledger:** Active from Block `1` (`BASE_NETWORK`), accumulating deferred credits and flushing clean 0-fee UTXOs under 1-block-lag FIFO at an emission-scaled threshold of **`4.20000000 KRISTA`** in Period 0 (`max(0.01, GetBlockValue * 21 / 85)`), with **`2,880`-block (`24h`)** inactivity auto-flush (`>= 0.0001 KRISTA`), **`259,200`-block (`90d`)** sub-dust burn prune (`OP_RETURN <"KTBRN">`), and a hard cap of **`16` flushes/block** (paired in `v2.5.0.0` with automatic unindexed crash-ahead startup recovery).
* **Consolidated `Consensus::UpgradeIndex` (`3` entries total):** `BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0` — base network + permanent Block-1 rules including SegWit/Taproot, UTXO Hygiene, Adaptive Registration PoW, KTDIP3, and KTIP-0015 `rewarddb`), `UPGRADE_MODELD` (`"ModelD"`, height `200` on Mainnet, Testnet, and Regtest — unified Block-200 hybrid epoch with `"KTLQ"` enforcement at `202+` Mainnet / `201+` Testnet & Regtest, paired in `v2.6.0.0` [`develop`] with `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, Best-Kernel PoS [`STAKE_SCAN_BATCH_SIZE = 256`], `800 ms` `ThreadPoSCoordAuction`, `2,500 ms` ADAM slot priority, `M < 25` early-MN LLMQ ramp-in, KTIP-0013 Rev 3 `0xfffffffd` instant cooperative exit, Mainnet `12165` emergency liveness, and `16600` LLMQ turnover fallback), and `UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NO_ACTIVATION_HEIGHT = -1`). All legacy granular flags were retired into these 3 entries without changing chain identity or requiring a chain reset.
