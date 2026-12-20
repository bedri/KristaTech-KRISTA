# KTIP-0015: Deterministic Accrued Reward Ledger & Auto-Flush (`rewarddb`)

- **KTIP**: 0015
- **Title**: Deterministic Accrued Reward Ledger with Emission-Scaled Threshold & Inactivity Auto-Flush
- **Author**: KristaTech Core Developers
- **Status**: Implemented (`v2.2.0.0`, `PROTOCOL_VERSION = 71007`; consolidated into `BASE_NETWORK` in `v2.3.1.0`, `PROTOCOL_VERSION = 71009`)
- **Type**: Consensus & Protocol Upgrade (`BASE_NETWORK` / `rewarddb`; originally `UPGRADE_REWARD_LEDGER` in `v2.2.0.0`)
- **Created**: 2026-12-01
- **Updated by**: [KTIP-0016](./KTIP-0016_Role_Separation_Simplification.md) (`v2.3.1.0`, `PROTOCOL_VERSION = 71009`), [KTIP-0013](./KTIP-0013_Trustless_Shared_Masternodes.md) (`v2.4.0.0`, `PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`; extended in `v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`)

> [!NOTE]
> **Updated in `v2.3.1.0` (`71009`, [KTIP-0016](./KTIP-0016_Role_Separation_Simplification.md)), `v2.4.0.0` (`71011`, [KTIP-0013](./KTIP-0013_Trustless_Shared_Masternodes.md)), `v2.5.0.0` (`7db263a8e`), & `v2.6.0.0` (`71013` / min peer `71012`):** During the `15 -> 3` `Consensus::UpgradeIndex` consolidation, the standalone `UPGRADE_REWARD_LEDGER` enum flag was folded into permanent Block-1 **`BASE_NETWORK`** (`IsRewardLedgerActive(nHeight) = (nHeight >= 1)` on Mainnet, Testnet, and Regtest). Post-Block-200 (`UPGRADE_MODELD`) Model D accrued routing follows the steady-state (`M >= 25`) **`45 / 35 / 20` split**: **`10%`** Passive MN, up to **`35%`** Signer-Only LLMQ (`"KTLQ"` signers enforced at **`202+` Mainnet** / `201+` Testnet & Regtest; scales linearly as `35% * max(1, M) / 25` when `M < 25` with zero-inflation surplus shifted 1:1 to ADAM miners), **`35%+`** `10`-seat ADAM miners (`5` Coin-Lock + `5` Free Entry), plus **`3%`** PoS Coordinator (and `50%` of unclaimed slots to Accrued Treasury). In `v2.4.0.0`, shared Masternodes (`CProRegTx` v3) accrue their `1..5` immutable `vPayees` shares directly inside `rewarddb` via deterministic 128-bit integer splitting (`L-1` conservation exact to the satoshi, zero per-block UTXO bloat). In `v2.5.0.0` (`7db263a8e`), startup aux-DB recovery (`AppInit2` / `ReplayAuxDatabasesForward`) automatically unwinds unindexed crash-ahead `rewarddb` tips via persisted `'U'` undo records.

---

## Abstract

KTIP-0015 introduces an on-chain deterministic **Accrued Reward Ledger (`rewarddb` / `CRewardLedgerManager`)**, active permanently from **`nHeight >= 1`** under **`BASE_NETWORK`** across Mainnet, Testnet, and Regtest (originally introduced in `v2.2.0.0` under the historical `UPGRADE_REWARD_LEDGER` gate at height `1` on Mainnet/Testnet and `850` on Regtest prior to the `v2.3.1.0` upgrade consolidation). Instead of stamping `~25–27` micro-reward UTXOs into `chainstate` on every 30-second block under Model D (`~26–29M` new UTXOs/year at `100+` Masternodes; `~28–33` micro-UTXOs / `~29–35M`/year in the historical `v2.2.0.0` layout), Model D passive Masternode (`10%`), Signer-Only LLMQ (`35%`), `10`-seat ADAM miner (`35%`), PoS coordinator (`3%`), and unclaimed-treasury (`50%` of unclaimed) shares accrue deterministically by `scriptPubKey` inside `rewarddb` and flush automatically as clean, full-sized, 0-fee UTXOs whenever an account reaches the **emission-scaled threshold (`4.20000000 KRISTA` in Period 0)** or exceeds the **24-hour inactivity window (`2,880` blocks)**, capped strictly at **`16` flushes per block** under starvation-free FIFO ordering.

---

## Motivation

Historically, prior to KTIP-0015 (`v2.2.0.0`), UTXO Hygiene (`v2.1.2.0` / `v2.1.3.1`, later folded into `BASE_NETWORK` in `v2.3.1.0`) eliminated burn UTXOs (`OP_RETURN <"KTBRN">`), moved the 7% base Developer Treasury to 2-hour epoch payouts (`240` blocks), and coalesced same-block splits (`CoalescePayments`). However, under the pre-KTIP-0016 (`v2.2.0.0`) Model D schedule (`1` Passive MN [`1.5810 KRISTA`], `15` LLMQ signers [`0.1054 KRISTA` each], and `15` ADAM validators [`0.6324 KRISTA` each]), blocks still generated `~29–35 million` small UTXOs per year (`~26–29M`/year even after KTIP-0016's `10`-seat `45 / 35 / 20` simplification: `1` Passive MN [`1.5810 KRISTA`], up to `15` LLMQ signers [`0.3689 KRISTA` each at `N=15`], and `10` ADAM miners [`0.55335 KRISTA`/seat]; rising to `~105–125M`/year once Shared Masternodes under [KTIP-0013](./KTIP-0013_Trustless_Shared_Masternodes.md) go live), forcing frequent dust-consolidation transactions.

At the same time, forcing everyone onto a once-per-day epoch payout breaks the UX expectation of KristaTech miners and node operators who expect visible, frequent reward progression throughout the day. KTIP-0015 resolves both constraints simultaneously:

1. **Orders-of-Magnitude UTXO Reduction (`~85–90%` under `v2.3.1.0` / `~88–92%` vs `v2.2.0.0`):** Because Model D accrued emission is fixed per block while flush outputs wait for `4.20 KRISTA` (Period 0, decaying proportionally with block reward), mature UTXO creation drops from `~26–29M`/year (`~29–35M`/year in `v2.2.0.0`) to a bounded `O(1)` ceiling of `~3.2–4.2M`/year total UTXOs (including producer & coinstake outputs), completely invariant to total validator/shared-owner count.
2. **Real-Time Live Accrual Visibility:** Wallets (`getwalletinfo`, `getwalletaccruedrewards`, `getaccruedreward`, `getrewardledgerinfo`, Qt `TopBar`, `DashboardWidget`, `StatsWidget`, `MinerHubWidget`) display live accrued balances growing every 30 seconds alongside progress toward the 0-fee auto-flush threshold.
3. **Zero Extra Transaction Types / Zero Claim Fees:** Auto-flushes settle natively inside coinbase (`tx[0]`) or coinstake (`tx[1]`) without user action or transaction fees.

---

## Specification

### 1. Activation Schedule & Consensus Parameters

| Parameter | Mainnet | Testnet | Regtest | Reference |
|---|---|---|---|---|
| Activation Rule (`BASE_NETWORK` / `IsRewardLedgerActive`) | **Block `1` (`nHeight >= 1`)** | **Block `1` (`nHeight >= 1`)** | **Block `1` (`nHeight >= 1`)** *(was `850` in `v2.2.0.0`)* | [src/evo/rewardledger.cpp](../../src/evo/rewardledger.cpp), [src/chainparams.cpp](../../src/chainparams.cpp) |
| Threshold Ratio (`nRewardFlushNumerator / Denom`) | **`21 / 85`** | **`1 / 10`** | **`1 / 10`** | `rewardledger::GetRewardFlushThreshold` |
| Period 0 Flush Threshold (`17.00 KRISTA`) | **`4.20000000 KRISTA`** (`420,000,000` sat) | **`1.70000000 KRISTA`** | **`1.70000000 KRISTA`** | `GetBlockValue(max(2, H)) * Num / Denom` |
| Threshold Floor (`nRewardFlushFloor`) | **`0.01000000 KRISTA`** (`COIN / 100`) | `0.01000000 KRISTA` | `0.01000000 KRISTA` | [src/consensus/params.h](../../src/consensus/params.h) |
| Inactivity Auto-Flush (`nRewardInactivityFlushBlocks`) | **`2,880` blocks (`24h`)** | **`60` blocks (`30m`)** | **`20` blocks** | `SelectFlushesForHeight` Tier 1 |
| Min Spendable Inactivity Flush (`nRewardMinInactivityFlush`) | **`10,000` sat (`0.0001 KRISTA`)** | `10,000` sat | `10,000` sat | Prevents relay-dust UTXOs |
| Sub-Dust Burn Prune (`nRewardDustPruneBlocks`) | **`259,200` blocks (`90d`)** | **`1,000` blocks** | **`200` blocks** | Folded into `OP_RETURN <"KTBRN">` |
| Max Flushes Per Block (`nRewardMaxFlushesPerBlock`) | **`16`** | **`16`** | **`16`** | Hard coinbase/coinstake bound |

---

### 2. Payout Routing: Direct vs. Accrued

At every active block `H >= 1` (`BASE_NETWORK`, with `45 / 35 / 20` Model D splits activating at `UPGRADE_MODELD = 200` and lag-1 `"KTLQ"` signer routing enforced at **`202+` Mainnet** / `201+` Testnet & Regtest):

| Share | Routing | Settlement Mechanism |
|---|---|---|
| **PoW Block Producer (`20%` + `100%` tx fees)** | **Immediate (`tx[0].vout[0]`)** | Paid directly; any matching scheduled flush folds into `vout[0]` (`nProducerAmt += flush`) |
| **PoS Staker (`17%` + `100%` tx fees)** | **Immediate (`tx[1].vout[1..k]`)** | Paid directly on coinstake; preserves stake-split `IsValidPoLSelfRenewal` CLTV invariance even when `flush > nBlockValActual` |
| **Base Developer Treasury (`7%`)** | **Stateless Epoch (`GetEpochBaseTreasuryPayout`)** | Settled every `nTreasuryPayoutInterval` blocks (`240` Mainnet / `20` Testnet / `10` Regtest) |
| **Protocol Burn (`50%` of Unclaimed + Dust Prunes)** | **Immediate `OP_RETURN <"KTBRN">`** | Zero-UTXO provable burn (`BuildProtocolBurnScript`) |
| **Passive Masternode (`10%`)** | **Accrued in `rewarddb`** | Coalesced by `scriptPubKey` (honoring KTDIP3 operator bps split) |
| **Signer-Only LLMQ Quorum (up to `35%`, `LLMQ_eff / N` per `"KTLQ"` signer)** | **Accrued in `rewarddb`** | `35%` for `M >= 25` (ramps `35% * max(1, M) / 25` when `M < 25`), coalesced by `scriptPubKey` (KTDIP3 operator bps split honored) |
| **ADAM `10`-Seat Miner Committee (`35%+`, `3.50%+`/seat)** | **Accrued in `rewarddb`** | Base `35%` + `M < 25` LLMQ ramp surplus (`5` Coin-Lock + `5` Free Entry, bidirectional spillover; MNs excluded) |
| **PoS Signing Coordinator (`3%`)** | **Accrued in `rewarddb`** | Coalesced by `scriptPubKey` (honoring KTDIP3 operator bps split) |
| **Unclaimed Treasury (`50%` of Unclaimed)** | **Accrued in `rewarddb`** | Credited to `DeveloperFundAddress()` script (flushes cleanly at `>= 4.20 KRISTA` or 24h) |

---

### 3. Emission-Scaled Flush Threshold Formula

Computed in strict 128-bit integer arithmetic (`GetRewardFlushThreshold` in [src/evo/rewardledger.cpp](../../src/evo/rewardledger.cpp)):

```cpp
int nEffHeight = (nHeight <= 1) ? 2 : nHeight;
CAmount nBlockVal = CMasternode::GetBlockValue(nEffHeight); // 0 in deep tail -> nFloor
CAmount nScaled = (unsigned __int128)nBlockVal * nRewardFlushNumerator / nRewardFlushDenominator;
return std::max(nRewardFlushFloor, nScaled);
```

- **Mainnet Period 0 (`H <= 259,201`, `17.00 KRISTA`):** `1,700,000,000 * 21 / 85 = 420,000,000` sat = **`4.20000000 KRISTA`**.
- **Mainnet Period 1 (`259,202..518,401`, `16.6345 KRISTA`):** `1,663,450,000 * 21 / 85 = 410,970,000` sat = **`4.10970000 KRISTA`**.
- Because the threshold drops by `-2.15%` every quarter alongside block emission, time-to-flush remains balanced across decades and never stalls behind a rigid threshold as block rewards decrease.
- Any account just below the previous period's threshold (e.g., `4.15 KRISTA`) is automatically promoted via `RealignThresholdIndex` at `H = 259,202`.

---

### 4. Determinism, 1-Block-Lag Flush Selection & No-Starvation FIFO

#### 1-Block-Lag Flush Separation (`ledger(H-1)` $\rightarrow$ `block(H)`)
Scheduled flushes (`vFlushes`) and sub-dust prunes (`vDustPrunes`) paid in block `H` are selected exclusively from the committed state after block `H - 1` (`SelectFlushesForHeight(H)`). Because candidate selection is completely independent of block `H`'s PoS fallback coordinator rotation, transaction ordering, or `"KTLQ"` signer subset, both PoW miners (`CreateCoinbaseTx`), PoS stakers (`CreateCoinStake`), and block validators (`CheckBlock` / `ConnectBlock` / `IsBlockPayeeValid`) agree on the exact scheduled flush set before block `H` is assembled.

#### Per-Account State & FIFO Ordering
Each non-zero account stores `(nBalance, nFirstCreditHeight, nLastCreditHeight)`:

- **`nFirstCreditHeight`** is set ONLY when an account transitions from `0 -> >0` (or resets to `H` if an account is **flushed and re-credited in the same block** `H`). Subsequent incremental credits update **`nLastCreditHeight = H`** WITHOUT resetting `nFirstCreditHeight`, preventing continuous earners from being starved by younger accounts.
- **Tier 0 (Threshold-Ready, `nBalance >= threshold(H)`):** Ordered strictly by `(nFirstCreditHeight ASC, scriptPubKey ASC)`. Tier 0 strictly preempts Tier 1 up to `nRewardMaxFlushesPerBlock = 16`.
- **Tier 1 (Inactivity-Ready Spendable, `nBalance >= 10,000` sat and `H - nLastCreditHeight >= nRewardInactivityFlushBlocks`):** Ordered by `(nLastCreditHeight ASC, scriptPubKey ASC)` using any remaining slots of the `16`-flush cap.
- **Tier 2 (Sub-Dust Burn Prune, `0 < nBalance < 10,000` sat and `H - nLastCreditHeight >= nRewardDustPruneBlocks`):** Ordered by `(nLastCreditHeight ASC, scriptPubKey ASC)`, capped at `16`, and folded into the single `OP_RETURN <"KTBRN">` output.

---

### 5. `L-1` Monetary Conservation Identity

In KristaTech (`src/main.cpp`), `nMoneySupply` sums all spendable coinbase/coinstake/regular outputs minus spent inputs and excludes `IsUnspendable()` (`OP_RETURN <"KTBRN">`), whereas `nValueOut128` / `nMint128` in `IsBlockValueValid` sums **all** outputs including `OP_RETURN <"KTBRN">`.

At every active block `H`, `ComputeBlockRewardLedgerAccounting` + `GetExpectedBlockMintLimit(H, &rewardAccounting)` enforces:

$$\text{ExpectedMint}(H) = G(H) - T_0(H) + T_{\text{epoch}}(H) - D_{\text{accrued}}(H) + F_{\text{flushed}}(H) + B_{\text{dust}}(H) + \text{Fees}(H)$$

Where:
- $G(H) = \text{GetBlockValue}(H)$ is gross scheduled emission,
- $T_0(H)$ is base 7% treasury withheld, and $T_{\text{epoch}}(H)$ is 2h stateless epoch treasury paid,
- $D_{\text{accrued}}(H) = \sum \text{vCreditedPayments}$ (including unclaimed treasury),
- $F_{\text{flushed}}(H) = \text{flushes.nTotalFlushed}$ settled as UTXOs in block `H`,
- $B_{\text{dust}}(H) = \text{flushes.nTotalDustBurned}$ settled into `OP_RETURN <"KTBRN">`.

Summing across blocks $0 \dots H$ preserves exact satoshi conservation without inflation, deflation leak, or reorg drift:

$$\text{nMoneySupply}(H) + \text{TotalAccrued}(H) + \text{PendingEpochTreasury}(H) + \sum \text{ProtocolBurns}(0..H) \equiv \sum_{i=0}^{H} G(i)$$

---

### 6. Database Persistence (`rewarddb`), Reorgs & `VerifyDB`

- **Storage (`<datadir>/rewarddb`):** Separate LevelDB managed by `CRewardLedgerManager` (`src/evo/rewardledger.h/.cpp`) with key prefixes:
  - `'R' || scriptPubKey -> CAccruedRewardEntry`
  - `'U' || blockHash -> CRewardLedgerUndo`
  - `'M' || "tip" -> CRewardLedgerTipMeta` (`tipBlockHash`, `tipHeight`, `nTotalAccrued`)
- **Atomic Commits & Reorgs:** `ConnectBlock` runs read-only `PrepareBlock` prior to `UpdateCoins`, verifies `GetExpectedBlockMintLimit(..., &rewardAccounting)` and `IsBlockValueValid`, and atomically commits `CommitBlock` (`CDBBatch`) alongside `evodb`. `DisconnectBlock` calls `UndoBlock(blockHash, expectedPrevHash, fVerifyingBlocks)` enforcing strict tip-hash alignment.
- **Startup Crash-Ahead Auto-Unwind (`v2.5.0.0`, `7db263a8e`):** If `rewarddb` persisted a tip ahead of `chainstate` (or an unindexed tip absent from `mapBlockIndex`) during an unclean shutdown, `AppInit2` (`src/init.cpp`) invokes `ReplayAuxDatabasesForward` (`src/main.cpp`), which iteratively calls `rewardLedgerManager->UndoBlock(..., /*fMemoryOnly=*/false)` using persisted `'U'` undo records to unwind back to the active `chainstate` ancestor before replaying forward.
- **`VerifyDB` Safety:** During startup `VerifyDB` rollback/reconnect verification (`fVerifyingBlocks = true`), `CRewardLedgerManager` operates strictly in memory (`mapMemoryVerifyUndos`, `fVerifyDirty = true`) and restores cleanly via `ReloadFromDiskIfDirty()` in `~SecVerifyingBlocks()`, never corrupting disk state.
- **Lock Order Discipline:** Strict `cs_main -> cs_wallet -> rewardLedgerManager::cs`. `CRewardLedgerManager` never acquires `cs_main`, `cs_wallet`, or `deterministicMNManager->cs`.

---

### 7. RPC & Qt Wallet Interface

- **Blockchain / Ledger RPCs ([src/rpc/blockchain.cpp](../../src/rpc/blockchain.cpp)):**
  - `getrewardledgerinfo`: active flag, activation height, `rewarddb` tip height/hash, current emission-scaled `flushThreshold`, `flushFloor`, inactivity/prune windows, `accountCount`, `totalAccrued`, `pendingThresholdQueue`, `pendingInactivityQueue`.
  - `getaccruedreward "address"`: returns `address`, `hasEntry`, `balance`, `flushThreshold`, `progressPct`, `firstCreditHeight`, `lastCreditHeight`, `blocksSinceLastCredit`, `blocksUntilInactivityFlush`, `eligibleForNextFlush`, and optional `breakdown` (`passiveMn`, `llmq`, `adam`, `coordPos`, `treasury`).
  - `getblock` (`verbosity >= 1`): includes `rewardLedger` object (`flushThreshold`, `creditedTotal`, `credits[]`, `flushedOutputs`, `flushedOutputsTotal`).
- **Wallet RPCs ([src/wallet/rpcwallet.cpp](../../src/wallet/rpcwallet.cpp)):**
  - `getwalletaccruedrewards ( includeWatchOnly )`: all accrued entries owned by the wallet with progress percentages.
  - `getwalletinfo`: adds `"accrued_rewards"`.
- **Qt Desktop Wallet ([src/interface/wallet.cpp](../../src/interface/wallet.cpp), [src/qt/kristatech/topbar.cpp](../../src/qt/kristatech/topbar.cpp), [dashboardwidget.cpp](../../src/qt/kristatech/dashboardwidget.cpp), [statswidget.cpp](../../src/qt/kristatech/statswidget.cpp), [minerhubwidget.cpp](../../src/qt/kristatech/minerhubwidget.cpp)):**
  - `TopBar`: shows `Accruing: <amount>` pill when no collateral/pending balance exists, plus full `Accruing Rewards (Live, auto @ <threshold>)` breakdown in balance tooltip.
  - `DashboardWidget`: displays the **`Accruing Rewards`** KPI card (`homeKpiAccruing`) with live balance, `Auto @ <threshold> (<pct>%)` progress, and inactivity-window tooltip.
  - `StatsWidget`: adds **`Accruing Rewards (Live):`** row (`<accrued> / <threshold> (<pct>%)`) under `Balance & Collateral Split`.
  - `MinerHubWidget`: adds 5th summary box **`Accruing (Auto @ <threshold>)`** updating live each block.
