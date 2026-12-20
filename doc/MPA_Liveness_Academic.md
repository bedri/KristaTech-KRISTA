# Multi-Proof Consensus Architecture, 3-Tier Role-Separated Dual Mining, and Multi-Stage Liveness Recovery in KristaTech

**Protocol Target:** KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, consolidated 3-epoch `UpgradeIndex`: `BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`; KTIP-0003, KTIP-0006, KTIP-0010, KTIP-0013, KTIP-0014, KTIP-0015, KTIP-0016)  
**Implementation Modules:** `src/kernel.cpp`, `src/chain.cpp`, `src/pow.cpp`, `src/miner.cpp`, `src/miner_proposal_guard.h`, `src/adam/adam_election.cpp`, `src/adam/adam_registration.cpp`, `src/validation_adam.cpp`, `src/llmq.cpp`, `src/evo/deterministicmns.cpp`, `src/evo/rewardledger.cpp`, `src/masternode-payments.cpp`, `src/consensus/params.h`, `src/consensus/upgrades.cpp`, `src/consensus/adam_state_machine.h`, `src/consensus/tx_verify.cpp`, `src/main.cpp`, `src/net_processing.cpp`  
**Document Classification:** Formal Hybrid Consensus, Role-Separated Economics & Fault-Tolerant Liveness Specification

---

**Abstract**

Pure Proof-of-Stake (PoS) consensus protocols eliminate continuous hash-power expenditure at the expense of classic vulnerabilities—Nothing-at-Stake multi-fork equivocation, stake-modifier grinding, passive wealth centralization, and committee deadlock under correlated validator outages. Conversely, naively binding PoS blocks to external Proof-of-Work (PoW) co-validators introduces new failure modes: integer target overflow under high time-lock multipliers, dual PoW+PoS self-forking on identical parent hashes (`R32-1`), P2P state divergence during initial block download (`SEC-12` / `R34-2`), overlapping validator/miner incentives, UTXO set bloat from micro-payouts, and irreversible committee stalls when threshold validators drop offline simultaneously (`R31-1`). We formalize the **Multi-Proof Algorithm (MPA)**, **KTIP-0016 Strict 3-Tier Role-Separated Alternating Dual Mining**, **KTIP-0015 Deferred Ledger Settlement**, and **Multi-Stage Consensus Liveness Recovery (including Stage 4 Emergency Liveness & Quorum Resilience)** architecture implemented in KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, preserving genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` with zero chain reset). First, the consensus upgrade state machine is consolidated down to **three canonical epochs**—`BASE_NETWORK` (`0`), `UPGRADE_MODELD` (`200`), and `UPGRADE_TESTDUMMY` (`-1`)—absorbing all permanent Block-1 rules (SegWit/Taproot, zero-UTXO `OP_RETURN <"KTBRN">` hygiene, adaptive `HashX11KVS` registration PoW, `KTDIP3` `v3` Masternodes + `KTIP-0013` trustless shared collateral `OP_CTV`/`MuSig2`/`shmnoffer`/`shmnjoin`/`shmnocancel`, and `rewarddb` with `'U'` undo auto-unwind) and unified Block-200 hybrid transition rules. Second, MPA streamlines kernel weighting solely to baseline **Proof-of-Stake (`PoS`, `1.0x`)** and live lock-preserving **Proof-of-Lock (`PoL`, up to `3.0x` linear weight over $L \le 50{,}000$ blocks)**, guarded by branch-isolated `v2StakeModifier`, height-2280 `256`-bit saturation clamping, `bad-cs-in-pow` isolation, `STAKEABLE_COINS` P2PKH/CLTV coinstake compatibility alongside BIP-141 witness commitments, and targeted `IsValidPoLSelfRenewal` CLTV self-renewal verification (`#602+` Mainnet PoS activation from Block 2 first coinbase, `STAKE_SCAN_BATCH_SIZE = 256`, `MAX_BEST_STAKE_CANDIDATES = 4`, `IsBetterPoSKernelScore`). Third, **KTIP-0016** enforces strict 3-tier role separation (`0 -> 250 -> 4,200 KRISTA`) across a **`45 / 35 / 20` Model D net reward split** (`93%` net pool after `7%` stateless `240`-block epoch Base Treasury): `4,200 KRISTA` Masternodes are strictly excluded from the ADAM miner committee (`SelectAdamNodes`, with inactive/PoSe-banned MN owner keys also excluded in `GetAdamMinerPoolSnapshot` at `nAdamQuorumResilienceHeight = 16600` Mainnet / `1` TN-RT), performing exclusively dynamic `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQ finality (`floor(2N/3)+1`: `4-of-5`..`11-of-15`, mid-epoch turnover top-up at `16600+` Mainnet / `1+` TN-RT when snapshot survivors `< 5`, lag-1 `"KTLQ"` receipts at `202+` Mainnet / `201+` TN-RT, `35%` signer-only steady state for $M \ge 25$ or $35\% \cdot \max(1, M)/25$ early-MN ramp-in shifting unused fraction 1:1 to ADAM), Passive MN payouts (`10%`), and PoBLS Coordination (`Primary` + `45s` MN fallback, `3%` PoS Coordinator share), while the `10`-seat ADAM miner committee (`35%`) comprises `5` Coin-Lock seats (`250 KRISTA` CLTV, `17.5%`) and `5` permissionless Free Entry seats (`0 KRISTA` adaptive `HashX11KVS`, `17.5%`) with bidirectional spillover and retirement of `10 KRISTA` PoW-Lock (`bad-txns-powlock-deprecated`), settled off-UTXO via KTIP-0015 `rewarddb` (`4.20 KRISTA` Period 0 threshold). Fourth, deterministic `100%` on-chain state transitions execute a five-window escalation ladder across $\Delta t \in \{[0, 45\text{s}), [45\text{s}, 60\text{s}), [60\text{s}, 120\text{s}), [120\text{s}, 300\text{s}), [300\text{s}, \infty)\}$ combining `2,500ms` Dual Mining slot alternation (`ADAM_SLOT_PRIORITY_WINDOW_MS`) with Unified Coordinator PoS Auction (`ThreadPoSCoordAuction`, `800ms`), `ActiveProposalGuard` mutual exclusion, PoBLS MN Coordinator rotation (`45s`), 2-track ranked standby miner handover (`60s`), time-relaxed ADAM thresholds (`120s`, $T_0 = 5 \to T_{\min} = 3$), **Stage 4 Emergency Liveness** (`nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` TN-RT, `EMERGENCY_LIVENESS_TIMEOUT_SECS = 300`: `300s -> 2`, `360s -> 1`, `420s+ -> 0` with `< 3` down to `0` non-MN miners permitted whenever an active MN Coordinator exists) decoupled from mandatory BFT LLMQ finality, and asymmetric PoSe scoring (`-5` `"KTLQ"`/active Coordinator, `+5` missed primary Coordinator, `0` LLMQ non-signer). Across six formal theorems, we prove overflow immunity, custody-preserving non-unlock soundness of live `PoL` renewal, elimination of Nothing-at-Stake and local self-forking, bounded deadlock escape under mandatory BFT finality, 2-track isolation invariance, and sync-safe IBD determinism.

---

## 1. Introduction & Hybrid Consensus Motivation

Decentralized ledger protocols historically bifurcated along two orthogonal axes. Nakamoto Proof-of-Work [1] anchors fork choice to unforgeable physical thermodynamic work, yet single-winner PoW races concentrate rewards into industrial mining pools and delay fast probabilistic finality. Proof-of-Stake derivatives (`PPCoin` [2], `Ouroboros` [3], and `BlackCoin` v3 [4]) replace continuous hashing with deterministic signature-weighted kernel lotteries, cutting steady-state energy consumption but exposing consensus to four compounding hazards:

1. **Nothing-at-Stake Equivocation:** Because evaluating kernel hashes across competing branches costs negligible computation, rational PoS validators face near-zero marginal cost in signing simultaneous fork headers unless cryptographic BFT finality and physical PoW work bind block acceptance.
2. **Stake-Modifier Grinding & Wealth Passivity:** Predictable or mutable kernel entropy allows resourceful attackers to precompute favorable coin-age splits, while `1.0x` flat staking rewards passive liquid keys equally with time-committed participants—even as excessive lockup multipliers risk `256`-bit target wraparound overflows during difficulty computation.
3. **Committee Deadlock (`R31-1`) & Sync Divergence (`SEC-12` / `R34-2`):** Adding an elected BFT or cooperative PoW committee on top of PoS prevents Nothing-at-Stake [5], but creates a fragile liveness coupling: if $\ge 6$ of `10` elected Model D ADAM miners fail simultaneously (breaching baseline `5`-of-`10` puzzle threshold $T_0 = 5$) or if primary Coordinators fail under static leadership, block production freezes—and because block height halts, fixed block-count registration expirations (`240` blocks for Free Entry / `nRegPeriod`) can never prune offline nodes. Meanwhile, P2P-replicated committee lists diverge during Initial Block Download (IBD) or minor partitions, and per-block micro-payouts bloat the UTXO set.
4. **Dual-Engine Self-Forking (`R32-1`) & Role Overlap:** Validator nodes running concurrent PoW Coordinator and PoS Stake Minter threads on the same machine can unintentionally emit both a PoW block and a PoS block atop the exact same parent hash, splitting honest LLMQ finality signatures across forks; simultaneously, letting Masternodes occupy both BFT signing quorums and cooperative mining seats muddies security roles and fragments miner onboarding.

KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, integrating `KTIP-0003`, `KTIP-0006`, `KTIP-0010`, `KTIP-0013`, `KTIP-0014`, `KTIP-0015`, and `KTIP-0016` [13, 14, 15]) resolves these hazards coherently across kernel evaluation (`src/kernel.cpp`, `src/chain.cpp`), block scheduling and retargeting (`src/pow.cpp`, `src/miner.cpp`, `src/miner_proposal_guard.h`), consensus input/block checks (`src/main.cpp`, `src/consensus/tx_verify.cpp`, `src/validation_adam.cpp`), deterministic on-chain committee/LLMQ escalation (`src/adam/`, `src/llmq.cpp`, `src/consensus/adam_state_machine.h`), and accrued reward settlement (`src/evo/rewardledger.cpp`, `src/masternode-payments.cpp`). Historically, prior to launch, `v2.0.0.1` (`71001`) pruned legacy voluntary **Proof of Burn (`PoB 6.0x`, `burncache_v3`)** and **Proof of Masternode (`PoM 1.25x`)** staking multipliers, and `v2.3.1.0` (`71009`, `KTIP-0016`) retired **`10 KRISTA` Funded `PoW-Lock`** (`bad-txns-powlock-deprecated`) while consolidating the entire consensus state machine and `0 -> 250 -> 4,200 KRISTA` participation ladder—extended in `v2.4.0.0`–`v2.6.0.0` with KTIP-0013 trustless shared masternodes (`shmnoffer`/`shmnjoin`/`shmnocancel`), Stage 4 Emergency Liveness (`12165+` Mainnet / `1+` TN-RT), mid-epoch LLMQ quorum resilience & inactive MN exclusion (`16600+` Mainnet / `1+` TN-RT), `M < 25` LLMQ ramp-in, Best-Kernel PoS scanning, and Unified Coordinator PoS Auction—with **zero chain reset** (genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` remain strictly unchanged).

### 1.1 Consolidated 3-Epoch `UpgradeIndex` State Machine & 3-Tier Role Separation (`v2.6.0.0`)

To eliminate combinatorial upgrade branching across consensus, P2P, RPC, and wallet code, `v2.6.0.0` maintains `Consensus::UpgradeIndex` (`src/consensus/params.h`, `src/consensus/upgrades.cpp`) at **3 canonical entries**:

$$\mathcal{U}_{\text{v2.6.0.0}} = \big\{ (\texttt{BASE\_NETWORK},\, 0),\; (\texttt{UPGRADE\_MODELD},\, 200),\; (\texttt{UPGRADE\_TESTDUMMY},\, -1) \big\}$$

**Table 1.** *Consolidated `Consensus::UpgradeIndex` Epochs (`src/consensus/params.h`, `src/consensus/upgrades.cpp`, `src/chainparams.cpp`).*

| `UpgradeIndex` Enum | Canonical Name | Activation Height (Mainnet / Testnet / Regtest) | Consensus Scope & Absorbed Rules |
| :--- | :--- | :--- | :--- |
| **`BASE_NETWORK`** | `"Base"` | `ALWAYS_ACTIVE = 0` (Block-1 rules at $H \ge 1$) | Base network (`nVersion >= 3` at $H \ge 1$), SegWit/Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` compact blocks), UTXO Hygiene (`OP_RETURN <"KTBRN">` zero-UTXO burn, `240`-block epoch base treasury on Mainnet), Adaptive Registration PoW (`HashX11KVS`, `15–19` bit Mainnet / `12–16` Testnet / `8–12` Regtest, `20`-block challenge freshness, `240`-block lease, cap 150), `KTDIP3` Deterministic Masternodes (`protx`, `v3` `1..5` payees, BLS12-381), `KTIP-0013` Trustless Shared Masternodes (`OP_CTV`, `MuSig2`, Instant Coop Exit, `shmnoffer` `71011` / `shmnjoin` & `shmnocancel` `71013`), `v2StakeModifier`, `bad-cs-in-pow`, live `PoL` self-renewal (`CheckTxInputs`), and KTIP-0015 `rewarddb` (`nHeight >= 1`, `'U'` undo auto-unwind) |
| **`UPGRADE_MODELD`** | `"ModelD"` | `200` / `200` / `200` (Lag-1 `"KTLQ"` at `202+` MN / `201+` TN-RT) | Unified Block-200 Hybrid Transition Epoch (`nVersion == 12`): MPA `PoS`/`PoL`, `BIP65` CLTV, Time Protocol v2 (`15s` slots), P2PKH block signatures, Stake Min Depth v2 (`600` confs Mainnet -> PoS live at `#602+` from Block 2 first coinbase; `30` Testnet; `2` Regtest), Best-Kernel PoS + `ThreadPoSCoordAuction` (`800ms`, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2,500ms`), `10`-seat ADAM/PoMBL cooperative mining, PoBLS coordinator handover, KTIP-0016 Model D (`45/35/20`) economics (`nAdamQuorumEnforcementHeight = 200` Mainnet; `nTreasuryGovernanceStartHeight = 200` Mainnet/Testnet, `100` Regtest), plus height-gated **Stage 4 Emergency Liveness** (`nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` TN-RT) and **Quorum Resilience** (`nAdamQuorumResilienceHeight = 16600` Mainnet / `1` TN-RT). Lag-1 `"KTLQ"` LLMQ quorum receipts activate at `202+` Mainnet (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`) / `201+` TN-RT (`IsModelDActive(nHeight - 1)`) |
| **`UPGRADE_TESTDUMMY`** | `"Test_dummy"` | `NO_ACTIVATION_HEIGHT = -1` | Standard test/upgrade harness placeholder |

> **Historical Evolution Note:** Prior releases maintained `15` (and earlier `22`) separate `UpgradeIndex` flags (`UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, and `UPGRADE_POMBL`). In `v2.3.1.0`, all of these were retired as `UpgradeIndex` enum entries and permanently unified into `BASE_NETWORK` (Block `1+`) and `UPGRADE_MODELD` (Block `200+`) with identical Mainnet/Testnet semantics.

Concurrently, **KTIP-0016** partitions active network participants into **three non-overlapping economic tiers (`0 -> 250 -> 4,200 KRISTA`)**:
1. **Masternodes (`4,200 KRISTA`, `KTDIP3`):** Strictly excluded from the ADAM miner committee (`SelectAdamNodes` strips `masternodeKeys` from `minerPool`). MNs perform exclusively dynamic `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQ signing (`35%` net pool signer-only steady state for $M \ge 25$, or $35\% \cdot \max(1, M)/25$ during `M < 25` ramp-in), Passive MN selection (`10%` net pool), and PoBLS Coordinator sequencing (`3%` PoS Coordinator share).
2. **Coin-Lock Miners (`250 KRISTA` CLTV, `100+` conf inputs, max `1` tx/block, `1` output/tx):** Dedicated `5`-seat track (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`, `17.5%` net pool) in the `10`-seat ADAM cooperative miner committee.
3. **Free Entry Miners (`0 KRISTA`, adaptive `HashX11KVS` PoW, cap 150, always open):** Permanent permissionless `5`-seat track (`ADAM_MODELD_FREE_TRACK_QUOTA = 5`, `17.5%` net pool) in the `10`-seat ADAM cooperative miner committee, with bidirectional spillover between Coin-Lock and Free Entry up to `10` seats (`ADAM_MODELD_MINERS_COUNT = 10`).

---

## 2. Multi-Proof Staking Kernel, `v2StakeModifier` & Live `PoL` Self-Renewal

### 2.1 Branch-Isolated `v2StakeModifier` and Kernel Target Clamping

Upon activation of `Consensus::UPGRADE_MODELD` (`200` on Mainnet, Testnet, and Regtest, with PoS live on Mainnet at `#602+` once UTXOs from Block 2 first coinbase satisfy `nStakeMinDepthV2 = 600`), PoS and PoL block candidacy relies on `CStakeKernel` (`src/kernel.cpp`). Permanently active from Block `1` under `BASE_NETWORK` (historically introduced under former `UPGRADE_HARDENING_V3`), KristaTech replaces malleable legacy 64-bit stake modifiers with a deterministic 256-bit **`v2StakeModifier`** computed in `CBlockIndex::SetNewStakeModifier(prevoutId)` (`src/chain.cpp`):

$$M_H = \begin{cases}
\text{SHA256D}\!\left(\text{prevoutId}_0 \parallel \text{SHA256D}(\text{hash}_0 \parallel \text{modifierV1}_0)\right) & \text{if } H = 1 \\
\text{SHA256D}\!\left(\text{prevoutId}_H \parallel M_{H-1}\right) & \text{if } H > 1
\end{cases}$$

Crucially, `SetNewStakeModifier` defers computation cleanly if the parent `pprev` lacks `BLOCK_STAKE_MODIFIER` or carries a null `v2StakeModifier`, and `CheckProofOfStake` fails immediately (`missing-v2-stake-modifier`) if parent modifier entropy is absent, preventing out-of-order header acceptance from poisoning branch entropy. Time Protocol v2 (unified into `UPGRADE_MODELD`, Block `200` on Mainnet, Testnet, and Regtest) quantizes block timestamps onto discrete `15`-second lattice slots (`nTimeSlotLength = 15`, requiring `nTime % 15 == 0` and bounding forward drift to `nTimeSlotLength - 1 = 14s`), restricting each UTXO to one kernel trial per `15s` slot (`min(pindexPrev->MinPastBlockTime() + 15)` through `MaxFutureBlockTime()`).

Given parent index `pindexPrev`, coinstake `vin[0]` UTXO `prevout` of value $A$ (confirmed to at least `nStakeMinDepthV2 = 600` blocks on Mainnet under `UPGRADE_MODELD`, `30` on Testnet, or `2` on Regtest), and quantized slot time $t_B$, kernel validation executes Algorithm 1:

```
Algorithm 1: MPA Kernel Evaluation & Live PoL Self-Renewal Check
Input : Parent pindexPrev, coinstake vin[0] (outpoint, txFrom, amount A),
        nBits, quantized nTimeTx, spending tx, CoinsView pView
Output: Boolean acceptance (kernel validity + script/PoL renewal soundness)

1.  Resolve coin branch-safely via ResolveCoinOnBranch(prevout, txout, nCoinHeight, pindexPrev, pView)
    (fork-safe & -txindex=0-safe ancestor resolution)
2.  Compute MPA Weight W <- CalculateMPAWeight(prevout, A, nTimeTx, pindexPrev, pView):
      a. If !NetworkUpgradeActive(nHeight, UPGRADE_MODELD) then W <- A (baseline 1.0x)
      b. Else ExtractTimelock(txout.scriptPubKey, nLockTime, fIsBlockHeight, &fIsRelative):
         - Allow <= 4 leading <data> OP_DROP prefix pairs
         - Require <locktime> (OP_CHECKLOCKTIMEVERIFY | OP_CHECKSEQUENCEVERIFY) OP_DROP
         - Mandate canonical tail ending exactly at pc == end(): P2PKH or P2PK (33B/65B)
         - Verify CLTV (< 500,000,000 block height) or CSV block height (!(1<<31) && !(1<<22))
      c. if valid block-height lock found then:
           L <- fIsRelative ? max(0, nCoinHeight + nLockTime - nHeight) : max(0, nLockTime - nHeight)
           if L > 0 then
             W <- A + ((__int128(A) * 2 * min(L, 50000)) / 50000)   // PoL: linear 1.0x..3.0x
           else W <- A                                               // Expired lock falls back to 1.0x
      d. else W <- A                                                 // Baseline PoS: 1.0x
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
      - Enforce tx.IsCoinStake() && nIn == 0 && vin.size() == 1 && vout.size() >= 2 && vout[0].IsEmpty()
      - Enforce canonical MatchPoLTimelockScript with 0 < lockTime < 500,000,000
      - Enforce vout[1].scriptPubKey == txout.scriptPubKey AND vout[1].nValue >= txout.nValue
    If true: mask ONLY (SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY | SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS)
    Verify full ECDSA / P2SH / CSV / DERSIG / TAPROOT script signature & BIP68 sequence locks.
```

### 2.2 Formal Kernel Security & Custody Preservation Theorems

**Theorem 1 (`256`-Bit Target Saturation Immunity, Monotonicity, and Slot-Grinding Resistance).** *For all block heights $H \ge 2280$, every valid UTXO value $A > 0$, remaining block-height lock $L \ge 0$, and compact target $\texttt{bnTarget} > 0$:*
1. *(`256`-Bit Saturation Safety)* `CStakeKernel::CheckKernelHash` strictly avoids modular $2^{256}$ overflow wraparound, guaranteeing that block acceptance probability $\Pr[\text{KernelHash} < \text{bnTarget}_{\text{weighted}}]$ is monotonically non-decreasing in $(A, L)$.
2. *(Grinding Resistance)* Because $M_{H-1}$ commits recursively across ancestor `prevoutId` hashes, $t_{\text{from}}$ is anchored to the funding block, and Time Protocol v2 (`UPGRADE_MODELD`) permits at most $1$ candidate timestamp per `15`-second slot up to $+14\text{s}$ drift, an adversary controlling UTXO value $A$ cannot perform continuous timestamp grinding or cross-branch modifier forgery without altering ancestor blocks.

*Proof Sketch.* For claim (1), when $\texttt{bnWeight} = \lfloor W_{\text{PoL}} / 100 \rfloor > 0$, the exact arithmetic product $\texttt{bnTarget} \cdot \texttt{bnWeight}$ would exceed $2^{256} - 1$ iff $\texttt{bnTarget} > \lfloor (2^{256}-1) / \texttt{bnWeight} \rfloor = \texttt{~UINT256\_ZERO} / \texttt{bnWeight}$. At $H \ge 2280$, Algorithm 1 line 6 (`src/kernel.cpp` `CStakeKernel::CheckKernelHash`) explicitly tests this condition and saturates $\texttt{bnTarget} \leftarrow 2^{256}-1$ instead of permitting silent C++ `uint256` modular truncation back near $0$. Because $\min(L, 50{,}000)$ increases monotonically with $L$ up to `50,000`, $W_{\text{PoL}}(A, L)$ and clamped target $\min(2^{256}-1, \texttt{bnTarget} \cdot \lfloor W_{\text{PoL}}/100 \rfloor)$ are strictly monotone in both $A$ and $L$ (**1**). For claim (2), changing `vin[0]` (`stakeUniqueness`) modifies both `KernelHash` and $M_H$ for future children only, while `nTimeBlockFrom` is fixed at UTXO confirmation (`nStakeMinDepthV2 = 600` blocks deep on Mainnet), leaving zero tunable bits inside a fixed `15s` slot (**2**). $\blacksquare$

**Theorem 2 (Custody Preservation and Non-Unlock Soundness of Live `PoL` Self-Renewal).** *Under permanent `BASE_NETWORK` rules (`CheckTxInputs`, `CheckInputs`, and `bad-cs-in-pow` isolation) together with `UPGRADE_MODELD` (`PoL`), a locked `TX_CLTV_TIMELOCK` UTXO with unexpired height $0 < \tau < 500{,}000{,}000$ can stake live without waiting for $\tau$ to mature, yet: (i) zero satoshis of locked principal or coinstake staker yield can escape $\tau$ prior to block height $\tau$; (ii) coinstake stake-splitting attacks are unconditionally rejected; and (iii) no regular non-coinstake transaction or PoW block can abuse the CLTV exemption.*

*Proof Sketch.* On normal transactions, `CheckTxInputs` and `CheckInputs` (`src/main.cpp`) receive `fAllowCoinStake = false`; `fAllowCoinStake` is `true` exclusively on `i == 1` inside validated PoS blocks (`block.IsProofOfStake()`, `src/main.cpp` `ConnectBlock`), while `CheckBlock` (`src/main.cpp`) rejects any `IsCoinStake()` transaction inside a PoW block with `bad-cs-in-pow` (**iii**). When `i == 1` in a PoS block, `IsValidPoLSelfRenewal` (`src/kernel.cpp`) gates the removal of `SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY | SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS` (`src/main.cpp` `CheckInputs`) strictly on: `tx.vin.size() == 1`, canonical `<lockTime> OP_CLTV OP_DROP <P2PKH|P2PK>` match (`MatchPoLTimelockScript`), `vout[1].scriptPubKey == prevout.scriptPubKey`, and `vout[1].nValue >= prevout.nValue`. Any attempt to split the principal across multiple unlocked outputs, reduce principal below `prevout.nValue`, alter the destination pubkey hash, shorten `lockTime`, or mix extra inputs causes `IsValidPoLSelfRenewal` to return `false`, keeping `SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY` active and failing spend validation until block height reaches $\tau$ (**i, ii**). *(Note: additional Model D payouts, `rewarddb` flushes, `"KTLQ"` receipts, and `OP_RETURN <"KTBRN">` burns in `vout[2..k]` are explicitly validated against the newly minted block subsidy by `IsBlockPayeeValid` in `src/masternode-payments.cpp`.)* $\blacksquare$

**Table 2.** *MPA Staking Tiers, Mathematical Weights, Consensus Flags (`v2.6.0.0` / `PROTOCOL_VERSION = 71013`), and Historical Deprecations (`src/kernel.cpp`, `src/main.cpp`, `src/consensus/tx_verify.cpp`).*

| Proof / Burn Mechanism | Eligibility & Script Requirement | Weight Equation / Cap | `71013` (`v2.6.0.0`) Status & Enforcement | Security Guarantee |
| :--- | :--- | :--- | :--- | :--- |
| **Proof-of-Lock (`PoL`)** | Canonical CLTV (`< 500M`) or BIP-68 block CSV (`<= 4` prefix drops + `P2PKH`/`P2PK` tail) | $A + \left\lfloor \frac{\text{\_\_int128}(A) \cdot 2 \cdot \min(L, 50{,}000)}{50{,}000} \right\rfloor$ (`1.0x..3.0x`) | **Active (`UPGRADE_MODELD`, `200+`)**; live renewal (`BASE_NETWORK`) if `vin==1`, `vout[1]` reproduces lock & `>= value` | Rewards capital commitment without early-unlock or splitting leakage |
| **Proof-of-Stake (`PoS`)** | Mature unlocked UTXOs (`nStakeMinDepthV2 = 600` Mainnet `#602+` / `30` Testnet / `2` Regtest) | $W_{\text{PoS}} = A$ (`1.0x`) | **Active (`UPGRADE_MODELD`, `200+`)**; `256`-bit saturation clamp at `H >= 2280` | Accessible baseline staking with zero overflow wraparound |
| **Automatic Protocol Burn** | Zero-UTXO `OP_RETURN <"KTBRN">` outputs (`50%` unclaimed slots + `90d` sub-dust `rewarddb` prune) & legacy `mBurnAddresses` | `0` personal stake weight | **Active (`BASE_NETWORK`, $H \ge 1$)**; legacy burn spends rejected via `bad-txns-spend-burn-address` | Pure zero-UTXO supply deflation without burn-weight centralization |
| **`10 KRISTA PoW-Lock` Registration** | Former funded PoW-Lock tier | N/A | **Removed in `v2.3.1.0` (`71009`, KTIP-0016)**; non-zero `MatchPoWLockRegistration` rejected via `bad-txns-powlock-deprecated` | Simplifies ladder to `0 -> 250 -> 4,200 KRISTA` |
| **Voluntary `PoB` (`6.0x`) & `PoM` (`1.25x`)** | Legacy `"KTPOB"` burn records & MN balance bonus | Retired (`burncache_v3` removed) | **Removed in `v2.0.0.1` (`71001`)**; MNs earn via Model D pools instead | Simplifies kernel weighting & eliminates passive MN stake skew |

---

## 3. Alternating Dual PoW/PoS Mining, DGW3 Retargeting & `ActiveProposalGuard`

### 3.1 Alternating Slot Priority, Dual-Bound PoS Blocks, and Retargeting Regimes

Under `UPGRADE_MODELD` (`Block 200+` on Mainnet, Testnet, and Regtest, with PoS live on Mainnet from `#602+`), KristaTech blocks oscillate cleanly between PoW and PoS engines via a local alternating priority discipline (`ADAM_SLOT_PRIORITY_WINDOW_MS = 2500` ms):
- After a **PoW** parent (`!pindexPrev->IsProofOfStake()`), the **PoS** Stake Minter thread exercises first-mover slot priority during the initial `2,500ms` of each `15`-second Time Protocol v2 slot while the PoW Coordinator thread yields briefly (`GetTimeMillis() - slotOpenedMs < 2500`). Under `v2.6.0.0`, stakers scan up to `STAKE_SCAN_BATCH_SIZE = 256` UTXOs (`MAX_BEST_STAKE_CANDIDATES = 4`, `IsBetterPoSKernelScore`) and compete via `ThreadPoSCoordAuction` (`800 ms` auction window, `POSCOORDREQ` rate-limited to `32/15s` peer and `64/15s` `/16` subnet).
- After a **PoS** parent (`pindexPrev->IsProofOfStake()`), the **PoW** Coordinator thread receives `2,500ms` priority while PoS yields.
- Once `2,500ms` elapses within any slot, **both tracks race freely** to prevent empty-slot latency if the prioritized track fails to assemble a valid kernel or solution quorum.

Critically, a KristaTech PoS block (`nVersion == 12` under `UPGRADE_MODELD`) is **not** a standalone PoS block: every PoS block header and transaction payload binds four distinct cryptographic proofs concurrently: (1) a valid `CheckProofOfStake` kernel and coinstake signature (`vchBlockSig`), (2) an active **`10`-seat non-MN ADAM miner committee** quorum of solved physical partial PoW proofs (`|vAdamSolutions| >= T_eff`, `17`-algorithm `3`-permutation puzzles spanning `4,080` V12 permutations), (3) the elected **PoBLS Masternode Coordinator's** BLS signature (`vAdamCoordinatorSig`) and VRF proof (`vAdamVRFProof`), and (4) a dynamic `2/3` BFT LLMQ finality signature (`vQuorumSig`, `4-of-5`..`11-of-15`, compact `0x02`/`0x03`, plus embedded lag-1 `"KTLQ"` receipt from `202+` Mainnet / `201+` TN-RT).

Because ADAM cooperative partial PoW puzzles govern **both** PoW and PoS blocks identically, `GetNextWorkRequired` (`src/pow.cpp`) routes **all non-Regtest blocks after the initial `24`-block warmup window**—both PoW and PoS—uniformly through **DarkGravityWave v3 (`DGW3`)** averaging the trailing `24` blocks (`PastBlocksMin = PastBlocksMax = 24`, target window `24 * 30s = 720s`, adjustment bounded strictly to `[1/3x, 3x]`, i.e., `[240s, 2160s]`, capped by `powLimit = ~UINT256_ZERO >> 20`), returning `powLimit` during `nHeight <= 24`.

### 3.2 Same-Parent Dual-Proposal Mutual Exclusion (`ActiveProposalGuard`)

Before `KTIP-0010` (`R32-1`), a validator host operating both a PoW mining coordinator thread and a PoS stake minter thread for the same Coordinator identity `(parentHash, coordKey)` could solve a kernel and assemble a PoW candidate atop the same `parentHash` within milliseconds, broadcasting two valid competing Version `12` blocks (`PoW` + `PoS`) that split LLMQ signatures across forks. `ActiveProposalGuard` (`src/miner_proposal_guard.h`, invoked in `src/miner.cpp` `CreateNewBlock`) eliminates this self-forking hazard via RAII mutual exclusion across all node threads:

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
      c. Prune expired entries (60s horizon, max 256) and record mapInFlightParentCoord[key] <- now
      d. Set fAcquired <- true; return true
2.  On block broadcast/completion -> MarkBroadcastAttempted():
      Record mapProducedParentCoord[key] <- now (non-Regtest); erase from mapInFlightParentCoord
3.  On early exit / validation abort -> ~ActiveProposalGuard():
      If fAcquired and !fSucceeded: erase key from mapInFlightParentCoord cleanly (lock-safe)
```

**Theorem 3 (Elimination of Nothing-at-Stake and Node-Local Self-Forking).** *Under `BASE_NETWORK` and `UPGRADE_MODELD`: (i) forging competing PoS forks requires solving fresh physical `17`-algorithm `3`-permutation (`4,080` V12 permutations) ADAM PoW puzzles (`>= T_eff`) plus obtaining a `2/3` BFT LLMQ quorum signature (`4-of-5`..`11-of-15`), where LLMQ enforces non-equivocating slot view-change (`QUORUM_EQUIVOCATION_GUARD_SECS = 25s`, `QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90s`, and `rejectedBlocks` lock-in); and (ii) no compliant node running concurrent PoW and PoS threads can intentionally originate two conflicting blocks sharing `(parentHash, coordKey)` within the `30s` slot lease.*

*Proof Sketch.* For claim (i), even if a staker discovers a valid `KernelHash < bnTarget` on a side fork, constructing an acceptable Version `12` block header still demands $\ge T_{\text{eff}}$ valid partial PoW solutions anchored to `Seed_H` of that fork's parent (incurring irreversible hashing work) and collecting $\lfloor 2N/3 \rfloor + 1$ BLS signature shares from the active LLMQ quorum (`4,200 KRISTA` Masternodes), whose `AllowQuorumSignature` state (`src/llmq.cpp`) rejects same-slot same-coordinator rival hashes without a `12s` retry and locks in once prior proposals reach threshold shares or `mapBlockIndex` membership (`QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90s`, **i**). For claim (ii), every PoW and PoS candidate builder enters `ActiveProposalGuard::Acquire` under mutex `cs_active_proposal`; whichever thread succeeds first holds the `15s` in-flight lock and transitions to the `30s` `mapProducedParentCoord` lease via `MarkBroadcastAttempted()`, causing any concurrent local thread targeting `(parentHash, coordKey)` to fail acquisition cleanly (**ii**). $\blacksquare$

**Table 3.** *Dual-Mining Scheduling, Difficulty Retargeting, and Version `12` Validation Rules (`v2.6.0.0`).*

| Component | Parameter / Mechanism | Exact Constant / Rule | Failure / Enforcement Code |
| :--- | :--- | :--- | :--- |
| **Dual Priority Window** | `ADAM_SLOT_PRIORITY_WINDOW_MS` | `2,500 ms` alternating (`PoW` $\leftrightarrow$ `PoS` on `15s` slots) + `800 ms` `ThreadPoSCoordAuction` | Yields locally before timeout; free race after `2.5s` |
| **Retargeting (`DGW3`)** | DarkGravityWave v3 (`src/pow.cpp` `GetNextWorkRequired`) | `24` blocks, `720s` window clamped `[1/3x, 3x]`, capped by `powLimit` | Applies uniformly to **both** PoW & PoS blocks post-`24` |
| **Block Version** | `UPGRADE_MODELD` (`200+`) / `BASE_NETWORK` (`1+`) | `nVersion == 12` (`200` Mainnet/Testnet/Regtest); `nVersion >= 3` (`1..199`) | `bad-version` (`ContextualCheckBlockHeader`, `CheckAdamBlockLlmqRules`) |
| **PoW Coinstake Ban** | `BASE_NETWORK` (`src/main.cpp` `CheckBlock`) | No `IsCoinStake()` allowed when `!block.IsProofOfStake()` | `bad-cs-in-pow` (`CheckBlock`) |
| **Self-Fork Guard** | `ActiveProposalGuard` (`src/miner_proposal_guard.h`) | `15s` in-flight lock + `30s` produced lease per `(parent, key)` | Prevents concurrent PoW + PoS emission on node |

---

## 4. Multi-Stage Consensus Liveness Recovery, Role-Separated Economics & PoSe Soundness

### 4.1 Five-Window Timeout Escalation ($\Delta t = 45\text{s} \rightarrow 60\text{s} \rightarrow 120\text{s} \rightarrow 300\text{s}$)

A critical weakness of naive fixed-threshold committee designs (`R31-1`) occurs when too many elected primary validators or the active Coordinator disappear simultaneously (network partition, datacenter outage, or coordinated griefing): without dynamic recovery, neither Coordinator block assembly nor puzzle quorum threshold $T_0$ can be reached, chain height stalls indefinitely, and the `240`-block Free Entry registration window (`ADAM_ZEROCOIN_POW_REG_PERIOD_V2 = 240`) never expires offline miners because no blocks are forged to advance height.

KristaTech solves this via a strictly deterministic, stateless escalation state machine (`Consensus::AdamStateMachine`, `src/consensus/adam_state_machine.h`) parameterized solely by elapsed parent-to-child time $\Delta t = \text{block.nTime} - \text{pindexPrev->GetBlockTime()}$, operating cleanly across `src/consensus/params.h`, `src/adam/adam_election.cpp`, `src/adam/adam_registration.cpp`, `src/llmq.cpp`, and `src/net_processing.cpp` (`KTIP-0010`, `KTIP-0016`):

1. **Stage 0 — Normal Primary Window (`AdamLivenessPhase::PRIMARY`, $\Delta t < 45\text{s}$):**
   - **Primary Coordinator Election:** `SelectAdamNodes` (`src/adam/adam_election.cpp`) selects the primary Coordinator uniformly over `vrfMaturedKeys` Active `4,200 KRISTA` Masternodes (`ADAM_VRF_KEY_MATURITY = 100` blocks; falling back to all Active MNs if none are matured, and to non-MN miners only during cold start when `0` Active MNs exist) via $\text{SHA256D}(\text{adamSeed} \parallel \texttt{"ADAM\_MN\_COORD\_V6"})$.
   - **Strict 3-Tier Miner Committee Exclusion:** `SelectAdamNodes` (`src/adam/adam_election.cpp`) **strictly excludes `masternodeKeys` from `minerPool`** (and from `nAdamQuorumResilienceHeight = 16600` Mainnet / `1` TN-RT, `GetAdamMinerPoolSnapshot` in `src/adam/adam_registration.cpp` also excludes inactive/PoSe-banned MN owner keys). `ElectDualTrackValidators` (`src/adam/adam_election.cpp`) elects **`ADAM_MODELD_MINERS_COUNT = 10` non-MN seats** (`5` Coin-Lock `250 KRISTA` + `5` Free Entry `0 KRISTA` adaptive `HashX11KVS`, with deterministic bidirectional spillover up to `10` seats).
   - **Baseline Threshold:** `vAdamMiners` must match `vExpectedMiners` identically, and `vAdamSolutions` must meet baseline threshold `T_0 = nAdamThresholdModelD = 5` on Mainnet & Regtest (`3` on Testnet).
2. **Stage 1 — Fallback Coordinator Handover (`AdamLivenessPhase::COORD_FALLBACK`, $\Delta t \ge 45\text{s}$):**
   - At `FALLBACK_COORDINATOR_TIMEOUT_SECS = 45`, Coordinator exclusivity rotates sequentially every `FALLBACK_COORDINATOR_SLOT_SECS = 30s` (`GetAdamFallbackCoordinatorForSlot`, `src/adam/adam_election.cpp`) through PoBLS XOR-ranked fallback slots (`RankValidatorsByPoBLSDistance`, with a `5s` slot-transition grace window accepting `prevFallback` when `nRawSlot > 0 && nSlotOffset < 5`).
   - Under KTIP-0016, `GetAdamFallbackCoordinatorCandidates` (`src/adam/adam_election.cpp`) draws candidates exclusively from non-primary **Active Masternodes** whenever `>= 2` Active MNs exist (falling back to non-MN miners only when `< 2` MNs exist).
   - Meanwhile, LLMQ nodes enforce slot-aligned view changes with `QUORUM_EQUIVOCATION_GUARD_SECS = 25s`, `QUORUM_MIN_SLOT_SETTLE_SECS = 15s`, and `QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90s` (`ComputeQuorumProposalSlot` / `AllowQuorumSignature`, `src/llmq.cpp`), displacing silent Primary Coordinators (`+5` PoSe penalty applied exclusively to `missedPrimaryCoordKey` in `src/evo/deterministicmns.cpp` `CDeterministicMNManager::ProcessBlock`, while the active signing Coordinator recovers `-5` PoSe) and tracking displaced hashes in `rejectedBlocks`.
3. **Stage 2 — Ranked Same-Track Standby Handover (`AdamLivenessPhase::COMMITTEE_FALLBACK`, $\Delta t \ge 60\text{s}$):**
   - Starting at `COMMITTEE_FALLBACK_TIMEOUT_SECS = 60` and expanding every `COMMITTEE_FALLBACK_SLOT_SECS = 30s`, up to $n_{\text{slot}}(\Delta t)$ non-responding primary miner seats **per miner track** (`Track 0: Coin-Lock`, `Track 1: Free Entry`) may be replaced by candidates from `vStandbyMiners` (`ResolveAdamCommitteeForTime` / `ValidateAdamCommitteeForTime`, `src/adam/adam_election.cpp`):
     $$n_{\text{slot}}(\Delta t) = \left\lfloor \frac{\Delta t - 60}{30} \right\rfloor + 1, \qquad \text{trackStandbyIdx} < \text{nReplacedInTrack}[t] + n_{\text{slot}}(\Delta t)$$
   - Replacements must obey **strict 2-track preservation** (`Coin-Lock -> Coin-Lock` [`t = 0`], `Free Entry -> Free Entry` [`t = 1`]), strictly increasing rank index within each track (`trackStandbyIdx > prevStandbyIdxInTrack[expectedTrack]`), and carry a valid non-empty solution (`!vBlockSolutions[i].empty()`). Honest primary miners remain shielded by `qblockprop` anti-substitution vetoes ($\Delta t \ge 60\text{s}$) and `R35-1` `5s` primary omission vetoes (`mapAdamSolutionFirstSeen >= 5s`, `src/net_processing.cpp` `ProcessMessage`), alongside lag-1 `"KTLQ"` signer omission vetoes (`>= 5s` seen `H-1` signer, bypassed at $\Delta t \ge 90\text{s}$ gap, `src/net_processing.cpp` `ProcessMessage`). Because Masternodes are decoupled from `vAdamMiners`, miner standby substitution imposes **zero** PoSe impact on MNs.
4. **Stage 3 — Time-Relaxed Quorum Threshold (`AdamLivenessPhase::THRESHOLD_RELAXATION`, $120\text{s} \le \Delta t < 300\text{s}$):**
   - If total miner participation drops so severely that standby replacement still cannot assemble $T_0$ valid solutions, `GetAdamEffectiveThreshold(H, \Delta t)` (`src/consensus/params.h`) relaxes the required solution count by `1` every `60` seconds (`THRESHOLD_RELAXATION_SLOT_SECS = 60`) starting at `THRESHOLD_RELAXATION_TIMEOUT_SECS = 120s`:
     $$T_{\text{eff}}(H, \Delta t) = \max\left(\min(T_0, T_{\min}),\; T_0 - \left(\left\lfloor \frac{\Delta t - 120}{60} \right\rfloor + 1\right)\right)$$
     bounded below pre-emergency by **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`** (`5 -> 4` at `120s`, `4 -> 3` at `180s` on Mainnet & Regtest; `T_0 = 3` already on Testnet).
5. **Stage 4 — Emergency Liveness Relaxation (`EMERGENCY_LIVENESS_TIMEOUT_SECS = 300`, `nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` Testnet & Regtest, $\Delta t \ge 300\text{s}$):**
   - For $H \ge \text{nAdamEmergencyLivenessHeight}$ and $\Delta t \ge 300\text{s}$, `GetAdamEffectiveThreshold(H, \Delta t)` (`src/consensus/params.h`) relaxes below `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3` by `1` every `60s` down to `0` (`300s -> 2`, `360s -> 1`, `420s+ -> 0`):
     $$T_{\text{eff}}^{\text{emerg}}(H, \Delta t) = \max\!\left(0,\; \min(T_0, T_{\min}) - \left(\left\lfloor \frac{\Delta t - 300}{60} \right\rfloor + 1\right)\right)$$
     and `SelectAdamNodes` (`src/adam/adam_election.cpp`) permits `< 3` (down to `0`) non-MN miners whenever an active MN Coordinator exists (`!masternodeKeys.empty()`). Crucially, mandatory BFT LLMQ `vQuorumSig` and MN Coordinator `vAdamCoordinatorSig` remain strictly non-relaxable.

```
Algorithm 3: Consensus 2-Track Committee Substitution & Threshold Evaluation (ValidateAdamCommitteeForTime)
Input : parent pindexPrev, height H, elapsed Delta_t, block.vAdamMiners,
        block.vAdamSolutions, primary vExpectedMiners (10 seats), vStandbyMiners, CoinsView pView
Output: Boolean valid block committee & threshold check

1.  Evaluate T_req <- GetAdamEffectiveThreshold(H, Delta_t)    // 5 -> 3 Mainnet/Regtest; 3 Testnet
2.  if block.vAdamMiners == vExpectedMiners then:
      Proceed directly to Step 5 (no substitution; valid at any Delta_t >= 0)
3.  else if Delta_t < 60 or vStandbyMiners.empty() then return false
4.  Partition vStandbyMiners into 2 tracks (t in {0: Coin-Lock, 1: Free Entry}) via coinLockKeys
    n_slot <- floor((Delta_t - 60) / 30) + 1
    Initialize nReplacedInTrack[0..1] <- 0, prevStandbyIdxInTrack[0..1] <- -1, seenKeys <- {}
    For each seat i in 0 .. |vExpectedMiners| - 1:
      key <- block.vAdamMiners[i]
      if !key.IsValid() or !seenKeys.insert(key).second then return false
      if key == vExpectedMiners[i] then continue               // Kept primary seat
      t_exp <- getValidatorTrack(vExpectedMiners[i], pView)    // 0: Coin-Lock (250), 1: Free (0)
      t_act <- getValidatorTrack(key, pView)
      if t_act != t_exp then return false                      // 2-track isolation violated
      Locate standbyIdx in vTrackStandby[t_exp] -> trackStandbyIdx, globalStandbyIdx
      if trackStandbyIdx < 0 or trackStandbyIdx <= prevStandbyIdxInTrack[t_exp] then return false
      if trackStandbyIdx >= nReplacedInTrack[t_exp] + n_slot then return false
      if block.vAdamSolutions[i].empty() then return false     // Empty replacement banned
      VerifyAdamSolution(..., seat i or standbyPoolIdx, ...)
      prevStandbyIdxInTrack[t_exp] <- trackStandbyIdx; nReplacedInTrack[t_exp]++
5.  Verify >= T_req distinct valid solutions across vAdamSolutions against expected/standby indices.
```

**Theorem 4 (Bounded Deadlock Escape and Dual-Layer BFT Finality Floor).** *Under `SelectAdamNodes`, `ElectQuorumMembers`, and Algorithm 3:*
1. *(Bounded Cooperative Mining & Coordinator Deadlock Recovery)* *Pre-`12165` Mainnet, assuming at least $T_{\min} = 3$ reachable non-MN miners hold active keys across Coin-Lock and Free Entry tracks, no coalition of offline or partitioned primary miners can stall cooperative puzzle assembly beyond $\Delta t \le 60 + 30(M - 1) = 330\text{s}$ ($M = 10$ seats) for full standby turnover or $\Delta t \le 120 + 60(T_0 - T_{\min}) = 180\text{s}$ for threshold relaxation from `5` down to `3` (`120s` $\to 4$, `180s` $\to 3$). From `nAdamEmergencyLivenessHeight = 12165` (Mainnet; `1` Testnet/Regtest), Stage 4 Emergency Liveness (`EMERGENCY_LIVENESS_TIMEOUT_SECS = 300`) relaxes `GetAdamEffectiveThreshold` below `3` down to `0` (`300s -> 2`, `360s -> 1`, `420s+ -> 0`) and `SelectAdamNodes` admits `< 3` (down to `0`) non-MN miners whenever an active MN Coordinator exists, eliminating permanent miner-outage deadlocks. Likewise, if the primary PoBLS Masternode Coordinator stalls, `GetAdamFallbackCoordinatorForSlot` deterministically rotates leadership across all Active `4,200 KRISTA` Masternodes at `45s + 30s * k` (`GetAdamFallbackCoordinatorCandidates` when `>= 2` MNs exist), and from `nAdamQuorumResilienceHeight = 16600` (Mainnet; `1` TN-RT) `ElectQuorumMembers` tops up mid-epoch snapshot survivors below `5` from currently valid MNs.*
2. *(Collateralized Masternode BFT Finality & Coordinator Floor)* *Even though Masternodes (`4,200 KRISTA`) are strictly excluded from the `10`-seat ADAM miner committee, **every single accepted Model D block (`nHeight > nAdamQuorumEnforcementHeight = 200` on Mainnet) unconditionally preserves a dual `4,200 KRISTA` security floor**: (a) a **`floor(2N/3) + 1` BLS12-381 LLMQ signature** (`4-of-5`, `7-of-9`, `8-of-11`, or `11-of-15`, or all available `1..4` real MNs plus capped fallback `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` during `< 5` MN bootstrap), and (b) an elected **PoBLS Masternode Coordinator** signature and VRF proof whenever Active MNs exist—ensuring that `T_{\min} = 3` (or Stage 4 Emergency `0`) puzzle relaxation can never bypass collateralized BFT finality regardless of arbitrary delay $\Delta t \to \infty$.*

*Proof Sketch.* Because `vStandbyMiners` orders all eligible non-MN candidates deterministically per track, every `30s` slot from $\Delta t = 60\text{s}$ unlocks one additional same-track standby rank up to pool exhaustion, enabling complete $M = 10$ seat turnover by $\Delta t = 330\text{s}$ even if all `10` primaries fail simultaneously. If fewer than $T_0 = 5$ miners remain online globally across primary and standby pools, `GetAdamEffectiveThreshold` monotonically decrements $T_{\text{eff}}(H, \Delta t)$ by `1` at `120s` and `180s` down to $T_{\min} = 3$, and for $H \ge \text{nAdamEmergencyLivenessHeight}$ (`12165` Mainnet / `1` TN-RT) continues decrementing at `300s -> 2`, `360s -> 1`, and `420s+ -> 0` while `SelectAdamNodes` (`src/adam/adam_election.cpp`) allows `< 3` (even `0`) non-MN miners whenever `!masternodeKeys.empty()` (**1**). For claim (2), `CheckAdamBlockLlmqRules` (`src/validation_adam.cpp`) and `CheckAdamBlockConsensus` (`src/validation_adam.cpp`) verify both the `floor(2N/3) + 1` `CQuorumSignature` (`GetActiveQuorum` over `KTDIP3` `4,200 KRISTA` MNs, with `nAdamQuorumResilienceHeight = 16600` mid-epoch top-up when survivors `< 5`, preserving all real MNs first and capping Coin-Lock bootstrap fallback at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` in `src/llmq.cpp` `ElectQuorumMembers`) and the MN-restricted Coordinator BLS/VRF pair (`SelectAdamNodes` / `GetAdamFallbackCoordinatorCandidates`), independent of $\Delta t$ relaxation on `vAdamSolutions` (**2**). $\blacksquare$

**Theorem 5 (2-Track Isolation Invariance, Bidirectional Spillover, and Non-Equivocating Slot View-Change).** *Under `ElectDualTrackValidators` and Algorithm 3: (i) initial `10`-seat Model D committee election preserves nominal `5` Coin-Lock : `5` Free Entry quotas with deterministic bidirectional spillover up to `10` seats whenever either track is under-subscribed; (ii) across arbitrary standby rotations at $\Delta t \ge 60\text{s}$, the realized track partition $(n_{\text{CL}}, n_{\text{Free}})$ elected for block $H$ remains strictly invariant; and (iii) LLMQ finality prevents split-brain Coordinator switching.*

*Proof Sketch.* In `ElectDualTrackValidators` (`src/adam/adam_election.cpp`), `nTakeCoinLock` and `nTakeFree` allocate `min(|CL|, 5)` and `min(|Free|, 5)` first, then fill any remaining seats up to `10` deterministically from surplus Coin-Lock then surplus Free candidates, producing an immutable baseline committee `vExpectedMiners` of size $\min(10, |\text{minerPool}|)$. Algorithm 3 (`src/adam/adam_election.cpp` `ValidateAdamCommitteeForTime`) permits replacing `vExpectedMiners[i]` only when `getValidatorTrack(replacement) == getValidatorTrack(primary)` across `t in {0: Coin-Lock, 1: Free Entry}`, preserving exact `(n_CL, n_Free)` seat counts on every valid block (**i, ii**). Meanwhile, `AllowQuorumSignature` computes `ComputeQuorumProposalSlot` under `QUORUM_EQUIVOCATION_GUARD_SECS = 25s`, `QUORUM_MIN_SLOT_SETTLE_SECS = 15s`, and `QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90s`, rejecting duplicate-slot equivocations by the same Coordinator and locking quorum signers away from abandoned branches (`rejectedBlocks`) (**iii**). $\blacksquare$

**Table 4.** *Multi-Stage Liveness Escalation Timeline under `UPGRADE_MODELD` + `Consensus::AdamStateMachine` (`v2.6.0.0`).*

| Stage | Elapsed Time ($\Delta t$) | Active Protocol Rule (`AdamLivenessPhase`) | ADAM Committee Threshold $T_{\text{eff}}$ (Mainnet) | Anti-Abuse / Fairness Safeguard |
| :---: | :---: | :--- | :---: | :--- |
| **0** | `< 45s` | `PRIMARY`: MN Primary Coordinator exclusive; `10`-seat committee (`5` CL + `5` Free + spillover) immutable | `5`-of-`10` (`3` Testnet) | `R35-1 5s` primary solution omission veto; lag-1 `"KTLQ"` signer omission veto (`>= 5s` seen, `< 90s` gap) |
| **1** | `>= 45s` | `COORD_FALLBACK`: PoBLS MN fallback Coordinator rotation (`45s` expiry, `30s` slots, `5s` grace) | `5`-of-`10` (`3` Testnet) | `25s` equivocation guard, `15s` min slot settle, `90s` unmined lock; `+5` PoSe ONLY on missed primary Coord |
| **2** | `>= 60s` | `COMMITTEE_FALLBACK`: Same-track (`CL`/`Free`) ranked standby miner substitution (`+1`/track per `30s`) | `5`-of-`10` (`3` Testnet) | Strict same-track & ascending rank; `qblockprop` anti-substitution veto; `0` MN PoSe impact |
| **3** | `120s .. 299s` | `THRESHOLD_RELAXATION`: Time-relaxed ADAM puzzle quorum (`-1` every `60s`) down to pre-emergency floor `3` | $\max(3,\, 5 - \lfloor\frac{\Delta t-120}{60}\rfloor - 1)$ (`4` at `120s`, `3` at `180s..299s`) | Mandatory `floor(2N/3)+1` `4,200 KRISTA` LLMQ finality & MN Coordinator signature remain unrelaxed |
| **4** | `>= 300s` *(`12165+` MN / `1+` TN-RT)* | `EMERGENCY_LIVENESS_TIMEOUT_SECS = 300`: relaxes below `3` down to `0` (`-1` every `60s`); `SelectAdamNodes` allows `< 3` (`0` incl.) non-MN miners with active MN Coordinator | $\max(0,\, 3 - \lfloor\frac{\Delta t-300}{60}\rfloor - 1)$ (`2` at `300s`, `1` at `360s`, `0` at `420s+`) | Mandatory `floor(2N/3)+1` `4,200 KRISTA` LLMQ finality & MN Coordinator signature remain unrelaxed; `16600+` MN mid-epoch LLMQ top-up |

---

### 4.2 KTIP-0016 `45 / 35 / 20` Incentive Equations, KTIP-0015 `rewarddb` & PoSe Scoring

To align economic incentives with strict 3-tier role separation and keep the UTXO set bounded, `src/masternode-payments.cpp` and `src/evo/rewardledger.cpp` combine KTIP-0016's **`45 / 35 / 20` Net Pool** split with KTIP-0015's deterministic off-UTXO accrued reward ledger (`rewarddb`, active from Block `1` under `BASE_NETWORK`).

Let $R_{\text{gross}}(H) = \text{CMasternode::GetBlockValue}(H)$ (`17.00000000 KRISTA` in Period 0, decaying by `-2.15%` every `259,200` blocks; `2,880` blocks/day at `30s` spacing). For $H > 1$, a fixed `7%` stateless Base Treasury $T_{\text{base}}(H) = \lfloor 7 R_{\text{gross}}(H) / 100 \rfloor$ is withheld per block and paid out once every `240` blocks on Mainnet (`20` Testnet, `10` Regtest), leaving the `93%` Net Pool $R_{\text{net}}(H) = R_{\text{gross}}(H) - T_{\text{base}}(H)$ (`15.81000000 KRISTA` in Period 0). Under `UPGRADE_MODELD` (`FillBlockPayee` / `IsBlockPayeeValid` / `ComputeBlockRewardLedgerAccounting`), $R_{\text{net}}(H)$ partitions cleanly:

1. **Masternode Pools (`45.00%` of Net Pool, plus `3.00%` PoS Coordinator):**
   - **Passive Masternode (`10.00%`):** $S_{\text{MN}} = \lfloor 10 R_{\text{net}}(H) / 100 \rfloor$ (`1.58100000 KRISTA`/block) credited in `rewarddb` to the deterministic `GetModelDPassiveMasternodePayee` winner (`4,200 KRISTA` `KTDIP3`).
   - **Signer-Only LLMQ Quorum (`35.00%` steady state for $M \ge 25$):** $S_{\text{LLMQ}} = \lfloor 35 R_{\text{net}}(H) / 100 \rfloor$ (`5.53350000 KRISTA`/block; during early-MN ramp-in when $M < \text{MODEL\_D\_LLMQ\_RAMP\_MNS} = 25$, LLMQ share scales as $35\% \cdot \max(1, M)/25$ and shifts the unused fraction 1:1 to ADAM miners). Active at `202+` Mainnet (`nPrevHeight > nAdamQuorumEnforcementHeight`) and `201+` Testnet/Regtest (`UPGRADE_MODELD + 1` via `IsModelDActive(H - 1)` when `>= 5` valid MNs exist), `IsLlmqReceiptRequired` verifies the embedded lag-1 `"KTLQ"` `OP_RETURN` quorum receipt over `H-1` and credits $\lfloor S_{\text{LLMQ}} / N \rfloor$ strictly to each of the $k \le N$ verified `"KTLQ"` signers (`nLLMQRemainder` added only when all $N/N$ sign).
2. **ADAM Miner Committee (`35.00%` of Net Pool across `10` Non-MN Seats):**
   $$S_{\text{part}} = \left\lfloor \frac{35\, R_{\text{net}}(H)}{100} \right\rfloor = 5.53350000\text{ KRISTA}, \qquad p_{\text{seat}} = \left\lfloor \frac{S_{\text{part}}}{M} \right\rfloor = 0.55335000\text{ KRISTA} \quad (M = 10)$$
   Every non-empty valid puzzle seat (`!vAdamSolutions[i].empty()`, nominally `5` Coin-Lock = `17.50%` and `5` Free Entry = `17.50%`, `3.50%` each) credits $p_{\text{seat}}$ to `minerKey` inside `rewarddb`, while empty seats yield `0`.
3. **Block Producer (`20.00%` of Net Pool + `100%` Transaction Fees):**
   - **PoW Block:** Producer receives the full `20.00%` (`3.16200000 KRISTA`) plus `100%` of transaction fees immediately in `vout[0]` (folding any scheduled `rewarddb` flush matching `vout[0].scriptPubKey`).
   - **PoS Block:** Staker receives `17.00%` (`2.68770000 KRISTA`) plus `100%` of transaction fees immediately in the coinstake output, while the signing PoBLS Masternode Coordinator (`3.00%` = `0.47430000 KRISTA`) is credited into `rewarddb`.
4. **Unclaimed Slots (`50%` Zero-UTXO Burn / `50%` Accrued Treasury) & KTIP-0015 `rewarddb`:**
   For any unclaimed LLMQ or ADAM miner seat delta $\Delta_{\text{unclaimed}} = (S_{\text{part}} - \text{Paid}_{\text{part}}) + (S_{\text{LLMQ}} - \text{Paid}_{\text{LLMQ}})$:
   $$B_{\text{unclaimed}} = \left\lfloor \frac{\Delta_{\text{unclaimed}}}{2} \right\rfloor \longrightarrow \texttt{OP\_RETURN <"KTBRN">}, \qquad T_{\text{unclaimed}} = \Delta_{\text{unclaimed}} - B_{\text{unclaimed}} \longrightarrow \texttt{rewarddb}$$
   Accrued `rewarddb` balances flush on-chain in deterministic **1-block-lag FIFO order** (capped at `nRewardMaxFlushesPerBlock = 16` flushes/block) upon reaching the dynamic subsidy-scaled threshold $\Theta_{\text{flush}}(H) = \max\left(0.01\text{ KRISTA},\, \lfloor R_{\text{gross}}(H) \cdot 21 / 85 \rfloor\right)$ (`4.20000000 KRISTA` in Period 0), or upon **`2,880`-block (`24h`) inactivity** (`>= 0.0001 KRISTA`), while sub-dust entries `< 0.0001 KRISTA` inactive for **`259,200` blocks (`90d`)** prune directly into `OP_RETURN <"KTBRN">` zero-UTXO burns (`src/consensus/params.h`, `src/masternode-payments.cpp`).
5. **Asymmetric On-Chain PoSe Scoring (`src/evo/deterministicmns.cpp` `CDeterministicMNManager::ProcessBlock`):**
   Let $\mathcal{Q}_{\text{signed}}(H-1)$ denote verified lag-1 `"KTLQ"` signers (`vVerifiedLlmqSigners`), $c_{\text{exp}}(H)$ the elected primary Coordinator, and $c_{\text{act}}(H)$ the verified signing Coordinator (`signingCoordKey`). On block connection, `CDeterministicMNManager` updates MN penalty $P(m) \in [0, P_{\max}]$ deterministically:
   $$\Delta P(m) = \begin{cases}
   -5 \text{ per verified role (clamped at } 0\text{)} & \text{if } m \in \mathcal{Q}_{\text{signed}}(H-1) \text{ and/or } m = c_{\text{act}}(H) \\
   +5 \text{ (ban if } P \ge P_{\max}\text{)} & \text{if } m = c_{\text{exp}}(H) \neq c_{\text{act}}(H) \text{ (replaced primary Coord)} \\
   0 & \text{if } m \in \mathcal{Q}(H-1) \setminus \mathcal{Q}_{\text{signed}}(H-1) \text{ (LLMQ non-signer)}
   \end{cases}$$
   with revive cooldown `nPoseReviveCooldownBlocks = 120` blocks on Mainnet (`12` on Testnet/Regtest). Assigning `0` PoSe penalty to LLMQ non-signers (who still forfeit their `35% / N` share via the `"KTLQ"` receipt) ensures transient WAN jitter never cascades into mass Masternode PoSe bans, while `+5` strictly penalizes silent Primary Coordinators replaced at $\Delta t \ge 45\text{s}$ and `-5` accelerates recovery for verified signers and active Coordinators.

**Table 5.** *KTIP-0016 Model D Period 0 Net Reward Allocation (`45 / 35 / 20` of `93%` Net Pool = `15.81 KRISTA`, `2,880` blks/day) & KTIP-0015 `rewarddb` Settlement.*

| Allocation Tier | Share of `93%` Net Pool | Period 0 / Block (`KRISTA`) | Period 0 / Day (`2,880` blks) | Settlement & PoSe Coupling |
| :--- | :--- | :--- | :--- | :--- |
| **Passive Masternode** (`4,200 KRISTA`) | **`10.00%`** | `1.58100000` | `4,553.28` | Accrued in `rewarddb` (`4.20 KRISTA` flush threshold) |
| **Signer-Only LLMQ Quorum** (`4,200 KRISTA`) | **`35.00%`** (`35% / N`) | `5.53350000` | `15,936.48` | Accrued in `rewarddb` (`"KTLQ"` signers only; `-5` PoSe recovery, `0` non-signer penalty) |
| **ADAM Miner Committee (`10` Seats)** | **`35.00%`** (`17.5%` CL + `17.5%` Free) | `5.53350000` (`0.55335000`/seat) | `15,936.48` | Accrued in `rewarddb` (`!vAdamSolutions[i].empty()`; `0` MN participation) |
| **Block Producer — PoW** | **`20.00%` + `100%` fees** | `3.16200000` + fees | `9,106.56` + fees | Immediate `vout[0]` (folds matching `rewarddb` flush) |
| **Block Producer — PoS Staker & Coord** | **`17.00%` + `3.00%` + fees** | `2.68770000` + `0.47430000` + fees | Included in `9,106.56` | PoS Staker `17%` immediate coinstake; MN Coordinator `3%` accrued in `rewarddb` (`-5` / `+5` PoSe) |
| **Unclaimed LLMQ / Miner Slots** | `50%` Burn / `50%` Treasury | Dynamic | Dynamic | `50%` immediate `OP_RETURN <"KTBRN">` Burn; `50%` Accrued Treasury in `rewarddb` |

---

## 5. Sync-Independent Determinism (`SEC-12`, `C-2`, `R34-2`) & Verification

### 5.1 Sync-Safe Committee Validation Across IBD, Forks, and `-txindex=0`

Prior P2P designs suffered silent consensus drift whenever syncing nodes maintained incomplete `mnodeman` memory tables (`SEC-12`) or checked tip-dependent MN pool thresholds during header-first synchronization (`R34-2`): consulting live tip MN counts while validating historical block headers during IBD could cause newly syncing nodes to assign `Misbehaving(100)` bans to honest peers.

KristaTech `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) eradicates sync drift via four deterministic guarantees:
1. **100% On-Chain `KTDIP3` `evodb` & `rewarddb` State:** Legacy P2P ping tables (`mnodeman`, `mnpingstate_v3`) were completely retired prior to launch in `71001`. Every LLMQ election (`ElectQuorumMembers`), committee & Coordinator election (`SelectAdamNodes`), PoSe transition (`CDeterministicMNManager`), and payout/flush (`FillBlockPayee`, `IsBlockPayeeValid`, `ComputeBlockRewardLedgerAccounting`) evaluates deterministically from committed block-level `evodb` snapshots (`deterministicMNManager->GetListForBlock(pindexPrev)`), `rewarddb` (with `'U'` undo startup crash-ahead auto-unwind since `v2.5.0.0`), and parent UTXO views.
2. **Pre-Seed Snapshot (`C-2`, `src/llmq.cpp` `ElectQuorumMembers`):** At block height $H$, `ElectQuorumMembers` / `GetActiveQuorum` enables per-block rolling rotation (`fRotationActive`) from `H >= 200` on Mainnet and Testnet (`H >= 800` on Regtest), using `quorumEpochInterval = 100` on Mainnet (`10` on Testnet/Regtest) with `seedHeight = (nHeight / quorumEpochInterval) * quorumEpochInterval - 1`. Active `KTDIP3` Masternodes at `pindexPrev` are intersected with the immutable `evodb` snapshot at **`seedHeight - 1`** (`snapHeight`) and scored deterministically by `(seed, collateralOutpoint, proTxHash)`, eliminating last-block quorum grinding; from `nAdamQuorumResilienceHeight = 16600` (Mainnet; `1` TN-RT), if snapshot survivors drop below `5`, `ElectQuorumMembers` deterministically tops up from currently valid MNs while `GetAdamMinerPoolSnapshot` (`src/adam/adam_registration.cpp`) excludes inactive/PoSe-banned MN owner keys from the ADAM miner pool.
3. **Header vs. Context Sync Split (`R34-2`):** Under KTIP-0016, `GetAdamThreshold` (`src/consensus/params.h`) returns `nAdamThresholdModelD` (`5` Mainnet/Regtest, `3` Testnet) independently of tip MN cardinality, while `ContextualCheckAdamBlockHeader` (`src/validation_adam.cpp`) checks `fOfflineHeaderSync` (`IsInitialBlockDownload() || fReindex || fVerifyingBlocks || (pindexBestHeader && chainActive.Height() + 6 < pindexBestHeader->nHeight)`) and `fHasDip3HeaderList`, evaluating only self-contained cryptographic BLS/VRF/puzzle bounds during offline IBD header sync before full branch-verified checks run in `CheckAdamBlockLlmqRules` and `CheckAdamBlockConsensus` (`src/main.cpp` `CheckBlock` / `ConnectBlock`).
4. **Fork-Safe UTXO Lookup (`ResolveCoinOnBranch`):** `PoL` weight extraction (`src/kernel.cpp` `CalculateMPAWeight` / `ResolveCoinOnBranch`) resolves prevout heights directly along `pindexPrev` + branch `pView`, operating safely even with `-txindex=0` enabled across pruned/non-indexed nodes.

**Theorem 6 (Sync-Independent Reorg Determinism and IBD Ban Immunity).** *For any two synchronized or catching-up full nodes verifying a historical or competing fork branch at height $H$: (i) every `10`-seat committee membership list, PoBLS MN Coordinator, LLMQ quorum set, MPA `PoL` weight multiplier $W_{\text{PoL}}$, relaxed threshold $T_{\text{eff}}(H, \Delta t)$, `rewarddb` state, and PoSe penalty update evaluates identically bit-for-bit regardless of P2P connection topology, `-txindex` configuration, or local uptime; and (ii) no IBD node verifying valid headers out-of-state triggers false `Misbehaving(100)` peer disconnections under `R34-2`.*

*Proof Sketch.* Because `KTDIP3` lists (`evodb`), registration outputs (`GetAdamMinerPool(H - 1, pView)`), `v2StakeModifier` (`src/chain.cpp`), CLTV/CSV funding heights (`ResolveCoinOnBranch`), and `rewarddb` diffs/undos (`src/evo/rewardledger.cpp`) depend exclusively on committed chain ancestor state and the block's parent `pView` (zero reliance on wall-clock local P2P arrival times or `-txindex` lookup databases), identical ancestor chains necessarily induce identical committee/quorum/weight/payout outputs across all validators (**i**). In header-only validation paths where UTXO views or historical `evodb` snapshots lag during IBD, `ContextualCheckAdamBlockHeader` gates deterministic committee/LLMQ membership matching on `!fOfflineHeaderSync && fHasDip3HeaderList`, verifying self-contained cryptographic bounds without issuing header-stage peer bans (**ii**). $\blacksquare$

### 5.2 Automated Consensus Verification Coverage

All MPA weight paths, CLTV/CSV timelocks, live self-renewal bounds, `10`-seat `5+5` KTIP-0016 committee splits, `bad-txns-powlock-deprecated` rejections, `"KTLQ"` signer-only payouts, `rewarddb` flushes, `OP_RETURN <"KTBRN">` zero-UTXO burns, and Version `12` enforcement are exercised continuously across KristaTech's dual C++ unit and Regtest Python functional suites summarized in Table 6 (`doc/MPA_Consensus.md` §6).

**Table 6.** *Automated Unit and Functional Consensus Test Mapping (`src/test/mpa_tests.cpp`, `test/functional/consensus_pombl.py`).*

| Verification Suite | Scope / Execution Layer | Verified Consensus Behaviors | Target Threat Mitigated |
| :--- | :--- | :--- | :--- |
| **`mpa_tests` (C++ Unit)** | `src/test/mpa_tests.cpp` (`test_kristatech`) | Baseline `PoS` (`1.0x`), CLTV & BIP-68 CSV `PoL` (`1.0x..3.0x`), live `IsValidPoLSelfRenewal`, KTIP-0016 `45/35/20` & `10`-seat (`5+5`) splits, PoS `17%+3%`, `bad-txns-powlock-deprecated`, lag-1 `"KTLQ"` signer payouts & `-5`/`+5`/`0` PoSe, `rewarddb` & `OP_RETURN <"KTBRN">` burns, anti-equivocation slot guards | Stake-splitting, early-unlock abuse, overflow drift, `vQuorumSig` bloat, UTXO micro-output bloat, false PoSe bans |
| **`consensus_pombl.py`** | `test/functional/consensus_pombl.py` (Regtest) | Pre/post `UPGRADE_MODELD` activation (`200`), `bad-version` rejection for Version `< 12`, Version `12` acceptance, burn creation & `bad-txns-spend-burn-address` rejection | Legacy version downgrade & unspendable burn-output UTXO replay |

---

## 6. Design Trade-Offs, Future Research, and Conclusion

**Design Trade-Offs.** Three transparent engineering trade-offs govern MPA, 3-tier role separation, and multi-stage liveness in KristaTech `v2.6.0.0`:
1. **Fixed `15s` Dual Priority Window vs. Network RTT:** A `2,500ms` alternating slot window (paired with `800ms` `ThreadPoSCoordAuction` and `STAKE_SCAN_BATCH_SIZE = 256` Best-Kernel PoS scanning) eliminates chronic PoW-vs.-PoS starvation assuming compact-block propagation lags `< 2.5s` (accelerated by BIP-152 v2 `wtxid` compact blocks and BIP-324 v2 encrypted transport); under severe WAN partitions (`> 2.5s` latency), both engines simply fall back to concurrent open slot competition after `2.5s` without losing liveness.
2. **Threshold Relaxation (`5 -> 3 -> 0`) Decoupled from `floor(2N/3)+1` BFT LLMQ & MN PoBLS Coordination:** Relaxing ADAM puzzle requirements from `5` down to `3` across the `10`-seat non-MN committee (`5` Coin-Lock + `5` Free Entry) at $\Delta t \ge 120\text{s}..180\text{s}$—and further down to `0` at $\Delta t \ge 300\text{s}..420\text{s}+$ under **Stage 4 Emergency Liveness** (`nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` TN-RT)—prioritizes unbroken liveness even under total non-MN miner outage while deliberately pinning security to mandatory `4,200 KRISTA` `floor(2N/3)+1` BFT LLMQ BLS finality (`4-of-5`..`11-of-15`, with `16600+` Mainnet / `1+` TN-RT mid-epoch turnover top-up) and MN PoBLS Coordinator signatures.
3. **Role-Separated Supply Deflation & Deferred `rewarddb` Settlement:** Retiring `PoB 6.0x` / `PoM 1.25x` (`71001`) and `10 KRISTA PoW-Lock` (`71009`) eliminates overlapping validator/miner complexity and burn-whale compounding, while routing Passive MN (`10%`), `"KTLQ"` LLMQ (`35%` steady state for `M >= 25`, scaling proportionally when `M < 25`), `10`-seat ADAM (`35%`), and PoS Coordinator (`3%`) shares through KTIP-0015 `rewarddb` (`4.20 KRISTA` threshold, `'U'` undo auto-unwind) trades immediate micro-UTXO liquidity for clean UTXO hygiene and automatic `OP_RETURN <"KTBRN">` supply deflation (`50%` of unclaimed slots + `90d` sub-dust prunes).

**Conclusion.** By consolidating the consensus state machine into **3 canonical `UpgradeIndex` epochs (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`)**, fusing pure **PoS (`1.0x`)** and custody-preserving **live self-renewing PoL (`1.0x..3.0x`)** with alternating Dual Mining, Best-Kernel scanning & `ThreadPoSCoordAuction`, unified `DGW3` difficulty retargeting, `ActiveProposalGuard` local mutual exclusion, **KTIP-0016 strict `0 -> 250 -> 4,200 KRISTA` 3-tier role separation** across the **`45 / 35 / 20` Model D net pool** (including `M < 25` early-MN ramp-in), **KTIP-0013 trustless shared masternodes (`OP_CTV`, `MuSig2`, `shmnoffer`/`shmnjoin`/`shmnocancel` `71013`)**, **KTIP-0015 `rewarddb` off-UTXO settlement**, `100%` on-chain `KTDIP3` determinism, compact O(1) `0x02` BLS quorums with lag-1 `"KTLQ"` receipts (`202+` Mainnet / `201+` TN-RT), asymmetric `-5 / +5 / 0` PoSe scoring, BIP-141/144/341 SegWit/Taproot, BIP-324 v2 transport, MESCAL smart contracts, Sentry relay topology, and a strictly ordered `45s / 60s / 120s / 300s` liveness state machine (`nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` TN-RT, `nAdamQuorumResilienceHeight = 16600` Mainnet / `1` TN-RT), KristaTech `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) simultaneously defeats Nothing-at-Stake equivocation, target-wraparound exploits, local self-forking, IBD ban storms, UTXO micro-payout bloat, and correlated validator/miner deadlocks—while strictly preserving an unconditional `4,200 KRISTA` BFT Masternode finality floor in every confirmed block.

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
[13] KristaTech Core Contributors, *KTIP-0003: PoMPA Weight & Dual Mining*, *KTIP-0006: Model D Network Upgrade*, *KTIP-0010: On-Chain Masternode Activity, Standby Handover & Time-Relaxed Quorums*, and *KTIP-0014: Deterministic Masternodes*, 2026.  
[14] KristaTech Core Contributors, *KTIP-0015: Deterministic Accrued Reward Ledger (`rewarddb`)* and *KTIP-0016: Dead Upgrade Cleanup, 3-Tier Role Separation (`MN / Coin-Lock / Free Entry`), `10 KRISTA` PoW-Lock Deprecation & `45 / 35 / 20` Model D Rebalance*, 2026.  
[15] KristaTech Core Contributors, *MPA Consensus Specification (`doc/MPA_Consensus.md`)* and `src/{kernel,chain,pow,miner,validation_adam,llmq,masternode-payments,main,net_processing}.cpp`, `src/adam/{adam_election,adam_registration}.cpp`, `src/evo/{deterministicmns,rewardledger,sharedmn,sharedmnoffer}.cpp`, `src/rpc/sharedmn.cpp`, `src/consensus/{params.h,upgrades.cpp,adam_state_machine.h,tx_verify.cpp}` (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`), 2026.
