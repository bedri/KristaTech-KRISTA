# KristaTech Masternode Setup Guide (VPS / Cold Node)

This guide provides the necessary steps to securely set up a Masternode (Cold Node) on the KristaTech (KRISTA) network (**v2.6.0.0**, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`; peers `< 71012` are rejected). Thanks to the **Multinode** support and dynamic network mapping used in the modern wallet version, specifying the external IP address (`masternodeaddr`) in the VPS configuration is no longer required. Under KTIP-0016 strict 3-tier role separation (`0 -> 250 -> 4,200 KRISTA`), `4,200 KRISTA` KTDIP3 Masternodes focus exclusively on **BFT LLMQ quorum signing (up to `35%`, scaling `M/25` for `M < 25`)**, the **Passive MN queue (`10%`)**, and **PoBLS Coordinator duties (`3%` PoS share)**, and are excluded from ADAM mining seats (`rewarddb` accrued payouts). If you wish to co-fund a single `4,200 KRISTA` Masternode across up to 5 independent wallets without custodial trust under **KTIP-0013 Rev 3**, see [Trustless_Shared_Masternode_Demo.md](Trustless_Shared_Masternode_Demo.md).

---

## 1. Requirements

To run a Masternode, you will need:
* **Collateral:** Exactly **4200 KRISTA** coins.
* **Cold Wallet (Controller Wallet):** KRISTA-QT (Desktop GUI Wallet). Holds your coins securely and manages the masternode activation.
* **Hot Wallet (VPS Node / Server):** A Virtual Private Server (VPS) that runs 7/24.
  * **Recommended VPS Specifications:**
    * Operating System: Ubuntu 24.04 or 26.04 LTS (x64)
    * Hardware: At least 1 vCPU, 2 GB RAM, 20 GB SSD
    * Network: 1 Static IPv4 address
    * Default Port: `27999` (Masternodes are required to run on this port)

---

## 2. Step 1: Cold Wallet (Controller) Configuration

### Option A: GUI 1-Click Wizard (`Create Masternode Controller`) — Recommended

You can set up the entire Cold Controller side directly from the desktop GUI with all aliases, 15-confirmation drafts, and encrypted operator keys saved automatically inside `wallet.dat` (`mnmeta` — `masternode.conf` is retired):

1. Open your **KRISTA-QT** wallet, wait for sync, and ensure you have at least `4200 KRISTA` (+ small network fee) available.
2. Open **`MORE ▾ -> Masternodes`** in the TopBar (or click the **MASTERNODES** tab directly if **Settings -> Display & Units -> `Pin advanced tabs to top bar`** is enabled) and click **Create Masternode Controller** at the bottom-right.
3. **Step 1 (Intro)**: The wizard checks your wallet for an existing unlocked `4200 KRISTA` UTXO (or prepares to create one automatically). Click **NEXT**.
4. **Step 2 (Name)**: Enter a unique alias without spaces (e.g., `mn1`) and click **NEXT**.
5. **Step 3 (Address & BLS Key)**:
   - Enter your VPS public IPv4 address (e.g., `157.90.130.224`) and P2P port (`27999` default; Rule 8 supports multiple nodes on the same IP).
   - Leave **Operator BLS Public Key (optional)** blank to have the wallet automatically generate and store the encrypted operator ECDSA+BLS keypair (`DeriveBLSFromCKey`) in `wallet.dat` and output `<alias> <privkey> <bls_privkey_hex>`, **or** paste an external `<opPub>:<opPoP>` (or 288-hex `<opPub><opPoP>` from `protx bls_generate` / `protx bls_pop` on an independent Hot Operator node — v2 `blsPoP` is required from Height `1` under `BASE_NETWORK`) to separate operator signing (`operatorPubKey=<hex>`).
   - Click **CREATE**.
6. The wallet automatically creates/locks the `4200 KRISTA` collateral UTXO (for fragmented wallets with `>600` small inputs, it applies a largest-first coin-selection fallback and offers a **direct UTXO consolidation** prompt upon `TransactionTooLarge` before retrying), persists the draft/alias/keys inside `wallet.dat`, and displays a **Masternode Created** popup with the `activemasternode.conf` line (`<alias> <privkey> <bls_privkey_hex>`, or `operatorPubKey=<hex>` when using an external operator BLS key). Click **COPY LINE** and apply it to `~/.kristatech/activemasternode.conf` on your VPS (Step 2 below). You can also re-export a locally stored operator line later from **Info -> Export** after unlocking your wallet.
7. While waiting for maturity, the pending collateral row displays a live **`"Confirming (X/15)"`** progress badge. Once the collateral reaches **15 confirmations**, simply click **Start** on that row in **`MORE ▾ -> Masternodes`** — the wallet automatically signs and broadcasts the KTDIP3 `ProRegTx` on-chain registration (`PRE_ENABLED` while in mempool, `ENABLED` after 1 block). You can monitor aggregate node status from the reorderable **My Masternodes** card on the **HOME** overview.

> [!NOTE]
> **Upgrading from an older `masternode.conf` setup:** When you start a modern KRISTA node, any existing `masternode.conf` in your data directory is migrated once into `wallet.dat` (`mnmeta` + keystore) and archived as `masternode.conf.migrated` (`0600` permissions, with plaintext WIF private keys automatically redacted as `***REDACTED***`). If the wallet is encrypted and locked at startup, metadata loads right away while private key import finishes automatically as soon as you unlock the wallet.

---

### Option B: Manual Console Setup (Advanced)

Perform the following steps sequentially on your desktop GUI wallet where you hold your KRISTA coins:

### 2.1. Generate a Masternode Address and Send Collateral
1. Open your desktop wallet and wait for it to fully sync.
2. Go to the **Receive** tab, give your masternode a label (e.g., `mn1`), and generate a new address.
3. Send **exactly 4200 KRISTA** to this address.
4. Wait for the transaction to receive at least **15 confirmations** on the blockchain.

> [!IMPORTANT]
> Ensure that the transaction fee is not deducted from the 4200 KRISTA amount when sending in Step 3. After the transaction is sent, you must have a single UTXO containing exactly `4200 KRISTA`.

### 2.2. Generate Masternode Keys (ECDSA & BLS)
1. From the wallet menu, go to **Settings -> RPC Debug Console** (or click the **Debug Console** icon in the TopBar).
2. Type the following command to generate a unique ECDSA keypair (plus derive/generate an operator BLS key via `protx bls_generate` for separated Hot/Cold KTDIP3 setups):
   ```bash
   createmasternodekey
   ```
   ```bash
   protx bls_generate
   ```
   *The console will display a long private key (e.g., `93HaYBVUCYjEMeeH1Y4sBGLALQZE1Yc1K64xiqgX37tGBDQL8Xg`). Copy and save this key securely. This is your **Masternode Private Key (ECDSA)**.*
3. **(Optional / Legacy)** BLS12-381 signing keys are deterministically derived from each Masternode or validator `secp256k1` ECDSA private key via `DeriveBLSFromCKey` (`BLST_KeyGen(sk_ecdsa)` / HKDF-SHA256) and automatically persisted in `wallet.dat` (`AddBLSKey`, or on demand via the 1-argument `setblsprivkey <address>` RPC). Manual BLS key generation is therefore **not required**; `createblsprivkey` is retained strictly as an optional legacy override:
   ```bash
   createblsprivkey
   ```
   *If invoked manually, the console outputs a 64-character hex BLS secret key. In standard deployments, leave the optional 3rd column of `activemasternode.conf` blank so the daemon deterministically derives and pins the canonical `DeriveBLSFromCKey` keypair.*

### 2.3. Get the Collateral Transaction Output (UTXO Information)
1. In the debug console, run:
   ```bash
   getmasternodeoutputs
   ```
2. The output will look like this:
   ```json
   [
     {
       "txhash": "b2c0199e7152063fb55848c9497e28a47895e6cd4fb5d7c34b69c45a7b6b1234",
       "outputidx": 0
     }
   ]
   ```
   Note down the `"txhash"` (Transaction ID) and `"outputidx"` (Output Index).

### 2.4. Register on-chain & Manage Alias in `wallet.dat` (CLI / Debug Console)
Instead of editing a plaintext `masternode.conf` file (and the retired `startmasternode` / `listmasternodeconf` / `createmasternodebroadcast` RPCs), KTDIP3 registration and local aliases live directly in `wallet.dat`:
1. Submit the on-chain registration once your `4200 KRISTA` collateral has `>= 15` confirmations (under `BASE_NETWORK` permanent Block-1 rules from Height `1`, `ProRegTx` v2 requires `<OPERATOR_BLS_POP>` from `protx bls_generate` unless the operator secret key resides locally in `wallet.dat`; in the GUI Wizard Step 3 this pair is entered as `<opPub>:<opPoP>`):
   ```bash
   protx register <txhash> <outputidx> <YOUR_VPS_IP:27999> <COLLATERAL_OWNER_ADDR> <OPERATOR_BLS_PUBKEY> <VOTING_ADDR> 0 <PAYOUT_ADDR> <OPERATOR_BLS_POP>
   ```
2. Assign a friendly local alias in `wallet.dat` and verify:
   ```bash
   protx set_alias <txhash>:<outputidx> mn1
   protx wallet_list
   ```
3. You can also remove local alias metadata later with `protx remove_meta mn1 [unlock_collateral]` (active on-chain collaterals remain safely locked).

---

## 3. Step 2: Hot Wallet (VPS Server) Configuration

Follow these steps on your VPS to set up and configure the KRISTA daemon (`kristatechd`).

### 3.1. Install Required Dependencies
Update system packages and install prerequisites on your Ubuntu server (`libgmp-dev` is required; build `blst` 0.3.17, `sqlite` 3.46.1, and Berkeley DB 4.8 via `depends/`, or use `libsqlite3-dev` + `./contrib/install_db4.sh` / `--with-incompatible-bdb` — zero OpenSSL needed, see [build-unix.md](build-unix.md)):
```bash
sudo apt update && sudo apt upgrade -y
sudo apt install build-essential libtool autotools-dev autoconf pkg-config libsqlite3-dev libgmp-dev libevent-dev bsdmainutils python3 libboost-system-dev libboost-filesystem-dev libboost-chrono-dev libboost-program-options-dev libboost-test-dev libboost-thread-dev libminiupnpc-dev libzmq3-dev -y
```
Compile the KRISTA wallet or transfer the compiled binaries to your server.

### 3.2. Server `kristatech.conf` Configuration
Create the data directory (default: `~/.kristatech/`) and edit `kristatech.conf`:
```bash
mkdir -p ~/.kristatech
nano ~/.kristatech/kristatech.conf
```
Paste the following configuration:
```ini
# VPS / Masternode Settings
masternode=1
listen=1
txindex=1
server=1
daemon=1

# RPC Settings (It is recommended to only allow local connections)
rpcuser=kristarpc
rpcpassword=ChooseAVeryStrongPasswordForYourServer
rpcallowip=127.0.0.1

# Network Settings
maxconnections=256
```
> [!IMPORTANT]
> Do NOT add `masternodeaddr` or `masternodeprivkey` parameters to `kristatech.conf`. These settings are either deprecated or kept in a separate file.

### 3.3. Server `activemasternode.conf` Configuration (Multinode Mode)
Under the modern **Multinode** architecture, masternode private key(s) are stored in `activemasternode.conf`:
```bash
nano ~/.kristatech/activemasternode.conf
```
Add your **Masternode Private Key** generated in step 2.2:
```text
# Format: [alias] [activemasternodeprivkey] (optional: bls_privkey_hex)
mn1 93HaYBVUCYjEMeeH1Y4sBGLALQZE1Yc1K64xiqgX37tGBDQL8Xg
```
*If you want to run multiple masternodes under a single `kristatechd` daemon on the **same single IPv4 address** (or multiple IP addresses), you can append each masternode alias and private key on separate lines (see [Multi_Masternode_Single_IP.md](Multi_Masternode_Single_IP.md)).*

> [!NOTE]
> Setting the `bls_privkey_hex` parameter is optional. If left blank, the daemon will automatically derive the deterministic BLS12-381 key (`DeriveBLSFromCKey`) from the Masternode ECDSA private key or load the configured native BLS key from the wallet database.

> [!TIP]
> **Strict Role Separation, Hot/Cold Signing Isolation, and KTDIP3 Deterministic State (Hot Wallet):**
> * **Strict 3-Tier Role Separation & Hot/Cold Signing Isolation**: Under `BASE_NETWORK` permanent Block-1 rules (`nHeight >= 1` on Mainnet, Testnet & Regtest; `v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) and `UPGRADE_MODELD` (Block `200`), KTIP-0016 enforces strict role separation (`0 -> 250 -> 4,200 KRISTA`): `4,200 KRISTA` KTDIP3 Masternodes are **strictly excluded** from the `10`-seat ADAM miner committee (`SelectAdamNodes` excludes `masternodeKeys` from `minerPool`; and from `nAdamQuorumResilienceHeight = 16600` on Mainnet [`1` Testnet/Regtest], inactive/PoSe-banned MN owner keys are also excluded in `GetAdamMinerPoolSnapshot`) and focus exclusively on dynamic `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQ signing (`floor(2N/3)+1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`, up to `35%` net pool signer-only with `M < 25` ramp-in), the Passive MN queue (`10%`), and PoBLS Coordinator duties (`Primary` uniformly over matured Active MNs via `SHA256D(adamSeed || "ADAM_MN_COORD_V6")`, `45s` XOR-ranked fallback `GetAdamFallbackCoordinatorCandidates` when `>= 2` MNs exist; `3%` PoS Coordinator share). The Cold Wallet (`wallet.dat` `mnmeta`) acts strictly as a controller to broadcast on-chain `ProRegTx` / `ProUpServTx` / `ProUpRegTx` / `ProUpRevTx` transactions and never signs LLMQ quorum shares or coordinator messages. The Hot Node (`masternode=1` + `activemasternode.conf`) signs strictly with its pure operator BLS key (`blsPubKeyOperator` + `SignBLSOperatorOnly`, empty `ecdsaSig`), cleanly separating operator credentials from owner collateral and `scriptPayout` / `scriptOperatorPayout` payout scripts (`AppendDip3OrDirectPayment`).
> * **Deterministic On-Chain State & PoSe (`CDeterministicMNManager`)**: Every active Masternode's state is tracked deterministically in `evodb` (`ProRegTx` v2/v3 with `>= 15` collateral confirmations for `4,200 KRISTA`, `blsPubKeyOperator` + `blsPoP`, and `ip:port`), eliminating legacy P2P `mnb`/`mnp` drift. Under `BASE_NETWORK` (Height `1`), operator key rotations via `ProUpRegTx` enforce a **`100`-block cooldown** (`consensus.nProUpRegCooldownBlocks = 100`, `bad-proupreg-cooldown`, tracked via `nOperatorKeyHeight`), `ADAM_VRF_KEY_MATURITY` is `100` blocks, and service updates or PoSe revivals via `ProUpServTx` (`protx update_service`) enforce a **`120`-block PoSe revival cooldown on Mainnet** (`consensus.nPoseReviveCooldownBlocks = 120`; `12` on Testnet/Regtest). On-chain PoSe scoring grants **`-5` recovery** for verified lag-1 `"KTLQ"` LLMQ signers and the active signing Coordinator, **`+5` penalty ONLY** for a missed primary Coordinator replaced on-chain by a fallback Coordinator, and **`0` penalty** for LLMQ non-signers.
> * **Liveness & Quorum Resilience Height Gates (`v2.6.0.0`)**: From **`nAdamEmergencyLivenessHeight = 12165`** (Mainnet; `1` Testnet/Regtest), after `EMERGENCY_LIVENESS_TIMEOUT_SECS = 300`, `GetAdamEffectiveThreshold` relaxes below `3` down to `0` (`300s -> 2`, `360s -> 1`, `420s+ -> 0`) and `SelectAdamNodes` permits `< 3` (down to `0`) non-MN miners whenever an active MN Coordinator exists. From **`nAdamQuorumResilienceHeight = 16600`** (Mainnet; `1` Testnet/Regtest), `src/llmq.cpp` activates a mid-epoch turnover fallback topping up from currently valid MNs if epoch snapshot survivors fall below `5`, and `GetAdamMinerPoolSnapshot` (`src/adam/adam_registration.cpp`) excludes inactive/PoSe-banned MN owner keys from the ADAM miner pool.


### 3.4. Start the VPS Daemon
Run the daemon:
```bash
kristatechd
```
> [!NOTE]
> If this is the first time starting the wallet with `txindex=1` or if the wallet was previously run without transaction indexing, run it with the `-reindex` flag:
> `kristatechd -reindex`

Monitor the synchronization progress using:
```bash
kristatech-cli getblockchaininfo
kristatech-cli mnsync status
```
*Wait until `"IsBlockchainSynced": true` and `"RequestedMasternodeAssets": 999` (`MASTERNODE_SYNC_FINISHED`) in `mnsync status` output.*

---

## 4. Step 3: Registering and Starting the Masternode

1. Ensure the VPS daemon is fully synchronized and the collateral transaction has at least 15 confirmations.
2. On the Cold Wallet (Controller):
   * Unlock your wallet if it is encrypted (**TopBar -> Wallet Locked -> Unlock Wallet**).
   * Navigate to **`MORE ▾ -> Masternodes`** (or the pinned **MASTERNODES** tab). You should see `mn1` with status `"Confirming (X/15)"` while maturing, then `"MISSING"` or `"PRE_ENABLED"`.
   * **KTDIP3 (Recommended, GUI 1-Click)**: Select the masternode and click **Start** (or **Start All** / **Start Inactive/s**). Under `BASE_NETWORK` (KTDIP3 permanent from Height `1`), the wallet automatically uses the configured/derived `blsPubKeyOperator` + `blsPoP`, signs with the owner key, and broadcasts the on-chain `ProRegTx` v2 (`PRE_ENABLED` while in mempool, `ENABLED` once mined into the next block). No RPC Debug Console or CLI command is required.
   * **Manual CLI / RPC (Optional)**: You may also generate an external operator keypair and Proof-of-Possession with `protx bls_generate` (returning `public` and `pop` — entered as `<opPub>:<opPoP>` in the GUI wizard or as separate arguments in CLI) and register via `protx register <colHash> <colIdx> <ip:port> <ownerAddr> <opBlsPub> <voteAddr> <opRewardBps> <payoutAddr> <opBlsPoP>`, and inspect registered nodes with `protx list detailed` or `listmasternodes`.

---

## 5. Verification and Monitoring

To verify the status of your masternode, run the following command **on the VPS server**:
```bash
kristatech-cli getmasternodestatus
```

If the masternode is successfully active, the output will look like this:
```json
[
  {
    "alias": "mn1",
    "txhash": "b2c0199e7152063fb55848c9497e28a47895e6cd4fb5d7c34b69c45a7b6b1234",
    "outputidx": 0,
    "netaddr": "YOUR_VPS_IP:27999",
    "addr": "kristacollateraladdress...",
    "status": 4,
    "message": "Masternode successfully started (KTDIP3)"
  }
]
```

If you see `"status": 4` and `"message": "Masternode successfully started (KTDIP3)"`, your masternode is successfully running and active on-chain.

To inspect accrued KTIP-0015 `rewarddb` earnings awaiting automatic payout flush (on your payout wallet or any payout address), run:
```bash
kristatech-cli getwalletaccruedrewards
kristatech-cli getaccruedreward "<PAYOUT_ADDRESS>"
kristatech-cli getrewardledgerinfo
```

### Common Status Codes:
* `0 (ACTIVE_MASTERNODE_INITIAL)`: Node just started, not yet announced from the cold wallet.
* `1 (ACTIVE_MASTERNODE_SYNC_IN_PROCESS)`: Node sync is in progress. Wait for it to complete.
* `3 (ACTIVE_MASTERNODE_NOT_CAPABLE)`: Node is not capable of running (IP address mismatch, wallet locked, etc.). Refer to `message` for details.
* `4 (ACTIVE_MASTERNODE_STARTED)`: Node is running successfully.

---

## 6. Model D Rewards, KTIP-0015 `rewarddb` Accrued Payouts, and Staking Notes
* **Developer Fund Staking Exclusion**: To ensure maximum decentralization and prevent the developer treasury from centralizing consensus weight, the protocol strictly filters and excludes Developer Fund outputs from participating in Proof-of-Stake staking.
* **Consolidated Upgrade Epochs (`v2.6.0.0`, Protocol `71013`, `MIN_PEER_PROTO_VERSION = 71012`)**: Masternodes can be set up and activated **at any time**, regardless of block height (zero chain reset; genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` remain unchanged). Consensus upgrades use 3 consolidated `UpgradeIndex` epochs:
  1. **`BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0`)**: Base network plus permanent Block-1 rules (`nHeight >= 1` directly), including KTDIP3 Deterministic Masternodes (`protx`, BLS12-381), **KTIP-0013 Rev 3 Trustless Shared Masternodes (`OP_CHECKTEMPLATEVERIFY` BIP-119, `MuSig2` BIP-327, BIP-371/373 PSBT, KTDIP3 `v3` immutable multi-payee `vPayees`)**, KTIP-0015 Deterministic Accrued Reward Ledger (`rewarddb`), SegWit/Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` compact blocks), UTXO Hygiene (`OP_RETURN <"KTBRN">` zero-UTXO burn, `240`-block epoch base treasury), and Adaptive Registration PoW (`HashX11KVS`, `15-19` bit Mainnet / `12-16` Testnet / `8-12` Regtest, `20`-block freshness, `240`-block lease, cap 150).
  2. **`UPGRADE_MODELD` (`"ModelD"`, Height `200` on Mainnet, Testnet & Regtest)**: Unified Block-200 Hybrid Transition Epoch absorbing PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2, P2PKH block signatures, Stake Min Depth v2 (`600` confs Mainnet -> PoS live at `#602+` on Block-2 coinbase outputs; `30` Testnet), `10`-seat ADAM/PoMBL cooperative mining, PoBLS coordinator handover, and KTIP-0016 Model D (`45/35/20`) economics (`nAdamQuorumEnforcementHeight = 200`, `nTreasuryGovernanceStartHeight = 200` on Mainnet; `nAdamQuorumEnforcementHeight = 0` Testnet/Regtest). Lag-1 `"KTLQ"` LLMQ quorum receipts activate at **Block `202+`** on Mainnet (`Block 201+` Testnet/Regtest) when `M >= 5`.
  3. **`UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NO_ACTIVATION_HEIGHT = -1`)**: Standard test/upgrade harness placeholder.
* **KTIP-0016 Strict 3-Tier Role Separation & Model D (`45 / 35 / 20` of `93%` Net Pool, with `M < 25` LLMQ Ramp-In)**: After the `7%` stateless `240`-block epoch Base Treasury (Period 0 = `17.00 KRISTA` Gross / `15.81 KRISTA` Net, `-2.15%` decay every `259,200` blocks, `2,880` blocks/day), rewards follow strict tier separation (`0 -> 250 -> 4,200 KRISTA`; legacy `10 KRISTA PoW-Lock` is removed and rejected with `"bad-txns-powlock-deprecated"`):
  * **Masternodes (`4,200 KRISTA`, KTDIP3 — Excluded from ADAM Mining)**: `SelectAdamNodes` strictly excludes `masternodeKeys` from `minerPool`. MNs perform exclusively:
    * **Signer-Only LLMQ Quorum (up to `35.00%` Net Pool)**: Up to `5.53350000 KRISTA`/block (`15,936.48 KRISTA`/day in Period 0 when `M >= 25`; while `M < 25`, scaled as `floor(35% * max(1, M) / 25)` with the unallocated surplus shifted 1:1 to ADAM miners), paid equally per verified lag-1 `"KTLQ"` signer (`activePool / N`) across dynamic `5 -> 9 -> 11 -> 15` BFT BLS12-381 quorums (`floor(2N/3)+1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`), accrued in `rewarddb`.
    * **Passive Masternode Queue (`10.00%` Net Pool)**: `1.58100000 KRISTA`/block (`4,553.28 KRISTA`/day in Period 0), accrued in `rewarddb`.
    * **PoBLS Coordinator (`3.00%` in PoS)**: Uniform primary draw over matured Active MNs (`SHA256D(adamSeed || "ADAM_MN_COORD_V6")`) with `45s` XOR-ranked fallback (`GetAdamFallbackCoordinatorCandidates`) when `>= 2` MNs exist (`3.00%` = `0.47430000 KRISTA`/block in PoS accrued in `rewarddb`; `20.00%` PoW block producer = `3.16200000 KRISTA` + `100%` tx fees, immediate `vout[0]` folding matching flush; `17.00%` PoS Staker = `2.68770000 KRISTA` + `100%` tx fees immediate coinstake).
  * **ADAM Miner Committee (`35.00%+` Net Pool across `10` Non-MN Seats)**: `5.53350000 KRISTA`/block base (`15,936.48 KRISTA`/day; `0.55335000 KRISTA`/solved seat in Period 0, plus the `M < 25` LLMQ ramp-in surplus), split into `5` Coin-Lock (`250 KRISTA`, `17.5%` base) + `5` Free Entry (`0 KRISTA`, `17.5%` base) seats with bidirectional spillover (`nAdamThresholdModelD = 5` Mainnet/Regtest, `3` Testnet, relaxing down to `3`; `< 5` MNs fallback caps Coin-Lock at `2`), accrued in `rewarddb`.
  * **Unclaimed LLMQ / Miner Slots**: `50%` immediate `OP_RETURN <"KTBRN">` burn + `50%` Accrued Treasury (`rewarddb`).
  * **On-Chain PoSe Rules (`v2.6.0.0`)**: Verified lag-1 `"KTLQ"` signers and the active signing Coordinator receive **`-5`** PoSe penalty recovery; **`+5`** penalty applies **ONLY** to a missed primary Coordinator replaced on-chain; LLMQ non-signers receive **`0`** penalty (`nPoseReviveCooldownBlocks = 120` on Mainnet, `12` Testnet/Regtest). After fixing a PoSe-banned VPS, revive directly in KRISTA-QT via **Revive** (`ReviveMNDialog`, which broadcasts `ProUpServTx` after cooldown) or `protx update_service`.
* **KTIP-0015 Deterministic Accrued Reward Ledger (`rewarddb`)**: Active from Block `1` (`BASE_NETWORK`). Passive MN (`10%`), LLMQ Signer (`35%`), PoS Coordinator (`3%`), and ADAM Miner Committee (`35%`) rewards accrue deterministically in `rewarddb` under each payout script (`scriptPayout` / optional `scriptOperatorPayout` via `AppendDip3OrDirectPayment`) instead of creating dusty per-block UTXOs. Accrued balances flush automatically on-chain in 1-block-lag FIFO order (max `16` flushes/block) once an address reaches **`4.20000000 KRISTA`** in Period 0 (`max(0.01, GetBlockValue * 21 / 85)`) or after **`2,880` blocks (`24h`)** of inactivity (for balances `>= 0.0001 KRISTA`; sub-dust balances `< 0.0001 KRISTA` are burn-pruned after `259,200` blocks / `90d`). Use **`getwalletaccruedrewards`** (or `getaccruedreward "<address>"` / `getrewardledgerinfo`) to monitor pending payouts.

---

## 7. Security and DoS/DDoS Mitigation

Since Masternode IP addresses are announced over the public P2P network, active LLMQ Quorum members are subject to targeted Denial of Service (DoS/DDoS) attacks. To protect your node and secure the stability of the consensus network, applying the following security standards is **highly recommended**.

### A. UFW Firewall Configuration
Keep only the P2P connection port (`27999`) open to the public. Restrict RPC (`27979`) and SSH (`22`) ports to prevent unauthorized access.

```bash
# Clear UFW and set default rules
sudo ufw default deny incoming
sudo ufw default allow outgoing

# Open only the P2P port to everyone
sudo ufw allow 27999/tcp comment 'KristaTech P2P'

# Open the SSH port only to your trusted management IP (Replace 1.2.3.4 with your own IP address)
# WARNING: If you enable UFW without allowing your IP first, you will lose SSH access to your server!
sudo ufw allow from 1.2.3.4 to any port 22 proto tcp comment 'Safe SSH'

# Allow RPC only from localhost or your authorized treasury portal server
sudo ufw allow from 127.0.0.1 to any port 27979 proto tcp comment 'Local RPC'

# Enable the firewall
sudo ufw enable
```

### B. Fail2Ban for DDoS and Resource Exhaustion Protection
Install `fail2ban` to automatically drop IP addresses that spam invalid connection requests or junk traffic:

```bash
sudo apt-get install fail2ban -y
```

Add the following configuration to `/etc/fail2ban/jail.local`:

```ini
[kristatech-p2p]
enabled = true
port = 27999
filter = nosmtp
logpath = /root/.kristatech/debug.log
maxretry = 5
findtime = 600
bantime = 86400
action = iptables-multiport[name=kristatech, port="27999", protocol=tcp]
```

### C. kristatech.conf Optimizations
Limit system memory (RAM) and CPU resource consumption of your daemon by adding the following limits to your `kristatech.conf` file:

```ini
# Limit the maximum active P2P connections (default: 256)
maxconnections=64

# Keep server active, enforce BIP-324 v2 P2P transport (default: 1, protocol 71013, min 71012), and restrict RPC to localhost
v2transport=1
server=1
rpcallowip=127.0.0.1
```

> [!TIP]
> **Sentry Node & Trustless Shared Masternode Options:** To hide your masternode behind DDoS-protected relay servers without exposing your real node IP, refer to [Sentry_Node_Setup.md](Sentry_Node_Setup.md). To co-fund a `4,200 KRISTA` Masternode across 2–5 independent wallets directly in the Qt6 Desktop Wallet (**Masternodes -> Shared -> + Create / Join Shared MN**, supporting live P2P `shmnoffer` [`>= 71011`] / `shmnjoin` & `shmnocancel` [`>= 71013`] marketplace discovery with `sharedmn_offers.dat` persistence, `KTSMOFFER1:`/`KTSMJOIN1:` clipboard packages, One-Click Join, and `.ktsm` coordination) or via CLI (`OP_CTV + MuSig2 + BIP-371 PSBT` + instant cooperative exit, 14 `sharedmn` RPC subcommands), see [Trustless_Shared_Masternode_Demo.md](Trustless_Shared_Masternode_Demo.md).

