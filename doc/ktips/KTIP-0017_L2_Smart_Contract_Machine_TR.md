```text
KTIP: 0017
Başlık: KristaTech Katman-2 Tokenizasyon ve Deterministik WASM-Lite Akıllı Sözleşme Makinesi (KRX-L2)
Yazar: KristaTech Core Developers
Durum: Draft
Tür: Standard Track (Layer 2 / Smart Contracts / Tokenization)
Oluşturulma Tarihi: 2026-12-21
Gereksinimler: KTIP-0008, KTIP-0013, KTIP-0014, KTIP-0016
Temel Sürüm: KristaTech Core v2.6.0.0 (PROTOCOL_VERSION = 71013, Sıfır L1 Konsensüs Fork'u)
```

## Özet (Abstract)

Bu öneri, KristaTech (`KRISTA`) ana zinciri (L1) üzerinde **konsensüs hard-fork'u gerektirmeksizin** yüksek hızlı token üretimi (`KRC-20`, `KRC-721`, `KRC-1155`) ve programlanabilir akıllı sözleşme yürütümü sağlayan **KRX-L2** Katman-2 durum makinesini tanımlar. KRX-L2, KristaTech Core'un Zero-OpenSSL kriptografik yığınını (`secp256k1`, BIP-340 Schnorr, `MuSig2`, `blst` BLS12-381, `SHA256d` ve `SQLite3`) paylaşan bir **C++17 daemon'u (`krista-l2d`)** olarak tasarlanmıştır. Öneri **2 katmanlı hibrit yürütme mimarisi** benimser: temel token muhasebesi `uint128` sabit noktalı aritmetikle denetlenmiş yerel (native) ön-derlenmiş host modüllerinde çalışır (Faz A), özel programlanabilir mantık ise kayan noktasız, SIMD'siz ve yakıt sayaçlı deterministik WebAssembly sandbox'ında (`KRX-WASM v1`, Faz B) yürütülür. Durum kökleri L1'e mevcut `MAX_OP_RETURN_RELAY = 83` byte sınırı içindeki 77 byte'lık kompakt `OP_RETURN` taahhütleriyle çapalanır; L1↔L2 köprüsü ise `KTIP-0014` LLMQ BLS12-381 komiteleriyle onaylanan `KTIP-0013` Taproot/`MuSig2`/`OP_CTV` kasalarını yeniden kullanır.

---

## Motivasyon

KristaTech L1 (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`); 30 saniyelik blok aralığı, `lag-1` `"KTLQ"` quorum kesinliği ve durumsuz (stateless) UTXO tabanlı `MESCAL` sözleşmeleriyle ([KTIP-0008](./KTIP-0008_MESCAL_TR.md)) hızlı ve güvenli bir mutabakat katmanıdır (eski durumlu script opcodeları `SEC-10` ile konsensüste kapalıdır). Bu tasarım L1'i hafif ve öngörülebilir tutsa da küresel token arz tabloları, dondurma/uyumluluk listeleri, NFT koleksiyonları, telif dağıtımı, vesting planları ve AMM likidite havuzları gibi **durumlu (stateful)** varlık defterlerinin doğrudan L1 UTXO setine gömülmesi ciddi UTXO şişmesine (bloat) ve konsensüs karmaşıklığına yol açar.

KristaTech L1, konsensüs değişikliği gerektirmeyen güven-minimize bir Katman-2'yi destekleyecek temel primitiflere zaten sahiptir:

- **Kompakt Durumsuz Çapalama:** `MAX_OP_RETURN_RELAY = 83` byte ([src/script/standard.h](../../src/script/standard.h)), 77 byte'lık durum kökü ve parti taahhüdü için tam uyum sağlar.
- **Merkeziyetsiz Onay Kurulları:** 99 byte O(1) toplu imzalı (`CQuorumSignature::FORMAT_COMPACT_AGG_BLS = 0x02`, [src/llmq.h](../../src/llmq.h)) dinamik `5 -> 9 -> 11 -> 15` (`floor(2N/3)+1`) LLMQ BLS12-381 kurulları.
- **Kısıtlı Köprü Kasaları (Covenants):** [KTIP-0013](./KTIP-0013_Trustless_Shared_Masternodes_TR.md) ile kanıtlanmış Taproot (`BIP-341/342`), `OP_CHECKTEMPLATEVERIFY` (`OP_CTV`), `MuSig2` ve `CSV` zaman kilitleri.
- **Hızlı Mutabakat:** 30 saniyelik L1 blokları ve `lag-1` `"KTLQ"` kesinliği sayesinde hızlı yatırma/çapalama.

---

## Mimari Gerekçe ve WASM Değerlendirmesi

[Tokenized_Assets_Study.md](../Tokenized_Assets_Study.md) çalışması temel alınarak L2 yürütme motoru seçimi; KristaTech'in C++17 Zero-OpenSSL yığını ve tamamen kendi kontrolündeki cüzdan/gezgin ekosistemi (`Qt6`, `KristaTech-Wallet-SDK`, `Light-Wallet`, `Browser-Wallet`, `Mobile-Wallet`, `MESCAL-Web` ve `Explorer`) ışığında yeniden değerlendirilmiştir.

### Yürütme Motoru Karşılaştırması

| Kriter | 1. Saf Native Token Motoru (VM Yok) | 2. Saf WASM VM | 3. EVM Yan Zinciri (Geth / REVM) | 4. **Hibrit: Native KRC + Deterministik WASM-Lite (Seçilen)** |
| :--- | :---: | :---: | :---: | :---: |
| **Token Üretimi UX** | Çok Yüksek (1 tık) | Orta (deploy gerekir) | Orta (Solidity / ERC-20) | **Çok Yüksek (1 tık Native + opsiyonel hook)** |
| **Güvenlik / Bug Yüzeyi** | En Düşük | Orta | Yüksek (Solidity / reentrancy) | **Düşük (çekirdek native, özel mantık izole)** |
| **Programlanabilirlik (DEX / Vesting / RWA)** | Çok Düşük | Yüksek | Çok Yüksek | **Yüksek** |
| **Gas Maliyeti & Hız** | En Hızlı / `O(1)` | Hızlı | Orta | **Token işlemleri `O(1)` Native, mantık WASM** |
| **Bakım & Altyapı Yükü** | En Düşük | Orta | Çok Yüksek (ayrı Go/Rust yığını) | **Kontrollü (aşamalı Faz A -> Faz B)** |
| **KRISTA Ekosistem Uyumu** | Mükemmel | Yüksek | Orta (ayrı `0x` adres/imza UX) | **Mükemmel (yerel `kt1...`, Schnorr & BLS12-381)** |

### WebAssembly (WASM) Artıları, Eksileri ve Önlemler

**Artıları:**
- **Çok Dilli Ekosistem:** Sözleşmeler Rust, C++, AssemblyScript (TypeScript benzeri) veya Go (TinyGo) ile geliştirilebilir; KristaTech'in C++ ve TypeScript deneyimiyle örtüşür.
- **Kompakt Bytecode ve Performans:** Yerel `i64` aritmetiği ve küçük `.wasm` çıktısı, EVM'nin 256-bit stack emülasyonuna kıyasla daha düşük veri erişilebilirliği maliyeti ve yüksek hız sunar.
- **Sıkı Bellek İzolasyonu (Capability-Based Sandbox):** `WASI` (dosya sistemi, ağ, saat, rastgelelik) tamamen kapatıldığında sözleşme yalnızca açıkça izin verilen Host ABI fonksiyonlarıyla konuşabilir.
- **Üretimde Kanıtlanmış Model:** CosmWasm, Soroban, Arbitrum Stylus, NEAR ve Polkadot (`ink!`) tarafından üretimde doğrulanmıştır.

**Eksileri ve Zorunlu Önlemler:**
- **IEEE-754 Kayan Nokta Non-Determinizmi:** `f32`/`f64` `NaN` bit-paternleri `x86_64` ve `ARM64` işlemcilerde farklılaşarak durum ayrışmasına (state fork) yol açabilir. **Önlem:** Tüm kayan nokta opcodeları kayıt doğrulamasında statik olarak reddedilir.
- **JIT Derleme Bombası DoS Riski:** Kötü niyetli kontrol akış grafikleri Cranelift/LLVM JIT derleyicilerinde aşırı CPU/RAM tüketebilir. **Önlem:** Doğrusal zamanlı (`O(n)`) doğrulayıcı ve yakıt sayaçlı interpreter (ör. sıkılaştırılmış `wasm3`) veya sınırlı single-pass derleyici + bytecode/derinlik limitleri kullanılır.
- **ABI Sınırı ve Reentrancy:** Guest↔host veri aktarımı ve sözleşmeler arası çağrılar risk oluşturur. **Önlem:** Dar `krx_v1` Host ABI, maksimum `8` çağrı derinliği ve host katmanında varsayılan açık reentrancy kilidi.
- **Kaynak Kod Doğrulama:** Kullanıcıların `.wasm` bytecode'unu kaynak kodla eşleştirebilmesi için tekrarlanabilir (reproducible) derleme şablonları sağlanır.

### `krista-l2d` İçin C++17 Seçiminin Gerekçesi

`krista-l2d`, `KristaTech Core v2.6.0.0` ile birebir hizalanmak üzere **C++17** ile geliştirilecektir:
- Denetlenmiş mevcut yerel kriptografi ve depolama bileşenlerinin doğrudan yeniden kullanımı: `secp256k1` (`BIP-340` Schnorr / `MuSig2`), `blst` (BLS12-381), `SHA256d`, `SQLite3` ve tamsayı tabanlı `CAmount`/`uint128` disiplini.
- Projenin Zero-OpenSSL ilkesiyle ve mevcut C++ derleme/CI/inceleme yetkinliğiyle tam uyum.
- Küçük ve denetlenebilir bir C/C++ yakıt sayaçlı WASM-Lite motorunun (ör. statik float/SIMD reddi eklenmiş `wasm3` veya özel single-pass doğrulayıcı) doğrudan gömülebilmesi.

---

## Teknik Özellikler (Specification)

### 1. Mimari Genel Bakış

```mermaid
flowchart LR
    subgraph L1["KristaTech L1 (Core v2.6.0.0 - Sifir Fork)"]
        VAULT["Taproot Kopru Kasasi (kt1p...)\nMuSig2/LLMQ + CSV + OP_CTV Cikis"]
        ANCHOR["OP_RETURN Capa (77 B <= 83 B)\nstate_root + batch_txs_root"]
        LLMQ["LLMQ BLS12-381 Quorum\n(99 B O(1) Toplu Imza)"]
    end

    subgraph L2["KRX-L2 Dugumu (krista-l2d, C++17)"]
        SEQ["Sequencer / Blok Uretici\n(2s L2 blok, ~5dk L1 capa)"]
        NATIVE["Native Token Motoru (Faz A)\nKRC-20 / KRC-721 / KRC-1155 (uint128)"]
        WASM["KRX-WASM v1 Sandbox (Faz B)\nFloat Yok, SIMD Yok, Fuel Sayacli"]
        STATE["Deterministik State DB\n(SQLite3 + Sparse Merkle Root)"]
    end

    subgraph CLIENTS["KRISTA Ekosistemi"]
        APPS["Qt6 / Wallet-SDK / Browser-Wallet\nMobile / Explorer / MESCAL-Web"]
    end

    VAULT <-->|"Yatirma / Cekim / Zorunlu Cikis"| SEQ
    SEQ -->|"Parti Ozeti (77 B)"| ANCHOR
    LLMQ -->|"BLS Onayi (KRISTA_L2_*)"| SEQ
    SEQ --> NATIVE
    SEQ --> WASM
    NATIVE <-->|"Host ABI (krx_v1)"| WASM
    NATIVE --> STATE
    WASM --> STATE
    APPS <-->|"JSON-RPC + BIP-340 Schnorr"| L2
```

### 2. L1 Çapalama ve Sıfır-Fork Taahhüt Formatı (77 Byte)

Her L2 parti (batch) özeti, [src/script/standard.h](../../src/script/standard.h#L35) içinde tanımlı `MAX_OP_RETURN_RELAY = 83` byte sınırını aşmayacak şekilde tek bir `TX_NULL_DATA` (`OP_RETURN`) çıktısı olarak L1'e yazılır ve L1 UTXO setine sıfır kalıcı yük ekler:

| Alan | Boyut | Açıklama |
| :--- | :---: | :--- |
| `magic` | 4 B | Sabit ASCII `"KTL2"` (`0x4b544c32`) |
| `version` | 1 B | Taahhüt protokol sürümü (`0x01`) |
| `batch_id` | 4 B | Monotonik artan `uint32_t` (little-endian) parti numarası |
| `state_root` | 32 B | L2 Sparse Merkle Ağacı durum kökü (`SHA256d`) |
| `batch_txs_root` | 32 B | Parti içindeki L2 işlemlerinin Merkle kökü ve veri erişilebilirliği taahhüdü |
| `l1_anchor_height` | 4 B | İşlenen son L1 deposit / zorunlu-dahil-etme blok yüksekliği (`uint32_t` LE) |
| **Toplam** | **77 B** | **`77 B <= 83 B` (`MAX_OP_RETURN_RELAY`), L1 fork gerektirmez** |

- **Sıklık:** L2 iç blokları yaklaşık `2` saniyede bir üretilir; her ~`10` L1 bloğunda (~`5` dakika) veya parti doluluk eşiğinde tek bir 77 byte çapa L1'e yazılır.

### 3. LLMQ BLS12-381 Onayı ve Domain Ayrımı

- Aktif `KTIP-0014` LLMQ masternode kurulları (`floor(2N/3)+1`, dinamik `5 -> 9 -> 11 -> 15` üye), L2 checkpoint'lerini ve köprü çekim partilerini `CQuorumSignature::FORMAT_COMPACT_AGG_BLS` (`0x02`, 99 byte O(1) toplu imza, [src/llmq.h](../../src/llmq.h)) ile imzalar.
- [src/crypto/bls.h](../../src/crypto/bls.h#L21-L33) içindeki mevcut `BLSDomain` alanlarıyla (özellikle `LLMQ_BLOCK` ve `LLMQ_TREASURY`) imza tekrarını/çakışmasını önlemek için KRX-L2 kesinlikle ayrık Domain Separation Tag (DST) değerleri tanımlar:
  - `KRISTA_L2_CHECKPOINT_V1` — L2 durum kökü checkpoint onayları.
  - `KRISTA_L2_BRIDGE_PEGOUT_V1` — L1 Taproot köprü kasası çıkış onayları.
- Faz A ve Faz B'de bu onaylar yalnızca L2 P2P katmanında ve L1 kasa harcamalarında kullanılır; L1 blok doğrulama konsensüsü değişmez.

### 4. Güven-Minimize L1 ↔ L2 Köprüsü (`KRISTA` ↔ `L2-KRISTA`)

Köprü tasarımı, [KTIP-0013](./KTIP-0013_Trustless_Shared_Masternodes_TR.md) içindeki Taproot kasa desenini yeniden kullanır:

1. **L1 → L2 Yatırma (Deposit):** Kullanıcı `KRISTA` tutarını aktif Taproot köprü kasasına (`kt1p...`) gönderip L2 alıcı anahtarını (veya aynı `x-only` BIP-340 Schnorr anahtarını) işaretler. `lag-1` `"KTLQ"` kesinliği (`2` L1 bloğu ≈ `60` sn) sonrasında `krista-l2d` bakiyeyi `1:1` olarak `L2-KRISTA` hesabına işler.
2. **L2 → L1 İşbirlikçi Çekim (Cooperative Peg-Out):** Kullanıcı L2'de `BridgeBurn` imzalar. LLMQ/MuSig2 eşiği Taproot key-path üzerinden toplu (batched) L1 ödemesi yapar (yüksek gizlilik, düşük L1 ücreti). Çekimler dönem bazlı hız limiti (circuit breaker) ile korunur.
3. **Zorunlu Dahil Etme (Sansür Direnci):** L2 sequencer bir işlemi veya çekimi sansürlerse kullanıcı L1'de zorunlu-dahil-etme işaret işlemi yayınlar. Bu işlemi `N` L1 bloğu içinde dahil etmeyen sonraki L2 partisi dürüst doğrulayıcılar tarafından geçersiz sayılır.
4. **İzinsiz Acil Çıkış (Escape Hatch):** Köprü operatörleri tamamen çevrimdışı kalırsa, `OP_CHECKSEQUENCEVERIFY` (`CSV`) + `OP_CHECKTEMPLATEVERIFY` (`OP_CTV`) korumalı Taproot script-path dalı güvenlik süresi (önerilen varsayılan: `20.160` L1 bloğu ≈ `7` gün) sonunda kullanıcıların L1 fonlarını operatör izni olmadan geri almasına imkân tanır.

### 5. Native Token Standartları (Faz A — Host Ön-Derlemeleri)

Tüm bakiyeler ve arz limitleri **128-bit işaretsiz tamsayı (`uint128`)** sabit noktalı aritmetikle tutulur. Durum muhasebesinde kayan nokta (`float`/`double`) kesinlikle yasaktır.

#### 5.1. Deterministik `TokenID`

```text
TokenID = SHA256("KRISTA_KRC_V1" || standard_type || creator_pubkey32 || creator_nonce_u64 || ticker_bytes)
```

#### 5.2. Desteklenen Native Standartlar

- **`KRC-20` (Değiştirilebilir Token):**
  - Parametreler: `name` (`<= 64 B`), `symbol` (`2–12` ASCII byte), `decimals` (`0–18`), `max_supply` (`uint128`; sınırsız arz yalnızca açık `FLAG_UNCAPPED` bayrağıyla), `flags` (`MINTABLE`, `BURNABLE`, `PAUSABLE`, `FREEZABLE`, `HAS_WASM_HOOK`, `FLAG_UNCAPPED`), opsiyonel `admin_pubkey` (`RenounceAdmin` ile `0x00..00` yapılarak kalıcı olarak değiştirilemez hale getirilebilir) ve opsiyonel `hook_contract_id` (Faz B WASM hook).
  - İşlemler: `CreateToken`, `Transfer`, `Approve`, `TransferFrom`, `Mint`, `Burn`, `FreezeAccount`, `SetMetadataHash`, `RenounceAdmin`.
- **`KRC-721` (NFT):**
  - Benzersiz `token_index` (`uint64`), içerik/metadata özeti (`SHA256` veya IPFS CID) ve protokol düzeyinde `royalty_bps` (`0–1000` baz puan, yani `%0–%10`).
- **`KRC-1155` (Yarı-Değiştirilebilir / RWA / Oyun Varlıkları):**
  - Tek `TokenID` altında çoklu sınıf (`class_id` → `uint128` bakiye) ve atomik toplu transfer (`BatchTransfer`).

### 6. Deterministik WASM-Lite Motoru (`KRX-WASM v1`, Faz B)

#### 6.1. İzin Verilen ve Yasaklanan WASM Profili

| Kategori | Kural | Gerekçe |
| :--- | :--- | :--- |
| **İzin Verilen** | WASM 1.0 MVP + `sign-extension-ops` + `mutable-globals` + `bulk-memory` | Rust, C++ ve AssemblyScript derleyicileri için yeterli ve tam deterministik |
| **Kesin Yasak** | `f32`, `f64` (tüm kayan nokta komutları) | CPU mimarileri arası `NaN` bit-patern ayrışmasını engeller |
| **Kesin Yasak** | `SIMD` (`v128`), `relaxed-simd`, `threads/atomics`, `WASI`, `reference-types`, `GC`, `tail-call` | Donanım/zamanlama bağımlılıklarını, sistem çağrılarını ve JIT karmaşıklığını kaldırır |
| **Yürütme Motoru** | C++17 doğrusal zamanlı doğrulayıcı + yakıt sayaçlı interpreter (veya sınırlı single-pass AOT) | JIT derleme bombası DoS saldırılarını önler |

#### 6.2. Kaynak ve Güvenlik Limitleri (Taslak Varsayılanlar)

| Parametre | Limit |
| :--- | :---: |
| Maks. sıkıştırılmamış `.wasm` bytecode boyutu | `256 KiB` |
| Maks. doğrusal bellek | `64` WASM sayfası (`4 MiB`) |
| Maks. çapraz sözleşme / hook çağrı derinliği | `8` (host reentrancy kilidi varsayılan açık) |
| Maks. işlem başına fuel | `10.000.000` fuel |
| Maks. L2 blok başına fuel | `50.000.000` fuel |
| Maks. depolama anahtar boyutu | `64 B` |
| Maks. depolama değer boyutu | `4 KiB` |

#### 6.3. Dar Host ABI (`krx_v1`)

Sözleşmeler yalnızca aşağıdaki deterministik host fonksiyonlarını içe aktarabilir:
- **Bağlam:** `krx_caller`, `krx_self`, `krx_block_height`, `krx_block_time` (L1 çapa MTP'sinden türetilmiş deterministik zaman), `krx_tx_hash`, `krx_gas_remaining`
- **Durum Depolama:** `krx_storage_get`, `krx_storage_set`, `krx_storage_del`
- **Native Token Köprüsü:** `krx_token_balance`, `krx_token_transfer`, `krx_token_mint`, `krx_token_burn` (yetki kontrolü host katmanında zorunlu)
- **Host Hızlandırmalı Kriptografi:** `krx_sha256`, `krx_blake2b`, `krx_verify_schnorr_bip340`, `krx_verify_bls12_381` (WASM içinde değil doğrudan C++17 hostta çalışır)
- **Olaylar ve Çağrı:** `krx_emit_event`, `krx_call_contract` (kalan fuel aktarımı, `<= 8` derinlik ve reentrancy korumasıyla)

### 7. Ücret Ekonomisi ve State-Bloat Önlemleri

- **Yeni Coin / Sıfır Enflasyon:** Tüm L2 gas, token oluşturma ücreti ve depolama depozitoları **1:1 L1'den köprülenmiş `KRISTA`** ile ödenir.
- **Ücret Dağılımı:**
  - **`%50`** → L2 Sequencer / Blok Üretici (L1 `OP_RETURN` çapa masrafı ve işlem maliyeti dahil).
  - **`%30`** → LLMQ Doğrulayıcı ve Köprü Onaylayıcı havuzu (`KTIP-0014`/`KTIP-0016` Masternode sahiplerine sürdürülebilir ek gelir).
  - **`%20`** → Protokol Yakımı (L1 `KTBRN` yakım politikasıyla uyumlu).
- **Spam ve Şişme Koruması:**
  - Sabit **`10 KRISTA`** `CreateToken` ücreti (sahte/spam token üretimini caydırır).
  - Sözleşme depolama slotları ve metadata kayıtları için **iade edilebilir bayt bazlı depolama depozitosu** (slot silindiğinde otomatik iade edilir).

### 8. Güvenlik Tehdit Modeli ve Karşı Önlemler

| Tehdit | Karşı Önlem |
| :--- | :--- |
| **Çapraz Platform Non-Determinizm / State Fork** | Float/SIMD/thread/WASI statik reddi; yalnızca `uint128` muhasebe; `x86_64` vs `ARM64` determinizm fuzz testleri |
| **JIT Bombası / Gas Tüketimi DoS** | Doğrusal zamanlı `O(n)` doğrulayıcı + komut bazlı fuel ölçümü + `256 KiB` / `4 MiB` / derinlik `<= 8` limitleri |
| **Köprü Fon Güvenliği / Boşaltma Riski** | `floor(2N/3)+1` LLMQ BLS12-381 + Taproot `MuSig2` + dönemlik çekim hız limiti + `CSV`/`OP_CTV` acil çıkış |
| **Sequencer Sansürü** | L1 zorunlu-dahil-etme kuyruğu + planlanan masternode rotasyonlu sequencer seçimi |
| **Token Spam'i / Durum Şişmesi** | `10 KRISTA` `CreateToken` ücreti + iade edilebilir bayt bazlı depozito + cüzdanlarda kanonik `TokenID` gösterimi |

### 9. Aşamalı Uygulama Yol Haritası

1. **Faz A — MVP Native Token L2 (`krista-l2d` C++17, Sıfır L1 Fork):**
   - `SQLite3` + Sparse Merkle state DB, native `KRC-20` / `KRC-721` / `KRC-1155` ön-derlemeleri, 77 byte `OP_RETURN` L1 çapalama, LLMQ Taproot köprüsü (`KRISTA` ↔ `L2-KRISTA`) ve `Qt6` Token Studio / `KristaTech-Wallet-SDK` / `Browser-Wallet` / `Light-Wallet` / `Mobile-Wallet` / `MESCAL-Web` / `Explorer` entegrasyonu.
2. **Faz B — Programlanabilir Sözleşmeler (`KRX-WASM v1`):**
   - C++17 deterministik WASM-Lite doğrulayıcı ve yakıt sayaçlı interpreter, `krx_v1` Host ABI, token transfer hook'ları, tekrarlanabilir derleme şablonları, Rust/C++/AssemblyScript SDK'ları ve `krx-cli`.
3. **Faz C — Merkeziyetsiz Sequencer ve Kriptografik Doğrulama:**
   - İzinsiz (permissionless) sequencer rotasyonu, anlaşmazlık/sahtekârlık kanıtı (fraud proof) veya ZK durum geçiş doğrulaması ve gerekirse köprü kanıtlarının doğrudan L1 soft-fork ile doğrulanması.

---

## Geriye Dönük Uyumluluk

- **Faz A ve Faz B, L1 üzerinde SIFIR konsensüs değişikliği gerektirir.** `KristaTech Core v2.6.0.0` (`PROTOCOL_VERSION = 71013`), genesis bloğu, `pszTimestamp`, `rewarddb` ve mevcut canlı düğümler hard-fork veya zincir sıfırlaması olmadan çalışmaya devam eder.
- Eski L1 düğümleri 77 byte'lık `KTL2` çapa çıktılarını standart `TX_NULL_DATA` (`OP_RETURN`) çıktısı (`77 B <= 83 B`) olarak doğrular.
- `KTIP-0013` Taproot/`OP_CTV`/`MuSig2` köprü kasası işlemleri [src/script/standard.h](../../src/script/standard.h#L48) içindeki `MANDATORY_SCRIPT_VERIFY_FLAGS` altında hâlihazırda zorunlu olan kuralları kullanır.

---

## Referans Uygulama

- **Durum:** `Draft` — henüz `src/` konsensüs değişikliği veya L2 daemon kodu yazılmamıştır.
- **Planlanan Depo:** KristaTech Core'un Zero-OpenSSL primitiflerini (`secp256k1`, `blst`, `SQLite3`, `SHA256d`) yeniden kullanan bağımsız C++17 `krista-l2d` daemon'u.
- **Referans Alınan L1 Primitifleri ve Belgeler:**
  - [src/script/standard.h](../../src/script/standard.h) (`MAX_OP_RETURN_RELAY = 83`, `MANDATORY_SCRIPT_VERIFY_FLAGS`)
  - [src/llmq.h](../../src/llmq.h) (`CQuorumSignature::FORMAT_COMPACT_AGG_BLS = 0x02`)
  - [src/crypto/bls.h](../../src/crypto/bls.h) (`BLSDomain` alan ayrım etiketleri)
  - [KTIP-0008](./KTIP-0008_MESCAL_TR.md) (durumsuz L1 `MESCAL` sözleşmeleri)
  - [KTIP-0013](./KTIP-0013_Trustless_Shared_Masternodes_TR.md) (Taproot / `MuSig2` / `OP_CTV` kasa deseni)
  - [KTIP-0014](./KTIP-0014_Deterministic_Masternodes_TR.md) (KTDIP3 deterministik masternode ve LLMQ)
  - [KTIP-0016](./KTIP-0016_Role_Separation_Simplification_TR.md) (`45/35/20` Model D ekonomisi)
  - [Tokenized_Assets_Study.md](../Tokenized_Assets_Study.md) (önceki tokenizasyon çalışması)
