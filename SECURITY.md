# Security Policy

## Supported Versions

Only the latest release on the active Mainnet protocol branch (`develop` / `v2.4.0.0`, Protocol `71011`, `MIN_PEER_PROTO_VERSION = 71010`) receives security updates.

| Version | Protocol Version | Supported |
| --- | --- | --- |
| `v2.4.0.x` | `71011` (`min 71010`) | Yes |
| `< v2.4.0.0` | `<= 71009` | No |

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
- **KristaTech Core (`kristatechd`, `kristatech-cli`, `kristatech-tx`, `kristatech-qt`):** Consensus (ADAM, PoS + PoL, KTDIP3, Model D, KTIP-0013 Shared Masternodes / `OP_CTV` / `MuSig2` / `BIP-371/373` PSBT / Instant Coop Exit, KTIP-0015/0016, MESCAL v2), P2P (`BIP324` v2 transport, `shmnoffer` `71011`), RPC, and wallet cryptography.
- **Official Ecosystem Repositories:** Electrum SPV Server, Wallet SDK, Light/Browser/Mobile Wallets, Explorer, Website, MESCAL Web, Treasury Portal, Faucet, Masternode Setup, and Miner Manager.

## Critical Reminders

- Never share private keys, WIFs, mnemonic seed phrases, `wallet.dat` files, or `.conf`/`.env` RPC credentials when submitting bug reports.
- Verify release archives against the published `SHA256SUMS.txt` before running binaries in production.
