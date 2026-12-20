# Seçenek A Model D: KristaTech'te Deterministik 128-Bit Emisyon, Üst Sınır Yakınsaması ve Teşvik Uyumlu Token Ekonomisi

**Protokol Hedefi:** KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, `BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`, KTIP-0006, KTIP-0010, KTIP-0011, KTIP-0013 Rev 3, KTIP-0014, KTIP-0015, KTIP-0016)  
**Uygulama Modülleri:** `src/masternode.cpp`, `src/masternode-payments.cpp`, `src/llmq.cpp`, `src/chainparams.cpp`, `src/main.cpp`, `src/consensus/{params.h,upgrades.cpp,tx_verify.cpp}`, `src/kernel.cpp`, `src/adam/{adam_election.cpp,adam_registration.cpp,adam_puzzle.cpp,adam_cache.cpp,adam_pos_coord.cpp}`, `src/evo/{deterministicmns.cpp,rewardledger.cpp}`, `src/validation_{adam,treasury}.cpp`  
**Belge Sınıflandırması:** Biçimsel Parasal İktisat ve Konsensüs Mekanizma Tasarımı Şartnamesi

---

**Özet**

İş Kanıtı (PoW) ve Hisse Kanıtı (PoS) blokzincirleri sıklıkla yapısal iktisadi istikrarsızlıklardan muzdariptir: dik uçurumlu yarılanma (*halving*) şokları, blok üreticilerini aç bırakan ya da altyapı teminatını aşındıran dengesiz ödül dağılımları, zincir yeniden düzenlemeleri (*reorg*) altında durum ayrışması ve komite temelli konsensüste sansür ile yedek ikame rant arayışı. Bu çalışmada, KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`; sıfır zincir sıfırlamasıyla Genesis hash, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` değişmeksizin) bünyesinde devreye alınan para politikası, `128`-bit tam sayılı emisyon çizelgesi, birleştirilmiş **3 epoklu** `Consensus::UpgradeIndex` durum makinesi (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`), En İyi Çekirdek PoS (`STAKE_SCAN_BATCH_SIZE = 256`), `800 ms` `ThreadPoSCoordAuction` (`ADAM_SLOT_PRIORITY_WINDOW_MS = 2,500 ms`), emanetsiz paylaşımlı Masternode bölüşümü (`KTIP-0013`, `0xfffffffd` anlık ortak çıkış, P2P pazar yeri `shmnoffer`/`shmnjoin`/`shmnocancel`) ve katı **3 katmanlı rol ayrımına (`0 -> 250 -> 4,200 KRISTA`)** dayalı **Seçenek A Model D (`45/35/20`)** ödül mutabakat mimarisi biçimselleştirilmektedir. Ön kazımsız sıfır başlangıçla (Genesis ve Blok `1` içinde `0 KRISTA`) başlatılan KristaTech, brüt ihraç miktarını Blok `2` itibarıyla `30` saniyelik blok başına `17.00000000 KRISTA` düzeyinde açar ve `210,000,000 KRISTA` tavan sınırı altında her `259,200` blokta bir deterministik `128`-bit sabit noktalı ikili üs alma (`0.9785` üç aylık çarpanı) uygular. Kritik olarak `CMasternode::GetBlockValue`, **`L-1` yükseklik-saf birikimli tavan muhasebesini** uygular; böylece zincir yeniden düzenlemeleri değişmez kalır ve yakılan paralar yeniden basılmak yerine kalıcı olarak tedavülden kaldırılır. Kesin ayrık `128`-bit aritmetik yakınsaması hesaplanarak emisyonun $p^* = 1010$. dönemde (Blok `261,792,002`, yakl. `252.50` 4Q-yılı) `204,948,837.15264000 KRISTA` birikimli ihraçla (`210M` üst sınırının `%97.594684`'ü) sıfırlandığı ve kalıcı `5,051,162.84736000 KRISTA` (`%2.405316`) tampon boşluğu bıraktığı kanıtlanmaktadır. `BASE_NETWORK` (`ALWAYS_ACTIVE = 0`) Blok `1`'den itibaren kalıcı kuralları (SegWit/Taproot, `OP_CTV` + `MuSig2` + KTDIP3 v3 paylaşımlı MN'ler, sıfır-UTXO `OP_RETURN <"KTBRN">` protokol yakımı ve durumsuz `240` blokluk dönemlik temel hazine içeren UTXO Hijyeni, `HashX11KVS` Uyarlanabilir Kayıt PoW, KTDIP3 Deterministik Masternode'lar ve KTIP-0015 `rewarddb` birikimli ödül defteri, `'U'` undo kaydıyla başlangıç otomatik geri sarma) yürütürken; `UPGRADE_MODELD` (Mainnet, Testnet ve Regtest üzerinde Blok `200`, `nAdamQuorumEnforcementHeight = 200` ve `nTreasuryGovernanceStartHeight = 200` ile) PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2, P2PKH blok imzaları, Stake Min Depth v2 (`600` onay Mainnet -> `#602+` canlı PoS; `30` Testnet), `10` koltuklu ADAM/PoMBL işbirlikçi madenciliği, PoBLS koordinatör devri ve KTIP-0016 Model D ekonomisini birleştirir; `"KTLQ"` LLMQ yeter çoğunluk makbuzları Mainnet'te `nPrevHeight > nAdamQuorumEnforcementHeight` ile Blok `202+`'de ve Testnet/Regtest'te Blok `201+`'de devreye girer (`UPGRADE_MODELD` içinde `nAdamEmergencyLivenessHeight = 12165` [`300s` acil canlılıkta `0`'a gevşeme] ve `nAdamQuorumResilienceHeight = 16600` [LLMQ devir yedeği + pasif/PoSe-yasaklı MN sahip dışlama] ile birlikte). Brütün `%7.0` kısmının Geliştirici Hazinesine (`SEC-09`, ortak ECDSA + `2/3` BFT LLMQ yetkisi) ayrılmasının ardından kalan `%93.0` net havuz (**`45/35/20`**) şöyle bölünür: **`%10` Pasif Masternode**, **`%35` İmzacı-Odaklı LLMQ Yeter Çoğunluğu** (`M >= 25` kalıcı; `M < 25` erken-MN döneminde `35% * max(1, M) / 25` olarak ölçeklenir ve kalan pay `1:1` ADAM havuzuna aktarılır; `N \in \{5, 9, 11, 15\}`, `floor(2N/3)+1`, `"KTLQ"` imzacılarına `eff / N`), **`%35` MN-Dışı `10`-Koltuklu ADAM Madenci Komitesi** (`5` Coin-Lock `250 KRISTA` [`%17,5`] + `5` Free Entry `0 KRISTA` [`%17,5`], çift yönlü taşmalı ve `5 -> 3 -> 0` eşikli; eski `10 KRISTA PoW-Lock` kaldırılmıştır) ve **`%20` Üretici** (PoW `%20` + ücretler anında; PoS `%17` Stake Eden anında + `%3` PoS Koordinatör `rewarddb`); ertelenen paylar `rewarddb` içinde (`4.20000000 KRISTA` Dönem 0 eşiği, `2,880` blok hareketsizlik, `<= 16` ödeme/blok) birikirken sahipsiz paylar `%50` anında `OP_RETURN <"KTBRN">` yakımına ve `%50` `rewarddb` Birikimli Hazineye gider. Altı biçimsel teorem aracılığıyla sonlu ayrık yakınsama, `L-1` yakım kesinliği, satoshi ve `rewarddb` düzeyinde tam korunum, sansürün kârsızlığı ile güncel PoSe adaleti (`-5` `"KTLQ"`/Koord, `+5` yalnız kaçırılan birincil Koord, `0` LLMQ imzalamama), `ADAM_MN_COORD_V6` altında `%100` MN Koordinatör münhasırlığı ile 3 katmanlı Sybil direnci ve çift saklamalı `SEC-09` hazine sağlamlığı kanıtlanmaktadır.

---

## 1. Giriş ve Parasal Tasarım Felsefesi

Kripto para iktisat mühendisliği dört birbirine bağlı problemi eşzamanlı çözmek zorundadır: (1) enflasyon kaymasına ve arz muhasebesi hatalarına dirençli **inandırıcı uzun vadeli kıtlık**; (2) madencilik gelirinde ani %50 düşüşlere yol açan uçurumlardan kaçınan **yumuşak emisyon sönümlenmesi**; (3) tam teminatlı kesinlik doğrulayıcıları, likidite stake edenler, aktif bulmaca çözücüleri ve sermayesiz katılımcılar arasında **çok rollü teşvik hizalaması**; ve (4) dürüst katılımcıları dışlamaktan veya müttefik yedek anahtarları ikame etmekten doğacak her türlü mali kazancı ortadan kaldıran **sansür direnci**.

Erken dönem hibrit ağlar sıklıkla parametre dengesizliklerinden tökezlemiştir: ödülün aşırı büyük kısmını (`%80–%95`) pasif masternode operatörlerine ayırmak aktif blok üreticilerini aç bırakıp kronik borsa satış baskısı oluştururken, saf basamaklı yarılanma çizelgeleri organik işlem hacmi olgunlaşmadan sert ücret piyasası şokları üretir [1, 2, 3]. Daha da kötüsü, konsensüs blok ödülü tavanlarını değiştirilebilir küresel arz sayaçlarına (`nMoneySupply`) bağlamak yeniden düzenlemeler sırasında konsensüs ayrışmalarına yol açar ve açıkça yakılan jetonları üst sınıra dek istemeden yeniden basar.

KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`; KTIP-0006, KTIP-0010, KTIP-0011, aktif KTIP-0013 Rev 3 [14], KTIP-0014, KTIP-0015 ve KTIP-0016 kapsamında) bu kusurları birbirini destekleyen dört iktisadi ilkel aracılığıyla giderir:

1. **Sıfır Ön Kazımlı Yumuşak Üç Aylık Azalma ve `L-1` Yükseklik-Saf Arz Sınırı:** Brüt blok ihracı Blok `2`'de `17 KRISTA` ile başlar (Genesis ve Blok `1`'de `0 KRISTA`) ve her işlemci mimarisinde özdeş hesaplanacak biçimde $10^{18}$ ölçeğinde `unsigned __int128` sabit noktalı ikili üs alma yoluyla üç ayda bir (`259,200` blokta bir) `-%2.15` tam sayı sönümlenmesi uygular. Ödül sınırlaması yalnızca blok yüksekliğine (`L-1`) bağlı olduğundan arz tavanı reorg sırasından bağımsızdır ve geri döndürülemez deflasyonist yakımı güvenceler (**Teorem 1–2**).
2. **Birleştirilmiş 3-Epoklu Durum Makinesi, Model D `45/35/20` Bölüşümü, `"KTLQ"` Makbuzları ve KTIP-0015 `rewarddb`:** `BASE_NETWORK` (`ALWAYS_ACTIVE = 0`, Blok `1+` SegWit/Taproot, sıfır-UTXO `OP_RETURN <"KTBRN">` yakımı, durumsuz `240` blokluk dönemlik temel hazine ve KTIP-0015 `rewarddb`) üzerine oturan Blok `200` birleşik `UPGRADE_MODELD` epoku (ve Mainnet `202+` / Testnet-Regtest `201+` `99 B` `"KTLQ"` `OP_RETURN` makbuzları; `M < 25` erken-MN döneminde LLMQ payı `35% * max(1, M) / 25` ölçeğiyle kalan payı `1:1` ADAM havuzuna kaydırır), brütün `%7`'sini Geliştirici Hazinesine ayırır ve dağıtılabilir `%93` net ödülü satoshi-kesin 128-bit aritmetikle kalıcı durumda `%10` Pasif MN + `%35` İmzacı-Odaklı LLMQ + `%35` `10`-koltuklu ADAM madencileri (`5` Coin-Lock `%17,5` + `5` Free Entry `%17,5`) + `%20` Blok Üreticisi (`PoS`'ta `%17` Stake Eden + `%3` Koordinatör) olarak bölüştürür; ertelenen paylar `rewarddb` üzerinden (`4.20000000 KRISTA` Dönem 0 eşiği, `<= 16` ödeme/blok) temiz UTXO'larla yerleşir (**Teorem 3**). En İyi Çekirdek PoS (`STAKE_SCAN_BATCH_SIZE = 256`), `800 ms` `ThreadPoSCoordAuction` ve `2.500 ms` ADAM slot öncelik penceresi imza gecikmelerini ve yarış koşullarını önler.
3. **Sansür Karşıtı Yakım, Güncel PoSe Adaleti ve 3 Katmanlı Rol Ayrımı (`0 -> 250 -> 4,200 KRISTA`):** Sahipsiz koltuk ve imzasız LLMQ payları `%50` anında `OP_RETURN <"KTBRN">` yakımına ve `%50` `rewarddb` Birikimli Hazineye yönlendirilir; LLMQ `qblockprop` ikame yasağı ve `5s` birincil/`"KTLQ"` dışlama vetolarıyla birleşerek doğrulayıcı dışlamasını kârsız hâle getirirken, PoSe puanlaması (`-5` `"KTLQ"`/Koord, `+5` yalnız kaçırılan birincil Koord, `0` LLMQ imzalamama) kesinliği teşvik eder (**Teorem 4**). Öte yandan KTIP-0016 (`ADAM_MN_COORD_V6`), Masternode'ları (`4,200 KRISTA`) `vAdamMiners` madenci komitesinden kesin olarak çıkarırken `>= 1` MN varken Koordinatör VRF çekilişinde `%100` MN münhasırlığı uygular, `10 KRISTA PoW-Lock` katmanını kaldırır (`bad-txns-powlock-deprecated`) ve Sybil teminat parçalamasını etkisiz kılar (**Teorem 5**).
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

Adım 2e'de (`CMasternode::GetBlockValue`, `src/masternode.cpp`) yer alan bilinçli muhafazakâr ayrıntıya dikkat edilmelidir: Ana ağ Genesis bloğu `0 KRISTA` bassa da `GetBlockValue`, tüm ağlarda tavan güvenliğini evrensel tutmak için `cumEmitted = 17 * COIN` ön payıyla başlar (`5.05M KRISTA` tampon aralığı içinde kaldığından daralma yaratmaz). Eşzamanlı olarak `ConnectBlock` (`src/main.cpp`) etkin harcanabilir dolaşımı şu bağıntıyla günceller:
$$\texttt{nMoneySupply} \leftarrow \texttt{nMoneySupply} + (\texttt{nSpendableValueOut}_{128} - \texttt{nValueIn}_{128} - \texttt{nBurnedInBlock}_{128})$$
ve toplam blok içi basım miktarının (`ConnectBlock`, `src/main.cpp`, `GetExpectedBlockMintLimit`) `nMint128 = (nValueOut128 - nValueIn128) + nFees128 <= GetExpectedBlockMintLimit(nHeight, &rewardAccounting) + nFees` koşulunu sağlamasını zorunlu kılar.

### 2.2 Biçimsel Yakınsama ve `L-1` Arz Değişmezliği Teoremleri

**Teorem 1 (Kesin Ayrık `128`-Bit Yakınsama, Kesim Dönemi ve Tampon Rezervi).** *`FIXED_SCALE = 10^18`, `DECAY_NUM = 0.9785 * 10^18`, `B_Q = 259,200` ve `S_0 = 17 * COIN = 1,700,000,000` satoshi parametreleriyle `ComputeDecaySubsidyForPeriod(p)` altında:*
1. *Kesin sürekli aritmetikte sonsuz geometrik seri $\Sigma_{\infty}^{\text{sürekli}} = \frac{17 \cdot 259{,}200}{1 - 0.9785} = 204{,}948{,}837.20930233\text{ KRISTA}$ sınırına yakınsar.*
2. *KristaTech'in ayrık `128`-bit tam sayı aritmetiğinde `ComputeDecaySubsidyForPeriod(p)` tüm $p \in \{0, \dots, 1009\}$ dönemleri için kesin pozitif kalır, ilk kez $p^* = 1010$. dönemde (Blok `261,792,002`, yani `252.50` 4Q-yılı veya `249.04` 365d-yılı) `0` satoshiye yuvarlanır ve $H \ge 2$ boyunca toplamda tam olarak **`204,948,837.15264000 KRISTA`** (`210,000,000 KRISTA` tavanının `%97.594684`'ü) üretir; böylece sürekli limitten `< 0.057 KRISTA` sapma ile **`5,051,162.84736000 KRISTA`** (`%2.405316`) tutarında basılamaz kalıcı bir tampon boşluğu bırakır.*

*İspat Taslağı.* $S = 10^{18}$ ölçeğinde ikili üs almanın doğrudan değerlendirilmesinde her kare alma adımı $|\epsilon| \le 0.5 \times 10^{-18}$ yuvarlama hatası getirir ve `rawSubsidy` değeri $(1.7 \times 10^9) \cdot 0.9785^p < 0.5$ satoshi olana dek monoton azalan kalır. $0.9785^p < (3.4 \times 10^9)^{-1}$ eşitsizliği $p > \ln(3.4 \times 10^9) / (-\ln 0.9785) \approx 21.947 / 0.021734 \approx 1009.8$ verir; ayrık en yakına yuvarlama $p = 1009$'da `1` satoshi verirken $p^* = 1010$'da (`H = 2 + 1010 * 259,200 = 261,792,002`) özdeş biçimde `0` olur. Tüm `1010` pozitif çeyrek üzerinden $\sum_{p=0}^{1009} 259{,}200 \cdot s_p$ toplamı tam olarak `20,494,883,715,264,000` satoshi (`204,948,837.15264000 KRISTA`) üretir; bu değer sürekli toplamdan $0.05666233\text{ KRISTA}$ farklıdır ve `nMaxMoneyOut` altında `210,000,000 - 204,948,837.15264000 = 5,051,162.84736000 KRISTA` kalıcı boşluk bırakır. `17 KRISTA` tutarındaki `L-1` başlangıç muhasebe payı dâhil edilse dahi $p^* = 1010$ doğal sıfırlanmasından önce tavan sınırı asla tetiklenmez. $\blacksquare$

**Teorem 2 (`L-1` Yükseklik-Saf Reorg Değişmezliği ve Kalıcı Yakım Geri Basılmazlığı).** *`CMasternode::GetBlockValue(H)` yalnızca blok yüksekliği $H$ ve değişmez `consensus.nMaxMoneyOut` sabitine bağlı olduğundan, (i) geçmiş uç geçmişinden, `rewarddb` birikim bakiyelerinden veya geri sarma derinliğinden bağımsız olarak her çatal veya düğüm $G(H)$ blok ödülü üzerinde özdeş anlaşmaya varır ve (ii) ister `IsUnspendable()` (`OP_RETURN <"KTBRN">`) / `mBurnAddresses` çıktılarıyla ister Model D sahipsiz pay yakımı veya `rewarddb` toz budaması yoluyla yakılan jetonlar dolaşımdaki etkin arzdan kalıcı olarak düşülür ve sonraki blok ödüllerinde asla yeniden basılamaz.*

*İspat Taslağı.* $H$ öncesi bloklardaki farklı işlem hacimleri, `rewarddb` ödeme zamanlamaları veya yakımlar nedeniyle farklı tarihsel `nMoneySupply` yörüngeleri yaşamış iki zincir dalı ($B_1, B_2$) $H$ yüksekliğinde buluşsun. Algoritma 1 ne `nMoneySupply`, ne `rewarddb`, ne de UTXO durumunu okur; yalnızca $H$ ve `consensus.nMaxMoneyOut` girdilerinin deterministik saf fonksiyonunu $G(H) \in \mathbb{Z}_{\ge 0}$ olarak değerlendirir (**i**). Dolayısıyla `ConnectBlock`, harcanabilir olmayan `OP_RETURN <"KTBRN">` çıktılarını `nSpendableValueOut128` dışına bırakıp `nBurnedInBlock128 > 0` ölçüsünde canlı dolaşım bakiyesi `nMoneySupply`'ı azaltsa bile (`src/main.cpp`), `GetBlockValue(H)` birikimli brüt emisyonu yakılan tutarı `cumEmitted`'dan düşmeksizin yüksekliğe göre sayar; böylece yakılan satoshiler `nMaxMoneyOut` altında asla yeniden ihraç alanı açamaz (**ii**). $\blacksquare$

**Tablo 1.** *KristaTech `v2.6.0.0` Çok Yüzyıllık Arz, Blok Ödülü ve Doygunluk Kilometre Taşları (Doğrulanmış Ayrık `128`-Bit Hesaplama, Ana Ağ Blokları `>= 2`).*

| Kilometre Taşı / Ufuk | Temsili Yükseklik (`H`) | Dönem (`p`) | Brüt Blok Ödülü (`KRISTA`) | Birikimli Basılan (`KRISTA`) | `210M` Üst Sınır %'si | Birikimli Net Havuz (`%93`, `%7` Hazine Hariç) |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| **Genesis ve Blok 1** | `0..1` | `—` | `0.00000000` | `0.00` | `%0.00` | `0.00` |
| **Birleşik `UPGRADE_MODELD` Aktivasyonu** | `200` | `0` | `17.00000000` | `3,383.00` | `< %0.01` | `3,146.19` |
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

## 3. Seçenek A Model D Blok Ödül Mimarisi, `rewarddb` ve Kesin Satoshi Korunumu

### 3.1 Birleştirilmiş 3-Epoklu `UpgradeIndex` Durum Makinesi ve Tek Aşamalı Geçiş

KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`), ağ ömrünü ara basamak indirimleri olmaksızın iki net işleyiş dönemine ayıran **3 kanonik epoklu** `Consensus::UpgradeIndex` durum makinesini (`src/consensus/params.h`, `src/consensus/upgrades.cpp`, `src/chainparams.cpp`) yürütür:

| `Consensus::UpgradeIndex` | İsim (`NetworkUpgradeInfo`) | Aktivasyon Yüksekliği (Mainnet / Testnet / Regtest) | Biçimsel Kapsam ve Konsensüs İnvariantları |
| :--- | :--- | :---: | :--- |
| `BASE_NETWORK` | `"Base"` | `ALWAYS_ACTIVE` (`0`) | Temel ağ ve kalıcı Blok-`1` kuralları (`nHeight >= 1` doğrudan): SegWit/Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` kompakt bloklar), UTXO Hijyeni (sıfır-UTXO `OP_RETURN <"KTBRN">` yakımı, durumsuz `240`-blokluk dönemlik temel hazine), Uyarlanabilir Kayıt PoW (`HashX11KVS`, `15–19` bit Mainnet / `12–16` Testnet / `8–12` Regtest, `20` blok tazelik, `240` blok kira, tavan 150), KTDIP3 Deterministik Masternode'lar (`protx`, BLS12-381) ve KTIP-0015 Deterministik Birikimli Ödül Defteri (`rewarddb`). |
| `UPGRADE_MODELD` | `"ModelD"` | `200` / `200` / `200` | PoS/PoL `v12`, `BIP65` CLTV, Zaman Protokolü v2 (`nTimeSlotLength = 15s`), P2PKH blok imzaları, Stake Min Depth v2 (`600` onay Mainnet $\rightarrow$ PoS `#602+`; `30` Testnet; `2` Regtest), `10` koltuklu ADAM/PoMBL işbirlikçi madenciliği (`5` Coin-Lock + `5` Free Entry), PoBLS koordinatör devri ile En İyi Çekirdek PoS (`STAKE_SCAN_BATCH_SIZE = 256`), `800 ms` `ThreadPoSCoordAuction`, `2.500 ms` ADAM slot önceliği ve KTIP-0016 Model D (`45/35/20`, `M < 25` erken-MN LLMQ rampasıyla) ekonomisini birleştiren Blok-`200` Hibrit Geçiş Epoku (`nAdamQuorumEnforcementHeight = 200` Mainnet [`0` TN/RT], `nTreasuryGovernanceStartHeight = 200` MN/TN [`100` RT]). `"KTLQ"` LLMQ makbuzları Mainnet'te `nPrevHeight > nAdamQuorumEnforcementHeight` üzerinden Blok `202+`'de (Testnet/Regtest'te Blok `201+`'de) zorunludur. `UPGRADE_MODELD` içi yükseklik-kapılı dayanıklılık: `nAdamEmergencyLivenessHeight = 12165` (`1` TN/RT, `300s` acil canlılıkta `0`'a gevşeme) ve `nAdamQuorumResilienceHeight = 16600` (`1` TN/RT, epok içi LLMQ devir yedeği + pasif/PoSe-yasaklı MN sahip dışlama). |
| `UPGRADE_TESTDUMMY` | `"Test_dummy"` | `NO_ACTIVATION_HEIGHT` (`-1`) | Standart test ve yükseltme çerçevesi yer tutucusu. |

> **Tarihsel Evrim Notu:** `v2.3.1.0` öncesindeki (`v1.x–v2.2.0.0`) tarihsel sürümlerde ayrı `Consensus::UpgradeIndex` girdileri olarak tanımlanmış olan `19` ayrıntılı bayrak — `7` sürekli aktif bayrak (`UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`) ve `12` ara bayrak (`UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, `UPGRADE_POMBL`) — Mainnet/Testnet konsensüs kuralları birebir korunarak ve sıfır zincir sıfırlamasıyla (`Genesis hash`, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` değişmeden) bu `3` kanonik girdi altında birleştirilip enum yapısından çıkarılmıştır.

Bu durum makinesi altında ağ iki net operasyonel aşamadan geçer:
- **Önyükleme Aşaması (`Blok 2..199`, `BASE_NETWORK`):** İş Kanıtı blokları $T_0 = \lfloor 7G / 100 \rfloor$ tutarını (Dönem 0'da blok başı `1.19000000 KRISTA`, `240` blokluk dönem sonlarında `GetEpochBaseTreasuryPayout` ile toplu ödenir) Geliştirici Hazinesine, kalan net havuzun $R = G - T_0$ (`15.81000000 KRISTA`) tamamını ise Klasik PoW madencisine ayırır; böylece Ana ağdaki `600` blokluk PoS stake olgunluk eşiğine (`nStakeMinDepthV2 = 600`, Blok `2` coinbase çıktılarını Blok `602+` itibarıyla stake edilebilir kılar) hızla dağıtık UTXO zemini hazırlanır.
- **Model D Olgunlaşma Aşaması (`Blok 200+`, `UPGRADE_MODELD` ve Mainnet `202+` `"KTLQ"`):** Blok `200`'de `UPGRADE_MODELD` (Mainnet, Testnet ve Regtest üzerinde tekdüze `200`) KTIP-0016 **`45/35/20`** ödül dağılımını (`M < 25` LLMQ rampasıyla), `10` koltuklu MN-dışı ADAM madenciliğini ve hibrit PoS/PoL blok üretimini başlatır; `"KTLQ"` `OP_RETURN` LLMQ imzacı makbuzları ise Testnet/Regtest'te Blok `201+`'de, Mainnet'te `nPrevHeight > nAdamQuorumEnforcementHeight` koşuluyla Blok `202+`'de zorunlu kılınır.

### 3.2 Kesin Satoshi Bölüşümü, `"KTLQ"` Makbuzları, KTIP-0015 `rewarddb` ve KTDIP3 Yönlendirmesi

`FillBlockPayee`, `IsBlockPayeeValid` ve `ComputeBlockRewardLedgerAccounting` (`src/masternode-payments.cpp`) içinde KTIP-0016 Model D (`45/35/20`) ile KTIP-0015 `rewarddb` (`src/evo/rewardledger.cpp`), brüt ödülü $G = \text{GetBlockValue}(H)$ Algoritma 2'de biçimselleştirildiği üzere satoshi düzeyinde deterministik biçimde paylaştırır ve ertelenen alacakları deftere işler:

```
Algoritma 2: Deterministik KTIP-0016 Model D ve KTIP-0015 rewarddb Ödül Mutabakatı
Girdi : Yükseklik H >= 200, önceki indeks pindexPrev, bayrak fPoS, çözülenler vSolvedMiners,
        MN-dışı komite vCommitteeMiners (boyut M_seats = 10: 5 Coin-Lock + 5 Free), ücretler nFees,
        rewarddb durumu pLedger (H - 1 ucunda), UTXO/KTDIP3 durumu (aktif MN sayısı M)
Çıktı : Tam satoshileri ve L-1 defter özdeşliğini koruyan coinbase/coinstake vout ve rewarddb farkı

1.  G <- CMasternode::GetBlockValue(H)
2.  T_0 <- GetBlockBaseTreasurySplit(H)             // (H > 1) ? (G * 7 / 100) : 0
3.  R <- G - T_0                                    // %93 Dağıtılabilir Net Havuz
4.  ComputeModelDNetSplits(G, M, P_MN, P_LLMQ, P_part):
      P_MN        <- R * 10 / 100                   // %10 Pasif MN Havuzu
      P_LLMQ_base <- R * 35 / 100                   // Kalıcı %35 İmzacı-Odaklı LLMQ Havuzu
      P_part_base <- R * 35 / 100                   // Kalıcı %35 MN-Dışı ADAM Madenci Komitesi
      eğer M < 25 ise:                              // MODEL_D_LLMQ_RAMP_MNS = 25 erken-MN rampası
        P_LLMQ <- (P_LLMQ_base * max(1, M)) / 25
        P_part <- P_part_base + (P_LLMQ_base - P_LLMQ) // Kullanılmayan kısım 1:1 ADAM'a kayar
      değilse:
        P_LLMQ <- P_LLMQ_base
        P_part <- P_part_base

7.  // 0. Pasif Masternode Alacağı (%10, sıralı DIP3 listesi üzerinde VRF modulo -> rewarddb)
    winIdx <- GetAdamSeed(pindexPrev).GetUint64(0) % |vActiveMns|
    AppendDip3OrDirectPayment(pDip3List, winOwner, payee, P_MN, vRawCredits)

8.  // 1. İmzacı-Odaklı LLMQ Yeter Çoğunluk Alacağı (%35 kalıcı, GetTargetQuorumSize ile N in {5, 9, 11, 15})
    Eğer IsLlmqReceiptRequired(H, pindexPrev) ise   // IsModelDActive(H-1) & (H-1 > nAdamQuorumEnf) & >=5 MN(H-2) -> MN 202+, TN/RT 201+:
      txPayee içindeki 99B "KTLQ" OP_RETURN qsigReceipt makbuzunu H-2 DIP3 ve H-1 başlık özetine göre doğrula
      Yalnız qsigReceipt.nSignerMask imzacılarına P_LLMQ / N alacak yaz (artık yaln. |signers| == N iken)
      nPaidLlmqTotal <- sum(alacak yazılan imzacılar) // eksik slotlar 0 PoSe cezası alır (Seçenek 1A)
    Aksi hâlde                                      // Yükseklik 200–201 MN (veya H-2'de < 5 DIP3 MN başlangıç durumu):
      Başlığa bağlı tüm N aktif üyeye P_LLMQ / N (+ artık son üyeye) alacak yaz -> nPaidLlmqTotal <- P_LLMQ

9.  // 2. MN-Dışı İşbirlikçi ADAM Madenci Koltukları (%35 temel + M<25 aktarım, M_seats = 10: 5 CL + 5 Free)
    nSeatBase <- P_part / M_seats, nSeatRem <- P_part % M_seats // Kalıcı M>=25 Dönem 0: 0.55335000 KRISTA/koltuk (%3.50 R)
    Her çözülen koltuk k in 0 .. |vSolvedMiners| - 1 için:
      fGiveRem <- (|vSolvedMiners| >= M_seats) && (k + 1 == |vSolvedMiners|)
      amt_k <- nSeatBase + (fGiveRem ? nSeatRem : 0)
      GetScriptForDestination(vSolvedMiners[k].GetID()) betiğine amt_k tutarını vRawCredits içine ekle
      nPaidPartTotal <- nPaidPartTotal + amt_k

10. // 3. Üretici Anlık Yerleşimi ve PoS Koordinatör Alacağı (%20 + %100 nFees)
    Eğer fPoS ise:
      P_coord <- R * 3 / 100                        // %3 PoS İmza Koordinatörü -> vRawCredits (rewarddb)
      AppendDip3OrDirectPayment(pDip3List, effectiveCoord, coordFbScript, P_coord, vRawCredits)
      Stake Eden R - (P_MN + P_LLMQ + P_part + P_coord) + nFees (%17 + %100 nFees) tutarını anında vout[1..k]'da korur
    Aksi hâlde:
      PoW Koordinatörü txNew.vout[0], R - (P_MN + P_LLMQ + P_part) + nFees (%20 + %100 nFees) tutarını anında alır

11. // 4. Sahipsiz Paylar, KTIP-0015 rewarddb Mutabakatı, Sıfır-UTXO Yakım ve Dönemlik Temel Hazine
    nUnclaimed <- (P_part - nPaidPartTotal) + (P_LLMQ - nPaidLlmqTotal)
    nUnclaimedBurn <- nUnclaimed / 2                // Anında sıfır-UTXO OP_RETURN <"KTBRN"> yakımı
    nUnclaimedTreasury <- nUnclaimed - nUnclaimedBurn
    Eğer nUnclaimedTreasury > 0 ise DeveloperFundAddress() için vRawCredits içine ekle
    CoalescePayments(vRawCredits, vCreditedPayments) -> D_accrued <- sum(vCreditedPayments) (rewarddb alacak)
    flushes <- pLedger->SelectFlushesForHeight(H)   // H-1 rewarddb üzerinden deterministik 1-blok gecikmeli FIFO (maks. 16 + 16 toz)
    flushes.vFlushes çıktılarını üret (PoW'da vout[0] eşleşmesi anında vout[0] içine katlanır)
    nExpectedBurn <- nUnclaimedBurn + flushes.nTotalDustBurned
    Eğer nExpectedBurn > 0 ise OP_RETURN <"KTBRN"> (BuildProtocolBurnScript) çıktısı üret
    nEpochBase <- GetEpochBaseTreasuryPayout(H)     // I = 240 (2s MN): H%I!=0 ise 0, H%I==0 ise toplam
    Eğer nEpochBase > 0 ise DeveloperFundAddress() (KTeRC...) çıktısı üret
```

**LLMQ Tanık İzolasyonu, `"KTLQ"` Makbuzu, UTXO Hijyeni ve KTIP-0015 `rewarddb` Katmanları (`src/masternode-payments.cpp`, `src/llmq.cpp`, `src/evo/rewardledger.cpp`):** (a) Blok `200` öncesinden itibaren yerleşik olan tanık izolasyonu, diskteki `vQuorumSig` alanını salt blok özeti sonrası kesinlik tanığına ($\ge \lfloor 2N / 3 \rfloor + 1$ BLS imzası) ayırarak P2P alt kümeleri (`4/5` ve `5/5`) arasındaki coinbase ayrışmasını engeller. (b) **`UPGRADE_MODELD` sonrası (`202+` Mainnet, `201+` Testnet & Regtest)** `IsLlmqReceiptRequired` geçerli olduğunda (`IsModelDActive(H-1)`, `(H-1) > nAdamQuorumEnforcementHeight` ve `H-2`'de `>= 5` geçerli DIP3 MN), blok `H` içindeki `txPayee` (`vtx[0]` PoW / `vtx[1]` PoS coinstake) sonuna bir adet `nValue == 0` `OP_RETURN` `"KTLQ"` `99 B` `CQuorumSignature` makbuzu (`BuildLlmqReceiptScript` / `ExtractLlmqReceiptFromTx`) eklenir. Doğrulama diskte `block(H-1)` veya RAM'de `mapQuorumBlockSigs` okumadan yalnızca deterministik `H-2` DIP3 durumu ve `H-1` başlık özetine baktığından konsensüs tanık dövülebilirliğine `%100` kapalı kalır; eşzamanlı olarak **`%35` (`M < 25` iken `35% * max(1, M) / 25`) LLMQ havuzundan** yalnızca `qsigReceipt.nSignerMask` imzacılarına `P_LLMQ / N` tahakkuk ettirilir (artık yalnız `N/N` iken), eksik paylar `%50/%50` Yakım/Birikimli-Hazineye gider ve **LLMQ PoSe cezası `0` (Seçenek `1A`)** kalır. (c) `BASE_NETWORK` altında Blok **`1`**'den itibaren aktif olan **UTXO Hijyeni** ve **KTIP-0015 `rewarddb` (`CRewardLedgerManager`)**, her 30s blokta `~26–29M`/yıl düzeyine çıkabilecek mikro ödül UTXO şişmesini (`~%85–90` oranında azaltarak yılda `~3.2–4.2M` toplam UTXO tavanına) önler:
- `nExpectedBurn` harcanamaz sıfır-UTXO `OP_RETURN <"KTBRN">` betiğine gider (`BuildProtocolBurnScript`, `CCoinsViewCache::AddCoin` içine `0` UTXO ekler ve `IsUnspendable()` yoluyla kalıcı düşülürken `GetTransactionBurnAmount` içinde çift düşülmez);
- Durumsuz `T_0` dönem içi bloklarda (`H % I != 0`) bekletilip `H % I == 0` olduğunda (`I = nTreasuryPayoutInterval = 240` blok = `2` saat Ana ağ [ilk dönem `[2..240]` = `239` blok = `284.41 KRISTA`; tam dönem `285.60 KRISTA`], `20` Testnet, `10` Regtest) ek DB veya undo durumu olmaksızın `GetEpochBaseTreasuryPayout(H)` üzerinden tek çıktı olarak ödenir;
- Model D ertelenen alacakları (`%10` Pasif MN + `%35` LLMQ + `%35` ADAM madencileri + `%3` PoS Koordinatör + `%50` Sahipsiz Hazine) `CoalescePayments` ile `scriptPubKey` bazında birleştirilerek `rewarddb` içine işlenir (`D_accrued(H)`). Tamamen `H-1` defter durumuna bakan 1-blok gecikmeli `SelectFlushesForHeight(H)` ise açlıksız FIFO (`nFirstCreditHeight ASC, scriptPubKey ASC`) ile **emisyonla ölçeklenen eşiğe** (`max(0.01 KRISTA, GetBlockValue(max(2, H)) * 21 / 85)` $\Rightarrow$ Dönem 0'da **`4.20000000 KRISTA`**; Testnet/Regtest'te `1/10` = `1.70 KRISTA`) ulaşan hesapları (Tier 0) ve **`2,880` blok (`24s`)** hareketsiz kalan `>= 0.0001 KRISTA` (`10,000` sat) hesapları (Tier 1) blok başına **en fazla `16` temiz `0`-ücretli UTXO** hâlinde (`F_flushed(H)`, PoW eşleşmeleri `vout[0]`'a katlanarak) öder; **`259,200` blok (`90 gün`)** bekleyen `< 10,000` sat toz bakiyeler ise (Tier 2, en fazla `16` kayıt) budanarak `OP_RETURN <"KTBRN">` yakımına katılır (`B_dust(H)`).

Ayrıca **KTDIP3 Ödeme Yönlendirmesi (`AppendDip3OrDirectPayment`, `src/masternode-payments.cpp`)**, her Masternode'un kayıtlı `scriptPayout` betiğini ve operatör komisyon oranını `nOperatorReward` $\in [0, 10{,}000]$ bps denetler:
$$n_{\text{op}} = \left\lfloor \frac{\text{\_\_int128}(A) \cdot n_{\text{OperatorReward}}}{10{,}000} \right\rfloor, \qquad n_{\text{owner}} = A - n_{\text{op}}$$
ve `ExtractDestination(scriptOperatorPayout, opDest)` başarılı olduğu sürece $n_{\text{op}} + n_{\text{owner}} = A$ eşitliğini kesin satoshi düzeyinde koruyarak `rewarddb` içine aktarır.

**Teorem 3 (Kesin Satoshi Korunumu, KTIP-0015 `rewarddb` Özdeşliği ve `128`-Bit Fazla Basım Sağlamlığı).** *KTIP-0016 `v2.6.0.0` Model D (`45/35/20` + `M < 25` LLMQ ramp-in) ve `BASE_NETWORK` KTIP-0015 `rewarddb` altında $H \ge 200$ yüksekliğinde üretilen her konsensüs-geçerli blok için (ister PoW ister PoS, keyfi $N \in \{5, 9, 11, 15\}$ yeter çoğunluk boyutu, keyfi $0 \le k \le 10$ çözülen madenci koltuğu sayısı, keyfi $0 \le b \le 10{,}000$ operatör baz puanı ve $H-1$ ucundan belirlenmiş keyfi `flushes` seçimi için):*
1. *(Blok Başı Satoshi Korunumu)* Blok içi net basım miktarı tam satoshisine kadar `GetExpectedBlockMintLimit(H, &rewardAccounting) + nFees` değerine eşittir:
$$\text{ExpectedMint}(H) = G(H) - T_0(H) + T_{\text{epoch}}(H) - D_{\text{accrued}}(H) + F_{\text{flushed}}(H) + B_{\text{dust}}(H)$$
2. *(Kümülatif `L-1` Defter Korunum Özdeşliği)* Tüm $0 \dots H$ blokları üzerinden (kullanıcı kaynaklı `mBurnAddresses` harcamaları hariç) harcanabilir dolaşım, `rewarddb` birikim bakiyesi, bekleyen dönem hazinesi ve toplam protokol yakımı toplam emisyonla özdeştir:
$$\texttt{nMoneySupply}(H) + \texttt{TotalAccrued}(H) + \texttt{PendingEpochTreasury}(H) + \sum_{i=0}^{H} \texttt{ProtocolBurns}(i) \equiv \sum_{i=0}^{H} G(i)$$
*Eşzamanlı olarak `ConnectBlock`'un `128`-bit basım doğrulaması (`src/main.cpp`) tam sayı taşmasını önler.*

*İspat Taslağı.* Algoritma 2 ve `ComputeModelDNetSplits` gereği $T_0(H) + R(H) = G(H)$ ve her aktif MN sayısı $M$ için $P_{\text{MN}} + P_{\text{LLMQ}}(M) + P_{\text{part}}(M) = \lfloor 0.1R \rfloor + 2\lfloor 0.35R \rfloor \le 0.8R$ sağlanır ($M < 25$ iken LLMQ payındaki azalış 1:1 ADAM havuzuna eklenir, enflasyon artışı sıfırdır). PoW bloklarında `txNew.vout[0]` doğrudan $R - (P_{\text{MN}} + P_{\text{LLMQ}}(M) + P_{\text{part}}(M)) + \texttt{nFees}$ değerini (artı eşleşen `rewarddb` ödemesini) alarak `0..3` satoshilik tam sayı bölme artık toplamını soğurur; PoS bloklarında ise coinstake üreticisi stake çıktılarından `totalModelDSplits + nCoordPoSShare + nTreasurySplit` düşerek $R - (P_{\text{MN}} + P_{\text{LLMQ}}(M) + P_{\text{part}}(M) + P_{\text{coord}}) + \texttt{nFees}$ tutarını korur. Kalan $P_{\text{MN}} + n_{\text{PaidLlmq}} + n_{\text{PaidPart}} + P_{\text{coord}}$ tutarı ile $n_{\text{UnclaimedTreasury}} = n_{\text{Unclaimed}} - n_{\text{UnclaimedBurn}}$ tutarı ($n_{\text{op}} + (A - n_{\text{op}}) = A$ ve `CoalescePayments` altında değişmez toplamla) `vCreditedPayments` içine girerek toplamı $D_{\text{accrued}}(H)$ yapar, dolayısıyla $R(H) - D_{\text{accrued}}(H) = \text{ÜreticiAnlık}(H) + n_{\text{UnclaimedBurn}}(H)$ sağlanır. `FillBlockPayee` ve `IsBlockPayeeValid`, `H-1` ucundan belirlenen $F_{\text{flushed}}(H)$ çıktılarını, $T_{\text{epoch}}(H) = \texttt{GetEpochBaseTreasuryPayout}(H)$ çıktısını ve `OP_RETURN <"KTBRN">` üzerine yazılan $n_{\text{UnclaimedBurn}}(H) + B_{\text{dust}}(H)$ toplamını bloğa birebir eklediğinden toplam blok çıktısı eksi harcanan girdiler eksi ücretler tam olarak $G(H) - T_0(H) + T_{\text{epoch}}(H) - D_{\text{accrued}}(H) + F_{\text{flushed}}(H) + B_{\text{dust}}(H)$ olur (**1**). `PrepareBlock` / `CommitBlock` (`src/evo/rewardledger.cpp`, kalıcı `'U'` undo kaydıyla başlangıçta çökme sonrası otomatik geri sarma korumalı), `TotalAccrued` bakiyesini her blokta tam olarak $+D_{\text{accrued}}(H) - F_{\text{flushed}}(H) - B_{\text{dust}}(H)$ kadar güncellerken, `PendingEpochTreasury` $+T_0(H) - T_{\text{epoch}}(H)$ kadar ve `nMoneySupply` (`src/main.cpp`) harcanabilir çıktılar (yani `Mint(H)` eksi `OP_RETURN <"KTBRN">` protokol yakımları) kadar güncellenir; $0 \dots H$ arasında toplanınca $+D_{\text{accrued}}, -F_{\text{flushed}}, -B_{\text{dust}}, +T_0, -T_{\text{epoch}}$ terimleri teleskopik olarak birbirini götürür ve işaretli `__int128` (`max` $\approx 1.7 \times 10^{38} \gg 2.1 \times 10^{16}$ sat) taşma riski olmaksızın (**2**) özdeşliğini verir. $\blacksquare$

**Tablo 2.** *Dönem `0..3` KTIP-0016 `v2.6.0.0` Model D (`45/35/20` Kalıcı Denge `M >= 25`), Dinamik LLMQ Üye Başı ve `rewarddb` Eşiği Kesin Satoshi Dağılımı (`src/masternode.cpp`, `src/masternode-payments.cpp` ve `src/evo/rewardledger.cpp` ile Doğrulanmıştır).*

| Emisyon Havuzu / Ölçüt | Dönem `0` (`H: 2..259,201`) | Dönem `1` (`H: 259,202..518,401`) | Dönem `2` (`H: 518,402..777,601`) | Dönem `3` (`H: 777,602..1,036,801`) |
| :--- | :---: | :---: | :---: | :---: |
| **Brüt Blok Ödülü $G(H)$** | `17.00000000` | `16.63450000` | `16.27685825` | `15.92690580` |
| **Temel Geliştirici Hazinesi (`%7`, $T_0$)** | `1.19000000` | `1.16441500` | `1.13938007` | `1.11488340` |
| **Dağıtılabilir Net Havuz (`%93`, $R$)** | `15.81000000` | `15.47008500` | `15.13747818` | `14.81202240` |
| **Pasif Masternode (`%10` $R$, `rewarddb`)** | `1.58100000` | `1.54700850` | `1.51374781` | `1.48120224` |
| **İmzacı-Odaklı LLMQ Havuzu (`%35` $R$ @ `M>=25`, `rewarddb`)** | `5.53350000` | `5.41452975` | `5.29811736` | `5.18420784` |
| **$\hookrightarrow$ Üye Başı (`N=5` / `N=9` / `N=11` / `N=15`)** | `1.10670000` / `0.61483333+3` / `0.50304545+5` / `0.36890000` | `1.08290595` / `0.60161441+6` / `0.49222997+8` / `0.36096865` | `1.05962347+1` / `0.58867970+6` / `0.48164703+3` / `0.35320782+6` | `1.03684156+4` / `0.57602309+3` / `0.47129162+2` / `0.34561385+9` |
| **ADAM Madenci Komitesi (`%35` temel $R$ @ `M>=25`, `10` koltuk)** | `5.53350000` | `5.41452975` | `5.29811736` | `5.18420784` |
| **$\hookrightarrow$ Çözülen Koltuk Başı (`10` koltuk: `5` CL + `5` Free)** | `0.55335000` (`0` sat artık) | `0.54145297` (`10/10`'da `+5` sat) | `0.52981173` (`10/10`'da `+6` sat) | `0.51842078` (`10/10`'da `+4` sat) |
| **$\hookrightarrow$ Hat Payları (`%17.5` CL / `%17.5` Free, `M>=25`)** | `2.76675000` / `2.76675000` | `2.70726485` / `2.70726485` | `2.64905865` / `2.64905865` | `2.59210390` / `2.59210390` |
| **PoW Üretici / Koordinatör (`%20` + `nFees`, anında)** | `3.16200000` | `3.09401700` | `3.02749565` | `2.96240448` |
| **PoS Stake Eden (`%17` + `nFees`, anında) / PoS Koord (`%3`, `rewarddb`)** | `2.68770000` / `0.47430000` | `2.62991445` / `0.46410255` | `2.57337131` / `0.45412434` | `2.51804381` / `0.44436067` |
| **`rewarddb` Ödeme Eşiği (`max(0.01, 21G/85)`)** | `4.20000000` | `4.10970000` | `4.02134145` | `3.93488260` |

*(Not: Aktif geçerli KTDIP3 MN sayısı $M < 25$ iken `ComputeModelDNetSplits` ile $P_{\text{LLMQ}}(M) = \lfloor \lfloor 0.35R \rfloor \cdot \max(1, M) / 25 \rfloor$ olur ve kullanılmayan pay 1:1 ADAM madencilerine eklenir [Dönem 0: $M=0..1$ iken `%68.6` / koltuk başı `1.08456600`, $M=5$ iken `%63.0` / `0.99603000`, $M=10$ iken `%56.0` / `0.88536000`].)*

---

## 4. Oyun Teorik Teşvik Uyumu, 3 Katmanlı Rol Ayrımı ve `PoL` Stake Etme

### 4.1 Sansür, Koltuk Düşürme, Yedek İkame Oyunları ve PoSe Hesap Verebilirliği

Komite temelli PoW/PoS hibritlerinde temel bir saldırı yüzeyi **Koordinatör Rant Arayışıdır**: Blok $H$'yi öneren bir Koordinatör, dışlanan birincil madencilerin veya imzacıların paylarını kalan aktif koltuklara dağıtabilseydi ya da $t = 60\text{s}$ zaman aşımından sonra eksik koltukları kendi Sybil anahtarlarıyla serbestçe doldurarak ekstra koltuk payı toplayabilseydi, rasyonel Koordinatörler kasıtlı olarak `60s` bekler, dürüst eşleri düşürür ve ödemelerine el koyardı. Model D (`KTIP-0010` + `KTIP-0016` + `KTIP-0015`) bunu eşzamanlı yapısal ve mekanizma tasarımı kısıtlarıyla etkisiz kılar:

**Teorem 4 (Dışlama ve Fırsatçı Yedek İkamesinin Kesin Kârsızlığı).** *Geçen süre $\Delta t$'de $M = 10$ koltuklu (`5` Coin-Lock + `5` Free Entry; eşik `5 -> 3 -> 0` Mainnet/Regtest [`nAdamEmergencyLivenessHeight = 12165`, `300s` acil canlılık], `3 -> 0` Testnet) bir Model D bloğu oluşturan herhangi bir rasyonel Koordinatör $\mathcal{C}$ ele alınsın. Mempool çözümlerini ve önceki blok imzalarını gözlemleyen en az `2/3` dürüst BFT LLMQ çoğunluğu varsayımıyla:*
1. *(Koltuk ve `"KTLQ"` İmzacısı Düşürmede Sıfır Yeniden Dağıtım Kazancı)* Dürüst bir madenci koltuğunu $i \in \{0, \dots, 9\}$ veya $H-1$ bloğuna ait geçerli bir `"KTLQ"` LLMQ imzacısını boş bırakmak $\mathcal{C}$'nin kişisel blok ödemesini kesinlikle `0` satoshi artırır (`+0` Koordinatör payı; `nUnclaimed`, `%50` anında sıfır-UTXO `OP_RETURN <"KTBRN">` Yakım + `%50` `rewarddb` Birikimli Hazine olarak bölünür) ve öneriyi `R35-1 5s` birincil çözüm/`"KTLQ"` makbuz dışlama vetolarıyla (`mapAdamSolutionFirstSeen >= 5s`, $\Delta t < 90\text{s}$ iken `mapQuorumSigFirstSeen >= 5s`) kesin redde açık hâle getirir.
2. *(Katı Aynı-Kulvar İkame Karşıtı Koruma ve Güncel PoSe Puanlaması)* $\Delta t = 60\text{s}$ öncesinde dürüst bir aynı-hat madenci koltuğunu değiştirmek konsensüsü bozar (`ValidateAdamCommitteeForTime`); müttefik bir yedek adayı sokmak için bloğu $\Delta t \ge 60\text{s}$ kadar geciktirmeye çalışmak ise: (a) $\Delta t = 45\text{s}$'de Koordinatör tekelini kaybettirir (`ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45`, `>= 2` MN varken `GetAdamFallbackCoordinatorCandidates` Aktif MN'ler üzerinden XOR sıralı devir yapar), (b) `vStandbyMiners` içinde katı artan aynı-kulvar (`Coin-Lock -> Coin-Lock`, `Free Entry -> Free Entry`) sıra zorunluluğu uygular ($\mathcal{C}$ rastgele favori Sybil yedek seçemez), (c) LLMQ elinde `vExpectedMiners[i]` için geçerli önbellek çözümü bulunduğunda `qblockprop` vetosuyla bloğu reddeder ve (d) KTIP-0016 PoSe kuralları (`CDeterministicMNManager::ProcessBlock`, `src/evo/deterministicmns.cpp`) gereği kaçırılan birincil Koordinatöre (`missedPrimaryCoordKey`) **`+5` PoSe** cezası uygularken doğrulanan `"KTLQ"` imzacılarına (`vVerifiedLlmqSigners`) ve imzalayan aktif Koordinatöre (`signingCoordKey`) **`-5` PoSe** iyileşmesi (`0` LLMQ imzalamama cezası, `nPoseReviveCooldownBlocks = 120`) verir.

*İspat Taslağı.* Sav (1) için, Algoritma 2'nin 8–11. satırları uyarınca kalıcı dengede (`M >= 25`) koltuk $i$'nin payı `nSeatBase` (`P_part / 10 = %3.50 R`) ve her `"KTLQ"` imzacısının payı `P_LLMQ / N` (`%35 R / N`) ya doğrudan hak sahibine `rewarddb` üzerinden alacak yazılır ya da `nUnclaimed` (`%50` anında `OP_RETURN <"KTBRN">` yakım, `%50` `rewarddb` Hazine) havuzuna akar; koltuk veya imzacı boş bırakıldığında ne Koordinatörün `%20` (`PoW`) / `%3` (`PoS`) payı, ne Stake Edenin `%17` payı, ne Pasif MN'nin `%10` payı ne de diğer koltukların `nSeatBase` tutarı artar (üstelik `1..9` satoshilik artık `nSeatRem` açıkça `vSolvedMiners.size() >= M` koşuluna ve `nLLMQRemainder` açıkça `|signers| == N` koşuluna bağlandığından kısmi dışlama cezalandırılır). `>= 5s` önceden önbellekte görülmüş çözümler ve imzalar için tetiklenen `qblockprop` vetosuyla (`src/net_processing.cpp` `qblockprop` doğrulaması) birleşince dışlamanın beklenen getirisi kesin negatiftir. Sav (2) için, Koordinatör ayrıcalığı $\Delta t = 45\text{s}$ anında (yedek madenci devrinin açıldığı $\Delta t = 60\text{s}$ anından tam `15` saniye önce) sona erer, `ValidateAdamCommitteeForTime` (`src/adam/adam_election.cpp`) kulvar değiştirmeyi ve sıra atlayan yedek indislerini (`trackStandbyIdx <= prevStandbyIdxInTrack[expectedTrack]`) reddeder, önbellekteki çözümler `qblockprop` ile ikameyi engeller ve `CDeterministicMNManager` Masternode'ları artık `vAdamMiners` dışında tuttuğundan yalnız kaçırılan birincil Koordinatöre `+5` PoSe uygulayarak liderlik canlılığını cezalandırıcı biçimde korur. $\blacksquare$

### 4.2 KTIP-0016 Katı 3 Katmanlı Rol Ayrımı (`0 -> 250 -> 4,200 KRISTA`) ve `ADAM_MN_COORD_V6`

KTIP-0016 (`v2.6.0.0`, `src/adam/adam_election.cpp`, `src/adam/adam_registration.cpp`, `src/consensus/tx_verify.cpp`), eski `10 KRISTA` Fonlu `PoW-Lock` ara katmanını kalıcı olarak kaldırır (sıfırdan büyük `MatchPoWLockRegistration` çıktıları konsensüs, mempool, madenci, RPC ve Qt genelinde `"bad-txns-powlock-deprecated"` ile koşulsuz reddedilir; `MatchPoWLockRegistration` yalnızca `0 KRISTA` Free Entry için korunur) ve ağı birbirinden kesin çizgilerle ayrılmış **3 katmanlı** bir katılım mimarisine (`0 -> 250 -> 4,200 KRISTA`) dönüştürür:

1. **Aktif DIP3 Masternode'lar (`4,200 KRISTA`, KTDIP3):** `SelectAdamNodes` (`src/adam/adam_election.cpp`) `masternodeKeys` kümesini `minerPool` havuzundan kesin olarak çıkarır (ve `nAdamQuorumResilienceHeight = 16600` Mainnet / `1` Testnet-Regtest itibarıyla `GetAdamMinerPoolSnapshot` pasif/PoSe-yasaklı MN sahip anahtarlarını `allRegisteredMnOwnerKeys` üzerinden madenci havuzundan dışlar); MN'ler hiçbir zaman `vAdamMiners` madenci komitesinde (`0/10` koltuk) veya yedek madencilerde yer almaz. MN'ler yalnızca üç görevi yürütür: dinamik `5 -> 9 -> 11 -> 15` (`floor(2N/3)+1`: `4/5`, `7/9`, `8/11`, `11/15`) BFT BLS12-381 LLMQ imzalama (`202+` Mainnet / `201+` Testnet-Regtest bloklarında `"KTLQ"` makbuzuyla `%35` net havuz [`M < 25` iken `35% * max(1, M) / 25`] yalnız imzacılara, `rewarddb`; `16600+`'da epok içi devirde sağ kalan `< 5` ise geçerli MN'lerden `fallbackMns` takviyesi), Pasif MN (`%10` net havuz, `rewarddb`) ve **PoBLS Koordinatörlüğü** (`Primary`, `ADAM_VRF_KEY_MATURITY = 100` blok olgunlaşmış Aktif MN'ler arasından `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` ile tekdüze seçilir; olgunlaşmış MN yoksa tüm Aktif MN'ler, yalnızca `0` MN varsa soğuk başlangıçta `minerPool` kullanılır; `>= 2` MN varken `45s` sonunda `GetAdamFallbackCoordinatorCandidates` yalnızca Aktif MN'ler üzerinden XOR sıralı devir yürütür; PoS Koordinatör payı `%3`, `rewarddb`; `800 ms` `ThreadPoSCoordAuction`).
2. **Coin-Lock Madencileri (`250 KRISTA` CLTV, `100+` onaylı girdi `ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100`, blok başı maks. `1` tx `ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1`, tx başı `1` çıktı):** `10` koltuklu ADAM madenci komitesinde (`ADAM_MODELD_MINERS_COUNT = 10`) **`5` ayrılmış koltuğa** (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`, net havuzun kalıcı **`%17,5`**'i = `5 x %3,50` = Dönem 0'da çözülen koltuk başı `0.55335000 KRISTA`, `rewarddb`; `AutoRegisterMiner` çakışmayı önlemek için `IsCoinLockStaggerTurn` kullanır ve `CWallet::SweepExpiredCoinLockRegistrations` süresi dolmuş onaysız öz-gönderim `TX_ADAM_COINLOCK` işlemlerini otomatik terk eder) sahiptir.
3. **Free Entry Madencileri (`0 KRISTA`, `IsZeroCoinPoWTransaction`, `BASE_NETWORK` Blok `1`'den itibaren kalıcı açık):** Uyarlanabilir `HashX11KVS` PoW (`15–19` sıfır bit Mainnet / `12–16` Testnet / `8–12` Regtest, `<15/35/70/110` ölçekli), `20` blok tazelik (`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3 = 20`), `240` blok kira (`ADAM_ZEROCOIN_POW_REG_PERIOD_V2 = 240`; Model D sonrası Testnet/Regtest'te `50`) ve 150 aktif anahtar tavanı (`MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150`) ile **`5` kalıcı izinsiz koltuğa** (`ADAM_MODELD_FREE_TRACK_QUOTA = 5`, net havuzun kalıcı **`%17,5`**'si = `5 x %3,50` = Dönem 0'da çözülen koltuk başı `0.55335000 KRISTA`, `rewarddb`) sahiptir.

`ElectDualTrackValidators` (`src/adam/adam_election.cpp`), eksik koltukları `10` koltuğa kadar **çift yönlü taşma** (`Coin-Lock <-> Free Entry`) ile doldurur. Komite imza eşiği Mainnet ve Regtest'te `nAdamThresholdModelD = 5` (Testnet'te `3`) olup `120s` sonrasında her `60s`'de `1` gevşeyerek `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3` tabanına—ve `nAdamEmergencyLivenessHeight = 12165` Mainnet (`1` Testnet/Regtest) itibarıyla `EMERGENCY_LIVENESS_TIMEOUT_SECS = 300` sonrasında `0`'a (`300s -> 2`, `360s -> 1`, `420s+ -> 0`)—iner; `< 5` MN başlangıç durumunda ise `ElectQuorumMembers` (`src/llmq.cpp`) yedek LLMQ Coin-Lock koltuklarını `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` ile sınırlar. *(Tarihsel not: Bu `3`-katmanlı mimari ve `ADAM_MN_COORD_V6`, `v2.1.2.0` dönemindeki `10 KRISTA PoW-Lock` katmanlı `15`-koltuklu komitenin ve `4200 : 250 : 10` ağırlıklarıyla `%55.00` taban uygulayan `ADAM_FAIR_COORD_V5` kuralının yerini almıştır.)*

**Teorem 5 (KTIP-0016 Kesin Rol Ayrımı, `%100` MN Koordinatör Münhasırlığı ve Sybil Parçalama Baskınlığı Direnci).** *Aktif DIP3 Masternode sayısının $n_{\text{MN}}$ (`4,200 KRISTA`), olgunlaşmış (`100+` blok) MN sayısının $m_{\text{MN}} \le n_{\text{MN}}$, Coin-Lock sayısının $n_{\text{CL}}$ (`250 KRISTA`) ve Free Entry sayısının $n_{\text{Free}}$ (`0 KRISTA`) olduğu herhangi bir KTIP-0016 blok seçiminde:*
1. *($\%100$ Koordinatör Münhasırlığı ve Çift Daldırmanın Sıfırlanması)* $n_{\text{MN}} \ge 1$ olduğu her blokta `SelectAdamNodes`, Birincil Koordinatör olasılığını özdeş biçimde $\Pr[\text{Koord} \in \text{MN}] = 1.00$ (`%100`; $m_{\text{MN}} > 0$ ise her olgun MN'ye $1/m_{\text{MN}}$ tekdüze olasılıkla) ve $n_{\text{MN}} \ge 2$ için `45s` PoBLS yedek havuzunu da yalnızca Aktif MN'lere tahsis eder; aynı anda $\Pr[\text{MN} \in \text{vAdamMiners}] = 0$ sağlayarak MN'lerin `%35` ADAM madenci havuzundan pay almasını kesin olarak önler.
2. *(Sybil Sermaye Parçalama ve Oran-Sınırlama Baskınlığı Direnci)* `4,200 KRISTA` sermayeyi daha düşük katmanlara bölmek (`16` Coin-Lock için `4,000 KRISTA`, `10 KRISTA PoW-Lock` ise `bad-txns-powlock-deprecated` ile geçersizdir): (a) $n_{\text{MN}} \ge 1$ iken kesin olarak `0` Koordinatör VRF şansı ve $n_{\text{MN}} \ge 5$ iken `0` LLMQ/Pasif MN payı alır (`< 5` MN başlangıcında dahi en fazla `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` yedek kurul koltuğu ile sınırlıdır), (b) ADAM komitesinde toplamda en fazla `10` koltuklu (`%17,5` sabit `5`-koltuk kotası + taşma ile en çok `%35` kalıcı tavan) sabit bir havuzu paylaşır ve (c) `ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100`, `ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1` ve tx başı `1` çıktı kurallarıyla hızlı zincir-içi Sybil üretimine kapatılır; `5` Free Entry koltuğu (`%17,5`) ise `HashX11KVS` `15–19` bit uyarlanabilir PoW, `20` blok tazelik ve 150 tavanıyla korunur.

*İspat Taslağı.* `SelectAdamNodes` (`src/adam/adam_election.cpp`) önce `masternodeKeys`'i `minerPool`'dan çıkararak $v_{\text{AdamMiners}} \cap \text{MN} = \emptyset$ özdeşliğini garantiler (`GetAdamMinerPoolSnapshot` ise `16600+` yüksekliğinde `allRegisteredMnOwnerKeys` kümesini dışlar) ve `!masternodeKeys.empty()` iken yalnızca `drawMns = !maturedMns.empty() ? maturedMns : allMns` üzerinden `ADAM_MN_COORD_V6` modulo çekilişi yaparak $n_{\text{CL}}, n_{\text{Free}}$ ne olursa olsun $\Pr[\text{Koord} \in \text{MN}] = 1$ ve $\Pr[\text{Koord} \in \text{CL} \cup \text{Free}] = 0$ verir; `GetAdamFallbackCoordinatorCandidates` (`src/adam/adam_election.cpp`) ise `mnKeys.size() >= 2` iken yalnız MN adaylarını döndürerek `45s` devrinde dahi `0` sızıntı sağlar (**1**). Parçalanmış Coin-Lock girdileri `minerPool` içinde kaldığından $n_{\text{MN}} \ge 5$ olduğunda `45/35/20` bölüşümündeki `%45` MN havuzundan (`%10` Pasif + `%35` LLMQ) ve `%20` PoW / `%3` PoS Koordinatör akışından tamamen dışlanır (`0` pay); yalnızca sabit `P_part` (`5` CL koltuğu + en çok `5` taşma koltuğu $\le 10$ koltuk) içinde rekabet edebilir ve blok başı `1` tx / `1` çıktı ile `100` onaylı girdi sınırı Sybil çoğaltma hızını doğrusal sınırlar, `10 KRISTA` ara katmanı ise protokol düzeyinde yasaktır (**2**). $\blacksquare$

### 4.3 `PoL (1x–3x)` Kilit Kanıtı Stake Etme ve Simetrik Ücret Yönlendirmesi

`UPGRADE_MODELD` (Mainnet/Testnet/Regtest `200`; tarihsel `PoB 6x` yakım stake'i ve `PoM 1.25x` çarpanları `PROTOCOL_VERSION = 71001` sürümünde budanmıştır) altında KristaTech konsensüs stake mekanizmasını yalnızca likit **Proof-of-Stake (`PoS`)** ve zaman kilitli **Proof-of-Lock (`PoL`)** eksenine sadeleştirir. `CalculateMPAWeight` (`src/kernel.cpp`) içinde $L > 0$ kalan blok yüksekliği CLTV/CSV kilidine sahip $A$ değerli bir UTXO şu tam sayı çekirdek ağırlığını kazanır:
$$W_{\text{PoL}}(A, L) = A + \left\lfloor \frac{\text{\_\_int128}(A) \cdot \Gamma \cdot \min(L, L_{\max})}{L_{\max}} \right\rfloor, \qquad \Gamma = 2, \; L_{\max} = 50{,}000\text{ blok}$$
Bu formül $L = 0$ için `1.00x`'ten $L \ge 50{,}000$ blok (`30s` blokta $\approx 17.36$ gün) için **`3.00x`** tavanına kadar sınırlı doğrusal çarpan sağlar. `IsValidPoLSelfRenewal` (`src/kernel.cpp`), `vout[1]` çıktısı `prevout.scriptPubKey` ile özdeş kaldığı ve `vout[1].nValue >= prevout.nValue` sağlandığı sürece kanonik CLTV kilitlerinde (`0 < lockTime < 500,000,000`) canlı bileşik PoS coinstake yenilemesine izin verir; `nStakeMinDepthV2 = 600` blok (Mainnet `#602+`'dan itibaren canlı PoS; Testnet'te `30`, Regtest'te `2`) ise hızlı stake öğütme (*grinding*) döngülerini önler (`STAKE_SCAN_BATCH_SIZE = 256` En İyi Çekirdek seçimiyle). Üstelik **PoS işlem ücretlerinin `nFees` `%100`'ü doğrudan Stake Edene** ödenir (ücret yakımı yoktur), böylece PoS blok paketleme mempool ücret talebiyle hizalanır.

**Tablo 3.** *KTIP-0016 Model D Dört Sınıflı Katılımcı İktisadi, Rol Ayrımı ve Ödül Hizalama Matrisi (`10 KRISTA PoW-Lock` kaldırılmış, `v2.6.0.0` ile güncellenmiştir).*

| Katılımcı Sınıfı | Asgari Sermaye Kilidi | Komite Kotası / Yeter Çoğunluk Erişimi | Ödül Hakkı (`%93` Net $R$ Üzerinden) | Yönetişim / Konsensüs Yükümlülüğü |
| :--- | :---: | :--- | :--- | :--- |
| **Aktif DIP3 Masternode** | `4,200 KRISTA` (teminat çıktısı) | ADAM komitesinden dışlı (`0/10` koltuk); `<= N` LLMQ (`5 -> 9 -> 11 -> 15`); `>= 1` MN'de `%100` Koord VRF (`ADAM_MN_COORD_V6`) | **`%10` Pasif MN + `%35` (`M < 25` iken `35% * max(1, M) / 25`) `"KTLQ"` İmzacı LLMQ** + Koord (`%20` PoW / `%3` PoS); `rewarddb`'de birikir | `protx` + `blsPoP`, `2/3` BFT LLMQ (`4/5`..`11/15`), PoSe (`-5` `"KTLQ"`/Koord, `+5` yalnız kaçırılan birincil Koord, `0` LLMQ imzalamama, `120` blok bekleme) |
| **PoS / PoL Stake Eden** | Herhangi bir `600`-onaylı likit veya CLTV UTXO (`#602+` MN; `30` TN) | PoS slot blok üretimi (`nTimeSlotLength = 15s`, En İyi Çekirdek) | **Net $R$'nin `%17`'si + PoS `nFees`'in `%100`'ü anında** (`1x` PoS; `1x..3x` doğrusal `PoL` kilidi) [`%3` Koord `rewarddb`] | Çekirdek stake kanıtı + `vchBlockSig` + `vAdamCoordinatorSig` (`%3` Koordinatöre, `800 ms` ihale) |
| **Coin-Lock Madencisi (`250 KRISTA`)** | `250 KRISTA` CLTV (`100+` onaylı girdi, maks `1` tx/blok, `1` çıktı/tx) | **`5/10` ADAM koltuğu** (`+` Free taşmasıyla maks `10`; `< 5` MN'de `LLMQ_FALLBACK_COIN_LOCK_CAP = 2`) | **Net $R$'nin `%17,5`'i (`5 x %3,50`) — çözülen koltuk başı `%3,50` (`0.55335000 KRISTA` P0)** `rewarddb` (`0`-MN soğukta Koord) | Etkin kayıt penceresi (`2,880` Mainnet / `100` Testnet blok) + zorunlu `blsPoP` |
| **Free Entry Madencisi (`0 KRISTA`)** | `0 KRISTA` (`IsZeroCoinPoWTransaction`, Blok `1+` kalıcı açık) | **`5/10` kalıcı izinsiz ADAM koltuğu** (`+` CL taşmasıyla maks `10`) | **Net $R$'nin `%17,5`'si (`5 x %3,50`) — çözülen koltuk başı `%3,50` (`0.55335000 KRISTA` P0)** `rewarddb` | Uyarlanabilir `HashX11KVS` (`15–19` bit MN / `12–16` TN / `8–12` RT), `20` blok tazelik, `240` blok kira, 150 tavan + `blsPoP` |

---

## 5. Geliştirici Hazinesi Yönetişimi (`SEC-09`), Teminat Dengesi ve Güvenlik Bütçesi

### 5.1 Çift Saklamalı Çoklu Girdi Hazine Yetkilendirmesi (`SEC-09`)

`nTreasuryGovernanceStartHeight` yüksekliğinden itibaren (Ana ağ ve Testnet'te `200`, Regtest'te `100`), `%7.0` temel Geliştirici Hazinesi durumsuz `240` blokluk dönemlerle (`20` Testnet / `10` Regtest) doğrudan `Params().DeveloperFundAddress()` adresine (Ana ağda `KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP`; değişmeyen `strTreasuryPubKey` altında) ödenirken, sahipsiz Model D paylarının `%50`'lik Hazine bölümü KTIP-0015 `rewarddb` içinde aynı adrese alacak yazılarak eşik/hareketsizlik koşuluyla zincir üzerinde birikir. Ne ele geçirilmiş bir vakıf anahtarının ne de izinsiz bir doğrulayıcı kliğinin ekosistem rezervlerini tek taraflı çekememesini sağlamak için `VerifyDeveloperFundInput` (`src/validation_treasury.cpp`, `CheckInputs` ve `ConnectBlock` tarafından çağrılır) çift kriptografik saklama dayatır:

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
- **Önyükleme Yeter Çoğunluk Kapasitesi:** Blok `200` itibarıyla `3,383 KRISTA` brüt (`3,146.19` net) basılır; Blok `5,000`'e (~42 saat) ulaşıldığında birikimli ihraç **`84,983 KRISTA`** (`79,034.19 KRISTA` net) olur ve bu da teorik olarak **`18.82` Masternode**'u (temel `5`-üyeli LLMQ yeter çoğunluğunun `~3.76x` katı olup ilk gün içinde tam `15`-üyeli LLMQ kapasitesini aşar ve `25`-MN `N = 9` eşiğine yaklaşır) destekler.
- **Dinamik Yeter Çoğunluk Ölçeklenmesi:** Aktif MN sayısı `<25` (`N = 5`), `25–49` (`N = 9`, `105k–205.8k KRISTA` kilitli), `50–99` (`N = 11`, `210k–415.8k KRISTA` kilitli) ve `>= 100` (`N = 15`, `>= 420k KRISTA` kilitli) eşiklerini geçtikçe teminat kilitlemesi büyüme dönemlerinde borsa dolaşımını organik olarak daraltır.
- **Yumuşak Ücret Piyasası Geçişi:** Bitcoin'in keskin 4 yıllık yarılanmalarının [1] aksine KristaTech'in `-%2.15` üç aylık sönümlenmesi `45+` aktif yıl boyunca öngörülebilir `~%8.33` yıllıklandırılmış daralma sağlar (`~29`. yılda `%90`, `~41`. yılda `%95` tavan ve `1009`. döneme dek pozitif satoshi emisyonu); ayrıca `5,051,162.85 KRISTA` tamponu ve simetrik `%100` PoS ücret yönlendirmesi (`nFees` doğrudan Stake Edene) ile desteklenir.

**Tablo 4.** *Karşılaştırmalı Parasal Mimari: Bitcoin, Dash, KristaTech Eski Taslağı ve KristaTech Seçenek A Model D (`v2.6.0.0`).*

| İktisadi Parametre | Bitcoin (BTC) | Dash (DASH) | KristaTech Eski Tasarım Taslağı | KristaTech Seçenek A Model D (`v2.6.0.0`) |
| :--- | :--- | :--- | :--- | :--- |
| **Üst Sınır (Hard Cap)** | `21,000,000 BTC` | `~18,900,000 DASH` | `100,000,000 KRISTA` | **`210,000,000 KRISTA`** (`204.95M` asimptot, `5.05M` tampon) |
| **Ön Kazım (Premine)** | `0 BTC` | `0 DASH` (hızlı başlangıç tartışması) | Eski `5M` taslağı | **`0 KRISTA`** (Genesis ve Blok 1 = `0 KRISTA`) |
| **Sönümlenme Mekanizması** | `4` yılda bir `-%50` basamak | Yıllık `-%7.14` azalma | Dönem başı `-%5` azalma | **Üç ayda bir `-%2.15`** (`259,200` blok, `128`-bit `L-1` saf) |
| **Hazine, Defter ve Yakım** | Yok | `%10` Süperblok (`%5` etkin pay) | Sabit/yok | **`%7` Hazine (`240` blok dönem, `SEC-09`) + `rewarddb` (`4.20 KRISTA`) + Sıfır-UTXO `OP_RETURN <"KTBRN">` Yakım** |
| **Teminat Katmanları** | Yok | `1,000 DASH` | `250 KRISTA` | **`4,200` MN / `250` Coin-Lock / `0` Ücretsiz** *(`10` PoW-Lock kaldırıldı)* |
| **Blok Bölüşüm Dengesi** | `%100` PoW Madenci | `%47.5` MN / `%47.5` Madenci | `%95` MN / `%5` Madenci (çarpık) | **`45/35/20`: `%10` MN + `%35` LLMQ (`M<25` rampa) + `%35` ADAM (`10` koltuk) + `%20` Üretici (`17/3` PoS)** |

---

## 6. Aktif Emanetsiz Paylaşımlı Masternode'lar (`KTIP-0013` Rev 3), Ödünleşimler ve Sonuç

### 6.1 `KTIP-0013` Rev 3 Emanetsiz Paylaşımlı Masternode'lar (`v2.6.0.0` / `BASE_NETWORK` ve P2P Pazar Yeri)

KristaTech halihazırda düşük sermayeli katılım kanallarını doğal olarak sunmakla birlikte (`PoS`/`PoL`, `250 KRISTA` Coin-Lock ve `0 KRISTA` Ücretsiz Giriş; `10 KRISTA PoW-Lock` `v2.3.1.0`'da kaldırılmıştır), **KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, `BASE_NETWORK`)** sürümü Blok `1` itibarıyla **Emanetsiz Paylaşımlı Masternode'ları (`KTIP-0013` Rev 3)** sıfır ek enflasyonla etkinleştirir ve P2P ilan/katılım/iptal pazar yerini (`shmnoffer`, `shmnjoin`, `shmnocancel`; `<datadir>/sharedmn_offers.dat` kalıcılığıyla) sunar. `CProRegTx` v3 ve `CProUpRegTx` v3, atomik BIP-371 PSBT ile ortak fonlanan `4,200 KRISTA` tutarındaki bir Taproot (`kt1p...`, `OP_1 <32B Q>`) teminat çıktısının sahip ödüllerini `128`-bit deterministik tam sayı aritmetiğiyle `1..5` standart ortak sahip `vPayees` (`MAX_SHARED_MN_PAYEES = 5`, `MIN_SHARED_MN_SHARE_BPS = 2,000` = `%20` / `840 KRISTA` asgari pay, kesin toplam `10,000` bps) arasında paylaştırmasına (`<= 4` satoshilik artıklar `vPayees[0]` içine katlanarak) olanak tanır. KTIP-0016'nın MN'leri ADAM komitesinden çıkarması sayesinde blok başına MN ödül yüzeyi `1` Pasif MN (`%10`) + `5..15` LLMQ imzacısı (`%35`, artı PoS'ta `1` Koordinatör `%3`) = en fazla `6..16` (PoS `7..17`) MN ödülüne (`30..80`, PoS `35..85` ham ortak çıktısı) iner ve **KTIP-0015 `rewarddb`** (`BASE_NETWORK`) tüm ortak alacaklarını `scriptPubKey` bazında biriktirip blok başına en fazla `16` temiz ödemeyle dağıtarak `chainstate` şişmesini önler. Kriptografik olarak `KTIP-0013` Rev 3; **BIP-119 `OP_CHECKTEMPLATEVERIFY` (`0xb3`)**, **BIP-327 `MuSig2`** (`libsecp256k1` `v0.7.1`), **BIP-371/373 PSBT**, `0xfffffffd` anlık ortak çıkış (`OP_CHECKSEQUENCEVERIFY` ile uyumlu tek taraflı `CSV` anapara kurtarma, `43,200` blok Mainnet varsayılanı) ve harcanamaz `OP_FALSE` `KTPROTX` admin yaprağıyla çoğunluk (`M-of-N`) operatör devrini (`vPayees` değişmez) bir arada sunar.

### 6.2 Mühendislik Ödünleşimleri ve Sonuç

Üç açık tasarım ödünleşimi dürüst akademik belgelemeyi hak etmektedir:
1. **Dışsal Zaman Çizelgesi Esnekliği Yokluğu:** Sabit `-%2.15` üç aylık emisyon kısa vadeli talep şoklarına göre algoritmik olarak genişlemez veya daralmaz; bunun yerine fiyat keşfi, dinamik `4,200 KRISTA` teminat kilitlemeleri (tekli ve KTIP-0013 paylaşımlı) ve otomatik `%50` sahipsiz pay yakımı başlıca içsel arz emicileri sağlar.
2. **Tanık-İzole `"KTLQ"` İmzacı-Odaklı LLMQ Ödemesi ve KTIP-0015 `rewarddb` Ertelenmiş Yerleşimi:** Tarihsel tanık izolasyonu ve `"KTLQ"` `OP_RETURN` makbuzları (Mainnet'te `nPrevHeight > nAdamQuorumEnforcementHeight` ile Blok `202+`, Testnet/Regtest'te Blok `201+`; ilk olarak `v2.1.1.0`'da ayrı bayrak olarak sunulup `UPGRADE_MODELD` içine birleştirilmiştir), tanık dövülebilirliği bağışıklığını eksiksiz korurken **`%35 / N`** (`M < 25` iken `35% * max(1, M) / 25 / N`) imzacı-odaklı LLMQ tahakkukunu ve imzalamayanlar için `%50/%50` Yakım/Birikimli-Hazine kesintisini uygular; LLMQ imzalamama PoSe cezasını **`0` (`Seçenek 1A`)** olarak tutar (`+5` PoSe yalnızca zincir üstünde yerine geçilen kaçırılan birincil Koordinatörlere uygulanır). KTIP-0015 `rewarddb` ise blok başı mikro-UTXO anlıklığını 1-blok gecikmeli FIFO (`4.20000000 KRISTA` Dönem 0 eşiği, `2,880` blok hareketsizlik ödemesi, blok başı `<= 16` çıktı) ile takas ederek `%85–90` UTXO kümesi tasarrufu ve `0`-ücretli toplu ödeme sağlar.
3. **Değişmez `vPayees` ve Sabit `CSV` İade Ücreti Ödünleşimi (`KTIP-0013` Rev 3):** `OP_CHECKTEMPLATEVERIFY` iade çıktı tutarlarını deterministik biçimde kilitlediği için (`4,200 KRISTA - refundFeeSat`), tek taraflı kurtarma işlemi sabit fee karşılığında değişmez anapara güvencesi sunar; ortaklar olağan çıkışta istedikleri anda `N-of-N` `MuSig2` ana yolunu kullanabilir veya ağ tıkanıklığında kendi iade çıktılarından CPFP uygulayabilir.

**Sonuç.** Seçenek A Model D, KristaTech `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) için biçimsel olarak doğrulanmış, tam sayı-kesin bir parasal temel kurmaktadır: sıfır ön kazımlı adil başlangıç, $p^* = 1010$'da doğal sonlanan (`210M` altında `204.95M` asimptot) deterministik `128`-bit üç aylık sönümlenme, `L-1` yükseklik-saf yakım geri dönülemezliği, birleştirilmiş **3 epoklu** yükseltme makinesi (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`), katı **3 katmanlı rol ayrımı (`0 -> 250 -> 4,200 KRISTA`, KTIP-0013 `1..5` ortaklı MN'ler ve P2P pazar yeri `shmnoffer`/`shmnjoin`/`shmnocancel` dahil)** altında **`45/35/20`** dağılımı (`%10` Pasif MN, `%35` `"KTLQ"` imzacı-odaklı LLMQ + `M < 25` erken-MN rampası, `%35` `10`-koltuklu MN-dışı ADAM madencileri [`5` Coin-Lock + `5` Free Entry, eşik `5 -> 3 -> 0`], `%20` Üretici [PoS `%17` Staker + `%3` Koordinatör]; `10 KRISTA PoW-Lock` kaldırılmıştır), KTIP-0015 `rewarddb` (`4.20 KRISTA` eşik, başlangıç `'U'` undo otomatik geri sarma) ile tam `L-1` korunum özdeşliği, sıfır-UTXO `OP_RETURN <"KTBRN">` yakımı ve durumsuz `240` blokluk dönemlik temel hazine ödemesi, `ADAM_MN_COORD_V6` altında `%100` MN Koordinatör münhasırlığı, `nAdamEmergencyLivenessHeight = 12165` (`300s` acil canlılıkta `0`'a gevşeme), `nAdamQuorumResilienceHeight = 16600` (pasif/PoSe-yasaklı MN sahip dışlama + LLMQ devir yedeği), `IsCoinLockStaggerTurn` / `CWallet::SweepExpiredCoinLockRegistrations` cüzdan hijyeni, En İyi Çekirdek PoS (`STAKE_SCAN_BATCH_SIZE = 256`) ve `800 ms` `ThreadPoSCoordAuction` (`2.500 ms` ADAM slot önceliği), `1x–3x` `PoL` zaman kilidi uyumu ve `2/3` BFT `SEC-09` çoklu girdi hazine saklaması.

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
[14] KristaTech Core Contributors, *KTIP-0006 (Model D)*, *KTIP-0010 (Consensus Liveness & Incentives)*, *KTIP-0011 (Sentry & SEC-09 Treasury)*, *KTIP-0013 Rev 3 (Trustless Shared Masternodes)*, *KTIP-0014 (Deterministic Masternodes)*, *KTIP-0015 (Reward Ledger `rewarddb`)* ve *KTIP-0016 (Role Separation & 3-Epoch Simplification)*, 2026.  
[15] KristaTech Core Contributors, *Tokenomics Study (`doc/Tokenomics_Study_TR.md` / `doc/Tokenomics_Study.md`)*, *Hardcap Analysis (`doc/Hardcap_Analysis_TR.md` / `doc/Hardcap_Analysis.md`)* ile `src/{masternode,masternode-payments,chainparams,main,kernel,llmq,validation_adam,validation_treasury,miner_autoreg}.cpp`, `src/wallet/wallet.cpp`, `src/adam/adam_{election,registration,puzzle,cache,pos_coord}.cpp`, `src/evo/{deterministicmns,rewardledger,sharedmn,sharedmnoffer}.cpp` ve `src/consensus/{params.h,upgrades.cpp,tx_verify.cpp}` (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`), 2026.
