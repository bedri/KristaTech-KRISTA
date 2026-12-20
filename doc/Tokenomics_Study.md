# KristaTech (KRISTA) Tokenomics Study & Design Proposal

**Protocol Specification:** KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`)  
**Authoritative KTIPs:** [KTIP-0006](./ktips/KTIP-0006_Model_D.md), [KTIP-0014](./ktips/KTIP-0014_Deterministic_Masternodes.md), [KTIP-0015](./ktips/KTIP-0015_Reward_Ledger.md), [KTIP-0016](./ktips/KTIP-0016_Role_Separation_Simplification.md)

This study represents a comprehensive **Tokenomics (Token Economy)** specification prepared to maximize the financial sustainability, security incentives, and market reputation of the KristaTech (KRISTA) blockchain.

Instead of the legacy dummy emission values from early codebase templates, KristaTech enforces a deterministic `128`-bit integer emission program that mathematically caps supply, limits inflation, pairs a **KTIP-0015** accrued reward ledger (`rewarddb`) with **KTIP-0016** strict `3`-tier role separation (`0 -> 250 -> 4,200 KRISTA`), and establishes a balanced **`45 / 35 / 20` Model D** reward split across Masternodes, ADAM cooperative miners, and block producers. All upgrades preserve Genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` with zero chain reset.

---

## 1. Current Situation and Inflation Risk Analysis

In the original (dummy) setup, with a 30-second block time, approximately **1,051,200 blocks** were mined per year.
* **First 5 months (400,000 blocks):** The circulating supply quickly reached 5M (premine) + 50M (mining) = **55,000,000 KRISTA**.
* **Afterward:** Unlimited inflation was produced with a constant emission of **105,120,000 KRISTA** per year.
* **Reward Distribution:** 95% of rewards went to masternodes, and only 5% went to miners/stakers.

### Risks:
1. **Excessive Sell Pressure:** With 95% of rewards going to masternodes, there is constant downward pressure on price due to operators who tend to continuously sell coins on the market.
2. **Insecure Mining/Staking Infrastructure:** Receiving only 5% of rewards, miners (PoW) and stakers (PoS) lack sufficient economic incentives to secure the network. This weakens block production stability and overall security.
3. **Loss of Reputation:** Unlimited or excessively high supply caps destroy the coin's identity as a "store of value."

---

## 2. Global Standards and Comparison (Bitcoin and Others)

| Cryptocurrency | Consensus | Maximum Supply (Hard Cap) | Emission Reduction Model | Masternode / Staking Share |
| :--- | :---: | :---: | :---: | :---: |
| **Bitcoin (BTC)** | PoW | 21,000,000 BTC | 50% reduction every 4 years (Halving) | None |
| **Dash (DASH)** | PoW/Masternode | ~18,900.000 DASH | 7.14% reduction every year (Decay) | 47.5% MN / 47.5% Miner / 5% Treasury |
| **KRISTATECH (KRISTA)** | PoW/PoS Hybrid (ADAM/Model D `v2.6.0.0`) | 210,000,000 KRISTA | 2.15% reduction every ~90 days (Decay) | Option A Model D (`UPGRADE_MODELD`, KTIP-0016 `45/35/20`): `45%` steady state MN Infra for `M >= 25` (`10%` Passive MN + `35%` Signer-Only LLMQ scaling as `35% * max(1, M) / 25` when `M < 25` shifting unused share 1:1 to ADAM) / `35%` 10-Seat ADAM Miners (`5` Coin-Lock [`17.5%`] + `5` Free Entry [`17.5%`], `3.50%` each) / `20%` Producer (PoW `20%`; PoS `17%` Staker + `3%` Coordinator) |

---

## 3. KristaTech (`v2.6.0.0`) Tokenomics & Model D Specification

In order for KRISTA to protect both finality infrastructure (Masternodes) and active block security (PoW/PoS & ADAM cooperative mining) at the maximum level, and to remain a **reputable digital asset**, the protocol enforces the following architecture:

### 3.1. Limited Maximum Supply (Hard Cap)
* **Hard Cap:** **210,000,000 (210 Million) KRISTA**
* **Premine:** **0 KRISTA** (No Premine — Genesis & Block 1 emit `0 KRISTA`)
* **Circulation to be Distributed via Mining/Staking:** **210,000,000 KRISTA** (100%, converging asymptotically at ~`204.95M` KRISTA)

### 3.2. Quarterly Emission Reduction (Decay Model from Block 2)
The emission program launches cleanly at **17 KRISTA** per block from Block 2 (Blocks 0–1 mint `0 KRISTA`) and applies a **2.15% quarterly decay** every ~90 days (`259,200` blocks, `period = (nHeight - 2) / 259200`). Eliminating temporary bootstrap step-downs avoids supply-cliff shocks while providing sufficient early liquidity for `4,200 KRISTA` masternode formation and sustaining block rewards for over 45 years.

### 3.3. KTIP-0016 Model D (`45 / 35 / 20`) & Strict 3-Tier Role Separation
Block reward distribution balances deterministic BFT finality, permissionless ADAM cooperative mining, and PoW/PoS block production under the KTIP-0016 Model D hybrid split:

* **Blocks 2 – 199 (Classic PoW Period 0 Bootstrap under `BASE_NETWORK`):** `BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0`) enforces permanent Block-1 rules (`nHeight >= 1` directly: SegWit/Taproot, UTXO Hygiene zero-UTXO `OP_RETURN <"KTBRN">` burn & `240`-block epoch base treasury, Adaptive Registration PoW `HashX11KVS`, KTDIP3 `v3` Deterministic Masternodes + KTIP-0013 Trustless Shared Masternodes [`OP_CTV`, `MuSig2`, `shmnoffer 71011`, `shmnjoin`/`shmnocancel 71013`], and KTIP-0015 `rewarddb`). Classic PoW miners receive **100%** of the `93%` net pool (`15.81000000 KRISTA` after the `7%` Base Treasury) to bootstrap initial coin distribution and hashpower.
* **Blocks 200+ (Unified `UPGRADE_MODELD` & KTIP-0016 `45 / 35 / 20` Activation):** `UPGRADE_MODELD` (`"ModelD"`) activates cleanly at height **`200`** across Mainnet, Testnet, and Regtest (alongside `nAdamQuorumEnforcementHeight = 200` and `nTreasuryGovernanceStartHeight = 200`), absorbing PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2, P2PKH block signatures, Stake Min Depth v2 (`600` confs Mainnet -> PoS live at `#602+` from Block 2 first coinbase; `30` Testnet; `2` Regtest), Best-Kernel PoS scanning (`STAKE_SCAN_BATCH_SIZE = 256`, `MAX_BEST_STAKE_CANDIDATES = 4`) & `ThreadPoSCoordAuction` (`800 ms`, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2,500 ms`), `10`-seat ADAM/PoMBL cooperative mining, PoBLS coordinator handover, and KTIP-0016 Model D economics (`M < 25` LLMQ ramp-in). Lag-1 `"KTLQ"` LLMQ quorum receipts activate at **`202+` on Mainnet** (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`) and **`201+` on Testnet/Regtest** (`UPGRADE_MODELD + 1`, `IsModelDActive(nHeight - 1)`).

After deducting the fixed **`7%`** stateless `240`-block epoch Base Developer Treasury (`1.19000000 KRISTA`/block in Period 0), the **`93%`** net distributable pool (**`15.81000000 KRISTA`/block**; **`45,532.80 KRISTA`/day** across `2,880` blocks/day) divides as follows:

| Allocation | Share of `93%` Net Pool | Period 0 / Block (`15.81 KRISTA` Net) | Period 0 / Day (`2,880` Blocks) | Settlement Path (`rewarddb` / Immediate) |
| :--- | :---: | :---: | :---: | :--- |
| **Passive Masternode** | **`10.00%`** | `1.58100000 KRISTA` | `4,553.28 KRISTA` | Accrued in `rewarddb` (`4.20 KRISTA` threshold) |
| **Signer-Only LLMQ Quorum** | **`35.00%`** steady state for $M \ge 25$ (`35% / N` per `"KTLQ"` signer; $M < 25$ scales as $35\% \cdot \max(1, M)/25$ shifting unused share 1:1 to ADAM) | `5.53350000 KRISTA` | `15,936.48 KRISTA` | Accrued in `rewarddb` (dynamic `5 -> 9 -> 11 -> 15`, `floor(2N/3)+1`) |
| **ADAM Miner Committee (`10` Seats)** | **`35.00%`** (`17.5%` CL + `17.5%` Free) | `5.53350000 KRISTA` (`0.55335000`/seat) | `15,936.48 KRISTA` | Accrued in `rewarddb` (`3.50%` per solved seat) |
| **Block Producer (PoW / PoS)** | **`20.00%`** + `100%` tx fees | `3.16200000 KRISTA` *(PoS: `17%` `2.6877` Staker + fees; `3%` `0.4743` Coord)* | `9,106.56 KRISTA` *(PoS: `7,740.576` Staker + `1,365.984` Coord)* | PoW `20%` (`vout[0]`) & PoS `17%` immediate; PoS Coord `3%` accrued in `rewarddb` |
| **Unclaimed LLMQ / Miner Slots** | `50%` Burn / `50%` Treasury | Dynamic | Dynamic | `50%` immediate `OP_RETURN <"KTBRN">` Burn; `50%` Accrued Treasury (`rewarddb`) |

**Strict 3-Tier Role Separation (`0 -> 250 -> 4,200 KRISTA`):**
1. **Masternodes (`4,200 KRISTA`, KTDIP3):** Strictly excluded from the ADAM miner committee (`SelectAdamNodes` removes `masternodeKeys` from `minerPool`). Masternodes perform exclusively: dynamic `5 -> 9 -> 11 -> 15` BLS12-381 LLMQ BFT signing (`4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`, lag-1 `"KTLQ"` receipt, `35%` net pool signer-only), Passive MN selection (`10%`), and PoBLS Coordinator (`Primary` uniformly over matured Active MNs via `SHA256D(adamSeed || "ADAM_MN_COORD_V6")`, `45s` XOR-ranked fallback `GetAdamFallbackCoordinatorCandidates` over Active MNs when `>= 2` MNs exist; PoS Coordinator share `3%`). On-chain PoSe scoring awards **`-5` recovery** to verified `"KTLQ"` signers and the active signing Coordinator, **`+5` penalty** ONLY to a missed primary Coordinator replaced on-chain, and **`0` penalty** to LLMQ non-signers (`nPoseReviveCooldownBlocks = 120`).
2. **Coin-Lock Miners (`250 KRISTA` CLTV, `100+` conf inputs, max `1` tx/block, `1` output/tx):** Hold **`5` dedicated seats** (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`) in the **`10`-seat** ADAM miner committee (**`17.50%`** net pool = `5 * 3.50%` = `2.76675000 KRISTA`/block, `0.55335000 KRISTA`/solved seat in Period 0).
3. **Free Entry Miners (`0 KRISTA`, adaptive `HashX11KVS` `15–19 bit` PoW Mainnet / `12–16` Testnet / `8–12` Regtest, `20`-block challenge freshness, `240`-block lease, cap 150, always open from Block 1):** Hold **`5` permanent permissionless seats** (`ADAM_MODELD_FREE_TRACK_QUOTA = 5`) in the **`10`-seat** ADAM miner committee (**`17.50%`** net pool = `5 * 3.50%` = `2.76675000 KRISTA`/block, `0.55335000 KRISTA`/solved seat in Period 0).
* **Bidirectional Spillover, Thresholds & Legacy Deprecation:** `ADAM_MODELD_MINERS_COUNT = 10` (`5` Coin-Lock + `5` Free Entry with bidirectional spillover up to `10` seats). Committee signature threshold is `nAdamThresholdModelD = 5` (Mainnet & Regtest; `3` Testnet), relaxing by `1` every `60s` after `120s` down to `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`. During LLMQ bootstrap fallback (`< 5` MNs), Coin-Lock fallback seats are capped at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2`. The legacy **`10 KRISTA` Funded `PoW-Lock`** tier is deprecated and unconditionally rejected (`"bad-txns-powlock-deprecated"`).

> [!NOTE]
> Under Model D (`UPGRADE_MODELD`) and KTIP-0016, **Equal Work → Equal Pay** guarantees identical per-seat rewards across all `10` ADAM miner committee seats (`35% / 10 = 3.50%` = `0.55335000 KRISTA` in Period 0 across `5` Coin-Lock and `5` Free Entry seats), enables live lock-preserving `PoL (1x–3x)` staking renewal, routes `100%` of transaction fees symmetrically to the block producer/staker, and settles deferred splits cleanly through KTIP-0015 `rewarddb` (`4.20000000 KRISTA` Period 0 flush threshold). The Miner/Staker share never drops to `0%`.

### 3.4. Flat Masternode Collateral
To balance network security, deterministic finality participation, and hosting ROI, the masternode collateral is locked to a flat **4,200 KRISTA** starting from block 1 under KTDIP3 (`protx`, BLS12-381). This enables rapid bootstrapping of the `5 -> 9 -> 11 -> 15` active masternodes required for BFT LLMQ quorums (`20+` nodes scaling smoothly) since the circulating supply easily supports the collateral requirement.

### 3.5. Consolidated `Consensus::UpgradeIndex` Layout (`v2.6.0.0`)
In `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`), consensus upgrades remain consolidated into **3 canonical enum entries** in [src/consensus/params.h](../src/consensus/params.h):

| `UpgradeIndex` | Name | Activation Height (Mainnet / Testnet / Regtest) | Scope |
| :--- | :--- | :---: | :--- |
| `BASE_NETWORK` | `"Base"` | `ALWAYS_ACTIVE (0)` | Base network + permanent Block-1 rules (`nHeight >= 1` directly): SegWit/Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` compact blocks), UTXO Hygiene (`OP_RETURN <"KTBRN">` zero-UTXO burn, `240`-block epoch base treasury), Adaptive Registration PoW (`HashX11KVS`), KTDIP3 `v3` Deterministic Masternodes + KTIP-0013 (`OP_CTV`, `MuSig2`, `shmnoffer 71011`, `shmnjoin`/`shmnocancel 71013`), and KTIP-0015 `rewarddb`. |
| `UPGRADE_MODELD` | `"ModelD"` | `200` / `200` / `200` | Unified Block-200 Hybrid Transition Epoch absorbing PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2, P2PKH block signatures, Stake Min Depth v2 (`600` confs Mainnet -> PoS `#602+`; `30` Testnet; `2` Regtest), `10`-seat ADAM/PoMBL cooperative mining, PoBLS coordinator handover, and KTIP-0016 Model D (`45/35/20`) economics. Lag-1 `"KTLQ"` receipts activate at `202+` Mainnet (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`) / `201+` TN-RT (`IsModelDActive(nHeight - 1)`). |
| `UPGRADE_TESTDUMMY` | `"Test_dummy"` | `NO_ACTIVATION_HEIGHT (-1)` | Standard test and upgrade harness placeholder. |

*(Historical note: Prior granular upgrade flags — `UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, and `UPGRADE_POMBL` — were retired and consolidated into these `3` entries in `v2.3.1.0` with zero consensus drift and zero chain reset.)*

---

## 4. Mathematical Projection (25-Year Simulation)

Under the **17 KRISTA + 2.15% Quarterly (~90 days) Decay** model (`period = (nHeight - 2) / 259200`), block rewards and supply growth progress as follows:

* **Launch & Early Consensus Milestones (Blocks 0 – 5,000):**
  - **Blocks 0 – 1:** **0 KRISTA** (Fair Launch — Zero Premine on Mainnet)
  - **Block 200 (Unified `UPGRADE_MODELD` Activation):** **17 KRISTA** per block (`3,383 KRISTA` cumulative gross / `3,146.19 KRISTA` net by Block 200) activates PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2, P2PKH block signatures, Stake Min Depth v2, `10`-seat ADAM/PoMBL cooperative mining, PoBLS coordinator handover, and KTIP-0016 `45/35/20` Model D simultaneously (`nAdamQuorumEnforcementHeight = 200`, `nTreasuryGovernanceStartHeight = 200`). Lag-1 `"KTLQ"` LLMQ quorum receipts activate at Block **`202+` on Mainnet** (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`; `201+` on Testnet/Regtest via `IsModelDActive(nHeight - 1)`), and `600`-block Mainnet PoS stake maturity makes Block 2+ coinbases stake-eligible from Block **`602+`**.
  - **Cumulative Liquidity by Block 5,000 (~42 Hours):** **17 KRISTA** per block (`84,983 KRISTA` cumulative gross / `79,034.19 KRISTA` net -> 18.82 MNs theoretical max)
* **Year 1 (Periods 0–3, Blocks 2 – 1,036,801 [4Q] / ~365d Block 1,051,199):** **17 KRISTA** decaying 2.15% every 259,200 blocks
  - Period Rewards (`0..3`): `17.00` -> `16.6345` -> `16.2769` -> `15.9269 KRISTA` (Avg **16.46 KRISTA**)
  - Annual Production (`4Q`): **17,065,278.04 KRISTA** (`365d`: **17,289,663.35 KRISTA**)
  - Cumulative Supply at Year End (`4Q`): **17,065,278.04 KRISTA** (`8.13%` of Hard Cap)
* **Year 2 (Periods 4–7, Blocks 1,036,802 – 2,073,601 [4Q]):**
  - Average Block Reward: **15.09 KRISTA** (2.15% quarterly reduction steps)
  - Annual Production: **15,644,319.92 KRISTA**
  - Cumulative Supply at Year End: **32,709,597.96 KRISTA** (`15.58%` of Hard Cap)
* **Year 3 (Periods 8–11, Blocks 2,073,602 – 3,110,401 [4Q]):**
  - Average Block Reward: **13.83 KRISTA**
  - Annual Production: **14,341,679.35 KRISTA**
  - Cumulative Supply at Year End: **47,051,277.31 KRISTA** (`22.41%` of Hard Cap)
* **Year 5 (Periods 16–19, Blocks 4,147,202 – 5,184,001 [4Q]):**
  - Average Block Reward: **11.63 KRISTA**
  - Annual Production: **12,052,763.88 KRISTA**
  - Cumulative Supply at Year End: **72,251,545.70 KRISTA** (`34.41%` of Hard Cap)
* **Year 10 (Periods 36–39, Blocks 9,331,202 – 10,368,001 [4Q]):**
  - Average Block Reward: **7.53 KRISTA**
  - Annual Production: **7,803,748.21 KRISTA**
  - Cumulative Supply at Year End: **119,031,925.39 KRISTA** (`56.68%` of Hard Cap)
* **Infinite Horizon:** The total gross minted supply asymptotes to **204,948,837 KRISTA** (`97.59%` of Hard Cap), safely under **210,000,000 KRISTA**, leaving a **5.05M KRISTA (`2.41%`) gap reserve** and ensuring smooth emission for over 45 years without halving shocks.

```
Supply Saturation Projection Graph:
[0] (Genesis) -> [0.085M] (Block 5k) -> [17.07M] (Year 1) -> [32.71M] (Year 2) -> [47.05M] (Year 3) -> [72.25M] (Year 5) -> [119.03M] (Year 10) -> [204.95M] (Asymptote)
```

---

## 5. Why This Model Makes KRISTA Reputable

1. **Deflationary Structure:** Having the total supply locked at a reputable limit like 210 Million ensures that the unit value increases in the long term. The actual supply asymptotes around 204.95M, making it even more scarce.
2. **High Lock-up Rate:** Setting the Masternode collateral to a flat 4,200 KRISTA enables a massive number of active masternodes (20+ for quorums, scaling upwards), locking up circulating supply and narrowing exchange liquidity to drive price appreciation.
3. **Strict 3-Tier Role Separation & Balanced PoW/PoS (`45 / 35 / 20` + `M < 25` Ramp-In):** Directing **`45%`** of steady-state (`M >= 25`) net rewards (`10%` Passive MN [`1.5810 KRISTA`] + `35%` Signer-Only BFT LLMQ [`5.5335 KRISTA`, `35% / N` per `"KTLQ"` signer across dynamic `5 -> 9 -> 11 -> 15` quorums]) plus the `3%` PoS Coordinator share (`0.4743 KRISTA`) to deterministic KTDIP3 Masternode finality—while excluding MNs strictly from the ADAM miner committee—keeps finality and cooperative puzzle mining completely decoupled. Meanwhile, **`35%`** (`5.5335 KRISTA`) feeds the **`10`-seat** non-MN ADAM miner committee (`5` Coin-Lock [`250 KRISTA` CLTV, `17.5%`] + `5` Free Entry [`0 KRISTA` HashX11KVS `15–19 bit` PoW, `17.5%`, cap `150`] at `3.50%` / `0.55335 KRISTA` per solved seat), and during early bootstrap (`M < 25` valid active MNs), `LLMQ_eff = 35% * max(1, M) / 25` shifts the unused LLMQ share 1:1 into ADAM miner seats (`0%` inflation) so latecomers build collateral quickly before joining MN quorums. Finally, **`20%`** (`3.1620 KRISTA` + `100%` tx fees) rewards the Block Producer (`20%` PoW or `17%` Staker [`2.6877 KRISTA`] + `3%` PoS Coordinator [`0.4743 KRISTA`]), decentralizing both hardware hashpower and live `PoL (1x–3x)` staking security.

---

## 6. Code-Level Changes

The finalized `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) consensus implementation is as follows:

1. **Setting the Maximum Supply Limit, Consolidated Upgrades & `rewarddb` Parameters:**
   In [src/chainparams.cpp](../src/chainparams.cpp) and [src/consensus/params.h](../src/consensus/params.h):
   - `consensus.nMaxMoneyOut = 210000000 * COIN;` (`210M` Hard Cap on Mainnet)
   - Consolidated 3-enum `vUpgrades`: `BASE_NETWORK = 0`, `UPGRADE_MODELD = 200` (Mainnet/Testnet/Regtest), `UPGRADE_TESTDUMMY = -1`
   - 3-tier ADAM constants: `ADAM_MODELD_MINERS_COUNT = 10` (`5` Coin-Lock + `5` Free Entry), `nAdamThresholdModelD = 5` (relaxing to `3`), `nAdamQuorumEnforcementHeight = 200`, `nTreasuryGovernanceStartHeight = 200`, `nTreasuryPayoutInterval = 240`
   - KTIP-0015 `rewarddb` parameters: `nRewardFlushNumerator = 21`, `nRewardFlushDenominator = 85` (`4.20000000 KRISTA` Period 0 threshold), `nRewardFlushFloor = COIN / 100` (`0.01 KRISTA`), `nRewardInactivityFlushBlocks = 2880`, `nRewardMinInactivityFlush = 10000` (`0.0001 KRISTA`), `nRewardDustPruneBlocks = 259200`, `nRewardMaxFlushesPerBlock = 16`
2. **Height-Pure `L-1` Block Reward Logic (`17 KRISTA` + `-2.15%` Quarterly Decay):**
   `ComputeDecaySubsidyForPeriod` and `CMasternode::GetBlockValue` in [src/masternode.cpp](../src/masternode.cpp) compute deterministic 128-bit integer decay from Block 2 independently of mutable `nMoneySupply`:
   ```cpp
   static CAmount ComputeDecaySubsidyForPeriod(int period)
   {
       if (period < 0) return 0;

       // 2.15% decay every ~90 days (259,200 blocks) — Deterministic 128-bit Fixed-Point Integer Math
       static const unsigned __int128 FIXED_SCALE = 1000000000000000000ULL; // 10^18
       static const unsigned __int128 DECAY_NUM   = 978500000000000000ULL;  // 0.9785 * 10^18 (-2.15%)
       unsigned __int128 factor = FIXED_SCALE;
       unsigned __int128 base = DECAY_NUM;
       int exp = period;
       while (exp > 0) {
           if (exp & 1) {
               factor = (factor * base + (FIXED_SCALE / 2)) / FIXED_SCALE;
           }
           exp >>= 1;
           if (exp > 0) {
               base = (base * base + (FIXED_SCALE / 2)) / FIXED_SCALE;
           }
       }
       unsigned __int128 rawSubsidy = (unsigned __int128)(17 * COIN) * factor;
       return (CAmount)((rawSubsidy + (FIXED_SCALE / 2)) / FIXED_SCALE);
   }

   CAmount CMasternode::GetBlockValue(int nHeight)
   {
       const Consensus::Params& consensus = Params().GetConsensus();
       CAmount maxMoneyOut = consensus.nMaxMoneyOut;
       if (nHeight < 0 || maxMoneyOut <= 0) return 0;
       if (nHeight == 0) return std::min(17 * COIN, maxMoneyOut);
       if (nHeight == 1) return 0; // Zero premine at Genesis & Block 1; 17 KRISTA starts at Block 2

       // L-1: Height-pure cumulative subsidy calculation (independent of mutable nMoneySupply)
       unsigned __int128 cumEmitted = (unsigned __int128)(17 * COIN);
       if (cumEmitted >= (unsigned __int128)maxMoneyOut) return 0;

       const int blocksSinceStart = nHeight - 2;
       const int fullPeriods = blocksSinceStart / 259200;
       const int remBlocks = blocksSinceStart % 259200;

       for (int p = 0; p < fullPeriods; ++p) {
           const CAmount periodSubsidy = ComputeDecaySubsidyForPeriod(p);
           if (periodSubsidy <= 0) return 0;
           cumEmitted += (unsigned __int128)periodSubsidy * 259200ULL;
           if (cumEmitted >= (unsigned __int128)maxMoneyOut) return 0;
       }

       const CAmount nSubsidy = ComputeDecaySubsidyForPeriod(fullPeriods);
       if (nSubsidy <= 0) return 0;
       cumEmitted += (unsigned __int128)nSubsidy * (unsigned __int128)remBlocks;
       if (cumEmitted >= (unsigned __int128)maxMoneyOut) return 0;

       const CAmount nPriorSupply = (CAmount)cumEmitted;
       if (nPriorSupply + nSubsidy > maxMoneyOut) {
           return maxMoneyOut - nPriorSupply;
       }
       return nSubsidy;
   }
   ```
3. **KTIP-0016 `45 / 35 / 20` Split Ratios & `rewarddb` Accrual:**
   `CMasternode::GetMasternodePayment` in [src/masternode.cpp](../src/masternode.cpp) returns the `10%` passive MN share, while `FillBlockPayee` and `ComputeBlockRewardLedgerAccounting` in [src/masternode-payments.cpp](../src/masternode-payments.cpp) enforce the full `10%` Passive MN + `35%` Signer-Only LLMQ + `35%` 10-Seat ADAM Miners (`5` Coin-Lock + `5` Free Entry) + `20%` Block Producer (`17%` Staker + `3%` PoS Coordinator in PoS) split and route deferred credits into [src/evo/rewardledger.cpp](../src/evo/rewardledger.cpp):
   ```cpp
   CAmount CMasternode::GetMasternodePayment(int nHeight)
   {
       // Model D activates at block 200 on Mainnet, Testnet, and Regtest.
       // Prior bootstrap blocks (2..199) pay 0% passive masternode share.
       if (IsModelDActive(nHeight)) {
           CAmount nBlockValActual = CMasternode::GetBlockValue(nHeight);
           CAmount nTreasurySplit = (nHeight > 1) ? (nBlockValActual * 7 / 100) : 0;
           CAmount nBlockVal = nBlockValActual - nTreasurySplit;
           return nBlockVal * 10 / 100; // 10% MN passive pay (KTIP-0016 Model D) after 7% Treasury split
       }

       return 0;
   }
   ```

---

## 7. Developer Treasury Split, Protocol Burn & KTIP-0015 `rewarddb` Settlement

To secure long-term ecosystem funding without bloating the UTXO set, KristaTech (`v2.6.0.0`) enforces the following settlement architecture from `BASE_NETWORK` (`nHeight >= 1` for UTXO Hygiene & `rewarddb`; `nHeight >= 2` for emission; `nTreasuryGovernanceStartHeight = 200`):

* **Stateless Epoch Base Developer Treasury (`7%`):**
  - **Deduction & Payout Cadence:** `7%` of `GetBlockValue(nHeight)` (`1.19000000 KRISTA`/block in Period 0) is withheld from every block starting at height `2` (`GetBlockBaseTreasurySplit`) and settled cleanly once every **`240`-block epoch** (`nTreasuryPayoutInterval = 240` on Mainnet, `20` Testnet, `10` Regtest; `285.60 KRISTA`/epoch in Period 0) via `GetEpochBaseTreasuryPayout` to the Developer Fund Address (`KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP`; `strTreasuryPubKey` unchanged). Blocks `0` and `1` (zero premine) are exempt.
* **Unclaimed Model D Shares (`50%` Zero-UTXO Burn / `50%` Accrued Treasury):**
  - Starting at Block `200` (`UPGRADE_MODELD`), any unclaimed LLMQ or ADAM miner slot shares (`nUnclaimedPartSplit`) are split **`50%` to an immediate zero-UTXO `OP_RETURN <"KTBRN">` Protocol Burn** (`BuildProtocolBurnScript`, permanently reducing circulating `nMoneySupply` beneath the height-pure `L-1` emission ceiling) and **`50%` to Accrued Treasury** credited to `DeveloperFundAddress()` inside `rewarddb`.
* **KTIP-0015 Deterministic Accrued Reward Ledger (`rewarddb`):**
  - Active from **Block `1`** (`BASE_NETWORK`), `rewarddb` accumulates deferred `scriptPubKey` credits for Passive MN (`10%`), Signer-Only LLMQ (`35%`), 10-Seat ADAM Miner (`35%`), PoS Coordinator (`3%`), and Unclaimed Treasury (`50%` of unclaimed slots) and flushes them as clean, 0-fee UTXOs inside `tx[0]` / `tx[1]` under 1-block-lag FIFO ordering (`SelectFlushesForHeight(nHeight)`):
    - **Emission-Scaled Flush Threshold:** `max(0.01 KRISTA, GetBlockValue(max(2, nHeight)) * 21 / 85)` — **`4.20000000 KRISTA`** in Period 0 (`17.00 * 21 / 85 = 4.20`), decaying proportionally at `-2.15%` per quarter (`4.10970000 KRISTA` in Period 1) down to the `0.01000000 KRISTA` floor.
    - **Inactivity Auto-Flush & Dust Prune:** Balances `>= 0.0001 KRISTA` (`10,000` sat) dormant for **`2,880` blocks (`24h`)** flush automatically; sub-dust balances `< 0.0001 KRISTA` dormant for **`259,200` blocks (`90d`)** are pruned and folded into `OP_RETURN <"KTBRN">`. Hard cap of **`16` flushes per block** (`PoW` producer `20%` + fees and `PoS` staker `17%` + fees settle immediately, folding any matching PoW flush into `vout[0]`).

The `7%` Base Developer Treasury deduction leaves a uniform **`93.0%`** net reward pool across every emission phase (`17.00 -> 15.81000000 KRISTA` during Period 0 [Blocks 2–259,201], and `16.6345 -> 15.47008500 KRISTA` during Period 1 [Blocks 259,202–518,401]).

Under **KTDIP3** (permanently active from Block `1` under `BASE_NETWORK`), masternode passive (`10%`), LLMQ quorum (`35%`), and PoS Coordinator (`3%`) payouts are routed through `AppendDip3OrDirectPayment` to the deterministic `ProRegTx` `scriptPayout` (honoring optional `nOperatorReward` basis-points splits to `scriptOperatorPayout`) inside `rewarddb`, while BFT LLMQ participation scales dynamically (`5 -> 9 -> 11 -> 15` members via `GetTargetQuorumSize`, `floor(2N/3)+1` threshold) with the active deterministic pool.
