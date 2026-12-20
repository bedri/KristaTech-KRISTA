# ADAM + PoBLS: 3 Katmanlı Rol Ayrımıyla Sybil-Sınırlı Çift Hatlı Konsensüs, Ultrametrik BLS Önerici Devri ve Tanık-İzole BFT Quorum Kesinliği

**Protokol Temeli:** `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`; 3 Epok: `BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`)  
**Belge Türü:** Bağımsız Konsensüs & Güvenlik Araştırma Makalesi (`doc/ADAM_PoBLS_Academic_TR.md`)  
**Anahtar Kelimeler:** Bizans Hata Toleransı (BFT), Kooperatif Hibrit Konsensüs, 3 Katmanlı Rol Ayrımı, Çift Hatlı Madenci Komitesi, Proof-of-BLS, Ultrametrik Uzaklık, BLS12-381 Toplu İmzalar, Tanık İzolasyonu, Hash-Taahhütlü KTLQ Makbuzları, Birikimli Ödül Defteri (`rewarddb`), Eşzamanlı İmza Koruması (Anti-Equivocation), Kısmi Eşzamanlılık.

---

## Özet

Hibrit Emek Kanıtı / Hisse Kanıtı (PoW/PoS) blokzincirleri, PoW'un dışsal termodinamik güvenlik tabanını hızlı deterministik kesinlik ve hisse uyumuyla birleştirmeyi hedefler; ancak çoğu zaman havuz merkezileşmesine, uyarlanabilir lider Hizmet Engelleme (DoS) saldırılarına, entropi öğütmeye (grinding), tanık şekillendirilebilirliğine (malleability), UTXO toz şişmesine ve kısmi eşzamanlılık altında kilitlenmelere (livelock) açık kalır. Bu çalışmada, **KristaTech (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`)** üzerinde zincir sıfırlaması olmaksızın (`Genesis hash`, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` değişmeden) konuşlandırılan bütünleşik **ADAM (A Decentralized Approach Model)** ve **PoBLS (Proof of BLS)** konsensüs mimarisinin kapsamlı biçimsel spesifikasyonu ve güvenlik ispat çerçevesi sunulmaktadır.

Protokolümüz, `15` tarihsel yükseltme bayrağından **`3` temiz epoka** (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`) konsolide edilmiş durum makinesi üzerinde konsensüs sorumluluğunu üç bağlantılı kriptografik alt sistem ve katı bir **3 Katmanlı Rol Ayrımı (`0 -> 250 -> 4.200 KRISTA`, KTIP-0016)** arasında ayrıştırır: (i) **Rol-Ayrışmış Çift Hatlı Madenci Komitesi ve MN Koordinatör Seçimi (ADAM)**; deterministik `KTDIP3` masternode'larını (`4.200 KRISTA`) `SelectAdamNodes` içinde ADAM madenci havuzundan (`minerPool`; `nAdamQuorumResilienceHeight = 16600` Mainnet / `1` TN-RT itibarıyla aktif olmayan/PoSe yasaklı MN sahip anahtarları da `GetAdamMinerPoolSnapshot` içinde çıkarılır) kesin biçimde çıkarıp yalnızca LLMQ kesinliği, Pasif MN (`%10`) ve PoBLS Koordinatörlüğü (`SHA256D(Seed_H || "ADAM_MN_COORD_V6")` ile `100`-blok VRF olgunlaşmış Aktif MN'ler üzerinden tekdüze seçim) rollerine ayırırken, MN-dışı **`10`-koltuklu** madenci komitesini (`ADAM_MODELD_MINERS_COUNT = 10`, başlangıç eşiği `nAdamThresholdModelD = 5` Mainnet/Regtest ve `3` Testnet, acil durum öncesi alt eşik `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`, **Aşama 4 Acil Durum Canlılığı** `nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` TN-RT ve `EMERGENCY_LIVENESS_TIMEOUT_SECS = 300` ile `300s -> 2`, `360s -> 1`, `420s+ -> 0`) zorunlu `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` sabitlemesi altında **`5` `Coin-Lock`** (`250 KRISTA` CLTV, `100+` onaylı girdi, blok başı maks `1` tx, tx başı `1` çıktı) ve **`5` kalıcı `Free Entry`** (`0 KRISTA`, uyarlanabilir `15–19` bit Mainnet `HashX11KVS`, `20`-blok meydan okuma tazeliği, `240`-blok kiralama, 150 tavan) koltuğuna çift yönlü taşmayla böler (tarihsel `10 KRISTA PoW-Lock` katmanı kaldırılmış olup `bad-txns-powlock-deprecated` ile reddedilir); (ii) **Durumsuz 4.080-Permütasyonlu Çok-Algoritmalı Emek & Ultrametrik PoBLS Yedek Devri**; $\mathbb{Z}_{2^{256}}$ üzerinde biyektif tek eş-asal çarpanlarla ağırlıklandırılmış $17$ tek geçişli özet fonksiyonunun 3-permütasyon zincirlerini ($M = 10$ tur) değerlendirirken duraksayan blok kurtarmasını `GetAdamFallbackCoordinatorCandidates` üzerinden (`>= 2` MN varken yalnız Aktif MN'ler arasında) $(\{0,1\}^{256}, \oplus)$ XOR bilet uzaklıklarına göre sıralar; ve (iii) `BuildDeterministicQuorum` ile kurulup (`16600+` Mainnet / `1+` TN-RT'de anlık görüntüden sağ kalan `< 5` ise epok ortası devir tamamlamasıyla) flat 99 baytlık O(1) kompakt BLS12-381 sertifikaları (`FORMAT_COMPACT_AGG_BLS = 0x02` veya P2PK başlangıç yedeğinde `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03`) üreten **Tanık-İzole BFT Uzun Ömürlü Masternode Quorumları (LLMQ)** ($N_Q \in \{5, 9, 11, 15\}$, eşik $\lfloor 2N_Q/3 \rfloor + 1$; $< 5$ MN önyüklemesinde `LLMQ_FALLBACK_COIN_LOCK_CAP = 2`); `10` aktif BLS12-381 etki alanı etiketi, `25sn` anti-equivocation koruması, `15sn` slot oturma penceresi, `90sn` kazılmamış kilit zaman aşımı (`QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90`), `vQuorumSig` alanının `CBlockHeader::GetHash()` hesabından kesin dışlanması ve (`202+` Mainnet / `201+` Testnet-Regtest itibarıyla `UPGRADE_MODELD + 1` üzerinden) blok `H` içindeki `txPayee` sonuna konulan hash-taahhütlü 99 baytlık `"KTLQ"` `OP_RETURN` 1-blok gecikmeli makbuzu ile **KTIP-0016 Model D `45/35/20` dağıtımını** ($M \ge 25$ kararlı durumda `%10` Pasif MN, `%35` İmzacı Odaklı LLMQ [`%35 / N_Q`; $M < 25$ erken aşamada $\%35 \cdot \max(1, M)/25$ ölçeklenip kalan kısım 1:1 ADAM'a aktarılır], `%35` `10`-koltuklu ADAM komitesi [çözülen koltuk başı `%3,50`], `%20` Üretici [PoS `%17` Staker + `%3` Koordinatör]; sahipsiz paylar `%50` `OP_RETURN <"KTBRN">` Yakım / `%50` Birikimli Hazine; `-5` KTLQ/Koord iyileşme, `+5` yalnız kaçırılan birincil Koord cezası, `0` LLMQ imzasızlık cezası) **KTIP-0015 Deterministik Birikimli Ödül Defteri (`rewarddb`)** (`4,20000000 KRISTA` Dönem 0 eşiği, `'U'` geri-alma kayıtlarıyla çökme-sonrası otomatik geri sarım) üzerinden uygular. Sınırlı-Sybil komite ve BFT kesinlik güvenliğini, şekillendirilemezliği, kilitlenme (livelock) yokluğunu, `45/35/20` Model D altında sansürün sıfır kârlılığını ve `12165` öncesi Mainnet'te en fazla $7$ komite ihmalinde (`12165+` Mainnet / `1+` TN-RT'de tüm MN-dışı madenci kesintisinde bile) ve $\le \lfloor (N_Q - 1)/3 \rfloor$ Bizans quorum hatası altında sınırlı-zamanlı blok kesinliğini kanıtlayan on adet güvenlik ve canlılık teoremi biçimselleştiriyoruz.

---

## 1. Giriş

Açık eşler-arası ağlarda çalışan konsensüs protokolleri eşzamanlı olarak **Güvenlik (Safety)** (hiçbir iki dürüst düğüm çelişen önekleri kesinleştirmez), **Canlılık (Liveness)** (geçerli işlemler eşzamanlılık sonrası sınırlı sürede kesinleşmiş bloklara girer), **Adalet / Sansür Direnci** (dürüst doğrulayıcılar hata olmaksızın dışlanmaz ve ekonomik olarak yıldırılamaz) ve açık kimlik üretimi altında **Sybil / Öğütme Direnci** özelliklerini sağlamak zorundadır [1, 2, 7].

Tek paradigmalı mimariler bu dört özelliği birlikte zorladıklarında yapısal darboğazlara çarpar. Nakamoto PoW [1] fiziksel emekle Sybil hâkimiyetini engeller ancak yalnızca olasılıksal kesinlik sunar ve endüstriyel ASIC/havuz merkezileşmesini tetikler. Saf PoS ve komite-tabanlı BFT protokolleri [2, 9, 10] enerji yoğunlaşmasını ortadan kaldırıp anlık kesinlik sağlasa da derin çatallarda maliyet-dışı simülasyona (nothing-at-stake) [5] ve önericiler slot öncesinde bilindiğinde hedefli lider DoS saldırılarına karşı hassastır. Önceki masternode tasarımları [3] iki katmanlı teminatlı quorumları tanıtmış olmakla birlikte; ücretsiz-giriş komite dolumuna karşı ince ayarlı kota izolasyonunu, BFT kesinlik katmanı ile madenci komitesi arasındaki temiz rol ayrımını, slot-hizalı anti-equivocation kurallarına bağlı kesin yedek zaman aşımı sınırlarını ve blok başlıkları ile eşik tanık sertifikaları arasındaki kriptografik izolasyonu tam olarak birleştirememiştir.

### Katkılar

Bu çalışma **ADAM + PoBLS (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`)** konsensüs ve güvenlik mimarisini altı temel katkı ekseninde kurar:

- **K1 (3 Epok Konsolidasyonu, 3 Katmanlı Rol Ayrımı & Sybil-Sınırlı Madenci Komitesi):** `15` tarihsel `UpgradeIndex` bayrağını **`3` temiz epoka** (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`) konsolide ediyor; `SelectAdamNodes` ve `ElectDualTrackValidators` işlevlerini katı **KTIP-0016 3 katmanlı ayrım** (`MN 4.200` / `Coin-Lock 250` / `Free Entry 0`, kaldırılan `10 KRISTA PoW-Lock` için `bad-txns-powlock-deprecated`; `16600+` Mainnet / `1+` TN-RT'de aktif olmayan/PoSe yasaklı MN sahiplerinin `GetAdamMinerPoolSnapshot` içinde çıkarılması) üzerinde biçimselleştiriyoruz. Aktif MN'lerin `minerPool`'dan çıkarılması ve `ADAM_MN_COORD_V6` ile `100`-blok olgun MN'ler arasından tekdüze seçilen Koordinatör + $\lfloor 2N_Q/3 \rfloor + 1$ BFT LLMQ kesinliği sayesinde, MN-dışı bir düşmanın $0$ Koordinatör ve $0$ LLMQ kesinlik yetkisine sahip olduğunu; ayrıca `5 Coin-Lock + 5 Free Entry` (`N = 10`, `nAdamThresholdModelD = 5`, `T_min = 3`, `12165+` Mainnet / `1+` TN-RT'de `300s+` sonrası `0`) yapısında $\ge 5$ dürüst `Coin-Lock` madencisi varken `Free Entry` kotasının hiçbir `Coin-Lock` koltuğunu yerinden edemediğini kanıtlıyoruz (*Teorem 3*).
- **K2 (10 Aktif Etki Alanlı BLS12-381 Sabitlemesi, Tanık İzolasyonu & `"KTLQ"` Makbuzları):** Soğuk/sıcak `KTDIP3` (`evodb`) ayrımı ile `BASE_NETWORK` (`H >= 1`) altında zorunlu MN-dışı `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` sabitlemesini (`"SYBILV4"` ve `Coin-Lock`; LevelDB `"adamregcache_v5"` / `"adampinstate_v4"`) inceleyerek; rogue-key bağışıklığını, bağlamlar arası tekrar-oynatılamazlığı, tohum öğütülemezliğini, `vQuorumSig` alanının `nVersion >= 12` için `CBlockHeader::GetHash()` dışına alınmasıyla başlık şekillendirilemezliğini ve `202+` Mainnet / `201+` TN-RT (`UPGRADE_MODELD + 1`, `IsModelDActive(nHeight - 1)`) itibarıyla diskte `block(H-1)` okumadan yalnızca `H-2` DIP3 durumu ve `H-1` başlık özetine karşı doğrulanan 99B `"KTLQ"` `OP_RETURN` makbuzları ile tanık-dövülebilirliğinden bağımsız 1-blok gecikmeli imzacı ilişkilendirmesini kanıtlıyoruz (*Teorem 4 ve Teorem 5*).
- **K3 (Durumsuz 4.080-Permütasyonlu Eş-Asal Özetleme Zinciri):** KRISTA'nın $17$ tek geçişli özet algoritması (`kUniformAlgos`, asimetrik `X11KVS` hariç) üzerindeki $M = 10$ turluk deterministik başlık/bulmaca zincirini tanımlayıp $\mathbb{Z}_{2^{256}}$ modülo tam biyektivite ve sıfır entropi kaybını ispatlıyoruz (*Teorem 1*).
- **K4 (Önbellekten Bağımsız PoBLS XOR Ultrametriği & Çift İmzalı Kooperatif PoS):** `GetAdamFallbackCoordinatorCandidates` (`>= 2` MN varken yalnız Aktif MN'ler) ve `RankValidatorsByPoBLSDistance` üzerinden $(\{0,1\}^{256}, \oplus)$ uzayında eşit olasılıklı $1/N_{\text{fb}}$ önerici adaletini kanıtlıyor (*Teorem 2*), `2.500 ms` PoW/PoS slot-açılış dönüşümünü biçimselleştiriyor ve `ActiveProposalGuard` çift-dal kilidi ile zorunlu iki-imzalı PoS doğrulamasını (`vAdamCoordinatorSig` + `vchBlockSig`, `Stake Min Depth v2` = `600` onay ile `#602+` Mainnet (Blok 2 ilk coinbase'den itibaren) canlı PoS + öz-yenilemeli `1x–3x` `PoL`) taşıyan çok-sekmeli P2P eş-imzalama protokolünü (`POSCOORDREQ`/`POSCOORDSIG`) sunuyoruz (*Algoritma 2, Teorem 6 ve Teorem 9*).
- **K5 (Kazılmamış Kilit Süresi Aşımıyla Anti-Equivocation Durum Makinesi):** `ComputeQuorumProposalSlot` ve `AllowQuorumSignature` kurallarını tanımlayarak, `25sn` equivocation koruması, `15sn` oturma gecikmesi, `mapCoordProposals` ve **`QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90`** mekanizmasının yükseklik başına BFT güvenliğini korurken kazılmamış sertifikalı blok kaynaklı kalıcı kilitlenmeleri nasıl önlediğini gösteriyoruz (*Algoritma 3, Teorem 7*).
- **K6 (Quorum Dayanıklılığı, `rewarddb` Yerleşimi & Sansür-Karşıtı `45/35/20` Ekonomi):** Boş-vektör yer tutucularını, `3.000 ms` ADAM / `1.000 ms` LLMQ (`5sn` eş birleştirme) müsamaha pencerelerini, `chainActive.Tip()` için gecikmiş `QUORUMSIGSHARE` kabulü + `BroadcastLateQuorumSigIfNeeded` + `BuildBestPrevBlockQuorumSignature` ayrık `0x02` BLS birleştirmesini, `5sn` R35-1 & `KTLQ` ihmal vetolarını (`>= 90sn` boşlukta devre dışı), $t \ge 60\text{sn}$ 2-hatlı (`Coin-Lock` / `Free Entry`) aynı-hat yedek devrini, $t \ge 120\text{sn}$ eşik gevşetmesini (`5 -> 3`), **Aşama 4 Acil Durum Canlılığını** (`nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` TN-RT, `EMERGENCY_LIVENESS_TIMEOUT_SECS = 300`: `300s -> 2`, `360s -> 1`, `420s+ -> 0` ve aktif MN Koordinatörü varken `< 3` [`0` dahil] MN-dışı madenci izni), **`nAdamQuorumResilienceHeight = 16600` (Mainnet; `1` TN-RT)** epok ortası LLMQ tamamlaması ve aktif olmayan MN dışlamasını, KTIP-0015 `rewarddb` birikimli ödemesini (`4,20 KRISTA` eşik, `'U'` undo otomatik geri sarım), güncel zincir-üstü PoSe adaletini (`-5` KTLQ/Koord, `+5` yalnız kaçırılan birincil Koord, `0` LLMQ imzasızlık) ve kararlı-durum `45/35/20` Model D ödemelerini (`%10/%35/%35/%20` + `M < 25` LLMQ ramp-in) modelleyerek sansür uygulayan koordinatör için $\Delta \Pi_{\text{coord}} \le 0$ olduğunu ve `12165` öncesi en fazla `7` komite ihmalinde (`12165+` sonrasında tam MN-dışı kesintide dahi) sınırlı sürede canlılık sağlandığını kanıtlıyoruz (*Teorem 8 ve Teorem 10*).

### Makale Düzeni

Bölüm 2 ağ, kriptografi, tehdit modellerini, konsolide 3 epoklu `UpgradeIndex` durum makinesini ve yetkili `v2.6.0.0` (`71013`) parametrelerini tanımlar. Bölüm 3 Sybil-sertleştirilmiş 3 katmanlı kayıt yapısını ve BLS12-381 anahtar sabitlemesini detaylandırır. Bölüm 4 ADAM VRF tohum zincirini, `ADAM_MN_COORD_V6` MN koordinatör seçimini ve 10 koltuklu Çift Hatlı madenci seçimini belirtir. Bölüm 5 çok-algoritmalı özetleme zincirini türetir. Bölüm 6 PoBLS yedek devri ve Kooperatif PoS eş-imzalamasını biçimselleştirir. Bölüm 7 dinamik BFT LLMQ yapısını, tanık izolasyonunu ve anti-equivocation durum makinesini sunar. Bölüm 8 yer tutucu dayanıklılığı, `rewarddb` yerleşimi, PoSe adaleti ve Teorem 3–10 ispatlarını kurar. Bölüm 9 literatür karşılaştırmasını yapar, eşzamanlılık sınırlarını özetler ve sonuçları sunar.

---

## 2. Sistem, Zamanlama, Kriptografi ve Düşman Modeli

### 2.1. Kısmi Eşzamanlılık ve P2P Zamanlama Disiplini

Konsensüs düğümleri **kısmi eşzamanlılık** [7] ile yönetilen açık bir eşler-arası ağ üzerinde çalışır: bilinmeyen bir Küresel Kararlılık Zamanı ($\text{GST}$) öncesinde ağ bölünmeleri veya düşman gecikmeleri protokol zamanlayıcılarını geçici olarak aşabilir; $\text{GST}$ sonrasında ise dürüst iletiler dürüst eşler arasında sınırlı $\Delta$ gecikmesi içinde yayılır. Hedef blok aralığı `nTargetSpacing = 30 sn` (`Regtest` üzerinde `10 sn`), `UPGRADE_MODELD` ($H \ge 200$) ile devreye giren `TimeProtocolV2` `15`-saniyelik slot sınırlarıyla hizalanmıştır. Konsensüs güvenliği (*Teorem 3–7*) yalnızca kriptografik varsayımlara ve eşik aritmetiğine dayanır ve tam asenkroni altında bile değişmez kalır; canlılık (*Teorem 10*) ise $\Delta$'nın slot artış zaman aşımlarına (`15sn` oturma / `30sn` yedek / `45sn` devir bütçeleri) uymasıyla garantilenir.

### 2.2. Kriptografik Varsayımlar

Güvenlik parametresi $\lambda = 128$ altında:
1. **Özet Rastgele Kâhinleri (ROM):** $\text{SHA256D}$, `HashX11KVS` (`7`-seviyeli `127`-dallı özyinelemeli CPU kayıt özeti) ve `kUniformAlgos` içindeki $17$ tek geçişli fonksiyonun tamamı bağımsız çarpışma- ve öngörüntü-dirençli rastgele kâhinler olarak modellenir.
2. **Eşleştirmeler & Sahiplik Kanıtı (PoP):** BLS12-381 (`supranational/blst`, $\mathbb{G}_1$ açık anahtarları `48 B`, $\mathbb{G}_2$ imzaları `96 B`, eşleştirme $e: \mathbb{G}_1 \times \mathbb{G}_2 \rightarrow \mathbb{G}_T$) co-CDH zorluğunu sağlar; rogue-key sadeleştirmesi ise açık PoP (`BLS_POP_..._KRISTA_DIP3_POP_V1_` ve `OP_2DROP` madenci PoP) ile 10 ayrık aktif protokol etiketi üzerinden etki alanı ayrımıyla önlenir [8].
3. **Standart İmzalar:** İşlem girdileri ve PoS blok imzaları (`vchBlockSig`), kanonik BIP66 düşük-S kodlamasını zorunlu kılan `secp256k1` (`VerifyStrictDER`) kullanır.

### 2.3. Tehdit Modeli

Düşman $\mathcal{A}$ Olasılıksal Polinom Zamanlıdır (PPT); MN-dışı madenci alt kümelerini (`Free Entry` kayıt tavanı `150` ile sınırlı olmak üzere `5` `Free Entry` ve en fazla `5` `Coin-Lock` koltuğunun tamamını) ve aktif LLMQ masternode'larının kesin Bizans azınlığı $f \le \lfloor (N_Q - 1)/3 \rfloor$'ünü kontrol edebilir ve şu eylemleri gerçekleştirebilir:
- Uyarlanabilir kayıt bulmacası sınırları (`15–19` bit Mainnet `HashX11KVS`) ve `150`-anahtar havuz tavanı içinde keyfi teminatsız `Free Entry` (`0 KRISTA`) Sybil anahtarları türetmek;
- Hatalı, sabitlemesiz, kaldırılmış `10 KRISTA PoW-Lock` biçimli veya çakışan `ProRegTx` / madenci kayıt betikleri göndermek;
- Elindeki Bizans azınlık MN anahtarlarından biri Koordinatör $C^*$ seçildiğinde dürüst komite çözümlerini veya lag-1 `"KTLQ"` paylarını geciktirmek, sansürlemek ya da seçici biçimde dışlamak;
- Bir slot içinde çelişen `qblockprop` teklifleri sunmak, etki alanları arası imza tekrar oynatmak, farklı blok özetleri tetiklemek için tanık permütasyonları denemek veya maliyetsiz çatal stake etmek.

$\mathcal{A}$'nın $\ge \lceil 2N_Q/3 \rceil$ LLMQ masternode çoğunluğunu ele geçirmediği ve $\text{negl}(\lambda)$ olasılığı dışında ROM/co-CDH varsayımlarını kıramadığı varsayılır. Özellikle $\mathcal{A}$ hiçbir `4.200 KRISTA` KTDIP3 Masternode kontrol etmiyorsa (`0` MN), hem `ADAM_MN_COORD_V6` Koordinatör seçiminde hem PoBLS yedek seçiminde ($\ge 2$ MN varken) hem de BFT LLMQ kesinliğinde **$0$ yetkiye** sahiptir.

### 2.4. Konsolide 3 Epoklu `UpgradeIndex` Durum Makinesi ve Yetkili Parametreler (`v2.6.0.0` / `71013`)

`v2.3.1.0` sürümüyle (`src/consensus/params.h`, `src/consensus/upgrades.cpp`, `src/chainparams.cpp`), tarihsel olarak her zaman aktif olan `7` bayrak ile `15` eski yükseltme girdisi Mainnet/Testnet mutabakatında sıfır sapma ve sıfır zincir sıfırlamasıyla **`3` temiz `Consensus::UpgradeIndex` girdisine** indirilmiştir (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013` bu 3-epoklu zemin üzerinde KTIP-0013 pazar yeri, Aşama 4 Acil Durum Canlılığı ve quorum dayanıklılığını sürdürür; `UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, `UPGRADE_POMBL` artık `UpgradeIndex` enum girdisi değildir):

1. **`BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0`):** Temel ağ ve Blok `1`'den (`nHeight >= 1`) itibaren kalıcı olarak yürürlükte olan kurallar: SegWit/Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` kompakt bloklar), UTXO Hijyeni (`OP_RETURN <"KTBRN">` sıfır-UTXO yakımı, `240`-blok epok temel hazinesi), Uyarlanabilir Kayıt PoW (`HashX11KVS`, `15–19` bit Mainnet / `12–16` Testnet / `8–12` Regtest, `20`-blok meydan okuma tazeliği, `240`-blok kiralama, 150 tavan), `<blsPubKey><blsPoP>OP_2DROP` sabitlemesi, `KTDIP3` Deterministik Masternode'lar (`protx`, `v3` `1..5` çoklu alıcı $\ge 2000$ bps, `MAX_PROTX_PAYLOAD_SCRIPT_SIZE = 2048`, BLS12-381), KTIP-0013 Güvensiz Paylaşımlı Masternode'lar (`OP_CTV`, `MuSig2`, BIP-371/373 PSBT, `COOP_EXIT_SEQUENCE = 0xfffffffd` Anında İşbirlikçi Çıkış, P2P `shmnoffer` `71011` / `shmnjoin` & `shmnocancel` `71013`) ve KTIP-0015 Deterministik Birikimli Ödül Defteri (`rewarddb`, `'U'` geri-alma kayıtlarıyla başlangıç çökme-sonrası otomatik geri sarım).
2. **`UPGRADE_MODELD` (`"ModelD"`, Mainnet, Testnet ve Regtest'te yükseklik `200`):** PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2 (`15sn` slotlar), P2PKH blok imzaları, Stake Min Depth v2 (`600` onay Mainnet $\rightarrow$ Blok 2 ilk coinbase'den `#602+` bloklarında canlı; `30` Testnet; `2` Regtest), `10`-koltuklu ADAM/PoMBL işbirlikçi madencilik, PoBLS koordinatör devri ve KTIP-0016 Model D (`45/35/20`) ekonomisini birleştiren Tek Birleşik Hibrit Geçiş Epoku. 1-blok gecikmeli `"KTLQ"` LLMQ makbuzları `nAdamQuorumEnforcementHeight = 200` üzerinden Mainnet'te `202+` (`vQuorumSig` `201+`) ve Testnet/Regtest'te `UPGRADE_MODELD + 1` (`201+`) yüksekliğinde devreye girer (`nTreasuryGovernanceStartHeight = 200`). Ek yükseklik kapıları: `nAdamEmergencyLivenessHeight = 12165` (Mainnet; `1` TN/RT) ve `nAdamQuorumResilienceHeight = 16600` (Mainnet; `1` TN/RT).
3. **`UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NO_ACTIVATION_HEIGHT = -1`):** Standart test/yükseltme çerçevesi yer tutucusu.

**Tablo 1: Yetkili Konsensüs ve Zamanlama Parametreleri (`v2.6.0.0` / `71013`)**

| Kategori | Parametre / Sabit | Mainnet Değeri | Konsensüs / Güvenlik Rolü |
| :--- | :--- | :--- | :--- |
| **Sürüm & Epoklar** | `PROTOCOL_VERSION`, `MIN_PEER_PROTO_VERSION`, `BASE_NETWORK` / `UPGRADE_MODELD` | `71013`, `71012` (`71011` `shmnoffer`, `71013` `shmnjoin`/`shmnocancel`), `0` / `200` | `3`-epoklu `UpgradeIndex`; Blok `1+` kalıcı kurallar; `200` hibrit Model D; `202+` Mainnet (`201+` TN/RT) `"KTLQ"` |
| **Başlangıç Zorluğu** | `powLimit`, `nAdamDifficultyShiftV2`, `nStakeMinDepthV2` | `(~0) >> 20`, `6`, `600` (`30` TN) | `0x1e0ffff0` (`~30sn` bloklar); $\text{scaledTarget} = \min(\text{Target} \ll 6, \text{powLimit})$; `#602+` Mainnet canlı PoS |
| **3 Katmanlı Roller** | `MN` (`4.200`), `Coin-Lock` (`250`), `Free Entry` (`0`) | LLMQ/Pasif/Koord; `5` + `5` (`10`) | MN'ler `minerPool`'dan dışlanır; `ADAM_MODELD_MINERS_COUNT = 10` (`10 KRISTA` kaldırıldı) |
| **ADAM Eşikleri** | `nAdamThresholdModelD`, `ADAM_MODELD_MIN_RELAXED_THRESHOLD`, `nAdamEmergencyLivenessHeight` | `5` (`3` TN), `3`, `12165` (`1` TN/RT) | `nAdamQuorumEnforcementHeight = 200` (`0` TN/RT); `300s+` sonrası `2/1/0` (`300s/360s/420s+`) |
| **Quorum Dayanıklılığı** | `nAdamQuorumResilienceHeight` | `16600` (`1` TN/RT) | Epok ortası LLMQ tamamlaması (`< 5` sağ kalan) + aktif olmayan MN sahibi dışlama |
| **VRF & MN Koord.** | `ADAM_VRF_KEY_MATURITY`, `nProUpRegCooldownBlocks`, `ADAM_MN_COORD_V6` | `100` blok, `100` blok, Tekdüze MN | Olgunlaşmış Aktif MN'ler üzerinde tekdüze koordinatör çekilişi (`0` MN'de soğuk başlangıç yedeği) |
| **Müsamaha & Slot** | `ADAM_SOLUTION_GRACE_WINDOW_MS`, `LLMQ_SIG_GRACE_WINDOW_MS`, `ADAM_SLOT_PRIORITY_WINDOW_MS` | `3.000 ms`, `1.000 ms` (`5sn` eş), `2.500 ms` | `10/10` teslimat, quorum imzası toplama ve `2,5sn` PoW/PoS slot dönüşümü + `800 ms` PoS açık artırması |
| **Artış Takvimi** | Yedek Coord / Devir / Gevşetme / Acil | `45sn` (`30sn`) / `60sn` / `120sn` (`60sn`) / `300sn` (`60sn`) | Acil öncesi taban `3`; `12165+` Mainnet (`1+` TN/RT) acil taban `0` |
| **LLMQ Kilit Durumu** | `EQUIVOCATION_GUARD` / `SLOT_SETTLE` / `UNMINED_LOCK_EXPIRY` | `25sn` / `15sn` / `90sn` | Slot-hizalı anti-equivocation + kilitlenme kurtarma (`5sn` sınır müsamahası) |
| **KTIP-0015 & PoSe** | `rewarddb` Eşik / İneks. / Toz / Kotası, `5sn` veto, PoSe | `4,20 KRISTA` / `2.880` / `259.200` / `16`, `-5`/`0`/`+5` | `-5` KTLQ/Koord iyileşme; `+5` yalnız kaçırılan birincil Koord; `0` LLMQ imzasızlık; `120` blok revive |

---

## 3. Sybil-Sertleştirilmiş 3 Katmanlı Kimlik, Kayıt ve BLS12-381 Anahtar Sabitleme

Eski bellek içi `mnodeman` oylaması ve eski zincir-içi MN kalp atışları (`mnpingstate_v3`) tamamen kaldırılmış olup her kimlik kesin biçimde UTXO/`evodb` durumuna ve kriptografik anahtarlara bağlanır (`src/evo/deterministicmns.cpp`, `src/adam/adam_registration.cpp`, `src/crypto/bls.cpp`):

### 3.1. KTDIP3 Deterministik Masternode'lar (`BASE_NETWORK` — `4.200 KRISTA`)

Aktif Masternode'lar `4.200 KRISTA` harcanmamış teminat kilitleyip özel `ProRegTx` (`nVersion == 2`, zorunlu `blsPoP`, sıkıştırılmış `pubKeyOwner`) işlemiyle kaydolur; hizmet uç noktalarını `ProUpServTx`, anahtar rotasyonlarını `ProUpRegTx` ve iptalleri `ProUpRevTx` ile günceller. Sıcak düğüm operatörleri yalnızca `blsPubKeyOperator` tutar; soğuk teminat fonlarına (`pubKeyOwner`) erişemez. İki bekleme süresi kimlik kararlılığını korur:
- `consensus.nProUpRegCooldownBlocks = 100` (`nOperatorKeyHeight` üzerinden `bad-proupreg-cooldown`) operatör BLS anahtar rotasyonlarını sınırlar;
- `consensus.nPoseReviveCooldownBlocks = 120` (`Testnet`/`Regtest`: `12`) anlık PoSe yasaklama döngülerini engeller.

KTIP-0016 uyarınca `KTDIP3` Masternode'ları `SelectAdamNodes` akışında `minerPool`'dan kesin biçimde dışlanır; yalnızca dinamik LLMQ oylamasına (`%35`), Pasif MN çekilişine (`%10`) ve PoBLS Koordinatörlüğüne (`Primary` + `>= 2` MN varken yedek devir; PoS'ta `%3` Koordinatör payı) katılır. Tüm DIP3 imzaları (`ADAM_VRF`, `ADAM_COORD`, `LLMQ_BLOCK`, `POS_COORD_REQ`), **boş `ecdsaSig`** gerektiren `VerifyDip3OperatorBLS` (`SignBLSOperatorOnly`) ile doğrulanır ve PoSe-yasaklı/iptal edilmiş durumlarda hata durumunda reddedilir (fail-closed).

### 3.2. Masternode Dışı İki Madenci Kayıt Hattı ve BLS Sabitlemesi (`BASE_NETWORK`)

`BASE_NETWORK` (`H >= 1`) altında `10 KRISTA` fonlu `PoW-Lock` katmanı kaldırılmıştır: `0` değerinden büyük tüm `MatchPoWLockRegistration` çıktıları `CheckTransaction` (`src/consensus/tx_verify.cpp`), `AcceptToMemoryPoolWorker`, `CheckBlock` ve `ConnectBlock` katmanlarında **`"bad-txns-powlock-deprecated"`** ile koşulsuz reddedilir (`MatchPoWLockRegistration` yalnızca `0 KRISTA` `Free Entry` kaydı `IsZeroCoinPoWTransaction` için korunur). Yalnızca **iki** MN-dışı madenci kayıt yolu aktiftir: **`Coin-Lock` (`250 KRISTA`)** ve **`Free Entry / Zero-Coin PoW` (`0 KRISTA`)**.

Her iki MN-dışı kayıt çıktısı da `AcceptToMemoryPoolWorker`, `CheckBlock`, `CheckInputs` ve `ExtractBlockMinerRegEntries` katmanlarında özdeş olarak zorlanan `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` önekini koymak ZORUNDADIR (`CheckRegistrationBlsBinding` eksik öneki `bad-txns-minerreg-missing-bls`, geçersiz PoP'u `bad-txns-minerreg-bls-pop` ve başka bir sahibe bağlı anahtarı `bad-txns-minerreg-dup-bls` hatasıyla reddeder). Doğrulanan kayıtlar LevelDB **`"adamregcache_v5"`** içinde kalıcılaşır ve `(blsPubKey, nHeight, blockHash)` üçlüsünü çatal-duyarlı `CAdamBlsPinCache` (**`"adampinstate_v4"`** içinde `PinBLSPubKey` + `MakeActiveChainPinPredicate`, `src/txdb.h`) içine sabitler; böylece yetim çatallardaki bağlamalar reorg anında otomatik geçersizleşir. `VerifyAdamOrDip3Signature` imzalamayı **yalnızca kayıtlı sabit BLS anahtarıyla** sınırlar.

**Tablo 2: 3 Katmanlı Katılım Yolları ve BLS12-381 Sabitlemesi (`v2.6.0.0`)**

| Katılım Katmanı | Rol / Komite Kotası | Sermaye Kilidi / Tx Sınırları | Bulmaca & Öngörüntü Bağlaması | Olgunluk & Ömür / TTL | Koordinatör Uygunluğu |
| :--- | :---: | :--- | :--- | :--- | :---: |
| **KTDIP3 Masternode** | Yalnız LLMQ / Pasif / Koord (`vAdamMiners` dışı) | `4.200 KRISTA` harcanmamış; DIP3 v2 `ProRegTx` | `blsPoP` (`PROTX_POP` DST) | `100` blok VRF olgunluğu; geçerliyken süresiz | Birincil (`ADAM_MN_COORD_V6`) + Yedek (`>= 2` MN) |
| **Coin-Lock (`lock`)** | Hat 1 (`5` koltuk, `%17,5`) | `250 KRISTA` CLTV; `100+` onaylı girdi; maks `1` çıktı/tx, `1` tx/blok | `<blsPubKey><blsPoP>OP_2DROP`; `33B` pk | `100` blok VRF olgunluğu; `2.880+` blok (`100` TN/RT Model D) | `0` (MN varken; yalnızca `0`-MN soğuk başlangıç yedeği) |
| **Free Entry (`Zero-Coin`)** | Hat 2 (`5` kalıcı koltuk, `%17,5`) | `0 KRISTA` (`0x01:0` nöbetçi); maks `1` tx/blok, `150`-anahtar tavanı | `"KRZC"\|\|H(chal\|\|blsPk)\|\|pk\|\|"SYBILV4"\|\|nonce`; uyarlanabilir `15–19` bit Mainnet (`12–16` TN, `8–12` RT) `HashX11KVS` | `20`-blok meydan okuma (`18` mempool); `240`-blok kira (`50` TN/RT Model D) | `0` (MN veya `Coin-Lock` varken) |

> **Uyarlanabilir `Free Entry` Zorluk Ölçeklemesi (`GetAdaptivePoWExtraBits`):** Blok `1+` itibarıyla (`BASE_NETWORK`), `GetAdaptiveZeroCoinPoWLimit` aktif `Zero-Coin` madenci sayısına ($n_{\text{ZC}}$) göre taban zorluğa (`15` bit Mainnet, `12` Testnet, `8` Regtest) `0..4` ek önde gelen sıfır biti ekler: $0$ ($n_{\text{ZC}} < 15$), $+1$ ($15 \le n_{\text{ZC}} < 35$), $+2$ ($35 \le n_{\text{ZC}} < 70$), $+3$ ($70 \le n_{\text{ZC}} < 110$) ve $+4$ ($n_{\text{ZC}} \ge 110$, Mainnet toplam `19` bit). Bu mekanizma, dürüst CPU/GPU girişini açık tutarken yüksek hacimli Sybil anahtar üretiminin marjinal CPU maliyetini üssel olarak artırır.

### 3.3. 10 Aktif Etki Alanlı BLS12-381 Ayrımı

`GetBLSDomainTag(BLSDomain)` (`src/crypto/bls.cpp`) her kriptografik işlemi IETF standardıyla uyumlu tekil bir şifre takımı DST dizgesine bağlar (toplam `10` aktif protokol etiketi + geriye dönük `LEGACY_DEFAULT`):
- PoP etiketi (`1`): `BLS_POP_BLS12381G2_XMD:SHA-256_SSWU_RO_POP_KRISTA_DIP3_POP_V1_` (`BLSDomain::PROTX_POP`);
- Dokuz operasyonel imza etiketi (`9`): `BLS_SIG_BLS12381G2_XMD:SHA-256_SSWU_RO_NUL_KRISTA_<ROL>_V1_`, `<ROL>` $\in$ `{ADAM_VRF, ADAM_COORD, ADAM_SOL, LLMQ_BLOCK, LLMQ_TREASURY, POS_BLOCK, POS_COORD_REQ, PROTX_UPSERV, PROTX_UPREV}`.

---

## 4. ADAM Seçim Katmanı: Yuvarlanan VRF Tohumları, MN Koordinatör Seçimi ve 10-Koltuklu Çift Hatlı Kotalar

### 4.1. Yuvarlanan VRF Tohum Evrimi (`ComputeNextAdamSeed`)

`UPGRADE_MODELD` ($H \ge 200$) itibarıyla $H$ yüksekliğindeki blok, $\text{Seed}_H$ değerini $(H-1)$ bloğunun VRF kanıtından deterministik olarak hesaplar (`src/adam/adam_cache.cpp` `ComputeNextAdamSeed`):

$$\text{Seed}_H = \text{SHA256D}\left(\text{Seed}_{H-1} \mathbin{\Vert} \text{blsPubKey}_{H-1}[48\text{B}] \mathbin{\Vert} \text{blsSig}_{H-1}[96\text{B}]\right)$$

Burada $\text{blsSig}_{H-1} = \text{Sign}_{sk_{C^*}}\big(\text{Seed}_{H-2}; \text{DST}_{\text{ADAM\_VRF}}\big)$, blok başlığı özeti `CBlockHeader::GetHash()` hesaplanmadan **önce** `vAdamVRFProof` içine gömülerek sonraki epok tohumunu $(H-1)$ bloğunun değişmez kimliğine kriptografik olarak mühürler.

### 4.2. Rol-Ayrışmış MN Koordinatörü ve 10-Koltuklu Çift Hatlı Madenci Komitesi

Yükseltme sınırları veya havuz mutasyonları arasında önbellek bulaşmasını önlemek için `SelectAdamNodes` (`src/adam/adam_election.cpp`), önbelleğini `(seed, minCount, threshold, pool, masternodes, coinLocks, bootstrap, vrfMatured)` demetiyle indeksler. Algoritma 1, `v2.6.0.0` kesin seçim prosedürünü tanımlar.

```text
Algoritma 1: SelectAdamNodes & ElectDualTrackValidators (KTIP-0016, N = 10 Madenci + MN Koord.)
Girdi: Yuvarlanan Seed_H, Yükseklik H, Havuz Pool (MN M, Coin-Lock CL, Bootstrap BS, Free Entry ZC), VRF Olgun M_vrf
Çıktı: Birincil Madenci Komitesi V[0..9], Aynı-Hat Yedek Listesi S_standby, Birincil Koordinatör C*

1. Rol Ayrımı (KTIP-0016):
   minerPool = { pk in Pool : pk not in M }.   // Aktif Masternode'lar ADAM madenci komitesinden KESİN dışlanır!
   (`nAdamQuorumResilienceHeight = 16600` Mainnet / `1` TN-RT itibarıyla aktif olmayan/PoSe yasaklı MN sahipleri `GetAdamMinerPoolSnapshot` içinde çıkarılır.)
   12165 öncesi Mainnet'te |minerPool| < min(threshold, 3) ise false döndür.
   H >= nAdamEmergencyLivenessHeight (12165 Mainnet / 1 TN-RT) iken |M| > 0 ise |minerPool| < 3 (0 dahil) kabul edilir.

2. Birincil Koordinatör Seçimi (ADAM_MN_COORD_V6):
   - Eğer M boş değilse:
       drawMns = (M kes. M_vrf) boş değilse (M kes. M_vrf), aksi halde tüm M.   // ADAM_VRF_KEY_MATURITY = 100
       hCoord = UintToArith256(SHA256D(Seed_H || "ADAM_MN_COORD_V6")).
       C* = drawMns[hCoord mod |drawMns|].   // Tüm olgun Aktif MN'ler üzerinde tekdüze 1/|drawMns| seçim
   - Aksi hâlde (0 Aktif MN soğuk başlangıç yedeği):
       minerPool'u Rank(pk) = SHA256D(Seed_H || pk) artan sırada diz;
       öncelikle (olgunlaşmış CL) -> CL -> BS -> ZC'den C*'ı seç (|minerPool| > 10 ise C*'ı minerPool'dan çıkar).

3. 10-Koltuklu Madenci Komitesi Seçimi (ElectDualTrackValidators, minCount = 10):
   Her pk in minerPool için Rank(pk) = SHA256D(Seed_H || pk) (33B sıkıştırılmış pubkey) hesapla; artan diz.
   Havuzu iki MN-dışı alt-listeye ayır: vCoinLockRanked (CL) ve vFreeRanked (BS U ZC).
   a) Birincil Kota Tahsisi (5 Coin-Lock + 5 Free Entry):
      nTakeCoinLock = min(|vCoinLockRanked|, 5)
      nTakeFree     = min(|vFreeRanked|, min(5, 10 - nTakeCoinLock))
   b) Çift Yönlü Taşma (nTakeCoinLock + nTakeFree < 10 ise):
      Kalan boşlukları önce fazladan vCoinLockRanked ile, hâlâ boşluk varsa fazladan vFreeRanked ile doldur.
   c) Seçilen (nTakeCoinLock + nTakeFree) koltuğu Rank(pk) artan sırada sıralayarak V[0..|V|-1] çıktısını kur.
   d) Kalan kullanılmamış vCoinLockRanked ve vFreeRanked elemanlarını Rank sırasıyla S_standby listesine yaz.
```

---

## 5. Durumsuz Çok-Algoritmalı Blok Özetleme Zinciri ve Bulmaca Hattı

### 5.1. Düzgün Tek-Geçişli Seçici & V12 3-Permütasyon Çözücü

`BASE_NETWORK` (`H >= 1`) altında KRISTA, komite bulmaca algoritmalarını `kUniformAlgos` kümesiyle sınırlar (`17` algoritma: `blake`, `bmw`, `groestl`, `jh`, `keccak`, `skein`, `luffa`, `cubehash`, `shavite`, `simd`, `echo`, `DoubleSHA256`, `hamsi`, `fugue`, `shabal`, `whirlpool`, `haval`) ve asimetrik `127`-dallı CPU avantajını önlemek için `11` indeksli `X11KVS`'i **açıkça dışarıda bırakır** (`X11KVS` yalnızca `"SYBILV4"` `Free Entry` kayıt kimlik kapısında kullanılır).

Sürüm 12 blokları (`UPGRADE_MODELD = 200`) için `GetAdam3PermutationAlgos(hashPrevBlock, MinerPubKey_i)` (`src/adam/adam_puzzle.cpp`) tekrarsız 3 **ayrı** indeks çeker ($P(17,3) = 4.080$ permütasyon). `Challenge = Seed_H || CompactSize(MinerPubKey_i) || MinerPubKey_i || LE32(Nonce_i)` ve koltuk indeksi $k_i = \text{minerIdx} + 1$ verilmişken MN-dışı madenci $i$ şu eşitsizliği sağlayan nonce arar:

$$\text{PuzzleHash} = \text{Hash}_{\text{algo}_1}\!\Big(\big(\text{Hash}_{\text{algo}_2}\big((\text{Hash}_{\text{algo}_3}(\text{Challenge}) \cdot k_i) \bmod 2^{256}\big) \cdot k_i\big) \bmod 2^{256}\Big) \le \text{scaledTarget}$$

Burada $\text{scaledTarget} = \min(\text{Target} \ll \text{nAdamDifficultyShiftV2}, \text{powLimit})$ şeklindedir (`nAdamDifficultyShiftV2 = 6`). Her madenci `PuzzleHash` değerini `BLSDomain::ADAM_SOL` altında sabit BLS anahtarıyla imzalar (`vAdamSolutions[i]`).

### 5.2. Durumsuz Blok Başlığı Özetleme Zinciri (`CBlockHeader::GetHash()`)

Başlık özetleme sırasında (`src/primitives/block.cpp`) `vAdamCoordinatorSig` ve **`vQuorumSig` (V12 izole tanığı)** alanları hariç tutulur; `vAdamMiners`, `vAdamSolutions` ve `vAdamVRFProof` dâhil edilir. $M = |\text{vAdamMiners}|$ ($M = 10$ Model D komitesi için, üst sınır `32`) olmak üzere her $i \in \{0, \dots, M-1\}$ turu için:
1. `roundHash_i = SHA256D(hashPrevBlock || LE32(i))` ve tek eş-asal çarpan $m_i = \max(3, \text{roundHash}_i[0] \mid 1)$ hesapla.
2. $X_0 = \text{SerializedHeader}$ ve $X_{i>0} = H_{i-1}$ alarak $m_i$ ile modüler çarpılan 3-permütasyon bileşik özetini değerlendir:

$$H_i^{(3)} = \text{Hash}_{\text{algo}_3}(X_i), \quad H_i^{(2)} = \text{Hash}_{\text{algo}_2}\big((H_i^{(3)} \cdot (i+1)) \bmod 2^{256}\big), \quad H_i = \Big(\text{Hash}_{\text{algo}_1}\big((H_i^{(2)} \cdot (i+1)) \bmod 2^{256}\big) \cdot m_i\Big) \bmod 2^{256}$$

Son değer $H_{M-1}$ kanonik `CBlockHeader::GetHash()` çıktısıdır.

**Teorem 1 ($\mathbb{Z}_{2^{256}}$ Modülo Biyektivite ve Sıfır Entropi Kaybı).** *Tek çarpan $m_i \ge 3$ olan her tur $i$ için $\phi_i(x) = (x \cdot m_i) \bmod 2^{256}$ modüler çarpma operatörü $\mathbb{Z}_{2^{256}}$ üzerinde bir biyeksiyondur; sıfır min-entropi kaybı üretir ve çok-turlu çakışma yozlaşmasını engeller.*

*İspat.* `1` ile bitsel VEYA (OR) işlemi $m_i$'nin en düşük anlamlı bitini sabitler, yani $m_i \equiv 1 \pmod 2$. Modülüs $2^{256}$ yalnızca $2$ asal çarpanından oluştuğundan $\gcd(m_i, 2^{256}) = 1$ geçerlidir ve $m_i \in \mathbb{Z}_{2^{256}}^{\times}$ birimler grubundadır. Euler totient teoremi uyarınca $m_i$ tekil bir terse ($m_i^{-1} = m_i^{2^{255}-1} \bmod 2^{256}$) sahiptir. Dolayısıyla $x \mapsto (x \cdot m_i) \bmod 2^{256}$ tüm $2^{256}$ özet üzerinde birebir ve örtendir; Model D'deki $M = 10$ turun tamamında çarpışma entropisini korur ve $i \ne j$ indeksleri arasındaki yer değiştirme simetrisini kırar. $\blacksquare$

---

## 6. PoBLS Ultrametrik Yedek Devri ve Kooperatif Hibrit PoS Eş-İmzalaması

### 6.1. PoBLS Uzaklık Uzayı ve Yansız MN Yedek Sıralaması

Birincil MN Koordinatörü $C^*$, `FALLBACK_COORDINATOR_TIMEOUT_SECS = 45` saniye içinde bloğu kesinleştirip yayamazsa, önerici yetkisi `GetAdamFallbackCoordinatorCandidates` (`src/adam/adam_election.cpp`) tarafından oluşturulan aday kümesi üzerinden **Proof of BLS (PoBLS)** XOR uzaklığına göre devredilir: ağda **`>= 2` Aktif Masternode** bulunduğunda yedek adayları **yalnızca** $C^*$ dışındaki Aktif Masternode'lardır (yalnızca `< 2` Aktif MN varsa MN-dışı madenci yedeğine düşülür).

Her dürüst eşin yerel önbellekten bağımsız biçimde birebir aynı `vRanked` listesini hesaplaması için `RankValidatorsByPoBLSDistance` (`src/adam/adam_election.cpp`) yerel `mapSolutions` varlığını sıralamadan bilinçli olarak hariç tutar; her aday $pk_i$ için bilet özetini ve XOR uzaklığını hesaplar (ayrıca `ComputePoBLSTicket` yardımcısı $(pk_{\text{bls},i}, \sigma_i)$ türetimini destekler):

$$T_i = \text{SHA256D}\left(\text{Seed}_H \mathbin{\Vert} pk_i \mathbin{\Vert} \text{LE32}(H)\right), \qquad T_{\text{target}} = \text{SHA256D}\left(\text{Seed}_H \mathbin{\Vert} \text{LE32}(H)\right), \qquad D_i = T_i \oplus T_{\text{target}}$$

Ardından `ADAM_VRF_KEY_MATURITY = 100`-blok olgunlaşmış adaylara (`isMatured`) öncelik vererek $D_i$ değerine göre artan sıralar.

**Teorem 2 (Ultrametriklik ve $1/N_{\text{fb}}$ Önerici Seçim Adaleti).** *$\{0,1\}^{256}$ üzerinde $d(x,y) = x \oplus y$ tanımlansın. $(\{0,1\}^{256}, d)$ bir ultrametrik uzaydır ve ROM altında seçilmiş olgunlaşmış $N_{\text{fb}}$ yedek adayının (`>= 2` MN varken Aktif MN kümesinin $N_{\text{fb}} = n_{\text{MN}} - 1$ üyesi) her biri yedek rotasyonun `0`. slotunu ($D_i = \min_j D_j$) kesinlikle $1/N_{\text{fb}}$ olasılıkla kazanır.*

*İspat Taslağı.* Negatif-olmama ($d(x,y)=0 \iff x=y$) ve simetri ($x\oplus y = y\oplus x$) doğrudan $\mathbb{F}_2^{256}$ özellikleridir. $x, z$ arasındaki en yüksek farklı bit indeksinin ara nokta $y$ ile karşılaştırılması $\text{msb}(x \oplus z) \le \max(\text{msb}(x \oplus y), \text{msb}(y \oplus z))$ eşitliğini ve güçlü ultrametrik üçgen eşitsizliği $d(x,z) \le \max(d(x,y), d(y,z))$ kuralını verir [12]. Olgunlaşmış her $pk_i$, $\text{Seed}_H$'nin $(H-1)$ bloğunda kesinleşmesinden en az `100` blok önce sabitlendiğinden ve $pk_i$ girdileri adaylar arasında ayrık olduğundan ROM altında $T_i$, $\{0,1\}^{256}$ üzerinde bağımsız ve düzgün dağılır; sabit $T_{\text{target}}$ ile XOR işlemi $\{0,1\}^{256}$ üzerinde biyektif bir permütasyon yaratarak $\{D_i\}_{i=1}^{N_{\text{fb}}}$ değişkenlerini $[0, 2^{256}-1]$ aralığında bağımsız ve özdeş dağılımlı (i.i.d.) kılar. Simetriden $\Pr[D_i = \min_j D_j] = 1/N_{\text{fb}}$ elde edilir. $\blacksquare$

### 6.2. Slot Rotasyonu, Müsamaha Pencereleri ve Kooperatif PoS P2P Eş-İmzalaması (`POSCOORDREQ` / `POSCOORDSIG`)

Hibrit bloklar (`UPGRADE_MODELD`, $H \ge 200$; `nStakeMinDepthV2 = 600` onay Mainnet $\rightarrow$ Blok 2 ilk coinbase'den `#602+` bloklarında canlı PoS, `30` Testnet, `2` Regtest) hem PoW hem de Kooperatif PoS (`PoS 1.0x` + canlı öz-yenilemeli `IsValidPoLSelfRenewal` `PoL 3.0x`'e kadar) destekler. Dönüşümlü slot açılışları `!pindexPrev->IsProofOfStake()` koşuluna bağlı **`ADAM_SLOT_PRIORITY_WINDOW_MS = 2.500 ms`** öncelik penceresi vererek PoW ve PoS bloklarının doğal biçimde sırayla gelmesini sağlarken `2,5sn` sonrasında diğer tarafa sorunsuz izin verir. `v2.6.0.0` altında staker'lar `STAKE_SCAN_BATCH_SIZE = 256` UTXO tarayarak `IsBetterPoSKernelScore` ile en iyi `MAX_BEST_STAKE_CANDIDATES = 4` çekirdeği seçer ve koordinatörler `ThreadPoSCoordAuction` (`800 ms` varsayılan pencere, `15 sn`'de eş başı `32` / `/16` alt ağ başı `64` `POSCOORDREQ` limiti) ile kazanan çekirdeğe `POSCOORDSIG` verir. Her PoS bloğu hem `vAdamCoordinatorSig` hem de staker imzası `vchBlockSig` taşımak ZORUNDADIR (`CheckAdamBlockConsensus` / `CheckBlock` tek-imzalı PoS bloklarını koşulsuz reddeder).

```text
Algoritma 2: Yedek Slot Ataması & Dağıtık POSCOORDREQ / PoS Açık Artırması
1. Yedek Zamanlaması (t = nBlockTime - nParentTime):
   - Eğer t < 45sn: activeCoordinator = birincil MN C* (erken yedek reddedilir: bad-adam-coord-sig).
   - Eğer t >= 45sn:
       vFbCands    = GetAdamFallbackCoordinatorCandidates(H, C*, vExpectedMiners, pindexPrev, pView)
       nRawSlot    = (t - 45) / 30
       nSlotOffset = (t - 45) % 30
       activeFallback = vRanked[nRawSlot mod |vRanked|]
       prevFallback   = vRanked[(nRawSlot - 1) mod |vRanked|] (nRawSlot > 0 ise)
     Doğrulama activeFallback'i, (nRawSlot > 0 ve nSlotOffset < 5sn iken) prevFallback'i veya C*'ı kabul eder.
2. Uzak PoS Eş-İmzalaması ve PoS Açık Artırması (PoS staker activeCoordinator'ı yerelde tutmuyorsa):
   - Staker STAKE_SCAN_BATCH_SIZE = 256 UTXO tarar, IsBetterPoSKernelScore ile en iyi
     MAX_BEST_STAKE_CANDIDATES = 4 çekirdeği seçer, şablonu kurar (vAdamSolutions >= T), coinstake anahtarıyla
     ComputePoSCoordRequestHash'i imzalar ve çok-sekmeli P2P POSCOORDREQ yayınlar
     (CheckBlock(fCheckSig=false) & CheckProofOfStake + eş başı 32/15sn ve /16 alt ağ başı 64/15sn hız limiti).
   - Aktif Koordinatör düğümü VerifyPoSCoordRequestAuth + TestBlockValidity doğrular, adayları
     ThreadPoSCoordAuction (varsayılan 800 ms açık artırma penceresi) içinde yarıştırır, aynı koordinatörce
     çakışan PoW+PoS üretimini önleyen AcquireCoordinatorProposalSlot(parentHash, C*) tekil teklif kilidini alır,
     kazanan çekirdeğe vAdamVRFProof & vAdamCoordinatorSig ekler ve mapSeenPoSCoordReqs ile eşleşen POSCOORDSIG yayınlar.
```

---

## 7. Dinamik BFT LLMQ Sertifikasyonu, Tanık İzolasyonu ve Anti-Equivocation Durum Makinesi

### 7.1. Epok Ön-Tohum Üyeliği ve Dinamik BFT Eşikleri

$H \ge 200$ (`UPGRADE_MODELD`) yüksekliğinde aktif quorum boyutu `evodb` KTDIP3 aktif masternode sayısından `GetTargetQuorumSize` ile ölçeklenir:
$$N_Q = 5 \; (n_{\text{MN}} < 25), \quad 9 \; (25 \le n_{\text{MN}} < 50), \quad 11 \; (50 \le n_{\text{MN}} < 100), \quad 15 \; (n_{\text{MN}} \ge 100)$$
Mainnet ve Testnet'te $H \ge 200$ (`>= 800` Regtest) itibarıyla `GetActiveQuorum` (`src/llmq.cpp`), etkileşimli Feldman/Pedersen VSS/DKG olmaksızın **Deterministik Kurul BLS Çoklu İmzası** komitesi kurmak için **her blokta** epok tohumu `seedHeight = ((H / quorumEpochInterval) * quorumEpochInterval) - 1` (`quorumEpochInterval = 100` Mainnet, `10` Testnet/Regtest) üzerinde `BuildDeterministicQuorum(H)` yürütür; `pindexPrev` aktif masternode'larını **`seedHeight - 1`** `evodb` anlık görüntüsüyle kesiştirerek $\text{SHA256D}(\text{Seed}_{\text{seedHeight}} \mathbin{\Vert} \text{collateralOutpoint} \mathbin{\Vert} \text{proTxHash})$ ile deterministik sıraya koyar. `nHeight >= nAdamQuorumResilienceHeight` (`16600` Mainnet; `1` TN-RT) itibarıyla `ElectQuorumMembers` (`src/llmq.cpp`), epok ortası devirde anlık görüntüden sağ kalan MN sayısı `5`'in altına düşerse güncel geçerli MN'lerden deterministik tamamlama uygular. Doğrulanmış Aktif MN sayısı `< 5` olan nadir başlangıç/önyükleme durumunda `ElectQuorumMembers`, mevcut tüm `1..4` gerçek Aktif MN'yi koruyup kalan boşlukları kota-izole MN-dışı adaylarla doldurur ve **`Coin-Lock` yedeğini `LLMQ_FALLBACK_COIN_LOCK_CAP = 2`** ile sınırlar (`src/llmq.cpp` `ElectQuorumMembers`). Doğrulama `BLSDomain::LLMQ_BLOCK` altında `llmq::GetQuorumThreshold(N_Q)` ile katı $\lfloor 2N_Q/3 \rfloor + 1$ eşiğini (`4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`) flat 99 baytlık O(1) kompakt BLS12-381 sertifikalarıyla (`BuildCompactQuorumSignature` ile `FORMAT_COMPACT_AGG_BLS = 0x02` veya P2PK başlangıç yedeğinde `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03`) zorlar.

**Tablo 3: Dinamik BFT LLMQ Eşikleri ve Equivocation Kilit Durum Geçişleri**

| Aktif MN (`evodb`) | Quorum Boyutu ($N_Q$) | BFT Eşiği ($T_Q = \lfloor 2N_Q/3 \rfloor + 1$) | Tolere Edilen Maks. Bizans Hata ($f$) | Equivocation Kilit Durum Geçişleri (`AllowQuorumSignature`) |
| :---: | :---: | :---: | :---: | :--- |
| `< 25` | `5` (`<5` ise `1..4` MN + `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` yedeği) | `4` | `1` | **Başlangıç (`slot = 0`)**: `(blockHash, C*)` üzerine `25sn` koruma; aynı `blockHash` tekrarı serbest. |
| `25 – 49` | `9` | `7` | `2` | **Yüksek Slot (`nSlot > prev.nSlot`)**: `>= 25sn` koruma, `>= 15sn` oturma VE `!IsAnyProposalLocked` gerekir. |
| `50 – 99` | `11` | `8` | `3` | **Kazılmış / Kilitli (`mapBlockIndex` içinde veya paylar `< 90sn`)**: sert geçiş kilidi çifte sertifikayı önler. |
| `>= 100` | `15` | `11` | `4` | **Kazılmamış Zaman Aşımı (`>= 90sn`)**: pay-bazlı kilit (`!in mapBlockIndex`) `90sn`'de çözülür ve ağı açar. |

### 7.2. Tanık İzolasyonu ve Slot-Hizalı Anti-Equivocation (`AllowQuorumSignature`)

`nVersion >= 12` başlık özetlemesinde `vQuorumSig`, `CBlockHeader::GetHash()` hesabından kalıcı ve kesin biçimde çıkarılmıştır (`src/primitives/block.cpp` `CBlockHeader::GetHash`); böylece kesinlik sertifikasyonu başlık kimliğinden ayrıştırılırken `UPGRADE_MODELD + 1` (`202+` Mainnet / `201+` Testnet-Regtest; `IsModelDActive(nHeight - 1)` ve `nAdamQuorumEnforcementHeight = 200` üzerinden `IsLlmqReceiptRequired` ve `H-2` DIP3 listesinde `>= 5` MN şartıyla) `txPayee` (`block.vtx[0]` PoW / `block.vtx[1]` PoS coinstake) sonuna diskte `block(H-1)` veya RAM imzası okumadan yalnızca `H-2` DIP3 durumu ve `H-1` başlık özetine karşı doğrulanan hash-taahhütlü 99B `"KTLQ"` `OP_RETURN` makbuzu yerleştirir. Ayrıca `QUORUMSIGSHARE` `chainActive.Tip()` için gecikmiş `H-1` paylarını kabul eder, `BroadcastLateQuorumSigIfNeeded` uç bağlantısında eksik kendi payımızı yayınlar, `BuildBestPrevBlockQuorumSignature` ayrık `0x02` BLS imzalarını birleştirir ve `PROPOSEBLOCK` `>= 5sn` görülen `H-1` imzacısını dışlayan teklifi veto eder (`>= 90sn` boşlukta devre dışı). Hem çifte-blok sertifikasyonunu hem de kazılmamış bir sertifikalı bloğun yayılım öncesi takılmasıyla doğacak kilitlenmeyi önlemek için `src/llmq.cpp`, Algoritma 3'ü (`ComputeQuorumProposalSlot` & `AllowQuorumSignature`) uygular.

```text
Algoritma 3: AllowQuorumSignature & Anti-Equivocation Koruması (src/llmq.cpp)
Girdi: prevHash, aday blockHash, koordinatör C*, proposalTime, parentTime, now
Çıktı: İmza payını (QUORUMSIGSHARE) KABUL veya RED

1. nProposalSlot = ComputeQuorumProposalSlot(parentTime, proposalTime):
     elapsed < 45sn ise 0;  Aksi halde 1 + (elapsed - 45) / 30.
2. cs_signed_proposals kilidi altında:
   - blockHash, prev.rejectedBlocks (daha önce düşürülmüş teklifler) içinde ise RED.
   - blockHash == prev.blockHash (yeniden yayın) ise: KABUL döndür.
   - mapCoordProposals[C*] kontrol et: C* aynı nProposalSlot içinde (veya yüksek slot olmadan koruma
     süresinde) FARKLI bir blockHash imzalamışsa rakip equivocation'ı derhal kaydet ve RED et.
   - ÜÇÜNÜ BİRDEN zorunlu kıl: (now - prev.nTime >= QUORUM_EQUIVOCATION_GUARD_SECS = 25sn)
                          VE (now - prev.nTime >= QUORUM_MIN_SLOT_SETTLE_SECS = 15sn)
                          VE (nProposalSlot > prev.nSlot).
3. cs_signed_proposals dışında önceki aday(lar) C_prev kilit durumunu denetle:
   - fAllowShareOnlyLock = (minCandAge < QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90sn).
   - Eğer IsAnyProposalLocked(prevHash, C_prev, fAllowShareOnlyLock) doğruysa:
       // C_prev mapBlockIndex'e girdiyse koşulsuz true, ya da 90sn içinde >= T_Q pay topladıysa true!
       Geçişi RED et (BFT bölünmesini engelle).
4. Kabul edilen adayı kaydet, eski özeti prev.rejectedBlocks'a taşı, KABUL döndür.
```

Eşzamanlı olarak, eşit-iş çatal yakınsaması (`src/chain.h` içinde `CBlockIndexWorkComparator`), yerel alım sırası `nSequenceId` yerine `pa->GetBlockHash() < pb->GetBlockHash()` karşılaştırmasını öne koyarak iyileşen bölünmelerde tüm eşlerin `< 1sn` içinde aynı uçta birleşmesini sağlar.

---

## 8. Quorum Dayanıklılığı, `rewarddb` Yerleşimi, PoSe Adaleti ve Biçimsel Güvenlik İspatları

### 8.1. Zaman-Artışlı Dayanıklılık, KTIP-0015 `rewarddb` & KTIP-0016 (`45/35/20`) Ekonomisi

Birincil doğrulayıcı haklarını korurken tek-düğüm çökmelerinin blok üretimini durdurmasını önlemek ve UTXO tozunu ortadan kaldırmak için:
1. **Boş Yer Tutucular & Müsamaha Pencereleri:** Koordinatörler $T$ çözümüne ulaştıktan sonra `ADAM_SOLUTION_GRACE_WINDOW_MS = 3.000 ms` (LLMQ imzalamasında `CreateNewBlock` içinde `1.000 ms` ve `TryFinalizeProposedBlockIfReady` eş birleştirmesinde `5sn`) bekler ve eksik koltuklar için `vAdamSolutions[i]` içine `vAdamMiners` ile 1:1 konumsal hizalamayı koruyan boş `std::vector<unsigned char>()` yer tutucusu yerleştirir. `VERACK` üzerinde eşler `MAX_ADAMSOL_SYNC_PER_PEER = 32` adet önbellekli uç çözümünü eşitleyerek (`CollectCachedAdamSolutionsForTip`) duraksamalarda `60sn`'de bir tekrar yayınlar (`ADAMSOL_REBROADCAST_INTERVAL_SECS = 60`).
2. **2-Hatlı Aynı-Hat Yedek Devri ($t \ge 60\text{sn}$):** `nBlockTimeDiff >= COMMITTEE_FALLBACK_TIMEOUT_SECS = 60` (`30sn` slotlar) noktasında `ResolveAdamCommitteeForTime` / `ValidateAdamCommitteeForTime` (`src/adam/adam_election.cpp`, `pView` ile doğrulanır), sessiz birincil madenci koltuğunun $t \in \{\text{Coin-Lock (0)}, \text{Free Entry (1)}\}$ hattı içinde sıralı kurala (`trackStandbyIdx > prevStandbyIdxInTrack[t]` ve `trackStandbyIdx < nReplacedInTrack[t] + nSlot`) uyan bir **aynı-hat** yedek madenciyle ikamesine izin verir. **R35-1** uyarınca `qblockprop` LLMQ seçmenleri (`src/net_processing.cpp` `ProcessMessage`) hem: (a) $t \ge 60\text{sn}$ anında yerelde geçerli birincil çözüm önbellekteyken yapılan `vAdamMiners[i] != vExpectedMiners[i]` ikamelerini, hem de (b) yerelde **`>= 5sn`** (`mapAdamSolutionFirstSeen`) boyunca geçerli çözümü önbellekte duran birincil madencinin dışlandığı (`vAdamSolutions[i].empty()`) teklifleri **veto eder**.
3. **Sınırlı Eşik Gevşetmesi ($120\text{sn} \le t < 300\text{sn}$) ve Aşama 4 Acil Durum Canlılığı ($t \ge 300\text{sn}$):** `THRESHOLD_RELAXATION_TIMEOUT_SECS = 120` sonrasında `GetAdamEffectiveThreshold` (`src/consensus/params.h`), gereken $T$'yi `nAdamThresholdModelD = 5` (Mainnet/Regtest; `3` Testnet) değerinden `60sn`'de `1` düşürür ve acil durum öncesi `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3` tabanına iner. `nAdamEmergencyLivenessHeight = 12165` (Mainnet; `1` TN-RT) itibarıyla `t >= EMERGENCY_LIVENESS_TIMEOUT_SECS = 300` sonrasında eşik `3`'ün altına `0`'a dek gevşetilir (`300s -> 2`, `360s -> 1`, `420s+ -> 0`) ve `SelectAdamNodes`, aktif bir MN Koordinatörü varken `< 3` (`0` dahil) MN-dışı madenciye izin verir.
4. **KTIP-0016 (`45/35/20`) Dağılımı, KTIP-0015 `rewarddb` Yerleşimi ve Zincir-Üstü PoSe:** Brüt blok ödülünden (Dönem 0'da `17,00 KRISTA`, her `259.200` blokta `-%2,15` azalım, `2.880` blok/gün) `%7` durumsuz `240`-blok epok Temel Hazinesi (`GetBlockBaseTreasurySplit` / `GetEpochBaseTreasuryPayout`) düşüldükten sonraki **`%93` Net Havuz** (`15,81000000 KRISTA`/blok) `UPGRADE_MODELD` ($H \ge 200$) altında şöyle bölünür (`src/masternode-payments.cpp`):
   - **Pasif Masternode (`%10,00`):** `1,58100000 KRISTA`/blok (`4.553,28 KRISTA`/gün) $\rightarrow$ `rewarddb`;
   - **İmzacı Odaklı LLMQ (`%35,00` kararlı durum):** `5,53350000 KRISTA`/blok (`15.936,48 KRISTA`/gün; Mainnet `202+` / TN-RT `201+` bloklarında `"KTLQ"` makbuzundaki `qsigReceipt.nSignerMask` imzacılarına eşit **`%35 / N_Q`**; erken-MN geçişinde $M < \text{MODEL\_D\_LLMQ\_RAMP\_MNS} = 25$ iken LLMQ payı `%35 * max(1, M) / 25` ölçeklenir ve kalan pay birebir ADAM havuzuna eklenir) $\rightarrow$ `rewarddb`;
   - **ADAM `10`-Koltuklu Madenci Komitesi (`%35,00`):** `5,53350000 KRISTA`/blok (`15.936,48 KRISTA`/gün; `5` Coin-Lock [`%17,5`] + `5` Free Entry [`%17,5`]; çözülen her koltuğa eşit **`%3,50` = `0,55335000 KRISTA`**) $\rightarrow$ `rewarddb`;
   - **Blok Üreticisi (`%20,00` + `%100` işlem ücretleri):** `3,16200000 KRISTA`/blok — PoW'da `%20` (`3,16200000` + fees) anında `vout[0]`'da ödenir (eşleşen `rewarddb` ödemesi `vout[0]` içine katlanır); PoS'ta **`%17` Staker** (`2,68770000 KRISTA` + fees) anında coinstake'te kalır + **`%3` PoS Koordinatör** (`0,47430000 KRISTA`) `rewarddb`'de birikir;
   - **Sahipsiz / Çözülmeyen LLMQ & Madenci Payları:** `%50` anında sıfır-UTXO `OP_RETURN <"KTBRN">` Protokol Yakımı + `%50` Birikimli Hazine (`rewarddb`).
   - **KTIP-0015 `rewarddb` (`BASE_NETWORK`, $H \ge 1$):** Dönem 0 ödeme eşiği `4,20000000 KRISTA` (`max(0,01, GetBlockValue * 21 / 85)`), `2.880`-blok (`24s`) hareketsizlik ödemesi (`>= 0,0001 KRISTA`), `259.200`-blok (`90g`) sub-toz yakım budaması (`OP_RETURN <"KTBRN">`), blok başı en fazla `16` ödeme, 1-blok gecikmeli açlıksız FIFO.
   - **Güncel Zincir-Üstü PoSe (`src/evo/deterministicmns.cpp` `CDeterministicMNManager::ProcessBlock`):** Doğrulanmış `"KTLQ"` LLMQ imzacıları (`vVerifiedLlmqSigners`) ve aktif imzalayan Koordinatör (`signingCoordKey`) **`-5` PoSe** iyileşmesi alır; **`+5` PoSe** cezası **YALNIZCA** zincir üstünde yedek tarafından değiştirilen kaçırılmış birincil Koordinatöre (`missedPrimaryCoordKey`) uygulanır; LLMQ imzalamayanlar için **`0` ceza** geçerlidir (MN'ler `vAdamMiners`'dan dışlandığından koltuk ikame cezası MN'lere uygulanmaz); `nPoseReviveCooldownBlocks = 120` (Mainnet; `12` TN/RT).

### 8.2. Biçimsel Güvenlik ve Canlılık İspatları

**Teorem 3 (3 Katmanlı Rol Ayrımı, Sınırlı-Sybil Komite ve BFT Kesinlik Güvenliği).** *Düşman $\mathcal{A}$ (`0` KTDIP3 Masternode kontrol ederken) Free Entry (`0 KRISTA`) için `150` adede kadar Sybil anahtarı türetse ve hatta `10` MN-dışı madenci koltuğunun tamamını (%100'ünü) ele geçirse bile: (i) $\mathcal{A}$'nın Koordinatörlük (`ADAM_MN_COORD_V6`) veya BFT LLMQ kesinliği elde etme olasılığı $0$'dır (ağda Aktif MN'ler varken); ve (ii) ağda en az `5` dürüst `Coin-Lock` (`250 KRISTA`) madencisi varken izinsiz `Free Entry` Sybil'leri `10`-koltuklu komitede en fazla `5` koltuk kazanabilir ve hiçbir `Coin-Lock` koltuğunu (`%17,5`) yerinden edemez.*

*İspat Taslağı.* İlk olarak, `SelectAdamNodes` (`src/adam/adam_election.cpp`) `masternodeKeys` kümesini `minerPool`'dan çıkarıp Aktif MN'ler mevcutken `C*`'ı `ADAM_MN_COORD_V6` ile yalnızca MN kümesinden (`GetAdamFallbackCoordinatorCandidates` ise `>= 2` MN varken yedekleri yalnızca MN kümesinden) seçer; aynı biçimde `CheckAdamBlockLlmqRules` her blokta $\ge \lfloor 2N_Q/3 \rfloor + 1$ imzalı BFT LLMQ sertifikası (`vQuorumSig`) zorunlu kılar (`< 5` MN bootstrap aşamasında dahi `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` ile sınırlıdır). Dolayısıyla MN teminatı olmayan $\mathcal{A}$ geçerli bir blok öneremez veya kesinleştiremez. İkinci olarak, `src/consensus/params.h` ve `src/adam.h` içindeki derleme-zamanı doğrulaması `ADAM_MODELD_COIN_LOCK_TRACK_QUOTA + ADAM_MODELD_FREE_TRACK_QUOTA = 5 + 5 = 10 == ADAM_MODELD_MINERS_COUNT` ve `nAdamThresholdModelD = 5 <= 10` eşitliklerini kilitler. `ElectDualTrackValidators` önce `min(|CL|, 5)` koltuğu `Coin-Lock` madencilerine ayırdığından, `|CL| >= 5` iken tüm `150` `Free Entry` Sybil anahtarı birleşse dahi en fazla `ADAM_MODELD_FREE_TRACK_QUOTA = 5` koltuk alır ve `5` dürüst `Coin-Lock` madencisi tüm `Free Entry` düğümleri çevrimdışı olsa bile $5 \ge 5$ eşiğini tek başına karşılar (`15–19` bit `HashX11KVS` uyarlanabilir zorluğu `15/35/70/110` eşiklerinde Sybil maliyetini $16\times$'ya çıkarır). $\blacksquare$

**Teorem 4 (Rogue-Key Bağışıklığı ve Etki Alanları Arası Tekrar Oynatma Direnci).** *co-CDH ve SHA-256 çarpışma direnci altında hiçbir PPT düşmanı açık anahtar sadeleştirmesiyle sahte toplu `vQuorumSig` üretemez veya herhangi bir BLS12-381 imzasını farklı ADAM/PoBLS/DIP3/LLMQ doğrulama noktaları arasında çapraz uygulayamaz.*

*İspat Taslağı.* Her `evodb` KTDIP3 anahtarı ve `BASE_NETWORK` (`H >= 1`) kapsamındaki her MN-dışı madenci anahtarı zorunlu Sahiplik Kanıtı doğrulamasından geçer (`CheckProRegTx`/`CheckProUpRegTx` içinde `BLSDomain::PROTX_POP`; `CheckRegistrationBlsBinding` içinde `<blsPubKey(48B)><blsPoP(96B)> OP_2DROP` artı sahipler arası küresel tekillik denetimi `bad-txns-minerreg-dup-bls`), bu da cebirsel rogue-key saldırılarını etkisiz kılar [8]. Dokuz operasyonel `BLSDomain` şifre takımı IETF hash-to-curve üreteçlerine $H_{\mathbb{G}_2}(\cdot; \text{DST}_k)$ ayrık rol tanımlayıcıları ekleyerek bağlamlar arası eşleştirme denklemlerini koşulsuz ayırır. $\blacksquare$

**Teorem 5 (VRF Tohum Öğütülemezliği, Anahtar Olgunluğu ve Başlık Şekillendirilemezliği).** *Kötü niyetli bir Koordinatör $\text{Seed}_H$'yi manipüle edemez, kısa dönemli seçimleri yanlı kılmak için anahtarları anında döndüremez veya LLMQ imzacı alt kümelerini değiştirerek blok özetini başkalaştıramaz.*

*İspat Taslağı.* `KTDIP3` (boş `ecdsaSig`) ve `BASE_NETWORK` sabitlenmiş anahtarlar (`MakeActiveChainPinPredicate`, `"adamregcache_v5"` / `"adampinstate_v4"`) altında her `(Koordinatör, Seed_{H-2})` çifti `blst` içinde matematiksel olarak tekil ve deterministik `blsSig` üretir; `ComputeNextAdamSeed` üzerinde öğütme serbestlik derecesi yoktur. Ayrıca `nProUpRegCooldownBlocks = 100` rotasyon sıklığını kısıtlarken `ADAM_VRF_KEY_MATURITY = 100` blok kuralı yeni/döndürülmüş anahtarların `50` dakika (`100 * 30sn`) boyunca `vrfMaturedKeys` / `maturedKeys` önceliğine girmesini önler. Son olarak `vQuorumSig` alanının `nVersion >= 12` için `CBlockHeader::GetHash()` dışına çıkarılması, $\ge T_Q$ eşik imzacılarının tüm geçerli permütasyonları için blok özetini, `mapBlockIndex` kimliğini ve `Seed_H` değerini değişmez kılarken, blok `H` (`202+` Mainnet / `201+` TN-RT) içindeki hash-taahhütlü `"KTLQ"` makbuzunun diskte `block(H-1)` okumadan yalnızca `H-2` DIP3 durumu ve `H-1` başlık özetine karşı doğrulanması 1-blok gecikmeli imzacı ödemelerini `vQuorumSig` tanık dövülebilirliğine tamamen kapalı tutar. $\blacksquare$

**Teorem 6 (Hibrit PoW/PoS'ta Ebeveyn Başına Tek-Blok Karşılıklı Dışlama).** *Bir Koordinatör anahtarı $C^*$'ı tutan hiçbir dürüst veya koordineli düğüm aynı `(parentHash, C*)` üzerinde çakışan geçerli PoW ve PoS blokları imzalamaz ve hiçbir tek-imzalı PoS bloğu kanonik zincire giremez.*

*İspat Taslağı.* Hem `ThreadBitcoinMiner` / `TryAssembleCoordinatorBlockAsync` hem de yerel/uzak `POSCOORDREQ` işleyicileri (`src/miner.cpp`), `vAdamVRFProof` / `vAdamCoordinatorSig` üretmeden önce atomik olarak `ActiveProposalGuard` (`AcquireCoordinatorProposalSlot(parentHash, coordinatorKey)`) kilidini alır. Eşler genelinde `CheckBlock` / `CheckAdamBlockConsensus`, `IsProofOfStake()` üzerinde **hem** `vAdamCoordinatorSig` **hem de** `vchBlockSig` varlığını ve kriptografik geçerliliğini zorunlu kılar; PoW bloklarında `IsCoinStake()` kullanımını (`bad-cs-in-pow`) ve `UPGRADE_MODELD` ($H \ge 200$) için `nVersion != 12` kullanımını (`bad-version`) reddeder. $\blacksquare$

**Teorem 7 (Kazılmamış Quorum Kilitleri Altında Livelock Yokluğu ve Çifte-Sertifika Dışlaması).** *Sertifikalı bir aday blok $B_1$ kazılmaz/yayılmazsa (`!mapBlockIndex.count(H(B_1))`) bekleme-serbest ilerleyiş `QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90sn` içinde yeniden başlar; buna karşın $B_1$ `mapBlockIndex` içinde görünür olduğu sürece aynı yükseklikteki çakışan iki blok $(B_1, B_2)$ aynı anda geçerli eşik sertifikası alamaz.*

*İspat Taslağı.* Dürüst olmayan koordinatör $C_1^*$'in $s_1$ slotunda $B_1$ için $\ge T_Q$ pay toplayıp bloğu yayımlamadan düşürdüğünü varsayalım. Dürüst LLMQ düğümleri `25sn` `EQUIVOCATION_GUARD`, `15sn` oturma süresi ve `minCandAge < 90sn` (`fAllowShareOnlyLock = true`) boyunca $B_2$ için pay vermeyi durdurur. $B_1$ `mapBlockIndex`'e girmeden `90sn` dolduğunda `IsAnyProposalLocked`, `fAllowShareOnlyLock = false` ayarlayarak yüksek $s_2 > s_1$ slotunu temiz biçimde açar ve yedek PoBLS Koordinatörü $C_2^*$ $B_2$'yi sertifikalar. Tersine, $B_1$ dürüst quorum üyelerine **yayıldıysa** (`mapBlockIndex.count(H(B_1)) > 0`), `IsAnyProposalLocked` **kalıcı** olarak `true` döndürür ve $\ge \lceil 2N_Q/3 \rceil$ dürüst düğümün $B_2$'yi ortak imzalamasını engeller (quorum kesişimi $\ge 2\lceil 2N_Q/3 \rceil - N_Q \ge \lfloor N_Q/3 \rfloor + 1 > f$ olduğundan kilidi tutan en az $1$ dürüst üye mevcuttur). $\blacksquare$

**Teorem 8 (Doğrulayıcı ve Kurul İmzacısı Sansürü İçin Sıfır Finansal Teşvik).** *KTIP-0016 Model D (`45/35/20`, `UPGRADE_MODELD` $H \ge 200$, $M < 25$ erken-MN ölçeklemesi dahil) ve `202+` Mainnet (`201+` TN-RT) `"KTLQ"` makbuzları altında zamanında sunulan geçerli çözüm $s_i$ veya geçerli `H-1` kurul imza payının dışlanması Koordinatör, Pasif MN ve kalan madenciler/kurul üyeleri için $\Delta \Pi \le 0$ getiri farkı doğurur.*

*İspat Taslağı.* Dışlanan her `10`-koltuklu komite payı (`%3,50`) veya dışlanan `"KTLQ"` kurul payı (`%35 / N_Q` ve `< N_Q` iken bölme artığı) sabit payını eşit olarak anında `OP_RETURN <"KTBRN">` Protokol Yakımı (`%50`) ve Birikimli Hazineye (`%50`, `rewarddb`) bırakır; ne Koordinatörün `%20`'sini (`%3` PoS), ne Pasif MN'nin `%10`'unu ne de başka bir üyenin payını artırır. Yerelde `5sn` boyunca önbellekteki (`mapAdamSolutionFirstSeen`) veya $t \ge 60\text{sn}$ çözümlerini dışlayan teklifler R35-1 `qblockprop` LLMQ vetosunu, `>= 5sn` görülen `H-1` imza payını (`mapQuorumSigFirstSeen`, $< 90\text{sn}$ boşluk) dışlayan teklifler ise `"KTLQ"` ihmal vetosunu tetikleyerek Koordinatörün zaman aşımına uğramasına ve `%20`/`%3` payını kaybetmesine neden olur. $\blacksquare$

**Teorem 9 (Nothing-at-Stake ve Ön-Hesaplama Direnci).** *$k$ uzunluğunda düşmanca bir çatal inşa etmek, $k \cdot T$ adet geçerli çok-algoritmalı çözüm artı uyarlanabilir `15–19`-bit `HashX11KVS` (`"SYBILV4"`) / `250 KRISTA` CLTV (`100+` onay) kayıt maliyeti gerektirir; $\text{Seed}_H$ öncesinde PoBLS uzaklığı öğütmek ise $\le \text{negl}(\lambda)$ olasılık dışında başarısız olur.*

*İspat Taslağı.* `CheckAdamBlockConsensus` işlevinin `block.IsProofOfStake()` durumunda bile $\ge T$ doğrulanmış `vAdamSolutions` zorunlu kılması (maliyetsiz PoS çatal simülasyonunu engeller [5]), `"SYBILV4"` `Hash(challenge || blsPubKey)` öngörüntü bağlaması, `bad-txns-powlock-deprecated` ile kaldırılan ara katman sonrası `250 KRISTA` girdi olgunluğu ve $(H-1)$ kabulüne kadar $\text{Seed}_H$'nin öngörülemez olması (Teorem 5) sonucudur. $\blacksquare$

**Teorem 10 (Koşullu Sınırlı-Zamanlı Canlılık).** *$\text{GST}$ sonrası $\Delta < 15\text{sn}$ yayılım sınırı altında, en az $\lceil 2N_Q/3 \rceil$ LLMQ masternode'u çevrimiçi ve dürüst iken; (i) `12165` öncesi Mainnet'te `10` ADAM madenci komitesi koltuğunun en fazla `7`'si ihmal/çökme hatası yaşasa (`10 - 7 = 3 >= ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`), ve (ii) $H \ge \text{nAdamEmergencyLivenessHeight}$ (`12165` Mainnet / `1` TN-RT) itibarıyla tüm `10` MN-dışı madenci koltuğu sessiz kalsa dahi, sertifikalı bir blok sınırlı $t_{\max}$ süresi içinde kesinleşir.*

*İspat Taslağı.* $t = 45\text{sn}$'de PoBLS önericileri her `30sn`'de olgunlaşmış Aktif MN adayları (`>= 2` MN varken) arasında döndürür; $t = 60\text{sn}$'de sessiz madenci koltukları `Coin-Lock`/`Free Entry` aynı-hat yedeklerine devredilir; $t = 120\text{sn}$'de `GetAdamEffectiveThreshold` gevşetmesi `60sn` adımlarla başlangıç $T = 5$ değerinden $T_{\min} = 3 \le 10 - 7$ tabanına iner. $H \ge \text{nAdamEmergencyLivenessHeight}$ (`12165` Mainnet / `1` TN-RT) durumunda Aşama 4 Acil Durum Canlılığı $t = \text{EMERGENCY\_LIVENESS\_TIMEOUT\_SECS} = 300\text{sn}$ noktasında devreye girerek eşiği `300s -> 2`, `360s -> 1`, `420s+ -> 0` olarak indirir ve `SelectAdamNodes` aktif bir MN Koordinatörü varken `< 3` (`0` dahil) MN-dışı madenciye izin verir. `16600+` Mainnet (`1+` TN-RT) itibarıyla `ElectQuorumMembers` anlık görüntüde `5`'in altına düşen sağ kalan MN'leri güncel geçerli MN'lerle tamamlar. Kazılmamış kilitler `90sn` sonra çözülür (Teorem 7) ve dürüst $\lceil 2N_Q/3 \rceil$ quorum $\Delta < 15\text{sn}$ içinde oturup `vQuorumSig` birleştirerek sonlu sürede blok ilerleyişini sağlar. $\blacksquare$

### 8.3. Bütünleşik Tehdit-Karşı Önlem Matrisi (Tablo 4)

| Saldırı Vektörü | Hedeflenen Yüzey | Zorunlu Karşı Önlem (`v2.6.0.0` / `71013`) | Biçimsel Garanti |
| :--- | :--- | :--- | :--- |
| **Sybil Komite & Kesinlik Ele Geçirme** | Ucuz `0 KRISTA` madenci kayıtları | 3-Katmanlı Rol Ayrımı, `5 CL + 5 Free` (`T=5` eşik), `ADAM_MN_COORD_V6`, uyarlanabilir `15–19`-bit `HashX11KVS`, `20`-blok pencere, 150 tavan, `bad-txns-powlock-deprecated` | *Teorem 3* |
| **Rogue-Key / Çapraz Tekrar** | Doğrusal BLS birleştirme & çok-rollü iletiler | Zorunlu `PROTX_POP` / `OP_2DROP` PoP + `10` aktif BLS12-381 DST + katı DER | *Teorem 4* |
| **VRF Öğütme & Hızlı Rotasyon** | Değiştirilebilir VRF nonce veya anahtar değişimi | Tekil `blst` VRF, `100`-blok VRF olgunluğu, `100`-blok `ProUpReg` bekleme, `"adampinstate_v4"` çatal-duyarlı pin | *Teorem 5* |
| **Özet Sonrası Şekillendirme** | `vQuorumSig` alanını özetleme / disk tanığı okuma | Kalıcı Tanık İzolasyonu (`nVersion >= 12`), kompakt `0x02`/`0x03`, `202+` Mainnet / `201+` TN-RT `"KTLQ"` makbuz (`H-2` DIP3) | *Teorem 5* |
| **Kazılmamış Quorum Kilidi** | Sertifikalı bloğu yayımlamayan kötü koordinatör | `AllowQuorumSignature` `25sn` koruma + `15sn` oturma + **`90sn` kilit zaman aşımı** | *Teorem 7* |
| **Doğrulayıcı / İmzacı Sansürü & Beleşçilik** | Eş PoW kanıtlarını veya LLMQ paylarını dışlama | Sabit `%3,50`/koltuk & imzacı-odaklı `"KTLQ"` `%35 / N` (`%50/%50` `KTBRN` yakım/hazine, `rewarddb`), `5sn` R35-1/`KTLQ` vetoları | *Teorem 8* |
| **Çift-Dal PoW+PoS Çifte İmza** | Aynı ebeveynde hem PoW hem PoS üretimi | `ActiveProposalGuard`, zorunlu `vAdamCoordinatorSig` + `vchBlockSig`, `bad-cs-in-pow` | *Teorem 6 & 9* |
| **Lider DoS / Komite Çökmesi** | Hedeflenebilir lider veya sessiz üyeler | MN PoBLS XOR yedeği (`45sn+`), 2-hatlı aynı-hat devir (`60sn+`), `3`'e gevşetme (`120sn+`), **Aşama 4 Acil `3 -> 0` (`300sn+`, `12165+` MN / `1+` TN-RT)**, epok ortası LLMQ tamamlaması (`16600+` MN / `1+` TN-RT) | *Teorem 2 & 10* |

---

## 9. Karşılaştırmalı Konumlandırma, Eşzamanlılık Sınırları ve Sonuç

### 9.1. Protokol Karşılaştırma Matrisi (Tablo 5)

| Özellik | Dash (`DIP3 + ChainLocks`) [3] | Algorand (`BA*`) [2] | Ouroboros Praos [9] | HotStuff [10] | KristaTech (`v2.6.0.0`) |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **Yürütme Zemini** | PoW Madencilik + MN LLMQ | Saf PoS Kurası | Saf PoS Epok VRF | İzinli/Staked BFT | Hibrit PoW+PoS + `10`-Koltuklu MN-Dışı Kooperatif Emek |
| **Önerici Gizliliği / Yedek** | Açık PoW yarışı (ilk özet kazanır) | Kriptografik kura | Özel epok VRF | Deterministik görünüm lideri | MN VRF (`ADAM_MN_COORD_V6`) + Önbelleksiz PoBLS XOR |
| **Açık Giriş Madencilik Garantisi** | Havuz merkezli PoW | Yalnız hisse tabanlı | Yalnız hisse tabanlı | İzinli/Teminatlı | Adanmış `5` Ücretsiz (`0 KRISTA`) + `5` `Coin-Lock` (`250 KRISTA`) (`%35`) |
| **Başlık-Tanık İzolasyonu** | Ayrı `clsig` iletisi | Sertifika blok içinde | VRF kanıtı başlıkta | Quorum Cert blokta | `vQuorumSig` `GetHash()` dışındadır; `txPayee`'de 1-blok gecikmeli `"KTLQ"` + `rewarddb` |
| **Sansür Cezası & Paylaşım** | `%47,5` MN / `%47,5` Madenci | Yalnız lider ücreti | Epok hisse ödülü | Uygulama tanımlı | Eşit `%3,50` $\times 10$ & `"KTLQ"` `%35 / N` (`%50/%50` `KTBRN` Yakım/Hazine) |

### 9.2. Eşzamanlılık Sınırları ve Mühendislik Notları

Kısmi eşzamanlılık altında `v2.6.0.0`, $\text{GST}$ sonrası eşler-arası dedikodu yayılımının $\Delta < 15\text{sn}$ (`QUORUM_MIN_SLOT_SETTLE_SECS`) içinde tamamlandığını varsayar ve bunu `3.000 ms` ADAM ile `1.000 ms` LLMQ (`5sn` eş birleştirme) müsamaha pencereleri, `5sn` PoBLS slot-sınır toleransı ve `"KTLQ"` taahhüdü öncesinde gecikmiş `QUORUMSIGSHARE` kabulü + `BuildBestPrevBlockQuorumSignature` ayrık `0x02` BLS birleştirmesiyle (`KTLQ` ihmal vetosunda `>= 90sn` boşluk muafiyeti dahil) pekiştirir. Aşırı asenkron bölünmeler $\Delta$'yı geçici olarak ihlal ettiğinde blok ilerleyişi `T_min = 3` (`nAdamThresholdModelD = 5` üzerinden `120sn` sonrası gevşemeyle; `12165+` Mainnet / `1+` TN-RT'de `300s+` Aşama 4 Acil Durum Canlılığıyla `0`'a kadar) ve BFT süper-çoğunluk kilitleri altında güvenle ilerler veya duraklar; bağlantı iyileştiğinde ise `CBlockIndexWorkComparator` eşit-iş uçlarını saniye-altında yakınsatır. Başlık-odaklı doğrulama (`ContextualCheckBlockHeader` $\rightarrow$ `ContextualCheckAdamBlockHeader` içinde `fOfflineHeaderSync` ve `!fHasDip3HeaderList`), başlık-önce senkronizasyon veya reorg sırasında sahte DoS yasaklarını önlemek amacıyla `evodb`/UTXO görünümü bağlanmadan önce kendinden-tutarlı BLS12-381 kanıtlarını kontrol edip kesin komite ve PoS denetimini tam `CCoinsViewCache` (`pView`) ile `CheckAdamBlockConsensus` / `CheckAdamBlockLlmqRules` (`CheckBlock`) ve `ConnectBlock` aşamasına bırakır. Ayrıca `v2.6.0.0`, KTIP-0013 güvensiz paylaşımlı masternode pazar yerini (`OP_CTV`, `MuSig2`, `shmnoffer`/`shmnjoin`/`shmnocancel` `Proto 71013`), `nAdamQuorumResilienceHeight = 16600` epok ortası LLMQ devir dayanıklılığını, `M < 25` erken-MN LLMQ ölçeklemesini, En İyi Çekirdek PoS taramasını (`STAKE_SCAN_BATCH_SIZE = 256`) ve Birleşik Koordinatör PoS Açık Artırmasını (`ThreadPoSCoordAuction`, `800 ms`, `2.500 ms` slot penceresi) bütünleştirir.

### 9.3. Sonuç

**3 Katmanlı Rol Ayrımı (`0 -> 250 -> 4.200 KRISTA`)**, `3`-epoklu `UpgradeIndex` durum makinesi (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`), **10 aktif etki alanlı BLS12-381 anahtar sabitlemesi**, durumsuz **4.080-permütasyonlu** eş-asal özetleme zincirleri, MN-odaklı ultrametrik **PoBLS** önerici devri, `Aşama 4 Acil Durum Canlılığı` (`12165+` Mainnet / `1+` TN-RT, `300s+ -> 0`) ve `16600+` epok ortası LLMQ tamamlaması / aktif olmayan MN dışlaması, `90sn` kazılmamış kilit kurtarmalı tanık-izole O(1) kompakt **BFT LLMQ** (`0x02`/`0x03`) + `202+` Mainnet (`201+` TN/RT) hash-taahhütlü `"KTLQ"` 1-blok gecikmeli imzacı-odaklı makbuzları, BIP-141/144/341 SegWit/Taproot tanık ayrımı, **KTIP-0015 `rewarddb`** deterministik birikimli ödemeleri (`4,20 KRISTA`, `'U'` geri-alma kayıtlarıyla) ve **KTIP-0016 Model D (`45/35/20`)** teşvik uyumu aracılığıyla KristaTech (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`); çökme, ihmal, Sybil, beleşçilik ve öğütme tehditleri altında açık merkezsiz madencilik erişimi ile Bizans kesinliği arasında matematiksel olarak doğrulanabilir bir denge kurmaktadır.

---

## Kaynakça

[1] S. Nakamoto, "Bitcoin: A Peer-to-Peer Electronic Cash System," Teknik Rapor, 2008.

[2] Y. Gilad, R. Hemo, S. Micali, G. Vlachos ve N. Zeldovich, "Algorand: Scaling Byzantine Agreements for Cryptocurrencies," *Proc. ACM SOSP*, 2017, ss. 51–68.

[3] E. Duffield ve D. Diaz, "Dash: A Payments-Focused Cryptocurrency," Dash Core Group Whitepaper & DIP3/DIP6/DIP7 Spesifikasyonları, 2014–2019.

[4] S. Micali, M. Rabin ve S. Vadhan, "Verifiable Random Functions," *Proc. IEEE FOCS*, 1999, ss. 120–130.

[5] V. Bagaria vd., "Deconstructing the Blockchain to Approach Physical Limits," *Proc. ACM CCS*, 2019, ss. 1857–1873.

[6] G. Wood, "Ethereum: A Secure Decentralised Generalised Transaction Ledger," 2014.

[7] C. Dwork, N. Lynch ve L. Stockmeyer, "Consensus in the Presence of Partial Synchrony," *Journal of the ACM*, c. 35, sy. 2, ss. 288–323, 1988.

[8] D. Boneh, M. Drijvers ve G. Neven, "Compact Multi-Signatures for Smaller Blockchains," *ASIACRYPT 2018*, LNCS 11273, ss. 435–464 (ve IETF CFRG `draft-irtf-cfrg-bls-signature` PoP/DST standartları).

[9] B. David, P. Gaži, A. Kiayias ve A. Russell, "Ouroboros Praos: An Adaptively-Secure, Semi-Synchronous Proof-of-Stake Blockchain," *EUROCRYPT 2018*, LNCS 10821, ss. 66–98.

[10] M. Yin, D. Malkhi, M. K. Reiter, G. G. Gueta ve I. Abraham, "HotStuff: BFT Consensus with Linearity and Responsiveness," *Proc. ACM PODC*, 2019, ss. 347–356.

[11] D. Castro ve B. Liskov, "Practical Byzantine Fault Tolerance," *Proc. USENIX OSDI*, 1999, ss. 173–186.

[12] P. Maymounkov ve D. Mazières, "Kademlia: A Peer-to-Peer Information System Based on the XOR Metric," *Proc. IPTPS*, 2002, ss. 53–65.

[13] M. Ben-Or, "Another Advantage of Free Choice: Completely Asynchronous Agreement Protocols," *Proc. ACM PODC*, 1983, ss. 27–30.

[14] KristaTech Core Developers, "KRISTA Improvement Proposals (`KTIP-0002` – `KTIP-0016`)," `/doc/ktips/`, 2026.

[15] KristaTech Core Developers, "KristaTech (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) Consensus, Quorum & Reward Ledger Implementation (`src/adam/`, `src/llmq.cpp`, `src/validation_adam.cpp`, `src/crypto/bls.cpp`, `src/evo/deterministicmns.cpp`, `src/evo/rewardledger.cpp`, `src/evo/sharedmn.*`, `src/evo/sharedmnoffer.*`, `src/rpc/sharedmn.cpp`, `src/masternode-payments.cpp`, `src/miner.cpp`, `src/net_processing.cpp`)," 2026.

[16] KristaTech Core Developers, "KristaTech (`v2.6.0.0`) Formal System Whitepaper," `/doc/Whitepaper_Academic_TR.md`, 2026.
