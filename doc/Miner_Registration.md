# Non-Masternode Miner Registration System

To support cooperative block production under the **ADAM (A Decentralized Approach Model)** consensus framework, KristaTech Core (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) implements a **Non-Masternode Miner Registration System**.

Under **KTIP-0016 strict 3-tier role separation (`0 -> 250 -> 4,200 KRISTA`)**, **Masternodes (`4,200 KRISTA`, KTDIP3)** are **strictly excluded from the ADAM miner committee** (`SelectAdamNodes` excludes `masternodeKeys` from `minerPool`). Masternodes perform exclusively dynamic `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQ signing (up to `35%` net pool signer-only when `M >= 25`, scaling as `35% * max(1, M) / 25` when `M < 25` with unused share shifted `1:1` to ADAM miners), Passive MN queue rewards (`10%` net pool), and PoBLS Coordinator duties (`Primary` uniformly over matured Active MNs via `SHA256D(adamSeed || "ADAM_MN_COORD_V6")`, `45s` XOR-ranked fallback `GetAdamFallbackCoordinatorCandidates` over Active MNs when `>= 2` MNs exist, `800 ms` `ThreadPoSCoordAuction`; PoS Coordinator share `3%`). Non-Masternode nodes register via one of **two active tracks** to compete for the **`10`-seat ADAM miner committee (`ADAM_MODELD_MINERS_COUNT = 10`, `35%` base net pool = `0.55335000 KRISTA`/solved seat in Period 0, plus any `M < 25` LLMQ ramp surplus up to `68.60%` / `1.08456600 KRISTA`/seat, with `2,500 ms` ADAM slot priority protection)**, with rewards accrued in the **KTIP-0015 `rewarddb`** ledger.

---

## 1. Registration Methods

Non-Masternode miners participate through **two active cryptographic registration paths** (`250 KRISTA` Coin-Lock CLTV and `0 KRISTA` Free Entry Zero-Coin PoW). The legacy `10 KRISTA` Funded PoW-Lock path has been permanently deprecated and removed under KTIP-0016 (see Section 1.C below).

Under **`UPGRADE_MODELD`** (`"ModelD"`, height `200` across Mainnet, Testnet, and Regtest), the **`10`-seat ADAM miner committee** (`35.00%` steady-state base of the `93%` net block reward = `5.53350000 KRISTA`/block in Period 0, `15,936.48 KRISTA`/day; plus zero-inflation `M < 25` LLMQ ramp surplus `(35% - 35% * max(1, M) / 25)` shifted 1:1 to ADAM miners; `17.00 KRISTA` gross / `15.81 KRISTA` net after `7%` Base Treasury, `-2.15%` decay every `259,200` blocks) allocates **`5` Coin-Lock seats** + **`5` Free Entry seats** with **bidirectional spillover** up to `10` seats (`ElectDualTrackValidators`). Every solved committee seat earns an **equal `1/10` miner share (`3.50%+` net = `0.55335000 KRISTA` steady-state per solved seat in Period 0)** accrued in `rewarddb`, while unclaimed miner or LLMQ slots are split **`50%` immediate `OP_RETURN <"KTBRN">` burn + `50%` Accrued Treasury (`rewarddb`)**. Committee quorum threshold is **`nAdamThresholdModelD = 5`** on Mainnet & Regtest (`3` on Testnet), relaxing by `1` every `60s` after `120s` down to **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`** (with same-track standby substitution starting after `60s` every `30s`). From **`nAdamEmergencyLivenessHeight = 12165`** (Mainnet; `1` Testnet/Regtest), after **`EMERGENCY_LIVENESS_TIMEOUT_SECS = 300`**, `GetAdamEffectiveThreshold` relaxes below `3` down to `0` (`300s -> 2`, `360s -> 1`, `420s+ -> 0`) and `SelectAdamNodes` permits `< 3` (down to `0`) non-MN miners whenever an active MN Coordinator exists.

### A. Coin-Lock Registration (`lock`)
The **Coin-Lock** path lets a node lock collateral inside its own wallet to compete for **`5` dedicated seats (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`, `17.5%` net pool)** in the `10`-seat ADAM miner committee (plus bidirectional spillover into any unfilled Free Entry seats).
* **Collateral Amount:** **250 KRISTA** (`MINER_REGISTRATION_LOCK_AMOUNT = 250 * COIN`, enforced in mempool via `bad-txns-coinlock-amount-too-small` and in `GetAdamMinerPool`). Consensus and manual `registerminer lock` accept `250 KRISTA` Coin-Lock registrations at **all block heights** (`nHeight >= 1`), while background `AutoRegisterMiner` waits until height `>= 200` (`IsModelDActive`) so bootstrap rewards stay liquid.
* **Anti-Sybil Consensus & Wallet Limits:** Every input UTXO funding a `Coin-Lock` transaction must have at least **`ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100` confirmations** (`bad-txns-coinlock-input-immature`); consensus (`CheckBlock` / `ConnectBlock`), mempool (`AcceptToMemoryPoolWorker`), and `ExtractBlockMinerRegEntries` enforce at most **`1` `Coin-Lock` output per transaction** (`bad-txns-too-many-coinlock`) and **`ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1` `Coin-Lock` transaction per block** (`bad-blk-too-many-coinlock`); and the wallet/RPC/GUI layer enforces at most **`1` active `Coin-Lock` seat per wallet** (renewable within the last `240` blocks on Mainnet, or `15` blocks post-Model-D on Testnet/Regtest).
* **Timelock Duration:** Must be locked for at least **2,880 blocks** (`nRegPeriod`, ~24 hours at 30s block spacing on Mainnet; `100 blocks` on Testnet/Regtest once `UPGRADE_MODELD` is active, `2,880 blocks` pre-Model-D) from the registration height, and at most `currentHeight + 5,760` (`+2,880` over `nRegPeriod`). Default RPC and `AutoRegisterMiner` lock target is `currentHeight + 2,900` (`+20` confirmation buffer over the `2,880`-block Mainnet period).
* **Script Structure & Mandatory BLS+PoP Pinning (`MatchCoinLockRegistration`, `CheckRegistrationBlsBinding`):** Uses absolute `OP_CHECKLOCKTIMEVERIFY` (CLTV, enforced by consensus under `UPGRADE_MODELD` at height `200`) script outputs with a 33-byte compressed public key. Permanently under **`BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0`, rules active at `nHeight >= 1`)**, all Coin-Lock outputs MUST prepend **`<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP`**:
  ```text
  <blsPubKey(48B)> <blsPoP(96B)> OP_2DROP <pubkey(33B)> OP_DROP <locktime> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <pubkeyHash(20B)> OP_EQUALVERIFY OP_CHECKSIG
  ```
  Consensus and mempool validation strictly reject missing/invalid BLS keys or PoPs (**`bad-txns-minerreg-missing-bls`**), failed Proof-of-Possession checks (**`bad-txns-minerreg-bls-pop`**), or duplicate BLS keys already pinned/registered to another ECDSA owner (**`bad-txns-minerreg-dup-bls`**). Moreover, `VerifyAdamOrDip3Signature` enforces signing solely with that registration-pinned BLS key (stored in fork-aware `PinnedBLSEntry` tracking `blockHash` + active-chain predicate), and newly registered keys must wait **`ADAM_VRF_KEY_MATURITY = 100` blocks** before entering matured PoBLS fallback ranking (`RankValidatorsByPoBLSDistance`) or cold-start `0`-MN coordinator fallback priority (`SelectAdamNodes`). When Active Masternodes exist, MNs handle PoBLS Coordinator duties (`SelectAdamNodes` / `GetAdamFallbackCoordinatorCandidates`), and during LLMQ bootstrap (`< 5` MNs) Coin-Lock fallback LLMQ seats are capped at **`LLMQ_FALLBACK_COIN_LOCK_CAP = 2`**. The locked `250 KRISTA` never leaves the miner's wallet and becomes spendable again once the block height reaches the unlock target.

### B. Free Entry Zero-Coin PoW Registration (`pow`)
The **Free Entry (`0 KRISTA`)** path allows any node without `250 KRISTA` collateral to join the active miner pool immediately from Block `1` (`nHeight >= 1` via `BASE_NETWORK`) by solving a CPU-bound `HashX11KVS` puzzle.
* **Permanent `0 KRISTA` Open-Entry Seats (`ADAM_MODELD_FREE_TRACK_QUOTA = 5`):** Zero-Coin PoW remains **permanently open** from `nHeight >= 1` (`BASE_NETWORK`) with **`5` permanent permissionless seats** (`17.5%` net pool = `5 * 3.50%` = `0.55335000 KRISTA`/solved seat in Period 0) inside the `10`-seat ADAM miner committee (plus bidirectional spillover into any unfilled Coin-Lock seats), up to **`MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150`** active keys in the Zero-Coin pool (`0` Coordinator weight when Active Masternodes exist). Any newcomer with `0 KRISTA` can mine solo immediately without a faucet, pool, or exchange, accumulate `250 KRISTA` via `rewarddb` payouts, and upgrade to a dedicated Coin-Lock seat (or `4,200 KRISTA` Masternode).
* **CPU-Bound `HashX11KVS` Puzzle, Mandatory BLS+PoP Pinning, Adaptive Difficulty (`15–19` Bits Mainnet) & `20`-Block Challenge Freshness:**
  - Every Free Entry output MUST prepend **`<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP`** (`bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls`) and satisfy `MatchPoWLockRegistration` with **`nValue = 0`** and the **`0x01:0` sentinel input** (`IsZeroCoinPoWTransaction`):
    ```text
    <blsPubKey(48B)> <blsPoP(96B)> OP_2DROP <nonce(4B)> <challenge(32B)> <pubkey(33B)> OP_DROP OP_DROP OP_DROP <locktime> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <pubkeyHash(20B)> OP_EQUALVERIFY OP_CHECKSIG
    ```
  - `BuildZeroCoinRegistrationHeaderPrefix` / `ComputeZeroCoinRegistrationHash` constructs a deterministic 80-byte preimage:
    ```text
    "KRZC"[4] || Hash(challenge || blsPubKey)[32] || compressedPubKey[33] || "SYBILV4"[7] || le32(nNonce)[4]
    ```
    hashed with 7-level recursive **`HashX11KVS`** (`SolveMinerRegistrationPoW` uses `-genproclimit` or up to 4 threads).
  - **Base & Adaptive Difficulty (`nHeight >= 1` via `BASE_NETWORK`):** Base leading-zero targets (`GetZeroCoinPoWLimit` / `GetBasePoWLeadingZeroBits`) are **15 bits** on Mainnet (`0001ffff...`, ~14.8s 1-core CPU), **12 bits** on Testnet (`000fffff...`, ~1.8s), and **8 bits** on Regtest (`00ffffff...`, ~0.11s). `GetAdaptiveZeroCoinPoWLimit` / `GetAdaptivePoWExtraBits` deterministically adds **`+0..+4` extra bits** (`1x..16x`) anchored to the active Zero-Coin pool size at `pindexChallenge`:
    - `0–14` active keys: `+0` bits (`1x`: `15` bits Mainnet / `12` Testnet / `8` Regtest)
    - `15–34` active keys: `+1` bit (`2x`: `16` / `13` / `9` bits)
    - `35–69` active keys: `+2` bits (`4x`: `17` / `14` / `10` bits)
    - `70–109` active keys: `+3` bits (`8x`: `18` / `15` / `11` bits)
    - `110+` active keys (up to cap 150): `+4` bits (`16x`: **`19` bits Mainnet** / **`16` bits Testnet** / **`12` bits Regtest**)
  - **Challenge Window (`20` Blocks):** `GetZeroCoinChallengeWindow(nHeight)` enforces **`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3 = 20` blocks** at `nHeight >= 1` (`18` blocks in mempool / `registerminer pow` lag check; solvers automatically refresh the challenge if the chain tip drifts by `12` blocks).
* **Idle-Until-Elected Operation & `getadammininginfo` Telemetry:** Registered miners burn **zero 24/7 CPU** while waiting; only committee-elected seats solve one short puzzle per block. Use **`getadammininginfo`** to inspect live track pool counts, adaptive bit targets, selection probability, and estimated daily rewards before registering.
* **Consensus & Wallet Safety:** The registration transaction uses a **`0 KRISTA`** output (`nValue = 0`) and the sentinel input outpoint **`0x01:0`** (at most `1` per block [`bad-blk-too-many-zerocoin-pow`] and up to `CTxMemPool::MAX_MEMPOOL_ZEROCOIN_REGS = 16` network-wide in mempool [`mempool-zerocoin-limit`]; keys already active in `GetAdamMinerPool` are rejected from mempool with `bad-zerocoin-pow-already-active`). Consensus rules (`CheckTransaction`) grant an explicit exception for valid `IsZeroCoinPoWTransaction` scripts, and the wallet treats sentinel `0x01:0` inputs like coinbase inputs (no false wallet double-spend conflicts), commits Zero-Coin PoW transactions to `wallet.dat` only after mempool acceptance, and limits each wallet to at most **`1` active Free Entry (`0 KRISTA`) seat** and **`1` active Coin-Lock (`250 KRISTA`) seat** alongside unlimited `4,200 KRISTA` Masternodes.
* **Short Lease Duration (`240` Blocks):** Zero-Coin PoW registrations have a **`240`-block** (`~2 hours` on Mainnet; **`50` blocks** on Testnet/Regtest post-Model-D) active lease (`ADAM_ZEROCOIN_POW_REG_PERIOD_V2 = 240`, wallet/RPC locktime `currentHeight + GetZeroCoinRegPeriod + 20`, i.e., `+260` on Mainnet; renewable in the final `24` blocks on Mainnet or `8` blocks post-Model-D on Testnet/Regtest).

### C. Deprecated & Removed: `10 KRISTA` Funded PoW-Lock
Under **KTIP-0016 (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`)**, the former **`10 KRISTA` Funded PoW-Lock** (`POW_LOCK_REGISTRATION_AMOUNT`) track remains **permanently deprecated and removed**:
* **`MatchPoWLockRegistration` Zero-Coin Only:** `MatchPoWLockRegistration` is retained **solely for `0 KRISTA` Free Entry (`IsZeroCoinPoWTransaction`)** registrations.
* **Unconditional `"bad-txns-powlock-deprecated"` Rejection:** Any non-zero `MatchPoWLockRegistration` output (i.e., any `txout.nValue > 0` or non-sentinel `MatchPoWLockRegistration` transaction) is rejected unconditionally with **`"bad-txns-powlock-deprecated"`** across consensus (`CheckTransaction` in `src/consensus/tx_verify.cpp`, `CheckBlock` & `ConnectBlock` in `src/main.cpp`), mempool (`AcceptToMemoryPoolWorker`), block assembly (`CreateNewBlock` / `ExtractBlockMinerRegEntries`), RPC (`registerminer`), and Qt (`MinerHubWidget`).
* **Consolidated `Consensus::UpgradeIndex` (3 Entries) & Historical Context:**
  KristaTech consolidates its `Consensus::UpgradeIndex` enum from 15 legacy flags down to **3 active entries** (with genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` strictly unchanged — zero chain reset):
  1. `BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0`): Base network + permanent Block-1 rules (`nHeight >= 1`), including SegWit/Taproot, UTXO Hygiene, Adaptive Registration PoW (`15–19` bit Mainnet / `12–16` Testnet / `8–12` Regtest, `20`-block challenge window, `240`-block lease, cap 150), KTDIP3 Deterministic Masternodes (`protx`, plus KTIP-0013 Rev 3 Shared Masternodes with `0xfffffffd` instant cooperative exit), and KTIP-0015 `rewarddb`.
  2. `UPGRADE_MODELD` (`"ModelD"`, height `200` on Mainnet, Testnet, and Regtest): Unified Block-200 Hybrid Transition Epoch absorbing PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2, P2PKH block signatures, Stake Min Depth v2 (`600` confs Mainnet -> PoS live at `#602+`; `30` Testnet), `10`-seat ADAM/PoMBL cooperative mining, PoBLS coordinator handover (`800 ms` `ThreadPoSCoordAuction`), and KTIP-0016 Model D (`45/35/20`, with `M < 25` early-MN LLMQ ramp-in) economics. `"KTLQ"` LLMQ quorum receipts are enforced from Block `202+` on Mainnet (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`) and Block `201+` on Testnet/Regtest (`nTreasuryGovernanceStartHeight = 200`).
  3. `UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NO_ACTIVATION_HEIGHT = -1`): Standard test/upgrade harness placeholder.
  *Historical note:* Pre-`v2.3.1.0` releases referenced legacy `UpgradeIndex` flags (`UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, `UPGRADE_POMBL`) and pre-KTIP-0016 `15`-seat (`8 MN + 2 Coin-Lock + 3 Funded PoW-Lock + 2 Free`) / `11`-seat (`7 + 1 + 3`) committee layouts. Those flags are removed from `Consensus::UpgradeIndex`, and their active rules now reside permanently in `BASE_NETWORK` and `UPGRADE_MODELD`.

---

## 2. Command-Line & Configuration Options (Regtest Only)

On **Regtest (`-regtest`) only**, deterministic public/private keys are derived at startup to support local unit and functional test suites (never active on Mainnet or Testnet).

### `-adamminerseed` *(Regtest Only)*
- Configures the base seed string from which the 20 Regtest deterministic keys are derived.
- **Default:** `"adam_miner_seed_"`
- **Usage:**
  ```bash
  ./src/kristatechd -regtest -adamminerseed=my_secret_miner_seed_string
  ```

---

## 3. RPC Commands

Miners and operators interact with the registration system using these JSON-RPC commands:

### `registerminer`
Builds, signs, and broadcasts a miner registration transaction (automatically pairing a deterministic BLS12-381 key via `DeriveBLSFromCKey` + Proof-of-Possession `SignPoP` in `wallet.dat`, prepending `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP`, binding `Hash(challenge || blsPubKey)` with `"KRZC" ... "SYBILV4"` for `pow`, and selecting $\ge 100$-confirmation UTXOs via `CCoinControl` for `250 KRISTA` `Coin-Lock`). Rejects early with a descriptive error if the node is still in Initial Block Download (`IsInitialBlockDownload`), if the wallet lacks private key ownership for the target pubkey, if the wallet already holds an active or pending registration in the requested track outside its renewal window (`1` active `250 KRISTA` `Coin-Lock` seat + `1` active `0 KRISTA` `Free Entry` seat per wallet; immediate `0 -> 250 KRISTA` upgrade via `registerminer lock` permitted anytime), if the key is already active/pending in the mempool, or if `CTxMemPool::MAX_MEMPOOL_ZEROCOIN_REGS` (`16`) pending Zero-Coin PoW transactions are already queued in the mempool (`mempool-zerocoin-limit`, with each wallet guarding its own local pending `zeroCoinSentinel` entry). Passing any non-zero `MatchPoWLockRegistration` output at consensus or mempool level is rejected with `"bad-txns-powlock-deprecated"`.

#### Arguments:
1. `mode` (string, required): The registration mode, must be either `"lock"` (`250 KRISTA` Coin-Lock CLTV) or `"pow"` (`0 KRISTA` Free Entry Zero-Coin PoW).
2. `target` (string/numeric, optional):
   - For `"lock"`: Target unlock block height (must be a block height `< 500,000,000` [`LOCKTIME_THRESHOLD`], $\ge \text{current height} + \text{nMinLockPeriod}$ [`2,880` on Mainnet, `100` on post-Model-D Testnet/Regtest], and $\le \text{current height} + 5,760$; defaults to `current height + 2,900` if omitted).
   - For `"pow"`: Current tip block hash used as the puzzle challenge (defaults to `chainActive.Tip()->GetBlockHash()` if omitted or `""`; must be within the mempool challenge window `GetZeroCoinChallengeWindow - 2` = `18` blocks).
3. `address_or_pubkey` (string, optional):
   - A KRISTA address or hex-encoded compressed public key belonging to the local wallet. If omitted or `"default"`, a fresh key is automatically allocated from the wallet keypool (or `GetAdamDeterministicPubKey(0)` on Regtest).

#### Example (1-Argument Automatic Mode):
```bash
# Automatically picks best block hash + fresh wallet key (0 KRISTA Free Entry Zero-Coin PoW)
./src/kristatech-cli registerminer pow

# Automatically picks current height + 2900 + fresh wallet address (250 KRISTA Coin-Lock, manual RPC valid at any height)
./src/kristatech-cli registerminer lock
```

#### Example (Explicit Coin-Lock):
```bash
# Lock 250 KRISTA until block height 3800 for a wallet address
./src/kristatech-cli registerminer lock 3800 KTiwjsc71G7gyd3yhk6Ycrg3DFLy1wq7G8J
```

#### Example (Explicit Free Entry Zero-Coin PoW):
```bash
# Fetch best block hash
best_hash=$(./src/kristatech-cli getbestblockhash)
# Get a compressed pubkey to register
pubkey=$(./src/kristatech-cli validateaddress KTiwjsc71G7gyd3yhk6Ycrg3DFLy1wq7G8J | jq -r .pubkey)
# Submit 0-KRISTA Free Entry PoW registration
./src/kristatech-cli registerminer pow "$best_hash" "$pubkey"
```

### `getadamminers`
Returns the list of all currently active and registered pool entries (`index`, `address`, `pubkey`, `track` [`"masternode"`, `"coin_lock"`, `"zerocoin_pow"`, `"bootstrap"`], and `unlock_height`), backed by the persistent LevelDB **`adamregcache_v5`** block registration cache (`CCachedBlockRegEntry::blsPubKey` and reorg-safe block-hash-keyed `vBootstrapBlockKeys`) so cold-start queries complete in milliseconds without rescanning historical blocks from disk. (Legacy `"pow_lock"` entries are no longer emitted.)

#### Example:
```bash
./src/kristatech-cli getadamminers
```

### `getadammininginfo`
Returns live ADAM validator track pool metrics, adaptive Zero-Coin Free Entry PoW parameters, and estimated daily rewards under KTIP-0016 Model D:
* Top-level fields: `blocks`, `next_height`, `model_d_active`, `active_mns`, `llmq_ramp_target_mns` (`25`), `llmq_effective_pct`, `adam_effective_pct`, `block_reward`, `validator_share_per_seat` (`3.50%+` of net reward = `0.55335000 KRISTA` steady-state in Period 0, higher when `active_mns < 25`), `blocks_per_day` (`2,880`).
* `adaptive_pow.zerocoin`: `active_pool`, `pool_cap` (`150`), `base_bits` (`15` Mainnet / `12` Testnet / `8` Regtest), `extra_bits` (`0..4`), `bits` (`15..19` Mainnet), `multiplier` (`1..16`), `target`, `challenge_window` (`20`), `lease_blocks` (`240` Mainnet / `50` post-Model-D Testnet & Regtest).
* `tracks`: Per-tier/track summary for `masternode` (`role`: `"LLMQ (35%) + Passive MN (10%) + PoBLS Coordinator (3% PoS)"`), `coin_lock` (`5` seats), and `zerocoin_pow` (`5` seats, `pool_cap: 150`), each with `active_pool`, `seats`, `est_selection_pct`, `est_daily_hits`, and `est_daily_krista`.

#### Example:
```bash
./src/kristatech-cli getadammininginfo
```

---

## 4. Consensus & Democratic Verification

When a block is constructed or validated (`BASE_NETWORK` active from `nHeight >= 1`; `UPGRADE_MODELD` and `nAdamQuorumEnforcementHeight = 200` active from block `200` on Mainnet [`0` Testnet/Regtest]; `nAdamEmergencyLivenessHeight = 12165` Mainnet [`1` Testnet/Regtest]; `nAdamQuorumResilienceHeight = 16600` Mainnet [`1` Testnet/Regtest]), the node scans the active miner pool. From `nAdamQuorumResilienceHeight`, `GetAdamMinerPoolSnapshot` (`src/adam/adam_registration.cpp`) also excludes inactive or PoSe-banned MN owner keys from the ADAM miner pool. For the elected miner set:
1. The blockchain validates that each Coin-Lock registration transaction output remains **unspent** and that no non-zero `MatchPoWLockRegistration` output appears (`bad-txns-powlock-deprecated`).
2. The consensus engine verifies that the registration has not expired (the timelock / lease is still active and has remaining blocks).
3. Permanently under **`BASE_NETWORK` (`nHeight >= 1`)**, `CheckRegistrationBlsBinding` and `GetAdamMinerPool` require valid `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` pinning on all active Coin-Lock and Zero-Coin Free Entry entries (`VerifyAdamOrDip3Signature` enforces signing solely with that pinned BLS key, tracked in fork-aware `PinnedBLSEntry` with `blockHash` + active-chain predicate), and enforce **`ADAM_VRF_KEY_MATURITY = 100` blocks** before newly registered keys enter matured PoBLS distance ranking (`RankValidatorsByPoBLSDistance`) or cold-start `0`-MN coordinator fallback priority (`SelectAdamNodes`).
4. The node outputs warnings to the log when a registered miner's lease/timelock is expiring soon (`240`, `100`, `20`, `5` blocks remaining for Coin-Lock; `24`, `10`, `5` blocks remaining for Zero-Coin Free Entry) to alert the operator to renew their registration.

---

## 5. Automatic Miner Registration (`setgenerate`)

When a node enables block generation (via `setgenerate true` or `gen=1` in config), `BitcoinMiner` gates automatic miner registration strictly via **`!amnodeman.GetActiveMasternodesCopy().empty()`** (so nodes without an active local Masternode are not blocked by `fMasterNode` config alone; on non-Regtest networks it also waits for IBD completion and `masternodeSync.IsSynced()` once `IsModelDActive(height + 1)`), and `AutoRegisterMiner` manages registration in the background:

1. **Active Pool, Renewal Window & Automatic `0 -> 250 KRISTA` Promotion Check**:
   The engine checks `GetAdamMinerPoolDetailed` (plus pending mempool/unconfirmed wallet registrations) to see if the wallet already holds an active `masternode` or `coin_lock` registration with more than `240` blocks (`15` blocks post-Model-D on Testnet/Regtest) remaining; if so, auto-registration exits silently. If the wallet only holds an **unfunded** entry (`zerocoin_pow` or `bootstrap`), `AutoRegisterMiner` stays silently idle while `IsModelDActive` is false or matured ($\ge 100$-conf) funds are below `250.01 KRISTA`, and **automatically promotes** the node directly to a **`250 KRISTA` Coin-Lock** seat once `IsModelDActive(nCurH)` is true and matured ($\ge 100$-conf) coins total at least `250.01 KRISTA`.

2. **Spam Prevention**:
   To prevent registration transaction spam, the engine tracks the height of the last broadcasted registration. If a registration was sent less than **50 blocks** ago, auto-registration is deferred (with a 20-block backoff on UTXO/creation errors).

3. **Key Management & BLS+PoP Pinning**:
   The engine automatically derives and persists the deterministic BLS12-381 key (`DeriveBLSFromCKey` -> `minerBlsKey`) for the miner public key and signs its Proof-of-Possession (`SignPoP`) to prepend `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP`. If the wallet is locked, it logs a warning:
   `AutoRegisterMiner: Wallet is locked. Cannot auto-register. Please unlock your wallet or run registerminer manually.`

4. **Mode Selection & Collateral Check**:
   The engine evaluates the wallet's matured ($\ge 100$-confirmation) balance, track occupancy, and current block height to select between the two active tracks:
   - **Coin-Lock (PoL) Mode (`250 KRISTA`):** If the current block height is $\ge$ `200` (`IsModelDActive`), matured ($\ge 100$-confirmation) UTXOs total at least **250.01 KRISTA** (`MINER_REGISTRATION_LOCK_AMOUNT + 0.01 KRISTA` fee buffer), and either the wallet is renewing its expiring `Coin-Lock` seat or total active/pending `Coin-Lock` seats are below **`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`** (gated by `IsCoinLockStaggerTurn` in `src/miner_autoreg.cpp` to stagger competing auto-registrations across heights), the engine constructs a Coin-Lock CLTV transaction (with `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` prefix) locked until **`currentHeight + 2,900`**. Expired unconfirmed pure self-send `TX_ADAM_COINLOCK` transactions are automatically abandoned by `CWallet::SweepExpiredCoinLockRegistrations` (`src/wallet/wallet.cpp`) so stale registrations cannot permanently block a wallet's Coin-Lock quota (explicitly surfaced with `"abandoned": true` when `confirms == 0` in `WalletTxToJSON`).
   - **Free Entry Zero-Coin PoW Mode (`0 KRISTA`):** Otherwise (below height `200`, matured balance `< 250.01 KRISTA`, or all `5` Coin-Lock slots are already occupied/pending), if the wallet holds no active unfunded seat yet and no other Zero-Coin PoW transaction is pending in the mempool (`zeroCoinSentinel`), it solves the adaptive **`HashX11KVS` Zero-Coin Free Entry PoW puzzle** (`GetAdaptiveZeroCoinPoWLimit`, `15–19` bits on Mainnet, binding `Hash(challenge || blsPubKey)` under `"KRZC" ... "SYBILV4"`) and creates a `0`-value registration transaction (with `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` prefix and `0x01:0` sentinel input) for **`GetZeroCoinRegPeriod(currentHeight + 1) + 20`** blocks (`260` on Mainnet) without spending any UTXO.

5. **Broadcast**:
   The resulting transaction is validated by `AcceptToMemoryPool`, committed, and broadcast to the network.

---

## 6. Qt Wallet Miner Hub

KristaTech-Qt provides a dedicated **MINER HUB** TopBar navigation tab (`src/qt/kristatech/minerhubwidget.cpp`), cleanly separated from the **HOME** overview (which displays the **5-card KPI strip** `Total Balance` / `Spendable` / `Locked Collateral` / `Immature Rewards` / `Accruing Rewards`, `Recent Transactions`, and reorderable drag-and-drop right-column cards `Earnings Snapshot`, `Node & Consensus`, and `My Masternodes`):
* **1-Click Cooperative CPU Mining Toggle**: Enables/disables internal multi-threaded CPU mining (`GenerateBitcoins`) with a configurable thread stepper (`-` / `+`).
* **Standalone TopBar Tab & Full Screen (`F11` / `Esc`) Monitoring Mode**: Switching to **MINER HUB** from the top navigation bar opens the full Cooperative Miner & Validator workspace, including a **1-Click `Full Screen` (`F11` / `Esc`)** toggle and **`Hide Track Cards` / `Register Tracks`** visibility toggle.
* **Non-Blocking Contextual 1-Click Track Registration (2 Active Track Cards)**: Displays side-by-side registration cards for **Coin-Lock (`Dedicated Seat — Coin-Lock (250 KRISTA)`, `5` dedicated seats, `17.5%` net)** and **Free Entry (`Free Entry — Zero-Coin PoW (0 KRISTA)`, `5` permanent slots, `17.5%` net, cap 150, adaptive `HashX11KVS` diff)** with live per-wallet seat state (`Coin-Lock Pending...`, `Coin-Lock Active (Xb left)`, `Renew Coin-Lock (250 KRISTA)`, `Register Coin-Lock (250 KRISTA)`, `PoW Seat Pending...`, `Zero-PoW Active (Xb left)`, `Free Entry Pool Full (150/150)`, `Renew Free Entry (0 KRISTA)`, `Register Free Entry (0 KRISTA)`). Free Entry PoW solving runs asynchronously on a background worker thread (`Solving PoW...`) so the Qt GUI remains responsive.
* **5-Metric Summary Strip & Live Validator/Committee Role Table**: The summary strip tracks `My Registered Seats`, `Rewards Won`, `Total Earned`, `Immature (101 Conf)`, and `Accruing (Auto-Flush)`. Below it, the roster table displays all local wallet registrations (`Lock 250` Coin-Lock, `Zero-PoW` Free Entry), Block `1..199` coinbase fallback keys (`Bootstrap`), active/controller Masternodes (`activemasternode.conf` & `wallet.dat` `mnmeta`), and active unregistered external RPC miners (`cpuminer (CPU)` / `ccminer (GPU)` polling within the last 65s, pinned at the top with an inline `Reg` menu offering `Register Free Entry (0 KRISTA + PoW)` and `Register Coin-Lock (250 KRISTA)`, and explicit `Registration Not Possible` feedback if wallet quotas or mature balance requirements are unmet). Each row shows live execution state, next-block committee role alongside the active hash algorithm (`X11KVS` in Bootstrap Blocks `1..199`, or `algo1→algo2→algo3` V12 3-permutation puzzle pipeline across 17 algorithms / 4,080 permutations in ADAM Blocks `200+`), remaining lock blocks with percentage (`Pending` while unconfirmed), cumulative rewards won plus live KTIP-0015 `Accruing` ledger balances (` • +X pending flush (~Yb)` when a ledger flush is queued), solved committee puzzle counts, external miner last-seen age (`Xs ago`), and `Copy`, `CLI` (`cpuminer` command), `Edit` (label), `Renew`, and `Reg` row action buttons.
* **Live `Puzzles` Counter, Multi-Dimensional Filters & Sorting**: The Miner Hub header displays a live `Puzzles: X / Y (Min T) • Zs / 30s` solution counter and block-age badge (`lblAdamSolutionsLive`), while the roster toolbar provides `All` / `Active` / `Elected` / `Ext RPC` / `VPS MN` / `Expired` filter pills, a Track dropdown (`All Tracks`, `Masternode`, `Coin-Lock (250)`, `Zero-Coin (0)`, `Unregistered`), live address/alias search, `X / Y` row count, and clickable column sorting.
