# MPA (Multi-Proof Algorithm) Consensus Specification

> **Release Alignment (`v2.6.0.0`, `develop` / `PROTOCOL_VERSION = 71013`):** This specification reflects the consolidated **3-epoch** upgrade architecture (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`), KTIP-0016 Model D (`45/35/20`) strict 3-tier role separation (`0 -> 250 -> 4,200 KRISTA`), `10`-seat ADAM committee (`5` Coin-Lock + `5` Free Entry), early-MN LLMQ ramp-in (`M < 25`), PoS `17%` Staker + `3%` Coordinator split, KTIP-0013 trustless shared masternodes (`OP_CTV`, `MuSig2`, `shmnoffer` `71011`, `shmnjoin`/`shmnocancel` `71013`), Best-Kernel PoS + Coordinator PoS Auction (`800 ms`, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2,500 ms`), removal of `10 KRISTA PoW-Lock`, height-gated emergency liveness (`Mainnet 12165`), Dalga 3 LLMQ turnover fallback (`Mainnet 16600`), Security Waves 1–3 / `CheckProofOfStake` flag alignment, and KTIP-0015 `rewarddb` accrued settlement + startup crash recovery (`PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`; genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` are strictly unchanged — zero chain reset).

## 1. Introduction and Background

The **Multi-Proof-Algorithm (MPA)** is a hybrid consensus mechanism implemented on top of the ADAM cooperative consensus framework. It combines Proof-of-Stake (PoS) with specialized cryptographic proof mechanisms to incentivize node operators, lock-up liquidity, and ensure secure block production.

MPA defines two co-existing staking proof types *(historically simplified in `v2.0.0.1` / `PROTOCOL_VERSION = 71001`, when voluntary `PoB` `6.0x` and `PoM` `1.25x` staking multipliers were retired)*:
1. **Proof of Stake (PoS - Baseline)**: Standard UTXO-based block production (`1.0x`) under Stake Min Depth v2 (`nStakeMinDepthV2` from `UPGRADE_MODELD`).
2. **Proof of Lock (PoL)**: Staking using output scripts containing `CLTV` or `CSV` timelocks, awarding extra mining weight for longer remaining lock durations (up to `3.0x`), including live lock-preserving self-renewal.

These weight metrics directly scale the difficulty targets during block validation, creating a multi-tiered consensus topology where resource commitment translates directly to consensus power.

---

## 2. Consensus Architecture & Parameters

Under `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`), `Consensus::UpgradeIndex` in `src/consensus/params.h` and `src/consensus/upgrades.cpp` is consolidated from 15 historical flags into **3 canonical upgrade epochs**:

1. **`Consensus::BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0`)**: Base network plus permanent Block-1 (`nHeight >= 1`) consensus rules: SegWit/Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` compact blocks), UTXO Hygiene (`OP_RETURN <"KTBRN">` zero-UTXO burn, `240`-block epoch base treasury on Mainnet), Adaptive Registration PoW (`HashX11KVS`, `15–19` bit Mainnet / `12–16` bit Testnet / `8–12` bit Regtest, `20`-block challenge freshness, `240`-block lease on Mainnet, cap 150), KTDIP3 Deterministic Masternodes (`protx`, `v3` multi-payee `1..5` payees $\ge 2000$ bps, BLS12-381), KTIP-0013 Trustless Shared Masternodes (`OP_CTV`, `MuSig2`, BIP-371/373 PSBT, Instant Coop Exit `COOP_EXIT_SEQUENCE = 0xfffffffd`, P2P `shmnoffer 71011`, `shmnjoin`/`shmnocancel 71013`), and KTIP-0015 Deterministic Accrued Reward Ledger (`rewarddb`).
2. **`Consensus::UPGRADE_MODELD` (`"ModelD"`, height `200` on Mainnet, Testnet, and Regtest)**: Unified Block-200 Hybrid Transition Epoch activating MPA PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2 (`15s` time slots), P2PKH block signatures, Stake Min Depth v2 (`600` confs Mainnet -> PoS live at `#602+` from Block 2 first coinbase; `30` Testnet; `2` Regtest), Best-Kernel PoS scanning (`STAKE_SCAN_BATCH_SIZE = 256`, `MAX_BEST_STAKE_CANDIDATES = 4`, `IsBetterPoSKernelScore`) & Unified Coordinator PoS Auction (`ThreadPoSCoordAuction`, `800 ms` default, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2,500 ms`), `10`-seat ADAM/PoMBL cooperative mining, PoBLS coordinator handover, and KTIP-0016 Model D (`45/35/20`) economics. Lag-1 `"KTLQ"` LLMQ quorum receipts activate at **`202+` on Mainnet** (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`) and **`201+` on Testnet/Regtest** (`UPGRADE_MODELD + 1`, `IsModelDActive(nHeight - 1)`).
3. **`Consensus::UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NO_ACTIVATION_HEIGHT = -1`)**: Standard test/upgrade harness placeholder.

> **Historical Evolution Note:** Former `UpgradeIndex` flags (`UPGRADE_POMBL`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, and `UPGRADE_HARDENING_V1..V4`) were removed as enum entries in `v2.3.1.0` and absorbed directly into `BASE_NETWORK` (Block `1+`) and `UPGRADE_MODELD` (Block `200+`).

### Core Parameters (`src/consensus/params.h` & `src/chainparams.cpp`)
* **`PROTOCOL_VERSION` / `MIN_PEER_PROTO_VERSION`**: `71013` / `71012` (`SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`; genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` unchanged).
* **`vUpgrades[Consensus::BASE_NETWORK].nActivationHeight`**: `ALWAYS_ACTIVE` (`0`); Block-1 rules apply at `nHeight >= 1`.
* **`vUpgrades[Consensus::UPGRADE_MODELD].nActivationHeight`**: `200` across **Mainnet**, **Testnet**, and **Regtest**. Below height `200`, the network operates under `BASE_NETWORK` PoW rules.
* **`nAdamQuorumEnforcementHeight` / `nTreasuryGovernanceStartHeight`**: `200` / `200` on Mainnet (`0` / `200` on Testnet; `0` / `100` on Regtest); `nTreasuryPayoutInterval = 240` blocks on Mainnet (`20` Testnet, `10` Regtest).
* **`nStakeMinDepthV2`**: `600` confirmations on Mainnet (PoS live at `#602+`), `30` on Testnet, `2` on Regtest (`HasStakeMinAgeOrDepth` switches from legacy `nStakeMinAge` at `UPGRADE_MODELD`).
* **`nTargetSpacing` / `nTimeSlotLength`**: Target block spacing is `30` seconds on Mainnet & Testnet (`10` seconds on Regtest); Time Protocol v2 enforces `15`-second timestamp slots (`FutureBlockTimeDrift = 14` seconds) under `UPGRADE_MODELD`.
* **`mBurnAddresses`**: Registered unspendable legacy burn addresses (`KTburn...` on Mainnet, `ktBurn...` on Testnet/Regtest) active from genesis, complemented at `nHeight >= 1` by provably unspendable zero-UTXO `OP_RETURN <"KTBRN">` protocol burns.

### Network Activation Heights
| Network | `BASE_NETWORK` | `UPGRADE_MODELD` (MPA `PoS/PoL`, `v12`, `ADAM/PoMBL`, `Model D`) | Lag-1 `"KTLQ"` Receipt (`IsModelDActive(nHeight - 1)`) | `nStakeMinDepthV2` | Enforced Block Version (`>= 200`) |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Mainnet** | `0` (`ALWAYS_ACTIVE`) | `200` | `201` (enforced `> nAdamQuorumEnforcementHeight = 200` at `202+` with `>= 5` MNs) | `600` confs (`#602+`) | Version `12` |
| **Testnet** | `0` (`ALWAYS_ACTIVE`) | `200` | `201` (with `>= 5` MNs) | `30` confs | Version `12` |
| **Regtest** | `0` (`ALWAYS_ACTIVE`) | `200` | `201` (with `>= 5` MNs) | `2` confs | Version `12` |

---

## 3. Mining Kernel Weight Calculations & Model D Settlement

The probability of staking the next block under the hybrid MPA system is governed by the kernel evaluation equation (`CStakeKernel::CheckKernelHash` in `src/kernel.cpp`):

$$\text{KernelHash} < \text{Target} \times \lfloor \text{Weight}_{\text{Total}} / 100 \rfloor$$

*(For `nHeight >= 2280`, `CheckKernelHash` clamps `Target * floor(Weight_Total / 100)` against `~UINT256_ZERO` to prevent 256-bit overflow.)*

For a given transaction output (UTXO), its staking $\text{Weight}_{\text{Total}}$ is computed by `CalculateMPAWeight()` in `src/kernel.cpp` (with PoL weighting gated by `NetworkUpgradeActive(nHeight, Consensus::UPGRADE_MODELD)`) using the priority order **1. PoL $\rightarrow$ 2. PoS** *(voluntary `PoB` and `PoM` multipliers were removed in `71001`)*, seeded permanently from `nHeight > 0` (`BASE_NETWORK`, historically introduced under former `UPGRADE_HARDENING_V3`) by a 256-bit `v2StakeModifier` (`CBlockIndex::GetStakeModifierV2` computed deterministically via `SetNewStakeModifier(prevoutId)` with branch-isolated fork handling):

### 3.1. Proof of Stake (PoS - Baseline)

$$W_{\text{PoS}} = \text{Amount}$$

### 3.2. Proof of Lock (PoL) — Live Self-Renewing
Applicable under `UPGRADE_MODELD` (`nHeight >= 200`) to transaction outputs locked using block-height absolute (`OP_CHECKLOCKTIMEVERIFY`) or relative (`OP_CHECKSEQUENCEVERIFY`) timelocks of remaining/sequence duration $L$ blocks up to $L_{\text{MAX}}$:

$$W_{\text{PoL}} = \text{Amount} \times \left(1 + \gamma \cdot \min\left(\frac{L}{L_{\text{MAX}}}, 1.0\right)\right)$$

* $\gamma$ is the lock multiplier parameter (default: `2.0`, giving up to a 3x weight bonus).
* $L_{\text{MAX}}$ is the maximum lock duration evaluated (default: `50,000` blocks).
* **Live Lock-Preserving Self-Renewal (permanently active in `BASE_NETWORK` / `CheckTxInputs`, historically introduced under former `UPGRADE_FAIRNESS`)**: Canonical block-height CLTV `TX_CLTV_TIMELOCK` outputs (`<lockTime> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <20B pubkeyHash> OP_EQUALVERIFY OP_CHECKSIG`, `0 < lockTime < 500,000,000`) are selectable by `CWallet::AvailableCoins(STAKEABLE_COINS)` and can stake live (`IsValidPoLSelfRenewal` in `src/kernel.cpp`) without waiting for unlock as long as the coinstake transaction spends strictly `1` input (`vin.size() == 1`), keeps `vout[0].IsEmpty()`, keeps `vout[1].scriptPubKey == prevout.scriptPubKey` (preserving the exact lock height and owner key hash, zero stake-splitting), and keeps `vout[1].nValue >= prevout.nValue` (100% of principal + newly minted staker rewards remain locked until lock expiry). Under KTIP-0016 Model D, the PoS staker retains **`17.00%`** of the `93%` net pool (`2.68770000 KRISTA`/block in Period 0) plus `100%` of transaction fees, while **`3.00%`** (`0.47430000 KRISTA`/block) accrues in `rewarddb` to the PoS signing Coordinator. Unexpired `TX_CLTV_TIMELOCK` UTXOs remain unspendable in regular non-coinstake transactions until block height reaches `lockTime`.

### 3.3. KTIP-0016 Model D (`45/35/20`) Economics, Protocol Burn & KTIP-0015 `rewarddb`
Voluntary personal Proof of Burn (PoB `6.0x`, `burncache_v3`, `"KTPOB"`) and Proof of Masternode (PoM `1.25x`) staking multipliers were retired in `v2.0.0.1` (`71001`). In `v2.3.1.0+` (active in `v2.6.0.0`, `71013`), **KTIP-0016** additionally deprecates and removes `10 KRISTA PoW-Lock` miner registrations (`bad-txns-powlock-deprecated`) and enforces strict **3-tier role separation (`0 -> 250 -> 4,200 KRISTA`)** over the **`45 / 35 / 20` Net Block Reward Split** (`src/masternode-payments.cpp`, `src/evo/rewardledger.cpp`):

* **Stateless Base Treasury (`7.00%` gross -> `240`-block epoch)**: From `nHeight > 1`, `7%` of gross block subsidy (`17.00 KRISTA` in Period 0, decaying `-2.15%` every `259,200` blocks; `2,880` blocks/day) is withheld per block and emitted deterministically once every `240` blocks on Mainnet (`20` Testnet, `10` Regtest), leaving **`93%` Net Pool = `15.81000000 KRISTA`/block** in Period 0.
* **Net Pool Distribution (`45 / 35 / 20`)**:

| Tier / Recipient | Net Pool Share | Period 0 / Block (`KRISTA`) | Period 0 / Day (`2,880` blks) | Settlement Mechanism |
| :--- | :--- | :--- | :--- | :--- |
| **Passive Masternode** (`4,200 KRISTA` KTDIP3) | `10.00%` | `1.58100000` | `4,553.28` | Accrued in `rewarddb` |
| **Signer-Only LLMQ Quorum** (`4,200 KRISTA` KTDIP3) | `35.00%` steady state for $M \ge 25$ (`35% / N` per `"KTLQ"` signer; $M < 25$ scales as $35\% \cdot \max(1, M)/25$ shifting unused share 1:1 to ADAM) | `5.53350000` | `15,936.48` | Accrued in `rewarddb` |
| **ADAM Miner Committee (`10` Non-MN Seats)** | `35.00%` (`17.5%` CL + `17.5%` Free; `0.55335000`/seat) | `5.53350000` | `15,936.48` | Accrued in `rewarddb` |
| **Block Producer — PoW** (`20%` + `100%` fees) | `20.00%` | `3.16200000` + fees | `9,106.56` + fees | Immediate `vout[0]` (folds matching flush) |
| **Block Producer — PoS Staker** (`17%` + `100%` fees) | `17.00%` | `2.68770000` + fees | — | Immediate coinstake output |
| **Block Producer — PoS Coordinator** (Matured MN) | `3.00%` | `0.47430000` | — | Accrued in `rewarddb` |

* **Unclaimed LLMQ / Miner Slots & Zero-UTXO Burn**: Any unpaid LLMQ or ADAM miner seat share is split **`50%` immediate zero-UTXO `OP_RETURN <"KTBRN">` Burn** (permanent supply deflation deducted from `GetExpectedBlockMintLimit` / `nMoneySupply`, granting **zero** personal staking weight) + **`50%` Accrued Treasury** (credited into `rewarddb`).
* **KTIP-0015 Deterministic Accrued Reward Ledger (`rewarddb`)**: Active from Block `1` (`BASE_NETWORK`). Defers small per-block Passive MN, Signer-Only LLMQ, ADAM Miner seat, PoS Coordinator, and unclaimed Treasury shares off-UTXO into LevelDB `rewarddb` until flushed at Period 0 threshold **`4.20000000 KRISTA`** (`max(0.01, GetBlockValue * 21 / 85)`), or **`2,880`-block (`24h`) inactivity flush** (`>= 0.0001 KRISTA`), or **`259,200`-block (`90d`) sub-dust `OP_RETURN <"KTBRN">` burn prune**, bounded to a maximum of **`16` flushes/block** in 1-block-lag FIFO order.

---

## 4. Long-Living Masternode Quorums (LLMQs) & PoBLS Coordination

To support secure leader election and signature aggregation, LLMQs use **BLS12-381** (`blst`) aggregated threshold signatures (`BuildCompactQuorumSignature` in `src/llmq.cpp` producing flat 99-byte `FORMAT_COMPACT_AGG_BLS = 0x02` certificates, or `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03` during fallback, verified via `CQuorumSignature::Verify` / `CQuorumSignature::AggregateBLSSignatures`) domain-separated via **`BLSDomain::LLMQ_BLOCK` (`"BLS_SIG_BLS12381G2_XMD:SHA-256_SSWU_RO_NUL_KRISTA_LLMQ_BLOCK_V1_"`)** and **`BLSDomain::LLMQ_TREASURY` (`"BLS_SIG_BLS12381G2_XMD:SHA-256_SSWU_RO_NUL_KRISTA_LLMQ_TREASURY_V1_"`)** with fail-closed `Aggregate` checks. Under unified **KTDIP3 (`BASE_NETWORK`, active from Block `1`)**, quorum members (`4,200 KRISTA` collateral) sign `blockHash` directly using their registered operator BLS key (`blsPubKeyOperator` in `evodb`, requiring empty `ecdsaSig`); non-MN bootstrap fallback members use deterministic `DeriveBLSFromCKey` keys authorized via `CBLSSignedData` (`secp256k1` strict DER + fork-aware `PinBLSPubKey`). During verification (`CQuorumSignature::Verify(msgHash, quorum, ...)`), after verifying member identities, signing keys and aggregated signatures (`CBLSPubKey::Aggregate`, `CBLSSignature::Aggregate`) are validated via a single pairing equation.

### Quorum Election, Size & Rotation
* **Dynamic Quorum Size & BFT Threshold (`GetTargetQuorumSize`, `llmq::GetQuorumThreshold`)**: Committee size $N$ and required BFT threshold (`llmq::GetQuorumThreshold(N) = floor(2N/3) + 1`) scale dynamically with verified on-chain active KTDIP3 Masternodes (`evodb`): **`5`** (`<25` MNs, **`4-of-5`**), **`9`** (`25–49` MNs, **`7-of-9`**), **`11`** (`50–99` MNs, **`8-of-11`**), or **`15`** (`>=100` MNs, **`11-of-15`**), protected by **`QUORUM_EQUIVOCATION_GUARD_SECS = 25`** and **`QUORUM_MIN_SLOT_SETTLE_SECS = 15`** slot-aligned view-change via `ComputeQuorumProposalSlot` (`AllowQuorumSignature` rejects same-coordinator/same-slot rival-block equivocation with no `12s` retry and blocks switching once a prior proposal enters `mapBlockIndex` or reaches threshold shares within `QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90`, tracking displaced hashes in `rejectedBlocks`).
* **Quorum Epoch Interval, Pre-Seed Snapshot & Per-Block Rotation**: In `src/llmq.cpp`, `ElectQuorumMembers` / `GetActiveQuorum` enable per-block rolling rotation (`fRotationActive`) at `nHeight >= 200` on Mainnet and Testnet (`nHeight >= 800` on Regtest), using `quorumEpochInterval = 100` on Mainnet and `10` on Testnet/Regtest (`seedHeight = (nHeight / quorumEpochInterval) * quorumEpochInterval - 1`). KTDIP3 candidates at `pindexPrev` are intersected with the pre-seed `evodb` snapshot at **`seedHeight - 1`** and scored deterministically by `seed`, `collateralOutpoint`, and `proTxHash`. Prior to `fRotationActive` (below height `800` on Regtest), `GetActiveQuorum` snaps `nTargetHeight` to `10`-block intervals (floored at `UPGRADE_MODELD` activation height `200`).
* **Active Masternode Filtering**: No hardcoded key ID filtering or local wallet restrictions are applied on any network (Mainnet, Testnet, or Regtest). The election dynamically draws from all active valid KTDIP3 Masternodes (`4,200 KRISTA` in `evodb`).
* **Deterministic Bootstrap Fallback (`< 5` Active MNs)**: If fewer than `5` active KTDIP3 Masternodes exist on-chain, `ElectQuorumMembers` strictly preserves all verified real Active Masternodes (`1..4`) in the quorum and deterministically fills only the remaining slots up to `5` from non-MN candidates in `GetAdamMinerPool(nHeight - 1)`: capped at **`LLMQ_FALLBACK_COIN_LOCK_CAP = 2`** Coin-Lock (`250 KRISTA`) miners first, then Bootstrap / Zero-Coin (`0 KRISTA` Free Entry) miners, then overflow Coin-Lock miners. On Regtest, `GetAdamMinerPool` includes **20 deterministic keys** (`GetAdamDeterministicPubKey(0..19)`) to facilitate automated testing.

### PoBLS Coordinator, PoSe Scoring & Quorum Threshold Validation
* **PoBLS Coordinator Handover (`45s -> 60s -> 120s`)**: Under `SelectAdamNodes` (`src/adam/adam_election.cpp`), when active Masternodes exist, the Primary Coordinator is chosen uniformly over matured Active MNs via `SHA256D(adamSeed || "ADAM_MN_COORD_V6")`. If the primary misses its block slot, `GetAdamFallbackCoordinatorCandidates` ranks all other Active MNs (when `>= 2` MNs exist) by PoBLS XOR metric distance starting at **`45s`** (`FALLBACK_COORDINATOR_TIMEOUT_SECS`), advancing through **`30s`** fallback slots (`FALLBACK_COORDINATOR_SLOT_SECS`). At **`60s`** (`COMMITTEE_FALLBACK_TIMEOUT_SECS`), unlocked same-track standby ADAM miners substitute into silent miner seats; at **`120s`** (`THRESHOLD_RELAXATION_TIMEOUT_SECS`), the ADAM miner committee puzzle threshold relaxes by `1` every `60s` down to `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`.
* **Deterministic On-Chain PoSe Scoring (`src/evo/deterministicmns.cpp`)**: Verified `"KTLQ"` LLMQ receipt signers and the active signing Coordinator each recover **`-5`** PoSe penalty; a **`+5`** penalty applies **only** to a missed primary Coordinator replaced on-chain, while LLMQ non-signers incur **`0`** penalty (`nPoseReviveCooldownBlocks = 120` on Mainnet, `12` on Testnet/Regtest).
* **Signature & Lag-1 `"KTLQ"` Receipt Validation**:
  - **Prior to `UPGRADE_MODELD` (`!NetworkUpgradeActive(nHeight, Consensus::UPGRADE_MODELD)`)**: The quorum verification threshold is **0 signatures** (pre-Model D PoW phase).
  - **Once `UPGRADE_MODELD` is Active (`nHeight >= 200` on Mainnet, Testnet, and Regtest)**: Block headers carry version `12` and `vQuorumSig`, and both block generation (`miner.cpp`) and consensus verification (`llmq.cpp` / `validation_adam.cpp`) enforce `llmq::GetQuorumThreshold(quorum.members.size())` — a strict **`floor(2N/3) + 1` BFT supermajority** (**`4-of-5`**, **`7-of-9`**, **`8-of-11`**, or **`11-of-15`**; enforced unconditionally on Mainnet once `nHeight > nAdamQuorumEnforcementHeight = 200`).
  - **Lag-1 `"KTLQ"` Receipt (`UPGRADE_MODELD + 1`)**: Auto-activates at height **`201`** via `IsModelDActive(nHeight - 1)` (`IsLlmqReceiptRequired` in `src/masternode-payments.cpp`, requiring `>= 5` valid KTDIP3 MNs and `nPrevHeight > nAdamQuorumEnforcementHeight` on non-Regtest networks), embedding the previous block's verified compact quorum signature (`vout` zero-value `OP_RETURN <"KTLQ" || qsig>`) to drive Signer-Only `35%` LLMQ payouts and PoSe scoring.

> [!NOTE]
> **ADAM Miner Committee vs. LLMQ Threshold Distinction (`v2.6.0.0` / KTIP-0016):**
> Do not confuse the **ADAM Cooperative Miner Committee Threshold** (`5` out of `10` non-MN puzzle solutions in `vAdamSolutions` on Mainnet/Regtest; `3` on Testnet) with the **LLMQ Signature Verification Threshold** (`floor(2N/3) + 1` BFT supermajority of `4,200 KRISTA` KTDIP3 Masternodes for `vQuorumSig` and `"KTLQ"` receipts):
> * **ADAM Miner Committee & Threshold**: Under KTIP-0016 strict 3-tier role separation, `SelectAdamNodes` **strictly excludes `masternodeKeys` from `minerPool`**. `GetAdamMinersCount` elects **`ADAM_MODELD_MINERS_COUNT = 10` miner seats** — **`5` Coin-Lock (`250 KRISTA`, `ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`) + `5` Free Entry (`0 KRISTA` adaptive `HashX11KVS`, `ADAM_MODELD_FREE_TRACK_QUOTA = 5`)**, with bidirectional spillover up to `10` seats (`17` algorithms / `3`-permutation ADAM puzzles). `GetAdamEffectiveThreshold` enforces **`nAdamThresholdModelD = 5`** valid solutions in `vAdamSolutions` on Mainnet and Regtest (**`3`** on Testnet), relaxing by `1` every `60s` for $t \ge 120\text{s}$ down to **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`**.
> * **LLMQ Threshold**: Enforces that at least `4-of-5`, `7-of-9`, `8-of-11`, or `11-of-15` active LLMQ members (`floor(2N/3) + 1`) sign the block hash using their BLS12-381 keys (`vQuorumSig` and lag-1 `"KTLQ"` receipts). Masternodes participate solely in LLMQ signing, Passive MN selection, and PoBLS Coordination.

---

## 5. Consensus Enforcements & Validation Rules

Across `src/main.cpp` (`CheckBlock`, `ContextualCheckBlockHeader`, `CheckTxInputs`, `ConnectBlock`, `AcceptToMemoryPool`), `src/validation_adam.cpp`, `src/consensus/tx_verify.cpp`, and `src/masternode-payments.cpp`, nodes enforce the following consensus rules under `BASE_NETWORK` (`nHeight >= 1`) and `UPGRADE_MODELD` (`nHeight >= 200` on Mainnet, Testnet, and Regtest):

1. **Block Version Enforcement (`UPGRADE_MODELD`)**: For `nHeight >= 200`, block headers must have `nVersion == 12` (`ContextualCheckBlockHeader` and `CheckAdamBlockLlmqRules` reject any other version with `bad-version`; `BASE_NETWORK` enforces `nVersion >= 3` from `nHeight >= 1`).
2. **Burn Output Integrity & Zero-UTXO Protocol Burn**: Transaction inputs spending from a registered burn address (`mBurnAddresses`) are strictly rejected at the mempool layer (`AcceptToMemoryPool`: `bad-txns-invalid-outputs`) and block connection layer (`ConnectBlock`: `bad-txns-spend-burn-address`), while automatic protocol burns use provably unspendable zero-UTXO `OP_RETURN <"KTBRN">` outputs (`BASE_NETWORK`, `nHeight >= 1`).
3. **Deprecated `10 KRISTA` PoW-Lock Rejection**: Non-zero `MatchPoWLockRegistration` outputs are unconditionally rejected with **`bad-txns-powlock-deprecated`** across `CheckTransaction`, `AcceptToMemoryPool`, `CheckBlock`, and `ConnectBlock` (`MatchPoWLockRegistration` is retained solely for `0 KRISTA` Free Entry adaptive `HashX11KVS` registrations).
4. **Locktime Script Enforcement (`BIP65` CLTV & PoL)**: Locked transaction outputs (`CLTV`/`CSV`) used for PoL cannot be spent in standard transactions until their specified lock height/timestamp has passed; only canonical single-input live PoL self-renewal (`IsValidPoLSelfRenewal`) is exempted in `CheckTxInputs`.
5. **Quorum Vote, Lag-1 `"KTLQ"` & `rewarddb` Settlement Validation**: Block header `vQuorumSig` is validated against the active LLMQ (`4-of-5..11-of-15`), `10`-seat ADAM puzzle solutions and PoBLS coordinator VRF/signature proofs are validated, and `IsBlockPayeeValid` / `ComputeBlockRewardLedgerAccounting` enforce `7%` `240`-block epoch base treasury, lag-1 `"KTLQ"` receipts (`202+` Mainnet / `201+` TN-RT via `IsModelDActive(nHeight - 1)`), `OP_RETURN <"KTBRN">` burns, and KTIP-0015 `rewarddb` flushes (max `16` flushes/block).
6. **PoW CoinStake Ban (`BASE_NETWORK`)**: Under permanent `CheckBlock` rules in `src/main.cpp` (historically introduced under former `UPGRADE_HARDENING_V4`), any `IsCoinStake()` transaction included inside a PoW block (`!block.IsProofOfStake()`) is strictly rejected with **`bad-cs-in-pow`**, and `fAllowCoinStake` strictly gates `CheckTxInputs` so coinstake input/output exemptions apply solely to validated PoS blocks.

---

## 6. Testing and Verification

The MPA, Model D, and `rewarddb` consensus rules are verified by unit and functional test suites:

### 6.1. Unit Tests (`test_kristatech --run_test=mpa_tests`)
The C++ unit tests in `src/test/mpa_tests.cpp` verify:
* Baseline PoS (`1.0x`) and `CLTV`/`CSV` Proof of Lock (`PoL`, up to `3.0x`) weight calculations (`mpa_weight_pos_test`, `mpa_weight_decay_and_decay_limit_test`, `mpa_weight_pol_and_pob_integration_test`) and live lock-preserving PoL self-renewal (`pol_self_renewal_coinstake_test`).
* KTIP-0016 Model D (`45/35/20`) splits with `10`-seat (`5` Coin-Lock + `5` Free Entry) ADAM committee payouts, PoS `17%` Staker + `3%` Coordinator split, and unconditional `bad-txns-powlock-deprecated` rejection of `10 KRISTA` PoW-Lock outputs (`modeld_adam_validator_split_and_tier_payout_test`, `pos_coordinator_share_and_fees_test`).
* Lag-1 `"KTLQ"` signer-only payouts, `4-of-5..11-of-15` BFT thresholds, anti-equivocation slot guards, and deterministic PoSe `-5`/`+5`/`0` scoring (`llmq_signer_only_payout_and_pose_test`, `hardening_v4_quorum_threshold_equivocation_and_standby_pose_test`, `llmq_quorum_anti_equivocation_guard_test`, `llmq_livelock_recovery_and_slot_sync_test`).
* Zero-UTXO `OP_RETURN <"KTBRN">` burn, `240`-block (Regtest `10`-block) epoch base treasury, and KTIP-0015 `rewarddb` ledger accounting (`utxo_hygiene_burn_coalesce_epoch_treasury_test`).

### 6.2. Functional Tests (`consensus_pombl.py`)
The Python functional test suite `test/functional/consensus_pombl.py` verifies `UPGRADE_MODELD` activation at height `200` on a local Regtest network:
* Mines blocks up to the height `200` activation boundary.
* Confirms block version `< 12` rejection (`bad-version`) at height `200`.
* Confirms block version `12` acceptance at height `200`.
* Verifies that sending funds to the Regtest burn address (`ktBurn42LtQP2pJ2fS5X2kpRx4Sd86kNgx4`) is accepted.
* Asserts that attempts to spend from a burn address are blocked and rejected by consensus.
