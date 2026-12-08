```
KTIP: 0003
Title: PoMPA (Proof of Multi-Proof Algorithm) Weight & Dual Mining
Author: KristaTech Core Developers
Status: Active
Type: Standard Track (Consensus)
Created: 2026-06-16
```

> [!NOTE]
> **Updated by [KTIP-0015](./KTIP-0015_Reward_Ledger.md) & [KTIP-0016](./KTIP-0016_Role_Separation_Simplification.md) (`v2.4.0.0`, `PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`):** The historical `UPGRADE_POS`, `UPGRADE_POMBL`, and `UPGRADE_MODELD` gates (including `BIP65` CLTV, Time Protocol v2, P2PKH block signatures, and Stake Min Depth v2 [`600` confs Mainnet -> PoS live at `#602+`; `30` Testnet]) were consolidated into **`UPGRADE_MODELD`** (`"ModelD"`, height `200` across Mainnet, Testnet, and Regtest) within the 3-enum `UpgradeIndex` (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`), while obsolete `UPGRADE_FAIRNESS` and `UPGRADE_HARDENING_V4` flags were removed. Core `PoS (1x) + live self-renewing PoL (1x–3x)` staking weights and `2/3` BFT LLMQ quorum signing (`floor(2N/3)+1`) remain intact, but under **3-tier role separation** and the **`45 / 35 / 20`** net split (settled via `BASE_NETWORK` `rewarddb`), Dual Mining pairs PoS Stakers (`17%` + `100%` tx fees immediate) and MN PoBLS Coordinators (`3%` accrued) with the **`10`-seat** non-MN ADAM miner committee (`5 Coin-Lock + 5 Free Entry`, `35%+` net pool; `10 KRISTA PoW-Lock` removed via `bad-txns-powlock-deprecated`) and `45%` steady-state Masternode allocation (`10%` Passive MN + up to `35%` Signer-Only LLMQ via lag-1 `"KTLQ"` at `202+` Mainnet / `201+` Testnet & Regtest, scaling `35% * max(1, M) / 25` when `M < 25` with surplus shifted 1:1 to ADAM miners).

## Abstract
This proposal specifies the **PoMPA (Proof of Multi-Proof Algorithm)** and **Dual Mining** consensus mechanism. PoMPA enhances standard Proof-of-Stake (PoS, `1x`) by adding live lock-preserving **Proof of Lock (`PoL`, up to `3x`)** under `UPGRADE_FAIRNESS` (Height `1`) *(voluntary `PoB 6x` and `PoM 1.25x` multipliers were pruned in `v2.0.0.1` / `PROTOCOL_VERSION = 71001`)*. Dual Mining allows PoS staking and ADAM cooperative PoW mining to run in parallel, securing the network under a dual-locking validation loop.

## Motivation
Standard PoS networks suffer from several consensus vulnerabilities, including:
1. **Nothing-at-Stake**: Stakers can sign blocks on competing forks simultaneously at zero cost.
2. **Wealth Centralization**: The richest staking wallets dominate block generation.
3. **Low Economic Velocity**: Holding coins passively in a wallet is highly rewarded, discouraging active network participation or lockups.

PoMPA introduces a dynamic staking weight model that rewards voluntary coin time-locking (`PoL`) rather than passive unlocked balances, while Dual Mining binds physical PoW to PoS blocks to completely resolve the Nothing-at-Stake problem.

## Specification

### 1. PoMPA Dynamic Weight Model
Staking kernel target evaluations (`CStakeKernel::CheckKernelHash()` in `src/kernel.cpp`) utilize a dynamically calculated staking weight multiplier computed via `CalculateMPAWeight()` once `Consensus::UPGRADE_POMBL` is active (`200` on Mainnet & Testnet, `300` on Regtest). As of `v2.0.0.1` (`71001`), `CalculateMPAWeight()` evaluates **`1. PoL (up to 3x, live self-renewing CLTV/CSV) -> 2. PoS (1x)`**, with 256-bit saturation protection at `nHeight >= 2280`:

$$
W_{\text{effective}} \in \left\lbrace W_{\text{PoL}}, W_{\text{PoS}} \right\rbrace
$$

Each tier is defined below:

#### A. Proof of Stake (PoS - Baseline Weight)
The baseline weight corresponds to standard, unlocked coins held in a wallet:

$$W_{\text{PoS}} = \text{Amount}$$

---

#### B. Proof of Lock (PoL - Live Self-Renewing Timelock Bonus)
Coins locked in outputs using absolute (`OP_CHECKLOCKTIMEVERIFY`) or relative (`OP_CHECKSEQUENCEVERIFY`) script timelocks of duration $L$ blocks receive a lockup multiplier:

$$W_{\text{PoL}} = \text{Amount} \times \left(1 + \gamma \cdot \min\left(\frac{L}{L_{\text{MAX}}}, 1.0\right)\right)$$

Where:
* $\gamma = 2.0$ represents a maximum 200% bonus (yielding up to a 3x weight multiplier).
* $L_{\text{MAX}} = 50,000$ blocks represents the maximum rewarded lock duration.
* Under `UPGRADE_FAIRNESS` (Height `1`), **live `TX_CLTV_TIMELOCK` self-renewal** enables any matured CLTV UTXO (even while its `OP_CLTV` lock height has not yet expired) to stake as a single-input coinstake provided `vout[1].scriptPubKey == prevout.scriptPubKey` and `vout[1].nValue >= prevout.nValue`, preserving both principal and lock script without breaking time-lock custody.

---

#### C. Pruned Multipliers (`PoB 6x` and `PoM 1.25x` Removed in `71001`)
* **Voluntary `PoB` (`6x`)** and **`PoM` (`1.25x`)** were pruned prior to launch in `v2.0.0.1` (`PROTOCOL_VERSION = 71001`). Automatic protocol burns of unclaimed Model D shares in `CoinBase` / `CoinStake` outputs still deduct permanently from `nMoneySupply`, while active Masternodes receive **10% Passive MN**, **10% LLMQ**, and **8/15 Validator** consensus payouts under Option A Model D.

---

### 2. Dual Mining & Staking Integration
Dual Mining couples PoS block validation with the ADAM cooperative PoW solver (running alongside cooperative ADAM PoW blocks, with alternating `2,500ms` `ADAM_SLOT_PRIORITY_WINDOW_MS` slot-opening priority and `v2.4.0.0` best-kernel UTXO selection + unified `800ms` default `-poscoordauctionms` coordinator PoS auction [`2,000ms` cap] via `src/adam/adam_pos_coord.cpp` once `UPGRADE_MODELD` is active). A cooperative PoS block (`IsProofOfStake()`) is only accepted by the network if:
1. The staking kernel check matches the target difficulty:

   $$\text{kernelHash} < \left\lfloor \frac{W_{\text{total}}}{100} \right\rfloor \times \text{Target}$$

2. The block header includes a quorum of valid, signed partial PoW solutions from elected ADAM miners.
3. The PoS block is double-signed by the staker's key (`vchBlockSig`) and the elected ADAM coordinator's key (`vAdamCoordinatorSig`, plus the dynamic BFT LLMQ `vQuorumSig` — `4-of-5`..`11-of-15` via `llmq::GetQuorumThreshold(N) = floor(2N/3) + 1` on `5 -> 9 -> 11 -> 15` quorums via `GetTargetQuorumSize` under `UPGRADE_HARDENING_V4` [Height `1`], replacing pre-V4 `3-of-5`..`8-of-15` — once `UPGRADE_MODELD` is active).

## Backward Compatibility
* PoMPA weights and Dual Mining are activated conditionally upon block height:
  - PoS staking activates at block height `200` on Mainnet/Testnet and `251` on Regtest (`Consensus::UPGRADE_POS`).
  - Standard Mode Version 12 block serialization (`Consensus::UPGRADE_POMBL`) activates at block height `200` (Mainnet & Testnet) or `300` (Regtest).
* Legacy PoW-only blocks prior to `UPGRADE_POS` do not evaluate PoMPA weights.

## Reference Implementation
* Weight calculations and kernel validation: `CalculateMPAWeight()`, `CStakeKernel::CheckKernelHash()`, and `CheckProofOfStake()` in `src/kernel.cpp`.
* Staking mining thread: `ThreadStakeMinter()` in `src/miner.cpp`.
* Coinbase and coinstake transaction validation: `CheckBlock()` in `src/main.cpp`.
