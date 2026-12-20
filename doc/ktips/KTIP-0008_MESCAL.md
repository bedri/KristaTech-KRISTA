```
KTIP: 0008
Title: MESCAL Declarative Smart Contracts & Taproot (P2TR / BIP-350 Bech32m) Integration
Author: KristaTech Core Developers
Status: Active
Type: Standard Track (Consensus / Script)
Created: 2026-07-10
```

> [!NOTE]
> **Updated by [KTIP-0015](./KTIP-0015_Reward_Ledger.md) & [KTIP-0016](./KTIP-0016_Role_Separation_Simplification.md) (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`):** Historical `UPGRADE_SEGWIT` and `UPGRADE_HARDENING_V4` flags referenced below were consolidated into **`BASE_NETWORK`** (`"Base"`, `ALWAYS_ACTIVE = 0`, permanent `nHeight >= 1` rules) within the 3-enum `Consensus::UpgradeIndex` (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`), keeping Native SegWit/Taproot (`BIP-141/143/144/173/341/350`), lexicographical `ComputeTapBranchHash`, `OP_CHECKSIGADD` / Tapscript sighash, Schnorr SigCache, `SCRIPT_VERIFY_NULLFAIL`, and `OP_CHECKTEMPLATEVERIFY` (`OP_CTV` / `0xb3` / `SCRIPT_VERIFY_CHECKTEMPLATEVERIFY` in `MANDATORY_SCRIPT_VERIFY_FLAGS`) permanently active from Block `1` (with bare `TX_MESCAL_CONTRACT` standardness capped at `MAX_STANDARD_BARE_MESCAL_SIZE = 1,650` bytes and `MAX_STANDARD_BARE_MESCAL_SIGOPS = 15`). Under `KTIP-0016`'s **3-tier role separation** (`45 / 35 / 20` at `UPGRADE_MODELD = 200`, with `M < 25` early-MN LLMQ ramp-in) and `KTIP-0015` `rewarddb` (`BASE_NETWORK`), `10 KRISTA` Funded `PoW-Lock` outputs are deprecated (`bad-txns-powlock-deprecated`): `pow-miner` / `MatchPoWLockRegistration` scripts (`<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP`) are now restricted exclusively to **`0 KRISTA` Free Entry** registrations (`5` seats in the `10`-seat ADAM committee; adaptive `15–19` bit `HashX11KVS` Mainnet, cap `150`), alongside `250 KRISTA` `coin-lock-miner` (`5` seats).

## Abstract
This proposal specifies **MESCAL (Minimalistically Envisioned Smart Contract Assembling Language)**, a **stateless UTXO spending policy language** (declarative JSON AST, Bitcoin Miniscript class) that compiles deterministically into loop-free stack-based `CScript` bytecode and **Native SegWit Taproot** (`OP_1 <32-byte Q_x>`, BIP-141/144/340/341/342 witness segregation with BIP-350 Bech32m output encoding, carrying key-path and script-path witnesses natively in `scriptWitness` / `txinwitness`) spending leaves. To eliminate global state corruption and unauthenticated storage vulnerabilities, legacy stateful opcodes (`OP_MLOAD`, `OP_MSTORE`, `OP_SLOAD`, `OP_SSTORE`, `OP_PUBLISH`, `OP_RUN`, `OP_UPDATE_STATUS`) are permanently disabled at the script interpreter layer (`SCRIPT_ERR_DISABLED_OPCODE`).

## Motivation
Traditional virtual-machine smart contract platforms introduce unbounded execution loops, re-entrancy vectors, complex gas metering, and mutable global storage trees that cannot be safely rolled back during chain reorganizations without heavy state snapshots.

MESCAL solves these problems through four architectural guarantees:
1. **Loop-Free Linear Termination ($O(k)$)**: MESCAL grammars disallow backward jumps and loops; the control flow graph is a strict Directed Acyclic Graph (DAG) whose worst-case execution cost is bounded linearly by the number of declared actions $k$.
2. **Gasless UTXO Determinism**: Contract state transitions are encoded directly into UTXO locking scripts (`P2SH` or `P2TR`) validated by standard transaction fees rather than runtime gas meters.
3. **Taproot Script-Path Privacy (`P2TR` / BIP-350 Bech32m)**: Compiling MESCAL contracts into Taproot script trees reveals only the executed branch (`leafScript` + 33-byte `controlBlock`) on-chain while keeping unused branches private.
4. **Hard Disabling of Legacy Stateful Opcodes (`SEC-10`)**: Legacy DECENOMY/SWMP opcodes that wrote directly to `pScriptDB` without authentication or reorg undo logs are permanently disabled.

## Specification

### 1. JSON Structure & Declarative Roles
A MESCAL contract document consists of four top-level keys: `basic`, `condition`, `contract`, and `active_contract`.

Supported `basic` roles compiled by `CMescal::Compile` (`CompileBasicBlock` in `src/script/mescal.cpp`):
* **`hash160`**: `<input> OP_HASH160` (raw data strictly capped at `MAX_SCRIPT_ELEMENT_SIZE = 520` bytes; or `OP_HASH160 <20-byte-hash> OP_EQUAL` when `"mode": "htlc-equal"`, or `OP_HASH160 <20-byte-hash> OP_EQUALVERIFY` when `"mode": "hash-equalverify"` for inline hash-lock Pattern 4b assertions)
* **`check-signature-verification`**: `<pubkey> OP_CHECKSIGVERIFY` (or `<pubkey> OP_CHECKSIG` when `"verify": false`)
* **`equalverify-checksig`**: `OP_DUP OP_HASH160 <pubkeyhash> OP_EQUALVERIFY OP_CHECKSIG`
* **`multi-signature`**: `<m> <pk_1>...<pk_n> <n> OP_CHECKMULTISIG` in default `"legacy"` target, or BIP-342 `<pk_1> OP_CHECKSIG <pk_2> OP_CHECKSIGADD ... <pk_n> OP_CHECKSIGADD <m> OP_NUMEQUAL` in `"target": "tapscript"` / `compilemescaltotaproot` mode (supporting both 32-byte x-only Schnorr and 33/65-byte ECDSA pubkeys)
* **`lock-time`**: `<locktime> OP_CHECKLOCKTIMEVERIFY OP_DROP` (strictly validated within unsigned 32-bit bounds `0..4294967295`)
* **`number`, `add`, `sub`, `bool-and`, `bool-or`, `num-equal`, `greater-than`, `drop`**: Stack arithmetic and boolean primitives (`<int64_t>`, `OP_ADD`, `OP_SUB`, `OP_BOOLAND`, `OP_BOOLOR`, `OP_NUMEQUAL`, `OP_GREATERTHAN`, `OP_DROP`).
* **`coin-lock-miner`**: `<minerPubKey(33B)> OP_DROP <lockHeight> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <pubKeyHash> OP_EQUALVERIFY OP_CHECKSIG` (requires a `33`-byte compressed `minerPubKey`; under `BASE_NETWORK` Height `1` [historical `UPGRADE_HARDENING_V4` consolidated], on-chain Coin-Lock registrations prepend `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP`)
* **`pow-miner`**: `<nonce(1..520B)> <powChallenge(32B)> <minerPubKey(33B)> OP_DROP OP_DROP OP_DROP <lockHeight> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <pubKeyHash> OP_EQUALVERIFY OP_CHECKSIG` (requires even-length `1..520`-byte hex `nonce`, `32`-byte `64`-char hex `powChallenge`, and `33`-byte compressed `minerPubKey`; under `BASE_NETWORK` Height `1`, on-chain Free Entry Zero-Coin registrations prepend `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` — note `10 KRISTA` Funded PoW-Lock is deprecated via `bad-txns-powlock-deprecated`)

Supported `condition` role:
* **`if-condition`**: Compiles `expressions` (including `stack-input` witness booleans, rejecting `OP_NOTIF` and duplicate `OP_ELSE` on decompilation) followed by `OP_IF <true_actions> OP_ELSE <false_actions> OP_ENDIF`.

**Compiler Safety Bounds (`src/script/mescal.cpp`)**: Input contracts are capped at `1,000,000` bytes of JSON (`1 MB`), `MAX_MESCAL_CONDITION_DEPTH = 32` nested conditions, and `2048` compiled execution steps.

---

### 2. Taproot (`P2TR`) Compilation & BIP-350 Bech32m Encoding
The `compilemescaltotaproot` RPC (`src/rpc/rawtransaction.cpp`, invoking `CMescal::Compile(..., MescalCompileTarget::TAPSCRIPT)`) compiles a single MESCAL JSON policy definition (enforcing compiled leaf length `1..520` bytes) together with a 32-byte x-only `internal_pubkey` $P$ into a **Native SegWit Taproot** (`TX_WITNESS_V1_TAPROOT`, `OP_1 <Q_x>`) output (whose key-path signature or script-path proof `[args..., leafScript, controlBlock]` is supplied exclusively in `scriptWitness` with empty `scriptSig` since `v2.1.0.0` / `71002`, historical `UPGRADE_SEGWIT = 1` consolidated into `BASE_NETWORK = 0`):

1. **Tagged Leaf Hash**:

   $$
   \text{leafHash} = \text{TaggedHash}_{\text{TapLeaf}}\left(0\text{xc0} \mathbin{\Vert} \text{CompactSize}(|\text{leafScript}|) \mathbin{\Vert} \text{leafScript}\right)
   $$

2. **Tweak & Output Key**:

   $$
   t = \text{TaggedHash}_{\text{TapTweak}}\left(P \mathbin{\Vert} \text{leafHash}\right)
   $$

   $$
   Q = P + t \cdot G
   $$

3. **Locking Script (`TX_WITNESS_V1_TAPROOT`)**:

   $$
   \text{scriptPubKey} = \text{OP}\underline{\hspace{0.4em}}\text{1}\hspace{0.3em}\langle 32\text{-byte } x(Q) \rangle
   $$

4. **BIP-350 Bech32m Address Encoding (`SEC-11`)**:
   Witness v1 addresses (`kt1p...` on Mainnet, `tk1p...` on Testnet, `ktrt1p...` on Regtest; similarly SegWit v0 uses Bech32 `kt1q...`, `tk1q...`, `ktrt1q...`) use the standard BIP-350 Bech32m polymod checksum constant **`0x2bc830a3`** (`src/bech32.cpp`).
5. **BIP-341 TapBranch, Tapscript ECDSA Sighash, Schnorr SigCache & `NULLFAIL` (Historical `UPGRADE_HARDENING_V4`, consolidated into `BASE_NETWORK = 0`)**:
   * **Lexicographical `ComputeTapBranchHash`**: Multi-leaf Taproot branch nodes sort child hashes via byte-wise `std::memcmp(left.begin(), right.begin(), 32) < 0` in accordance with BIP-341 (fixing pre-V4 little-endian `uint256::operator<`).
   * **`OP_CHECKSIGADD` & ECDSA inside `SIGVERSION_TAPSCRIPT`**: Inside `SIGVERSION_TAPSCRIPT`, `OP_CHECKMULTISIG` is disabled in favor of `OP_CHECKSIGADD` (automatically emitted by `CMescal::Compile(..., MescalCompileTarget::TAPSCRIPT)` and `compilemescaltotaproot`), and both 32-byte x-only Schnorr and 33/65-byte ECDSA public keys compute the canonical BIP-341 Tapscript sighash (`SignatureHashTaproot(..., SIGVERSION_TAPSCRIPT, ...)` committing `tapleaf_hash` and `codesep_pos`) without falling back to `SIGVERSION_BASE`.
   * **Schnorr SigCache & Base `SCRIPT_VERIFY_NULLFAIL`**: `CachingTransactionSignatureChecker::VerifySchnorrSignature` (`src/script/sigcache.cpp`) caches BIP-340 Schnorr signatures under domain tag `'S'` (delegated through `TapscriptSignatureChecker`), and `EvalScript` rejects failed non-empty signatures with `SCRIPT_ERR_SIG_NULLFAIL` both in `SIGVERSION_TAPSCRIPT` and whenever `SCRIPT_VERIFY_NULLFAIL` is active on base `OP_CHECKSIG` scripts.

---

### 3. Wallet Watch-Only Tracking & Coin-Selection Isolation (`SEC-13`)
In `IsMine` (`src/script/ismine.cpp`), `TX_WITNESS_V1_TAPROOT` and general `TX_MESCAL_CONTRACT` scripts registered in the local keystore (`HaveCScript`) return `ISMINE_WATCH_ONLY` rather than `ISMINE_SPENDABLE` (and `ExtractDestinations` in `src/script/standard.cpp` rejects `TX_MESCAL_CONTRACT` and legacy `TX_CONTRACT_*` scripts as non-spendable destinations). This ensures:
* The core wallet tracks balances and transaction history for MESCAL/Taproot contract outputs.
* Automatic UTXO coin selection (`AvailableCoins` / `SelectCoinsMinConf`) never accidentally selects custom contract outputs that the standard P2PKH/P2SH `SignStep` signer cannot satisfy without contract-specific witness arguments.

---

### 4. Permanent Disabling of Legacy Stateful Opcodes (`SEC-10`)
In `EvalScript` (`src/script/interpreter.cpp`), the opcodes `OP_MLOAD`, `OP_MSTORE`, `OP_SLOAD`, `OP_SSTORE`, `OP_PUBLISH`, `OP_RUN`, and `OP_UPDATE_STATUS` immediately fail script execution with `SCRIPT_ERR_DISABLED_OPCODE`. All `CScriptContract` helper methods in `src/script/script.cpp` return `false` without accessing `pScriptDB`.

## Backward Compatibility
* MESCAL contracts compile to standard `CScript` (`P2SH`, bare `TX_MESCAL_CONTRACT` within `1,650`-byte / `15`-sigop standardness caps, or Native SegWit `P2TR` with `P2TR` script-path proofs carried in `scriptWitness` and empty `scriptSig` since `71002` / historical `UPGRADE_SEGWIT = 1` consolidated into `BASE_NETWORK = 0`).
* Disabling legacy stateful SWMP opcodes (`SEC-10`) is a consensus-hardening measure; no valid KRISTA chain blocks use legacy stateful opcodes.

## Reference Implementation
* Compiler & Taproot synthesis: `src/script/mescal.h`, `src/script/mescal.cpp`, and `src/rpc/rawtransaction.cpp`.
* BIP-350 Bech32m encoding: `src/bech32.cpp`.
* Interpreter hardening, sigcache, & wallet isolation: `src/script/interpreter.cpp`, `src/script/sigcache.cpp`, `src/script/script.cpp`, `src/script/standard.cpp`, and `src/script/ismine.cpp`.
