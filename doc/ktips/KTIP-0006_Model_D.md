```
KTIP: 0006
Title: Model D Network Upgrade (LLMQ topologies, Deterministic Quorum epoch timing, and verification thresholds)
Author: KristaTech Core Developers
Status: Partially Superseded by KTIP-0016 (v2.3.1.0)
Type: Standard Track (Consensus)
Created: 2026-06-16
```

> [!NOTE]
> **Updated by [KTIP-0015](./KTIP-0015_Reward_Ledger.md) & [KTIP-0016](./KTIP-0016_Role_Separation_Simplification.md) (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`):** The 7 obsolete flags (`UPGRADE_HARDENING_V1..V4`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_ADAM_V2`) were removed and the remaining 15 `UpgradeIndex` entries (including `UPGRADE_UTXO_HYGIENE`, `UPGRADE_POMBL`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_LLMQ_RECEIPT`, and `UPGRADE_REWARD_LEDGER`) were consolidated into **`3` entries** (`BASE_NETWORK` [`ALWAYS_ACTIVE = 0`, Block-1 rules + KTIP-0015 `rewarddb`], **`UPGRADE_MODELD`** [`200` on Mainnet/Testnet/Regtest, absorbing `v12` PoS/PoL, Stake Min Depth v2 `600` confs Mainnet -> PoS `#602+`, `10`-seat ADAM/PoMBL, with lag-1 `"KTLQ"` receipts enforced starting at Block `202+` on Mainnet (`nAdamQuorumEnforcementHeight = 200`, vs. `0` on Testnet/Regtest -> `201+`)], and `UPGRADE_TESTDUMMY`). The 4-tier `15`-seat (`8 MN + 2 Coin-Lock + 3 PoW-Lock + 2 Free`) committee and `10% LLMQ / 60% Validators` split below were superseded by **3-tier role separation** (Masternodes in LLMQ/Passive/Coordinator ONLY [active MN collateral `4,200 KRISTA`, cap `150`, with `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` if `< 5` MNs], PoSe `-5` for `"KTLQ"`/Coord & `+5` ONLY for missed primary Coord [`0` LLMQ non-signer, `120` cooldown]; **`10`-seat** ADAM miner committee = `5 Coin-Lock + 5 Free Entry`, threshold `5` Mainnet/Regtest / `3` Testnet; `10 KRISTA PoW-Lock` deprecated via `bad-txns-powlock-deprecated`) and the steady-state (`M >= 25`) **`45 / 35 / 20` Model D net reward split** (`10%` Passive MN + up to `35%` Signer-Only LLMQ + `35%+` ADAM Miner Committee [`17.5%+` CL + `17.5%+` Free] + `20%` Producer [`17%` PoS Staker + fees immediate; `3%` Coordinator accrued]). When active valid KTDIP3 Masternodes **`M < 25`**, the LLMQ pool scales linearly as **`35% * max(1, M) / 25`** and shifts the unused share 1:1 into the ADAM miner committee with zero extra inflation. Passive MN, LLMQ, ADAM, PoS Coordinator, and unclaimed Treasury shares accrue in `rewarddb` (`4.20 KRISTA` Period 0 threshold / `2,880`-block inactivity flush / max `16` flushes per block).

## Abstract
This proposal specifies the **Model D Network Upgrade**, which marks the transition of the KRISTA network from the initial bootstrap phase to its mature, long-term consensus and economic design. Model D activates Long-Living Masternode Quorums (LLMQs) using deterministic epoch-seed committee selection (`BuildDeterministicQuorum`), enforces compact O(1) BLS12-381 quorum signature validation (`FORMAT_COMPACT_AGG_BLS = 0x02` / `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03`), reduces the active miner registration period to prevent stale/abandoned slots, and enables the final economic block reward split.

## Motivation
During the short PoW bootstrap phase (blocks `1..199` prior to block `200` on Mainnet and Testnet), the KRISTA network initializes coinbase keys and foundational UTXOs without risking network deadlocks due to immature validator pools. 

Model D addresses this by implementing a unified single-phase transition at Block `200` (`1..199` bootstrap $\rightarrow$ Block `200` full Model D + LLMQ + PoMBL):
1. **Bootstrap Phase (`1..199`)**: Passive Masternode (`10%`) and LLMQ (`10%`) payments are set to `0%` prior to Model D (`100%` net Miner on Classic PoW blocks `2..199`, transitioning cleanly at Block `200` into Option A Model D). Prior to Block `200`, quorum signature verification is not yet active ($T = 0$) to allow Classic PoW bootstrap to complete cleanly.
2. **Maturation Phase (Option A Model D, Block `200+`)**: Starting at Block `200` on Mainnet, Testnet, and Regtest, Model D activates LLMQ topologies, expands the ADAM committee to **15 seats (`8 MN + 2 Coin-Lock + 3 PoW-Lock + 2 Free Entry 0 KRISTA`)** with a **`55%` Active MN Coordinator VRF floor**, enforces strict signature verification thresholds (`8`-of-`15` ADAM once `nActiveMasternodes >= 8` under `UPGRADE_HARDENING_V4` Height `1`, falling back to `5` only while `< 8` — plus `2/3` BFT LLMQ threshold `floor(2N/3)+1 ∈ {4, 7, 8, 11}`), and sets the final split to **`10%` Passive MN + `10%` Signer-Only LLMQ (1-block lag) + `20%` Producer (`17%` Staker + `3%` Coordinator in PoS) + `60%` Equal Active Validators (`60% / 15 = 4.00%`/seat)**.

## Specification

### 1. Upgrade Activation Timing
The Model D upgrade (`Consensus::UPGRADE_MODELD`) is activated cleanly alongside `UPGRADE_POMBL`, `UPGRADE_ADAM_V2`, and `UPGRADE_STAKE_MIN_DEPTH_V2` at Block `200`:

| Network | Activation Height | Status |
| --- | --- | --- |
| **Mainnet** | Block 200 | Active |
| **Testnet** | Block 200 | Active |
| **Regtest** | Block 200 | Active |

---

### 2. Long-Living Masternode Quorums (LLMQs) & Deterministic Epoch Selection
Under Model D, the network organizes active, registered masternodes into Long-Living Masternode Quorums (LLMQs) using deterministic epoch-seed committee construction (`BuildDeterministicQuorum` / `quorumEpochInterval` in `src/llmq.cpp`).

* **Quorum Size ($N$)**: Dynamic BFT sizing (`UPGRADE_HARDENING_V1` / `GetTargetQuorumSize` in `src/llmq.cpp`) scales with verified active on-chain Masternodes (`<25` $\rightarrow$ `5`, `25–49` $\rightarrow$ `9`, `50–99` $\rightarrow$ `11`, `>=100` $\rightarrow$ `15`). When `< N` Active Masternodes exist, deficit seats are filled with quota-capped standby candidates (`max 1 Coin-Lock + max 3 Funded PoW-Locks`).
* **Epoch Rotation Interval (`GetActiveQuorum` & `ElectQuorumMembers`, `src/llmq.cpp`)**:
  * **Mainnet (`nHeight >= 200`, `quorumEpochInterval = 100`)**: Once rotation activates at `nHeight >= 200`, `GetActiveQuorum` targets `H` and `ElectQuorumMembers` rotates the deterministic quorum every **`100` blocks**, deriving `seedHeight = (nTargetHeight / 100) * 100 - 1` (intersecting `pindexPrev` with `snapshotList` at `seedHeight - 1`).
  * **Testnet (`nHeight >= 200`, `quorumEpochInterval = 10`)**: Rotates every **`10` blocks** from block `200`, using `seedHeight = (nTargetHeight / 10) * 10 - 1`.
  * **Regtest (`quorumEpochInterval = 10`)**: For `H < 800`, `GetActiveQuorum` anchors `nTargetHeight = max(UPGRADE_MODELD, floor(H / 10) * 10)`; from `H >= 800`, `fRotationActive` enables sliding `H`, and `ElectQuorumMembers` derives `seedHeight = (nTargetHeight / 10) * 10 - 1`.

    $$
    H_{\text{epoch}} = \begin{cases}
    \max\left(\lfloor H / I \rfloor \times I,\; H_{\text{ModelD}}\right) & \text{if } H < H_{\text{rot}} \text{ (Regtest only: } I=10,\; H_{\text{rot}}=800\text{)} \\
    \lfloor H / I \rfloor \times I - 1 & \text{seed height when } H \ge H_{\text{rot}} \text{ (}I=100\text{ Mainnet, } I=10\text{ Testnet/Regtest)}
    \end{cases}
    $$
  
  Where $H$ is the current block height (`nHeight`), $H_{\text{ModelD}}$ is `UPGRADE_MODELD` (`200` on Mainnet/Testnet/Regtest), $I$ is `quorumEpochInterval` (`100` on Mainnet, `10` on Testnet/Regtest), and $H_{\text{rot}} = 200$ on Mainnet/Testnet ($800$ on Regtest).

* **Quorum Election**: Elected members are determined deterministically by sorting all active masternodes using a score derived from the rolling entropy seed of the preceding epoch seed boundary (`seedHeight - 1` `evodb` pre-seed snapshot) and the masternode's collateral outpoint. When fewer than $N$ verified Active Masternodes exist on-chain (`nVerifiedOnChainMNs < N`), all available real Active Masternodes are strictly guaranteed inclusion first, preserving genuine Masternode operator quorum seats. The remaining deficit slots to complete the $N$-member quorum are filled from fallback candidate pools (top Coin-Lock validators, followed by top PoW-Lock validators), with each candidate strictly quota-capped (max 1 Coin-Lock + max 3 Funded PoW-Locks) to maintain Byzantine isolation and prevent any single entity or multi-lock cluster from capturing LLMQ signing.

---

### 3. Quorum Signature Verification Thresholds
Blocks of Version 12 and above contain a compact quorum signature payload `vQuorumSig` (`FORMAT_COMPACT_AGG_BLS = 0x02`, flat 99-byte O(1) aggregated BLS12-381 signature + 15-bit signer mask, or `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03` during P2PK fallback) validating the block header hash (`header.GetHash()`). The verification threshold ($T$) in `CQuorumSignature::Verify(msgHash, quorum, ...)` via `llmq::GetQuorumThreshold(N)` (`src/llmq.cpp`) is calculated as follows:

* **Prior to Model D Activation (`!NetworkUpgradeActive(nHeight, UPGRADE_MODELD)` on Mainnet / Testnet)**:
  Quorum signature verification is bypassed ($T = 0$) to allow bootstrapping before active LLMQ quorums are required.
* **Once Model D is Active (All Networks: Mainnet, Testnet, Regtest)**:
  Under `UPGRADE_HARDENING_V4` (`"Hardening_v4"`, Height `1` across all networks), the threshold is set to a strict dynamic `2/3` BFT supermajority ($\lfloor 2N / 3 \rfloor + 1$):
  
  $$T = \lfloor 2N / 3 \rfloor + 1 \in \{4, 7, 8, 11\}$$
  
  Thus, a strict `2/3` BFT supermajority (`4-of-5`, `7-of-9`, `8-of-11`, or `11-of-15` matching `GetTargetQuorumSize`) of quorum members must sign the block hash across all networks once Model D is active. *(Pre-V4 historical formula: $\lfloor N / 2 \rfloor + 1 \in \{3, 5, 6, 8\}$, i.e., `3-of-5`, `5-of-9`, `6-of-11`, `8-of-15`.)*

---

### 4. Economic Model & Block Reward Splits
Model D enforces the final, sustainable economic split of the block reward. The split structure changes based on the block type:

#### A. Proof-of-Work (PoW) Blocks
For blocks mined via PoW (ADAM cooperative mining), the distributable block reward $R$ (after deducting the 7.0% Developer Treasury) is split as follows under Option A Model D + `UPGRADE_FAIRNESS`:
* **Passive Masternode Reward (10%)**: Distributed to one active Masternode deterministically selected by VRF seed modulo (`seed.GetUint64(0) % vActiveMns.size()` in `GetModelDPassiveMasternodePayee`).
* **Signer-Only LLMQ Reward (10%, 1-Block Lag)**: Divided across the $N \in \{5, 9, 11, 15\}$ quorum slots (`10% / N`) and paid strictly with a **1-block lag** to the active LLMQ members authenticated by the hash-committed `"KTLQ"` `OP_RETURN` quorum receipt (`CQuorumSignature`, `99 B`, committed in `txPayee` under `UPGRADE_LLMQ_RECEIPT` at unified block `201` on Mainnet, Testnet & Regtest [originally `202` Mainnet in `v2.1.1.0`]; pre-upgrade legacy path relied on `prevBlock.vQuorumSig` before witness isolation). Under Option `1A` (`UPGRADE_HARDENING_V4` `M-4` PoSe fairness), LLMQ non-signing incurs **zero (`0`) PoSe penalty** (`-5` recovery applies via header-committed coordinator/committee participation, while `+5` PoSe penalizes missed primary coordinators and silent primary ADAM committee members displaced by standby substitution); unsigned quorum slots forfeit their share (`50%` Burn + `50%` Treasury, remainder included unless all `N/N` sign).
* **Cooperative Participants (60% — Equal `1/15` = `4.00%` per Solved Seat)**: Divided **equally across all 15 committee seats (`8 MN + 2 Coin-Lock + 3 PoW-Lock + 2 Free Entry`)** (`60% / 15 = 4.00%` per solved seat with mandatory 33-byte compressed pubkey, regardless of MN, Coin-Lock, or Open-PoW track). Unsolved/empty seats receive **0%**, and their unclaimed shares (`nUnclaimedPartSplit`) are split **50% to the Automatic Protocol Burn (`nExpectedBurn = nUnclaimedPartSplit / 2`)** and **50% to the Developer Treasury (`nExpectedTreasury = nTreasurySplit + (nUnclaimedPartSplit - nExpectedBurn)`)**.
* **Block Solver / Winner (20% + `nFees` — Full Rescue Reward)**: Paid in full to the winning PoBLS Coordinator (elected via proportional `4,200 : 250 : 10` VRF with **`55%` Active MN floor** under Model D) who proposed the block. When a silent primary validator seat is substituted by a legitimate same-track standby validator at $t \ge 60\text{s}$ (`vAdamMiners[i] != vExpectedMiners[i]`), the standby validator is paid its equal `4.00%` seat share directly out of the 60% Cooperative Participants Pool (`nPartSplitTotal`) without deducting any penalty from the Coordinator's 20% reward (while the displaced primary DIP3 Masternode accrues `+5` PoSe under `M-4`). Primary validators remain protected against opportunistic substitution and omission by: (1) expiration of the primary Coordinator's exclusivity window at $t = 45\text{s}$ (`ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45`, with slot-aligned LLMQ view-change `QUORUM_EQUIVOCATION_GUARD_SECS = 25` & `QUORUM_MIN_SLOT_SETTLE_SECS = 15`, before standby rotation opens at $t = 60\text{s}$), (2) deterministic same-track standby rank ordering (`vStandbyMiners`), and (3) LLMQ `qblockprop` anti-substitution vetoes (`t >= 60s`) plus R35-1 `5s` primary omission vetoes (`mapAdamSolutionFirstSeen >= 5s`) when a primary validator's valid solution is already cached locally.

#### B. Proof-of-Stake (PoS) Blocks
For blocks mined via PoS (dual staking + ADAM cooperative validation), the distributable block reward $R$ is split symmetrically as follows under Option A Model D + `UPGRADE_FAIRNESS`:
* **Passive Masternode Reward (10%)**: Distributed to one active Masternode deterministically selected by VRF seed modulo (`GetModelDPassiveMasternodePayee`).
* **Signer-Only LLMQ Reward (10%, 1-Block Lag)**: Paid strictly to previous block's `"KTLQ"` receipt (`UPGRADE_LLMQ_RECEIPT`) signers (`10% / N`; missed shares split `50%` Burn + `50%` Treasury, zero PoSe penalty).
* **Cooperative Participants (60% — Equal `1/15` = `4.00%` per Solved Seat)**: Paid equally across solved ADAM committee seats (`!vAdamSolutions[i].empty()`, `60% / 15 = 4.00%`), with any unclaimed empty-seat shares split **50% to the Automatic Protocol Burn** (permanently deducted from `nMoneySupply`) and **50% to the Developer Treasury**.
* **PoS Staker (`17% + nFees`) & Signing Coordinator (`3%`)**: Splits the 20% producer share symmetrically between the Staker (`17%` + **`100%` of PoS transaction fees `nFees`**, Pre-Model D `20% + nFees`) and the elected Signing Coordinator (`3%`, Pre-Model D `5%`).

---

### 5. Miner Registration Period (`nRegPeriod`) Reduction
Under legacy consensus rules and on Mainnet, a cooperative miner's registration is valid for a ~24-hour duration to minimize transaction overhead:

$$\text{nRegPeriod}_{\text{Mainnet / Legacy}} = 2880 \text{ blocks}$$

On Testnet and Regtest, to prevent stale or abandoned miners from cluttering the active validator seat list during rapid testing and causing block generation delays, Model D reduces this registration validity period:

$$\text{nRegPeriod}_{\text{Model D (Testnet / Regtest)}} = 100 \text{ blocks}$$

Miners must regularly renew their registration on the blockchain by submitting a miner registration transaction.

## Backward Compatibility
* **Backward Compatibility & UTXO Hygiene (`UPGRADE_UTXO_HYGIENE`, Mainnet & Testnet `1` / Regtest `777`)**: Starting at `UPGRADE_UTXO_HYGIENE` (`v2.1.2.0`, `71004`), intra-block Model D recipient outputs coalesce by `scriptPubKey` (and fold into PoW `vout[0]`), `nProtocolBurnSplit` routes to zero-UTXO `OP_RETURN <"KTBRN">` (`BuildProtocolBurnScript`), and the height-pure `7%` base Developer Treasury (`GetBlockBaseTreasurySplit`) batches deterministically via `GetEpochBaseTreasuryPayout` every `nTreasuryPayoutInterval` (`240` blocks / `2h` on Mainnet as of `v2.1.3.1` [`71006`], with `[2..240]` = `239` blocks = `284.41 KRISTA` on the first Mainnet epoch and `240` blocks = `285.60 KRISTA` thereafter [initially `2,880` / `24h` in `v2.1.2.0`]; `20` Testnet; `10` Regtest), while unclaimed `50%` Treasury / `50%` Burn splits settle per-block when `> 0`.
* Model D rules are triggered cleanly at Block `200` (`UPGRADE_MODELD` + `UPGRADE_POMBL` + `UPGRADE_ADAM_V2` + `UPGRADE_STAKE_MIN_DEPTH_V2` all activate together at block `200` on Mainnet and Testnet; Regtest activates `UPGRADE_MODELD` at `200` and `UPGRADE_POMBL` at `300`; `UPGRADE_HARDENING_V4` activates at height `1` across all networks — immediately enforcing Model D ADAM threshold `8` once `nActiveMasternodes >= 8`, falling back to `5` only while `< 8`, or `3` on Testnet).
* Dynamic `2/3` BFT LLMQ `vQuorumSig` verification (`4-of-5` up to `11-of-15` via `floor(2N/3)+1` under `UPGRADE_HARDENING_V4`; pre-V4 `3-of-5` up to `8-of-15`) and Model D reward splits are bypassed for blocks below `UPGRADE_MODELD`, preserving bootstrap behavior.

## Reference Implementation
* Upgrade activation flags and heights: `src/chainparams.cpp`.
* Quorum signature & `"KTLQ"` receipt logic: `Verify`, `BuildCompactQuorumSignature`, `BuildLlmqReceiptScript`, `ExtractLlmqReceiptFromTx`, and `BuildBestPrevBlockQuorumSignature` in `src/llmq.cpp`.
* Deterministic quorum epoch scheduling: `BuildDeterministicQuorum` & `GetActiveQuorum` in `src/llmq.cpp`.
* Reward splitting, lag-1 receipt, burn & epoch treasury logic: `BuildProtocolBurnScript`, `IsUtxoHygieneActive`, `GetEpochBaseTreasuryPayout`, `GetExpectedBlockMintLimit`, `IsLlmqReceiptRequired`, `ComputeModelDLlmqPayments`, `FillBlockPayee`, `IsBlockPayeeValid`, and `ComputeModelDValidatorSeatPayments` in `src/masternode-payments.cpp`, `GetMasternodePayment` in `src/masternode.cpp`, `src/main.cpp`, `src/miner.cpp`, and `src/wallet/wallet.cpp`.
* Miner registration expiration check: `GetAdamMinerPool` in `src/adam/adam_registration.cpp`.
