# KristaTech'te Çoklu Kanıt Konsensüs Mimarisi, Dönüşümlü Çift Madencilik ve Çok Aşamalı Canlılık Kurtarma

**Protokol Hedefi:** KristaTech Core `v2.1.0.0` (`PROTOCOL_VERSION = 71002`, `UPGRADE_SEGWIT = 1`, KTIP-0003, KTIP-0006, KTIP-0010)  
**Uygulama Modülleri:** `src/kernel.cpp`, `src/chain.cpp`, `src/pow.cpp`, `src/miner.cpp`, `src/adam.cpp`, `src/consensus/params.h`, `src/main.cpp`  
**Belge Sınıflandırması:** Biçimsel Hibrit Konsensüs ve Hata Toleranslı Canlılık Şartnamesi

---

**Özet**

Saf Hisse Kanıtı (PoS) konsensüs protokolleri sürekli özet gücü harcamasını ortadan kaldırırken klasik zafiyetlere yol açar: Hiçbir-Şey-Riskte-Değil (*Nothing-at-Stake*) çoklu çatal ikilemesi, stake değiştirici öğütme (*grinding*), pasif servet merkezileşmesi ve eşzamanlı doğrulayıcı kesintilerinde komite kilitlenmesi (*deadlock*). Öte yandan PoS bloklarını dış İş Kanıtı (PoW) eş-doğrulayıcılarına naif biçimde bağlamak da yeni hata kipleri üretir: yüksek zaman kilidi çarpanları altında `256`-bit hedef taşması, aynı üst blok üzerinde çift PoW+PoS öz-çatallanması (`R32-1`), ilk blok indirme (IBD) sırasında P2P durum ayrışması (`SEC-12` / `R34-2`) ve eşik doğrulayıcılar eşzamanlı çevrimdışı olduğunda geri dönüşümsüz zincir durması (`R31-1`). Bu çalışmada, KristaTech Core `v2.1.0.0` (`PROTOCOL_VERSION = 71002`, `UPGRADE_SEGWIT = 1`) bünyesinde uygulanan **Çoklu Kanıt Algoritması (MPA)**, **Dönüşümlü Çift PoW/PoS Madenciliği** ve **Dört Aşamalı Konsensüs Canlılık Kurtarma** mimarisi biçimselleştirilmektedir. İlk olarak MPA, çekirdek ağırlıklandırmasını yalnızca temel **Hisse Kanıtı (`PoS`, `1.0x`)** ile `UPGRADE_FAIRNESS` altındaki canlı kilit-korumalı **Kilit Kanıtı'na (`PoL`, $L \le 50{,}000$ blok boyunca doğrusal `3.0x`'e dek)** sadeleştirir (eski gönüllü `PoB 6.0x` ve `PoM 1.25x` çarpanları `71001`'de kaldırılmıştır); bunu dal-izoleli `v2StakeModifier`, yükseklik-2280 `256`-bit doygunluk kıstırması, `bad-cs-in-pow` yalıtımı, BIP-141 tanık taahhüdü (`vout[0].IsEmpty()` + `vout[1]` `0xaa21a9ed`) yanında `STAKEABLE_COINS` P2PKH/CLTV coinstake uyumluluğu ve hedefli `IsValidPoLSelfRenewal` CLTV öz-yenileme doğrulamasıyla güvenceler. İkinci olarak Çift Madencilik, `1,500ms` slot açılış penceresiyle (`ADAM_SLOT_PRIORITY_WINDOW_MS`) PoW ve PoS önceliğini dönüşümlü işletir, her PoS bloğunu birleşik `24`-bloklu DarkGravityWave v3 (`DGW3`) zorluk ayarı altında ADAM işbirlikçi PoW yeter çoğunluklarına ve BLS12-381 `2/3` BFT LLMQ imzalarına (`0x02`/`0x03`) bağlar ve `ActiveProposalGuard` ile yerel PoW+PoS öz-çatallanmalarını önler. Üçüncü olarak `%100` zincir içi deterministik `KTDIP3` durum geçişleri, $\Delta t \in \{[0, 45\text{s}), [45\text{s}, 60\text{s}), [60\text{s}, 120\text{s}), [120\text{s}, \infty)\}$ boyunca Koordinatör yedek devrini (`45s`), aynı-hat sıralı yedek değişimini (`60s`) ve zorunlu bir Masternode tabanına ($T_{\min} = 8 > 7$ MN dışı koltuk) sabitlenmiş zaman-gevşemeli yeter çoğunluk eşiklerini (`120s`) birleştiren dört aşamalı bir yükseltme merdiveni yürütür. Altı biçimsel teorem aracılığıyla taşma bağışıklığı, canlı `PoL` yenilemesinin saklama-korumalı erken çözümsüzlük sağlamlığı, Hiçbir-Şey-Riskte-Değil ve öz-çatallanma eliminasyonu, sıkı hat izolasyonuyla garantili kilitlenme kaçışı ve senkronizasyon-güvenli IBD determinizmi kanıtlanmaktadır.

---

## 1. Giriş ve Hibrit Konsensüs Gerekçesi

Merkezsiz defter protokolleri tarihsel olarak iki dikey eksen boyunca ayrışmıştır. Nakamoto İş Kanıtı [1] çatal seçimini taklit edilemez fiziksel termodinamik işe bağlar, ancak tek kazananlı PoW yarışları ödülleri endüstriyel havuzlarda yoğunlaştırır ve hızlı olasılıksal kesinliği geciktirir. Hisse Kanıtı türevleri (`PPCoin` [2], `Ouroboros` [3] ve `BlackCoin` v3 [4]) sürekli özet hesaplamasını deterministik imza ağırlıklı çekirdek piyangolarıyla ikame ederek kararlı durum enerji tüketimini azaltır, ancak konsensüsü birbirini besleyen dört tehlikeye maruz bırakır:

1. **Hiçbir-Şey-Riskte-Değil (*Nothing-at-Stake*) İkilemesi:** Rekabet hâlindeki dallar üzerinde çekirdek özetlerini denemek ihmal edilebilir maliyet taşıdığından, kriptografik kesinlik ve fiziksel PoW işi blok kabulünü bağlamadıkça rasyonel PoS doğrulayıcıları eşzamanlı çatal başlıkları imzalamakta neredeyse sıfır marjinal maliyetle karşılaşır.
2. **Stake Değiştirici Öğütme (*Grinding*) ve Pasiflik:** Öngörülebilir veya bozulabilir çekirdek entropisi kaynaklı saldırganların elverişli coin-yaş bölmelerini önceden hesaplamasına izin verirken, `1.0x` düz stake pasif likit anahtarları zaman kilitleyen katılımcılarla eşit ödüllendirir; öte yandan aşırı kilit çarpanları zorluk hesabında `256`-bit hedef sarma (*wraparound*) taşmalarına risk doğurur.
3. **Komite Kilitlenmesi (`R31-1`) ve Senkronizasyon Sapması (`SEC-12` / `R34-2`):** PoS üzerine seçilmiş bir BFT veya işbirlikçi PoW komitesi eklemek Hiçbir-Şey-Riskte-Değil sorununu [5] çözer, ancak kırılgan bir canlılık bağımlılığı yaratır: Model D'de seçilmiş `15` birincil doğrulayıcıdan $\ge 8$ tanesi eşzamanlı çevrimdışı kalırsa (`8`-koltuk eşiği), zincir donar—ve blok yüksekliği ilerlemediği için sabit blok-sayılı kayıt süreleri (`nRegPeriod`) çevrimdışı düğümleri asla temizleyemez. Eşzamanlı olarak P2P ile çoğaltılan komite listeleri İlk Blok İndirme (IBD) veya küçük bölünmeler sırasında ayrışabilir.
4. **Çift Motorlu Öz-Çatallanma (`R32-1`):** Aynı makinede hem PoW Koordinatör hem de PoS Stake Minter iş parçacıklarını çalıştıran doğrulayıcılar, aynı `parentHash` üzerinde milisaniyeler farkla hem PoW bloğu hem de PoS bloğu üreterek dürüst LLMQ kesinlik imzalarını ikiye bölebilir.

KristaTech Core `v2.1.0.0` (`PROTOCOL_VERSION = 71002`, `UPGRADE_SEGWIT = 1`, `KTIP-0003`, `KTIP-0006` ve `KTIP-0010` [14] bütünleşimi) bu zafiyetleri çekirdek değerlendirmesi (`src/kernel.cpp`, `src/chain.cpp`), blok zamanlama ve zorluk ayarı (`src/pow.cpp`, `src/miner.cpp`), konsensüs girdi denetimleri (`src/main.cpp`) ve deterministik zincir içi komite yükseltmesi (`src/adam.cpp`, `src/consensus/params.h`) boyunca tutarlı biçimde çözer. Özellikle `v2.0.0.1` (`71001`, `71002` ile sürdürülür), ana ağ olgunluğu öncesinde eski gönüllü **Yakım Kanıtı (`PoB 6.0x`, `burncache_v3`)** ve **Masternode Kanıtı (`PoM 1.25x`)** stake çarpanlarını kaldırarak tüm çekirdek ağırlıklarını şeffaf **PoS (`1.0x`)** ve **canlı öz-yenilemeli PoL (`1.0x..3.0x`)** (`STAKEABLE_COINS` kanonik P2PKH/CLTV UTXO'larını koruyup SegWit çıktıları hariç tutar) etrafında toplamış; Masternode iktisadını ise `Model D` yeter çoğunluk ve komite hatlarına ayırıp otomatik `%50` sahipsiz pay yakımlarıyla saf arz deflasyonunu korumuştur.

---

## 2. Çoklu Kanıt Stake Çekirdeği, `v2StakeModifier` ve Canlı `PoL` Öz-Yenilemesi

### 2.1 Dal-İzoleli `v2StakeModifier` ve Çekirdek Hedef Kıstırması

`Consensus::UPGRADE_POS` (Ana ağ/Testnet `200`, Regtest `251`) ve `Consensus::UPGRADE_POMBL` (Ana ağ/Testnet `200`, Regtest `300`) etkinleştiğinde PoS ve PoL blok adaylığı `CStakeKernel` (`src/kernel.cpp`) sınıfına dayanır. `UPGRADE_HARDENING_V3` (`Yükseklik 1`) altında KristaTech, manipüle edilebilir eski 64-bit stake değiştiricilerini `CBlockIndex::SetNewStakeModifier(prevoutId)` (`src/chain.cpp:202–222`) içinde hesaplanan deterministik 256-bitlik **`v2StakeModifier`** ile değiştirir:

$$M_H = \begin{cases}
\text{SHA256D}\!\left(\text{prevoutId}_0 \parallel \text{SHA256D}(\text{hash}_0 \parallel \text{modifierV1}_0)\right) & \text{eğer } H = 1 \text{ ise} \\
\text{SHA256D}\!\left(\text{prevoutId}_H \parallel M_{H-1}\right) & \text{eğer } H > 1 \text{ ise}
\end{cases}$$

Kritik olarak `SetNewStakeModifier`, ebeveyn `pprev` üzerinde `BLOCK_STAKE_MODIFIER` yoksa veya `v2StakeModifier` boşsa hesaplamayı erteler ve `CheckProofOfStake` ebeveyn değiştirici entropisi eksikse derhâl başarısız olur (`missing-v2-stake-modifier`); bu da sırasız başlık kabulünün dal entropisini zehirlemesini önler. Time Protocol V2 (`UPGRADE_TIME_PROTOCOL_V2`, Blok `200` Ana ağ/Testnet), blok zaman damgalarını ayrık `15`-saniyelik kafes slotlarına (`nTimeSlotLength = 15`, `nTime % 15 == 0` zorunluluğu ve ileri kayma sınırı `nTimeSlotLength - 1 = 14s`) nicemler ve her UTXO'yu `15s` slot başına tek bir çekirdek denemesiyle sınırlar.

Ebeveyn indeks `pindexPrev`, değeri $A$ olan coinstake `vin[0]` UTXO'su `prevout` (`UPGRADE_STAKE_MIN_DEPTH_V2` altında Ana ağda en az `nStakeMinDepthV2 = 600` blok, Testnet'te `30` onaylı) ve nicemlenmiş slot zamanı $t_B$ verildiğinde çekirdek doğrulaması Algoritma 1'i yürütür:

```
Algoritma 1: MPA Çekirdek Değerlendirmesi ve Canlı PoL Öz-Yenileme Denetimi
Girdi : Ebeveyn pindexPrev, coinstake vin[0] (outpoint, txFrom, tutar A),
        nBits, nicemlenmiş nTimeTx, harcayan tx, CoinsView pView
Çıktı : Boole kabul (çekirdek geçerliliği + betik/PoL yenileme sağlamlığı)

1.  ResolveCoinOnBranch(prevout, txout, nCoinHeight, pindexPrev, pView) ile dal-güvenli coin çöz
    (çatal-güvenli ve -txindex=0-güvenli ata çözümü)
2.  MPA Ağırlığını Hesapla W <- CalculateMPAWeight(prevout, A, nTimeTx, pindexPrev, pView):
      a. ExtractTimelock(txout.scriptPubKey, nLockTime, fIsBlockHeight, &fIsRelative):
         - En fazla 4 öncü <data> OP_DROP ön ek çiftine izin ver
         - <locktime> (OP_CHECKLOCKTIMEVERIFY | OP_CHECKSEQUENCEVERIFY) OP_DROP zorunlu kıl
         - pc == end() noktasında biten kanonik P2PKH veya P2PK (33B/65B) kuyruğu dayat
         - CLTV (< 500,000,000 blok yüksekliği) veya CSV blok yüksekliği (!(1<<31) && !(1<<22)) doğrula
      b. Geçerli blok yüksekliği kilidi bulunduysa:
           L <- fIsRelative ? max(0, nCoinHeight + nLockTime - nHeight) : max(0, nLockTime - nHeight)
           eğer L > 0 ise:
             W <- A + ((__int128(A) * 2 * min(L, 50000)) / 50000)   // PoL: doğrusal 1.0x..3.0x
           aksi hâlde W <- A                                          // Süresi dolan kilit 1.0x'e döner
      c. aksi hâlde W <- A                                            // Temel PoS: 1.0x
3.  Hesapla M_{H-1} <- (pindexPrev->nHeight > 0) ? pindexPrev->GetStakeModifierV2()
                                                 : SHA256D(hashPrev || modV1Prev)
4.  kernelHash <- SHA256D(M_{H-1} || nTimeBlockFrom || stakeUniqueness || nTimeTx)
5.  bnTarget.SetCompact(nBits); bnWeight <- uint256(W) / 100
6.  Eğer (pindexPrev->nHeight + 1 >= 2280) ve (bnWeight > 0) ve (bnTarget > ~UINT256_ZERO / bnWeight):
      bnTarget <- ~UINT256_ZERO                                      // Doygunluk kıstırması
    Aksi hâlde:
      bnTarget <- bnTarget * bnWeight
7.  Eğer kernelHash >= bnTarget ise iptal et("kernel hash check fails")
8.  IsValidPoLSelfRenewal(tx, nIn=0, txout, nHeight) denetle:
      - tx.IsCoinStake() && vin.size() == 1 && vout.size() >= 2 && vout[0].IsEmpty() zorunlu kıl
      - 0 < lockTime < 500,000,000 ile kanonik MatchPoLTimelockScript doğrula
      - vout[1].scriptPubKey == txout.scriptPubKey VE vout[1].nValue >= txout.nValue zorunlu kıl
    Doğruysa: YALNIZCA (SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY | SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS) maskele
    Tam ECDSA / P2SH / CSV / DERSIG / TAPROOT betik imzası ve BIP68 sıra kilitlerini doğrula.
```

### 2.2 Biçimsel Çekirdek Güvenliği ve Saklama Koruma Teoremleri

**Teorem 1 (`256`-Bit Hedef Doygunluk Bağışıklığı, Monotonluk ve Slot-Öğütme Direnci).** *Tüm $H \ge 2280$ blok yükseklikleri, her geçerli UTXO değeri $A > 0$, kalan blok yüksekliği kilidi $L \ge 0$ ve sıkışık hedef $\texttt{bnTarget} > 0$ için:*
1. *(`256`-Bit Doygunluk Güvenliği)* `CStakeKernel::CheckKernelHash`, modüler $2^{256}$ taşma sarmasını kesin biçimde önler ve blok kabul olasılığının $\Pr[\text{KernelHash} < \text{bnTarget}_{\text{weighted}}]$ hem $A$ hem $L$ değişkenlerinde monoton azalmayan olmasını güvenceler.
2. *(Öğütme Direnci)* $M_{H-1}$ ata `prevoutId` özetleri üzerinden özyinelemeli taahhüt verdiğinden, $t_{\text{from}}$ fonlama bloğuna sabitlendiğinden ve Time Protocol V2 $+14\text{s}$ kaymaya kadar her `15`-saniyelik slotta en fazla $1$ aday zaman damgasına izin verdiğinden, $A$ değerindeki bir UTXO'yu elinde tutan saldırgan ata blokları değiştirmeden sürekli zaman damgası öğütmesi veya dallar arası değiştirici sahteciliği yapamaz.

*İspat Taslağı.* Sav (1) için $\texttt{bnWeight} = \lfloor W_{\text{PoL}} / 100 \rfloor > 0$ iken kesin $\texttt{bnTarget} \cdot \texttt{bnWeight}$ çarpımı ancak $\texttt{bnTarget} > \lfloor (2^{256}-1) / \texttt{bnWeight} \rfloor = \texttt{~UINT256\_ZERO} / \texttt{bnWeight}$ olduğunda $2^{256} - 1$'i aşar. $H \ge 2280$ itibarıyla Algoritma 1'in 6. satırı bu koşulu açıkça sınar ve sessiz `uint256` modüler $0$'a sarılması yerine hedefi $\texttt{bnTarget} \leftarrow 2^{256}-1$ sınırına kıstırır. $\min(L, 50{,}000)$ değeri $L$'de $50{,}000$'e dek monoton arttığından $W_{\text{PoL}}(A, L)$ ve kıstırılmış hedef her iki değişkende kesin monotondur (**1**). Sav (2) için `vin[0]` (`stakeUniqueness`) değişimi yalnızca gelecek çocuklar için $M_H$'yi değiştirir; `nTimeBlockFrom` ise UTXO onay anında (`nStakeMinDepthV2 = 600` blok derinlikte) sabitlenip `15s` slot içinde ayarlanabilir bit bırakmaz (**2**). $\blacksquare$

**Teorem 2 (Canlı `PoL` Öz-Yenilemesinde Saklama Korunumu ve Erken Çözümsüzlük Sağlamlığı).** *`UPGRADE_FAIRNESS` (`Yükseklik 1`) ve `UPGRADE_HARDENING_V4` (`bad-cs-in-pow`) altında, süresi dolmamış $0 < \tau < 500{,}000{,}000$ yüksekliğine sahip kilitli bir `TX_CLTV_TIMELOCK` UTXO'su $\tau$ dolmadan canlı stake edebilir; ancak: (i) $\tau$ blok yüksekliğinden önce kilitli anaparanın veya coinstake stake eden getirisinin tek bir satoshisi dahi kilitten çıkamaz; (ii) coinstake stake-bölme saldırıları koşulsuz reddedilir; ve (iii) hiçbir olağan coinstake dışı işlem veya PoW bloğu CLTV muafiyetini istismar edemez.*

*İspat Taslağı.* Olağan işlemlerde `CheckTxInputs` ve `CheckInputs` (`src/main.cpp:1711, 1880, 1931`) `fAllowCoinStake = false` alır; `fAllowCoinStake` yalnızca doğrulanmış PoS bloklarındaki (`block.IsProofOfStake()`) `i == 1` işlemi için `true` olurken `CheckBlock` (`src/main.cpp:3831`) PoW bloğu içindeki her `IsCoinStake()` işlemini `bad-cs-in-pow` koduyla reddeder (**iii**). PoS bloğundaki `i == 1` konumunda `IsValidPoLSelfRenewal` (`src/kernel.cpp:587–601`), `SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY | SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS` bayraklarının kaldırılmasını sıkıca `tx.vin.size() == 1`, kanonik `<lockTime> OP_CLTV OP_DROP <P2PKH|P2PK>` eşleşmesi (`MatchPoLTimelockScript`), `vout[1].scriptPubKey == prevout.scriptPubKey` ve `vout[1].nValue >= prevout.nValue` koşullarına bağlar. Anaparayı birden fazla kilitsiz çıktıya bölme, değeri `prevout.nValue` altına indirme, hedef açık anahtar özetini değiştirme, `lockTime`'ı kısaltma veya ek girdi karıştırma girişimlerinin tümü `IsValidPoLSelfRenewal`'i `false` yapar; böylece `SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY` etkin kalır ve blok yüksekliği $\tau$'ya ulaşana kadar harcama reddedilir (**i, ii**). *(Not: `vout[2..k]` içindeki Model D ödemeleri coinstake'in yeni basılan ödülünden düşülür ve `IsBlockPayeeValid` tarafından özdeş doğrulanır.)* $\blacksquare$

**Tablo 1.** *MPA Stake Katmanları, Matematiksel Ağırlıklar, Konsensüs Bayrakları (`v2.1.0.0` / `PROTOCOL_VERSION = 71002`) ve `v2.0.0.1` (`71001`) Kaldırmaları (`src/kernel.cpp`, `src/main.cpp`).*

| Kanıt Mekanizması | Uygunluk ve Betik Gereksinimi | Ağırlık Denklemi / Tavan | `71002` Durumu ve Yaptırım | Güvenlik Güvencesi |
| :--- | :--- | :--- | :--- | :--- |
| **Kilit Kanıtı (`PoL`)** | Kanonik CLTV (`< 500M`) veya BIP-68 blok CSV (`<= 4` drop ön eki + `P2PKH`/`P2PK` kuyruk) | $A + \left\lfloor \frac{\text{\_\_int128}(A) \cdot 2 \cdot \min(L, 50{,}000)}{50{,}000} \right\rfloor$ (`1.0x..3.0x`) | **Etkin (`UPGRADE_POMBL`)**; `vin==1` ve `vout[1]` kilidi/`>=` değeri korursa canlı yenileme | Erken kilit çözme veya bölme sızıntısı olmaksızın sermaye kilidini ödüllendirir |
| **Hisse Kanıtı (`PoS`)** | Olgun kilitsiz UTXO'lar (`nStakeMinDepthV2 = 600` Ana ağ / `30` Testnet) | $W_{\text{PoS}} = A$ (`1.0x`) | **Etkin (`UPGRADE_POS`)**; `H >= 2280` için `256`-bit doygunluk kıstırması | Taşma sarması olmadan erişilebilir temel stake katılımı |
| **Otomatik Protokol Yakımı** | Konsensüs yakım çıktıları (`nUnclaimedPartSplit / 2` $\to$ `KTburn...`) | `0` kişisel stake ağırlığı | **Etkin (`Model D`)**; harcama `bad-txns-spend-burn-address` ile engelli | Yakım ağırlığı merkezileşmesi olmaksızın saf arz deflasyonu |
| **Gönüllü `PoB` (`6.0x`) ve `PoM` (`1.25x`)** | Eski `"KTPOB"` yakım kayıtları ve MN bakiye bonusu | Emekli edildi (`burncache_v3` silindi) | **`v2.0.0.1` (`71001`)'de Kaldırıldı**; MN'ler bunun yerine Model D havuzlarından kazanır | Çekirdek ağırlığını sadeleştirir ve pasif MN çarpıklığını giderir |

---

## 3. Dönüşümlü Çift PoW/PoS Madenciliği, DGW3 Zorluk Ayarı ve `ActiveProposalGuard`

### 3.1 Dönüşümlü Slot Önceliği, Çift Bağlı PoS Blokları ve Zorluk Rejimleri

`UPGRADE_POMBL` + `UPGRADE_MODELD` (`Blok 200+`) altında KristaTech blokları yerel dönüşümlü öncelik disipliniyle (`ADAM_SLOT_PRIORITY_WINDOW_MS = 1500` ms, `src/miner.cpp:426, 3223, 3336, 3669`) PoW ve PoS motorları arasında düzenli salınır:
- Bir **PoW** ebeveyninin ardından (`!pindexPrev->IsProofOfStake()`), her `15`-saniyelik Time Protocol V2 slotunun ilk `1,500ms` penceresinde **PoS** Stake Minter ilk hamle önceliği kullanırken PoW Koordinatör iş parçacığı bekler (`GetTimeMillis() - slotOpenedMs < 1500`).
- Bir **PoS** ebeveyninin ardından (`pindexPrev->IsProofOfStake()`), **PoW** Koordinatör iş parçacığı `1,500ms` öncelik alırken PoS bekler.
- Herhangi bir slotta `1,500ms` dolduğunda, öncelikli yol geçerli bir çekirdek veya çözüm yeter çoğunluğu üretemezse boş slot gecikmesini önlemek için **her iki hat serbestçe yarışır**.

Önemli bir nokta olarak, KristaTech PoS bloğu (`Sürüm >= 12`) tek başına bir PoS bloğu **değildir**: her PoS bloğu dört ayrı kriptografik kanıtı eşzamanlı bağlar: (1) geçerli `CheckProofOfStake` çekirdeği ve coinstake imzası (`vchBlockSig`), (2) seçilmiş ADAM komitesinden çözülmüş fiziksel kısmi PoW kanıtları (`|vAdamSolutions| >= T_eff`), (3) seçilmiş ADAM Koordinatörü imzası (`vAdamCoordinatorSig`) ve (4) dinamik `2/3` BFT LLMQ kesinlik imzası (`vQuorumSig`, `4/5`..`11/15`).

ADAM işbirlikçi kısmi PoW bulmacaları **hem** PoW hem PoS Sürüm `>= 11` bloklarını özdeş biçimde yönettiğinden, `GetNextWorkRequired` (`src/pow.cpp:49–132`) **tüm Sürüm `>= 11` bloklarını (`fIsAdam == true`)**—hem PoW hem PoS—son `24` bloğu ortalayan **DarkGravityWave v3 (`DGW3`)** algoritmasına yönlendirir (`PastBlocksMin = PastBlocksMax = 24`, hedef pencere `24 * 30s = 720s`, `[1/3x, 3x]` yani `[240s, 2160s]` aralığına kıstırılmış, `powLimit = ~UINT256_ZERO >> 20` tavanlı). Peercoin üstel hareketli ortalama zorluk ayarı (`nTargetTimespan = 1800s`, TimeV2 geçişinde `bnNew <<= 4`) yalnızca ADAM öncesi eski bloklar (`!fIsAdam`) için geçerlidir.

### 3.2 Aynı Ebeveynde Çift Öneri Karşılıklı Dışlaması (`ActiveProposalGuard`)

`KTIP-0010` (`R32-1`) öncesinde, aynı Koordinatör kimliği `(parentHash, coordKey)` için hem PoW koordinatör iş parçacığı hem de PoS stake minter iş parçacığı çalıştıran bir doğrulayıcı düğüm aynı `parentHash` üzerine milisaniyeler içinde iki geçerli rakip Sürüm `12` bloğu (`PoW` + `PoS`) üretip LLMQ imzalarını bölebilirdi. `ActiveProposalGuard` (`src/miner.cpp:323, 609–675`), tüm düğüm iş parçacıkları arasında RAII karşılıklı dışlama yoluyla bu öz-çatallanma tehlikesini ortadan kaldırır:

```
Algoritma 2: Karşılıklı Dışlamalı Öneri Koruması (ActiveProposalGuard)
Durum: Mutex cs_active_proposal; mapInFlightParentCoord (15s TTL),
       mapProducedParentCoord (PROPOSAL_SLOT_LEASE_SECS = 30s TTL)

1.  Acquire(parentHash, coordKey):
      cs_active_proposal kilitle; key <- (parentHash, coordKey); now <- GetTime()
      a. Eğer key mapProducedParentCoord içinde ve (now - ts < 30s) ise false döndür
         (kira süresi içinde bu ebeveyn ve anahtar için blok zaten yayınlandı)
      b. Eğer key mapInFlightParentCoord içinde ve (now - ts < 15s) ise false döndür
         (eş iş parçacığı aynı ebeveynde etkin olarak PoW veya PoS önerisi kuruyor)
      c. Süresi dolan kayıtları (60s ufku) temizle ve mapInFlightParentCoord[key] <- now kaydet
      d. fAcquired <- true ayarla; true döndür
2.  Blok yayını/tamamlanması anında -> MarkBroadcastAttempted():
      mapProducedParentCoord[key] <- now kaydet (Regtest dışı); mapInFlightParentCoord'dan sil
3.  Erken çıkışta / doğrulama iptalinde -> ~ActiveProposalGuard():
      Eğer fAcquired && !fSucceeded: mapInFlightParentCoord'dan key'i temizce sil (kilitli)
```

**Teorem 3 (Hiçbir-Şey-Riskte-Değil ve Düğüm-İçi Öz-Çatallanmanın Ortadan Kaldırılması).** *`UPGRADE_POMBL` ve `UPGRADE_MODELD` altında: (i) rakip PoS çatalları üretmek yeni fiziksel X11KVS-permütasyonlu ADAM PoW bulmacalarını (`>= T_eff`) çözmeyi ve LLMQ'nun eşdeğerlik karşıtı slot görünüm değişimini (`QUORUM_EQUIVOCATION_GUARD_SECS = 25s` ve `rejectedBlocks` kilitlemesi) dayattığı bir `2/3` BFT LLMQ yeter çoğunluk imzası (`4/5`..`11/15`) almayı gerektirir; ve (ii) eşzamanlı PoW ve PoS iş parçacıkları çalıştıran uyumlu hiçbir düğüm `30s` slot kirası içinde aynı `(parentHash, coordKey)` çiftini paylaşan iki çelişkili blok üretemez.*

*İspat Taslağı.* Sav (i) için bir stake eden yan bir çatalda geçerli bir `KernelHash < bnTarget` bulsa dahi, kabul edilebilir bir Sürüm `12` blok başlığı kurmak hâlâ o çatalın ebeveyn `Seed_H` değerine bağlı $\ge T_{\text{eff}}$ geçerli kısmi PoW çözümü (geri döndürülemez özetleme maliyeti) ve `AllowQuorumSignature` yapısının `12s` yeniden deneme olmadan aynı-slot aynı-koordinatör rakip özetlerini reddettiği ve önceki öneriler yeter çoğunluğa veya `mapBlockIndex`'e ulaştığında dalları kilitlediği (`rejectedBlocks`) etkin LLMQ yeter çoğunluğundan $\lfloor 2N/3 \rfloor + 1$ BLS imza payı toplamayı gerektirir (**i**). Sav (ii) için her PoW ve PoS aday üreticisi `cs_active_proposal` kilidi altında `ActiveProposalGuard::Acquire` çağırır; önce başarılı olan iş parçacığı `15s` uçuş-hâlinde kilidini alır ve `MarkBroadcastAttempted()` ile `30s` `mapProducedParentCoord` kirasına geçerek aynı `(parentHash, coordKey)` üzerindeki eşzamanlı yerel iş parçacığının edinimini temiz biçimde başarısız kılar (**ii**). $\blacksquare$

**Tablo 2.** *Çift Madencilik Zamanlaması, Zorluk Ayarlama Rejimleri ve Sürüm `12` Doğrulama Kuralları.*

| Bileşen | Parametre / Mekanizma | Kesin Sabit / Kural | Hata / Yaptırım Kodu |
| :--- | :--- | :--- | :--- |
| **Çift Öncelik Penceresi** | `ADAM_SLOT_PRIORITY_WINDOW_MS` | `1,500 ms` dönüşümlü (`15s` slotlarda `PoW` $\leftrightarrow$ `PoS`) | Zaman aşımından önce yerel bekler; `1.5s` sonra serbest yarış |
| **Zorluk Ayarı (V11+)** | DarkGravityWave v3 (`DGW3`) | `24` blok, `[1/3x, 3x]` kıstırmalı `720s` pencere, `powLimit` | **Hem** PoW hem PoS ADAM bloklarına tekdüze uygulanır |
| **Blok Sürümü** | `UPGRADE_POMBL` yaptırımı | `nVersion >= 12` (Ana ağ/Testnet `200`, Regtest `300`) | `bad-version` (`CheckBlock`) |
| **PoW Coinstake Yasağı** | `UPGRADE_HARDENING_V4` (`Yükseklik 1`) | `!block.IsProofOfStake()` iken `IsCoinStake()` kesin yasak | `bad-cs-in-pow` (`src/main.cpp:3831`) |
| **Öz-Çatallanma Koruması** | `ActiveProposalGuard` | `(parent, key)` başına `15s` işlem kilidi + `30s` yayın kirası | Düğüm üzerinde eşzamanlı PoW + PoS yayınını engeller |

---

## 4. Çok Aşamalı Konsensüs Canlılık Kurtarma

### 4.1 Dört Aşamalı Zaman Aşımı Yükseltmesi ($\Delta t = 45\text{s} \rightarrow 60\text{s} \rightarrow 120\text{s}$)

Naif `M`/`15` sabit komite tasarımlarındaki kritik bir zafiyet (`R31-1`), seçilmiş `15` birincil doğrulayıcıdan $\ge 8$ tanesinin eşzamanlı kaybolması durumunda (ağ bölünmesi, veri merkezi kesintisi veya koordineli griefing) ortaya çıkar: dinamik kurtarma olmadan komite `8` eşiğine ulaşamaz, zincir yüksekliği süresiz donar ve blok üretilmediği için `2,880`-blokluk kayıt süresi (`nRegPeriod`) asla dolmaz.

KristaTech bunu yalnızca ebeveyn-çocuk geçen süresine $\Delta t = \text{block.nTime} - \text{pindexPrev->GetBlockTime()}$ bağlı, tamamen deterministik ve durumsuz dört aşamalı bir canlılık durum makinesiyle çözer (`src/consensus/params.h`, `src/adam.cpp`, `KTIP-0010`):

1. **Aşama 0 — Olağan Birincil Pencere ($\Delta t < 45\text{s}$):** Seçilmiş birincil Koordinatör münhasır blok öneri hakkına sahiptir, `vAdamMiners` kesin olarak `vExpectedMiners` ile eşleşmelidir (`15` koltuklu Model D: `8 MN + 2 Coin-Lock + 3 Fonlu PoW-Lock + 2 Ücretsiz Giriş`) ve `vAdamSolutions` taban eşiği $T_0$'ı sağlamalıdır (`nActiveMasternodes >= 8` olduğunda Ana ağ/Regtest'te Model D + `V4` altında `8`, `< 8` iken erken önyüklemede `5`, Testnet'te `3`).
2. **Aşama 1 — Yedek Koordinatör Devri ($\Delta t \ge 45\text{s}$):** `ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45` noktasında Koordinatör münhasırlığı sırayla PoBLS bilet yedek slotlarından döner (`GetAdamFallbackCoordinatorForSlot`). Eşzamanlı olarak LLMQ düğümleri `QUORUM_EQUIVOCATION_GUARD_SECS = 25` ve `QUORUM_MIN_SLOT_SETTLE_SECS = 15` slot-hizalı görünüm değişimi (`ComputeQuorumProposalSlot`) uygular, kaçırılan Koordinatörlere (`M-4`) `+5` PoSe cezası işler ve reddedilen özetleri `rejectedBlocks` içinde izler.
3. **Aşama 2 — Sıralı Aynı-Hat Yedek Doğrulayıcı Değişimi ($\Delta t \ge 60\text{s}$):** `ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS = 60` anında başlayıp her `ADAM_COMMITTEE_FALLBACK_SLOT_SECS = 30s` aralığında genişleyerek, hat başına en fazla $n_{\text{slot}}(\Delta t)$ yanıt vermeyen birincil koltuk `vStandbyMiners` adaylarıyla değiştirilebilir (`ResolveAdamCommitteeForTime` / `ValidateAdamCommitteeForTime`):
   $$n_{\text{slot}}(\Delta t) = \left\lfloor \frac{\Delta t - 60}{30} \right\rfloor + 1, \qquad \text{trackStandbyIdx} < \text{nReplacedInTrack}[t] + n_{\text{slot}}(\Delta t)$$
   Değişimler **katı hat korumasına** (`MN -> MN`, `Coin-Lock -> Coin-Lock`, `Open PoW -> Open PoW`), hat içi kesin artan sıra indisine (`trackStandbyIdx > prevStandbyIdxInTrack[expectedTrack]`) ve geçerli boş olmayan çözüm taşıma zorunluluğuna uymak zorundadır. Dürüst birinciller `qblockprop` ikame karşıtı vetolar ($\Delta t \ge 60\text{s}$) ve `R35-1` `5s` birincil dışlama vetosu (`mapAdamSolutionFirstSeen >= 5s`) ile korunurken, yerinden edilen sessiz DIP3 MN'ler `M-4` altında `+5` PoSe alır.
4. **Aşama 3 — Zaman-Gevşemeli Yeter Çoğunluk Eşiği ($\Delta t \ge 120\text{s}$):** Ağ katılımı yedek değişimine karşın $T_0$ çözümünü toplayamayacak denli düşerse, `GetAdamEffectiveThreshold(H, \Delta t, nActiveMasternodes)` (`src/consensus/params.h:178–198`) $\Delta t = 120\text{s}$ itibarıyla her `60` saniyede (`ADAM_THRESHOLD_RELAXATION_SLOT_SECS = 60`) eşiği `1` azaltır:
   $$T_{\text{eff}}(H, \Delta t) = \max\left(\min(T_0, T_{\min}),\; T_0 - \left(\left\lfloor \frac{\Delta t - 120}{60} \right\rfloor + 1\right)\right)$$
   Burada taban $T_{\min}$: `UPGRADE_MODELD` etkin ve (`nActiveMasternodes >= 8` veya `H >= 50,000`) olduğunda **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8`**, Model D öncesi önyükleme sonrasında **`5`** (`> 4` MN dışı koltuk), yalnızca erken düşük-MN önyüklemesinde (`H < 50,000` ve `< 8` MN) **`3`** olarak belirlenir.

```
Algoritma 3: Konsensüs Komite İkamesi ve Eşik Değerlendirmesi (ValidateAdamCommitteeForTime)
Girdi : ebeveyn pindexPrev, yükseklik H, geçen süre Delta_t, block.vAdamMiners,
        block.vAdamSolutions, birincil vExpectedMiners, vStandbyMiners, CoinsView pView
Çıktı : Boole geçerli blok komite ve eşik denetimi

1.  Hesapla T_req <- GetAdamEffectiveThreshold(H, Delta_t, GetActiveMasternodePoolCount(H-1, pView))
2.  Eğer Delta_t < 60 ise:
      block.vAdamMiners == vExpectedMiners zorunlu kıl (ikame yasaktır)
3.  Aksi hâlde (Delta_t >= 60):
      n_slot <- floor((Delta_t - 60) / 30) + 1
      nReplacedInTrack[0..2] <- 0, prevStandbyIdxInTrack[0..2] <- -1 başlat
      Her koltuk i in 0 .. |vExpectedMiners| - 1 için:
        Eğer block.vAdamMiners[i] == vExpectedMiners[i] ise devam et (birincil korundu)
        t_exp <- GetCandidateTrack(vExpectedMiners[i], pView)      // 0:MN, 1:CL, 2:PoW
        t_act <- GetCandidateTrack(block.vAdamMiners[i], pView)
        Eğer t_act != t_exp ise false döndür                        // Hat izolasyonu ihlal edildi
        vStandbyMiners içinde standbyIdx bul & aynı-hat sırası trackStandbyIdx hesapla
        Eğer trackStandbyIdx <= prevStandbyIdxInTrack[t_exp] ise false döndür
        Eğer trackStandbyIdx >= nReplacedInTrack[t_exp] + n_slot ise false döndür
        Eğer block.vAdamSolutions[i].empty() ise false döndür       // Boş ikame yasak
        prevStandbyIdxInTrack[t_exp] <- trackStandbyIdx; nReplacedInTrack[t_exp]++
4.  Beklenen/yedek indislerine karşı vAdamSolutions içinde >= T_req geçerli çözüm doğrula.
```

**Teorem 4 (Garantili Kilitlenme Kaçışı ve Zorunlu Masternode Güvenlik Tabanı).** *Algoritma 3 altında:*
1. *(Garantili Kilitlenme Kurtarması)* *Hatlar genelinde en az $\max(T_{\min}, 1)$ ulaşılabilir doğrulayıcının aktif anahtar tuttuğu (`nActiveMasternodes >= 8` iken `>= 8`) varsayıldığında, hiçbir çevrimdışı veya bölünmüş birincil doğrulayıcı koalisyonu blok ilerleyişini yedek değişimi için sonlu $\Delta t \le 60 + 30(M - 1)$ (veya $T_{\min}$ tabanına gevşemede $\Delta t \le 120 + 60(T_0 - T_{\min})$) süresinin ötesinde durduramaz.*
2. *(Danışıklı-Dövüş Karşıtı Masternode Tabanı)* *Model D altında `nActiveMasternodes >= 8` (veya `H >= 50,000`) olduğunda `T_{\min} = 8` toplam MN dışı koltuk azamisini (`2` Coin-Lock + `5` Açık PoW = `7` koltuk) kesin biçimde aşar; dolayısıyla $\Delta t \to \infty$ kadar keyfi gecikme altında bile **kabul edilen her tekil Model D bloğu koşulsuz olarak teminatlı bir Aktif Masternode'dan (`4,200 KRISTA`) en az bir geçerli kısmi PoW imzası içerir**.*

*İspat Taslağı.* `vStandbyMiners`, her hat için deterministik olarak sıralanmış tüm uygun adayları içerdiğinden $\Delta t = 60\text{s}$ anından itibaren her `30s` slotu havuz tükenene dek bir ek aynı-hat yedeği açar; böylece `15` birincilin tamamı çökse dahi $M = 15$ koltuk sonlu sürede yenilenir. Tüm birincil ve yedek havuzların toplamında $T_0$'dan az çevrimiçi düğüm kalsa bile zaman gevşemesi $\Delta t = 120 + 60(T_0 - T_{\min})$ anında $T_{\text{eff}}$'i $T_{\min}$ değerine indirir (**1**). Sav (2) için `GetAdamTrackQuotas` Model D'deki MN dışı yuvaları katı olarak `2` Coin-Lock + `5` Açık PoW (`3` Fonlu + `2` Ücretsiz) = `7` koltukla sınırlar ve Algoritma 3 hat değiştirmeyi yasaklar (`t_act == t_exp`); dolayısıyla her geçerli blokta en az $T_{\text{eff}} - 7 \ge 8 - 7 = 1$ çözülmüş koltuk Hat `0` (`Aktif Masternode`) statüsünde olmak zorundadır (**2**). *(Model D öncesi simetrik değişmez: `T_{\min} = 5 > 1 CL + 3 PoW = 4` MN dışı koltuk.)* $\blacksquare$

**Teorem 5 (Hat İzolasyonu Değişmezliği ve Eşdeğerliksiz Slot Görünüm Değişimi).** *Birden fazla yedek rotasyonu boyunca aşırı $\Delta t \ge 60\text{s}$ gecikmeleri altında dahi Model D komite hat oranları (`8` MN : `2` Coin-Lock : `5` Açık PoW) her blokta kesin değişmez kalırken, LLMQ kesinliği bölünmüş beyin Koordinatör geçişini önler.*

*İspat Taslağı.* Algoritma 3 `vExpectedMiners[i]` yerine yalnızca `GetCandidateTrack(ikame) == GetCandidateTrack(birincil)` iken değişime izin verir; böylece tam veya kısmi yedeklenmiş her vektörde `0..14` koltuklarında `(8, 2, 5)` sayıları kesin korunur. Eşzamanlı olarak `AllowQuorumSignature`, `QUORUM_EQUIVOCATION_GUARD_SECS = 25s` ve `QUORUM_MIN_SLOT_SETTLE_SECS = 15s` altında `ComputeQuorumProposalSlot` hesaplayarak aynı Koordinatörün çift-slot eşdeğerlik girişimlerini reddeder ve eşik paylar veya `mapBlockIndex` üyeliği oluştuğunda (`rejectedBlocks`) imzacıları terk edilen dallardan kilitler. $\blacksquare$

**Tablo 3.** *Model D + `UPGRADE_HARDENING_V4` Altında Dört Aşamalı Canlılık Yükseltme Zaman Çizelgesi.*

| Aşama | Geçen Süre ($\Delta t$) | Etkin Protokol Kuralı | Eşik $T_{\text{eff}}$ (Ana Ağ Model D) | Suistimal Karşıtı / Adalet Güvencesi |
| :---: | :---: | :--- | :---: | :--- |
| **0** | `< 45s` | Birincil Koordinatör münhasır; birincil komite değişmez | `8`/`15` (`<8` MN iken `5`) | `R35-1 5s` birincil çözüm dışlama vetosu |
| **1** | `>= 45s` | PoBLS yedek Koordinatör rotasyonu (`45s` zaman aşımı) | `8`/`15` | `25s` eşdeğerlik koruması, `15s` min slot, kaçıran birincil Koord için `+5` PoSe |
| **2** | `>= 60s` | Sıralı aynı-hat yedek değişimi (`30s` başı `+1`/hat) | `8`/`15` | Katı aynı-hat ve artan sıra; `qblockprop` vetosu; sessiz MN'lere `+5` PoSe (`M-4`) |
| **3** | `>= 120s` | Tabana ($T_{\min}$) dek zaman-gevşemeli yeter çoğunluk (`60s` başı `-1`) | $\max(T_{\min}, 8 - \lfloor\frac{\Delta t-120}{60}\rfloor - 1)$ | Katı taban **`8 > 7`** MN dışı koltuk daima `>= 1` `4,200 KRISTA` MN zorunlu kılar |

---

## 5. Senkronizasyon-Bağımsız Determinizm (`SEC-12`, `C-2`, `R34-2`) ve Doğrulama

### 5.1 IBD, Çatallar ve `-txindex=0` Genelinde Senkronizasyon-Güvenli Komite Doğrulaması

Önceki P2P tasarımları, eşzamanlanan düğümler eksik `mnodeman` bellek tabloları tuttuğunda (`SEC-12`) veya başlık-öncelikli senkronizasyon sırasında uca bağlı MN havuz eşiklerini denetlediğinde (`R34-2`) sessiz konsensüs kayması yaşayabiliyordu: IBD sırasında tarihsel blok başlıklarını doğrularken canlı cüzdan/uç MN sayısını sınamak, dürüst eşlere yanlış `Misbehaving(100)` yasaklamaları verilmesine yol açabilirdi.

KristaTech `v2.1.0.0` (`PROTOCOL_VERSION = 71002`) senkronizasyon sapmasını dört deterministik güvenceyle kökten kaldırır:
1. **`%100` Zincir İçi `KTDIP3` `evodb` Durumu:** Eski P2P ping tabloları (`mnodeman`, `mnpingstate_v3`) lansman öncesinde `71001` içinde tamamen kaldırıldı. Her yeter çoğunluk (`ElectQuorumMembers`), komite (`SelectAdamNodes`) ve ödeme (`FillBlockPayee`) deterministik olarak kesinleşmiş blok düzeyi `evodb` anlık görüntülerinden (`deterministicMNManager->GetListForBlock(pindexPrev)`) ve UTXO görünümlerinden hesaplanır.
2. **Tohum-Öncesi Anlık Görüntü (`C-2`, `UPGRADE_HARDENING_V3`):** $H$ blok yüksekliğinde `BuildDeterministicQuorum`, `pindexPrev` DIP3 Masternode'larını `seedHeight - 1` noktasındaki değişmez anlık görüntüyle kesiştirerek Deterministik Kurul BLS Çoklu İmza komitesini kurar (`seedHeight = floor(H / quorumEpochInterval) * quorumEpochInterval - 1`, Ana ağ `1,400` / Testnet `1,000` / Regtest `800` sonrası her blokta döner); böylece son blok kurul öğütmesi engellenir.
3. **Başlık ve Bağlam Senkronizasyon Ayrımı (`R34-2`):** Yalnızca başlık ön denetimleri (`ContextualCheckBlockHeader`) `nActiveMasternodes = 0` geçirirken, tam blok doğrulaması (`CheckBlock` içindeki `CheckFormsOfWork`) bağlı dal `pView` üzerinde kesin tarihsel havuz sayısını `GetActiveMasternodePoolCount(H - 1, pView)` çözer.
4. **Çatal-Güvenli UTXO Araması (`ResolveCoinOnBranch`):** `PoL` ağırlık çıkarımı (`src/kernel.cpp:314`), `prevout` yüksekliklerini doğrudan `pindexPrev` + dal `pView` boyunca çözerek budanmış veya `-txindex=0` çalışan düğümlerde güvenle işler.

**Teorem 6 (Senkronizasyon-Bağımsız Reorg Determinizmi ve IBD Yasak Bağışıklığı).** *$H$ yüksekliğinde tarihsel veya rakip bir çatal dalını doğrulayan herhangi iki tam veya senkronize olan düğüm için: (i) her komite üyelik listesi, LLMQ yeter çoğunluk kümesi, MPA `PoL` ağırlık çarpanı $W_{\text{PoL}}$ ve gevşetilmiş eşik $T_{\text{eff}}(H, \Delta t)$ P2P bağlantı topolojisinden, `-txindex` yapılandırmasından veya yerel çalışma süresinden bağımsız olarak bit-birebir özdeş hesaplanır; ve (ii) durum dışı geçerli başlıkları doğrulayan hiçbir IBD düğümü `R34-2` altında yanlış `Misbehaving(100)` eş bağlantısı kesmesi tetiklemez.*

*İspat Taslağı.* `KTDIP3` listeleri (`evodb`), kayıt çıktıları (`GetAdamMinerPool(H - 1, pView)`), `v2StakeModifier` (`src/chain.cpp`) ve CLTV/CSV fonlama yükseklikleri (`ResolveCoinOnBranch`) münhasıran kesinleşmiş ata zincir durumuna ve bloğun ebeveyn görünümüne `pView` dayandığından (duvar saati P2P varış zamanına veya `-txindex` veritabanlarına sıfır bağımlılık), özdeş ata zincirleri tüm doğrulayıcılarda zorunlu olarak özdeş komite/yeter çoğunluk/ağırlık çıktıları doğurur (**i**). UTXO görünümlerinin bulunmadığı yalnızca-başlık doğrulama yollarında `ContextualCheckBlockHeader`, bağlı UTXO denetimlerini `CheckBlock`'a bırakmadan önce muhafazakâr `nActiveMasternodes = 0` sınırlarını uygulayarak başlık aşamasındaki eş yasaklarını önler (**ii**). $\blacksquare$

### 5.2 Otomatik Konsensüs Doğrulama Kapsamı

Tüm MPA ağırlık yolları, CLTV/CSV zaman kilitleri, canlı öz-yenileme sınırları, Sürüm 12 yaptırımı ve yakım-harcama engelleri Tablo 4'te özetlenen KristaTech'in ikili C++ birim ve Regtest Python işlevsel test takımlarında sürekli sınanmaktadır (`doc/MPA_Consensus.md` §6).

**Tablo 4.** *Otomatik Birim ve İşlevsel Konsensüs Test Eşlemesi (`src/test/mpa_tests.cpp`, `test/functional/consensus_pombl.py`).*

| Doğrulama Paketi | Kapsam / Yürütme Katmanı | Doğrulanan Konsensüs Davranışları | Önlenen Hedef Tehdit |
| :--- | :--- | :--- | :--- |
| **`mpa_tests` (C++ Birim)** | `src/test/mpa_tests.cpp` (`test_kristatech`) | Temel `PoS` (`1.0x`), CLTV & BIP-68 CSV `PoL` ağırlığı (`1.0x..3.0x`), kanonik betik ayrıştırma, canlı `IsValidPoLSelfRenewal` kısıtları, kompakt O(1) `0x02`/`0x03` BLS kurulları | Stake bölme, erken kilit çözme suistimali, yuvarlama ve taşma sapması, `vQuorumSig` şişmesi |
| **`consensus_pombl.py`** | `test/functional/consensus_pombl.py` (Regtest) | `UPGRADE_POMBL` (`300`) öncesi/sonrası, `< 12` sürümünde `bad-version` reddi, Sürüm `12` kabulü, yakım oluşturma ve `bad-txns-spend-burn-address` reddi | Eski sürüm düşürme ve harcanamaz yakım çıktısı UTXO tekrarı |

---

## 6. Tasarım Ödünleşimleri, Gelecek Araştırmalar ve Sonuç

**Tasarım Ödünleşimleri.** KristaTech `v2.1.0.0` içinde MPA ve çok aşamalı canlılık mekanizmasını üç şeffaf mühendislik ödünleşimi belirler:
1. **Sabit `15s` Çift Öncelik Penceresi ve Ağ RTT'si:** `1,500ms` dönüşümlü slot penceresi, (`71002` itibarıyla BIP-152 v2 `wtxid` kompakt bloklarıyla daha da hızlanan) kompakt blok yayılımının `< 1.5s` gecikmeye sahip olduğu varsayımıyla kronik PoW-PoS açlığını önler; şiddetli WAN bölünmelerinde (> 1.5s gecikme) her iki motor `1.5s` sonunda canlılıktan ödün vermeden açık slot rekabetine geri döner.
2. **`T_{\min} = 8` Tabanına Eşik Gevşemesi (`\Delta t \ge 120s`):** Çözüm eşiğini `15` koltuktan `8` tabanına indirmek MN dışı izolasyon sınırını `%100` korurken (`8 > 7` her koşulda `>= 1` `4,200 KRISTA` Masternode'u zorunlu kılar), toplu ISP kesintileri sırasında kesintisiz zincir canlılığını önceliklendirir ve Bizans çatal güvenliğini zorunlu `2/3` BFT LLMQ BLS kesinliği (`4/5`..`11/15`) ile sürdürür.
3. **Gönüllü `PoB` ve `PoM` Stake Çarpanlarının Kaldırılması:** `PoB 6.0x` ve `PoM 1.25x` çarpanlarını kaldırmak çekirdek kod karmaşıklığını azaltmış ve orantısız yakım balinası bileşik getirisini kapatmış; toplam yakım hızını isteğe bağlı stake yakımları yerine Model D sahipsiz `%50` otomatik yakımlarına dayandırmıştır.

**Sonuç.** KristaTech `v2.1.0.0`, saf **PoS (`1.0x`)** ve saklama-korumalı **canlı öz-yenilemeli PoL (`1.0x..3.0x`)** katmanlarını dönüşümlü Çift Madencilik, birleşik `DGW3` zorluk ayarı, `ActiveProposalGuard` yerel karşılıklı dışlama, `%100` zincir içi `KTDIP3` determinizmi, kompakt O(1) `0x02` BLS kurulları, BIP-141/144 SegWit tanık ayrımı ve sıkı sıralı `45s / 60s / 120s` dört aşamalı canlılık durum makinesiyle birleştirerek Hiçbir-Şey-Riskte-Değil ikilemesini, hedef-sarma istismarlarını, yerel öz-çatallanmayı, IBD yasak fırtınalarını ve ilişkili doğrulayıcı komite kilitlenmelerini eşzamanlı olarak etkisiz kılmakta—ve onaylanan her blokta teminatlı bir Masternode güvenlik tabanını koşulsuz korumaktadır.

---

## Kaynakça

[1] S. Nakamoto, "Bitcoin: A Peer-to-Peer Electronic Cash System," Whitepaper, 2008.  
[2] S. King and S. Nadal, "PPCoin: Peer-to-Peer Crypto-Currency with Proof-of-Stake," 2012.  
[3] A. Kiayias, A. Russell, B. David, and R. Oliynykov, "Ouroboros: A Provably Secure Proof-of-Stake Blockchain Protocol," *Proc. CRYPTO*, LNCS c. 10401, ss. 357–388, 2017.  
[4] P. Vasin, "BlackCoin's Proof-of-Stake Protocol v2/v3," BlackCoin Technical Note, 2014.  
[5] I. Bentov, C. Lee, A. Mizrahi, and M. Rosenfeld, "Proof of Activity: Extending Bitcoin's Proof of Work via Proof of Stake," *ACM SIGMETRICS Performance Evaluation Review*, c. 42, sayı 3, ss. 34–37, 2014.  
[6] V. Buterin and V. Griffith, "Casper the Friendly Finality Gadget," arXiv:1710.09437, 2017.  
[7] M. Castro and B. Liskov, "Practical Byzantine Fault Tolerance and Proactive Recovery," *ACM Transactions on Computer Systems*, c. 20, sayı 4, ss. 398–461, 2002.  
[8] P. Todd, "BIP-65: OP_CHECKLOCKTIMEVERIFY," *Bitcoin Improvement Proposals*, 2014.  
[9] BtcDrak, M. Friedenbach, and E. Lombrozo, "BIP-68 / BIP-112: Relative lock-time using consensus-enforced sequence numbers & CHECKSEQUENCEVERIFY," *Bitcoin Improvement Proposals*, 2015.  
[10] D. Boneh, B. Lynn, and H. Shacham, "Short Signatures from the Weil Pairing," *Journal of Cryptology*, c. 17, sayı 4, ss. 297–319, 2004.  
[11] E. Duffield, "Dark Gravity Wave (DGW v3) Difficulty Retargeting Algorithm," Dash Technical Documentation, 2014.  
[12] S. Bagaria, S. Kannan, D. Tse, G. Fanti, and P. Viswanath, "Deconstructing the Blockchain to Approach Physical Limits," *Proc. ACM CCS*, ss. 1310–1327, 2019.  
[13] KristaTech Core Contributors, *KTIP-0003: PoMPA Weight & Dual Mining*, *KTIP-0006: Model D Network Upgrade* ve *KTIP-0010: On-Chain Masternode Activity, Standby Handover & Time-Relaxed Quorums*, 2026.  
[14] KristaTech Core Contributors, *MPA Consensus Specification (`doc/MPA_Consensus.md`)* ve `src/{kernel,chain,pow,miner,adam,main}.cpp` (`v2.1.0.0`, `PROTOCOL_VERSION = 71002`), 2026.
