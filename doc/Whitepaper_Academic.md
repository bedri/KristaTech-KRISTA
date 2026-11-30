# KristaTech (KRISTA): A Formal Specification of Quorum-Resilient Cooperative Consensus, Ultrametric BLS Proposer Selection, and Declarative Taproot Smart Contracts

**Protocol Baseline:** `v2.1.0.0` (`PROTOCOL_VERSION = 71002`, `UPGRADE_SEGWIT = 1`)  
**Document Type:** Standalone Academic Whitepaper (`doc/Whitepaper_Academic.md`)  
**Keywords:** Byzantine Fault Tolerance, Cooperative Hybrid Consensus, Verifiable Random Functions, BLS12-381 Threshold Signatures, Ultrametric Leader Election, Native SegWit (BIP-141), Non-Turing-Complete Smart Contracts, Taproot (BIP341), Deflationary Tokenomics.

---

## Abstract

Public blockchain protocols face persistent tension among decentralization, resistance to adaptive Denial-of-Service (DoS) and leader-targeting attacks, liveness under partial synchrony, and the verification complexity of general-purpose smart contract virtual machines. We present the formal architectural and security specification of **KristaTech (KRISTA)** (`v2.1.0.0`, `PROTOCOL_VERSION = 71002`), a UTXO-based hybrid Proof-of-Work / Proof-of-Stake (PoW/PoS) blockchain that decouples deterministic committee and coordinator election from unpredictable proposer fallback, non-malleable quorum finality, BIP-141/144 transaction witness segregation, and declarative contract execution.

At the committee layer, **ADAM (A Decentralized Approach Model)** combines Verifiable Random Function (VRF) rolling seeds, deterministic **KTDIP3** masternode registry state, and BLS12-381 identity pinning with **Dual-Track Quota Election** over $N = 15$ seats (`8` collateralized masternodes, `2` Coin-Lock validators, `3` Funded PoW-Lock miners, and `2` Zero-Coin open-entry miners). Crucially, both the consensus quorum threshold ($T = 8$) and the relaxed emergency threshold floor ($T_{\min} = 8$) strictly exceed the maximum non-masternode seat allocation ($7$), establishing by construction that open mining entries alone cannot stall or capture consensus. At the proposer layer, **Proof of BLS (PoBLS)** induces an ultrametric lottery over XOR distance $D_i = |T_i \oplus T_{\text{target}}|$ in $(\{0,1\}^{256}, \oplus)$, paired with a stateless sequential hashing chain across $P(17,3) = 4,080$ three-algorithm permutations weighted by odd coprime multipliers over $\mathbb{Z}_{2^{256}}$. Block finality is certified by dynamic **Long-Living Masternode Quorums (LLMQs)** of size $N_Q \in \{5, 9, 11, 15\}$ built via `BuildDeterministicQuorum` and sealed by flat 99-byte O(1) compact aggregated BLS12-381 certificates (`FORMAT_COMPACT_AGG_BLS = 0x02`, or `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03` during P2PK fallback, enforcing $\lfloor 2N_Q/3 \rfloor + 1$ BFT supermajority without interactive VSS/DKG) whose witness data (`vQuorumSig`) is cryptographically isolated from `CBlockHeader::GetHash()`, preventing post-hash signature malleability splits. Execution safety is achieved through **MESCAL**, a **stateless UTXO spending policy language** compiled from a loop-free JSON AST with strict depth ($32$) and step ($2,048$) bounds directly into **Native SegWit Taproot** (`OP_1 <32B>`, BIP-141/144/340/341/342 witness segregation & Bech32m output layer with witnesses carried in `scriptWitness` and BIP-342 `OP_CHECKSIGADD` multisig support). Finally, KRISTA enforces an asymptotic **$210\text{M}$ hard cap** via Block-2 emissions ($17.0\text{ KRISTA}$) with a $2.15\%$ quarterly geometric decay ($S_{\max} \approx 204.95\text{M}$) and **Option A Model D**, guaranteeing zero-remainder equal-work validator payouts ($4.00\%$ per solved seat across $15$ seats) alongside automatic deflationary protocol burns for unclaimed shares.

---

## 1. Introduction

Nakamoto consensus [1] demonstrated that open, permissionless networks can maintain an append-only ledger under computational majority assumptions. Nevertheless, more than a decade of deployment across Proof-of-Work (PoW), Proof-of-Stake (PoS), and masternode-assisted architectures [2, 3, 4] has exposed four recurring structural vulnerabilities:

1. **Economic Concentration and Single-Resource Monopoly:** Pure PoW systems trend toward hardware and energy oligopolies, whereas pure PoS designs exhibit wealth compounding without an external physical work floor ("nothing-at-stake" and costless chain simulation) [5].
2. **Predictable Proposer Targetability:** Protocols with deterministic lookahead schedules allow an adaptive adversary to selectively DoS, bribe, or eclipse upcoming leaders immediately prior to their slot, degrading liveness and enabling censorship.
3. **Entropy Grinding and Header Malleability:** When consensus witnesses participate in block-hash derivation or key rotations take effect immediately without maturity delays, block producers can grind keys, nonces, or quorum signature combinations to bias future committee elections.
4. **Virtual Machine Execution Hazards:** Turing-complete smart contract runtimes introduce unbounded state explosion, re-entrancy vectors, and non-deterministic gas markets orthogonal to UTXO value transfer [6].

### Contributions

This paper formalizes the unified **KristaTech (`v2.1.0.0`)** protocol stack and makes five concrete contributions:

- **C1 (Bounded-Sybil Dual-Track Cooperative Consensus):** We specify ADAM (`v2.1.0.0`), proving that partitioning $N = 15$ committee seats into Track 1A (8 Masternodes), Track 1B (2 Coin-Lock), and Track 2 (3 Funded PoW-Lock + 2 Free Entry) with threshold $T = T_{\min} = 8 > 7$ yields unconditional Sybil safety against non-masternode collusion while preserving permissionless mining access and zero financial incentive to censor honest validators (*Theorems 3 and 6*).
- **C2 (Ultrametric PoBLS Rotation & Non-Malleable BLS12-381 Quorum Finality):** We formalize PoBLS ticket distance ranking over $(\{0,1\}^{256}, \oplus)$ (*Theorem 1*), pair it with $P(17,3) = 4,080$ stateless puzzle chains over bijective odd coprime multipliers modulo $2^{256}$ (*Theorem 2*), and specify witness-isolated dynamic BFT LLMQs ($N_Q \in \{5, 9, 11, 15\}$, threshold $\lfloor 2N_Q/3 \rfloor + 1$) with domain-separated BLS12-381 signatures and equivocation guards (*Theorems 4 and 5*).
- **C3 (Liveness-Preserving Graceful Degradation):** We specify an explicit real-time escalation protocol combining empty-vector placeholders, P2P grace windows (`3,000 ms` ADAM, `1,000 ms` LLMQ), deterministic same-track standby handover ($t \ge 60\text{s}$), and bounded threshold relaxation ($t \ge 120\text{s}$ down to $T_{\min} = 8$) (*Theorem 8*).
- **C4 (Declarative Non-Turing-Complete Taproot Contracts):** We define the formal BNF grammar, compilation semantics, termination bounds ($E_{\max} = O(k)$, max AST steps $2,048$, max depth $32$), and mandatory strict BIP341 Taproot script-path integration of **MESCAL** (*Theorem 9*).
- **C5 (Asymptotically Bounded Model D Cryptoeconomics):** We prove closed-form geometric convergence to $S_{\max} \approx 204,948,837\text{ KRISTA}$ beneath the $210\text{M}$ hard cap (*Theorem 10*) and analyze the incentive compatibility of **Option A Model D** symmetric payouts, live lock-preserving Proof-of-Lock (`PoL`), and unclaimed-share protocol burns.

### Paper Organization

Section 2 defines the system, cryptographic, and threat models alongside authoritative `v2.0.0.1` parameters. Section 3 details the ADAM, PoBLS, hashing-chain, MPA, and resiliency mechanisms. Section 4 establishes security and liveness theorems. Section 5 formalizes MESCAL. Section 6 presents the tokenomic proofs and reward equilibrium. Sections 7 and 8 position KRISTA within related work and examine synchrony assumptions and future formalization directions. Section 9 concludes.

---

## 2. System Model, Cryptographic Primitives, and Threat Model

### 2.1. Network and Timing Model

Nodes communicate over an asynchronous peer-to-peer overlay network subject to **partial synchrony** [7]: after an unknown Global Stabilization Time ($\text{GST}$), all messages sent between honest nodes arrive within a bounded delay $\Delta$. Local clocks across honest nodes remain synchronized within a small bounded drift relative to consensus block timestamps (`nTargetSpacing = 30s`).

Because block time progression drives time-based coordination fallbacks ($45\text{s}$ PoBLS rotation, $60\text{s}$ standby handover, $120\text{s}$ threshold relaxation), each node enforces `3,000 ms` ADAM solution grace windows and `1,000 ms` LLMQ signature grace windows when evaluating timely honest deliveries.

### 2.2. Participant Classes and Economic Tiers

The network partitions active consensus agents into four deterministic UTXO-anchored tiers:

1. **Active Masternodes (KTDIP3):** Collateralized full nodes locking exactly `4,200 KRISTA` unspent (`UPGRADE_DIP3` active from Height `1`), separating a cold owner key (`pubKeyOwner`) and payout script from a hot operator BLS12-381 key (`blsPubKeyOperator`), tracked deterministically in `evodb` via `ProRegTx`, `ProUpServTx`, `ProUpRegTx`, and `ProUpRevTx`.
2. **Coin-Lock Validators (`Track 1B`):** Miners locking `250 KRISTA` via `OP_CHECKLOCKTIMEVERIFY` (`MINER_REGISTRATION_LOCK_AMOUNT`), subject to `ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100`, max `1` Coin-Lock registration transaction per block, and V4 BLS12-381 `OP_2DROP` binding.
3. **Funded PoW-Lock Miners (`Track 2`, Funded):** Miners locking `10 KRISTA` (`POW_LOCK_REGISTRATION_AMOUNT`) with a valid `HashX11KVS` solution against a recent Mainnet 15-bit difficulty challenge within $100$ blocks, `ADAM_POW_LOCK_MIN_INPUT_DEPTH = 100`, and V4 BLS12-381 binding.
4. **Open-Entry Zero-Coin PoW Miners (`Track 2`, Free Entry):** Uncollateralized miners (`0 KRISTA` output value) solving `HashX11KVS` at parity difficulty ($15$ leading zero bits on Mainnet under `"SYBILV4"`), constrained to a $10$-block challenge window (`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V2`), $240$-block lease TTL (`ADAM_ZEROCOIN_POW_REG_PERIOD_V2`), and pool cap of `240` distinct keys (`MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS`). Zero-Coin miners hold **$0$ Coordinator VRF weight** whenever any funded validator exists.
5. **PoS Stakers:** Coin holders staking mature UTXOs (`nStakeMinDepthV2 = 600` confirmations on Mainnet, `30` on Testnet) under baseline Proof-of-Stake (`1.0x`) or live self-renewing Proof-of-Lock (`PoL`, up to `3.0x`).

### 2.3. Cryptographic Primitives and Assumptions

We assume standard computational hardness under the Random Oracle Model (ROM) for hash primitives:
- **Hash Primitives:** $\text{SHA256D}(\cdot)$, $\text{HASH160}(\cdot)$, `HashX11KVS` (7-level recursive multi-hash PoW registration puzzle), and the 17 single-pass puzzle hash functions `kUniformAlgos` are modeled as collision-resistant, preimage-resistant random oracles.
- **Elliptic Curve & Pairing Cryptography:** Transaction authentication uses `secp256k1` ECDSA (strict canonical low-S DER verification) and BIP340/BIP341 Schnorr signatures for Taproot key-path spending. Consensus VRF proofs, PoBLS tickets, and LLMQ threshold aggregation use BLS12-381 (`supranational/blst`) over pairing $e: \mathbb{G}_1 \times \mathbb{G}_2 \rightarrow \mathbb{G}_T$, assuming hardness of co-Computational Diffie-Hellman (co-CDH) and rogue-key mitigation via mandatory **Proof-of-Possession (PoP)** (`BLSDomain::PROTX_POP` and `OP_2DROP` miner PoP) plus strict domain-separation tags (DSTs) per protocol role [8].

### 2.4. Adversary Model

We consider a computationally bounded Probabilistic Polynomial-Time (PPT) Byzantine adversary $\mathcal{A}$ capable of:
- Generating arbitrary Sybil ECDSA and BLS keypairs (`Zero-Coin PoW` up to pool caps and hash budgets);
- Controlling an arbitrary coalition of Track 1B and Track 2 seats (up to all $7$ non-masternode committee seats) plus a minority fraction $f \le \lfloor (N_Q - 1)/3 \rfloor$ of active LLMQ masternodes;
- Attempting transaction/header grinding, witness signature substitution, equivocation within a proposal slot, censorship of peer solutions, or selective omission of network messages prior to $\text{GST}$.

We assume $\mathcal{A}$ does **not** simultaneously control $\ge \lceil 2N_Q/3 \rceil$ of active LLMQ masternodes and cannot invert the underlying cryptographic primitives except with negligible probability $\text{negl}(\lambda)$ in security parameter $\lambda = 128$ (`secp256k1`/`BLS12-381`).

### 2.5. Authoritative Parameter Summary (`v2.1.0.0` / `71002`)

| Parameter | Symbol / Identifier | Mainnet Value | Testnet / Notes |
| :--- | :--- | :--- | :--- |
| Protocol Version | `PROTOCOL_VERSION` | `71002` | `MIN_PEER_PROTO_VERSION = 71002`, `UPGRADE_SEGWIT = 1` |
| Block-1 Hardening & Fairness | `UPGRADE_HARDENING_V1..V4`, `DIP3`, `FAIRNESS` | Height `1` | Mandatory V4 BLS pinning, BIP341, Equal Pay |
| Unified Hybrid Activation | `UPGRADE_ADAM`, `POMBL`, `MODELD`, `POS` | Height `200` | V12 3-perm blocks, PoS + Model D from `200` |
| Block Spacing & Maturity | `nTargetSpacing`, `nStakeMinDepthV2` | `30 s`, `600 blks` | Testnet `nStakeMinDepthV2 = 30 blks` |
| Max Supply & Initial Reward | `nMaxMoneyOut`, $R_0$ | `210,000,000 KRISTA`, `17 KRISTA` | Blocks `0–1` mint `0 KRISTA` (no premine) |
| Quarterly Decay | $d$, $B_{\text{blocks}}$ | `2.15%` / `259,200 blks` (~90d) | Asymptote $204,948,837$ KRISTA |
| Masternode Collateral | `4,200 KRISTA` | Flat from Block `1` | Cold `pubKeyOwner` / Hot `blsPubKeyOperator` |
| Model D Committee Quotas | $N$, `(MN, CoinLock, PoWLock, Free)` | `15` (`8, 2, 3, 2`) | `ADAM_MODELD_MAX_CONSENSUS_THRESHOLD = 8` |
| Consensus Thresholds | $T$, $T_{\min}$, $T_{\text{bootstrap}}$ | `8`, `8` (`> 7` non-MN), `5` | `8` enforced immediately once active MNs $\ge 8$ |
| Coordinator VRF Weights | `wMN : wCL : wFP : wZC` | `4200 : 250 : 10 : 0` | `ADAM_FAIR_COORD_V5` $\ge 55\%$ MN floor |
| Key Maturity & Cooldowns | `ADAM_VRF_KEY_MATURITY`, `nProUpRegCooldownBlocks` | `100`, `100` blks | `nPoseReviveCooldownBlocks = 120` blks |
| Dynamic LLMQ Sizing & BFT | $N_Q \in \{5,9,11,15\}$, $T_Q = \lfloor 2N_Q/3 \rfloor + 1$ | `4/5, 7/9, 8/11, 11/15` | Equivocation guard `25s`, settle `15s` |
| Developer Treasury | `strDeveloperFundAddress` (`7.0%` gross) | `KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP` | Active from Block `2`; governance from `200` |

---

## 3. Cooperative Dual-Layer Consensus Architecture

KristaTech separates block validation into three sequential phases per height $H$: **Committee & Coordinator Election (ADAM)**, **Puzzle Solving & Proposer Ranking (PoBLS)**, and **LLMQ BFT Aggregation & Block Verification**.

```
[Block H-1 Committed]
        |
        v
1. ADAM Election Layer:
   - Compute Seed_H = SHA256D(Seed_{H-1} || VRFProof_{H-1})
   - Snapshot active KTDIP3 Masternodes + Registered Miners (Track 1B, Track 2)
   - Elect 15-seat Committee via Dual-Track Quotas & 1 Primary Coordinator (VRF >= 55% MN floor)
        |
        v
2. Solving & PoBLS Layer:
   - Each elected validator solves 3-perm puzzle (17 algos, P(17,3)=4080) on Seed_H || PubKey_i || Nonce
   - PoBLS Ticket T_i = SHA256D(blsPubKey_i || sigma_i || H), XOR distance D_i = |T_i XOR T_target|
   - t < 45s: Primary Coord leads | t >= 45s: PoBLS fallback slots | t >= 60s: Standby handover
        |
        v
3. LLMQ Finalization & Validation:
   - Active LLMQ (N_Q in {5,9,11,15}) signs blockHash with BLSDomain::LLMQ_BLOCK
   - Aggregate threshold >= floor(2N_Q/3) + 1 -> attach isolated witness vQuorumSig
   - Peers verify >= T valid solutions, VRF/Coord/Staker signatures, vQuorumSig, Model D payouts
```

### 3.1. ADAM Deterministic Committee and Coordinator Selection

#### VRF Rolling Seeds and Key Maturity
To eliminate block-grinding entropy manipulation, the consensus seed at height $H$ evolves chained across consecutive headers:

$$\text{Seed}_H = \text{SHA256D}\left(\text{Seed}_{H-1} \mathbin{\Vert} \text{VRFProof}_{H-1}\right)$$

where $\text{VRFProof}_{H-1}$ is the deterministic BLS12-381 signature computed by the block $(H-1)$ Coordinator on $\text{Seed}_{H-2}$ under domain tag `BLSDomain::ADAM_VRF`. Because BLS12-381 signatures over `blst` are unique per `(sk, msg, DST)` triple, a Coordinator cannot explore alternative proofs to bias $\text{Seed}_H$. To prevent key-rotation grinding, `UPGRADE_DIP3` enforces `consensus.nProUpRegCooldownBlocks = 100` blocks between `ProUpRegTx` operator key updates, while `SelectAdamNodes` grants Coordinator VRF priority strictly to `maturedCandidates` satisfying `keyAge >= ADAM_VRF_KEY_MATURITY` ($100$ blocks), falling back to unmatured keys only if no matured candidate exists.

#### Dual-Track Quota Election and Fair Coordinator VRF
At height $H \ge 200$, `SelectAdamNodes` builds the deterministic candidate set from `evodb` active KTDIP3 masternodes (`UPGRADE_DIP3`) and `CCoinsViewCache` active registration UTXOs (`adamregcache_v3`), requiring valid $33$-byte compressed pubkeys and `UPGRADE_HARDENING_V4` on-chain `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` bindings.

```text
Algorithm 1: SelectAdamNodes & ElectDualTrackValidators (Model D, N = 15)
Input: Seed_H, Height H, Active MNs M, Coin-Lock CL, Funded PoW FP, Free Zero-Coin ZC
Output: Ordered Committee V[0..14], Coordinator C*, Standby Pools

1. Rank every pk in M union CL union FP union ZC by R(pk) = SHA256D(Seed_H || pk) ascending.
2. Fill Track 1A (q_MN = 8 seats) from top-ranked active MNs in M.
3. Fill Track 1B (q_CL = 2 seats) from top-ranked Coin-Lock miners in CL.
   If |Track 1B| < 2, spill vacant seats to unused M -> then FP -> then ZC.
4. Fill Track 2 (q_Open = 5 seats) when IsAdamOpenEntryActive(H):
     - Allocate up to 3 seats from Funded PoW-Lock (FP);
     - Allocate up to 2 seats from Free-Entry Zero-Coin PoW (ZC);
     - Fill any remaining Track 2 vacancies via deterministic spillover: M -> FP -> ZC.
   If total Committee size |V| < 15, spill over in order: M -> Open PoW (FP -> ZC) -> CL.
5. Let Cand be funded validators in V union M with keyAge >= 100 (or all funded if none).
   Assign proportional VRF weights:
     w(pk) = 4200 (MN), 250 (CL), 10 (FP), 0 (ZC if |Cand| > 0).
6. Apply ADAM_FAIR_COORD_V5 floor if 11 * sumNonMN > 9 * sumMN:
     Scale sumMN_eff = ceil(11 * sumNonMN / 9) so P[C* in M] >= 55.0%.
7. Draw scalar u in [0, W_total - 1] via SHA256D(Seed_H || "COORD") mod W_total;
   Select C* matching cumulative weight interval containing u.
```

Wallet automation (`AutoRegisterMiner` via `setgenerate`) mirrors this quota balance operationally: `Coin-Lock` auto-registration activates only when $H \ge 200$ (`IsModelDActive`) and either renews an existing wallet Coin-Lock or fills a Sub-Track 1B vacancy (`< 2` Coin-Lock seats) once Track 2 holds $\ge 3$ Funded `PoW-Lock` seats, channeling surplus automated miners toward `PoW-Lock` or `Free Entry` so liquidity remains available for `4,200 KRISTA` Masternode formation.

---

### 3.2. PoBLS XOR-Metric Proposer Ranking and LLMQ BFT Certification

#### Ultrametric Ticket Space
Every elected validator $i$ embeds a deterministic BLS signature $\sigma_i$ over puzzle hash under `BLSDomain::ADAM_SOL` inside its partial solution (`vAdamSolutions[i]`). `ComputePoBLSTicket` and `ComputePoBLSTarget` map tickets and the height target into $\{0,1\}^{256}$:

$$T_i = \text{SHA256D}(pk_{\text{bls},i} \mathbin{\Vert} \sigma_i \mathbin{\Vert} H), \qquad T_{\text{target}} = \text{SHA256D}(\text{Seed}_H \mathbin{\Vert} H), \qquad D_i = T_i \oplus T_{\text{target}}$$

`RankValidatorsByPoBLSDistance` ignores non-consensus local solution caches when computing canonical fallback order (fixing pre-V3 node divergence) and sorts validators holding valid matured identity keys in strictly ascending order of $D_i$ (prioritizing keys with `keyAge >= ADAM_VRF_KEY_MATURITY`).

**Theorem 1 (Ultrametric Uniformity of PoBLS Distance).** *Under the Random Oracle assumption for $\text{SHA256D}$ and deterministic BLS12-381 key derivation/pinning, $(\{0,1\}^{256}, d)$ with $d(x,y) = x \oplus y$ forms an ultrametric space in which each valid matured validator $i \in \{1, \dots, N\}$ possesses independent uniform probability $1/N$ of achieving $\min_j D_j$.*

*Proof Sketch.* Identity ($x \oplus y = 0 \iff x=y$) and symmetry ($x \oplus y = y \oplus x$) follow directly from bitwise XOR over $\mathbb{F}_2^{256}$. For any $x, y, z \in \{0,1\}^{256}$ and bit position $k \in \{0, \dots, 255\}$, $(x_k \oplus z_k) = (x_k \oplus y_k) \oplus (y_k \oplus z_k)$, so the highest differing bit index of $x \oplus z$ cannot exceed $\max(\text{msb}(x \oplus y), \text{msb}(y \oplus z))$, establishing the strong ultrametric inequality $d(x,z) \le \max(d(x,y), d(y,z))$. Because $(pk_{\text{bls},i}, \sigma_i)$ is uniquely pinned on-chain and $T_{\text{target}}$ depends on $\text{Seed}_H$ finalized prior to puzzle reveal, $T_i$ acts as an independent pseudorandom draw in $[0, 2^{256}-1]$ per validator $i$; XORing by fixed constant $T_{\text{target}}$ is a bijection on $\{0,1\}^{256}$, preserving uniformity and exact symmetry $\Pr[D_i = \min_j D_j] = 1/N$ (with ties resolved negligibly at $2^{-256}$ or deterministically by pubkey order). $\blacksquare$

#### Dynamic BFT LLMQs and Witness Isolation
Active quorum size scales dynamically via `GetTargetQuorumSize(nActiveMNs)`:
$$N_Q = \begin{cases} 5 & n_{\text{MN}} < 25 \\ 9 & 25 \le n_{\text{MN}} < 50 \\ 11 & 50 \le n_{\text{MN}} < 100 \\ 15 & n_{\text{MN}} \ge 100 \end{cases}$$

From $H \ge 1,400$ on Mainnet (`>= 1,000` Testnet, `>= 800` Regtest), `GetActiveQuorum` runs `BuildDeterministicQuorum(nHeight)` per block against the epoch seed `seedHeight = ((nHeight / quorumEpochInterval) * quorumEpochInterval) - 1` (`quorumEpochInterval = 100` Mainnet, `10` Testnet/Regtest) to assemble a Deterministic Quorum BLS Multi-Signature committee (via deterministic sorting and compact O(1) 99-byte `FORMAT_COMPACT_AGG_BLS = 0x02` / `BuildCompactQuorumSignature` aggregation — or `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03` during P2PK bootstrap — rather than interactive Feldman/Pedersen VSS/DKG), intersecting active masternodes at `pindexPrev` with the `seedHeight - 1` `evodb` snapshot ordered by $\text{SHA256D}(\text{Seed} \mathbin{\Vert} \text{collateralOutpoint})$. If $n_{\text{MN}} < 5$, `ElectQuorumMembers` retains all verified active masternodes and deterministically backfills remaining quorum seats from `GetAdamMinerPool(nHeight - 1)`.

Every quorum signature verification `llmq::GetQuorumThreshold(N_Q)` enforces strict BFT supermajority $\lfloor 2N_Q/3 \rfloor + 1$ (`4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`), verifying pairing aggregation:

$$e\left(g_1, \sum_{j \in S} \sigma_j\right) = e\left(\sum_{j \in S} pk_{\text{op},j}, H_{\mathbb{G}_2}(\text{blockHash}; \text{DST}_{\text{LLMQ\_BLOCK}})\right)$$

where `blst` checks non-empty valid keys/signatures fail-closed. Critically, **`nLlmqWitnessIsolationHeight = 1` isolates `vQuorumSig` from `CBlockHeader::GetHash()`** (`vQuorumSig` acts strictly as an external witness attached to the block header without altering the block's PoW/ADAM header hash). Peers also enforce equivocation resistance via `QUORUM_EQUIVOCATION_GUARD_SECS = 25` and `QUORUM_MIN_SLOT_SETTLE_SECS = 15` (`ComputeQuorumProposalSlot`), forbidding members from co-signing conflicting block hashes within the same coordinator slot or once threshold shares/headers have settled.

---

### 3.3. Stateless Multi-Algorithm Block Hashing Chain

Every V12 block header carries four ADAM extensions: `vAdamMiners` (`std::vector<CPubKey>`), `vAdamSolutions` (`std::vector<std::vector<unsigned char>>`), `vAdamVRFProof`, and `vAdamCoordinatorSig`. To make header hashing independent of external chain state (`CBlockHeader::GetHash()`), headers execute a deterministic sequential chain of length $M = |\text{vAdamMiners}|$ (or $M = |\text{vAdamMiners}| - 1$ for legacy V11 fallback):

Under **Version 12 (`UPGRADE_POMBL`, Height 200+)**, for each seat $i \in \{0, \dots, M-1\}$:
1. Derive `roundHash_i = SHA256D(hashPrevBlock || i)` and odd coprime multiplier $m_i = (\text{roundHash}_i[0] \mid 1)$ clamped to $m_i \ge 3$.
2. Uniformly select a 3-permutation $(\text{algo}_1, \text{algo}_2, \text{algo}_3)$ via `GetAdam3PermutationAlgos(hashPrevBlock, vAdamMiners[i])` over the $17$ single-pass algorithms `kUniformAlgos` (`blake`, `bmw`, `groestl`, `jh`, `keccak`, `skein`, `luffa`, `cubehash`, `shavite`, `simd`, `echo`, `DoubleSHA256`, `hamsi`, `fugue`, `shabal`, `whirlpool`, `haval` — deliberately excluding `X11KVS` to prevent asymmetric CPU advantage), yielding $P(17,3) = 4,080$ distinct chains.
3. Let initial input $X_0 = \text{SerializedHeader}$ and $X_{i>0} = H_{i-1}$. Compute nested rounds ($k_i = i + 1$):

$$H_i^{(3)} = \text{Hash}_{\text{algo}_3}(X_i), \quad H_i^{(2)} = \text{Hash}_{\text{algo}_2}\big((H_i^{(3)} \cdot k_i) \bmod 2^{256}\big), \quad H_i = \big(\text{Hash}_{\text{algo}_1}((H_i^{(2)} \cdot k_i) \bmod 2^{256}) \cdot m_i\big) \bmod 2^{256}$$

The final $H_{M-1}$ is the canonical block hash.

**Theorem 2 (Bijectivity and Entropy Preservation Modulo $2^{256}$).** *For every round $i$ with odd multiplier $m_i \ge 3$ and odd step scalar $2a+1$ (or more specifically any $m_i \equiv 1 \pmod 2$), the map $\phi_i(x) = (x \cdot m_i) \bmod 2^{256}$ is a bijection on $\mathbb{Z}_{2^{256}}$, incurring zero entropy loss.*

*Proof.* Since $m_i = \text{roundHash}_i[0] \mid 1$ sets the least significant bit, $m_i$ is strictly odd ($\gcd(m_i, 2) = 1$). Because the modulus $2^{256}$ has unique prime factor $2$, $\gcd(m_i, 2^{256}) = 1$, so $m_i \in \mathbb{Z}_{2^{256}}^{\times}$ admits a unique modular multiplicative inverse $m_i^{-1} \bmod 2^{256}$ by Euler's theorem ($m_i^{\varphi(2^{256})-1} \bmod 2^{256}$). Hence $\phi_i$ is invertible, bijective, preserves min-entropy $H_\infty(\phi_i(U)) = H_\infty(U)$, and non-commutatively binds round order across $i = 0 \dots M-1$. $\blacksquare$

---

### 3.4. Hybrid Staking Kernel (MPA) and Dual-Signature PoS Blocks

From Block `200`, KRISTA activates **PoS** alongside **MPA** (`CalculateMPAWeight` in `src/kernel.cpp`). Under `v2.0.0.1` (`71001`), voluntary Proof-of-Burn (`6.0x`) and Proof-of-Masternode (`1.25x`) multipliers are cleanly retired, narrowing consensus kernel weighting to two verifiable stake commitments seeded by a $256$-bit branch-isolated `v2StakeModifier` (`SetNewStakeModifier(prevoutId)`):

1. **Proof of Stake (PoS Baseline):** $W_{\text{PoS}} = \text{Amount}$ (`1.0x`), requiring `nStakeMinDepthV2 = 600` confirmations on Mainnet (`30` on Testnet).
2. **Live Self-Renewing Proof of Lock (`PoL`, `UPGRADE_FAIRNESS`):** For absolute (`OP_CHECKLOCKTIMEVERIFY`) or relative (`OP_CHECKSEQUENCEVERIFY`) block-height timelocked outputs with remaining lock duration $L \ge 0$ (`0 < lockTime < 500,000,000`),

$$W_{\text{PoL}} = \text{Amount} \times \left(1 + \gamma \cdot \min\left(\frac{L}{L_{\max}}, 1.0\right)\right), \qquad \gamma = 2.0, \; L_{\max} = 50,000 \text{ blocks}$$

granting up to a `3.0x` kernel weight multiplier. Under `IsValidPoLSelfRenewal`, canonical `TX_CLTV_TIMELOCK` UTXOs can stake live without unlocking provided the coinstake spends strictly $1$ input (`vin.size() == 1`), keeps `vout[1].scriptPubKey == prevout.scriptPubKey`, and preserves `vout[1].nValue >= prevout.nValue` (preventing stake-splitting and enforcing full principal + reward re-lock). Unexpired CLTV outputs remain strictly unspendable by regular transactions.

Kernel evaluation enforces $\text{KernelHash} < \text{Target} \times \lfloor W_{\text{Total}} / 100 \rfloor$. Furthermore, **every PoS block unconditionally requires two independent cryptographic signatures**:
- **`vAdamCoordinatorSig`:** Coordinator BLS12-381 signature authenticating cooperative committee consensus;
- **`vchBlockSig`:** `secp256k1` signature by the staking UTXO owner locking the block's coinstake and transactions.
Single-signature PoS blocks are rejected under all conditions.

---

### 3.5. Quorum Resiliency, Placeholders, Standby Handover, and Liveness Protocol

To eliminate single-node stall risks without compromising safety, block assembly follows a deterministic four-stage time schedule elapsed since `pindexPrev->GetBlockTime()`:

| Window ($t$ elapsed) | Active Authority & Resiliency Action | Anti-Censorship & Safety Invariants |
| :--- | :--- | :--- |
| $0 \le t < 45\text{s}$ | **Primary Coordinator Exclusivity** (`C*`) collects partial solutions across $15$ seats. | Nodes enforce `3,000 ms` ADAM / `1,000 ms` LLMQ grace windows; empty silent seats insert `std::vector<unsigned char>()` placeholders. |
| $t \ge 45\text{s}$ | **PoBLS Fallback Proposer Rotation** (`ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS`), advancing every `30s` across matured validators ordered by smallest $D_i = |T_i \oplus T_{\text{target}}|$. | Secondary proposers retain identical cooperative rules; no change to seat awards or VRF lineage rules beyond legitimate proposer election. |
| $t \ge 60\text{s}$ | **Same-Track Standby Handover** (`ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS`, `30s` slots): silent primary seat $i$ handed over strictly within track (`MN->MN`, `CL->CL`, `OpenPoW->OpenPoW`). | LLMQs veto `qblockprop` proposals substituting any primary seat whose valid solution was locally cached (`>= 5s` rule in `mapAdamSolutionFirstSeen` / any cached at $t \ge 60\text{s}$). |
| $t \ge 120\text{s}$ | **Bounded Threshold Relaxation** (`ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS`): required threshold relaxes by `1` every `60s`. | Hard floor `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8` (`> 7` non-MN seats) guarantees $\ge 1$ Active Masternode signature whenever active MNs $\ge 8$ or post-bootstrap. |

In `CheckBlock`, peers validate committee membership at elapsed time $t$ via `ValidateAdamCommitteeForTime(..., pView)`, verify `vAdamSolutions.size() == vAdamMiners.size()`, skip empty vectors as **unsolved placeholders** (`0` solutions counted, `0%` payout), verify each non-empty solution's 3-permutation puzzle difficulty and `33`-byte compressed pubkey signature, and enforce `validSolutions >= GetAdamEffectiveThreshold(H, t, nActiveMNs)`.

---

## 4. Formal Security and Liveness Analysis

We establish six foundational security and liveness theorems governing the integrated `v2.0.0.1` protocol.

**Theorem 3 (Dual-Track Sybil and Quorum Capture Safety).** *Suppose an adversary $\mathcal{A}$ controls all $2$ Coin-Lock seats (`Track 1B`), all $3$ Funded PoW-Lock seats (`Track 2`), and all $2$ Free-Entry Zero-Coin PoW seats (`Track 2`), plus $f_{\text{MN}}$ compromised Active Masternodes. On Mainnet whenever verified active Masternodes $\ge 8$ (or post-bootstrap $H \ge 50,000$), $\mathcal{A}$ cannot unilaterally satisfy either the ADAM consensus threshold $T = 8$ or emergency floor $T_{\min} = 8$ unless $f_{\text{MN}} \ge 1$, and cannot hijack the primary Coordinator slot without Masternode stake or repeated low-probability VRF wins against the $\ge 55\%$ Active Masternode VRF floor (`ADAM_FAIR_COORD_V5`).*

*Proof Sketch.* By compile-time assertions verified in `src/adam.h`:
$$\text{ADAM\_MODELD\_COIN\_LOCK\_TRACK\_QUOTA} + \text{ADAM\_MODELD\_OPEN\_POW\_TRACK\_QUOTA} = 2 + 5 = 7 < 8 = T_{\min} \le T = 8 \le \text{ADAM\_MODELD\_MASTERNODE\_TRACK\_QUOTA} = 8$$
Regardless of how many Sybil `Zero-Coin PoW` or `PoW-Lock` keys $\mathcal{A}$ registers, `ElectDualTrackValidators` strictly caps non-masternode representation in $V[0..14]$ at $7$ seats whenever $\ge 8$ Active Masternodes exist. Because every empty placeholder evaluates to `false` in `CheckBlock`, $\mathcal{A}$'s maximum non-masternode solution count is $7 < T_{\min} = 8$. Hence block validity requires $\ge 8 - 7 = 1$ Active Masternode solution even under maximum relaxation, while honest Active Masternodes alone hold $8 \ge T$ seats. Concurrently, `SelectAdamNodes` sets `w_ZC = 0` while funded validators exist and enforces `11 * sumNonMN <= 9 * sumMN` (`sumMN_eff >= (11/9) * sumNonMN`, giving $\frac{\text{sumMN}_{\text{eff}}}{\text{sumMN}_{\text{eff}} + \text{sumNonMN}} \ge \frac{11/9}{20/9} = 55.0\%$). $\blacksquare$

**Theorem 4 (Rogue-Key and Cross-Domain Replay Resistance).** *Under the co-CDH assumption in BLS12-381 and collision resistance of SHA-256, $\mathcal{A}$ cannot forge an aggregated LLMQ signature via rogue-key cancellation or replay a BLS signature generated in one protocol sub-context (`ADAM_VRF`, `ADAM_COORD`, `ADAM_SOL`, `POS_BLOCK`, `POS_COORD_REQ`, `PROTX_UPSERV`, `PROTX_UPREV`, `LLMQ_BLOCK`, `LLMQ_TREASURY`) into another.*

*Proof Sketch.* Rogue-key attacks against linear public-key aggregation ($\sum pk_j$) require setting $pk_{\text{adv}} = g_1^{sk^*} \cdot (\prod pk_{\text{honest}})^{-1}$ without knowing $\text{dlog}(pk_{\text{adv}})$ [8]. KRISTA enforces an explicit Proof-of-Possession on every BLS key registration: `ProRegTx`/`ProUpRegTx` v2 validates `blsPoP` under unique DST `BLS_POP_BLS12381G2_XMD:SHA-256_SSWU_RO_POP_KRISTA_DIP3_POP_V1_`, while non-MN registrations enforce `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` in `CheckRegistrationBlsBinding` alongside uniqueness tracking in `adamregcache_v3` and `evodb`. Furthermore, `GetBLSDomainTag` (`src/crypto/bls.cpp`) binds every verification context to one of nine mutually disjoint ciphersuite DST strings (`..._KRISTA_<DOMAIN>_V1_`), separating hash-to-curve generators $H_{\mathbb{G}_2}(m; \text{DST}_a) \ne H_{\mathbb{G}_2}(m; \text{DST}_b)$ except with negligible probability. $\blacksquare$

**Theorem 5 (Seed Non-Grinding and Witness Non-Malleability).** *A Coordinator cannot bias $\text{Seed}_H$ by varying signatures over fixed $\text{Seed}_{H-2}$, cannot front-run election through instant key rotation, and cannot split peers into inconsistent block hashes by permuting LLMQ signers inside `vQuorumSig`.*

*Proof Sketch.* (1) BLS12-381 signatures are deterministic and unique for fixed $(pk_{\text{bls}}, \text{msg}, \text{DST})$, leaving zero nonce degrees of freedom to grind $\text{VRFProof}_{H-1}$ (empty `ecdsaSig` required for KTDIP3 operators; unique pinned `blsPubKey` for non-MN V4 keys). (2) `ProUpRegTx` enforces `nProUpRegCooldownBlocks = 100`, and `SelectAdamNodes` requires `ADAM_VRF_KEY_MATURITY = 100` blocks before new/rotated keys gain primary VRF weight, bounding rotation frequency well beyond prediction horizons. (3) With `nLlmqWitnessIsolationHeight = 1`, `CBlockHeader::GetHash()` excludes `vQuorumSig`, rendering post-hash signature subsets invariant with respect to block identity and subsequent $\text{Seed}$ evolution. $\blacksquare$

**Theorem 6 (Censorship Non-Profitability Under Equal Work $\rightarrow$ Equal Pay).** *In any Model D block ($H \ge 200$), omitting a valid timely validator solution $s_i$ strictly yields non-positive marginal revenue $\Delta \Pi_{\text{coord}} \le 0$ for the Coordinator, Passive MN Winner, and fellow committee members.*

*Proof Sketch.* Under Option A Model D (`IsModelDActive`), net pool division fixes:
- Coordinator/Producer share at exact $20\%$ (`20%` PoW; `3% + 17%` split in PoS), independent of $|\{i : s_i \ne \emptyset\}| \ge T$;
- Passive MN Winner at exact $10\%$;
- Participant Validator pool ($60\%$) at **exact $60\% / 15 = 4.00\%$ per solved seat** ($0.6324\text{ KRISTA}$ in Period 0).
Each omitted seat $i$ does **not** redistribute to other solved validators or the Producer; instead, its exact `4.00%` share enters `nUnclaimedPartSplit` and is forfeited **50% to the unspendable Protocol Burn address** and **50% to the Developer Treasury**. Meanwhile, locally cached solutions older than $5\text{s}$ (`mapAdamSolutionFirstSeen`) or present at standby handover $t \ge 60\text{s}$ trigger automatic LLMQ `qblockprop` vetoes against censoring proposals, causing coordinator timeout and loss of the $20\%$ (or $3\%$) coordinator share. Thus $\Delta \Pi_{\text{coord}} \le 0$ unconditionally. $\blacksquare$

**Theorem 7 (Nothing-at-Stake and Pre-Computation Mitigation).** *Generating a competing block on a minority fork incurs genuine thermodynamic PoW work $\ge T$ distinct multi-algorithm puzzle solutions and $15$-bit Mainnet `HashX11KVS` registration cost parity, while pre-computing winning PoBLS tickets prior to $\text{Seed}_H$ succeeds with probability $\le \text{negl}(\lambda)$.*

*Proof Sketch.* Even for PoS blocks ($H \ge 200$), `CheckBlock` requires `vAdamCoordinatorSig` and $\ge T$ valid puzzle solutions bound to $\text{Seed}_H \mathbin{\Vert} pk_i \mathbin{\Vert} \text{Nonce}_i$ across 3-permutation chains ($17$ algorithms), preventing costless PoS equivocation across forks. Under `UPGRADE_HARDENING_V4`, `"POWLKv4"` and `"SYBILV4"` preimages commit to `Hash(challenge || blsPubKey)` ($10$-block freshness window on `Zero-Coin PoW`), preventing key-preimage reuse across blocks, while `PoBLS` tickets $T_i$ depend on $\text{Seed}_H$ finalized only upon block $H-1$ acceptance. $\blacksquare$

**Theorem 8 (Conditional Liveness Under Crash and Omission Faults).** *Post-$\text{GST}$ with message delay $\Delta < 15\text{s}$, if at most $7$ primary committee seats in $V[0..14]$ experience crash/omission faults and at least $\lceil 2N_Q/3 \rceil$ active LLMQ masternodes remain online and honest, KRISTA produces a certified block within bounded time $t_{\max}$.*

*Proof Sketch.* If primary Coordinator $C^*$ fails by $t = 45\text{s}$, PoBLS fallback deterministically advances every $30\text{s}$ through online matured ticket holders until reaching an honest standby proposer. If up to $7$ primary committee members are silent, at $t = 60\text{s}$ same-track standby substitution replaces silent seats with live standby members of the same track; even if standby peers are exhausted, threshold relaxation beginning at $t = 120\text{s}$ descends to $T_{\min} = 8$ solved seats ($8 \le 15 - 7$). Finally, because at least $\lceil 2N_Q/3 \rceil$ honest LLMQ masternodes observe the sole settled valid proposal within $\Delta < \text{QUORUM\_MIN\_SLOT\_SETTLE\_SECS} = 15\text{s}$ and are unblocked by the `25s` equivocation guard across slot boundaries, `vQuorumSig` reaches threshold $\lfloor 2N_Q/3 \rfloor + 1$ and finalizes the block. $\blacksquare$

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

| MESCAL `role` | Validation Invariants | Compiled `CScript` Emission |
| :--- | :--- | :--- |
| `hash160` | Raw payload $\le 520\text{ B}$ (`MAX_SCRIPT_ELEMENT_SIZE`); `htlc-equal`/`hash-equalverify` enforce `40`-hex ($20\text{ B}$) | `<data> OP_HASH160` / `OP_HASH160 <h20> OP_EQUAL[VERIFY]` |
| `check-signature-verification` | Canonical compressed (`33 B`) or uncompressed (`65 B`) `secp256k1` curve point | `<pubkey> OP_CHECKSIGVERIFY` (or `OP_CHECKSIG` if `"verify":false`) |
| `equalverify-checksig` | Exact $20$-byte `pubkeyhash` (`40` hex chars) | `OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG` |
| `multi-signature` | Valid $m$-of-$n$ pubkey threshold & validated `secp256k1` pubkeys | `<m> <pk_1> ... <pk_n> <n> OP_CHECKMULTISIG` |
| `lock-time` | Strictly $0 \le \text{lockTime} \le 2^{32}-1$ (`ParseValidatedLockTime`) | `<locktime> OP_CHECKLOCKTIMEVERIFY OP_DROP` |
| `number`, `add`, `sub`, `bool-and`, `bool-or`, `num-equal`, `greater-than`, `drop` | Signed `int64_t` literal (`number`); unary/binary stack arithmetic | `<int64_t>`, `OP_ADD`, `OP_SUB`, `OP_BOOLAND`, `OP_BOOLOR`, `OP_NUMEQUAL`, `OP_GREATERTHAN`, `OP_DROP` |
| `stack-input` | Allowed **exclusively** inside `if-condition` `expressions` | Consumes runtime witness boolean prior to `OP_IF` |
| `coin-lock-miner`, `pow-miner` | Miner identity, nonce/challenge, CLTV lock height, P2PKH target | Structured CLTV + P2PKH ADAM miner registration script |
| `if-condition` | Non-empty `expressions`; $\ge 1$ non-empty branch (`true` / `false`); depth $\le 32$, total AST steps $\le 2048$ | `<exprs> OP_IF <true> [OP_ELSE <false>] OP_ENDIF` |

**Theorem 9 (Static Bounds, Linear Termination, and Gasless Soundness).** *Every contract compiled successfully by `CMescal::Compile` yields a finite acyclic `CScript` bytecode of bounded length whose execution terminates in $O(k)$ stack transitions (where $k$ is the compiled opcode count), guaranteeing deterministic gasless evaluation.*

*Proof Sketch.* `CompileCondition` enforces both a strict recursion depth bound `depth <= 32` (`MAX_MESCAL_CONDITION_DEPTH`) and a monotonic compilation step counter `++nSteps <= 2048`, rejecting cyclic or exponential JSON AST expansion at compile time. Because neither the `CScript` opcode subset nor MESCAL roles admit backward jumps, loops, or dynamic indirect calls, the induced control-flow graph is a finite directed acyclic graph (DAG) with execution trace length upper-bounded by the compiled script length $k \le O(\text{MAX\_SCRIPT\_SIZE})$, establishing unconditional halting without gas metering. $\blacksquare$

### 5.3. Taproot (P2TR) Integration and Dead Man's Switch Specification

Via `compilemescaltotaproot`, a MESCAL JSON contract is compiled into a Taproot leaf (`leafVersion = 0xc0`), hashed with BIP341 tagged hash $\text{TapLeaf} = H_{\text{TapLeaf}}(\text{0xc0} \mathbin{\Vert} \text{compact\_size}(S) \mathbin{\Vert} S)$ to tweak internal x-only public key $P$ into output key $Q = P + H_{\text{TapTweak}}(P \mathbin{\Vert} m) \cdot G$, yielding a Bech32m `P2TR` address alongside `(scriptPubKey, leafScript, controlBlock)`.

Because `MANDATORY_SCRIPT_VERIFY_FLAGS` enforces `SCRIPT_VERIFY_WITNESS | SCRIPT_VERIFY_TAPROOT_BIP341` (`UPGRADE_SEGWIT = 1`, `PROTOCOL_VERSION = 71002`), native witness Taproot (`v1` witness program `OP_1 <32-byte x-only key>`) spends execute cleanly via `txinwitness` (`scriptWitness.stack`) with an empty `scriptSig`. Both 32-byte Schnorr (`BIP340`) key-path/tapscript spends and 33/65-byte ECDSA tapscript spends compute strict BIP341 sighashes committing to spent output values, `scriptPubKey`, leaf hash, and `OP_CODESEPARATOR` index (eliminating legacy fee/amount omission, txid malleability, and pre-BIP341 sighash confusion).

**Case Study — Non-Interactive Inheritance (*Dead Man's Switch*):** Binding `expressions = [Heir-Sig]`, `true = [Lock-Time]`, `false = [Owner-Sig]` compiles deterministically to:

```text
<heir-pubkey> OP_CHECKSIGVERIFY OP_IF <expiry> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_ELSE <owner-pubkey> OP_CHECKSIGVERIFY OP_ENDIF
```

When embedded in a Taproot leaf, the owner spends cooperatively via key-path (`P2TR`) with zero script disclosure; upon long-term owner inactivity (`nLockTime >= expiry`), the heir satisfies the script-path branch without trusted custodians.

---

## 6. Cryptoeconomic Model and Incentive Analysis

KristaTech balances early security liquidity, multi-decade predictability, and infrastructure lock-up through an asymptotically bounded emission schedule paired with **Option A Model D**.

### 6.1. Emission Curve and Supply Convergence

Block emission starts at $R_0 = 17.0\text{ KRISTA}$ at Block $2$ (Blocks `0` and `1` mint `0 KRISTA` on Mainnet, enforcing **Zero Premine**). Every $B_{\text{blocks}} = 259,200$ blocks ($\approx 90$ days at `nTargetSpacing = 30s`), the epoch index advances as $P(H) = \lfloor (H - 2) / 259200 \rfloor$ and block reward decays geometrically by $d = 0.0215$ (`2.15%`):

$$\text{Reward}(P) = R_0 \cdot (1 - d)^P = 17.0 \times (0.9785)^P \text{ KRISTA}$$

**Theorem 10 (Asymptotic Supply Convergence Beneath Hard Cap).** *Under exact $2.15\%$ decay per $259,200$ blocks starting from Block $2$ with $R_0 = 17.0\text{ KRISTA}$, cumulative gross issuance converges strictly below `nMaxMoneyOut = 210,000,000 KRISTA`, leaving a permanent `5,051,163 KRISTA` (`2.41%`) Gap Reserve.*

*Proof.* Summing the exact continuous-equivalent geometric emission series over all epochs $P \ge 0$:

$$S_{\max} = \sum_{P=0}^{\infty} B_{\text{blocks}} \cdot R_0 \cdot (1 - d)^P = \frac{259,200 \times 17.0}{1 - 0.9785} = \frac{4,406,400}{0.0215} \approx 204,948,837 \text{ KRISTA}$$

Integer truncation across $128$-bit `CAmount` arithmetic in `CMasternode::GetBlockValue` makes actual cumulative issuance $\le S_{\max}$. Consequently, the Gap Reserve satisfies $G_{\text{reserve}} = 210,000,000 - 204,948,837 = 5,051,163\text{ KRISTA}$ ($2.41\%$ of `nMaxMoneyOut`), guaranteeing smooth non-cliff emission across $> 45$ years (Year 1: $17.07\text{M}$, Year 2: $32.71\text{M}$, Year 5: $72.25\text{M}$, Year 10: $119.03\text{M}$). $\blacksquare$

### 6.2. Option A Model D Cooperative Reward Matrix

From Block `2` onward, `7.0%` of gross block subsidy routes directly to the Developer Treasury (`KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP`, governance enforced from Block `200`). In bootstrap Blocks `2–199`, `100%` of the `93.0%` net reward (`15.8100 KRISTA`) accrues to the PoW block miner (`3,146.19 KRISTA` net by Block 200; `79,034.19 KRISTA` net by Block 5,000, supporting up to `18.82` theoretical `4,200 KRISTA` Masternodes). From **Block `200` onward**, **Option A Model D (`UPGRADE_MODELD` + `UPGRADE_FAIRNESS`)** allocates the `93.0%` net block pool (`15.8100 KRISTA` in Period 0) as follows:

| Recipient Class | Share of Net Pool | Period-0 Amount (KRISTA) | Eligibility & Execution Rules (`H >= 200`) |
| :--- | :---: | :---: | :--- |
| **Developer Treasury** | `7.0%` of Gross | `1.1900` (+50% unclaimed) | Direct consensus output to `KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP` |
| **Passive Masternode Queue** | `10.0%` of Net | `1.5810` | Selected deterministically via VRF `seed % vActiveMns.size()`, KTDIP3 payout/operator split |
| **LLMQ Quorum Signers** | `10.0%` of Net | `1.5810` (`2.0%`/member for $N_Q=5$) | Paid **1-block lag** strictly to members signing `prevBlock.vQuorumSig` (`-5` PoSe recovery) |
| **Block Producer (PoW Block)** | `20.0%` of Net | `3.1620` + `100% nFees` | Awarded in full to the VRF/PoBLS Coordinator assembling the PoW block |
| **Block Producer (PoS Block)** | `20.0%` of Net | `2.6877` (`17%`) + `0.4743` (`3%`) | Symmetrical **`17%` Staker (`+ 100% nFees`) + `3%` Signing Coordinator** |
| **Committee Validators (15 Seats)** | `60.0%` of Net | `9.4860` (`0.6324` $\times 15$) | Exact `4.00%` per solved seat (**zero remainder** across `8 MN + 2 CL + 3 FP + 2 ZC`) |
| **Unclaimed Seats / Unsigned LLMQ** | Remainder | `50%` Burn / `50%` Treasury | Half sent to Protocol Burn (`KTburnCY...efyWr`, deducted from `nMoneySupply`), half Treasury |

### 6.3. Economic Incentive Equilibrium

Active Masternodes locking `4,200 KRISTA` participate simultaneously in the `10%` passive queue, the `10%` signer-only LLMQ pool (requiring continuous quorum liveness), `8` of `15` (`32%`) active validator slots, and the `>= 55%` Coordinator VRF floor, creating sustained capital lock-up without depriving PoW miners (`20%` Open PoW seats) or PoS stakers (`17% + 100% nFees`, up to `3.0x` PoL kernel weight) of competitive returns. Importantly, pruning legacy `PoB 6x` and `PoM 1.25x` staking multipliers in `v2.0.0.1` (`71001`) eliminates asymmetric burn-farming arbitrage: protocol burns serve purely as permanent supply deflation derived from missed quorum/validator slots.

---

## 7. Comparative Related Work

Table 4 positions KristaTech (`v2.1.0.0`) relative to representative Nakamoto, Masternode, Pure-PoS/BFT, and Declarative Script designs.

| Dimension | Bitcoin [1] | Dash [3] | Algorand [2] | Ouroboros [9] | HotStuff [10] | KristaTech (`v2.1.0.0`) |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| **Consensus Family** | Nakamoto PoW | PoW + ChainLocks (LLMQ) | Pure PoS + BA$\star$ | Epoch PoS + VRF | Leader BFT (3-phase) | Hybrid PoW/PoS + ADAM + PoBLS + LLMQ |
| **Leader / Proposer Predictability** | Unpredictable (PoW race) | Miners race; MNs passive/quorum | Private VRF sortition | Epoch VRF (grinding hardened) | Deterministic view rotation | VRF Coord + Unpredictable PoBLS XOR fallback |
| **Sybil Protection** | Pure hash power | 1,000-coin MN collateral | Stake-weighted VRF | Stake-weighted VRF | Permissioned / Staked validator set | Dual-Track Quotas ($T_{\min}=8 > 7$ non-MN) + `4,200` MN |
| **Witness Malleability Shield** | SegWit tx witness | LLMQ ChainLocks (msg-based) | Self-verifying certs | Per-slot VRF cert | QC hash binding | **Native SegWit tx witness (`UPGRADE_SEGWIT = 1`)** + `vQuorumSig` outside `CBlockHeader::GetHash()` |
| **Spending Policy / Contract Model** | Bitcoin Script / Miniscript [11] | Minimal Script / Evo | TEAL (bounded) | Plutus (eUTXO) | VM / EVM dependent | **MESCAL** (Stateless UTXO Policy DAG + Native SegWit Taproot BIP-341/342) |
| **Supply Curve & Burn Mechanics** | $21\text{M}$, 4-yr 50% halving | $\approx 18.9\text{M}$, 7.14%/yr decay | $10\text{B}$ fixed cap | Fixed / Inflationary | App-dependent | $210\text{M}$ cap, $2.15\%$/90d decay + $50\%$ unclaimed burn |

---

## 8. Synchrony Assumptions, Engineering Trade-offs, and Future Directions

In common with partially synchronous BFT and hybrid protocols [7, 10], KristaTech relies on explicit engineering assumptions and balanced design trade-offs:

1. **Timeout Calibration Under Partial Synchrony:** Resiliency timers (`45s` PoBLS fallback, `60s` standby handover, `120s` threshold relaxation, and `15s` LLMQ slot settle) assume that post-$\text{GST}$ one-way propagation across well-connected peers stays comfortably within $\Delta < 15\text{s}$ (`3,000 ms` ADAM / `1,000 ms` LLMQ grace windows). While adversarial network partitions violating $\Delta$ temporarily stall liveness until $\text{GST}$, safety (*Theorems 3–5*) holds even under full asynchrony provided $\mathcal{A}$ respects the BFT $\lfloor 2N_Q/3 \rfloor + 1$ assumption.
2. **Header Size vs. Stateless Multi-Algorithm Verification:** Carrying `15` validator pubkeys and partial solutions (`vAdamMiners`, `vAdamSolutions`) directly inside headers enables stateless validation without external committee lookups, at the cost of modestly larger block headers relative to single-signature Nakamoto chains. The default block-size policy (`blockmaxsize = 500 KB`) bounds aggregate block bandwidth comfortably under a `30s` block interval.
3. **Bootstrap Convergence Regime ($H < 50,000$ vs. $n_{\text{MN}} \ge 8$):** Prior to accumulating $8$ verified KTDIP3 masternodes on Mainnet below `nAdamThresholdBootstrapLimit = 50,000`, bootstrap threshold $T = 5$ (and emergency floor $3$) prioritizes early chain progression; once verified active masternodes reach $\ge 8$, the strict `8`-of-`15` threshold engages immediately without waiting for block `50,000`.
4. **Future Verification Roadmap:** Key future engineering milestones include: (a) mechanizing **Theorem 9** (MESCAL AST-to-`CScript` compilation soundness and stack-type preservation) and **Theorem 10** (128-bit integer emission bounds in `GetBlockValue`) using proof assistants such as Coq or Isabelle/HOL; (b) formalizing long-horizon empirical Monte Carlo benchmarks for KTDIP3 churn and standby rotation under adversarial latency distributions; and (c) extending static Taproot leaf-tree optimization tools for multi-branch MESCAL contracts.

---

## 9. Conclusion

KristaTech (`v2.1.0.0`, `PROTOCOL_VERSION = 71002`) integrates deterministic identity-pinned **ADAM** committee selection, ultrametric **PoBLS** proposer rotation, stateless **4,080-permutation** coprime hashing chains, compact **`0x02`/`0x03`** **BLS12-381 BFT LLMQs**, and Native SegWit (**`UPGRADE_SEGWIT = 1`**) bounded-depth **MESCAL** Taproot smart contracts under a unified UTXO architecture. Through structural seat isolation ($T = T_{\min} = 8 > 7$ non-masternode seats), cross-context BLS domain separation, Equal-Work-Equal-Pay Model D incentives, and an asymptotically bounded $210\text{M}$ supply curve, the protocol establishes formal safety against Sybil capture, seed grinding, witness malleability, and miner censorship while maintaining liveness under crash and omission faults.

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

[14] G. Sanders, J. Rubin, and KristaTech Core Developers, "KRISTA Improvement Proposals (KTIP-0002 to KTIP-0014): ADAM, PoBLS, Model D, MESCAL, and KTDIP3 Specifications," `/doc/ktips/`, KristaTech Repository, 2026.

[15] KristaTech Core Developers, "KristaTech (`v2.1.0.0`, `PROTOCOL_VERSION = 71002`) Consensus Reference Implementation (`src/adam.cpp`, `src/llmq.cpp`, `src/kernel.cpp`, `src/script/mescal.cpp`, `src/masternode-payments.cpp`)," 2026.
