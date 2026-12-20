# KristaTech (KRISTA) — Exchange & Atomic Swap Integration Guide

**Target Node Version:** `v2.6.0.0` (`PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, `NODE_WITNESS = (1 << 3)`; consolidated 3-enum `Consensus::UpgradeIndex` architecture with `BASE_NETWORK` permanent Block-1 SegWit/Taproot, `OP_CTV` BIP-119, `MuSig2` BIP-327, BIP-371/373 PSBT, KTDIP3 v3 Trustless Shared Masternodes & P2P Marketplace [`KTIP-0013`], UTXO Hygiene, Adaptive Registration PoW, and KTIP-0015 `rewarddb`, `UPGRADE_MODELD` at height `200`, KTIP-0016 strict 3-tier role separation with `10`-seat ADAM [`5` Coin-Lock + `5` Free Entry] and `45/35/20` steady-state + `M < 25` LLMQ ramp-in, `nAdamEmergencyLivenessHeight = 12165`, `nAdamQuorumResilienceHeight = 16600`, SQLite3 default wallet backend, block pruning, BIP-152 v2 `wtxid` compact blocks, BIP-330 Erlay, BIP-352 Silent Payments, and O(1) 99-byte LLMQ BLS quorums across Mainnet, Testnet, and Regtest — strictly preserving Genesis, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey`)
**Scope:** Centralized Exchange (CEX) Custody/Daemon Integration & Non-Custodial Atomic Swap / DEX Integration (`Komodo DeFi Framework` & `BasicSwap DEX`)

---

## 1. Chain & Asset Specifications

| Property | Value | Source Reference |
|---|---|---|
| **Asset Name** | KristaTech | `src/chainparams.cpp` |
| **Ticker Symbol** | `KRISTA` | `src/utilstrencodings` / `CURRENCY_UNIT` |
| **Divisibility / Decimals** | `8` (`1 KRISTA = 100,000,000` satoshis) | `src/amount.h` |
| **Architecture** | Layer-1 UTXO (Bitcoin/PIVX-derived `CTransaction` serialization) | `src/primitives/transaction.h` |
| **Consensus** | Hybrid PoW (`X11KVS` + 17-algo 10-seat role-separated ADAM MPA) + PoS/PoL (`v12`) + LLMQ BLS Quorums | `src/chainparams.cpp`, `src/adam/adam_election.cpp`, `src/llmq.cpp` |
| **Target Block Time** | `30 seconds` (`~2,880` blocks/day) | `nTargetSpacing = 30` |
| **Max Supply (Hard Cap)** | `210,000,000 KRISTA` | `nMaxMoneyOut = 210000000 * COIN` |
| **Premine** | `0 KRISTA` (fair launch; Blocks `0`–`1` emit `0` spendable coinbase rewards; Block `2+` starts at `17 KRISTA` gross / `15.81 KRISTA` net) | `src/chainparams.cpp`, `src/masternode.cpp` |
| **Emission Decay** | `-2.15%` every `259,200` blocks (`~90 days` at 30s spacing; period `(height - 2) / 259200`) | `src/masternode.cpp` (`ComputeDecaySubsidyForPeriod`) |
| **Developer Treasury** | `7%` of gross block subsidy from Block `2+` (`KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP`; stateless `240`-block epoch base payout under UTXO Hygiene, LLMQ spend governance from height `200`) | `src/chainparams.cpp`, `src/masternode-payments.cpp` |
| **Model D Net Pool Split (`KTIP-0016`)** | Steady (`M >= 25`): `45 / 35 / 20` of `93%` net pool: `10%` Passive MN (`1.5810`) + up to `35%` Signer-Only `"KTLQ"` LLMQ (`5.5335`, scales `M/25` when `M < 25`) + `35%` base 10-Seat ADAM Miners (`5.5335`: `5` Coin-Lock `17.5%` + `5` Free Entry `17.5%`, `0.55335`/seat + early-MN ramp surplus) + `20%` Producer (`3.1620` + tx fees; PoS `17%` Staker + `3%` Coordinator); unclaimed `50%` `OP_RETURN <"KTBRN">` Burn + `50%` Accrued Treasury | `src/masternode-payments.cpp`, `src/consensus/params.h` |
| **3-Tier Role Separation (`KTIP-0016`)** | `4,200 KRISTA` MNs excluded from ADAM committee (`LLMQ` / `Passive` / `Coordinator` only); `250 KRISTA` Coin-Lock (`5` seats); `0 KRISTA` Free Entry (`5` seats, `HashX11KVS` `15–19 bit` Mainnet at `15 / 35 / 70 / 110`, cap `150`); `10 KRISTA PoW-Lock` removed (`"bad-txns-powlock-deprecated"`) | `src/adam/adam_election.cpp`, `src/consensus/tx_verify.cpp` |
| **Accrued Reward Ledger (`KTIP-0015`)** | `rewarddb` active from Block `1+`: Passive MN (`10%`), LLMQ (up to `35%`), ADAM Miners (`35%+`), PoS Coordinator (`3%`), and Unclaimed Treasury (`50%`) accrue by `scriptPubKey` and auto-flush as clean UTXOs at `4.20000000 KRISTA` Period 0 (`max(0.01, GetBlockValue * 21 / 85)`) or `2,880`-block inactivity (`>= 0.0001 KRISTA`, max `16` flushes/block FIFO); PoW Producer (`20%` + fees) & PoS Staker (`17%` + fees) pay immediately | `src/evo/rewardledger.h`, `src/evo/rewardledger.cpp` |
| **Coinbase / Coinstake Maturity** | `100` blocks (`101` confirmations required to spend; applies to immediate producer/staker outputs and `rewarddb` flushed coinbase/coinstake outputs; `~50 min`) | `consensus.nCoinbaseMaturity = 100` |
| **Minimum Relay Fee** | `10,000` sat/kB (`0.0001 KRISTA/kB`) | `minRelayTxFee` in `src/main.cpp` |
| **P2PKH Dust Threshold** | `5,460` satoshis (`0.00005460 KRISTA` via `3 * minRelayTxFee.GetFee(txout_size + 148)`) | `src/primitives/transaction.h` (`CTxOut::GetDustThreshold`) |
| **Max Block Weight / Size** | `8,000,000` weight units (`MAX_BLOCK_WEIGHT`; `WITNESS_SCALE_FACTOR = 4`) | `src/consensus/consensus.h` |
| **Max Standard Tx Weight / Base Size** | `600,000` weight units (`MAX_STANDARD_TX_WEIGHT`) / `150,000` bytes (`MAX_STANDARD_TX_SIZE`) | `src/policy/policy.h`, `src/main.h` |
| **Max Block SigOp Cost** | `160,000` (`MAX_BLOCK_SIGOPS_COST`) | `src/consensus/consensus.h` |

### Consolidated Upgrade Schedule (`Consensus::UpgradeIndex`, `v2.6.0.0`)

Since `v2.3.0.0` (current release **`v2.6.0.0`**, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`), `Consensus::UpgradeIndex` contains **3** canonical entries across Mainnet, Testnet, and Regtest with zero consensus drift:

| `UpgradeIndex` Enum | Name | Activation Height (Mainnet / Testnet / Regtest) | Impact on Exchanges / Integrators |
|---|---|---|---|
| `BASE_NETWORK` | `"Base"` | `ALWAYS_ACTIVE` (`0`) | Base network plus permanent Block-1 rules (`nHeight >= 1` directly): full BIP-141/143/144/173/341/350 SegWit & native witness Taproot (`CURRENT_VERSION = 2`, `NODE_WITNESS`, Bech32 v0 `kt1q...`, Bech32m v1 `kt1p...`, `wtxid`, `SCRIPT_VERIFY_WITNESS`, Non-SegWit `scriptSig` Taproot removed), `OP_CHECKTEMPLATEVERIFY` (BIP-119) & `MuSig2` (BIP-327) with BIP-371/373 PSBT, strict DER ECDSA, UTXO Hygiene (`OP_RETURN <"KTBRN">` zero-UTXO burn, `240`-block epoch base treasury), Adaptive Registration PoW (`HashX11KVS`, `15–19 bit` Mainnet / `12–16 bit` Testnet / `8–12 bit` Regtest at `15 / 35 / 70 / 110`, `20`-block challenge freshness, `240`-block lease, cap `150`), KTDIP3 BLS & `v3` shared masternodes (`protx`, `100`-block `ProUpRegTx` cooldown), and KTIP-0015 Deterministic Accrued Reward Ledger (`rewarddb`, `4.20000000 KRISTA` Period 0 flush threshold, `2,880`-block inactivity flush, `259,200`-block dust prune, `16`/block FIFO). |
| `UPGRADE_MODELD` | `"ModelD"` | `200` / `200` / `200` | Unified Block-200 Hybrid Transition Epoch absorbing PoS/PoL `v12` (`600`-conf depth on Mainnet -> PoS live at `#602+`; `30` Testnet), `BIP65` `OP_CHECKLOCKTIMEVERIFY`, Time Protocol v2, P2PKH block signatures, `10`-seat role-separated ADAM/PoMBL (`5` Coin-Lock `250 KRISTA` + `5` Free Entry `0 KRISTA`; Masternodes excluded from miner committee; `10 KRISTA PoW-Lock` rejected with `"bad-txns-powlock-deprecated"`), PoBLS coordinator handover (`45s` XOR fallback), O(1) 99-byte `2/3` BFT LLMQ quorums (`5 -> 9 -> 11 -> 15`), KTIP-0016 Model D (`45/35/20` steady-state + `M < 25` LLMQ ramp-in) net pool payouts, `nAdamQuorumEnforcementHeight = 200`, and `nTreasuryGovernanceStartHeight = 200` on Mainnet/Testnet (`100` Regtest). Lag-1 `"KTLQ"` LLMQ quorum receipts activate at **`202+` on Mainnet** (`201+` Testnet/Regtest) when `M >= 5`. |
| `UPGRADE_TESTDUMMY` | `"Test_dummy"` | `NO_ACTIVATION_HEIGHT` (`-1`) | Standard test/upgrade harness placeholder. |

> **Note for Integrators:** Legacy pre-`v2.3.0.0` `UpgradeIndex` identifiers (`UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, `UPGRADE_POMBL`) are no longer enum entries in `getblockchaininfo` `upgrades`; all active consensus rules are preserved seamlessly under `BASE_NETWORK` and `UPGRADE_MODELD`.

### Genesis Hashes & Chain Continuity

Upgrading to `v2.6.0.0` (`PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) preserves **Genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey`** (`022fde6139ab4727f5a3d60a716ad63c57a417e169ceec2c98cba5498df5e8340f` on Mainnet) identically:

- **Mainnet Genesis Hash:** `00000d7b4d97465272fa0873f3dd993ff58078430b1a2e944474c5c18565b86a`
- **Mainnet Genesis Merkle Root:** `353f48a54a3bc01a9a9136366a1c83c06daaef2ab5382bd4861417fac6e08d0e`
- **Mainnet Genesis Timestamp:** `1795950515`
- **Mainnet Genesis `pszTimestamp`:** `"FT 29/Nov/2026 EU weighs rollover of pandemic-era debt to secure budget deal - Kristal is the purest form of Technology"`
- **Testnet Genesis Hash:** `00000e861e53873b7022fd0b9acabb804bd9eb14b8efe9ab20fe94ff3d24ca90`

---

## 2. Network Ports, Magic Bytes & Seed Infrastructure

| Network | P2P Port | JSON-RPC Port | Network Magic (`pchMessageStart`) | Data Subdir |
|---|---|---|---|---|
| **Mainnet** | `27999` | `27979` | `0x12 0x51 0x13 0x17` (`18-81-19-23`) | default (`~/.kristatech`) |
| **Testnet** (`-testnet`) | `27989` | `27919` | `0x45 0x76 0x65 0xba` | `testnet1` |
| **Regtest** (`-regtest`) | `27939` | `27929` | `0xa1 0xcf 0x7e 0xac` | `regtest` |

### Official DNS Seeds & Public SPV Endpoints

- **DNS Seeds:** `seeder.kristalteknoloji.com`, `seed1.kristalteknoloji.com`, `seed2.kristalteknoloji.com`, `seed3.kristalteknoloji.com`, `seed4.kristalteknoloji.com`
- **Electrum / SPV Server (`KristaTech-Electrum-Server`):** `electrum.kristalteknoloji.com`
  - WebSocket (`WSS` behind Nginx): port `50003` (upstream) / `443`
  - Standard Electrum TCP: `50001` (local/direct); TLS TCP `50002` recommended to be exposed publicly alongside `WSS` for light-client & atomic-swap compatibility (see Section 6).

---

## 3. Address Formats, Prefixes & Key Derivation

KristaTech supports **Base58Check** addresses (with a **2-byte P2PKH prefix** on Mainnet/Testnet), **Bech32 Native SegWit (`kt1q...`)** addresses, and **Bech32m Taproot (`kt1p...`)** addresses.

| Format | Mainnet Prefix / HRP | Mainnet Example Prefix | Testnet Prefix / HRP | Notes |
|---|---|---|---|---|
| **P2PKH (`PUBKEY_ADDRESS`)** | **`[10, 100]`** (`0x0A, 0x64` — **2 bytes**) | `KT...` (35 chars) | `[24, 181]` (`0x18, 0xB5`, `kt...`) | **Default wallet address; required for PoS staking & legacy v2 MN collateral (v3 Shared MNs use Taproot `kt1p...`)** |
| **P2SH (`SCRIPT_ADDRESS`)** | **`[16]`** (`0x10` — **1 byte**) | `7...` (34 chars) | `[19]` (`0x13`, `8...`/`9...`) | Used for multisig custody, P2SH-SegWit (`p2sh-segwit`), & HTLC Swaps |
| **Native SegWit (`P2WPKH` / `P2WSH`, Witness v0)** | Bech32 HRP **`"kt"`** | `kt1q...` | HRP **`"tk"`** (`tk1q...`; Regtest `"ktrt1q..."`) | Non-malleable `txid`, BIP-143 sighash, 1/4 witness weight discount (`address_type="bech32"`) |
| **WIF (`SECRET_KEY`)** | **`[43]`** (`0x2B` — **1 byte**) | `7M..`–`7W..` (comp, 52 chars) / `2S..`–`2U..` (uncomp) | `[239]` (`0xEF`, `c...`) | Wallet Import Format private keys |
| **Taproot (`P2TR`, Witness v1)** | Bech32m HRP **`"kt"`** | `kt1p...` | HRP **`"tk"`** (`tk1p...`; Regtest `"ktrt1p..."`) | Native witness v1; enforces BIP340 Schnorr + BIP341 (`SIGHASH_DEFAULT = 0`) |
| **Silent Payments (BIP-352)** | Bech32m HRP **`"ktsp"`** | `ktsp1q...` | HRP **`"tksp"`** (`tksp1q...`; Regtest `"ktrtsp1q..."`) | Static reusable privacy addresses (`decodesilentpaymentaddress`, `sendsilentpayment`) |
| **BIP32 `xpub` (`EXT_PUBLIC_KEY`)** | `0x02, 0x2D, 0x25, 0x73` | `ToEK...` | `0x3a, 0x80, 0x61, 0xa0` (`DRKV...`) | Extended public key prefix |
| **BIP32 `xprv` (`EXT_SECRET_KEY`)** | `0x02, 0x21, 0x31, 0x2B` | `TDt9...` | `0x3a, 0x80, 0x58, 0x37` (`DRKP...`) | Extended private key prefix |
| **BIP44 Coin Type (`EXT_COIN_TYPE`)** | `0x80001DFC` (**`7676'`**) | — | `0x80000001` (`1'`) | Derivation path `m/44'/7676'/account'/change/index` |
| **Signed Message Prefix (`strMessageMagic`)** | `"DarkNet Signed Message:\n"` | — | `"DarkNet Signed Message:\n"` | Used by `signmessage` / `verifymessage` |

### Critical Warning for Exchanges Regarding Protocol Addresses

Never allow exchange users or automated sweepers to send funds to KRISTA's unspendable protocol burn addresses:
- `KTburnCYcDjF1GsXa5k3tc3eZrVVbqefyWr`
- `KTburnUHdmKMVx4z8BcnZYZCWYKxRgfZp95`

Coins sent to these addresses are permanently removed from spendable supply (`IsUnspendable()` / protocol burn tracking). Exchange validators should validate withdrawal targets via `kristatech-cli validateaddress "<addr>"` and maintain a withdrawal denylist for protocol burn addresses.

---

## 4. Transaction Serialization & Signing Notes

1. **Standard Wire Format (`CTransaction`, `CURRENT_VERSION = 2`):**
   - KRISTA uses full BIP-144 SegWit `CTransaction` serialization (`int32_t nVersion`, optional `0x00 0x01` witness marker/flag, `std::vector<CTxIn> vin`, `std::vector<CTxOut> vout`, optional `scriptWitness` stacks per input, `uint32_t nLockTime`).
   - There is **no** `nTime` field in transactions, and **no** Dash DIP2 special-tx payload on regular UTXO transfers (special payloads exist only on masternode `ProRegTx` / `ProUp*` / `ProRev` txs). Both `txid` (`GetHash()`) and witness-committed `hash` / `wtxid` (`GetWitnessHash()`) are exposed in JSON-RPC outputs (`getrawtransaction`, `decoderawtransaction`, `getblock`, `getblocktemplate`).
   - `MAX_STANDARD_TX_WEIGHT` is `600,000` weight units (and `MAX_STANDARD_TX_SIZE = 150,000` stripped bytes); exchanges consolidating large numbers of small deposits must keep each transaction under `600,000` weight (`150,000` vbytes).

2. **Native SegWit (`kt1q...`) & Taproot (`kt1p...`) Withdrawals & Deposits:**
   - Active permanently from Block `1` under `BASE_NETWORK` (`nHeight >= 1`), `TX_WITNESS_V0_KEYHASH`, `TX_WITNESS_V0_SCRIPTHASH`, and `TX_WITNESS_V1_TAPROOT` use standard BIP-141/143/340/341/342 `scriptWitness` stacks with a mandatory empty `scriptSig` (legacy `scriptSig` Taproot was completely removed). Tapscript (`SIGVERSION_TAPSCRIPT`) leaf scripts also support 33/65-byte ECDSA keys via BIP-341 Tapscript sighash (`SignatureHashTaproot`).
   - **CEX Best Practice:** Issue **P2PKH (`KT...`)**, **P2SH-SegWit (`7...`)**, or **Bech32 SegWit (`kt1q...`)** deposit addresses via `getnewaddress "" "<type>"` (keeping P2PKH default if staking/MN custody). Support **withdrawals** to `KT...`, `7...`, `kt1q...`, and `kt1p...` by validating destination addresses with `validateaddress` (`isvalid == true`) and constructing/signing withdrawals via `kristatechd` RPC or BIP174 PSBT (`createpsbt` / `utxoupdatepsbt` / `combinepsbt` / `walletprocesspsbt` / `finalizepsbt`).
3. **BIP174 PSBT Hardening:**
   - PSBT serialization, deserialization, and RPC handlers (`createpsbt`, `combinepsbt`, `finalizepsbt`, etc.) enforce a hard **`4096` input/output cap**, reject mixing `witness_utxo` and `non_witness_utxo` or conflicting UTXO metadata in `PSBTInput::Merge`, require `non_witness_utxo` for legacy inputs while supporting `witness_utxo`, `witness_script`, and `final_script_witness` for SegWit v0 & Taproot v1 (`64`/`65`-byte `PSBT_IN_TAP_KEY_SIG`).

---

## 5. Exchange Daemon Setup & Custody Workflow

### 5.1 Build from Source (Linux)

```bash
git clone https://github.com/bedri/KristaTech-KRISTA.git
cd KristaTech-KRISTA
./autogen.sh
./configure --without-gui --disable-tests --disable-bench
make -C src -j"$(nproc)" kristatechd kristatech-cli kristatech-tx
```

Binary integrity should be verified via SHA-256 against the official release tag before starting production infrastructure.

### 5.2 Recommended Exchange `kristatech.conf`

Exchanges **must NOT** run mining (`gen=0`), staking (`staking=0`), or masternodes (`masternode=0`) on deposit/withdrawal custody nodes.

```ini
# Network & RPC
server=1
daemon=1
txindex=1
listen=1
port=27999
rpcport=27979
rpcbind=127.0.0.1
rpcallowip=127.0.0.1
rpcuser=CHANGE_TO_RANDOM_USERNAME
rpcpassword=CHANGE_TO_LONG_RANDOM_PASSWORD

# Exchange safety: disable block production, staking, and masternode roles
staking=0
gen=0
masternode=0

# Mempool & block policy limits
blockmaxsize=500000
maxmempool=300
maxtxfee=1.0

# Optional ZMQ notifications if integrating real-time block/tx listeners
# zmqpubhashblock=tcp://127.0.0.1:28332
# zmqpubrawtx=tcp://127.0.0.1:28333
```

> **Note (`v2.6.0.0` Wallet, Pruning & Abandoned Txs):**
> - **SQLite3 Wallet Backend:** Newly created wallets default to static SQLite3 (`3.46.1`, pass `-legacywallet` or `format="bdb"` for Berkeley DB). Existing BDB wallets can be upgraded in-place without restart via `migratewallet`.
> - **Block Pruning (`-prune`):** Nodes with limited disk space may set `-prune=<MB>` (`>= 550` MiB; BIP-159 `NODE_NETWORK_LIMITED`, manual trimming via `pruneblockchain`), but pruning is **incompatible with `txindex=1`** — custody nodes calling `getrawtransaction` for arbitrary historical txids must keep `txindex=1` and `-prune=0`.
> - **Abandoned Flag:** `gettransaction` / `WalletTxToJSON` explicitly exposes an `"abandoned"` boolean when `confirmations == 0` so custody pollers can reliably distinguish abandoned unconfirmed transactions from active mempool entries.

> **Note:** Legacy Bitcoin `account` RPCs (`getaccount`, `getaccountaddress`, `listaccounts`, `sendfrom`) are deprecated and disabled by default. Use address labels (`getnewaddress "<label>"`, `getaddressesbylabel`, `listsinceblock`, `listunspent`) and `sendtoaddress` / `sendmany` / `createrawtransaction` / PSBT workflows.

> **HTTP `Host` Header Allowlist (DNS-Rebinding Protection):** `IsAllowedHTTPRequestHost()` (`src/httpserver.cpp`) returns `403 Forbidden` for untrusted HTTP `Host` headers outside `localhost`, numeric IPv4/IPv6 literals, or explicitly configured `-rpcbind` hostnames. If your exchange accesses RPC/REST behind a reverse proxy or internal hostname, ensure the forwarded `Host` header matches an explicit `-rpcbind=<hostname>` entry or connects via numeric IP / `localhost`.

### 5.3 Confirmation & Reorg Policy Recommendations

| Flow | Suggested Confirmations | Approx. Wall Time (30s blocks) | Rationale |
|---|---|---|---|
| **Standard Deposit Credit** | `20` confirmations | `~10 minutes` | Balances fast user UX with reorg margin |
| **High-Value Deposit Credit** | `40`–`60` confirmations | `20`–`30 minutes` | Extra finality margin |
| **Coinbase / Coinstake / MN & Flushed Reward Sweeps** | `101` confirmations | `~50.5 minutes` | Protocol enforces `nCoinbaseMaturity = 100` before spending (applies once `rewarddb` payouts flush on-chain) |

### 5.4 Deposit & Withdrawal RPC Reference

- **Generate Deposit Address:** `getnewaddress "user_deposit_label"`
- **Validate User Withdrawal Address:** `validateaddress "<address>"` (verify `"isvalid": true` and reject burn addresses)
- **Scan Incoming Deposits Safely (Reorg-Safe Cursor):**
  - `getblockcount` / `getbestblockhash`
  - `listsinceblock "<last_processed_blockhash>" 1` (re-check until `confirmations >= 20`, verify `category == "receive"`)
  - `gettransaction "<txid>"` (check `confirmations`, `blockhash`, and explicit `"abandoned"` boolean when `confirmations == 0`)
  - `getrawtransaction "<txid>" true` (available when `txindex=1`)
- **Reward Ledger & Block Accounting (`KTIP-0015` / `rewarddb`):**
  - `getrewardledgerinfo`, `getaccruedreward "<address>"`, `getwalletaccruedrewards`, and `getblock "<hash>" true` (`rewardLedger`, `protocolBurn`, and `llmqReceipt` fields)
- **Fee Estimation:**
  - `estimatesmartfee 5` (floor against `minRelayTxFee = 0.0001 KRISTA/kB`)
- **Batch Withdrawals:**
  - `sendmany "" '{"KT...": 12.5, "7...": 25.0}'` or `createrawtransaction` + `fundrawtransaction` + `signrawtransaction` + `sendrawtransaction`
- **Cold-Storage Multi-Party / Offline Signing & Auditing:**
  - BIP-174 / BIP-371 / BIP-373 PSBT: `createpsbt`, `utxoupdatepsbt`, `decodepsbt`, `analyzepsbt`, `combinepsbt`, `walletprocesspsbt`, `finalizepsbt`
  - BIP-380..390 Descriptors, SQLite3 & UTXO Audit: `createwallet` (`format="sqlite"`, `descriptors=true`), `migratewallet`, `getdescriptorinfo`, `deriveaddresses`, `importdescriptors`, `listdescriptors`, `scantxoutset`, `gettxoutsetinfo "muhash"` (with `-coinstatsindex`)
  - Custody Fee & Package Controls: `testmempoolaccept`, `submitpackage`, `bumpfee`, `psbtbumpfee`, `estimatesmartfee`, `decodesilentpaymentaddress`, and BIP-322 `signmessage` / `verifymessage`

---

## 6. Atomic Swap & Non-Custodial DEX Technical Compatibility Analysis

Instead of operating a custodial centralized exchange (which triggers heavy capital, licensing, AML/Travel Rule, and hot-wallet custody obligations), KRISTA can participate in **non-custodial peer-to-peer Atomic Swaps** via **Hashed Time-Lock Contracts (HTLCs)**.

### 6.1 Protocol & Script Engine Readiness

KristaTech's consensus script verifier (`STANDARD_SCRIPT_VERIFY_FLAGS` in `src/policy/policy.h`) already enforces the full opcodes required for standard Bitcoin-style HTLC atomic swaps:
- **P2SH (`OP_HASH160 <20B> OP_EQUAL`)** with custom redeem script spending (`AreInputsStandard()` in `src/policy/policy.cpp`, up to `MAX_P2SH_SIGOPS = 15`; standard HTLC uses `2` sigops).
- **Time-locks:** `OP_CHECKLOCKTIMEVERIFY` (`BIP65`, active from height `200` under `UPGRADE_MODELD`, with 5-byte `CScriptNum` enforcement) and `OP_CHECKSEQUENCEVERIFY` (`BIP112`).
- **Hash preimage locks:** `OP_HASH160`, `OP_SHA256`, `OP_RIPEMD160`, strict `DERSIG` & `LOW_S`.
- **Native Smart Contract Compiler (MESCAL):** KRISTA also supports HTLC contracts directly via `compilemescal` (`"mode": "htlc-equal"`), documented in `doc/MESCAL_Usecases.md`.

### 6.2 Komodo DeFi Framework (`mm2`) Compatibility

| Requirement | KRISTA Status | Action Needed |
|---|---|---|
| Standard `CTransaction` serialization (`txversion: 1`) | **Ready** | None |
| `P2SH` + `CLTV` + `OP_HASH160` HTLC spendability | **Ready** | Verify with live regtest swap |
| Electrum 1.4 JSON-RPC Server (`KristaTech-Electrum-Server`) | **Ready** (supports `server.version`, `server.banner`, `server.features`, `blockchain.headers.subscribe`, `blockchain.scripthash.*`, `blockchain.transaction.*`, `blockchain.estimatefee`) | Expose public **TLS TCP (`50002`)** in addition to WSS (`50003`), and run **>= 2 redundant Electrum nodes** |
| **Asymmetric Base58 Prefixes (`PUBKEY=[10,100]` vs `SCRIPT=[16]`)** | **Requires 1 small PR in `mm2`** | See engineering note below |

#### CRITICAL Engineering Note for Komodo `mm2`: Asymmetric 2-Byte P2PKH / 1-Byte P2SH Prefixes

KRISTA Mainnet defines:
- `base58Prefixes[PUBKEY_ADDRESS] = [10, 100]` (**2 bytes** -> `KT...`)
- `base58Prefixes[SCRIPT_ADDRESS] = [16]` (**1 byte** -> `7...`)

Standard `mm2` `coins` JSON historically expects single-byte `pubtype` / `p2shtype` integers, OR uses `taddr` (Zcash convention) which prepends the **same** leading byte to *both* `pubtype` and `p2shtype`. If `taddr = 10`, `pubtype = 100`, `p2shtype = 16` were configured naively in standard `mm2`, `mm2` would construct `[10, 16]` for P2SH instead of KRISTA's real `[16]`, breaking HTLC swap script address generation!

**Required Fix before adding KRISTA to `KomodoPlatform/coins`:**
- Submit a small PR to `KomodoPlatform/komodo-defi-framework` allowing `pubtype` / `p2shtype` (or explicit `pubtype_bytes` / `p2shtype_bytes` / asymmetric prefix arrays) so KRISTA can specify `[10, 100]` for P2PKH and `[16]` for P2SH independently.
- **Draft `coins` entry (DO NOT deploy on mainnet until `mm2` PR supports independent `[10, 100]` / `[16]` prefixes):**

```json
{
  "coin": "KRISTA",
  "name": "kristatech",
  "fname": "KristaTech",
  "mm2": 1,
  "protocol": {
    "type": "UTXO"
  },
  "txversion": 1,
  "txfee": 10000,
  "dust": 5460,
  "required_confirmations": 2,
  "avg_blocktime": 0.5,
  "decimals": 8,
  "pubtype": 100,
  "p2shtype": 16,
  "wiftype": 43,
  "taddr_pub_only": 10,
  "p2p": 27999,
  "magic": "12511317"
}
```
*(Verify byte-order of `magic` (`pchMessageStart`: `0x12 0x51 0x13 0x17`) against `mm2` UTXO SPV header parser if SPV mode is used alongside Electrum TLS endpoints on `electrum.kristalteknoloji.com:50002`.)*

### 6.3 BasicSwap DEX Compatibility

| Swap Mode | KRISTA Compatibility | Engineering Notes |
|---|---|---|
| **Secret-Hash HTLC Swaps** (`KRISTA ↔ BTC / LTC / DOGE / BCH / DASH / PIVX / PART`) | **Directly Compatible (Best First Target)** | Python coin adapters in BasicSwap define `pubkey_address` (`bytes([10, 100])`) and `script_address` (`bytes([16])`) **independently**, so KRISTA's asymmetric Base58 prefix works cleanly without Zcash-`taddr` collisions. |
| **Wallet / Watch-Only & Descriptor RPC Interface** | **Full Bitcoin Core v24+ & Legacy Dual Support** | `kristatechd` exposes both legacy (`importaddress`, `importpubkey`, `importprivkey`, `listunspent`) and modern SQLite3 / BIP-380..390 descriptor wallet RPCs (`createwallet`, `importdescriptors`, `listdescriptors`, `scantxoutset`, `testmempoolaccept`, `submitpackage`, `bumpfee`), as well as `psbt` workflows. *(Note: `importmulti` is omitted in favor of `importdescriptors` / `importaddress`.)* |
| **Scriptless Adaptor Signatures (OtVES)** (`KRISTA ↔ XMR`) | **Protocol-Ready (Block `1+` under `BASE_NETWORK`)** | With BIP-141/143/144 SegWit active permanently from Height `1`, KRISTA provides non-malleable `txid`s (`wtxid` separation), enabling both **Secret-Hash (HTLC)** and SegWit-based **Adaptor Signature (OtVES)** atomic swap adapters cleanly. |

### 6.4 Pre-Listing & Pre-Swap Readiness Checklist

Before approaching Tier-2/Tier-3 CEXs or submitting PRs to DEX coin registries:

1. **Chain Continuity & Protocol Version:** Target **`v2.6.0.0` (`PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`)** with consolidated `BASE_NETWORK` / `UPGRADE_MODELD` / `UPGRADE_TESTDUMMY` rules (strictly preserving Genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey`).
2. **Reproducible Release Artifacts:** Publish signed GitHub Releases (`v2.6.0.0`+) with Linux x86_64 binaries (`kristatechd`, `kristatech-cli`, `kristatech-tx`), `SHA256SUMS`, and GitHub Actions CI verification.
3. **Redundant Public Infrastructure:**
   - Maintain 4 stable DNS Seed full nodes (`seed1`–`seed4`).
   - Run 24/7 public Explorer (`https://explorer.kristalteknoloji.com` or equivalent) with verified API endpoints (`supply`, `height`, `tx`).
   - Expose TLS (`50002`) + WSS (`50003`) on `electrum.kristalteknoloji.com` and add a secondary redundant Electrum instance.
4. **Regtest Atomic Swap Proof:** Execute and document an end-to-end Regtest HTLC atomic swap (`KRISTA <-> LTC` or `KRISTA <-> BTC`) using BasicSwap (Secret-Hash mode) or patched `mm2` prior to announcing DEX support.
