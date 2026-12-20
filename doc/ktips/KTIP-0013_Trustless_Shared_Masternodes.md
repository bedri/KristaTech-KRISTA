# KTIP-0013: Trustless Shared Masternodes via Taproot, `OP_CTV` (BIP-119), `MuSig2` (BIP-327), BIP-371 PSBT & KTDIP3 Multi-Payee Consensus (Rev 3)

- **KTIP**: 0013
- **Title**: Trustless Shared Masternodes via Taproot, `OP_CTV` (BIP-119), `MuSig2` (BIP-327), BIP-371 PSBT & KTDIP3 Multi-Payee Consensus (Rev 3)
- **Author**: KristaTech Core Developers
- **Status**: Implemented & Active (Initially activated `v2.4.0.0` / `BASE_NETWORK` / `71011`; current baseline `v2.6.0.0` / `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`)
- **Type**: Standard Track (Consensus / Script / KTDIP3 / Reward Ledger / Wallet)
- **Created**: 2026-11-17
- **Updated**: 2026-12-20
- **Live Demo & CLI Guide**: [Trustless_Shared_Masternode_Demo.md](../Trustless_Shared_Masternode_Demo.md) ([5-Node Regtest Script](../../contrib/demos/trustless_shared_mn_demo.py))
- **Requires**: [KTIP-0005](./KTIP-0005_PoBLS.md), [KTIP-0006](./KTIP-0006_Model_D.md), [KTIP-0008](./KTIP-0008_MESCAL.md), [KTIP-0012](./KTIP-0012_Security_BIP324_HeadersSync_PSBT.md), [KTIP-0014](./KTIP-0014_Deterministic_Masternodes.md), [KTIP-0015](./KTIP-0015_Reward_Ledger.md), [KTIP-0016](./KTIP-0016_Role_Separation_Simplification.md)

---

## Abstract & `v2.4.0.0` Architectural Context

This specification defines KristaTech's **Stage B Fully Trustless Shared Masternode** protocol. It enables up to **`5` independent co-owners** (each contributing `>= 20.00%` / `>= 840 KRISTA` equivalent collateral stake) to jointly fund and operate a `4,200 KRISTA` deterministic KTDIP3 Masternode backed by a **Taproot (`kt1p...`, `OP_1 <32B Q>`)** collateral output with:

1. **Zero Operator Custody:** VPS hot nodes operate solely with `blsPrivKey` via `activemasternode.conf` and hold zero spending or payout-routing authority.
2. **Zero Majority-Custody Principal Risk (`OP_CHECKTEMPLATEVERIFY` + `CSV`):** Every Trustless Vault commits to a unilateral timelocked **`OP_CTV` (`OP_NOP4 = 0xb3`, BIP-119)** + **`OP_CHECKSEQUENCEVERIFY` (BIP-68/112)** Tapscript leaf guaranteeing proportional principal refund back to each co-owner's pre-committed `refundScriptPubKey`—even if `N - 1` co-owners vanish or collude—paired with a **provably unspendable `KTPROTX` admin leaf** for quorum-based operator rotation.
3. **Cooperative Key-Path Aggregation (`BIP-327 MuSig2`):** An upgraded `libsecp256k1` (`0.7.0+`) with `--enable-module-musig` allows `N-of-N` co-owners to aggregate a single Taproot internal key `P` for compact `64`-byte cooperative exits and `64`-byte `CProRegTx` / `CProUpRegTx` v3 authorizations, alongside direct Tapscript `OP_CHECKSIGADD` authorization in `ProTx` payloads (`MAX_PROTX_PAYLOAD_SCRIPT_SIZE = 2048` bytes).
4. **Immutable Consensus Multi-Payee Routing & `rewarddb` Accrual:** `CProRegTx` v3 locks up to `5` immutable `vPayees` shares (`10,000` bps total) at registration time. Rewards flow through deterministic `128`-bit splitting into **KTIP-0015 `rewarddb`** (`CRewardLedgerManager`), eliminating per-block `chainstate` UTXO bloat regardless of how many shared Masternodes exist.

> [!NOTE]
> **Alignment with `v2.3.1.0` / `v2.4.0.0` Economics & `UpgradeIndex` Consolidation:**
> - **3-Tier Role Separation & `45 / 35 / 20` Model D Split ([KTIP-0016](./KTIP-0016_Role_Separation_Simplification.md)):** The legacy `10 KRISTA` `PoW-Lock` tier (`Track 2A` in earlier drafts) has been removed (`bad-txns-powlock-deprecated`), leaving the clean `0 -> 250 -> 4,200 KRISTA` participation ladder (`PoS/PoL`, `5` Coin-Lock `250 KRISTA` + `5` Free Entry `0 KRISTA` ADAM seats, and `4,200 KRISTA` MNs). Masternodes hold `0%` ADAM committee seats and command **`10%` Passive MN + up to `35%` Signer-Only LLMQ = `45%` of the `93%` net pool** (`35% * max(1, M) / 25` linear ramp when `M < 25`), plus the `3%` PoS Coordinator share on PoS blocks.
> - **Zero Per-Block UTXO Bloat via `rewarddb` ([KTIP-0015](./KTIP-0015_Reward_Ledger.md)):** Active permanently from Block `1`, `rewarddb` accumulates `scriptPubKey` accruals off-`chainstate` and flushes cleanly at `4.20000000 KRISTA` (Period 0) or `2,880`-block inactivity, capped at `16` flushes/block.
> - **Permanent `BASE_NETWORK` Activation (`ALWAYS_ACTIVE = 0`, Block `1+`):** Preserving the consolidated 3-epoch `Consensus::UpgradeIndex` (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY` in [src/consensus/params.h](../../src/consensus/params.h)), KTIP-0013 Rev 3 initially activated from Block `1` under **`BASE_NETWORK`** in `v2.4.0.0` (`PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`). As of **`v2.6.0.0` (`develop`)**, the active network baseline is `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012` (peers `< 71012` are rejected by `ActiveProtocol()`), `SHMN_OFFER_PROTO_VERSION = 71011`, and `SHMN_JOIN_PROTO_VERSION = 71013` (adding `shmnjoin`, `shmnocancel`, atomic disk persistence, and the 3-sub-tab Qt6 marketplace). Genesis hash (`0x00000d7b4d97465272fa0873f3dd993ff58078430b1a2e944474c5c18565b86a`), `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` remain strictly preserved.

---

## Motivation & Problem Statement

Under existing **KTDIP3 (`v2`, [KTIP-0014](./KTIP-0014_Deterministic_Masternodes.md))** rules in [src/evo/deterministicmns.cpp](../../src/evo/deterministicmns.cpp) and [src/masternode-payments.cpp](../../src/masternode-payments.cpp), deterministic Masternodes impose two single-owner structural constraints:

1. **Single-Key `P2PKH` Collateral & ECDSA Auth:** The `4,200 KRISTA` collateral outpoint must match `GetScriptForDestination(pubKeyOwner.GetID())` (`P2PKH`), and `CProRegTx` / `CProUpRegTx` v2 validate only a single compressed `CPubKey::VerifyStrictDER` signature.
2. **Single `scriptPayout` Destination:** After optional operator deduction (`nOperatorReward`), `100%` of the Masternode owner share across Passive MN (`10%`), Signer-Only LLMQ (`up to 35%`), and PoS Coordinator (`3%`) routes to one `scriptPayout`. Multi-party pools must trust a central custodian with the `4,200 KRISTA` private key or trust one partner to manually distribute rewards.

Earlier Rev 2 separated **Stage A** (Consortium `M-of-N` via `OP_CHECKSIGADD`) from **Stage B** (Anonymous Trustless Pools) because the codebase lacked `OP_CHECKTEMPLATEVERIFY` and `libsecp256k1` `MuSig2`. Stage A alone leaves a fundamental dilemma:
- **Spendable `M-of-N` (`M < N`):** `M` colluding participants can spend the Tapscript directly and steal `100%` of the `4,200 KRISTA` principal or redirect rewards via `CProUpRegTx`.
- **Pure `N-of-N` without Covenant Fallback:** Any single lost key or uncooperative minority permanently holds `4,200 KRISTA` hostage.

**KTIP-0013 Rev 3** eliminates this dilemma completely by bundling **`OP_CTV` (BIP-119)**, **`MuSig2` (BIP-327)**, **dual-mode `CProRegTx`/`CProUpRegTx` v3**, **immutable `vPayees`**, **BIP-371/373 PSBT**, and **KTIP-0015 `rewarddb`** into one cohesive specification.

---

## Specification — Part 1: Consensus Script Primitive `OP_CHECKTEMPLATEVERIFY` (BIP-119)

### 1.1 Opcode & Verification Flag Assignment

| Component | Target File | Exact Definition |
|---|---|---|
| **Opcode** | [src/script/script.h](../../src/script/script.h), [src/script/script.cpp](../../src/script/script.cpp) | Redefine `OP_NOP4 = 0xb3` as `OP_CHECKTEMPLATEVERIFY = 0xb3` (`OP_NOP4 = OP_CHECKTEMPLATEVERIFY`, printed `"OP_CHECKTEMPLATEVERIFY"`). |
| **Script Flag** | [src/script/interpreter.h](../../src/script/interpreter.h) | Add `SCRIPT_VERIFY_CHECKTEMPLATEVERIFY = (1U << 22)`. |
| **Mandatory Flags** | [src/script/standard.h](../../src/script/standard.h) | Include `SCRIPT_VERIFY_CHECKTEMPLATEVERIFY` in `MANDATORY_SCRIPT_VERIFY_FLAGS`. |
| **Standard Flags** | [src/policy/policy.h](../../src/policy/policy.h) | Include `SCRIPT_VERIFY_CHECKTEMPLATEVERIFY` in `STANDARD_SCRIPT_VERIFY_FLAGS`. |
| **Block Validation Flags** | [src/main.cpp](../../src/main.cpp) | Include `SCRIPT_VERIFY_CHECKTEMPLATEVERIFY` in `GetBlockScriptFlags()` for all blocks (`nHeight >= 1` / `BASE_NETWORK`). |
| **Script Error** | [src/script/script_error.h](../../src/script/script_error.h), `.cpp` | Add `SCRIPT_ERR_TEMPLATE_MISMATCH` (`"Template hash mismatch for OP_CHECKTEMPLATEVERIFY"`). |

### 1.2 BIP-119 Execution Semantics

When executing `OP_CHECKTEMPLATEVERIFY` (active across `SIGVERSION_TAPSCRIPT` leaf version `0xc0`, `SIGVERSION_WITNESS_V0`, and `SIGVERSION_BASE`):

1. If `!(flags & SCRIPT_VERIFY_CHECKTEMPLATEVERIFY)`:
   - If `flags & SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS`, fail with `SCRIPT_ERR_DISCOURAGE_UPGRADABLE_NOPS`.
   - Otherwise, execute as `OP_NOP`.
2. Require `stack.size() >= 1`; otherwise fail with `SCRIPT_ERR_INVALID_STACK_OPERATION`.
3. Inspect the top stack element `top = stacktop(-1)` **without popping it**:
   - **Forward-compatible upgrade hook:** If `top.size() != 32`, treat as an upgradable NOP (fail with `SCRIPT_ERR_DISCOURAGE_UPGRADABLE_NOPS` if that flag is set; otherwise succeed as `OP_NOP`).
   - **32-byte template enforcement:** If `top.size() == 32`, compute `uint256 expected = DefaultCheckTemplateVerifyHash(*txTo, nIn)`. If `memcmp(top.data(), expected.begin(), 32) != 0`, fail immediately with `SCRIPT_ERR_TEMPLATE_MISMATCH`.
4. Leave `top` on the stack (`OP_DROP` follows in standard scripts).

### 1.3 `DefaultCheckTemplateVerifyHash(tx, nIn)` Preimage

Using a single `CSHA256` hash (`CHashWriter` equivalent without double-SHA256) matching BIP-119:

1. `int32_t nVersion` (4-byte little-endian)
2. `uint32_t nLockTime` (4-byte little-endian)
3. **Conditional `scriptSigs` hash** (`32` bytes): Included **if and only if** any `txin` in `tx.vin` has `!txin.scriptSig.empty()` — `SHA256` over compact-size-prefixed `scriptSig` of every input in order. (Omitted completely for pure SegWit/Taproot spending transactions where all `scriptSig` vectors are empty.)
4. `uint32_t vin.size()` (4-byte little-endian)
5. `SHA256` over all `txin.nSequence` values (`uint32_t` little-endian each, `32` bytes)
6. `uint32_t vout.size()` (4-byte little-endian)
7. `SHA256` over all serialized `CTxOut` entries in `tx.vout` (`32` bytes)
8. `uint32_t nIn` (4-byte little-endian index of the input being evaluated)

> [!TIP]
> **Ecosystem Synergy (`KTIP-0008` MESCAL):** Because `OP_CHECKTEMPLATEVERIFY` activates globally under `BASE_NETWORK`, it also enables stateless covenant vaults, congestion-control batching, and programmable multi-stage escrows inside `KTIP-0008` MESCAL Taproot contracts (`MescalCompileTarget::TAPSCRIPT` and `LEGACY`).

---

## Specification — Part 2: Cryptographic Dependency Upgrade (`libsecp256k1` `0.7.0+` & BIP-327 `MuSig2`)

1. **Vendored `src/secp256k1` Upgrade:** Upgrade `src/secp256k1` from `0.4.0` to audited upstream **`0.7.0+`** and configure the build (`configure.ac` / `Makefile.am`) with **`--enable-module-musig`** alongside existing `ecdh`, `ellswift`, `extrakeys`, `recovery`, and `schnorrsig`. Never implement custom elliptic-curve or nonce arithmetic outside `libsecp256k1`.
2. **C++ Wrapper (`src/crypto/musig2.h/.cpp`):** Expose a clean, memory-safe wrapper around `secp256k1_musig_*`:
   - `musig2::KeyAgg(const std::vector<CPubKey>& pubkeys, ...)`: Sorts `33`-byte compressed participant pubkeys lexicographically (`KeySort`), executes `secp256k1_musig_pubkey_agg`, and returns the `32`-byte x-only aggregate key `P` plus opaque `secp256k1_musig_keyagg_cache`.
   - `musig2::ApplyTapTweak(keyagg_cache, merkle_root, ...)`: Applies BIP-341 TapTweak (`secp256k1_musig_pubkey_xonly_tweak_add`) to bind the internal key `P` to the Tapscript Merkle root `m` and produce tweaked output key `Q`.
   - `musig2::NonceGen(...)`: Generates `(secnonce, pubnonce)` using `256`-bit OS CSPRNG entropy (`GetStrongRandBytes`), `session_id32`, participant `pubkey`, `agg_pk`, and optional `msg32`/`extra_input32`.
   - `musig2::NonceAgg(...)`, `musig2::SessionInit(...)`, `musig2::PartialSign(...)`, `musig2::PartialSigVerify(...)`, `musig2::PartialSigAgg(...)`.
3. **Nonce Safety Invariant (Critical):**
   - `secnonce` **MUST NEVER** be serialized to disk, reused across sessions, or copied out of memory.
   - `musig2::PartialSign(...)` **MUST** invoke `secp256k1_musig_partial_sign` (which zeros `secnonce` inside `libsecp256k1`) and immediately scrub caller buffers with `memory_cleanse()`, preventing partial signing from ever running twice with the same nonce (`secnonce` reuse leaks the private key).
4. **Strict Separation from Consensus:** `MuSig2` operates exclusively in wallet/RPC/PSBT off-chain signing flows. On-chain consensus (`VerifySchnorr` and `CheckProTx`) sees only standard `64`-byte BIP-340 Schnorr signatures against `Q`.

---

## Specification — Part 3: Canonical Shared Masternode Taproot Vault Topology

A Shared Masternode locks `4,200 KRISTA` (`CMasternode::GetMasternodeNodeCollateral(nHeight)`) to a `WitnessV1Taproot` output `OP_1 <32B Q>` where `N` satisfies `1 <= N <= 5`, every co-owner share satisfies `nShareBps >= 2,000`, and $\sum \text{nShareBps}_i = 10{,}000$. Co-owners are sorted deterministically by `32`-byte x-only pubkey (`pk_1 < pk_2 < ... < pk_N`; duplicates forbidden).

### 3.1 Taproot Structure by Vault Mode

| Component | Mode A: Trustless Stage B Vault *(Default / Recommended)* | Mode B: Consortium `M-of-N` Vault *(Optional)* |
|---|---|---|
| **Internal Key `P`** | `MuSig2_KeyAgg(pk_1..pk_N)` (cooperative `N-of-N` instant spend & `64B` `ProTx` auth) | BIP-341 NUMS point `H` (`0x50929b74c1a04954b78b4b6035e97a5e078a5a0f28ec96d547bfee9ace803ac0` — unspendable key-path) |
| **Leaf 0 (`0xc0`)** | **Unilateral `OP_CTV` + `CSV` Refund Covenant** (1-of-`N` triggered after `csvLock`, outputs strictly locked to proportional co-owner refunds) | **Unilateral `OP_CTV` + `CSV` Refund Covenant** *(recommended)* or omitted |
| **Leaf 1 (`0xc0`)** | **Non-Spendable `KTPROTX` Admin Leaf** (`M`-of-`N`, `M <= N`; valid for `ProUpReg`, `M == N` required for `ProReg`, provably **unspendable** on-chain) | **Spendable `OP_CHECKSIGADD` Leaf** (`M`-of-`N`; allows `M`-of-`N` both for `ProTx` admin and direct UTXO spend) |
| **Custody Guarantee** | **Zero Principal Custody:** `M < N` can NEVER steal the `4,200 KRISTA` collateral; any single owner can exit proportionally after `csvLock`. | **Trusted Majority:** `M`-of-`N` holds joint spending authority; wallet UIs must label clearly as Consortium Pool. |

### 3.2 Leaf 0 (`0xc0`): Unilateral Trustless `OP_CTV` + `CSV` Refund Covenant

```text
<csvLock> OP_CHECKSEQUENCEVERIFY OP_DROP
<H_ctv_refund> OP_CHECKTEMPLATEVERIFY OP_DROP
<pk_1> OP_CHECKSIG [<pk_2> OP_CHECKSIGADD ... <pk_N> OP_CHECKSIGADD] OP_1 OP_GREATERTHANOREQUAL
```
*(For `N = 1`, simplifies to `<csvLock> OP_CHECKSEQUENCEVERIFY OP_DROP <H_ctv_refund> OP_CHECKTEMPLATEVERIFY OP_DROP <pk_1> OP_CHECKSIG`.)*

#### BIP-68 30-Second Block-Time Encoding (Critical Precision)
KristaTech operates with `nTargetSpacing = 30` seconds (`2,880` blocks/day), whereas BIP-68 block-based relative locktime is a 16-bit counter (`0..65,535` blocks $\approx 22.75$ days max). Vault builders therefore select from two BIP-68-compliant encodings:

| Lock Mode | BIP-68 `nSequence` Value | Duration on KristaTech (`30s` blocks) | Notes |
|---|---|---|---|
| **Block-based (Default 15 days)** | `43,200` (`0x0000A8C0`) | **`43,200` blocks = `15.00` days** | Recommended default; bit `22` is `0` (block-height granularity). |
| **Block-based (21 days)** | `60,480` (`0x0000EC40`) | **`60,480` blocks = `21.00` days** | Near 16-bit block limit (`65,535` blocks). |
| **Time-based (30 days)** | **`0x004013C7`** (`(1 << 22) \| 5063`) | **`5,063 × 512s = 2,592,256s ≈ 30.00` days** | Uses BIP-68 time flag (`0x00400000`); enforced against Median-Time-Past (`MTP`). |

#### Deterministic Refund Transaction Template & CPFP Fee Design
`H_ctv_refund` is computed by `DefaultCheckTemplateVerifyHash(refundTx, 0)` over:
- `nVersion = 2` (mandatory for BIP-68 `CSV`), `nLockTime = 0`
- `vin.size() = 1`, `nIn = 0`, `vin[0].nSequence = csvLock` (all `scriptSig` empty)
- `vout.size() = N`, constructed in `vPayees` order (`i = 0..N-1`) from net principal `P_net = 4,200 * COIN - refundFeeSat` (where `DEFAULT_CTV_REFUND_FEE = 100,000` sat = `0.001 KRISTA`, configurable per vault up to `10,000,000` sat = `0.1 KRISTA`):

$$A_i = \left\lfloor \frac{\text{unsigned \_\_int128}(P_{\text{net}}) \times \text{nShareBps}_i}{10{,}000} \right\rfloor, \qquad A_0 \mathrel{+}= P_{\text{net}} - \sum_{i=0}^{N-1} A_i$$

- Every output `vout[i]` pays `(A_i, refundScriptPubKey_i)` where `A_i >= 839.999 KRISTA`.
- **Zero Anchor/Fee-Pinning Risk:** Because every output is `>= 839.999 KRISTA` to a co-owner's spendable key, **any single co-owner** can unilaterally broadcast `refundTx` after `csvLock` and attach a **CPFP** child transaction spending their own `840+ KRISTA` output if the network fee rate ever exceeds the baked-in `refundFeeSat`—requiring zero ephemeral anchor outputs and preventing fee-pinning griefing.
- **Why `OP_1 OP_GREATERTHANOREQUAL` at the End?** Without a co-owner signature check, an uninvolved third party could pay a miner to forcibly dissolve an active Masternode the moment `csvLock` expires (`PoSe`/uptime griefing). Requiring at least `1`-of-`N` valid Schnorr signatures restricts `OP_CTV` execution strictly to co-owners while preserving **100% unilateral exit** for any single partner.

### 3.3 Leaf 1 (`0xc0`): Non-Spendable `KTPROTX` Operational Admin Leaf

```text
OP_FALSE OP_IF
    <0x4b 0x54 0x50 0x52 0x4f 0x54 0x58>   // 7-byte "KTPROTX" tag
    <M>                                    // CScriptNum threshold (1 <= M <= N)
    <pk_1> <pk_2> ... <pk_N>               // N distinct 32-byte x-only co-owner pubkeys (1 <= N <= 5)
OP_ENDIF
OP_FALSE
```

- **Provably Unspendable on UTXO Spend:** Executing this leaf in `ExecuteWitnessScript` skips the `OP_FALSE OP_IF ... OP_ENDIF` block and leaves `OP_FALSE` (`0x00`) on the stack, causing **unconditional script failure** (`SCRIPT_ERR_EVAL_FALSE`) if anyone attempts to spend the `4,200 KRISTA` UTXO through Leaf 1.
- **No Soft-Fork Upgrade Trigger:** Uses standard `leaf_version = 0xc0` and contains no `OP_SUCCESSx`, `OP_NOP` upgradables, or unknown pubkey types.
- **Strict Registration vs. Rotation Split:**
  - When referenced by **`CProRegTx` v3**, consensus requires **`M == N`** (100% unanimous co-owner approval of initial `vPayees`, operator BLS key, and voting key—even without `MuSig2` interaction).
  - When referenced by **`CProUpRegTx` v3**, consensus permits **`1 <= M <= N`** (e.g., `3-of-5` majority rotation of an unresponsive VPS operator or voting key, without risking collateral theft or `vPayees` tampering).

### 3.4 Optional Consortium Leaf (`0xc0`): Spendable `OP_CHECKSIGADD` Leaf

For known-partner DAOs/consortia preferring direct `M-of-N` spendability (paired with NUMS internal key `P = H`), a standard BIP-342 Tapscript leaf is also recognized by `ProTx` validation:

```text
<pk_1> OP_CHECKSIG [<pk_2> OP_CHECKSIGADD ... <pk_N> OP_CHECKSIGADD] <M> (OP_NUMEQUAL | OP_GREATERTHANOREQUAL)
```
*(For `N = 1`, `<pk_1> OP_CHECKSIG` with `M = 1`.)*
Valid in both UTXO spends and `CProRegTx`/`CProUpRegTx` v3 (`1 <= M <= N <= 5`, distinct valid 32-byte x-only pubkeys). Because Leaf 0's `<csvLock> OP_CHECKSEQUENCEVERIFY` prefix is rejected by the `ProTx` Tapscript template parser, Leaf 0 can **never** be abused to authorize a `ProTx` transaction.

---

## Specification — Part 4: KTDIP3 `CProRegTx` v3 & `CProUpRegTx` v3 Wire Format & Consensus Rules

### 4.1 Consensus Constants (`src/evo/deterministicmns.h`)

| Constant | Value | Purpose |
|---|---|---|
| `MAX_SHARED_MN_PAYEES` | `5` | Maximum co-owner payout entries in `vPayees`. |
| `MIN_SHARED_MN_SHARE_BPS` | `2000` (`20.00%`) | Minimum share per co-owner (`>= 840 KRISTA` equivalent). |
| `SHARED_MN_TOTAL_BPS` | `10000` (`100.00%`) | Exact mandatory sum of `vPayees[i].nShareBps`. |
| `MAX_PROTX_PAYLOAD_SCRIPT_SIZE` | `2048` bytes | Raised from `640` in `IsProTxPayloadScript` to accommodate `vPayees` + Tapscript control block + up to `5` Schnorr sigs. |
| `MAX_PROTX_TAPSCRIPT_SIZE` | `520` bytes | Matches KristaTech Taproot leaf script cap (`compilemescaltotaproot`). |
| `MAX_PROTX_CONTROL_BLOCK_DEPTH` | `16` (`545` bytes max) | Bounds Merkle proof depth in `CProTxTapscriptAuth::controlBlock` (`33 + 32 * depth`). |
| `DEFAULT_CTV_REFUND_FEE` | `100,000` sat (`0.001 KRISTA`) | Default fee subtracted from `4,200 KRISTA` in pre-committed CTV refund template. |

### 4.2 Canonical `pubKeyOwner` Taproot Bridge (Zero Disruption to LLMQ / ADAM / PoS)

Across [src/evo/deterministicmns.h](../../src/evo/deterministicmns.h), [src/llmq.h](../../src/llmq.h), [src/adam/adam_puzzle.cpp](../../src/adam/adam_puzzle.cpp), and [src/masternode-payments.cpp](../../src/masternode-payments.cpp), every active Masternode is keyed by a `33`-byte compressed `CPubKey pubKeyOwner` (`mapOwnerToProTx`, `GetMNByOwner`, `CQuorumMember::pubKeyMasternode`, `GetModelDPassiveMasternodePayee`, and `VerifyAdamOrDip3Signature`).

KTIP-0013 preserves this invariant cleanly without altering `llmq::CQuorumMember` or `SelectAdamNodes`:

- **When collateral UTXO is `P2PKH` (`KT...`):**
  - `pubKeyOwner` MUST be a `33`-byte compressed `CPubKey` (`IsCompressed() && IsFullyValid()`).
  - `coin.out.scriptPubKey == GetScriptForDestination(pubKeyOwner.GetID())`.
- **When collateral UTXO is `WitnessV1Taproot` (`OP_1 <Q_32B>`):**
  - `CXOnlyPubKey Q(coin.out.scriptPubKey.begin() + 2, 32)` MUST satisfy `Q.IsFullyValid()`.
  - `CProRegTx::pubKeyOwner` MUST equal the **canonical even-Y `33`-byte compressed form `0x02 || Q_32B`** (checked via `pubKeyOwner.IsCompressed() && pubKeyOwner.IsFullyValid() && pubKeyOwner[0] == 0x02 && std::memcmp(pubKeyOwner.begin() + 1, Q.begin(), 32) == 0`).
  - Because Taproot output keys `Q` are unique per collateral (`HasCollateral` + `HasOwner` remain 1:1), `GetMNByOwner(pubKeyOwner)` resolves Taproot Masternodes identically across Passive MN selection, LLMQ quorum construction, `"KTLQ"` lag-1 verification, and PoS Coordinator reward routing.

### 4.3 Wire Structs & Serialization (`CProRegTx` v3 & `CProUpRegTx` v3)

```cpp
enum ProTxAuthMode : uint8_t {
    PROTX_AUTH_ECDSA_P2PKH     = 0, // Legacy/v2/v3 P2PKH collateral: vchSig = strict DER ECDSA
    PROTX_AUTH_TAPROOT_KEYPATH = 1, // Taproot key-path (single or MuSig2 Q): vchSig = 64B BIP340 Schnorr
    PROTX_AUTH_TAPROOT_SCRIPT  = 2, // Taproot script-path (KTPROTX or OP_CHECKSIGADD): tapscriptAuth
};

struct CMasternodePayeeShare {
    CScript scriptPubKey; // Canonical spendable P2PKH, P2SH, P2WPKH, P2WSH, or WitnessV1Taproot
    uint16_t nShareBps{0}; // 2000..10000; exact sum == 10000

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(*(CScriptBase*)(&scriptPubKey));
        READWRITE(nShareBps);
    }
};

struct CProTxTapscriptAuth {
    std::vector<unsigned char> leafScript;               // Raw BIP-342 leaf script (leaf version 0xc0)
    std::vector<unsigned char> controlBlock;             // 33 + 32*d bytes (d <= 16)
    std::vector<std::vector<unsigned char>> vchSigs;     // Positional N entries: 64B Schnorr or empty

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(leafScript);
        READWRITE(controlBlock);
        READWRITE(vchSigs);
    }
};
```

#### `CProRegTx` (`nVersion == 2` Preserved, `nVersion == 3` Added)
For `nVersion == 3`, `scriptPayout` is **not serialized** on the wire (replaced by `vPayees`):

```cpp
class CProRegTx {
public:
    // Existing v1/v2 fields:
    uint16_t nVersion{1}; // v2 single-owner / v3 shared at construction
    COutPoint collateralOutpoint;
    CService addr;
    CPubKey pubKeyOwner;
    CBLSPubKey blsPubKeyOperator;
    CBLSSignature blsPoP;
    CKeyID keyIDVoting;
    uint16_t nOperatorReward{0};
    CScript scriptPayout; // v1/v2 only; populated in memory for v3 from vPayees[0].scriptPubKey
    uint256 inputsHash;
    std::vector<unsigned char> vchSig; // ECDSA DER (v2 / v3-auth0) or 64B Schnorr (v3-auth1)

    // v3 Shared Masternode fields:
    uint8_t nAuthMode{PROTX_AUTH_ECDSA_P2PKH};
    std::vector<CMasternodePayeeShare> vPayees;
    CProTxTapscriptAuth tapscriptAuth;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(nVersion);
        READWRITE(collateralOutpoint);
        READWRITE(addr);
        READWRITE(pubKeyOwner);
        READWRITE(blsPubKeyOperator);
        if (nVersion >= 2) {
            READWRITE(blsPoP);
        }
        READWRITE(keyIDVoting);
        READWRITE(nOperatorReward);
        if (nVersion >= 3) {
            READWRITE(vPayees);
            READWRITE(inputsHash);
            READWRITE(nAuthMode);
            if (nAuthMode == PROTX_AUTH_TAPROOT_SCRIPT) {
                READWRITE(tapscriptAuth);
            } else {
                READWRITE(vchSig);
            }
        } else {
            READWRITE(*(CScriptBase*)(&scriptPayout));
            READWRITE(inputsHash);
            READWRITE(vchSig);
        }
    }
};
```

- **`CProRegTx::GetSignHash()`:**
  - `nVersion <= 2`: unchanged (`nVersion, collateralOutpoint, addr, pubKeyOwner, blsPubKeyOperator, [blsPoP], keyIDVoting, nOperatorReward, scriptPayout, inputsHash`).
  - `nVersion == 3`: `CHashWriter(SER_GETHASH, 0)` over `(nVersion, collateralOutpoint, addr, pubKeyOwner, blsPubKeyOperator, blsPoP, keyIDVoting, nOperatorReward, vPayees, inputsHash)` *(commits all co-owner payout scripts & shares, excluding mutable signature witnesses)*.

#### `CProUpRegTx` (`nVersion == 2` Preserved, `nVersion == 3` Added — Immutable `vPayees`)
For `nVersion == 3`, **`vPayees` and `scriptPayout` are strictly omitted** so owner payout allocations are **immutable** for the lifetime of the collateral outpoint:

```cpp
class CProUpRegTx {
public:
    uint16_t nVersion{1}; // v2 single-owner / v3 shared at construction
    uint256 proTxHash;
    CBLSPubKey blsPubKeyOperator;
    CBLSSignature blsPoP;
    CKeyID keyIDVoting;
    CScript scriptPayout; // v1/v2 only
    uint256 inputsHash;
    std::vector<unsigned char> vchSig;

    // v3 Shared Masternode fields:
    uint8_t nAuthMode{PROTX_AUTH_ECDSA_P2PKH};
    CProTxTapscriptAuth tapscriptAuth;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(nVersion);
        READWRITE(proTxHash);
        READWRITE(blsPubKeyOperator);
        if (nVersion >= 2) {
            READWRITE(blsPoP);
        }
        READWRITE(keyIDVoting);
        if (nVersion >= 3) {
            READWRITE(inputsHash);
            READWRITE(nAuthMode);
            if (nAuthMode == PROTX_AUTH_TAPROOT_SCRIPT) {
                READWRITE(tapscriptAuth);
            } else {
                READWRITE(vchSig);
            }
        } else {
            READWRITE(*(CScriptBase*)(&scriptPayout));
            READWRITE(inputsHash);
            READWRITE(vchSig);
        }
    }
};
```

- **`CProUpRegTx::GetSignHash()`:**
  - `nVersion <= 2`: unchanged.
  - `nVersion == 3`: `CHashWriter(SER_GETHASH, 0)` over `(nVersion, proTxHash, blsPubKeyOperator, blsPoP, keyIDVoting, inputsHash)`.

> [!IMPORTANT]
> **`vPayees` Immutability & Downgrade Prevention:**
> 1. Any `CProUpRegTx` with `nVersion == 2` targeting a Masternode whose on-chain state has `fTaprootCollateral == true` or `!vPayees.empty()` MUST be rejected with **`bad-proupreg-version`**, closing any attempt to overwrite `vPayees` via legacy `scriptPayout` downgrade.
> 2. Conversely, any `CProUpRegTx` with `nVersion == 3` targeting a legacy `v2` single-owner MN (`!fTaprootCollateral && vPayees.empty()`) MUST also be rejected with **`bad-proupreg-version`** (`v2` MNs continue using `CProUpRegTx` `nVersion == 2` so `scriptPayout` updates remain intact for legacy single owners).
> 3. `CProUpRegTx` v3 continues to clear `scriptOperatorPayout` (preserving `M-5` hardening) and enforces `nProUpRegCooldownBlocks` whenever `blsPubKeyOperator` changes.

### 4.4 `vPayees` Consensus Validation Rules (`CheckProRegTx` when `nVersion == 3`)

1. **Count Bound:** `1 <= ptxOut.vPayees.size() <= MAX_SHARED_MN_PAYEES (5)` (`bad-protx-payees-count`).
2. **Minimum Share & Exact Sum:** Every entry must satisfy `entry.nShareBps >= MIN_SHARED_MN_SHARE_BPS (2000)` (`bad-protx-payee-share`), and $\sum \text{nShareBps} == 10{,}000$ (`bad-protx-payee-sum`).
3. **Unique Scripts:** No duplicate `scriptPubKey` across `vPayees` (`bad-protx-dup-payee`).
4. **Canonical Spendable Scripts (`IsCanonicalSharedPayoutScript`):**
   - `Solver(script, type, vSolutions)` must succeed with `type` in `{TX_PUBKEYHASH, TX_SCRIPTHASH, TX_WITNESS_V0_KEYHASH, TX_WITNESS_V0_SCRIPTHASH, TX_WITNESS_V1_TAPROOT}` (`bad-protx-payee-script`).
   - Reject `TX_WITNESS_UNKNOWN`, `TX_NONSTANDARD`, `TX_NULL_DATA`, `TX_PUBKEY`, `TX_MULTISIG`, `TX_MESCAL_CONTRACT`, and `IsUnspendable()`.
   - Verify canonical round-trip `ExtractDestination(script, dest) && script == GetScriptForDestination(dest)` and reject any destination present in `Params().GetConsensus().mBurnAddresses`.
   - Allows co-owners to receive payouts directly into **`kt1p...` Taproot / MESCAL Taproot scripts**, P2WPKH/P2WSH (`kt1q...`), P2SH (`7...`), or P2PKH (`KT...`).

### 4.5 Dual-Mode Collateral Authorization & Tagged Hashes

For both `CProRegTx` v3 and `CProUpRegTx` v3, given collateral `coin.out.scriptPubKey` (in `CProRegTx`) or stored `pmn->state.fTaprootCollateral` + `pmn->state.pubKeyOwner` (in `CProUpRegTx`):

| `nAuthMode` | Allowed Collateral | Verification Procedure |
|---|---|---|
| `0` (`PROTX_AUTH_ECDSA_P2PKH`) | `!fTaprootCollateral` (`P2PKH` only) | `pubKeyOwner.VerifyStrictDER(ptx.GetSignHash(), ptx.vchSig)` (`bad-protx-sig` / `bad-proupreg-sig`). Reject `fTaprootCollateral` with `bad-protx-auth-mode`. |
| `1` (`PROTX_AUTH_TAPROOT_KEYPATH`) | `fTaprootCollateral` (`WitnessV1Taproot` only) | Require `vchSig.size() == 64`. Compute `msgHash = TaggedHash("KTProTxKeyPath", ptx.GetSignHash())` and verify `CXOnlyPubKey(pubKeyOwner.begin() + 1, 32).VerifySchnorr(msgHash, ptx.vchSig)`. |
| `2` (`PROTX_AUTH_TAPROOT_SCRIPT`) | `fTaprootCollateral` (`WitnessV1Taproot` only) | 1. Verify `leafScript.size() in [1, 520]`, `controlBlock.size() in [33, 545]` and `(controlBlock.size() - 33) % 32 == 0`, `(controlBlock[0] & 0xfe) == 0xc0`.<br>2. Compute `leaf_hash = ComputeTapLeafHash(0xc0, leafScript)`, `merkle_root = DeriveTaprootMerkleRoot(controlBlock, leaf_hash)`, and verify `Q.CheckTapTweak(CXOnlyPubKey(&controlBlock[1], 32), merkle_root, (controlBlock[0] & 1) != 0)` (`bad-protx-tapscript-tweak`).<br>3. Parse `leafScript` against **strictly one** canonical template (`bad-protx-tapscript-template`):<br>   - **Template A (`KTPROTX`):** `OP_FALSE OP_IF <"KTPROTX"> <M> <pk_1..pk_N> OP_ENDIF OP_FALSE` where `1 <= N <= 5`, distinct valid 32B `CXOnlyPubKey`s, and **`M == N` for `CProRegTx`** (or `1 <= M <= N` for `CProUpRegTx`).<br>   - **Template B (Consortium `OP_CHECKSIGADD`):** `<pk_1> OP_CHECKSIG [<pk_2> OP_CHECKSIGADD ... <pk_N> OP_CHECKSIGADD] <M> (OP_NUMEQUAL | OP_GREATERTHANOREQUAL)` with `1 <= N <= 5`, distinct valid 32B `CXOnlyPubKey`s, `1 <= M <= N` (`M == 1`, `N == 1` allows `<pk_1> OP_CHECKSIG`). Any leaf beginning with `OP_CHECKSEQUENCEVERIFY` or `OP_CHECKLOCKTIMEVERIFY` is rejected.<br>4. Compute `msgHash = TaggedHash("KTProTxTapscript", leaf_hash || ptx.GetSignHash())`.<br>5. Verify `vchSigs.size() == N`. For each `i in 0..N-1`: if `vchSigs[i]` is non-empty, require `vchSigs[i].size() == 64` and `pk_i.VerifySchnorr(msgHash, vchSigs[i])` (**strict NULLFAIL**: any non-empty invalid signature fails immediately with `bad-protx-tapscript-sig`), and increment `validSigs`.<br>6. Require `validSigs == M` (if `OP_NUMEQUAL`) or `validSigs >= M` (otherwise). |

- **Domain Separation Tags (`TaggedHash`):** `SHA256(SHA256(tag) || SHA256(tag) || data)` using BIP-340 tagged hash semantics:
  - `"KTProTxKeyPath"`: `GetSignHash()` (`32` bytes).
  - `"KTProTxTapscript"`: `leaf_hash (32B) || GetSignHash() (32B)` (`64` bytes).
  This cryptographically binds every Tapscript ProTx authorization to the exact Tapleaf hash and prevents cross-leaf, cross-protocol, or UTXO-transaction signature replay.

### 4.6 Summary of Consensus Rejection Reasons (`CheckProRegTx` / `CheckProUpRegTx`)

| Reject String | Trigger Condition |
|---|---|
| `bad-protx-version` | `nVersion` not in `{2, 3}` |
| `bad-protx-collateral-type` | `coin.out.scriptPubKey` is neither `P2PKH` nor `WitnessV1Taproot` (`nVersion == 3`), or `nVersion == 2` with non-`P2PKH` |
| `bad-protx-owner-key` | For Taproot collateral, `pubKeyOwner` is not `0x02 || Q_32B` or `!IsFullyValid()` |
| `bad-protx-payees-count` | `vPayees.empty()` or `vPayees.size() > 5` |
| `bad-protx-payee-share` | Any `nShareBps < 2000` or `> 10000` |
| `bad-protx-payee-sum` | Sum of `nShareBps != 10000` |
| `bad-protx-payee-script` | Non-canonical, unspendable, unknown witness, or burn address script in `vPayees` |
| `bad-protx-dup-payee` | Duplicate `scriptPubKey` in `vPayees` |
| `bad-protx-auth-mode` | Unknown `nAuthMode` or mismatch between `nAuthMode` and collateral type |
| `bad-protx-sig` | Invalid key-path Schnorr (64B) or ECDSA signature on `ProRegTx` |
| `bad-protx-tapscript-tweak` | Malformed control block, `leaf_version != 0xc0`, or `CheckTapTweak` failure |
| `bad-protx-tapscript-template` | `leafScript` is neither canonical `KTPROTX` (`M==N` on `ProReg`) nor canonical `OP_CHECKSIGADD` |
| `bad-protx-tapscript-sig` | `vchSigs.size() != N`, non-empty invalid signature (NULLFAIL), or valid sig count `< M` |
| `bad-proupreg-version` | `v2` `ProUpRegTx` on a v3/shared MN, or `v3` `ProUpRegTx` on a v2 single-owner MN |
| `bad-proupreg-sig` | Invalid signature or Tapscript authorization on `CProUpRegTx` |

### 4.7 Hot Operator Isolation Preserved (KTIP-0014 Rule 8)

Hot Masternode servers continue using **`activemasternode.conf`** (`Single-IP Multi-MN`) holding only the `blsPrivKey` operator key (`kristatech.conf` never contains `masternodeprivkey=`). The VPS operator performs LLMQ quorum signing, PoBLS coordination, `ProUpServTx`, and `ProUpRevTx`, with **zero spending authority** over the `4,200 KRISTA` Taproot UTXO and **zero ability** to modify `vPayees`.

---

## Specification — Part 5: `evodb` Persistence Schema (`CDeterministicMNState`, Snapshots & Diffs)

To preserve 100% disk compatibility with existing `evodb` snapshot (`'L'`) and diff (`'D'`) deserialization patterns ([src/evo/deterministicmns.h](../../src/evo/deterministicmns.h), [src/evo/deterministicmns.cpp](../../src/evo/deterministicmns.cpp)):

1. **In-Memory `CDeterministicMNState` Additions:**
   ```cpp
   bool fTaprootCollateral{false};
   std::vector<CMasternodePayeeShare> vPayees; // Empty for v1/v2; 1..5 entries for v3
   ```
   When applying `CProRegTx` v3 in `ApplySpecialTxToList`:
   - `mn.state.fTaprootCollateral` is set to `true` iff `nAuthMode != PROTX_AUTH_ECDSA_P2PKH`.
   - `mn.state.vPayees = ptx.vPayees`.
   - `mn.state.scriptPayout = ptx.vPayees[0].scriptPubKey` (preserving legacy UI/RPC non-empty assumptions).
   - `CProUpRegTx` v3 leaves `vPayees`, `fTaprootCollateral`, and `scriptPayout` strictly untouched while updating `blsPubKeyOperator`, `nOperatorKeyHeight`, `keyIDVoting`, `nRevocationReason`, and clearing `scriptOperatorPayout`.

2. **Wire/Disk Side-Map `mapSharedMeta` (Matching Existing `mapOpKeyHeights` Pattern):**
   ```cpp
   struct CDeterministicMNSharedMeta {
       uint8_t nCollateralType{0}; // 0 = P2PKH, 1 = WitnessV1Taproot
       std::vector<CMasternodePayeeShare> vPayees;

       ADD_SERIALIZE_METHODS;
       template <typename Stream, typename Operation>
       inline void SerializationOp(Stream& s, Operation ser_action) {
           READWRITE(nCollateralType);
           READWRITE(vPayees);
       }
   };
   ```
   - Serialize `std::map<uint256, CDeterministicMNSharedMeta> mapSharedMeta` as an optional trailing field right after `mapOpKeyHeights` in both `CDeterministicMNList` (`'L'`) and `CDeterministicMNListDiff` (`'D'`).
   - Legacy lists/diffs lacking trailing `mapSharedMeta` catch EOF cleanly during deserialization and default to `fTaprootCollateral = false` and `vPayees.clear()`.
   - Update `MNStatesEqual()`, `BuildListDiff()`, and `ApplyDiffToList()` so any MN with `fTaprootCollateral || !vPayees.empty()` populates `mapSharedMeta` consistently across diffs, snapshots, and `UndoBlock` reorgs.

---

## Specification — Part 6: `KTIP-0015` `rewarddb` & `KTIP-0016` `45 / 35 / 20` Settlement

### 6.1 Routing All Three Model D MN Reward Streams

Under `KTIP-0016`, active Masternodes receive rewards from three consensus streams inside `EvaluateBlockModelDSplits()` and `FillBlockPayee()` ([src/masternode-payments.cpp](../../src/masternode-payments.cpp)), all of which call **`AppendDip3OrDirectPayment()`**:
1. **Passive Masternode (`10%` of net `93%` pool)** $\rightarrow$ `CRewardBreakdown::nPassiveMn`
2. **Signer-Only LLMQ Quorum (up to `35%`, scaling as `35% * max(1, M) / 25` when `M < 25`)** $\rightarrow$ `CRewardBreakdown::nLlmq`
3. **PoS Signing Coordinator (`3%` of net `93%` pool on PoS blocks)** $\rightarrow$ `CRewardBreakdown::nCoordPos`

### 6.2 Deterministic `128`-Bit Owner & Co-Owner Split

Inside `AppendDip3OrDirectPayment(pDip3List, ownerKey, fallbackScript, nTotalAmt, vOut)`:
1. Look up `dmn = pDip3List->GetMNByOwner(ownerKey)` (which works seamlessly for Taproot MNs via canonical `0x02 || Q_32B`).
2. **Step 1 — Operator Commission:** If `dmn->state.nOperatorReward > 0 && !dmn->state.scriptOperatorPayout.empty()` (and `ExtractDestination` succeeds):
   $$R_{\text{op}} = \left\lfloor \frac{\text{unsigned \_\_int128}(R_{\text{total}}) \times dmn.\text{nOperatorReward}}{10{,}000} \right\rfloor, \qquad R_{\text{owner}} = R_{\text{total}} - R_{\text{op}}$$
   Emit `(dmn->state.scriptOperatorPayout, R_op)` if $R_{\text{op}} > 0$.
3. **Step 2 — Multi-Payee Co-Owner Split (`vPayees` non-empty):**
   - Initialize `CAmount nSumDistributed = 0` and preallocate `vPayeeAmts(vPayees.size(), 0)`.
   - For $i = 0 \dots k - 1$:
     $$R_i = \left\lfloor \frac{\text{unsigned \_\_int128}(R_{\text{owner}}) \times vPayees[i].\text{nShareBps}}{10{,}000} \right\rfloor, \qquad nSumDistributed \mathrel{+}= R_i$$
   - Fold exact integer remainder $R_{\text{rem}} = R_{\text{owner}} - nSumDistributed$ (`0 <= R_rem <= 4` satoshis) deterministically into **`vPayeeAmts[0]`**: `vPayeeAmts[0] += (R_owner - nSumDistributed)`.
   - Append `(vPayees[i].scriptPubKey, vPayeeAmts[i])` to `vOut` for every `i` where `vPayeeAmts[i] > 0`.
4. **Step 3 — Legacy Fallback (`vPayees.empty()`):** Unchanged (`(dmn->state.scriptPayout, R_owner)`).

### 6.3 Why `KTIP-0015` `rewarddb` Replaces Per-Credit Dust Folding

- **No Per-Block UTXO Bloat:** Each `(vPayees[i].scriptPubKey, R_i)` produced by `AppendDip3OrDirectPayment()` is accrued inside `ComputeBlockRewardLedgerAccounting()` (`CoalescePayments`) and stored off-`chainstate` in `rewarddb` (`CRewardLedgerManager`)—and attributed identically in non-consensus **`CRewardBreakdown`** (`nPassiveMn`, `nLlmq`, `nCoordPos`) for every co-owner's `scriptPubKey`.
- **No Per-Credit Dust Folding Needed:** Because Block-1 `rewarddb` accumulates sub-dust satoshi credits internally rather than creating block UTXOs on every reward event, small co-owner credits (`20%+` of an LLMQ share) accrue cleanly in `rewarddb` with exact integer precision until the account hits:
  - **Tier 0 Auto-Flush:** `GetRewardFlushThreshold(H)` (`4.20000000 KRISTA` Period 0; floor `0.01 KRISTA`), or
  - **Tier 1 Inactivity Auto-Flush:** `nRewardInactivityFlushBlocks` (`2,880` blocks Mainnet / `60` Testnet / `20` Regtest) whenever `nBalance >= nRewardMinInactivityFlush` (`10,000` sat), capped at `nRewardMaxFlushesPerBlock = 16` flushes/block, or
  - **Tier 2 Sub-Dust Prune:** `0 < nBalance < 10,000` sat inactive for `259,200` blocks (`90` days) prunes into `OP_RETURN <"KTBRN">`.
- **`L-1` Monetary Conservation Preserved:** Because $\sum R_i + R_{\text{op}} \equiv R_{\text{total}}$ to the exact satoshi, `nTotalDeferredCredits` matches `vExpected` payouts 1:1 with zero inflation, deflation leak, or reorg drift.

---

## Specification — Part 7: BIP-371 / BIP-373 PSBT Extensions, End-to-End Protocol & RPC/Qt Surface

### 7.1 PSBT Key Types (`src/psbt.h/.cpp`)

Alongside existing `PSBT_IN_TAP_KEY_SIG` (`0x13`), `PSBT_IN_TAP_INTERNAL_KEY` (`0x17`), and `PSBT_OUT_TAP_INTERNAL_KEY` (`0x05`), implement:

| PSBT Field | Key Type | Key Data | Value Data | Standard |
|---|---|---|---|---|
| `PSBT_IN_TAP_SCRIPT_SIG` | `0x14` | `<32B x-only pubkey> \|\| <32B tapleaf_hash>` | `64B` or `65B` Schnorr sig | BIP-371 |
| `PSBT_IN_TAP_LEAF_SCRIPT` | `0x15` | `<control_block>` | `<leaf_script> \|\| <leaf_version>` | BIP-371 |
| `PSBT_IN_TAP_BIP32_DERIVATION` | `0x16` | `<32B x-only pubkey>` | `<compact_size len(hashes)> <32B leaf_hashes...> <4B fp> <path...>` | BIP-371 |
| `PSBT_IN_TAP_MERKLE_ROOT` | `0x18` | *empty* | `32B` Taproot Merkle root | BIP-371 |
| `PSBT_OUT_TAP_TREE` | `0x06` | *empty* | Serialized BIP-371 TapTree | BIP-371 |
| `PSBT_OUT_TAP_BIP32_DERIVATION` | `0x07` | `<32B x-only pubkey>` | `<compact_size len(hashes)> <32B leaf_hashes...> <4B fp> <path...>` | BIP-371 |
| `PSBT_IN_MUSIG2_PARTICIPANT_PUBKEYS` | `0x1a` | `<33B agg_or_internal_pk>` | Concatenated `33B` compressed participant pubkeys | BIP-373 |
| `PSBT_IN_MUSIG2_PUB_NONCE` | `0x1b` | `<33B part_pk> \|\| <33B agg_pk> [\|\| <32B leaf_hash>]` | `66B` public nonce (`R1 \|\| R2`) | BIP-373 |
| `PSBT_IN_MUSIG2_PARTIAL_SIG` | `0x1c` | `<33B part_pk> \|\| <33B agg_pk> [\|\| <32B leaf_hash>]` | `32B` partial scalar `s` | BIP-373 |
| `PSBT_OUT_MUSIG2_PARTICIPANT_PUBKEYS` | `0x08` | `<33B agg_or_internal_pk>` | Concatenated `33B` compressed participant pubkeys | BIP-373 |

Unknown proprietary/future fields continue preserving round-trip compatibility through `PSBTInput::unknown` / `PSBTOutput::unknown`.

### 7.2 End-to-End Trustless Shared MN Lifecycle

1. **Key & Payout Commitment Exchange:** Each co-owner `i` (`1..N`) provides:
   - Compressed `33`-byte control pubkey `P_i` (`xonly(P_i)` sorted canonically to establish `pk_1..pk_N`),
   - Desired `nShareBps_i >= 2000`,
   - Payout `scriptPubKey_i` (for `rewarddb` earnings),
   - Principal `refundScriptPubKey_i` (defaults to `scriptPubKey_i`).
2. **Deterministic Vault Derivation & Independent Verification (`sharedmn create_vault` / `sharedmn verify_vault`):**
   - Every co-owner independently derives `P = MuSig2_KeyAgg(sorted P_i)`, `refundTx` (`4,200 KRISTA - refundFeeSat`), `H_ctv_refund`, Leaf 0 (`OP_CTV + CSV`), Leaf 1 (`KTPROTX`), `merkle_root`, and `kt1p...` Taproot address `Q`—**refusing to fund** unless their own `verify_vault` output matches `Q` bit-for-bit.
3. **Atomic Co-Funding via BIP-174/371 PSBT:**
   - Co-owners construct a single funding PSBT whose inputs sum to `4,200 KRISTA + fee` (e.g., `840 KRISTA` or `1,680 KRISTA` UTXOs from each partner) and whose exact output `0` sends `4,200.00000000 KRISTA` to `Q`.
   - Because each co-owner signs only when the PSBT contains all co-owner inputs and the exact verified `Q` output, partial signing never leaks principal; once `combinepsbt` + `finalizepsbt` completes, the funding transaction broadcasts and matures for `PROTX_MIN_COLLATERAL_CONFS = 15` blocks (`~7.5` minutes).
4. **Immutable Registration (`CProRegTx` v3):**
   - Operator runs `protx bls_generate` and shares `(opBlsPub, opBlsPoP)`.
   - Co-owners build `CProRegTx` v3 (`vPayees` sorted/ordered to match `refundTx`) and sign either:
     - **Cooperative Key-Path (`PROTX_AUTH_TAPROOT_KEYPATH`):** Single `MuSig2` session producing `64B` `vchSig`, or
     - **Non-Interactive `KTPROTX` Leaf (`PROTX_AUTH_TAPROOT_SCRIPT`, `M == N`):** Each co-owner signs `TaggedHash("KTProTxTapscript", leaf_hash || GetSignHash())` independently and combines `vchSigs`.
   - Note: Only the `protx` transaction fee payer needs a small UTXO input; the `4,200 KRISTA` Taproot UTXO remains **unspent and untouched**.
5. **Operator Rotation (`CProUpRegTx` v3):**
   - Signed via `MuSig2` key-path (`PROTX_AUTH_TAPROOT_KEYPATH`) OR via `M-of-N` signatures on the **unspendable** `KTPROTX` leaf (`PROTX_AUTH_TAPROOT_SCRIPT`) if `N - M` partners are unavailable. `vPayees` remains immutable.
6. **Exit / Dissolution:**
   - **Cooperative Instant Exit (Zero Wait):** Co-owners run `sharedmn build_coop_exit` $\rightarrow$ BIP-327 `MuSig2` Key-Path (`nonce_gen`, `partial_sign`, `aggregate`) $\rightarrow$ `sharedmn finalize_coop_exit` (`64B` witness total) to immediately return proportional shares without waiting for `csvLock`.
   - **Unilateral Trustless Exit (Hostile / Unresponsive Majority):** After `csvLock` elapses, **any single co-owner** invokes `sharedmn build_ctv_exit` (`nVersion = 2`, `vin[0].nSequence = csvLock`), signs with their own single Schnorr key on Leaf 0, broadcasts `refundTx` (optionally CPFP-boosting via their `840+ KRISTA` output), and recovers `100%` of their proportional principal minus `refundFeeSat * share`.

### 7.3 RPC, P2P Marketplace (`71011` / `71013`) & Qt6 Wallet Interface

The `sharedmn` RPC command (`src/rpc/sharedmn.cpp`) exposes **14 subcommands** (6 vault/ProTx/exit + 8 P2P marketplace), alongside `musig2` and `protx`:

| RPC Command | Arguments / Purpose |
|---|---|
| `sharedmn create_vault` | `<mode> <csv_lock> <admin_m> <participants_json> (<collateral_amount>) (<refund_fee_sat>)` $\rightarrow$ returns `taprootAddress`, `internalPubKey`, `outputPubKey`, `merkleRoot`, `ctvRefundHash`, `refundTxTemplateHex`, and Tapleaves + control blocks. |
| `sharedmn verify_vault` | `<mode> <csv_lock> <admin_m> <participants_json> <expected_taproot_address> (<collateral_amount>) (<refund_fee_sat>)` $\rightarrow$ independently verifies `Q` and checks caller's exact `payout` & share inside `H_ctv_refund`. |
| `sharedmn sign_protx_leaf` | `<sign_hash_hex> <leaf_script_hex> <control_block_hex> (<signer_pubkey_or_addr>) (<existing_sigs_json>)` $\rightarrow$ signs `TaggedHash("KTProTxTapscript", leaf_hash \|\| signHash)` with wallet key for positional insertion into `tapscriptAuth.vchSigs`. |
| `sharedmn build_ctv_exit` | `<col_txid> <col_vout> <csv_lock> [<admin_m>] <participants_json> (<refund_fee_sat>) (<sign_with_wallet=true>) (<collateral_amount>) (<mode>)` $\rightarrow$ reconstructs deterministic `refundTx` and produces ready-to-broadcast Leaf 0 witness. |
| `sharedmn build_coop_exit` | `<col_txid> <col_vout> <csv_lock> <admin_m> <participants_json> (<refund_fee_sat>) (<collateral_amount>)` $\rightarrow$ builds the unsigned instant N-of-N `MuSig2` key-path cooperative exit transaction and `keyPathMsgHash`. |
| `sharedmn finalize_coop_exit` | `<tx_hex> <signature64_hex>` $\rightarrow$ attaches and Schnorr-verifies the `64B` aggregated `MuSig2` signature on the cooperative exit transaction. |
| `sharedmn publishoffer` / `importoffer` / `listoffers` / `getoffer` | Signed `KTSMOFFER1:` open-offer discovery (`shmnoffer` / `MSG_SHMN_OFFER = 21`, `>= 71011`, plus paste / `.ktsm` import), anchored to a spendable `P2PKH`/`P2WPKH` proof-of-funds UTXO (`>= 15` confs, auto-evicted once spent or expired). `listoffers` includes `isMine`, `joinRequestCount`, `fundsAmountSat`/`fundsAmount`, and `slots[].amountSat`/`amount`. |
| `sharedmn canceloffer` | `<offer_id>` $\rightarrow$ signs and broadcasts a `shmnocancel` (`MSG_SHMN_OFFER_CANCEL = 23`, `>= 71013`) tombstone signed by the offer coordinator key, erasing the offer and dependent join requests. |
| `sharedmn joinrequest` | `<offer_id> <slot_index> <funds_txid> <funds_vout> <participant_pubkey> <payout_address> (<contact>)` $\rightarrow$ constructs, signs (`KTSMJOIN1:`), validates (`>= 15` confs P2PKH/P2WPKH UTXO >= slot amount), and relays a `shmnjoin` (`MSG_SHMN_JOIN = 22`, `>= 71013`) request. |
| `sharedmn listjoinrequests` | `(<offer_id>)` $\rightarrow$ lists active verified join requests (all or filtered by offer ID). |
| `sharedmn importjoinrequest` | `<join_package>` $\rightarrow$ validates and imports an out-of-band `KTSMJOIN1:` join request package into the local pool and relays if eligible. |
| `musig2 keyagg` / `nonce_gen` / `partial_sign` / `aggregate` | Low-level BIP-327 RPC suite supporting PSBT/ProTx/CoopExit key-path coordination (with non-persisted `secnonce` handles scrubbed upon single use). |
| `protx register_shared` | `<colHash> <colIdx> <ip:port> <ownerPubKeyOrTaproot> <opBlsPub> <voteAddr> <opRewardBps> <payees_json> <auth_json> (<opBlsPoP>)` $\rightarrow$ validates, serializes `CProRegTx` v3, and broadcasts. |
| `protx update_registrar_shared` | `<proTxHash> <opBlsPub> <voteAddr> <auth_json> (<opBlsPoP>)` $\rightarrow$ validates and broadcasts `CProUpRegTx` v3 (preserving immutable `vPayees`). |
| `protx info` / `protx list detailed` | Adds `"collateralType": "p2pkh" \| "taproot"`, `"shared": bool`, `"payees": [ { "address", "scriptPubKey", "shareBps", "sharePct" } ]`. |

#### P2P Marketplace Protocol, Disk Persistence & DoS Limits (`src/evo/sharedmnoffer.h`, `src/net_processing.cpp`)

| Message / Constant | Spec & Limits |
|---|---|
| **`shmnoffer`** (`MSG_SHMN_OFFER = 21`, `>= 71011`) | Prefix `KTSMOFFER1:`, domain `KRISTA_SHMN_OFFER_V1`. Max serialized `1,024 B`, lifetime `600..86,400s` (24h), clock skew `600s`, contact `64 B` ASCII, pool cap `256` offers, `OFFER_MIN_FUNDS_CONFS = 15`, `DEFAULT_OFFER_CSV_LOCK = 8,640` blocks (~3 days on 30s blocks), P2P replace interval `600s`. |
| **`shmnjoin`** (`MSG_SHMN_JOIN = 22`, `>= 71013`) | Prefix `KTSMJOIN1:`, domain `KRISTA_SHMN_JOIN_V1`. Max serialized `768 B`, payout address max `96 B`, max `16` joins per offer, global pool cap `512` joins, requires `>= 15` confs P2PKH/P2WPKH UTXO >= slot amount, P2P replace interval `60s`. |
| **`shmnocancel`** (`MSG_SHMN_OFFER_CANCEL = 23`, `>= 71013`) | Signing domain `KRISTA_SHMN_CANCEL_V1`. Max serialized `256 B`, pool cap `512` tombstones retained until `max(nCancelTime + 86,400, offer.nExpiresAt)`, erasing the target offer and all dependent join requests. |
| **Disk Persistence** | `<datadir>/sharedmn_offers.dat` (`KTSM` v1 binary, atomic temp-file rename; loaded in `AppInit2`, saved on mutation, tip-prune, and shutdown). Qt local session drafts persist under `<datadir>/sharedmn_sessions/`. |
| **P2P Rate Limits & DoS Scoring** | Per-peer 60s sliding window: `10` offers, `20` joins, `10` cancels (silent drop over cap). Malformed, oversized, invalid, or wrong-signer messages trigger `Misbehaving(peer, 20)`. Transient validation floods (`> 8` offers or `> 16` joins per 60s) trigger `Misbehaving(peer, 10)`. Skipped under `-blocksonly`; deferred during IBD. |

**Qt6 Desktop Wallet Updates (`v2.6.0.0`):**
- `IsKnownMasternodePayoutScript()` ([src/qt/transactionrecord.cpp](../../src/qt/transactionrecord.cpp)) iterates `dmn.state.vPayees` in addition to `scriptPayout`, tagging shared MN reward flushes as `TransactionRecord::MNReward` in every co-owner's Qt history and `StatsWidget` (with 30D Reward Analytics X-axis formatting fix).
- `getwalletaccruedrewards`, `getwalletinfo`, `DashboardWidget`, and `MNModel` ([src/qt/kristatech/mnmodel.cpp](../../src/qt/kristatech/mnmodel.cpp)) surface each co-owner's live accrued `rewarddb` share, Taproot collateral address, and local session CTV countdown.
- **Masternodes -> Shared (`Paylaşımlı`) Marketplace (`SharedMNOffersWidget`) & Wizard (`SharedMNWizardDialog`):**
  - Header toolbar: **`Paste Code`** (`Kod Yapıştır`, accepting `KTSMOFFER1:` / `KTSMJOIN1:`), **`Open .ktsm`** (`.ktsm Aç`), **`Refresh`** (`Yenile`), **`Open Wizard`** (`Sihirbazı Aç`), and **`+ Publish Offer`** (`+ Açık İlan Yayınla`, quick-publish modal defaulting to `8,640` blocks / 3 days). `MasterNodesWidget` footer provides **`+ Create / Join Shared MN`**.
  - **3 Sub-Tabs:**
    1. **`Open Offers`** (`Açık İlanlar`): Card-based marketplace with search, `Min Slots` (`Min Slot`), `Max Lock` (`Maks Kilit`), `Max Share` (`Maks Pay`), `Eligible Only` (`Sadece Bakiyeme Uygun`) balance-eligibility filter, **`Quick Join`** (`Tek Tıkla Katıl` -> broadcasts `shmnjoin` + creates local session), **`Open in Wizard`** (`Sihirbazda Aç`), **`Copy`** (`Kopyala`), and coordinator controls **`View Requests`** (`İstekleri Gör`) & **`Cancel Offer`** (`İlanı İptal Et`). Renders contact notes strictly as `Qt::PlainText` and shows lock-duration risk warnings when `csvLockDays > 7.0`.
    2. **`Active Shared MN`** (`Aktif Paylaşımlı MN`): On-chain KTDIP3 v3 Shared Masternodes with quick actions for `3-of-5` operator rotation, instant cooperative exit, and emergency CTV exit.
    3. **`Sessions & Requests`** (`Oturumlarım & İstekler`): Incoming Join Requests (with **`Accept & Add`** / `Kabul Et & Ekle`), My Outgoing Join Requests, and My Local Shared MN Sessions.
  - Guides co-owners through **Step 0** (identity + parameters + optional `publishoffer`), **Step 1** (`create_vault` + mandatory local `verify_vault` gate), **Step 2** (UTXO selection + `createpsbt`/`utxoupdatepsbt` + mandatory `decodepsbt` client-side safety audit gate before `walletprocesspsbt` + 15-conf tracker), **Step 3** (two-round `MuSig2` `protx register_shared` keeping wallet unlocked across Round 1 $\rightarrow$ Round 2 + `3-of-5` Tapscript rotation), and **Step 4** (`build_coop_exit`/`finalize_coop_exit` instant cooperative exit + CSV-locked `build_ctv_exit` emergency exit), exchanging serverless checksummed `KTSM1:` session packages via clipboard (`GUIUtil::setSensitiveClipboard`) or `.ktsm` files only. Full English translations reside in `src/qt/locale/kristatech_en.ts`.

---

## Security Threat Matrix, Governance Decentralization & Verification Plan

### Security Threat Matrix

| Attack Vector | Mitigation in KTIP-0013 Rev 3 |
|---|---|
| **Malicious / Compromised VPS Operator** | Hot node holds only `blsPrivKey` (`activemasternode.conf`, Rule 8). Zero spend authority over `kt1p...` collateral and zero `CProUpRegTx` authority over `vPayees`. |
| **Colluding `M-of-N` Majority Steals Principal** | **Impossible in Trustless Stage B Vault:** Key-path requires `N-of-N` (`MuSig2`), Leaf 1 (`KTPROTX`) ends in `OP_FALSE` (provably unspendable), and Leaf 0 enforces `H_ctv_refund` via `OP_CTV`. |
| **Colluding `M-of-N` Majority Hijacks Initial `vPayees` on `ProRegTx`** | Consensus requires **`M == N`** on `KTPROTX` leaf for `CProRegTx` v3 (or `N-of-N` `MuSig2` key-path), AND every co-owner inspects `Q` + `vPayees` before signing the atomic funding PSBT. |
| **Post-Registration Reward Diversion / v2 Downgrade** | **`vPayees` is immutable.** `CProUpRegTx` v3 omits `vPayees`/`scriptPayout`, and `CProUpRegTx` v2 is rejected (`bad-proupreg-version`) for v3 Masternodes. |
| **Minority Hostage / Key-Loss Deadlock** | After `csvLock` (`15`/`21`/`30` days), any single surviving co-owner unilaterally executes Leaf 0 (`OP_CTV` + `CSV` + `1-of-N`) and recovers proportional principal. |
| **Outsider Premature / Post-Timeout Dissolve Griefing** | Before `csvLock`: `OP_CSV` fails. After `csvLock`: Leaf 0 requires `1-of-N` co-owner Schnorr signature, blocking external griefers. |
| **MuSig2 Nonce Reuse (`secnonce` Attack)** | Strict single-use `secnonce` generated from CSPRNG, never serialized to disk, and zeroed inside `musig2::PartialSign` immediately via `memory_cleanse()`. |
| **Cross-Leaf / Cross-Protocol Signature Replay** | Separate BIP-340 tagged hashes (`"KTProTxKeyPath"` and `"KTProTxTapscript"` committing `leaf_hash || GetSignHash()`), plus distinct `SIGVERSION_TAPROOT`/`SIGVERSION_TAPSCRIPT` sighashes on UTXO spends. |
| **Fee Starvation / Pinning on Unilateral Exit** | Built-in `DEFAULT_CTV_REFUND_FEE` (`0.001 KRISTA`) plus `>= 839.999 KRISTA` spendable co-owner outputs allowing unilateral **CPFP** fee bumping by any co-owner. |
| **`chainstate` UTXO Bloat from `5`-Way Splits** | **KTIP-0015 `rewarddb`** accrues every co-owner share off-`chainstate` and flushes only at `>= 4.20 KRISTA` (Period 0) or `2,880`-block inactivity, capped at `16` flushes/block. |

### Governance Decentralization ("Lido Effect") & PoSe Continuity
- Shared Masternode wizards and PSBT coordinators MUST encourage co-owners to bind `keyIDVoting` to a rotating consortium/co-owner governance key rather than commercial VPS operators.
- Existing **KTDIP3 PoSe scoring** and `nPoseReviveCooldownBlocks` (`120` blocks Mainnet) apply transparently: operator downtime halts rewards until `ProUpServTx` revival (or `CProUpRegTx` v3 `M-of-N` operator replacement via `KTPROTX`) without endangering the `4,200 KRISTA` Taproot principal.

### Implementation Verification & Test Plan

| Suite / Scope | Required Verification Cases |
|---|---|
| `script_tests` / `ctv_tests` | `OP_CHECKTEMPLATEVERIFY` (`0xb3`) exact BIP-119 8-field preimage (with & without `scriptSigs`), `SCRIPT_ERR_TEMPLATE_MISMATCH`, upgradable non-32B hook with/without `SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS`, both Tapscript (`0xc0`) and SegWit v0/legacy paths, `OP_CTV + CSV + 1-of-N` spend before/at/after `43,200` blocks and `0x004013C7` (30-day MTP). |
| `musig2_tests` | Official **BIP-327 test vectors** (`KeyAgg`, TapTweak, `NonceAgg`, `PartialSign`, `PartialSigVerify`, `PartialSigAgg`), `secnonce` single-use zeroization guard, `N = 2..5` cooperative Taproot spend validation. |
| `psbt_tests` | Full BIP-371 (`0x14`, `0x15`, `0x16`, `0x18`, `0x06`, `0x07`) and BIP-373 (`0x1a`, `0x1b`, `0x1c`, `0x08`) serialization, `Merge`, `IsSane`, `finalizepsbt`, and unknown-field round-trips. |
| `dip3_tests` | `CProRegTx` v3 (`P2PKH` + `Taproot` key-path & `KTPROTX`/`OP_CHECKSIGADD` script-path), `KTPROTX` unspendability on UTXO spend, `M == N` enforcement on `ProReg` vs `M < N` allowed on `ProUpReg`, `vPayees` bounds/sum/duplicate/burn checks, `v2` downgrade rejection (`bad-proupreg-version`), `2048`-byte payload boundary, `evodb` `mapSharedMeta` snapshot/diff/reorg integrity. |
| `rewardledger_tests` | Multi-payee `128`-bit splitting across Passive MN (`10%`), LLMQ (`up to 35%`), and PoS Coordinator (`3%`) with operator bps, exact `<= 4`-satoshi remainder folding into `vPayees[0]`, `L-1` satoshi conservation, `CRewardBreakdown` per-co-owner attribution, and `VerifyDB`/reorg unwind. |
| Regtest End-to-End | Multi-wallet (`5` co-owners + `1` hot operator) flow: `sharedmn create_vault` $\rightarrow$ independent `verify_vault` $\rightarrow$ PSBT co-funding $\rightarrow$ `protx register_shared` $\rightarrow$ LLMQ signing & `rewarddb` flush to all `5` owners $\rightarrow$ `3-of-5` `protx update_registrar_shared` $\rightarrow$ both cooperative `MuSig2` exit and post-`CSV` unilateral `OP_CTV` exit + CPFP confirmation. |
| `sharedmn_offer_tests` / `DoS_tests` / Qt6 | P2P marketplace `KTSMOFFER1:`, `KTSMJOIN1:`, `shmnocancel` tombstones, atomic `sharedmn_offers.dat` persistence, `71011`/`71013` version gating & rate limits (`DoS_tests`), and `SharedMNSessionTests` (part of `v2.6.0.0` baseline: `76` Boost suites / `509` test cases, `2` Qt6 classes / `25` explicit `private Q_SLOTS` / `29` QTest checks, `21` LibFuzzer targets at `HEAD = bfe02fba2`). |

---

## Activation & Backward Compatibility

- **Activation:** Initially activated from **Block `1` (`BASE_NETWORK`, `ALWAYS_ACTIVE = 0`)** in `v2.4.0.0` (`PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`). Current active baseline (`v2.6.0.0` / `develop`) operates with `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012` (peers `< 71012` rejected by `ActiveProtocol()`), `SHMN_OFFER_PROTO_VERSION = 71011`, and `SHMN_JOIN_PROTO_VERSION = 71013`, keeping `Consensus::UpgradeIndex` consolidated at `3` entries (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`) and strictly preserving the existing genesis hash and `pszTimestamp`.
- **Backward Compatibility:** All single-owner **KTDIP3 v2** registrations (`P2PKH` collateral, `vPayees.empty()`, `CProUpRegTx` v2, `CProUpServTx`, `CProUpRevTx`) remain `100%` valid and supported alongside `v3` Shared Masternodes. Legacy `evodb` snapshots/diffs without `mapSharedMeta` deserialize cleanly with `fTaprootCollateral = false`.
