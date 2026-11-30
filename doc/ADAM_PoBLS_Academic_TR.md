# ADAM + PoBLS: Sybil-Sınırlı Çift Hatlı Konsensüs, Ultrametrik BLS Önerici Devri ve Tanık-İzole BFT Quorum Kesinliği

**Protokol Temeli:** `v2.1.1.0` (`PROTOCOL_VERSION = 71003`, `UPGRADE_SEGWIT = 1`, `UPGRADE_LLMQ_RECEIPT = 202`)  
**Belge Türü:** Bağımsız Konsensüs & Güvenlik Araştırma Makalesi (`doc/ADAM_PoBLS_Academic_TR.md`)  
**Anahtar Kelimeler:** Bizans Hata Toleransı (BFT), Kooperatif Hibrit Konsensüs, Çift Hatlı Quorum Seçimi, Proof-of-BLS, Ultrametrik Uzaklık, BLS12-381 Toplu İmzalar, Tanık İzolasyonu, Hash-Taahhütlü KTLQ Makbuzları, Eşzamanlı İmza Koruması (Anti-Equivocation), Kısmi Eşzamanlılık.

---

## Özet

Hibrit Emek Kanıtı / Hisse Kanıtı (PoW/PoS) blokzincirleri, PoW'un dışsal termodinamik güvenlik tabanını hızlı deterministik kesinlik ve hisse uyumuyla birleştirmeyi hedefler; ancak çoğu zaman havuz merkezileşmesine, uyarlanabilir lider Hizmet Engelleme (DoS) saldırılarına, entropi öğütmeye (grinding), tanık şekillendirilebilirliğine (malleability) ve kısmi eşzamanlılık altında kilitlenmelere (livelock) açık kalır. Bu çalışmada, **KristaTech (`v2.1.1.0`, `PROTOCOL_VERSION = 71003`)** üzerinde konuşlandırılan bütünleşik **ADAM (A Decentralized Approach Model)** ve **PoBLS (Proof of BLS)** konsensüs mimarisinin kapsamlı biçimsel spesifikasyonu ve güvenlik ispat çerçevesi sunulmaktadır.

Protokolümüz konsensüs sorumluluğunu üç bağlantılı kriptografik alt sistem arasında ayrıştırır: (i) **Kimlik-Sabitli Çift Hatlı Komite Seçimi (ADAM)**; deterministik `KTDIP3` teminatlı masternode'ları (`4.200 KRISTA`), `Coin-Lock` (`250 KRISTA`), `Teminatlı PoW-Lock` (`10 KRISTA`) ve eşitlik zorluğundaki `15`-bit `HashX11KVS` `Zero-Coin` madencilerini zorunlu `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` anahtar sabitlemesi, `100`-blok VRF anahtar olgunluğu ve derleme zamanı kanıtlı koltuk kotaları ($N = 15$, eşik $T = T_{\min} = 8 > 7$ masternode dışı koltuk) artı $\ge \%55$ masternode Koordinatör VRF tabanı altında birleştirir; (ii) **Durumsuz 4.080-Permütasyonlu Çok-Algoritmalı Emek & Ultrametrik PoBLS Yedek Devri**; $\mathbb{Z}_{2^{256}}$ üzerinde biyektif tek eş-asal çarpanlarla ağırlıklandırılmış $17$ tek geçişli özet fonksiyonunun 3-permütasyon zincirlerini değerlendirirken duraksayan blok kurtarmasını $(\{0,1\}^{256}, \oplus)$ XOR bilet uzaklıklarına göre sıralar; ve (iii) `BuildDeterministicQuorum` ile kurulup flat 99 baytlık O(1) kompakt BLS12-381 sertifikaları (`FORMAT_COMPACT_AGG_BLS = 0x02` veya P2PK başlangıç yedeğinde `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03`) üreten **Tanık-İzole BFT Uzun Ömürlü Masternode Quorumları (LLMQ)** ($N_Q \in \{5, 9, 11, 15\}$, eşik $\lfloor 2N_Q/3 \rfloor + 1$); `10`-bağlamlı BLS12-381 etki alanı ayrımı, `25sn` anti-equivocation koruması, `15sn` slot oturma penceresi, `90sn` kazılmamış kilit zaman aşımı (`QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90`), `vQuorumSig` alanının `CBlockHeader::GetHash()` hesabından kesin dışlanması ve (`UPGRADE_LLMQ_RECEIPT` Mainnet `202` / Testnet & Regtest `201` itibarıyla) diskte `block(H-1)` veya RAM okumadan blok `H` içindeki `txPayee` sonuna konulan hash-taahhütlü 99 baytlık `"KTLQ"` `OP_RETURN` 1-blok gecikmeli makbuzu üzerinden yalnızca imzacı `%10/N_Q` ödemelerini (`%50/%50` Yakım/Hazine, Seçenek `1A` altında sıfır LLMQ PoSe cezası) zorunlu kılar. Sınırlı-Sybil güvenliğini, şekillendirilemezliği, kilitlenme (livelock) yokluğunu, Option A Model D (`%10/%10/%20/%60`) altında sansürün sıfır kârlılığını ve en fazla $7$ komite ihmali ile $\le \lfloor (N_Q - 1)/3 \rfloor$ Bizans quorum hatası altında sınırlı-zamanlı blok kesinliğini kanıtlayan on adet güvenlik ve canlılık teoremi biçimselleştiriyoruz.

---

## 1. Giriş

Açık eşler-arası ağlarda çalışan konsensüs protokolleri eşzamanlı olarak **Güvenlik (Safety)** (hiçbir iki dürüst düğüm çelişen önekleri kesinleştirmez), **Canlılık (Liveness)** (geçerli işlemler eşzamanlılık sonrası sınırlı sürede kesinleşmiş bloklara girer), **Adalet / Sansür Direnci** (dürüst doğrulayıcılar hata olmaksızın dışlanmaz ve ekonomik olarak yıldırılamaz) ve açık kimlik üretimi altında **Sybil / Öğütme Direnci** özelliklerini sağlamak zorundadır [1, 2, 7].

Tek paradigmalı mimariler bu dört özelliği birlikte zorladıklarında yapısal darboğazlara çarpar. Nakamoto PoW [1] fiziksel emekle Sybil hâkimiyetini engeller ancak yalnızca olasılıksal kesinlik sunar ve endüstriyel ASIC/havuz merkezileşmesini tetikler. Saf PoS ve komite-tabanlı BFT protokolleri [2, 9, 10] enerji yoğunlaşmasını ortadan kaldırıp anlık kesinlik sağlasa da derin çatallarda maliyet-dışı simülasyona (nothing-at-stake) [5] ve önericiler slot öncesinde bilindiğinde hedefli lider DoS saldırılarına karşı hassastır. Önceki masternode tasarımları [3] iki katmanlı teminatlı quorumları tanıtmış olmakla birlikte; ücretsiz-giriş komite dolumuna karşı ince ayarlı kota izolasyonunu, slot-hizalı anti-equivocation kurallarına bağlı kesin yedek zaman aşımı sınırlarını ve blok başlıkları ile eşik tanık sertifikaları arasındaki kriptografik izolasyonu tam olarak birleştirememiştir.

### Katkılar

Bu çalışma **ADAM + PoBLS (`v2.1.1.0`, `71003`)** konsensüs ve güvenlik mimarisini altı temel katkı ekseninde kurar:

- **K1 (Sybil-Dirençli Çift Hatlı Komite & Sermaye-Ağırlıklı VRF İzolasyonu):** `SelectAdamNodes` ve `ElectDualTrackValidators` işlevlerini $N = 15$ koltuk (`8 MN + 2 Coin-Lock + 3 Teminatlı PoW + 2 Ücretsiz Giriş`) üzerinde `ADAM_FAIR_COORD_V5` (`4200:250:10:0`, $\ge \%55$ Aktif MN VRF tabanı) ve `ADAM_VRF_KEY_MATURITY = 100` ile biçimselleştirerek, tüm $7$ masternode dışı koltuğun ele geçirilmesinin dahi $\mathcal{A}$'yı hem $T = 8$ hem de $T_{\min} = 8$ altında bıraktığını derleme-zamanı değişmezleriyle kanıtlıyoruz (*Teorem 3*).
- **K2 (10-Etki Alanlı BLS12-381 Anahtar Sabitleme, Tanık İzolasyonu & `"KTLQ"` Makbuzları):** Soğuk/sıcak `KTDIP3` (`evodb`) ayrımı ile MN-dışı `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` V4 kayıt taahhütlerini (`"POWLKv4"`/`"SYBILV4"`) inceleyerek; rogue-key bağışıklığını, bağlamlar arası tekrar-oynatılamazlığı, tohum öğütülemezliğini, `nLlmqWitnessIsolationHeight = 1` ile özetleme sonrası başlık şekillendirilebilirliğine karşı bağışıklığı ve `UPGRADE_LLMQ_RECEIPT` (`202` Mainnet / `201` Testnet & Regtest) kapsamında diskte `block(H-1)` okumadan yalnızca `H-2` DIP3 durumu ve `H-1` başlık özetine karşı doğrulanan 99B `"KTLQ"` `OP_RETURN` makbuzları ile tanık-dövülebilirliğinden bağımsız 1-blok gecikmeli imzacı ilişkilendirmesini kanıtlıyoruz (*Teorem 4 ve Teorem 5*).
- **K3 (Durumsuz 4.080-Permütasyonlu Eş-Asal Özetleme Zinciri):** KRISTA'nın $17$ tek geçişli özet algoritması (`kUniformAlgos`, asimetrik `X11KVS` hariç) üzerindeki deterministik başlık/bulmaca zincirini tanımlayıp $\mathbb{Z}_{2^{256}}$ modülo tam biyektivite ve sıfır entropi kaybını ispatlıyoruz (*Teorem 1*).
- **K4 (Önbellekten Bağımsız PoBLS XOR Ultrametriği & Çift İmzalı Kooperatif PoS):** $(\{0,1\}^{256}, \oplus)$ uzayında eşit olasılıklı $1/N$ önerici adaletini kanıtlıyor (*Teorem 2*), `1.500 ms` PoW/PoS slot-açılış dönüşümünü biçimselleştiriyor ve `ActiveProposalGuard` çift-dal kilidi ile zorunlu iki-imzalı PoS doğrulamasını (`vAdamCoordinatorSig` + `vchBlockSig`) taşıyan çok-sekmeli P2P eş-imzalama protokolünü (`POSCOORDREQ`/`POSCOORDSIG`) sunuyoruz (*Algoritma 2, Teorem 6 ve Teorem 9*).
- **K5 (Kazılmamış Kilit Süresi Aşımıyla Anti-Equivocation Durum Makinesi):** `ComputeQuorumProposalSlot` ve `AllowQuorumSignature` kurallarını tanımlayarak, `25sn` equivocation koruması, `15sn` oturma gecikmesi, `mapCoordProposals` ve **`QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90`** mekanizmasının yükseklik başına BFT güvenliğini korurken kazılmamış sertifikalı blok kaynaklı kalıcı kilitlenmeleri nasıl önlediğini gösteriyoruz (*Algoritma 3, Teorem 7*).
- **K6 (Quorum Dayanıklılığı & Eşit-Ödemeli Sansür-Karşıtı Ekonomi):** Boş-vektör yer tutucularını, `3.000 ms` ADAM / `1.000 ms` LLMQ müsamaha pencerelerini, `chainActive.Tip()` için gecikmiş `QUORUMSIGSHARE` kabulü + `BroadcastLateQuorumSigIfNeeded` + `BuildBestPrevBlockQuorumSignature` ayrık `0x02` BLS birleştirmesini, `5sn` `KTLQ` ihmal vetosunu (`>= 90sn` boşlukta devre dışı), $t \ge 60\text{sn}$ aynı-hat yedek devrini, $t \ge 120\text{sn}$ eşik gevşetmesini, `M-4` PoSe adaletini (Seçenek `1A` altında LLMQ `0` ceza) ve Option A Model D ödemelerini (`%10/%10/%20/%60`) modelleyerek sansür uygulayan koordinatör için $\Delta \Pi_{\text{coord}} \le 0$ olduğunu ve sınırlı sürede canlılık sağlandığını kanıtlıyoruz (*Teorem 8 ve Teorem 10*).

### Makale Düzeni

Bölüm 2 ağ, kriptografi ve tehdit modellerini yetkili parametrelerle birlikte tanımlar. Bölüm 3 Sybil-sertleştirilmiş kayıt ve BLS12-381 anahtar sabitlemesini detaylandırır. Bölüm 4 ADAM VRF tohum zinciri ve Çift Hatlı seçimi belirtir. Bölüm 5 çok-algoritmalı özetleme zincirini türetir. Bölüm 6 PoBLS yedek devri ve Kooperatif PoS eş-imzalamasını biçimselleştirir. Bölüm 7 dinamik BFT LLMQ yapısını, tanık izolasyonunu ve anti-equivocation durum makinesini sunar. Bölüm 8 yer tutucu dayanıklılığı, PoSe adaleti ve Teorem 3–10 ispatlarını kurar. Bölüm 9 literatür karşılaştırmasını yapar, eşzamanlılık sınırlarını özetler ve sonuçları sunar.

---

## 2. Sistem, Zamanlama, Kriptografi ve Düşman Modeli

### 2.1. Kısmi Eşzamanlılık ve P2P Zamanlama Disiplini

Konsensüs düğümleri **kısmi eşzamanlılık** [7] ile yönetilen açık bir eşler-arası ağ üzerinde çalışır: bilinmeyen bir Küresel Kararlılık Zamanı ($\text{GST}$) öncesinde ağ bölünmeleri veya düşman gecikmeleri protokol zamanlayıcılarını geçici olarak aşabilir; $\text{GST}$ sonrasında ise dürüst iletiler dürüst eşler arasında sınırlı $\Delta$ gecikmesi içinde yayılır. Hedef blok aralığı `nTargetSpacing = 30 sn` (`Regtest` üzerinde `10 sn`), `TimeProtocolV2` `15`-saniyelik slot sınırlarıyla hizalanmıştır. Konsensüs güvenliği (*Teorem 3–7*) yalnızca kriptografik varsayımlara ve eşik aritmetiğine dayanır ve tam asenkroni altında bile değişmez kalır; canlılık (*Teorem 10*) ise $\Delta$'nın slot artış zaman aşımlarına (`15sn` oturma / `30sn` yedek / `45sn` devir bütçeleri) uymasıyla garantilenir.

### 2.2. Kriptografik Varsayımlar

Güvenlik parametresi $\lambda = 128$ altında:
1. **Özet Rastgele Kâhinleri (ROM):** $\text{SHA256D}$, `HashX11KVS` (`7`-seviyeli `127`-dallı özyinelemeli CPU kayıt özeti) ve `kUniformAlgos` içindeki $17$ tek geçişli fonksiyonun tamamı bağımsız çarpışma- ve öngörüntü-dirençli rastgele kâhinler olarak modellenir.
2. **Eşleştirmeler & Sahiplik Kanıtı (PoP):** BLS12-381 (`supranational/blst`, $\mathbb{G}_1$ açık anahtarları `48 B`, $\mathbb{G}_2$ imzaları `96 B`, eşleştirme $e: \mathbb{G}_1 \times \mathbb{G}_2 \rightarrow \mathbb{G}_T$) co-CDH zorluğunu sağlar; rogue-key sadeleştirmesi ise açık PoP (`BLS_POP_..._KRISTA_DIP3_POP_V1_` ve `OP_2DROP` madenci PoP) ile 10 ayrık etiket üzerinden etki alanı ayrımıyla önlenir [8].
3. **Standart İmzalar:** İşlem girdileri ve PoS blok imzaları (`vchBlockSig`), kanonik BIP66 düşük-S kodlamasını zorunlu kılan `secp256k1` (`VerifyStrictDER`) kullanır.

### 2.3. Tehdit Modeli

Düşman $\mathcal{A}$ Olasılıksal Polinom Zamanlıdır (PPT); Hat 1B/Hat 2 düğümlerinin keyfi alt kümelerini (en fazla tüm $7$ masternode dışı komite koltuğunu) ve aktif LLMQ masternode'larının kesin Bizans azınlığı $f \le \lfloor (N_Q - 1)/3 \rfloor$'ünü kontrol edebilir ve şu eylemleri gerçekleştirebilir:
- Kayıt bulmacası sınırları ve `240`-anahtar havuz tavanı içinde keyfi teminatsız `Zero-Coin PoW` Sybil anahtarları türetmek;
- Hatalı, sabitlemesiz veya çakışan `ProRegTx` / madenci kayıt betikleri göndermek;
- Koordinatör $C^*$ olduğunda dürüst komite çözümlerini geciktirmek, sansürlemek veya seçici biçimde dışlamak;
- Bir slot içinde çelişen `qblockprop` teklifleri sunmak, etki alanları arası imza tekrar oynatmak, farklı blok özetleri tetiklemek için tanık permütasyonları denemek veya maliyetsiz çatal stake etmek.

$\mathcal{A}$'nın $\ge \lceil 2N_Q/3 \rceil$ LLMQ masternode çoğunluğunu ele geçirmediği ve $\text{negl}(\lambda)$ olasılığı dışında ROM/co-CDH varsayımlarını kıramadığı varsayılır.

### 2.4. Yetkili Konsensüs & Zamanlama Parametreleri (`v2.1.1.0` / `71003`)

| Kategori | Parametre / Sabit | Mainnet Değeri | Konsensüs / Güvenlik Rolü |
| :--- | :--- | :--- | :--- |
| **Sürüm & Çatallar** | `PROTOCOL_VERSION`, `UPGRADE_SEGWIT`, `MODELD`, `UPGRADE_LLMQ_RECEIPT` | `71003`, `H1` / `H200` / `H202` | Birleşik V12 / Model D / PoS (`200`), `"KTLQ"` Makbuz (`202`; `201` TN/RT), SegWit/V1–V4 (`H1`) |
| **Başlangıç Zorluğu** | `powLimit`, `nAdamDifficultyShiftV1 / V2` | `(~0) >> 20`, `10` / `6` | `0x1e0ffff0` (`~30sn` erken bloklar); $\text{scaledTarget} = \min(\text{Target} \ll \text{shift}, \text{powLimit})$ |
| **Komite Kotaları** | `ADAM_MODELD_MINERS_COUNT`, Hat `(MN, CL, FP, ZC)` | `15`, `(8, 2, 3, 2)` | Derleme-kanıtlı `8 >= 8`, `T_min = 8 > 7` MN-dışı koltuk |
| **ADAM Eşikleri** | `nAdamThresholdModelD`, `T_bootstrap`, `nAdamThresholdBootstrapLimit` | `8`, `5` (MN`<8` ise `3` min), `50.000` | Aktif MN $\ge 8$ olur olmaz anında `8` (`Testnet`: `3`) zorunlu |
| **VRF Olgunluk & Taban** | `ADAM_VRF_KEY_MATURITY`, `nProUpRegCooldownBlocks`, `ADAM_FAIR_COORD_V5` | `100` blok, `100` blok, `>= %55` | Ağırlıklar `4200 : 250 : 10 : 0`; `11 * sumNonMN > 9 * sumMN` ölçekleme |
| **Müsamaha & Slot** | `ADAM_SOLUTION_GRACE_WINDOW_MS`, `LLMQ_SIG_GRACE_WINDOW_MS`, `ADAM_SLOT_PRIORITY_WINDOW_MS` | `3.000 ms`, `1.000 ms`, `1.500 ms` | `15/15` teslimat, quorum imzası toplama ve PoW/PoS slot dönüşümü |
| **Artış Takvimi** | Yedek Coord / Devir / Gevşetme / Slot | `45sn` (`30sn` slot) / `60sn` / `120sn` (`60sn` adım) | `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8` (`> 7`) ile sınırlı |
| **LLMQ Kilit Durumu** | `EQUIVOCATION_GUARD` / `SLOT_SETTLE` / `UNMINED_LOCK_EXPIRY` | `25sn` / `15sn` / `90sn` | Slot-hizalı anti-equivocation + kilitlenme kurtarma (`5sn` sınır müsamahası) |
| **Canlılık & Eşitleme** | `ADAMSOL` `VERACK`, `5sn` `KTLQ` veto (`90sn` boşluk muaf), `M-4` PoSe | `32` ileti, `5sn`/`90sn`, `-5` / `0` / `+5` | Sessiz birincil komite & kaçırılan birincil coord `+5`; LLMQ imzasızlık `0` (`%10/N` kayıp) |

---

## 3. Sybil-Sertleştirilmiş Kimlik, Kayıt ve BLS12-381 Anahtar Sabitleme

`v2.0.0.1` (`71001`) sürümünde bellek içi eski `mnodeman` oylaması ve eski zincir-içi MN kalp atışı (`mnpingstate_v3`) kaldırılmış olup her kimlik kesin biçimde UTXO/`evodb` durumuna ve kriptografik anahtarlara bağlanır (`src/evo/deterministicmns.cpp`, `src/adam.cpp`, `src/crypto/bls.cpp`):

### 3.1. KTDIP3 Deterministik Masternode'lar (`UPGRADE_DIP3`)

Aktif Masternode'lar `4.200 KRISTA` harcanmamış teminat kilitleyip özel `ProRegTx` (`nVersion == 2`, zorunlu `blsPoP`, sıkıştırılmış `pubKeyOwner`) işlemiyle kaydolur; hizmet uç noktalarını `ProUpServTx`, anahtar rotasyonlarını `ProUpRegTx` ve iptalleri `ProUpRevTx` ile günceller. Sıcak düğüm operatörleri yalnızca `blsPubKeyOperator` tutar; soğuk teminat fonlarına (`pubKeyOwner`) erişemez. İki bekleme süresi kimlik kararlılığını korur:
- `consensus.nProUpRegCooldownBlocks = 100` (`nOperatorKeyHeight` üzerinden `bad-proupreg-cooldown`) operatör BLS anahtar rotasyonlarını sınırlar;
- `consensus.nPoseReviveCooldownBlocks = 120` anlık PoSe yasaklama döngülerini engeller.

Tüm DIP3 imzaları (`ADAM_VRF`, `ADAM_COORD`, `ADAM_SOL`, `LLMQ_BLOCK`, `POS_COORD_REQ`), **boş `ecdsaSig`** gerektiren `VerifyDip3OperatorBLS` (`SignBLSOperatorOnly`) ile doğrulanır ve PoSe-yasaklı/iptal edilmiş durumlarda hata durumunda reddedilir (fail-closed).

### 3.2. Masternode Dışı Kayıt Hatları ve V4 BLS Sabitlemesi

`UPGRADE_HARDENING_V4` (`Yükseklik 1`) altında tüm MN-dışı kayıt çıktıları (`Coin-Lock`, `Funded PoW-Lock`, `Zero-Coin PoW`), `AcceptToMemoryPoolWorker`, `CheckBlock`, `CheckInputs` ve `ExtractBlockMinerRegEntries` katmanlarında özdeş olarak zorlanan `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` önekini koymak ZORUNDADIR (`CheckRegistrationBlsBinding` eksik öneki `bad-txns-minerreg-missing-bls`, geçersiz PoP'u `bad-txns-minerreg-bls-pop` ve başka bir sahibe bağlı anahtarı `bad-txns-minerreg-dup-bls` hatasıyla reddeder). Doğrulanan kayıtlar LevelDB `"adamregcache_v3"` içinde kalıcılaşır ve `(blsPubKey, nHeight, blockHash)` üçlüsünü çatal-duyarlı `CAdamBlsPinCache` (`"adampinstate_v4"` içinde `PinBLSPubKey` + `MakeActiveChainPinPredicate`) içine sabitler; böylece yetim çatallardaki bağlamalar reorg anında otomatik geçersizleşir. `VerifyAdamOrDip3Signature` imzalamayı **yalnızca kayıtlı sabit BLS anahtarıyla** sınırlar.

| Kayıt Yolu | Koltuk Hattı | Sermaye Kilidi / Tx Sınırları | Bulmaca & Öngörüntü Bağlaması (V4) | Olgunluk & Ömür / TTL | Coord VRF Ağırlığı |
| :--- | :---: | :--- | :--- | :--- | :---: |
| **KTDIP3 Masternode** | Hat 1A (`8`) | `4.200 KRISTA` harcanmamış; DIP3 v2 `ProRegTx` | `blsPoP` (`PROTX_POP` DST) | `100` blok VRF olgunluğu; geçerliyken süresiz | `4.200` ($\ge \%55$ taban) |
| **Coin-Lock (`lock`)** | Hat 1B (`2`) | `250 KRISTA` CLTV; `100`-onay girdi; maks `1`/tx, `1`/blok | `<blsPubKey><blsPoP>OP_2DROP`; `33B` pk | `100` blok VRF olgunluğu; `2.880+` blok (`2.900` cüzdan) | `250` |
| **Teminatlı PoW-Lock** | Hat 2 (`3`) | `10 KRISTA` CLTV; `100`-onay girdi; maks `1`/tx, `1`/blok | `"KRPL"\|\|H(chal\|\|blsPk)\|\|pk\|\|"POWLKv4"\|\|nonce` (`15`-bit `HashX11KVS`) | `100` blok meydan okuma güncelliği & VRF olgunluğu; `2.880+` blok | `10` |
| **Zero-Coin PoW** | Hat 2 (`2`) | `0 KRISTA` (`0x01:0` nöbetçi); maks `1`/blok, `240`-anahtar sınırı | `"KRZC"\|\|H(chal\|\|blsPk)\|\|pk\|\|"SYBILV4"\|\|nonce` (`15`-bit eşitlik) | `10`-blok pencere (`8` mempool); `240`-blok ömür (`260` cüzdan) | `0` (teminatlı varken) |

### 3.3. 10-Etki Alanlı BLS12-381 Ayrımı

`GetBLSDomainTag(BLSDomain)` (`src/crypto/bls.cpp`) her imzayı IETF standardıyla uyumlu tekil bir şifre takımı DST dizgesine bağlar:
- PoP etiketi: `BLS_POP_BLS12381G2_XMD:SHA-256_SSWU_RO_POP_KRISTA_DIP3_POP_V1_` (`BLSDomain::PROTX_POP`);
- Dokuz imza etiketi (`BLS_SIG_BLS12381G2_XMD:SHA-256_SSWU_RO_NUL_KRISTA_<ROL>_V1_`), `<ROL>` $\in$ `{ADAM_VRF, ADAM_COORD, ADAM_SOL, LLMQ_BLOCK, LLMQ_TREASURY, POS_BLOCK, POS_COORD_REQ, PROTX_UPSERV, PROTX_UPREV}`.

---

## 4. ADAM Seçim Katmanı: Yuvarlanan VRF Tohumları, Çift Hatlı Kotalar ve Sermaye-Ağırlıklı VRF

### 4.1. Yuvarlanan VRF Tohum Evrimi (`ComputeNextAdamSeed`)

`UPGRADE_ADAM` ($H \ge 200$) itibarıyla $H$ yüksekliğindeki blok, $\text{Seed}_H$ değerini $(H-1)$ bloğunun VRF kanıtından deterministik olarak hesaplar (`src/adam.cpp:1262`):

$$\text{Seed}_H = \text{SHA256D}\left(\text{Seed}_{H-1} \mathbin{\Vert} \text{blsPubKey}_{H-1}[48\text{B}] \mathbin{\Vert} \text{blsSig}_{H-1}[96\text{B}]\right)$$

Burada $\text{blsSig}_{H-1} = \text{Sign}_{sk_{C^*}}\big(\text{Seed}_{H-2}; \text{DST}_{\text{ADAM\_VRF}}\big)$, blok başlığı özeti `CBlockHeader::GetHash()` hesaplanmadan **önce** `vAdamVRFProof` içine gömülerek sonraki epok tohumunu $(H-1)$ bloğunun değişmez kimliğine kriptografik olarak mühürler.

### 4.2. Çift Hatlı Komite ve Sermaye-Ağırlıklı Koordinatör VRF'i

Yükseltme sınırları arasında önbellek bulaşmasını önlemek için `SelectAdamNodes`, sınırlı LRU önbelleğini `(seed, nHeight, fOpenEntry, fModelD, vrfMaturedKeys, activeMNs, poolDigest)` anahtarıyla indeksler. Algoritma 1 kesin seçim prosedürünü tanımlar.

```text
Algoritma 1: SelectAdamNodes & ElectDualTrackValidators (Model D, N = 15)
Girdi: Yuvarlanan Seed_H, Yükseklik H, Aktif KTDIP3 MN M, Coin-Lock CL, Teminatlı PoW FP, Zero-Coin ZC
Çıktı: Birincil Komite V[0..14], Hat Yedek Kuyrukları S_MN, S_CL, S_OP, Koordinatör C*

1. Doğrulanmış >= 100-blok VRF olgunluk bayraklarıyla aday kümelerini kur (ADAM_VRF_KEY_MATURITY = 100).
   Havuzdaki her pk için deterministik sıralama anahtarını hesapla:
     Rank(pk) = SHA256D(Seed_H || pk)   // kesinlikle 33-bayt sıkıştırılmış pk (UPGRADE_FAIRNESS)
   M, CL, FP, ZC listelerini Rank(pk) artan sırada diz.
2. Komite Seçimi (ElectDualTrackValidators, H >= nAdamDualTrackHeight = 200):
   a) Alt-Hat 1A (8 koltuk): M'den en üst min(|M|, 8) elemanı V'ye al.
   b) Alt-Hat 1B (2 koltuk): CL'den en üst min(|CL|, 2) elemanı V'ye al.
      Hat 1B'de boşluk kalırsa sırayla kullanılmamış M -> FP -> ZC ile taşır.
   c) Hat 2 (5 koltuk, nAdamOpenEntryHeight = 1):
      - Öncelik 2A (3 koltuk): FP'den en üst min(|FP|, 3) teminatlı PoW-Lock/Bootstrap al.
      - Öncelik 2B (2 koltuk): ZC'den en üst min(|ZC|, 2) Zero-Coin Açık Giriş madencisi al.
      - Kalan Hat 2 boşluklarını şu sırayla doldur: kullanılmamış FP/Bootstrap -> kullanılmamış ZC.
   d) Küresel Komite Taşırması (|V| < 15 ise):
      Kalan slotları kesin öncelikle doldur: kullanılmamış M -> Açık PoW (FP -> ZC) -> kullanılmamış CL.
   e) Aynı-hat yedek kuyruklarını S_MN, S_OP, S_CL olarak Rank sırasını m >= 15 için koruyarak kur.
3. Koordinatör Seçimi (ADAM_FAIR_COORD_V5):
   Cand = {pk in TeminatlıHavuz : keyAge(pk) >= 100} seç; boşsa Cand = TeminatlıHavuz al.
   Eğer Cand boş değilse:
     sumMN = 4200 * |Cand kes. M|;  sumNonMN = 250 * |Cand kes. CL| + 10 * |Cand kes. FP|.
     Eğer 11 * sumNonMN > 9 * sumMN ise:  // 256-bit arith_uint256 ile kesin >= %55,0 MN tabanı uygula
       Ölçekle: weight_MN(pk) = 4200 * (11 * sumNonMN); weight_NonMN(pk) = w(pk) * (9 * sumMN);
     Değilse:
       weight(pk) = w(pk) in {4200, 250, 10}.
     W_tot = toplam(weight(pk)).
     u = UintToArith256(SHA256D(Seed_H || "ADAM_FAIR_COORD_V5")) mod W_tot.
     Kümülatif aralığı u'yu kapsayan C* in Cand elemanını seç.
   Aksi hâlde (Bootstrap / Zero-Coin Yedeği):
     Bootstrap anahtarlarından (Blok 1..199) veya ZC'den en üst Rank(pk)'yı seç.
```

---

## 5. Durumsuz Çok-Algoritmalı Blok Özetleme Zinciri ve Bulmaca Hattı

### 5.1. Düzgün Tek-Geçişli Seçici & V12 3-Permütasyon Çözücü

`UPGRADE_FAIRNESS` (`Yükseklik 1`) altında KRISTA, komite bulmaca algoritmalarını `kUniformAlgos` kümesiyle sınırlar (`17` algoritma: `blake`, `bmw`, `groestl`, `jh`, `keccak`, `skein`, `luffa`, `cubehash`, `shavite`, `simd`, `echo`, `DoubleSHA256`, `hamsi`, `fugue`, `shabal`, `whirlpool`, `haval`) ve asimetrik `127`-dallı CPU avantajını önlemek için `11` indeksli `X11KVS`'i **açıkça dışarıda bırakır** (`X11KVS` yalnızca `"POWLKv4"`/`"SYBILV4"` kayıt kimlik kapılarında kullanılır).

Sürüm 12 blokları (`UPGRADE_POMBL = 200`) için `GetAdam3PermutationAlgos(hashPrevBlock, MinerPubKey_i)` tekrarsız 3 **ayrı** indeks çeker ($P(17,3) = 4.080$ permütasyon). `Challenge = Seed_H || CompactSize(MinerPubKey_i) || MinerPubKey_i || LE32(Nonce_i)` ve koltuk indeksi $k_i = \text{minerIdx} + 1$ verilmişken doğrulayıcı $i$ şu eşitsizliği sağlayan nonce arar:

$$\text{PuzzleHash} = \text{Hash}_{\text{algo}_1}\!\Big(\big(\text{Hash}_{\text{algo}_2}\big((\text{Hash}_{\text{algo}_3}(\text{Challenge}) \cdot k_i) \bmod 2^{256}\big) \cdot k_i\big) \bmod 2^{256}\Big) \le \text{scaledTarget}$$

Burada $\text{scaledTarget} = \min(\text{Target} \ll \text{activeShift}, \text{powLimit})$ şeklindedir (`activeShift` Model D sonrası V12'de `6`; V11'de `10`). Her doğrulayıcı `PuzzleHash` değerini `BLSDomain::ADAM_SOL` altında BLS anahtarıyla imzalar (`vAdamSolutions[i]`).

### 5.2. Durumsuz Blok Başlığı Özetleme Zinciri (`CBlockHeader::GetHash()`)

Başlık özetleme sırasında `vAdamCoordinatorSig` ve **`vQuorumSig` (V12 izole tanığı)** alanları hariç tutulur; `vAdamMiners`, `vAdamSolutions` ve `vAdamVRFProof` dâhil edilir. $M = |\text{vAdamMiners}|$ (V12 için `vAdamSolutions.size() == M`; `fFallbackMode` için $M - 1$) olmak üzere her $i \in \{0, \dots, M-1\}$ turu için:
1. `roundHash_i = SHA256D(hashPrevBlock || LE32(i))` ve tek eş-asal çarpan $m_i = \max(3, \text{roundHash}_i[0] \mid 1)$ hesapla.
2. $X_0 = \text{SerializedHeader}$ ve $X_{i>0} = H_{i-1}$ alarak $m_i$ ile modüler çarpılan 3-permütasyon bileşik özetini değerlendir:

$$H_i^{(3)} = \text{Hash}_{\text{algo}_3}(X_i), \quad H_i^{(2)} = \text{Hash}_{\text{algo}_2}\big((H_i^{(3)} \cdot (i+1)) \bmod 2^{256}\big), \quad H_i = \Big(\text{Hash}_{\text{algo}_1}\big((H_i^{(2)} \cdot (i+1)) \bmod 2^{256}\big) \cdot m_i\Big) \bmod 2^{256}$$

Son değer $H_{M-1}$ kanonik `CBlockHeader::GetHash()` çıktısıdır.

**Teorem 1 ($\mathbb{Z}_{2^{256}}$ Modülo Biyektivite ve Sıfır Entropi Kaybı).** *Tek çarpan $m_i \ge 3$ olan her tur $i$ için $\phi_i(x) = (x \cdot m_i) \bmod 2^{256}$ modüler çarpma operatörü $\mathbb{Z}_{2^{256}}$ üzerinde bir biyeksiyondur; sıfır min-entropi kaybı üretir ve çok-turlu çakışma yozlaşmasını engeller.*

*İspat.* `1` ile bitsel VEYA (OR) işlemi $m_i$'nin en düşük anlamlı bitini sabitler, yani $m_i \equiv 1 \pmod 2$. Modülüs $2^{256}$ yalnızca $2$ asal çarpanından oluştuğundan $\gcd(m_i, 2^{256}) = 1$ geçerlidir ve $m_i \in \mathbb{Z}_{2^{256}}^{\times}$ birimler grubundadır. Euler totient teoremi uyarınca $m_i$ tekil bir terse ($m_i^{-1} = m_i^{2^{255}-1} \bmod 2^{256}$) sahiptir. Dolayısıyla $x \mapsto (x \cdot m_i) \bmod 2^{256}$ tüm $2^{256}$ özet üzerinde birebir ve örtendir; $M = 15$ turun tamamında çarpışma entropisini korur ve $i \ne j$ indeksleri arasındaki yer değiştirme simetrisini kırar. $\blacksquare$

---

## 6. PoBLS Ultrametrik Yedek Devri ve Kooperatif Hibrit PoS Eş-İmzalaması

### 6.1. PoBLS Uzaklık Uzayı ve Yansız Yedek Sıralaması

Birincil Koordinatör $C^*$, `ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45` saniye içinde bloğu kesinleştirip yayamazsa, önerici yetkisi **Proof of BLS (PoBLS)** XOR uzaklığına göre sıralanan seçilmiş komiteye devredilir (`src/adam.cpp`). Her doğrulayıcının $(pk_{\text{bls},i}, \sigma_i)$ bilgisinden:

$$T_i = \text{SHA256D}\left(pk_{\text{bls},i}[48\text{B}] \mathbin{\Vert} \sigma_i[96\text{B}] \mathbin{\Vert} \text{LE32}(H)\right), \qquad T_{\text{target}} = \text{SHA256D}\left(\text{Seed}_H \mathbin{\Vert} \text{LE32}(H)\right), \qquad D_i = T_i \oplus T_{\text{target}}$$

`UPGRADE_HARDENING_V3` (`H-3`) uyarınca `RankValidatorsByPoBLSDistance` her dürüst eşin birebir aynı `vRanked` listesini hesaplaması için yerel `mapSolutions` varlığını sıralamadan bilinçli olarak hariç tutar; ardından $D_i$ değerine göre artan sıralamadan önce `ADAM_VRF_KEY_MATURITY = 100`-blok olgunlaşmış doğrulayıcılara öncelik verir.

**Teorem 2 (Ultrametriklik ve $1/N$ Önerici Seçim Adaleti).** *$\{0,1\}^{256}$ üzerinde $d(x,y) = x \oplus y$ tanımlansın. $(\{0,1\}^{256}, d)$ bir ultrametrik uzaydır ve ROM + deterministik BLS imzaları altında seçilmiş olgunlaşmış $N$ komite doğrulayıcısının her biri yedek rotasyonun `0`. slotunu ($D_i = \min_j D_j$) kesinlikle $1/N$ olasılıkla kazanır.*

*İspat Taslağı.* Negatif-olmama ($d(x,y)=0 \iff x=y$) ve simetri ($x\oplus y = y\oplus x$) doğrudan $\mathbb{F}_2^{256}$ özellikleridir. $x, z$ arasındaki en yüksek farklı bit indeksinin ara nokta $y$ ile karşılaştırılması $\text{msb}(x \oplus z) \le \max(\text{msb}(x \oplus y), \text{msb}(y \oplus z))$ eşitliğini ve güçlü ultrametrik üçgen eşitsizliği $d(x,z) \le \max(d(x,y), d(y,z))$ kuralını verir [12]. $(pk_{\text{bls},i}, \sigma_i)$ doğrulayıcı başına deterministik ve $T_{\text{target}}$'tan ($H-1$ bloğunda kesinleşen $\text{Seed}_H$) bağımsız olduğundan $T_i$, $\{0,1\}^{256}$ üzerinde düzgün dağılır; sabit $T_{\text{target}}$ ile XOR işlemi $\{0,1\}^{256}$ üzerinde biyektif bir permütasyon yaratarak $\{D_i\}_{i=1}^N$ değişkenlerini $[0, 2^{256}-1]$ aralığında bağımsız ve özdeş dağılımlı (i.i.d.) kılar. Simetriden $\Pr[D_i = \min_j D_j] = 1/N$ elde edilir. $\blacksquare$

### 6.2. Slot Rotasyonu, Müsamaha Pencereleri ve Kooperatif PoS P2P Eş-İmzalaması (`POSCOORDREQ` / `POSCOORDSIG`)

Hibrit bloklar (`H >= 200`) hem PoW hem de Kooperatif PoS (`PoS 1.0x` + canlı yenilenebilir `PoL 3.0x`; gönüllü `PoB 6x`/`PoM 1.25x` `v2.0.0.1` içinde çıkarılmıştır) destekler. Dönüşümlü slot açılışları `!pindexPrev->IsProofOfStake()` koşuluna bağlı **`ADAM_SLOT_PRIORITY_WINDOW_MS = 1.500 ms`** öncelik penceresi vererek PoW ve PoS bloklarının doğal biçimde sırayla gelmesini sağlarken `1,5sn` sonrasında diğer tarafa sorunsuz izin verir. Her PoS bloğu hem `vAdamCoordinatorSig` hem de staker imzası `vchBlockSig` taşımak ZORUNDADIR.

```text
Algoritma 2: Yedek Slot Ataması & Dağıtık POSCOORDREQ / POSCOORDSIG Eş-İmzalaması
1. Yedek Zamanlaması (t = nBlockTime - nParentTime):
   - Eğer t < 45sn: activeCoordinator = birincil C* (erken yedek reddedilir: bad-adam-coord-sig).
   - Eğer t >= 45sn:
       nRawSlot    = (t - 45) / 30
       nSlotOffset = (t - 45) % 30
       activeFallback = vRanked[nRawSlot mod |vRanked|]
       prevFallback   = vRanked[(nRawSlot - 1) mod |vRanked|] (nRawSlot > 0 ise)
     Doğrulama activeFallback'i, (nRawSlot > 0 ve nSlotOffset < 5sn iken) prevFallback'i veya C*'ı kabul eder.
2. Uzak PoS Eş-İmzalaması (PoS staker activeCoordinator'ı yerelde tutmuyorsa):
   - Staker şablonu kurar (vAdamSolutions >= T), coinstake anahtarıyla ComputePoSCoordRequestHash'i imzalar
     ve çok-sekmeli P2P POSCOORDREQ yayınlar (eşler CheckBlock(fCheckSig=false) & CheckProofOfStake ile aktarır).
   - Aktif Koordinatör düğümü VerifyPoSCoordRequestAuth + TestBlockValidity doğrular, aynı koordinatörce
     çakışan PoW+PoS üretimini önleyen AcquireCoordinatorProposalSlot(parentHash, C*) tekil teklif kilidini alır,
     vAdamVRFProof & vAdamCoordinatorSig ekler ve mapSeenPoSCoordReqs ile eşleşen POSCOORDSIG yayınlar.
```

---

## 7. Dinamik BFT LLMQ Sertifikasyonu, Tanık İzolasyonu ve Anti-Equivocation Durum Makinesi

### 7.1. Epok Ön-Tohum Üyeliği ve Dinamik BFT Eşikleri

$H \ge 200$ (`UPGRADE_MODELD`) yüksekliğinde aktif quorum boyutu `evodb` KTDIP3 aktif masternode sayısından `GetTargetQuorumSize` ile ölçeklenir:
$$N_Q = 5 \; (n_{\text{MN}} < 25), \quad 9 \; (25 \le n_{\text{MN}} < 50), \quad 11 \; (50 \le n_{\text{MN}} < 100), \quad 15 \; (n_{\text{MN}} \ge 100)$$
Mainnet'te $H \ge 1.400$ (`>= 1.000` Testnet, `>= 800` Regtest) itibarıyla `GetActiveQuorum`, etkileşimli Feldman/Pedersen VSS/DKG olmaksızın **Deterministik Kurul BLS Çoklu İmzası** komitesi kurmak için **her blokta** epok tohumu `seedHeight = ((H / quorumEpochInterval) * quorumEpochInterval) - 1` (`quorumEpochInterval = 100` Mainnet, `10` Testnet/Regtest) üzerinde `BuildDeterministicQuorum(H)` yürütür; `pindexPrev` aktif masternode'larını **`seedHeight - 1`** `evodb` anlık görüntüsüyle kesiştirerek $\text{SHA256D}(\text{Seed}_{\text{seedHeight}} \mathbin{\Vert} \text{collateralOutpoint})$ ile deterministik sıraya koyar. Doğrulama `BLSDomain::LLMQ_BLOCK` altında `llmq::GetQuorumThreshold(N_Q)` ile katı $\lfloor 2N_Q/3 \rfloor + 1$ eşiğini (`4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`) flat 99 baytlık O(1) kompakt BLS12-381 sertifikalarıyla (`BuildCompactQuorumSignature` ile `FORMAT_COMPACT_AGG_BLS = 0x02` veya P2PK başlangıç yedeğinde `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03`) zorlar.

| Aktif MN (`evodb`) | Quorum Boyutu ($N_Q$) | BFT Eşiği ($T_Q = \lfloor 2N_Q/3 \rfloor + 1$) | Tolere Edilen Maks. Bizans Hata ($f$) | Equivocation Kilit Durum Geçişleri (`AllowQuorumSignature`) |
| :---: | :---: | :---: | :---: | :--- |
| `< 25` | `5` (`<5` ise `1..4` MN + kota yedeği) | `4` | `1` | **Başlangıç (`slot = 0`)**: `(blockHash, C*)` üzerine `25sn` koruma; aynı `blockHash` tekrarı serbest. |
| `25 – 49` | `9` | `7` | `2` | **Yüksek Slot (`nSlot > prev.nSlot`)**: `>= 25sn` koruma, `>= 15sn` oturma VE `!IsAnyProposalLocked` gerekir. |
| `50 – 99` | `11` | `8` | `3` | **Kazılmış / Kilitli (`mapBlockIndex` içinde veya paylar `< 90sn`)**: sert geçiş kilidi çifte sertifikayı önler. |
| `>= 100` | `15` | `11` | `4` | **Kazılmamış Zaman Aşımı (`>= 90sn`)**: pay-bazlı kilit (`!in mapBlockIndex`) `90sn`'de çözülür ve ağı açar. |

### 7.2. Tanık İzolasyonu ve Slot-Hizalı Anti-Equivocation (`AllowQuorumSignature`)

`nLlmqWitnessIsolationHeight = 1` uyarınca `vQuorumSig`, `CBlockHeader::GetHash()` hesabından kesin biçimde çıkarılmıştır; böylece kesinlik sertifikasyonu başlık kimliğinden ayrıştırılırken `UPGRADE_LLMQ_RECEIPT` (`v2.1.1.0`, Mainnet `202` / Testnet & Regtest `201`) `txPayee` (`block.vtx[0]` PoW / `block.vtx[1]` PoS coinstake) sonuna diskte `block(H-1)` veya RAM imzası okumadan yalnızca `H-2` DIP3 durumu ve `H-1` başlık özetine karşı doğrulanan hash-taahhütlü 99B `"KTLQ"` `OP_RETURN` makbuzu yerleştirir. Ayrıca `QUORUMSIGSHARE` `chainActive.Tip()` için gecikmiş `H-1` paylarını kabul eder, `BroadcastLateQuorumSigIfNeeded` uç bağlantısında eksik kendi payımızı yayınlar, `BuildBestPrevBlockQuorumSignature` ayrık `0x02` BLS imzalarını birleştirir ve `PROPOSEBLOCK` `>= 5sn` görülen imzacıyı dışlayan teklifi veto eder (`>= 90sn` boşlukta devre dışı). Hem çifte-blok sertifikasyonunu hem de kazılmamış bir sertifikalı bloğun yayılım öncesi takılmasıyla doğacak kilitlenmeyi önlemek için `src/llmq.cpp`, Algoritma 3'ü (`ComputeQuorumProposalSlot` & `AllowQuorumSignature`) uygular.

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

## 8. Quorum Dayanıklılığı, Yer Tutucu Protokolü, PoSe Adaleti ve Biçimsel Güvenlik İspatları

### 8.1. Zaman-Artışlı Dayanıklılık, Yer Tutucular & R35-1 Veto Kuralları

Birincil doğrulayıcı haklarını korurken tek-düğüm çökmelerinin blok üretimini durdurmasını önlemek için:
1. **Boş Yer Tutucular & Müsamaha Pencereleri:** Koordinatörler $T$ çözümüne ulaştıktan sonra `ADAM_SOLUTION_GRACE_WINDOW_MS = 3.000 ms` (LLMQ imzalamasında `LLMQ_SIG_GRACE_WINDOW_MS = 1.000 ms`) bekler ve eksik koltuklar için `vAdamSolutions[i]` içine `vAdamMiners` ile 1:1 konumsal hizalamayı koruyan boş `std::vector<unsigned char>()` yer tutucusu yerleştirir. `VERACK` üzerinde eşler `MAX_ADAMSOL_SYNC_PER_PEER = 32` adet önbellekli uç çözümünü eşitleyerek (`CollectCachedAdamSolutionsForTip`) duraksamalarda `60sn`'de bir tekrar yayınlar (`ADAMSOL_REBROADCAST_INTERVAL_SECS = 60`).
2. **Aynı-Hat Yedek Devri ($t \ge 60\text{sn}$):** `nBlockTimeDiff >= ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS = 60` (`30sn` slotlar) noktasında `ResolveAdamCommitteeForTime` / `ValidateAdamCommitteeForTime` (`pView` ile doğrulanır), sessiz birincil koltuğun $t \in \{\text{MN}, \text{CL}, \text{OpenPoW}\}$ hattı içinde sıralı kurala (`k_t > prevStandbyIdxInTrack[t]` ve `k_t < nReplacedInTrack[t] + nSlot`) uyan bir **aynı-hat** yedek doğrulayıcıyla ikamesine izin verir. **R35-1 (`UPGRADE_HARDENING_V4`)** uyarınca `qblockprop` LLMQ seçmenleri hem: (a) $t \ge 60\text{sn}$ anında yerelde geçerli birincil çözüm önbellekteyken yapılan `vAdamMiners[i] != vExpectedMiners[i]` ikamelerini, hem de (b) yerelde **`>= 5sn`** (`mapAdamSolutionFirstSeen`) boyunca geçerli çözümü önbellekte duran birincil doğrulayıcının dışlandığı (`vAdamSolutions[i].empty()`) teklifleri **veto eder**.
3. **Sınırlı Eşik Gevşetmesi ($t \ge 120\text{sn}$):** `ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS = 120` sonrasında `GetAdamEffectiveThreshold`, gereken $T$'yi `60sn`'de `1` düşürür ancak aktif MN $\ge 8$ iken veya önyükleme sonrasında `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8` alt sınırının altına asla inmez (yalnızca MN `< 8` iken `3`).
4. **M-4 PoSe Adaleti & Eşit-Ödeme Dağılımı:** Option A Model D (`H >= 200`) ve `UPGRADE_LLMQ_RECEIPT` (Mainnet `202` / Testnet & Regtest `201`) altında Net Ödül (`%93`, Dönem 0'da `15,8100 KRISTA`); `%10` Pasif MN (`1,5810`), `"KTLQ"` makbuzu ile İmzacı-Odaklı 1-blok gecikmeli LLMQ (`1,5810`, `N_Q` koltuğa bölünüp yalnızca `qsigReceipt.nSignerMask` imzacılarına ödenir; Seçenek `1A` altında imzasızlıkta `0` ceza), `%20` Üretici (`3,1620` PoW / `%17` Staker `+ nFees` + `%3` PoS Koordinatör) ve $15$ koltuk arasında çözülen her koltuğa tam **`%4,00` (`0,6324 KRISTA`)** (`15/15` iken `0` kalan) eşit doğrulayıcı payı dağıtır; sahipsiz/imzasız paylar `%50` Otomatik Protokol Yakımı + `%50` Geliştirici Hazinesi olarak ayrılır (yedekle ikame edilen sessiz birincil komite koltukları ve kaçırılan birincil koordinatörler `+5` PoSe cezası alır; `-5` iyileşme başlık-taahhütlü katılım üzerinden işler).

### 8.2. Biçimsel Güvenlik ve Canlılık İspatları

**Teorem 3 (Çift Hatlı Sybil ve Quorum Ele Geçirme Güvenliği).** *$\mathcal{A}$ Hat 1B (`2` Coin-Lock) ve Hat 2 (`3` Teminatlı PoW-Lock + `2` Zero-Coin) koltuklarının tamamını (%100) ele geçirse ve `240` adede kadar Sybil Zero-Coin anahtarı kaydetse bile, doğrulanmış aktif Masternode sayısı $\ge 8$ iken (veya $H \ge 50.000$) $\mathcal{A}$ en fazla $7$ komite koltuğu kazanabilir; ne $T = 8$'e ne de $T_{\min} = 8$'e ulaşabilir ve sınırlı $\le \%45$ Koordinatör VRF olasılığını aşamaz.*

*İspat Taslağı.* `src/adam.h` içindeki derleme-zamanı statik doğrulamaları `ADAM_MODELD_COIN_LOCK_TRACK_QUOTA + ADAM_MODELD_OPEN_POW_TRACK_QUOTA = 2 + 5 = 7 < ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8 <= ADAM_MODELD_MASTERNODE_TRACK_QUOTA = 8` ilişkisini kilitler. `CheckBlock` boş yer tutucuları geçersiz (`false`) saydığından MN-dışı anahtarlar $t$'den bağımsız olarak en fazla $7 < 8$ geçerli bulmaca çözümü sunabilir; böylece blok başına en az $1$ Aktif Masternode imzası zorunlu kalırken $8$ dürüst Aktif Masternode tüm $7$ MN-dışı koltuk çevrimdışı olsa dahi $8 \ge T$ koşulunu sağlar. Teminatlı düğümler varken Zero-Coin anahtarları `0` VRF ağırlığına sahiptir ve `ADAM_FAIR_COORD_V5` ile $\Pr[C^* \in M] \ge \frac{11 \cdot \text{sumMN} \cdot \text{sumNonMN}}{11 \cdot \text{sumMN} \cdot \text{sumNonMN} + 9 \cdot \text{sumMN} \cdot \text{sumNonMN}} = \frac{11}{20} = \%55$ olduğundan MN-dışı Koordinatör olasılığı $\le \%45$ ile sınırlıdır. $\blacksquare$

**Teorem 4 (Rogue-Key Bağışıklığı ve Etki Alanları Arası Tekrar Oynatma Direnci).** *co-CDH ve SHA-256 çarpışma direnci altında hiçbir PPT düşmanı açık anahtar sadeleştirmesiyle sahte toplu `vQuorumSig` üretemez veya herhangi bir BLS12-381 imzasını farklı ADAM/PoBLS/DIP3/LLMQ doğrulama noktaları arasında çapraz uygulayamaz.*

*İspat Taslağı.* Her `evodb` KTDIP3 anahtarı ve her MN-dışı `UPGRADE_HARDENING_V4` madenci anahtarı zorunlu Sahiplik Kanıtı doğrulamasından geçer (`CheckProRegTx`/`CheckProUpRegTx` içinde `BLSDomain::PROTX_POP`; `CheckRegistrationBlsBinding` içinde `<blsPubKey(48B)><blsPoP(96B)> OP_2DROP` artı sahipler arası küresel tekillik denetimi `bad-txns-minerreg-dup-bls`), bu da cebirsel rogue-key saldırılarını etkisiz kılar [8]. Dokuz operasyonel `BLSDomain` şifre takımı IETF hash-to-curve üreteçlerine $H_{\mathbb{G}_2}(\cdot; \text{DST}_k)$ ayrık rol tanımlayıcıları ekleyerek bağlamlar arası eşleştirme denklemlerini koşulsuz ayırır. $\blacksquare$

**Teorem 5 (VRF Tohum Öğütülemezliği, Anahtar Olgunluğu ve Başlık Şekillendirilemezliği).** *Kötü niyetli bir Koordinatör $\text{Seed}_H$'yi manipüle edemez, kısa dönemli seçimleri yanlı kılmak için anahtarları anında döndüremez veya LLMQ imzacı alt kümelerini değiştirerek blok özetini başkalaştıramaz.*

*İspat Taslağı.* `KTDIP3` (boş `ecdsaSig`) ve V4 sabitlenmiş anahtarlar (`MakeActiveChainPinPredicate`) altında her `(Koordinatör, Seed_{H-2})` çifti `blst` içinde matematiksel olarak tekil ve deterministik `blsSig` üretir; `ComputeNextAdamSeed` üzerinde öğütme serbestlik derecesi yoktur. Ayrıca `nProUpRegCooldownBlocks = 100` rotasyon sıklığını kısıtlarken `ADAM_VRF_KEY_MATURITY = 100` blok kuralı yeni/döndürülmüş anahtarların `50` dakika (`100 * 30sn`) boyunca `maturedCandidates`/`maturedKeys` önceliğine girmesini önler. Son olarak `vQuorumSig` alanının `CBlockHeader::GetHash()` dışına çıkarılması (`nLlmqWitnessIsolationHeight = 1`), $\ge T_Q$ eşik imzacılarının tüm geçerli permütasyonları için blok özetini, `mapBlockIndex` kimliğini ve `Seed_H` değerini değişmez kılarken, blok `H` içindeki hash-taahhütlü `"KTLQ"` makbuzunun (`UPGRADE_LLMQ_RECEIPT`) diskte `block(H-1)` okumadan yalnızca `H-2` DIP3 durumu ve `H-1` başlık özetine karşı doğrulanması 1-blok gecikmeli imzacı ödemelerini `vQuorumSig` tanık dövülebilirliğine tamamen kapalı tutar. $\blacksquare$

**Teorem 6 (Hibrit PoW/PoS'ta Ebeveyn Başına Tek-Blok Karşılıklı Dışlama).** *Bir Koordinatör anahtarı $C^*$'ı tutan hiçbir dürüst veya koordineli düğüm aynı `(parentHash, C*)` üzerinde çakışan geçerli PoW ve PoS blokları imzalamaz ve hiçbir tek-imzalı PoS bloğu kanonik zincire giremez.*

*İspat Taslağı.* Hem `ThreadBitcoinMiner` / `TryAssembleCoordinatorBlockAsync` hem de yerel/uzak `POSCOORDREQ` işleyicileri (`src/miner.cpp`), `vAdamVRFProof` / `vAdamCoordinatorSig` üretmeden önce atomik olarak `ActiveProposalGuard` (`AcquireCoordinatorProposalSlot(parentHash, coordinatorKey)`) kilidini alır. Eşler genelinde `CheckBlock`, `IsProofOfStake()` üzerinde **hem** `vAdamCoordinatorSig` **hem de** `vchBlockSig` varlığını ve kriptografik geçerliliğini zorunlu kılar; PoW bloklarında `IsCoinStake()` kullanımını (`bad-cs-in-pow`) ve $H \ge 200$ için `nVersion < 12` kullanımını (`bad-version`) reddeder. $\blacksquare$

**Teorem 7 (Kazılmamış Quorum Kilitleri Altında Livelock Yokluğu ve Çifte-Sertifika Dışlaması).** *Sertifikalı bir aday blok $B_1$ kazılmaz/yayılmazsa (`!mapBlockIndex.count(H(B_1))`) bekleme-serbest ilerleyiş `QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90sn` içinde yeniden başlar; buna karşın $B_1$ `mapBlockIndex` içinde görünür olduğu sürece aynı yükseklikteki çakışan iki blok $(B_1, B_2)$ aynı anda geçerli eşik sertifikası alamaz.*

*İspat Taslağı.* Dürüst olmayan koordinatör $C_1^*$'in $s_1$ slotunda $B_1$ için $\ge T_Q$ pay toplayıp bloğu yayımlamadan düşürdüğünü varsayalım. Dürüst LLMQ düğümleri `25sn` `EQUIVOCATION_GUARD`, `15sn` oturma süresi ve `minCandAge < 90sn` (`fAllowShareOnlyLock = true`) boyunca $B_2$ için pay vermeyi durdurur. $B_1$ `mapBlockIndex`'e girmeden `90sn` dolduğunda `IsAnyProposalLocked`, `fAllowShareOnlyLock = false` ayarlayarak yüksek $s_2 > s_1$ slotunu temiz biçimde açar ve yedek PoBLS Koordinatörü $C_2^*$ $B_2$'yi sertifikalar. Tersine, $B_1$ dürüst quorum üyelerine **yayıldıysa** (`mapBlockIndex.count(H(B_1)) > 0`), `IsAnyProposalLocked` **kalıcı** olarak `true` döndürür ve `>= \lceil 2N_Q/3 \rceil` dürüst düğümün $B_2$'yi ortak imzalamasını engeller (quorum kesişimi $\ge 2\lceil 2N_Q/3 \rceil - N_Q \ge \lfloor N_Q/3 \rfloor + 1 > f$ olduğundan kilidi tutan en az $1$ dürüst üye mevcuttur). $\blacksquare$

**Teorem 8 (Doğrulayıcı ve Kurul İmzacısı Sansürü İçin Sıfır Finansal Teşvik).** *Option A Model D (`H >= 200`) ve `UPGRADE_LLMQ_RECEIPT` altında zamanında sunulan geçerli çözüm $s_i$ veya geçerli `H-1` kurul imza payının dışlanması Koordinatör, Pasif MN ve kalan doğrulayıcılar/kurul üyeleri için $\Delta \Pi \le 0$ getiri farkı doğurur.*

*İspat Taslağı.* Dışlanan her komite koltuğu (`%4,00`) veya dışlanan `"KTLQ"` kurul koltuğu (`%10 / N_Q` ve `< N_Q` iken bölme artığı) sabit payını eşit olarak Protokol Yakımı (`%50`) ve Geliştirici Hazinesine (`%50`) bırakır; ne Koordinatörün `%20`'sini (`%3` PoS), ne Pasif MN'nin `%10`'unu ne de başka bir üyenin payını artırır. Yerelde `5sn` boyunca önbellekteki (`mapAdamSolutionFirstSeen`) veya $t \ge 60\text{sn}$ çözümlerini dışlayan teklifler R35-1 `qblockprop` LLMQ vetosunu, `>= 5sn` görülen `H-1` imza payını (`mapQuorumSigFirstSeen`, $< 90\text{sn}$ boşluk) dışlayan teklifler ise `"KTLQ"` ihmal vetosunu tetikleyerek Koordinatörün zaman aşımına uğramasına ve `%20`/`%3` payını kaybetmesine neden olur. $\blacksquare$

**Teorem 9 (Nothing-at-Stake ve Ön-Hesaplama Direnci).** *$k$ uzunluğunda düşmanca bir çatal inşa etmek, $k \cdot T$ adet geçerli çok-algoritmalı çözüm artı `15`-bit `HashX11KVS` kayıt maliyeti (`"POWLKv4"`/`"SYBILV4"` içinde `Hash(challenge || blsPubKey)` bağlaması) gerektirir; $\text{Seed}_H$ öncesinde PoBLS uzaklığı öğütmek ise $\le \text{negl}(\lambda)$ olasılık dışında başarısız olur.*

*İspat Taslağı.* `CheckFormsOfWork` işlevinin `block.IsProofOfStake()` durumunda bile $\ge T$ doğrulanmış `vAdamSolutions` zorunlu kılması (maliyetsiz PoS çatal simülasyonunu engeller [5]), `HashX11KVS` öngörüntü bağlaması ve $(H-1)$ kabulüne kadar $\text{Seed}_H$'nin öngörülemez olması (Teorem 5) sonucudur. $\blacksquare$

**Teorem 10 (Koşullu Sınırlı-Zamanlı Canlılık).** *$\text{GST}$ sonrası $\Delta < 15\text{sn}$ yayılım sınırı altında, en fazla $7$ komite koltuğu ihmal/çökme hatası yaşasa ve en az $\lceil 2N_Q/3 \rceil$ LLMQ masternode'u çevrimiçi ve dürüst kalsa dahi, sertifikalı bir blok sınırlı $t_{\max}$ süresi içinde kesinleşir.*

*İspat Taslağı.* $t = 45\text{sn}$'de PoBLS önericileri her `30sn`'de olgunlaşmış doğrulayıcılar arasında döndürür; $t = 60\text{sn}$'de sessiz koltuklar aynı-hat yedeklere devredilir; $t = 120\text{sn}$'de eşik gevşetmesi $60\text{sn}$ adımlarla $T_{\min} = 8 \le 15 - 7$ tabanına iner. Kazılmamış kilitler `90sn` sonra çözülür (Teorem 7) ve dürüst $\lceil 2N_Q/3 \rceil$ quorum $\Delta < 15\text{sn}$ içinde oturup `vQuorumSig` birleştirerek sonlu sürede blok ilerleyişini sağlar. $\blacksquare$

### 8.3. Bütünleşik Tehdit-Karşı Önlem Matrisi (Tablo 4)

| Saldırı Vektörü | Hedeflenen Yüzey | Zorunlu Karşı Önlem (`v2.1.1.0` / `71003`) | Biçimsel Garanti |
| :--- | :--- | :--- | :--- |
| **Sybil Komite Ele Geçirme** | Ucuz `0 KRISTA` madenci kayıtları | Çift-Hat `8+2+3+2`, $T_{\min}=8 > 7$, `15`-bit `HashX11KVS`, `10`-blok pencere, `240` tavan | *Teorem 3* |
| **Rogue-Key / Çapraz Tekrar** | Doğrusal BLS birleştirme & çok-rollü iletiler | Zorunlu `PROTX_POP` / `OP_2DROP` PoP + `10` ayrık BLS12-381 DST + katı DER | *Teorem 4* |
| **VRF Öğütme & Hızlı Rotasyon** | Değiştirilebilir VRF nonce veya anahtar değişimi | Tekil `blst` VRF, `100`-blok VRF olgunluğu, `100`-blok `ProUpReg` bekleme, çatal-duyarlı pin | *Teorem 5* |
| **Özet Sonrası Şekillendirme** | `vQuorumSig` alanını özetleme / disk tanığı okuma | Tanık İzolasyonu (`nLlmqWitnessIsolationHeight = 1`), kompakt `0x02`/`0x03`, `"KTLQ"` makbuz (`H-2` DIP3) | *Teorem 5* |
| **Kazılmamış Quorum Kilidi** | Sertifikalı bloğu yayımlamayan kötü koordinatör | `AllowQuorumSignature` `25sn` koruma + `15sn` oturma + **`90sn` kilit zaman aşımı** | *Teorem 7* |
| **Doğrulayıcı / İmzacı Sansürü & Beleşçilik** | Eş PoW kanıtlarını veya LLMQ paylarını dışlama | Sabit `%4,00`/koltuk & imzacı-odaklı `"KTLQ"` `%10/N` (`%50/%50` yakım/hazine), `5sn` R35-1/`KTLQ` vetoları | *Teorem 8* |
| **Çift-Dal PoW+PoS Çifte İmza** | Aynı ebeveynde hem PoW hem PoS üretimi | `ActiveProposalGuard`, zorunlu `vAdamCoordinatorSig` + `vchBlockSig`, `bad-cs-in-pow` | *Teorem 6 & 9* |
| **Lider DoS / Komite Çökmesi** | Hedeflenebilir lider veya sessiz üyeler | PoBLS XOR yedeği (`45sn+`), aynı-hat devir (`60sn+`), `8`'e gevşetme (`120sn+`) | *Teorem 2 & 10* |

---

## 9. Karşılaştırmalı Konumlandırma, Eşzamanlılık Sınırları ve Sonuç

### 9.1. Protokol Karşılaştırma Matrisi (Tablo 5)

| Özellik | Dash (`DIP3 + ChainLocks`) [3] | Algorand (`BA*`) [2] | Ouroboros Praos [9] | HotStuff [10] | KristaTech (`v2.1.1.0`) |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **Yürütme Zemini** | PoW Madencilik + MN LLMQ | Saf PoS Kurası | Saf PoS Epok VRF | İzinli/Staked BFT | Hibrit PoW+PoS + 15-Koltuklu Kooperatif Emek |
| **Önerici Gizliliği / Yedek** | Açık PoW yarışı (ilk özet kazanır) | Kriptografik kura | Özel epok VRF | Deterministik görünüm lideri | VRF Birincil + Önbelleksiz PoBLS XOR Slot Devri |
| **Açık Giriş Madencilik Garantisi** | Havuz merkezli PoW | Yalnız hisse tabanlı | Yalnız hisse tabanlı | İzinli/Teminatlı | Adanmış `2` Ücretsiz + `3` `10`-KRISTA Koltuk (`%20`) |
| **Başlık-Tanık İzolasyonu** | Ayrı `clsig` iletisi | Sertifika blok içinde | VRF kanıtı başlıkta | Quorum Cert blokta | `vQuorumSig` `GetHash()` dışındadır; `txPayee`'de 1-blok gecikmeli `"KTLQ"` |
| **Sansür Cezası & Paylaşım** | `%47,5` MN / `%47,5` Madenci | Yalnız lider ücreti | Epok hisse ödülü | Uygulama tanımlı | Eşit `%4,00` $\times 15$ & `"KTLQ"` `%10/N` (`%50/%50` Yakım/Hazine) |

### 9.2. Eşzamanlılık Sınırları ve Mühendislik Notları

Kısmi eşzamanlılık altında `v2.1.1.0`, $\text{GST}$ sonrası eşler-arası dedikodu yayılımının $\Delta < 15\text{sn}$ (`QUORUM_MIN_SLOT_SETTLE_SECS`) içinde tamamlandığını varsayar ve bunu `3.000 ms` ADAM ile `1.000 ms` LLMQ müsamaha pencereleri, `5sn` PoBLS slot-sınır toleransı ve `"KTLQ"` taahhüdü öncesinde gecikmiş `QUORUMSIGSHARE` kabulü + `BuildBestPrevBlockQuorumSignature` ayrık `0x02` BLS birleştirmesiyle (`KTLQ` ihmal vetosunda `>= 90sn` boşluk muafiyeti dahil) pekiştirir. Aşırı asenkron bölünmeler $\Delta$'yı geçici olarak ihlal ettiğinde blok ilerleyişi `T_min = 8` ve BFT süper-çoğunluk kilitleri altında güvenle duraklar; bağlantı iyileştiğinde ise `CBlockIndexWorkComparator` eşit-iş uçlarını saniye-altında yakınsatır. Başlık-odaklı doğrulama (`ContextualCheckBlockHeader`), başlık-önce senkronizasyon veya reorg sırasında sahte DoS yasaklarını önlemek amacıyla UTXO görünümü bağlanmadan önce `nActiveMasternodes` için bilinçli olarak `0` geçirir ve kesin `GetActiveMasternodePoolCount` denetimini tam `CCoinsViewCache` ile `CheckFormsOfWork` aşamasına bırakır. Ayrıca `v2.1.1.0` içinde daha önce emekliye ayrılan mekanizmalar (merkezi Spork'lar, gönüllü PoB `6x`/PoM `1.25x` çarpanları, eski MN kalp atışları, spekülatif `mapFutureBlocks` kuyrukları ve eski SegWit'siz Taproot yolu) tamamen temizlendiği için konsensüs doğrulaması miras yüzey borcu olmaksızın bu biçimsel modelle birebir örtüşür.

### 9.3. Sonuç

**ADAM** Çift Hatlı kota izolasyonu ($T = T_{\min} = 8 > 7$ masternode dışı koltuk), **10-etki alanlı BLS12-381 anahtar sabitlemesi**, durumsuz **4.080-permütasyonlu** eş-asal özetleme zincirleri, ultrametrik **PoBLS** önerici devri, `90sn` kazılmamış kilit kurtarmalı tanık-izole O(1) kompakt **BFT LLMQ** (`0x02`/`0x03`) + hash-taahhütlü `"KTLQ"` 1-blok gecikmeli imzacı-odaklı makbuzları (`UPGRADE_LLMQ_RECEIPT`), BIP-141/144 SegWit tanık ayrımı ve **Model D** eşit-emek teşvikleri aracılığıyla KristaTech (`v2.1.1.0`, `PROTOCOL_VERSION = 71003`); çökme, ihmal, Sybil, beleşçilik ve öğütme tehditleri altında açık merkezsiz madencilik erişimi ile Bizans kesinliği arasında matematiksel olarak doğrulanabilir bir denge kurmaktadır.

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

[14] KristaTech Core Developers, "KRISTA Improvement Proposals (`KTIP-0002`, `0003`, `0004`, `0005`, `0006`, `0009`, `0010`, `0014`)," `/doc/ktips/`, 2026.

[15] KristaTech Core Developers, "KristaTech (`v2.1.1.0`, `PROTOCOL_VERSION = 71003`) Consensus & Quorum Implementation (`src/adam.cpp`, `src/llmq.cpp`, `src/crypto/bls.cpp`, `src/evo/deterministicmns.cpp`, `src/masternode-payments.cpp`, `src/miner.cpp`, `src/net_processing.cpp`)," 2026.

[16] KristaTech Core Developers, "KristaTech (`v2.1.1.0`) Formal System Whitepaper," `/doc/Whitepaper_Academic_TR.md`, 2026.
