# KristaTech'te Çift Hatlı Masternode-Dışı Madenci Kaydı, BLS+PoP Anahtar Bağlama ve Kota-İzoleli Komite Seçimi

**Protokol Hedefi:** KristaTech Core `v2.0.0.1` (`PROTOCOL_VERSION = 71001`, KTIP-0006, KTIP-0009, KTIP-0010)  
**Uygulama Modülleri:** `src/adam.h`, `src/adam.cpp`, `src/main.cpp`, `src/rpc/mining.cpp`, `src/qt/kristatech/minerhubwidget.cpp`  
**Belge Sınıflandırması:** Biçimsel Doğrulayıcı Katılımı, Sybil Savunması ve Kota Tahsisi Şartnamesi

---

**Özet**

Komite temelli hibrit blokzincirleri temel bir katılım üçlemi (*onboarding trilemma*) ile karşı karşıyadır: izinsiz sıfır sermayeli giriş tekdüze piyangolarda yıkıcı Sybil taşkınlarına davetiye çıkarırken, yüksek sabit teminat eşikleri kaynakları kısıtlı CPU/GPU madencilerini merkezsiz doğrulamanın dışında bırakır. Bu çalışmada, KristaTech Core `v2.0.0.1` (`PROTOCOL_VERSION = 71001`, `KTIP-0009`) bünyesinde devreye alınan **Çift Yollu Masternode-Dışı Madenci Kaydı** ve **Çift Hatlı Komite Kota Seçimi** (`ElectDualTrackValidators`) mimarisi biçimselleştirilmektedir. Masternode dışı operatörler doğrudan UTXO ve mempool kabulünde doğrulanan üç açık iktisadi katman üzerinden ağa katılır: **`Coin-Lock` (`250 KRISTA` CLTV)**, **Fonlu `PoW-Lock` (`10 KRISTA` CLTV + CPU bulmacası)** ve kalıcı olarak açık **Sıfır-Coin `Açık-Giriş` (`0 KRISTA` + bekçi `0x01:0` girdisi + CPU bulmacası)**. `UPGRADE_HARDENING_V4` (`Yükseklik 1`) altında her kayıt betiği başına sahte-anahtar (*rogue-key*), çift-sahip ve hatlar arası kimlik kaçırmaya karşı dört katmanla (`CheckRegistrationBlsBinding`) doğrulanan zorunlu `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` ön ekini eklemelidir; CPU bulmacaları ise ayrık alan etiketleriyle (`"KRPL"/"POWLKv4"` ve `"KRZC"/"SYBILV4"`) BLS-bağlı 80 baytlık öngörüntü (`boundChallenge = SHA256D(challenge || blsPubKey)`) üzerinde 7 katmanlı özyinelemeli `HashX11KVS` özetleri çözer. Çok boyutlu hız denetimleri—`100` blokluk olgun UTXO girdi derinliği, hat başına bağımsız `1`/blok ve `1`/işlem kabul tavanları, `10` blokluk ve `100` blokluk meydan okuma güncelliği pencereleri, `MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 240` sınırı ve `ADAM_VRF_KEY_MATURITY = 100` blokluk olgunluk—kimlik öğütme ve öne geçme (*front-running*) saldırılarını bastırır. Son olarak `ElectDualTrackValidators`, Dengeli Model D'nin `15` koltuklu komitesini derleme anı `static_assert` değişmezleri (`8 >= T = 8 > 7` MN dışı koltuk) ve dört aşamalı sıralı taşma ile deterministik biçimde **`8` Aktif Masternode (`%32`) + `2` İzoleli Coin-Lock (`%8`) + `5` Açık PoW (`3` Fonlu PoW-Lock `%12` + `2` Ücretsiz Giriş `%8`)** biçiminde böler. Altı biçimsel teoremle BLS öne geçme bağışıklığı, saldırgan kayıt hızının kesin üst sınırları, `100`-blokluk UTXO bölme ve son-blok VRF öğütme direnci, Masternode yeter çoğunluk öz-yeterliliği, Coin-Lock dışlama bağışıklığı ve kalıcı `adamregcache_v3` soğuk başlangıç determinizmi kanıtlanmaktadır.

---

## 1. Giriş ve İzinsizlik-Sybil Üçlemi

KristaTech'in **ADAM (Merkeziyetsiz Yaklaşım Modeli)** gibi işbirlikçi İş Kanıtı / Hisse Kanıtı konsensüs çerçeveleri, tüm uygun ağ katılımcılarından dönen $M$-koltuklu bir doğrulayıcı komitesi seçimine dayanır (Dengeli Model D'de $M = 15$; Model D öncesinde $M = 11$) [1, 14]. Düğüm başına `4,200 KRISTA` gerektiren salt teminatlı bir Masternode sisteminde `0 KRISTA` ile başlayan bireysel CPU/GPU madencilerinin güvenilen havuzlara veya borsalara yaslanmadan ağa katılması olanaksızdır. Tersine, aday uygunluğunu her kayıtlı açık anahtarın eşit $1 / P$ seçilme olasılığı aldığı tek bir düz havuzda birleştirmek ise üç ölümcül zafiyet doğurur:

1. **Sıfır Maliyetli Sybil Komite Ele Geçirmesi:** Hiç hissesi bulunmayan bir saldırgan ucuz anahtar üretimiyle binlerce geçici açık anahtar kaydedip `15` koltuklu komiteyi doldurabilir, `4,200 KRISTA` Masternode operatörlerini dışlayabilir ve çözümleri alıkoyarak $T = 8$ yeter çoğunluk eşiğinde konsensüsü kilitleyebilir.
2. **Düşük Teminatlı İkame Baskısı (`250`, `10` ve `4,200 KRISTA`):** Fonlu katmanlar arasında dahi `250 KRISTA` `Coin-Lock` düğümlerinin sınırsız birikimi izinsiz Açık PoW madencilerini ezebilir ya da `10 KRISTA` kayıtları adanmış `4,200 KRISTA` Masternode altyapısına kıyasla orantısız blok üretim hakkı kapabilir.
3. **BLS Sahte-Anahtar Saldırıları ve Bulmaca Öne Geçmesi (*Front-Running*):** İşlem yayın anahtarlarının (ECDSA secp256k1) hızlı komite imzalama anahtarlarından (BLS12-381) ayrılması bir mempool değiştirme riski doğurur: CPU İş Kanıtı meydan okuması madencinin BLS kimliğine kriptografik olarak taahhüt vermezse, mempool'da geçerli bir nonce gören saldırgan özgün `blsPubKey`'i söküp kendi anahtarını takarak onay öncesinde komite kimliğini çalabilir.

KristaTech Core `v2.0.0.1` (`PROTOCOL_VERSION = 71001`, `KTIP-0006`, `KTIP-0009` ve `KTIP-0010` [13, 14] bütünleşimi) bu üçlemi betik, mempool, konsensüs anlık görüntüsü ve cüzdan otomasyonu katmanlarında eşzamanlı çözer. Her Masternode dışı anahtar bir Sahiplik Kanıtlı BLS12-381 kimliği bağlamalı (`UPGRADE_HARDENING_V4`), hatta özel `HashX11KVS` veya UTXO-olgunluk engellerini aşmalı, bağımsız blok-başı kabul tavanlarına uymalı, Koordinatör önceliği için `ADAM_VRF_KEY_MATURITY = 100` blok beklemeli ve derleme zamanı C++ `static_assert` kanıtlarıyla korunan sert `8 + 2 + 5` kota-izoleli hatlar içinde yarışmalıdır.

---

## 2. Zincir İçi Kayıt Betikleri, V4 BLS+PoP Sabitlemesi ve `HashX11KVS` Bulmacaları

### 2.1 Kanonik Hat Betikleri ve Zorunlu V4 BLS+PoP Ön Eki

Masternode dışı kayıt işlemleri, zincir içi kimlik üstverisini kanonik mutlak zaman kilidi saklamasıyla (`OP_CHECKLOCKTIMEVERIFY`, katı blok yüksekliği `< LOCKTIME_THRESHOLD = 500,000,000` ve `nLockHeight <= nHeight + 5,760` sınırıyla) birleştiren konsensüs-ayrıştırılmış çıktı betikleri (`src/adam.cpp` içinde `MatchCoinLockRegistration` ve `MatchPoWLockRegistration`) kullanır. **`UPGRADE_HARDENING_V4` (Ana ağ, Testnet ve Regtest üzerinde `Yükseklik 1`)** altında tüm kayıt çıktıları, zaman kilidi/P2PKH değerlendirmesinden önce `OP_2DROP` ile temizlenen iki öğeli bir BLS bağlama ön ekini başa eklemek ZORUNDADIR:

- **Coin-Lock Betiği (`MINER_REGISTRATION_LOCK_AMOUNT = 250 * COIN`):**
  $$\langle \text{blsPk}_{48} \rangle \;\langle \text{blsPoP}_{96} \rangle \;\texttt{OP\_2DROP}\; \langle \text{pk}_{33} \rangle \;\texttt{OP\_DROP}\; \langle \tau \rangle \;\texttt{OP\_CLTV}\; \texttt{OP\_DROP}\; \texttt{OP\_DUP}\; \texttt{OP\_HASH160}\; \langle h_{20} \rangle \;\texttt{OP\_EQUALVERIFY}\; \texttt{OP\_CHECKSIG}$$
- **Fonlu PoW-Lock (`POW_LOCK_REGISTRATION_AMOUNT = 10 * COIN`) ve Sıfır-Coin Açık-Giriş (`0 KRISTA`, bekçi girdi `0x01:0`):**
  $$\langle \text{blsPk}_{48} \rangle \;\langle \text{blsPoP}_{96} \rangle \;\texttt{OP\_2DROP}\; \langle \text{nonce}_{\text{LE32}} \rangle \;\langle \text{challenge}_{32} \rangle \;\langle \text{pk}_{33} \rangle \;\texttt{OP\_DROP}\; \texttt{OP\_DROP}\; \texttt{OP\_DROP}\; \langle \tau \rangle \;\texttt{OP\_CLTV}\; \texttt{OP\_DROP}\; \texttt{OP\_DUP}\; \texttt{OP\_HASH160}\; \langle h_{20} \rangle \;\texttt{OP\_EQUALVERIFY}\; \texttt{OP\_CHECKSIG}$$

### 2.2 Dört Katmanlı BLS Bağlama ve Alan-Ayrımlı `HashX11KVS` Öngörüntüleri

Mempool kabulünden (`src/main.cpp` içinde `AcceptToMemoryPoolWorker`), blok bağlantısından (`ConnectBlock`) veya etkin doğrulayıcı havuzu taramasından (`GetAdamMinerPool`) önce KristaTech, `CheckRegistrationBlsBinding` (`src/adam.cpp:109–165`) ile 7 katmanlı özyinelemeli `HashX11KVS` kayıt özetlemesini (`src/adam.cpp:388–459`) Algoritma 1'de biçimselleştirildiği biçimde yürütür:

```
Algoritma 1: V4 Kayıt BLS Bağlama ve HashX11KVS Bulmaca Doğrulaması
Girdi : minerPubKey (33B sıkıştırılmış), blsPk (48B), blsPoP (96B),
        nNonce (uint32), challenge (32B ata blockHash), hat track in {CL, PL, ZC},
        yükseklik H, ebeveyn pindexPrev, CoinsView pView, bayrak fCheckUniqueness
Çıktı : Konsensüs hata koduyla Geçerli/Ret

1.  CheckRegistrationBlsBinding(minerPubKey, blsPk, blsPoP, H, pindexPrev, pView):
      a. Eğer !blsPk.IsValid() veya !blsPoP.IsValid() ise reddet("bad-txns-minerreg-missing-bls")
      b. Eğer !blsPoP.VerifyPoP(blsPk) ise reddet("bad-txns-minerreg-bls-pop")
      c. Eğer fCheckUniqueness ise:
           - Çatal-farkında PinnedBLSEntry (IsBLSPubKeyPinnedToOther): != anahtara bağlıysa reddet
           - KTDIP3 evodb mnList.GetMNByOperator(blsPk): pubKeyOwner != minerPubKey ise reddet
           - Etkin GetAdamMinerPool(nPoolHeight, pView) poolBlsKeys: != anahtara bağlıysa reddet
           -> herhangi bir çakışma "bad-txns-minerreg-dup-bls" ile reddeder
2.  Eğer track == CL (Coin-Lock) ise: nValue >= 250 * COIN doğrula ve geçerli döndür
3.  BuildRegistrationHeaderPrefix (track in {PL, ZC} için):
      a. BLS-bağlı meydan okuma hesapla: boundChallenge <- SHA256D(challenge || blsPk)
      b. Eğer track == PL (Fonlu PoW-Lock, >= 10 * COIN) ise:
           pindexChallenge->nHeight >= H - 100 zorunlu kıl ("bad-txns-powlock-stale-challenge")
           buf[0..79] <- "KRPL"[4] || boundChallenge[32] || minerPubKey[33] || "POWLKv4"[7] || LE32(nNonce)[4]
           target <- GetMinerPoWLimit(networkId)       // Main: 15-bit, Test: 13-bit, Reg: 8-bit
         Aksi hâlde (track == ZC, Sıfır-Coin 0 KRISTA):
           Zincirde son 10 blok (mempool kabulünde 8 blok) içinde challenge zorunlu kıl
           buf[0..79] <- "KRZC"[4] || boundChallenge[32] || minerPubKey[33] || "SYBILV4"[7] || LE32(nNonce)[4]
           target <- GetZeroCoinPoWLimit(networkId)    // Main: 15-bit, Test: 12-bit, Reg: 8-bit
      c. digest <- HashX11KVS(buf, buf + 80)           // 7 katmanlı özyinelemeli 127-dallı X11KV
      d. digest <= target zorunlu kıl ("bad-txns-powlock-invalid")
```

V4 (`v2.0.0.1`) içindeki kritik kriptografik gelişim dikkat çekicidir: Eski `"POWLKv2"` ve `"SYBILV2"` doğrudan ham `challenge[32]` özetini kullanırken V4 (`"POWLKv4"` / `"SYBILV4"`), `BuildRegistrationHeaderPrefix` aracılığıyla `challenge[32]` yerine `boundChallenge = SHA256D(challenge || blsPubKey)` koyarak `HashX11KVS` öncesi 80 baytlık PoW başlığının içine madencinin 48 baytlık BLS açık anahtarını geri döndürülemez biçimde mühürler.

**Teorem 1 (BLS Sahte-Anahtar Direnci, Öne Geçme Bağışıklığı ve Hatlar Arası Alan Ayrımı).** *BLS12-381 Sahiplik Kanıtı (PoP) sağlamlığı, SHA-256D çakışma direnci ve `HashX11KVS` öngörüntü/zorluk sertliği varsayımları altında:*
1. *(Sahte-Anahtar ve Katmanlar Arası Gasp Bağışıklığı)* *Hiçbir saldırgan, toplu eşleme imzalarında anahtar iptaline yol açan sahte bir BLS anahtarı kaydedemez veya yeni bir `minerPubKey` altında üçüncü bir tarafın etkin Masternode operatör BLS anahtarını ya da `poolBlsKeys` kimliğini yeniden kullanamaz.*
2. *(Mempool PoW Öne Geçme Bağışıklığı)* *V4 `boundChallenge = SHA256D(challenge || blsPubKey)` altında, mempool'da onaylanmamış bir kayıt işlemini yakalayan saldırgan `blsPk_A != blsPk_V` veya `pk_A != pk_V` ile değiştirirken kurbanın bulduğu `(nNonce, challenge)` çözümünü beklenen $2^{15}$ maliyetli yepyeni bir `HashX11KVS` bulmacasını çözmeden yeniden kullanamaz.*
3. *(Hatlar Arası Bulmaca Yeniden-Kullanılmazlığı)* *Ayrık 4 baytlık önekler (`"KRPL"` ve `"KRZC"`) ile 7 baytlık sonekler (`"POWLKv4"` ve `"SYBILV4"`), Fonlu PoW-Lock nonce çözümlerini Sıfır-Coin Açık-Giriş kayıtlarına aktarılamaz kılar ve bunun tersini de önler.*

*İspat Taslağı.* Algoritma 1 satır 1b gereği her kayıt kabul öncesinde `blsPoP.VerifyPoP(blsPk)` doğrulamasından geçer; bu da toplu eşlemelere karşı sahte-anahtar inşasını önler (`VerifyAdamOrDip3Signature` daha sonra çatal-farkında `PinnedBLSEntry` içinde izlenen o sabitlenmiş BLS anahtarıyla imzalamayı dayatır). Katmanlar arası benzersizlik denetimi (satır 1c ve `src/main.cpp:3967` blok içi tekrar kontrolü) çatal sabitlerini, `evodb` KTDIP3 operatörlerini ve etkin `GetAdamMinerPool` bağlarını tarayarak sahipler arası BLS kopyalamasını çürütür (**1**). `blsPk` veya `minerPubKey` değerlerinden birini değiştirmek 80 baytlık `HashX11KVS` başlığındaki `boundChallenge = SHA256D(challenge || blsPk)` (`buf[4..35]`) veya `buf[36..68]` alanını değiştirdiğinden, çalınan nonce'un yeniden kullanımı Ana ağda yalnızca $2^{-15}$ olasılıkla geçerli olur ve O(1) tanık ikamesi yerine tam beklenen $32{,}768$ `HashX11KVS` özetini yeniden hesaplatır (**2**). Ayrık `"KRPL"`/`"POWLKv4"` ve `"KRZC"`/`"SYBILV4"` etiketleri `0..3` ve `69..75` bayt konumlarının hatlar arasında asla çakışmamasını güvenceler (**3**). $\blacksquare$

**Tablo 1.** *Kesin Hat Betik Düzenleri, Öngörüntü Alanları, Zorluk Hedefleri ve Konsensüs Hata Kodları (`v2.0.0.1`).*

| Hat | Kilit Teminatı | 80-Bayt `HashX11KVS` Öngörüntüsü | Hedef Bit (Main / Test / Reg) | Başlıca Ret Kodları (`src/adam.cpp`, `src/main.cpp`) |
| :--- | :---: | :--- | :---: | :--- |
| **`Coin-Lock` (`1B`)** | `>= 250 KRISTA` | *(Yok — salt CLTV + BLS+PoP)* | `N/A` | `bad-txns-coinlock-amount-too-small`, `bad-txns-coinlock-input-immature`, `bad-txns-too-many-coinlock`, `bad-blk-too-many-coinlock` |
| **Fonlu `PoW-Lock` (`2A`)** | `>= 10 KRISTA` | `"KRPL"[4] \|\| SHA256D(chal \|\| blsPk)[32] \|\| pk[33] \|\| "POWLKv4"[7] \|\| LE32(nonce)[4]` | **`15`** / `13` / `8` (`0001ffff...` Main) | `bad-txns-powlock-amount-too-small`, `bad-txns-powlock-input-immature`, `bad-txns-powlock-stale-challenge`, `bad-txns-powlock-invalid`, `bad-blk-too-many-powlock` |
| **Sıfır-Coin `Açık-Giriş` (`2C`)** | `0 KRISTA` (`0x01:0` girdi) | `"KRZC"[4] \|\| SHA256D(chal \|\| blsPk)[32] \|\| pk[33] \|\| "SYBILV4"[7] \|\| LE32(nonce)[4]` | **`15`** / `12` / `8` (`0001ffff...` Main) | `bad-txns-zerocoin-key-already-active`, `bad-blk-too-many-zerocoin-pow` |
| **Tüm V4 Kayıt Hatları** | Hata bağlı | Zorunlu `<blsPk(48B)> <blsPoP(96B)> OP_2DROP` ön eki | Eşleme PoP doğrulamalı | `bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls` |

---

## 3. Anti-Sybil Hız Sınırları, UTXO Olgunluğu ve VRF Öğütme Savunması

Kriptografik bağlamaya ek olarak komite etkisi üretmeye çalışan bir saldırgan, Tablo 2'de özetlenen dört ortogonal konsensüs darboğazıyla karşılaşır:

1. **Blok ve İşlem Başına Ayrıştırılmış Yuva Tavanları (`1`'er Adet):** Konsensüs (`CheckBlock`, `ConnectBlock`), mempool (`AcceptToMemoryPoolWorker`) ve blok inşası (`CreateNewBlock`) kayıt işlemi başına en fazla `1` çıktıya ve **her hat için bağımsız olarak blok başına en fazla `1` işleme** izin verir (`ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1`, `ADAM_MAX_POW_LOCK_TX_PER_BLOCK = 1` ve blok başına `1` Sıfır-Coin PoW). Fonlu `PoW-Lock` (`10 KRISTA`) kotasının Sıfır-Coin (`0 KRISTA`) kotasından ayrılması, ücretsiz `0 KRISTA` spam patlamalarının meşru `10 KRISTA` kayıtlarını asla aç bırakmamasını güvenceler.
2. **Asgari Girdi UTXO Derinliği (`100` Onay):** Bir `Coin-Lock` (`ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100`) veya `PoW-Lock` (`ADAM_POW_LOCK_MIN_INPUT_DEPTH = 100`) işlemini fonlayan her girdi $\ge 100$ blok onayına sahip olmalıdır; bu da tek blokta UTXO parçalama saldırılarını önler.
3. **Meydan Okuma Güncelliği ve Sıfır-Coin Havuz Tavanı:** Fonlu `PoW-Lock` meydan okumaları `100` blok sonra geçersizleşirken, Sıfır-Coin meydan okumaları zincirde yalnızca **`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V2 = 10` blok** (mempool'da `8` blok) geçerlidir. Dahası Sıfır-Coin kimlikleri **`240`-blokluk** kısa kiralarla (Ana ağ `~2` saat; Model D sonrası Testnet/Regtest `50` blok) sona erer ve havuz Fairness altında en fazla **`MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 240`** en yeni benzersiz anahtarı tutar (eski V2 `16`).
4. **`100`-Blokluk Koordinatör VRF Anahtar Olgunluğu (`ADAM_VRF_KEY_MATURITY = 100`):** `SelectAdamNodes` veya PoBLS yedek sıralamasını (`RankValidatorsByPoBLSDistance`) hedefleyen son-blok uyarlanabilir anahtar öğütmesini önlemek amacıyla `src/adam.cpp:850, 1050` kayıtlı herhangi bir anahtarın `maturedCandidates` kümesine girmesi için `currentRefHeight + 1 - registrationHeight >= 100` şartını zorunlu kılar (yalnızca hiç olgun fonlu doğrulayıcı yoksa olgunlaşmamış anahtarlara düşer).

**Teorem 2 (Saldırgan Kayıt Debisi ve Havuz Doygunluğu Üst Sınırı).** *Ana ağda eşzamanlı etkin Masternode-dışı kimlik sayısını azamileştirmeye çalışan yüksek hesaplama güçlü bir Sybil saldırganı için:*
1. *(Hız-Sınırlı Kira Doygunluğu)* *Herhangi bir `2,880`-blokluk (`24`-saatlik) Ana ağ fonlama döngüsünde blok düzeyindeki kayıt yuvalarının `%100`'ünü ele geçiren bir saldırgan en fazla `2,880` Coin-Lock anahtarı ($2{,}880 \times 250 = 720{,}000\text{ KRISTA}$ kilitli) ve `2,880` Fonlu PoW-Lock anahtarı ($2{,}880 \times 10 = 28{,}800\text{ KRISTA}$ kilitli + $2{,}880 \times 2^{15} \approx 9{,}4 \times 10^7$ `HashX11KVS` değerlendirmesi) sokabilir; eşzamanlı etkin Sıfır-Coin kimlikleri ise kesin olarak $\min(240\text{ kira bloğu} \times 1, \texttt{MAX\_ZEROCOIN\_BOOTSTRAP\_MINERS\_FAIRNESS}) = 240$ anahtarla (pencere başına yakl. $3{,}93 \times 10^6$–$7{,}86 \times 10^6$ `HashX11KVS` özeti) sınırlıdır.*
2. *(Hatlar Arası Aç-Bırakmama)* *Blok başına kotalar `(CoinLockCount, FundedPowCount, ZeroCoinCount)` değerlerini bağımsız (`<= 1`) saydığından, Sıfır-Coin kanalını doldurmak Fonlu PoW-Lock veya Coin-Lock blok kabul kapasitesinin `%0`'ını tüketir.*

*İspat Taslağı.* Sav (1), hat başına blok başı `1` izinli kaydın (`src/main.cpp:3984, 4024, 4033`) aktif kira süresiyle (`Coin-Lock`/`PoW-Lock` için `nRegPeriod = 2,880` blok ve Sıfır-Coin için `ADAM_ZEROCOIN_POW_REG_PERIOD_V2 = 240` blok) çarpılması ve benzersiz Sıfır-Coin sayısının `MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 240` ile kesilmesinden doğrudan elde edilir (`src/adam.cpp:834–835`). Sav (2), `CheckBlock` içinde `nZeroCoinPowCount > 1`, `nCoinLockCount > ADAM_MAX_COIN_LOCK_TX_PER_BLOCK` ve `nPowLockCount > ADAM_MAX_POW_LOCK_TX_PER_BLOCK` sayaçlarının ayrık denetlenmesiyle kanıtlanır. $\blacksquare$

**Teorem 3 (UTXO Bölme Direnci ve Uyarlanabilir VRF Anahtar-Öğütme Bağışıklığı).** *`ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100`, `ADAM_POW_LOCK_MIN_INPUT_DEPTH = 100`, `ADAM_ZEROCOIN_CHALLENGE_WINDOW_V2 = 10` ve `ADAM_VRF_KEY_MATURITY = 100` sabitleri altında: (i) taze bir UTXO'ya sahip bir balina `1 -> k` UTXO bölmesiyle `< 100` blok (`~50` dakika Ana ağ) içinde fonlu koltuklarını çoğaltamaz; ve (ii) $H - 1$ yüksekliğinde ebeveyn entropisi `Seed_H` gözlemleyen hiçbir saldırgan, $H - 1$ bloğunda veya mempool'da özel bir anahtar kaydederek $H$ yüksekliğindeki Koordinatör VRF veya PoBLS bilet mesafesini anında yönlendiremez.*

*İspat Taslağı.* $H_0$ yüksekliğinde üretilen her bölme çocuk UTXO'su `coin.nHeight = H_0` alır ve izleyen `99` blok boyunca hem mempool (`src/main.cpp:695, 707`) hem `ConnectBlock` (`src/main.cpp:2503, 2517`) içinde `H - H_0 >= 100` denetiminde başarısız olur (**i**). Benzer şekilde $H$ bloğu için `coordinatorOut` veya PoBLS eşitlik bozma sırasını seçerken `SelectAdamNodes` anahtarların `maturedCandidates` listesine girmesi için `(currentRefHeight + 1) - registrationHeight >= 100` şartını (`src/adam.cpp:1050`) arar; ebeveyn rastgeleliği `Seed_H` `100` blok önceden bilinmeyen gelecek `VRFProof` çıktılarına ardışık bağlı olduğundan reaktif anahtar öğütmesi imkânsızdır (**ii**). $\blacksquare$

**Tablo 2.** *Anti-Sybil Konsensüs Limitleri, Meydan Okuma Pencereleri, Kira Süreleri ve Olgunluk Sabitleri (`src/adam.h`, `src/adam.cpp`, `src/main.cpp`).*

| Konsensüs Parametresi | Coin-Lock (`250 KRISTA`) | Fonlu PoW-Lock (`10 KRISTA`) | Sıfır-Coin Açık-Giriş (`0 KRISTA`) |
| :--- | :---: | :---: | :---: |
| **Azami Çıktı / İşlem & İşlem / Blok** | `1` / `işlem`, **`1`** / `blok` | `1` / `işlem`, **`1`** / `blok` (bağımsız) | `1` (`0x01:0`), **`1`** / `blok`, **`1`** / `mempool` |
| **Girdi UTXO Onay Derinliği** | `100` onay | `100` onay | `N/A` (bekçi `0x01:0` istisnası) |
| **Meydan Okuma Penceresi Güncelliği** | `N/A` | `<= 100` blok | Zincirde **`10`** blok (mempool `8`) |
| **Etkin Kira TTL (`Ana ağ` / `Test-Reg Model D`)** | `2,880` (`~24s`) / `100` (`+20` cüzdan payı) | `2,880` (`~24s`) / `100` (`+20` cüzdan payı) | `240` (`~2s`) / `50` (`+20` cüzdan payı) |
| **Havuz Tavanı ve Cüzdan Başı Sınır** | Sınırsız havuz / **`1`** etkin koltuk/cüzdan | Sınırsız havuz / **`1`** PoW koltuğu/cüzdan | **`240`** en yeni anahtar (`Fairness`) / aynı `1` PoW koltuğu |
| **Koordinatör VRF Anahtar Olgunluğu** | **`100`** blok (`ADAM_VRF_KEY_MATURITY`) | **`100`** blok (`ADAM_VRF_KEY_MATURITY`) | Fairness altında **`0`** Koordinatör VRF ağırlığı |

---

## 4. Çift Hatlı (`8 + 2 + 5`) Komite Kota İzolasyonu ve Sıralı Taşma

### 4.1 Deterministik Kota Bölüşümü (`ElectDualTrackValidators`)

Ana ağ ve Testnet'te `consensus.nAdamDualTrackHeight = 200` (Regtest'te `1`) noktasında etkinleşen ve `UPGRADE_MODELD` (Blok `200`) ile `15` koltuğa genişleyen `ElectDualTrackValidators` (`src/adam.cpp:1390–1505`), $\text{SHA256D}(\text{Seed}_H \parallel \text{PubKey}_i)$ ile sıralanmış adayları derleme anında (`src/adam.h`) ve çalışma zamanında (`src/chainparams.cpp`) doğrulanan sabit kotalara ayırır (Algoritma 2):

```
Algoritma 2: Kota-İzoleli Çift Hatlı Seçim ve 4 Aşamalı Taşma (ElectDualTrackValidators)
Girdi : VRF-sıralı rankedPool (Koordinatör hariç), havuz sınıf kümeleri,
        düzen bayrağı (Model D M = 15 ve Model D öncesi 11), fOpenEntry (yükseklik >= 1)
Çıktı : Seçilen birincil komite vSelectedMinersOut (boyut <= M) ve vStandbyMinersOut

1.  Hat hedeflerini belirle:
      Model D (M=15): MN = 8, CoinLock = 2, FundedOpenPoW = 3, ZeroCoin = 2  (AçıkPoW toplam = 5)
      Model D öncesi (11): MN = 7, CoinLock = 1, FundedOpenPoW = 2, ZeroCoin = 1 (AçıkPoW = 3)
2.  rankedPool listesini VRF sırasını koruyarak ayrık vektörlere böl:
      vPrimaryCol (4,200 MN'ler), vSecondaryCol (250 CoinLock),
      vFundedPoW (10 PoW-Lock), vBootstrap (Blok 1..199), vZeroCoin (0 Açık-Giriş)
3.  Kur: vOpenPow <- vFundedPoW || vBootstrap (!fOpenEntry ise sona vZeroCoin ekle)
4.  Birincil kotaları al:
      nTakeMN <- min(|vPrimaryCol|, MN), nTakeCL <- min(|vSecondaryCol|, CoinLock),
      nTakeZC <- fOpenEntry ? min(|vZeroCoin|, ZeroCoin) : 0,
      nTakeOpenPoW <- min(|vOpenPow|, OpenPoW_total - nTakeZC)
5.  // Yalnızca toplam seçilen < M ise sıralı dinamik taşma:
      nRem <- M - (nTakeMN + nTakeCL + nTakeOpenPoW + nTakeZC)
      Geçiş 1: nRem'i ek vPrimaryCol içinden doldur (önce 4,200 KRISTA Aktif MN'ler)
      Geçiş 2: nRem'i ek vOpenPow içinden doldur (10 KRISTA PoW-Lock -> Bootstrap)
      Geçiş 3: nRem'i ek vZeroCoin içinden doldur (0 KRISTA Açık-Giriş)
      Geçiş 4: nRem'i ek vSecondaryCol içinden doldur (250 KRISTA CoinLock YALNIZ SON ÇARE)
6.  vSelectedMinersOut ve aynı (MN->PoW->CL) sırasıyla vStandbyMinersOut listesini üret.
```

KristaTech bu sınırları sert derleme-zamanı denetimleri (`static_assert`, `src/adam.h`) olarak kilitler:
- `ADAM_MODELD_MASTERNODE_TRACK_QUOTA (8) + ADAM_MODELD_COIN_LOCK_TRACK_QUOTA (2) == 10`
- `ADAM_MODELD_COLLATERALIZED_TRACK_QUOTA (10) + ADAM_MODELD_OPEN_POW_TRACK_QUOTA (5) == 15`
- `ADAM_MODELD_MASTERNODE_TRACK_QUOTA (8) >= ADAM_MODELD_MAX_CONSENSUS_THRESHOLD (8)`
- `ADAM_MODELD_MIN_RELAXED_THRESHOLD (8) > ADAM_MODELD_COIN_LOCK_TRACK_QUOTA (2) + ADAM_MODELD_OPEN_POW_TRACK_QUOTA (5)`

**Teorem 4 (Derleme-Zamanı Masternode Öz-Yeterliliği ve MN-Dışı Ele Geçirme İmkânsızlığı).** *Dengeli Model D altında:*
1. *(MN Öz-Yeterliliği)* *Zincir üzerinde `>= 8` Aktif Masternode (`4,200 KRISTA`) etkin olduğu her durumda, seçilen Masternode koltukları tek başına taban konsensüs eşiği $T = 8$'e ulaşır; böylece tüm `7` MN dışı doğrulayıcı (`2` Coin-Lock + `5` Açık PoW) bulmaca çözümlerini kötü niyetle saklasa dahi kesintisiz blok üretimi sürer.*
2. *(Sıfır MN-Dışı Bizans Ele Geçirmesi)* *Aktif MN havuzu `>= 8` üyeye sahip olduğu sürece `250 KRISTA` Coin-Lock, `10 KRISTA` PoW-Lock ve `0 KRISTA` Sıfır-Coin doğrulayıcılarından oluşan hiçbir koalisyon—saldırganlar MN dışı anahtarların `%100`'ünü kontrol etse dahi—dürüst veya taşma Masternode katılımı olmadan geçerli bir Model D yeter çoğunluğu ($T = 8, T_{\min} = 8$) kuramaz.*

*İspat Taslağı.* Algoritma 2 adım 4 ve derleme anı `static_assert` değişmezleri (`src/adam.h`, `src/chainparams.cpp:144–146`) uyarınca Hat 1A Aktif Masternode'lara `8` ayrılmış birincil koltuk tahsis eder (`8 >= T = 8`); bu da $|\text{MN}| \ge 8$ iken öz-yeterliliği güvenceler (**1**). Tersine MN dışı birincil koltukların toplamı `2` Coin-Lock + `5` Açık PoW = `7 < 8`'dir ve Algoritma 2 Geçiş 1–4 aktif MN'ler tükenmeden boş yuvalara ek `Coin-Lock` veya `Açık PoW` taşmasına izin vermez. Dolayısıyla `|\text{vPrimaryCol}| \ge 8` kaldığı sürece MN dışı koltuklar kesin olarak `<= 7 < T_{\min} = 8` ile sınırlıdır (**2**). $\blacksquare$

**Teorem 5 (Coin-Lock Dışlama Bağışıklığı ve Kalıcı Açık-Giriş Koruması).** *`nAdamOpenEntryHeight = 1` sonrası tüm aktif havuz boyutları için:*
1. *(Sıfır `Coin-Lock` Dışlaması)* *`250 KRISTA` Coin-Lock anahtarlarını keyfi olarak artırmak ($n_{\text{CL}} \to \infty$), Açık PoW adayları mevcut olduğu sürece Açık PoW madencilerini kendilerine ayrılan `5` Hat 2 koltuğunun (`3` Fonlu `10 KRISTA` + `2` Ücretsiz `0 KRISTA`) hiçbirinden mahrum bırakamaz.*
2. *(Kalıcı Sıfır-Sermayeli Erişim)* *`nAdamOpenEntryHeight = 1` değeri fonlu doğrulayıcı havuzunun boyutundan (`>= 17`) bağımsız olarak `fOpenEntry = true` ayarladığından, `UPGRADE_FAIRNESS` altında Eşit İş -> Eşit Ödeme kazanan en az `2` komite koltuğu (`2 x %4.00 = %8.00` net ödül) sermaye, havuz veya borsa gerektirmeksizin `0 KRISTA` Açık-Giriş madencilerine sürekli açık kalır.*

*İspat Taslağı.* Algoritma 2 adım 4 içinde `nTakeCL` kesin olarak `2` ile sınırlandırılır (`Alt-Hat 1B`) ve `vSecondaryCol` içindeki seçilmemiş Coin-Lock anahtarları `vOpenPow` dışında tutularak yalnızca **Geçiş 4** aşamasına (ancak `vPrimaryCol`, `vOpenPow` ve `vZeroCoin` toplamı `15`'e ulaşamadığında tetiklenir) bırakılır (**1**). `fOpenEntry == true` iken Adım 4 deterministik olarak `nTakeZC = min(|vZeroCoin|, 2)` değerini `|vPrimaryCol|` veya `|vFundedPoW|` sayılarından bağımsız seçerek her `0 KRISTA` Açık-Giriş koltuğunun `60% / 15 = 4.00%` eşit paya erişmesini korur (**2**). $\blacksquare$

**Tablo 3.** *Dengeli Model D (`8 + 2 + 5`) ve Model D Öncesi (`7 + 1 + 3`) Kotalar, Taşma Önceliği ve İktisadi Paylar.*

| Hat / Katman | Model D Öncesi (`11` Koltuk, `%75`) | Dengeli Model D (`15` Koltuk, `%60`) | Sermaye Ağırlığı (`VRF`) | Taşma Önceliği | Net Blok Payı (`%93` $R$) |
| :--- | :---: | :---: | :---: | :---: | :---: |
| **Alt-Hat 1A: Aktif MN (`4,200`)** | `7` koltuk | **`8` koltuk** | `4,200` (`>= %55` tabanı) | Birincil + Taşma **Geçiş 1** | **`%32.00`** (`8 x %4.00`, + MN/LLMQ/Koord) |
| **Alt-Hat 1B: Coin-Lock (`250`)** | `1` koltuk | **`2` koltuk** (izoleli) | `250` (PL'ye karşı `25:1`) | **Geçiş 4 (Yalnız Son Çare)** | **`%8.00`** (`2 x %4.00`) |
| **Hat 2A: Fonlu PoW-Lock (`10`)** | `2` koltuk | **`3` koltuk** | `10` | **Geçiş 2** (`Bootstrap` ardından) | **`%12.00`** (`3 x %4.00`) |
| **Hat 2C: Açık-Giriş PoW (`0`)** | `1` koltuk | **`2` koltuk** (kalıcı) | `0` (`sıfır Koord VRF`) | **Geçiş 3** | **`%8.00`** (`2 x %4.00`, Eşit İş -> Eşit Ödeme) |

---

## 5. Kalıcı Önbellek (`adamregcache_v3`), Cüzdan Otomasyonu ve Miner Hub

### 5.1 Soğuk Başlangıç Kayıt İndeksi (`adamregcache_v3`) ve Bekçi `0x01:0` Güvenliği

Soğuk yeniden başlatmada etkin `Coin-Lock`, `PoW-Lock` ve `Sıfır-Coin` kayıtları ile V4 `blsPubKey` sabitlerini yeniden kurmak için diskten on binlerce tarihsel bloğu taramak düğüm açılışını ve RPC sorgularını (`getadamminers`) yavaşlatırdı. KristaTech tarihsel blok taramalarını özel bir kalıcı LevelDB deposu olan **`adamregcache_v3`** (`UPGRADE_HARDENING_V4` altında `blsPubKey` içeren `CCachedBlockRegEntry` kayıtları) ve `blockHash` + aktif-zincir üyelik yüklemlerini izleyen çatal-farkında `PinnedBLSEntry` ile ortadan kaldırarak yetim blokların meşru bir anahtarın BLS bağını kilitlemesini önler.

Sıfır bakiyeli Sıfır-Coin `0x01:0` çıktıları için `wallet.dat` ve `CheckTransaction` hedefli güvenlik değişmezleri korur: (a) konsensüs yalnızca `HashX11KVS` `"SYBILV4"` eşiğini ve blok başına `1` sınırını sağlayan Sıfır-Coin çıktılarına muafiyet tanır; (b) `wallet.dat` bekçi `0x01:0` girdilerine coinbase girdileriyle özdeş muamele eder (sahte çift harcama çakışma kilitlerini önler) ve Sıfır-Coin işlemlerini cüzdana kesinlikle **yalnızca mempool kabulü başarılı olduktan sonra** yazar.

### 5.2 Otomatik Cüzdan Durum Makinesi (`AutoRegisterMiner`) ve Qt Miner Hub

Blok üretimi etkinleştirildiğinde (`setgenerate true` veya `gen=1`), `BitcoinMiner` (`src/miner.cpp`) arka plan kaydını yalnızca `!amnodeman.GetActiveMasternodesCopy().empty()` ile kapılar (yerel MN bulunmayan düğümleri engellemez) ve Algoritma 3'ü (`AutoRegisterMiner`) yürütür:

```
Algoritma 3: Otomatik Hat-Dengeli Kayıt ve Terfi Motoru (AutoRegisterMiner)
Girdi : Düğüm IBD durumu, cüzdan kilit durumu, GetAdamMinerPoolDetailed(H), olgun bakiyeler,
        lastBroadcastRegHeight
Çıktı : Otomatik kayıt yayını (gerekirse) veya sessiz dönüş

1.  Bekle: IsInitialBlockDownload() ise veya (H - lastBroadcastRegHeight < 50) ise  // Spam koruması
2.  Cüzdanın hatlardaki etkin & bekleyen kayıtlarını tara:
      - Cüzdanda kalan süresi Ana ağ > 240 blok (Model D sonrası Test/Reg > 15 blok) olan etkin
        FONLU koltuk (MN, CoinLock veya Fonlu PoW-Lock) varsa sessizce dön
3.  Cüzdan kilidini kontrol et ve deterministik minerBlsKey + blsPoP (SignPoP) üret/getir
4.  CCoinControl ile olgun (>= 100-onay) harcanabilir bakiye B_mature hesapla:
      a. [Otomatik Coin-Lock Hat 1B]:
         IsModelDActive(H) [H >= 200] VE B_mature >= 250.01 KRISTA VE
         (kendi süresi dolan Coin-Lock'unu yeniliyor VEYA (etkin/bekleyen CL < 2 VE Fonlu PoW >= 3)) ise:
           250 KRISTA Coin-Lock gönder (kilit = H + nRegPeriod + 20 = Ana ağ H + 2900)
      b. [Otomatik Fonlu PoW-Lock / Terfi 0 -> 10 KRISTA]:
         Aksi hâlde B_mature >= 10.01 KRISTA ise:
           Arka plan iş parçacığında asenkron HashX11KVS("KRPL"..."POWLKv4") çöz
           10 KRISTA PoW-Lock gönder (0-KRISTA koltuğu dilediği an terfi ettirir; H + 2900)
      c. [Sıfır-Coin Kalıcı Açık-Giriş Hat 2C]:
         Aksi hâlde cüzdanın etkin fonlanmamış koltuğu YOKSA ve (H >= nAdamOpenEntryHeight [1] veya
         GetFundedAdamMinerPoolCount() < GetAdamMinersCount(H+1) + 2) ise:
           HashX11KVS("KRZC"..."SYBILV4") çöz ve 0-KRISTA kaydı gönder (kilit = H + 260 Ana ağ)
```

**Teorem 6 (Bekçi `0x01:0` Çakışmasızlık Sağlamlığı ve Önbellek Tutarlılığı).** *Düğüm yeniden başlatmaları, zincir yeniden düzenlemeleri ve otomatik `0 -> 10 KRISTA` terfileri boyunca:*
1. *(Sıfır Sahte Çakışma)* *`0x01:0` girdisine `wallet.dat` içinde çakışmasız bekçi girdi muamelesi yapılması ve kalıcılığın mempool sonrasına bağlanması harcanabilir UTXO bozulmasını imkânsız kılar ve sınırsız MN yanında cüzdan başına en fazla `1` etkin PoW (`0` veya `10 KRISTA`) ile `1` etkin `250 KRISTA` Coin-Lock koltuğunu kesin izole eder.*
2. *(Reorg ve Soğuk-Başlangıç Değişmezliği)* *`PinnedBLSEntry` sabitleri `MakeActiveChainPinPredicate` ile doğrulanan belirli `blockHash` kayıtlarına bağladığından ve `adamregcache_v3` blok düzeyi girdileri indekslediğinden, kopan çatallar kazanan zincirdeki dürüst anahtarları kilitlemez ve soğuk başlangıç sorguları milisaniyede tam konsensüs havuzunu yeniden kurar.*

*İspat Taslağı.* Standart cüzdan UTXO'ları Sıfır-Coin işlemleri (`nValue == 0`, tekil `vin[0] = 0x01:0`) tarafından hiçbir zaman harcanmadığından, `0x01:0` öğesini UTXO çakışma haritalarından muaf tutup cüzdan yazımını `AcceptToMemoryPoolWorker` başarısına koşullamak kabul edilmemiş işlemlerin `wallet.dat`'ı kirletmesini önler (**1**). Ayrıca `CheckRegistrationBlsBinding`, `MakeActiveChainPinPredicate(pindexPrev)` çağırarak artık `chainActive` üzerinde yer almayan `blockHash` sabitlerini dinamik biçimde yoksayar; bu da çatal kurtarmayı ve `adamregcache_v3` okumalarıyla doğrusal blok taraması arasındaki deterministik özdeşliği korur (**2**). $\blacksquare$

**Tablo 4.** *Operasyonel Arayüz Özeti: JSON-RPC, Otomatik Cüzdan Mantığı ve Qt Miner Hub (`src/rpc/mining.cpp`, `src/qt/kristatech/minerhubwidget.cpp`).*

| Arayüz Katmanı | Sunulan Giriş Noktası / Özellik | Yetenekler ve Güvenceler |
| :--- | :--- | :--- |
| **JSON-RPC Komutları** | `registerminer "lock\|pow" [target] [addr_or_pk]`<br>`getadamminers`<br>`-adamminerseed` *(Yalnız Regtest)* | V4 BLS+PoP türetir, `>= 100`-onaylı UTXO seçer, IBD/çift anahtarı reddeder; `adamregcache_v3` sorgusu; `-regtest` üzerinde `20` deterministik anahtar |
| **`AutoRegisterMiner`** | `setgenerate` / `gen=1` arka plan işçisi | `50`-blokluk spam freni; Hat `1B` (`< 2`) ve Hat `2A` (`>= 3`) dengeler; olgunlaşmada `0 -> 10 KRISTA` otomatik terfi |
| **Qt Miner Hub Arayüzü** | `MINER HUB` TopBar sekmesi (`minerhubwidget.cpp`) | Bloklamayan arka plan PoW çözücü (`⏳ Solving PoW...`), `All`/`Active`/`Elected`/`Ext RPC`/`VPS MN` filtreleri, canlı `ADAMSOL` sayacı, `1`-tık yenileme ve `F11` tam ekran |

---

## 6. Tasarım Ödünleşimleri, Gelecek Araştırmalar ve Sonuç

**Tasarım Ödünleşimleri.** KristaTech'in çift hatlı katılımını üç bilinçli mimari ödünleşim şekillendirir:
1. **Blok Başına `1` Bağımsız Yuva Hızı ve Ani Katılım:** Her kayıt hattını `30`-saniyelik blok başına `1` kabul edilen işlemle sınırlamak azami ağ genişlemesini hat başına günde `2,880` girdiyle sınırlar. Bu kasıtlı bir anti-Sybil güvenlik duvarıdır: organik büyüme akıcı biçimde ilerlerken ani Sybil patlamaları zararsızca mempool'da sıralanır.
2. **`240`-Blokluk Kira Süresi ve Sürekli Sıfır-Coin Kalıcılığı:** `0 KRISTA` Açık-Giriş kiralarını `240` blok (`~2` saat) ve `240` benzersiz anahtarla sınırlamak, zombi anahtarların havuzu kalıcı sulandırmasını önlerken fonlanmamış madencilerden periyodik yeniden özetleme ister—ve ödüller biriktiğinde `2,880`-blokluk `10 KRISTA` `PoW-Lock` koltuklarına geçişi doğal olarak teşvik eder.
3. **Katı Taşma Sıralaması (`MN -> Açık PoW -> Ek Coin-Lock`):** Fazla `250 KRISTA` Coin-Lock doğrulayıcılarını Geçiş 4'te tutmak Açık PoW'un `5` merkezsiz koltuğunu sermaye baskınlığından korur; bunun karşılığında sınırsız `250 KRISTA` koltuk istiflemesinden feragat edilerek geniş düğüm/işlemci çeşitliliği kazanılır.

**Sonuç.** KTIP-0009 ve KristaTech `v2.0.0.1`, engelsiz sıfır-sermayeli katılımı sıkı Bizans Sybil savunmasıyla birleştirmektedir. Zorunlu V4 `<48B blsPk> <96B blsPoP> OP_2DROP` betik sabitlemesi, BLS-taahhütlü `HashX11KVS` CPU bulmacaları (`"KRPL"/"POWLKv4"` ve `"KRZC"/"SYBILV4"`), blok başına bağımsız hız tavanları, `100`-blokluk UTXO ve VRF anahtar olgunluğu, kalıcı `adamregcache_v3` indekslemesi ve derleme anı `static_assert` değişmezleriyle (`8 >= T = 8 > 7`) korunan `8 + 2 + 5` kota bölüşümü sayesinde KristaTech, `0 KRISTA` CPU madencisinden `4,200 KRISTA` Masternode operatörüne kadar her katılımcının **Eşit İş $\rightarrow$ Eşit Ödeme** ilkesi altında konsensüsü Sybil ele geçirmesine veya anahtar gaspına açmadan blok doğrulamasına imkân tanımaktadır.

---

## Kaynakça

[1] J. Douceur, "The Sybil Attack," *Proc. International Workshop on Peer-to-Peer Systems (IPTPS)*, LNCS c. 2429, ss. 251–260, 2002.  
[2] C. Dwork and M. Naor, "Pricing via Processing or Combating Junk Mail," *Proc. CRYPTO*, LNCS c. 740, ss. 139–147, 1992.  
[3] S. Nakamoto, "Bitcoin: A Peer-to-Peer Electronic Cash System," Whitepaper, 2008.  
[4] D. Boneh, M. Drijvers, and G. Neven, "Compact Multi-Signatures for Smaller Blockchains (PoP Security)," *Proc. ASIACRYPT*, LNCS c. 11273, ss. 435–464, 2018.  
[5] T. Ristenpart and S. Yilek, "The Power of Proofs-of-Possession: Securing Multiparty Signatures against Rogue-Key Attacks," *Proc. EUROCRYPT*, LNCS c. 4515, ss. 228–245, 2007.  
[6] A. Back, "Hashcash - A Denial of Service Counter-Measure," Technical Report, 2002.  
[7] P. Todd, "BIP-65: OP_CHECKLOCKTIMEVERIFY," *Bitcoin Improvement Proposals*, 2014.  
[8] R. Pass and E. Shi, "FruitChains: A Fair Blockchain," *Proc. ACM PODC*, ss. 315–324, 2017.  
[9] B. Yu, J. Liu, A. Sakzad, S. Nepal, R. Steinfeld, P. Rimba, and M. H. Au, "Platform-Independent Secure Blockchain Consensus via VRF Committee Sampling," *IEEE Access*, 2019.  
[10] M. Castro and B. Liskov, "Practical Byzantine Fault Tolerance," *ACM TOCS*, c. 20, sayı 4, 2002.  
[11] E. Kokoris-Kogias et al., "OmniLedger: A Secure, Scale-Out, Decentralized Ledger via Sharding," *Proc. IEEE S&P*, ss. 583–598, 2018.  
[12] S. Eskandari et al., "SoK: Transparent Dishonesty: Front-Running Attacks on Blockchain," *Proc. Financial Cryptography*, ss. 170–189, 2020.  
[13] KristaTech Core Contributors, *KTIP-0006 (Model D)*, *KTIP-0009: Dual-Path Miner Registration & Dual-Track (`8 + 2 + 5`) Committee Quota Election* ve *KTIP-0010 (Liveness & Equal Work)*, 2026.  
[14] KristaTech Core Contributors, *Non-Masternode Miner Registration Specification (`doc/Miner_Registration.md`)* ve `src/{adam,main}.cpp`, `src/rpc/mining.cpp`, `src/qt/kristatech/minerhubwidget.cpp` (`v2.0.0.1`, `PROTOCOL_VERSION = 71001`), 2026.
