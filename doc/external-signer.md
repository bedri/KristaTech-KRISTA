# External Signer Support (HWI Integration)

KristaTech Core supports communicating with hardware wallets and external PSBT signing scripts via the Bitcoin Core `-signer=<cmd>` HWI protocol.

## Prerequisites

- Build KristaTech Core with wallet support (`ENABLE_WALLET`).
- Install a compatible external signer tool (such as `hwi` / Hardware Wallet Interface) on `PATH` or pass its absolute executable path to `-signer=<cmd>`.
- Start `kristatechd` or `kristatech-qt` with `-signer=<cmd>` (or add `signer=hwi` to `kristatech.conf`).

## Workflow

1. **Enumerate connected signers:**
   ```bash
   kristatech-cli enumeratesigners
   ```
   Returns each device's `fingerprint` (8-char lowercase hex) and `name` (derived by `ExternalSigner::Enumerate` from the signer tool's `model`/`type` and optional `label` fields — the RPC object itself contains only `{ "fingerprint": "...", "name": "..." }`).

2. **Create a watch-only SQLite3 / descriptor wallet linked to external signing:**
   The full 8-argument RPC signature is:
   ```text
   createwallet "wallet_name" ( disable_private_keys blank "passphrase" avoid_reuse descriptors external_signer "format" )
   ```
   ```bash
   kristatech-cli createwallet "hw_watch" true true "" false true true "sqlite"
   ```
   (`disable_private_keys=true`, `blank=true`, `passphrase=""`, `avoid_reuse=false`, `descriptors=true`, `external_signer=true`, `format="sqlite"` — `"sqlite"` is also the default when the 8th argument is omitted.)

3. **Import descriptors from the device (`wpkh(...)`, `tr(...)`, `sh(wpkh(...))`, etc.):**
   ```bash
   kristatech-cli -rpcwallet=hw_watch importdescriptors '[{"desc":"...#<checksum>","timestamp":"now","active":true,"internal":false,"range":[0,1000]}]'
   ```

4. **Verify receiving addresses on the hardware screen:**
   ```bash
   kristatech-cli -rpcwallet=hw_watch walletdisplayaddress "kt1p..."
   ```

5. **Sign and finalize PSBTs:**
   Calling `walletprocesspsbt` on an external-signer wallet automatically invokes `<cmd> --fingerprint <fp> --chain <chain> --stdin signtx` and merges the returned signed PSBT back after verifying that transaction hash and input/output counts were not mutated (you can also pass the PSBT through `hwi signtx` manually). Broadcast with `finalizepsbt` + `sendrawtransaction`.

## Security, Limits & Platform Notes

- During `signtx`, KristaTech Core invokes `<cmd> --fingerprint <fp> --chain <chain> --stdin signtx` and pipes the base64 PSBT payload over `stdin` rather than passing raw transaction/PSBT bytes in process command-line arguments (preventing `/proc/<pid>/cmdline` disclosure), cleansing the payload buffer on exit and blocking `SIGPIPE` during child I/O.
- Subprocess execution enforces a **`30s` timeout** (`SIGNER_TIMEOUT_MS = 30000`) and a **`4 MiB` stdout/stderr output cap** (`MAX_SIGNER_OUTPUT_BYTES = 4 * 1024 * 1024`), killing the child with `SIGKILL` if either limit is exceeded.
- **POSIX-only:** Subprocess execution (`fork`/`execvp`/`poll`/`pipe`) is supported on POSIX platforms (Linux, macOS) only; **Windows builds are unsupported** and return `"External signer subprocess execution is not supported on Windows builds"`.
