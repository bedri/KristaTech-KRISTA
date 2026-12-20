# KristaTech (KRISTA) Tokenomics Study & Design Proposal

**Protokol Şartnamesi:** KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`)  
**Yetkili KTIP Belgeleri:** [KTIP-0006](./ktips/KTIP-0006_Model_D_TR.md), [KTIP-0014](./ktips/KTIP-0014_Deterministic_Masternodes_TR.md), [KTIP-0015](./ktips/KTIP-0015_Reward_Ledger_TR.md), [KTIP-0016](./ktips/KTIP-0016_Role_Separation_Simplification_TR.md)

Bu çalışma, KristaTech (KRISTA) blokzincirinin finansal sürdürülebilirliğini, güvenlik teşviklerini ve piyasa itibarını (reputation) maksimize etmek amacıyla hazırlanmış kapsamlı bir **Tokenomics (Token Ekonomisi)** teknik şartnamesidir.

Erken kod şablonlarında yer alan geçici (dummy) değerler yerine, arzı deterministik `128`-bit tamsayı aritmetiğiyle sınırlayan, enflasyonu dizginleyen, **KTIP-0015** birikimli ödül defterini (`rewarddb`) **KTIP-0016** katı `3` katmanlı rol ayrımıyla (`0 -> 250 -> 4.200 KRISTA`) birleştiren ve Masternode'lar, ADAM işbirlikçi madenciler ve blok üreticileri arasında dengeli **`45 / 35 / 20` Model D** ödül dağılımı kuran emisyon programı uygulanmaktadır. Tüm güncellemeler Genesis hash, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` değerlerini sıfır zincir sıfırlamasıyla korur.

---

## 1. Mevcut Durum ve Enflasyon Riski Analizi

Orijinal (dummy) yapıda 30 saniyelik blok süresiyle yılda yaklaşık **1.051.200 blok** kazılmaktaydı.
* **İlk 5 ay (400.000 blok):** Dolaşımdaki arz hızla 5M (premine) + 50M (madencilik) = **55.000.000 KRISTA** seviyesine ulaşmaktaydı.
* **Sonrasında:** Yılda **105.120.000 KRISTA** sabit emisyonla sınırsız enflasyon üretilmekteydi.
* **Ödül Dağılımı:** Ödüllerin %95'i masternodelara, sadece %5'i madencilere/stakerlara gitmekteydi.

### Riskler:
1. **Aşırı Satış Baskısı (Sell Pressure):** Ödüllerin %95'inin masternodelara gitmesi, sürekli piyasaya coin satma eğilimi olan operatörler nedeniyle fiyatta ezici bir düşüş baskısı yaratır.
2. **Güvensiz Kazım/Stake Altyapısı:** Sadece %5 ödül payı alan madenciler (PoW) ve stakerlar (PoS), ağda kalmak için yeterli ekonomik teşvike sahip olamazlar. Bu durum blok üretim kararlılığını ve güvenliğini zayıflatır.
3. **İtibar Kaybı:** Sınırsız veya çok yüksek arz limitleri, coinin "değer saklama aracı" (store of value) kimliğini yok eder.

---

## 2. Global Standartlar ve Karşılaştırma (Bitcoin ve Diğerleri)

| Kripto Para | Konsensüs | Maksimum Arz (Hard Cap) | Emisyon Azalma Modeli | Masternode / Staking Payı |
| :--- | :---: | :---: | :---: | :---: |
| **Bitcoin (BTC)** | PoW | 21.000.000 BTC | Her 4 yılda bir %50 azalma (Halving) | Yok |
| **Dash (DASH)** | PoW/Masternode | ~18.900.000 DASH | Her yıl %7.14 azalma (Decay) | %47.5 MN / %47.5 Miner / %5 Hazine |
| **KRISTATECH (KRISTA)** | PoW/PoS Hibrit (ADAM/Model D `v2.6.0.0`) | 210.000.000 KRISTA | Her ~90 günde bir %2,15 azalma (Decay) | Seçenek A Model D (`UPGRADE_MODELD`, KTIP-0016 `45/35/20`): `M >= 25` kararlı durumda %45 MN Altyapısı (`%10` Pasif MN + `%35` İmzacı-Odaklı LLMQ; `M < 25` iken `%35 * max(1, M) / 25` ölçeklenip artan pay 1:1 ADAM'a aktarılır) / %35 10 Koltuklu ADAM Madenciler (`5` Coin-Lock [`%17,5`] + `5` Free Entry [`%17,5`], koltuk başı `%3,50`) / %20 Üretici (PoW `%20`; PoS `%17` Staker + `%3` Koordinatör) |

---

## 3. KristaTech (`v2.6.0.0`) Tokenomics ve Model D Şartnamesi

KRISTA'nın hem kesinlik altyapısını (Masternode) hem de aktif blok güvenliğini (PoW/PoS ve ADAM işbirlikçi madencilik) maksimum düzeyde koruması ve **itibarlı (reputable) bir dijital varlık** olarak kalması için protokol aşağıdaki mimariyi zorunlu kılar:

### 3.1. Sınırlı Maksimum Arz (Hard Cap)
* **Hard Cap:** **210.000.000 (210 Milyon) KRISTA**
* **Premine:** **0 KRISTA** (Premine Yok — Genesis ve Blok 1 `0 KRISTA` üretir)
* **Madencilik/Staking Yoluyla Dağıtılacak Arz:** **210.000.000 KRISTA** (%100, asimptotik yakınsama ~`204,95M` KRISTA)

### 3.2. Üç Aylık Emisyon Azalması (Blok 2'den İtibaren Decay Modeli)
Emisyon programı, Blok 2'den itibaren tekdüze **17 KRISTA** ile başlar (Blok 0–1 `0 KRISTA` üretir) ve her ~90 günde / `259.200` blokta bir (`period = (nHeight - 2) / 259200`) **%2,15 üç aylık azalma** (decay) uygular. Geçici bootstrap basamaklarının kaldırılması ani arz uçurumu şoklarını ortadan kaldırırken, `4.200 KRISTA` masternode oluşumu için yeterli erken likidite sağlar ve ödül ömrünü 45+ yıl boyunca sürdürür.

### 3.3. KTIP-0016 Model D (`45 / 35 / 20`) ve Katı 3 Katmanlı Rol Ayrımı
Blok ödülü dağılımı, KTIP-0016 Model D hibrit bölüşüm kuralları kapsamında deterministik BFT kesinliğini, izinsiz ADAM işbirlikçi madenciliğini ve PoW/PoS blok üretimini dengeler:

* **Blok 2 - 199 (`BASE_NETWORK` Altında Klasik PoW Dönem 0 Başlangıcı):** `BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0`), Blok `1`'den itibaren kalıcı aktif kuralları (`nHeight >= 1`: SegWit/Taproot, UTXO Hijyeni sıfır-UTXO `OP_RETURN <"KTBRN">` yakımı ve `240`-blokluk dönemlik temel hazine, Uyarlanabilir Kayıt PoW `HashX11KVS`, KTDIP3 `v3` Deterministik Masternode'lar + KTIP-0013 Emanetsiz Paylaşımlı MN [`OP_CTV`, `MuSig2`, `shmnoffer 71011`, `shmnjoin`/`shmnocancel 71013`] ve KTIP-0015 `rewarddb`) uygular. Klasik PoW madencileri ilk coin dağılımını ve kazım gücünü başlatmak için `%93` net havuzun **%100**'ünü (`%7` Temel Hazine sonrası `15,81000000 KRISTA`) alır.
* **Blok 200+ (Birleşik `UPGRADE_MODELD` ve KTIP-0016 `45 / 35 / 20` Aktivasyonu):** `UPGRADE_MODELD` (`"ModelD"`), Mainnet, Testnet ve Regtest üzerinde tekdüze biçimde **`200`** yüksekliğinde (`nAdamQuorumEnforcementHeight = 200` ve `nTreasuryGovernanceStartHeight = 200` ile birlikte) devreye girer; PoS/PoL `v12`, `BIP65` CLTV, Zaman Protokolü v2, P2PKH blok imzaları, Stake Min Depth v2 (`Mainnet` `600` onay -> Blok 2 ilk coinbase'den PoS `#602+` bloklarda; `Testnet` `30` onay; `Regtest` `2` onay), En İyi Çekirdek PoS taraması (`STAKE_SCAN_BATCH_SIZE = 256`, `MAX_BEST_STAKE_CANDIDATES = 4`) & `ThreadPoSCoordAuction` (`800 ms`, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2.500 ms`), `10` koltuklu ADAM/PoMBL işbirlikçi madenciliği, PoBLS koordinatör devri ve KTIP-0016 Model D ekonomisini (`M < 25` LLMQ ölçeklemeli) tek epokta toplar. 1-blok gecikmeli `"KTLQ"` LLMQ yeter çoğunluk makbuzları Mainnet'te **`202+`** (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`), Testnet/Regtest'te **`201+`** (`UPGRADE_MODELD + 1`, `IsModelDActive(nHeight - 1)`) yüksekliğinde etkinleşir.

Sabit **`%7`** durumsuz `240`-blokluk dönemlik Temel Geliştirici Hazinesi (Dönem 0'da `1,19000000 KRISTA`/blok) düşüldükten sonra, **`%93`** net dağıtılabilir havuz (Dönem 0'da **`15,81000000 KRISTA`/blok**; `2.880` blok/gün üzerinden **`45.532,80 KRISTA`/gün**) aşağıdaki gibi paylaşılır:

| Pay Sahibi | `%93` Net Havuz Payı | Dönem 0 / Blok (`15,81 KRISTA` Net) | Dönem 0 / Gün (`2.880` Blok) | Yerleşim Kanalı (`rewarddb` / Anlık) |
| :--- | :---: | :---: | :---: | :--- |
| **Pasif Masternode** | **`%10,00`** | `1,58100000 KRISTA` | `4.553,28 KRISTA` | `rewarddb` içinde birikir (`4,20 KRISTA` eşik) |
| **İmzacı-Odaklı LLMQ Yeter Çoğunluğu** | $M \ge 25$ kararlı durumda **`%35,00`** (`"KTLQ"` imzacısı başı `%35 / N`; $M < 25$ iken `%35 * max(1, M) / 25` ölçeklenip artan pay 1:1 ADAM'a aktarılır) | `5,53350000 KRISTA` | `15.936,48 KRISTA` | `rewarddb` içinde birikir (dinamik `5 -> 9 -> 11 -> 15`, `floor(2N/3)+1`) |
| **ADAM Madenci Komitesi (`10` Koltuk)** | **`%35,00`** (`%17,5` CL + `%17,5` Free) | `5,53350000 KRISTA` (koltuk başı `0,55335000`) | `15.936,48 KRISTA` | `rewarddb` içinde birikir (çözülen koltuk başı `%3,50`) |
| **Blok Üreticisi (PoW / PoS)** | **`%20,00`** + `%100` işlem ücretleri | `3,16200000 KRISTA` *(PoS: `%17` `2,6877` Staker + fee; `%3` `0,4743` Koord.)* | `9.106,56 KRISTA` *(PoS: `7.740,576` Staker + `1.365,984` Koord.)* | PoW `%20` (`vout[0]`) ve PoS `%17` anında; PoS Koord. `%3` `rewarddb` içinde birikir |
| **Sahipsiz LLMQ / Madenci Koltukları** | `%50` Yakım / `%50` Hazine | Değişken | Değişken | `%50` anlık `OP_RETURN <"KTBRN">` yakımı; `%50` Birikimli Hazine (`rewarddb`) |

**Katı 3 Katmanlı Rol Ayrımı (`0 -> 250 -> 4.200 KRISTA`):**
1. **Masternode'lar (`4.200 KRISTA`, KTDIP3):** ADAM madenci komitesinden kesin olarak dışlanır (`SelectAdamNodes`, `masternodeKeys` anahtarlarını `minerPool`'dan çıkarır). Masternode'lar yalnızca şu görevleri yerine getirir: dinamik `5 -> 9 -> 11 -> 15` BLS12-381 LLMQ BFT imzalama (`4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`, 1-blok gecikmeli `"KTLQ"` makbuzu, `%35` net havuz yalnız imzacılara), Pasif MN seçimi (`%10`) ve PoBLS Koordinatörlüğü (`Primary` olgunlaşmış Aktif MN'ler arasından `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` ile tekdüze seçilir; `>= 2` MN varsa `45s` sonunda `GetAdamFallbackCoordinatorCandidates` Aktif MN'ler üzerinden XOR sıralı yedek devri yürütür; PoS Koordinatör payı `%3`). Zincir üstü PoSe puanlamasında doğrulanmış `"KTLQ"` imzacıları ve imzalayan aktif Koordinatör **`-5` iyileşme** alırken, YALNIZ zincir üstünde yerine geçilen kaçırılmış birincil Koordinatör **`+5` ceza** alır ve LLMQ imzalamayanlara **`0` ceza** uygulanır (`nPoseReviveCooldownBlocks = 120`).
2. **Coin-Lock Madencileri (`250 KRISTA` CLTV, `100+` onaylı girdi, blok başı maks. `1` tx, tx başı `1` çıktı):** **`10` koltuklu** ADAM madenci komitesinde **`5` ayrılmış koltuğa** (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`) sahiptir (net havuzun **`%17,50`**'i = `5 * %3,50` = Dönem 0'da blok başı `2,76675000 KRISTA`, çözülen koltuk başı `0,55335000 KRISTA`).
3. **Free Entry Madencileri (`0 KRISTA`, uyarlanabilir `HashX11KVS` Mainnet `15–19 bit` / Testnet `12–16` / Regtest `8–12` PoW, `20` blok tazelik penceresi, `240` blok kiralama süresi, 150 tavan, Blok 1'den itibaren kalıcı açık):** **`10` koltuklu** ADAM madenci komitesinde **`5` kalıcı izinsiz koltuğa** (`ADAM_MODELD_FREE_TRACK_QUOTA = 5`) sahiptir (net havuzun **`%17,50`**'si = `5 * %3,50` = Dönem 0'da blok başı `2,76675000 KRISTA`, çözülen koltuk başı `0,55335000 KRISTA`).
* **Çift Yönlü Taşma, Eşikler ve Eski Katmanın Kaldırılması:** `ADAM_MODELD_MINERS_COUNT = 10` (`5` Coin-Lock + `5` Free Entry, `10` koltuğa kadar çift yönlü taşma ile). Komite imza eşiği Mainnet ve Regtest'te `nAdamThresholdModelD = 5` (Testnet'te `3`) olup `120s` sonrasında her `60s`'de `1` gevşeyerek `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3` tabanına iner. LLMQ başlangıç yedeği sırasında (`< 5` MN), yedek Coin-Lock koltukları `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` ile sınırlandırılır. Eski **`10 KRISTA` Fonlu `PoW-Lock`** katmanı kaldırılmış olup koşulsuz olarak `"bad-txns-powlock-deprecated"` hatasıyla reddedilir.

> [!NOTE]
> Model D (`UPGRADE_MODELD`) ve KTIP-0016 altında **Eşit Emeğe Eşit Kazanç** ilkesi tüm `10` ADAM madenci komitesi koltuğuna (`5` Coin-Lock ve `5` Free Entry) aynı payı verir (`%35 / 10 = %3,50` = Dönem 0'da `0,55335000 KRISTA`), canlı kilit koruyan `PoL (1x–3x)` yenilemesini destekler, işlem ücretlerinin `%100`'ünü simetrik biçimde blok üreticisine/staker'a öder ve ertelenen payları KTIP-0015 `rewarddb` üzerinden (`4,20000000 KRISTA` Dönem 0 ödeme eşiği) temiz biçimde dağıtır. Madenci/Staker payı hiçbir zaman `%0`'a düşmez.

### 3.4. Sabit Masternode Teminatı
Ağ güvenliği, deterministik kesinlik katılımı ve sunucu ROI oranlarını en dengeli seviyede tutmak amacıyla masternode teminatı KTDIP3 (`protx`, BLS12-381) kapsamında 1. bloktan itibaren sabit **4.200 KRISTA** olarak kilitlenmiştir. Bu durum, BFT LLMQ yeter çoğunlukları için gereken `5 -> 9 -> 11 -> 15` aktif masternode'un (`20+` düğüm ölçeği) dolaşımdaki arz tarafından kolayca karşılanmasını sağlar.

### 3.5. Birleştirilmiş `Consensus::UpgradeIndex` Mimarisi (`v2.6.0.0`)
`v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) sürümünde konsensüs yükseltmeleri [src/consensus/params.h](../src/consensus/params.h) içinde **`3` kanonik enum girdisinde** tutulur:

| `UpgradeIndex` | Ad | Aktivasyon Yüksekliği (Mainnet / Testnet / Regtest) | Kapsam |
| :--- | :--- | :---: | :--- |
| `BASE_NETWORK` | `"Base"` | `ALWAYS_ACTIVE (0)` | Temel ağ ve Blok `1`'den kalıcı kurallar (`nHeight >= 1` doğrudan): SegWit/Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` compact blocks), UTXO Hijyeni (`OP_RETURN <"KTBRN">` sıfır-UTXO yakımı, `240`-blokluk dönemlik temel hazine), Uyarlanabilir Kayıt PoW (`HashX11KVS`), KTDIP3 `v3` Deterministik Masternode'lar + KTIP-0013 (`OP_CTV`, `MuSig2`, `shmnoffer 71011`, `shmnjoin`/`shmnocancel 71013`) ve KTIP-0015 `rewarddb`. |
| `UPGRADE_MODELD` | `"ModelD"` | `200` / `200` / `200` | PoS/PoL `v12`, `BIP65` CLTV, Zaman Protokolü v2, P2PKH blok imzaları, Stake Min Depth v2 (`Mainnet` `600` onay -> PoS `#602+`; `Testnet` `30`; `Regtest` `2`), `10` koltuklu ADAM/PoMBL işbirlikçi madenciliği, PoBLS koordinatör devri ve KTIP-0016 Model D (`45/35/20`) ekonomisini birleştiren Blok-200 Hibrit Geçiş Epoku. 1-blok gecikmeli `"KTLQ"` makbuzları Mainnet'te `202+` (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`), Testnet/Regtest'te `201+` (`IsModelDActive(nHeight - 1)`) yüksekliğinde etkinleşir. |
| `UPGRADE_TESTDUMMY` | `"Test_dummy"` | `NO_ACTIVATION_HEIGHT (-1)` | Standart test ve yükseltme çerçevesi yer tutucusu. |

*(Tarihsel not: Önceki ayrıntılı yükseltme bayrakları — `UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM` ve `UPGRADE_POMBL` — `v2.3.1.0` ile sıfır konsensüs sapması ve sıfır zincir sıfırlamasıyla bu `3` girdi altında birleştirilip emekliye ayrılmıştır.)*

---

## 4. Matematiksel Projeksiyon (25 Yıllık Simülasyon)

**17 KRISTA + %2,15 Üç Aylık (~90 Günlük) Azalma** modeline (`period = (nHeight - 2) / 259200`) göre blok ödülleri ve arz büyümesi:

* **Başlangıç ve Erken Konsensüs Eşikleri (Blok 0 - 5.000):**
  - **Blok 0 – 1:** **0 KRISTA** (Adil Başlangıç — Mainnet üzerinde Sıfır Premine)
  - **Blok 200 (Birleşik `UPGRADE_MODELD` Aktivasyonu):** Blok başına **17 KRISTA** (`200`. blokta `3.383 KRISTA` kümülatif brüt / `3.146,19 KRISTA` net) ile PoS/PoL `v12`, `BIP65` CLTV, Zaman Protokolü v2, P2PKH blok imzaları, Stake Min Depth v2, `10` koltuklu ADAM/PoMBL işbirlikçi madenciliği, PoBLS koordinatör devri ve KTIP-0016 `45/35/20` Model D eşzamanlı devreye girer (`nAdamQuorumEnforcementHeight = 200`, `nTreasuryGovernanceStartHeight = 200`). 1-blok gecikmeli `"KTLQ"` LLMQ yeter çoğunluk makbuzları Mainnet'te Blok **`202+`** (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`; Testnet/Regtest'te **`201+`** `IsModelDActive(nHeight - 1)`) itibarıyla etkinleşir ve Mainnet'te `600` blokluk PoS olgunluğu Blok 2+ coinbase çıktılarını Blok **`602+`** itibarıyla stake edilebilir kılar.
  - **Blok 5.000 İtibarıyla Kümülatif Likidite (~42 Saat):** Blok başına **17 KRISTA** (`84.983 KRISTA` kümülatif brüt / `79.034,19 KRISTA` net -> teorik maks. 18,82 MN)
* **1. Yıl (0-3. Dönemler, Blok 2 - 1.036.801 [4Ç] / ~365g Blok 1.051.199):** **17 KRISTA** (her 259.200 blokta bir %2,15 azalma)
  - Dönem Ödülleri (`0..3`): `17,00` -> `16,6345` -> `16,2769` -> `15,9269 KRISTA` (Ort. **16,46 KRISTA**)
  - Yıllık Üretim (`4Ç`): **17.065.278,04 KRISTA** (`365g`: **17.289.663,35 KRISTA**)
  - Yıl Sonu Kümülatif Arz (`4Ç`): **17.065.278,04 KRISTA** (Hard Cap'in `%8,13`'ü)
* **2. Yıl (4-7. Dönemler, Blok 1.036.802 - 2.073.601 [4Ç]):**
  - Ortalama Blok Ödülü: **15,09 KRISTA** (%2,15 üç aylık azalma adımları)
  - Yıllık Üretim: **15.644.319,92 KRISTA**
  - Yıl Sonu Kümülatif Arz: **32.709.597,96 KRISTA** (Hard Cap'in `%15,58`'i)
* **3. Yıl (8-11. Dönemler, Blok 2.073.602 - 3.110.401 [4Ç]):**
  - Ortalama Blok Ödülü: **13,83 KRISTA**
  - Yıllık Üretim: **14.341.679,35 KRISTA**
  - Yıl Sonu Kümülatif Arz: **47.051.277,31 KRISTA** (Hard Cap'in `%22,41`'i)
* **5. Yıl (16-19. Dönemler, Blok 4.147.202 - 5.184.001 [4Ç]):**
  - Ortalama Blok Ödülü: **11,63 KRISTA**
  - Yıllık Üretim: **12.052.763,88 KRISTA**
  - Yıl Sonu Kümülatif Arz: **72.251.545,70 KRISTA** (Hard Cap'in `%34,41`'i)
* **10. Yıl (36-39. Dönemler, Blok 9.331.202 - 10.368.001 [4Ç]):**
  - Ortalama Blok Ödülü: **7,53 KRISTA**
  - Yıllık Üretim: **7.803.748,21 KRISTA**
  - Yıl Sonu Kümülatif Arz: **119.031.925,39 KRISTA** (Hard Cap'in `%56,68`'i)
* **Sonsuz Vade:** Toplam brüt emisyon **204.948.837 KRISTA** (Hard Cap'in `%97,59`'u) seviyesinde asimptot yapar ve 210.000.000 KRISTA olan mutlak arz limitinin hemen altında (**5,05 Milyon KRISTA / %2,41 rezerv boşluğu** ile) kalarak ödüllerin halving şokları olmadan 45+ yıl boyunca sürmesini sağlar.

```
Arz Doyum Grafiği Projeksiyonu:
[0] (Genesis) -> [0,085M] (Blok 5k) -> [17,07M] (Yıl 1) -> [32,71M] (Yıl 2) -> [47,05M] (Yıl 3) -> [72,25M] (Yıl 5) -> [119,03M] (Yıl 10) -> [204,95M] (Asimptot)
```

---

## 5. Bu Model Neden KRISTA'yı Prestijli (Reputable) Kılar?

1. **Deflationary Yapı:** Toplam arzın 210 Milyon gibi prestijli bir sınırda kilitli olması, birim değerin uzun vadede artmasını sağlar. Fiili arzın ~204.95M seviyesinde durması onu daha da nadir kılar.
2. **Yüksek Kilitlenme Oranı (Lock-up Rate):** Masternode teminatlarının sabit 4.200 KRISTA olarak belirlenmesi, ağda çok yüksek sayıda aktif masternode (LLMQ quorum'lar için 20+ ve üstü) kurulmasını sağlar. Bu durum dolaşımdaki arzı kilitleyerek borsalardaki likiditeyi daraltır ve fiyatı destekler.
3. **Katı 3 Katmanlı Rol Ayrımı ve Dengeli PoW/PoS (`45 / 35 / 20` + `M < 25` Ramp-In):** Kararlı durumda (`M >= 25`) net ödüllerin **`%45`**'inin (`%10` Pasif MN [`1,5810 KRISTA`] + `%35` İmzacı-Odaklı BFT LLMQ [`5,5335 KRISTA`, dinamik `5 -> 9 -> 11 -> 15` yeter çoğunluklarda `"KTLQ"` imzacısı başı `%35 / N`]) ve `%3` PoS Koordinatör payının (`0,4743 KRISTA`) deterministik KTDIP3 Masternode kesinliğine yönlendirilmesi—üstelik Masternode'ların ADAM madenci komitesinden tamamen dışlanması—kesinlik ile işbirlikçi bulmaca madenciliğini birbirinden tamamen ayırır. Öte yandan **`%35`** (`5,5335 KRISTA`) MN-dışı **`10` koltuklu** ADAM madenci komitesini (`5` Coin-Lock [`250 KRISTA` CLTV, `%17,5`] + `5` Free Entry [`0 KRISTA` HashX11KVS `15–19 bit` PoW, `%17,5`, tavan `150`]; çözülen koltuk başı `%3,50` = `0,55335 KRISTA`) beslerken, ağdaki geçerli aktif MN sayısı `M < 25` iken `LLMQ_eff = %35 * max(1, M) / 25` formülüyle artan LLMQ payı **enflasyon yaratmadan 1:1 ADAM madenci komitesine** aktarılır. Son olarak **`%20`** (`3,1620 KRISTA` + `%100` işlem ücretleri) Blok Üreticisini (PoW `%20` veya PoS `%17` Staker [`2,6877 KRISTA`] + `%3` PoS Koordinatör [`0,4743 KRISTA`]) ödüllendirerek hem donanım kazım gücünü hem de canlı `PoL (1x–3x)` staking güvenliğini merkezsizleştirir.

---

## 6. Kod Seviyesinde Yapılan Değişiklikler

`v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) sürümündeki nihai konsensüs uygulaması şunları içerir:

1. **Maksimum Arz Limitinin, Birleştirilmiş Yükseltmelerin ve `rewarddb` Parametrelerinin Ayarlanması:**
   [src/chainparams.cpp](../src/chainparams.cpp) ve [src/consensus/params.h](../src/consensus/params.h) içinde:
   - `consensus.nMaxMoneyOut = 210000000 * COIN;` (Mainnet üzerinde `210M` Hard Cap)
   - `3` enumlu birleştirilmiş `vUpgrades`: `BASE_NETWORK = 0`, `UPGRADE_MODELD = 200` (Mainnet/Testnet/Regtest), `UPGRADE_TESTDUMMY = -1`
   - `3` katmanlı ADAM sabitleri: `ADAM_MODELD_MINERS_COUNT = 10` (`5` Coin-Lock + `5` Free Entry), `nAdamThresholdModelD = 5` (`3`'e kadar gevşer), `nAdamQuorumEnforcementHeight = 200`, `nTreasuryGovernanceStartHeight = 200`, `nTreasuryPayoutInterval = 240`
   - KTIP-0015 `rewarddb` parametreleri: `nRewardFlushNumerator = 21`, `nRewardFlushDenominator = 85` (Dönem 0 eşiği `4,20000000 KRISTA`), `nRewardFlushFloor = COIN / 100` (`0,01 KRISTA`), `nRewardInactivityFlushBlocks = 2880`, `nRewardMinInactivityFlush = 10000` (`0,0001 KRISTA`), `nRewardDustPruneBlocks = 259200`, `nRewardMaxFlushesPerBlock = 16`
2. **Yükseklik-Saf `L-1` Blok Ödülü Mantığı (`17 KRISTA` + `%2,15` Üç Aylık Decay):**
   [src/masternode.cpp](../src/masternode.cpp) içindeki `ComputeDecaySubsidyForPeriod` ve `CMasternode::GetBlockValue` fonksiyonları değiştirilebilir `nMoneySupply` durumundan bağımsız olarak Blok 2'den itibaren deterministik 128-bit tamsayı sönümlenmesini hesaplar:
   ```cpp
   static CAmount ComputeDecaySubsidyForPeriod(int period)
   {
       if (period < 0) return 0;

       // ~90 günde bir %2.15 azalma (Decay) - Her 259.200 blokta bir (Deterministik 128-bit Sabit Noktalı Tam Sayı Matematiği)
       static const unsigned __int128 FIXED_SCALE = 1000000000000000000ULL; // 10^18
       static const unsigned __int128 DECAY_NUM   = 978500000000000000ULL;  // 0.9785 * 10^18 (-2.15%)
       unsigned __int128 factor = FIXED_SCALE;
       unsigned __int128 base = DECAY_NUM;
       int exp = period;
       while (exp > 0) {
           if (exp & 1) {
               factor = (factor * base + (FIXED_SCALE / 2)) / FIXED_SCALE;
           }
           exp >>= 1;
           if (exp > 0) {
               base = (base * base + (FIXED_SCALE / 2)) / FIXED_SCALE;
           }
       }
       unsigned __int128 rawSubsidy = (unsigned __int128)(17 * COIN) * factor;
       return (CAmount)((rawSubsidy + (FIXED_SCALE / 2)) / FIXED_SCALE);
   }

   CAmount CMasternode::GetBlockValue(int nHeight)
   {
       const Consensus::Params& consensus = Params().GetConsensus();
       CAmount maxMoneyOut = consensus.nMaxMoneyOut;
       if (nHeight < 0 || maxMoneyOut <= 0) return 0;
       if (nHeight == 0) return std::min(17 * COIN, maxMoneyOut);
       if (nHeight == 1) return 0; // Genesis ve Blok 1'de ödül 0 KRISTA; 17 KRISTA Blok 2'den itibaren başlar

       // L-1: Yükseklik-saf kümülatif emisyon hesabı (global nMoneySupply'dan bağımsız)
       unsigned __int128 cumEmitted = (unsigned __int128)(17 * COIN);
       if (cumEmitted >= (unsigned __int128)maxMoneyOut) return 0;

       const int blocksSinceStart = nHeight - 2;
       const int fullPeriods = blocksSinceStart / 259200;
       const int remBlocks = blocksSinceStart % 259200;

       for (int p = 0; p < fullPeriods; ++p) {
           const CAmount periodSubsidy = ComputeDecaySubsidyForPeriod(p);
           if (periodSubsidy <= 0) return 0;
           cumEmitted += (unsigned __int128)periodSubsidy * 259200ULL;
           if (cumEmitted >= (unsigned __int128)maxMoneyOut) return 0;
       }

       const CAmount nSubsidy = ComputeDecaySubsidyForPeriod(fullPeriods);
       if (nSubsidy <= 0) return 0;
       cumEmitted += (unsigned __int128)nSubsidy * (unsigned __int128)remBlocks;
       if (cumEmitted >= (unsigned __int128)maxMoneyOut) return 0;

       const CAmount nPriorSupply = (CAmount)cumEmitted;
       if (nPriorSupply + nSubsidy > maxMoneyOut) {
           return maxMoneyOut - nPriorSupply;
       }
       return nSubsidy;
   }
   ```
3. **KTIP-0016 `45 / 35 / 20` Paylaşım Oranları ve `rewarddb` Tahakkuku:**
   [src/masternode.cpp](../src/masternode.cpp) içindeki `CMasternode::GetMasternodePayment` `%10` pasif MN payını döndürürken, [src/masternode-payments.cpp](../src/masternode-payments.cpp) içindeki `FillBlockPayee` ve `ComputeBlockRewardLedgerAccounting` fonksiyonları `%10` Pasif MN + `%35` İmzacı-Odaklı LLMQ + `%35` `10` Koltuklu ADAM Madencileri (`5` Coin-Lock + `5` Free Entry) + `%20` Blok Üreticisi (PoS'ta `%17` Staker + `%3` Koordinatör) dağılımını uygular ve ertelenmiş alacakları [src/evo/rewardledger.cpp](../src/evo/rewardledger.cpp) defterine işler:
   ```cpp
   CAmount CMasternode::GetMasternodePayment(int nHeight)
   {
       // Model D Mainnet, Testnet ve Regtest üzerinde 200. blokta aktifleşir.
       // Öncesindeki bootstrap blokları (2..199) %0 pasif masternode payı öder.
       if (IsModelDActive(nHeight)) {
           CAmount nBlockValActual = CMasternode::GetBlockValue(nHeight);
           CAmount nTreasurySplit = (nHeight > 1) ? (nBlockValActual * 7 / 100) : 0;
           CAmount nBlockVal = nBlockValActual - nTreasurySplit;
           return nBlockVal * 10 / 100; // %7 Hazine kesintisi sonrası %10 MN pasif payı (KTIP-0016 Model D)
       }

       return 0;
   }
   ```

---

## 7. Geliştirici Hazinesi Kesintisi, Protokol Yakımı ve KTIP-0015 `rewarddb` Yerleşimi

UTXO kümesini şişirmeden uzun vadeli ekosistem fonlamasını güvence altına almak amacıyla KristaTech (`v2.6.0.0`), `BASE_NETWORK` altında (`nHeight >= 1` için UTXO Hijyeni ve `rewarddb`; `nHeight >= 2` için emisyon; `nTreasuryGovernanceStartHeight = 200`) aşağıdaki yerleşim mimarisini uygular:

* **Durumsuz Dönemlik Temel Geliştirici Hazinesi (`%7`):**
  - **Kesinti ve Ödeme Periyodu:** Blok yüksekliği `2`'den itibaren her bloktaki `GetBlockValue(nHeight)` değerinin `%7`'si (Dönem 0'da `1,19000000 KRISTA`/blok) `GetBlockBaseTreasurySplit` ile ayrılır ve her **`240` blokluk epokta bir** (`nTreasuryPayoutInterval = 240` Mainnet / `20` Testnet / `10` Regtest; Dönem 0'da epok başı `285,60 KRISTA`) `GetEpochBaseTreasuryPayout` üzerinden Geliştirici Fonu Adresine (`KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP`; `strTreasuryPubKey` değişmemiştir) ödenir. `0`. ve `1`. bloklar (sıfır premine) muaftır.
* **Sahipsiz Model D Payları (`%50` Sıfır-UTXO Yakım / `%50` Birikimli Hazine):**
  - `200`. bloktan itibaren (`UPGRADE_MODELD`), sahipsiz kalan tüm LLMQ veya ADAM madenci koltuğu payları (`nUnclaimedPartSplit`) **`%50` anlık sıfır-UTXO `OP_RETURN <"KTBRN">` Protokol Yakımına** (`BuildProtocolBurnScript`; yükseklik-saf `L-1` emisyon tavanının altında dolaşımdaki `nMoneySupply` arzını kalıcı olarak azaltır) ve **`%50` Birikimli Hazineye** (`rewarddb` içinde `DeveloperFundAddress()` hesabına alacak yazılarak) bölüştürülür.
* **KTIP-0015 Deterministik Birikimli Ödül Defteri (`rewarddb`):**
  - **Blok `1`**'den itibaren (`BASE_NETWORK`) aktif olan `rewarddb`, Pasif MN (`%10`), İmzacı-Odaklı LLMQ (`%35`), `10` Koltuklu ADAM Madenci (`%35`), PoS Koordinatörü (`%3`) ve Sahipsiz Hazine (`%50`) alacaklarını `scriptPubKey` bazında biriktirir ve 1-blok gecikmeli FIFO sırasıyla (`SelectFlushesForHeight(nHeight)`) `tx[0]` / `tx[1]` içinde `0` işlem ücretiyle temiz UTXO'lar hâlinde öder:
    - **Emisyon-Ölçekli Ödeme Eşiği:** `max(0,01 KRISTA, GetBlockValue(max(2, nHeight)) * 21 / 85)` — Dönem 0'da **`4,20000000 KRISTA`** (`17,00 * 21 / 85 = 4,20`), üç aylık `%2,15` azalma ile paralel düşerek (Dönem 1'de `4,10970000 KRISTA`) `0,01000000 KRISTA` tabanına kadar ölçeklenir.
    - **Hareketsizlik Otomatik Ödemesi ve Toz Budaması:** **`2.880` blok (`24s`)** boyunca yeni kredi almayan `>= 0,0001 KRISTA` (`10.000` sat) bakiyeler otomatik ödenir; **`259.200` blok (`90 gün`)** boyunca bekleyen `< 0,0001 KRISTA` toz bakiyeler budanarak `OP_RETURN <"KTBRN">` yakımına katılır. Blok başına azami **`16` ödeme** sınırı uygulanır (`PoW` üreticisi `%20` + ücretler ile `PoS` staker `%17` + ücretler anlık ödenir; eşleşen PoW ödemesi `vout[0]` içine katlanır).

`%7`'lik Temel Geliştirici Hazinesi kesintisi, tüm emisyon fazlarında net ödül havuzunu tekdüze biçimde **`%93,0`** olarak bırakır (örneğin Dönem 0'da [Blok 2–259.201] `17,00 KRISTA` -> `15,81000000 KRISTA`, Dönem 1'de [Blok 259.202–518.401] `16,6345 KRISTA` -> `15,47008500 KRISTA`).

**KTDIP3** kapsamında (`BASE_NETWORK` altında Blok `1`'den itibaren kalıcı aktif), masternode pasif (`%10`), LLMQ yeter çoğunluk (`%35`) ve PoS Koordinatör (`%3`) ödemeleri `AppendDip3OrDirectPayment` ile deterministik `ProRegTx` `scriptPayout` adresine (ve isteğe bağlı `nOperatorReward` baz puan payı ile `scriptOperatorPayout` adresine) yönlendirilerek `rewarddb` üzerinde biriktirilirken, BFT LLMQ katılımı aktif deterministik havuzla dinamik olarak (`GetTargetQuorumSize`: `5 -> 9 -> 11 -> 15` üye, `floor(2N/3)+1` eşik) ölçeklenir.
