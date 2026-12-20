# MESCAL: A Bounded, Stateless Declarative Smart Contract Language and Taproot Commitment Architecture for UTXO Blockchains

**Protocol Target:** KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`; consolidated 3-epoch `UpgradeIndex`: `BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`; KTIP-0008, KTIP-0013, KTIP-0015, KTIP-0016)  
**Implementation Modules:** `src/script/mescal.h`, `src/script/mescal.cpp`, `src/script/interpreter.cpp`, `src/script/sigcache.cpp`, `src/script/standard.cpp`, `src/script/ismine.cpp`, `src/rpc/rawtransaction.cpp`, `src/consensus/params.h`, `src/consensus/upgrades.cpp`, `src/consensus/tx_verify.cpp`, `src/adam/adam_election.cpp`, `src/evo/deterministicmns.cpp`, `src/evo/rewardledger.cpp`, `src/masternode-payments.cpp`  
**Document Classification:** Formal Programming Languages & Cryptographic Systems Specification

---

**Abstract**

Expressive smart contract platforms commonly sacrifice static predictability for Turing completeness, exposing consensus nodes to reentrancy, unbounded state growth, gas-estimation failures, and complex static analysis barriers. Conversely, raw stack-based UTXO scripting languages achieve deterministic validation at the expense of brittle developer ergonomics and manual stack-frame engineering. We present **MESCAL** (*Minimalistically Envisioned Smart Contract Assembling Language*), the declarative **stateless UTXO spending policy language** and **Native SegWit Taproot** commitment layer (BIP-141/143/144/173 witness segregation with `NODE_WITNESS` and `wtxid` compact blocks, BIP-340/341/342 script, and BIP-350 Bech32m output encoding, carrying key-path and script-path witnesses natively in `scriptWitness` with empty `scriptSig`) operating permanently from Block `1` (`BASE_NETWORK`, `ALWAYS_ACTIVE = 0`) in **KristaTech Core `v2.6.0.0`** (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, with zero chain reset—genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` strictly preserved). MESCAL adopts a human-auditable JSON abstract syntax tree (AST) compiled into strictly stateless, forward-branching Bitcoin-style opcodes (`CMescal::Compile`), paired with a prioritized pattern-matching decompiler (`CMescal::Decompile`) and native BIP-341/342/350 Taproot-MAST encapsulation (`compilemescaltotaproot`, requiring `1..520`-byte leaf scripts). Rather than relying solely on AST nesting depth—which remains vulnerable to exponential Directed Acyclic Graph (DAG) blowup via shared condition aliases—MESCAL enforces a global monotonic step budget (`nSteps <= 2048`) alongside a depth ceiling (`MAX_MESCAL_CONDITION_DEPTH = 32`), a `1 MB` JSON limit, a `520`-byte push cap, a `10,000`-byte output script bound, and standard bare `TX_MESCAL_CONTRACT` limits (`MAX_STANDARD_BARE_MESCAL_SIZE = 1,650`, `MAX_STANDARD_BARE_MESCAL_SIGOPS = 15`). Concurrently, KristaTech's consensus interpreter explicitly disables legacy stateful VM opcodes (`OP_MLOAD` through `OP_UPDATE_STATUS`) and unbounded arithmetic/string primitives (`OP_MUL`, `OP_DIV`, `OP_MOD`, `OP_LSHIFT`, `OP_RSHIFT`, `OP_CAT`, etc.) while enforcing `OP_CHECKTEMPLATEVERIFY` (`0xb3`) and `NULLDUMMY` under `MANDATORY_SCRIPT_VERIFY_FLAGS`, and wallet custody isolation (`SEC-13` + BIP-86 Taproot spendability in `src/script/ismine.cpp`) restricts arbitrary `TX_MESCAL_CONTRACT` outputs—and only unrecognized/watch-only `TX_WITNESS_V1_TAPROOT` outputs or raw `HaveCScript` matches—to `ISMINE_WATCH_ONLY` while returning `ISMINE_SPENDABLE` whenever `GetTaprootSpendInfo` matches an owned internal key or spendable Tapscript leaf, preserving Proof-of-Stake (PoS) and live self-renewing Proof-of-Lock (`1x–3x` PoL) integrity. We further formalize KristaTech `v2.6.0.0`'s consolidated **3-epoch `Consensus::UpgradeIndex` state machine** (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`) and **KTIP-0016 strict 3-tier role separation (`0 -> 250 -> 4,200 KRISTA`)**, under which KTDIP3 Masternodes (`4,200 KRISTA`) are excluded from the `10`-seat ADAM miner committee (`5` `250 KRISTA` `coin-lock-miner` + `5` `0 KRISTA` Free Entry `pow-miner`, pool cap `150`, mempool queue `16`, consensus `1`/block), legacy `10 KRISTA PoW-Lock` outputs are unconditionally rejected (`bad-txns-powlock-deprecated`), and `93%` net Model D rewards split **`45 / 35 / 20`** (with `M < 25` early-MN LLMQ ramp-in) through KTIP-0015's deterministic `rewarddb` (`4.20000000 KRISTA` Period 0 threshold) alongside `-5 / +5 / 0` on-chain PoSe scoring, `300s` Emergency Liveness (`nAdamEmergencyLivenessHeight = 12165`), and quorum resilience (`nAdamQuorumResilienceHeight = 16600`). We formalize MESCAL's Extended BNF grammar and operational semantics across all `16` primitive roles and conditional combinators, prove **seven formal theorems** establishing polynomial compilation bounds, partial round-trip invertibility, halting determinism, Taproot preimage binding, validation-weight soundness, `SEC-13` custody separation (with BIP-86 `GetTaprootSpendInfo` spendability), and `45/35/20` role-disjoint economic/PoSe equilibrium, and illustrate four worked contract constructions verified against `compilemescal`.

---

## 1. Introduction & Design Philosophy

Distributed ledgers face a fundamental design tension between *contractual expressiveness* and *consensus verifiability*. Account-based virtual machines (most prominently the Ethereum Virtual Machine, EVM [4]) expose global mutable storage, dynamic message calls, and Turing-complete loops metered at runtime via gas accounting. While enabling rich state machines, this paradigm renders formal pre-deployment verification undecidable in general and historically gave rise to entire vulnerability classes—reentrancy, storage-slot collisions, arithmetic overflows, and out-of-gas denial-of-service vectors [5].

Unspent Transaction Output (UTXO) blockchains, pioneered by Bitcoin [1], take an orthogonal stance: every transaction output encodes a stateless spending predicate whose satisfaction depends solely on the spending transaction context, locktime constraints, and witness data supplied at redemption time. Yet writing non-trivial covenants, multi-party escrows, time-locked recovery paths, or hash time-locked contracts (HTLCs) directly in raw stack opcodes remains error-prone, unreadable to auditors, and tightly coupled to low-level stack manipulation [2, 3].

**MESCAL** (*Minimalistically Envisioned Smart Contract Assembling Language*) resolves this trade-off in KristaTech (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, specified in KTIP-0008 [14] and aligned with KTIP-0013, KTIP-0015 [15], and KTIP-0016 [16]) under the *KISS* (*Keep It Simple, Stupid*) engineering principle. Instead of introducing mutable global state or stateful virtual machine extensions, MESCAL elevates structured predicate composition into a declarative JSON specification compiled deterministically to stateless KristaTech Script and, optionally, into privacy-preserving BIP-341 Taproot Merkle Abstract Syntax Trees (MAST) [8].

Specifically, this paper makes six technical contributions rooted directly in the `CMescal` compiler (`src/script/mescal.h`, `src/script/mescal.cpp`), consensus interpreter (`src/script/interpreter.cpp`), upgrade state machine (`src/consensus/params.h`, `src/consensus/upgrades.cpp`), wallet custody rules (`src/script/standard.cpp`, `src/script/ismine.cpp`), and KTIP-0013/0015/0016 economic/consensus layers of KristaTech `v2.6.0.0`:

1. **Formal Language Definition:** We present the complete Extended Backus–Naur Form (EBNF) grammar and typing constraints for MESCAL's four-section declarative schema (`basic`, `condition`, `contract`, `active_contract`), covering all `16` primitive `basic` roles and nested `if-condition` branching.
2. **Bounded DAG-Safe Compilation & Structural Decompilation:** We formalize KristaTech's compiler (`Algorithm 1`) and structural pattern-matching decompiler (`Algorithm 2`), proving that coupling depth ceilings (`MAX_MESCAL_CONDITION_DEPTH = 32`) with a global monotonic step counter (`++nSteps <= 2048`) prevents exponential DAG-bomb compilation attacks (**Theorem 1**), and characterizing exact vs. normalized decompilation round-trips (**Theorem 2**).
3. **Stateless Execution & Deprecation of Stateful Opcodes:** We document how KristaTech permanently disables legacy SWMP/DECENOMY stateful VM opcodes (`OP_MLOAD` through `OP_UPDATE_STATUS`) and unbounded arithmetic/string opcodes via `SCRIPT_ERR_DISABLED_OPCODE`, guaranteeing finite execution (**Theorem 3**).
4. **Taproot MAST Binding, Dual-Scheme Tapscript Validation & 3-Epoch State Machine:** We formalize `compilemescaltotaproot` (**Algorithm 3**), lexicographical `ComputeTapBranchHash` commitments (**Theorem 4**), `SIGVERSION_TAPSCRIPT` dual-scheme validation (`32`-byte BIP-340 Schnorr with domain-`'S'` SigCache + `33/65`-byte ECDSA, linear validation-weight accounting, **Theorem 5**), and the consolidated **3-epoch `Consensus::UpgradeIndex` state machine** (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`), which absorbs 15/19 historical legacy flags with zero chain reset.
5. **Custody Separation (`SEC-13`) & KTIP-0016 3-Tier Role Bindings:** We analyze `SEC-13` wallet isolation alongside BIP-86 Taproot spendability (`IsMine` returns `ISMINE_SPENDABLE` when `keystore.GetTaprootSpendInfo` matches an owned internal key or spendable Tapscript leaf, falling back to `ISMINE_WATCH_ONLY` only for unrecognized/watch-only `TX_WITNESS_V1_TAPROOT` outputs, raw `HaveCScript` matches, and general `TX_MESCAL_CONTRACT` scripts, vs. canonical `TX_CLTV_TIMELOCK` PoS/PoL staking, **Theorem 6**), along with MESCAL's protocol-level registration templates (`coin-lock-miner` for `250 KRISTA` and `pow-miner` / `MatchPoWLockRegistration` restricted solely to `0 KRISTA` Free Entry with `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` prefixes under `BASE_NETWORK`, while `10 KRISTA PoW-Lock` is unconditionally rejected with `"bad-txns-powlock-deprecated"`).
6. **`45 / 35 / 20` Incentive Equilibrium, `rewarddb` Deferred Settlement & PoSe Soundness:** We formalize KTIP-0016's strict non-MN `10`-seat ADAM committee (`5` Coin-Lock + `5` Free Entry, quorum enforcement & lag-1 `"KTLQ"` at `202+` Mainnet / `201+` Testnet & Regtest), Masternode exclusivity (`LLMQ` `5 -> 9 -> 11 -> 15`, Passive MN, PoBLS Coordinator, KTIP-0013 `0xfffffffd` payout parity), `45 / 35 / 20` Model D net payout equations (`17.00 KRISTA` gross / `15.81 KRISTA` net after `7%` stateless `240`-block epoch Base Treasury, with `M < 25` early-MN LLMQ ramp-in), KTIP-0015 `rewarddb` deferred settlement (`4.20000000 KRISTA` flush threshold), and `-5 / +5 / 0` on-chain PoSe scoring (**Theorem 7**), followed by four worked contract specifications.

---

## 2. Threat Model, Language Architecture, and Formal Grammar

### 2.1 Execution Model, Threat Model, and Stateless Guarantees

We consider a public Byzantine consensus network governed by partial synchrony where mutually untrusted participants author, broadcast, compile, decompile, and spend UTXO locking scripts verified by full nodes. An adversary $\mathcal{A}$ may attempt five classes of attacks against the scripting and registration layers:

- **Compiler Denial-of-Service (DAG Bombs & Memory Exhaustion):** Submitting malformed, deeply nested, or combinatorially aliasing JSON definitions to RPC or UI compiler endpoints to induce stack overflow, exponential AST traversal time, or memory exhaustion.
- **Consensus Interpreter DoS (Quadratic/Exponential Verification):** Crafting scripts containing excessive signature checks, unrestrained loop structures, or oversized stack pushes to stall block validation.
- **Malleability & Preimage/Collision Equivocation:** Mutating witness encodings (`NULLFAIL` violations), substituting spending conditions in a Merkle tree, or exploiting cross-context signature replay.
- **Wallet Accounting & Stake Conflation (`SEC-13`):** Sending adversarial covenant outputs (Taproot or custom scripts whose spendability depends on unverified third-party preimages or conditions) to a victim validator wallet to inflate perceived spendable balance or trigger invalid PoS coinstake construction.
- **Protocol Registration & Role-Boundary Spoofing (`KTIP-0016`):** Injecting deprecated `10 KRISTA` non-zero `pow-miner` payloads, hiding PoW registration scripts inside unexecuted `if-condition` branches, or attempting to dual-enroll a `4,200 KRISTA` Masternode inside `vAdamMiners` or hijack BLS committee seats without valid Proof-of-Possession.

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
MescalDoc     ::= "{" [ TargetSection "," ] [ BasicSection "," ] [ CondSection "," ]
                      [ ContractSection "," ] [ ActiveSection ] "}"
TargetSection ::= '"target"' ":" ( '"legacy"' | '"tapscript"' )
BasicSection  ::= '"basic"' ":" "{" [ BasicBinding { "," BasicBinding } ] "}"
BasicBinding  ::= Ident ":" BasicObj
CondSection   ::= '"condition"' ":" "{" [ CondBinding { "," CondBinding } ] "}"
CondBinding   ::= Ident ":" CondObj
ContractSection ::= '"contract"' ":" "{" [ ContractBind { "," ContractBind } ] "}"
ContractBind  ::= Ident ":" "{" [ '"description"' ":" String "," ]
                      '"actions"' ":" "[" ActionRef { "," ActionRef } "]" "}"
ActiveSection ::= '"active_contract"' ":" Ident

ActionRef     ::= "{" '"type"' ":" '"basic"' "," '"name"' ":" Ident [ "," InlineBasicBody ] "}"
                | "{" '"type"' ":" '"condition"' "," '"name"' ":" Ident [ "," InlineCondBody ] "}"

CondObj       ::= "{" '"role"' ":" '"if-condition"' ","
                      '"expressions"' ":" "[" ExprItem { "," ExprItem } "]" ","
                      '"true"' ":" "[" [ ActionRef { "," ActionRef } ] "]"
                      [ "," '"false"' ":" "[" [ ActionRef { "," ActionRef } ] "]" ] "}"
                  (* Semantic constraint: at least one of "true" or "false" must be non-empty *)

ExprItem      ::= "{" '"type"' ":" '"basic"' "," '"name"' ":" Ident [ "," InlineBasicBody ] "}"
                  (* Contextual constraint: forbids nested conditions, lock-time, drop,
                     coin-lock-miner, pow-miner, and verify=true; allows stack-input;
                     restricts hash160 to "mode": "htlc-equal" or input name/type "hash160" *)

BasicObj      ::= Hash160Obj | CheckSigObj | EqualVerifySigObj | NumberObj
                | MultiSigObj | LockTimeObj | BinaryArithLogicObj | DropObj
                | CoinLockMinerObj | PowMinerObj | StackInputObj

Hash160Obj    ::= "{" '"role"' ":" '"hash160"'
                      [ "," '"mode"' ":" ( '"htlc-equal"' | '"hash-equalverify"' ) ] ","
                      '"inputs"' ":" "[" HashInputObj "]" "}"
CheckSigObj   ::= "{" '"role"' ":" '"check-signature-verification"' ","
                      [ '"verify"' ":" Boolean "," ]
                      '"inputs"' ":" "[" PubkeyInputObj "]" "}"
EqualVerifySigObj ::= "{" '"role"' ":" '"equalverify-checksig"' ","
                          '"inputs"' ":" "[" Hash20InputObj "]" "}"
NumberObj     ::= "{" '"role"' ":" '"number"' ","
                      '"inputs"' ":" "[" Int32CScriptNumInputObj "]" "}"
MultiSigObj   ::= "{" '"role"' ":" '"multi-signature"' ","
                      '"inputs"' ":" "[" MInputObj "," NInputObj "," SigsInputObj "]" "}"
                  (* MInputObj: name="m", NInputObj: name="n", SigsInputObj: name="Signatures"; 1 <= m <= n <= 20 *)
LockTimeObj   ::= "{" '"role"' ":" '"lock-time"' ","
                      '"inputs"' ":" "[" Uint32InputObj "]" "}"
BinaryArithLogicObj ::= "{" '"role"' ":" ( '"add"' | '"sub"' | '"bool-and"' | '"bool-or"'
                                         | '"num-equal"' | '"greater-than"' ) "}"
DropObj       ::= "{" '"role"' ":" '"drop"' "}"
CoinLockMinerObj ::= "{" '"role"' ":" '"coin-lock-miner"' ","
                         '"inputs"' ":" "[" Hex33Input "," Uint32Input "," Hex20Input "]" "}"
PowMinerObj   ::= "{" '"role"' ":" '"pow-miner"' ","
                      '"inputs"' ":" "[" Hex1To520Input "," Hex32Input "," Hex33Input ","
                      Uint32Input "," Hex20Input "]" "}"
StackInputObj ::= "{" '"role"' ":" '"stack-input"' "}"
```

**Table 1.** *Architectural Comparison across Stateful VM Scripting, Raw Stack Scripting, and MESCAL.*

| Architectural Dimension | Account-Based Stateful VMs (e.g., EVM) | Raw Bitcoin-Style Stack Script | MESCAL (`v2.6.0.0` / KTIP-0008, KTIP-0016) |
| :--- | :--- | :--- | :--- |
| **State Paradigm** | Global persistent mutable storage (`SLOAD`/`SSTORE`) | Stateless UTXO spending predicate | Stateless UTXO spending predicate (stateful opcodes disabled; Block `1+` under `BASE_NETWORK`) |
| **Control Flow** | Dynamic jumps, loops, cross-contract calls | Forward `OP_IF`/`OP_ELSE`/`OP_ENDIF` | Structured `if-condition` AST over forward `OP_IF`/`OP_ELSE`/`OP_ENDIF` |
| **Termination & Complexity** | Undecidable in general; runtime gas metering | Guaranteed halting ($O(\lvert\text{script}\rvert)$ ops) | Guaranteed halting + compile-time DAG bound (`nSteps <= 2048`) |
| **Static Auditability** | Low; dynamic call targets & storage aliasing | Moderate; raw opcodes obscure intent | High; named declarative roles + Taproot script-leaf isolation |
| **Decompilation / Inspection** | Heuristic bytecode disassembly | Direct opcode dump | Pattern-prioritized structural reconstruction (`CMescal::Decompile`) |
| **Privacy & Size Scaling** | Public execution trace and contract code | Full policy revealed in `scriptPubKey`/P2SH | Unexecuted branches hidden in BIP-341 Taproot MAST leaves |
| **Consensus Key / Stake Safety** | Arbitrary contract call risks wallet state | Dependent on manual `IsMine` heuristics | Explicit `SEC-13` `ISMINE_WATCH_ONLY` quarantine + `bad-txns-powlock-deprecated` guard |

---

## 3. Compiler, Decompiler, and Operational Semantics

### 3.1 Opcode Primitive Mapping and Contextual Typing

The MESCAL compiler translates each `basic` role $\rho \in \mathcal{R}_{\text{basic}}$ deterministically into canonical stack operations while enforcing domain checks (byte widths, compressed vs. uncompressed vs. x-only public key sizes, 32-bit locktime bounds, and context flags `inConditionExpr`). Let $\langle x \rangle$ denote minimal pushdata encoding in `CScript`, $\mathbb{B}_{k}$ the set of $k$-byte sequences, and $\mathbb{U}_{32} = [0, 2^{32}-1]$. Every primitive emits a self-contained opcode fragment whose stack transition and contextual legality are fixed as cataloged in Table 2.

**Table 2.** *Complete MESCAL Primitive-to-Opcode Semantics and Contextual Constraints (`src/script/mescal.cpp`). Every parameterized role reads its typed `"value"` operand(s) from the JSON `"inputs"` array.*

| # | Role Identifier | `"inputs"` Entries & Optional Fields | Emitted `CScript` Bytecode Sequence | Contextual & Domain Constraints |
| :-: | :--- | :--- | :--- | :--- |
| **1** | `hash160` | `inputs[0].value` (`raw` or `h20`), optional `"mode"` (`"htlc-equal"` / `"hash-equalverify"`) or `inputs[0].name/type == "hash160"` | Default: `<data> OP_HASH160`<br>`htlc-equal`: `OP_HASH160 <h20> OP_EQUAL`<br>`hash-equalverify`: `OP_HASH160 <h20> OP_EQUALVERIFY` | `rawData.size() <= 520` B; `h20` $\in \mathbb{B}_{20}$; **inside `expressions`, `htlc-equal` (`OP_EQUAL`) is required** |
| **2** | `check-signature-verification` | `inputs[0].value` (`pk`), optional `"verify"` (bool, default `!inConditionExpr`) | `verify=true`: `<pk> OP_CHECKSIGVERIFY`<br>`verify=false`: `<pk> OP_CHECKSIG` | `pk` $\in \mathbb{B}_{33} \cup \mathbb{B}_{65}$ (`legacy`), plus $\mathbb{B}_{32}$ x-only Schnorr under `"target": "tapscript"`; `verify=true` forbidden inside `expressions` |
| **3** | `equalverify-checksig` | `inputs[0].value` (`h20`) | `OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG` | `h20` $\in \mathbb{B}_{20}$; canonical P2PKH spending suffix |
| **4** | `number` | `inputs[0].value` (integer) | `<val>` (`CScriptNum`) | Signed 4-byte `CScriptNum` range `[-2147483647, 2147483647]` pushed with minimal script encoding |
| **5** | `multi-signature` | `inputs`: `"m"` ($m$), `"n"` ($n$), `"Signatures"` ($[pk_1,\dots,pk_n]$) | `legacy`: `<m> <pk_1> ... <pk_n> <n> OP_CHECKMULTISIG`<br>`tapscript`: `<pk_1> OP_CHECKSIG [<pk_2> OP_CHECKSIGADD ...] <m> OP_NUMEQUAL` | $1 \le m \le n \le 20$; `legacy`: $\mathbb{B}_{33} \cup \mathbb{B}_{65}$; `tapscript` / `compilemescaltotaproot`: $\mathbb{B}_{32} \cup \mathbb{B}_{33} \cup \mathbb{B}_{65}$ |
| **6** | `lock-time` | `inputs[0].value` ($\tau$) | `<tau> OP_CHECKLOCKTIMEVERIFY OP_DROP` | $0 \le \tau \le 4294967295$ (`0xFFFFFFFF`); block height if $\tau < 500{,}000{,}000$, UNIX timestamp otherwise (`BIP65` under `UPGRADE_MODELD = 200`); forbidden inside `expressions` |
| **7** | `add` | None | `OP_ADD` | Pops two script numbers $a, b$; pushes $a + b$ |
| **8** | `sub` | None | `OP_SUB` | Pops two script numbers $a, b$; pushes $a - b$ |
| **9** | `bool-and` | None | `OP_BOOLAND` | Pops $a, b$; pushes `1` iff $a \ne 0 \land b \ne 0$, else `0` |
| **10** | `bool-or` | None | `OP_BOOLOR` | Pops $a, b$; pushes `1` iff $a \ne 0 \lor b \ne 0$, else `0` |
| **11** | `num-equal` | None | `OP_NUMEQUAL` | Pops $a, b$; pushes `1` iff $a = b$, else `0` |
| **12** | `greater-than` | None | `OP_GREATERTHAN` | Pops $a, b$; pushes `1` iff $a > b$, else `0` |
| **13** | `drop` | None | `OP_DROP` | Discards top stack item; forbidden inside `expressions` |
| **14** | `coin-lock-miner` | `inputs[0..2].value`: `[pk, tau, h20]` | `<pk> OP_DROP <tau> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG` | `pk` $\in \mathbb{B}_{33}$ (strictly compressed); $\tau \in \mathbb{U}_{32}$; `h20` $\in \mathbb{B}_{20}$; forbidden inside `expressions`; `BASE_NETWORK` prepends `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` on-chain (`250 KRISTA` Tier 2, `5` ADAM seats / `17.5%` base net pool) |
| **15** | `pow-miner` | `inputs[0..4].value`: `[nonce, challenge, pk, tau, h20]` | `<nonce> <challenge> <pk> OP_DROP OP_DROP OP_DROP <tau> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG` | `nonce` even hex $1..520$ B (`4` B in consensus); `challenge` $\in \mathbb{B}_{32}$; `pk` $\in \mathbb{B}_{33}$; **forbidden inside `expressions`**; under KTIP-0016, `MatchPoWLockRegistration` + `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` is **restricted solely to `0 KRISTA` Free Entry** (`0x01:0` sentinel, `5` seats / `17.5%` base net pool, cap `150`, mempool queue `16`, consensus `1`/blk); non-zero (`10 KRISTA`) outputs rejected (`bad-txns-powlock-deprecated`) |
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

## 4. Consensus Execution, Upgrade State Machine, Stateful Opcode Deprecation, and Taproot Integration

### 4.1 Mandatory Consensus Flags and Stateful Opcode Deprecation

During block validation and mempool acceptance under `Consensus::BASE_NETWORK` (`ALWAYS_ACTIVE = 0`, active permanently from `nHeight >= 1`), KristaTech `v2.6.0.0` (`PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, `src/script/interpreter.cpp`, `src/script/standard.h`, `src/policy/policy.h`) enforces strict mandatory script verification flags:

$$\texttt{MANDATORY\_SCRIPT\_VERIFY\_FLAGS} = \texttt{P2SH} \;\|\; \texttt{DERSIG} \;\|\; \texttt{WITNESS} \;\|\; \texttt{NULLDUMMY} \;\|\; \texttt{TAPROOT} \;\|\; \texttt{TAPROOT\_BIP341} \;\|\; \texttt{CHECKTEMPLATEVERIFY}$$

Earlier experimental forks (SWMP/DECENOMY lineage) defined stateful virtual-machine opcodes intended for on-chain contract memory and storage mutation: `OP_MLOAD`, `OP_MSTORE`, `OP_SLOAD`, `OP_SSTORE`, `OP_PUBLISH`, `OP_RUN`, and `OP_UPDATE_STATUS`. KristaTech `v2.6.0.0` explicitly isolates and disables all seven stateful opcodes alongside arithmetic and string instructions historically disabled in Bitcoin (`OP_CAT`, `OP_SUBSTR`, `OP_LEFT`, `OP_RIGHT`, `OP_INVERT`, `OP_AND`, `OP_OR`, `OP_XOR`, `OP_2MUL`, `OP_2DIV`, `OP_MUL`, `OP_DIV`, `OP_MOD`, `OP_LSHIFT`, `OP_RSHIFT`) inside `EvalScript`, returning `SCRIPT_ERR_DISABLED_OPCODE` immediately upon opcode decode—even within unexecuted `OP_IF` branches where consensus requires disabled-opcode sanitization—while enforcing `OP_CHECKTEMPLATEVERIFY` (`0xb3`, KTIP-0013 / BIP-119) for trustless shared masternode payout covenants.

**Theorem 3 (Guaranteed Halting and Bounded Execution Complexity in `EvalScript`).** *Every `CScript` accepted as valid under `MANDATORY_SCRIPT_VERIFY_FLAGS` (whether compiled by MESCAL or constructed directly) halts in finite deterministic steps bounded linearly in bytecode length ($O(\lvert\text{script}\rvert)$ opcodes with $\le 201$ non-push opcodes per script under `MAX_OPS_PER_SCRIPT` in non-Tapscript evaluation, or linear witness-byte weight under `SIGVERSION_TAPSCRIPT`) and never mutates persistent state beyond spending the UTXO itself.*

*Proof Sketch.* Because Bitcoin-derived `EvalScript` scans the instruction pointer `pc` strictly forward from `begin()` to `end()` (conditional `OP_IF`/`OP_ELSE`/`OP_ENDIF` skips inactive sub-blocks strictly forward), the instruction counter executes each byte position at most once: $|\text{steps}| \le \lvert\text{script}\rvert \le \texttt{MAX\_SCRIPT\_SIZE} = 10{,}000$ (enforced directly in `EvalScript` for legacy/v0 scripts and via witness weight in Tapscript). Non-push opcodes are capped at `MAX_OPS_PER_SCRIPT = 201` (outside `SIGVERSION_TAPSCRIPT`), element byte widths at `MAX_SCRIPT_ELEMENT_SIZE = 520`, and legacy P2SH sigops at `MAX_P2SH_SIGOPS = 15`. Because all seven state-mutating opcodes (`OP_MLOAD`, `OP_MSTORE`, `OP_SLOAD`, `OP_SSTORE`, `OP_PUBLISH`, `OP_RUN`, `OP_UPDATE_STATUS`) and nonlinear/string expansion opcodes (`OP_LSHIFT`, `OP_RSHIFT`, `OP_MUL`, `OP_DIV`, `OP_MOD`, `OP_CAT`, etc.) unconditionally abort with `SCRIPT_ERR_DISABLED_OPCODE`, zero loop, recursion, heap, or global-state amplification paths remain in `EvalScript`. $\blacksquare$

### 4.2 BIP-341 MAST Commitments, BIP-350 Bech32m, and `compilemescaltotaproot`

Exposing complex multi-clause contracts directly on-chain degrades both privacy and blockspace efficiency: unused fallback clauses (e.g., timelocked inheritance paths or mediator overrides) are unnecessarily broadcast even during cooperative execution. To overcome this, KristaTech enforces **Native SegWit Taproot** permanently from Block `1` (`nHeight >= 1`) under **`Consensus::BASE_NETWORK`** (`ALWAYS_ACTIVE = 0` in `v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`; historically introduced in `v2.1.0.0` / `71002` under the legacy `UPGRADE_SEGWIT` gate)—combining BIP-141/143/144/173 witness segregation (`NODE_WITNESS`, `wtxid` compact blocks), BIP-341 key tweaking, and BIP-350 Bech32m `OP_1 <Q_x>` output encoding (`TX_WITNESS_V1_TAPROOT`, with empty `scriptSig` and key-path/script-path proofs transported natively in `scriptWitness`)—via the `compilemescaltotaproot` RPC primitive (`src/rpc/rawtransaction.cpp`, `doc/ktips/KTIP-0008_MESCAL.md`).

Given a compiled MESCAL leaf script $S$ (`1 <= |S| <= MAX_SCRIPT_ELEMENT_SIZE (520)` bytes in `compilemescaltotaproot`, with `OP_CHECKMULTISIG`/`OP_CHECKMULTISIGVERIFY` disallowed in Tapscript) and a 32-byte x-only internal public key $P \in \mathbb{B}_{32}$ (defaulting to a NUMS (*Nothing Up My Sleeve*) unspendable point or cooperative MuSig/Schnorr aggregate key), BIP-341 domain-separated tagged hashes `TaggedHash(tag, m) = SHA256(SHA256(tag) || SHA256(tag) || m)` construct the single-leaf RPC commitment (and generalize recursively to multi-leaf MAST trees via lexicographical `ComputeTapBranchHash`) as formalized in Algorithm 3:

```text
Algorithm 3: MESCAL-to-Taproot MAST Compilation (compilemescaltotaproot)
Input : MESCAL specification JSON string jsonStr (single-leaf RPC; generalized recursively for policy leaves L_1..L_k),
        32-byte x-only internal public key hex internalPubKey
Output: { address (Bech32m), scriptPubKey (OP_1 <Q_x>), leafScript, controlBlock }

1.  For single-leaf RPC compilemescaltotaproot (or each leaf j ∈ {1..k}):
      S_j ← CMescal::Compile(jsonStr_j, err, TAPSCRIPT)   // BIP-342 OP_CHECKSIGADD + Algorithm 1 bounds
      Assert 1 <= |S_j| <= MAX_SCRIPT_ELEMENT_SIZE (520) and no OP_CHECKMULTISIG{,VERIFY}
      h_j ← TaggedHash("TapLeaf", 0xc0 || CompactSize(|S_j|) || S_j)
2.  Compute leaf/Merkle root M (for k = 1 in compilemescaltotaproot, M = h_1; for k > 1, binary Merkle tree):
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
7.  Return Bech32m address, scriptPubKey hex, compiled leafScript S_1 hex,
    and 33-byte controlBlock (0xc0 | parityBit) || P_x (plus any Merkle path siblings when k > 1).
```

### 4.3 `SIGVERSION_TAPSCRIPT` Validation, Dual Signatures, and Validation Weight Budget

When a `TX_WITNESS_V1_TAPROOT` output is spent via the **key path**, the `scriptWitness` supplies a single `64`-byte (or `65`-byte with explicit sighash suffix) BIP-340 Schnorr signature validated directly against output key $Q_x$ (zero script bytes revealed on-chain). When spent via a **script path**, `VerifyWitnessProgram` validates the BIP-341 control block membership proof against $Q_x$ and invokes `ExecuteWitnessScript` in `SIGVERSION_TAPSCRIPT` (BIP-342) with empty `scriptSig` (`SCRIPT_ERR_WITNESS_MALLEATED` if non-empty).

KristaTech's `SIGVERSION_TAPSCRIPT` implementation (`src/script/interpreter.cpp`, `src/script/sigcache.cpp`) enforces four consensus mechanics summarized alongside protocol parameters in Table 3:

1. **Dual-Signature Cryptographic Support with Strict Context Separation:** While native Tapscript transactions employ `32`-byte x-only BIP-340 Schnorr keys verified through `SignatureCache` with explicit domain byte `'S'` (preventing hash collisions against legacy ECDSA domain entries in the unified verification cache), `EvalScript` in `SIGVERSION_TAPSCRIPT` also verifies `33`/`65`-byte ECDSA public keys when present inside MESCAL leaves using the strict BIP-341 Tapscript sighash (`SignatureHashTaproot`, committing to all input amounts, scriptPubKeys, tapleaf hash, `key_version = 0x00`, and `codesep_pos`), enabling existing secp256k1 ECDSA MESCAL contracts to wrap directly inside Taproot leaves without key rotation.
2. **Replacement of `OP_CHECKMULTISIG` by `OP_CHECKSIGADD` (`0xba`):** Following BIP-342, legacy `OP_CHECKMULTISIG` and `OP_CHECKMULTISIGVERIFY` are **disabled inside `SIGVERSION_TAPSCRIPT`** (`SCRIPT_ERR_TAPSCRIPT_CHECKMULTISIG`); instead, Tapscript exposes `OP_CHECKSIGADD` (`0xba`), which pops `(sig, n, pubkey)` and pushes `n + 1` on non-empty valid signature or `n` on empty signature (enforcing `NULLFAIL` on any non-empty invalid signature).
3. **Witness-Proportional Validation Weight Budget:** Inside `SIGVERSION_TAPSCRIPT`, legacy `MAX_OPS_PER_SCRIPT` and global sigop limits yield to BIP-342's witness-scaled validation weight budget initialized at `nValidationWeightBudget = 50 + (int64_t)::GetSerializeSize(witness.stack, SER_NETWORK, PROTOCOL_VERSION)` (in `VerifyWitnessProgram`), deducting `50` weight units per non-empty signature evaluated across `OP_CHECKSIG`, `OP_CHECKSIGVERIFY`, and `OP_CHECKSIGADD`. Exceeding the budget (`nValidationWeightBudget < 0`) immediately fails script validation (`SCRIPT_ERR_TAPSCRIPT_VALIDATION_WEIGHT`).
4. **Mandatory `NULLFAIL` Non-Malleability:** Any non-empty signature failing verification immediately aborts script evaluation (`SCRIPT_ERR_SIG_NULLFAIL`) rather than returning `false`, thwarting third-party signature bit-flipping malleability inside failed multi-branch attempts.

**Table 3.** *Taproot, Tapscript, and Consensus Verification Parameters in KristaTech `v2.6.0.0` (`PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`).*

| Consensus Parameter / Mechanism | Exact Constant / Behavior | Source Location / Standard | Security Role |
| :--- | :--- | :--- | :--- |
| **Mandatory Script Flags** | `P2SH \| DERSIG \| WITNESS \| NULLDUMMY \| TAPROOT \| TAPROOT_BIP341 \| CHECKTEMPLATEVERIFY` | `src/script/standard.h`, `src/script/interpreter.cpp` | Enforces Native SegWit (BIP-141/341) Taproot, `SIGVERSION_TAPSCRIPT`, `NULLDUMMY`, `OP_CHECKTEMPLATEVERIFY` (`0xb3`), & strict DER from Block `1` (`BASE_NETWORK`) |
| **Disabled VM Opcodes** | `OP_MLOAD`..`OP_UPDATE_STATUS`, `OP_MUL`, `OP_DIV`, `OP_MOD`, `OP_LSHIFT`, `OP_RSHIFT`, `OP_CAT`..`OP_2DIV` | `src/script/interpreter.cpp` | `SCRIPT_ERR_DISABLED_OPCODE`; guarantees stateless UTXO determinism |
| **Bech32 / Bech32m Encoding** | `BECH32` (`1`) / `BECH32M` (`0x2bc830a3`); HRPs `kt` / `tk` / `ktrt` | `src/bech32.cpp`, BIP-173, BIP-350 | Encodes SegWit v0 (`kt1q...`) & Taproot v1 (`kt1p...`), detecting up to 4 substitution errors |
| **Tapscript Leaf Version** | `0xc0` (`TAPROOT_LEAF_TAPSCRIPT`) | `src/script/interpreter.cpp`, BIP-341 | Domain separation of TapLeaf hash (`TaggedHash("TapLeaf", ...)`) |
| **SigCache Schnorr Isolation** | Explicit domain tag `'S'` in cache tuple | `src/script/sigcache.cpp` | Prevents ECDSA vs. BIP-340 Schnorr cache entry collision |
| **Tapscript Validation Budget** | `nValidationWeightBudget = 50 + ::GetSerializeSize(witness.stack, SER_NETWORK, PROTOCOL_VERSION)`, cost `50` / non-empty sig | `src/script/interpreter.cpp`, BIP-342 | Caps signature verification CPU cost strictly linearly in serialized witness bytes |
| **Tapscript Multisig Primitive** | `OP_CHECKSIGADD = 0xba` (`OP_CHECKMULTISIG` yields `SCRIPT_ERR_TAPSCRIPT_CHECKMULTISIG`) | `src/script/script.h`, `src/script/interpreter.cpp`, BIP-342 | Enables batch-verifiable threshold signing without dummy elements |
| **Transaction / Script Bounds** | `MAX_SCRIPT_SIZE = 10,000`, `MAX_OPS_PER_SCRIPT = 201`, `MAX_SCRIPT_ELEMENT_SIZE = 520`, `MAX_STANDARD_BARE_MESCAL_SIZE = 1,650`, `MAX_STANDARD_BARE_MESCAL_SIGOPS = 15`, `MAX_P2SH_SIGOPS = 15`, `MAX_STANDARD_TX_WEIGHT = 600,000` | `src/script/script.h`, `src/script/standard.h`, `src/policy/policy.h` | Prevents parser, stack, witness-weight, bare-script, and legacy sigop resource exhaustion |

**Theorem 4 (Preimage Resistance of Lexicographical MAST Commitments and Witness Binding Soundness).** *Assume SHA-256 is collision-resistant and discrete logarithm is hard in `secp256k1` of prime order $n$. For a Bech32m output `OP_1 <Q_x>` derived via Algorithm 3 from internal key $P$ and MAST root $M$: (i) the adversary cannot construct two distinct valid MESCAL leaf scripts $S \ne S'$ or distinct control blocks validating against the same $(P, M)$ commitment without violating SHA-256 collision resistance; and (ii) ordering sibling branch hashes via `ComputeTapBranchHash(a, b) = TaggedHash("TapBranch", min(a, b) || max(a, b))` eliminates left/right sibling-swap ambiguity across distributed verifiers.*

*Proof Sketch.* (i) Suppose an adversary produces $S' \ne S$ accompanied by a control block $(c', P', \pi')$ yielding identical tweaked output key $Q_x = x(P + tG) = x(P' + t'G)$. Under BIP-341, either $P' \neq P$ implies $P' - P = (t - t')G$ where $t = H_{\text{TapTweak}}(P \parallel M)$ and $t' = H_{\text{TapTweak}}(P' \parallel M')$ (yielding a discrete-log break or hash-chosen trapdoor), or $P' = P$ forces $t' \equiv t \pmod n$ and thus a collision in `TapTweak`, `TapBranch`, or prefix-delimited `TapLeaf` (`0xc0 || CompactSize(|S|) || S`). CompactSize framing prevents length-extension ambiguity between $S$ and $S'$. (ii) Lexicographical sorting ensures $\texttt{ComputeTapBranchHash}(a, b) = \texttt{ComputeTapBranchHash}(b, a)$, so control blocks encode only unordered sibling hashes along the root path, reducing proof size to $32 \cdot \lceil \log_2 k \rceil$ bytes and preventing serialization disagreement across nodes. $\blacksquare$

**Theorem 5 (Validation Weight Linear Upper Bound and `NULLFAIL` Non-Malleability).** *During execution of any Tapscript leaf under `SIGVERSION_TAPSCRIPT`, the total number of non-empty cryptographic signature checks executed across `OP_CHECKSIG`, `OP_CHECKSIGVERIFY`, and `OP_CHECKSIGADD` never exceeds $\lfloor (50 + \lvert\text{witness}\rvert_{\text{ser}}) / 50 \rfloor$, and no witness satisfying a valid script can have a checked non-empty signature replaced by an invalid non-empty byte string to yield an alternative valid witness.*

*Proof Sketch.* By construction in `VerifyWitnessProgram`, `nValidationWeightBudget` starts at $50 + \lvert\text{witness}\rvert_{\text{ser}}$ (`GetSerializeSize(witness.stack, SER_NETWORK, PROTOCOL_VERSION)`) and decrements by exactly $50$ whenever a non-empty signature argument reaches signature verification in `OP_CHECKSIG`, `OP_CHECKSIGVERIFY`, or `OP_CHECKSIGADD`; if `nValidationWeightBudget < 0`, `EvalScript` fails immediately (`SCRIPT_ERR_TAPSCRIPT_VALIDATION_WEIGHT`). Hence $50 \cdot N_{\text{sig}} \le 50 + \lvert\text{witness}\rvert_{\text{ser}}$, bounding costly elliptic-curve verifications strictly linearly in supplied witness payload bytes. Moreover, because `NULLFAIL` is unconditionally active in `SIGVERSION_TAPSCRIPT`, passing a non-empty invalid signature aborts the entire script execution (rather than pushing `OP_FALSE` onto the stack), precluding third-party witness mutation inside conditional branches that inspect signature validity booleans. $\blacksquare$

### 4.4 Consolidated 3-Epoch `Consensus::UpgradeIndex` State Machine (`v2.6.0.0`)

Because MESCAL locktimes (`BIP65` CLTV), Taproot validation, miner registration scripts (`coin-lock-miner`, `pow-miner`), and PoS coinstake separation depend directly on network-upgrade gating, KristaTech `v2.6.0.0` (`PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, KTIP-0016 [16]) replaces fragmented legacy upgrade gates with a deterministic **3-epoch `Consensus::UpgradeIndex` state machine** (`src/consensus/params.h`, `src/consensus/upgrades.cpp`, `src/chainparams.cpp`) while maintaining **zero chain reset** (Genesis hash, `pszTimestamp`, `pchMessageStart`, and `strTreasuryPubKey` strictly unchanged).

For any upgrade index $\iota \in \mathcal{I} = \{\texttt{BASE\_NETWORK}, \texttt{UPGRADE\_MODELD}, \texttt{UPGRADE\_TESTDUMMY}\}$ with configured activation height $h_\iota \in \mathbb{Z}_{\ge 0} \cup \{-1\}$ (`ALWAYS_ACTIVE = 0`, `NO_ACTIVATION_HEIGHT = -1`) and block height $H \ge 0$, `NetworkUpgradeState` defines the deterministic transition map:

$$\mathcal{S}_{\text{up}}(H, \iota) = \begin{cases} \texttt{UPGRADE\_DISABLED}, & \text{if } h_\iota = -1, \\ \texttt{UPGRADE\_ACTIVE}, & \text{if } h_\iota \ge 0 \land H \ge h_\iota, \\ \texttt{UPGRADE\_PENDING}, & \text{if } h_\iota \ge 0 \land H < h_\iota. \end{cases}$$

Additionally, lag-1 `"KTLQ"` LLMQ quorum receipts bind block $H$ to the block-$H-1$ quorum signature (`IsLlmqReceiptRequired`) under the derived lag-1 predicate:

$$\text{Active}_{\text{KTLQ}}(H) \iff \text{IsModelDActive}(H - 1) \land \big(|\mathcal{M}_{H-2}| \ge 5\big) \land \big(\text{RegTest} \lor (H - 1) > h_{\text{enforce}}\big)$$

under which `IsLlmqReceiptRequired` triggers via `IsModelDActive(nHeight - 1)` when $|\mathcal{M}_{H-2}| \ge 5$—activating lag-1 `"KTLQ"` receipts at **`201+`** on Testnet/Regtest (where $h_{\text{enforce}} = 0$) and at **`202+`** on Mainnet (where `nPrevHeight >` $h_{\text{enforce}} = \texttt{nAdamQuorumEnforcementHeight} = 200$), while `nTreasuryGovernanceStartHeight = 200` (`100` on Regtest). Table 4 summarizes the complete 3-epoch layout.

**Table 4.** *Consolidated 3-Epoch `Consensus::UpgradeIndex` State Machine in KristaTech `v2.6.0.0` (`PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`).*

| `UpgradeIndex` Enum | `"strName"` | Activation Height (`MN` / `TN` / `RT`) | Consolidated Consensus & Scripting Rules |
| :--- | :--- | :--- | :--- |
| **`BASE_NETWORK`** | `"Base"` | `ALWAYS_ACTIVE = 0` (`nHeight >= 1` rules) | Base network + permanent Block-1 rules: Native SegWit/Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` compact blocks), `OP_CHECKTEMPLATEVERIFY` (`0xb3`) & `NULLDUMMY` in `MANDATORY_SCRIPT_VERIFY_FLAGS`, bare MESCAL limits (`1,650 B / 15 sigops`), UTXO Hygiene (`OP_RETURN <"KTBRN">` zero-UTXO burn, `240`-block epoch Base Treasury), Adaptive Registration PoW (`HashX11KVS` `15–19` bit Mainnet / `12–16` Testnet / `8–12` Regtest, `20`-block freshness, `240`-block lease, cap `150`, mempool queue `16`, consensus `1`/blk), `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` registration pinning, KTDIP3 Deterministic Masternodes (`protx`, BLS12-381), and KTIP-0015 `rewarddb` (`4.20000000 KRISTA` Period 0 threshold). |
| **`UPGRADE_MODELD`** | `"ModelD"` | `200` (`MN` / `TN` / `RT`) | Unified Block-200 Hybrid Transition Epoch (`nVersion = 12`): PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2 (`15s` slots), P2PKH block signatures, Stake Min Depth v2 (`600` confs Mainnet $\to$ PoS live at `#602+`; `30` Testnet; `2` Regtest), `10`-seat non-MN ADAM/PoMBL cooperative mining, PoBLS coordinator handover (`45s -> 60s -> 120s`), Best-Kernel block selection (`800 ms` grace / `2500 ms` solution auction), and KTIP-0016 Model D (`45/35/20` with `M < 25` early-MN LLMQ ramp-in) economics (`nAdamQuorumEnforcementHeight = 200`, `nTreasuryGovernanceStartHeight = 200`). Lag-1 `"KTLQ"` receipts auto-activate at `202+` Mainnet (`201+` Testnet/Regtest). |
| **`UPGRADE_TESTDUMMY`** | `"Test_dummy"` | `NO_ACTIVATION_HEIGHT = -1` | Standard test/upgrade harness placeholder (`UPGRADE_DISABLED` on live chains). |

> *Historical Evolution Note:* Pre-`v2.3.1.0` releases partitioned these rules across `22` `UpgradeIndex` entries (`7` historically always-active gates `UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, plus `15` intermediate upgrade epochs including `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, and `UPGRADE_POMBL`). All `19` removed legacy flags remain absent from `Consensus::UpgradeIndex` in `v2.6.0.0`, consolidated cleanly into `BASE_NETWORK` and `UPGRADE_MODELD` with zero chain reset. Additionally, Mainnet height-gated resilience milestones operate within `UPGRADE_MODELD`: `nAdamEmergencyLivenessHeight = 12165` (`1` Testnet/Regtest, `EMERGENCY_LIVENESS_TIMEOUT_SECS = 300`, relaxing `GetAdamEffectiveThreshold` below `3` down to `0` at `300s -> 2`, `360s -> 1`, `420s+ -> 0`) and `nAdamQuorumResilienceHeight = 16600` (`1` Testnet/Regtest, LLMQ mid-epoch turnover fallback and inactive/PoSe-banned MN owner exclusion from the ADAM miner pool).

---

## 5. Cryptographic Custody Separation (`SEC-13`), KTIP-0016 3-Tier Role Architecture, and Economic Equilibria

### 5.1 Watch-Only Custody Isolation (`SEC-13`) vs. Native PoS/PoL Staking

Unlike standard single-key Pay-to-Public-Key-Hash (`TX_PUBKEYHASH`) or deterministic CheckLockTimeVerify (`TX_CLTV_TIMELOCK`) outputs, arbitrary `TX_MESCAL_CONTRACT` scripts and SegWit v1 `TX_WITNESS_V1_TAPROOT` outputs may embed third-party timelocks, hashlock secrets unknown to the wallet, multi-party co-signers, or complex conditional predicates. Treating such outputs as unconditionally spendable by default wallet key-management routines creates an asymmetric vulnerability: an adversary can dust a PoS validator node with crafted covenant UTXOs that appear in wallet balance yet fail coinstake signing at block-forging time, or worse, entice automated coin selection into constructing malformed invalid blocks.

KristaTech prevents this via rule **`SEC-13`** in `src/script/standard.cpp` and `src/script/ismine.cpp`:
- `ExtractDestinations` explicitly declines destination extraction (`false`) for custom `TX_MESCAL_CONTRACT` scripts (and `TX_NULL_DATA` / legacy `TX_CONTRACT_*` types) when evaluating automatic wallet ownership heuristics, while `ExtractDestination` decodes `TX_WITNESS_V1_TAPROOT` solely for Bech32m display (`WitnessV1Taproot`).
- `IsMine` (`src/script/ismine.cpp`) does **not** unconditionally relegate `TX_WITNESS_V1_TAPROOT` outputs to `ISMINE_WATCH_ONLY`: since Faz 4.2 (BIP-86 Taproot spendability), `IsMine` returns **`ISMINE_SPENDABLE`** whenever `keystore.GetTaprootSpendInfo(qXOnly, tapInfo)` matches an owned internal key (`!tapInfo.internalKeyID.IsNull() && keystore.HaveKey(tapInfo.internalKeyID)`) or any spendable Tapscript leaf (`IsMine(keystore, leafKv.second.first) & ISMINE_SPENDABLE`). It falls back to **`ISMINE_WATCH_ONLY`** **only** for unrecognized/watch-only Taproot outputs (where a candidate compressed x-only key matches `HaveKey` without `TaprootSpendInfo`) or raw `HaveCScript(tapScriptID)` matches. Meanwhile, registered general `TX_MESCAL_CONTRACT` scripts (`HaveCScript(mescalScriptID)`) remain mapped strictly to **`ISMINE_WATCH_ONLY`** (granting `ISMINE_SPENDABLE` solely to trivial single-key `<pk(33/65B)> OP_CHECKSIGVERIFY OP_1` outputs owned by the keystore).
- Automated Proof-of-Stake coinstake selection (`Staker` / `CreateCoinStake`, active on Mainnet post-`UPGRADE_MODELD` once `nStakeMinDepthV2 = 600` confirmations and prevout depth mature at block `#602+`; `30` Testnet; `2` Regtest, governed by Best-Kernel block selection with an `800 ms` grace window inside the `2500 ms` solution auction) accepts standard spendable `ISMINE_SPENDABLE` key-owned UTXOs and canonical **`TX_CLTV_TIMELOCK`** outputs satisfying canonical locktime bounds ($0 < \texttt{lockTime} < 500{,}000{,}000$ block-height lock) via live self-renewing Proof-of-Lock (**PoL `1x–3x`**)—explicitly excluding watch-only MESCAL/unrecognized Taproot covenants from unassisted automated block production, while preserving `IsValidPoLSelfRenewal` CLTV invariance alongside KTIP-0015 `rewarddb` auto-flushes in coinstake `tx[1]`.

**Theorem 6 (Custody Non-Conflation and PoS Stake-Hijack Immunity under `SEC-13` and BIP-86 Taproot Spendability).** *Under KristaTech `SEC-13` wallet rules (`src/script/ismine.cpp`, `src/script/standard.cpp`), no third-party transaction targeting a custom `TX_MESCAL_CONTRACT` or an unrecognized/watch-only `TX_WITNESS_V1_TAPROOT` script can inflate a node's `ISMINE_SPENDABLE` balance or trick the PoS coinstake engine into assembling an unspendable/invalid block coinstake; only `TX_WITNESS_V1_TAPROOT` outputs explicitly proven spendable via `keystore.GetTaprootSpendInfo(qXOnly, tapInfo)` (matching an owned `internalKeyID` or a spendable Tapscript leaf) are classified `ISMINE_SPENDABLE`, while canonical `TX_CLTV_TIMELOCK` stakes (`0 < lockTime < 500,000,000`) retain uninterrupted `1x–3x` PoL self-renewal eligibility.*

*Proof Sketch.* Automatic PoS input aggregation queries exclusively UTXOs classified `ISMINE_SPENDABLE` (standard key-controlled outputs, `GetTaprootSpendInfo`-verified Taproot outputs owned via `internalKeyID` or a spendable Tapscript leaf, or canonical `TX_CLTV_TIMELOCK` outputs whose single inner P2PK/P2PKH destination satisfies `IsMine == ISMINE_SPENDABLE` and $0 < \tau < 500{,}000{,}000$). Because `IsMine` (`src/script/ismine.cpp`) maps every general `HaveCScript` `TX_MESCAL_CONTRACT` covenant and every `TX_WITNESS_V1_TAPROOT` output lacking a matching `GetTaprootSpendInfo` record (matching only a candidate compressed x-only key or raw `HaveCScript(tapScriptID)`) strictly to `ISMINE_WATCH_ONLY` (and `ExtractDestinations` rejects `TX_MESCAL_CONTRACT`), an adversarial covenant output never enters automatic balance aggregation or `CreateCoinStake`, eliminating both false-balance spoofing and malformed coinstake generation while keeping wallet-owned BIP-86/Tapscript spends seamlessly usable alongside explicit Taproot/MESCAL PSBT or RPC signing. $\blacksquare$

### 5.2 KTIP-0016 3-Tier Role Separation (`0 -> 250 -> 4,200 KRISTA`) and MESCAL Registration Primitives

In `v2.6.0.0`, KTIP-0016 [16] restructures network participation into **three strictly disjoint tiers (`0 -> 250 -> 4,200 KRISTA`)** enforced across `SelectAdamNodes` (`src/adam/adam_election.cpp`), `CheckTransaction` (`src/consensus/tx_verify.cpp`), `src/main.cpp`, and `CMescal` (`src/script/mescal.cpp`):

1. **Tier 1 — KTDIP3 Deterministic Masternodes (`4,200 KRISTA`, Excluded from `vAdamMiners`):** Active Masternodes (`masternodeKeys` from `CDeterministicMNManager` in `evodb`) are **strictly excluded** from `minerPool` inside `SelectAdamNodes` and never occupy ADAM miner committee (`block.vAdamMiners`) or standby miner seats. Instead, Masternodes exclusively execute:
   - Dynamic `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQ signing ($\lfloor 2N_Q/3 \rfloor + 1$: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`), emitting lag-1 `"KTLQ"` receipts (`202+` Mainnet / `201+` Testnet & Regtest; `35%` base signer-only net pool scaled linearly by $\max(1, \min(M, 25)) / 25$ during `M < 25` ramp-in);
   - Deterministic Passive Masternode selection (`10%` net pool via `GetModelDPassiveMasternodePayee`, supporting KTIP-0013 trustless shared masternode `0xfffffffd` payout parity via `OP_CHECKTEMPLATEVERIFY`); and
   - PoBLS Coordinator leadership: Primary Coordinator is drawn uniformly over matured Active MNs (`ADAM_VRF_KEY_MATURITY = 100`) via $\text{SHA256D}(\text{adamSeed} \parallel \texttt{"ADAM\_MN\_COORD\_V6"})$, with `45s` (`ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS`) XOR-ranked fallback `GetAdamFallbackCoordinatorCandidates` over Active MNs whenever $\ge 2$ Active MNs exist (sharing `3%` PoS Coordinator rewards; falling back to non-MN miners only during cold start when $0$ or $< 2$ Active MNs exist). If `< 5` MNs exist during bootstrap, `ElectQuorumMembers` (`src/llmq.cpp`) prioritizes all MNs first and caps fallback Coin-Lock quorum seats at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2`.
2. **Tier 2 — `coin-lock-miner` (`250 KRISTA` CLTV, `5` Dedicated Committee Seats):** Models collateralized non-MN miner commitments (`MINER_REGISTRATION_LOCK_AMOUNT = 250 * COIN`), subject to `ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100` confirmation inputs, at most `1` output per transaction and `ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1` transaction per block, `2,880+` block lock (`100` post-Model D Testnet/Regtest), and `ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5` dedicated seats (`17.5%` base net pool + ramp-in half) via the exact 9-token MESCAL template:
   $$\langle pk_{33} \rangle \;\texttt{OP\_DROP}\; \langle \tau \rangle \;\texttt{OP\_CHECKLOCKTIMEVERIFY}\; \texttt{OP\_DROP}\; \texttt{OP\_DUP}\; \texttt{OP\_HASH160}\; \langle h_{20} \rangle \;\texttt{OP\_EQUALVERIFY}\; \texttt{OP\_CHECKSIG}$$
3. **Tier 3 — `pow-miner` Free Entry (`0 KRISTA` Adaptive `HashX11KVS`, `5` Permanent Permissionless Seats):** Models zero-capital permissionless entry via `IsZeroCoinPoWTransaction` (single `0x01:0` sentinel input, `nValue = 0`, `4`-byte consensus nonce), adaptive `HashX11KVS` difficulty (`15–19` bits Mainnet / `12–16` bits Testnet / `8–12` bits Regtest), `20`-block challenge freshness (`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3 = 20`), `240`-block lease (`50` Testnet/Regtest post-Model D), active pool cap `150` (`MAX_MEMPOOL_ZEROCOIN_REGS = 16` mempool queue, `1`/block consensus limit `"bad-blk-too-many-zerocoin-pow"`), always open from Block `1`, and `ADAM_MODELD_FREE_TRACK_QUOTA = 5` seats (`17.5%` base net pool + ramp-in half) via the 12-token MESCAL template:
   $$\langle \text{nonce}_{1..520} \rangle \;\langle \text{challenge}_{32} \rangle \;\langle pk_{33} \rangle \;\texttt{OP\_DROP}\; \texttt{OP\_DROP}\; \texttt{OP\_DROP}\; \langle \tau \rangle \;\texttt{OP\_CHECKLOCKTIMEVERIFY}\; \texttt{OP\_DROP}\; \texttt{OP\_DUP}\; \texttt{OP\_HASH160}\; \langle h_{20} \rangle \;\texttt{OP\_EQUALVERIFY}\; \texttt{OP\_CHECKSIG}$$

Under permanent **`BASE_NETWORK`** rules (`nHeight >= 1`; historically introduced in `v2.0.0.1` / `71001` under legacy V4 hardening), every on-chain `coin-lock-miner` and `pow-miner` registration output MUST prepend the validator's BLS identity and Proof-of-Possession:
$$\langle \text{blsPubKey}_{48} \rangle \;\langle \text{blsPoP}_{96} \rangle \;\texttt{OP\_2DROP} \;\parallel\; \text{Script}_{\text{MESCAL\_Miner}}$$
enforced by `CheckRegistrationBlsBinding` (`bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls`) and `VerifyAdamOrDip3Signature`, while `CMescal::Compile` forbids `pow-miner` inside `if-condition` `expressions` to block unexecuted registration stuffing. The **`10`-seat ADAM miner committee** (`ADAM_MODELD_MINERS_COUNT = 10`) allocates `5` Coin-Lock + `5` Free Entry seats with **bidirectional spillover** up to `10` seats (`ElectDualTrackValidators`), enforcing committee threshold `nAdamThresholdModelD = 5` on Mainnet/Regtest (`3` on Testnet), relaxing by `1` every `60s` after `120s` down to `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`, and—from `nAdamEmergencyLivenessHeight = 12165` Mainnet (`1` Testnet/Regtest) after `EMERGENCY_LIVENESS_TIMEOUT_SECS = 300`—further relaxing via `GetAdamEffectiveThreshold` (`src/consensus/params.h`) down to `0` (`300s -> 2`, `360s -> 1`, `420s+ -> 0`) while `SelectAdamNodes` permits `< 3` (down to `0`) non-MN miners whenever an active MN Coordinator exists, solving `17`-algorithm `3`-permutation (`4,080` V12 permutations) ADAM puzzles.

**Deprecation and Unconditional Rejection of `10 KRISTA` Funded `PoW-Lock`:** Under KTIP-0016 (`v2.6.0.0`), the intermediate `10 KRISTA` Funded `PoW-Lock` track remains permanently removed. `MatchPoWLockRegistration` is retained **exclusively** for `0 KRISTA` Free Entry (`IsZeroCoinPoWTransaction`) outputs; any non-zero `MatchPoWLockRegistration` output (`!IsZeroCoinPoWTransaction(tx) || txout.nValue > 0`) is unconditionally rejected with **`"bad-txns-powlock-deprecated"`** across `CheckTransaction` (`src/consensus/tx_verify.cpp`), `AcceptToMemoryPoolWorker`, `CheckBlock`, and `ConnectBlock` (`src/main.cpp`), ignored by `ExtractBlockMinerRegEntries`, and excised from `CreateNewBlock`, `AutoRegisterMiner`, RPC, and Qt UI.

### 5.3 KTIP-0016 Model D (`45 / 35 / 20`), Early-MN Ramp-In, KTIP-0015 `rewarddb`, and PoSe Proofs

At every Model D block (`UPGRADE_MODELD`, height $H \ge 200$), gross block subsidy $R_{\text{gross}}(H)$ first yields a fixed $7\%$ stateless `240`-block epoch Base Developer Treasury (`GetBlockBaseTreasurySplit` / `GetEpochBaseTreasuryPayout`), leaving the $93\%$ Net Pool:

$$R_{\text{net}}(H) = R_{\text{gross}}(H) - \left\lfloor \frac{7 \cdot R_{\text{gross}}(H)}{100} \right\rfloor$$

In Period 0 ($R_{\text{gross}} = 17.00\text{ KRISTA}$, $R_{\text{net}} = 15.81\text{ KRISTA}$, $2{,}880\text{ blocks/day}$, $-2.15\%$ decay every $259{,}200$ blocks), steady-state `R_net` ($M \ge 25$ active MNs) partitions strictly as **`45 / 35 / 20`** (Masternodes / ADAM Miners / Block Producer), settled deterministically through KTIP-0015's **`rewarddb`** (`src/evo/rewardledger.cpp`, active from Block `1` under `BASE_NETWORK`), with early-MN LLMQ ramp-in (`MODEL_D_LLMQ_RAMP_MNS = 25`, `ComputeModelDNetSplits` in `src/masternode-payments.cpp`) scaling the LLMQ pool linearly as $\lfloor 0.35 R_{\text{net}} \cdot \max(1, \min(M, 25)) / 25 \rfloor$ and shifting any unused LLMQ share to the $10$ ADAM seats:

$$R_{\text{net}} = \underbrace{\left(0.10\,R_{\text{net}} + 0.35\,R_{\text{net}}\right)}_{\text{45\% Masternodes (Passive + LLMQ, } M \ge 25\text{)}} + \underbrace{\left(0.175\,R_{\text{net}} + 0.175\,R_{\text{net}}\right)}_{\text{35\% ADAM 10-Seat Miners (5 CL + 5 Free)}} + \underbrace{0.20\,R_{\text{net}}}_{\text{20\% Block Producer (+ 100\% Fees)}}$$

Specifically, for each verified `"KTLQ"` signer in an $N_Q$-member quorum ($S_Q \subseteq \mathcal{Q}$, $|S_Q| \ge \lfloor 2N_Q/3 \rfloor + 1$) and each solved ADAM miner seat ($S_A \subseteq [0..9]$ with `!vAdamSolutions[i].empty()`):
- **Signer-Only LLMQ Payout:** Given ramp-adjusted pool $R_{\text{LLMQ}}(M) = \lfloor 0.35 R_{\text{net}} \cdot \max(1, \min(M, 25)) / 25 \rfloor$, each $u \in S_Q$ accrues $\lfloor R_{\text{LLMQ}}(M) / N_Q \rfloor$ in `rewarddb` (`0.35 R_net / N_Q` when $M \ge 25$); each non-signing member ($N_Q - |S_Q|$) forfeits its slot.
- **ADAM Miner Seat Payout:** Given effective miner pool $R_{\text{part}}(M) = \lfloor 0.35 R_{\text{net}} \rfloor + (0.35 R_{\text{net}} - R_{\text{LLMQ}}(M))$, each solved seat $i \in S_A$ accrues $\lfloor R_{\text{part}}(M) / 10 \rfloor$ (`0.035 R_net = 0.55335000 KRISTA` in Period 0 steady state) in `rewarddb`; each unsolved seat ($10 - |S_A|$) forfeits its slot.
- **Unclaimed Slot Conservation:** Total forfeited reward $\Delta_{\text{unclaimed}}$ splits symmetrically: $50\%$ immediate zero-UTXO `OP_RETURN <"KTBRN">` burn and $50\%$ Accrued Treasury credit inside `rewarddb`.
- **PoW vs. PoS Producer Split:** A PoW block producer receives $0.20\,R_{\text{net}} + \text{Fees}$ (`3.16200000 KRISTA` + fees in Period 0) immediately in `tx[0].vout[0]` (folding any matching `rewarddb` flush directly into `vout[0]`); a PoS block producer splits $20\%$ into $17.00\%$ immediate Staker coinstake (`2.68770000 KRISTA` + fees in `tx[1]`) plus $3.00\%$ PoS Coordinator (`0.47430000 KRISTA`) accrued in `rewarddb`.

**Table 5.** *KTIP-0016 Model D (`45 / 35 / 20`, with `M < 25` Ramp-In) Block Reward Allocation and KTIP-0015 `rewarddb` Parameters (`v2.6.0.0`).*

| Allocation / Ledger Parameter | Steady Net Pool Share ($M \ge 25$) | Period 0 / Block (`15.81 KRISTA` Net) | Period 0 / Day (`2,880` blks) | Settlement / Consensus Mechanism |
| :--- | :--- | :--- | :--- | :--- |
| **Passive Masternode (`4,200 KRISTA`)** | **`10.00%`** | `1.58100000 KRISTA` | `4,553.28 KRISTA` | Accrued in `rewarddb` (`GetModelDPassiveMasternodePayee`; supports `0xfffffffd` KTIP-0013 splits) |
| **Signer-Only LLMQ (`5 -> 9 -> 11 -> 15`)** | **`35.00%`** ($M < 25$: $35\% \cdot M/25$) | `5.53350000 KRISTA` (`35% / N_Q`) | `15,936.48 KRISTA` | Accrued in `rewarddb` (`"KTLQ"` lag-1 signers only at `202+` Mainnet / `201+` TN-RT) |
| **ADAM `10`-Seat Miners (`5 CL + 5 Free`)** | **`35.00%`** (`17.5% + 17.5%`, + ramp shift) | `5.53350000 KRISTA` (`0.55335000` / seat) | `15,936.48 KRISTA` | Accrued in `rewarddb` (`!vAdamSolutions[i].empty()`) |
| **Block Producer (`PoW` / `PoS`)** | **`20.00%` + `100%` Fees** | `3.16200000 KRISTA` (PoS: `17%` `2.6877` + `3%` Coord `0.4743`) | `9,106.56 KRISTA` | PoW `20%` (`vout[0]` fold) & PoS `17%` immediate; PoS Coord `3%` `rewarddb` |
| **Unclaimed LLMQ / Miner Slots** | `50%` Burn / `50%` Treasury | Dynamic | Dynamic | Immediate `OP_RETURN <"KTBRN">` Burn + `rewarddb` Accrued Treasury |
| **KTIP-0015 `rewarddb` Thresholds** | Active Block `1+` (`BASE_NETWORK`) | Flush: **`4.20000000 KRISTA`** (`max(0.01, Val * 21 / 85)`) | `2,880`-blk (`24h`) inactivity (`>= 0.0001`) | `259,200`-blk (`90d`) sub-dust burn prune; max `16` flushes/blk; 1-blk-lag FIFO |

**On-Chain PoSe Scoring Rules (`src/evo/deterministicmns.cpp`):** Because Masternodes no longer mine in `vAdamMiners`, ADAM committee displacement causes zero MN PoSe penalties. At each block, `CDeterministicMNManager` updates `nPoSePenalty` strictly via:

$$\Delta_{\text{PoSe}}(v) = \begin{cases} -5 \text{ (clamped at } 0\text{)}, & \text{if } v \in \texttt{vVerifiedLlmqSigners} \cup \{\texttt{signingCoordKey}\}, \\ +5, & \text{if } v = \texttt{missedPrimaryCoordKey} \text{ (replaced on-chain by fallback)}, \\ 0, & \text{if } v \in \mathcal{Q} \setminus S_Q \text{ (LLMQ non-signer; } \frac{R_{\text{LLMQ}}(M)}{N_Q}\text{ share forfeited only)}, \end{cases}$$

paired with `nPoseReviveCooldownBlocks = 120` on Mainnet (`12` on Testnet/Regtest).

**Theorem 7 (Consolidated Epoch Soundness, 3-Tier Role-Disjointness, `45/35/20` Conservation, and PoSe Equilibrium).** *Under KristaTech `v2.6.0.0` (`PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`): (i) the 3-epoch `UpgradeIndex` state machine partitions block heights uniquely into Pre-Model D (`1 <= H < 200`, `BASE_NETWORK` rules active), Model D Transition (`H = 200`), and Steady-State Lag-1 `"KTLQ"` Enforcement (`H >= 202` Mainnet / `H >= 201` Testnet & Regtest) with exact zero-reset chain preservation; (ii) active Masternodes ($\mathcal{M}_H$), Coin-Lock miners ($\mathcal{C}_H$), and Free Entry miners ($\mathcal{F}_H$) satisfy $\mathcal{M}_H \cap \text{vAdamMiners}_H = \emptyset$ (and from `nAdamQuorumResilienceHeight = 16600` Mainnet, inactive/PoSe-banned MN owner keys are excluded from the ADAM miner pool in `GetAdamMinerPoolSnapshot`), and no non-zero `MatchPoWLockRegistration` output (`10 KRISTA`) can enter mempool or chainstate (`bad-txns-powlock-deprecated`); (iii) per-block emission plus `rewarddb` state changes strictly conserve $R_{\text{gross}}(H)$ under `GetExpectedBlockMintLimit` without unbacked inflation; and (iv) honest Masternodes experience non-positive expected PoSe drift ($\mathbb{E}[\Delta_{\text{PoSe}}] \le 0$) while missed primary Coordinator liveness faults remain deterministically bounded.*

*Proof Sketch.* (i) By `NetworkUpgradeState` (`src/consensus/upgrades.cpp`), `BASE_NETWORK` (`h = 0`) is `UPGRADE_ACTIVE` for all $H \ge 0$ (enforcing SegWit/Taproot, `OP_CHECKTEMPLATEVERIFY`, `rewarddb`, Adaptive PoW, and BLS pinning from Block `1`), `UPGRADE_MODELD` activates monotonically at $H = 200$, and `IsLlmqReceiptRequired` triggers via `IsModelDActive(H - 1)` starting at `201` on Testnet/Regtest and at **`202+`** on Mainnet (`H - 1 > nAdamQuorumEnforcementHeight = 200`) whenever $|\mathcal{M}_{H-2}| \ge 5$, while `UPGRADE_TESTDUMMY` (`h = -1`) remains permanently `UPGRADE_DISABLED`. (ii) In `SelectAdamNodes`, `minerPool` explicitly filters out every key $k \in \texttt{masternodeKeys}$ before `ElectDualTrackValidators` fills the `10` seats (`5` Coin-Lock + `5` Free Entry with bidirectional spillover); in `CheckTransaction` (`src/consensus/tx_verify.cpp`), any transaction with a `MatchPoWLockRegistration` output that violates `!IsZeroCoinPoWTransaction(tx) || txout.nValue > 0` fails statelessly with `bad-txns-powlock-deprecated`. (iii) Under `ComputeModelDNetSplits`, $R_{\text{MN}} + R_{\text{LLMQ}}(M) + R_{\text{part}}(M) = 0.80\,R_{\text{net}}$ for every $M \ge 0$, and every credit $c_i$ written into `rewarddb` at height $H$ (for Passive MN $10\%$, verified `"KTLQ"` signers $\lfloor R_{\text{LLMQ}}(M)/N_Q \rfloor$, solved ADAM seats $\lfloor R_{\text{part}}(M)/10 \rfloor$, PoS Coordinator $3\%$, and $50\%$ unclaimed Treasury, routing `0xfffffffd` MNs through KTIP-0013 splits) is deducted one-for-one from `GetExpectedBlockMintLimit` (`limit128 -= nTotalDeferredCredits`) and re-added only when dequeued by 1-block-lag FIFO flush (`limit128 += nTotalFlushed + nTotalDustBurned`), guaranteeing exact 128-bit integer conservation across arbitrary flush thresholds (`4.20000000 KRISTA`) and `2,880`-block inactivity sweeps. (iv) Honest active Masternodes sign `"KTLQ"` receipts and Coordinator duties when elected, accruing $-5$ recovery per event, whereas transient network omission in LLMQ signing incurs $0$ PoSe penalty (only forfeiting the $\frac{R_{\text{LLMQ}}(M)}{N_Q}$ reward into $50\%$ burn / $50\%$ treasury); only missed primary Coordinator slots replaced on-chain via `GetAdamFallbackCoordinatorCandidates` incur $+5$ penalty, bounding persistent non-responsive leaders via `nPoseReviveCooldownBlocks = 120`. $\blacksquare$

---

## 6. Formal Worked Contract Specifications and Ecosystem Tooling

### 6.1 Worked Contract Constructions

To demonstrate MESCAL's end-to-end rigor from declarative JSON through compiled opcodes and witness satisfaction, we examine four representative production patterns anchored in `doc/MESCAL.md`, `doc/MESCAL_Usecases.md`, and `src/script/mescal.cpp`.

#### Contract I: Trustless Hash Time-Locked Contract (HTLC) for Cross-Chain Atomic Swaps

**Policy:** Alice locks funds claimable immediately by Bob upon revealing preimage $x$ such that $\text{HASH160}(x) = H_{\text{swap}}$, or reclaimable by Alice after block height $\tau = 900{,}000$ (`OP_CHECKLOCKTIMEVERIFY`).

```json
{
  "basic": {
    "verify-secret": {
      "role": "hash160",
      "mode": "htlc-equal",
      "inputs": [
        { "name": "Hash160", "type": "string-or-number", "value": "89abcdef0123456789abcdef0123456789abcdef" }
      ]
    },
    "bob-sig": {
      "role": "equalverify-checksig",
      "inputs": [
        { "name": "PubkeyHash", "type": "pubkeyhash", "value": "1111111111111111111111111111111111111111" }
      ]
    },
    "refund-time": {
      "role": "lock-time",
      "inputs": [
        { "name": "Lock-Until", "type": "timestamp-or-block-height", "value": 900000 }
      ]
    },
    "alice-sig": {
      "role": "equalverify-checksig",
      "inputs": [
        { "name": "PubkeyHash", "type": "pubkeyhash", "value": "2222222222222222222222222222222222222222" }
      ]
    }
  },
  "condition": {
    "htlc-branch": {
      "role": "if-condition",
      "expressions": [
        { "type": "basic", "name": "verify-secret" }
      ],
      "true": [
        { "type": "basic", "name": "bob-sig" }
      ],
      "false": [
        { "type": "basic", "name": "refund-time" },
        { "type": "basic", "name": "alice-sig" }
      ]
    }
  },
  "contract": {
    "atomic-swap": {
      "actions": [
        { "type": "condition", "name": "htlc-branch" }
      ]
    }
  },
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

**Policy:** Buyer, Seller, and Mediator share a 2-of-3 cooperative multisig custody path (`"m": 2`, `"n": 3` over `[pk_Buyer, pk_Seller, pk_Mediator]`), augmented by an outer `if-condition` using `stack-input` enabling unilateral Buyer refund after block $\tau = 950{,}000$ if both counterparty and mediator vanish.

```json
{
  "basic": {
    "escrow-guard": { "role": "stack-input" },
    "coop-2of3": {
      "role": "multi-signature",
      "inputs": [
        { "name": "m", "type": "number", "value": 2 },
        { "name": "n", "type": "number", "value": 3 },
        {
          "name": "Signatures",
          "type": "array",
          "value": [
            "02ee1fb80068f574b0d110009f110f703161cd358889a7bc48c613aa898136660f",
            "03ee1fb80068f574b0d110009f110f703161cd358889a7bc48c613aa898136660a",
            "02cd98ef1234a567bcde0123ef5678cd12345678ab12345678cd12345678ef1234"
          ]
        }
      ]
    },
    "expiry": {
      "role": "lock-time",
      "inputs": [
        { "name": "Lock-Until", "type": "timestamp-or-block-height", "value": 950000 }
      ]
    },
    "buyer-refund": {
      "role": "equalverify-checksig",
      "inputs": [
        { "name": "PubkeyHash", "type": "pubkeyhash", "value": "3333333333333333333333333333333333333333" }
      ]
    }
  },
  "condition": {
    "escrow-policy": {
      "role": "if-condition",
      "expressions": [
        { "type": "basic", "name": "escrow-guard" }
      ],
      "true": [
        { "type": "basic", "name": "coop-2of3" }
      ],
      "false": [
        { "type": "basic", "name": "expiry" },
        { "type": "basic", "name": "buyer-refund" }
      ]
    }
  },
  "contract": {
    "mediated-escrow": {
      "actions": [
        { "type": "condition", "name": "escrow-policy" }
      ]
    }
  },
  "active_contract": "mediated-escrow"
}
```

- **Compiled `CScript` ASM:**
  `OP_IF <2> <pk_Buyer> <pk_Seller> <pk_Mediator> <3> OP_CHECKMULTISIG OP_ELSE <950000> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <pkH_Buyer> OP_EQUALVERIFY OP_CHECKSIG OP_ENDIF`
- **Satisfaction Witnesses:**
  - *Cooperative / Arbitrated Spend:* `OP_0 <sig_1> <sig_2> OP_1` (`OP_0` accounts for historical `OP_CHECKMULTISIG` dummy pop in legacy P2SH; `OP_1` selects `OP_IF`).
  - *Timelock Expiry Recovery ($\ge 950{,}000$):* `<sig_Buyer> <pk_Buyer> OP_0` (`OP_0` routes `OP_IF` to `OP_ELSE`).
- **Formal Security Invariant:** Neither Mediator nor Seller alone can extract funds before cooperative threshold $\ge 2$, nor can Buyer unilaterally reclaim before block `950000` (`CheckLockTimeVerify` fails if `nLockTime < 950000` or `nSequence == 0xFFFFFFFF`).

#### Contract III: Protocol-Bound `coin-lock-miner` Registration (`250 KRISTA`) with `BASE_NETWORK` BLS Prefix

**Policy:** Under KTIP-0016's 3-tier role separation (`0 -> 250 -> 4,200 KRISTA`), a Tier 2 miner locks **`250 KRISTA`** (`MINER_REGISTRATION_LOCK_AMOUNT`) from `100+`-confirmation inputs (max `1` tx/block, `1` output/tx) under a protocol-tracked registration commitment binding identity key `pk_33`, expiration locktime $\tau = 1{,}050{,}000$, and payout hash `h20`, augmented at transaction-construction time under `BASE_NETWORK` (`nHeight >= 1`) by its 48-byte BLS public key and 96-byte BLS Proof-of-Possession to compete for **`5` dedicated seats** (`17.5%` base net pool = `0.55335000 KRISTA` per solved seat in Period 0 steady state settled in `rewarddb`). Conversely, Tier 3 Free Entry miners (`0 KRISTA`, `5` seats / `17.5%` base net pool) employ `pow-miner` (`MatchPoWLockRegistration`, `0x01:0` sentinel, adaptive `HashX11KVS` `15–19` bit Mainnet, cap `150`, mempool queue `16`, consensus `1`/block), whereas legacy `10 KRISTA` non-zero `MatchPoWLockRegistration` outputs are unconditionally rejected (`bad-txns-powlock-deprecated`).

```json
{
  "basic": {
    "tier2-reg": {
      "role": "coin-lock-miner",
      "inputs": [
        {
          "name": "Pubkey",
          "type": "pubkey",
          "value": "03ab89ef1234a567bcde0123ef5678cd12345678ab12345678cd12345678ef1235"
        },
        { "name": "Lock-Until", "type": "timestamp-or-block-height", "value": 1050000 },
        {
          "name": "PubkeyHash",
          "type": "pubkeyhash",
          "value": "4444444444444444444444444444444444444444"
        }
      ]
    }
  },
  "contract": {
    "miner-reg": {
      "actions": [
        { "type": "basic", "name": "tier2-reg" }
      ]
    }
  },
  "active_contract": "miner-reg"
}
```

- **MESCAL Compiled `CScript` ASM:**
  `<pk_33> OP_DROP <1050000> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG`
- **Full `BASE_NETWORK` On-Chain Output Prefix:**
  `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP <pk_33> OP_DROP <1050000> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG`
- **Formal Security Invariant:** `CMescal::Decompile` identifies `tier2-reg` deterministically at **Priority 1** inside the inner script, while `CheckRegistrationBlsBinding` and `GetAdamMinerPool` extract `<blsPubKey(48B)>`, verify `<blsPoP(96B)>` against BLS rogue-key attacks, exclude `4,200 KRISTA` Masternodes from `vAdamMiners`, and route earned `3.50%` seat credits directly into `rewarddb` for `<h20>` without letting third parties forge or hijack committee rewards.

#### Contract IV: Two-Path Dead Man's Switch Embedded in a Taproot MAST Output (`compilemescaltotaproot`)

**Policy:** Normal daily transfers execute via the zero-footprint **Taproot Key Path** using internal key $P$ (or a tweaked aggregate key) with zero MESCAL script revealed. Should the owner become incapacitated after $\tau = 1{,}200{,}000$, an heir claims funds via a Tapscript **Script Path** leaf compiled from MESCAL:

```json
{
  "target": "tapscript",
  "basic": {
    "inactivity-delay": {
      "role": "lock-time",
      "inputs": [
        { "name": "Lock-Until", "type": "timestamp-or-block-height", "value": 1200000 }
      ]
    },
    "heir-auth": {
      "role": "check-signature-verification",
      "verify": false,
      "inputs": [
        {
          "name": "Pubkey",
          "type": "pubkey",
          "value": "02cd98ef1234a567bcde0123ef5678cd12345678ab12345678cd12345678ef1236"
        }
      ]
    }
  },
  "contract": {
    "inheritance-leaf": {
      "actions": [
        { "type": "basic", "name": "inactivity-delay" },
        { "type": "basic", "name": "heir-auth" }
      ]
    }
  },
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

MESCAL integrates across KristaTech's RPC layer (`src/rpc/rawtransaction.cpp`, `src/rpc/server.cpp`), exposing three primary entrypoints—`compilemescal "json"`, `decompilemescal "hex"`, and `compilemescaltotaproot "json" "internal_pubkey"`—alongside the Qt desktop wallet's `VisualDesignerDialog` and embedded YAML/JSON editor (`doc/MESCAL.md`). Beyond the four worked contracts above, `doc/MESCAL_Usecases.md` catalogs `20` standardized contract specifications organized across `6` application verticals summarized in Table 6.

**Table 6.** *Summary of MESCAL Applied Contract Verticals (`doc/MESCAL_Usecases.md`) and Verification Primitives.*

| Contract Domain Vertical | Representative Use Cases in `doc/MESCAL_Usecases.md` | Core Role Composition | Key Consensus Safeguard |
| :--- | :--- | :--- | :--- |
| **Personal Security & Custody** | Vault Freezing, Dead Man's Switch, 2FA Multi-Device, Multi-Path Recovery | `lock-time`, `check-signature-verification`, `multi-signature`, `if-condition` | Unspendable before $\tau$; witness-hidden Taproot fallback leaves |
| **DeFi & Trustless Swaps** | Cross-Chain HTLC Atomic Swaps, Collateralized Time Escrows | `hash160` (`htlc-equal`), `lock-time`, `equalverify-checksig` | Non-aborting `OP_EQUAL` inside `expressions` (`OP_IF` safe) |
| **E-Commerce & Supply Chain** | Mediated 2-of-3 Escrow, Milestone Delivery Release | `multi-signature`, `stack-input`, `lock-time`, `hash160` | Unambiguous Priority-3 P2SH multisig & refund bounds |
| **Corporate Governance & DAO** | Threshold Board Spending, Timelocked Treasury Vesting | `multi-signature`, `lock-time`, `greater-than`, `num-equal` | `SEC-13` `ISMINE_WATCH_ONLY` prevents rogue staking contamination |
| **Gaming & Prediction Markets** | Hash-Commit-Reveal Wagers, Bounded Arithmetic Resolution | `hash160`, `add`, `sub`, `greater-than`, `bool-and` | Disabled `OP_MUL`/`OP_DIV`/`OP_LSHIFT`/`OP_RSHIFT` prevent arithmetic blowup |
| **IoT, Oracles & Mining** | Oracle Threshold Release, 3-Tier `250 KRISTA` `coin-lock-miner` / `0 KRISTA` `pow-miner` | `coin-lock-miner`, `pow-miner`, `check-signature-verification` | Forbidden `pow-miner` inside `expressions`; `BASE_NETWORK` `48B+96B` BLS `OP_2DROP`; `10 KRISTA` rejected (`bad-txns-powlock-deprecated`) |

---

## 7. Design Trade-Offs, Formal Verification Roadmap, and Conclusion

**Intentional Design Trade-Offs and Tapscript Migration Path.** Rigorous academic transparency requires stating three architectural boundaries inherent in KristaTech `v2.6.0.0`'s implementation:

1. **Dual-Target `multi-signature` Emission (`legacy` vs. `tapscript` `OP_CHECKSIGADD`):** Because `SIGVERSION_TAPSCRIPT` disables `OP_CHECKMULTISIG` under BIP-342 (`SCRIPT_ERR_TAPSCRIPT_CHECKMULTISIG`), `CMescal::Compile` supports `MescalCompileTarget` (root JSON `"target": "legacy" | "tapscript"`, defaulting to `LEGACY` for P2SH compatibility and automatically selecting `TAPSCRIPT` in `compilemescaltotaproot`): in `TAPSCRIPT` mode `multi-signature` emits canonical BIP-342 `<pk_1> OP_CHECKSIG [<pk_2> OP_CHECKSIGADD ...] <m> OP_NUMEQUAL` chains accepting both `32`-byte x-only Schnorr and `33/65`-byte ECDSA keys, and `CMescal::Decompile` reconstructs `"target": "tapscript"` for exact round-trip invertibility.
2. **Canonical Normalization vs. Bit-Exact Round-Tripping in `Decompile`:** Because distinct named `"basic"` labels and redundant stack markers (`drop`, trivial numeric expressions) can collapse or normalize into prioritized templates during compilation, `CMescal::Decompile` guarantees semantic equivalence ($\equiv_{\text{sem}}$) and canonical AST structure rather than bit-for-bit preservation of original identifier strings or dead `contract` dictionary labels not active in `active_contract`.
3. **Statelessness vs. Cross-Transaction Shared Mutable State:** By disabling `OP_MLOAD`..`OP_UPDATE_STATUS`, MESCAL deliberately relinquishes arbitrary global shared mutable state (such as open AMM liquidity pools with uncoordinated concurrent writers) in favor of pure UTXO determinism, bounded verification (`MAX_OPS_PER_SCRIPT = 201` outside Tapscript), and effortless parallel validation across blocks.

**Formal Verification Roadmap.** The explicit EBNF grammar (§2.3), finite `16`-role primitive set (Table 2), 3-epoch `UpgradeIndex` state machine (§4.4), and absence of backwards jumps make MESCAL an ideal target for machine-checked verification: (i) translating `CMescal::Compile` and `CMescal::Decompile` semantics into Coq or Lean 4 to machine-check **Theorems 1–2** across every role boundary condition; (ii) connecting SMT-backed symbolic execution over compiled `CScript` outputs in `VisualDesignerDialog` to verify witness non-deadlock (proving every contract possesses at least one satisfiable branch prior to funding); and (iii) extending machine-checked proofs to `rewarddb` 128-bit flush conservation and PoSe boundedness (**Theorem 7**). Native `"target": "tapscript"` (`OP_CHECKSIGADD`) compilation and round-trip decompilation are already realized directly in `CMescal` (`src/script/mescal.{h,cpp}`).

**Conclusion.** MESCAL demonstrates that UTXO blockchains need not choose between the auditability hazards of Turing-complete mutable VMs and the fragility of hand-crafted raw stack assembly. Through a compact declarative JSON AST bounded by global DAG step accounting (`nSteps <= 2048`), pattern-prioritized decompilation, deprecation of legacy stateful VM opcodes, BIP-141/144/341/342/350 Native SegWit Taproot-MAST encapsulation with `SIGVERSION_TAPSCRIPT` validation-weight bounds, bare `TX_MESCAL_CONTRACT` policy limits (`1,650 B / 15 sigops`), `OP_CHECKTEMPLATEVERIFY` (`0xb3`) & `NULLDUMMY` mandatory script rules, and `SEC-13` wallet custody isolation (paired with BIP-86 `GetTaprootSpendInfo` Taproot spendability), **KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`)** embeds verifiable smart contracts directly within its consolidated 3-epoch architecture (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`) and KTIP-0016 strict 3-tier role separation (`0 -> 250 -> 4,200 KRISTA`, `5 + 5` seats, `45/35/20` with `M < 25` ramp-in)—while preserving `17`-algorithm `3`-permutation (`4,080`-permutation) ADAM puzzles, `PoS + live self-renewing PoL (1x–3x)` Best-Kernel staking (`#602+`), `45s -> 60s -> 120s -> 300s` PoBLS coordinator/standby/relaxation/emergency-liveness timers (`nAdamEmergencyLivenessHeight = 12165`), `2/3` BFT LLMQs (`5 -> 9 -> 11 -> 15`, `"KTLQ"` `202+` MN / `201+` TN-RT, `nAdamQuorumResilienceHeight = 16600`), KTIP-0013 trustless shared masternodes (`0xfffffffd`, P2P marketplace `shmnoffer`/`shmnjoin`/`shmnocancel`), BIP-324 v2 transport, Sentry relay topology, and KTIP-0015 `rewarddb` deferred settlement (`4.20000000 KRISTA`, crash-ahead `'U'` undo auto-unwind) with zero chain reset.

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
[14] KristaTech Core Contributors, *KTIP-0008: MESCAL Declarative Smart Contracts & Taproot Integration (`doc/ktips/KTIP-0008_MESCAL.md`)*, *MESCAL Architecture Reference (`doc/MESCAL.md`)*, *MESCAL Usecases (`doc/MESCAL_Usecases.md`)*, and `src/script/mescal.{h,cpp}` (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`), 2026.  
[15] KristaTech Core Contributors, *KTIP-0015: Deterministic Accrued Reward Ledger & Auto-Flush (`doc/ktips/KTIP-0015_Reward_Ledger.md`)* and `src/evo/rewardledger.{h,cpp}`, 2026.  
[16] KristaTech Core Contributors, *KTIP-0016: Architectural Simplification & 3-Tier Role Separation (`doc/ktips/KTIP-0016_Role_Separation_Simplification.md`)*, `src/consensus/params.h`, `src/consensus/upgrades.cpp`, `src/adam/adam_election.cpp`, and `src/masternode-payments.cpp` (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`), 2026.  
[17] KristaTech Core Contributors, *KTIP-0009: Non-Masternode Miner Registration (`doc/ktips/KTIP-0009_Miner_Registration_Dual_Track.md`, `doc/Miner_Registration.md`)* and *KTIP-0006: Model D Cooperative Economics (`doc/ktips/KTIP-0006_Model_D.md`)*, 2026.  
[18] KristaTech Core Contributors, *KTIP-0014: Deterministic Masternodes (`doc/ktips/KTIP-0014_Deterministic_Masternodes.md`)* and `src/evo/deterministicmns.{h,cpp}`, 2026.
