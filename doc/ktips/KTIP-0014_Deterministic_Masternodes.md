# KTIP-0014: Deterministic Masternodes (KRISTA-DIP3 & Hot/Cold BLS)

- **KTIP**: 0014
- **Title**: Deterministic On-Chain Masternodes (KRISTA-DIP3 & Hot/Cold BLS)
- **Author**: KristaTech Core Developers
- **Status**: Active / Implemented
- **Type**: Consensus & Protocol Upgrade (`UPGRADE_DIP3`)
- **Created**: 2026-11-17

---

> [!NOTE]
> **Updated by [KTIP-0015](./KTIP-0015_Reward_Ledger.md) & [KTIP-0016](./KTIP-0016_Role_Separation_Simplification.md) (baseline `v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`; `KTIP-0015`/`0016` introduced in `v2.3.1.0`):**
> - **3-Enum `UpgradeIndex` Consolidation:** Historical enum flags referenced below (`UPGRADE_DIP3`, `UPGRADE_HARDENING_V3`, `UPGRADE_HARDENING_V4`) were removed and consolidated into **`BASE_NETWORK`** (`ALWAYS_ACTIVE = 0`, permanently enforcing KTDIP3 `nVersion = 2` `blsPoP`, `nProUpRegCooldownBlocks = 100`, `ADAM_VRF_KEY_MATURITY = 100`, `nPoseReviveCooldownBlocks = 120` Mainnet / `12` Testnet & Regtest, and `rewarddb` from Block `1`) and **`UPGRADE_MODELD`** (`200` on Mainnet, Testnet, and Regtest, with lag-1 `"KTLQ"` receipts activating at **`202+` on Mainnet** and `201+` on Testnet/Regtest when `M >= 5`; `UPGRADE_TESTDUMMY = -1`).
> - **Strict Role Separation (KTIP-0016):** Contrary to legacy references placing MNs inside the ADAM committee (`GetAdamMinerPool`), Active Masternodes (`4,200 KRISTA`) are now strictly **excluded** from the `10`-seat ADAM miner committee (`SelectAdamNodes` excludes `masternodeKeys` from `minerPool`; `10 KRISTA PoW-Lock` is also removed via `bad-txns-powlock-deprecated`). MNs perform exclusively: dynamic `5 -> 9 -> 11 -> 15` BFT LLMQ signing (`floor(2N/3)+1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`, lag-1 `"KTLQ"` receipt, **up to `35%` net pool signer-only (`35% * max(1, M) / 25` when `M < 25`)**; `< 5` MN bootstrap fallback caps Coin-Lock fallback seats at `LLMQ_FALLBACK_COIN_LOCK_CAP = 2`), Passive MN selection (**`10%` net pool**), and PoBLS Coordinator (`Primary` uniformly over matured Active MNs via `SHA256D(adamSeed || "ADAM_MN_COORD_V6")`, `45s` XOR-ranked fallback `GetAdamFallbackCoordinatorCandidates` over Active MNs when `>= 2` MNs exist; `3%` PoS Coordinator share).
> - **Updated PoSe & `rewarddb` Payouts (KTIP-0015):** Because MNs no longer mine `vAdamMiners` seats, committee/standby displacement no longer affects MN PoSe; on-chain PoSe awards **`-5`** recovery to verified `"KTLQ"` signers & active signing Coordinators, **`+5`** penalty ONLY for missed primary Coordinators replaced on-chain, and **`0`** penalty for LLMQ non-signers. Passive MN, `"KTLQ"` LLMQ, and PoS Coordinator payouts (preserving `nOperatorReward` bps splitting to `scriptOperatorPayout`) accrue deterministically by `scriptPubKey` inside **`rewarddb`** (`4.20000000 KRISTA` Period 0 threshold, `2,880`-block inactivity flush, max `16`/block).
> - **Quorum Resilience & View Consistency (`v2.4.1.0`–`v2.5.0.0`):** `nAdamQuorumResilienceHeight = 16600` (Mainnet; `1` Testnet/Regtest) adds height-gated LLMQ mid-epoch turnover fallback (`src/llmq.cpp`: tops up from currently valid MNs if epoch snapshot survivors `< 5`) and excludes inactive/PoSe-banned MN owner keys from the ADAM miner pool (`src/adam/adam_registration.cpp`, `GetAdamMinerPoolSnapshot`). Security Wave 2A (`a22231d59`) also fixed `CheckProUpRegTx` (`src/evo/deterministicmns.cpp`) to pass `&view` into `GetAdamMinerPoolSnapshot` for consistent UTXO-view operator-key uniqueness checks.
> - **Extended by [KTIP-0013](./KTIP-0013_Trustless_Shared_Masternodes.md) (`v2.4.0.0` / `v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`):** Adds KTDIP3 `v3` (`CProRegTx` / `CProUpRegTx` v3) supporting non-custodial Taproot (`kt1p...`, `OP_CTV` + `MuSig2`) shared Masternodes with `1..5` immutable `vPayees` (`>= 2,000` bps each) and P2P offer/join/cancel marketplace relay (`shmnoffer`/`shmnjoin`/`shmnocancel`) while preserving full backward compatibility for single-owner `v2` registrations.

## Abstract

KTIP-0014 replaces KristaTech's legacy hybrid Masternode tracking (`mnodeman` P2P announcements + `MasternodePingState` in-memory/LevelDB ping window + `fBlockOfflineSync` historical bypass) with a **100% deterministic, on-chain Masternode list (`CDeterministicMNManager` / `evodb`)** modeled after Dash DIP3 and tailored to KristaTech's Rule 8 (multi-MN per IP) and ADAM Dual-Track consensus.

## Motivation

In the legacy architecture, nodes could diverge on the active Masternode set across restarts, cache flushes, or Initial Block Download (IBD), causing nodes to reject valid blocks with `bad-cb-payee` / `Invalid standby validator substitution`. By deriving the Masternode list strictly from on-chain special transactions (`ProRegTx`, `ProUpServTx`, `ProUpRegTx`, `ProUpRevTx`) and UTXO spends with block-level undo diffs:

1. Every node at height `H` computes the **exact bit-identical** Masternode set.
2. Chain reorganizations (`DisconnectBlock`) atomically revert Masternode state diffs.
3. Historical blocks are verified deterministically during IBD without `fBlockOfflineSync` bypasses.

## Specification

### 1. Special Transaction Encoding (`KTDIP3`)

Transactions carry deterministic Masternode payloads inside a standard `OP_RETURN` output prefixed with the 6-byte magic `KTDIP3`, followed by `uint8_t nType` and the serialized payload:

- **Type `1` — `ProRegTx` (`CProRegTx`, Register Masternode)**:
  - `nVersion` (`uint16_t = 2` required under `UPGRADE_HARDENING_V3` Height `1`; legacy `nVersion = 1` pre-V3 only), `collateralOutpoint` (`COutPoint`), `addr` (`CService`), `pubKeyOwner` (`CPubKey`, 33-byte compressed pubkey enforced under V3), `blsPubKeyOperator` (`CBLSPubKey`, 48-byte BLS public key), **`blsPoP`** (`CBLSSignature`, 96-byte Proof-of-Possession over `blsPubKeyOperator` under `BLSDomain::PROTX_POP` DST included in `nVersion = 2` payload and `GetSignHash()`), `keyIDVoting` (`CKeyID`), `nOperatorReward` (`uint16_t`, `0..10000` bps), `scriptPayout` (`CScript`), `inputsHash` (`uint256`), `vchSig` (`std::vector<unsigned char>`, compact ECDSA signature verified against `pubKeyOwner`, with strict DER/low-S enforced across ECDSA fallbacks). On registration, `nOperatorKeyHeight` is initialized alongside `nRegisteredHeight`.
  - Collateral must be an unspent `4,200 KRISTA` output with at least `15` confirmations; `ConnectBlock` prepares DIP3 validation (`fJustCheck=true`) strictly before `UpdateCoins`, commits atomically after `IsBlockValueValid()`, enforces that the collateral owner key matches `pubKeyOwner` (`bad-protx-collateral-owner`), and rejects same-block collateral spends (`bad-protx-collateral-spent-in-block`). Under `UPGRADE_HARDENING_V3`, `KTDIP3` payloads in coinbase, coinstake, or ZeroCoinPoW transactions are strictly rejected (`bad-protx-invalid-tx-type`).
  - **Rule 8 (Multi-MN per IP)**: Multiple Masternodes MAY share the same IP address; uniqueness is enforced on `proTxHash`, `collateralOutpoint`, and `blsPubKeyOperator`.
- **Type `2` — `ProUpServTx` (`CProUpServTx`, Update Service / PoSe Revive)**:
  - `nVersion`, `proTxHash`, `addr`, `scriptOperatorPayout`, `inputsHash`, `blsSig` (`CBLSSignature`, BLS signature by `blsPubKeyOperator` under `BLSDomain::PROTX_UPSERV` DST).
  - Rejects non-empty `scriptOperatorPayout` when `nOperatorReward == 0` under V3 (`bad-protx-op-payout-not-allowed`).
  - Clears `PoSeBanned` status when validly signed by the operator **after `nPoseReviveCooldownBlocks` blocks** (`120` blocks on Mainnet, `12` blocks on Testnet/Regtest; earlier attempts fail with `bad-protx-pose-cooldown`) and records `nPoSeRevivedHeight`.
- **Type `3` — `ProUpRegTx` (`CProUpRegTx`, Update Registrar)**:
  - `nVersion` (`uint16_t = 2` required under `UPGRADE_HARDENING_V3` Height `1`), `proTxHash`, `blsPubKeyOperator`, **`blsPoP`** (96-byte PoP over new `blsPubKeyOperator`), `keyIDVoting`, `scriptPayout`, `inputsHash`, `vchSig` (ECDSA signature by `pubKeyOwner`). Atomically clears `scriptOperatorPayout` so a former operator cannot inherit payouts after key rotation.
  - **V4 Operator Key Rotation Cooldown (`nProUpRegCooldownBlocks = 100`)**: Under `UPGRADE_HARDENING_V4` (Height `1`), changing `blsPubKeyOperator` to a different operator key requires at least **`consensus.nProUpRegCooldownBlocks = 100` blocks** since the last operator key activation (`nOperatorKeyHeight >= 0 ? nOperatorKeyHeight : nRegisteredHeight`, rejected otherwise with `bad-proupreg-cooldown`) and updates `nOperatorKeyHeight = nHeight` upon rotation.
- **Type `4` — `ProUpRevTx` (`CProUpRevTx`, Revoke Operator)**:
  - `nVersion`, `proTxHash`, `nReason`, `inputsHash`, `blsSig` (BLS signature by `blsPubKeyOperator` under `BLSDomain::PROTX_UPREV` DST). Atomically clears `scriptOperatorPayout` upon revocation.

### 2. Deterministic State, Hot/Cold BLS & Proof-of-Service (PoSe)

- **Collateral Spend Removal**: Whenever a block spends a registered `collateralOutpoint`, the corresponding Masternode is removed from the deterministic list at that block height.
- **PoSe Scoring & `M-4` PoSe Fairness**: Active Masternodes elected to ADAM committees (missed primary coordinator slots at `+5` penalty, plus under `UPGRADE_HARDENING_V4` `M-4`, silent primary ADAM committee members displaced by standby substitution at `+5` penalty) or fallback coordination that fail to submit valid solutions/signatures accrue PoSe penalties; LLMQ quorum signing grants `-5` PoSe recovery, while under `UPGRADE_HARDENING_V4` (Height `1`) LLMQ non-signing no longer accrues `+5` PoSe punishment (replacing pre-V4 `-5/+5` LLMQ omission penalties). Exceeding the ban threshold marks the Masternode `PoSeBanned` until revived via `ProUpServTx` after `nPoseReviveCooldownBlocks` (`120` Mainnet, `12` Testnet/Regtest). Under `UPGRADE_HARDENING_V3`, banned or revoked DIP3 Masternodes fail closed inside `VerifyAdamOrDip3Signature`.
- **ADAM & Dynamic `2/3` BFT LLMQ Integration**: `GetAdamMinerPool` reads active Masternodes directly from `CDeterministicMNManager::GetListForBlock(pindex)`. Under `UPGRADE_HARDENING_V4` (Height `1`), **`ADAM_VRF_KEY_MATURITY = 100` blocks** is tracked via `(nOperatorKeyHeight >= 0 ? nOperatorKeyHeight : nRegisteredHeight)`, so `SelectAdamNodes` and `RankValidatorsByPoBLSDistance` prioritize matured keys ahead of newly registered or rotated keys. In `ElectQuorumMembers`, `UPGRADE_HARDENING_V3` intersects `pindexPrev` with the `seedHeight - 1` `evodb` pre-seed snapshot sorted by `proTxHash`, preventing post-seed grinding while preserving `<5` active-MN fallback; quorum size scales dynamically (`5 -> 9 -> 11 -> 15` via `GetTargetQuorumSize`), and under `UPGRADE_HARDENING_V4` `llmq::GetQuorumThreshold(N) = floor(2N/3) + 1` enforces `2/3` BFT supermajority (`4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`; pre-V4 `3-of-5`..`8-of-15`) alongside slot-aligned anti-equivocation (`llmq::QUORUM_EQUIVOCATION_GUARD_SECS = 25` & `QUORUM_MIN_SLOT_SETTLE_SECS = 15`, updated in `v1.6.0.0`; pre-V4 `30s`).
- **KTDIP3 Hot/Cold BLS Separation (`UPGRADE_DIP3 = 1` Mainnet & Testnet, `UPGRADE_HARDENING_V3 = 1` & `UPGRADE_HARDENING_V4 = 1` Across All Networks)**:
  - When `UPGRADE_DIP3` is active, deterministic Masternodes sign coordinator VRF proofs, block headers, and ADAM solutions exclusively via their registered `blsPubKeyOperator` (`SignBLSOperatorOnly`, requiring strictly empty `ecdsaSig` under V3 without `PinBLSPubKey`), verified uniformly across domain-separated BLS DSTs by `VerifyAdamOrDip3Signature` and resolved via `GetMNByOperator`.
  - Cold/Hot separation works seamlessly with `blsPoP`: the Hot operator generates `(opPub, opPoP)` via `protx bls_generate` / `protx bls_pop` (`<opPubHex(96)>:<opPoPHex(192)>` or 288-hex) and hands those public values to the Cold owner wallet (`MasterNodeWizardDialog` / `protx register`) without ever sharing the operator BLS secret key or owner ECDSA private key.
  - Masternode payouts route through `AppendDip3OrDirectPayment`, paying `scriptPayout` and splitting `nOperatorReward` basis points directly to `scriptOperatorPayout` when configured.

### 3. RPC Interface

The `protx` RPC namespace provides:
- `protx bls_generate` — generate a fresh BLS12-381 operator `(secret, public, pop)` keypair
- `protx bls_pop <opBlsSecret>` — compute a 96-byte `PROTX_POP` signature from a 32-byte hex operator BLS secret key (`masterNodeBLS` redacted from GUI consoles)
- `protx register` (v2 `blsPoP` supported via optional arg or `<opPub>:<opPoP>` / 288-hex input)
- `protx register_shared` (v3 Taproot shared MN registration with `payees_json`, `auth_json`, and `blsPoP`)
- `protx update_service`
- `protx update_registrar` (v2 `blsPoP`, enforcing `nProUpRegCooldownBlocks = 100` on operator key changes under V4)
- `protx update_registrar_shared` (v3 `MuSig2` key-path or `KTPROTX` script-path operator rotation with immutable `vPayees`)
- `protx revoke`
- `protx list`
- `protx info`
- `protx wallet_list` — list Cold Controller aliases, 15-confirmation drafts, and owned on-chain Masternodes stored in `wallet.dat` (`mnmeta`)
- `protx set_alias <outpoint_or_protxhash> <alias>` — assign or rename a local Cold Controller alias inside `wallet.dat`
- `protx remove_meta <outpoint_or_protxhash_or_alias> (unlock_collateral)` — remove local metadata/draft from `wallet.dat` (refuses to unlock active on-chain collaterals)

Additionally, `listmasternodes` and `getmasternodecount` include KTDIP3 deterministic Masternodes when `UPGRADE_DIP3` is active, and `getmasternodestatus` appends `" (KTDIP3)"` to active deterministic entries. Legacy `masternode.conf` management (`startmasternode`, `listmasternodeconf`, `createmasternodebroadcast`, `-mnconf`) is retired and automatically migrated once to `wallet.dat` (`mnmeta`), archiving `masternode.conf` to `masternode.conf.migrated` (`chmod 0600`) with plaintext WIF secret keys redacted (`***REDACTED***`, refusing symlinks and non-regular files).

### 4. Cold Wallet GUI & Mempool Hardening

- **Navigation Placement & 1-Click In-Wallet Registration (`wallet.dat` Persistence)**: By default, `MasterNodesWidget` is grouped under **`MORE ▾ -> Masternodes`** (`Masternodes (4,200 KRISTA)`) to keep the top navigation bar uncluttered, with an immediate **`Pin advanced tabs to top bar`** toggle in **Settings -> Display & Units** to pin `MASTERNODES` directly on the top bar. In Step 3 of `MasterNodeWizardDialog`, the operator can leave **Operator BLS Public Key (optional)** blank (generating an encrypted operator ECDSA+BLS keypair inside `wallet.dat` and outputting `<alias> <privkey> <bls_privkey_hex>`) or supply a dedicated 48-byte hex `blsPubKeyOperator` from an external/cold-separated Hot Node (outputting `operatorPubKey=<hex>`). Drafts and local aliases persist in `wallet.dat` (`mnmeta`), so no `masternode.conf` file is required.
- **Collateral Progress Badge (`"Confirming (X/15)"`) & Direct UTXO Consolidation**: `MNRow` / `MNModel` displays `"Confirming (X/15)"` until the `4,200 KRISTA` collateral reaches `15` confirmations; once mature, clicking **Start** / **Start All** / **Start Inactive** in `MasterNodesWidget` (or completing the wizard with an existing mature collateral) directly builds, signs, and broadcasts the `ProRegTx` via `RegisterDip3MasternodeFromWallet` without requiring the RPC Debug Console or CLI. If fragmented wallet UTXOs cause an oversized transaction during Send or Masternode operations, `src/qt/kristatech/guitransactionsutils.cpp` offers direct in-dialog **Consolidate Fragmented UTXOs** (auto-continuing immediately when `<= 90 KB` with `-spendzeroconfchange=1`, or guiding the user to wait 1 confirmation when larger).
- **Mempool & Block Template Conflict Protection**: `AcceptToMemoryPool` rejects duplicate/conflicting `ProRegTx` transactions sharing the same `collateralOutpoint` or `blsPubKeyOperator` (`bad-protx-mempool-conflict`), and `CreateNewBlock` deduplicates pending `ProRegTx` / `ProUp*` payloads within a single block template.
- **Startup Collateral Auto-Lock & Live Status**: `AppInit2` locks all wallet-owned on-chain KTDIP3 collateral outpoints at startup, `WalletModel::getMNCollateralCandidate` skips existing DIP3 registrations, `MNModel` displays `PRE_ENABLED` while a `ProRegTx` is pending in the mempool, and `TopBar` / `StatsWidget` / `SettingsConsoleWidget` / `ClientModel` reflect KTDIP3 counts directly.
