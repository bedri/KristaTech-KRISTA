# Gelecek Blok Kuyruğu (Future Blocks Queue) *(Arşivlendi / `v2.0.0.1` / `PROTOCOL_VERSION = 71001` ile Kaldırıldı)*

> **Durum: ARŞİVLENDİ / KALDIRILDI.** Spekülatif `mapFutureBlocks` kuyruğu (`CFutureBlock`, `IsFutureBlockPreVerified`, `ProcessFutureBlocks`) `v2.0.0.1` (`PROTOCOL_VERSION = 71001`) ile kaldırılmıştır. Düğümler standart `MaxFutureBlockTime()` saat sapması sınırını korur; geçici olarak `time-too-new` alan başlıklar `AddInventoryKnown` kaydını atlayarak yerel saat ilerlediğinde eşler tarafından doğal biçimde yeniden duyurulur.
>
> **Güncel `v2.4.0.0` Hizalaması (`PROTOCOL_VERSION = 71011` / `MIN_PEER_PROTO_VERSION = 71010`):** Spekülatif kuyruklama `v2.4.0.0` (`SHMN_OFFER_PROTO_VERSION = 71011`) sürümünde de kalıcı olarak devre dışıdır. Time Protocol v2 (`15` saniyelik slotlar, `FutureBlockTimeDrift = 14 sn`) Mainnet, Testnet ve Regtest üzerinde yükseklik `200`'de `Consensus::UPGRADE_MODELD` altında birleştirilmiş olup kalıcı Blok-1 kuralları `Consensus::BASE_NETWORK` (`ALWAYS_ACTIVE = 0`) içinde yer alır; geçici saat sapmaları doğal P2P yeniden duyurusu ve `45s -> 60s -> 120s` PoBLS yedek koordinatör devri (`4.200 KRISTA` Aktif Masternode'lar) ile aşılır.

---

# Gelecek Blok Kuyruğu (Tarihsel Referans)

Bu doküman, KRISTA blockchain ağında saat sapmalarından (clock drift) kaynaklanan blok ilerleme kilitlenmelerini (deadlock) önlemek amacıyla (`v2.0.0.1` / `PROTOCOL_VERSION = 71001` ile kullanımdan kaldırılmasından önce) geliştirilen **Gelecek Blok Kuyruğu (Future Blocks Queue)** mekanizmasını açıklamaktadır.

---

## 1. Arka Plan ve Problem Tanımı

KRISTA, blok zamanlaması için **Time Protocol V2** standardını kullanmaktadır (`v2.4.0.0` / `PROTOCOL_VERSION = 71011` sürümünde Mainnet, Testnet ve Regtest'te yükseklik `200`'de `UPGRADE_MODELD` altında birleştirilmiştir). Bu protokolde:
- Blok üretimi 15 saniyelik sabit zaman slotlarına yuvarlanır.
- Bir bloğun ağdaki diğer düğümler tarafından kabul edilebilmesi için zaman damgasının (timestamp), doğrulayan düğümün kendi yerel saati + 14 saniyeden (`nTimeSlotLength - 1`) daha ileri bir tarihte olmaması gerekir.
- Eğer bir blok veya blok başlığı bu sınırın üzerindeyse, doğrulama sırasında `time-too-new` hatasıyla reddedilir.

### Kilitlenme (Deadlock) Senaryosu
Düğümler arasında 15 saniyeden uzun süreli doğal saat sapmaları oluştuğunda, saati geride olan bir düğüm, saati ileride olan bir koordinatörün ürettiği geçerli bir bloğu geçici olarak `time-too-new` gerekçesiyle reddeder. 

Bitcoin/PIVX P2P protokol standartlarına göre, bir düğüm bir blok başlığını bir kez reddettiğinde, gönderici akran (peer) bu başlığı tekrar göndermez. Düğüm de eksik bloğu otomatik olarak yeniden talep etmez. Eğer bir sonraki blok için koordinatör seçilen düğüm bu şekilde kilitlenip geride kalırsa, yeni blok üretemez ve ağ kalıcı olarak kilitlenir.

---

## 2. Mimari Çözüm: Gelecek Blok Kuyruğu

Ağın saat senkronizasyonuna bağımlı kalmadan kendi kendini onarabilmesi (self-healing) için, doğrulama sırasında `time-too-new` alan bloklar tamamen reddedilmek yerine bellek içi geçici bir kuyruğa alınır.

### Bileşenler

1. **CFutureBlock Yapısı ve mapFutureBlocks:**
   Reddedilen blok veya blok başlıkları, bloğu gönderen akranın adres bilgisiyle birlikte `mapFutureBlocks` haritasında saklanır:
   ```cpp
   struct CFutureBlock {
       CBlock block;
       std::string peerAddr;
   };
   std::map<uint256, CFutureBlock> mapFutureBlocks;
   ```

2. **HEADERS ve BLOCK Kriptografik Ön-Doğrulaması (`SEC-04` / `R42-F1` / `IsFutureBlockPreVerified`):**
   Gelen bir blok veya blok başlığı `"time-too-new"` hatası aldığında ve zaman damgası `GetAdjustedTime() + 300` saniye (5 dakika — hem `HEADERS` hem de `BLOCK` mesajlarında birebir aynı tavan uygulanır) içindeyse akran cezalandırılmaz veya bağlantısı kesilmez. `mapFutureBlocks` haritasına eklenmeden önce `ProcessMessage`, `mapBlockIndex` içinde bilinen bir ebeveyn `pindexPrev` zorunlu kılar (ebeveynsiz yetim gelecek blok/başlıklar kuyruğa alınmaz) ve kimliksiz spam ile kuyruk boşaltılmasını önlemek üzere `IsFutureBlockPreVerified(header, pindexPrev)` (`src/main.cpp`) üzerinden tam kriptografik ön-doğrulama çalıştırır:
   - `header.GetBlockTime() > pindexPrev->MinPastBlockTime()` koşulunu zorunlu tutar.
   - `block.nVersion >= 11` için: `vAdamCoordinatorSig` ve `vAdamVRFProof` alanlarının `1..512` bayt aralığında olmasını, `GetAdamSeed(pindexPrev)` ve `header.GetHash()` üzerinde `VerifySelfContainedBLSSignedData` ile `vrfBlsPk == coordBlsPk` eşleşmesini (veya eski `UPGRADE_DIP3` aktifken kayıtlı **KTDIP3** operatör BLS anahtarıyla `VerifyAdamOrDip3Signature` / `VerifyDip3OperatorBLS` doğrulamasını — `v2.3.1.0` sürümünde KTDIP3, `BASE_NETWORK` altında Blok `1`'den itibaren kalıcı olarak aktiftir) ve `v2.3.1.0` öncesi doğrulayıcı havuzu `GetAdamMinerPool(nCandidateHeight - 1, ...)` içindeki yetkili bir doğrulayıcıya karşı sahiplik doğrulamasını (`VerifyAdamVRFProof` + `VerifyAdamCoordinatorSig`) denetler *(not: `v2.3.1.0` KTIP-0016 sıkı 3 katmanlı rol ayrımı altında `SelectAdamNodes`, mevcut olduğunda PoBLS Koordinatörlerini yalnızca olgunlaşmış `4.200 KRISTA` Aktif Masternode'lardan seçer ve MN'leri `10` koltuklu MN-dışı madenci komitesinin dışında bırakır)*.
   - `block.nVersion >= 12` için: `vQuorumSig <= 4096` bayt sınırını ve `IsModelDActive(nCandidateHeight)` (Mainnet, Testnet ve Regtest'te yükseklik `200`'de `UPGRADE_MODELD`; 1 blok gecikmeli `"KTLQ"` LLMQ makbuzları `UPGRADE_MODELD + 1 = 201`'de otomatik etkinleşir) aktifken kompakt `llmq::CQuorumSignature` (`FORMAT_COMPACT_AGG_BLS = 0x02` flat `99B` veya `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03`) ile aktif LLMQ kurulu üzerinde dinamik aktif-MN ölçekli 2/3 BFT süper-çoğunluk doğrulamasını (tarihsel olarak eski `UPGRADE_HARDENING_V4` Blok `1` ile getirilen ve `v2.3.1.0`'da `BASE_NETWORK` / `UPGRADE_MODELD` altında kalıcı olan `llmq::GetQuorumThreshold(N) = floor(2N/3) + 1`: `4-of-5`, `7-of-9`, `8-of-11` veya `11-of-15` — V4 öncesi `3-of-5..8-of-15` eşiklerinin yerini almıştır — için `qsig.Verify(header.GetHash(), llmq::GetActiveQuorum(...), ...)`) zorunlu tutar.
   - Yalnızca başlık içeren `HEADERS` mesajları kuyrukta bekleyen tam bir `CBlock` (`!vtx.empty()`) kaydının üzerine asla yazmaz; gelen tam bir `BLOCK` mesajı ise mevcut başlık kaydını yerinde tam bloğa yükseltir. Kuyruktaki tam bloklar için `AlreadyHave(MSG_BLOCK)` `true` dönerken, `pfrom->AddInventoryKnown(inv)` çağrısı `ProcessFutureBlocks` içinde `ProcessNewBlock` çalıştırılana kadar ertelenir; böylece süresi gelmeden tahliye edilen bir blok eşler tarafından yeniden duyurulabilir.

3. **Sınırlı Kapasite ve En Uzak Zaman Damgalı Tahliye (`64` Kayıt):**
   `mapFutureBlocks` kapasitesi kesin olarak **64 kayıt** (`mapFutureBlocks.size() >= 64`) ile sınırlandırılmıştır. Kuyruk doluysa, yeni gelen bloğun zaman damgası daha yakınsa kuyruktaki en uzak zaman damgalı (`max_element`) kayıt tahliye edilir; aksi halde gelen blok düşürülür.

4. **ProcessFutureBlocks Döngüsü:**
   Periyodik mesaj işleme döngüsünde (`ProcessFutureBlocks`), kuyrukta bekleyen bloklar kontrol edilir. Yerel saat ilerledikçe zaman damgası yasal sınıra giren bloklar (`block.nTime <= MaxFutureBlockTime()`) kuyruktan çıkarılarak işlenir (yalnızca başlık ise `GETDATA` talep edilir, tam blok ise `ProcessNewBlock` ile zincire eklenir).

5. **Eski Kayıt Temizliği:**
   `+300 sn` kabul tavanı ve `64` kayıtlık kapasite sınırına ek olarak, ebeveyn bloğu `mapBlockIndex` içinde bulunmayan ve blok zaman damgası 1 saatten fazla geçmişte kalan (`GetAdjustedTime() - block.nTime > 3600`) kayıtlar otomatik olarak temizlenir.

---

## 3. Avantajlar

- **Konsensüs Uyumlu:** Blok kabul zamanı konsensüs sınırları içinde kalmaya devam eder, kurallar esnetilmez.
- **Dış Bağımsızlık:** NTP veya saat senkronizasyon servislerinin çalışmadığı veya düzgün yapılandırılmadığı düğümlerde dahi ağın kilitlenmesini engeller.
- **Ağ Dostu:** Gereksiz DoS cezalarını ve düğüm kopmalarını önler.
