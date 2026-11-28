# A Decentralized Approach Model (ADAM) for Solving PoW Puzzles of Blockchains to Decentralize Network Hash Power and Reward Distribution

**Bedri Özgür Güler**  
*bedriguler@gmail.com*  

---

> [!NOTE]  
> *This paper presents the conceptual framework and actual production implementation of the ADAM (A Decentralized Approach Model) consensus mechanism. Originally drafted for Ravencoin's algorithm discussions, the model has been fully implemented and adapted for the KristaTech blockchain.*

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

In a live blockchain database, floating-point representations and sum-of-product hashes are difficult to validate deterministically across distributed nodes. To solve this, the KristaTech production codebase implements the theoretical linear combination using two concrete structures: **Lightweight PoW Puzzles** and a **Stateless Hashing Chain**.

#### 1. Lightweight Puzzle Solving
Each elected miner $i \in \lbrace 0, \dots, N-1 \rbrace$ must prove they performed work by solving a lightweight puzzle:

$$\text{PuzzleHash}_i = \text{CalculateAdamPuzzleHash}\left(\text{algoIndex}_i, \text{Seed}_H \mathbin{\Vert} \text{MinerPubKey}_i \mathbin{\Vert} \text{Nonce}_i\right)$$

Subject to the target difficulty limit:

$$\text{PuzzleHash}_i \le \text{scaledTarget}$$

where:
* $\text{Seed}_H$ is the rolling VRF seed for the current block height.
* $\text{MinerPubKey}_i$ is the public key of the elected miner.
* The starting difficulty target limit (`powLimit`) is set to `~UINT256_ZERO >> 20` on Mainnet and Testnet (equivalent to `0x1e0ffff0`). This prevents microsecond blocks and consensus splits during genesis bootstrapping.
* $\text{scaledTarget} = \min(\text{Target} \ll \text{activeShift}, \text{powLimit})$ (on Mainnet and Testnet; Regtest sets `scaledTarget = ~UINT256_ZERO`). This bit-shift relaxes the difficulty, ensuring the puzzle remains lightweight and solvable within the target block spacing (30 seconds):
  * $\text{activeShift} = \text{nAdamDifficultyShiftV1}$ (`10`) in Fallback Mode (`nVersion == 11`, `!NetworkUpgradeActive(nHeight, Consensus::UPGRADE_MODELD)`, or `!NetworkUpgradeActive(nHeight, Consensus::UPGRADE_ADAM_V2)`).
  * $\text{activeShift} = \text{nAdamDifficultyShiftV2}$ (`6`) in Standard Mode (`nVersion >= 12`) once both `Consensus::UPGRADE_MODELD` and `Consensus::UPGRADE_ADAM_V2` are active (effective at Block `200` on Mainnet and Testnet).

The hashing algorithm index ($\text{algoIndex}_i$) is dynamically assigned from the uniform pool of **17 single-pass energy-efficient algorithms** (excluding asymmetric `HashX11KVS`, `algo 11`, under `UPGRADE_FAIRNESS` from Block 1; legacy pre-Fairness used 18):
* **Fallback Mode (Version 11)**: $\text{algoIndex}_i = \text{kUniformAlgos}[\text{Hash}(\text{Seed}_H \mathbin{\Vert} \text{MinerPubKey}_i) \pmod{17}]$.
* **Standard Mode (Version 12)**: Uses a 3-permutation selector scheme $\text{GetAdam3PermutationAlgos}(\text{hashPrevBlock}, \text{MinerPubKey}_i)$ that deterministically selects 3 distinct hashing algorithms ($\text{algo1}$, $\text{algo2}$, and $\text{algo3}$) out of the `17` uniform single-pass algorithms (`4,080` distinct permutations; legacy `4,896`) with mandatory 33-byte compressed validator public keys (`VerifyAdamSolution`). The solver compounds the three algorithms:

  $$\text{PuzzleHash}_i = \text{algo1}\left( (\text{minerIdx} + 1) \times \text{algo2}\left( (\text{minerIdx} + 1) \times \text{algo3}(\text{Challenge}) \right) \right) \pmod{2^{256}}$$

#### 2. Stateless Hashing Chain (Block Hashing)
To bind the block header cryptographically to the work of all elected miners, the block hash ($H_{\text{block}}$) is computed by sequentially chaining the hashing operations of all elected miners. 

For a serialized block header $S$:
1. For each round $i \in \lbrace 0, \dots, M-1 \rbrace$, `CBlockHeader::GetHash()` evaluates `fFallbackMode = (nVersion == 11) || (vAdamMiners.size() == vAdamSolutions.size() + 1)`: in Version 11 Fallback Mode (or headers carrying an appended Coordinator) $M = \text{vAdamMiners.size()} - 1$, whereas in Version 12 Standard Mode (`vAdamMiners.size() == vAdamSolutions.size()`) $M = \text{vAdamMiners.size()}$ so all **15** Model D committee seats (and **11** Pre-Model D seats) hash sequentially in 3-permutation mode. We calculate an odd coprime multiplier $m_i$ to preserve hash entropy:

   $$\text{roundHash}_i = \text{Hash}\left(\text{hashPrevBlock} \mathbin{\Vert} i\right)$$

   $$m_i = \max\left(\text{roundHash}_i[0] \mid 1, 3\right)$$

2. In Version 11 Fallback Mode, each round $i$ applies a single hash $\text{CalculateAdamPuzzleHash}(\text{algo}_i, \cdot) \times m_i \pmod{2^{256}}$ with $\text{algo}_i = \text{kUniformAlgos}[\text{Hash}(\text{hashPrevBlock} \mathbin{\Vert} \text{vAdamMiners}[i]) \pmod{17}]$ (excluding asymmetric `X11KVS` under `UPGRADE_FAIRNESS`). In Version 12 Standard Mode, the 3-permutation rounds (`GetAdam3PermutationAlgos(hashPrevBlock, vAdamMiners[i])`) are chained sequentially:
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

The consensus flow is structured as a **Cooperative Hybrid Round** with the following pipeline:

```mermaid
graph TD
    %% Pool Construction
    subgraph Pool_Construction ["1. Candidate Pool Construction (GetAdamMinerPool)"]
        A1["Active KTDIP3 Masternodes (4,200 KRISTA)"] --> A4["Combined On-Chain Candidate Pool"]
        A2["Registered Miners (V4 BLS+PoP Pin: Coin-Lock 250 / PoW-Lock 10 / Zero-Coin 0, max 240)"] --> A4
        A3["Bootstrap Keys (Blocks 1..199, Height < 2,500 Mainnet)"] --> A4
    end

    %% Validation & Seed Calculation
    A4 --> B{"Pool Size >= Effective Threshold?"}
    B -- "No" --> C["Selection Fails (Block Deferral)"]
    B -- "Yes" --> D["Rolling Seed: Seed_H = Hash(Seed_H-1 || VRFProof_H-1)"]

    %% Election Rules (UPGRADE_FAIRNESS)
    D --> E{"Funded Validators in Pool?"}

    %% Proportional Locked-Capital VRF (ADAM_FAIR_COORD_V4 Pre-Model D / ADAM_FAIR_COORD_V5 Model D)
    E -- "Yes (4,200 : 250 : 10; 100-Block VRF Maturity; V4 >=75% MN | V5 Model D >=55% MN)" --> F1["Proportional Locked-Capital VRF Elects Coordinator"]
    F1 --> F3["Remove Coordinator from Pool"]
    F3 --> F4{"Model D Active? (>= 200 Mainnet / Testnet / Regtest)"}
    F4 -- "Pre-Model D Fallback" --> F4A["11-Seat Dual-Track (7 MN + 1 Coin-Lock + 2 PoW-Lock + 1 Open-Entry)"]
    F4 -- "Balanced Model D (>= 200)" --> F4B["15-Seat Dual-Track (8 MN + 2 Coin-Lock + 3 PoW-Lock + 2 Open-Entry)"]
    F4A --> F5["Elected Committee = 11 or 15 Equal-Pay Seats"]
    F4B --> F5

    %% Bootstrap / Zero-Coin Fallback
    E -- "No (Bootstrap / Zero-Coin Fallback)" --> G1["Rank Bootstrap -> Zero-Coin by Hash(Seed_H || PubKey)"]
    G1 --> G3["Elected Coordinator = Highest-Ranked Candidate"]
    G3 --> G2["Elected Miners = Remaining 11 (Pre-Model D) or 15 (Model D) Equal-Pay Seats"]

    %% Execution Phase
    F5 --> H["Miners Solve Uniform 17-Algo PoW Puzzles (33B Compressed Keys)"]
    G2 --> H

    H --> I["Coordinator Aggregates Solutions (3,000 ms Grace; Same-Track Standby >=60s)"]
    F1 --> I
    G3 --> I

    I --> J{"Valid Solutions >= Effective Threshold? (7/11 Pre-Model D; 8/15 Model D; V4 >=8 MNs: 8)"}
    J -- "No" --> K["Defer / Standby Handover (>=60s) & Relaxed Threshold (>=120s)"]

    J -- "Yes" --> L["Coordinator Signs VRFProof & Block Header (vAdamCoordinatorSig)"]
    L -- "PoW Block" --> M1["PoW Producer: 25% + Tx Fees (Model D & Pre-Model D)"]
    L -- "PoS Block (incl. Live PoL CLTV)" --> M2["Staker Signs vchBlockSig: Model D 22% + Fees / 3% Coord (Pre-Model D: 20% / 5%)"]
    M1 --> Q{"Model D Active? (>= 200 Mainnet & Testnet)"}
    M2 --> Q
    Q -- "Yes (Balanced Model D)" --> Q1["BFT LLMQ vQuorumSig (4-of-5..11-of-15; 25s Guard + 15s Slot Settle; 10% Signer-Only 1-Block Lag + V4 M-4 PoSe) + 5% Passive MN"]
    Q1 --> N1["Finalized Model D Block: 60%/15 Equal Seats (4.00%/seat) + 25% Prod + 10% LLMQ + 5% MN; Unclaimed 50% Burn + 50% Treasury"]
    Q -- "No (Pre-Model D Fallback)" --> N2["Finalized Pre-Model D Block: 75%/11 Equal Seats (~6.818%/seat) + 25% Prod; Unclaimed 50% Burn + 50% Treasury"]
```

### 1. Active Node Pool
The pool of active nodes (`GetAdamMinerPool()`) is derived deterministically on-chain from active KTDIP3 / legacy Masternodes (with unspent 4,200 KRISTA collateral and on-chain heartbeat pings within the last 2,880 blocks) and active registered miners:
* **Dual-Path Miner Registration**: Nodes can register as miners using one of two methods (and under `UPGRADE_HARDENING_V4` at Height `1`, Coin-Lock, Funded PoW-Lock, and Zero-Coin outputs MUST prepend **`<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP`** verified via `CheckRegistrationBlsBinding` [`bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls`], persisted in LevelDB `"adamregcache_v3"` with fork-aware `PinnedBLSEntry` tracking `blockHash` and active-chain predicate, and enforced to wait **`ADAM_VRF_KEY_MATURITY = 100` blocks** before entering matured Coordinator VRF / PoBLS fallback priority):
  * **Coin-Lock Registration**: Requires locking at least 250 KRISTA (`MINER_REGISTRATION_LOCK_AMOUNT = 250 * COIN`) in a CLTV registration output with $\ge 100$-confirmation inputs for a lock time of at least `nRegPeriod` blocks (valid at all heights via manual `registerminer lock` RPC and consensus validation; limited to 1 output/tx, 1 tx/block, and 1 active seat per wallet).
  * **PoW-Lock Registration**: Requires solving an out-of-band Proof-of-Work challenge mapped to `Hash(challenge || blsPubKey)` under V4 (`"POWLKv4"` / `"SYBILV4"` replacing Pre-V4 `"POWLKv2"` / `"SYBILV2"`), submitted in a CLTV registration output locking **10 KRISTA** (`POW_LOCK_REGISTRATION_AMOUNT = 10 * COIN`, funded by inputs with $\ge 100$ confirmations, limited to 1 output/tx, 1 funded tx/block, and 1 active seat per wallet) or **0 KRISTA** (`Zero-Coin PoW`, 240-block lease on Mainnet and 50 blocks post-Model-D on Testnet/Regtest under `UPGRADE_HARDENING_V2` — initially gated to $< \text{GetAdamMinersCount}(h) + 2$ [`< 17` funded-pool keys under Model D, `< 13` Pre-Model D] prior to `nAdamOpenEntryHeight`, and permanently open for **2** capped **Open-Entry** seats under Model D [`1` seat Pre-Model D] once `nHeight >= consensus.nAdamOpenEntryHeight`, active at block `1` on Mainnet, Testnet, and Regtest, with up to `240` active keys under `UPGRADE_FAIRNESS`, `15`-bit Mainnet `HashX11KVS` PoW, and a `10`-block challenge window) valid for at least `nRegPeriod` blocks.
* **Registration Period (`nRegPeriod`)**: The validity period for miner registration is `2880` blocks on Mainnet, and `2880` blocks on Testnet/Regtest initially (reduced to `100` blocks once the Model D network upgrade is active).
* **Genesis Bootstrapping (Bootstrap Miner Key Pool)**: To prevent chain stalls during the early phase when few masternodes or registered miners are active:
  * **Mainnet**: As long as the block height is below `nAdamBootstrapLimit` (**2,500 blocks** under `UPGRADE_FAIRNESS` from Block 1; legacy pre-Fairness was 44,850), the pool automatically registers the public keys of the block producers from blocks 1 to 199. Note that ADAM, POMBL (Standard Mode), and Balanced Model D all activate cleanly together at block **200**.
  * **Testnet**: As long as the block height is below `nAdamBootstrapLimit` (100,000 blocks), the pool automatically registers the public keys of the block producers from blocks 1 to 199 (ADAM, POMBL, and Balanced Model D all unify at block **200**).
* **Regtest**: The pool automatically includes 20 deterministic bootstrap public keys (`0..19`) to facilitate automated testing across the 15-seat Model D committee, Coordinator, and standby slots.

### 2. Deterministic Leader Election (SSLE) & Dual-Track Quotas
For each block height $H$ where the ADAM network upgrade (`Consensus::UPGRADE_ADAM`) is active, the network uses a deterministic single secret leader election (SSLE) algorithm (`SelectAdamNodes`).
* The roll uses a rolling seed:

  $$\text{Seed}_H = \text{Hash}\left(\text{Seed}_{H-1} \mathbin{\Vert} \text{VRFProof}_{H-1}\right)$$

* Each node in the pool is ranked:

  $$\text{Rank}_i = \text{Hash}\left(\text{Seed}_H \mathbin{\Vert} \text{PubKey}_i\right)$$

* Under `UPGRADE_HARDENING_V2`, `UPGRADE_FAIRNESS` (Block 1), `UPGRADE_HARDENING_V4` (Block 1), and `UPGRADE_MODELD` (`SelectAdamNodes` & `ElectDualTrackValidators`):
  - **Proportional Locked-Capital Coordinator VRF (`4,200 : 250 : 10` with `100`-Block VRF Maturity & `55%` Model D / `75%` Pre-Model D MN Floor)**: Whenever any funded validator exists in the pool, `SelectAdamNodes` prioritizes keys continuously registered/unrotated for $\ge$ **`ADAM_VRF_KEY_MATURITY = 100` blocks** (`maturedCandidates`, falling back to `weightedCandidates` only if none are matured; while `consensus.nProUpRegCooldownBlocks = 100` gates `ProUpRegTx` operator BLS rotations via `bad-proupreg-cooldown`), assigns proportional capital weights without per-track representative caps (**Active Masternode = `4,200`, `Coin-Lock` = `250`, and `Funded PoW-Lock` = `10`**), and scales MN weights proportionally via 256-bit `arith_uint256` whenever the Active MN security floor triggers:
    - **Pre-Model D Fallback (`ADAM_FAIR_COORD_V4`, when `UPGRADE_MODELD` is inactive)**: Enforces an **exact `>= 75%` Active MN floor** whenever `3 * sumNonMN > sumMN` via $\text{Hash}(\text{Seed}_H \mathbin{\Vert} \text{"ADAM\_FAIR\_COORD\_V4"}) \bmod W_{\text{draw}}$.
    - **Balanced Model D (`ADAM_FAIR_COORD_V5`, `>= 200` Mainnet / Testnet / Regtest)**: Enforces an **exact `>= 55%` Active MN floor** whenever `11 * sumNonMN > 9 * sumMN` via $\text{Hash}(\text{Seed}_H \mathbin{\Vert} \text{"ADAM\_FAIR\_COORD\_V5"}) \bmod W_{\text{draw}}$ (guaranteeing Active MNs hold $\ge 55\%$ of Coordinator election weight regardless of non-MN growth, while keeping `0` Coordinator weight for `0-KRISTA` Open-Entry miners while any funded validator exists and falling back to Bootstrap $\rightarrow$ Zero-Coin VRF only when $W_{\text{funded}} = 0$).
  - **Dual-Track Committee Election (`8 + 2 + 5` Balanced Model D vs `7 + 1 + 3` Pre-Model D)**: Excluding the elected Coordinator, when `nHeight >= consensus.nAdamDualTrackHeight` (`UPGRADE_ADAM` = block 200 on Mainnet/Testnet, block 1 on Regtest), `ElectDualTrackValidators` partitions the $M = \text{GetAdamMinersCount}(nHeight)$ committee seats (`15` under `UPGRADE_MODELD`, `11` Pre-Model D):
    - **Balanced Model D (15 seats: `8 + 2 + 5`, active at `UPGRADE_MODELD` = Block `200`)**: **Track 1 (`10` collateralized seats)** allocates **`8` seats** to Active Masternodes (`4,200 KRISTA`, `32%` validator share) and **`2` isolated seats** to Coin-Lock miners (`250 KRISTA`, `8%`; vacant Coin-Lock seats spill to Active MNs), while **Track 2 (`5` Open PoW seats, `20%` total)** allocates **`3` seats** to Funded PoW-Lock miners (`10 KRISTA`, `12%`, spilling to Active MN / Bootstrap if vacant) and **`2` permanent Free Entry seats** (`ADAM_MODELD_ZERO_COIN_OPEN_SEATS = 2`, `8%`) to `0 KRISTA` Open-Entry (`Tier 2C`, up to `240` keys at 15-bit Mainnet `HashX11KVS` PoW, `10`-block challenge window, `240`-block lease TTL on Mainnet / `50` blocks post-Model-D on Testnet & Regtest, falling back to Funded PoW-Lock / Bootstrap if vacant).
    - **Pre-Model D Fallback (11 seats: `7 + 1 + 3`)**: **Track 1 (`8` seats)** allocates `7` Active MN + `1` isolated Coin-Lock seat, and **Track 2 (`3` seats)** allocates `2` Funded PoW-Lock + `1` Open-Entry `0 KRISTA` seat.
    - Across both epochs, unselected `Coin-Lock` registrations are strictly excluded from `Tier 2A` (`AutoRegisterMiner` also gates automatic Coin-Lock selection on `< 2` Coin-Lock seats under Model D [`< 1` Pre-Model D] once Funded PoW-Locks are populated) and serve only as last-resort liveness fallback. Vacant committee seats spill over in strict priority: **Active Masternode $\to$ Open PoW $\to$ Coin-Lock (last resort)** — and under `UPGRADE_FAIRNESS`, every solved seat earns the **exact same equal share** regardless of track (`4.00%` of the net reward per seat under Model D).

* **Activation Modes**:
  - **Fallback Mode (Block Version 11)**: Active when the `Consensus::UPGRADE_ADAM` network upgrade is active (height 200 on Mainnet/Testnet/Regtest) and the `Consensus::UPGRADE_POMBL` upgrade is inactive (e.g., Regtest `200..299`). It expects a flexible list of miners (between `threshold` and `GetAdamMinersCount(nHeight) + 3` — `14` Pre-Model D, or `18` if Model D is active prior to POMBL as in Regtest `200..299`), with the last miner serving as the Coordinator.
  - **Standard Mode (Block Version 12)**: Active deterministically when the `Consensus::UPGRADE_POMBL` network upgrade is active (height 200 on Mainnet and Testnet, 300 on Regtest). It enforces exactly `GetAdamMinersCount(nHeight)` miners (**`15` under Model D**, `11` Pre-Model D) and 1 distinct Coordinator. `CBlockHeader::GetHash()` checks `fFallbackMode = (nVersion == 11) || (vAdamMiners.size() == vAdamSolutions.size() + 1)` so all **15** Version 12 seats hash in 3-permutation mode.

### 3. Solving Phase (Lightweight PoW)
Elected miners solve the lightweight PoW puzzle and broadcast their partial solution over the P2P network (`ADAMSOL`, synced up to `MAX_ADAMSOL_SYNC_PER_PEER = 32` cached tip solutions on `VERACK` and rebroadcast every `60s` while stalled). The solution contains:
* `nNonce`: The 32-bit nonce that solves the puzzle.
* `vchSig`: The miner's cryptographic signature on the solved `puzzleHash`, verified via `VerifyAdamOrDip3Signature` (which enforces pure operator BLS `blsPubKeyOperator` with empty `ecdsaSig` for deterministic KTDIP3 Masternodes once `UPGRADE_DIP3` is active, and under `UPGRADE_HARDENING_V4` enforces signing solely with the registration-pinned BLS key for Coin-Lock / PoW-Lock / Zero-Coin validators alongside `VerifyBLSWithECDSAFallback`).

### 4. Orphan Solution Cache
To prevent block assembly stalls caused by network propagation latency, nodes cache solutions received out of order (`mapOrphanAdamSolutions`). When a node receives a puzzle solution for a block height whose predecessor is not yet processed, it holds it in the orphan cache and processes it once the predecessor block is added to the block index.

### 5. Aggregation, Verification Quorum, Standby Handover & Time-Relaxed Threshold
The Coordinator aggregates the solutions. To prevent sabotage or offline node issues, the network enforces a quorum threshold ($T = \text{GetAdamThreshold}(nHeight, nActiveMasternodes)$):
* **Bootstrap Phase (`nHeight < nAdamThresholdBootstrapLimit`, i.e., 50,000 on Mainnet, 100,000 on Testnet, 1,000 on Regtest)**: Requires at least `5` valid solutions while active Masternodes `< 8`, or immediately **`nAdamThresholdModelD = 8`** (`> 7` non-MN seats out of `15`) under Model D + `UPGRADE_HARDENING_V4` as soon as `nActiveMasternodes >= 8` (`3` on Testnet).
* **Post-Bootstrap (`nHeight >= nAdamThresholdBootstrapLimit`)**: Requires at least **`nAdamThresholdModelD = 8` of `15`** valid solutions under Balanced Model D (`nAdamThreshold = 7` of `11` Pre-Model D) on Mainnet/Regtest (`3` on Testnet).
* **Standby Validator Seat Handover ($t \ge 60\text{s}$)**: If primary committee seats remain silent for `nTimeElapsed >= 60s` (`ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS = 60`, advancing in `ADAM_COMMITTEE_FALLBACK_SLOT_SECS = 30` slots), `ResolveAdamCommitteeForTime` / `ValidateAdamCommitteeForTime` allow the active Coordinator to replace unsolved primary seats strictly with same-track standby candidates (`MN -> MN`, `Coin-Lock -> Coin-Lock`, `Open PoW -> Open PoW`, using standby slot indices `m >= 15` under Model D vs `m = 11..16` Pre-Model D) in sequential rank order verified against the block's `CCoinsViewCache* pView`.
* **Time-Relaxed Quorum Threshold ($t \ge 120\text{s}$)**: If the committee still cannot reach the baseline threshold $T$, `GetAdamEffectiveThreshold(nHeight, nTimeElapsed, nActiveMasternodes)` relaxes the threshold by `1` every `60s` starting at $t = 120\text{s}$:
  - **Balanced Model D (`UPGRADE_MODELD`) + `UPGRADE_HARDENING_V4`**: Whenever `nActiveMasternodes >= 8` (including during bootstrap `< 50,000`) or post-bootstrap, the floor is **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8`** (`> 7` non-MN seats [`2 Coin-Lock + 5 Open PoW`] and `<= 8` MN seats, ensuring at least `1` Active Masternode is always required); only during sparse bootstrap `< 50,000` with `< 8` MNs does base `5` relax to `ADAM_MIN_RELAXED_THRESHOLD_BOOTSTRAP = 3`.
  - **Pre-Model D**: Post-bootstrap (or active MNs $\ge 7$), relaxes down to `ADAM_MIN_RELAXED_THRESHOLD = 5` (`> 4` non-MN seats), or `ADAM_MIN_RELAXED_THRESHOLD_BOOTSTRAP = 3` during sparse bootstrap when active MNs $< 7$.
* **Equal Work, Equal Pay (`UPGRADE_FAIRNESS`, Block 1), V4 `M-4` PoSe & 50% Automatic Protocol Burn**: Starting at Block `200` (`IsAdamValidatorSplitActive`), after the `7%` Developer Treasury (`1.1900 KRISTA` in Period 0, leaving `93%` = `15.8100 KRISTA` net pool):
  - **Pre-Model D Fallback (when `UPGRADE_MODELD` is inactive)**: **`25%` Producer (`3.9525 KRISTA`: `20%` Staker [`3.1620`] + `5%` Coordinator [`0.7905`] in PoS) + `75%` Active Validators (`11.8575 KRISTA` across `11` seats = `~6.818%` / `1.07795454 KRISTA` per seat)**.
  - **Balanced Model D (`200+` Mainnet / Testnet / Regtest)**: **`5%` Passive Masternode (`0.7905 KRISTA`) + `10%` Signer-Only 1-Block Lag LLMQ (`1.5810 KRISTA`; under V4 `M-4` PoSe fairness, signing grants `-5` PoSe recovery with no `+5` penalty on LLMQ non-signing, enforced alongside `4-of-5..11-of-15` BFT supermajority `llmq::GetQuorumThreshold(N, h)`, slot-aligned `QUORUM_EQUIVOCATION_GUARD_SECS = 25` + `QUORUM_MIN_SLOT_SETTLE_SECS = 15` via `ComputeQuorumProposalSlot`, and R35-1 `qblockprop` `5s` primary solution omission veto) + `60%` Active Validators (`9.4860 KRISTA` across `15` equal seats = exact `4.00%` / `0.6324 KRISTA` per seat, `0` remainder when `15/15` solve) + `25%` Producer (`3.9525 KRISTA`: `25% + nFees` Coordinator in PoW; `22%` Staker [`3.4782 KRISTA` + `100%` `nFees`] + `3%` Signing Coordinator [`0.4743 KRISTA`] in PoS)**.
  - Every solved seat (`!vAdamSolutions[i].empty()`, mandatory 33-byte compressed pubkey, primary or same-track standby) receives the exact same equal share `nPartSplitTotal / GetAdamMinersCount(nHeight)` regardless of MN, Coin-Lock, or Open-PoW track (remainder awarded only when all `15/15` [or `11/11` Pre-Model D] seats solve), while unsolved seats or unsigned LLMQ slots receive `0%` and the Coordinator retains its full producer share when rescuing a stalled block with standby validators (silent primary committee members displaced by standby substitution accrue `+5` PoSe alongside missed primary coordinators `+5` under `M-4`)—splitting any unclaimed shares (`nUnclaimedPartSplit`) **50% to the Automatic Protocol Burn (`nExpectedBurn = nUnclaimedPartSplit / 2`)** and **50% to the Developer Treasury (`nExpectedTreasury = nTreasurySplit + (nUnclaimedPartSplit - nExpectedBurn)`)**. (Additionally, `ADAM_SOLUTION_GRACE_WINDOW_MS = 3,000 ms` and `LLMQ_SIG_GRACE_WINDOW_MS = 1,000 ms` grace windows give slower validators fair inclusion time, and V4 rejects any `IsCoinStake()` tx inside a PoW block via `bad-cs-in-pow`.)

If the quorum is met, the Coordinator signs the rolling seed to produce `vAdamVRFProof` and signs the final block header (`vAdamCoordinatorSig`) using `SignBLSOperatorOnly` (for KTDIP3 deterministic Masternodes under `UPGRADE_DIP3 = 1` on Mainnet & Testnet) or `SignBLSWithECDSAFallback` (hybrid BLS12-381 + ECDSA fallback for legacy / miner tracks).

### 6. Cooperative Proof-of-Stake (PoS)
At blocks $\ge 200$, the consensus integrates with PoS. The staker's wallet validates the kernel hash difficulty (using the cumulative `CalculateMPAWeight()`). Once a valid staking UTXO is found, the staker's wallet retrieves the elected miners for the current block height via `SelectAdamNodes` and collects the lightweight PoW puzzles solved by these elected miners from the P2P network memory cache (`mapAdamSolutionsCache`). If the quorum threshold of solutions is not yet met, block template generation is deferred. Once the threshold is met, if the active Coordinator key is local to the node, it signs `vAdamVRFProof` and `vAdamCoordinatorSig` directly; if the active Coordinator resides on a remote Masternode or validator node, the staker broadcasts an ECDSA-authenticated `POSCOORDREQ` (`SignPoSCoordRequest`) over P2P, and the remote Coordinator verifies `VerifyPoSCoordRequestAuth`, runs `TestBlockValidity`, reserves its `AcquireCoordinatorProposalSlot`, and returns `POSCOORDSIG` (`vAdamVRFProof` + `vAdamCoordinatorSig`) before any LLMQ `vQuorumSig` request (`RequestBlockQuorumSig`). Finally, the staker signs the finished block header using the staking UTXO private key (`vchBlockSig`), locking the block under dual signatures (PoS Block Signature + ADAM Coordinator Signature) across fully independent nodes.

---

## 5. Security Analysis & Mitigations

The production implementation of ADAM in the KristaTech blockchain is hardened against several standard consensus vulnerabilities:

### A. Sybil Attacks
* **Threat**: A malicious actor spins up thousands of cheap virtual private servers (Sybils) to gain a majority of voting power and control leader election.
* **Mitigation**: On Mainnet and Testnet, KristaTech restricts the election pool to verifiable on-chain Sybil-resistant tracks: active KTDIP3 / legacy Masternodes (`4,200 KRISTA` collateral), Coin-Lock validators (`250 KRISTA` CLTV lock), and PoW-Lock / Open-Entry / bootstrap validators (`10 KRISTA` CLTV + 15-bit `HashX11KVS` PoW, alongside **2** capped permanent `0 KRISTA` 15-bit `HashX11KVS` PoW Open-Entry Track 2 seats under Model D [`1` Pre-Model D] from `nAdamOpenEntryHeight`, expanded under `UPGRADE_FAIRNESS` to `240` active keys, and Blocks `1..199` coinbase fallback prior to `nAdamBootstrapLimit`), further hardened under **`UPGRADE_HARDENING_V4` (`Height 1`)** by mandatory `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` pinning (`"POWLKv4"`/`"SYBILV4"` binding `Hash(challenge || blsPubKey)`), **`ADAM_VRF_KEY_MATURITY = 100` blocks**, and `nProUpRegCooldownBlocks = 100` between `ProUpRegTx` operator rotations (`bad-proupreg-cooldown`). A deterministic 20-key cryptographic keypool fallback (`0..19`) exists **exclusively on Regtest** for automated unit/functional test harnesses and is never active on Mainnet or Testnet. This makes Sybil attacks economically and computationally infeasible.

### B. DDoS and Leader Targeting
* **Threat**: If the next block producer's IP address is known beforehand, attackers can DDoS the node to stall the blockchain.
* **Mitigation**: Leaders are elected using the rolling VRF seed. Nodes calculate their election rank locally. Because the seed is updated recursively and signatures are deterministic, the identity of the next leader remains hidden until they publish a signed block header, preventing preemptive targeting.

### C. Sabotage, Network Latency & Deadlock Recovery
* **Threat**: Offline miners, network latency, or simultaneous failure of 8+ primary seats under Model D (`5+` Pre-Model D) prevent the Coordinator from collecting enough solutions, halting block production.
* **Mitigation**: The network enforces a quorum threshold defined by `GetAdamThreshold(nHeight, nActiveMasternodes)` (`5` during bootstrap while active MNs `< 8`, or immediately **`8` of `15`** under Model D + `UPGRADE_HARDENING_V4` once `nActiveMasternodes >= 8`; **`8` of `15` under Model D** [`7` of `11` Pre-Model D] post-bootstrap on Mainnet/Regtest; `3` on Testnet) out of `GetAdamMinersCount(nHeight)` (`15` under Model D, `11` Pre-Model D) elected miners, combined with two automatic recovery mechanisms: (1) **Same-Track Standby Seat Handover ($t \ge 60\text{s}$)** replacing silent primary seats with ranked standby validators from the same collateral track (`MN -> MN`, `Coin-Lock -> Coin-Lock`, `Open PoW -> Open PoW`; standby indices `m >= 15` Model D / `11..16` Pre-Model D), and (2) **Time-Relaxed Quorum Threshold ($t \ge 120\text{s}$)** relaxing the threshold by `1` every `60s` down to **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8`** whenever `nActiveMasternodes >= 8` or post-bootstrap (`> 7` non-MN seats) under Model D (`ADAM_MIN_RELAXED_THRESHOLD = 5` Pre-Model D; `3` during sparse bootstrap when `< 8` MNs). `VERACK` sync (`MAX_ADAMSOL_SYNC_PER_PEER = 32`) + `60s` stalled-tip `ADAMSOL` rebroadcast, the **Orphan Solution Cache**, the **`4-of-5..11-of-15`** LLMQ BFT supermajority + **`45s` anti-equivocation guard**, R35-1 `5s` primary omission veto, and the node-wide **`ActiveProposalGuard`** prevent stalled tips, censorship, and dual PoW+PoS block proposals on the same parent block.

### D. Dual Signature Security
* **Threat**: An attacker with 51% PoW or 51% PoS tries to reorganize the blockchain.
* **Mitigation**: Reorganizing the blockchain requires controlling *both* 51% of the staking weight and the private keys of the elected ADAM coordinator and miners. This dual-signature locking makes history reorganization virtually impossible.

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
In ADAM, only the elected nodes participate. The probability $P_e$ of an ASIC node being elected is proportional to its share of the active Masternode collateral, not its hashing power. 

Once elected, the lightweight puzzle is solved instantly by both GPUs and ASICs (since the target is relaxed by $2^{\text{activeShift}}$). 
* The participant validator pool (`60%` of the net block reward under Balanced Model D, `75%` Pre-Model D) is divided **equally across all $M = 15$ committee seats** (`60% / 15 = 4.00%` [`0.6324 KRISTA` in Period 0, zero remainder when `15/15` solve] under Model D; `~6.818%` [`1.07795454 KRISTA`] across $M = 11$ seats Pre-Model D) regardless of MN, Coin-Lock, or Open-PoW track.
* The maximum reward a single elected seat can earn per block is strictly bounded to its fixed single-seat share, regardless of whether it hashes with a consumer GPU or an industrial ASIC.
* Investing in expensive hashing ASICs yields no additional per-seat block rewards, making ASIC development economically unviable.

---

## References

* **[1]** Nakamoto, S. (2008). *Bitcoin: A Peer-to-Peer Electronic Cash System.*
* **[2]** Ravencoin Team. (2018). *X16R Whitepaper.*
