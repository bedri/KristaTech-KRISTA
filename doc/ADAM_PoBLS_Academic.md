# ADAM + PoBLS: Sybil-Bounded Dual-Track Consensus, Ultrametric BLS Proposer Fallback, and Witness-Isolated BFT Quorum Finality

**Protocol Baseline:** `v2.1.1.0` (`PROTOCOL_VERSION = 71003`, `UPGRADE_SEGWIT = 1`, `UPGRADE_LLMQ_RECEIPT = 202`)  
**Document Type:** Standalone Consensus & Security Research Paper (`doc/ADAM_PoBLS_Academic.md`)  
**Keywords:** Byzantine Fault Tolerance, Cooperative Hybrid Consensus, Dual-Track Quorum Election, Proof-of-BLS, Ultrametric Distance, BLS12-381 Aggregate Signatures, Witness Isolation, Hash-Committed KTLQ Receipts, Anti-Equivocation, Partial Synchrony.

---

## Abstract

Hybrid Proof-of-Work / Proof-of-Stake (PoW/PoS) blockchains aim to preserve the external thermodynamic security floor of PoW alongside fast deterministic finality and stake alignment, yet frequently remain exposed to pool centralization, adaptive leader Denial-of-Service (DoS), entropy grinding, witness malleability, and non-malleable deadlock under partial synchrony. We present a comprehensive formal specification and security proof framework for the integrated **ADAM (A Decentralized Approach Model)** and **PoBLS (Proof of BLS)** consensus architecture deployed in **KristaTech (`v2.1.1.0`, `PROTOCOL_VERSION = 71003`)**.

Our protocol separates consensus responsibility across three coupled cryptographic subsystems: (i) **Identity-Pinned Dual-Track Committee Selection (ADAM)**, combining deterministic `KTDIP3` collateralized masternodes (`4,200 KRISTA`), `Coin-Lock` (`250 KRISTA`), `Funded PoW-Lock` (`10 KRISTA`), and parity `15`-bit `HashX11KVS` `Zero-Coin` miners behind mandatory `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` key pinning, `100`-block VRF key maturity, and compile-time bounded seat quotas ($N = 15$, threshold $T = T_{\min} = 8 > 7$ non-masternode seats) with a $\ge 55\%$ masternode Coordinator VRF floor; (ii) **Stateless 4,080-Permutation Multi-Algorithm Work & Ultrametric PoBLS Fallback**, evaluating 3-permutation chains across $17$ single-pass hash functions over $\mathbb{Z}_{2^{256}}$ with bijective odd coprime multipliers while ranking stalled block recovery across $(\{0,1\}^{256}, \oplus)$ XOR ticket distances; and (iii) **Witness-Isolated BFT Long-Living Masternode Quorums (LLMQs)** ($N_Q \in \{5, 9, 11, 15\}$, threshold $\lfloor 2N_Q/3 \rfloor + 1$ via `BuildDeterministicQuorum`) emitting flat 99-byte O(1) compact BLS12-381 certificates (`FORMAT_COMPACT_AGG_BLS = 0x02`, or `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03` during P2PK fallback), enforcing `10`-context BLS12-381 domain separation, `25s` anti-equivocation guards, `15s` slot settle windows, `90s` unmined-lock expiry (`QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90`), strict exclusion of `vQuorumSig` from `CBlockHeader::GetHash()`, and (from `UPGRADE_LLMQ_RECEIPT` at Mainnet `202` / Testnet & Regtest `201`) a hash-committed 99-byte `"KTLQ"` `OP_RETURN` lag-1 receipt inside block `H`'s `txPayee` enforcing signer-only `10%/N_Q` payouts (`50/50` Burn/Treasury on missing slots, zero LLMQ PoSe penalty under Option `1A`) with zero disk `block(H-1)` or witness-malleable state reads. We formalize ten security and liveness theorems proving bounded-Sybil safety, non-malleability, livelock freedom, zero financial incentive for censorship under Option A Model D (`10%/10%/20%/60%`), and bounded-time block finality under up to $7$ committee omissions and $\le \lfloor (N_Q - 1)/3 \rfloor$ Byzantine quorum faults.

---

## 1. Introduction

Consensus protocols operating over public peer-to-peer networks must simultaneously satisfy **Safety** (no two honest nodes finalize conflicting prefixes), **Liveness** (valid transactions enter finalized blocks within bounded post-synchrony delay), **Fairness / Censorship Resistance** (honest validators are neither evicted without fault nor economically starved), and **Sybil / Grinding Resilience** under open identity creation [1, 2, 7].

Single-paradigm architectures encounter structural bottlenecks when pushing all four properties simultaneously. Nakamoto PoW [1] prevents Sybil dominance through physical work but provides only probabilistic finality and induces industrial ASIC/pool centralization. Pure PoS and committee-based BFT protocols [2, 9, 10] eliminate hash-energy concentration and provide instant finality, yet remain sensitive to nothing-at-stake simulation over deep forks [5] and pre-schedule leader targeting when block proposers are known ahead of their slots. Earlier masternode systems [3] introduced two-tier collateralized quorums, but historically lacked fine-grained quota isolation against free-entry committee flooding, explicit fallback timeout boundaries tied to slot-aligned anti-equivocation, and cryptographic separation between block headers and threshold witness certificates.

### Contributions

We establish the complete consensus design and formal threat analysis of **ADAM + PoBLS (`v2.1.1.0`, `71003`)** across six contributions:

- **C1 (Sybil-Resilient Dual-Track Committee & Capital VRF Isolation):** We formalize `SelectAdamNodes` and `ElectDualTrackValidators` across $N = 15$ seats (`8 MN + 2 Coin-Lock + 3 Funded PoW + 2 Free Entry`) paired with `ADAM_FAIR_COORD_V5` (`4200:250:10:0`, $\ge 55\%$ Active MN VRF floor), `ADAM_VRF_KEY_MATURITY = 100`, and compile-time invariants proving that capturing all $7$ non-masternode seats leaves $\mathcal{A}$ strictly below both $T = 8$ and $T_{\min} = 8$ (*Theorem 3*).
- **C2 (10-Domain BLS12-381 Key Pinning, Witness Isolation & `"KTLQ"` Receipts):** We analyze cold/hot `KTDIP3` (`evodb`) separation alongside non-MN `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` V4 registration commitments (`"POWLKv4"`/`"SYBILV4"`), proving rogue-key immunity, cross-context non-replayability, seed non-grinding, immunity against post-hash header malleability via `nLlmqWitnessIsolationHeight = 1`, and witness-malleability-free lag-1 signer attribution via hash-committed 99B `"KTLQ"` `OP_RETURN` receipts (`UPGRADE_LLMQ_RECEIPT`, Mainnet `202` / Testnet & Regtest `201`) validated strictly from `H-2` DIP3 state and `H-1` header hash (*Theorems 4 and 5*).
- **C3 (Stateless 4,080-Permutation Coprime Hash Chain):** We specify KRISTA's deterministic header/puzzle chaining over $17$ single-pass hash algorithms (`kUniformAlgos`, excluding asymmetric `X11KVS`), proving exact bijectivity and zero entropy loss modulo $2^{256}$ (*Theorem 1*).
- **C4 (Cache-Independent PoBLS XOR Ultrametric & Dual-Sig Cooperative PoS):** We prove uniform $1/N$ proposer fairness in $(\{0,1\}^{256}, \oplus)$ (*Theorem 2*), formalize the `1500 ms` PoW/PoS slot-opening alternation, and specify multi-hop P2P co-signing (`POSCOORDREQ`/`POSCOORDSIG`) guarded against dual-branch proposals via `ActiveProposalGuard` and mandatory two-signature PoS validation (`vAdamCoordinatorSig` + `vchBlockSig`) (*Algorithm 2, Theorem 9*).
- **C5 (Anti-Equivocation State Machine with Unmined-Lock Recovery):** We specify `ComputeQuorumProposalSlot` and `AllowQuorumSignature`, demonstrating how `25s` equivocation guards, `15s` settle delays, `mapCoordProposals`, and **`QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90`** prevent permanent quorum livelock if an earlier certified block remains unmined while preserving BFT safety per height (*Algorithm 3, Theorem 7*).
- **C6 (Quorum Resiliency & Equal-Pay Anti-Censorship Economics):** We model empty-vector placeholders, `3,000 ms` ADAM / `1,000 ms` LLMQ grace windows, late `QUORUMSIGSHARE` tip collection + `BroadcastLateQuorumSigIfNeeded` + `BuildBestPrevBlockQuorumSignature` disjoint `0x02` BLS merging, `5s` `KTLQ` omission vetoes (`>= 90s` gap bypass), $t \ge 60\text{s}$ same-track standby handover, $t \ge 120\text{s}$ threshold relaxation, `M-4` Proof-of-Service (PoSe) fairness (`0` LLMQ penalty under Option `1A`), and Option A Model D payouts (`10%/10%/20%/60%`), proving $\Delta \Pi_{\text{coord}} \le 0$ for censoring coordinators and conditional bounded-time liveness (*Theorems 8 and 10*).

### Organization

Section 2 defines the network, cryptographic, and threat models plus authoritative parameters. Section 3 details Sybil-hardened registration and BLS12-381 key pinning. Section 4 specifies the ADAM VRF seed chain and Dual-Track election. Section 5 derives the multi-algorithm hashing chain. Section 6 formalizes PoBLS fallback and Cooperative PoS co-signing. Section 7 presents dynamic BFT LLMQs, witness isolation, and anti-equivocation. Section 8 establishes placeholder resiliency, PoSe fairness, and Theorems 3–10. Section 9 compares KRISTA against prior protocols, reviews synchrony boundaries, and concludes.

---

## 2. System, Timing, Cryptographic, and Adversary Model

### 2.1. Partial Synchrony and P2P Timing Discipline

Consensus nodes execute over an open peer-to-peer mesh governed by **partial synchrony** [7]: prior to an unknown Global Stabilization Time ($\text{GST}$), network partitions or adversarial message delays may temporarily exceed protocol timers; after $\text{GST}$, honest messages propagate across connected honest peers within unknown-to-adversary bounded delay $\Delta$. Target spacing is `nTargetSpacing = 30 s` (`10 s` on Regtest), aligned on `TimeProtocolV2` `15`-second boundary slots. Consensus safety (*Theorems 3–7*) relies solely on cryptographic assumptions and threshold arithmetic, remaining invariant even under full asynchrony; liveness (*Theorem 10*) holds whenever $\Delta$ respects slot escalation timeouts ($15\text{s}$ settle / $30\text{s}$ fallback / $45\text{s}$ handover budgets).

### 2.2. Cryptographic Assumptions

Under security parameter $\lambda = 128$:
1. **Hash Random Oracles (ROM):** $\text{SHA256D}$, `HashX11KVS` (`7`-level `127`-branch recursive CPU registration hash), and all $17$ single-pass functions in `kUniformAlgos` are modeled as independent collision- and preimage-resistant random oracles.
2. **Pairings & Proof-of-Possession:** BLS12-381 (`supranational/blst`, $\mathbb{G}_1$ public keys `48 B`, $\mathbb{G}_2$ signatures `96 B`, pairing $e: \mathbb{G}_1 \times \mathbb{G}_2 \rightarrow \mathbb{G}_T$) satisfies co-CDH hardness; rogue-key cancellation is precluded via explicit PoP (`BLS_POP_..._KRISTA_DIP3_POP_V1_` and `OP_2DROP` miner PoP) and domain separation across 10 disjoint tags [8].
3. **Standard Signatures:** Transaction inputs and PoS block signatures (`vchBlockSig`) use `secp256k1` (`VerifyStrictDER`, enforcing canonical BIP66 low-S encoding).

### 2.3. Threat Model

Adversary $\mathcal{A}$ runs in Probabilistic Polynomial Time (PPT), may corrupt arbitrary subsets of Track 1B/Track 2 nodes (up to all $7$ non-masternode committee seats) plus a strict Byzantine minority $f \le \lfloor (N_Q - 1)/3 \rfloor$ of active LLMQ masternodes, and may:
- Spawn arbitrary uncollateralized `Zero-Coin PoW` Sybil keys within registration puzzle limits and `240`-key caps;
- Submit malformed, unpinned, or conflicting `ProRegTx` / miner registration scripts;
- Delay, censor, or selectively omit honest committee solutions when acting as Coordinator $C^*$;
- Attempt equivocating `qblockprop` proposals within a slot, cross-domain signature replays, witness permutations to induce competing block hashes, or costless fork staking.

We exclude supermajority compromise ($\ge \lceil 2N_Q/3 \rceil$ corrupted LLMQ masternodes) and ROM/co-CDH breaks outside probability $\text{negl}(\lambda)$.

### 2.4. Authoritative Consensus & Timing Parameters (`v2.1.1.0` / `71003`)

| Category | Parameter / Constant | Mainnet Value | Consensus / Security Role |
| :--- | :--- | :--- | :--- |
| **Version & Forks** | `PROTOCOL_VERSION`, `UPGRADE_SEGWIT`, `MODELD`, `UPGRADE_LLMQ_RECEIPT` | `71003`, `H1` / `H200` / `H202` | Unified V12 / Model D / PoS (`200`), `"KTLQ"` Receipt (`202`; `201` TN/RT), SegWit/V1–V4 (`H1`) |
| **Starting Difficulty** | `powLimit`, `nAdamDifficultyShiftV1 / V2` | `(~0) >> 20`, `10` / `6` | `0x1e0ffff0` (`~30s` early blocks); $\text{scaledTarget} = \min(\text{Target} \ll \text{shift}, \text{powLimit})$ |
| **Committee Quotas** | `ADAM_MODELD_MINERS_COUNT`, Track `(MN, CL, FP, ZC)` | `15`, `(8, 2, 3, 2)` | Compile-asserted `8 >= 8`, `T_min = 8 > 7` non-MN seats |
| **ADAM Thresholds** | `nAdamThresholdModelD`, `T_bootstrap`, `nAdamThresholdBootstrapLimit` | `8`, `5` (`3` min if MN`<8`), `50,000` | Jumps immediately to `8` once active MNs $\ge 8$ (`Testnet`: `3`) |
| **VRF Maturity & Floor** | `ADAM_VRF_KEY_MATURITY`, `nProUpRegCooldownBlocks`, `ADAM_FAIR_COORD_V5` | `100` blks, `100` blks, `>= 55%` | Weights `4200 : 250 : 10 : 0`; `11 * sumNonMN > 9 * sumMN` scaling |
| **Grace & Fallback Timers** | `ADAM_SOLUTION_GRACE_WINDOW_MS`, `LLMQ_SIG_GRACE_WINDOW_MS`, `ADAM_SLOT_PRIORITY_WINDOW_MS` | `3,000 ms`, `1,000 ms`, `1,500 ms` | Allows 15/15 arrival, quorum sig gathering, PoW/PoS slot alternation |
| **Escalation Schedule** | Fallback Coord / Standby / Relax / Slot | `45s` (`30s` slots) / `60s` / `120s` (`60s` steps) | Bounded by `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8` (`> 7`) |
| **LLMQ Guard State** | `EQUIVOCATION_GUARD` / `SLOT_SETTLE` / `UNMINED_LOCK_EXPIRY` | `25s` / `15s` / `90s` | Slot-aligned anti-equivocation + deadlock recovery (`5s` grace at boundaries) |
| **Liveness & Sync** | `ADAMSOL` sync on `VERACK`, `5s` `KTLQ` veto (`90s` gap bypass), `M-4` PoSe | `32` msgs, `5s`/`90s`, `-5` / `0` / `+5` | Silent primary committee & missed primary coord penalized `+5`; LLMQ non-sign `0` (`10%/N` forfeit) |

---

## 3. Sybil-Hardened Identity, Registration, and BLS12-381 Key Pinning

Consensus participation in `v2.0.0.1` (`71001`) eliminates legacy in-memory `mnodeman` voting and legacy on-chain MN heartbeat pings (`mnpingstate_v3` pruned), binding every identity strictly to UTXO/evodb state and cryptographic keys (`src/evo/deterministicmns.cpp`, `src/adam.cpp`, `src/crypto/bls.cpp`):

### 3.1. KTDIP3 Deterministic Masternodes (`UPGRADE_DIP3`)

Active Masternodes lock `4,200 KRISTA` unspent and register via special transaction `ProRegTx` (`nVersion == 2`, mandatory `blsPoP`, compressed `pubKeyOwner`), maintaining service endpoints via `ProUpServTx`, key rotations via `ProUpRegTx`, and operator revocations via `ProUpRevTx`. Hot-node operators hold **strictly `blsPubKeyOperator`** without access to cold collateral funds (`pubKeyOwner`). Two cooldowns protect identity stability:
- `consensus.nProUpRegCooldownBlocks = 100` (`bad-proupreg-cooldown` enforced via `nOperatorKeyHeight`) throttles operator BLS key rotations;
- `consensus.nPoseReviveCooldownBlocks = 120` prevents instant PoSe ban cycling.

All DIP3 signatures (`ADAM_VRF`, `ADAM_COORD`, `ADAM_SOL`, `LLMQ_BLOCK`, `POS_COORD_REQ`) verify via `VerifyDip3OperatorBLS` strictly requiring **empty `ecdsaSig`** (`SignBLSOperatorOnly`), failing closed on banned (`IsPoSeBanned`) or revoked state.

### 3.2. Non-Masternode Registration Tracks and V4 BLS Pinning

Under `UPGRADE_HARDENING_V4` (`Height 1`), every non-MN registration output (`Coin-Lock`, `Funded PoW-Lock`, `Zero-Coin PoW`) MUST prepend `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP`, enforced identically across `AcceptToMemoryPoolWorker`, `CheckBlock`, `CheckInputs`, and `ExtractBlockMinerRegEntries` (`CheckRegistrationBlsBinding` rejects missing prefixes [`bad-txns-minerreg-missing-bls`], invalid Proof-of-Possession [`bad-txns-minerreg-bls-pop`], and keys bound to another owner [`bad-txns-minerreg-dup-bls`]). Validated registrations persist in LevelDB `"adamregcache_v3"` and pin `(blsPubKey, nHeight, blockHash)` inside fork-aware `CAdamBlsPinCache` (`"adampinstate_v4"` via `PinBLSPubKey` + `MakeActiveChainPinPredicate`, automatically invalidating orphaned-branch key bindings on reorg). `VerifyAdamOrDip3Signature` enforces signing **solely with the registration-pinned BLS key**, removing attacker choice over keypairs at signing time.

| Registration Path | Seat Track | Capital Lock / Tx Limits | Puzzle & Preimage Binding (V4) | Maturity & Lease / TTL | Coord VRF Weight |
| :--- | :---: | :--- | :--- | :--- | :---: |
| **KTDIP3 Masternode** | Track 1A (`8`) | `4,200 KRISTA` unspent; DIP3 v2 `ProRegTx` | `blsPoP` (`PROTX_POP` DST) | `100` blks VRF maturity; perpetual while valid | `4,200` ($\ge 55\%$ floor) |
| **Coin-Lock (`lock`)** | Track 1B (`2`) | `250 KRISTA` CLTV; `100`-conf inputs; max `1`/tx, `1`/blk | `<blsPubKey><blsPoP>OP_2DROP`; `33B` pk | `100` blks VRF maturity; `2,880+` blks (`2,900` wallet) | `250` |
| **Funded PoW-Lock** | Track 2 (`3`) | `10 KRISTA` CLTV; `100`-conf inputs; max `1`/tx, `1`/blk | `HashX11KVS` (`15`-bit Mainnet) over `"KRPL"\|\|H(chal\|\|blsPk)\|\|pk\|\|"POWLKv4"\|\|nonce` | `100` blks chal freshness & VRF maturity; `2,880+` blks | `10` |
| **Zero-Coin PoW** | Track 2 (`2`) | `0 KRISTA` (`0x01:0` sentinel); max `1`/blk, `240`-key pool cap | `HashX11KVS` (`15`-bit parity) over `"KRZC"\|\|H(chal\|\|blsPk)\|\|pk\|\|"SYBILV4"\|\|nonce` | `10`-blk chal window (`8` mempool); `240`-blk lease (`260` wallet) | `0` (while funded $\exists$) |

### 3.3. 10-Domain BLS12-381 Separation

`GetBLSDomainTag(BLSDomain)` (`src/crypto/bls.cpp`) binds every signature to a unique IETF-compliant ciphersuite DST:
- PoP tag: `BLS_POP_BLS12381G2_XMD:SHA-256_SSWU_RO_POP_KRISTA_DIP3_POP_V1_` (`BLSDomain::PROTX_POP`);
- Nine signature tags (`BLS_SIG_BLS12381G2_XMD:SHA-256_SSWU_RO_NUL_KRISTA_<ROLE>_V1_`) for `<ROLE>` $\in$ `{ADAM_VRF, ADAM_COORD, ADAM_SOL, LLMQ_BLOCK, LLMQ_TREASURY, POS_BLOCK, POS_COORD_REQ, PROTX_UPSERV, PROTX_UPREV}`.

---

## 4. ADAM Election Layer: Rolling VRF Seeds, Dual-Track Quotas, and Capital-Weighted VRF

### 4.1. Rolling VRF Seed Evolution (`ComputeNextAdamSeed`)

From `UPGRADE_ADAM` (`H >= 200`), block height $H$ deterministically computes $\text{Seed}_H$ from $(H-1)$'s VRF proof (`src/adam.cpp:1262`):

$$\text{Seed}_H = \text{SHA256D}\left(\text{Seed}_{H-1} \mathbin{\Vert} \text{blsPubKey}_{H-1}[48\text{B}] \mathbin{\Vert} \text{blsSig}_{H-1}[96\text{B}]\right)$$

where $\text{blsSig}_{H-1} = \text{Sign}_{sk_{C^*}}\big(\text{Seed}_{H-2}; \text{DST}_{\text{ADAM\_VRF}}\big)$ is embedded in `vAdamVRFProof` **prior** to header hashing `CBlockHeader::GetHash()`, cryptographically sealing the next epoch seed into block $(H-1)$'s immutable identity.

### 4.2. Dual-Track Committee & Capital-Weighted Coordinator VRF

To prevent cache cross-contamination across upgrade edges, `SelectAdamNodes` keys its bounded LRU cache on `(seed, nHeight, fOpenEntry, fModelD, vrfMaturedKeys, activeMNs, poolDigest)`. Algorithm 1 specifies the exact election procedure.

```text
Algorithm 1: SelectAdamNodes & ElectDualTrackValidators (Model D, N = 15)
Input: Rolling Seed_H, Height H, Active KTDIP3 MNs M, Coin-Lock CL, Funded PoW FP, Zero-Coin ZC
Output: Primary Committee V[0..14], Track Standby Lists S_MN, S_CL, S_OP, Coordinator C*

1. Construct candidate sets with verified >= 100-blk VRF maturity flags (ADAM_VRF_KEY_MATURITY = 100).
   Compute deterministic rank key for every key pk in Pool:
     Rank(pk) = SHA256D(Seed_H || pk)   // strictly 33-byte compressed pubkeys (UPGRADE_FAIRNESS)
   Sort M, CL, FP, ZC individually by Rank(pk) ascending.
2. Committee Selection (ElectDualTrackValidators, H >= nAdamDualTrackHeight = 200):
   a) Sub-Track 1A (8 seats): Take top min(|M|, 8) from M -> V.
   b) Sub-Track 1B (2 seats): Take top min(|CL|, 2) from CL -> V.
      If vacancies remain in 1B, spill from unused M -> FP -> ZC.
   c) Track 2 (5 seats, nAdamOpenEntryHeight = 1):
      - Priority 2A (3 seats): Take top min(|FP|, 3) funded PoW-Locks (10 KRISTA / Bootstrap).
      - Priority 2B (2 seats): Take top min(|ZC|, 2) Zero-Coin Open-Entry miners (0 KRISTA).
      - Fill vacant Track 2 seats in order: unused FP/Bootstrap -> unused ZC.
   d) Global Committee Spillover (if |V| < 15):
      Fill remaining slots in strict priority: unused M -> unused Open PoW (FP -> ZC) -> unused CL.
   e) Construct same-track standby queues S_MN, S_OP, S_CL preserving Rank order for indices m >= 15.
3. Coordinator Selection (ADAM_FAIR_COORD_V5):
   Let Cand = {pk in FundedPool : keyAge(pk) >= 100}; if Cand is empty, let Cand = FundedPool.
   If Cand is non-empty:
     sumMN = 4200 * |Cand intersect M|;  sumNonMN = 250 * |Cand intersect CL| + 10 * |Cand intersect FP|.
     If 11 * sumNonMN > 9 * sumMN:   // enforce exact >= 55.0% MN security floor in 256-bit arith_uint256
       Scale weight_MN(pk) = 4200 * (11 * sumNonMN); weight_NonMN(pk) = w(pk) * (9 * sumMN);
     Else:
       weight(pk) = w(pk) in {4200, 250, 10}.
     W_tot = sum_{pk in Cand} weight(pk).
     u = UintToArith256(SHA256D(Seed_H || "ADAM_FAIR_COORD_V5")) mod W_tot.
     Select C* in Cand whose cumulative interval contains u.
   Else (Bootstrap / Zero-Coin Fallback):
     Select top Rank(pk) from Bootstrap keys (Blocks 1..199) or ZC.
```

---

## 5. Stateless Multi-Algorithm Block Hashing Chain and Puzzle Pipeline

### 5.1. Uniform Single-Pass Selector & V12 3-Permutation Solver

Under `UPGRADE_FAIRNESS` (`Height 1`), KRISTA restricts committee puzzle algorithms to `kUniformAlgos` (`17` algorithms: `blake`, `bmw`, `groestl`, `jh`, `keccak`, `skein`, `luffa`, `cubehash`, `shavite`, `simd`, `echo`, `DoubleSHA256`, `hamsi`, `fugue`, `shabal`, `whirlpool`, `haval`), explicitly **omitting index `11` (`X11KVS`)** so single-pass CPU/GPU implementations experience uniform computational cost without asymmetric `127`-branch recursion (`X11KVS` remains strictly scoped to registration identity gates `"POWLKv4"`/`"SYBILV4"`).

For Version 12 blocks (`UPGRADE_POMBL = 200`), `GetAdam3PermutationAlgos(hashPrevBlock, MinerPubKey_i)` draws 3 **distinct** indices without replacement ($P(17,3) = 4,080$ permutations). Given `Challenge = Seed_H || CompactSize(MinerPubKey_i) || MinerPubKey_i || LE32(Nonce_i)` and seat index $k_i = \text{minerIdx} + 1$, validator $i$ searches nonces such that:

$$\text{PuzzleHash} = \text{Hash}_{\text{algo}_1}\!\Big(\big(\text{Hash}_{\text{algo}_2}\big((\text{Hash}_{\text{algo}_3}(\text{Challenge}) \cdot k_i) \bmod 2^{256}\big) \cdot k_i\big) \bmod 2^{256}\Big) \le \text{scaledTarget}$$

where $\text{scaledTarget} = \min(\text{Target} \ll \text{activeShift}, \text{powLimit})$ (`activeShift = 6` in V12 post-Model D; `10` in V11). Each validator signs `PuzzleHash` using its BLS identity key under `BLSDomain::ADAM_SOL` (`vAdamSolutions[i]`).

### 5.2. Stateless Block Header Hashing Chain (`CBlockHeader::GetHash()`)

During header hashing, fields `vAdamCoordinatorSig` and **`vQuorumSig` (V12 isolated witness)** are excluded, while `vAdamMiners`, `vAdamSolutions`, and `vAdamVRFProof` are included. Let $M = |\text{vAdamMiners}|$ (for V12 with matching `vAdamSolutions.size() == M`, or $M - 1$ when `fFallbackMode`). For each round $i \in \{0, \dots, M-1\}$:
1. Compute `roundHash_i = SHA256D(hashPrevBlock || LE32(i))` and odd coprime multiplier $m_i = \max(3, \text{roundHash}_i[0] \mid 1)$.
2. Initialize $X_0 = \text{SerializedHeader}$ and $X_{i>0} = H_{i-1}$. Evaluate the 3-permutation compound hash multiplied modularly by $m_i$:

$$H_i^{(3)} = \text{Hash}_{\text{algo}_3}(X_i), \quad H_i^{(2)} = \text{Hash}_{\text{algo}_2}\big((H_i^{(3)} \cdot (i+1)) \bmod 2^{256}\big), \quad H_i = \Big(\text{Hash}_{\text{algo}_1}\big((H_i^{(2)} \cdot (i+1)) \bmod 2^{256}\big) \cdot m_i\Big) \bmod 2^{256}$$

The final value $H_{M-1}$ defines `CBlockHeader::GetHash()`.

**Theorem 1 (Bijectivity and Zero Entropy Loss Modulo $2^{256}$).** *For every round $i$ with odd multiplier $m_i \ge 3$, the modular multiplication operator $\phi_i(x) = (x \cdot m_i) \bmod 2^{256}$ is a bijection over $\mathbb{Z}_{2^{256}}$, losing zero min-entropy and precluding multi-round collision degeneracy.*

*Proof.* Since bitwise OR with `1` fixes the least significant bit of $m_i$, $m_i \equiv 1 \pmod 2$. Because $2^{256}$ factors solely into powers of prime $2$, $\gcd(m_i, 2^{256}) = 1$, placing $m_i$ inside the multiplicative group of units $\mathbb{Z}_{2^{256}}^{\times}$. By Euler's totient theorem, $m_i$ possesses a unique inverse $m_i^{-1} = m_i^{2^{255}-1} \bmod 2^{256}$. Thus $x \mapsto (x \cdot m_i) \bmod 2^{256}$ is strictly one-to-one and onto over all $2^{256}$ digests, preserving full collision entropy across all $M = 15$ rounds while breaking commutativity between indices $i \ne j$. $\blacksquare$

---

## 6. PoBLS Ultrametric Fallback and Cooperative Hybrid PoS Co-Signing

### 6.1. PoBLS Distance Space and Unbiased Fallback Ordering

If primary Coordinator $C^*$ fails to finalize and propagate a block within `ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45`, proposer authority falls back to the elected committee ranked by **Proof of BLS (PoBLS)** XOR distance (`src/adam.cpp`). Extracting $(pk_{\text{bls},i}, \sigma_i)$ from each validator's solution or identity registry:

$$T_i = \text{SHA256D}\left(pk_{\text{bls},i}[48\text{B}] \mathbin{\Vert} \sigma_i[96\text{B}] \mathbin{\Vert} \text{LE32}(H)\right), \qquad T_{\text{target}} = \text{SHA256D}\left(\text{Seed}_H \mathbin{\Vert} \text{LE32}(H)\right), \qquad D_i = T_i \oplus T_{\text{target}}$$

Under `UPGRADE_HARDENING_V3` (`H-3`), `RankValidatorsByPoBLSDistance` deliberately excludes local `mapSolutions` presence from ranking so every honest peer computes an identical ordered list `vRanked`, prioritizing `ADAM_VRF_KEY_MATURITY = 100`-block matured validators ahead of newly registered keys before sorting ascending on $D_i$.

**Theorem 2 (Ultrametricity and $1/N$ Proposer Selection Fairness).** *Define $d(x,y) = x \oplus y$ over $\{0,1\}^{256}$. Then $(\{0,1\}^{256}, d)$ is an ultrametric space, and under ROM + deterministic BLS signatures each of the $N$ matured elected committee validators wins slot $0$ of fallback rotation ($D_i = \min_j D_j$) with probability identically equal to $1/N$.*

*Proof Sketch.* Non-negativity ($d(x,y)=0 \iff x=y$) and symmetry ($x\oplus y = y\oplus x$) follow directly over $\mathbb{F}_2^{256}$. Comparing the highest differing bit index between $x, z$ against intermediate point $y$ yields $\text{msb}(x \oplus z) \le \max(\text{msb}(x \oplus y), \text{msb}(y \oplus z))$, verifying the strong ultrametric triangle inequality $d(x,z) \le \max(d(x,y), d(y,z))$ [12]. Because $(pk_{\text{bls},i}, \sigma_i)$ is deterministic per validator and independent of $T_{\text{target}}$ (fixed once $\text{Seed}_H$ commits at block $H-1$), $T_i$ distributes uniformly over $\{0,1\}^{256}$; XORing with fixed $T_{\text{target}}$ permutes $\{0,1\}^{256}$ bijectively, rendering $\{D_i\}_{i=1}^N$ i.i.d. uniform over $[0, 2^{256}-1]$. By exchangeability, $\Pr[D_i = \min_j D_j] = 1/N$. $\blacksquare$

### 6.2. Slot Rotation, Grace Windows, and Cooperative PoS P2P Co-Signing (`POSCOORDREQ` / `POSCOORDSIG`)

Hybrid blocks (`H >= 200`) support both PoW and Cooperative PoS (`PoS 1.0x` + live self-renewing `PoL 3.0x`; voluntary `PoB 6x`/`PoM 1.25x` pruned in `v2.0.0.1`). Alternating slot openings grant a **`ADAM_SLOT_PRIORITY_WINDOW_MS = 1,500 ms`** head start based on `!pindexPrev->IsProofOfStake()` so PoW and PoS blocks alternate naturally while seamlessly allowing the counterpart after `1.5s`. Every PoS block MUST include both `vAdamCoordinatorSig` and staker signature `vchBlockSig` (`CheckBlock` rejects single-sig PoS blocks unconditionally).

```text
Algorithm 2: Fallback Slot Assignment & Decentralized POSCOORDREQ / POSCOORDSIG Co-Signing
1. Fallback Timing (t = nBlockTime - nParentTime):
   - If t < 45s: activeCoordinator = primary C* (early fallback rejected: bad-adam-coord-sig).
   - If t >= 45s:
       nRawSlot    = (t - 45) / 30
       nSlotOffset = (t - 45) % 30
       activeFallback = vRanked[nRawSlot mod |vRanked|]
       prevFallback   = vRanked[(nRawSlot - 1) mod |vRanked|] (if nRawSlot > 0)
     Validation accepts activeFallback, or prevFallback when (nRawSlot > 0 and nSlotOffset < 5s), or C*.
2. Remote PoS Co-Signing (when PoS staker does not hold activeCoordinator locally):
   - Staker builds template (vAdamSolutions >= T), signs ComputePoSCoordRequestHash with coinstake key,
     and relays multi-hop P2P POSCOORDREQ (validated via CheckBlock(fCheckSig=false) & CheckProofOfStake).
   - Active Coordinator node verifies VerifyPoSCoordRequestAuth + TestBlockValidity,
     acquires single-proposal lock AcquireCoordinatorProposalSlot(parentHash, C*), preventing
     conflicting PoW+PoS assembly by the same coordinator, attaches vAdamVRFProof & vAdamCoordinatorSig,
     and broadcasts POSCOORDSIG matching mapSeenPoSCoordReqs back to the staker for LLMQ signing & vchBlockSig.
```

---

## 7. Dynamic BFT LLMQ Certification, Witness Isolation, and Anti-Equivocation State Machine

### 7.1. Epoch Pre-Seed Membership and Dynamic BFT Thresholds

At height $H \ge 200$ (`UPGRADE_MODELD`), active quorum size scales dynamically from verified `evodb` KTDIP3 active masternodes via `GetTargetQuorumSize`:
$$N_Q = 5 \; (n_{\text{MN}} < 25), \quad 9 \; (25 \le n_{\text{MN}} < 50), \quad 11 \; (50 \le n_{\text{MN}} < 100), \quad 15 \; (n_{\text{MN}} \ge 100)$$
From $H \ge 1,400$ on Mainnet (`>= 1,000` Testnet, `>= 800` Regtest), `GetActiveQuorum` invokes `BuildDeterministicQuorum(H)` at **every block** anchored to epoch seed `seedHeight = ((H / quorumEpochInterval) * quorumEpochInterval) - 1` (`quorumEpochInterval = 100` Mainnet, `10` Testnet/Regtest) to form a **Deterministic Quorum BLS Multi-Signature** committee (without interactive Feldman/Pedersen VSS/DKG), intersecting active masternodes at `pindexPrev` with the **`seedHeight - 1`** `evodb` snapshot ordered deterministically by $\text{SHA256D}(\text{Seed}_{\text{seedHeight}} \mathbin{\Vert} \text{collateralOutpoint})$. Quorum verification enforces strict $\lfloor 2N_Q/3 \rfloor + 1$ via `llmq::GetQuorumThreshold(N_Q)` over flat 99-byte O(1) compact BLS12-381 aggregation (`FORMAT_COMPACT_AGG_BLS = 0x02` via `BuildCompactQuorumSignature`, or `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03` during P2PK fallback: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`) under `BLSDomain::LLMQ_BLOCK`.

| Active MNs (`evodb`) | Quorum Size ($N_Q$) | BFT Threshold ($T_Q = \lfloor 2N_Q/3 \rfloor + 1$) | Max Tolerated Byzantine Faults ($f$) | Equivocation Lock State Transitions (`AllowQuorumSignature`) |
| :---: | :---: | :---: | :---: | :--- |
| `< 25` | `5` (`1..4` MN + quota fallback if `<5`) | `4` | `1` | **Initial (`slot = 0`)**: locked to `(blockHash, C*)` for `25s` guard; re-broadcast of same `blockHash` allowed. |
| `25 – 49` | `9` | `7` | `2` | **Higher Slot (`nSlot > prev.nSlot`)**: requires `>= 25s` guard, `>= 15s` settle time, AND `!IsAnyProposalLocked`. |
| `50 – 99` | `11` | `8` | `3` | **Mined / Locked (`in mapBlockIndex` or shares `< 90s`)**: hard switch lock prevents dual certification. |
| `>= 100` | `15` | `11` | `4` | **Unmined Expiry (`>= 90s`)**: share-only lock (`!in mapBlockIndex`) expires via `QUORUM_UNMINED_LOCK_EXPIRY_SECS`, unblocking network. |

### 7.2. Witness Isolation and Slot-Aligned Anti-Equivocation (`AllowQuorumSignature`)

Under `nLlmqWitnessIsolationHeight = 1`, `vQuorumSig` is strictly excluded from `CBlockHeader::GetHash()`, decoupling finality certification from header identity, while `UPGRADE_LLMQ_RECEIPT` (`v2.1.1.0`, `202` Mainnet / `201` Testnet & Regtest) embeds a hash-committed 99B `"KTLQ"` `OP_RETURN` receipt inside `txPayee` (`block.vtx[0]` PoW / `block.vtx[1]` PoS coinstake) verified solely from `H-2` DIP3 state and `H-1` header hash without reading disk `block(H-1)` or RAM signatures. Moreover, `QUORUMSIGSHARE` accepts late `H-1` shares for `chainActive.Tip()`, `BroadcastLateQuorumSigIfNeeded` emits our own missing tip share, `BuildBestPrevBlockQuorumSignature` merges disjoint `0x02` BLS signatures, and `PROPOSEBLOCK` vetoes lag-1 `KTLQ` omission of `>= 5s`-seen signers (`>= 90s` gap stall bypass). To eliminate both dual-block certification and fallback livelock if an unmined certified block stalls before block propagation, `src/llmq.cpp` enforces Algorithm 3 (`ComputeQuorumProposalSlot` & `AllowQuorumSignature`).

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

Simultaneously, equal-work fork convergence (`CBlockIndexWorkComparator` in `src/chain.h`) breaks ties deterministically by comparing `pa->GetBlockHash() < pb->GetBlockHash()` prior to local `nSequenceId` arrival order, ensuring healed partitions converge across all honest peers in `< 1s`.

---

## 8. Quorum Resiliency, Placeholder Protocol, PoSe Fairness, and Formal Security Proofs

### 8.1. Time-Escalated Resiliency, Placeholders & R35-1 Veto Rules

To prevent single-node crashes from halting block production while preserving primary validator rights:
1. **Empty Placeholders & Grace Windows:** Coordinators wait up to `ADAM_SOLUTION_GRACE_WINDOW_MS = 3,000 ms` after reaching $T$ solutions (`LLMQ_SIG_GRACE_WINDOW_MS = 1,000 ms` during LLMQ signing) and emit `std::vector<unsigned char>()` placeholders in `vAdamSolutions[i]` for absent seats, keeping 1:1 positional alignment with `vAdamMiners`. On `VERACK`, peers sync up to `MAX_ADAMSOL_SYNC_PER_PEER = 32` cached tip solutions (`CollectCachedAdamSolutionsForTip`), rebroadcasting every `ADAMSOL_REBROADCAST_INTERVAL_SECS = 60s` during stalls.
2. **Same-Track Standby Handover ($t \ge 60\text{s}$):** At `nBlockTimeDiff >= ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS = 60` (`30s` slots), `ResolveAdamCommitteeForTime` / `ValidateAdamCommitteeForTime` (verified against `pView`) permits silent primary seat $i$ in track $t \in \{\text{MN}, \text{CL}, \text{OpenPoW}\}$ to be substituted strictly by a **same-track** standby validator $k_t$ respecting strict sequential ordering `k_t > prevStandbyIdxInTrack[t]` and `k_t < nReplacedInTrack[t] + nSlot`. Under **R35-1 (`UPGRADE_HARDENING_V4`)**, `qblockprop` LLMQ voters **veto** both: (a) any substitution `vAdamMiners[i] != vExpectedMiners[i]` when a valid primary solution is cached locally at $t \ge 60\text{s}$, and (b) any omission (`vAdamSolutions[i].empty()` at $i$) if a valid primary solution has been cached locally for **`>= 5s`** (`mapAdamSolutionFirstSeen`).
3. **Bounded Threshold Relaxation ($t \ge 120\text{s}$):** Above `ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS = 120`, `GetAdamEffectiveThreshold` steps $T$ down by `1` per `60s` slot, bounded below by `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8` (when active MNs $\ge 8$ or post-bootstrap; `3` only while active MNs $< 8$).
4. **M-4 Proof-of-Service (PoSe) Fairness & Equal-Pay Distribution:** Under Option A Model D (`H >= 200`) and `UPGRADE_LLMQ_RECEIPT` (`202` Mainnet / `201` Testnet & Regtest), Net Reward (`93%`, `15.8100 KRISTA` Period 0) allocates `10%` Passive MN (`1.5810`), `10%` Signer-Only LLMQ 1-block lag via `"KTLQ"` receipt (`1.5810` split across `N_Q`, paying strictly `qsigReceipt.nSignerMask` signers; `0` PoSe penalty on LLMQ non-signing under Option `1A`), `20%` Producer (`3.1620` PoW / `17%` Staker `+ nFees` + `3%` Coordinator PoS), and `60%` Validators divided identically as **`4.00%` (`0.6324 KRISTA`) per solved seat** across $15$ seats (`0` remainder when $15/15$ solve), routing omitted/unsigned shares `50%` Automatic Protocol Burn (`nMoneySupply` deflation) + `50%` Developer Treasury (`+5` PoSe applied to silent displaced primary committee seats & missed primary coordinators; `-5` PoSe recovery via header-committed participation).

### 8.2. Formal Security and Liveness Proofs

**Theorem 3 (Dual-Track Sybil and Quorum Capture Safety).** *Even if $\mathcal{A}$ compromises 100% of Track 1B (`2` Coin-Lock) and Track 2 (`3` Funded PoW-Lock + `2` Zero-Coin Open-Entry) seats, plus registers up to `240` Sybil Zero-Coin keys, $\mathcal{A}$ achieves at most $7$ committee seats whenever verified active Masternodes $\ge 8$ (or $H \ge 50,000$), failing to reach either $T = 8$ or $T_{\min} = 8$ and failing to exceed its bounded $\le 45\%$ Coordinator VRF probability.*

*Proof Sketch.* Compile-time static assertions in `src/adam.h` enforce `ADAM_MODELD_COIN_LOCK_TRACK_QUOTA + ADAM_MODELD_OPEN_POW_TRACK_QUOTA = 2 + 5 = 7 < ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8 <= ADAM_MODELD_MASTERNODE_TRACK_QUOTA = 8`. Since `CheckBlock` treats empty placeholders as invalid (`false`), non-masternode keys contribute at most $7 < 8$ valid puzzle solutions regardless of $t$, strictly necessitating $\ge 1$ Active Masternode co-signature per block; simultaneously, $8$ honest Active Masternodes satisfy $8 \ge T$ even if all $7$ non-MN seats go offline. Zero-Coin keys hold `0` VRF weight while any funded node exists, and `ADAM_FAIR_COORD_V5` enforces $\Pr[C^* \in M] \ge \frac{11 \cdot \text{sumMN} \cdot \text{sumNonMN}}{11 \cdot \text{sumMN} \cdot \text{sumNonMN} + 9 \cdot \text{sumMN} \cdot \text{sumNonMN}} = \frac{11}{20} = 55\%$, capping non-MN Coordinator probability at $\le 45\%$. $\blacksquare$

**Theorem 4 (Rogue-Key Immunity and Cross-Domain Replay Resistance).** *Under co-CDH and SHA-256 collision resistance, no PPT adversary can forge an aggregate `vQuorumSig` via public-key cancellation or cross-apply any BLS12-381 signature across distinct ADAM/PoBLS/DIP3/LLMQ verification sites.*

*Proof Sketch.* Every `evodb` KTDIP3 key and every non-MN `UPGRADE_HARDENING_V4` miner key undergoes mandatory Proof-of-Possession verification (`BLSDomain::PROTX_POP` in `CheckProRegTx`/`CheckProUpRegTx`; `<blsPubKey(48B)><blsPoP(96B)> OP_2DROP` in `CheckRegistrationBlsBinding` plus global cross-owner uniqueness checking `bad-txns-minerreg-dup-bls`), neutralizing algebraic rogue-key attacks [8]. The nine operational `BLSDomain` ciphersuites append disjoint role-specific identifiers to IETF hash-to-curve generators $H_{\mathbb{G}_2}(\cdot; \text{DST}_k)$, separating pairing equations unconditionally across contexts. $\blacksquare$

**Theorem 5 (VRF Seed Non-Grinding, Key Maturity, and Header Non-Malleability).** *A malicious Coordinator cannot manipulate $\text{Seed}_H$, instantaneously rotate keys to bias short-term elections, or mutate block hashes by altering LLMQ signer subsets.*

*Proof Sketch.* Under `KTDIP3` (`ecdsaSig` empty) and V4 pinned keys (`MakeActiveChainPinPredicate`), each `(Coordinator, Seed_{H-2})` admits a mathematically unique deterministic `blsSig` in `blst`, giving zero grinding degrees of freedom over `ComputeNextAdamSeed`. Furthermore, `nProUpRegCooldownBlocks = 100` bounds rotation cadence while `ADAM_VRF_KEY_MATURITY = 100` blocks prevents fresh/rotated keys from dominating `maturedCandidates` / `maturedKeys` for `50` minutes (`100 * 30s`). Finally, excluding `vQuorumSig` from `CBlockHeader::GetHash()` (`nLlmqWitnessIsolationHeight = 1`) renders block hashes, `mapBlockIndex` identities, and `Seed_H` invariant to any valid $\ge T_Q$ subset permutation of quorum signers, while validating block `H`'s hash-committed `"KTLQ"` receipt (`UPGRADE_LLMQ_RECEIPT`) exclusively against `H-2` DIP3 state and `H-1` header hash without reading disk `block(H-1)` keeps lag-1 signer payouts completely immune to `vQuorumSig` witness malleability. $\blacksquare$

**Theorem 6 (Single-Block-per-Parent Mutual Exclusion in Hybrid PoW/PoS).** *No honest or coordinated node holding a Coordinator key $C^*$ signs competing valid PoW and PoS blocks extending identical `(parentHash, C*)`, and no single-signature PoS block enters canonical chain state.*

*Proof Sketch.* Both `ThreadBitcoinMiner` / `TryAssembleCoordinatorBlockAsync` and local/remote `POSCOORDREQ` handlers (`src/miner.cpp`) atomically acquire `ActiveProposalGuard` (`AcquireCoordinatorProposalSlot(parentHash, coordinatorKey)`) prior to issuing `vAdamVRFProof` / `vAdamCoordinatorSig`. Across peers, `CheckBlock` enforces presence and cryptographic validity of **both** `vAdamCoordinatorSig` and `vchBlockSig` on `IsProofOfStake()`, while rejecting `IsCoinStake()` in PoW blocks (`bad-cs-in-pow`) and rejecting `nVersion < 12` (`bad-version`) for $H \ge 200$. $\blacksquare$

**Theorem 7 (Livelock Freedom and Dual-Certification Exclusion Under Unmined Quorum Locks).** *Wait-free progress resumes within `QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90s` if a certified candidate block $B_1$ is never mined/propagated (`!mapBlockIndex.count(H(B_1))`), while guaranteeing that two conflicting blocks $(B_1, B_2)$ at the same height never simultaneously obtain valid threshold certificates while $B_1$ remains visible in `mapBlockIndex`.*

*Proof Sketch.* Assume dishonest coordinator $C_1^*$ collects $\ge T_Q$ shares for $B_1$ at slot $s_1$, then drops $B_1$ without broadcasting the completed block. Honest LLMQ nodes withhold shares for $B_2$ within $25\text{s}$ (`EQUIVOCATION_GUARD`), $15\text{s}$ settle, and while `minCandAge < 90s` (`fAllowShareOnlyLock = true`). Once $90\text{s}$ elapses without $B_1$ entering `mapBlockIndex`, `IsAnyProposalLocked` sets `fAllowShareOnlyLock = false`, unlocking higher slot $s_2 > s_1$ cleanly so fallback PoBLS Coordinator $C_2^*$ certifies $B_2$. Conversely, if $B_1$ **did** propagate to honest quorum members (`mapBlockIndex.count(H(B_1)) > 0`), `IsAnyProposalLocked` returns `true` **permanently** (`!fAllowShareOnlyLock` still locks any candidate in `mapBlockIndex`), preventing $\ge \lceil 2N_Q/3 \rceil$ honest nodes from co-signing conflicting block $B_2$ (quorum intersection $\ge 2\lceil 2N_Q/3 \rceil - N_Q \ge \lfloor N_Q/3 \rfloor + 1 > f$ contains $\ge 1$ honest member holding the lock). $\blacksquare$

**Theorem 8 (Zero Financial Incentive for Validator or Quorum Censorship).** *Under Option A Model D (`H >= 200`) and `UPGRADE_LLMQ_RECEIPT`, omitting a timely valid solution $s_i$ or valid `H-1` quorum signature share yields $\Delta \Pi \le 0$ for the Coordinator, Passive MN, and remaining validators/quorum members.*

*Proof Sketch.* Each omitted committee seat (`4.00%`) or omitted `"KTLQ"` quorum slot (`10% / N_Q`, plus any division remainder when $< N_Q$ sign) forfeits its reward equally between Protocol Burn (`50%`) and Developer Treasury (`50%`), altering neither the Coordinator's `20%` (`3%` PoS), Passive MN's `10%`, nor any peer seat's payout. Locally cached committee solutions older than `5s` (`mapAdamSolutionFirstSeen`) or at $t \ge 60\text{s}$ trigger R35-1 `qblockprop` LLMQ vetoes, and omitting a `>= 5s`-seen `H-1` quorum share (`mapQuorumSigFirstSeen`, $< 90\text{s}$ gap) triggers the `"KTLQ"` anti-omission veto, causing Coordinator timeout and forfeiture of its `20%`/`3%` fee. Hence expected marginal payoff of censorship is strictly $\le 0$. $\blacksquare$

**Theorem 9 (Nothing-at-Stake and Pre-Computation Resistance).** *Constructing an adversarial fork of length $k$ requires $k \cdot T$ valid multi-algorithm solutions plus `15`-bit `HashX11KVS` identity costs (`"POWLKv4"`/`"SYBILV4"` bound to `Hash(challenge || blsPubKey)`), while grinding PoBLS distances before $\text{Seed}_H$ fails except with probability $\le \text{negl}(\lambda)$.*

*Proof Sketch.* Follows from `CheckFormsOfWork` enforcing $\ge T$ verified `vAdamSolutions` even when `block.IsProofOfStake()` (preventing zero-cost PoS fork simulation [5]), `HashX11KVS` registration preimage binding eliminating key-reuse across challenges, and `Seed_H` non-predictability until $(H-1)$ acceptance (Theorem 5). $\blacksquare$

**Theorem 10 (Conditional Bounded-Time Liveness).** *Post-$\text{GST}$ with propagation bound $\Delta < 15\text{s}$, if at most $7$ committee seats suffer omission/crash faults and at least $\lceil 2N_Q/3 \rceil$ LLMQ masternodes remain online and honest, a certified block finalizes in bounded time $t_{\max}$.*

*Proof Sketch.* At $t = 45\text{s}$, PoBLS rotates proposers every $30\text{s}$ across matured validators; at $t = 60\text{s}$, silent seats hand over cleanly to same-track standbys; at $t = 120\text{s}$, relaxation descends at $1\text{ seat}/60\text{s}$ down to $T_{\min} = 8 \le 15 - 7$. Unmined locks expire after $90\text{s}$ (Theorem 7), while honest $\lceil 2N_Q/3 \rceil$ quorum nodes settle within $\Delta < 15\text{s}$ and aggregate `vQuorumSig`, guaranteeing finite block advancement. $\blacksquare$

### 8.3. Integrated Threat-to-Mitigation Matrix (Table 4)

| Attack Vector | Exploited Surface | Enforced Countermeasure (`v2.1.1.0` / `71003`) | Formal Guarantee |
| :--- | :--- | :--- | :--- |
| **Sybil Committee Takeover** | Cheap `0 KRISTA` miner registrations | Dual-Track `8+2+3+2`, $T_{\min}=8 > 7$, `15`-bit `HashX11KVS`, `10`-blk window, `240`-cap | *Theorem 3* |
| **Rogue-Key / Cross-Context Replay** | Linear BLS aggregation & multi-role messages | Mandatory `PROTX_POP` / `OP_2DROP` PoP + `10` disjoint BLS12-381 DSTs + strict DER | *Theorem 4* |
| **VRF Grinding & Hot Key Rotation** | Mutable VRF nonces or fast operator churn | Unique `blst` VRF, `100`-blk VRF maturity, `100`-blk `ProUpReg` cooldown, fork-aware pin | *Theorem 5* |
| **Post-Hash Malleability Split** | Including `vQuorumSig` inside block hash / reading disk witness | Witness Isolation (`nLlmqWitnessIsolationHeight = 1`), compact `0x02`/`0x03`, `"KTLQ"` receipt (`H-2` DIP3 state) | *Theorem 5* |
| **Stalled Unmined Quorum Lock** | Dishonest coord withholding certified block | `AllowQuorumSignature` `25s` guard + `15s` settle + **`90s` unmined-lock expiry** | *Theorem 7* |
| **Validator & Signer Censorship / Free-Riding** | Coordinator omitting peers' PoW or LLMQ shares | Fixed `4.00%`/seat & `10%/N` signer-only `"KTLQ"` (`50/50` burn/treasury), `5s` R35-1/`KTLQ` vetoes | *Theorem 8* |
| **Dual-Branch PoW+PoS Double-Sign** | Single node building PoW and PoS on same parent | `ActiveProposalGuard`, mandatory `vAdamCoordinatorSig` + `vchBlockSig`, `bad-cs-in-pow` | *Theorem 6 & 9* |
| **Leader DDoS / Committee Crash** | Targetable leader or silent committee members | PoBLS XOR fallback (`45s+`), same-track standby handover (`60s+`), relax to `8` (`120s+`) | *Theorem 2 & 10* |

---

## 9. Comparative Positioning, Synchrony Boundaries, and Conclusion

### 9.1. Protocol Comparison Matrix (Table 5)

| Feature | Dash (`DIP3 + ChainLocks`) [3] | Algorand (`BA*`) [2] | Ouroboros Praos [9] | HotStuff [10] | KristaTech (`v2.1.1.0`) |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **Execution Substrate** | PoW Mining + MN LLMQ | Pure PoS Sortition | Pure PoS Epoch VRF | Staked/Perm BFT | Hybrid PoW+PoS + 15-Seat Cooperative Work |
| **Proposer Privacy / Fallback** | Open PoW race (first hash wins) | Cryptographic sortition | Private epoch VRF | Deterministic view leader | VRF Primary + Cache-Free PoBLS XOR Slot Rotation |
| **Open-Entry Mining Guarantee** | Pool-centralized PoW | Stake-gated only | Stake-gated only | Permissioned/Staked | Dedicated `2` Free-Entry + `3` `10`-KRISTA Seats (`20%`) |
| **Header-Witness Isolation** | Separate `clsig` message | Certificate in block | VRF proof in header | Quorum Cert in block | `vQuorumSig` outside `GetHash()`; lag-1 `"KTLQ"` in `txPayee` |
| **Censorship Penalty & Split** | $47.5\%$ MN / $47.5\%$ Miner | Leader fee-only | Epoch stake reward | Application-defined | Equal `4.00%` $\times 15$ & `"KTLQ"` `10%/N` (`50/50` Burn/Treasury) |

### 9.2. Synchrony Boundaries and Engineering Notes

Under partial synchrony, `v2.1.1.0` assumes post-$\text{GST}$ inter-peer gossip completes comfortably inside $\Delta < 15\text{s}$ (`QUORUM_MIN_SLOT_SETTLE_SECS`), reinforced operationally by `3,000 ms` ADAM and `1,000 ms` LLMQ grace windows, `5s` PoBLS fallback boundary tolerance, and late `QUORUMSIGSHARE` tip collection + `BuildBestPrevBlockQuorumSignature` disjoint `0x02` BLS merge before `"KTLQ"` commitment (with `>= 90s` gap bypass on `KTLQ` omission vetoes). Whenever extreme asynchronous partitions temporarily violate $\Delta$, block progression pauses safely beneath `T_min = 8` and BFT supermajority locks until connectivity heals, after which `CBlockIndexWorkComparator` converges equal-work tips sub-second. Header-only validation (`ContextualCheckBlockHeader`) intentionally passes `0` for `nActiveMasternodes` prior to UTXO view binding to avoid false DoS bans during headers-first sync or reorg, deferring strict `GetActiveMasternodePoolCount` enforcement to `CheckFormsOfWork` with the full `CCoinsViewCache`. Note also that in `v2.1.1.0`, previously retired mechanisms (centralized Sporks, voluntary PoB `6x`/PoM `1.25x` multipliers, legacy MN pings, speculative `mapFutureBlocks` queues, and legacy Non-SegWit Taproot) remain cleanly excluded so consensus validation matches this formal model without legacy surface debt.

### 9.3. Conclusion

Through **ADAM** Dual-Track quota isolation ($T = T_{\min} = 8 > 7$ non-masternode seats), **10-domain BLS12-381 key pinning**, stateless **4,080-permutation** coprime hashing chains, ultrametric **PoBLS** proposer fallback, witness-isolated O(1) compact **BFT LLMQs** (`0x02`/`0x03`) with `90s` unmined-lock recovery and hash-committed `"KTLQ"` lag-1 signer-only receipts (`UPGRADE_LLMQ_RECEIPT`), BIP-141/144 SegWit witness segregation, and **Model D** equal-work incentives, KristaTech (`v2.1.1.0`, `PROTOCOL_VERSION = 71003`) establishes a mathematically verifiable balance between open decentralized mining access and Byzantine finality under crash, omission, Sybil, free-riding, and grinding threats.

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

[14] KristaTech Core Developers, "KRISTA Improvement Proposals (`KTIP-0002`, `0003`, `0004`, `0005`, `0006`, `0009`, `0010`, `0014`)," `/doc/ktips/`, 2026.

[15] KristaTech Core Developers, "KristaTech (`v2.1.1.0`, `PROTOCOL_VERSION = 71003`) Consensus & Quorum Implementation (`src/adam.cpp`, `src/llmq.cpp`, `src/crypto/bls.cpp`, `src/evo/deterministicmns.cpp`, `src/masternode-payments.cpp`, `src/miner.cpp`, `src/net_processing.cpp`)," 2026.

[16] KristaTech Core Developers, "KristaTech (`v2.1.1.0`) Formal System Whitepaper," `/doc/Whitepaper_Academic.md`, 2026.
