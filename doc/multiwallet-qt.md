# Multi-Wallet Support in KristaTech Core

KristaTech Core (`v2.6.0.0`) provides **full simultaneous multi-wallet support in the headless daemon (`kristatechd`) and JSON-RPC**, managed by `WalletManager` (`src/wallet/walletmanager.h`), while the **Qt6 GUI (`kristatech-qt`) currently binds a single active `WalletModel`** per window instance.

| Surface | Simultaneous Multi-Wallet | Default Backend | Notes |
|---|---|---|---|
| **`kristatechd` / JSON-RPC** | **Yes** (`WalletManager`) | SQLite3 (`3.46.1`; `-legacywallet` for BDB) | Load, create, unload, and query multiple wallets concurrently via `-wallet`, `-walletdir`, `-rpcwallet`, and `/wallet/<name>`. |
| **`kristatech-qt` (Qt6 GUI)** | **No** (single active `WalletModel`) | SQLite3 (`3.46.1`; `-legacywallet` for BDB) | Accepts `-wallet=<name>` to select which wallet file to open at startup; does not expose a multi-wallet switcher dropdown in the GUI. |

---

## Daemon & RPC Multi-Wallet Usage

### Starting with Multiple Wallets

Pass `-wallet=<name>` multiple times and optionally configure `-walletdir=<dir>` (defaults to the node data directory; symlinks are rejected):

```bash
./src/kristatechd \
  -walletdir=/path/to/wallets \
  -wallet=treasury \
  -wallet=staking/node1 \
  -wallet=watchonly_hw
```

Wallet names accept relative subdirectory paths using `/` separators (max 128 characters; no leading/trailing `/`, and no `.`, `..`, `database`, or `backups` path components). Newly created wallets default to **SQLite3 (`3.46.1`)**; pass `-legacywallet` (or `format="bdb"` in `createwallet`) to create a Berkeley DB 4.8 wallet.

### Dynamic Wallet Management RPCs

Manage wallets at runtime without restarting `kristatechd`:

- **`createwallet "wallet_name" ( disable_private_keys blank "passphrase" avoid_reuse descriptors external_signer "format" )`** — create and load a new wallet (defaults to `format="sqlite"`).
- **`loadwallet "filename"`** — load an existing wallet from `-walletdir` (or data directory).
- **`unloadwallet ( "wallet_name" )`** — cleanly close and unload a wallet.
- **`listwallets`** — list all currently loaded wallet names.
- **`listwalletdir`** — list wallet files discovered inside `-walletdir`.
- **`migratewallet ( "wallet_name" "passphrase" )`** — lossless in-place migration of a legacy Berkeley DB wallet to SQLite3 (`0600` `.legacy.bak` backup, SHA-256 record parity check, `PRAGMA integrity_check`, zero restart).

### Targeting a Specific Wallet over RPC

When more than one wallet is loaded, target a specific wallet using either `kristatech-cli -rpcwallet=<name>` or the HTTP `/wallet/<name>` URI prefix (registered in `src/httprpc.cpp`):

```bash
# Using kristatech-cli
./src/kristatech-cli -rpcwallet=treasury getbalance
./src/kristatech-cli -rpcwallet=staking/node1 getnewaddress

# Using raw HTTP JSON-RPC (percent-encode '/' if the name contains subdirectories)
curl --user rpcuser:rpcpass --data-binary '{"jsonrpc":"1.0","id":"1","method":"getbalance","params":[]}' \
  -H 'content-type: text/plain;' http://127.0.0.1:27979/wallet/staking%2Fnode1
```

---

## Qt6 GUI (`kristatech-qt`) Single-Wallet Behavior

The Qt6 desktop client binds a single `WalletModel` at a time. To open a non-default wallet file in `kristatech-qt`, pass `-wallet`:

```bash
./src/qt/kristatech-qt -wallet=my_custom_wallet.dat
```

If `-wallet` is omitted, `kristatech-qt` loads `wallet.dat` from the data directory (creating a new SQLite3 wallet if it does not exist).

---

## Separate Data Directories (Full Process Isolation)

If you need multiple independent GUI windows or completely isolated chain/database/key environments (e.g., separate staking nodes or test environments), run separate instances with distinct `-datadir`, `-port`, and `-rpcport` values:

```bash
# Node 1
./src/kristatechd -datadir=/home/user/.kristatech1 -port=27999 -rpcport=27979

# Node 2
./src/kristatechd -datadir=/home/user/.kristatech2 -port=28001 -rpcport=28002
```
