KristaTech Core
=============

Setup
---------------------
[KristaTech Core](https://krista.kristalteknoloji.com/) is the original KristaTech client and it builds the backbone of the network. However, it downloads and stores the entire history of KristaTech transactions; depending on the speed of your computer and network connection, the synchronization process can take anywhere from a few hours to a day or more. Thankfully you only have to do this once.

Running
---------------------
The following are some helpful notes on how to run KristaTech Core on your native platform.

### Unix

Unpack the files into a directory and run:

- `bin/kristatech-qt` (GUI) or
- `bin/kristatechd` (headless)

### Windows

Unpack the files into a directory, and then run `kristatech-qt.exe`.

### macOS

Drag KristaTech-Qt to your applications folder, and then run KristaTech-Qt.

### Need Help?

* See the [Root Documentation](../README.md) and [Trustless Shared Masternode Demo & Guide](Trustless_Shared_Masternode_Demo.md) for help and more information.
* Visit the [KristaTech Homepage](https://krista.kristalteknoloji.com/) for the latest updates and community links.

Building
---------------------
The following are developer notes on how to build KristaTech Core on your native platform. They are not complete guides, but include notes on the necessary libraries, compile flags, etc.

- [Dependencies](dependencies.md)
- [macOS Build Notes](build-osx.md)
- [Unix Build Notes](build-unix.md)
- [Windows Build Notes](build-windows.md)
- [Gitian Building Guide](gitian-building.md)

Consensus Architecture & Advanced Features
---------------------
KristaTech Core runs on specialized consensus mechanisms designed for decentralization, speed, and advanced smart contract capabilities. All documentation is available in both English (default) and Turkish:

- **Technical Whitepaper**: [English](Whitepaper.md) ([PDF Version](Whitepaper.pdf)) or [Turkish (TR)](Whitepaper_TR.md) ([PDF Version](Whitepaper_TR.pdf))
- **A Decentralized Approach Model (ADAM)**: [English](A%20Decentralized%20Approach%20Model%20%28ADAM%29.md) or [Turkish (TR)](A%20Decentralized%20Approach%20Model%20%28ADAM%29_TR.md)
- **ADAM Consensus Guide**: [English](ADAM_Consensus.md) or [Turkish (TR)](ADAM_Consensus_TR.md)
- **ADAM Security Analysis**: [English](ADAM_Security_Analysis.md) or [Turkish (TR)](ADAM_Security_Analysis_TR.md)
- **Proof of BLS (PoBLS) Consensus**: [English](PoBLS_Consensus.md) or [Turkish (TR)](PoBLS_Consensus_TR.md)
- **MPA & PoMBL Consensus Guide**: [English](MPA_Consensus.md) or [Turkish (TR)](MPA_Consensus_TR.md)
- **MESCAL Smart Contracts**: [English](MESCAL.md) or [Turkish (TR)](MESCAL_TR.md)
- **MESCAL Usecases**: [English](MESCAL_Usecases.md) or [Turkish (TR)](MESCAL_Usecases_TR.md)
- **Tokenomics Model Study**: [English](Tokenomics_Study.md) or [Turkish (TR)](Tokenomics_Study_TR.md)
- **Hardcap & Halving Analysis**: [English](Hardcap_Analysis.md) or [Turkish (TR)](Hardcap_Analysis_TR.md)
- **Masternode Setup Guide**: [English](Masternode_Setup.md) or [Turkish (TR)](Masternode_Setup_TR.md)
- **Multi-Masternode Single IP Guide**: [English](Multi_Masternode_Single_IP.md) or [Turkish (TR)](Multi_Masternode_Single_IP_TR.md)
- **Trustless Shared Masternode Demo & Guide (`KTIP-0013`)**: [English](Trustless_Shared_Masternode_Demo.md) or [Turkish (TR)](Trustless_Shared_Masternode_Demo_TR.md) ([1080p EN/TR Video & GIF Showcase](media/))
- **Sentry Node Setup Guide**: [English](Sentry_Node_Setup.md) or [Turkish (TR)](Sentry_Node_Setup_TR.md)
- **Miner Registration Guide**: [English](Miner_Registration.md) or [Turkish (TR)](Miner_Registration_TR.md)
- **Security Audit Report**: [English](Security_Audit.md) or [Turkish (TR)](Security_Audit_TR.md)
- **Future Blocks Queue**: [English](Future_Blocks_Queue.md) or [Turkish (TR)](Future_Blocks_Queue_TR.md)
- **KRISTA vs DASH Comparison**: [English](KRISTA%20vs%20DASH.md) or [Turkish (TR)](KRISTA%20vs%20DASH_TR.md)
- **Tokenized Assets Study**: [English](Tokenized_Assets_Study.md) or [Turkish (TR)](Tokenized_Assets_Study_TR.md)
- **Ideas for a New Proof Algorithm**: [English](IDEAS%20FOR%20A%20NEW%20PROOF%20ALGORITHM.md) or [Turkish (TR)](IDEAS%20FOR%20A%20NEW%20PROOF%20ALGORITHM_TR.md)
- **Exchange & Swap Integration Guide**: [Exchange Integration Guide](Exchange_Integration.md)

KristaTech Improvement Proposals (KTIPs)
---------------------
- **KTIP-0001 (KTIP Process)**: [English](ktips/KTIP-0001_KTIP_Process.md) or [Turkish (TR)](ktips/KTIP-0001_KTIP_Process_TR.md)
- **KTIP-0002 (ADAM Cooperative Consensus)**: [English](ktips/KTIP-0002_ADAM.md) or [Turkish (TR)](ktips/KTIP-0002_ADAM_TR.md)
- **KTIP-0003 (PoMPA Weight & Dual Mining)**: [English](ktips/KTIP-0003_PoMPA_Dual_Mining.md) or [Turkish (TR)](ktips/KTIP-0003_PoMPA_Dual_Mining_TR.md)
- **KTIP-0004 (PoMBL Dual-Signature Validation)**: [English](ktips/KTIP-0004_PoMBL.md) or [Turkish (TR)](ktips/KTIP-0004_PoMBL_TR.md)
- **KTIP-0005 (PoBLS Hybrid ECDSA/BLS12-381 Signatures)**: [English](ktips/KTIP-0005_PoBLS.md) or [Turkish (TR)](ktips/KTIP-0005_PoBLS_TR.md)
- **KTIP-0006 (Model D Network Upgrade)**: [English](ktips/KTIP-0006_Model_D.md) or [Turkish (TR)](ktips/KTIP-0006_Model_D_TR.md) *(economic splits updated in `KTIP-0016`)*
- **KTIP-0007 (Protocol Scaling Upgrade & BIP152)**: [English](ktips/KTIP-0007_Scaling_Upgrade.md) or [Turkish (TR)](ktips/KTIP-0007_Scaling_Upgrade_TR.md)
- **KTIP-0008 (MESCAL Smart Contracts & Taproot P2TR)**: [English](ktips/KTIP-0008_MESCAL.md) or [Turkish (TR)](ktips/KTIP-0008_MESCAL_TR.md)
- **KTIP-0009 (Dual-Path Miner Registration — Partially Superseded by `KTIP-0016`)**: [English](ktips/KTIP-0009_Miner_Registration_Dual_Track.md) or [Turkish (TR)](ktips/KTIP-0009_Miner_Registration_Dual_Track_TR.md) *(historical `7+1+3` / `8+2+5`; active `v2.6.0.0` (`develop`) [since `v2.3.1.0`] uses `10`-seat `5` Coin-Lock + `5` Free Entry [cap `150`] with `10 KRISTA` PoW-Lock removed)*
- **KTIP-0010 (KTDIP3 Activity, Standby Handover, Relaxed Quorum & Equal-Work Incentives)**: [English](ktips/KTIP-0010_Consensus_Liveness_Incentives.md) or [Turkish (TR)](ktips/KTIP-0010_Consensus_Liveness_Incentives_TR.md)
- **KTIP-0011 (Sentry Relay Topology & LLMQ Treasury Governance; Future Blocks Queue retired in 71001)**: [English](ktips/KTIP-0011_Sentry_FutureBlocks_Treasury.md) or [Turkish (TR)](ktips/KTIP-0011_Sentry_FutureBlocks_Treasury_TR.md)
- **KTIP-0012 (Taproot/CSV/BIP68 Consensus, P2P/RPC DoS Hardening, BIP324, HeadersSyncState & PSBT)**: [English](ktips/KTIP-0012_Security_BIP324_HeadersSync_PSBT.md) or [Turkish (TR)](ktips/KTIP-0012_Security_BIP324_HeadersSync_PSBT_TR.md)
- **KTIP-0013 (Trustless Shared Masternodes — Active since `v2.4.0.0` [`71011`]; Marketplace Relay in `develop` [`71013`] under `BASE_NETWORK`)**: [English](ktips/KTIP-0013_Trustless_Shared_Masternodes.md) / [Turkish (TR)](ktips/KTIP-0013_Trustless_Shared_Masternodes_TR.md) | [Live Demo & Guide](Trustless_Shared_Masternode_Demo.md) *(adds `SHMN_JOIN_PROTO_VERSION = 71013` `shmnjoin`/`shmnocancel` relay & `sharedmn_offers.dat` persistence)*
- **KTIP-0014 (Deterministic On-Chain Masternodes — KTDIP3 & v3 Shared MNs)**: [English](ktips/KTIP-0014_Deterministic_Masternodes.md) or [Turkish (TR)](ktips/KTIP-0014_Deterministic_Masternodes_TR.md)
- **KTIP-0015 (Deterministic Accrued Reward Ledger — `rewarddb`, Block 1+ under `BASE_NETWORK`)**: [English](ktips/KTIP-0015_Reward_Ledger.md) or [Turkish (TR)](ktips/KTIP-0015_Reward_Ledger_TR.md)
- **KTIP-0016 (`v2.3.0.0` / `v2.3.1.0`, `71009` — 3-Tier Role Separation, 3-Enum `UpgradeIndex` Consolidation & `45/35/20` Model D + `M < 25` Ramp-In)**: [English](ktips/KTIP-0016_Role_Separation_Simplification.md) or [Turkish (TR)](ktips/KTIP-0016_Role_Separation_Simplification_TR.md)

Mainnet vs Testnet Parameter Comparison (`v2.6.0.0` [`develop`], `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`)
---------------------
To ensure consistency across network configurations, the active `v2.6.0.0` (`develop`) parameters and consolidated 3-enum `Consensus::UpgradeIndex` layout across Mainnet and Testnet are detailed below (Genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` remain strictly unchanged):

| Parameter | Mainnet Value | Testnet Value |
| --- | --- | --- |
| **P2P Port** | 27999 | 27989 (`27939` Regtest) |
| **RPC Port** | 27979 | 27919 (`27929` Regtest) |
| **Protocol Version (`PROTOCOL_VERSION` / `MIN_PEER_PROTO_VERSION`)** | `71013` / `71012` (`NODE_WITNESS`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, `v2.6.0.0` / `develop`) | `71013` / `71012` (`NODE_WITNESS`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, `v2.6.0.0` / `develop`) |
| **Base58 Address Prefix** | `KT...` (starts with KT) | `kt...` (starts with kt) |
| **Bech32 / Bech32m Address HRP** | `kt` (`kt1q...` SegWit v0, `kt1p...` Taproot v1) | `tk` (`tk1q...` / `tk1p...`; Regtest `ktrt1q...` / `ktrt1p...`) |
| **BIP-352 Silent Payment HRP** | `ktsp` (`ktsp1q...`) | `tksp` (`tksp1q...`; Regtest `ktrtsp1q...`) |
| **Target Block Spacing** | 30 seconds | 30 seconds (`10` seconds Regtest) |
| **Time Slot Length** | 15 seconds | 15 seconds |
| **Block Weight / Size Limits** | `8,000,000` weight units (`MAX_BLOCK_WEIGHT`; `600,000` std tx weight; `160,000` sigop cost) | `8,000,000` weight units (`MAX_BLOCK_WEIGHT`; `600,000` std tx weight; `160,000` sigop cost) |
| **Compact Blocks** | BIP152 v2 `wtxid` Activated (`MSG_CMPCT_BLOCK = 20`) | BIP152 v2 `wtxid` Activated (`MSG_CMPCT_BLOCK = 20`) |
| **Upgrade 1: `BASE_NETWORK` (`"Base"`)** | `ALWAYS_ACTIVE = 0` (Base + permanent Block-1 rules: SegWit/Taproot, `OP_CTV` BIP-119, `MuSig2` BIP-327, BIP-371/373 PSBT, KTDIP3 v3 Trustless Shared Masternodes [KTIP-0013, `shmnoffer` `71011`, `shmnjoin`/`shmnocancel` `71013`, `sharedmn_offers.dat`], UTXO Hygiene `OP_RETURN <"KTBRN">` & `240`-block epoch treasury, Adaptive Registration PoW `HashX11KVS`, and KTIP-0015 `rewarddb`) | `ALWAYS_ACTIVE = 0` (and `0` Regtest; same permanent Block-1 rules) |
| **Upgrade 2: `UPGRADE_MODELD` (`"ModelD"`)** | **block `200`** (Unified Hybrid Transition Epoch: PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2, P2PKH block signatures, Stake Min Depth v2, `10`-seat ADAM/PoMBL, PoBLS coordinator handover, KTIP-0016 `45/35/20` Model D + `M < 25` ramp-in; lag-1 `"KTLQ"` receipts activate at **`202+`** when `M >= 5`) | **block `200`** (and `200` Regtest; lag-1 `"KTLQ"` receipts activate at `201+` when `M >= 5`) |
| **Upgrade 3: `UPGRADE_TESTDUMMY` (`"Test_dummy"`)** | `NO_ACTIVATION_HEIGHT = -1` (test/upgrade harness placeholder) | `NO_ACTIVATION_HEIGHT = -1` |
| **3-Tier Role Separation (`KTIP-0016`)** | `4,200 KRISTA` MNs excluded from ADAM miner committee (`SelectAdamNodes`, LLMQ/Passive/Coordinator only); `10`-seat ADAM (`5` Coin-Lock `250 KRISTA` CLTV + `5` Free Entry `0 KRISTA` PoW); `10 KRISTA PoW-Lock` rejected (`"bad-txns-powlock-deprecated"`) | Same (`4,200 KRISTA` MN / `250 KRISTA` Coin-Lock / `0 KRISTA` Free Entry; `10 KRISTA PoW-Lock` rejected) |
| **ADAM Miner Committee & Threshold (`nAdamThresholdModelD`)** | `10` seats (`5` Coin-Lock + `5` Free Entry, bidirectional spillover); threshold **`5`**, relaxing by `1` every `60s` after `120s` down to `3` (`ADAM_MODELD_MIN_RELAXED_THRESHOLD`) | `10` seats (`5` Coin-Lock + `5` Free Entry); threshold **`3`** (`5` -> `3` Regtest) |
| **Adaptive Registration PoW (`HashX11KVS`, Block 1+)** | `15–19 bit` (`15 / 35 / 70 / 110` thresholds, `20`-block challenge freshness, `240`-block lease, cap `150`) | `12–16 bit` (`8–12 bit` Regtest; `15 / 35 / 70 / 110`, `20`-block challenge, `50`-block lease from `200`, cap `150`) |
| **PoBLS Coordinator & LLMQ Fallback** | `Primary` uniformly over matured Active MNs (`SHA256D(adamSeed \|\| "ADAM_MN_COORD_V6")`), `45s` XOR fallback over Active MNs (`>= 2` MNs); `< 5` MNs LLMQ bootstrap caps Coin-Lock seats at `2` (`LLMQ_FALLBACK_COIN_LOCK_CAP`) | Same (`Primary` + `45s` XOR fallback over Active MNs; `LLMQ_FALLBACK_COIN_LOCK_CAP = 2`) |
| **Bootstrap Limit (`nAdamBootstrapLimit`)** | `2,500` blocks | `100,000` blocks (`1,000` Regtest) |
| **ADAM Quorum Enforcement (`nAdamQuorumEnforcementHeight`)** | block `200` | block `0` (and `0` Regtest) |
| **ADAM Emergency Liveness (`nAdamEmergencyLivenessHeight`)** | block `12165` (`>=300s` threshold relaxation to `2 -> 1 -> 0`) | block `1` (and `1` Regtest) |
| **LLMQ Quorum Resilience (`nAdamQuorumResilienceHeight`)** | block `16600` (mid-epoch turnover fallback & banned MN exclusion) | block `1` (and `1` Regtest) |
| **VRF Key Maturity (`ADAM_VRF_KEY_MATURITY`)** | `100` blocks | `100` blocks |
| **Operator BLS Rotation Cooldown (`nProUpRegCooldownBlocks`)** | `100` blocks (`bad-proupreg-cooldown`) | `100` blocks (`bad-proupreg-cooldown`) |
| **PoSe Revive Cooldown & Scoring (`nPoseReviveCooldownBlocks`)** | `120` blocks; `-5` recovery for `"KTLQ"` signers & active Coordinator, `+5` only for missed primary Coordinator replaced on-chain, `0` for LLMQ non-signers | `12` blocks (`12` Regtest); same `-5` / `+5` / `0` scoring |
| **LLMQ BFT Quorum Threshold (`llmq::GetQuorumThreshold`)** | `floor(2N/3) + 1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15` (`5 -> 9 -> 11 -> 15`) | `floor(2N/3) + 1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15` |
| **Model D Net Pool Split (`93%` after `7%` Base Treasury)** | Steady (`M >= 25`): `10%` Passive MN (`1.5810`) / `35%` Signer-Only `"KTLQ"` LLMQ (`5.5335`) / `35%` 10-Seat ADAM Miners (`5.5335`: `17.5%` CL + `17.5%` Free, `0.55335`/seat) / `20%` Producer (`3.1620`; PoS `17%` Staker + `3%` Coordinator); `M < 25`: LLMQ scales `35% * max(1, M) / 25` and unused share transfers 1:1 to ADAM; unclaimed `50%` Burn (`OP_RETURN <"KTBRN">`) + `50%` Accrued Treasury | Same `45 / 35 / 20` (`M < 25` ramp-in) net pool split |
| **KTIP-0015 `rewarddb` Auto-Flush (`Block 1+`)** | `21 / 85` (`4.20000000 KRISTA` Period 0, floor `0.01`), `2,880`-block inactivity flush (`>= 0.0001 KRISTA`), `259,200`-block dust prune, max `16`/block FIFO | `1 / 10` (`1.70000000 KRISTA` Period 0, floor `0.01`), `60`-block inactivity (`20` Regtest), `1,000`-block dust prune (`200` Regtest), max `16`/block FIFO |
| **Base Treasury Epoch Interval (`nTreasuryPayoutInterval`)** | `240` blocks (`2h`, stateless `7%` epoch payout) | `20` blocks (`10` Regtest) |
| **Coinbase Maturity** | `100` blocks | `15` blocks (`10` Regtest) |
| **Stake Min Age** | `1` hour (`3,600` seconds) | `0` seconds |
| **Stake Min Depth** | `100` blocks | `30` blocks (`2` Regtest) |
| **Stake Min Depth V2 (`nStakeMinDepthV2`, `UPGRADE_MODELD`)** | `600` blocks (from block `200`; Block `2+` coins stake-eligible at `#602+`) | `30` blocks (from block `200`; `2` Regtest) |
| **Developer Fund Address** | `KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP` | `ktEooARF3HdV8w59LUc5jaHrS7GBL7974Uy` |
| **Treasury Governance Spend Height (`nTreasuryGovernanceStartHeight`)** | block `200` (`7%` allocation active from block `2`) | block `200` (`100` Regtest; `7%` allocation active from block `2`) |

> Note: Prior to `v2.3.0.0`, KristaTech tracked 15–22 granular `UpgradeIndex` flags (`UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, `UPGRADE_POMBL`). All active rules from those flags were consolidated cleanly into `BASE_NETWORK`, `UPGRADE_MODELD`, and `UPGRADE_TESTDUMMY` without changing historical block validity.


Development
---------------------
The KristaTech repo's [root README](../README.md) contains relevant information on the development process and automated testing.

- [Developer Notes](developer-notes.md)
- [Multiwallet Qt Development](multiwallet-qt.md)
- [Release Notes](release-notes.md)
- [Release Process](release-process.md)
- [KristaTech Homepage](https://krista.kristalteknoloji.com/)
- [Translation Process](translation_process.md)
- [Unit Tests](unit-tests.md)
- [Unauthenticated REST Interface](REST-interface.md)
- [Dnsseed Policy](dnsseed-policy.md)

### Resources
* Discuss on the [KristaTech Homepage](https://krista.kristalteknoloji.com/).

### Miscellaneous
- [Assets Attribution](assets-attribution.md)
- [External Signer Support](external-signer.md)
- [Files](files.md)
- [Tor Support](tor.md)
- [Init Scripts (systemd/upstart/openrc)](init.md)

License
---------------------
Distributed under the [MIT software license](../COPYING).
This product includes cryptographic software (`libsecp256k1`, `blst` BLS12-381, internal SHA-2/AES/ChaCha20-Poly1305/MuHash implementations) and UPnP software written by Thomas Bernard (with zero OpenSSL dependency).
