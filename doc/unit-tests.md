# Testing in KristaTech Core

KristaTech Core includes a robust suite of tests to verify consensus changes, transaction logic, wallet behaviors, and network consensus. The test suite is divided into C++ unit tests and Python functional/integration tests.

---

## 1. C++ Unit Tests (`test_kristatech`)

C++ unit tests target individual classes, consensus functions, and low-level algorithms. They are built using the **Boost Test Library**. The compiled `src/test/test_kristatech` binary contains **76 test suites / 509 test cases**.

### Compilation
Unit tests are compiled automatically during the build process unless explicitly disabled:
```bash
# Compile and run all unit tests
make check
```

If you modify test sources, you can recompile only the test binary:
```bash
# Recompile test suite binary manually
make -C src test/test_kristatech
```

### Running C++ Unit Tests Manually
You can run the compiled binary directly from the `src` folder:
```bash
./src/test/test_kristatech
```

### Key Consensus, Security & Hardening Suites
In addition to core consensus and script suites (`mescal_tests`, `main_tests` including `bad-cs-in-pow`, `CheckProofOfStake` pre-disk `CTV`/`NULLDUMMY` alignment, `adam_pow_limits_test`, `adam_zero_coin_pow_tx_validation_test`, and fee/value accounting), the compiled binary includes full `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) coverage across:
* `ctv_tests` (`src/test/ctv_tests.cpp`): BIP-119 `OP_CHECKTEMPLATEVERIFY` (`0xb3` / `SCRIPT_VERIFY_CHECKTEMPLATEVERIFY`) template hash calculation, commitment validation, `SCRIPT_ERR_TEMPLATE_MISMATCH` failure paths, and Tapscript / SegWit v0 execution.
* `musig2_tests` (`src/test/musig2_tests.cpp`): `libsecp256k1` `v0.7.1` BIP-327 `MuSig2` key aggregation, nonce generation, single-use `SecNonce` memory scrubbing on `PartialSign` / destruction, Taproot tweak aggregation, and negative verification vectors.
* `network_upgrades_tests` (`src/test/upgrades_tests.cpp`): Consolidated 3-enum `Consensus::UpgradeIndex` layout (`MAX_NETWORK_UPGRADES = 3`: `BASE_NETWORK` `"Base"` at `ALWAYS_ACTIVE = 0`, `UPGRADE_MODELD` `"ModelD"` at `200` on Mainnet/Testnet/Regtest, and `UPGRADE_TESTDUMMY` `"Test_dummy"` at `NO_ACTIVATION_HEIGHT = -1`), permanent Block-1 rules (UTXO Hygiene, Adaptive Registration PoW `20`-block challenge window, KTIP-0015 `rewarddb` activation & `21/85` vs `1/10` flush ratios), `OutOfOrderEpochProgressionTest`, `ProtocolHardeningDefaultsTest` (`nPoseReviveCooldownBlocks = 120` Mainnet / `12` Testnet, `nProUpRegCooldownBlocks = 100`), `RegtestExplicitUpgradeDefaultsTest`, and `StakeMinDepthV2ConsensusTest` (`600` Mainnet -> `#602+`, `30` Testnet).
* `rewardledger_tests` (`src/test/rewardledger_tests.cpp`): KTIP-0015 deterministic `rewarddb` accrued reward ledger — emission-scaled flush thresholds (`4.20000000 KRISTA` Period 0, `-2.15%` quarterly decay, `0.01 KRISTA` floor) and period boundary promotion, starvation-free FIFO ordering & `16`-flush/block cap, `2,880`-block inactivity auto-flush (`>= 0.0001 KRISTA`) & `259,200`-block sub-dust `OP_RETURN <"KTBRN">` pruning, same-block flush/re-credit undo, 128-bit KTDIP3 v3 multi-payee `rewarddb` splitting, unindexed crash-ahead startup unwind & fail-closed recovery, end-to-end PoW/PoS `L-1` conservation & reorg verification, and ledger RPCs (`getrewardledgerinfo`, `getaccruedreward`, `getwalletaccruedrewards`).
* `adam_tests` (`src/test/adam_tests.cpp`): Consolidated `#200` boundary (`mainnet_unified_200_boundary_transition_test`), `17`-algorithm `3`-permutation ADAM puzzles (`4,080` V12 permutations), adaptive `HashX11KVS` Zero-Coin Free Entry PoW (`15–19 bit` Mainnet at `15 / 35 / 70 / 110`, `20`-block challenge freshness, `150`-key cap, `adaptive_pow_curve_and_consensus_test` including `ComputeModelDNetSplits` ramp conservation across `M = 0..100`), `45s -> 60s -> 120s` coordinator/standby handover, `5s` R35-1 omission veto, BLS miner registration pinning, and `adamregcache_v5` reorg determinism (`bootstrap_cache_reorg_determinism_test`).
* `mpa_tests` (`src/test/mpa_tests.cpp`): KTIP-0016 3-tier role separation (`10`-seat non-MN ADAM committee = `5` Coin-Lock `250 KRISTA` + `5` Free Entry `0 KRISTA` with bidirectional spillover; `bad-txns-powlock-deprecated` rejection of `10 KRISTA PoW-Lock`; `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` for `< 5` MNs), `45/35/20` steady-state + `M < 25` ramp-in Model D net pool splits (`10%` Passive MN / up to `35%` Signer-Only `"KTLQ"` LLMQ / `35%+` ADAM Miners [`3.50%+`/seat] / `20%` Producer [`17%` Staker + `3%` PoS Coordinator]), `5 -> 9 -> 11 -> 15` (`floor(2N/3)+1`) BFT LLMQ anti-equivocation & slot sync, `OP_RETURN <"KTBRN">` zero-UTXO burn, `240`-block epoch base treasury, `PoL` self-renewal coinstakes, and MESCAL execution/hardening.
* `dip3_tests` (`src/test/dip3_tests.cpp`): KTDIP3 `v2` & `v3` (`ProRegTx` / `ProUpServTx` / `ProUpRegTx` / `ProUpRevTx`), Rule 8 multi-MN per IP, pure operator BLS12-381 signing, dual-mode `keypath` / `tapscript` shared Taproot authorization, immutable `vPayees` (`1..5` co-owners, `>= 2,000` bps), mempool secondary-index conflict guards, activation parity (`BASE_NETWORK` / `UPGRADE_MODELD = 200`), canonical payout script checks, and KTIP-0016 MN PoSe lifecycle (`-5` recovery for verified `"KTLQ"` signers & active Coordinator, `+5` only for missed primary Coordinator replaced on-chain, `0` for LLMQ non-signers, and `ProUpServTx` revival after `nPoseReviveCooldownBlocks`).
* `consensus_chaos_tests` (`src/test/consensus_chaos_tests.cpp`): Liveness state-machine invariants (`45s` Coord fallback / `60s` Committee fallback / `120s` threshold relaxation `5 -> 3`), randomized 200-trial dual-track `5 + 5 = 10`-seat election & integer `ComputeModelDNetSplits` (`45/35/20` + `M < 25` ramp-in across `M = 0..100`) Model D conservation properties, deep reorg cache consistency, and adversarial slot rotation/equivocation checks.
* `segwit_tests` (`src/test/segwit_tests.cpp`): `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, `BASE_NETWORK` + `UPGRADE_MODELD = 200`, `NODE_WITNESS`, `CTransaction::CURRENT_VERSION = 2`, BIP-144 witness serialization & `txid`/`wtxid` non-malleability, Bech32 v0 (`kt1q`/`tk1q`/`ktrt1q`) & Bech32m v1 (`kt1p`/`tk1p`/`ktrt1p`), P2WPKH/P2WSH/P2SH-SegWit signing & verification (`WITNESS_PUBKEYTYPE`, `WITNESS_MALLEATED`, `MINIMALIF`, `CONST_SCRIPTCODE`), BIP-141 PoW & PoS block witness commitments, `MAX_STANDARD_TX_WEIGHT` & `IsWitnessStandard`, SegWit PSBT roundtrips, Core write `TxToUniv`, and `CWallet::GetStakingBalance()` SegWit exclusion.
* `sharedmn_offer_tests` (`src/test/sharedmn_offer_tests.cpp`): KTIP-0013 P2P marketplace offers, join requests, cancellations & disk persistence — `offer_serialization_package_and_signature`, `offer_context_free_rules`, `offer_proof_of_funds_rules`, `offer_manager_limits_replacement_and_cleanup`, `offer_transient_vs_invalid_classification`, `offer_p2p_replacement_cooldown_and_prechecked_flag`, `join_request_validation_codec_and_limits`, and `offer_cancel_tombstone_and_disk_persistence`.
* `DoS_tests` (`src/test/DoS_tests.cpp`): Peer banning, `CBlockHeader` ADAM deserialization size bounds, duplicate `VERACK` / pre-sync `ADAMSOL` guard, `HEADERS` pre-sync validation, compact block `shorttxids` checks, and `DoS_shmnoffer_p2p_relay_version_gate_and_ratelimit` (SHMN P2P version gating and per-peer rate limiting).
* `bip324_tests` (`src/test/bip324_tests.cpp`): BIP324 v2 encrypted P2P AEAD roundtrip, AAD tamper rejection, rekeying, `ChaCha20Poly1305` error handling, and decoy flood disconnection.
* `blockencodings_tests` (`src/test/blockencodings_tests.cpp`): Compact block serialization, prefill bounds/overflow validation, `wtxid` v2 checks, and `CBlockHeader` ADAM deserialization bounds.
* `psbt_tests` (`src/test/psbt_tests.cpp`): BIP174 / BIP371 Taproot & BIP373 MuSig2 PSBT input/output serialization, `non_witness_utxo` / `witness_utxo` enforcement, `PSBTInput::Merge` conflict rejection, `4096` input/output cap, `PSBT_IN_TAP_KEY_SIG` length enforcement, and Taproot / MuSig2 / P2SH multisig signing and finalization.
* `script_tests` (`src/test/script_tests.cpp`): `SCRIPT_VERIFY_TAPROOT_BIP341`, base `OP_CHECKSIG` `SCRIPT_VERIFY_NULLFAIL`, MESCAL destination extraction, and CLTV timelock solvability.
* `rpc_tests` & `rpc_protx_tests` (`src/test/rpc_tests.cpp`): `IsAllowedHTTPRequestHost()` DNS-rebinding allowlist validation (`403 Forbidden`), `IsAllowedRPCOriginHost()` CSRF origin checks, `MAX_REST_MEMPOOL_TXS` cap, `protx` integer argument parsing, RPC batch limit & range checks, help port consistency, and end-to-end KTIP-0013 shared MN suites (`rpc_sharedmn_vault_musig2_and_ctv_exit_e2e`, `rpc_protx_shared_register_upreg_and_info_e2e`, `rpc_sharedmn_5owner_full_lifecycle_e2e`).
* `bip322_tests` (`src/test/bip322_tests.cpp`): BIP-322 generic signed message proofs (`P2PKH`, `P2WPKH`, `P2SH-P2WPKH`, `P2TR`, `createmusig2bip322` MuSig2 proofs).
* `descriptor_tests` (`src/test/descriptor_tests.cpp`): BIP-380..390 descriptor checksums/expansion (`tr()`, `wpkh()`, `sh()`, `pkh()`, range expansion, `getdescriptorinfo`, `deriveaddresses`, `scantxoutset`).
* `blockfilter_tests` (`src/test/blockfilter_tests.cpp`): BIP-157/158 GCS (`M=784931`, `P=19`) basic filter construction, `-blockfilterindex=basic`, and `getblockfilter`.
* `prune_tests` (`src/test/prune_tests.cpp`): Block pruning targets (`-prune`), undo retention, and `pruneblockchain` bounds.
* `muhash_tests` (`src/test/muhash_tests.cpp`): Zero-OpenSSL 3072-bit `MuHash3072` commutativity/inversion, `-coinstatsindex`, and `gettxoutsetinfo muhash`.
* `assumeutxo_tests` (`src/test/assumeutxo_tests.cpp`): Tri-state AssumeUTXO snapshot dump/load/verify (`dumptxoutset`, `loadtxoutset`, `verifytxoutset`) including `evodb` / `rewarddb` consistency.
* `erlay_tests` (`src/test/erlay_tests.cpp`): BIP-330 Erlay `PinSketch32` over `GF(2^32)`, salt key derivation, set-reconciliation rounds, sketch extension, and fallback.
* `silentpayments_tests` & `silentpayments_wallet_tests` (`src/test/silentpayments_tests.cpp`): BIP-352 Bech32m address codec (`ktsp`/`tksp`/`ktrtsp`/`sp`), all eligible input types, `NUMS_H` / `witver > 1` exclusions, untweaked P2TR signing, wallet auto/historical detection, persistence across reload, and spending received SP outputs.
* `wallet_tests` (`src/wallet/test/wallet_tests.cpp`): Coin selection (`>600`-input largest-first fallback), locked miner registration coins, expired CLTV spendability, encrypted BLS storage, SQLite3 backend (`TxnCommit` rollback sync) & lossless `migratewallet`, BIP-125 `bumpfee`/`psbtbumpfee`, TRUC/1P1C, descriptor wallets, `ExternalSigner --stdin signtx`, multi-wallet `-mnconflock`, `CWalletDB::Recover`, `__int128` saturating `CFeeRate::GetFee`, legacy `masternode.conf` migration (`0600` + `***REDACTED***` WIF redaction), backup `0600` permissions, `listtransactions_self_send_fee_and_abandoned` (explicit `"abandoned"` boolean and fee-only self-send visibility), and `sweep_expired_coinlock_registrations` (`CWallet::SweepExpiredCoinLockRegistrations`).

### Running Specific Tests
You can filter execution to a single test suite or specific test cases using the `--run_test` argument:
```bash
# Run core consensus, KTIP-0013 (CTV/MuSig2/PSBT/ProTx), reward ledger, chaos, upgrade, and MESCAL suites together
./src/test/test_kristatech --run_test=ctv_tests,musig2_tests,adam_tests,mescal_tests,mpa_tests,dip3_tests,network_upgrades_tests,rewardledger_tests,consensus_chaos_tests,psbt_tests,rpc_protx_tests

# Run the 5-owner 4,200 KRISTA Trustless Shared Masternode full lifecycle E2E test
./src/test/test_kristatech --run_test=rpc_protx_tests/rpc_sharedmn_5owner_full_lifecycle_e2e --log_level=test_suite

# Run a specific test case within mpa_tests
./src/test/test_kristatech --run_test=mpa_tests/modeld_adam_validator_split_and_tier_payout_test
```
Run `./src/test/test_kristatech --help` to see all available Boost.Test command-line flags.

---

## 2. C++ GUI Unit Tests (`test_kristatech-qt`)

If the Qt GUI is compiled, a separate unit test binary (`src/qt/test/test_kristatech-qt`) for Qt widgets and interface logic is created, executing **2 test classes / 25 explicit `private Q_SLOTS` test methods** — **`URITests` (`src/qt/test/uritests.h`, `13` methods)** and **`SharedMNSessionTests` (`src/qt/test/sharedmnsessiontests.h`, `12` methods)** (**29 QTest checks** total, `15 + 14` including QTest's implicit `initTestCase`/`cleanupTestCase`):
* `uriTests` & `transactionRecordTests`: `kristatech:` URI parsing and transaction record classification (including shared MN multi-payee reward attribution).
* `taprootAndPsbtUiTests`: Taproot (`kt1p...`) destination handling and PSBT UI flows.
* `wizardAndConsolidationTests`: Oversized UTXO handling (`TransactionTooLarge`), `>600`-input largest-first fallback, targeted UTXO consolidation preview, and `MNRow` `"Confirming (7/15)"` collateral confirmation progress display.
* `visualDesignerLifecycleTests` & `smartContractFriendlyListingTests`: `VisualDesignerDialog` block flow lifecycle, theme styling, IF-condition validation, and friendly smart contract listing.
* `securityUiHardeningTests`: Plain-text escaping in `DefaultDialog`, auto-expiring sensitive clipboard (`GUIUtil::setSensitiveClipboard`), PSBT full output audit & unknown-fee signing refusal, D-Bus HTML escaping, URI validation, and console command redaction.
* `faqAndAboutUiTests`: `SettingsFaqWidget` (**Help & FAQ**, 14-card search/category filters/deep-link) and `SettingsAboutWidget` (**About KristaTech**, version & clipboard copy).
* `topBarMoreMenuAndPinOptionTests`: `TopBar` **`MORE ▾`** dropdown (`Masternodes`, `Smart Contracts`, `Network Stats` / `Stats`) and **Settings -> Display & Units -> `Pin advanced tabs to top bar`** preference toggle.
* `masternodeClickResetCrashTests`: Safe `QPersistentModelIndex` row clicks, `MNRow` / `ReviveMNDialog` formatting, and `SnackBar` multi-line wrapping.
* `dashboardLifecycleAndTxClickTests`: Safe `DashboardWidget` and `TxDetailDialog` lifecycle cleanup and click handling.
* `silentPaymentsAndSqliteUiTests`: Qt6 BIP-352 Silent Payments (`ktsp1q...`) Receive/Send/Scan UI flows and in-place BDB-to-SQLite3 `migratewallet` UI integration.
* `pruningSnapshotDescriptorSignerUiTests`: Qt6 Block Pruning (`-prune >= 550` MiB / `pruneblockchain`), AssumeUTXO Snapshot Dump/Verify/Load, public-only Output Descriptors (`listdescriptors` / `importdescriptors`), and HWI External Signer (`-signer`) UI checks.

### Running GUI Tests Manually
```bash
# Run using X11 / XCB (depends Qt bundles the xcb platform plugin)
./src/qt/test/test_kristatech-qt

# Run headless on servers / CI without an active X server
xvfb-run -a ./src/qt/test/test_kristatech-qt
```

---

## 3. Python Functional & Integration Tests

Functional tests spin up local regtest nodes, connect them in various topologies, mine blocks, and call RPC methods to assert correct network behavior (such as block propagation, invalid transaction rejection, and activation of upgrades).

They are located in the [test/functional/](../test/functional/) directory.

### Requirements
- Python 3.x
- `kristatechd` and `kristatech-cli` binaries must be successfully built and present in `src/`.

### Running All Functional Tests
You can run the test runner script to execute the entire functional test suite:
```bash
python3 test/functional/test_runner.py
```

### Running a Specific Functional Test
You can run any functional test script individually:
```bash
# Run the ADAM Dual-Track & PoBLS consensus test
python3 test/functional/consensus_adam_dualtrack_pobls.py

# Run the consensus chaos & reorg determinism test
python3 test/functional/consensus_chaos_reorg.py

# Run the consensus miner registration test
python3 test/functional/consensus_miner_registration.py

# Run the MPA/PoMBL consensus test
python3 test/functional/consensus_pombl.py

# Run the developer treasury split and governance spend test
python3 test/functional/consensus_treasury_faucet.py

# Run KTDIP3 Masternode & MESCAL Taproot feature tests
python3 test/functional/feature_masternodes.py
python3 test/functional/feature_mescal_taproot.py
```

### Live KTIP-0013 5-Node Shared Masternode Demo
To spin up 5 independent `kristatechd -regtest` daemons end-to-end and verify atomic BIP-371 PSBT co-funding, `5-of-5 MuSig2`, `3-of-5 KTPROTX` leaf signing, consensus attack rejections, `4-of-5` offline unilateral `OP_CTV` rescue, and the C++ `4,200 KRISTA` Boost E2E lifecycle:
```bash
python3 contrib/demos/trustless_shared_mn_demo.py
```

### Debugging Failed Tests
Functional tests support several options for investigating failures:
* `--nocleanup`: Keeps temporary node directories and debug logs intact under `/tmp/kristatech_func_test_XXXXXX` for post-run inspection.
* `--loglevel=debug`: Outputs verbose trace messages from the test framework.
* `test_framework.log` and `nodeX/regtest/debug.log` will contain detailed execution logs of each node.

---

## 4. C++ Fuzz Testing (`fuzz_kristatech`)

A deterministic fuzzing binary (`src/test/fuzz_kristatech`) exercises parsing, cryptography, P2P framing, scripts, snapshots, RPC/HTTP/UniValue, and protocol codecs across **21 fuzz targets**:
`addrman`, `asmap`, `bip322`, `bip324`, `block_header_adam`, `blockfilter`, `crypto_and_encodings`, `descriptor`, `dip3_protx`, `erlay_reconciliation`, `external_signer_and_rpc`, `mescal`, `muhash_snapshot`, `musig2_and_sharedmn`, `p2p_messages`, `psbt`, `script_and_tx`, `silentpayments`, `torcontrol_and_bloom`, `univalue_and_http`, and `verify_script_taproot_ctv`.

```bash
# Run all 21 fuzz targets for 2,000 deterministic runs each
./src/test/fuzz_kristatech --target=all --runs=2000 --seed=20261214
```
