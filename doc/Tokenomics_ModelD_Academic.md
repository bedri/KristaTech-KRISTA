# Option A Model D: Deterministic 128-Bit Emission, Hard Cap Convergence, and Incentive-Compatible Tokenomics in KristaTech

**Protocol Target:** KristaTech Core `v2.1.2.0` (`PROTOCOL_VERSION = 71004`, `UPGRADE_SEGWIT = 1`, `UPGRADE_UTXO_HYGIENE = 1`, `UPGRADE_LLMQ_RECEIPT = 201`, KTIP-0006, KTIP-0010, KTIP-0011, KTIP-0013)  
**Implementation Modules:** `src/masternode.cpp`, `src/masternode-payments.cpp`, `src/llmq.cpp`, `src/chainparams.cpp`, `src/main.cpp`, `src/consensus/params.h`, `src/kernel.cpp`, `src/adam.cpp`  
**Document Classification:** Formal Monetary Economics & Consensus Mechanism Design Specification

---

**Abstract**

Proof-of-Work and Proof-of-Stake blockchains frequently suffer from structural economic instabilities: cliff-edge halving shocks, uneven capital-vs.-labor reward skews that either starve block producers or undermine infrastructure collateral, consensus state divergence under chain reorganizations, and censorship or standby-substitution rent seeking inside committee-based consensus. We formalize **Option A Model D**, the monetary policy, 128-bit integer emission schedule, and multi-agent reward settlement architecture deployed in KristaTech Core `v2.1.2.0` (`PROTOCOL_VERSION = 71004`). Launched cleanly from zero premine (`0 KRISTA` in Genesis and Block `1`), KristaTech initiates gross issuance at `17.00000000 KRISTA` per `30`-second block at Block `2` and applies deterministic `128`-bit fixed-point binary exponentiation (`0.9785` quarterly factor every `259,200` blocks) under a hard cap of `210,000,000 KRISTA`. Crucially, `CMasternode::GetBlockValue` enforces **`L-1` height-pure cumulative cap accounting**—decoupled from mutable global `nMoneySupply` so chain reorganizations remain invariant and burned coins are permanently excised rather than re-minted. We compute exact discrete `128`-bit arithmetic convergence, proving termination at period $p^* = 1010$ (Block `261,792,002`, ~`252.50` 4Q-years) at a cumulative issuance of `204,948,837.15264001 KRISTA` (`97.594684%` of the hard cap), leaving a permanent `5,051,162.84736000 KRISTA` (`2.405316%`) tail buffer. Beginning at Block `200`, Model D deducts a `7.0%` Developer Treasury (`SEC-09`, spendable only under joint ECDSA and `2/3` BFT LLMQ quorum authorization) and splits the `93.0%` net reward into `10%` Passive Masternode, `10%` LLMQ Quorum (`N in {5, 9, 11, 15}` under `UPGRADE_HARDENING_V1`, paying strictly signer-only `"KTLQ"` lag-1 receipt members under `UPGRADE_LLMQ_RECEIPT` [`201` Mainnet, Testnet & Regtest] while keeping `nLlmqWitnessIsolationHeight = 1` malleability immunity), `60%` Equal Active Committee Validators (`4.00%` per solved seat across `15` seats), and `20%` Producer (`17%` Staker + `3%` Coordinator in PoS), while automatically routing unclaimed empty-seat and unsigned-quorum shares `50%` to permanent on-chain burn and `50%` to the Developer Treasury. From `UPGRADE_UTXO_HYGIENE` (`1` Mainnet & Testnet / `777` Regtest), protocol burn routes into zero-UTXO `OP_RETURN <"KTBRN">` scripts, intra-block splits coalesce by `scriptPubKey`, and the `7%` base Developer Treasury settles on a stateless height-pure `2,880`-block (`24h` Mainnet / `20` Testnet / `10` Regtest) epoch schedule. Through six formal theorems, we prove finite discrete convergence, `L-1` burn finality, exact satoshi-level conservation, censorship non-profitability, strict enforcement of the `55.00%` Active Masternode Coordinator VRF floor under `ADAM_FAIR_COORD_V5`, and dual-custody `SEC-09` treasury soundness.

---

## 1. Introduction & Monetary Design Philosophy

Cryptocurrency monetary engineering must simultaneously solve four coupled problems: (1) **credible long-horizon scarcity** resistant to inflation drift and supply-accounting bugs; (2) **smooth issuance decay** avoiding sudden 50% mining-revenue cliffs that induce hash-power capitulation; (3) **multi-role incentive alignment** across full-collateral validators, liquidity stakers, active puzzle solvers, and zero-capital entrants; and (4) **censorship resistance** eliminating financial gain from omitting honest participants or substituting allied standby keys.

Early hybrid networks often faltered on parameter skews: allocating excessive block rewards (`80%–95%`) to passive masternode operators starves active block producers and creates chronic exchange sell pressure, whereas pure step-halving schedules generate sharp fee-market shocks before organic transaction volume matures [1, 2, 3]. Even worse, coupling consensus block subsidy caps to mutable global supply counters (`nMoneySupply`) risks consensus splits during reorganizations and inadvertently re-mints explicitly burned tokens back up to the cap ceiling.

KristaTech Core `v2.1.2.0` (`PROTOCOL_VERSION = 71004`, spanning KTIP-0006, KTIP-0010, KTIP-0011, and deferred KTIP-0013 [14]) addresses these defects through four mutually reinforcing economic primitives:

1. **Zero-Premine Smooth Quarterly Decay & `L-1` Height-Pure Supply Bound:** Gross block issuance begins at `17 KRISTA` at Block `2` (`0 KRISTA` at Genesis and Block `1`) with `-2.15%` quarterly (`259,200`-block) integer decay computed identically across every CPU architecture via `unsigned __int128` fixed-point exponentiation at scale $10^{18}$. Subsidy bounding uses only block height (`L-1`), making supply ceilings immune to reorg ordering and guaranteeing irreversible deflationary burns (**Theorems 1–2**).
2. **Option A Model D Consensus Split, `"KTLQ"` Receipts & `UPGRADE_UTXO_HYGIENE`:** Unified activation at Block `200` (`UPGRADE_MODELD`, `UPGRADE_POMBL`, `UPGRADE_ADAM_V2`, `UPGRADE_POS`, `UPGRADE_STAKE_MIN_DEPTH_V2`) allocates `7%` gross to the Developer Treasury and divides the `93%` net distributable reward into `10%` Passive MN + `10%` LLMQ Quorum + `60%` Equal Validators (`15` seats, `4.00%` each) + `20%` Block Producer (`17%` Staker + `3%` Coordinator in PoS), using satoshi-exact 128-bit arithmetic, `nLlmqWitnessIsolationHeight = 1`, hash-committed `99 B` `"KTLQ"` `OP_RETURN` lag-1 receipts (`UPGRADE_LLMQ_RECEIPT`: `201` Mainnet, Testnet & Regtest) paying strictly `qsigReceipt.nSignerMask` signers, and from `UPGRADE_UTXO_HYGIENE` (`1` Mainnet & Testnet / `777` Regtest) zero-UTXO `OP_RETURN <"KTBRN">` burns, intra-block `scriptPubKey` coalescing, and stateless `2,880`-block (`24h` Mainnet) epoch base treasury settlement (**Theorem 3**).
3. **Anti-Censorship Burn & Capital-Weighted Coordinator Fairness:** Unclaimed seat shares split `50%` to automatic permanent on-chain burn and `50%` to the Developer Treasury—paired with LLMQ `qblockprop` anti-substitution and `5s` primary omission vetoes—rendering validator omission unprofitable (**Theorem 4**). Meanwhile, `ADAM_FAIR_COORD_V5` enforces an exact `>= 55%` Active MN (`4,200 KRISTA`) Coordinator VRF floor over `250 KRISTA` Coin-Lock and `10 KRISTA` PoW-Lock tiers while deterring Sybil collateral fragmentation (**Theorem 5**).
4. **Proof-of-Lock (`PoL`) Staking Boost & Dual-Custody `SEC-09` Treasury Governance:** Canonical time-locked UTXOs receive linear `1x` to `3x` PoL kernel weighting (`GAMMA = 2`, `L_MAX = 50,000`) with `100%` of PoS fees routed symmetrically to stakers, while all Developer Treasury spends require both `DERSIG | LOW_S | STRICTENC` Treasury ECDSA authorization and a `2/3` BFT `BLSDomain::LLMQ_TREASURY` quorum signature over normalized multi-input transactions (**Theorem 6**).

---

## 2. Deterministic 128-Bit Fixed-Point Emission & `L-1` Height-Pure Hard Cap

### 2.1 Zero-Premine Parameterization and Binary Fixed-Point Decay

Under Mainnet chain parameters (`src/chainparams.cpp`), KristaTech configures target block spacing `nTargetSpacing = 30` seconds, yielding `2,880` blocks per day, `259,200` blocks per nominal 90-day quarter (`Q`), `1,036,800` blocks per four-quarter calendar (`4Q`), and `1,051,200` blocks per `365`-day solar year (`365d`). The Mainnet hard cap is fixed at `consensus.nMaxMoneyOut = 210,000,000 * COIN` (`2.1 x 10^16` satoshis, where `COIN = 100,000,000`; Testnet and Regtest use `43,199,500 * COIN`).

Mainnet Genesis (`CreateGenesisBlock(..., 0 * COIN)`) and Block `1` mint `0 KRISTA` (fair launch with zero premine). Starting at height $H = 2$, block subsidy decreases every $B_Q = 259{,}200$ blocks according to period index $p(H) = \lfloor (H - 2) / 259{,}200 \rfloor$ by multiplier $r = 0.9785$ (`-2.15%` decay). To eliminate IEEE-754 floating-point divergence across compilers and hardware, `ComputeDecaySubsidyForPeriod` (`src/masternode.cpp`) performs binary exponentiation strictly in `unsigned __int128` fixed-point arithmetic scaled by $S = 10^{18}$ (`FIXED_SCALE`) with decay numerator $D = 978{,}500{,}000{,}000{,}000{,}000$ (`DECAY_NUM`) and round-to-nearest ties up (`+ S / 2`):

```
Algorithm 1: Height-Pure 128-Bit Fixed-Point Subsidy & Hard Cap Enforcement
Input : Block height nHeight >= 0, consensus.nMaxMoneyOut
Output: CAmount block subsidy in satoshis (0 if hard cap exhausted)

1.  ComputeDecaySubsidyForPeriod(period):
      a. S <- 10^18, D <- 978,500,000,000,000,000
      b. factor <- S, base <- D, exp <- period
      c. while exp > 0 do:
            if (exp & 1) then factor <- (factor * base + S / 2) / S
            exp <- exp >> 1
            if exp > 0 then base <- (base * base + S / 2) / S
      d. rawSubsidy <- (unsigned __int128)(17 * COIN) * factor
      e. return (CAmount)((rawSubsidy + S / 2) / S)

2.  CMasternode::GetBlockValue(nHeight):
      a. maxMoneyOut <- Params().GetConsensus().nMaxMoneyOut
      b. if nHeight < 0 or maxMoneyOut <= 0 then return 0
      c. if nHeight == 0 then return min(17 * COIN, maxMoneyOut)   // Consensus cap guard
      d. if nHeight == 1 then return 0                              // Block 1 = 0 KRISTA
      e. // L-1: Height-pure cumulative subsidy calculation (independent of global nMoneySupply)
         cumEmitted <- (unsigned __int128)(17 * COIN)               // Conservative 17 KRISTA offset
      f. if cumEmitted >= maxMoneyOut then return 0
      g. blocksSinceStart <- nHeight - 2
      h. fullPeriods <- blocksSinceStart / 259200
      i. remBlocks   <- blocksSinceStart % 259200
      j. for p <- 0 to fullPeriods - 1:
            periodSubsidy <- ComputeDecaySubsidyForPeriod(p)
            if periodSubsidy <= 0 then return 0
            cumEmitted <- cumEmitted + (unsigned __int128)periodSubsidy * 259200
            if cumEmitted >= maxMoneyOut then return 0
      k. nSubsidy <- ComputeDecaySubsidyForPeriod(fullPeriods)
      l. if nSubsidy <= 0 then return 0
      m. cumEmitted <- cumEmitted + (unsigned __int128)nSubsidy * remBlocks
      n. if cumEmitted >= maxMoneyOut then return 0
      o. nPriorSupply <- (CAmount)cumEmitted
      p. if nPriorSupply + nSubsidy > maxMoneyOut then return maxMoneyOut - nPriorSupply
      q. return nSubsidy
```

Note a deliberate conservative nuance in Step 2e (`src/masternode.cpp:81`): although Mainnet Genesis mints `0 KRISTA`, `GetBlockValue` initializes `cumEmitted = 17 * COIN` universally across chains (accommodating generic cap guards safely within the `5.05M KRISTA` buffer without touching mutable wallet/supply state). Meanwhile, `ConnectBlock` (`src/main.cpp:2665`) independently tracks active spendable ledger circulation via:
$$\texttt{nMoneySupply} \leftarrow \texttt{nMoneySupply} + (\texttt{nSpendableValueOut}_{128} - \texttt{nValueIn}_{128} - \texttt{nBurnedInBlock}_{128})$$
while enforcing that total new net creation `nMint128 = (nValueOut128 - nValueIn128) + nFees128` strictly satisfies `nMint128 <= CMasternode::GetBlockValue(nHeight) + nFees`.

### 2.2 Formal Convergence and `L-1` Supply Invariance Theorems

**Theorem 1 (Exact Discrete `128`-Bit Convergence, Cutoff Period, and Gap Reserve).** *Under `ComputeDecaySubsidyForPeriod(p)` with `FIXED_SCALE = 10^18`, `DECAY_NUM = 0.9785 * 10^18`, `B_Q = 259,200`, and `S_0 = 17 * COIN = 1,700,000,000` satoshis:*
1. *In exact continuous arithmetic, the infinite geometric series converges to $\Sigma_{\infty}^{\text{cont}} = \frac{17 \cdot 259{,}200}{1 - 0.9785} = 204{,}948{,}837.20930234\text{ KRISTA}$.*
2. *In KristaTech's discrete `128`-bit integer arithmetic, `ComputeDecaySubsidyForPeriod(p)` remains strictly positive for $p \in \{0, \dots, 1009\}$, first truncates to `0` satoshis at period $p^* = 1010$ (Block `261,792,002`, equivalent to `252.50` 4Q-years or `249.04` 365d-years), and sums over $H \ge 2$ to exactly **`204,948,837.15264001 KRISTA`** (`97.594684%` of `210,000,000 KRISTA`), leaving a permanent unmintable gap reserve of **`5,051,162.84736000 KRISTA`** (`2.405316%`), within `< 0.057 KRISTA` of the continuous limit.*

*Proof Sketch.* By direct evaluation of binary exponentiation at scale $S = 10^{18}$, each squaring step introduces rounding error $|\epsilon| \le 0.5 \times 10^{-18}$, keeping `rawSubsidy` monotonically non-increasing until $(1.7 \times 10^9) \cdot 0.9785^p < 0.5$ satoshis. Solving $0.9785^p < (3.4 \times 10^9)^{-1}$ gives $p > \ln(3.4 \times 10^9) / (-\ln 0.9785) \approx 21.947 / 0.021734 \approx 1009.8$; discrete tie-rounding yields $1$ satoshi at $p = 1009$ and hits $0$ identically at $p^* = 1010$ (`H = 2 + 1010 * 259,200 = 261,792,002`). Summing $\sum_{p=0}^{1009} 259{,}200 \cdot s_p$ across all `1010` positive quarters produces exact cumulative issuance `20,494,883,715,264,001` satoshis (`204,948,837.15264001 KRISTA`), differing from $S_0 \cdot B_Q / (1 - r) = 204{,}948{,}837.20930234$ by $0.05666233\text{ KRISTA}$ and leaving `210,000,000 - 204,948,837.15264001 = 5,051,162.84736000 KRISTA` permanently unissued beneath `nMaxMoneyOut`. Even including the `17 KRISTA` `L-1` genesis accounting offset, the cap ceiling is never triggered prior to natural zero decay at $p^* = 1010$. $\blacksquare$

**Theorem 2 (`L-1` Height-Pure Reorg-Invariance and Permanent Burn Non-Reissuance).** *Because `CMasternode::GetBlockValue(H)` depends strictly on block height $H$ and immutable `consensus.nMaxMoneyOut`, (i) every fork or node regardless of tip history or rollback depth agrees identically on block subsidy $G(H)$, and (ii) any tokens burned either via `IsUnspendable()` / `mBurnAddresses` outputs or via Model D unclaimed-share protocol burns (`nBurnedInBlock128`) are permanently subtracted from active circulating supply and can never be re-emitted in subsequent block subsidies.*

*Proof Sketch.* Let two chain branches $B_1, B_2$ converge at height $H$ after experiencing distinct historical `nMoneySupply` trajectories due to differing fee volumes or protocol burns in ancestor blocks `< H`. Algorithm 1 reads neither `nMoneySupply` nor UTXO state; it evaluates a deterministic pure function $G(H) \in \mathbb{Z}_{\ge 0}$ of $H$ and `consensus.nMaxMoneyOut` alone (**i**). Consequently, even when `ConnectBlock` decrements live circulating ledger balance `nMoneySupply` by `nBurnedInBlock128 > 0` (`src/main.cpp:2665`), `GetBlockValue(H)` accounts cumulative gross issuance by height rather than subtracting burned value from `cumEmitted`, ensuring burned satoshis never recreate issuance headroom below `nMaxMoneyOut` (**ii**). $\blacksquare$

**Table 1.** *KristaTech `v2.0.0.1` Multi-Century Supply, Subsidy, and Saturation Milestones (Verified Discrete `128`-Bit Calculation, Mainnet Blocks `>= 2`).*

| Milestone / Horizon | Representative Height (`H`) | Period (`p`) | Gross Block Subsidy (`KRISTA`) | Cumulative Minted (`KRISTA`) | % of `210M` Hard Cap | Cumulative Net Pool (`93%`, excl. `7%` Treasury) |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| **Genesis & Block 1** | `0..1` | `—` | `0.00000000` | `0.00` | `0.00%` | `0.00` |
| **Model D / PoMBL Activation** | `200` | `0` | `17.00000000` | `3,383.00` | `< 0.01%` | `3,146.19` |
| **Early Liquidity (~42 Hours)** | `5,000` | `0` | `17.00000000` | `84,983.00` | `0.04%` | `79,034.19` (`18.82` MNs eq.) |
| **Year 1 End (`4Q` / `365d`)** | `1,036,801` / `1,051,199` | `3` / `4` | `15.92690580` / `15.58447732` | `17,065,278.04` / `17,289,663.35` | `8.13%` / `8.23%` | `15,870,708.58` / `16,079,387.00` |
| **Year 2 End (`4Q`)** | `2,073,601` | `7` | `14.60073543` | `32,709,597.96` | `15.58%` | `30,419,926.10` |
| **Year 3 End (`4Q`)** | `3,110,401` | `11` | `13.38499001` | `47,051,277.31` | `22.41%` | `43,757,687.90` |
| **Year 5 End (`4Q`)** | `5,184,001` | `19` | `11.24876105` | `72,251,545.70` | `34.41%` | `67,193,937.50` |
| **Year 10 End (`4Q`)** | `10,368,001` | `39` | `7.28318415` | `119,031,925.39` | `56.68%` | `110,699,690.61` |
| **Year 20 End (`4Q`)** | `20,736,001` | `79` | `3.05319464` | `168,931,478.74` | `80.44%` | `157,106,275.23` |
| **90% Hard Cap (~29.0 `365d` / 29.4 `4Q` yrs)** | `30,451,596` | `117` | `1.33679875` | `189,000,000.71` | `90.00%` | `175,770,000.66` |
| **95% Hard Cap (~41.2 `365d` / 41.7 `4Q` yrs)** | `43,259,214` | `166` | `0.46083632` | `199,500,000.28` | `95.00%` | `185,535,000.26` |
| **Year 100 End (`4Q`)** | `103,680,001` | `399` | `0.00291219` | `204,914,483.20` | `97.58%` | `190,570,469.38` |
| **Cutoff Horizon (`252.5` `4Q` yrs)** | `261,792,002` | `1010` | `0.00000000` | `204,948,837.15` | `97.59%` | Gap: `5,051,162.85 KRISTA` |

---

## 3. Option A Model D Block Reward Architecture & Exact Satoshi Conservation

### 3.1 Single-Phase Transition (`1..199` Bootstrap $\rightarrow$ Block `200` Unified Activation)

KristaTech splits network lifetime cleanly into two operational epochs without intermediate step-down transitions:

- **Bootstrap Epoch (`Blocks 2..199`):** Proof-of-Work blocks dedicate $T_0 = \lfloor 7G / 100 \rfloor$ (`1.19000000 KRISTA` per block in Period 0) to the Developer Treasury and `100%` of the remaining net pool $R = G - T_0$ (`15.81000000 KRISTA`) to the Classic PoW miner, rapidly seeding distributed coinbase UTXOs toward the `600`-block Mainnet PoS stake maturity threshold (`UPGRADE_STAKE_MIN_DEPTH_V2`, unlocking Block `2+` coinbases at Block `601+`).
- **Maturation Epoch — UTXO Hygiene (`Block 1+`), Option A Model D (`Block 200+`) & `"KTLQ"` Receipts (`Block 201+`):** `UPGRADE_UTXO_HYGIENE` (`"UTXO_Hygiene"`) activates from Height **`1`** on Mainnet and Testnet (**`777`** on Regtest; `nTreasuryPayoutInterval = 240` on Mainnet [`2h`] / `20` Testnet / `10` Regtest), alongside `UPGRADE_ADAPTIVE_POW` (`1` Mainnet/Testnet, `800` Regtest), `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_HARDENING_V1..V4`, `UPGRADE_SEGWIT`, `nAdamCoordWeightV2Height`, `nAdamOpenEntryHeight`, and `nLlmqWitnessIsolationHeight` at Height `1`; `UPGRADE_MODELD`, `UPGRADE_POMBL`, `UPGRADE_ADAM_V2`, `UPGRADE_POS`, `UPGRADE_STAKE_MIN_DEPTH_V2`, and `nTreasuryGovernanceStartHeight` activate simultaneously at Block `200` on Mainnet (`nMaxMoneyOut = 210M`) and Testnet (on Regtest, `UPGRADE_MODELD = 200`, `UPGRADE_POMBL = 300`, `nTreasuryGovernanceStartHeight = 100`), followed by `UPGRADE_LLMQ_RECEIPT` (`"LLMQ_Receipt"`) at unified Block **`201`** across Mainnet, Testnet & Regtest.

### 3.2 Exact Satoshi Partitioning, LLMQ Witness Isolation, and KTDIP3 Routing

In `FillBlockPayee` and `IsBlockPayeeValid` (`src/masternode-payments.cpp`), Option A Model D partitions gross reward $G = \text{GetBlockValue}(H)$ deterministically in satoshis as formalized in Algorithm 2:

```
Algorithm 2: Deterministic Model D Reward Settlement (FillBlockPayee / IsBlockPayeeValid)
Input : Height H >= 200, prev index pindexPrev, flag fPoS, solved miners vSolvedMiners,
        committee vCommitteeMiners (size M = 15), fees nFees, UTXO/KTDIP3 state
Output: Consensus-valid coinbase/coinstake vout distribution conserving exact satoshis

1.  G <- CMasternode::GetBlockValue(H)
2.  T_0 <- GetBlockBaseTreasurySplit(H)             // (H > 1) ? (G * 7 / 100) : 0
3.  R <- G - T_0                                    // 93% Net Distributable Pool
4.  P_MN   <- R * 10 / 100                          // 10% Passive MN Pool
5.  P_LLMQ <- R * 10 / 100                          // 10% LLMQ Quorum Pool
6.  P_part <- R * 60 / 100                          // 60% Cooperative Validators (15 seats)

7.  // 0. Passive Masternode Payment (deterministic VRF modulo sorted DIP3 list)
    winIdx <- GetAdamSeed(pindexPrev).GetUint64(0) % |vActiveMns|
    Emit via AppendDip3OrDirectPayment(pDip3List, winOwner, payee, P_MN)

8.  // 1. LLMQ Quorum Payment (size N in {5, 9, 11, 15} via GetTargetQuorumSize)
    if IsLlmqReceiptRequired(H, pindexPrev) then   // UPGRADE_LLMQ_RECEIPT (201 MN,TN,RT; >= 5 MNs at H-2):
      Verify 99B "KTLQ" OP_RETURN qsigReceipt in txPayee against H-2 DIP3 & H-1 header hash
      Pay P_LLMQ / N strictly to qsigReceipt.nSignerMask signers (rem iff |signers| == N)
      nPaidLlmqTotal <- sum(paid signers)          // missing slots accrue 0 PoSe (Option 1A)
    else if IsLlmqWitnessIsolated(H) then          // Height 1 .. 200 (or < 5 DIP3 MNs):
      Pay all N header-committed quorum members: P_LLMQ / N (+ remainder on last member)
      nPaidLlmqTotal <- P_LLMQ
    else                                           // Historical pre-isolation lag rule:
      Pay prevBlock.vQuorumSig signers only (P_LLMQ / N each, rem iff |signers| == N)
      nPaidLlmqTotal <- sum(paid signers)

9.  // 2. Cooperative Active Validator Seats (Equal Work -> Equal Pay, M = 15)
    nSeatBase <- P_part / M, nSeatRem <- P_part % M
    For each solved seat k in 0 .. |vSolvedMiners| - 1:
      fGiveRem <- (|vSolvedMiners| >= M) && (k + 1 == |vSolvedMiners|)
      amt_k <- nSeatBase + (fGiveRem ? nSeatRem : 0)
      Emit via AppendDip3OrDirectPayment(pDip3List, vSolvedMiners[k], script_k, amt_k)
      nPaidPartTotal <- nPaidPartTotal + amt_k

10. // 3. Producer & Coordinator Remainder Accounting (Coalesced under UPGRADE_UTXO_HYGIENE)
    if fPoS then
      P_coord <- R * 3 / 100                        // 3% PoS Signing Coordinator (5% Pre-Model D)
      Emit Coordinator output P_coord (merged by scriptPubKey with Model D splits; PoS vout[1..k] kept separate)
      Staker retains R - (P_MN + P_LLMQ + P_part + P_coord) + nFees
    else
      PoW Coordinator txNew.vout[0] receives R - (P_MN + P_LLMQ + P_part) + nFees (+ matching splits under hygiene)

11. // 4. Unclaimed Shares & Epoch Base Treasury (UPGRADE_UTXO_HYGIENE: 1 MN/TN, 777 RT)
    nUnclaimed <- (P_part - nPaidPartTotal) + (P_LLMQ - nPaidLlmqTotal)
    nBurn <- nUnclaimed / 2                         // Pre-hygiene: KTburn... P2PKH; Hygiene+: OP_RETURN <"KTBRN"> (0 UTXOs)
    nEpochBase <- IsUtxoHygieneActive(H) ? GetEpochBaseTreasuryPayout(H) : T_0 // I = 240 (2h MN): 0 if H % I != 0, sum over epoch if H % I == 0
    nTreasuryTotal <- nEpochBase + (nUnclaimed - nBurn) // Emitted only when > 0 to DeveloperFundAddress (KTeRC...)
```

**Three-Regime Code-Level Precision on LLMQ Witness Isolation vs. Hash-Committed `"KTLQ"` Receipts & `UPGRADE_UTXO_HYGIENE` (`src/masternode-payments.cpp`, `src/llmq.cpp`):** (a) In historical pre-isolation design notes (`KTIP-0006` draft language), the `10%` LLMQ pool paid only members appearing in disk `prevBlock.vQuorumSig`, forfeiting non-signers to `nUnclaimedPartSplit`. (b) Activating `nLlmqWitnessIsolationHeight = 1` isolated disk `vQuorumSig` as a pure post-hash finality witness ($\ge \lfloor 2N / 3 \rfloor + 1$ BLS signatures) and temporarily paid all $N$ header-committed quorum members deterministically before `UPGRADE_LLMQ_RECEIPT` because P2P `vQuorumSig` subsets (`4/5` vs `5/5`) can diverge across nodes. (c) In **`v2.1.1.0+` (`UPGRADE_LLMQ_RECEIPT`: unified `201` Mainnet, Testnet & Regtest)**, whenever `IsLlmqReceiptRequired` holds (`UPGRADE_LLMQ_RECEIPT`, `IsModelDActive(H-1)`, non-Regtest `(H-1) > nAdamQuorumEnforcementHeight`, and `>= 5` valid DIP3 MNs at `H-2`), block `H` embeds a single `nValue == 0` `OP_RETURN` `"KTLQ"` `99 B` `CQuorumSignature` inside `txPayee` (`vtx[0]` PoW / `vtx[1]` PoS coinstake). Because validation checks `qsigReceipt` exclusively against deterministic `H-2` DIP3 state and `H-1` header hash—without reading `block(H-1)` from disk or `mapQuorumBlockSigs` from RAM—consensus remains 100% immune to witness malleability while enforcing strict signer-only `P_LLMQ / N` payouts (remainder only when `N/N` sign), `50/50` Burn/Treasury forfeiture of unsigned slots, and **`0` LLMQ PoSe penalty (Option `1A`)**. (d) From **`UPGRADE_UTXO_HYGIENE` (`v2.1.2.0`: Mainnet & Testnet `1` / Regtest `777`)**, three UTXO-hygiene primitives take effect: `nBurn` emits to an unspendable `OP_RETURN <"KTBRN">` output (`BuildProtocolBurnScript`, adding `0` UTXOs to `CCoinsViewCache::AddCoin` while deducting permanently via `IsUnspendable()` in `ConnectBlock`/`DisconnectBlock` without double-counting in `GetTransactionBurnAmount`), Model D split payouts (`10%` Passive MN + `10%` LLMQ + `60%` Validators + `3%` PoS Coordinator) coalesce identically by `scriptPubKey` via `CoalescePayments` (folding matching PoW producer payouts into `txNew.vout[0]` while keeping PoS staker `vout[1..k]` separate to preserve `IsValidPoLSelfRenewal` CLTV checks), and base `T_0` withholds on non-epoch heights (`H % I != 0`) and settles deterministically per decay period via `GetEpochBaseTreasuryPayout(H)` on `H % I == 0` (`I = nTreasuryPayoutInterval = 240` blocks = `2h` on Mainnet [first epoch `[2..240]` = `239` blocks = `284.41 KRISTA` since Block `1` has `0` subsidy; full epoch `285.60 KRISTA`], `20` on Testnet, `10` on Regtest) with zero extra DB or undo state, while `nUnclaimedTreasurySplit > 0` continues settling immediately per block.

Additionally, **KTDIP3 Payout Routing (`AppendDip3OrDirectPayment`, `src/masternode-payments.cpp:29–62`)** checks each Masternode's registered `scriptPayout` and operator commission `nOperatorReward` $\in [0, 10{,}000]$ bps:
$$n_{\text{op}} = \left\lfloor \frac{\text{\_\_int128}(A) \cdot n_{\text{OperatorReward}}}{10{,}000} \right\rfloor, \qquad n_{\text{owner}} = A - n_{\text{op}}$$
strictly preserving $n_{\text{op}} + n_{\text{owner}} = A$ whenever `ExtractDestination(scriptOperatorPayout, opDest)` succeeds.

**Theorem 3 (Exact Satoshi Conservation and `128`-Bit Overmint Soundness).** *For every consensus-valid block produced at height $H \ge 200$ under Option A Model D (whether PoW or PoS, for arbitrary quorum size $N \in \{5, 9, 11, 15\}$, arbitrary solved seat count $0 \le k \le 15$, and arbitrary valid operator basis points $0 \le b \le 10{,}000$), the sum of all emitted Treasury, Passive MN, LLMQ, Active Validator, Coordinator, Staker, and Protocol Burn outputs equals `GetExpectedBlockMintLimit(H) + nFees` (`GetBlockValue(H) + nFees` prior to `UPGRADE_UTXO_HYGIENE`, and across every complete `nTreasuryPayoutInterval`-block epoch cumulatively $\sum G(H) + \sum \texttt{nFees}$) to the exact satoshi, while `ConnectBlock`'s `128`-bit mint validation forbids integer wraparound.*

*Proof Sketch.* By Algorithm 2 steps 2–3, $T_0 + R = G$. For PoW blocks, `txNew.vout[0]` receives $R - (P_{\text{MN}} + P_{\text{LLMQ}} + P_{\text{part}}) + \texttt{nFees}$, absorbing any integer-division truncation remainder ($\le 2$ satoshis) from $P_{\text{MN}}, P_{\text{LLMQ}}, P_{\text{part}}$; for PoS blocks, the coinstake producer retains $R - (P_{\text{MN}} + P_{\text{LLMQ}} + P_{\text{part}} + P_{\text{coord}}) + \texttt{nFees}$ by subtracting `totalModelDSplits + nCoordPoSShare + nBlockBaseTreasury` from the staker outputs. Any unpaid balance $(P_{\text{part}} - n_{\text{PaidPart}}) + (P_{\text{LLMQ}} - n_{\text{PaidLlmq}})$ equals $n_{\text{Unclaimed}}$ by definition, and since $n_{\text{Burn}} + (n_{\text{Unclaimed}} - n_{\text{Burn}}) = n_{\text{Unclaimed}}$, every satoshi of $P_{\text{part}} + P_{\text{LLMQ}}$ either pays a solved validator/quorum output (splitting identically via $n_{\text{op}} + (A - n_{\text{op}}) = A$ and summing invariantly under `CoalescePayments`) or enters the Burn/Unclaimed-Treasury outputs (`OP_RETURN <"KTBRN">` zero-UTXO burn once `UPGRADE_UTXO_HYGIENE` activates). Prior to `UPGRADE_UTXO_HYGIENE`, `GetExpectedBlockMintLimit(H) == G(H)` per block; under `UPGRADE_UTXO_HYGIENE`, `GetExpectedBlockMintLimit(H) = R(H) + GetEpochBaseTreasuryPayout(H)` cancels $T_0(H)$ on every non-epoch height ($H \bmod I \ne 0$) and releases $\sum_{h=\max(2, H-I+1)}^{H} T_0(h)$ at $H \bmod I = 0$, so `ConnectBlock` (`src/main.cpp:2456`) validates per-block minting in signed `__int128` without reorg state divergence and cumulative epoch minting sums identically to $\sum G(H) + \sum \texttt{nFees}$ (`max` $\approx 1.7 \times 10^{38}$ vs. max possible cap $2.1 \times 10^{16}$ satoshis, ruling out `int64_t` overflow). $\blacksquare$

**Table 2.** *Exact Model D Period `0..3` & Dynamic LLMQ Per-Member Satoshi Breakdown (Verified Against `src/masternode.cpp` & `src/masternode-payments.cpp`).*

| Emission Pool / Metric | Period `0` (`H: 2..259,201`) | Period `1` (`H: 259,202..518,401`) | Period `2` (`H: 518,402..777,601`) | Period `3` (`H: 777,602..1,036,801`) |
| :--- | :---: | :---: | :---: | :---: |
| **Gross Subsidy $G(H)$** | `17.00000000` | `16.63450000` | `16.27685825` | `15.92690580` |
| **Base Developer Treasury (`7%`, $T_0$)** | `1.19000000` | `1.16441500` | `1.13938007` | `1.11488340` |
| **Net Distributable Pool (`93%`, $R$)** | `15.81000000` | `15.47008500` | `15.13747818` | `14.81202240` |
| **Passive Masternode (`10%` of $R$)** | `1.58100000` | `1.54700850` | `1.51374781` | `1.48120224` |
| **LLMQ Quorum Pool (`10%` of $R$)** | `1.58100000` | `1.54700850` | `1.51374781` | `1.48120224` |
| **$\hookrightarrow$ Per-Member (`N=5` / `N=15`, Period 0)** | `0.31620000` (`0` rem) / `0.10540000` (`0` rem) | *(`N=9`: `0.17566666` + `6` sat rem)* | *(`N=11`: `0.14372727` + `3` sat rem)* | *(Remainder paid on last member)* |
| **Active Validators Total (`60%` of $R$)** | `9.48600000` | `9.28205100` | `9.08248690` | `8.88721344` |
| **$\hookrightarrow$ Per Solved Seat (`15` seats, exact base)** | `0.63240000` (`0` sat rem) | `0.61880340` (`0` sat rem) | `0.60549912` (`+10` sat rem on 15/15) | `0.59248089` (`+9` sat rem on 15/15) |
| **PoW Winner / Coordinator (`20%` + `nFees`)** | `3.16200000` | `3.09401700` | `3.02749566` | `2.96240448` |
| **PoS Staker (`17%` + `nFees`) / PoS Coord (`3%`)** | `2.68770000` / `0.47430000` | `2.62991445` / `0.46410255` | `2.57337132` / `0.45412434` | `2.51804381` / `0.44436067` |

---

## 4. Game-Theoretic Incentive Compatibility, Proportional Capital VRF Floor & `PoL` Staking

### 4.1 Elimination of Censorship, Seat-Dropping, and Standby Substitution Gaming

A central attack surface in committee-based PoW/PoS hybrids is **Coordinator Rent-Seeking**: if a Coordinator electing or proposing block $H$ could redistribute unpaid shares of dropped primary validators to remaining active seats—or freely substitute missing primary seats after timeout $t = 60\text{s}$ with its own Sybil keys to harvest extra shares—rational Coordinators would deliberately stall until `60s`, drop honest peers, and capture their payouts. Model D neutralizes this via simultaneous structural and mechanism-design constraints (`KTIP-0010`):

**Theorem 4 (Strict Non-Profitability of Omission and Opportunistic Standby Substitution).** *Consider any rational Coordinator $\mathcal{C}$ assembling a Model D block at elapsed time $\Delta t$. Assuming at least a `2/3` honest BFT LLMQ majority observing mempool solutions:*
1. *(Zero Redistribution Gain for Dropping Seats)* Leaving an honest validator seat $i$ empty strictly gains $\mathcal{C}$ `0` satoshis in personal block payoff (`+0` Coordinator share; `nUnclaimed` splits `50%` Burn + `50%` Developer Treasury) while exposing $\mathcal{C}$'s proposal to deterministic rejection by the `R35-1 5s` primary omission veto (`mapAdamSolutionFirstSeen >= 5s`).
2. *(Strict Anti-Substitution Protection)* Replacing an honest same-track seat before $\Delta t = 60\text{s}$ fails consensus (`ValidateAdamCommitteeForTime`), and attempting to delay a block until $\Delta t \ge 60\text{s}$ to swap in an allied standby candidate triggers: (a) Coordinator slot loss at $\Delta t = 45\text{s}$ (`ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45`), (b) mandatory deterministic ascending `vStandbyMiners` rank selection (so $\mathcal{C}$ cannot arbitrarily choose a favorite Sybil standby), and (c) LLMQ `qblockprop` veto rejection whenever LLMQ holds a valid cached solution for `vExpectedMiners[i]`.

*Proof Sketch.* For claim (1), by Algorithm 2 lines 9–11, seat $i$'s solved share `nSeatBase` either pays `vExpectedMiners[i]` directly or routes into `nUnclaimed` (`50%` permanent burn, `50%` Treasury); neither the Coordinator's `20%` (`PoW`) / `3%` (`PoS`) payout nor the `17%` Staker share nor any peer's `nSeatBase` ever increases when a seat goes empty (and the `1..14` satoshi remainder `nSeatRem` is explicitly gated on `vSolvedMiners.size() >= M`, actually *penalizing* partial omission). Combined with `mapAdamSolutionFirstSeen` triggering `qblockprop` vetoes for any primary solution cached $\ge 5\text{s}$ prior (`src/net_processing.cpp`), omission yields strictly negative expected payoff. For claim (2), Coordinator exclusivity expires strictly at $\Delta t = 45\text{s}$ (preceding standby handover opening at $\Delta t = 60\text{s}$ by a full `15`-second slot margin), strictly ordered rank indexing rejects skipped standby indices (`trackStandbyIdx <= prevStandbyIdxInTrack[expectedTrack]`), and cached solutions block substitution via `qblockprop`. $\blacksquare$

### 4.2 Exact `55.00%` Active Masternode Coordinator Floor (`ADAM_FAIR_COORD_V5`)

Under Dual-Track ADAM committee election (`src/adam.cpp:1664–1696`), three funded validator classes lock explicit capital to enter Coordinator VRF drawings:
- **Active DIP3 Masternodes (`MN`):** `4,200 KRISTA` collateral (`65` base weight $\approx \sqrt{4200}$, scaled under capital weights `4200 : 250 : 10`).
- **Coin-Lock Validators (`CL`, Track 1B):** `250 KRISTA` locked collateral (`8` Sybil-hardened V2 weight, `250` capital weight).
- **Funded PoW-Lock Miners (`PL`, Track 2A):** `10 KRISTA` locked (`2` Sybil-hardened V2 weight, `10` capital weight).
- **Free Entry Miners (`Track 2C`, `2` seats):** `0 KRISTA` locked (zero Coordinator VRF weight; compete strictly for their `4.00%` participant seat).

Let $n_{\text{MN}}, n_{\text{CL}}, n_{\text{PL}}$ denote pool counts in the election snapshot, giving aggregate locked capital $S_{\text{MN}} = 4200 \cdot n_{\text{MN}}$ and $S_{\text{nonMN}} = 250 \cdot n_{\text{CL}} + 10 \cdot n_{\text{PL}}$. Under `ADAM_FAIR_COORD_V5` (`src/adam.cpp:1668–1696`), whenever both pools are non-empty ($S_{\text{MN}} > 0, S_{\text{nonMN}} > 0$) and non-MN locked capital exceeds the unfloored threshold ($11 \cdot S_{\text{nonMN}} > 9 \cdot S_{\text{MN}}$), `SelectAdamNodes` rescales weights in exact `arith_uint256` precision:
$$w_{\text{MN}} = 4200 \cdot 11 \cdot S_{\text{nonMN}}, \qquad w_{\text{CL}} = 250 \cdot 9 \cdot S_{\text{MN}}, \qquad w_{\text{PL}} = 10 \cdot 9 \cdot S_{\text{MN}}$$

**Theorem 5 (Exact `55%` Active MN Coordinator Floor and Sybil-Splitting Dominance Resistance).** *For all positive pool sizes $(n_{\text{MN}}, n_{\text{CL}}, n_{\text{PL}})$ with $S_{\text{MN}}, S_{\text{nonMN}} > 0$:*
1. *The aggregate Coordinator VRF selection probability assigned to Active Masternodes satisfies $\Pr[\text{Coord} \in \text{MN}] \ge \frac{11}{20} = 55.00\%$, attaining `55.00%` identically whenever $11 S_{\text{nonMN}} > 9 S_{\text{MN}}$, while simultaneously preserving exact `25 : 1` per-node weight parity between `250 KRISTA` Coin-Lock and `10 KRISTA` PoW-Lock nodes.*
2. *Splitting `4,200 KRISTA` into fractional lower tiers (`16` Coin-Locks costing `4,000 KRISTA` or `420` PoW-Locks costing `4,200 KRISTA`) can never surpass whole-MN capital weight efficiency per KRISTA (`4200 : 250 : 10`) in `nReward` Coordinator share and is strictly dominated once the `55%` floor binds ($11 S_{\text{nonMN}} > 9 S_{\text{MN}}$), where MN capital earns higher Coordinator expected weight per coin locked than fragmented Coin-Lock or PoW-Lock entries.*

*Proof Sketch.* Total system Coordinator weight is $W_{\text{tot}} = n_{\text{MN}} w_{\text{MN}} + n_{\text{CL}} w_{\text{CL}} + n_{\text{PL}} w_{\text{PL}}$. When $11 S_{\text{nonMN}} \le 9 S_{\text{MN}}$, weights remain unscaled (`4200 : 250 : 10`), so $\frac{S_{\text{MN}}}{S_{\text{MN}} + S_{\text{nonMN}}} \ge \frac{S_{\text{MN}}}{S_{\text{MN}} + (9/11) S_{\text{MN}}} = \frac{11}{20} = 0.55$. When $11 S_{\text{nonMN}} > 9 S_{\text{MN}}$, substitution gives:
$$n_{\text{MN}} w_{\text{MN}} = 11 \cdot S_{\text{MN}} \cdot S_{\text{nonMN}}, \qquad n_{\text{CL}} w_{\text{CL}} + n_{\text{PL}} w_{\text{PL}} = 9 \cdot S_{\text{MN}} \cdot S_{\text{nonMN}}$$
yielding exact ratio $\frac{11 S_{\text{MN}} S_{\text{nonMN}}}{(11 + 9) S_{\text{MN}} S_{\text{nonMN}}} = \frac{11}{20} = 55.00\%$ (**1**). Furthermore, $w_{\text{CL}} / w_{\text{PL}} = (250 \cdot 9 S_{\text{MN}}) / (10 \cdot 9 S_{\text{MN}}) = 25 : 1$, preserving proportional locked-capital parity across non-MN tracks. Because $\frac{w_{\text{MN}}}{4200} = 11 S_{\text{nonMN}} > 9 S_{\text{MN}} = \frac{w_{\text{CL}}}{250} = \frac{w_{\text{PL}}}{10}$ whenever the floor triggers, one KRISTA committed as an Active MN yields $\frac{11 S_{\text{nonMN}}}{9 S_{\text{MN}}} > 1$ times the Coordinator selection weight of one KRISTA split into `250 KRISTA` Coin-Locks or `10 KRISTA` PoW-Locks, defeating Coordinator Sybil splitting (**2**). *(Note: Track quota competition for active validator seats [`8` MN vs. `2` CL vs. `3` Funded PoW vs. `2` Free] remains additionally governed by per-track seat caps and puzzle solve latency.)* $\blacksquare$

### 4.3 `PoL (1x–3x)` Proof-of-Lock Staking & Symmetric Fee Routing

Under `UPGRADE_POMBL` and `UPGRADE_FAIRNESS`, KristaTech simplifies consensus staking by retaining strictly liquid **Proof-of-Stake (`PoS`)** and time-locked **Proof-of-Lock (`PoL`)** (explicitly pruning legacy voluntary `PoB 6x` burn-staking and `PoM 1.25x` multipliers in `PROTOCOL_VERSION = 71001`). In `CalculateMPAWeight` (`src/kernel.cpp:603–645`), an eligible UTXO of value $A$ with remaining block-height CLTV/CSV lock $L > 0$ achieves integer kernel weight:
$$W_{\text{PoL}}(A, L) = A + \left\lfloor \frac{\text{\_\_int128}(A) \cdot \Gamma \cdot \min(L, L_{\max})}{L_{\max}} \right\rfloor, \qquad \Gamma = 2, \; L_{\max} = 50{,}000\text{ blocks}$$
delivering a bounded linear multiplier from `1.00x` ($L = 0$) up to **`3.00x`** ($L \ge 50{,}000$ blocks, $\approx 17.36$ days at `30s` blocks). `IsValidPoLSelfRenewal` (`src/kernel.cpp:587–601`) enables compounding PoS coinstake renewals on canonical CLTV locks (`0 < lockTime < 500,000,000`) as long as `vout[1]` reproduces `prevout.scriptPubKey` identically with `vout[1].nValue >= prevout.nValue`, while `nStakeMinDepthV2 = 600` blocks (`30` on Testnet) blocks rapid stake-grinding bounces. Moreover, **`100%` of PoS transaction fees `nFees`** flow directly to the Staker (zero fee burn), aligning PoS block packing with mempool fee demand.

**Table 3.** *Model D Five-Class Participant Economic, Capital-Weight, and Reward Alignment Matrix.*

| Participant Class | Minimum Capital Lock | Committee Quota / Quorum Access | Reward Entitlement (% of `93%` Net $R$) | Governance / Consensus Obligation |
| :--- | :---: | :--- | :--- | :--- |
| **Active DIP3 Masternode** | `4,200 KRISTA` (collateral outpoint) | Up to `8/15` ADAM seats; `<= N` LLMQ priority; `>= 55%` Coord VRF floor | `10%` Passive MN + `10%` LLMQ (`10%/N` each) + up to `32%` Validators (`8 x 4%`) + VRF Coord | `blsPoP` registration, PoSe uptime, `2/3` BFT LLMQ signing (`4-of-5`..`11-of-15`) |
| **PoS / PoL Staker** | Any `600`-conf liquid or CLTV UTXO | PoS slot forging (`nTimeSlotLength = 15s`) | **`17%` of $R$ + `100%` of PoS `nFees`** (`1x` PoS; `1x..3x` linear PoL lock boost) | Kernel stake proof + `vAdamCoordinatorSig` coordination (`3%` to Coordinator) |
| **Coin-Lock Miner (Track 1B)** | `250 KRISTA` (`coin-lock-miner` script) | `2/15` ADAM seats (`+` max `1` LLMQ deficit standby) | `4.00%` per solved seat + PoW/PoS Coord VRF (`250` capital weight, `25:1` vs. PL) | Active registration window (`2880` blk Mainnet / `100` Testnet) + V4 `blsPoP` |
| **PoW-Lock Miner (Track 2A)** | `10 KRISTA` (`pow-miner` script) | `3/15` ADAM seats (`+` max `3` LLMQ deficit standby) | `4.00%` per solved seat + PoW/PoS Coord VRF (`10` capital weight) | On-chain X11KVS-committed PoW ticket + registration renewal |
| **Free Entry Miner (Track 2C)** | `0 KRISTA` (`zero-coin`) | `2/15` open ADAM seats | Exact **`4.00%` (`0.6324 KRISTA` in P0)** Equal Work -> Equal Pay; `0` Coord weight | Accessible zero-barrier CPU/GPU decentralization rail (`v2.0.0.1` open entry) |

---

## 5. Developer Treasury Governance (`SEC-09`), Collateral Equilibrium & Security Budget

### 5.1 Dual-Custody Multi-Input Treasury Authorization (`SEC-09`)

Starting at `nTreasuryGovernanceStartHeight` (`200` on Mainnet & Testnet, `100` on Regtest), the `7.0%` base Developer Treasury and the Treasury half (`50%`) of unclaimed Model D shares accrue on-chain at `Params().DeveloperFundAddress()` (`KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP` on Mainnet). To ensure neither a compromised foundation key nor an unconsented validator clique can unilaterally siphon ecosystem reserves, `VerifyDeveloperFundInput` (`src/main.cpp:1775–1875`) enforces dual cryptographic custody:

```
Algorithm 3: Dual-Custody SEC-09 Developer Treasury Verification (VerifyDeveloperFundInput)
Input : Spending tx, input index nIn, prevScriptPubKey, spendHeight, pindexPrev, CoinsView
Output: Boolean valid / DoS rejection code

1.  if prevScriptPubKey != devFundCanonicalScript then
      Check ExtractDestinations for non-canonical devFund reuse -> reject if found
      return true (non-treasury UTXO)
2.  if spendHeight < consensus.nTreasuryGovernanceStartHeight then
      abort(DoS 100, "bad-txns-spend-devfund-early")
3.  Parse strict 3-push scriptSig: [<ecdsaSig>, <pubKey>, <qsig>]
    (missing pushes -> "bad-txns-missing-quorum-sig"; count != 3 -> "bad-txns-malformed-quorum-sig")
4.  Deserialize qsig into llmq::CQuorumSignature (0x02 compact 99B or 0x03 hybrid bootstrap; no embedded blockHash)
5.  Resolve quorum <- llmq::GetActiveQuorum(spendHeight, pindexPrevSpend, &view)
6.  // Multi-input canonical sighash normalization:
    Construct copy txTmp(tx):
      For EVERY idx in 0 .. txTmp.vin.size() - 1 spending devFundCanonicalScript:
        Strip 3rd push (<qsig>), leaving strictly [<ecdsaSig>, <pubKey>]
    txHash <- txTmp.GetHash()
7.  if !qsig.Verify(txHash, quorum, pindexPrevSpend, BLSDomain::LLMQ_TREASURY, spendHeight) then
      abort(DoS 100, "bad-txns-invalid-quorum-sig")   // Strict 2/3 BFT floor(2N/3)+1 BLS check via GetQuorumThreshold(quorum.members.size())
8.  CheckSignatureEncoding(<ecdsaSig>, DERSIG | LOW_S | STRICTENC)
9.  Verify CScriptCheck of [<ecdsaSig>, <pubKey>] against P2PKH(consensus.strTreasuryPubKey)
```

**Theorem 6 (Dual-Custody Non-Unilateral Treasury Soundness under `SEC-09`).** *No UTXO held at `Params().DeveloperFundAddress()` can be spent unless: (i) chain height satisfies $H \ge \texttt{nTreasuryGovernanceStartHeight}$, (ii) the holder of `strTreasuryPubKey` signs every spent UTXO under strict `DERSIG | LOW_S | STRICTENC` ECDSA rules, AND (iii) a strict `2/3` BFT supermajority ($\lfloor 2N / 3 \rfloor + 1 \in \{4, 7, 8, 11\}$) of the active LLMQ quorum signs `txTmp.GetHash()` in domain `BLSDomain::LLMQ_TREASURY`—with multi-input normalization eliminating cross-input malleability.*

*Proof Sketch.* Condition (i) is enforced directly by step 2 (`bad-txns-spend-devfund-early`). Even if an adversary compromises the Foundation key `strTreasuryPubKey`, forging or omitting the 3rd `scriptSig` push `<qsig>` fails steps 3–7 (`bad-txns-missing-quorum-sig` or `bad-txns-invalid-quorum-sig`), requiring BLS12-381 pairing aggregation across $\ge \lfloor 2N/3 \rfloor + 1$ honest active Masternode operators isolated in `BLSDomain::LLMQ_TREASURY`. Conversely, even if a rogue $2/3$ LLMQ cabal signs an arbitrary `txTmp.GetHash()`, `CScriptCheck` (step 9) overrides the execution target to `GetScriptForDestination(treasuryKey.GetID())` and rejects without a valid `strTreasuryPubKey` ECDSA signature (**ii, iii**). Stripping `<qsig>` uniformly across all treasury co-inputs (step 6) ensures every `txTmp` hash signed by the quorum binds identically to all outputs, locktimes, and non-witness inputs without cyclic self-referential hashing. $\blacksquare$

### 5.2 Collateral Lockup Equilibrium & Long-Tail Fee Transition

Fixing Masternode collateral at a flat **`4,200 KRISTA`** (`GetMasternodeNodeCollateral`) paired with `17 KRISTA` Period-0 emission balances rapid decentralization against liquidity absorption:
- **Bootstrap Quorum Capacity:** By Block `200`, `3,383 KRISTA` gross (`3,146.19` net) is issued; by Block `5,000` (~42 hours), cumulative issuance reaches **`84,983 KRISTA`** (`79,034.19 KRISTA` net), theoretically supporting **`18.82` Masternodes**—roughly `3.76x` the `5`-node baseline LLMQ quorum and `2.35x` the `8`-seat Model D MN quota.
- **Dynamic Quorum Scaling:** As active MNs pass `<25` (`N = 5`), `25–49` (`N = 9`, locking `105k–205.8k KRISTA`), `50–99` (`N = 11`, locking `210k–415.8k KRISTA`), and `>= 100` (`N = 15`, locking `>= 420k KRISTA`), supply lockup organically tightens exchange float during high growth.
- **Smooth Fee-Market Transition:** Unlike Bitcoin's discrete 4-year halvings [1], KristaTech's `-2.15%` quarterly decay produces predictable `~8.33%` annualized emission contraction over `45+` active years (reaching `90%` cap at Year `~29`, `95%` at Year `~41`, and still emitting positive satoshis out to Period `1009`), backed by `5,051,162.85 KRISTA` of unminted cap headroom and symmetric PoS fee routing (`100%` `nFees` to Staker).

**Table 4.** *Comparative Monetary Architecture: Bitcoin vs. Dash vs. KristaTech Pre-Model D Legacy vs. KristaTech Option A Model D.*

| Economic Parameter | Bitcoin (BTC) | Dash (DASH) | KristaTech Legacy Concept | KristaTech Option A Model D (`v2.1.2.0`) |
| :--- | :--- | :--- | :--- | :--- |
| **Hard Cap** | `21,000,000 BTC` | `~18,900,000 DASH` | `100,000,000 KRISTA` | **`210,000,000 KRISTA`** (`204.95M` asymptote, `5.05M` buffer) |
| **Premine** | `0 BTC` | `0 DASH` (instamine controversy) | Dummy/Legacy `5M` draft | **`0 KRISTA`** (Genesis & Block 1 = `0 KRISTA`) |
| **Decay Mechanics** | `-50%` cliff / `4` yrs | `-7.14%` annual decay | `-5%` period decay | **`-2.15%` quarterly** (`259,200` blk, `128`-bit `L-1` pure) |
| **Treasury & Burn** | None | `10%` Superblock (`5%` eff. split) | Fixed/none | **`7%` Dev Treasury (`2h` / `240`-blk epoch, `SEC-09`) + Zero-UTXO `OP_RETURN` Burn** |
| **Collateral Tiers** | None | `1,000 DASH` | `250 KRISTA` | **`4,200` MN / `250` Coin-Lock / `10` PoW-Lock / `0` Free Entry** |
| **Block Split Stability** | `100%` PoW Miner | `47.5%` MN / `47.5%` Miner | `95%` MN / `5%` Miner (skewed) | **`10%` MN + `10%` LLMQ + `60%` Validators + `20%` Prod (`17/3` PoS)** |

---

## 6. Deferred Shared Masternode Roadmap (`KTIP-0013` Rev 2), Trade-Offs & Conclusion

### 6.1 `KTIP-0013` Rev 2 Post-Maturity Shared Masternodes (`UPGRADE_SHARED_MN`)

Because KristaTech already offers low-capital rails natively (`PoS`/`PoL`, `250 KRISTA` Coin-Lock, `10 KRISTA` PoW-Lock, and `0 KRISTA` Free Entry), **Shared Masternodes (`KTIP-0013` Rev 2)** are intentionally deferred as a post-maturity upgrade (`UPGRADE_SHARED_MN`) once KRISTA appreciation makes `4,200 KRISTA` single-owner collateral restrictive. When activated, `CProRegTx` v3 and `CProUpRegTx` v3 allow a `4,200 KRISTA` Taproot (`kt1p...`, `OP_1 <32B>`) collateral outpoint to route owner rewards across `1..5` standard co-owner `vPayees` (`MAX_SHARED_MN_PAYEES = 5`, `MIN_SHARED_MN_SHARE_BPS = 2,000` = `20%` / `840 KRISTA` min stake, exact sum `10,000` bps) via `128`-bit deterministic consensus settlement (folding `<= 4`-satoshi remainders and late-tail dust cleanly into `vPayees[0]`), bounding Model D block fan-out to at most `70` MN outputs (`N = 5`) and `120` MN outputs (`N = 15`) across `10%` Passive, up to `32%` Validators (`8 x 4%`), and `10%` LLMQ pools (vs. `294`/`504` under `21` payees). `KTIP-0013` explicitly distinguishes **Stage A** (consortium/DAO pools using existing `SegWit + Taproot + OP_CHECKSIGADD + CSV + PSBT`) from **Stage B** (trustless anonymous pools, which additionally require audited `BIP327 MuSig2` and output-constraining covenants atop KristaTech's active BIP-141 non-malleable `txid` layer).

### 6.2 Engineering Trade-Offs & Conclusion

Three explicit design trade-offs merit candid academic documentation:
1. **Exogenous Time-Schedule Inelasticity:** Fixed `-2.15%` quarterly emission does not contract or expand algorithmically with short-term demand spikes; instead, price discovery, dynamic `4,200 KRISTA` collateral lockups, and automatic `50%` unclaimed-share burns provide the primary endogenous sinks.
2. **Witness-Isolated Hash-Committed `"KTLQ"` Signer-Only LLMQ Payouts (`Option 1A`):** Before `UPGRADE_LLMQ_RECEIPT` (`v2.1.1.0`), `nLlmqWitnessIsolationHeight = 1` paid all $N$ quorum members identically so `4/5` vs `5/5` witness subsets could never split the chain; from `UPGRADE_LLMQ_RECEIPT` (`201` unified across Mainnet, Testnet & Regtest [originally `202` Mainnet in `v2.1.1.0`]), committing the `99 B` `"KTLQ"` `OP_RETURN` receipt inside `txPayee` (`ComputeModelDLlmqPayments`) preserves complete witness-malleability immunity while restoring strict `10%/N` signer-only payout and `50/50` Burn/Treasury forfeiture for free-riding non-signers, keeping `0` LLMQ PoSe penalty (`Option 1A`) alongside `M-4` PoSe penalties on missed coordinators and displaced silent committee seats.
3. **Post-Maturity `Stage B` Deferred Primitives:** Although `v2.1.2.0` (`71004`, `UPGRADE_SEGWIT = 1`) preserves full BIP-141/144 `txid` non-malleability alongside Native Taproot, `KTIP-0013` intentionally withholds anonymous Stage B shared pools until audited `BIP327 MuSig2` session coordination and output-constraining covenants (`OP_CTV` / MESCAL covenants) mature.

**Conclusion.** Option A Model D establishes a formally verified, integer-exact monetary foundation for KristaTech `v2.1.2.0`: zero-premine fair launch, deterministic `128`-bit quarterly decay terminating naturally at $p^* = 1010$ (`204.95M` asymptote beneath `210M`), `L-1` height-pure burn irreversibility, censorship-proof `50/50` burn/treasury handling with witness-isolated `"KTLQ"` lag-1 signer-only LLMQ accountability (`UPGRADE_LLMQ_RECEIPT`), zero-UTXO `OP_RETURN <"KTBRN">` burns, intra-block `scriptPubKey` coalescing, and stateless `240`-block (`2h` Mainnet) epoch base treasury settlement (`UPGRADE_UTXO_HYGIENE`), provable `55.00%` Active MN Coordinator weight enforcement under `ADAM_FAIR_COORD_V5`, `1x–3x` `PoL` time-lock alignment, and `2/3` BFT `SEC-09` multi-input treasury custody.

---

## References

[1] S. Nakamoto, "Bitcoin: A Peer-to-Peer Electronic Cash System," Whitepaper, 2008.  
[2] E. Duffield and D. Diaz, "Dash: A Payments-Focused Cryptocurrency," Whitepaper, 2014–2018.  
[3] S. King and S. Nadal, "PPCoin: Peer-to-Peer Crypto-Currency with Proof-of-Stake," 2012.  
[4] M. Carlsten, H. Kalodner, S. M. Weinberg, and A. Narayanan, "On the Instability of Bitcoin Without the Block Reward," *Proc. ACM CCS*, pp. 154–167, 2016.  
[5] I. Eyal and E. G. Sirer, "Majority Is Not Enough: Bitcoin Mining Is Vulnerable," *Communications of the ACM*, vol. 61, no. 7, pp. 95–102, 2018.  
[6] Y. Kwon et al., "Be Selfish and Avoid Dilemmas: Fork After Withholding (FAW) Attacks on Bitcoin," *Proc. ACM CCS*, pp. 195–209, 2017.  
[7] P. Daian et al., "Flash Boys 2.0: Frontrunning in Decentralized Exchanges, Miner Extractable Value, and Consensus Instability," *Proc. IEEE Symposium on Security and Privacy (S&P)*, pp. 910–927, 2020.  
[8] P. Wuille, J. Nick, and A. Towns, "BIP-341: Taproot: SegWit version 1 spending rules," *Bitcoin Improvement Proposals*, 2020.  
[9] D. Boneh, M. Drijvers, and G. Neven, "Compact Multi-Signatures for Smaller Blockchains," *Proc. ASIACRYPT*, LNCS vol. 11273, pp. 435–464, 2018.  
[10] T. Roughgarden, "Transaction Fee Mechanism Design," *ACM SIGecom Exchanges*, vol. 19, no. 1, pp. 52–55, 2021.  
[11] T. Roughgarden, *Twenty Lectures on Algorithmic Game Theory*, Cambridge University Press, 2016.  
[12] G. Bissias et al., "Sybil-Resistant Mixing for Bitcoin," *Proc. WPES*, pp. 149–158, 2014.  
[13] M. Saleh, "Blockchain Without Waste: Proof-of-Stake," *The Review of Financial Studies*, vol. 34, no. 3, pp. 1156–1190, 2021.  
[14] KristaTech Core Contributors, *KTIP-0006 (Model D)*, *KTIP-0010 (Consensus Liveness & Incentives)*, *KTIP-0011 (Sentry & SEC-09 Treasury)*, and *KTIP-0013 Rev 2 (Shared Masternodes)*, 2026.  
[15] KristaTech Core Contributors, *Tokenomics Study (`doc/Tokenomics_Study.md`)*, *Hardcap Analysis (`doc/Hardcap_Analysis.md`)*, and `src/{masternode,masternode-payments,chainparams,main,kernel,adam,llmq}.cpp` (`v2.1.2.0`, `PROTOCOL_VERSION = 71004`), 2026.
