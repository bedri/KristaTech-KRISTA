# KristaTech (KRISTA) Teknik Whitepaper
## Proof-of-BLS (PoBLS) Önerici Seçimi, Korum Dirençli İşbirlikçi Hibrid Mutabakat ve JSON Tabanlı Bildirimsel Akıllı Sözleşmeler (MESCAL) ile Güçlendirilmiş Blokzincir Protokolü

**Özet**  
Bu çalışma, mutabakat merkeziyeti, blok liderlerini hedef alan Hizmet Dışı Bırakma (DoS) saldırıları ve geleneksel sanal makinelerin mimari karmaşıklıklarını çözmek üzere tasarlanan KristaTech (KRISTA) blokzincir protokolünü (`v2.6.0.0` / `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) tanıtmaktadır. KristaTech, onaylayıcı madenci komitesinin seçimini blok teklif etme (proposing) ve kesinlik (finality) süreçlerinden ayıran çok katmanlı bir konsensüs mimarisi uygulamaktadır. Seçim katmanı olan **ADAM (A Decentralized Approach Model)**, Doğrulanabilir Rastgele Fonksiyon (VRF) tabanlı döngüsel tohumlar kullanarak blok yüksekliği başına `10` adet MN-dışı madenci (`5` Coin-Lock + `5` Ücretsiz Giriş / Free Entry) ile Aktif Masternode havuzundan `1` adet PoBLS Koordinatörünü deterministik olarak seçer (**KTIP-0016 katı 3 katmanlı rol ayrımı**: `0 -> 250 -> 4.200 KRISTA`; **KTIP-0013 Rev 3** ile hem tek sahipli `v2` hem emanetsiz `OP_CTV + MuSig2 + Anında N-de-N Ortak Çıkış (Coop Exit)` paylaşımlı `v3` Taproot Masternode'lar ve `sharedmn_offers.dat` kalıcılıklı P2P `shmnoffer`/`shmnjoin`/`shmnocancel` pazarı desteklenir). Blok önerme katmanı olan **Proof of BLS (PoBLS)** ise birincil Koordinatörün `45 sn` içinde blok üretmemesi durumunda Aktif Masternode'lar arasından XOR mesafe sıralamasıyla dinamik bir yedek devir mekanizması, **Birleşik Koordinatör PoS Müzayedesi (`ThreadPoSCoordAuction`, `800 ms` varsayılan pencere)** ve **En İyi Çekirdek UTXO Seçimi (`256`'lık tarama, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2500` ms)** çalıştırarak ön hesaplama (pre-computation) ve lider hedefli DoS saldırılarına karşı tam koruma sağlar. Çevrimdışı madenciler veya ağ bölünmeleri durumunda canlılığın (liveness) korunabilmesi için, dinamik bir eşik değeriyle (`5` $\to$ `3`) doğrulanan boş vektör yer tutucu (`std::vector<unsigned char>()`) mekanizması geliştirilmiştir. İşlem harcama politikaları, küresel değiştirilebilir durum içermeyen ve doğrudan sınırlı, döngüsüz Bitcoin tarzı `CScript` bayt koduna derlenen **durumsuz bir UTXO harcama politikası dili** olan JSON tabanlı **MESCAL (Minimalistically Envisioned Smart Contract Assembling Language)** ile tanımlanır; bu yapı durum tabanlı zafiyetleri ve gaz ücreti hesaplama karmaşıklıklarını tamamen ortadan kaldırır. Son olarak ağın sürdürülebilirliği; Blok 2'den itibaren **%2,15 üç aylık (~90 günlük) emisyon azalması (decay)**, Blok `1`'den itibaren aktif **KTIP-0015 `rewarddb` deterministik birikimli ödül defteri** (`4,20000000 KRISTA` Dönem 0 eşiği) ve Mainnet, Testnet ile Regtest'te Blok `200` üzerinde `UPGRADE_MODELD` ile etkinleşen **KTIP-0016 `45 / 35 / 20` Model D İşbirlikçi Paylaşım** modeli (3 konsolide `UpgradeIndex` epoğu altında `BASE_NETWORK` + `UPGRADE_MODELD` + `UPGRADE_TESTDUMMY`, zincir sıfırlaması olmadan) ile yönetilen **210 Milyon KRISTA** üst sınırı (hard cap) ile güvence altına alınmıştır. Bu ekonomik model; `%7` durumsuz `240` blokluk dönemlik temel hazine sonrasında kalan `%93` net blok havuzunu Masternode altyapısı (**`%45` taban**: `%10` Pasif MN + `M < 25` iken `M/25` oranında `%35`'e kademeli ölçeklenen 1-blok gecikmeli `"KTLQ"` imzacı odaklı LLMQ; paylaşımlı MN'lerde 5 ortağa kadar `rewarddb` içinde atomik bölüşüm), ADAM madenci komitesi (**`%35` taban** + `M < 25` erken-MN LLMQ fark aktarımı, `%0` ek enflasyonla `5` Coin-Lock + `5` Ücretsiz Giriş arasında koltuk başı eşit dağılım) ve blok üreticisi (**`%20`**: PoW'da `%20 + %100 nFees`, PoS + canlı öz-yenilemeli PoL [`1x–3x`] bloklarında simetrik biçimde `%17` Staker [`+ %100 nFees`] + `%3` Koordinatör) arasında adil bir şekilde dağıtır.

**Anahtar Kelimeler**: Mutabakat Protokolleri, Blokzincir Güvenliği, Kriptografik Piyango, Bildirimsel Akıllı Sözleşmeler, Tokenomi.

---

## 1. Giriş ve Arka Plan

Dağıtık mutabakat protokolleri, özünde Bizans Generalleri Problemini hasmane ve açık ağ ortamlarında çözmeyi amaçlar. Geleneksel İş Kanıtı (PoW) ve Pay Kanıtı (PoS) tasarımları ağ koordinasyonunu başarıyla sağlamış olsalar da, beraberlerinde kritik yapısal zayıflıklar getirmektedir:

1. **Konsensüs Merkeziyeti**: PoW ağlarında ölçek ekonomisi, hash gücünün sınırlı sayıda endüstriyel madencilik havuzunda toplanmasına yol açar. PoS ağlarında ise zenginlik birikimi ("zenginin daha da zenginleştiği" dinamikler), yüksek miktarda teminat tutan cüzdanların blok üretimini tekeline almasına neden olur.
2. **Lider Hedeflenebilirliği**: Bir sonraki blok üreticisinin önceden bilindiği veya tahmin edilebildiği protokollerde, saldırganlar bu düğümü hedef alan DDoS saldırıları düzenleyebilir veya işlemleri sansürlemesi için blok üreticisine baskı uygulayabilir.
3. **Blok Grinding (Öğütme) Saldırıları**: Blok başlığındaki veya işlemlerdeki verilerin değiştirilmesiyle sonraki lider seçimlerinde kullanılacak rastgelelik kaynağının manipüle edilebildiği sistemlerde, kötü niyetli aktörler blok öğüterek kendi seçilme olasılıklarını artırabilir.
4. **Akıllı Sözleşme Sadeliği**: Geleneksel sanal makineler, durum yönetimindeki karmaşıklık nedeniyle işlemlerde öngörülemeyen hatalara yol açabilir. Güvenli geçişleri garanti altına almak için daha sade ve öngörülebilir bir akıllı sözleşme dili gereklidir.

KristaTech, bu sorunları çözmek amacıyla çok katmanlı işbirlikçi bir konsensüs mimarisi sunar. Blok üretim sürecini deterministik bir madenci/koordinatör seçim katmanı (ADAM), öngörülemez bir önerici devir katmanı (PoBLS) ve BFT Masternode kesinlik katmanı (LLMQ) olarak ayırarak hem Sybil saldırılarına karşı direnç hem de DDoS koruması elde eder; ağ katmanında ise BIP-324 v2 şifreli P2P taşıma ve Sentry aktarım topolojisi ile güçlendirilir. Akıllı sözleşme yürütümü, sade ve deterministik çalışan **MESCAL** dili ile sınırlandırılarak blokzincir durum güvenliği korunur. Ekosistem, uzun vadeli sürdürülebilirliği destekleyen emisyon planıyla güvence altına alınmıştır.

---

## 2. Konsensüs Mimarisi

KristaTech'in merkezinde işbirlikçi bir mutabakat süreci yer alır. Blok yaşam döngüsü **Seçim Aşaması**, **Çözüm Aşaması** ve **Birleştirme Aşaması** olmak üzere üç aşamadan oluşur.

```
+-----------------------------------------------------------------------+
|                           ADAM Seçim Katmanı                          |
|   1. VRF Tohumu: Seed_H = Hash(Seed_{H-1} || VRFProof_{H-1})           |
|   2. Düğüm Sıralama: Rank_i = Hash(Seed_H || PubKey_i)                |
|   3. Seçim: 10 MN-Dışı Madenci (5 CL + 5 Free) | MN -> Koordinatör      |
+-----------------------------------++----------------------------------+
                                    ||
                                    \/
+-----------------------------------------------------------------------+
|                            PoBLS Önerici Katmanı                      |
|   1. Geçici BLS Anahtarı: (sk_i, pk_i)                                |
|   2. Bilet Üretimi: T_i = Hash(sk_i || pk_i || H)                     |
|   3. Bilet Mesafesi: D_i = |T_i XOR T_target|                         |
|   4. Yedek: 45 sn sonunda XOR sıralı Aktif MN devri ve LLMQ onayı     |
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
ADAM, ağın kimlik ve seçim katmanıdır. Tüm düğümlerin serbestçe yarışmasına izin vermek yerine (ki bu durum Sybil zafiyetlerine yol açar), her blok yüksekliği için deterministik olarak **10 adet MN-dışı Madenci** (`5` Coin-Lock + `5` Ücretsiz Giriş / Free Entry) ve Aktif Masternode havuzundan **1 adet PoBLS Koordinatörü** seçer (**KTIP-0016 katı 3 katmanlı rol ayrımı**).

#### 2.1.1. VRF Döngüsel Tohumları
Blok öğütme (grinding) saldırılarını engellemek amacıyla, seçim algoritmasında kullanılan rastgelelik Doğrulanabilir Rastgele Fonksiyon (VRF) ile üretilir. $H$ blok yüksekliğindeki seçim tohumu şu şekilde formüle edilir:

$$\text{Seed}_H = \text{Hash}\left(\text{Seed}_{H-1} \mathbin{\Vert} \text{VRFProof}_{H-1}\right)$$

Burada $H-1$ yüksekliğindeki Koordinatörün ürettiği VRF kanıtı ($\text{VRFProof}$), $H-2$ yüksekliğindeki tohum üzerinde üretilen deterministik imzadır: `BASE_NETWORK` (`ALWAYS_ACTIVE = 0`, Blok `1` kalıcı kuralları) kapsamında kayıtlı **KTDIP3** Masternode'lar (`protx`, `evodb`) doğrudan zincir üstü kayıtlı `blsPubKeyOperator` anahtarıyla kimlik doğrular (`SignBLSOperatorOnly` / `VerifyAdamOrDip3Signature`, boş `ecdsaSig`, `ProUpRegTx` operatör anahtar rotasyonları arasında `consensus.nProUpRegCooldownBlocks = 100` blok [`nOperatorKeyHeight`] bekleme süresi `bad-proupreg-cooldown` ile uygulanır). Kayıtlı MN-dışı madenciler (`250 KRISTA` Coin-Lock ve `0 KRISTA` Ücretsiz Giriş / Free Entry) ise zincir üstünde `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` sabitler (`VerifyAdamOrDip3Signature` yalnızca kayıtla sabitlenen BLS anahtarıyla imzalamayı zorunlu kılar). Yeni kayıt veya rotasyon yapılan anahtarlar, olgunlaşmış Koordinatör VRF önceliğine girmeden önce `ADAM_VRF_KEY_MATURITY = 100` blok olgunlaşma süresinden geçer (`SelectAdamNodes` birincil Koordinatörü `vrfMaturedKeys` içindeki olgunlaşmış Aktif Masternode'lar arasından `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` ile düzgün [uniform] biçimde seçer; hiç olgun MN yoksa tüm Aktif MN'lere, yalnızca `0` Aktif MN bulunan soğuk başlangıçta ise madenci havuzuna düşer). Bu yolların tamamı verilen tohum için tekil deterministik BLS12-381 imzası ürettiğinden, Koordinatör imza değerini manipüle ederek $H+1$ yüksekliğindeki seçimleri kendi lehine değiştiremez. Bu döngüsel tohum blok başlığında saklanır, böylece tarihsel rastgelelik verileri geriye dönük olarak denetlenebilir hale gelir.

#### 2.1.2. 3 Katmanlı Rol Ayrımı, Düğüm Sıralaması ve 10 Koltuklu Madenci Kotaları
Aktif aday havuzundaki ($P$) her düğüm $i$ için benzersiz bir puan sıralaması hesaplanır:

$$\text{Rank}_i = \text{Hash}\left(\text{Seed}_H \mathbin{\Vert} \text{PubKey}_i\right)$$

`v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) ile birlikte genesis hash, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` değerleri kesinlikle değiştirilmeden (sıfır zincir sıfırlaması) KTIP-0016 katı **3 katmanlı rol ayrımı (`0 -> 250 -> 4.200 KRISTA`)** ve **KTIP-0013 Rev 3 Emanetsiz Paylaşımlı Masternode'lar** uygulanır:
* **1. Katman — Masternode'lar (`4.200 KRISTA`, KTDIP3 `v2` & `v3`)**: `evodb` üzerinde `CDeterministicMNManager` (`ProRegTx` / `ProUpServTx` / `ProUpRegTx` / `ProUpRevTx`, Hot/Cold `blsPubKeyOperator` ayrımı ve harcanmamış `4.200 KRISTA` teminat) ile izlenir; tek sahipli `v2` P2PKH teminatlarının yanında **KTIP-0013** kapsamında `5`'e kadar bağımsız ortağın `OP_CTV` + `MuSig2` + `BIP-371/373` PSBT, **Anında N-de-N Ortak Çıkış (Coop Exit, `COOP_EXIT_SEQUENCE = 0xfffffffd`)** ve `<datadir>/sharedmn_offers.dat` (`KTSM` v1 ikili, atomik kayıt; Qt yerel taslakları `<datadir>/sharedmn_sessions/`) kalıcılıklı P2P **`shmnoffer`** (`MSG_SHMN_OFFER = 21`, `>= 71011`, `KTSMOFFER1:`, maks `1024 B`, ömür `600..86400 sn`, `DEFAULT_OFFER_CSV_LOCK = 8640`, `OFFER_MIN_FUNDS_CONFS = 15`, `MAX_OFFERS_IN_POOL = 256`, yenileme `600 sn`), **`shmnjoin`** (`MSG_SHMN_JOIN = 22`, `>= 71013`, `KTSMJOIN1:`, maks `768 B`, ilan başına `16`, havuz `512`, `>= 15` onaylı P2PKH/P2WPKH UTXO >= slot tutarı, yenileme `60 sn`) ve **`shmnocancel`** (`MSG_SHMN_OFFER_CANCEL = 23`, `>= 71013`, etki alanı `KRISTA_SHMN_CANCEL_V1`, maks `256 B`, havuz `512` mezar taşı `max(nCancelTime + 86400, offer.nExpiresAt)` anına dek saklanır) mesajlarıyla kurduğu Taproot (`kt1p...`) kasalarını, `14` `sharedmn` RPC alt komutunu (`src/rpc/sharedmn.cpp`), değişmez `vPayees` (`rewarddb` 128-bit pay dağılımı) ve tek taraflı `CSV` çıkışını destekler. `SelectAdamNodes` (`src/adam/adam_election.cpp`), `masternodeKeys` kümesini `minerPool`'dan kesin olarak çıkarır; Masternode'lar ADAM madenci komitesinde (`block.vAdamMiners`) veya yedek madenci listelerinde yer almaz. Bunun yerine yalnızca: (i) dinamik `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQ imzalama (`floor(2N/3)+1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`, 1-blok gecikmeli `"KTLQ"` makbuzu ile `%93` net havuzun **`%35`**'ine kadar yalnızca imzacılara; `M < 25` iken `%35 * max(1, M) / 25` erken-MN kademeli geçişi ile kullanılmayan pay 1:1 ADAM komitesine aktarılır), (ii) Pasif MN seçimi (net havuzun **`%10`**'u) ve (iii) PoBLS Koordinatörlüğü (`SHA256D(adamSeed || "ADAM_MN_COORD_V6")` üzerinden `ADAM_VRF_KEY_MATURITY = 100` blok olgunluktaki Aktif MN'lerden birincil seçim; `45 sn` sonra `>= 2` Aktif MN varken `GetAdamFallbackCoordinatorCandidates` üzerinden XOR sıralı yedek devir; PoS bloklarında **`%3`** Koordinatör payı) görevlerini yürütür.
* **2. Katman — Coin-Lock Madencileri (`250 KRISTA` CLTV, `5` Ayrılmış Koltuk)**: `ADAM_MODELD_MINERS_COUNT = 10` koltuklu ADAM madenci komitesinde **`5` ayrılmış koltuk (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`)** tahsis edilir (net havuzun **`%17,5`**'i = çözülen koltuk başı `%3,50` = Dönem 0'da `0,55335000 KRISTA`). Tüm girdilerin en az **`ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100` onaylı** olması (`bad-txns-coinlock-input-immature`), işlem başına en fazla **`1` Coin-Lock çıktısı**, blok başına en fazla **`ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1` Coin-Lock işlemi** ve Mainnet'te `2.880` blokluk (Model D sonrası Testnet/Regtest'te `100` blok) CLTV kilidi zorunludur.
* **3. Katman — Ücretsiz Giriş / Free Entry Madencileri (`0 KRISTA`, `5` Kalıcı İzinsiz Koltuk)**: `10` koltuklu ADAM madenci komitesinde **`5` kalıcı izinsiz koltuk (`ADAM_MODELD_FREE_TRACK_QUOTA = 5`)** tahsis edilir (net havuzun **`%17,5`**'si = çözülen koltuk başı `%3,50` = Dönem 0'da `0,55335000 KRISTA`). Blok `1`'den itibaren kalıcı olarak açıktır; `MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150` tekil anahtar tavanı, `ADAM_ZEROCOIN_POW_REG_PERIOD_V2 = 240` blok kiralama ömrü (Model D sonrası Testnet/Regtest'te `50` blok) ve **`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3 = 20` blokluk challenge tazelik penceresi** ile uyarlanabilir 7 katmanlı özyinelemeli **`HashX11KVS`** (`15–19` bit Mainnet [`0/15/35/70/110+` aktif anahtarda `+0..+4` ek bit], `12–16` bit Testnet, `8–12` bit Regtest) PoW çözer.
* **`10 KRISTA PoW-Lock` Kaldırıldı**: Ara katman olan `10 KRISTA` Fonlu `PoW-Lock` tamamen kaldırılmıştır; sıfırdan büyük (`nValue > 0`) tüm `MatchPoWLockRegistration` çıktıları `CheckTransaction`, `AcceptToMemoryPoolWorker`, `CheckBlock`, `ConnectBlock`, madenci, RPC ve Qt katmanlarında koşulsuz olarak **`"bad-txns-powlock-deprecated"`** hatasıyla reddedilir (`MatchPoWLockRegistration` yalnızca `0 KRISTA` Free Entry `IsZeroCoinPoWTransaction` kayıtları için korunur).

Tüm Coin-Lock ve Free Entry kayıt çıktılarının başına zorunlu **`<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP`** eklenmesi ve **`33` baytlık sıkıştırılmış pubkey** kullanılması şarttır; Free Entry PoW ön-görüntüleri `"SYBILV4"` etki alanı ile `Hash(challenge || blsPubKey)` olarak bağlanır ve blok-özeti anahtarlı **`adamregcache_v5`** içinde izlenir. `ElectDualTrackValidators` komiteyi `5` Coin-Lock + `5` Free Entry olarak seçerken, bir kulvardaki eksik koltukları **çift yönlü taşma (`Coin-Lock <-> Free Entry`)** ile diğer madenci kulvarından `10` koltuğa tamamlar. Çözüm sunan tüm madenci koltukları (`10` koltuk) kulvar farkı olmaksızın **eşit `%3,50` (`%35 / 10` = Dönem 0'da `0,55335000 KRISTA`, sıfır artık satoshi)** alır. Bootstrap (`nAdamBootstrapLimit = 2.500` Mainnet) sırasında Blok `1..199` klasik PoW coinbase anahtarları korunur; düğümler ayrıca **`3.000 ms` ADAM çözüm / `1.000 ms` LLMQ imza** bekleme pencerelerini ve **`17` tek-geçişli algoritmadan (`4.080` V12 permütasyon, `X11KVS` hariç)** oluşan blok bulmacalarını uygular.

Konsensüs doğrulaması (`GetAdamMinerPool`, `CheckBlock`) ve manuel `registerminer lock` komutu her blok yüksekliğinde `250 KRISTA` Coin-Lock kaydını kabul etmekle birlikte; otomatik cüzdan madenci kaydı (`setgenerate` üzerinden `AutoRegisterMiner` — `src/miner_autoreg.cpp`) Mainnet, Testnet ve Regtest üzerinde `200`. blok yüksekliğinin (`IsModelDActive`) altında Coin-Lock kaydını erteler; `200`. blok ve sonrasında ise cüzdan kendi mevcut `Coin-Lock` koltuğunu yeniliyorsa veya aktif/bekleyen `Coin-Lock` koltukları `5` koltuklu kotanın (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`) altındayken cüzdanda `>= 100` onaylı olgun `250 KRISTA` bakiye mevcutsa otomatik `Coin-Lock` seçer, aksi halde otomatik olarak `0 KRISTA` Ücretsiz Giriş (`HashX11KVS`) kaydını kullanır. Regtest üzerinde ise otomatik testleri kolaylaştırmak amacıyla havuz `0..19` arası 20 deterministik bootstrap genel anahtarını içerir.

#### 2.1.3. Konsolide `UpgradeIndex` (`3` Girdi) ve Deterministik Hibrit Aktivasyon (`v2.6.0.0`)
`v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) ağ yükseltme durum makinesini (`Consensus::UpgradeIndex` — `src/consensus/params.h`, `src/consensus/upgrades.cpp`) Mainnet/Testnet konsensüsünde sıfır sapma ve **sıfır zincir sıfırlaması** ile **`3` kanonik girdide** sürdürür (Mainnet `12165` acil canlılık ve `16600` LLMQ dönem içi devir yedeği dahil):

| `Consensus::UpgradeIndex` | Ad | Mainnet | Testnet | Regtest | Kapsanan Kurallar ve Anlambilim |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **`BASE_NETWORK`** | `"Base"` | `0` (`ALWAYS_ACTIVE`) | `0` (`ALWAYS_ACTIVE`) | `0` (`ALWAYS_ACTIVE`) | Temel ağ ve Blok `1` (`nHeight >= 1`) kalıcı kuralları: BIP-141/143/144/173/341/350 SegWit/Taproot (`NODE_WITNESS`, `wtxid` kompakt bloklar), `OP_CHECKTEMPLATEVERIFY` (`BIP-119`), `MuSig2` (`BIP-327`), `BIP-371/373` PSBT, **KTIP-0013 Rev 3 Emanetsiz Paylaşımlı Masternode'lar** (`CProRegTx`/`CProUpRegTx` v3 değişmez çoklu ödeme `rewarddb` payları, Anında N-de-N Coop Exit, P2P `shmnoffer`/`shmnjoin`/`shmnocancel` pazarı ve `sharedmn_offers.dat`), UTXO Hijyeni (`OP_RETURN <"KTBRN">` sıfır-UTXO yakımı, `240`-blokluk dönem temel hazinesi), Uyarlanabilir `HashX11KVS` Kayıt PoW (`20`-blok tazelik, `240`-blok kira, 150 tavan), KTDIP3 Deterministik Masternode'lar (`protx`, BLS12-381) ve KTIP-0015 `rewarddb`. |
| **`UPGRADE_MODELD`** | `"ModelD"` | `200` | `200` | `200` | Birleşik Blok-200 Hibrit Geçiş Epoku: `nVersion >= 12` `10`-koltuklu ADAM/PoMBL 3-permütasyon bulmacaları, `PoS/PoL` (`nStakeMinDepthV2 = 600` onay Mainnet $\to$ Blok `2+` coinbase çıktıları **`#602+`** itibarıyla stake edebilir; `30` Testnet), `BIP65` CLTV, Time Protocol v2 (`15 sn` slot hizalama, `14 sn` ileri sapma), P2PKH blok imzaları, PoBLS MN Koordinatör devri, `nAdamQuorumEnforcementHeight = 200` (`0` Testnet/Regtest), `nTreasuryGovernanceStartHeight = 200` (`100` Regtest) ve KTIP-0016 Model D (`45/35/20`) ekonomisi. 1-blok gecikmeli `"KTLQ"` LLMQ makbuzları `IsModelDActive(nHeight - 1)` ve `nPrevHeight > nAdamQuorumEnforcementHeight` kontrolleri üzerinden Mainnet'te **Blok `202+`** (Testnet/Regtest'te **`201+`**) yüksekliğinde etkinleşir. |
| **`UPGRADE_TESTDUMMY`** | `"Test_dummy"` | `-1` (`NO_ACTIVATION_HEIGHT`) | `-1` | `-1` | Standart test ve yükseltme çerçevesi yer tutucusu. |

*(Tarihsel Not: `v2.3.1.0` öncesi sürümlerde ayrı enum bayrakları olarak izlenen `UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM` ve `UPGRADE_POMBL` bayrakları kaldırılarak `BASE_NETWORK` ve `UPGRADE_MODELD` içinde birleştirilmiştir; güncel belirtimlerde aktif `UpgradeIndex` girdisi olarak yer almazlar.)*

Konsensüs yürütümü iki temiz aşama arasında deterministik olarak geçiş yapar:
* **Klasik PoW Bootstrap (`Blok 1–199`)**: `UPGRADE_MODELD` öncesi dönemde ağ kalıcı Blok-1 `BASE_NETWORK` kuralları altında klasik PoW ile ilk coin dağıtımını ve düğüm keşfini gerçekleştirir (`%7` temel hazine sonrası kalan `%93` net blok ödülünün `%100`'ü madenciye ödenir).
* **Birleşik Standart Mod (`UPGRADE_MODELD`, Blok `200+`, `nVersion >= 12`)**: Mainnet, Testnet ve Regtest üzerinde deterministik olarak **`200`**. blokta (`vUpgrades[Consensus::UPGRADE_MODELD].nActivationHeight = 200`) etkinleşir ve `nVersion < 12` bloklar `bad-version` hatasıyla reddedilir. Komite büyüklüğü `GetAdamMinersCount(nHeight)` ile sabit **`10`** (`ADAM_MODELD_MINERS_COUNT = 10`: `5` Coin-Lock + `5` Free Entry) olarak belirlenir; konsensüs çözüm eşiği `GetAdamThreshold(nHeight)` ise Mainnet ve Regtest üzerinde **`nAdamThresholdModelD = 5`**, Testnet üzerinde **`3`** geçerli çözümdür ($t \ge 120\text{ sn}$ sonrasında `60 sn`'de `1` gevşeyerek `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3` tabanına iner). Birincil Koordinatör `SelectAdamNodes` içinde `vrfMaturedKeys` (`ADAM_VRF_KEY_MATURITY = 100` blok) Aktif Masternode'lar arasından `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` ile seçilirken (`0` MN varsa madenci yedeğine düşer), `nAdamQuorumEnforcementHeight = 200` (Mainnet) üzerinde LLMQ `vQuorumSig` doğrulaması ve Mainnet'te **Blok `202+`** (Testnet/Regtest'te **`201+`**) itibarıyla 1-blok gecikmeli `"KTLQ"` makbuzları zorunlu tutulur.

#### 2.1.4. Bootstrap Güvenliği ve Başlangıç Zorluğu
Madenciliğin 1. bloktan itibaren halka açık olacağı ve birden fazla düğümün aynı anda kazı yapacağı ana ağın (mainnet) ilk açılış aşamasını (bootstrap) güvenli hale getirmek için, başlangıç PoW zorluk sınırı (`powLimit`) `~UINT256_ZERO >> 20` (genesis bloğunun `0x1e0ffff0` değerindeki `nBits` parametresine eşit olacak şekilde) olarak sıkılaştırılmıştır. Bu sayede ilk 199 bloğun mikrosaniyeler içinde aşırı hızlı kazılması engellenerek düğümlerin birbirleriyle kararlı P2P bağlantıları kurması ve blokları ağda sağlıklı bir şekilde yayması için yeterli zaman kazanılır. Bu durum, düğümlerin 199. blokta farklı hash değerlerine sahip olarak bölünmesi (fork split) ve 200. blokta korum (quorum) oluşturamayarak kilitlenmesi (deadlock) riskini tamamen ortadan kaldırır.

---

### 2.2. Proof of BLS (PoBLS) Konsensüsü
ADAM katmanı tarafından seçilen Aktif Masternode Koordinatörünün blok önerme sürecinde **Proof of BLS (PoBLS)** deterministik yedek devri ve BLS12-381 anahtar mekanizması çalıştırılır. Bu yapı önerici tekelleşmesini ve hedefli DoS saldırılarını engeller.

#### 2.2.1. Kavramsal Bilet Üretim Modeli ve BFT LLMQ Ölçeklemesi
Kavramsal PoBLS piyango modelinde (üretim kodundaki deterministik uygulama için bkz. Bölüm 2.2.4), her doğrulayıcı/Masternode $i$, $H$ yüksekliği için bir BLS12-381 anahtar çifti $(sk_i, pk_i)$ tutar ve bir piyango bileti $T_i$ üretir:

$$T_i = \text{Hash}(sk_i \parallel pk_i \parallel H)$$

Katılımcı, özel anahtarı ifşa etmeden sahipliğini kanıtlamak için yüksekliğe bağlı sınama özetini (veya kısmi bulmaca özetini) kendi BLS özel anahtarıyla imzalar:

$$\sigma_i = \text{Sign}_{sk_i}(Hash_{\text{prev}})$$

Bu bilgilerden oluşan imzalar ve blok önerileri ağdaki aktif **Long-Living Masternode Quorum (LLMQ)** yapısına iletilir (`src/llmq.cpp` içindeki `GetTargetQuorumSize`). Her LLMQ, doğrulanmış aktif KTDIP3 Masternode sayısına göre dinamik ölçeklenir (`<25` $\rightarrow$ `5`, `25–49` $\rightarrow$ `9`, `50–99` $\rightarrow$ `11`, `>=100` $\rightarrow$ `15` üye). `< 5` Aktif Masternode bulunan erken başlangıç veya kesinti dönemlerinde ise `ElectQuorumMembers` tüm gerçek Aktif Masternode'ları önce garanti eder ve yalnızca eksik korum koltuklarını Coin-Lock adaylarını en fazla **`LLMQ_FALLBACK_COIN_LOCK_CAP = 2`** ile sınırlayarak (`Bootstrap` / `Zero-Coin` adaylarıyla devam ederek) doldurur. `UPGRADE_MODELD` (Blok `200`) aktif olduğunda, `llmq::GetQuorumThreshold(N)` / `CQuorumSignature::Verify()` (`src/llmq.cpp`) içindeki korum imzası doğrulama eşiği tüm ağlarda (Mainnet, Testnet ve Regtest) katı bir BFT `2/3` süper çoğunluğudur (**`floor(2N/3) + 1`**: **`4-of-5`**, **`7-of-9`**, **`8-of-11`**, veya **`11-of-15`**); Model D aktivasyonu öncesinde (`Blok 1–199`) ise bootstrap sürecini kolaylaştırmak için korum imzası doğrulaması atlanır (0 imza şartı). Ayrıca Mainnet, Testnet veya Regtest üzerinde herhangi bir sabit kodlanmış (hardcoded) anahtar kimliği filtrelemesi veya yerel cüzdan kısıtlaması uygulanmaz, bu da tamamen merkeziyetsiz ve güven gerektirmeyen (trustless) bir ağ ortamı sağlar.

#### 2.2.2. XOR Mesafesi ile Yedek Koordinatör Sıralaması
Aktif döngüsel tohumdan ($\text{Seed}_H$) bir hedef özet ($T_{\text{target}}$) türetilir. PoBLS mekanizması, aday anahtarların biletleri ile hedef arasındaki XOR mesafesini hesaplar:

$$D_i = |T_i \oplus T_{\text{target}}|$$

Birincil Koordinatörün `45 sn` içinde blok yayınlamadığı durumlarda en küçük XOR mesafesine ($D_i$) sahip olgunlaşmış aday, bloğu önerme hakkını devralır. BLS anahtarları, grinding saldırılarını önlemek amacıyla düğümün kalıcı kimlik anahtarından deterministik olarak türetilir:

$$sk_i = \text{DeriveKey}(sk_{\text{node}})$$

Bu kural, her düğümün yalnızca tek bir kanonik BLS kimliği üretebilmesini sağlayarak bilet ön hesaplama ve anahtar öğütme (grinding) yarışını engeller. `llmq::GetActiveQuorum` fonksiyonu etkileşimli VSS/DKG olmaksızın **Deterministik Kurul BLS Çoklu İmza** komitelerini (`BuildDeterministicQuorum`) çalıştırır: Mainnet ve Testnet üzerinde `UPGRADE_MODELD` (Blok `200`) itibarıyla `fRotationActive` doğrudan etkinleşerek zincir üstü Masternode aktifliğini her blokta (`BuildDeterministicQuorum(nHeight)`) değerlendirir; Regtest'te ise `nHeight < 800` iken `10` blokluk dönem aralığı uygulanıp `800+` itibarıyla her blokta rotasyon yapılır.

#### 2.2.3. Metrik Uzay ve XOR Mesafe Analizi
XOR işlemi ($\oplus$), $L = 256$ uzunluğundaki ikili anahtarlar kümesi üzerinde $d(x, y) = x \oplus y$ şeklinde bir metrik uzay $(X, d)$ tanımlar. Bu metrik, bir metrik uzayın üç temel özelliğini karşılar:
1. **Ayırt Edilemezlerin Özdeşliği**: $d(x, y) = 0 \iff x \oplus y = 0 \iff x = y$
2. **Simetri**: $d(x, y) = x \oplus y = y \oplus x = d(y, x)$
3. **Üçgen Eşitsizliği**: $d(x, z) \le d(x, y) \oplus d(y, z)$ ki bu durum XOR uzayında daha güçlü bir ultra-metrik özelliği sağlar:
   
   $$d(x, z) \le \max(d(x, y), d(y, z))$$

Hedef tohum $T_{\text{target}}$ sözde rastgele ve düzgün dağılımlı olduğu, biletler $T_i$ de kriptografik olarak üretildiği için, elde edilen XOR mesafeleri $D_i$, $[0, 2^{256}-1]$ aralığında bağımsız ve düzgün dağılımlı rastgele değişkenler olarak davranır. Bu sayede yedek önerme sıralaması tüm olgunlaşmış adaylar arasında adil ($1/M$) dağılır.

#### 2.2.4. Üretim (Production) Kod Uygulaması (`src/adam/adam_election.cpp`, `src/llmq.cpp`, `src/crypto/bls.cpp`)
Üretim C++ konsensüs motoru, kavramsal PoBLS + ADAM matematiksel modelini zincir üstü deterministik yürütümle birebir birleştirir:
* **Deterministik BLS12-381 Anahtar Ayrımı, Çatal-Duyarlı Sabitleme ve Olgunluk (`DeriveBLSFromCKey` / `PinBLSPubKey` & KTDIP3)**: `BASE_NETWORK` (`ALWAYS_ACTIVE = 0`, Blok `1` kalıcı kuralları) kapsamında kayıtlı **KTDIP3** Masternode'lar (`protx` / `evodb`) soğuk sahip anahtarlarını (`pubKeyOwner`) sıcak operatör anahtarlarından (`blsPubKeyOperator`) kesin olarak ayırır, yalnızca operatör BLS imzasıyla (`SignBLSOperatorOnly` / `VerifyAdamOrDip3Signature`, boş `ecdsaSig`) doğrulanır ve `ProUpRegTx` operatör BLS anahtar rotasyonları arasında `consensus.nProUpRegCooldownBlocks = 100` blok (`nOperatorKeyHeight`) bekleme süresi (`bad-proupreg-cooldown`) uygular. MN-dışı her madenci (`250 KRISTA` Coin-Lock ve `0 KRISTA` Ücretsiz Giriş / Free Entry) ise düğümün `secp256k1` özel anahtarından deterministik bir BLS12-381 anahtar çifti $sk_i = \text{BLST}\underline{\hspace{0.4em}}\text{KeyGen}(sk_{\text{node}})$, $pk_i = g_1^{sk_i}$ türetir, kayıt çıktısının başına **`<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP`** ekler (`bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls`) ve `VerifyAdamOrDip3Signature` üzerinden yalnızca kayıtla sabitlenen BLS anahtarıyla imzalar (Free Entry PoW ön-görüntüleri `"SYBILV4"` etki alanıyla `Hash(challenge || blsPubKey)` olarak bağlanır ve `adamregcache_v5` içinde izlenir). Tüm katmanlarda yeni kayıtlı veya rotasyonlu anahtarlar olgunlaşmış Koordinatör VRF (`SelectAdamNodes` `vrfMaturedKeys`) veya PoBLS yedek önceliğine (`RankValidatorsByPoBLSDistance`) girmeden önce `ADAM_VRF_KEY_MATURITY = 100` blok (`src/adam.h`) bekler; böylece sıcak düğümde anahtar öğütme tamamen ortadan kalkar.
* **PoBLS Bileti ($T_i$), Hedef ($T_{\text{target}}$) ve XOR Metrik Mesafesi ($D_i = |T_i \oplus T_{\text{target}}|$)**: Aday bileti/özeti için $T_{\text{target}} = \text{SHA256D}(\text{Seed}_H \parallel H)$ (`ComputePoBLSTarget`) hedefine karşı `ComputePoBLSXORDistance` fonksiyonu $(\lbrace 0, 1 \rbrace^{256}, \oplus)$ uzayında $D_i = |T_i \oplus T_{\text{target}}|$ XOR mesafesini hesaplar (`ComputePoBLSTicket` / `ExtractPoBLSTicketFromSolution` ise imzalı kısmi çözümden $T_i = \text{SHA256D}(pk_i \parallel \sigma_i \parallel H)$ biletini türetir) ve `RankValidatorsByPoBLSDistance` aktif adayları (`ADAM_VRF_KEY_MATURITY = 100` blokla olgunlaşmış anahtarlara öncelik vererek) en küçük XOR mesafesine göre sıralar.
* **Dinamik BFT LLMQ ve O(1) Sıkıştırılmış BLS12-381 İmza Agregasyonu (`ElectQuorumMembers`, `BuildCompactQuorumSignature`, `CQuorumSignature::Verify`)**: Her $H$ yüksekliği için `evodb` / harcanmamış 4.200 KRISTA teminatı doğrulanmış aktif Masternode sayısı üzerinden `GetTargetQuorumSize` ile belirlenen $N \in \{5, 9, 11, 15\}$ üye $\text{SHA256D}(\text{Seed} \parallel \text{collateralOutpoint} \parallel \text{proTxHash})$ ile deterministik olarak seçilir (`< 5` MN varken `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` korumalı yedek tamamlanır). Korum üyeleri hedef özeti (`PROPOSEBLOCK` / `QUORUMSIGSHARE`) kayıtlı operatör BLS12-381 anahtarlarıyla (`blsPubKeyOperator`) imzalar ve `QUORUM_EQUIVOCATION_GUARD_SECS = 25` ile slot hizalı görünüm değişimi yerleşme süresini (`QUORUM_MIN_SLOT_SETTLE_SECS = 15`, `ComputeQuorumProposalSlot`, `H-7`, aynı slot/aynı koordinatör rakip blok reddi ve `rejectedBlocks` takibi) uygular. `llmq::GetQuorumThreshold(size_t N)` / `CQuorumSignature::Verify` katı BFT `2/3` süper çoğunluğunu (`floor(2N/3) + 1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`) denetler. `BuildCompactQuorumSignature` nihai kurul kanıtını kanonik `FORMAT_COMPACT_AGG_BLS = 0x02` (**sabit 99 bayt O(1)**: `1B biçim | 2B uint16_t nSignerMask | 96B CBLSSignature`) — ya da P2PK önyükleme blokları için `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03` — formatında kodlar ve `nSignerMask` bitmaskesinin işaret ettiği üyelerin birleştirilmiş `blsPubKey` açık anahtarlarıyla $e(g_1, \Sigma_{\text{agg}}) = e(PK_{\text{agg}}, H_2(\text{blockHash}))$ eşleşme denklemini doğrular.
* **Konsensüs Sinerjisi**:
  * **Sybil Koruması (ADAM)**: Rol ayrımı gereği LLMQ ve Koordinatörlük `4.200 KRISTA` teminatlı KTDIP3 Masternode'lara ayrılmıştır; `10`-koltuklu madenci komitesine katılım ise yalnızca `250 KRISTA` Coin-Lock (`5` koltuk) ve uyarlanabilir `HashX11KVS` `0 KRISTA` Ücretsiz Giriş (`5` koltuk) kayıtlı madencilerle sınırlandırılmıştır (`10 KRISTA` PoW-Lock kaldırılmıştır).
  * **DDoS Direnci (PoBLS XOR Sıralaması + En İyi Çekirdek PoS Müzayedesi)**: Birincil Koordinatör 45 saniye (`ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45`) içinde blok yayınlamazsa, blok önerme yetkisi her 30 saniyede bir (`FALLBACK_COORDINATOR_SLOT_SECS = 30`) `GetAdamFallbackCoordinatorCandidates` tarafından `>= 2` Aktif Masternode varken yalnızca Aktif Masternode'lar arasından (yalnızca `< 2` MN varsa MN-dışı madencilere düşerek) PoBLS XOR mesafesine ($D_i = |T_i \oplus T_{\text{target}}|$) göre sıralanan (`RankValidatorsByPoBLSDistance`) adaylar arasında deterministik olarak döner. PoS bloklarında **`CWallet::CreateCoinStake`** `256` UTXO'luk toplu tarama ile top `4` adayı `IsBetterPoSKernelScore` (`src/kernel.cpp`) üzerinden seçer; **`ThreadPoSCoordAuction`** (`src/adam/adam_pos_coord.cpp`) yerel ve uzak `POSCOORDREQ` (`32/15 sn` eş ve `64/15 sn` `/16` alt ağ hız sınırları) adaylarını `800 ms` (`-poscoordauctionms`, tavan `2.000 ms`, `MAX_CANDIDATES = 64`) müzayedede yarıştırır ve `ADAM_SLOT_PRIORITY_WINDOW_MS = 2.500` ms öncelik penceresini uygular.

---

### 2.3. Blok Başlığı Uzantıları ve Hashing Zinciri
`UPGRADE_MODELD` (Blok `200`) aktif olduğunda, blok başlığı yapısı konsensüs kanıtlarını saklayacak şekilde genişletilir:

| Alan | Tür | Açıklama |
| :--- | :--- | :--- |
| `vAdamMiners` | `std::vector<CPubKey>` | Seçilen `10` MN-dışı madencinin genel anahtarları. |
| `vAdamSolutions` | `std::vector<std::vector<unsigned char>>` | Kısmi çözümler (nonce + BLS imza). |
| `vAdamVRFProof` | `std::vector<unsigned char>` | Koordinatörün önceki tohuma ait VRF imzası. |
| `vAdamCoordinatorSig` | `std::vector<unsigned char>` | Koordinatörün nihai blok özetine ait imzası. |

#### 2.3.1. Durumsuz Hashing Zinciri
`CBlockHeader::GetHash()` (`src/primitives/block.cpp`) özetini harici zincir durumuna ihtiyaç duymadan hesaplamak için `nVersion >= 12` blok başlığı ($M = \text{size}(\text{vAdamMiners})$, Model D'de **`10`** madenci koltuğu) uzunluğunda ardışık Sürüm 12 **Standart 3-permütasyon Modu** hashing zincirinden geçirilir (Blok `1..199` klasik PoW başlıkları `nVersion < 4` ile `HashX11KVS` kullanır). Her $i \in \lbrace 0, \dots, M - 1 \rbrace$ raundu için:

1. Önceki blok özeti ve indeks bilgisi kullanılarak raunda özel bir özet üretilir:
   
   $$\text{roundHash}_i = \text{Hash}\left(\text{hashPrevBlock} \mathbin{\Vert} i\right)$$
   
2. İlk bayt $v_i = \text{roundHash}_i[0]$ değeri alınarak tek bir aralarında asal çarpan hesaplanır:
   
   $$m_i = v_i \mid 1 \quad (\text{eğer } m_i < 3 \text{ ise } m_i = 3)$$
   
3. Hashing raundu **Standart Mod (Sürüm 12)** üzerinden yürütülür (`17` tek-geçişli algoritma içinden `4.080` permütasyon):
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
Tüm madencilerin %100 katılımını zorunlu kılan mutabakat yapıları, tek bir düğümün çevrimdışı olması durumunda ağın durmasına neden olan canlılık (liveness) zafiyetine sahiptir. KristaTech, bu sorunu aşmak amacıyla **Yedek Madenci Koltuk Devri ($t \ge 60\text{ sn}$)** ve **Zamana Bağlı Eşik Gevşetme ($t \ge 120\text{ sn}$)** içeren **Korum Dirençli Yanıt Mekanizması** kullanır.

#### 2.4.1. Yer Tutucu (Placeholder) Mekanizması ve Yedek Koltuk Devri
Geçerli çözüm sayısı `GetAdamEffectiveThreshold(nHeight, nTimeElapsed)` ile belirlenen etkin $T$ eşik değerini (`GetAdamThreshold(nHeight)` başlangıç değeri: Mainnet ve Regtest üzerinde **`5`-de-`10`** [`nAdamThresholdModelD = 5`, `ADAM_MODELD_MINERS_COUNT = 10`: `5` Coin-Lock + `5` Free Entry] ve Testnet üzerinde **`3`-de-`10`**) karşıladığı sürece blok şablonu başarıyla oluşturulur. Normal blok penceresi içinde ($t < 60\text{ sn}$) çözümünü ulaştıramayan madencilerin `vAdamSolutions` dizisindeki yerleri, Koordinatör tarafından boş bayt vektörleri ile doldurulur:

$$
\text{vAdamSolutions}[i] = \text{std::vector}{<}\text{unsigned char}{>}\text{()}
$$

Blok üretimi $t \ge 60\text{ sn}$ (`ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS = 60`, `30 sn`'lik dilimlerle ilerler) gecikirse, `vAdamMiners` içindeki sessiz birincil koltuklar bloğun kendi `CCoinsViewCache* pView` görünümüne göre doğrulanarak (`ResolveAdamCommitteeForTime`, `ValidateAdamCommitteeForTime`) katı sıra düzeniyle yalnızca **aynı kulvardaki yedek madencilere** (`Coin-Lock -> Coin-Lock`, `Free Entry -> Free Entry`) devredilebilir. Blok $t \ge 120\text{ sn}$ (`ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS = 120`) anında hâlâ takılı kalmışsa, gereken eşik her `60 sn`'de bir (`ADAM_THRESHOLD_RELAXATION_SLOT_SECS = 60`) `1` azaltılarak **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`** alt sınırına (Testnet üzerinde zaten `3`) kadar gevşetilir. Bu sayede `vAdamMiners` ve `vAdamSolutions` arasındaki konumsal eşleşme korunurken ağır kesintilerde blok kurtarma garanti edilir.

#### 2.4.2. Doğrulama Mantığı
Doğrulama yapan düğümler, `CheckBlock()` ve `VerifyAdamSolution()` fonksiyonlarında şu adımları izler:
1. `vAdamSolutions` boyutunun `vAdamMiners` boyutu (`10` madenci koltuğu) ile eşleştiğini ve `vAdamMiners` dizisinin bloğun geçen süresine göre `ValidateAdamCommitteeForTime(..., pView)` kurallarına uyduğunu doğrular.
2. `vAdamSolutions` elemanları üzerinde döngü çalıştırır. Boş vektörler yer tutucu olarak işaretlenip doğrulamadan muaf tutulur. Boş olmayan her çözüm için Sürüm 12 3-permütasyonlu kısmi iş kanıtı özetini hesaplar, BLS12-381 imzasını ve zorluk derecesini (`bnTarget << 6`) denetler:

   $$\text{PuzzleHash} = \text{algo1}\left( (\text{minerIdx} + 1) \times \text{algo2}\left( (\text{minerIdx} + 1) \times \text{algo3}(\text{Challenge}) \right) \right) \pmod{2^{256}}$$

   burada $\text{algo1}$, $\text{algo2}$ ve $\text{algo3}$ algoritmaları $\text{GetAdam3PermutationAlgos}(\text{hashPrevBlock}, \text{MinerPubKey}_i)$ ile `17` tek-geçişli algoritmadan (`4.080` permütasyon) elde edilir ve $\text{Challenge} = \text{Seed}_H \mathbin{\Vert} \text{MinerPubKey}_i \mathbin{\Vert} \text{Nonce}_i$ şeklindedir.
3. Başarıyla doğrulanan boş olmayan toplam çözüm sayısının etkin $T$ eşiğine eşit veya büyük olduğunu onaylar.

#### 2.4.3. Güvenlik İspatları
* **Eşik Atlama Koruması**: Boş yer tutucuların imza veya zorluk doğrulama adımlarını geçmesi matematiksel olarak imkansızdır. Doğrulama motoru bunları geçersiz kanıt olarak değerlendirir. Ağın termodinamik iş yapma zorunluluğu korunur, çünkü en az $T$ adet madencinin geçerli ve yüksek zorlukta kanıt sunması şarttır; ayrıca blok her halükarda geçerli bir Aktif Masternode Koordinatör imzası ve `2/3` BFT LLMQ korum imzası taşımak zorundadır.
* **Eşit Emek, Eşit Kazanç (`KTIP-0016`), 1-Blok Gecikmeli `"KTLQ"` Makbuzları ve Güncel PoSe Kuralları**: Model D (`UPGRADE_MODELD`, Mainnet, Testnet ve Regtest üzerinde Blok `200`) kapsamında **Eşit Emek, Eşit Kazanç** ilkesi **`%35`**'lik ADAM Madenci Komitesi Havuzundaki **`10`** koltuğun tamamına (`5` Coin-Lock + `5` Ücretsiz Giriş / Free Entry) kulvar farkı olmaksızın eşit uygulanır: çözüm göndermeyen yer tutucu koltuklar (`vAdamSolutions[i].empty()`) **%0** alırken, geçerli 33 baytlık sıkıştırılmış PoW çözümü sunan her koltuk $i \in \lbrace 0, \dots, 9 \rbrace$ (birincil `vExpectedMiners[i]` veya $t \ge 60\text{ sn}$ aynı-kulvar yedeği) eşit `nPartSplitTotal / 10` (tam **`%3,50`** = Dönem 0'da `0,55335000 KRISTA`, `10/10` çözüldüğünde sıfır artık satoshi) koltuk payı alır ve bu kazanç **KTIP-0015 `rewarddb`** içinde birikir. Benzer biçimde **Mainnet'te Blok `202+`** (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`, Testnet/Regtest'te **`201+`**) itibarıyla **`%35` LLMQ havuzu 1-blok gecikmeyle yalnızca `txPayee` içindeki hash-taahhütlü `"KTLQ"` `OP_RETURN` kurul makbuzunda (`99 B` `CQuorumSignature`) yer alan imzacılara (`%35 / N`)** ödenir (diskte `block(H-1)` okumadan tanık dövülebilirliğini ortadan kaldırır). **Güncel zincir üstü PoSe puanlamasında (`src/evo/deterministicmns.cpp`)** Masternode'lar artık ADAM madenci koltuklarında yarışmadığı için `vAdamMiners` ikamesi MN PoSe puanını etkilemez: doğrulanmış `"KTLQ"` lag-1 LLMQ imzacıları (`vVerifiedLlmqSigners`) ile bloğu imzalayan aktif Koordinatör (`signingCoordKey`) **`-5` PoSe iyileşmesi** alırken, **`+5` PoSe cezası yalnızca zincir üstünde yedek devriyle değiştirilen kaçırılmış birincil Koordinatöre (`missedPrimaryCoordKey`)** uygulanır ve LLMQ imzalamayan üyelere **`0` PoSe cezası** kesilir (`nPoseReviveCooldownBlocks = 120` Mainnet / `12` Testnet & Regtest). Eksik madenci koltuklarının veya imzasız LLMQ dilimlerinin toplamı (`nUnclaimedPartSplit`) **%50 anlık sıfır-UTXO `OP_RETURN <"KTBRN">` Protokol Yakımına (`nExpectedBurn = nUnclaimedPartSplit / 2`)** ve **%50 `rewarddb` birikimli Geliştirici Hazinesine** aktarılır. Sessiz bir birincil madenci koltuğu meşru bir yedekle kurtarıldığında Koordinatör `%20` blok üreticisi ödülünü (PoW'da `%20 + nFees`; PoS'ta `%17` Staker + `%100` `nFees` ve `%3` `rewarddb` Koordinatör) kesintisiz olarak korur; birincil madenci koltukları ve LLMQ imzacıları ise (1) `3.000 ms` ADAM / `1.000 ms` LLMQ toplama pencereleri + `chainActive.Tip()` için gecikmiş `QUORUMSIGSHARE` kabulü, (2) birincil Koordinatörün münhasırlık penceresinin $t = 45\text{ sn}$'de sona ermesi, (3) deterministik aynı-kulvar (`Coin-Lock` / `Free Entry`) yedek sıra düzeni ve (4) aktif LLMQ'nun (`qblockprop`) $t \ge 60\text{ sn}$ sonrasında yerel önbellekte geçerli çözümü bulunan birincil koltuk ikamelerini veto etmesinin yanında `>= 5 sn` önbellekteki birincil çözüm ihmalini (`mapAdamSolutionFirstSeen`) ve `>= 5 sn` görülen `H-1` imzacısını dışlayan `"KTLQ"` makbuzunu (`>= 90 sn` blok boşluğunda devre dışı) veto etmesi sayesinde korunur. Dürüst bir koltuğu veya kurul imzacısını dışlamak Koordinatöre, Pasif Masternode kazananına veya diğer katılımcılara **sıfır maddi kazanç** sağladığından sansür teşviki ortadan kaldırılmıştır.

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
KristaTech, `BASE_NETWORK` (`ALWAYS_ACTIVE = 0`, Blok `1` kalıcı kuralları) kapsamında **Yerel Tanık (Native Witness) Taproot** (`OP_1 <32-bayt Q_x>`, Bech32 v0 `kt1q...` ve Bech32m v1 `kt1p...`) ile birlikte tam BIP-141/143/144/173/350 **Ayrılmış Tanık (SegWit)** (`NODE_WITNESS`, `wtxid` kompakt bloklar) desteğini etkinleştirir. MESCAL harcama politikaları, yerleşik `compilemescaltotaproot` RPC komutu aracılığıyla doğrudan yerel Taproot betik-yolu yapraklarına derlenir (`multi-signature` rolleri BIP-342 `OP_CHECKSIG` / `OP_CHECKSIGADD` zincirlerine derlenir ve hem 32 bayt x-only BIP-340 Schnorr hem 33/65 bayt ECDSA anahtarlarını destekler). Tüm SegWit ve Taproot tanık verileri zorunlu boş `scriptSig` ile `CTxIn::scriptWitness` alanında taşınır (bozulabilirliği kapalı `txid`, `wtxid` blok tanık taahhütü ve tanık ağırlığı indirimi sağlanır); yürütülmeyen dallar Bech32m P2TR taahhütlerinin arkasında gizli kalır.
* **Derleme (Compilation)**: Derleme süreci, sözleşme JSON verisini ve bir `internal_pubkey` genel anahtarını alarak bir betik ağacı oluşturur. Çıktı olarak P2TR `address` adresini, `scriptPubKey` kilit betiğini, `leafScript` bayt kodunu ve 33 baytlık `controlBlock` verisini üretir.
* **Yürütüm (Execution)**: Çıktıyı harcamak için işlem girdisinin `scriptWitness` yığını sırasıyla çalışma argümanlarını, `leafScript` ve `controlBlock` verilerini içermeli ve `scriptSig` alanı kesinlikle boş bırakılmalıdır (eski `scriptSig` tabanlı Taproot harcamaları `SCRIPT_ERR_WITNESS_MALLEATED` ile reddedilir). Blokzincir üzerinde yalnızca fiilen yürütülen yaprak betik (leaf script) açığa çıkarılacağı için, kullanılmayan diğer koşul dalları (örneğin kurtarma veya zaman kilidi yolları) tamamen gizli kalır.

---

## 4. Ekosistem Tokenomisi

KristaTech, güvenlik teşviklerini korurken uzun vadeli arz kıtlığını destekleyen deflasyonist bir emisyon modeli uygular.

### 4.1. Temel Emisyon Parametreleri
* **Maksimum Arz Limit (Hard Cap)**: **210,000,000 KRISTA**
* **Ön Madencilik (Premine)**: **0 KRISTA** (tamamen adil dağıtım)
* **Hedef Blok Süresi**: 30 saniye (`2.880` blok/gün; yılda yaklaşık `1.051.200` blok)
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

### 4.3. KTIP-0016 Model D (`45 / 35 / 20`) İşbirlikçi Blok Ödülü Paylaşımı
Blok ödülleri, Masternode kesinlik/koordinasyon altyapısını, `10` koltuklu MN-dışı ADAM madenci komitesini ve PoW/PoS blok üreticisini dengeli biçimde teşvik edecek şekilde bölünmüştür.

```
+---------------------------------------------------------------------------+
|          KTIP-0016 Model D Net Blok Ödül Havuzu (%100 — 45/35/20)         |
|       (Mainnet 200+ üzerinde; %7 Temel Hazine sonrası %93 Net Havuz)      |
+-------------------------------------+-------------------------------------+
|     Masternode Altyapısı (%45)      |   Madenci + Üretici Havuzu (%55)    |
+------------------+------------------+------------------+------------------+
|     Pasif MN     |  LLMQ İmzacılar  |  ADAM 10 Koltuk  |  Blok Üreticisi  |
|   Sırası (%10)   | 1-Blok Gec.(%35) | Madenciler (%35) |  Kazanan (%20)*  |
+------------------+------------------+------------------+------------------+
* PoW: %20 Koordinatör + %100 nFees | PoS: %17 Staker (+nFees) + %3 Koordinatör
  10 Eşit Madenci Koltuğu (koltuk başı %3,50): 5 Coin-Lock (%17,5) + 5 Free Entry (%17,5)
```

* **Klasik PoW Bootstrap (2 - 199. bloklar)**: İlk coin dağılımı ve başlangıç kazım gücü için net ödülün `%100`'ü (`Dönem 0'da 15,81000000 KRISTA`) madenciye ödenir.
* **KTIP-0016 Model D (`45 / 35 / 20`) ve Birleşik Blok `200` Aktivasyonu (`UPGRADE_MODELD`, Mainnet, Testnet ve Regtest)**: `UPGRADE_MODELD` epokunun Blok `200` üzerinde `PoS/PoL v12`, `BIP65` CLTV, Time Protocol v2, P2PKH blok imzaları, Stake Min Depth v2 (`nStakeMinDepthV2`: Mainnet'te `600` onay $\rightarrow$ Blok `2+` coinbase çıktıları Blok **`#602+`** itibarıyla stake edebilir; Testnet'te `30` onay) ve `10`-koltuklu ADAM/PoMBL kurallarını tek adımda etkinleştirmesiyle, `%7` durumsuz `240` blokluk dönemlik temel hazine sonrasında kalan `%93` net blok havuzu (`Dönem 0'da 15,81000000 KRISTA`, `2.880` blok/gün = `45.532,80 KRISTA`/gün) üzerinde **`45 / 35 / 20`** paylaşımı uygulanır. Aktif KTDIP3 Masternode sayısı `M < 25` iken (`MODEL_D_LLMQ_RAMP_MNS = 25`), İmzacı-Odaklı LLMQ payı doğrusal olarak `%35 × max(1, M) / 25` şeklinde ölçeklenir ve aradaki fark (`%35 - llmqEff`) **%0 ek enflasyonla** `10` koltuklu ADAM Madenci Komitesi havuzuna aktarılır (`M >= 25` olduğunda tam `%35 / %35` dengesine oturur):

| Net Havuz Payı | Net Oran (`%93`) | Dönem 0 / Blok (`15,81 KRISTA`) | Dönem 0 / Gün (`2.880` Blok) | Ödeme Yolu (`rewarddb`) |
| :--- | :--- | :--- | :--- | :--- |
| **Pasif Masternode** | **`%10,00`** | `1,58100000 KRISTA` | `4.553,28 KRISTA` | `rewarddb`'de birikir (`4,20 KRISTA` eşik) |
| **İmzacı Odaklı LLMQ Korumu** | **`%35,00`** | `5,53350000 KRISTA` (`%35 / N`) | `15.936,48 KRISTA` | `rewarddb`'de birikir (`"KTLQ"` imzacılar, 1-blok gec.) |
| **ADAM Madenci Komitesi (`10` Koltuk)** | **`%35,00`** (`%17,5` CL + `%17,5` Free) | `5,53350000 KRISTA` (`0,55335000`/koltuk) | `15.936,48 KRISTA` | `rewarddb`'de birikir (`!vAdamSolutions[i].empty()`) |
| **Blok Üreticisi (PoW / PoS)** | **`%20,00`** + `%100` `nFees` | `3,16200000 KRISTA` (`2,6877` + `0,4743` PoS) | `9.106,56 KRISTA` | PoW `%20` & PoS `%17` anında; PoS Koord. `%3` birikimli |
| **Sahipsiz LLMQ / Madenci Dilimleri** | `%50` Yakım / `%50` Hazine | Değişken | Değişken | Yakım anında `OP_RETURN <"KTBRN">`; Hazine birikimli |

  1. **Pasif Masternode Payı (`%10,00` — `1,58100000 KRISTA`/blok, `4.553,28 KRISTA`/gün)**: VRF tohum modülüsü (`GetModelDPassiveMasternodePayee` içinde `seed.GetUint64(0) % vActiveMns.size()`) ile deterministik olarak seçilen Aktif Masternode'a (`dmn->state.scriptPayout` adresine ve varsa `nOperatorReward` bps payı `scriptOperatorPayout` adresine bölünerek) tahsis edilir ve **KTIP-0015 `rewarddb`** içinde birikir.
  2. **İmzacı Odaklı LLMQ Korum Payı (`%35,00` — `5,53350000 KRISTA`/blok, `15.936,48 KRISTA`/gün)**: Mainnet'te **Blok `202+`** (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`, Testnet/Regtest'te **`201+`**) itibarıyla `%35 / N` dilimleri (ör. `N=5` için kişi başı `%7,00` = `1,10670000 KRISTA`) **1-blok gecikmeyle yalnızca `txPayee` içindeki hash-taahhütlü `"KTLQ"` `OP_RETURN` makbuzunda (`99 B` `CQuorumSignature`) imzası doğrulanan aktif LLMQ üyelerine** tahsis edilerek `rewarddb` içinde birikir (artık satoshi yalnızca `N/N` imzalanırsa son imzacıya gider). Doğrulanmış `"KTLQ"` imzacıları ve imzalayan Koordinatör `-5` PoSe iyileşmesi alırken, imza atmayan LLMQ üyelerine **`0` PoSe cezası** ve yalnızca zincir üstünde yedekle değiştirilen kaçırılmış birincil Koordinatöre **`+5` PoSe cezası** uygulanır (`nPoseReviveCooldownBlocks = 120` Mainnet / `12` Testnet & Regtest); imzalanmayan dilimler `%50` yakım + `%50` hazine havuzuna aktarılır.
  3. **ADAM `10`-Koltuklu Madenci Komitesi (`%35,00` — `5,53350000 KRISTA`/blok, `15.936,48 KRISTA`/gün)**: Yalnızca MN-dışı madencilerden oluşan **`10` komite koltuğuna** (`5` Coin-Lock [`%17,50` = `2,76675000 KRISTA`] + `5` Kalıcı Ücretsiz Giriş / Free Entry `0 KRISTA` [`%17,50` = `2,76675000 KRISTA`]) kulvar farkı gözetilmeksizin çözüm sunan her koltuk başına **eşit (`nPartSplitTotal / 10 = %3,50` = Dönem 0'da `0,55335000 KRISTA`, `10/10` çözüldüğünde sıfır artık satoshi)** olarak `rewarddb`'ye yazılır (**Eşit Emek, Eşit Kazanç**). Çözülmeyen koltukların ve imzasız LLMQ dilimlerinin payları (`nUnclaimedPartSplit`) **%50 anlık `OP_RETURN <"KTBRN">` Protokol Yakımına** (`nMoneySupply` arzından saf deflasyon olarak kalıcı biçimde düşülür) ve **%50 `rewarddb` birikimli Geliştirici Hazinesine** bölüştürülür.
  4. **Blok Üreticisi (`%20,00` — `3,16200000 KRISTA`/blok + `%100` İşlem Ücretleri)**: PoW bloklarında Aktif MN Koordinatörüne (`%20` + işlem ücretlerinin `nFees` %100'ü, **`vout[0]` içine eşleşen `rewarddb` ödemeleriyle birlikte anında**); PoS bloklarında ise simetrik olarak **`%17,00` Staker (`2,68770000 KRISTA` + PoS işlem ücretlerinin `nFees` %100'ü, anında coinstake çıktısında)** ve **`%3,00` İmzacı Koordinatör (`0,47430000 KRISTA`, `rewarddb` içinde birikimli)** olarak paylaştırılır.

#### 4.3.1. Hibrid Bloklarda Ödül Dinamikleri (PoW vs. PoS)
Blok türüne göre dağıtımlar şu şekilde işler:
* **PoW Blokları**: Koordinatör `%20 + nFees` (Dönem 0'da `3,16200000 KRISTA + nFees`, anında `vout[0]`), çözüm üreten `10` MN-dışı madenci koltuğu ise eşit biçimde `%35` (`5,53350000 KRISTA`, koltuk başı `%3,50` = `0,55335000 KRISTA`, `rewarddb`) havuzunu paylaşırken, `%10` Pasif MN (`1,58100000 KRISTA`) ve `%35` LLMQ İmzacıları (`5,53350000 KRISTA`) `rewarddb` içinde birikir.
* **PoS Blokları**: Canlı öz-yenilemeli **PoL (`1x–3x`)** destekli stake çekirdeğinde **`CWallet::CreateCoinStake`** tüm uygun UTXO'ları `256`'lık toplu gruplarla tarayıp en iyi `4` adayı `IsBetterPoSKernelScore` (`src/kernel.cpp`) üzerinden belirler ve **`ThreadPoSCoordAuction`** (`800 ms` varsayılan müzayede penceresi, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2.500` ms) kazanan Staker/Koordinatör ikilisini birleştirir. Bloğu bulan Staker **`%17` (`2,68770000 KRISTA`) + PoS işlem ücretlerinin `%100`'ünü (`nFees`)** anında coinstake çıktısında alırken, İmzacı Koordinatör **`%3` (`0,47430000 KRISTA`)**, Pasif MN `%10` (`1,58100000 KRISTA`), LLMQ İmzacıları `%35` (`5,53350000 KRISTA`) ve çözüm sunan `10` madenci koltuğu `%35` (`0,55335000 KRISTA`/koltuk) `rewarddb` üzerinde birikir.

#### 4.3.2. KTIP-0015 Deterministik Birikimli Ödül Defteri (`rewarddb`)
Her 30 saniyelik blokta `chainstate` içine onlarca mikro-UTXO yazılmasını önlemek amacıyla KristaTech, `BASE_NETWORK` kapsamında **Blok `1`'den itibaren aktif** ayrı bir deterministik LevelDB ödül defteri (**`rewarddb` / `CRewardLedgerManager`**, `src/evo/rewardledger.cpp`) işletir:
* **Anlık vs. Birikimli Akış**: PoW blok üreticisi (`%20 + nFees`), PoS Staker (`%17 + nFees`), `240` blokluk Temel Hazine (`%7`) ve sıfır-UTXO `OP_RETURN <"KTBRN">` Protokol Yakımı blok içinde anında gerçekleşir; Pasif MN (`%10`), LLMQ imzacıları (`%35`), ADAM `10` madenci koltuğu (`%35`), PoS Koordinatörü (`%3`) ve sahipsiz hazine payları (`%50`) ise `scriptPubKey` bazında `rewarddb` içinde birikir.
* **Emisyon Ölçekli Ödeme Eşiği**: Mainnet ödeme eşiği `max(0,01 KRISTA, GetBlockValue(max(2, H)) * 21 / 85)` formülüyle hesaplanır ve Dönem 0 (`17,00 KRISTA`) için tam **`4,20000000 KRISTA`** (`420.000.000` sat; Testnet/Regtest'te `1/10` = `1,70 KRISTA`) değerine eşittir; `-%2,15` üç aylık emisyon azalmasıyla paralel olarak ölçeklenir.
* **Hareketsizlik Ödemesi ve Toz Budaması**: Yeni kredi almadan **`2.880` blok (`24 saat`)** bekleyen `>= 0,0001 KRISTA` (`10.000` sat) bakiyeler otomatik ödenir; **`259.200` blok (`90 gün`)** boyunca `0,0001 KRISTA` altında kalan harcanamaz toz bakiyeler ise `OP_RETURN <"KTBRN">` yakımı içine katılarak zincirden temizlenir.
* **1-Blok Gecikmeli Açlıksız FIFO**: `H` bloğundaki otomatik ödemeler tamamen kesinleşmiş `ledger(H-1)` durumundan seçilir (`nRewardMaxFlushesPerBlock = 16` çıktı/blok sınırı, `0` ücret), önce Tier 0 eşik-hazır hesaplar `(nFirstCreditHeight ASC, scriptPubKey ASC)`, ardından Tier 1 hareketsizlik hesapları `(nLastCreditHeight ASC, scriptPubKey ASC)` sırasıyla ödenir ve PoW bloklarında üreticiyle eşleşen ödemeler doğrudan `vout[0]` içine katlanır.

---

### 4.4. Geliştirici Hazinesi
Protokolün sürdürülebilir fonlanması için blok ödüllerinden doğrudan hazine kesintisi ve çift yönlü yönetişim saklaması uygulanır:
* **Temel Geliştirici Hazinesi (`%7,0`)**: Blok 2'den itibaren tüm brüt blok ödüllerinin **`%7,0`**'si (`Dönem 0'da 1,19000000 KRISTA`/blok, `3.427,20 KRISTA`/gün) `BASE_NETWORK` (Blok `1` UTXO Hijyeni) kapsamında durumsuz **`240` blokluk (`~2 saat`, Mainnet; `20` Testnet; `10` Regtest) dönemlerle** (`GetEpochBaseTreasuryPayout`) Geliştirici Fon Adresine (`KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP`) ödenir (`[2..240]` ilk döneminde `284,41 KRISTA`, sonraki tam dönemlerde `285,60 KRISTA`).
* **Çift Kriptografik Saklama (`nTreasuryGovernanceStartHeight = 200`)**: Mainnet ve Testnet'te Blok `200` (`100` Regtest) itibarıyla herhangi bir hazine UTXO'sunun harcanması **hem** `strTreasuryPubKey` ECDSA imzasını **hem de** `2/3` BFT LLMQ korum imzasını (`BLSDomain::LLMQ_TREASURY`) zorunlu kılar; böylece tek taraflı fon hareketi engellenir.

Bu kesinti ham blok değerinden doğrudan düşülür. Örneğin, Dönem 0'daki (Blok 2–259.201) `17 KRISTA` ödüllü bir blokta **1,19 KRISTA** (`%7,0`) temel geliştirici hazinesine tahsis edilir ve kalan **15,81000000 KRISTA** (`%93,0` net havuz) aktif konsensüs kurallarına göre paylaşılır (Blok 2–199 arasında `%100` Madenci; Mainnet, Testnet ve Regtest'te Blok 200'den itibaren **KTIP-0016 Model D (`45 / 35 / 20`)** ile **`1,58100000 KRISTA` [`%10`] Pasif MN + `5,53350000 KRISTA` [`%35`] İmzacı-Odaklı LLMQ + `5,53350000 KRISTA` [`%35`] ADAM 10 Madenci Komitesi [`0,55335000 KRISTA × 10` koltuk, sıfır artık satoshi] + `3,16200000 KRISTA` [`%20`] Blok Üreticisi [PoS'ta `2,68770000 KRISTA` (`%17`) Staker + `0,47430000 KRISTA` (`%3`) Koordinatör, artı `%100` `nFees`]**, boş koltuk/imzasız LLMQ payları ise `%50` anlık `OP_RETURN <"KTBRN">` Yakım / `%50` `rewarddb` birikimli Hazine şeklinde).

---

## 5. Güvenlik ve Kriptografik Analiz

### 5.1. Sybil Saldırıları, Katı 3 Katmanlı Rol Ayrımı ve Kota İzolasyonu
Onaylayıcı seçimi veya blok kesinliği süreçlerini ele geçirmeyi amaçlayan Sybil girişimleri sıkı ekonomik ve yapısal engellerle karşılaşır. **KTIP-0016** kapsamında **3 katmanlı rol ayrımı (`0 -> 250 -> 4.200 KRISTA`)** güvenlik sınırlarını kesinleştirir:
* **Masternode Kesinlik & Koordinatörlük Tekeli (`4.200 KRISTA`, KTDIP3)**: `SelectAdamNodes`, `masternodeKeys` kümesini `minerPool`'dan tamamen çıkardığı için Masternode'lar ADAM madenci komitesine girmez; bunun yerine **`5 -> 9 -> 11 -> 15` (`floor(2N/3)+1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`) BFT LLMQ imzalama (`"KTLQ"` 1-blok gecikmeli makbuz)** ve **PoBLS Koordinatörlüğü (`ADAM_VRF_KEY_MATURITY = 100` blok olgunluktaki Aktif MN'lerden `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` ile birincil seçim; `45 sn` sonra `>= 2` Aktif MN varken XOR sıralı MN yedek devir)** münhasıran `4.200 KRISTA` teminatlı Aktif MN kümesine aittir (`< 5` MN bootstrap durumunda dahi gerçek MN'ler önce garanti edilir ve Coin-Lock yedekleri `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` ile sınırlandırılır). Dolayısıyla hiçbir MN-dışı madenci Sybil kümesi tek başına LLMQ kesinliği veya Koordinatör yetkisi elde edemez.
* **`10`-Koltuklu ADAM Madenci Komitesi İzolasyonu (`5 Coin-Lock + 5 Free Entry`)**: `ElectDualTrackValidators`, `10` madenci koltuğunu **`5` Coin-Lock (`250 KRISTA` CLTV, `100+` onaylı girdi, işlem başı en fazla `1` çıktı, blok başı en fazla `1` işlem)** ve **`5` Kalıcı Ücretsiz Giriş (`0 KRISTA` uyarlanabilir `15–19` bit `HashX11KVS`, `20`-blok challenge tazelik penceresi, `240`-blok kiralama ömrü, 150 tekil anahtar tavanı, `adamregcache_v5`)** olarak ayırır ve her iki kulvarda da çıktı başına `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` + `33`-bayt sıkıştırılmış anahtar sabitlemesini zorunlu kılar (`10 KRISTA PoW-Lock` tamamen kaldırılmış ve `"bad-txns-powlock-deprecated"` ile yasaklanmıştır).
* **Eşik & Taşma Direnci**: `0 KRISTA` Sybil saldırganları, `250 KRISTA` Coin-Lock kulvarında `>= 5` madenci varken en fazla **`5`** Ücretsiz Giriş koltuğuyla sınırlıdır (`5` Coin-Lock koltuğunu yerinden edemez ve bu `5` Coin-Lock koltuğu `nAdamThresholdModelD = 5` eşiğini tek başına karşılar). Dahası, blok üretimi ve kesinliği için `4.200 KRISTA` teminatlı Aktif Masternode Koordinatörü (`ADAM_MN_COORD_V6`) ile `2/3` BFT LLMQ onayı zorunlu olduğundan MN-dışı Sybil kayıtları hiçbir koşulda konsensüsü ele geçiremez veya zinciri çatallayamaz.

### 5.2. Ön Hesaplama ve Nothing-at-Stake Korumaları
* **Ön Hesaplama**: Geçici ve operatör BLS anahtarları kalıcı kimlik anahtarından deterministik olarak türetildiği veya zincir üstünde sıkı bekleme süreleriyle (`nProUpRegCooldownBlocks = 100`, `ADAM_VRF_KEY_MATURITY = 100`) sabitlendiği için, düğümler bilet değerlerini önceden hesaplayarak veya anahtar rotasyonu yaparak PoBLS piyangosunu manipüle edemez.
* **Nothing-at-Stake**: PoS ağlarında çift imzalama maliyetsizdir. KristaTech üzerinde (`PoS + canlı öz-yenilemeli PoL [1x–3x]`) rakip çatallarda (forks) oy kullanmak, en az $T$ adet madenci koltuğunda fiziksel çoklu-algoritmalı (`17` algoritma, `4.080` V12 permütasyon) PoW bulmacalarını çözmeyi ve `2/3` BFT LLMQ + Koordinatör imzasını almayı gerektirir. Bu durum saldırgana reel bir donanım, enerji ve teminat maliyeti yükler.

### 5.3. Çift Blok İmzası
Blok yüksekliği $\ge 200$ (`UPGRADE_MODELD` Hibrit Geçiş Epoku — Mainnet'te `nStakeMinDepthV2 = 600` onay kuralı gereği blok `2+` coinbase çıktılarıyla canlı öz-yenilemeli PoL `1x–3x` stake üretimi `#602+` itibarıyla başlar; Testnet `30` onay) olan PoS bloklarında güvenlik iki farklı kriptografik imza ile kesin bir şekilde sağlanır:

> [!IMPORTANT]
> **Tek İmzalı PoS Bloğu Yasaktır:** PoS blokları ağı tek imzalı bir konsensüs modeline geçirmez. Konsensüsün ele geçirilmesini veya doğrulamaların atlatılmasını önlemek amacıyla her PoS bloğunun her iki imzayı da taşıması zorunludur. Tek imzalı (geçici ya da kalıcı) bloklar, doğrulama yapan düğümler tarafından hiçbir koşulda kabul edilmez ve anında reddedilir.

1. **ADAM Koordinatör İmzası (`vAdamCoordinatorSig`)**: Seçilen Aktif Masternode Koordinatörünün `10`-koltuklu madenci komitesi çözüm turlarını ve blok önermesini tamamladığını doğrular.
2. **Staker Blok İmzası (`vchBlockSig`)**: Blokta bulunan işlemlerin stakleyen UTXO özel anahtarıyla kilitlenmesini sağlar.

Doğrulama yapan tüm düğümler her iki imzanın (ve `2/3` BFT LLMQ `vQuorumSig` imzasının) geçerliliğini şart koştuğu için ağ, geçmişi yeniden yazma veya mutabakatı ele geçirme girişimlerine karşı koruma altındadır.

---

### 5.4. Düğüm Modernizasyonu, Sıfır-OpenSSL ve Derinlemesine Savunma (`v2.4.1.0`–`v2.6.0.0`)
`v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) ile birlikte KristaTech, `v2.5.0.0` çekirdek modernizasyonu ve Güvenlik Denetimi Dalga 1A–3C üzerine tam Qt6 masaüstü arayüz eşitliğini ve KTIP-0013 P2P pazarını **sıfır zincir sıfırlaması** ile ekler:
* **Sıfır-OpenSSL Kriptografi ve Tutulma Koruması:** Tüm OpenSSL bağımlılıkları kaldırılarak yerleşik sabit-zamanlı ilkeller ile OS/donanım CSPRNG (`GetStrongRandBytes`) kullanılmakta; `-asmap` ASN kümelemesi, çapa bağlantılar (`anchors.dat`), netgroup-çeşitli tahliye, kalıcı `mempool.dat`, BIP-155 `ADDRv2` (Tor v3/I2P/CJDNS; Tor v2 reddedilir), BIP-339 `WTXIDRELAY` ve BIP-330 `Erlay` küme uzlaştırma aktarımı (`PinSketch32`) sağlanmaktadır.
* **İşlem Politikaları, Cüzdan ve Senkronizasyon Ölçeklenebilirliği:** İsteğe bağlı BIP-125 RBF, TRUC v3 / P2A, `1P1C` paket aktarımı, statik SQLite3 (`3.46.1`) + eşzamanlı daemon/RPC çoklu cüzdan (`WalletManager`) + kayıpsız `migratewallet` (`0600` `.legacy.bak`, SHA-256 eşitliği, `PRAGMA integrity_check`), BIP-84/86 Taproot harcanabilirliği & BIP-380..390 tanımlayıcıları, HWI harici imzalayıcı (`-signer`, `--stdin signtx`, `30 sn` zaman aşımı, `4 MiB` sınırı, yalnız POSIX), BIP-352 Silent Payments (`ktsp1q...`), BIP-157/158 kompakt filtreler, `-prune` / BIP-159, `MuHash3072` / `-coinstatsindex`, 3-durumlu AssumeUTXO, yükseklik-kapılı acil canlılık (`Mainnet #12165`, `>= 300s -> 2 -> 1 -> 0`) ve LLMQ dönem içi devir yedeği (`Mainnet #16600`) ile indeks-öncesi `rewarddb` çökme kurtarma desteği birlikte sunulmaktadır.
* **Qt6 GUI Dalga 2A/2B, KTIP-0013 P2P Pazarı ve Coin-Lock Hijyeni (`v2.6.0.0`, `Proto 71013`):** BIP-352 Silent Payments (Al/Gönder/Tara), kayıpsız BDB-SQLite3 geçişi, Blok Budama, AssumeUTXO (`loadtxoutset` öncesi `verifytxoutset` ön denetimi), açık-anahtar-yalnız Çıktı Tanımlayıcıları & HWI Harici İmzalayıcı arayüzü ile `<datadir>/sharedmn_offers.dat` (`KTSM` v1 ikili) ve `14` `sharedmn` RPC alt komutuna (`src/rpc/sharedmn.cpp`) dayalı 3 sekmeli **`SharedMNOffersWidget`** pazarı (`Açık İlanlar` / `Tek Tıkla Katıl -> shmnjoin`, `Aktif Paylaşımlı MN`, `Oturumlarım & İstekler` / `Kabul Et & Ekle` / `İlanı İptal Et -> shmnocancel`) eklenmiştir. Çekirdek cüzdan RPC'si `confirms == 0` iken açık `"abandoned"` boolean alanı, `ListTransactions` içinde yalnız-ücret öz-gönderim görünürlüğü, `CWallet::SweepExpiredCoinLockRegistrations` ile süresi dolmuş onaysız saf öz-gönderim `TX_ADAM_COINLOCK` işlemlerinin otomatik terki ve `AutoRegisterMiner` içinde `IsCoinLockStaggerTurn` desteğini içerir.

---

## 6. Sonuç

KristaTech blokzincir protokolü (`v2.6.0.0` / `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`), geleneksel ağların kısıtlamalarını aşan çok katmanlı ve işbirlikçi bir konsensüs tasarımı sunmaktadır. **KTIP-0016 katı 3 katmanlı rol ayrımı** (`4.200 KRISTA` Masternode LLMQ/Pasif/Koordinatörlük, `5` koltuklu `250 KRISTA` Coin-Lock ve `5` koltuklu `0 KRISTA` Ücretsiz Giriş madenci komitesi) ve **KTIP-0013 Rev 3 emanetsiz paylaşımlı Masternode** protokolü (`OP_CTV` + `MuSig2` + BIP-371 PSBT + Anında N-de-N Coop Exit + `sharedmn_offers.dat` kalıcılıklı P2P `shmnoffer`/`shmnjoin`/`shmnocancel` pazarı) ile onaylayıcı seçimi (ADAM), en iyi çekirdek UTXO seçimi ile Birleşik Koordinatör PoS Müzayedesi (`800 ms` / `2.500 ms` öncelik), önerici yedek devri (PoBLS) ve BFT kesinliği (LLMQ) süreçleri birbirinden ayrılmış; önerici anonimliği, Sybil direnci ve hedefli DDoS koruması sağlanmıştır. Korum dirençli yer tutucu mekanizması (`45s -> 60s -> 120s` artı `#12165` acil canlılık ve `#16600` LLMQ dönem içi devir yedeği) zincir canlılığını (liveness) korurken, Güvenlik Denetimi Dalga 1A–3C ile sertleştirilen Sıfır-OpenSSL modern P2P/cüzdan/tanımlayıcı/Erlay/Silent Payments altyapısı, Qt6 GUI Dalga 2A/2B, `CWallet::SweepExpiredCoinLockRegistrations`, **KTIP-0015 `rewarddb`** (`4,20000000 KRISTA` Dönem 0 eşiği ve otomatik çökme geri sarması) UTXO şişmesini önler ve bildirimsel MESCAL dili (BIP-141/341 SegWit/Taproot ile) güvenli, gaz ücreti karmaşasından uzak bir akıllı sözleşme ortamı sunar. `%2,15` azalma oranına sahip `210` Milyonluk deflasyonist emisyon modeli ve **`45 / 35 / 20` Model D İşbirlikçi Paylaşımı** ile desteklenen KristaTech; madenciler, paydaşlar (PoS/PoL) ve masternode işletmecileri için şeffaf, dengeli ve sürdürülebilir bir blokzincir platformu sağlamaktadır.

---

## 7. Referanslar

1. Nakamoto, S. (2008). "Bitcoin: A Peer-to-Peer Electronic Cash System."
2. Micali, S., Rabin, M., & Vadhan, S. (1999). "Verifiable Random Functions." *Proceedings of the 40th Annual Symposium on Foundations of Computer Science (FOCS)*.
3. Wood, G. (2014). "Ethereum: A Secure Decentralised Generalised Transaction Ledger."
4. Boneh, D., Gentry, C., Lynn, B., & Shacham, H. (2003). "Aggregate and Verifiable Signatures from Bilinear Maps." *Journal of Cryptology*.
5. Maymounkov, P., & Mazieres, D. (2002). "Kademlia: A Peer-to-Peer Information System Based on the XOR Metric." *International Workshop on Peer-to-Peer Systems*.
