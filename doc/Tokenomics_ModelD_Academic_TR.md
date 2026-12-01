# Seçenek A Model D: KristaTech'te Deterministik 128-Bit Emisyon, Üst Sınır Yakınsaması ve Teşvik Uyumlu Token Ekonomisi

**Protokol Hedefi:** KristaTech Core `v2.1.2.0` (`PROTOCOL_VERSION = 71004`, `UPGRADE_SEGWIT = 1`, `UPGRADE_UTXO_HYGIENE = 1`, `UPGRADE_LLMQ_RECEIPT = 201`, KTIP-0006, KTIP-0010, KTIP-0011, KTIP-0013)  
**Uygulama Modülleri:** `src/masternode.cpp`, `src/masternode-payments.cpp`, `src/llmq.cpp`, `src/chainparams.cpp`, `src/main.cpp`, `src/consensus/params.h`, `src/kernel.cpp`, `src/adam.cpp`  
**Belge Sınıflandırması:** Biçimsel Parasal İktisat ve Konsensüs Mekanizma Tasarımı Şartnamesi

---

**Özet**

İş Kanıtı (PoW) ve Hisse Kanıtı (PoS) blokzincirleri sıklıkla yapısal iktisadi istikrarsızlıklardan muzdariptir: dik uçurumlu yarılanma (*halving*) şokları, blok üreticilerini aç bırakan ya da altyapı teminatını aşındıran dengesiz ödül dağılımları, zincir yeniden düzenlemeleri (*reorg*) altında durum ayrışması ve komite temelli konsensüste sansür ile yedek ikame rant arayışı. Bu çalışmada, KristaTech Core `v2.1.2.0` (`PROTOCOL_VERSION = 71004`) bünyesinde devreye alınan para politikası, 128-bit tam sayılı emisyon çizelgesi ve çok ajanlı ödül mutabakat mimarisi **Seçenek A Model D** (*Option A Model D*) biçimselleştirilmektedir. Ön kazımsız sıfır başlangıçla (Genesis ve Blok `1` içinde `0 KRISTA`) başlatılan KristaTech, brüt ihraç miktarını Blok `2` itibarıyla `30` saniyelik blok başına `17.00000000 KRISTA` düzeyinde açar ve `210,000,000 KRISTA` tavan sınırı altında her `259,200` blokta bir deterministik `128`-bit sabit noktalı ikili üs alma (`0.9785` üç aylık çarpanı) uygular. Kritik olarak `CMasternode::GetBlockValue`, **`L-1` yükseklik-saf birikimli tavan muhasebesini** uygular; böylece zincir yeniden düzenlemeleri değişmez kalır ve yakılan paralar yeniden basılmak yerine kalıcı olarak tedavülden kaldırılır. Kesin ayrık `128`-bit aritmetik yakınsaması hesaplanarak emisyonun $p^* = 1010$. dönemde (Blok `261,792,002`, yakl. `252.50` 4Q-yılı) `204,948,837.15264001 KRISTA` birikimli ihraçla (`210M` üst sınırının `%97.594684`'ü) sıfırlandığı ve kalıcı `5,051,162.84736000 KRISTA` (`%2.405316`) tampon boşluğu bıraktığı kanıtlanmaktadır. Blok `200`'den itibaren Model D brüt ödülün `%7.0` kısmını Geliştirici Hazinesine (`SEC-09`, yalnızca ortak ECDSA ve `2/3` BFT LLMQ yeter çoğunluk yetkisiyle harcanabilir) ayırır ve kalan `%93.0` net ödülü `%10` Pasif Masternode, `%10` LLMQ Yeter Çoğunluğu (`UPGRADE_HARDENING_V1` altında $N \in \{5, 9, 11, 15\}$ ve `nLlmqWitnessIsolationHeight = 1` tanık izolasyonu korunurken `UPGRADE_LLMQ_RECEIPT` [`201` Mainnet, Testnet & Regtest] itibarıyla hash-taahhütlü `"KTLQ"` 1-blok gecikmeli makbuz imzacılarına ödeme), `%60` Eşit Aktif Komite Doğrulayıcıları (`15` koltukta çözülen koltuk başı `%4.00`) ve `%20` Üretici (PoS'ta `%17` Stake Eden + `%3` Koordinatör) biçiminde bölerken sahipsiz boş koltuk ve imzasız kurul paylarını otomatik olarak `%50` kalıcı zincir içi yakıma ve `%50` Geliştirici Hazinesine yönlendirir. `UPGRADE_UTXO_HYGIENE` (`1` Mainnet & Testnet / `777` Regtest) itibarıyla protokol yakımı sıfır-UTXO `OP_RETURN <"KTBRN">` betiklerine gider, blok içi ödemeler `scriptPubKey` bazında birleştirilir ve `%7` temel Geliştirici Hazinesi durumsuz, yükseklik-saf `2,880` blokluk (`24` saat Ana ağ / `20` Testnet / `10` Regtest) dönem takvimiyle ödenir. Altı biçimsel teorem aracılığıyla sonlu ayrık yakınsama, `L-1` yakım kesinliği, satoshi düzeyinde tam korunum, sansürün kârsızlığı, `ADAM_FAIR_COORD_V5` altında `%55.00` Aktif MN Koordinatör tabanının katı uygulanması ve çift saklamalı `SEC-09` hazine sağlamlığı kanıtlanmaktadır.

---

## 1. Giriş ve Parasal Tasarım Felsefesi

Kripto para iktisat mühendisliği dört birbirine bağlı problemi eşzamanlı çözmek zorundadır: (1) enflasyon kaymasına ve arz muhasebesi hatalarına dirençli **inandırıcı uzun vadeli kıtlık**; (2) madencilik gelirinde ani %50 düşüşlere yol açan uçurumlardan kaçınan **yumuşak emisyon sönümlenmesi**; (3) tam teminatlı doğrulayıcılar, likidite stake edenler, aktif bulmaca çözücüleri ve sermayesiz katılımcılar arasında **çok rollü teşvik hizalaması**; ve (4) dürüst katılımcıları dışlamaktan veya müttefik yedek anahtarları ikame etmekten doğacak her türlü mali kazancı ortadan kaldıran **sansür direnci**.

Erken dönem hibrit ağlar sıklıkla parametre dengesizliklerinden tökezlemiştir: ödülün aşırı büyük kısmını (`%80–%95`) pasif masternode operatörlerine ayırmak aktif blok üreticilerini aç bırakıp kronik borsa satış baskısı oluştururken, saf basamaklı yarılanma çizelgeleri organik işlem hacmi olgunlaşmadan sert ücret piyasası şokları üretir [1, 2, 3]. Daha da kötüsü, konsensüs blok ödülü tavanlarını değiştirilebilir küresel arz sayaçlarına (`nMoneySupply`) bağlamak yeniden düzenlemeler sırasında konsensüs ayrışmalarına yol açar ve açıkça yakılan jetonları üst sınıra dek istemeden yeniden basar.

KristaTech Core `v2.1.2.0` (`PROTOCOL_VERSION = 71004`, KTIP-0006, KTIP-0010, KTIP-0011 ve ertelenmiş KTIP-0013 [14] kapsamında) bu kusurları birbirini destekleyen dört iktisadi ilkel aracılığıyla giderir:

1. **Sıfır Ön Kazımlı Yumuşak Üç Aylık Azalma ve `L-1` Yükseklik-Saf Arz Sınırı:** Brüt blok ihracı Blok `2`'de `17 KRISTA` ile başlar (Genesis ve Blok `1`'de `0 KRISTA`) ve her işlemci mimarisinde özdeş hesaplanacak biçimde $10^{18}$ ölçeğinde `unsigned __int128` sabit noktalı ikili üs alma yoluyla üç ayda bir (`259,200` blokta bir) `-%2.15` tam sayı sönümlenmesi uygular. Ödül sınırlaması yalnızca blok yüksekliğine (`L-1`) bağlı olduğundan arz tavanı reorg sırasından bağımsızdır ve geri döndürülemez deflasyonist yakımı güvenceler (**Teorem 1–2**).
2. **Seçenek A Model D Konsensüs Bölüşümü, `"KTLQ"` Makbuzları ve `UPGRADE_UTXO_HYGIENE`:** Blok `200`'deki birleşik aktivasyon (`UPGRADE_MODELD`, `UPGRADE_POMBL`, `UPGRADE_ADAM_V2`, `UPGRADE_POS`, `UPGRADE_STAKE_MIN_DEPTH_V2`) brütün `%7`'sini Geliştirici Hazinesine ayırır ve dağıtılabilir `%93` net ödülü satoshi-kesin 128-bit aritmetik, `nLlmqWitnessIsolationHeight = 1`, `UPGRADE_LLMQ_RECEIPT` (`201` Ana ağ, Testnet & Regtest) hash-taahhütlü `99 B` `"KTLQ"` `OP_RETURN` 1-blok gecikmeli makbuzları (yalnız `qsigReceipt.nSignerMask` imzacılarına `%10` LLMQ ödemesi) ve `UPGRADE_UTXO_HYGIENE` (`1` Ana ağ & Testnet / `777` Regtest) ile sıfır-UTXO `OP_RETURN <"KTBRN">` yakımı, blok içi `scriptPubKey` birleştirme ve durumsuz `2,880` blokluk (`24s` Ana ağ) dönemlik temel hazine mutabakatıyla yürütür (**Teorem 3**).
3. **Sansür Karşıtı Yakım ve Sermaye Ağırlıklı Koordinatör Adaleti:** Sahipsiz koltuk payları `%50` otomatik kalıcı zincir içi yakıma ve `%50` Geliştirici Hazinesine yönlendirilir; LLMQ `qblockprop` ikame yasağı ve `5s` birincil dışlama vetosuyla birleşerek doğrulayıcı dışlamasını kârsız hâle getirir (**Teorem 4**). Öte yandan `ADAM_FAIR_COORD_V5`, `250 KRISTA` Coin-Lock ve `10 KRISTA` PoW-Lock katmanları üzerinde tam `>= %55` Aktif MN (`4,200 KRISTA`) Koordinatör VRF tabanı uygularken Sybil teminat parçalamasını caydırır (**Teorem 5**).
4. **Kilit Kanıtı (`PoL`) Stake Çarpanı ve Çift Saklamalı `SEC-09` Hazine Yönetişimi:** Kanonik zaman kilitli UTXO'lar doğrusal `1x–3x` PoL çekirdek ağırlığı (`GAMMA = 2`, `L_MAX = 50,000`) ve simetrik `%100` PoS işlem ücreti geliri kazanırken, tüm Geliştirici Hazinesi harcamaları normalleştirilmiş çoklu girdi işlemleri üzerinde hem `DERSIG | LOW_S | STRICTENC` Hazine ECDSA imzası hem de `2/3` BFT `BLSDomain::LLMQ_TREASURY` yeter çoğunluk onayı gerektirir (**Teorem 6**).

---

## 2. Deterministik 128-Bit Sabit Noktalı Emisyon ve `L-1` Yükseklik-Saf Üst Sınır

### 2.1 Sıfır Ön Kazımlı Parametrelendirme ve İkili Sabit Noktalı Azalma

Ana ağ (`Mainnet`) zincir parametreleri (`src/chainparams.cpp`) altında KristaTech, hedef blok süresini `nTargetSpacing = 30` saniye olarak yapılandırır; bu değer günde `2,880` blok, yaklaşık 90 günlük çeyrekte (`Q`) `259,200` blok, dört çeyreklik yılda (`4Q`) `1,036,800` blok ve `365` günlük güneş yılında (`365d`) `1,051,200` blok üretir. Ana ağ üst sınırı `consensus.nMaxMoneyOut = 210,000,000 * COIN` (`2.1 x 10^16` satoshi; `COIN = 100,000,000`; Testnet ve Regtest için `43,199,500 * COIN`) olarak sabitlenmiştir.

Ana ağ Genesis (`CreateGenesisBlock(..., 0 * COIN)`) ve Blok `1` `0 KRISTA` üretir (sıfır ön kazımlı adil başlangıç). $H = 2$ yüksekliğinden itibaren blok ödülü her $B_Q = 259{,}200$ blokta bir $p(H) = \lfloor (H - 2) / 259{,}200 \rfloor$ dönem dizinine göre $r = 0.9785$ çarpanıyla (`-%2.15` azalma) düşer. Derleyiciler ve işlemciler arasında IEEE-754 kayan nokta sapmasını tamamen önlemek amacıyla `ComputeDecaySubsidyForPeriod` (`src/masternode.cpp`), ikili üs alma işlemini yalnızca $S = 10^{18}$ (`FIXED_SCALE`) ölçeğinde ve $D = 978{,}500{,}000{,}000{,}000{,}000$ (`DECAY_NUM`) payı ile en yakına yuvarlayarak (`+ S / 2`) `unsigned __int128` aritmetiğinde yürütür:

```
Algoritma 1: Yükseklik-Saf 128-Bit Sabit Noktalı Emisyon ve Üst Sınır Uygulaması
Girdi : Blok yüksekliği nHeight >= 0, consensus.nMaxMoneyOut
Çıktı : Satoshi cinsinden CAmount blok ödülü (üst sınır dolduğunda 0)

1.  ComputeDecaySubsidyForPeriod(period):
      a. S <- 10^18, D <- 978,500,000,000,000,000
      b. factor <- S, base <- D, exp <- period
      c. while exp > 0 iken:
            eğer (exp & 1) ise factor <- (factor * base + S / 2) / S
            exp <- exp >> 1
            eğer exp > 0 ise base <- (base * base + S / 2) / S
      d. rawSubsidy <- (unsigned __int128)(17 * COIN) * factor
      e. döndür (CAmount)((rawSubsidy + S / 2) / S)

2.  CMasternode::GetBlockValue(nHeight):
      a. maxMoneyOut <- Params().GetConsensus().nMaxMoneyOut
      b. eğer nHeight < 0 veya maxMoneyOut <= 0 ise döndür 0
      c. eğer nHeight == 0 ise döndür min(17 * COIN, maxMoneyOut)   // Konsensüs tavan koruması
      d. eğer nHeight == 1 ise döndür 0                              // Blok 1 = 0 KRISTA
      e. // L-1: Yükseklik-saf birikimli ödül hesabı (küresel nMoneySupply değişkeninden bağımsız)
         cumEmitted <- (unsigned __int128)(17 * COIN)               // Muhafazakâr 17 KRISTA başlangıç payı
      f. eğer cumEmitted >= maxMoneyOut ise döndür 0
      g. blocksSinceStart <- nHeight - 2
      h. fullPeriods <- blocksSinceStart / 259200
      i. remBlocks   <- blocksSinceStart % 259200
      j. p <- 0 .. fullPeriods - 1 için:
            periodSubsidy <- ComputeDecaySubsidyForPeriod(p)
            eğer periodSubsidy <= 0 ise döndür 0
            cumEmitted <- cumEmitted + (unsigned __int128)periodSubsidy * 259200
            eğer cumEmitted >= maxMoneyOut ise döndür 0
      k. nSubsidy <- ComputeDecaySubsidyForPeriod(fullPeriods)
      l. eğer nSubsidy <= 0 ise döndür 0
      m. cumEmitted <- cumEmitted + (unsigned __int128)nSubsidy * remBlocks
      n. eğer cumEmitted >= maxMoneyOut ise döndür 0
      o. nPriorSupply <- (CAmount)cumEmitted
      p. eğer nPriorSupply + nSubsidy > maxMoneyOut ise döndür maxMoneyOut - nPriorSupply
      q. döndür nSubsidy
```

Adım 2e'de (`src/masternode.cpp:81`) yer alan bilinçli muhafazakâr ayrıntıya dikkat edilmelidir: Ana ağ Genesis bloğu `0 KRISTA` bassa da `GetBlockValue`, tüm ağlarda tavan güvenliğini evrensel tutmak için `cumEmitted = 17 * COIN` ön payıyla başlar (`5.05M KRISTA` tampon aralığı içinde kaldığından daralma yaratmaz). Eşzamanlı olarak `ConnectBlock` (`src/main.cpp:2665`) etkin harcanabilir dolaşımı şu bağıntıyla günceller:
$$\texttt{nMoneySupply} \leftarrow \texttt{nMoneySupply} + (\texttt{nSpendableValueOut}_{128} - \texttt{nValueIn}_{128} - \texttt{nBurnedInBlock}_{128})$$
ve toplam net ihraç miktarının `nMint128 = (nValueOut128 - nValueIn128) + nFees128 <= CMasternode::GetBlockValue(nHeight) + nFees` koşulunu sağlamasını zorunlu kılar.

### 2.2 Biçimsel Yakınsama ve `L-1` Arz Değişmezliği Teoremleri

**Teorem 1 (Kesin Ayrık `128`-Bit Yakınsama, Kesim Dönemi ve Tampon Rezervi).** *`FIXED_SCALE = 10^18`, `DECAY_NUM = 0.9785 * 10^18`, `B_Q = 259,200` ve `S_0 = 17 * COIN = 1,700,000,000` satoshi parametreleriyle `ComputeDecaySubsidyForPeriod(p)` altında:*
1. *Kesin sürekli aritmetikte sonsuz geometrik seri $\Sigma_{\infty}^{\text{sürekli}} = \frac{17 \cdot 259{,}200}{1 - 0.9785} = 204{,}948{,}837.20930234\text{ KRISTA}$ sınırına yakınsar.*
2. *KristaTech'in ayrık `128`-bit tam sayı aritmetiğinde `ComputeDecaySubsidyForPeriod(p)` tüm $p \in \{0, \dots, 1009\}$ dönemleri için kesin pozitif kalır, ilk kez $p^* = 1010$. dönemde (Blok `261,792,002`, yani `252.50` 4Q-yılı veya `249.04` 365d-yılı) `0` satoshiye yuvarlanır ve $H \ge 2$ boyunca toplamda tam olarak **`204,948,837.15264001 KRISTA`** (`210,000,000 KRISTA` tavanının `%97.594684`'ü) üretir; böylece sürekli limitten `< 0.057 KRISTA` sapma ile **`5,051,162.84736000 KRISTA`** (`%2.405316`) tutarında basılamaz kalıcı bir tampon boşluğu bırakır.*

*İspat Taslağı.* $S = 10^{18}$ ölçeğinde ikili üs almanın doğrudan değerlendirilmesinde her kare alma adımı $|\epsilon| \le 0.5 \times 10^{-18}$ yuvarlama hatası getirir ve `rawSubsidy` değeri $(1.7 \times 10^9) \cdot 0.9785^p < 0.5$ satoshi olana dek monoton azalan kalır. $0.9785^p < (3.4 \times 10^9)^{-1}$ eşitsizliği $p > \ln(3.4 \times 10^9) / (-\ln 0.9785) \approx 21.947 / 0.021734 \approx 1009.8$ verir; ayrık en yakına yuvarlama $p = 1009$'da `1` satoshi verirken $p^* = 1010$'da (`H = 2 + 1010 * 259,200 = 261,792,002`) özdeş biçimde `0` olur. Tüm `1010` pozitif çeyrek üzerinden $\sum_{p=0}^{1009} 259{,}200 \cdot s_p$ toplamı tam olarak `20,494,883,715,264,001` satoshi (`204,948,837.15264001 KRISTA`) üretir; bu değer sürekli toplamdan $0.05666233\text{ KRISTA}$ farklıdır ve `nMaxMoneyOut` altında `210,000,000 - 204,948,837.15264001 = 5,051,162.84736000 KRISTA` kalıcı boşluk bırakır. `17 KRISTA` tutarındaki `L-1` başlangıç muhasebe payı dâhil edilse dahi $p^* = 1010$ doğal sıfırlanmasından önce tavan sınırı asla tetiklenmez. $\blacksquare$

**Teorem 2 (`L-1` Yükseklik-Saf Reorg Değişmezliği ve Kalıcı Yakım Geri Basılmazlığı).** *`CMasternode::GetBlockValue(H)` yalnızca blok yüksekliği $H$ ve değişmez `consensus.nMaxMoneyOut` sabitine bağlı olduğundan, (i) geçmiş uç geçmişinden veya geri sarma derinliğinden bağımsız olarak her çatal veya düğüm $G(H)$ blok ödülü üzerinde özdeş anlaşmaya varır ve (ii) ister `IsUnspendable()` / `mBurnAddresses` çıktılarıyla ister Model D sahipsiz pay yakımı (`nBurnedInBlock128`) yoluyla yakılan jetonlar dolaşımdaki etkin arzdan kalıcı olarak düşülür ve sonraki blok ödüllerinde asla yeniden basılamaz.*

*İspat Taslağı.* $H$ öncesi bloklardaki farklı işlem hacimleri veya yakımlar nedeniyle farklı tarihsel `nMoneySupply` yörüngeleri yaşamış iki zincir dalı ($B_1, B_2$) $H$ yüksekliğinde buluşsun. Algoritma 1 ne `nMoneySupply` ne de UTXO durumunu okur; yalnızca $H$ ve `consensus.nMaxMoneyOut` girdilerinin deterministik saf fonksiyonunu $G(H) \in \mathbb{Z}_{\ge 0}$ olarak değerlendirir (**i**). Dolayısıyla `ConnectBlock`, canlı dolaşım bakiyesi `nMoneySupply`'ı `nBurnedInBlock128 > 0` ölçüsünde azaltsa bile (`src/main.cpp:2665`), `GetBlockValue(H)` birikimli brüt emisyonu yakılan tutarı `cumEmitted`'dan düşmeksizin yüksekliğe göre sayar; böylece yakılan satoshiler `nMaxMoneyOut` altında asla yeniden ihraç alanı açamaz (**ii**). $\blacksquare$

**Tablo 1.** *KristaTech `v2.0.0.1` Çok Yüzyıllık Arz, Blok Ödülü ve Doygunluk Kilometre Taşları (Doğrulanmış Ayrık `128`-Bit Hesaplama, Ana Ağ Blokları `>= 2`).*

| Kilometre Taşı / Ufuk | Temsili Yükseklik (`H`) | Dönem (`p`) | Brüt Blok Ödülü (`KRISTA`) | Birikimli Basılan (`KRISTA`) | `210M` Üst Sınır %'si | Birikimli Net Havuz (`%93`, `%7` Hazine Hariç) |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| **Genesis ve Blok 1** | `0..1` | `—` | `0.00000000` | `0.00` | `%0.00` | `0.00` |
| **Model D / PoMBL Aktivasyonu** | `200` | `0` | `17.00000000` | `3,383.00` | `< %0.01` | `3,146.19` |
| **Erken Likidite (~42 Saat)** | `5,000` | `0` | `17.00000000` | `84,983.00` | `%0.04` | `79,034.19` (`18.82` MN eşd.) |
| **1. Yıl Sonu (`4Q` / `365d`)** | `1,036,801` / `1,051,199` | `3` / `4` | `15.92690580` / `15.58447732` | `17,065,278.04` / `17,289,663.35` | `%8.13` / `%8.23` | `15,870,708.58` / `16,079,387.00` |
| **2. Yıl Sonu (`4Q`)** | `2,073,601` | `7` | `14.60073543` | `32,709,597.96` | `%15.58` | `30,419,926.10` |
| **3. Yıl Sonu (`4Q`)** | `3,110,401` | `11` | `13.38499001` | `47,051,277.31` | `%22.41` | `43,757,687.90` |
| **5. Yıl Sonu (`4Q`)** | `5,184,001` | `19` | `11.24876105` | `72,251,545.70` | `%34.41` | `67,193,937.50` |
| **10. Yıl Sonu (`4Q`)** | `10,368,001` | `39` | `7.28318415` | `119,031,925.39` | `%56.68` | `110,699,690.61` |
| **20. Yıl Sonu (`4Q`)** | `20,736,001` | `79` | `3.05319464` | `168,931,478.74` | `%80.44` | `157,106,275.23` |
| **%90 Üst Sınır (~29.0 `365d` / 29.4 `4Q` yıl)** | `30,451,596` | `117` | `1.33679875` | `189,000,000.71` | `%90.00` | `175,770,000.66` |
| **%95 Üst Sınır (~41.2 `365d` / 41.7 `4Q` yıl)** | `43,259,214` | `166` | `0.46083632` | `199,500,000.28` | `%95.00` | `185,535,000.26` |
| **100. Yıl Sonu (`4Q`)** | `103,680,001` | `399` | `0.00291219` | `204,914,483.20` | `%97.58` | `190,570,469.38` |
| **Kesim Ufku (`252.5` `4Q` yılı)** | `261,792,002` | `1010` | `0.00000000` | `204,948,837.15` | `%97.59` | Tampon: `5,051,162.85 KRISTA` |

---

## 3. Seçenek A Model D Blok Ödül Mimarisi ve Kesin Satoshi Korunumu

### 3.1 Tek Aşamalı Geçiş (`1..199` Önyükleme $\rightarrow$ Blok `200` Birleşik Aktivasyon)

KristaTech, ara basamak indirimleri olmaksızın ağ ömrünü iki net işleyiş dönemine ayırır:

- **Önyükleme Dönemi (`Blok 2..199`):** İş Kanıtı blokları $T_0 = \lfloor 7G / 100 \rfloor$ tutarını (Dönem 0'da blok başı `1.19000000 KRISTA`) Geliştirici Hazinesine, kalan net havuzun $R = G - T_0$ (`15.81000000 KRISTA`) tamamını ise Klasik PoW madencisine ayırır; böylece Ana ağdaki `600` blokluk PoS stake olgunluk eşiğine (`UPGRADE_STAKE_MIN_DEPTH_V2`, Blok `2+` coinbase çıktılarını Blok `601+` itibarıyla stake edilebilir kılar) hızla dağıtık UTXO zemini hazırlanır.
- **Olgunlaşma Dönemi — UTXO Hijyeni (`Blok 1+`), Seçenek A Model D (`Blok 200+`) ve `"KTLQ"` Makbuzları (`Blok 201+`):** `UPGRADE_UTXO_HYGIENE` (`"UTXO_Hygiene"`) Ana ağ ve Testnet üzerinde Blok **`1`**, Regtest üzerinde Blok **`777`** itibarıyla (`nTreasuryPayoutInterval = 240` [`2s`] Ana ağ / `20` Testnet / `10` Regtest), `UPGRADE_ADAPTIVE_POW` (`1` Ana ağ/Testnet, `800` Regtest), `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_HARDENING_V1..V4`, `UPGRADE_SEGWIT`, `nAdamCoordWeightV2Height`, `nAdamOpenEntryHeight` ve `nLlmqWitnessIsolationHeight` ile birlikte Yükseklik `1`'den itibaren devreye girer; `UPGRADE_MODELD`, `UPGRADE_POMBL`, `UPGRADE_ADAM_V2`, `UPGRADE_POS`, `UPGRADE_STAKE_MIN_DEPTH_V2` ve `nTreasuryGovernanceStartHeight` Ana ağ (`nMaxMoneyOut = 210M`) ve Testnet üzerinde Blok `200`'de eşzamanlı etkinleşir (Regtest üzerinde `UPGRADE_MODELD = 200`, `UPGRADE_POMBL = 300`, `nTreasuryGovernanceStartHeight = 100`), ardından `UPGRADE_LLMQ_RECEIPT` (`"LLMQ_Receipt"`) Ana ağ, Testnet ve Regtest üzerinde birleşik Blok **`201`** itibarıyla etkinleşir.

### 3.2 Kesin Satoshi Bölüşümü, LLMQ Tanık İzolasyonu ve KTDIP3 Yönlendirmesi

`FillBlockPayee` ve `IsBlockPayeeValid` (`src/masternode-payments.cpp`) içinde Seçenek A Model D, brüt ödülü $G = \text{GetBlockValue}(H)$ Algoritma 2'de biçimselleştirildiği üzere satoshi düzeyinde deterministik biçimde paylaştırır:

```
Algoritma 2: Deterministik Model D Ödül Mutabakatı (FillBlockPayee / IsBlockPayeeValid)
Girdi : Yükseklik H >= 200, önceki indeks pindexPrev, bayrak fPoS, çözülenler vSolvedMiners,
        komite vCommitteeMiners (boyut M = 15), ücretler nFees, UTXO/KTDIP3 durumu
Çıktı : Tam satoshileri koruyan konsensüs-geçerli coinbase/coinstake vout dağılımı

1.  G <- CMasternode::GetBlockValue(H)
2.  T_0 <- GetBlockBaseTreasurySplit(H)             // (H > 1) ? (G * 7 / 100) : 0
3.  R <- G - T_0                                    // %93 Dağıtılabilir Net Havuz
4.  P_MN   <- R * 10 / 100                          // %10 Pasif MN Havuzu
5.  P_LLMQ <- R * 10 / 100                          // %10 LLMQ Yeter Çoğunluk Havuzu
6.  P_part <- R * 60 / 100                          // %60 İşbirlikçi Doğrulayıcılar (15 koltuk)

7.  // 0. Pasif Masternode Ödemesi (sıralı DIP3 listesi üzerinde VRF modulo)
    winIdx <- GetAdamSeed(pindexPrev).GetUint64(0) % |vActiveMns|
    Ödemeyi AppendDip3OrDirectPayment(pDip3List, winOwner, payee, P_MN) ile üret

8.  // 1. LLMQ Yeter Çoğunluk Ödemesi (GetTargetQuorumSize ile N in {5, 9, 11, 15})
    Eğer IsLlmqReceiptRequired(H, pindexPrev) ise   // UPGRADE_LLMQ_RECEIPT (201 MN,TN,RT; H-2'de >=5 MN):
      txPayee içindeki 99B "KTLQ" OP_RETURN qsigReceipt makbuzunu H-2 DIP3 ve H-1 başlık özetine göre doğrula
      Yalnız qsigReceipt.nSignerMask imzacılarına öde (P_LLMQ / N payı, artık yaln. |signers| == N iken)
      nPaidLlmqTotal <- sum(ödenen imzacılar)        // eksik slotlar 0 PoSe cezası alır (Seçenek 1A)
    Aksi hâlde Eğer IsLlmqWitnessIsolated(H) ise   // Yükseklik 1..200 (veya < 5 DIP3 MN):
      Başlığa bağlı tüm N aktif üyeye öde: P_LLMQ / N (+ artık son üyeye)
      nPaidLlmqTotal <- P_LLMQ
    Aksi hâlde                                      // İzolasyon öncesi tarihsel 1-blok gecikme kuralı:
      Yalnızca prevBlock.vQuorumSig imzacılarına öde (P_LLMQ / N payı, artık yaln. |signers| == N iken)
      nPaidLlmqTotal <- sum(ödenen imzacılar)

9.  // 2. İşbirlikçi Aktif Doğrulayıcı Koltukları (Eşit İş -> Eşit Ödeme, M = 15)
    nSeatBase <- P_part / M, nSeatRem <- P_part % M
    Her çözülen koltuk k in 0 .. |vSolvedMiners| - 1 için:
      fGiveRem <- (|vSolvedMiners| >= M) && (k + 1 == |vSolvedMiners|)
      amt_k <- nSeatBase + (fGiveRem ? nSeatRem : 0)
      Ödemeyi AppendDip3OrDirectPayment(pDip3List, vSolvedMiners[k], script_k, amt_k) ile üret
      nPaidPartTotal <- nPaidPartTotal + amt_k

10. // 3. Üretici ve Koordinatör Artık Muhasebesi (UPGRADE_UTXO_HYGIENE ile scriptPubKey birleştirme)
    Eğer fPoS ise:
      P_coord <- R * 3 / 100                        // %3 PoS İmza Koordinatörü (Model D öncesi %5)
      Koordinatör çıktısı P_coord üret (Model D çıktılarıyla birleşir; PoS vout[1..k] ayrı kalır)
      Stake Eden R - (P_MN + P_LLMQ + P_part + P_coord) + nFees değerini korur
    Aksi hâlde:
      PoW Koordinatörü txNew.vout[0], R - (P_MN + P_LLMQ + P_part) + nFees (+ eşleşen paylar) alır

11. // 4. Sahipsiz Paylar ve Dönemlik Temel Hazine (UPGRADE_UTXO_HYGIENE: 1 MN/TN, 777 RT)
    nUnclaimed <- (P_part - nPaidPartTotal) + (P_LLMQ - nPaidLlmqTotal)
    nBurn <- nUnclaimed / 2                         // Hijyen öncesi KTburn... P2PKH; Hijyen+ OP_RETURN <"KTBRN"> (0 UTXO)
    nEpochBase <- IsUtxoHygieneActive(H) ? GetEpochBaseTreasuryPayout(H) : T_0 // I = 240 (2s MN): H%I!=0 ise 0, H%I==0 ise toplam
    nTreasuryTotal <- nEpochBase + (nUnclaimed - nBurn) // Yalnızca > 0 olduğunda DeveloperFundAddress (KTeRC...) adresine
```

**LLMQ Tanık İzolasyonu, Hash-Taahhütlü `"KTLQ"` Makbuzu ve `UPGRADE_UTXO_HYGIENE` Arasındaki Rejimler (`src/masternode-payments.cpp`, `src/llmq.cpp`):** (a) İzolasyon öncesi tasarım belgelerinde (`KTIP-0006` taslak metni) `%10` LLMQ havuzunun yalnızca diskteki `prevBlock.vQuorumSig` içinde görünen imzacı alt kümesine ödeme yaptığı ve imzalamayan koltuk paylarının `nUnclaimedPartSplit` içine aktarıldığı belirtilir. (b) `nLlmqWitnessIsolationHeight = 1` etkinleştirmesi diskteki `vQuorumSig` alanını salt blok özeti sonrası kesinlik tanığına ($\ge \lfloor 2N / 3 \rfloor + 1$ BLS imzası) ayırmış ve `UPGRADE_LLMQ_RECEIPT` öncesinde P2P alt kümeleri (`4/5` ve `5/5`) arası coinbase ayrışmasını önlemek için başlığa bağlı tüm $N$ üyeye deterministik ödeme yapmıştır. (c) **`v2.1.1.0+` (`UPGRADE_LLMQ_RECEIPT`: birleşik `201` Mainnet, Testnet & Regtest)** ile birlikte, `IsLlmqReceiptRequired` geçerli olduğunda (`UPGRADE_LLMQ_RECEIPT`, `IsModelDActive(H-1)`, Regtest dışı `(H-1) > nAdamQuorumEnforcementHeight` ve `H-2`'de `>= 5` geçerli DIP3 MN), blok `H` içindeki `txPayee` (`vtx[0]` PoW / `vtx[1]` PoS coinstake) sonuna bir adet `nValue == 0` `OP_RETURN` `"KTLQ"` `99 B` `CQuorumSignature` eklenir. Doğrulama diskte `block(H-1)` veya RAM'de `mapQuorumBlockSigs` okumadan yalnızca deterministik `H-2` DIP3 durumu ve `H-1` başlık özetine baktığından konsensüs tanık dövülebilirliğine `%100` kapalı kalır; eşzamanlı olarak yalnızca imzacılara `P_LLMQ / N` ödenir (artık yalnız `N/N` iken), eksik paylar `%50/%50` Yakım/Hazineye gider ve **LLMQ PoSe cezası `0` (Seçenek `1A`)** kalır. (d) **`UPGRADE_UTXO_HYGIENE` (`v2.1.2.0`: Ana ağ & Testnet `1` / Regtest `777`)** ile birlikte üç UTXO-hijyen ilkesi devreye girer: `nBurn` harcanamaz `OP_RETURN <"KTBRN">` betiğine gider (`BuildProtocolBurnScript`, `CCoinsViewCache::AddCoin` içine `0` UTXO ekler ve `ConnectBlock`/`DisconnectBlock` içinde `IsUnspendable()` yoluyla kalıcı düşülürken `GetTransactionBurnAmount` içinde çift düşülmez), Model D ödemeleri (`%10` Pasif MN + `%10` LLMQ + `%60` Doğrulayıcılar + `%3` PoS Koordinatör) `CoalescePayments` ile `scriptPubKey` bazında birleştirilir (PoW üretici eşleşmeleri `txNew.vout[0]` içine katlanırken `IsValidPoLSelfRenewal` CLTV kontrolünü korumak için PoS stake `vout[1..k]` ayrı tutulur), ve temel `T_0` dönem içi bloklarda (`H % I != 0`) bekletilip `H % I == 0` olduğunda (`I = nTreasuryPayoutInterval = 240` blok = `2` saat Ana ağ [ilk dönem `[2..240]` = `239` blok = `284,41 KRISTA`, Blok `1` ödülü `0`; tam dönem `285,60 KRISTA`], `20` Testnet, `10` Regtest) ek DB veya undo durumu tutmaksızın emisyon dönemi gruplu `GetEpochBaseTreasuryPayout(H)` üzerinden tek çıktı olarak ödenirken, `nUnclaimedTreasurySplit > 0` ise anlık olarak blok bazında ödenmeye devam eder.

Ayrıca **KTDIP3 Ödeme Yönlendirmesi (`AppendDip3OrDirectPayment`, `src/masternode-payments.cpp:29–62`)**, her Masternode'un kayıtlı `scriptPayout` betiğini ve operatör komisyon oranını `nOperatorReward` $\in [0, 10{,}000]$ bps denetler:
$$n_{\text{op}} = \left\lfloor \frac{\text{\_\_int128}(A) \cdot n_{\text{OperatorReward}}}{10{,}000} \right\rfloor, \qquad n_{\text{owner}} = A - n_{\text{op}}$$
ve `ExtractDestination(scriptOperatorPayout, opDest)` başarılı olduğu sürece $n_{\text{op}} + n_{\text{owner}} = A$ eşitliğini kesin satoshi düzeyinde korur.

**Teorem 3 (Kesin Satoshi Korunumu ve `128`-Bit Fazla Basım Sağlamlığı).** *Seçenek A Model D altında $H \ge 200$ yüksekliğinde üretilen her konsensüs-geçerli blok için (ister PoW ister PoS, keyfi $N \in \{5, 9, 11, 15\}$ yeter çoğunluk boyutu, keyfi $0 \le k \le 15$ çözülen koltuk sayısı ve keyfi $0 \le b \le 10{,}000$ operatör baz puanı için) Hazine, Pasif MN, LLMQ, Aktif Doğrulayıcılar, Koordinatör, Stake Eden ve Protokol Yakımı çıktılarının toplamı tam satoshisine kadar `GetExpectedBlockMintLimit(H) + nFees` değerine (`UPGRADE_UTXO_HYGIENE` öncesi `GetBlockValue(H) + nFees` ve her tam `nTreasuryPayoutInterval` blokluk dönem boyunca birikimli olarak $\sum G(H) + \sum \texttt{nFees}$ değerine) eşittir; eşzamanlı olarak `ConnectBlock`'un `128`-bit basım doğrulaması tam sayı taşmasını önler.*

*İspat Taslağı.* Algoritma 2'nin 2–3. satırları gereği $T_0 + R = G$ sağlanır. PoW bloklarında `txNew.vout[0]` tam olarak $R - (P_{\text{MN}} + P_{\text{LLMQ}} + P_{\text{part}}) + \texttt{nFees}$ değerini alır ve $P_{\text{MN}}, P_{\text{LLMQ}}, P_{\text{part}}$ tam sayı bölmelerinden doğan `0..2` satoshilik artık toplamını soğurur; PoS bloklarında ise coinstake üreticisi stake çıktılarından `totalModelDSplits + nCoordPoSShare + nBlockBaseTreasury` düşerek $R - (P_{\text{MN}} + P_{\text{LLMQ}} + P_{\text{part}} + P_{\text{coord}}) + \texttt{nFees}$ tutarını korur. Ödenmeyen herhangi bir $(P_{\text{part}} - n_{\text{PaidPart}}) + (P_{\text{LLMQ}} - n_{\text{PaidLlmq}})$ farkı tanım gereği $n_{\text{Unclaimed}}$ değerine eşittir ve $n_{\text{Burn}} + (n_{\text{Unclaimed}} - n_{\text{Burn}}) = n_{\text{Unclaimed}}$ olduğundan her satoshi ya çözülmüş bir çıktıya ($n_{\text{op}} + (A - n_{\text{op}}) = A$, `CoalescePayments` altında toplamı değişmez biçimde) ya da Yakım/Sahipsiz-Hazine çıktılarına girer (`UPGRADE_UTXO_HYGIENE` sonrası sıfır-UTXO `OP_RETURN <"KTBRN">`). `UPGRADE_UTXO_HYGIENE` öncesinde blok başı sınır `GetExpectedBlockMintLimit(H) == G(H)` iken; sonrasında `GetExpectedBlockMintLimit(H) = R(H) + GetEpochBaseTreasuryPayout(H)` dönem içi bloklarda ($H \bmod I \ne 0$) $T_0(H)$ payını erteler ve $H \bmod I = 0$ olduğunda $\sum_{h=\max(2, H-I+1)}^{H} T_0(h)$ toplamını serbest bırakır; böylece `ConnectBlock` (`src/main.cpp:2456`) blok başı basımı işaretli `__int128` içinde reorg uyuşmazlığı olmadan doğrular (üst sınır $\approx 1.7 \times 10^{38}$; en yüksek olası tavan $2.1 \times 10^{16}$ satoshi) ve dönem boyunca toplam basım özdeş biçimde $\sum G(H) + \sum \texttt{nFees}$ olur. $\blacksquare$

**Tablo 2.** *Dönem `0..3` ve Dinamik LLMQ Üye Başı Kesin Model D Satoshi Dağılımı (`src/masternode.cpp` ve `src/masternode-payments.cpp` ile Doğrulanmıştır).*

| Emisyon Havuzu / Ölçüt | Dönem `0` (`H: 2..259,201`) | Dönem `1` (`H: 259,202..518,401`) | Dönem `2` (`H: 518,402..777,601`) | Dönem `3` (`H: 777,602..1,036,801`) |
| :--- | :---: | :---: | :---: | :---: |
| **Brüt Blok Ödülü $G(H)$** | `17.00000000` | `16.63450000` | `16.27685825` | `15.92690580` |
| **Temel Geliştirici Hazinesi (`%7`, $T_0$)** | `1.19000000` | `1.16441500` | `1.13938007` | `1.11488340` |
| **Dağıtılabilir Net Havuz (`%93`, $R$)** | `15.81000000` | `15.47008500` | `15.13747818` | `14.81202240` |
| **Pasif Masternode (`%10` $R$)** | `1.58100000` | `1.54700850` | `1.51374781` | `1.48120224` |
| **LLMQ Yeter Çoğunluk Havuzu (`%10` $R$)** | `1.58100000` | `1.54700850` | `1.51374781` | `1.48120224` |
| **$\hookrightarrow$ Üye Başı (`N=5` / `N=15`, Dönem 0)** | `0.31620000` (`0` artık) / `0.10540000` (`0` artık) | *(`N=9`: `0.17566666` + `6` sat artık)* | *(`N=11`: `0.14372727` + `3` sat artık)* | *(Artık son üyeye ödenir)* |
| **Aktif Doğrulayıcılar Toplamı (`%60` $R$)** | `9.48600000` | `9.28205100` | `9.08248690` | `8.88721344` |
| **$\hookrightarrow$ Çözülen Koltuk Başı (`15` koltuk taban)** | `0.63240000` (`0` sat artık) | `0.61880340` (`0` sat artık) | `0.60549912` (`15/15`'te `+10` sat) | `0.59248089` (`15/15`'te `+9` sat) |
| **PoW Kazananı / Koordinatör (`%20` + `nFees`)** | `3.16200000` | `3.09401700` | `3.02749566` | `2.96240448` |
| **PoS Stake Eden (`%17` + `nFees`) / PoS Koord (`%3`)** | `2.68770000` / `0.47430000` | `2.62991445` / `0.46410255` | `2.57337132` / `0.45412434` | `2.51804381` / `0.44436067` |

---

## 4. Oyun Teorik Teşvik Uyumu, Orantılı Sermaye VRF Tabanı ve `PoL` Stake Etme

### 4.1 Sansür, Koltuk Düşürme ve Yedek İkame Oyunlarının Ortadan Kaldırılması

Komite temelli PoW/PoS hibritlerinde temel bir saldırı yüzeyi **Koordinatör Rant Arayışıdır**: Blok $H$'yi öneren bir Koordinatör, dışlanan birincil doğrulayıcıların paylarını kalan aktif koltuklara dağıtabilseydi ya da $t = 60\text{s}$ zaman aşımından sonra eksik koltukları kendi Sybil anahtarlarıyla serbestçe doldurarak ekstra koltuk payı toplayabilseydi, rasyonel Koordinatörler kasıtlı olarak `60s` bekler, dürüst eşleri düşürür ve ödemelerine el koyardı. Model D bunu eşzamanlı yapısal ve mekanizma tasarımı kısıtlarıyla (`KTIP-0010`) etkisiz kılar:

**Teorem 4 (Dışlama ve Fırsatçı Yedek İkamesinin Kesin Kârsızlığı).** *Geçen süre $\Delta t$'de bir Model D bloğu oluşturan herhangi bir rasyonel Koordinatör $\mathcal{C}$ ele alınsın. Mempool çözümlerini gözlemleyen en az `2/3` dürüst BFT LLMQ çoğunluğu varsayımıyla:*
1. *(Koltuk Düşürmede Sıfır Yeniden Dağıtım Kazancı)* Dürüst bir doğrulayıcı koltuğunu $i$ boş bırakmak $\mathcal{C}$'nin kişisel blok ödemesini kesinlikle `0` satoshi artırır (`+0` Koordinatör payı; `nUnclaimed`, `%50` Yakım + `%50` Geliştirici Hazinesi olarak bölünür) ve öneriyi `R35-1 5s` birincil dışlama vetosu (`mapAdamSolutionFirstSeen >= 5s`) ile kesin redde açık hâle getirir.
2. *(Katı İkame Karşıtı Koruma)* $\Delta t = 60\text{s}$ öncesinde dürüst bir aynı-hat koltuğunu değiştirmek konsensüsü bozar (`ValidateAdamCommitteeForTime`); müttefik bir yedek adayı sokmak için bloğu $\Delta t \ge 60\text{s}$ kadar geciktirmeye çalışmak ise: (a) $\Delta t = 45\text{s}$'de Koordinatör tekelini kaybettirir (`ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45`), (b) `vStandbyMiners` içinde katı artan sıra zorunluluğu uygular ($\mathcal{C}$ rastgele favori Sybil yedek seçemez) ve (c) LLMQ elinde `vExpectedMiners[i]` için geçerli önbellek çözümü bulunduğunda `qblockprop` vetosuyla bloğu reddeder.

*İspat Taslağı.* Sav (1) için, Algoritma 2'nin 9–11. satırları uyarınca koltuk $i$'nin payı `nSeatBase` ya doğrudan `vExpectedMiners[i]` adresine gider ya da `nUnclaimed` (`%50` kalıcı yakım, `%50` Hazine) havuzuna akar; koltuk boş kaldığında ne Koordinatörün `%20` (`PoW`) / `%3` (`PoS`) payı, ne Stake Edenin `%17` payı ne de diğer koltukların `nSeatBase` tutarı artar (üstelik `1..14` satoshilik artık `nSeatRem` açıkça `vSolvedMiners.size() >= M` koşuluna bağlandığından kısmi dışlama cezalandırılır). `5s` veya daha önce görülmüş çözümler için `mapAdamSolutionFirstSeen` tetiklenen `qblockprop` vetosuyla (`src/net_processing.cpp`) birleşince dışlamanın beklenen getirisi kesin negatiftir. Sav (2) için, Koordinatör ayrıcalığı $\Delta t = 45\text{s}$ anında (yedek devrinin açıldığı $\Delta t = 60\text{s}$ anından tam `15` saniye önce) sona erer, sıra atlayan yedek indisleri reddedilir (`trackStandbyIdx <= prevStandbyIdxInTrack[expectedTrack]`) ve önbellekteki çözümler `qblockprop` ile ikameyi engeller. $\blacksquare$

### 4.2 `ADAM_FAIR_COORD_V5` Altında Kesin `%55.00` Aktif MN Koordinatör Tabanı

Çift Hatlı ADAM komite seçimi altında (`src/adam.cpp:1664–1696`), üç fonlu doğrulayıcı sınıfı Koordinatör VRF çekilişine katılmak üzere açık sermaye kilitler:
- **Aktif DIP3 Masternode'lar (`MN`):** `4,200 KRISTA` teminat (`65` taban ağırlık $\approx \sqrt{4200}$; sermaye ağırlıkları `4200 : 250 : 10`).
- **Coin-Lock Doğrulayıcıları (`CL`, Hat 1B):** `250 KRISTA` kilitli teminat (`8` Sybil-sertleştirilmiş V2 ağırlık, `250` sermaye ağırlığı).
- **Fonlu PoW-Lock Madencileri (`PL`, Hat 2A):** `10 KRISTA` kilit (`2` Sybil-sertleştirilmiş V2 ağırlık, `10` sermaye ağırlığı).
- **Ücretsiz Giriş Madencileri (`Track 2C`, `2` koltuk):** `0 KRISTA` kilit (sıfır Koordinatör VRF ağırlığı; yalnızca `%4.00` katılımcı koltuğu için yarışır).

Seçim anlık görüntüsündeki havuz sayıları $n_{\text{MN}}, n_{\text{CL}}, n_{\text{PL}}$ olmak üzere toplam kilitli sermayeler $S_{\text{MN}} = 4200 \cdot n_{\text{MN}}$ ve $S_{\text{nonMN}} = 250 \cdot n_{\text{CL}} + 10 \cdot n_{\text{PL}}$ olsun. `ADAM_FAIR_COORD_V5` altında (`src/adam.cpp:1668–1696`) her iki havuz da boş olmadığında ($S_{\text{MN}} > 0, S_{\text{nonMN}} > 0$) ve MN dışı kilitli sermaye eşiği aştığında ($11 \cdot S_{\text{nonMN}} > 9 \cdot S_{\text{MN}}$), `SelectAdamNodes` ağırlıkları tam `arith_uint256` duyarlılığında yeniden ölçekler:
$$w_{\text{MN}} = 4200 \cdot 11 \cdot S_{\text{nonMN}}, \qquad w_{\text{CL}} = 250 \cdot 9 \cdot S_{\text{MN}}, \qquad w_{\text{PL}} = 10 \cdot 9 \cdot S_{\text{MN}}$$

**Teorem 5 (Kesin `%55` Aktif MN Koordinatör Tabanı ve Sybil Parçalama Baskınlığı Direnci).** *$S_{\text{MN}}, S_{\text{nonMN}} > 0$ koşulunu sağlayan tüm pozitif havuz sayıları $(n_{\text{MN}}, n_{\text{CL}}, n_{\text{PL}})$ için:*
1. *Aktif Masternode'lara atanan toplam Koordinatör VRF seçilme olasılığı $\Pr[\text{Koord} \in \text{MN}] \ge \frac{11}{20} = \%55.00$ koşulunu sağlar, $11 S_{\text{nonMN}} > 9 S_{\text{MN}}$ olduğunda özdeş olarak `%55.00` değerini alır ve aynı anda `250 KRISTA` Coin-Lock ile `10 KRISTA` PoW-Lock düğümleri arasındaki `25 : 1` düğüm başı ağırlık oranını eksiksiz korur.*
2. *`4,200 KRISTA` sermayeyi daha düşük katmanlara bölmek (`4,000 KRISTA` maliyetli `16` Coin-Lock veya `4,200 KRISTA` maliyetli `420` PoW-Lock) Koordinatör payında KRISTA başı sermaye verimliliğini (`4200 : 250 : 10`) asla aşamaz ve `%55` tabanı bağlayıcı olduğunda ($11 S_{\text{nonMN}} > 9 S_{\text{MN}}$) tek bir Aktif MN tarafından kesin biçimde baskılanır.*

*İspat Taslağı.* Toplam sistem Koordinatör ağırlığı $W_{\text{tot}} = n_{\text{MN}} w_{\text{MN}} + n_{\text{CL}} w_{\text{CL}} + n_{\text{PL}} w_{\text{PL}}$'dir. $11 S_{\text{nonMN}} \le 9 S_{\text{MN}}$ iken ağırlıklar ölçeklenmez (`4200 : 250 : 10`), dolayısıyla $\frac{S_{\text{MN}}}{S_{\text{MN}} + S_{\text{nonMN}}} \ge \frac{S_{\text{MN}}}{S_{\text{MN}} + (9/11) S_{\text{MN}}} = \frac{11}{20} = 0.55$ sağlanır. $11 S_{\text{nonMN}} > 9 S_{\text{MN}}$ olduğunda yerine koyma işlemi:
$$n_{\text{MN}} w_{\text{MN}} = 11 \cdot S_{\text{MN}} \cdot S_{\text{nonMN}}, \qquad n_{\text{CL}} w_{\text{CL}} + n_{\text{PL}} w_{\text{PL}} = 9 \cdot S_{\text{MN}} \cdot S_{\text{nonMN}}$$
verir; bu da tam $\frac{11 S_{\text{MN}} S_{\text{nonMN}}}{(11 + 9) S_{\text{MN}} S_{\text{nonMN}}} = \frac{11}{20} = \%55.00$ oranını üretir (**1**). Ayrıca $w_{\text{CL}} / w_{\text{PL}} = (250 \cdot 9 S_{\text{MN}}) / (10 \cdot 9 S_{\text{MN}}) = 25 : 1$ oranı korunur. Taban etkinleştiğinde $\frac{w_{\text{MN}}}{4200} = 11 S_{\text{nonMN}} > 9 S_{\text{MN}} = \frac{w_{\text{CL}}}{250} = \frac{w_{\text{PL}}}{10}$ olduğundan Aktif MN olarak kilitlenen her `1 KRISTA`, parçalanmış Coin-Lock veya PoW-Lock girdilerinden $\frac{11 S_{\text{nonMN}}}{9 S_{\text{MN}}} > 1$ kat daha yüksek Koordinatör ağırlığı elde ederek Sybil bölmeyi etkisiz kılar (**2**). *(Not: Aktif doğrulayıcı koltuk rekabeti [`8` MN, `2` CL, `3` Fonlu PoW, `2` Ücretsiz] ayrıca hat kotaları ve bulmaca çözüm hızıyla yönetilir.)* $\blacksquare$

### 4.3 `PoL (1x–3x)` Kilit Kanıtı Stake Etme ve Simetrik Ücret Yönlendirmesi

`UPGRADE_POMBL` ve `UPGRADE_FAIRNESS` altında KristaTech, eski gönüllü `PoB 6x` yakım stake'ini ve `PoM 1.25x` çarpanlarını `PROTOCOL_VERSION = 71001` sürümünde budayarak konsensüs stake mekanizmasını yalnızca likit **Proof-of-Stake (`PoS`)** ve zaman kilitli **Proof-of-Lock (`PoL`)** eksenine sadeleştirir. `CalculateMPAWeight` (`src/kernel.cpp:603–645`) içinde $L > 0$ kalan blok yüksekliği CLTV/CSV kilidine sahip $A$ değerli bir UTXO şu tam sayı çekirdek ağırlığını kazanır:
$$W_{\text{PoL}}(A, L) = A + \left\lfloor \frac{\text{\_\_int128}(A) \cdot \Gamma \cdot \min(L, L_{\max})}{L_{\max}} \right\rfloor, \qquad \Gamma = 2, \; L_{\max} = 50{,}000\text{ blok}$$
Bu formül $L = 0$ için `1.00x`'ten $L \ge 50{,}000$ blok (`30s` blokta $\approx 17.36$ gün) için **`3.00x`** tavanına kadar sınırlı doğrusal çarpan sağlar. `IsValidPoLSelfRenewal` (`src/kernel.cpp:587–601`), `vout[1]` çıktısı `prevout.scriptPubKey` ile özdeş kaldığı ve `vout[1].nValue >= prevout.nValue` sağlandığı sürece kanonik CLTV kilitlerinde (`0 < lockTime < 500,000,000`) canlı bileşik PoS coinstake yenilemesine izin verir; `nStakeMinDepthV2 = 600` blok (Testnet'te `30`) ise hızlı stake öğütme (*grinding*) döngülerini önler. Üstelik **PoS işlem ücretlerinin `nFees` `%100`'ü doğrudan Stake Edene** ödenir (ücret yakımı yoktur), böylece PoS blok paketleme mempool ücret talebiyle hizalanır.

**Tablo 3.** *Model D Beş Sınıflı Katılımcı İktisadi, Sermaye-Ağırlık ve Ödül Hizalama Matrisi.*

| Katılımcı Sınıfı | Asgari Sermaye Kilidi | Komite Kotası / Yeter Çoğunluk Erişimi | Ödül Hakkı (`%93` Net $R$ Üzerinden) | Yönetişim / Konsensüs Yükümlülüğü |
| :--- | :---: | :--- | :--- | :--- |
| **Aktif DIP3 Masternode** | `4,200 KRISTA` (teminat çıktısı) | `8/15` ADAM koltuğuna dek; `<= N` LLMQ önceliği; `>= %55` Koord VRF tabanı | `%10` Pasif MN + `%10` LLMQ (`%10/N` her üye) + `%32`'ye dek Doğrulayıcı (`8 x %4`) + VRF Koord | `blsPoP` kaydı, PoSe çalışma süresi, `2/3` BFT LLMQ imzası (`4/5`..`11/15`) |
| **PoS / PoL Stake Eden** | Herhangi bir `600`-onaylı likit veya CLTV UTXO | PoS slot blok üretimi (`nTimeSlotLength = 15s`) | **Net $R$'nin `%17`'si + PoS `nFees`'in `%100`'ü** (`1x` PoS; `1x..3x` doğrusal PoL kilit çarpanı) | Çekirdek stake kanıtı + `vAdamCoordinatorSig` eşgüdümü (`%3` Koordinatöre) |
| **Coin-Lock Madencisi (Hat 1B)** | `250 KRISTA` (`coin-lock-miner` betiği) | `2/15` ADAM koltuğu (`+` azami `1` LLMQ eksik yedek) | Çözülen koltuk başı `%4.00` + PoW/PoS Koord VRF (`250` sermaye ağırlığı, PL'ye karşı `25:1`) | Etkin kayıt penceresi (Mainnet `2880` / Testnet `100` blok) + V4 `blsPoP` |
| **PoW-Lock Madencisi (Hat 2A)** | `10 KRISTA` (`pow-miner` betiği) | `3/15` ADAM koltuğu (`+` azami `3` LLMQ eksik yedek) | Çözülen koltuk başı `%4.00` + PoW/PoS Koord VRF (`10` sermaye ağırlığı) | Zincir içi X11KVS taahhütlü PoW bileti + kayıt yenileme |
| **Ücretsiz Giriş Madencisi (Hat 2C)** | `0 KRISTA` (`sıfır-coin`) | `2/15` açık ADAM koltuğu | Kesin **`%4.00` (Dönem 0'da `0.6324 KRISTA`)** Eşit İş -> Eşit Ödeme; `0` Koord ağırlığı | Engelsiz CPU/GPU merkezsizleşme hattı (`v2.0.0.1` açık giriş) |

---

## 5. Geliştirici Hazinesi Yönetişimi (`SEC-09`), Teminat Dengesi ve Güvenlik Bütçesi

### 5.1 Çift Saklamalı Çoklu Girdi Hazine Yetkilendirmesi (`SEC-09`)

`nTreasuryGovernanceStartHeight` yüksekliğinden itibaren (Ana ağ ve Testnet'te `200`, Regtest'te `100`), `%7.0` temel Geliştirici Hazinesi ve sahipsiz Model D paylarının `%50`'lik Hazine kısmı `Params().DeveloperFundAddress()` adresinde (Ana ağda `KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP`) zincir üzerinde birikir. Ne ele geçirilmiş bir vakıf anahtarının ne de izinsiz bir doğrulayıcı kliğinin ekosistem rezervlerini tek taraflı çekememesini sağlamak için `VerifyDeveloperFundInput` (`src/main.cpp:1775–1875`) çift kriptografik saklama dayatır:

```
Algoritma 3: Çift Saklamalı SEC-09 Geliştirici Hazinesi Doğrulaması (VerifyDeveloperFundInput)
Girdi : Harcayan tx, girdi indisi nIn, prevScriptPubKey, spendHeight, pindexPrev, CoinsView
Çıktı : Boole geçerlilik / DoS ret kodu

1.  Eğer prevScriptPubKey != devFundCanonicalScript ise:
      ExtractDestinations ile kanonik olmayan devFund kullanımını denetle -> varsa reddet
      döndür true (hazine dışı UTXO)
2.  Eğer spendHeight < consensus.nTreasuryGovernanceStartHeight ise:
      iptal et(DoS 100, "bad-txns-spend-devfund-early")
3.  Katı 3-itme scriptSig yapısını ayrıştır: [<ecdsaSig>, <pubKey>, <qsig>]
    (eksik itme -> "bad-txns-missing-quorum-sig"; sayı != 3 -> "bad-txns-malformed-quorum-sig")
4.  qsig'i llmq::CQuorumSignature nesnesine çöz (0x02 kompakt 99B veya 0x03 hibrit başlangıç; gömülü blockHash yok, artık bayt varsa reddet)
5.  quorum <- llmq::GetActiveQuorum(spendHeight, pindexPrevSpend, &view) getir
6.  // Çoklu girdi kanonik sighash normalleştirmesi:
    Kopya txTmp(tx) oluştur:
      devFundCanonicalScript harcayan TÜM idx in 0 .. txTmp.vin.size() - 1 için:
        3. itmeyi (<qsig>) çıkararak yalnızca [<ecdsaSig>, <pubKey>] bırak
    txHash <- txTmp.GetHash()
7.  Eğer !qsig.Verify(txHash, quorum, pindexPrevSpend, BLSDomain::LLMQ_TREASURY, spendHeight) ise:
      iptal et(DoS 100, "bad-txns-invalid-quorum-sig")   // GetQuorumThreshold(quorum.members.size()) ile katı 2/3 BFT floor(2N/3)+1 BLS kontrolü
8.  CheckSignatureEncoding(<ecdsaSig>, DERSIG | LOW_S | STRICTENC)
9.  [<ecdsaSig>, <pubKey>] ikilisini P2PKH(consensus.strTreasuryPubKey) üzerinde CScriptCheck ile doğrula
```

**Teorem 6 (`SEC-09` Altında Çift Saklamalı Tek Taraflı Olmayan Hazine Sağlamlığı).** *`Params().DeveloperFundAddress()` adresinde tutulan hiçbir UTXO şu üç koşul birlikte sağlanmadıkça harcanamaz: (i) zincir yüksekliği $H \ge \texttt{nTreasuryGovernanceStartHeight}$ olmalıdır, (ii) `strTreasuryPubKey` sahibi harcanan her UTXO'yu katı `DERSIG | LOW_S | STRICTENC` ECDSA kurallarıyla imzalamalıdır VE (iii) etkin LLMQ yeter çoğunluğunun katı `2/3` BFT üstün çoğunluğu ($\lfloor 2N / 3 \rfloor + 1 \in \{4, 7, 8, 11\}$) `BLSDomain::LLMQ_TREASURY` alanı içinde `txTmp.GetHash()` özetini imzalamalıdır—çoklu girdi normalleştirmesi girdiler arası bozulabilirliği ortadan kaldırır.*

*İspat Taslağı.* Koşul (i) doğrudan 2. adım (`bad-txns-spend-devfund-early`) tarafından zorunlu kılınır. Bir saldırgan Vakıf anahtarını `strTreasuryPubKey` ele geçirse bile, 3. `scriptSig` itmesi `<qsig>` olmaksızın veya sahtelenerek yapılan her deneme 3–7. adımlarda (`bad-txns-missing-quorum-sig` veya `bad-txns-invalid-quorum-sig`) başarısız olur; bu adım `BLSDomain::LLMQ_TREASURY` içinde izole edilmiş $\ge \lfloor 2N/3 \rfloor + 1$ dürüst aktif Masternode operatörünün BLS12-381 eşleme toplama doğrulamasını gerektirir. Tersine, kötü niyetli bir $2/3$ LLMQ grubu keyfi bir `txTmp.GetHash()` imzalasa dahi, `CScriptCheck` (adım 9) yürütme hedefini `GetScriptForDestination(treasuryKey.GetID())` ile değiştirir ve geçerli `strTreasuryPubKey` ECDSA imzası olmadan reddeder (**ii, iii**). Tüm eş-girdilerden `<qsig>` itmesinin tekdüze çıkarılması (adım 6), her `txTmp` özetinin döngüsel öz-referans yaratmaksızın tüm çıktılara, kilit sürelerine ve tanık dışı girdilere özdeş biçimde bağlanmasını sağlar. $\blacksquare$

### 5.2 Teminat Kilitleme Dengesi ve Uzun Kuyruk Ücret Geçişi

Masternode teminatını sabit **`4,200 KRISTA`** (`GetMasternodeNodeCollateral`) düzeyine yerleştirip Dönem 0'da `17 KRISTA` emisyonla eşleştirmek, hızlı merkezsizleşmeyi likidite emilimiyle dengeler:
- **Önyükleme Yeter Çoğunluk Kapasitesi:** Blok `200` itibarıyla `3,383 KRISTA` brüt (`3,146.19` net) basılır; Blok `5,000`'e (~42 saat) ulaşıldığında birikimli ihraç **`84,983 KRISTA`** (`79,034.19 KRISTA` net) olur ve bu da teorik olarak **`18.82` Masternode**'u (temel `5`-üyeli LLMQ yeter çoğunluğunun `~3.76x` katı ve `8`-koltuklu Model D MN kotasının `~2.35x` katı) destekler.
- **Dinamik Yeter Çoğunluk Ölçeklenmesi:** Aktif MN sayısı `<25` (`N = 5`), `25–49` (`N = 9`, `105k–205.8k KRISTA` kilitli), `50–99` (`N = 11`, `210k–415.8k KRISTA` kilitli) ve `>= 100` (`N = 15`, `>= 420k KRISTA` kilitli) eşiklerini geçtikçe teminat kilitlemesi büyüme dönemlerinde borsa dolaşımını organik olarak daraltır.
- **Yumuşak Ücret Piyasası Geçişi:** Bitcoin'in keskin 4 yıllık yarılanmalarının [1] aksine KristaTech'in `-%2.15` üç aylık sönümlenmesi `45+` aktif yıl boyunca öngörülebilir `~%8.33` yıllıklandırılmış daralma sağlar (`~29`. yılda `%90`, `~41`. yılda `%95` tavan ve `1009`. döneme dek pozitif satoshi emisyonu); ayrıca `5,051,162.85 KRISTA` tamponu ve simetrik `%100` PoS ücret yönlendirmesi (`nFees` doğrudan Stake Edene) ile desteklenir.

**Tablo 4.** *Karşılaştırmalı Parasal Mimari: Bitcoin, Dash, KristaTech Eski Taslağı ve KristaTech Seçenek A Model D.*

| İktisadi Parametre | Bitcoin (BTC) | Dash (DASH) | KristaTech Eski Tasarım Taslağı | KristaTech Seçenek A Model D (`v2.1.2.0`) |
| :--- | :--- | :--- | :--- | :--- |
| **Üst Sınır (Hard Cap)** | `21,000,000 BTC` | `~18,900,000 DASH` | `100,000,000 KRISTA` | **`210,000,000 KRISTA`** (`204.95M` asimptot, `5.05M` tampon) |
| **Ön Kazım (Premine)** | `0 BTC` | `0 DASH` (hızlı başlangıç tartışması) | Eski `5M` taslağı | **`0 KRISTA`** (Genesis ve Blok 1 = `0 KRISTA`) |
| **Sönümlenme Mekanizması** | `4` yılda bir `-%50` basamak | Yıllık `-%7.14` azalma | Dönem başı `-%5` azalma | **Üç ayda bir `-%2.15`** (`259,200` blok, `128`-bit `L-1` saf) |
| **Hazine ve Yakım** | Yok | `%10` Süperblok (`%5` etkin pay) | Sabit/yok | **`%7` Hazine (`2s` / `240` blok dönem, `SEC-09`) + Sıfır-UTXO `OP_RETURN` Yakım** |
| **Teminat Katmanları** | Yok | `1,000 DASH` | `250 KRISTA` | **`4,200` MN / `250` Coin-Lock / `10` PoW-Lock / `0` Ücretsiz** |
| **Blok Bölüşüm Dengesi** | `%100` PoW Madenci | `%47.5` MN / `%47.5` Madenci | `%95` MN / `%5` Madenci (çarpık) | **`%10` MN + `%10` LLMQ + `%60` Doğrulayıcılar + `%20` Üretici (`17/3` PoS)** |

---

## 6. Ertelenmiş Paylaşımlı Masternode Yol Haritası (`KTIP-0013` Rev 2), Ödünleşimler ve Sonuç

### 6.1 `KTIP-0013` Rev 2 Olgunluk Sonrası Paylaşımlı Masternode'lar (`UPGRADE_SHARED_MN`)

KristaTech halihazırda düşük sermayeli katılım kanallarını doğal olarak sunduğundan (`PoS`/`PoL`, `250 KRISTA` Coin-Lock, `10 KRISTA` PoW-Lock ve `0 KRISTA` Ücretsiz Giriş), **Paylaşımlı Masternode'lar (`KTIP-0013` Rev 2)** KRISTA değer artışı `4,200 KRISTA` tek-sahipli teminatı kısıtlayıcı hâle getirdiğinde etkinleştirilmek üzere olgunluk sonrası bir yükseltme (`UPGRADE_SHARED_MN`) olarak bilinçli biçimde ertelenmiştir. Etkinleştirildiğinde `CProRegTx` v3 ve `CProUpRegTx` v3, `4,200 KRISTA` tutarındaki bir Taproot (`kt1p...`, `OP_1 <32B>`) teminat çıktısının sahip ödüllerini `128`-bit deterministik mutabakatla `1..5` standart ortak sahip `vPayees` (`MAX_SHARED_MN_PAYEES = 5`, `MIN_SHARED_MN_SHARE_BPS = 2,000` = `%20` / `840 KRISTA` asgari pay, kesin toplam `10,000` bps) arasında paylaştırmasına (`<= 4` satoshilik artıklar ve geç kuyruk toz tutarları `vPayees[0]` içine katlanarak) olanak tanır ve Model D blok çıktı yelpazesini `%10` Pasif, `%32`'ye dek Doğrulayıcılar (`8 x %4`) ve `%10` LLMQ havuzları genelinde blok başına en fazla `70` (`N = 5`) ile `120` (`N = 15`) MN çıktısıyla (`21` alıcı altında `294`/`504` yerine) sınırlar. `KTIP-0013` açıkça **Aşama A**'yı (mevcut `SegWit + Taproot + OP_CHECKSIGADD + CSV + PSBT` ilkelleriyle mümkün olan konsorsiyum/DAO havuzları) **Aşama B**'den (KristaTech'in aktif BIP-141 bozulmaz `txid` katmanı üzerinde denetlenmiş `BIP327 MuSig2` ve çıktı kısıtlayıcı kovenantlar gerektiren güven gerektirmeyen anonim havuzlar) ayırır.

### 6.2 Mühendislik Ödünleşimleri ve Sonuç

Üç açık tasarım ödünleşimi dürüst akademik belgelemeyi hak etmektedir:
1. **Dışsal Zaman Çizelgesi Esnekliği Yokluğu:** Sabit `-%2.15` üç aylık emisyon kısa vadeli talep şoklarına göre algoritmik olarak genişlemez veya daralmaz; bunun yerine fiyat keşfi, dinamik `4,200 KRISTA` teminat kilitlemeleri ve otomatik `%50` sahipsiz pay yakımı başlıca içsel arz emicileri sağlar.
2. **Tanık-İzole Hash-Taahhütlü `"KTLQ"` İmzacı-Odaklı LLMQ Ödemesi (`Seçenek 1A`):** `UPGRADE_LLMQ_RECEIPT` (`v2.1.1.0`) öncesinde `nLlmqWitnessIsolationHeight = 1`, `4/5` ve `5/5` tanık alt kümeleri arasındaki zincir çatallarını önlemek için tüm $N$ üyeye eşit ödeme yapardı; `UPGRADE_LLMQ_RECEIPT` (`201` Mainnet, Testnet ve Regtest genelinde birleşik [ilk `v2.1.1.0`'da Mainnet `202`]) ile `txPayee` içine gömülen `99 B` `"KTLQ"` `OP_RETURN` makbuzu (`ComputeModelDLlmqPayments`), tanık dövülebilirliği bağışıklığını eksiksiz korurken katı `%10/N` imzacı-odaklı ödemeyi ve imzalamayanlar için `%50/%50` Yakım/Hazine kesintisini geri getirir, LLMQ PoSe cezasını ise **`0` (`Seçenek 1A`)** olarak tutar (`M-4` PoSe cezaları kaçırılan koordinatörlere ve ikame edilen sessiz komite koltuklarına uygulanır).
3. **Olgunluk Sonrası `Aşama B` Ertelenmiş İlkelleri:** `v2.1.2.0` (`71004`, `UPGRADE_SEGWIT = 1`) Yerel Taproot ile birlikte tam BIP-141/144 `txid` bozulmazlığını korusa da, `KTIP-0013` anonim Aşama B paylaşımlı havuzları denetlenmiş `BIP327 MuSig2` oturum eşgüdümü ve çıktı kısıtlayıcı kovenantlar (`OP_CTV` / MESCAL kovenantları) olgunlaşana dek bilinçli olarak bekletir.

**Sonuç.** Seçenek A Model D, KristaTech `v2.1.2.0` için biçimsel olarak doğrulanmış, tam sayı-kesin bir parasal temel kurmaktadır: sıfır ön kazımlı adil başlangıç, $p^* = 1010$'da doğal sonlanan (`210M` altında `204.95M` asimptot) deterministik `128`-bit üç aylık sönümlenme, `L-1` yükseklik-saf yakım geri dönülemezliği, tanık-izole `"KTLQ"` 1-blok gecikmeli imzacı-odaklı LLMQ hesap verebilirliği (`UPGRADE_LLMQ_RECEIPT`) ile sansürsüz `%50/%50` yakım/hazine mutabakatı, sıfır-UTXO `OP_RETURN <"KTBRN">` yakımı, blok içi `scriptPubKey` birleştirme ve durumsuz `240` blokluk (`2s` Ana ağ) dönemlik temel hazine ödemesi (`UPGRADE_UTXO_HYGIENE`), `ADAM_FAIR_COORD_V5` altında kanıtlanabilir `%55.00` Aktif MN Koordinatör ağırlık tabanı, `1x–3x` `PoL` zaman kilidi uyumu ve `2/3` BFT `SEC-09` çoklu girdi hazine saklaması.

---

## Kaynakça

[1] S. Nakamoto, "Bitcoin: A Peer-to-Peer Electronic Cash System," Whitepaper, 2008.  
[2] E. Duffield and D. Diaz, "Dash: A Payments-Focused Cryptocurrency," Whitepaper, 2014–2018.  
[3] S. King and S. Nadal, "PPCoin: Peer-to-Peer Crypto-Currency with Proof-of-Stake," 2012.  
[4] M. Carlsten, H. Kalodner, S. M. Weinberg, and A. Narayanan, "On the Instability of Bitcoin Without the Block Reward," *Proc. ACM CCS*, ss. 154–167, 2016.  
[5] I. Eyal and E. G. Sirer, "Majority Is Not Enough: Bitcoin Mining Is Vulnerable," *Communications of the ACM*, c. 61, sayı 7, ss. 95–102, 2018.  
[6] Y. Kwon et al., "Be Selfish and Avoid Dilemmas: Fork After Withholding (FAW) Attacks on Bitcoin," *Proc. ACM CCS*, ss. 195–209, 2017.  
[7] P. Daian et al., "Flash Boys 2.0: Frontrunning in Decentralized Exchanges, Miner Extractable Value, and Consensus Instability," *Proc. IEEE Symposium on Security and Privacy (S&P)*, ss. 910–927, 2020.  
[8] P. Wuille, J. Nick, and A. Towns, "BIP-341: Taproot: SegWit version 1 spending rules," *Bitcoin Improvement Proposals*, 2020.  
[9] D. Boneh, M. Drijvers, and G. Neven, "Compact Multi-Signatures for Smaller Blockchains," *Proc. ASIACRYPT*, LNCS c. 11273, ss. 435–464, 2018.  
[10] T. Roughgarden, "Transaction Fee Mechanism Design," *ACM SIGecom Exchanges*, c. 19, sayı 1, ss. 52–55, 2021.  
[11] T. Roughgarden, *Twenty Lectures on Algorithmic Game Theory*, Cambridge University Press, 2016.  
[12] G. Bissias et al., "Sybil-Resistant Mixing for Bitcoin," *Proc. WPES*, ss. 149–158, 2014.  
[13] M. Saleh, "Blockchain Without Waste: Proof-of-Stake," *The Review of Financial Studies*, c. 34, sayı 3, ss. 1156–1190, 2021.  
[14] KristaTech Core Contributors, *KTIP-0006 (Model D)*, *KTIP-0010 (Consensus Liveness & Incentives)*, *KTIP-0011 (Sentry & SEC-09 Treasury)* ve *KTIP-0013 Rev 2 (Shared Masternodes)*, 2026.  
[15] KristaTech Core Contributors, *Tokenomics Study (`doc/Tokenomics_Study.md`)*, *Hardcap Analysis (`doc/Hardcap_Analysis.md`)* ve `src/{masternode,masternode-payments,chainparams,main,kernel,adam,llmq}.cpp` (`v2.1.2.0`, `PROTOCOL_VERSION = 71004`), 2026.
