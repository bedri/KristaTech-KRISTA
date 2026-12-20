# Option A Model D: Deterministic 128-Bit Emission, Hard Cap Convergence, and Incentive-Compatible Tokenomics in KristaTech

**Protocol Target:** KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`; Consolidated `BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`; KTIP-0006, KTIP-0010, KTIP-0011, KTIP-0013 Rev 3, KTIP-0014, KTIP-0015, KTIP-0016)  
**Implementation Modules:** `src/masternode.cpp`, `src/masternode-payments.cpp`, `src/llmq.cpp`, `src/chainparams.cpp`, `src/main.cpp`, `src/consensus/params.h`, `src/consensus/upgrades.cpp`, `src/consensus/tx_verify.cpp`, `src/validation_treasury.cpp`, `src/kernel.cpp`, `src/adam/adam_election.cpp`, `src/adam/adam_registration.cpp`, `src/evo/deterministicmns.cpp`, `src/evo/rewardledger.cpp`  
**Document Classification:** Formal Monetary Economics & Consensus Mechanism Design Specification

---

**Abstract**

Proof-of-Work and Proof-of-Stake blockchains frequently suffer from structural economic instabilities: cliff-edge halving shocks, uneven capital-vs.-labor reward skews that either starve block producers or undermine infrastructure collateral, consensus state divergence under chain reorganizations, and censorship or standby-substitution rent seeking inside committee-based consensus. We formalize **Option A Model D**, the monetary policy, 128-bit integer emission schedule, strict 3-tier role separation (`KTIP-0016`), Best-Kernel PoS (`STAKE_SCAN_BATCH_SIZE = 256`) + `800 ms` `ThreadPoSCoordAuction` (`ADAM_SLOT_PRIORITY_WINDOW_MS = 2,500 ms`), trustless shared Masternode splitting (`KTIP-0013`, `0xfffffffd` instant cooperative exit, P2P marketplace `shmnoffer`/`shmnjoin`/`shmnocancel`), and deterministic accrued reward ledger (`KTIP-0015`, startup crash-ahead `'U'` undo auto-unwind) deployed in KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) with zero chain reset (Genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` strictly unchanged). Launched cleanly from zero premine (`0 KRISTA` in Genesis and Block `1`), KristaTech initiates gross issuance at `17.00000000 KRISTA` per `30`-second block at Block `2` and applies deterministic `128`-bit fixed-point binary exponentiation (`0.9785` quarterly factor every `259,200` blocks) under a hard cap of `210,000,000 KRISTA`. Crucially, `CMasternode::GetBlockValue` enforces **`L-1` height-pure cumulative cap accounting**—decoupled from mutable global `nMoneySupply` so chain reorganizations remain invariant and burned coins are permanently excised rather than re-minted. We compute exact discrete `128`-bit arithmetic convergence, proving termination at period $p^* = 1010$ (Block `261,792,002`, ~`252.50` 4Q-years) at a cumulative issuance of `204,948,837.15264000 KRISTA` (`97.594684%` of the hard cap), leaving a permanent `5,051,162.84736000 KRISTA` (`2.405316%`) tail buffer. KristaTech consolidates its formal `Consensus::UpgradeIndex` state machine from 15 legacy flags down to **3 canonical epochs**: `BASE_NETWORK` (`ALWAYS_ACTIVE = 0`, activating permanent Block-1 rules including SegWit/Taproot, `OP_CTV` + `MuSig2` + KTDIP3 v3 shared Masternodes, `OP_RETURN <"KTBRN">` zero-UTXO burn, `240`-block epoch base treasury, `HashX11KVS` adaptive registration PoW, KTDIP3 deterministic masternodes, and `rewarddb` accrued settlement), `UPGRADE_MODELD` (Block `200` across Mainnet, Testnet, and Regtest, absorbing PoS/PoL `v12` with Mainnet live PoS at `#602+`, `BIP65` CLTV, Time Protocol v2, P2PKH block signatures, Stake Min Depth v2, `10`-seat ADAM/PoMBL cooperative mining, PoBLS coordinator handover, and KTIP-0016 `45/35/20` economics, with `"KTLQ"` receipts enforcing at Block `202+` on Mainnet [`nPrevHeight > nAdamQuorumEnforcementHeight`] and Block `201+` on Testnet/Regtest, plus height-gated `nAdamEmergencyLivenessHeight = 12165` [`300s` emergency relaxation to `0`] and `nAdamQuorumResilienceHeight = 16600` [LLMQ turnover fallback & inactive/PoSe-banned MN owner exclusion]), and `UPGRADE_TESTDUMMY` (`-1`). Deducting a `7.0%` stateless epoch Base Developer Treasury (`SEC-09`), Model D splits the `93.0%` net pool (`15.81000000 KRISTA`/block in Period 0) into **`45%` Masternode infrastructure** (`10%` Passive MN + `35%` steady-state Signer-Only LLMQ [`M < 25` early-MN ramp-in scales as `35% * max(1, M) / 25` and shifts the remainder `1:1` to ADAM miners] across dynamic `5 -> 9 -> 11 -> 15` quorums with `floor(2N/3)+1` BFT threshold), **`35%` `10`-seat non-MN ADAM Miner Committee** (`5` Coin-Lock `250 KRISTA` [`17.5%`] + `5` Free Entry `0 KRISTA` [`17.5%`] at `3.50%` / `0.55335000 KRISTA` steady-state per solved seat, deprecating `10 KRISTA PoW-Lock`), and **`20%` Producer** (`20%` PoW or `17%` Staker + `3%` PoS Coordinator), routing unclaimed shares `50%` to immediate `OP_RETURN <"KTBRN">` burn and `50%` to Accrued Treasury in `rewarddb` (`4.20000000 KRISTA` Period 0 threshold, `2,880`-block inactivity flush, `259,200`-block dust prune, max `16` flushes/block). Through six formal theorems, we prove finite discrete convergence, `L-1` burn finality, exact satoshi-level conservation across `rewarddb` and epoch buffers, censorship non-profitability under `-5`/`+5` coordinator PoSe fairness, strict 3-tier role separation with `100%` Active Masternode Coordinator sovereignty (`ADAM_MN_COORD_V6`), and dual-custody `SEC-09` treasury soundness.

---

## 1. Introduction & Monetary Design Philosophy

Cryptocurrency monetary engineering must simultaneously solve four coupled problems: (1) **credible long-horizon scarcity** resistant to inflation drift and supply-accounting bugs; (2) **smooth issuance decay** avoiding sudden 50% mining-revenue cliffs that induce hash-power capitulation; (3) **multi-role incentive alignment** across full-collateral finality masternodes, liquidity stakers, dedicated miner-validators, and zero-capital entrants without overlapping committee capture; and (4) **censorship resistance** eliminating financial gain from omitting honest participants or substituting allied standby keys.

Early hybrid networks often faltered on parameter skews: allocating excessive block rewards (`80%–95%`) to passive masternode operators starves active block producers and creates chronic exchange sell pressure, whereas pure step-halving schedules generate sharp fee-market shocks before organic transaction volume matures [1, 2, 3]. Even worse, coupling consensus block subsidy caps to mutable global supply counters (`nMoneySupply`) risks consensus splits during reorganizations and inadvertently re-mints explicitly burned tokens back up to the cap ceiling, while emitting ~25–33 micro-reward coinbase/coinstake UTXOs every 30 seconds bloats `chainstate` by tens of millions of dust entries per year.

KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, spanning KTIP-0006, KTIP-0010, KTIP-0011, active KTIP-0013 Rev 3 [14], KTIP-0014, KTIP-0015, and KTIP-0016) addresses these structural defects through four mutually reinforcing economic primitives:

1. **Zero-Premine Smooth Quarterly Decay & `L-1` Height-Pure Supply Bound:** Gross block issuance begins at `17 KRISTA` at Block `2` (`0 KRISTA` at Genesis and Block `1`) with `-2.15%` quarterly (`259,200`-block) integer decay computed identically across every CPU architecture via `unsigned __int128` fixed-point exponentiation at scale $10^{18}$. Subsidy bounding uses only block height (`L-1`), making supply ceilings immune to reorg ordering and guaranteeing irreversible deflationary burns (**Theorems 1–2**).
2. **Consolidated 3-Epoch State Machine, KTIP-0016 `45/35/20` Split, `"KTLQ"` Receipts & KTIP-0015 `rewarddb`:** Consolidating 15 legacy upgrade flags into **`BASE_NETWORK`** (`0`, Block-1 SegWit/Taproot, `OP_RETURN <"KTBRN">` zero-UTXO burn, `240`-block epoch base treasury, `HashX11KVS` adaptive PoW, KTDIP3, and `rewarddb`) and **`UPGRADE_MODELD`** (`200` on Mainnet, Testnet, and Regtest, with lag-1 `"KTLQ"` receipts auto-activating via `IsModelDActive(nHeight - 1)`), Model D allocates `7%` gross to the Base Developer Treasury and splits the `93%` net pool into **`10%` Passive MN + `35%` Signer-Only LLMQ Quorum + `35%` 10-Seat ADAM Miner Committee (`3.50%` each) + `20%` Block Producer (`17%` Staker + `3%` Coordinator in PoS)**. Deferred MN, LLMQ, ADAM miner, PoS coordinator, and unclaimed-treasury shares accrue deterministically by `scriptPubKey` inside `rewarddb` (`4.20000000 KRISTA` Period 0 threshold, `2,880`-block inactivity flush, max `16` flushes/block), cutting annual UTXO creation by `~85–90%` while preserving exact satoshi conservation (**Theorem 3**).
3. **Anti-Censorship Burn, Option `1A` PoSe Fairness & Strict 3-Tier Role Separation (`0 -> 250 -> 4,200 KRISTA`):** Unclaimed LLMQ and miner shares split `50%` to immediate `OP_RETURN <"KTBRN">` burn and `50%` to Accrued Treasury in `rewarddb`—paired with LLMQ `qblockprop` anti-substitution, `R35-1 5s` primary omission vetoes, and lag-1 `"KTLQ"` `5s` omission vetoes—rendering validator omission unprofitable while awarding `-5` PoSe recovery to `"KTLQ"`/coordinator signers, `+5` PoSe strictly to missed primary coordinators, and `0` PoSe to LLMQ non-signers (**Theorem 4**). Simultaneously, `SelectAdamNodes` enforces strict 3-tier role separation: Masternodes (`4,200 KRISTA`) exclusively handle LLMQ finality, Passive MN payouts, and `100%` PoBLS Coordinator selection (`ADAM_MN_COORD_V6`), while the `10`-seat ADAM miner committee (`5` Coin-Lock `250 KRISTA` + `5` Free Entry `0 KRISTA`, bidirectional spillover, `5 -> 3` threshold relaxation, deprecating `10 KRISTA PoW-Lock`) remains strictly non-MN (**Theorem 5**).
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

Note a deliberate conservative nuance in Step 2e (`CMasternode::GetBlockValue`, `src/masternode.cpp`): although Mainnet Genesis mints `0 KRISTA`, `GetBlockValue` initializes `cumEmitted = 17 * COIN` universally across chains (accommodating generic cap guards safely within the `5.05M KRISTA` buffer without touching mutable wallet/supply state). Meanwhile, `ConnectBlock` (`src/main.cpp`) independently tracks active spendable ledger circulation via:
$$\texttt{nMoneySupply} \leftarrow \texttt{nMoneySupply} + (\texttt{nSpendableValueOut}_{128} - \texttt{nValueIn}_{128} - \texttt{nBurnedInBlock}_{128})$$
while enforcing that total new net creation `nMint128 = (nValueOut128 - nValueIn128) + nFees128` strictly satisfies `nMint128 <= GetExpectedBlockMintLimit(nHeight, &rewardAccounting) + nFees` (Theorem 3).

### 2.2 Formal Convergence and `L-1` Supply Invariance Theorems

**Theorem 1 (Exact Discrete `128`-Bit Convergence, Cutoff Period, and Gap Reserve).** *Under `ComputeDecaySubsidyForPeriod(p)` with `FIXED_SCALE = 10^18`, `DECAY_NUM = 0.9785 * 10^18`, `B_Q = 259,200`, and `S_0 = 17 * COIN = 1,700,000,000` satoshis:*
1. *In exact continuous arithmetic, the infinite geometric series converges to $\Sigma_{\infty}^{\text{cont}} = \frac{17 \cdot 259{,}200}{1 - 0.9785} = 204{,}948{,}837.20930234\text{ KRISTA}$.*
2. *In KristaTech's discrete `128`-bit integer arithmetic, `ComputeDecaySubsidyForPeriod(p)` remains strictly positive for $p \in \{0, \dots, 1009\}$, first truncates to `0` satoshis at period $p^* = 1010$ (Block `261,792,002`, equivalent to `252.50` 4Q-years or `249.04` 365d-years), and sums over $H \ge 2$ to exactly **`204,948,837.15264000 KRISTA`** (`97.594684%` of `210,000,000 KRISTA`), leaving a permanent unmintable gap reserve of **`5,051,162.84736000 KRISTA`** (`2.405316%`), within `< 0.057 KRISTA` of the continuous limit.*

*Proof Sketch.* By direct evaluation of binary exponentiation at scale $S = 10^{18}$, each squaring step introduces rounding error $|\epsilon| \le 0.5 \times 10^{-18}$, keeping `rawSubsidy` monotonically non-increasing until $(1.7 \times 10^9) \cdot 0.9785^p < 0.5$ satoshis. Solving $0.9785^p < (3.4 \times 10^9)^{-1}$ gives $p > \ln(3.4 \times 10^9) / (-\ln 0.9785) \approx 21.947 / 0.021734 \approx 1009.8$; discrete tie-rounding yields $1$ satoshi at $p = 1009$ and hits $0$ identically at $p^* = 1010$ (`H = 2 + 1010 * 259,200 = 261,792,002`). Summing $\sum_{p=0}^{1009} 259{,}200 \cdot s_p$ across all `1010` positive quarters produces exact cumulative issuance `20,494,883,715,264,000` satoshis (`204,948,837.15264000 KRISTA`), differing from $S_0 \cdot B_Q / (1 - r) = 204{,}948{,}837.20930233$ by $0.05666233\text{ KRISTA}$ and leaving `210,000,000 - 204,948,837.15264000 = 5,051,162.84736000 KRISTA` permanently unissued beneath `nMaxMoneyOut`. Even including the `17 KRISTA` `L-1` genesis accounting offset, the cap ceiling is never triggered prior to natural zero decay at $p^* = 1010$. $\blacksquare$

**Theorem 2 (`L-1` Height-Pure Reorg-Invariance and Permanent Burn Non-Reissuance).** *Because `CMasternode::GetBlockValue(H)` depends strictly on block height $H$ and immutable `consensus.nMaxMoneyOut`, (i) every fork or node regardless of tip history or rollback depth agrees identically on block subsidy $G(H)$, and (ii) any tokens burned either via `IsUnspendable()` / `mBurnAddresses` outputs or via Model D unclaimed-share and sub-dust protocol burns (`nBurnedInBlock128`) are permanently subtracted from active circulating supply and can never be re-emitted in subsequent block subsidies.*

*Proof Sketch.* Let two chain branches $B_1, B_2$ converge at height $H$ after experiencing distinct historical `nMoneySupply` trajectories due to differing fee volumes or protocol burns in ancestor blocks `< H`. Algorithm 1 reads neither `nMoneySupply`, `rewarddb`, nor UTXO state; it evaluates a deterministic pure function $G(H) \in \mathbb{Z}_{\ge 0}$ of $H$ and `consensus.nMaxMoneyOut` alone (**i**). Consequently, even when `ConnectBlock` decrements live circulating ledger balance `nMoneySupply` by `nBurnedInBlock128 > 0` (`src/main.cpp`), `GetBlockValue(H)` accounts cumulative gross issuance by height rather than subtracting burned value from `cumEmitted`, ensuring burned satoshis never recreate issuance headroom below `nMaxMoneyOut` (**ii**). $\blacksquare$

**Table 1.** *KristaTech `v2.6.0.0` Multi-Century Supply, Subsidy, and Saturation Milestones (Verified Discrete `128`-Bit Calculation, Mainnet Blocks `>= 2`).*

| Milestone / Horizon | Representative Height (`H`) | Period (`p`) | Gross Block Subsidy (`KRISTA`) | Cumulative Minted (`KRISTA`) | % of `210M` Hard Cap | Cumulative Net Pool (`93%`, excl. `7%` Treasury) |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| **Genesis & Block 1** | `0..1` | `—` | `0.00000000` | `0.00` | `0.00%` | `0.00` |
| **`UPGRADE_MODELD` Activation** | `200` | `0` | `17.00000000` | `3,383.00` | `< 0.01%` | `3,146.19` |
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

### 3.1 Consolidated 3-Epoch State Machine & Single-Phase Transition (`1..199` Bootstrap $\rightarrow$ Block `200` Unified Activation)

In KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, `src/consensus/params.h`, `src/consensus/upgrades.cpp`), the consensus upgrade state machine is consolidated down to **three canonical `Consensus::UpgradeIndex` entries**, splitting network lifetime cleanly into two operational epochs without intermediate step-down transitions or redundant activation flags:

| `Consensus::UpgradeIndex` | Name (`NetworkUpgradeInfo`) | Activation Height (`Mainnet / Testnet / Regtest`) | Consolidated Consensus Scope |
| :--- | :--- | :---: | :--- |
| `BASE_NETWORK` | `"Base"` | `ALWAYS_ACTIVE` (`0`) | Base network + permanent Block-1 rules (`nHeight >= 1` directly): SegWit/Taproot (`BIP-141/143/144/173/341/350`, `NODE_WITNESS`, `wtxid` compact blocks), UTXO Hygiene (`OP_RETURN <"KTBRN">` zero-UTXO burn, `240`-block epoch base treasury [`20` TN / `10` RT], `CoalescePayments`), Adaptive Registration PoW (`HashX11KVS`, `15–19` bit Mainnet / `12–16` Testnet / `8–12` Regtest, `20`-block challenge freshness, `240`-block lease, cap 150), KTDIP3 Deterministic Masternodes (`protx`, BLS12-381), and KTIP-0015 `rewarddb` (`IsRewardLedgerActive`). |
| `UPGRADE_MODELD` | `"ModelD"` | `200 / 200 / 200` | Unified Block-200 Hybrid Transition Epoch absorbing PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2 (`15s` slots), P2PKH block signatures, Stake Min Depth v2 (`600` confs Mainnet $\rightarrow$ PoS live at `#602+`; `30` Testnet; `2` Regtest), `10`-seat ADAM/PoMBL cooperative mining, PoBLS coordinator handover alongside Best-Kernel PoS (`STAKE_SCAN_BATCH_SIZE = 256`), `800 ms` `ThreadPoSCoordAuction`, `2,500 ms` ADAM slot priority, and KTIP-0016 Model D (`45/35/20`, with `M < 25` early-MN LLMQ ramp-in) economics (`nAdamQuorumEnforcementHeight = 200` Mainnet [`0` TN/RT]; `nTreasuryGovernanceStartHeight = 200` MN/TN [`100` RT]). `"KTLQ"` receipts enforce at Block `202+` on Mainnet (`nPrevHeight > nAdamQuorumEnforcementHeight`) and Block `201+` on Testnet/Regtest. Height-gated resilience gates within `UPGRADE_MODELD`: `nAdamEmergencyLivenessHeight = 12165` (`1` TN/RT, `300s` emergency relaxation to `0`) and `nAdamQuorumResilienceHeight = 16600` (`1` TN/RT, LLMQ mid-epoch turnover fallback + inactive/PoSe-banned MN owner exclusion). |
| `UPGRADE_TESTDUMMY` | `"Test_dummy"` | `NO_ACTIVATION_HEIGHT` (`-1`) | Standard test and upgrade harness placeholder. |

*(Historical Evolution Note: Prior releases up to `v2.2.0.0` tracked 7 always-active entries — `UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS` — and 15 granular flags including `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, and `UPGRADE_POMBL`. In `v2.3.1.0`, all 15 non-dummy/non-base branches were folded cleanly into `BASE_NETWORK` and `UPGRADE_MODELD` with zero Mainnet/Testnet consensus drift and zero chain reset.)*

- **Bootstrap Epoch (`Blocks 2..199` under `BASE_NETWORK`):** Proof-of-Work blocks withhold $T_0 = \lfloor 7G / 100 \rfloor$ (`1.19000000 KRISTA` per block in Period 0) toward the stateless `240`-block epoch Base Developer Treasury and pay `100%` of the remaining net pool $R = G - T_0$ (`15.81000000 KRISTA` + `100%` fees) to the Classic PoW miner, rapidly seeding distributed coinbase UTXOs toward the `600`-block Mainnet PoS stake maturity threshold (unlocking Block `2` coinbases at Block `602+`).
- **Unified Maturation Epoch (`Block 200+` `UPGRADE_MODELD` & Mainnet `202+` `"KTLQ"` Receipts):** `UPGRADE_MODELD` activates simultaneously at Block **`200`** across Mainnet (`nMaxMoneyOut = 210M`), Testnet, and Regtest, switching reward distribution to the **KTIP-0016 `45 / 35 / 20` Model D** partition (with `M < 25` early-MN LLMQ ramp-in), while `"KTLQ"` LLMQ receipts are enforced via `IsLlmqReceiptRequired` from Block `202+` on Mainnet (`nPrevHeight > nAdamQuorumEnforcementHeight`) and Block `201+` on Testnet/Regtest.

### 3.2 Exact Satoshi Partitioning, `"KTLQ"` Receipts, KTDIP3 Routing, and KTIP-0015 `rewarddb` Settlement

In `EvaluateBlockModelDSplits`, `ComputeBlockRewardLedgerAccounting`, `FillBlockPayee`, and `IsBlockPayeeValid` (`src/masternode-payments.cpp`) coupled with `CRewardLedgerManager` (`src/evo/rewardledger.cpp`), Option A Model D (`KTIP-0015` + `KTIP-0016`) partitions gross reward $G = \text{GetBlockValue}(H)$ deterministically in satoshis as formalized in Algorithm 2:

```
Algorithm 2: Deterministic KTIP-0016 Model D & KTIP-0015 rewarddb Settlement
Input : Height H >= 200, prev index pindexPrev, flag fPoS, solved non-MN miners vSolvedMiners,
        committee vCommitteeMiners (size M = 10: 5 Coin-Lock + 5 Free Entry), fees nFees,
        UTXO / KTDIP3 / rewarddb state
Output: Consensus-valid coinbase/coinstake outputs + deterministic rewarddb credits/flushes

1.  G <- CMasternode::GetBlockValue(H)
2.  T_0 <- GetBlockBaseTreasurySplit(H)             // (H > 1) ? (G * 7 / 100) : 0
3.  R <- G - T_0                                    // 93% Net Distributable Pool
4.  P_MN   <- R * 10 / 100                          // 10% Passive MN Pool (accrued)
5.  ComputeModelDNetSplits(G, activeMNs, P_MN, P_LLMQ, P_part):
      P_LLMQ_base <- R * 35 / 100                   // Steady-state 35% LLMQ Quorum Pool (accrued)
      P_part_base <- R * 35 / 100                   // Steady-state 35% Non-MN ADAM Miner Pool (10 seats)
      if activeMNs < 25 then                        // MODEL_D_LLMQ_RAMP_MNS = 25 ramp-in
        P_LLMQ <- (P_LLMQ_base * max(1, activeMNs)) / 25
        P_part <- P_part_base + (P_LLMQ_base - P_LLMQ)
      else
        P_LLMQ <- P_LLMQ_base
        P_part <- P_part_base

7.  // 0. Passive Masternode Split (10%, deterministic VRF modulo sorted DIP3 list -> rewarddb)
    winIdx <- GetAdamSeed(pindexPrev).GetUint64(0) % |vActiveMns|
    AppendDip3OrDirectPayment(pDip3List, winOwner, payee, P_MN, vRawCredits)

8.  // 1. Signer-Only LLMQ Quorum Split (35%, N in {5, 9, 11, 15} via GetTargetQuorumSize -> rewarddb)
    if IsLlmqReceiptRequired(H, pindexPrev) then   // IsModelDActive(H-1) & >= 5 MNs at H-2 & non-RT (H-1) > nAdamQuorumEnforcementHeight:
      Verify 99B "KTLQ" OP_RETURN qsigReceipt in txPayee against H-2 DIP3 & H-1 header hash
      Credit P_LLMQ / N strictly to qsigReceipt.nSignerMask signers (rem iff |signers| == N)
      nPaidLlmqTotal <- sum(credited signers)       // 0 PoSe penalty for non-signers (Option 1A); -5 for signers
    else                                            // Height 200 first Model D block or bootstrap (< 5 MNs):
      Credit all N deterministic quorum members: P_LLMQ / N (+ remainder on last member)
      nPaidLlmqTotal <- P_LLMQ

9.  // 2. Cooperative Non-MN ADAM Miner Seats (35%, Equal Work -> Equal Pay, M = 10 -> rewarddb)
    nSeatBase <- P_part / M, nSeatRem <- P_part % M
    For each solved seat k in 0 .. |vSolvedMiners| - 1:
      fGiveRem <- (|vSolvedMiners| >= M) && (k + 1 == |vSolvedMiners|)
      amt_k <- nSeatBase + (fGiveRem ? nSeatRem : 0)
      Credit GetScriptForDestination(vSolvedMiners[k].GetID()) with amt_k into vRawCredits
      nPaidPartTotal <- nPaidPartTotal + amt_k

10. // 3. Unclaimed Shares & Producer / PoS Coordinator Accounting
    nUnclaimed <- (P_part - nPaidPartTotal) + (P_LLMQ - nPaidLlmqTotal)
    nUnclaimedBurn <- nUnclaimed / 2                // Immediate OP_RETURN <"KTBRN"> zero-UTXO burn
    nUnclaimedTreasury <- nUnclaimed - nUnclaimedBurn
    if nUnclaimedTreasury > 0 then Credit DeveloperFundScript with nUnclaimedTreasury into vRawCredits
    if fPoS then
      P_coord <- R * 3 / 100                        // 3% PoS Signing Coordinator -> AppendDip3OrDirectPayment -> vRawCredits
      Staker retains R - (P_MN + P_LLMQ + P_part + P_coord) + nFees immediately in coinstake vout[1..k]
    else
      nProducerAmt <- R - (P_MN + P_LLMQ + P_part) + nFees // 20% PoW Producer + truncation rem + fees (immediate vout[0])
    CoalescePayments(vRawCredits, vCreditedPayments) // Merged by scriptPubKey and committed to rewarddb

11. // 4. KTIP-0015 1-Block-Lag FIFO Flushes, Dust Prunes, & Epoch Base Treasury
    ledgerFlushes <- rewardLedgerManager->SelectFlushesForHeight(H) // From H-1 state; max 16 flushes/block
      // Tier 0: nBalance >= max(0.01 KRISTA, G(max(2,H)) * 21 / 85) (4.20 KRISTA in Period 0) [nFirstCreditHeight ASC]
      // Tier 1: nBalance >= 10,000 sat & dormant >= 2,880 blocks (24h MN) [nLastCreditHeight ASC]
      // Tier 2: 0 < nBalance < 10,000 sat & dormant >= 259,200 blocks (90d MN) -> nTotalDustBurned
    Emit ledgerFlushes.vFlushes (folding matching PoW flush into txNew.vout[0]; PoS vout[1..k] kept separate)
    nEpochBase <- GetEpochBaseTreasuryPayout(H)    // I = 240 (2h MN): 0 if H % I != 0, sum over epoch if H % I == 0
    if nEpochBase > 0 then Emit nEpochBase to DeveloperFundAddress (KTeRC...)
    nProtocolBurn <- nUnclaimedBurn + ledgerFlushes.nTotalDustBurned
    if nProtocolBurn > 0 then Emit nProtocolBurn to OP_RETURN <"KTBRN"> (0 UTXOs)
```

**Three-Mechanism Precision on `"KTLQ"` Receipts, UTXO Hygiene (`BASE_NETWORK`), and KTIP-0015 `rewarddb` (`src/masternode-payments.cpp`, `src/llmq.cpp`, `src/evo/rewardledger.cpp`):**
1. **Witness-Isolated Hash-Committed `"KTLQ"` Receipts:** Because P2P `vQuorumSig` subsets (`4/5` vs. `5/5`) can diverge across nodes, disk `vQuorumSig` serves solely as a post-hash finality witness ($\ge \lfloor 2N/3 \rfloor + 1$ BLS signatures). Whenever `IsLlmqReceiptRequired` holds (`IsModelDActive(H-1)`, non-Regtest `(H-1) > nAdamQuorumEnforcementHeight`, and `>= 5` valid DIP3 MNs at `H-2`, so on Mainnet with `nAdamQuorumEnforcementHeight = 200` the first enforced `vQuorumSig` block `#201` settles via lag-1 `"KTLQ"` at `#202`, while Testnet/Regtest enforce at `#201`), block `H` embeds a single `nValue == 0` `OP_RETURN` `"KTLQ"` `99 B` `CQuorumSignature` inside `txPayee` (`vtx[0]` PoW / `vtx[1]` PoS). Validation checks `qsigReceipt` strictly against deterministic `H-2` DIP3 state and `H-1` header hash without reading `block(H-1)` or RAM caches, preserving 100% malleability immunity while enforcing strict `35% / N` signer-only accrual (`rem` only if `N/N` sign), `50/50` Burn/Treasury forfeiture of unsigned slots, and `0` LLMQ PoSe penalty (**Option `1A`**). On Block `200` or when `< 5` DIP3 MNs exist, `ComputeModelDLlmqPayments` deterministically credits all `N` header-committed quorum members.
2. **UTXO Hygiene & Stateless Epoch Base Treasury (`BASE_NETWORK`, `nHeight >= 1`):** All protocol burns route exclusively to unspendable `OP_RETURN <"KTBRN">` scripts (`BuildProtocolBurnScript`, adding `0` UTXOs to `CCoinsViewCache::AddCoin` while deducting permanently via `IsUnspendable()` in `ConnectBlock`/`DisconnectBlock` without double-counting in `GetTransactionBurnAmount`). Coalescing via `CoalescePayments` merges identical `scriptPubKey` credits before ledger insertion and folds matching scheduled PoW flushes into `txNew.vout[0]` (while preserving PoS staker `vout[1..k]` ordering for `IsValidPoLSelfRenewal` CLTV checks). Meanwhile, base `T_0` withholds on non-epoch heights (`H % I != 0`) and settles deterministically per decay period via `GetEpochBaseTreasuryPayout(H)` on `H % I == 0` (`I = nTreasuryPayoutInterval = 240` blocks = `2h` on Mainnet [first epoch `[2..240]` = `239` blocks = `284.41 KRISTA`; full Period 0 epoch = `285.60 KRISTA`], `20` Testnet, `10` Regtest) with zero extra DB or undo state.
3. **KTIP-0015 Deterministic Accrued Reward Ledger (`rewarddb` / `CRewardLedgerManager`, `nHeight >= 1`):** Rather than minting `~26–29M` small UTXOs per year (`1` Passive MN + up to `15` LLMQ signers + `10` ADAM seats + `1` PoS Coordinator + `1` Unclaimed Treasury per `30s` block, scaling higher under active KTIP-0013 shared pools), `rewarddb` accumulates deferred `scriptPubKey` credits off-`chainstate` and auto-flushes as clean 0-fee coinbase/coinstake UTXOs (`~85–90%` UTXO reduction to a bounded `~3.2–4.2M`/year ceiling). Candidate selection `SelectFlushesForHeight(H)` depends **exclusively on committed state at `H-1`** (`1`-block lag), guaranteeing identical flush sets across PoW miners, PoS stakers, and block validators:
   - **Emission-Scaled Flush Threshold (`GetRewardFlushThreshold`):**
     $$\tau(H) = \max\!\left(\tau_{\text{floor}},\; \left\lfloor \frac{\text{unsigned \_\_int128}(G(\max(2, H))) \cdot 21}{85} \right\rfloor\right), \qquad \tau_{\text{floor}} = 0.01\text{ KRISTA}$$
     yielding **`4.20000000 KRISTA`** throughout Period 0 (`17.00 * 21 / 85 = 4.20`) and scaling down proportionally by `-2.15%` each quarter (`4.10970000 KRISTA` in Period 1), with `RealignThresholdIndex` promoting newly eligible accounts automatically at decay boundaries (`1/10` ratio = `1.70 KRISTA` on Testnet/Regtest).
   - **No-Starvation FIFO & Bounded Per-Block Fan-Out (`16` Max):** Each non-zero account tracks `(nBalance, nFirstCreditHeight, nLastCreditHeight)`, updating `nFirstCreditHeight` *only* on `0 -> >0` transitions (or same-block flush-and-recredit) so continuous earners cannot be starved by newer entrants. **Tier 0** (`nBalance >= tau(H)`, ordered by `nFirstCreditHeight ASC, scriptPubKey ASC`) preempts **Tier 1** (`nBalance >= 10,000` sat and `H - nLastCreditHeight >= 2,880` blocks [`24h` Mainnet; `60` TN / `20` RT], ordered by `nLastCreditHeight ASC, scriptPubKey ASC`) up to `nRewardMaxFlushesPerBlock = 16`. **Tier 2** (`0 < nBalance < 10,000` sat dormant `>= 259,200` blocks [`90d` Mainnet; `1,000` TN / `200` RT]) prunes sub-dust balances directly into the block's single `OP_RETURN <"KTBRN">` output. `ConnectBlock` prepares read-only diffs prior to `UpdateCoins` and commits `CDBBatch` atomically alongside `evodb`, while `VerifyDB` (`fVerifyingBlocks = true`) isolates rollback tests strictly in memory (`mapMemoryVerifyUndos`, restored via `ReloadFromDiskIfDirty()`).

Additionally, **KTDIP3 Payout Routing (`AppendDip3OrDirectPayment`, `src/masternode-payments.cpp`)** checks each Masternode's registered `scriptPayout` and operator commission `nOperatorReward` $\in [0, 10{,}000]$ bps on Passive MN (`10%`), LLMQ (`35%` steady-state), and PoS Coordinator (`3%`) shares prior to `rewarddb` crediting:
$$n_{\text{op}} = \left\lfloor \frac{\text{\_\_int128}(A) \cdot n_{\text{OperatorReward}}}{10{,}000} \right\rfloor, \qquad n_{\text{owner}} = A - n_{\text{op}}$$
strictly preserving $n_{\text{op}} + n_{\text{owner}} = A$ whenever `ExtractDestination(scriptOperatorPayout, opDest)` succeeds, while non-MN ADAM miners (`35%`) accrue directly to `GetScriptForDestination(minerKey.GetID())`.

**Theorem 3 (Exact Satoshi Conservation, `rewarddb` Ledger Invariance, and `128`-Bit Overmint Soundness).** *For every consensus-valid block produced at height $H \ge 200$ under KTIP-0015 & KTIP-0016 Model D (whether PoW or PoS, for arbitrary quorum size $N \in \{5, 9, 11, 15\}$, arbitrary solved non-MN miner seat count $0 \le k \le 10$, and arbitrary valid operator basis points $0 \le b \le 10{,}000$):*
1. *The sum of all outputs emitted in block $H$ (Producer/Staker, scheduled `rewarddb` flushes $F_{\text{flushed}}(H)$, Epoch Base Treasury $T_{\text{epoch}}(H)$, and `OP_RETURN <"KTBRN">` Protocol Burn $n_{\text{UnclaimedBurn}}(H) + B_{\text{dust}}(H)$) equals `GetExpectedBlockMintLimit(H, &rewardAccounting) + nFees` to the exact satoshi, where:*
   $$\texttt{GetExpectedBlockMintLimit}(H) = G(H) - T_0(H) + T_{\text{epoch}}(H) - D_{\text{accrued}}(H) + F_{\text{flushed}}(H) + B_{\text{dust}}(H)$$
2. *Across every prefix $0 \dots H$, ledger state satisfies exact satoshi conservation without inflation leak, deflation leak, or reorg drift:*
   $$\texttt{nMoneySupply}(H) + \text{TotalAccrued}(H) + \text{PendingEpochTreasury}(H) + \sum_{i=0}^{H} \text{ProtocolBurns}(i) \equiv \sum_{i=0}^{H} G(i)$$
   *while `ConnectBlock`'s signed `__int128` mint validation forbids integer wraparound.*

*Proof Sketch.* By Algorithm 2 steps 2–6, $T_0 + R = G$ and for any active KTDIP3 MN count $M$, `ComputeModelDNetSplits` enforces $P_{\text{MN}} + P_{\text{LLMQ}}(M) + P_{\text{part}}(M) = \lfloor 0.1R \rfloor + P_{\text{LLMQ}}(M) + \lfloor 0.35R \rfloor + (\lfloor 0.35R \rfloor - P_{\text{LLMQ}}(M)) = \lfloor 0.1R \rfloor + 2\lfloor 0.35R \rfloor \le 0.8R$ (with $P_{\text{LLMQ}}(M) = \lfloor 0.35R \rfloor$ for $M \ge 25$ and linear ramp $\lfloor \lfloor 0.35R \rfloor \cdot \max(1,M) / 25 \rfloor$ for $M < 25$). By definition of unclaimed shares and Algorithm 2 steps 10–11, total deferred credits inserted into `rewarddb` at height $H$ satisfy $D_{\text{accrued}}(H) = P_{\text{MN}} + n_{\text{PaidLlmq}} + n_{\text{PaidPart}} + \mathbf{1}_{\text{PoS}} P_{\text{coord}} + n_{\text{UnclaimedTreasury}}$, where $n_{\text{PaidLlmq}} + n_{\text{PaidPart}} + n_{\text{UnclaimedTreasury}} + n_{\text{UnclaimedBurn}} = P_{\text{LLMQ}}(M) + P_{\text{part}}(M)$ identically (preserving operator splits via $n_{\text{op}} + (A - n_{\text{op}}) = A$ and summing invariantly under `CoalescePayments`). Substituting into `GetExpectedBlockMintLimit(H) + nFees` yields:
$$(R - P_{\text{MN}} - P_{\text{LLMQ}}(M) - P_{\text{part}}(M) - \mathbf{1}_{\text{PoS}} P_{\text{coord}} + \texttt{nFees}) + F_{\text{flushed}}(H) + T_{\text{epoch}}(H) + (n_{\text{UnclaimedBurn}}(H) + B_{\text{dust}}(H))$$
The first term matches PoW `txNew.vout[0]` (for $\mathbf{1}_{\text{PoS}} = 0$) or PoS coinstake Staker retention (`(G + nFees) - (P_MN + P_LLMQ + P_part + P_coord + T_0)`) to the exact satoshi, absorbing any $\le 3$-satoshi division remainder; the second matches `ledgerFlushes.vFlushes` (whether separate or folded into PoW `vout[0]`); the third matches `GetEpochBaseTreasuryPayout(H)` on $H \bmod I = 0$; and the fourth matches the single `OP_RETURN <"KTBRN">` output (**1**). Summing across $0 \dots H$, every satoshi of $\sum G(i)$ enters either spendable circulation (`nMoneySupply`, since `IsUnspendable()` burns are excluded in `ConnectBlock` `src/main.cpp`), `TotalAccrued` in `rewarddb` ($\sum D_{\text{accrued}} - \sum F_{\text{flushed}} - \sum B_{\text{dust}}$ via `PrepareBlock`/`CommitBlock` in `src/evo/rewardledger.cpp`, protected against unclean shutdown via persisted `'U'` undo auto-unwind), `PendingEpochTreasury` ($\sum T_0 - \sum T_{\text{epoch}}$), or cumulative `ProtocolBurns` ($\sum n_{\text{UnclaimedBurn}} + \sum B_{\text{dust}}$), and all per-block checks run in `128`-bit integer arithmetic (`max` $\approx 1.7 \times 10^{38}$ vs. `nMaxMoneyOut` $= 2.1 \times 10^{16}$ satoshis, ruling out `int64_t` overflow) (**2**). $\blacksquare$

**Table 2.** *Exact KTIP-0016 `v2.6.0.0` Model D (`45/35/20` Steady State `M >= 25`) Period `0..3`, Dynamic LLMQ, and `rewarddb` Breakdown (Verified Against `src/masternode.cpp`, `src/masternode-payments.cpp`, & `src/evo/rewardledger.cpp`).*

| Emission Pool / Metric | Period `0` (`H: 2..259,201`) | Period `1` (`H: 259,202..518,401`) | Period `2` (`H: 518,402..777,601`) | Period `3` (`H: 777,602..1,036,801`) |
| :--- | :---: | :---: | :---: | :---: |
| **Gross Subsidy $G(H)$** | `17.00000000` | `16.63450000` | `16.27685825` | `15.92690580` |
| **Base Developer Treasury (`7%`, $T_0$; `240`-blk epoch)** | `1.19000000` (`285.60`/ep) | `1.16441500` (`279.4596`/ep) | `1.13938007` (`273.4512`/ep) | `1.11488340` (`267.5720`/ep) |
| **Net Distributable Pool (`93%`, $R$)** | `15.81000000` | `15.47008500` | `15.13747818` | `14.81202240` |
| **Passive Masternode (`10%` of $R$, `rewarddb`)** | `1.58100000` | `1.54700850` | `1.51374781` | `1.48120224` |
| **Signer-Only LLMQ Pool (`35%` of $R$ @ `M>=25`, `rewarddb`)** | `5.53350000` | `5.41452975` | `5.29811736` | `5.18420784` |
| **$\hookrightarrow$ Per-Signer (`N=5` / `N=9` / `N=11` / `N=15`)** | `1.10670000` / `0.61483333+3` / `0.50304545+5` / `0.36890000` | `1.08290595` / `0.60161441+6` / `0.49222997+8` / `0.36096865` | `1.05962347+1` / `0.58867970+6` / `0.48164703+3` / `0.35320782+6` | `1.03684156+4` / `0.57602309+3` / `0.47129162+2` / `0.34561385+9` |
| **ADAM Miner Committee (`35%` base of $R$ @ `M>=25`, `10` seats)** | `5.53350000` | `5.41452975` | `5.29811736` | `5.18420784` |
| **$\hookrightarrow$ Per Solved Seat (`3.50%`: `5` CL [`17.5%`] + `5` Free [`17.5%`])** | `0.55335000` (`0` rem) | `0.54145297` (`+5` sat rem) | `0.52981173` (`+6` sat rem) | `0.51842078` (`+4` sat rem) |
| **PoW Producer / Coordinator (`20%` + `nFees`, immediate)** | `3.16200000` | `3.09401700` | `3.02749565` | `2.96240448` |
| **PoS Staker (`17%` + `nFees`, immed.) / PoS Coord (`3%`, `rewarddb`)** | `2.68770000` / `0.47430000` | `2.62991445` / `0.46410255` | `2.57337131` / `0.45412434` | `2.51804381` / `0.44436067` |
| **`rewarddb` Flush Threshold (`max(0.01, G * 21 / 85)`)** | `4.20000000` | `4.10970000` | `4.02134145` | `3.93488260` |

*(Note: When active valid KTDIP3 Masternodes $M < 25$, `ComputeModelDNetSplits` scales $P_{\text{LLMQ}}(M) = \lfloor \lfloor 0.35R \rfloor \cdot \max(1, M) / 25 \rfloor$ and shifts $\lfloor 0.35R \rfloor - P_{\text{LLMQ}}(M)$ 1:1 into ADAM miner seats [Period 0: `68.6%` / `1.08456600` per seat at $M=0..1$, `63.0%` / `0.99603000` at $M=5$, `56.0%` / `0.88536000` at $M=10$, `42.0%` / `0.66402000` at $M=20$]. In the LLMQ per-signer row, `+k` indicates `k` remainder satoshis credited to the final signer **only** when all `N/N` sign.)*

---

## 4. Game-Theoretic Incentive Compatibility, Strict 3-Tier Role Separation & `PoL` Staking

### 4.1 Elimination of Censorship, Seat-Dropping, Standby Substitution, and PoSe Skew (`KTIP-0010` & `KTIP-0016`)

A central attack surface in committee-based PoW/PoS hybrids is **Coordinator Rent-Seeking**: if a Coordinator electing or proposing block $H$ could redistribute unpaid shares of dropped primary validators to remaining active seats—or freely substitute missing primary seats after timeout $\Delta t = 60\text{s}$ with its own Sybil keys to harvest extra shares—rational Coordinators would deliberately stall until `60s`, drop honest peers, and capture their payouts. Model D (`KTIP-0010` + `KTIP-0016`) neutralizes both miner omission and PoSe griefing via simultaneous structural and mechanism-design constraints:

**Theorem 4 (Strict Non-Profitability of Omission, Opportunistic Standby Substitution, and Bounded PoSe Fairness).** *Consider any rational Active Masternode Coordinator $\mathcal{C}$ assembling a Model D block at elapsed time $\Delta t$. Assuming at least a `2/3` honest BFT LLMQ majority observing mempool solutions:*
1. *(Zero Redistribution Gain for Dropping Miner or LLMQ Seats)* Leaving an honest ADAM miner seat $i \in \{0, \dots, 9\}$ empty—or omitting a valid $H-1$ LLMQ signer share—strictly gains $\mathcal{C}$ `0` satoshis in personal block payoff (`+0` Coordinator share; `nUnclaimed` splits `50%` immediate `OP_RETURN <"KTBRN">` Burn + `50%` Accrued Treasury in `rewarddb`) while exposing $\mathcal{C}$'s proposal to deterministic `qblockprop` veto rejection by the `R35-1 5s` primary miner omission veto (`mapAdamSolutionFirstSeen >= 5s`) and the lag-1 `"KTLQ"` `5s` omission veto (for $\Delta t < 90\text{s}$).
2. *(Strict Anti-Substitution Protection & Threshold Relaxation Ordering)* Replacing an honest same-track miner seat before $\Delta t = 60\text{s}$ (`ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS = 60`) fails consensus (`ValidateAdamCommitteeForTime`), and attempting to delay a block until $\Delta t \ge 60\text{s}$ to swap in a standby candidate triggers: (a) Coordinator exclusivity loss at $\Delta t = 45\text{s}$ (`ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45`), (b) mandatory deterministic ascending `vStandbyMiners` rank selection within the same miner track, (c) LLMQ `qblockprop` veto rejection whenever LLMQ holds a valid cached solution for `vExpectedMiners[i]`, and (d) bounded committee threshold relaxation starting only at $\Delta t = 120\text{s}$ (`nAdamThresholdModelD = 5` relaxing by `1` every `60s` down to `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`, `Testnet = 3`; from `nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` Testnet-Regtest, `EMERGENCY_LIVENESS_TIMEOUT_SECS = 300` further relaxes `GetAdamEffectiveThreshold` to `0` at `300s -> 2`, `360s -> 1`, `420s+ -> 0`).
3. *(Option `1A` & KTIP-0016 On-Chain PoSe Isolation)* Because Masternodes are excluded from `vAdamMiners`, standby miner substitution never mutates MN PoSe scores; verified `"KTLQ"` lag-1 signers (`vVerifiedLlmqSigners`) and the active signing Coordinator (`signingCoordKey`) each recover **`-5` PoSe**, LLMQ non-signers incur **`0` PoSe penalty**, and **`+5` PoSe penalty** applies **exclusively** to a missed primary Coordinator replaced on-chain (`missedPrimaryCoordKey`; `nPoseReviveCooldownBlocks = 120` Mainnet / `12` Testnet & Regtest).

*Proof Sketch.* For claim (1), by Algorithm 2 steps 8–10, every unpaid satoshi of $P_{\text{LLMQ}}$ or $P_{\text{part}}$ routes into `nUnclaimed`, splitting `50%` to permanent zero-UTXO Burn and `50%` to Accrued Treasury in `rewarddb`; neither the Coordinator's `20%` (`PoW`) / `3%` (`PoS`) payout nor the `17%` Staker share nor any peer's `nSeatBase` (`3.50%` steady-state) ever increases when a seat goes empty (and the `0..9` satoshi remainder `nSeatRem` is explicitly gated on `vSolvedMiners.size() >= 10`, strictly *penalizing* partial omission). Combined with `mapAdamSolutionFirstSeen` triggering `qblockprop` vetoes for primary miner solutions cached $\ge 5\text{s}$ prior and lag-1 `"KTLQ"` `5s` omission vetoes (`ProcessMessage` `qblockprop` handling in `src/net_processing.cpp`), omission yields strictly negative expected payoff. For claim (2), `Consensus::AdamStateMachine` (`src/consensus/adam_state_machine.h`) enforces strict monotonic phase ordering $45\text{s} < 60\text{s} < 120\text{s} < 300\text{s}$ via `static_assert`: Coordinator exclusivity expires at `45s` (preceding standby handover at `60s` by a `15s` buffer, while threshold relaxation lags until `120s` and emergency liveness until `300s`), strictly ascending rank indexing rejects skipped standby indices (`trackStandbyIdx <= prevStandbyIdxInTrack[expectedTrack]` in `ValidateAdamCommitteeForTime`, `src/adam/adam_election.cpp`), and cached solutions block substitution via `qblockprop`. For claim (3), `CDeterministicMNManager::ProcessBlock` (`src/evo/deterministicmns.cpp`) reads only `signingCoordKey`, `missedPrimaryCoordKey`, and `vVerifiedLlmqSigners`, ensuring transient network jitter penalizes neither honest non-MN miners nor delayed LLMQ signers (whose `35% / N` slot forfeiture already provides the economic incentive). $\blacksquare$

### 4.2 Strict 3-Tier Role Separation (`0 -> 250 -> 4,200 KRISTA`), Exclusive MN Coordinator Sovereignty (`ADAM_MN_COORD_V6`), & `10 KRISTA PoW-Lock` Deprecation

Prior to `v2.3.1.0`, KristaTech operated a 4-tier `15`-seat mixed committee (`8 MN + 2 Coin-Lock + 3 PoW-Lock + 2 Free`) governed by a `55.00%` Coordinator VRF floor (`ADAM_FAIR_COORD_V5`) over `4200 : 250 : 10` capital weights. Under **KTIP-0016 (`v2.3.1.0`–`v2.6.0.0`)**, KristaTech eliminates cross-tier overlap and intermediate `10 KRISTA` fragmentation, enforcing **Strict 3-Tier Role Separation (`0 -> 250 -> 4,200 KRISTA`)** across `src/adam/adam_election.cpp`, `src/adam/adam_registration.cpp`, `src/llmq.cpp`, and `src/consensus/tx_verify.cpp`:

1. **Tier 1 — Active KTDIP3 Masternodes (`4,200 KRISTA` Collateral):** `SelectAdamNodes` (`src/adam/adam_election.cpp`) strictly excludes `masternodeKeys` from `minerPool` (and from `nAdamQuorumResilienceHeight = 16600` Mainnet / `1` Testnet-Regtest, `GetAdamMinerPoolSnapshot` in `src/adam/adam_registration.cpp` excludes inactive/PoSe-banned MN owner keys via `allRegisteredMnOwnerKeys`), so Masternodes never appear in `vAdamMiners` or `vStandbyMiners`. Instead, Masternodes perform exclusively: (i) dynamic `5 -> 9 -> 11 -> 15` BLS12-381 LLMQ signing (`floor(2N/3)+1`, `35%` steady-state net pool [`35% * max(1, M) / 25` when `M < 25` with unused share shifted `1:1` to ADAM miners] signer-only via `"KTLQ"` receipt enforced at `202+` Mainnet / `201+` Testnet & Regtest, with mid-epoch turnover fallback from `16600` topping up valid MNs if snapshot survivors `< 5`), (ii) Passive MN selection (`10%` net pool via `GetModelDPassiveMasternodePayee`), and (iii) **PoBLS Coordinator sequencing**—selected uniformly over matured Active Masternodes (`vrfMaturedKeys`, `ADAM_VRF_KEY_MATURITY = 100` blocks, falling back to all Active MNs only if none are matured) via `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` (`src/adam/adam_election.cpp`), with `>= 45s` XOR-ranked fallback `GetAdamFallbackCoordinatorCandidates` drawn exclusively from Active MNs whenever `>= 2` Active MNs exist (`src/adam/adam_election.cpp`) alongside `800 ms` `ThreadPoSCoordAuction`.
2. **Tier 2 — Coin-Lock Miners (`250 KRISTA` CLTV, `100+` conf inputs, max `1` tx/block, `1` output/tx):** Hold **`5` dedicated seats** (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`, `17.50%` steady-state net pool = `5 * 3.50%` = `2.76675000 KRISTA`/block, `0.55335000 KRISTA`/solved seat in Period 0) inside the **`10`-seat** ADAM miner committee (`ADAM_MODELD_MINERS_COUNT = 10`; `2,880`-block registration period Mainnet / `100` Testnet & Regtest; `AutoRegisterMiner` coordinates submissions via `IsCoinLockStaggerTurn` in `src/miner_autoreg.cpp` and `CWallet::SweepExpiredCoinLockRegistrations` in `src/wallet/wallet.cpp` auto-abandons expired unconfirmed self-send `TX_ADAM_COINLOCK` txs). When `< 5` Active MNs exist during cold-start bootstrap, `ElectQuorumMembers` (`src/llmq.cpp`) guarantees all `1..4` real Active MNs first and caps Coin-Lock LLMQ fallback slots strictly at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` before Bootstrap/Zero-Coin candidates.
3. **Tier 3 — Free Entry Miners (`0 KRISTA`, Adaptive `HashX11KVS` PoW, Always Open):** Hold **`5` permanent permissionless seats** (`ADAM_MODELD_FREE_TRACK_QUOTA = 5`, `17.50%` steady-state net pool = `5 * 3.50%` = `2.76675000 KRISTA`/block, `0.55335000 KRISTA`/solved seat in Period 0) using `HashX11KVS` (`15–19` bit Mainnet / `12–16` Testnet / `8–12` Regtest, `20`-block challenge freshness, `240`-block lease [`50` Testnet/Regtest post-Model D], cap 150). `ElectDualTrackValidators` (`src/adam/adam_election.cpp`) executes **bidirectional spillover**: unused seats in either miner track spill deterministically to the other miner track cleanly up to `10` seats (`2,500 ms` ADAM slot priority protection).
4. **Unconditional Deprecation of `10 KRISTA` Funded `PoW-Lock`:** Non-zero `MatchPoWLockRegistration` outputs are rejected unconditionally with `"bad-txns-powlock-deprecated"` across `CheckTransaction` (`src/consensus/tx_verify.cpp`), mempool (`AcceptToMemoryPoolWorker`), `CheckBlock`, and `ConnectBlock`, retaining `MatchPoWLockRegistration` solely for `0 KRISTA` Free Entry (`IsZeroCoinPoWTransaction`).

**Theorem 5 (Exclusive MN Coordinator Sovereignty, Dual-Track Spillover Invariance, and Anti-Fragmentation Dominance under `ADAM_MN_COORD_V6`).** *For any network state with $n_{\text{MN}}$ Active KTDIP3 Masternodes, $n_{\text{CL}}$ active `250 KRISTA` Coin-Lock miners, and $n_{\text{FE}}$ active `0 KRISTA` Free Entry miners:*
1. *(Exclusive Coordinator & Finality Ownership)* For all $n_{\text{MN}} \ge 1$, the primary PoBLS Coordinator is drawn exclusively and uniformly from matured Active Masternodes ($\Pr[\text{Coord}_{\text{primary}} \in \text{MN}] = 100.00\%$), and for all $n_{\text{MN}} \ge 2$, every $\Delta t \ge 45\text{s}$ fallback Coordinator candidate is strictly an Active Masternode; conversely, Masternodes obtain `0%` of the `35%` `vAdamMiners` pool while non-MN miners obtain `0%` of the `45%` MN pool (`10%` Passive + `35%` steady-state LLMQ when $n_{\text{MN}} \ge 25$, or `35% * max(1, M) / 25` when $5 \le M < 25$) and `0%` of Coordinator rewards (`20%` PoW / `3%` PoS).
2. *(Anti-Fragmentation Dominance & Bounded Cold-Start Quorum)* Splitting `4,200 KRISTA` into `16` Coin-Lock miners (`4,000 KRISTA`) yields `0%` access to MN finality/Coordinator rewards, remains capped at `5` Coin-Lock seats (`17.5%` steady-state pool) whenever $n_{\text{FE}} \ge 5$ via `ElectDualTrackValidators` (preserving `5` Free Entry seats via bidirectional spillover bounded by $M = 10$), and cannot capture $\ge \lfloor 2N/3 \rfloor + 1 = 4$-of-`5` LLMQ control during cold-start fallback ($n_{\text{MN}} < 5$) whenever real MNs or Bootstrap/Zero-Coin candidates fill the remaining slots (`LLMQ_FALLBACK_COIN_LOCK_CAP = 2`).

*Proof Sketch.* By `SelectAdamNodes` (`src/adam/adam_election.cpp`), `minerPool` explicitly filters out `masternodeKeys` (and `GetAdamMinerPoolSnapshot` excludes `allRegisteredMnOwnerKeys` from `nAdamQuorumResilienceHeight = 16600`), and `!masternodeKeys.empty()` branches exclusively to uniform `arith_uint256` modular selection over `drawMns` (`vrfMaturedKeys` if non-empty, else `allMns`) via `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` (falling back to non-MN miners only at cold start when $n_{\text{MN}} = 0$); `GetAdamFallbackCoordinatorCandidates` (`src/adam/adam_election.cpp`) likewise returns strictly non-primary MNs whenever `mnKeys.size() >= 2` (**1**). In `ElectDualTrackValidators` (`src/adam/adam_election.cpp`), `nTakeCoinLock = min(|vCoinLockRanked|, min(5, electCount))` and `nTakeFree = min(|vFreeRanked|, min(5, electCount - nTakeCoinLock))` guarantee all `5` Free Entry seats whenever $n_{\text{FE}} \ge 5$, spilling only unused capacity across tracks up to `electCount <= 10`. Under cold-start LLMQ fallback (`ElectQuorumMembers` in `src/llmq.cpp`), all `1..4` real MNs enter `members` before `appendUpToQuorum(vCoinLockRanked, 0, min(|CL|, 2))`, followed by `vBootstrapRanked` and `vZeroOrUntieredRanked` prior to any overflow Coin-Lock entries—capping Coin-Lock fallback seats at `2 < 4 = GetQuorumThreshold(5)` whenever $\ge 2$ non-CL candidates/MNs exist (**2**). $\blacksquare$

### 4.3 `PoL (1x–3x)` Proof-of-Lock Staking & Symmetric Fee Routing

Under `UPGRADE_MODELD` (Block `200`, absorbing `v12` PoS/PoL, `BIP65` CLTV, and `nStakeMinDepthV2`), KristaTech retains strictly liquid **Proof-of-Stake (`PoS`)** and time-locked **Proof-of-Lock (`PoL`)** (having historically pruned voluntary `PoB 6x` burn-staking and `PoM 1.25x` multipliers in `PROTOCOL_VERSION = 71001`). In `CalculateMPAWeight` (`src/kernel.cpp`), an eligible UTXO of value $A$ with remaining block-height CLTV/CSV lock $L > 0$ achieves integer kernel weight:
$$W_{\text{PoL}}(A, L) = A + \left\lfloor \frac{\text{\_\_int128}(A) \cdot \Gamma \cdot \min(L, L_{\max})}{L_{\max}} \right\rfloor, \qquad \Gamma = 2, \; L_{\max} = 50{,}000\text{ blocks}$$
delivering a bounded linear multiplier from `1.00x` ($L = 0$) up to **`3.00x`** ($L \ge 50{,}000$ blocks, $\approx 17.36$ days at `30s` blocks). `IsValidPoLSelfRenewal` (`src/kernel.cpp`) enables compounding PoS coinstake renewals on canonical CLTV locks (`0 < lockTime < 500,000,000`) as long as `vout[1]` reproduces `prevout.scriptPubKey` identically with `vout[1].nValue >= prevout.nValue`, while `nStakeMinDepthV2 = 600` blocks (`30` on Testnet, `2` on Regtest; unlocking Block `2` coinbases at `#602+`, scanned via `STAKE_SCAN_BATCH_SIZE = 256` Best-Kernel selection) blocks rapid stake-grinding bounces. Moreover, **`100%` of PoS transaction fees `nFees`** flow directly to the Staker (zero fee burn), aligning PoS block packing with mempool fee demand.

**Table 3.** *KTIP-0016 Strict 3-Tier Role Separation + Staker Economic & Consensus Alignment Matrix (`10 KRISTA PoW-Lock` Removed).*

| Participant Class | Minimum Capital Lock | Committee / Quorum Access | Reward Entitlement (% of `93%` Net $R$ & Settlement) | Governance / Consensus Obligation |
| :--- | :---: | :--- | :--- | :--- |
| **Active DIP3 Masternode** | `4,200 KRISTA` (collateral outpoint) | **`0/10`** ADAM miner seats (excluded); `<= N` LLMQ priority; **`100%`** Coord (`ADAM_MN_COORD_V6`) | **`10%`** Passive MN + **`35%`** Signer-Only LLMQ (`35% / N` `"KTLQ"` signers) + **`3%`** PoS Coord (`rewarddb`) / **`20%`** PoW Coord | `blsPoP` KTDIP3 registration, `-5`/`+5` PoSe uptime (`120`-blk revive), `2/3` BFT LLMQ signing (`4-of-5`..`11-of-15`) |
| **PoS / PoL Staker** | Any `600`-conf liquid or CLTV UTXO | PoS slot forging (`nTimeSlotLength = 15s`, live `#602+`, Best-Kernel PoS) | **`17%` of $R$ + `100%` of PoS `nFees`** (immediate coinstake; `1x` PoS / `1x..3x` linear PoL lock boost) | Kernel stake proof + `vAdamCoordinatorSig` MN coordination (`3%` accrued to Coordinator, `800 ms` `ThreadPoSCoordAuction`) |
| **Coin-Lock Miner** | `250 KRISTA` CLTV (`100+` conf inputs, max `1` tx/blk, `1` out/tx) | **`5/10`** dedicated ADAM seats (`+` bidirectional spillover; `<= 2` LLMQ fallback if `< 5` MNs) | **`3.50%` (`0.55335 KRISTA` P0)** per solved seat (`17.5%` pool, `rewarddb`) | Active registration window (`2,880` blk Mainnet / `100` Testnet & Regtest) + BLS `blsPoP` |
| **Free Entry Miner** | `0 KRISTA` (`zero-coin`) | **`5/10`** permanent open ADAM seats (`+` bidirectional spillover) | **`3.50%` (`0.55335 KRISTA` P0)** per solved seat (`17.5%` pool, `rewarddb`) | Adaptive `HashX11KVS` (`15–19` bit Mainnet, `20`-blk challenge freshness, `240`-blk lease, cap 150) |
| *~~`PoW-Lock` Miner~~ (Deprecated)* | *~~`10 KRISTA`~~ (Removed)* | *Rejected (`bad-txns-powlock-deprecated`)* | *None (eliminated in `v2.3.1.0` / KTIP-0016; enforced in `v2.6.0.0`)* | *Non-zero `MatchPoWLockRegistration` forbidden across consensus/mempool/miner/RPC/Qt* |

---

## 5. Developer Treasury Governance (`SEC-09`), Collateral Equilibrium & Security Budget

### 5.1 Dual-Custody Multi-Input Treasury Authorization (`SEC-09`)

Starting at `nTreasuryGovernanceStartHeight` (`200` on Mainnet & Testnet, `100` on Regtest), the `7.0%` base Developer Treasury (settled on the `240`-block epoch schedule via `GetEpochBaseTreasuryPayout`) and the Treasury half (`50%`) of unclaimed Model D shares (accrued cleanly in `rewarddb` and flushed at threshold/inactivity boundaries) accrue on-chain at `Params().DeveloperFundAddress()` (`KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP` on Mainnet; `strTreasuryPubKey` strictly unchanged). To ensure neither a compromised foundation key nor an unconsented validator clique can unilaterally siphon ecosystem reserves, `VerifyDeveloperFundInput` (`src/validation_treasury.cpp`, invoked from `CheckInputs` and `ConnectBlock` in `src/main.cpp`) enforces dual cryptographic custody:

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
- **Bootstrap Quorum Capacity:** By Block `200`, `3,383 KRISTA` gross (`3,146.19` net) is issued; by Block `5,000` (~42 hours), cumulative issuance reaches **`84,983 KRISTA`** (`79,034.19 KRISTA` net), theoretically supporting **`18.82` Masternodes**—roughly `3.76x` the `5`-node baseline LLMQ quorum (while Masternodes focus strictly on finality/coordination without diluting the `10`-seat ADAM miner committee).
- **Dynamic Quorum Scaling:** As active MNs pass `<25` (`N = 5`), `25–49` (`N = 9`, locking `105k–205.8k KRISTA`), `50–99` (`N = 11`, locking `210k–415.8k KRISTA`), and `>= 100` (`N = 15`, locking `>= 420k KRISTA`), supply lockup organically tightens exchange float during high growth.
- **Smooth Fee-Market Transition:** Unlike Bitcoin's discrete 4-year halvings [1], KristaTech's `-2.15%` quarterly decay produces predictable `~8.33%` annualized emission contraction over `45+` active years (reaching `90%` cap at Year `~29`, `95%` at Year `~41`, and still emitting positive satoshis out to Period `1009`), backed by `5,051,162.85 KRISTA` of unminted cap headroom and symmetric PoS fee routing (`100%` `nFees` to Staker).

**Table 4.** *Comparative Monetary Architecture: Bitcoin vs. Dash vs. KristaTech Pre-Model D Legacy vs. KristaTech Option A Model D (`v2.6.0.0`).*

| Economic Parameter | Bitcoin (BTC) | Dash (DASH) | KristaTech Legacy Concept | KristaTech Option A Model D (`v2.6.0.0`) |
| :--- | :--- | :--- | :--- | :--- |
| **Hard Cap** | `21,000,000 BTC` | `~18,900,000 DASH` | `100,000,000 KRISTA` | **`210,000,000 KRISTA`** (`204.95M` asymptote, `5.05M` buffer) |
| **Premine** | `0 BTC` | `0 DASH` (instamine controversy) | Dummy/Legacy `5M` draft | **`0 KRISTA`** (Genesis & Block 1 = `0 KRISTA`) |
| **Decay Mechanics** | `-50%` cliff / `4` yrs | `-7.14%` annual decay | `-5%` period decay | **`-2.15%` quarterly** (`259,200` blk, `128`-bit `L-1` pure) |
| **Treasury & Burn** | None | `10%` Superblock (`5%` eff. split) | Fixed/none | **`7%` Dev Treasury (`240`-blk epoch, `SEC-09`) + Zero-UTXO `OP_RETURN <"KTBRN">` Burn + `rewarddb`** |
| **Collateral Tiers** | None | `1,000 DASH` | `250 KRISTA` | **`4,200` MN / `250` Coin-Lock / `0` Free Entry** (`10 PoW-Lock` removed) |
| **Block Split Stability** | `100%` PoW Miner | `47.5%` MN / `47.5%` Miner | `95%` MN / `5%` Miner (skewed) | **`45/35/20`: `10%` Passive MN + `35%` LLMQ (`M<25` ramp) + `35%` 10-Seat Miners + `20%` Prod (`17/3` PoS)** |

---

## 6. Active Trustless Shared Masternodes (`KTIP-0013` Rev 3), Trade-Offs & Conclusion

### 6.1 `KTIP-0013` Rev 3 Trustless Shared Masternodes (`v2.6.0.0` / `BASE_NETWORK` & P2P Marketplace)

While KristaTech already offers low-capital participation rails natively (`PoS`/`PoL`, `250 KRISTA` Coin-Lock [`5/10` seats], and `0 KRISTA` Free Entry [`5/10` seats]), **KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, `BASE_NETWORK`)** activates **Trustless Shared Masternodes (`KTIP-0013` Rev 3)** from Block `1` with zero extra inflation and zero chain reset—paired with the P2P offer/join/cancel marketplace (`shmnoffer`, `shmnjoin`, `shmnocancel` persisted in `<datadir>/sharedmn_offers.dat`). `CProRegTx` v3 and `CProUpRegTx` v3 allow a `4,200 KRISTA` Taproot (`kt1p...`, `OP_1 <32B Q>`) collateral outpoint co-funded atomically via BIP-371 PSBT to distribute immutable owner rewards across `1..5` standard co-owner `vPayees` (`MAX_SHARED_MN_PAYEES = 5`, `MIN_SHARED_MN_SHARE_BPS = 2,000` = `20%` / `840 KRISTA` min stake, exact sum `10,000` bps) via `128`-bit deterministic integer arithmetic (folding `<= 4`-satoshi remainders cleanly into `vPayees[0]`). Under KTIP-0016 role separation (excluding MNs from ADAM seats), active MN reward slots per block remain `1` Passive MN + `5..15` LLMQ signers (`6..16` MN rewards, or `30..80` shared credits prior to coalescing), while **KTIP-0015 `rewarddb`** accumulates every co-owner's `scriptPubKey` off-`chainstate` and flushes cleanly at the `16`/block FIFO ceiling with zero per-block UTXO bloat. Cryptographically, `KTIP-0013` Rev 3 bundles **BIP-119 `OP_CHECKTEMPLATEVERIFY` (`0xb3`)**, **BIP-327 `MuSig2`** (`libsecp256k1` `v0.7.1`), **BIP-371/373 PSBT**, `0xfffffffd` instant cooperative exit (alongside unilateral `CSV` rescue, `43,200` blocks Mainnet default), and a provably unspendable `OP_FALSE` `KTPROTX` admin leaf for `M-of-N` operator rotation (`vPayees` immutable).

### 6.2 Engineering Trade-Offs & Conclusion

Three explicit design trade-offs merit candid academic documentation:
1. **Exogenous Time-Schedule Inelasticity:** Fixed `-2.15%` quarterly emission does not contract or expand algorithmically with short-term demand spikes; instead, price discovery, dynamic `4,200 KRISTA` collateral lockups (both solo and KTIP-0013 shared), and automatic `50%` unclaimed-share burns provide the primary endogenous sinks.
2. **Witness-Isolated Hash-Committed `"KTLQ"` Signer-Only LLMQ Payouts (`Option 1A`):** Historically prior to `v2.1.1.0`, witness isolation paid all $N$ quorum members identically so `4/5` vs `5/5` witness subsets could never split the chain; `"KTLQ"` receipts enforce at Block `202+` on Mainnet (`nPrevHeight > nAdamQuorumEnforcementHeight`) and Block `201+` on Testnet/Regtest inside `IsLlmqReceiptRequired` (with `< 5` MN bootstrap fallback deterministically paying all `N` members), preserving complete witness-malleability immunity while enforcing strict `35% / N` (`35% * max(1, M) / 25 / N` when `M < 25`) signer-only accrual into `rewarddb`, `50/50` Burn/Accrued-Treasury forfeiture for non-signers, and `0` LLMQ PoSe penalty (`Option 1A`) alongside `-5` PoSe recovery for `"KTLQ"` signers and the active signing Coordinator and `+5` PoSe penalty exclusively for missed primary Coordinators replaced on-chain (`nPoseReviveCooldownBlocks = 120`).
3. **Immutable `vPayees` & Fixed CSV Refund Fee Trade-Off (`KTIP-0013` Rev 3):** Because `OP_CHECKTEMPLATEVERIFY` commits deterministically to exact refund output amounts (`4,200 KRISTA - refundFeeSat`), unilateral rescue trades dynamic fee adjustment for un-forgeable principal protection; co-owners can still execute an instant `N-of-N` `MuSig2` cooperative spend (including `0xfffffffd` instant exit) at any time or attach a CPFP child from their own refund output if fee markets spike.

**Conclusion.** Option A Model D establishes a formally verified, integer-exact monetary foundation for KristaTech `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) with zero chain reset: zero-premine fair launch, deterministic `128`-bit quarterly decay terminating naturally at $p^* = 1010$ (`204.95M` asymptote beneath `210M`), `L-1` height-pure burn irreversibility, consolidated 3-epoch upgrade state machine (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`), strict 3-tier role separation (`0 -> 250 -> 4,200 KRISTA`, including trustless KTIP-0013 `1..5` co-owned MNs and P2P marketplace `shmnoffer`/`shmnjoin`/`shmnocancel`) with `45/35/20` reward balance (`10%` Passive MN + `35%` Signer-Only `"KTLQ"` LLMQ with `M < 25` early-MN ramp-in + `35%` `10`-seat non-MN ADAM miners [`5` Coin-Lock + `5` Free Entry] + `20%` Producer [`17%` PoS Staker + `3%` Coordinator]), censorship-proof `50/50` burn/accrued-treasury handling, KTIP-0015 `rewarddb` (`4.20 KRISTA` Period 0 threshold, `2,880`-block inactivity flush, `16` flushes/block, startup `'U'` undo auto-unwind) eliminating `~85–90%` of UTXO bloat alongside `OP_RETURN <"KTBRN">` zero-UTXO burns and stateless `240`-block epoch base treasury settlement, `100%` Active MN Coordinator sovereignty under `ADAM_MN_COORD_V6`, `nAdamEmergencyLivenessHeight = 12165` (`300s` emergency relaxation to `0`), `nAdamQuorumResilienceHeight = 16600` (inactive/PoSe-banned MN owner exclusion & LLMQ turnover fallback), `IsCoinLockStaggerTurn` / `SweepExpiredCoinLockRegistrations` wallet hygiene, Best-Kernel PoS (`STAKE_SCAN_BATCH_SIZE = 256`) and `800 ms` `ThreadPoSCoordAuction` (`2,500 ms` ADAM slot priority), `1x–3x` `PoL` time-lock alignment, and `2/3` BFT `SEC-09` multi-input treasury custody.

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
[14] KristaTech Core Contributors, *KTIP-0006 (Model D)*, *KTIP-0010 (Consensus Liveness & Incentives)*, *KTIP-0011 (Sentry & SEC-09 Treasury)*, *KTIP-0013 Rev 3 (Trustless Shared Masternodes)*, *KTIP-0014 (Deterministic Masternodes)*, *KTIP-0015 (Reward Ledger)*, and *KTIP-0016 (Role Separation & Simplification)*, 2026.  
[15] KristaTech Core Contributors, *Tokenomics Study (`doc/Tokenomics_Study.md`)*, *Hardcap Analysis (`doc/Hardcap_Analysis.md`)*, and `src/{masternode,masternode-payments,chainparams,main,kernel,llmq,validation_treasury,miner_autoreg}.cpp`, `src/wallet/wallet.cpp`, `src/adam/{adam_election,adam_registration}.cpp`, `src/evo/{deterministicmns,rewardledger,sharedmn,sharedmnoffer}.cpp`, `src/consensus/{params.h,upgrades.cpp,tx_verify.cpp}` (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`), 2026.
