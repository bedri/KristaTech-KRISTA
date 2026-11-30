# KristaTech (KRISTA) Teknik Whitepaper
## Proof-of-BLS (PoBLS) Önerici Seçimi, Korum Dirençli İşbirlikçi Hibrid Mutabakat ve JSON Tabanlı Bildirimsel Akıllı Sözleşmeler (MESCAL) ile Güçlendirilmiş Blokzincir Protokolü

**Özet**  
Bu çalışma, mutabakat merkeziyeti, blok liderlerini hedef alan Hizmet Dışı Bırakma (DoS) saldırıları ve geleneksel sanal makinelerin mimari karmaşıklıklarını çözmek üzere tasarlanan KristaTech (KRISTA) blokzincir protokolünü tanıtmaktadır. KristaTech, onaylayıcı kümesinin seçimini blok teklif etme (proposing) sürecinden ayıran iki katmanlı bir konsensüs mimarisi uygulamaktadır. Seçim katmanı olan **ADAM (A Decentralized Approach Model)**, Doğrulanabilir Rastgele Fonksiyon (VRF) tabanlı döngüsel tohumlar kullanarak blok yüksekliği başına $N$ adet onaylayıcı (madenci) ve 1 adet koordinatörü deterministik olarak seçer. Blok önerme katmanı olan **Proof of BLS (PoBLS)** ise seçilen bu onaylayıcı havuzu içinden geçici (ephemeral) kriptografik BLS anahtarları yardımıyla XOR mesafe hesabı yaparak blok üreticisini dinamik bir piyango mekanizmasıyla belirler. Bu sayede ağ, ön hesaplama (pre-computation) ve lider hedefli DoS saldırılarına karşı tam koruma sağlar. Çevrimdışı onaylayıcılar veya ağ bölünmeleri durumunda liveness (canlılık) durumunun korunabilmesi için, dinamik bir eşik değeriyle doğrulanan boş vektör yer tutucu (`std::vector<unsigned char>()`) mekanizması geliştirilmiştir. İşlem harcama politikaları, küresel değiştirilebilir durum içermeyen ve doğrudan sınırlı, döngüsüz Bitcoin tarzı `CScript` bayt koduna derlenen **durumsuz bir UTXO harcama politikası dili** olan JSON tabanlı **MESCAL (Minimalistically Envisioned Smart Contract Assembling Language)** ile tanımlanır. Bu yapı, durum tabanlı zafiyetleri ve gaz ücreti hesaplama karmaşıklıklarını tamamen ortadan kaldırır. Son olarak, ağın sürdürülebilirliği, Blok 2'den itibaren **%2,15 üç aylık (~90 günlük) emisyon azalması (decay)** ve **Seçenek A Model D İşbirlikçi Paylaşım** modeli (Mainnet ve Testnet'te Blok 200'de `UPGRADE_MODELD`, Blok 1'den itibaren aktif `UPGRADE_FAIRNESS`) ile yönetilen **210 Milyon KRISTA** üst sınırı (hard cap) ile güvence altına alınmıştır. Bu ekonomik model; net blok ödüllerini pasif masternode'lar (%10), yalnızca blok imzalayan aktif LLMQ korum üyeleri (%10, 1-blok gecikmeli), blok üreticisi (%20; PoS bloklarında simetrik biçimde %17 Staker + %3 imzacı Koordinatör ve %100 Staker işlem ücretleri) ve katılımcı onaylayıcılar (%60: `8 MN + 2 Coin-Lock + 3 Fonlu PoW-Lock + 2 Ücretsiz Giriş` olmak üzere tüm 15 koltuk arasında kulvar ayrımı olmaksızın **tam `%4,00`** [`Dönem 0'da 0,6324 KRISTA`] eşit koltuk payı) arasında adil bir şekilde dağıtırken, ekosistemin sürdürülebilir gelişimi amacıyla LLMQ yönetişimli kurumsal geliştirici hazinesi tahsisini de içermektedir.

**Anahtar Kelimeler**: Mutabakat Protokolleri, Blokzincir Güvenliği, Kriptografik Piyango, Bildirimsel Akıllı Sözleşmeler, Tokenomi.

---

## 1. Giriş ve Arka Plan

Dağıtık mutabakat protokolleri, özünde Bizans Generalleri Problemini hasmane ve açık ağ ortamlarında çözmeyi amaçlar. Geleneksel İş Kanıtı (PoW) ve Pay Kanıtı (PoS) tasarımları ağ koordinasyonunu başarıyla sağlamış olsalar da, beraberlerinde kritik yapısal zayıflıklar getirmektedir:

1. **Konsensüs Merkeziyeti**: PoW ağlarında ölçek ekonomisi, hash gücünün sınırlı sayıda endüstriyel madencilik havuzunda toplanmasına yol açar. PoS ağlarında ise zenginlik birikimi ("zenginin daha da zenginleştiği" dinamikler), yüksek miktarda teminat tutan cüzdanların blok üretimini tekeline almasına neden olur.
2. **Lider Hedeflenebilirliği**: Bir sonraki blok üreticisinin önceden bilindiği veya tahmin edilebildiği protokollerde, saldırganlar bu düğümü hedef alan DDoS saldırıları düzenleyebilir veya işlemleri sansürlemesi için blok üreticisine baskı uygulayabilir.
3. **Blok Grinding (Öğütme) Saldırıları**: Blok başlığındaki veya işlemlerdeki verilerin değiştirilmesiyle sonraki lider seçimlerinde kullanılacak rastgelelik kaynağının manipüle edilebildiği sistemlerde, kötü niyetli aktörler blok öğüterek kendi seçilme olasılıklarını artırabilir.
4. **Akıllı Sözleşme Sadeliği**: Geleneksel sanal makineler, durum yönetimindeki karmaşıklık nedeniyle işlemlerde öngörülemeyen hatalara yol açabilir. Güvenli geçişleri garanti altına almak için daha sade ve öngörülebilir bir akıllı sözleşme dili gereklidir.

KristaTech, bu sorunları çözmek amacıyla iki katmanlı işbirlikçi bir konsensüs mimarisi sunar. Blok üretim sürecini deterministik bir seçim katmanı (ADAM) ve öngörülemez bir önerme katmanı (PoBLS) olarak ikiye bölerek hem Sybil saldırılarına karşı direnç hem de DDoS koruması elde eder. Akıllı sözleşme yürütümü, sade ve deterministik çalışan **MESCAL** dili ile sınırlandırılarak blokzincir durum güvenliği korunur. Ekosistem, uzun vadeli sürdürülebilirliği destekleyen emisyon planıyla güvence altına alınmıştır.

---

## 2. Konsensüs Mimarisi

KristaTech'in merkezinde işbirlikçi bir mutabakat süreci yer alır. Blok yaşam döngüsü **Seçim Aşaması**, **Çözüm Aşaması** ve **Birleştirme Aşaması** olmak üzere üç aşamadan oluşur.

```
+-----------------------------------------------------------------------+
|                           ADAM Seçim Katmanı                          |
|   1. VRF Tohumu: Seed_H = Hash(Seed_{H-1} || VRFProof_{H-1})           |
|   2. Düğüm Sıralama: Rank_i = Hash(Seed_H || PubKey_i)                |
|   3. Seçim: En İyi N Düğüm -> Madenci; Sonraki -> Koordinatör          |
+-----------------------------------++----------------------------------+
                                    ||
                                    \/
+-----------------------------------------------------------------------+
|                            PoBLS Önerici Katmanı                      |
|   1. Geçici BLS Anahtarı: (sk_i, pk_i)                                |
|   2. Bilet Üretimi: T_i = Hash(sk_i || pk_i || H)                     |
|   3. Bilet Mesafesi: D_i = |T_i XOR T_target|                         |
|   4. Kazanan: En küçük D_i mesafesine sahip düğüm LLMQ onayı alır      |
+-----------------------------------++----------------------------------+
                                    ||
                                    \/
+-----------------------------------------------------------------------+
|                         Birleştirme ve Doğrulama                      |
|   1. Blok üreticisi, onaylayıcıların kısmi çözümlerini toplar.        |
|   2. Çevrimdışı onaylayıcılar boş vektör yer tutucularla temsil edilir|
|   3. Ağ Doğrulaması: (Geçerli Çözüm Sayısı >= T) ve Koordinatör İmzası|
+-----------------------------------------------------------------------+
```

### 2.1. ADAM (A Decentralized Approach Model)
ADAM, ağın kimlik ve seçim katmanıdır. Tüm düğümlerin serbestçe yarışmasına izin vermek yerine (ki bu durum Sybil zafiyetlerine yol açar), her blok yüksekliği için deterministik olarak $N$ adet Madenci (Validator) ve 1 adet Koordinatör seçer.

#### 2.1.1. VRF Döngüsel Tohumları
Blok öğütme (grinding) saldırılarını engellemek amacıyla, seçim algoritmasında kullanılan rastgelelik Doğrulanabilir Rastgele Fonksiyon (VRF) ile üretilir. $H$ blok yüksekliğindeki seçim tohumu şu şekilde formüle edilir:

$$\text{Seed}_H = \text{Hash}\left(\text{Seed}_{H-1} \mathbin{\Vert} \text{VRFProof}_{H-1}\right)$$

Burada $H-1$ yüksekliğindeki Koordinatörün ürettiği VRF kanıtı ($\text{VRFProof}$), $H-2$ yüksekliğindeki tohum üzerinde üretilen deterministik imzadır: kayıtlı **KTDIP3** Masternode'lar (`UPGRADE_DIP3 = 1` Mainnet ve Testnet) doğrudan zincir üstü kayıtlı `blsPubKeyOperator` anahtarıyla kimlik doğrular (`SignBLSOperatorOnly` / `VerifyAdamOrDip3Signature`, boş `ecdsaSig`, `ProUpRegTx` operatör anahtar rotasyonları arasında `consensus.nProUpRegCooldownBlocks = 100` blok [`nOperatorKeyHeight`] bekleme süresi `bad-proupreg-cooldown` ile uygulanır), **`UPGRADE_HARDENING_V4` (Yükseklik `1`)** kapsamında kayıtlı MN dışı doğrulayıcılar ise zincir üstünde `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` sabitler (`VerifyAdamOrDip3Signature` yalnızca kayıtla sabitlenen BLS anahtarıyla imzalamayı zorunlu kılar; DIP3/V4 öncesi doğrulayıcılar hibrit BLS12-381 + ECDSA fallback mekanizması `SignBLSWithECDSAFallback` kullanırdı). Yeni kayıt veya rotasyon yapılan anahtarlar, olgunlaşmış Koordinatör VRF önceliğine girmeden önce `ADAM_VRF_KEY_MATURITY = 100` blok olgunlaşma süresinden geçer (`SelectAdamNodes` birincil koordinatörü `maturedCandidates` içinden seçer, yalnızca hiç olgun aday yoksa diğerlerine düşer). Her iki yol da verilen tohum için tekil deterministik BLS imzası ürettiğinden, Koordinatör imza değerini manipüle ederek $H+1$ yüksekliğindeki seçimleri kendi lehine değiştiremez. Bu döngüsel tohum blok başlığında saklanır, böylece tarihsel rastgelelik verileri geriye dönük olarak denetlenebilir hale gelir.

#### 2.1.2. Düğüm Seçimi, Sıralama ve Çift Kulvarlı (Dual-Track) Kotalar
Aktif aday havuzundaki ($P$) her düğüm $i$ için benzersiz bir puan sıralaması hesaplanır:

$$\text{Rank}_i = \text{Hash}\left(\text{Seed}_H \mathbin{\Vert} \text{PubKey}_i\right)$$

Mainnet ve Testnet üzerinde seçim havuzu, aktif **KTDIP3** Masternode'lardan (`UPGRADE_DIP3 = blok 1`, `evodb` üzerinde `CDeterministicMNManager` ile `ProRegTx` / `ProUpServTx` / `ProUpRegTx` / `ProUpRevTx` kaydı, Hot/Cold `blsPubKeyOperator` ayrımı ve harcanmamış `4.200 KRISTA` teminat) ve aktif kayıtlı madencilerden (`250 KRISTA` Coin-Lock, `10 KRISTA` fonlu PoW-Lock veya `0 KRISTA` Zero-Coin PoW ile kayıt olanlar) deterministik olarak oluşturulur. `nHeight >= consensus.nAdamDualTrackHeight` (`UPGRADE_ADAM` = Mainnet/Testnet'te blok 200, Regtest'te blok 1) olduğunda, düşük maliyetli PoW kayıtlarının yüksek teminatlı düğümleri dışlamasını önlemek ve aynı zamanda izinsiz açık madencilik katılımını garanti altına almak amacıyla komite **Madenci (Validator)** koltukları (`GetAdamMinersCount`: `UPGRADE_MODELD` ile Mainnet, Testnet ve Regtest'te blok **`200`** itibarıyla **$N = 15$**, Model D öncesi yedek modda $N = 11$) **Çift Kulvarlı Kota Seçimi (`ElectDualTrackValidators`)** ile belirlenir:
* **1. Kulvar (Teminatlı Havuz — Model D'de 10 Koltuk / Model D Öncesi 8 Koltuk)**:
  * **Alt-Kulvar 1A (Aktif Masternode'lar — Model D'de 8 Koltuk [`%32` doğrulayıcı payı] / Model D Öncesi 7 Koltuk)**: `4.200 KRISTA` teminatlı aktif Masternode'lar için ayrılmıştır (`static_assert(ADAM_MODELD_MASTERNODE_TRACK_QUOTA >= ADAM_MODELD_MAX_CONSENSUS_THRESHOLD)` ile `8 >= 8`, Model D öncesinde ise `ADAM_MASTERNODE_TRACK_QUOTA >= 7` garanti edilerek aktif Masternode'ların bootstrap sonrası eşiği tek başına karşılaması sağlanır).
  * **Alt-Kulvar 1B (Coin-Lock Doğrulayıcılar — Model D'de 2 İzole Koltuk [`%8` doğrulayıcı payı] / Model D Öncesi 1 Koltuk)**: Kesin olarak `250 KRISTA` Coin-Lock madencilerine ayrılmıştır (`2` koltuk Model D; `1` koltuk Model D öncesi); yeterli Coin-Lock adayı yoksa boş koltuklar önce kalan Aktif Masternode'lara, ardından Açık PoW kulvarına devredilir.
* **2. Kulvar (Açık PoW Havuzu — Model D'de 5 Koltuk [`%20` doğrulayıcı payı] / Model D Öncesi 3 Koltuk)**: `nAdamOpenEntryHeight` (`1` Mainnet, Testnet ve Regtest) itibarıyla Dengeli Model D altında **3 koltuk (`%12`)** `10 KRISTA` fonlu `PoW-Lock` / Bootstrap'a (`nFundedPoWTarget = 3`) ve **2 kalıcı Ücretsiz Giriş (Açık Giriş) koltuğu (`%8`)** `0 KRISTA` `Zero-Coin PoW` yeni gelenlere (`0` Koordinatör ağırlığı — fonlu doğrulayıcı varken; aday yoksa Fonlu `PoW-Lock` / Bootstrap'a taşar) ayrılır (Model D öncesi yedek modda `2` Fonlu `PoW-Lock` + `1` Ücretsiz Giriş). `nAdamOpenEntryHeight` öncesinde kademeler katı sırayla (`Kademe 2A`: `10 KRISTA` fonlu `PoW-Lock` $\rightarrow$ `Kademe 2B`: Bootstrap $\rightarrow$ `Kademe 2C`: `0 KRISTA` `Zero-Coin PoW`) doldurulur ve bootstrap/`Zero-Coin` havuz sınırı `GetAdamMinersCount(h) + 2` olarak uygulanır (Model D'de `17`, Model D öncesinde `13`). **`UPGRADE_HARDENING_V4` (Blok 1)** ile tüm Coin-Lock, Fonlu PoW-Lock ve Zero-Coin kayıt çıktılarının başına `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` eklemesi zorunludur ve PoW hash ön-görüntüleri V4 etki alanı sonekleri `"POWLKv4"` (fonlu) ve `"SYBILV4"` (zero-coin; V4 öncesi `"POWLKv2"`/`"SYBILV2"` yerine) ile `Hash(challenge || blsPubKey)` olarak bağlanır (`"adamregcache_v3"` içinde izlenir). Boş koltuklar katı sırayla doldurulur: **Aktif Masternode $\to$ Açık PoW $\to$ Coin-Lock (son çare)**. **`UPGRADE_FAIRNESS` (Blok 1)** ile birlikte çözüm sunan tüm komite koltukları kulvar farkı olmaksızın **eşit koltuk payı** (Dengeli Model D'de `%60 / 15 = %4,00` = Dönem 0'da `0,6324 KRISTA` ve **sıfır artık satoshi**; Model D öncesinde `%75 / 11 ≈ %6,818` / `1,07795454 KRISTA`) alır ve **33 baytlık sıkıştırılmış pubkey** zorunludur; birincil **Koordinatör** ise orantılı kilitli sermaye ağırlıklı VRF (V4 altında `ADAM_VRF_KEY_MATURITY = 100` blok sonrasında `maturedCandidates` öncelikli; Aktif MN için `4.200`, `Coin-Lock` için `250`, `Fonlu PoW-Lock` için `10`, fonlu doğrulayıcı varken `Zero-Coin` için `0`) altında **Model D ile `ADAM_FAIR_COORD_V5` (`11 * sumNonMN > 9 * sumMN` iken kesin `>= %55` Aktif MN tabanı)** ve **Model D öncesinde `ADAM_FAIR_COORD_V4` (`3 * sumNonMN > sumMN` iken kesin `>= %75` Aktif MN tabanı)** ile seçilir (eski `65:8:2` karesel şemanın yerini alır). Ayrıca `UPGRADE_FAIRNESS` altında Mainnet `nAdamBootstrapLimit = 2.500`, `Zero-Coin PoW` / Ücretsiz Giriş kapasitesi `240` tekil anahtar (`MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS`), `15`-bit Mainnet `HashX11KVS` parite zorluğu (`10`-blok challenge penceresi `ADAM_ZEROCOIN_CHALLENGE_WINDOW_V2`, `240`-blok kiralama ömrü `ADAM_ZEROCOIN_POW_REG_PERIOD_V2` — Testnet/Regtest'te Model D sonrası `50` blok), **`17` tek-geçişli algoritma (`4.080` V12 permütasyon, `X11KVS` hariç)** ve **`3.000 ms` ADAM / `1.000 ms` LLMQ** bekleme pencereleri uygulanır.

Konsensüs doğrulaması (`GetAdamMinerPool`, `CheckBlock`) ve manuel `registerminer lock` komutu her blok yüksekliğinde `250 KRISTA` Coin-Lock kaydını kabul etmekle birlikte; başlangıç aşamasında düğümlerin Masternode kurulumu için gereken `4.200 KRISTA` teminatı biriktirmesini kolaylaştırmak ve kulvar dengesini korumak amacıyla, otomatik cüzdan madenci kaydı (`setgenerate` üzerinden `AutoRegisterMiner`) Mainnet, Testnet ve Regtest üzerinde `200`. blok yüksekliğinin (`IsModelDActive`) altında Coin-Lock kaydını erteler; `200`. blok ve sonrasında ise otomatik `Coin-Lock` kaydını yalnızca cüzdan kendi mevcut `Coin-Lock` koltuğunu yeniliyorsa veya 2 koltuklu Model D `Alt-Kulvar 1B` kotası henüz dolmamışken (`< 2` aktif/bekleyen `Coin-Lock`) `2. Kulvar` üzerinde en az `nFundedPoWTarget = 3` aktif Fonlu `PoW-Lock` doğrulayıcısı bulunuyorsa seçerek diğer otomatik madencileri `PoW-Lock` (`10 KRISTA` kilitli veya `0 KRISTA` Ücretsiz Giriş / Zero-Coin PoW) yolunda tutar. Regtest üzerinde ise otomatik testleri kolaylaştırmak amacıyla havuz 20 adet deterministik genel anahtarı (`0..19`) içerir.

#### 2.1.3. Mod Dinamikleri ve Deterministik Blok Yüksekliği Aktivasyonu
Ağın sorunsuz bir şekilde başlatılabilmesi (bootstrapping) için ADAM iki farklı modda çalışabilir:
* **Fallback Modu (Sürüm 11)**: Ağın ilk başlangıç (bootstrap) aşamasında (`UPGRADE_ADAM` $\le H <$ `UPGRADE_POMBL`) çalışır. Aktif Masternode sayısı yeterli eşik değerinin altında olduğundan, onaylayıcı havuzu tamamen aktif kayıtlı madencilerden oluşturulur. Madenci sayısı $N$ Model D öncesinde $[11, 14]$ aralığında dinamik olarak değişir (`UPGRADE_MODELD` daha erken aktifleşirse, örneğin Regtest blok `200`, $15$'e çıkar) ve gereken asgari geçerli çözüm eşiği $T$, `GetAdamThreshold(nHeight, nActiveMasternodes)` fonksiyonu tarafından yönetilir (`nHeight < nAdamThresholdBootstrapLimit`, yani Mainnet'te `50.000`, Testnet'te `100.000`, Regtest'te `1.000`. bloğun altında yalnızca aktif MN `< 8` iken `5`, Model D + `UPGRADE_HARDENING_V4` altında `nActiveMasternodes >= 8` oluştuğu anda Mainnet/Regtest'te doğrudan **`8`**, sonrasında ise Mainnet/Regtest'te Model D öncesi `7` veya Model D ile `nAdamThresholdModelD = 8`, Testnet'te `3` geçerli çözüm).
* **Standart Mod (Sürüm 12)**: 3-permütasyonlu bulmaca özetleme zinciri ile tam kooperatif Çoklu Kanıt Algoritması (PoMBL) konsensüsünü etkinleştirir. Komite büyüklüğü $N$, `GetAdamMinersCount(nHeight)` ile belirlenir (Mainnet / Testnet / Regtest **`200`**. blokta `UPGRADE_MODELD` itibarıyla doğrudan **`15`** [`ADAM_MODELD_MINERS_COUNT = 15`]; `UPGRADE_MODELD` daha ileri bir yüksekliğe ayarlandığında Model D öncesi `11`), asgari geçerli çözüm eşiği $T$ ise `GetAdamThreshold(nHeight, nActiveMasternodes)` ile belirlenir (`nAdamThresholdBootstrapLimit` altında yalnızca `< 8` aktif MN varken `5`, Model D + `UPGRADE_HARDENING_V4` ile `nActiveMasternodes >= 8` oluştuğu anda bootstrap sırasında dahi doğrudan **`8`-de-`15`** [`> 7` MN-dışı koltuk]; sonrasında Mainnet/Regtest'te Model D ile **`8`-de-`15`** [`nAdamThresholdModelD = 8`, `ADAM_MODELD_MAX_CONSENSUS_THRESHOLD = 8`; Model D öncesi `7`-de-`11`], Testnet'te `3`). Birincil Koordinatör orantılı VRF (`ADAM_FAIR_COORD_V5` `%55` MN tabanı / Model D öncesi `V4` `%75` tabanı; `ADAM_VRF_KEY_MATURITY = 100` blok sonrasında `maturedCandidates` öncelikli) ile seçilirken, `15` (Model D öncesi `11`) komite doğrulayıcısı `ElectDualTrackValidators` ile seçilir.
* **Etkinleştirme (`Consensus::UPGRADE_POMBL` ve `Consensus::UPGRADE_MODELD`)**: Fallback Modu (Sürüm 11) ile Standart Mod (Sürüm 12) arasındaki geçiş, doğrudan `vUpgrades[Consensus::UPGRADE_POMBL].nActivationHeight` blok yüksekliği (Mainnet ve Testnet'te **200**, Regtest'te **300**) ile deterministik olarak denetlenir ve bu yükseklik sonrasında `nVersion < 12` bloklar `bad-version` hatası ile reddedilir; Dengeli Model D (`UPGRADE_MODELD`) ise deterministik olarak Mainnet, Testnet ve Regtest üzerinde **200**. blokta etkinleşir.

#### 2.1.4. Bootstrap Güvenliği ve Başlangıç Zorluğu
Madenciliğin 1. bloktan itibaren halka açık olacağı ve birden fazla düğümün aynı anda kazı yapacağı ana ağın (mainnet) ilk açılış aşamasını (bootstrap) güvenli hale getirmek için, başlangıç PoW zorluk sınırı (`powLimit`) `~UINT256_ZERO >> 20` (genesis bloğunun `0x1e0ffff0` değerindeki `nBits` parametresine eşit olacak şekilde) olarak sıkılaştırılmıştır. Bu sayede ilk 199 bloğun mikrosaniyeler içinde aşırı hızlı kazılması engellenerek düğümlerin birbirleriyle kararlı P2P bağlantıları kurması ve blokları ağda sağlıklı bir şekilde yayması için yeterli zaman kazanılır. Bu durum, düğümlerin 199. blokta farklı hash değerlerine sahip olarak bölünmesi (fork split) ve 200. blokta korum (quorum) oluşturamayarak kilitlenmesi (deadlock) riskini tamamen ortadan kaldırır.

---

### 2.2. Proof of BLS (PoBLS) Konsensüsü
ADAM katmanı tarafından belirlenen onaylayıcı kümesi içinden blok önericisinin seçimi, **Proof of BLS (PoBLS)** piyangosu ile gerçekleştirilir. Bu yapı önericinin kimliğini gizli tutarak hedefli DoS saldırılarını imkansız kılar.

#### 2.2.1. Kavramsal Bilet Üretim Modeli
Kavramsal PoBLS piyango modelinde (üretim kodundaki deterministik uygulama için bkz. Bölüm 2.2.4), seçilen her onaylayıcı $i$, $H$ yüksekliği için bir BLS anahtar çifti $(sk_i, pk_i)$ tutar ve bir piyango bileti $T_i$ üretir:

$$T_i = \text{Hash}(sk_i \parallel pk_i \parallel H)$$

Onaylayıcı, özel anahtarı ifşa etmeden sahipliğini kanıtlamak için yüksekliğe bağlı sınama özetini (veya kısmi bulmaca özetini) kendi BLS özel anahtarıyla imzalar:

$$\sigma_i = \text{Sign}_{sk_i}(Hash_{\text{prev}})$$

Bu bilgilerden oluşan katılım mesajı $(pk_i, \sigma_i, T_i)$ ağdaki aktif **Long-Living Masternode Quorum (LLMQ)** yapısına iletilir. `UPGRADE_HARDENING_V1` (`src/llmq.cpp` içindeki `GetTargetQuorumSize`) ile her LLMQ, doğrulanmış aktif Masternode sayısına göre dinamik ölçeklenir (`<25` $\rightarrow$ `5`, `25–49` $\rightarrow$ `9`, `50–99` $\rightarrow$ `11`, `>=100` $\rightarrow$ `15` üye). Model D aktif olduğunda, `llmq::GetQuorumThreshold(N)` / `CQuorumSignature::Verify()` (`src/llmq.cpp`) içindeki korum imzası doğrulama eşiği `UPGRADE_HARDENING_V4` altında katı bir BFT `2/3` süper çoğunluğudur (**`floor(2N/3) + 1`**: **`4-of-5`**, **`7-of-9`**, **`8-of-11`**, veya **`11-of-15`**; V4 öncesi `floor(N/2) + 1`: `3-of-5`, `5-of-9`, `6-of-11`, `8-of-15`) ve tüm ağlarda (Mainnet, Testnet ve Regtest) geçerlidir; Mainnet ve Testnet üzerinde Model D aktivasyonu öncesinde ise bootstrap sürecini kolaylaştırmak için korum imzası doğrulaması atlanır (0 imza şartı). Ayrıca Mainnet, Testnet veya Regtest üzerinde, testlerin izole edilmesi amacıyla herhangi bir sabit kodlanmış (hardcoded) anahtar kimliği filtrelemesi veya yerel cüzdan kısıtlaması uygulanmaz, bu da tamamen merkeziyetsiz ve güven gerektirmeyen (trustless) bir test ortamı sağlar.

#### 2.2.2. XOR Mesafesi ile Kazananın Belirlenmesi
Aktif döngüsel tohumdan ($\text{Seed}_H$) bir hedef özet ($T_{\text{target}}$) türetilir. LLMQ korumu, iletilen her bilet ile hedef arasındaki XOR mesafesini hesaplar:

$$D_i = |T_i \oplus T_{\text{target}}|$$

En küçük XOR mesafesine ($D_i$) sahip olan onaylayıcı, bloğu önerme hakkını kazanır. BLS anahtarları, grinding saldırılarını önlemek amacıyla düğümün kalıcı kimlik anahtarından deterministik olarak türetilir:

$$sk_i = \text{DeriveKey}(sk_{\text{node}})$$

Bu kural, her onaylayıcının yalnızca tek bir kanonik BLS kimliği üretebilmesini sağlayarak bilet ön hesaplama ve anahtar öğütme (grinding) yarışını engeller. Dinamik canlılık rotasyonu öncesinde (Mainnet'te `nHeight < 1.400`, Testnet'te `< 1.000`, Regtest'te `< 800`), `llmq::GetActiveQuorum` fonksiyonu etkileşimli VSS/DKG olmaksızın **Deterministik Kurul BLS Çoklu İmza** komitelerini (`BuildDeterministicQuorum`) `quorumEpochInterval` sınırlarında (Mainnet'te `100` blok, Testnet/Regtest'te `10` blok) kurar; bu yüksekliklerden sonra (`fRotationActive`) zincir üstü Masternode aktifliği her blokta (`BuildDeterministicQuorum(nHeight)`) değerlendirilirken deterministik seçim tohumu dönem sınırına (`(nHeight / quorumEpochInterval) * quorumEpochInterval - 1`) sabitlenir.

#### 2.2.3. Metrik Uzay ve XOR Mesafe Analizi
XOR işlemi ($\oplus$), $L = 256$ uzunluğundaki ikili anahtarlar kümesi üzerinde $d(x, y) = x \oplus y$ şeklinde bir metrik uzay $(X, d)$ tanımlar. Bu metrik, bir metrik uzayın üç temel özelliğini karşılar:
1. **Ayırt Edilemezlerin Özdeşliği**: $d(x, y) = 0 \iff x \oplus y = 0 \iff x = y$
2. **Simetri**: $d(x, y) = x \oplus y = y \oplus x = d(y, x)$
3. **Üçgen Eşitsizliği**: $d(x, z) \le d(x, y) \oplus d(y, z)$ ki bu durum XOR uzayında daha güçlü bir ultra-metrik özelliği sağlar:
   
   $$d(x, z) \le \max(d(x, y), d(y, z))$$

Hedef tohum $T_{\text{target}}$ sözde rastgele ve düzgün dağılımlı olduğu, biletler $T_i$ de kriptografik olarak üretildiği için, elde edilen XOR mesafeleri $D_i$, $[0, 2^{256}-1]$ aralığında bağımsız ve düzgün dağılımlı rastgele değişkenler olarak davranır. Bu sayede her onaylayıcının bloğu önerme olasılığı eşit derecede adil ($1/N$) dağılır.

#### 2.2.4. Üretim (Production) Kod Uygulaması (`src/adam.cpp`, `src/llmq.cpp`, `src/crypto/bls.cpp`)
Üretim C++ konsensüs motoru, kavramsal PoBLS + ADAM matematiksel modelini zincir üstü deterministik yürütümle birebir birleştirir:
* **Deterministik BLS12-381 Anahtar Ayrımı, Çatal-Duyarlı Sabitleme ve Olgunluk (`DeriveBLSFromCKey` / `PinBLSPubKey` & KTDIP3)**: DIP3 öncesi veya MN dışı her onaylayıcı, koordinatör ve korum üyesi, düğümün `secp256k1` özel anahtarından deterministik bir BLS12-381 anahtar çifti $sk_i = \text{BLST}\underline{\hspace{0.4em}}\text{KeyGen}(sk_{\text{node}})$, $pk_i = g_1^{sk_i}$ türetir ve `CBLSSignedData` (`SignBLSWithECDSAFallback` / `src/crypto/bls.cpp` içinde `blockHash` ve aktif zincir yüklemini izleyen çatal-duyarlı `PinnedBLSEntry` ile `PinBLSPubKey`) üzerinden eşler. **`UPGRADE_HARDENING_V4`** altında Coin-Lock, Fonlu PoW-Lock ve Zero-Coin madenci kayıt çıktılarının başına **`<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP`** eklemesi zorunludur (`bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls`), PoW ön-görüntüleri `"POWLKv4"`/`"SYBILV4"` etki alanlarıyla `Hash(challenge || blsPubKey)` olarak bağlanır ve `VerifyAdamOrDip3Signature` yalnızca kayıtla sabitlenen BLS anahtarıyla imzalamayı zorunlu kılar. **KTDIP3 (`UPGRADE_DIP3 = 1` Mainnet ve Testnet)** aktifleştiğinde kayıtlı Masternode'lar soğuk sahip anahtarlarını (`pubKeyOwner`) sıcak operatör anahtarlarından (`evodb` içindeki `blsPubKeyOperator`) kesin olarak ayırır, yalnızca operatör BLS imzasıyla (`SignBLSOperatorOnly` / `VerifyAdamOrDip3Signature`, boş `ecdsaSig`) doğrulanır ve `ProUpRegTx` operatör BLS anahtar rotasyonları arasında `consensus.nProUpRegCooldownBlocks = 100` blok (`nOperatorKeyHeight`) bekleme süresi (`bad-proupreg-cooldown`) uygular. Tüm kulvarlarda yeni kayıtlı veya rotasyonlu anahtarlar olgunlaşmış Koordinatör VRF (`SelectAdamNodes` `maturedCandidates`) veya PoBLS yedek önceliğine (`RankValidatorsByPoBLSDistance`) girmeden önce `ADAM_VRF_KEY_MATURITY = 100` blok (`src/adam.h`) bekler; böylece sıcak düğümde ECDSA bağımlılığı ve anahtar öğütme tamamen ortadan kalkar.
* **PoBLS Bileti ($T_i$), Hedef ($T_{\text{target}}$) ve XOR Metrik Mesafesi ($D_i = |T_i \oplus T_{\text{target}}|$)**: Seçilen her onaylayıcının imzalı kısmi çözümü $(pk_i, \sigma_i)$ çiftini barındırır; `ComputePoBLSTicket` ve `ExtractPoBLSTicketFromSolution` fonksiyonları bu veriden $T_i = \text{SHA256D}(pk_i \parallel \sigma_i \parallel H)$ biletini üretir. $T_{\text{target}} = \text{SHA256D}(\text{Seed}_H \parallel H)$ (`ComputePoBLSTarget`) hedefine karşı `ComputePoBLSXORDistance` fonksiyonu $(\lbrace 0, 1 \rbrace^{256}, \oplus)$ uzayında $D_i = |T_i \oplus T_{\text{target}}|$ XOR mesafesini hesaplar ve `RankValidatorsByPoBLSDistance` aktif bilet sahibi onaylayıcıları (`ADAM_VRF_KEY_MATURITY = 100` blokla olgunlaşmış anahtarlara öncelik vererek) en küçük XOR mesafesine göre sıralar.
* **Dinamik BFT LLMQ ve O(1) Sıkıştırılmış BLS12-381 İmza Agregasyonu (`ElectQuorumMembers`, `BuildCompactQuorumSignature`, `CQuorumSignature::Verify`)**: Her $H$ yüksekliği için `evodb` / harcanmamış 4.200 KRISTA teminatı doğrulanmış aktif Masternode sayısı üzerinden `GetTargetQuorumSize` ile belirlenen $N \in \{5, 9, 11, 15\}$ üye $\text{SHA256D}(\text{Seed} \parallel \text{collateralOutpoint})$ ile deterministik olarak seçilir. Korum üyeleri hedef özeti (`PROPOSEBLOCK` / `QUORUMSIGSHARE`) kayıtlı operatör BLS12-381 anahtarlarıyla (`UPGRADE_DIP3` altında `blsPubKeyOperator` veya `DeriveBLSFromCKey`) imzalar ve `QUORUM_EQUIVOCATION_GUARD_SECS = 25` ile slot hizalı görünüm değişimi yerleşme süresini (`QUORUM_MIN_SLOT_SETTLE_SECS = 15`, `ComputeQuorumProposalSlot`, `H-7`, aynı slot/aynı koordinatör rakip blok reddi ve `rejectedBlocks` takibi) uygular. `llmq::GetQuorumThreshold(size_t N)` / `CQuorumSignature::Verify` katı BFT `2/3` süper çoğunluğunu (`floor(2N/3) + 1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`) denetler. `BuildCompactQuorumSignature` nihai kurul kanıtını kanonik `FORMAT_COMPACT_AGG_BLS = 0x02` (**sabit 99 bayt O(1)**: `1B biçim | 2B uint16_t nSignerMask | 96B CBLSSignature`) — ya da P2PK önyükleme blokları için `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03` — formatında kodlar ve `nSignerMask` bitmaskesinin işaret ettiği üyelerin birleştirilmiş `blsPubKey` açık anahtarlarıyla $e(g_1, \Sigma_{\text{agg}}) = e(PK_{\text{agg}}, H_2(\text{blockHash}))$ eşleşme denklemini doğrular.
* **Konsensüs Sinerjisi**:
  * **Sybil Koruması (ADAM)**: Katılım yalnızca teminatlı Masternode'lar ve Coin-Lock / PoW-Lock kayıtlı madencilerle sınırlandırılmıştır.
  * **DDoS Direnci (PoBLS XOR Sıralaması + Zaman Tabanlı Rotasyon)**: Birincil Koordinatör 45 saniye (`ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45`) içinde blok yayınlamazsa, blok önerme yetkisi her 30 saniyede bir en küçük PoBLS XOR mesafesine ($D_i = |T_i \oplus T_{\text{target}}|$) göre sıralanmış (`RankValidatorsByPoBLSDistance`) 15 seçili komite onaylayıcısı (Model D öncesinde 11) arasında deterministik olarak döner.

---

### 2.3. Blok Başlığı Uzantıları ve Hashing Zinciri
ADAM güncellemesi aktif olduğunda, blok başlığı yapısı konsensüs kanıtlarını saklayacak şekilde genişletilir:

| Alan | Tür | Açıklama |
| :--- | :--- | :--- |
| `vAdamMiners` | `std::vector<CPubKey>` | Seçilen onaylayıcıların genel anahtarları. |
| `vAdamSolutions` | `std::vector<std::vector<unsigned char>>` | Kısmi çözümler (nonce + imza). |
| `vAdamVRFProof` | `std::vector<unsigned char>` | Koordinatörün önceki tohuma ait VRF imzası. |
| `vAdamCoordinatorSig` | `std::vector<unsigned char>` | Koordinatörün nihai blok özetine ait imzası. |

#### 2.3.1. Durumsuz Hashing Zinciri
`CBlockHeader::GetHash()` özetini harici zincir durumuna ihtiyaç duymadan hesaplamak için blok başlığı $M$ uzunluğunda ardışık bir hashing zincirinden geçirilir (`(nVersion == 11) || (vAdamMiners.size() == vAdamSolutions.size() + 1)` koşulu sağlandığında Fallback Modunda $M = \text{size}(\text{vAdamMiners}) - 1$, aksi halde Sürüm 12 Standart 3-permütasyon Modunda $M = \text{size}(\text{vAdamMiners})$ — böylece Model D'deki tüm `15` v12 koltuğu, Model D öncesinde ise `11` koltuk 3-permütasyon modunda özetlenir). Her $i \in \lbrace 0, \dots, M - 1 \rbrace$ raundu için:

1. Önceki blok özeti ve indeks bilgisi kullanılarak raunda özel bir özet üretilir:
   
   $$\text{roundHash}_i = \text{Hash}\left(\text{hashPrevBlock} \mathbin{\Vert} i\right)$$
   
2. İlk bayt $v_i = \text{roundHash}_i[0]$ değeri alınarak tek bir aralarında asal çarpan hesaplanır:
   
   $$m_i = v_i \mid 1 \quad (\text{eğer } m_i < 3 \text{ ise } m_i = 3)$$
   
3. Hashing raundu yürütülür:
   - **Fallback Modu (Sürüm 11)**:
     - **Raund 0**: $H_0 = \text{CalculateAdamPuzzleHash}(\text{algo}_0, \text{SerializedHeader}) \times m_0 \pmod{2^{256}}$
     - **Raund $i > 0$**: $H_i = \text{CalculateAdamPuzzleHash}(\text{algo}_i, H_{i-1}) \times m_i \pmod{2^{256}}$
     Burada durumsuz başlık algoritma indeksi şu şekilde hesaplanır:
     
     $$\text{algo}_i = \text{kUniformAlgos}\left[\text{Hash}(\text{hashPrevBlock} \mathbin{\Vert} \text{vAdamMiners}[i]) \pmod{17}\right]$$
     
   - **Standart Mod (Sürüm 12)**:
     - **Raund 0**:
       * 0. madenci için $\text{algo1}$, $\text{algo2}$ ve $\text{algo3}$ algoritmalarını $\text{GetAdam3PermutationAlgos}(\text{hashPrevBlock}, \text{vAdamMiners}[0])$ ile türetin.
       * Hesaplayın:

         $$H_0^{(3)} = \text{CalculateAdamPuzzleHash}(\text{algo3}, \text{SerializedHeader})$$

         $$H_0^{(2)} = \text{CalculateAdamPuzzleHash}\left(\text{algo2}, \left( H_0^{(3)} \times 1 \right) \pmod{2^{256}}\right)$$

         $$H_0 = \text{CalculateAdamPuzzleHash}\left(\text{algo1}, \left( H_0^{(2)} \times 1 \right) \pmod{2^{256}}\right)$$

       * Çarpanı uygulayın:

         $$H_{\text{prev}} = (H_0 \times m_0) \pmod{2^{256}}$$

     - **Raund $i > 0$**:
       * $i$. madenci için $\text{algo1}$, $\text{algo2}$ ve $\text{algo3}$ algoritmalarını $\text{GetAdam3PermutationAlgos}(\text{hashPrevBlock}, \text{vAdamMiners}[i])$ ile türetin.
       * Hesaplayın:

         $$H_i^{(3)} = \text{CalculateAdamPuzzleHash}(\text{algo3}, H_{\text{prev}})$$

         $$H_i^{(2)} = \text{CalculateAdamPuzzleHash}\left(\text{algo2}, \left( H_i^{(3)} \times (i + 1) \right) \pmod{2^{256}}\right)$$

         $$H_i = \text{CalculateAdamPuzzleHash}\left(\text{algo1}, \left( H_i^{(2)} \times (i + 1) \right) \pmod{2^{256}}\right)$$
         
       * Çarpanı uygulayın:
         
         $$H_{\text{prev}} = (H_i \times m_i) \pmod{2^{256}}$$

$M - 1$. raundun son çıktısı olan $H_{\text{prev}}$ değeri kanonik blok özeti (block hash) olarak kabul edilir.

#### 2.3.2. Aralarında Asal Çarpanın Matematiksel Özellikleri
Ara hash çıktılarının $m_i$ değeri ile $2^{256}$ modunda çarpılması matematiksel olarak tam bir doğrusallık ve tutarlılık sunar. Modüler aritmetikte, bir $m$ elemanının $K$ moduna göre çarpımsal tersinin (multiplicative inverse) bulunabilmesi için $\gcd(m, K) = 1$ olmalıdır.
$2^{256}$ modundaki tamsayılar grubu ($\mathbb{Z}_{2^{256}}$) için modül 2'nin bir kuvvetidir. Dolayısıyla, seçilen her tek tamsayı $m_i$, $2^{256}$ değeri ile aralarında asaldır:

$$\gcd(m_i, 2^{256}) = 1$$

Bu aralarında asallık ilişkisi, tanımlanan $f(x) = x \cdot m_i \pmod{2^{256}}$ fonksiyonunun bir bijeksiyon (birebir ve örten eşleme) olmasını garanti eder. Bu sayede:
* **Entropi Kaybı Olmaz**: Çarpım işlemi hash fonksiyonunun tüm entropisini korur; iki farklı girdi değeri aynı çıktı değerine eşlenemez.
* **Yozlaşma Engellenir**: Ara durumların sıfıra ya da daha dar bir alt gruba çökmesi (collapse) engellenir, kriptografik zincirin matematiksel bütünlüğü korunur.
* **Değişme Özelliğinin Olmaması**: Algoritmaların ve çarpanların belirli bir sıra ile uygulanması, sıralama değiştirme (order-swapping) saldırılarını imkansız kılar.

---

### 2.4. Korum Direnci ve Yer Tutucu Güvenliği
Tüm onaylayıcıların %100 katılımını zorunlu kılan mutabakat yapıları, tek bir düğümün çevrimdışı olması durumunda ağın durmasına neden olan canlılık (liveness) zafiyetine sahiptir. KristaTech, bu sorunu aşmak amacıyla **Yedek Doğrulayıcı Koltuk Devri ($t \ge 60\text{ sn}$)** ve **Zamana Bağlı Eşik Gevşetme ($t \ge 120\text{ sn}$)** içeren **Korum Dirençli Yanıt Mekanizması** kullanır.

#### 2.4.1. Yer Tutucu (Placeholder) Mekanizması ve Yedek Koltuk Devri
Geçerli çözüm sayısı `GetAdamEffectiveThreshold(nHeight, nTimeElapsed, nActiveMasternodes)` ile belirlenen etkin $T$ eşik değerini (`GetAdamThreshold(nHeight, nActiveMasternodes)` başlangıç değeri: bootstrap `< nAdamThresholdBootstrapLimit`, yani Mainnet'te `50.000`, Testnet'te `100.000`, Regtest'te `1.000`. bloğun altında yalnızca aktif MN `< 8` iken `5`, Model D + `UPGRADE_HARDENING_V4` altında `nActiveMasternodes >= 8` oluştuğu anda doğrudan **`8`**, sonrasında Mainnet/Regtest'te Dengeli Model D altında **`8`-de-`15`** [`nAdamThresholdModelD = 8`, `ADAM_MODELD_MAX_CONSENSUS_THRESHOLD = 8`; Model D öncesi `7`-de-`11`] ve Testnet'te `3`) karşıladığı sürece blok şablonu başarıyla oluşturulur. Normal blok penceresi içinde ($t < 60\text{ sn}$) çözümünü ulaştıramayan onaylayıcıların `vAdamSolutions` dizisindeki yerleri, Koordinatör tarafından boş bayt vektörleri ile doldurulur:

$$
\text{vAdamSolutions}[i] = \text{std::vector}{<}\text{unsigned char}{>}\text{()}
$$

Blok üretimi $t \ge 60\text{ sn}$ (`ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS = 60`, `30 sn`'lik dilimlerle ilerler) gecikirse, `vAdamMiners` içindeki sessiz birincil koltuklar bloğun kendi `CCoinsViewCache* pView` görünümüne göre doğrulanarak (`ResolveAdamCommitteeForTime`, `ValidateAdamCommitteeForTime`) katı sıra düzeniyle yalnızca **aynı kulvardaki yedek doğrulayıcılara** (`MN -> MN`, `Coin-Lock -> Coin-Lock`, `Open PoW -> Open PoW`) devredilebilir. Blok $t \ge 120\text{ sn}$ (`ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS = 120`) anında hâlâ takılı kalmışsa, gereken eşik her `60 sn`'de bir `1` azaltılarak Model D altında **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8`** alt sınırına (`> 7` MN-dışı koltuk [`2 Coin-Lock + 5 Açık PoW`]; bootstrap sonrasında veya aktif MN $\ge 8$ iken en az 1 Aktif Masternode katılımını zorunlu kılar ve `UPGRADE_HARDENING_V4` ile bootstrap döneminde dahi doğrudan uygulanır; erken bootstrap aşamasında aktif MN $< 8$ iken `ADAM_MIN_RELAXED_THRESHOLD_BOOTSTRAP = 3`; Testnet bootstrap sonrası taban ise `3` olarak kalır), Model D öncesinde ise `ADAM_MIN_RELAXED_THRESHOLD = 5` alt sınırına (`> 4` MN-dışı koltuk, aktif MN $< 7$ bootstrap durumunda `3`) kadar gevşetilir. Bu sayede `vAdamMiners` ve `vAdamSolutions` arasındaki konumsal eşleşme korunurken ağır kesintilerde blok kurtarma garanti edilir.

#### 2.4.2. Doğrulama Mantığı
Doğrulama yapan düğümler, `CheckBlock()` fonksiyonunda şu adımları izler:
1. `vAdamSolutions` boyutunun `vAdamMiners` boyutu ile eşleştiğini ve `vAdamMiners` dizisinin bloğun geçen süresine göre `ValidateAdamCommitteeForTime(..., pView)` kurallarına uyduğunu doğrular.
2. `vAdamSolutions` elemanları üzerinde döngü çalıştırır. Boş vektörler yer tutucu olarak işaretlenip doğrulamadan muaf tutulur. Boş olmayan çözümler için kısmi iş kanıtı özetini hesaplar, imza ve zorluk derecesini denetler:
   * **Sürüm 11**:

     $$\text{PuzzleHash} = \text{CalculateAdamPuzzleHash}\left(\text{algoIndex}, \text{Challenge}\right)$$

     burada $\text{algoIndex} = \text{kUniformAlgos}[\text{Hash}(\text{Seed}_H \mathbin{\Vert} \text{MinerPubKey}_i) \pmod{17}]$ ve $\text{Challenge} = \text{Seed}_H \mathbin{\Vert} \text{MinerPubKey}_i \mathbin{\Vert} \text{Nonce}_i$ şeklindedir.
   * **Sürüm 12**:

     $$\text{PuzzleHash} = \text{algo1}\left( (\text{minerIdx} + 1) \times \text{algo2}\left( (\text{minerIdx} + 1) \times \text{algo3}(\text{Challenge}) \right) \right) \pmod{2^{256}}$$

     burada $\text{algo1}$, $\text{algo2}$ ve $\text{algo3}$ algoritmaları $\text{GetAdam3PermutationAlgos}(\text{hashPrevBlock}, \text{MinerPubKey}_i)$ ile elde edilir ve $\text{Challenge} = \text{Seed}_H \mathbin{\Vert} \text{MinerPubKey}_i \mathbin{\Vert} \text{Nonce}_i$ şeklindedir.
3. Başarıyla doğrulanan boş olmayan toplam çözüm sayısının etkin $T$ eşiğine eşit veya büyük olduğunu onaylar.

#### 2.4.3. Güvenlik İspatları
* **Eşik Atlama Koruması**: Boş yer tutucuların imza veya zorluk doğrulama adımlarını geçmesi matematiksel olarak imkansızdır. Doğrulama motoru bunları geçersiz kanıt olarak değerlendirir. Ağın termodinamik iş yapma zorunluluğu korunur, çünkü en az $T$ adet onaylayıcının geçerli ve yüksek zorlukta kanıt sunması şarttır.
* **Eşit Emek, Eşit Kazanç (`UPGRADE_FAIRNESS` ve `UPGRADE_LLMQ_RECEIPT`) ve %50 Otomatik Protokol Yakımı**: `UPGRADE_FAIRNESS` Dengeli Model D (`IsModelDActive`) kapsamında **Eşit Emek, Eşit Kazanç** ilkesi **%60**'lık Katılımcı Onaylayıcı Havuzundaki **15** koltuğun tamamına (MN, Coin-Lock, Fonlu PoW-Lock veya Ücretsiz Giriş farkı olmaksızın) eşit uygulanır: çözüm göndermeyen yer tutucu koltuklar (`vAdamSolutions[i].empty()`) **%0** alırken, geçerli 33 baytlık sıkıştırılmış PoW çözümü sunan her koltuk $i \in \lbrace 0, \dots, 14 \rbrace$ (birincil `vExpectedMiners[i]` veya $t \ge 60\text{ sn}$ yedeği) eşit `nPartSplitTotal / 15` (tam **`%4,00`** = Dönem 0'da `0,6324 KRISTA`, `15/15` çözüldüğünde sıfır artık satoshi; Model D öncesinde $i \in \lbrace 0, \dots, 10 \rbrace$ için `%75 / 11 ≈ %6,818`) koltuk payı alır. Benzer biçimde `UPGRADE_LLMQ_RECEIPT` (`v2.1.1.0`, Mainnet `202` / Testnet & Regtest `201`) altında `%10` LLMQ havuzu **1-blok gecikmeyle yalnızca `txPayee` içindeki hash-taahhütlü `"KTLQ"` `OP_RETURN` kurul makbuzunda (`99 B` `CQuorumSignature`) yer alan imzacılara** ödenir (diskte `block(H-1)` okumadan tanık dövülebilirliğini ortadan kaldırır; Seçenek `1A` altında **sıfır** LLMQ PoSe cezası uygulanırken `-5` iyileşme başlık-taahhütlü katılım üzerinden işler ve yedek ikamesiyle devre dışı kalan sessiz birincil ADAM komite üyeleri ile kaçırılan birincil koordinatör `+5` PoSe cezası alır); eksik veya imzasız paylar (`nUnclaimedPartSplit`) **%50 Otomatik Protokol Yakımına (`nExpectedBurn = nUnclaimedPartSplit / 2`)** ve **%50 Geliştirici Hazinesine** aktarılır. Sessiz bir birincil koltuk meşru bir yedek onaylayıcı ile kurtarıldığında Koordinatör `%20` blok üreticisi ödülünü (PoW'da `%20 + nFees`; PoS'ta `%3` Koordinatör + `%17` Staker + `%100` `nFees`; Model D öncesinde `%25` / `%5 + %20`) kesintisiz olarak korur; birincil koltuklar ve kurul imzacıları ise (1) `3.000 ms` ADAM / `1.000 ms` LLMQ toplama pencereleri + `chainActive.Tip()` için gecikmiş `QUORUMSIGSHARE` kabulü, (2) birincil Koordinatörün münhasırlık penceresinin $t = 45\text{ sn}$'de sona ermesi, (3) deterministik aynı kulvar yedek sıra düzeni (Model D'de `m >= 15`; Model D öncesinde `m = 11..16`) ve (4) aktif LLMQ'nun (`qblockprop`) $t \ge 60\text{ sn}$ sonrasında yerel önbellekte geçerli çözümü bulunan birincil koltuk değişimlerini veto etmesinin yanında `>= 5 sn` önbellekteki birincil çözüm ihmalini (`mapAdamSolutionFirstSeen`) ve `>= 5 sn` görülen `H-1` imzacısını dışlayan `"KTLQ"` makbuzunu (`>= 90 sn` blok boşluğunda devre dışı) veto etmesi sayesinde korunur. Dürüst bir koltuğu veya kurul imzacısını dışlamak Koordinatöre, Pasif Masternode kazananına veya diğer onaylayıcılara **sıfır maddi kazanç** sağladığından sansür teşviki ortadan kaldırılmıştır.

---

## 3. Akıllı Sözleşme Dili: MESCAL

**MESCAL (Minimalistically Envisioned Smart Contract Assembling Language)**, akıllı sözleşmelerin tanımlanması ve serileştirilmesi için geliştirilmiş JSON tabanlı bildirimsel (declarative) bir dildir.

### 3.1. Tasarım Felsefesi
Sadelik ve güvenlik odaklı bir yapıda tasarlanan MESCAL, doğrudan yığın tabanlı Bitcoin Script (`CScript`) bayt koduna derlenen bildirimsel bir paradigma benimser.
1. **Güvenlik**: Sadece blokzincir işlem kodlarıyla (opcodes) sınırlı, deterministik bir komut seti sunduğundan yeniden giriş (re-entrancy) açıklarını tamamen ortadan kaldırır.
2. **Gazsız Determinizm**: Döngü (loop) komutları barındırmadığından, sözleşmelerin çalışma süresi doğrusal ve öngörülebilirdir. Bu sayede karmaşık gaz tahmin mekanizmaları gereksiz kalır.
3. **Erişilebilirlik**: Sözleşmeler yapılandırılmış JSON dosyaları halinde tanımlandığından, istemci tarafındaki uygulamalar ve cüzdanlar tarafından kolayca okunabilir ve oluşturulabilir.

---

### 3.2. Gramer ve Resmi Sentaks (Syntax)
MESCAL akıllı sözleşmeleri belirli bir dil bilgisi (grammar) yapısına dayanır. Backus-Naur Formu (BNF) ile yazılmış sentaks şu şekildedir:

```bnf
<contract_file>      ::= "{" <declaration_list> "," <contract_def> "," <active_field> "}"
<declaration_list>   ::= <basic_declaration> | <condition_declaration> | <declaration_list> "," <declaration_list>
<basic_declaration>  ::= "\"basic\":" "{" <basic_definitions> "}"
<basic_definitions>  ::= <basic_entry> | <basic_definitions> "," <basic_entry>
<basic_entry>        ::= "\"" <identifier> "\":" "{" <role_def> "," <inputs_def> "}"
<role_def>           ::= "\"role\":" <opcode_string>
<inputs_def>         ::= "\"inputs\":" "[" <input_list> "]"
<input_list>         ::= <input_entry> | <input_list> "," <input_entry>
<input_entry>        ::= "{" "\"type\":" <type_string> "," "\"value\":" <value_string> "}"

<condition_declaration> ::= "\"condition\":" "{" <condition_definitions> "}"
<condition_definitions> ::= <condition_entry> | <condition_definitions> "," <condition_entry>
<condition_entry>       ::= "\"" <identifier> "\":" "{" "\"role\":" "\"if-condition\"" "," <exprs_def> "," <true_path> "," <false_path> "}"

<contract_def>       ::= "\"contract\":" "{" "\"" <identifier> "\":" "{" "\"actions\":" "[" <action_list> "]" "}" "}"
<action_list>        ::= <action_entry> | <action_list> "," <action_entry>
<action_entry>       ::= "{" "\"type\":" <type_string> "," "\"name\":" <value_string> "}"
<active_field>       ::= "\"active_contract\":" "\"" <identifier> "\""
```

---

### 3.3. Komut Haritalama ve Teknik Detaylar
Derleyici, JSON bileşenlerini şu ikili işlemlere dönüştürür:

* **`hash160`**: Girdi verisini yığına iter ve SHA256 ardından RIPEMD160 uygular; `"mode": "htlc-equal"` veya `"mode": "hash-equalverify"` (veya `"type": "hash160"`) kullanıldığında özet/HTLC ön-görüntü doğrulaması üretir.  
  * *CScript Karşılığı*: `<input> OP_HASH160` (`"htlc-equal"` modunda `OP_HASH160 <20-bayt-hash> OP_EQUAL`, `"hash-equalverify"` modunda `OP_HASH160 <20-bayt-hash> OP_EQUALVERIFY`)
* **`check-signature-verification`**: Bir açık anahtarı yığına iter ve kriptografik imza doğrulaması yapar.  
  * *CScript Karşılığı*: `<pubkey> OP_CHECKSIGVERIFY`
* **`equalverify-checksig`**: Standart P2PKH doğrulaması yürütür.  
  * *CScript Karşılığı*: `OP_DUP OP_HASH160 <pubkeyhash> OP_EQUALVERIFY OP_CHECKSIG`
* **`multi-signature`**: Çoklu imza değerlendirmesi yapar.  
  * *CScript Karşılığı*: `<m> <pubkeys...> <n> OP_CHECKMULTISIG`
* **`lock-time`**: İşaretsiz 32-bit zaman veya blok yüksekliği kısıtlamalarını denetler (`ParseValidatedLockTime`, `0..4294967295`).  
  * *CScript Karşılığı*: `<locktime> OP_CHECKLOCKTIMEVERIFY OP_DROP`
* **`number`, `add`, `sub`, `bool-and`, `bool-or`, `num-equal`, `greater-than`, `drop`**: Yığın aritmetik ve mantıksal temel işlemleri (`<int64_t>`, `OP_ADD`, `OP_SUB`, `OP_BOOLAND`, `OP_BOOLOR`, `OP_NUMEQUAL`, `OP_GREATERTHAN`, `OP_DROP`).
* **`coin-lock-miner` & `pow-miner`**: Madenci kimliğini, isteğe bağlı PoW zorluk/nonce kanıtını, CLTV zaman kilidini ve P2PKH harcama kurallarını içeren özel ADAM madenci kayıt betikleri.

---

### 3.4. Çalışma Güvenliği İspatı
$C$, sonlu sayıda yığın komutundan oluşan derlenmiş bir MESCAL sözleşmesi olsun: $I_1, I_2, \ldots, I_k$.
1. **Döngüsüz Çalışma**: Dil bilgisi kurallarında döngü (loop) ya da atlama (jump) komutları yer almaz. Dolayısıyla, kontrol akış grafiği (Control Flow Graph - CFG) yönlü asiklik bir grafiktir (Directed Acyclic Graph - DAG).
2. **Doğrusal Zaman Karmaşıklığı**: Sözleşmenin maksimum çalışma süresi komut sayısıyla doğrudan sınırlıdır:
   
   $$E_{\text{max}} = O(k)$$
   
   Burada $k$ değeri, JSON içindeki actions dizisinin boyutuna eşittir.
3. **Sonlanma Garantisi**: $E_{\text{max}}$ değeri sonlu ve doğrusal olduğu için her MESCAL sözleşmesi kesin bir adımda sonlanmak zorundadır. Bu durum sonsuz döngü (infinite loop) ve kaynak tüketim saldırılarını tamamen engeller.
4. **Gazsız Çalışma**: Çalışma süresinin sonlu olduğu derleme aşamasında doğrulanabildiği için ağda karmaşık gaz hesaplama mekanizmaları barındırmaya gerek duyulmaz.

---

### 3.5. Örnek Şablon: Ölü Adam Anahtarı (Miras)
Belirli bir süre boyunca sahibinin anahtarı kullanılmadığında fonların otomatik olarak varise aktarılmasını sağlar, sahibi ise fonlara her an erişebilir:

* *CScript Karşılığı*:  
  `<heir-pubkey> OP_CHECKSIGVERIFY OP_IF <expiry> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_ELSE <owner-pubkey> OP_CHECKSIGVERIFY OP_ENDIF`

```json
{
  "basic": {
    "Heir-Sig": {
      "role": "check-signature-verification",
      "inputs": [{ "name": "Pubkey", "type": "pubkey", "value": "02ee1fb8..." }]
    },
    "Lock-Time": {
      "role": "lock-time",
      "inputs": [{ "name": "Lock-Until", "type": "height", "value": 1780718400 }]
    },
    "Owner-Sig": {
      "role": "check-signature-verification",
      "inputs": [{ "name": "Pubkey", "type": "pubkey", "value": "03ee1fb8..." }]
    }
  },
  "condition": {
    "Inheritance-Condition": {
      "role": "if-condition",
      "expressions": [{ "type": "basic", "name": "Heir-Sig" }],
      "true": [{ "type": "basic", "name": "Lock-Time" }],
      "false": [{ "type": "basic", "name": "Owner-Sig" }]
    }
  },
  "contract": {
    "Inheritance-Switch": {
      "actions": [{ "type": "condition", "name": "Inheritance-Condition" }]
    }
  },
  "active_contract": "Inheritance-Switch"
}
```

### 3.6. Yerel SegWit (`BIP-141`) ve Taproot (`P2TR`, BIP-340/341/342) Entegrasyonu
KristaTech, **Yerel Tanık (Native Witness) Taproot** (`OP_1 <32-bayt Q_x>`, Bech32 v0 `kt1q...` ve Bech32m v1 `kt1p...`) ile birlikte tam BIP-141/143/144/173/350 **Ayrılmış Tanık (`UPGRADE_SEGWIT = 1`)** desteğini etkinleştirir. MESCAL harcama politikaları, yerleşik `compilemescaltotaproot` RPC komutu aracılığıyla doğrudan yerel Taproot betik-yolu yapraklarına derlenir (`multi-signature` rolleri BIP-342 `OP_CHECKSIG` / `OP_CHECKSIGADD` zincirlerine derlenir ve hem 32 bayt x-only BIP-340 Schnorr hem 33/65 bayt ECDSA anahtarlarını destekler). Tüm SegWit ve Taproot tanık verileri zorunlu boş `scriptSig` ile `CTxIn::scriptWitness` alanında taşınır (bozulabilirliği kapalı `txid`, `wtxid` blok tanık taahhütü ve tanık ağırlığı indirimi sağlanır); yürütülmeyen dallar Bech32m P2TR taahhütlerinin arkasında gizli kalır.
* **Derleme (Compilation)**: Derleme süreci, sözleşme JSON verisini ve bir `internal_pubkey` genel anahtarını alarak bir betik ağacı oluşturur. Çıktı olarak P2TR `address` adresini, `scriptPubKey` kilit betiğini, `leafScript` bayt kodunu ve 33 baytlık `controlBlock` verisini üretir.
* **Yürütüm (Execution)**: Çıktıyı harcamak için işlem girdisinin `scriptWitness` yığını sırasıyla çalışma argümanlarını, `leafScript` ve `controlBlock` verilerini içermeli ve `scriptSig` alanı kesinlikle boş bırakılmalıdır (eski `scriptSig` tabanlı Taproot harcamaları `SCRIPT_ERR_WITNESS_MALLEATED` ile reddedilir). Blokzincir üzerinde yalnızca fiilen yürütülen yaprak betik (leaf script) açığa çıkarılacağı için, kullanılmayan diğer koşul dalları (örneğin kurtarma veya zaman kilidi yolları) tamamen gizli kalır.

---

## 4. Ekosistem Tokenomisi

KristaTech, güvenlik teşviklerini korurken uzun vadeli arz kıtlığını destekleyen deflasyonist bir emisyon modeli uygular.

### 4.1. Temel Emisyon Parametreleri
* **Maksimum Arz Limit (Hard Cap)**: **210,000,000 KRISTA**
* **Ön Madencilik (Premine)**: **0 KRISTA** (tamamen adil dağıtım)
* **Hedef Blok Süresi**: 30 saniye (yılda yaklaşık 1.051.200 blok)
* **Teminat Gereksinimi**: 1. bloktan itibaren sabit **4,200 KRISTA**
* **Başlangıç Blok Ödülü (Blok 2 ve sonrası)**: **17 KRISTA** (Mainnet'te adil başlangıç için Blok 0 ve 1 `0 KRISTA` üretir; birleşik konsensüs/Model D aktivasyonu Blok `200` üzerinde başlarken Blok 5.000'e [~42 saat] kadar kümülatif üretim **84.983 KRISTA** / `79.034,19 KRISTA` net tutara ulaşarak yapay bootstrap basamakları olmadan **18,82 masternode** kapasitesi için yeterli likiditeyi sağlar).

---

### 4.2. Emisyon Azalma Modeli (Decay)
Ağın Bitcoin'deki gibi sert 4 yıllık yarılanma şoklarından kaçınması amacıyla, blok ödülleri Blok 2'den itibaren her 259.200 blokta bir **%2,15 oranında azaltılır**. Hedef blok süresinin 30 saniye olması nedeniyle, bu 259.200 blokluk süreç takvim zamanı olarak yaklaşık 90 güne (üç ayda bir) denk gelmektedir. $P$ periyodundaki blok ödülü şu şekilde hesaplanır:

$$\text{Reward}(P) = 17.0 \times (0.9785)^P$$

Burada:

$$P = \left\lfloor \frac{\text{Height} - 2}{259200} \right\rfloor$$

#### 4.2.1. Maksimum Arz Limiti ve Boşluk Rezervinin Matematiksel İspatı
Emisyon modelinin hiçbir zaman 210M KRISTA sınırını aşmayacağını kanıtlamak için, toplam arz değerini Blok 2'den itibaren başlayan sönümlenme periyotlarının sonsuz geometrik serisi toplamı olarak yazabiliriz. Maksimum dolaşım arzı $S_{\text{max}}$ olsun:

$$S_{\text{max}} = \sum_{P=0}^{\infty} \left( B_{\text{blocks}} \times R_0 \times (1 - d)^P \right)$$

Burada:
* $B_{\text{blocks}} = 259,200$ (azalma periyodundaki blok sayısı)
* $R_0 = 17.0 \text{ KRISTA}$ (Blok 2'den itibaren başlangıç ödülü)
* $d = 0.0215$ (decay oranı %2,15, çarpan değeri $1 - d = 0.9785$)

$0 < (1 - d) < 1$ koşulu sağlandığı için sonsuz terimli geometrik seri yakınsar:

$$\sum_{P=0}^{\infty} (0.9785)^P = \frac{1}{1 - 0.9785} = \frac{1}{0.0215} \approx 46.511628$$

Bu değerleri yerine yerleştirdiğimizde (`CMasternode::GetBlockValue` içindeki 128-bit tamsayı kesintisiyle uyumlu olarak):

$$S_{\text{max}} = 259,200 \times 17.0 \times \frac{1}{0.0215}$$

$$S_{\text{max}} = 4,406,400 \times 46.511628 \approx 204,948,837 \text{ KRISTA}$$

Maksimum arz limiti $S_{\text{max}}$ ile 210M hard cap sınırı arasındaki fark **Boşluk Rezervini** ($G_{\text{reserve}}$) oluşturur:

$$G_{\text{reserve}} = 210,000,000 - 204,948,837 = 5,051,163 \text{ KRISTA}$$

Bu **5.051.163 KRISTA (%2,41) Boşluk Rezervi**, blok ödüllerinin onlarca yıl boyunca aniden kesilmeden yumuşak bir şekilde sıfıra yaklaşmasını sağlar. Bu sayede ağın güvenlik bütçesi zamanla madencilik ödülünden işlem ücreti (fee) modeline sorunsuz olarak aktarılır.

```
Arz Doygunluk Grafiği:
[0] (Genesis) -> [17.07M] (1. Yıl) -> [32.71M] (2. Yıl) -> [72.25M] (5. Yıl) -> [119.03M] (10. Yıl) -> [204.95M] (Asimptot)
```

---

### 4.3. Seçenek A Model D İşbirlikçi Blok Ödülü Paylaşımı
Blok ödülleri, hem aktif mutabakat yürütümünü hem de Masternode ve korum altyapısını dengeli biçimde teşvik edecek şekilde bölünmüştür.

```
+---------------------------------------------------------------------------+
|              Seçenek A Model D Net Blok Ödül Havuzu (%100)                |
|         (Mainnet 200+ üzerinde; %7 Hazine sonrası %93 Net Havuz)         |
+-------------------------------------+-------------------------------------+
|     Pasif + Korum Havuzu (%20)      |    Aktif Kooperatif Havuzu (%80)    |
+------------------+------------------+------------------+------------------+
|     Pasif MN     |  LLMQ İmzacılar  |  Blok Üreticisi  | Eşit Doğrulayıcı |
|   Sırası (%10)   | 1-Blok Gec.(%10) |  Kazanan (%20)*  | 15 Koltuk (%60)  |
+------------------+------------------+------------------+------------------+
* PoW: %20 Koordinatör + %100 nFees | PoS: %17 Staker (+nFees) + %3 Koordinatör
  15 Eşit Doğrulayıcı Koltuğu (koltuk başı %4,00): 8 MN + 2 Coin-Lock + 5 Açık PoW
```

* **Klasik PoW Bootstrap (2 - 199. bloklar)**: İlk coin dağılımı ve başlangıç kazım gücü için net ödülün %100'ü (`Dönem 0'da 15,8100 KRISTA`) madenciye ödenir.
* **Seçenek A Model D ve Birleşik Yükseltme Aktivasyonu (Mainnet, Testnet ve Regtest üzerinde Blok 200+)**: `UPGRADE_ADAM`, `UPGRADE_POMBL`, `UPGRADE_MODELD` ve `UPGRADE_POS` aktivasyonlarının Blok 200'de birleşmesiyle (`nStakeMinDepthV2`: Mainnet'te `600` blok -> Blok 2+ coinbase çıktıları Blok `601+` itibarıyla stake edebilir; Testnet'te `30` blok), `%93` net blok havuzu (`Dönem 0'da 15,8100 KRISTA`) üzerinde `%20 Pasif+LLMQ / %80 Aktif` paylaşımı zorunludur:
  1. **Pasif Masternode Payı (%10 — `1,5810 KRISTA`)**: VRF tohum modülüsü (`GetModelDPassiveMasternodePayee` içinde `seed.GetUint64(0) % vActiveMns.size()`) ile deterministik olarak seçilen Aktif Masternode'a ödenir (`UPGRADE_DIP3` altında `AppendDip3OrDirectPayment` aracılığıyla `dmn->state.scriptPayout` adresine ve varsa `nOperatorReward` bps payı `scriptOperatorPayout` adresine bölünür).
  2. **LLMQ İmzacı Odaklı Korum Payı (%10 — `1,5810 KRISTA`)**: `UPGRADE_FAIRNESS` + `UPGRADE_LLMQ_RECEIPT` (`v2.1.1.0`, Mainnet `202` / Testnet & Regtest `201`) altında `%10 / N` dilimleri (ör. `N=5` için kişi başı `%2,0` = `0,3162 KRISTA`) **1-blok gecikmeyle yalnızca `txPayee` içindeki hash-taahhütlü `"KTLQ"` `OP_RETURN` makbuzunda yer alan aktif LLMQ üyelerine** ödenir (artık satoshi yalnızca `N/N` imzalanırsa son imzacıya gider; Seçenek `1A` altında **sıfır** LLMQ PoSe cezası uygulanırken `-5` iyileşme başlık-taahhütlü katılım üzerinden işler ve yedek ikamesiyle devre dışı kalan sessiz birincil ADAM komite üyeleri ile kaçırılan birincil koordinatör `+5` PoSe cezası alır); imza atmayan üyelerin payları yakım (%50) + hazine (%50) havuzuna aktarılır.
  3. **Blok Üretici / Koordinatör Simetrisi (%20 — `3,1620 KRISTA`)**: PoW bloklarında Koordinatöre (`ADAM_FAIR_COORD_V5` `%55` Aktif MN tabanıyla seçilen; işlem ücretlerinin `nFees` %100'ü ile birlikte) ödenir; **`UPGRADE_FAIRNESS` altında PoS bloklarında ise `%17` Staker (`2,6877 KRISTA` + PoS işlem ücretlerinin `nFees` %100'ü) ve `%3` İmzacı Koordinatör (`0,4743 KRISTA`)** olarak simetrik paylaştırılır.
  4. **Eşit Katılımcı Onaylayıcı Payı (%60 — `9,4860 KRISTA`)**: Çözüm üreten tüm **`15` komite koltuğuna** (`8 MN + 2 Coin-Lock + 3 Fonlu PoW-Lock + 2 Kalıcı Ücretsiz Giriş 0 KRISTA`) kulvar farkı gözetilmeksizin **eşit (`nPartSplitTotal / 15 = %4,00` = Dönem 0'da `0,6324 KRISTA`, `15/15` çözüldüğünde sıfır artık satoshi)** dağıtılır (**Eşit Emek, Eşit Kazanç**). Aktif Masternode'lar `%10` pasif sıra, `%10` LLMQ ve `>= %55` Koordinatör VRF tabanına ek olarak `15` aktif koltuğun `8`'i (`%32`) için de yarışır. Çözülmeyen koltukların ve imzasız LLMQ dilimlerinin payları (`nUnclaimedPartSplit`) **%50 Otomatik Protokol Yakımına** (`KTburnCYcDjF1GsXa5k3tc3eZrVVbqefyWr`, `nMoneySupply` arzından saf deflasyon olarak kalıcı biçimde düşülür) ve **%50 Geliştirici Hazinesine** bölüştürülür.

#### 4.3.1. Hibrid Bloklarda Ödül Dinamikleri (PoW vs. PoS)
Blok türüne göre dağıtımlar şu şekilde işler:
* **PoW Blokları**: Koordinatör `%20 + nFees` (Dönem 0'da `3,1620 KRISTA + nFees`; Model D öncesinde `%25 + nFees`), çözüm üreten komite koltukları ise eşit biçimde `%60` (`9,4860 KRISTA`; Model D öncesinde `%75`) havuzunu paylaşır (`15` koltuk arasında koltuk başı `%4,00` = `0,6324 KRISTA`).
* **PoS Blokları**: `UPGRADE_FAIRNESS` ile imzacı Koordinatör `%3` (Dönem 0'da `0,4743 KRISTA`; Model D öncesi `%5`), blok bulan staker ise `%17` (Dönem 0'da `2,6877 KRISTA`; Model D öncesi `%20`) **artı PoS işlem ücretlerinin %100'ünü (`nFees`)** alır; `%60` (`%75` Model D öncesi) onaylayıcı payı yine çözüm sunan komite koltuklarına eşit dağıtılır (`15` koltuk arasında koltuk başı `%4,00`).

---

### 4.4. Geliştirici Hazinesi
Protokolün sürdürülebilir fonlanması için blok ödüllerinden doğrudan hazine kesintisi yapılır:
* **Geliştirici Hazinesi**: Blok 2'den itibaren tüm blok ödüllerinin **%7,0**'si doğrudan LLMQ yönetişimli Geliştirici Fon Adresine (`KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP`) aktarılır.

Bu kesinti ham blok değerinden doğrudan düşülür. Örneğin, Dönem 0'daki (Blok 2–259.201) `17 KRISTA` ödüllü bir blokta **1,19 KRISTA** (`%7,0`) geliştirici hazinesine aktarılır ve kalan **15,8100 KRISTA** (`%93,0` net havuz) aktif konsensüs kurallarına göre paylaşılır (Blok 2–199 arasında `%100` Madenci; Mainnet ve Testnet'te Blok 200'den itibaren Seçenek A Model D ile **`1,5810 KRISTA` [`%10`] Pasif MN + `1,5810 KRISTA` [`%10`] İmzacı-Odaklı LLMQ + `9,4860 KRISTA` [`%60`] Eşit Doğrulayıcılar [`0,6324 KRISTA × 15` koltuk, sıfır artık satoshi] + `3,1620 KRISTA` [`%20`] Blok Üreticisi [PoS'ta `2,6877 KRISTA` (`%17`) Staker + `0,4743 KRISTA` (`%3`) Koordinatör, artı `%100` `nFees`]**, boş koltuk/imzasız LLMQ payları ise `%50` Yakım / `%50` Hazine şeklinde).

---

## 5. Güvenlik ve Kriptografik Analiz

### 5.1. Sybil Saldırıları ve Çift Kulvarlı Kota İzolasyonu
Onaylayıcı seçimi veya bilet havuzunu ele geçirmeyi amaçlayan Sybil girişimleri sıkı ekonomik ve yapısal engellerle karşılaşır. Dengeli Model D (`UPGRADE_MODELD`) ile **Çift Kulvarlı Kota Seçimi (`ElectDualTrackValidators`)** kapsamında **15 komite koltuğu** **1. Kulvar (10 Teminatlı Koltuk: 8 Aktif Masternode [`4.200 KRISTA`] + 2 Coin-Lock [`250 KRISTA`], `static_assert(ADAM_MODELD_MASTERNODE_TRACK_QUOTA >= ADAM_MODELD_MAX_CONSENSUS_THRESHOLD)` ile korumalı)** ve **2. Kulvar (5 Açık PoW Koltuğu: 3 Fonlu `PoW-Lock` [`10 KRISTA`] + 2 Kalıcı Ücretsiz Giriş [`0 KRISTA` Zero-Coin PoW, `0` Koordinatör VRF ağırlığı])** olarak ayrılır ve **`UPGRADE_HARDENING_V4`** kapsamında her madenci kayıt çıktısı başına `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` eklemek zorundadır; yeni kayıtlı/rotasyonlu anahtarlar ise `ADAM_VRF_KEY_MATURITY = 100` blok olgunlaşır. Bir saldırgan **7 adet MN-dışı koltuğun tamamını** (`2 Coin-Lock + 5 Açık PoW`) ele geçirse dahi `7` sayısı hem Model D çoğunluk eşiğinin **`8` (`nAdamThresholdModelD = 8`, V4 altında `>= 8` aktif MN oluştuğu anda bootstrap döneminde dahi hemen zorunlu)** hem de zamana bağlı gevşetilmiş asgari eşik tabanının **`8` (`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8 > 7` MN-dışı koltuk)** kesin olarak altındadır; buna karşılık **8 Aktif Masternode koltuğu** (`8 >= 8`) tek başına kvorumu sağlar ve Koordinatör VRF seçiminde `4.200 : 250 : 10` kilitli sermaye ağırlıklarının yanında **`>= %55` Aktif MN tabanı (`ADAM_FAIR_COORD_V5`)** zorunlu tutulur. (`UPGRADE_MODELD` yüksekliğinin Blok 200 sonrasına ayarlandığı yedek yapılandırmalarda Model D öncesi dönem aynı mantıkla `11` koltuklu [`7 MN + 1 Coin-Lock + 3 Açık PoW`] izolasyonu uygular: `4` MN-dışı koltuk `< 5 = ADAM_MIN_RELAXED_THRESHOLD <= 7` ve `ADAM_FAIR_COORD_V4` `%75` MN tabanı.) Dolayısıyla MN-dışı Sybil kayıtları hiçbir koşulda blok üretimini durduramaz veya konsensüsü ele geçiremez; kvorum kontrolü için aktif Masternode teminat arzının büyük kısmını kilitlemek gerekir.

### 5.2. Ön Hesaplama ve Nothing-at-Stake Korumaları
* **Ön Hesaplama**: Geçici BLS anahtarları kalıcı kimlik anahtarından ve önceki blok özetinden deterministik olarak türetildiği için, onaylayıcılar bilet değerlerini önceden hesaplayarak piyangoyu manipüle edemez.
* **Nothing-at-Stake**: PoS ağlarında çift imzalama maliyetsizdir. KristaTech üzerinde rakip çatallarda (forks) oy kullanmak, en az $T$ adet onaylayıcı koltuğunda fiziksel çoklu-algoritmalı PoW bulmacalarını çözmeyi gerektirir. Bu durum saldırgana reel bir donanım/enerji maliyeti yükler.

### 5.3. Çift Blok İmzası
Blok yüksekliği $\ge 200$ (Cooperative PoS) olan bloklarda güvenlik iki farklı kriptografik imza ile kesin bir şekilde sağlanır:

> [!IMPORTANT]
> **Tek İmzalı PoS Bloğu Yasaktır:** PoS blokları ağı tek imzalı bir konsensüs modeline geçirmez. Konsensüsün ele geçirilmesini veya doğrulamaların atlatılmasını önlemek amacıyla her PoS bloğunun her iki imzayı da taşıması zorunludur. Tek imzalı (geçici ya da kalıcı) bloklar, doğrulama yapan düğümler tarafından hiçbir koşulda kabul edilmez ve anında reddedilir.

1. **ADAM Koordinatör İmzası (`vAdamCoordinatorSig`)**: Seçilen onaylayıcı kümesinin ve oylama turlarının başarıyla tamamlandığını doğrular.
2. **Staker Blok İmzası (`vchBlockSig`)**: Blokta bulunan işlemlerin stakleyen UTXO özel anahtarıyla kilitlenmesini sağlar.

Doğrulama yapan tüm düğümler her iki imzanın da geçerliliğini şart koştuğu için ağ, geçmişi yeniden yazma veya mutabakatı ele geçirme girişimlerine karşı koruma altındadır.

---

## 6. Sonuç

KristaTech blokzincir protokolü, geleneksel ağların kısıtlamalarını aşan işbirlikçi bir konsensüs tasarımı sunmaktadır. Onaylayıcı seçimi (ADAM) ile blok önerme (PoBLS) süreçlerinin ayrılması sayesinde ağda önerici anonimliği sağlanmış, Sybil saldırıları engellenmiş ve hedefli DDoS tehditleri bertaraf edilmiştir. Korum dirençli yer tutucu mekanizması zincir canlılığını (liveness) korurken, bildirimsel MESCAL dili güvenli ve gaz ücreti karmaşasından uzak bir akıllı sözleşme ortamı sunar. %2,15 azalma oranına sahip 210 Milyonluk emisyon modeli ve Model D İşbirlikçi Paylaşımı ile desteklenen KristaTech; madenciler, paydaşlar ve masternode işletmecileri için dengeli bir teşvik yapısı kurarak sürdürülebilir bir blokzincir platformu sağlamaktadır.

---

## 7. Referanslar

1. Nakamoto, S. (2008). "Bitcoin: A Peer-to-Peer Electronic Cash System."
2. Micali, S., Rabin, M., & Vadhan, S. (1999). "Verifiable Random Functions." *Proceedings of the 40th Annual Symposium on Foundations of Computer Science (FOCS)*.
3. Wood, G. (2014). "Ethereum: A Secure Decentralised Generalised Transaction Ledger."
4. Boneh, D., Gentry, C., Lynn, B., & Shacham, H. (2003). "Aggregate and Verifiable Signatures from Bilinear Maps." *Journal of Cryptology*.
5. Maymounkov, P., & Mazieres, D. (2002). "Kademlia: A Peer-to-Peer Information System Based on the XOR Metric." *International Workshop on Peer-to-Peer Systems*.
