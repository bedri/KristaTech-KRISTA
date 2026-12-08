```
KTIP: 0011
Başlık: Sentry Düğüm DDoS Kalkanı, Sınırlı Gelecek Blok Kuyruğu ve LLMQ Yönetişimli Geliştirici Hazinesi
Yazar: KristaTech Çekirdek Geliştiricileri
Durum: Aktif
Tür: Standart Takip (Ağ / Yönetişim)
Oluşturulma Tarihi: 2026-11-09
```

> [!NOTE]
> **v2.4.0.0 Durumu ve Konsolidasyonu ([KTIP-0015](./KTIP-0015_Reward_Ledger_TR.md), [KTIP-0016](./KTIP-0016_Role_Separation_Simplification_TR.md), `PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`):** Sentry Düğüm aktarım mimarisi ve LLMQ dinamik `2/3` BFT hazine yönetişimi (`SEC-09`: `5 -> 9 -> 11 -> 15`, `floor(2N/3) + 1` = `5'te 4`..`15'te 11`, `nTreasuryGovernanceStartHeight = 200` Mainnet/Testnet [`100` Regtest], değişmeyen `strTreasuryPubKey` ve `v2.4.0.0` ile eklenen `treasury` RPC paketi [`info`, `signproposal`, `inspect`, `signshare`, `combine`, `verify`] — bkz. [Treasury_Governance_TR.md](../Treasury_Governance_TR.md)) tam olarak aktiftir (`SEC-04` `mapFutureBlocks` `71001`'de kaldırılmıştır). Aşağıda anılan eski bayraklar (`UPGRADE_HARDENING_V4`, `UPGRADE_DIP3`) kaldırılarak **`BASE_NETWORK`** (`ALWAYS_ACTIVE = 0`, Blok-1 kalıcı kuralları) ve **`UPGRADE_MODELD`** (Mainnet, Testnet ve Regtest'te `200`; `M >= 5` iken **Mainnet'te `202+`**, Testnet/Regtest'te `201+` yüksekliğinde 1-blok gecikmeli `"KTLQ"` makbuzları; `UPGRADE_TESTDUMMY = -1`) yapısında birleştirilmiştir. **KTIP-0016** kapsamında LLMQ kurulları yalnızca Masternode'lardan oluşur (`M < 25` iken `%35 * max(1, M) / 25` ölçeği ve kalanın `1:1` ADAM madencilerine aktarımıyla net Model D ödüllerinin **`%35`**'e kadarını alır; `< 5` MN başlangıç yedeğinde Coin-Lock koltukları `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` ile sınırlandırılır ve `10 KRISTA PoW-Lock` `bad-txns-powlock-deprecated` ile kaldırılmıştır). **KTIP-0015** kapsamında **`%7`** temel Geliştirici Hazinesi durumsuz `240` blokluk dönemlerde (`20` Testnet / `10` Regtest) ödenirken, sahipsiz LLMQ/madenci paylarının `%50` Hazine bölümü `DeveloperFundAddress()` için `rewarddb` içinde birikir (Dönem 0 eşiği `4,20000000 KRISTA`).

## Özet
Bu öneri, KRISTA Core içerisindeki üç altyapı ve yönetişim sıkılaştırma mekanizmasını tanımlar: (1) Masternode ve Doğrulayıcı düğümlerini yüksek erişilebilirlikli DDoS korumalı aktarım düğümleri arkasında izole eden **Sentry Aktarım Düğümü Mimarisi**, (2) küçük saat kaymalarını bellek tükenmesine yol açmadan yöneten **Yapısal Ön-Doğrulamalı ve Sınırlı Gelecek Blok Kuyruğu (`mapFutureBlocks`, `SEC-04`) *(`v2.0.0.1` / `71001` ile kaldırıldı)*** ve (3) zincir üstü Geliştirici Fonu (`Params().DeveloperFundAddress()`) harcamaları için **LLMQ Dinamik `2/3` BFT Eşik Yönetişimi (`SEC-09`, `UPGRADE_HARDENING_V4` [Yükseklik `1`] altında $\lfloor 2N / 3 \rfloor + 1$ ile `5'te 4` $\to$ `15'te 11`; V4 öncesi `5'te 3` $\to$ `15'te 8`)**.

## Motivasyon
1. **Doğrulayıcı IP Koruması**: Aktif Masternode ve Doğrulayıcı düğümleri konsensüs imzalama anahtarlarını (`activemasternode.conf`) taşır. Bu düğümlerin genel IP adreslerinin doğrudan güvenilmeyen eşlere açık olması, onları hacimsel DDoS saldırılarına karşı hedef haline getirir.
2. **Gelecek Blok Kuyruğu Doldurma (Queue Stuffing) DoS Saldırısı (`SEC-04`) *(`v2.0.0.1` / `71001` ile kaldırıldı)***: Tarihsel olarak düğümler, yerel ayarlanmış saatten biraz ileride olan (`time-too-new`) blokları geçici kuyruğa alıyordu. `v2.0.0.1` (`71001`) sürümünde spekülatif gelecek kuyruğu kaldırılarak varışta doğrudan standart `MAX_FUTURE_BLOCK_TIME` doğrulamasına geçilmiştir.
3. **Güven Gerektirmeyen (Trustless) Geliştirici Hazinesi Harcaması (`SEC-09`)**: %7,0 Geliştirici Hazinesi protokol geliştirme fonlarını zincir üstünde biriktirir. `Params().DeveloperFundAddress()` adresinden yapılan harcamalar (çok girdili işlemler dahil) tek taraflı bir anahtar yerine hem Hazine (Treasury) ECDSA yetkisini hem de aktif LLMQ kurulunun dinamik `2/3` BFT eşik ($\lfloor 2N / 3 \rfloor + 1$: `UPGRADE_HARDENING_V4` altında `5 -> 9 -> 11 -> 15` ölçekli, `5'te 4` tabanlı ve `15'te 11`'e kadar; V4 öncesi `5'te 3`..`15'te 8`) kriptografik onayını gerektirmelidir.

## Teknik Özellikler

### 1. Sentry Aktarım Düğümü Mimarisi
Sentry Düğümleri, standart KRISTA Core P2P ve izolasyon parametreleriyle (`listen=1`, `maxconnections=256`, `masternode=0`, `staking=0`, `gen=0`, `disablewallet=1`; bkz. `doc/Sentry_Node_Setup_TR.md`) yapılandırılan genel ağ aktarım düğümleridir; özel doğrulayıcı düğümler ise yalnızca kendi Sentry eşlerine bağlanır (`listen=0`, `connect=<sentry_ip>:27999`):
* **Yüksek Gelen Bağlantı Kapasitesi**: `maxconnections=256` ayarı, her Sentry Düğümünün yüksek kapasiteli bir P2P aktarım merkezi olarak çalışmasını sağlar.
* **Cüzdansız ve İmzasız İzolasyon**: Sentry düğümleri staking, madencilik veya Masternode özel anahtarları olmadan çalışır; genel ağ eşleri ile özel doğrulayıcı düğümler arasında `CMPCTBLOCK`, `ADAMSOL`, `PROPOSEBLOCK`, `QUORUMSIGSHARE`, `POSCOORDREQ` ve `POSCOORDSIG` mesajlarını aktarır.

---

### 2. Sınırlı Gelecek Blok Kuyruğu (`mapFutureBlocks` — *`v2.0.0.1` / `PROTOCOL_VERSION = 71001` ile Kaldırıldı*)
> **Durum (71001):** Spekülatif gelecek blok kuyruğu (`mapFutureBlocks`, `IsFutureBlockPreVerified`, `ProcessFutureBlocks`) `v2.0.0.1` (`71001`) ile kaldırılmıştır. Düğümler standart `MaxFutureBlockTime()` saat sınırını uygular ve `"time-too-new"` alan başlıklarda/bloklarda `AddInventoryKnown` kaydını atlayarak yerel saat yakaladığında doğal yeniden duyuru bekler. *(Aşağıdaki tarihsel şartname arşiv amacıyla korunmuştur.)*
`ProcessMessage` (`src/main.cpp` içindeki `"headers"` veya `"block"`), zaman damgası `GetAdjustedTime() + 300` saniye içinde olan (hem `HEADERS` hem de `BLOCK` mesajlarında uygulanır) ve `"time-too-new"` hatası veren bir başlık/blokla karşılaştığında:
1. **Kriptografik Ön-Doğrulama (`IsFutureBlockPreVerified(header, pindexPrev)`)**: Blok `mapFutureBlocks` kuyruğuna eklenmeden önce `mapBlockIndex` üzerinde bilinen bir ebeveyn `pindexPrev` (`header.GetBlockTime() > pindexPrev->MinPastBlockTime()`) zorunlu tutulur ve şu kriptografik denetimler yürütülür:
   - `header.nVersion >= 11` için: `vAdamCoordinatorSig` ve `vAdamVRFProof` alanlarının `1..512` bayt aralığında olması ve `GetAdamMinerPool(nCandidateHeight - 1, ...)` içindeki yetkili bir doğrulayıcıya karşı `GetAdamSeed(pindexPrev)` ve `header.GetHash()` üzerinde `VerifyAdamOrDip3Signature` doğrulaması (`UPGRADE_DIP3` aktifken KTDIP3 deterministik Masternode'lar için boş `ecdsaSig` ile saf operatör `blsPubKeyOperator`; eski / madenci kulvarları için `VerifySelfContainedBLSSignedData` + `VerifyAdamVRFProof` + `VerifyAdamCoordinatorSig`).
   - `header.nVersion >= 12` için: `IsModelDActive(nCandidateHeight)` aktifken `vQuorumSig` alanının `1..4096` bayt aralığında olması ve aktif LLMQ kurulu üzerinde dinamik `2/3` BFT (`UPGRADE_HARDENING_V4` altında `llmq::GetQuorumThreshold(N) = floor(2N/3) + 1` ile `5 -> 9 -> 11 -> 15` ölçekli, `5'te 4`..`15'te 11`; V4 öncesi `5'te 3`..`15'te 8`) kompakt `CQuorumSignature::Verify(header.GetHash(), llmq::GetActiveQuorum(...), ...)` (`0x02` flat `99B` veya `0x03` hibrit başlangıç) doğrulaması (Model D öncesinde `<= 4096` bayt).
2. **Sınırlı Tahliye (`64` Kayıt), Tam Blok Koruması ve Ertelenmiş `AddInventoryKnown`**: `mapFutureBlocks` en fazla `64` kayıt tutar. Gelen `HEADERS` mesajları kuyrukta bekleyen tam bir `CBlock` (`!vtx.empty()`) kaydını ezmez; gelen tam bir `BLOCK` mesajı ise mevcut başlık kaydını yerinde tam bloğa yükseltir. Yeni bir hash için `mapFutureBlocks.size() >= 64` olduğunda, zaman damgası daha erkense kuyruktaki en uzak zaman damgalı kayıt tahliye edilir; `AlreadyHave(MSG_BLOCK)` tam blokları mevcut bildirirken `pfrom->AddInventoryKnown(inv)` çağrısı `ProcessFutureBlocks` içinde `ProcessNewBlock` çalışana kadar ertelenir.
3. **Periyodik İşleme ve Tam Konsensüs Doğrulaması (`ProcessFutureBlocks`)**: Zamanlayıcı, ebeveyni bilinmeyen `3.600` saniyeden eski yetim kayıtları temizler (`GetAdjustedTime() - block.nTime > 3600`) ve zamanı gelen blokları (`block.nTime <= pindexPrev->MaxFutureBlockTime()`) tam kriptografik konsensüs doğrulamasından (`ProcessNewBlockHeaders` / `ProcessNewBlock`) geçirir.

---

### 3. LLMQ Dinamik BFT Eşikli Geliştirici Hazinesi Yönetişimi (`SEC-09`)
`consensus.nTreasuryGovernanceStartHeight` yüksekliğinden (`CMainParams` / Mainnet ve `CTestNetParams` / Testnet üzerinde `200`, Regtest üzerinde `100`; bu yüksekliğin altındaki harcamalar `bad-txns-spend-devfund-early` ile reddedilir) itibaren `Params().DeveloperFundAddress()` (Mainnet üzerinde `KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP`, Testnet üzerinde `ktEooARF3HdV8w59LUc5jaHrS7GBL7974Uy`) adresine ait bir veya daha fazla UTXO'yu harcayan her işlem `VerifyDeveloperFundInput` (`src/validation_treasury.cpp`; `src/main.cpp` içindeki `CheckInputs` / `ConnectBlock` tarafından çağrılır) ile şu şekilde doğrulanır:

1. **Çok Girdili `txTmp.GetHash()` Normalizasyonu (`SEC-09`)**:
   - `Params().DeveloperFundAddress()` harcayan her girdi, `scriptSig` alanında üç yığın (stack) verisi taşır: `<ecdsaSig> <pubKey> <qsig>` (3'ten az veri `bad-txns-missing-quorum-sig`, bozuk serileştirme ise `bad-txns-malformed-quorum-sig` ile reddedilir).
   - LLMQ kurulunun imzaladığı kanonik işlem özetini (`txHash`) hesaplamak için doğrulayıcı, `Params().DeveloperFundAddress()` harcayan **tüm** girdilerden 3. push (`<qsig>`) verisinin çıkarıldığı (yalnızca `<ecdsaSig> <pubKey>` bırakıldığı) normalize edilmiş bir `txTmp` kopyası oluşturur ve `txHash = txTmp.GetHash()` değerini hesaplar.
2. **LLMQ Dinamik BFT Kurul İmzası ve Hazine Anahtarı Doğrulaması**:
   - `<qsig>` bayt dizisi dahili `blockHash` alanı olmaksızın doğrudan `CQuorumSignature` nesnesine (`FORMAT_COMPACT_AGG_BLS = 0x02` flat 99 baytlık O(1) sertifika veya `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03`) deserialize edilir.
   - `qsig.Verify(txTmp.GetHash(), quorum, ...)` fonksiyonu, harcama yüksekliğindeki aktif LLMQ kurulunun dinamik `2/3` BFT eşiği kadar (`llmq::GetQuorumThreshold(quorum.members.size())` / $\lfloor 2N / 3 \rfloor + 1$: `UPGRADE_HARDENING_V4` [Yükseklik `1`] altında `5 -> 9 -> 11 -> 15` ölçekli, `5'te 4` tabanlı ve `15'te 11`'e kadar) üyesinin BLS12-381 anahtarlarıyla `txHash` özetini imzaladığını (`CBLSSignature::Aggregate` eşleme kontrolüyle) doğrular; başarısız olursa işlem `bad-txns-invalid-quorum-sig` (`Misbehaving(100)`) ile reddedilir.
   - Son olarak `<ecdsaSig> <pubKey>` (`scriptSigOverride`), `CScriptCheck` tarafından `Params().GetConsensus().strTreasuryPubKey` açık anahtarına karşı doğrulanır.

## Geriye Dönük Uyumluluk
* Sentry Düğüm kurulumu tüm P2P eşleriyle uyumlu standart KRISTA Core yapılandırma parametrelerini kullanır.
* `SEC-09` kuralları Mainnet, Testnet ve Regtest üzerinde aktiftir (`v2.1.0.0`, `PROTOCOL_VERSION = 71002`; `v2.4.0.0` `PROTOCOL_VERSION = 71011` içinde `BLSDomain::LLMQ_TREASURY` ve `treasury` RPC paketi ile genişletilmiştir; `SEC-04` spekülatif gelecek blok kuyruğu `71001`'de kaldırılmıştır).

## Referans Uygulama
* Sentry Düğüm kurulum profili: `doc/Sentry_Node_Setup_TR.md`, `src/init.cpp` ve `src/net.cpp`.
* Gelecek Blok Kuyruğu *(71001'de kaldırıldı)*: daha önce `src/main.cpp` / `src/net_processing.cpp`.
* Geliştirici Hazinesi LLMQ doğrulaması, çok girdili normalizasyon ve RPC iş akışı: `src/validation_treasury.cpp` içindeki `VerifyDeveloperFundInput`, `src/main.cpp` içindeki `CheckInputs` ve `ConnectBlock`, `src/llmq.cpp` içindeki `CQuorumSignature::Verify` (`BLSDomain::LLMQ_TREASURY`), `src/rpc/treasury.cpp` ve `doc/Treasury_Governance_TR.md`.
