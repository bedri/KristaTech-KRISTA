# Multi-Proof Consensus Architecture, Alternating Dual Mining, and Multi-Stage Liveness Recovery in KristaTech

**Protocol Target:** KristaTech Core `v2.1.0.0` (`PROTOCOL_VERSION = 71002`, `UPGRADE_SEGWIT = 1`, KTIP-0003, KTIP-0006, KTIP-0010)  
**Implementation Modules:** `src/kernel.cpp`, `src/chain.cpp`, `src/pow.cpp`, `src/miner.cpp`, `src/adam.cpp`, `src/consensus/params.h`, `src/main.cpp`  
**Document Classification:** Formal Hybrid Consensus & Fault-Tolerant Liveness Specification

---

**Abstract**

Pure Proof-of-Stake (PoS) consensus protocols eliminate continuous hash-power expenditure at the expense of classic vulnerabilities—Nothing-at-Stake multi-fork equivocation, stake-modifier grinding, passive wealth centralization, and committee deadlock under correlated validator outages. Conversely, naively binding PoS blocks to external Proof-of-Work (PoW) co-validators introduces new failure modes: integer target overflow under high time-lock multipliers, dual PoW+PoS self-forking on identical parent hashes (`R32-1`), P2P state divergence during initial block download (`SEC-12` / `R34-2`), and irreversible committee stalls when threshold validators drop offline simultaneously (`R31-1`). We formalize the **Multi-Proof Algorithm (MPA)**, **Alternating Dual PoW/PoS Mining**, and **Four-Stage Consensus Liveness Recovery** architecture implemented in KristaTech Core `v2.1.0.0` (`PROTOCOL_VERSION = 71002`, `UPGRADE_SEGWIT = 1`). First, MPA streamlines kernel weighting solely to baseline **Proof-of-Stake (`PoS`, `1.0x`)** and live lock-preserving **Proof-of-Lock (`PoL`, up to `3.0x` linear weight over $L \le 50{,}000$ blocks)** under `UPGRADE_FAIRNESS` (retiring legacy voluntary `PoB 6.0x` and `PoM 1.25x` multipliers in `71001`), guarded by branch-isolated `v2StakeModifier`, height-2280 `256`-bit saturation clamping, `bad-cs-in-pow` isolation, `STAKEABLE_COINS` P2PKH/CLTV coinstake compatibility alongside BIP-141 witness commitment slots (`vout[0].IsEmpty()` + `vout[1]` `0xaa21a9ed`), and targeted `IsValidPoLSelfRenewal` CLTV self-renewal verification. Second, Dual Mining alternates PoW and PoS priority via a `1,500ms` slot-opening window (`ADAM_SLOT_PRIORITY_WINDOW_MS`), couples every PoS block to ADAM cooperative PoW quorums and BLS12-381 `2/3` BFT LLMQ signatures (`0x02`/`0x03`) under unified `24`-block DarkGravityWave v3 (`DGW3`) retargeting, and eliminates local PoW+PoS self-forks through `ActiveProposalGuard`. Third, deterministic `100%` on-chain `KTDIP3` state transitions execute a four-stage escalation ladder across $\Delta t \in \{[0, 45\text{s}), [45\text{s}, 60\text{s}), [60\text{s}, 120\text{s}), [120\text{s}, \infty)\}$ combining Coordinator fallback rotation (`45s`), same-track ranked standby handover (`60s`), and time-relaxed quorum thresholds (`120s`) pinned to a mandatory Masternode floor ($T_{\min} = 8 > 7$ non-MN seats). Across six formal theorems, we prove overflow immunity, custody-preserving non-unlock soundness of live `PoL` renewal, elimination of Nothing-at-Stake and self-forking, bounded deadlock escape with strict track isolation, and sync-safe IBD determinism.

---

## 1. Introduction & Hybrid Consensus Motivation

Decentralized ledger protocols historically bifurcated along two orthogonal axes. Nakamoto Proof-of-Work [1] anchors fork choice to unforgeable physical thermodynamic work, yet single-winner PoW races concentrate rewards into industrial mining pools and delay fast probabilistic finality. Proof-of-Stake derivatives (`PPCoin` [2], `Ouroboros` [3], and `BlackCoin` v3 [4]) replace continuous hashing with deterministic signature-weighted kernel lotteries, cutting steady-state energy consumption but exposing consensus to four compounding hazards:

1. **Nothing-at-Stake Equivocation:** Because evaluating kernel hashes across competing branches costs negligible computation, rational PoS validators face near-zero marginal cost in signing simultaneous fork headers unless cryptographic finality and physical PoW work bind block acceptance.
2. **Stake-Modifier Grinding & Wealth Passivity:** Predictable or mutable kernel entropy allows resourceful attackers to precompute favorable coin-age splits, while `1.0x` flat staking rewards passive liquid keys equally with time-committed participants—even as excessive lockup multipliers risk `256`-bit target wraparound overflows during difficulty computation.
3. **Committee Deadlock (`R31-1`) & Sync Divergence (`SEC-12` / `R34-2`):** Adding an elected BFT or cooperative PoW committee on top of PoS prevents Nothing-at-Stake [5], but creates a fragile liveness coupling: if $\ge 8$ of `15` elected Model D primary validators fail simultaneously (`8`-seat threshold), the chain freezes—and because block height halts, fixed block-count registration expirations (`nRegPeriod`) can never prune the offline nodes. Meanwhile, P2P-replicated committee lists diverge during Initial Block Download (IBD) or minor partitions.
4. **Dual-Engine Self-Forking (`R32-1`) & Unilateral Stake-Mix Attacks:** Validator nodes running concurrent PoW Coordinator and PoS Stake Minter threads on the same machine can unintentionally emit both a PoW block and a PoS block atop the exact same parent hash, splitting honest LLMQ finality signatures and stalling confirmation.

KristaTech Core `v2.1.0.0` (`PROTOCOL_VERSION = 71002`, `UPGRADE_SEGWIT = 1`, integrating `KTIP-0003`, `KTIP-0006`, and `KTIP-0010` [14]) resolves these vulnerabilities coherently across kernel evaluation (`src/kernel.cpp`, `src/chain.cpp`), block scheduling and retargeting (`src/pow.cpp`, `src/miner.cpp`), consensus input checks (`src/main.cpp`), and deterministic on-chain committee escalation (`src/adam.cpp`, `src/consensus/params.h`). Notably, prior to mainnet maturity, `v2.0.0.1` (`71001`, preserved in `71002`) pruned legacy voluntary **Proof of Burn (`PoB 6.0x`, `burncache_v3`)** and **Proof of Masternode (`PoM 1.25x`)** staking multipliers, consolidating all kernel weights cleanly around transparent **PoS (`1.0x`)** and **live self-renewing PoL (`1.0x..3.0x`)** (`STAKEABLE_COINS` keeps canonical P2PKH/CLTV UTXOs while excluding SegWit outputs), reserving Masternode economics for `Model D` quorum and committee tracks and maintaining pure supply deflation through automatic `50%` unclaimed-share burns.

---

## 2. Multi-Proof Staking Kernel, `v2StakeModifier` & Live `PoL` Self-Renewal

### 2.1 Branch-Isolated `v2StakeModifier` and Kernel Target Clamping

Upon activation of `Consensus::UPGRADE_POS` (`200` on Mainnet/Testnet, `251` on Regtest) and `Consensus::UPGRADE_POMBL` (`200` on Mainnet/Testnet, `300` on Regtest), PoS and PoL block candidacy relies on `CStakeKernel` (`src/kernel.cpp`). Under `UPGRADE_HARDENING_V3` (`Height 1`), KristaTech replaces malleable legacy 64-bit stake modifiers with a deterministic 256-bit **`v2StakeModifier`** computed in `CBlockIndex::SetNewStakeModifier(prevoutId)` (`src/chain.cpp:202–222`):

$$M_H = \begin{cases}
\text{SHA256D}\!\left(\text{prevoutId}_0 \parallel \text{SHA256D}(\text{hash}_0 \parallel \text{modifierV1}_0)\right) & \text{if } H = 1 \\
\text{SHA256D}\!\left(\text{prevoutId}_H \parallel M_{H-1}\right) & \text{if } H > 1
\end{cases}$$

Crucially, `SetNewStakeModifier` defers computation cleanly if the parent `pprev` lacks `BLOCK_STAKE_MODIFIER` or carries a null `v2StakeModifier`, and `CheckProofOfStake` fails immediately (`missing-v2-stake-modifier`) if parent modifier entropy is absent, preventing out-of-order header acceptance from poisoning branch entropy. Time Protocol V2 (`UPGRADE_TIME_PROTOCOL_V2`, Block `200` Mainnet/Testnet) quantizes block timestamps onto discrete `15`-second lattice slots (`nTimeSlotLength = 15`, requiring `nTime % 15 == 0` and bounding forward drift to `nTimeSlotLength - 1 = 14s`), restricting each UTXO to one kernel trial per `15s` slot (`min(pindexPrev->MinPastBlockTime() + 15)` through `MaxFutureBlockTime()`).

Given parent index `pindexPrev`, coinstake `vin[0]` UTXO `prevout` of value $A$ (confirmed to at least `nStakeMinDepthV2 = 600` blocks on Mainnet under `UPGRADE_STAKE_MIN_DEPTH_V2`, or `30` on Testnet), and quantized slot time $t_B$, kernel validation executes Algorithm 1:

```
Algorithm 1: MPA Kernel Evaluation & Live PoL Self-Renewal Check
Input : Parent pindexPrev, coinstake vin[0] (outpoint, txFrom, amount A),
        nBits, quantized nTimeTx, spending tx, CoinsView pView
Output: Boolean acceptance (kernel validity + script/PoL renewal soundness)

1.  Resolve coin branch-safely via ResolveCoinOnBranch(prevout, txout, nCoinHeight, pindexPrev, pView)
    (fork-safe & -txindex=0-safe ancestor resolution)
2.  Compute MPA Weight W <- CalculateMPAWeight(prevout, A, nTimeTx, pindexPrev, pView):
      a. ExtractTimelock(txout.scriptPubKey, nLockTime, fIsBlockHeight, &fIsRelative):
         - Allow <= 4 leading <data> OP_DROP prefix pairs
         - Require <locktime> (OP_CHECKLOCKTIMEVERIFY | OP_CHECKSEQUENCEVERIFY) OP_DROP
         - Mandate canonical tail ending exactly at pc == end(): P2PKH or P2PK (33B/65B)
         - Verify CLTV (< 500,000,000 block height) or CSV block height (!(1<<31) && !(1<<22))
      b. if valid block-height lock found then:
           L <- fIsRelative ? max(0, nCoinHeight + nLockTime - nHeight) : max(0, nLockTime - nHeight)
           if L > 0 then
             W <- A + ((__int128(A) * 2 * min(L, 50000)) / 50000)   // PoL: linear 1.0x..3.0x
           else W <- A                                               // Expired lock falls back to 1.0x
      c. else W <- A                                                 // Baseline PoS: 1.0x
3.  Compute M_{H-1} <- (pindexPrev->nHeight > 0) ? pindexPrev->GetStakeModifierV2()
                                                 : SHA256D(hashPrev || modV1Prev)
4.  kernelHash <- SHA256D(M_{H-1} || nTimeBlockFrom || stakeUniqueness || nTimeTx)
5.  bnTarget.SetCompact(nBits); bnWeight <- uint256(W) / 100
6.  if (pindexPrev->nHeight + 1 >= 2280) and (bnWeight > 0) and (bnTarget > ~UINT256_ZERO / bnWeight):
      bnTarget <- ~UINT256_ZERO                                      // Saturation clamping
    else:
      bnTarget <- bnTarget * bnWeight
7.  if kernelHash >= bnTarget then abort("kernel hash check fails")
8.  Check IsValidPoLSelfRenewal(tx, nIn=0, txout, nHeight):
      - Enforce tx.IsCoinStake() && vin.size() == 1 && vout.size() >= 2 && vout[0].IsEmpty()
      - Enforce canonical MatchPoLTimelockScript with 0 < lockTime < 500,000,000
      - Enforce vout[1].scriptPubKey == txout.scriptPubKey AND vout[1].nValue >= txout.nValue
    If true: mask ONLY (SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY | SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS)
    Verify full ECDSA / P2SH / CSV / DERSIG / TAPROOT script signature & BIP68 sequence locks.
```

### 2.2 Formal Kernel Security & Custody Preservation Theorems

**Theorem 1 (`256`-Bit Target Saturation Immunity, Monotonicity, and Slot-Grinding Resistance).** *For all block heights $H \ge 2280$, every valid UTXO value $A > 0$, remaining block-height lock $L \ge 0$, and compact target $\texttt{bnTarget} > 0$:*
1. *(`256`-Bit Saturation Safety)* `CStakeKernel::CheckKernelHash` strictly avoids modular $2^{256}$ overflow wraparound, guaranteeing that block acceptance probability $\Pr[\text{KernelHash} < \text{bnTarget}_{\text{weighted}}]$ is monotonically non-decreasing in $(A, L)$.
2. *(Grinding Resistance)* Because $M_{H-1}$ commits recursively across ancestor `prevoutId` hashes, $t_{\text{from}}$ is anchored to the funding block, and Time Protocol V2 permits at most $1$ candidate timestamp per `15`-second slot up to $+14\text{s}$ drift, an adversary controlling UTXO value $A$ cannot perform continuous timestamp grinding or cross-branch modifier forgery without altering ancestor blocks.

*Proof Sketch.* For claim (1), when $\texttt{bnWeight} = \lfloor W_{\text{PoL}} / 100 \rfloor > 0$, the exact arithmetic product $\texttt{bnTarget} \cdot \texttt{bnWeight}$ would exceed $2^{256} - 1$ iff $\texttt{bnTarget} > \lfloor (2^{256}-1) / \texttt{bnWeight} \rfloor = \texttt{~UINT256\_ZERO} / \texttt{bnWeight}$. At $H \ge 2280$, Algorithm 1 line 6 explicitly tests this condition and saturates $\texttt{bnTarget} \leftarrow 2^{256}-1$ instead of permitting silent C++ `uint256` modular truncation back near $0$. Because $\min(L, 50{,}000)$ increases monotonically with $L$ up to `50,000`, $W_{\text{PoL}}(A, L)$ and clamped target $\min(2^{256}-1, \texttt{bnTarget} \cdot \lfloor W_{\text{PoL}}/100 \rfloor)$ are strictly monotone in both $A$ and $L$ (**1**). For claim (2), changing `vin[0]` (`stakeUniqueness`) modifies both `KernelHash` and $M_H$ for future children only, while `nTimeBlockFrom` is fixed at UTXO confirmation (`nStakeMinDepthV2 = 600` blocks deep), leaving zero tunable bits inside a fixed `15s` slot (**2**). $\blacksquare$

**Theorem 2 (Custody Preservation and Non-Unlock Soundness of Live `PoL` Self-Renewal).** *Under `UPGRADE_FAIRNESS` (`Height 1`) and `UPGRADE_HARDENING_V4` (`bad-cs-in-pow`), a locked `TX_CLTV_TIMELOCK` UTXO with unexpired height $0 < \tau < 500{,}000{,}000$ can stake live without waiting for $\tau$ to mature, yet: (i) zero satoshis of locked principal or coinstake staker yield can escape $\tau$ prior to block height $\tau$; (ii) coinstake stake-splitting attacks are unconditionally rejected; and (iii) no regular non-coinstake transaction or PoW block can abuse the CLTV exemption.*

*Proof Sketch.* On normal transactions, `CheckTxInputs` and `CheckInputs` (`src/main.cpp:1711, 1880, 1931`) receive `fAllowCoinStake = false`; `fAllowCoinStake` is `true` exclusively on `i == 1` inside validated PoS blocks (`block.IsProofOfStake()`), while `CheckBlock` (`src/main.cpp:3831`) rejects any `IsCoinStake()` transaction inside a PoW block with `bad-cs-in-pow` (**iii**). When `i == 1` in a PoS block, `IsValidPoLSelfRenewal` (`src/kernel.cpp:587–601`) gates the removal of `SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY | SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS` strictly on: `tx.vin.size() == 1`, canonical `<lockTime> OP_CLTV OP_DROP <P2PKH|P2PK>` match (`MatchPoLTimelockScript`), `vout[1].scriptPubKey == prevout.scriptPubKey`, and `vout[1].nValue >= prevout.nValue`. Any attempt to split the principal across multiple unlocked outputs, reduce principal below `prevout.nValue`, alter the destination pubkey hash, shorten `lockTime`, or mix extra inputs causes `IsValidPoLSelfRenewal` to return `false`, keeping `SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY` active and failing spend validation until block height reaches $\tau$ (**i, ii**). *(Note: additional Model D payouts in `vout[2..k]` are explicitly subtracted from coinstake newly minted subsidy and validated identically by `IsBlockPayeeValid`.)* $\blacksquare$

**Table 1.** *MPA Staking Tiers, Mathematical Weights, Consensus Flags (`v2.1.0.0` / `PROTOCOL_VERSION = 71002`), and `v2.0.0.1` (`71001`) Deprecations (`src/kernel.cpp`, `src/main.cpp`).*

| Proof Mechanism | Eligibility & Script Requirement | Weight Equation / Cap | `71002` Status & Enforcement | Security Guarantee |
| :--- | :--- | :--- | :--- | :--- |
| **Proof-of-Lock (`PoL`)** | Canonical CLTV (`< 500M`) or BIP-68 block CSV (`<= 4` prefix drops + `P2PKH`/`P2PK` tail) | $A + \left\lfloor \frac{\text{\_\_int128}(A) \cdot 2 \cdot \min(L, 50{,}000)}{50{,}000} \right\rfloor$ (`1.0x..3.0x`) | **Active (`UPGRADE_POMBL`)**; live renewal if `vin==1`, `vout[1]` reproduces lock & `>= value` | Rewards capital commitment without early-unlock or splitting leakage |
| **Proof-of-Stake (`PoS`)** | Mature unlocked UTXOs (`nStakeMinDepthV2 = 600` Mainnet / `30` Testnet) | $W_{\text{PoS}} = A$ (`1.0x`) | **Active (`UPGRADE_POS`)**; `256`-bit saturation clamp at `H >= 2280` | Accessible baseline staking with zero overflow wraparound |
| **Automatic Protocol Burn** | Consensus burn outputs (`nUnclaimedPartSplit / 2` $\to$ `KTburn...`) | `0` personal stake weight | **Active (`Model D`)**; spending rejected via `bad-txns-spend-burn-address` | Pure supply deflation without burn-weight centralization |
| **Voluntary `PoB` (`6.0x`) & `PoM` (`1.25x`)** | Legacy `"KTPOB"` burn records & MN balance bonus | Retired (`burncache_v3` removed) | **Removed in `v2.0.0.1` (`71001`)**; MNs earn via Model D pools instead | Simplifies kernel weighting & eliminates passive MN stake skew |

---

## 3. Alternating Dual PoW/PoS Mining, DGW3 Retargeting & `ActiveProposalGuard`

### 3.1 Alternating Slot Priority, Dual-Bound PoS Blocks, and Retargeting Regimes

Under `UPGRADE_POMBL` + `UPGRADE_MODELD` (`Block 200+`), KristaTech blocks oscillate cleanly between PoW and PoS engines via a local alternating priority discipline (`ADAM_SLOT_PRIORITY_WINDOW_MS = 1500` ms, `src/miner.cpp:426, 3223, 3336, 3669`):
- After a **PoW** parent (`!pindexPrev->IsProofOfStake()`), the **PoS** Stake Minter thread exercises first-mover slot priority during the initial `1,500ms` of each `15`-second Time Protocol V2 slot while the PoW Coordinator thread yields briefly (`GetTimeMillis() - slotOpenedMs < 1500`).
- After a **PoS** parent (`pindexPrev->IsProofOfStake()`), the **PoW** Coordinator thread receives `1,500ms` priority while PoS yields.
- Once `1,500ms` elapses within any slot, **both tracks race freely** to prevent empty-slot latency if the prioritized track fails to assemble a valid kernel or solution quorum.

Critically, a KristaTech PoS block (`Version >= 12`) is **not** a standalone PoS block: every PoS block header and transaction payload binds four distinct cryptographic proofs concurrently: (1) a valid `CheckProofOfStake` kernel and coinstake signature (`vchBlockSig`), (2) an active ADAM committee quorum of solved physical partial PoW proofs (`|vAdamSolutions| >= T_eff`), (3) the elected ADAM Coordinator's signature (`vAdamCoordinatorSig`), and (4) a dynamic `2/3` BFT LLMQ finality signature (`vQuorumSig`, `4-of-5`..`11-of-15`).

Because ADAM cooperative partial PoW puzzles govern **both** PoW and PoS Version `>= 11` blocks identically, `GetNextWorkRequired` (`src/pow.cpp:49–132`) routes **every Version `>= 11` block (`fIsAdam == true`)**—both PoW and PoS—to **DarkGravityWave v3 (`DGW3`)** averaging the trailing `24` blocks (`PastBlocksMin = PastBlocksMax = 24`, target window `24 * 30s = 720s`, adjustment bounded strictly to `[1/3x, 3x]`, i.e., `[240s, 2160s]`, capped by `powLimit = ~UINT256_ZERO >> 20`). Peercoin's exponential moving average retarget (`nTargetTimespan = 1800s`, `bnNew <<= 4` at TimeV2 transition) applies solely to pre-ADAM legacy blocks (`!fIsAdam`).

### 3.2 Same-Parent Dual-Proposal Mutual Exclusion (`ActiveProposalGuard`)

Before `KTIP-0010` (`R32-1`), a validator host operating both a PoW mining coordinator thread and a PoS stake minter thread for the same Coordinator identity `(parentHash, coordKey)` could solve a kernel and assemble a PoW candidate atop the same `parentHash` within milliseconds, broadcasting two valid competing Version `12` blocks (`PoW` + `PoS`) that split LLMQ signatures across forks. `ActiveProposalGuard` (`src/miner.cpp:323, 609–675`) eliminates this self-forking hazard via RAII mutual exclusion across all node threads:

```
Algorithm 2: Mutual-Exclusion Proposal Guard (ActiveProposalGuard)
State: Mutex cs_active_proposal; mapInFlightParentCoord (15s TTL),
       mapProducedParentCoord (PROPOSAL_SLOT_LEASE_SECS = 30s TTL)

1.  Acquire(parentHash, coordKey):
      Lock cs_active_proposal; key <- (parentHash, coordKey); now <- GetTime()
      a. If key in mapProducedParentCoord and (now - ts < 30s) then return false
         (already broadcast/completed a block for this parent & key within lease)
      b. If key in mapInFlightParentCoord and (now - ts < 15s) then return false
         (peer thread actively building PoW or PoS proposal on same parent)
      c. Prune expired entries (60s horizon) and record mapInFlightParentCoord[key] <- now
      d. Set fAcquired <- true; return true
2.  On block broadcast/completion -> MarkBroadcastAttempted():
      Record mapProducedParentCoord[key] <- now (non-Regtest); erase from mapInFlightParentCoord
3.  On early exit / validation abort -> ~ActiveProposalGuard():
      If fAcquired and !fSucceeded: erase key from mapInFlightParentCoord cleanly (lock-safe)
```

**Theorem 3 (Elimination of Nothing-at-Stake and Node-Local Self-Forking).** *Under `UPGRADE_POMBL` and `UPGRADE_MODELD`: (i) forging competing PoS forks requires solving fresh physical X11KVS-permuted ADAM PoW puzzles (`>= T_eff`) plus obtaining a `2/3` BFT LLMQ quorum signature (`4-of-5`..`11-of-15`), where LLMQ enforces non-equivocating slot view-change (`QUORUM_EQUIVOCATION_GUARD_SECS = 25s` and `rejectedBlocks` lock-in); and (ii) no compliant node running concurrent PoW and PoS threads can intentionally originate two conflicting blocks sharing `(parentHash, coordKey)` within the `30s` slot lease.*

*Proof Sketch.* For claim (i), even if a staker discovers a valid `KernelHash < bnTarget` on a side fork, constructing an acceptable Version `12` block header still demands $\ge T_{\text{eff}}$ valid partial PoW solutions anchored to `Seed_H` of that fork's parent (incurring irreversible hashing work) and collecting $\lfloor 2N/3 \rfloor + 1$ BLS signature shares from the active LLMQ quorum, whose `AllowQuorumSignature` state rejects same-slot same-coordinator rival hashes without a `12s` retry and locks in once prior proposals reach quorum or `mapBlockIndex` (**i**). For claim (ii), every PoW and PoS candidate builder enters `ActiveProposalGuard::Acquire` under mutex `cs_active_proposal`; whichever thread succeeds first holds the `15s` in-flight lock and transitions to the `30s` `mapProducedParentCoord` lease via `MarkBroadcastAttempted()`, causing any concurrent local thread targeting `(parentHash, coordKey)` to fail acquisition cleanly (**ii**). $\blacksquare$

**Table 2.** *Dual-Mining Scheduling, Difficulty Retargeting, and Version `12` Validation Rules.*

| Component | Parameter / Mechanism | Exact Constant / Rule | Failure / Enforcement Code |
| :--- | :--- | :--- | :--- |
| **Dual Priority Window** | `ADAM_SLOT_PRIORITY_WINDOW_MS` | `1,500 ms` alternating (`PoW` $\leftrightarrow$ `PoS` on `15s` slots) | Yields locally before timeout; free race after `1.5s` |
| **Retargeting (V11+)** | DarkGravityWave v3 (`DGW3`) | `24` blocks, `720s` window clamped `[1/3x, 3x]`, `powLimit` | Applies uniformly to **both** PoW & PoS ADAM blocks |
| **Block Version** | `UPGRADE_POMBL` enforcement | `nVersion >= 12` (`200` Mainnet/Testnet, `300` Regtest) | `bad-version` (`CheckBlock`) |
| **PoW Coinstake Ban** | `UPGRADE_HARDENING_V4` (`Height 1`) | No `IsCoinStake()` allowed when `!block.IsProofOfStake()` | `bad-cs-in-pow` (`src/main.cpp:3831`) |
| **Self-Fork Guard** | `ActiveProposalGuard` | `15s` in-flight lock + `30s` produced lease per `(parent, key)` | Prevents concurrent PoW + PoS emission on node |

---

## 4. Multi-Stage Consensus Liveness Recovery

### 4.1 Four-Stage Timeout Escalation ($\Delta t = 45\text{s} \rightarrow 60\text{s} \rightarrow 120\text{s}$)

A critical weakness of naive `M`-of-`15` fixed committee designs (`R31-1`) occurs when $\ge 8$ of `15` elected primary validators disappear simultaneously (network partition, datacenter outage, or coordinated griefing): without dynamic recovery, the committee cannot reach threshold $8$, chain height stalls indefinitely, and the `2,880`-block registration window (`nRegPeriod`) never expires because no blocks are forged to advance height.

KristaTech solves this via a strictly deterministic, stateless four-stage liveness state machine parameterized solely by elapsed parent-to-child time $\Delta t = \text{block.nTime} - \text{pindexPrev->GetBlockTime()}$ (`src/consensus/params.h`, `src/adam.cpp`, `KTIP-0010`):

1. **Stage 0 — Normal Primary Window ($\Delta t < 45\text{s}$):** The elected primary Coordinator holds exclusive block proposal rights, `vAdamMiners` must match `vExpectedMiners` identically (`15` seats Model D: `8 MN + 2 Coin-Lock + 3 Funded PoW-Lock + 2 Free Entry`), and `vAdamSolutions` must meet baseline threshold $T_0$ (`8` on Mainnet/Regtest once `nActiveMasternodes >= 8` under Model D + `V4`, `5` early bootstrap when `< 8`, `3` on Testnet).
2. **Stage 1 — Fallback Coordinator Handover ($\Delta t \ge 45\text{s}$):** At `ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45`, Coordinator exclusivity rotates sequentially through PoBLS ticket fallback slots (`GetAdamFallbackCoordinatorForSlot`). Meanwhile, LLMQ nodes enforce slot-aligned view changes with `QUORUM_EQUIVOCATION_GUARD_SECS = 25` and `QUORUM_MIN_SLOT_SETTLE_SECS = 15` (`ComputeQuorumProposalSlot`), displacing silent Coordinators (`+5` PoSe penalty under `M-4`) while tracking rejected hashes in `rejectedBlocks`.
3. **Stage 2 — Ranked Same-Track Standby Handover ($\Delta t \ge 60\text{s}$):** Starting at `ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS = 60` and expanding every `ADAM_COMMITTEE_FALLBACK_SLOT_SECS = 30s`, up to $n_{\text{slot}}(\Delta t)$ non-responding primary seats **per track** may be replaced by candidates from `vStandbyMiners` (`ResolveAdamCommitteeForTime` / `ValidateAdamCommitteeForTime`):
   $$n_{\text{slot}}(\Delta t) = \left\lfloor \frac{\Delta t - 60}{30} \right\rfloor + 1, \qquad \text{trackStandbyIdx} < \text{nReplacedInTrack}[t] + n_{\text{slot}}(\Delta t)$$
   Replacements must obey **strict track preservation** (`MN -> MN`, `Coin-Lock -> Coin-Lock`, `Open PoW -> Open PoW`), strictly increasing rank index within each track (`trackStandbyIdx > prevStandbyIdxInTrack[expectedTrack]`), and carry a valid non-empty solution. Honest primaries remain shielded by `qblockprop` anti-substitution vetoes ($\Delta t \ge 60\text{s}$) and `R35-1` `5s` primary omission vetoes (`mapAdamSolutionFirstSeen >= 5s`), while displaced silent DIP3 MNs accrue `+5` PoSe under `M-4`.
4. **Stage 3 — Time-Relaxed Quorum Threshold ($\Delta t \ge 120\text{s}$):** If total network participation drops so severely that standby replacement still cannot assemble $T_0$ valid solutions, `GetAdamEffectiveThreshold(H, \Delta t, nActiveMasternodes)` (`src/consensus/params.h:178–198`) relaxes the required solution count by `1` every `60` seconds (`ADAM_THRESHOLD_RELAXATION_SLOT_SECS = 60`) starting at $\Delta t = 120\text{s}$:
   $$T_{\text{eff}}(H, \Delta t) = \max\left(\min(T_0, T_{\min}),\; T_0 - \left(\left\lfloor \frac{\Delta t - 120}{60} \right\rfloor + 1\right)\right)$$
   bounded below by floor $T_{\min}$: **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8`** once `UPGRADE_MODELD` is active and (`nActiveMasternodes >= 8` or `H >= 50,000`), **`5`** Pre-Model D post-bootstrap (`> 4` non-MN seats), or **`3`** exclusively during early low-MN bootstrap (`H < 50,000` and `< 8` MNs).

```
Algorithm 3: Consensus Committee Substitution & Threshold Evaluation (ValidateAdamCommitteeForTime)
Input : parent pindexPrev, height H, elapsed Delta_t, block.vAdamMiners,
        block.vAdamSolutions, primary vExpectedMiners, vStandbyMiners, CoinsView pView
Output: Boolean valid block committee & threshold check

1.  Evaluate T_req <- GetAdamEffectiveThreshold(H, Delta_t, GetActiveMasternodePoolCount(H-1, pView))
2.  if Delta_t < 60 then:
      Require block.vAdamMiners == vExpectedMiners (no substitution allowed)
3.  else (Delta_t >= 60):
      n_slot <- floor((Delta_t - 60) / 30) + 1
      Initialize nReplacedInTrack[0..2] <- 0, prevStandbyIdxInTrack[0..2] <- -1
      For each seat i in 0 .. |vExpectedMiners| - 1:
        if block.vAdamMiners[i] == vExpectedMiners[i] then continue (kept primary)
        t_exp <- GetCandidateTrack(vExpectedMiners[i], pView)      // 0:MN, 1:CL, 2:PoW
        t_act <- GetCandidateTrack(block.vAdamMiners[i], pView)
        if t_act != t_exp then return false                         // Track isolation violated
        Locate standbyIdx in vStandbyMiners & compute same-track rank trackStandbyIdx
        if trackStandbyIdx <= prevStandbyIdxInTrack[t_exp] then return false
        if trackStandbyIdx >= nReplacedInTrack[t_exp] + n_slot then return false
        if block.vAdamSolutions[i].empty() then return false        // Empty replacement banned
        prevStandbyIdxInTrack[t_exp] <- trackStandbyIdx; nReplacedInTrack[t_exp]++
4.  Verify >= T_req distinct valid solutions across vAdamSolutions against expected/standby indices.
```

**Theorem 4 (Guaranteed Deadlock Escape and Mandatory Masternode Security Floor).** *Under Algorithm 3:*
1. *(Guaranteed Deadlock Recovery)* *Assuming at least $\max(T_{\min}, 1)$ reachable validators hold active keys across tracks (`>= 8` once `nActiveMasternodes >= 8`), no coalition of offline or partitioned primary validators can halt block progress beyond finite timeout $\Delta t \le 60 + 30(M - 1)$ for standby replacement (or $\Delta t \le 120 + 60(T_0 - T_{\min})$ when relaxing down to $T_{\min}$).*
2. *(Non-Collusion Masternode Floor)* *Once `nActiveMasternodes >= 8` (or `H >= 50,000`) under Model D, `T_{\min} = 8` strictly exceeds the aggregate non-Masternode seat maximum (`2` Coin-Lock + `5` Open PoW = `7` seats); hence **every single accepted Model D block unconditionally contains at least one valid partial PoW signature from a collateralized Active Masternode (`4,200 KRISTA`)** regardless of arbitrary delay $\Delta t \to \infty$.*

*Proof Sketch.* Because `vStandbyMiners` includes all eligible active candidates sorted deterministically per track, every `30s` slot starting at $\Delta t = 60\text{s}$ unlocks one additional same-track standby rank up to pool exhaustion, restoring full $M = 15$ seats within finite elapsed time even if all `15` primary validators crash simultaneously. If the entire network has fewer than $T_0$ online nodes across primary plus standby pools, time relaxation shrinks $T_{\text{eff}}(H, \Delta t)$ down to $T_{\min}$ by $\Delta t = 120 + 60(T_0 - T_{\min})$ (**1**). For claim (2), since `GetAdamTrackQuotas` caps non-Masternode slots under Model D strictly at `2` Coin-Lock + `5` Open PoW (`3` Funded + `2` Free) = `7` seats, and Algorithm 3 forbids changing a seat's track (`t_act == t_exp`), at least $T_{\text{eff}} - 7 \ge 8 - 7 = 1$ solved seats must hold Track `0` (`Active Masternode`) status in every valid block (**2**). *(Symmetric invariant Pre-Model D: `T_{\min} = 5 > 1 CL + 3 PoW = 4` non-MN seats.)* $\blacksquare$

**Theorem 5 (Track-Isolation Invariance and Non-Equivocating Slot View-Change).** *Even under extreme $\Delta t \ge 60\text{s}$ delays across multiple standby rotations, Model D committee track proportions (`8` MN : `2` Coin-Lock : `5` Open PoW) remain strictly invariant on every block, while LLMQ finality prevents split-brain coordinator switching.*

*Proof Sketch.* Algorithm 3 permits replacing `vExpectedMiners[i]` only when `GetCandidateTrack(replacement) == GetCandidateTrack(primary)`, preserving exact `(8, 2, 5)` counts across seats `0..14` on any complete or partially substituted vector. Meanwhile, `AllowQuorumSignature` computes `ComputeQuorumProposalSlot` under `QUORUM_EQUIVOCATION_GUARD_SECS = 25s` and `QUORUM_MIN_SLOT_SETTLE_SECS = 15s`, rejecting duplicate-slot equivocations by the same Coordinator and locking quorum signers away from abandoned branches once threshold shares or `mapBlockIndex` membership form (`rejectedBlocks`). $\blacksquare$

**Table 3.** *Four-Stage Liveness Escalation Timeline under Model D + `UPGRADE_HARDENING_V4`.*

| Stage | Elapsed Time ($\Delta t$) | Active Protocol Rule | Threshold $T_{\text{eff}}$ (Mainnet Model D) | Anti-Abuse / Fairness Safeguard |
| :---: | :---: | :--- | :---: | :--- |
| **0** | `< 45s` | Primary Coordinator exclusive; primary committee immutable | `8`-of-`15` (`5` if `<8` MNs) | `R35-1 5s` primary solution omission veto |
| **1** | `>= 45s` | PoBLS fallback Coordinator rotation (`45s` expiry) | `8`-of-`15` | `25s` equivocation guard, `15s` min slot settle, `+5` PoSe on missed primary Coord |
| **2** | `>= 60s` | Same-track ranked standby substitution (`+1`/track per `30s`) | `8`-of-`15` | Strict same-track & ascending rank; `qblockprop` veto; `+5` PoSe (`M-4`) on silent MNs |
| **3** | `>= 120s` | Time-relaxed quorum (`-1` every `60s`) down to floor $T_{\min}$ | $\max(T_{\min}, 8 - \lfloor\frac{\Delta t-120}{60}\rfloor - 1)$ | Hard floor **`8 > 7`** non-MN seats enforces `>= 1` `4,200 KRISTA` MN always |

---

## 5. Sync-Independent Determinism (`SEC-12`, `C-2`, `R34-2`) & Verification

### 5.1 Sync-Safe Committee Validation Across IBD, Forks, and `-txindex=0`

Prior P2P designs suffered silent consensus drift whenever syncing nodes maintained incomplete `mnodeman` memory tables (`SEC-12`) or checked tip-dependent MN pool thresholds during header-first synchronization (`R34-2`): checking a live wallet/tip MN count while validating historical block headers during IBD could cause newly syncing nodes to assign `Misbehaving(100)` bans to honest peers.

KristaTech `v2.1.0.0` (`PROTOCOL_VERSION = 71002`) eradicates sync drift via four deterministic guarantees:
1. **100% On-Chain `KTDIP3` `evodb` State:** Legacy P2P ping tables (`mnodeman`, `mnpingstate_v3`) were completely retired prior to launch in `71001`. Every quorum (`ElectQuorumMembers`), committee (`SelectAdamNodes`), and payout (`FillBlockPayee`) computes deterministically from committed block-level `evodb` snapshots (`deterministicMNManager->GetListForBlock(pindexPrev)`) and UTXO views.
2. **Pre-Seed Snapshot (`C-2`, `UPGRADE_HARDENING_V3`):** At block height $H$, `BuildDeterministicQuorum` constructs the Deterministic Quorum BLS Multi-Signature committee by intersecting `pindexPrev` DIP3 Masternodes with the immutable snapshot at `seedHeight - 1` (`seedHeight = floor(H / quorumEpochInterval) * quorumEpochInterval - 1`, rotating every block past height `1,400` Mainnet / `1,000` Testnet / `800` Regtest), eliminating last-block quorum grinding.
3. **Header vs. Context Sync Split (`R34-2`):** Header-only pre-checks (`ContextualCheckBlockHeader`) pass `nActiveMasternodes = 0` (`GetAdamThreshold` evaluates structural bounds safely without false peer bans), whereas full block verification (`CheckFormsOfWork` inside `CheckBlock`) resolves exact historical pool cardinality `GetActiveMasternodePoolCount(H - 1, pView)` on the connected branch `pView`.
4. **Fork-Safe UTXO Lookup (`ResolveCoinOnBranch`):** `PoL` weight extraction (`src/kernel.cpp:314`) resolves prevout heights directly along `pindexPrev` + branch `pView`, operating safely even with `-txindex=0` enabled across pruned/non-indexed nodes.

**Theorem 6 (Sync-Independent Reorg Determinism and IBD Ban Immunity).** *For any two synchronized or catching-up full nodes verifying a historical or competing fork branch at height $H$: (i) every committee membership list, LLMQ quorum set, MPA `PoL` weight multiplier $W_{\text{PoL}}$, and relaxed threshold $T_{\text{eff}}(H, \Delta t)$ evaluates identically bit-for-bit regardless of P2P connection topology, `-txindex` configuration, or local uptime; and (ii) no IBD node verifying valid headers out-of-state triggers false `Misbehaving(100)` peer disconnections under `R34-2`.*

*Proof Sketch.* Because `KTDIP3` lists (`evodb`), registration outputs (`GetAdamMinerPool(H - 1, pView)`), `v2StakeModifier` (`src/chain.cpp`), and CLTV/CSV funding heights (`ResolveCoinOnBranch`) depend exclusively on committed chain ancestor state and the block's parent `pView` (zero reliance on wall-clock local P2P arrival times or `-txindex` lookup databases), identical ancestor chains necessarily induce identical committee/quorum/weight outputs across all validators (**i**). In header-only validation paths where UTXO views are unavailable, `ContextualCheckBlockHeader` enforces conservative `nActiveMasternodes = 0` bounds before passing connected UTXO checks to `CheckBlock`, preventing header-stage peer bans (**ii**). $\blacksquare$

### 5.2 Automated Consensus Verification Coverage

All MPA weight paths, CLTV/CSV timelocks, live self-renewal bounds, Version 12 enforcement, and burn-spend blocks are exercised continuously across KristaTech's dual C++ unit and Regtest Python functional suites summarized in Table 4 (`doc/MPA_Consensus.md` §6).

**Table 4.** *Automated Unit and Functional Consensus Test Mapping (`src/test/mpa_tests.cpp`, `test/functional/consensus_pombl.py`).*

| Verification Suite | Scope / Execution Layer | Verified Consensus Behaviors | Target Threat Mitigated |
| :--- | :--- | :--- | :--- |
| **`mpa_tests` (C++ Unit)** | `src/test/mpa_tests.cpp` (`test_kristatech`) | Baseline `PoS` (`1.0x`), CLTV & BIP-68 CSV `PoL` weighting (`1.0x..3.0x`), canonical script parsing, live `IsValidPoLSelfRenewal` constraints, compact O(1) `0x02`/`0x03` BLS quorums | Stake-splitting, early-unlock abuse, rounding & overflow drift, `vQuorumSig` bloat |
| **`consensus_pombl.py`** | `test/functional/consensus_pombl.py` (Regtest) | Pre/post `UPGRADE_POMBL` height (`300`), `bad-version` rejection for Version `< 12`, Version `12` acceptance, burn creation & `bad-txns-spend-burn-address` rejection | Legacy version downgrade & unspendable burn-output UTXO replay |

---

## 6. Design Trade-Offs, Future Research, and Conclusion

**Design Trade-Offs.** Three transparent engineering trade-offs govern MPA and multi-stage liveness in KristaTech `v2.1.0.0`:
1. **Fixed `15s` Dual Priority Window vs. Network RTT:** A `1,500ms` alternating slot window eliminates chronic PoW-vs.-PoS starvation assuming compact-block propagation lags `< 1.5s` (accelerated by BIP-152 v2 `wtxid` compact blocks since `71002`); under severe WAN partitions (> 1.5s latency), both engines simply fall back to concurrent open slot competition after `1.5s` without losing liveness.
2. **Threshold Relaxation Down to Floor `T_{\min} = 8` (`\Delta t \ge 120s`):** Relaxing solutions down from `15` seats preserves `100%` of the non-MN isolation bound (`8 > 7` forces `>= 1` `4,200 KRISTA` Masternode), deliberately prioritizing unbroken chain liveness during mass ISP outages while relying on mandatory `2/3` BFT LLMQ BLS finality (`4-of-5`..`11-of-15`) to preserve Byzantine fork safety.
3. **Pruning Voluntary `PoB` & `PoM` Staking:** Retiring `PoB 6.0x` and `PoM 1.25x` reduced kernel code complexity and closed disproportionate burn-whale compounding, accepting lower total burn velocity solely from Model D unclaimed `50%` automatic burns rather than discretionary staking burns.

**Conclusion.** By fusing pure **PoS (`1.0x`)** and custody-preserving **live self-renewing PoL (`1.0x..3.0x`)** with alternating Dual Mining, unified `DGW3` difficulty retargeting, `ActiveProposalGuard` local mutual exclusion, `100%` on-chain `KTDIP3` determinism, compact O(1) `0x02` BLS quorums, BIP-141/144 SegWit witness segregation, and a strictly ordered `45s / 60s / 120s` four-stage liveness state machine, KristaTech `v2.1.0.0` simultaneously defeats Nothing-at-Stake equivocation, target-wraparound exploits, local self-forking, IBD ban storms, and correlated validator committee deadlocks—while strictly preserving an unconditional collateralized Masternode security floor in every confirmed block.

---

## References

[1] S. Nakamoto, "Bitcoin: A Peer-to-Peer Electronic Cash System," Whitepaper, 2008.  
[2] S. King and S. Nadal, "PPCoin: Peer-to-Peer Crypto-Currency with Proof-of-Stake," 2012.  
[3] A. Kiayias, A. Russell, B. David, and R. Oliynykov, "Ouroboros: A Provably Secure Proof-of-Stake Blockchain Protocol," *Proc. CRYPTO*, LNCS vol. 10401, pp. 357–388, 2017.  
[4] P. Vasin, "BlackCoin's Proof-of-Stake Protocol v2/v3," BlackCoin Technical Note, 2014.  
[5] I. Bentov, C. Lee, A. Mizrahi, and M. Rosenfeld, "Proof of Activity: Extending Bitcoin's Proof of Work via Proof of Stake," *ACM SIGMETRICS Performance Evaluation Review*, vol. 42, no. 3, pp. 34–37, 2014.  
[6] V. Buterin and V. Griffith, "Casper the Friendly Finality Gadget," arXiv:1710.09437, 2017.  
[7] M. Castro and B. Liskov, "Practical Byzantine Fault Tolerance and Proactive Recovery," *ACM Transactions on Computer Systems*, vol. 20, no. 4, pp. 398–461, 2002.  
[8] P. Todd, "BIP-65: OP_CHECKLOCKTIMEVERIFY," *Bitcoin Improvement Proposals*, 2014.  
[9] BtcDrak, M. Friedenbach, and E. Lombrozo, "BIP-68 / BIP-112: Relative lock-time using consensus-enforced sequence numbers & CHECKSEQUENCEVERIFY," *Bitcoin Improvement Proposals*, 2015.  
[10] D. Boneh, B. Lynn, and H. Shacham, "Short Signatures from the Weil Pairing," *Journal of Cryptology*, vol. 17, no. 4, pp. 297–319, 2004.  
[11] E. Duffield, "Dark Gravity Wave (DGW v3) Difficulty Retargeting Algorithm," Dash Technical Documentation, 2014.  
[12] S. Bagaria, S. Kannan, D. Tse, G. Fanti, and P. Viswanath, "Deconstructing the Blockchain to Approach Physical Limits," *Proc. ACM CCS*, pp. 1310–1327, 2019.  
[13] KristaTech Core Contributors, *KTIP-0003: PoMPA Weight & Dual Mining*, *KTIP-0006: Model D Network Upgrade*, and *KTIP-0010: On-Chain Masternode Activity, Standby Handover & Time-Relaxed Quorums*, 2026.  
[14] KristaTech Core Contributors, *MPA Consensus Specification (`doc/MPA_Consensus.md`)* and `src/{kernel,chain,pow,miner,adam,main}.cpp` (`v2.1.0.0`, `PROTOCOL_VERSION = 71002`), 2026.
