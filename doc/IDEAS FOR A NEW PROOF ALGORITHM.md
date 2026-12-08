**IDEAS FOR A NEW PROOF ALGORITHM**

> **Release Alignment (`v2.4.0.0` / `PROTOCOL_VERSION = 71011`):** Originally authored as the conceptual blueprint for KristaTech's Multi-Proof Algorithm (MPA) and ADAM cooperative consensus, this document has been aligned with production `v2.4.0.0` (`PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`, `SHMN_OFFER_PROTO_VERSION = 71011`; genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` unchanged): consolidated **3-epoch** upgrades (`Consensus::BASE_NETWORK` @ `0`, `Consensus::UPGRADE_MODELD` @ `200`, `Consensus::UPGRADE_TESTDUMMY`), active **`PoS + live self-renewing PoL (1x–3x)`** staking kernel (`CalculateMPAWeight`), `STAKE_SCAN_BATCH_SIZE = 256` / `ThreadPoSCoordAuction` (`800 ms`, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2,500 ms`), strict **KTIP-0016 3-tier role separation** (`0 -> 250 -> 4,200 KRISTA`, `10`-seat non-MN ADAM committee = `5` Coin-Lock + `5` Free Entry, `10 KRISTA` PoW-Lock deprecated with `bad-txns-powlock-deprecated`), **`45 / 35 / 20` Model D** net split (with `M < 25` LLMQ ramp-in), KTIP-0013 trustless shared masternodes (`OP_CTV`, `MuSig2`, `shmnoffer 71011`), and **KTIP-0015 `rewarddb`** accrued settlement.

**Existing proof concepts:**

1) Proof of Work (PoW)  
2) Proof of Stake (PoS)  
3) Proof of Content (PoC)  
4) Proof of Storage (PoSt or something like this)  
5) Proof of Burn (PoB)  
6) Proof of Service (PoSE)

**New proof concepts that can be used:**

1) Proof of Full Node (PoFN): This is actually provided and required by PoSE but still can be used for a base of a new proof / multi-proof concept.  
     
2) Proof of Many Transactions (PoMT): This concept looks for a proof that the user had made a certain number of transactions or maybe a certain amount of coins in a certain number of transactions. Other criteria can be set based on the transaction properties.  
     
**Multi-Proof-Algorithm (MPA) Mining Systems:**

1) **Active Production MPA Kernel (`PoS + live self-renewing PoL` under `UPGRADE_MODELD` @ `200`):** The production consensus system uses Proof-of-Stake (PoS) as the baseline (`nStakeMinDepthV2 = 600` confs on Mainnet -> PoS live at `#602+` from Block 2 first coinbase, `30` Testnet, `2` Regtest; Time Protocol v2 `15s` slots; `ADAM_SLOT_PRIORITY_WINDOW_MS = 2,500 ms`; `v2.4.0.0` `STAKE_SCAN_BATCH_SIZE = 256` & `ThreadPoSCoordAuction` `800 ms`) and layers on Proof-of-Lock (PoL) to determine the consensus weight of a block staking kernel. The total staking weight is dynamically computed via `CalculateMPAWeight()` in `src/kernel.cpp` (`MPA_WEIGHT_POL` -> `MPA_WEIGHT_POS`, seeded from `nHeight > 0` under `BASE_NETWORK`):
   
   - **Proof of Stake (PoS - Baseline):**
     
     $$W_{\text{PoS}} = \text{Amount}$$
     
     It is the `1.0x` base weight multiplier of standard staking UTXOs.
     
   - **Proof of Lock (PoL - Live Self-Renewing):**
     Applicable under `UPGRADE_MODELD` (`nHeight >= 200`) to UTXOs locked using block-height absolute (`OP_CHECKLOCKTIMEVERIFY`) or relative (`OP_CHECKSEQUENCEVERIFY`) timelocks of remaining duration $L$ blocks up to $L_{\text{MAX}}$:
     
     $$W_{\text{PoL}} = \text{Amount} \times \left(1 + \gamma \cdot \min\left(\frac{L}{L_{\text{MAX}}}, 1.0\right)\right)$$
     
     Where $\gamma = 2.0$ (giving up to a `3.0x` weight bonus) and $L_{\text{MAX}} = 50,000$ blocks. Canonical `TX_CLTV_TIMELOCK` outputs can also stake live without waiting for expiry via lock-preserving self-renewal (`IsValidPoLSelfRenewal`, permanently active under `BASE_NETWORK`), keeping `vin.size() == 1` and `vout[1]` locked at the same lock height and owner key hash (`>= prevout.nValue`).

   - **Historical Retired Staking Multipliers *(Retired in `v2.0.0.1` / `PROTOCOL_VERSION = 71001`)*:**
     Early MPA prototypes additionally tested voluntary `PoB` (`6.0x`) and `PoM` (`1.25x`) kernel multipliers, which were retired from `CalculateMPAWeight()` in `v2.0.0.1` (`71001`):
     - *Proof of Burn (PoB - Historical):* Coins sent to a registered burn address previously decayed via $W_{\text{PoB}} = \text{Amount} + \min(\text{BurnWeight}_{\text{active}}, \text{Amount} \times \beta)$ ($\beta = 5.0$, $T_{\text{MAX}}$ `nBurnDecayBlocks = 500,000` Mainnet / `10,000` Testnet/Regtest). In current `v2.4.0.0` (`BASE_NETWORK`), protocol-level supply deflation instead uses zero-UTXO `OP_RETURN <"KTBRN">` burns (`50%` of unclaimed LLMQ/miner slots) deducting directly from `nMoneySupply` with **zero** personal staking weight.
     - *Proof of Masternode (PoM - Historical):* Active Masternodes previously scaled staking weight via $W_{\text{PoM}} = C \times (1 + \alpha \cdot \min(t_{\text{active}} / T_{\text{MAX}}, 1.0))$ ($\alpha = 0.25$ under former `UPGRADE_FAIRNESS`, removed from `Consensus::UpgradeIndex` in `v2.3.1.0`; $T_{\text{MAX}}$ `nMasternodeUptimeLimit = 100,000` Mainnet / `10,000` Testnet/Regtest). Active `4,200 KRISTA` KTDIP3 Masternodes now earn solely through Model D's `45%` MN allocation (`10%` Passive MN + `35%` Signer-Only LLMQ) and `3%` PoS Coordinator share in `rewarddb`.

2) **LLMQ Quorum Signatures (Dynamic `5 -> 9 -> 11 -> 15` BFT BLS12-381):**
   The consensus leverages a deterministic dynamic Long-Living Masternode Quorum (LLMQ) over `4,200 KRISTA` KTDIP3 Masternodes (`evodb`, permanently active from Block `1` under `BASE_NETWORK`) using a **BLS12-381** compact aggregated signature architecture (`FORMAT_COMPACT_AGG_BLS = 0x02` flat `99B` certificates, or `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03` during `< 5` MN bootstrap fallback capping fallback Coin-Lock seats at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2`). Dynamic committee size $N$ scales via `GetTargetQuorumSize` (`5`, `9`, `11`, or `15` members by active Masternode count), and once `UPGRADE_MODELD` activates (height `200` on Mainnet, Testnet, and Regtest; `nAdamQuorumEnforcementHeight = 200`), `v12` block headers carry `vQuorumSig` enforcing a strict dynamic $\lfloor 2N/3 \rfloor + 1$ BFT supermajority via `llmq::GetQuorumThreshold(N)` (**`4-of-5`**, **`7-of-9`**, **`8-of-11`**, or **`11-of-15`**). Lag-1 `"KTLQ"` quorum receipts activate at **`202+` on Mainnet** (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`) and **`201+` on Testnet/Regtest** (`UPGRADE_MODELD + 1`, `IsModelDActive(nHeight - 1)`), routing `35%` steady state for $M \ge 25$ (scaling as $35\% \cdot \max(1, M)/25$ when $M < 25$, shifting unused share 1:1 to ADAM) strictly to verified `"KTLQ"` signers (`35% / N` each in `rewarddb`) with `-5` PoSe penalty recovery (`0` penalty for LLMQ non-signers).

**General Procedure/Approach (ADAM + MPA, `v2.4.0.0` / KTIP-0016)**

1) **Strict 3-Tier Role Separation (`0 -> 250 -> 4,200 KRISTA`):** `SelectAdamNodes` strictly excludes `masternodeKeys` (`4,200 KRISTA` KTDIP3) from `minerPool`. Non-MN miners populate `GetAdamMinerPool` via **`250 KRISTA` Coin-Lock** (`CLTV`, `100+` conf inputs, max `1` tx/block, `1` output/tx) or **`0 KRISTA` Free Entry** (adaptive `HashX11KVS` `15–19 bit` Mainnet / `12–16` Testnet / `8–12` Regtest, `20`-block challenge freshness, `240`-block lease, cap 150; `10 KRISTA` PoW-Lock is deprecated and rejected with `bad-txns-powlock-deprecated`). Masternodes act exclusively as `5 -> 9 -> 11 -> 15` LLMQ signers (`35%`), Passive MN (`10%`), and PoBLS Coordinator (`Primary` chosen uniformly over matured Active MNs via `SHA256D(adamSeed || "ADAM_MN_COORD_V6")`, with `45s` XOR-ranked fallback `GetAdamFallbackCoordinatorCandidates` when `>= 2` MNs exist; `+5` PoSe only for a missed primary Coordinator replaced on-chain, `-5` recovery for the active Coordinator, `nPoseReviveCooldownBlocks = 120` Mainnet).
2) **Rolling VRF Seed & `10`-Seat Non-MN Committee Election:** A rolling VRF seed is computed deterministically for each block height to elect `ADAM_MODELD_MINERS_COUNT = 10` non-MN miners: **`5` Coin-Lock (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`) + `5` Free Entry (`ADAM_MODELD_FREE_TRACK_QUOTA = 5`)** with bidirectional spillover up to `10` seats.
3) **`17`-Algorithm `3`-Permutation ADAM Puzzles (`4,080` V12 Permutations):** Elected committee miners execute lightweight PoW puzzles, with unlocked same-track standby substitution at `60s`.
4) **Coordinator Aggregation & Adaptive Threshold:** The PoBLS Coordinator aggregates verified solutions meeting `nAdamThresholdModelD = 5` on Mainnet and Regtest (`3` on Testnet; via `GetAdamThreshold()` / `GetAdamEffectiveThreshold()`), relaxing by `1` every `60s` after `120s` down to `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`.
5) **Dual-Signature Block Production & `45 / 35 / 20` `rewarddb` Settlement:** PoW miners or PoS/PoL stakers (`1x–3x` kernel) build `v12` block templates, attach verified `vAdamSolutions`, Coordinator VRF proof/signature, `vQuorumSig`, and lag-1 `"KTLQ"` receipt (`202+` Mainnet / `201+` TN-RT), and sign the block (`vchBlockSig`). After deducting the stateless `7%` `240`-block epoch Base Treasury (Period 0 = `17.00 KRISTA` gross / `15.81 KRISTA` net, `-2.15%` decay every `259,200` blocks), the `93%` net pool splits **`45%` Masternodes** (`10%` Passive `1.5810` + `35%` Signer-Only LLMQ `5.5335`) / **`35%` `10`-Seat ADAM Committee** (`5.5335`: `17.5%` CL + `17.5%` Free, `0.55335`/solved seat) / **`20%` Block Producer** (`3.1620` + `100%` tx fees; PoS `17%` Staker `2.6877` + `3%` Coordinator `0.4743`), with unclaimed LLMQ/miner slots split `50%` immediate `OP_RETURN <"KTBRN">` Burn + `50%` Accrued Treasury and deferred payouts settled via KTIP-0015 `rewarddb` (`4.20000000 KRISTA` Period 0 threshold, `2,880`-block inactivity flush, `259,200`-block sub-dust burn prune, max `16` flushes/block).

REFERENCES:

[1] https://en.bitcoin.it/wiki/Timelock
