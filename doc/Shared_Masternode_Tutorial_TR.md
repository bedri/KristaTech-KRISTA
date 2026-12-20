# Paylaşımlı Masternode (Shared MN) Masaüstü Kullanım Rehberi

Bu rehber, teknik kriptografi detaylarıyla uğraşmadan **2–5 kişinin tek bir `4.200 KRISTA` Masternode teminatını birleştirerek nasıl ortak Masternode kuracağını** adım adım anlatır.

---

## 1. Bir Dakikada Konsept: "Bu Tam Olarak Nedir?"

Normalde bir KristaTech Masternode kurmak için tek başınıza `4.200 KRISTA` gerekir. **Paylaşımlı Masternode (`KTIP-0013`)** sayesinde örneğin:
- **2 kişi** kişi başı **`2.100 KRISTA`** (%50 / %50), veya
- **5 kişi** kişi başı **`840 KRISTA`** (%20'şer)

koyarak tek bir Masternode çalıştırabilirsiniz.

### Neden "Emanetsiz" (Trustless) Deniyor?
- **Kimse kimseye para göndermez:** Paranız ortakların onayladığı tek bir işlemle doğrudan ağdaki **Taproot kasa adresine** kilitlenir. Koordinatör dahil hiç kimse diğerlerinin payını çekemez.
- **Ödüller otomatik bölünür:** Masternode blok ödülü kazandığında paylar zincir seviyesinde (`rewarddb`) herkesin kendi cüzdan adresine otomatik yazılır.
- **`KTSM1:...` kodu nedir?** Ortakların WhatsApp, Telegram, Matrix veya dosya (`.ktsm`) üzerinden birbirine gönderdiği **imzasız/özel anahtarsız ortak taslak zarfıdır**. İçinde **asla gizli anahtar (private key) veya cüzdan şifresi bulunmaz**.
- **Koordinatör ve Eş-Sahip farkı:**
  - **Koordinatör:** Masayı kuran, ortaklardan gelen `KTSM1` kodlarını yapıştırıp birleştiren ve hazır işlemi ağa yayınlayan kişidir. *Paraya el koyma yetkisi yoktur.*
  - **Eş-Sahip (Co-Owner):** Koordinatörün gönderdiği `KTSM1` zarfını kendi cüzdanında açan, kuralları bağımsız doğrulayan ve sadece kendi payını imzalayan ortaktır.

---

## 2. Başlamadan Önce Gerekenler

| Bileşen | Kimde Olmalı? | Açıklama |
|---|---|---|
| **Güncel `KristaTech-Qt` cüzdanı** | Tüm ortaklar | Zincir tam senkronize olmalı (sağ üstte `Synced`). |
| **Kendi payınız kadar harcanabilir bakiye** | Tüm ortaklar | Örn. 2 ortak için **en az `2.100,01 KRISTA`** (`2.100` pay + `0,01` ağ ücreti) tek parça (UTXO) halinde olmalı; ≥ 1 blok onay yeterlidir. *(İpucu: Bakiye küçük parçalara bölünmüşse önce kendi adresinize tek seferde `2.101 KRISTA` göndererek tek parça haline getirin.)* |
| **1 adet Masternode VPS sunucusu** | Koordinatör (veya operatör) | Sunucunun **`IP:Port`** adresi (ör. `185.10.20.30:27999`), **`96` hex BLS PubKey** ve **`192` hex BLS PoP** değeri gerekir. *(VPS'in gizli anahtarı sihirbaza ASLA girilmez.)* |
| **Mesajlaşma kanalı** | Tüm ortaklar | Telegram, Matrix, WhatsApp veya e-posta (yalnızca `KTSM1:...` metni ya da `.ktsm` dosyası paslaşmak için). |

---

## 3. Büyük Resim: Kim, Ne Zaman, Ne Gönderir?

Örnek olarak **Ali (Koordinatör, %50 = 2.100 KRISTA)** ve **Ayşe (Eş-Sahip, %50 = 2.100 KRISTA)** iki kişilik bir Masternode kursun:

```mermaid
flowchart LR
    S1["Adım 1: Kurulum\nAli odayı kurar -> Ayşe'ye KTSM1 atar\nAyşe kimlik üretir -> Ali'ye KTSM1 döner"] --> S2["Adım 2: Taproot Kasa\nAli kasayı oluşturur -> Ayşe'ye atar\nAyşe 'Kasayı Bağımsız Doğrula' tıklar"]
    S2 --> S3A["Adım 3A: UTXO Bildirimi\nAli & Ayşe UTXO seçer\nAyşe kendi KTSM1'ini Ali'ye atar"]
    S3A --> S3B["Adım 3B: Denetim & İmza\nAli ödemeyi kurar, imzalar -> Ayşe'ye atar\nAyşe denetler, imzalar -> Ali yayınlar (15 blok bekle)"]
    S3B --> S4["Adım 4: Kayıt (1. Tur -> 2. Tur)\nAli kaydı hazırlar -> 1. Tur Kodu (Ali<->Ayşe)\n2. Tur İmza (Ayşe->Ali) -> Ali kaydeder!"]
```

> **Sihirbazın Rehber Çubuğu:** Sihirbazın hemen üstündeki **"Şu An Yapmanız Gereken"** kutusu, bulunduğunuz adıma ve rolünüze göre sıradaki adımı canlı olarak söyler ve sağındaki **`Kod Yapıştır`** / **`Kodu Kopyala`** düğmeleriyle tek tıkla ilerlemenizi sağlar. Sağ üstteki **`? Hızlı Rehber`** düğmesinden istediğiniz an 5 adımlı özet kılavuza bakabilirsiniz.  
> **Önemli Kolaylık:** Sağdaki **PubKey kutusuna elle hiçbir şey yazmanıza gerek yoktur!** Her ortak sadece kendi cüzdanında tek düğmeye basar (`Kimliğim Oluştur`), ardından **`Kodu Kopyala`** (veya **`Durum Kodu Kopyala`**) ve **`Kod Yapıştır`** (veya **`Davet / Güncelleme Yapıştır`**) düğmeleri tüm ortak bilgilerini otomatik doldurur.

---

## 4. Senaryo A: Tanıdığınız Ortaklarla Adım Adım Kurulum (Ali & Ayşe)

Sihirbazı açmak için her iki cüzdanda da şu yolu izleyin:
**`Masternodes`** sekmesi → **`Shared`** alt sekmesi → **`Sihirbazı Aç`** *(veya `Masternodes` alt çubuğundaki **`+ Create / Join Shared MN`** düğmesi)*

---

### Adım 1 — Kurulum & Katılımcılar (`1. Kurulum & Katılımcılar`)

**1) Ali (Koordinatör) yapar:**
1. **Ne Yapmak İstiyorsunuz?** satırında **`Yeni Ortak MN Başlat (Koordinatör)`** seçili olduğundan emin olur.
2. **2. Ortaklık Planı ve Güvenlik Kuralları** altındaki Hızlı Şablonlardan **`2 Ortak × %50`** düğmesine basar.
   *(Kaç ortak kuruyorsanız `5 Ortak × %20`, `4 Ortak × %25` veya `3 Ortak` şablonlarından birini seçin. Özet satırında ortak sayısı, teminat ve ~15 günlük kilit süresi otomatik görünür; ihtiyacınız yoksa **`▸ Gelişmiş Ayarlar (Süre / Yönetici Eşiği / Ücret)`** ve **`▸ Manuel Ortak Ekle (İsteğe Bağlı)`** bölümlerini açmanıza gerek yoktur.)*
3. **1. Kimliğim** bölümünde **`Kimliğim Oluştur`** düğmesine tıklar.
   - Ekranda **`kt1q...`** ile başlayan bir ödeme adresi ve **`02...`/`03...`** ile başlayan bir PubKey belirir.
   - *(Not: `kt1q...` bir **Testnet adresi değildir** — `kt` KristaTech Mainnet Native SegWit önekidir; Testnet adresleri `tk1q...` ile başlar.)*
4. Tabloda kendi satırının (1/2, `%50`) eklendiğini görür.
5. Rehber çubuğundan **`Kodu Kopyala`** *(veya üst araç çubuğundan `Durum Kodu Kopyala` / `Dosyaya Kaydet`)* düğmesine basar ve kodu Ayşe'ye gönderir.

**2) Ayşe (Eş-Sahip) yapar:**
1. Rehber çubuğundaki **`Kod Yapıştır`** *(veya üst çubuktan `Davet / Güncelleme Yapıştır`)* düğmesine basar, Ali'den gelen `KTSM1:...` metnini yapıştırıp **`Yükle ve Doğrula`** der.
   - Rol otomatik olarak **`Davete Katıl (Eş-Sahip)`** olur; kafa karıştıran koordinatör ayarları gizlenir ve yerine **2. Koordinatörün Belirlediği Ortaklık Kuralları (Salt Okunur)** özeti (`2 Ortak × %50`) gelir.
2. **`Kimliğim Oluştur`** düğmesine tıklar.
   - Ayşe otomatik olarak 2. sıraya (**`%50`** pay ile) eklenir.
3. **`Kodu Kopyala`** düğmesine basar ve güncel `KTSM1` paketini Ali'ye geri gönderir.

**3) Ali (Koordinatör) yapar:**
1. Ayşe'den gelen kodu **`Kod Yapıştır`** ile yükler.
2. Katılımcı tablosunun altında **`✓ Toplam pay: %100 — 2/2 katılımcı hazır.`** mesajını görür. *(Tüm yüzdeler doğrudan `%` olarak düzenlenir; her ortak en az `%20` alabilir ve toplam `%100` olmalıdır.)*
3. Sağ alttaki **`İleri →`** düğmesine basarak Adım 2'ye geçer. *(Ayşe'ye şimdilik bir şey atması gerekmez; Adım 2 kasasını üretip beraber gönderecektir.)*

---

### Adım 2 — Taproot Kasa (`2. Taproot Kasa`)

Bu adımda herkesin parayı yatıracağı kilitli ortak adres (`kt1p...`) üretilir. Teknik kriptografik detaylar (Tweaked Owner PubKey, Tapscript Merkle Kökü, CTV Şablonu) varsayılan olarak **`▸ Teknik Kriptografik Detaylar (Taproot / CTV)`** altında gizlidir; incelemek isterseniz açabilirsiniz.

**1) Ali (Koordinatör) yapar:**
1. **`Kasayı Oluştur & Doğrula`** düğmesine basar.
   - Sihirbaz önce ortak kasa adresini türetir, hemen ardından yerel düğümde otomatik doğrulayarak **`✓ Yerel düğümde doğrulandı`** onayını verir.
2. **`Kodu Kopyala`**'ya basıp güncel paketi Ayşe'ye gönderir.
3. **`İleri →`** ile Adım 3'e geçebilir.

**2) Ayşe (Eş-Sahip) yapar:**
1. **`Kod Yapıştır`** ile Ali'nin paketini yükler. (Pencere doğrudan Adım 2'yi açar ve yerel doğrulama ister.)
2. **`Kasayı Bağımsız Doğrula`** düğmesine basar.
   - *Neden zorunlu?* Ayşe'nin cüzdanı, Ali'nin gönderdiği adresin gerçekten kurallara (`%50/%50`, kilit süresi, yönetici eşiği) uyduğunu kendi düğümünde bağımsız hesaplayarak teyit eder. Doğrulama tamamlanmadan **`İleri →`** düğmesi güvenlik gereği açılmaz.
3. Yeşil onayı gördükten sonra **`İleri →`** ile Adım 3'e geçer.

---

### Adım 3 — PSBT Fonlama (`3. PSBT Fonlama`)

Bu adım, her ortağın kendi cüzdanından payını tek bir ortak işleme koyup ağa gönderdiği bölümdür. Üç kısa turda biter:

#### Tur 3A: Herkes Kendi Ödeme Parçasını (UTXO) Bildirir
1. **Hem Ali hem Ayşe** kendi ekranında:
   - **`Bakiyemi Yenile`** düğmesine basar ve açılır listeden kendi payını karşılayan UTXO'yu seçer (ör. `2.101 KRISTA`).
   - **Para Üstü Adresi** yanında **`Yeni Para Üstü Adresi`** düğmesine basar (kalan `~0.99 KRISTA` artığın cüzdanınıza dönmesi için).
   - **`Ödememi Oturuma Ekle`** düğmesine tıklar. *(Altındaki tabloda kendi UTXO ve para üstü bilginiz görünür.)*
2. **Ayşe**, **`Kodu Kopyala`** ile kendi UTXO bilgisini Ali'ye gönderir. *(5 ortak varsa tüm eş-sahipler ödemesini ekleyip Ali'ye gönderir.)*

#### Tur 3B: Koordinatör İşlemi Kurar, Herkes Denetleyip İmzalar
1. **Ali**, Ayşe'den gelen paketi **`Kod Yapıştır`** ile alır. Tabloda tüm ortakların UTXO'ları dolu görünür.
2. Ali **`Ortak Ödemeyi Hazırla`** düğmesine basar.
3. Önce Ali kendi payını güvenceye alır:
   - **`Ödemeyi Denetle`** düğmesine basar. *(Kutuda kasaya tam `4.200 KRISTA` gittiği, kendi para üstünün doğru olduğu ve bilinmeyen yabancı adres olmadığı yazmalıdır.)*
   - Denetim geçince açılan **`Kendi Payımı İmzala`** düğmesine basar (cüzdan şifreliyse parola sorulur).
   - **`Kodu Kopyala`** yapıp Ayşe'ye gönderir.
4. **Ayşe** gelen kodu **`Kod Yapıştır`** ile alır ve kendi güvenliği için aynı iki düğmeye basar:
   - **`Ödemeyi Denetle`** → denetim geçer.
   - **`Kendi Payımı İmzala`** → sadece kendi parasını imzalar.
   - **`Kodu Kopyala`** yapıp Ali'ye geri gönderir.

#### Tur 3C: Yayınlama ve 15 Blok Onay
1. **Ali** gelen kodu **`Kod Yapıştır`** ile alır (tabloda `2/2 ✓ İmzalı` görür).
2. **`Tüm İmzaları Birleştir & Yayınla`** düğmesine basar ve onay penceresini onaylar.
3. Teminat işlemi (`4.200 KRISTA`) ağa yayınlanır! Ali **`Kodu Kopyala`** yaparak yayınlanan TX bilgisini Ayşe'ye gönderir (Ayşe yapıştırınca iki taraf da onay sayacını canlı görür).
4. **15 onay (~7,5 dakika)** dolunca sayaç yeşile döner ve **`İleri →`** düğmesi açılır.

---

### Adım 4 — Kayıt & Operatör (`4. Kayıt & Operatör`)

> **⚠️ ALTIN KURAL (1. Tur → 2. Tur Arası):**  
> Bu adımda **`1. Tur: Güvenlik Kodu Üret`** düğmesine bastığınız andan **`2. Tur: Kaydı Onayla (İmzala)`** bitene kadar **Sihirbaz penceresini KAPATMAYIN ve cüzdanı KİLİTLEMEYİN**. Güvenlik gereği tek kullanımlık imza anahtarları diske yazılmaz, yalnızca açık pencerenin belleğinde (RAM) tutulur.

#### Önce VPS sunucusundan 2 bilgi alın (özel anahtar paylaşılmaz)
Masternode sunucusunda operatör terminalde şunu çalıştırır:
```bash
kristatech-cli protx bls_generate
```
- Çıktıdaki `secret` değeri yalnızca VPS üzerindeki `~/.kristatech/activemasternode.conf` dosyasına (`chmod 600`) `<takma_ad> <activemasternodeprivkey> <bls_secret>` satırı olarak eklenir (`kristatech.conf` içinde yalnızca `masternode=1` bulunur) — **kimseye verilmez ve sihirbaza girilmez**.
- Sihirbaza sadece VPS **`IP:Port`**, **`public`** (96 hex karakter) ve **`pop`** (192 hex karakter) girilir.

#### Kayıt Sırası
1. **Ali (Koordinatör taslağı hazırlar):**
   - `VPS IP:Port`, `Operatör BLS PubKey`, `Operatör BLS PoP` alanlarını doldurur.
   - Oylama Adresi yanında **`Yeni Oylama Adresi`** düğmesine tıklar.
   - Varsa operatör ödül payını yüzde olarak girer (**`Operatör Ödül Payı (%)`**, örn. `%5` için `5.00 %`, `%0` için `0.00 %`).
   - **`Masternode Kaydını Hazırla`** düğmesine basar.

2. **1. Tur (Güvenlik Kodu Toplama — Ali ↔ Ayşe):**
   - Ali: **`1. Tur: Güvenlik Kodu Üret`** tıklar *(cüzdan kilidi açılır)* → **`Kodu Kopyala`** ile Ayşe'ye gönderir.
   - Ayşe: **`Kod Yapıştır`** → **`1. Tur: Güvenlik Kodu Üret`** tıklar → **`Kodu Kopyala`** ile Ali'ye geri gönderir.
   - Ali: **`Kod Yapıştır`** ile Ayşe'nin kodunu alır → **`Kodu Kopyala`** ile içinde *tüm ortakların* 1. Tur kodu bulunan güncel paketi Ayşe'ye gönderir. *(Tabloda herkesin `1. Tur` sütununda `✓ Alındı` görünmelidir.)*

3. **2. Tur (İmzalama — Ayşe → Ali) & Yayın:**
   - Ayşe: Ali'nin tam 1. Tur paketini **`Kod Yapıştır`** ile alır → aktif hale gelen **`2. Tur: Kaydı Onayla (İmzala)`** düğmesine basar → **`Kodu Kopyala`** ile Ali'ye gönderir.
   - Ali: **`2. Tur: Kaydı Onayla (İmzala)`** düğmesine basar ve Ayşe'nin kısmi imzasını **`Kod Yapıştır`** ile birleştirir.
   - Ali: **`İmzaları Birleştir & MN'yi Kaydet`** düğmesine basar!

Tebrikler! Masternode'unuz artık zincirde **aktif** durumdadır. **`Zincir Durumunu Sorgula`** düğmesine basarak ve **`Masternodes → Shared`** listesinde görebilirsiniz.

---

### Adım 5 — Çıkış ve Operatör Değişikliği (`5. Ortak / CTV Çıkış`)

Gerekmediği sürece bu adıma dokunmanıza gerek yoktur. İleride ortaklığı sonlandırmak veya VPS değiştirmek istediğinizde:

- **A) Tüm Ortaklar Anlaştıysa — Anında Ortak Çıkış:**  
  CSV süresini (~15 gün) beklemeden paraları anında her ortağın kendi cüzdanına iade eder. Akış Adım 4 ile aynıdır: Koordinatör **`Anında Çıkışı Hazırla`** der → `1. Tur: Güvenlik Kodu Üret` → `2. Tur: Çıkışı Onayla (İmzala)` → **`Birleştir & Ortak Çıkışı Yayınla`**.
- **B) Bir Ortak Kaybolduysa / Ulaşılamıyorsa — Acil Tek Taraflı CTV Çıkışı:**  
  `43.200` blok (~15 gün) dolduğunda **tek bir katılımcı bile** kimsenin imzasını beklemeden **`Acil CTV Çıkışını Oluştur & Yayınla`** düğmesine basabilir; konsensüs kuralı gereği tüm `4.200 KRISTA` (ufak çıkış ücreti düşülerek) **herkesin payı oranında kendi adresine** otomatik olarak iade edilir.
- **C) VPS / Operatör Değişecekse — `Operatör Değiştir (3-of-5 Tapscript)`:**  
  Adım 4'teki ikinci sekmede Koordinatör yeni VPS `BLS PubKey / PoP` girip **`Operatör Değişikliğini Hazırla`** der; yönetici eşiğini (`adminM`, örn. 5'te 3 kişi) sağlayan ortaklar `KTSM1` üzerinden **`Yönetici Onayı Ekle`** tıklar ve Koordinatör **`Yeterli Onay Tamam — Yayınla`** ile operatörü günceller. *(Bu işlem ödül adreslerini veya payları ASLA değiştiremez.)*

---

## 5. Senaryo B: P2P Pazar Yeri ile Ortak Arama (`KTSMOFFER1` / `KTSMJOIN1`)

**`Masternodes → Shared`** ekranı **3 alt sekmeli P2P pazar yeri** sunar (`PROTOCOL_VERSION = 71013`; yerel olarak `<datadir>/sharedmn_offers.dat` dosyasında saklanır). Üst araç çubuğunda **`Kod Yapıştır`** (`KTSMOFFER1:` veya `KTSMJOIN1:` kabul eder), **`.ktsm Aç`**, **`Yenile`**, **`Sihirbazı Aç`** ve **`+ Açık İlan Yayınla`** düğmeleri bulunur.

- **1. Alt Sekme — `Açık İlanlar` (Kart Pazar Yeri):**
  - **İlan Açacak Koordinatör:** Üst araç çubuğundan **`+ Açık İlan Yayınla`** düğmesine tıklayın *(hızlı yayınlama penceresi varsayılan **`8.640` blok / ~3 gün** CSV kilidiyle açılır; isterseniz sihirbaz Adım 1'deki **`4. İsteğe Bağlı: Açık Teklif Olarak Ağa Yayınla (Ortak Bul)`** bölümünü de kullanabilirsiniz)*. `≥ 15` onaylı fon kanıtı UTXO'nuzu seçin, isteğe bağlı iletişim notu (`≤ 64` ASCII karakter) girin ve **`İmzala & Ağa Yayınla`** düğmesine basın. Kendi ilan kartlarınızda **`İstekleri Gör`** ve **`İlanı İptal Et`** (ağ genelinde ilanı ve bağlı katılım isteklerini silen imzalı `shmnocancel` mezar taşı yayınlar) düğmeleri yer alır.
  - **İlana Katılacak Ortak:** Kartları arama kutusu, **`Min Slot`**, **`Maks Kilit`**, **`Maks Pay`** ve **`Sadece Bakiyeme Uygun`** bakiye uygunluk filtresiyle daraltın. **`Tek Tıkla Katıl`** düğmesine basarak imzalı bir **`shmnjoin` (`KTSMJOIN1:`)** katılım isteği yayınlayın ve otomatik yerel oturum oluşturun — veya **`Sihirbazda Aç`** / **`Kopyala`** seçeneklerini (ya da **`Kod Yapıştır`** ile `KTSMOFFER1:` içe aktarmayı) kullanın. *(Not: Kilit süresi `7` günden uzun ilanlarda uyarı rozeti gösterilir.)*
- **2. Alt Sekme — `Aktif Paylaşımlı MN`:**
  - Zincir üstünde kayıtlı **KTDIP3 v3** Paylaşımlı Masternode'ları listeler; 3-of-5 operatör rotasyonu, anlık işbirlikçi çıkış ve acil CTV çıkış işlemlerine hızlı erişim sağlar.
- **3. Alt Sekme — `Oturumlarım & İstekler`:**
  - **Gelen Katılım İstekleri (İlanlarınıza Başvuranlar):** İlanlarınıza gelen `shmnjoin` (`KTSMJOIN1:`) başvurularını inceleyip **`Kabul Et & Ekle`** ile adayı doğrudan sihirbaz oturumunuza dahil edin.
  - **Gönderdiğim Katılım İstekleri:** Başka koordinatörlerin ilanlarına yayınladığınız başvuruları takip edin.
  - **Yerel Shared MN Oturumlarım:** `<datadir>/sharedmn_sessions/` altındaki kayıtlı oturum taslaklarını açın, devam edin veya silin.

---

## 6. Sık Sorulan Sorular

**S: "Kimliğim Oluştur" dediğimde `kt1q...` adresi çıktı, bu Testnet adresi mi?**  
**C:** Hayır. KristaTech Mainnet'te Legacy adresler `KT...`, Native SegWit adresler **`kt1q...`**, Taproot kasa adresleri **`kt1p...`** ile başlar. Testnet adresleri `tk1q...` / `tk1p...` şeklindedir.

**S: Sohbet uygulamasında `KTSM1:...`, `KTSMOFFER1:...` veya `KTSMJOIN1:...` kodunu paylaşmak riskli mi?**  
**C:** Hayır. Bu paketlerde yalnızca genel anahtarlar (pubkey), ödeme adresleri, UTXO kimlikleri ve imzalı koordinasyon/taslak verileri bulunur; **asla gizli anahtar içermez.**

**S: Sihirbaz penceresini yanlışlıkla kapatırsam baştan mı başlamam gerekir?**  
**C:** Hayır. Adım 1, 2 ve 3 bilgileri diske otomatik kaydedilir; sihirbazın en üstündeki **`Kayıtlı Oturumlar`** kutusundan veya **`Shared → Oturumlarım & İstekler`** alt sekmesindeki *Yerel Shared MN Oturumlarım* bölümünden kaldığınız yerden devam edebilirsiniz. Sadece Adım 4 veya 5'te `1. Tur` ile `2. Tur` arasında pencereyi kapattıysanız RAM'deki tek kullanımlık güvenlik kodu silinir; bu durumda herkesin **`İmza Turlarını Sıfırla`** (Adım 5'te **`Çıkış Turlarını Sıfırla`**) düğmesine basıp 1. Turu tazelemesi yeterlidir.
