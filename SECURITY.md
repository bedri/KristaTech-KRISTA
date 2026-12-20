# Security Policy

## Supported Versions

Only the latest release on the active Mainnet protocol branch (`develop` / `v2.6.0.0`, Protocol `71013`, `MIN_PEER_PROTO_VERSION = 71012`) receives security updates. Peers running `< 71012` (`< v2.4.1.0`) are rejected by `ActiveProtocol()`.

| Version | Protocol Version | Supported |
| --- | --- | --- |
| `v2.6.0.0` (`develop`) | `71013` (`min 71012`) | Yes |
| `v2.4.1.0 – v2.6.0.0` (tag `7e83c0987`) | `71012` (`min 71012`) | Superseded (protocol-compatible) |
| `< v2.4.1.0` | `<= 71011` (rejected by `ActiveProtocol()`) | No |

## Reporting a Vulnerability

**Do NOT open a public GitHub issue or pull request for security vulnerabilities.**

Please report security issues privately using one of the following channels:

1. **Email:** `security@kristalteknoloji.com`
2. **GitHub Security Advisories:** Use the **Report a vulnerability** button in the **Security** tab of `https://github.com/bedri/KristaTech-KRISTA`.

When reporting, please include:
- A clear description of the vulnerability and affected component (Core consensus, P2P networking, RPC, wallet, Qt GUI, or ecosystem service).
- Steps to reproduce, proof-of-concept, or affected code paths/commit hash.
- Any potential impact assessment (consensus split, DoS, fund loss, key exposure, privilege escalation).

## Response Timeline

- **Acknowledgement:** Within **72 hours** of receiving a report.
- **Triage & Assessment:** Within **7 days**, including confirmation of reproducibility and severity classification.
- **Coordinated Disclosure:** We request that researchers allow reasonable time for patch development, network coordination across Seed/Masternode operators, and release publication before public disclosure.

## Scope

This policy covers:
- **KristaTech Core (`kristatechd`, `kristatech-cli`, `kristatech-tx`, `kristatech-qt`):** Consensus (ADAM, PoS + PoL, KTDIP3, Model D, KTIP-0013 Shared Masternodes / `OP_CTV` / `MuSig2` / `BIP-371/373` PSBT / Instant Coop Exit, KTIP-0015/0016, MESCAL v2), Zero-OpenSSL cryptography (`secp256k1`, `blst`, ChaCha20-Poly1305, SHA-2, AES, MuHash3072), P2P (`BIP-324` v2 transport, `BIP-155` `ADDRv2`, `BIP-330` Erlay, `BIP-339` `WTXIDRELAY`, `shmnoffer` `71011`, `shmnjoin`/`shmnocancel` `71013`), wallet & privacy (`BIP-352` Silent Payments, static SQLite3 backend & `migratewallet`, `BIP-380..390` Output Descriptors, HWI External Signer), sync/storage (`AssumeUTXO`, block pruning, `BIP-157/158` compact block filters), RPC, and wallet/Qt6 security.
- **Official Ecosystem Repositories:** Electrum SPV Server, Wallet SDK, Light/Browser/Mobile Wallets, Explorer, Website, MESCAL Web, Treasury Portal, Faucet, Masternode Setup, and Miner Manager.

## Critical Reminders

- Never share private keys, WIFs, mnemonic seed phrases, `wallet.dat` files, or `.conf`/`.env` RPC credentials when submitting bug reports.
- Verify release archives against the published `SHA256SUMS.txt` before running binaries in production.
