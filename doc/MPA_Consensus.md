# MPA (Multi-Proof Algorithm) Consensus Specification

## 1. Introduction and Background

The **Multi-Proof-Algorithm (MPA)** is a hybrid consensus mechanism implemented on top of the ADAM cooperative consensus framework. It combines Proof-of-Stake (PoS) with specialized cryptographic proof mechanisms to incentivize node operators, lock-up liquidity, and ensure secure block production.

MPA introduces four co-existing staking proof types:
1. **Proof of Stake (PoS - Baseline)**: Standard coin age-based block production.
2. **Proof of Lock (PoL)**: Staking using output scripts containing CLTV or CSV timelocks, awarding extra mining weight for longer lock durations.
3. **Proof of Burn (PoB)**: Burning coins to a designated unspendable address, providing a mining weight multiplier that decays linearly over time.
4. **Proof of Masternode (PoM)**: Allocating mining weight based on active Masternode collateral and its continuous uptime.

These weight metrics directly scale the difficulty targets during block validation, creating a multi-tiered consensus topology where resource commitment translates directly to consensus power.

---

## 2. Consensus Architecture & Parameters

MPA is activated via the `Consensus::UPGRADE_POMBL` network upgrade (`vUpgrades[Consensus::UPGRADE_POMBL].nActivationHeight`). Its core configuration resides in `src/consensus/params.h` and is defined per network in `src/chainparams.cpp`.

### Core Parameters
* **`vUpgrades[Consensus::UPGRADE_POMBL].nActivationHeight`**: The block height at which MPA consensus rules activate (`PoMBL` stands for **Proof of Masternode, Burn and Lock**). Below this height, the network operates under legacy or Version 11 ADAM rules.
* **`nTargetSpacing`**: Spacing target for block production (`30` seconds on Mainnet and Testnet, `10` seconds on Regtest).
* **`mBurnAddresses`**: A map containing registered unspendable burn addresses and their active starting heights.

### Network Activation Heights
| Network | `UPGRADE_POMBL` Activation Height | Enforced Block Version |
| :--- | :--- | :--- |
| **Mainnet** | 200 | Version 12 |
| **Testnet** | 200 | Version 12 |
| **Regtest** | 300 | Version 12 |

---

## 3. Mining Kernel Weight Calculations

The probability of mining the next block under the hybrid MPA system is governed by the kernel evaluation equation (`CStakeKernel::CheckKernelHash` in `src/kernel.cpp`):

$$\text{KernelHash} < \text{Target} \times \lfloor \text{Weight}_{\text{Total}} / 100 \rfloor$$

For a given transaction output (UTXO) or Masternode collateral, its mining $\text{Weight}_{\text{Total}}$ is calculated in `CalculateMPAWeight()` in `src/kernel.cpp` using the exclusive priority order **1. PoM $\rightarrow$ 2. PoL $\rightarrow$ 3. PoB $\rightarrow$ 4. PoS**, seeded under `UPGRADE_HARDENING_V3` (`Height 1`) by a 256-bit `v2StakeModifier` (`CBlockIndex::GetStakeModifierV2` computed deterministically via `SetNewStakeModifier(prevoutId)` with branch-isolated fork handling):

### 3.1. Proof of Stake (PoS - Baseline)

$$W_{\text{PoS}} = \text{Amount}$$

### 3.2. Proof of Lock (PoL) — Live Self-Renewing (`UPGRADE_FAIRNESS`)
Applicable to transaction outputs locked using block-height absolute (`OP_CHECKLOCKTIMEVERIFY`) or relative (`OP_CHECKSEQUENCEVERIFY`) timelocks of remaining/sequence duration $L$ blocks up to $L_{\text{MAX}}$:

$$W_{\text{PoL}} = \text{Amount} \times \left(1 + \gamma \cdot \min\left(\frac{L}{L_{\text{MAX}}}, 1.0\right)\right)$$

* $\gamma$ is the lock multiplier parameter (default: `2.0`, giving up to a 3x weight bonus).
* $L_{\text{MAX}}$ is the maximum lock duration evaluated (default: `50,000` blocks).
* **Live Lock-Preserving Self-Renewal (`UPGRADE_FAIRNESS`, Height 1)**: Canonical block-height CLTV `TX_CLTV_TIMELOCK` outputs (`<lockTime> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <20B pubkeyHash> OP_EQUALVERIFY OP_CHECKSIG`, `0 < lockTime < 500,000,000`) are selectable by `CWallet::AvailableCoins(STAKEABLE_COINS)` and can stake live (`IsValidPoLSelfRenewal`) without waiting for unlock as long as the coinstake tx spends strictly `1` input (`vin.size() == 1`), keeps `vout[1].scriptPubKey == prevout.scriptPubKey` (preserving the exact lock height and owner key hash, zero stake-splitting), and keeps `vout[1].nValue >= prevout.nValue` (100% of principal + newly minted staker rewards remain locked until lock expiry). Unexpired `TX_CLTV_TIMELOCK` UTXOs remain unspendable in regular non-coinstake transactions until block height reaches `lockTime`.

### 3.3. Proof of Burn (PoB) — Per-`COutPoint` Lineage (`UPGRADE_HARDENING_V3` & `UPGRADE_HARDENING_V4`)
Coins voluntarily sent in standard non-coinbase / non-coinstake transactions (`!tx.IsCoinBase() && !tx.IsCoinStake()`) to a registered unspendable burn address (`KTburnCYcDjF1GsXa5k3tc3eZrVVbqefyWr` / `KTburnUHdmKMVx4z8BcnZYZCWYKxRgfZp95` on Mainnet, `ktBurn42LtQP2pJ2fS5X2kpRx4Sd86kNgx4` / `ktBurnKmNRzVXVVVDXxFhhKytkH5x2yqsCG` on Testnet) receive a substantial personal PoB staking weight multiplier that decays linearly to zero over time $T$ (blocks elapsed since the burn block). Automatic protocol burns in `CoinBase` or `CoinStake` outputs (unclaimed Model D shares) permanently deduct from `nMoneySupply` as pure supply deflation and do **not** grant personal PoB staking weight.

Under **`UPGRADE_HARDENING_V3` (`Height 1` across all networks)** and **`UPGRADE_HARDENING_V4` (`Height 1`)**:
* **Per-`COutPoint` Binding (`mapOutpointBurns`, persisted in LevelDB `"burncache_v3"`):** Instead of crediting every UTXO on an address (`mapAddressBurns`), voluntary PoB binds strictly to the designated spendable UTXO `COutPoint` in the burn transaction (`"KTPOB"` target tag in `OP_RETURN`, or defaulting to the transaction's first spendable output). Under `UPGRADE_HARDENING_V4`, `InitializeBurnCache()` forces a clean V3 rescan on active V3 chains (`burncache_v3`) rather than trusting legacy V2 address-burn cache entries.
* **Coinstake `vout[1]` Lineage Transfer & Height-Ordered Eviction:** When a PoB-bound UTXO successfully stakes a block, `TransferOutpointBurnOnCoinstake` atomically transfers its remaining decayed burn lineage to Coinstake `vout[1]` and removes the spent input outpoint (`mapBurnTransferUndo` tracks `nHeight` and evicts oldest entries strictly in height order under `UPGRADE_HARDENING_V4` when bounded at `2,048` entries); `DisconnectBlock` atomically reverses the transfer via `UndoOutpointBurnTransferForBlock`, and `CPivStake::CreateTxOuts` disables stake-splitting for PoB-bound outpoints so burn weight is neither duplicated nor fragmented.

$$W_{\text{PoB}} = \text{Amount} + \min\left(\text{BurnWeight}_{\text{active}}, \text{Amount} \times \beta\right)$$

where $\text{BurnWeight}_{\text{active}} = \text{BurnAmount} \times \beta \times \left(1 - \frac{T}{T_{\text{MAX}}}\right)$.

* $\beta$ is the burn incentive multiplier (default: `5.0`).
* $T_{\text{MAX}}$ (`nBurnDecayBlocks`) is the decay threshold (`500,000` blocks on Mainnet, `10,000` blocks on Testnet/Regtest). Once $T \ge T_{\text{MAX}}$, the burn bonus decays to 0 (leaving the base staking UTXO amount).

### 3.4. Proof of Masternode (PoM) — Reduced Fairness Coefficient (`1.25x`, $\alpha = 0.25$)
Active Masternodes with collateral $C$ (`4,200 KRISTA`) and continuous active lifetime $t_{\text{active}}$ (under `UPGRADE_HARDENING_V4`, evaluated deterministically on-chain via `evodb` KTDIP3 starting strictly from **`std::max(nRegisteredHeight, nPoSeRevivedHeight)`** — with no pre-registration `nCoinHeight` boost and resetting uptime whenever a PoSe-banned MN is revived via `ProUpServTx` — or legacy `IsMasternodeActiveAtHeight(..., 2880)`; Pre-V4 took `std::min(nRegisteredHeight, nCoinHeight)`):

$$W_{\text{PoM}} = C \times \left(1 + \alpha \cdot \min\left(\frac{t_{\text{active}}}{T_{\text{MAX}}}, 1.0\right)\right)$$

* **Under `UPGRADE_FAIRNESS` (Height 1 on Mainnet, Testnet, and Regtest)**: $\alpha = 0.25$ (**max `1.25x`**, i.e., `C + floor(C * capped / (4 * T_MAX))`). Because under Balanced Model D Masternodes already earn `5%` Passive MN rewards, `10%` Signer-Only LLMQ rewards, and up to `8` of `15` Equal Validator seats (`60%/15 = 4.00%`/seat, up to `32%` max; Pre-Model D: up to `7` of `11` seats at `75%/11 ≈ 6.818%`), lowering $\alpha$ from `1.0` to `0.25` preserves a modest long-term uptime loyalty incentive without overwhelming non-MN stakers (`PoS 1.0x < PoM 1.25x << PoL 3.0x < PoB 6.0x`).
* $T_{\text{MAX}}$ (`nMasternodeUptimeLimit`) is **`100,000` blocks** on Mainnet (**`10,000` blocks** on Testnet and Regtest).
* *(Historical Pre-Fairness parameter retained only below `UPGRADE_FAIRNESS`: $\alpha = 1.0$, max `2.0x`.)*

---

## 4. Long-Living Masternode Quorums (LLMQs)

To support secure leader election and signature aggregation, LLMQs use **BLS12-381** (`blst`) aggregated threshold signatures (`CQuorumSignature::AggregateBLSSignatures`) domain-separated under `UPGRADE_HARDENING_V3` via **`BLSDomain::LLMQ_BLOCK` (`"BLS_SIG_BLS12381G2_XMD:SHA-256_SSWU_RO_NUL_KRISTA_LLMQ_BLOCK_V1_"`)** (and **`BLSDomain::LLMQ_TREASURY`** for treasury payouts, with fail-closed `Aggregate` checks). Under unified **KTDIP3 (`UPGRADE_DIP3`)**, quorum members sign `blockHash` directly using their registered operator BLS key (`blsPubKeyOperator` in `evodb`, requiring empty `ecdsaSig` under V3 without `PinBLSPubKey`); pre-DIP3 and non-MN fallback members use deterministic `DeriveBLSFromCKey` keys authorized via `CBLSSignedData` (`secp256k1` strict DER + fork-aware `PinBLSPubKey`). During verification (`CQuorumSignature::Verify`), after verifying member identities, signing keys and aggregated signatures (`CBLSPubKey::Aggregate`, `CBLSSignature::Aggregate`) are validated via a single pairing equation.

### Quorum Election & Size
* **Dynamic Quorum Size & V4 BFT Threshold (`GetTargetQuorumSize`, `llmq::GetQuorumThreshold`)**: Under `UPGRADE_HARDENING_V1` and `UPGRADE_HARDENING_V4`, committee size $N$ and required BFT threshold (`floor(2N/3) + 1` under V4; Pre-V4 `floor(N/2) + 1`) scale dynamically with verified on-chain active Masternodes: **`5`** (`<25` MNs, **`4-of-5`**; Pre-V4 `3-of-5`), **`9`** (`25–49` MNs, **`7-of-9`**; Pre-V4 `5-of-9`), **`11`** (`50–99` MNs, **`8-of-11`**; Pre-V4 `6-of-11`), or **`15`** (`>=100` MNs, **`11-of-15`**; Pre-V4 `8-of-15`), protected by **`QUORUM_EQUIVOCATION_GUARD_SECS = 25`** and **`QUORUM_MIN_SLOT_SETTLE_SECS = 15`** slot-aligned view-change via `ComputeQuorumProposalSlot` (`AllowQuorumSignature` rejects same-coordinator/same-slot rival-block equivocation with no `12s` retry and blocks switching once a prior proposal enters `mapBlockIndex` or reaches threshold shares, tracking displaced hashes in `rejectedBlocks`).
* **DKG Interval, Pre-Seed Snapshot & Per-Block Liveness Rotation**: `GetActiveQuorum` runs DKG sessions every **100 blocks** on Mainnet (until block 1,400) and every **10 blocks** on Testnet (until block 1,000) / Regtest (until block 800); wait — for all heights above those windows (`>= 1,400` Mainnet / `>= 1,000` Testnet / `>= 800` Regtest), `RunDKG(nHeight)` evaluates active quorum membership at **every block** using the deterministic epoch seed at `seedHeight = ((nHeight / dkgInterval) * dkgInterval) - 1`. Under `UPGRADE_HARDENING_V3` (`C-2`), DIP3 candidates at `pindexPrev` are intersected with the pre-seed `evodb` snapshot at **`seedHeight - 1`** and scored deterministically by `proTxHash`, cutting off legacy ping-only MNs once `UPGRADE_DIP3` + `UPGRADE_HARDENING_V3` are active.
* **Active Masternode Filtering**: No hardcoded key ID filtering or local wallet restrictions are applied on any network (Mainnet, Testnet, or Regtest). The election dynamically draws from all active valid Masternodes (`evodb` under KTDIP3 or legacy on-chain pings).
* **Deterministic Fallback**: If fewer than 5 active Masternodes exist on-chain, `ElectQuorumMembers` strictly preserves all verified real Active Masternodes (1..4) in the quorum and deterministically fills only the remaining slots up to 5 from quota-isolated fallback candidates (`GetAdamMinerPool(nHeight - 1)`: at most 1 Coin-Lock + up to 3 Funded PoW-Locks, then overflow -> Bootstrap -> Zero-Coin -> Coin-Lock fallback). On Regtest, when no on-chain Masternodes or Coin-Locks exist, the registered miner pool uses the **20 deterministic keys** (`GetAdamMinerPool` / `GetMasternodePrivKey`) to facilitate automated testing.

### Signature and Threshold Validation
* Quorum members sign the block hash using their registered `blsPubKeyOperator` (KTDIP3) or `DeriveBLSFromCKey` keys authorized by `secp256k1`, and signatures are aggregated via `CQuorumSignature::AggregateBLSSignatures`.
* The quorum signature `vQuorumSig` is populated in block headers once version is `>= 12` (when Standard Mode is active via height-gated `Consensus::UPGRADE_POMBL`: block `200` on Mainnet & Testnet, `300` on Regtest, unified with `Consensus::UPGRADE_MODELD` at height `200` across Mainnet, Testnet, and Regtest).
* **Quorum Validation Threshold (`CQuorumSignature::Verify` in `src/llmq.cpp`)**:
  - **Prior to Model D Activation (`!NetworkUpgradeActive(nHeight, UPGRADE_MODELD)` on Mainnet / Testnet)**: The verification threshold is **0 signatures** (verification is bypassed to allow bootstrapping before active LLMQ quorums are required).
  - **Once Model D is Active (Mainnet, Testnet, and Regtest)**: Both block generation (`miner.cpp`) and consensus verification (`llmq.cpp`) enforce `llmq::GetQuorumThreshold(quorum.members.size(), nSigHeight)` — a strict **`floor(2N/3) + 1` BFT supermajority** under `UPGRADE_HARDENING_V4` (**`4-of-5`**, **`7-of-9`**, **`8-of-11`**, or **`11-of-15`** depending on active Masternode count; Pre-V4 `floor(N/2) + 1`: `3-of-5`, `5-of-9`, `6-of-11`, `8-of-15`).

> [!NOTE]
> **Quorum Threshold Distinction:**
> Do not confuse the **ADAM Cooperative Mining Threshold** (`8` out of `15` rule under Balanced Model D vs `7` out of `11` Pre-Model D for puzzle solutions `vAdamSolutions`) with the **LLMQ Signature Verification Threshold** (`floor(2N/3) + 1` BFT supermajority for `vQuorumSig` under V4):
> * **ADAM Committee & Threshold**: `GetAdamMinersCount` elects **`15` committee seats** under Balanced Model D (`8 MN + 2 Coin-Lock + 3 Funded PoW-Lock + 2 Free Entry`) and **`11` seats** Pre-Model D (`7 + 1 + 3`). `GetAdamEffectiveThreshold` enforces at least `GetAdamThreshold(nHeight, nActiveMasternodes)` valid solutions in `vAdamSolutions` — baseline **`5`** during bootstrap while active MNs `< 8`, or immediately **`nAdamThresholdModelD = 8`** (`> 7` non-MN seats) on Mainnet/Regtest under Model D + `UPGRADE_HARDENING_V4` once `nActiveMasternodes >= 8` (and post-bootstrap **`8`** under Model D / `nAdamThreshold = 7` Pre-Model D; **`3`** on Testnet) — with time-based relaxation at $t \ge 120\text{s}$ keeping **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8`** whenever `nActiveMasternodes >= 8` or post-bootstrap under Model D (`ADAM_MIN_RELAXED_THRESHOLD = 5` Pre-Model D; relaxing to bootstrap floor `3` only while active MNs `< 8` [Model D] / `< 7` [Pre-Model D]). This is part of the ADAM cooperative puzzle validation.
> * **LLMQ Threshold**: Enforces that at least `4-of-5` up to `11-of-15` active LLMQ members (`floor(2N/3) + 1` under `UPGRADE_HARDENING_V4`; Pre-V4 `3-of-5..8-of-15`) must sign the proposed block hash using their BLS12-381 keys (`vQuorumSig`). This is part of the decentralized block validation.

---

## 5. Consensus Enforcements & Validation Rules

When a block is received, the validation rules in `CheckBlock()` in `src/main.cpp` enforce the following checks when `Consensus::UPGRADE_POMBL` is active:

1. **Version Enforcement**: The block version must be at least `12`. Block headers of version < 12 are strictly rejected with a `bad-version` code.
2. **Burn Output Integrity**: All transaction inputs spending from a registered burn address are strictly rejected at the mempool layer (`AcceptToMemoryPool`) and block connection layer (`ConnectBlock`) with `bad-txns-spend-burn-address`.
3. **Locktime Script Enforcement**: Locked transaction outputs used for PoL must strictly conform to locked scripts and cannot be spent until their specified lock height/timestamp has passed.
4. **Quorum Vote Validation**: The quorum signature (`vQuorumSig`) included in the block header is validated against the active LLMQ public key (`4-of-5..11-of-15` under `UPGRADE_HARDENING_V4`).
5. **PoW CoinStake Ban (`UPGRADE_HARDENING_V4`)**: Under `UPGRADE_HARDENING_V4` (`Height 1`), any `IsCoinStake()` transaction included inside a PoW block (`!block.IsProofOfStake()`) is strictly rejected with **`bad-cs-in-pow`**, and `fAllowCoinStake` strictly gates `CheckTxInputs` so coinstake input/output exemptions apply solely to validated PoS blocks.

---

## 6. Testing and Verification

The MPA consensus changes are fully covered by a dual test suite:

### 6.1. Unit Tests (`test_kristatech`)
The C++ unit tests in `src/test/mpa_tests.cpp` verify:
* Weight calculations for standard PoS.
* Correct decay parameters and decay calculations for Proof of Burn (PoB).
* Height and duration calculations for Proof of Lock (PoL) transaction inputs.

### 6.2. Functional Tests (`consensus_pombl.py`)
The Python functional test suite `test/functional/consensus_pombl.py` verifies the rules on a local Regtest network:
* Simulates block generation up to the activation height.
* Confirms block version < 12 rejection at the activation boundary.
* Confirms block version 12 acceptance.
* Verifies that sending funds to a burn address is accepted.
* Asserts that attempts to spend from a burn address are blocked and rejected with `bad-txns-spend-burn-address`.
