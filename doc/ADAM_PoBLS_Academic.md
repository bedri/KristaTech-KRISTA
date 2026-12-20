# ADAM + PoBLS: Role-Separated 3-Tier Cooperative Consensus, Ultrametric BLS Proposer Fallback, and Witness-Isolated BFT Quorum Finality

**Protocol Baseline:** `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, Consolidated 3-Epoch `UpgradeIndex`: `BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`)  
**Document Type:** Standalone Consensus & Security Research Paper (`doc/ADAM_PoBLS_Academic.md`)  
**Keywords:** Byzantine Fault Tolerance, 3-Tier Role Separation, Cooperative Hybrid Consensus, Proof-of-BLS, Ultrametric Distance, BLS12-381 Aggregate Signatures, Witness Isolation, Hash-Committed KTLQ Receipts, Deterministic Accrued Reward Ledger (`rewarddb`), Anti-Equivocation, Partial Synchrony.

---

## Abstract

Hybrid Proof-of-Work / Proof-of-Stake (PoW/PoS) blockchains aim to preserve the external thermodynamic security floor of PoW alongside fast deterministic finality and stake alignment, yet frequently remain exposed to pool centralization, adaptive leader Denial-of-Service (DoS), entropy grinding, witness malleability, UTXO bloat, and non-malleable deadlock under partial synchrony. We present a comprehensive formal specification and security proof framework for the integrated **ADAM (A Decentralized Approach Model)** and **PoBLS (Proof of BLS)** consensus architecture deployed in **KristaTech (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`)** under a consolidated 3-epoch `Consensus::UpgradeIndex` state machine (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`).

Our protocol separates consensus authority cleanly across three non-overlapping tiers (`0 -> 250 -> 4,200 KRISTA`) and three coupled cryptographic subsystems: (i) **Strict 3-Tier Role Separation & Dual-Track Cooperative Mining (ADAM / KTIP-0016)**, excluding deterministic `KTDIP3` collateralized masternodes (`4,200 KRISTA`) strictly from the ADAM miner committee (`SelectAdamNodes` removes `masternodeKeys` from `minerPool`, with inactive/PoSe-banned MN owner keys also excluded in `GetAdamMinerPoolSnapshot` at `nAdamQuorumResilienceHeight = 16600` Mainnet / `1` TN-RT) so masternodes perform exclusively BFT quorum signing, passive selection, and uniform matured Coordinator election (`SHA256D(adamSeed || "ADAM_MN_COORD_V6")`, `100`-block VRF key maturity), while isolating a **`10`-seat** cooperative miner committee (`5` `Coin-Lock` `250 KRISTA` CLTV + `5` permanent `Free Entry` `0 KRISTA` seats with bidirectional spillover, threshold $T = 5$ relaxing after `120s` to $T_{\min} = 3$, and under **Stage 4 Emergency Liveness** at `nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` TN-RT relaxing after `EMERGENCY_LIVENESS_TIMEOUT_SECS = 300` down to `0` [`300s -> 2`, `360s -> 1`, `420s+ -> 0`], deprecating legacy `10 KRISTA PoW-Lock` via `"bad-txns-powlock-deprecated"`) behind mandatory `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` key pinning and adaptive `15–19`-bit `HashX11KVS` Sybil gates; (ii) **Stateless 4,080-Permutation Multi-Algorithm Work & Ultrametric PoBLS Fallback**, evaluating 3-permutation chains across $17$ single-pass hash functions over $\mathbb{Z}_{2^{256}}$ with bijective odd coprime multipliers while ranking stalled block recovery across $(\{0,1\}^{256}, \oplus)$ XOR distances over Active Masternodes (`GetAdamFallbackCoordinatorCandidates` when $\ge 2$ MNs exist); and (iii) **Witness-Isolated BFT Long-Living Masternode Quorums (LLMQs) & Deterministic Accrued Settlement (`rewarddb`)**, scaling dynamic BFT committees ($N_Q \in \{5, 9, 11, 15\}$, threshold $\lfloor 2N_Q/3 \rfloor + 1$ via `BuildDeterministicQuorum`, mid-epoch turnover top-up at `16600+` Mainnet / `1+` TN-RT when snapshot survivors `< 5`, `< 5`-MN bootstrap fallback capped at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2`) emitting flat 99-byte O(1) compact BLS12-381 certificates (`0x02`/`0x03`), enforcing `10`-context BLS12-381 domain separation, `25s` anti-equivocation guards, `15s` slot settle windows, `90s` unmined-lock expiry, permanent exclusion of `vQuorumSig` from `CBlockHeader::GetHash()`, lag-1 `"KTLQ"` `OP_RETURN` receipts (`202+` on Mainnet via `nPrevHeight > nAdamQuorumEnforcementHeight`, `201+` on Testnet/Regtest via `UPGRADE_MODELD + 1` / `IsModelDActive(nHeight - 1)`), and KTIP-0015 `rewarddb` deferred settlement (`4.20000000 KRISTA` Period 0 threshold, `16` flushes/block, `'U'` undo auto-unwind). We formalize ten security and liveness theorems proving 3-tier role-capture and Sybil safety, non-malleability, livelock freedom, zero financial incentive for censorship under KTIP-0016 Model D (`45/35/20` steady state for $M \ge 25$: `10%` Passive MN, `35%` Signer-Only LLMQ scaling as $35\% \cdot \max(1, M)/25$ when $M < 25$ with the unused fraction shifted 1:1 to ADAM, `35%` 10-seat ADAM miners, `20%` Producer [`17%` PoS Staker + `3%` Coordinator]), and bounded-time block finality under up to $7$ committee omissions pre-`12165` Mainnet (and total non-MN miner outage once Stage 4 Emergency Liveness is active at `12165+` Mainnet / `1+` TN-RT) and $\le \lfloor (N_Q - 1)/3 \rfloor$ Byzantine quorum faults.

---

## 1. Introduction

Consensus protocols operating over public peer-to-peer networks must simultaneously satisfy **Safety** (no two honest nodes finalize conflicting prefixes), **Liveness** (valid transactions enter finalized blocks within bounded post-synchrony delay), **Fairness / Censorship Resistance** (honest validators are neither evicted without fault nor economically starved), and **Sybil / Grinding Resilience** under open identity creation [1, 2, 7].

Single-paradigm architectures encounter structural bottlenecks when pushing all four properties simultaneously. Nakamoto PoW [1] prevents Sybil dominance through physical work but provides only probabilistic finality and induces industrial ASIC/pool centralization. Pure PoS and committee-based BFT protocols [2, 9, 10] eliminate hash-energy concentration and provide instant finality, yet remain sensitive to nothing-at-stake simulation over deep forks [5] and pre-schedule leader targeting when block proposers are known ahead of their slots. Earlier masternode systems [3] introduced two-tier collateralized quorums, while hybrid designs that permit masternodes to simultaneously occupy PoW mining seats blur finality accountability with cooperative work production and fragment upgrade state across dozens of overlapping activation flags.

### Contributions

We establish the complete consensus design and formal threat analysis of **ADAM + PoBLS (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`)** across six contributions:

- **C1 (Consolidated 3-Epoch State Machine & Strict 3-Tier Role Separation):** We collapse historical upgrade flags into a minimal **3-epoch `Consensus::UpgradeIndex`** (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`) and formalize **KTIP-0016** 3-tier role separation (`0 -> 250 -> 4,200 KRISTA`): Active Masternodes (`4,200 KRISTA`) are excluded from `minerPool` (`SelectAdamNodes`, with inactive/PoSe-banned MN owner keys excluded in `GetAdamMinerPoolSnapshot` at `nAdamQuorumResilienceHeight = 16600` Mainnet / `1` TN-RT) and govern Coordinator election (`ADAM_MN_COORD_V6`) and LLMQs exclusively, legacy `10 KRISTA PoW-Lock` is retired (`"bad-txns-powlock-deprecated"`), and `ElectDualTrackValidators` bounds the `10`-seat ADAM miner committee (`5 Coin-Lock + 5 Free Entry` with bidirectional spillover, $T = 5 \to T_{\min} = 3$, relaxing to `0` under Stage 4 Emergency Liveness at `300s+` from `12165+` Mainnet / `1+` TN-RT, Free Entry cap `150`) so Free-Entry Sybils cannot displace Coin-Lock quota seats and non-MN miners hold zero Coordinator/LLMQ finality power (*Theorem 3*).
- **C2 (10-Domain BLS12-381 Key Pinning, Witness Isolation & `"KTLQ"` Receipts):** We analyze cold/hot `KTDIP3` (`evodb`) separation alongside non-MN `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` registration commitments (`Coin-Lock` and `"SYBILV4"` Free Entry under `BASE_NETWORK`), proving rogue-key immunity, cross-context non-replayability, seed non-grinding, immunity against post-hash header malleability via `SER_GETHASH` witness exclusion, and witness-malleability-free lag-1 signer attribution via hash-committed 99B `"KTLQ"` `OP_RETURN` receipts (`202+` Mainnet / `201+` TN-RT (`IsModelDActive(nHeight - 1)`)) validated strictly from `H-2` DIP3 state and `H-1` header hash (*Theorems 4 and 5*).
- **C3 (Stateless 4,080-Permutation Coprime Hash Chain):** We specify KRISTA's deterministic header/puzzle chaining over $17$ single-pass hash algorithms (`kUniformAlgos`, excluding asymmetric `X11KVS`), proving exact bijectivity and zero entropy loss modulo $2^{256}$ across $M = 10$ rounds (*Theorem 1*).
- **C4 (Cache-Independent PoBLS XOR Ultrametric & Dual-Sig Cooperative PoS):** We prove uniform $1/N_{\text{fb}}$ proposer fairness in $(\{0,1\}^{256}, \oplus)$ over `GetAdamFallbackCoordinatorCandidates` (Active MNs whenever $\ge 2$ MNs exist) (*Theorem 2*), formalize the `2,500 ms` PoW/PoS slot-opening alternation (`ADAM_SLOT_PRIORITY_WINDOW_MS`), Best-Kernel UTXO scanning (`STAKE_SCAN_BATCH_SIZE = 256`, `MAX_BEST_STAKE_CANDIDATES = 4`, `IsBetterPoSKernelScore`), and Unified Coordinator PoS Auction (`ThreadPoSCoordAuction`, `800 ms` default window, `POSCOORDREQ`/`POSCOORDSIG` with `32/15s` peer and `64/15s` `/16` subnet limits) guarded against dual-branch proposals via `ActiveProposalGuard` and mandatory two-signature PoS validation (`vAdamCoordinatorSig` + `vchBlockSig`) (*Algorithm 2, Theorems 6 and 9*).
- **C5 (Anti-Equivocation State Machine with Unmined-Lock Recovery):** We specify `ComputeQuorumProposalSlot` and `AllowQuorumSignature`, demonstrating how `25s` equivocation guards, `15s` settle delays, `mapCoordProposals`, and **`QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90`** prevent permanent quorum livelock if an earlier certified block remains unmined while preserving BFT safety per height (*Algorithm 3, Theorem 7*).
- **C6 (Quorum Resiliency, `rewarddb` Deferred Settlement & `45/35/20` Anti-Censorship Economics):** We model empty-vector placeholders, `3,000 ms` ADAM / `1,000 ms` LLMQ grace windows, late `QUORUMSIGSHARE` tip collection + `BroadcastLateQuorumSigIfNeeded` + `BuildBestPrevBlockQuorumSignature` disjoint `0x02` BLS merging, `5s` R35-1 & `"KTLQ"` omission vetoes (`>= 90s` gap bypass), $t \ge 60\text{s}$ same-track standby handover, $t \ge 120\text{s}$ threshold relaxation (`5 -> 3`), **Stage 4 Emergency Liveness** (`nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` TN-RT, `EMERGENCY_LIVENESS_TIMEOUT_SECS = 300`: `300s -> 2`, `360s -> 1`, `420s+ -> 0` with `< 3` non-MN miners allowed when an active MN Coordinator exists), **`nAdamQuorumResilienceHeight = 16600` (Mainnet; `1` TN-RT)** mid-epoch LLMQ turnover top-up + inactive MN exclusion, updated Proof-of-Service (PoSe) scoring (`-5` `"KTLQ"`/active Coord, `+5` ONLY missed primary Coord, `0` LLMQ non-signer, `nPoseReviveCooldownBlocks = 120`), KTIP-0015 `rewarddb` deferred settlement (`4.20 KRISTA` Period 0 threshold, `16`/block FIFO, `'U'` undo auto-unwind), and KTIP-0016 Model D payouts (`45/35/20`: `10%` Passive MN + `35%` Signer-Only LLMQ + `35%` ADAM miners + `20%` Producer), proving $\Delta \Pi \le 0$ for censoring coordinators and conditional bounded-time liveness (*Theorems 8 and 10*).

### Organization

Section 2 defines the network, cryptographic, and threat models, the consolidated 3-epoch `UpgradeIndex` state machine, and authoritative `v2.6.0.0` (`71013`) parameters. Section 3 details Sybil-hardened registration (`0 -> 250 -> 4,200 KRISTA`) and BLS12-381 key pinning. Section 4 specifies the ADAM VRF seed chain, uniform Masternode Coordinator VRF, and 10-seat Dual-Track election. Section 5 derives the multi-algorithm hashing chain. Section 6 formalizes PoBLS fallback and Cooperative PoS co-signing. Section 7 presents dynamic BFT LLMQs, witness isolation, and anti-equivocation. Section 8 establishes placeholder resiliency, KTIP-0015 `rewarddb` settlement, PoSe fairness, and Theorems 3–10. Section 9 compares KRISTA against prior protocols, reviews synchrony boundaries, and concludes.

---

## 2. System, Timing, Cryptographic, and Adversary Model

### 2.1. Partial Synchrony and P2P Timing Discipline

Consensus nodes execute over an open peer-to-peer mesh (supporting BIP-324 v2 encrypted transport and BIP-152 `wtxid` compact blocks) governed by **partial synchrony** [7]: prior to an unknown Global Stabilization Time ($\text{GST}$), network partitions or adversarial message delays may temporarily exceed protocol timers; after $\text{GST}$, honest messages propagate across connected honest peers within unknown-to-adversary bounded delay $\Delta$. Target spacing is `nTargetSpacing = 30 s` (`10 s` on Regtest), aligned on `TimeProtocolV2` `15`-second boundary slots (`UPGRADE_MODELD = 200`). Consensus safety (*Theorems 3–7*) relies solely on cryptographic assumptions and threshold arithmetic, remaining invariant even under full asynchrony; liveness (*Theorem 10*) holds whenever $\Delta$ respects slot escalation timeouts ($15\text{s}$ settle / $30\text{s}$ fallback / $45\text{s}$ handover budgets).

### 2.2. Cryptographic Assumptions

Under security parameter $\lambda = 128$:
1. **Hash Random Oracles (ROM):** $\text{SHA256D}$, `HashX11KVS` (`7`-level `127`-branch recursive CPU registration hash), and all $17$ single-pass functions in `kUniformAlgos` are modeled as independent collision- and preimage-resistant random oracles.
2. **Pairings & Proof-of-Possession:** BLS12-381 (`supranational/blst`, $\mathbb{G}_1$ public keys `48 B`, $\mathbb{G}_2$ signatures `96 B`, pairing $e: \mathbb{G}_1 \times \mathbb{G}_2 \rightarrow \mathbb{G}_T$) satisfies co-CDH hardness; rogue-key cancellation is precluded via explicit PoP (`BLS_POP_..._KRISTA_DIP3_POP_V1_` and `OP_2DROP` miner PoP) and domain separation across 10 disjoint tags [8].
3. **Standard Signatures:** Transaction inputs (including SegWit BIP-141/143/144/173 and Taproot BIP-341/350) and PoS block signatures (`vchBlockSig`) use `secp256k1` (`VerifyStrictDER`, enforcing canonical BIP66 low-S encoding).

### 2.3. Threat Model

Adversary $\mathcal{A}$ runs in Probabilistic Polynomial Time (PPT), may corrupt arbitrary subsets of non-masternode ADAM miner seats (all `5` Free-Entry seats or up to all `10` miner seats, subject to `250 KRISTA` Coin-Lock capital/maturity rules and `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` in $<5$-MN bootstrap LLMQs) plus at most a strict Byzantine minority $f \le \lfloor (N_Q - 1)/3 \rfloor$ of active `4,200 KRISTA` LLMQ masternodes, and may:
- Spawn arbitrary uncollateralized `0 KRISTA` Free-Entry Sybil keys within adaptive `15–19`-bit `HashX11KVS` puzzle limits and `150`-key caps;
- Submit malformed, unpinned, deprecated `10 KRISTA PoW-Lock`, or conflicting `ProRegTx` / miner registration scripts;
- Delay, censor, or selectively omit honest committee solutions or `H-1` quorum signature shares when acting as Coordinator $C^*$;
- Attempt equivocating `PROPOSEBLOCK` (`qblockprop`) proposals within a slot, cross-domain signature replays, witness permutations to induce competing block hashes, or costless fork staking.

We exclude supermajority compromise ($\ge \lceil 2N_Q/3 \rceil$ corrupted LLMQ masternodes) and ROM/co-CDH breaks outside probability $\text{negl}(\lambda)$.

### 2.4. Consolidated 3-Epoch `Consensus::UpgradeIndex` State Machine

To eliminate combinatorial upgrade drift while maintaining **zero chain reset** (Genesis hash `0x00000d7b4d97465272fa0873f3dd993ff58078430b1a2e944474c5c18565b86a`, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` strictly preserved), `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) consolidates the historical `22 -> 15` upgrade flags (`src/consensus/params.h`, `src/consensus/upgrades.cpp`, `src/chainparams.cpp`) into **exactly three `UpgradeIndex` epochs**:

1. **`BASE_NETWORK` (`"Base"`, `NetworkUpgrade::ALWAYS_ACTIVE = 0`):** Base network rules plus permanent Block-1 rules (`nHeight >= 1` directly across Mainnet, Testnet, and Regtest): SegWit/Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` compact blocks), UTXO Hygiene (`OP_RETURN <"KTBRN">` zero-UTXO burn, `240`-block epoch base treasury on Mainnet [`20` Testnet, `10` Regtest]), Adaptive Registration PoW (`HashX11KVS`, `15–19` bit Mainnet / `12–16` Testnet / `8–12` Regtest, `20`-block challenge freshness, `240`-block lease, cap 150), `KTDIP3` Deterministic Masternodes (`protx`, `v3` multi-payee `1..5` payees $\ge 2000$ bps, `MAX_PROTX_PAYLOAD_SCRIPT_SIZE = 2048`, BLS12-381), KTIP-0013 Trustless Shared Masternodes (`OP_CTV`, `MuSig2`, BIP-371/373 PSBT, Instant N-of-N Coop Exit with `COOP_EXIT_SEQUENCE = 0xfffffffd`, P2P `shmnoffer` `71011` / `shmnjoin` & `shmnocancel` `71013`), and KTIP-0015 Deterministic Accrued Reward Ledger (`rewarddb`, crash-ahead `'U'` undo auto-unwind since `v2.5.0.0`).
2. **`UPGRADE_MODELD` (`"ModelD"`, activation height `200` on Mainnet, Testnet, and Regtest):** Unified Block-200 Hybrid Transition Epoch absorbing PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2 (`15s` slots), P2PKH block signatures, Stake Min Depth v2 (`600` confs Mainnet $\rightarrow$ PoS live at `#602+` from Block 2 first coinbase; `30` Testnet; `2` Regtest), `10`-seat ADAM/PoMBL cooperative mining, PoBLS coordinator handover, and KTIP-0016 Model D (`45/35/20`) economics. Lag-1 `"KTLQ"` LLMQ quorum receipts auto-activate at `UPGRADE_MODELD + 1` (`201`) via `IsModelDActive(nHeight - 1)` (with Mainnet's `nAdamQuorumEnforcementHeight = 200` enforcing block `vQuorumSig` from `201+` and `"KTLQ"` receipts from `202+`; `nAdamQuorumEnforcementHeight = 0` on Testnet/Regtest and `nTreasuryGovernanceStartHeight = 200` on Mainnet/Testnet [`100` Regtest]). Two height-gated liveness/resilience refinements activate cleanly atop `UPGRADE_MODELD`: `nAdamEmergencyLivenessHeight = 12165` Mainnet (`1` Testnet/Regtest) and `nAdamQuorumResilienceHeight = 16600` Mainnet (`1` Testnet/Regtest).
3. **`UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NetworkUpgrade::NO_ACTIVATION_HEIGHT = -1`):** Standard test/upgrade harness placeholder.

> *Historical Note:* Previous pre-`v2.3.1.0` `UpgradeIndex` enum entries (`UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, `UPGRADE_POMBL`) are no longer enum entries in `Consensus::UpgradeIndex`, having been folded deterministically into `BASE_NETWORK` or `UPGRADE_MODELD`.

### 2.5. Authoritative Consensus & Timing Parameters (`v2.6.0.0` / `71013`)

| Category | Parameter / Constant | Mainnet Value | Consensus / Security Role |
| :--- | :--- | :--- | :--- |
| **Version & Epochs** | `PROTOCOL_VERSION`, `MIN_PEER_PROTO_VERSION`, `UpgradeIndex` | `71013`, `71012` (`71011` `shmnoffer`, `71013` `shmnjoin`/`shmnocancel`), `{0, 200, -1}` | `BASE_NETWORK (0)`, `UPGRADE_MODELD (200)`, `UPGRADE_TESTDUMMY (-1)`; `"KTLQ"` `202+` Mainnet (`201+` TN/RT) |
| **Difficulty & Shift** | `powLimit`, `nAdamDifficultyShiftV2` | `(~0) >> 20`, `6` | `0x1e0ffff0` (`~30s` blocks); $\text{scaledTarget} = \min(\text{Target} \ll 6, \text{powLimit})$ |
| **3-Tier Role Quotas** | `ADAM_MODELD_MINERS_COUNT`, `(Coin-Lock, Free)` | `10`, `(5, 5)` | Static-asserted `5 + 5 == 10`; MNs strictly excluded from `minerPool`; `10 KRISTA` PoW-Lock removed |
| **ADAM Thresholds** | `nAdamThresholdModelD`, `ADAM_MODELD_MIN_RELAXED_THRESHOLD`, `nAdamEmergencyLivenessHeight` | `5`, `3`, `12165` (`1` TN/RT) | `5`-of-`10` baseline (`3` TN), `120s+` -> `3`, `300s+` (`12165+`) -> `2/1/0` (`300s/360s/420s+`) |
| **Quorum Resilience** | `nAdamQuorumResilienceHeight` | `16600` (`1` TN/RT) | Mid-epoch LLMQ turnover top-up (`< 5` survivors) + inactive/PoSe-banned MN owner exclusion |
| **Coordinator & VRF** | `ADAM_VRF_KEY_MATURITY`, `nProUpRegCooldownBlocks`, `ADAM_MN_COORD_V6` | `100` blks, `100` blks, `100%` MN | Uniform over matured Active MNs ($\text{SHA256D}(\text{Seed} \mathbin{\Vert} \texttt{"ADAM\_MN\_COORD\_V6"})$); `45s` MN fallback if `>= 2` MNs |
| **Grace & Slot Timers** | `ADAM_SOLUTION_GRACE_WINDOW_MS`, LLMQ sig grace (`40 x 25 ms`), `ADAM_SLOT_PRIORITY_WINDOW_MS` | `3,000 ms`, `1,000 ms`, `2,500 ms` | Collects full 10/10 solutions & extra LLMQ shares; `2.5s` PoW/PoS slot alternation + `800 ms` PoS coord auction |
| **Escalation Schedule** | Fallback Coord / Standby / Relax / Emergency | `45s` (`30s`) / `60s` (`30s`) / `120s` (`60s`) / `300s` (`60s`) | `3` pre-emergency floor; `0` emergency floor (`12165+` MN / `1+` TN-RT); PoS depth `600` (`#602+`) |
| **LLMQ Guard State** | `EQUIVOCATION_GUARD` / `SLOT_SETTLE` / `UNMINED_LOCK_EXPIRY` / `LLMQ_FALLBACK_COIN_LOCK_CAP` | `25s` / `15s` / `90s` / `2` | Slot-aligned anti-equivocation + deadlock recovery; `< 5`-MN bootstrap caps CL at `2` |
| **Liveness, PoSe & `rewarddb`** | `MAX_ADAMSOL_SYNC_PER_PEER`, `5s` vetoes, PoSe, `rewarddb` threshold | `32` msgs, `5s`/`90s`, `-5` / `+5` / `0`, `4.20 KRISTA` | `-5` `"KTLQ"`/Coord, `+5` ONLY missed primary Coord, `0` LLMQ non-signer (`120` revive); `16` flushes/blk |

---

## 3. Sybil-Hardened Identity, Registration, and BLS12-381 Key Pinning

Consensus participation binds every identity strictly to UTXO/`evodb` state and cryptographic keys (`src/evo/deterministicmns.cpp`, `src/adam/adam_registration.cpp`, `src/crypto/bls.cpp`), operating without legacy in-memory `mnodeman` voting or legacy MN heartbeat pings:

### 3.1. KTDIP3 Deterministic Masternodes (`BASE_NETWORK`)

Active Masternodes lock `4,200 KRISTA` unspent and register via special transaction `ProRegTx` (`nVersion == 2`, mandatory `blsPoP`, compressed `pubKeyOwner`), maintaining service endpoints via `ProUpServTx`, key rotations via `ProUpRegTx` (`nVersion == 2`), and operator revocations via `ProUpRevTx`. Hot-node operators hold **strictly `blsPubKeyOperator`** without access to cold collateral funds (`pubKeyOwner`). Two cooldowns protect identity stability:
- `consensus.nProUpRegCooldownBlocks = 100` (`bad-proupreg-cooldown` enforced via `nOperatorKeyHeight`) throttles operator BLS key rotations;
- `consensus.nPoseReviveCooldownBlocks = 120` (`12` on Testnet/Regtest) prevents instant PoSe ban cycling.

All `KTDIP3` signatures (`ADAM_VRF`, `ADAM_COORD`, `LLMQ_BLOCK`, `POS_COORD_REQ`, etc.) verify via `VerifyDip3OperatorBLS` strictly requiring **empty `ecdsaSig`** (`SignBLSOperatorOnly`), failing closed on banned (`IsPoSeBanned`) or revoked state. Under KTIP-0016 3-tier separation, `SelectAdamNodes` filters `masternodeKeys` strictly out of `minerPool`, reserving `KTDIP3` masternodes exclusively for BFT LLMQs, Passive MN selection, and PoBLS Coordinator coordination.

### 3.2. Two-Track Miner Registration, BLS+PoP Pinning, and `10 KRISTA` PoW-Lock Deprecation

Under `BASE_NETWORK` (`nHeight >= 1`), every non-MN miner registration output (`Coin-Lock` `250 KRISTA` or `Free Entry` `0 KRISTA`) MUST prepend `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP`, enforced identically across `AcceptToMemoryPoolWorker`, `CheckBlock`, `CheckInputs`, and `ExtractBlockMinerRegEntries` (`CheckRegistrationBlsBinding` rejects missing prefixes [`bad-txns-minerreg-missing-bls`], invalid Proof-of-Possession [`bad-txns-minerreg-bls-pop`], and keys bound to another owner [`bad-txns-minerreg-dup-bls`]). Validated registrations persist in LevelDB `"adamregcache_v5"` and pin `(blsPubKey, nHeight, blockHash)` inside fork-aware `CAdamBlsPinCache` (`"adampinstate_v4"` via `PinBLSPubKey` + `MakeActiveChainPinPredicate`, automatically invalidating orphaned-branch key bindings on reorg). `VerifyAdamOrDip3Signature` enforces signing **solely with the registration-pinned BLS key**, removing attacker choice over keypairs at signing time.

**Deprecation of `10 KRISTA` Funded `PoW-Lock`:** Under KTIP-0016 (`v2.6.0.0`), the intermediate `10 KRISTA` Funded `PoW-Lock` track is unconditionally retired: any non-coinbase/non-coinstake transaction containing a non-zero `MatchPoWLockRegistration` output (or non-sentinel input) is rejected across `CheckTransaction` (`src/consensus/tx_verify.cpp`), `AcceptToMemoryPoolWorker`, `CheckBlock`, and `ConnectBlock` with `"bad-txns-powlock-deprecated"`, while `ExtractBlockMinerRegEntries` ignores any non-zero PoW-Lock entry (`MatchPoWLockRegistration` is retained exclusively for `0 KRISTA` Free Entry `IsZeroCoinPoWTransaction`).

| Identity / Registration Tier | Consensus Role / Track | Capital Lock & Rate Limits | Puzzle & Preimage Binding | Maturity, Freshness & Lease | Coordinator Role |
| :--- | :---: | :--- | :--- | :--- | :---: |
| **KTDIP3 Masternode** | Finality & Coord Only (excluded from `minerPool`) | `4,200 KRISTA` unspent; DIP3 v2 `ProRegTx` | `blsPoP` (`PROTX_POP` DST) | `100` blks VRF maturity; perpetual while valid | **Primary (`ADAM_MN_COORD_V6`) & `45s` Fallback** (`100%` when MN $\exists$) |
| **Coin-Lock (`lock`)** | ADAM Miner Track 0 (`5` seats, `17.5%` net) | `250 KRISTA` CLTV; `100+`-conf inputs; max `1`/tx, `1`/blk | `<blsPubKey><blsPoP>OP_2DROP`; `33B` compressed pk | `100` blks VRF maturity; `2,880+` blks (`100` TN/RT post-Model D) | Cold-start fallback only (`0` MNs) |
| **Free Entry (`Zero-Coin PoW`)** | ADAM Miner Track 1 (`5` seats, `17.5%` net) | `0 KRISTA` (`0x01:0` sentinel); max `1`/tx & `1`/blk; `150`-key cap | `<blsPubKey><blsPoP>OP_2DROP`; adaptive `HashX11KVS` (`15–19` bit Mainnet) over $\texttt{"KRZC"} \mathbin{\Vert} H(\text{chal} \mathbin{\Vert} \text{blsPk}) \mathbin{\Vert} \text{pk} \mathbin{\Vert} \texttt{"SYBILV4"} \mathbin{\Vert} \text{LE32(nonce)}$ | `20`-blk challenge freshness (`18` mempool); `240`-blk lease (`50` TN/RT post-Model D) | Last-resort cold-start only (`0` MNs, `0` CL/Boot) |

On Mainnet, `GetAdaptiveZeroCoinPoWLimit` scales `0 KRISTA` Free Entry registration difficulty dynamically from `15` leading zero bits baseline (`12` Testnet, `8` Regtest) by `+0..+4` extra bits (`15..19` bits Mainnet, `12..16` Testnet, `8..12` Regtest at `0 / 15 / 35 / 70 / 110` active Zero-Coin keys at `pindexChallenge`) over a `20`-block challenge freshness window (`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3 = 20`), while `GetAdamMinerPool` admits up to `MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150` newest distinct keys (preserving Block `1..199` Classic PoW bootstrap keys ahead of Zero-Coin keys during `nHeight < nAdamBootstrapLimit`).

### 3.3. 10-Domain BLS12-381 Separation

`GetBLSDomainTag(BLSDomain)` (`src/crypto/bls.cpp`) binds every signature to a unique IETF-compliant ciphersuite DST:
- PoP tag: `BLS_POP_BLS12381G2_XMD:SHA-256_SSWU_RO_POP_KRISTA_DIP3_POP_V1_` (`BLSDomain::PROTX_POP`);
- Nine signature tags (`BLS_SIG_BLS12381G2_XMD:SHA-256_SSWU_RO_NUL_KRISTA_<ROLE>_V1_`) for `<ROLE>` $\in$ `{ADAM_VRF, ADAM_COORD, ADAM_SOL, LLMQ_BLOCK, LLMQ_TREASURY, POS_BLOCK, POS_COORD_REQ, PROTX_UPSERV, PROTX_UPREV}`.

---

## 4. ADAM Election Layer: Rolling VRF Seeds, MN Coordinator VRF, and 10-Seat Dual-Track Mining

### 4.1. Rolling VRF Seed Evolution (`ComputeNextAdamSeed`)

From `UPGRADE_MODELD` (`H >= 200` on Mainnet, Testnet, and Regtest), block height $H$ deterministically computes $\text{Seed}_H$ from $(H-1)$'s VRF proof (`src/adam/adam_cache.cpp` `ComputeNextAdamSeed`):

$$\text{Seed}_H = \text{SHA256D}\left(\text{Seed}_{H-1} \mathbin{\Vert} \text{blsPubKey}_{H-1}[48\text{B}] \mathbin{\Vert} \text{blsSig}_{H-1}[96\text{B}]\right)$$

where $\text{blsSig}_{H-1} = \text{Sign}_{sk_{C^*}}\big(\text{Seed}_{H-2}; \text{DST}_{\text{ADAM\_VRF}}\big)$ is embedded in `vAdamVRFProof` **prior** to header hashing `CBlockHeader::GetHash()`, cryptographically sealing the next epoch seed into block $(H-1)$'s immutable identity without ECDSA DER malleability.

### 4.2. Role-Separated Coordinator VRF & 10-Seat Miner Committee (`SelectAdamNodes`)

To prevent cache cross-contamination across pool transitions, `SelectAdamNodes` (`src/adam/adam_election.cpp`) keys its cache on `(seed, minCount, threshold, pool, masternodes, coinLocks, bootstrap, vrfMatured)`. Algorithm 1 specifies the exact 3-tier election procedure.

```text
Algorithm 1: SelectAdamNodes & ElectDualTrackValidators (KTIP-0016 Model D, N = 10)
Input: Rolling Seed_H, Height H, Active KTDIP3 MNs M, Coin-Lock CL, Free Entry / Bootstrap FE
Output: Primary Coordinator C*, 10-Seat Miner Committee V[0..9], Miner Standby Lists S_CL, S_FE

1. Role Separation (Exclusion of Masternodes from Miner Committee):
   minerPool = { pk in Pool : pk not in M }.
   (At H >= nAdamQuorumResilienceHeight [16600 Mainnet / 1 TN-RT], GetAdamMinerPoolSnapshot also excludes inactive/PoSe-banned MN owner keys.)
   Pre-12165 Mainnet: require |minerPool| >= min(nAdamThresholdModelD, 3).
   At H >= nAdamEmergencyLivenessHeight (12165 Mainnet / 1 TN-RT): permit |minerPool| < 3 (down to 0) whenever |M| > 0 (active MN Coordinator exists).
2. Primary Coordinator Selection (ADAM_MN_COORD_V6):
   If M is non-empty:
     Let drawMns = (M intersect VRF_matured_100) if non-empty, else M.
     hCoord = UintToArith256(SHA256D(Seed_H || "ADAM_MN_COORD_V6")).
     Select C* = drawMns[hCoord mod |drawMns|], excludedCoord = empty.
   Else (cold-start fallback only when 0 Active MNs exist):
     Rank minerPool ascending by SHA256D(Seed_H || pk);
     Pick C* in priority: (CL intersect VRF_matured) -> CL -> Bootstrap -> FE.
     If |minerPool| > 10, set excludedCoord = C*.
3. 10-Seat Miner Committee Election (ElectDualTrackValidators, src/adam/adam_election.cpp):
   For every pk in minerPool \ {excludedCoord}, compute:
     Rank(pk) = SHA256D(Seed_H || pk)   // strictly 33-byte compressed pubkeys
   Sort Coin-Lock (CL) and Free Entry (FE) individually by Rank(pk) ascending.
   Let electCount = min(10, |minerPool \ {excludedCoord}|).
   a) Dedicated Track Quotas:
      nTakeCL = min(|CL|, min(5, electCount))
      nTakeFE = min(|FE|, min(5, max(0, electCount - nTakeCL)))
   b) Bidirectional Spillover (if nTakeCL + nTakeFE < electCount):
      First add up to (electCount - nTakeCL - nTakeFE) unused CL seats,
      then add any remaining deficit from unused FE seats.
   c) Sort the selected <= 10 miner entries by Rank(pk) ascending -> V[0..electCount-1].
   d) Construct standby list S_miner = unused CL[nTakeCL..] || unused FE[nTakeFE..]
      (split cleanly by track into S_CL and S_FE during >= 60s standby substitution).
```

---

## 5. Stateless Multi-Algorithm Block Hashing Chain and Puzzle Pipeline

### 5.1. Uniform Single-Pass Selector & V12 3-Permutation Solver

KRISTA restricts committee puzzle algorithms to `kUniformAlgos` (`17` uniform single-pass algorithms: `blake`, `bmw`, `groestl`, `jh`, `keccak`, `skein`, `luffa`, `cubehash`, `shavite`, `simd`, `echo`, `DoubleSHA256`, `hamsi`, `fugue`, `shabal`, `whirlpool`, `haval`), explicitly **omitting index `11` (`X11KVS`)** so single-pass CPU/GPU implementations experience uniform computational cost without asymmetric `127`-branch recursion (`X11KVS` remains strictly scoped to `0 KRISTA` registration identity gates `"SYBILV4"`).

For Version 12 blocks (`UPGRADE_MODELD = 200` on all networks), `GetAdam3PermutationAlgos(hashPrevBlock, MinerPubKey_i)` draws 3 **distinct** indices without replacement ($P(17,3) = 4,080$ permutations). Given `Challenge = Seed_H || CompactSize(MinerPubKey_i) || MinerPubKey_i || LE32(Nonce_i)` and seat index $k_i = \text{minerIdx} + 1$, validator $i$ searches nonces such that:

$$\text{PuzzleHash} = \text{Hash}_{\text{algo}_1}\!\Big(\big(\text{Hash}_{\text{algo}_2}\big((\text{Hash}_{\text{algo}_3}(\text{Challenge}) \cdot k_i) \bmod 2^{256}\big) \cdot k_i\big) \bmod 2^{256}\Big) \le \text{scaledTarget}$$

where $\text{scaledTarget} = \min(\text{Target} \ll \text{nAdamDifficultyShiftV2}, \text{powLimit})$ (`nAdamDifficultyShiftV2 = 6` across Mainnet, Testnet, and Regtest). Each validator signs `PuzzleHash` using its registration-pinned BLS identity key under `BLSDomain::ADAM_SOL` (`vAdamSolutions[i]`).

### 5.2. Stateless Block Header Hashing Chain (`CBlockHeader::GetHash()`)

During `CBlockHeader` serialization under `SER_GETHASH` (`src/primitives/block.h` `CBlockHeader::SerializationOp`), fields `vAdamCoordinatorSig` and **`vQuorumSig` (isolated finality witness)** are excluded, while `vAdamMiners`, `vAdamSolutions`, and `vAdamVRFProof` are included. For all Version 12 blocks (`src/primitives/block.cpp` `CBlockHeader::GetHash`), let $M = |\text{vAdamMiners}|$ ($M = 10$ under Model D). For each round $i \in \{0, \dots, M-1\}$:
1. Compute `roundHash_i = SHA256D(hashPrevBlock || LE32(i))` and odd coprime multiplier $m_i = \max(3, \text{roundHash}_i[0] \mid 1)$.
2. Initialize $X_0 = \text{SerializedHeader}$ and $X_{i>0} = H_{i-1}$. Evaluate the 3-permutation compound hash multiplied modularly by $m_i$:

$$H_i^{(3)} = \text{Hash}_{\text{algo}_3}(X_i), \quad H_i^{(2)} = \text{Hash}_{\text{algo}_2}\big((H_i^{(3)} \cdot (i+1)) \bmod 2^{256}\big), \quad H_i = \Big(\text{Hash}_{\text{algo}_1}\big((H_i^{(2)} \cdot (i+1)) \bmod 2^{256}\big) \cdot m_i\Big) \bmod 2^{256}$$

The final value $H_{M-1}$ defines `CBlockHeader::GetHash()`.

**Theorem 1 (Bijectivity and Zero Entropy Loss Modulo $2^{256}$).** *For every round $i$ with odd multiplier $m_i \ge 3$, the modular multiplication operator $\phi_i(x) = (x \cdot m_i) \bmod 2^{256}$ is a bijection over $\mathbb{Z}_{2^{256}}$, losing zero min-entropy and precluding multi-round collision degeneracy.*

*Proof.* Since bitwise OR with `1` fixes the least significant bit of $m_i$, $m_i \equiv 1 \pmod 2$. Because $2^{256}$ factors solely into powers of prime $2$, $\gcd(m_i, 2^{256}) = 1$, placing $m_i$ inside the multiplicative group of units $\mathbb{Z}_{2^{256}}^{\times}$. By Euler's totient theorem, $m_i$ possesses a unique inverse $m_i^{-1} = m_i^{2^{255}-1} \bmod 2^{256}$. Thus $x \mapsto (x \cdot m_i) \bmod 2^{256}$ is strictly one-to-one and onto over all $2^{256}$ digests, preserving full collision entropy across all $M = 10$ rounds while breaking commutativity between indices $i \ne j$. $\blacksquare$

---

## 6. PoBLS Ultrametric Fallback and Cooperative Hybrid PoS Co-Signing

### 6.1. PoBLS Distance Space and Unbiased MN Fallback Ordering

If primary Coordinator $C^*$ fails to finalize and propagate a block within `FALLBACK_COORDINATOR_TIMEOUT_SECS = 45`, proposer authority falls back across deterministic fallback candidates constructed by `GetAdamFallbackCoordinatorCandidates` (`src/adam/adam_election.cpp`): whenever $\ge 2$ Active Masternodes exist, the candidate set `vFbCands` consists **strictly of Active Masternodes** (`mnKeys \ {C*}`, falling back to non-MN miners only when $< 2$ Active MNs exist).

`RankValidatorsByPoBLSDistance` (`src/adam/adam_election.cpp`) ranks `vFbCands` deterministically without reading local solution caches so every honest peer computes an identical ordered list `vRanked`, prioritizing `ADAM_VRF_KEY_MATURITY = 100`-block matured keys ahead of unmatured keys and sorting ascending on XOR distance $D_i$:

$$T_i = \text{SHA256D}\left(\text{Seed}_H \mathbin{\Vert} pk_i \mathbin{\Vert} \text{LE32}(H)\right), \qquad T_{\text{target}} = \text{SHA256D}\left(\text{Seed}_H \mathbin{\Vert} \text{LE32}(H)\right), \qquad D_i = T_i \oplus T_{\text{target}}$$

(For solution-embedded BLS payloads, `ComputePoBLSTicket` additionally binds $(pk_{\text{bls},i}[48\text{B}] \mathbin{\Vert} \sigma_i[96\text{B}] \mathbin{\Vert} \text{LE32}(H))$.)

**Theorem 2 (Ultrametricity and $1/N_{\text{fb}}$ Proposer Selection Fairness).** *Define $d(x,y) = x \oplus y$ over $\{0,1\}^{256}$. Then $(\{0,1\}^{256}, d)$ is an ultrametric space, and under ROM each of the $N_{\text{fb}}$ equally matured fallback Coordinator candidates wins slot $0$ of fallback rotation ($D_i = \min_j D_j$) with probability identically equal to $1/N_{\text{fb}}$.*

*Proof Sketch.* Non-negativity ($d(x,y)=0 \iff x=y$) and symmetry ($x\oplus y = y\oplus x$) follow directly over $\mathbb{F}_2^{256}$. Comparing the highest differing bit index between $x, z$ against intermediate point $y$ yields $\text{msb}(x \oplus z) \le \max(\text{msb}(x \oplus y), \text{msb}(y \oplus z))$, verifying the strong ultrametric triangle inequality $d(x,z) \le \max(d(x,y), d(y,z))$ [12]. Because distinct candidate public keys $pk_i$ enter an independent ROM call alongside $(\text{Seed}_H, \text{LE32}(H))$, $\{T_i\}_{i=1}^{N_{\text{fb}}}$ distributes i.i.d. uniformly over $\{0,1\}^{256}$ independent of fixed $T_{\text{target}}$; XORing with $T_{\text{target}}$ permutes $\{0,1\}^{256}$ bijectively, rendering $\{D_i\}_{i=1}^{N_{\text{fb}}}$ i.i.d. uniform over $[0, 2^{256}-1]$. By exchangeability, $\Pr[D_i = \min_j D_j] = 1/N_{\text{fb}}$. $\blacksquare$

### 6.2. Slot Rotation, Grace Windows, and Cooperative PoS P2P Co-Signing (`POSCOORDREQ` / `POSCOORDSIG`)

Hybrid blocks (`H >= 200`, `UPGRADE_MODELD`) support both PoW and Cooperative PoS (`PoS 1.0x` + live self-renewing `PoL 1x–3x` staking kernel; Stake Min Depth v2 requires `600` confirmations on Mainnet so PoS goes live at `#602+` from Block 2 first coinbase, `30` on Testnet, `2` on Regtest). Alternating slot openings grant an **`ADAM_SLOT_PRIORITY_WINDOW_MS = 2,500 ms`** head start based on `!pindexPrev->IsProofOfStake()` so PoW and PoS blocks alternate naturally while seamlessly allowing the counterpart after `2.5s`. Under `v2.6.0.0`, stakers scan up to `STAKE_SCAN_BATCH_SIZE = 256` UTXOs to select up to `MAX_BEST_STAKE_CANDIDATES = 4` best kernels ordered by `IsBetterPoSKernelScore`, and the coordinator runs `ThreadPoSCoordAuction` (default `800 ms` auction window) accepting `POSCOORDREQ` (`32/15s` peer and `64/15s` `/16` subnet limits) to award `POSCOORDSIG` to the winning kernel. Every PoS block MUST include both `vAdamCoordinatorSig` and staker signature `vchBlockSig` (`CheckBlock` rejects single-sig PoS blocks unconditionally).

```text
Algorithm 2: Fallback Slot Assignment & Decentralized POSCOORDREQ / POSCOORDSIG Co-Signing
1. Fallback Timing (t = nBlockTime - nParentTime):
   - If t < 45s: activeCoordinator = primary C* (early fallback rejected: bad-adam-coord-sig).
   - If t >= 45s:
       vFbCands    = GetAdamFallbackCoordinatorCandidates(H, C*, vExpectedMiners)
                     // strictly Active MNs \ {C*} when >= 2 MNs exist
       vRanked     = RankValidatorsByPoBLSDistance(Seed_H, H, vFbCands)
       nRawSlot    = (t - 45) / 30
       nSlotOffset = (t - 45) % 30
       activeFallback = vRanked[nRawSlot mod |vRanked|]
       prevFallback   = vRanked[(nRawSlot - 1) mod |vRanked|] (if nRawSlot > 0)
     Validation accepts activeFallback, or prevFallback when (nRawSlot > 0 and nSlotOffset < 5s), or C*.
2. Remote PoS Co-Signing & Unified Coordinator PoS Auction (when PoS staker does not hold activeCoordinator locally):
   - Staker scans up to STAKE_SCAN_BATCH_SIZE = 256 UTXOs to collect up to MAX_BEST_STAKE_CANDIDATES = 4 best
     kernels ranked by IsBetterPoSKernelScore, builds template (vAdamSolutions >= T_eff, where T_eff in [3..5]),
     signs ComputePoSCoordRequestHash with coinstake key, and relays multi-hop P2P POSCOORDREQ (enforced via
     CheckBlock(fCheckSig=false) & CheckProofOfStake, with 32/15s peer and 64/15s /16 subnet rate limits).
   - Active MN Coordinator node verifies VerifyPoSCoordRequestAuth + TestBlockValidity, evaluates candidates in
     ThreadPoSCoordAuction (default 800ms auction window), acquires single-proposal lock AcquireCoordinatorProposalSlot(parentHash, C*)
     preventing conflicting PoW+PoS assembly by the same coordinator, attaches vAdamVRFProof & vAdamCoordinatorSig
     for the winning kernel, and broadcasts POSCOORDSIG matching mapSeenPoSCoordReqs back to the staker for LLMQ signing & vchBlockSig.
```

---

## 7. Dynamic BFT LLMQ Certification, Witness Isolation, and Anti-Equivocation State Machine

### 7.1. Epoch Pre-Seed Membership and Dynamic BFT Thresholds

At height $H \ge 200$ (`UPGRADE_MODELD`), active quorum size scales dynamically from verified `evodb` KTDIP3 active masternodes via `GetTargetQuorumSize`:
$$N_Q = 5 \; (n_{\text{MN}} < 25), \quad 9 \; (25 \le n_{\text{MN}} < 50), \quad 11 \; (50 \le n_{\text{MN}} < 100), \quad 15 \; (n_{\text{MN}} \ge 100)$$

From $H \ge 200$ on Mainnet and Testnet (`>= 800` on Regtest), `GetActiveQuorum` (`src/llmq.cpp`) builds a deterministic quorum at **every block** (`nTargetHeight = nHeight`) anchored to epoch seed `seedHeight = ((H / quorumEpochInterval) * quorumEpochInterval) - 1` (`quorumEpochInterval = 100` Mainnet, `10` Testnet/Regtest) to form a **Deterministic Quorum BLS Multi-Signature** committee (without interactive Feldman/Pedersen VSS/DKG), intersecting active masternodes at `pindexPrev` with the **`seedHeight - 1`** `evodb` snapshot ordered deterministically by $\text{SHA256D}(\text{Seed}_{\text{seedHeight}} \mathbin{\Vert} \text{collateralOutpoint} \mathbin{\Vert} \text{proTxHash})$. At `nHeight >= nAdamQuorumResilienceHeight` (`16600` Mainnet; `1` Testnet/Regtest), `ElectQuorumMembers` (`src/llmq.cpp`) performs mid-epoch turnover fallback: if snapshot survivors drop below `5`, it deterministically tops up from currently valid active Masternodes. Whenever $< 5$ verified Active MNs exist during cold-start bootstrap, `ElectQuorumMembers` guarantees all $1..4$ real Active MNs first and fills only the remaining slots using miner candidates with Coin-Lock seats strictly capped at **`LLMQ_FALLBACK_COIN_LOCK_CAP = 2`** before Bootstrap/Zero-Coin candidates. Quorum verification enforces strict $\lfloor 2N_Q/3 \rfloor + 1$ via `llmq::GetQuorumThreshold(N_Q)` over flat 99-byte O(1) compact BLS12-381 aggregation (`FORMAT_COMPACT_AGG_BLS = 0x02` via `BuildCompactQuorumSignature`, or `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03` during P2PK bootstrap: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`) under `BLSDomain::LLMQ_BLOCK`.

| Active MNs (`evodb`) | Quorum Size ($N_Q$) | BFT Threshold ($T_Q = \lfloor 2N_Q/3 \rfloor + 1$) | Max Tolerated Byzantine Faults ($f$) | Equivocation Lock State Transitions (`AllowQuorumSignature`) |
| :---: | :---: | :---: | :---: | :--- |
| `< 25` | `5` (`1..4` MN + `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` if `< 5`) | `4` | `1` | **Initial (`slot = 0`)**: locked to `(blockHash, C*)` for `25s` guard; re-broadcast of same `blockHash` allowed. |
| `25 – 49` | `9` | `7` | `2` | **Higher Slot (`nSlot > prev.nSlot`)**: requires `>= 25s` guard, `>= 15s` settle time, AND `!IsAnyProposalLocked`. |
| `50 – 99` | `11` | `8` | `3` | **Mined / Locked (`in mapBlockIndex` or shares `< 90s`)**: hard switch lock prevents dual certification. |
| `>= 100` | `15` | `11` | `4` | **Unmined Expiry (`>= 90s`)**: share-only lock (`!in mapBlockIndex`) expires via `QUORUM_UNMINED_LOCK_EXPIRY_SECS`, unblocking network. |

### 7.2. Witness Isolation and Slot-Aligned Anti-Equivocation (`AllowQuorumSignature`)

Under permanent header witness isolation (`!(s.GetType() & SER_GETHASH)` in `src/primitives/block.h`), `vQuorumSig` is strictly excluded from `CBlockHeader::GetHash()`, decoupling finality certification from header identity. Meanwhile, lag-1 `"KTLQ"` `OP_RETURN` quorum receipts auto-activate at `UPGRADE_MODELD + 1` (`201`) via `IsModelDActive(nHeight - 1)` (`IsLlmqReceiptRequired` / `IsLlmqReceiptRequiredPtr` in `src/masternode-payments.cpp`, enforced whenever `>= 5` valid MNs existed at `H-2` and `nHeight - 1 > nAdamQuorumEnforcementHeight`, i.e., `202+` on Mainnet where `nAdamQuorumEnforcementHeight = 200` and `201+` on Testnet/Regtest where it is `0`), embedding a hash-committed 99B `"KTLQ"` `OP_RETURN` receipt inside `txPayee` (`block.vtx[0]` PoW / `block.vtx[1]` PoS coinstake) validated purely against `H-2` DIP3 state and `H-1` header hash without reading disk `block(H-1)` or RAM signatures. Moreover, `QUORUMSIGSHARE` accepts late `H-1` shares for `chainActive.Tip()`, `BroadcastLateQuorumSigIfNeeded` emits our own missing tip share, `BuildBestPrevBlockQuorumSignature` merges disjoint `0x02` BLS signatures, and `PROPOSEBLOCK` vetoes lag-1 `KTLQ` omission of `>= 5s`-seen signers (`>= 90s` gap stall bypass). To eliminate both dual-block certification and fallback livelock if an unmined certified block stalls before propagation, `src/llmq.cpp` enforces Algorithm 3 (`ComputeQuorumProposalSlot` & `AllowQuorumSignature`).

```text
Algorithm 3: AllowQuorumSignature & Anti-Equivocation Guard (src/llmq.cpp)
Input: prevHash, candidate blockHash, coordinator C*, proposalTime, parentTime, now
Output: ACCEPT or REJECT signature share (QUORUMSIGSHARE)

1. nProposalSlot = ComputeQuorumProposalSlot(parentTime, proposalTime):
     If elapsed < 45s -> 0;  Else -> 1 + (elapsed - 45) / 30.
2. Under cs_signed_proposals:
   - Reject if blockHash is in prev.rejectedBlocks (previously displaced proposal).
   - If blockHash == prev.blockHash (re-broadcast): return ACCEPT.
   - Check mapCoordProposals[C*]: if C* already signed a DIFFERENT blockHash in same nProposalSlot
     (or within guard without higher slot): record and REJECT rival equivocation immediately.
   - Require BOTH: (now - prev.nTime >= QUORUM_EQUIVOCATION_GUARD_SECS = 25s)
               AND (now - prev.nTime >= QUORUM_MIN_SLOT_SETTLE_SECS = 15s)
               AND (nProposalSlot > prev.nSlot).
3. Outside cs_signed_proposals (check lock status of prior candidate(s) C_prev):
   - fAllowShareOnlyLock = (minCandAge < QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90s).
   - If IsAnyProposalLocked(prevHash, C_prev, fAllowShareOnlyLock):
       // True unconditionally if C_prev entered mapBlockIndex, or reached >= T_Q shares within 90s!
       REJECT switch (prevents BFT split).
4. Record accepted candidate, move displaced hash into prev.rejectedBlocks, return ACCEPT.
```

Simultaneously, equal-work fork convergence (`CBlockIndexWorkComparator` in `src/main.cpp`) breaks ties deterministically by comparing `pa->GetBlockHash() < pb->GetBlockHash()` prior to local `nSequenceId` arrival order, ensuring healed partitions converge across all honest peers in `< 1s`.

---

## 8. Quorum Resiliency, `rewarddb` Settlement, PoSe Fairness, and Formal Security Proofs

### 8.1. Time-Escalated Resiliency, Placeholders, `rewarddb` Accounting, and Updated PoSe

To prevent single-node crashes from halting block production while preserving primary validator rights and minimizing UTXO bloat:
1. **Empty Placeholders & Grace Windows:** Coordinators wait up to `ADAM_SOLUTION_GRACE_WINDOW_MS = 3,000 ms` after reaching $T_{\text{eff}}$ solutions (`1,000 ms` [`40 x 25 ms`] during LLMQ signing in `src/miner.cpp` `CreateNewBlock`) and emit `std::vector<unsigned char>()` placeholders in `vAdamSolutions[i]` for absent seats, keeping 1:1 positional alignment with `vAdamMiners`. On `VERACK`, peers sync up to `MAX_ADAMSOL_SYNC_PER_PEER = 32` cached tip solutions (`CollectCachedAdamSolutionsForTip`), rebroadcasting every `ADAMSOL_REBROADCAST_INTERVAL_SECS = 60s` during stalls.
2. **Same-Track Standby Handover ($t \ge 60\text{s}$):** At `nBlockTimeDiff >= COMMITTEE_FALLBACK_TIMEOUT_SECS = 60` (`30s` slots), `ResolveAdamCommitteeForTime` / `ValidateAdamCommitteeForTime` (`src/adam/adam_election.cpp`, verified against `pView`) permits silent primary seat $i$ in miner track $t \in \{\text{Coin-Lock}, \text{Free Entry}\}$ to be substituted strictly by a **same-track** standby miner $k_t$ respecting strict sequential ordering `k_t > prevStandbyIdxInTrack[t]` and `k_t < nReplacedInTrack[t] + nSlot`. Under R35-1, `qblockprop` LLMQ voters **veto** both: (a) any substitution `vAdamMiners[i] != vExpectedMiners[i]` when a valid primary solution is cached locally at $t \ge 60\text{s}$, and (b) any omission (`vAdamSolutions[i].empty()` at $i$) if a valid primary solution has been cached locally for **`>= 5s`** (`mapAdamSolutionFirstSeen`).
3. **Bounded Threshold Relaxation ($120\text{s} \le t < 300\text{s}$) & Stage 4 Emergency Liveness ($t \ge 300\text{s}$):** Above `THRESHOLD_RELAXATION_TIMEOUT_SECS = 120`, `GetAdamEffectiveThreshold` (`src/consensus/params.h`) steps baseline `nAdamThresholdModelD = 5` (`3` Testnet) down by `1` per `60s` slot to pre-emergency floor `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`. From `nAdamEmergencyLivenessHeight = 12165` (Mainnet; `1` Testnet/Regtest), once `t >= EMERGENCY_LIVENESS_TIMEOUT_SECS = 300`, `GetAdamEffectiveThreshold` relaxes below `3` down to `0` (`300s -> 2`, `360s -> 1`, `420s+ -> 0`) and `SelectAdamNodes` permits `< 3` (down to `0`) non-MN miners whenever an active MN Coordinator exists, keeping block finality live even under total non-MN miner outage.
4. **KTIP-0016 Model D (`45/35/20`), KTIP-0015 `rewarddb` Settlement & Updated PoSe Fairness:**
   After deducting the fixed **`7%`** stateless `240`-block epoch Base Developer Treasury (`GetBlockBaseTreasurySplit` / `GetEpochBaseTreasuryPayout`; `20` Testnet, `10` Regtest), Period 0 emits **`17.00 KRISTA` Gross / `15.81000000 KRISTA` Net** per block (`2,880` blocks/day, `-2.15%` decay every `259,200` blocks):
   - **Masternodes (`45.00%` Net steady state for $M \ge 25$, + `3.00%` PoS Coord):** **`10.00%`** Passive MN (`1.58100000 KRISTA`/blk, deterministic seed modulo) + **`35.00%`** Signer-Only LLMQ (`5.53350000 KRISTA`/blk steady state, split equally as `35% / N_Q` across verified `"KTLQ"` signers in `qsigReceipt.nSignerMask`; during early-MN ramp-in when $M < \text{MODEL\_D\_LLMQ\_RAMP\_MNS} = 25$, LLMQ share scales as $35\% \cdot \max(1, M) / 25$ and the unused fraction shifts 1:1 to the ADAM miner pool), both accrued in `rewarddb`.
   - **ADAM `10`-Seat Miner Committee (`35.00%` Net):** **`3.50%` (`0.55335000 KRISTA`)** per solved seat (`!vAdamSolutions[i].empty()`, `0` satoshi remainder when `10/10` solve in Period 0) across `5` Coin-Lock (`17.5%`) + `5` Free Entry (`17.5%`) seats, accrued in `rewarddb`.
   - **Block Producer (`20.00%` Net + `100%` `nFees`):** PoW `20.00%` (`3.16200000 KRISTA` + `nFees`, immediate in `tx[0].vout[0]` folding matching scheduled flush); PoS `17.00%` Staker (`2.68770000 KRISTA` + `nFees`, immediate in coinstake preserving `IsValidPoLSelfRenewal` CLTV invariance) + `3.00%` PoS Coordinator (`0.47430000 KRISTA`, accrued in `rewarddb`).
   - **Unclaimed Slots (`50/50` Burn/Treasury):** Any unsigned LLMQ slot or empty ADAM seat splits `50%` immediate zero-UTXO `OP_RETURN <"KTBRN">` Burn (`BuildProtocolBurnScript`, permanently reducing `nMoneySupply`) + `50%` Accrued Treasury (`rewarddb` credit to `DeveloperFundAddress()`).
   - **KTIP-0015 `rewarddb` Mechanics (`BASE_NETWORK`, Block `1+`):** Emission-scaled flush threshold `max(0.01 KRISTA, floor(GetBlockValue(max(2, H)) * 21 / 85))` (`4.20000000 KRISTA` Period 0 on Mainnet; `1/10` = `1.70 KRISTA` Testnet/Regtest), `2,880`-block (`24h`) inactivity flush (`>= 0.0001 KRISTA`), `259,200`-block (`90d`) sub-dust burn prune, max `16` flushes/block, strict 1-block-lag FIFO (`SelectFlushesForHeight(H)` from `ledger(H-1)`), preserving the `L-1` conservation identity:
     $$\text{nMoneySupply}(H) + \text{TotalAccrued}(H) + \text{PendingEpochTreasury}(H) + \sum \text{ProtocolBurns}(0..H) \equiv \sum_{i=0}^{H} G(i)$$
   - **Updated On-Chain PoSe Scoring (`src/evo/deterministicmns.cpp` `CDeterministicMNManager::ProcessBlock`):** Because Masternodes no longer occupy `vAdamMiners`, committee/standby displacement in `vAdamMiners` no longer applies to Masternodes. Verified lag-1 `"KTLQ"` LLMQ signers (`vVerifiedLlmqSigners`) and the active signing Coordinator (`signingCoordKey`) each recover **`-5` PoSe penalty**; **only** a missed primary Coordinator replaced on-chain (`missedPrimaryCoordKey`) accrues **`+5` PoSe penalty**; and LLMQ non-signers incur **`0` PoSe penalty** (`nPoseReviveCooldownBlocks = 120` Mainnet, `12` Testnet/Regtest).

### 8.2. Formal Security and Liveness Proofs

**Theorem 3 (3-Tier Role Isolation, Sybil Bounds, and Quorum Capture Safety).** *Under `KTIP-0016` (`v2.6.0.0`), whenever $\ge 5$ Coin-Lock miners are active, an adversary $\mathcal{A}$ spawning up to `150` `0 KRISTA` Free-Entry Sybil keys is capped at $5$ Free-Entry seats (`ADAM_MODELD_FREE_TRACK_QUOTA = 5`) and cannot displace any dedicated `250 KRISTA` Coin-Lock seat (`nTakeCoinLock = 5`). Moreover, even if $\mathcal{A}$ compromises 100% of both miner tracks (`10` seats, `35%+` net pool), $\mathcal{A}$ captures $0$ Coordinator VRF weight whenever $\ge 1$ Active Masternode exists (`0` PoBLS fallback weight whenever $\ge 2$ Active MNs exist) and $0$ LLMQ seats whenever $\ge 5$ Active Masternodes exist (`<= 2 < 4` Coin-Lock seats during `< 5`-MN bootstrap), rendering unilateral block finalization or chain splits impossible.*

*Proof Sketch.* Compile-time static assertions in `src/adam.h` and `src/chainparams.cpp` enforce `ADAM_MODELD_COIN_LOCK_TRACK_QUOTA (5) + ADAM_MODELD_FREE_TRACK_QUOTA (5) == ADAM_MODELD_MINERS_COUNT (10)` and `nAdamThresholdModelD <= 10`. Inside `ElectDualTrackValidators`, when $|CL| \ge 5$, Coin-Lock takes `nTakeCoinLock = 5` seats first, strictly capping Free-Entry Sybils at `nTakeFree <= 5` regardless of Free-Entry pool size (capped at `MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150` keys at `15–19`-bit `HashX11KVS`), while `5` honest Coin-Lock miners independently satisfy $5 \ge 5 = \text{nAdamThresholdModelD}$. Across tiers, `SelectAdamNodes` strips `masternodeKeys` from `minerPool`, `ADAM_MN_COORD_V6` draws the primary Coordinator strictly from Active MNs whenever $|M| \ge 1$, `GetAdamFallbackCoordinatorCandidates` restricts PoBLS fallback strictly to Active MNs whenever $|M| \ge 2$, and `ElectQuorumMembers` restricts LLMQs strictly to Active MNs whenever $|M| \ge 5$ (and caps Coin-Lock fallback seats at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2 < 4 = T_Q(5)` when $|M| < 5$). Because `CheckAdamBlockConsensus` and `CheckAdamBlockLlmqRules` mandate both a valid Coordinator signature and a $\ge \lfloor 2N_Q/3 \rfloor + 1$ LLMQ signature at $H > nAdamQuorumEnforcementHeight$, total compromise of all `10` ADAM miner seats cannot forge or finalize any block without Active Masternode co-certification. $\blacksquare$

**Theorem 4 (Rogue-Key Immunity and Cross-Domain Replay Resistance).** *Under co-CDH and SHA-256 collision resistance, no PPT adversary can forge an aggregate `vQuorumSig` via public-key cancellation or cross-apply any BLS12-381 signature across distinct ADAM/PoBLS/DIP3/LLMQ verification sites.*

*Proof Sketch.* Every `evodb` KTDIP3 key and every non-MN `BASE_NETWORK` miner key (`Coin-Lock` and `0 KRISTA` Free Entry) undergoes mandatory Proof-of-Possession verification (`BLSDomain::PROTX_POP` in `CheckProRegTx`/`CheckProUpRegTx`; `<blsPubKey(48B)><blsPoP(96B)> OP_2DROP` in `CheckRegistrationBlsBinding` plus global cross-owner uniqueness checking `bad-txns-minerreg-dup-bls`), neutralizing algebraic rogue-key attacks [8]. The nine operational `BLSDomain` ciphersuites append disjoint role-specific identifiers to IETF hash-to-curve generators $H_{\mathbb{G}_2}(\cdot; \text{DST}_k)$, separating pairing equations unconditionally across contexts. $\blacksquare$

**Theorem 5 (VRF Seed Non-Grinding, Key Maturity, and Header Non-Malleability).** *A malicious Coordinator cannot manipulate $\text{Seed}_H$, instantaneously rotate keys to bias short-term elections, or mutate block hashes by altering LLMQ signer subsets.*

*Proof Sketch.* Under `KTDIP3` (`ecdsaSig` empty) and `BASE_NETWORK` pinned keys (`MakeActiveChainPinPredicate`), each `(Coordinator, Seed_{H-2})` admits a mathematically unique deterministic `blsSig` in `blst`, giving zero grinding degrees of freedom over `ComputeNextAdamSeed`. Furthermore, `nProUpRegCooldownBlocks = 100` bounds rotation cadence while `ADAM_VRF_KEY_MATURITY = 100` blocks prevents fresh/rotated keys from dominating `vrfMaturedKeys` for `50` minutes (`100 * 30s`). Finally, excluding `vQuorumSig` from `CBlockHeader::GetHash()` via `SER_GETHASH` renders block hashes, `mapBlockIndex` identities, and `Seed_H` invariant to any valid $\ge T_Q$ subset permutation of quorum signers, while validating block `H`'s hash-committed `"KTLQ"` receipt (`202+` Mainnet / `201+` TN-RT (`IsModelDActive(nHeight - 1)`)) exclusively against `H-2` DIP3 state and `H-1` header hash without reading disk `block(H-1)` keeps lag-1 signer payouts completely immune to `vQuorumSig` witness malleability. $\blacksquare$

**Theorem 6 (Single-Block-per-Parent Mutual Exclusion in Hybrid PoW/PoS).** *No honest or coordinated node holding a Coordinator key $C^*$ signs competing valid PoW and PoS blocks extending identical `(parentHash, C*)`, and no single-signature PoS block enters canonical chain state.*

*Proof Sketch.* Both `ThreadBitcoinMiner` / `TryAssembleCoordinatorBlockAsync` and local/remote `POSCOORDREQ` handlers (`src/miner.cpp`) atomically acquire `ActiveProposalGuard` (`AcquireCoordinatorProposalSlot(parentHash, coordinatorKey)`) prior to issuing `vAdamVRFProof` / `vAdamCoordinatorSig`. Across peers, `CheckBlock` enforces presence and cryptographic validity of **both** `vAdamCoordinatorSig` and `vchBlockSig` on `IsProofOfStake()`, while rejecting `IsCoinStake()` in PoW blocks (`bad-cs-in-pow`) and rejecting `nVersion != 12` (`bad-version`) for $H \ge 200$ (`UPGRADE_MODELD`). $\blacksquare$

**Theorem 7 (Livelock Freedom and Dual-Certification Exclusion Under Unmined Quorum Locks).** *Wait-free progress resumes within `QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90s` if a certified candidate block $B_1$ is never mined/propagated (`!mapBlockIndex.count(H(B_1))`), while guaranteeing that two conflicting blocks $(B_1, B_2)$ at the same height never simultaneously obtain valid threshold certificates while $B_1$ remains visible in `mapBlockIndex`.*

*Proof Sketch.* Assume dishonest coordinator $C_1^*$ collects $\ge T_Q$ shares for $B_1$ at slot $s_1$, then drops $B_1$ without broadcasting the completed block. Honest LLMQ nodes withhold shares for $B_2$ within $25\text{s}$ (`EQUIVOCATION_GUARD`), $15\text{s}$ settle, and while `minCandAge < 90s` (`fAllowShareOnlyLock = true`). Once $90\text{s}$ elapses without $B_1$ entering `mapBlockIndex`, `IsAnyProposalLocked` sets `fAllowShareOnlyLock = false`, unlocking higher slot $s_2 > s_1$ cleanly so fallback PoBLS MN Coordinator $C_2^*$ certifies $B_2$. Conversely, if $B_1$ **did** propagate to honest quorum members (`mapBlockIndex.count(H(B_1)) > 0`), `IsAnyProposalLocked` returns `true` **permanently** (`!fAllowShareOnlyLock` still locks any candidate in `mapBlockIndex`), preventing $\ge \lceil 2N_Q/3 \rceil$ honest nodes from co-signing conflicting block $B_2$ (quorum intersection $\ge 2\lceil 2N_Q/3 \rceil - N_Q \ge \lfloor N_Q/3 \rfloor + 1 > f$ contains $\ge 1$ honest member holding the lock). $\blacksquare$

**Theorem 8 (Zero Financial Incentive for Validator or Quorum Censorship).** *Under KTIP-0016 Model D (`45/35/20` steady state for $M \ge 25$, or early-MN ramp-in $35\% \cdot \max(1, M)/25$ shifting unused share 1:1 to ADAM miners) and lag-1 `"KTLQ"` receipts (`202+` Mainnet / `201+` TN-RT), omitting a timely valid ADAM miner solution $s_i$ or valid `H-1` quorum signature share yields $\Delta \Pi \le 0$ for the Coordinator, Passive MN, and remaining miners/quorum members.*

*Proof Sketch.* Each omitted ADAM miner seat (`3.50%` = `0.55335000 KRISTA` Period 0) or omitted `"KTLQ"` quorum slot (`35% / N_Q`, plus the $< N_Q$ satoshi rounding remainder forfeited whenever $< N_Q$ sign) redirects its reward equally between immediate `OP_RETURN <"KTBRN">` Protocol Burn (`50%`) and Accrued Treasury (`50%` in `rewarddb`), altering neither the Coordinator's `20%` (`3%` PoS), Passive MN's `10%`, nor any peer miner/LLMQ signer's payout. Locally cached committee solutions older than `5s` (`mapAdamSolutionFirstSeen`) or at $t \ge 60\text{s}$ trigger R35-1 `qblockprop` LLMQ vetoes, and omitting a `>= 5s`-seen `H-1` quorum share (`mapQuorumSigFirstSeen`, $< 90\text{s}$ gap) triggers the `"KTLQ"` anti-omission veto, causing Coordinator timeout, forfeiture of its `20%`/`3%` fee, and `+5` on-chain PoSe penalty upon replacement. Hence expected marginal payoff of censorship is strictly $\le 0$. $\blacksquare$

**Theorem 9 (Nothing-at-Stake and Pre-Computation Resistance).** *Constructing an adversarial fork of length $k$ requires $k \cdot T_{\text{eff}}$ valid multi-algorithm solutions plus `250 KRISTA` (`100+`-conf) or adaptive `15–19`-bit `HashX11KVS` identity costs (`"SYBILV4"` bound to `Hash(challenge || blsPubKey)` over `20`-block challenges), `600`-confirmation stake depth (`nStakeMinDepthV2`), and cannot pre-compute PoBLS distances before $\text{Seed}_H$ except with probability $\le \text{negl}(\lambda)$.*

*Proof Sketch.* Follows from `CheckAdamBlockConsensus` enforcing $\ge T_{\text{eff}}$ verified `vAdamSolutions` even when `block.IsProofOfStake()` (preventing zero-cost PoS fork simulation [5]), `HashX11KVS` registration preimage binding eliminating key-reuse across challenges, `nStakeMinDepthV2 = 600` (`#602+` Mainnet), and `Seed_H` non-predictability until $(H-1)$ acceptance (Theorem 5). $\blacksquare$

**Theorem 10 (Conditional Bounded-Time Liveness).** *Post-$\text{GST}$ with propagation bound $\Delta < 15\text{s}$, if at least $\lceil 2N_Q/3 \rceil$ LLMQ masternodes remain online and honest and $\ge 1$ honest Active Masternode is reachable as primary or PoBLS fallback Coordinator, a certified block finalizes in bounded time $t_{\max}$: (i) pre-`12165` Mainnet whenever at most $7$ committee seats suffer omission/crash faults (leaving $\ge 3 = \text{ADAM\_MODELD\_MIN\_RELAXED\_THRESHOLD}$ valid solutions after $t \ge 120\text{s}$ or standby handover); and (ii) for $H \ge \text{nAdamEmergencyLivenessHeight}$ (`12165` Mainnet / `1` Testnet & Regtest) even under total non-MN miner outage (up to all $10$ seats silent) once Stage 4 Emergency Liveness triggers at $t \ge 300\text{s}$.*

*Proof Sketch.* At $t = 45\text{s}$, PoBLS rotates proposers every $30\text{s}$ across Active Masternodes (`GetAdamFallbackCoordinatorCandidates`); at $t = 60\text{s}$, silent miner seats hand over cleanly to same-track standbys (`Coin-Lock` / `Free Entry`); at $t = 120\text{s}$, relaxation descends at $1\text{ seat}/60\text{s}$ from $T = 5$ down to $T_{\min} = 3 = 10 - 7$. For $H \ge \text{nAdamEmergencyLivenessHeight}$ (`12165` Mainnet / `1` TN-RT), Stage 4 Emergency Liveness engages at $t = \text{EMERGENCY\_LIVENESS\_TIMEOUT\_SECS} = 300\text{s}$, descending `GetAdamEffectiveThreshold` below `3` down to `0` (`300s -> 2`, `360s -> 1`, `420s+ -> 0`) while `SelectAdamNodes` permits `< 3` (down to `0`) non-MN miners whenever an active MN Coordinator exists. At $H \ge \text{nAdamQuorumResilienceHeight}$ (`16600` Mainnet / `1` TN-RT), `ElectQuorumMembers` tops up mid-epoch snapshot survivors below `5` from currently valid MNs while `GetAdamMinerPoolSnapshot` excludes inactive/PoSe-banned MN owner keys. Unmined locks expire after $90\text{s}$ (Theorem 7), while honest $\lceil 2N_Q/3 \rceil$ quorum nodes settle within $\Delta < 15\text{s}$ and aggregate `vQuorumSig`, guaranteeing finite block advancement. $\blacksquare$

### 8.3. Integrated Threat-to-Mitigation Matrix (Table 4)

| Attack Vector | Exploited Surface | Enforced Countermeasure (`v2.6.0.0` / `71013`) | Formal Guarantee |
| :--- | :--- | :--- | :--- |
| **Sybil Committee / Finality Takeover** | Cheap `0 KRISTA` registrations or miner capture | 3-Tier `0/250/4,200` separation, `5+5=10` seats (`T=5`), `100%` MN Coord & LLMQ (`cap=2` bootstrap), `15–19`-bit `HashX11KVS`, `20`-blk challenge, `150`-cap | *Theorem 3* |
| **Rogue-Key / Cross-Context Replay** | Linear BLS aggregation & multi-role messages | Mandatory `PROTX_POP` / `OP_2DROP` PoP + `10` disjoint BLS12-381 DSTs + strict DER | *Theorem 4* |
| **VRF Grinding & Hot Key Rotation** | Mutable VRF nonces or fast operator churn | Unique `blst` VRF, `100`-blk VRF maturity, `100`-blk `ProUpReg` cooldown, fork-aware pin | *Theorem 5* |
| **Post-Hash Malleability Split** | Including `vQuorumSig` inside block hash / disk witness | Permanent `SER_GETHASH` witness exclusion, compact `0x02`/`0x03`, lag-1 `"KTLQ"` receipt (`202+` MN / `201+` TN-RT, `H-2` DIP3 state) | *Theorem 5* |
| **Stalled Unmined Quorum Lock** | Dishonest coord withholding certified block | `AllowQuorumSignature` `25s` guard + `15s` settle + **`90s` unmined-lock expiry** | *Theorem 7* |
| **Validator & Signer Censorship / Free-Riding** | Coordinator omitting peers' PoW or LLMQ shares | Fixed `3.50%`/seat (`10` seats) & `35% / N_Q` signer-only `"KTLQ"` (`50/50` `KTBRN` burn/accrued treasury), `5s` R35-1/`KTLQ` vetoes, `+5` missed primary Coord PoSe | *Theorem 8* |
| **Dual-Branch PoW+PoS Double-Sign** | Single node building PoW and PoS on same parent | `ActiveProposalGuard`, mandatory `vAdamCoordinatorSig` + `vchBlockSig`, `bad-cs-in-pow`, `600`-conf Stake Min Depth v2 | *Theorem 6 & 9* |
| **Leader DDoS / Committee Crash** | Targetable leader or silent committee members | MN PoBLS XOR fallback (`45s+`), same-track standby handover (`60s+`), relax `5 -> 3` (`120s+`), **Stage 4 Emergency `3 -> 0` (`300s+` at `12165+` MN / `1+` TN-RT)**, mid-epoch LLMQ top-up (`16600+` MN / `1+` TN-RT) | *Theorem 2 & 10* |

---

## 9. Comparative Positioning, Synchrony Boundaries, and Conclusion

### 9.1. Protocol Comparison Matrix (Table 5)

| Feature | Dash (`DIP3 + ChainLocks`) [3] | Algorand (`BA*`) [2] | Ouroboros Praos [9] | HotStuff [10] | KristaTech (`v2.6.0.0`) |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **Execution Substrate** | PoW Mining + MN LLMQ | Pure PoS Sortition | Pure PoS Epoch VRF | Staked/Perm BFT | Hybrid PoW+PoS + `10`-Seat Cooperative Work + MN LLMQ |
| **Proposer Privacy / Fallback** | Open PoW race (first hash wins) | Cryptographic sortition | Private epoch VRF | Deterministic view leader | `100%` MN VRF (`ADAM_MN_COORD_V6`) + PoBLS XOR MN Fallback |
| **Open-Entry Mining Guarantee** | Pool-centralized PoW | Stake-gated only | Stake-gated only | Permissioned/Staked | Dedicated `5` Free-Entry (`0 KRISTA`, `17.5%`) + `5` `250`-KRISTA Coin-Lock (`17.5%`) |
| **Header-Witness Isolation** | Separate `clsig` message | Certificate in block | VRF proof in header | Quorum Cert in block | `vQuorumSig` outside `GetHash()`; lag-1 `"KTLQ"` in `txPayee` $\rightarrow$ `rewarddb` |
| **Censorship Penalty & Split** | $47.5\%$ MN / $47.5\%$ Miner | Leader fee-only | Epoch stake reward | Application-defined | `45/35/20` (`10%` MN + `35%` LLMQ + `35%` ADAM + `20%` Prod); `50/50` Burn/Treasury |

### 9.2. Synchrony Boundaries and Engineering Notes

Under partial synchrony, `v2.6.0.0` assumes post-$\text{GST}$ inter-peer gossip completes comfortably inside $\Delta < 15\text{s}$ (`QUORUM_MIN_SLOT_SETTLE_SECS`), reinforced operationally by `3,000 ms` ADAM and `1,000 ms` LLMQ grace windows, `5s` PoBLS fallback boundary tolerance, and late `QUORUMSIGSHARE` tip collection + `BuildBestPrevBlockQuorumSignature` disjoint `0x02` BLS merge before `"KTLQ"` commitment (with `>= 90s` gap bypass on `KTLQ` omission vetoes). Whenever extreme asynchronous partitions temporarily violate $\Delta$, block progression pauses safely beneath $T_{\min} = 3$ (or steps down to `0` after `420s+` under Stage 4 Emergency Liveness at `12165+` Mainnet / `1+` TN-RT) and BFT supermajority locks until connectivity heals, after which `CBlockIndexWorkComparator` converges equal-work tips sub-second. Header-only validation (`ContextualCheckAdamBlockHeader` in `src/validation_adam.cpp`) verifies self-contained BLS proofs and puzzle work immediately while gating deterministic `SelectAdamNodes` and `GetActiveQuorum` checks on `!fOfflineHeaderSync && fHasDip3HeaderList` to avoid false DoS bans during headers-first sync or reorg, deferring full `CCoinsViewCache`-bound enforcement to `CheckAdamBlockConsensus` and `CheckAdamBlockLlmqRules`. Simultaneously, KTIP-0015 `rewarddb` eliminates `~85–90%` of annual micro-reward UTXO growth via deterministic 1-block-lag `4.20000000 KRISTA` auto-flushing (with `'U'` undo startup crash-ahead auto-unwind), and `v2.6.0.0` extends the stack with KTIP-0013 trustless shared masternodes (`OP_CTV`, `MuSig2`, `shmnoffer`/`shmnjoin`/`shmnocancel`, `Proto 71013`), `nAdamQuorumResilienceHeight = 16600` mid-epoch LLMQ turnover resilience, early-MN LLMQ ramp-in (`M < 25`), Best-Kernel PoS scanning, and Unified Coordinator PoS Auction.

### 9.3. Conclusion

Through **3-epoch `UpgradeIndex` consolidation** (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`), **KTIP-0016 strict 3-tier role separation** (`4,200 KRISTA` Masternodes governing Coordinator/LLMQs exclusively; `10`-seat ADAM miner committee isolating `5` `250 KRISTA` Coin-Lock + `5` `0 KRISTA` Free-Entry seats with $T = 5 \to T_{\min} = 3$, Stage 4 Emergency Liveness `3 -> 0` at `300s+` from `12165+` Mainnet / `1+` TN-RT, `16600+` mid-epoch LLMQ turnover resilience, and early-MN ramp-in when $M < 25$), **KTIP-0013 Trustless Shared Masternodes** (`OP_CTV`, `MuSig2`, Instant Coop Exit, `shmnoffer`/`shmnjoin`/`shmnocancel` `71013`), and **Best-Kernel PoS + Unified Coordinator PoS Auction**, **10-domain BLS12-381 key pinning**, stateless **4,080-permutation** coprime hashing chains, ultrametric **PoBLS** MN fallback, witness-isolated O(1) compact **BFT LLMQs** (`0x02`/`0x03`) with `90s` unmined-lock recovery and hash-committed `"KTLQ"` lag-1 signer-only receipts (`202+` Mainnet / `201+` TN-RT), **KTIP-0015 `rewarddb`** deferred UTXO-hygienic settlement (`4.20 KRISTA`), and **Model D `45/35/20`** incentives, KristaTech (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) establishes a mathematically verifiable balance between open decentralized mining access, UTXO scalability, and Byzantine finality under crash, omission, Sybil, free-riding, and grinding threats.

---

## References

[1] S. Nakamoto, "Bitcoin: A Peer-to-Peer Electronic Cash System," Whitepaper, 2008.

[2] Y. Gilad, R. Hemo, S. Micali, G. Vlachos, and N. Zeldovich, "Algorand: Scaling Byzantine Agreements for Cryptocurrencies," *Proc. ACM SOSP*, 2017, pp. 51–68.

[3] E. Duffield and D. Diaz, "Dash: A Payments-Focused Cryptocurrency," Dash Core Group Whitepaper & DIP3/DIP6/DIP7 Specifications, 2014–2019.

[4] S. Micali, M. Rabin, and S. Vadhan, "Verifiable Random Functions," *Proc. IEEE FOCS*, 1999, pp. 120–130.

[5] V. Bagaria et al., "Deconstructing the Blockchain to Approach Physical Limits," *Proc. ACM CCS*, 2019, pp. 1857–1873.

[6] G. Wood, "Ethereum: A Secure Decentralised Generalised Transaction Ledger," 2014.

[7] C. Dwork, N. Lynch, and L. Stockmeyer, "Consensus in the Presence of Partial Synchrony," *Journal of the ACM*, vol. 35, no. 2, pp. 288–323, 1988.

[8] D. Boneh, M. Drijvers, and G. Neven, "Compact Multi-Signatures for Smaller Blockchains," *ASIACRYPT 2018*, LNCS 11273, pp. 435–464 (and IETF CFRG `draft-irtf-cfrg-bls-signature` PoP/DST standards).

[9] B. David, P. Gaži, A. Kiayias, and A. Russell, "Ouroboros Praos: An Adaptively-Secure, Semi-Synchronous Proof-of-Stake Blockchain," *EUROCRYPT 2018*, LNCS 10821, pp. 66–98.

[10] M. Yin, D. Malkhi, M. K. Reiter, G. G. Gueta, and I. Abraham, "HotStuff: BFT Consensus with Linearity and Responsiveness," *Proc. ACM PODC*, 2019, pp. 347–356.

[11] D. Castro and B. Liskov, "Practical Byzantine Fault Tolerance," *Proc. USENIX OSDI*, 1999, pp. 173–186.

[12] P. Maymounkov and D. Mazières, "Kademlia: A Peer-to-Peer Information System Based on the XOR Metric," *Proc. IPTPS*, 2002, pp. 53–65.

[13] M. Ben-Or, "Another Advantage of Free Choice: Completely Asynchronous Agreement Protocols," *Proc. ACM PODC*, 1983, pp. 27–30.

[14] KristaTech Core Developers, "KRISTA Improvement Proposals (`KTIP-0002` through `KTIP-0016`)," `/doc/ktips/`, 2026.

[15] KristaTech Core Developers, "KristaTech (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) Consensus, Quorum & Reward Ledger Implementation (`src/adam/`, `src/validation_adam.cpp`, `src/llmq.cpp`, `src/crypto/bls.cpp`, `src/evo/deterministicmns.cpp`, `src/evo/rewardledger.cpp`, `src/evo/sharedmn.*`, `src/evo/sharedmnoffer.*`, `src/rpc/sharedmn.cpp`, `src/masternode-payments.cpp`, `src/consensus/upgrades.cpp`, `src/consensus/tx_verify.cpp`, `src/miner.cpp`, `src/net_processing.cpp`)," 2026.

[16] KristaTech Core Developers, "KristaTech (`v2.6.0.0`) System & Academic Whitepapers," `/doc/Whitepaper.md` and `/doc/Whitepaper_Academic.md`, 2026.
