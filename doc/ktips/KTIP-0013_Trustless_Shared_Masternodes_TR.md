# KTIP-0013: Taproot, `OP_CTV` (BIP-119), `MuSig2` (BIP-327), BIP-371 PSBT ve KTDIP3 Çoklu Ödeme Konsensüsü ile Güvensiz Paylaşımlı Masternode (Rev 3)

- **KTIP**: 0013
- **Başlık**: Taproot, `OP_CTV` (BIP-119), `MuSig2` (BIP-327), BIP-371 PSBT ve KTDIP3 Çoklu Ödeme Konsensüsü ile Güvensiz Paylaşımlı Masternode (Rev 3)
- **Yazar**: KristaTech Core Developers
- **Durum**: Uygulandı ve Aktif (İlk aktivasyon `v2.4.0.0` / `BASE_NETWORK` / `71011`; güncel temel `v2.6.0.0` / `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`)
- **Tür**: Standart İz (Konsensüs / Script / KTDIP3 / Ödül Defteri / Cüzdan)
- **Oluşturulma**: 2026-11-17
- **Güncelleme**: 2026-12-20
- **Canlı Demo ve Kurulum Rehberi**: [Trustless_Shared_Masternode_Demo_TR.md](../Trustless_Shared_Masternode_Demo_TR.md) ([5 Düğümlü Regtest Betiği](../../contrib/demos/trustless_shared_mn_demo.py))
- **Gereksinimler**: [KTIP-0005](./KTIP-0005_PoBLS_TR.md), [KTIP-0006](./KTIP-0006_Model_D_TR.md), [KTIP-0008](./KTIP-0008_MESCAL_TR.md), [KTIP-0012](./KTIP-0012_Security_BIP324_HeadersSync_PSBT_TR.md), [KTIP-0014](./KTIP-0014_Deterministic_Masternodes_TR.md), [KTIP-0015](./KTIP-0015_Reward_Ledger_TR.md), [KTIP-0016](./KTIP-0016_Role_Separation_Simplification_TR.md)

---

## Özet ve `v2.4.0.0` Mimari Bağlamı

Bu şartname, KristaTech'in **Aşama B Tam Güvensiz Paylaşımlı Masternode** protokolünü tanımlar. En fazla **`5` bağımsız ortağın** (her biri `>= %20,00` / `>= 840 KRISTA` eşdeğeri teminat hissesiyle) **Taproot (`kt1p...`, `OP_1 <32B Q>`)** teminat çıktısı arkasında `4.200 KRISTA` tutarlı bir deterministik KTDIP3 Masternode'u şu garantilerle ortaklaşa fonlayıp işletmesini sağlar:

1. **Sıfır Operatör Emaneti:** Sıcak VPS düğümleri `activemasternode.conf` üzerinden yalnızca `blsPrivKey` ile çalışır; teminat harcama veya ödül yönlendirme yetkisine sahip değildir.
2. **Çoğunluk Emanetine Dayalı Sıfır Ana Para Riski (`OP_CHECKTEMPLATEVERIFY` + `CSV`):** Her Güvensiz Kasa (Trustless Vault), `N - 1` ortağın ortadan kaybolması veya işbirliği yapmaması durumunda dahi her ortağın kendi payını önceden taahhüt edilen `refundScriptPubKey` adresine geri almasını garanti eden zaman kilitli **`OP_CTV` (`OP_NOP4 = 0xb3`, BIP-119)** + **`OP_CHECKSEQUENCEVERIFY` (BIP-68/112)** Tapscript yaprağı ve çoğunlukla operatör rotasyonu sağlayan **kanıtlanabilir biçimde harcanamaz `KTPROTX` yönetim yaprağı** içerir.
3. **Ortaklaşa Key-Path İmza Birleştirme (`BIP-327 MuSig2`):** `--enable-module-musig` ile `0.7.0+` sürümüne yükseltilen `libsecp256k1`, `N-of-N` ortakların `64` baytlık işbirlikçi çıkış ve `64` baytlık `CProRegTx` / `CProUpRegTx` v3 yetkilendirmesi için tek bir Taproot iç anahtarı `P` üretmesini sağlar; buna ek olarak `ProTx` yüklerinde (`MAX_PROTX_PAYLOAD_SCRIPT_SIZE = 2048` bayt) doğrudan Tapscript `OP_CHECKSIGADD` yetkilendirmesi de desteklenir.
4. **Değiştirilemez Çoklu Ödül Dağıtımı ve `rewarddb` Birikimi:** `CProRegTx` v3 kayıt anında en fazla `5` değiştirilemez `vPayees` payını (toplam `10.000` bps) kilitler. Ödüller deterministik `128`-bit tam sayı aritmetiğiyle **KTIP-0015 `rewarddb`** (`CRewardLedgerManager`) defterine işlenir; böylece paylaşımlı MN sayısından bağımsız olarak blok başına `chainstate` UTXO şişmesi oluşmaz.

> [!NOTE]
> **`v2.3.1.0` / `v2.4.0.0` Ekonomi ve `UpgradeIndex` Konsolidasyonu ile Uyum:**
> - **3 Katmanlı Rol Ayrımı ve `45 / 35 / 20` Model D Dağılımı ([KTIP-0016](./KTIP-0016_Role_Separation_Simplification_TR.md)):** Eski `10 KRISTA` `PoW-Lock` katmanı (önceki taslaklardaki `Track 2A`) kaldırılmış (`bad-txns-powlock-deprecated`), ağda sade `0 -> 250 -> 4.200 KRISTA` merdiveni bırakılmıştır (`PoS/PoL`, `5` Coin-Lock `250 KRISTA` + `5` Ücretsiz Giriş `0 KRISTA` ADAM koltuğu ve `4.200 KRISTA` MN'ler). Masternode'lar ADAM komitesinden tamamen ayrılmıştır (`%0` koltuk) ve **`%93` net havuzun `%10` Pasif MN + en fazla `%35` İmzacı Odaklı LLMQ = `%45`** payını (`M < 25` iken `35% * max(1, M) / 25` doğrusal rampa) ve PoS bloklarında `%3` PoS Koordinatör payını alır.
> - **`rewarddb` ile Blok-Başı UTXO Şişmesine Son ([KTIP-0015](./KTIP-0015_Reward_Ledger_TR.md)):** Blok `1` itibarıyla kalıcı olarak aktif olan `rewarddb`, `scriptPubKey` bazlı alacakları `chainstate` dışında biriktirir ve `4,20000000 KRISTA` (Dönem 0) eşiğinde veya `2.880` blok hareketsizlikte blok başına en fazla `16` çıktı ile temiz biçimde öder.
> - **Kalıcı `BASE_NETWORK` Aktivasyonu (`ALWAYS_ACTIVE = 0`, Blok `1+`):** `src/consensus/params.h` içindeki 3 epoch'luk konsolide `Consensus::UpgradeIndex` yapısını (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`) koruyarak, KTIP-0013 Rev 3 ilk olarak `v2.4.0.0` sürümünde (`PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`) Blok `1` itibarıyla **`BASE_NETWORK`** altında devreye girmiştir. Güncel **`v2.6.0.0` (`develop`)** temelinde aktif ağ parametreleri `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012` (`< 71012` eşler `ActiveProtocol()` tarafından reddedilir), `SHMN_OFFER_PROTO_VERSION = 71011` ve `SHMN_JOIN_PROTO_VERSION = 71013` şeklindedir (`shmnjoin`, `shmnocancel`, atomik disk kalıcılığı ve 3 alt sekmeli Qt6 pazar yeri eklenmiştir). Genesis hash (`0x00000d7b4d97465272fa0873f3dd993ff58078430b1a2e944474c5c18565b86a`), `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` aynen korunur.

---

## Gerekçe ve Problem Tanımı

[src/evo/deterministicmns.cpp](../../src/evo/deterministicmns.cpp) ve [src/masternode-payments.cpp](../../src/masternode-payments.cpp) altındaki mevcut **KTDIP3 (`v2`, [KTIP-0014](./KTIP-0014_Deterministic_Masternodes_TR.md))** kuralları iki tekil sahiplik kısıtına dayanır:

1. **Tekil `P2PKH` Teminat ve ECDSA Yetkilendirmesi:** `4.200 KRISTA` teminat UTXO'su `GetScriptForDestination(pubKeyOwner.GetID())` (`P2PKH`) script'iyle birebir eşleşmek zorundadır ve `CProRegTx` / `CProUpRegTx` v2 yalnızca tek bir sıkıştırılmış `CPubKey::VerifyStrictDER` imzasını doğrular.
2. **Tek `scriptPayout` Ödül Adresi:** İsteğe bağlı operatör payı (`nOperatorReward`) ayrıldıktan sonra Pasif MN (`%10`), İmzacı Odaklı LLMQ (`en fazla %35`) ve PoS Koordinatör (`%3`) ödüllerinin `%100`'ü tek bir `scriptPayout` script'ine gider. Ortaklı havuzlar ya teminat anahtarını tutan bir emanetçiye ya da ödülleri elle dağıtacak tek bir ortağa güvenmek zorunda kalır.

Önceki Rev 2, kod tabanında `OP_CHECKTEMPLATEVERIFY` ve `libsecp256k1` `MuSig2` bulunmadığı için **Aşama A** (Konsorsiyum `M-of-N`) ile **Aşama B**'yi (Anonim Tam Güvensiz Havuzlar) ayırmıştı. Tek başına Aşama A temel bir güvenlik ikilemi bırakır:
- **Harcanabilir `M-of-N` (`M < N`):** Kötü niyetli `M` ortak Tapscript'i harcayıp `4.200 KRISTA` ana parayı çalabilir veya `CProUpRegTx` ile ödülleri yönlendirebilir.
- **Covenant Korumasız Saf `N-of-N`:** Tek bir anahtar kaybı veya işbirliğini reddeden bir ortak `4.200 KRISTA` teminatı sonsuza dek kilitleyebilir (rehin riski).

**KTIP-0013 Rev 3**; **`OP_CTV` (BIP-119)**, **`MuSig2` (BIP-327)**, **çift modlu `CProRegTx`/`CProUpRegTx` v3**, **değiştirilemez `vPayees`**, **BIP-371/373 PSBT** ve **KTIP-0015 `rewarddb`** bileşenlerini tek bir bütüncül şartnamede birleştirerek bu ikilemi tamamen çözer.

---

## Teknik Şartname — Bölüm 1: Konsensüs Script Primitifi `OP_CHECKTEMPLATEVERIFY` (BIP-119)

### 1.1 Opcode ve Doğrulama Bayrağı Tanımları

| Bileşen | Hedef Dosya | Kesin Tanım |
|---|---|---|
| **Opcode** | [src/script/script.h](../../src/script/script.h), [src/script/script.cpp](../../src/script/script.cpp) | `OP_NOP4 = 0xb3`, `OP_CHECKTEMPLATEVERIFY = 0xb3` olarak yeniden tanımlanır (`OP_NOP4 = OP_CHECKTEMPLATEVERIFY`, adı `"OP_CHECKTEMPLATEVERIFY"`). |
| **Script Bayrağı** | [src/script/interpreter.h](../../src/script/interpreter.h) | `SCRIPT_VERIFY_CHECKTEMPLATEVERIFY = (1U << 22)` eklenir. |
| **Zorunlu Bayraklar** | [src/script/standard.h](../../src/script/standard.h) | `MANDATORY_SCRIPT_VERIFY_FLAGS` içine `SCRIPT_VERIFY_CHECKTEMPLATEVERIFY` eklenir. |
| **Standart Bayraklar** | [src/policy/policy.h](../../src/policy/policy.h) | `STANDARD_SCRIPT_VERIFY_FLAGS` içine `SCRIPT_VERIFY_CHECKTEMPLATEVERIFY` eklenir. |
| **Blok Doğrulama Bayrakları** | [src/main.cpp](../../src/main.cpp) | `GetBlockScriptFlags()` içinde tüm bloklar (`nHeight >= 1` / `BASE_NETWORK`) için `SCRIPT_VERIFY_CHECKTEMPLATEVERIFY` etkinleştirilir. |
| **Script Hatası** | [src/script/script_error.h](../../src/script/script_error.h), `.cpp` | `SCRIPT_ERR_TEMPLATE_MISMATCH` (`"Template hash mismatch for OP_CHECKTEMPLATEVERIFY"`) eklenir. |

### 1.2 BIP-119 Çalıştırma Kuralları

`OP_CHECKTEMPLATEVERIFY` yürütülürken (`SIGVERSION_TAPSCRIPT` yaprak sürümü `0xc0`, `SIGVERSION_WITNESS_V0` ve `SIGVERSION_BASE` dahil):

1. `!(flags & SCRIPT_VERIFY_CHECKTEMPLATEVERIFY)` ise:
   - `flags & SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS` aktifse `SCRIPT_ERR_DISCOURAGE_UPGRADABLE_NOPS` ile başarısız olur; aksi halde `OP_NOP` gibi davranır.
2. `stack.size() >= 1` şartı aranır; aksi halde `SCRIPT_ERR_INVALID_STACK_OPERATION` döner.
3. Yığının en üstündeki eleman `top = stacktop(-1)` **yığından çıkarılmadan (pop edilmeden)** incelenir:
   - **İleriye dönük yükseltme kancası:** `top.size() != 32` ise yükseltilebilir NOP gibi davranır (`SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS` set edilmişse başarısız olur, aksi halde geçer).
   - **32 bayt şablon zorunluluğu:** `top.size() == 32` ise `uint256 expected = DefaultCheckTemplateVerifyHash(*txTo, nIn)` hesaplanır. `memcmp(top.data(), expected.begin(), 32) != 0` ise `SCRIPT_ERR_TEMPLATE_MISMATCH` hatasıyla başarısız olur.
4. `top` yığında bırakılır (standart script'lerde ardından `OP_DROP` gelir).

### 1.3 `DefaultCheckTemplateVerifyHash(tx, nIn)` Ön-Görüntüsü (Preimage)

BIP-119 ile birebir uyumlu tekil `CSHA256` özeti (çift SHA-256 değil):

1. `int32_t nVersion` (4 bayt little-endian)
2. `uint32_t nLockTime` (4 bayt little-endian)
3. **Koşullu `scriptSigs` özeti** (`32` bayt): Yalnızca `tx.vin` içindeki **herhangi bir** girdinin `!txin.scriptSig.empty()` olması durumunda eklenir — sırayla her girdinin compact-size önekli `scriptSig` verisinin `SHA256` özeti. (Tüm `scriptSig` alanları boş olan saf SegWit/Taproot harcamalarında tamamen atlanır.)
4. `uint32_t vin.size()` (4 bayt little-endian)
5. Tüm `txin.nSequence` değerlerinin (her biri 4 bayt little-endian) `SHA256` özeti (`32` bayt)
6. `uint32_t vout.size()` (4 bayt little-endian)
7. `tx.vout` içindeki tüm serileştirilmiş `CTxOut` çıktılarının `SHA256` özeti (`32` bayt)
8. `uint32_t nIn` (değerlendirilen girdi indeksi, 4 bayt little-endian)

> [!TIP]
> **Ekosistem Sinerjisi (`KTIP-0008` MESCAL):** `OP_CHECKTEMPLATEVERIFY` `BASE_NETWORK` altında küresel olarak etkinleştiğinden, `KTIP-0008` MESCAL Taproot sözleşmeleri (`MescalCompileTarget::TAPSCRIPT` ve `LEGACY`) içinde de durumsuz covenant kasaları, toplu çıkışlar ve çok aşamalı emanet akışları oluşturulabilir.

---

## Teknik Şartname — Bölüm 2: Kriptografik Bağımlılık Güncellemesi (`libsecp256k1` `0.7.0+` ve BIP-327 `MuSig2`)

1. **Gömülü `src/secp256k1` Güncellemesi:** `src/secp256k1` kütüphanesi `0.4.0` sürümünden bağımsız denetimli **`0.7.0+`** sürümüne yükseltilir ve `configure.ac` / `Makefile.am` mevcut `ecdh`, `ellswift`, `extrakeys`, `recovery`, `schnorrsig` modüllerine ek olarak **`--enable-module-musig`** ile derlenir. `libsecp256k1` dışında özel eğri veya nonce aritmetiği yazılmaz.
2. **C++ Sarmalayıcı (`src/crypto/musig2.h/.cpp`):** `secp256k1_musig_*` API'leri bellek-güvenli bir C++ arayüzü ile sunulur:
   - `musig2::KeyAgg(...)`: `33` baytlık sıkıştırılmış ortak anahtarları sözlük sırasıyla (`KeySort`) sıralar, `secp256k1_musig_pubkey_agg` çalıştırır ve `32` baytlık x-only birleşik anahtar `P` ile opak `secp256k1_musig_keyagg_cache` döndürür.
   - `musig2::ApplyTapTweak(...)`: `secp256k1_musig_pubkey_xonly_tweak_add` ile iç anahtarı `P` Tapscript Merkle kökü `m` ile bükerek nihai çıktı anahtarı `Q`'yu üretir.
   - `musig2::NonceGen(...)`: İşletim sistemi CSPRNG entropisi (`GetStrongRandBytes`), `session_id32`, katılımcı `pubkey`, `agg_pk` ve isteğe bağlı `msg32`/`extra_input32` ile `(secnonce, pubnonce)` üretir.
   - `musig2::NonceAgg(...)`, `musig2::SessionInit(...)`, `musig2::PartialSign(...)`, `musig2::PartialSigVerify(...)`, `musig2::PartialSigAgg(...)`.
3. **Nonce Güvenlik Değişmezi (Kritik):**
   - `secnonce` **ASLA** diske yazılmaz, oturumlar arasında yeniden kullanılmaz veya bellek dışına kopyalanmaz.
   - `musig2::PartialSign(...)` çağrısı `secp256k1_musig_partial_sign` sonrasında çağıran belleğini `memory_cleanse()` ile derhal sıfırlar; aynı `secnonce` ile ikinci kez kısmi imza atılması imkânsız hale getirilir (`secnonce` tekrarı özel anahtarı açığa çıkarır).
4. **Konsensüsten Tam Ayrım:** `MuSig2` yalnızca cüzdan/RPC/PSBT imza oturumlarında off-chain çalışır. Zincir üstü konsensüs (`VerifySchnorr` ve `CheckProTx`), yalnızca `Q` altında doğrulanabilir standart `64` baytlık BIP-340 Schnorr imzası görür.

---

## Teknik Şartname — Bölüm 3: Standart Paylaşımlı Masternode Taproot Kasa Topolojisi

Paylaşımlı Masternode, `4.200 KRISTA` (`CMasternode::GetMasternodeNodeCollateral(nHeight)`) teminatını bir `WitnessV1Taproot` (`OP_1 <32B Q>`) çıktısına kilitler (`1 <= N <= 5`, her ortak `nShareBps >= 2.000`, toplam `10.000` bps). Ortaklar `32` baytlık x-only anahtarlarına göre deterministik biçimde sıralanır (`pk_1 < pk_2 < ... < pk_N`; yinelenen anahtar yasaktır).

### 3.1 Kasa Moduna Göre Taproot Yapısı

| Bileşen | Mod A: Güvensiz Aşama B Kasası *(Varsayılan / Önerilen)* | Mod B: Konsorsiyum `M-of-N` Kasası *(İsteğe Bağlı)* |
|---|---|---|
| **İç Anahtar `P`** | `MuSig2_KeyAgg(sıralı pk_1..pk_N)` (işbirlikçi `N-of-N` anlık çıkış ve `64B` `ProTx` yetkisi) | BIP-341 NUMS noktası `H` (`0x50929b74c1a04954b78b4b6035e97a5e078a5a0f28ec96d547bfee9ace803ac0` — harcanamaz key-path) |
| **Yaprak 0 (`0xc0`)** | **Tek Taraflı `OP_CTV` + `CSV` İade Covenant'ı** (`csvLock` sonrası `1-of-N` ile tetiklenir, çıktılar orantılı iadeye kilitlidir) | **Tek Taraflı `OP_CTV` + `CSV` İade Covenant'ı** *(önerilir)* veya yok |
| **Yaprak 1 (`0xc0`)** | **Harcanamaz `KTPROTX` Yönetim Yaprağı** (`M-of-N`, `M <= N`; `ProUpReg` için geçerli, `ProReg` için `M == N` zorunlu; zincir üstünde **harcanamaz**) | **Harcanabilir `OP_CHECKSIGADD` Yaprağı** (`M-of-N`; hem `ProTx` yönetimi hem doğrudan UTXO harcaması için geçerli) |
| **Emanet Garantisi** | **Sıfır Ana Para Emaneti:** `M < N` çoğunluk `4.200 KRISTA` teminatı asla çalamaz; tek bir ortak `csvLock` sonrası payını çıkarabilir. | **Güvenilen Çoğunluk:** `M-of-N` ortak harcama yetkisine sahiptir; cüzdan arayüzleri bunu açıkça Konsorsiyum Havuzu olarak etiketlemelidir. |

### 3.2 Yaprak 0 (`0xc0`): Tek Taraflı Güvensiz `OP_CTV` + `CSV` İade Covenant'ı

```text
<csvLock> OP_CHECKSEQUENCEVERIFY OP_DROP
<H_ctv_refund> OP_CHECKTEMPLATEVERIFY OP_DROP
<pk_1> OP_CHECKSIG [<pk_2> OP_CHECKSIGADD ... <pk_N> OP_CHECKSIGADD] OP_1 OP_GREATERTHANOREQUAL
```
*(`N = 1` için `<csvLock> OP_CHECKSEQUENCEVERIFY OP_DROP <H_ctv_refund> OP_CHECKTEMPLATEVERIFY OP_DROP <pk_1> OP_CHECKSIG` biçiminde sadeleşir.)*

#### BIP-68 30 Saniyelik Blok Süresi Kodlaması (Kritik Doğruluk)
KristaTech `nTargetSpacing = 30` saniye (`2.880` blok/gün) ile çalışır; BIP-68'in 16 bit blok sayacı (`0..65.535` blok) en fazla `~22,75` günü kapsar. Bu nedenle kasa oluşturucular iki BIP-68 uyumlu kodlama destekler:

| Kilit Modu | BIP-68 `nSequence` Değeri | KristaTech Süresi (`30sn` blok) | Not |
|---|---|---|---|
| **Blok Bazlı (Varsayılan 15 gün)** | `43.200` (`0x0000A8C0`) | **`43.200` blok = `15,00` gün** | Önerilen varsayılan; bit `22` `0`'dır (blok yüksekliği birimi). |
| **Blok Bazlı (21 gün)** | `60.480` (`0x0000EC40`) | **`60.480` blok = `21,00` gün** | 16 bit blok üst sınırına (`65.535`) yakın güvenli değer. |
| **Süre Bazlı (30 gün)** | **`0x004013C7`** (`(1 << 22) \| 5063`) | **`5.063 × 512sn = 2.592.256sn ≈ 30,00` gün** | BIP-68 zaman bayrağı (`0x00400000`) kullanır; Median-Time-Past (`MTP`) ile denetlenir. |

#### Deterministik İade İşlem Şablonu ve CPFP Ücret Tasarımı
`H_ctv_refund`, şu işlem üzerinde `DefaultCheckTemplateVerifyHash(refundTx, 0)` ile hesaplanır:
- `nVersion = 2` (BIP-68 `CSV` için zorunlu), `nLockTime = 0`
- `vin.size() = 1`, `nIn = 0`, `vin[0].nSequence = csvLock` (tüm `scriptSig` alanları boş)
- `vout.size() = N`, `vPayees` sırasıyla (`i = 0..N-1`) net ana para $P_{\text{net}} = 4{,}200 \times \text{COIN} - \text{refundFeeSat}$ üzerinden (`DEFAULT_CTV_REFUND_FEE = 100.000` sat = `0,001 KRISTA`, en fazla `10.000.000` sat = `0,1 KRISTA`):

$$A_i = \left\lfloor \frac{\text{unsigned \_\_int128}(P_{\text{net}}) \times \text{nShareBps}_i}{10{,}000} \right\rfloor, \qquad A_0 \mathrel{+}= P_{\text{net}} - \sum_{i=0}^{N-1} A_i$$

- Her çıktı `vout[i]` `(A_i, refundScriptPubKey_i)` olarak düzenlenir (`A_i >= 839,999 KRISTA`).
- **Sıfır Anchor / Ücret-Kilitleme (Pinning) Riski:** Her iade çıktısı ortağın kendi harcanabilir anahtarına giden `>= 839,999 KRISTA` tutarında olduğundan, ağ ücretleri artsa bile **herhangi bir ortak** kendi `840+ KRISTA` çıktısını harcayan bir **CPFP** çocuk işlemiyle onayı tek taraflı hızlandırabilir; ephemeral anchor veya fee-pinning riski sıfırdır.
- **Neden Sonda `OP_1 OP_GREATERTHANOREQUAL` Var?** İmza kontrolü olmasaydı, dışarıdan üçüncü bir kişi `csvLock` dolar dolmaz işlem ücreti ödeyerek aktif bir Masternode'u zorla bozabilirdi (`PoSe`/uptime saldırısı). En az `1-of-N` Schnorr imzası zorunluluğu, **tek taraflı çıkış hakkını %100 korurken** tetikleme yetkisini yalnızca ortaklara sınırlar.

### 3.3 Yaprak 1 (`0xc0`): Harcanamaz `KTPROTX` Operasyonel Yönetim Yaprağı

```text
OP_FALSE OP_IF
    <0x4b 0x54 0x50 0x52 0x4f 0x54 0x58>   // 7 baytlık "KTPROTX" etiketi
    <M>                                    // CScriptNum eşiği (1 <= M <= N)
    <pk_1> <pk_2> ... <pk_N>               // N adet farklı 32 baytlık x-only ortak anahtarı (1 <= N <= 5)
OP_ENDIF
OP_FALSE
```

- **UTXO Harcamasında Kanıtlanabilir Biçimde Harcanamaz:** `ExecuteWitnessScript` bu yaprağı çalıştırdığında `OP_FALSE OP_IF ... OP_ENDIF` bloğunu atlar ve yığına `OP_FALSE` (`0x00`) bırakır; bu da `4.200 KRISTA` UTXO'sunun Yaprak 1 üzerinden harcanmasını **koşulsuz olarak reddeder** (`SCRIPT_ERR_EVAL_FALSE`).
- **Soft-Fork Yükseltme Kancası Tetiklemez:** Standart `0xc0` yaprak sürümü kullanır; `OP_SUCCESSx` veya bilinmeyen pubkey türü içermez.
- **Sıkı Kayıt vs. Rotasyon Ayrımı:**
  - **`CProRegTx` v3** içinde kullanıldığında konsensüs **`M == N`** şartı arar (ilk `vPayees`, operatör BLS ve oy anahtarında `%100` oybirliği — `MuSig2` etkileşimi olmadan dahi).
  - **`CProUpRegTx` v3** içinde kullanıldığında **`1 <= M <= N`** yeterlidir (ör. `N - M` ortak çevrimdışıyken `3-of-5` çoğunlukla operatör rotasyonu, ana para veya `vPayees` riski olmadan).

### 3.4 İsteğe Bağlı Konsorsiyum Yaprağı (`0xc0`): Harcanabilir `OP_CHECKSIGADD` Yaprağı

Doğrudan `M-of-N` harcama yetkisi isteyen bilindik ortaklı DAO/konsorsiyum havuzları için (NUMS iç anahtarı `P = H` ile) standart BIP-342 Tapscript yaprağı da `ProTx` doğrulayıcısı tarafından tanınır:

```text
<pk_1> OP_CHECKSIG [<pk_2> OP_CHECKSIGADD ... <pk_N> OP_CHECKSIGADD] <M> (OP_NUMEQUAL | OP_GREATERTHANOREQUAL)
```
*(`N = 1`, `M = 1` için `<pk_1> OP_CHECKSIG`.)*
Hem UTXO harcamasında hem `CProRegTx`/`CProUpRegTx` v3 yetkilendirmesinde (`1 <= M <= N <= 5`, farklı geçerli 32 baytlık x-only anahtarlar) geçerlidir. Yaprak 0'ın `<csvLock> OP_CHECKSEQUENCEVERIFY` öneki `ProTx` şablon ayrıştırıcısı tarafından reddedildiğinden, Yaprak 0 hiçbir zaman `ProTx` yetkilendirmek için kötüye kullanılamaz.

---

## Teknik Şartname — Bölüm 4: KTDIP3 `CProRegTx` v3 ve `CProUpRegTx` v3 Tel Formatı ve Konsensüs Kuralları

### 4.1 Konsensüs Sabitleri (`src/evo/deterministicmns.h`)

| Sabit | Değer | Amaç |
|---|---|---|
| `MAX_SHARED_MN_PAYEES` | `5` | `vPayees` içindeki azami ortak ödül çıktı sayısı. |
| `MIN_SHARED_MN_SHARE_BPS` | `2000` (`%20,00`) | Ortak başına asgari pay (`>= 840 KRISTA` eşdeğeri). |
| `SHARED_MN_TOTAL_BPS` | `10000` (`%100,00`) | `vPayees[i].nShareBps` toplamının tam eşit olması gereken değer. |
| `MAX_PROTX_PAYLOAD_SCRIPT_SIZE` | `2048` bayt | `IsProTxPayloadScript` içinde `640` bayttan yükseltildi (`vPayees` + control block + en fazla `5` Schnorr imzası için). |
| `MAX_PROTX_TAPSCRIPT_SIZE` | `520` bayt | KristaTech Taproot yaprak script sınırıyla (`compilemescaltotaproot`) uyumludur. |
| `MAX_PROTX_CONTROL_BLOCK_DEPTH` | `16` (azami `545` bayt) | `CProTxTapscriptAuth::controlBlock` Merkle kanıt derinliğini sınırlar (`33 + 32 * depth`). |
| `DEFAULT_CTV_REFUND_FEE` | `100.000` sat (`0,001 KRISTA`) | Ön-taahhütlü CTV iade şablonunda `4.200 KRISTA` tutarından düşülen varsayılan ücret. |

### 4.2 Kanonik `pubKeyOwner` Taproot Köprüsü (LLMQ / ADAM / PoS ile Sıfır Kırılma)

[src/evo/deterministicmns.h](../../src/evo/deterministicmns.h), [src/llmq.h](../../src/llmq.h), [src/adam/adam_puzzle.cpp](../../src/adam/adam_puzzle.cpp) ve [src/masternode-payments.cpp](../../src/masternode-payments.cpp) modüllerinin tamamı aktif Masternode'ları `33` baytlık sıkıştırılmış `CPubKey pubKeyOwner` ile indeksler (`mapOwnerToProTx`, `GetMNByOwner`, `CQuorumMember::pubKeyMasternode`, `GetModelDPassiveMasternodePayee` ve `VerifyAdamOrDip3Signature`).

KTIP-0013 bu mimariyi `llmq::CQuorumMember` veya `SelectAdamNodes` yapılarını değiştirmeden korur:

- **Teminat UTXO'su `P2PKH` (`KT...`) ise:**
  - `pubKeyOwner`, `33` baytlık sıkıştırılmış `CPubKey` (`IsCompressed() && IsFullyValid()`) olmalıdır.
  - `coin.out.scriptPubKey == GetScriptForDestination(pubKeyOwner.GetID())`.
- **Teminat UTXO'su `WitnessV1Taproot` (`OP_1 <Q_32B>`) ise:**
  - `CXOnlyPubKey Q(coin.out.scriptPubKey.begin() + 2, 32)` `Q.IsFullyValid()` sağlamalıdır.
  - `CProRegTx::pubKeyOwner`, **`0x02 || Q_32B` kanonik çift-Y sıkıştırılmış biçimine** birebir eşit olmalıdır (`pubKeyOwner.IsCompressed() && pubKeyOwner.IsFullyValid() && pubKeyOwner[0] == 0x02 && std::memcmp(pubKeyOwner.begin() + 1, Q.begin(), 32) == 0`).
  - Taproot çıktı anahtarları `Q` teminat başına tekil olduğundan (`HasCollateral` + `HasOwner` 1:1 kalır), `GetMNByOwner(pubKeyOwner)` Taproot Masternode'larını Pasif MN seçiminde, LLMQ quorum kurulumunda, `"KTLQ"` doğrulamasında ve PoS Koordinatör ödemelerinde eksiksiz çözer.

### 4.3 Tel Yapıları ve Serileştirme (`CProRegTx` v3 & `CProUpRegTx` v3)

```cpp
enum ProTxAuthMode : uint8_t {
    PROTX_AUTH_ECDSA_P2PKH     = 0, // Eski/v2/v3 P2PKH teminat: vchSig = katı DER ECDSA
    PROTX_AUTH_TAPROOT_KEYPATH = 1, // Taproot key-path (tek veya MuSig2 Q): vchSig = 64B BIP340 Schnorr
    PROTX_AUTH_TAPROOT_SCRIPT  = 2, // Taproot script-path (KTPROTX veya OP_CHECKSIGADD): tapscriptAuth
};

struct CMasternodePayeeShare {
    CScript scriptPubKey; // Kanonik harcanabilir P2PKH, P2SH, P2WPKH, P2WSH veya WitnessV1Taproot
    uint16_t nShareBps{0}; // 2000..10000; toplam == 10000

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(*(CScriptBase*)(&scriptPubKey));
        READWRITE(nShareBps);
    }
};

struct CProTxTapscriptAuth {
    std::vector<unsigned char> leafScript;               // Ham BIP-342 yaprak script'i (sürüm 0xc0)
    std::vector<unsigned char> controlBlock;             // 33 + 32*d bayt (d <= 16)
    std::vector<std::vector<unsigned char>> vchSigs;     // Konumsal N girdi: 64B Schnorr veya boş

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(leafScript);
        READWRITE(controlBlock);
        READWRITE(vchSigs);
    }
};
```

#### `CProRegTx` (`nVersion == 2` Korunur, `nVersion == 3` Eklenir)
`nVersion == 3` için `scriptPayout` tel üzerinde **serileştirilmez** (yerini `vPayees` alır):

```cpp
class CProRegTx {
public:
    // Mevcut v1/v2 alanları:
    uint16_t nVersion{1}; // Yapımda tek sahipli için v2 / paylaşımlı için v3 atanır
    COutPoint collateralOutpoint;
    CService addr;
    CPubKey pubKeyOwner;
    CBLSPubKey blsPubKeyOperator;
    CBLSSignature blsPoP;
    CKeyID keyIDVoting;
    uint16_t nOperatorReward{0};
    CScript scriptPayout; // yalnızca v1/v2; v3 için bellek içinde vPayees[0].scriptPubKey ile doldurulur
    uint256 inputsHash;
    std::vector<unsigned char> vchSig; // ECDSA DER (v2 / v3-auth0) veya 64B Schnorr (v3-auth1)

    // v3 Paylaşımlı Masternode alanları:
    uint8_t nAuthMode{PROTX_AUTH_ECDSA_P2PKH};
    std::vector<CMasternodePayeeShare> vPayees;
    CProTxTapscriptAuth tapscriptAuth;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(nVersion);
        READWRITE(collateralOutpoint);
        READWRITE(addr);
        READWRITE(pubKeyOwner);
        READWRITE(blsPubKeyOperator);
        if (nVersion >= 2) {
            READWRITE(blsPoP);
        }
        READWRITE(keyIDVoting);
        READWRITE(nOperatorReward);
        if (nVersion >= 3) {
            READWRITE(vPayees);
            READWRITE(inputsHash);
            READWRITE(nAuthMode);
            if (nAuthMode == PROTX_AUTH_TAPROOT_SCRIPT) {
                READWRITE(tapscriptAuth);
            } else {
                READWRITE(vchSig);
            }
        } else {
            READWRITE(*(CScriptBase*)(&scriptPayout));
            READWRITE(inputsHash);
            READWRITE(vchSig);
        }
    }
};
```

- **`CProRegTx::GetSignHash()`:**
  - `nVersion <= 2`: değişmez (`nVersion, collateralOutpoint, addr, pubKeyOwner, blsPubKeyOperator, [blsPoP], keyIDVoting, nOperatorReward, scriptPayout, inputsHash`).
  - `nVersion == 3`: `(nVersion, collateralOutpoint, addr, pubKeyOwner, blsPubKeyOperator, blsPoP, keyIDVoting, nOperatorReward, vPayees, inputsHash)` üzerinde `CHashWriter(SER_GETHASH, 0)` *(tüm ortak ödül script ve hisselerini bağlar, imza tanıklarını dışarıda tutar)*.

#### `CProUpRegTx` (`nVersion == 2` Korunur, `nVersion == 3` Eklenir — Değiştirilemez `vPayees`)
`nVersion == 3` için **`vPayees` ve `scriptPayout` kesinlikle bulunmaz**; böylece ödül dağılımı teminat UTXO'sunun ömrü boyunca **değiştirilemez** kalır:

```cpp
class CProUpRegTx {
public:
    uint16_t nVersion{1}; // Yapımda tek sahipli için v2 / paylaşımlı için v3 atanır
    uint256 proTxHash;
    CBLSPubKey blsPubKeyOperator;
    CBLSSignature blsPoP;
    CKeyID keyIDVoting;
    CScript scriptPayout; // yalnızca v1/v2
    uint256 inputsHash;
    std::vector<unsigned char> vchSig;

    // v3 Paylaşımlı Masternode alanları:
    uint8_t nAuthMode{PROTX_AUTH_ECDSA_P2PKH};
    CProTxTapscriptAuth tapscriptAuth;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(nVersion);
        READWRITE(proTxHash);
        READWRITE(blsPubKeyOperator);
        if (nVersion >= 2) {
            READWRITE(blsPoP);
        }
        READWRITE(keyIDVoting);
        if (nVersion >= 3) {
            READWRITE(inputsHash);
            READWRITE(nAuthMode);
            if (nAuthMode == PROTX_AUTH_TAPROOT_SCRIPT) {
                READWRITE(tapscriptAuth);
            } else {
                READWRITE(vchSig);
            }
        } else {
            READWRITE(*(CScriptBase*)(&scriptPayout));
            READWRITE(inputsHash);
            READWRITE(vchSig);
        }
    }
};
```

- **`CProUpRegTx::GetSignHash()`:**
  - `nVersion <= 2`: değişmez.
  - `nVersion == 3`: `(nVersion, proTxHash, blsPubKeyOperator, blsPoP, keyIDVoting, inputsHash)` üzerinde `CHashWriter(SER_GETHASH, 0)`.

> [!IMPORTANT]
> **`vPayees` Değiştirilemezliği ve Sürüm Düşürme Koruması:**
> 1. Zincir üstü durumunda `fTaprootCollateral == true` veya `!vPayees.empty()` olan bir Masternode'u hedefleyen `nVersion == 2` `CProUpRegTx`, **`bad-proupreg-version`** ile reddedilmek ZORUNDADIR (eski `scriptPayout` yoluyla `vPayees` ezme saldırısı kapatılır).
> 2. Tersine, eski tek sahipli `v2` bir MN'yi (`!fTaprootCollateral && vPayees.empty()`) hedefleyen `nVersion == 3` `CProUpRegTx` de **`bad-proupreg-version`** ile reddedilir (`v2` MN'ler `scriptPayout` güncellemeleri için `CProUpRegTx` `nVersion == 2` kullanmaya devam eder).
> 3. `CProUpRegTx` v3, `scriptOperatorPayout` alanını sıfırlamaya (`M-5` sertleştirmesi) ve `blsPubKeyOperator` değiştiğinde `nProUpRegCooldownBlocks` bekleme süresini uygulamaya devam eder.

### 4.4 `vPayees` Konsensüs Doğrulama Kuralları (`CProRegTx` `nVersion == 3`)

1. **Sayı Sınırı:** `1 <= ptxOut.vPayees.size() <= MAX_SHARED_MN_PAYEES (5)` (`bad-protx-payees-count`).
2. **Minimum Pay ve Tam Toplam:** Her girdi `entry.nShareBps >= MIN_SHARED_MN_SHARE_BPS (2000)` sağlamalı (`bad-protx-payee-share`) ve $\sum \text{nShareBps} == 10{,}000$ olmalıdır (`bad-protx-payee-sum`).
3. **Tekil Script'ler:** `vPayees` içinde yinelenen `scriptPubKey` yasaktır (`bad-protx-dup-payee`).
4. **Kanonik Harcanabilir Script'ler (`IsCanonicalSharedPayoutScript`):**
   - `Solver(script, type, vSolutions)` başarılı olmalı ve `type` yalnızca `{TX_PUBKEYHASH, TX_SCRIPTHASH, TX_WITNESS_V0_KEYHASH, TX_WITNESS_V0_SCRIPTHASH, TX_WITNESS_V1_TAPROOT}` kümesinden olmalıdır (`bad-protx-payee-script`).
   - `TX_WITNESS_UNKNOWN`, `TX_NONSTANDARD`, `TX_NULL_DATA`, `TX_PUBKEY`, `TX_MULTISIG`, `TX_MESCAL_CONTRACT` ve `IsUnspendable()` reddedilir.
   - `ExtractDestination(script, dest) && script == GetScriptForDestination(dest)` kanonikliği doğrulanır ve `Params().GetConsensus().mBurnAddresses` içindeki adresler reddedilir.
   - Ortakların doğrudan **`kt1p...` Taproot / MESCAL Taproot sözleşmelerine**, P2WPKH/P2WSH (`kt1q...`), P2SH (`7...`) veya P2PKH (`KT...`) adreslerine ödül almasına izin verir.

### 4.5 Çift Modlu Teminat Yetkilendirmesi ve Etiketli Özetler (Tagged Hashes)

Hem `CProRegTx` v3 hem `CProUpRegTx` v3 için (`CProRegTx`'te `coin.out.scriptPubKey`, `CProUpRegTx`'te kayıtlı `pmn->state.fTaprootCollateral` + `pmn->state.pubKeyOwner` esas alınır):

| `nAuthMode` | İzin Verilen Teminat | Doğrulama Adımları |
|---|---|---|
| `0` (`PROTX_AUTH_ECDSA_P2PKH`) | `!fTaprootCollateral` (yalnızca `P2PKH`) | `pubKeyOwner.VerifyStrictDER(ptx.GetSignHash(), ptx.vchSig)` (`bad-protx-sig` / `bad-proupreg-sig`). `fTaprootCollateral` durumunda `bad-protx-auth-mode` ile reddedilir. |
| `1` (`PROTX_AUTH_TAPROOT_KEYPATH`) | `fTaprootCollateral` (yalnızca `WitnessV1Taproot`) | `vchSig.size() == 64` zorunludur. `msgHash = TaggedHash("KTProTxKeyPath", ptx.GetSignHash())` hesaplanır ve `CXOnlyPubKey(pubKeyOwner.begin() + 1, 32).VerifySchnorr(msgHash, ptx.vchSig)` doğrulanır. |
| `2` (`PROTX_AUTH_TAPROOT_SCRIPT`) | `fTaprootCollateral` (yalnızca `WitnessV1Taproot`) | 1. `leafScript.size() in [1, 520]`, `controlBlock.size() in [33, 545]` ve `(controlBlock.size() - 33) % 32 == 0`, `(controlBlock[0] & 0xfe) == 0xc0` doğrulanır.<br>2. `leaf_hash = ComputeTapLeafHash(0xc0, leafScript)`, `merkle_root = DeriveTaprootMerkleRoot(controlBlock, leaf_hash)` hesaplanır ve `Q.CheckTapTweak(CXOnlyPubKey(&controlBlock[1], 32), merkle_root, (controlBlock[0] & 1) != 0)` doğrulanır (`bad-protx-tapscript-tweak`).<br>3. `leafScript` **kesinlikle tek bir** kanonik şablonla eşleştirilir (`bad-protx-tapscript-template`):<br>   - **Şablon A (`KTPROTX`):** `OP_FALSE OP_IF <"KTPROTX"> <M> <pk_1..pk_N> OP_ENDIF OP_FALSE` (`1 <= N <= 5`, farklı geçerli 32B `CXOnlyPubKey`, **`CProRegTx` için `M == N`** veya `CProUpRegTx` için `1 <= M <= N`).<br>   - **Şablon B (Konsorsiyum `OP_CHECKSIGADD`):** `<pk_1> OP_CHECKSIG [<pk_2> OP_CHECKSIGADD ... <pk_N> OP_CHECKSIGADD] <M> (OP_NUMEQUAL \| OP_GREATERTHANOREQUAL)` (`1 <= N <= 5`, farklı geçerli 32B `CXOnlyPubKey`, `1 <= M <= N`; `M=1, N=1` için `<pk_1> OP_CHECKSIG`). `OP_CHECKSEQUENCEVERIFY` veya `OP_CHECKLOCKTIMEVERIFY` ile başlayan tüm yapraklar reddedilir.<br>4. `msgHash = TaggedHash("KTProTxTapscript", leaf_hash \|\| ptx.GetSignHash())` hesaplanır.<br>5. `vchSigs.size() == N` zorunludur. Her `i in 0..N-1` için: `vchSigs[i]` boş değilse `vchSigs[i].size() == 64` ve `pk_i.VerifySchnorr(msgHash, vchSigs[i])` doğrulanır (**katı NULLFAIL**: boş olmayan geçersiz imza anında `bad-protx-tapscript-sig` ile reddedilir) ve `validSigs` artırılır.<br>6. `OP_NUMEQUAL` şablonunda `validSigs == M`, diğerlerinde `validSigs >= M` şartı aranır. |

- **Etki Alanı Ayrımı (`TaggedHash`):** BIP-340 etiketli özet biçiminde `SHA256(SHA256(tag) || SHA256(tag) || veri)`:
  - `"KTProTxKeyPath"`: `GetSignHash()` (`32` bayt).
  - `"KTProTxTapscript"`: `leaf_hash (32B) || GetSignHash() (32B)` (`64` bayt).
  Her Tapscript ProTx yetkisini tam Tapleaf özetine bağlayarak yapraklar arası, protokoller arası ve UTXO harcama imzası tekrar saldırılarını engeller.

### 4.6 Konsensüs Reddetme Kodları Özeti (`CheckProRegTx` / `CheckProUpRegTx`)

| Red Kodu | Tetikleyici Koşul |
|---|---|
| `bad-protx-version` | `nVersion` `{2, 3}` dışında |
| `bad-protx-collateral-type` | `coin.out.scriptPubKey` `P2PKH` veya `WitnessV1Taproot` değil (`v3`), ya da `v2` kayıtta `P2PKH` dışı çıktı |
| `bad-protx-owner-key` | Taproot teminatta `pubKeyOwner` değeri `0x02 \|\| Q_32B` değil veya `!IsFullyValid()` |
| `bad-protx-payees-count` | `vPayees.empty()` veya `vPayees.size() > 5` |
| `bad-protx-payee-share` | Herhangi bir `nShareBps < 2000` veya `> 10000` |
| `bad-protx-payee-sum` | `nShareBps` toplamı `!= 10000` |
| `bad-protx-payee-script` | `vPayees` içinde kanonik olmayan, harcanamaz, bilinmeyen witness veya yanık adresi script'i |
| `bad-protx-dup-payee` | `vPayees` içinde yinelenen `scriptPubKey` |
| `bad-protx-auth-mode` | Bilinmeyen `nAuthMode` veya `nAuthMode` ile teminat türü uyumsuzluğu |
| `bad-protx-sig` | `ProRegTx` üzerinde geçersiz key-path Schnorr (`64B`) veya ECDSA imzası |
| `bad-protx-tapscript-tweak` | Hatalı control block, `leaf_version != 0xc0` veya `CheckTapTweak` hatası |
| `bad-protx-tapscript-template` | `leafScript` kanonik `KTPROTX` (`ProReg` üzerinde `M==N`) veya `OP_CHECKSIGADD` şablonuna uymuyor |
| `bad-protx-tapscript-sig` | `vchSigs.size() != N`, boş olmayan geçersiz imza (NULLFAIL) veya geçerli imza sayısı `< M` |
| `bad-proupreg-version` | Paylaşımlı/v3 MN üzerinde `v2` `ProUpRegTx` veya v2 tek sahipli MN üzerinde `v3` `ProUpRegTx` |
| `bad-proupreg-sig` | `CProUpRegTx` üzerinde geçersiz imza veya Tapscript yetkilendirmesi |

### 4.7 Sıcak Operatör İzolasyonu Korunur (KTIP-0014 Kural 8)

Sıcak Masternode sunucuları yalnızca operatör `blsPrivKey` anahtarını tutan **`activemasternode.conf`** (`Single-IP Multi-MN`) ile çalışmaya devam eder (`kristatech.conf` içine asla `masternodeprivkey=` yazılmaz). VPS operatörü LLMQ imzaları, PoBLS koordinasyonu, `ProUpServTx` ve `ProUpRevTx` işlemlerini yürütür; ancak `4.200 KRISTA` Taproot UTXO'su üzerinde **hiçbir harcama yetkisi** ve `vPayees` üzerinde **hiçbir değiştirme yetkisi** yoktur.

---

## Teknik Şartname — Bölüm 5: `evodb` Kalıcılık Şeması (`CDeterministicMNState`, Anlık Görüntüler ve Fark Kayıtları)

Mevcut `evodb` anlık görüntü (`'L'`) ve fark (`'D'`) serileştirme deseniyle ([src/evo/deterministicmns.h](../../src/evo/deterministicmns.h), [src/evo/deterministicmns.cpp](../../src/evo/deterministicmns.cpp)) %100 disk uyumluluğunu korumak için:

1. **Bellek İçi `CDeterministicMNState` Eklemeleri:**
   ```cpp
   bool fTaprootCollateral{false};
   std::vector<CMasternodePayeeShare> vPayees; // v1/v2 için boş; v3 için 1..5 girdi
   ```
   `ApplySpecialTxToList` içinde `CProRegTx` v3 uygulanırken:
   - `mn.state.fTaprootCollateral = (ptx.nAuthMode != PROTX_AUTH_ECDSA_P2PKH)`.
   - `mn.state.vPayees = ptx.vPayees`.
   - `mn.state.scriptPayout = ptx.vPayees[0].scriptPubKey` (eski arayüz/RPC boş-olmayan varsayımlarını korumak için).
   - `CProUpRegTx` v3, `blsPubKeyOperator`, `nOperatorKeyHeight`, `keyIDVoting`, `nRevocationReason` alanlarını günceller ve `scriptOperatorPayout` alanını temizlerken `vPayees`, `fTaprootCollateral` ve `scriptPayout` alanlarına **kesinlikle dokunmaz**.

2. **Tel/Disk Yan Haritası `mapSharedMeta` (Mevcut `mapOpKeyHeights` Deseniyle Uyumlu):**
   ```cpp
   struct CDeterministicMNSharedMeta {
       uint8_t nCollateralType{0}; // 0 = P2PKH, 1 = WitnessV1Taproot
       std::vector<CMasternodePayeeShare> vPayees;

       ADD_SERIALIZE_METHODS;
       template <typename Stream, typename Operation>
       inline void SerializationOp(Stream& s, Operation ser_action) {
           READWRITE(nCollateralType);
           READWRITE(vPayees);
       }
   };
   ```
   - Hem `CDeterministicMNList` (`'L'`) hem `CDeterministicMNListDiff` (`'D'`) serileştirmesinde `mapOpKeyHeights` alanının hemen arkasına isteğe bağlı kuyruk alanı olarak `std::map<uint256, CDeterministicMNSharedMeta> mapSharedMeta` eklenir.
   - `mapSharedMeta` içermeyen eski listeler/farklar okuma sırasında EOF yakalayıp sorunsuzca `fTaprootCollateral = false` ve `vPayees.clear()` varsayılanlarına düşer.
   - `MNStatesEqual()`, `BuildListDiff()` ve `ApplyDiffToList()` güncellenerek `fTaprootCollateral || !vPayees.empty()` durumuna sahip her MN'nin fark kayıtlarında, anlık görüntülerde ve `UndoBlock` reorg'larında eksiksiz senkron kalması sağlanır.

---

## Teknik Şartname — Bölüm 6: `KTIP-0015` `rewarddb` ve `KTIP-0016` `45 / 35 / 20` Ödül Dağıtımı

### 6.1 Üç Model D MN Ödül Akışının Tamamı İçin Yönlendirme

`KTIP-0016` altında aktif Masternode'lar `EvaluateBlockModelDSplits()` ve `FillBlockPayee()` ([src/masternode-payments.cpp](../../src/masternode-payments.cpp)) üzerinden üç akıştan ödül alır ve hepsi **`AppendDip3OrDirectPayment()`** yardımcısını çağırır:
1. **Pasif Masternode (`%93` net havuzun `%10`'u)** $\rightarrow$ `CRewardBreakdown::nPassiveMn`
2. **İmzacı Odaklı LLMQ Çoğunluğu (en fazla `%35`, `M < 25` iken `35% * max(1, M) / 25` doğrusal rampa)** $\rightarrow$ `CRewardBreakdown::nLlmq`
3. **PoS İmzalama Koordinatörü (PoS bloklarında `%93` net havuzun `%3`'ü)** $\rightarrow$ `CRewardBreakdown::nCoordPos`

### 6.2 Deterministik `128`-Bit Sahip ve Ortak Bölüştürme

`AppendDip3OrDirectPayment(pDip3List, ownerKey, fallbackScript, nTotalAmt, vOut)` içinde:
1. `dmn = pDip3List->GetMNByOwner(ownerKey)` aranır (kanonik `0x02 || Q_32B` sayesinde Taproot MN'lerde de doğrudan eşleşir).
2. **Adım 1 — Operatör Payı:** `dmn->state.nOperatorReward > 0 && !dmn->state.scriptOperatorPayout.empty()` (ve `ExtractDestination` geçerli) ise:
   $$R_{\text{op}} = \left\lfloor \frac{\text{unsigned \_\_int128}(R_{\text{total}}) \times dmn.\text{nOperatorReward}}{10{,}000} \right\rfloor, \qquad R_{\text{owner}} = R_{\text{total}} - R_{\text{op}}$$
   $R_{\text{op}} > 0$ ise `(dmn->state.scriptOperatorPayout, R_op)` eklenir.
3. **Adım 2 — Çoklu Ortak Bölüştürme (`vPayees` dolu ise):**
   - `CAmount nSumDistributed = 0` ve `vPayeeAmts(vPayees.size(), 0)` başlatılır.
   - Her $i = 0 \dots k - 1$ için:
     $$R_i = \left\lfloor \frac{\text{unsigned \_\_int128}(R_{\text{owner}}) \times vPayees[i].\text{nShareBps}}{10{,}000} \right\rfloor, \qquad nSumDistributed \mathrel{+}= R_i$$
   - Tam sayı bölme artığı $R_{\text{rem}} = R_{\text{owner}} - nSumDistributed$ (`0 <= R_rem <= 4` satoshi) deterministik biçimde **`vPayeeAmts[0]`** üzerine eklenir: `vPayeeAmts[0] += (R_owner - nSumDistributed)`.
   - `vPayeeAmts[i] > 0` olan her `i` için `(vPayees[i].scriptPubKey, vPayeeAmts[i])` çıktısı `vOut` listesine yazılır.
4. **Adım 3 — Eski Tek Sahip Yolu (`vPayees.empty()`):** Değişmez (`(dmn->state.scriptPayout, R_owner)`).

### 6.3 `KTIP-0015` `rewarddb` Neden Kredi Başı Dust Katlamasını Gereksiz Kılar?

- **Blok Başı UTXO Şişmesine Son:** `AppendDip3OrDirectPayment()` tarafından üretilen her `(vPayees[i].scriptPubKey, R_i)` kalemi `ComputeBlockRewardLedgerAccounting()` (`CoalescePayments`) içinde birleştirilip `chainstate` dışındaki `rewarddb` (`CRewardLedgerManager`) defterine yazılır ve her ortağın `scriptPubKey`'si için konsensüs dışı **`CRewardBreakdown`** (`nPassiveMn`, `nLlmq`, `nCoordPos`) kırılımına işlenir.
- **Kredi Başı Dust Katlamasına Gerek Yoktur:** Blok-1 `rewarddb` küçük satoshi alacaklarını her blokta UTXO basmak yerine iç defterde tam satoshi hassasiyetiyle biriktirdiği için, küçük ortak payları (`LLMQ` payının `%20+` dilimi dahil) şu koşullardan biri gerçekleşene dek birikir:
  - **Kademe 0 Eşik Ödemesi:** `GetRewardFlushThreshold(H)` (Dönem 0'da `4,20000000 KRISTA`, taban `0,01 KRISTA`), veya
  - **Kademe 1 Hareketsizlik Ödemesi:** `nRewardInactivityFlushBlocks` (`2.880` blok Mainnet / `60` Testnet / `20` Regtest) sonunda `nBalance >= nRewardMinInactivityFlush` (`10.000` sat), blok başı azami `nRewardMaxFlushesPerBlock = 16` çıktı ile, veya
  - **Kademe 2 Toz Temizliği:** `259.200` blok (`90` gün) hareketsiz kalan `0 < nBalance < 10.000` sat bakiyeler `OP_RETURN <"KTBRN">` yakımına aktarılır.
- **`L-1` Parasal Korunum Eksiksiz Korunur:** $\sum R_i + R_{\text{op}} \equiv R_{\text{total}}$ tam satoshi eşitliği sağlandığından, `nTotalDeferredCredits` beklenen blok ödülleriyle birebir örtüşür; enflasyon, sızıntı veya reorg kayması oluşmaz.

---

## Teknik Şartname — Bölüm 7: BIP-371 / BIP-373 PSBT Uzantıları, Uçtan Uca Protokol ve RPC/Qt Yüzeyi

### 7.1 PSBT Anahtar Türleri (`src/psbt.h/.cpp`)

Mevcut `PSBT_IN_TAP_KEY_SIG` (`0x13`), `PSBT_IN_TAP_INTERNAL_KEY` (`0x17`) ve `PSBT_OUT_TAP_INTERNAL_KEY` (`0x05`) alanlarına ek olarak aşağıdaki anahtarlar uygulanır:

| PSBT Alanı | Tür | Anahtar Verisi | Değer Verisi | Standart |
|---|---|---|---|---|
| `PSBT_IN_TAP_SCRIPT_SIG` | `0x14` | `<32B x-only pubkey> \|\| <32B tapleaf_hash>` | `64B` veya `65B` Schnorr imzası | BIP-371 |
| `PSBT_IN_TAP_LEAF_SCRIPT` | `0x15` | `<control_block>` | `<leaf_script> \|\| <leaf_version>` | BIP-371 |
| `PSBT_IN_TAP_BIP32_DERIVATION` | `0x16` | `<32B x-only pubkey>` | `<compact_size len(hashes)> <32B leaf_hashes...> <4B fp> <path...>` | BIP-371 |
| `PSBT_IN_TAP_MERKLE_ROOT` | `0x18` | *boş* | `32B` Taproot Merkle kökü | BIP-371 |
| `PSBT_OUT_TAP_TREE` | `0x06` | *boş* | Serileştirilmiş BIP-371 TapTree | BIP-371 |
| `PSBT_OUT_TAP_BIP32_DERIVATION` | `0x07` | `<32B x-only pubkey>` | `<compact_size len(hashes)> <32B leaf_hashes...> <4B fp> <path...>` | BIP-371 |
| `PSBT_IN_MUSIG2_PARTICIPANT_PUBKEYS` | `0x1a` | `<33B agg_veya_internal_pk>` | Bitişik `33B` sıkıştırılmış katılımcı anahtarları | BIP-373 |
| `PSBT_IN_MUSIG2_PUB_NONCE` | `0x1b` | `<33B part_pk> \|\| <33B agg_pk> [\|\| <32B leaf_hash>]` | `66B` açık nonce (`R1 \|\| R2`) | BIP-373 |
| `PSBT_IN_MUSIG2_PARTIAL_SIG` | `0x1c` | `<33B part_pk> \|\| <33B agg_pk> [\|\| <32B leaf_hash>]` | `32B` kısmi skaler `s` | BIP-373 |
| `PSBT_OUT_MUSIG2_PARTICIPANT_PUBKEYS` | `0x08` | `<33B agg_veya_internal_pk>` | Bitişik `33B` sıkıştırılmış katılımcı anahtarları | BIP-373 |

Bilinmeyen özel/gelecek alanlar `PSBTInput::unknown` / `PSBTOutput::unknown` üzerinden gidiş-dönüş uyumluluğunu korumaya devam eder.

### 7.2 Uçtan Uca Güvensiz Paylaşımlı MN Yaşam Döngüsü

1. **Anahtar ve Ödeme Taahhüdü Paylaşımı:** Her ortak `i` (`1..N`) şunları paylaşır:
   - Sıkıştırılmış `33` baytlık kontrol anahtarı `P_i` (`xonly(P_i)` kanonik olarak sıralanıp `pk_1..pk_N` elde edilir),
   - Hedeflenen `nShareBps_i >= 2000`,
   - Ödül adresi `scriptPubKey_i` (`rewarddb` kazançları için),
   - Ana para iade adresi `refundScriptPubKey_i` (varsayılan `scriptPubKey_i`).
2. **Deterministik Kasa Türetimi ve Bağımsız Doğrulama (`sharedmn create_vault` / `sharedmn verify_vault`):**
   - Her ortak `P = MuSig2_KeyAgg(sıralı P_i)`, `refundTx` (`4.200 KRISTA - refundFeeSat`), `H_ctv_refund`, Yaprak 0 (`OP_CTV + CSV`), Yaprak 1 (`KTPROTX`), `merkle_root` ve `kt1p...` Taproot adresi `Q`'yu **kendi düğümünde bağımsız olarak** hesaplar; kendi `verify_vault` çıktısı `Q` ile bit-düzeyinde eşleşmedikçe **asla fonlama imzası atmaz**.
3. **BIP-174/371 PSBT ile Atomik Ortak Fonlama:**
   - Ortaklar toplamı `4.200 KRISTA + ücret` olan girdileri (ör. her ortaktan `840` veya `1.680 KRISTA` UTXO) tek bir fonlama PSBT'sinde birleştirir ve `0` numaralı çıktı tam `4.200,00000000 KRISTA`'yı `Q` adresine gönderir.
   - Her ortak yalnızca kendi girdisi ve doğrulanmış `Q` çıktısı PSBT'de mevcutsa imzalar; `combinepsbt` + `finalizepsbt` sonrası yayınlanan teminat işlemi `PROTX_MIN_COLLATERAL_CONFS = 15` blok (`~7,5` dakika) olgunlaşır.
4. **Değiştirilemez Kayıt (`CProRegTx` v3):**
   - Operatör `protx bls_generate` çalıştırır ve `(opBlsPub, opBlsPoP)` bilgisini iletir.
   - Ortaklar `CProRegTx` v3 işlemini (`vPayees`, `refundTx` sırasıyla uyumlu) oluşturur ve iki yoldan biriyle imzalar:
     - **İşbirlikçi Key-Path (`PROTX_AUTH_TAPROOT_KEYPATH`):** Tek `MuSig2` oturumuyla `64B` `vchSig`, veya
     - **Etkileşimsiz `KTPROTX` Yaprağı (`PROTX_AUTH_TAPROOT_SCRIPT`, `M == N`):** Her ortak `TaggedHash("KTProTxTapscript", leaf_hash || GetSignHash())` özetini bağımsız imzalayıp `vchSigs` dizisinde birleştirir.
   - Yalnızca `protx` işlem ücretini ödeyen taraf küçük bir girdi ekler; `4.200 KRISTA` Taproot UTXO'su **harcanmadan kilitli kalır**.
5. **Operatör Değişimi (`CProUpRegTx` v3):**
   - `MuSig2` key-path (`PROTX_AUTH_TAPROOT_KEYPATH`) VEYA `N - M` ortak erişilemez durumdaysa **harcanamaz** `KTPROTX` yaprağı (`PROTX_AUTH_TAPROOT_SCRIPT`, `M-of-N`) ile imzalanır. `vPayees` sabit kalır.
6. **Çıkış / Dağıtım:**
   - **İşbirlikçi Anlık Çıkış (Beklemesiz):** Ortaklar `sharedmn build_coop_exit` $\rightarrow$ BIP-327 `MuSig2` Key-Path (`nonce_gen`, `partial_sign`, `aggregate`) $\rightarrow$ `sharedmn finalize_coop_exit` (toplam `64B` tanık) ile `csvLock` süresini beklemeden orantılı payları anında geri döndürür.
   - **Tek Taraflı Güvensiz Çıkış (Düşman/Cevapsız Çoğunluk):** `csvLock` süresi dolduğunda **tek bir ortak dahi** `sharedmn build_ctv_exit` (`nVersion = 2`, `vin[0].nSequence = csvLock`) çağırıp Yaprak 0'ı kendi tek Schnorr imzasıyla yayınlar (gerekirse kendi `840+ KRISTA` çıktısından CPFP ile hızlandırır) ve `refundFeeSat * pay` düşülmüş ana parasının `%100`'ünü geri alır.

### 7.3 RPC, P2P Pazar Yeri (`71011` / `71013`) ve Qt6 Masaüstü Cüzdan Arayüzü

`sharedmn` RPC komutu (`src/rpc/sharedmn.cpp`), `musig2` ve `protx` komutlarıyla birlikte toplam **14 alt komut** sunar (6 kasa/ProTx/çıkış + 8 P2P pazar yeri):

| RPC Komutu | Argümanlar / Amaç |
|---|---|
| `sharedmn create_vault` | `<mode> <csv_lock> <admin_m> <participants_json> (<collateral_amount>) (<refund_fee_sat>)` $\rightarrow$ `taprootAddress`, `internalPubKey`, `outputPubKey`, `merkleRoot`, `ctvRefundHash`, `refundTxTemplateHex` ve Tapleaf + control block'ları döndürür. |
| `sharedmn verify_vault` | `<mode> <csv_lock> <admin_m> <participants_json> <expected_taproot_address> (<collateral_amount>) (<refund_fee_sat>)` $\rightarrow$ `Q` değerini ve `H_ctv_refund` içinde çağıranın kendi `payout` ve pay oranını bağımsız doğrular. |
| `sharedmn sign_protx_leaf` | `<sign_hash_hex> <leaf_script_hex> <control_block_hex> (<signer_pubkey_or_addr>) (<existing_sigs_json>)` $\rightarrow$ `tapscriptAuth.vchSigs` içine yerleştirilmek üzere cüzdan anahtarıyla `TaggedHash("KTProTxTapscript", leaf_hash \|\| signHash)` imzası üretir. |
| `sharedmn build_ctv_exit` | `<col_txid> <col_vout> <csv_lock> [<admin_m>] <participants_json> (<refund_fee_sat>) (<sign_with_wallet=true>) (<collateral_amount>) (<mode>)` $\rightarrow$ deterministik `refundTx` işlemini yeniden kurar ve yayına hazır Yaprak 0 tanığını üretir. |
| `sharedmn build_coop_exit` | `<col_txid> <col_vout> <csv_lock> <admin_m> <participants_json> (<refund_fee_sat>) (<collateral_amount>)` $\rightarrow$ imzasız anlık N-of-N `MuSig2` key-path işbirlikçi çıkış işlemini ve `keyPathMsgHash` özetini oluşturur. |
| `sharedmn finalize_coop_exit` | `<tx_hex> <signature64_hex>` $\rightarrow$ birleştirilmiş `64B` `MuSig2` imzasını işbirlikçi çıkış işlemine ekler ve Schnorr ile doğrular. |
| `sharedmn publishoffer` / `importoffer` / `listoffers` / `getoffer` | Harcanabilir `P2PKH`/`P2WPKH` fon-kanıtı UTXO'suna (`>= 15` onay, harcanınca veya süresi dolunca otomatik silinir) sabitlenmiş imzalı `KTSMOFFER1:` açık teklif keşfi (`shmnoffer` / `MSG_SHMN_OFFER = 21`, `>= 71011`, yapıştırma / `.ktsm` içe aktarma dahil). `listoffers` çıktısında `isMine`, `joinRequestCount`, `fundsAmountSat`/`fundsAmount` ve `slots[].amountSat`/`amount` alanları yer alır. |
| `sharedmn canceloffer` | `<offer_id>` $\rightarrow$ ilan koordinatörünün anahtarıyla imzalanan `shmnocancel` (`MSG_SHMN_OFFER_CANCEL = 23`, `>= 71013`) mezar taşı mesajını yayınlayarak ilanı ve bağlı katılım isteklerini siler. |
| `sharedmn joinrequest` | `<offer_id> <slot_index> <funds_txid> <funds_vout> <participant_pubkey> <payout_address> (<contact>)` $\rightarrow$ `KTSMJOIN1:` paketini oluşturur, imzalar, doğrular (`>= 15` onaylı, slot tutarını karşılayan `P2PKH`/`P2WPKH` UTXO) ve `shmnjoin` (`MSG_SHMN_JOIN = 22`, `>= 71013`) olarak yayınlar. |
| `sharedmn listjoinrequests` | `(<offer_id>)` $\rightarrow$ doğrulanmış aktif katılım isteklerini (tümünü veya belirli bir ilan ID'sine göre) listeler. |
| `sharedmn importjoinrequest` | `<join_package>` $\rightarrow$ ağ dışı alınan `KTSMJOIN1:` katılım isteği paketini doğrular, yerel havuza ekler ve uygunsa P2P üzerinden yayar. |
| `musig2 keyagg` / `nonce_gen` / `partial_sign` / `aggregate` | PSBT/ProTx/CoopExit key-path koordinasyonu için düşük seviyeli BIP-327 RPC paketi (diske yazılmayan, tek kullanımda sıfırlanan `secnonce` tutamaçlarıyla). |
| `protx register_shared` | `<colHash> <colIdx> <ip:port> <ownerPubKeyOrTaproot> <opBlsPub> <voteAddr> <opRewardBps> <payees_json> <auth_json> (<opBlsPoP>)` $\rightarrow$ `CProRegTx` v3 doğrular, serileştirir ve yayınlar. |
| `protx update_registrar_shared` | `<proTxHash> <opBlsPub> <voteAddr> <auth_json> (<opBlsPoP>)` $\rightarrow$ değiştirilemez `vPayees` yapısını koruyarak `CProUpRegTx` v3 doğrular ve yayınlar. |
| `protx info` / `protx list detailed` | `"collateralType": "p2pkh" \| "taproot"`, `"shared": bool`, `"payees": [ { "address", "scriptPubKey", "shareBps", "sharePct" } ]` alanlarını ekler. |

#### P2P Pazar Yeri Protokolü, Disk Kalıcılığı ve DoS Sınırları (`src/evo/sharedmnoffer.h`, `src/net_processing.cpp`)

| Mesaj / Sabit | Şartname ve Sınırlar |
|---|---|
| **`shmnoffer`** (`MSG_SHMN_OFFER = 21`, `>= 71011`) | Önek `KTSMOFFER1:`, etki alanı `KRISTA_SHMN_OFFER_V1`. Azami `1.024 B`, yaşam süresi `600..86.400 sn` (24 saat), saat sapması `600 sn`, iletişim notu `64 B` ASCII, havuz limiti `256` ilan, `OFFER_MIN_FUNDS_CONFS = 15`, `DEFAULT_OFFER_CSV_LOCK = 8.640` blok (`30 sn` bloklarda ~3 gün), P2P yenileme aralığı `600 sn`. |
| **`shmnjoin`** (`MSG_SHMN_JOIN = 22`, `>= 71013`) | Önek `KTSMJOIN1:`, etki alanı `KRISTA_SHMN_JOIN_V1`. Azami `768 B`, ödeme adresi en fazla `96 B`, ilan başına en fazla `16` istek, toplam havuz limiti `512` istek, slot tutarını karşılayan `>= 15` onaylı `P2PKH`/`P2WPKH` UTXO şartı, P2P yenileme aralığı `60 sn`. |
| **`shmnocancel`** (`MSG_SHMN_OFFER_CANCEL = 23`, `>= 71013`) | İmza etki alanı `KRISTA_SHMN_CANCEL_V1`. Azami `256 B`, havuz limiti `512` mezar taşı (`max(nCancelTime + 86.400, offer.nExpiresAt)` anına kadar saklanır; hedef ilanı ve bağlı tüm katılım isteklerini siler). |
| **Disk Kalıcılığı** | `<datadir>/sharedmn_offers.dat` (`KTSM` v1 ikili biçimi, atomik geçici dosya yeniden adlandırması; `AppInit2` içinde yüklenir, değişiklik/tip-budama/kapanış sırasında kaydedilir). Qt yerel oturum taslakları `<datadir>/sharedmn_sessions/` dizininde saklanır. |
| **P2P Hız Limitleri ve DoS Skorlaması** | Eş başına `60 sn` kayan pencere: `10` ilan, `20` katılım isteği, `10` iptal (limit aşımında sessiz düşürme). Bozuk, aşırı büyük, geçersiz veya yanlış imzalı mesajlar `Misbehaving(peer, 20)` puanı verir. Geçici doğrulama seli (`60 sn` içinde `> 8` ilan veya `> 16` katılım isteği) `Misbehaving(peer, 10)` puanı verir. `-blocksonly` altında atlanır; IBD sırasında ertelenir. |

**Qt6 Masaüstü Cüzdan Güncellemeleri (`v2.6.0.0`):**
- `IsKnownMasternodePayoutScript()` ([src/qt/transactionrecord.cpp](../../src/qt/transactionrecord.cpp)) `scriptPayout` yanında `dmn.state.vPayees` dizisini de tarar; böylece paylaşımlı MN ödül ödemeleri her ortağın Qt işlem geçmişinde ve `StatsWidget` grafiklerinde (`30D Reward Analytics` X-ekseni etiket düzeltmesi dahil) `TransactionRecord::MNReward` olarak görünür.
- `getwalletaccruedrewards`, `getwalletinfo`, `DashboardWidget` ve `MNModel` ([src/qt/kristatech/mnmodel.cpp](../../src/qt/kristatech/mnmodel.cpp)) her ortağın canlı birikmiş `rewarddb` payını, Taproot teminat adresini ve yerel oturum CTV geri sayımını gösterir.
- **Masternode'lar -> Paylaşımlı (`Shared`) Pazar Yeri (`SharedMNOffersWidget`) ve Sihirbaz (`SharedMNWizardDialog`):**
  - Üst araç çubuğu: **`Kod Yapıştır`** (`Paste Code`, `KTSMOFFER1:` / `KTSMJOIN1:` kabul eder), **`.ktsm Aç`** (`Open .ktsm`), **`Yenile`** (`Refresh`), **`Sihirbazı Aç`** (`Open Wizard`) ve **`+ Açık İlan Yayınla`** (`+ Publish Offer`, varsayılan `8.640` blok / 3 günlük hızlı yayınlama penceresi). `MasterNodesWidget` alt çubuğunda **`+ Create / Join Shared MN`** düğmesi yer alır.
  - **3 Alt Sekme:**
    1. **`Açık İlanlar`** (`Open Offers`): Arama, `Min Slot`, `Maks Kilit`, `Maks Pay` ve `Sadece Bakiyeme Uygun` (`Eligible Only`) bakiye uygunluk filtresine sahip kart görünümü; **`Tek Tıkla Katıl`** (`Quick Join` -> `shmnjoin` yayınlar + otomatik yerel oturum açar), **`Sihirbazda Aç`** (`Open in Wizard`), **`Kopyala`** (`Copy`), kendi ilanları için **`İstekleri Gör`** (`View Requests`) ve **`İlanı İptal Et`** (`Cancel Offer`). İletişim notlarını katı biçimde `Qt::PlainText` olarak işler ve `csvLockDays > 7.0` için kilit süresi risk uyarısı gösterir.
    2. **`Aktif Paylaşımlı MN`** (`Active Shared MN`): 3-of-5 operatör rotasyonu, anlık işbirlikçi çıkış ve acil CTV çıkışı hızlı eylemleriyle zincir üstü KTDIP3 v3 Paylaşımlı Masternode listesi.
    3. **`Oturumlarım & İstekler`** (`Sessions & Requests`): Gelen Katılım İstekleri (**`Kabul Et & Ekle`** / `Accept & Add` eylemiyle), Gönderdiğim Katılım İstekleri ve Yerel Shared MN Oturumlarım.
  - Ortaklara **Adım 0** (kimlik + parametreler + isteğe bağlı `publishoffer`), **Adım 1** (`create_vault` + zorunlu yerel `verify_vault` kapısı), **Adım 2** (UTXO seçimi + `createpsbt`/`utxoupdatepsbt` + `walletprocesspsbt` öncesinde zorunlu `decodepsbt` istemci tarafı güvenlik denetim kapısı + 15-onay izleyici), **Adım 3** (Tur 1 $\rightarrow$ Tur 2 boyunca cüzdanı açık tutan iki turlu `MuSig2` `protx register_shared` + `3-of-5` Tapscript rotasyonu) ve **Adım 4** (`build_coop_exit`/`finalize_coop_exit` anlık işbirlikçi çıkış + CSV-kilitli `build_ctv_exit` acil çıkış) adımlarında rehberlik eder; sunucusuz, sağlama toplu `KTSM1:` oturum paketlerini yalnızca pano (`GUIUtil::setSensitiveClipboard`) veya `.ktsm` dosyaları üzerinden değiştirir. Tam İngilizce çeviriler `src/qt/locale/kristatech_en.ts` içinde yer alır.

---

## Güvenlik Tehdit Matrisi, Yönetişim Merkezileşmesi ve Doğrulama Planı

### Güvenlik Tehdit Matrisi

| Saldırı Vektörü | KTIP-0013 Rev 3 Koruması |
|---|---|
| **Kötü Niyetli / Ele Geçirilmiş VPS Operatörü** | Sıcak düğüm yalnızca `blsPrivKey` taşır (`activemasternode.conf`, Kural 8). `kt1p...` teminat üzerinde sıfır harcama yetkisi ve `vPayees` üzerinde sıfır değişiklik yetkisi vardır. |
| **İşbirlikçi `M-of-N` Çoğunluğun Ana Parayı Çalması** | **Güvensiz Aşama B Kasasında İmkânsız:** Key-path `N-of-N` (`MuSig2`) gerektirir, Yaprak 1 (`KTPROTX`) `OP_FALSE` ile biter (harcanamaz), Yaprak 0 ise `OP_CTV` ile yalnızca `H_ctv_refund` çıktısına izin verir. |
| **`M-of-N` Çoğunluğun Kayıtta (`ProRegTx`) `vPayees` Çalması** | Konsensüs, `CProRegTx` v3 için `KTPROTX` yaprağında **`M == N`** (veya `N-of-N` `MuSig2`) zorunlu kılar ve her ortak PSBT'yi imzalamadan önce `Q` + `vPayees` doğrulaması yapar. |
| **Kayıt Sonrası Ödül Kaçırma / v2 Sürüm Düşürme** | **`vPayees` değiştirilemezdir.** `CProUpRegTx` v3 içinde `vPayees`/`scriptPayout` yoktur; v3 MN üzerinde `CProUpRegTx` v2 (`bad-proupreg-version`) reddedilir. |
| **Azınlık Rehin / Anahtar Kaybı Kilitlenmesi** | `csvLock` (`15`/`21`/`30` gün) sonrası hayatta kalan tek bir ortak dahi Yaprak 0'ı (`OP_CTV` + `CSV` + `1-of-N`) tek taraflı çalıştırarak orantılı ana parasını geri alır. |
| **Dışarıdan Zamanından Önce veya Sonra Dağıtım Tacizi** | `csvLock` öncesinde `OP_CSV` başarısız olur; sonrasında Yaprak 0 en az `1-of-N` ortak Schnorr imzası gerektirir, dış saldırganlar tetikleyemez. |
| **MuSig2 Nonce Tekrarı (`secnonce` Saldırısı)** | CSPRNG kaynaklı kesin tek kullanımlık `secnonce` asla diske yazılmaz ve `musig2::PartialSign` sonrasında `memory_cleanse()` ile derhal silinir. |
| **Yapraklar Arası / Protokoller Arası İmza Tekrarı** | Ayrı BIP-340 etiketli özetler (`"KTProTxKeyPath"` ve `leaf_hash \|\| GetSignHash()` bağlayan `"KTProTxTapscript"`) ile UTXO harcama sighash'lerinden tam ayrım sağlanır. |
| **Tek Taraflı Çıkışta Ücret Tıkanması / Pinning** | Yerleşik `DEFAULT_CTV_REFUND_FEE` (`0,001 KRISTA`) + her ortağına ait `>= 839,999 KRISTA` harcanabilir çıktı sayesinde herhangi bir ortak tek başına **CPFP** ile onay hızlandırabilir. |
| **`5` Ortaklı Bölünmeden Kaynaklı `chainstate` Şişmesi** | **KTIP-0015 `rewarddb`** tüm ortak paylarını `chainstate` dışında biriktirir ve yalnızca `>= 4,20 KRISTA` (Dönem 0) eşiğinde veya `2.880`-blok hareketsizlikte (blok başı azami `16` flush) öder. |

### Yönetişim Merkezileşmesi ("Lido Etkisi") ve PoSe Sürekliliği
- Paylaşımlı Masternode sihirbazları ve PSBT koordinatörleri, `keyIDVoting` oy yetkisini ticari VPS havuz sağlayıcılarına bırakmak yerine ortakların kendi (veya dönüşümlü konsorsiyum) anahtarına bağlamayı teşvik etmelidir.
- Mevcut **KTDIP3 PoSe ceza puanı** ve `nPoseReviveCooldownBlocks` (`120` blok Mainnet) kuralları aynen geçerlidir: operatör çevrimdışı olursa ödüller kesilir, operatör `ProUpServTx` ile canlandırılana (veya `KTPROTX` `M-of-N` ile `CProUpRegTx` v3 üzerinden değiştirilene) dek `4.200 KRISTA` Taproot ana parası risk altında kalmaz.

### Uygulama ve Doğrulama Test Planı

| Test Paketi / Kapsam | Zorunlu Doğrulama Senaryoları |
|---|---|
| `script_tests` / `ctv_tests` | `OP_CHECKTEMPLATEVERIFY` (`0xb3`) tam 8 alanlı BIP-119 özeti (`scriptSigs` dolu & boş), `SCRIPT_ERR_TEMPLATE_MISMATCH`, `SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS` altında/dışında 32B-dışı NOP kancası, hem Tapscript (`0xc0`) hem SegWit v0/legacy yolları, `43.200` blok ve `0x004013C7` (30 gün MTP) `OP_CTV + CSV + 1-of-N` harcamaları. |
| `musig2_tests` | Resmi **BIP-327 test vektörleri** (`KeyAgg`, TapTweak, `NonceAgg`, `PartialSign`, `PartialSigVerify`, `PartialSigAgg`), `secnonce` tek-kullanım sıfırlama garantisi, `N = 2..5` işbirlikçi Taproot harcama doğrulaması. |
| `psbt_tests` | BIP-371 (`0x14`, `0x15`, `0x16`, `0x18`, `0x06`, `0x07`) ve BIP-373 (`0x1a`, `0x1b`, `0x1c`, `0x08`) tam serileştirme, `Merge`, `IsSane`, `finalizepsbt` ve bilinmeyen alan gidiş-dönüş testleri. |
| `dip3_tests` | `CProRegTx` v3 (`P2PKH` + `Taproot` key-path ve `KTPROTX`/`OP_CHECKSIGADD` script-path), `KTPROTX` UTXO harcama imkânsızlığı, `ProReg` üzerinde `M == N` vs `ProUpReg` üzerinde `M < N`, `vPayees` sınır/toplam/tekrar/burn kontrolleri, `v2` sürüm düşürme reddi (`bad-proupreg-version`), `2048` bayt yük sınırı, `evodb` `mapSharedMeta` anlık görüntü/fark/reorg bütünlüğü. |
| `rewardledger_tests` | Pasif MN (`%10`), LLMQ (`en fazla %35`) ve PoS Koordinatör (`%3`) ödemelerinde operatör bps dahil çoklu ortak `128`-bit bölüştürme, `<= 4` satoshi artığın `vPayees[0]`'a katlanması, `L-1` satoshi korunumu, ortak bazlı `CRewardBreakdown` dağılımı ve `VerifyDB`/reorg geri sarma testleri. |
| Regtest Uçtan Uca | Çok cüzdanlı (`5` ortak + `1` sıcak operatör) akış: `sharedmn create_vault` $\rightarrow$ bağımsız `verify_vault` $\rightarrow$ PSBT ortak fonlama $\rightarrow$ `protx register_shared` $\rightarrow$ LLMQ imzalama ve `5` ortağa `rewarddb` ödemesi $\rightarrow$ `3-of-5` `protx update_registrar_shared` $\rightarrow$ hem işbirlikçi `MuSig2` çıkışı hem `CSV` sonrası tek taraflı `OP_CTV` çıkışı + CPFP onayı. |
| `sharedmn_offer_tests` / `DoS_tests` / Qt6 | P2P pazar yeri `KTSMOFFER1:`, `KTSMJOIN1:`, `shmnocancel` mezar taşları, atomik `sharedmn_offers.dat` kalıcılığı, `71011`/`71013` sürüm geçidi ve hız sınırları (`DoS_tests`) ile `SharedMNSessionTests` (`v2.6.0.0` `HEAD = bfe02fba2` temelinde: `76` Boost paketi / `509` test vakası, `2` Qt6 test sınıfı / `25` açık `private Q_SLOTS` metodu / `29` QTest kontrolü, `21` LibFuzzer hedefi). |

---

## Aktivasyon ve Geriye Dönük Uyumluluk

- **Aktivasyon:** İlk olarak `v2.4.0.0` sürümünde (`PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`) **Blok `1` (`BASE_NETWORK`, `ALWAYS_ACTIVE = 0`)** itibarıyla aktive edilmiştir. Güncel aktif temel (`v2.6.0.0` / `develop`) `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012` (`< 71012` eşler `ActiveProtocol()` tarafından reddedilir), `SHMN_OFFER_PROTO_VERSION = 71011` ve `SHMN_JOIN_PROTO_VERSION = 71013` parametreleriyle çalışır; `Consensus::UpgradeIndex` yapısı `3` girdi (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`), genesis hash ve `pszTimestamp` değerleri değişmeden korunur.
- **Geriye Dönük Uyumluluk:** Tüm tek sahipli **KTDIP3 v2** kayıtları (`P2PKH` teminat, `vPayees.empty()`, `CProUpRegTx` v2, `CProUpServTx`, `CProUpRevTx`) `v3` Paylaşımlı Masternode'larla birlikte %100 geçerli kalmaya devam eder. `mapSharedMeta` içermeyen eski `evodb` anlık görüntüleri/farkları sorunsuzca `fTaprootCollateral = false` olarak açılır.
