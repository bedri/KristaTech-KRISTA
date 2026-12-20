# KTIP-0013 Rev 3: Trustless Shared Masternodes — Live Demo & Mainnet Guide

**Five independent users who do not trust each other can co-fund a single `4,200 KRISTA` Masternode without handing custody of their keys or principal to any pool operator, coordinator, or majority collusion.**

Unlike conventional Masternode projects where shared MN pools rely on custodial websites, pooled hot wallets, or `M-of-N` multisig majorities capable of sweeping collateral, KristaTech (`v2.6.0.0`, Protocol `71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) enforces trustlessness at consensus using **Bitcoin Taproot**, **`MuSig2` (`BIP-327`)**, **`OP_CHECKTEMPLATEVERIFY` (`OP_CTV`, `BIP-119`)**, **`OP_CHECKSEQUENCEVERIFY` (`CSV`, `BIP-68/112`)**, and on-chain **`KTIP-0015` `rewarddb`** splitting.

---

## Media Showcase

| Asset | Format | Resolution / Spec | Direct File |
|---|---|---|---|
| **English Full Walkthrough** | `MP4` (`H.264` + `AAC 48kHz Stereo`, `faststart`) | `1920x1080 @ 30fps`, `130s` (`3,900` frames), `en_US-ryan-high` voiceover + ducked ambient bed | [krista_ktip0013_trustless_shared_mn_demo_en.mp4](media/krista_ktip0013_trustless_shared_mn_demo_en.mp4) |
| **Turkish Full Walkthrough** | `MP4` (`H.264` + `AAC 48kHz Stereo`, `faststart`) | `1920x1080 @ 30fps`, `132s` (`3,960` frames), `tr_TR-dfki-medium` voiceover + ducked ambient bed | [krista_ktip0013_trustless_shared_mn_demo_tr.mp4](media/krista_ktip0013_trustless_shared_mn_demo_tr.mp4) |
| **Animated Preview (GitHub / Forum)** | `GIF` | `960x540 @ 10fps`, `130s` (`1,300` frames) | [krista_ktip0013_trustless_shared_mn_demo_en.gif](media/krista_ktip0013_trustless_shared_mn_demo_en.gif) |

![KristaTech KTIP-0013 Trustless Shared Masternode Demo](media/krista_ktip0013_trustless_shared_mn_demo_en.gif)

---

## Why KTIP-0013 Eliminates Custodial Pool Risk

| Security Dimension | Legacy Shared MN Pools & Websites | KristaTech `KTIP-0013 Rev 3` Trustless Vault |
|---|---|---|
| **Collateral Custody** | Single pool admin or server holds the full `4,200 KRISTA` UTXO | **`5` independent wallets** keep their own keys; zero private key sharing |
| **Funding Atomicity** | Deposit to a pooled address first and trust the organizer | Single **atomic `BIP-371` PSBT** where each user signs only if all `5` inputs fund verified vault `Q` |
| **Majority Theft / Collusion** | `M-of-N` multisig majority can sweep the collateral to themselves | **Impossible:** Key-path is `5-of-5` `MuSig2`; `KTPROTX` admin leaf ends in **`OP_FALSE`** (provably unspendable) |
| **Reward Diversion** | Operator forwards rewards manually or changes `scriptPayout` | **`vPayees` is immutable** in `CProRegTx v3`; `CProUpRegTx v3` omits `vPayees` entirely; `CProUpRegTx v2` is rejected |
| **Per-Block UTXO Bloat** | Splitting coinbase outputs every block bloats UTXO sets | Accrued off-chainstate in **`KTIP-0015` `rewarddb`** (`nPassiveMn`, `nLlmq`, `nCoordPos`) down to the exact satoshi |
| **Disappeared Partners / Hostage** | Funds stay locked forever if `> N - M` partners go offline | After `csv_lock` (`43,200` blocks Mainnet), **any single survivor** broadcasts Leaf 0 `OP_CTV` refund to pay **all `5`** owners |

---

## Taproot Vault Architecture (`OP_1 <32B Q>`)

Every participant independently derives the exact same Taproot vault from `(mode="trustless", csv_lock, admin_m, participants_json, collateral_amount, refund_fee_sat)`. Because `Leaf 0` commits to `H_ctv_refund` and `Leaf 1` ends unconditionally in `OP_FALSE`, **no minority, majority (`3-of-5`), or compromised VPS operator can redirect collateral even by 1 satoshi**.

```mermaid
flowchart TD
    CoOwners["5 Independent Wallets (Alice, Bob, Carol, Dave, Eve) - Zero Key Sharing"] --> Psbt["Atomic BIP-371 PSBT Co-Funding (5 Inputs -> 1 Output)"]
    Psbt --> Q["Taproot Collateral UTXO: OP_1 32B Q"]
    Q --> KP["Key-Path: MuSig2(sorted pk_1..pk_5) - 5-of-5 64B Schnorr (Instant Exit / ProRegTx v3)"]
    Q --> L0["Leaf 0 (0xc0): csv_lock CSV DROP H_ctv CTV DROP 1-of-5 CHECKSIGADD"]
    Q --> L1["Leaf 1 (0xc0): OP_FALSE OP_IF KTPROTX M pk_1..pk_5 OP_ENDIF OP_FALSE"]
    L0 --> Exit["Unilateral Rescue Tx (Pays ALL 5 Co-Owners Automatically Minus Fee Share)"]
    L1 --> SpendDeny["Any UTXO Spend Attempt -> SCRIPT_ERR_EVAL_FALSE (Unspendable)"]
    L1 --> ProUp["3-of-5 Non-Custodial Operator / Voting Rotation (CProUpRegTx v3)"]
```

- **Protocol Reference:** [`doc/ktips/KTIP-0013_Trustless_Shared_Masternodes.md`](ktips/KTIP-0013_Trustless_Shared_Masternodes.md)
- **Vault & Consensus Engine:** [`src/evo/sharedmn.h`](../src/evo/sharedmn.h), [`src/evo/sharedmn.cpp`](../src/evo/sharedmn.cpp)
- **RPC Surface:** [`src/rpc/sharedmn.cpp`](../src/rpc/sharedmn.cpp), [`src/rpc/masternode.cpp`](../src/rpc/masternode.cpp)

---

## Mainnet Walkthrough (`4,200 KRISTA` = `5 x 840 KRISTA`)

Mainnet defaults enforce **`MAX_SHARED_MN_PAYEES = 5`**, **`MIN_SHARED_MN_SHARE_BPS = 2000`** (`20%`), **`DEFAULT_SHARED_MN_CSV_LOCK = 43200`** (~15 days at `2,880` blocks/day), and **`DEFAULT_CTV_REFUND_FEE = 100000` sat (`0.001 KRISTA`)**. On `4,200 KRISTA` split evenly (`2,000` bps each), the deterministic unilateral exit returns **`839.99980000 KRISTA`** (`83,999,980,000` sat) to each of the 5 wallets.

### Step 1 — Exchange Public Keys & Payout Addresses (Zero Private Keys Shared)

On each co-owner's independent local wallet (`Alice`, `Bob`, `Carol`, `Dave`, `Eve`):

```bash
PAYOUT_ADDR=$(kristatech-cli getnewaddress "" bech32)
kristatech-cli validateaddress "$PAYOUT_ADDR"
# Record both: "address" and 33-byte compressed "pubkey"
```

Assemble the agreed `PARTICIPANTS_JSON` array (`share_bps` sums to `10000`):

```json
[
  {"pubkey": "<ALICE_33B_PUBKEY>", "payout": "<ALICE_BECH32_PAYOUT>", "share_bps": 2000},
  {"pubkey": "<BOB_33B_PUBKEY>",   "payout": "<BOB_BECH32_PAYOUT>",   "share_bps": 2000},
  {"pubkey": "<CAROL_33B_PUBKEY>", "payout": "<CAROL_BECH32_PAYOUT>", "share_bps": 2000},
  {"pubkey": "<DAVE_33B_PUBKEY>",  "payout": "<DAVE_BECH32_PAYOUT>",  "share_bps": 2000},
  {"pubkey": "<EVE_33B_PUBKEY>",   "payout": "<EVE_BECH32_PAYOUT>",   "share_bps": 2000}
]
```

### Step 2 — Independent Vault Derivation & Consensus Verification

All 5 nodes run `create_vault` and `verify_vault` independently before committing a single satoshi:

```bash
kristatech-cli sharedmn create_vault trustless 43200 3 "$PARTICIPANTS_JSON" 4200 100000
# Record: taprootAddress, ownerPubKey, internalPubKey, merkleRoot,
#         ctvRefundHash, leaf1Admin.scriptHex, leaf1Admin.controlBlockHex

kristatech-cli sharedmn verify_vault trustless 43200 3 "$PARTICIPANTS_JSON" "<TAPROOT_ADDR>" 4200 100000
# Must return {"valid": true, "addressMatched": true, ...} on ALL 5 nodes!
```

### Step 3 — Atomic 5-Wallet `BIP-371` PSBT Co-Funding (`4,200 KRISTA`)

Note that `createpsbt` takes inputs as a JSON array and outputs as a **JSON object** (`{"address": amount, ...}`). Each partner selects an `>= 840.001 KRISTA` UTXO and sets their own change address:

```bash
# Coordinator builds unsigned PSBT (never touches anyone else's keys)
BASE_PSBT=$(kristatech-cli createpsbt \
  '[{"txid":"<TX_A>","vout":0},{"txid":"<TX_B>","vout":0},{"txid":"<TX_C>","vout":0},{"txid":"<TX_D>","vout":0},{"txid":"<TX_E>","vout":0}]' \
  '{"<TAPROOT_ADDR>":4200.0,"<CHG_A>":0.099,"<CHG_B>":0.099,"<CHG_C>":0.099,"<CHG_D>":0.099,"<CHG_E>":0.099}')

BASE_PSBT=$(kristatech-cli utxoupdatepsbt "$BASE_PSBT")

# Each co-owner inspects decoded outputs (verifies 4200 KRISTA -> verified TAPROOT_ADDR)
# and signs ONLY their own input locally:
PARTIAL_PSBT=$(kristatech-cli walletprocesspsbt "$BASE_PSBT" true | jq -r .psbt)

# Combine & broadcast once all 5 partials return:
COMBINED=$(kristatech-cli combinepsbt '["<PSBT_A>","<PSBT_B>","<PSBT_C>","<PSBT_D>","<PSBT_E>"]')
FINAL_HEX=$(kristatech-cli finalizepsbt "$COMBINED" true | jq -r .hex)
COL_TXID=$(kristatech-cli sendrawtransaction "$FINAL_HEX")
```

Wait **`PROTX_MIN_COLLATERAL_CONFS = 15`** confirmations (~7.5 minutes) before registering.

### Step 4 — VPS Operator Setup & Immutable `CProRegTx v3` Registration

On the hot Masternode VPS (remember: store operator secret only in `activemasternode.conf`, **never** put `masternodeprivkey=` in `kristatech.conf`):

```bash
kristatech-cli protx bls_generate
# VPS shares only "public" (opBlsPub) and "pop" (opBlsPoP) with the co-owners
```

Phase 1 (`prepare`) prepares the unsigned `CProRegTx v3` with a P2PKH `voteAddr` (`getnewaddress "" legacy`):

```bash
PAYEES_JSON='[
  {"payout":"<ALICE_BECH32_PAYOUT>","share_bps":2000},
  {"payout":"<BOB_BECH32_PAYOUT>",  "share_bps":2000},
  {"payout":"<CAROL_BECH32_PAYOUT>","share_bps":2000},
  {"payout":"<DAVE_BECH32_PAYOUT>", "share_bps":2000},
  {"payout":"<EVE_BECH32_PAYOUT>",  "share_bps":2000}
]'

PREP=$(kristatech-cli protx register_shared "$COL_TXID" 0 "<VPS_IP>:27999" "$OWNER_PUBKEY" \
  "$OP_BLS_PUB" "$VOTE_P2PKH_ADDR" 0 "$PAYEES_JSON" '{"mode":"prepare"}' "$OP_BLS_POP")
# Extract JSON fields "txHex" -> TX_HEX and "keyPathMsgHash" -> KEYPATH_MSG_HASH from $PREP
```

Phase 2 (`keypath` via `5-of-5 MuSig2` on `KEYPATH_MSG_HASH`):

```bash
# On each of the 5 nodes (using unsorted list PKS_JSON="[pkA,pkB,pkC,pkD,pkE]" and MERKLE_ROOT):
kristatech-cli musig2 nonce_gen "$MY_PUBKEY" "$KEYPATH_MSG_HASH" "$PKS_JSON" "$MERKLE_ROOT"
# Exchange pubNonces, then each node runs:
kristatech-cli musig2 partial_sign "$NONCE_HANDLE" "$MY_PUBKEY" "$KEYPATH_MSG_HASH" "$PKS_JSON" "$PUB_NONCES_JSON" "$MERKLE_ROOT"
# Aggregate 5 partialSigs -> 64-byte Schnorr SIG_HEX:
kristatech-cli musig2 aggregate "$PKS_JSON" "$PUB_NONCES_JSON" "$KEYPATH_MSG_HASH" "$PARTIAL_SIGS_JSON" "$MERKLE_ROOT"

# Broadcast CProRegTx v3 (4,200 KRISTA Taproot UTXO remains untouched):
PRO_TX_HASH=$(kristatech-cli protx register_shared "$COL_TXID" 0 "<VPS_IP>:27999" "$OWNER_PUBKEY" \
  "$OP_BLS_PUB" "$VOTE_P2PKH_ADDR" 0 "$PAYEES_JSON" \
  "{\"mode\":\"keypath\",\"txHex\":\"$TX_HEX\",\"signature\":\"$SIG_HEX\"}" "$OP_BLS_POP")
```

All co-owner payouts automatically accrue per credit in `KTIP-0015` `rewarddb` and appear in each wallet's `getwalletaccruedrewards`.

### Step 5 — `3-of-5` Operator Rotation Without Custody Risk (`CProUpRegTx v3`)

If the VPS operator disappears or needs replacement—even with 2 co-owners unreachable—any 3 partners rotate `opBlsPub` and `voteAddr` via the **unspendable `KTPROTX` leaf** (`vPayees` remains cryptographically locked):

```bash
PREP_UP=$(kristatech-cli protx update_registrar_shared "$PRO_TX_HASH" "$NEW_OP_BLS_PUB" "$NEW_VOTE_ADDR" \
  "{\"mode\":\"prepare\",\"leafScript\":\"$LEAF1_SCRIPT\"}" "$NEW_OP_BLS_POP")
# Extract JSON fields "txHex" -> UP_TX_HEX and "signHash" -> UP_SIGN_HASH from $PREP_UP

# Sequentially on Alice, Bob, and Carol (pass UP_SIGN_HASH + previous signatures JSON):
S1=$(kristatech-cli sharedmn sign_protx_leaf "$UP_SIGN_HASH" "$LEAF1_SCRIPT" "$LEAF1_CB" "$ALICE_PUBKEY" | jq -c .signatures)
S2=$(kristatech-cli sharedmn sign_protx_leaf "$UP_SIGN_HASH" "$LEAF1_SCRIPT" "$LEAF1_CB" "$BOB_PUBKEY" "$S1" | jq -c .signatures)
S3=$(kristatech-cli sharedmn sign_protx_leaf "$UP_SIGN_HASH" "$LEAF1_SCRIPT" "$LEAF1_CB" "$CAROL_PUBKEY" "$S2" | jq -c .signatures)

# Broadcast 3-of-5 ProUpRegTx v3:
kristatech-cli protx update_registrar_shared "$PRO_TX_HASH" "$NEW_OP_BLS_PUB" "$NEW_VOTE_ADDR" \
  "{\"mode\":\"tapscript\",\"txHex\":\"$UP_TX_HEX\",\"leafScript\":\"$LEAF1_SCRIPT\",\"controlBlock\":\"$LEAF1_CB\",\"signatures\":$S3}" \
  "$NEW_OP_BLS_POP"
```

### Step 6 — Exit Paths (Instant Cooperative vs Unilateral `OP_CTV` Rescue)

- **Instant Cooperative Exit (`build_coop_exit` / `finalize_coop_exit`, Zero Wait):** When all 5 co-owners agree, run `sharedmn build_coop_exit` $\rightarrow$ BIP-327 `MuSig2` (`nonce_gen`, `partial_sign`, `aggregate` for a `64B` key-path Schnorr witness) $\rightarrow$ `sharedmn finalize_coop_exit` and broadcast immediately without waiting `csv_lock`.
- **Qt6 Desktop Wallet Wizard & P2P Marketplace (`71013`):** Open **Masternodes** in `kristatech-qt` (footer **`+ Create / Join Shared MN`**, or open the **Shared** tab toolbar with **`Paste Code`** for `KTSMOFFER1:`/`KTSMJOIN1:`, **`Open .ktsm`**, **`Open Wizard`**, and **`+ Publish Offer`** defaulting to `8,640` blocks / 3 days). Browse the 3-sub-tab marketplace (**`Open Offers`** card view with `Eligible Only` balance filter, **`Quick Join`** broadcasting `shmnjoin` / `KTSMJOIN1:`, and **`Cancel Offer`** broadcasting `shmnocancel`; **`Active Shared MN`**; and **`Sessions & Requests`** with **`Accept & Add`**), persisted atomically in `<datadir>/sharedmn_offers.dat` (`KTSM` v1). Launch the 5-step wizard (`SharedMNWizardDialog` with `KTSM1:` / `.ktsm` packages, independent `verify_vault` gate, mandatory `decodepsbt` client-side audit gate, two-round `MuSig2`, `3-of-5` operator rotation, cooperative exit, and CSV-gated CTV rescue).
- **Unilateral Rescue (After `csv_lock` = `43,200` Blocks):** Even if 4 partners permanently vanish, **any single surviving wallet** executes:

```bash
EXIT_RES=$(kristatech-cli sharedmn build_ctv_exit \
  "$COL_TXID" 0 43200 3 "$PARTICIPANTS_JSON" 100000 true 4200 trustless)
kristatech-cli sendrawtransaction "$(echo "$EXIT_RES" | jq -r .hex)"
# Broadcasts deterministic tx paying ALL 5 wallets: 839.99980000 KRISTA each!
```

---

## Live Reproducible Verification (~11s Regtest + Boost `4,200 KRISTA` E2E)

Do not take our word for it—reproduce the entire 9-stage attack & recovery suite locally against 5 isolated `kristatechd -regtest` daemons in ~11 seconds (Mainnet `~/.kristatech`, Desktop Qt, Seed 1–4, and Pods 01–10 remain completely untouched):

```bash
# Run full 5-daemon live Regtest + C++ 4,200 KRISTA Boost E2E
python3 contrib/demos/trustless_shared_mn_demo.py

# Or run the C++ 5-owner 4,200 KRISTA CProRegTx v3 + LLMQ + rewarddb E2E suite directly
./src/test/test_kristatech --run_test=rpc_protx_tests/rpc_sharedmn_5owner_full_lifecycle_e2e --log_level=test_suite
```

### Verified Live Capture Highlights *(Historical capture on `v2.4.0.0`, Protocol `71011`, `11.13s`)*

| Stage | Live Verified Fact / Cryptographic Proof |
|---|---|
| **5/5 Vault Agreement** | Taproot `ktrt1pdegxe0lt4a0wgavm3njvttw05lsj2dm6fww668jhpd9c6v4vt4hq70ucwg` (`ownerPubKey`: `026e506cbfebaf5ee4759b8ce4c5adcfa7e125377a4b9dad1e570b4b8d32ac5d6e`) |
| **`OP_CTV` Template Hash** | `H_ctv = 36b2f281307184376344a250a088f189eec224e22efe9cc0dead26b97907d925` (`5/5` identical via `verify_vault`) |
| **Atomic 5-Wallet PSBT (`#122`)** | Collateral Outpoint `85bbf8fe7411a9af5d633fd40587be68c7eed9bc2269cae01346baac2cd49a1f:0` (`1,000.0 KRISTA` Regtest) |
| **`5-of-5 MuSig2` Schnorr** | Valid `64B` signature `e77ffaba535e1fc961c8b314d559d30b0ea1271b35c514134787480d53c5d95ef0f177db80df05c917f5c9872c99dd8b3c8d97963536bc03c03b5f8b07b5aae4` |
| **`3-of-5 KTPROTX` Leaf** | Signed by Alice, Bob, Carol (`signedCount: 3/3`, `complete: true`; Dave & Eve offline) |
| **Attack A (Early CSV at `1` conf)** | **REJECTED:** `64: non-BIP68-final` |
| **Attack B (`-1` sat on `vout[0]`)** | **REJECTED:** `16: mandatory-script-verify-flag-failed (Template hash mismatch for OP_CHECKTEMPLATEVERIFY)` |
| **Catastrophe Rescue (`#133`)** | Alice/Bob/Carol/Dave stopped -> Eve alone broadcasts `3798f530bfc34c0e9aea533e00430a4a1ddb44d7ffa6b1c97a2efa7a18accc50`; **all `5` wallets verified `199.99980000 KRISTA` each** |
| **Boost `4,200 KRISTA` E2E** | `rpc_protx_tests/rpc_sharedmn_5owner_full_lifecycle_e2e` -> **PASS (`0.22s`, `No errors detected`)** |

---

## Bitcointalk Showcase BBCode (Ready to Paste — Board 159)

Ready to paste directly into Bitcointalk (`[ANN]` / Board 159):

```bbcode
[center]
[size=18pt][b][color=#4A6AB0]KristaTech (KRISTA) v2.6.0.0 — Trustless Shared Masternodes (KTIP-0013 Rev 3)[/color][/b][/size]
[size=12pt][b]5 Strangers. 1 Masternode (4,200 KRISTA). Zero Custodial Pool Risk. (Proto 71013 | min 71012)[/b][/size]

[url=https://github.com/bedri/KristaTech-KRISTA/blob/develop/doc/media/krista_ktip0013_trustless_shared_mn_demo_en.mp4][img]https://raw.githubusercontent.com/bedri/KristaTech-KRISTA/develop/doc/media/krista_ktip0013_trustless_shared_mn_demo_en.gif[/img][/url]
[i](Watch full 1080p MP4 demo & reproduction guide in the repository: doc/Trustless_Shared_Masternode_Demo.md)[/i]
[/center]

[hr]

[b][color=#4A6AB0]Why Almost Every Shared Masternode Pool Is Custodial — And How KRISTA Solves It[/color][/b]
Traditional shared Masternode setups force partners to deposit collateral into a pool operator's wallet or an [tt]M-of-N[/tt] multisig where a colluding majority can run away with the principal.

[b]KristaTech KTIP-0013 Rev 3[/b] combines [b]Taproot[/b] + [b]MuSig2 (BIP-327)[/b] + [b]OP_CHECKTEMPLATEVERIFY (BIP-119)[/b] + [b]CSV (BIP-68/112)[/b] + on-chain [b]KTIP-0015 rewarddb[/b] accounting:
[list]
[li][b]Zero Key Sharing:[/b] 5 independent wallets hold their own keys locally and co-fund atomically via a single [b]BIP-371 PSBT[/b].[/li]
[li][b]Majority Theft Is Mathematically Blocked:[/b] Cooperative key-path requires [b]5-of-5 MuSig2[/b]. The [tt]3-of-5 KTPROTX[/tt] admin leaf ends in [tt]OP_FALSE[/tt] — it can rotate a compromised VPS operator BLS key via [tt]CProUpRegTx v3[/tt], but [b]can never spend the collateral UTXO[/b] or alter immutable [tt]vPayees[/tt].[/li]
[li][b]4-of-5 Catastrophe Recovery:[/b] After the relative [tt]CSV[/tt] timelock expires ([tt]43,200[/tt] blocks Mainnet), [b]any single co-owner[/b] executes the deterministic [tt]OP_CTV[/tt] exit transaction paying all 5 co-owners simultaneously.[/li]
[li][b]Zero UTXO Bloat:[/b] All 5 immutable co-owner splits accrue off-chainstate in [tt]rewarddb[/tt] down to the exact satoshi.[/li]
[/list]

[b][color=#2B6CB0]Live Verified On-Chain Proof (Not Slideware — Reproduce in 11 Seconds!)[/color][/b]
Run [tt]python3 contrib/demos/trustless_shared_mn_demo.py[/tt] against 5 real [tt]kristatechd[/tt] daemons [i](sample capture recorded on v2.4.0.0 / Proto 71011; current release v2.6.0.0 / Proto 71013)[/i]:
[code]
• Taproot Vault (5/5 Verified) : ktrt1pdegxe0lt4a0wgavm3njvttw05lsj2dm6fww668jhpd9c6v4vt4hq70ucwg
• OP_CTV Template Hash         : 36b2f281307184376344a250a088f189eec224e22efe9cc0dead26b97907d925
• Atomic 5-Wallet PSBT (#122)  : 85bbf8fe7411a9af5d633fd40587be68c7eed9bc2269cae01346baac2cd49a1f:0
• Attack A (Premature CSV)     : REJECTED -> 64: non-BIP68-final
• Attack B (-1 Satoshi Tamper) : REJECTED -> 16: mandatory-script-verify-flag-failed (Template hash mismatch for OP_CHECKTEMPLATEVERIFY)
• 4-of-5 Shutdown Rescue (#133): Eve alone broadcasts 3798f530bfc34c0e9aea533e00430a4a1ddb44d7ffa6b1c97a2efa7a18accc50
                                 -> All 5 independent wallets verified 199.99980000 KRISTA each!
• 4,200 KRISTA C++ Boost E2E   : PASS (rpc_protx_tests/rpc_sharedmn_5owner_full_lifecycle_e2e)
[/code]

[b]Fair-Launch Core Specs:[/b] 0 Premine | 210M Hard Cap | Model D 45% MN / 35% PoW (ADAM) / 20% PoS (with M < 25 LLMQ ramp-in) | KTIP-0016 Three-Tier Security (0 -> 250 -> 4,200 KRISTA)
[b]Source & Full Guide:[/b] [url=https://github.com/bedri/KristaTech-KRISTA]github.com/bedri/KristaTech-KRISTA[/url] | [url=https://github.com/bedri/KristaTech-KRISTA/blob/develop/doc/Trustless_Shared_Masternode_Demo.md]doc/Trustless_Shared_Masternode_Demo.md[/url]
```
