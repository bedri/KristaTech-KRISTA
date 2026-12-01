# KTIP-0016: Mimari Sadeleştirme ve 3 Katmanlı Rol Ayrımı (`v2.3.0.0`, `PROTOCOL_VERSION = 71008`)

- **KTIP**: 0016
- **Başlık**: Ölü Yükseltme Bayraklarının Temizliği, 3 Katmanlı Rol Ayrımı (`MN / Coin-Lock / Free Entry`), `10 KRISTA` PoW-Lock Kaldırılması ve `50 / 30 / 20` Model D Dağılımı
- **Yazar**: KristaTech Çekirdek Geliştiricileri
- **Durum**: Uygulandı (`v2.3.0.0`, `PROTOCOL_VERSION = 71008`, `MIN_PEER_PROTO_VERSION = 71008`)
- **Tür**: Konsensüs, Protokol ve Mimari Yükseltmesi
- **Tarih**: 2026-12-01
- **Güncellediği Öneriler**: [KTIP-0006](./KTIP-0006_Model_D_TR.md), [KTIP-0009](./KTIP-0009_Miner_Registration_Dual_Track_TR.md) ve [KTIP-0015](./KTIP-0015_Reward_Ledger_TR.md) belgelerinin ilgili maddelerini kısmen günceller

---

## Özet (Abstract)

KTIP-0016, halka açık ağ başlatımı öncesinde **zincir sıfırlaması gerektirmeden** (`Genesis hash`, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` tamamen aynı kalarak) iki aşamalı temiz bir mimari sadeleştirme uygular (`v2.3.0.0`, `PROTOCOL_VERSION = 71008`, `MIN_PEER_PROTO_VERSION = 71008`):

1. **Faz 1 — Ölü Yükseltme Bayrağı Temizliği ve `15 -> 3` Epok Konsolidasyonu:** [src/consensus/params.h](../../src/consensus/params.h), [src/consensus/upgrades.cpp](../../src/consensus/upgrades.cpp) ve [src/chainparams.cpp](../../src/chainparams.cpp) içindeki tarihsel olarak her zaman aktif kalmış `7` eski `Consensus::UpgradeIndex` girdisi kaldırıldı, kalan `15` girdi **`3` temiz epoka** (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`) indirildi ve `12+` kullanılmayan yükseklik/kota/ağırlık alanı temizlenerek konsensüs, P2P, RPC ve Qt arayüzündeki gereksiz dallanma ortadan kaldırıldı.
2. **Faz 2 — Katı 3 Katmanlı Rol Ayrımı ve `50 / 30 / 20` Ödül Dengesi:** Masternode'lar (`4.200 KRISTA`) ADAM madenci komitesinden tamamen ayrıldı ve ara katman olan `10 KRISTA` Fonlu `PoW-Lock` kaldırıldı (`bad-txns-powlock-deprecated`). Ağda birbirinden kesin çizgilerle ayrılmış 3 rol bırakıldı:
   - **Masternode (`4.200 KRISTA`, KTDIP3):** Yalnızca dinamik `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQ imzalama (`floor(2N/3)+1`: `4/5`, `7/9`, `8/11`, `11/15`; `201+` bloklarında 1-blok gecikmeli `"KTLQ"` makbuzu), Pasif MN seçimi (`%10`) ve PoBLS Koordinatörlüğü (`Primary` + `45s` XOR sıralı yedek devir; PoS `%3` Koordinatör payı) görevlerini üstlenir; net Model D ödülünün **`%50`**'sini alır (`%10` Pasif MN + `%40` İmzacı Odaklı LLMQ, artı PoS `%3` Koordinatör payı).
   - **Coin-Lock Madencileri (`250 KRISTA` CLTV, `100+` onaylı girdi, blok başı maks `1` tx, tx başı `1` çıktı):** **`10` koltuklu** ADAM madenci komitesinde **`6`** ayrılmış koltuğa sahiptir (net ödülün **`%18`**'i; Dönem 0'da çözülen koltuk başı `%3,00` = `0,47430000 KRISTA`).
   - **Free Entry Madencileri (`0 KRISTA` HashX11KVS uyarlanabilir `15–19 bit` Mainnet PoW, `20` blok tazelik penceresi, `240` blok kira, `240` tavan, daima açık):** **`10` koltuklu** ADAM madenci komitesinde **`4`** kalıcı izinsiz koltuğa sahiptir (net ödülün **`%12`**'si; çözülen koltuk başı `%3,00` = `0,47430000 KRISTA`).

---

## Motivasyon

KTIP-0016 öncesinde (`v2.2.0.0`), KristaTech kodu `22` `Consensus::UpgradeIndex` girdisi (`7` her zaman aktif ölü bayrak + `15` eski epok) taşıyor ve Masternode'ların hem LLMQ yeter çoğunluğunda hem de `15` koltuklu ADAM madenci komitesinin `8` koltuğunda aynı anda yer aldığı `4` katmanlı bir model çalıştırıyordu; `10 KRISTA` PoW-Lock ise ayrı doğrulama, ayrı zorluk eğrisi ve ayrı Qt kartı üretiyordu.

KTIP-0016, bu katman çakışmalarını çekirdek güvenliğinden taviz vermeden sadeleştirir:
- **Kesinlik ve Madencilik Rollerinin Tam Ayrımı:** Masternode'lar tamamen LLMQ kesinliği ve PoBLS koordinasyonuna odaklanırken, `17` algoritmalı `3` permütasyonlu ADAM işbirlikçi bulmaca çözümü yalnızca MN-dışı madencilere (`Coin-Lock` ve `Free Entry`) aittir.
- **Sade `0 -> 250 -> 4.200 KRISTA` Katılım Merdiveni:** `10 KRISTA` basamağının kaldırılmasıyla sıfır bakiyeli madenci koltukları `2 -> 4`'e, `250 KRISTA` Coin-Lock koltukları `2 -> 6`'ya çıkarıldı; Masternode LLMQ payı `%10 -> %40` yapılarak `4.200 KRISTA` düğümlerin toplam payı (`%50`, artı PoS `%3` Koordinatör) adil biçimde korundu.
- **Korunan Çekirdek Güvenliği:** `17` algoritmalı `3`-permütasyonlu ADAM bulmacası (`4.080` V12 permütasyon), PoS + canlı öz-yenilemeli PoL (`1x–3x`) stake çekirdeği, `45s -> 60s -> 120s` PoBLS zamanlayıcıları, `2/3` BFT LLMQ (`floor(2N/3)+1`), BIP-141/143/144/341 SegWit/Taproot, BIP-324 v2 aktarım, MESCAL akıllı sözleşmeleri, Sentry aktarım topolojisi ve KTIP-0015 `rewarddb` birikimli ödül defteri (`4,20000000 KRISTA` Dönem 0 eşiği) eksiksiz korunur.

---

## Teknik Şartname

### 1. Faz 1: Kaldırılan Yükseltme Kapıları ve Eski Parametreler

- **Konsolide Edilen `Consensus::UpgradeIndex` (`22 -> 15 -> 3` Girdi; [src/consensus/params.h](../../src/consensus/params.h), [src/consensus/upgrades.cpp](../../src/consensus/upgrades.cpp), [src/chainparams.cpp](../../src/chainparams.cpp)):**
  - Önce tarihsel `7` ölü bayrak (`UPGRADE_HARDENING_V1`, `UPGRADE_HARDENING_V2`, `UPGRADE_HARDENING_V3`, `UPGRADE_HARDENING_V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`) kaldırıldı; ardından kalan `15` yükseltme bayrağı Mainnet/Testnet konsensüsünde sıfır sapma ve **zincir sıfırlaması gerektirmeden** **`3` temiz enum** altında birleştirildi (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`, `MAX_NETWORK_UPGRADES`) — ek olarak `12` eski bayrak (`UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, `UPGRADE_POMBL`) enum yapısından çıkarıldı:
  - **`BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE` = `0`):** Temel ağ ve Blok `1`'den (`nHeight >= 1`) doğrudan aktif kalıcı kurallar: SegWit/Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` kompakt bloklar), UTXO Hijyeni (`OP_RETURN <"KTBRN">` sıfır-UTXO yakımı, `240`-blok epok temel hazinesi), Uyarlanabilir Kayıt PoW (`HashX11KVS`, Mainnet `15–19 bit` / Testnet `12–16 bit` / Regtest `8–12 bit`, `20` blok tazelik penceresi, `240` blok kira, tavan `240`), KTDIP3 Deterministik Masternode'lar (`protx`, BLS12-381) ve KTIP-0015 Deterministik Birikimli Ödül Defteri (`rewarddb`).
  - **`UPGRADE_MODELD` (`"ModelD"`, Mainnet, Testnet ve Regtest'te `200`):** PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2, P2PKH blok imzaları, Stake Min Depth v2 (Mainnet `600` onay -> `#601+` canlı PoS; Testnet `30`; Regtest `2`), `10` koltuklu ADAM/PoMBL işbirlikçi madencilik, PoBLS koordinatör devri ve KTIP-0016 Model D (`50/30/20`) ekonomisini tek hibrit geçiş epokunda birleştirir; 1-blok gecikmeli `"KTLQ"` LLMQ makbuzları `IsModelDActive(nHeight - 1)` üzerinden otomatik olarak **`201`**'de devreye girer. Ayrıca Mainnet'te `nAdamQuorumEnforcementHeight = 200` (Testnet/Regtest `0`) ve `nTreasuryGovernanceStartHeight = 200` (Mainnet/Testnet; Regtest `100`) geçerlidir.
  - **`UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NO_ACTIVATION_HEIGHT` = `-1`):** Standart test çerçevesi yer tutucusu.
- **Kaldırılan Alan/Yardımcılar:** `nAdamDualTrackHeight`, `nAdamThresholdBootstrapLimit`, `nAdamCoordWeightV2Height`, `nAdamOpenEntryHeight`, `nLlmqWitnessIsolationHeight`, `IsAdamDualTrackActive`, `IsAdamOpenEntryActive`, `IsLlmqWitnessIsolated`, `ADAM_COORD_WEIGHT_*`, `ADAM_MODELD_MASTERNODE_TRACK_QUOTA`, `ADAM_MODELD_COLLATERALIZED_TRACK_QUOTA`, `ADAM_MODELD_OPEN_POW_TRACK_QUOTA`, `ADAM_MODELD_ZERO_COIN_OPEN_SEATS`, `ADAM_MODELD_MAX_CONSENSUS_THRESHOLD` ve `ADAM_MIN_RELAXED_THRESHOLD_BOOTSTRAP`.

---

### 2. Faz 2: 3 Katmanlı Rol Ayrımı ve Konsensüs Kuralları

#### A. Masternode Katmanı (`4.200 KRISTA`, KTDIP3)
- **ADAM Komitesi Dışlaması:** Aktif Masternode anahtarları (`masternodeKeys`) [src/adam/adam_election.cpp](../../src/adam/adam_election.cpp) içindeki `SelectAdamNodes` akışında `minerPool`'dan çıkarılır; hiçbir zaman `block.vAdamMiners` veya yedek madenci listesinde yer almaz.
- **LLMQ (`%40`) + Pasif MN (`%10`) + PoBLS Koordinatörlüğü (`45s -> 60s -> 120s`):**
  - Dinamik `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQ (`floor(2N/3)+1`: `4/5`, `7/9`, `8/11`, `11/15`) yapısında net ödülün **`%40`**'ı yalnız bir önceki bloğu imzalayan `"KTLQ"` imzacılarına (`IsLlmqReceiptRequired` / `IsModelDActive(nHeight - 1)` ile `201+` bloklarında) `rewarddb` üzerinden eşit (`%40 / N`) ödenir; `GetModelDPassiveMasternodePayee` ise blok başına bir Aktif MN'ye **`%10`** Pasif pay atar.
  - Birincil Koordinatör, `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` ile `ADAM_VRF_KEY_MATURITY = 100` blok olgunluktaki Aktif MN'ler (`vrfMaturedKeys`) arasından tekdüze seçilir (yalnızca `0` MN varsa soğuk başlangıçta madenci havuzuna düşer).
  - `45s` (`ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS`) sonunda devir açıldığında `GetAdamFallbackCoordinatorCandidates`, `>= 2` Aktif MN varsa yalnız Aktif MN'ler arasından XOR sıralı aday listesi üretir (`< 2` MN varsa MN-dışı madencilere düşer).
- **Güncel Zincir-Üstü PoSe Puanlaması ([src/evo/deterministicmns.cpp](../../src/evo/deterministicmns.cpp)):**
  - MN'ler artık `vAdamMiners` içinde yer almadığı için komite/yedek yer değişimlerinden PoSe cezası almaz.
  - Doğrulanmış `"KTLQ"` LLMQ imzacıları (`vVerifiedLlmqSigners`) ve bloğu imzalayan Koordinatör (`signingCoordKey`) **`-5` PoSe** iyileşmesi alır.
  - Yalnızca zincir üstünde yedek tarafından ikame edilen kaçırılmış birincil Koordinatör (`missedPrimaryCoordKey`) **`+5` PoSe** cezası alır (LLMQ imzalamamaya `0` ceza uygulanır; `nPoseReviveCooldownBlocks = 120` Mainnet, `12` Testnet/Regtest).

#### B. `10` Koltuklu ADAM Madenci Komitesi (`6` Coin-Lock + `4` Free Entry)
- **`ADAM_MODELD_MINERS_COUNT = 10`** ([src/consensus/params.h](../../src/consensus/params.h)):
  - **`6` Coin-Lock Koltuğu** (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 6`, `250 KRISTA` CLTV, `100+` onaylı girdi, blok başına en fazla `1` tx, tx başına `1` çıktı; net havuzun **`%18`**'i, çözülen koltuk başı `%3,00` = `0,47430000 KRISTA`).
  - **`4` Free Entry Koltuğu** (`ADAM_MODELD_FREE_TRACK_QUOTA = 4`, `0 KRISTA`, uyarlanabilir `HashX11KVS` `15–19 bit` Mainnet / `12–16` Testnet / `8–12` Regtest, `20` blok tazelik, `240` blok kira, `240` tavan, blok `1`'den itibaren kalıcı açık; net havuzun **`%12`**'si, çözülen koltuk başı `%3,00` = `0,47430000 KRISTA`).
- **Çift Yönlü Taşma, Eşikler ve Bootstrap Tavanı:** Eksik koltuklar çift yönlü taşma (`Coin-Lock <-> Free`) ile `10` koltuğa kadar doldurulur. Komite imza eşiği Mainnet ve Regtest'te **`5`** (Testnet **`3`**), `120s` sonrası her `60s`'de `1` gevşeyerek **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`** tabanına iner. `< 5` Aktif MN varken `ElectQuorumMembers` ([src/llmq.cpp](../../src/llmq.cpp)) yedek Coin-Lock koltuklarını `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` ile sınırlar.

#### C. `10 KRISTA` Fonlu `PoW-Lock` Katmanının Kaldırılması
- `0` değerinden büyük tüm `MatchPoWLockRegistration` çıktıları `CheckTransaction` ([src/consensus/tx_verify.cpp](../../src/consensus/tx_verify.cpp)), `AcceptToMemoryPoolWorker`, `CheckBlock` ve `ConnectBlock` ([src/main.cpp](../../src/main.cpp)) içinde `"bad-txns-powlock-deprecated"` ile koşulsuz reddedilir; `ExtractBlockMinerRegEntries` ([src/adam/adam_registration.cpp](../../src/adam/adam_registration.cpp)), `CreateNewBlock`, `AutoRegisterMiner`, RPC ve Qt Miner Hub kartlarından kaldırılmıştır (`POW_LOCK_*` ve `GetMinerPoWLimit` silinmiştir).
- `MatchPoWLockRegistration` yalnızca `0 KRISTA` Free Entry Zero-Coin PoW kaydı (`IsZeroCoinPoWTransaction`) için korunur.

---

### 3. Yeniden Dengelenen Model D Ödül Dağılımı (`%93` Net Havuzda `50 / 30 / 20`)

Brüt blok ödülünden `%7` durumsuz `240`-blok epok Temel Hazine (`GetBlockBaseTreasurySplit` / `GetEpochBaseTreasuryPayout`) düşüldükten sonra Dönem 0 blok başına **`17,00 KRISTA` Brüt / `15,81 KRISTA` Net** üretir (`2.880` blok/gün, her `259.200` blokta `-%2,15` azalım):

| Pay Sahibi | Net Havuz Oranı | Dönem 0 / Blok (`15,81 KRISTA`) | Dönem 0 / Gün (`2.880` blok) | Ödeme Kanalı (`rewarddb`) |
|---|---|---|---|---|
| **Pasif Masternode** | **`%10,00`** | `1,58100000 KRISTA` | `4.553,28 KRISTA` | `rewarddb` birikimli (`4,20000000 KRISTA` eşik) |
| **İmzacı Odaklı LLMQ** | **`%40,00`** | `6,32400000 KRISTA` (`%40 / N`) | `18.213,12 KRISTA` | `rewarddb` (`"KTLQ"` imzacılara eşit pay) |
| **ADAM `10` Madenci Koltuğu (`6 CL + 4 Free`)** | **`%30,00`** (`%18` CL + `%12` Free) | `4,74300000 KRISTA` (koltuk başı `0,47430000`) | `13.659,84 KRISTA` | `rewarddb` (`!vAdamSolutions[i].empty()`) |
| **Blok Üreticisi (PoW / PoS)** | **`%20,00` + `%100` tx ücretleri** | `3,16200000 KRISTA` (PoS: `%17` Staker `2,68770000` + fee; `%3` Koord. `0,47430000`) | `9.106,56 KRISTA` | PoW `%20` (`vout[0]` katlama) & PoS `%17` anında; PoS Koord. `%3` `rewarddb` |
| **Sahipsiz / Çözülmeyen Paylar** | `%50` Yakım / `%50` Hazine | Değişken | Değişken | `OP_RETURN <"KTBRN">` anında yakım; Hazine `rewarddb` |

> **KTIP-0015 `rewarddb` Parametreleri (Blok `1+` Aktif):** Dönem 0 ödeme eşiği `4,20000000 KRISTA` (`max(0,01, GetBlockValue * 21 / 85)`), `2.880` blokluk (`24s`) hareketsizlik ödemesi (`>= 0,0001 KRISTA`), `259.200` blokluk (`90g`) toz yakım budaması, blok başı en fazla `16` ödeme, 1-blok gecikmeli FIFO.

---

### 4. Ölçülen Kod Yüzeyi Metrikleri (`v2.3.0.0`, `wc -l`)

Güncel `v2.3.0.0` kaynak dosyalarındaki fiilî `wc -l` ölçümlerinin `v2.2.0.0` temel sürümüyle karşılaştırması:

| Bileşen / Dosya | Satır (`wc -l`) | `v2.2.0.0` Temeline Göre Değişim |
|---|---|---|
| [src/adam/](../../src/adam/) (`cache` `558`, `election` `654`, `pos_coord` `132`, `puzzle` `364`, `registration` `1.065`) | **`2.773`** | `-335` satır (`-%10,8`, önceki `3.108`) |
| [src/miner_autoreg.cpp](../../src/miner_autoreg.cpp) | **`573`** | `-68` satır (önceki `641`; PoW-Lock / OpenEntry durumu kaldırıldı) |
| [src/miner.cpp](../../src/miner.cpp) | **`3.022`** | `-34` satır (önceki `3.056`) |
| [src/main.cpp](../../src/main.cpp) | **`5.302`** | `-127` satır (önceki `5.429`) |
| [src/llmq.cpp](../../src/llmq.cpp) | **`1.244`** | `-12` satır (önceki `1.256`) |
| [src/consensus/](../../src/consensus/) (`params.h` `201`, `params.cpp` `36`, `upgrades.cpp` `143`, `tx_verify.cpp` `170`) | **`550`** | `-120` satır (önceki `670`; `22 -> 15 -> 3` birleştirmesiyle `19` eski `UpgradeIndex` bayrağı ve eski yükseklik kapıları temizlendi) |
| [src/evo/deterministicmns.cpp](../../src/evo/deterministicmns.cpp) | **`1.057`** | `+27` satır (önceki `1.030`; birleştirilmiş koordinatör/`KTLQ` PoSe puanlaması) |
| [src/masternode-payments.cpp](../../src/masternode-payments.cpp) | **`1.102`** | `-117` satır (önceki `1.219`; `10/40/30/20` Model D dağılımı ve yükseltme kontrolleri sadeleştirildi) |
| [src/validation_adam.cpp](../../src/validation_adam.cpp) | **`494`** | `-12` satır (önceki `506`; koordinatör yedek çözümü sadeleştirildi) |

---

## Referans Uygulama

- Sürüm ve protokol artışı (`2.3.0.0`, `PROTOCOL_VERSION = 71008`, `MIN_PEER_PROTO_VERSION = 71008`): [configure.ac](../../configure.ac), [src/config/kristatech-config.h](../../src/config/kristatech-config.h), [src/version.h](../../src/version.h).
- Temizlenen yükseltmeler ve parametreler: [src/consensus/params.h](../../src/consensus/params.h), [src/consensus/params.cpp](../../src/consensus/params.cpp), [src/consensus/upgrades.cpp](../../src/consensus/upgrades.cpp), [src/chainparams.cpp](../../src/chainparams.cpp).
- 3 katmanlı seçim ve kayıt: [src/adam.h](../../src/adam.h), [src/adam/adam_election.cpp](../../src/adam/adam_election.cpp), [src/adam/adam_registration.cpp](../../src/adam/adam_registration.cpp), [src/miner_autoreg.cpp](../../src/miner_autoreg.cpp), [src/consensus/tx_verify.cpp](../../src/consensus/tx_verify.cpp), [src/main.cpp](../../src/main.cpp), [src/validation_adam.cpp](../../src/validation_adam.cpp).
- LLMQ, PoSe ve `50 / 30 / 20` ödülleri: [src/llmq.cpp](../../src/llmq.cpp), [src/evo/deterministicmns.cpp](../../src/evo/deterministicmns.cpp), [src/masternode-payments.cpp](../../src/masternode-payments.cpp).
- RPC ve Qt Arayüzü (`MinerHubWidget`, `StatsWidget`, `DashboardWidget`, `MasternodesWidget`, `TopBar`): [src/rpc/mining.cpp](../../src/rpc/mining.cpp), [src/rpc/blockchain.cpp](../../src/rpc/blockchain.cpp), [src/qt/kristatech/minerhubwidget.cpp](../../src/qt/kristatech/minerhubwidget.cpp).
