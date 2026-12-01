# KTIP-0016: Mimari Sadeleştirme ve 3 Katmanlı Rol Ayrımı (`v2.3.0.0`, `PROTOCOL_VERSION = 71008`)

- **KTIP**: 0016
- **Başlık**: Ölü Yükseltme Bayraklarının Temizliği, 3 Katmanlı Rol Ayrımı (`MN / Coin-Lock / Free Entry`), `10 KRISTA` PoW-Lock Kaldırılması ve `50 / 30 / 20` Model D Dağılımı
- **Yazar**: KristaTech Çekirdek Geliştiricileri
- **Durum**: Uygulandı (`v2.3.0.0`, `PROTOCOL_VERSION = 71008`)
- **Tür**: Konsensüs, Protokol ve Mimari Yükseltmesi
- **Tarih**: 2026-12-01
- **Güncellediği Öneriler**: [KTIP-0006](./KTIP-0006_Model_D.md) ve [KTIP-0009](./KTIP-0009_Miner_Registration_Dual_Track.md) belgelerinin ilgili maddelerini kısmen günceller

---

## Özet (Abstract)

KTIP-0016, halka açık ağ başlatımı öncesinde iki aşamalı temiz bir mimari sadeleştirme uygular (`v2.3.0.0`, `PROTOCOL_VERSION = 71008`):

1. **Faz 1 — Ölü Yükseltme Bayrağı ve Eski Dal Temizliği:** [src/consensus/params.h](../../src/consensus/params.h), [src/consensus/upgrades.cpp](../../src/consensus/upgrades.cpp) ve [src/chainparams.cpp](../../src/chainparams.cpp) içindeki tarihsel olarak her zaman aktif kalmış `7` `Consensus::UpgradeIndex` girdisi ile `12+` kullanılmayan yükseklik/kota/ağırlık alanı kaldırılarak konsensüs, P2P, RPC ve Qt arayüzündeki gereksiz dallanma temizlendi.
2. **Faz 2 — Katı 3 Katmanlı Rol Ayrımı ve `50 / 30 / 20` Ödül Dengesi:** Masternode'lar (`4.200 KRISTA`) ADAM madenci komitesinden tamamen ayrıldı ve ara katman olan `10 KRISTA` Fonlu `PoW-Lock` kaldırıldı (`bad-txns-powlock-deprecated`). Ağda birbirinden kesin çizgilerle ayrılmış 3 rol bırakıldı:
   - **Masternode (`4.200 KRISTA`, KTDIP3):** Yalnızca `5 -> 9 -> 11 -> 15` BFT LLMQ imzalama (`"KTLQ"` 1-blok gecikmeli makbuz), Pasif MN seçimi (`%10`) ve PoBLS Koordinatörlüğü (`Primary` + `45s` XOR sıralı yedek devir; PoS `%3` Koordinatör payı) görevlerini üstlenir; net Model D ödülünün **`%50`**'sini alır (`%10` Pasif MN + `%40` İmzacı Odaklı LLMQ).
   - **Coin-Lock Madencileri (`250 KRISTA` CLTV, `100+` onaylı girdi):** **`10` koltuklu** ADAM madenci komitesinde **`6`** ayrılmış koltuğa sahiptir (net ödülün **`%18`**'i; Dönem 0'da çözülen koltuk başı `%3,00` = `0,4743 KRISTA`).
   - **Free Entry Madencileri (`0 KRISTA` HashX11KVS uyarlanabilir `15–19 bit` PoW, `240` tavan):** **`10` koltuklu** ADAM madenci komitesinde **`4`** kalıcı izinsiz koltuğa sahiptir (net ödülün **`%12`**'si; çözülen koltuk başı `%3,00` = `0,4743 KRISTA`).

---

## Motivasyon

KTIP-0016 öncesinde (`v2.2.0.0`), KristaTech kodu `7` adet her zaman aktif yükseltme bayrağı taşıyor ve Masternode'ların hem LLMQ yeter çoğunluğunda hem de `15` koltuklu ADAM madenci komitesinin `8` koltuğunda aynı anda yer aldığı `4` katmanlı bir model çalıştırıyordu; `10 KRISTA` PoW-Lock ise ayrı doğrulama, ayrı zorluk eğrisi ve ayrı Qt kartı üretiyordu.

KTIP-0016, bu katman çakışmalarını çekirdek güvenliğinden taviz vermeden sadeleştirir:
- **Kesinlik ve Madencilik Rollerinin Tam Ayrımı:** Masternode'lar tamamen LLMQ kesinliği ve PoBLS koordinasyonuna odaklanırken, `17` algoritmalı `3` permütasyonlu ADAM işbirlikçi bulmaca çözümü yalnızca MN-dışı madencilere (`Coin-Lock` ve `Free Entry`) aittir.
- **Sade `0 -> 250 -> 4.200 KRISTA` Katılım Merdiveni:** `10 KRISTA` basamağının kaldırılmasıyla sıfır bakiyeli madenci koltukları `2 -> 4`'e, `250 KRISTA` Coin-Lock koltukları `2 -> 6`'ya çıkarıldı; Masternode LLMQ payı `%10 -> %40` yapılarak `4.200 KRISTA` düğümlerin toplam payı (`%50`) adil biçimde korundu.
- **Korunan Çekirdek Güvenliği:** `17` algoritmalı `3`-permütasyonlu ADAM bulmacası (`4.080` V12 permütasyon), PoS + canlı öz-yenilemeli PoL (`1x–3x`) stake çekirdeği, `45s -> 60s -> 120s` PoBLS zamanlayıcıları, `2/3` BFT LLMQ (`floor(2N/3)+1`) ve KTIP-0015 `rewarddb` birikimli ödül defteri (`4,20 KRISTA` eşik) eksiksiz korunur.

---

## Teknik Şartname

### 1. Faz 1: Kaldırılan Yükseltme Kapıları ve Eski Parametreler

- **Kaldırılan ve `15 -> 3` Enums ile Konsolide Edilen `UpgradeIndex` Değerleri ([src/consensus/params.h](../../src/consensus/params.h), [src/consensus/upgrades.cpp](../../src/consensus/upgrades.cpp), [src/chainparams.cpp](../../src/chainparams.cpp)):**
  - Önce tarihsel `7` ölü bayrak (`UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`) kaldırıldı; ardından kalan `15` yükseltme bayrağı Mainnet/Testnet konsensüsünde sıfır sapma ve **zincir sıfırlaması gerektirmeden** **`3` temiz enum** altında birleştirildi (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`, `MAX_NETWORK_UPGRADES`):
  - **`BASE_NETWORK` (`ALWAYS_ACTIVE` = `0`):** Temel ağ ve Blok `1`'den (`nHeight >= 1`) kalıcı aktif kurallar (SegWit/Taproot, UTXO Hijyeni, Uyarlanabilir Kayıt PoW ve KTIP-0015 Ödül Defteri — eski `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`).
  - **`UPGRADE_MODELD` (Mainnet, Testnet ve Regtest'te `200`):** `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, `UPGRADE_POMBL` ve `UPGRADE_MODELD`'yi tek hibrit geçiş epokunda toplar; 1-blok gecikmeli `"KTLQ"` LLMQ makbuzları (`UPGRADE_LLMQ_RECEIPT`) `IsModelDActive(nHeight - 1)` üzerinden otomatik olarak **`201`**'de devreye girer.
  - **`UPGRADE_TESTDUMMY` (`NO_ACTIVATION_HEIGHT` = `-1`):** Test çerçevesi yer tutucusu.
- **Kaldırılan Alan/Yardımcılar:** `nAdamDualTrackHeight`, `nAdamThresholdBootstrapLimit`, `nAdamCoordWeightV2Height`, `nAdamOpenEntryHeight`, `nLlmqWitnessIsolationHeight`, `IsAdamDualTrackActive`, `IsAdamOpenEntryActive`, `IsLlmqWitnessIsolated`, `ADAM_COORD_WEIGHT_*` ve eski `8/2/3/2` kota sabitleri.

---

### 2. Faz 2: 3 Katmanlı Rol Ayrımı ve Konsensüs Kuralları

#### A. Masternode Katmanı (`4.200 KRISTA`, KTDIP3)
- **ADAM Komitesi Dışlaması:** Aktif Masternode anahtarları (`masternodeKeys`) [src/adam/adam_election.cpp](../../src/adam/adam_election.cpp) içindeki `SelectAdamNodes` akışında `minerPool`'dan çıkarılır; hiçbir zaman `block.vAdamMiners` veya yedek madenci listesinde yer almaz.
- **LLMQ (`%40`) + Pasif MN (`%10`) + PoBLS Koordinatörlüğü (`45s -> 60s -> 120s`):**
  - Birincil Koordinatör, `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` ile `ADAM_VRF_KEY_MATURITY = 100` blok olgunluktaki Aktif MN'ler arasından deterministik seçilir (yalnızca `0` MN varsa madenci havuzuna düşer).
  - `45s` (`ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS`) sonunda devir açıldığında `GetAdamFallbackCoordinatorCandidates`, `>= 2` Aktif MN varsa yalnız Aktif MN'ler arasından XOR sıralı aday listesi üretir.
- **Güncel PoSe Puanlaması ([src/evo/deterministicmns.cpp](../../src/evo/deterministicmns.cpp)):**
  - Doğrulanmış `"KTLQ"` LLMQ imzacıları (`vVerifiedLlmqSigners`) ve bloğu imzalayan Koordinatör (`signingCoordKey`) **`-5` PoSe** iyileşmesi alır.
  - Yalnızca zincir üstünde kaçırılmış birincil Koordinatör (`missedPrimaryCoordKey`) **`+5` PoSe** cezası alır (LLMQ imzalamamaya yine `0` ceza uygulanır).

#### B. `10` Koltuklu ADAM Madenci Komitesi (`6` Coin-Lock + `4` Free Entry)
- **`ADAM_MODELD_MINERS_COUNT = 10`** ([src/consensus/params.h](../../src/consensus/params.h)):
  - **`6` Coin-Lock Koltuğu** (`250 KRISTA` CLTV, `100+` onaylı girdi, blok başına en fazla `1` tx).
  - **`4` Free Entry Koltuğu** (`0 KRISTA` uyarlanabilir `15–19 bit` `HashX11KVS` PoW, `240` tavan, blok `1`'den itibaren kalıcı açık).
  - Eksik koltuklar çift yönlü taşma (`Coin-Lock <-> Free`) ile doldurulur. Komite imza eşiği Mainnet ve Regtest'te **`5`** (Testnet **`3`**), `120s` sonrası her `60s`'de `1` gevşeyerek **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`** tabanına iner.
- **`10 KRISTA` PoW-Lock Kaldırılması:** `0` değerinden büyük tüm `MatchPoWLockRegistration` çıktıları `CheckTransaction` ([src/consensus/tx_verify.cpp](../../src/consensus/tx_verify.cpp)), mempool, `CheckBlock` ve `ConnectBlock` ([src/main.cpp](../../src/main.cpp)) içinde `"bad-txns-powlock-deprecated"` ile reddedilir.

---

### 3. Yeniden Dengelenen Model D Ödül Dağılımı (`%93` Net Havuzda `50 / 30 / 20`)

Brüt blok ödülünden `%7` durumsuz Temel Hazine (`GetBlockBaseTreasurySplit`) düşüldükten sonra:

| Pay Sahibi | Net Havuz Oranı | Dönem 0 Tutarı (`15,81 KRISTA`) | Ödeme Kanalı (`rewarddb`) |
|---|---|---|---|
| **Pasif Masternode** | **`%10,00`** | `1,58100000 KRISTA` | `rewarddb` birikimli (`4,20 KRISTA` eşik) |
| **İmzacı Odaklı LLMQ** | **`%40,00`** | `6,32400000 KRISTA` (`%40 / N`) | `rewarddb` (`"KTLQ"` imzacılara eşit pay) |
| **ADAM `10` Madenci Koltuğu (`6 CL + 4 Free`)** | **`%30,00`** (`%18` CL + `%12` Free) | `4,74300000 KRISTA` (koltuk başı `0,4743`) | `rewarddb` (yalnız çözülen koltuklar) |
| **Blok Üreticisi (PoW / PoS)** | **`%20,00` + tx ücretleri** | `3,16200000 KRISTA` (PoS: `%17` Staker + fee; `%3` Koord.) | PoW `%20` / PoS `%17` anında; PoS Koord. `%3` `rewarddb` |
| **Sahipsiz / Çözülmeyen Paylar** | `%50` Yakım / `%50` Hazine | Değişken | `OP_RETURN <"KTBRN">` anında yakım; Hazine `rewarddb` |

---

### 4. Ölçülen Kod Yüzeyi Metrikleri (`v2.3.0.0`, `wc -l`)

- `src/adam/` toplam: **`2.773`** satır (`adam_cache.cpp` `558`, `adam_election.cpp` `654`, `adam_pos_coord.cpp` `132`, `adam_puzzle.cpp` `364`, `adam_registration.cpp` `1.065`; `v2.2.0.0`'daki `3.108` satıra göre **`-335` satır / `-%10,8`**).
- `src/miner_autoreg.cpp`: **`573`** satır (`-60`), `src/miner.cpp`: **`3.024`** (`-32`), `src/main.cpp`: **`5.304`** (`-61`), `src/llmq.cpp`: **`1.244`** (`-12`), `src/consensus/`: `params.h` (`209`), `params.cpp` (`36`), `upgrades.cpp` (`192`), `tx_verify.cpp` (`170`).
