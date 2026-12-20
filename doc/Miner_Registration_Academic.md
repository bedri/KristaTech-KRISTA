# Role-Separated Non-Masternode Miner Registration, BLS+PoP Key Binding, and Dual-Track (5 + 5) Committee Selection in KristaTech

**Protocol Target:** KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, KTIP-0006, KTIP-0009, KTIP-0010, KTIP-0013 Rev 3, KTIP-0015, KTIP-0016)  
**Implementation Modules:** `src/adam.h`, `src/adam/{adam_cache,adam_election,adam_puzzle,adam_registration}.cpp`, `src/consensus/{params.h,upgrades.cpp,tx_verify.cpp}`, `src/miner_autoreg.cpp`, `src/main.cpp`, `src/llmq.cpp`, `src/evo/deterministicmns.cpp`, `src/masternode-payments.cpp`, `src/rpc/mining.cpp`, `src/qt/kristatech/minerhubwidget.cpp`  
**Document Classification:** Formal Validator Onboarding, Anti-Sybil, Role-Separation & Quota-Allocation Specification

---

**Abstract**

Committee-based hybrid blockchains must navigate a fundamental onboarding and role-allocation trilemma: permissionless zero-capital entry invites catastrophic Sybil flooding in uniform lotteries, high flat collateral gates exclude resource-constrained CPU/GPU miners from decentralized validation, and conflating deterministic quorum finality nodes with cooperative block-mining seats introduces cross-layer PoSe penalties and redundant attack surfaces. We formalize the **KTIP-0016 Strict 3-Tier Role-Separated Onboarding (`0 -> 250 -> 4,200 KRISTA`)**, **BLS+PoP Key Binding**, and **Dual-Track `10`-Seat (`5 + 5`) Miner Committee Election** architecture (`ElectDualTrackValidators`, `SelectAdamNodes`) deployed in KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, unifying `KTIP-0009`, `KTIP-0013` Rev 3 with `0xfffffffd` instant cooperative exit and P2P marketplace `shmnoffer`/`shmnjoin`/`shmnocancel`, `KTIP-0015` with startup crash-ahead `'U'` undo auto-unwind, and `KTIP-0016` with zero chain reset). Under the consolidated **3-epoch `Consensus::UpgradeIndex` state machine** (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`), **Masternodes (`4,200 KRISTA`, KTDIP3)** are strictly excluded from the ADAM miner committee (`SelectAdamNodes` filters `masternodeKeys` out of `minerPool`, and from `nAdamQuorumResilienceHeight = 16600` Mainnet `GetAdamMinerPoolSnapshot` also excludes inactive/PoSe-banned MN owner keys) and operate exclusively on dynamic `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQ signing (`35%` steady-state net pool [`35% * max(1, M) / 25` when `M < 25` with unused share shifted `1:1` to ADAM miners] signer-only via `"KTLQ"` receipts enforced at `202+` Mainnet / `201+` Testnet & Regtest, with mid-epoch turnover fallback from `16600` when snapshot survivors `< 5`), Passive Masternode queue rewards (`10%`), and PoBLS Coordinator leadership (`Primary` drawn uniformly over matured Active MNs via `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` with `45s` XOR-ranked MN fallback and `800 ms` `ThreadPoSCoordAuction`; `3%` PoS Coordinator share). Non-Masternode miners onboard strictly along **two active tracks**—**`Coin-Lock` (`250 KRISTA` CLTV)** and permanently open **Free Entry (`0 KRISTA` + sentinel `0x01:0` input + adaptive CPU puzzle)**—while the deprecated `10 KRISTA` Funded `PoW-Lock` path is unconditionally rejected (`"bad-txns-powlock-deprecated"`). Every registration script must prepend `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP`, validated across four layers (`CheckRegistrationBlsBinding`) against rogue-key, duplicate-owner, and cross-layer hijacking, while Free Entry puzzles compute 7-level recursive `HashX11KVS` digests over an `80`-byte BLS-bound challenge preimage (`boundChallenge = SHA256D(challenge || blsPubKey)`) using domain tags `"KRZC"/"SYBILV4"` at adaptive `15–19` bit Mainnet (`12–16` Testnet / `8–12` Regtest) targets and a `20`-block challenge window. Rate controls—`100`-block mature UTXO depth, independent `1`-per-block / `1`-per-tx admission caps, `240`-block zero-coin lease, `MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150`, and `ADAM_VRF_KEY_MATURITY = 100` blocks—suppress identity grinding and front-running. Finally, `ElectDualTrackValidators` partitions Model D's `10`-seat ADAM miner committee (`35%` base net pool = `0.55335000 KRISTA`/solved seat in Period 0 plus `M < 25` LLMQ ramp surplus, with `2,500 ms` ADAM slot priority protection, accrued in KTIP-0015 `rewarddb`) into **`5` Coin-Lock (`17.5%`) + `5` Free Entry (`17.5%`)** with bidirectional spillover up to `10` seats and committee threshold `nAdamThresholdModelD = 5` (relaxing to `3`, and from `nAdamEmergencyLivenessHeight = 12165` Mainnet after `EMERGENCY_LIVENESS_TIMEOUT_SECS = 300` relaxing further to `0` at `300s -> 2`, `360s -> 1`, `420s+ -> 0`). Through six formal theorems, we prove BLS front-run immunity and legacy `PoW-Lock` exclusion, tight upper bounds on adversarial registration throughput and adaptive PoW work, `100`-block UTXO splitting and VRF grinding resistance, strict MN/miner role separation with LLMQ bootstrap caps (`LLMQ_FALLBACK_COIN_LOCK_CAP = 2`), turnover resilience, and PoSe incentive soundness (`-5` `"KTLQ"`/coordinator recovery, `+5` missed primary coordinator, `0` LLMQ non-signer penalty), permanent `5`-seat zero-capital access with `45/35/20` `rewarddb` dust-free convergence, and persistent `adamregcache_v5` cold-start determinism.

---

## 1. Introduction, Trilemma & Consolidated 3-Epoch State Machine

### 1.1 The Permissionless-vs.-Sybil-vs.-Role-Overlap Trilemma

Cooperative Proof-of-Work / Proof-of-Stake consensus frameworks such as KristaTech's **ADAM (A Decentralized Approach Model)** rely on electing a rotating $M$-seat cooperative puzzle committee ($M = \texttt{ADAM\_MODELD\_MINERS\_COUNT} = 10$ under `UPGRADE_MODELD`) alongside BFT quorum finality [1, 14]. Designing validator and miner onboarding across heterogeneous hardware and capital tiers introduces three coupled tensions:

1. **Zero-Cost Sybil Committee Capture:** Collapsing candidate eligibility into a single flat permissionless pool where each registered public key receives equal $1/P$ election weight allows a zero-capital adversary to spin up thousands of ephemeral public keys, flood the `10`-seat committee, crowd out committed `250 KRISTA` miners, and push committee participation below quorum threshold $T = 5$.
2. **Role Overlap & Intermediate Collateral Fragmentation (`0 -> 250 -> 4,200 KRISTA`):** Prior multi-role designs that allowed `4,200 KRISTA` Masternodes to occupy both BFT LLMQ quorums and ADAM mining committee seats—while maintaining a redundant `10 KRISTA` intermediate `PoW-Lock` tier—created coupled PoSe penalties from mining-seat displacement, fragmented mempool/wallet logic, and diluted dedicated miner rewards.
3. **BLS Rogue-Key Attacks & Puzzle Front-Running:** Separating transaction broadcast keys (ECDSA secp256k1) from fast committee signing keys (BLS12-381) creates a mempool replacement risk: if the registration CPU Proof-of-Work challenge does not cryptographically commit to the miner's BLS identity, an adversary observing a valid nonce in the mempool can detach the original `blsPubKey`, attach its own key, and hijack committee identity before confirmation.

KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, unifying `KTIP-0006`, `KTIP-0009`, `KTIP-0010`, `KTIP-0013` Rev 3, `KTIP-0015`, and `KTIP-0016` [13, 14]) resolves this trilemma cleanly across the script, mempool, consensus-epoch, reward-ledger, and wallet-automation layers. Active `4,200 KRISTA` Masternodes focus strictly on LLMQ finality, Passive MN queue rewards, and PoBLS Coordinator sequencing (`45%` of the `93%` net pool [`M < 25` LLMQ ramp-in shifting unused share `1:1` to ADAM] plus `3%` PoS Coordinator), while non-Masternode miners onboard through exactly **two active tracks** (`250 KRISTA` Coin-Lock and `0 KRISTA` Free Entry) competing for the **`10`-seat (`5 + 5`)** ADAM miner committee (`35%` base net pool).

### 1.2 Consolidated `Consensus::UpgradeIndex` Formal State Machine

To eliminate combinatorial upgrade-state branching prior to public launch without changing Genesis hash, `pszTimestamp`, `pchMessageStart`, or `strTreasuryPubKey` (**zero chain reset**), KristaTech consolidates its `Consensus::UpgradeIndex` enum (`src/consensus/params.h`, `src/consensus/upgrades.cpp`, `src/chainparams.cpp`) down to **exactly 3 active entries** (`MAX_NETWORK_UPGRADES = 3`):

**Table 0.** *Consolidated `Consensus::UpgradeIndex` State Machine (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`).*

| `UpgradeIndex` Entry | CLI / Info Name | Activation (`Main` / `Test` / `Reg`) | Consolidated Consensus & Registration Rules |
| :--- | :--- | :---: | :--- |
| **`BASE_NETWORK`** | `"Base"` | **`0`** (`ALWAYS_ACTIVE`) | Base network + permanent Block-1 rules (`nHeight >= 1` directly): SegWit/Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` compact blocks), UTXO Hygiene (`OP_RETURN <"KTBRN">` zero-UTXO burn, `240`-block epoch base treasury), Adaptive Registration PoW (`HashX11KVS`, `15–19` bit Mainnet / `12–16` Testnet / `8–12` Regtest, `20`-block challenge freshness, `240`-block lease, cap 150), mandatory `<blsPk> <blsPoP> OP_2DROP` pinning, KTDIP3 Deterministic Masternodes (`protx`, BLS12-381, plus KTIP-0013 Rev 3 Shared MNs with `0xfffffffd` instant cooperative exit), and KTIP-0015 Deterministic Accrued Reward Ledger (`rewarddb`). |
| **`UPGRADE_MODELD`** | `"ModelD"` | **`200`** / **`200`** / **`200`** | Unified Block-200 Hybrid Transition Epoch absorbing PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2, P2PKH block signatures, Stake Min Depth v2 (`600` confs Mainnet $\rightarrow$ PoS live at `#602+`; `30` Testnet; `2` Regtest), Best-Kernel PoS (`STAKE_SCAN_BATCH_SIZE = 256`), `10`-seat (`5 + 5`) ADAM/PoMBL cooperative mining, PoBLS MN Coordinator handover (`800 ms` `ThreadPoSCoordAuction`, `2,500 ms` ADAM slot priority), and KTIP-0016 Model D (`45/35/20`, with `M < 25` early-MN LLMQ ramp-in) economics. `"KTLQ"` LLMQ quorum receipts are enforced from Block `202+` on Mainnet (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`; `0` TN/RT) and Block `201+` on Testnet/Regtest (`nTreasuryGovernanceStartHeight = 200` MN/TN; `100` RT). Height-gated resilience gates within `UPGRADE_MODELD`: `nAdamEmergencyLivenessHeight = 12165` (`1` TN/RT, `300s` emergency relaxation to `0`) and `nAdamQuorumResilienceHeight = 16600` (`1` TN/RT, LLMQ mid-epoch turnover fallback + inactive/PoSe-banned MN owner exclusion). |
| **`UPGRADE_TESTDUMMY`** | `"Test_dummy"` | **`-1`** (`NO_ACTIVATION_HEIGHT`) | Standard test and upgrade-harness placeholder. |

---

## 2. On-Chain Registration Scripts, BLS+PoP Pinning, Adaptive `HashX11KVS` & `PoW-Lock` Deprecation

### 2.1 Canonical Track Scripts (`Coin-Lock` & `Free Entry`) and Unconditional `10 KRISTA` Removal

Non-Masternode registration transactions use consensus-parsed output scripts (`MatchCoinLockRegistration` and `MatchPoWLockRegistration` in `src/script/standard.cpp`) combining on-chain BLS12-381 key metadata with canonical block-height `OP_CHECKLOCKTIMEVERIFY` (`< LOCKTIME_THRESHOLD = 500,000,000`, enforced by consensus under `UPGRADE_MODELD` at height `200`, and bounded by `nLockHeight <= nHeight + nRegPeriod + 2880` for Coin-Lock and `nHeight + 5760` for Zero-Coin). Permanently from `nHeight >= 1` under **`BASE_NETWORK`**, all valid registration outputs MUST prepend a two-element BLS binding prefix popped cleanly via `OP_2DROP` ahead of timelock/P2PKH evaluation:

- **Coin-Lock Script (`MINER_REGISTRATION_LOCK_AMOUNT = 250 * COIN`):**
  $$\langle \text{blsPk}_{48} \rangle \;\langle \text{blsPoP}_{96} \rangle \;\texttt{OP\_2DROP}\; \langle \text{pk}_{33} \rangle \;\texttt{OP\_DROP}\; \langle \tau \rangle \;\texttt{OP\_CLTV}\; \texttt{OP\_DROP}\; \texttt{OP\_DUP}\; \texttt{OP\_HASH160}\; \langle h_{20} \rangle \;\texttt{OP\_EQUALVERIFY}\; \texttt{OP\_CHECKSIG}$$
- **Free Entry Zero-Coin Script (`0 KRISTA`, sentinel input `0x01:0`, `IsZeroCoinPoWTransaction`):**
  $$\langle \text{blsPk}_{48} \rangle \;\langle \text{blsPoP}_{96} \rangle \;\texttt{OP\_2DROP}\; \langle \text{nonce}_{\text{LE32}} \rangle \;\langle \text{challenge}_{32} \rangle \;\langle \text{pk}_{33} \rangle \;\texttt{OP\_DROP}\; \texttt{OP\_DROP}\; \texttt{OP\_DROP}\; \langle \tau \rangle \;\texttt{OP\_CLTV}\; \texttt{OP\_DROP}\; \texttt{OP\_DUP}\; \texttt{OP\_HASH160}\; \langle h_{20} \rangle \;\texttt{OP\_EQUALVERIFY}\; \texttt{OP\_CHECKSIG}$$

**Unconditional Removal of `10 KRISTA` Funded `PoW-Lock`:** Under KTIP-0016 (`v2.3.1.0`–`v2.6.0.0`), `MatchPoWLockRegistration` is retained **exclusively** for `0 KRISTA` Free Entry (`IsZeroCoinPoWTransaction`) outputs. Any transaction containing a non-zero or non-sentinel `MatchPoWLockRegistration` output (`!IsZeroCoinPoWTransaction(tx) || txout.nValue > 0`) is rejected unconditionally with **`"bad-txns-powlock-deprecated"`** across context-free `CheckTransaction` (`src/consensus/tx_verify.cpp`), mempool `AcceptToMemoryPoolWorker`, `CheckBlock`, and `ConnectBlock` (`src/main.cpp`), block-pool extraction `ExtractBlockMinerRegEntries` (`src/adam/adam_registration.cpp`), block assembly (`src/miner.cpp`), `AutoRegisterMiner`, RPC, and Qt UI.

### 2.2 Four-Layer BLS Binding and Adaptive `"KRZC"/"SYBILV4"` `HashX11KVS` Verification

Prior to admitting any registration transaction into the mempool (`AcceptToMemoryPoolWorker`), validating inputs (`CheckInputs`), connecting a block (`ConnectBlock`), or inserting into the active validator pool (`GetAdamMinerPool`), KristaTech executes `CheckRegistrationBlsBinding` (`src/adam/adam_cache.cpp`) paired with adaptive 7-level recursive `HashX11KVS` hashing (`src/adam/adam_registration.cpp`), formalized in Algorithm 1:

```
Algorithm 1: v2.6.0.0 Registration BLS Binding, Legacy Rejection & Adaptive HashX11KVS Verification
Input : transaction tx, output txout, minerPubKey (33B compressed), blsPk (48B), blsPoP (96B),
        nNonce (uint32), challenge (32B ancestor blockHash), height H, pindexPrev, pView,
        flag fCheckUniqueness
Output: Valid / Consensus-DoS Reject Reason

1.  If txout matches MatchPoWLockRegistration AND (!IsZeroCoinPoWTransaction(tx) OR txout.nValue > 0):
      return reject("bad-txns-powlock-deprecated")   // KTIP-0016 unconditional 10-KRISTA removal

2.  CheckRegistrationBlsBinding(minerPubKey, blsPk, blsPoP, H, pindexPrev, pView, fCheckUniqueness):
      a. if !blsPk.IsValid() or !blsPoP.IsValid() then return reject("bad-txns-minerreg-missing-bls")
      b. if !blsPoP.VerifyPoP(blsPk) then return reject("bad-txns-minerreg-bls-pop")
      c. if fCheckUniqueness then:
           - Check fork-aware PinnedBLSEntry (IsBLSPubKeyPinnedToOther via MakeActiveChainPinPredicate):
             reject if bound to != minerPubKey
           - Check KTDIP3 evodb mnList.GetMNByOperator(blsPk): reject if pubKeyOwner != minerPubKey
           - Check active GetAdamMinerPool(nPoolHeight, pView) poolBlsKeys: reject if bound to != minerPubKey
           -> any collision rejects with "bad-txns-minerreg-dup-bls"

3.  If txout matches MatchCoinLockRegistration (Coin-Lock Track):
      a. Require txout.nValue >= 250 * COIN ("bad-txns-coinlock-amount-too-small")
      b. Require <= 1 Coin-Lock output/tx ("bad-txns-too-many-coinlock") & <= 1 tx/block ("bad-blk-too-many-coinlock")
      c. Require every input UTXO depth >= ADAM_COIN_LOCK_MIN_INPUT_DEPTH (100) ("bad-txns-coinlock-input-immature")
      d. Require lockTime < LOCKTIME_THRESHOLD and H + nRegPeriod <= lockTime <= H + nRegPeriod + 2880
      e. return valid

4.  Else (Free Entry Zero-Coin PoW Track, IsZeroCoinPoWTransaction):
      a. Require vin.size() == 1 (0x01:0), vout.size() == 1, nValue == 0 ("bad-txns-zerocoin-nonzero-out")
      b. Require challenge on active ancestor chain within GetZeroCoinChallengeWindow(H) = 20 blocks
         (18 blocks in mempool admission; reject "bad-txns-zerocoin-stale-challenge" / "bad-zerocoin-pow-challenge")
      c. Compute BLS-bound challenge: boundChallenge <- SHA256D(challenge || blsPk)
      d. buf[0..79] <- "KRZC"[4] || boundChallenge[32] || minerPubKey[33] || "SYBILV4"[7] || LE32(nNonce)[4]
      e. Lookup nActiveZero at pindexChallenge via GetAdamMinerPool(pindexChallenge->nHeight, pView, ..., &nActiveZero)
         extraBits <- GetAdaptivePoWExtraBits(nActiveZero) in {0, 1, 2, 3, 4} for {[0,14],[15,34],[35,69],[70,109],>=110}
         target <- GetZeroCoinPoWLimit(networkId) >> extraBits   // Main: 15..19b, Test: 12..16b, Reg: 8..12b
      f. digest <- HashX11KVS(buf, buf + 80)                     // 7-level recursive 127-branch X11KV
      g. Require digest <= target ("bad-txns-zerocoin-pow-invalid")
```

Notice the cryptographic sealing in `BuildZeroCoinRegistrationHeaderPrefix` (`src/adam/adam_registration.cpp`): `boundChallenge = SHA256D(challenge || blsPubKey)` irrevocably commits the miner's 48-byte BLS12-381 public key alongside `minerPubKey` (`33` bytes) inside the 80-byte `HashX11KVS` preimage using domain tags `"KRZC"` and `"SYBILV4"`.

**Theorem 1 (BLS Rogue-Key Resistance, Mempool Front-Run Immunity, and Legacy `PoW-Lock` Exclusion).** *Assuming BLS12-381 Proof-of-Possession soundness, SHA-256D collision resistance, and preimage/difficulty-hardness of `HashX11KVS`:*
1. *(Rogue-Key & Cross-Layer Hijack Immunity)* *No adversary can register a rogue BLS key enabling key-cancellation across aggregated pairings or clone a third party's active KTDIP3 Masternode operator BLS key or existing `poolBlsKeys` identity under a distinct `minerPubKey`.*
2. *(Mempool PoW Front-Run Immunity)* *Under `boundChallenge = SHA256D(challenge || blsPubKey)`, an attacker intercepting an unconfirmed Free Entry registration transaction in the mempool cannot reuse the victim's mined `(nNonce, challenge)` solution while substituting `blsPk_A != blsPk_V` or `pk_A != pk_V` without solving a fresh `HashX11KVS` puzzle costing $2^{15+\text{extraBits}}$ expected evaluations on Mainnet (`32,768` to `524,288` hashes).*
3. *(Unconditional Legacy `PoW-Lock` Exclusion)* *No historical or crafted `10 KRISTA` (`> 0` non-sentinel) `MatchPoWLockRegistration` output can enter the mempool, consensus blocks, or `GetAdamMinerPool` validator set.*

*Proof Sketch.* By Algorithm 1 step 2b, every registration verifies `blsPoP.VerifyPoP(blsPk)` prior to mempool or block admission, preventing rogue-key cancellation across aggregate BLS pairings (`VerifyAdamOrDip3Signature` subsequently enforces signing solely with that pinned BLS key tracked in fork-aware `PinnedBLSEntry`). Cross-layer uniqueness (step 2c plus intra-block checks `seenBlockRegBls` in `ConnectBlock`/`CheckBlock` in `src/main.cpp`) scans fork pins, `evodb` KTDIP3 operators, and active `GetAdamMinerPool` bindings, defeating cross-owner BLS cloning (**1**). Changing either `blsPk` or `minerPubKey` alters either `boundChallenge = SHA256D(challenge || blsPk)` (`buf[4..35]`) or `buf[36..68]` inside the 80-byte `HashX11KVS` input; thus a sniffed nonce satisfies `digest <= target` with probability at most $2^{-(15 + \text{extraBits})} \le 2^{-15}$ on Mainnet (`extraBits` $\in \{0..4\}$), forcing full puzzle recomputation rather than $O(1)$ key substitution (**2**). Finally, `CheckTransaction` (`src/consensus/tx_verify.cpp`) runs context-freely on every non-coinbase/non-coinstake transaction in both mempool and `CheckBlock`, immediately returning `DoS(100, "bad-txns-powlock-deprecated")` whenever `!IsZeroCoinPoWTransaction(tx) || txout.nValue > 0` for any `MatchPoWLockRegistration` script, corroborated independently in `AcceptToMemoryPoolWorker`, `ConnectBlock`, and `ExtractBlockMinerRegEntries` (**3**). $\blacksquare$

**Table 1.** *Exact Track Script Layouts, Preimage Domains, Adaptive Difficulty Targets, and Consensus Error Codes (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`).*

| Track / Rule | Collateral / Output | 80-Byte `HashX11KVS` Preimage | Adaptive Target Bits (`Main` / `Test` / `Reg`) | Key Rejection Codes (`tx_verify.cpp`, `adam_cache.cpp`, `main.cpp`) |
| :--- | :---: | :--- | :---: | :--- |
| **`Coin-Lock`** *(5 seats)* | `>= 250 KRISTA` | *(None — CLTV + BLS+PoP)* | `N/A` | `bad-txns-coinlock-amount-too-small`, `bad-txns-coinlock-input-immature`, `bad-txns-coinlock-invalid-key`, `bad-txns-minerlock-locktime`, `bad-txns-too-many-coinlock`, `bad-blk-too-many-coinlock` |
| **`Free Entry`** *(5 seats)* | `0 KRISTA` (`0x01:0` input) | `"KRZC"[4] \|\| SHA256D(chal \|\| blsPk)[32] \|\| pk[33] \|\| "SYBILV4"[7] \|\| LE32(nonce)[4]` | **`15–19`** / `12–16` / `8–12` (`+0..+4` bits, cap 150) | `bad-zerocoin-pow-format`, `bad-zerocoin-pow-uncompressed-pubkey`, `bad-zerocoin-pow-already-active`, `bad-zerocoin-pow-locktime`, `bad-zerocoin-pow-challenge`, `mempool-zerocoin-limit`, `bad-txns-zerocoin-nonzero-out`, `bad-txns-zerocoin-stale-challenge`, `bad-txns-zerocoin-pow-invalid`, `bad-blk-too-many-zerocoin-pow` |
| **Deprecated `PoW-Lock`** | `> 0 KRISTA` *(Removed)* | *(Rejected unconditionally)* | *(Removed)* | **`bad-txns-powlock-deprecated`** *(consensus, mempool, block, RPC, Qt)* |
| **All Active Tracks** | Track-dependent | Mandatory `<blsPk(48B)> <blsPoP(96B)> OP_2DROP` prefix | Pairing PoP verified | `bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls` |

---

## 3. Anti-Sybil Rate Limits, Adaptive Difficulty, UTXO Maturity & VRF Grinding Defense

Beyond cryptographic key binding, an adversary attempting to manufacture committee influence confronts four orthogonal consensus bottlenecks (Table 2):

1. **Per-Block & Per-Transaction Slot Caps (`1` Each, Disjoint Across Tracks):** Consensus (`CheckBlock`, `ConnectBlock`), mempool (`AcceptToMemoryPoolWorker`), and block assembly (`CreateNewBlock`) permit at most `1` output per registration transaction and **`1` transaction per block independently for each active track** (`ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1` and `1` `IsZeroCoinPoWTransaction` per block, with mempool accepting up to `CTxMemPool::MAX_MEMPOOL_ZEROCOIN_REGS = 16` queued Free Entry registrations under `"mempool-zerocoin-limit"`, while wallets track local `zeroCoinSentinel`). Decoupling `Coin-Lock` from `Free Entry` ensures `0 KRISTA` registration traffic can never consume `250 KRISTA` onboarding capacity.
2. **Minimum Input UTXO Depth (`100` Confirmations):** Every input funding a `Coin-Lock` transaction must have $\ge \texttt{ADAM\_COIN\_LOCK\_MIN\_INPUT\_DEPTH} = 100$ block confirmations (`AcceptToMemoryPoolWorker` and `ConnectBlock` in `src/main.cpp`), preventing single-block UTXO fan-out splits from multiplying funded identities within one epoch.
3. **Challenge Freshness (`20` Blocks), Short Lease (`240` Blocks) & Adaptive Difficulty (`15–19` Bits):** Free Entry challenges expire after **`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3 = 20` blocks** on-chain (`18` blocks in mempool admission), blocking offline key stockpiling. Leases expire after **`ADAM_ZEROCOIN_POW_REG_PERIOD_V2 = 240` blocks** (`~2` hours Mainnet; `50` blocks post-Model-D Testnet/Regtest), and `GetAdamMinerPool` retains at most **`MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150`** distinct active keys while `GetAdaptiveZeroCoinPoWLimit` escalates difficulty by `+0..+4` bits (`1x..16x`) across active pool sizes (`0–14`, `15–34`, `35–69`, `70–109`, `110+`).
4. **`100`-Block VRF Key Maturity (`ADAM_VRF_KEY_MATURITY = 100`):** To defeat last-block key grinding against `SelectAdamNodes` or PoBLS fallback ordering (`RankValidatorsByPoBLSDistance`), `GetAdamMinerPool` (`src/adam/adam_registration.cpp`) requires `currentRefHeight + 1 - keyHeight >= 100` (using `nOperatorKeyHeight` / `nRegisteredHeight` for KTDIP3 Masternodes and earliest confirmed height for `Coin-Lock`) before any validator key enters `maturedKeys`. `SelectAdamNodes` draws the primary PoBLS Coordinator uniformly over `maturedMns` (`SHA256D(adamSeed || "ADAM_MN_COORD_V6")`, falling back to `allMns` only if `maturedMns` is empty, and to non-MN miners only during cold start when `0` Active MNs exist), while `RankValidatorsByPoBLSDistance` sorts `isMatured` candidates strictly ahead of unmatured keys.

**Theorem 2 (Upper Bound on Adversarial Registration Throughput, Adaptive Work & Pool Saturation).** *Consider a computationally powerful Sybil adversary attempting to maximize concurrent active non-Masternode identities on Mainnet:*
1. *(Bounded Coin-Lock Throughput)* *Across any `2,880`-block (`24`-hour) Mainnet lease cycle, an adversary capturing `100%` of Coin-Lock block slots can maintain at most `2,880` concurrent Coin-Lock keys, requiring $2{,}880 \times 250 = 720{,}000\text{ KRISTA}$ locked in $\ge 100$-conf UTXOs.*
2. *(Capped Free Entry Saturation & Escalating Adaptive Hash Cost)* *Concurrent active Free Entry (`0 KRISTA`) keys are strictly capped at $\min(240\text{ lease blocks} \times 1, \texttt{MAX\_ZEROCOIN\_BOOTSTRAP\_MINERS\_FAIRNESS}) = 150$ active keys (`nAdmittedZeroCoin <= 150`). Filling all `150` seats from an empty pool requires $15(2^{15}) + 20(2^{16}) + 35(2^{17}) + 40(2^{18}) + 40(2^{19}) = 37{,}847{,}040 \approx 3.78 \times 10^7$ expected `HashX11KVS` evaluations, and sustaining `150` saturated seats at steady state (`110+` active keys) costs $150 \times 2^{19} = 78{,}643{,}200 \approx 7.86 \times 10^7$ expected `HashX11KVS` evaluations every `240`-block (`2`-hour) Mainnet window.*
3. *(Non-Starvation Across Active Tracks)* *Because `CheckBlock` and `ConnectBlock` enforce `nZeroCoinPoWTxCount <= 1` and `nCoinLockTxCount <= ADAM_MAX_COIN_LOCK_TX_PER_BLOCK (1)` independently, `100%` saturation of Free Entry registrations consumes `0%` of Coin-Lock block admission capacity.*

*Proof Sketch.* Claims (1) and (3) follow immediately from `CheckBlock` (`src/main.cpp`), which tracks `nZeroCoinPoWTxCount` and `nCoinLockTxCount` as disjoint counters (`<= 1` each per block), multiplied by the Mainnet Coin-Lock period (`nRegPeriod = 2,880`). For Claim (2), `GetAdamMinerPool` (`src/adam/adam_registration.cpp`) enforces `nEffectiveExpiry = min(lockTime, nTxHeight + 240)` and terminates Zero-Coin admission at `maxZeroCoinCap = 150`. Under `GetAdaptivePoWExtraBits` (`src/adam/adam_registration.cpp`), expected `HashX11KVS` work per admission doubles at thresholds `15`, `35`, `70`, and `110` active keys at `pindexChallenge` (step widths `15`, `20`, `35`, `40`, `40`), summing to $491{,}520 + 1{,}310{,}720 + 4{,}587{,}520 + 10{,}485{,}760 + 20{,}971{,}520 = 37{,}847{,}040$ hashes during initial ramp-up and $150 \times 2^{19} = 78{,}643{,}200$ hashes per `240`-block steady-state turnover. $\blacksquare$

**Theorem 3 (UTXO Splitting Resistance and Adaptive VRF Key-Grinding Immunity).** *Given `ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100`, `ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3 = 20`, and `ADAM_VRF_KEY_MATURITY = 100`: (i) a whale holding a fresh UTXO cannot amplify Coin-Lock identities within `< 100` blocks (`~50` minutes Mainnet) via `1 -> k` UTXO splitting; and (ii) no attacker observing parent entropy $\text{Seed}_H$ at height $H - 1$ can register or rotate a tailored Masternode or miner key in block $H - 1$ or mempool to gain immediate primary Coordinator eligibility or PoBLS fallback rank advantage at height $H$.*

*Proof Sketch.* Every split child UTXO created at height $H_0$ receives `coin.nHeight = H_0`, failing `H - H_0 >= 100` across both mempool (`AcceptToMemoryPoolWorker` in `src/main.cpp`) and `ConnectBlock` for the next `99` blocks (**i**). For Coordinator selection at height $H$, when Active MNs exist (`!masternodeKeys.empty()`), `SelectAdamNodes` (`src/adam/adam_election.cpp`) constructs `maturedMns` strictly from KTDIP3 MNs satisfying `currentRefHeight + 1 - nMnKeyHeight >= 100` (falling back to unmatured MNs only if zero matured MNs exist) and selects `coordinatorOut` via uniform modulo draw `SHA256D(adamSeed || "ADAM_MN_COORD_V6")`, rendering new MN/operator keys (`ProRegTx` / `ProUpRegTx`) ineligible for `100` blocks. Likewise, during `0`-MN cold start or PoBLS XOR fallback ranking (`RankValidatorsByPoBLSDistance`), `isMatured` strictly precedes unmatured keys (`maturedKeys` requiring `>= 100` confirmations). Because $\text{Seed}_H$ depends sequentially on unrevealed future coordinator VRF proofs not known `100` blocks in advance, reactive key grinding fails (**ii**). $\blacksquare$

**Table 2.** *Anti-Sybil Consensus Limits, Challenge Windows, Lease TTLs, and Maturity Constants (`src/adam.h`, `src/adam/adam_registration.cpp`, `src/txmempool.h`, `src/main.cpp`).*

| Consensus Parameter | Coin-Lock (`250 KRISTA`) | Free Entry Zero-Coin (`0 KRISTA`) |
| :--- | :---: | :---: |
| **Max Outputs / Tx & Max Txs / Block** | `1` / `tx`, **`1`** / `block` | `1` (`0x01:0`), **`1`** / `block`, **`16`** / `mempool` (`MAX_MEMPOOL_ZEROCOIN_REGS`) |
| **Input UTXO Confirmation Depth** | **`100`** confirmations (`ADAM_COIN_LOCK_MIN_INPUT_DEPTH`) | `N/A` (sentinel `0x01:0` exception) |
| **Challenge Window Freshness** | `N/A` | **`20`** blocks on-chain (`18` mempool, `V3`) |
| **Active Lease TTL (`Mainnet` / `Test-Reg Model D`)** | `2,880` (`~24h`) / `100` (`+20` wallet buffer) | `240` (`~2h`) / `50` (`+20` wallet buffer) |
| **Adaptive PoW Difficulty (`Main` / `Test` / `Reg`)** | `N/A` | **`15–19`** / `12–16` / `8–12` bits (`+0..+4` by pool size) |
| **Active Pool Cap & Per-Wallet Limit** | Uncapped pool / **`1`** active seat/wallet | **`150`** newest keys (`Fairness`) / **`1`** active seat/wallet |
| **Coordinator / Fallback VRF Maturity** | **`100`** blocks (`0`-MN cold start & PoBLS rank) | **`0`** Coordinator weight when MNs / matured CL exist |

*(Note: KTDIP3 `4,200 KRISTA` Masternodes register independently via `ProRegTx`, observe `ADAM_VRF_KEY_MATURITY = 100` blocks on `nOperatorKeyHeight` / `nRegisteredHeight`, and are strictly excluded from `vAdamMiners`. The legacy `10 KRISTA` PoW-Lock tier is unconditionally rejected via `"bad-txns-powlock-deprecated"`.)*

---

## 4. Strict 3-Tier Role Separation, `10`-Seat (`5 + 5`) Committee, `45/35/20` Economics & PoSe Proofs

### 4.1 KTIP-0016 3-Tier Architecture & Bidirectional `10`-Seat Committee Election

Activated at `UPGRADE_MODELD` (Block `200` on Mainnet, Testnet, and Regtest), KristaTech enforces **strict role isolation** between `4,200 KRISTA` Masternodes and non-Masternode cooperative miners inside `SelectAdamNodes` (`src/adam/adam_election.cpp`): every key in `masternodeKeys` (from `CDeterministicMNManager`) is removed from `minerPool` before committee election, and from **`nAdamQuorumResilienceHeight = 16600`** Mainnet (`1` Testnet/Regtest), `GetAdamMinerPoolSnapshot` (`src/adam/adam_registration.cpp`) also excludes inactive/PoSe-banned MN owner keys (`allRegisteredMnOwnerKeys`) from the ADAM miner pool so banned operators cannot spill into non-MN mining seats. Masternodes (`4,200 KRISTA`) never appear in `block.vAdamMiners` or standby miner lists and perform exclusively:
1. **Dynamic `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQs** (`floor(2N/3)+1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`), committing `99`-byte `"KTLQ"` receipts enforced from Block `202+` on Mainnet (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`) and Block `201+` on Testnet/Regtest for **`35.00%`** steady-state net Model D rewards (`35% * max(1, M) / 25` when active MNs `M < 25`, shifting unused share `1:1` to ADAM miners) paid strictly to `"KTLQ"` signers (`eff / N` each).
2. **Passive Masternode Queue** (`GetModelDPassiveMasternodePayee`), earning **`10.00%`** of net Model D rewards.
3. **PoBLS Coordinator Sequencing** (`SelectAdamNodes`), drawn uniformly over `maturedMns` via `SHA256D(adamSeed || "ADAM_MN_COORD_V6")`, with **`45s`** XOR-ranked fallback (`GetAdamFallbackCoordinatorCandidates`, `src/adam/adam_election.cpp`) selecting exclusively over Active Masternodes whenever `>= 2` Active MNs exist (falling back to non-MN miners only when `< 2` MNs exist), `800 ms` `ThreadPoSCoordAuction`, and earning **`3.00%`** on PoS blocks.

Meanwhile, `ElectDualTrackValidators` (`src/adam/adam_election.cpp`) partitions the non-MN `minerPool` ranked by $\text{SHA256D}(\text{Seed}_H \parallel \text{PubKey}_i)$ into the **`10`-seat (`5 + 5`)** cooperative miner committee formalized in Algorithm 2:

```
Algorithm 2: Role-Separated 10-Seat Dual-Track Election & Bidirectional Spillover
Input : rolling seed hashAdamSeed, full pool P, masternodeKeys, coinLockKeys,
        bootstrapKeys, vrfMaturedKeys, M = ADAM_MODELD_MINERS_COUNT (10),
        nCoinLockQuota = 5, nFreeQuota = 5
Output: primary MN coordinatorOut, elected non-MN miner committee vSelectedMinersOut (<= 10),
        ordered standby list vStandbyMinersOut

1.  // Role Separation (src/adam/adam_election.cpp SelectAdamNodes; src/adam/adam_registration.cpp GetAdamMinerPoolSnapshot):
    minerPool <- [k in P : k not in masternodeKeys]
    if |minerPool| < nAdamThresholdModelD then return false

2.  // Coordinator Election (Primary uniformly over matured Active MNs):
    if !masternodeKeys.empty() then
      drawMns <- !maturedMns.empty() ? maturedMns : allMns
      hCoord <- SHA256D(hashAdamSeed || "ADAM_MN_COORD_V6")
      coordinatorOut <- drawMns[hCoord mod |drawMns|]
      excludedCoord <- null                    // MNs are already disjoint from minerPool
    else                                       // Cold-start fallback (0 active MNs)
      coordinatorOut <- best MinerRank in (matured coinLock -> coinLock -> bootstrap -> any miner)
      if |minerPool| > M then excludedCoord <- coordinatorOut

3.  // ElectDualTrackValidators(hashAdamSeed, minerPool, coinLockKeys, excludedCoord, 10, ..., 5, 5):
    a. Rank minerPool \ {excludedCoord} ascending by MinerRank.hash = SHA256D(hashAdamSeed || key)
    b. Split preserving MinerRank order into:
         vCoinLockRanked (250 KRISTA Coin-Lock keys)
         vFreeRanked     (0 KRISTA Free Entry + Block 1..199 Bootstrap keys)
    c. electCount <- min(10, |rankedPool|)
       nTakeCoinLock <- min(|vCoinLockRanked|, min(5, electCount))
       nTakeFree     <- min(|vFreeRanked|, min(5, electCount - nTakeCoinLock))
    d. // Bidirectional Spillover (if nTakeCoinLock + nTakeFree < electCount):
       Pass 1: add min(electCount - taken, |vCoinLockRanked| - nTakeCoinLock) extra Coin-Lock seats
       Pass 2: add min(electCount - taken, |vFreeRanked| - nTakeFree) extra Free Entry seats
    e. Merge taken seats and sort ascending by MinerRank.hash -> vSelectedMinersOut
    f. vStandbyMinersOut <- remaining vCoinLockRanked || remaining vFreeRanked (same-track fallback)
```

KristaTech enforces these committee invariants at compile time (`src/adam.h`, `src/consensus/params.h`) and chain startup (`src/chainparams.cpp`):
- `ADAM_MODELD_COIN_LOCK_TRACK_QUOTA (5) + ADAM_MODELD_FREE_TRACK_QUOTA (5) == ADAM_MODELD_MINERS_COUNT (10)`
- `nAdamThresholdModelD <= ADAM_MODELD_MINERS_COUNT` (`5 <= 10` Mainnet & Regtest; `3 <= 10` Testnet), relaxing by `1` every `60s` (`ADAM_THRESHOLD_RELAXATION_SLOT_SECS`) after `120s` (`ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS`) down to `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`, with `ADAM_SLOT_PRIORITY_WINDOW_MS = 2,500 ms` priority protection. From **`nAdamEmergencyLivenessHeight = 12165`** Mainnet (`1` Testnet/Regtest) and **`EMERGENCY_LIVENESS_TIMEOUT_SECS = 300`** (`src/consensus/adam_state_machine.h`), `GetAdamEffectiveThreshold` (`src/consensus/params.h`) relaxes further below `3` down to `0` (`300s -> 2`, `360s -> 1`, `420s+ -> 0`), and `SelectAdamNodes` permits `< 3` (down to `0`) non-MN miners whenever an active MN Coordinator exists.
- **Same-Track Standby Substitution:** After `ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS = 60s`, `ResolveAdamCommitteeForTime` / `ValidateAdamCommitteeForTime` (`src/adam/adam_election.cpp`) substitutes silent seats every `30s` strictly with ranked standbys from the **same track** (`Coin-Lock` $\leftrightarrow$ `Coin-Lock`, `Free Entry` $\leftrightarrow$ `Free Entry`).
- **LLMQ Bootstrap Fallback & Mid-Epoch Turnover Resilience (`nAdamQuorumResilienceHeight = 16600`):** When fewer than `5` Active MNs exist during network bootstrap, `ElectQuorumMembers` (`src/llmq.cpp`) admits all real MNs first and caps fallback Coin-Lock LLMQ seats strictly at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` before admitting Bootstrap and Zero-Coin candidates. Additionally, from `nAdamQuorumResilienceHeight = 16600` Mainnet (`1` Testnet/Regtest), if epoch snapshot survivors drop below `5`, `ElectQuorumMembers` deterministically tops up `fallbackMns` from currently valid MNs to prevent quorum stalls during mid-epoch MN turnover.

### 4.2 KTIP-0016 `45 / 35 / 20` Model D Economics, KTIP-0015 `rewarddb` & PoSe Scoring

After deducting the fixed **`7.00%`** stateless `240`-block epoch Base Developer Treasury (`GetBlockBaseTreasurySplit` / `GetEpochBaseTreasuryPayout`; `1.19000000 KRISTA`/block in Period 0), Model D distributes the **`93.00%` Net Pool** (`15.81000000 KRISTA`/block in Period 0, `2,880` blocks/day, `-2.15%` decay every `259,200` blocks) as **`45 / 35 / 20`**:
- **Masternodes (`45.00%` steady-state Net Pool + `3%` PoS Coordinator):** `10.00%` Passive MN (`1.58100000 KRISTA`/block, `4,553.28`/day) + `35.00%` steady-state Signer-Only LLMQ (`5.53350000 KRISTA`/block, `15,936.48`/day when `M >= 25`; `35% * max(1, M) / 25` when `M < 25` with unused share shifted `1:1` to ADAM miners; `eff / N` per `"KTLQ"` signer) — accrued in `rewarddb`.
- **ADAM `10`-Seat Miner Committee (`35.00%` steady-state base Net Pool + `M < 25` ramp surplus):** `5.53350000 KRISTA`/block (`15,936.48`/day), paying **`3.50%` (`0.55335000 KRISTA`) per solved seat** at steady state (`17.5%` for `5` Coin-Lock seats + `17.5%` for `5` Free Entry seats; up to `68.60%` / `1.08456600 KRISTA`/seat when `M < 5`) — accrued in `rewarddb`.
- **Block Producer (`20.00%` + `100%` tx fees):** PoW `20.00%` (`3.16200000 KRISTA` + fees, immediate `vout[0]` folding matching flush); PoS `17.00%` Staker (`2.68770000 KRISTA` + fees, immediate coinstake via Best-Kernel `STAKE_SCAN_BATCH_SIZE = 256` from `#602+` Mainnet) + `3.00%` PoS Coordinator (`0.47430000 KRISTA`, `800 ms` `ThreadPoSCoordAuction`, accrued in `rewarddb`).
- **Unclaimed LLMQ / Miner Slots:** `50%` immediate `OP_RETURN <"KTBRN">` Burn + `50%` Accrued Treasury (`rewarddb`).
- **KTIP-0015 `rewarddb` Settlement (`BASE_NETWORK`, Block `1+`):** Emission-scaled auto-flush threshold `max(0.01, GetBlockValue * 21 / 85)` (`4.20000000 KRISTA` in Period 0), `2,880`-block (`24h`) inactivity auto-flush (`>= 0.0001 KRISTA`), `259,200`-block (`90d`) sub-dust burn prune, max `16` flushes/block, strict 1-block-lag FIFO ordering.
- **On-Chain PoSe Scoring (`CDeterministicMNManager::ProcessBlock`, `src/evo/deterministicmns.cpp`):** Because MNs are excluded from `vAdamMiners`, committee/standby displacement no longer penalizes MNs. Instead, verified `"KTLQ"` signers (`vVerifiedLlmqSigners`) and the active signing Coordinator (`signingCoordKey`) each recover **`-5` PoSe penalty**; ONLY a missed primary Coordinator replaced on-chain (`missedPrimaryCoordKey`) accrues **`+5` PoSe penalty**; and LLMQ non-signers incur **`0` penalty** (with `nPoseReviveCooldownBlocks = 120` on Mainnet, `12` Testnet/Regtest).

**Theorem 4 (Strict Role Separation, `10`-Seat Bidirectional Quorum Liveness, LLMQ Bootstrap Cap & PoSe Soundness).** *Under KTIP-0016 (`v2.6.0.0`):*
1. *(Zero Cross-Role Interference)* *No KTDIP3 Masternode (`4,200 KRISTA`) can appear in `vAdamMiners` or standby lists (and from `nAdamQuorumResilienceHeight = 16600`, inactive/PoSe-banned MN owner keys are excluded from the ADAM miner pool via `GetAdamMinerPoolSnapshot`), eliminating MN-vs.-miner seat competition and ensuring committee/standby omissions never modify Masternode PoSe scores.*
2. *(Bounded Committee Spillover, Quorum Resilience & LLMQ Cap)* *Under Algorithm 2, vacant capacity in either `Coin-Lock` (`5` seats) or `Free Entry` (`5` seats) is absorbed cleanly by the complementary miner track up to `10` seats without deadweight slots; baseline threshold `T = 5` (relaxing to `4` at `120s`, `T_min = 3` at `>= 180s`, and—from `nAdamEmergencyLivenessHeight = 12165`—further down to `2/1/0` at `300s/360s/420s+` when an active MN Coordinator exists) guarantees uninterrupted block assembly even if an entire track or pool temporarily stalls; and whenever `< 5` Active MNs exist during bootstrap, Coin-Lock fallback LLMQ participation cannot exceed `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` seats (while from `16600` mid-epoch turnover fallback tops up valid MNs whenever snapshot survivors `< 5`).*
3. *(PoSe & `"KTLQ"` Incentive Compatibility)* *Under `-5` recovery for `"KTLQ"` signers and active signing Coordinators, `+5` penalty solely for missed primary Coordinators, `0` penalty for LLMQ non-signers, and `35% / N` (`M < 25` scaled) signer-only LLMQ payouts with `50/50` unclaimed burn/treasury forfeiture, an honest Masternode maximizes both its `rewarddb` revenue and PoSe uptime strictly by participating on time without risking transient delay bans.*

*Proof Sketch.* `SelectAdamNodes` (`src/adam/adam_election.cpp`) constructs `minerPool` strictly as $\{k \in P \mid k \notin \texttt{masternodeKeys}\}$ before invoking `ElectDualTrackValidators` (and `GetAdamMinerPoolSnapshot` excludes `allRegisteredMnOwnerKeys` from `nAdamQuorumResilienceHeight = 16600`), and `ProcessBlock` (`src/evo/deterministicmns.cpp`) updates `nPoSePenalty` exclusively via `vVerifiedLlmqSigners` (`-5`), `signingCoordKey` (`-5`), and `missedPrimaryCoordKey` (`+5`) (**1**). In Algorithm 2 step 3, `nTakeCoinLock + nTakeFree` initializes to $\min(|C|, 5) + \min(|F|, 5)$ and Passes 1–2 fill up to $\min(10, |C|+|F|)$, preserving full `10`-seat utilization whenever $|C|+|F| \ge 10$; `GetAdamEffectiveThreshold` (`src/consensus/params.h`) drops from `5` (`4` at `120s`, `3` at `180s+`) to `3`, and from `nAdamEmergencyLivenessHeight = 12165` drops below `3` down to `0` (`300s -> 2`, `360s -> 1`, `420s+ -> 0`) while `SelectAdamNodes` permits `< 3` non-MN miners under an active MN Coordinator; `ElectQuorumMembers` (`src/llmq.cpp`) tops up `fallbackMns` from currently valid MNs if epoch snapshot survivors `< 5` (at `>= 16600`) and bounds primary Coin-Lock bootstrap fallback to `min(|vCoinLockRanked|, 2)` before admitting Bootstrap and Zero-Coin candidates (**2**). Finally, `ComputeModelDLlmqPayments` (`src/masternode-payments.cpp`) routes `P_LLMQ / N` strictly to `qsigReceipt.GetSignerIndices(N)`, crediting `0` to non-signers and sending uncollected slots `50%` to `OP_RETURN <"KTBRN">` and `50%` to `rewarddb` Treasury, so withholding a `"KTLQ"` or Coordinator signature strictly loses expected payout (`0.3689 KRISTA` at $N=15$ per `"KTLQ"` block; `0.4743 KRISTA` per PoS Coordinator block) and forfeits `-5` PoSe recovery (or incurs `+5` PoSe penalty if primary Coordinator) (**3**). $\blacksquare$

**Theorem 5 (Permanent Zero-Capital Access, Track Non-Crowding-Out & KTIP-0015 `rewarddb` Alignment).** *For all pool sizes at height $H \ge 200$ (`UPGRADE_MODELD`):*
1. *(Coin-Lock Crowding-Out Immunity & Permanent `5`-Seat Free Entry)* *Increasing `250 KRISTA` Coin-Lock keys arbitrarily ($n_{\text{CL}} \to \infty$) caps primary Coin-Lock seats at `ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5` whenever $|vFreeRanked| \ge 5$, preserving `5` permanent Equal-Work committee seats (`5 x 3.50% = 17.50%` steady-state net reward = `2.76675000 KRISTA`/block in Period 0) for `0 KRISTA` Free Entry miners.*
2. *(Exact `45/35/20` Conservation & Dust-Free `rewarddb` Convergence)* *Every solved ADAM seat earns an identical `1/10` (`3.50%` steady state = `0.55335000 KRISTA` in Period 0, plus `M < 25` LLMQ ramp surplus), accruing in `rewarddb` without creating per-block sub-KRISTA UTXOs and flushing cleanly at zero transaction fee once accumulated balance reaches `4.20000000 KRISTA` (or after `2,880` blocks inactivity if `>= 0.0001 KRISTA`), preserving exact block-level satoshi conservation.*

*Proof Sketch.* In `ElectDualTrackValidators` (`src/adam/adam_election.cpp`), `nTakeCoinLock` is bounded by `min(|vCoinLockRanked|, min(5, electCount))` (`<= 5`), `nTakeFree` immediately claims `min(|vFreeRanked|, min(5, electCount - nTakeCoinLock))` (`= 5` whenever $|vFreeRanked| \ge 5$ and `electCount == 10`), and extra Coin-Lock seats in Pass 1 execute only if `nRemainingSeats > 0`, proving `Free Entry` never loses any of its `5` seats to Coin-Lock scaling (**1**). Under `ComputeModelDValidatorSeatPayments` (`src/masternode-payments.cpp`), `nPartSplitTotal` (`35%` base plus `M < 25` LLMQ ramp surplus) divides equally across `vCommitteeMiners.size() = 10` (`55,335,000` sat/seat steady-state in Period 0 with `0` remainder), routing into `rewarddb` via `PrepareBlock` where `SelectFlushesForHeight` (1-block-lag FIFO, max `16` flushes/block) settles `>= max(0.01, GetBlockValue * 21 / 85)` (`4.20000000 KRISTA` Period 0) cleanly inside coinbase/coinstake (**2**). $\blacksquare$

**Table 3.** *KTIP-0016 3-Tier Role & Committee Architecture (`v2.6.0.0`, `UPGRADE_MODELD` at Block `200`, Period 0 `15.81 KRISTA` Net).*

| Role / Track | Collateral & Gate | Role / Seat Quota | Spillover / Fallback Policy | Net Share (`93%` $R$) | Period 0 / Block (`Day`) & Settlement |
| :--- | :--- | :---: | :--- | :---: | :--- |
| **Masternodes (`KTDIP3`)** | `4,200 KRISTA` (`protx`, BLS12-381) | **Excluded from `vAdamMiners`** (`LLMQ 5..15` + Passive + Coord) | Coord: `SHA256D("ADAM_MN_COORD_V6")`, `45s` XOR MN fallback (`>=2` MNs) | **`45.00%`** (`10%` Passive + `35%` `"KTLQ"` LLMQ) + `3%` PoS Coord | `1.5810` Passive (`4,553.28`/d) + `5.5335` LLMQ (`15,936.48`/d, ramps `M/25` when `M<25`); **`rewarddb`** (`-5`/`+5`/`0` PoSe) |
| **ADAM `Coin-Lock`** | `250 KRISTA` CLTV (`100+` conf inputs) | **`5` Dedicated Seats** (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA`) | Bidirectional spillover to `Free Entry` up to `10`; `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` (`<5` MNs) | **`17.50%`** (`5 x 3.50%`) | `2.76675000` (`0.55335000`/seat + ramp surplus); **`rewarddb`** (`4.20` flush) |
| **ADAM `Free Entry`** | `0 KRISTA` (`0x01:0`, `HashX11KVS` `15–19b`) | **`5` Permanent Seats** (`ADAM_MODELD_FREE_TRACK_QUOTA`) | Bidirectional spillover to `Coin-Lock` up to `10`; pool cap `150` | **`17.50%`** (`5 x 3.50%`) | `2.76675000` (`0.55335000`/seat + ramp surplus); **`rewarddb`** (`4.20` flush) |
| **Block Producer** | PoW Miner / `PoS + PoL (1x–3x)` Staker | `1` Block Producer / block | PoW `20%` immediate `vout[0]`; PoS `17%` Staker + `3%` Coord | **`20.00%`** + `100%` tx fees | `3.16200000` (`9,106.56`/d; PoS: `2.6877` + `0.4743` Coord in `rewarddb`) |
| **Unclaimed Slots** | Unsigned LLMQ / Empty ADAM Seat | Dynamic | `50%` Immediate Burn + `50%` Accrued Treasury | Dynamic | `OP_RETURN <"KTBRN">` (`0` UTXO) + `rewarddb` Treasury |

---

## 5. Persistent Cache (`adamregcache_v5`), Wallet Automation & Qt Miner Hub

### 5.1 Cold-Start Registration Index (`adamregcache_v5`) and Sentinel `0x01:0` Safety

Scanning tens of thousands of historical blocks from disk on cold restart to reconstruct live active `Coin-Lock` and `Free Entry` registries plus `blsPubKey` pins would stall node startup and RPC queries (`getadamminers`). KristaTech eliminates historical block scans via a dedicated persistent LevelDB store **`adamregcache_v5`** (`src/txdb.h`; `src/adam/adam_registration.cpp`) caching `CAdamBlockRegStateCache` (`vRecentBlockRegs` of `CCachedBlockRegEntry` tuples including `blsPubKey`, plus `vBootstrapBlockKeys`), alongside fork-aware `PinnedBLSEntry` tracking `blockHash` + `MakeActiveChainPinPredicate` so disconnected orphaned blocks never permanently poison a key's BLS binding.

For zero-balance Free Entry `0x01:0` outpoints, `wallet.dat` and `CheckTransaction` (`src/consensus/tx_verify.cpp`) maintain strict safety invariants: (a) consensus grants a bounded validation exemption exclusively for `IsZeroCoinPoWTransaction` outputs meeting the adaptive `HashX11KVS` `"KRZC"/"SYBILV4"` threshold and single-per-block cap; (b) `wallet.dat` treats sentinel `0x01:0` outpoints identically to coinbase inputs (preventing false local double-spend conflict locks) and commits Free Entry transactions to `wallet.dat` strictly after mempool acceptance succeeds.

### 5.2 Automated Wallet State Machine (`AutoRegisterMiner`) & Qt Miner Hub

When mining/generation is enabled (`setgenerate true` or `gen=1`), `BitcoinMiner` (`src/miner.cpp`) gates background registration purely on `!amnodeman.GetActiveMasternodesCopy().empty()` (unblocking non-MN nodes) and executes Algorithm 3 (`AutoRegisterMiner`, `src/miner_autoreg.cpp`):

```
Algorithm 3: Automated Track-Balanced Registration & Upgrade Engine (AutoRegisterMiner)
Input : Node IBD / masternodeSync status, wallet lock state, GetAdamMinerPoolDetailed(H),
        matured (>= 100-conf) spendable balance B_mature, nLastRegSendHeight
Output: Automatic Coin-Lock (250) or Free Entry (0) registration broadcast, or idle return

1.  Wait if !Params().IsRegTestNet() and (IsInitialBlockDownload() or (IsModelDActive(H+1) and !masternodeSync.IsSynced()))
2.  Scan active & pending wallet registrations across tracks:
      - If wallet holds active masternode or coin_lock with remaining lock > 240 Mainnet (> 15 post-Model-D Test/Reg):
          return (already covered)
      - If wallet holds unfunded seat (zerocoin_pow or bootstrap):
          if !(IsModelDActive(H) and B_mature >= 250.01 KRISTA) then return
          else proceed to upgrade 0 -> 250 KRISTA Coin-Lock!
3.  Check mempool/unconfirmed wallet regs and 50-block spam throttle (H - nLastRegSendHeight < 50 -> return)
4.  Unlock check; derive deterministic minerBlsKey = DeriveBLSFromCKey(privKey) + blsPoP (SignPoP)
5.  Check Coin-Lock quota availability, stagger turn & matured balance B_mature (>= 100-conf):
      a. [Auto Coin-Lock (250 KRISTA)]:
         If IsModelDActive(H) [H >= 200] AND B_mature >= 250.01 KRISTA AND
            (fWalletRenewingCoinLock OR (nOtherActiveCoinLocks + nPendingOtherCoinLocks < 5 AND IsCoinLockStaggerTurn(H, pubkey))):
           Submit 250 KRISTA Coin-Lock via CCoinControl (>=100-conf UTXOs, lock = H + 2900 Mainnet)
           // Expired unconfirmed self-send TX_ADAM_COINLOCK txs are auto-abandoned by
           // CWallet::SweepExpiredCoinLockRegistrations (src/wallet/wallet.cpp)
      b. [Auto Free Entry Zero-Coin PoW (0 KRISTA, permanent & always open)]:
         Else if wallet holds NO active unfunded seat AND zeroCoinSentinel not in mempool:
           Solve adaptive HashX11KVS("KRZC"..."SYBILV4", 15-19b Mainnet) on background threads
           (refreshing challenge automatically after 12 blocks of tip drift)
           Submit 0-KRISTA reg with 0x01:0 sentinel (lock = H + GetZeroCoinRegPeriod(H+1) + 20 = H + 260 Mainnet)
```

**Theorem 6 (Sentinel `0x01:0` Non-Conflict Soundness and `adamregcache_v5` Reorg Invariance).** *Across node restarts, chain reorganizations, and automated `0 -> 250 KRISTA` promotions:*
1. *(Zero False Conflict)* *Treating `0x01:0` identically to non-conflicting sentinel inputs inside `wallet.dat` alongside post-mempool commitment guarantees zero spendable UTXO corruption and isolates at most `1` active Free Entry (`0 KRISTA`) and `1` active Coin-Lock (`250 KRISTA`) seat per wallet alongside unlimited Masternodes.*
2. *(Reorg & Cold-Start Invariance)* *Because `PinnedBLSEntry` binds pins to specific `blockHash` records validated via `MakeActiveChainPinPredicate`, and `adamregcache_v5` indexes block-level extracted entries keyed by block hash, disconnected forks never lock out honest keys on the winning chain and cold-start queries reconstruct the exact consensus pool in milliseconds.*

*Proof Sketch.* Standard wallet UTXOs are never spent by Zero-Coin transactions (`nValue == 0`, single sentinel `vin[0] = 0x01:0`), so exempting `0x01:0` from UTXO conflict maps while gating persistence strictly behind `AcceptToMemoryPoolWorker` prevents rejected or stale registrations from polluting `wallet.dat` (**1**). Furthermore, `CheckRegistrationBlsBinding` queries `MakeActiveChainPinPredicate(pindexPrev)` (`src/adam/adam_cache.cpp`), dynamically ignoring pinned keys whose recorded `blockHash` no longer resides in `chainActive`, while `InitializeAdamMinerRegCache` (`src/adam/adam_registration.cpp`) validates `cachedState.hashBestBlock` against `chainActive.Contains` and `cachedGenesisHash` before replaying only delta blocks, guaranteeing deterministic equivalence between `adamregcache_v5` reads and full block scans (**2**). $\blacksquare$

**Table 4.** *Operational Interface Summary: RPCs, Automated Wallet Logic & Qt Miner Hub (`src/rpc/mining.cpp`, `src/miner_autoreg.cpp`, `src/qt/kristatech/minerhubwidget.cpp`).*

| Interface Layer | Exposed Entrypoint / Feature | Capabilities & Safeguards |
| :--- | :--- | :--- |
| **JSON-RPC Commands** | `registerminer "lock\|pow" [target] [addr_or_pk]`<br>`getadamminers`<br>`getadammininginfo`<br>`-adamminerseed` *(Regtest only)* | Derives BLS+PoP, selects `>= 100`-conf UTXOs for `250 KRISTA` Coin-Lock, rejects legacy `PoW-Lock` / IBD / duplicate keys; queries `adamregcache_v5`; reports live adaptive PoW, `pool_cap: 150`, `llmq_ramp_target_mns: 25`, `active_mns`, `llmq_effective_pct`, `adam_effective_pct`, and `45/35/20` track telemetry; `20` deterministic keys on `-regtest` |
| **`AutoRegisterMiner`** | Background worker in `setgenerate` / `gen=1` | `50`-block spam throttle; `IsCoinLockStaggerTurn` anti-collision staggering (`src/miner_autoreg.cpp`); prioritizes `Coin-Lock` (`< 5` seats or renewal) at `>= 200` when `>= 250.01 KRISTA` matured; auto-promotes `0 -> 250 KRISTA`; solves adaptive `Free Entry` asynchronously; `CWallet::SweepExpiredCoinLockRegistrations` (`src/wallet/wallet.cpp`) auto-abandons expired unconfirmed self-send `TX_ADAM_COINLOCK` txs |
| **Qt Miner Hub UI** | `MINER HUB` TopBar tab (`minerhubwidget.cpp`) | `2` active track cards (`Dedicated Seat — Coin-Lock (250 KRISTA)` [`5` seats, `17.5%`] & `Free Entry — Zero-Coin PoW (0 KRISTA)` [`5` seats, `17.5%`, cap `150`]); `5`-metric strip (`My Registered Seats`, `Rewards Won`, `Total Earned`, `Immature (101 Conf)`, `Accruing (Auto-Flush)` with `+N pending flush (~Xb)` suffix); live `Block Puzzles` counter; `All`/`Active`/`Elected`/`Ext RPC`/`VPS MN`/`Expired` filters; `F11` full-screen mode |

---

## 6. Design Trade-Offs, Historical Evolution & Conclusion

**Design Trade-Offs.** Three deliberate architectural choices govern KristaTech's `v2.6.0.0` onboarding system:
1. **`1`-Per-Block Independent Slot Velocity vs. Burst Onboarding:** Limiting consensus blocks strictly to `1` accepted Free Entry registration per `30`-second block (`"bad-blk-too-many-zerocoin-pow"`) while permitting up to `MAX_MEMPOOL_ZEROCOIN_REGS = 16` pending Free Entry registrations in the mempool (`"mempool-zerocoin-limit"`) bounds on-chain registration velocity at `2,880` entries per track per day, acting as an anti-Sybil shock absorber while allowing legitimate organic onboarding to queue cleanly in the mempool.
2. **`240`-Block Lease & Adaptive `15–19` Bit PoW vs. Perpetual Zero-Coin Persistence:** Capping `0 KRISTA` Free Entry leases at `240` blocks (`~2` hours) and `150` active keys with `1x..16x` adaptive difficulty forces periodic work renewal and prevents zombie keys from diluting active miners—naturally incentivizing progression along the `0 -> 250 -> 4,200 KRISTA` ladder.
3. **Strict 3-Tier Role Isolation (`MN` vs. `5` Coin-Lock + `5` Free Entry) vs. Monolithic Pools:** Removing `4,200 KRISTA` Masternodes from `vAdamMiners` and retiring `10 KRISTA` Funded `PoW-Lock` simplifies consensus state, decouples LLMQ/PoBLS finality from cooperative mining, and concentrates miner rewards cleanly across `10` seats (`0.55335000 KRISTA`/solved seat in Period 0, plus early-MN ramp-in uplift when `M < 25`).

**Historical Evolution Note (`v2.0.0.1` $\rightarrow$ `v2.6.0.0`).** Prior releases (`v2.0.0.1`–`v2.2.0.0`) utilized granular `Consensus::UpgradeIndex` flags (`22 -> 15` entries prior to the `15 -> 3` consolidation, retiring `19` legacy flags: `UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, `UPGRADE_POMBL`), a `15`-seat (`8 MN + 2 Coin-Lock + 3 PoW-Lock + 2 Free`) / `11`-seat (`7 + 1 + 3`) committee layout, and an intermediate `10 KRISTA` Funded `PoW-Lock` tier (`"KRPL"`/`"POWLKv4"`). In `v2.3.1.0` (`PROTOCOL_VERSION = 71009`, KTIP-0016), all obsolete flags were retired into the consolidated 3-entry `UpgradeIndex` (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`), Masternodes were separated exclusively into LLMQ/Passive/Coordinator duties (`45%` + `3%` PoS Coord), and `10 KRISTA` `PoW-Lock` was unconditionally deprecated (`"bad-txns-powlock-deprecated"`), leaving strictly the `10`-seat (`5 Coin-Lock + 5 Free Entry`, `35%`) non-MN miner committee. Refinements in `v2.4.0.0` (`PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`, `SHMN_OFFER_PROTO_VERSION = 71011`) introduced `adamregcache_v5`, early-MN LLMQ ramp-in when `M < 25`, Best-Kernel PoS block selection with an `800 ms` grace window (`2500 ms` total solution auction), KTIP-0013 trustless shared masternode `0xfffffffd` payout parity, `"KTLQ"` quorum activation (`202+` Mainnet / `201+` Testnet & Regtest), and PoS enforcement at `#602+`. Subsequent `v2.5.0.0`–`v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_JOIN_PROTO_VERSION = 71013`) updates added `nAdamEmergencyLivenessHeight = 12165` (`300s` relaxation to `0`), `nAdamQuorumResilienceHeight = 16600` (LLMQ mid-epoch turnover fallback and inactive/PoSe-banned MN owner exclusion), `IsCoinLockStaggerTurn`, `CWallet::SweepExpiredCoinLockRegistrations` (plus explicit `"abandoned"` boolean in `WalletTxToJSON` and fee-only self-send visibility in `ListTransactions`), KTIP-0013 P2P marketplace (`shmnoffer`/`shmnjoin`/`shmnocancel`), and zero-OpenSSL / Qt6 / SQLite3 modernization.

**Conclusion.** Unifying KTIP-0009, KTIP-0013, KTIP-0015, and KTIP-0016 in KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) achieves permissionless zero-barrier mining alongside rigorous Byzantine Sybil defense and clean role separation. Through the 3-epoch `UpgradeIndex` (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`), mandatory `<48B blsPk> <96B blsPoP> OP_2DROP` script pinning, BLS-committed adaptive `HashX11KVS` Free Entry challenges (`"KRZC"/"SYBILV4"`, `15–19` bits Mainnet, `20`-block window, cap `150`, mempool queue `16`, consensus `1`/block), unconditional `10 KRISTA` `PoW-Lock` rejection (`"bad-txns-powlock-deprecated"`), `100`-block UTXO and VRF key maturity, persistent `adamregcache_v5` indexing, `IsCoinLockStaggerTurn` + `SweepExpiredCoinLockRegistrations` wallet hygiene, KTIP-0015 `rewarddb` dust-free settlement (`4.20 KRISTA` threshold, `'U'` undo auto-unwind), and role-separated `5 + 5` (`10`-seat) miner partitioning alongside `45/35/20` (with `M < 25` ramp-in), `nAdamEmergencyLivenessHeight = 12165`, and `nAdamQuorumResilienceHeight = 16600`, KristaTech empowers every participant—from a `0 KRISTA` CPU miner to a `4,200 KRISTA` Masternode—to secure consensus under **Equal Work $\rightarrow$ Equal Pay** without Sybil capture, role conflict, or key hijacking.

---

## References

[1] J. Douceur, "The Sybil Attack," *Proc. International Workshop on Peer-to-Peer Systems (IPTPS)*, LNCS vol. 2429, pp. 251–260, 2002.  
[2] C. Dwork and M. Naor, "Pricing via Processing or Combating Junk Mail," *Proc. CRYPTO*, LNCS vol. 740, pp. 139–147, 1992.  
[3] S. Nakamoto, "Bitcoin: A Peer-to-Peer Electronic Cash System," Whitepaper, 2008.  
[4] D. Boneh, M. Drijvers, and G. Neven, "Compact Multi-Signatures for Smaller Blockchains (PoP Security)," *Proc. ASIACRYPT*, LNCS vol. 11273, pp. 435–464, 2018.  
[5] T. Ristenpart and S. Yilek, "The Power of Proofs-of-Possession: Securing Multiparty Signatures against Rogue-Key Attacks," *Proc. EUROCRYPT*, LNCS vol. 4515, pp. 228–245, 2007.  
[6] A. Back, "Hashcash - A Denial of Service Counter-Measure," Technical Report, 2002.  
[7] P. Todd, "BIP-65: OP_CHECKLOCKTIMEVERIFY," *Bitcoin Improvement Proposals*, 2014.  
[8] R. Pass and E. Shi, "FruitChains: A Fair Blockchain," *Proc. ACM PODC*, pp. 315–324, 2017.  
[9] B. Yu, J. Liu, A. Sakzad, S. Nepal, R. Steinfeld, P. Rimba, and M. H. Au, "Platform-Independent Secure Blockchain Consensus via VRF Committee Sampling," *IEEE Access*, 2019.  
[10] M. Castro and B. Liskov, "Practical Byzantine Fault Tolerance," *ACM TOCS*, vol. 20, no. 4, 2002.  
[11] E. Kokoris-Kogias et al., "OmniLedger: A Secure, Scale-Out, Decentralized Ledger via Sharding," *Proc. IEEE S&P*, pp. 583–598, 2018.  
[12] S. Eskandari et al., "SoK: Transparent Dishonesty: Front-Running Attacks on Blockchain," *Proc. Financial Cryptography*, pp. 170–189, 2020.  
[13] KristaTech Core Contributors, *KTIP-0006 (Model D)*, *KTIP-0009 (Miner Registration)*, *KTIP-0010 (Liveness & Equal Work)*, *KTIP-0015 (Deterministic Accrued Reward Ledger `rewarddb`)*, and *KTIP-0016 (Architectural Simplification & 3-Tier Role Separation)*, 2026.  
[14] KristaTech Core Contributors, *Non-Masternode Miner Registration Specification (`doc/Miner_Registration.md`)* and `src/adam/{adam_cache,adam_election,adam_puzzle,adam_registration}.cpp`, `src/consensus/{params.h,upgrades.cpp,tx_verify.cpp}`, `src/miner_autoreg.cpp`, `src/wallet/wallet.cpp`, `src/evo/deterministicmns.cpp`, `src/masternode-payments.cpp`, `src/main.cpp`, `src/rpc/mining.cpp`, `src/qt/kristatech/minerhubwidget.cpp` (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`), 2026.
