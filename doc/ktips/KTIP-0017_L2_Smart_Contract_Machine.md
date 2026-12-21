```text
KTIP: 0017
Title: KristaTech Layer-2 Tokenization & Deterministic WASM-Lite Smart Contract Machine (KRX-L2)
Author: KristaTech Core Developers
Status: Draft
Type: Standard Track (Layer 2 / Smart Contracts / Tokenization)
Created: 2026-12-21
Requires: KTIP-0008, KTIP-0013, KTIP-0014, KTIP-0016
Baseline: KristaTech Core v2.6.0.0 (PROTOCOL_VERSION = 71013, Zero L1 Consensus Fork)
```

## Abstract

This proposal specifies **KRX-L2**, a Layer-2 state machine for the KristaTech (`KRISTA`) network that enables high-throughput token issuance (`KRC-20`, `KRC-721`, `KRC-1155`) and programmable smart contract execution **without requiring a Layer-1 consensus hard fork**. KRX-L2 is designed as a **C++17 daemon (`krista-l2d`)** sharing KristaTech Core's Zero-OpenSSL cryptographic stack (`secp256k1`, BIP-340 Schnorr, `MuSig2`, `blst` BLS12-381, `SHA256d`, and `SQLite3`). It adopts a **hybrid two-layer execution architecture**: core token accounting executes inside audited native host precompiles using `uint128` fixed-point arithmetic (Phase A), while custom programmable logic executes inside a strictly deterministic, no-float, no-SIMD, fuel-metered WebAssembly sandbox (`KRX-WASM v1`, Phase B). State roots anchor to L1 via compact 77-byte `OP_RETURN` commitments (within `MAX_OP_RETURN_RELAY = 83`), and the L1↔L2 bridge reuses `KTIP-0013` Taproot/`MuSig2`/`OP_CTV` vaults attested by `KTIP-0014` LLMQ BLS12-381 quorums.

---

## Motivation

KristaTech L1 (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`) provides 30-second block spacing, lag-1 `"KTLQ"` quorum finality, and stateless UTXO-level `MESCAL` smart contracts ([KTIP-0008](./KTIP-0008_MESCAL.md)), with legacy stateful script opcodes hard-disabled in consensus via `SEC-10`. While this design keeps L1 lean, predictable, and secure as a settlement layer, **stateful multi-user asset ledgers**—such as global token supply tables, account freeze/compliance lists, NFT collections, royalty routing, vesting schedules, and AMM liquidity pools—cannot live directly inside L1 UTXOs without causing severe UTXO set bloat and consensus complexity.

KristaTech L1 already ships the exact cryptographic and anchoring primitives needed for a trust-minimized Layer-2 without modifying L1 consensus:

- **Compact Stateless Anchoring:** `MAX_OP_RETURN_RELAY = 83` bytes ([src/script/standard.h](../../src/script/standard.h)) easily accommodates a 77-byte state-root and batch commitment.
- **Decentralized Attestation Quorums:** Dynamic `5 -> 9 -> 11 -> 15` (`floor(2N/3)+1`) LLMQ BLS12-381 quorums with compact 99-byte O(1) aggregated signatures (`CQuorumSignature::FORMAT_COMPACT_AGG_BLS = 0x02`, [src/llmq.h](../../src/llmq.h)).
- **Covenant Bridge Vaults:** Taproot (`BIP-341/342`), `OP_CHECKTEMPLATEVERIFY` (`OP_CTV`), `MuSig2`, and `CSV` timelocks already proven in [KTIP-0013](./KTIP-0013_Trustless_Shared_Masternodes.md) for cooperative key-path spending and permissionless forced exits.
- **Fast Settlement:** 30-second L1 blocks and lag-1 `"KTLQ"` finality allow deposits and checkpoint anchors to settle quickly.

---

## Architectural Rationale & WASM Trade-Off Analysis

Building on [Tokenized_Assets_Study.md](../Tokenized_Assets_Study.md), this specification re-evaluates the L2 execution engine choice in light of KristaTech's native C++17 Zero-OpenSSL stack and self-owned wallet/explorer ecosystem (`Qt6`, `KristaTech-Wallet-SDK`, `Light-Wallet`, `Browser-Wallet`, `Mobile-Wallet`, `MESCAL-Web`, and `Explorer`).

### Execution Engine Comparison

| Criteria | 1. Pure Native Token Machine (No VM) | 2. Pure WASM VM | 3. EVM Sidechain (Geth / REVM) | 4. **Hybrid: Native KRC + Deterministic WASM-Lite (Selected)** |
| :--- | :---: | :---: | :---: | :---: |
| **Token Issuance UX** | Very High (1-click) | Medium (deploy required) | Medium (Solidity / ERC-20) | **Very High (1-click Native + optional hook)** |
| **Security / Bug Surface** | Lowest | Medium | High (Solidity / reentrancy) | **Low (core native, custom logic isolated)** |
| **Programmability (DEX / Vesting / RWA)** | Very Low | High | Very High | **High** |
| **Gas Cost & Throughput** | Fastest / `O(1)` | Fast | Medium | **`O(1)` Native tokens, metered WASM logic** |
| **Maintenance Overhead** | Lowest | Medium | Very High (separate Go/Rust stack) | **Controlled (staged Phase A -> Phase B)** |
| **KRISTA Ecosystem Fit** | Excellent | High | Medium (split `0x` address/signing UX) | **Excellent (native `kt1...`, Schnorr & BLS12-381)** |

### WebAssembly (WASM) Pros, Cons & Mitigations

**Strengths:**
- **Multi-Language Contract Tooling:** Contracts can be authored in Rust, C++, AssemblyScript (TypeScript-like), or Go (TinyGo), matching KristaTech's existing C++ and TypeScript developer base.
- **Compact Bytecode & High Efficiency:** Native `i64` arithmetic and compact binary encoding reduce L2 data-availability footprint compared to 256-bit EVM stack emulation.
- **Capability-Based Linear Sandbox:** With `WASI` (filesystem, network, clocks, randomness) fully disabled, guest code can only interact with the host via explicitly whitelisted ABI functions.
- **Production Precedent:** Proven across CosmWasm, Soroban, Arbitrum Stylus, NEAR, and Polkadot (`ink!`).

**Risks & Mandatory Mitigations:**
- **IEEE-754 Float Non-Determinism:** `NaN` bit patterns can diverge across `x86_64` and `ARM64` CPUs, risking consensus state forks. **Mitigation:** Statically reject all `f32`/`f64` opcodes at deployment validation.
- **JIT Compilation-Bomb DoS:** Adversarial control-flow graphs can exhaust CPU/RAM in optimizing JIT compilers (Cranelift/LLVM). **Mitigation:** Use a linear-time `O(n)` validator paired with a fuel-metered interpreter (e.g., hardened `wasm3`) or strictly bounded single-pass compiler, enforcing bytecode and block-nesting limits.
- **ABI Boundary & Reentrancy:** Guest↔host marshaling and cross-contract calls introduce attack surface. **Mitigation:** Narrow `krx_v1` host ABI, max call depth `8`, and host-enforced reentrancy locking enabled by default.
- **Binary Verification:** Users must confirm deployed `.wasm` matches published source. **Mitigation:** Standardize reproducible containerized build recipes for explorer verification.

### Rationale for C++17 (`krista-l2d`)

`krista-l2d` is specified in **C++17** (rather than a separate Rust/Go stack) to align directly with `KristaTech Core v2.6.0.0`:
- Direct reuse of audited vendored primitives: `secp256k1` (`BIP-340` Schnorr / `MuSig2`), `blst` (BLS12-381), `SHA256d`, `SQLite3`, and strict integer-only `CAmount`/`uint128` consensus accounting.
- Adherence to the project's Zero-OpenSSL dependency philosophy and existing C++ build/CI/review expertise.
- Straightforward embedding of a small, auditable C/C++ deterministic fuel-metered WASM-Lite interpreter (such as hardened `wasm3` with static float/SIMD rejection) or custom single-pass validator.

---

## Specification

### 1. Architecture Overview

```mermaid
flowchart LR
    subgraph L1["KristaTech L1 (Core v2.6.0.0 - Zero Fork)"]
        VAULT["Taproot Bridge Vault (kt1p...)\nMuSig2/LLMQ + CSV + OP_CTV Escape Hatch"]
        ANCHOR["OP_RETURN Anchor (77 B <= 83 B)\nstate_root + batch_txs_root"]
        LLMQ["LLMQ BLS12-381 Quorum\n(99 B O(1) Aggregated Sig)"]
    end

    subgraph L2["KRX-L2 Node (krista-l2d, C++17)"]
        SEQ["Sequencer / Block Producer\n(2s L2 blocks, ~5m L1 anchor)"]
        NATIVE["Native Token Engine (Phase A)\nKRC-20 / KRC-721 / KRC-1155 (uint128)"]
        WASM["KRX-WASM v1 Sandbox (Phase B)\nNo-Float, No-SIMD, Fuel Metered"]
        STATE["Deterministic State DB\n(SQLite3 + Sparse Merkle Root)"]
    end

    subgraph CLIENTS["KRISTA Ecosystem"]
        APPS["Qt6 / Wallet-SDK / Browser-Wallet\nMobile / Explorer / MESCAL-Web"]
    end

    VAULT <-->|"Deposit / Peg-Out / Forced Exit"| SEQ
    SEQ -->|"Batch Checkpoint (77 B)"| ANCHOR
    LLMQ -->|"BLS Attestation (KRISTA_L2_*)"| SEQ
    SEQ --> NATIVE
    SEQ --> WASM
    NATIVE <-->|"Host ABI (krx_v1)"| WASM
    NATIVE --> STATE
    WASM --> STATE
    APPS <-->|"JSON-RPC + BIP-340 Schnorr"| L2
```

### 2. L1 Anchoring & Zero-Fork Commitment Format (77 Bytes)

Each L2 batch checkpoint is committed on L1 as a single `TX_NULL_DATA` (`OP_RETURN`) output whose payload fits strictly within `MAX_OP_RETURN_RELAY = 83` bytes ([src/script/standard.h](../../src/script/standard.h#L35)), introducing zero permanent L1 UTXO bloat:

| Field | Size | Description |
| :--- | :---: | :--- |
| `magic` | 4 B | Fixed ASCII `"KTL2"` (`0x4b544c32`) |
| `version` | 1 B | Commitment protocol version (`0x01`) |
| `batch_id` | 4 B | Monotonically increasing `uint32_t` (little-endian) batch identifier |
| `state_root` | 32 B | L2 Sparse Merkle Tree state root (`SHA256d`) |
| `batch_txs_root` | 32 B | Merkle root of L2 batch transactions and data-availability commitment |
| `l1_anchor_height` | 4 B | Highest processed L1 deposit / forced-exit block height (`uint32_t` LE) |
| **Total** | **77 B** | **`77 B <= 83 B` (`MAX_OP_RETURN_RELAY`), zero L1 fork required** |

- **Cadence:** L2 produces internal blocks approximately every `2` seconds; one 77-byte checkpoint is anchored to L1 approximately every `10` L1 blocks (`~5` minutes) or whenever batch capacity is reached.

### 3. LLMQ BLS12-381 Attestation & Domain Separation

- Active `KTIP-0014` LLMQ masternode quorums (`floor(2N/3)+1`, scaling dynamically `5 -> 9 -> 11 -> 15`) attest to L2 checkpoints and bridge peg-out batches using `CQuorumSignature::FORMAT_COMPACT_AGG_BLS` (`0x02`, 99-byte O(1) aggregated signature, [src/llmq.h](../../src/llmq.h)).
- To guarantee zero cross-protocol signature replay against existing `BLSDomain` tags in [src/crypto/bls.h](../../src/crypto/bls.h#L21-L33) (including `LLMQ_BLOCK` and `LLMQ_TREASURY`), KRX-L2 defines **strictly disjoint Domain Separation Tags (DSTs)**:
  - `KRISTA_L2_CHECKPOINT_V1` — L2 state-root checkpoint attestations.
  - `KRISTA_L2_BRIDGE_PEGOUT_V1` — L1 Taproot bridge vault peg-out authorizations.
- In Phases A and B, these attestations operate strictly within the L2 P2P layer and L1 vault spending paths; L1 block-validation consensus rules remain unmodified.

### 4. Trust-Minimized L1 ↔ L2 Bridge (`KRISTA` ↔ `L2-KRISTA`)

The bridge reuses the Taproot covenant vault pattern established in [KTIP-0013](./KTIP-0013_Trustless_Shared_Masternodes.md):

1. **L1 → L2 Deposit:** A user sends `KRISTA` to the active Taproot bridge vault (`kt1p...`) referencing their L2 recipient key (or deterministically reusing their `x-only` BIP-340 Schnorr pubkey). After lag-1 `"KTLQ"` finality (`2` L1 blocks ≈ `60` seconds), `krista-l2d` credits `L2-KRISTA` 1:1.
2. **L2 → L1 Cooperative Peg-Out:** A user signs a `BridgeBurn` transaction on L2. The active LLMQ/MuSig2 threshold signs a batched Taproot key-path spend on L1 (high privacy, minimal on-chain fee). Withdrawals are guarded by a configurable per-epoch rate-limit circuit breaker.
3. **Forced Inclusion (Anti-Censorship):** If an L2 sequencer censors a transaction or withdrawal, the user may submit a forced-inclusion marker transaction on L1. Any subsequent L2 batch failing to include eligible L1 forced-inclusion entries within `N` L1 blocks is deemed invalid by honest L2 verifiers.
4. **Permissionless Escape Hatch:** If bridge operators stall or go permanently offline, the Taproot script-path branch gated by `OP_CHECKSEQUENCEVERIFY` (`CSV`) + `OP_CHECKTEMPLATEVERIFY` (`OP_CTV`) unlocks after a safety delay (proposed default: `20,160` L1 blocks ≈ `7` days), allowing users to reclaim locked L1 funds without operator cooperation.

### 5. Native Token Standards (Phase A — Host Precompiles)

All balances and supply limits use **128-bit unsigned integer (`uint128`)** fixed-point arithmetic. Floating-point types (`float`/`double`) are forbidden anywhere in state accounting.

#### 5.1. Deterministic `TokenID`

```text
TokenID = SHA256("KRISTA_KRC_V1" || standard_type || creator_pubkey32 || creator_nonce_u64 || ticker_bytes)
```

#### 5.2. Supported Native Standards

- **`KRC-20` (Fungible Token):**
  - Metadata & parameters: `name` (`<= 64 B`), `symbol` (`2–12` ASCII bytes), `decimals` (`0–18`), `max_supply` (`uint128`; uncapped only when `FLAG_UNCAPPED` is explicitly set), `flags` (`MINTABLE`, `BURNABLE`, `PAUSABLE`, `FREEZABLE`, `HAS_WASM_HOOK`, `FLAG_UNCAPPED`), optional `admin_pubkey` (setting to `0x00..00` via `RenounceAdmin` renders the token permanently immutable), and optional `hook_contract_id` (Phase B WASM hook).
  - Operations: `CreateToken`, `Transfer`, `Approve`, `TransferFrom`, `Mint`, `Burn`, `FreezeAccount`, `SetMetadataHash`, `RenounceAdmin`.
- **`KRC-721` (Non-Fungible Token):**
  - Unique `token_index` (`uint64`), content/metadata hash (`SHA256` or IPFS CID), and protocol-level `royalty_bps` (`0–1000` basis points, i.e., `0%–10%`).
- **`KRC-1155` (Semi-Fungible / RWA / Gaming Assets):**
  - Multi-class ledger (`TokenID` + `class_id` → `uint128` balance) supporting atomic `BatchTransfer`.

### 6. Deterministic WASM-Lite Engine (`KRX-WASM v1`, Phase B)

#### 6.1. Allowed & Prohibited WASM Profile

| Category | Rule | Rationale |
| :--- | :--- | :--- |
| **Allowed** | WASM 1.0 MVP + `sign-extension-ops` + `mutable-globals` + `bulk-memory` | Sufficient for Rust, C++, and AssemblyScript targets while preserving full determinism |
| **Strictly Prohibited** | `f32`, `f64` (all floating-point instructions) | Eliminates IEEE-754 `NaN` bit-pattern divergence across CPU architectures |
| **Strictly Prohibited** | `SIMD` (`v128`), `relaxed-simd`, `threads/atomics`, `WASI`, `reference-types`, `GC`, `tail-call` | Removes timing/hardware dependencies, non-deterministic syscalls, and JIT complexity |
| **Execution Backend** | C++17 linear-time validator + fuel-metered interpreter (or bounded single-pass AOT) | Prevents JIT compilation-bomb DoS attacks |

#### 6.2. Resource & Safety Limits (Draft Defaults)

| Parameter | Limit |
| :--- | :---: |
| Max uncompressed `.wasm` bytecode size | `256 KiB` |
| Max linear memory | `64` WASM pages (`4 MiB`) |
| Max cross-contract / hook call depth | `8` (default host reentrancy lock active) |
| Max fuel per transaction | `10,000,000` fuel |
| Max fuel per L2 block | `50,000,000` fuel |
| Max storage key size | `64 B` |
| Max storage value size | `4 KiB` |

#### 6.3. Narrow Host ABI (`krx_v1`)

Guest contracts may import only the following deterministic host functions:
- **Context:** `krx_caller`, `krx_self`, `krx_block_height`, `krx_block_time` (deterministic time derived from the L1 anchor MTP), `krx_tx_hash`, `krx_gas_remaining`
- **State Storage:** `krx_storage_get`, `krx_storage_set`, `krx_storage_del`
- **Native Token Bridge:** `krx_token_balance`, `krx_token_transfer`, `krx_token_mint`, `krx_token_burn` (authority strictly verified by the host)
- **Host-Accelerated Cryptography:** `krx_sha256`, `krx_blake2b`, `krx_verify_schnorr_bip340`, `krx_verify_bls12_381` (executed natively in C++17 rather than inside WASM)
- **Events & Invocation:** `krx_emit_event`, `krx_call_contract` (enforcing remaining-fuel forwarding, depth limit `<= 8`, and reentrancy guard)

### 7. Fee Economics & State-Bloat Prevention

- **Zero New Coin / Zero Inflation:** All L2 gas, issuance fees, and storage deposits are denominated strictly in **1:1 L1-bridged `KRISTA`**.
- **Fee Distribution Split:**
  - **`50%`** → L2 Sequencer / Block Producer (covering L1 `OP_RETURN` anchor transaction fees and compute).
  - **`30%`** → LLMQ Validator & Bridge Attestor pool (providing sustainable fee yield to `KTIP-0014`/`KTIP-0016` Masternode operators).
  - **`20%`** → Protocol Burn (aligned with L1 `KTBRN` burn philosophy).
- **Issuance & State-Bloat Controls:**
  - Fixed **`10 KRISTA`** `CreateToken` fee (deters ticker/token spam and contributes to the split above).
  - **Refundable byte-based storage deposit** (`KRISTA` per allocated state byte) for contract storage slots and metadata entries; refunded automatically when slots are deleted.

### 8. Security Threat Model & Mitigations

| Threat | Mitigation |
| :--- | :--- |
| **Cross-Platform Non-Determinism / State Fork** | Static rejection of float/SIMD/threads/WASI; `uint128`-only token accounting; continuous cross-arch (`x86_64` vs `ARM64`) determinism fuzzing |
| **JIT Bomb / Gas Exhaustion DoS** | Linear-time `O(n)` validator + instruction-level fuel metering + `256 KiB` bytecode / `4 MiB` RAM / depth `<= 8` caps |
| **Bridge Custody / Drain Risk** | `floor(2N/3)+1` LLMQ BLS12-381 + Taproot `MuSig2` + per-epoch withdrawal rate-limit circuit breaker + `CSV`/`OP_CTV` escape hatch |
| **Sequencer Censorship** | L1 forced-inclusion queue + planned masternode-rotated sequencer selection |
| **Token Spam / State Bloat** | `10 KRISTA` `CreateToken` fee + refundable byte-based storage deposit + canonical `TokenID` display in wallets/explorers |

### 9. Phased Implementation Roadmap

1. **Phase A — MVP Native Token L2 (`krista-l2d` C++17, Zero L1 Fork):**
   - SQLite3 + Sparse Merkle state DB, native `KRC-20` / `KRC-721` / `KRC-1155` precompiles, 77-byte `OP_RETURN` L1 anchoring, LLMQ Taproot bridge (`KRISTA` ↔ `L2-KRISTA`), and integration across `Qt6` Token Studio, `KristaTech-Wallet-SDK`, `Browser-Wallet`, `Light-Wallet`, `Mobile-Wallet`, `MESCAL-Web`, and `Explorer`.
2. **Phase B — Programmable Contracts (`KRX-WASM v1`):**
   - C++17 deterministic WASM-Lite validator & fuel-metered interpreter, `krx_v1` Host ABI, token transfer hooks, reproducible build templates, Rust/C++/AssemblyScript SDKs, and `krx-cli`.
3. **Phase C — Decentralized Sequencing & Cryptographic Verification:**
   - Permissionless sequencer rotation, fraud-proof or ZK state-transition verification, and optional L1 soft-fork integration for direct on-chain bridge-proof verification.

---

## Backward Compatibility

- **Phases A & B introduce ZERO Layer-1 consensus changes.** `KristaTech Core v2.6.0.0` (`PROTOCOL_VERSION = 71013`), genesis block, `pszTimestamp`, `rewarddb`, and existing live nodes continue operating without a hard fork or chain reset.
- Legacy L1 nodes validate 77-byte `KTL2` anchor outputs as standard `TX_NULL_DATA` (`OP_RETURN`) outputs (`77 B <= 83 B`).
- `KTIP-0013` Taproot/`OP_CTV`/`MuSig2` bridge vault transactions use script rules already mandatory under `MANDATORY_SCRIPT_VERIFY_FLAGS` in [src/script/standard.h](../../src/script/standard.h#L48).

---

## Reference Implementation

- **Status:** `Draft` — no `src/` consensus changes or L2 daemon code exist yet.
- **Planned Repository:** Standalone C++17 `krista-l2d` daemon reusing KristaTech Core's Zero-OpenSSL primitives (`secp256k1`, `blst`, `SQLite3`, `SHA256d`).
- **Referenced L1 Primitives & Docs:**
  - [src/script/standard.h](../../src/script/standard.h) (`MAX_OP_RETURN_RELAY = 83`, `MANDATORY_SCRIPT_VERIFY_FLAGS`)
  - [src/llmq.h](../../src/llmq.h) (`CQuorumSignature::FORMAT_COMPACT_AGG_BLS = 0x02`)
  - [src/crypto/bls.h](../../src/crypto/bls.h) (`BLSDomain` separation tags)
  - [KTIP-0008](./KTIP-0008_MESCAL.md) (stateless L1 `MESCAL` contracts)
  - [KTIP-0013](./KTIP-0013_Trustless_Shared_Masternodes.md) (Taproot / `MuSig2` / `OP_CTV` vault pattern)
  - [KTIP-0014](./KTIP-0014_Deterministic_Masternodes.md) (KTDIP3 deterministic masternodes & LLMQ)
  - [KTIP-0016](./KTIP-0016_Role_Separation_Simplification.md) (`45/35/20` Model D economics)
  - [Tokenized_Assets_Study.md](../Tokenized_Assets_Study.md) (prior tokenization study)
