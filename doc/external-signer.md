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
   Returns each device's master fingerprint, type/model, and descriptive name.

2. **Create a watch-only SQLite3 / descriptor wallet linked to external signing:**
   ```bash
   kristatech-cli createwallet "hw_watch" true true "" false true true
   ```
   (`disable_private_keys=true`, `blank=true`, `descriptors=true`, `external_signer=true`, `format="sqlite"`)

3. **Import descriptors from the device (`wpkh(...)`, `tr(...)`, `sh(wpkh(...))`, etc.):**
   ```bash
   kristatech-cli -rpcwallet=hw_watch importdescriptors '[{"desc":"...#<checksum>","timestamp":"now","active":true,"internal":false,"range":[0,1000]}]'
   ```

4. **Verify receiving addresses on the hardware screen:**
   ```bash
   kristatech-cli -rpcwallet=hw_watch walletdisplayaddress "kt1p..."
   ```

5. **Sign and finalize PSBTs:**
   Use `walletprocesspsbt` (or `createpsbt` / `utxoupdatepsbt`), pass through your external signer tool (`hwi signtx`), and broadcast with `finalizepsbt` + `sendrawtransaction`.

## Security & Protocol Notes

- During `signtx`, KristaTech Core invokes `<cmd> --stdin signtx` and pipes the PSBT payload over `stdin` rather than passing raw transaction/PSBT bytes in process command-line arguments (preventing `/proc/<pid>/cmdline` disclosure), with `SIGPIPE` blocking during child I/O.
