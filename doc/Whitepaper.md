# KristaTech (KRISTA) Technical Whitepaper
## A Quorum-Resilient Cooperative Hybrid Consensus Blockchain with Proof-of-BLS (PoBLS) Proposer Selection and JSON-Compiled Declarative Smart Contracts (MESCAL)

**Abstract**  
This paper introduces the KristaTech (KRISTA) blockchain protocol (`v2.6.0.0` on `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`), a decentralized platform designed to address consensus centralization, leader-targeted Denial-of-Service (DoS) attacks, and the architectural complexities of traditional virtual machines. KristaTech implements a strictly separated cooperative architecture that decouples validator committee selection, block proposal coordination, and quorum finality. The selection layer, **ADAM (A Decentralized Approach Model)**, uses a Verifiable Random Function (VRF) rolling seed to deterministically elect a **$10$-seat non-Masternode Miner Committee** (`5` Coin-Lock + `5` Free Entry) and **1 Primary Coordinator** drawn uniformly from matured **KTDIP3 Masternodes** per block height (supporting both single-owner `v2` and trustless `OP_CTV + MuSig2 + Instant N-of-N Coop Exit` shared `v3` Taproot Masternodes with P2P `shmnoffer`/`shmnjoin`/`shmnocancel` marketplace discovery and `sharedmn_offers.dat` persistence under **KTIP-0013**). The proposal layer, **Proof of BLS (PoBLS)**, employs an ephemeral cryptographic lottery via XOR distance calculation across Active Masternodes (with `45s` fallback handover) and a **Unified Coordinator PoS Auction** (`ThreadPoSCoordAuction`, `800 ms` default window) paired with **Best-Kernel UTXO Selection** (`256`-batch full scan, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2500` ms) to resist pre-computation and proposer-targeted DoS attacks, while dynamic `5 -> 9 -> 11 -> 15` BLS12-381 **Long-Living Masternode Quorums (LLMQs)** enforce $2/3$ Byzantine Fault Tolerant ($\lfloor 2N/3 \rfloor + 1$) finality. To preserve chain liveness under partitions or offline participants, we introduce a quorum-resilient responding mechanism utilizing empty vector placeholders (`std::vector<unsigned char>()`) with `60s` same-track standby miner handover and `120s` threshold relaxation. Transaction spending policies are authored in **MESCAL (Minimalistically Envisioned Smart Contract Assembling Language)**, a **stateless UTXO spending policy language** (Bitcoin Miniscript class, free of global mutable state) whose declarative JSON AST compiles directly into bounded, loop-free `CScript` bytecode and native Taproot script leaves. Finally, we specify a **210 Million KRISTA** emission model governed by a **2.15% quarterly (~90 days) decay** from Block 2, a consolidated 3-entry `UpgradeIndex` (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`), and the **KTIP-0016 Model D (`45/35/20`) Cooperative Split** (with `M < 25` Early-MN LLMQ ramp-in shifting the difference into the ADAM Miner Committee at `0%` extra inflation until `25` active Masternodes are online) backed by the **KTIP-0015 Deterministic Accrued Reward Ledger (`rewarddb`)**, which distributes net block rewards (after a `7%` stateless `240`-block epoch Base Treasury) across Masternodes (`45%`: `10%` Passive MN + up to `35%` Signer-Only `"KTLQ"` LLMQ, split atomically across up to 5 co-owners for shared MNs), the `10`-seat ADAM Miner Committee (`35%+`: `17.5%` Coin-Lock + `17.5%` Free Entry base plus LLMQ ramp-in shift), and the Block Producer (`20%` + `100%` tx fees, splitting into `17%` Staker + `100%` fees + `3%` Coordinator on PoS/PoL blocks).

**Keywords**: Consensus Protocols, Blockchain Security, Cryptographic Lottery, Role Separation, Declarative Smart Contracts, Tokenomics.

---

## 1. Introduction and Background

Decentralized consensus protocols are fundamentally tasked with solving the Byzantine Generals Problem in an adversarial, open-network environment. Traditional consensus designs, primarily Proof of Work (PoW) and Proof of Stake (PoS), have successfully demonstrated network coordination but suffer from critical structural weaknesses:

1. **Consensus Centralization**: In PoW, the economies of scale lead to the concentration of hashing power in a few industrial mining pools. In PoS, wealth concentration ("rich-get-richer" dynamics) permits dominant coin holders to govern block production.
2. **Leader Targetability**: In protocols where the next block proposer is pre-elected or predictable, attackers can launch targeted Denial-of-Service (DoS) attacks or bribe the proposer to censor transactions, compromising network liveness.
3. **Block Grinding Attacks**: If block headers or transactions can be manipulated to influence the entropy source of future leader elections, adversarial nodes can grind blocks to artificially increase their selection probability.
4. **Smart Contract Simplicity**: Traditional virtual machines introduce significant complexity in state execution, causing vulnerabilities and unpredictable transaction execution. A simpler, predictable contract language is required to guarantee state transitions.

KristaTech addresses these challenges through a dual-consensus cooperative architecture. By splitting consensus into a **deterministic selection layer** (ADAM) and an **unpredictable proposing layer** (PoBLS), KristaTech achieves high throughput, DDoS resilience, and robust Sybil resistance. Contract execution is restricted to the deterministic and simple **MESCAL** declarative language, maintaining blockchain state security. The ecosystem is supported by a deflationary, long-lifecycle tokenomics model designed for sustainable network maintenance over decades.

---

## 2. Consensus Architecture

The core of KristaTech is a cooperative consensus process. The block lifecycle is split into an **Election Phase**, a **Solving Phase**, and an **Aggregation & Finality Phase**.

```
+-----------------------------------------------------------------------+
|                           ADAM Selection Layer                        |
|   1. Roll VRF Seed: Seed_H = Hash(Seed_{H-1} || VRFProof_{H-1})       |
|   2. Primary Coord: Uniform over Matured Active MNs (ADAM_MN_COORD_V6)|
|   3. Miner Committee: 10 Non-MN Seats (5 Coin-Lock + 5 Free Entry)    |
+-----------------------------------++----------------------------------+
                                    ||
                                    \/
+-----------------------------------------------------------------------+
|                            PoBLS Proposer Layer                       |
|   1. Ephemeral / Operator BLS Keypair: (sk_i, pk_i)                   |
|   2. Ticket & Distance: D_i = |T_i XOR T_target|                      |
|   3. Handover: 45s Active-MN XOR Fallback; 60s Same-Track Standby     |
|   4. Finality: Dynamic BFT LLMQ Certification (floor(2N/3)+1)         |
+-----------------------------------++----------------------------------+
                                    ||
                                    \/
+-----------------------------------------------------------------------+
|                         Aggregation & Validation                      |
|   1. Coordinator builds block, attaching 10-seat miner partial PoW.   |
|   2. Offline seats use empty placeholders; 120s threshold relaxation. |
|   3. Verify: (Valid Solutions >= T) && Coordinator Sig && "KTLQ" Lag-1|
+-----------------------------------------------------------------------+
```

### 2.1. A Decentralized Approach Model (ADAM)
ADAM serves as the identity and selection layer. Rather than allowing all nodes to compete freely, which introduces Sybil vulnerabilities, ADAM enforces **KTIP-0016 strict 3-tier role separation** (`0 -> 250 -> 4,200 KRISTA`), electing a restricted committee of **$N = 10$ non-Masternode Miners** (`5` Coin-Lock + `5` Free Entry) and **1 Primary Coordinator** (drawn uniformly from active KTDIP3 Masternodes) per block height.

#### 2.1.1. VRF Rolling Seeds
To prevent block grinding, the selection entropy is generated via a Verifiable Random Function (VRF). At block height $H$, the selection seed is defined as:

$$\text{Seed}_H = \text{Hash}\left(\text{Seed}_{H-1} \mathbin{\Vert} \text{VRFProof}_{H-1}\right)$$

Where the VRF proof ($\text{VRFProof}$) at block height $H-1$ is a deterministic signature generated by the Coordinator of block $H-1$ on the seed of block $H-2$. Under permanent Block-1 rules (`BASE_NETWORK`, `ALWAYS_ACTIVE = 0`, `nHeight >= 1`), registered **KTDIP3** Masternodes authenticate deterministically via their pure on-chain operator BLS12-381 key `blsPubKeyOperator` (`SignBLSOperatorOnly` / `VerifyAdamOrDip3Signature` with empty `ecdsaSig`, enforcing `consensus.nProUpRegCooldownBlocks = 100` blocks [`nOperatorKeyHeight`] between `ProUpRegTx` operator key rotations via `bad-proupreg-cooldown`), while registered non-MN miners pin `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` on-chain (`VerifyAdamOrDip3Signature` enforcing signing solely with the registration-pinned BLS key). Newly registered or rotated keys undergo `ADAM_VRF_KEY_MATURITY = 100` blocks before entering matured Coordinator VRF priority (`SelectAdamNodes` draws the primary Coordinator uniformly over matured Active Masternodes `vrfMaturedKeys` via `SHA256D(adamSeed || "ADAM_MN_COORD_V6")`, falling back to all Active Masternodes if none have matured, and falling back to Coin-Lock $\to$ Bootstrap $\to$ Free Entry miners only during cold start when `0` Active Masternodes exist). Because BLS12-381 signatures are unique and deterministic per seed, the Coordinator cannot grind or manipulate $\text{VRFProof}_{H-1}$ to skew the election of block $H+1$. The rolling seed is stored directly in the block header, making the history of selection entropy immutable and publicly verifiable.

#### 2.1.2. Node Selection, Ranking & Strict 3-Tier Role Separation (`0 -> 250 -> 4,200 KRISTA`)
Given the active non-Masternode miner candidate pool $P_{\text{miner}}$, the system calculates a unique rank for each eligible miner $i$:

$$\text{Rank}_i = \text{Hash}\left(\text{Seed}_H \mathbin{\Vert} \text{PubKey}_i\right)$$

On Mainnet, Testnet, and Regtest, network participants are partitioned into three strictly non-overlapping roles (`KTIP-0016`):
1. **Tier 3 — Masternodes (`4,200 KRISTA`, KTDIP3 in `evodb`)**: Tracked via `CDeterministicMNManager` (`ProRegTx` / `ProUpServTx` / `ProUpRegTx` / `ProUpRevTx`) with Hot/Cold `pubKeyOwner` and `blsPubKeyOperator` separation and `4,200 KRISTA` unspent collateral from Block `1`—encompassing both single-owner `v2` P2PKH collaterals and **KTIP-0013 Rev 3 trustless `v3` Taproot (`kt1p...`) shared Masternode vaults** co-funded across up to `5` independent wallets via `OP_CHECKTEMPLATEVERIFY` (`BIP-119`), `MuSig2` (`BIP-327`), `BIP-371/373` PSBT, **Instant N-of-N Coop Exit** (`COOP_EXIT_SEQUENCE = 0xfffffffd`), and P2P marketplace **`shmnoffer`** (`MSG_SHMN_OFFER = 21`, `>= 71011`, `KTSMOFFER1:`, max `1024 B`, lifetime `600..86400s`, `DEFAULT_OFFER_CSV_LOCK = 8640`, `OFFER_MIN_FUNDS_CONFS = 15`, `MAX_OFFERS_IN_POOL = 256`, replace `600s`), **`shmnjoin`** (`MSG_SHMN_JOIN = 22`, `>= 71013`, `KTSMJOIN1:`, max `768 B`, `16`/offer, pool `512`, `>= 15` confs P2PKH/P2WPKH UTXO >= slot amount, replace `60s`), and **`shmnocancel`** (`MSG_SHMN_OFFER_CANCEL = 23`, `>= 71013`, domain `KRISTA_SHMN_CANCEL_V1`, max `256 B`, pool `512` tombstones retained until `max(nCancelTime + 86400, offer.nExpiresAt)`), persisted atomically in `<datadir>/sharedmn_offers.dat` (`KTSM` v1 binary, with local Qt session drafts under `<datadir>/sharedmn_sessions/`) and exposed via `14` `sharedmn` RPC subcommands (`src/rpc/sharedmn.cpp`) with immutable `vPayees` (`rewarddb` 128-bit splitting) and unilateral `CSV` recovery. Under **KTIP-0016**, Active Masternodes are **strictly excluded from the ADAM miner committee** (`SelectAdamNodes` filters `masternodeKeys` out of `minerPool`, so Masternodes never appear in `block.vAdamMiners` or standby miner lists). Instead, Masternodes perform exclusively:
   * **Dynamic BFT LLMQ Signing (up to `35%` net pool, signer-only, `M/25` Early-MN ramp-in for `M < 25`)**: Dynamic `5 -> 9 -> 11 -> 15` BLS12-381 Long-Living Masternode Quorums (`floor(2N/3)+1`) certified via lag-1 `"KTLQ"` `OP_RETURN` receipts;
   * **Passive Masternode Queue (`10%` net pool)**: Deterministic VRF selection of one Active Masternode per block (`GetModelDPassiveMasternodePayee`);
   * **PoBLS Coordinator (`3%` PoS Coordinator share)**: Uniform primary selection over matured Active Masternodes (`SHA256D(adamSeed || "ADAM_MN_COORD_V6")`) and `45s` XOR-ranked fallback (`GetAdamFallbackCoordinatorCandidates` over Active Masternodes whenever $\ge 2$ Active MNs exist).
2. **Tier 2 — Coin-Lock Miners (`250 KRISTA` CLTV, `5` Dedicated Seats / `17.5%` net pool)**: Locked via `OP_CHECKLOCKTIMEVERIFY` (`MINER_REGISTRATION_LOCK_AMOUNT = 250 KRISTA`) with mandatory `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` pinning, **`100+` confirmation inputs** (`ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100`), at most **`1` Coin-Lock transaction per block** (`ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1`), and **`1` Coin-Lock output per transaction**. Holds `ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5` dedicated seats in the `10`-seat ADAM miner committee (`0.55335000 KRISTA` / `3.50%` per solved seat in Period 0).
3. **Tier 1 — Free Entry Miners (`0 KRISTA`, `5` Permanent Permissionless Seats / `17.5%` net pool)**: Requires zero collateral and remains always open. Miners submit a `0 KRISTA` `Zero-Coin PoW` transaction (`IsZeroCoinPoWTransaction`) prepending `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` and solving an adaptive 7-level recursive `HashX11KVS` challenge bound to `Hash(challenge || blsPubKey)` under domain `"SYBILV4"` (`15–19` bits Mainnet / `12–16` bits Testnet / `8–12` bits Regtest scaled deterministically at `0–14`, `15–34`, `35–69`, `70–109`, `110+` active keys), enforced with a **`20`-block challenge freshness window** (`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3`), **`240`-block lease TTL** (`ADAM_ZEROCOIN_POW_REG_PERIOD_V2`; `50` blocks post-Model-D on Testnet/Regtest), and an anti-eviction pool cap of **`150` distinct compressed keys** (`MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150`, stored in the reorg-safe block-hash-keyed `"adamregcache_v5"`). Holds `ADAM_MODELD_FREE_TRACK_QUOTA = 5` permanent seats in the `10`-seat ADAM miner committee (`0.55335000 KRISTA` / `3.50%` per solved seat in Period 0).

**Deprecation of Legacy `10 KRISTA` Funded `PoW-Lock`**: The intermediate `10 KRISTA` Funded `PoW-Lock` tier used in pre-`v2.3.1.0` architectures is **deprecated and unconditionally removed** under KTIP-0016. Any non-zero `MatchPoWLockRegistration` output is rejected across consensus (`CheckTransaction`, `CheckBlock`, `ConnectBlock`), mempool (`AcceptToMemoryPoolWorker`), miner assembly, RPC, and Qt UI with `"bad-txns-powlock-deprecated"`, while `MatchPoWLockRegistration` is retained solely for `0 KRISTA` Free Entry registration.

**10-Seat Dual-Track Committee & Bidirectional Spillover (`ElectDualTrackValidators`)**: For every cooperative block (`nVersion >= 12`), `ElectDualTrackValidators` selects **$N = 10$** committee seats (`ADAM_MODELD_MINERS_COUNT = 10` via `GetAdamMinersCount`): **`5` Coin-Lock + `5` Free Entry** with **bidirectional spillover** up to `10` seats whenever either miner track is undersubscribed. All miner seats require mandatory **`33`-byte compressed pubkeys**, sample block puzzles uniformly from **`17` single-pass hashing algorithms** (`4,080` V12 3-permutation puzzles, excluding `X11KVS`), operate under a **`3,000 ms` ADAM solution grace window** + **`1,000 ms` LLMQ signature grace window**, and earn an exact equal reward per solved seat (**`35% / 10 = 3.50%` = `0.55335000 KRISTA`** in Period 0, zero remainder, accrued in `rewarddb` under KTIP-0015).

While manual `registerminer lock` and consensus accept `250 KRISTA` Coin-Lock registrations at any height, automatic wallet miner registration (`AutoRegisterMiner` via `setgenerate`) defers `Coin-Lock` below Block `200` (`IsModelDActive`) and thereafter selects `250 KRISTA` Coin-Lock (`100+` conf inputs) when renewing the wallet's existing Coin-Lock seat or filling one of the `5` Coin-Lock seats (`nOtherActiveCoinLocks + nPendingOtherCoinLocks < 5`), automatically falling back to `0 KRISTA` Free Entry (`HashX11KVS`, pool cap 150) otherwise. On Regtest, deterministic bootstrap public keys (`0..19`) remain supported for automated test suites.

#### 2.1.3. Consolidated `UpgradeIndex` & Hybrid Activation (`v2.6.0.0`)
In `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`), KristaTech builds on the consolidated 3-entry network upgrade state machine (`Consensus::UpgradeIndex` in `src/consensus/params.h` and `src/consensus/upgrades.cpp`), preserving exact Mainnet/Testnet consensus behavior with **zero chain reset** (genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` strictly unchanged), while incorporating height-gated emergency stall liveness (`Mainnet 12165`) and LLMQ mid-epoch turnover fallback (`Mainnet 16600`):

| `Consensus::UpgradeIndex` | Name | Mainnet | Testnet | Regtest | Absorbed Rules & Semantics |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **`BASE_NETWORK`** | `"Base"` | `0` (`ALWAYS_ACTIVE`) | `0` (`ALWAYS_ACTIVE`) | `0` (`ALWAYS_ACTIVE`) | Base network + permanent Block-1 rules (`nHeight >= 1` directly): SegWit/Taproot (`BIP-141/143/144/173/341/350`, `NODE_WITNESS`, `wtxid` compact blocks), `OP_CHECKTEMPLATEVERIFY` (`BIP-119`), `MuSig2` (`BIP-327`), `BIP-371/373` PSBT, **KTIP-0013 Rev 3 Trustless Shared Masternodes** (`CProRegTx`/`CProUpRegTx` v3 immutable multi-payee `rewarddb` splits, Instant N-of-N Coop Exit, P2P `shmnoffer`/`shmnjoin`/`shmnocancel` marketplace & `sharedmn_offers.dat`), UTXO Hygiene (`OP_RETURN <"KTBRN">` zero-UTXO burn, `240`-block epoch Base Treasury), Adaptive `HashX11KVS` Registration PoW (`20`-block freshness, `240`-block lease, cap 150), KTDIP3 Deterministic Masternodes (`protx`, BLS12-381), and KTIP-0015 `rewarddb`. |
| **`UPGRADE_MODELD`** | `"ModelD"` | `200` | `200` | `200` | Unified Block-200 Hybrid Transition Epoch: activates `nVersion >= 12` cooperative `10`-seat ADAM/PoMBL 3-permutation puzzles, `PoS/PoL` (`nStakeMinDepthV2 = 600` confs Mainnet $\to$ Block `2+` coinbases stake from **`#602+`**; `30` Testnet), `BIP65` CLTV, Time Protocol v2 (`15s` slot alignment, `14s` future drift), P2PKH block signatures, PoBLS MN Coordinator handover, `nAdamQuorumEnforcementHeight = 200` (`0` Testnet/Regtest), `nTreasuryGovernanceStartHeight = 200` (`100` Regtest), and KTIP-0016 Model D (`45/35/20`) economics. Lag-1 `"KTLQ"` LLMQ quorum receipts require `IsModelDActive(nHeight - 1)` and `nPrevHeight > nAdamQuorumEnforcementHeight`, activating at **Block `202+`** on Mainnet (**`201+`** on Testnet/Regtest). |
| **`UPGRADE_TESTDUMMY`** | `"Test_dummy"` | `-1` (`NO_ACTIVATION_HEIGHT`) | `-1` | `-1` | Standard test/upgrade harness placeholder. |

*(Historical Note: Earlier pre-`v2.3.1.0` codebase iterations tracked individual milestones under separate enum flags—`UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, and `UPGRADE_POMBL`—which were removed and folded cleanly into `BASE_NETWORK` and `UPGRADE_MODELD` in `v2.3.1.0`.)*

Consensus execution transitions deterministically across two clean phases:
* **Bootstrap PoW Phase (Blocks `1–199`)**: Standard PoW blocks (`100%` of the `93%` net pool to the block miner after the `7%` stateless Base Treasury) operate under permanent Block-1 `BASE_NETWORK` rules (`SegWit/Taproot`, `UTXO Hygiene`, `Adaptive PoW`, `KTDIP3`, and `rewarddb`), allowing initial coin distribution and Masternode/miner key registration prior to Block `200`.
* **Unified Cooperative Hybrid Mode (`UPGRADE_MODELD` at Block `200+`, `nVersion >= 12`)**: Strictly height-gated at `vUpgrades[Consensus::UPGRADE_MODELD].nActivationHeight = 200` across Mainnet, Testnet, and Regtest, enforcing cooperative `10`-seat ADAM/PoMBL 3-permutation hashing, `PoS/PoL` (live on Mainnet from Block `#602+` once `nStakeMinDepthV2 = 600` matures from Block `2`), `2/3` BFT LLMQ finality (`"KTLQ"` lag-1 receipts enforcing from **Block `202+`** on Mainnet where `nAdamQuorumEnforcementHeight = 200`, vs. `201+` on Testnet/Regtest), and KTIP-0016 `45/35/20` reward routing. The cooperative miner signature threshold is `nAdamThresholdModelD = 5` (Mainnet & Regtest; `3` Testnet), relaxing down to `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3` under stalled block recovery. (Pre-Model-D `nVersion < 12` blocks hash via `HashX11KVS` for `nVersion < 4` or `SerializeHash` otherwise, while `UPGRADE_MODELD` enforces `nVersion >= 12` 3-permutation headers from Block `200` onward.)

#### 2.1.4. Bootstrap Security and Starting Difficulty
To ensure the network can bootstrap securely from genesis (block 1) when mining is public and multiple nodes mine concurrently, the starting PoW difficulty limit (`powLimit`) is hardened to `~UINT256_ZERO >> 20` (equivalent to the genesis block's `nBits` of `0x1e0ffff0`). This prevents blocks 1–199 from being mined instantly in microseconds, giving nodes sufficient time to establish P2P connections and propagate blocks. This eliminates the risk of fork splits (where nodes disagree on the block 199 hash and fail to form quorums at block 200).

---

### 2.2. Proof of BLS (PoBLS) Consensus
Once the miner committee is elected by ADAM, block proposal coordination is governed by **Proof of BLS (PoBLS)** over Active Masternodes, while finality is certified by the **Long-Living Masternode Quorum (LLMQ)**. Separating proposal leadership from committee mining prevents proposer targetability and eliminates overlap between finality signers and PoW seat holders.

#### 2.2.1. Conceptual Ticket Generation Model
In the conceptual PoBLS lottery model (see Section 2.2.4 for the deterministic production formulation), each participating node $i$ holds a BLS keypair $(sk_i, pk_i)$ for height $H$ and derives a lottery ticket $T_i$:

$$T_i = \text{Hash}(sk_i \parallel pk_i \parallel H)$$

To prove key ownership without exposing the private key, the node signs a height-bound challenge (or partial puzzle digest) using its BLS secret key:

$$\sigma_i = \text{Sign}_{sk_i}(Hash_{\text{prev}})$$

Quorum attestations are aggregated by the active **Long-Living Masternode Quorum (LLMQ)**. Under `GetTargetQuorumSize` in `src/llmq.cpp`, each LLMQ scales dynamically with the verified active Masternode count (`<25` $\rightarrow$ `5`, `25–49` $\rightarrow$ `9`, `50–99` $\rightarrow$ `11`, `>=100` $\rightarrow$ `15` members); when `< 5` Active Masternodes exist during early bootstrap, `ElectQuorumMembers` guarantees all verified Masternodes first and caps fallback Coin-Lock seats at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` before Bootstrap/Zero-Coin candidates. Once `UPGRADE_MODELD` activates at Block `200` across Mainnet, Testnet, and Regtest, `llmq::GetQuorumThreshold(N)` / `CQuorumSignature::Verify()` (`src/llmq.cpp`) enforces a strict BFT $2/3$ supermajority (**`floor(2N/3) + 1`**: **`4-of-5`**, **`7-of-9`**, **`8-of-11`**, or **`11-of-15`**); prior to Block `200`, quorum signature verification is bypassed (`0` signatures required) to allow initial bootstrapping. No hardcoded key ID filtering or local wallet restrictions are applied on Mainnet, Testnet, or Regtest, ensuring a fully decentralized and trustless environment.

#### 2.2.2. Winner Selection via XOR Distance
The target hash $T_{\text{target}}$ is derived from the active rolling seed ($\text{Seed}_H$). In PoBLS fallback ranking, the protocol computes the XOR distance between each candidate's deterministic ticket and the target:

$$D_i = |T_i \oplus T_{\text{target}}|$$

The candidate with the smallest distance ($D_i$) takes precedence for the corresponding fallback proposal slot. BLS keys are derived deterministically from the node's long-term identity key (or registered on-chain as `blsPubKeyOperator` under KTDIP3) to prevent grinding:

$$sk_i = \text{DeriveKey}(sk_{\text{node}})$$

This ensures that each node can maintain at most one canonical BLS identity per registration, preventing ticket pre-computation and key grinding. Prior to dynamic liveness rotation (`nHeight < 200` on Mainnet and Testnet; `< 800` on Regtest), `llmq::GetActiveQuorum` builds Deterministic Quorum BLS Multi-Signature committees (`BuildDeterministicQuorum`, without interactive VSS/DKG) at `quorumEpochInterval` boundaries (`100` blocks on Mainnet, `10` blocks on Testnet/Regtest); thereafter (`fRotationActive`), on-chain Masternode liveness is evaluated at every block (`BuildDeterministicQuorum(nHeight)`) while anchoring the deterministic election seed to the epoch boundary `(nHeight / quorumEpochInterval) * quorumEpochInterval - 1`.

#### 2.2.3. Metric Space and XOR Distance Analysis
The XOR operation $\oplus$ defines a metric space $(X, d)$ on the set of binary keys of length $L = 256$, where $d(x, y) = x \oplus y$. This metric satisfies the three basic properties of a metric space:
1. **Identity of Indiscernibles**: $d(x, y) = 0 \iff x \oplus y = 0 \iff x = y$
2. **Symmetry**: $d(x, y) = x \oplus y = y \oplus x = d(y, x)$
3. **Triangle Inequality**: $d(x, z) \le d(x, y) \oplus d(y, z)$ which in XOR space satisfies the stronger ultrametric property:
   
   $$d(x, z) \le \max(d(x, y), d(y, z))$$

Because $T_{\text{target}}$ is pseudorandom and uniformly distributed, and candidate tickets $T_i$ are generated cryptographically, the distance metrics $D_i$ behave as independent, uniformly distributed random variables in $[0, 2^{256}-1]$. The probability $P$ of any candidate winning a given slot behaves as $1/N$, ensuring complete fairness.

#### 2.2.4. Production Implementation (`src/adam/`, `src/llmq.cpp`, `src/crypto/bls.cpp`)
The production C++ consensus engine unifies the conceptual PoBLS + ADAM mathematical model directly with on-chain deterministic execution:
* **Deterministic BLS12-381 Key Separation, Fork-Aware Pinning & Maturity (`DeriveBLSFromCKey` / `PinBLSPubKey` & KTDIP3)**: Under permanent Block-1 rules (`BASE_NETWORK`), registered **KTDIP3** Masternodes cleanly separate cold owner keys (`pubKeyOwner`) from hot operator keys (`blsPubKeyOperator` in `evodb`) and authenticate purely via operator BLS signatures (`SignBLSOperatorOnly` / `VerifyAdamOrDip3Signature`, empty `ecdsaSig`), enforcing `consensus.nProUpRegCooldownBlocks = 100` blocks (`nOperatorKeyHeight`) between `ProUpRegTx` operator BLS key rotations (`bad-proupreg-cooldown`). Every non-MN miner derives a deterministic BLS12-381 keypair $sk_i = \text{BLST}\underline{\hspace{0.4em}}\text{KeyGen}(sk_{\text{node}})$, $pk_i = g_1^{sk_i}$ bound to its `secp256k1` identity key (`CBLSSignedData` / fork-aware `PinBLSPubKey` using `PinnedBLSEntry` tracking `blockHash` and active-chain predicate in `src/crypto/bls.cpp`): both `250 KRISTA` Coin-Lock and `0 KRISTA` Free Entry (`Zero-Coin PoW`) registration outputs MUST prepend **`<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP`** (`bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls`), binding Free Entry PoW preimages to `Hash(challenge || blsPubKey)` under domain `"SYBILV4"` while `VerifyAdamOrDip3Signature` enforces signing solely with the registration-pinned BLS key (and non-zero `MatchPoWLockRegistration` outputs are rejected unconditionally with `"bad-txns-powlock-deprecated"`). Across all tracks, newly registered or rotated keys mature for `ADAM_VRF_KEY_MATURITY = 100` blocks (`src/adam.h`) before entering matured Coordinator VRF (`SelectAdamNodes` `vrfMaturedKeys`) or PoBLS fallback priority (`RankValidatorsByPoBLSDistance`), eliminating Hot-node ECDSA dependency and key-rotation grinding.
* **PoBLS Ticket ($T_i$), Target ($T_{\text{target}}$), and XOR Metric Distance ($D_i = |T_i \oplus T_{\text{target}}|$)**: Against $T_{\text{target}} = \text{SHA256D}(\text{Seed}_H \parallel H)$ (`ComputePoBLSTarget`), `ComputePoBLSXORDistance` evaluates $D_i = |T_i \oplus T_{\text{target}}|$ on $(\lbrace 0, 1 \rbrace^{256}, \oplus)$, and `RankValidatorsByPoBLSDistance` orders candidates (prioritizing keys matured by `ADAM_VRF_KEY_MATURITY = 100` blocks) in ascending order of XOR distance $D_i$ (while `ComputePoBLSTicket` / `ExtractPoBLSTicketFromSolution` additionally derive solution-bound tickets $T_i = \text{SHA256D}(pk_i \parallel \sigma_i \parallel H)$ from signed partial solutions).
* **Dynamic BFT LLMQ & O(1) Compact BLS12-381 Signature Aggregation (`ElectQuorumMembers`, `BuildCompactQuorumSignature`, `CQuorumSignature::Verify`)**: For each height $H$, $N \in \{5, 9, 11, 15\}$ active Masternodes (`GetTargetQuorumSize` scaled by active MN count from `evodb` / unspent 4,200 KRISTA collateral, or capping fallback Coin-Lock seats at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` if `< 5` MNs exist) are deterministically elected via $\text{SHA256D}(\text{Seed} \parallel \text{collateralOutpoint} \parallel \text{proTxHash})$. Quorum members sign the target hash (`PROPOSEBLOCK` / `QUORUMSIGSHARE`) using their registered operator BLS12-381 keys (`blsPubKeyOperator`), enforcing `QUORUM_EQUIVOCATION_GUARD_SECS = 25` and slot-aligned view-change settling (`QUORUM_MIN_SLOT_SETTLE_SECS = 15`, `ComputeQuorumProposalSlot`, `H-7`, rejecting same-slot/same-coordinator rival-block equivocation and tracking `rejectedBlocks`). `llmq::GetQuorumThreshold(size_t N)` / `CQuorumSignature::Verify` enforces strict BFT $2/3$ supermajority (**`floor(2N/3) + 1`**: **`4-of-5`**, **`7-of-9`**, **`8-of-11`**, or **`11-of-15`**). `BuildCompactQuorumSignature` encodes finalized quorum proofs into canonical `FORMAT_COMPACT_AGG_BLS = 0x02` (**flat 99 bytes O(1)**: `1B format | 2B uint16_t nSignerMask | 96B CBLSSignature`) — or `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03` during P2PK bootstrap blocks — and verifies $e(g_1, \Sigma_{\text{agg}}) = e(PK_{\text{agg}}, H_2(\text{blockHash}))$ directly from the aggregated member `blsPubKey`s indicated by `nSignerMask`.
* **Consensus Synergy & Network Hardening**:
  * **Sybil Protection (ADAM 3-Tier Role Separation)**: Masternodes (`4,200 KRISTA`) govern LLMQs and PoBLS Coordination exclusively, while the `10`-seat ADAM miner committee is isolated strictly to `250 KRISTA` Coin-Lock (`5` seats) and `0 KRISTA` adaptive `HashX11KVS` Free Entry (`5` seats) miners.
  * **DDoS Resistance, Best-Kernel PoS Auction, Encrypted Transport & Relay Topology**: The Primary Coordinator is drawn uniformly over matured Active Masternodes (`SHA256D(adamSeed || "ADAM_MN_COORD_V6")`). On PoS/PoL blocks, **`CWallet::CreateCoinStake`** performs a full `256`-UTXO batched kernel scan keeping the top `4` candidates ordered by `IsBetterPoSKernelScore` (`src/kernel.cpp`), while **`ThreadPoSCoordAuction`** (`src/adam/adam_pos_coord.cpp`) runs a unified `-poscoordauctionms` auction (`800 ms` default, max `2,000 ms`, `MAX_CANDIDATES = 64`) in which local and remote `POSCOORDREQ` stakers (`32/15s` peer and `64/15s` `/16` rate limits) compete inside `ADAM_SLOT_PRIORITY_WINDOW_MS = 2,500` ms. If the primary Coordinator does not propagate a block within `45` seconds (`ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45`), fallback proposer authority rotates every `30` seconds (`FALLBACK_COORDINATOR_SLOT_SECS = 30`) across Active Masternodes ranked by PoBLS XOR distance $D_i = |T_i \oplus T_{\text{target}}|$ (`GetAdamFallbackCoordinatorCandidates` restricts fallback rotation exclusively to valid Active Masternodes whenever $\ge 2$ Active MNs exist, falling back to committee miners only if `< 2` MNs exist). Network-wide **BIP-324 v2 encrypted P2P transport** and **Sentry relay topology** further shield validator and Masternode endpoints against traffic analysis and targeted DoS attacks.

---

### 2.3. Block Header Extensions & Hashing Chain
When the ADAM upgrade is active, the block header structure is expanded to store consensus proofs:

| Field | Type | Description |
| :--- | :--- | :--- |
| `vAdamMiners` | `std::vector<CPubKey>` | Public keys of elected committee miners (`10` seats). |
| `vAdamSolutions` | `std::vector<std::vector<unsigned char>>` | Serialized partial solutions (nonce + signature). |
| `vAdamVRFProof` | `std::vector<unsigned char>` | Coordinator's VRF signature on the previous seed. |
| `vAdamCoordinatorSig` | `std::vector<unsigned char>` | Coordinator's signature on the final block hash. |

#### 2.3.1. Stateless Hashing Chain
To calculate `CBlockHeader::GetHash()` (`src/primitives/block.cpp`) without external chain state, an `nVersion >= 12` Model D block header is processed through a sequential **Version 12 Standard 3-Permutation** hashing chain of length $M = \text{size}(\text{vAdamMiners})$ (`10` Model D miner committee seats; legacy pre-Model-D `nVersion < 4` headers use `HashX11KVS`, and other `nVersion < 12` headers use `SerializeHash`). For each round $i \in \lbrace 0, \dots, M - 1 \rbrace$:

1. Generate a round-specific hash from the previous block hash and index:
   
   $$\text{roundHash}_i = \text{Hash}\left(\text{hashPrevBlock} \mathbin{\Vert} i\right)$$
   
2. Extract the first byte $v_i = \text{roundHash}_i[0]$ and compute an odd coprime multiplier:
   
   $$m_i = v_i \mid 1 \quad (\text{if } m_i < 3, m_i = 3)$$
   
3. Execute the **Standard Mode (Version 12)** hashing round (`4,080` 3-permutation combinations from `17` single-pass algorithms):
   - **Round 0**:
     * Derive 3-permutation algorithms $\text{algo1}$, $\text{algo2}$, $\text{algo3}$ via $\text{GetAdam3PermutationAlgos}(\text{hashPrevBlock}, \text{vAdamMiners}[0])$.
     * Compute:

       $$H_0^{(3)} = \text{CalculateAdamPuzzleHash}(\text{algo3}, \text{SerializedHeader})$$

       $$H_0^{(2)} = \text{CalculateAdamPuzzleHash}\left(\text{algo2}, \left( H_0^{(3)} \times 1 \right) \pmod{2^{256}}\right)$$

       $$H_0 = \text{CalculateAdamPuzzleHash}\left(\text{algo1}, \left( H_0^{(2)} \times 1 \right) \pmod{2^{256}}\right)$$

     * Apply multiplier:

       $$H_{\text{prev}} = (H_0 \times m_0) \pmod{2^{256}}$$

   - **Round $i > 0$**:
     * Derive 3-permutation algorithms $\text{algo1}$, $\text{algo2}$, $\text{algo3}$ via $\text{GetAdam3PermutationAlgos}(\text{hashPrevBlock}, \text{vAdamMiners}[i])$.
     * Compute:

       $$H_i^{(3)} = \text{CalculateAdamPuzzleHash}(\text{algo3}, H_{\text{prev}})$$

       $$H_i^{(2)} = \text{CalculateAdamPuzzleHash}\left(\text{algo2}, \left( H_i^{(3)} \times (i + 1) \right) \pmod{2^{256}}\right)$$

       $$H_i = \text{CalculateAdamPuzzleHash}\left(\text{algo1}, \left( H_i^{(2)} \times (i + 1) \right) \pmod{2^{256}}\right)$$
       
     * Apply multiplier:
       
       $$H_{\text{prev}} = (H_i \times m_i) \pmod{2^{256}}$$

The final output $H_{\text{prev}}$ after round $M - 1$ represents the canonical block hash.

#### 2.3.2. Coprime Multiplier Properties and Mathematical Soundness
The multiplication of the intermediate hashes by $m_i$ modulo $2^{256}$ is mathematically sound. In modular arithmetic, an element $m$ has a multiplicative inverse modulo $K$ if and only if $\gcd(m, K) = 1$.
For the group of integers modulo $2^{256}$ ($\mathbb{Z}_{2^{256}}$), the modulus is a power of 2. Therefore, any odd integer $m_i$ is coprime to $2^{256}$:

$$\gcd(m_i, 2^{256}) = 1$$

This coprimality guarantees that the mapping $f(x) = x \cdot m_i \pmod{2^{256}}$ is a bijection (a one-to-one and onto mapping). As a result:
* **No Entropy Loss**: The multiplication preserves the entire entropy of the hash function; no two distinct input values map to the same output value.
* **No Degeneracy**: The intermediate state cannot collapse to a zero or sub-space, maintaining the mathematical integrity of the cryptographic chain.
* **Non-commutativity**: The ordered application of different multipliers prevents order-swapping attacks.

---

### 2.4. Quorum Resiliency and Placeholder Security
A strict cooperative loop requiring 100% participation from all 10 elected committee miners creates a vulnerability where offline nodes can halt block production. To prevent chain freezes, KristaTech implements a **Quorum-Resilient Responding Mechanism** with **Standby Miner Seat Handover ($t \ge 60\text{s}$)** and **Time-Relaxed Quorum Thresholds ($t \ge 120\text{s}$)**.

#### 2.4.1. Placeholder Mechanism & Standby Handover
The block template is finalized as long as the count of valid committee solutions meets the effective threshold $T$ governed by `GetAdamEffectiveThreshold(nHeight, nTimeElapsed)` (starting at `GetAdamThreshold` = `nAdamThresholdModelD`, i.e., **`5`-of-`10`** on Mainnet and Regtest and **`3`-of-`10`** on Testnet). If an elected miner fails to submit its solution within the normal block slot window ($t < 60\text{s}$), the Coordinator replaces the missing solution in `vAdamSolutions` with an empty byte vector:

$$
\text{vAdamSolutions}[i] = \text{std::vector}{<}\text{unsigned char}{>}\text{()}
$$

If block assembly is delayed by $t \ge 60\text{s}$ (`ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS = 60`, advancing in `30s` slots via `ADAM_COMMITTEE_FALLBACK_SLOT_SECS = 30`), any silent primary seat in `vAdamMiners` may be handed over strictly to a **same-track standby miner** (`Coin-Lock -> Coin-Lock`, `Free Entry -> Free Entry`, with Masternodes excluded from standby lists) in sequential rank order verified against the block's `CCoinsViewCache* pView` (`ResolveAdamCommitteeForTime`, `ValidateAdamCommitteeForTime`). If the block remains stalled at $t \ge 120\text{s}$ (`ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS = 120`), the required threshold relaxes by `1` every `60s` (`ADAM_THRESHOLD_RELAXATION_SLOT_SECS = 60`) down to **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`** (on Testnet, where `nAdamThresholdModelD = 3`, the floor remains `3`). This preserves positional alignment between `vAdamMiners` and `vAdamSolutions` while guaranteeing block recovery under severe outages.

#### 2.4.2. Validation Logic
Validating peers execute the following verification steps in `CheckBlock()`:
1. Verify that `vAdamSolutions` size matches `vAdamMiners` size and validate `vAdamMiners` against `ValidateAdamCommitteeForTime(..., pView)` for the block's elapsed time.
2. Iterate through `vAdamSolutions`. If a solution is empty, it is marked as a placeholder and skipped. If it is non-empty, compute the **Version 12** 3-permutation partial PoW digest and verify the BLS signature and difficulty target (`bnTarget << 6`):

   $$\text{PuzzleHash} = \text{algo1}\left( (\text{minerIdx} + 1) \times \text{algo2}\left( (\text{minerIdx} + 1) \times \text{algo3}(\text{Challenge}) \right) \right) \pmod{2^{256}}$$

   where $\text{algo1}$, $\text{algo2}$, and $\text{algo3}$ are derived using $\text{GetAdam3PermutationAlgos}(\text{hashPrevBlock}, \text{MinerPubKey}_i)$, and $\text{Challenge} = \text{Seed}_H \mathbin{\Vert} \text{MinerPubKey}_i \mathbin{\Vert} \text{Nonce}_i$ (any legacy `nVersion < 12` call path delegates `CalculateAdamPuzzleHash(12)` DoubleSHA256 in `src/adam/adam_puzzle.cpp`).
3. Confirm that the number of cryptographically validated, non-empty solutions is greater than or equal to the effective threshold $T$.

#### 2.4.3. Security Proofs
* **Bypass Resistance**: Empty placeholders cannot satisfy signature or difficulty checks. The validation code explicitly treats placeholders as failed proofs. The thermodynamic work requirement is preserved because at least $T$ nodes must submit valid, high-difficulty proofs.
* **Censorship Non-Profitability, Equal Work → Equal Pay & On-Chain PoSe Fairness (`UPGRADE_MODELD`, KTIP-0015 & KTIP-0016)**: Under `UPGRADE_MODELD` (Block `200` on Mainnet, Testnet, and Regtest), **Equal Work → Equal Pay** applies uniformly across all **10** non-MN seats within the **35%** ADAM Miner Committee pool (`35% / 10 = 3.50%` = `0.55335000 KRISTA` in Period 0 per solved seat across `5` Coin-Lock [`17.5%`] + `5` Free Entry [`17.5%`] seats, with **zero remainder** when `10/10` solve): every seat $i \in \lbrace 0, \dots, 9 \rbrace$ that provides a valid 33-byte-compressed PoW solution in `vAdamSolutions[i]` (whether filled by the primary miner `vExpectedMiners[i]` or by a legitimate same-track standby miner at $t \ge 60\text{s}$) accrues an identical `nPartSplitTotal / 10` (`3.50%`) share into `rewarddb`, while unsolved/empty seats receive `0%`. Simultaneously, starting at **Block `202+`** on Mainnet (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`, or `201+` on Testnet/Regtest), the **`35%` LLMQ pool** (`5.53350000 KRISTA` in Period 0, `35% / N` per verified signer) accrues into `rewarddb` with a **1-block lag strictly to Masternodes authenticated in `txPayee`'s hash-committed `"KTLQ"` `OP_RETURN` quorum receipt** (`99 B` `CQuorumSignature`, remainder to last signer only when `N/N` sign, completely immune to witness malleability without reading `block(H-1)` from disk). On-chain **PoSe scoring** (`src/evo/deterministicmns.cpp`) aligns cleanly with KTIP-0016 role separation: because Masternodes no longer occupy ADAM mining seats, committee/standby miner displacement never alters MN PoSe scores; instead, verified `"KTLQ"` lag-1 LLMQ signers (`vVerifiedLlmqSigners`) and the active signing Coordinator (`signingCoordKey`) each recover **`-5` PoSe penalty**; **`+5` PoSe penalty** applies ONLY to a missed primary Coordinator replaced on-chain (`missedPrimaryCoordKey`), and LLMQ non-signers incur **`0` penalty** (preserving propagation tolerance, alongside `nPoseReviveCooldownBlocks = 120` blocks [`12` Testnet/Regtest] before `ProUpServTx` revival of banned MNs). Any unclaimed validator or unsigned LLMQ shares (`nUnclaimedPartSplit`) split **50% to the Automatic Protocol Burn (`OP_RETURN <"KTBRN">`, zero-UTXO) and 50% to the Accrued Developer Treasury (`rewarddb`)**, while the Coordinator retains its `20%` producer share (`20% + nFees` PoW; `3%` Coordinator accrued + `17%` Staker immediate + `100%` `nFees` PoS) when rescuing a stalled block with legitimate standby miners. Primary participants remain protected against opportunistic substitution by: (1) a **`3,000 ms` ADAM grace window** (and **`1,000 ms` LLMQ grace window**, plus late `QUORUMSIGSHARE` collection for `chainActive.Tip()`), (2) expiration of the primary Coordinator's exclusivity window at $t = 45\text{s}$ (rotating over Active MNs when $\ge 2$ MNs exist) before standby miner rotation opens at $t = 60\text{s}$, (3) deterministic same-track standby rank ordering (`m >= 10`), and (4) LLMQ `qblockprop` vetoes against any proposal at $t \ge 60\text{s}$ substituting a locally cached primary solution, R35-1 vetoes against omitting a primary solution cached for **`>= 5s`** (`mapAdamSolutionFirstSeen`), and lag-1 `"KTLQ"` anti-omission vetoes against omitting a `>= 5s`-seen `H-1` signer (`>= 90s` gap stall bypass). Because omitting an honest miner or quorum signer yields **zero financial gain** for the Coordinator, the Passive Masternode Winner, or remaining miners, there is **zero financial incentive** to censor participants.

---

## 3. MESCAL Smart Contract Language

**MESCAL (Minimalistically Envisioned Smart Contract Assembling Language)** is a JSON-based declarative language designed to define, assemble, and serialize smart contracts.

### 3.1. Design Philosophy
Designed for simplicity and safety, MESCAL uses a declarative paradigm that compiles directly into stack-based Bitcoin Script (`CScript`) bytecode.
1. **Safety**: Operates on a restricted, deterministic instruction set matching blockchain opcodes, eliminating re-entrancy vulnerabilities.
2. **Gasless Determinism**: Because loop instructions are omitted, contract execution time is linear and predictable, removing the need for complex gas estimation.
3. **Accessibility**: Contracts are defined as structured JSON, making them easy to generate, verify, and parse across client-side applications.

---

### 3.2. Grammar and Formal Syntax
A MESCAL smart contract is defined by a structured grammar. Using Backus-Naur Form (BNF), the contract configuration is represented as:

```bnf
<contract_file>      ::= "{" <declaration_list> "," <contract_def> "," <active_field> "}"
<declaration_list>   ::= <basic_declaration> | <condition_declaration> | <declaration_list> "," <declaration_list>
<basic_declaration>  ::= "\"basic\":" "{" <basic_definitions> "}"
<basic_definitions>  ::= <basic_entry> | <basic_definitions> "," <basic_entry>
<basic_entry>        ::= "\"" <identifier> "\":" "{" <role_def> "," <inputs_def> "}"
<role_def>           ::= "\"role\":" <opcode_string>
<inputs_def>         ::= "\"inputs\":" "[" <input_list> "]"
<input_list>         ::= <input_entry> | <input_list> "," <input_entry>
<input_entry>        ::= "{" "\"type\":" <type_string> "," "\"value\":" <value_string> "}"

<condition_declaration> ::= "\"condition\":" "{" <condition_definitions> "}"
<condition_definitions> ::= <condition_entry> | <condition_definitions> "," <condition_entry>
<condition_entry>       ::= "\"" <identifier> "\":" "{" "\"role\":" "\"if-condition\"" "," <exprs_def> "," <true_path> "," <false_path> "}"

<contract_def>       ::= "\"contract\":" "{" "\"" <identifier> "\":" "{" "\"actions\":" "[" <action_list> "]" "}" "}"
<action_list>        ::= <action_entry> | <action_list> "," <action_entry>
<action_entry>       ::= "{" "\"type\":" <type_string> "," "\"name\":" <value_string> "}"
<active_field>       ::= "\"active_contract\":" "\"" <identifier> "\""
```

---

### 3.3. Opcode Mapping and Specifications
The compiler translates JSON structures into binary operations:

* **`hash160`**: Pushes the input data and computes SHA256 followed by RIPEMD160, or verifies a hash/HTLC preimage when `"mode": "htlc-equal"` or `"mode": "hash-equalverify"` (or `"type": "hash160"`).  
  * *CScript Equivalent*: `<input> OP_HASH160` (`OP_HASH160 <20-byte-hash> OP_EQUAL` in `"htlc-equal"`, or `OP_HASH160 <20-byte-hash> OP_EQUALVERIFY` in `"hash-equalverify"`)
* **`check-signature-verification`**: Pushes a public key and verifies a cryptographic signature.  
  * *CScript Equivalent*: `<pubkey> OP_CHECKSIGVERIFY`
* **`equalverify-checksig`**: Standard P2PKH validation.  
  * *CScript Equivalent*: `OP_DUP OP_HASH160 <pubkeyhash> OP_EQUALVERIFY OP_CHECKSIG`
* **`multi-signature`**: Multi-signature evaluation.  
  * *CScript Equivalent*: `<m> <pubkeys...> <n> OP_CHECKMULTISIG`
* **`lock-time`**: Enforces 32-bit unsigned time or block-height restrictions (`0..4294967295` via `ParseValidatedLockTime`).  
  * *CScript Equivalent*: `<locktime> OP_CHECKLOCKTIMEVERIFY OP_DROP`
* **`number`, `add`, `sub`, `bool-and`, `bool-or`, `num-equal`, `greater-than`, `drop`**: Stack arithmetic and boolean primitives (`<int64_t>`, `OP_ADD`, `OP_SUB`, `OP_BOOLAND`, `OP_BOOLOR`, `OP_NUMEQUAL`, `OP_GREATERTHAN`, `OP_DROP`).
* **`coin-lock-miner` & `pow-miner`**: Specialized ADAM miner registration scripts embedding miner identity, optional PoW challenge/nonce, CLTV locktime, and P2PKH spend rules.

---

### 3.4. Execution Safety Proof
Let $C$ be a compiled MESCAL contract consisting of a finite sequence of stack instructions $I_1, I_2, \ldots, I_k$. 
1. **Loop-Free Execution**: The instruction grammar contains no loop operations (`OP_LOOP`, `OP_WHILE`, or jumps). Therefore, the control flow graph (CFG) is a directed acyclic graph (DAG).
2. **Linear Time Complexity**: The maximum number of instructions executed is strictly bounded by the number of defined operations:
   
   $$E_{\text{max}} = O(k)$$
   
   Where $k$ is the size of the actions array in JSON.
3. **Termination Guarantee**: Because $E_{\text{max}}$ is finite and linear, every MESCAL contract is guaranteed to terminate in a deterministic number of steps, completely preventing infinite-loop attacks.
4. **Gasless Nature**: Since execution is guaranteed to terminate quickly and linear-time bounds can be verified at compilation, the network does not require gas metering.

---

### 3.5. Template Case: Dead Man's Switch (Inheritance)
Allows an heir to claim funds after a period of inactivity, while the owner can access them at any time:

* *CScript Equivalent*:  
  `<heir-pubkey> OP_CHECKSIGVERIFY OP_IF <expiry> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_ELSE <owner-pubkey> OP_CHECKSIGVERIFY OP_ENDIF`

```json
{
  "basic": {
    "Heir-Sig": {
      "role": "check-signature-verification",
      "inputs": [{ "name": "Pubkey", "type": "pubkey", "value": "02ee1fb8..." }]
    },
    "Lock-Time": {
      "role": "lock-time",
      "inputs": [{ "name": "Lock-Until", "type": "height", "value": 1780718400 }]
    },
    "Owner-Sig": {
      "role": "check-signature-verification",
      "inputs": [{ "name": "Pubkey", "type": "pubkey", "value": "03ee1fb8..." }]
    }
  },
  "condition": {
    "Inheritance-Condition": {
      "role": "if-condition",
      "expressions": [{ "type": "basic", "name": "Heir-Sig" }],
      "true": [{ "type": "basic", "name": "Lock-Time" }],
      "false": [{ "type": "basic", "name": "Owner-Sig" }]
    }
  },
  "contract": {
    "Inheritance-Switch": {
      "actions": [{ "type": "condition", "name": "Inheritance-Condition" }]
    }
  },
  "active_contract": "Inheritance-Switch"
}
```

### 3.6. Native SegWit (`BIP-141`) & Taproot (`P2TR`, BIP-340/341/342) Integration
KristaTech activates full BIP-141/143/144/173/350 **Segregated Witness** (`NODE_WITNESS`, `wtxid` block witness commitments) alongside **Native Witness Taproot** (`OP_1 <32-byte Q_x>`, Bech32 v0 `kt1q...` and Bech32m v1 `kt1p...`) permanently from Block `1` under `BASE_NETWORK` (`ALWAYS_ACTIVE = 0`, `nHeight >= 1`). MESCAL spending policies can be compiled directly into native Taproot script-path leaves using `compilemescaltotaproot` (which compiles `multi-signature` roles via BIP-342 `OP_CHECKSIG` / `OP_CHECKSIGADD` chains and supports both 32-byte x-only BIP-340 Schnorr and 33/65-byte ECDSA pubkeys). All SegWit and Taproot witnesses are transported cleanly in `CTxIn::scriptWitness` with a mandatory empty `scriptSig` (preserving non-malleable `txid`s, `wtxid` compact blocks, and witness weight discounts), while unexecuted branches remain hidden behind Bech32m P2TR commitments.
* **Compilation**: The compilation process takes the contract JSON and an `internal_pubkey` to construct a script tree. It generates the P2TR `address`, `scriptPubKey`, `leafScript` hex, and a 33-byte `controlBlock`.
* **Execution**: To spend the output, the transaction input's `scriptWitness` stack must contain the execution arguments, the `leafScript`, and the `controlBlock` (with `scriptSig` empty; legacy `scriptSig` Taproot spends are rejected with `SCRIPT_ERR_WITNESS_MALLEATED`). Since only the executed script leaf is revealed on-chain, alternative branches (e.g., recovery or timeout paths) remain hidden.

---

## 4. Ecosystem Tokenomics

KristaTech implements a deflationary emission model designed to preserve scarcity while maintaining security incentives over a long lifecycle.

### 4.1. Core Emission Parameters
* **Maximum Supply (Hard Cap)**: **210,000,000 KRISTA**
* **Premine**: **0 KRISTA** (fair-launch distribution)
* **Block Time Target**: 30 seconds (~1,051,200 blocks per year)
* **Collateral Requirement**: Flat **4,200 KRISTA** from block 1
* **Starting Block Reward (Block 2+)**: **17 KRISTA** (Blocks 0 and 1 mint `0 KRISTA` on Mainnet for fair launch; unified consensus/Model D activation begins at Block 200, while cumulative emission reaches **84,983 KRISTA** / `79,034.19 KRISTA` net by Block 5,000 [~42 hours], supporting up to **18.82 masternodes** without artificial bootstrap step-downs).

---

### 4.2. Emission Decay Model
To avoid the supply shocks of 4-year halvings, block rewards decrease gradually using a **2.15% decay every 259,200 blocks** starting from Block 2. With a block target spacing of 30 seconds, this 259,200-block interval translates to approximately every 90 days (quarterly) in calendar time. The reward at period $P$ is calculated as:

$$\text{Reward}(P) = 17.0 \times (0.9785)^P$$

Where:

$$P = \left\lfloor \frac{\text{Height} - 2}{259200} \right\rfloor$$

#### 4.2.1. Mathematical Derivation of Supply Cap and Gap Reserve
To prove that the emission model never exceeds the hard cap of 210M KRISTA, we represent the total supply as the infinite geometric series of decaying periods starting at Block 2. Let $S_{\text{max}}$ be the maximum circulating supply.

$$S_{\text{max}} = \sum_{P=0}^{\infty} \left( B_{\text{blocks}} \times R_0 \times (1 - d)^P \right)$$

Where:
* $B_{\text{blocks}} = 259,200$ (blocks per decay period)
* $R_0 = 17.0 \text{ KRISTA}$ (starting decaying reward from Block 2)
* $d = 0.0215$ (decay rate of 2.15%, so the multiplier is $1 - d = 0.9785$)

Since $0 < (1 - d) < 1$, the infinite series converges:

$$\sum_{P=0}^{\infty} (0.9785)^P = \frac{1}{1 - 0.9785} = \frac{1}{0.0215} \approx 46.511628$$

Substituting these constants (matching 128-bit integer truncation in `CMasternode::GetBlockValue`):

$$S_{\text{max}} = 259,200 \times 17.0 \times \frac{1}{0.0215}$$

$$S_{\text{max}} = 4,406,400 \times 46.511628 \approx 204,948,837 \text{ KRISTA}$$

The difference between the Hard Cap ($210,000,000$ KRISTA) and the maximum supply limit $S_{\text{max}}$ represents the **Gap Reserve** ($G_{\text{reserve}}$):

$$G_{\text{reserve}} = 210,000,000 - 204,948,837 = 5,051,163 \text{ KRISTA}$$

This Gap Reserve of **5,051,163 KRISTA (2.41%)** ensures the network can continue reward emissions for decades. This gradual decay prevents security shocks and facilitates a smooth transition to a transaction-fee security model.

```
Supply Saturation Lifecycle:
[0] (Genesis) -> [17.07M] (Year 1) -> [32.71M] (Year 2) -> [72.25M] (Year 5) -> [119.03M] (Year 10) -> [204.95M] (Asymptote)
```

---

### 4.3. KTIP-0016 Model D (`45 / 35 / 20`) Cooperative Reward Split & KTIP-0015 `rewarddb`
Block rewards are split to incentivize separated Masternode finality/coordination, cooperative non-MN mining, and block production without creating UTXO bloat.

```
+-----------------------------------------------------------------------+
|             KTIP-0016 Model D Net Block Reward Pool (100%)            |
|        (93% of Gross Reward after 7% Epoch Treasury; Block 200+)      |
+-----------------------------------+-----------------------------------+
|      Masternode Pool (45%)        |   Mining + Proposal Pool (55%)    |
+-----------------+-----------------+-----------------+-----------------+
|   Passive MN    |  LLMQ Signers   | ADAM Committee  | Block Producer  |
|   Queue (10%)   | 1-Blk Lag (35%) | 10 Seats (35%)  |  Winner (20%)*  |
+-----------------+-----------------+-----------------+-----------------+
* PoW: 20% Coordinator + 100% nFees | PoS: 17% Staker (+nFees) + 3% Coord
  10 Equal Miner Seats (3.50% each): 5 Coin-Lock (17.5%) + 5 Free Entry (17.5%)
```

* **Classic PoW Bootstrap (Blocks 2–199)**: `100%` of the `93%` net pool (`15.81000000 KRISTA` per block in Period 0) goes to the block miner, supporting initial hash distribution and Masternode/Coin-Lock capital formation.
* **KTIP-0016 Model D Split (`UPGRADE_MODELD` at Block 200+ on Mainnet, Testnet, and Regtest)**: With unified Block-200 hybrid activation (`nStakeMinDepthV2 = 600` confs on Mainnet $\to$ Block 2+ coinbases stake from Block `#602+`; `nStakeMinDepthV2 = 30` on Testnet), the baseline **`45 / 35 / 20`** split is enforced over the `93%` net block pool (`15.81000000 KRISTA`/block, `45,532.80 KRISTA`/day at `2,880` blocks/day in Period 0). When active KTDIP3 Masternodes $M < 25$ (`MODEL_D_LLMQ_RAMP_MNS = 25` in `ComputeModelDNetSplits`), the effective Signer-Only LLMQ share scales linearly as $35\% \times \max(1, M) / 25$ (e.g., `1.40%` at $M \le 1$, `14.00%` at $M=10$, reaching the full `35.00%` at $M \ge 25$), and the unused difference (`35% - llmqEff`) shifts directly into the `10`-seat ADAM Miner Committee at **`0%` extra inflation** until `25` Masternodes are online:

| Net Pool Allocation | Share (`93%` Net) | Period 0 / Block (`15.81 KRISTA` Net) | Period 0 / Day (`2,880` Blocks) | Settlement Path (`rewarddb`) |
| :--- | :--- | :--- | :--- | :--- |
| **Passive Masternode** | **`10.00%`** | `1.58100000 KRISTA` | `4,553.28 KRISTA` | Accrued in `rewarddb` (`4.20 KRISTA` threshold) |
| **Signer-Only LLMQ Quorum** | **`35.00%`** | `5.53350000 KRISTA` (`35% / N`) | `15,936.48 KRISTA` | Accrued in `rewarddb` (`"KTLQ"` signers, 1-blk lag) |
| **ADAM Miner Committee (`10` Seats)** | **`35.00%`** (`17.5%` CL + `17.5%` Free) | `5.53350000 KRISTA` (`0.55335000` / seat) | `15,936.48 KRISTA` | Accrued in `rewarddb` (`!vAdamSolutions[i].empty()`) |
| **Block Producer (PoW / PoS)** | **`20.00%`** + `100%` `nFees` | `3.16200000 KRISTA` (`2.6877` + `0.4743` PoS) | `9,106.56 KRISTA` | PoW `20%` & PoS `17%` immediate; PoS Coord `3%` accrued |
| **Unclaimed LLMQ / Miner Slots** | `50%` Burn / `50%` Treasury | Dynamic | Dynamic | Burn immediate `OP_RETURN <"KTBRN">`; Treasury accrued |

1. **Masternode Passive Share (`10.00%` — `1.58100000 KRISTA`/block)**: Deterministically assigned via VRF seed modulo (`seed.GetUint64(0) % vActiveMns.size()` in `GetModelDPassiveMasternodePayee`), routed via `AppendDip3OrDirectPayment` to `dmn->state.scriptPayout` (honoring optional `nOperatorReward` bps split to `scriptOperatorPayout`), and accrued in `rewarddb`.
2. **Signer-Only LLMQ Quorum Share (`35.00%` — `5.53350000 KRISTA`/block)**: Divided equally across quorum slots (`35% / N`, e.g., `7.00%` = `1.10670000 KRISTA` each for `N=5` in Period 0) and accrued in `rewarddb` with a **1-block lag** (enforced from **Block `202+`** on Mainnet via `nPrevHeight > nAdamQuorumEnforcementHeight = 200`, or **`201+`** on Testnet/Regtest) strictly to members authenticated in `txPayee`'s hash-committed `"KTLQ"` `OP_RETURN` receipt (remainder to last signer only when `N/N` sign; **`0` LLMQ PoSe penalty** for non-signers, alongside **`-5`** PoSe recovery for verified `"KTLQ"` signers and the active signing Coordinator, and **`+5`** PoSe penalty ONLY for a missed primary Coordinator replaced on-chain). Unsigned quorum slots are forfeited (`50%` Burn + `50%` Accrued Treasury).
3. **ADAM 10-Seat Miner Committee Share (`35.00%` — `5.53350000 KRISTA`/block)**: Divided **equally** (`nPartSplitTotal / 10 = 3.50%` = `0.55335000 KRISTA` per solved seat in Period 0, **zero remainder** when `10/10` solve) across all **10 non-MN seats** (`5` Coin-Lock `250 KRISTA` [`17.50%`, `2.76675000 KRISTA`/block] + `5` Free Entry `0 KRISTA` [`17.50%`, `2.76675000 KRISTA`/block] with bidirectional spillover, whether solved by primary or same-track standby miners at $t \ge 60\text{s}$), and accrued in `rewarddb`. Unsolved seats forfeit `50%` to immediate `OP_RETURN <"KTBRN">` Protocol Burn (`BuildProtocolBurnScript`, permanently reducing `nMoneySupply` with zero UTXOs added) and `50%` to Accrued Developer Treasury (`rewarddb`).
4. **Block Producer / Coordinator Symmetry (`20.00%` — `3.16200000 KRISTA`/block + `100%` `nFees`)**: Paid immediately (`20% + nFees`) to the PoW Coordinator (`tx[0].vout[0]`, folding any matching `rewarddb` flush); on PoS/PoL blocks, split symmetrically into **`17.00%` Staker (`2.68770000 KRISTA`) + `100%` of `nFees`** (paid immediately in coinstake `tx[1]`, preserving self-renewing `1x–3x` PoL CLTV validity) and **`3.00%` Signing Coordinator (`0.47430000 KRISTA`)**, accrued in `rewarddb`.

#### 4.3.1. Hybrid Block Reward Dynamics (PoW vs. PoS/PoL) & KTIP-0015 `rewarddb`
* **PoW Blocks**: The Masternode Coordinator earns `20.00%` + `100%` `nFees` (`3.16200000 KRISTA` + `nFees` in Period 0) immediately in `tx[0].vout[0]`, while the `35.00%` (`5.53350000 KRISTA`) committee pool accrues equally among solved ADAM seats (`3.50%` = `0.55335000 KRISTA`/seat across `10` seats).
* **PoS / PoL Blocks**: Active under `UPGRADE_MODELD` from Block `200` with `nStakeMinDepthV2 = 600` confirmations on Mainnet (`PoS` live from Block `#602+`; `30` confirmations on Testnet) and live self-renewing **Proof-of-Lock (`PoL`, `1x–3x` stake weight multiplier)**, `CWallet::CreateCoinStake` scans all eligible UTXOs in `256`-item batches choosing top candidates via `IsBetterPoSKernelScore` (`src/kernel.cpp`), while `ThreadPoSCoordAuction` (`800 ms` default window, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2500` ms) selects the winning Coordinator/Staker pair. The winning Staker receives **`17.00%` (`2.68770000 KRISTA`) + `100%` `nFees`** directly in coinstake, the signing Coordinator accrues **`3.00%` (`0.47430000 KRISTA`)** in `rewarddb`, and the `35.00%` committee pool rewards solved ADAM seats (`3.50%`/seat).
* **KTIP-0015 Deterministic Accrued Reward Ledger (`rewarddb`)**: Active from Block `1` under `BASE_NETWORK`, `CRewardLedgerManager` (`<datadir>/rewarddb`) eliminates `~88–92%` of micro-reward UTXO bloat by accruing Passive MN, `"KTLQ"` LLMQ signer, ADAM committee miner, PoS Coordinator, and unclaimed-treasury shares by `scriptPubKey`. Accounts auto-flush natively inside coinbase (`tx[0]`) or coinstake (`tx[1]`) at zero claim fee upon reaching the emission-scaled threshold `max(0.01 KRISTA, GetBlockValue(max(2, H)) * 21 / 85)` (**`4.20000000 KRISTA`** in Period 0, decaying by `-2.15%` quarterly; `1/10` = `1.70000000 KRISTA` on Testnet/Regtest) or exceeding **`2,880` blocks (`24h` Mainnet; `60` Testnet; `20` Regtest)** of inactivity (`>= 0.0001 KRISTA` / `10,000` sat), while sub-dust balances (`< 10,000` sat) after **`259,200` blocks (`90d` Mainnet; `1,000` Testnet; `200` Regtest)** prune into `OP_RETURN <"KTBRN">`. Flushes are capped at **`16` outputs per block** (`nRewardMaxFlushesPerBlock = 16`) and selected deterministically with a **1-block lag** (`ledger(H-1)`) under starvation-free FIFO ordering (`(nFirstCreditHeight ASC, scriptPubKey ASC)` Tier 0 before `(nLastCreditHeight ASC, scriptPubKey ASC)` Tier 1), maintaining exact `L-1` satoshi conservation.

---

### 4.4. Developer Treasury
To fund protocol development and long-term ecosystem growth, the protocol implements a direct treasury allocation with dual governance custody:
* **Base Developer Treasury (`7.0%`)**: **7.0%** of the gross block reward (`1.19000000 KRISTA`/block in Period 0, `3,427.20 KRISTA`/day) is withheld from Block 2 onward and settled via **stateless `240`-block (`2h`) epoch payouts** (`nTreasuryPayoutInterval = 240` on Mainnet, `20` Testnet, `10` Regtest; `[2..240]` = `284.41 KRISTA`, and `285.60 KRISTA` per full `240`-block epoch in Period 0) to the Developer Fund Address (`KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP`).
* **Dual Cryptographic Custody (`nTreasuryGovernanceStartHeight = 200`)**: From Block `200` on Mainnet and Testnet (`100` on Regtest), spending any treasury UTXO requires **both** the `strTreasuryPubKey` ECDSA signature AND a $2/3$ BFT LLMQ quorum signature (`BLSDomain::LLMQ_TREASURY`), preventing unilateral fund movement by either foundation keys or validator cliques alone.

During Period 0 (Blocks `2–259,201`), a `17.00000000 KRISTA` gross block allocates `1.19000000 KRISTA` (`7.0%`) to the `240`-block epoch Base Treasury and leaves **`15.81000000 KRISTA`** (`93.0%` net pool) distributed as `100%` Miner in Blocks `2–199` and **KTIP-0016 Model D (`45 / 35 / 20`)** from Block `200+`: **`1.58100000 KRISTA` (`10%`) Passive MN + `5.53350000 KRISTA` (`35%`) Signer-Only LLMQ + `5.53350000 KRISTA` (`35%`) ADAM 10-Seat Miners (`0.55335000 KRISTA × 10` seats: `5` Coin-Lock [`17.5%`] + `5` Free Entry [`17.5%`]) + `3.16200000 KRISTA` (`20%`) Block Producer (`2.68770000 KRISTA` [`17%`] Staker + `0.47430000 KRISTA` [`3%`] Coordinator in PoS, plus `100%` `nFees`)**, with unclaimed LLMQ or empty-seat shares split `50%` immediate `OP_RETURN <"KTBRN">` Burn / `50%` Accrued Treasury (`rewarddb`).

---

## 5. Security & Cryptographic Analysis

### 5.1. Sybil Attacks, Strict 3-Tier Role Separation & Dual-Track Isolation
An attacker attempting to dominate validator selection, block proposal, or finality faces layered cryptographic and economic barriers under **KTIP-0016 (`v2.3.1.0+` / `v2.6.0.0`)**:
1. **Complete Isolation of Masternodes from Cooperative Mining**: `SelectAdamNodes` strictly excludes Active Masternodes (`4,200 KRISTA` collateral, KTDIP3) from `minerPool`. Masternodes govern $2/3$ BFT LLMQ block finality (`floor(2N/3)+1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`, with `< 5` MN bootstrap capping Coin-Lock fallback seats at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2`), Primary PoBLS Coordination (`SHA256D(adamSeed || "ADAM_MN_COORD_V6")` uniformly over matured Active MNs after `ADAM_VRF_KEY_MATURITY = 100` blocks), and `45s` XOR-ranked fallback coordination (`GetAdamFallbackCoordinatorCandidates` over Active MNs whenever $\ge 2$ MNs exist). Because every block requires a valid Coordinator signature and post-200 blocks enforce LLMQ finality / `"KTLQ"` receipts, non-Masternode Sybils cannot forge blocks or hijack finality regardless of miner-pool composition.
2. **10-Seat Dual-Track Committee Isolation (`5` Coin-Lock + `5` Free Entry) & Adaptive `HashX11KVS` Defense**: Under `ElectDualTrackValidators`, the `10`-seat ADAM miner committee allocates `5` seats (`17.5%`) to `250 KRISTA` Coin-Lock miners (`100+` confirmation inputs, max `1` tx/block, `1` output/tx) and `5` permanent permissionless seats (`17.5%`) to `0 KRISTA` Free Entry miners, with bidirectional spillover up to `10` seats. All miner registration outputs prepend `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` (binding Free Entry preimages under domain `"SYBILV4"`), while deprecated `10 KRISTA` PoW-Lock outputs are rejected unconditionally (`"bad-txns-powlock-deprecated"`). Attempting to flood Free Entry faces adaptive pool-scaled `HashX11KVS` PoW (`15–19` bits Mainnet, scaling to `16x` baseline work at `110+` keys), a `20`-block challenge freshness window (`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3`), a `240`-block lease (`ADAM_ZEROCOIN_POW_REG_PERIOD_V2`), and a `150`-key anti-eviction cap (`MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150`, tracked in reorg-safe `"adamregcache_v5"`). Whenever `>= 5` Coin-Lock miners exist, Free Entry representation cannot displace any of the `5` Coin-Lock seats (`nAdamThresholdModelD = 5`, relaxing down to `3` only after `120s+` stalls), and block proposal/finality still require an Active Masternode Coordinator (`ADAM_MN_COORD_V6`) plus $2/3$ BFT LLMQ quorum signatures.

### 5.2. Pre-computation and Nothing-at-Stake
* **Pre-computation**: Because ephemeral and operator BLS keys are derived deterministically or pinned on-chain and rotated only under strict cooldowns (`nProUpRegCooldownBlocks = 100`, `ADAM_VRF_KEY_MATURITY = 100`), nodes cannot pre-compute or grind tickets to skew the PoBLS lottery.
* **Nothing-at-Stake**: In conventional PoS, nodes can sign blocks on multiple forks at no cost. In KristaTech (`PoS + live self-renewing PoL [1x–3x]`), validating on competing forks requires solving physical `17`-algorithm `3`-permutation (`4,080` V12 permutations) PoW puzzles across at least $T$ ADAM committee seats plus securing $2/3$ BFT Masternode LLMQ certification, imposing real thermodynamic and collateral costs that mitigate nothing-at-stake attacks.

### 5.3. Double Block Signatures
Once `UPGRADE_MODELD` activates at Block `200` (`nStakeMinDepthV2 = 600` confirmations on Mainnet enabling live Cooperative PoS/PoL blocks from Block `#602+`; `30` confirmations on Testnet), block security is strictly enforced using two cryptographic signatures:

> [!IMPORTANT]
> **No Single-Signature PoS Blocks:** PoS blocks do not transition the network into a single-signature consensus model. To prevent consensus hijack or verification bypass, every PoS block must carry both signatures. Single-signature blocks (temporary or permanent) are strictly rejected by validating nodes under all circumstances.

1. **ADAM Coordinator Signature (`vAdamCoordinatorSig`)**: Validates that the Masternode Coordinator completed the `10`-seat cooperative committee election and puzzle aggregation.
2. **Staker Block Signature (`vchBlockSig`)**: Generated using the private key of the staking P2PKH/PoL UTXO, locking the transactions and coinstake to the block.

Validating nodes require both signatures to be valid alongside lag-1 `"KTLQ"` LLMQ certification, securing the chain against history-rewriting and consensus-hijacking attacks.

---

### 5.4. Node Modernization, Zero-OpenSSL & Defense-in-Depth (`v2.4.1.0`–`v2.6.0.0`)
With `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`), KristaTech builds upon the `v2.5.0.0` core infrastructure modernization and Security Audit Waves 1A–3C with full Qt6 desktop feature parity and KTIP-0013 P2P marketplace completion — all with **zero chain reset**:
* **Zero-OpenSSL Cryptographic Stack & Eclipse Defense:** Eliminates all OpenSSL runtime/build dependencies in favor of built-in constant-time primitives and modern OS/hardware CSPRNG (`GetStrongRandBytes`), paired with `-asmap` ASN bucketing, anchor connections (`anchors.dat`), netgroup-diverse eviction, persisted `mempool.dat`, BIP-155 `ADDRv2` (Tor v3/I2P/CJDNS; Tor v2 rejected), BIP-339 `WTXIDRELAY`, and BIP-330 `Erlay` set-reconciliation relay (`PinSketch32`).
* **Transaction Policies, Wallets & Sync Scalability:** Ships opt-in BIP-125 RBF, TRUC v3 / Pay-to-Anchor (`P2A`), `1P1C` package relay, static SQLite3 (`3.46.1`) + simultaneous daemon/RPC multi-wallet lifecycle (`WalletManager`) + lossless `migratewallet` (`0600` `.legacy.bak`, SHA-256 parity, `PRAGMA integrity_check`), BIP-84/86 Taproot spendability & BIP-380..390 descriptors, HWI external signer (`-signer`, `--stdin signtx`, `30s` timeout, `4 MiB` cap, POSIX-only), BIP-352 Silent Payments (`ktsp1q...`), BIP-157/158 compact block filters, `-prune` / BIP-159, `MuHash3072` / `-coinstatsindex`, tri-state AssumeUTXO, height-gated emergency liveness (`Mainnet #12165`, `>= 300s -> 2 -> 1 -> 0`) and LLMQ mid-epoch turnover fallback (`Mainnet #16600`), and automatic `rewarddb` unindexed crash-ahead startup unwinding.
* **Qt6 GUI Waves 2A/2B, KTIP-0013 P2P Marketplace & Coin-Lock Hygiene (`v2.6.0.0`, `Proto 71013`):** Delivers native Qt6 UI for BIP-352 Silent Payments (Receive/Send/Scan), lossless BDB-to-SQLite3 migration, Block Pruning, AssumeUTXO (`verifytxoutset` pre-audit before `loadtxoutset`), public-only Output Descriptors & HWI External Signer configuration, and the 3-tab **`SharedMNOffersWidget`** marketplace (`Open Offers` with One-Click Join -> `shmnjoin`, `Active Shared MNs`, `Sessions & Requests` with Accept & Add / Cancel -> `shmnocancel`) backed by `<datadir>/sharedmn_offers.dat` (`KTSM` v1 binary) and `14` `sharedmn` RPC subcommands (`src/rpc/sharedmn.cpp`). Wallet Core RPC adds explicit `"abandoned"` boolean reporting when `confirms == 0`, fee-only self-send visibility in `ListTransactions`, automatic abandonment of expired unconfirmed pure self-send `TX_ADAM_COINLOCK` transactions via `CWallet::SweepExpiredCoinLockRegistrations`, and `IsCoinLockStaggerTurn` in `AutoRegisterMiner`.

---

## 6. Conclusion

The KristaTech blockchain protocol (`v2.6.0.0` on `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) presents a cooperative hybrid consensus architecture that resolves structural limitations of legacy PoW and PoS networks. By consolidating consensus upgrades into 3 clean epochs (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`), enforcing KTIP-0016 strict 3-tier role separation (`0 -> 250 -> 4,200 KRISTA`), and shipping KTIP-0013 trustless shared Masternodes (`OP_CTV + MuSig2 + BIP-371 PSBT + Instant N-of-N Coop Exit + shmnoffer/shmnjoin/shmnocancel` marketplace persisted in `sharedmn_offers.dat`), KristaTech isolates $2/3$ BFT LLMQ finality and PoBLS Coordination among Masternodes (`45%` net pool + `3%` PoS Coordinator, with `M < 25` ramp-in) from `10`-seat cooperative multi-algorithm mining (`35%+` across `5` Coin-Lock + `5` Free Entry seats) and block production (`20%` + `100%` fees, enhanced by best-kernel UTXO selection and Unified Coordinator PoS Auction). Quorum-resilient standby handover (`45s -> 60s -> 120s`, plus `>= 300s` emergency liveness from `#12165` and `#16600` LLMQ turnover fallback), zero-OpenSSL modern Bitcoin-class P2P/wallet/descriptor/Erlay/Silent-Payments infrastructure hardened across Security Audit Waves 1A–3C with Qt6 GUI Waves 2A/2B, `CWallet::SweepExpiredCoinLockRegistrations`, BIP-324 encrypted transport, Sentry relay protection, and the gasless declarative MESCAL language (compiling cleanly to CScript and Taproot) ensure deterministic security and liveness, while the 210 Million emission model (`2.15%` quarterly decay) and KTIP-0015 `rewarddb` ledger provide a sustainable, UTXO-hygienic foundation for decentralized applications.

---

## 7. References

1. Nakamoto, S. (2008). "Bitcoin: A Peer-to-Peer Electronic Cash System."
2. Micali, S., Rabin, M., & Vadhan, S. (1999). "Verifiable Random Functions." *Proceedings of the 40th Annual Symposium on Foundations of Computer Science (FOCS)*.
3. Wood, G. (2014). "Ethereum: A Secure Decentralised Generalised Transaction Ledger."
4. Boneh, D., Gentry, C., Lynn, B., & Shacham, H. (2003). "Aggregate and Verifiable Signatures from Bilinear Maps." *Journal of Cryptology*.
5. Maymounkov, P., & Mazieres, D. (2002). "Kademlia: A Peer-to-Peer Information System Based on the XOR Metric." *International Workshop on Peer-to-Peer Systems*.
