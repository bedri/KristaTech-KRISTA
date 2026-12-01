# KTIP-0015: Deterministic Accrued Reward Ledger & Auto-Flush (`UPGRADE_REWARD_LEDGER`)

- **KTIP**: 0015
- **Title**: Deterministic Accrued Reward Ledger with Emission-Scaled Threshold & Inactivity Auto-Flush
- **Author**: KristaTech Core Developers
- **Status**: Implemented (`v2.2.0.0`, `PROTOCOL_VERSION = 71007`)
- **Type**: Consensus & Protocol Upgrade (`UPGRADE_REWARD_LEDGER`)
- **Created**: 2026-12-01

---

## Abstract

KTIP-0015 introduces an on-chain deterministic **Accrued Reward Ledger (`rewarddb` / `CRewardLedgerManager`)** activated by **`UPGRADE_REWARD_LEDGER` (`"Reward_Ledger"`)** at height **`1`** on Mainnet and Testnet (**`850`** on Regtest). Instead of stamping `~28–33` micro-reward UTXOs into `chainstate` on every 30-second block (`~29–35M` new UTXOs/year at `100+` Masternodes), Model D passive Masternode, LLMQ signer, ADAM validator, PoS coordinator, and unclaimed-treasury shares accrue deterministically by `scriptPubKey` inside `rewarddb` and flush automatically as clean, full-sized, 0-fee UTXOs whenever an account reaches the **emission-scaled threshold (`4.20000000 KRISTA` in Period 0)** or exceeds the **24-hour inactivity window (`2,880` blocks)**, capped strictly at **`16` flushes per block** under starvation-free FIFO ordering.

---

## Motivation

Prior to `UPGRADE_REWARD_LEDGER`, `UPGRADE_UTXO_HYGIENE` (`v2.1.2.0` / `v2.1.3.1`) eliminated burn UTXOs (`OP_RETURN <"KTBRN">`), moved the 7% base Developer Treasury to 2-hour epoch payouts (`240` blocks), and coalesced same-block splits (`CoalescePayments`). However, distinct winners across `1` Passive MN (`1.5810 KRISTA`), `15` LLMQ signers (`0.1054 KRISTA` each), and `15` ADAM validators (`0.6324 KRISTA` each) still generated `~29–35 million` small UTXOs per year (`~105–125M`/year once Shared Masternodes under KTIP-0013 go live), forcing frequent dust-consolidation transactions.

At the same time, forcing everyone onto a once-per-day epoch payout breaks the UX expectation of KristaTech miners and node operators who expect visible, frequent reward progression throughout the day. KTIP-0015 resolves both constraints simultaneously:

1. **Orders-of-Magnitude UTXO Reduction (`~88–92%`):** Because Model D accrued emission is fixed per block while flush outputs wait for `4.20 KRISTA` (Period 0, decaying proportionally with block reward), mature UTXO creation drops from `~29–35M`/year to a bounded `O(1)` ceiling of `~3.2–4.2M`/year total UTXOs (including producer & coinstake outputs), completely invariant to total validator/shared-owner count.
2. **Real-Time Live Accrual Visibility:** Wallets (`getwalletinfo`, `getwalletaccruedrewards`, `getaccruedreward`, `getrewardledgerinfo`, Qt `TopBar`, `StatsWidget`, `MinerHubWidget`) display live accrued balances growing every 30 seconds alongside progress toward the 0-fee auto-flush threshold.
3. **Zero Extra Transaction Types / Zero Claim Fees:** Auto-flushes settle natively inside coinbase (`tx[0]`) or coinstake (`tx[1]`) without user action or transaction fees.

---

## Specification

### 1. Activation Schedule & Consensus Parameters

| Parameter | Mainnet | Testnet | Regtest | Reference |
|---|---|---|---|---|
| `UPGRADE_REWARD_LEDGER` Height | **`1`** | **`1`** | **`850`** | [src/chainparams.cpp](../../src/chainparams.cpp) |
| Threshold Ratio (`nRewardFlushNumerator / Denom`) | **`21 / 85`** | **`1 / 10`** | **`1 / 10`** | `rewardledger::GetRewardFlushThreshold` |
| Period 0 Flush Threshold (`17.00 KRISTA`) | **`4.20000000 KRISTA`** (`420,000,000` sat) | **`1.70000000 KRISTA`** | **`1.70000000 KRISTA`** | `GetBlockValue(max(2, H)) * Num / Denom` |
| Threshold Floor (`nRewardFlushFloor`) | **`0.01000000 KRISTA`** (`COIN / 100`) | `0.01000000 KRISTA` | `0.01000000 KRISTA` | [src/consensus/params.h](../../src/consensus/params.h) |
| Inactivity Auto-Flush (`nRewardInactivityFlushBlocks`) | **`2,880` blocks (`24h`)** | **`60` blocks (`30m`)** | **`20` blocks** | `SelectFlushesForHeight` Tier 1 |
| Min Spendable Inactivity Flush (`nRewardMinInactivityFlush`) | **`10,000` sat (`0.0001 KRISTA`)** | `10,000` sat | `10,000` sat | Prevents relay-dust UTXOs |
| Sub-Dust Burn Prune (`nRewardDustPruneBlocks`) | **`259,200` blocks (`90d`)** | **`1,000` blocks** | **`200` blocks** | Folded into `OP_RETURN <"KTBRN">` |
| Max Flushes Per Block (`nRewardMaxFlushesPerBlock`) | **`16`** | **`16`** | **`16`** | Hard coinbase/coinstake bound |

---

### 2. Payout Routing: Direct vs. Accrued

At every active block `H >= UPGRADE_REWARD_LEDGER`:

| Share | Routing | Settlement Mechanism |
|---|---|---|
| **PoW Block Producer (`20%` + tx fees)** | **Immediate (`tx[0].vout[0]`)** | Paid directly; any matching scheduled flush folds into `vout[0]` (`nProducerAmt += flush`) |
| **PoS Staker (`17%` + tx fees)** | **Immediate (`tx[1].vout[1..k]`)** | Paid directly on coinstake; preserves stake-split `IsValidPoLSelfRenewal` CLTV invariance even when `flush > nBlockValActual` |
| **Base Developer Treasury (`7%`)** | **Stateless Epoch (`GetEpochBaseTreasuryPayout`)** | Settled every `nTreasuryPayoutInterval` blocks (`240` Mainnet / `20` Testnet / `10` Regtest) |
| **Protocol Burn (`50%` of Unclaimed + Dust Prunes)** | **Immediate `OP_RETURN <"KTBRN">`** | Zero-UTXO provable burn (`BuildProtocolBurnScript`) |
| **Passive Masternode (`10%`)** | **Accrued in `rewarddb`** | Coalesced by `scriptPubKey` (honoring KTDIP3 operator bps split) |
| **LLMQ Signers (`10%` shared by KTLQ signers)** | **Accrued in `rewarddb`** | Coalesced by `scriptPubKey` |
| **ADAM 15 Validators (`60%`, `4%`/seat)** | **Accrued in `rewarddb`** | Coalesced by `scriptPubKey` (8 MN + 2 Coin-Lock + 5 Open PoW) |
| **PoS Signing Coordinator (`3%`)** | **Accrued in `rewarddb`** | Coalesced by `scriptPubKey` |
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
- **`VerifyDB` Safety:** During startup `VerifyDB` rollback/reconnect verification (`fVerifyingBlocks = true`), `CRewardLedgerManager` operates strictly in memory (`mapMemoryVerifyUndos`, `fVerifyDirty = true`) and restores cleanly via `ReloadFromDiskIfDirty()` in `~SecVerifyingBlocks()`, never corrupting disk state.
- **Lock Order Discipline:** Strict `cs_main -> cs_wallet -> rewardLedgerManager::cs`. `CRewardLedgerManager` never acquires `cs_main`, `cs_wallet`, or `deterministicMNManager->cs`.

---

### 7. RPC & Qt Wallet Interface

- **Blockchain / Ledger RPCs ([src/rpc/blockchain.cpp](../../src/rpc/blockchain.cpp)):**
  - `getrewardledgerinfo`: active flag, activation height, `rewarddb` tip height/hash, current emission-scaled `flushThreshold`, `flushFloor`, inactivity/prune windows, `accountCount`, `totalAccrued`, `pendingThresholdQueue`, `pendingInactivityQueue`.
  - `getaccruedreward "address"`: per-address live balance, `flushThreshold`, `progressPct`, `firstCreditHeight`, `lastCreditHeight`, `blocksSinceLastCredit`, `blocksUntilInactivityFlush`, `eligibleForNextFlush`.
  - `getblock` (`verbosity >= 1`): includes `rewardLedger` object (`flushThreshold`, `creditedTotal`, `credits[]`, `flushedOutputs`, `flushedOutputsTotal`).
- **Wallet RPCs ([src/wallet/rpcwallet.cpp](../../src/wallet/rpcwallet.cpp)):**
  - `getwalletaccruedrewards ( includeWatchOnly )`: all accrued entries owned by the wallet with progress percentages.
  - `getwalletinfo`: adds `"accrued_rewards"`.
- **Qt Desktop Wallet ([src/interface/wallet.cpp](../../src/interface/wallet.cpp), [src/qt/kristatech/topbar.cpp](../../src/qt/kristatech/topbar.cpp), [statswidget.cpp](../../src/qt/kristatech/statswidget.cpp), [minerhubwidget.cpp](../../src/qt/kristatech/minerhubwidget.cpp)):**
  - `TopBar`: shows `Accruing: <amount>` pill when no collateral/pending balance exists, plus full `Accruing Rewards (Live, auto @ <threshold>)` breakdown in balance tooltip.
  - `StatsWidget`: adds **`Accruing Rewards (Live):`** row (`<accrued> / <threshold> (<pct>%)`) under `Balance & Collateral Split`.
  - `MinerHubWidget`: adds 5th summary box **`Accruing (Auto @ <threshold>)`** updating live each block.
