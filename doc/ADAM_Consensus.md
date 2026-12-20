# ADAM (A Decentralized Approach Model) Cooperative Consensus

> **Current Consensus Baseline (`v2.6.0.0`, `develop`):** `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`. Genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` remain strictly unchanged (zero chain reset).

## 1. Introduction and Background

The **ADAM (A Decentralized Approach Model)** consensus mechanism is a cooperative hybrid consensus model designed to harden the blockchain against mining centralization, selfish mining, block grinding, and targeted Denial-of-Service (DoS) attacks on block leaders. 

Traditional Proof-of-Work (PoW) and Proof-of-Stake (PoS) protocols suffer from distinct vulnerabilities:
* In PoW, miners with massive hashing power dominate block production, leading to pools that centralize consensus.
* In PoS, the richest staking wallets have a disproportionate chance of producing blocks.
* In both models, if the identity of the next block producer is known beforehand (pre-elected), they become targets for DoS attacks or bribery. If block contents can be manipulated to alter the next block's randomness, miners can perform *grinding attacks* to skew future leader elections.

ADAM addresses these issues under **KTIP-0016 strict 3-tier role separation (`0 -> 250 -> 4,200 KRISTA`)** by splitting block production into a **Cooperative Hybrid Round**:
1. **Election Phase**: For each block slot, a rolling VRF seed deterministically elects **1 Coordinator** (uniformly over matured Active KTDIP3 Masternodes when present) and a **10-seat non-Masternode Miner Committee** (`5` Coin-Lock + `5` Free Entry seats with bidirectional spillover).
2. **Solving Phase**: The elected Miners compile and solve lightweight, parallelized 3-permutation PoW puzzles (partial solutions) based on the current block's target.
3. **Aggregation & Quorum Signing Phase**: The elected Coordinator collects the partial solutions, verifies them, packages them into a block template (embedding the lag-1 `"KTLQ"` LLMQ receipt from block `H-1`), collects a BFT BLS12-381 LLMQ quorum signature (`vQuorumSig`), signs the final block header (`vAdamCoordinatorSig`), and broadcasts it to the network.

---

## 2. Consensus Architecture & Parameters

ADAM consensus is activated deterministically based on block height. Core parameters are defined in `src/consensus/params.h`, `src/consensus/adam_state_machine.h`, and `src/adam.h`, and configured per network in `src/chainparams.cpp`.

### A. Consolidated 3-Epoch Upgrade Architecture (`Consensus::UpgradeIndex`)
KristaTech (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) uses a consolidated **3-entry** `Consensus::UpgradeIndex` state machine (`src/consensus/params.h` / `src/consensus/upgrades.cpp`):

1. **`Consensus::BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0`)**: Base network + permanent Block-1 rules (`nHeight >= 1` directly):
   * **SegWit, Native Taproot, & KTIP-0013 Shared MNs**: BIP-141/143/144/173/341/350, `NODE_WITNESS = (1 << 3)`, `MAX_BLOCK_WEIGHT = 8000000` (`WITNESS_SCALE_FACTOR = 4`), `wtxid` serialization, BIP-152 v2 compact blocks, `OP_CHECKTEMPLATEVERIFY` (`BIP-119`), `MuSig2` (`BIP-327`), `BIP-371/373` PSBT, **KTIP-0013 Rev 3** `v3` Taproot shared MN vaults (`Instant N-of-N Coop Exit` `0xfffffffd` + P2P `shmnoffer` `71011`, `shmnjoin`/`shmnocancel` `71013`).
   * **UTXO Hygiene**: Zero-UTXO `OP_RETURN <"KTBRN">` protocol burns and stateless `240`-block epoch base treasury settlement on Mainnet (`20` Testnet, `10` Regtest).
   * **Adaptive Registration PoW**: `HashX11KVS` (`15–19` bit Mainnet / `12–16` Testnet / `8–12` Regtest), `20`-block challenge freshness (`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3 = 20`), `240`-block lease (`50` post-Model D on Testnet/Regtest), and `150` active miner cap (`MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150`).
   * **KTDIP3 Deterministic Masternodes**: On-chain `protx` `v2`/`v3` registration/updates in `evodb` (`<= 2048 B` payload script) with BLS12-381 operator separation (`4,200 KRISTA` collateral).
   * **KTIP-0015 Deterministic Accrued Reward Ledger (`rewarddb`)**: Active from Block `1` for 1-block-lag FIFO reward accrual and threshold/inactivity flushing.
2. **`Consensus::UPGRADE_MODELD` (`"ModelD"`, height `200` across Mainnet, Testnet, and Regtest)**: Unified Block-200 Hybrid Transition Epoch absorbing PoS/PoL (`nVersion = 12`), `BIP65` CLTV, Time Protocol v2 (`15s` slots), P2PKH block signatures, Stake Min Depth v2 (`600` confs Mainnet $\to$ PoS live at `#602+`; `30` Testnet; `2` Regtest), `10`-seat ADAM/PoMBL 3-permutation cooperative mining, PoBLS coordinator handover, and KTIP-0016 Model D (`45/35/20`) economics.
   * **Lag-1 `"KTLQ"` LLMQ Receipts**: Require `IsModelDActive(nHeight - 1)`, `>= 5` valid KTDIP3 Masternodes at `H-2`, and `RegTest || (H-1) > nAdamQuorumEnforcementHeight` — activating at **Block `202+` on Mainnet** (`nAdamQuorumEnforcementHeight = 200`) and **`201+` on Testnet/Regtest**.
   * **Governance & Enforcement Heights**: `nAdamQuorumEnforcementHeight = 200` (Mainnet; `0` Testnet/Regtest) and `nTreasuryGovernanceStartHeight = 200` (Mainnet/Testnet; `100` Regtest).
3. **`Consensus::UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NO_ACTIVATION_HEIGHT = -1`)**: Standard test/upgrade harness placeholder.

> [!NOTE]
> **Historical `UpgradeIndex` Consolidation (`v2.3.1.0`):** Legacy intermediate `UpgradeIndex` enum entries (`UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, `UPGRADE_POMBL`) and legacy **Block Version 11 Fallback Mode** were removed and unified into `BASE_NETWORK` and `UPGRADE_MODELD`.
> * **Pre-Model D (`1 <= nHeight < 200`)**: Classic `nVersion = 3` (`HashX11KVS`) PoW bootstrap blocks without ADAM headers.
> * **Hybrid Cooperative Standard Mode (`nHeight >= 200`)**: `CreateNewBlock` produces strictly **`nVersion = 12`** blocks, and `ContextualCheckBlockHeader`, `CheckAdamBlockConsensus`, and `CheckAdamBlockLlmqRules` reject any block with `block.nVersion != 12` (`bad-version`).

### B. KTIP-0016 Strict 3-Tier Role Separation & Committee Parameters
Under `UPGRADE_MODELD` (`nVersion = 12`), consensus enforces strict economic and operational separation across three non-overlapping tiers (`0 -> 250 -> 4,200 KRISTA`):

1. **Tier 1 — Deterministic Masternodes (`4,200 KRISTA`, KTDIP3)**:
   * **Committee Exclusion**: Masternodes are strictly excluded from the ADAM miner committee (`SelectAdamNodes` strips all `masternodeKeys` from `minerPool`).
   * **Exclusive Duties**: Active MNs perform dynamic `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQ block signing (`floor(2N/3)+1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`, paid up to `35%` net pool signer-only via lag-1 `"KTLQ"` receipts, scaling linearly as `35% * max(1, M) / 25` when `M < 25`), Passive MN lottery (`10%` net pool), and PoBLS Coordinator leadership (`Primary` drawn uniformly over matured Active MNs via `SHA256D(adamSeed || "ADAM_MN_COORD_V6")`, `45s` XOR-ranked fallback `GetAdamFallbackCoordinatorCandidates` over Active MNs when `>= 2` MNs exist; PoS Coordinator share `3%`).
2. **Tier 2 — Coin-Lock Miners (`250 KRISTA` CLTV)**:
   * **Registration Rules**: Requires `MINER_REGISTRATION_LOCK_AMOUNT = 250 KRISTA` CLTV output locked for the registration period (`2,880` blocks Mainnet; `100` Testnet/Regtest post-Model D), `100+` confirmation inputs (`ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100`), max `1` Coin-Lock transaction per block (`ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1`), and `1` Coin-Lock output per transaction, with `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` BLS pinning.
   * **Committee Quota**: **`5` dedicated seats** (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`) in the `10`-seat ADAM miner committee (`17.5%` net pool = `5 * 3.50%` = `0.55335000 KRISTA` per solved seat in Period 0).
3. **Tier 3 — Free Entry Miners (`0 KRISTA`, Adaptive PoW)**:
   * **Registration Rules**: Always open and permissionless via single-input (`0x01:0` sentinel), single-output `0 KRISTA` `IsZeroCoinPoWTransaction` solving `HashX11KVS` (`15–19` bit Mainnet / `12–16` Testnet / `8–12` Regtest, `20`-block challenge window, `240`-block lease [`50` Testnet/Regtest post-Model D], cap 150), bound to `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` (`"KRZC"`/`"SYBILV4"`).
   * **Committee Quota**: **`5` permanent permissionless seats** (`ADAM_MODELD_FREE_TRACK_QUOTA = 5`) in the `10`-seat ADAM miner committee (`17.5%` net pool = `5 * 3.50%` = `0.55335000 KRISTA` per solved seat in Period 0).
4. **Deprecated `10 KRISTA PoW-Lock` Removal**:
   * Funded `10 KRISTA PoW-Lock` registrations are permanently deprecated and removed. Any non-zero `MatchPoWLockRegistration` output is rejected unconditionally with **`"bad-txns-powlock-deprecated"`** across consensus, mempool, block assembly, RPC, and Qt (`MatchPoWLockRegistration` is retained solely for `0 KRISTA` Free Entry transactions).

* **Committee Size & Spillover**: `GetAdamMinersCount(nHeight)` returns **`ADAM_MODELD_MINERS_COUNT = 10`**. `ElectDualTrackValidators` fills `5` Coin-Lock + `5` Free Entry seats with **bidirectional spillover** up to `10` seats whenever one track has fewer candidates than its quota.
* **Consensus Threshold ($T$)**: `GetAdamThreshold(nHeight)` returns **`nAdamThresholdModelD = 5`** on Mainnet and Regtest (**`3`** on Testnet). After `120s` (`ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS = 120`), `GetAdamEffectiveThreshold` relaxes $T$ by `1` every `60s` (`ADAM_THRESHOLD_RELAXATION_SLOT_SECS = 60`) down to **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`**.

### C. Network Configurations & Activation Heights

| Network | `BASE_NETWORK` (Block-1 Rules) | `UPGRADE_MODELD` (v12 / ADAM / PoS) | Lag-1 `"KTLQ"` / `nAdamQuorumEnforcementHeight` | ADAM Threshold ($T$) | `nStakeMinDepthV2` | `nTreasuryPayoutInterval` | `nPoseReviveCooldownBlocks` | Target Spacing |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **Mainnet** | `0` (`>= 1` permanent) | Block `200` | Block `202+` / `200` | `5` ($\to 3$ at $\ge 120\text{s}$) | `600` confs (`#602+`) | `240` blocks | `120` blocks | `30` seconds |
| **Testnet** | `0` (`>= 1` permanent) | Block `200` | Block `201` / `0` | `3` | `30` confs | `20` blocks | `12` blocks | `30` seconds |
| **Regtest** | `0` (`>= 1` permanent) | Block `200` | Block `201` (if $\ge 5$ MNs) / `0` | `5` ($\to 3$ at $\ge 120\text{s}$) | `2` confs | `10` blocks | `12` blocks | `10` seconds |

### D. Puzzle Difficulty Bit-Shift Parameters
To prevent a "false-positive flood" of puzzle solutions on the network while maintaining dynamic difficulty scaling across heights, ADAM applies `nAdamDifficultyShiftV2` defined in `Consensus::Params` (`src/adam/adam_puzzle.cpp` and `src/rpc/mining.cpp`):
* **Standard Mode Difficulty Shift (`nAdamDifficultyShiftV2`)**: Bit-shift multiplier relaxing target difficulty in Standard Mode (`nVersion >= 12`). Value: **`6`** on Mainnet, Testnet, and Regtest.
* **Regtest Target Bypass**: Regtest skips puzzle target bounds in `VerifyAdamSolution` and sets `scaledTarget = ~UINT256_ZERO` in `getblocktemplate` for deterministic automated test solving.

During puzzle verification on Mainnet and Testnet, `scaledTarget` is derived by shifting the consensus target (`Target`) by `nAdamDifficultyShiftV2 = 6` and clamping to `powLimit`:

$$\text{scaledTarget} = \min\left(\text{Target} \ll \text{nAdamDifficultyShiftV2}, \text{powLimit}\right)$$

### E. Starting Difficulty Limit (powLimit)
To prevent blocks 1–199 (pre-`UPGRADE_MODELD`) from being mined too quickly (which could induce split forks during initial peer discovery), the starting difficulty target `powLimit` is set to:

$$
\text{powLimit} = ({\sim}\text{UINT256}\underline{\hspace{0.4em}}\text{ZERO}) \gg 20
$$

On Mainnet and Testnet, this is exactly `1/2^20` (equivalent to the genesis block's `nBits` of `0x1e0ffff0`). It ensures blocks are naturally spaced out at approximately 30 seconds from genesis, allowing nodes to establish stable P2P connections and maintain a unified chain tip prior to Block `200`.

---

## 3. Verifiable Random Function (VRF), Rolling Seeds & Committee Election

To prevent **grinding attacks** (where miners alter transactions or nonces to manipulate the hash of block $H$, thereby skewing the leader election for block $H+1$), ADAM implements a **Verifiable Random Function (VRF) Rolling Seed** model.

### Mathematical Formulation
For any block height $H$ where `Consensus::UPGRADE_MODELD` (`nHeight >= 200`, `nVersion = 12`) is active:

$$\text{Seed}_H = \text{Hash}\left(\text{Seed}_{H-1} \mathbin{\Vert} \text{VRFProof}_{H-1}\right)$$

Where:
* The election seed $\text{Seed}$ at height $H$ is used to determine the Coordinator and miner committee for block $H+1$.
* The VRF proof $\text{VRFProof}$ at height $H-1$ is the deterministic signature generated by the elected **Coordinator** of block $H-1$ on the previous seed at height $H-2$: registered **KTDIP3** Masternodes (`evodb`) sign purely with their on-chain `blsPubKeyOperator` (`SignBLSOperatorOnly` / `VerifyAdamOrDip3Signature` with empty `ecdsaSig`), whereas non-MN fallback coordinators/miners use hybrid BLS12-381 + ECDSA fallback (`SignBLSWithECDSAFallback` / `VerifyBLSWithECDSAFallback`).
* Under permanent Block-1 registration rules (`BASE_NETWORK`), all `250 KRISTA` Coin-Lock and `0 KRISTA` Free Entry (`IsZeroCoinPoWTransaction`, `"KRZC"`/`"SYBILV4"`) miner registrations MUST prepend `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` (`bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls`), `VerifyAdamOrDip3Signature` enforces signing solely with that registration-pinned BLS key (backed by LevelDB `"adamregcache_v5"` and fork-aware `PinnedBLSEntry`), and **`ADAM_VRF_KEY_MATURITY = 100` blocks** (`src/adam.h`) plus `consensus.nProUpRegCooldownBlocks = 100` (`bad-proupreg-cooldown` on `ProUpRegTx` operator key rotations via `nOperatorKeyHeight`) prevent newly registered or rotated keys from influencing Coordinator VRF / PoBLS fallback priority before maturation.
* Under the hybrid non-MN scheme, the signer signs the BLS public key using their ECDSA private key and pins the `48`-byte BLS key + `96`-byte PoP directly in the registration output, while KTDIP3 binds `blsPubKeyOperator` directly in `ProRegTx` / `evodb`. Both paths yield a unique deterministic BLS signature per seed, making the rolling seed completely immutable and unpredictable until the Coordinator signs and broadcasts it.

### Node Selection & Role Separation (`SelectAdamNodes`)
The election of the Coordinator and `10`-seat miner committee is performed by `SelectAdamNodes()` (`src/adam/adam_election.cpp`):

1. **Compile Candidate Pool (`GetAdamMinerPool`)**:
   * **Mainnet & Testnet**: Collects active valid KTDIP3 Masternodes (`masternodeKeys`), active `250 KRISTA` Coin-Lock registrations (`coinLockKeys`, `2,880`-block registration window on Mainnet; `100` on Testnet/Regtest post-Model D), and active `0 KRISTA` Free Entry Zero-Coin PoW keys (`MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150`, `240`-block lease [`50` Testnet/Regtest post-Model D], `20`-block challenge freshness, `HashX11KVS` `15–19` bit adaptive Mainnet / `12–16` bit Testnet). While `nHeight < nAdamBootstrapLimit` (`2,500` Mainnet / `100,000` Testnet / `1,000` Regtest) and non-MN keys remain below `GetAdamMinersCount(H) + 2` (`12`), block producers (`vout[0]` coinbase pubkeys) from blocks `1..199` are included as `bootstrapKeys` (with reorg-safe block-hash-keyed lookup) to prevent chain stalls before explicit miner registrations accumulate.
   * **Regtest**: Injects 20 deterministic bootstrap public keys (`0..19`) alongside registered validators:

     $$\text{Pool}_{\text{bootstrap}} = \lbrace \text{DeterministicPubKey}_0, \dots, \text{DeterministicPubKey}_{19} \rbrace$$

2. **Strict Masternode Exclusion from Miner Pool**:
   * Under KTIP-0016 strict 3-tier role separation, `SelectAdamNodes` unconditionally removes all `masternodeKeys` (`4,200 KRISTA`) from `minerPool` before selecting the ADAM miner committee (`minerPool.size() >= threshold` required). Masternodes never occupy `vAdamMiners` miner seats.

3. **Uniform Masternode Coordinator VRF (`"ADAM_MN_COORD_V6"`)**:
   * **Active Masternodes Present (`!masternodeKeys.empty()`)**: `SelectAdamNodes` collects matured Active Masternodes (`vrfMaturedKeys`, `ADAM_VRF_KEY_MATURITY = 100` blocks; falling back to all `masternodeKeys` only if zero MNs have reached maturity) and elects the primary Coordinator **uniformly** over `drawMns`:

     $$\text{ticket} = \text{SHA256D}\left(\text{Seed}_H \mathbin{\Vert} \text{"ADAM\_MN\_COORD\_V6"}\right) \pmod{\lvert\text{drawMns}\rvert}$$

   * **Cold-Start / Regtest Fallback (`masternodeKeys.empty()`)**: Only when zero Active Masternodes exist does `SelectAdamNodes` rank `minerPool` by $\text{Hash}(\text{Seed}_H \mathbin{\Vert} \text{PubKey}_i)$ and elect the primary Coordinator in strict priority: matured `Coin-Lock` $\to$ any `Coin-Lock` $\to$ Block `1..199` `Bootstrap` $\to$ lowest-ranked `Free Entry` key (excluding that Coordinator from `minerPool` if `minerPool.size() > 10`).

4. **10-Seat Dual-Track Committee Election (`5` Coin-Lock + `5` Free Entry, Bidirectional Spillover)**:
   * `ElectDualTrackValidators()` computes each non-MN miner's deterministic rank:

     $$\text{Rank}_i = \text{Hash}\left(\text{Seed}_H \mathbin{\Vert} \text{PubKey}_i\right)$$

   * Candidates are sorted in ascending order of $\text{Rank}_i$ and partitioned into **`Coin-Lock`** (`250 KRISTA`) and **`Free Entry`** (`0 KRISTA` Zero-Coin PoW / Bootstrap / Regtest).
   * Up to **`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`** seats are filled from `Coin-Lock` and up to **`ADAM_MODELD_FREE_TRACK_QUOTA = 5`** seats are filled from `Free Entry`.
   * Any unfilled seats up to **`ADAM_MODELD_MINERS_COUNT = 10`** spill over **bidirectionally** (remaining `Coin-Lock` candidates first, then remaining `Free Entry` candidates).
   * The elected `10` seats are sorted in ascending $\text{Rank}_i$ order into `vSelectedMinersOut` (`vAdamMiners`), and unselected `Coin-Lock` followed by unselected `Free Entry` miners populate `vStandbyMiners`.

5. **Grace Windows, Same-Track Standby Handover ($t \ge 60\text{s}$), & Threshold Relaxation ($t \ge 120\text{s}$)**:
   * **Grace Windows**: Non-Regtest block assembly (`CreateNewBlock`) waits up to **`ADAM_SOLUTION_GRACE_WINDOW_MS = 3,000 ms`** (`src/miner.cpp`) so slower committee miners can deliver up to `10/10` partial solutions, plus up to **`1,000 ms`** (`40 × 25 ms` polls after meeting BFT threshold) during LLMQ share collection before sealing `vQuorumSig`.
   * **Standby Handover ($t \ge 60\text{s}$)**: If a block is delayed by $\ge 60\text{s}$ (`ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS = 60`, advancing every `ADAM_COMMITTEE_FALLBACK_SLOT_SECS = 30`), `ResolveAdamCommitteeForTime` / `ValidateAdamCommitteeForTime` (`src/adam/adam_election.cpp`) allow silent seats in `vAdamMiners` to be filled **only** by **same-track** standby validators (`Coin-Lock -> Coin-Lock`, `Free Entry -> Free Entry`, evaluating solutions at either seat index `i` or `standbyPoolIdx = 10 + globalStandbyIdx`) in strict sequential track order (`k_t > prevStandbyIdxInTrack[t]` and `k_t < nReplacedInTrack[t] + nSlot`), without displacing any honest primary miner that solved its puzzle. Both helpers resolve tracks against `CCoinsViewCache* pView` so IBD and reorg validation match `SelectAdamNodes`.
   * **Proposal Vetoes & Single-Block Guard**: `ActiveProposalGuard` (`src/miner.cpp`) prevents any node from producing competing PoW and PoS blocks for the same `(parentHash, coordinatorKey)`. During `qblockprop` validation (`src/net_processing.cpp`), LLMQ signers veto proposals that substitute a primary seat despite a valid cached primary solution or omit a primary validator's solution (`vAdamSolutions[i].empty()`) cached locally for **`>= 5s`** (`mapAdamSolutionFirstSeen`), as well as proposals whose `"KTLQ"` receipt omits a locally `>= 5s`-seen `H-1` LLMQ signer (`>= 90s` block-gap bypass).
   * **Threshold Relaxation ($t \ge 120\text{s}$)**: When `nBlockTimeDiff >= ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS` (`120s`), `GetAdamEffectiveThreshold(nHeight, nBlockTimeDiff)` relaxes `nAdamThresholdModelD` (`5` on Mainnet/Regtest, `3` on Testnet) by `1` every `60s` (`ADAM_THRESHOLD_RELAXATION_SLOT_SECS = 60`) down to **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`**.

6. **KTIP-0016 Model D (`45/35/20`) Economics, KTIP-0015 `rewarddb`, & On-Chain PoSe Scoring**:
   * **Gross & Net Pool (Period 0)**: Gross block subsidy is **`17.00000000 KRISTA`** (`H >= 2`, decaying `-2.15%` every `259,200` blocks; `2,880` blocks/day on Mainnet). After withholding **`7%`** (`1.19000000 KRISTA`) for the **stateless `240`-block epoch Base Treasury** (`GetEpochBaseTreasuryPayout`), the **`93%` Net Pool (`15.81000000 KRISTA`)** distributes steady-state (`M >= 25` Active MNs) **`45 / 35 / 20`** (`ComputeModelDNetSplits` in `src/masternode-payments.cpp`). When active KTDIP3 Masternodes `M < 25` (`MODEL_D_LLMQ_RAMP_MNS = 25`), the Signer-Only LLMQ share scales linearly as **`35% * max(1, M) / 25`** and shifts the unused remainder `1:1` into the `10`-seat ADAM miner committee (`0%` extra inflation):

     | Recipient Tier | Net Pool Share | Period 0 / Block | Period 0 / Day (`2,880` blk) | Settlement & Accrual Mechanism |
     | :--- | :--- | :--- | :--- | :--- |
     | **Passive Masternode** (`1` deterministic MN winner) | **`10.00%`** | `1.58100000 KRISTA` | `4,553.28 KRISTA` | Accrued in **`rewarddb`** (`KTDIP3` `scriptPayout` / operator split) |
     | **Signer-Only LLMQ Quorum** (`35% / N` per `"KTLQ"` signer) | **`35.00%`** *(M>=25)* | `5.53350000 KRISTA` | `15,936.48 KRISTA` | Accrued in **`rewarddb`** (`H-1` lag-1 `"KTLQ"` `nSignerMask` signers; `M < 25`: `35% * max(1, M) / 25`) |
     | **ADAM Miner Committee** (`10` seats: `5` CL + `5` Free) | **`35.00%+`** (`17.5%` CL + `17.5%` Free base) | `5.53350000 KRISTA` (`0.55335` base / seat) | `15,936.48 KRISTA` | Accrued in **`rewarddb`** (`Equal Work -> Equal Pay`; + any `M < 25` LLMQ ramp-in surplus) |
     | **Block Producer — PoW** (`+ 100%` tx fees) | **`20.00%`** | `3.16200000 KRISTA` + fees | `9,106.56 KRISTA` | Paid immediately in coinbase `vout[0]` (folding any matching flush) |
     | **Block Producer — PoS Staker** (`+ 100%` tx fees) | **`17.00%`** | `2.68770000 KRISTA` + fees | — | Paid immediately in coinstake (`vout[1..k]`, preserves CLTV) |
     | **Block Producer — PoS Coordinator** | **`3.00%`** | `0.47430000 KRISTA` | — | Accrued in **`rewarddb`** (`active` signing Coordinator) |
     | **Unclaimed LLMQ / Miner Slots** | Unfilled slots | Split `50% / 50%` | — | **`50%` immediate `OP_RETURN <"KTBRN">` burn** + **`50%` Accrued Treasury** (`rewarddb`) |

   * **KTIP-0015 Deterministic Accrued Reward Ledger (`rewarddb`)**: Active from Block `1` (`src/evo/rewardledger.{h,cpp}`). Period 0 flush threshold is **`4.20000000 KRISTA`** (`max(0.01, GetBlockValue * 21 / 85)`), with **`2,880`-block (`24h`) inactivity flush** (`>= 0.0001 KRISTA`), **`259,200`-block (`90d`) sub-dust burn prune** (folded into `OP_RETURN <"KTBRN">`), max **`16` flushes per block**, and **1-block-lag FIFO** determinism.
   * **On-Chain PoSe Scoring (`src/evo/deterministicmns.cpp`)**:
     - **`-5` PoSe recovery** for verified `"KTLQ"` lag-1 LLMQ signers AND the active signing Coordinator (`vAdamCoordinatorSig`),
     - **`+5` PoSe penalty** ONLY for a missed primary Coordinator replaced on-chain by PoBLS fallback,
     - **`0` PoSe penalty** for LLMQ non-signers (since MNs are excluded from `vAdamMiners`, committee substitution does not penalize MNs),
     - **`nPoseReviveCooldownBlocks = 120`** on Mainnet (`12` on Testnet/Regtest) before a PoSe-banned MN may revive via `ProUpServTx`.

---

## 4. Block Header Extensions & Serialization

When `Consensus::UPGRADE_MODELD` (`nHeight >= 200`) is active, blocks are serialized using **Version 12** (`CBlockHeader::CURRENT_VERSION = 12`). Pre-Model D bootstrap blocks (`1 <= nHeight < 200`) use classic **`nVersion = 3`** (`HashX11KVS`, `nVersion < 4`) without ADAM header extensions. The `CBlockHeader` class in `src/primitives/block.h` extends the header for `nVersion >= 12` with five ADAM/LLMQ consensus fields:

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

    // ADAM & MPA Extended fields (Version >= 12)
    std::vector<CPubKey> vAdamMiners;                  // Public keys of the 10 elected non-MN committee miners
    std::vector<std::vector<unsigned char>> vAdamSolutions; // Serialized partial solutions (nonce + miner signature)
    std::vector<unsigned char> vAdamVRFProof;          // Coordinator's VRF signature on previous seed
    std::vector<unsigned char> vAdamCoordinatorSig;    // Coordinator's signature on final block header hash
    std::vector<unsigned char> vQuorumSig;             // O(1) compact BLS12-381 LLMQ block quorum signature
};
```

### 4.1 Hashing and Serialization Order
Unlike `vAdamCoordinatorSig` and `vQuorumSig` (which authenticate the finished block header hash and are excluded during `SER_GETHASH`), `vAdamVRFProof` is generated *before* the block hash is computed and is included in the header serialization during `GetHash()`, cryptographically locking the VRF proof into the block hash.

### 4.2 Block Hashing Chain (Stateless)
For `nVersion >= 12`, `CBlockHeader::GetHash()` (`src/primitives/block.cpp`) hashes the serialized header (`SER_GETHASH`, excluding `vAdamCoordinatorSig` and `vQuorumSig`) through a chain of $M = \text{vAdamMiners.size()}$ sequential 3-permutation rounds (`M = 10` under Model D; legacy Version 11 Fallback Mode was removed in `v2.3.1.0`):

For each round $i \in \lbrace 0, \dots, M-1 \rbrace$:
1. Derive a unique round hash from the previous block hash and round index:

   $$\text{roundHash}_i = \text{Hash}\left(\text{hashPrevBlock} \mathbin{\Vert} i\right)$$

2. Extract the first byte $v_i = \text{roundHash}_i[0]$.
3. Calculate an odd coprime multiplier $m_i$:

   $$m_i = v_i \mid 1$$

   If $m_i < 3$, set $m_i = 3$. This ensures the multipliers are coprime to $2^{256}$, preserving 100% entropy.
4. Perform the 3-permutation compound round hashing (`GetAdam3PermutationAlgos(hashPrevBlock, vAdamMiners[i], algo1, algo2, algo3)` over `17` uniform single-pass algorithms = `4,080` permutations, excluding asymmetric `X11KVS`):
   - **Round 0**:
     * Compute:

       $$H_0^{(3)} = \text{CalculateAdamPuzzleHash}(\text{algo3}, \text{SerializedHeader})$$

       $$H_0^{(2)} = \text{CalculateAdamPuzzleHash}\left(\text{algo2}, \left( H_0^{(3)} \times 1 \right) \pmod{2^{256}}\right)$$

       $$H_0 = \text{CalculateAdamPuzzleHash}\left(\text{algo1}, \left( H_0^{(2)} \times 1 \right) \pmod{2^{256}}\right)$$

     * Apply multiplier:

       $$H_{\text{prev}} = (H_0 \times m_0) \pmod{2^{256}}$$

   - **Round $i > 0$**:
     * Compute:

       $$H_i^{(3)} = \text{CalculateAdamPuzzleHash}(\text{algo3}, H_{\text{prev}})$$

       $$H_i^{(2)} = \text{CalculateAdamPuzzleHash}\left(\text{algo2}, \left( H_i^{(3)} \times (i + 1) \right) \pmod{2^{256}}\right)$$

       $$H_i = \text{CalculateAdamPuzzleHash}\left(\text{algo1}, \left( H_i^{(2)} \times (i + 1) \right) \pmod{2^{256}}\right)$$

     * Apply multiplier:

       $$H_{\text{prev}} = (H_i \times m_i) \pmod{2^{256}}$$

The final hash $H_{\text{prev}}$ after round $M - 1$ is returned as the block hash. (Pre-Model D blocks `1 <= nHeight < 200` with `nVersion = 3 < 4` compute `HashX11KVS` over the 80-byte header.)

---

## 5. Consensus Validation Rules

When a block is received, `ContextualCheckBlockHeader`, `CheckBlock` (`src/main.cpp`), `CheckAdamBlockConsensus`, and `CheckAdamBlockLlmqRules` (`src/validation_adam.cpp`) enforce the following rules when `Consensus::UPGRADE_MODELD` (`nHeight >= 200`) is active:

1. **Version Enforcement & Downgrade Prevention**:
   - Pre-Model D (`1 <= nHeight < 200`) blocks require `nVersion >= 3`.
   - Once `Consensus::UPGRADE_MODELD` activates (`nHeight >= 200` on Mainnet, Testnet, and Regtest), `ContextualCheckBlockHeader`, `CheckAdamBlockConsensus`, and `CheckAdamBlockLlmqRules` strictly require `block.nVersion == 12` and reject any `block.nVersion != 12` block with a `bad-version` DoS error.

2. **Miners & Solutions Sizing (`Version 12`)**:
   - `vAdamMiners` size must match `GetAdamMinersCount(nHeight)` (**`ADAM_MODELD_MINERS_COUNT = 10`**, strictly non-Masternode miners).
   - `vAdamSolutions` size must match `vAdamMiners.size()` (**`10`**).
   - The expected primary Coordinator is derived uniformly over matured Active Masternodes via `SelectAdamNodes` (`"ADAM_MN_COORD_V6"`), or rotated across Active MNs via `GetAdamFallbackCoordinatorCandidates` + `GetAdamFallbackCoordinatorForSlot` when $t \ge 45\text{s}$.

3. **VRF Proof Validation**:
   - `vAdamVRFProof` must verify against $\text{Seed}_{H-1}$ under `BLSDomain::ADAM_VRF` for the active Coordinator (`VerifyAdamOrDip3Signature` / `VerifyBLSWithECDSAFallback`), its BLS public key must match the Coordinator block signature's BLS key (`bad-adam-vrf-coord-bls-mismatch`), and intra-block BLS consistency is enforced (`bad-intra-block-bls-key`).

4. **Election Path Validation**:
   - Across Mainnet, Testnet, and Regtest (`!fBlockOfflineSync || Params().IsRegTestNet()`), `ValidateAdamCommitteeForTime` verifies that `vAdamMiners[0..9]` matches `SelectAdamNodes` (or a valid same-track standby handover when $t \ge 60\text{s}$), resolving miner tracks against `pView`.

5. **Partial Solutions Validation**:
   - The count of valid partial solutions must satisfy `GetAdamEffectiveThreshold(nHeight, nBlockTimeDiff)` (`nAdamThresholdModelD = 5` on Mainnet/Regtest, `3` on Testnet, relaxing after `120s` by `1` every `60s` down to `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`).
   - Each non-empty solution is parsed into `(nonce, signature)` (`HasExactAdamSolutionEncoding`), requiring a mandatory `33`-byte compressed `MinerPubKey_i`.
   - The puzzle hash is computed using `GetAdam3PermutationAlgos(hashPrevBlock, MinerPubKey_i, algo1, algo2, algo3)` (`4,080` permutations of `17` single-pass algorithms, excluding `X11KVS`):

     $$\text{PuzzleHash} = \text{algo1}\left( (\text{minerIdx} + 1) \times \text{algo2}\left( (\text{minerIdx} + 1) \times \text{algo3}(\text{Challenge}) \right) \right) \pmod{2^{256}}$$

     where $\text{Challenge} = \text{Seed}_H \mathbin{\Vert} \text{MinerPubKey}_i \mathbin{\Vert} \text{Nonce}_i$.
   - `PuzzleHash` must satisfy $\text{scaledTarget} = \min(\text{Target} \ll \text{nAdamDifficultyShiftV2}, \text{powLimit})$ on Mainnet/Testnet (`nAdamDifficultyShiftV2 = 6`; Regtest bypasses target bounds).
   - The signature must verify against `MinerPubKey_i` (and its registration-pinned BLS key via `VerifyAdamOrDip3Signature(..., BLSDomain::ADAM_SOL)`) signing `PuzzleHash`.

6. **Coordinator Signature, PoW CoinStake Ban, & PoW-Lock Rejection**:
   - `vAdamCoordinatorSig` must verify against the active Coordinator (`expectedCoordinator` at $t < 45\text{s}$, or `activeFallback`/`prevFallback` at $t \ge 45\text{s}$) signing the block header hash under `BLSDomain::ADAM_COORD`.
   - Any `IsCoinStake()` transaction inside a PoW block (`!block.IsProofOfStake()`) is strictly rejected (`bad-cs-in-pow`), with `fAllowCoinStake` gating `CheckTxInputs`.
   - Any transaction containing a non-zero `MatchPoWLockRegistration` output (deprecated `10 KRISTA PoW-Lock`) is rejected unconditionally (`bad-txns-powlock-deprecated`) in `CheckTransaction` (`src/consensus/tx_verify.cpp`), mempool, miner, RPC, and Qt.

7. **LLMQ Block Quorum Signature & Lag-1 `"KTLQ"` Receipt Validation**:
   - `CheckAdamBlockLlmqRules` enforces `vQuorumSig` verification (`llmq::GetQuorumThreshold(N)` = `floor(2N/3) + 1`, `4-of-5` up to `11-of-15`) against `GetActiveQuorum(nHeight)`.
   - Starting at `UPGRADE_MODELD + 1` (**Block `201`**), whenever `IsLlmqReceiptRequired` holds (`>= 5` valid DIP3 Masternodes at `H-2` and `RegTest || (H-1) > nAdamQuorumEnforcementHeight`), `txPayee` (`vtx[0]` PoW / `vtx[1]` PoS coinstake) MUST include one `nValue == 0` `OP_RETURN <"KTLQ" (4B) || CQuorumSignature>` receipt verifying block `H-1` against `GetActiveQuorum(H-1)`.

---

## 6. Wallet & RPC API Integration

To support developers and mining pool operators, the RPC API exposes the cooperative consensus fields:

### `getblocktemplate` Request & Response
External miners (`cpuminer-opt -a adam`, `ccminer -a adam`) may pass a JSON template request object containing `"mineraddress"` (`{"mineraddress": "<KRISTA_address>"}`) to target a specific registered validator seat held by the wallet.
When `nVersion >= 12` (`UPGRADE_MODELD`), `getblocktemplate` operates in two response modes depending on the caller's role in the current round:
* **External Committee Puzzle Work Response** (returned when a locally held validator key or the requested `"mineraddress"` is elected as one of the `10` committee miners and has not yet submitted a puzzle solution for the current tip):
  * `capabilities`, `version` (`12`), `previousblockhash`, `transactions` (`[]`), `bits`, `height`, `curtime`
  * `target`: Hex-encoded 256-bit relaxed puzzle target (`scaledTarget = Target << nAdamDifficultyShiftV2`, clamped to `powLimit` on Mainnet/Testnet; `~UINT256_ZERO` on Regtest).
  * `puzzleheader`: 80-byte hex-encoded puzzle input prefix (`32-byte adamSeed || 0x21 || 33-byte compressed myMinerKey || 10-byte zero padding || 4-byte nonce slot`).
  * `powalgo`: Assigned 3-permutation puzzle algorithm descriptor (`"<algo1>+<algo2>+<algo3>+<minerIdx>"`, e.g., `"whirlpool+fugue+haval+0"`).
* **Waiting Response** (returned when no local/specified validator key is elected in the current round, its puzzle is already solved for the current tip, or the active pool is empty — preventing wasted CPU/GPU cycles without falling back to classic BIP22):
  * `capabilities`, `version` (`12`), `previousblockhash`, `transactions` (`[]`), `height`, `curtime`, and `"status": "waiting_for_election"`.
* **Coordinator Full Block Template vs. `getblock` JSON Fields**:
  * When `getblocktemplate` assembles a full Coordinator block template (`src/rpc/mining.cpp`), it exposes lowercase `adamminers` (array of hex-encoded compressed public keys), `adamsolutions`, `adamvrfproof`, and `adamcoordinatorsig`.
  * When `getblock` serializes a confirmed or candidate block via `blockToJSON` (`src/rpc/blockchain.cpp`), it exposes camelCase `vAdamMiners` (array of Base58Check KRISTA addresses via `EncodeDestination(miner.GetID())`), `vAdamSolutions`, `adamSeatAlgos` (assigned 3-permutation algorithm strings per committee seat), `adamCoordinator` (resolved Coordinator Base58Check address), `vAdamVRFProof`, `vAdamCoordinatorSig`, `vQuorumSig`, `adamQuorumSigners` (`signedCount`, `quorumSize`, `threshold`, `verified`, and `signers` array), `llmqReceipt`, and `protocolBurn`.
  * `getadamminers` reports the active pool (`masternode`, `coin_lock`, `zerocoin_pow`, `bootstrap`), current `10`-seat election (`5` Coin-Lock + `5` Free Entry), and Coordinator.

### `generate` RPC & Qt Wallet Miner Hub
The `generate` / `setgenerate` RPCs and the **KristaTech-Qt Miner Hub** (`MINER HUB` tab, `MinerHubWidget`) handle cooperative block assembly and puzzle solving for ADAM blocks. Instead of performing traditional high-difficulty hash grinding, the node:
1. Determines which local wallet/Masternode keys are elected as `10`-seat Committee Miners (`Coin-Lock` / `Free Entry`) or as the MN Coordinator based on the rolling seed.
2. Solves lightweight partial PoW puzzles across all locally held elected validator seats and broadcasts `ADAMSOL` messages (and on peer `VERACK` sends up to `MAX_ADAMSOL_SYNC_PER_PEER = 32` cached current-tip `ADAMSOL` messages via `CollectCachedAdamSolutionsForTip`, re-broadcasting every `60s` via `ADAMSOL_REBROADCAST_INTERVAL_SECS = 60` while stalled; `AutoRegisterMiner` skips only when `!amnodeman.GetActiveMasternodesCopy().empty()` and registers only `250 KRISTA` Coin-Lock or `0 KRISTA` Free Entry seats).
3. If elected as Coordinator, collects committee solutions, pays the immediate PoW Block Producer coinbase share (`20%` net + `100%` tx fees in `vout[0]`, folding any matching `rewarddb` flush) to the elected Coordinator's address (or its Masternode cold payout `scriptPayout` / optional `scriptOperatorPayout` split when backed by `4,200 KRISTA` KTDIP3 collateral), embeds the lag-1 `"KTLQ"` receipt (`201+`) and scheduled `rewarddb` flushes, deterministically signs `vAdamVRFProof` and `vAdamCoordinatorSig`, requests an active-MN-scaled LLMQ `vQuorumSig` (**`4-of-5`, `7-of-9`, `8-of-11`, or `11-of-15`** via `floor(2N/3)+1`), and submits the finished block to the network. The standalone **MINER HUB** TopBar tab includes **Full Screen (`F11` / `Esc`)** monitoring, 1-click CPU mining, non-blocking 1-click **`Coin-Lock` (`250 KRISTA`)** and **`Free Entry` (`0 KRISTA`)** registration (with automatic promotion from Free Entry to Coin-Lock when eligible `100+` conf inputs exist; legacy `10 KRISTA PoW-Lock` is removed), `< 240`-block expiring/expired lock warnings (`<= 24` blocks for leases) with inline `Unlock & Renew`, external RPC miner (`cpuminer`/`ccminer`) detection, live committee role & `ADAMSOL` badges, sortable columns, custom labels, and 1-click masked `cpuminer` command copy.

---

## 7. Proof-of-Stake (PoS) Integration & Cooperative PoS

ADAM does not replace Proof-of-Stake (PoS) but integrates with it to form a **Hybrid Cooperative PoS + Proof-of-Loyalty (PoL)** consensus mechanism where PoS/PoL and ADAM cooperative PoW mining operate together.

In traditional PoS, block production is determined solely by the staking weight (coin balance). In KristaTech, staking combines **live self-renewing PoL (`1x–3x`)** kernel weighting with the cooperative miner-coordinator-LLMQ validation loop to prevent block grinding, selfish staking, and targeted leader DoS.

### The Staking and Cooperative Lifecycle (`UPGRADE_MODELD`, Height $\ge$ 200)

Once `Consensus::UPGRADE_MODELD` activates at **Block `200`** across Mainnet, Testnet, and Regtest, block generation transitions from classic PoW (`nVersion = 3`) to Hybrid Cooperative PoS/PoW (`nVersion = 12`). On Mainnet, `nStakeMinDepthV2 = 600` confirmations delays initial stake maturation until **Block `#602+`** (`30` confs on Testnet, `2` confs on Regtest), after which PoW cooperative mining and PoS/PoL staking run in parallel:

> [!IMPORTANT]
> **No Single-Signature PoS Blocks:** Proof-of-Work (ADAM cooperative mining) never ends or gets disabled in favor of PoS. Every PoS block in KristaTech is hybrid, requiring valid partial PoW puzzles solved by the `10`-seat ADAM miner committee (`vAdamSolutions`), double-signing by the staker (`vchBlockSig`) and the MN ADAM Coordinator (`vAdamCoordinatorSig`), plus the BFT LLMQ quorum signature (`vQuorumSig`). Single-signature blocks are strictly rejected.

1. **Best-Kernel Staking Entitlement (`PoS + Live Self-Renewing PoL 1x–3x`)**:
   The wallet's staking thread (`ThreadStakeMinter` / `CWallet::CreateCoinStake` in `src/wallet/wallet.cpp`) scans ALL eligible UTXOs (satisfying `nStakeMinDepthV2`: `600` Mainnet / `30` Testnet / `2` Regtest) in batches of `STAKE_SCAN_BATCH_SIZE = 256`, retaining up to `MAX_BEST_STAKE_CANDIDATES = 4` candidates ranked by exact 320-bit kernel score `IsBetterPoSKernelScore` (`src/kernel.cpp`: earlier `nTime` wins, then smallest `a.hashKernel * b.nStakeWeight`) weighted by coin value and live self-renewing **PoL (`1x–3x`)** loyalty multiplier.

2. **Cooperative Puzzle Collection & Alternating Slot-Opening Priority**:
   At each 15-second `TimeProtocolV2` slot opening (`ADAM_SLOT_PRIORITY_WINDOW_MS = 2500` ms in `src/miner.cpp`), PoW and PoS alternate priority based on the parent block type (`pindexPrev->IsProofOfStake()`): after a PoW block, PoS stakers proceed immediately (`0ms`) while PoW coordinators (`BitcoinMiner` and `TryAssembleCoordinatorBlockAsync`) wait `2500ms`; after a PoS block, PoW coordinators proceed immediately (`0ms`) while PoS stakers (`ThreadStakeMinter`) wait `2500ms` (with seamless fallback inside the same 15-second slot if no block is produced during the priority window). Once a staking thread wins a valid kernel, it builds a **Version 12** block template (`CreateNewBlock`), retrieves the `10`-seat non-MN committee via `SelectAdamNodes` (or `ResolveAdamCommitteeForTime` at $t \ge 60\text{s}$), and collects partial PoW solutions from `mapAdamSolutionsCache` until `GetAdamEffectiveThreshold` is met.

3. **Unified Coordinator PoS Auction & Decentralized Co-Signing (`ThreadPoSCoordAuction`, `POSCOORDREQ` / `POSCOORDSIG`)**:
   - **Unified Local/Remote Auction (`src/adam/adam_pos_coord.cpp`)**: `ThreadPoSCoordAuction` collects BOTH local and remote `POSCOORDREQ` co-signing candidates per `(parentHash, targetCoordinator)` for `-poscoordauctionms` (`DEFAULT_POS_COORD_AUCTION_WINDOW_MS = 800` ms default, `MAX = 2000` ms, `MAX_CANDIDATES = 64`) and signs/releases the best-kernel block via `AcquireCoordinatorProposalSlot` (enforcing `POSCOORDREQ` P2P rate limits of `32/15s` per peer and `64/15s` per `/16` subnet in `src/net_processing.cpp`).
   - **Remote Coordinator (P2P Co-Signing)**: When the active MN Coordinator resides on a remote node, the staker signs `ComputePoSCoordRequestHash` with the coinstake input's ECDSA key (`SignPoSCoordRequest`) and broadcasts `POSCOORDREQ` across peers (`CheckBlockTime`, `CheckBlock(..., fCheckSig=false)`, `ContextualCheckBlock`, `CheckProofOfStake`, and `ConnectBlock(..., fJustCheck=true)` verified pre-relay); the active Hot Coordinator verifies `VerifyPoSCoordRequestAuth` and `TestBlockValidity`, picks the auction winner, signs `vAdamVRFProof` + `vAdamCoordinatorSig`, and returns `POSCOORDSIG` back across P2P. The staker then broadcasts `PROPOSEBLOCK` to collect `QUORUMSIGSHARE` shares and aggregates the active BFT LLMQ `vQuorumSig` via `BuildCompactQuorumSignature` (**`4-of-5` up to `11-of-15`**).
   - **KTIP-0016 PoS Reward Split**: In a PoS block, the **`20%`** producer share splits into **`17.00%` Staker** (`2.68770000 KRISTA` in Period 0 + `100%` tx fees paid immediately in coinstake `vout[1..k]`) + **`3.00%` PoS Coordinator** (`0.47430000 KRISTA` in Period 0 accrued in `rewarddb` to the active signing Coordinator).

4. **Staker Block Signature (Dual Locking)**:
   The finalized block is secured using distinct cryptographic proofs:
   - **ADAM Coordinator Signature (`vAdamCoordinatorSig`)**: Generated by the active MN Coordinator (locally or via `POSCOORDSIG`) certifying the cooperative PoW round and VRF seed transition.
   - **PoS Block Signature (`vchBlockSig`)**: Generated by the staker's wallet using `SignBlock` (signing the final block hash with the staking UTXO key).
   - **LLMQ Block Signature (`vQuorumSig`)**: Aggregated 99-byte BLS12-381 quorum certificate across `floor(2N/3)+1` active LLMQ Masternodes.

### Dual Validation on the Network

When a peer receives a Cooperative PoS block, `CheckBlock` and `CheckAdamBlockConsensus` / `CheckAdamBlockLlmqRules` require both consensus tracks to pass:
1. **Proof-of-Stake Verification**: Verifies the `coinstake` transaction, kernel hash difficulty (with live PoL `1x–3x` multiplier), `nStakeMinDepthV2` depth (`600` Mainnet / `30` Testnet / `2` Regtest), and `vchBlockSig`.
2. **ADAM + LLMQ Verification**: Verifies `vAdamSolutions` meeting `GetAdamEffectiveThreshold`, `vAdamVRFProof`, `vAdamCoordinatorSig`, `vQuorumSig`, and (from Block `201+`) the lag-1 `"KTLQ"` LLMQ receipt in `vtx[1]`.

---

## 8. LLMQ (Long-Living Masternode Quorums) & Deterministic Quorum BLS Multi-Signatures

To validate and sign Version 12 block templates under `UPGRADE_MODELD` (`nHeight >= 200`), the network relies on **Long-Living Masternode Quorums (LLMQs)** implementing a **Deterministic Quorum BLS Multi-Signature** scheme (deterministic committee selection via `BuildDeterministicQuorum` and O(1) compact 99-byte aggregated BLS12-381 certificates via `BuildCompactQuorumSignature` / `FORMAT_COMPACT_AGG_BLS = 0x02`, or `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03` during P2PK fallback, without interactive Feldman/Pedersen VSS/DKG rounds).

> [!NOTE]
> **Quorum Threshold Distinction:**
> Do not confuse the **ADAM Cooperative Mining Threshold** (for the `10`-seat non-MN miner puzzle solutions `vAdamSolutions`) with the **LLMQ Signature Verification Threshold** (dynamic BFT supermajority for Masternode block signature `vQuorumSig`):
> * **ADAM Threshold**: Enforces that at least `nAdamThresholdModelD` of the **`10`** elected non-MN committee miners (**`5` out of `10`** on Mainnet and Regtest, **`3` out of `10`** on Testnet, relaxing after `120s` by `1` every `60s` down to **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`**) solve and submit their 3-permutation PoW puzzle solutions (`vAdamSolutions`).
> * **LLMQ Threshold**: Enforces that at least `llmq::GetQuorumThreshold(N)` active LLMQ members — **`floor(2N/3) + 1`** (**`4-of-5`**, **`7-of-9`**, **`8-of-11`**, or **`11-of-15`**, scaled dynamically with active Masternodes via `GetTargetQuorumSize`) — must sign the proposed block hash (`qsig.Verify(header.GetHash(), quorum, ...)`) using their BLS12-381 keys (`blsPubKeyOperator` in `evodb` or `DeriveBLSFromCKey` authorized by `secp256k1`, packed into `vQuorumSig` via `BuildCompactQuorumSignature` / `CQuorumSignature`).

### A. Quorum Topology and Parameters
* **Quorum Size & Threshold**: `GetTargetQuorumSize` and `llmq::GetQuorumThreshold(N)` (`src/llmq.cpp`) scale each active LLMQ dynamically by verified active Masternode count and enforce a **`floor(2N/3) + 1`** BFT supermajority: **`5`** (**`4-of-5`**) for `<25` MNs, **`9`** (**`7-of-9`**) for `25–49`, **`11`** (**`8-of-11`**) for `50–99`, and **`15`** (**`11-of-15`**) for `>=100` MNs.
* **Epoch Intervals & Per-Block Quorum Rotation**:
  - **Epoch Seed Interval**: `quorumEpochInterval` is **`100` blocks** on Mainnet and **`10` blocks** on Testnet and Regtest (`GetActiveQuorum`).
  - **Per-Block Quorum Rotation (`fRotationActive`)**: Active from Block **`200`** on Mainnet and Testnet (and Block **`800`** on Regtest), `GetActiveQuorum` runs `BuildDeterministicQuorum(nHeight)` at **every block height** using the deterministic epoch seed from `seedHeight = ((nHeight / quorumEpochInterval) * quorumEpochInterval) - 1`. (Prior to Regtest rotation at `800`, `GetActiveQuorum` evaluates at `max(200, (nHeight / 10) * 10)`.)
* **Quorum Signature Verification (`CQuorumSignature::Verify`)**:
  - Active across Mainnet, Testnet, and Regtest from `UPGRADE_MODELD` (Block `200`, enforced strictly on Mainnet after `nAdamQuorumEnforcementHeight = 200`), enforcing `floor(2N/3) + 1` (**`4-of-5`**, **`7-of-9`**, **`8-of-11`**, or **`11-of-15`**).
  - Lag-1 `"KTLQ"` receipts in `txPayee` activate automatically at Block **`201`** (`IsModelDActive(nHeight - 1)`) whenever `>= 5` valid KTDIP3 Masternodes exist at `H-2` (and `RegTest || (H-1) > nAdamQuorumEnforcementHeight`), paying **`35%`** of the net pool (`35% / N` per verified signer) in `rewarddb`.

### B. Active Masternode Filtering (100% On-Chain Deterministic Pool)
To ensure the network is robust, decentralized, and immune to P2P memory-state divergence:
* Quorums and ADAM validator elections are resolved 100% deterministically from verified on-chain state — **`CDeterministicMNManager` (`evodb`, `4,200 KRISTA` KTDIP3)** for Masternodes and UTXO/regcache state for miners — with zero fallback to in-memory P2P `mnodeman`.
* **LLMQ Bootstrap Fallback (`< 5` MNs)**: If fewer than `5` verified on-chain Active Masternodes exist (`nVerifiedOnChainMNs < 5`), `ElectQuorumMembers` strictly preserves all verified real Active Masternodes (`1..4`) in the quorum and fills only the remaining slots up to `5` from `GetAdamMinerPool(nHeight - 1, pView)` with Coin-Lock fallback capped at **`LLMQ_FALLBACK_COIN_LOCK_CAP = 2`**, followed by Block `1..199` `Bootstrap`, then `Zero-Coin Free Entry`, and finally overflow `Coin-Lock` (strictly distinct from the `10`-seat `5 + 5` ADAM miner committee).
* No hardcoded key ID filtering or local wallet restrictions are applied on Mainnet, Testnet, or Regtest, ensuring a fully decentralized and trustless consensus environment.

### C. Deterministic Epoch-Seed Hash Ranking & Per-Block Liveness Evaluation
To guarantee 100% consensus agreement on quorum membership across all nodes while protecting quorum members against targeted DoS/DDoS attacks (`ElectQuorumMembers` in `src/llmq.cpp`):
- Each on-chain active Masternode (from `evodb` KTDIP3 non-banned valid list, cross-checked against the snapshot list at `seedHeight - 1` when available) is scored deterministically using the epoch ADAM seed, collateral outpoint, and `proTxHash`:

  $$\text{Score}_i = \text{SHA256D}\left(\text{Seed}_{\text{seedHeight}} \mathbin{\Vert} \text{collateralOutpoint}_i \mathbin{\Vert} \text{proTxHash}_i\right)$$

- Candidates are sorted in ascending order of $\text{Score}_i$, and the **top $N$** (`nQuorumSize` $\in \{5, 9, 11, 15\}$) members with unique BLS operator keys form the active quorum.
- **Per-Block Liveness Evaluation**: At every block height where rotation is active (**`>= 200`** Mainnet/Testnet, **`>= 800`** Regtest), `GetActiveQuorum` runs `BuildDeterministicQuorum(nHeight)` using the epoch seed at `seedHeight = ((nHeight / quorumEpochInterval) * quorumEpochInterval) - 1`, preserving stable epoch quorum identity while immediately rotating out any Masternode whose collateral is spent or that becomes PoSe-banned / revoked in `evodb`.

---

## 9. Offline Coordinator Fallback Rotation (`GetAdamFallbackCoordinatorForSlot`)

To prevent chain stalls in `Version 12` (`UPGRADE_MODELD`, Blocks $\ge 200$) whenever the primary elected Masternode Coordinator goes offline:

### A. Primary Coordinator Exclusivity Window ($t < 45\text{s}$)
For the first **45 seconds** elapsed since the parent block's timestamp (`nBlockTimeDiff < ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45`):
* Both `CheckAdamBlockConsensus` (`src/validation_adam.cpp`) and block assembly (`src/miner.cpp`) strictly enforce that **only** the primary `expectedCoordinator` elected by `SelectAdamNodes` (`"ADAM_MN_COORD_V6"`) may sign `vAdamVRFProof` and `vAdamCoordinatorSig`. Early fallback rotation at $t < 45\text{s}$ fails Coordinator signature verification and is rejected (`bad-adam-coord-sig`).

### B. PoBLS XOR-Ranked Fallback Rotation ($t \ge 45\text{s}$)
Once `nBlockTimeDiff >= 45` seconds, coordinator authority rotates in **30-second slots** (`FALLBACK_COORDINATOR_SLOT_SECS = 30`) across fallback candidates gathered by `GetAdamFallbackCoordinatorCandidates` and ranked by `GetAdamFallbackCoordinatorForSlot` (`src/adam/adam_election.cpp`):
1. **Active MN Candidate Pool**: When `>= 2` Active Masternodes exist (`mnKeys.size() >= 2`), `GetAdamFallbackCoordinatorCandidates` draws **exclusively over remaining Active Masternodes** (excluding `primaryCoordinator`). Only when `< 2` Active MNs exist does it fall back to `vFallbackMiners` (non-MN committee miners).
2. **VRF Maturity & XOR Distance Ranking**: `RankValidatorsByPoBLSDistance` orders candidates by VRF maturity first (`ADAM_VRF_KEY_MATURITY = 100` blocks via `maturedKeys`) and then in ascending order of their PoBLS XOR distance $D_i = |T_i \oplus T_{\text{target}}|$ where $T_i = \text{Hash}(\text{Seed}_H \mathbin{\Vert} \text{CandidateKey}_i \mathbin{\Vert} nHeight)$ and $T_{\text{target}} = \text{Hash}(\text{Seed}_H \mathbin{\Vert} nHeight)$.
3. **30-Second Rotation & 5-Second Boundary Grace**: For slot `nRawSlot = (nBlockTimeDiff - 45) / 30` (with `nSlotOffset = (nBlockTimeDiff - 45) % 30`), the active fallback Coordinator is selected modulo the ranked list (`activeFallback`), and validation accepts `expectedCoordinator`, `activeFallback`, or—during the 5-second slot-boundary grace window (`nRawSlot > 0 && nSlotOffset < 5`)—the immediately preceding slot's `prevFallback` to tolerate P2P propagation jitter across 30-second boundaries.
4. **Committee Layout Preserved**: `vAdamMiners` always retains its exact `10`-seat non-MN miner layout (`ADAM_MODELD_MINERS_COUNT = 10`, `vAdamSolutions.size() == 10`); the fallback MN Coordinator signs `vAdamVRFProof` and `vAdamCoordinatorSig` directly without altering `vAdamMiners`.

---

## 10. Consensus Finality, Fork Resolution & Release Evolution

### A. Deterministic Equal-Work Fork Tie-Breaker (`CBlockIndexWorkComparator`)
In a 30-second cooperative PoW/PoS hybrid chain, network partitions or simultaneous fallback rotations can occasionally produce competing blocks at the same height with identical cumulative chain work (`nChainWork`). `CBlockIndexWorkComparator` (`src/chain.h`) deterministically prefers the block index with the numerically smaller block hash (`pa->GetBlockHash() < pb->GetBlockHash()`) when `pa->nChainWork == pb->nChainWork` before falling back to `nSequenceId`, ensuring `< 1s` convergence across healed partitions.

### B. LLMQ Anti-Equivocation Guard & Multi-Hop Gossip Relay
* **Per-Parent Slot-Aligned Anti-Equivocation (`llmq::AllowQuorumSignature` / `ComputeQuorumProposalSlot` / `mapSignedProposalByPrev`)**: In `src/llmq.cpp`, each LLMQ quorum member tracks `mapSignedProposalByPrev[prevHash]` together with the candidate block's deterministic fallback slot (`ComputeQuorumProposalSlot(prevTime, proposalTime)`). Once a quorum member signs a valid `PROPOSEBLOCK` for a given `prevHash`, it blocks rival-block equivocation within the same slot via **`QUORUM_EQUIVOCATION_GUARD_SECS = 25`** (strictly shorter than the `30s` PoBLS fallback rotation slice) and enforces **`QUORUM_MIN_SLOT_SETTLE_SECS = 15`** minimum local settle time before transitioning to a strictly higher proposal slot (`nProposalSlot > prev.nSlot`, with `QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90` for unmined locks), while rejecting same-slot / same-coordinator rival-block equivocation (`mapCoordProposals`) and blocking switching once a prior proposal enters `mapBlockIndex` or reaches threshold signature shares (`rejectedBlocks`). This ensures two competing blocks cannot both collect a BFT quorum certificate (`vQuorumSig`: **`4-of-5` up to `11-of-15`** via `floor(2N/3)+1`).
* **Multi-Hop Gossip Relay (`setSeenProposedBlocks`, `mapQuorumBlockSigs`)**: `PROPOSEBLOCK` (`qblockprop`) and `QUORUMSIGSHARE` (`qsigshare`) P2P messages are deduplicated and relayed across all connected peers, ensuring quorum members and proposers receive proposals and signature shares across multi-hop Sentry relay topologies.
* **100% On-Chain Fallback in `ElectQuorumMembers`**: When verified on-chain Active Masternodes (`evodb` KTDIP3 non-banned MNs) are fewer than `5`, `ElectQuorumMembers` preserves all verified real Active Masternodes (`1..4`) and fills only remaining slots up to `5` from `GetAdamMinerPool(nHeight - 1, pView)` (`LLMQ_FALLBACK_COIN_LOCK_CAP = 2` Coin-Locks, then Bootstrap/Free Entry) without touching in-memory P2P `mnodeman` state.

### C. KTDIP3 On-Chain State (`evodb`) & Standard `OP_RETURN` Policy
* **Deterministic Masternode State & Relay Policy**: Legacy on-chain Masternode heartbeat pings (`mnpingstate_v3`) and `1000x` custom `OP_RETURN` fee multipliers were removed in `v2.0.0.1` (`71001`). Masternode identity/liveness operates exclusively on-chain via KTDIP3 (`ProRegTx`, `ProUpServTx`, `ProUpRegTx`, `ProUpRevTx` `v2`/`v3` in `evodb`), `CAdamBlsPinCache` persists validator/LLMQ BLS key pinning under `"adampinstate_v4"` alongside `"adamregcache_v5"`, and `GetMinRelayFee` enforces standard Bitcoin `MAX_OP_RETURN_RELAY = 83` byte relay limits with an exemption solely for `dip3::IsProTxPayloadScript` (`<= 2048 B`, `MAX_PROTX_PAYLOAD_SCRIPT_SIZE = 2048` in `src/evo/deterministicmns.h`, `"KTDIP3"` prefix).

### D. Lock-Free Chain Tip Access (`CChain::AtomicTip()`)
* `CChain` (`src/chain.h` / `src/chain.cpp`) maintains an atomic pointer `std::atomic<CBlockIndex*> pAtomicTip` updated inside `CChain::SetTip()`. `GetChainTip()` (`src/main.cpp`) reads `chainActive.AtomicTip()` without acquiring `cs_main`, eliminating lock contention across P2P processing, RPC queries, and mining/staking threads.

### E. Decentralized Cooperative PoS Co-Signing & Single-Dispatcher Solver
* **Decentralized `POSCOORDREQ` / `POSCOORDSIG` Unified Auction & Best-Kernel Scan**: `CWallet::CreateCoinStake` (`STAKE_SCAN_BATCH_SIZE = 256`, top `4` via `IsBetterPoSKernelScore`) pairs with `ThreadPoSCoordAuction` (`800ms` default window `-poscoordauctionms`, `2000ms` max, `MAX_CANDIDATES = 64`), competing both local and P2P `POSCOORDREQ` stakers (`32/15s` peer and `64/15s` `/16` rate limits) verified via `VerifyPoSCoordRequestAuth` and `TestBlockValidity` before `AcquireCoordinatorProposalSlot` and `POSCOORDSIG` broadcast. *(Speculative `mapFutureBlocks` queueing was pruned in `v2.0.0.1` / `71001` in favor of direct `MAX_FUTURE_BLOCK_TIME` checks.)*
* **Single-Dispatcher Strided Solver & Deterministic `DeriveBLSFromCKey`**: Coordinates multi-core `BitcoinMiner` puzzle hashing without duplicate nonce work, unifies deterministic `DeriveBLSFromCKey` and shared `CMinerRegistrationSlotGuard` across `AutoRegisterMiner` and `registerminer`, cleanly joins `TryAssembleCoordinatorBlockAsync` across shutdown, and supports Version 12 3-permutation compound puzzles (`<a1>+<a2>+<a3>+<minerIdx>`) in `ccminer`.

### F–J. Historical Pre-`v2.3.1.0` Protocol Evolution *(Legacy Intermediate `UpgradeIndex` Flags Consolidated in `v2.3.1.0`)*
* **`v1.4.5.9` – `v1.6.0.0` (`PROTOCOL_VERSION = 70984`, Historical):** Removed centralized Spork code (`spork.*`, `sporkdb.*`), fixed `consensus.strTreasuryPubKey`, introduced `ComputeQuorumProposalSlot` / `25s` guard / `15s` settle anti-equivocation, `ADAM_VRF_KEY_MATURITY = 100`, `nProUpRegCooldownBlocks = 100`, `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` registration pinning, `bad-cs-in-pow`, `R35-1` `5s` primary omission veto, `ADAMSOL` `VERACK` sync (`32`), and `60s` stall rebroadcast *(tracked historically under removed intermediate enum flags `UPGRADE_DIP3`, `UPGRADE_ADAM`, `UPGRADE_ADAM_V2`, `UPGRADE_POMBL`, `UPGRADE_FAIRNESS`, `UPGRADE_POS`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, and `UPGRADE_HARDENING_V1..V4`)*.
* **`v2.1.0.0` (`PROTOCOL_VERSION = 71002`, Historical):** Activated native SegWit & witness-only Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `MAX_BLOCK_WEIGHT = 8000000`, `wtxid` compact blocks), removed legacy DKG symbols (`RunDKG` $\to$ `BuildDeterministicQuorum`), and compacted `vQuorumSig` to 99-byte O(1) `FORMAT_COMPACT_AGG_BLS = 0x02` *(formerly `UPGRADE_SEGWIT`)*.
* **`v2.1.1.0` (`PROTOCOL_VERSION = 71003`–`71004`, Historical):** Introduced hash-committed lag-1 99B `"KTLQ"` LLMQ quorum receipts in `txPayee`, signer-only LLMQ payout with `0` LLMQ PoSe penalty, late `H-1` share relay, disjoint BLS merge (`BuildBestPrevBlockQuorumSignature`), and `>= 5s` `"KTLQ"` omission veto (`>= 90s` gap bypass) *(formerly `UPGRADE_LLMQ_RECEIPT`)*.
* **`v2.1.2.0`–`v2.1.3.1` (`PROTOCOL_VERSION = 71006`, Historical):** Introduced zero-UTXO `OP_RETURN <"KTBRN">` protocol burns, intra-block Model D output coalescing, stateless `240`-block epoch base treasury (`GetEpochBaseTreasuryPayout`), and adaptive registration PoW (`adamregcache_v4`) *(formerly `UPGRADE_UTXO_HYGIENE` and `UPGRADE_ADAPTIVE_POW`)*.
* **`v2.2.x` (`PROTOCOL_VERSION = 71007`, Historical):** Introduced the KTIP-0015 deterministic accrued reward ledger (`rewarddb`) *(formerly `UPGRADE_REWARD_LEDGER`)*.

### K. `v2.3.1.0` Consolidation, KTIP-0015 `rewarddb`, & KTIP-0016 Strict 3-Tier Role Separation *(Milestone Baseline, `PROTOCOL_VERSION = 71009`)*
* **15-to-3 `Consensus::UpgradeIndex` Consolidation (`src/consensus/params.h` / `upgrades.cpp`)**: All 15 intermediate upgrade indices were consolidated into **`BASE_NETWORK`** (`0`, permanent Block-1 rules: SegWit/Taproot, UTXO Hygiene, Adaptive Registration PoW, KTDIP3, and `rewarddb`), **`UPGRADE_MODELD`** (`200` on Mainnet, Testnet, and Regtest: unified `v12` Hybrid Transition Epoch with lag-1 `"KTLQ"` enforced at `202+` Mainnet / `201+` Testnet & Regtest), and **`UPGRADE_TESTDUMMY`** (`-1`). Legacy **Version 11 Fallback Mode** was permanently removed; genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` remain strictly unchanged.
* **KTIP-0016 Strict 3-Tier Role Separation (`0 -> 250 -> 4,200 KRISTA`)**:
  - **Masternodes (`4,200 KRISTA`)** are strictly excluded from `vAdamMiners` (`SelectAdamNodes`) and exclusively handle `5 -> 9 -> 11 -> 15` BFT LLMQ signing (up to `35%`, with `35% * max(1, M) / 25` ramp-in when `M < 25`), Passive MN (`10%`), and uniform MN PoBLS Coordinator selection (`"ADAM_MN_COORD_V6"` over matured Active MNs, `45s` fallback over remaining Active MNs when `>= 2` MNs exist, `3%` PoS Coordinator share).
  - **Coin-Lock (`250 KRISTA`, `100+` conf inputs, max `1` tx/block, `1` output/tx)** holds **`5` seats** (`17.5%`) and **Free Entry (`0 KRISTA`, adaptive `15–19` bit Mainnet, `20`-block challenge, `240`-block lease, cap 150)** holds **`5` seats** (`17.5%`) in the **`10`-seat** committee with bidirectional spillover, `nAdamThresholdModelD = 5` (`3` Testnet) relaxing `5 -> 3` after `120s`, and `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` during `< 5` MN LLMQ bootstrap.
  - **`10 KRISTA PoW-Lock` Removed**: Non-zero `MatchPoWLockRegistration` outputs are rejected unconditionally with `"bad-txns-powlock-deprecated"`.
* **KTIP-0016 `45/35/20` Economics, KTIP-0015 `rewarddb`, & PoSe Refinement**: Period 0 pays `17.00 KRISTA` Gross / `15.81 KRISTA` Net after `7%` stateless `240`-block epoch Base Treasury (`-2.15%` every `259,200` blocks), accruing Passive MN (`10%`), Signer-Only LLMQ (up to `35%`), Miner Committee (`35%+` = `0.55335` base/seat), PoS Coordinator (`3%`), and `50%` Unclaimed Treasury in `rewarddb` (`4.20 KRISTA` Period 0 threshold = `max(0.01, GetBlockValue * 21 / 85)`, `2,880`-block inactivity flush `>= 0.0001 KRISTA`, `259,200`-block dust burn prune into `OP_RETURN <"KTBRN">`, max `16` flushes/block, 1-block-lag FIFO). On-chain PoSe awards `-5` recovery to verified `"KTLQ"` signers & active signing Coordinator, penalizes `+5` ONLY on missed primary Coordinator replacement, applies `0` penalty to LLMQ non-signers, and enforces `nPoseReviveCooldownBlocks = 120` (`12` Testnet/Regtest).

### L. `v2.4.0.0` Release — KTIP-0013 Shared Masternodes, Best-Kernel PoS Auction & `71011` *(Historical Baseline)*
* **Protocol Upgrade (`PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`, `SHMN_OFFER_PROTO_VERSION = 71011`)**: Ships **KTIP-0013 Rev 3 Trustless Shared Masternodes** (`OP_CTV`, `MuSig2`, BIP-371/373 PSBT, `CProRegTx`/`CProUpRegTx` `v3` `1..5` payees with `MAX_PROTX_PAYLOAD_SCRIPT_SIZE = 2048`, **Instant N-of-N Coop Exit** `COOP_EXIT_SEQUENCE = 0xfffffffd`, and P2P **`shmnoffer`** open-offer pool), upgrades PoS coordination to **Best-Kernel UTXO Scan + Unified Coordinator PoS Auction** (`ThreadPoSCoordAuction`, `-poscoordauctionms = 800` ms default, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2,500` ms, `POSCOORDREQ` `32/15s` & `64/15s`), and advances reorg-safe registration cache to **`"adamregcache_v5"`**.
* **Preserved Core Mechanisms**: `17`-algorithm `3`-permutation ADAM puzzles (`4,080` V12 permutations), `PoS + live self-renewing PoL (1x–3x)` staking kernel, `45s -> 60s -> 120s` PoBLS coordinator/fallback/relaxation timers, `2/3` BFT LLMQ quorums, BIP-141/143/144/341 SegWit/Taproot, BIP-324 v2 transport, MESCAL smart contracts, and Sentry relay topology remain intact.

### M. `v2.4.1.0` & `v2.5.0.0` Release — Emergency Liveness, LLMQ Turnover Fallback, Modernization & Audit Waves 1–3 (`PROTOCOL_VERSION = 71012`) *(Historical Baseline)*
* **Emergency Stall Liveness (`v2.4.1.0`, `nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` Testnet & Regtest, `71012`):** Extends `GetAdamEffectiveThreshold` past `300s` (`300–359s -> 2`, `360–419s -> 1`, `>= 420s -> 0`) while retaining PoBLS Coordinator VRF/BLS auth and 2/3 BFT LLMQ finality; fixes KTIP-0016 hot/cold `gen=1` auto-registration and `zerocoin_pow` pre-expiry renewal (`nZeroRenewWindow = 24`).
* **Dalga 3 LLMQ Mid-Epoch Turnover Fallback (`nAdamQuorumResilienceHeight = 16600` Mainnet / `1` Testnet & Regtest):** Deterministically excludes PoSe-banned MNs and enables height-gated LLMQ mid-epoch turnover fallback (`src/llmq.cpp`).
* **Modernization Faz 1–5.3B, Security Waves 1A–3C & `rewarddb` Crash Recovery (`v2.5.0.0`):** Removes OpenSSL completely (`GetStrongRandBytes` CSPRNG), adds `-asmap`/BIP-155/339/330 Erlay/BIP-352 Silent Payments/RBF-TRUC-1P1C/SQLite3/BIP-380/HWI `--stdin`/AssumeUTXO, hardens `CheckProofOfStake` pre-disk flags & `DisconnectBlocks` bounds, and unwinds unindexed crash-ahead `rewarddb` tips cleanly at startup (`make -C src check-security` + `505` Boost + `27` Qt6 + `21` fuzz targets).

### N. `v2.6.0.0` Release (`develop`, `HEAD = bfe02fba2`) — KTIP-0013 P2P Marketplace (`71013`) & Non-Consensus Wallet Reliability *(Current Active Baseline)*
* **Protocol Upgrade (`PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`):** Extends KTIP-0013 Shared Masternodes (`src/evo/sharedmn.*`, `src/evo/sharedmnoffer.*`, `src/rpc/sharedmn.cpp`) with P2P join requests (`shmnjoin`, `MSG_SHMN_JOIN = 22`) and offer cancellations (`shmnocancel`, `MSG_SHMN_OFFER_CANCEL = 23`), atomic `<datadir>/sharedmn_offers.dat` (`KTSM` v1) persistence, per-peer 60s sliding-window DoS rate limits, 14 `sharedmn` RPC subcommands, and the Qt6 `SharedMNOffersWidget` marketplace. Zero consensus rule changes and zero chain reset.
* **Non-Consensus Wallet Reliability (`v2.6.0.0`):** `CWallet::SweepExpiredCoinLockRegistrations` automatically abandons expired, unconfirmed pure self-send `TX_ADAM_COINLOCK` registration transactions to keep UTXOs selectable and prevent stale registration locks; paired with explicit `"abandoned"` boolean reporting in `WalletTxToJSON` when `confirms == 0`, fee-only self-send visibility in `ListTransactions`, and `IsCoinLockStaggerTurn` staggering in `AutoRegisterMiner`.
* **Verification Baseline (`HEAD = bfe02fba2`):** `76` Boost C++ test suites / `509` test cases (`src/test/test_kristatech`), `2` Qt6 GUI test classes / `25` explicit `private Q_SLOTS` test methods (`URITests`: `13`, `SharedMNSessionTests`: `12`; `29` QTest checks including implicit `initTestCase`/`cleanupTestCase`), and `21` LibFuzzer targets (`src/test/fuzz_kristatech`).

