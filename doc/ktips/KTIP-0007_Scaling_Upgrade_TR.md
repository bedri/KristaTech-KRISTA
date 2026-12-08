```
KTIP: 0007
Başlık: Protokol Ölçeklendirme Güncellemesi (8 MB Blok Limiti, 30sn Blok Süresi, 15sn Staking Zaman Dilimi ve BIP152 Compact Blocks)
Yazar: KristaTech Çekirdek Geliştiricileri
Durum: Aktif
Tür: Standart Takip (Konsensüs)
Oluşturulma Tarihi: 2026-06-19
```

> [!NOTE]
> **[KTIP-0015](./KTIP-0015_Reward_Ledger_TR.md) ve [KTIP-0016](./KTIP-0016_Role_Separation_Simplification_TR.md) ile Güncellendi (`v2.4.0.0`, `PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`):** Aşağıda anılan tarihsel `UPGRADE_SEGWIT` bayrağı, konsolide `3`-enum `Consensus::UpgradeIndex` (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`) yapısı içinde **`BASE_NETWORK`** (`"Base"`, `ALWAYS_ACTIVE = 0`, kalıcı `nHeight >= 1` kuralları) altına alınmıştır. 8 MB blok ağırlığı (`MAX_BLOCK_WEIGHT = 8.000.000`, `NODE_WITNESS`), 30 sn blok süresi, 15 sn PoS zaman dilimi (`UPGRADE_MODELD = 200` ile Time Protocol v2 kapsamında zorunlu, Mainnet `600` onay Stake Min Depth v2 sonrası PoS `#602+`) ve BIP152 `wtxid` kompakt bloklar (`MSG_CMPCT_BLOCK = 20`) aynen korunmuştur; ayrıca `BASE_NETWORK` altındaki `KTIP-0015` `rewarddb` defteri ve `UPGRADE_MODELD = 200` altındaki `KTIP-0016` **`45 / 35 / 20` 3 katmanlı rol ayrımı** (`10` koltuklu ADAM komitesi, `M < 25` erken-MN LLMQ kademeli geçişi) blok başı UTXO artışını daha da azaltır.

## Özet
Bu teklif, KRISTA ağının işlem hacmini ve blok yayılım verimliliğini artıran **Protokol Ölçeklendirme Güncellemesi**'ni açıklamaktadır. Bu güncelleme, maksimum blok boyutu sınırını 8 MB'a çıkarır, hedef blok süresini 30 saniye olarak belirler, PoS staking zaman dilimini (time slot) 15 saniyeye düşürür ve ağ bant genişliği kullanımını ile blok yayılım gecikmesini en aza indirmek için BIP152 Compact Blocks protokolünü (özel olarak eşlenmiş envanter türü `MSG_CMPCT_BLOCK = 20` ile) ağa entegre eder.

## Motivasyon
KRISTA ağı olgunlaştıkça, kurumsal işlemleri, yüksek akıllı sözleşme (MESCAL) yoğunluğunu ve varlık tokenizasyonu kullanım durumlarını desteklemek için Katman 1 işlem hacminin ölçeklendirilmesi gerekmektedir.
Ancak blok boyutlarını doğrudan artırmak şu sorunlara yol açabilir:
1. **Ağ Yayılım Gecikmesi (Network Propagation Latency)**: Daha büyük blok verileri P2P ağı üzerinde yavaş yayılır, bu da yüksek yetim blok (orphan block) oranlarına ve ağ bölünmelerine (fork splits) neden olur.
2. **Bant Genişliği İsrafı**: Düğümler, yerel bellek havuzlarında (mempool) zaten bulunan işlemleri blok yayılımı sırasında tekrar tekrar indirirler.
3. **Veritabanı Yazma Duraklamaları (Database Write Stalls)**: Büyük blok boyutlarında aşırı hızlı blok süreleri (örn. 10 saniyenin altında), LevelDB veritabanı birleştirmeleri (compactions) ve durum temizlemeleri (state flushes) için yeterli zaman sağlamaz ve donanım düzeyinde yazma duraklamalarına neden olur.

Bu sorunları çözmek için dengeli bir yaklaşım uyguluyoruz:
- Büyük işlem partilerini desteklemek için blok boyutu sınırını **8 MB**'a ölçeklendiriyoruz.
- Düğümlere doğrulama, ağ yönlendirmesi ve SSD birleştirme/temizleme işlemleri için yeterli zaman tanımak amacıyla hedef blok süresini **30 saniye**, PoS zaman dilimlerini ise **15 saniye** olarak belirliyoruz.
- Blok yayılım bant genişliğinden %99'a kadar tasarruf sağlayacak şekilde, tam blok verisi yerine blok başlıklarını ve 6 baytlık kısa işlem kimliklerini (short IDs) ileten ve blokları anında yeniden oluşturmak için yerel bellek havuzlarını kullanan **BIP152 Compact Blocks** yapısını entegre ediyoruz.

## Teknik Özellikler (Specification)

### 1. Blok Boyutu, Ağırlık (Weight) ve Mesaj Sınırları
* **Maksimum Blok Boyutu ve Ağırlığı (`MAX_BLOCK_SIZE_CURRENT`, `MAX_BLOCK_WEIGHT`)**: `src/consensus/consensus.h` dosyasında serileştirilmiş blok tavanı 2 MB'tan (`2.000.000` bayt) **8 MB**'a (`MAX_BLOCK_SIZE_CURRENT = 8.000.000`, `MAX_BLOCK_SERIALIZED_SIZE = 8.000.000`) çıkarılmış, `UPGRADE_SEGWIT = 1` (`v2.1.0.0`, `71002`) ile birlikte **`MAX_BLOCK_WEIGHT = 8.000.000`**, **`WITNESS_SCALE_FACTOR = 4`** ve **`MAX_BLOCK_SIGOPS_COST = 160.000`** BIP-141 ağırlık muhasebesi devreye alınmıştır.
* **Maksimum Protokol Mesaj Uzunluğu (`MAX_PROTOCOL_MESSAGE_LENGTH`)**: Yeniden oluşturma başarısız olduğunda tam blokların iletimine izin vermek ve mesaj boyutu sınırı nedeniyle düğüm bağlantılarının kesilmesini önlemek için `src/net.h` dosyasında 2 MB'tan **10 MB**'a (`10 * 1024 * 1024` bayt) çıkarılmıştır.
* **Varsayılan Maksimum Blok Oluşturma Boyutu (`DEFAULT_BLOCK_MAX_SIZE`)**: `src/policy/policy.h` dosyasında **`500.000` bayt (`500 KB`)** varsayılan madenci blok oluşturma politikası olarak tanımlanmıştır (`MAX_STANDARD_TX_WEIGHT = 600.000` ile birlikte; konsensüs üst sınırı `src/consensus/consensus.h` içinde `MAX_BLOCK_SIZE_CURRENT = 8.000.000` bayt / `8 MB` olup madenciler `-blockmaxsize=<n>` ile artırabilir).

### 2. Süreler ve Zaman Dilimleri
* **Hedef Blok Süresi (`nTargetSpacing`)**: `src/chainparams.cpp` dosyasında hem Mainnet hem de Testnet için **30 saniye** (Regtest üzerinde **10 saniye**) olarak yapılandırılmıştır.
* **Staking Zaman Dilimi Uzunluğu (`nTimeSlotLength`)**: `src/chainparams.cpp` dosyasında Mainnet, Testnet ve Regtest için **15 saniye** olarak yapılandırılmıştır.
* **Azalma Hızı Değişimi (Decay Speed Shift)**: Ödül azalma aralığı `259.200` blokta sabit kalmıştır. 30 saniyelik blok süresiyle, azalma periyodu takvim zamanı olarak **~90 gün** (üç aylık) düzeyinde kalmakta ve hedeflenen tokenomik yapısını korumaktadır.

### 3. BIP152 Compact Blocks Protokol Entegrasyonu
Bant genişliğini optimize etmek amacıyla ağ, BIP152 "Compact Blocks" (Kısa Kimlik ile blok yeniden oluşturma) protokolünü uygular.

#### A. Protokol Komut Sabitleri
* **Envanter Mesaj Türü (Inventory Message Type)**: Dash'e özgü eski komutlarla (örneğin InstantSend `MSG_TXLOCK_REQUEST = 4`) çakışmayı önlemek için `src/protocol.h` dosyasında `MSG_CMPCT_BLOCK` envanter türü **`20`** olarak eşlenmiştir.
* **Mesaj Komutları**:
  - `sendcmpct`: Peers arasında compact block yeteneğini ve yüksek/düşük bant genişliği modlarını müzakere eder.
  - `cmpctblock`: Blok başlığını, 64 bitlik bir nonce (`uint64_t`) değerini, önceden doldurulmuş işlemler için diferansiyel indeksleri, kısa işlem kimliklerini ve (eğer PoS ise) PoS blok imzasını içeren serileştirilmiş bir `CBlockHeaderAndShortTxIDs` yapısını iletir.
  - `getblocktxn`: Blok indekslerine göre eksik olan işlemleri talep eder.
  - `blocktxn`: Talep edilen işlemleri sunar.

#### B. Kısa İşlem Kimliği (Short Transaction ID) Türetilmesi
Kısa kimlikler, SipHash-2-4 algoritması ile türetilen 6 baytlık (48 bit) hash değerleridir.
SipHash anahtarları ($k_0, k_1$), serileştirilmiş blok başlığının bağlantıya özel 64 bitlik bir nonce değeriyle birleştirilerek hash edilmesiyle elde edilir:
1. Blok başlığını ve bağlantı nonce değerini serileştirin.
2. SHA256 hash değerini hesaplayın.
3. Hash değerinin ilk 8 baytını $k_0$, sonraki 8 baytını ise $k_1$ olarak kullanın.
4. Her işlem ($TX$) için `SipHash-2-4(hash, k0, k1)` değerini hesaplayın ve `0x0000ffffffffffff` ile maskeleyin (`71002` / `UPGRADE_SEGWIT = 1` itibarıyla SegWit BIP-152 sürüm `2` altında `GetWitnessHash()` / `wtxid`; sürüm `1` altında `GetHash()` / `txid` kullanılır).

#### C. Yeniden Oluşturma (Reconstruction) ve Geri Çekilme (Fallback)
Bir `cmpctblock` mesajı alındığında:
1. Önceden doldurulmuş işlemler (Coinbase/Coinstake gibi) doğrudan çözülür.
2. Geriye kalan kısa kimlikler, yerel bellek havuzunda (`mempool`) bulunan işlem hash'leriyle eşleştirilir.
3. Tüm işlemler başarıyla eşleştirilirse, blok anında yeniden oluşturulur ve `ProcessNewBlock` işlevine aktarılır.
4. Herhangi bir işlem eksikse, düğüm kısmen indirilmiş bloğu `mapPartiallyDownloadedBlocks` içinde saklar, eksik indeksler için peer'a bir `getblocktxn` isteği gönderir ve `blocktxn` mesajını aldığında bloğu tamamlar.

## Geriye Dönük Uyumluluk
* Compact block yayılımı düğümler arasında `sendcmpct` aracılığıyla dinamik olarak müzakere edilir. BIP152 protokolünü desteklemeyen düğümler, blokları geleneksel `block` mesajlarıyla almaya devam eder.
* 8 MB blok boyutu sınırı, 30sn hedef süresi ve 15sn staking zaman dilimi parametreleri konsensüs açısından kritik olup, tüm ağ düğümlerinin güncellenmiş yazılımı çalıştırmasını gerektirir.

## Referans Kod Konumları
* Konsensüs parametre ayarları: `src/consensus/consensus.h`, `src/net.h`, `src/policy/policy.h`, `src/chainparams.cpp`.
* Compact Block veri yapıları: `src/blockencodings.h`, `src/blockencodings.cpp`.
* P2P mesaj işleme mantığı: `src/net_processing.cpp` içindeki `ProcessMessage` ve `SendMessages`.
* Birim testleri: `src/test/blockencodings_tests.cpp`.
