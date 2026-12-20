# KRISTA Blokzinciri: Hard Cap & Ekonomik Güven Analiz Raporu (Revize Edilmiş Nihai Sürüm)

**Protokol Şartnamesi:** KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`)  
**Yetkili KTIP Belgeleri:** [KTIP-0006](./ktips/KTIP-0006_Model_D_TR.md), [KTIP-0014](./ktips/KTIP-0014_Deterministic_Masternodes_TR.md), [KTIP-0015](./ktips/KTIP-0015_Reward_Ledger_TR.md), [KTIP-0016](./ktips/KTIP-0016_Role_Separation_Simplification_TR.md)

Bu rapor, KRISTA ağının **210 Milyon KRISTA** maksimum arz limiti (Hard Cap), **%2,15 üç aylık (~90 günde bir) azalma (decay)** oranı, **4.200 KRISTA** sabit masternode teminatı, Blok 2'den itibaren tekdüze **17 KRISTA** sabit başlangıç emisyonu, **KTIP-0015** birikimli ödül defteri (`rewarddb`) ve katı `3` katmanlı rol ayrımı (`0 -> 250 -> 4.200 KRISTA`) altında **KTIP-0016** `45 / 35 / 20` Model D güvenlik bütçesi çerçevesinde revize edilmiştir. Bu yapı, hiçbir zincir sıfırlamasına yol açmadan (`Genesis hash`, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` değişmeden) erken likiditeyi ve 210M kıtlık dengesini 45+ yıllık aktif emisyon ömrüyle birleştirir.

---

## 1. Yönetici Özeti

KRISTA blokzinciri için seçilen tokenomics parametreleri, Litecoin (84M) ve Bitcoin (21M) gibi küresel standartların izinden giderek hem yüksek yatırımcı güveni sağlamakta hem de ödül süresini onlarca yıla yaymaktadır:
1. **Seçilen Hard Cap:** **210.000.000 (210 Milyon) KRISTA** (Bitcoin'in tam 10 katı).
2. **Uzatılmış Ödül Ömrü (%2,15 Decay):** 2. bloktan itibaren **17 KRISTA** ile başlayarak üç aylık (~90 gün / `259.200` blokta bir) azalma oranı **%2,15** olarak uygulanır. Bu sayede ani basamak düşüşleri yaşanmadan **blok ödülleri 45+ yıl boyunca etkin kalır**.
3. **Masternode Teminatı:** KTDIP3 (`protx`, BLS12-381) altında arz ile orantılı olarak sabit **4.200 KRISTA** şeklindedir.
4. **Tekdüze 17 KRISTA Başlangıcı ve Birleşik `UPGRADE_MODELD` Aktivasyonu (Blok 200):** `40 -> 30 -> 20 KRISTA` kademeli bootstrap düşüşü yerine Blok 2'den itibaren tekdüze **17 KRISTA** ile Blok `200`'de Mainnet, Testnet ve Regtest üzerinde birleşik `UPGRADE_MODELD` aktivasyonuna (**3.383 KRISTA**; PoS/PoL `v12`, `BIP65` CLTV, Zaman Protokolü v2, P2PKH blok imzaları, Stake Min Depth v2, `10` koltuklu ADAM/PoMBL işbirlikçi madenciliği, PoBLS koordinatör devri ile `v2.4.0.0` En İyi Çekirdek PoS [`STAKE_SCAN_BATCH_SIZE = 256`], `800 ms` `ThreadPoSCoordAuction`, `2.500 ms` ADAM slot önceliği ve KTIP-0016 `45/35/20` Model D birleştirilmiş, `"KTLQ"` makbuzları Mainnet'te Blok `202+` ve Testnet/Regtest'te Blok `201+` itibarıyla zorunlu kılınır) ulaşılır ve ~42 saat içinde (Yükseklik `5.000`) dolaşımdaki **84.983 KRISTA** (net `79.034,19 KRISTA`) ile **18,82 masternode** kapasitesine erişilir.
5. **KTIP-0016 `45 / 35 / 20` Güvenlik Bütçesi ve KTIP-0015 `rewarddb`:** Sabit **`%7`** durumsuz `240`-blokluk dönemlik Temel Hazine (Dönem 0'da `1,19000000 KRISTA`/blok) düşüldükten sonra **`%93`** net havuz (`15,81000000 KRISTA`/blok); kalıcı durumda **`%45`** Masternode kesinliğine (`%10` Pasif MN `1,5810` + `%35` İmzacı-Odaklı LLMQ `5,5335`; etkin MN sayısı `M < 25` iken LLMQ payı `35% * max(1, M) / 25` olarak ölçeklenir ve kullanılmayan kısım `1:1` ADAM madenci havuzuna aktarılır), **`%35`** MN-dışı `10` koltuklu ADAM madenci komitesine (`5,5335`: `5` Coin-Lock `%17,5` + `5` Free Entry `%17,5`, koltuk başı `0,55335`; eski `10 KRISTA` PoW-Lock kaldırılmıştır) ve **`%20`** Blok Üreticisine (`3,1620` + `%100` işlem ücretleri: PoW `%20` veya PoS `%17` Staker `2,6877` + `%3` Koordinatör `0,4743`) ayrılır. Ertelenen paylar `rewarddb` içinde (`4,20000000 KRISTA` Dönem 0 ödeme eşiği) birikir ve sahipsiz kalan koltuklar `%50` anlık sıfır-UTXO `OP_RETURN <"KTBRN">` yakımı / `%50` birikimli hazine olarak bölünür.

---

## 2. Tokenomics Modeli Karşılaştırma Matrisi

Yeni tasarlanan 210M modelinin detayları aşağıda özetlenmiştir:

| Parametre / Metrik | Eski Model (100M Başlangıç) | Yeni Seçilen Model (210M - 17 KRISTA Tekdüze) |
| :--- | :---: | :---: |
| **Maksimum Arz (Hard Cap)** | 100.000.000 KRISTA | **210.000.000 KRISTA** |
| **Başlangıç Blok Ödülü (Blok 2+)** | 50 KRISTA | **17 KRISTA** (Premine Yok — Blok 0–1 = 0 KRISTA) |
| **İlk 5.000 Blok Kümülatif Üretim (~42 sa)** | 250.000 KRISTA | **84.983 KRISTA** (`79.034,19` net = 18,82 MN) |
| **Dönemlik Azalma (Decay) Oranı** | %5,00 | **%2,15 (Her ~90 günde / 259.200 blokta bir)** |
| **Asimptotik Sınır (Fiili Arz)** | 98.995.900 KRISTA | **204.948.837 KRISTA** |
| **Hard Cap'e Oranı (%)** | %99,00 | **%97,59** |
| **Yedek/Boşluk Rezervi** | 1.004.100 KRISTA | **5.051.163 KRISTA** (`%2,41`) |
| **Masternode Teminatı** | 250 KRISTA | **4.200 KRISTA** |
| **%90 Doyuma Ulaşma Süresi** | 11,5 Yıl | **29,0 Yıl** (`365g`) / **29,4 Yıl** (`4Ç`) *(Asimptotun %90'ı için 26,1 yıl)* |
| **%95 Doyuma Ulaşma Süresi** | 15,5 Yıl | **41,2 Yıl** (`365g`) / **41,7 Yıl** (`4Ç`) *(Asimptotun %95'i için 34,0 yıl)* |

> [!TIP]
> **Yedek Rezerv Avantajı:** 204,95M asimptot limiti ile 210M hard cap arasındaki **5,05 Milyon KRISTA**'lık (`5.051.163 KRISTA`) fark, blok ödüllerinin teorik olarak hiçbir zaman sert bir şekilde kesilmeyeceğini ve ağın işlem ücretlerine (fees) yumuşak bir şekilde adapte olacağını garanti eder.

---

## 3. Uzun Vadeli Zaman Doyumu ve Arz Simülasyonu

Yeni 210M parametrelerine göre ağın 100 yıllık dönemdeki arz ve ödül dağılımı (2. bloktan itibaren `period = (nHeight - 2) / 259200` olmak üzere `CMasternode::GetBlockValue` 128-bit tamsayı sönümlenmesine göre doğrulanmıştır):

* **Başlangıç ve Erken Konsensüs Aktivasyonu (Blok 0 – 5.000 / Dönem 0):**
  - Blok Ödülü: **Blok 0–1: 0 KRISTA | Blok 2–259.201 (Dönem 0): 17 KRISTA** (`BASE_NETWORK = 0`, Blok `1`'den itibaren SegWit/Taproot, UTXO Hijyeni `OP_RETURN <"KTBRN">` ve `240`-blokluk dönemlik temel hazine, Uyarlanabilir Kayıt PoW `HashX11KVS`, KTDIP3 ve KTIP-0015 `rewarddb` kurallarını yürütür).
  - Blok 200'de Dolaşımdaki Arz (Birleşik `UPGRADE_MODELD` = `200` / `nAdamQuorumEnforcementHeight` = `200` / `nTreasuryGovernanceStartHeight` = `200`): **3.383 KRISTA** (%7,0 durumsuz `240`-blokluk dönemlik Temel Geliştirici Hazinesi sonrası net `3.146,19 KRISTA`; `"KTLQ"` LLMQ yeter çoğunluk makbuzları Mainnet'te `nPrevHeight > nAdamQuorumEnforcementHeight` ile Blok **`202+`**'de ve Testnet/Regtest'te Blok **`201+`**'de zorunludur; Mainnet `600`-blokluk PoS olgunluğu Blok `2` coinbase çıktılarını Blok **`602+`** itibarıyla açar).
  - Yükseklik 5.000 (~42 saat) İtibarıyla Kümülatif Arz: **84.983 KRISTA** (`79.034,19 KRISTA` net — `4.200 KRISTA` teminat altında **18,82 masternode** kapasitesi; başlangıç `5`-MN BFT LLMQ eşiğinin **~3,76 katı** olup tam `15`-MN LLMQ yeter çoğunluk kademesini aşar).
* **1. Yıl Sonu (Blok 1.036.801 [4Ç] / Blok 1.051.199 [365g]):**
  - Blok Ödülü: **15,93 KRISTA** (`Dönem 3`, 4Ç) / **15,58 KRISTA** (`Dönem 4`, 365g)
  - Dolaşımdaki Arz: **17.065.278 KRISTA** (`4Ç`, Hard Cap'in %8,13'ü) / **17.289.663 KRISTA** (`365g`, %8,23'ü)
* **2. Yıl Sonu (Blok 2.073.601 [4Ç] / Blok 2.102.399 [365g]):**
  - Blok Ödülü: **14,60 KRISTA** (`Dönem 7`, 4Ç) / **14,29 KRISTA** (`Dönem 8`, 365g)
  - Dolaşımdaki Arz: **32.709.598 KRISTA** (`4Ç`, Hard Cap'in %15,58'i) / **33.121.030 KRISTA** (`365g`, %15,77'si)
* **5. Yıl Sonu (Blok 5.184.001 [4Ç] / Blok 5.255.999 [365g]):**
  - Blok Ödülü: **11,25 KRISTA** (`Dönem 19`, 4Ç) / **11,01 KRISTA** (`Dönem 20`, 365g)
  - Dolaşımdaki Arz: **72.251.546 KRISTA** (`4Ç`, Hard Cap'in %34,41'i) / **73.044.021 KRISTA** (`365g`, %34,78'i)
* **10. Yıl Sonu (Blok 10.368.001 [4Ç] / Blok 10.511.999 [365g]):**
  - Blok Ödülü: **7,28 KRISTA** (`Dönem 39`, 4Ç) / **7,13 KRISTA** (`Dönem 40`, 365g)
  - Dolaşımdaki Arz: **119.031.925 KRISTA** (`4Ç`, Hard Cap'in %56,68'i) / **120.058.141 KRISTA** (`365g`, %57,17'si)
* **20. Yıl Sonu (Blok 20.736.001 [4Ç] / Blok 21.023.999 [365g]):**
  - Blok Ödülü: **3,05 KRISTA** (`Dönem 79`, 4Ç) / **2,92 KRISTA** (`Dönem 81`, 365g)
  - Dolaşımdaki Arz: **168.931.479 KRISTA** (`4Ç`, Hard Cap'in %80,44'ü) / **169.790.038 KRISTA** (`365g`, %80,85'i)
* **29,0. Yıl (`365g`) / 29,4. Yıl (`4Ç`) (Blok 30.451.596):**
  - **%90 Hard Cap Milestone:** Dolaşımdaki arz **189.000.000 KRISTA** (Hard Cap'in %90,00'ı) seviyesine ulaşır ve blok ödülü **1,34 KRISTA** seviyesine iner *(204,95M asimptotunun %90'ı olan `184.453.953 KRISTA`'ya 26,1. Yıl / Blok 27.460.198'de `1,74 KRISTA` blok ödülüyle ulaşılır)*.
* **41,2. Yıl (`365g`) / 41,7. Yıl (`4Ç`) (Blok 43.259.214):**
  - **%95 Hard Cap Milestone:** Dolaşımdaki arz **199.500.000 KRISTA** (Hard Cap'in %95,00'ı) seviyesine ulaşır ve blok ödülü **0,46 KRISTA** seviyesine iner *(204,95M asimptotunun %95'i olan `194.701.395 KRISTA`'ya 34,0. Yıl / Blok 35.726.730'da `0,87 KRISTA` blok ödülüyle ulaşılır)*.
* **100. Yıl Sonu (Blok 103.680.001 [4Ç] / Blok 105.119.999 [365g]):**
  - Blok Ödülü: **0,0029 KRISTA** (`Dönem 399`, 4Ç) / **0,0026 KRISTA** (`Dönem 405`, 365g)
  - Dolaşımdaki Arz: **204.914.483 KRISTA** (`4Ç`, Hard Cap'in %97,58'i, Asimptotun %99,98'i)

---

## 4. Ekonomik Güven, KTIP-0016 (`45 / 35 / 20`) Bütçe ve `rewarddb` Gerekçeleri

1. **Aşırı Uzun Vadeli Teşvik ve `L-1` Arz Değişmezliği:** Dönem 0'dan itibaren yumuşak `%2,15` üç aylık sönümlenme, ani bootstrap ödül düşüşlerini ortadan kaldırırken madenci ve staker katılımını onlarca yıl garanti altına alır. `CMasternode::GetBlockValue` yükseklik-saf (`L-1`, değiştirilebilir `nMoneySupply` sayacından bağımsız) olduğu için kalıcı `OP_RETURN <"KTBRN">` yakımları `210M` hard cap altında yeniden emisyon alanı açmadan dolaşımdaki arzı kalıcı olarak azaltır.
2. **Kıtlık ve Saygınlık Korunması:** 210M arz limiti, Bitcoin ve Litecoin gibi saygın projelerin ölçeğindedir ve `5,05M` (`5.051.163 KRISTA`, `%2,41`) rezerv boşluğuyla kıtlığı korur.
3. **Quorum Kararlılığı ve Öngörülebilir Başlangıç:** Sabit `4.200 KRISTA` teminatı ve Blok 2'den itibaren tekdüze **17 KRISTA** blok ödülü, Blok `200` noktasında Mainnet, Testnet ve Regtest üzerinde birleşik `UPGRADE_MODELD` aktivasyonunu başlatır (Mainnet `202+` / Testnet-Regtest `201+` `"KTLQ"` makbuzları, `#602+` Mainnet PoS) ve ilk ~42 saat içinde (`5.000` yüksekliğinde) **18,82 masternode** kapasitesine ulaşarak yapay ödül şokları olmadan dinamik `5 -> 9 -> 11 -> 15` BFT LLMQ yeter çoğunluklarını (`floor(2N/3)+1`) ve `M < 25` erken-MN LLMQ rampasını stabilize eder. KTIP-0013 Rev 3 Güvensiz Paylaşımlı Masternode katmanı `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013` ve `0xfffffffd` anlık ortak çıkış ile çalışır.
4. **KTIP-0016 Katı 3 Katmanlı Rol Ayrımı (`0 -> 250 -> 4.200 KRISTA`) ve `45 / 35 / 20` Güvenlik Bütçesi:** Masternode'lar (`4.200 KRISTA`, KTDIP3) ADAM madenci komitesinden kesin olarak dışlanır (`SelectAdamNodes`) ve yalnızca BFT LLMQ imzalama, Pasif MN ödemesi ve PoBLS Koordinatörlüğü (`Primary` olgunlaşmış Aktif MN'ler arasından `SHA256D(adamSeed || "ADAM_MN_COORD_V6")`, `>= 2` MN varsa `45s` XOR sıralı yedek devir; PoSe: `"KTLQ"` imzacıları ve imzalayan aktif Koordinatör için `-5` iyileşme, YALNIZ zincir üstünde yerine geçilen kaçırılmış birincil Koordinatör için `+5` ceza, LLMQ imzalamayanlara `0` ceza, `nPoseReviveCooldownBlocks = 120`) yürütür. Buna paralel `10` koltuklu ADAM madenci komitesi (`ADAM_MODELD_MINERS_COUNT = 10`, eşik `5` -> `120s` sonrası her `60s`'de `1` gevşeyerek `3`'e iner, `< 5` MN durumunda `LLMQ_FALLBACK_COIN_LOCK_CAP = 2`), **`5` koltuğu (`%17,5`)** `250 KRISTA` Coin-Lock CLTV madencilerine (`100+` onaylı girdi, blok başı maks. `1` tx, tx başı `1` çıktı) ve **`5` koltuğu (`%17,5`)** izinsiz `0 KRISTA` Free Entry madencilerine (`HashX11KVS` Mainnet `15–19 bit` / Testnet `12–16` / Regtest `8–12`, `20` blok tazelik, `240` blok kiralama, 150 tavan) çift yönlü taşma ile ayırır; eski `10 KRISTA` `PoW-Lock` katmanı kalıcı olarak kaldırılmıştır (`"bad-txns-powlock-deprecated"`).

### Dönem 0 Güvenlik Bütçesi Dağılımı (`%93` Net Havuz = `15,81000000 KRISTA`/Blok, `2.880` Blok/Gün)

*(Sabit `%7` durumsuz `240`-blokluk dönemlik Temel Geliştirici Hazinesi = `1,19000000 KRISTA`/blok, `3.427,20 KRISTA`/gün düşüldükten sonra.)*

| Rol / Güvenlik Havuzu | `%93` Net Havuz Payı | Dönem 0 / Blok | Dönem 0 / Gün (`2.880` Blok) | Yerleşim (`rewarddb` / Doğrudan) |
| :--- | :---: | :---: | :---: | :--- |
| **Pasif Masternode** | **`%10,00`** | `1,58100000 KRISTA` | `4.553,28 KRISTA` | `rewarddb` içinde birikir |
| **İmzacı-Odaklı LLMQ (`5 -> 9 -> 11 -> 15`)** | **`%35,00`** kalıcı (`M >= 25`; `M < 25` iken `35% * max(1, M) / 25`, artan pay `1:1` ADAM'a kayar; `"KTLQ"` imzacısı başı `eff / N`) | `5,53350000 KRISTA` | `15.936,48 KRISTA` | `rewarddb` içinde birikir |
| **ADAM `10` Koltuklu Madenci Komitesi (`5` CL + `5` Free)** | **`%35,00`** (`%17,5` CL + `%17,5` Free) | `5,53350000 KRISTA` (`0,55335000`/koltuk) | `15.936,48 KRISTA` | `rewarddb` içinde birikir |
| **Blok Üreticisi (PoW / PoS + `%100` ücretler)** | **`%20,00`** *(PoS: `%17` Staker + `%3` Koord.)* | `3,16200000 KRISTA` *(`2,6877` + `0,4743`)* | `9.106,56 KRISTA` *(`7.740,576` + `1.365,984`)* | PoW `%20` (`vout[0]`) ve PoS `%17` doğrudan; PoS Koord. `%3` birikir |
| **Sahipsiz LLMQ / Madenci Koltukları** | `%50` Yakım / `%50` Hazine | Değişken | Değişken | `%50` anlık `OP_RETURN <"KTBRN">`; `%50` Birikimli Hazine (`rewarddb`) |

### KTIP-0015 `rewarddb` ve Birleştirilmiş `3`-Enum Konsensüs (`v2.6.0.0`)
* **KTIP-0015 `rewarddb` Defteri:** Blok `1`'den (`BASE_NETWORK`) itibaren aktiftir; ertelenen payları biriktirir ve 1-blok gecikmeli FIFO sırasıyla Dönem 0'da **`4,20000000 KRISTA`** emisyon-ölçekli eşikte (`max(0,01, GetBlockValue * 21 / 85)`), **`2.880` blok (`24s`)** hareketsizlikte (`>= 0,0001 KRISTA`) ve **`259.200` blok (`90 gün`)** toz yakım budamasında (`OP_RETURN <"KTBRN">`) blok başına azami **`16` ödeme** sınırıyla temiz `0` ücretli UTXO'lar hâlinde öder (`v2.5.0.0+` ile indeks-öncesi otomatik çökme kurtarma desteklidir).
* **Birleştirilmiş `Consensus::UpgradeIndex` (Toplam `3` girdi):** `BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0` — temel ağ + SegWit/Taproot, UTXO Hijyeni, Uyarlanabilir Kayıt PoW, KTDIP3 ve KTIP-0015 `rewarddb` dahil kalıcı Blok-1 kuralları), `UPGRADE_MODELD` (`"ModelD"`, Mainnet, Testnet ve Regtest üzerinde `200` — Mainnet `202+` / Testnet-Regtest `201+` `"KTLQ"` makbuzları ile birleşik Blok-200 hibrit epoku; `v2.6.0.0` `develop` ile `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, En İyi Çekirdek PoS [`STAKE_SCAN_BATCH_SIZE = 256`], `800 ms` `ThreadPoSCoordAuction`, `2.500 ms` ADAM slot önceliği, `M < 25` erken-MN LLMQ rampası, KTIP-0013 Rev 3 `0xfffffffd` anlık ortak çıkış, Mainnet `12165` acil canlılık ve `16600` LLMQ devir yedeği ile eşlenmiştir) ve `UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NO_ACTIVATION_HEIGHT = -1`). Önceki tüm ayrıntılı yükseltme bayrakları zincir kimliği değişmeden ve zincir sıfırlanmadan bu 3 girdi altında emekliye ayrılmıştır.
