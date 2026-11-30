# MESCAL: A Bounded, Stateless Declarative Smart Contract Language and Taproot Commitment Architecture for UTXO Blockchains

**Protocol Target:** KristaTech Core `v2.1.0.0` (`PROTOCOL_VERSION = 71002`, `UPGRADE_SEGWIT = 1`, KTIP-0008 `v1.0.0`)  
**Implementation Modules:** `src/script/mescal.h`, `src/script/mescal.cpp`, `src/script/interpreter.cpp`, `src/rpc/rawtransaction.cpp`, `src/script/sigcache.cpp`  
**Document Classification:** Formal Programming Languages & Cryptographic Systems Specification

---

**Abstract**

Expressive smart contract platforms commonly sacrifice static predictability for Turing completeness, exposing consensus nodes to reentrancy, unbounded state growth, gas-estimation failures, and complex static analysis barriers. Conversely, raw stack-based UTXO scripting languages achieve deterministic validation at the expense of brittle developer ergonomics and manual stack-frame engineering. We present **MESCAL** (*Minimalistically Envisioned Smart Contract Assembling Language*), the declarative **stateless UTXO spending policy language** and **Native SegWit Taproot** commitment layer (BIP-141/143/144/173 witness segregation with BIP-340/341/342 script & BIP-350 Bech32m output encoding, carrying key-path and script-path witnesses natively in `scriptWitness` with empty `scriptSig`) deployed in KristaTech `v2.1.0.0` (`PROTOCOL_VERSION = 71002`, specified in KTIP-0008). MESCAL adopts a human-auditable JSON abstract syntax tree (AST) compiled into strictly stateless, forward-branching Bitcoin-style opcodes (`CMescal::Compile`), paired with a prioritized pattern-matching decompiler (`CMescal::Decompile`) and native BIP-341/342/350 Taproot-MAST encapsulation (`compilemescaltotaproot`). Rather than relying solely on AST nesting depth—which remains vulnerable to exponential Directed Acyclic Graph (DAG) blowup via shared condition aliases—MESCAL enforces a global monotonic step budget (`nSteps <= 2048`) alongside a depth ceiling (`MAX_MESCAL_CONDITION_DEPTH = 32`), a `1 MB` JSON limit, a `520`-byte push cap, and a `10,000`-byte output script bound. Concurrently, KristaTech's consensus interpreter explicitly disables legacy stateful VM opcodes (`OP_MLOAD`, `OP_MSTORE`, `OP_SLOAD`, `OP_SSTORE`, `OP_PUBLISH`, `OP_RUN`, `OP_UPDATE_STATUS`) and unbounded arithmetic primitives (`OP_MUL`, `OP_DIV`, `OP_MOD`, `OP_LSHIFT`, `OP_RSHIFT`), while wallet custody isolation (`SEC-13`) restricts arbitrary MESCAL and Taproot outputs to `ISMINE_WATCH_ONLY` to preserve Proof-of-Stake (PoS) integrity. We formalize MESCAL's Extended BNF grammar and operational semantics across all `16` primitive roles and conditional combinators, prove six formal theorems establishing polynomial compilation bounds, partial round-trip invertibility, halting determinism, Taproot preimage binding, validation-weight soundness, and `SEC-13` custody separation, and illustrate four formally worked contract constructions spanning HTLC atomic swaps, mediated escrow, protocol-bound miner registration, and Taproot dead man's switches.

---

## 1. Introduction & Design Philosophy

Distributed ledgers face a fundamental design tension between *contractual expressiveness* and *consensus verifiability*. Account-based virtual machines (most prominently the Ethereum Virtual Machine, EVM [4]) expose global mutable storage, dynamic message calls, and Turing-complete loops metered at runtime via gas accounting. While enabling rich state machines, this paradigm renders formal pre-deployment verification undecidable in general and historically gave rise to entire vulnerability classes—reentrancy, storage-slot collisions, arithmetic overflows, and out-of-gas denial-of-service vectors [5].

Unspent Transaction Output (UTXO) blockchains, pioneered by Bitcoin [1], take an orthogonal stance: every transaction output encodes a stateless spending predicate whose satisfaction depends solely on the spending transaction context, locktime constraints, and witness data supplied at redemption time. Yet writing non-trivial covenants, multi-party escrows, time-locked recovery paths, or hash time-locked contracts (HTLCs) directly in raw stack opcodes remains error-prone, unreadable to auditors, and tightly coupled to low-level stack manipulation [2, 3].

**MESCAL** (*Minimalistically Envisioned Smart Contract Assembling Language*) resolves this trade-off in KristaTech (`v2.1.0.0`, `PROTOCOL_VERSION = 71002`, specified in KTIP-0008 [14]) under the *KISS* (*Keep It Simple, Stupid*) engineering principle. Instead of introducing mutable global state or stateful virtual machine extensions, MESCAL elevates structured predicate composition into a declarative JSON specification compiled deterministically to stateless KristaTech Script and, optionally, into privacy-preserving BIP-341 Taproot Merkle Abstract Syntax Trees (MAST) [8].

Specifically, this paper makes five technical contributions rooted directly in the `CMescal` compiler (`src/script/mescal.h`, `src/script/mescal.cpp`), consensus interpreter (`src/script/interpreter.cpp`), and wallet custody rules of KristaTech `v2.1.0.0`:

1. **Formal Language Definition:** We present the complete Extended Backus–Naur Form (EBNF) grammar and typing constraints for MESCAL's four-section declarative schema (`basic`, `condition`, `contract`, `active_contract`), covering all `16` primitive `basic` roles and nested `if-condition` branching.
2. **Bounded DAG-Safe Compilation & Structural Decompilation:** We formalize KristaTech's compiler (`Algorithm 1`) and structural pattern-matching decompiler (`Algorithm 2`), proving that coupling depth ceilings (`MAX_MESCAL_CONDITION_DEPTH = 32`) with a global monotonic step counter (`++nSteps <= 2048`) prevents exponential DAG-bomb compilation attacks (**Theorem 1**), and characterizing exact vs. normalized decompilation round-trips (**Theorem 2**).
3. **Stateless Execution & Deprecation of Stateful Opcodes:** We document how KristaTech deprecates legacy SWMP/DECENOMY stateful VM opcodes (`OP_MLOAD` through `OP_UPDATE_STATUS`) and unbounded arithmetic opcodes via `SCRIPT_ERR_DISABLED_OPCODE`, guaranteeing finite execution (**Theorem 3**).
4. **Taproot MAST Binding & Dual-Scheme Tapscript Validation:** We formalize `compilemescaltotaproot` (**Algorithm 3**), lexicographical `ComputeTapBranchHash` commitments (**Theorem 4**), and KristaTech's `SIGVERSION_TAPSCRIPT` validation rules supporting both `32`-byte BIP-340 Schnorr signatures and `33/65`-byte ECDSA signatures with domain-`'S'` SigCache isolation and linear validation-weight accounting (**Theorem 5**).
5. **Custody Separation & Protocol Bindings:** We analyze `SEC-13` wallet isolation (`ISMINE_WATCH_ONLY` for custom Native SegWit Taproot/MESCAL scripts vs. canonical `TX_CLTV_TIMELOCK` Proof-of-Stake staking, **Theorem 6**), protocol-level miner registration bindings (`coin-lock-miner`, `pow-miner`, and V4 `48B + 96B` BLS prefixes), dual-target `"legacy"`/`"tapscript"` (`OP_CHECKSIGADD`) compilation with round-trip decompilation, and four worked contract specifications.

---

## 2. Threat Model, Language Architecture, and Formal Grammar

### 2.1 Execution Model, Threat Model, and Stateless Guarantees

We consider a public Byzantine consensus network governed by partial synchrony where mutually untrusted participants author, broadcast, compile, decompile, and spend UTXO locking scripts verified by full nodes. An adversary $\mathcal{A}$ may attempt four classes of attacks against the scripting layer:

- **Compiler Denial-of-Service (DAG Bombs & Memory Exhaustion):** Submitting malformed, deeply nested, or combinatorially aliasing JSON definitions to RPC or UI compiler endpoints to induce stack overflow, exponential AST traversal time, or memory exhaustion.
- **Consensus Interpreter DoS (Quadratic/Exponential Verification):** Crafting scripts containing excessive signature checks, unrestrained loop structures, or oversized stack pushes to stall block validation.
- **Malleability & Preimage/Collision Equivocation:** Mutating witness encodings (`NULLFAIL` violations), substituting spending conditions in a Merkle tree, or exploiting cross-context signature replay.
- **Wallet Accounting & Stake Conflation (`SEC-13`):** Sending adversarial covenant outputs (Taproot or custom scripts whose spendability depends on unverified third-party preimages or conditions) to a victim validator wallet to inflate perceived spendable balance or trigger invalid PoS coinstake construction.

To eliminate entire classes of stateful vulnerabilities by construction, MESCAL enforces **pure UTXO statelessness**: script execution takes as input strictly the spending witness stack, the serialized script bytes, and immutable transaction/block-height metadata (`nLockTime`), producing only a Boolean acceptance verdict without persistent storage side effects.

### 2.2 Declarative Four-Block Schema

In KTIP-0008 and `doc/MESCAL.md`, a top-level MESCAL specification is a UTF-8 JSON object containing up to four structured dictionaries bounded globally by `jsonStr.size() <= 1,000,000` bytes:

1. **`basic`**: A dictionary mapping user-defined symbolic identifiers $\mathit{id} \in \Sigma^+$ to primitive action descriptors, each tagged with a mandatory `"role"` string from the closed vocabulary $\mathcal{R}_{\text{basic}}$ (`16` roles).
2. **`condition`**: A dictionary mapping named guard identifiers to conditional branch nodes (`"role": "if-condition"`), each specifying an ordered `"expressions"` array (Boolean predicates evaluated prior to `OP_IF`), a `"true"` action list executed when the top stack item is truthy, and an optional `"false"` action list emitted after `OP_ELSE`.
3. **`contract`**: A dictionary of named composite spending policies, where each entry maps a contract name to a sequential array of symbol references drawn from keys in `basic` or `condition`.
4. **`active_contract`**: A distinguished string selecting which entry of `contract` is compiled into the resulting `CScript` bytecode (for multi-policy specifications or UI management).

All referenced actions resolve statically at compile time via name lookup within the containing specification; MESCAL intentionally omits dynamic dispatch, runtime memory allocation, and user-defined loops.

### 2.3 Extended BNF Grammar

Let $\mathbb{Z}_{64}$ denote signed 64-bit integers (`int64_t`), $\mathbb{U}_{32} = [0, 4294967295]$ (`0xFFFFFFFF`) denote valid unsigned 32-bit locktimes, $\mathcal{H}_{k}$ denote an even-length lowercase/uppercase hexadecimal string representing exactly $k$ raw bytes, and $\mathcal{H}_{1..520}$ denote hexadecimal strings decoding to $1 \le |\text{bytes}| \le 520$. The concrete syntax accepted by MESCAL is captured by the EBNF grammar below:

```ebnf
MescalDoc     ::= "{" [ BasicSection "," ] [ CondSection "," ]
                      [ ContractSection "," ] [ ActiveSection ] "}"
BasicSection  ::= '"basic"' ":" "{" [ BasicBinding { "," BasicBinding } ] "}"
BasicBinding  ::= Ident ":" BasicObj
CondSection   ::= '"condition"' ":" "{" [ CondBinding { "," CondBinding } ] "}"
CondBinding   ::= Ident ":" CondObj
ContractSection ::= '"contract"' ":" "{" [ PolicyBind { "," PolicyBind } ] "}"
PolicyBind    ::= Ident ":" "[" ActionRef { "," ActionRef } "]"
ActiveSection ::= '"active_contract"' ":" Ident

ActionRef     ::= Ident | BasicObj | CondObj

CondObj       ::= "{" '"role"' ":" '"if-condition"' ","
                      '"expressions"' ":" "[" ExprItem { "," ExprItem } "]" ","
                      '"true"' ":" "[" [ ActionRef { "," ActionRef } ] "]"
                      [ "," '"false"' ":" "[" [ ActionRef { "," ActionRef } ] "]" ] "}"
                  (* Semantic constraint: at least one of "true" or "false" must be non-empty *)

ExprItem      ::= Ident | BasicObj
                  (* Contextual constraint: forbids pow-miner; allows stack-input;
                     restricts hash160 exclusively to "mode": "htlc-equal" *)

BasicObj      ::= Hash160Obj | CheckSigObj | EqualVerifySigObj | NumberObj
                | MultiSigObj | LockTimeObj | BinaryArithLogicObj | DropObj
                | CoinLockMinerObj | PowMinerObj | StackInputObj

Hash160Obj    ::= "{" '"role"' ":" '"hash160"' ","
                      ( '"data"' ":" String
                      | '"mode"' ":" ( '"htlc-equal"' | '"hash-equalverify"' ) ","
                        '"hash"' ":" Hex20 ) "}"
CheckSigObj   ::= "{" '"role"' ":" '"check-signature-verification"' ","
                      '"pubkey"' ":" ( Hex33 | Hex65 )
                      [ "," '"verify"' ":" Boolean ] "}"
EqualVerifySigObj ::= "{" '"role"' ":" '"equalverify-checksig"' ","
                          '"pubkeyhash"' ":" Hex20 "}"
NumberObj     ::= "{" '"role"' ":" '"number"' "," '"value"' ":" Int64 "}"
MultiSigObj   ::= "{" '"role"' ":" '"multi-signature"' ","
                      '"required"' ":" Integer ","
                      '"pubkeys"' ":" "[" ( Hex33 | Hex65 ) { "," ( Hex33 | Hex65 ) } "]" "}"
LockTimeObj   ::= "{" '"role"' ":" '"lock-time"' "," '"locktime"' ":" Uint32 "}"
BinaryArithLogicObj ::= "{" '"role"' ":" ( '"add"' | '"sub"' | '"bool-and"' | '"bool-or"'
                                         | '"num-equal"' | '"greater-than"' ) "}"
DropObj       ::= "{" '"role"' ":" '"drop"' "}"
CoinLockMinerObj ::= "{" '"role"' ":" '"coin-lock-miner"' ","
                         '"pubkey"' ":" Hex33 ","
                         '"locktime"' ":" Uint32 ","
                         '"pubkeyhash"' ":" Hex20 "}"
PowMinerObj   ::= "{" '"role"' ":" '"pow-miner"' ","
                      '"nonce"' ":" Hex1To520 ","
                      '"challenge"' ":" Hex32 ","
                      '"pubkey"' ":" Hex33 ","
                      '"locktime"' ":" Uint32 ","
                      '"pubkeyhash"' ":" Hex20 "}"
StackInputObj ::= "{" '"role"' ":" '"stack-input"' "}"
```

**Table 1.** *Architectural Comparison across Stateful VM Scripting, Raw Stack Scripting, and MESCAL.*

| Architectural Dimension | Account-Based Stateful VMs (e.g., EVM) | Raw Bitcoin-Style Stack Script | MESCAL (`v2.1.0.0` / KTIP-0008) |
| :--- | :--- | :--- | :--- |
| **State Paradigm** | Global persistent mutable storage (`SLOAD`/`SSTORE`) | Stateless UTXO spending predicate | Stateless UTXO spending predicate (stateful opcodes disabled) |
| **Control Flow** | Dynamic jumps, loops, cross-contract calls | Forward `OP_IF`/`OP_ELSE`/`OP_ENDIF` | Structured `if-condition` AST over forward `OP_IF`/`OP_ELSE`/`OP_ENDIF` |
| **Termination & Complexity** | Undecidable in general; runtime gas metering | Guaranteed halting ($O(\lvert\text{script}\rvert)$ ops) | Guaranteed halting + compile-time DAG bound (`nSteps <= 2048`) |
| **Static Auditability** | Low; dynamic call targets & storage aliasing | Moderate; raw opcodes obscure intent | High; named declarative roles + Taproot script-leaf isolation |
| **Decompilation / Inspection** | Heuristic bytecode disassembly | Direct opcode dump | Pattern-prioritized structural reconstruction (`CMescal::Decompile`) |
| **Privacy & Size Scaling** | Public execution trace and contract code | Full policy revealed in `scriptPubKey`/P2SH | Unexecuted branches hidden in BIP-341 Taproot MAST leaves |
| **Consensus Key / Stake Safety** | Arbitrary contract call risks wallet state | Dependent on manual `IsMine` heuristics | Explicit `SEC-13` `ISMINE_WATCH_ONLY` quarantine for custom scripts |

---

## 3. Compiler, Decompiler, and Operational Semantics

### 3.1 Opcode Primitive Mapping and Contextual Typing

The MESCAL compiler translates each `basic` role $\rho \in \mathcal{R}_{\text{basic}}$ deterministically into canonical stack operations while enforcing domain checks (byte widths, compressed vs. uncompressed public key sizes, 32-bit locktime bounds, and context flags `inConditionExpr`). Let $\langle x \rangle$ denote minimal pushdata encoding in `CScript`, $\mathbb{B}_{k}$ the set of $k$-byte sequences, and $\mathbb{Z}_n = [0, 2^{32}-1]$. Every primitive emits a self-contained opcode fragment whose stack transition and contextual legality are fixed as cataloged in Table 2.

**Table 2.** *Complete MESCAL Primitive-to-Opcode Semantics and Contextual Constraints (`src/script/mescal.cpp`).*

| # | Role Identifier | Required / Optional Fields | Emitted `CScript` Bytecode Sequence | Contextual & Domain Constraints |
| :-: | :--- | :--- | :--- | :--- |
| **1** | `hash160` | `"data"` (default) OR `"mode"` + `"hash"` | Default: `<data> OP_HASH160`<br>`htlc-equal`: `OP_HASH160 <h20> OP_EQUAL`<br>`hash-equalverify`: `OP_HASH160 <h20> OP_EQUALVERIFY` | `rawData.size() <= 520` B; `h20` $\in \mathbb{B}_{20}$; **inside `expressions`, ONLY `"mode": "htlc-equal"` is permitted** |
| **2** | `check-signature-verification` | `"pubkey"`, optional `"verify"` (bool, default `true`) | `verify=true`: `<pk> OP_CHECKSIGVERIFY`<br>`verify=false`: `<pk> OP_CHECKSIG` | `pk` $\in \mathbb{B}_{33} \cup \mathbb{B}_{65}$ (`legacy`), plus $\mathbb{B}_{32}$ x-only Schnorr under `"target": "tapscript"` |
| **3** | `equalverify-checksig` | `"pubkeyhash"` | `OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG` | `h20` $\in \mathbb{B}_{20}$; canonical P2PKH spending suffix |
| **4** | `number` | `"value"` | `<int64_t>` (`CScriptNum`) | Signed 64-bit integer pushed with minimal script encoding |
| **5** | `multi-signature` | `"m"` ($m$), `"n"` ($n$), `"Signatures"` ($[pk_1,\dots,pk_n]$) | `legacy`: `<m> <pk_1> ... <pk_n> <n> OP_CHECKMULTISIG`<br>`tapscript`: `<pk_1> OP_CHECKSIG [<pk_2> OP_CHECKSIGADD ...] <m> OP_NUMEQUAL` | $1 \le m \le n \le 20$; `legacy`: $\mathbb{B}_{33} \cup \mathbb{B}_{65}$; `tapscript` / `compilemescaltotaproot`: $\mathbb{B}_{32} \cup \mathbb{B}_{33} \cup \mathbb{B}_{65}$ |
| **6** | `lock-time` | `"locktime"` ($\tau$) | `<tau> OP_CHECKLOCKTIMEVERIFY OP_DROP` | $0 \le \tau \le 4294967295$ (`0xFFFFFFFF`); block height if $\tau < 500{,}000{,}000$, UNIX timestamp otherwise |
| **7** | `add` | None | `OP_ADD` | Pops two script numbers $a, b$; pushes $a + b$ |
| **8** | `sub` | None | `OP_SUB` | Pops two script numbers $a, b$; pushes $a - b$ |
| **9** | `bool-and` | None | `OP_BOOLAND` | Pops $a, b$; pushes `1` iff $a \ne 0 \land b \ne 0$, else `0` |
| **10** | `bool-or` | None | `OP_BOOLOR` | Pops $a, b$; pushes `1` iff $a \ne 0 \lor b \ne 0$, else `0` |
| **11** | `num-equal` | None | `OP_NUMEQUAL` | Pops $a, b$; pushes `1` iff $a = b$, else `0` |
| **12** | `greater-than` | None | `OP_GREATERTHAN` | Pops $a, b$; pushes `1` iff $a > b$, else `0` |
| **13** | `drop` | None | `OP_DROP` | Discards top stack item |
| **14** | `coin-lock-miner` | `"pubkey"`, `"locktime"`, `"pubkeyhash"` | `<pk> OP_DROP <tau> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG` | `pk` $\in \mathbb{B}_{33}$ (strictly compressed); $\tau \in \mathbb{U}_{32}$; `h20` $\in \mathbb{B}_{20}$; V4 registration prepends `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` on-chain |
| **15** | `pow-miner` | `"nonce"`, `"challenge"`, `"pubkey"`, `"locktime"`, `"pubkeyhash"` | `<nonce> <challenge> <pk> OP_DROP OP_DROP OP_DROP <tau> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG` | `nonce` even hex $1..520$ B; `challenge` $\in \mathbb{B}_{32}$; `pk` $\in \mathbb{B}_{33}$; **forbidden inside `if-condition` `expressions`**; V4 prepends `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` on-chain |
| **16** | `stack-input` | None | *(No opcode emitted)* | **Permitted ONLY when `inConditionExpr == true`**; declares consumption of a witness-supplied Boolean before `OP_IF` |
| **17** | `if-condition` (`condition`) | `"expressions"`, `"true"`, optional `"false"` | `<expr_1> [<expr_2> OP_BOOLAND ...] OP_IF <true> [OP_ELSE <false>] OP_ENDIF` | Non-empty `"expressions"`; at least one non-empty branch (`"true"` or `"false"`); depth $\le 32$ |

Notice the crucial role of contextual typing (`inConditionExpr`):
- `stack-input` emits zero bytes (`NOP` marker in the AST) because the conditional discriminant already resides on top of the witness execution stack before `OP_IF`. Allowing `stack-input` outside `expressions` would make unguarded dead expressions indistinguishable from meaningful branches, so `CMescal::Compile` rejects it elsewhere.
- Conversely, inside `expressions`, a naked `<data> OP_HASH160` produces a 20-byte hash rather than a Boolean truth value, and `hash-equalverify` halts script execution early via `OP_EQUALVERIFY` without leaving a Boolean on the stack for `OP_IF`. Requiring `"mode": "htlc-equal"` (`OP_HASH160 <h20> OP_EQUAL`) guarantees that every evaluated sub-expression yields a clean stack predicate, with multi-predicate arrays conjoined deterministically left-to-right via `OP_BOOLAND`:
$$\text{emit}(\langle e_1, e_2, \dots, e_k \rangle) = \text{emit}(e_1) \parallel \text{emit}(e_2) \parallel \texttt{OP\_BOOLAND} \parallel \dots \parallel \text{emit}(e_k) \parallel \texttt{OP\_BOOLAND}$$

### 3.2 DAG Expansion Control & Bounded Compilation

A classic subtle hazard in declarative macro/AST compilers is the **DAG-bomb** ("billion laughs") problem: even when cyclic references are forbidden and structural recursion depth is capped at `MAX_MESCAL_CONDITION_DEPTH = 32`, a chain of $32$ named conditions $C_1, C_2, \dots, C_{32}$ in `"condition"` where each $C_i$ references $C_{i+1}$ twice (in `"true"` and `"false"`) induces an unshared AST expansion of $2^{32} > 4.29 \times 10^9$ action evaluations in a tiny (< 4 KB) JSON input.

KristaTech neutralizes both cyclic recursion and exponential DAG expansion by passing two orthogonal invariants through `CompileCondition` and `CompileAction`: a recursion depth index $d \le 32$ and a **shared monotonic step accumulator** `nSteps` passed by mutable reference across all branches, conjoined expressions, and nested sub-contracts:

```
Algorithm 1: Bounded Recursive Compilation (CMescal::Compile)
Input : UTF-8 JSON string jsonStr
Output: CScript outScript or error string errorStr

1.  if |jsonStr| > 1,000,000 then abort("JSON input exceeds maximum allowed size")
2.  Parse doc ← UniValue::read(jsonStr); require doc.isObject()
3.  Initialize global step budget counter nSteps ← 0, outScript ← empty CScript
4.  Select active entry contractActions from doc["contract"][doc["active_contract"]]
    (validating active_contract and referenced top-level dictionaries)
5.  Define CompileAction(actionRef, depth, nSteps, inConditionExpr, outScript):
      a. Increment nSteps ← nSteps + 1
      b. if nSteps > 2048 then abort("Compiled action step limit exceeded")
      c. if depth > 32 then abort("Maximum condition nesting depth exceeded")
      d. Resolve actionRef in doc["condition"] or doc["basic"] (or inline object)
      e. if target is if-condition then:
            return CompileCondition(target, depth + 1, nSteps, outScript)
      f. else emit basic opcode sequence under Table 2 domain checks:
            - Enforce |rawData| <= 520, 0 <= lockTime <= 0xFFFFFFFF
            - Enforce stack-input <=> (inConditionExpr == true)
            - Enforce pow-miner => (inConditionExpr == false)
            - Enforce (inConditionExpr && role == "hash160") => (mode == "htlc-equal")
      g. if |outScript| > 10,000 then abort("Compiled script exceeds MAX_SCRIPT_SIZE")

6.  Define CompileCondition(condObj, depth, nSteps, outScript):
      a. Increment nSteps ← nSteps + 1; if nSteps > 2048 then abort
      b. if depth > 32 then abort("Maximum condition depth exceeded")
      c. Require non-empty array condObj["expressions"]; require non-empty ("true" ∪ "false")
      d. For i ← 0 to |expressions| - 1:
            CompileAction(expressions[i], depth, nSteps, inConditionExpr=true, outScript)
            if i > 0 then append OP_BOOLAND to outScript
      e. Append OP_IF to outScript
      f. For each act in condObj["true"]:
            CompileAction(act, depth, nSteps, inConditionExpr=false, outScript)
      g. if condObj has non-empty "false" array then:
            Append OP_ELSE to outScript
            For each act in condObj["false"]:
               CompileAction(act, depth, nSteps, inConditionExpr=false, outScript)
      h. Append OP_ENDIF to outScript
      i. if |outScript| > 10,000 then abort

7.  For each rootAction in contractActions:
      CompileAction(rootAction, depth=0, nSteps, inConditionExpr=false, outScript)
8.  return outScript
```

**Theorem 1 (Polynomial Time and Bounded Space Complexity of Compilation).** *For any candidate specification $J$ of byte length $|J|$, `CMescal::Compile` deterministically terminates in at most $2048$ total compilation node visits (`CompileAction` / `CompileCondition`), recursive stack depth at most `MAX_MESCAL_CONDITION_DEPTH = 32`, worst-case AST resolution time polynomial in $|J|$ (specifically $O(|J| + N_{\max} \cdot K)$ where $N_{\max} = 2048$ and $K \le 520$ bytes max element encoding), and emits bytecode of length at most `MAX_SCRIPT_SIZE = 10,000` bytes.*

*Proof Sketch.* By lines 1–2 of Algorithm 1, JSON parsing via `UniValue::read` operates on a strict $|J| \le 10^6$-byte buffer in linear time $O(|J|)$. Every recursive invocation of `CompileAction` and `CompileCondition` strictly increments the shared mutable integer `nSteps` before recursing into `expressions`, `"true"`, or `"false"`. Because negative decrements never occur and any step with `nSteps > 2048` immediately halts with error, the total call tree size is strictly bounded by $2048$ nodes regardless of shared condition-aliasing fanout in `"condition"` (eliminating any $2^{32}$ DAG expansion). Furthermore, every branch recursion into a condition raises `depth` by $+1$, capping call-stack height at $33$ frames (`depth > 32` aborts). Finally, `outScript.size() <= MAX_SCRIPT_SIZE` (`10,000` bytes) and `rawData.size() <= MAX_SCRIPT_ELEMENT_SIZE` (`520` bytes) enforce hard constant output and heap upper bounds. $\blacksquare$

### 3.3 Structural Decompilation & Pattern-Priority Inversion

To inspect locked funds or verify third-party covenant bytecode before signing, KristaTech provides `CMescal::Decompile(script, errorStr, depth)` (`src/script/mescal.cpp`), recovering human-readable JSON contract dictionaries from raw `CScript` via greedy longest-template pattern matching combined with recursive `OP_IF`/`OP_ELSE`/`OP_ENDIF` parsing:

```
Algorithm 2: Pattern-Prioritized Decompilation (CMescal::Decompile)
Input : CScript bytecode script, recursion depth (default 0)
Output: UniValue JSON contract representation or errorStr

1.  if depth > 32 then abort("Maximum decompile condition depth exceeded")
2.  if |script| > 10,000 then abort("Script exceeds MAX_SCRIPT_SIZE")
3.  Tokenize script sequentially with pc ← script.begin():
4.  At current pc, evaluate compound patterns in STRICT priority order:
      a. [Priority 1 — Coin-Lock Miner (9 tokens)]:
         <pk(33B)> OP_DROP <tau> OP_CHECKLOCKTIMEVERIFY OP_DROP
         OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG
         => emit basic role "coin-lock-miner"
      b. [Priority 2 — PoW Miner (12 tokens)]:
         <nonce(1..520B)> <challenge(32B)> <pk(33B)> OP_DROP OP_DROP OP_DROP
         <tau> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG
         => emit basic role "pow-miner"
      c. [Priority 3 — Multi-Signature (Legacy & Tapscript)]:
         - Legacy: <m in 1..20> <pk_1> ... <pk_n> <n in m..20> OP_CHECKMULTISIG
         - Tapscript: <pk_1> OP_CHECKSIG (<pk_2..n> OP_CHECKSIGADD)* <m in 1..n> OP_NUMEQUAL
         => emit basic role "multi-signature" (setting root "target": "tapscript" on Tapscript form)
      d. [Priority 4 — Primitive Compound & Atomic Sequences]:
         - OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG  -> "equalverify-checksig"
         - OP_HASH160 <h20> OP_EQUALVERIFY                     -> "hash160" (mode: "hash-equalverify")
         - OP_HASH160 <h20> OP_EQUAL                           -> "hash160" (mode: "htlc-equal")
         - <data> OP_HASH160                                   -> "hash160" (default data mode)
         - <tau> OP_CHECKLOCKTIMEVERIFY OP_DROP                -> "lock-time"
         - <pk(32B|33B|65B)> (OP_CHECKSIGVERIFY | OP_CHECKSIG) -> "check-signature-verification" (marks "target": "tapscript" if 32B)
         - Singletons: OP_ADD, OP_SUB, OP_BOOLAND, OP_BOOLOR, OP_NUMEQUAL,
                       OP_GREATERTHAN, OP_DROP, small/minimal integer -> corresponding basic role
      e. [Priority 5 — Conditional Control Flow Reconstruction]:
         - On OP_NOTIF: abort("Unsupported OP_NOTIF")
         - On OP_IF: scan forward tracking nesting (ifDepth) to locate matching single
           OP_ELSE (rejecting duplicate OP_ELSE at ifDepth == 1) and closing OP_ENDIF
           (rejecting unclosed OP_IF); peel prior boolean expression ops into "expressions"
           (inserting implicit "stack-input" when no expression predicate remains or boolean consumed),
           and recursively call Decompile(..., depth + 1) on trueSlice and optional falseSlice
      f. Any unmatched or malformed opcode/push sequence -> abort("Unsupported opcode")
5.  Synthesize normalized "basic", "condition", and "contract" JSON dictionaries.
```

**Theorem 2 (Partial Round-Trip Invertibility and Canonical Disjointness).** *Let $\mathcal{L}_{\text{canon}}$ denote well-typed MESCAL specifications free of dead `drop`-masked aliases and empty branch placeholders (`depth <= 32`), and let $\Pi_{\text{comp}}$ and $\Pi_{\text{decomp}}$ denote compilation and decompilation up to dictionary key renaming ($\alpha$-equivalence). Then:*
1. *Each high-level miner template (`coin-lock-miner`, `pow-miner`), multisig block, and P2PKH suffix occupies a pairwise prefix/token-disjoint opcode grammar class, guaranteeing unambiguous deterministic classification in `Decompile` without backtracking explosion.*
2. *For every AST node outside arbitrary inline boolean expression permutations, $\Pi_{\text{decomp}}(\Pi_{\text{comp}}(C)) \equiv_{\text{sem}} C$ executes identically and reconstructs structural conditional blocks (`true`, `false`, `expressions`), whereas non-MESCAL opcodes (such as `OP_NOTIF`), duplicate `OP_ELSE` clauses, and unclosed `OP_IF` blocks are unconditionally rejected.*

*Proof Sketch.* Compare Priorities 1, 2, and 4: `coin-lock-miner` consumes a 9-element lookahead starting with `[<33B>, OP_DROP, <num>, OP_CLTV, OP_DROP, OP_DUP, ...]` whereas `pow-miner` starts with `[<1..520B>, <32B>, <33B>, OP_DROP, OP_DROP, OP_DROP, ...]` (`3` consecutive `OP_DROP`s vs. `1`), and standard `equalverify-checksig` begins directly with `OP_DUP`. Thus no opcode stream matches more than one template at the same cursor position `pc` (zero ambiguity). Priority 3 (`multi-signature`) requires `<m> <pk_1>...<pk_n> <n> OP_CHECKMULTISIG` with $1 \le m \le n \le 20$, disjoint from single integer literals followed by arithmetic ops. Conditional boundaries match balanced `OP_IF`/`OP_ENDIF` brackets (`ifDepth`), enforcing single `OP_ELSE` at `ifDepth == 1` and rejecting `OP_NOTIF`, so valid recursive trees partition cleanly up to depth `32` while preserving full semantic equivalence ($\equiv_{\text{sem}}$) under $\alpha$-renaming of synthetic `"basic"`/`"condition"` labels. $\blacksquare$

---

## 4. Consensus Execution, Stateful Opcode Deprecation, and Taproot Integration

### 4.1 Mandatory Consensus Flags and Stateful Opcode Deprecation

During block validation and mempool acceptance, KristaTech (`src/script/interpreter.cpp`, `src/policy/policy.h`) enforces strict mandatory script verification flags:

$$\texttt{MANDATORY\_SCRIPT\_VERIFY\_FLAGS} = \texttt{P2SH} \;\|\; \texttt{DERSIG} \;\|\; \texttt{WITNESS} \;\|\; \texttt{TAPROOT} \;\|\; \texttt{TAPROOT\_BIP341}$$

Earlier experimental forks (SWMP/DECENOMY lineage) defined stateful virtual-machine opcodes intended for on-chain contract memory and storage mutation: `OP_MLOAD`, `OP_MSTORE`, `OP_SLOAD`, `OP_SSTORE`, `OP_PUBLISH`, `OP_RUN`, and `OP_UPDATE_STATUS`. KristaTech `v2.1.0.0` explicitly isolates and disables all seven stateful opcodes alongside arithmetic instructions historically disabled in Bitcoin (`OP_MUL`, `OP_DIV`, `OP_MOD`, `OP_LSHIFT`, `OP_RSHIFT`) inside `EvalScript`, returning `SCRIPT_ERR_DISABLED_OPCODE` immediately upon opcode decode—even within unexecuted `OP_IF` branches where consensus requires disabled-opcode sanitization.

**Theorem 3 (Guaranteed Halting and Bounded Execution Complexity in `EvalScript`).** *Every `CScript` accepted as valid under `MANDATORY_SCRIPT_VERIFY_FLAGS` (whether compiled by MESCAL or constructed directly) halts in finite deterministic steps bounded linearly in bytecode length ($O(\lvert\text{script}\rvert)$ opcodes with $\le 201$ non-push opcodes per script under `MAX_OPS_PER_SCRIPT`) and never mutates persistent state beyond spending the UTXO itself.*

*Proof Sketch.* Because Bitcoin-derived `EvalScript` scans the instruction pointer `pc` strictly forward from `begin()` to `end()` (conditional `OP_IF`/`OP_ELSE`/`OP_ENDIF` skips inactive sub-blocks strictly forward), the instruction counter executes each byte position at most once: $|\text{steps}| \le \lvert\text{script}\rvert \le \texttt{MAX\_SCRIPT\_SIZE} = 10{,}000$. Non-push opcodes are capped at `MAX_OPS_PER_SCRIPT = 201`, element byte widths at `MAX_SCRIPT_ELEMENT_SIZE = 520`, and legacy P2SH sigops at `MAX_P2SH_SIGOPS = 15`. Because all seven state-mutating opcodes (`OP_MLOAD`, `OP_MSTORE`, `OP_SLOAD`, `OP_SSTORE`, `OP_PUBLISH`, `OP_RUN`, `OP_UPDATE_STATUS`) and nonlinear expansion shifts (`OP_LSHIFT`, `OP_RSHIFT`, `OP_MUL`, `OP_DIV`, `OP_MOD`) unconditionally abort with `SCRIPT_ERR_DISABLED_OPCODE`, zero loop, recursion, heap, or global-state amplification paths remain in `EvalScript`. $\blacksquare$

### 4.2 BIP-341 MAST Commitments, BIP-350 Bech32m, and `compilemescaltotaproot`

Exposing complex multi-clause contracts directly on-chain degrades both privacy and blockspace efficiency: unused fallback clauses (e.g., timelocked inheritance paths or mediator overrides) are unnecessarily broadcast even during cooperative execution. To overcome this, KristaTech implements **Native SegWit Taproot** — BIP-141/144 witness segregation (`wtxid`), BIP-341 key tweaking, and BIP-350 Bech32m `OP_1 <Q_x>` output encoding (`TX_WITNESS_V1_TAPROOT`, with empty `scriptSig` and key-path/script-path proofs transported natively in `scriptWitness`) — via the `compilemescaltotaproot` primitive (`src/rpc/rawtransaction.cpp`, `doc/ktips/KTIP-0008_MESCAL.md`).

Given a compiled MESCAL leaf script (or policy tree) $S$ and an internal x-only public key $P \in \mathbb{B}_{32}$ (defaulting to a NUMS (*Nothing Up My Sleeve*) unspendable point or cooperative MuSig/Schnorr aggregate key), BIP-341 domain-separated tagged hashes `TaggedHash(tag, m) = SHA256(SHA256(tag) || SHA256(tag) || m)` construct the Taproot commitment as formalized in Algorithm 3:

```
Algorithm 3: MESCAL-to-Taproot MAST Compilation (compilemescaltotaproot)
Input : MESCAL specification JSON string jsonStr (or array of policy leaves L_1..L_k),
        32-byte x-only internal public key hex internalPubKey
Output: { taprootAddress (Bech32m), witnessProgram (OP_1 <32B>), outputPubKey Q_x,
          merkleRoot, controlBlockPrefix, compiledLeafScripts[] }

1.  For each policy leaf j ∈ {1..k}:
      S_j ← CMescal::Compile(jsonStr_j, err, TAPSCRIPT)   // BIP-342 OP_CHECKSIGADD + Algorithm 1 bounds
      h_j ← TaggedHash("TapLeaf", 0xc0 || CompactSize(|S_j|) || S_j)
2.  Build binary Merkle tree recursively over leaves {h_1..h_k}:
      For sibling node pair (a, b):
        (x, y) ← LexicographicalSort(a, b)      // Ensures ComputeTapBranchHash(a,b) == (b,a)
        h_{ab} ← TaggedHash("TapBranch", x || y)
      Obtain 32-byte merkleRoot M
3.  Compute TapTweak scalar:
      t ← TaggedHash("TapTweak", P_x || M) mod n_secp256k1
      if t >= n_secp256k1 or P not on curve then abort
4.  Compute tweaked output key Q = lift_x(P_x) + t · G (even-y parity adjusted per BIP-341):
      Q_x ← x_only(Q), parityBit ← y(Q) mod 2
5.  Construct Taproot P2TR scriptPubKey: OP_1 <Q_x>   // Native BIP-141/341 SegWit v1 32-byte program (spent via scriptWitness)
6.  Encode Q_x under BIP-350 Bech32m (constant 0x2bc830a3):
      Mainnet HRP "kt"   -> kt1p...
      Testnet HRP "tk"   -> tk1p...
      Regtest HRP "ktrt" -> ktrt1p...
7.  Return Bech32m address, control block header (0xc0 | parityBit) || P_x || MerklePath,
    and compiled Tapscript leaves S_1..S_k.
```

### 4.3 `SIGVERSION_TAPSCRIPT` Validation, Dual Signatures, and Validation Weight Budget

When a `TX_WITNESS_V1_TAPROOT` output is spent via the **key path**, the `scriptWitness` supplies a single `64`-byte (or `65`-byte with explicit sighash suffix) BIP-340 Schnorr signature validated directly against output key $Q_x$ (zero script bytes revealed on-chain). When spent via a **script path**, `VerifyWitnessProgram` validates the BIP-341 control block membership proof against $Q_x$ and invokes `ExecuteWitnessScript` in `SIGVERSION_TAPSCRIPT` (BIP-342) with empty `scriptSig` (`SCRIPT_ERR_WITNESS_MALLEATED` if non-empty).

KristaTech's `SIGVERSION_TAPSCRIPT` implementation (`src/script/interpreter.cpp`, `src/script/sigcache.cpp`) enforces four consensus mechanics summarized alongside protocol parameters in Table 3:

1. **Dual-Signature Cryptographic Support with Strict Context Separation:** While native Tapscript transactions employ `32`-byte x-only BIP-340 Schnorr keys verified through `SignatureCache` with explicit domain byte `'S'` (preventing hash collisions against legacy ECDSA domain entries in the unified verification cache), `EvalScript` in `SIGVERSION_TAPSCRIPT` also verifies `33`/`65`-byte ECDSA public keys when present inside MESCAL leaves using the strict BIP-341 Tapscript sighash (`SignatureHashTaproot`, committing to all input amounts, scriptPubKeys, tapleaf hash, `key_version = 0x00`, and `codesep_pos`), enabling existing secp256k1 ECDSA MESCAL contracts to wrap directly inside Taproot leaves without key rotation.
2. **Replacement of `OP_CHECKMULTISIG` by `OP_CHECKSIGADD` (`0xba`):** Following BIP-342, legacy `OP_CHECKMULTISIG` and `OP_CHECKMULTISIGVERIFY` are **disabled inside `SIGVERSION_TAPSCRIPT`** (`SCRIPT_ERR_TAPROOT_DISABLED_OPCODE` / illegal Tapscript multisig); instead, Tapscript exposes `OP_CHECKSIGADD` (`0xba`), which pops `(sig, n, pubkey)` and pushes `n + 1` on non-empty valid signature or `n` on empty signature (enforcing `NULLFAIL` on any non-empty invalid signature).
3. **Witness-Proportional Validation Weight Budget:** Inside `SIGVERSION_TAPSCRIPT`, legacy `MAX_OPS_PER_SCRIPT` and global sigop limits yield to BIP-342's witness-scaled validation weight budget initialized at `nValidationWeightBudget = 50 + (int64_t)::GetSerializeSize(witness.stack, SER_NETWORK, PROTOCOL_VERSION)` (in `VerifyWitnessProgram`), deducting `50` weight units per non-empty signature evaluated across `OP_CHECKSIG`, `OP_CHECKSIGVERIFY`, and `OP_CHECKSIGADD`. Exceeding the budget (`nValidationWeightBudget < 0`) immediately fails script validation (`SCRIPT_ERR_TAPSCRIPT_VALIDATION_WEIGHT`).
4. **Mandatory `NULLFAIL` Non-Malleability:** Any non-empty signature failing verification immediately aborts script evaluation rather than returning `false`, thwarting third-party signature bit-flipping malleability inside failed multi-branch attempts.

**Table 3.** *Taproot, Tapscript, and Consensus Verification Parameters in KristaTech `v2.1.0.0` (`PROTOCOL_VERSION = 71002`).*

| Consensus Parameter / Mechanism | Exact Constant / Behavior | Source Location / Standard | Security Role |
| :--- | :--- | :--- | :--- |
| **Mandatory Script Flags** | `P2SH \| DERSIG \| WITNESS \| TAPROOT \| TAPROOT_BIP341` | `src/script/standard.h`, `src/script/interpreter.cpp` | Enforces Native SegWit (BIP-141/341) Taproot, `SIGVERSION_TAPSCRIPT` & strict DER everywhere |
| **Disabled VM Opcodes** | `OP_MLOAD`, `OP_MSTORE`, `OP_SLOAD`, `OP_SSTORE`, `OP_PUBLISH`, `OP_RUN`, `OP_UPDATE_STATUS`, `OP_MUL`, `OP_DIV`, `OP_MOD`, `OP_LSHIFT`, `OP_RSHIFT` | `src/script/interpreter.cpp` | `SCRIPT_ERR_DISABLED_OPCODE`; guarantees stateless UTXO determinism |
| **Bech32 / Bech32m Encoding** | `BECH32` (`1`) / `BECH32M` (`0x2bc830a3`); HRPs `kt` / `tk` / `ktrt` | `src/bech32.cpp`, BIP-173, BIP-350 | Encodes SegWit v0 (`kt1q...`) & Taproot v1 (`kt1p...`), detecting up to 4 substitution errors |
| **Tapscript Leaf Version** | `0xc0` (`TAPROOT_LEAF_TAPSCRIPT`) | `src/script/interpreter.cpp`, BIP-341 | Domain separation of TapLeaf hash (`TaggedHash("TapLeaf", ...)`) |
| **SigCache Schnorr Isolation** | Explicit domain tag `'S'` in cache tuple | `src/script/sigcache.cpp` | Prevents ECDSA vs. BIP-340 Schnorr cache entry collision |
| **Tapscript Validation Budget** | `nValidationWeightBudget = 50 + ::GetSerializeSize(witness.stack, SER_NETWORK, PROTOCOL_VERSION)`, cost `50` / non-empty sig | `src/script/interpreter.cpp`, BIP-342 | Caps signature verification CPU cost strictly linearly in serialized witness bytes |
| **Tapscript Multisig Primitive** | `OP_CHECKSIGADD = 0xba` (replaces `OP_CHECKMULTISIG`) | `src/script/script.h`, BIP-342 | Enables batch-verifiable threshold signing without dummy elements |
| **Transaction / Script Bounds** | `MAX_SCRIPT_SIZE = 10,000`, `MAX_OPS_PER_SCRIPT = 201`, `MAX_SCRIPT_ELEMENT_SIZE = 520`, `MAX_P2SH_SIGOPS = 15`, `MAX_STANDARD_TX_WEIGHT = 600,000` | `src/script/script.h`, `src/policy/policy.h` | Prevents parser, stack, witness-weight, and legacy sigop resource exhaustion |

**Theorem 4 (Preimage Resistance of Lexicographical MAST Commitments and Witness Binding Soundness).** *Assume SHA-256 is collision-resistant and discrete logarithm is hard in `secp256k1` of prime order $n$. For a Bech32m output `OP_1 <Q_x>` derived via Algorithm 3 from internal key $P$ and MAST root $M$: (i) the adversary cannot construct two distinct valid MESCAL leaf scripts $S \ne S'$ or distinct control blocks validating against the same $(P, M)$ commitment without violating SHA-256 collision resistance; and (ii) ordering sibling branch hashes via `ComputeTapBranchHash(a, b) = TaggedHash("TapBranch", min(a, b) || max(a, b))` eliminates left/right sibling-swap ambiguity across distributed verifiers.*

*Proof Sketch.* (i) Suppose an adversary produces $S' \ne S$ accompanied by a control block $(c', P', \pi')$ yielding identical tweaked output key $Q_x = x(P + tG) = x(P' + t'G)$. Under BIP-341, either $P' \neq P$ implies $P' - P = (t - t')G$ where $t = H_{\text{TapTweak}}(P \parallel M)$ and $t' = H_{\text{TapTweak}}(P' \parallel M')$ (yielding a discrete-log break or hash-chosen trapdoor), or $P' = P$ forces $t' \equiv t \pmod n$ and thus a collision in `TapTweak`, `TapBranch`, or prefix-delimited `TapLeaf` (`0xc0 || CompactSize(|S|) || S`). CompactSize framing prevents length-extension ambiguity between $S$ and $S'$. (ii) Lexicographical sorting ensures $\texttt{ComputeTapBranchHash}(a, b) = \texttt{ComputeTapBranchHash}(b, a)$, so control blocks encode only unordered sibling hashes along the root path, reducing proof size to $32 \cdot \lceil \log_2 k \rceil$ bytes and preventing serialization disagreement across nodes. $\blacksquare$

**Theorem 5 (Validation Weight Linear Upper Bound and `NULLFAIL` Non-Malleability).** *During execution of any Tapscript leaf under `SIGVERSION_TAPSCRIPT`, the total number of non-empty cryptographic signature checks executed across `OP_CHECKSIG`, `OP_CHECKSIGVERIFY`, and `OP_CHECKSIGADD` never exceeds $\lfloor (50 + \lvert\text{witness}\rvert_{\text{ser}}) / 50 \rfloor$, and no witness satisfying a valid script can have a checked non-empty signature replaced by an invalid non-empty byte string to yield an alternative valid witness.*

*Proof Sketch.* By construction in `VerifyWitnessProgram`, `nValidationWeightBudget` starts at $50 + \lvert\text{witness}\rvert_{\text{ser}}$ (`GetSerializeSize(witness.stack, SER_NETWORK, PROTOCOL_VERSION)`) and decrements by exactly $50$ whenever a non-empty signature argument reaches signature verification in `OP_CHECKSIG`, `OP_CHECKSIGVERIFY`, or `OP_CHECKSIGADD`; if `nValidationWeightBudget < 0`, `EvalScript` fails immediately (`SCRIPT_ERR_TAPSCRIPT_VALIDATION_WEIGHT`). Hence $50 \cdot N_{\text{sig}} \le 50 + \lvert\text{witness}\rvert_{\text{ser}}$, bounding costly elliptic-curve verifications strictly linearly in supplied witness payload bytes. Moreover, because `NULLFAIL` is unconditionally active in `SIGVERSION_TAPSCRIPT`, passing a non-empty invalid signature aborts the entire script execution (rather than pushing `OP_FALSE` onto the stack), precluding third-party witness mutation inside conditional branches that inspect signature validity booleans. $\blacksquare$

---

## 5. Cryptographic Custody Separation, Miner Registration Bindings, and Wallet Isolation (`SEC-13`)

### 5.1 Watch-Only Custody Isolation (`SEC-13`) vs. Native PoS Staking

Unlike standard single-key Pay-to-Public-Key-Hash (`TX_PUBKEYHASH`) or deterministic CheckLockTimeVerify (`TX_CLTV_TIMELOCK`) outputs, arbitrary `TX_MESCAL_CONTRACT` scripts and SegWit v1 `TX_WITNESS_V1_TAPROOT` outputs may embed third-party timelocks, hashlock secrets unknown to the wallet, multi-party co-signers, or complex conditional predicates. Treating such outputs as unconditionally spendable by default wallet key-management routines creates an asymmetric vulnerability: an adversary can dust a PoS validator node with crafted covenant UTXOs that appear in wallet balance yet fail coinstake signing at block-forging time, or worse, entice automated coin selection into constructing malformed invalid blocks.

KristaTech prevents this via rule **`SEC-13`** in `src/script/standard.cpp` and `src/wallet/ismine.cpp`:
- `ExtractDestinations` explicitly declines key extraction for custom non-standard `TX_MESCAL_CONTRACT` scripts and opaque `TX_WITNESS_V1_TAPROOT` programs when evaluating automatic wallet ownership heuristics.
- `IsMine` isolates both `TX_WITNESS_V1_TAPROOT` and generic `TX_MESCAL_CONTRACT` outputs strictly to **`ISMINE_WATCH_ONLY`**.
- Automated Proof-of-Stake coinstake selection (`Staker` / `CreateCoinStake`) accepts standard spendable `ISMINE_SPENDABLE` key-owned UTXOs and canonical **`TX_CLTV_TIMELOCK`** outputs satisfying canonical locktime bounds ($0 < \texttt{lockTime} < 500{,}000{,}000$ block-height lock) via live Proof-of-Lock (PoL) self-renewal—explicitly excluding watch-only MESCAL covenants from unassisted automated block production.

### 5.2 Protocol-Level Dual-Track Miner Registration Primitives

MESCAL natively models KristaTech's Dual-Track Miner Registration commitments (KTIP-0009, ADAM Consensus) through two first-class roles verified directly by both `CMescal::Compile` and `CMescal::Decompile`:

1. **`coin-lock-miner` (Track 1B — Economic Time-Lock Miner Commitment):** Binds an explicit `33`-byte compressed identity key `pk`, an epoch expiration locktime $\tau \in \mathbb{U}_{32}$, and a `20`-byte payout destination `pubkeyhash` into the exact 9-token template:
   $$\langle pk_{33} \rangle \;\texttt{OP\_DROP}\; \langle \tau \rangle \;\texttt{OP\_CHECKLOCKTIMEVERIFY}\; \texttt{OP\_DROP}\; \texttt{OP\_DUP}\; \texttt{OP\_HASH160}\; \langle h_{20} \rangle \;\texttt{OP\_EQUALVERIFY}\; \texttt{OP\_CHECKSIG}$$
2. **`pow-miner` (Track 2 — Proof-of-Work Miner Registration):** Binds an even-length `nonce` (`1..520` B), a `32`-byte epoch `challenge` hash, a `33`-byte compressed miner key `pk`, a timelock $\tau$, and payout hash `h20` into the 12-token template:
   $$\langle \text{nonce}_{1..520} \rangle \;\langle \text{challenge}_{32} \rangle \;\langle pk_{33} \rangle \;\texttt{OP\_DROP}\; \texttt{OP\_DROP}\; \texttt{OP\_DROP}\; \langle \tau \rangle \;\texttt{OP\_CHECKLOCKTIMEVERIFY}\; \texttt{OP\_DROP}\; \texttt{OP\_DUP}\; \texttt{OP\_HASH160}\; \langle h_{20} \rangle \;\texttt{OP\_EQUALVERIFY}\; \texttt{OP\_CHECKSIG}$$

In **V4 consensus registration transactions** (introduced in `v2.0.0.1` / `71001`, retained in `v2.1.0.0` / `71002`), consensus layers additionally prepend the validator's BLS identity and Proof-of-Possession directly onto the registration output script prefix:
$$\langle \text{blsPubKey}_{48} \rangle \;\langle \text{blsPoP}_{96} \rangle \;\texttt{OP\_2DROP} \;\parallel\; \text{Script}_{\text{MESCAL\_Miner}}$$
Because `OP_2DROP` cleanly pops the two BLS items before executing the inner MESCAL script, the commitment anchors the validator's BLS committee key cryptographically on-chain against rogue-key attacks while preserving full UTXO redemption semantics for the underlying P2PKH keyholder once locktime $\tau$ matures. Notice also the deliberate safety restriction in `CMescal::Compile`: `pow-miner` is **forbidden inside `if-condition` `expressions`**, preventing an attacker from hiding fake PoW registration payloads behind non-executed conditional branches.

**Theorem 6 (Custody Non-Conflation and PoS Stake-Hijack Immunity under `SEC-13`).** *Under KristaTech `SEC-13` wallet rules, no third-party transaction targeting a custom `TX_MESCAL_CONTRACT` or `TX_WITNESS_V1_TAPROOT` script can inflate a node's `ISMINE_SPENDABLE` balance or trick the PoS coinstake engine into assembling an unspendable/invalid block coinstake, while canonical `TX_CLTV_TIMELOCK` stakes (`0 < lockTime < 500,000,000`) retain uninterrupted PoL self-renewal eligibility.*

*Proof Sketch.* Automatic PoS input aggregation queries exclusively UTXOs classified `ISMINE_SPENDABLE` (standard key-controlled outputs or canonical `TX_CLTV_TIMELOCK` outputs whose single inner P2PK/P2PKH destination satisfies `IsMine == ISMINE_SPENDABLE` and $0 < \tau < 500{,}000{,}000$). Because `ExtractDestinations` returns false on custom MESCAL contracts and Taproot v1 witness programs, `IsMine` maps them strictly to `ISMINE_WATCH_ONLY` regardless of whether one of the embedded keys resides in the wallet keystore. Thus an adversarial covenant output never enters automatic balance aggregation or `CreateCoinStake`, eliminating both false-balance spoofing and malformed coinstake generation while keeping explicit spend workflows cleanly separated via Taproot/MESCAL PSBT or RPC signing. $\blacksquare$

---

## 6. Formal Worked Contract Specifications and Ecosystem Tooling

### 6.1 Worked Contract Constructions

To demonstrate MESCAL's end-to-end rigor from declarative JSON through compiled opcodes and witness satisfaction, we examine four representative production patterns anchored in `doc/MESCAL.md`, `doc/MESCAL_Usecases.md`, and `src/script/mescal.cpp`.

#### Contract I: Trustless Hash Time-Locked Contract (HTLC) for Cross-Chain Atomic Swaps

**Policy:** Alice locks funds claimable immediately by Bob upon revealing preimage $x$ such that $\text{HASH160}(x) = H_{\text{swap}}$, or reclaimable by Alice after block height $\tau = 900{,}000$ (`OP_CHECKLOCKTIMEVERIFY`).

```json
{
  "basic": {
    "verify-secret": { "role": "hash160", "mode": "htlc-equal", "hash": "89abcdef0123456789abcdef0123456789abcdef" },
    "bob-sig":       { "role": "equalverify-checksig", "pubkeyhash": "1111111111111111111111111111111111111111" },
    "refund-time":   { "role": "lock-time", "locktime": 900000 },
    "alice-sig":     { "role": "equalverify-checksig", "pubkeyhash": "2222222222222222222222222222222222222222" }
  },
  "condition": {
    "htlc-branch": {
      "role": "if-condition",
      "expressions": ["verify-secret"],
      "true":  ["bob-sig"],
      "false": ["refund-time", "alice-sig"]
    }
  },
  "contract": { "atomic-swap": ["htlc-branch"] },
  "active_contract": "atomic-swap"
}
```

- **Compiled `CScript` ASM:**
  `OP_HASH160 <H_swap(20B)> OP_EQUAL OP_IF OP_DUP OP_HASH160 <pkH_Bob> OP_EQUALVERIFY OP_CHECKSIG OP_ELSE <900000> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <pkH_Alice> OP_EQUALVERIFY OP_CHECKSIG OP_ENDIF`
- **Satisfaction Witnesses:**
  - *Swap Path:* `<sig_Bob> <pk_Bob> <preimage_x>` (here `OP_HASH160 <H_swap> OP_EQUAL` evaluates `x` to `true`, entering the `OP_IF` branch where `<sig_Bob> <pk_Bob>` satisfies Bob's `equalverify-checksig`).
  - *Refund Path ($\ge 900{,}000$):* `<sig_Alice> <pk_Alice> <non_matching_dummy>` (fails `OP_EQUAL`, enters `OP_ELSE`, checks `tx.nLockTime >= 900000`, verifies Alice's signature).
- **Formal Security Invariant:** Because `"mode": "htlc-equal"` emits `OP_EQUAL` (non-terminating Boolean) rather than `OP_EQUALVERIFY`, submitting an incorrect dummy byte cleanly routes execution to Alice's `OP_ELSE` refund path instead of aborting validation, while releasing `preimage_x` on-chain atomically reveals $x$ for the counterparty chain.

#### Contract II: Mediated 2-of-3 Escrow with Deterministic Timelock Fallback

**Policy:** Buyer, Seller, and Mediator share a 2-of-3 cooperative multisig custody path (`required: 2` over `[pk_Buyer, pk_Seller, pk_Mediator]`), augmented by an outer `if-condition` using `stack-input` enabling unilateral Buyer refund after block $\tau = 950{,}000$ if both counterparty and mediator vanish.

```json
{
  "basic": {
    "escrow-guard": { "role": "stack-input" },
    "coop-2of3":    { "role": "multi-signature", "required": 2,
                      "pubkeys": ["02aaaa...33B", "02bbbb...33B", "03cccc...33B"] },
    "expiry":       { "role": "lock-time", "locktime": 950000 },
    "buyer-refund": { "role": "equalverify-checksig", "pubkeyhash": "3333333333333333333333333333333333333333" }
  },
  "condition": {
    "escrow-policy": {
      "role": "if-condition",
      "expressions": ["escrow-guard"],
      "true":  ["coop-2of3"],
      "false": ["expiry", "buyer-refund"]
    }
  },
  "contract": { "mediated-escrow": ["escrow-policy"] },
  "active_contract": "mediated-escrow"
}
```

- **Compiled `CScript` ASM:**
  `OP_IF <2> <pk_Buyer> <pk_Seller> <pk_Mediator> <3> OP_CHECKMULTISIG OP_ELSE <950000> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <pkH_Buyer> OP_EQUALVERIFY OP_CHECKSIG OP_ENDIF`
- **Satisfaction Witnesses:**
  - *Cooperative / Arbitrated Spend:* `OP_0 <sig_1> <sig_2> OP_1` (`OP_0` accounts for historical `OP_CHECKMULTISIG` dummy pop in legacy P2SH; `OP_1` selects `OP_IF`).
  - *Timelock Expiry Recovery ($\ge 950{,}000$):* `<sig_Buyer> <pk_Buyer> OP_0` (`OP_0` routes `OP_IF` to `OP_ELSE`).
- **Formal Security Invariant:** Neither Mediator nor Seller alone can extract funds before cooperative threshold $\ge 2$, nor can Buyer unilaterally reclaim before block `950000` (`CheckLockTimeVerify` fails if `nLockTime < 950000` or `nSequence == 0xFFFFFFFF`).

#### Contract III: Protocol-Bound `coin-lock-miner` Registration with V4 BLS On-Chain Prefix

**Policy:** A validator locks collateral under a protocol-tracked registration commitment binding identity key `pk_33`, expiration locktime $\tau = 1{,}050{,}000$, and payout hash `h20`, augmented at transaction-construction time in V4 by its 48-byte BLS public key and 96-byte BLS Proof-of-Possession.

```json
{
  "basic": {
    "track1b-reg": {
      "role": "coin-lock-miner",
      "pubkey": "02deadbeef...33B",
      "locktime": 1050000,
      "pubkeyhash": "4444444444444444444444444444444444444444"
    }
  },
  "contract": { "miner-reg": ["track1b-reg"] },
  "active_contract": "miner-reg"
}
```

- **MESCAL Compiled `CScript` ASM:**
  `<pk_33> OP_DROP <1050000> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG`
- **Full V4 On-Chain Output Prefix:**
  `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP <pk_33> OP_DROP <1050000> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG`
- **Formal Security Invariant:** `CMescal::Decompile` identifies `track1b-reg` deterministically at **Priority 1** inside the inner script, while ADAM snapshot consensus extracts `<blsPubKey(48B)>`, verifies `<blsPoP(96B)>` against BLS rogue-key attacks, and maps election eligibility directly to `<pk_33>` without letting third parties forge or hijack committee rewards directed to `<h20>`.

#### Contract IV: Two-Path Dead Man's Switch Embedded in a Taproot MAST Output (`compilemescaltotaproot`)

**Policy:** Normal daily transfers execute via the zero-footprint **Taproot Key Path** using internal key $P$ (or a tweaked aggregate key) with zero MESCAL script revealed. Should the owner become incapacitated after $\tau = 1{,}200{,}000$, an heir claims funds via a Tapscript **Script Path** leaf compiled from MESCAL:

```json
{
  "basic": {
    "inactivity-delay": { "role": "lock-time", "locktime": 1200000 },
    "heir-auth":        { "role": "check-signature-verification", "pubkey": "03998877...33B", "verify": false }
  },
  "contract": { "inheritance-leaf": ["inactivity-delay", "heir-auth"] },
  "active_contract": "inheritance-leaf"
}
```

- **Compiled Tapscript Leaf $S_1$:**
  `<1200000> OP_CHECKLOCKTIMEVERIFY OP_DROP <pk_Heir(33B)> OP_CHECKSIG`
- **Taproot Output (`compilemescaltotaproot`):**
  Computes $h_1 = H_{\text{TapLeaf}}(\texttt{0xc0} \parallel |S_1| \parallel S_1)$, $t = H_{\text{TapTweak}}(P_x \parallel h_1)$, and Bech32m address `kt1p...` encapsulating `OP_1 <Q_x>`.
- **Satisfaction Witnesses:**
  - *Primary Key Path:* `[<schnorrSig(64B)>]` (in `scriptWitness`, empty `scriptSig`) — indistinguishable on-chain from any ordinary payment.
  - *Heir Script Path ($\ge 1{,}200{,}000$):* `[<ecdsaSig_Heir>, <S_1>, <controlBlock((0xc0 | parity) || P_x)>]` in `scriptWitness` (with empty `scriptSig`) — consumes $50$ units from `nValidationWeightBudget = 50 + ::GetSerializeSize(witness.stack, SER_NETWORK, PROTOCOL_VERSION)`, passes `SignatureHashTaproot`, and validates `heir-auth` under `SIGVERSION_TAPSCRIPT` (ECDSA branch).

### 6.2 RPC Pipeline, Visual Designer, and Applied Domain Coverage

MESCAL integrates across KristaTech's RPC layer (`src/rpc/rawtransaction.cpp`, `src/rpc/server.cpp`), exposing three primary entrypoints—`compilemescal "json"`, `decompilemescal "hex"`, and `compilemescaltotaproot "json" "internal_pubkey"`—alongside the Qt desktop wallet's `VisualDesignerDialog` and embedded YAML/JSON editor (`doc/MESCAL.md`). Beyond the four worked contracts above, `doc/MESCAL_Usecases.md` catalogs `20` standardized contract specifications organized across `6` application verticals summarized in Table 4.

**Table 4.** *Summary of MESCAL Applied Contract Verticals (`doc/MESCAL_Usecases.md`) and Verification Primitives.*

| Contract Domain Vertical | Representative Use Cases in `doc/MESCAL_Usecases.md` | Core Role Composition | Key Consensus Safeguard |
| :--- | :--- | :--- | :--- |
| **Personal Security & Custody** | Vault Freezing, Dead Man's Switch, 2FA Multi-Device, Multi-Path Recovery | `lock-time`, `check-signature-verification`, `multi-signature`, `if-condition` | Unspendable before $\tau$; witness-hidden Taproot fallback leaves |
| **DeFi & Trustless Swaps** | Cross-Chain HTLC Atomic Swaps, Collateralized Time Escrows | `hash160` (`htlc-equal`), `lock-time`, `equalverify-checksig` | Non-aborting `OP_EQUAL` inside `expressions` (`OP_IF` safe) |
| **E-Commerce & Supply Chain** | Mediated 2-of-3 Escrow, Milestone Delivery Release | `multi-signature`, `stack-input`, `lock-time`, `hash160` | Unambiguous Priority-3 P2SH multisig & refund bounds |
| **Corporate Governance & DAO** | Threshold Board Spending, Timelocked Treasury Vesting | `multi-signature`, `lock-time`, `greater-than`, `num-equal` | `SEC-13` `ISMINE_WATCH_ONLY` prevents rogue staking contamination |
| **Gaming & Prediction Markets** | Hash-Commit-Reveal Wagers, Bounded Arithmetic Resolution | `hash160`, `add`, `sub`, `greater-than`, `bool-and` | Disabled `OP_MUL`/`OP_DIV`/`OP_LSHIFT`/`OP_RSHIFT` prevent arithmetic blowup |
| **IoT, Oracles & Mining** | Oracle Threshold Release, Dual-Track `coin-lock-miner` / `pow-miner` | `coin-lock-miner`, `pow-miner`, `check-signature-verification` | Forbidden `pow-miner` inside `expressions`; V4 `48B+96B` BLS `OP_2DROP` binding |

---

## 7. Design Trade-Offs, Formal Verification Roadmap, and Conclusion

**Intentional Design Trade-Offs and Tapscript Migration Path.** Rigorous academic transparency requires stating three architectural boundaries inherent in KristaTech `v2.1.0.0`'s implementation:

1. **Dual-Target `multi-signature` Emission (`legacy` vs. `tapscript` `OP_CHECKSIGADD`):** Because `SIGVERSION_TAPSCRIPT` disables `OP_CHECKMULTISIG` under BIP-342, `CMescal::Compile` supports `MescalCompileTarget` (root JSON `"target": "legacy" | "tapscript"`, defaulting to `LEGACY` for P2SH compatibility and automatically selecting `TAPSCRIPT` in `compilemescaltotaproot`): in `TAPSCRIPT` mode `multi-signature` emits canonical BIP-342 `<pk_1> OP_CHECKSIG [<pk_2> OP_CHECKSIGADD ...] <m> OP_NUMEQUAL` chains accepting both `32`-byte x-only Schnorr and `33/65`-byte ECDSA keys, and `CMescal::Decompile` reconstructs `"target": "tapscript"` for exact round-trip invertibility.
2. **Canonical Normalization vs. Bit-Exact Round-Tripping in `Decompile`:** Because distinct named `"basic"` labels and redundant stack markers (`drop`, trivial numeric expressions) can collapse or normalize into prioritized templates during compilation, `CMescal::Decompile` guarantees semantic equivalence ($\equiv_{\text{sem}}$) and canonical AST structure rather than bit-for-bit preservation of original identifier strings or dead `contract` dictionary labels not active in `active_contract`.
3. **Statelessness vs. Cross-Transaction Shared Mutable State:** By disabling `OP_MLOAD`..`OP_UPDATE_STATUS`, MESCAL deliberately relinquishes arbitrary global shared mutable state (such as open AMM liquidity pools with uncoordinated concurrent writers) in favor of pure UTXO determinism, bounded verification (`MAX_OPS_PER_SCRIPT = 201`), and effortless parallel validation across blocks.

**Formal Verification Roadmap.** The explicit EBNF grammar (§2.3), finite `16`-role primitive set (Table 2), and absence of backwards jumps make MESCAL an ideal target for machine-checked verification: (i) translating `CMescal::Compile` and `CMescal::Decompile` semantics into Coq or Lean 4 to machine-check **Theorems 1–2** across every role boundary condition; (ii) connecting SMT-backed symbolic execution over compiled `CScript` outputs in `VisualDesignerDialog` to verify witness non-deadlock (proving every contract possesses at least one satisfiable branch prior to funding); note that native `"target": "tapscript"` (`OP_CHECKSIGADD`) compilation and round-trip decompilation have now been realized directly in `CMescal` (`src/script/mescal.{h,cpp}`).

**Conclusion.** MESCAL demonstrates that UTXO blockchains need not choose between the auditability hazards of Turing-complete mutable VMs and the fragility of hand-crafted raw stack assembly. Through a compact declarative JSON AST bounded by global DAG step accounting (`nSteps <= 2048`), pattern-prioritized decompilation, deprecation of legacy stateful VM opcodes, BIP-141/144/341/342/350 Native SegWit Taproot-MAST encapsulation with `SIGVERSION_TAPSCRIPT` validation-weight bounds, and `SEC-13` wallet custody isolation, KristaTech `v2.1.0.0` provides a mathematically disciplined foundation for safe, verifiable smart contracts and protocol-bound mining commitments.

---

## References

[1] S. Nakamoto, "Bitcoin: A Peer-to-Peer Electronic Cash System," Whitepaper, 2008.  
[2] Bitcoin Core Developers, "BIP-16: Pay to Script Hash," *Bitcoin Improvement Proposals*, 2012.  
[3] P. Todd, "BIP-65: OP_CHECKLOCKTIMEVERIFY," *Bitcoin Improvement Proposals*, 2014.  
[4] G. Wood, "Ethereum: A Secure Decentralised Generalised Transaction Ledger," *Yellow Paper*, 2014.  
[5] N. Atzei, M. Bartoletti, and T. Cimoli, "A Survey of Attacks on Ethereum Smart Contracts (SoK)," *Proc. Principles of Security and Trust (POST)*, LNCS vol. 10204, pp. 164–186, 2017.  
[6] P. Wuille, J. Nick, and T. Ruffing, "BIP-340: Schnorr Signatures for secp256k1," *Bitcoin Improvement Proposals*, 2020.  
[7] P. Wuille, J. Nick, and A. Towns, "BIP-341: Taproot: SegWit version 1 spending rules," *Bitcoin Improvement Proposals*, 2020.  
[8] P. Wuille, J. Nick, and A. Towns, "BIP-342: Validation of Taproot Scripts," *Bitcoin Improvement Proposals*, 2020.  
[9] P. Wuille, "BIP-350: Bech32m format for v1+ witness addresses," *Bitcoin Improvement Proposals*, 2020.  
[10] P. Wuille, "BIP-146: Dealing with signature encoding malleability (LOW_S and NULLFAIL)," *Bitcoin Improvement Proposals*, 2016.  
[11] R. O'Connor, "Simplicity: A New Language for Blockchains," *Proc. ACM SIGPLAN Workshop on Programming Languages and Analysis for Security (PLAS)*, pp. 107–120, 2017.  
[12] A. Poelstra, P. Wuille, and S. Sanket, "Miniscript: Structured Bitcoin Script Composition & Static Analysis," *Blockstream Research Specification*, 2019.  
[13] M. Bartoletti and R. Zunino, "BitML: A Calculus for Bitcoin Smart Contracts," *Proc. ACM SIGSAC Conference on Computer and Communications Security (CCS)*, pp. 83–100, 2018.  
[14] KristaTech Core Contributors, *KTIP-0008: MESCAL Smart Contracts (`v1.0.0`)*, *MESCAL Architecture Reference (`doc/MESCAL.md`)*, *MESCAL Usecases (`doc/MESCAL_Usecases.md`)*, and `src/script/mescal.{h,cpp}` (`v2.1.0.0`, `PROTOCOL_VERSION = 71002`), 2026.
