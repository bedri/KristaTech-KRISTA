```
KTIP: 0006
Başlık: Model D Ağ Güncellemesi (LLMQ topolojileri, deterministik kurul epok zamanlaması ve doğrulama eşikleri)
Yazar: KristaTech Core Developers
Durum: KTIP-0016 ile Kısmen Güncellendi (v2.3.1.0)
Tür: Standard Track (Consensus)
Oluşturulma Tarihi: 2026-06-16
```

> [!NOTE]
> **[KTIP-0015](./KTIP-0015_Reward_Ledger_TR.md) ve [KTIP-0016](./KTIP-0016_Role_Separation_Simplification_TR.md) ile Güncellendi (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`):** Tarihsel `7` eski bayrak (`UPGRADE_HARDENING_V1..V4`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_ADAM_V2`) kaldırılmış ve kalan `15` `UpgradeIndex` girdisi (`UPGRADE_UTXO_HYGIENE`, `UPGRADE_POMBL`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_REWARD_LEDGER` vb.) **`3` enum** altında konsolide edilmiştir: **`BASE_NETWORK`** (`ALWAYS_ACTIVE = 0`, Blok-1 kuralları + KTIP-0015 `rewarddb`), **`UPGRADE_MODELD`** (Mainnet/Testnet/Regtest'te `200`; `v12` PoS/PoL, Mainnet `600` onay Stake Min Depth v2 -> PoS `#602+`, `10` koltuklu ADAM/PoMBL dahil; 1-blok gecikmeli `"KTLQ"` makbuzları Mainnet'te `nAdamQuorumEnforcementHeight = 200` nedeniyle Blok `202+` [Testnet/Regtest'te `0` -> `201+`] itibarıyla zorunlu kılınır) ve `UPGRADE_TESTDUMMY`. Aşağıdaki 4 katmanlı `15` koltuklu (`8 MN + 2 Coin-Lock + 3 PoW-Lock + 2 Ücretsiz`) komite ile `%10 LLMQ / %60 Doğrulayıcı` dağılımı; **3 katmanlı rol ayrımı** (Masternode'lar [`4.200 KRISTA` teminat, tavan `150`] yalnızca LLMQ/Pasif/Koordinatör görevinde [`< 5` MN varsa `LLMQ_FALLBACK_COIN_LOCK_CAP = 2`], PoSe `"KTLQ"`/Koordinatör için `-5` ve yalnızca kaçırılan birincil Koordinatör için `+5` [LLMQ imzalamamaya `0`, `120` blok bekleme]; **`10` koltuklu** ADAM madenci komitesi = `5 Coin-Lock + 5 Free Entry`, eşik Mainnet/Regtest `5` / Testnet `3`; `10 KRISTA PoW-Lock` `bad-txns-powlock-deprecated` ile kaldırıldı) ve kararlı durum (`M >= 25`) **`45 / 35 / 20` Model D net ödül dağılımı** (`%10` Pasif MN + en fazla `%35` İmzacı Odaklı LLMQ + `%35+` ADAM Madenci Komitesi [`%17,5+` CL + `%17,5+` Free] + `%20` Üretici [PoS `%17` Staker + ücretler anında; `%3` Koordinatör birikimli]) ile güncellenmiştir. Geçerli aktif KTDIP3 Masternode sayısı **`M < 25`** iken LLMQ havuzu **`%35 * max(1, M) / 25`** oranında ölçeklenir ve artan pay sıfır enflasyonla 1:1 ADAM madenci komitesine aktarılır. Pasif MN, LLMQ, ADAM, PoS Koordinatör ve sahipsiz Hazine payları `rewarddb` (`4,20 KRISTA` Dönem 0 eşiği / `2.880` blok hareketsizlik ödemesi / blok başına azami `16` ödeme) üzerinden mutabakatlanır.

## Özet
Bu teklif, KRISTA ağının ilk bootstrap (başlangıç) aşamasından olgun, uzun vadeli konsensüs ve ekonomik tasarımına geçişini belirleyen **Model D Ağ Güncellemesini** tanımlar. Model D güncellemesi; deterministik epok-tohum komite seçimi (`BuildDeterministicQuorum`) kullanan Uzun Ömürlü Masternode Kurullarını (LLMQ) aktif hale getirir, kompakt O(1) BLS12-381 kurul imzası doğrulamasını (`FORMAT_COMPACT_AGG_BLS = 0x02` / `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03`) zorunlu kılar, eski/terk edilmiş kayıtları önlemek için aktif madenci kayıt süresini kısaltır ve nihai ekonomik blok ödülü dağılımını devreye sokar.

## Motivasyon
Kısa PoW bootstrap aşamasında (Mainnet ve Testnet'te `200`. blok öncesi `1..199` arası), ağ olgunlaşmamış doğrulayıcı havuzları yüzünden kilitlenme (deadlock) yaşamadan coinbase anahtarlarını ve ilk UTXO'ları oluşturur.

Model D, blok `200`'de tek seferde devreye giren birleşik geçiş modeliyle çalışır (`1..199` bootstrap $\rightarrow$ Blok `200` tam Model D + LLMQ + PoMBL):
1. **Bootstrap Dönemi (`1..199`)**: Model D öncesinde Pasif Masternode (`%10`) ve LLMQ (`%10`) ödemeleri `%0` olarak tutulur (Klasik PoW blokları `2..199` arasında net `%100` Madenci; Blok `200`'de doğrudan Seçenek A Model D'ye geçilir). Blok `200` öncesinde kurul imzası doğrulaması henüz etkin değildir ($T = 0$).
2. **Olgunlaşma Dönemi (Seçenek A Model D, Blok `200+`)**: Mainnet, Testnet ve Regtest üzerinde Blok `200` itibarıyla Model D gelişmiş LLMQ topolojilerini ve katı imza doğrulama eşiklerini zorunlu kılar (`UPGRADE_HARDENING_V4` Yükseklik `1` altında `nActiveMasternodes >= 8` olduğunda `8`-of-`15` ADAM eşiği, `< 8` iken `5` koruyucu eşik — ve `2/3` BFT LLMQ eşiği `floor(2N/3)+1 ∈ {4, 7, 8, 11}`), ADAM komitesini **`15` koltuğa (`8 MN + 2 Coin-Lock + 3 PoW-Lock + 2 Ücretsiz 0 KRISTA`)** ve **`%55` Aktif MN Koordinatör VRF tabanına** geçirir, nihai dağıtımı da **`%10` Pasif MN + `%10` 1-Blok Gecikmeli İmzacı-Odaklı LLMQ + `%20` Üretici (`PoS %17 Staker + %3 Koordinatör`) + `%60` Eşit Aktif Doğrulayıcılar (`%60 / 15 = %4,00`/koltuk)** şeklinde uygular.

## Spesifikasyon

### 1. Güncelleme Aktivasyon Zamanlaması
Model D güncellemesi (`Consensus::UPGRADE_MODELD`), `UPGRADE_POMBL`, `UPGRADE_ADAM_V2` ve `UPGRADE_STAKE_MIN_DEPTH_V2` ile birlikte Blok `200`'de tek seferde aktifleşir:

| Ağ | Aktivasyon Yüksekliği | Durum |
| --- | --- | --- |
| **Mainnet** | Blok 200 | Aktif |
| **Testnet** | Blok 200 | Aktif |
| **Regtest** | Blok 200 | Aktif |

---

### 2. Uzun Ömürlü Masternode Kurulları (LLMQ) ve Deterministik Epok Seçimi
Model D altında ağ, aktif ve kayıtlı masternode'ları deterministik epok-tohum komite seçimi (`src/llmq.cpp` içinde `BuildDeterministicQuorum` / `quorumEpochInterval`) kullanarak Uzun Ömürlü Masternode Kurulları (LLMQ) şeklinde organize eder.

* **Kurul Boyutu ($N$)**: Dinamik BFT ölçeklendirme (`UPGRADE_HARDENING_V1` / `src/llmq.cpp` içindeki `GetTargetQuorumSize`), doğrulanmış aktif zincir üstü Masternode sayısına göre ölçeklenir (`<25` $\rightarrow$ `5`, `25–49` $\rightarrow$ `9`, `50–99` $\rightarrow$ `11`, `>=100` $\rightarrow$ `15`). Aktif Masternode sayısı $< N$ ise eksik koltuklar kota sınırlı yedeklerle (`en fazla 1 Coin-Lock + en fazla 3 Fonlu PoW-Lock`) tamamlanır.
* **Epok Rotasyon Aralığı (`GetActiveQuorum` ve `ElectQuorumMembers`, `src/llmq.cpp`)**:
  * **Mainnet (`nHeight >= 200`, `quorumEpochInterval = 100`)**: `nHeight >= 200` ile rotasyon aktifleştiğinde `GetActiveQuorum` doğrudan `H` yüksekliğini hedefler; `ElectQuorumMembers` ise deterministik kurulu her **`100` blokta** bir döndürür ve tohum yüksekliğini `seedHeight = (nTargetHeight / 100) * 100 - 1` (`pindexPrev` ile `snapshotList` kesişimi `seedHeight - 1` üzerinden) hesaplar.
  * **Testnet (`nHeight >= 200`, `quorumEpochInterval = 10`)**: Blok `200` sonrasında `seedHeight = (nTargetHeight / 10) * 10 - 1` ile her **`10` blokta** bir döner.
  * **Regtest (`quorumEpochInterval = 10`)**: `H < 800` iken `GetActiveQuorum` hedefi `max(UPGRADE_MODELD, floor(H / 10) * 10)` yüksekliğine sabitler; `H >= 800` sonrasında `fRotationActive` kayan `H` değerini açar ve `ElectQuorumMembers` `seedHeight = (nTargetHeight / 10) * 10 - 1` formülünü uygular.

    $$
    H_{\text{epoch}} = \begin{cases}
    \max\left(\lfloor H / I \rfloor \times I,\; H_{\text{ModelD}}\right) & H < H_{\text{rot}} \text{ ise (yalnızca Regtest: } I=10,\; H_{\text{rot}}=800\text{)} \\
    \lfloor H / I \rfloor \times I - 1 & H \ge H_{\text{rot}} \text{ ise tohum yüksekliği (Mainnet } I=100\text{, Testnet/Regtest } I=10\text{)}
    \end{cases}
    $$
  
  Burada $H$ mevcut blok yüksekliğini (`nHeight`), $H_{\text{ModelD}}$ `UPGRADE_MODELD` yüksekliğini (Mainnet/Testnet/Regtest `200`), $I$ `quorumEpochInterval` aralığını (Mainnet `100`, Testnet/Regtest `10`) ve $H_{\text{rot}}$ Mainnet/Testnet'te $200$ (Regtest'te $800$) değerini temsil eder.

* **Kurul Seçimi**: Kurul üyeleri, önceki epok tohum sınırından (`seedHeight - 1` `evodb` ön-tohum anlık görüntüsü) elde edilen entropi seed (tohum) değeri ve masternode teminat outpoint verisine dayalı bir puanlama sistemi kullanılarak tüm aktif masternode'ların deterministik olarak sıralanmasıyla seçilir. Zincir üzerinde $N$'den az doğrulanmış Aktif Masternode bulunduğunda (`nVerifiedOnChainMNs < N`), mevcut tüm gerçek Aktif Masternode'lar kurula doğrudan dahil edilerek gerçek Masternode operatörlerinin koltukları korunur. $N$ üyeli kurulu tamamlamak için eksik kalan koltuklar, kota izolasyonlu yedek aday havuzlarından (en yüksek puanlı Coin-Lock ve ardından Fonlu PoW-Lock doğrulayıcıları) doldurulur; her bir aday strictly kota limitlidir (en fazla 1 Coin-Lock + en fazla 3 Fonlu PoW-Lock). Böylece Bizans izolasyonu korunur ve tek bir tarafın veya çoklu kilit kümesinin LLMQ imzalama gücünü ele geçirmesi engellenir.

---

### 3. Kurul İmzası Doğrulama Eşikleri
Sürüm 12 ve üzeri bloklar, blok başlığı hash'ini (`header.GetHash()`) doğrulayan kompakt bir kurul imzası yükü `vQuorumSig` (`FORMAT_COMPACT_AGG_BLS = 0x02` flat 99 baytlık O(1) birleşik BLS12-381 imza + 15-bit imzacı maskesi veya P2PK başlangıç yedeklerinde `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03`) içerir. `CQuorumSignature::Verify(msgHash, quorum, ...)` içinde `llmq::GetQuorumThreshold(N)` (`src/llmq.cpp`) ile kurul imzası doğrulama eşiği ($T$) şu şekilde hesaplanır:

* **Model D Aktivasyonundan Önce (Mainnet / Testnet üzerinde `!NetworkUpgradeActive(nHeight, UPGRADE_MODELD)`)**:
  Aktif LLMQ kurulları zorunlu hale gelmeden önce bootstrap sürecini kolaylaştırmak için kurul imzası doğrulaması atlanır ($T = 0$).
* **Model D Aktif Olduktan Sonra (Tüm Ağlar: Mainnet, Testnet, Regtest)**:
  `UPGRADE_HARDENING_V4` (`"Hardening_v4"`, tüm ağlarda Yükseklik `1`) kapsamında eşik değer, katı ve dinamik bir `2/3` BFT nitelikli çoğunluğu ($\lfloor 2N / 3 \rfloor + 1$) olarak ayarlanır:
  
  $$T = \lfloor 2N / 3 \rfloor + 1 \in \{4, 7, 8, 11\}$$
  
  Bu doğrultuda, Model D aktif olduktan sonra tüm ağlarda blok hash'inin kurul büyüklüğüne göre dinamik `2/3` BFT nitelikli çoğunluğu (`5'te 4`, `9'da 7`, `11'de 8` veya `15'te 11`, `GetTargetQuorumSize` ile uyumlu) tarafından imzalanması gerekir. *(V4 öncesi tarihsel formül: $\lfloor N / 2 \rfloor + 1 \in \{3, 5, 6, 8\}$, yani `5'te 3`, `9'da 5`, `11'de 6`, `15'te 8`.)*

---

### 4. Ekonomik Model ve Blok Ödülü Dağılımları
Model D, blok ödülünün nihai ve sürdürülebilir ekonomik paylaşımını zorunlu tutar. Dağıtım yapısı blok türüne göre değişiklik gösterir:

#### A. Proof-of-Work (PoW) Blokları
PoW (ADAM kooperatif madenciliği) yoluyla üretilen bloklarda, dağıtılabilir blok ödülü $R$ (%7,0 Geliştirici Hazinesi düşüldükten sonra) Seçenek A Model D + `UPGRADE_FAIRNESS` altında şu şekilde paylaştırılır:
* **Pasif Masternode Ödülü (%10)**: VRF tohumu modülo hesabı (`GetModelDPassiveMasternodePayee` içinde `seed.GetUint64(0) % vActiveMns.size()`) ile deterministik olarak seçilen aktif bir Masternode'a dağıtılır.
* **İmzacı-Odaklı LLMQ Ödülü (%10, 1-Blok Gecikmeli)**: $N \in \{5, 9, 11, 15\}$ kurul koltuğuna (`%10 / N`) bölünür ve **1-blok gecikmeyle yalnızca önceki bloğu imzaladıkları** `txPayee` içindeki hash-taahhütlü `"KTLQ"` `OP_RETURN` kurul makbuzu (`CQuorumSignature`, `99 B`, Mainnet, Testnet ve Regtest üzerinde birleşik `201` [ilk olarak `v2.1.1.0`'da Mainnet `202`] yükseklikli `UPGRADE_LLMQ_RECEIPT` ile) tarafından doğrulanan üyelere ödenir. Seçenek `1A` (`UPGRADE_HARDENING_V4` `M-4` PoSe adaleti) uyarınca LLMQ imzalamama **sıfır (`0`) PoSe cezası** doğurur (`-5` iyileşme başlık-taahhütlü katılım üzerinden işlerken `+5` PoSe yalnızca kaçırılan birincil koordinatörlere ve yedek ikamesiyle yeri dolan sessiz birincil ADAM komitesi üyelerine uygulanır); imzalamayan koltukların payı (tamamı `N/N` imzalanmadıkça artık dahil) `%50` Yakım + `%50` Hazine olarak ayrılır.
* **Kooperatif Katılımcılar (%60 — Çözülen Koltuk Başına Eşit `1/15` = `%4,00`)**: Zorunlu 33 baytlık sıkıştırılmış pubkey ile geçerli PoW çözümü sunan tüm **15 koltuğa (`8 MN + 2 Coin-Lock + 3 PoW-Lock + 2 Ücretsiz 0 KRISTA`)** kulvar ayrımı olmadan **eşit `%60 / 15 = %4,00`** dağıtılır. Çözülmeyen koltuklar **%0** alır ve sahipsiz paylar (`nUnclaimedPartSplit`) **%50 Otomatik Protokol Yakımına (`nExpectedBurn = nUnclaimedPartSplit / 2`)** ve **%50 Geliştirici Hazinesine (`nExpectedTreasury = nTreasurySplit + (nUnclaimedPartSplit - nExpectedBurn)`)** bölüştürülür.
* **Blok Çözücü / Kazanan (%20 + `nFees` — Tam Kurtarma Ödülü)**: Bloğu öneren kazanan PoBLS Koordinatörüne (Model D altında `%55` aktif MN tabanıyla orantılı `4.200 : 250 : 10` VRF ile seçilir) kesintisiz olarak ödenir. $t \ge 60\text{ sn}$ sonrasında sessiz bir birincil koltuk meşru aynı kulvar yedek doğrulayıcısı ile değiştirildiğinde (`vAdamMiners[i] != vExpectedMiners[i]`), yedek doğrulayıcı eşit `%4,00` koltuk payını %60'lık havuzdan alır ve Koordinatörün %20'lik ödülünden ceza düşülmez (yerine geçilen sessiz birincil DIP3 Masternode ise `M-4` kapsamında `+5` PoSe alır). Birincil doğrulayıcılar fırsatçı ikame ve dışlamaya karşı şu üç kural ile korunur: (1) yedek rotasyonu $t = 60\text{ sn}$'de başlamadan önce birincil Koordinatör münhasırlık penceresinin $t = 45\text{ sn}$'de dolması (`ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45`, slot-hizalı LLMQ görünüm değişimi `QUORUM_EQUIVOCATION_GUARD_SECS = 25` ve `QUORUM_MIN_SLOT_SETTLE_SECS = 15`), (2) deterministik aynı kulvar yedek rank sıralaması (`vStandbyMiners`) ve (3) geçerli birincil çözüm yerel olarak önbellekteyse `qblockprop` üzerinde LLMQ ikame vetosu ($t \ge 60\text{ sn}$) ile R35-1 `5 sn` birincil dışlama vetosu (`mapAdamSolutionFirstSeen >= 5 sn`).

#### B. Proof-of-Stake (PoS) Blokları
PoS (ikili staking + ADAM kooperatif doğrulaması) yoluyla üretilen bloklarda, dağıtılabilir blok ödülü $R$ Seçenek A Model D + `UPGRADE_FAIRNESS` altında simetrik biçimde şu şekilde paylaştırılır:
* **Pasif Masternode Ödülü (%10)**: VRF tohumu modülo hesabıyla (`GetModelDPassiveMasternodePayee`) deterministik olarak seçilen aktif bir Masternode'a dağıtılır.
* **İmzacı-Odaklı LLMQ Ödülü (%10, 1-Blok Gecikmeli)**: Önceki bloğun `"KTLQ"` makbuzundaki (`UPGRADE_LLMQ_RECEIPT`) imzacılarına (`%10 / N`; imzasız paylar `%50` Yakım + `%50` Hazine, sıfır PoSe cezası) ödenir.
* **Kooperatif Katılımcılar (%60 — Eşit `1/15` = `%4,00` Koltuk Payı)**: Geçerli PoW bulmacası çözen tüm komite koltuklarına eşit (`%60 / 15 = %4,00`) ödenir; sahipsiz paylar **%50 Otomatik Protokol Yakımına** ve **%50 Geliştirici Hazinesine** yönlendirilir.
* **PoS Staker (`%17 + nFees`) ve İmzacı Koordinatör (`%3`)**: %20 üretici payı Staker (`%17` + **PoS işlem ücretlerinin `nFees` %100'ü**, Model D öncesi `%20 + nFees`) ve seçilen imzacı Koordinatör (`%3`, Model D öncesi `%5`) arasında simetrik bölünür.

---

### 5. Madenci Kayıt Süresinin (`nRegPeriod`) Düşürülmesi
Eski konsensüs kurallarında ve Mainnet üzerinde, işlem yükünü azaltmak amacıyla kooperatif madencilerin kayıt geçerlilik süresi ~24 saat olarak tutulmuştur:

$$\text{nRegPeriod}_{\text{Mainnet / Legacy}} = 2880 \text{ blok}$$

Testnet ve Regtest üzerinde, hızlı test süreçlerinde aktif madenci listesinde eskiyen veya terk edilmiş madencilerin birikmesini önlemek ve blok üretimindeki olası gecikmeleri engellemek amacıyla Model D bu kayıt geçerlilik süresini düşürür:

$$\text{nRegPeriod}_{\text{Model D (Testnet / Regtest)}} = 100 \text{ blok}$$

Madenciler, blokzinciri üzerinde düzenli olarak madenci kayıt işlemi (miner registration transaction) göndererek kayıtlarını yenilemelidir.

## Geriye Dönük Uyumluluk
* **Geriye Dönük Uyumluluk ve UTXO Hijyeni (`UPGRADE_UTXO_HYGIENE`, Mainnet & Testnet `1` / Regtest `777`)**: `UPGRADE_UTXO_HYGIENE` (`v2.1.2.0`, `71004`) itibarıyla aynı bloğa düşen Model D alıcı çıktıları `scriptPubKey` bazında tekilleştirilir (PoW'da `vout[0]` içine katlanır), `nProtocolBurnSplit` sıfır-UTXO `OP_RETURN <"KTBRN">` (`BuildProtocolBurnScript`) çıktısına gider ve yüksekliğe-saf `%7` temel Geliştirici Hazinesi (`GetBlockBaseTreasurySplit`) `nTreasuryPayoutInterval` (`v2.1.3.1` [`71006`] itibarıyla Mainnet'te `240` blok / `2 saat`, ilk dönem `[2..240]` = `239` blok = `284,41 KRISTA` ve sonraki dönemlerde `240` blok = `285,60 KRISTA` [`v2.1.2.0`'da başlangıçta `2.880` / `24 saat`]; `20` Testnet; `10` Regtest) aralığında `GetEpochBaseTreasuryPayout` ile deterministik biçimde toplu ödenir; sahipsiz `%50` Hazine / `%50` Yakım payları ise yalnızca `> 0` olduğunda o blokta mutabakatlanır.
* Model D kuralları, blok `200`'de `UPGRADE_POMBL`, `UPGRADE_ADAM_V2` ve `UPGRADE_STAKE_MIN_DEPTH_V2` ile birlikte tek seferde devreye girer (`UPGRADE_POMBL` Mainnet/Testnet'te `200`, Regtest'te `300`; `UPGRADE_HARDENING_V4` tüm ağlarda `1`. blokta etkinleşir — aktif MN `>= 8` olduğu anda `8`-of-`15` Model D ADAM eşiğini uygular, yalnızca `< 8` iken koruyucu `5` veya Testnet'te `3` eşiğine düşer).
* `UPGRADE_MODELD` yüksekliğinin altındaki bloklarda dinamik `2/3` BFT (`UPGRADE_HARDENING_V4` altında `floor(2N/3)+1` ile `5'te 4`..`15'te 11`; V4 öncesi `5'te 3`..`15'te 8`) LLMQ `vQuorumSig` doğrulaması ve Model D ödül dağılımları uygulanmaz, böylece bootstrap davranışı korunur.

## Referans Uygulama
* Güncelleme aktivasyon bayrakları ve yükseklikleri: `src/chainparams.cpp`.
* Kurul imzası ve `"KTLQ"` makbuz mantığı: `src/llmq.cpp` içindeki `Verify`, `BuildCompactQuorumSignature`, `BuildLlmqReceiptScript`, `ExtractLlmqReceiptFromTx` ve `BuildBestPrevBlockQuorumSignature` fonksiyonları.
* Deterministik kurul epok planlaması: `src/llmq.cpp` içindeki `BuildDeterministicQuorum` ve `GetActiveQuorum` fonksiyonları.
* Ödül dağılımı, 1-blok gecikmeli makbuz, yakım ve epok hazine mantığı: `src/masternode-payments.cpp` içindeki `BuildProtocolBurnScript`, `IsUtxoHygieneActive`, `GetEpochBaseTreasuryPayout`, `GetExpectedBlockMintLimit`, `IsLlmqReceiptRequired`, `ComputeModelDLlmqPayments`, `FillBlockPayee`, `IsBlockPayeeValid` ve `ComputeModelDValidatorSeatPayments`, `src/masternode.cpp` içindeki `GetMasternodePayment`, `src/main.cpp`, `src/miner.cpp` ve `src/wallet/wallet.cpp`.
* Madenci kayıt geçerliliği kontrolü: `src/adam/adam_registration.cpp` içindeki `GetAdamMinerPool` fonksiyonu.
