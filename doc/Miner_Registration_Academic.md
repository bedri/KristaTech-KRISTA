# Dual-Track Non-Masternode Miner Registration, BLS+PoP Key Binding, and Quota-Isolated Committee Selection in KristaTech

**Protocol Target:** KristaTech Core `v2.0.0.1` (`PROTOCOL_VERSION = 71001`, KTIP-0006, KTIP-0009, KTIP-0010)  
**Implementation Modules:** `src/adam.h`, `src/adam.cpp`, `src/main.cpp`, `src/rpc/mining.cpp`, `src/qt/kristatech/minerhubwidget.cpp`  
**Document Classification:** Formal Validator Onboarding, Anti-Sybil & Quota-Allocation Specification

---

**Abstract**

Committee-based hybrid blockchains must navigate a fundamental onboarding trilemma: permissionless zero-capital entry invites catastrophic Sybil flooding in uniform lotteries, while high flat collateral gates exclude resource-constrained CPU/GPU miners from decentralized validation. We formalize the **Dual-Path Non-Masternode Miner Registration** and **Dual-Track Committee Quota Election** architecture (`ElectDualTrackValidators`) deployed in KristaTech Core `v2.0.0.1` (`PROTOCOL_VERSION = 71001`, `KTIP-0009`). Non-Masternode operators onboard along three explicit economic tiers verified directly at UTXO and mempool admission: **`Coin-Lock` (`250 KRISTA` CLTV)**, **Funded `PoW-Lock` (`10 KRISTA` CLTV + CPU puzzle)**, and permanently open **Zero-Coin `Open-Entry` (`0 KRISTA` + sentinel `0x01:0` input + CPU puzzle)**. Under `UPGRADE_HARDENING_V4` (`Height 1`), every registration script must prepend a mandatory `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` prefix validated across four layers (`CheckRegistrationBlsBinding`) against rogue-key, duplicate-owner, and cross-track identity hijacking, while CPU puzzles compute 7-level recursive `HashX11KVS` digests over an `80`-byte BLS-bound challenge preimage (`boundChallenge = SHA256D(challenge || blsPubKey)`) using disjoint domain tags (`"KRPL"/"POWLKv4"` vs. `"KRZC"/"SYBILV4"`). Multi-dimensional rate controls—`100`-block mature UTXO input depth, independent `1`-per-block / `1`-per-tx admission caps, `10`-block vs. `100`-block challenge freshness windows, `MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 240`, and `ADAM_VRF_KEY_MATURITY = 100` blocks—suppress identity grinding and front-running. Finally, `ElectDualTrackValidators` partitions Balanced Model D's `15`-seat committee deterministically into **`8` Active Masternodes (`32%`) + `2` Isolated Coin-Lock (`8%`) + `5` Open PoW (`3` Funded PoW-Lock `12%` + `2` Free Entry `8%`)** governed by compile-time `static_assert` invariants (`8 >= T = 8 > 7` non-MN seats) and four-stage ordered spillover. Through six formal theorems, we prove BLS front-run immunity, strict upper bounds on adversarial registration throughput, `100`-block UTXO splitting and last-block VRF grinding resistance, Masternode quorum self-sufficiency, Coin-Lock crowding-out immunity, and persistent `adamregcache_v3` cold-start determinism.

---

## 1. Introduction & The Permissionless-vs.-Sybil Trilemma

Cooperative Proof-of-Work / Proof-of-Stake consensus frameworks such as KristaTech's **ADAM (A Decentralized Approach Model)** rely on electing a rotating $M$-seat validator committee ($M = 15$ under Balanced Model D; $M = 11$ Pre-Model D) from all eligible network participants [1, 14]. In a pure collateralized Masternode system requiring `4,200 KRISTA` per node, bootstrapping retail CPU/GPU miners who begin with `0 KRISTA` is impossible without trusting centralized mining pools or custodial exchanges. Conversely, collapsing candidate eligibility into a single flat permissionless pool where each registered public key receives equal $1 / P$ election weight invites three fatal failures:

1. **Zero-Cost Sybil Committee Capture:** An attacker with zero stake can spin up thousands of ephemeral public keys using inexpensive key generation or recycled puzzles, flooding the `15`-seat committee, crowding out `4,200 KRISTA` Masternode operators, and exceeding the quorum threshold $T = 8$ to withhold solutions or stall consensus.
2. **Low-Collateral Displacement (`250` vs. `10` vs. `4,200 KRISTA`):** Even among funded tiers, allowing unconstrained pooling of `250 KRISTA` `Coin-Lock` nodes could crowd out permissionless Open PoW miners—or allow `10 KRISTA` registrations to capture an overwhelming share of block-forging rights relative to committed `4,200 KRISTA` Masternode infrastructure.
3. **BLS Rogue-Key Attacks & Puzzle Front-Running:** Separating transaction broadcast keys (ECDSA secp256k1) from fast committee signing keys (BLS12-381) creates a mempool replacement risk: if the CPU Proof-of-Work challenge does not cryptographically commit to the miner's BLS identity, an adversary observing a valid nonce in the mempool can detach the original `blsPubKey`, attach its own key, and steal committee identity before confirmation.

KristaTech Core `v2.0.0.1` (`PROTOCOL_VERSION = 71001`, unifying `KTIP-0006`, `KTIP-0009`, and `KTIP-0010` [13, 14]) resolves this trilemma simultaneously at the script, mempool, consensus-snapshot, and wallet-automation layers. Every non-Masternode key must bind a Proof-of-Possession BLS12-381 identity (`UPGRADE_HARDENING_V4`), pass track-specific `HashX11KVS` or UTXO-maturity hurdles, submit to independent per-block admission caps, wait `ADAM_VRF_KEY_MATURITY = 100` blocks before Coordinator priority, and compete inside hard `8 + 2 + 5` quota-isolated committee tracks backed by compile-time C++ `static_assert` proofs.

---

## 2. On-Chain Registration Scripts, V4 BLS+PoP Pinning & `HashX11KVS` Puzzles

### 2.1 Canonical Track Scripts and Mandatory V4 BLS+PoP Prefix

Non-Masternode registration transactions use consensus-parsed output scripts (`MatchCoinLockRegistration` and `MatchPoWLockRegistration` in `src/adam.cpp`) that combine on-chain identity metadata with canonical absolute locktime custody (`OP_CHECKLOCKTIMEVERIFY`, strictly block-height `< LOCKTIME_THRESHOLD = 500,000,000` and bounded by `nLockHeight <= nHeight + 5,760`). Under **`UPGRADE_HARDENING_V4` (`Height 1` across Mainnet, Testnet, and Regtest)**, all registration outputs MUST prepend a two-element BLS binding prefix popped cleanly via `OP_2DROP` prior to timelock/P2PKH evaluation:

- **Coin-Lock Script (`MINER_REGISTRATION_LOCK_AMOUNT = 250 * COIN`):**
  $$\langle \text{blsPk}_{48} \rangle \;\langle \text{blsPoP}_{96} \rangle \;\texttt{OP\_2DROP}\; \langle \text{pk}_{33} \rangle \;\texttt{OP\_DROP}\; \langle \tau \rangle \;\texttt{OP\_CLTV}\; \texttt{OP\_DROP}\; \texttt{OP\_DUP}\; \texttt{OP\_HASH160}\; \langle h_{20} \rangle \;\texttt{OP\_EQUALVERIFY}\; \texttt{OP\_CHECKSIG}$$
- **Funded PoW-Lock (`POW_LOCK_REGISTRATION_AMOUNT = 10 * COIN`) & Zero-Coin Open-Entry (`0 KRISTA`, sentinel input `0x01:0`):**
  $$\langle \text{blsPk}_{48} \rangle \;\langle \text{blsPoP}_{96} \rangle \;\texttt{OP\_2DROP}\; \langle \text{nonce}_{\text{LE32}} \rangle \;\langle \text{challenge}_{32} \rangle \;\langle \text{pk}_{33} \rangle \;\texttt{OP\_DROP}\; \texttt{OP\_DROP}\; \texttt{OP\_DROP}\; \langle \tau \rangle \;\texttt{OP\_CLTV}\; \texttt{OP\_DROP}\; \texttt{OP\_DUP}\; \texttt{OP\_HASH160}\; \langle h_{20} \rangle \;\texttt{OP\_EQUALVERIFY}\; \texttt{OP\_CHECKSIG}$$

### 2.2 Four-Layer BLS Binding and Domain-Separated `HashX11KVS` Preimages

Prior to admitting any registration transaction into the mempool (`AcceptToMemoryPoolWorker` in `src/main.cpp`), connecting a block (`ConnectBlock`), or inserting into the active validator pool (`GetAdamMinerPool`), KristaTech executes `CheckRegistrationBlsBinding` (`src/adam.cpp:109–165`) paired with 7-level recursive `HashX11KVS` registration hashing (`src/adam.cpp:388–459`), formalized in Algorithm 1:

```
Algorithm 1: V4 Registration BLS Binding & HashX11KVS Puzzle Verification
Input : minerPubKey (33B compressed), blsPk (48B), blsPoP (96B),
        nNonce (uint32), challenge (32B ancestor blockHash), track in {CL, PL, ZC},
        height H, parent pindexPrev, CoinsView pView, flag fCheckUniqueness
Output: Valid/Reject with consensus error code

1.  CheckRegistrationBlsBinding(minerPubKey, blsPk, blsPoP, H, pindexPrev, pView):
      a. if !blsPk.IsValid() or !blsPoP.IsValid() then reject("bad-txns-minerreg-missing-bls")
      b. if !blsPoP.VerifyPoP(blsPk) then reject("bad-txns-minerreg-bls-pop")
      c. if fCheckUniqueness then:
           - Check fork-aware PinnedBLSEntry (IsBLSPubKeyPinnedToOther): reject if owned by != key
           - Check KTDIP3 evodb mnList.GetMNByOperator(blsPk): reject if pubKeyOwner != minerPubKey
           - Check active GetAdamMinerPool(nPoolHeight, pView) poolBlsKeys: reject if bound to != key
           -> any collision rejects with "bad-txns-minerreg-dup-bls"
2.  if track == CL (Coin-Lock): verify nValue >= 250 * COIN and return valid
3.  BuildRegistrationHeaderPrefix (for track in {PL, ZC}):
      a. Compute BLS-bound challenge: boundChallenge <- SHA256D(challenge || blsPk)
      b. if track == PL (Funded PoW-Lock, >= 10 * COIN):
           Require pindexChallenge->nHeight >= H - 100 ("bad-txns-powlock-stale-challenge")
           buf[0..79] <- "KRPL"[4] || boundChallenge[32] || minerPubKey[33] || "POWLKv4"[7] || LE32(nNonce)[4]
           target <- GetMinerPoWLimit(networkId)       // Main: 15-bit, Test: 13-bit, Reg: 8-bit
         else (track == ZC, Zero-Coin 0 KRISTA):
           Require challenge within 10 blocks on-chain (8 blocks in mempool admission)
           buf[0..79] <- "KRZC"[4] || boundChallenge[32] || minerPubKey[33] || "SYBILV4"[7] || LE32(nNonce)[4]
           target <- GetZeroCoinPoWLimit(networkId)    // Main: 15-bit, Test: 12-bit, Reg: 8-bit
      c. digest <- HashX11KVS(buf, buf + 80)           // 7-level recursive 127-branch X11KV
      d. Require digest <= target ("bad-txns-powlock-invalid")
```

Notice the critical cryptographic evolution in V4 (`v2.0.0.1`): Legacy `"POWLKv2"` and `"SYBILV2"` hashed the raw `challenge[32]` directly; under V4 (`"POWLKv4"` / `"SYBILV4"`), `BuildRegistrationHeaderPrefix` replaces `challenge[32]` with `boundChallenge = SHA256D(challenge || blsPubKey)`, irrevocably sealing the miner's 48-byte BLS public key inside the 80-byte PoW input header prior to `HashX11KVS`.

**Theorem 1 (BLS Rogue-Key Resistance, Front-Run Immunity, and Cross-Track Domain Separation).** *Assuming BLS12-381 Proof-of-Possession soundness, SHA-256D collision resistance, and preimage/difficulty-hardness of `HashX11KVS`:*
1. *(Rogue-Key & Cross-Layer Hijack Immunity)* *No adversary can register a rogue key enabling key-cancellation across aggregated signatures or reuse a third party's active Masternode operator BLS key or existing `poolBlsKeys` identity under a new `minerPubKey`.*
2. *(Mempool PoW Front-Run Immunity)* *Under V4 `boundChallenge = SHA256D(challenge || blsPubKey)`, an attacker intercepting an unconfirmed registration transaction in the mempool cannot reuse the victim's mined `(nNonce, challenge)` solution while swapping in `blsPk_A != blsPk_V` or `pk_A != pk_V` without solving a completely fresh expected-$2^{15}$ `HashX11KVS` puzzle.*
3. *(Cross-Track Puzzle Non-Reuse)* *Distinct 4-byte prefixes (`"KRPL"` vs. `"KRZC"`) and 7-byte suffixes (`"POWLKv4"` vs. `"SYBILV4"`) render Funded PoW-Lock nonces non-transferable to Zero-Coin Open-Entry registrations and vice versa.*

*Proof Sketch.* By Algorithm 1 line 1b, every registration verifies `blsPoP.VerifyPoP(blsPk)` before admission, preventing rogue-key construction against aggregate pairings (`VerifyAdamOrDip3Signature` subsequently enforces signing solely with that pinned BLS key tracked in fork-aware `PinnedBLSEntry`). Cross-layer uniqueness (line 1c plus intra-block checks in `src/main.cpp:3967`) scans fork pins, `evodb` KTDIP3 operators, and active `GetAdamMinerPool` bindings, defeating cross-owner BLS cloning (**1**). Because changing either `blsPk` or `minerPubKey` alters either `boundChallenge = SHA256D(challenge || blsPk)` (`buf[4..35]`) or `buf[36..68]` inside the 80-byte `HashX11KVS` header, re-using a sniffed nonce succeeds with probability $2^{-15}$ on Mainnet (forcing full expected $32{,}768$ `HashX11KVS` recomputation rather than O(1) witness replacement) (**2**). Distinct `"KRPL"`/`"POWLKv4"` vs. `"KRZC"`/`"SYBILV4"` domain tags ensure byte positions `0..3` and `69..75` never collide across tracks (**3**). $\blacksquare$

**Table 1.** *Exact Track Script Layouts, Preimage Domains, Difficulty Targets, and Consensus Error Codes (`v2.0.0.1`).*

| Track | Lock Collateral | 80-Byte `HashX11KVS` Preimage | Target Bits (Main / Test / Reg) | Key Rejection Codes (`src/adam.cpp`, `src/main.cpp`) |
| :--- | :---: | :--- | :---: | :--- |
| **`Coin-Lock` (`1B`)** | `>= 250 KRISTA` | *(None — pure CLTV + BLS+PoP)* | `N/A` | `bad-txns-coinlock-amount-too-small`, `bad-txns-coinlock-input-immature`, `bad-txns-too-many-coinlock`, `bad-blk-too-many-coinlock` |
| **Funded `PoW-Lock` (`2A`)** | `>= 10 KRISTA` | `"KRPL"[4] \|\| SHA256D(chal \|\| blsPk)[32] \|\| pk[33] \|\| "POWLKv4"[7] \|\| LE32(nonce)[4]` | **`15`** / `13` / `8` (`0001ffff...` Main) | `bad-txns-powlock-amount-too-small`, `bad-txns-powlock-input-immature`, `bad-txns-powlock-stale-challenge`, `bad-txns-powlock-invalid`, `bad-blk-too-many-powlock` |
| **Zero-Coin `Open-Entry` (`2C`)** | `0 KRISTA` (`0x01:0` input) | `"KRZC"[4] \|\| SHA256D(chal \|\| blsPk)[32] \|\| pk[33] \|\| "SYBILV4"[7] \|\| LE32(nonce)[4]` | **`15`** / `12` / `8` (`0001ffff...` Main) | `bad-txns-zerocoin-key-already-active`, `bad-blk-too-many-zerocoin-pow` |
| **All V4 Reg Tracks** | Track-dependent | Mandatory `<blsPk(48B)> <blsPoP(96B)> OP_2DROP` prefix | Pairing PoP verified | `bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls` |

---

## 3. Anti-Sybil Rate Limits, UTXO Maturity & VRF Grinding Defense

Beyond cryptographic binding, an adversary attempting to manufacture committee influence confronts four orthogonal consensus bottlenecks summarized in Table 2:

1. **Per-Block & Per-Transaction Slot Caps (`1` Each, Decoupled Across Tracks):** Consensus (`CheckBlock`, `ConnectBlock`), mempool (`AcceptToMemoryPoolWorker`), and block assembly (`CreateNewBlock`) permit at most `1` output per registration transaction and **`1` transaction per block independently for each track** (`ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1`, `ADAM_MAX_POW_LOCK_TX_PER_BLOCK = 1`, and `1` Zero-Coin PoW registration per block). Decoupling Funded `PoW-Lock` (`10 KRISTA`) from Zero-Coin (`0 KRISTA`) guarantees spam bursts of `0 KRISTA` identities can never starve legitimate `10 KRISTA` funded onboarding.
2. **Minimum Input UTXO Depth (`100` Confirmations):** Every input funding a `Coin-Lock` (`ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100`) or `PoW-Lock` (`ADAM_POW_LOCK_MIN_INPUT_DEPTH = 100`) transaction must have $\ge 100$ block confirmations, preventing single-block UTXO fan-out splits from multiplying funded identities within one epoch.
3. **Challenge Freshness & Zero-Coin Pool Cap:** Funded `PoW-Lock` challenges expire after `100` blocks, while Zero-Coin challenges expire after only **`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V2 = 10` blocks** on-chain (`8` blocks in mempool), blocking months-long offline key stockpiling. Moreover, Zero-Coin identities decay after a compact **`240`-block lease** (`~2` hours Mainnet; `50` blocks Testnet/Regtest post-Model D) and the active pool retains at most **`MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 240`** newest distinct keys under Fairness (`16` legacy V2).
4. **`100`-Block Coordinator VRF Key Maturity (`ADAM_VRF_KEY_MATURITY = 100`):** To prevent last-block adaptive key-grinding targeting `SelectAdamNodes` or PoBLS fallback ordering (`RankValidatorsByPoBLSDistance`), `src/adam.cpp:850, 1050` strictly requires `currentRefHeight + 1 - registrationHeight >= 100` before any registered key enters `maturedCandidates` (falling back to unmatured keys only when zero matured funded validators exist).

**Theorem 2 (Upper Bound on Adversarial Registration Throughput and Pool Saturation).** *Consider a computationally powerful Sybil adversary attempting to maximize concurrent active non-Masternode identities on Mainnet:*
1. *(Rate-Limited Lease Saturation)* *Across any `2,880`-block (`24`-hour) Mainnet funding cycle, an adversary capturing `100%` of block-level registration slots can admit at most `2,880` Coin-Lock keys (requiring $2{,}880 \times 250 = 720{,}000\text{ KRISTA}$ locked) and `2,880` Funded PoW-Lock keys (requiring $2{,}880 \times 10 = 28{,}800\text{ KRISTA}$ locked + $2{,}880 \times 2^{15} \approx 9.4 \times 10^7$ `HashX11KVS` evaluations), while concurrent active Zero-Coin identities are strictly capped at $\min(240\text{ lease blocks} \times 1, \texttt{MAX\_ZEROCOIN\_BOOTSTRAP\_MINERS\_FAIRNESS}) = 240$ active keys (`~3.93 \times 10^6` to `7.86 \times 10^6` `HashX11KVS` hashes/window).*
2. *(Non-Starvation Across Tracks)* *Because per-block quotas track `(CoinLockCount, FundedPowCount, ZeroCoinCount)` independently (`<= 1` each), saturating the Zero-Coin channel consumes `0%` of Funded PoW-Lock or Coin-Lock block admission capacity.*

*Proof Sketch.* Claim (1) follows directly by multiplying `1` allowed registration per block per track (`src/main.cpp:3984, 4024, 4033`) by the active lease duration (`nRegPeriod = 2,880` blocks for funded Coin-Lock/PoW-Lock and `ADAM_ZEROCOIN_POW_REG_PERIOD_V2 = 240` blocks for Zero-Coin) and capping distinct Zero-Coin slots at `MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 240` (`src/adam.cpp:834–835`). Claim (2) follows because `CheckBlock` evaluates `nZeroCoinPowCount > 1`, `nCoinLockCount > ADAM_MAX_COIN_LOCK_TX_PER_BLOCK`, and `nPowLockCount > ADAM_MAX_POW_LOCK_TX_PER_BLOCK` as three disjoint counters; hitting `nZeroCoinPowCount == 1` imposes zero penalty on funded `PoW-Lock` or `Coin-Lock` admission. $\blacksquare$

**Theorem 3 (UTXO Splitting Resistance and Adaptive VRF Key-Grinding Immunity).** *Given `ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100`, `ADAM_POW_LOCK_MIN_INPUT_DEPTH = 100`, `ADAM_ZEROCOIN_CHALLENGE_WINDOW_V2 = 10`, and `ADAM_VRF_KEY_MATURITY = 100`: (i) a whale holding a fresh UTXO cannot amplify funded seats within `< 100` blocks (`~50` minutes Mainnet) via `1 -> k` UTXO splitting; and (ii) no attacker observing parent entropy `Seed_H` at height $H - 1$ can register a tailored validator key in block $H - 1$ or mempool to immediately influence Coordinator VRF or PoBLS ticket distance at height $H$.*

*Proof Sketch.* Every fan-out child UTXO created at height $H_0$ acquires `coin.nHeight = H_0`, failing `H - H_0 >= 100` across both mempool (`src/main.cpp:695, 707`) and `ConnectBlock` (`src/main.cpp:2503, 2517`) for the next `99` blocks (**i**). Similarly, when electing `coordinatorOut` or PoBLS tie-break ranks for block $H$, `SelectAdamNodes` requires `(currentRefHeight + 1) - registrationHeight >= 100` (`src/adam.cpp:1050`) to place keys into `maturedCandidates` and discards `unmatured` candidates whenever any matured candidate exists. Because parent randomness `Seed_H` depends sequentially on unconfirmed future `VRFProof`s not revealed `100` blocks in advance, an attacker cannot bias $H$'s Coordinator draw via reactive key registration (**ii**). $\blacksquare$

**Table 2.** *Anti-Sybil Consensus Limits, Challenge Windows, Lease TTLs, and Maturity Constants (`src/adam.h`, `src/adam.cpp`, `src/main.cpp`).*

| Consensus Parameter | Coin-Lock (`250 KRISTA`) | Funded PoW-Lock (`10 KRISTA`) | Zero-Coin Open-Entry (`0 KRISTA`) |
| :--- | :---: | :---: | :---: |
| **Max Outputs / Tx & Max Txs / Block** | `1` / `tx`, **`1`** / `block` | `1` / `tx`, **`1`** / `block` (independent) | `1` (`0x01:0`), **`1`** / `block`, **`1`** / `mempool` |
| **Input UTXO Confirmation Depth** | `100` confirmations | `100` confirmations | `N/A` (sentinel `0x01:0` exception) |
| **Challenge Window Freshness** | `N/A` | `<= 100` blocks | **`10`** blocks on-chain (`8` mempool) |
| **Active Lease TTL (`Mainnet` / `Test-Reg Model D`)** | `2,880` (`~24h`) / `100` (`+20` wallet buffer) | `2,880` (`~24h`) / `100` (`+20` wallet buffer) | `240` (`~2h`) / `50` (`+20` wallet buffer) |
| **Active Pool Cap & Per-Wallet Limit** | Uncapped pool / **`1`** active seat/wallet | Uncapped pool / **`1`** PoW seat/wallet | **`240`** newest keys (`Fairness`) / shares `1` PoW seat |
| **Coordinator VRF Key Maturity** | **`100`** blocks (`ADAM_VRF_KEY_MATURITY`) | **`100`** blocks (`ADAM_VRF_KEY_MATURITY`) | **`0`** Coordinator VRF weight under Fairness |

---

## 4. Dual-Track (`8 + 2 + 5`) Committee Quota Isolation & Ordered Spillover

### 4.1 Deterministic Quota Partitioning (`ElectDualTrackValidators`)

Activated at `consensus.nAdamDualTrackHeight = 200` on Mainnet/Testnet (`1` on Regtest) and scaled to `15` seats upon `UPGRADE_MODELD` (Block `200`), `ElectDualTrackValidators` (`src/adam.cpp:1390–1505`) deterministically partitions candidates ranked by $\text{SHA256D}(\text{Seed}_H \parallel \text{PubKey}_i)$ into fixed quotas verified at compile time (`src/adam.h`) and runtime (`src/chainparams.cpp`), formalized in Algorithm 2:

```
Algorithm 2: Quota-Isolated Dual-Track Election & 4-Stage Spillover (ElectDualTrackValidators)
Input : VRF-sorted rankedPool (excluding Coordinator), pool classification sets,
        layout flag (Model D M = 15 vs Pre-Model D 11), fOpenEntry (height >= 1)
Output: Elected primary committee vSelectedMinersOut (size <= M) & vStandbyMinersOut

1.  Set track targets:
      Model D (M=15): MN = 8, CoinLock = 2, FundedOpenPoW = 3, ZeroCoin = 2  (OpenPoW total = 5)
      Pre-Model D (11): MN = 7, CoinLock = 1, FundedOpenPoW = 2, ZeroCoin = 1 (OpenPoW total = 3)
2.  Partition rankedPool preserving VRF order into disjoint vectors:
      vPrimaryCol (4,200 MNs), vSecondaryCol (250 CoinLock),
      vFundedPoW (10 PoW-Lock), vBootstrap (Blocks 1..199), vZeroCoin (0 Open-Entry)
3.  Assemble vOpenPow <- vFundedPoW || vBootstrap (with vZeroCoin appended iff !fOpenEntry)
4.  Take primary quotas:
      nTakeMN <- min(|vPrimaryCol|, MN), nTakeCL <- min(|vSecondaryCol|, CoinLock),
      nTakeZC <- fOpenEntry ? min(|vZeroCoin|, ZeroCoin) : 0,
      nTakeOpenPoW <- min(|vOpenPow|, OpenPoW_total - nTakeZC)
5.  // Ordered dynamic spillover iff total taken < M:
      nRem <- M - (nTakeMN + nTakeCL + nTakeOpenPoW + nTakeZC)
      Pass 1: Fill nRem from extra vPrimaryCol (4,200 KRISTA Active MNs first)
      Pass 2: Fill nRem from extra vOpenPow (10 KRISTA PoW-Lock -> Bootstrap)
      Pass 3: Fill nRem from extra vZeroCoin (0 KRISTA Open-Entry)
      Pass 4: Fill nRem from extra vSecondaryCol (250 KRISTA CoinLock LAST-RESORT ONLY)
6.  Emit vSelectedMinersOut & ordered standby list vStandbyMinersOut (exact same MN->PoW->CL order).
```

KristaTech enforces these bounds as hard compile-time checks (`src/adam.h`):
- `ADAM_MODELD_MASTERNODE_TRACK_QUOTA (8) + ADAM_MODELD_COIN_LOCK_TRACK_QUOTA (2) == 10`
- `ADAM_MODELD_COLLATERALIZED_TRACK_QUOTA (10) + ADAM_MODELD_OPEN_POW_TRACK_QUOTA (5) == 15`
- `ADAM_MODELD_MASTERNODE_TRACK_QUOTA (8) >= ADAM_MODELD_MAX_CONSENSUS_THRESHOLD (8)`
- `ADAM_MODELD_MIN_RELAXED_THRESHOLD (8) > ADAM_MODELD_COIN_LOCK_TRACK_QUOTA (2) + ADAM_MODELD_OPEN_POW_TRACK_QUOTA (5)`

**Theorem 4 (Compile-Time Masternode Self-Sufficiency and Non-MN Capture Impossibility).** *Under Balanced Model D:*
1. *(MN Self-Sufficiency)* *Whenever `>= 8` Active Masternodes (`4,200 KRISTA`) are active on-chain, elected Masternode seats alone reach baseline consensus threshold $T = 8$, enabling uninterrupted block production even if all `7` non-Masternode validators (`2` Coin-Lock + `5` Open PoW) maliciously withhold puzzle solutions.*
2. *(Zero Non-MN Byzantine Capture)* *No coalition of `250 KRISTA` Coin-Lock, `10 KRISTA` PoW-Lock, and `0 KRISTA` Zero-Coin validators can form a valid Model D quorum (`T = 8`, `T_{\min} = 8`) without honest or spillover Masternode participation whenever the active MN pool has `>= 8` members, even if attackers control `100%` of non-MN keys.*

*Proof Sketch.* By Algorithm 2 step 4 and compile-time `static_assert` invariants (`src/adam.h`, `src/chainparams.cpp:144–146`), Track 1A reserves `8` dedicated primary seats for Active Masternodes (`8 >= T = 8`), guaranteeing self-sufficiency whenever $|\text{MN}| \ge 8$ (**1**). Conversely, non-Masternode primary seats total `2` Coin-Lock + `5` Open PoW = `7 < 8`, and Algorithm 2 Pass 1–4 never routes extra `Coin-Lock` or `Open PoW` spillover into vacant slots unless active MNs have been exhausted first. Thus as long as `>= 8` active MNs exist (`|\text{vPrimaryCol}| \ge 8`), non-MN seats remain strictly `<= 7 < T_{\min} = 8` (**2**). $\blacksquare$

**Theorem 5 (Coin-Lock Crowding-Out Immunity and Permanent Open-Entry Preservation).** *For all active pool sizes past `nAdamOpenEntryHeight = 1`:*
1. *(Zero `Coin-Lock` Crowding Out)* *Increasing `250 KRISTA` Coin-Lock keys arbitrarily ($n_{\text{CL}} \to \infty$) never deprives Open PoW miners of any of their `5` dedicated Track 2 seats (`3` Funded `10 KRISTA` + `2` Free `0 KRISTA`) whenever Open PoW keys exist.*
2. *(Permanent Zero-Capital Access)* *Because `nAdamOpenEntryHeight = 1` sets `fOpenEntry = true` regardless of funded validator pool size (`>= 17`), at least `2` Equal-Work committee seats (`2 x 4.00% = 8.00%` of net reward under `UPGRADE_FAIRNESS`) remain continuously accessible to `0 KRISTA` Open-Entry miners without requiring capital, pools, or exchanges.*

*Proof Sketch.* In Algorithm 2 step 4, `nTakeCL` is strictly capped at `2` (`Sub-Track 1B`), and unselected Coin-Lock keys in `vSecondaryCol` are excluded from `vOpenPow` and withheld until **Pass 4** (triggered strictly only when `vPrimaryCol`, `vOpenPow`, and `vZeroCoin` fail to reach `15` total candidates). Hence `Coin-Lock` keys can never occupy Track 2 seats while any Open PoW candidate exists (**1**). When `fOpenEntry == true`, Step 4 deterministically sets `nTakeZC = min(|vZeroCoin|, 2)` independently of `|vPrimaryCol|` or `|vFundedPoW|`, preserving `2` open `0 KRISTA` seats earning `60% / 15 = 4.00%` each under `UPGRADE_FAIRNESS` (**2**). $\blacksquare$

**Table 3.** *Balanced Model D (`8 + 2 + 5`) vs. Pre-Model D (`7 + 1 + 3`) Quotas, Spillover Priority & Economic Shares.*

| Track / Tier | Pre-Model D (`11` Seats, `75%`) | Balanced Model D (`15` Seats, `60%`) | Capital Weight (`VRF`) | Spillover Priority | Net Block Share (`93%` $R$) |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **Sub-Track 1A: Active MN (`4,200`)** | `7` seats | **`8` seats** | `4,200` (`>= 55%` floor) | Primary + Spill **Pass 1** | **`32.00%`** (`8 x 4.00%`, + MN/LLMQ/Coord) |
| **Sub-Track 1B: Coin-Lock (`250`)** | `1` seat | **`2` seats** (isolated) | `250` (`25:1` vs. PL) | **Pass 4 (Last-Resort Only)** | **`8.00%`** (`2 x 4.00%`) |
| **Track 2A: Funded PoW-Lock (`10`)** | `2` seats | **`3` seats** | `10` | **Pass 2** (`Bootstrap` after) | **`12.00%`** (`3 x 4.00%`) |
| **Track 2C: Open-Entry PoW (`0`)** | `1` seat | **`2` seats** (permanent) | `0` (`zero Coord VRF`) | **Pass 3** | **`8.00%`** (`2 x 4.00%`, Equal Work -> Pay) |

---

## 5. Persistent Cache (`adamregcache_v3`), Wallet Automation & Miner Hub

### 5.1 Cold-Start Registration Index (`adamregcache_v3`) and Sentinel `0x01:0` Safety

Scanning tens of thousands of historical blocks from disk on cold restart to reconstruct live active `Coin-Lock`, `PoW-Lock`, and `Zero-Coin` registries plus V4 `blsPubKey` pins would stall node startup and RPC queries (`getadamminers`). KristaTech eliminates historical block scans via a dedicated persistent LevelDB store **`adamregcache_v3`** caching `CCachedBlockRegEntry` tuples (including `blsPubKey` under `UPGRADE_HARDENING_V4`), alongside fork-aware `PinnedBLSEntry` tracking `blockHash` + active-chain membership predicates so disconnected orphaned blocks never permanently poison a key's BLS binding.

For zero-balance Zero-Coin `0x01:0` outpoints, `wallet.dat` and `CheckTransaction` maintain targeted safety invariants: (a) consensus grants a bounded validation exemption exclusively for Zero-Coin outputs meeting the `HashX11KVS` `"SYBILV4"` threshold and single-per-block cap; (b) `wallet.dat` treats sentinel `0x01:0` outpoints identically to coinbase inputs (preventing false local double-spend conflict locks) and commits Zero-Coin transactions to the wallet store strictly **after** mempool acceptance succeeds.

### 5.2 Automated Wallet State Machine (`AutoRegisterMiner`) & Qt Miner Hub

When mining/generation is enabled (`setgenerate true` or `gen=1`), `BitcoinMiner` (`src/miner.cpp`) gates background registration purely on `!amnodeman.GetActiveMasternodesCopy().empty()` (unblocking non-MN nodes) and executes Algorithm 3 (`AutoRegisterMiner`):

```
Algorithm 3: Automated Track-Balanced Registration & Upgrade Engine (AutoRegisterMiner)
Input : Node IBD status, wallet lock state, GetAdamMinerPoolDetailed(H), matured balances,
        lastBroadcastRegHeight
Output: Automatic registration broadcast (if needed) or idle return

1.  Wait if IsInitialBlockDownload() or (H - lastBroadcastRegHeight < 50)   // Spam guard
2.  Scan active & pending wallet registrations across tracks:
      - If wallet holds active FUNDED seat (MN, CoinLock, or Funded PoW-Lock) with remaining locks
        > 240 blocks Mainnet (> 15 post-Model-D Testnet/Regtest) then return (already covered)
3.  Check wallet unlock state and generate/derive deterministic minerBlsKey + blsPoP (SignPoP)
4.  Compute matured (>= 100-conf) spendable balance B_mature via CCoinControl:
      a. [Auto Coin-Lock Track 1B]:
         If IsModelDActive(H) [H >= 200] AND B_mature >= 250.01 KRISTA AND
            (renewing own expiring Coin-Lock OR (active/pending CL < 2 AND active Funded PoW >= 3)):
           Submit 250 KRISTA Coin-Lock (lock = H + nRegPeriod + 20 = H + 2900 Mainnet)
      b. [Auto Funded PoW-Lock / Promotion 0 -> 10 KRISTA]:
         Else if B_mature >= 10.01 KRISTA:
           Solve async HashX11KVS("KRPL"..."POWLKv4") on background thread
           Submit 10 KRISTA PoW-Lock (promotes 0-KRISTA seat anytime!; lock = H + 2900 Mainnet)
      c. [Zero-Coin Permanent Open-Entry Track 2C]:
         Else if wallet holds NO active unfunded seat AND (H >= nAdamOpenEntryHeight [1] or
            GetFundedAdamMinerPoolCount() < GetAdamMinersCount(H+1) + 2):
           Solve HashX11KVS("KRZC"..."SYBILV4") & submit 0-KRISTA reg (lock = H + 260 Mainnet)
```

**Theorem 6 (Sentinel `0x01:0` Non-Conflict Soundness and Cache Consistency).** *Across node restarts, chain reorganizations, and automated `0 -> 10 KRISTA` promotions:*
1. *(Zero False Conflict)* *Treating `0x01:0` identically to non-conflicting sentinel inputs inside `wallet.dat` alongside post-mempool wallet commitment guarantees zero spendable UTXO corruption and strictly isolates at most `1` active PoW (`0` or `10 KRISTA`) and `1` active `250 KRISTA` Coin-Lock seat per wallet alongside unlimited MNs.*
2. *(Reorg & Cold-Start Invariance)* *Because `PinnedBLSEntry` binds pins to specific `blockHash` records validated via `MakeActiveChainPinPredicate`, and `adamregcache_v3` indexes block-level extracted entries, disconnected forks never lock out honest keys on the winning chain and cold-start queries reconstruct the exact consensus pool in milliseconds.*

*Proof Sketch.* Standard wallet UTXOs are never spent by Zero-Coin transactions (`nValue == 0`, single sentinel `vin[0] = 0x01:0`), so marking `0x01:0` exempt from UTXO conflict maps while gating persistence strictly behind `AcceptToMemoryPoolWorker` prevents unaccepted or conflicting registrations from polluting `wallet.dat` (**1**). Furthermore, `CheckRegistrationBlsBinding` queries `MakeActiveChainPinPredicate(pindexPrev)`, dynamically ignoring pinned keys whose recorded `blockHash` no longer resides in `chainActive`, preserving fork recovery and deterministic equivalence between `adamregcache_v3` reads and linear block scans (**2**). $\blacksquare$

**Table 4.** *Operational Interface Summary: RPCs, Automated Wallet Logic & Qt Miner Hub (`src/rpc/mining.cpp`, `src/qt/kristatech/minerhubwidget.cpp`).*

| Interface Layer | Exposed Entrypoint / Feature | Capabilities & Safeguards |
| :--- | :--- | :--- |
| **JSON-RPC Commands** | `registerminer "lock\|pow" [target] [addr_or_pk]`<br>`getadamminers`<br>`-adamminerseed` *(Regtest only)* | Derives V4 BLS+PoP, picks `>= 100`-conf UTXOs, rejects during IBD/duplicate keys; `adamregcache_v3` query; `20` deterministic keys on `-regtest` |
| **`AutoRegisterMiner`** | Background worker in `setgenerate` / `gen=1` | `50`-block spam throttle; keeps Track `1B` (`< 2`) & Track `2A` (`>= 3`) balanced; auto-promotes `0 -> 10 KRISTA` on maturity |
| **Qt Miner Hub UI** | `MINER HUB` TopBar tab (`minerhubwidget.cpp`) | Non-blocking background PoW solver (`⏳ Solving PoW...`), `All`/`Active`/`Elected`/`Ext RPC`/`VPS MN` filters, live `ADAMSOL` counter, `1`-click renewals & full-screen `F11` mode |

---

## 6. Design Trade-Offs, Future Research, and Conclusion

**Design Trade-Offs.** Three conscious architectural trade-offs shape KristaTech's dual-track onboarding:
1. **`1`-Per-Block Independent Slot Velocity vs. Burst Onboarding:** Limiting each registration track independently to `1` accepted transaction per `30`-second block caps maximum network growth to `2,880` entries per track per day. This is a deliberate anti-Sybil firewall: legitimate organic growth unfolds smoothly while sudden flash-Sybil spikes are queued harmlessly in the mempool.
2. **`240`-Block Lease Expiration vs. Perpetual Zero-Coin Persistence:** Capping `0 KRISTA` Open-Entry leases at `240` blocks (`~2` hours) and `240` distinct active keys necessitates periodic re-hashing for unfunded miners while preventing zombie keys from permanently dilutive clogging—while naturally incentivizing transition to `2,880`-block `10 KRISTA` `PoW-Lock` seats once rewards accumulate.
3. **Strict Track Spillover Ordering (`MN -> Open PoW -> Extra Coin-Lock`):** Holding excess `250 KRISTA` Coin-Lock validators back in Pass 4 protects Open PoW's `5` decentralized seats from capital dominance, trading away unbounded `250 KRISTA` yield stacking in favor of wide network hash/node diversity.

**Conclusion.** KTIP-0009 and KristaTech `v2.0.0.1` synthesize permissionless zero-barrier participation with rigorous Byzantine Sybil defense. Through mandatory V4 `<48B blsPk> <96B blsPoP> OP_2DROP` script pinning, BLS-committed `HashX11KVS` CPU challenges (`"KRPL"/"POWLKv4"` vs. `"KRZC"/"SYBILV4"`), independent per-block rate caps, `100`-block UTXO and VRF key maturity, persistent `adamregcache_v3` indexing, and quota-isolated `8 + 2 + 5` committee partitioning backed by compile-time `static_assert` invariants (`8 >= T = 8 > 7`), KristaTech allows any participant—from a `0 KRISTA` CPU miner to a `4,200 KRISTA` Masternode—to validate blocks securely under **Equal Work $\rightarrow$ Equal Pay** without exposing consensus to Sybil capture or key hijacking.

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
[13] KristaTech Core Contributors, *KTIP-0006 (Model D)*, *KTIP-0009: Dual-Path Miner Registration & Dual-Track (`8 + 2 + 5`) Committee Quota Election*, and *KTIP-0010 (Liveness & Equal Work)*, 2026.  
[14] KristaTech Core Contributors, *Non-Masternode Miner Registration Specification (`doc/Miner_Registration.md`)* and `src/{adam,main}.cpp`, `src/rpc/mining.cpp`, `src/qt/kristatech/minerhubwidget.cpp` (`v2.0.0.1`, `PROTOCOL_VERSION = 71001`), 2026.
