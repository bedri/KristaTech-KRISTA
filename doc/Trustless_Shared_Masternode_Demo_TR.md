# KTIP-0013 Rev 3: Emanetsiz Paylaşımlı Masternode — Canlı Demo ve Mainnet Rehberi

**Birbirini hiç tanımayan ve güvenmeyen 5 bağımsız kullanıcı, anahtarlarını veya anapara emanetini hiçbir havuz operatörüne, koordinatöre ya da çoğunluk koalisyonuna devretmeden tek bir `4,200 KRISTA` Masternode kurabilir.**

Klasik Masternode projelerindeki paylaşımlı havuzlar merkezi web sitelerine, emanet cüzdanlara veya çoğunluğun (`M-of-N`) anlaşarak fonu çekebildiği multisig kurgulara dayanır. KristaTech (`v2.6.0.0`, Protokol `71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`), emanetsizliği doğrudan konsensüs katmanında zorunlu kılar: **Bitcoin Taproot**, **`MuSig2` (`BIP-327`)**, **`OP_CHECKTEMPLATEVERIFY` (`OP_CTV`, `BIP-119`)**, **`OP_CHECKSEQUENCEVERIFY` (`CSV`, `BIP-68/112`)** ve zincir içi **`KTIP-0015` `rewarddb`** pay defteri.

---

## Medya Vitrini

| İçerik | Biçim | Çözünürlük / Teknik Bilgi | Dosya |
|---|---|---|---|
| **Türkçe Tam Anlatım Videosu** | `MP4` (`H.264` + `AAC 48kHz Stereo`, `faststart`) | `1920x1080 @ 30fps`, `132 sn` (`3,960` kare), `tr_TR-dfki-medium` seslendirme + ortam müziği | [krista_ktip0013_trustless_shared_mn_demo_tr.mp4](media/krista_ktip0013_trustless_shared_mn_demo_tr.mp4) |
| **İngilizce Tam Anlatım Videosu** | `MP4` (`H.264` + `AAC 48kHz Stereo`, `faststart`) | `1920x1080 @ 30fps`, `130 sn` (`3,900` kare), `en_US-ryan-high` seslendirme + ortam müziği | [krista_ktip0013_trustless_shared_mn_demo_en.mp4](media/krista_ktip0013_trustless_shared_mn_demo_en.mp4) |
| **Hareketli Önizleme (GitHub / Forum)** | `GIF` | `960x540 @ 10fps`, `130 sn` (`1,300` kare) | [krista_ktip0013_trustless_shared_mn_demo_en.gif](media/krista_ktip0013_trustless_shared_mn_demo_en.gif) |

![KristaTech KTIP-0013 Emanetsiz Paylaşımlı Masternode Demosu](media/krista_ktip0013_trustless_shared_mn_demo_en.gif)

---

## KTIP-0013 Emanet ve Havuz Riskini Nasıl Ortadan Kaldırır?

| Güvenlik Boyutu | Klasik Paylaşımlı MN Havuzları | KristaTech `KTIP-0013 Rev 3` Emanetsiz Kasa |
|---|---|---|
| **Anapara Emaneti** | Tek operatör veya web sitesi tüm `4,200 KRISTA` UTXO'sunu tutar | **`5` bağımsız cüzdan** kendi anahtarını yerel tutar; sıfır key paylaşımı |
| **Fonlama Atomikliği** | Önce havuz adresine gönderip yöneticiye güvenmek gerekir | Tek **atomik `BIP-371` PSBT**: herkes yalnızca doğrulanmış `Q` kasasını görürse imzalar |
| **Çoğunluk Gaspı (`M < N`)** | `M-of-N` çoğunluk anlaşarak teminatı kendi adresine süpürebilir | **İmkansız:** Key-path `5-of-5 MuSig2`; `KTPROTX` yönetici yaprağı **`OP_FALSE`** ile biter (harcanamaz) |
| **Ödül Yönlendirme Saldırısı** | Operatör ödülü manuel dağıtır veya `scriptPayout` değerini değiştirir | **`vPayees` değişmezdir** (`CProRegTx v3`); `CProUpRegTx v3` alanı hiç içermez; `v2` reddedilir |
| **Blok Başına UTXO Şişmesi** | Her blokta çoklu coinbase çıktısı UTXO setini şişirir | Paylar **`KTIP-0015` `rewarddb`** içinde satoshi hassasiyetinde birikir, eşikte otomatik ödenir |
| **Ortakların Kaybolması** | `> N - M` ortak çevrimdışı kalırsa anapara sonsuza dek kilitlenir | `csv_lock` (`43,200` blok Mainnet) sonrası **tek bir canlı ortak** `OP_CTV` çıkışıyla **5 ortağa da** iade yapar |

---

## Taproot Kasa Mimarisi (`OP_1 <32B Q>`)

Tüm katılımcılar aynı parametrelerle `(mode="trustless", csv_lock, admin_m, participants_json, collateral_amount, refund_fee_sat)` deterministik olarak birebir aynı Taproot kasasını türetir. `Leaf 0` yaprağı `H_ctv_refund` şablon hash'ine kilitli olduğu ve `Leaf 1` koşulsuz `OP_FALSE` ile bittiği için **hiçbir azınlık, `3-of-5` çoğunluk veya ele geçirilmiş VPS operatörü anaparadan 1 satoshi bile saptıramaz**.

```mermaid
flowchart TD
    CoOwners["5 Bağımsız Cüzdan (Alice, Bob, Carol, Dave, Eve) - Sıfır Key Paylaşımı"] --> Psbt["Atomik BIP-371 PSBT Fonlama (5 Girdi -> 1 Kasa Çıktısı)"]
    Psbt --> Q["Taproot Teminat UTXO: OP_1 32B Q"]
    Q --> KP["Key-Path: MuSig2(sıralı pk_1..pk_5) - 5/5 64B Schnorr (Anında Çıkış / ProRegTx v3)"]
    Q --> L0["Leaf 0 (0xc0): csv_lock CSV DROP H_ctv CTV DROP 1-of-5 CHECKSIGADD"]
    Q --> L1["Leaf 1 (0xc0): OP_FALSE OP_IF KTPROTX M pk_1..pk_5 OP_ENDIF OP_FALSE"]
    L0 --> Exit["Tek Taraflı Kurtarma İşlemi (5 Ortağın Tümüne Payını Otomatik Öder)"]
    L1 --> SpendDeny["UTXO Harcama Girişimi -> SCRIPT_ERR_EVAL_FALSE (Harcanamaz)"]
    L1 --> ProUp["3-of-5 Emanetsiz Operatör / Oy Rotasyonu (CProUpRegTx v3)"]
```

- **Protokol Şartnamesi:** [`doc/ktips/KTIP-0013_Trustless_Shared_Masternodes_TR.md`](ktips/KTIP-0013_Trustless_Shared_Masternodes_TR.md)
- **Konsensüs & Kasa Motoru:** [`src/evo/sharedmn.h`](../src/evo/sharedmn.h), [`src/evo/sharedmn.cpp`](../src/evo/sharedmn.cpp)
- **RPC Komutları:** [`src/rpc/sharedmn.cpp`](../src/rpc/sharedmn.cpp), [`src/rpc/masternode.cpp`](../src/rpc/masternode.cpp)

---

## Mainnet Adım Adım Kurulum Rehberi (`4,200 KRISTA` = `5 x 840 KRISTA`)

Mainnet sabitleri: **`MAX_SHARED_MN_PAYEES = 5`**, **`MIN_SHARED_MN_SHARE_BPS = 2000`** (`%20`), **`DEFAULT_SHARED_MN_CSV_LOCK = 43200`** (~15 gün, `2,880` blok/gün) ve **`DEFAULT_CTV_REFUND_FEE = 100000` sat (`0.001 KRISTA`)**. Eşit 5 ortak (`2,000` bps) payında tek taraflı `OP_CTV` çıkışı her bir cüzdana tam **`839.99980000 KRISTA`** (`83,999,980,000` satoshi) iade eder.

### Adım 1 — Genel Anahtar ve Ödeme Adresi Paylaşımı (Private Key Çıkmaz)

Her ortak kendi yerel cüzdanında (`Alice`, `Bob`, `Carol`, `Dave`, `Eve`) yerel adresini üretir:

```bash
PAYOUT_ADDR=$(kristatech-cli getnewaddress "" bech32)
kristatech-cli validateaddress "$PAYOUT_ADDR"
# Yalnızca "address" ve 33 baytlık sıkıştırılmış "pubkey" paylaşılır
```

Ortakların üzerinde uzlaştığı `PARTICIPANTS_JSON` dizisi (`share_bps` toplamı `10000`):

```json
[
  {"pubkey": "<ALICE_33B_PUBKEY>", "payout": "<ALICE_BECH32_PAYOUT>", "share_bps": 2000},
  {"pubkey": "<BOB_33B_PUBKEY>",   "payout": "<BOB_BECH32_PAYOUT>",   "share_bps": 2000},
  {"pubkey": "<CAROL_33B_PUBKEY>", "payout": "<CAROL_BECH32_PAYOUT>", "share_bps": 2000},
  {"pubkey": "<DAVE_33B_PUBKEY>",  "payout": "<DAVE_BECH32_PAYOUT>",  "share_bps": 2000},
  {"pubkey": "<EVE_33B_PUBKEY>",   "payout": "<EVE_BECH32_PAYOUT>",   "share_bps": 2000}
]
```

### Adım 2 — 5 Düğümde Bağımsız Kasa Türetme ve Doğrulama

Hiçbir katılımcı tek bir satoshi kilitlemeden önce kendi düğümünde kasa adresini ve `OP_CTV` şablonunu doğrular:

```bash
kristatech-cli sharedmn create_vault trustless 43200 3 "$PARTICIPANTS_JSON" 4200 100000
# Kaydedilecekler: taprootAddress, ownerPubKey, internalPubKey, merkleRoot,
#                  ctvRefundHash, leaf1Admin.scriptHex, leaf1Admin.controlBlockHex

kristatech-cli sharedmn verify_vault trustless 43200 3 "$PARTICIPANTS_JSON" "<TAPROOT_ADDR>" 4200 100000
# 5 düğümün tamamında {"valid": true, "addressMatched": true, ...} dönmelidir!
```

### Adım 3 — Atomik 5 Cüzdanlı `BIP-371` PSBT Fonlama (`4,200 KRISTA`)

`createpsbt` RPC'sinde çıktılar JSON dizisi değil **JSON nesnesi** (`{"adres": tutar, ...}`) olarak verilir. Her ortak kendi `>= 840.001 KRISTA` UTXO'sunu ve kendi para üstü (`change`) adresini bildirir:

```bash
# Koordinatör imzasız PSBT'yi oluşturur (başka kimsenin anahtarını görmez)
BASE_PSBT=$(kristatech-cli createpsbt \
  '[{"txid":"<TX_A>","vout":0},{"txid":"<TX_B>","vout":0},{"txid":"<TX_C>","vout":0},{"txid":"<TX_D>","vout":0},{"txid":"<TX_E>","vout":0}]' \
  '{"<TAPROOT_ADDR>":4200.0,"<CHG_A>":0.099,"<CHG_B>":0.099,"<CHG_C>":0.099,"<CHG_D>":0.099,"<CHG_E>":0.099}')

BASE_PSBT=$(kristatech-cli utxoupdatepsbt "$BASE_PSBT")

# Her ortak decode edilmiş çıktıda 4200 KRISTA -> doğrulanmış TAPROOT_ADDR görür
# ve YALNIZCA kendi girdisini yerel olarak imzalar:
PARTIAL_PSBT=$(kristatech-cli walletprocesspsbt "$BASE_PSBT" true | jq -r .psbt)

# 5 kısmi PSBT birleştirilir ve yayınlanır:
COMBINED=$(kristatech-cli combinepsbt '["<PSBT_A>","<PSBT_B>","<PSBT_C>","<PSBT_D>","<PSBT_E>"]')
FINAL_HEX=$(kristatech-cli finalizepsbt "$COMBINED" true | jq -r .hex)
COL_TXID=$(kristatech-cli sendrawtransaction "$FINAL_HEX")
```

Kayıttan önce **`PROTX_MIN_COLLATERAL_CONFS = 15`** blok (~7.5 dakika) onay beklenir.

### Adım 4 — VPS Operatör Kurulumu ve Değişmez `CProRegTx v3` Kaydı

Sıcak Masternode VPS sunucusunda `protx bls_generate` çalıştırılır (Single-IP Multi-MN standardı gereği operatör gizli anahtarı yalnızca `activemasternode.conf` içine konur; `kristatech.conf` içine asla `masternodeprivkey=` yazılmaz):

```bash
kristatech-cli protx bls_generate
# VPS ortaklarla yalnızca "public" (opBlsPub) ve "pop" (opBlsPoP) alanlarını paylaşır
```

1. Aşama (`prepare`): İmzalanmamış `CProRegTx v3` hazırlanır (`voteAddr` P2PKH olmalıdır: `getnewaddress "" legacy`):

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
# Çıktı JSON'daki "txHex" -> TX_HEX ve "keyPathMsgHash" -> KEYPATH_MSG_HASH alanları alınır
```

2. Aşama (`keypath` — `KEYPATH_MSG_HASH` üzerinde `5-of-5 MuSig2`):

```bash
# 5 düğümün her birinde (sırasız PKS_JSON="[pkA,pkB,pkC,pkD,pkE]" ve MERKLE_ROOT ile):
kristatech-cli musig2 nonce_gen "$MY_PUBKEY" "$KEYPATH_MSG_HASH" "$PKS_JSON" "$MERKLE_ROOT"
# pubNonce değerleri paylaşılır ve her düğüm kendi kısmi imzasını üretir:
kristatech-cli musig2 partial_sign "$NONCE_HANDLE" "$MY_PUBKEY" "$KEYPATH_MSG_HASH" "$PKS_JSON" "$PUB_NONCES_JSON" "$MERKLE_ROOT"
# 5 kısmi imza tek 64 baytlık Schnorr SIG_HEX imzasına birleştirilir:
kristatech-cli musig2 aggregate "$PKS_JSON" "$PUB_NONCES_JSON" "$KEYPATH_MSG_HASH" "$PARTIAL_SIGS_JSON" "$MERKLE_ROOT"

# CProRegTx v3 yayınlanır (4,200 KRISTA Taproot UTXO'su hiç harcanmaz):
PRO_TX_HASH=$(kristatech-cli protx register_shared "$COL_TXID" 0 "<VPS_IP>:27999" "$OWNER_PUBKEY" \
  "$OP_BLS_PUB" "$VOTE_P2PKH_ADDR" 0 "$PAYEES_JSON" \
  "{\"mode\":\"keypath\",\"txHex\":\"$TX_HEX\",\"signature\":\"$SIG_HEX\"}" "$OP_BLS_POP")
```

Masternode ödülleri blok başı UTXO şişmesi olmadan `KTIP-0015` `rewarddb` içinde birikir ve her ortağın `getwalletaccruedrewards` sorgusunda görünür.

### Adım 5 — Anaparaya Dokunmadan `3-of-5` Operatör Yenileme (`CProUpRegTx v3`)

VPS operatörü kaybolursa veya değiştirilecekse — 2 ortak çevrimdışı olsa dahi — herhangi 3 ortak **harcanamaz `KTPROTX` yaprağı** üzerinden `opBlsPub` ve `voteAddr` güncelleyebilir (`vPayees` değiştirilemez):

```bash
PREP_UP=$(kristatech-cli protx update_registrar_shared "$PRO_TX_HASH" "$NEW_OP_BLS_PUB" "$NEW_VOTE_ADDR" \
  "{\"mode\":\"prepare\",\"leafScript\":\"$LEAF1_SCRIPT\"}" "$NEW_OP_BLS_POP")
# Çıktı JSON'daki "txHex" -> UP_TX_HEX ve "signHash" -> UP_SIGN_HASH alanları alınır

# Sırayla Alice, Bob ve Carol üzerinde imzalanır (UP_SIGN_HASH + önceki signatures dizisi):
S1=$(kristatech-cli sharedmn sign_protx_leaf "$UP_SIGN_HASH" "$LEAF1_SCRIPT" "$LEAF1_CB" "$ALICE_PUBKEY" | jq -c .signatures)
S2=$(kristatech-cli sharedmn sign_protx_leaf "$UP_SIGN_HASH" "$LEAF1_SCRIPT" "$LEAF1_CB" "$BOB_PUBKEY" "$S1" | jq -c .signatures)
S3=$(kristatech-cli sharedmn sign_protx_leaf "$UP_SIGN_HASH" "$LEAF1_SCRIPT" "$LEAF1_CB" "$CAROL_PUBKEY" "$S2" | jq -c .signatures)

# 3-of-5 ProUpRegTx v3 yayınlanır:
kristatech-cli protx update_registrar_shared "$PRO_TX_HASH" "$NEW_OP_BLS_PUB" "$NEW_VOTE_ADDR" \
  "{\"mode\":\"tapscript\",\"txHex\":\"$UP_TX_HEX\",\"leafScript\":\"$LEAF1_SCRIPT\",\"controlBlock\":\"$LEAF1_CB\",\"signatures\":$S3}" \
  "$NEW_OP_BLS_POP"
```

### Adım 6 — Çıkış Senaryoları (Anında İşbirlikçi vs Tek Taraflı `OP_CTV` Kurtarma)

- **Anında İşbirlikçi Çıkış (`build_coop_exit` / `finalize_coop_exit`, Bekleme Yok):** Tüm 5 ortak anlaşarak `sharedmn build_coop_exit` $\rightarrow$ BIP-327 `MuSig2` $\rightarrow$ `sharedmn finalize_coop_exit` adımlarıyla `csv_lock` beklemeden teminatı anında böler.
- **Qt6 Masaüstü Cüzdan Sihirbazı ve P2P Pazar Yeri (`71013`):** `kristatech-qt` içinde **Masternodes** alt çubuğundaki **`+ Create / Join Shared MN`** düğmesinden (veya **Shared** sekmesi üst araç çubuğundaki **`Kod Yapıştır`** [`KTSMOFFER1:`/`KTSMJOIN1:`], **`.ktsm Aç`**, **`Sihirbazı Aç`** ve varsayılan `8.640` blok / 3 günlük **`+ Açık İlan Yayınla`** düğmelerinden) 3 alt sekmeli P2P pazar yerini (**`Açık İlanlar`** — `Sadece Bakiyeme Uygun` filtresi, `shmnjoin` / `KTSMJOIN1:` yayınlayan **`Tek Tıkla Katıl`** ve `shmnocancel` yayınlayan **`İlanı İptal Et`**; **`Aktif Paylaşımlı MN`**; **`Oturumlarım & İstekler`** — **`Kabul Et & Ekle`**) açabilirsiniz. İlan/istek/iptal havuzu `<datadir>/sharedmn_offers.dat` (`KTSM` v1) dosyasına atomik olarak kaydedilir; 5 adımlı sihirbaz (`KTSM1:`, zorunlu yerel `verify_vault` ve `decodepsbt` denetimi, iki turlu `MuSig2`, 3-of-5 operatör değişikliği, anında ortak çıkış ve CTV acil çıkış) doğrudan buradan yönetilir.
- **Tek Taraflı Kurtarma (`csv_lock` = `43,200` Blok Sonrası):** 4 ortak tamamen kaybolsa bile **hayatta kalan tek bir ortak** şu komutla tüm ortakların payını iade eder:

```bash
EXIT_RES=$(kristatech-cli sharedmn build_ctv_exit \
  "$COL_TXID" 0 43200 3 "$PARTICIPANTS_JSON" 100000 true 4200 trustless)
kristatech-cli sendrawtransaction "$(echo "$EXIT_RES" | jq -r .hex)"
# 5 cüzdanın tamamına aynı işlemde 839.99980000 KRISTA öder!
```

---

## Canlı Yeniden Üretilebilir Doğrulama (~11 Sn Regtest + `4,200 KRISTA` Boost E2E)

Anlatılan her garanti yerel makinenizde 5 izole `kristatechd -regtest` süreciyle ~11 saniyede canlı doğrulanabilir (Mainnet `~/.kristatech`, masaüstü Qt cüzdanı, Seed 1–4 ve Pod 01–10 sunucularına hiç dokunulmaz):

```bash
# 9 aşamalı canlı 5-düğüm Regtest + C++ 4,200 KRISTA Boost E2E çalıştır
python3 contrib/demos/trustless_shared_mn_demo.py

# Veya yalnızca 5-sahip 4,200 KRISTA CProRegTx v3 + LLMQ + rewarddb Boost E2E testini çalıştır
./src/test/test_kristatech --run_test=rpc_protx_tests/rpc_sharedmn_5owner_full_lifecycle_e2e --log_level=test_suite
```

### Gerçek Koşuda Yakalanan Canlı Doğrulama Çıktıları *(`v2.4.0.0`, Protokol `71011`, `11.13 sn` tarihsel yakalama)*

| Aşama | Canlı Doğrulanmış Kriptografik / Zincir Çıktısı |
|---|---|
| **5/5 Kasa Mutabakatı** | Taproot `ktrt1pdegxe0lt4a0wgavm3njvttw05lsj2dm6fww668jhpd9c6v4vt4hq70ucwg` (`ownerPubKey`: `026e506cbfebaf5ee4759b8ce4c5adcfa7e125377a4b9dad1e570b4b8d32ac5d6e`) |
| **`OP_CTV` Şablon Hash** | `H_ctv = 36b2f281307184376344a250a088f189eec224e22efe9cc0dead26b97907d925` (`verify_vault` 5/5 birebir eşit) |
| **Atomik 5 Cüzdanlı PSBT (`#122`)** | Teminat UTXO `85bbf8fe7411a9af5d633fd40587be68c7eed9bc2269cae01346baac2cd49a1f:0` (`1,000.0 KRISTA` Regtest) |
| **`5-of-5 MuSig2` Schnorr** | Geçerli `64B` imza `e77ffaba535e1fc961c8b314d559d30b0ea1271b35c514134787480d53c5d95ef0f177db80df05c917f5c9872c99dd8b3c8d97963536bc03c03b5f8b07b5aae4` |
| **`3-of-5 KTPROTX` Yönetici** | Alice, Bob, Carol imzaladı (`signedCount: 3/3`, `complete: true`; Dave & Eve çevrimdışı) |
| **Saldırı A (1 onayda erken CSV)** | **REDDEDİLDİ:** `64: non-BIP68-final` |
| **Saldırı B (`vout[0]` `-1` satoshi)** | **REDDEDİLDİ:** `16: mandatory-script-verify-flag-failed (Template hash mismatch for OP_CHECKTEMPLATEVERIFY)` |
| **Felaket Kurtarma (`#133`)** | Alice/Bob/Carol/Dave süreçleri durduruldu -> Eve tek başına `3798f530bfc34c0e9aea533e00430a4a1ddb44d7ffa6b1c97a2efa7a18accc50` işlemini yayınladı; **5 cüzdanın tamamı `199.99980000 KRISTA` bakiye aldı** |
| **Boost `4,200 KRISTA` E2E** | `rpc_protx_tests/rpc_sharedmn_5owner_full_lifecycle_e2e` -> **BAŞARILI (`0.22 sn`, `No errors detected`)** |

---

## Bitcointalk (Board 159) Paylaşım Vitrini

Bitcointalk duyuru/tartışma gönderisine doğrudan yapıştırılabilir İngilizce **BBCode** vitrin bloğu [Trustless_Shared_Masternode_Demo.md](Trustless_Shared_Masternode_Demo.md#bitcointalk-showcase-bbcode-ready-to-paste--board-159) bölümünde hazır olarak yer almaktadır.
