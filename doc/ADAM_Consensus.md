# ADAM (A Decentralized Approach Model) Cooperative Consensus

## 1. Introduction and Background

The **ADAM (A Decentralized Approach Model)** consensus mechanism is a cooperative hybrid consensus model designed to harden the blockchain against mining centralization, selfish mining, block grinding, and targeted Denial-of-Service (DoS) attacks on block leaders. 

Traditional Proof-of-Work (PoW) and Proof-of-Stake (PoS) protocols suffer from distinct vulnerabilities:
* In PoW, miners with massive hashing power dominate block production, leading to pools that centralize consensus.
* In PoS, the richest staking wallets have a disproportionate chance of producing blocks.
* In both models, if the identity of the next block producer is known beforehand (pre-elected), they become targets for DoS attacks or bribery. If block contents can be manipulated to alter the next block's randomness, miners can perform *grinding attacks* to skew future leader elections.

ADAM addresses these issues by splitting the block production process into a **Cooperative Hybrid Round**:
1. **Election Phase**: For each block slot, a pseudo-random seed deterministically elects a pool of **$N$ Miners** and **1 Coordinator**.
2. **Solving Phase**: The elected Miners compile and solve lightweight, parallelized PoW puzzles (partial solutions) based on the current block's target.
3. **Aggregation Phase**: The elected Coordinator collects the partial solutions, verifies them, packages them into a block template, signs the final block header using their private key, and broadcasts it to the network.

---

## 2. Consensus Architecture & Parameters

ADAM consensus is activated conditionally based on block height. The core parameters are defined in `src/consensus/params.h` and configured per network in `src/chainparams.cpp`.

To allow the network to bootstrap smoothly when the active masternode count is low, ADAM transitions deterministically across two block-version modes governed by consensus upgrade heights.

### A. Fallback Mode (Block Version 11)
Fallback Mode is designed for the bootstrap phase of the network (`UPGRADE_ADAM` $\le H <$ `UPGRADE_POMBL`). It operates without requiring active Masternode registration and is fully self-contained.
* **Miners Count ($N$)**: Dynamically determined by the size of the key pool $K-1$, where `vAdamMiners.size()` lies between `threshold` and `GetAdamMinersCount(nHeight) + 3` ($11 \le K \le 14$ Pre-Model D on Mainnet/Testnet, or up to $18$ if Model D is active prior to `UPGRADE_POMBL` as in Regtest `200..299`; keys are deterministic and the elected Coordinator is appended as the last element of `vAdamMiners`).
* **Consensus Threshold ($T$)**: Governed by `GetAdamThreshold(nHeight, nActiveMasternodes)` (`5` below `nAdamThresholdBootstrapLimit` while active Masternodes `< 8`, or immediately **`nAdamThresholdModelD = 8`** [`> 7` non-MN seats] under Model D + `UPGRADE_HARDENING_V4` as soon as `nActiveMasternodes >= 8`; post-bootstrap **`8`** under Model D [`nAdamThreshold = 7` Pre-Model D] on Mainnet/Regtest and **`3`** on Testnet).
* **Self-Contained Header Layout**: `vAdamMiners` stores all $K$ public keys (first $K-1$ elected miners, last key is the coordinator). `vAdamSolutions` stores the $K-1$ partial solutions.

### B. Standard Mode (Block Version 12)
Standard Mode represents the full cooperative Multi-Proof-Algorithm (PoMBL) consensus state with 3-permutation puzzle hashing.
* **Miners Count ($N$)**: Configured via `GetAdamMinersCount(nHeight)` (defined in `src/consensus/params.h` and initialized in `src/chainparams.cpp` to **`ADAM_MODELD_MINERS_COUNT = 15`** once `UPGRADE_MODELD` activates at **Block `200`** across Mainnet, Testnet, and Regtest, with fallback support for `nAdamMinersCount = 11` Pre-Model D).
* **Consensus Threshold ($T$)**: Governed by `GetAdamThreshold(nHeight, nActiveMasternodes)` (`5` below `nAdamThresholdBootstrapLimit` while active Masternodes `< 8`, jumping immediately to **`nAdamThresholdModelD = 8`** [`> 7` non-MN seats] under Model D + `UPGRADE_HARDENING_V4` once `nActiveMasternodes >= 8`; post-bootstrap **`8`** on Mainnet/Regtest under Model D [`nAdamThreshold = 7` Pre-Model D] or **`3`** on Testnet).
* **Elected Coordinator**: Under `UPGRADE_FAIRNESS` (Block `1`, `SelectAdamNodes`), the primary Coordinator is elected across all funded validators via proportional locked-capital VRF without per-track representative caps (**`4,200` per Active MN, `250` per `Coin-Lock`, and `10` per `Funded PoW-Lock`**), enforcing an **exact `>= 55%` Active MN security floor via `ADAM_FAIR_COORD_V5`** whenever `11 * sumNonMN > 9 * sumMN` under `UPGRADE_MODELD` (and preserving **`ADAM_FAIR_COORD_V4`** with an exact **`>= 75%` Active MN floor** whenever `3 * sumNonMN > sumMN` Pre-Model D; replacing the legacy `65 : 8 : 2` V2 caps and falling back to Bootstrap $\rightarrow$ Zero-Coin VRF only when no funded validators exist), and is distinct from the `15` (or `11` Pre-Model D) `vAdamMiners` entries.

### C. Deterministic Height-Gated Activation (`Consensus::UPGRADE_POMBL`)
The transition between Fallback Mode (Version 11) and Standard Mode (Version 12) is strictly height-gated by `Consensus::UPGRADE_POMBL` (`vUpgrades[Consensus::UPGRADE_POMBL].nActivationHeight` in `src/chainparams.cpp`), purely deterministic by block height:
* **Activation Heights**: Block **`200`** on Mainnet, Block **`200`** on Testnet, and Block **`300`** on Regtest.
* **Behavior**:
  - For `UPGRADE_ADAM <= nHeight < UPGRADE_POMBL`: blocks are built and validated as **Version 11** under Fallback Mode rules.
  - For `nHeight >= UPGRADE_POMBL`: `ComputeBlockVersion` produces **Version 12** blocks, and both `ContextualCheckBlockHeader` and `CheckBlock` strictly reject any block with `nVersion < 12` (`bad-version`).

### Network Configurations & Activation Heights
The transition of the cooperative consensus framework and deterministic Masternode layer consists of the following activation heights (`src/chainparams.cpp`):
1. **`Consensus::UPGRADE_DIP3`**: Activates KTDIP3 deterministic Masternodes in `evodb` along with Hot/Cold pure operator BLS separation and payout routing.
2. **`Consensus::UPGRADE_ADAM`**: Activates ADAM Fallback Mode (Block Version 11) and Dual-Track validator quotas.
3. **`Consensus::UPGRADE_POMBL`**: Activates ADAM Standard Mode / Multi-Proof-Algorithm (Block Version 12).
4. **`Consensus::UPGRADE_MODELD` & `UPGRADE_STAKE_MIN_DEPTH_V2`**: Enforces Model D reward splits / PoBLS consensus and increases Mainnet minimum PoS stake depth (`100 -> 600` blocks).
5. **`Consensus::UPGRADE_HARDENING_V4` (`"Hardening_v4"`, Height `1` across Mainnet / Testnet / Regtest)**: Activates VRF key maturity (`ADAM_VRF_KEY_MATURITY = 100`), `nProUpRegCooldownBlocks = 100`, mandatory `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` miner registration pinning (`"POWLKv4"`/`"SYBILV4"`), Model D bootstrap threshold `8` at `>= 8` MNs, LLMQ `floor(2N/3) + 1` BFT supermajority (`4-of-5..11-of-15`) & slot-aligned anti-equivocation (`QUORUM_EQUIVOCATION_GUARD_SECS = 25`, `QUORUM_MIN_SLOT_SETTLE_SECS = 15`), PoW `CoinStake` ban (`bad-cs-in-pow`), `M-4` PoSe fairness, R35-1 `5s` primary omission veto, and strict `PoM` uptime (`std::max(nRegisteredHeight, nPoSeRevivedHeight)`).
6. **`v1.6.0.0` Pre-Launch Hardening (`PROTOCOL_VERSION = 70984`, `MIN_PEER_PROTO_VERSION = 70984`)**: Permanently removes legacy centralized Spork infrastructure (`spork.*`, `sporkdb.*`, `rpc/spork.cpp`), fixes `consensus.strTreasuryPubKey` in chain parameters, unifies Mainnet & Testnet upgrades at Block `200`, and resolves fallback quorum livelock via `ComputeQuorumProposalSlot`, `25s` guard / `15s` slot settle, `ActiveProposalGuard::MarkBroadcastAttempted()`, and authoritative fallback coordinator handover.

| Network | `UPGRADE_DIP3` / `HARDENING_V4` | `UPGRADE_ADAM` / `nAdamCoordWeightV2Height` | `UPGRADE_ADAM_V2` / `nAdamOpenEntryHeight` | `UPGRADE_POMBL` (Std V12) | `UPGRADE_MODELD` / `STAKE_DEPTH_V2` | Target Spacing |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **Mainnet** | Block 1 / Block 1 | Block 200 (`DualTrack = 200`) / Block 1 | Block 200 / Block 1 | Block 200 | Block 200 / Block 200 (`600` confs -> `#601+`) | 30 seconds |
| **Testnet** | Block 1 / Block 1 | Block 200 (`DualTrack = 200`) / Block 1 | Block 200 / Block 1 | Block 200 | Block 200 / Block 200 (`30` confs) | 30 seconds |
| **Regtest** | Block 1 / Block 1 | Block 200 (`DualTrack = 1`) / Block 1 | Block 200 / Block 1 | Block 300 | Block 200 / Disabled | 10 seconds |

### D. Puzzle Difficulty Bit-Shift Parameters
To prevent a "false-positive flood" of puzzle solutions on the network while maintaining dynamic and configurable difficulty scaling across different block heights, ADAM applies difficulty bit-shifts defined in `Consensus::Params` (`src/adam.cpp` and `src/rpc/mining.cpp`):
* **V1 Difficulty Shift (`nAdamDifficultyShiftV1`)**: Bit-shift multiplier relaxing target difficulty in Fallback Mode (`nVersion == 11` or prior to `Consensus::UPGRADE_MODELD`). Value: `10` (on Mainnet, Testnet, and Regtest).
* **V2 Difficulty Shift (`nAdamDifficultyShiftV2`)**: Bit-shift multiplier relaxing target difficulty in Standard Mode (`nVersion >= 12`) once both `Consensus::UPGRADE_ADAM_V2` and `Consensus::UPGRADE_MODELD` are active. Value: `6` (on Mainnet, Testnet, and Regtest).
* **Effective Transition Height**: Because `fFallbackMode` remains active while `nVersion == 11` or `!NetworkUpgradeActive(nHeight, Consensus::UPGRADE_MODELD)`, `activeShift` transitions from `10` (`V1`) to `6` (`V2`) in production at **Block 200** on Mainnet and **Block 200** on Testnet (while Regtest skips puzzle target bounds in `VerifyAdamSolution` and sets `scaledTarget = ~UINT256_ZERO` for deterministic automated test solving).

During puzzle verification on Mainnet and Testnet, `scaledTarget` is derived by shifting the consensus target (`Target`) by `activeShift` and clamping to `powLimit`:

$$\text{scaledTarget} = \min\left(\text{Target} \ll \text{activeShift}, \text{powLimit}\right)$$

* $\text{activeShift} = \text{nAdamDifficultyShiftV1}$ (`10`) when `nVersion == 11`, `!NetworkUpgradeActive(nHeight, Consensus::UPGRADE_MODELD)`, or `!NetworkUpgradeActive(nHeight, Consensus::UPGRADE_ADAM_V2)`.
* $\text{activeShift} = \text{nAdamDifficultyShiftV2}$ (`6`) when `nVersion >= 12` and both `Consensus::UPGRADE_MODELD` and `Consensus::UPGRADE_ADAM_V2` are active.

### E. Starting Difficulty Limit (powLimit)
To prevent blocks 1–199 from being mined too quickly (which led to split forks and quorum deadlocks), the starting difficulty target `powLimit` is set to:

$$
\text{powLimit} = ({\sim}\text{UINT256}\underline{\hspace{0.4em}}\text{ZERO}) \gg 20
$$

On Mainnet and Testnet, this is exactly `1/2^20` (equivalent to the genesis block's `nBits` of `0x1e0ffff0`). It ensures blocks are naturally spaced out at approximately 30 seconds from genesis, allowing nodes to establish stable P2P connections and maintain a unified chain tip.

---

## 3. Verifiable Random Function (VRF) & Rolling Seeds

To prevent **grinding attacks** (where miners alter transactions or nonces to manipulate the hash of block $H$, thereby skewing the leader election for block $H+1$), ADAM implements a **Verifiable Random Function (VRF) Rolling Seed** model.

### Mathematical Formulation
For any block height $H$ where the ADAM network upgrade (`Consensus::UPGRADE_ADAM`) is active:

$$\text{Seed}_H = \text{Hash}\left(\text{Seed}_{H-1} \mathbin{\Vert} \text{VRFProof}_{H-1}\right)$$

Where:
* The election seed $\text{Seed}$ at height $H$ is used to determine the leaders for block $H+1$.
* The VRF proof $\text{VRFProof}$ at height $H-1$ is the deterministic signature generated by the elected **Coordinator** of block $H-1$ on the previous seed at height $H-2$: registered **KTDIP3** Masternodes (`UPGRADE_DIP3 = 1` Mainnet & Testnet) sign purely with their on-chain `blsPubKeyOperator` (`SignBLSOperatorOnly` / `VerifyAdamOrDip3Signature` with empty `ecdsaSig`), whereas pre-DIP3/non-MN validators use hybrid BLS12-381 + ECDSA fallback (`SignBLSWithECDSAFallback` / `VerifyBLSWithECDSAFallback`). Under `UPGRADE_HARDENING_V4` (`Height 1`), all Coin-Lock, Funded PoW-Lock, and Zero-Coin miner registrations MUST prepend `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` (`bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls`), `VerifyAdamOrDip3Signature` enforces signing solely with that registration-pinned BLS key, and **`ADAM_VRF_KEY_MATURITY = 100` blocks** (`src/adam.h`) plus `consensus.nProUpRegCooldownBlocks = 100` (`bad-proupreg-cooldown` on `ProUpRegTx` operator key rotations via `nOperatorKeyHeight`) prevent newly registered or rotated keys from influencing Coordinator VRF / PoBLS fallback priority before maturation.
* Under the hybrid non-MN/pre-DIP3 scheme, the Coordinator signs the BLS public key using their ECDSA private key (and pins the `48`-byte BLS key + `96`-byte PoP directly in the V4 registration output and fork-aware `PinnedBLSEntry` tracking `blockHash` + active-chain predicate), while KTDIP3 binds `blsPubKeyOperator` directly in `ProRegTx` / `evodb`. Both paths yield a unique deterministic BLS signature per seed, making the rolling seed completely immutable and unpredictable until the Coordinator signs and broadcasts it.

### Node Selection (SSLE)
The election of miners and coordinator is performed by `SelectAdamNodes()` inside `src/adam.cpp`:
1. Compile the active node pool (the registered Masternode list and active registered miners via Coin-Lock or PoW-Lock).
2. The selection pool is network-dependent:
   * **Mainnet & Testnet**: The pool is constructed dynamically from active Masternodes and active registered miners. However, to ensure stable block production before active masternodes or registrations are established, as long as the block height is below the bootstrap limit (`nAdamBootstrapLimit` = **2,500** on Mainnet under `UPGRADE_FAIRNESS` [legacy `44,850`], or `100,000` on Testnet), the network automatically scans the block producers (coinbase outputs) from blocks 1 to 199 and adds their public keys to the selection pool. This prevents chain stalls before active masternodes or registrations are established.
   * **Regtest**: The pool automatically bypasses external registrations and includes 20 deterministic bootstrap public keys (`0..19`) to facilitate automated testing across the 15-seat Model D committee, Coordinator, and standby slots:

     $$
     \text{Pool}_{\text{bootstrap}} = \lbrace \text{DeterministicPubKey}_0, \dots, \text{DeterministicPubKey}_{19} \rbrace
     $$

3. **Compute a unique hash rank for each node in the selection pool based on the rolling seed**:

   $$\text{Rank}_i = \text{Hash}\left(\text{Seed}_H \mathbin{\Vert} \text{PubKey}_i\right)$$

4. **Sort the pool in ascending order of their $\text{Rank}_i$**.
5. **Dual-Track Committee Election (`8 + 2 + 5` Balanced Model D vs `7 + 1 + 3` Pre-Model D; `nAdamDualTrackHeight` = 200 on Mainnet/Testnet, 1 on Regtest; must always be set to a future block height $\ge$ `UPGRADE_ADAM` when activated on an existing chain)**:
   When `IsAdamDualTrackActive(H)` is true (`H >= consensus.nAdamDualTrackHeight`), the $M = \text{GetAdamMinersCount}(H)$ validator seats (`15` under Balanced Model D from `UPGRADE_MODELD`; `11` Pre-Model D) are partitioned into two tracks via `ElectDualTrackValidators()` with strict quota isolation and ordered spillover:
   * **Track 1 — Collateralized Track (`ADAM_MODELD_COLLATERALIZED_TRACK_QUOTA = 10` seats under Model D; `ADAM_COLLATERALIZED_TRACK_QUOTA = 8` Pre-Model D)**:
     - **Sub-Track 1A (Active Masternodes — `8` seats Model D [`32%` validator share]; `7` seats Pre-Model D)**: Reserved for **Active Masternodes (`4,200 KRISTA` collateral)**. Enforced at compile time via `static_assert(ADAM_MODELD_MASTERNODE_TRACK_QUOTA >= ADAM_MODELD_MAX_CONSENSUS_THRESHOLD)` (`8 >= 8`) and Pre-Model D `static_assert(ADAM_MASTERNODE_TRACK_QUOTA >= 7)` so Active Masternodes alone can always form a post-bootstrap quorum (`GetAdamThreshold = 8` Model D / `7` Pre-Model D).
     - **Sub-Track 1B (Coin-Lock — `2` isolated seats Model D [`8%`]; `1` seat Pre-Model D)**: Strictly isolated to **`2` `250 KRISTA` Coin-Lock** validators under Model D (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 2`; `1` Pre-Model D via `ADAM_COIN_LOCK_TRACK_QUOTA = 1`). When fewer than the quota of `Coin-Lock` validators exist, vacant seats immediately spill over to remaining Active Masternodes (`4,200 KRISTA`). `AutoRegisterMiner` likewise checks `< 2` Coin-Lock seats under Model D (`< 1` Pre-Model D) after Funded PoW-Locks are populated.
   * **Track 2 — Open PoW Track (`ADAM_MODELD_OPEN_POW_TRACK_QUOTA = 5` seats [`20%` total] under Model D; `ADAM_OPEN_POW_TRACK_QUOTA = 3` Pre-Model D)**: Reserved for Open PoW miners (`PoW-Lock` with `10 KRISTA` CLTV lock, `Block 1..199` bootstrap keys, and `Zero-Coin PoW`). Under `UPGRADE_HARDENING_V2`, `UPGRADE_FAIRNESS`, `UPGRADE_HARDENING_V4` (`nActivationHeight = 1`), and **`UPGRADE_ADAPTIVE_POW` (`1` Mainnet/Testnet, `800` Regtest)**, `ElectDualTrackValidators` enforces strict economic priority within Track 2 (`Tier 2A: Funded 10 KRISTA PoW-Lock competing by VRF -> Tier 2B: Block 1..199 Bootstrap -> Tier 2C: 0 KRISTA Zero-Coin PoW`, gated at `< GetAdamMinersCount(h) + 2` funded keys [`< 17` Model D / `< 13` Pre-Model D] prior to `nAdamOpenEntryHeight` and expanded under `UPGRADE_FAIRNESS` to `MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 240` active keys with `HashX11KVS` 15-bit Mainnet baseline scaling adaptively to `19-bit` Zero-Coin [`0/20/40/80/160`] and `20-bit` Funded PoW-Lock [`0/30/60/120/240/480`] anchored at `pindexChallenge` under `"POWLKv4"`/`"SYBILV4"` binding `Hash(challenge || blsPubKey)`, `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` pinning, LevelDB `"adamregcache_v4"` with reorg-safe block-hash-keyed bootstrap lookup, `20`-block Zero-Coin challenge window [`10` pre-upgrade], and `240`-block lease TTL [`50` post-Model-D on Testnet/Regtest]), and from **`nAdamOpenEntryHeight`** (`1` across Mainnet, Testnet, and Regtest) onward permanently reserves **2 of the 5 Track 2 seats (`8%`) as Open-Entry slots** under Model D (`ADAM_MODELD_ZERO_COIN_OPEN_SEATS = 2`, `1` Pre-Model D fallback) for `0 KRISTA` `Zero-Coin PoW` newcomers (`0` Coordinator weight, spilling to `Funded PoW-Lock` / `Bootstrap` if vacant), while the remaining **3 Track 2 seats (`12%`)** (`2` Pre-Model D) go to `10 KRISTA` `Funded PoW-Lock` / `Bootstrap`. Unselected `Coin-Lock` keys are strictly excluded from `Tier 2A`.
   * **Ordered Empty-Seat Spillover & Standby Priority**: If any seats remain vacant across the `15`-validator committee (`11` Pre-Model D), they are filled in strict priority order: **Active Masternodes (`4,200 KRISTA`) $\to$ Open PoW (`10 KRISTA` `PoW-Lock` $\to$ `Bootstrap` $\to$ `Zero-Coin PoW`) $\to$ unselected `Coin-Lock` (`250 KRISTA`, last-resort liveness fallback)**. Standby queues follow the exact same `Active MN -> Open PoW -> Coin-Lock` priority.
   * This guarantees that all `15` Model D validator seats (`11` Pre-Model D) are always filled while protecting `4,200 KRISTA` Active Masternodes (`8` validator seats + `>= 55%` Coordinator VRF floor under Model D), giving `250 KRISTA` Coin-Locks a dedicated `2`-seat sub-track without permitting multi-seat domination, and guaranteeing Open PoW `5` seats (`3` Funded + `2` Free Entry).
   * **Grace Windows, Standby Validator Handover ($t \ge 60\text{s}$), & Equal Work → Equal Pay (`UPGRADE_FAIRNESS`)**:
     - Under `UPGRADE_FAIRNESS` (non-Regtest), block templates wait up to **`ADAM_SOLUTION_GRACE_WINDOW_MS = 3,000 ms`** (`CreateNewBlock`) after reaching quorum threshold so slower committee peers can deliver up to `15/15` solutions under Model D (`11/11` Pre-Model D), plus up to **`LLMQ_SIG_GRACE_WINDOW_MS = 1,000 ms`** during LLMQ signature collection before sealing `vQuorumSig`.
     - If a block is delayed by $\ge 60\text{s}$ (`ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS = 60`, advancing in `ADAM_COMMITTEE_FALLBACK_SLOT_SECS = 30` slots), any silent seat in the `15`-validator committee (`11` Pre-Model D) that has not submitted a solution may be filled ONLY by a **same-track** standby validator (`MN -> MN`, `Coin-Lock -> Coin-Lock`, `Open PoW -> Open PoW`, using standby `poolIdx` slots `m >= 15` under Model D vs `m = 11..16` Pre-Model D) from `vStandbyMiners` in strict sequential rank order within that track (`k_t > prevStandbyIdxInTrack[t]` and `k_t < nReplacedInTrack[t] + nSlot`), without displacing any honest primary validator that already solved its puzzle. Both `ResolveAdamCommitteeForTime` and `ValidateAdamCommitteeForTime` resolve validator tracks against the block's `CCoinsViewCache* pView` so reorg and initial-sync validation match `SelectAdamNodes` identically.
     - Under **`UPGRADE_FAIRNESS` & `UPGRADE_HARDENING_V4` (Block 1)**: Starting at Block `200`, Balanced Model D (`200+` Mainnet / Testnet / Regtest) activates immediately and distributes **`5%` Passive MN (`0.7905 KRISTA`) / `10%` Signer-Only LLMQ (1-block lag, V4 `M-4` PoSe fairness: `-5` recovery on signing with no `+5` penalty on LLMQ non-signing, `1.5810 KRISTA`) / `25%` Producer (`3.9525 KRISTA`: `25% + nFees` Coordinator in PoW; `22%` Staker [`3.4782 KRISTA` + `100%` `nFees`] + `3%` Signing Coordinator [`0.4743 KRISTA`] in PoS) / `60%` Active Validators (`9.4860 KRISTA` across `15` seats = exact `4.00%` / `0.6324 KRISTA` per solved seat, `0` remainder when `15/15` solve)** (while legacy fallback configurations with `UPGRADE_MODELD > 200` distribute `25%` Producer / `75%` across `11` seats [`~6.818%` / `1.07795454 KRISTA`] via `IsAdamValidatorSplitActive`). **Equal Work → Equal Pay** pays EVERY solved seat (`!vAdamSolutions[i].empty()`, mandatory 33B compressed pubkey) the exact same `nPartSplitTotal / GetAdamMinersCount(nHeight)` share regardless of MN, Coin-Lock, or Open-PoW track (remainder awarded only when all `15/15` [or `11/11` Pre-Model D] seats solve). Unsolved seats receive `0%`, and all unclaimed validator/LLMQ shares (`nUnclaimedPartSplit`) split **50% Automatic Protocol Burn + 50% Developer Treasury** while the Coordinator retains its full producer share (`25%` in PoW, `3%` Model D / `5%` Pre-Model D in PoS) when rescuing a stalled block (under `M-4`, silent primary ADAM committee members displaced by standby substitution accrue `+5` PoSe penalty alongside missed primary coordinators `+5`). Furthermore, during LLMQ block proposal validation (`qblockprop`, evaluated only when the node's current tip matches `msg.block.hashPrevBlock`), alongside the $t \ge 60\text{s}$ anti-substitution veto when a primary seat $i$ is replaced (`vAdamMiners[i] != vExpectedMiners[i]`) despite a valid cached primary solution, under V4 (R35-1) LLMQ members also veto any proposal omitting a primary validator's solution (`vAdamMiners[i] == vExpectedMiners[i] && vAdamSolutions[i].empty()`) if a valid solution is locally cached for **`>= 5s`** (`mapAdamSolutionFirstSeen`), refusing to sign `QUORUMSIGSHARE`.
     - If a block remains stalled for $\ge 120\text{s}$ (`ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS = 120`), `GetAdamEffectiveThreshold(nHeight, nTimeElapsed, nActiveMasternodes)` relaxes the required quorum threshold by `1` every `60s` (`ADAM_THRESHOLD_RELAXATION_SLOT_SECS = 60`): under Balanced Model D (`UPGRADE_MODELD`) + `UPGRADE_HARDENING_V4`, `GetAdamThreshold(nHeight, nActiveMasternodes)` enforces **`8`** (`> 2 Coin-Lock + 5 Open PoW = 7` non-MN seats and `<= 8` MN seats) immediately during bootstrap (`nHeight < nAdamThresholdBootstrapLimit`) as soon as `nActiveMasternodes >= 8` — keeping the relaxed floor at **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8`** so at least `1` Active Masternode is always required whenever `>= 8` MNs exist (falling back to `5` relaxing to `ADAM_MIN_RELAXED_THRESHOLD_BOOTSTRAP = 3` only while active MNs `< 8`). Pre-Model D uses `ADAM_MIN_RELAXED_THRESHOLD = 5` (`> 1 Coin-Lock + 3 Open PoW = 4` non-MN seats) whenever post-bootstrap OR active MNs $\ge 7$, relaxing to `ADAM_MIN_RELAXED_THRESHOLD_BOOTSTRAP = 3` only during sparse bootstrap when active MNs $< 7$. Header-only validation (`ContextualCheckBlockHeader`) passes `0` for `nActiveMasternodes` (since the block's UTXO view is not yet available at header check time, avoiding false bans during sync/reorg), while full block validation (`CheckFormsOfWork`) strictly enforces `GetActiveMasternodePoolCount(nHeight - 1, pView)` against the block's actual UTXO view.
     - Node-wide version-independent single-block-per-parent guard (`ActiveProposalGuard` in `src/miner.cpp`) prevents any node from concurrently or sequentially producing both a PoW block and a PoS block for the same `(parentHash, coordinatorKey)` across all block versions (`v11` and `v12`).
6. **Proportional Locked-Capital Coordinator VRF (`SelectAdamNodes` under `UPGRADE_FAIRNESS` & `UPGRADE_HARDENING_V4`)**:
   * **Funded Pool Active (`totalFundedWeight > 0`)**: Under `UPGRADE_FAIRNESS`, `SelectAdamNodes` assigns proportional capital weights without per-track representative caps (**`4,200` per Active MN, `250` per `Coin-Lock`, and `10` per `Funded PoW-Lock`**), scaling MN weights proportionally in exact 256-bit `arith_uint256`:
     - **VRF Key Maturity (`UPGRADE_HARDENING_V4`, `ADAM_VRF_KEY_MATURITY = 100` blocks)**: Newly registered or operator-rotated validator keys must remain continuously registered/unrotated for at least **`100` blocks** before entering `maturedCandidates` (`totalMaturedWeight > 0`). `SelectAdamNodes` draws the primary Coordinator strictly from `maturedCandidates`, falling back to `weightedCandidates` only when zero funded candidates have reached `100`-block maturity.
     - **Balanced Model D (`ADAM_FAIR_COORD_V5`, active when `IsModelDActive(height)`)**: Enforces an **exact `>= 55%` Active MN security floor** whenever `11 * sumNonMN > 9 * sumMN` (scaling MN weight by `11 * sumNonMN` and non-MN weights by `9 * sumMN`), hashed via `Hash(Seed_H, "ADAM_FAIR_COORD_V5") mod drawTotalWeight`.
     - **Pre-Model D Fallback (`ADAM_FAIR_COORD_V4`, when `UPGRADE_MODELD` is not yet active)**: Enforces an **exact `>= 75%` Active MN security floor** whenever `3 * sumNonMN > sumMN` (scaling MN weight by `3 * sumNonMN` vs `1 * sumMN`), hashed via `Hash(Seed_H, "ADAM_FAIR_COORD_V4") mod drawTotalWeight`.
     Both epochs replace the legacy `65:8:2` (`ADAM_QUAD_COORD_V3`) scheme while preserving `0` Coordinator weight for `0-KRISTA` Open-Entry miners whenever any funded validator exists.
   * **Bootstrap / Zero-Coin Fallback (`totalFundedWeight == 0`)**: Only when zero funded validators exist in the pool is the primary **Coordinator** elected from the highest VRF-ranked `Block 1..199` Bootstrap key (or `Zero-Coin PoW` key if Bootstrap is also empty), ensuring `Zero-Coin PoW` keys can never win Coordinator while any funded or bootstrap validator exists.

---

## 4. Block Header Extensions & Serialization

When the ADAM network upgrade (`Consensus::UPGRADE_ADAM`) is active, blocks are serialized using **Version 11** (Fallback Mode) or **Version 12** (Standard Mode) block structures. The `CBlockHeader` class in `src/primitives/block.h` is extended with four new fields:

```cpp
class CBlockHeader {
public:
    // Legacy fields...
    int32_t nVersion;
    uint256 hashPrevBlock;
    uint256 hashMerkleRoot;
    uint32_t nTime;
    uint32_t nBits;
    uint32_t nNonce;

    // ADAM Extended fields (Version >= 11)
    std::vector<CPubKey> vAdamMiners;                  // Public keys of elected miners (and coordinator in v11)
    std::vector<std::vector<unsigned char>> vAdamSolutions; // Serialized partial solutions (nonce + miner signature)
    std::vector<unsigned char> vAdamVRFProof;          // Coordinator's VRF signature on previous seed
    std::vector<unsigned char> vAdamCoordinatorSig;    // Coordinator's signature on final block header hash
};
```

### 4.1 Hashing and Serialization Order
Unlike `vAdamCoordinatorSig` (which signs the finished block header hash and is excluded from `GetHash()`), `vAdamVRFProof` is generated *before* the block hash is computed. It is included in the block header serialization during `GetHash()`, ensuring the VRF proof is cryptographically locked into the header.

### 4.2 Block Hashing Chain (Stateless)
To calculate the block hash (`CBlockHeader::GetHash()`), ADAM hashes the serialized header (excluding `vAdamCoordinatorSig` and the LLMQ `vQuorumSig` if version 12) through a chain of $M$ sequential hashing rounds corresponding to the elected miners, governed by `bool fFallbackMode = (nVersion == 11) || (vAdamMiners.size() == vAdamSolutions.size() + 1);`:
* In fallback mode (`nVersion == 11` or headers with an appended Coordinator where `vAdamMiners.size() == vAdamSolutions.size() + 1`): $M = \text{vAdamMiners.size()} - 1$.
* In standard mode (`nVersion == 12` with `vAdamMiners.size() == vAdamSolutions.size()`): $M = \text{vAdamMiners.size()}$ (so all **15** Model D seats and **11** Pre-Model D seats hash in 3-permutation mode).

For each round $i \in \lbrace 0, \dots, M-1 \rbrace$:
1. Derive a unique round hash from the previous block hash and round index:

   $$\text{roundHash}_i = \text{Hash}\left(\text{hashPrevBlock} \mathbin{\Vert} i\right)$$

2. Extract the first byte $v_i = \text{roundHash}_i[0]$.
3. Calculate an odd coprime multiplier $m_i$:

   $$m_i = v_i \mid 1$$

   If $m_i < 3$, set $m_i = 3$. This ensures the multipliers are coprime to $2^{256}$, preserving 100% entropy.
4. Perform the round hashing:
   - **Fallback Mode (Version 11)** (where $\text{algo}_i = \text{kUniformAlgos}[\text{Hash}(\text{hashPrevBlock} \mathbin{\Vert} \text{vAdamMiners}[i]) \pmod{17}]$ under `UPGRADE_FAIRNESS`):
     - **Round 0**: $H_0 = \text{CalculateAdamPuzzleHash}(\text{algo}_0, \text{SerializedHeader}) \times m_0 \pmod{2^{256}}$, setting $H_{\text{prev}} = H_0$.
     - **Round $i > 0$**: $H_i = \text{CalculateAdamPuzzleHash}(\text{algo}_i, H_{\text{prev}}) \times m_i \pmod{2^{256}}$, updating $H_{\text{prev}} = H_i$.
   - **Standard Mode (Version 12)**:
     - **Round 0**:
       * Derive 3-permutation algorithms $\text{algo1}$, $\text{algo2}$, $\text{algo3}$ via `GetAdam3PermutationAlgos(hashPrevBlock, vAdamMiners[0])`.
       * Compute:

         $$H_0^{(3)} = \text{CalculateAdamPuzzleHash}(\text{algo3}, \text{SerializedHeader})$$

         $$H_0^{(2)} = \text{CalculateAdamPuzzleHash}\left(\text{algo2}, \left( H_0^{(3)} \times 1 \right) \pmod{2^{256}}\right)$$

         $$H_0 = \text{CalculateAdamPuzzleHash}\left(\text{algo1}, \left( H_0^{(2)} \times 1 \right) \pmod{2^{256}}\right)$$

       * Apply multiplier:

         $$H_{\text{prev}} = (H_0 \times m_0) \pmod{2^{256}}$$

     - **Round $i > 0$**:
       * Derive 3-permutation algorithms $\text{algo1}$, $\text{algo2}$, $\text{algo3}$ via `GetAdam3PermutationAlgos(hashPrevBlock, vAdamMiners[i])`.
       * Compute:

         $$H_i^{(3)} = \text{CalculateAdamPuzzleHash}(\text{algo3}, H_{\text{prev}})$$

         $$H_i^{(2)} = \text{CalculateAdamPuzzleHash}\left(\text{algo2}, \left( H_i^{(3)} \times (i + 1) \right) \pmod{2^{256}}\right)$$

         $$H_i = \text{CalculateAdamPuzzleHash}\left(\text{algo1}, \left( H_i^{(2)} \times (i + 1) \right) \pmod{2^{256}}\right)$$

       * Apply multiplier:

         $$H_{\text{prev}} = (H_i \times m_i) \pmod{2^{256}}$$

The final hash $H_{\text{prev}}$ after round $M - 1$ is returned as the block hash.

---

## 5. Consensus Validation Rules

When a block is received, `CheckBlock()` and `CheckFormsOfWork()` in `src/main.cpp` enforce the following validations if the ADAM network upgrade (`Consensus::UPGRADE_ADAM`) is active:

1. **Version Enforcement & Downgrade Prevention**:
   - When `Consensus::UPGRADE_ADAM` is active (`nHeight >= 200`), the block version must be at least `11`.
   - When `Consensus::UPGRADE_POMBL` is active (`vUpgrades[Consensus::UPGRADE_POMBL].nActivationHeight`: `200` on Mainnet, `200` on Testnet, `300` on Regtest), both `ContextualCheckBlockHeader` and `CheckBlock` strictly require `block.nVersion >= 12` and reject any `block.nVersion < 12` block with a `bad-version` DoS error to prevent downgrade attacks.

2. **Miners & Solutions Sizing**:
   - **Version 11 (Fallback Mode)**:
     - `vAdamMiners` size must be between `threshold` and `GetAdamMinersCount(nHeight) + 3` (`11` to `14` Pre-Model D on Mainnet/Testnet, or up to `18` if Model D is active prior to POMBL as on Regtest `200..299`).
     - `vAdamSolutions` size must be `vAdamMiners.size() - 1` (or `vAdamMiners.size()`, with only the first `vAdamMiners.size() - 1` committee slots evaluated).
     - The Coordinator to verify is the last element of `vAdamMiners` (`vAdamMiners.back()`).
   - **Version 12 (Standard Mode)**:
     - `vAdamMiners` size must match exactly `GetAdamMinersCount(nHeight)` (**`15` under Model D**, `11` Pre-Model D).
     - `vAdamSolutions` size must match exactly `vAdamMiners.size()` (**`15` under Model D**, `11` Pre-Model D).
     - The Coordinator is derived from `SelectAdamNodes` (or `GetAdamFallbackCoordinatorForSlot` when $t \ge 45\text{s}$).

3. **VRF Proof Validation**: The `vAdamVRFProof` must be verified against the previous rolling seed $\text{Seed}_{H-1}$ and must be a valid signature matching the public key (or registered **KTDIP3** `blsPubKeyOperator` under `UPGRADE_DIP3`, or V4 registration-pinned BLS key under `UPGRADE_HARDENING_V4`) of the expected Coordinator via `VerifyAdamOrDip3Signature` / `VerifyBLSWithECDSAFallback`.

4. **Election Path Validation**: On Mainnet and Testnet, in both Version 11 (`vAdamMiners[0..M-1]`) and Version 12 (`vAdamMiners[0..14]` under Model D, `vAdamMiners[0..10]` Pre-Model D), the committee public keys must match `SelectAdamNodes` (or a valid same-track standby handover verified via `ValidateAdamCommitteeForTime` when $t \ge 60\text{s}$); only Regtest skips the Version 11 election path check for self-contained unit tests.

5. **Partial Solutions Validation**:
   - The number of valid partial solutions must meet the effective quorum threshold governed by `GetAdamEffectiveThreshold(nHeight, nBlockTimeDiff, nActiveMasternodes)` (whose baseline `GetAdamThreshold(nHeight, nActiveMasternodes)` is `5` below `nAdamThresholdBootstrapLimit` [block 50,000 on Mainnet, 100,000 on Testnet, 1,000 on Regtest] while active MNs `< 8`, or immediately **`nAdamThresholdModelD = 8`** under Model D + `UPGRADE_HARDENING_V4` once `nActiveMasternodes >= 8`, and post-bootstrap **`8`** under Model D [`nAdamThreshold = 7` Pre-Model D] on Mainnet/Regtest or `3` on Testnet, relaxing at $t \ge 120\text{s}$ as detailed in Section 3).
   - Each solution is parsed into a `nonce` and a `signature`.
   - The puzzle hash is calculated using the algorithm(s) assigned to the miner:
     - In **Version 11 (Fallback Mode)**:

       $$\text{PuzzleHash} = \text{CalculateAdamPuzzleHash}\left(\text{algoIndex}, \text{Seed}_H \mathbin{\Vert} \text{MinerPubKey}_i \mathbin{\Vert} \text{Nonce}_i\right)$$

       where $\text{algoIndex} = \text{kUniformAlgos}[\text{Hash}(\text{Seed}_H \mathbin{\Vert} \text{MinerPubKey}_i) \pmod{17}]$ under `UPGRADE_FAIRNESS` (`17` uniform single-pass hashing algorithms, excluding asymmetric `X11KVS`; legacy pre-Fairness used `% 18`).
     - In **Version 12 (Standard Mode)**: Uses a 3-permutation selector scheme $\text{GetAdam3PermutationAlgos}(\text{hashPrevBlock}, \text{MinerPubKey}_i)$ that deterministically selects 3 distinct hashing algorithms ($\text{algo1}$, $\text{algo2}$, and $\text{algo3}$) out of the `17` single-pass algorithms (`4,080` permutations, excluding `X11KVS`, with mandatory `33`-byte compressed validator pubkey enforcement under `UPGRADE_FAIRNESS`). The solver compounds the three algorithms:

       $$\text{PuzzleHash} = \text{algo1}\left( (\text{minerIdx} + 1) \times \text{algo2}\left( (\text{minerIdx} + 1) \times \text{algo3}(\text{Challenge}) \right) \right) \pmod{2^{256}}$$

       where $\text{Challenge} = \text{Seed}_H \mathbin{\Vert} \text{MinerPubKey}_i \mathbin{\Vert} \text{Nonce}_i$.
    - The `PuzzleHash` must satisfy the target difficulty defined by `nBits` (relaxed to $\text{scaledTarget} = \text{Target} \ll \text{activeShift}$, as described in Section 2.D).
   - The signature must be verified against `MinerPubKey_i` (and its V4 registration-pinned BLS key under `UPGRADE_HARDENING_V4` via `VerifyAdamOrDip3Signature`) signing the `PuzzleHash`.

6. **Coordinator Signature Validation & PoW CoinStake Ban**: The `vAdamCoordinatorSig` must be verified against the expected Coordinator's public key (or registered **KTDIP3** `blsPubKeyOperator` under `UPGRADE_DIP3`, or V4 registration-pinned BLS key) signing the final block header hash (excluding the signature itself) via `VerifyAdamOrDip3Signature` / `VerifyBLSWithECDSAFallback`. Additionally, under `UPGRADE_HARDENING_V4`, any `IsCoinStake()` transaction included in a PoW block (`!block.IsProofOfStake()`) is strictly rejected (`bad-cs-in-pow`), and `fAllowCoinStake` strictly gates `CheckTxInputs`.

---

## 6. Wallet & RPC API Integration

To support developers and mining pool operators, the RPC API exposes the cooperative consensus fields:

### `getblocktemplate` Request & Response
External miners (`cpuminer-opt -a adam`, `ccminer -a adam`) may pass a JSON template request object containing `"mineraddress"` (`{"mineraddress": "<KRISTA_address>"}`) to target a specific registered validator or Masternode operator seat held by the wallet.
When `nVersion >= 11`, `getblocktemplate` operates in two response modes depending on the caller's role in the current round:
* **External Committee Puzzle Work Response** (returned when a locally held validator key or the requested `"mineraddress"` is elected as a committee validator and has not yet submitted a puzzle solution for the current tip):
  * `capabilities`, `version` (`11` in Fallback Mode or `12` in Standard PoMBL Mode), `previousblockhash`, `transactions` (`[]`), `bits`, `height`, `curtime`
  * `target`: Hex-encoded 256-bit relaxed puzzle target (`scaledTarget = Target << activeShift`).
  * `puzzleheader`: 80-byte hex-encoded puzzle input prefix (`32-byte adamSeed || 0x21 || 33-byte compressed myMinerKey || 10-byte zero padding || 4-byte nonce slot`).
  * `powalgo`: Assigned puzzle algorithm descriptor — `"<algo>"` in Version 11 (e.g., `"hamsi"`) or `"<algo1>+<algo2>+<algo3>+<minerIdx>"` in Version 12 (e.g., `"whirlpool+fugue+haval+0"`).
* **Waiting Response** (returned when no local/specified validator key is elected in the current round, its puzzle is already solved for the current tip, or the active pool is empty — preventing wasted CPU/GPU cycles without falling back to classic BIP22):
  * `capabilities`, `version`, `previousblockhash`, `transactions` (`[]`), `height`, `curtime`, and `"status": "waiting_for_election"`.
* **Coordinator Full Block Template vs. `getblock` JSON Fields**:
  * When `getblocktemplate` assembles a full Coordinator block template (`src/rpc/mining.cpp`), it exposes lowercase `adamminers` (array of hex-encoded compressed public keys), `adamsolutions`, `adamvrfproof`, and `adamcoordinatorsig`.
  * When `getblock` serializes a confirmed or candidate block via `blockToJSON` (`src/rpc/blockchain.cpp`), it exposes camelCase `vAdamMiners` (array of Base58Check KRISTA addresses via `EncodeDestination(miner.GetID())`), `vAdamSolutions`, `adamSeatAlgos` (assigned V11 single or V12 3-permutation algorithm strings per committee seat), `adamCoordinator` (resolved Coordinator Base58Check address), `vAdamVRFProof`, `vAdamCoordinatorSig`, `vQuorumSig`, and `adamQuorumSigners` (`signedCount`, `quorumSize`, `threshold`, `verified`, and `signers` array).

### `generate` RPC & Qt Wallet Miner Hub
The `generate` / `setgenerate` RPCs and the **KristaTech-Qt Miner Hub** (`MINER HUB` tab, `MinerHubWidget`) handle cooperative block assembly and puzzle solving for ADAM blocks. Instead of performing traditional high-difficulty hash grinding, the node:
1. Determines which local wallet/Masternode keys are elected as Committee Validators or Coordinator based on the rolling seed.
2. Solves lightweight partial PoW puzzles across all locally held elected validator seats and broadcasts `ADAMSOL` messages (and on peer `VERACK` sends up to `MAX_ADAMSOL_SYNC_PER_PEER = 32` cached current-tip `ADAMSOL` messages via `CollectCachedAdamSolutionsForTip`, re-broadcasting every `60s` while stalled past fallback timeout; `AutoRegisterMiner` skips only when `!amnodeman.GetActiveMasternodesCopy().empty()`).
3. If elected as Coordinator, collects committee solutions, pays the PoW Block Producer coinbase share (`vout[0]`) directly to the elected Coordinator's address (or its Masternode cold payout `scriptPayout` / optional `scriptOperatorPayout` split when backed by `4,200 KRISTA` KTDIP3 collateral), deterministically signs the VRF proof and final block hash (requesting an active-MN-scaled LLMQ `vQuorumSig` — **`4-of-5`, `7-of-9`, `8-of-11`, or `11-of-15`** under `UPGRADE_HARDENING_V4` [`floor(2N/3)+1`]; Pre-V4 `3-of-5..8-of-15` — once Model D is active), and submits the finished block to the network. The standalone **MINER HUB** TopBar tab includes **Full Screen (`F11` / `Esc`)** monitoring, 1-click CPU mining, non-blocking 1-click `PoW-Lock` / `Coin-Lock` registration (including Open-Entry `0 KRISTA` mining and automatic promotion to funded locks), `< 240`-block expiring/expired lock warnings (`<= 24` blocks for leases) with inline `Unlock & Renew`, external RPC miner (`cpuminer`/`ccminer`) detection, live committee role & `ADAMSOL` badges, sortable columns, custom labels, and 1-click masked `cpuminer` command copy.

---

## 7. Proof-of-Stake (PoS) Integration & Cooperative PoS

ADAM does not replace Proof-of-Stake (PoS) but integrates with it to form a **Hybrid Cooperative PoS** consensus mechanism where PoS and PoW (ADAM cooperative mining) function together.

In traditional PoS, block production is determined solely by the staking weight (the amount of coins held in a wallet). In ADAM, this is combined with the cooperative miner-coordinator validation loop to prevent block grinding, selfish staking, and targeted leader DoS.

### The Staking and Cooperative Lifecycle (Block height $\ge$ 200)

Once the network upgrade `Consensus::UPGRADE_POS` activates (at block height 200 on Mainnet), block generation transitions from pure Cooperative PoW to Hybrid Cooperative PoS, where PoW cooperative mining and PoS staking run in parallel:

> [!IMPORTANT]
> **No Single-Signature PoS Blocks:** Proof-of-Work (ADAM cooperative mining) never ends or gets disabled in favor of PoS. Every PoS block in KristaTech is hybrid, requiring the validation of PoW puzzles solved by elected ADAM miners, and must be double-signed by the staker's key (`vchBlockSig`) and the elected ADAM coordinator's key (`vAdamCoordinatorSig`). Single-signature blocks are strictly rejected by consensus validation rules.

1. **Staking Entitlement (Kernel Check)**:
   The wallet's staking thread (`ThreadStakeMinter`) periodically evaluates if any UTXOs are eligible to stake a block by verifying the kernel hash check (proportional to coin weight).
   
2. **Cooperative Puzzle Collection & Alternating Slot-Opening Priority**:
   At each 15-second `TimeProtocolV2` slot opening (`ADAM_SLOT_PRIORITY_WINDOW_MS = 1500` ms in `src/miner.cpp`), PoW and PoS alternate priority based on the parent block type (`pindexPrev->IsProofOfStake()`): after a PoW block, PoS stakers proceed immediately (`0ms`) while PoW coordinators (`BitcoinMiner` and `TryAssembleCoordinatorBlockAsync`) wait `1500ms`; after a PoS block, PoW coordinators proceed immediately (`0ms`) while PoS stakers (`ThreadStakeMinter`) wait `1500ms` (with seamless fallback to the other side inside the same 15-second slot if no block is produced during the priority window). Once a staking thread proceeds and wins a valid kernel, it builds a candidate block template (`Version 11` below `UPGRADE_POMBL`, `Version 12` at or above `UPGRADE_POMBL`).
   The staker retrieves the elected miners via `SelectAdamNodes` (or `ResolveAdamCommitteeForTime` at $t \ge 60\text{s}$) and collects partial PoW puzzle solutions from `mapAdamSolutionsCache`, deferring template finalization until the effective quorum threshold (`GetAdamEffectiveThreshold`) is met.

3. **Decentralized Coordinator Validation & Co-Signing (`POSCOORDREQ` / `POSCOORDSIG`)**:
   - **Local Coordinator**: If the active Coordinator key (`GetAdamFallbackCoordinatorForSlot` at $t \ge 45\text{s}$ or primary `expectedCoordinator` at $t < 45\text{s}$) is held locally on the staker's node, the node reserves `AcquireCoordinatorProposalSlot` and directly generates `vAdamVRFProof` and `vAdamCoordinatorSig`.
   - **Remote Coordinator (P2P Co-Signing)**: If the active Coordinator resides on a separate Masternode or validator node, the staker signs `ComputePoSCoordRequestHash` with the coinstake input's ECDSA key (`SignPoSCoordRequest`) and broadcasts a `POSCOORDREQ` P2P message (relayed multi-hop across peers). Nodes verifies `CheckBlockTime`, `CheckBlock(..., fCheckSig=false)`, `ContextualCheckBlock`, `CheckProofOfStake`, and `ConnectBlock(..., fJustCheck=true)` before relaying; the active Hot Coordinator additionally verifies `VerifyPoSCoordRequestAuth` and `TestBlockValidity`, reserves its `AcquireCoordinatorProposalSlot` (preventing competing PoW+PoS proposals for the same `(parentHash, coordinatorKey)`), signs `vAdamVRFProof` + `vAdamCoordinatorSig`, and broadcasts `POSCOORDSIG` back across P2P. Once Model D is active, the staker then requests the active BFT LLMQ `vQuorumSig` (`RequestBlockQuorumSig`, **`4-of-5` up to `11-of-15`** under `UPGRADE_HARDENING_V4`; Pre-V4 `3-of-5..8-of-15`).

4. **Staker Block Signature (Dual Locking)**:
   The finalized block is secured using two distinct signature types:
   - **ADAM Signature (`vAdamCoordinatorSig`)**: Generated by the active Coordinator (locally or via `POSCOORDSIG`) to certify the cooperative PoW round and VRF seed transition.
   - **PoS Block Signature (`vchBlockSig`)**: Generated by the staker's wallet using `SignBlock` (signing the final block hash with the private key of the staking UTXO).

### Dual Validation on the Network

When a peer receives a Cooperative PoS block, the validation rules in `CheckBlock` require both consensus checks to pass:
1. **Proof-of-Stake Verification**: The node verifies the `coinstake` transaction, checks the kernel hash target difficulty, and verifies the staker's block signature (`vchBlockSig`).
2. **ADAM Cooperative PoW Verification**: The node verifies the elected miners' partial PoW puzzle solutions (`vAdamSolutions` meeting the quorum threshold $T$), the Coordinator's VRF proof (`vAdamVRFProof`), and the Coordinator's signature (`vAdamCoordinatorSig`), as well as the LLMQ quorum signature (`vQuorumSig`) in Version 12 blocks once Model D is active.

---

## 8. LLMQ (Long-Living Masternode Quorums) & Deterministic Quorum BLS Multi-Signatures

To validate and sign Version 12 block templates under Standard Mode, the network relies on **Long-Living Masternode Quorums (LLMQs)** implementing a **Deterministic Quorum BLS Multi-Signature** scheme (deterministic committee selection via `BuildDeterministicQuorum` and O(1) compact 99-byte aggregated BLS12-381 certificates via `BuildCompactQuorumSignature` / `FORMAT_COMPACT_AGG_BLS = 0x02`, or `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03` during P2PK fallback, without interactive Feldman/Pedersen VSS/DKG rounds).

> [!NOTE]
> **Quorum Threshold Distinction:**
> Do not confuse the **ADAM Cooperative Mining Threshold** (`8` out of `15` rule under Balanced Model D, or `7` out of `11` Pre-Model D, for puzzle solutions `vAdamSolutions`) with the **LLMQ Signature Verification Threshold** (dynamic BFT supermajority for block signature `vQuorumSig`):
> * **ADAM Threshold**: Enforces that at least **`8` out of `15`** elected miners under Balanced Model D (`nAdamThresholdModelD = 8` on Mainnet/Regtest, `3` on Testnet — enforced immediately during bootstrap under Model D + `UPGRADE_HARDENING_V4` whenever `nActiveMasternodes >= 8`, falling back to `5` only while active MNs `< 8`; `7` out of `11` Pre-Model D) must solve and submit their PoW puzzle solutions (`vAdamSolutions`) for the block to be accepted. This is part of the ADAM cooperative puzzle validation.
> * **LLMQ Threshold**: Enforces that at least `llmq::GetQuorumThreshold(N)` active LLMQ members — **`floor(2N/3) + 1`** (`4-of-5`, `7-of-9`, `8-of-11`, or `11-of-15`, scaled dynamically with active Masternodes via `GetTargetQuorumSize`) under `UPGRADE_HARDENING_V4` — must sign the proposed block hash (`qsig.Verify(header.GetHash(), quorum, ...)`) using their BLS12-381 keys (`blsPubKeyOperator` under `UPGRADE_DIP3` or `DeriveBLSFromCKey` authorized by `secp256k1`, packed into `vQuorumSig` via `BuildCompactQuorumSignature` / `CQuorumSignature`). This is part of the decentralized block validation.

### A. Quorum Topology and Parameters
* **Quorum Size & Threshold**: Under `UPGRADE_HARDENING_V1` (`GetTargetQuorumSize` in `src/llmq.cpp`) and `UPGRADE_HARDENING_V4` (`llmq::GetQuorumThreshold(N)`), each active LLMQ scales dynamically by verified active Masternode count and enforces a **`floor(2N/3) + 1`** BFT supermajority: **`5`** (**`4-of-5`**) for `<25` MNs, **`9`** (**`7-of-9`**) for `25–49`, **`11`** (**`8-of-11`**) for `50–99`, and **`15`** (**`11-of-15`**) for `>=100` MNs.
* **Epoch Intervals & Per-Block Quorum Rotation**:
  - **Initial Epoch Mode**: A fresh deterministic quorum selection epoch occurs every **100 blocks** on Mainnet and every **10 blocks** on Testnet/Regtest (`GetActiveQuorum`).
  - **Per-Block Quorum Rotation**: Once quorum rotation activates (at block height **1,400** on Mainnet, **1,000** on Testnet, and **800** on Regtest), `GetActiveQuorum` runs `BuildDeterministicQuorum(nHeight)` at each block height using the epoch seed from `((nHeight / quorumEpochInterval) * quorumEpochInterval) - 1`.
* **Quorum Signature Verification Threshold (`CQuorumSignature::Verify`)**:
  - **All Networks (Mainnet, Testnet, Regtest)**: Once Model D (`UPGRADE_MODELD`) is active, `CQuorumSignature::Verify` enforces `llmq::GetQuorumThreshold(quorum.members.size())`: **`floor(2N/3) + 1`** under `UPGRADE_HARDENING_V4` (**`4-of-5`**, **`7-of-9`**, **`8-of-11`**, or **`11-of-15`**).
  - **Prior to Model D Activation (Fallback / Regtest `200..299`)**: In fallback configurations where `UPGRADE_POMBL` activates prior to `UPGRADE_MODELD`, quorum signature verification is skipped in `CheckBlock()` (`fFallbackMode`) to allow initial masternode accumulation. On Mainnet and Testnet both `UPGRADE_POMBL` and `UPGRADE_MODELD` unify at height `200`, while on Regtest Model D activates at height `200` (`UPGRADE_POMBL` at `300`), so the BFT majority threshold is active immediately from the start of Standard Mode (`200` on Mainnet/Testnet, `300` on Regtest).

### B. Active Masternode Filtering (100% On-Chain Deterministic Pool)
To ensure the network is robust, decentralized, and immune to P2P memory-state divergence:
* Quorums and ADAM validator elections are resolved 100% deterministically from verified on-chain Masternode state — primarily **`CDeterministicMNManager` (`evodb`, `UPGRADE_DIP3`)** alongside legacy `mapMasternodeCollateralOutpoints` / `mapOnChainCollateralDelegations` and 4,200 KRISTA collateral verification in `pcoinsTip` — with zero fallback to in-memory P2P `mnodeman`.
* If fewer than `nTargetSize` (e.g. `5`) on-chain active masternodes are registered, all verified real Active Masternodes (`1..4`) are strictly preserved in the quorum, and only the remaining unfilled slots are deterministically elected from quota-isolated LLMQ fallback candidates in `src/llmq.cpp` (`GetAdamMinerPool(nHeight - 1)`: at most 1 Coin-Lock + up to 3 Funded PoW-Locks, then overflow -> Bootstrap -> Zero-Coin -> Coin-Lock fallback — distinct from the 15-seat `8+2+5` Model D ADAM committee).
* No hardcoded key ID filtering or local wallet restrictions are applied on Mainnet, Testnet, or Regtest, ensuring a fully decentralized and trustless consensus environment.

### C. Deterministic Epoch-Seed Hash Ranking & Per-Block Liveness Evaluation
To guarantee 100% consensus agreement on quorum membership across all nodes while protecting quorum members against targeted DoS/DDoS attacks (`ElectQuorumMembers` in `src/llmq.cpp`):
- Each on-chain active Masternode (from `evodb` KTDIP3 non-banned valid list, or verified via `IsMasternodeActiveAtHeight(..., 2880)` and `IsValidMasternodeCollateralAndAuth`) is scored deterministically using the rolling ADAM seed and its collateral outpoint:

  $$\text{Score}_i = \text{SHA256D}\left(\text{Seed}_{\text{seedHeight}} \mathbin{\Vert} \text{collateralTxid}_i \mathbin{\Vert} \text{collateralVout}_i\right)$$

- Candidates are sorted in ascending order of $\text{Score}_i$, and the **top $N$** (`nQuorumSize` $\in \{5, 9, 11, 15\}$) members form the active quorum. If fewer than $N$ on-chain active Masternodes exist, `ElectQuorumMembers` strictly preserves all verified real Active Masternodes (and caps below 5 only use quota-isolated LLMQ fallback candidates in `GetAdamMinerPool(nHeight - 1, pView)` when active MNs $< 5$: at most 1 Coin-Lock + up to 3 Funded PoW-Locks, then overflow -> Bootstrap -> Zero-Coin -> Coin-Lock fallback, separate from the 15-seat `8+2+5` Model D ADAM committee).
- **Epoch Seed & Per-Block Liveness**: Prior to rotation activation, `GetActiveQuorum` runs `BuildDeterministicQuorum(nQuorumHeight)` at `nQuorumHeight = max(vUpgrades[UPGRADE_POMBL].nActivationHeight, (nHeight / quorumEpochInterval) * quorumEpochInterval)` using `seedHeight = nQuorumHeight - 1`. Once epoch-seed rotation activates, `GetActiveQuorum` evaluates on-chain Masternode liveness at **every block height** (`BuildDeterministicQuorum(nHeight)`) using the deterministic epoch seed at `seedHeight = ((nHeight / quorumEpochInterval) * quorumEpochInterval) - 1` (`quorumEpochInterval = 100` on Mainnet, `10` on Testnet/Regtest), preserving stable epoch quorum identity while immediately rotating out any Masternode whose collateral is spent or whose 2,880-block heartbeat expires:
  - **Regtest**: Block height $\ge 800$
  - **Testnet**: Block height $\ge 1,000$
  - **Mainnet**: Block height $\ge 1,400$

---

## 9. Offline Coordinator Fallback Rotation (`GetAdamFallbackCoordinatorForSlot`)

To prevent chain stalls across **both** Fallback Mode (Block Version 11) and Standard Mode (Block Version 12, Model D Blocks $\ge 200$ on Mainnet and Testnet) whenever the primary elected Coordinator goes offline:

### A. Primary Coordinator Exclusivity Window ($t < 45\text{s}$)
For the first **45 seconds** elapsed since the parent block's timestamp (`nBlockTimeDiff < ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45`):
* **Version 12 (`nHeight >= UPGRADE_POMBL`)**: Both `CheckBlock` (`src/main.cpp`) and block assembly (`src/miner.cpp`) strictly enforce that **only** the primary `expectedCoordinator` elected by `SelectAdamNodes` may sign `vAdamVRFProof` and `vAdamCoordinatorSig`. Early fallback rotation at $t < 45\text{s}$ fails Coordinator signature verification and is rejected (`bad-adam-coord-sig`).
* **Version 11 (`UPGRADE_ADAM <= nHeight < UPGRADE_POMBL`)**: Miners and stakers wait out the 45-second primary window before rotating `vAdamMiners.back()`, while `CheckBlock` validates the self-contained Coordinator key at `vAdamMiners.back()`.

### B. PoBLS XOR-Ranked Fallback Rotation ($t \ge 45\text{s}$)
Once `nBlockTimeDiff >= 45` seconds, coordinator authority rotates in **30-second slots** across the elected committee validators that have submitted valid puzzle solutions (`GetAdamFallbackCoordinatorForSlot` in `src/adam.cpp`):
1. Solved committee validators are ranked deterministically by VRF maturity first under `UPGRADE_HARDENING_V4` (`ADAM_VRF_KEY_MATURITY = 100` blocks via `maturedKeys` in `RankValidatorsByPoBLSDistance`) and then in ascending order of their PoBLS XOR distance $D_i = |T_i \oplus T_{\text{target}}|$, falling back to committee order if tickets are unavailable.
2. For slot `nRawSlot = (nBlockTimeDiff - 45) / 30` (with `nSlotOffset = (nBlockTimeDiff - 45) % 30`), the active fallback Coordinator is selected modulo the ranked validator list (`activeFallback`), and `CheckBlock` accepts `expectedCoordinator`, `activeFallback`, or—during the 5-second slot-boundary grace window (`nRawSlot > 0 && nSlotOffset < 5`)—the immediately preceding slot's `prevFallback` to tolerate minor P2P propagation jitter across 30-second boundaries without risking chain stalls.
3. In Version 12, `vAdamMiners` always retains its exact `GetAdamMinersCount(nHeight)` committee validator layout (**`15` seats / `vAdamSolutions.size() == 15` under Model D**; `11` Pre-Model D); the fallback Coordinator signs `vAdamVRFProof` and `vAdamCoordinatorSig` directly without altering `vAdamMiners` sizing.

---

## 10. Consensus Finality, Fork Resolution & Performance Hardening (v1.4.5.9 – v1.6.0.0)

### A. Deterministic Equal-Work Fork Tie-Breaker (`CBlockIndexWorkComparator`)
In a 30-second cooperative PoW/PoS hybrid chain, network partitions or simultaneous fallback rotations can occasionally produce competing blocks at the same height with identical cumulative chain work (`nChainWork`). Previously, `CBlockIndexWorkComparator` in `src/chain.h` fell back to sequence ID (`nSequenceId` — order of local receipt) before comparing block hashes, causing partitioned subsets of nodes to remain stuck on different equal-work tips until the next block was mined.
* **Rule**: When `pa->nChainWork == pb->nChainWork`, the comparator deterministically prefers the block index with the numerically smaller block hash (`pa->GetBlockHash() < pb->GetBlockHash()`) before checking `nSequenceId`.
* **Effect**: All peers immediately converge on the exact same canonical chain tip (`< 1s` convergence time) as soon as competing blocks propagate across a healed partition.

### B. LLMQ Anti-Equivocation Guard & Multi-Hop Gossip Relay
* **Per-Parent Slot-Aligned Anti-Equivocation (`llmq::AllowQuorumSignature` / `ComputeQuorumProposalSlot` / `mapSignedProposalByPrev`)**: In `src/llmq.cpp`, each LLMQ quorum member tracks `mapSignedProposalByPrev[prevHash]` together with the candidate block's deterministic fallback slot (`ComputeQuorumProposalSlot(prevTime, proposalTime)`). Once a quorum member signs a valid `PROPOSEBLOCK` for a given `prevHash`, it blocks rival-block equivocation within the same slot via **`QUORUM_EQUIVOCATION_GUARD_SECS = 25`** (strictly shorter than the `30s` PoBLS fallback rotation slice so clock skew never spills across fallback rotations) and enforces **`QUORUM_MIN_SLOT_SETTLE_SECS = 15`** minimum local settle time before transitioning to a strictly higher proposal slot (`nProposalSlot > prev.nSlot`), while rejecting any same-slot / same-coordinator rival-block equivocation on the same parent (`mapCoordProposals` — only identical `blockHash` re-broadcasts are allowed). Even after the settle/guard window elapses for a higher slot or fallback coordinator, `AllowQuorumSignature` refuses switching if the prior proposal already entered `mapBlockIndex` or reached threshold signature shares (`GetQuorumThreshold`), tracking displaced block hashes in `rejectedBlocks` so they can never be re-proposed. This prevents fallback quorum livelock while ensuring two competing blocks cannot both collect a BFT quorum certificate (`vQuorumSig`: **`4-of-5` up to `11-of-15`** under `UPGRADE_HARDENING_V4` [`floor(2N/3)+1`]).
* **Multi-Hop Gossip Relay (`setSeenProposedBlocks`, `mapQuorumBlockSigs`)**: `PROPOSEBLOCK` (`qblockprop`) and `QUORUMSIGSHARE` (`qsigshare`) P2P messages are deduplicated and relayed across all connected peers, ensuring quorum members and block proposers receive proposals and signature shares even when not directly connected in a single hop.
* **100% On-Chain Fallback in `ElectQuorumMembers`**: When verified on-chain active Masternodes (`evodb` KTDIP3 non-banned MNs) are fewer than `5`, `ElectQuorumMembers` preserves all verified real Active Masternodes (`1..4`) in the quorum and deterministically fills only the remaining slots up to `5` from quota-isolated fallback candidates in `GetAdamMinerPool(nHeight - 1, pView)` without touching in-memory P2P `mnodeman` state.

### C. Legacy On-Chain Masternode Heartbeat Pings & Custom `OP_RETURN` Policy *(Removed in `v2.0.0.1` / `PROTOCOL_VERSION = 71001`)*
* **Superseded by `evodb` KTDIP3 (`ProTx`) & Standard `OP_RETURN` Relay (`83 B`)**: Legacy on-chain Masternode heartbeat pings/delegations (`ExtractOnChainMasternodePing`, `mnpingstate_v3`) and the `1000x` custom `OP_RETURN` relay fee multiplier were removed prior to launch in `v2.0.0.1` (`71001`). Masternode identity/liveness operates exclusively on-chain through KTDIP3 (`ProRegTx`, `ProUpServTx`, `ProUpRegTx`, `ProUpRevTx`), `CAdamBlsPinCache` persists validator/LLMQ BLS key pinning under `"adampinstate_v4"` (alongside `"adamregcache_v3"`), and `GetMinRelayFee` enforces standard Bitcoin `MAX_OP_RETURN_RELAY = 83` byte relay limits with an exemption solely for `dip3::IsProTxPayloadScript` (`<= 640 B`, `"KTDIP3"` prefix).

### D. Lock-Free Chain Tip Access (`CChain::AtomicTip()`)
* `CChain` (`src/chain.h` / `src/chain.cpp`) maintains an atomic pointer `std::atomic<CBlockIndex*> pAtomicTip` updated inside `CChain::SetTip()`.
* `GetChainTip()` (`src/main.cpp`) reads `chainActive.AtomicTip()` without acquiring `cs_main`, eliminating lock contention between P2P message processing, RPC queries, and staking/mining threads.

### E. Decentralized Cooperative PoS Co-Signing, Cryptographic Future Queue & Single-Dispatcher Solver (`Rev 40–42`)
* **Decentralized `POSCOORDREQ` / `POSCOORDSIG` P2P Co-Signing (`K4` / `R42-F2`)**: Enables PoS stakers to obtain `vAdamVRFProof` and `vAdamCoordinatorSig` over P2P when the active Coordinator resides on a remote node, verified via `VerifyPoSCoordRequestAuth` and `TestBlockValidity`, guarded against dual PoW+PoS proposals via `AcquireCoordinatorProposalSlot`, and verified on `POSCOORDSIG` receipt against `mapSeenPoSCoordReqs` (`targetCoordinator`, `draftHeader`, and parent `adamSeed` via `VerifyAdamVRFProof` + `VerifyAdamCoordinatorSig`) prior to caching or P2P relay.
* **Bounded `mapFutureBlocks` Cryptographic Pre-Verification *(Removed in `v2.0.0.1` / `PROTOCOL_VERSION = 71001`)*:** Prior to `v2.0.0.1`, `IsFutureBlockPreVerified` queued speculative future blocks in `mapFutureBlocks`; in `v2.0.0.1` (`71001`), speculative queueing was pruned in favor of standard `MAX_FUTURE_BLOCK_TIME` rejection directly on arrival.
* **Single-Dispatcher Strided Solver, Deterministic `DeriveBLSFromCKey` & Lifecycle-Safe Coordinator Assembly (`O2`–`O5` / `R42-F3`)**: Coordinates multi-core `BitcoinMiner` puzzle hashing without duplicate nonce work, unifies deterministic `DeriveBLSFromCKey` and shared `CMinerRegistrationSlotGuard` across `AutoRegisterMiner` and `registerminer`, joins `TryAssembleCoordinatorBlockAsync` cleanly across `GenerateBitcoins` transitions and post-`g_connman.reset()` shutdown, and adds Version 12 3-permutation compound puzzle support (`<a1>+<a2>+<a3>+<minerIdx>`) to `ccminer`.

### F. `UPGRADE_HARDENING_V4` & `ADAMSOL` P2P Convergence (Historical Baseline)
* **`UPGRADE_HARDENING_V4` (`"Hardening_v4"`, Height `1` on Mainnet / Testnet / Regtest)**:
  - **LLMQ 2/3 BFT Supermajority (`H-7`) & Slot-Aligned Anti-Equivocation**: `llmq::GetQuorumThreshold(N)` enforces `floor(2N/3) + 1` (`4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`); `QUORUM_EQUIVOCATION_GUARD_SECS = 25` + `QUORUM_MIN_SLOT_SETTLE_SECS = 15` (`ComputeQuorumProposalSlot`) reject same-slot / same-coordinator rival equivocations and block switching once a prior proposal enters `mapBlockIndex` or reaches threshold shares (`rejectedBlocks`).
  - **VRF Key Maturity & `ProUpRegTx` Cooldown**: `ADAM_VRF_KEY_MATURITY = 100` blocks (`maturedCandidates` priority in `SelectAdamNodes` and `maturedKeys` priority in `RankValidatorsByPoBLSDistance`); `consensus.nProUpRegCooldownBlocks = 100` blocks (`nOperatorKeyHeight`) between `ProUpRegTx` operator BLS rotations (`bad-proupreg-cooldown`).
  - **Mandatory BLS+PoP Miner Registration Pinning**: Coin-Lock, Funded PoW-Lock, and Zero-Coin outputs MUST prepend `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` (`bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls`); PoW preimages bind `Hash(challenge || blsPubKey)` with `"POWLKv4"` / `"SYBILV4"` suffixes; persisted in LevelDB `"adamregcache_v4"` with fork-aware `PinnedBLSEntry` (`blockHash` + active-chain predicate) and block-hash-keyed `vBootstrapBlockKeys`; `VerifyAdamOrDip3Signature` enforces signing solely with the pinned BLS key.
  - **Model D Bootstrap Threshold `8` & PoW CoinStake Ban**: `GetAdamThreshold(nHeight, nActiveMasternodes)` enforces **`8`** (`> 7` non-MN seats) immediately during bootstrap once `nActiveMasternodes >= 8` (falling back to `5` only while `< 8` MNs); `IsCoinStake()` in PoW blocks is rejected (`bad-cs-in-pow`), with `fAllowCoinStake` strictly gating `CheckTxInputs`.
  - **PoSe Fairness (`M-4`), R35-1 `5s` Omission Veto & Validator Pinning**: LLMQ non-signing no longer accrues `+5` PoSe penalty (`-5` recovery preserved), while silent primary ADAM committee members displaced by standby substitution accrue `+5` PoSe (`+5` missed primary coordinator); `qblockprop` vetoes proposals omitting a primary validator's solution locally cached `>= 5s` (`mapAdamSolutionFirstSeen`); `CAdamBlsPinCache` persists validator/LLMQ BLS key pinning under `"adampinstate_v4"` *(legacy voluntary PoB `burncache_v3` and PoM `1.25x` were pruned in `v2.0.0.1` / `71001`)*.
* **`ADAMSOL` `VERACK` Sync, Stall Rebroadcast & `AutoRegisterMiner` Fix (`63475e416`)**: On `VERACK`, peers receive up to `MAX_ADAMSOL_SYNC_PER_PEER = 32` cached current-tip `ADAMSOL` messages (`CollectCachedAdamSolutionsForTip`), with stalled-tip rebroadcast every `60s` (`ADAMSOL_REBROADCAST_INTERVAL_SECS = 60`), and `BitcoinMiner` gates `AutoRegisterMiner` strictly via `!amnodeman.GetActiveMasternodesCopy().empty()`.

### G. `v1.6.0.0` Protocol Cleanup & Quorum Slot Handover (`PROTOCOL_VERSION = 70984`, `MIN_PEER_PROTO_VERSION = 70984`)
* **Centralized Spork Subsystem Removed & Deterministic Treasury Key**: Permanently removed all centralized Spork code (`spork.*`, `sporkdb.*`, `rpc/spork.cpp`, P2P spork messages, `nSporkKey`), enforcing purely height-gated `Consensus::UPGRADE_*` transitions and fixing `consensus.strTreasuryPubKey` in chain parameters.
* **Unified `#200` Upgrade Activation**: Aligned Mainnet & Testnet consensus upgrades (`UPGRADE_POS`, `UPGRADE_ADAM`, `UPGRADE_ADAM_V2`, `UPGRADE_POMBL`, `UPGRADE_MODELD`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `nAdamDualTrackHeight`, `nTreasuryGovernanceStartHeight`) at **Block `200`** (with `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_HARDENING_V1..V4`, `nAdamOpenEntryHeight`, and `nAdamCoordWeightV2Height` at **Block `1`**).
* **Fallback Quorum Livelock Resolution (`#542`)**: Introduced `ComputeQuorumProposalSlot`, `QUORUM_EQUIVOCATION_GUARD_SECS = 25`, `QUORUM_MIN_SLOT_SETTLE_SECS = 15`, slot-aligned `AllowQuorumSignature` checks, `ActiveProposalGuard::MarkBroadcastAttempted()`, and authoritative fallback coordinator handover across `CreateNewBlock`, `ThreadBitcoinMiner`, and `TryAssembleCoordinatorBlockAsync`.

### H. `v2.1.0.0` Native SegWit (`UPGRADE_SEGWIT = 1`), DKG Cleanup & O(1) Compact BLS Quorums (`PROTOCOL_VERSION = 71002`, `MIN_PEER_PROTO_VERSION = 71002`)
* **BIP-141/143/144/173/350 Full SegWit & Native Witness Taproot (`UPGRADE_SEGWIT = 1`)**: Bumped `PROTOCOL_VERSION` and `MIN_PEER_PROTO_VERSION` to `71002`, added `NODE_WITNESS = (1 << 3)` service bit, set `CTransaction::CURRENT_VERSION = 2`, enforced `MAX_BLOCK_WEIGHT = 8000000` (`WITNESS_SCALE_FACTOR = 4`), activated BIP-141/144 `wtxid` serialization and BIP-152 v2 compact blocks, and removed legacy Non-SegWit `scriptSig` Taproot so both `kt1q...`/`tk1q...`/`ktrt1q...` (v0) and `kt1p...`/`tk1p...`/`ktrt1p...` (v1 Taproot) carry witness stacks exclusively in `scriptWitness`. Cooperative PoS coinbase transactions retain `vout[0].IsEmpty()` alongside the BIP-141 `0xaa21a9ed` witness commitment in `vout[1]`.
* **DKG Symbol Cleanup & O(1) Compact 99B Quorum Signatures (`src/llmq.{h,cpp}`)**: Renamed `RunDKG` -> `BuildDeterministicQuorum` and `dkgInterval` -> `quorumEpochInterval`, removed unused `CQuorum::quorumPubKey`, legacy `0x01` signatures, and `CQuorumSignature::blockHash`, simplified threshold helper to `llmq::GetQuorumThreshold(size_t)`, and compacted `vQuorumSig` via `BuildCompactQuorumSignature` to flat 99-byte O(1) `FORMAT_COMPACT_AGG_BLS = 0x02` (`1B format | 2B uint16_t nSignerMask | 96B aggSig`) with `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03` during P2PK bootstrap.

### I. `v2.1.1.0` Hash-Committed Lag-1 `KTLQ` Quorum Receipt (`UPGRADE_LLMQ_RECEIPT`, `PROTOCOL_VERSION = 71003`)
* **Consensus Upgrade & Protocol Bump (`71002` -> `71003`)**: Activated `UPGRADE_LLMQ_RECEIPT` (`"LLMQ_Receipt"`) at height `202` on Mainnet and `201` on Testnet and Regtest in `v2.1.1.0` (unified to **`201`** on Mainnet in `v2.1.2.0`; `PROTOCOL_VERSION = 71003` -> `71004`), preserving genesis block, `pchMessageStart`, and `CBlockHeader` layout.
* **Hash-Committed 99B `"KTLQ"` Receipt in `txPayee`**: When `IsLlmqReceiptRequired` is active (`UPGRADE_LLMQ_RECEIPT`, `IsModelDActive(H-1)`, `(RegTest || (H-1) > nAdamQuorumEnforcementHeight)`, and `>= 5` valid DIP3 Masternodes at `H-2`), block `H` embeds one `nValue == 0` `OP_RETURN <"KTLQ" (4B) || serialized CQuorumSignature (99B)>` output (`BuildLlmqReceiptScript` / `ExtractLlmqReceiptFromTx`) at the end of `txPayee` (`block.vtx[0]` PoW / `block.vtx[1]` PoS coinstake). Consensus validation checks `qsigReceipt` exclusively against deterministic `H-2` DIP3 state and `H-1` header hash without reading `block(H-1)` from disk or `mapQuorumBlockSigs` from RAM, keeping witness malleability isolation intact.
* **Signer-Only Payout + 50/50 Burn/Treasury (Option `1A`, Zero PoSe Penalty)**: `ComputeModelDLlmqPayments` splits `nLLMQSplitTotal / N` strictly across `qsigReceipt.nSignerMask` signers (remainder goes to the last signer only when all `N/N` sign); unsigned slots accrue to `nUnclaimedPartSplit` (`50%` Automatic Protocol Burn / `50%` Developer Treasury) with **`0` LLMQ PoSe penalty** (`src/evo/deterministicmns.cpp` untouched).
* **Late-Share Window, Disjoint BLS Merge & `KTLQ` Anti-Omission Veto**: `QUORUMSIGSHARE` accepts and relays late `H-1` shares while connected at `chainActive.Tip()`; `BroadcastLateQuorumSigIfNeeded` emits our own missing share upon tip connection; `BuildBestPrevBlockQuorumSignature` merges disjoint `0x02` BLS signatures onto disk `vQuorumSig`; and `PROPOSEBLOCK` vetoes proposals whose `KTLQ` receipt omits any locally `>= 5s`-seen `H-1` signer (`>= 90s` block-gap bypass). `getblock` RPC reports `llmqReceipt` details.

### J. `v2.1.2.0`–`v2.1.3.1` UTXO Hygiene & `UPGRADE_ADAPTIVE_POW` (`UPGRADE_UTXO_HYGIENE`, `PROTOCOL_VERSION = 71006`)
* **Consensus Upgrades & Protocol Bump (`71004` -> `71006`)**: `UPGRADE_UTXO_HYGIENE` (`"UTXO_Hygiene"`) activates at height **`1`** on Mainnet and Testnet and **`777`** on Regtest, with `nTreasuryPayoutInterval = 240` on Mainnet (**`2h`**; updated from initial `2,880` / `24h` in `v2.1.3.1`), `20` Testnet, `10` Regtest, Mainnet `UPGRADE_LLMQ_RECEIPT` unified to **`201`**, and **`UPGRADE_ADAPTIVE_POW`** activated at **`1`** on Mainnet and Testnet (`800` Regtest) alongside `adamregcache_v4` (`PROTOCOL_VERSION = 71006`, `MIN_PEER_PROTO_VERSION = 71006`), preserving genesis, `pchMessageStart`, and `CBlockHeader`.
* **Zero-UTXO `OP_RETURN <"KTBRN">` Burn & Intra-Block Coalescing (`src/masternode-payments.cpp`)**: Protocol burns emit `OP_RETURN <"KTBRN">` (`nValue = nProtocolBurnSplit`, excluded from `chainstate` by `CCoinsViewCache::AddCoin` and subtracted once from `nMoneySupply` via `IsUnspendable()`), while Model D splits coalesce by `scriptPubKey` in deterministic first-seen order (and fold into PoW `vout[0]`, leaving PoS staker `vout[1..k]` separate for CLTV preservation). `getblock` exposes `protocolBurn`.
* **Stateless Height-Pure Epoch Base Treasury (`GetEpochBaseTreasuryPayout` & `GetExpectedBlockMintLimit`)**: Base `7%` Treasury shares withhold deterministically on non-epoch blocks (`nHeight % E != 0`) and settle in O(1) period-grouped integer batches on `nHeight % E == 0`, verified in `ConnectBlock` without extra DB or undo state while settling any `nUnclaimedTreasurySplit > 0` per block.

