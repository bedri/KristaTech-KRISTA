# KristaTech (KRISTA): Quorum-Dirençli Kooperatif Konsensüs, Ultrametrik BLS Önerici Seçimi ve Bildirimsel Taproot Akıllı Sözleşmelerinin Biçimsel Spesifikasyonu

**Protokol Temeli:** `v2.1.0.0` (`PROTOCOL_VERSION = 71002`, `UPGRADE_SEGWIT = 1`)  
**Belge Türü:** Bağımsız Akademik Teknik Rapor / Makale (`doc/Whitepaper_Academic_TR.md`)  
**Anahtar Kelimeler:** Bizans Hata Toleransı (BFT), Kooperatif Hibrit Konsensüs, Doğrulanabilir Rastgele Fonksiyonlar (VRF), BLS12-381 Eşik İmzalar, Ultrametrik Lider Seçimi, Yerel SegWit (BIP-141), Turing-Bütünlüksüz Akıllı Sözleşmeler, Taproot (BIP341), Deflasyonist Kriptoekonomi.

---

## Özet

Açık blokzincir protokolleri; merkezsizlik, uyarlanabilir Hizmet Engelleme (DoS) ve lider hedefleme saldırılarına direnç, kısmi eşzamanlılık altında canlılık (liveness) ve genel amaçlı akıllı sözleşme sanal makinelerinin doğrulama karmaşıklığı arasında süregelen bir gerilimle karşı karşıyadır. Bu çalışmada, deterministik komite ve koordinatör seçimini öngörülemez önerici devrinden, değiştirilemez (non-malleable) quorum kesinliğinden, BIP-141/144 işlem tanık ayrımından ve bildirimsel sözleşme yürütmesinden yapısal olarak ayıran UTXO tabanlı hibrit Emek Kanıtı / Hisse Kanıtı (PoW/PoS) blokzinciri **KristaTech (KRISTA)** (`v2.1.0.0`, `PROTOCOL_VERSION = 71002`) protokolünün biçimsel mimari ve güvenlik spesifikasyonu sunulmaktadır.

Komite katmanında **ADAM (A Decentralized Approach Model)**; Doğrulanabilir Rastgele Fonksiyon (VRF) yuvarlanan tohumlarını (rolling seeds), deterministik **KTDIP3** masternode kayıt durumunu ve BLS12-381 kimlik sabitlemesini $N = 15$ koltuklu **Çift Hatlı Kota Seçimi (Dual-Track Quota Election)** ile birleştirir (`8` teminatlı masternode, `2` Coin-Lock doğrulayıcı, `3` Teminatlı PoW-Lock madenci ve `2` Zero-Coin açık girişli madenci). Kritik bir yapısal özellik olarak, hem olağan konsensüs eşiği ($T = 8$) hem de gevşetilmiş acil durum eşiği tabanı ($T_{\min} = 8$), masternode dışı maksimum koltuk sayısını ($7$) kesin biçimde aşar; bu durum açık madencilik girişlerinin tek başına konsensüsü kilitleyemeyeceğini veya ele geçiremeyeceğini inşa gereği kanıtlar. Önerici katmanında **Proof of BLS (PoBLS)**, $(\{0,1\}^{256}, \oplus)$ uzayında XOR uzaklığı $D_i = |T_i \oplus T_{\text{target}}|$ üzerinden bir ultrametrik çekiliş tanımlar ve $\mathbb{Z}_{2^{256}}$ halkası üzerinde tek asal çarpanlı (coprime) çarpanlarla ağırlıklandırılmış $P(17,3) = 4.080$ adet üç algoritmalı durumsuz (stateless) özetleme zinciri ile eşleştirilir. Blok kesinliği, tanık verisi (`vQuorumSig`) `CBlockHeader::GetHash()` fonksiyonundan kriptografik olarak izole edilmiş ve `BuildDeterministicQuorum` ile kurularak `FORMAT_COMPACT_AGG_BLS = 0x02` flat 99 baytlık O(1) kompakt birleşik BLS12-381 sertifikasıyla (veya P2PK yedeğinde `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03`, etkileşimli VSS/DKG olmaksızın $\lfloor 2N_Q/3 \rfloor + 1$ BFT üst çoğunluğuyla) mühürlenen dinamik **Uzun Ömürlü Masternode Quorumları (LLMQ)** ($N_Q \in \{5, 9, 11, 15\}$) tarafından onaylanır; bu izolasyon özetleme sonrası imza şekillendirilebilirliği (malleability) kaynaklı ağ bölünmelerini önler. Yürütme güvenliği ise katı derinlik ($32$) ve AST adım ($2.048$) sınırları altında doğrudan **Yerel SegWit Taproot** (`OP_1 <32B>`, BIP-141/144/340/341/342 tanık ayrımı ve Bech32m çıktı katmanı; tanıklar boş `scriptSig` ile `scriptWitness` içinde taşınır ve BIP-342 `OP_CHECKSIGADD` çoklu imza desteklenir) betik-yolu taahhütlerine derlenen **durumsuz bir UTXO harcama politikası dili** olan döngüsüz JSON-to-`CScript` bildirimsel dili **MESCAL** ile sağlanır. Son olarak KRISTA, 2. bloktan itibaren başlayan ($17.0\text{ KRISTA}$) ve her çeyrekte $\%2,15$ azalan geometrik emisyon eğrisiyle asimptotik **$210\text{M}$ sert arz tavanı** ($S_{\max} \approx 204,95\text{M}$) ile **Option A Model D** teşvik düzenini uygular; böylece tüm $15$ çözülmüş koltuk arasında sıfır bölme kalansız eşit-emek eşit-ödül dağılımı (koltuk başına $\%4,00$) ve talep edilmeyen paylar için otomatik deflasyonist protokol yakımı sağlar.

---

## 1. Giriş

Nakamoto konsensüsü [1], açık ve izinsiz ağların hesaplama çoğunluğu varsayımları altında yalnızca eklenebilir (append-only) bir dağıtık defteri sürdürebileceğini göstermiştir. Bununla birlikte, Emek Kanıtı (PoW), Hisse Kanıtı (PoS) ve masternode destekli mimarilerde on yılı aşkın saha deneyimi [2, 3, 4], dört yapısal zafiyeti sürekli biçimde ortaya koymuştur:

1. **Ekonomik Yoğunlaşma ve Tek-Kaynak Tekeli:** Saf PoW sistemleri donanım ve enerji oligopolilerine yönelirken, saf PoS tasarımları dışsal bir fiziksel emek tabanı olmaksızın servet birikimine ("nothing-at-stake" ve maliyetsiz zincir simülasyonu) açıktır [5].
2. **Öngörülebilir Önerici Hedeflenebilirliği:** Gelecek blok önericisinin önceden bilinir veya öngörülebilir olduğu protokollerde uyarlanabilir bir saldırgan, slot öncesinde liderleri seçici biçimde DoS saldırısı, rüşvet veya izolasyonla hedef alarak canlılığı bozabilir ve sansür uygulayabilir.
3. **Entropi Öğütme (Grinding) ve Başlık Şekillendirilebilirliği:** Konsensüs tanıkları blok özeti türetimine katıldığında veya anahtar rotasyonları olgunlaşma gecikmesi olmadan anında yürürlüğe girdiğinde, blok üreticileri gelecekteki komite seçimlerini yanlı hale getirmek için anahtar, nonce veya quorum imza kombinasyonlarını öğütebilir.
4. **Sanal Makine Yürütme Riskleri:** Turing-bütünlüklü akıllı sözleşme çalışma zamanları; UTXO değer transferiyle doğrudan ilgisiz olan sınırsız durum patlaması, yeniden giriş (re-entrancy) vektörleri ve deterministik olmayan gas piyasaları üretir [6].

### Katkılar

Bu çalışma birleşik **KristaTech (`v2.1.0.0`)** protokol yığınını biçimselleştirerek beş somut katkı sunar:

- **K1 (Sınırlı-Sybil Çift Hatlı Kooperatif Konsensüs):** ADAM (`v2.1.0.0`) spesifikasyonunu tanımlayarak, $N = 15$ komite koltuğunun Hat 1A (8 Masternode), Hat 1B (2 Coin-Lock) ve Hat 2 (3 Teminatlı PoW-Lock + 2 Ücretsiz Giriş) olarak bölümlenmesinin ve $T = T_{\min} = 8 > 7$ eşik sınırının masternode dışı işbirlikçi Sybil saldırılarına karşı koşulsuz güvenlik sağlarken izinsiz madencilik erişimini koruduğunu ve dürüst doğrulayıcıları sansürlemeye yönelik finansal teşviki sıfırladığını ispatlıyoruz (*Teorem 3 ve Teorem 6*).
- **K2 (Ultrametrik PoBLS Rotasyonu & Şekillendirilemez BLS12-381 Quorum Kesinliği):** $(\{0,1\}^{256}, \oplus)$ üzerinde PoBLS bilet uzaklık sıralamasını (*Teorem 1*), $\mathbb{Z}_{2^{256}}$ üzerinde birebir (biyektif) tek çarpanlı $P(17,3) = 4.080$ durumsuz bulmaca zinciriyle birleştiriyor (*Teorem 2*) ve etki alanı ayrıştırılmış BLS12-381 imzaları ile eşzamanlı imza (equivocation) korumalarına sahip tanık-izole dinamik BFT LLMQ yapısını ($N_Q \in \{5, 9, 11, 15\}$, eşik $\lfloor 2N_Q/3 \rfloor + 1$) biçimselleştiriyoruz (*Teorem 4 ve Teorem 5*).
- **K3 (Canlılığı Koruyan Kademeli Dayanıklılık):** Boş-vektör yer tutucuları, P2P müsamaha pencerelerini (`3.000 ms` ADAM, `1.000 ms` LLMQ), deterministik aynı-hat yedek devrini ($t \ge 60\text{sn}$) ve sınırlı eşik gevşetmesini ($t \ge 120\text{sn}$, alt sınır $T_{\min} = 8$) birleştiren açık bir gerçek zamanlı kurtarma protokolü tanımlıyoruz (*Teorem 8*).
- **K4 (Bildirimsel Turing-Bütünlüksüz Taproot Sözleşmeleri):** **MESCAL** dilinin biçimsel BNF gramerini, derleme semantiğini, sonlanma sınırlarını ($E_{\max} = O(k)$, maksimum AST adımı $2.048$, maksimum derinlik $32$) ve zorunlu katı BIP341 Taproot betik-yolu entegrasyonunu kanıtlıyoruz (*Teorem 9*).
- **K5 (Asimptotik Olarak Sınırlı Model D Kriptoekonomisi):** $210\text{M}$ sert arz tavanı altında $S_{\max} \approx 204.948.837\text{ KRISTA}$ değerine kapalı-form geometrik yakınsamayı (*Teorem 10*) kanıtlıyor ve **Option A Model D** simetrik ödemelerinin, canlı kilit koruyucu Kanıtlı Kilit (`PoL`) mekanizmasının ve talep edilmeyen pay yakımlarının teşvik uyumluluğunu inceliyoruz.

### Çalışmanın Yapısı

Bölüm 2; sistem, kriptografik ve tehdit modellerini yetkili `v2.0.0.1` parametreleriyle birlikte tanımlar. Bölüm 3; ADAM, PoBLS, özetleme zinciri, MPA ve dayanıklılık mekanizmalarını ayrıntılandırır. Bölüm 4 güvenlik ve canlılık teoremlerini kurar. Bölüm 5 MESCAL dilini biçimselleştirir. Bölüm 6 kriptoekonomik ispatları ve ödül dengesini sunar. Bölüm 7 ve 8, KRISTA'yı literatürle karşılaştırır ve eşzamanlılık varsayımları ile gelecek biçimsel doğrulama yönelimlerini değerlendirir. Bölüm 9 sonuçları özetler.

---

## 2. Sistem Modeli, Kriptografik İlkel Yapılar ve Tehdit Modeli

### 2.1. Ağ ve Zamanlama Modeli

Düğümler, **kısmi eşzamanlılığa (partial synchrony)** [7] tabi asenkron bir eşler-arası (P2P) ağ üzerinde haberleşir: bilinmeyen bir Küresel Kararlılık Zamanı'ndan ($\text{GST}$) sonra dürüst düğümler arasında gönderilen tüm iletiler sınırlı bir $\Delta$ gecikmesi içinde ulaşır. Dürüst düğümlerdeki yerel saatler, konsensüs blok zaman damgalarına (`nTargetSpacing = 30sn`) kıyasla dar ve sınırlı bir sapma içinde senkronize kalır.

Blok zamanının ilerleyişi zaman tabanlı koordinasyon yedeklerini ($45\text{sn}$ PoBLS rotasyonu, $60\text{sn}$ yedek devri, $120\text{sn}$ eşik gevşetmesi) tetiklediğinden, her düğüm dürüst teslimatları değerlendirirken `3.000 ms` ADAM çözüm müsamaha penceresi ve `1.000 ms` LLMQ imza müsamaha penceresi uygular.

### 2.2. Katılımcı Sınıfları ve Ekonomik Katmanlar

Ağ, aktif konsensüs aktörlerini UTXO bağlantılı dört deterministik katmana ayırır (artı PoS paydaşları):

1. **Aktif Masternode'lar (KTDIP3):** Tam `4.200 KRISTA` harcanmamış teminat kilitleyen tam düğümlerdir (`UPGRADE_DIP3` Yükseklik `1` itibarıyla aktiftir); soğuk sahip anahtarını (`pubKeyOwner`) ve ödeme betiğini sıcak operatör BLS12-381 anahtarından (`blsPubKeyOperator`) ayırır ve `evodb` içinde `ProRegTx`, `ProUpServTx`, `ProUpRegTx` ve `ProUpRevTx` özel işlemleriyle deterministik olarak izlenir.
2. **Coin-Lock Doğrulayıcıları (`Hat 1B`):** `OP_CHECKLOCKTIMEVERIFY` aracılığıyla `250 KRISTA` kilitleyen madencilerdir (`MINER_REGISTRATION_LOCK_AMOUNT`); `ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100`, blok başına en fazla `1` Coin-Lock kayıt işlemi ve V4 BLS12-381 `OP_2DROP` bağlamasına tabidir.
3. **Teminatlı PoW-Lock Madencileri (`Hat 2`, Teminatlı):** Son $100$ blok içindeki geçerli bir meydan okumaya karşı Mainnet 15-bit zorlukta `HashX11KVS` çözümü üreterek `10 KRISTA` kilitleyen madencilerdir (`POW_LOCK_REGISTRATION_AMOUNT`); `ADAM_POW_LOCK_MIN_INPUT_DEPTH = 100` ve V4 BLS12-381 bağlaması gerektirir.
4. **Açık Girişli Zero-Coin PoW Madencileri (`Hat 2`, Ücretsiz Giriş):** Mainnet'te `"SYBILV4"` altında eşitlik zorluğunda ($15$ önde gelen sıfır biti) `HashX11KVS` çözen teminatsız (`0 KRISTA` çıktı değerli) madencilerdir; $10$-blok meydan okuma penceresi (`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V2`), $240$-blok kiralama ömrü (`ADAM_ZEROCOIN_POW_REG_PERIOD_V2`) ve `240` tekil anahtar havuz tavanı (`MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS`) ile sınırlandırılmıştır. Herhangi bir teminatlı doğrulayıcı mevcut olduğunda Zero-Coin madencileri **$0$ Koordinatör VRF ağırlığına** sahiptir.
5. **PoS Paydaşları (Staker'lar):** Temel Hisse Kanıtı (`1.0x`) veya canlı kendi kendini yenileyen Kilit Kanıtı (`PoL`, `3.0x`'e kadar) altında olgunlaşmış UTXO'ları (Mainnet'te `nStakeMinDepthV2 = 600` onay, Testnet'te `30`) stake eden coin sahipleridir.

### 2.3. Kriptografik İlkel Yapılar ve Varsayımlar

Özet fonksiyonları için Rastgele Kâhin Modeli (ROM) altında standart hesaplama zorluğu varsayımları benimsenir:
- **Özet İlkel Yapıları:** $\text{SHA256D}(\cdot)$, $\text{HASH160}(\cdot)$, `HashX11KVS` (7 seviyeli özyinelemeli çoklu-hash PoW kayıt bulmacası) ve `kUniformAlgos` içindeki 17 tek geçişli bulmaca fonksiyonu çarpışma-dirençli ve öngörüntü-dirençli rastgele kâhinler olarak modellenir.
- **Eliptik Eğri ve Eşleştirme (Pairing) Kriptografisi:** İşlem kimlik doğrulaması `secp256k1` ECDSA (katı kanonik düşük-S DER doğrulaması) ve Taproot anahtar-yolu harcamaları için BIP340/BIP341 Schnorr imzalarını kullanır. Konsensüs VRF kanıtları, PoBLS biletleri ve LLMQ eşik birleştirmesi; $\mathbb{G}_1 \times \mathbb{G}_2 \rightarrow \mathbb{G}_T$ eşleştirmesi üzerinde co-CDH zorluğu ve rol başına katı Etki Alanı Ayrım Etiketleri (DST) artı zorunlu **Sahiplik Kanıtı (PoP)** (`BLSDomain::PROTX_POP` ve `OP_2DROP` madenci PoP) ile rogue-key direnci varsayımı altında BLS12-381 (`supranational/blst`) kullanır [8].

### 2.4. Düşman Modeli (Adversary Model)

Aşağıdaki yeteneklere sahip hesaplamalı olarak sınırlı bir Olasılıksal Polinom Zamanlı (PPT) Bizans düşmanı $\mathcal{A}$ ele alınmaktadır:
- İstenen sayıda Sybil ECDSA ve BLS anahtar çifti üretmek (`Zero-Coin PoW` havuz sınırları ve hash bütçeleri dahilinde);
- Hat 1B ve Hat 2 koltuklarının keyfi bir koalisyonunu (en fazla tüm $7$ masternode dışı komite koltuğunu) ve aktif LLMQ masternode'larının en fazla $f \le \lfloor (N_Q - 1)/3 \rfloor$ azınlık kesimini kontrol etmek;
- İşlem/başlık öğütme, tanık imzası ikamesi, aynı öneri slotunda çift imza (equivocation), eş çözümlerinin sansürlenmesi veya $\text{GST}$ öncesinde ağ iletilerinin seçici düşürülmesi girişimlerinde bulunmak.

$\mathcal{A}$'nın aynı anda aktif LLMQ masternode'larının $\ge \lceil 2N_Q/3 \rceil$ çoğunluğunu kontrol **etmediği** ve $\lambda = 128$ güvenlik parametresinde (`secp256k1`/`BLS12-381`) ihmal edilebilir $\text{negl}(\lambda)$ olasılığı dışında temel kriptografik ilkelleri kıramadığı varsayılır.

### 2.5. Yetkili Parametre Özeti (`v2.1.0.0` / `71002`)

| Parametre | Sembol / Tanımlayıcı | Mainnet Değeri | Testnet / Notlar |
| :--- | :--- | :--- | :--- |
| Protokol Sürümü | `PROTOCOL_VERSION` | `71002` | `MIN_PEER_PROTO_VERSION = 71002`, `UPGRADE_SEGWIT = 1` |
| Blok-1 Sertleştirme & Adalet | `UPGRADE_HARDENING_V1..V4`, `DIP3`, `FAIRNESS` | Yükseklik `1` | Zorunlu V4 BLS bağlama, BIP341, Eşit Ödeme |
| Birleşik Hibrit Aktivasyon | `UPGRADE_ADAM`, `POMBL`, `MODELD`, `POS` | Yükseklik `200` | V12 3-perm bloklar, PoS + Model D `200`+ |
| Blok Aralığı & Olgunluk | `nTargetSpacing`, `nStakeMinDepthV2` | `30 sn`, `600 blok` | Testnet `nStakeMinDepthV2 = 30 blok` |
| Maks. Arz & Başlangıç Ödülü | `nMaxMoneyOut`, $R_0$ | `210.000.000 KRISTA`, `17 KRISTA` | Blok `0–1` `0 KRISTA` üretir (ön-kazı yok) |
| Çeyreklik Azalım | $d$, $B_{\text{blocks}}$ | `259.200 blokta %2,15` (~90 gün) | Asimptot $204.948.837$ KRISTA |
| Masternode Teminatı | `4.200 KRISTA` | Blok `1` itibarıyla sabit | Soğuk `pubKeyOwner` / Sıcak `blsPubKeyOperator` |
| Model D Komite Kotaları | $N$, `(MN, CoinLock, PoWLock, Free)` | `15` (`8, 2, 3, 2`) | `ADAM_MODELD_MAX_CONSENSUS_THRESHOLD = 8` |
| Konsensüs Eşikleri | $T$, $T_{\min}$, $T_{\text{bootstrap}}$ | `8`, `8` (`> 7` MN-dışı), `5` | Aktif MN $\ge 8$ olduğunda derhal `8` zorlanır |
| Koordinatör VRF Ağırlıkları | `wMN : wCL : wFP : wZC` | `4200 : 250 : 10 : 0` | `ADAM_FAIR_COORD_V5` $\ge \%55$ MN tabanı |
| Anahtar Olgunluğu & Bekleme | `ADAM_VRF_KEY_MATURITY`, `nProUpRegCooldownBlocks` | `100`, `100` blok | `nPoseReviveCooldownBlocks = 120` blok |
| Dinamik LLMQ & BFT Eşiği | $N_Q \in \{5,9,11,15\}$, $T_Q = \lfloor 2N_Q/3 \rfloor + 1$ | `4/5, 7/9, 8/11, 11/15` | Equivocation koruma `25sn`, oturma `15sn` |
| Geliştirici Hazinesi | `strDeveloperFundAddress` (`%7,0` brüt) | `KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP` | Blok `2`+'dan aktif; yönetişim `200`+ |

---

## 3. Kooperatif Çift Katmanlı Konsensüs Mimarisi

KristaTech, her $H$ yüksekliğinde blok doğrulamasını üç sıralı faza ayırır: **Komite ve Koordinatör Seçimi (ADAM)**, **Bulmaca Çözümü ve Önerici Sıralaması (PoBLS)** ve **LLMQ BFT Birleştirme & Blok Doğrulaması**.

```
[Blok H-1 Kesinleşti]
        |
        v
1. ADAM Seçim Katmanı:
   - VRF Tohumu: Seed_H = SHA256D(Seed_{H-1} || VRFProof_{H-1})
   - Anlık Görüntü: Aktif KTDIP3 Masternode'lar + Kayıtlı Madenciler (Hat 1B, Hat 2)
   - Çift Hatlı Kotalarla 15 Koltuklu Komite & 1 Birincil Koordinatör (VRF >= %55 MN tabanı)
        |
        v
2. Çözümleme & PoBLS Katmanı:
   - Seçilen doğrulayıcı Seed_H || PubKey_i || Nonce üzerinde 3-perm (17 algo, P(17,3)=4080) çözer
   - PoBLS Bileti T_i = SHA256D(blsPubKey_i || sigma_i || H), XOR uzaklığı D_i = |T_i XOR T_target|
   - t < 45sn: Birincil Coord | t >= 45sn: PoBLS yedek slotları | t >= 60sn: Aynı-hat devir
        |
        v
3. LLMQ Kesinleştirme & Doğrulama:
   - Aktif LLMQ (N_Q in {5,9,11,15}) BLSDomain::LLMQ_BLOCK ile blockHash imzalar
   - Eşik birleştirme >= floor(2N_Q/3) + 1 -> izole tanık vQuorumSig eklenir
   - Eşler >= T geçerli çözüm, VRF/Coord/Staker imzaları, vQuorumSig ve Model D ödemelerini doğrular
```

### 3.1. ADAM Deterministik Komite ve Koordinatör Seçimi

#### VRF Yuvarlanan Tohumlar ve Anahtar Olgunluğu
Blok-öğütme yoluyla entropi manipülasyonunu önlemek amacıyla, $H$ yüksekliğindeki seçim tohumu ardışık blok başlıkları boyunca zincirleme ilerler:

$$\text{Seed}_H = \text{SHA256D}\left(\text{Seed}_{H-1} \mathbin{\Vert} \text{VRFProof}_{H-1}\right)$$

Burada $\text{VRFProof}_{H-1}$, $(H-1)$ bloğunun Koordinatörü tarafından $\text{Seed}_{H-2}$ üzerinde `BLSDomain::ADAM_VRF` etki alanı etiketiyle hesaplanan deterministik BLS12-381 imzasıdır. `blst` üzerindeki BLS12-381 imzaları her `(sk, msg, DST)` üçlüsü için tekil (unique) olduğundan, bir Koordinatör $\text{Seed}_H$ değerini yanlı hale getirmek için alternatif kanıtlar üretemez. Anahtar rotasyonu öğütmesini önlemek üzere `UPGRADE_DIP3`, `ProUpRegTx` operatör anahtarı güncellemeleri arasında `consensus.nProUpRegCooldownBlocks = 100` blok bekleme zorunlu kılar; `SelectAdamNodes` ise Koordinatör VRF önceliğini yalnızca `keyAge >= ADAM_VRF_KEY_MATURITY` ($100$ blok) koşulunu sağlayan `maturedCandidates` kümesine tanır ve yalnızca olgunlaşmış aday yoksa yeni anahtarlara düşer.

#### Çift Hatlı Kota Seçimi ve Adil Koordinatör VRF'i
$H \ge 200$ yüksekliğinde `SelectAdamNodes`, aktif KTDIP3 masternode'larından (`evodb`, `UPGRADE_DIP3`) ve aktif kayıt UTXO'larından (`adamregcache_v3`) deterministik aday kümesini kurar; geçerli $33$-bayt sıkıştırılmış açık anahtarlar ve `UPGRADE_HARDENING_V4` zincir içi `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` bağlaması zorunludur.

```text
Algoritma 1: SelectAdamNodes & ElectDualTrackValidators (Model D, N = 15)
Girdi: Seed_H, Yükseklik H, Aktif MN'ler M, Coin-Lock CL, Teminatlı PoW FP, Ücretsiz Zero-Coin ZC
Çıktı: Sıralı Komite V[0..14], Koordinatör C*, Yedek Havuzlar

1. M U CL U FP U ZC içindeki her pk anahtarını R(pk) = SHA256D(Seed_H || pk) artan sırada diz.
2. Hat 1A'yı (q_MN = 8 koltuk) M içindeki en üst sıralı aktif MN'lerden doldur.
3. Hat 1B'yi (q_CL = 2 koltuk) CL içindeki en üst sıralı Coin-Lock madencilerinden doldur.
   Eğer |Hat 1B| < 2 ise boş koltukları önce kullanılmamış M -> sonra FP -> sonra ZC ile taşır.
4. IsAdamOpenEntryActive(H) geçerliyken Hat 2'yi (q_Open = 5 koltuk) doldur:
     - En fazla 3 koltuk Teminatlı PoW-Lock (FP)'a tahsis et;
     - En fazla 2 koltuk Ücretsiz Giriş Zero-Coin PoW (ZC)'ye tahsis et;
     - Kalan Hat 2 boşluklarını deterministik taşma sırasıyla doldur: M -> FP -> ZC.
   Toplam komite |V| < 15 kalırsa şu sırayla taşır: M -> Açık PoW (FP -> ZC) -> CL.
5. V U M içindeki keyAge >= 100 teminatlı doğrulayıcıları Cand olarak al (yoksa tüm teminatlılar).
   Orantılı VRF ağırlıklarını ata:
     w(pk) = 4200 (MN), 250 (CL), 10 (FP), 0 (|Cand| > 0 iken ZC).
6. Eğer 11 * sumNonMN > 9 * sumMN ise ADAM_FAIR_COORD_V5 tabanını uygula:
     P[C* in M] >= %55,0 olacak biçimde sumMN_eff = ceil(11 * sumNonMN / 9) ölçekle.
7. u = SHA256D(Seed_H || "COORD") mod W_total değerini hesapla ve kümülatif aralığa düşen C*'ı seç.
```

Cüzdan otomasyonu (`setgenerate` üzerinden `AutoRegisterMiner`) bu kota dengesini operasyonel olarak yansıtır: `Coin-Lock` otomatik kaydı yalnızca $H \ge 200$ (`IsModelDActive`) olduğunda ve cüzdanın kendi `Coin-Lock` koltuğunu yenilerken ya da Hat 2'de en az `3` aktif Teminatlı `PoW-Lock` doğrulayıcısı varken Hat 1B kapasitesi (`< 2`) boşsa devreye girer; diğer otomatik madencileri `PoW-Lock` veya `Ücretsiz Giriş` hattına yönlendirerek blok ödüllerinin `4.200 KRISTA` Masternode teminatı biriktirecek likiditede kalmasını sağlar.

---

### 3.2. PoBLS XOR-Metrik Önerici Sıralaması ve LLMQ BFT Sertifikasyonu

#### Ultrametrik Bilet Uzayı
Seçilen her doğrulayıcı $i$, kısmi çözümünün (`vAdamSolutions[i]`) içine `BLSDomain::ADAM_SOL` altında bulmaca özeti üzerine üretilmiş deterministik BLS imzası $\sigma_i$ gömer. `ComputePoBLSTicket` ve `ComputePoBLSTarget`, biletleri ve yükseklik hedefini $\{0,1\}^{256}$ uzayına eşler:

$$T_i = \text{SHA256D}(pk_{\text{bls},i} \mathbin{\Vert} \sigma_i \mathbin{\Vert} H), \qquad T_{\text{target}} = \text{SHA256D}(\text{Seed}_H \mathbin{\Vert} H), \qquad D_i = T_i \oplus T_{\text{target}}$$

`RankValidatorsByPoBLSDistance`, kanonik yedek sırayı hesaplarken konsensüs dışı yerel çözüm önbelleklerini yok sayar (V3 öncesi düğüm ayrışmasını giderir) ve geçerli olgunlaşmış kimlik anahtarına sahip doğrulayıcıları (`keyAge >= ADAM_VRF_KEY_MATURITY` öncelikli) $D_i$ değerine göre kesin artan sırada diziler.

**Teorem 1 (PoBLS Uzaklığının Ultrametrikliği ve Eşit Olasılıklılığı).** *$\text{SHA256D}$ için Rastgele Kâhin varsayımı ve deterministik BLS12-381 anahtar türetme/sabitleme altında, $d(x,y) = x \oplus y$ metriğiyle $(\{0,1\}^{256}, d)$ bir ultrametrik uzay oluşturur ve geçerli olgunlaşmış her doğrulayıcı $i \in \{1, \dots, N\}$ bağımsız olarak $\min_j D_j$ değerine $1/N$ olasılıkla ulaşır.*

*İspat Taslağı.* Özdeşlik ($x \oplus y = 0 \iff x=y$) ve simetri ($x \oplus y = y \oplus x$) doğrudan $\mathbb{F}_2^{256}$ üzerinde bitsel XOR işleminden gelir. Herhangi bir $x, y, z \in \{0,1\}^{256}$ ve $k \in \{0, \dots, 255\}$ bit konumu için $(x_k \oplus z_k) = (x_k \oplus y_k) \oplus (y_k \oplus z_k)$ olduğundan, $x \oplus z$'nin en anlamlı farklı bit indeksi $\max(\text{msb}(x \oplus y), \text{msb}(y \oplus z))$ değerini aşamaz; bu da güçlü ultrametrik eşitsizlik olan $d(x,z) \le \max(d(x,y), d(y,z))$ koşulunu kanıtlar. $(pk_{\text{bls},i}, \sigma_i)$ zincir üzerinde tekil olarak sabitlendiğinden ve $T_{\text{target}}$ bulmaca açıklanmadan önce kesinleşen $\text{Seed}_H$ değerine bağlı olduğundan, $T_i$ her $i$ için $[0, 2^{256}-1]$ aralığında bağımsız sözde-rastgele bir çekiliş gibi davranır; sabit $T_{\text{target}}$ ile XOR işlemi $\{0,1\}^{256}$ üzerinde birebir örtüşme (biyeksiyon) olduğu için düzgün dağılımı ve $\Pr[D_i = \min_j D_j] = 1/N$ simetrisini korur. $\blacksquare$

#### Dinamik BFT LLMQ'lar ve Tanık İzolasyonu
Aktif quorum boyutu `GetTargetQuorumSize(nActiveMNs)` ile dinamik olarak ölçeklenir:
$$N_Q = \begin{cases} 5 & n_{\text{MN}} < 25 \\ 9 & 25 \le n_{\text{MN}} < 50 \\ 11 & 50 \le n_{\text{MN}} < 100 \\ 15 & n_{\text{MN}} \ge 100 \end{cases}$$

Mainnet'te $H \ge 1.400$ (`>= 1.000` Testnet, `>= 800` Regtest) itibarıyla `GetActiveQuorum`, etkileşimli Feldman/Pedersen VSS/DKG turları olmaksızın deterministik sıralama ve kompakt O(1) 99 baytlık `FORMAT_COMPACT_AGG_BLS = 0x02` / `BuildCompactQuorumSignature` birleştirmesiyle (P2PK başlangıç yedeklerinde `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03`) **Deterministik Kurul BLS Çoklu İmzası** komitesi kurmak için her blokta `seedHeight = ((nHeight / quorumEpochInterval) * quorumEpochInterval) - 1` (`quorumEpochInterval = 100` Mainnet, `10` Testnet/Regtest) epok tohumuna karşı `BuildDeterministicQuorum(nHeight)` çalıştırır ve `pindexPrev` noktasındaki aktif masternode'ları `seedHeight - 1` `evodb` anlık görüntüsüyle kesiştirip $\text{SHA256D}(\text{Seed} \mathbin{\Vert} \text{collateralOutpoint})$ ile sıralar. Eğer $n_{\text{MN}} < 5$ ise, `ElectQuorumMembers` doğrulanmış tüm aktif masternode'ları korur ve kalan koltukları `GetAdamMinerPool(nHeight - 1)` yedeklerinden deterministik biçimde doldurur.

Her quorum imza doğrulaması (`llmq::GetQuorumThreshold(N_Q)`), katı BFT $\lfloor 2N_Q/3 \rfloor + 1$ üst çoğunluğunu (`4/5`, `7/9`, `8/11`, `11/15`) zorunlu kılar ve şu eşleştirme denklemini doğrular:

$$e\left(g_1, \sum_{j \in S} \sigma_j\right) = e\left(\sum_{j \in S} pk_{\text{op},j}, H_{\mathbb{G}_2}(\text{blockHash}; \text{DST}_{\text{LLMQ\_BLOCK}})\right)$$

`blst` boş veya geçersiz anahtar/imza girdilerini hata durumunda reddeder (fail-closed). Kritik olarak **`nLlmqWitnessIsolationHeight = 1` ile `vQuorumSig`, `CBlockHeader::GetHash()` hesabından izole edilmiştir** (`vQuorumSig`, bloğun PoW/ADAM başlık özetini değiştirmeyen harici bir tanık olarak eklenir). Eşler ayrıca `QUORUM_EQUIVOCATION_GUARD_SECS = 25` ve `QUORUM_MIN_SLOT_SETTLE_SECS = 15` (`ComputeQuorumProposalSlot`) ile aynı koordinatör slotunda çelişen blok özetlerinin imzalanmasını yasaklar.

---

### 3.3. Durumsuz Çok-Algoritmalı Blok Özetleme Zinciri

Her V12 blok başlığı dört ADAM uzantısı taşır: `vAdamMiners` (`std::vector<CPubKey>`), `vAdamSolutions` (`std::vector<std::vector<unsigned char>>`), `vAdamVRFProof` ve `vAdamCoordinatorSig`. `CBlockHeader::GetHash()` hesabını harici zincir durumundan bağımsız kılmak için başlıklar, $M = |\text{vAdamMiners}|$ (eski V11 yedek modu için $|\text{vAdamMiners}| - 1$) uzunluğunda deterministik bir sıralı özetleme zinciri çalıştırır:

**Sürüm 12 (`UPGRADE_POMBL`, Yükseklik 200+)** altında her $i \in \{0, \dots, M-1\}$ koltuğu için:
1. `roundHash_i = SHA256D(hashPrevBlock || i)` değerini ve tek eş-asal çarpanı $m_i = \max(3, \text{roundHash}_i[0] \mid 1)$ türet.
2. Asimetrik CPU avantajını engellemek amacıyla `X11KVS` (`11`) dışarıda bırakılarak `kUniformAlgos` içindeki $17$ tek geçişli algoritmadan (`blake`, `bmw`, `groestl`, `jh`, `keccak`, `skein`, `luffa`, `cubehash`, `shavite`, `simd`, `echo`, `DoubleSHA256`, `hamsi`, `fugue`, `shabal`, `whirlpool`, `haval`) `GetAdam3PermutationAlgos(hashPrevBlock, vAdamMiners[i])` ile bir 3-permütasyon $(\text{algo}_1, \text{algo}_2, \text{algo}_3)$ seç ($P(17,3) = 4.080$ ayrı zincir).
3. $X_0 = \text{SerializedHeader}$, $X_{i>0} = H_{i-1}$ ve $k_i = i + 1$ olmak üzere iç içe turları hesapla:

$$H_i^{(3)} = \text{Hash}_{\text{algo}_3}(X_i), \quad H_i^{(2)} = \text{Hash}_{\text{algo}_2}\big((H_i^{(3)} \cdot k_i) \bmod 2^{256}\big), \quad H_i = \big(\text{Hash}_{\text{algo}_1}((H_i^{(2)} \cdot k_i) \bmod 2^{256}) \cdot m_i\big) \bmod 2^{256}$$

Son tur çıktısı $H_{M-1}$ kanonik blok özetidir.

**Teorem 2 ($\mathbb{Z}_{2^{256}}$ Üzerinde Biyektivite ve Sıfır Entropi Kaybı).** *En düşük biti $1$ olan her tek çarpan $m_i \ge 3$ için $\phi_i(x) = (x \cdot m_i) \bmod 2^{256}$ dönüşümü $\mathbb{Z}_{2^{256}}$ üzerinde bir biyeksiyondur (birebir ve örten) ve sıfır entropi kaybı üretir.*

*İspat.* $m_i = \text{roundHash}_i[0] \mid 1$ en düşük anlamlı biti $1$ yaptığından $m_i$ kesinlikle tektir ($\gcd(m_i, 2) = 1$). $2^{256}$ modülünün tek asal çarpanı $2$ olduğu için $\gcd(m_i, 2^{256}) = 1$ sağlanır; Euler teoremi gereği $m_i \in \mathbb{Z}_{2^{256}}^{\times}$ tekil bir modüler çarpımsal terse ($m_i^{-1} \bmod 2^{256}$) sahiptir. Dolayısıyla $\phi_i$ tersinirdir, birebirdir, min-entropiyi $H_\infty(\phi_i(U)) = H_\infty(U)$ düzeyinde eksiksiz korur ve $i = 0 \dots M-1$ tur sırasını değiştirilemez biçimde bağlar. $\blacksquare$

---

### 3.4. Hibrit Stake Çekirdeği (MPA) ve Çift İmzalı PoS Blokları

Blok `200`'den itibaren KRISTA, **MPA** (`src/kernel.cpp` içinde `CalculateMPAWeight`) ile **PoS** mekanizmasını etkinleştirir. `v2.0.0.1` (`71001`) sürümünde gönüllü Proof-of-Burn (`6.0x`) ve Proof-of-Masternode (`1.25x`) çarpanları kaldırılmış; çekirdek ağırlıklandırması dallanma-izole $256$-bit `v2StakeModifier` (`SetNewStakeModifier(prevoutId)`) ile beslenen iki doğrulanabilir stake taahhüdüne indirilmiştir:

1. **Hisse Kanıtı (PoS Temel Düzey):** $W_{\text{PoS}} = \text{Amount}$ (`1.0x`); Mainnet'te `nStakeMinDepthV2 = 600` (Testnet'te `30`) onay gerektirir.
2. **Canlı Kendi Kendini Yenileyen Kilit Kanıtı (`PoL`, `UPGRADE_FAIRNESS`):** Kalan/göreli kilit süresi $L \ge 0$ blok olan mutlak (`OP_CHECKLOCKTIMEVERIFY`) veya göreli (`OP_CHECKSEQUENCEVERIFY`) blok-yüksekliği zaman kilitli çıktılar için (`0 < lockTime < 500.000.000`):

$$W_{\text{PoL}} = \text{Amount} \times \left(1 + \gamma \cdot \min\left(\frac{L}{L_{\max}}, 1.0\right)\right), \qquad \gamma = 2.0, \; L_{\max} = 50.000 \text{ blok}$$

`3.0x` seviyesine kadar çekirdek ağırlık çarpanı sağlar. `IsValidPoLSelfRenewal` altında kanonik `TX_CLTV_TIMELOCK` çıktıları; coinstake işleminin tam `1` girdi harcaması (`vin.size() == 1`), `vout[1].scriptPubKey == prevout.scriptPubKey` koşulunu koruması (aynı kilit yüksekliği ve sahip anahtar özeti; stake-bölme sıfır) ve `vout[1].nValue >= prevout.nValue` sağlaması (anapara + yeni stake ödülünün %100'ü kilit bitene kadar yeniden kilitli kalır) koşuluyla kilit açılmadan canlı stake yapabilir. Süresi dolmamış CLTV çıktıları normal işlemlerde kesinlikle harcanamaz.

Çekirdek doğrulaması $\text{KernelHash} < \text{Target} \times \lfloor W_{\text{Total}} / 100 \rfloor$ koşulunu sınar. Ayrıca **her PoS bloğu koşulsuz olarak iki bağımsız kriptografik imza gerektirir**:
- **`vAdamCoordinatorSig`:** Kooperatif komite konsensüsünü onaylayan Koordinatör BLS12-381 imzası;
- **`vchBlockSig`:** Stake edilen UTXO'nun sahibi tarafından bloktaki coinstake ve işlemleri kilitleyen `secp256k1` imzası.
Tek imzalı PoS blokları istisnasız her koşulda reddedilir.

---

### 3.5. Quorum Dayanıklılığı, Yer Tutucular, Yedek Devri ve Canlılık Protokolü

Güvenlikten ödün vermeden tek-düğüm tıkanma riskini ortadan kaldırmak için blok üretimi `pindexPrev->GetBlockTime()` anından geçen süreye göre dört aşamalı deterministik bir zaman çizelgesi izler:

| Geçen Süre ($t$) | Aktif Yetki ve Dayanıklılık Eylemi | Sansür-Karşıtı & Güvenlik Değişmezleri |
| :--- | :--- | :--- |
| $0 \le t < 45\text{sn}$ | **Birincil Koordinatör Münhasırlığı** (`C*`) $15$ koltuktan kısmi çözümleri toplar. | Düğümler `3.000 ms` ADAM / `1.000 ms` LLMQ müsamaha penceresi uygular; sessiz koltuklara `std::vector<unsigned char>()` yer tutucusu konur. |
| $t \ge 45\text{sn}$ | **PoBLS Yedek Önerici Rotasyonu** (`ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS`), her `30sn`'de en küçük $D_i = |T_i \oplus T_{\text{target}}|$ sırasındaki olgunlaşmış doğrulayıcılara geçer. | İkincil önericiler aynı kooperatif kurallarına tabidir; koltuk ödülleri ve VRF soy kütüğü değişmez. |
| $t \ge 60\text{sn}$ | **Aynı-Hat Yedek Devri** (`ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS`, `30sn` slotlar): sessiz birincil koltuk $i$ kesinlikle aynı hat içinde devredilir (`MN->MN`, `CL->CL`, `OpenPoW->OpenPoW`). | LLMQ'lar, geçerli çözümü yerelde önbellekte bulunan bir birincil koltuğu (`mapAdamSolutionFirstSeen` `>= 5sn` veya $t \ge 60\text{sn}$ önbellekli) ikame eden `qblockprop` tekliflerini veto eder. |
| $t \ge 120\text{sn}$ | **Sınırlı Eşik Gevşetmesi** (`ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS`): gereken eşik her `60sn`'de `1` azalır. | Sert alt sınır `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8` (`> 7` MN-dışı koltuk), aktif MN $\ge 8$ iken veya önyükleme sonrası en az $1$ Aktif Masternode imzasını garanti eder. |

`CheckBlock` içinde eşler `t` süresi için `ValidateAdamCommitteeForTime(..., pView)` ile komiteyi doğrular, `vAdamSolutions.size() == vAdamMiners.size()` eşitliğini sınar, boş vektörleri **çözülmemiş yer tutucu** sayarak atlar (`0` çözüm, `%0` ödeme), boş olmayan her çözümün 3-permütasyon bulmaca zorluğunu ve `33`-bayt sıkıştırılmış açık anahtar imzasını doğrular ve `validSolutions >= GetAdamEffectiveThreshold(H, t, nActiveMNs)` şartını zorunlu kılar.

---

## 4. Biçimsel Güvenlik ve Canlılık Analizi

Birleşik `v2.0.0.1` protokolünü yöneten altı temel güvenlik ve canlılık teoremini kanıtlıyoruz.

**Teorem 3 (Çift Hatlı Sybil ve Quorum Ele Geçirme Güvenliği).** *Bir düşman $\mathcal{A}$'nın tüm $2$ Coin-Lock koltuğunu (`Hat 1B`), tüm $3$ Teminatlı PoW-Lock koltuğunu (`Hat 2`), tüm $2$ Ücretsiz Giriş Zero-Coin PoW koltuğunu (`Hat 2`) ve ayrıca $f_{\text{MN}}$ adet ele geçirilmiş Aktif Masternode'u kontrol ettiğini varsayalım. Mainnet'te doğrulanmış aktif Masternode sayısı $\ge 8$ olduğunda (veya önyükleme sonrası $H \ge 50.000$), $\mathcal{A}$ $f_{\text{MN}} \ge 1$ olmaksızın ne olağan ADAM eşiği $T = 8$'i ne de acil durum tabanı $T_{\min} = 8$'i tek başına sağlayabilir; ayrıca Masternode hissesi veya $\ge \%55$ Aktif Masternode VRF tabanına (`ADAM_FAIR_COORD_V5`) karşı düşük olasılıklı tekrarlı çekiliş kazanımları olmadan birincil Koordinatör slotunu ele geçiremez.*

*İspat Taslağı.* `src/adam.h` içindeki derleme-zamanı doğrulamalarından (`static_assert`):
$$\text{ADAM\_MODELD\_COIN\_LOCK\_TRACK\_QUOTA} + \text{ADAM\_MODELD\_OPEN\_POW\_TRACK\_QUOTA} = 2 + 5 = 7 < 8 = T_{\min} \le T = 8 \le \text{ADAM\_MODELD\_MASTERNODE\_TRACK\_QUOTA} = 8$$
$\mathcal{A}$ kaç adet Sybil `Zero-Coin PoW` veya `PoW-Lock` anahtarı kaydederse kaydetsin, `ElectDualTrackValidators` $\ge 8$ Aktif Masternode mevcutken $V[0..14]$ içindeki masternode dışı temsili kesin olarak $7$ koltukla sınırlar. `CheckBlock` içinde her boş yer tutucu `false` döndüğünden $\mathcal{A}$'nın maksimum masternode dışı geçerli çözümü $7 < T_{\min} = 8$ olur. Dolayısıyla maksimum gevşeme altında dahi blok geçerliliği en az $8 - 7 = 1$ Aktif Masternode çözümü gerektirir; buna karşılık dürüst Aktif Masternode'lar tek başlarına $8 \ge T$ koltuğa sahiptir. Eşzamanlı olarak `SelectAdamNodes`, teminatlı doğrulayıcılar varken `w_ZC = 0` atar ve `11 * sumNonMN <= 9 * sumMN` (`sumMN_eff >= (11/9) * sumNonMN`, yani $\frac{\text{sumMN}_{\text{eff}}}{\text{sumMN}_{\text{eff}} + \text{sumNonMN}} \ge \frac{11/9}{20/9} = \%55,0$) tabanını uygular. $\blacksquare$

**Teorem 4 (Rogue-Key ve Etki Alanları Arası Tekrar Oynatma Direnci).** *BLS12-381 altında co-CDH varsayımı ve SHA-256 çarpışma direnci geçerliyken, $\mathcal{A}$ rogue-key sadeleştirmesiyle sahte toplu LLMQ imzası üretemez ve bir protokol alt-bağlamında (`ADAM_VRF`, `ADAM_COORD`, `ADAM_SOL`, `POS_BLOCK`, `POS_COORD_REQ`, `PROTX_UPSERV`, `PROTX_UPREV`, `LLMQ_BLOCK`, `LLMQ_TREASURY`) üretilmiş bir BLS imzasını başka bir bağlamda tekrar oynatamaz.*

*İspat Taslağı.* Doğrusal açık anahtar birleştirmeye ($\sum pk_j$) karşı rogue-key saldırıları $\text{dlog}(pk_{\text{adv}})$ bilinmeden $pk_{\text{adv}} = g_1^{sk^*} \cdot (\prod pk_{\text{honest}})^{-1}$ seçilmesini gerektirir [8]. KRISTA, her BLS anahtar kaydında açık bir Sahiplik Kanıtı (PoP) zorunlu kılar: `ProRegTx`/`ProUpRegTx` v2 tekil `BLS_POP_BLS12381G2_XMD:SHA-256_SSWU_RO_POP_KRISTA_DIP3_POP_V1_` DST'si altında `blsPoP` doğrular; MN-dışı kayıtlar ise `adamregcache_v3` ve `evodb` tekillik kontrolüyle birlikte `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` bağlamasını zorlar (`CheckRegistrationBlsBinding`). Ayrıca `GetBLSDomainTag` (`src/crypto/bls.cpp`), her doğrulama bağlamını dokuz karşılıklı ayrık DST dizgesinden (`..._KRISTA_<DOMAIN>_V1_`) birine bağlayarak $H_{\mathbb{G}_2}(m; \text{DST}_a) \ne H_{\mathbb{G}_2}(m; \text{DST}_b)$ ayrımını garanti eder. $\blacksquare$

**Teorem 5 (Tohum Öğütülemezliği ve Tanık Şekillendirilemezliği).** *Bir Koordinatör, sabit $\text{Seed}_{H-2}$ üzerinde imzaları değiştirerek $\text{Seed}_H$'yi yanlı hale getiremez, anlık anahtar rotasyonuyla seçimi önden yakalayamaz (front-run) ve `vQuorumSig` içindeki LLMQ imzacı alt kümelerini değiştirerek eşleri tutarsız blok özetlerine bölemez.*

*İspat Taslağı.* (1) BLS12-381 imzaları sabit $(pk_{\text{bls}}, \text{msg}, \text{DST})$ için deterministik ve tekildir; dolayısıyla $\text{VRFProof}_{H-1}$'i öğütmeye imkân tanıyan nonce serbestlik derecesi yoktur (KTDIP3 operatörleri için boş `ecdsaSig`; MN-dışı V4 anahtarları için tekil sabitlenmiş `blsPubKey`). (2) `ProUpRegTx` `nProUpRegCooldownBlocks = 100` bekleme süresini zorunlu kılar ve `SelectAdamNodes`, yeni/değiştirilen anahtarların birincil VRF ağırlığı kazanmasından önce `ADAM_VRF_KEY_MATURITY = 100` blok gerektirir. (3) `nLlmqWitnessIsolationHeight = 1` ile `CBlockHeader::GetHash()`, `vQuorumSig` alanını tamamen dışlar; böylece özet sonrası imza alt kümeleri blok kimliği ve sonraki $\text{Seed}$ evrimi açısından değişmez kalır. $\blacksquare$

**Teorem 6 (Eşit Emek $\rightarrow$ Eşit Ödeme Altında Sansürün Kârsızlığı).** *Herhangi bir Model D ($H \ge 200$) bloğunda, zamanında sunulan geçerli bir doğrulayıcı çözümü $s_i$'nin dışlanması Koordinatör, Pasif MN Kazananı ve diğer komite üyeleri için kesinlikle pozitif olmayan marjinal kazanç $\Delta \Pi_{\text{coord}} \le 0$ üretir.*

*İspat Taslağı.* Option A Model D (`IsModelDActive`) net havuzu şu sabit paylara böler:
- Koordinatör/Üretici payı $|\{i : s_i \ne \emptyset\}| \ge T$ sayısından bağımsız olarak tam `%20` (PoW'da `%20`; PoS'ta `%3 + %17`);
- Pasif MN Kazananı tam `%10`;
- Katılımcı Doğrulayıcı havuzu (`%60`), çözülen koltuk başına **tam `%60 / 15 = %4,00`** (Period 0'da `0,6324 KRISTA`).
Dışlanan hiçbir $i$ koltuğu diğer çözülmüş doğrulayıcılara veya Üreticiye dağılmaz; bunun yerine tam `%4,00`'lük payı `nUnclaimedPartSplit` içine girerek **%50 oranında harcanamaz Protokol Yakım adresine** ve **%50 oranında Geliştirici Hazinesine** aktarılır. Aynı zamanda `>= 5sn` (`mapAdamSolutionFirstSeen`) veya $t \ge 60\text{sn}$ anında yerelde önbelleklenen çözümleri dışlayan teklifler otomatik LLMQ `qblockprop` vetosunu tetikler ve koordinatörün `%20` (veya `%3`) payını kaybetmesine yol açar. Dolayısıyla $\Delta \Pi_{\text{coord}} \le 0$ koşulsuz olarak geçerlidir. $\blacksquare$

**Teorem 7 (Nothing-at-Stake ve Ön-Hesaplama Direnci).** *Rakip bir azınlık çatalında (fork) alternatif blok üretmek en az $T$ adet çok-algoritmalı PoW çözümü ve Mainnet'te $15$-bit `HashX11KVS` kayıt maliyeti eşitliği gerektirir; $\text{Seed}_H$ öncesinde kazanan PoBLS bileti ön-hesaplama olasılığı ise $\le \text{negl}(\lambda)$ ile sınırlıdır.*

*İspat Taslağı.* PoS blokları ($H \ge 200$) dâhil `CheckBlock`, $\text{Seed}_H \mathbin{\Vert} pk_i \mathbin{\Vert} \text{Nonce}_i$'ye bağlı `vAdamCoordinatorSig` ve 3-permütasyon zincirlerinde ($17$ algoritma) $\ge T$ geçerli bulmaca çözümü zorunlu kılar; bu da çatallar arası maliyetsiz PoS çift-imzalamasını engeller. `UPGRADE_HARDENING_V4` altında `"POWLKv4"` ve `"SYBILV4"` öngörüntüleri `Hash(challenge || blsPubKey)` bağlaması taşır (`Zero-Coin PoW`'da $10$-blok güncellik penceresi), PoBLS biletleri $T_i$ ise yalnızca $(H-1)$ bloğu kabul edildikten sonra kesinleşen $\text{Seed}_H$ değerine bağlıdır. $\blacksquare$

**Teorem 8 (Çökme ve İhmal Hataları Altında Koşullu Canlılık).** *$\text{GST}$ sonrasında ileti gecikmesi $\Delta < 15\text{sn}$ iken $V[0..14]$ içindeki en fazla $7$ birincil komite koltuğu çökme/ihmal hatası yaşasa ve en az $\lceil 2N_Q/3 \rceil$ aktif LLMQ masternode'u çevrimiçi ve dürüst kalsa dahi, KRISTA sınırlı $t_{\max}$ süresi içinde sertifikalı bir blok üretir.*

*İspat Taslağı.* Birincil Koordinatör $C^*$ $t = 45\text{sn}$'ye kadar blok üretemezse, PoBLS yedek rotasyonu her `30sn`'de bir çevrimiçi ve olgunlaşmış bilet sahiplerine geçerek dürüst bir ikincil önericiye ulaşır. En fazla $7$ birincil komite üyesi sessiz kalırsa, $t = 60\text{sn}$ noktasında aynı-hat yedek ikamesi sessiz koltukları canlı yedeklerle doldurur; tüm yedekler tükense bile $t = 120\text{sn}$ itibarıyla eşik gevşetmesi $T_{\min} = 8$ ($8 \le 15 - 7$) seviyesine iner. Son olarak en az $\lceil 2N_Q/3 \rceil$ dürüst LLMQ masternode'u $\Delta < \text{QUORUM\_MIN\_SLOT\_SETTLE\_SECS} = 15\text{sn}$ içinde tekil yerleşik geçerli teklifi görür ve `25sn` equivocation koruması slot sınırlarını koruyarak `vQuorumSig` imzasını $\lfloor 2N_Q/3 \rfloor + 1$ eşiğine ulaştırıp bloğu kesinleştirir. $\blacksquare$

---

## 5. MESCAL: Bildirimsel Durumsuz UTXO Harcama Politikası Dili

**MESCAL (Minimalistically Envisioned Smart Contract Assembling Language)** (`src/script/mescal.cpp`), küresel değiştirilebilir depolama içermeyen ve JSON politika şablonlarını doğrudan konsensüs onaylı `CScript` bayt koduna ile **Yerel SegWit Taproot** (`OP_1 <32B>`, BIP-141/144/340/341/342, `"target": "tapscript"` / `OP_CHECKSIGADD` çoklu imzası dâhil; tanıklar boş `scriptSig` ile `scriptWitness` içinde taşınır) yapraklarına derleyen bildirimsel **durumsuz bir UTXO harcama politikası dilidir** (Bitcoin Miniscript sınıfı).

### 5.1. Biçimsel Gramer ve Derleme Semantiği

Bir MESCAL programı $P$; bildirimleri (`basic`, isteğe bağlı `condition`), bir eylem hattını (`contract`) ve bir seçiciyi (`active_contract`) içeren bir JSON belgesidir. Backus-Naur Formu (BNF) cinsinden bağlamdan bağımsız grameri şöyledir:

```bnf
<contract_file>         ::= "{" <decl_section> "," <contract_section> "," <active_field> "}"
<decl_section>          ::= <basic_section> | <basic_section> "," <condition_section>
<basic_section>         ::= "\"basic\":" "{" <basic_map> "}"
<basic_map>             ::= <basic_entry> | <basic_map> "," <basic_entry>
<basic_entry>           ::= "\"" <id> "\":" "{" "\"role\":" <role> "," "\"inputs\":" "[" <inputs> "]" ["," <opts>] "}"
<condition_section>     ::= "\"condition\":" "{" <cond_map> "}"
<cond_map>              ::= <cond_entry> | <cond_map> "," <cond_entry>
<cond_entry>            ::= "\"" <id> "\":" "{" "\"role\":" "\"if-condition\"" ","
                            "\"expressions\":" "[" <action_list> "]" ","
                            "\"true\":" "[" <action_list> "]" ","
                            "\"false\":" "[" <action_list> "]" "}"
<contract_section>      ::= "\"contract\":" "{" "\"" <id> "\":" "{" "\"actions\":" "[" <action_list> "]" "}" "}"
<action_list>           ::= <action_ref> | <action_list> "," <action_ref>
<action_ref>            ::= "{" "\"type\":" ("\"basic\"" | "\"condition\"") "," "\"name\":" "\"" <id> "\"" "}"
<active_field>          ::= "\"active_contract\":" "\"" <id> "\""
```

### 5.2. İşlem Kodu (Opcode) Eşlemesi ve Statik Doğrulama Kısıtları

| MESCAL `role` | Doğrulama Değişmezleri | Derlenen `CScript` Çıktısı |
| :--- | :--- | :--- |
| `hash160` | Ham veri $\le 520\text{ B}$ (`MAX_SCRIPT_ELEMENT_SIZE`); `htlc-equal`/`hash-equalverify` `40`-hex ($20\text{ B}$) zorlar | `<data> OP_HASH160` / `OP_HASH160 <h20> OP_EQUAL[VERIFY]` |
| `check-signature-verification` | Kanonik sıkıştırılmış (`33 B`) veya sıkıştırılmamış (`65 B`) `secp256k1` eğri noktası | `<pubkey> OP_CHECKSIGVERIFY` (veya `"verify":false` ise `OP_CHECKSIG`) |
| `equalverify-checksig` | Tam $20$-bayt `pubkeyhash` (`40` hex karakter) | `OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG` |
| `multi-signature` | Geçerli $m$-of-$n$ eşik ve doğrulanmış `secp256k1` anahtarları | `<m> <pk_1> ... <pk_n> <n> OP_CHECKMULTISIG` |
| `lock-time` | Kesinlikle $0 \le \text{lockTime} \le 2^{32}-1$ (`ParseValidatedLockTime`) | `<locktime> OP_CHECKLOCKTIMEVERIFY OP_DROP` |
| `number`, `add`, `sub`, `bool-and`, `bool-or`, `num-equal`, `greater-than`, `drop` | İşaretli `int64_t` sabiti (`number`); tekli/ikili yığın aritmetiği | `<int64_t>`, `OP_ADD`, `OP_SUB`, `OP_BOOLAND`, `OP_BOOLOR`, `OP_NUMEQUAL`, `OP_GREATERTHAN`, `OP_DROP` |
| `stack-input` | **Yalnızca** `if-condition` `expressions` içinde kullanılabilir | `OP_IF` öncesinde tanık yığınından çalışma zamanı boolean değeri tüketir |
| `coin-lock-miner`, `pow-miner` | Madenci kimliği, nonce/meydan okuma, CLTV yüksekliği, P2PKH hedefi | Yapılandırılmış CLTV + P2PKH ADAM madenci kayıt betiği |
| `if-condition` | Boş olmayan `expressions`; $\ge 1$ boş olmayan dal (`true`/`false`); derinlik $\le 32$, AST adımı $\le 2048$ | `<exprs> OP_IF <true> [OP_ELSE <false>] OP_ENDIF` |

**Teorem 9 (Statik Sınırlar, Doğrusal Sonlanma ve Gas-sız Sağlamlık).** *`CMescal::Compile` tarafından başarıyla derlenen her sözleşme, yürütmesi $O(k)$ yığın geçişinde ($k$ derlenmiş opcode sayısı) sonlanan sonlu, çevrimsiz bir `CScript` bayt kodu üretir; böylece gas ölçümü olmaksızın deterministik sonlanmayı garanti eder.*

*İspat Taslağı.* `CompileCondition` hem katı bir özyineleme derinliği sınırı `depth <= 32` (`MAX_MESCAL_CONDITION_DEPTH`) hem de monoton artan bir derleme adım sayacı `++nSteps <= 2048` uygular; çevrimsel veya üstel JSON AST genişlemelerini derleme zamanında reddeder. Ne izin verilen `CScript` alt kümesi ne de MESCAL rolleri geriye dönük sıçrama, döngü veya dinamik dolaylı çağrı içermediğinden, ortaya çıkan denetim akışı çizgesi sonlu bir yönlendirilmiş çevrimsiz çizgedir (DAG) ve yürütme izi derlenmiş betik boyutu $k \le O(\text{MAX\_SCRIPT\_SIZE})$ ile üstten sınırlıdır. $\blacksquare$

### 5.3. Taproot (P2TR) Entegrasyonu ve Ölü Adamın Anahtarı (Dead Man's Switch) Örneği

`compilemescaltotaproot` komutu aracılığıyla bir MESCAL JSON sözleşmesi bir Taproot yaprağına (`leafVersion = 0xc0`) derlenir, BIP341 etiketli özeti $\text{TapLeaf} = H_{\text{TapLeaf}}(\text{0xc0} \mathbin{\Vert} \text{compact\_size}(S) \mathbin{\Vert} S)$ ile hesaplanarak dahili x-only açık anahtar $P$ değerini $Q = P + H_{\text{TapTweak}}(P \mathbin{\Vert} m) \cdot G$ çıktı anahtarına bükerek (tweak) Bech32m `P2TR` adresini ve `(scriptPubKey, leafScript, controlBlock)` üçlüsünü üretir.

`MANDATORY_SCRIPT_VERIFY_FLAGS` tüm işlemlerde `SCRIPT_VERIFY_WITNESS | SCRIPT_VERIFY_TAPROOT_BIP341` bayraklarını (`UPGRADE_SEGWIT = 1`, `PROTOCOL_VERSION = 71002`) zorunlu kıldığından, yerel tanık Taproot (`v1` tanık programı `OP_1 <32-bayt x-only anahtar>`) harcamaları boş bir `scriptSig` ile `txinwitness` (`scriptWitness.stack`) üzerinden yürütülür. Hem 32-bayt Schnorr (`BIP340`) anahtar-yolu/tapscript harcamaları hem de 33/65-bayt ECDSA tapscript harcamaları; harcanan çıktı tutarlarını, `scriptPubKey`, yaprak özetini ve `OP_CODESEPARATOR` indeksini taahhüt eden katı BIP341 sighash hesaplar (işlem kimliği şekillendirilebilirliğini ve eski tutar ihmalini ortadan kaldırır).

**Örnek Durum — Güvenilir Aracısız Miras (*Dead Man's Switch*):** `expressions = [Heir-Sig]`, `true = [Lock-Time]`, `false = [Owner-Sig]` bağlaması deterministik olarak şu betiğe derlenir:

```text
<heir-pubkey> OP_CHECKSIGVERIFY OP_IF <expiry> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_ELSE <owner-pubkey> OP_CHECKSIGVERIFY OP_ENDIF
```

Bir Taproot yaprağına gömüldüğünde, mülk sahibi anahtar-yoluyla (`P2TR`) hiçbir betik açığa çıkarmadan harcama yapabilir; uzun süreli hareketsizlikte (`nLockTime >= expiry`) mirasçı aracı olmadan betik-yolunu çalıştırabilir.

---

## 6. Kriptoekonomik Model ve Teşvik Analizi

KristaTech, **Option A Model D** ile eşleştirilmiş asimptotik sınırlı bir emisyon eğrisi üzerinden erken dönem güvenlik likiditesini, çok on-yıllık öngörülebilirliği ve altyapı kilitlemesini dengeler.

### 6.1. Emisyon Eğrisi ve Arz Yakınsaması

Blok emisyonu 2. blokta $R_0 = 17.0\text{ KRISTA}$ ile başlar (Mainnet'te Blok `0` ve `1`, **Sıfır Ön-Kazı** ilkesiyle `0 KRISTA` basar). Her $B_{\text{blocks}} = 259.200$ blokta (`nTargetSpacing = 30sn` ile $\approx 90$ günde bir) dönem indeksi $P(H) = \lfloor (H - 2) / 259200 \rfloor$ ilerler ve blok ödülü geometrik olarak $d = 0,0215$ (`%2,15`) oranında azalır:

$$\text{Reward}(P) = R_0 \cdot (1 - d)^P = 17.0 \times (0.9785)^P \text{ KRISTA}$$

**Teorem 10 (Sert Arz Tavanının Altında Asimptotik Arz Yakınsaması).** *2. bloktan itibaren $R_0 = 17.0\text{ KRISTA}$ ile başlayan ve her $259.200$ blokta tam $\%2,15$ azalan emisyon altında, kümülatif brüt arz `nMaxMoneyOut = 210.000.000 KRISTA` tavanının kesinlikle altında yakınsar ve kalıcı `5.051.163 KRISTA` (`%2,41`) tutarında bir Boşluk Rezervi (Gap Reserve) bırakır.*

*İspat.* $P \ge 0$ tüm dönemleri üzerinden sürekli-eşdeğer geometrik emisyon serisini toplarsak:

$$S_{\max} = \sum_{P=0}^{\infty} B_{\text{blocks}} \cdot R_0 \cdot (1 - d)^P = \frac{259.200 \times 17.0}{1 - 0.9785} = \frac{4.406.400}{0.0215} \approx 204.948.837 \text{ KRISTA}$$

`CMasternode::GetBlockValue` içindeki $128$-bit `CAmount` tamsayı aşağı yuvarlaması (truncation) fiili kümülatif arzı $\le S_{\max}$ kılar. Sonuç olarak Boşluk Rezervi $G_{\text{reserve}} = 210.000.000 - 204.948.837 = 5.051.163\text{ KRISTA}$ (`nMaxMoneyOut` değerinin `%2,41`'i) olur ve $45$ yılı aşkın süre boyunca yarılanma şoku olmaksızın kesintisiz ödül dağılımı sağlar (1. Yıl: $17,07\text{M}$, 2. Yıl: $32,71\text{M}$, 5. Yıl: $72,25\text{M}$, 10. Yıl: $119,03\text{M}$). $\blacksquare$

### 6.2. Option A Model D Kooperatif Ödül Matrisi

Blok `2` itibarıyla brüt blok sübvansiyonunun `%7,0`'si doğrudan Geliştirici Hazinesine (`KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP`, yönetişim Blok `200`+) aktarılır. Önyükleme Blokları `2–199` arasında `%93,0` net ödülün (`15,8100 KRISTA`) tamamı PoW blok madencisine verilir (Blok `200`'e kadar `3.146,19 KRISTA` net; Blok `5.000`'e kadar `79.034,19 KRISTA` net $\rightarrow$ teorik en fazla `18,82` adet `4.200 KRISTA` Masternode desteği). **Blok `200` ve sonrasında Option A Model D (`UPGRADE_MODELD` + `UPGRADE_FAIRNESS`)**, `%93,0` net blok havuzunu (Dönem 0'da `15,8100 KRISTA`) şu şekilde dağıtır:

| Alıcı Sınıfı | Net Havuz Payı | Dönem-0 Tutarı (KRISTA) | Hak Sahipliği ve Yürütme Kuralları (`H >= 200`) |
| :--- | :---: | :---: | :--- |
| **Geliştirici Hazinesi** | Brütün `%7,0`'si | `1,1900` (+%50 sahipsiz pay) | `KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP` adresine doğrudan konsensüs çıktısı |
| **Pasif Masternode Kuyruğu** | Netin `%10,0`'u | `1,5810` | Deterministik VRF `seed % vActiveMns.size()`, KTDIP3 ödeme/operatör ayrımı |
| **LLMQ Quorum İmzacıları** | Netin `%10,0`'u | `1,5810` ($N_Q=5$ için `%2,0`/üye) | **1-blok gecikmeli** olarak yalnızca `prevBlock.vQuorumSig` imzalayanlara (`-5` PoSe iyileşmesi) |
| **Blok Üreticisi (PoW Blok)** | Netin `%20,0`'si | `3,1620` + `%100 nFees` | PoW bloğunu toplayan VRF/PoBLS Koordinatörüne tam olarak ödenir |
| **Blok Üreticisi (PoS Blok)** | Netin `%20,0`'si | `2,6877` (`%17`) + `0,4743` (`%3`) | Simetrik **`%17` Staker (`+ %100 nFees`) + `%3` İmzalayan Koordinatör** |
| **Komite Doğrulayıcıları (15 Koltuk)** | Netin `%60,0`'ı | `9,4860` (`0,6324` $\times 15$) | Çözülen her koltuğa tam `%4,00` (**sıfır kalan**, `8 MN + 2 CL + 3 FP + 2 ZC`) |
| **Sahipsiz Koltuk / İmzasız LLMQ** | Kalan Pay | `%50` Yakım / `%50` Hazine | Yarısı Protokol Yakımına (`KTburnCY...efyWr`, `nMoneySupply` düşümü), yarısı Hazineye |

### 6.3. Ekonomik Teşvik Dengesi

`4.200 KRISTA` kilitleyen Aktif Masternode'lar aynı anda `%10` pasif kuyruğa, sürekli canlılık gerektiren `%10` imzacı-odaklı LLMQ havuzuna, $15$ aktif doğrulayıcı koltuğundan `8`'ine (`%32`) ve $\ge \%55$ Koordinatör VRF tabanına katılarak güçlü bir sermaye kilitlemesi yaratır; bunu yaparken PoW madencilerinin (`%20` Açık PoW koltukları) ve PoS staker'ların (`%17 + %100 nFees`, `3.0x` PoL çekirdek ağırlığına kadar) rekabetçi getirilerini dışlamaz. Ayrıca `v2.0.0.1` (`71001`) içinde eski `PoB 6x` ve `PoM 1.25x` stake çarpanlarının çıkarılması yakım-madenciliği arbitrajını ortadan kaldırır; protokol yakımları yalnızca boş kalan quorum/doğrulayıcı slotlarından doğan saf arz deflasyonu işlevi görür.

---

## 7. Mevcut Protokollerle Karşılaştırmalı İnceleme

Tablo 4, KristaTech (`v2.1.0.0`) protokolünü önde gelen Nakamoto, Masternode, Saf-PoS/BFT ve Bildirimsel Betik sistemleriyle karşılaştırır.

| Boyut | Bitcoin [1] | Dash [3] | Algorand [2] | Ouroboros [9] | HotStuff [10] | KristaTech (`v2.1.0.0`) |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| **Konsensüs Ailesi** | Nakamoto PoW | PoW + ChainLocks (LLMQ) | Saf PoS + BA$\star$ | Epok PoS + VRF | Lider BFT (3-aşama) | Hibrit PoW/PoS + ADAM + PoBLS + LLMQ |
| **Lider / Önerici Öngörülemezliği** | Öngörülemez (PoW yarışı) | Madenciler yarışır; MN pasif/quorum | Özel VRF kura çekimi | Epok VRF (öğütme dirençli) | Deterministik görünüm rotasyonu | VRF Coord + Öngörülemez PoBLS XOR yedeği |
| **Sybil Koruması** | Saf hash gücü | 1.000-coin MN teminatı | Hisse ağırlıklı VRF | Hisse ağırlıklı VRF | İzinli / Staked doğrulayıcı kümesi | Çift Hatlı Kotalar ($T_{\min}=8 > 7$ MN-dışı) + `4.200` MN |
| **Tanık Şekillendirilebilirliği Kalkanı** | SegWit tx tanığı | LLMQ ChainLocks (ileti tabanlı) | Öz-doğrulayan sertifikalar | Slot başına VRF sertifikası | QC özet bağlaması | **Yerel SegWit tx tanığı (`UPGRADE_SEGWIT = 1`)** + `vQuorumSig`, `CBlockHeader::GetHash()` dışındadır |
| **Harcama Politikası / Sözleşme Modeli** | Bitcoin Script / Miniscript [11] | Minimal Script / Evo | TEAL (sınırlı) | Plutus (eUTXO) | VM / EVM bağımlı | **MESCAL** (Durumsuz UTXO Politika DAG + Yerel SegWit Taproot BIP-341/342) |
| **Arz Eğrisi & Yakım Mekaniği** | $21\text{M}$, 4 yılda %50 yarılanma | $\approx 18,9\text{M}$, yıllık %7,14 azalım | $10\text{B}$ sabit tavan | Sabit / Enflasyonist | Uygulama bağımlı | $210\text{M}$ tavan, 90g/\%2,15 azalım + %50 sahipsiz yakım |

---

## 8. Eşzamanlılık Varsayımları, Mühendislik Ödünleşimleri ve Gelecek Yönelimler

Kısmi eşzamanlı BFT ve hibrit protokollerle ortak biçimde [7, 10], KristaTech açık mühendislik varsayımlarına ve dengeli tasarım ödünleşimlerine dayanır:

1. **Kısmi Eşzamanlılık Altında Zaman Aşımı Kalibrasyonu:** Dayanıklılık zamanlayıcıları (`45sn` PoBLS yedeği, `60sn` yedek devri, `120sn` eşik gevşetmesi ve `15sn` LLMQ slot oturması), $\text{GST}$ sonrasında iyi bağlantılı eşler arasındaki tek yönlü yayılım gecikmesinin rahatça $\Delta < 15\text{sn}$ (`3.000 ms` ADAM / `1.000 ms` LLMQ müsamaha pencereleri) içinde kalacağını varsayar. $\Delta$ sınırını geçici olarak aşan ağ bölünmeleri $\text{GST}$'ye kadar canlılığı erteleyebilse de, $\mathcal{A}$ $\lfloor 2N_Q/3 \rfloor + 1$ BFT varsayımına uyduğu sürece güvenlik (*Teorem 3–5*) tam asenkroni altında dahi korunur.
2. **Başlık Boyutu vs. Durumsuz Çok-Algoritmalı Doğrulama:** `15` doğrulayıcı açık anahtarını ve kısmi çözümleri (`vAdamMiners`, `vAdamSolutions`) doğrudan blok başlığında taşımak harici komite aramaları olmadan durumsuz doğrulama sağlar; karşılığında tek-imzalı Nakamoto zincirlerine göre başlık boyutu büyür. Varsayılan blok boyutu politikası (`blockmaxsize = 500 KB`) `30sn` blok aralığında toplam bant genişliğini düşük sınırlar içinde tutar.
3. **Önyükleme Yakınsama Rejimi ($H < 50.000$ vs. $n_{\text{MN}} \ge 8$):** Mainnet üzerinde `nAdamThresholdBootstrapLimit = 50.000` altında `8` doğrulanmış KTDIP3 masternode'una ulaşılana kadar önyükleme eşiği $T = 5$ (ve acil durum tabanı $3$) erken zincir ilerleyişini önceliklendirir; doğrulanmış aktif masternode sayısı $\ge 8$ seviyesine çıktığı anda `50.000`. blok beklenmeksizin katı `8`-of-`15` eşiği derhal devreye girer.
4. **Gelecek Biçimsel Doğrulama Yol Haritası:** Öncelikli araştırma hedefleri şunları kapsar: (a) Coq veya Isabelle/HOL gibi ispat yardımcılarıyla **Teorem 9** (MESCAL AST-to-`CScript` derleme sağlamlığı ve yığın-tip koruması) ve **Teorem 10** (`GetBlockValue` içindeki 128-bit tamsayı emisyon sınırları) için makine-denetimli ispatların üretilmesi; (b) düşmanca gecikme dağılımları altında KTDIP3 değişim ve yedek rotasyonu için uzun ufuklu deneysel Monte Carlo kıyaslamaları; (c) çok-dallı MESCAL sözleşmeleri için statik Taproot yaprak-ağacı optimizasyon araçlarının genişletilmesi.

---

## 9. Sonuç

KristaTech (`v2.1.0.0`, `PROTOCOL_VERSION = 71002`); deterministik kimlik-sabitli **ADAM** komite seçimini, ultrametrik **PoBLS** önerici rotasyonunu, durumsuz **4.080-permütasyonlu** eş-asal özetleme zincirlerini, sıkıştırılmış **`0x02`/`0x03`** **BLS12-381 BFT LLMQ** kesinliğini ve yerel SegWit (**`UPGRADE_SEGWIT = 1`**) tabanlı sınırlı-derinlikli **MESCAL** Taproot akıllı sözleşmelerini tek bir UTXO mimarisi altında bütünleştirir. Yapısal koltuk izolasyonu ($T = T_{\min} = 8 > 7$ masternode dışı koltuk), bağlamlar arası BLS etki alanı ayrımı, Eşit-Emek-Eşit-Ödeme Model D teşvikleri ve asimptotik $210\text{M}$ arz eğrisi sayesinde protokol; çökme ve ihmal hataları altında canlılığı korurken Sybil ele geçirmesine, tohum öğütmeye, tanık şekillendirilebilirliğine ve madenci sansürüne karşı biçimsel güvenlik sağlamaktadır.

---

## Kaynakça

[1] S. Nakamoto, "Bitcoin: A Peer-to-Peer Electronic Cash System," Teknik Rapor, 2008.

[2] Y. Gilad, R. Hemo, S. Micali, G. Vlachos ve N. Zeldovich, "Algorand: Scaling Byzantine Agreements for Cryptocurrencies," *Proc. 26th ACM Symp. on Operating Systems Principles (SOSP)*, 2017, ss. 51–68.

[3] E. Duffield ve D. Diaz, "Dash: A Payments-Focused Cryptocurrency," Dash Core Group Technical Paper, 2014–2018 (DIP3 Deterministik Masternode Listeleri & Uzun Ömürlü Masternode Quorumları).

[4] S. Micali, M. Rabin ve S. Vadhan, "Verifiable Random Functions," *Proc. 40th Annual IEEE Symp. on Foundations of Computer Science (FOCS)*, 1999, ss. 120–130.

[5] V. Bagaria vd., "Deconstructing the Blockchain to Approach Physical Limits," *Proc. ACM SIGSAC Conf. on Computer and Communications Security (CCS)*, 2019, ss. 1857–1873.

[6] G. Wood, "Ethereum: A Secure Decentralised Generalised Transaction Ledger," Ethereum Project Yellow Paper, 2014.

[7] C. Dwork, N. Lynch ve L. Stockmeyer, "Consensus in the Presence of Partial Synchrony," *Journal of the ACM*, c. 35, sy. 2, ss. 288–323, 1988.

[8] D. Boneh, C. Gentry, B. Lynn ve H. Shacham, "Aggregate and Verifiable Encrypted Signatures from Bilinear Maps," *Advances in Cryptology — EUROCRYPT 2003*, LNCS 2656, Springer, ss. 416–432 (ve IETF CFRG `draft-irtf-cfrg-bls-signature`).

[9] A. Kiayias, A. Russell, B. David ve R. Oliynykov, "Ouroboros: A Provably Secure Proof-of-Stake Blockchain Protocol," *Advances in Cryptology — CRYPTO 2017*, LNCS 10401, Springer, ss. 357–388.

[10] M. Yin, D. Malkhi, M. K. Reiter, G. G. Gueta ve I. Abraham, "HotStuff: BFT Consensus with Linearity and Responsiveness," *Proc. ACM Symp. on Principles of Distributed Computing (PODC)*, 2019, ss. 347–356.

[11] P. Wuille, A. Poelstra ve S. Narula, "Miniscript: A Structured Representation of Bitcoin Script," Bitcoin Core / Blockstream Research, 2019; bkz. P. Wuille, J. Nick ve A. Towns, "Taproot: SegWit version 1 spending rules (BIP 341)" ve "Tapscript (BIP 342)", 2020.

[12] P. Maymounkov ve D. Mazières, "Kademlia: A Peer-to-Peer Information System Based on the XOR Metric," *Proc. 1st Int. Workshop on Peer-to-Peer Systems (IPTPS)*, LNCS 2429, Springer, 2002, ss. 53–65.

[13] R. R. O'Connor, "Simplicity: A New Language for Blockchains," *Proc. ACM SIGPLAN Workshop on Programming Languages and Analysis for Security (PLAS)*, 2017, ss. 107–120.

[14] G. Sanders, J. Rubin ve KristaTech Core Developers, "KRISTA Improvement Proposals (KTIP-0002 to KTIP-0014): ADAM, PoBLS, Model D, MESCAL, and KTDIP3 Specifications," `/doc/ktips/`, KristaTech Deposu, 2026.

[15] KristaTech Core Developers, "KristaTech (`v2.1.0.0`, `PROTOCOL_VERSION = 71002`) Consensus Reference Implementation (`src/adam.cpp`, `src/llmq.cpp`, `src/kernel.cpp`, `src/script/mescal.cpp`, `src/masternode-payments.cpp`)," 2026.
