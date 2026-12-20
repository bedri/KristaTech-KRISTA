# A Decentralized Approach Model (ADAM) for Solving PoW Puzzles of Blockchains to Decentralize Network Hash Power and Reward Distribution

**Bedri Özgür Güler**  
*bedriguler@gmail.com*  

---

> [!NOTE]  
> *This paper presents the conceptual framework and actual production implementation of the ADAM (A Decentralized Approach Model) consensus mechanism. Originally drafted for Ravencoin's algorithm discussions, the model has been fully implemented and adapted for the KristaTech blockchain (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`). Genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` remain strictly unchanged across upgrades (zero chain reset).*

---

## Abstract

In this paper, we analyze the source of hash power centralization in Proof-of-Work (PoW) consensus blockchains, where Application-Specific Integrated Circuits (ASICs) and Field-Programmable Gate Arrays (FPGAs) dominate block production. We propose a decentralized approach model (ADAM) that replaces the traditional "hash power race" with a cooperative, distributed problem-solving model. By electing a random pool of miners and a coordinator for each block slot, distributing lightweight parallelized PoW puzzles, and using a sequential hashing chain to generate the block hash, ADAM ensures that building ASICs is economically infeasible. Additionally, we integrate this model with Proof-of-Stake (PoS) to create a secure, dual-signature hybrid consensus topology.

---

## 1. Introduction

Satoshi Nakamoto’s original Bitcoin protocol [1] relies on a competitive race where multiple parties solve a double-SHA256 PoW puzzle. The first party to publish a valid solution receives the block reward. This competitive dynamic inherently rewards scale: the more hash power a miner controls, the higher their probability of winning the block reward. 

This race quickly transitioned from CPUs to GPUs, then to FPGAs, and finally to ASICs. Various projects attempt to design "ASIC-resistant" algorithms by increasing memory requirements or dynamically changing the hashing sequence (e.g., X16R) [2]. However, once a cryptocurrency reaches a high enough valuation, developing custom ASICs becomes highly profitable, leading to the inevitable centralization of network hash power.

Hash power centralization poses severe risks:
1. **51% Attacks**: Single entities or cartels controlling dominant pools can rewrite transaction history.
2. **Economic Exclusion**: Retail miners using commodity hardware (CPUs/GPUs) are priced out, reducing network distribution.
3. **ECOLOGICAL WASTE**: Massive amounts of energy are wasted by competing miners whose solutions are discarded because they did not win the race.

ADAM (A Decentralized Approach Model) solves these problems by replacing the "competitive race" with a **cooperative distribution of hash power and rewards** among randomly selected nodes.

---

## 2. A Decentralized Approach Model (ADAM)

### Motivation
The primary motivation of ADAM is to democratize mining by dividing a complex consensus puzzle into simpler, parallelized partial problems, distributing them to a group of nodes elected by network consensus, and combining their proofs into a single cooperative block validation.

ADAM solves three critical problems:
1. **ASIC Domination**: Because the subset of eligible miners changes randomly for each block, and the required hashing algorithms are dynamically assigned, static ASIC designs cannot achieve a dominant competitive advantage.
2. **Energy Efficiency**: Instead of the entire network racing and wasting electricity, only the elected miners perform work for a given block slot.
3. **Wealth Distribution**: Block rewards are shared among all participants in the cooperative round (the elected miners and the coordinator), achieving an "equal pay for equal work" distribution.

---

## 3. Mathematical Formulation

To bridge the theoretical concept of cooperative problem solving with the actual blockchain code, we present both the abstract operator formulation and its concrete production implementation.

### 3.1. Theoretical Framework (Cryptographic Function Composition)

We define a classical mathematical framework using cryptographic function composition to represent block header states and cooperative hashing operations.

#### 1. Block Header Representation
Let $B(q, s)$ represent the serialized state of a block header, parameterized by the nonce $q$ and the `extraNonce` $s$ in the coinbase transaction (which is cryptographically committed to by the block's Merkle root). For simplicity, we denote the block state as $B$, or $B_k$ when customized for the $k$-th miner.

#### 2. Hashing Operations
Applying a hashing function $H$ (such as SHA-256 or X11) to a block header state is defined as:

$$
H(B(q, s)) = \text{hash}(B(q, s)) \in \lbrace 0, 1 \rbrace^{256}
$$

where $H$ can represent a single hashing algorithm or a chained sequence of distinct algorithms.

#### 3. The Theoretical Cooperative Problem
The cooperative validation model divides the target Proof-of-Work (PoW) puzzle into $N$ parallel sub-problems, each solved by an elected miner $i \in \lbrace 1, \dots, N \rbrace$:

$$h_i = H_i(C_i(q_i))$$

where:
* $N$ is the size of the elected miner pool.
* $H_i$ is the specific hashing function permuted and assigned to miner $i$.
* $C_i(q_i)$ represents the customized puzzle challenge for miner $i$, incorporating the block's rolling seed, the miner's public key, and their private nonce $q_i$.
* $h_i$ is the lightweight puzzle hash solution computed by miner $i$ below their individual difficulty target.

#### 4. Cryptographic Binding (Chaining Composition)
To bind the block header cryptographically to the work of all elected miners, we define a sequential, non-linear composition function $\mathcal{F}$ over the block header $B$:

$$H_{\text{block}} = \mathcal{F}(B) = \mathcal{H}_N \circ \mathcal{H}_{N-1} \circ \dots \circ \mathcal{H}_1(B)$$

where each step $\mathcal{H}_i$ is a composition function parameterized by the algorithm permutations and coprime multipliers $m_i$ derived from the previous state:

$$\mathcal{H}_i(X) = \left( H_i^{(1)}\left( H_i^{(2)}\left( H_i^{(3)}(X) \times (i + 1) \right) \times (i + 1) \right) \times m_i \right) \pmod{2^{256}}$$

This sequential chaining ensures that the block hash $H_{\text{block}}$ is valid if and only if every single elected miner $i$ has completed their corresponding lightweight PoW puzzle. Altering or omitting any contribution breaks the chain, rendering the final block hash invalid.

---

### 3.2. Implemented Production Mathematics (KristaTech Blockchain)

In a live blockchain database, floating-point representations and sum-of-product hashes are difficult to validate deterministically across distributed nodes. To solve this, the KristaTech (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`) production codebase implements the theoretical linear combination using two concrete structures: **Lightweight PoW Puzzles** and a **Stateless Hashing Chain**.

#### 1. Lightweight Puzzle Solving
Each elected committee miner $i \in \lbrace 0, \dots, N-1 \rbrace$ (across the `10`-seat KTIP-0016 miner committee: `5` Coin-Lock + `5` Free Entry) must prove they performed work by solving a lightweight puzzle over the serialized input $\text{Challenge}_i = \text{Seed}_H \mathbin{\Vert} \text{len}(\text{MinerPubKey}_i) \mathbin{\Vert} \text{MinerPubKey}_i \mathbin{\Vert} \text{Nonce}_i$:

$$\text{PuzzleHash}_i = \text{algo1}\left( (\text{minerIdx} + 1) \times \text{algo2}\left( (\text{minerIdx} + 1) \times \text{algo3}(\text{Challenge}_i) \right) \right) \pmod{2^{256}}$$

Subject to the target difficulty limit:

$$\text{PuzzleHash}_i \le \text{scaledTarget}$$

where:
* $\text{Seed}_H$ is the rolling VRF seed for the current block height.
* $\text{MinerPubKey}_i$ is the mandatory 33-byte compressed public key of the elected miner (`VerifyAdamSolution`).
* The starting difficulty target limit (`powLimit`) is set to `~UINT256_ZERO >> 20` on Mainnet and Testnet (equivalent to `0x1e0ffff0`). This prevents microsecond blocks and consensus splits during genesis bootstrapping.
* $\text{scaledTarget} = \min(\text{Target} \ll \text{nAdamDifficultyShiftV2}, \text{powLimit})$ on Mainnet and Testnet, with $\text{nAdamDifficultyShiftV2} = 6$ (a $2^6 = 64\times$ relaxation ensuring puzzles remain lightweight within the 30-second target block spacing; Regtest disables the PoW target check via `fCheckTarget = !Params().IsRegTestNet()`).

The hashing algorithm triple $(\text{algo1}, \text{algo2}, \text{algo3})$ is dynamically assigned by $\text{GetAdam3PermutationAlgos}(\text{hashPrevBlock}, \text{MinerPubKey}_i)$ from the uniform pool `kUniformAlgos` of **17 single-pass energy-efficient algorithms** (excluding asymmetric `HashX11KVS`, `algo 11`, which is reserved for Adaptive Registration PoW; historical pre-fairness prototypes used 18 algorithms and `4,896` permutations). In unified `UPGRADE_MODELD` **Standard Mode (`nVersion == 12`, active at Block `200` across Mainnet, Testnet, and Regtest)**, this produces $17 \times 16 \times 15 = \mathbf{4,080}$ distinct 3-algorithm permutations per miner. *(Legacy Version 11 single-pass fallback mode and the earlier `nAdamDifficultyShiftV1 = 10` stage were retired under the consolidated `v2.3.1.0` `UPGRADE_MODELD` epoch.)*

#### 2. Stateless Hashing Chain (Block Hashing)
To bind the block header cryptographically to the work of all elected miners, the block hash ($H_{\text{block}}$) is computed by sequentially chaining the hashing operations of all elected miners. 

For a serialized block header $S$ (`SER_GETHASH` excluding `vAdamCoordinatorSig` and `vQuorumSig`):
1. For each round $i \in \lbrace 0, \dots, M-1 \rbrace$, `CBlockHeader::GetHash()` for `nVersion >= 12` executes $M = \text{vAdamMiners.size()}$ rounds sequentially in 3-permutation mode (covering all **10** KTIP-0016 Model D miner committee seats). For each round $i$, an odd coprime multiplier $m_i$ preserves hash entropy:

   $$\text{roundHash}_i = \text{Hash}\left(\text{hashPrevBlock} \mathbin{\Vert} i\right)$$

   $$m_i = \max\left(\text{roundHash}_i[0] \mid 1, 3\right)$$

2. Each round $i$ evaluates the 3-permutation chain $\text{GetAdam3PermutationAlgos}(\text{hashPrevBlock}, \text{vAdamMiners}[i])$:
   - **Round 0**:
     * Derive $\text{algo1}$, $\text{algo2}$, and $\text{algo3}$ for miner $0$.
     * Compute:

       $$H_0^{(3)} = \text{CalculateAdamPuzzleHash}(\text{algo3}, S)$$

       $$H_0^{(2)} = \text{CalculateAdamPuzzleHash}\left(\text{algo2}, \left( H_0^{(3)} \times 1 \right) \pmod{2^{256}}\right)$$

       $$H_0 = \text{CalculateAdamPuzzleHash}\left(\text{algo1}, \left( H_0^{(2)} \times 1 \right) \pmod{2^{256}}\right)$$

     * Apply multiplier:

       $$H_{\text{prev}} = (H_0 \times m_0) \pmod{2^{256}}$$

   - **Round $i > 0$**:
     * Derive $\text{algo1}$, $\text{algo2}$, and $\text{algo3}$ for miner $i$.
     * Compute:

       $$H_i^{(3)} = \text{CalculateAdamPuzzleHash}(\text{algo3}, H_{\text{prev}})$$

       $$H_i^{(2)} = \text{CalculateAdamPuzzleHash}\left(\text{algo2}, \left( H_i^{(3)} \times (i + 1) \right) \pmod{2^{256}}\right)$$

       $$H_i = \text{CalculateAdamPuzzleHash}\left(\text{algo1}, \left( H_i^{(2)} \times (i + 1) \right) \pmod{2^{256}}\right)$$

     * Apply multiplier:

       $$H_{\text{prev}} = (H_i \times m_i) \pmod{2^{256}}$$

3. The final output is the block hash:

   $$H_{\text{block}} = H_{\text{prev}}$$

This sequential, non-linear hashing chain enforces that a block is only valid if it contains the correct mathematical signature of all cooperative mining rounds.

---

## 4. The Implemented Production Pipeline

The `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) consensus flow is structured as a **Cooperative Hybrid Round** governed by a consolidated 3-entry `Consensus::UpgradeIndex`:
1. `BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0`): Base network plus permanent Block-1 rules (`nHeight >= 1` directly), enabling SegWit/Taproot (`BIP-141/143/144/173/341/350`, `NODE_WITNESS`, `wtxid` compact blocks), UTXO Hygiene (`OP_RETURN <"KTBRN">` zero-UTXO burn and `240`-block epoch base treasury), Adaptive Registration PoW (`HashX11KVS` `15-19` bit Mainnet / `12-16` Testnet / `8-12` Regtest, `20`-block challenge freshness, `240`-block lease, pool cap 150), KTDIP3 Deterministic Masternodes (`protx`, `v3` multi-payee `1..5` payees $\ge 2000$ bps, `MAX_PROTX_PAYLOAD_SCRIPT_SIZE = 2048`, BLS12-381), KTIP-0013 Trustless Shared Masternodes (`OP_CTV`, `MuSig2`, BIP-371/373 PSBT, Instant Coop Exit `COOP_EXIT_SEQUENCE = 0xfffffffd`, P2P `shmnoffer 71011`, `shmnjoin`/`shmnocancel 71013`), and KTIP-0015 Deterministic Accrued Reward Ledger (`rewarddb`).
2. `UPGRADE_MODELD` (`"ModelD"`, height `200` on Mainnet, Testnet, and Regtest): Unified Block-200 Hybrid Transition Epoch absorbing PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2, P2PKH block signatures, Stake Min Depth v2 (`600` confs Mainnet -> PoS live at `#602+` from Block 2 first coinbase; `30` Testnet; `2` Regtest), `10`-seat ADAM/PoMBL cooperative mining, PoBLS coordinator handover, and KTIP-0016 Model D (`45/35/20`) economics. Lag-1 `"KTLQ"` LLMQ quorum receipts activate at `202+` on Mainnet (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`) and `201+` on Testnet/Regtest (`UPGRADE_MODELD + 1`, `IsModelDActive(nHeight - 1)`) when `>= 5` Active MNs exist; `nAdamQuorumEnforcementHeight = 200` (Mainnet; `0` Testnet/Regtest) and `nTreasuryGovernanceStartHeight = 200` (Mainnet/Testnet; `100` Regtest).
3. `UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NO_ACTIVATION_HEIGHT = -1`): Standard test/upgrade harness placeholder.

*(Historical evolution note: Earlier granular `UpgradeIndex` flags—such as `UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, and `UPGRADE_POMBL`—were consolidated into `BASE_NETWORK` and `UPGRADE_MODELD` and removed from `Consensus::UpgradeIndex` in `v2.3.1.0`.)*

```mermaid
graph TD
    %% Pool Construction (KTIP-0016 Strict 3-Tier Role Separation)
    subgraph Pool_Construction ["1. Strict 3-Tier Role-Separated Pool (GetAdamMinerPool)"]
        A1["Active KTDIP3 Masternodes (4,200 KRISTA) - LLMQ, Passive & Coordinator Only"]
        A2["Coin-Lock Miners (250 KRISTA CLTV, 100+ conf, BLS+PoP Pin)"]
        A3["Free Entry Miners (0 KRISTA HashX11KVS 15-19b, cap 150, BLS+PoP Pin)"]
        A4["Bootstrap Keys (Blocks 1..199, Height < 2,500 Mainnet)"]
        A2 --> MPool["minerPool (Masternodes Strictly Excluded)"]
        A3 --> MPool
        A4 --> MPool
    end

    %% Validation & Seed Calculation
    A1 --> B0["Rolling Seed: Seed_H = Hash(Seed_H-1 || VRFProof_H-1)"]
    MPool --> B{"minerPool Size >= Effective Threshold?"}
    B -- "No" --> C["Selection Fails (Block Deferral)"]
    B -- "Yes" --> B0

    %% Coordinator Selection (Uniform Active MN V6) & 10-Seat Committee
    B0 --> E{"Active KTDIP3 Masternodes > 0?"}
    E -- "Yes (Normal Operation)" --> F1["Uniform Draw over Matured Active MNs (100-Block Maturity, ADAM_MN_COORD_V6)"]
    E -- "No (0-MN Cold Start / Regtest)" --> G1["Fallback Coordinator from minerPool (Coin-Lock -> Bootstrap -> Free Entry)"]

    F1 --> H0["ElectDualTrackValidators on minerPool (UPGRADE_MODELD >= 200)"]
    G1 --> H0
    H0 --> H1["10-Seat ADAM Miner Committee (5 Coin-Lock + 5 Free Entry, Bidirectional Spillover)"]

    %% Execution Phase
    H1 --> H["Miners Solve 17-Algo 3-Perm PoW Puzzles (nVersion 12, 33B Compressed Keys, Shift 6)"]
    H --> I["Coordinator Aggregates Solutions (3,000 ms Grace; PoBLS Fallback >=45s; Standby >=60s)"]
    F1 --> I
    G1 --> I

    I --> J{"Valid Solutions >= Effective Threshold? (5/10 Mainnet & Regtest, 3/10 Testnet; Relax >=120s -> 3)"}
    J -- "No" --> K["Defer / PoBLS Fallback (>=45s), Standby (>=60s) & Relaxation (>=120s)"]

    J -- "Yes" --> L["Coordinator Signs VRFProof & Block Header (vAdamCoordinatorSig)"]
    L -- "PoW Block" --> M1["PoW Producer: 20% Net + 100% Tx Fees (Immediate vout[0])"]
    L -- "PoS Block (Live PoL 1x-3x, Depth >=600 Mainnet)" --> M2["Staker Signs vchBlockSig: 17% Net + 100% Fees | PoS Coord: 3% Net (rewarddb)"]
    M1 --> Q1["BFT LLMQ vQuorumSig (5->9->11->15; floor(2N/3)+1; 25s Guard + 15s Settle; 5s Omission Veto)"]
    M2 --> Q1
    Q1 --> N1["Finalized KTIP-0016 Block (93% Net after 7% 240-Block Base Treasury): 10% Passive MN + 35% Signer-Only Lag-1 KTLQ (202+ MN / 201+ TN-RT) + 35% Miner Committee (10x 3.50%) + 20% Producer; Deferred via rewarddb; Unclaimed 50% KTBRN Burn + 50% Treasury"]
```

### 1. Active Node Pool & KTIP-0016 3-Tier Role Separation (`0 -> 250 -> 4,200 KRISTA`)
The pool of active participants (`GetAdamMinerPool()`) enforces strict role separation across three distinct economic tiers (`0 -> 250 -> 4,200 KRISTA`):
* **Tier 1 — Deterministic Masternodes (`4,200 KRISTA`, KTDIP3 `evodb`)**: Registered via `protx` with unspent `4,200 KRISTA` collateral and BLS12-381 operator keys. Masternodes are **strictly excluded from the ADAM miner committee** (`SelectAdamNodes` excludes `masternodeKeys` from `minerPool`). They participate exclusively in dynamic `5 -> 9 -> 11 -> 15` BFT LLMQ signing, Passive MN selection, and PoBLS Coordinator duties.
* **Dual-Path Miner Registration (`minerPool`)**: Non-MN miners register using one of two tracks, and every Coin-Lock or Free Entry registration output MUST prepend **`<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP`** verified via `CheckRegistrationBlsBinding` (`bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls`), persisted in LevelDB `"adamregcache_v5"` with fork-aware `PinnedBLSEntry` tracking `blockHash` and active-chain predicate, and subject to **`ADAM_VRF_KEY_MATURITY = 100` blocks** before entering matured cold-start VRF priority:
  * **Tier 2 — Coin-Lock Registration (`250 KRISTA`)**: Requires locking at least `250 KRISTA` (`MINER_REGISTRATION_LOCK_AMOUNT = 250 * COIN`) in a CLTV registration output (`MatchCoinLockRegistration`) funded by inputs with $\ge 100$ confirmations (`ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100`) for a lock time of at least `nRegPeriod` blocks (limited to `1` output/tx, `1` tx/block [`ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1`], and `1` active seat per wallet; allocated `5` dedicated seats in the `10`-seat ADAM miner committee).
  * **Tier 3 — Free Entry Registration (`0 KRISTA`, Zero-Coin PoW)**: Always open and permissionless (`5` permanent seats in the `10`-seat ADAM miner committee). Requires solving an out-of-band `HashX11KVS` challenge mapped to `Hash(challenge || blsPubKey)` under `"KRZC"` / `"SYBILV4"` (`BuildZeroCoinRegistrationHeaderPrefix`), submitted in a `0 KRISTA` single-output transaction (`1` tx/block) with adaptive leading-zero bits (**`15-19` bits on Mainnet** / `12-16` Testnet / `8-12` Regtest via `GetBasePoWLeadingZeroBits` + `GetAdaptivePoWExtraBits` scaling at `<15`, `15..34`, `35..69`, `70..109`, `>=110` active keys), **`20`-block challenge freshness** (`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3 = 20`, active from Block `1`), **`240`-block lease** (`ADAM_ZEROCOIN_POW_REG_PERIOD_V2 = 240` on Mainnet; `50` blocks post-Model-D on Testnet/Regtest), and pool cap **`150`** (`MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150`).
  * **Deprecation & Removal of `10 KRISTA` PoW-Lock**: The legacy `10 KRISTA` PoW-Lock registration tier has been permanently removed in `v2.3.1.0`. Any non-zero `MatchPoWLockRegistration` output is rejected unconditionally with **`"bad-txns-powlock-deprecated"`** across consensus, mempool, miner, RPC, and Qt (`MatchPoWLockRegistration` is retained solely for `0 KRISTA` Free Entry outputs).
* **Registration Period (`nRegPeriod`)**: The validity period for Coin-Lock registration is `2,880` blocks on Mainnet, and `2,880` blocks on Testnet/Regtest initially (reduced to `100` blocks once `UPGRADE_MODELD` is active).
* **Genesis Bootstrapping (Bootstrap Miner Key Pool)**: To prevent chain stalls during early bootstrapping before explicit non-MN miner registrations fill `minerPool`:
  * **Mainnet**: While block height is below `nAdamBootstrapLimit` (`2,500` blocks), the pool admits public keys of block producers from blocks `1..199` up to `GetAdamMinersCount + 2` (`12`) non-MN keys when explicit non-MN registrations are below that threshold.
  * **Testnet**: While block height is below `nAdamBootstrapLimit` (`100,000` blocks), the pool automatically admits public keys of block producers from blocks `1..199`.
  * **Regtest**: `nAdamBootstrapLimit = 1,000` blocks, and the pool automatically includes `20` deterministic bootstrap public keys (`0..19`) to facilitate automated testing across the `10`-seat Model D committee, Coordinator, and standby slots.
  * Across Mainnet, Testnet, and Regtest, `UPGRADE_MODELD` activates uniformly at Block **`200`**.

### 2. Deterministic Leader Election (SSLE) & `10`-Seat Dual-Track Quotas
For each block height $H$ where `IsAdamActive(nHeight, consensus)` (`Consensus::UPGRADE_MODELD`, height `200` across Mainnet, Testnet, and Regtest) is active, the network uses a deterministic single secret leader election (SSLE) algorithm (`SelectAdamNodes`).
* The roll uses a rolling seed:

  $$\text{Seed}_H = \text{Hash}\left(\text{Seed}_{H-1} \mathbin{\Vert} \text{VRFProof}_{H-1}\right)$$

* Each eligible miner in `minerPool` is ranked:

  $$\text{Rank}_i = \text{Hash}\left(\text{Seed}_H \mathbin{\Vert} \text{PubKey}_i\right)$$

* **KTIP-0016 Role-Separated Election (`SelectAdamNodes` & `ElectDualTrackValidators`)**:
  - **Strict Masternode Exclusion**: `SelectAdamNodes` removes all `masternodeKeys` from `minerPool` before electing the miner committee.
  - **Uniform Active Masternode Coordinator (`ADAM_MN_COORD_V6`) & PoBLS Fallback**: Whenever any Active KTDIP3 Masternode exists (`!masternodeKeys.empty()`), `SelectAdamNodes` draws the Primary Coordinator **uniformly** over matured Active MNs continuously unrotated for $\ge$ **`ADAM_VRF_KEY_MATURITY = 100` blocks** (`nOperatorKeyHeight` / `nRegisteredHeight`, falling back to all Active MNs only if none are matured; while `consensus.nProUpRegCooldownBlocks = 100` gates `ProUpRegTx` operator BLS rotations via `bad-proupreg-cooldown`) using:

    $$\text{SHA256D}(\text{Seed}_H \mathbin{\Vert} \text{"ADAM\_MN\_COORD\_V6"}) \bmod |\text{drawMns}|$$

    If the Primary Coordinator fails to produce/co-sign within **`45s`** (`ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45`), `GetAdamFallbackCoordinatorCandidates` generates deterministic PoBLS fallback candidates over all remaining Active Masternodes (whenever `>= 2` MNs exist; falling back to `minerPool` only when `< 2` MNs exist), ranked by XOR distance (`RankValidatorsByPoBLSDistance` / `GetAdamFallbackCoordinatorForSlot`) across `30s` rotation slots (`ADAM_FALLBACK_COORDINATOR_SLOT_SECS = 30`). Only when **0** Active Masternodes exist (cold-start / Regtest) does `SelectAdamNodes` elect a fallback Coordinator from `minerPool` in priority order: matured Coin-Lock $\to$ Coin-Lock $\to$ Bootstrap $\to$ Zero-Coin Free Entry.
  - **`10`-Seat Dual-Track Miner Committee (`5` Coin-Lock + `5` Free Entry with Bidirectional Spillover)**: On `minerPool` (excluding `excludedCoord` only during `0`-MN cold-start fallback when `minerPool.size() > 10`), `ElectDualTrackValidators` elects **`ADAM_MODELD_MINERS_COUNT = 10`** committee seats partitioned into two dedicated tracks:
    - **Track 1 — Coin-Lock (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5` seats, `17.5%` net pool)**: Reserved for `250 KRISTA` CLTV-locked miners (`AutoRegisterMiner` also auto-selects Coin-Lock only when renewing an existing Coin-Lock seat or when active + mempool Coin-Lock registrations are `< 5`).
    - **Track 2 — Free Entry (`ADAM_MODELD_FREE_TRACK_QUOTA = 5` seats, `17.5%` net pool)**: Permanent permissionless seats allocated to `0 KRISTA` Free Entry Zero-Coin PoW (`HashX11KVS`, `15-19` bit Mainnet, cap 150, `20`-block challenge freshness, `240`-block lease) and Block `1..199` bootstrap keys while within `nAdamBootstrapLimit`.
    - **Bidirectional Spillover & Equal Pay**: If either track has fewer available candidates than its quota (`< 5` Coin-Lock or `< 5` Free Entry), remaining seats up to `10` spill over bidirectionally to the other track (extra Coin-Lock candidates first if Free Entry is under-populated, then extra Free Entry candidates if Coin-Lock is under-populated). Regardless of track, every solved committee seat earns the **exact same equal share** (`35% / 10 = 3.50%` of the net block reward = `0.55335000 KRISTA` in Period 0).

* **Standard Mode (Block Version 12)**: Under consolidated `v2.6.0.0`, `UPGRADE_MODELD` activates deterministically at height **`200`** across Mainnet, Testnet, and Regtest, enforcing `nVersion == 12`, the `10`-seat miner committee, and 1 distinct Coordinator (`CBlockHeader::GetHash()` runs $M = \text{vAdamMiners.size()}$ sequential 3-permutation rounds). *(Legacy Version 11 Fallback Mode and historical 11-seat / 15-seat committee layouts are no longer active `UpgradeIndex` consensus branches.)*

### 3. Solving Phase (Lightweight PoW)
Elected committee miners solve the lightweight 3-permutation PoW puzzle and broadcast their partial solution over the P2P network (`ADAMSOL`, synced up to `MAX_ADAMSOL_SYNC_PER_PEER = 32` cached tip solutions on `VERACK` and rebroadcast every `60s` while stalled). The solution contains:
* `nNonce`: The 32-bit nonce that solves the puzzle.
* `vchSig`: The miner's cryptographic signature on the solved `puzzleHash`, verified via `VerifyAdamOrDip3Signature` (which enforces pure operator BLS `blsPubKeyOperator` with empty `ecdsaSig` for KTDIP3 Masternodes in Coordinator/LLMQ roles, and registration-pinned BLS12-381 alongside `VerifyBLSWithECDSAFallback` for Coin-Lock and Free Entry committee miners).

### 4. Orphan Solution Cache
To prevent block assembly stalls caused by network propagation latency, nodes cache solutions received out of order (`mapOrphanAdamSolutions`). When a node receives a puzzle solution for a block height whose predecessor is not yet processed, it holds it in the orphan cache and processes it once the predecessor block is added to the block index.

### 5. Aggregation, Verification Quorum, Standby Handover & Time-Relaxed Threshold
The Coordinator aggregates the committee solutions. To prevent sabotage or offline node issues, the network enforces a baseline quorum threshold ($T = \text{GetAdamThreshold}(nHeight)$):
* **Committee Quorum Threshold (`nAdamThresholdModelD`)**: Requires **`5` of `10`** valid committee solutions on **Mainnet and Regtest** (`3` of `10` on **Testnet**), enforced from `nAdamQuorumEnforcementHeight` (`200` on Mainnet, `0` on Testnet/Regtest).
* **Standby Validator Seat Handover ($t \ge 60\text{s}$)**: If primary committee seats remain silent for `nTimeElapsed >= 60s` (`ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS = 60`, advancing in `ADAM_COMMITTEE_FALLBACK_SLOT_SECS = 30` slots), `ResolveAdamCommitteeForTime` / `ValidateAdamCommitteeForTime` allow the active Coordinator to replace unsolved primary seats strictly with same-track standby candidates (`Coin-Lock -> Coin-Lock`, `Free Entry -> Free Entry`, using standby indices `10 + s` from `vStandbyMiners`) in sequential rank order verified against the block's `CCoinsViewCache* pView`.
* **Time-Relaxed Quorum Threshold ($t \ge 120\text{s}$)**: If the committee still cannot reach $T$, `GetAdamEffectiveThreshold(nHeight, nTimeElapsed)` relaxes the threshold by `1` every `60s` (`ADAM_THRESHOLD_RELAXATION_SLOT_SECS = 60`) starting at $t = 120\text{s}$ (`ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS = 120`) down to **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`** on Mainnet and Regtest (remaining `3` on Testnet).
* **KTIP-0016 Model D (`45 / 35 / 20`) Split, BFT LLMQ, On-Chain PoSe & KTIP-0015 `rewarddb`**: Starting at Block `200` (`UPGRADE_MODELD`, `IsAdamValidatorSplitActive`), Period 0 gross block reward is `17.00000000 KRISTA` (`-2.15%` decay every `259,200` blocks; `2,880` blocks/day at `30s` spacing). After the **`7%`** stateless `240`-block epoch Base Treasury (`1.19000000 KRISTA`/block in Period 0), the **`93%` Net Pool (`15.81000000 KRISTA`/block)** is distributed **`45 / 35 / 20`**:
  - **Passive Masternode (`10.00%` of Net Pool)**: `1.58100000 KRISTA`/block (`4,553.28 KRISTA`/day), accrued in `rewarddb`.
  - **Signer-Only Lag-1 LLMQ Quorum (`35.00%` of Net Pool)**: `5.53350000 KRISTA`/block (`15,936.48 KRISTA`/day), split equally as **`35% / N` per verified `"KTLQ"` signer** and accrued in `rewarddb`. Quorum size $N$ scales dynamically with active KTDIP3 Masternodes across **`5 -> 9 -> 11 -> 15`** (`<25`, `25..49`, `50..99`, `>=100` MNs) with BFT supermajority `floor(2N/3)+1` (`4-of-5`, `7-of-9`, `8-of-11`, `11-of-15` via `llmq::GetQuorumThreshold(N)`). During early-MN ramp-in when $M < \text{MODEL\_D\_LLMQ\_RAMP\_MNS} = 25$, LLMQ share scales as $35\% \cdot \max(1, M) / 25$ and the unused portion shifts 1:1 to ADAM miners. Lag-1 `"KTLQ"` receipts (`OP_RETURN <"KTLQ" || CQuorumSignature>`) activate at `202+` on Mainnet (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`) and `201+` on Testnet/Regtest (`UPGRADE_MODELD + 1`, `IsModelDActive(nHeight - 1)`) when `>= 5` Active MNs exist (while `< 5`-MN bootstrap fallback caps Coin-Lock fallback seats at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2`). Quorum signing enforces slot-aligned `QUORUM_EQUIVOCATION_GUARD_SECS = 25`, `QUORUM_MIN_SLOT_SETTLE_SECS = 15`, `QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90` (`ComputeQuorumProposalSlot`), and `qblockprop` `5s` primary solution & prev-block LLMQ signer omission vetoes.
  - **ADAM Miner Committee (`35.00%` of Net Pool)**: `5.53350000 KRISTA`/block (`15,936.48 KRISTA`/day) across **`10` equal seats** = `3.50%` / **`0.55335000 KRISTA` per solved seat** in Period 0 (`17.5%` Coin-Lock [`5` seats] + `17.5%` Free Entry [`5` seats] nominal allocation, zero remainder when `10/10` solve), accrued in `rewarddb`.
  - **Block Producer (`20.00%` of Net Pool + `100%` tx fees)**:
    - **PoW Block**: `20.00%` (`3.16200000 KRISTA` + `100%` tx fees), paid immediately in `vout[0]` (folding any matching `rewarddb` flush).
    - **PoS Block**: `17.00%` Staker (`2.68770000 KRISTA` + `100%` tx fees, paid immediately in coinstake) + `3.00%` PoS Coordinator (`0.47430000 KRISTA`, accrued in `rewarddb`).
  - **On-Chain PoSe Scoring (`evodb`)**: Verified `"KTLQ"` LLMQ receipt signers and the active signing Coordinator each earn **`-5` PoSe recovery**; **`+5` PoSe penalty** applies **ONLY** to a missed primary Coordinator replaced on-chain; LLMQ non-signers receive **`0` penalty**; and `nPoseReviveCooldownBlocks = 120` on Mainnet (`12` on Testnet/Regtest).
  - **Unclaimed Slots & KTIP-0015 `rewarddb`**: Unsolved committee seats and unsigned LLMQ slots earn `0%`, splitting any unclaimed shares (`nUnclaimedPartSplit`) **`50%` immediate `OP_RETURN <"KTBRN">` Burn (`nExpectedBurn`) + `50%` Accrued Treasury (`rewarddb`)**. Active from Block `1`, KTIP-0015 `rewarddb` accrues deferred Passive MN, LLMQ, Miner Committee, PoS Coordinator, and Unclaimed Treasury credits with a Period 0 flush threshold of `4.20000000 KRISTA` (`max(0.01, GetBlockValue * 21 / 85)`), `2,880`-block (`24h`) inactivity flush (`>= 0.0001 KRISTA`), `259,200`-block (`90d`) sub-dust burn prune, max `16` flushes/block, and 1-block-lag FIFO ordering. Additionally, `ADAM_SOLUTION_GRACE_WINDOW_MS = 3,000 ms` and a `1,000 ms` (`40 * 25 ms`) LLMQ signature grace window give slower validators fair inclusion time, and any `IsCoinStake()` transaction inside a PoW block is rejected via `bad-cs-in-pow`.

If the quorum is met, the Coordinator signs the rolling seed to produce `vAdamVRFProof` and signs the final block header (`vAdamCoordinatorSig`) using `SignBLSOperatorOnly` (for KTDIP3 deterministic Masternodes) or `SignBLSWithECDSAFallback` (during `0`-MN cold-start / Regtest fallback).

### 6. Cooperative Proof-of-Stake (PoS)
At blocks $\ge 200$ (`UPGRADE_MODELD`), consensus integrates hybrid PoS + live self-renewing PoL (`1x-3x`) staking, with `Stake Min Depth v2 = 600` confirmations on Mainnet (making PoS live at `#602+` from Block 2 first coinbase; `30` confirmations on Testnet; `2` on Regtest) and `ADAM_SLOT_PRIORITY_WINDOW_MS = 2,500 ms` PoW/PoS slot alternation. Under `v2.4.0.0`, the staker's wallet scans up to `STAKE_SCAN_BATCH_SIZE = 256` UTXOs to select up to `MAX_BEST_STAKE_CANDIDATES = 4` optimal kernels ranked by `IsBetterPoSKernelScore` while validating kernel hash difficulty using `CalculateMPAWeight()`. Once valid staking candidates are found, the staker's wallet retrieves the elected committee miners and Masternode Coordinator for the current block height via `SelectAdamNodes` and collects the lightweight PoW puzzles solved by these elected miners from the P2P network memory cache (`mapAdamSolutionsCache`). If the quorum threshold of solutions is not yet met, block template generation is deferred. Once the threshold is met, if the active Coordinator key is local to the node, it signs `vAdamVRFProof` and `vAdamCoordinatorSig` directly; if the active Coordinator resides on a remote Masternode or validator node, the staker broadcasts an ECDSA-authenticated `POSCOORDREQ` (`SignPoSCoordRequest`, rate-limited to `32/15s` per peer and `64/15s` per `/16` subnet) over P2P, and the remote Coordinator verifies `VerifyPoSCoordRequestAuth`, runs `TestBlockValidity`, evaluates submitted candidates inside `ThreadPoSCoordAuction` (`800 ms` default auction window), reserves its `AcquireCoordinatorProposalSlot`, and returns `POSCOORDSIG` (`vAdamVRFProof` + `vAdamCoordinatorSig`) for the winning kernel before broadcasting `PROPOSEBLOCK` (`"qblockprop"`) for LLMQ `vQuorumSig` collection. Finally, the staker signs the finished block header using the staking UTXO private key (`vchBlockSig`), locking the block under multi-party cryptographic signatures (PoS Block Signature + ADAM Coordinator Signature + LLMQ Quorum Signature) across independent nodes.

---

## 5. Security Analysis & Mitigations

The `v2.6.0.0` production implementation of ADAM in the KristaTech blockchain is hardened against several standard consensus vulnerabilities:

### A. Sybil Attacks
* **Threat**: A malicious actor spins up thousands of cheap virtual private servers (Sybils) to gain a majority of voting power and control leader election.
* **Mitigation**: On Mainnet and Testnet, KristaTech restricts participation to verifiable on-chain Sybil-resistant tracks under KTIP-0016 strict 3-tier role separation (`0 -> 250 -> 4,200 KRISTA`) and `BASE_NETWORK` permanent Block-1 rules: active KTDIP3 Masternodes (`4,200 KRISTA` collateral, serving exclusively in LLMQ, Passive MN, and PoBLS Coordinator roles and strictly excluded from the miner committee), Coin-Lock miners (`250 KRISTA` CLTV lock, `100+` conf inputs, max `1` tx/block, `1` output/tx, `5` committee seats), and Free Entry Zero-Coin PoW miners (`0 KRISTA`, `5` permanent seats, adaptive `15-19` bit Mainnet / `12-16` Testnet / `8-12` Regtest `HashX11KVS` PoW, `20`-block challenge freshness, `240`-block lease, cap 150 active keys, alongside Blocks `1..199` coinbase fallback prior to `nAdamBootstrapLimit`). The legacy `10 KRISTA` PoW-Lock tier is permanently rejected via `"bad-txns-powlock-deprecated"`, and every miner registration requires mandatory `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` pinning (`"KRZC"` / `"SYBILV4"` binding `Hash(challenge || blsPubKey)`), **`ADAM_VRF_KEY_MATURITY = 100` blocks**, and `nProUpRegCooldownBlocks = 100` between `ProUpRegTx` operator rotations (`bad-proupreg-cooldown`). A deterministic 20-key cryptographic keypool fallback (`0..19`) exists **exclusively on Regtest** for automated unit/functional test harnesses and is never active on Mainnet or Testnet. This makes Sybil attacks economically and computationally infeasible.

### B. DDoS and Leader Targeting
* **Threat**: If the next block producer's or Coordinator's network identity is exploitable beforehand, attackers can DDoS the node to stall the blockchain.
* **Mitigation**: Committee miners and the Masternode Coordinator (`ADAM_MN_COORD_V6`) are elected deterministically from the recursive rolling VRF seed ($\text{Seed}_H = \text{Hash}(\text{Seed}_{H-1} \mathbin{\Vert} \text{VRFProof}_{H-1})$), while PoBLS fallback candidates are ranked dynamically per height/slot using BLS ticket XOR distance (`RankValidatorsByPoBLSDistance`). Nodes derive election ranks locally, and should a primary Coordinator be targeted or offline, deterministic `45s` PoBLS rotation automatically shifts authority across the active Masternode set.

### C. Sabotage, Network Latency & Deadlock Recovery
* **Threat**: Offline miners, Coordinator stalls, network latency, or simultaneous failure of `6+` primary committee seats prevent the Coordinator from collecting enough solutions, halting block production.
* **Mitigation**: The network enforces a baseline quorum threshold defined by `GetAdamThreshold(nHeight)` (`nAdamThresholdModelD = 5` of `10` on Mainnet and Regtest; `3` of `10` on Testnet) out of `GetAdamMinersCount(nHeight) = 10` elected miners, combined with three staggered automatic recovery mechanisms: (1) **PoBLS Coordinator Fallback ($t \ge 45\text{s}$)** rotating Coordinator authority across XOR-ranked standby Active Masternodes (`GetAdamFallbackCoordinatorCandidates`, `30s` slots when `>= 2` MNs exist), (2) **Same-Track Standby Seat Handover ($t \ge 60\text{s}$)** replacing silent primary seats with ranked standby miners from the same track (`Coin-Lock -> Coin-Lock`, `Free Entry -> Free Entry`; standby indices `10 + s` in `30s` slots), and (3) **Time-Relaxed Quorum Threshold ($t \ge 120\text{s}$)** relaxing the threshold by `1` every `60s` down to **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`**. `VERACK` sync (`MAX_ADAMSOL_SYNC_PER_PEER = 32`) + `60s` stalled-tip `ADAMSOL` rebroadcast, the **Orphan Solution Cache** (`mapOrphanAdamSolutions`), the dynamic **`5 -> 9 -> 11 -> 15`** (`4-of-5..11-of-15`, `floor(2N/3)+1`) BFT LLMQ supermajority + slot-aligned **`25s` anti-equivocation guard / `15s` slot settle / `90s` unmined lock expiry**, `qblockprop` `5s` primary solution & prev-block LLMQ signer omission vetoes, and the node-wide **`ActiveProposalGuard`** prevent stalled tips, censorship, and competing PoW/PoS block proposals on the same parent block.

### D. Multi-Party Dual Signature Security
* **Threat**: An attacker with 51% PoW or 51% PoS tries to reorganize the blockchain.
* **Mitigation**: Reorganizing the blockchain requires controlling *all* of 51% of the staking weight (PoS + live self-renewing PoL `1x-3x`), the elected Masternode Coordinator + BFT LLMQ supermajority (`floor(2N/3)+1`), and the private keys of the elected ADAM committee miners. This multi-party signature locking makes history reorganization virtually impossible.

---

## 6. Statistical Analysis

We analyze the mining hardware distribution to demonstrate the economic protection against ASICs.

Let:
* $N$ be the total number of mining clients.
* $K$ be the hash rate of a standard GPU client.
* FPGAs be $7 \times$ more efficient than GPUs ($7K$).
* ASICs be $50 \times$ more efficient than GPUs ($50K$).

### Case 1: Competitive Race (Traditional PoW)
If 10% of the network consists of ASICs:
* Total ASIC power: $0.1N \times 50K = 5N K$
* Total GPU power: $0.9N \times K = 0.9N K$
* Ratio of ASIC blocks mined: $\frac{5}{5.9} \approx 84.7$%

ASIC miners win almost 85% of all block rewards, centralizing the network and forcing GPU miners to leave.

### Case 2: Cooperative Round (ADAM)
In ADAM (`v2.6.0.0` / KTIP-0016), only the `10` elected committee miners from `minerPool` (`5` Coin-Lock `250 KRISTA` + `5` Free Entry `0 KRISTA`) solve cooperative puzzles, while `4,200 KRISTA` Masternodes are strictly excluded from the miner committee and perform LLMQ signing, Passive MN, and PoBLS Coordinator duties. Within each miner track, the probability $P_e$ of a miner being elected is uniform per registered seat (governed by `250 KRISTA` CLTV capital locks or Sybil-resistant `HashX11KVS` registration leases capped at `150` keys), not continuous puzzle-hashing power.

Once elected, the lightweight puzzle is solved instantly by both GPUs and ASICs (since the target is relaxed by $2^{\text{nAdamDifficultyShiftV2}} = 2^6 = 64\times$). 
* The ADAM miner committee pool (`35%` of the `93%` net block reward under KTIP-0016 Model D = `5.53350000 KRISTA`/block in Period 0) is divided **equally across all $M = 10$ committee seats** (`35% / 10 = 3.50%` = `0.55335000 KRISTA` per solved seat in Period 0, zero remainder when `10/10` solve), regardless of Coin-Lock or Free Entry track (while Active Masternodes share the separate `45%` MN pool: `10%` Passive MN + `35%` Signer-Only `"KTLQ"` LLMQ quorum, and Block Producers earn `20%` + `100%` tx fees in PoW or `17%` Staker + `3%` PoS Coordinator in PoS).
* The maximum reward a single elected seat can earn per block is strictly bounded to its fixed single-seat share, regardless of whether it hashes with a consumer GPU or an industrial ASIC.
* Investing in expensive hashing ASICs yields no additional per-seat block rewards, making ASIC development economically unviable.

---

## References

* **[1]** Nakamoto, S. (2008). *Bitcoin: A Peer-to-Peer Electronic Cash System.*
* **[2]** Ravencoin Team. (2018). *X16R Whitepaper.*
