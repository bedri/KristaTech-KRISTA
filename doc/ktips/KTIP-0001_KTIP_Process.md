```
KTIP: 0001
Title: KTIP Process
Author: KristaTech Core Developers
Status: Active
Type: Process
Created: 2026-06-16
```

## Abstract
This document defines the KristaTech Improvement Proposal (KTIP) process. A KTIP is a design document providing information to the KristaTech community, or describing a new feature for KristaTech or its processes or environment.

## Motivation
KristaTech requires a standardized, transparent, and structured process for introducing, discussing, and documenting network improvements, protocol modifications, and consensus upgrades. By establishing the KTIP process, we ensure that technical specifications are detailed, backward compatibility is evaluated, and implementation details are archived for developers and network participants.

## KTIP Types
We classify KTIPs into three distinct categories:
1. **Standard Track**: Any change that affects the core protocol, block validation rules, consensus parameters, cryptographic primitives, P2P network serialization, or RPC interface.
2. **Informational**: Guidelines, design patterns, or general information relevant to the ecosystem, developers, and mining pools.
3. **Process**: Proposals to alter the development workflow, code compilation guidelines, continuous integration pipeline, or documentation structures.

## KTIP Lifecycle
A KTIP transitions through the following states during its lifetime:

```mermaid
stateDiagram-v2
    [*] --> Draft : Author submits draft
    Draft --> Proposed : Peer review requested
    Proposed --> Active : Deployed on Testnet/Regtest
    Proposed --> Rejected : Abandoned or rejected
    Active --> Final : Activated on Mainnet via consensus height
    Active --> Rejected : Reverted/replaced
```

* **Draft**: The proposal is in progress and actively edited by the authors.
* **Proposed**: The proposal is complete, formally submitted, and undergoing review by core developers and the community.
* **Active**: The proposal has been approved and its implementation is deployed and testing on the Testnet and Regtest environments.
* **Final**: The proposal has been successfully activated on Mainnet through a deterministic `Consensus::UPGRADE_*` block height trigger.
* **Rejected**: The proposal is closed without activation, either due to security flaws, lack of consensus, or replacement by a superior proposal.

## Document Template
Every KTIP must begin with a metadata header block (enclosed in a text block) and contain the following structured sections:
1. **Abstract**: A concise technical summary of the proposed change (under 200 words).
2. **Motivation**: The rationale explaining why the current protocol is insufficient and why the upgrade is necessary.
3. **Specification**: The exact technical details of the proposal, including mathematical formulas, data structures, state machines, and consensus parameters.
4. **Backward Compatibility**: An evaluation of the upgrade's impact on legacy nodes (e.g., Soft Fork or Height-Gated Hard Fork).
5. **Reference Implementation**: Links to the pull requests, commits, or source code files implementing the specification.

## Index of Active KTIPs

| KTIP | Title | Type | Status | Documents |
| :--- | :--- | :--- | :--- | :--- |
| **KTIP-0001** | KTIP Process | Process | Active | [EN](KTIP-0001_KTIP_Process.md) / [TR](KTIP-0001_KTIP_Process_TR.md) |
| **KTIP-0002** | ADAM Cooperative Consensus | Standard Track (Consensus) | Active | [EN](KTIP-0002_ADAM.md) / [TR](KTIP-0002_ADAM_TR.md) |
| **KTIP-0003** | PoMPA Weight & Dual Mining | Standard Track (Consensus) | Active | [EN](KTIP-0003_PoMPA_Dual_Mining.md) / [TR](KTIP-0003_PoMPA_Dual_Mining_TR.md) |
| **KTIP-0004** | PoMBL Dual-Signature Validation | Standard Track (Consensus) | Active | [EN](KTIP-0004_PoMBL.md) / [TR](KTIP-0004_PoMBL_TR.md) |
| **KTIP-0005** | PoBLS Hybrid ECDSA/BLS12-381 Signature Consensus | Standard Track (Consensus) | Active | [EN](KTIP-0005_PoBLS.md) / [TR](KTIP-0005_PoBLS_TR.md) |
| **KTIP-0006** | Model D Network Upgrade (LLMQ, Deterministic Quorums & Reward Splits) | Standard Track (Consensus) | Active (Updated by KTIP-0015/0016) | [EN](KTIP-0006_Model_D.md) / [TR](KTIP-0006_Model_D_TR.md) |
| **KTIP-0007** | Protocol Scaling Upgrade (8 MB Blocks, 30s Spacing, BIP152) | Standard Track (Consensus) | Active | [EN](KTIP-0007_Scaling_Upgrade.md) / [TR](KTIP-0007_Scaling_Upgrade_TR.md) |
| **KTIP-0008** | MESCAL Declarative Smart Contracts & Taproot (P2TR / BIP-350) | Standard Track (Consensus / Script) | Active | [EN](KTIP-0008_MESCAL.md) / [TR](KTIP-0008_MESCAL_TR.md) |
| **KTIP-0009** | Dual-Path Miner Registration & Quotas (5 Coin-Lock + 5 Free Entry) | Standard Track (Consensus) | Active (Updated by KTIP-0016) | [EN](KTIP-0009_Miner_Registration_Dual_Track.md) / [TR](KTIP-0009_Miner_Registration_Dual_Track_TR.md) |
| **KTIP-0010** | On-Chain Heartbeat Pings, Standby Handover, Relaxed Quorum & Equal-Work Incentives | Standard Track (Consensus / Economics) | Active | [EN](KTIP-0010_Consensus_Liveness_Incentives.md) / [TR](KTIP-0010_Consensus_Liveness_Incentives_TR.md) |
| **KTIP-0011** | Sentry Node DDoS Shielding, Bounded Future Blocks Queue & LLMQ Treasury Governance | Standard Track (Network / Governance) | Active | [EN](KTIP-0011_Sentry_FutureBlocks_Treasury.md) / [TR](KTIP-0011_Sentry_FutureBlocks_Treasury_TR.md) |
| **KTIP-0012** | Taproot/CSV/BIP68 Consensus Enforcement, P2P/DoS Hardening, BIP324 v2 Transport, HeadersSyncState & PSBT | Standard Track (Consensus / Network / Wallet) | Active | [EN](KTIP-0012_Security_BIP324_HeadersSync_PSBT.md) / [TR](KTIP-0012_Security_BIP324_HeadersSync_PSBT_TR.md) |
| **KTIP-0013** | Trustless Shared Masternodes via Taproot, `OP_CTV`, `MuSig2`, BIP-371/373 PSBT & KTDIP3 v3 (Rev 3) | Standard Track (Consensus / Masternode / Wallet) | Active (`v2.4.0.0`; extended in Proto `71013`) | [EN](KTIP-0013_Trustless_Shared_Masternodes.md) / [TR](KTIP-0013_Trustless_Shared_Masternodes_TR.md) |
| **KTIP-0014** | Deterministic On-Chain Masternodes (KRISTA-DIP3, v2 Hot/Cold BLS & v3 Shared MNs) | Standard Track (Consensus / Masternode) | Active | [EN](KTIP-0014_Deterministic_Masternodes.md) / [TR](KTIP-0014_Deterministic_Masternodes_TR.md) |
| **KTIP-0015** | Deterministic Accrued Reward Ledger & Auto-Flush (`rewarddb`) | Standard Track (Consensus / Economics) | Active | [EN](KTIP-0015_Reward_Ledger.md) / [TR](KTIP-0015_Reward_Ledger_TR.md) |
| **KTIP-0016** | 3-Tier Role Separation (`0 -> 250 -> 4,200`), 3-Enum Consolidation & Model D `45/35/20` | Standard Track (Consensus / Economics) | Active | [EN](KTIP-0016_Role_Separation_Simplification.md) / [TR](KTIP-0016_Role_Separation_Simplification_TR.md) |
| **KTIP-0017** | KristaTech Layer-2 Tokenization & Deterministic WASM-Lite Smart Contract Machine (KRX-L2) | Standard Track (Layer 2 / Smart Contracts / Tokenization) | Draft | [EN](KTIP-0017_L2_Smart_Contract_Machine.md) / [TR](KTIP-0017_L2_Smart_Contract_Machine_TR.md) |
