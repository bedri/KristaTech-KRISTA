```
KTIP: 0011
Title: Sentry Node DDoS Shielding, Bounded Future Blocks Queue & LLMQ Governance Treasury
Author: KristaTech Core Developers
Status: Active
Type: Standard Track (Network / Governance)
Created: 2026-11-09
```

> [!NOTE]
> **v2.4.0.0 Status & Consolidation ([KTIP-0015](./KTIP-0015_Reward_Ledger.md), [KTIP-0016](./KTIP-0016_Role_Separation_Simplification.md), `PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`):** Sentry Node relay topology and LLMQ dynamic `2/3` BFT governance (`SEC-09`: `5 -> 9 -> 11 -> 15`, `floor(2N/3) + 1` = `4-of-5`..`11-of-15`, `nTreasuryGovernanceStartHeight = 200` Mainnet/Testnet [`100` Regtest], unchanged `strTreasuryPubKey`, plus the `v2.4.0.0` `treasury` RPC suite [`info`, `signproposal`, `inspect`, `signshare`, `combine`, `verify`] documented in [Treasury_Governance.md](../Treasury_Governance.md)) remain fully active (`SEC-04` `mapFutureBlocks` was retired in `71001`). Legacy flags referenced below (`UPGRADE_HARDENING_V4`, `UPGRADE_DIP3`) were removed and consolidated into **`BASE_NETWORK`** (`ALWAYS_ACTIVE = 0`, Block-1 permanent rules) and **`UPGRADE_MODELD`** (`200` on Mainnet, Testnet, and Regtest, with lag-1 `"KTLQ"` receipts activating at **`202+` Mainnet** / `201+` Testnet & Regtest when `M >= 5`; `UPGRADE_TESTDUMMY = -1`). Under **KTIP-0016**, Masternodes exclusively staff LLMQs (earning **up to `35%`** of net Model D rewards, scaling `35% * max(1, M) / 25` when `M < 25` with surplus shifted 1:1 to ADAM miners; `< 5` MN bootstrap fallback caps Coin-Lock fallback seats at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` with `10 KRISTA PoW-Lock` removed via `bad-txns-powlock-deprecated`). Under **KTIP-0015**, the **`7%`** base Developer Treasury settles in stateless `240`-block epochs (`20` Testnet / `10` Regtest), while the `50%` Treasury share of unclaimed LLMQ/miner slots accrues to `DeveloperFundAddress()` inside `rewarddb` (`4.20000000 KRISTA` Period 0 threshold).

## Abstract
This proposal specifies three infrastructure and governance hardening mechanisms in KRISTA Core: (1) **Sentry Node Relay Architecture** for isolating Masternodes and Validators behind high-availability DDoS-shielded relay nodes, (2) **Structurally Pre-Verified Bounded Future Blocks Queue (`mapFutureBlocks`, `SEC-04`) *(retired in `v2.0.0.1` / `71001`)*** for handling slight clock drift without memory exhaustion, and (3) **LLMQ Dynamic `2/3` BFT Threshold Governance (`SEC-09`, scaling `4-of-5` $\to$ `11-of-15` via $\lfloor 2N / 3 \rfloor + 1$ under `UPGRADE_HARDENING_V4` [Height `1`]; pre-V4 `3-of-5` $\to$ `8-of-15`)** for on-chain Developer Fund (`Params().DeveloperFundAddress()`) expenditures.

## Motivation
1. **Validator IP Protection**: Active Masternodes and Validators hold consensus signing keys (`activemasternode.conf`). Exposing their public IP addresses directly to untrusted peers makes them vulnerable to volumetric DDoS attacks.
2. **Future-Block Queue Stuffing DoS (`SEC-04`) *(retired in `v2.0.0.1` / `71001`)***: Historically, nodes tolerated minor NTP clock drift by queuing blocks whose timestamp was slightly ahead of local adjusted time (`time-too-new`). Without structural header pre-verification, a `+300s` drift ceiling, and bounded eviction, an attacker could fill `mapFutureBlocks` with fake far-future blocks and prevent legitimate blocks from being queued. In `v2.0.0.1` (`71001`), speculative future queueing was removed cleanly in favor of standard `MAX_FUTURE_BLOCK_TIME` validation on arrival.
3. **Trustless Developer Treasury Spending (`SEC-09`)**: The 7.0% Developer Treasury accumulates protocol development funds on-chain. Spending from `Params().DeveloperFundAddress()` must require both Treasury ECDSA authorization and cryptographic dynamic `2/3` BFT threshold authorization ($\lfloor 2N / 3 \rfloor + 1$: `4-of-5` baseline scaling `5->9->11->15` up to `11-of-15` under `UPGRADE_HARDENING_V4`; pre-V4 `3-of-5`..`8-of-15`) from the active LLMQ quorum rather than a single unilateral key, including across multi-input transactions.

## Specification

### 1. Sentry Node Relay Architecture
Sentry Nodes are public-facing KRISTA Core relay daemons configured via standard P2P and isolation parameters (`listen=1`, `maxconnections=256`, `masternode=0`, `staking=0`, `gen=0`, `disablewallet=1`; see `doc/Sentry_Node_Setup.md`) while private validator nodes bind exclusively to their Sentry peers (`listen=0`, `connect=<sentry_ip>:27999`):
* **High Inbound Connection Capacity**: Raising `maxconnections=256` allows each Sentry Node to act as a high-capacity public P2P relay hub.
* **No Wallet / No Signing Isolation**: Sentry nodes operate without staking, mining, or Masternode private keys and relay `CMPCTBLOCK`, `ADAMSOL`, `PROPOSEBLOCK`, `QUORUMSIGSHARE`, `POSCOORDREQ`, and `POSCOORDSIG` messages between public peers and private validator nodes.

---

### 2. Bounded Future Blocks Queue (`mapFutureBlocks` — *Removed in `v2.0.0.1` / `PROTOCOL_VERSION = 71001`*)
> **Status (71001):** Speculative future-block queueing (`mapFutureBlocks`, `IsFutureBlockPreVerified`, `ProcessFutureBlocks`) was removed in `v2.0.0.1` (`71001`). Nodes enforce standard `MaxFutureBlockTime()` bounds and omit `AddInventoryKnown` on `"time-too-new"` headers/blocks so peers re-announce naturally once the clock catches up. *(Historical specification below preserved for reference.)*
When `ProcessMessage` (`"headers"` or `"block"` in `src/main.cpp`) encounters a header or block failing `CheckBlockHeader` with `"time-too-new"` whose timestamp is within `GetAdjustedTime() + 300` seconds (enforced on both `HEADERS` and `BLOCK`):
1. **Cryptographic Pre-Verification (`IsFutureBlockPreVerified(header, pindexPrev)`)**: Before inserting into `mapFutureBlocks`, the node requires a known parent `pindexPrev` in `mapBlockIndex` (`header.GetBlockTime() > pindexPrev->MinPastBlockTime()`) and enforces:
   - For `header.nVersion >= 11`: bounded byte sizes (`1..512` bytes) on `vAdamCoordinatorSig` and `vAdamVRFProof`, cryptographic verification via `VerifyAdamOrDip3Signature` (pure operator `blsPubKeyOperator` with empty `ecdsaSig` for deterministic KTDIP3 Masternodes under `UPGRADE_DIP3`, or `VerifySelfContainedBLSSignedData` / secp256k1 ownership via `VerifyAdamVRFProof` + `VerifyAdamCoordinatorSig` for legacy / miner tracks) over `GetAdamSeed(pindexPrev)` and `header.GetHash()` against an eligible validator in `GetAdamMinerPool(nCandidateHeight - 1, ...)`.
   - For `header.nVersion >= 12`: bounded byte size (`1..4096` bytes) and full dynamic `2/3` BFT (`4-of-5`..`11-of-15` via `llmq::GetQuorumThreshold(N) = floor(2N/3) + 1` scaling `5->9->11->15` under `UPGRADE_HARDENING_V4`; pre-V4 `3-of-5`..`8-of-15`) compact `CQuorumSignature::Verify(header.GetHash(), llmq::GetActiveQuorum(...), ...)` (`0x02` flat `99B` or `0x03` hybrid bootstrap) when `IsModelDActive(nCandidateHeight)` (or `<= 4096` bytes pre-Model D).
2. **Bounded Eviction (`64` Entries), Full-Block Preservation & Deferred `AddInventoryKnown`**: `mapFutureBlocks` is capped at `64` entries. Incoming `HEADERS` never overwrite an already queued full `CBlock` (`!vtx.empty()`), while an incoming full `BLOCK` upgrades an existing header-only entry in-place. If `mapFutureBlocks.size() >= 64` for a new hash, the entry with the furthest-future timestamp is evicted if the incoming header/block has an earlier timestamp; `AlreadyHave(MSG_BLOCK)` reports queued full blocks as present while `pfrom->AddInventoryKnown(inv)` is deferred until `ProcessFutureBlocks` runs `ProcessNewBlock`.
3. **Periodic Processing & Full Consensus Verification (`ProcessFutureBlocks`)**: The scheduler prunes parentless entries older than `3,600` seconds (`GetAdjustedTime() - block.nTime > 3600`) and passes matured entries (`block.nTime <= pindexPrev->MaxFutureBlockTime()`) through full cryptographic consensus validation (`ProcessNewBlockHeaders` / `ProcessNewBlock`).

---

### 3. LLMQ Dynamic BFT Threshold Developer Treasury Governance (`SEC-09`)
Starting at `consensus.nTreasuryGovernanceStartHeight` (`200` on `CMainParams` / Mainnet and `CTestNetParams` / Testnet, `100` on Regtest; spends below this height fail with `bad-txns-spend-devfund-early`), any transaction spending one or more UTXOs from `Params().DeveloperFundAddress()` (`KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP` on Mainnet, `ktEooARF3HdV8w59LUc5jaHrS7GBL7974Uy` on Testnet) is validated by `VerifyDeveloperFundInput` (`src/validation_treasury.cpp`, invoked from `CheckInputs` / `ConnectBlock` in `src/main.cpp`) as follows:

1. **Multi-Input `txTmp.GetHash()` Normalization (`SEC-09`)**:
   - Each input spending from `Params().DeveloperFundAddress()` carries a `scriptSig` with three stack pushes: `<ecdsaSig> <pubKey> <qsig>` (fewer than 3 pushes fails with `bad-txns-missing-quorum-sig`; invalid serialization fails with `bad-txns-malformed-quorum-sig`).
   - To compute the canonical transaction hash (`txHash`) that the LLMQ quorum signed, the verifier constructs a normalized copy `txTmp` in which the 3rd push (`<qsig>`) is stripped from **every** input spending `Params().DeveloperFundAddress()`, leaving only `<ecdsaSig> <pubKey>`, and computes `txHash = txTmp.GetHash()`.
2. **LLMQ Dynamic BFT Quorum Signature & Treasury Key Verification**:
   - The `<qsig>` byte vector is deserialized directly into `CQuorumSignature` (`FORMAT_COMPACT_AGG_BLS = 0x02` flat 99-byte O(1) certificate or `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03`, without storing a redundant internal `blockHash` field).
   - `qsig.Verify(txTmp.GetHash(), quorum, ...)` verifies that a dynamic `2/3` BFT threshold (`llmq::GetQuorumThreshold(quorum.members.size())` / $\lfloor 2N / 3 \rfloor + 1$: `4-of-5` baseline scaling `5->9->11->15` up to `11-of-15` under `UPGRADE_HARDENING_V4` [Height `1`]) of active LLMQ members at the spend height signed `txHash` using their BLS12-381 keys (`CBLSSignature::Aggregate` pairing check); failure rejects the transaction with `bad-txns-invalid-quorum-sig` (`Misbehaving(100)`).
   - Finally, `<ecdsaSig> <pubKey>` (`scriptSigOverride`) is verified by `CScriptCheck` against `Params().GetConsensus().strTreasuryPubKey`.

## Backward Compatibility
* Sentry Node deployment uses standard KRISTA Core configuration flags compatible with all P2P peers.
* `SEC-09` is active across Mainnet, Testnet, and Regtest (`v2.1.0.0`, `PROTOCOL_VERSION = 71002`, extended with `BLSDomain::LLMQ_TREASURY` & the `treasury` RPC suite in `v2.4.0.0`, `PROTOCOL_VERSION = 71011`; `SEC-04` speculative future-block queueing was retired in `71001`).

## Reference Implementation
* Sentry Node operational profile: `doc/Sentry_Node_Setup.md`, `src/init.cpp`, and `src/net.cpp`.
* Future Blocks Queue *(Retired in `71001`)*: previously `src/main.cpp` / `src/net_processing.cpp`.
* Developer Treasury LLMQ validation, multi-input normalization & RPC workflow: `VerifyDeveloperFundInput` in `src/validation_treasury.cpp`, `CheckInputs` and `ConnectBlock` in `src/main.cpp`, `CQuorumSignature::Verify` (`BLSDomain::LLMQ_TREASURY`) in `src/llmq.cpp`, `src/rpc/treasury.cpp`, and `doc/Treasury_Governance.md`.
