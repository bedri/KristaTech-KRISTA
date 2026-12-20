# KristaTech (KRISTA): A Formal Specification of Quorum-Resilient Cooperative Consensus, Ultrametric BLS Proposer Selection, and Declarative Taproot Smart Contracts

**Protocol Baseline:** `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`)  
**Document Type:** Standalone Academic Whitepaper (`doc/Whitepaper_Academic.md`)  
**Keywords:** Byzantine Fault Tolerance, Cooperative Hybrid Consensus, 3-Tier Role Separation, Verifiable Random Functions, BLS12-381 Threshold Signatures, Ultrametric Leader Election, Native SegWit (BIP-141), Non-Turing-Complete Smart Contracts, Taproot (BIP-341), Deterministic Reward Ledger, Deflationary Tokenomics.

---

## Abstract

Public blockchain protocols face persistent tension among decentralization, resistance to adaptive Denial-of-Service (DoS) and leader-targeting attacks, liveness under partial synchrony, UTXO state bloat, and the verification complexity of general-purpose smart contract virtual machines. We present the formal architectural and security specification of **KristaTech (KRISTA)** (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`), a UTXO-based hybrid Proof-of-Work / Proof-of-Stake (PoW/PoS) blockchain governed by a consolidated three-epoch state machine (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`) that strictly separates Masternode finality and coordination from cooperative multi-algorithm mining, non-malleable quorum finality, BIP-141/144/341 witness segregation, KTIP-0013 trustless shared Masternodes (`OP_CTV + MuSig2 + Instant Coop Exit + shmnoffer/shmnjoin/shmnocancel`), modern Zero-OpenSSL / SQLite3 / BIP-352 / AssumeUTXO / Erlay node infrastructure, and declarative contract execution.

Under **KTIP-0016 strict three-tier role separation (`0 -> 250 -> 4,200 KRISTA`)**, **ADAM (A Decentralized Approach Model)** combines Verifiable Random Function (VRF) rolling seeds, deterministic **KTDIP3** masternode registry state (`evodb`, supporting `v2` single-owner and KTIP-0013 `v3` Taproot shared vaults), and BLS12-381 identity pinning while excluding `4,200 KRISTA` Masternodes entirely from the cooperative mining pool (`SelectAdamNodes`, with inactive/PoSe-banned MN owner keys excluded from the ADAM miner pool at `nAdamQuorumResilienceHeight = 16600` Mainnet / `1` Testnet & Regtest). Masternodes govern BFT finality and block coordination exclusively, whereas the cooperative ADAM committee spans **$N = 10$ non-Masternode miner seats** partitioned via dual-track quotas into `5` **Coin-Lock** seats (`250 KRISTA` CLTV, `100+` confirmation inputs) and `5` permanent **Free Entry** seats (`0 KRISTA`, adaptive `15–19`-bit `HashX11KVS` PoW, cap `150`) with bidirectional spillover (`10 KRISTA PoW-Lock` is deprecated and rejected unconditionally). Crucially, whenever `>= 5` Coin-Lock miners are active, uncollateralized Free Entry cannot displace any of the `5` Coin-Lock seats (`nAdamThresholdModelD = 5`, relaxing to `3` after `120s+` stalls, and from `nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` Testnet & Regtest relaxing under Stage 4 Emergency Liveness after `EMERGENCY_LIVENESS_TIMEOUT_SECS = 300` down to `0` [`300s -> 2`, `360s -> 1`, `420s+ -> 0`]), and no block can validate without an Active Masternode Coordinator signature and BFT quorum finality. At the proposer layer, primary Coordinators are drawn uniformly from matured Active Masternodes (`SHA256D(adamSeed || "ADAM_MN_COORD_V6")`), while **Proof of BLS (PoBLS)** induces an ultrametric fallback lottery over XOR distance $D_i = |T_i \oplus T_{\text{target}}|$ in $(\{0,1\}^{256}, \oplus)$ across Active Masternodes (`45s` timeout when $\ge 2$ MNs exist), paired with Best-Kernel UTXO Selection (`256`-batch scan) + Unified Coordinator PoS Auction (`800 ms` default, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2,500` ms) and a stateless sequential hashing chain across $P(17,3) = 4,080$ three-algorithm permutations weighted by odd coprime multipliers over $\mathbb{Z}_{2^{256}}$. Block finality is certified by dynamic **Long-Living Masternode Quorums (LLMQs)** of size $N_Q \in \{5, 9, 11, 15\}$ built via `BuildDeterministicQuorum` and sealed by flat 99-byte $O(1)$ compact aggregated BLS12-381 certificates (`FORMAT_COMPACT_AGG_BLS = 0x02`, or `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03` during P2PK fallback, enforcing $\lfloor 2N_Q/3 \rfloor + 1$ BFT supermajority without interactive VSS/DKG) whose witness data (`vQuorumSig`) is cryptographically isolated from `CBlockHeader::GetHash()` and anchored by lag-1 `"KTLQ"` quorum receipts enforced at **Block `202+` on Mainnet** (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`; `201+` on Testnet/Regtest), preventing post-hash signature malleability splits. Execution safety is achieved through **MESCAL**, a **stateless UTXO spending policy language** compiled from a loop-free JSON AST with strict depth ($32$) and step ($2,048$) bounds directly into **Native SegWit Taproot** (`OP_1 <32B>`, BIP-141/144/340/341/342 witness segregation and Bech32m output layer). Finally, KRISTA enforces an asymptotic **$210\text{M}$ hard cap** via Block-2 emissions ($17.0\text{ KRISTA}$ gross / $15.81\text{ KRISTA}$ net after a `7%` stateless `240`-block epoch Base Treasury) with a $2.15\%$ quarterly geometric decay ($S_{\max} \approx 204.95\text{M}$), **KTIP-0016 Model D (`45/35/20`)** economics (`10%` Passive MN, up to `35%` Signer-Only `"KTLQ"` LLMQ [scaling linearly as `35% * max(1, M) / 25` for `M < 25` with surplus shifted 1:1 to ADAM miners], `35%+` 10-seat ADAM miners at `3.50%` / `0.55335 KRISTA` base per solved seat, `20%` Producer [`17%` Staker + `3%` Coordinator on PoS]), `50/50` burn/treasury forfeiture on unclaimed slots, and **KTIP-0015 `rewarddb`** deterministic accrual (`4.20 KRISTA` Period-0 auto-flush threshold).

---

## 1. Introduction

Nakamoto consensus [1] demonstrated that open, permissionless networks can maintain an append-only ledger under computational majority assumptions. Nevertheless, more than a decade of deployment across Proof-of-Work (PoW), Proof-of-Stake (PoS), and masternode-assisted architectures [2, 3, 4] has exposed four recurring structural vulnerabilities:

1. **Economic Concentration and Single-Resource Monopoly:** Pure PoW systems trend toward hardware and energy oligopolies, whereas pure PoS designs exhibit wealth compounding without an external physical work floor ("nothing-at-stake" and costless chain simulation) [5].
2. **Predictable Proposer Targetability:** Protocols with deterministic lookahead schedules allow an adaptive adversary to selectively DoS, bribe, or eclipse upcoming leaders immediately prior to their slot, degrading liveness and enabling censorship.
3. **Entropy Grinding and Header Malleability:** When consensus witnesses participate in block-hash derivation or key rotations take effect immediately without maturity delays, block producers can grind keys, nonces, or quorum signature combinations to bias future committee elections.
4. **Virtual Machine Execution Hazards:** Turing-complete smart contract runtimes introduce unbounded state explosion, re-entrancy vectors, and non-deterministic gas markets orthogonal to UTXO value transfer [6].

### Contributions

This paper formalizes the unified **KristaTech (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`)** protocol stack and makes five concrete contributions:

- **C1 (Strict 3-Tier Role-Separated Cooperative Consensus):** We specify KTIP-0016 (`v2.3.1.0+`), proving that isolating `4,200 KRISTA` KTDIP3 Masternodes strictly into BFT LLMQ finality and PoBLS coordination (`SelectAdamNodes` excludes `masternodeKeys` from `minerPool`, with inactive/PoSe-banned MN owner keys excluded at `nAdamQuorumResilienceHeight = 16600` Mainnet / `1` TN-RT) while partitioning the $N = 10$ non-MN ADAM miner committee into `5` Coin-Lock (`250 KRISTA` CLTV) + `5` Free Entry (`0 KRISTA`, adaptive `HashX11KVS` `15–19` bit Mainnet) seats with bidirectional spillover and baseline threshold $T = 5$ (relaxing to $3$ after `120s+`, and to `0` under Stage 4 Emergency Liveness after `300s+` from `nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` TN-RT; `10 KRISTA PoW-Lock` deprecated) yields unconditional finality safety against miner coalitions and zero financial incentive to censor honest participants (*Theorems 3 and 6*).
- **C2 (Ultrametric PoBLS MN Rotation & Non-Malleable BLS12-381 Quorum Finality):** We formalize uniform primary Coordinator election over matured Active Masternodes (`SHA256D(adamSeed || "ADAM_MN_COORD_V6")`) and PoBLS ticket distance ranking over $(\{0,1\}^{256}, \oplus)$ (*Theorem 1*), pair it with $P(17,3) = 4,080$ stateless puzzle chains over bijective odd coprime multipliers modulo $2^{256}$ (*Theorem 2*), and specify witness-isolated dynamic BFT LLMQs ($N_Q \in \{5, 9, 11, 15\}$, threshold $\lfloor 2N_Q/3 \rfloor + 1$, lag-1 `"KTLQ"` receipts from Block `202+` Mainnet / `201+` Testnet & Regtest, and mid-epoch turnover fallback when epoch snapshot survivors `< 5` at `nAdamQuorumResilienceHeight = 16600` Mainnet / `1` TN-RT) with domain-separated BLS12-381 signatures and equivocation guards (*Theorems 4 and 5*).
- **C3 (Liveness-Preserving Graceful Degradation):** We specify an explicit real-time escalation protocol combining empty-vector placeholders, P2P grace windows (`3,000 ms` ADAM, `1,000 ms` LLMQ), Active-MN PoBLS coordinator fallback ($t \ge 45\text{s}$ when $\ge 2$ MNs exist), deterministic same-track non-MN standby handover ($t \ge 60\text{s}$), bounded threshold relaxation ($t \ge 120\text{s}$ from $T = 5$ down to $T_{\min} = 3$), and **Stage 4 Emergency Liveness** (`nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` TN-RT, `EMERGENCY_LIVENESS_TIMEOUT_SECS = 300`: `300s -> 2`, `360s -> 1`, `420s+ -> 0` with `< 3` non-MN miners permitted whenever an active MN Coordinator exists) (*Theorem 8*).
- **C4 (Declarative Non-Turing-Complete Taproot Contracts):** We define the formal BNF grammar, compilation semantics, termination bounds ($E_{\max} = O(k)$, max AST steps $2,048$, max depth $32$), and mandatory strict BIP-341 Taproot script-path integration paired with `OP_CTV` and `MuSig2` under `BASE_NETWORK` (*Theorem 9*).
- **C5 (Asymptotically Bounded `45/35/20` Model D Cryptoeconomics & `rewarddb`):** We prove closed-form geometric convergence to $S_{\max} \approx 204,948,837\text{ KRISTA}$ beneath the $210\text{M}$ hard cap (*Theorem 10*) and analyze the incentive compatibility of **KTIP-0016 Model D (`45/35/20`)**, **KTIP-0015 `rewarddb`** deferred UTXO-hygienic settlement (`4.20 KRISTA` Period-0 threshold, exact $L-1$ satoshi conservation), role-aligned PoSe scoring (`-5` `"KTLQ"`/coord recovery, `+5` missed primary coord only, `0` LLMQ non-signer), live self-renewing `PoL` (`1x–3x`), and zero-UTXO `OP_RETURN <"KTBRN">` burns.

### Paper Organization

Section 2 defines the system, cryptographic, and threat models alongside the consolidated three-epoch `UpgradeIndex` state machine, authoritative `v2.6.0.0` (`71013`) parameters, and `v2.5.0.0`–`v2.6.0.0` node/wallet/P2P hardening. Section 3 details the ADAM, PoBLS, hashing-chain, MPA / PoS Auction, and resiliency mechanisms. Section 4 establishes security and liveness theorems. Section 5 formalizes MESCAL. Section 6 presents the tokenomic proofs, `rewarddb` accounting, PoSe equilibrium, and reward matrix. Sections 7 and 8 position KRISTA within related work and examine synchrony assumptions and future formalization directions. Section 9 concludes.

---

## 2. System Model, Cryptographic Primitives, and Threat Model

### 2.1. Network and Timing Model

Nodes communicate over an asynchronous peer-to-peer overlay network (hardened via BIP-324 v2 encrypted transport and Sentry relay topology) subject to **partial synchrony** [7]: after an unknown Global Stabilization Time ($\text{GST}$), all messages sent between honest nodes arrive within a bounded delay $\Delta$. Local clocks across honest nodes remain synchronized within a small bounded drift relative to consensus block timestamps (`nTargetSpacing = 30s`, Time Protocol v2 `15s` slot alignment and `14s` future drift once `UPGRADE_MODELD` activates at Block `200`).

Because block time progression drives time-based coordination fallbacks ($45\text{s}$ Active-MN PoBLS rotation, $60\text{s}$ same-track miner standby handover, $120\text{s}$ threshold relaxation, and $300\text{s}$ Stage 4 Emergency Liveness from `nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` Testnet & Regtest), each node enforces `3,000 ms` ADAM solution grace windows and `1,000 ms` LLMQ signature grace windows when evaluating timely honest deliveries.

### 2.2. Participant Classes and KTIP-0016 Strict 3-Tier Role Separation

Under **KTIP-0016 (`v2.3.1.0+` / `v2.6.0.0`)**, KristaTech partitions consensus agents cleanly into three non-overlapping active roles (`0 -> 250 -> 4,200 KRISTA`) plus mature PoS/PoL coin stakers (with zero chain reset and unconditional deprecation of the historical `10 KRISTA` Funded `PoW-Lock` intermediate tier via `"bad-txns-powlock-deprecated"`):

1. **Tier 3 — Active Masternodes (`4,200 KRISTA`, KTDIP3):** Collateralized full nodes locking exactly `4,200 KRISTA` unspent (`BASE_NETWORK` active from Block `1`, supporting both `v2` single-owner and KTIP-0013 `v3` Taproot `OP_CTV + MuSig2 + Instant Coop Exit` shared vaults discovered via P2P `shmnoffer`/`shmnjoin`/`shmnocancel`), separating a cold owner key (`pubKeyOwner`) and payout script from a hot operator BLS12-381 key (`blsPubKeyOperator`), tracked deterministically in `evodb` via `ProRegTx`, `ProUpServTx`, `ProUpRegTx`, and `ProUpRevTx`. Under KTIP-0016, Active Masternodes are **strictly excluded from the ADAM miner committee** (`SelectAdamNodes` filters `masternodeKeys` out of `minerPool`; from `nAdamQuorumResilienceHeight = 16600` Mainnet / `1` Testnet & Regtest, inactive/PoSe-banned MN owner keys are also excluded in `GetAdamMinerPoolSnapshot`) and operate exclusively in dynamic `5 -> 9 -> 11 -> 15` BFT LLMQ signing (up to `35%` net pool, signer-only), Passive Masternode selection (`10%` net pool), and PoBLS Coordinator coordination (`3%` PoS Coordinator share; `20%` + fees on PoW blocks).
2. **Tier 2 — Coin-Lock Miners (`250 KRISTA` CLTV):** Non-Masternode miners locking `250 KRISTA` (`MINER_REGISTRATION_LOCK_AMOUNT`) via `OP_CHECKLOCKTIMEVERIFY`, subject to `ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100` confirmation inputs, max `1` Coin-Lock transaction per block (`ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1`), max `1` Coin-Lock output per transaction, and mandatory `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` binding. Holds **`5` dedicated seats** (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`, `17.5%` net pool) in the `10`-seat ADAM miner committee (`3.50%` / `0.55335000 KRISTA` per solved seat in Period 0).
3. **Tier 1 — Free Entry Miners (`0 KRISTA`, Always Open):** Uncollateralized non-Masternode miners (`0 KRISTA` output value, `IsZeroCoinPoWTransaction`; `MatchPoWLockRegistration` retained solely for `0 KRISTA`) prepending `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` and solving an adaptive 7-level recursive `HashX11KVS` challenge bound to `Hash(challenge || blsPubKey)` under domain `"SYBILV4"` (`15–19` leading zero bits on Mainnet / `12–16` Testnet / `8–12` Regtest, stepping $+1$ bit at `15/35/70/110` active keys), constrained to a `20`-block challenge freshness window (`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3 = 20`), `240`-block lease TTL (`ADAM_ZEROCOIN_POW_REG_PERIOD_V2 = 240`; `50` blocks post-Model-D on Testnet/Regtest), and pool cap of `150` distinct compressed keys (`MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150` in reorg-safe `"adamregcache_v5"`). Holds **`5` permanent permissionless seats** (`ADAM_MODELD_FREE_TRACK_QUOTA = 5`, `17.5%` net pool) in the `10`-seat ADAM miner committee (`3.50%` / `0.55335000 KRISTA` per solved seat in Period 0). Non-zero `MatchPoWLockRegistration` outputs (`10 KRISTA PoW-Lock`) are rejected unconditionally with `"bad-txns-powlock-deprecated"` across consensus, mempool, miner assembly, RPC, and Qt UI.
4. **PoS / PoL Stakers:** Coin holders staking mature UTXOs (`nStakeMinDepthV2 = 600` confirmations on Mainnet, enabling live PoS at Block `#602+`; `30` on Testnet; `2` on Regtest) under `UPGRADE_MODELD` (`200`) with baseline Proof-of-Stake (`1.0x`) or live self-renewing Proof-of-Lock (`PoL`, up to `3.0x`), earning `17.00%` of the net block pool plus `100%` of transaction fees.

### 2.3. Cryptographic Primitives and Assumptions

We assume standard computational hardness under the Random Oracle Model (ROM) for hash primitives:
- **Hash Primitives:** $\text{SHA256D}(\cdot)$, $\text{HASH160}(\cdot)$, `HashX11KVS` (7-level recursive multi-hash PoW registration puzzle), and the 17 single-pass puzzle hash functions `kUniformAlgos` are modeled as collision-resistant, preimage-resistant random oracles.
- **Elliptic Curve & Pairing Cryptography:** Transaction authentication uses `secp256k1` ECDSA (strict canonical low-S DER verification) and BIP-340/BIP-341 Schnorr signatures for Taproot key-path spending. Consensus VRF proofs, PoBLS tickets, and LLMQ threshold aggregation use BLS12-381 (`supranational/blst`) over pairing $e: \mathbb{G}_1 \times \mathbb{G}_2 \rightarrow \mathbb{G}_T$, assuming hardness of co-Computational Diffie-Hellman (co-CDH) and rogue-key mitigation via mandatory **Proof-of-Possession (PoP)** (`BLSDomain::PROTX_POP` and `OP_2DROP` miner PoP) plus strict domain-separation tags (DSTs) per protocol role [8].

### 2.4. Adversary Model

We consider a computationally bounded Probabilistic Polynomial-Time (PPT) Byzantine adversary $\mathcal{A}$ capable of:
- Generating arbitrary Sybil ECDSA and BLS keypairs (`0 KRISTA` Free Entry up to the `150`-key pool cap and adaptive `15–19`-bit `HashX11KVS` work budgets);
- Controlling an arbitrary coalition of Free Entry seats (up to all $5$ Free Entry seats, or even an arbitrary subset of non-Masternode ADAM miner seats across `Coin-Lock` and `Free Entry`) plus a minority fraction $f \le \lfloor (N_Q - 1)/3 \rfloor$ of active LLMQ Masternodes;
- Attempting transaction/header grinding, witness signature substitution, equivocation within a proposal slot, censorship of peer solutions, or selective omission of network messages prior to $\text{GST}$.

We assume $\mathcal{A}$ does **not** simultaneously control $\ge \lfloor 2N_Q/3 \rfloor + 1$ of active LLMQ Masternodes, does not control the elected honest Masternode Coordinator with overwhelming probability across consecutive slots, and cannot invert the underlying cryptographic primitives except with negligible probability $\text{negl}(\lambda)$ in security parameter $\lambda = 128$ (`secp256k1`/`BLS12-381`).

### 2.5. Consolidated Upgrade State Machine and Authoritative Parameters (`v2.6.0.0` / `71013`)

In `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`), KristaTech builds on the consolidated `Consensus::UpgradeIndex` (`src/consensus/params.h`, `src/consensus/upgrades.cpp`) 3-epoch state machine while keeping genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` strictly unchanged (**zero chain reset**):

**Table 1: Consolidated `Consensus::UpgradeIndex` State Machine (`v2.6.0.0`)**

| `Consensus::UpgradeIndex` | Label | Mainnet / Testnet / Regtest | Absorbed Consensus Rules & Semantics |
| :--- | :--- | :--- | :--- |
| **`BASE_NETWORK`** | `"Base"` | `0` (`ALWAYS_ACTIVE`) across all networks | Base network + permanent Block-1 rules (`nHeight >= 1` directly): SegWit/Taproot (`BIP-141/143/144/173/341/350`, `NODE_WITNESS`, `wtxid` compact blocks), `OP_CHECKTEMPLATEVERIFY` (`BIP-119`), `MuSig2` (`BIP-327`), `BIP-371/373` PSBT, **KTIP-0013 Rev 3 Trustless Shared Masternodes** (`CProRegTx`/`CProUpRegTx` v3 immutable `vPayees`, Instant N-of-N Coop Exit `0xfffffffd`, P2P `shmnoffer`/`shmnjoin`/`shmnocancel`), UTXO Hygiene (`OP_RETURN <"KTBRN">` zero-UTXO burn, `240`-block epoch Base Treasury), Adaptive Registration PoW (`HashX11KVS`, `15–19` bit Mainnet / `12–16` Testnet / `8–12` Regtest, `20`-block freshness, `240`-block lease, cap 150), KTDIP3 Deterministic Masternodes (`protx`, BLS12-381, `vQuorumSig` header-hash isolation), and KTIP-0015 Deterministic Accrued Reward Ledger (`rewarddb`, crash-ahead `'U'` undo auto-unwind since `v2.5.0.0`). |
| **`UPGRADE_MODELD`** | `"ModelD"` | `200` on Mainnet, Testnet, and Regtest | Unified Block-200 Hybrid Transition Epoch: `nVersion >= 12` PoS/PoL, `BIP65` CLTV, Time Protocol v2 (`15s` slot, `14s` drift), P2PKH block signatures, Stake Min Depth v2 (`600` confs Mainnet $\to$ PoS live at `#602+`; `30` Testnet; `2` Regtest), `10`-seat ADAM/PoMBL cooperative mining, Active-MN PoBLS coordinator handover, `nAdamQuorumEnforcementHeight = 200` (`0` Testnet/Regtest), `nTreasuryGovernanceStartHeight = 200` (`100` Regtest), `nAdamEmergencyLivenessHeight = 12165` Mainnet (`1` Testnet/Regtest), `nAdamQuorumResilienceHeight = 16600` Mainnet (`1` Testnet/Regtest), and KTIP-0016 Model D (`45/35/20`) economics. Lag-1 `"KTLQ"` LLMQ quorum receipts require `IsModelDActive(nHeight - 1)` and `nPrevHeight > nAdamQuorumEnforcementHeight`, activating at **Block `202+` on Mainnet** (`201+` Testnet/Regtest). |
| **`UPGRADE_TESTDUMMY`** | `"Test_dummy"` | `-1` (`NO_ACTIVATION_HEIGHT`) | Standard test/upgrade harness placeholder. |

*(Historical Evolution Note: Pre-`v2.3.1.0` development iterations gated individual milestones behind separate enum entries—`UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, and `UPGRADE_POMBL`. All 19 historical entries were cleanly retired and absorbed into `BASE_NETWORK` and `UPGRADE_MODELD` in `v2.3.1.0`.)*

**Table 2: Authoritative `v2.6.0.0` (`71013`) Consensus Parameters**

| Parameter | Symbol / Identifier | Mainnet Value | Testnet / Notes |
| :--- | :--- | :--- | :--- |
| Protocol & Min Peer Version | `PROTOCOL_VERSION`, `MIN_PEER_PROTO_VERSION` | `71013`, `71012` | `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`; zero chain reset |
| Block Spacing & Stake Maturity | `nTargetSpacing`, `nStakeMinDepthV2` | `30 s`, `600 blks` (`#602+` PoS) | Testnet `30 blks`, Regtest `2 blks` |
| Max Supply & Initial Reward | `nMaxMoneyOut`, $R_0$ | `210,000,000 KRISTA`, `17 KRISTA` | `15.81 KRISTA` net (`93%`); Blocks `0–1` mint `0` |
| Quarterly Decay | $d$, $B_{\text{blocks}}$ | `2.15%` / `259,200 blks` (~90d) | Asymptote $204,948,837$ KRISTA |
| 3-Tier Role Collateral | `MN : CoinLock : FreeEntry` | `4,200 : 250 : 0 KRISTA` | `10 KRISTA PoW-Lock` deprecated (`bad-txns-powlock-deprecated`) |
| ADAM Miner Committee | `ADAM_MODELD_MINERS_COUNT` | `10` (`5` Coin-Lock + `5` Free) | Bidirectional spillover; MNs strictly excluded |
| Committee Thresholds | `nAdamThresholdModelD`, $T_{\min}$, Emergency | `5`, `3` (`120s+`), `0` (`300s+` at `12165+`) | `EMERGENCY_LIVENESS_TIMEOUT_SECS = 300` (`300s->2`, `360s->1`, `420s+->0`); Testnet/Regtest `1` |
| Quorum Resilience Gate | `nAdamQuorumResilienceHeight` | `16,600` (`1` TN/RT) | LLMQ mid-epoch turnover top-up (`< 5` survivors) + inactive/PoSe-banned MN owner exclusion |
| Coordinator Election & Fallback | `ADAM_MN_COORD_V6`, `45s` XOR | Uniform over matured Active MNs | Fallback over Active MNs (`>= 2` MNs); `30s` slots |
| Key Maturity & Cooldowns | `ADAM_VRF_KEY_MATURITY`, `nProUpRegCooldownBlocks` | `100`, `100` blks | `nPoseReviveCooldownBlocks = 120` (`12` Test/Reg) |
| Dynamic LLMQ Sizing & BFT | $N_Q \in \{5,9,11,15\}$, $T_Q = \lfloor 2N_Q/3 \rfloor + 1$ | `4/5, 7/9, 8/11, 11/15` | `< 5` MN fallback caps CL at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` |
| Model D Split (`45/35/20`) | `PassiveMN : LLMQ : ADAM : Producer` | `10% : 35% : 35% : 20%` of net | PoS Producer: `17%` Staker (`+fees`) + `3%` Coordinator |
| KTIP-0015 `rewarddb` Ledger | Threshold, Inactivity, Prune, Cap | `4.20 KRISTA`, `2,880`, `259,200`, `16` | Ratio `21/85` (`1/10` Test/Reg); floor `0.01 KRISTA`; `'U'` undo auto-unwind |
| Base Developer Treasury | `strDeveloperFundAddress` (`7.0%` gross) | `KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP` | `240`-blk epoch payouts; dual custody from Block `200` |

### 2.6. Node, Wallet, Privacy, and P2P Modernization (`v2.5.0.0`–`v2.6.0.0`)

Beyond consensus invariants, KristaTech Core `v2.5.0.0`–`v2.6.0.0` (`develop`, `HEAD = bfe02fba2`, verified across `76` Boost C++ suites / `509` test cases, `2` Qt6 test classes / `25` explicit `Q_SLOTS` [`29` QTest checks], and `21` LibFuzzer targets) hardens the full node and wallet stack with zero consensus reset:

- **Zero-OpenSSL Cryptography & Hardened Runtime:** OpenSSL is completely unlinked (`NO_OPENSSL_LINKED`), replacing legacy primitives with a modern CSPRNG, ChaCha20-Poly1305/SHA/HMAC/AES, `secp256k1`, and `supranational/blst`; Security Waves 1A–3C add `IsAllowedRPCOriginHost`, `MAX_REST_MEMPOOL_TXS = 5000`, and `check-security` ELF/PE binary hardening.
- **Qt6 (`6.10.3`) & SQLite3 (`3.46.1`) Descriptor Wallets:** Static SQLite3 is the default backend for new wallets (`-legacywallet` retains BDB compatibility), supporting lossless in-place `migratewallet` (`0600` `.legacy.bak`, SHA-256 parity, `PRAGMA integrity_check`, zero restart) and simultaneous multi-wallet daemon/RPC operation via `WalletManager` (`-walletdir`, `-rpcwallet`, `createwallet`/`loadwallet`/`unloadwallet`/`listwallets`/`listwalletdir`; Qt GUI currently binds a single `WalletModel`). Core wallet upgrades include BIP-84/86 Taproot spendability (`TX_WITNESS_V1_TAPROOT` returning `ISMINE_SPENDABLE` in `src/script/ismine.cpp` whenever `GetTaprootSpendInfo` matches an owned internal key or spendable Tapscript leaf), BIP-380..390 Output Descriptors (`listdescriptors`/`importdescriptors`), POSIX-only HWI external signers (`-signer`, `enumeratesigners`, `walletprocesspsbt`, `30s` timeout, `4 MiB` cap), BIP-322 signing, and `v2.6.0.0` Coin-Lock RPC hygiene (explicit `"abandoned"` boolean in `WalletTxToJSON`, fee-only self-send visibility in `ListTransactions`, `CWallet::SweepExpiredCoinLockRegistrations`, and `IsCoinLockStaggerTurn`).
- **BIP-352 Silent Payments & State Scalability:** Non-interactive reusable payment codes (`ktsp1q...`, `getsilentpaymentaddress`, `decodesilentpaymentaddress`, `sendsilentpayment`, `scansilentpayments`, with full Qt6 UI) protect receiver privacy without on-chain address reuse. Storage and IBD scalability integrate Block Pruning (`-prune >= 550` MiB, `pruneblockchain`, BIP-159 `NODE_NETWORK_LIMITED`), BIP-157/158 compact block filters, MuHash3072 / `-coinstatsindex`, and **Tri-State AssumeUTXO** (`dumptxoutset`, `verifytxoutset`, `loadtxoutset`, `-assumeutxo=<h>:<blk>:<snap>`) committing UTXO MuHash, DIP3 MN list, KTIP-0015 Reward Ledger, and consensus auxiliary hashes, alongside `rewarddb` startup crash-ahead auto-unwind via persisted `'U'` undo records.
- **P2P Overlay, Mempool Policy & KTIP-0013 Marketplace (`Proto 71013`):** Transport and relay incorporate BIP-155 ADDRv2 (Tor v3 `ED25519-V3`, I2P, CJDNS; Tor v2 rejected), BIP-339 `WTXIDRELAY`, BIP-324 v2 P2P encryption, **BIP-330 Erlay** transaction set-reconciliation, `anchors.dat` outbound eclipse protection, and **BIP-125 RBF / TRUC v3 / P2A / 1P1C package relay** (`bumpfee`, `psbtbumpfee`, 3-horizon fee estimator, `testmempoolaccept`). KTIP-0013 trustless shared masternodes (`src/evo/sharedmn.*`, `src/evo/sharedmnoffer.*`, `src/rpc/sharedmn.cpp`) add a complete P2P marketplace over `shmnoffer` (`MSG_SHMN_OFFER = 21`, `>= 71011`), `shmnjoin` (`MSG_SHMN_JOIN = 22`, `>= 71013`), and `shmnocancel` (`MSG_SHMN_OFFER_CANCEL = 23`, `>= 71013`) with `KTSMOFFER1:`/`KTSMJOIN1:`/`KRISTA_SHMN_CANCEL_V1` packages, atomic `<datadir>/sharedmn_offers.dat` persistence, per-peer 60s sliding-window DoS limits (`10` offers / `20` joins / `10` cancels), `14` `sharedmn` RPC subcommands (`6` vault/exit + `8` marketplace), and full Qt6 `SharedMNOffersWidget` workflows.

---

## 3. Cooperative Dual-Layer Consensus Architecture

KristaTech separates block validation into three sequential phases per height $H$: **Role-Separated Election (ADAM)**, **Puzzle Solving & Active-MN Proposer Ranking (PoBLS)**, and **LLMQ BFT Aggregation & Block Verification**.

```
[Block H-1 Committed]
        |
        v
1. ADAM Election Layer (KTIP-0016 Strict 3-Tier Role Separation):
   - Compute Seed_H = SHA256D(Seed_{H-1} || VRFProof_{H-1})
   - Snapshot Active KTDIP3 MNs (Coordinator & LLMQ ONLY; excluded from minerPool)
   - Elect 1 Primary Coordinator uniformly over matured Active MNs ("ADAM_MN_COORD_V6")
   - Elect 10-Seat Non-MN Miner Committee (5 Coin-Lock + 5 Free Entry, bidirectional spillover)
        |
        v
2. Solving & PoBLS Layer:
   - Each of the 10 elected miners solves 3-perm puzzle (17 algos, P(17,3)=4080) on Seed_H || PubKey_i || Nonce
   - PoBLS Ticket T_i = SHA256D(blsPubKey_i || sigma_i || H), XOR distance D_i = |T_i XOR T_target|
   - t < 45s: Primary MN Coord leads | t >= 45s: Active-MN PoBLS XOR fallback | t >= 60s: Same-track miner standby
        |
        v
3. LLMQ Finalization & Validation:
   - Active LLMQ (N_Q in {5,9,11,15}) signs blockHash with BLSDomain::LLMQ_BLOCK
   - Aggregate threshold >= floor(2N_Q/3) + 1 -> attach isolated witness vQuorumSig
   - Peers verify >= T valid solutions (T=5 -> 3), Coord/Staker sigs, vQuorumSig, lag-1 "KTLQ" (201+), rewarddb 45/35/20
```

### 3.1. ADAM Deterministic Committee and Coordinator Selection

#### VRF Rolling Seeds and Key Maturity
To eliminate block-grinding entropy manipulation, the consensus seed at height $H$ evolves chained across consecutive headers:

$$\text{Seed}_H = \text{SHA256D}\left(\text{Seed}_{H-1} \mathbin{\Vert} \text{VRFProof}_{H-1}\right)$$

where $\text{VRFProof}_{H-1}$ is the deterministic BLS12-381 signature computed by the block $(H-1)$ Coordinator on $\text{Seed}_{H-2}$ under domain tag `BLSDomain::ADAM_VRF`. Because BLS12-381 signatures over `blst` are unique per `(sk, msg, DST)` triple, a Coordinator cannot explore alternative proofs to bias $\text{Seed}_H$. To prevent key-rotation grinding, `BASE_NETWORK` permanent Block-1 rules enforce `consensus.nProUpRegCooldownBlocks = 100` blocks between `ProUpRegTx` operator key updates (`bad-proupreg-cooldown`), while `SelectAdamNodes` grants Coordinator VRF priority strictly to `vrfMaturedKeys` satisfying `keyAge >= ADAM_VRF_KEY_MATURITY` ($100$ blocks), falling back to unmatured Active Masternodes only if no matured Masternode exists.

#### Strict 3-Tier Role Separation and 10-Seat Dual-Track Miner Election
At height $H \ge 200$ (`UPGRADE_MODELD`), `SelectAdamNodes` builds the deterministic candidate sets from `evodb` active KTDIP3 Masternodes (`BASE_NETWORK`) and `CCoinsViewCache` / `"adamregcache_v5"` active registration UTXOs, requiring valid $33$-byte compressed pubkeys and on-chain `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` bindings (while unconditionally rejecting non-zero `MatchPoWLockRegistration` outputs via `"bad-txns-powlock-deprecated"`). Crucially, **`masternodeKeys` are filtered out of `minerPool`**, ensuring zero overlap between Masternodes and the `10`-seat cooperative mining committee:

```text
Algorithm 1: SelectAdamNodes & ElectDualTrackValidators (KTIP-0016, N = 10 Non-MN Seats)
Input: Seed_H, Height H, Active MNs M, Coin-Lock CL (250 KRISTA), Free Entry FE (0 KRISTA)
Output: Ordered Miner Committee V[0..9], Primary MN Coordinator C*, Same-Track Standby Pools

1. Exclude M from cooperative miner pool: minerPool <- (CL union FE) \ M
   (at H >= nAdamQuorumResilienceHeight [16600 Mainnet / 1 TN-RT], inactive/PoSe-banned MN owner keys are also excluded in GetAdamMinerPoolSnapshot).
   Pre-12165 Mainnet: if |minerPool| < min(nAdamThresholdModelD, 3), return false.
   At H >= nAdamEmergencyLivenessHeight (12165 Mainnet / 1 TN-RT): allow |minerPool| < 3 (down to 0) whenever |M| > 0 (active MN Coordinator exists).
2. Primary Coordinator C* (Role-Separated MN Leadership):
   If M is non-empty:
     Let M_cand <- {pk in M : keyAge(pk) >= ADAM_VRF_KEY_MATURITY (100)}, or M if empty.
     Draw index u <- SHA256D(Seed_H || "ADAM_MN_COORD_V6") mod |M_cand|; set C* <- M_cand[u].
   Else (cold-start only when |M| = 0):
     Elect C* deterministically over ranked minerPool (matured CL -> CL -> Bootstrap -> FE).
3. Rank every pk in minerPool by R(pk) = SHA256D(Seed_H || pk) ascending:
   Partition into ranked Coin-Lock list L_CL and ranked Free Entry list L_FE.
4. Allocate dual-track quotas (ADAM_MODELD_MINERS_COUNT = 10):
     nTakeCL <- min(|L_CL|, 5);                     // ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5
     nTakeFE <- min(|L_FE|, min(5, 10 - nTakeCL));  // ADAM_MODELD_FREE_TRACK_QUOTA = 5
5. Bidirectional spillover up to min(10, |minerPool|):
   If nTakeCL + nTakeFE < min(10, |minerPool|):
     Fill remaining vacancies from unused L_CL first, then unused L_FE.
6. Sort selected (nTakeCL + nTakeFE) miners by R(pk) ascending to form V[0..9];
   Retain unused L_CL and L_FE in ascending R(pk) order as same-track standby pools.
```

Wallet automation (`AutoRegisterMiner` via `setgenerate`) mirrors this clean `0 -> 250 -> 4,200 KRISTA` progression operationally: `Coin-Lock` (`250 KRISTA`) auto-registration activates when $H \ge 200$ (`IsModelDActive`) either to renew an existing wallet Coin-Lock or to fill one of the `5` Coin-Lock seats (`nOtherActiveCoinLocks + nPendingOtherCoinLocks < 5`), automatically defaulting to `0 KRISTA` Free Entry (`HashX11KVS`, pool cap 150) otherwise so liquid capital remains available for `4,200 KRISTA` Masternode collateralization.

---

### 3.2. PoBLS XOR-Metric Proposer Ranking and LLMQ BFT Certification

#### Ultrametric Ticket Space and Active-MN Fallback Rotation
Every validator $i$ computes a deterministic BLS signature $\sigma_i$ under domain separation, and `ComputePoBLSTicket` and `ComputePoBLSTarget` map tickets and the height target into $\{0,1\}^{256}$:

$$T_i = \text{SHA256D}(pk_{\text{bls},i} \mathbin{\Vert} \sigma_i \mathbin{\Vert} H), \qquad T_{\text{target}} = \text{SHA256D}(\text{Seed}_H \mathbin{\Vert} H), \qquad D_i = T_i \oplus T_{\text{target}}$$

Under KTIP-0016, when $\ge 2$ Active Masternodes exist, `GetAdamFallbackCoordinatorCandidates` constructs fallback Coordinator candidates exclusively from valid Active Masternodes (falling back to non-MN committee miners only during cold start when $< 2$ MNs exist). `RankValidatorsByPoBLSDistance` ignores non-consensus local solution caches when computing canonical fallback order and sorts valid matured candidates (`keyAge >= ADAM_VRF_KEY_MATURITY`) in strictly ascending order of $D_i$.

**Theorem 1 (Ultrametric Uniformity of PoBLS Distance).** *Under the Random Oracle assumption for $\text{SHA256D}$ and deterministic BLS12-381 key derivation/pinning, $(\{0,1\}^{256}, d)$ with $d(x,y) = x \oplus y$ forms an ultrametric space in which each valid matured candidate $i \in \{1, \dots, K\}$ possesses independent uniform probability $1/K$ of achieving $\min_j D_j$.*

*Proof Sketch.* Identity ($x \oplus y = 0 \iff x=y$) and symmetry ($x \oplus y = y \oplus x$) follow directly from bitwise XOR over $\mathbb{F}_2^{256}$. For any $x, y, z \in \{0,1\}^{256}$ and bit position $k \in \{0, \dots, 255\}$, $(x_k \oplus z_k) = (x_k \oplus y_k) \oplus (y_k \oplus z_k)$, so the highest differing bit index of $x \oplus z$ cannot exceed $\max(\text{msb}(x \oplus y), \text{msb}(y \oplus z))$, establishing the strong ultrametric inequality $d(x,z) \le \max(d(x,y), d(y,z))$. Because $(pk_{\text{bls},i}, \sigma_i)$ is uniquely pinned on-chain (`evodb` or `CheckRegistrationBlsBinding`) and $T_{\text{target}}$ depends on $\text{Seed}_H$ finalized prior to reveal, $T_i$ acts as an independent pseudorandom draw in $[0, 2^{256}-1]$ per candidate $i$; XORing by fixed constant $T_{\text{target}}$ is a bijection on $\{0,1\}^{256}$, preserving uniformity and exact symmetry $\Pr[D_i = \min_j D_j] = 1/K$ (with ties resolved negligibly at $2^{-256}$ or deterministically by pubkey order). $\blacksquare$

#### Dynamic BFT LLMQs, Witness Isolation, and Lag-1 `"KTLQ"` Receipts
Active quorum size scales dynamically via `GetTargetQuorumSize(nActiveMNs)`:
$$N_Q = \begin{cases} 5 & n_{\text{MN}} < 25 \\ 9 & 25 \le n_{\text{MN}} < 50 \\ 11 & 50 \le n_{\text{MN}} < 100 \\ 15 & n_{\text{MN}} \ge 100 \end{cases}$$

From $H \ge 200$ on Mainnet and Testnet (`>= 800` Regtest), `GetActiveQuorum` runs `BuildDeterministicQuorum(nHeight)` against the epoch seed `seedHeight = ((nTargetHeight / quorumEpochInterval) * quorumEpochInterval) - 1` (`quorumEpochInterval = 100` Mainnet, `10` Testnet/Regtest) to assemble a Deterministic Quorum BLS Multi-Signature committee (via deterministic sorting and compact $O(1)$ 99-byte `FORMAT_COMPACT_AGG_BLS = 0x02` / `BuildCompactQuorumSignature` aggregation — or `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03` during P2PK bootstrap — rather than interactive Feldman/Pedersen VSS/DKG), intersecting active Masternodes at `pindexPrev` with the `seedHeight - 1` `evodb` snapshot ordered by $\text{SHA256D}(\text{Seed} \mathbin{\Vert} \text{collateralOutpoint} \mathbin{\Vert} \text{proTxHash})$. At `nHeight >= nAdamQuorumResilienceHeight` (`16600` Mainnet; `1` Testnet/Regtest), `ElectQuorumMembers` (`src/llmq.cpp`) enables mid-epoch turnover fallback: if surviving snapshot MNs drop below `5`, it deterministically tops up from currently valid active Masternodes before falling back. If $n_{\text{MN}} < 5$ during early bootstrap, `ElectQuorumMembers` retains all verified active Masternodes first and **caps fallback Coin-Lock seats at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2`** before Bootstrap/Free Entry candidates.

From `UPGRADE_MODELD` (`200`, `nAdamQuorumEnforcementHeight = 200` on Mainnet), every quorum signature verification `llmq::GetQuorumThreshold(N_Q)` enforces strict BFT supermajority $\lfloor 2N_Q/3 \rfloor + 1$ (`4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`), verifying pairing aggregation:

$$e\left(g_1, \sum_{j \in S} \sigma_j\right) = e\left(\sum_{j \in S} pk_{\text{op},j}, H_{\mathbb{G}_2}(\text{blockHash}; \text{DST}_{\text{LLMQ\_BLOCK}})\right)$$

where `blst` checks non-empty valid keys/signatures fail-closed. Critically, **`BASE_NETWORK` permanently isolates `vQuorumSig` from `CBlockHeader::GetHash()` from Block `1`** (`vQuorumSig` acts strictly as an external finality witness without altering the block's header hash), while hash-committed **lag-1 `"KTLQ"` `OP_RETURN` quorum receipts** inside `txPayee` enforce at **Block `202+` on Mainnet** (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`; `201+` on Testnet/Regtest) so block $H$ settles up to `35%` LLMQ rewards deterministically without reading `prevBlock.vQuorumSig` from disk. Peers also enforce equivocation resistance via `QUORUM_EQUIVOCATION_GUARD_SECS = 25` and `QUORUM_MIN_SLOT_SETTLE_SECS = 15` (`ComputeQuorumProposalSlot`), forbidding members from co-signing conflicting block hashes within the same coordinator slot or once threshold shares/headers have settled.

---

### 3.3. Stateless Multi-Algorithm Block Hashing Chain

Every V12 block header carries four ADAM extensions: `vAdamMiners` (`std::vector<CPubKey>`, spanning the `10` elected non-MN miner seats), `vAdamSolutions` (`std::vector<std::vector<unsigned char>>`), `vAdamVRFProof`, and `vAdamCoordinatorSig`. To make header hashing independent of external chain state (`CBlockHeader::GetHash()`), `nVersion >= 12` headers execute a deterministic sequential chain of length $M = |\text{vAdamMiners}|$ (while pre-Model-D `nVersion < 4` headers use `HashX11KVS` and other `nVersion < 12` headers use `SerializeHash`):

Under **Version 12 (`UPGRADE_MODELD`, Height 200+)**, for each seat $i \in \{0, \dots, M-1\}$:
1. Derive `roundHash_i = SHA256D(hashPrevBlock || i)` and odd coprime multiplier $m_i = (\text{roundHash}_i[0] \mid 1)$ clamped to $m_i \ge 3$.
2. Uniformly select a 3-permutation $(\text{algo}_1, \text{algo}_2, \text{algo}_3)$ via `GetAdam3PermutationAlgos(hashPrevBlock, vAdamMiners[i])` over the $17$ single-pass algorithms `kUniformAlgos` (`blake`, `bmw`, `groestl`, `jh`, `keccak`, `skein`, `luffa`, `cubehash`, `shavite`, `simd`, `echo`, `DoubleSHA256`, `hamsi`, `fugue`, `shabal`, `whirlpool`, `haval` — deliberately excluding `X11KVS` to prevent asymmetric CPU advantage), yielding $P(17,3) = 4,080$ distinct chains.
3. Let initial input $X_0 = \text{SerializedHeader}$ and $X_{i>0} = H_{i-1}$. Compute nested rounds ($k_i = i + 1$):

$$H_i^{(3)} = \text{Hash}_{\text{algo}_3}(X_i), \quad H_i^{(2)} = \text{Hash}_{\text{algo}_2}\big((H_i^{(3)} \cdot k_i) \bmod 2^{256}\big), \quad H_i = \big(\text{Hash}_{\text{algo}_1}((H_i^{(2)} \cdot k_i) \bmod 2^{256}) \cdot m_i\big) \bmod 2^{256}$$

The final $H_{M-1}$ is the canonical block hash.

**Theorem 2 (Bijectivity and Entropy Preservation Modulo $2^{256}$).** *For every round $i$ with odd multiplier $m_i \ge 3$ (or any $m_i \equiv 1 \pmod 2$), the map $\phi_i(x) = (x \cdot m_i) \bmod 2^{256}$ is a bijection on $\mathbb{Z}_{2^{256}}$, incurring zero entropy loss.*

*Proof.* Since $m_i = \text{roundHash}_i[0] \mid 1$ sets the least significant bit, $m_i$ is strictly odd ($\gcd(m_i, 2) = 1$). Because the modulus $2^{256}$ has unique prime factor $2$, $\gcd(m_i, 2^{256}) = 1$, so $m_i \in \mathbb{Z}_{2^{256}}^{\times}$ admits a unique modular multiplicative inverse $m_i^{-1} \bmod 2^{256}$ by Euler's theorem ($m_i^{\varphi(2^{256})-1} \bmod 2^{256}$). Hence $\phi_i$ is invertible, bijective, preserves min-entropy $H_\infty(\phi_i(U)) = H_\infty(U)$, and non-commutatively binds round order across $i = 0 \dots M-1$. $\blacksquare$

---

### 3.4. Hybrid Staking Kernel (MPA), Best-Kernel Auction & Dual-Signature PoS Blocks

From Block `200` (`UPGRADE_MODELD`), KRISTA activates **PoS** alongside **MPA** (`CalculateMPAWeight` in `src/kernel.cpp`). Voluntary Proof-of-Burn (`6.0x`) and Proof-of-Masternode (`1.25x`) multipliers remain permanently retired, narrowing consensus kernel weighting to two verifiable stake commitments seeded by a $256$-bit branch-isolated `v2StakeModifier` (`SetNewStakeModifier(prevoutId)`):

1. **Proof of Stake (PoS Baseline):** $W_{\text{PoS}} = \text{Amount}$ (`1.0x`), requiring `nStakeMinDepthV2 = 600` confirmations on Mainnet (enabling live PoS at Block `#602+`; `30` on Testnet; `2` on Regtest).
2. **Live Self-Renewing Proof of Lock (`PoL`):** For absolute (`OP_CHECKLOCKTIMEVERIFY`) or relative (`OP_CHECKSEQUENCEVERIFY`) block-height timelocked outputs with remaining lock duration $L \ge 0$ (`0 < lockTime < 500,000,000`),

$$W_{\text{PoL}} = \text{Amount} \times \left(1 + \gamma \cdot \min\left(\frac{L}{L_{\max}}, 1.0\right)\right), \qquad \gamma = 2.0, \; L_{\max} = 50,000 \text{ blocks}$$

granting up to a `3.0x` kernel weight multiplier. Under `IsValidPoLSelfRenewal`, canonical `TX_CLTV_TIMELOCK` UTXOs can stake live without unlocking provided the coinstake spends strictly $1$ input (`vin.size() == 1`), keeps `vout[1].scriptPubKey == prevout.scriptPubKey`, and preserves `vout[1].nValue >= prevout.nValue` (preventing stake-splitting and enforcing full principal + reward re-lock, even when `rewarddb` flushes settle simultaneously in `tx[1]`). Unexpired CLTV outputs remain strictly unspendable by regular transactions.

Kernel evaluation enforces $\text{KernelHash} < \text{Target} \times \lfloor W_{\text{Total}} / 100 \rfloor$. In `v2.6.0.0`, **`CWallet::CreateCoinStake`** scans all eligible UTXOs in batches of `STAKE_SCAN_BATCH_SIZE = 256` keeping top `MAX_BEST_STAKE_CANDIDATES = 4` ranked by `IsBetterPoSKernelScore` (`src/kernel.cpp`), while **`ThreadPoSCoordAuction`** (`src/adam/adam_pos_coord.cpp`) runs a unified `-poscoordauctionms` auction (`800 ms` default, max `2,000 ms`, `MAX_CANDIDATES = 64`) in which local and remote `POSCOORDREQ` stakers (`32/15s` peer and `64/15s` `/16` rate limits) compete fairly inside `ADAM_SLOT_PRIORITY_WINDOW_MS = 2,500` ms. Furthermore, **every PoS block unconditionally requires two independent cryptographic signatures**:
- **`vAdamCoordinatorSig`:** Active Masternode Coordinator BLS12-381 signature authenticating cooperative committee consensus;
- **`vchBlockSig`:** `secp256k1` signature by the staking UTXO owner locking the block's coinstake and transactions.
Single-signature PoS blocks are rejected under all conditions.

---

### 3.5. Quorum Resiliency, Placeholders, Standby Handover, and Liveness Protocol

To eliminate single-node stall risks without compromising safety, block assembly follows a deterministic escalation time schedule elapsed since `pindexPrev->GetBlockTime()` (`src/consensus/adam_state_machine.h`, `src/consensus/params.h` `GetAdamEffectiveThreshold`):

**Table 3: Cooperative Resiliency, Handover & Emergency Liveness Schedule**

| Window ($t$ elapsed) | Active Authority & Resiliency Action | Anti-Censorship & Safety Invariants |
| :--- | :--- | :--- |
| $0 \le t < 45\text{s}$ | **Primary MN Coordinator Exclusivity** (`C*`) collects partial solutions across the `10` miner seats (`5` Coin-Lock + `5` Free Entry). | Nodes enforce `3,000 ms` ADAM / `1,000 ms` LLMQ grace windows; silent miner seats insert `std::vector<unsigned char>()` placeholders (`0%` payout). |
| $t \ge 45\text{s}$ | **Active-MN PoBLS Fallback Proposer Rotation** (`FALLBACK_COORDINATOR_TIMEOUT_SECS = 45`), advancing every `30s` across XOR-ranked Active MNs (`GetAdamFallbackCoordinatorCandidates`, when $\ge 2$ MNs exist). | Secondary MN proposers retain identical cooperative rules; no change to miner seat awards or VRF lineage rules beyond legitimate proposer handover (`+5` PoSe only on missed primary Coord). |
| $t \ge 60\text{s}$ | **Same-Track Miner Standby Handover** (`COMMITTEE_FALLBACK_TIMEOUT_SECS = 60`, `30s` slots): silent primary seat $i$ handed over strictly within non-MN track (`CL->CL`, `FE->FE`). | Masternodes remain strictly excluded from miner standby pools; LLMQs veto `qblockprop` proposals substituting any primary seat whose valid solution was locally cached (`>= 5s` in `mapAdamSolutionFirstSeen` / any cached at $t \ge 60\text{s}$). |
| $120\text{s} \le t < 300\text{s}$ | **Bounded Threshold Relaxation** (`THRESHOLD_RELAXATION_TIMEOUT_SECS = 120`): required miner solutions relax by `1` every `60s` from `nAdamThresholdModelD = 5` (Mainnet/Regtest; `3` Testnet). | Pre-emergency floor `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`; mandatory MN Coordinator signature (`vAdamCoordinatorSig`) and BFT LLMQ `vQuorumSig` remain strictly non-relaxable. |
| $t \ge 300\text{s}$ *(Stage 4, `12165+` MN / `1+` TN-RT)* | **Emergency Liveness Relaxation** (`EMERGENCY_LIVENESS_TIMEOUT_SECS = 300`, `nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` TN-RT): `GetAdamEffectiveThreshold` relaxes below `3` down to `0` (`300s -> 2`, `360s -> 1`, `420s+ -> 0`); `SelectAdamNodes` permits `< 3` (down to `0`) non-MN miners whenever an active MN Coordinator exists. | Prevents permanent chain halt under total non-MN miner outage; mandatory MN Coordinator signature (`vAdamCoordinatorSig`) and BFT LLMQ `vQuorumSig` remain strictly non-relaxable. |

In `CheckBlock`, peers validate committee membership at elapsed time $t$ via `ValidateAdamCommitteeForTime(..., pView)`, verify `vAdamSolutions.size() == vAdamMiners.size()`, skip empty vectors as **unsolved placeholders** (`0` solutions counted, `0%` payout), verify each non-empty solution's 3-permutation puzzle difficulty and `33`-byte compressed pubkey signature, and enforce `validSolutions >= GetAdamEffectiveThreshold(H, t)`.

---

## 4. Formal Security and Liveness Analysis

We establish six foundational security and liveness theorems governing the integrated `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) protocol.

**Theorem 3 (3-Tier Role Separation, Free-Entry Sybil Bound, and Finality Capture Safety).** *Suppose an adversary $\mathcal{A}$ controls all $5$ Free Entry seats (or even all $10$ non-Masternode seats in the ADAM miner committee $V[0..9]$) plus a Byzantine coalition of $f_{\text{MN}} \le \lfloor (N_Q - 1)/3 \rfloor$ active KTDIP3 Masternodes. Then: (1) $\mathcal{A}$ cannot unilaterally finalize a valid block (`vQuorumSig`) without BFT LLMQ Masternode signatures, and with $\ge 5$ active honest Coin-Lock validators, Free Entry Sybils are strictly capped at `5` seats and cannot displace any of the `5` Coin-Lock seats satisfying $T = 5$; and (2) whenever $\ge 1$ honest Active Masternode exists, non-Masternode Sybils exercise zero selection weight in primary Coordinator election (`SHA256D(adamSeed || "ADAM_MN_COORD_V6")`).*

*Proof Sketch.* By compile-time assertions verified in `src/adam.h`:
$$\text{ADAM\_MODELD\_COIN\_LOCK\_TRACK\_QUOTA} + \text{ADAM\_MODELD\_FREE\_TRACK\_QUOTA} = 5 + 5 = 10 = \text{ADAM\_MODELD\_MINERS\_COUNT}$$
First, `SelectAdamNodes` removes all `masternodeKeys` from `minerPool`, establishing disjointness $M \cap V[0..9] = \emptyset$. Every post-Block-200 block (`UPGRADE_MODELD`) requires both an Active Masternode Coordinator signature `vAdamCoordinatorSig` and an aggregated BLS12-381 LLMQ finality certificate `vQuorumSig` satisfying `llmq::GetQuorumThreshold(N_Q) = floor(2 N_Q / 3) + 1`. Because $f_{\text{MN}} \le \lfloor (N_Q - 1)/3 \rfloor < \lfloor 2N_Q/3 \rfloor + 1$ (and any $< 5$ MN bootstrap fallback caps Coin-Lock LLMQ seats at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2`), even complete capture of all $10$ miner seats cannot forge `vQuorumSig` or bypass Coordinator signing. Second, within the $10$-seat miner committee, whenever $\ge 5$ Coin-Lock (`250 KRISTA` CLTV, `100+` conf inputs, max `1` tx/block) validators exist, `ElectDualTrackValidators` guarantees all `5` Coin-Lock seats (`>= nAdamThresholdModelD = 5`) and caps uncollateralized Free Entry representation at `5` seats (while `10 KRISTA PoW-Lock` is unconditionally rejected via `"bad-txns-powlock-deprecated"`), and Free Entry flooding is bounded by adaptive `15–19`-bit `HashX11KVS` PoW (`15 / 35 / 70 / 110` thresholds), `20`-block freshness, `240`-block lease, and the `150`-key cap. Finally, primary Coordinator selection samples uniformly over `vrfMaturedKeys` Active Masternodes (`M` non-empty), assigning $0$ primary Coordinator probability to non-MN miners. $\blacksquare$

**Theorem 4 (Rogue-Key and Cross-Domain Replay Resistance).** *Under the co-CDH assumption in BLS12-381 and collision resistance of SHA-256, $\mathcal{A}$ cannot forge an aggregated LLMQ signature via rogue-key cancellation or replay a BLS signature generated in one protocol sub-context (`ADAM_VRF`, `ADAM_COORD`, `ADAM_SOL`, `POS_BLOCK`, `POS_COORD_REQ`, `PROTX_UPSERV`, `PROTX_UPREV`, `LLMQ_BLOCK`, `LLMQ_TREASURY`) into another.*

*Proof Sketch.* Rogue-key attacks against linear public-key aggregation ($\sum pk_j$) require setting $pk_{\text{adv}} = g_1^{sk^*} \cdot (\prod pk_{\text{honest}})^{-1}$ without knowing $\text{dlog}(pk_{\text{adv}})$ [8]. KRISTA enforces an explicit Proof-of-Possession on every BLS key registration: `ProRegTx`/`ProUpRegTx` v2/v3 validates `blsPoP` under unique DST `BLS_POP_BLS12381G2_XMD:SHA-256_SSWU_RO_POP_KRISTA_DIP3_POP_V1_`, while non-MN registrations (`Coin-Lock` and `Free Entry`) enforce `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` in `CheckRegistrationBlsBinding` alongside uniqueness tracking in `"adamregcache_v5"` and `evodb`. Furthermore, `GetBLSDomainTag` (`src/crypto/bls.cpp`) binds every verification context to one of nine mutually disjoint ciphersuite DST strings (`..._KRISTA_<DOMAIN>_V1_`), separating hash-to-curve generators $H_{\mathbb{G}_2}(m; \text{DST}_a) \ne H_{\mathbb{G}_2}(m; \text{DST}_b)$ except with negligible probability. $\blacksquare$

**Theorem 5 (Seed Non-Grinding and Witness Non-Malleability).** *A Coordinator cannot bias $\text{Seed}_H$ by varying signatures over fixed $\text{Seed}_{H-2}$, cannot front-run election through instant key rotation, and cannot split peers into inconsistent block hashes or payout schedules by permuting LLMQ signers inside `vQuorumSig`.*

*Proof Sketch.* (1) BLS12-381 signatures are deterministic and unique for fixed $(pk_{\text{bls}}, \text{msg}, \text{DST})$, leaving zero nonce degrees of freedom to grind $\text{VRFProof}_{H-1}$ (empty `ecdsaSig` required for KTDIP3 operators; unique registration-pinned `blsPubKey` for non-MN miners). (2) `ProUpRegTx` enforces `nProUpRegCooldownBlocks = 100`, and `SelectAdamNodes` requires `ADAM_VRF_KEY_MATURITY = 100` blocks before new/rotated keys enter `vrfMaturedKeys`, bounding rotation frequency well beyond prediction horizons. (3) Under `BASE_NETWORK` (`ALWAYS_ACTIVE = 0`, Block `1+`), `CBlockHeader::GetHash()` excludes `vQuorumSig`, while lag-1 `"KTLQ"` `OP_RETURN` quorum receipts committed inside `txPayee` (`202+` Mainnet, `201+` Testnet/Regtest) fix the rewarded signer set deterministically in transaction Merkle roots, rendering post-hash `vQuorumSig` subsets invariant with respect to block identity, `rewarddb` credits, and subsequent $\text{Seed}$ evolution. $\blacksquare$

**Theorem 6 (Censorship Non-Profitability and Role-Aligned PoSe Incentive Compatibility).** *In any KTIP-0016 Model D block ($H \ge 200$), omitting a valid timely miner solution $s_i$ or a valid lag-1 `"KTLQ"` quorum signer strictly yields non-positive marginal revenue $\Delta \Pi_{\text{coord}} \le 0$ for the Coordinator, Passive MN Winner, and fellow committee members, while Coordinator omission incurs expected PoSe penalty loss via on-chain fallback replacement.*

*Proof Sketch.* Under KTIP-0016 Model D (`45/35/20` of the `93%` net pool, `IsModelDActive`) and KTIP-0015 (`rewarddb`), payouts satisfy:
- Producer / Coordinator share fixed at exact $20\%$ (`20%` PoW immediate; `17%` Staker immediate + `3%` Coordinator accrued in PoS), independent of $|\{i : s_i \ne \emptyset\}| \ge T$ and $|\text{signers}(H-1)| \ge T_Q$;
- Passive MN Winner fixed at exact $10\%$ (accrued in `rewarddb`);
- Signer-Only LLMQ pool (up to $35\%$, scaling as $35\% \cdot \max(1, M)/25$ when $M < 25$) divided at **exact $35\% / N_Q$ steady-state per verified `"KTLQ"` signer** (`202+` Mainnet / `201+` Testnet & Regtest, accrued in `rewarddb`);
- ADAM Miner Committee pool ($35\%$ steady-state + any $M < 25$ ramp-in shift, $10$ non-MN seats) divided at **exact $35\% / 10 = 3.50\%$ base per solved seat** ($0.55335000\text{ KRISTA}$ in Period 0 when $M \ge 25$, zero remainder when $10/10$ solve, accrued in `rewarddb`).
Each omitted miner seat $i$ or omitted LLMQ signer slot $j$ does **not** redistribute to other miners, signers, or the Producer; instead, its exact unclaimed share enters `nUnclaimedPartSplit` / unclaimed LLMQ splits and is forfeited **50% to immediate zero-UTXO Protocol Burn (`OP_RETURN <"KTBRN">`)** and **50% to the Accrued Developer Treasury (`rewarddb`)**. Concurrently, locally cached miner solutions older than $5\text{s}$ (`mapAdamSolutionFirstSeen`), standby substitutions at $t \ge 60\text{s}$ overriding cached primary miners, or `"KTLQ"` omissions of `>= 5s`-seen `H-1` signers (`< 90s` gap) trigger automatic LLMQ `qblockprop` / `PROPOSEBLOCK` vetoes, causing Coordinator timeout at $t = 45\text{s}$ and Active-MN PoBLS fallback replacement. Under KTIP-0016 on-chain PoSe scoring (`src/evo/deterministicmns.cpp`), verified `"KTLQ"` signers (`vVerifiedLlmqSigners`) and the active signing Coordinator (`signingCoordKey`) each recover $\Delta \text{PoSe} = -5$, LLMQ non-signers incur $\Delta \text{PoSe} = 0$, and **only** a missed primary Coordinator replaced on-chain (`missedPrimaryCoordKey`) accrues $\Delta \text{PoSe} = +5$ (with `nPoseReviveCooldownBlocks = 120` upon ban). Thus attempting censorship forfeits the $20\%$ (or $3\%$) Coordinator share, loses $-5$ PoSe recovery, and risks $+5$ PoSe penalty, yielding $\Delta \Pi_{\text{coord}} \le 0$ unconditionally. $\blacksquare$

**Theorem 7 (Nothing-at-Stake and Pre-Computation Mitigation).** *Generating a competing block on a minority fork incurs genuine thermodynamic PoW work $\ge T$ distinct multi-algorithm puzzle solutions across the `10`-seat committee, adaptive `15–19`-bit Mainnet `HashX11KVS` registration cost (or `250 KRISTA` CLTV lockup), and $\ge \lfloor 2N_Q/3 \rfloor + 1$ Masternode LLMQ signatures, while pre-computing winning PoBLS tickets prior to $\text{Seed}_H$ succeeds with probability $\le \text{negl}(\lambda)$.*

*Proof Sketch.* Even for PoS/PoL blocks ($H \ge 200$, live on Mainnet from `#602+`), `CheckBlock` requires `vAdamCoordinatorSig`, `vQuorumSig` ($\lfloor 2N_Q/3 \rfloor + 1$ Masternode BLS12-381 signatures), and $\ge T$ valid puzzle solutions bound to $\text{Seed}_H \mathbin{\Vert} pk_i \mathbin{\Vert} \text{Nonce}_i$ across 3-permutation chains ($17$ algorithms), preventing costless PoS equivocation across forks. Under `BASE_NETWORK` permanent Block-1 rules, `"SYBILV4"` Free Entry preimages commit to `Hash(challenge || blsPubKey)` with a `20`-block challenge freshness window (`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3 = 20`) and adaptive `15–19`-bit difficulty (`10 KRISTA PoW-Lock` deprecated), preventing key-preimage reuse across blocks, while `PoBLS` tickets $T_i$ depend on $\text{Seed}_H$ finalized only upon block $H-1$ acceptance. $\blacksquare$

**Theorem 8 (Conditional Liveness Under Crash and Omission Faults).** *Post-$\text{GST}$ with message delay $\Delta < 15\text{s}$, if at least $\lfloor 2N_Q/3 \rfloor + 1$ active LLMQ Masternodes remain online and honest (with $\ge 2$ Active MNs for fallback coordination), KRISTA produces a certified block within bounded time $t_{\max}$ whenever at most $7$ primary miner seats fail pre-`12165` Mainnet — and even under total non-MN miner outage (up to all $10$ seats silent) once `nAdamEmergencyLivenessHeight` (`12165` Mainnet / `1` Testnet & Regtest) is active.*

*Proof Sketch.* If primary MN Coordinator $C^*$ fails by $t = 45\text{s}$, Active-MN PoBLS fallback (`GetAdamFallbackCoordinatorCandidates`) deterministically advances every $30\text{s}$ through online matured Active Masternodes until reaching an honest standby proposer (which holds since $\lfloor 2N_Q/3 \rfloor + 1 \ge 2$ honest Active MNs are online). If up to $7$ primary miner seats in $V[0..9]$ are silent, at $t = 60\text{s}$ same-track standby substitution replaces silent seats with live standby miners of the same non-MN track (`CL -> CL`, `FE -> FE`); if standby pools are exhausted, threshold relaxation beginning at $t = 120\text{s}$ (`-1` every `60s`) descends from $T = 5$ to `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3` solved seats ($3 \le 10 - 7$). For $H \ge \text{nAdamEmergencyLivenessHeight}$ (`12165` Mainnet / `1` TN-RT), Stage 4 Emergency Liveness activates at $t = \text{EMERGENCY\_LIVENESS\_TIMEOUT\_SECS} = 300\text{s}$, stepping `GetAdamEffectiveThreshold` below `3` (`300s -> 2`, `360s -> 1`, `420s+ -> 0`) while `SelectAdamNodes` permits `< 3` (down to `0`) non-MN miners whenever an active MN Coordinator exists. Meanwhile, at $H \ge \text{nAdamQuorumResilienceHeight}$ (`16600` Mainnet / `1` TN-RT), `ElectQuorumMembers` tops up mid-epoch snapshot survivors below `5` from currently valid MNs. Finally, because at least $\lfloor 2N_Q/3 \rfloor + 1$ honest LLMQ Masternodes observe the sole settled valid proposal within $\Delta < \text{QUORUM\_MIN\_SLOT\_SETTLE\_SECS} = 15\text{s}$ and are unblocked by the `25s` equivocation guard across slot boundaries, `vQuorumSig` reaches threshold $\lfloor 2N_Q/3 \rfloor + 1$ and finalizes the block. $\blacksquare$

---

## 5. MESCAL: Declarative Stateless UTXO Spending Policy Language

**MESCAL (Minimalistically Envisioned Smart Contract Assembling Language)** (`src/script/mescal.cpp`) is a declarative **stateless UTXO spending policy language** (Bitcoin Miniscript class, with zero global mutable storage) that compiles JSON policy templates directly to consensus-verified `CScript` bytecode and **Native SegWit Taproot** (`OP_1 <32B>`, BIP-141/144/340/341/342, including `"target": "tapscript"` / `OP_CHECKSIGADD` multisig) leaves with witnesses carried natively in `scriptWitness` (`empty scriptSig`).

### 5.1. Formal Grammar and Compilation Semantics

A MESCAL program $P$ is a JSON document containing declarations (`basic`, optional `condition`), an action pipeline (`contract`), and a selector (`active_contract`). Its context-free grammar in Backus-Naur Form (BNF) is:

```bnf
<contract_file>         ::= "{" <decl_section> "," <contract_section> "," <active_field> "}"
<decl_section>          ::= <basic_section> | <basic_section> "," <condition_section>
<basic_section>         ::= "\"basic\":" "{" <basic_map> "}"
<basic_map>             ::= <basic_entry> | <basic_map> "," <basic_entry>
<basic_entry>           ::= "\"" <id> "\":" "{" "\"role\":" <role> "," "\"inputs\":" "[" <inputs> "]" ["," <opts>] "}"
<condition_section>     ::= "\"condition\":" "{" <cond_map> "}"
<cond_map>              ::= <cond_entry> | <cond_map> "," <cond_entry>
<cond_entry>            ::= "\"" <id> "\":" "{" "\"role\":" "\"if-condition\"" ","
                            "\"expressions\":" "[" <action_list> "]" ","
                            "\"true\":" "[" <action_list> "]" ","
                            "\"false\":" "[" <action_list> "]" "}"
<contract_section>      ::= "\"contract\":" "{" "\"" <id> "\":" "{" "\"actions\":" "[" <action_list> "]" "}" "}"
<action_list>           ::= <action_ref> | <action_list> "," <action_ref>
<action_ref>            ::= "{" "\"type\":" ("\"basic\"" | "\"condition\"") "," "\"name\":" "\"" <id> "\"" "}"
<active_field>          ::= "\"active_contract\":" "\"" <id> "\""
```

### 5.2. Opcode Mapping and Static Validation Constraints

**Table 4: MESCAL Opcode Mapping and Static Validation Constraints**

| MESCAL `role` | Validation Invariants | Compiled `CScript` Emission |
| :--- | :--- | :--- |
| `hash160` | Raw payload $\le 520\text{ B}$ (`MAX_SCRIPT_ELEMENT_SIZE`); `htlc-equal`/`hash-equalverify` enforce `40`-hex ($20\text{ B}$) | `<data> OP_HASH160` / `OP_HASH160 <h20> OP_EQUAL[VERIFY]` |
| `check-signature-verification` | Canonical compressed (`33 B`) or uncompressed (`65 B`) `secp256k1` curve point | `<pubkey> OP_CHECKSIGVERIFY` (or `OP_CHECKSIG` if `"verify":false`) |
| `equalverify-checksig` | Exact $20$-byte `pubkeyhash` (`40` hex chars) | `OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG` |
| `multi-signature` | Valid $m$-of-$n$ pubkey threshold & validated `secp256k1` pubkeys | `<m> <pk_1> ... <pk_n> <n> OP_CHECKMULTISIG` |
| `lock-time` | Strictly $0 \le \text{lockTime} \le 2^{32}-1$ (`ParseValidatedLockTime`) | `<locktime> OP_CHECKLOCKTIMEVERIFY OP_DROP` |
| `number`, `add`, `sub`, `bool-and`, `bool-or`, `num-equal`, `greater-than`, `drop` | Signed `int64_t` literal (`number`); unary/binary stack arithmetic | `<int64_t>`, `OP_ADD`, `OP_SUB`, `OP_BOOLAND`, `OP_BOOLOR`, `OP_NUMEQUAL`, `OP_GREATERTHAN`, `OP_DROP` |
| `stack-input` | Allowed **exclusively** inside `if-condition` `expressions` | Consumes runtime witness boolean prior to `OP_IF` |
| `coin-lock-miner`, `pow-miner` | Miner identity, nonce/challenge, CLTV lock height, P2PKH target | Structured CLTV / `0-KRISTA` Free-Entry ADAM miner registration script |
| `if-condition` | Non-empty `expressions`; $\ge 1$ non-empty branch (`true` / `false`); depth $\le 32$, total AST steps $\le 2048$ | `<exprs> OP_IF <true> [OP_ELSE <false>] OP_ENDIF` |

**Theorem 9 (Static Bounds, Linear Termination, and Gasless Soundness).** *Every contract compiled successfully by `CMescal::Compile` yields a finite acyclic `CScript` bytecode of bounded length whose execution terminates in $O(k)$ stack transitions (where $k$ is the compiled opcode count), guaranteeing deterministic gasless evaluation.*

*Proof Sketch.* `CompileCondition` enforces both a strict recursion depth bound `depth <= 32` (`MAX_MESCAL_CONDITION_DEPTH`) and a monotonic compilation step counter `++nSteps <= 2048`, rejecting cyclic or exponential JSON AST expansion at compile time. Because neither the `CScript` opcode subset nor MESCAL roles admit backward jumps, loops, or dynamic indirect calls, the induced control-flow graph is a finite directed acyclic graph (DAG) with execution trace length upper-bounded by the compiled script length $k \le O(\text{MAX\_SCRIPT\_SIZE})$, establishing unconditional halting without gas metering. $\blacksquare$

### 5.3. Taproot (P2TR) Integration and Dead Man's Switch Specification

Via `compilemescaltotaproot`, a MESCAL JSON contract is compiled into a Taproot leaf (`leafVersion = 0xc0`), hashed with BIP341 tagged hash $\text{TapLeaf} = H_{\text{TapLeaf}}(\text{0xc0} \mathbin{\Vert} \text{compact\_size}(S) \mathbin{\Vert} S)$ to tweak internal x-only public key $P$ into output key $Q = P + H_{\text{TapTweak}}(P \mathbin{\Vert} m) \cdot G$, yielding a Bech32m `P2TR` address alongside `(scriptPubKey, leafScript, controlBlock)`.

Because `MANDATORY_SCRIPT_VERIFY_FLAGS` enforces `SCRIPT_VERIFY_WITNESS | SCRIPT_VERIFY_NULLDUMMY | SCRIPT_VERIFY_TAPROOT | SCRIPT_VERIFY_TAPROOT_BIP341 | SCRIPT_VERIFY_CHECKTEMPLATEVERIFY` permanently from Block `1` (`BASE_NETWORK`, `PROTOCOL_VERSION = 71013`), native witness Taproot (`v1` witness program `OP_1 <32-byte x-only key>`) spends execute cleanly via `txinwitness` (`scriptWitness.stack`) with an empty `scriptSig`. Both 32-byte Schnorr (`BIP340`) key-path/tapscript spends and 33/65-byte ECDSA tapscript spends compute strict BIP-341 sighashes committing to spent output values, `scriptPubKey`, leaf hash, and `OP_CODESEPARATOR` index (eliminating legacy fee/amount omission, txid malleability, and pre-BIP-341 sighash confusion).

**Case Study — Non-Interactive Inheritance (*Dead Man's Switch*):** Binding `expressions = [Heir-Sig]`, `true = [Lock-Time]`, `false = [Owner-Sig]` compiles deterministically to:

```text
<heir-pubkey> OP_CHECKSIGVERIFY OP_IF <expiry> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_ELSE <owner-pubkey> OP_CHECKSIGVERIFY OP_ENDIF
```

When embedded in a Taproot leaf, the owner spends cooperatively via key-path (`P2TR`) with zero script disclosure; upon long-term owner inactivity (`nLockTime >= expiry`), the heir satisfies the script-path branch without trusted custodians.

---

## 6. Cryptoeconomic Model and Incentive Analysis

KristaTech balances early security liquidity, multi-decade predictability, UTXO set compactness, and role-separated lock-up incentives through an asymptotically bounded emission schedule paired with **KTIP-0016 Model D (`45/35/20`)** and **KTIP-0015 (`rewarddb`)**.

### 6.1. Emission Curve and Supply Convergence

Block emission starts at $R_0 = 17.0\text{ KRISTA}$ at Block $2$ (Blocks `0` and `1` mint `0 KRISTA` on Mainnet, enforcing **Zero Premine**). Every $B_{\text{blocks}} = 259,200$ blocks ($\approx 90$ days at `nTargetSpacing = 30s`), the epoch index advances as $P(H) = \lfloor (H - 2) / 259200 \rfloor$ and block reward decays geometrically by $d = 0.0215$ (`2.15%`):

$$\text{Reward}(P) = R_0 \cdot (1 - d)^P = 17.0 \times (0.9785)^P \text{ KRISTA}$$

**Theorem 10 (Asymptotic Supply Convergence Beneath Hard Cap).** *Under exact $2.15\%$ decay per $259,200$ blocks starting from Block $2$ with $R_0 = 17.0\text{ KRISTA}$, cumulative gross issuance converges strictly below `nMaxMoneyOut = 210,000,000 KRISTA`, leaving a permanent `5,051,163 KRISTA` (`2.41%`) Gap Reserve.*

*Proof.* Summing the exact continuous-equivalent geometric emission series over all epochs $P \ge 0$:

$$S_{\max} = \sum_{P=0}^{\infty} B_{\text{blocks}} \cdot R_0 \cdot (1 - d)^P = \frac{259,200 \times 17.0}{1 - 0.9785} = \frac{4,406,400}{0.0215} \approx 204,948,837 \text{ KRISTA}$$

Integer truncation across $128$-bit `CAmount` arithmetic in `CMasternode::GetBlockValue` makes actual cumulative issuance $\le S_{\max}$. Consequently, the Gap Reserve satisfies $G_{\text{reserve}} = 210,000,000 - 204,948,837 = 5,051,163\text{ KRISTA}$ ($2.41\%$ of `nMaxMoneyOut`), guaranteeing smooth non-cliff emission across $> 45$ years (Year 1: $17.07\text{M}$, Year 2: $32.71\text{M}$, Year 5: $72.25\text{M}$, Year 10: $119.03\text{M}$). $\blacksquare$

### 6.2. KTIP-0016 Model D (`45/35/20`) Cooperative Reward Matrix

From Block `2` onward, `7.0%` of gross block subsidy (`1.19000000 KRISTA`/block in Period 0) withholds to the Base Developer Treasury (`KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP`) and settles via **stateless `240`-block (`2h`) epoch payouts** (`GetEpochBaseTreasuryPayout`, `BASE_NETWORK`; `284.41 KRISTA` on `[2..240]`, `285.60 KRISTA` per full `240`-block epoch thereafter; dual `strTreasuryPubKey` + `BLSDomain::LLMQ_TREASURY` custody from `nTreasuryGovernanceStartHeight = 200`). In bootstrap Blocks `2–199`, `100%` of the `93.0%` net pool (`15.81000000 KRISTA`/block) accrues to the PoW block miner (`3,130.38 KRISTA` net across Blocks `2–199`; `79,034.19 KRISTA` cumulative net by Block `5,000`). From **Block `200` onward (`UPGRADE_MODELD`)**, **KTIP-0016 Model D (`45/35/20`)** partitions the `93.0%` net pool (`15.81000000 KRISTA`/block; `45,532.80 KRISTA`/day at `2,880` blocks/day in Period 0) as follows:

**Table 5: KTIP-0016 Model D (`45/35/20`) Cooperative Reward Matrix and KTIP-0015 Settlement (Period 0)**

| Recipient Class | Share (`93%` Net) | Period 0 / Block (KRISTA) | Period 0 / Day (`2,880` blks) | Eligibility & Settlement Path (`H >= 200`) |
| :--- | :---: | :---: | :---: | :--- |
| **Base Developer Treasury** | `7.0%` of Gross | `1.19000000` | `3,427.20` | Stateless `240`-block epoch payout (`285.60 KRISTA`/epoch) to `KTeRC2...ceRoP` |
| **Passive Masternode** | **`10.00%`** | `1.58100000` | `4,553.28` | Deterministic VRF `seed % vActiveMns.size()`, KTDIP3 operator bps split, **accrued in `rewarddb`** |
| **Signer-Only LLMQ Quorum** | **`35.00%`** *(M>=25)* | `5.53350000` (`35% / N_Q`) | `15,936.48` | **1-block lag (`202+` Mainnet, `201+` Test/Reg)** strictly to `"KTLQ"` signers (`-5` PoSe; `0` non-signer penalty), **accrued in `rewarddb`** (`M < 25`: `35% * max(1, M) / 25`, surplus shifts 1:1 to ADAM miners) |
| **ADAM Miners (`10` Seats)** | **`35.00%`** (`17.5%` CL + `17.5%` FE) | `5.53350000` (`0.55335000` / seat) | `15,936.48` | Exact `3.50%` base (+ any `M < 25` LLMQ surplus) per solved seat across `5` Coin-Lock + `5` Free Entry (zero remainder), **accrued in `rewarddb`** |
| **Block Producer (PoW)** | **`20.00%`** + `100% nFees` | `3.16200000` + fees | `9,106.56` + fees | **Immediate** in `tx[0].vout[0]` (folding any matching `rewarddb` flush) to winning MN Coordinator |
| **Block Producer (PoS, `#602+`)** | **`20.00%`** + `100% nFees` | `2.68770000` (`17%`) + `0.47430000` (`3%`) | `9,106.56` + fees | **`17%` Staker (`+ 100% nFees`) immediate** in `tx[1]`; **`3%` Signing MN Coordinator accrued in `rewarddb`** |
| **Unclaimed LLMQ / Miner Slots** | Remainder | `50%` Burn / `50%` Treasury | Dynamic | `50%` immediate zero-UTXO **`OP_RETURN <"KTBRN">`** Burn; `50%` **accrued Treasury (`rewarddb`)** |

*(Early-MN LLMQ Ramp-In Note: While active KTDIP3 Masternodes $M < 25$ (`MODEL_D_LLMQ_RAMP_MNS = 25`), `ComputeModelDNetSplits` scales the LLMQ share linearly as $35\% \times \max(1, M) / 25$ and transfers `(35% - llmqEff)` 1:1 to the `10`-seat ADAM miner pool at zero extra inflation.)*

### 6.3. KTIP-0015 Deferred Settlement (`rewarddb`) and Monetary Conservation

Active permanently from Block `1` (`BASE_NETWORK`), **KTIP-0015 `rewarddb` (`CRewardLedgerManager`)** eliminates `~85–90%` of micro-reward UTXO creation under Model D (`v2.3.1.0+`), bounding mature UTXO growth to an $O(1)$ ceiling (`~3.2–4.2M` UTXOs/year instead of `~26–29M`/year at $N_Q = 15$). Passive Masternode (`10%`), Signer-Only LLMQ (up to `35%`), `10`-seat ADAM miner (`35%+`), PoS Coordinator (`3%`), and unclaimed-Treasury (`50%` of unclaimed) shares accrue by `scriptPubKey` inside `<datadir>/rewarddb` and settle fee-free inside `tx[0]` or `tx[1]` according to deterministic 1-block-lag FIFO selection (`ledger(H-1) -> block(H)`):

- **Emission-Scaled Flush Threshold:** Computed in 128-bit integer arithmetic (`GetRewardFlushThreshold`):
  $$\Theta(H) = \max\left(0.01\text{ KRISTA},\; \left\lfloor \frac{G(\max(2, H)) \cdot 21}{85} \right\rfloor\right)$$
  yielding **`4.20000000 KRISTA`** in Period 0 (`17.00 * 21 / 85 = 4.20`; `1/10 = 1.70 KRISTA` on Testnet/Regtest), decaying alongside emission at `-2.15%` quarterly (`RealignThresholdIndex`).
- **Starvation-Free FIFO & Inactivity Bounds:** Tier 0 (`nBalance >= Theta(H)`, ordered by `(nFirstCreditHeight ASC, scriptPubKey ASC)`) strictly preempts Tier 1 (`nBalance >= 10,000` sat [`0.0001 KRISTA`] and `H - nLastCreditHeight >= 2,880` blocks [`24h` Mainnet; `60` Testnet; `20` Regtest]) up to a hard cap of **`16` flushes per block** (`nRewardMaxFlushesPerBlock = 16`). Sub-dust balances (`< 10,000` sat) inactive for `259,200` blocks (`90d` Mainnet; `1,000` Testnet; `200` Regtest) prune into the block's single zero-UTXO `OP_RETURN <"KTBRN">` output.
- **`L-1` Monetary Conservation Identity:** Letting $G(H)$ denote gross emission, $T_0(H)$ the `7%` base treasury withheld, $T_{\text{epoch}}(H)$ the `240`-block epoch treasury paid, $D_{\text{accrued}}(H)$ total `rewarddb` credits, $F_{\text{flushed}}(H)$ scheduled UTXO flushes, and $B_{\text{dust}}(H)$ pruned dust burned, `GetExpectedBlockMintLimit` enforces exact satoshi conservation across all heights $H \ge 0$:
  $$\text{nMoneySupply}(H) + \text{TotalAccrued}(H) + \text{PendingEpochTreasury}(H) + \sum_{i=0}^{H} \text{ProtocolBurns}(i) \equiv \sum_{i=0}^{H} G(i)$$

### 6.4. Economic Incentive Equilibrium and PoSe Alignment

Under KTIP-0016's `0 -> 250 -> 4,200 KRISTA` progression ladder, **Masternodes (`4,200 KRISTA`)** capture `45%` of net emission (`10%` Passive MN + `35%` Signer-Only `"KTLQ"` LLMQ) plus Coordinator rewards (`3%` on PoS blocks, `20% + fees` on PoW blocks) in direct proportion to continuous quorum availability and honest block assembly. Because Masternodes no longer enter `vAdamMiners`, committee/standby miner displacement never penalizes MN PoSe scores; instead, PoSe scoring enforces symmetric coordination accountability (`-5` recovery for `"KTLQ"` signers and active signing Coordinator, `+5` penalty solely on `missedPrimaryCoordKey` when replaced on-chain, `0` penalty on LLMQ non-signers, `nPoseReviveCooldownBlocks = 120`). Meanwhile, non-MN miners earn `35%` of net emission across `10` cooperative seats (`17.5%` via `5` Coin-Lock `250 KRISTA` seats + `17.5%` via `5` Free Entry `0 KRISTA` seats at `0.55335 KRISTA`/solved seat in Period 0) without `10 KRISTA PoW-Lock` fragmentation, while PoS/PoL stakers earn `17% + 100% nFees` (`1.0x–3.0x` live CLTV weight) and protocol burns serve purely as zero-UTXO supply deflation (`OP_RETURN <"KTBRN">`).

---

## 7. Comparative Related Work

Table 6 positions KristaTech (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`) relative to representative Nakamoto, Masternode, Pure-PoS/BFT, and Declarative Script designs.

**Table 6: Architectural Comparison of Consensus, Finality, and Contract Models**

| Dimension | Bitcoin [1] | Dash [3] | Algorand [2] | Ouroboros [9] | HotStuff [10] | KristaTech (`v2.6.0.0`) |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| **Consensus Family** | Nakamoto PoW | PoW + ChainLocks (LLMQ) | Pure PoS + BA$\star$ | Epoch PoS + VRF | Leader BFT (3-phase) | Hybrid PoW/PoS + ADAM + PoBLS + LLMQ |
| **Leader / Proposer Predictability** | Unpredictable (PoW race) | Miners race; MNs passive/quorum | Private VRF sortition | Epoch VRF (grinding hardened) | Deterministic view rotation | Uniform MN VRF Coord + Active-MN PoBLS XOR fallback |
| **Sybil & Role Isolation** | Pure hash power | 1,000-coin MN collateral | Stake-weighted VRF | Stake-weighted VRF | Permissioned / Staked validator set | **Strict 3-Tier Separation**: `4,200` MN (LLMQ/Coord only) + `10`-seat Miner (`5` CL `250` + `5` Free `0`, $T=5 \to 3$) |
| **Witness Malleability Shield** | SegWit tx witness | LLMQ ChainLocks (msg-based) | Self-verifying certs | Per-slot VRF cert | QC hash binding | **Native SegWit tx witness (`BASE_NETWORK`)** + `vQuorumSig` outside `CBlockHeader::GetHash()` + lag-1 `"KTLQ"` |
| **Spending Policy / Contract Model** | Bitcoin Script / Miniscript [11] | Minimal Script / Evo | TEAL (bounded) | Plutus (eUTXO) | VM / EVM dependent | **MESCAL** (Stateless UTXO Policy DAG + Native SegWit Taproot BIP-341/342) |
| **Supply Curve & Settlement** | $21\text{M}$, 4-yr 50% halving | $\approx 18.9\text{M}$, 7.14%/yr decay | $10\text{B}$ fixed cap | Fixed / Inflationary | App-dependent | $210\text{M}$ cap, $2.15\%$/90d decay + `rewarddb` (`4.20 KRISTA`) + `50%` `OP_RETURN <"KTBRN">` burn |

---

## 8. Synchrony Assumptions, Engineering Trade-offs, and Future Directions

In common with partially synchronous BFT and hybrid protocols [7, 10], KristaTech relies on explicit engineering assumptions and balanced design trade-offs:

1. **Timeout Calibration Under Partial Synchrony:** Resiliency timers (`45s` Active-MN PoBLS fallback, `60s` same-track miner standby handover, `120s` threshold relaxation `5 -> 3`, `300s` Stage 4 Emergency Liveness `3 -> 0` from `nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` TN-RT, and `15s` LLMQ slot settle) assume that post-$\text{GST}$ one-way propagation across well-connected peers stays comfortably within $\Delta < 15\text{s}$ (`3,000 ms` ADAM / `1,000 ms` LLMQ grace windows). While adversarial network partitions violating $\Delta$ temporarily stall liveness until $\text{GST}$, safety (*Theorems 3–5*) holds even under full asynchrony provided $\mathcal{A}$ respects the BFT $\lfloor 2N_Q/3 \rfloor + 1$ assumption.
2. **Header Size vs. Stateless Multi-Algorithm Verification:** Carrying `10` miner pubkeys and partial solutions (`vAdamMiners`, `vAdamSolutions` — a `33%` reduction from earlier `15`-seat drafts) directly inside headers enables stateless validation without external committee lookups, at the cost of modestly larger headers relative to single-signature Nakamoto chains. The default block-size policy (`blockmaxsize = 500 KB`) bounds aggregate block bandwidth comfortably under a `30s` block interval, while KTIP-0015 `rewarddb` cuts annual micro-UTXO creation by `~85–90%`.
3. **Bootstrap Convergence Regime (Blocks `1–199`, `< 5` MN LLMQ Fallback, and PoS Maturity `#602+`):** Blocks `1–199` execute pure PoW bootstrap under `BASE_NETWORK` (`100%` of `93%` net pool to the block miner, zero quorum enforcement), allowing initial coin distribution and KTDIP3 / Coin-Lock registration prior to unified `UPGRADE_MODELD` activation at Block `200` (`nAdamQuorumEnforcementHeight = 200`, lag-1 `"KTLQ"` receipts enforced at `202+` Mainnet / `201+` Testnet & Regtest). If fewer than `5` Active Masternodes exist post-`200`, `ElectQuorumMembers` preserves all real Masternodes first and caps fallback Coin-Lock seats at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2`, while Mainnet PoS/PoL goes live cleanly at Block `#602+` once `nStakeMinDepthV2 = 600` confirmations mature.
4. **Future Verification Roadmap:** Key future engineering milestones include: (a) mechanizing **Theorem 9** (MESCAL AST-to-`CScript` compilation soundness and stack-type preservation), **Theorem 10** (128-bit integer emission bounds in `GetBlockValue`), and the KTIP-0015 `L-1` `rewarddb` conservation invariant using proof assistants such as Coq or Isabelle/HOL; (b) formalizing long-horizon empirical Monte Carlo benchmarks for KTDIP3 PoSe recovery/penalty dynamics and standby rotation under adversarial latency distributions; and (c) extending static Taproot leaf-tree optimization tools for multi-branch MESCAL contracts.

---

## 9. Conclusion

KristaTech (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) unifies a consolidated three-epoch consensus state machine (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`) with **KTIP-0016 strict 3-tier role separation (`0 -> 250 -> 4,200 KRISTA`)**, **KTIP-0013 trustless shared Masternodes** (`OP_CTV + MuSig2 + Instant Coop Exit + shmnoffer/shmnjoin/shmnocancel`), deterministic **ADAM** `10`-seat non-MN cooperative mining (`5` Coin-Lock + `5` Free Entry, $T = 5 \to 3$, relaxing to `0` under Stage 4 Emergency Liveness at `300s+` from `12165+` Mainnet / `1+` TN-RT), **quorum resilience** at `16600+` Mainnet / `1+` TN-RT (mid-epoch turnover top-up + inactive MN exclusion), uniform **Masternode** PoBLS Coordination (`45s` Active-MN XOR fallback) + Best-Kernel PoS Auction (`800 ms`), stateless **4,080-permutation** coprime hashing chains, compact **`0x02`/`0x03`** **BLS12-381 BFT LLMQs** ($\lfloor 2N_Q/3 \rfloor + 1$ with lag-1 `"KTLQ"` receipts from Block `202+` Mainnet / `201+` Testnet & Regtest), Native SegWit (`BASE_NETWORK`) bounded-depth **MESCAL** Taproot smart contracts, **KTIP-0015 `rewarddb`** deferred UTXO-hygienic settlement (`4.20 KRISTA` Period-0 threshold, `'U'` undo auto-unwind), and modern Zero-OpenSSL / SQLite3 / BIP-352 / Pruning / Tri-State AssumeUTXO / Erlay / BIP-155 ADDRv2 / RBF-TRUC node infrastructure. Through zero-overlap finality isolation, cross-context BLS domain separation, `45/35/20` Equal-Work-Equal-Pay Model D incentives, role-aligned PoSe scoring (`-5` `"KTLQ"`/Coordinator, `+5` missed primary Coordinator only, `0` LLMQ non-signer), zero-UTXO `OP_RETURN <"KTBRN">` burns, and an asymptotically bounded $210\text{M}$ supply curve, the protocol establishes formal safety against Sybil capture, seed grinding, witness malleability, and participant censorship while preserving liveness under crash and omission faults.

---

## References

[1] S. Nakamoto, "Bitcoin: A Peer-to-Peer Electronic Cash System," Whitepaper, 2008.

[2] Y. Gilad, R. Hemo, S. Micali, G. Vlachos, and N. Zeldovich, "Algorand: Scaling Byzantine Agreements for Cryptocurrencies," in *Proc. 26th ACM Symp. on Operating Systems Principles (SOSP)*, 2017, pp. 51–68.

[3] E. Duffield and D. Diaz, "Dash: A Payments-Focused Cryptocurrency," Dash Core Group Technical Paper, 2014–2018 (DIP3 Deterministic Masternode Lists & Long-Living Masternode Quorums).

[4] S. Micali, M. Rabin, and S. Vadhan, "Verifiable Random Functions," in *Proc. 40th Annual IEEE Symp. on Foundations of Computer Science (FOCS)*, 1999, pp. 120–130.

[5] V. Bagaria et al., "Deconstructing the Blockchain to Approach Physical Limits," in *Proc. ACM SIGSAC Conf. on Computer and Communications Security (CCS)*, 2019, pp. 1857–1873.

[6] G. Wood, "Ethereum: A Secure Decentralised Generalised Transaction Ledger," Ethereum Project Yellow Paper, 2014.

[7] C. Dwork, N. Lynch, and L. Stockmeyer, "Consensus in the Presence of Partial Synchrony," *Journal of the ACM*, vol. 35, no. 2, pp. 288–323, 1988.

[8] D. Boneh, C. Gentry, B. Lynn, and H. Shacham, "Aggregate and Verifiable Encrypted Signatures from Bilinear Maps," in *Advances in Cryptology — EUROCRYPT 2003*, LNCS 2656, Springer, pp. 416–432 (and IETF CFRG `draft-irtf-cfrg-bls-signature` domain separation).

[9] A. Kiayias, A. Russell, B. David, and R. Oliynykov, "Ouroboros: A Provably Secure Proof-of-Stake Blockchain Protocol," in *Advances in Cryptology — CRYPTO 2017*, LNCS 10401, Springer, pp. 357–388.

[10] M. Yin, D. Malkhi, M. K. Reiter, G. G. Gueta, and I. Abraham, "HotStuff: BFT Consensus with Linearity and Responsiveness," in *Proc. ACM Symp. on Principles of Distributed Computing (PODC)*, 2019, pp. 347–356.

[11] P. Wuille, A. Poelstra, and S. Narula, "Miniscript: A Structured Representation of Bitcoin Script," Bitcoin Core / Blockstream Research, 2019; see also P. Wuille, J. Nick, and A. Towns, "Taproot: SegWit version 1 spending rules (BIP 341)" and "Tapscript (BIP 342)", 2020.

[12] P. Maymounkov and D. Mazières, "Kademlia: A Peer-to-Peer Information System Based on the XOR Metric," in *Proc. 1st Int. Workshop on Peer-to-Peer Systems (IPTPS)*, LNCS 2429, Springer, 2002, pp. 53–65.

[13] R. R. O'Connor, "Simplicity: A New Language for Blockchains," in *Proc. ACM SIGPLAN Workshop on Programming Languages and Analysis for Security (PLAS)*, 2017, pp. 107–120.

[14] G. Sanders, J. Rubin, and KristaTech Core Developers, "KRISTA Improvement Proposals (KTIP-0001 to KTIP-0016): ADAM, PoBLS, Model D, MESCAL, KTDIP3, Deterministic Reward Ledger (`rewarddb`), and 3-Tier Role Separation Specifications," `/doc/ktips/`, KristaTech Repository, 2026.

[15] KristaTech Core Developers, "KristaTech (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) Consensus Reference Implementation (`src/consensus/params.h`, `src/adam/adam_election.cpp`, `src/adam/adam_registration.cpp`, `src/adam/adam_pos_coord.cpp`, `src/llmq.cpp`, `src/evo/deterministicmns.cpp`, `src/evo/sharedmn.h`, `src/evo/sharedmnoffer.h`, `src/evo/rewardledger.cpp`, `src/rpc/sharedmn.cpp`, `src/kernel.cpp`, `src/script/mescal.cpp`, `src/masternode-payments.cpp`)," 2026.
