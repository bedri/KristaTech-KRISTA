# KristaTech'te Çoklu Kanıt Konsensüs Mimarisi, Dönüşümlü Çift Madencilik, Üç Katmanlı Rol Ayrımı ve Çok Aşamalı Canlılık Kurtarma

**Protokol Hedefi:** KristaTech Core `v2.4.0.0` (`PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`, `SHMN_OFFER_PROTO_VERSION = 71011`, `BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`; KTIP-0003, KTIP-0006, KTIP-0010, KTIP-0013, KTIP-0014, KTIP-0015, KTIP-0016)  
**Zincir Sürekliliği:** Genesis hash, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` kesinlikle değişmemiştir (sıfır zincir sıfırlama).  
**Uygulama Modülleri:** `src/kernel.cpp`, `src/chain.cpp`, `src/pow.cpp`, `src/miner.cpp`, `src/miner_proposal_guard.h`, `src/adam/adam_election.cpp`, `src/adam/adam_registration.cpp`, `src/validation_adam.cpp`, `src/llmq.cpp`, `src/evo/deterministicmns.cpp`, `src/evo/rewardledger.cpp`, `src/masternode-payments.cpp`, `src/consensus/{params.h,upgrades.cpp,adam_state_machine.h,tx_verify.cpp}`, `src/main.cpp`  
**Belge Sınıflandırması:** Biçimsel Hibrit Konsensüs, Üç Katmanlı Rol Ayrımı ve Hata Toleranslı Canlılık Şartnamesi

---

**Özet**

Saf Hisse Kanıtı (PoS) konsensüs protokolleri sürekli özet gücü harcamasını ortadan kaldırırken klasik zafiyetlere yol açar: Hiçbir-Şey-Riskte-Değil (*Nothing-at-Stake*) çoklu çatal ikilemesi, stake değiştirici öğütme (*grinding*), pasif servet merkezileşmesi ve eşzamanlı doğrulayıcı kesintilerinde komite kilitlenmesi (*deadlock*). Öte yandan PoS bloklarını dış İş Kanıtı (PoW) eş-doğrulayıcılarına naif biçimde bağlamak da yeni hata kipleri üretir: yüksek zaman kilidi çarpanları altında `256`-bit hedef taşması, aynı üst blok üzerinde çift PoW+PoS öz-çatallanması (`R32-1`), İlk Blok İndirme (IBD) sırasında P2P durum ayrışması (`SEC-12` / `R34-2`), madenci ve kesinlik katmanlarının iç içe geçmesinden doğan PoSe/rol çarpıklığı ve eşik doğrulayıcılar eşzamanlı çevrimdışı olduğunda geri dönüşümsüz zincir durması (`R31-1`). Bu çalışmada, KristaTech Core `v2.4.0.0` (`PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`, `SHMN_OFFER_PROTO_VERSION = 71011`) bünyesinde uygulanan **Birleştirilmiş 3 Epoklu Yükseltme Durum Makinesi**, **Çoklu Kanıt Algoritması (MPA)**, **Dönüşümlü Çift PoW/PoS Madenciliği + Koordinatör PoS Açık Artırması**, **KTIP-0016 Katı 3 Katmanlı Rol Ayrımı (`45/35/20`)**, **KTIP-0013 Güvensiz Paylaşımlı Masternode'lar**, **KTIP-0015 Birikimli Ödül Defteri (`rewarddb`)** ve **Dört Aşamalı Konsensüs Canlılık Kurtarma** mimarisi biçimselleştirilmektedir. İlk olarak protokol durum makinesi, tarihsel 15 yükseltme bayrağını (7 ölü bayrakla birlikte toplam 22 eski bayraktan) sıfır zincir sıfırlamayla **3 kanonik epoka** (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`) konsolide eder; lag-1 `"KTLQ"` LLMQ makbuzları ise Mainnet'te `202+` (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`) ve Testnet/Regtest'te `201+` (`UPGRADE_MODELD + 1`, `IsModelDActive(nHeight - 1)`) itibarıyla devrededir. İkinci olarak MPA, çekirdek ağırlıklandırmasını yalnızca temel **Hisse Kanıtı (`PoS`, `1.0x`)** ile canlı kilit-korumalı **Kilit Kanıtı'na (`PoL`, $L \le 50{,}000$ blok boyunca doğrusal `3.0x`'e dek)** sadeleştirir (gönüllü `PoB 6.0x` ve `PoM 1.25x` çarpanları `71001`'de kaldırılmıştır); bunu dal-izoleli `v2StakeModifier`, yükseklik-2280 `256`-bit doygunluk kıstırması, `bad-cs-in-pow` yalıtımı, `STAKEABLE_COINS` P2PKH/CLTV coinstake uyumluluğu, En İyi Çekirdek taraması (`STAKE_SCAN_BATCH_SIZE = 256`, `MAX_BEST_STAKE_CANDIDATES = 4`, `IsBetterPoSKernelScore`) ve hedefli `IsValidPoLSelfRenewal` CLTV öz-yenileme doğrulamasıyla güvenceler. Üçüncü olarak Çift Madencilik, `2,500ms` slot açılış penceresiyle (`ADAM_SLOT_PRIORITY_WINDOW_MS`) PoW ve PoS önceliğini dönüşümlü işletir, her Model D PoS bloğunu (Mainnet'te Blok 2 ilk coinbase'den `#602+`) `ThreadPoSCoordAuction` (`800 ms`), birleşik `24`-bloklu DarkGravityWave v3 (`DGW3`) zorluk ayarı altında `17`-algoritmalı `3`-permütasyonlu (`4,080` V12 permütasyon) ADAM işbirlikçi PoW yeter çoğunluklarına ve BLS12-381 `2/3` BFT LLMQ kesinlik imzalarına (`4-of-5`..`11-of-15`) bağlar ve `ActiveProposalGuard` ile yerel PoW+PoS öz-çatallanmalarını önler. Dördüncü olarak KTIP-0016 (`0 -> 250 -> 4,200 KRISTA`), `10 KRISTA PoW-Lock` katmanını (`bad-txns-powlock-deprecated`) kaldırıp Masternode'ları (`4,200 KRISTA`) `vAdamMiners` havuzundan tamamen çıkararak yalnız LLMQ ($M \ge 25$ kararlı durumda `%35`; $M < 25$ erken aşamada $\%35 \cdot \max(1, M)/25$ ölçeklenip kalan pay birebir ADAM'a aktarılır), Pasif MN (`%10`) ve PoBLS Koordinatörlüğü (`%3` PoS payı) rollerine ayırır; `10`-koltuklu MN-dışı ADAM madenci komitesini (`%35`) çift yönlü taşmalı **`5` Coin-Lock (`250 KRISTA`, `%17,5`) + `5` Free Entry (`0 KRISTA` adaptif `HashX11KVS`, `%17,5`)** olarak yapılandırır ve net blok ödülünü `45 / 35 / 20` oranında (`rewarddb`, `4.20000000 KRISTA` Dönem 0 eşiği; sahipsiz paylarda `%50` `OP_RETURN <"KTBRN">` yakımı + `%50` hazine) dağıtır. Beşinci olarak, $\Delta t \in \{[0, 45\text{s}), [45\text{s}, 60\text{s}), [60\text{s}, 120\text{s}), [120\text{s}, \infty)\}$ boyunca Koordinatör yedek devrini (`45s`, `>= 2` MN varken XOR-sıralı Aktif MN'ler), iki madenci hattında aynı-hat sıralı yedek değişimini (`60s`) ve zaman-gevşemeli yeter çoğunluk eşiğini (`120s`, `5 -> 3` Mainnet/Regtest) birleştiren dört aşamalı canlılık merdiveni, zorunlu `2/3` BFT Masternode LLMQ + PoBLS Koordinatör kesinliği (`LLMQ_FALLBACK_COIN_LOCK_CAP = 2` ile) ve `-5 / +5 / 0` deterministik PoSe puanlamasıyla birlikte işler. Yedi biçimsel teorem aracılığıyla taşma bağışıklığı, canlı `PoL` yenilemesinin saklama-korumalı erken çözümsüzlük sağlamlığı, Hiçbir-Şey-Riskte-Değil ve öz-çatallanma eliminasyonu, katı iki-hatlı izolasyonla garantili kilitlenme kaçışı ve BFT Masternode kesinlik tabanı, `45/35/20` teşvik uyumluluğu ile `-5/+5/0` PoSe / `rewarddb` korunumu ve senkronizasyon-güvenli IBD determinizmi kanıtlanmaktadır.

---

## 1. Giriş ve Hibrit Konsensüs Gerekçesi

Merkezsiz defter protokolleri tarihsel olarak iki dikey eksen boyunca ayrışmıştır. Nakamoto İş Kanıtı [1] çatal seçimini taklit edilemez fiziksel termodinamik işe bağlar, ancak tek kazananlı PoW yarışları ödülleri endüstriyel havuzlarda yoğunlaştırır ve hızlı olasılıksal kesinliği geciktirir. Hisse Kanıtı türevleri (`PPCoin` [2], `Ouroboros` [3] ve `BlackCoin` v3 [4]) sürekli özet hesaplamasını deterministik imza ağırlıklı çekirdek piyangolarıyla ikame ederek kararlı durum enerji tüketimini azaltır, ancak konsensüsü birbirini besleyen dört tehlikeye maruz bırakır:

1. **Hiçbir-Şey-Riskte-Değil (*Nothing-at-Stake*) İkilemesi:** Rekabet hâlindeki dallar üzerinde çekirdek özetlerini denemek ihmal edilebilir maliyet taşıdığından, kriptografik BFT kesinliği ve fiziksel PoW işi blok kabulünü bağlamadıkça rasyonel PoS doğrulayıcıları eşzamanlı çatal başlıkları imzalamakta neredeyse sıfır marjinal maliyetle karşılaşır.
2. **Stake Değiştirici Öğütme (*Grinding*) ve Pasiflik:** Öngörülebilir veya bozulabilir çekirdek entropisi kaynaklı saldırganların elverişli coin-yaş bölmelerini önceden hesaplamasına izin verirken, `1.0x` düz stake pasif likit anahtarları zaman kilitleyen katılımcılarla eşit ödüllendirir; öte yandan aşırı kilit çarpanları zorluk hesabında `256`-bit hedef sarma (*wraparound*) taşmalarına risk doğurur.
3. **Komite Kilitlenmesi (`R31-1`) ve Senkronizasyon Sapması (`SEC-12` / `R34-2`):** PoS üzerine seçilmiş bir BFT veya işbirlikçi PoW komitesi eklemek Hiçbir-Şey-Riskte-Değil sorununu [5] çözer, ancak kırılgan bir canlılık bağımlılığı yaratır: sabit `M`-of-`N` komitelerinde (KTIP-0016'daki `10` koltuklu komitede taban `5` eşiği için $\ge 6$ veya tarihsel `15` koltuklu tasarımda $\ge 8$ birincil doğrulayıcı) eşzamanlı çevrimdışı kalırsa zincir donar—ve blok yüksekliği ilerlemediği için sabit blok-sayılı kayıt süreleri (`240` blokluk Free Entry kirası veya `2,880` blokluk Coin-Lock süresi) çevrimdışı düğümleri asla temizleyemez. Eşzamanlı olarak P2P ile çoğaltılan komite listeleri İlk Blok İndirme (IBD) veya küçük bölünmeler sırasında ayrışabilir.
4. **Çift Motorlu Öz-Çatallanma (`R32-1`) ve Katman Çakışması:** Aynı makinede hem PoW Koordinatör hem de PoS Stake Minter iş parçacıklarını çalıştıran doğrulayıcılar, aynı `parentHash` üzerinde milisaniyeler farkla hem PoW bloğu hem de PoS bloğu üreterek dürüst LLMQ kesinlik imzalarını ikiye bölebilir. Buna ek olarak Masternode'ların hem BFT kesinliğinde hem de ADAM madenci koltuklarında eşzamanlı yer aldığı karma tasarımlar, madenci zaman aşımlarını MN PoSe cezalarına bulaştırır ve ara teminat katmanlarında gereksiz zorluk bölünmeleri doğurur.

KristaTech Core `v2.4.0.0` (`PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`, `SHMN_OFFER_PROTO_VERSION = 71011`; `KTIP-0003`, `KTIP-0006`, `KTIP-0010`, `KTIP-0013`, `KTIP-0015` ve `KTIP-0016` [13, 14] bütünleşimi) bu zafiyetleri **sıfır zincir sıfırlamayla** (Genesis hash, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` korunarak) yükseltme durum makinesi (`src/consensus/{params.h,upgrades.cpp}`), çekirdek değerlendirmesi (`src/kernel.cpp`, `src/chain.cpp`), blok zamanlama ve zorluk ayarı (`src/pow.cpp`, `src/miner.cpp`, `src/miner_proposal_guard.h`), girdi ve blok doğrulaması (`src/main.cpp`, `src/validation_adam.cpp`, `src/llmq.cpp`) ve deterministik zincir içi rol/ödül/PoSe yönetimi (`src/adam/adam_election.cpp`, `src/evo/deterministicmns.cpp`, `src/evo/rewardledger.cpp`, `src/masternode-payments.cpp`) boyunca tutarlı biçimde çözer. Tarihsel evrimde `v2.0.0.1` (`71001`) gönüllü **Yakım Kanıtı (`PoB 6.0x`, `burncache_v3`)** ve **Masternode Kanıtı (`PoM 1.25x`)** stake çarpanlarını kaldırıp çekirdek ağırlıklarını şeffaf **PoS (`1.0x`)** ve **canlı öz-yenilemeli PoL (`1.0x..3.0x`)** etrafında toplamıştı (`STAKEABLE_COINS` kanonik P2PKH/CLTV UTXO'larını koruyup SegWit çıktıları hariç tutar). Ardından `v2.3.1.0` (`71009`, KTIP-0016), eski `15` yükseltme bayrağını **`3` temiz epoka** indirgemiş, `10 KRISTA PoW-Lock` katmanını yürürlükten kaldırmış (`bad-txns-powlock-deprecated`) ve kesin **`0 -> 250 -> 4,200 KRISTA` 3 katmanlı rol ayrımını** (`45 / 35 / 20` Model D dağılımı + `rewarddb` + `OP_RETURN <"KTBRN">` sıfır-UTXO yakımları) tesis etmiştir.

---

## 2. Birleştirilmiş 3 Epoklu Yükseltme Durum Makinesi, MPA Stake Çekirdeği ve Canlı `PoL` Öz-Yenilemesi

### 2.1 Biçimsel 3 Epoklu `Consensus::UpgradeIndex` Durum Makinesi (`v2.4.0.0`)

`v2.3.1.0`/`v2.4.0.0` (`PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`) sürümünde konsensüs epok geçişleri, `src/consensus/params.h:34–65` ve `src/consensus/upgrades.cpp:17–55` içinde tek bir sonlu durum makinesi $\mathcal{U} = (\mathcal{E}, \Sigma_{\text{net}}, A, \delta)$ olarak tanımlanır:
- **Epok Kümesi:** $\mathcal{E} = \{\texttt{BASE\_NETWORK} = 0,\; \texttt{UPGRADE\_MODELD} = 1,\; \texttt{UPGRADE\_TESTDUMMY} = 2\}$ (`MAX_NETWORK_UPGRADES = 3`).
- **Ağ Aktivasyon Haritası $A(\text{net}, e)$ (`src/chainparams.cpp:170–172, 274–276, 386–388`):**
  $$A(\text{net}, e) = \begin{cases}
  \texttt{ALWAYS\_ACTIVE} = 0, & e = \texttt{BASE\_NETWORK} \\
  200, & e = \texttt{UPGRADE\_MODELD},\;\forall \text{net} \in \{\text{Mainnet}, \text{Testnet}, \text{Regtest}\} \\
  \texttt{NO\_ACTIVATION\_HEIGHT} = -1, & e = \texttt{UPGRADE\_TESTDUMMY}
  \end{cases}$$
- **Durum Geçiş Fonksiyonu (`NetworkUpgradeState(H, params, e)`):** Her blok yüksekliği $H \ge 0$ için:
  $$\delta(H, e) = \begin{cases}
  \texttt{UPGRADE\_DISABLED}, & A(\text{net}, e) = -1 \\
  \texttt{UPGRADE\_PENDING}, & 0 \le H < A(\text{net}, e) \\
  \texttt{UPGRADE\_ACTIVE}, & H \ge A(\text{net}, e) \ge 0
  \end{cases}$$

Ayrıca iki ikincil eşik doğrudan `UPGRADE_MODELD` geçişine kenetlenir: (i) Gecikmeli-1 (`lag-1`) `"KTLQ"` LLMQ kurul makbuzları `IsModelDActive(H - 1)` ve `nPrevHeight > nAdamQuorumEnforcementHeight` üzerinden Mainnet'te **`202+`** ve Testnet/Regtest'te **`UPGRADE_MODELD + 1 = 201+`** yüksekliğinde etkinleşir (`IsLlmqReceiptRequired`, `src/masternode-payments.cpp:282–307`); ve (ii) blok düzeyi zorunlu yeter çoğunluk kapısı `nAdamQuorumEnforcementHeight` Mainnet'te **`200`** (Testnet ve Regtest'te **`0`**), hazine yönetişimi başlangıcı `nTreasuryGovernanceStartHeight` Mainnet ve Testnet'te **`200`** (Regtest'te **`100`**) olarak belirlenir.

**Tablo 1.** *`v2.4.0.0` (`PROTOCOL_VERSION = 71011`) Birleştirilmiş 3 Epoklu `Consensus::UpgradeIndex` Durum Makinesi (`src/consensus/params.h`, `src/consensus/upgrades.cpp`, `src/chainparams.cpp`).*

| `UpgradeIndex` Girdisi | İsim (`strName`) | Aktivasyon Yüksekliği (Main / Test / Reg) | Kapsadığı Kalıcı Konsensüs ve Güvenlik Kuralları |
| :--- | :--- | :---: | :--- |
| **`BASE_NETWORK`** (`0`) | `"Base"` | `ALWAYS_ACTIVE = 0` *(Blok-1 kuralları `H >= 1`)* | SegWit/Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` kompakt bloklar), UTXO Hijyeni (`OP_RETURN <"KTBRN">` sıfır-UTXO yakım, `240`-blok epok temel hazinesi, `bad-cs-in-pow`, `v2StakeModifier`), Adaptif Kayıt PoW (`HashX11KVS`, `15–19` / `12–16` / `8–12` bit, `20`-blok tazelik, `240`-blok kira, 150 tavan), `KTDIP3` (`protx`, `v3` `1..5` alıcı, BLS12-381 `evodb`), `KTIP-0013` Emanetsiz Paylaşımlı MN (`OP_CTV`, `MuSig2`, Anında İşbirlikçi Çıkış, `shmnoffer 71011`), `KTIP-0015` `rewarddb` (`H >= 1`), canlı `PoL` öz-yenileme koruması ve `bad-txns-powlock-deprecated` |
| **`UPGRADE_MODELD`** (`1`) | `"ModelD"` | `200` / `200` / `200` *(Lag-1 `"KTLQ"` `202+` MN / `201+` TN-RT)* | Sürüm `12` zorunluluğu, MPA `PoS/PoL` (`1.0x..3.0x`), En İyi Çekirdek taraması (`256`) + `ThreadPoSCoordAuction` (`800ms`, `2,500ms` slot önceliği), `BIP65` CLTV, Time Protocol v2 (`15s` slot, `14s` kayma), P2PKH blok imzaları, Stake Min Depth v2 (`600` onay Mainnet -> Blok 2 ilk coinbase'den `#602+` canlı PoS; `30` Testnet; `2` Regtest), `10`-koltuklu (`5` CL + `5` Free) ADAM/PoMBL işbirlikçi madencilik (`17` algo / `3` permütasyon), PoBLS koordinatör devri (`45s -> 60s -> 120s`), `2/3` BFT LLMQ kesinliği ve `KTIP-0016` Model D (`45/35/20`, `M < 25` ölçeklemeli) dağıtımı |
| **`UPGRADE_TESTDUMMY`** (`2`) | `"Test_dummy"` | `NO_ACTIVATION_HEIGHT = -1` | Standart yükseltme ve test altyapısı yer tutucusu (`-nuparams` sınama kapısı) |

> **Tarihsel Evrim ve Kaldırılan `UpgradeIndex` Bayrakları:** `v2.3.1.0` öncesindeki sürümlerde tanımlı olan `UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM` ve `UPGRADE_POMBL` bayraklarının tamamı `Consensus::UpgradeIndex` enum yapısından çıkarılmış olup güncel protokolde etkin birer yükseltme kapısı değildir; bunların taşıdığı kurallar konsensüs sapması olmaksızın doğrudan `BASE_NETWORK` (`H >= 1`) ve `UPGRADE_MODELD` (`H >= 200`) içine gömülmüştür.

### 2.2 Dal-İzoleli `v2StakeModifier` ve Çekirdek Hedef Kıstırması

`Consensus::UPGRADE_MODELD` (Mainnet, Testnet ve Regtest üzerinde Blok `200`) etkinleştiğinde PoS ve PoL blok adaylığı `CStakeKernel` (`src/kernel.cpp`) sınıfına dayanır. `BASE_NETWORK` (`H >= 1`) kapsamındaki kalıcı Blok-1 sertleştirme kuralları altında KristaTech, manipüle edilebilir eski 64-bit stake değiştiricilerini `CBlockIndex::SetNewStakeModifier(prevoutId)` (`src/chain.cpp:202–222`) içinde hesaplanan deterministik 256-bitlik **`v2StakeModifier`** ile değiştirir:

$$M_H = \begin{cases}
\text{SHA256D}\!\left(\text{prevoutId}_0 \parallel \text{SHA256D}(\text{hash}_0 \parallel \text{modifierV1}_0)\right) & \text{eğer } H = 1 \text{ ise} \\
\text{SHA256D}\!\left(\text{prevoutId}_H \parallel M_{H-1}\right) & \text{eğer } H > 1 \text{ ise}
\end{cases}$$

Kritik olarak `SetNewStakeModifier`, ebeveyn `pprev` üzerinde `BLOCK_STAKE_MODIFIER` yoksa veya `v2StakeModifier` boşsa hesaplamayı erteler ve `CheckProofOfStake` (`src/kernel.cpp:227–230`) ebeveyn değiştirici entropisi eksikse derhâl başarısız olur (`missing-v2-stake-modifier`); bu da sırasız başlık kabulünün dal entropisini zehirlemesini önler. `UPGRADE_MODELD` altında devreye giren Time Protocol V2 (`Consensus::Params::IsTimeProtocolV2`, `src/consensus/params.h:159`), blok zaman damgalarını ayrık `15`-saniyelik kafes slotlarına (`nTimeSlotLength = 15`, `nTime % 15 == 0` zorunluluğu ve ileri kayma sınırı `nTimeSlotLength - 1 = 14s`) nicemler ve her UTXO'yu `15s` slot başına tek bir çekirdek denemesiyle sınırlar (`MinPastBlockTime() + 15` ile `MaxFutureBlockTime()` arası).

Ebeveyn indeks `pindexPrev`, değeri $A$ olan coinstake `vin[0]` UTXO'su `prevout` (`HasStakeMinAgeOrDepth` ile `UPGRADE_MODELD` altında Ana ağda en az `nStakeMinDepthV2 = 600` blok — yani ilk canlı PoS bloğu Blok 2 ilk coinbase'den **`#602+`** — Testnet'te `30`, Regtest'te `2` onaylı) ve nicemlenmiş slot zamanı $t_B$ verildiğinde çekirdek doğrulaması Algoritma 1'i yürütür:

```
Algoritma 1: MPA Çekirdek Değerlendirmesi ve Canlı PoL Öz-Yenileme Denetimi (src/kernel.cpp)
Girdi : Ebeveyn pindexPrev, coinstake vin[0] (outpoint, txFrom, tutar A),
        nBits, nicemlenmiş nTimeTx, harcayan tx, CoinsView pView
Çıktı : Boole kabul (çekirdek geçerliliği + betik/PoL yenileme sağlamlığı)

1.  ResolveCoinOnBranch(prevout, txout, nCoinHeight, pindexPrev, pView) ile dal-güvenli coin çöz
    (çatal-güvenli ve -txindex=0-güvenli ata çözümü)
2.  MPA Ağırlığını Hesapla W <- CalculateMPAWeight(prevout, A, nTimeTx, pindexPrev, pView):
      Eğer !NetworkUpgradeActive(nHeight, UPGRADE_MODELD) ise W <- A döndür
      a. ExtractTimelock(txout.scriptPubKey, nLockTime, fIsBlockHeight, &fIsRelative):
         - Kanonik MatchCoinLockRegistration veya (0-değerli) MatchPoWLockRegistration eşleşirse
           fIsBlockHeight <- (nLockTime < 500,000,000) ile döndür
         - Aksi hâlde: en fazla 4 öncü <data> OP_DROP ön ek çiftine izin ver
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
      - tx.IsCoinStake() && nIn == 0 && vin.size() == 1 && vout.size() >= 2 && vout[0].IsEmpty() zorunlu kıl
      - 0 < lockTime < 500,000,000 ile kanonik MatchPoLTimelockScript doğrula
      - vout[1].scriptPubKey == txout.scriptPubKey VE vout[1].nValue >= txout.nValue zorunlu kıl
    Doğruysa: YALNIZCA (SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY | SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS) maskele
    Tam ECDSA / P2SH / CSV / DERSIG / TAPROOT (BIP-341) / WITNESS betik imzası ve BIP68 sıra kilitlerini doğrula.
```

### 2.3 Biçimsel Çekirdek Güvenliği ve Saklama Koruma Teoremleri

**Teorem 1 (`256`-Bit Hedef Doygunluk Bağışıklığı, Monotonluk ve Slot-Öğütme Direnci).** *Tüm $H \ge 2280$ blok yükseklikleri, her geçerli UTXO değeri $A > 0$, kalan blok yüksekliği kilidi $L \ge 0$ ve sıkışık hedef $\texttt{bnTarget} > 0$ için:*
1. *(`256`-Bit Doygunluk Güvenliği)* `CStakeKernel::CheckKernelHash`, modüler $2^{256}$ taşma sarmasını kesin biçimde önler ve blok kabul olasılığının $\Pr[\text{KernelHash} < \text{bnTarget}_{\text{weighted}}]$ hem $A$ hem $L$ değişkenlerinde monoton azalmayan olmasını güvenceler.
2. *(Öğütme Direnci)* $M_{H-1}$ ata `prevoutId` özetleri üzerinden özyinelemeli taahhüt verdiğinden, $t_{\text{from}}$ fonlama bloğuna sabitlendiğinden ve `UPGRADE_MODELD` altındaki Time Protocol V2 $+14\text{s}$ kaymaya kadar her `15`-saniyelik slotta en fazla $1$ aday zaman damgasına izin verdiğinden, $A$ değerindeki bir UTXO'yu elinde tutan saldırgan ata blokları değiştirmeden sürekli zaman damgası öğütmesi veya dallar arası değiştirici sahteciliği yapamaz.

*İspat Taslağı.* Sav (1) için $\texttt{bnWeight} = \lfloor W_{\text{PoL}} / 100 \rfloor > 0$ iken kesin $\texttt{bnTarget} \cdot \texttt{bnWeight}$ çarpımı ancak $\texttt{bnTarget} > \lfloor (2^{256}-1) / \texttt{bnWeight} \rfloor = \texttt{~UINT256\_ZERO} / \texttt{bnWeight}$ olduğunda $2^{256} - 1$'i aşar. $H \ge 2280$ itibarıyla Algoritma 1'in 6. satırı (`src/kernel.cpp:80–86`) bu koşulu açıkça sınar ve sessiz `uint256` modüler $0$'a sarılması yerine hedefi $\texttt{bnTarget} \leftarrow 2^{256}-1$ sınırına kıstırır. $\min(L, 50{,}000)$ değeri $L$'de $50{,}000$'e dek monoton arttığından $W_{\text{PoL}}(A, L)$ ve kıstırılmış hedef her iki değişkende kesin monotondur (**1**). Sav (2) için `vin[0]` (`stakeUniqueness`) değişimi yalnızca gelecek çocuklar için $M_H$'yi değiştirir; `nTimeBlockFrom` ise UTXO onay anında (`nStakeMinDepthV2 = 600` blok derinlikte) sabitlenip `15s` slot içinde ayarlanabilir bit bırakmaz (**2**). $\blacksquare$

**Teorem 2 (Canlı `PoL` Öz-Yenilemesinde Saklama Korunumu ve Erken Çözümsüzlük Sağlamlığı).** *`BASE_NETWORK` (`CheckTxInputs` / `CheckInputs` ve `bad-cs-in-pow`) ve `UPGRADE_MODELD` (`SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY`) altında, süresi dolmamış $0 < \tau < 500{,}000{,}000$ yüksekliğine sahip kilitli bir `TX_CLTV_TIMELOCK` UTXO'su $\tau$ dolmadan canlı stake edebilir; ancak: (i) $\tau$ blok yüksekliğinden önce kilitli anaparanın veya coinstake staker getirisinin tek bir satoshisi dahi kilitten çıkamaz; (ii) coinstake stake-bölme saldırıları koşulsuz reddedilir; ve (iii) hiçbir olağan coinstake dışı işlem veya PoW bloğu CLTV muafiyetini istismar edemez.*

*İspat Taslağı.* Olağan işlemlerde `CheckTxInputs` ve `CheckInputs` (`src/main.cpp:1594, 1712, 1763`) `fAllowCoinStake = false` alır; `fAllowCoinStake` yalnızca doğrulanmış PoS bloklarındaki (`block.IsProofOfStake()`) `i == 1` işlemi için `true` (`src/main.cpp:2394`) olurken `CheckBlock` (`src/main.cpp:3698`) PoW bloğu içindeki her `IsCoinStake()` işlemini `bad-cs-in-pow` koduyla reddeder (**iii**). PoS bloğundaki `i == 1` konumunda `IsValidPoLSelfRenewal` (`src/kernel.cpp:590–604`), `SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY | SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS` bayraklarının kaldırılmasını sıkıca `tx.vin.size() == 1`, kanonik `<lockTime> OP_CLTV OP_DROP <P2PKH|P2PK>` eşleşmesi (`MatchPoLTimelockScript`), `vout[1].scriptPubKey == prevout.scriptPubKey` ve `vout[1].nValue >= prevout.nValue` koşullarına bağlar. Anaparayı birden fazla kilitsiz çıktıya bölme, değeri `prevout.nValue` altına indirme, hedef açık anahtar özetini değiştirme, `lockTime`'ı kısaltma veya ek girdi karıştırma girişimlerinin tümü `IsValidPoLSelfRenewal`'i `false` yapar; böylece `SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY` etkin kalır ve blok yüksekliği $\tau$'ya ulaşana kadar harcama reddedilir (**i, ii**). *(Not: `vout[2..k]` içindeki `rewarddb` boşaltımları, `OP_RETURN <"KTBRN">` yakımları, lag-1 `"KTLQ"` makbuzu ve epok temel hazine ödemeleri `EvaluateBlockModelDSplits` / `IsBlockPayeeValid` tarafından özdeş doğrulanır; PoS Staker'ın `%17` net payı ve işlem ücretlerinin `%100`'ü `vout[1]` anapara+ödül kilitli tutarına eklenip `vout[1].nValue >= prevout.nValue` değişmezini korurken PoBLS Koordinatör'ün `%3` payı ayrı olarak `rewarddb` içinde biriktirilir.)* $\blacksquare$

**Tablo 2.** *MPA Stake Katmanları, Matematiksel Ağırlıklar, `v2.4.0.0` (`PROTOCOL_VERSION = 71011`) Yaptırımı ve Tarihsel Kaldırmalar (`src/kernel.cpp`, `src/main.cpp`, `src/consensus/tx_verify.cpp`).*

| Kanıt Mekanizması | Uygunluk ve Betik Gereksinimi | Ağırlık Denklemi / Tavan | `71011` Durumu ve Epok Yaptırımı | Güvenlik Güvencesi |
| :--- | :--- | :--- | :--- | :--- |
| **Kilit Kanıtı (`PoL`)** | Kanonik CLTV (`< 500M`) veya BIP-68 blok CSV (`<= 4` drop ön eki + `P2PKH`/`P2PK` kuyruk) | $A + \left\lfloor \frac{\text{\_\_int128}(A) \cdot 2 \cdot \min(L, 50{,}000)}{50{,}000} \right\rfloor$ (`1.0x..3.0x`) | **Etkin (`UPGRADE_MODELD = 200`)**; `vin==1` ve `vout[1]` kilidi/`>=` değeri korursa canlı yenileme (`BASE_NETWORK`) | Erken kilit çözme veya bölme sızıntısı olmaksızın sermaye kilidini ödüllendirir |
| **Hisse Kanıtı (`PoS`)** | Olgun kilitsiz UTXO'lar (`nStakeMinDepthV2 = 600` Ana ağ `#602+` / `30` Testnet / `2` Regtest) | $W_{\text{PoS}} = A$ (`1.0x`) | **Etkin (`UPGRADE_MODELD = 200`)**; `H >= 2280` için `256`-bit doygunluk kıstırması | Taşma sarması olmadan erişilebilir temel stake katılımı |
| **Sıfır-UTXO Protokol Yakımı** | Kanıtlanabilir harcanamaz `OP_RETURN <"KTBRN">` (ve sabit `KTburn...` adresleri) | `0` kişisel stake ağırlığı | **Etkin (`BASE_NETWORK`, `H >= 1`)**; harcama `bad-txns-spend-burn-address` ile engelli | UTXO şişmesi ve yakım ağırlığı tekelleşmesi olmaksızın saf arz deflasyonu |
| **`10 KRISTA` `PoW-Lock` Kaydı** | Sıfır olmayan `MatchPoWLockRegistration` madenci kayıt çıktıları | Yürürlükten kaldırıldı | **Kaldırıldı (`v2.3.1.0` / `71009`, KTIP-0016)**; tüm katmanlarda `bad-txns-powlock-deprecated` reddi (`0 KRISTA` Free Entry hariç) | Bölünmüş zorluk eğrilerini kapatıp `0 -> 250 -> 4,200` rol ayrımını netleştirir |
| **Gönüllü `PoB` (`6.0x`) ve `PoM` (`1.25x`)** | Eski `"KTPOB"` yakım kayıtları ve MN bakiye bonusu | Emekli edildi (`burncache_v3` silindi) | **Tarihsel (`v2.0.0.1` / `71001`'de Kaldırıldı)**; MN'ler bunun yerine Model D `45/35/20` havuzlarından kazanır | Çekirdek ağırlığını sadeleştirir ve pasif MN çarpıklığını giderir |

---

## 3. Dönüşümlü Çift PoW/PoS Madenciliği, DGW3 Zorluk Ayarı ve `ActiveProposalGuard`

### 3.1 Dönüşümlü Slot Önceliği, Çift Bağlı PoS Blokları ve Zorluk Rejimleri

`UPGRADE_MODELD` (`Blok 200+`; Mainnet'te `nStakeMinDepthV2 = 600` nedeniyle PoS `#602+` blokta canlı) altında KristaTech blokları yerel dönüşümlü öncelik disipliniyle (`ADAM_SLOT_PRIORITY_WINDOW_MS = 2500` ms) PoW ve PoS motorları arasında düzenli salınır:
- Bir **PoW** ebeveyninin ardından (`!pindexPrev->IsProofOfStake()`), her `15`-saniyelik Time Protocol V2 slotunun ilk `2,500ms` penceresinde **PoS** Stake Minter ilk hamle önceliği kullanırken PoW Koordinatör iş parçacığı bekler (`GetTimeMillis() - slotOpenedMs < 2500`). `v2.4.0.0` altında staker'lar `STAKE_SCAN_BATCH_SIZE = 256` UTXO tarayarak `IsBetterPoSKernelScore` ile en fazla `MAX_BEST_STAKE_CANDIDATES = 4` en iyi çekirdeği seçer ve `ThreadPoSCoordAuction` (`800 ms` açık artırma, `POSCOORDREQ` `32/15s` eş / `64/15s` `/16` alt ağ hız sınırı) üzerinden yarışır.
- Bir **PoS** ebeveyninin ardından (`pindexPrev->IsProofOfStake()`), **PoW** Koordinatör iş parçacığı `2,500ms` öncelik alırken PoS bekler.
- Herhangi bir slotta `2,500ms` dolduğunda, öncelikli yol geçerli bir çekirdek veya çözüm yeter çoğunluğu üretemezse boş slot gecikmesini önlemek için **her iki hat serbestçe yarışır**.

Önemli bir nokta olarak, KristaTech PoS bloğu (`Sürüm 12`) tek başına bir PoS bloğu **değildir**: her PoS bloğu dört ayrı kriptografik kanıtı eşzamanlı bağlar: (1) geçerli `CheckProofOfStake` çekirdeği ve coinstake imzası (`vchBlockSig`), (2) `10`-koltuklu MN-dışı ADAM madenci komitesinden (`5` Coin-Lock + `5` Free Entry) çözülmüş `17`-algoritmalı `3`-permütasyonlu (`4,080` V12 permütasyon) fiziksel kısmi PoW kanıtları (`|vAdamSolutions| >= T_eff`), (3) seçilmiş **Masternode PoBLS Koordinatörü** imzası (`vAdamCoordinatorSig` + `vAdamVRFProof`) ve (4) dinamik `2/3` BFT LLMQ BLS12-381 kesinlik imzası (`vQuorumSig`, `4-of-5`..`11-of-15`).

ADAM işbirlikçi kısmi PoW bulmacaları **hem** PoW hem PoS Sürüm `12` bloklarını özdeş biçimde yönettiğinden, `GetNextWorkRequired` (`src/pow.cpp:23–95`) ilk `24`-blokluk pencerenin (`BlockLastSolved->nHeight < 24`) ardından **tüm blokları**—hem PoW hem PoS—son `24` bloğu ortalayan **DarkGravityWave v3 (`DGW3`)** algoritmasına yönlendirir (`PastBlocksMin = PastBlocksMax = 24`, Mainnet/Testnet hedef penceresi `24 * 30s = 720s`, `[1/3x, 3x]` yani `[240s, 2160s]` aralığına kıstırılmış, `powLimit = ~UINT256_ZERO >> 20` tavanlı; ilk 24 blokluk başlangıç aralığında `powLimit.GetCompact()` uygulanır).

### 3.2 Aynı Ebeveynde Çift Öneri Karşılıklı Dışlaması (`ActiveProposalGuard`)

`KTIP-0010` (`R32-1`) öncesinde, aynı Koordinatör kimliği `(parentHash, coordKey)` için hem PoW koordinatör iş parçacığı hem de PoS stake minter iş parçacığı çalıştıran bir doğrulayıcı düğüm aynı `parentHash` üzerine milisaniyeler içinde iki geçerli rakip Sürüm `12` bloğu (`PoW` + `PoS`) üretip LLMQ imzalarını bölebilirdi. `ActiveProposalGuard` (`src/miner_proposal_guard.h:114–180`, `src/miner.cpp:585, 2487`), tüm düğüm iş parçacıkları arasında RAII karşılıklı dışlama yoluyla bu öz-çatallanma tehlikesini ortadan kaldırır:

```
Algoritma 2: Karşılıklı Dışlamalı Öneri Koruması (ActiveProposalGuard, src/miner_proposal_guard.h)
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

**Teorem 3 (Hiçbir-Şey-Riskte-Değil ve Düğüm-İçi Öz-Çatallanmanın Ortadan Kaldırılması).** *`UPGRADE_MODELD` ve `BASE_NETWORK` altında: (i) rakip PoS çatalları üretmek `10`-koltuklu MN-dışı komite üzerinde yeni fiziksel `17`-algoritmalı `3`-permütasyonlu ADAM PoW bulmacalarını (`>= T_eff`) çözmeyi, PoBLS Koordinatör imzası (`vAdamCoordinatorSig`) eklemeyi ve LLMQ'nun eşdeğerlik karşıtı slot görünüm değişimini (`QUORUM_EQUIVOCATION_GUARD_SECS = 25s`, `QUORUM_MIN_SLOT_SETTLE_SECS = 15s`, `QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90s` ve `rejectedBlocks` kilitlemesi) dayattığı bir `2/3` BFT LLMQ yeter çoğunluk imzası (`4-of-5`..`11-of-15`) almayı gerektirir; ve (ii) eşzamanlı PoW ve PoS iş parçacıkları çalıştıran uyumlu hiçbir düğüm `30s` slot kirası içinde aynı `(parentHash, coordKey)` çiftini paylaşan iki çelişkili blok üretemez.*

*İspat Taslağı.* Sav (i) için bir stake eden yan bir çatalda geçerli bir `KernelHash < bnTarget` bulsa dahi, kabul edilebilir bir Sürüm `12` blok başlığı kurmak (`src/validation_adam.cpp:109–285`) hâlâ o çatalın ebeveyn `Seed_H` değerine bağlı $\ge T_{\text{eff}}$ geçerli kısmi PoW çözümü (geri döndürülemez `4,080`-permütasyonlu özetleme maliyeti), seçilmiş Aktif MN PoBLS Koordinatörünün imzasını (`vAdamCoordinatorSig` + `vAdamVRFProof`) ve `AllowQuorumSignature` yapısının (`src/llmq.cpp:1105–1203`) aynı-koordinatör aynı-slot (`QUORUM_MIN_SLOT_SETTLE_SECS = 15s` dolmadan) veya farklı-koordinatör `QUORUM_EQUIVOCATION_GUARD_SECS = 25s` dolmadan rakip özetlerini reddettiği ve önceki öneriler `QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90s` içinde eşik paya veya `mapBlockIndex`'e ulaştığında dalları kilitlediği (`rejectedBlocks`) etkin LLMQ yeter çoğunluğundan $\lfloor 2N/3 \rfloor + 1$ BLS imza payı toplamayı gerektirir (**i**). Sav (ii) için her PoW ve PoS aday üreticisi `cs_active_proposal` kilidi altında `ActiveProposalGuard::Acquire` çağırır (`src/miner_proposal_guard.h:123–151`); önce başarılı olan iş parçacığı `15s` uçuş-hâlinde kilidini alır ve `MarkBroadcastAttempted()` ile `30s` `mapProducedParentCoord` kirasına geçerek aynı `(parentHash, coordKey)` üzerindeki eşzamanlı yerel iş parçacığının edinimini temiz biçimde başarısız kılar (**ii**). $\blacksquare$

**Tablo 3.** *Çift Madencilik Zamanlaması, Zorluk Ayarlama Rejimleri ve Sürüm `12` Doğrulama Kuralları.*

| Bileşen | Parametre / Mekanizma | Kesin Sabit / Kural | Hata / Yaptırım Kodu |
| :--- | :--- | :--- | :--- |
| **Çift Öncelik Penceresi** | `ADAM_SLOT_PRIORITY_WINDOW_MS` | `2,500 ms` dönüşümlü (`15s` slotlarda `PoW` $\leftrightarrow$ `PoS`) + `800 ms` `ThreadPoSCoordAuction` | Zaman aşımından önce yerel bekler; `2.5s` sonra serbest yarış |
| **Zorluk Ayarı (`DGW3`)** | DarkGravityWave v3 (`src/pow.cpp`) | `24` blok sonrası `[1/3x, 3x]` kıstırmalı `720s` pencere, `powLimit` | **Hem** PoW hem PoS ADAM bloklarına tekdüze uygulanır |
| **Blok Sürümü** | `UPGRADE_MODELD` yaptırımı (`200+`) | `nVersion == 12` (Ana ağ/Testnet/Regtest `200+`; `< 200` için `>= 3`) | `bad-version` (`ContextualCheckBlockHeader` / `CheckAdamBlockLlmqRules`) |
| **PoW Coinstake Yasağı** | `BASE_NETWORK` (`H >= 1` kalıcı kuralı) | `!block.IsProofOfStake()` iken `IsCoinStake()` kesin yasak | `bad-cs-in-pow` (`src/main.cpp:3698`) |
| **Öz-Çatallanma Koruması** | `ActiveProposalGuard` | `(parent, key)` başına `15s` işlem kilidi + `30s` yayın kirası | Düğüm üzerinde eşzamanlı PoW + PoS yayınını engeller |

---

## 4. KTIP-0016 Rol Ayrımı, `45/35/20` İktisadi Modeli ve Çok Aşamalı Canlılık Kurtarma

### 4.1 Üç Katmanlı Rol Mimarisi, `45/35/20` Teşvik Denklemleri, `rewarddb` ve PoSe Puanlaması

`v2.3.1.0` (`71009`) bünyesinde **KTIP-0016**, `10 KRISTA` Fonlu `PoW-Lock` katmanını tüm konsensüs, mempool, madenci, RPC ve Qt yollarından kaldırıp (`0`'dan büyük `MatchPoWLockRegistration` çıktıları koşulsuz `bad-txns-powlock-deprecated` DoS 100 ile reddedilir; `src/consensus/tx_verify.cpp:111–115`, `src/main.cpp:629, 2340, 3802`) ağ katılımcılarını üç ayrık, çakışmasız role böler ($\mathcal{P}_H = \mathcal{M}_{\text{MN}}(H) \sqcup \mathcal{M}_{\text{CL}}(H) \sqcup \mathcal{M}_{\text{Free}}(H)$, **`0 -> 250 -> 4,200 KRISTA`**):

1. **Masternode Katmanı ($\mathcal{M}_{\text{MN}}$, `4,200 KRISTA`, KTDIP3):** `SelectAdamNodes` (`src/adam/adam_election.cpp:167–174`) `masternodeKeys` kümesini `minerPool` dışına kesin olarak çıkarır; MN'ler asla `block.vAdamMiners` veya `vStandbyMiners` içine girmez. MN'ler münhasıran üç görev icra eder:
   - **Dinamik `2/3` BFT BLS12-381 LLMQ Kesinliği (`src/llmq.cpp:588–843`):** Kurul boyutu $N \in \{5, 9, 11, 15\}$ aktif KTDIP3 MN sayısına göre (`<25` MN $\to 5$, `25–49` $\to 9$, `50–99` $\to 11$, $\ge 100$ $\to 15$) ölçeklenir ve $Q(N) = \lfloor 2N/3 \rfloor + 1$ (`4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`) süper çoğunluğunu gerektirir; `< 5` MN bulunan erken önyüklemede `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` sınırı (`src/llmq.cpp:786`) yedek Coin-Lock kurul koltuklarını en fazla `2` ile kısıtlayıp Bootstrap / Free Entry adaylarını önceliklendirir.
   - **Pasif MN Seçimi (`GetModelDPassiveMasternodePayee`):** `seed.GetUint64(0) % |vActiveMns|` ile blok başına deterministik olarak `1` Aktif MN seçilir.
   - **PoBLS Koordinatörlüğü:** Birincil Koordinatör, `ADAM_VRF_KEY_MATURITY = 100` blok olgunlaşmış Aktif MN'ler (`vrfMaturedKeys`; yoksa tüm Aktif MN'ler) arasından `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` ile tekdüze çekilir (`src/adam/adam_election.cpp:214–232`). `45s` sonunda `GetAdamFallbackCoordinatorCandidates` (`src/adam/adam_election.cpp:466–510`), `>= 2` Aktif MN mevcutsa yalnızca Aktif MN'ler arasından PoBLS XOR metrik uzaklığına göre sıralı yedek koordinatör listesi üretir (yalnız `0` veya `< 2` MN varsa MN-dışı madencilere düşer).
2. **Coin-Lock Madencileri ($\mathcal{M}_{\text{CL}}$, `250 KRISTA` CLTV):** En az `100` onaylı girdi (`ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100`), blok başına en fazla `1` tx (`ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1`), tx başına `1` çıktı zorunluluğuyla kayıtlıdır; `10`-koltuklu ADAM madenci komitesinde **`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`** ayrılmış koltuk alır.
3. **Free Entry Madencileri ($\mathcal{M}_{\text{Free}}$, `0 KRISTA`, `BASE_NETWORK` Blok `1+` Daima Açık):** `MatchPoWLockRegistration` yalnız `0`-değerli (`IsZeroCoinPoWTransaction`) kayıtlar için korunur; adaptif `HashX11KVS` (`15–19` bit Mainnet, `12–16` bit Testnet, `8–12` bit Regtest, `20`-blok challenge tazeliği, `240`-blok kiralama, 150 tavan; `src/adam/adam_registration.cpp:55–129`) ile izinsiz katılır ve `10`-koltuklu komitede **`ADAM_MODELD_FREE_TRACK_QUOTA = 5`** kalıcı koltuk alır.

**Komite Boyutu ve Çift Yönlü Taşma:** `ElectDualTrackValidators` (`src/adam/adam_election.cpp:22–119`), `ADAM_MODELD_MINERS_COUNT = 10` koltuğu (`5` Coin-Lock + `5` Free Entry) birincil havuzlarda eksik koltuk kalması hâlinde çift yönlü taşmayla (`Coin-Lock <-> Free Entry`) `10` koltuğa tamamlar.

**KTIP-0016 Model D (`45 / 35 / 20`) Ödül Denklemleri ve KTIP-0015 `rewarddb` Mutabakatı.** Brüt blok sübvansiyonu $G(H)$ (Dönem 0'da `17.00 KRISTA`, her `259,200` blokta `-%2.15` azalım, günde `2,880` blok) içinden `H > 1` için durumsuz `240`-blokluk epok Temel Hazinesi $T_0(H) = \lfloor 0.07 \cdot G(H) \rfloor$ ayrıldıktan sonra Net Ödül Havuzu $S_{\text{net}}(H) = G(H) - T_0(H) = 0.93\,G(H)$ (`15.81000000 KRISTA`/blok) oluşur ve şu kesin tam sayı (`CAmount`) paylarına bölünür (`src/masternode-payments.cpp:469–630`):

$$R_{\text{passive}}(H) = \left\lfloor \frac{10 \cdot S_{\text{net}}(H)}{100} \right\rfloor, \quad
R_{\text{LLMQ}}(H) = \left\lfloor \frac{35 \cdot S_{\text{net}}(H)}{100} \right\rfloor, \quad
R_{\text{ADAM}}(H) = \left\lfloor \frac{35 \cdot S_{\text{net}}(H)}{100} \right\rfloor, \quad
R_{\text{prod}}(H) = S_{\text{net}}(H) - R_{\text{passive}} - R_{\text{LLMQ}} - R_{\text{ADAM}}$$

- **Masternode Payı (`%45.00`):** Pasif MN `%10.00` (`1.58100000 KRISTA`/blok, `4,553.28 KRISTA`/gün) `rewarddb` içine işlenir. Yalnızca-İmzacı LLMQ payı $M \ge 25$ kararlı durumda `%35.00` (`5.53350000 KRISTA`/blok, `15,936.48 KRISTA`/gün; $M < \text{MODEL\_D\_LLMQ\_RAMP\_MNS} = 25$ erken-MN geçişinde `%35 * max(1, M) / 25` ölçeklenir ve artan pay 1:1 ADAM havuzuna aktarılır), Mainnet `202+` / Testnet-Regtest `201+` bloklarında lag-1 `"KTLQ"` makbuzunda doğrulanmış $N_{\text{sig}}$ imzacı arasında `rewarddb` üzerinden eşit ($\lfloor R_{\text{LLMQ}} / N_{\text{sig}} \rfloor$, yani toplam `%35 / N`) bölüştürülür; imzalamayan LLMQ üyeleri `0` alır.
- **ADAM Madenci Komitesi (`%35.00`, `10` Koltuk):** `5.53350000 KRISTA`/blok (`15,936.48 KRISTA`/gün). Geçerli boş olmayan çözüm sunan her $i \in \{0,\dots,9\}$ koltuğu (`!vAdamSolutions[i].empty()`) eşit $\lfloor R_{\text{ADAM}} / 10 \rfloor = 0.035\,S_{\text{net}}$ (`0.55335000 KRISTA`/koltuk; `5` Coin-Lock = `%17.50` + `5` Free Entry = `%17.50`) kazanır ve payı `rewarddb`'ye tahakkuk eder.
- **Blok Üreticisi (`%20.00` + `%100` İşlem Ücretleri):** PoW bloğunda `%20.00` (`3.16200000 KRISTA` + ücretler) anında `vout[0]` içine eşleşen `rewarddb` boşaltımıyla birleşerek ödenir; PoS bloğunda ise Staker anında coinstake çıktısında **`%17.00` (`2.68770000 KRISTA` + `%100` ücretler)** alırken, imzalayan PoBLS Koordinatörüne **`%3.00` (`0.47430000 KRISTA`)** `rewarddb` üzerinde tahakkuk ettirilir (`src/masternode-payments.cpp:581–583`).
- **Sahipsiz Paylar & `rewarddb` (`KTIP-0015`):** Ödenmeyen LLMQ ve ADAM madenci artığı $U(H) = (R_{\text{LLMQ}} - \text{Paid}_{\text{LLMQ}}) + (R_{\text{ADAM}} - \text{Paid}_{\text{ADAM}})$, **`%50` anında sıfır-UTXO `OP_RETURN <"KTBRN">` yakımına** ve **`%50` Birikimli Hazineye (`rewarddb`)** gider. `BASE_NETWORK` (`H >= 1`) ile aktif olan `rewarddb`, alacakları Dönem 0 eşiği $\theta(H) = \max(0.01\text{ KRISTA}, \lfloor G(\max(2,H)) \cdot 21 / 85 \rfloor) = 4.20000000\text{ KRISTA}$'ya (`420,000,000` sat) ulaştığında veya `2,880`-blokluk (`24h`) hareketsizlikte ($\ge 0.0001\text{ KRISTA}$) 1-blok gecikmeli FIFO (`SelectFlushesForHeight(H)` $\leftarrow$ `ledger(H-1)`, blok başına en fazla `16` boşaltım) ile zincire öder; `< 0.0001 KRISTA` toz kalıntılar `259,200` blok (`90` gün) sonunda `OP_RETURN <"KTBRN">` yakımıyla budanır.

**Deterministik Zincir Üstü PoSe Durum Geçiş Operatörü (`src/evo/deterministicmns.cpp:797–985`).** Her aktif KTDIP3 Masternode $v \in \mathcal{M}_{\text{MN}}$ ve ceza puanı $P_H(v) \in [0, P_{\max}]$ için blok $H$'deki deterministik güncelleme şu kuralı izler:

$$P_{H}(v) = \begin{cases}
\min(P_{\max},\; P_{H-1}(v) + 5), & v = \text{ExpectedPrimaryCoord}(H) \land v \ne \text{SigningCoord}(H) \\
\max(0,\; P_{H-1}(v) - 5 \cdot \mathbb{I}_{\text{KTLQ}}(v) - 5 \cdot \mathbb{I}_{\text{Coord}}(v)), & \text{aksi hâlde}
\end{cases}$$

Burada $\mathbb{I}_{\text{KTLQ}}(v) = 1$ yalnızca $v$, $H-1$ bloğunun doğrulanmış lag-1 `"KTLQ"` makbuz imzacıları (`vVerifiedLlmqSigners`) arasında ise; $\mathbb{I}_{\text{Coord}}(v) = 1$ ise $v = \text{SigningCoord}(H)$ ise geçerlidir. LLMQ imza atmayan üyeler **`0` ceza** alır ve MN'ler `vAdamMiners` dışında tutulduğundan madenci komitesi ikameleri MN PoSe puanını asla etkilemez (`nPoseReviveCooldownBlocks = 120` Mainnet; `12` Testnet/Regtest).

**Tablo 4.** *KTIP-0016 Model D (`45 / 35 / 20`) Net Havuz Dağılımı (`93%` Net Pool = `15.81000000 KRISTA`/blok Dönem 0), `rewarddb` Mutabakatı ve PoSe Kuralları.*

| Rol / Katman | Net Havuz Oranı | Dönem 0 / Blok (`KRISTA`) | Dönem 0 / Gün (`2,880` blok) | Mutabakat ve PoSe Etkisi |
| :--- | :---: | :---: | :---: | :--- |
| **Pasif Masternode** (`4,200 KRISTA`) | `%10.00` | `1.58100000` | `4,553.28` | `rewarddb` (`4.20 KRISTA` eşik); yalnız MN çekilişi |
| **Yalnızca-İmzacı LLMQ Kurulu** (`4,200 KRISTA`) | `%35.00` (`%35 / N`) | `5.53350000` | `15,936.48` | `rewarddb`; `"KTLQ"` imzacılarına `-5` PoSe iyileşmesi, imzalamayana `0` ceza |
| **ADAM Madenci Komitesi (`10` Koltuk)** | `%35.00` (`%17,5` CL + `%17,5` Free) | `5.53350000` (`0.55335000`/koltuk) | `15,936.48` | `rewarddb` (`!vAdamSolutions[i].empty()`); MN dışlı (`0` PoSe) |
| **Blok Üreticisi — PoW** | `%20.00` + `%100` ücretler | `3.16200000` + ücretler | `9,106.56` + ücretler | Anında `vout[0]` (eşleşen flush katlanır); PoBLS Koord. `-5` PoSe |
| **Blok Üreticisi — PoS Staker** | `%17.00` + `%100` ücretler | `2.68770000` + ücretler | — | Anında coinstake çıktısı (`IsValidPoLSelfRenewal` uyumlu) |
| **Blok Üreticisi — PoS Koordinatör** | `%3.00` | `0.47430000` | — | `rewarddb`; aktif imzalayan Koord `-5` PoSe, kaçıran birincil `+5` PoSe |
| **Sahipsiz / Çözülmeyen Paylar** | `%50` Yakım / `%50` Hazine | Değişken | Değişken | Anında `OP_RETURN <"KTBRN">` yakımı + `rewarddb` Hazine |

---

### 4.2 Dört Aşamalı Zaman Aşımı Yükseltmesi ($\Delta t = 45\text{s} \rightarrow 60\text{s} \rightarrow 120\text{s}$)

Naif `M`-of-`N` sabit komite tasarımlarındaki kritik bir zafiyet (`R31-1`), seçilmiş birincil madencilerden $\ge N - T_0 + 1$ tanesinin eşzamanlı kaybolması durumunda (örneğin `10` koltukta `T_0 = 5` için $\ge 6$ madencinin ağ bölünmesi, veri merkezi kesintisi veya koordineli griefing ile düşmesi; tarihsel `15`-koltuklu düzende $\ge 8$) ortaya çıkar: dinamik kurtarma olmadan komite eşiğe ulaşamaz, zincir yüksekliği süresiz donar ve blok üretilmediği için kayıt süreleri (`240` / `2,880` blok) asla dolmaz.

KristaTech bunu yalnızca ebeveyn-çocuk geçen süresine $\Delta t = \text{block.nTime} - \text{pindexPrev->GetBlockTime()}$ bağlı, tamamen deterministik ve durumsuz dört aşamalı bir canlılık durum makinesiyle çözer (`src/consensus/adam_state_machine.h`, `src/consensus/params.h`, `src/adam/adam_election.cpp`, `KTIP-0010`, `KTIP-0016`):

1. **Aşama 0 — Olağan Birincil Pencere ($\Delta t < 45\text{s}$):** Seçilmiş birincil Aktif MN Koordinatörü münhasır blok öneri hakkına sahiptir, `vAdamMiners` kesin olarak `vExpectedMiners` ile eşleşmelidir (`10` koltuklu Model D komitesi: `5 Coin-Lock 250 KRISTA + 5 Free Entry 0 KRISTA`, çift yönlü taşmalı) ve `vAdamSolutions` taban eşiği $T_0$'ı sağlamalıdır (`nAdamThresholdModelD = 5` Mainnet ve Regtest; `3` Testnet).
2. **Aşama 1 — Yedek Koordinatör Devri ($\Delta t \ge 45\text{s}$):** `FALLBACK_COORDINATOR_TIMEOUT_SECS = 45` noktasında Koordinatör münhasırlığı `GetAdamFallbackCoordinatorCandidates` (`>= 2` Aktif MN varken yalnız Aktif MN'ler; `src/adam/adam_election.cpp:466–510`) ve `GetAdamFallbackCoordinatorForSlot` üzerinden `30s` PoBLS XOR-sıralı yedek slotlarda döner. Eşzamanlı olarak LLMQ düğümleri `QUORUM_EQUIVOCATION_GUARD_SECS = 25` ve `QUORUM_MIN_SLOT_SETTLE_SECS = 15` slot-hizalı görünüm değişimi (`ComputeQuorumProposalSlot`) uygular, zincir üstünde yerini kaptıran kaçırılmış birincil Koordinatöre **`+5` PoSe** cezası işler (`0` LLMQ imzalamayan cezası) ve reddedilen özetleri `rejectedBlocks` içinde izler.
3. **Aşama 2 — Sıralı Aynı-Hat Yedek Madenci Değişimi ($\Delta t \ge 60\text{s}$):** `COMMITTEE_FALLBACK_TIMEOUT_SECS = 60` anında başlayıp her `COMMITTEE_FALLBACK_SLOT_SECS = 30s` aralığında genişleyerek, iki madenci hattının her biri (`0: Coin-Lock`, `1: Free Entry`) için en fazla $n_{\text{slot}}(\Delta t)$ yanıt vermeyen birincil koltuk `vStandbyMiners` adaylarıyla değiştirilebilir (`ResolveAdamCommitteeForTime` / `ValidateAdamCommitteeForTime`, `src/adam/adam_election.cpp:303–464`):
   $$n_{\text{slot}}(\Delta t) = \left\lfloor \frac{\Delta t - 60}{30} \right\rfloor + 1, \qquad \text{trackStandbyIdx} < \text{nReplacedInTrack}[t] + n_{\text{slot}}(\Delta t)$$
   Değişimler **katı iki-hatlı korumaya** (`Coin-Lock -> Coin-Lock`, `Free Entry -> Free Entry`), hat içi kesin artan sıra indisine (`trackStandbyIdx > prevStandbyIdxInTrack[expectedTrack]`) ve geçerli boş olmayan çözüm taşıma zorunluluğuna uymak zorundadır. Dürüst birinciller `qblockprop` ikame karşıtı vetolar ($\Delta t \ge 60\text{s}$) ve `R35-1` `5s` birincil dışlama vetosu (`mapAdamSolutionFirstSeen >= 5s`, `src/net_processing.cpp:2853–2895`) ile korunurken (`1A` lag-1 `"KTLQ"` ihmal vetosu da $\Delta t < 90\text{s}$ iken `>= 5s` görülen $H-1$ paylarını korur), MN'ler `vAdamMiners` dışında kaldığından madenci koltuk değişimlerinden hiçbir PoSe cezası üretilmez.
4. **Aşama 3 — Zaman-Gevşemeli Yeter Çoğunluk Eşiği ($\Delta t \ge 120\text{s}$):** Ağ katılımı yedek değişimine karşın $T_0$ çözümünü toplayamayacak denli düşerse, `GetAdamEffectiveThreshold(H, \Delta t)` (`src/consensus/params.h:114–128`) $\Delta t = 120\text{s}$ itibarıyla her `60` saniyede (`THRESHOLD_RELAXATION_SLOT_SECS = 60`) eşiği `1` azaltır:
   $$T_{\text{eff}}(H, \Delta t) = \max\!\left(\min(T_0, T_{\min}),\; T_0 - \left(\left\lfloor \frac{\Delta t - 120}{60} \right\rfloor + 1\right)\right)$$
   Burada taban $T_{\min} = \texttt{ADAM\_MODELD\_MIN\_RELAXED\_THRESHOLD} = 3$ olup Mainnet ve Regtest'te ($T_0 = 5$) $\Delta t < 120\text{s}$ için `5`, $120 \le \Delta t < 180\text{s}$ için `4`, $\Delta t \ge 180\text{s}$ için `3` değerini alır (Testnet'te `T_0 = 3 = T_min`).

```
Algoritma 3: Konsensüs Komite İkamesi ve Eşik Değerlendirmesi (ValidateAdamCommitteeForTime, src/adam/adam_election.cpp:380–464)
Girdi : ebeveyn pindexPrev, yükseklik H, geçen süre Delta_t, block.vAdamMiners,
        block.vAdamSolutions, birincil vExpectedMiners, vStandbyMiners, CoinsView pView
Çıktı : Boole geçerli blok komite ve eşik denetimi

1.  Hesapla T_req <- GetAdamEffectiveThreshold(H, Delta_t)   // 5 -> 4 -> 3 (Main/Reg), 3 (Testnet)
2.  Eğer Delta_t < 60 ise:
      block.vAdamMiners == vExpectedMiners zorunlu kıl (ikame yasaktır)
3.  Aksi hâlde (Delta_t >= 60):
      n_slot <- floor((Delta_t - 60) / 30) + 1
      nReplacedInTrack[0..1] <- 0, prevStandbyIdxInTrack[0..1] <- -1 başlat
      seenKeys <- {} (tekrar eden pubkey yasak)
      Her koltuk i in 0 .. |vExpectedMiners| - 1 için:
        key <- block.vAdamMiners[i]; eğer !key.IsValid() veya key in seenKeys ise false döndür
        Eğer key == vExpectedMiners[i] ise devam et (birincil korundu)
        t_exp <- CoinLockKeys.count(vExpectedMiners[i]) ? 0 : 1   // 0:Coin-Lock, 1:Free Entry (MN hariç)
        t_act <- CoinLockKeys.count(key) ? 0 : 1
        Eğer t_act != t_exp ise false döndür                        // Hat izolasyonu ihlal edildi
        vStandbyMiners içinde standbyIdx bul & aynı-hat sırası trackStandbyIdx hesapla
        Eğer trackStandbyIdx <= prevStandbyIdxInTrack[t_exp] ise false döndür
        Eğer trackStandbyIdx >= nReplacedInTrack[t_exp] + n_slot ise false döndür
        Eğer block.vAdamSolutions[i].empty() ise false döndür       // Boş ikame yasak
        VerifyAdamSolution(..., key, block.vAdamSolutions[i], ..., i veya |vExpectedMiners|+globalIdx) doğrula
        prevStandbyIdxInTrack[t_exp] <- trackStandbyIdx; nReplacedInTrack[t_exp]++
4.  Beklenen/yedek indislerine karşı vAdamSolutions içinde >= T_req geçerli çözüm doğrula.
```

**Teorem 4 (Garantili Kilitlenme Kaçışı, Ayrık BFT Masternode Kesinliği ve Önyükleme Tekel Koruması).** *KTIP-0016 (`v2.4.0.0`) ve Algoritma 3 altında:*
1. *(Garantili Kilitlenme Kurtarması)* *MN-dışı madenci havuzunda en az $T_{\min} = 3$ ulaşılabilir madencinin aktif anahtar tuttuğu, $\ge 1$ Aktif MN'in Koordinatör imza yetkisini koruduğu ve LLMQ içinde $\ge \lfloor 2N/3 \rfloor + 1$ BFT üyesinin ulaşılabilir olduğu varsayıldığında, hiçbir çevrimdışı veya bölünmüş birincil madenci/koordinatör koalisyonu blok ilerleyişini yedek değişimi için sonlu $\Delta t \le 60 + 30(M - 1)$ ($M \le 10$) veya $T_{\min} = 3$ tabanına gevşemede $\Delta t \le 120 + 60(T_0 - T_{\min}) \le 180\text{s}$ ($T_0 = 5, T_{\min} = 3$) süresinin ötesinde durduramaz.*
2. *(Ayrık BFT Masternode Kesinliği ve Önyükleme Tekel Koruması)* *Katı rol ayrımı sayesinde `SelectAdamNodes` MN'leri `vAdamMiners` dışına çıkarsa dahi, `nHeight > nAdamQuorumEnforcementHeight` (`200` Mainnet) itibarıyla **kabul edilen her tekil Model D bloğu koşulsuz olarak hem bir `4,200 KRISTA` Aktif Masternode PoBLS Koordinatör imzası (`vAdamCoordinatorSig`) hem de $\lfloor 2N/3 \rfloor + 1$ (`4-of-5`..`11-of-15`) BFT Masternode LLMQ BLS12-381 sertifikası (`vQuorumSig`) içerir** — üstelik `< 5` MN bulunan erken önyükleme döneminde `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` sınırı Coin-Lock madencilerinin gerçek MN'ler veya Free Entry madencileri olmaksızın `4-of-5` kurul eşiğini tek başına ele geçirmesini önler.*

*İspat Taslağı.* `vStandbyMiners`, `Coin-Lock` (`0`) ve `Free Entry` (`1`) hatları için deterministik sıralanmış tüm uygun MN-dışı adayları içerdiğinden $\Delta t = 60\text{s}$ anından itibaren her `30s` slotu havuz tükenene dek bir ek aynı-hat yedeği açar; böylece `10` birincilin tamamı çökse dahi $M = 10$ koltuk sonlu sürede yenilenir. Tüm madenci havuzlarında $T_0 = 5$'ten az çevrimiçi düğüm kalsa bile `GetAdamEffectiveThreshold` $\Delta t = 120\text{s}$ anında eşiği $4$'e ve $\Delta t = 180\text{s}$ anında $T_{\min} = 3$'e indirir; eşzamanlı olarak $\Delta t \ge 45\text{s}$ itibarıyla `GetAdamFallbackCoordinatorCandidates` diğer Aktif MN'leri `30s` slotlarda döndürür (**1**). Sav (2) için `CheckAdamBlockConsensus` (`src/validation_adam.cpp:234–285`) `masternodeKeys` boş olmadığı sürece `signingCoordinator`'ı `masternodeKeys` (ve `>= 2` MN'li devirde MN-dışı olmayan adaylar) ile sınırlar, `CheckAdamBlockLlmqRules` (`src/validation_adam.cpp:66–104`) ise `floor(2N/3)+1` `vQuorumSig` doğrulamasını koşulsuz uygular. Erken önyüklemede (`< 5` MN) `ElectQuorumMembers` (`src/llmq.cpp:786–813`) yedek Coin-Lock sayısını `LLMQ_FALLBACK_COIN_LOCK_CAP = 2 < 4` ile sınırlandırır; dolayısıyla Coin-Lock adayları yalnız başlarına `4-of-5` LLMQ eşiğini dolduramaz (**2**). $\blacksquare$

**Teorem 5 (İki-Hat İzolasyon Değişmezliği ve Eşdeğerliksiz Slot Görünüm Değişimi).** *Birden fazla yedek rotasyonu boyunca aşırı $\Delta t \ge 60\text{s}$ gecikmeleri altında dahi Model D madenci komitesinin iki-hatlı oranları (`5` Coin-Lock : `5` Free Entry; eksik havuzda birincil taşma vektöründeki `(n_CL, 10 - n_CL)` dağılımı) her blokta kesin değişmez kalırken, LLMQ kesinliği bölünmüş beyin Koordinatör geçişini önler.*

*İspat Taslağı.* Algoritma 3 (`src/adam/adam_election.cpp:434–438`) `vExpectedMiners[i]` yerine yalnızca `getValidatorTrack(ikame) == getValidatorTrack(birincil)` (`t_act == t_exp`, `0: Coin-Lock`, `1: Free Entry`) ve benzersiz pubkey (`seenKeys`) sağlandığında değişime izin verir; böylece tam veya kısmi yedeklenmiş her `0..9` koltuk vektöründe `(5, 5)` (veya birincil taşma paylaşımı) sayıları kesin korunur. Eşzamanlı olarak `AllowQuorumSignature` (`src/llmq.cpp:1058–1203`), `QUORUM_EQUIVOCATION_GUARD_SECS = 25s`, `QUORUM_MIN_SLOT_SETTLE_SECS = 15s` ve `QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90s` altında `ComputeQuorumProposalSlot` hesaplayarak aynı veya rakip Koordinatörün erken eşdeğerlik girişimlerini reddeder ve eşik paylar veya `mapBlockIndex` üyeliği oluştuğunda (`rejectedBlocks`) imzacıları terk edilen dallardan kilitler. $\blacksquare$

**Teorem 6 (`45/35/20` Teşvik Uyumluluğu, `-5/+5/0` PoSe Sağlamlığı ve `rewarddb` L-1 Parasal Korunumu).** *KTIP-0016 (`45/35/20`) ve KTIP-0015 (`rewarddb`) altında:*
1. *(Sıfır Sansür Kazancı)* *Hiçbir PoBLS Koordinatörü veya blok üreticisi, geçerli bir `vAdamSolutions[i]` çözümünü veya bir $H-1$ `"KTLQ"` imzacı payını hariç tutarak kendi ödülünü, Pasif MN payını veya diğer koltukların payını artıramaz ($\Delta R_{\text{prod}} = \Delta R_{\text{passive}} = \Delta R_{\text{seat}} = 0$); üstelik $\ge 5\text{s}$ görülmüş birincil çözümün veya ($\Delta t < 90\text{s}$ iken) $\ge 5\text{s}$ görülmüş $H-1$ `"KTLQ"` payının ihmali LLMQ `qblockprop` vetosunu tetikler.*
2. *(Adil ve Sybil-Korumalı PoSe)* *Aktif imzalayan Koordinatör ve doğrulanmış `"KTLQ"` imzacıları `-5` PoSe iyileşmesi alırken yalnızca zincir üstünde yerini yedek koordinatöre kaptıran birincil Koordinatör `+5` ceza alır; ağ gecikmesi nedeniyle `Q(N)` eşiği dolduktan sonra imzası dışarıda kalan LLMQ üyeleri (`0` ceza) ve `vAdamMiners` yedek değişimleri MN'lere haksız ceza doğurmaz.*
3. *(Parasal Korunum ve Açlıksız FIFO)* *Tüm $0 \dots H$ yükseklikleri boyunca `rewarddb` ertelenmiş yerleşimi 1 satoshi sapmasız biçimde $\text{nMoneySupply}(H) + \text{TotalAccrued}(H) + \text{PendingEpochTreasury}(H) + \sum_{i=0}^{H}\text{ProtocolBurns}(i) \equiv \sum_{i=0}^{H} G(i)$ özdeşliğini korur.*

*İspat Taslağı.* Sav (1) için `ComputeModelDValidatorSeatPayments` ve `ComputeModelDLlmqPayments` (`src/masternode-payments.cpp:227–258, 309–580`) her çözülen madenci koltuğunu sabit $\lfloor R_{\text{ADAM}}/10 \rfloor$ tutarıyla sınırlar ve kalan tüm $U(H)$ tutarını `%50` `OP_RETURN <"KTBRN">` yakımı + `%50` `rewarddb` Hazinesine yönlendirir; `vExpectedMiners` veya `"KTLQ"` alt kümesinin küçültülmesi üreticiye veya diğer koltuklara tek bir satoshi aktarmaz, buna karşın `src/net_processing.cpp:2853–2942` içinde `R35-1` (`>= 5s`) ve `1A` (`>= 5s`, $\Delta t < 90\text{s}$) kontrolleri dürüst `qblockprop` imzalarını engeller (**1**). Sav (2) doğrudan `src/evo/deterministicmns.cpp:797–985` durum geçişinden çıkar: `ApplyPoSePunishment(..., 5, ...)` yalnız `missedPrimaryCoordKey` üzerinde çağrılırken `vVerifiedLlmqSigners` ve `signingCoordKey` `-5` iyileşme alır (**2**). Sav (3) için `SelectFlushesForHeight(H)` tamamen `ledger(H-1)` üzerinden `nFirstCreditHeight ASC` FIFO sırasıyla (blok başı en fazla `16` boşaltım, `4.20000000 KRISTA` Dönem 0 eşiği veya `2,880`-blok hareketsizlik, `259,200`-blok toz yakımı) çalışır ve `ConnectBlock` içindeki `GetExpectedBlockMintLimit` + `CommitBlock` atomik yazımı `L-1` korunumunu 128-bit aritmetikle doğrular (**3**). $\blacksquare$

**Tablo 5.** *Model D (`v2.4.0.0` / `71011`) Altında Dört Aşamalı Canlılık Yükseltme Zaman Çizelgesi.*

| Aşama | Geçen Süre ($\Delta t$) | Etkin Protokol Kuralı | Madenci Eşiği $T_{\text{eff}}$ (Ana Ağ/Regtest) | Suistimal Karşıtı / Adalet ve PoSe Güvencesi |
| :---: | :---: | :--- | :---: | :--- |
| **0** | `< 45s` | Birincil MN Koordinatör münhasır; `10`-koltuk (`5` CL + `5` Free) birincil komite değişmez | `5`/`10` (`Testnet: 3/10`) | `R35-1 5s` birincil çözüm ve `1A 5s` `"KTLQ"` ihmal vetosu; PoSe `-5` iyileşme |
| **1** | `>= 45s` | PoBLS XOR-sıralı MN-öncelikli yedek Koordinatör rotasyonu (`30s` slotlar) | `5`/`10` (`Testnet: 3/10`) | `25s` eşdeğerlik koruması, `15s` min slot, `90s` kilit; kaçıran birincil Koord için `+5` PoSe |
| **2** | `>= 60s` | İki madenci hattında sıralı aynı-hat yedek değişimi (`30s` başı `+1`/hat) | `5`/`10` (`Testnet: 3/10`) | Katı `CL->CL` & `Free->Free` ve artan sıra; `qblockprop` vetosu; MN'lere `0` komite PoSe |
| **3** | `>= 120s` | Tabana ($T_{\min} = 3$) dek zaman-gevşemeli yeter çoğunluk (`60s` başı `-1`) | $\max(3, 5 - \lfloor\frac{\Delta t-120}{60}\rfloor - 1)$ (`120s: 4`, `180s+: 3`) | Zorunlu `2/3` BFT MN LLMQ (`4/5`..`11/15`) + MN PoBLS Koord kesinliği; `<5` MN'de `CL cap = 2` |

---

## 5. Senkronizasyon-Bağımsız Determinizm (`SEC-12`, `C-2`, `R34-2`) ve Doğrulama

### 5.1 IBD, Çatallar ve `-txindex=0` Genelinde Senkronizasyon-Güvenli Komite Doğrulaması

Önceki P2P tasarımları, eşzamanlanan düğümler eksik `mnodeman` bellek tabloları tuttuğunda (`SEC-12`) veya başlık-öncelikli senkronizasyon sırasında uca bağlı MN havuz eşiklerini denetlediğinde (`R34-2`) sessiz konsensüs kayması yaşayabiliyordu: IBD sırasında tarihsel blok başlıklarını doğrularken canlı cüzdan/uç `evodb` durumunu sınamak, dürüst eşlere yanlış `Misbehaving(100)` yasaklamaları verilmesine yol açabilirdi.

KristaTech `v2.4.0.0` (`PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`) senkronizasyon sapmasını dört deterministik güvenceyle kökten kaldırır:
1. **`%100` Zincir İçi `KTDIP3` `evodb` ve `rewarddb` Durumu:** Eski P2P ping tabloları (`mnodeman`, `mnpingstate_v3`) `71001`'de tamamen kaldırıldı. Her yeter çoğunluk (`ElectQuorumMembers`), komite (`SelectAdamNodes`), ödeme (`EvaluateBlockModelDSplits`) ve ertelenmiş boşaltım (`SelectFlushesForHeight`) deterministik olarak kesinleşmiş blok düzeyi `evodb` anlık görüntülerinden (`deterministicMNManager->GetListForBlock(pindexPrev)`), `rewarddb(H-1)` durumundan ve `pView` UTXO görünümlerinden hesaplanır.
2. **Tohum-Öncesi Anlık Görüntü (`C-2`, `src/llmq.cpp:605–689`):** Blok bazlı LLMQ rotasyonu Mainnet ve Testnet'te `nHeight >= 200` (`Regtest`'te `nHeight >= 800`) itibarıyla etkinleşir; Mainnet'te `quorumEpochInterval = 100`, Testnet/Regtest'te `10` olmak üzere `seedHeight = (nHeight / quorumEpochInterval) * quorumEpochInterval - 1` seçilir. `ElectQuorumMembers`, `pindexPrev` DIP3 Masternode'larını **`seedHeight - 1`** (`snapHeight`) noktasındaki değişmez `evodb` anlık görüntüsüyle kesiştirip (`seed`, `collateralOutpoint`, `proTxHash`) üzerinden sıralar; böylece son blok kurul öğütmesi tamamen engellenir.
3. **Başlık ve Çevrimdışı Senkronizasyon Ayrımı (`R34-2`, `src/validation_adam.cpp:66–105, 170–365, 385–480`):** Başlık doğrulamasında `ContextualCheckAdamBlockHeader`, `fOfflineHeaderSync` (`IsInitialBlockDownload() || fReindex || fVerifyingBlocks || (pindexBestHeader && chainActive.Height() + 6 < pindexBestHeader->nHeight)`) veya `!fHasDip3HeaderList` durumunda uç-bağımlı `SelectAdamNodes` / `GetActiveQuorum` kontrollerini atlayıp kendi kendine yeterli kriptografik BLS doğrulaması (`VerifySelfContainedBLSSignedData`) uygular; tam blok doğrulamasında ise `CheckAdamBlockLlmqRules` ve `CheckAdamBlockConsensus`, yerel `evodb` listesi senkronize değilken (`!fHasDip3List || fBlockOfflineSync`) `DoS(100)` eş yasaklarını baskılar ve kendi kendine yeterli BLS/PoW doğrulaması yürütür.
4. **Çatal-Güvenli UTXO Araması (`ResolveCoinOnBranch`, `src/kernel.cpp:317–457`):** `PoL` ağırlık çıkarımı (`CalculateMPAWeight`), `prevout` yüksekliklerini doğrudan `pindexPrev` + dal `pView` (ve gerekirse geri alma verisi) boyunca çözerek budanmış veya `-txindex=0` çalışan düğümlerde güvenle işler.

**Teorem 7 (Senkronizasyon-Bağımsız Reorg Determinizmi ve IBD Yasak Bağışıklığı).** *$H$ yüksekliğinde tarihsel veya rakip bir çatal dalını doğrulayan herhangi iki tam veya senkronize olan düğüm için: (i) her `10`-koltuklu komite üyelik listesi, `4-of-5..11-of-15` LLMQ yeter çoğunluk kümesi, MPA `PoL` ağırlık çarpanı $W_{\text{PoL}}$, gevşetilmiş eşik $T_{\text{eff}}(H, \Delta t)$ ve `rewarddb` `vFlushes` boşaltım listesi P2P bağlantı topolojisinden, `-txindex` yapılandırmasından veya yerel çalışma süresinden bağımsız olarak bit-birebir özdeş hesaplanır; ve (ii) durum dışı geçerli başlıkları veya blokları doğrulayan hiçbir IBD düğümü `R34-2` altında yanlış `Misbehaving(100)` eş bağlantısı kesmesi tetiklemez.*

*İspat Taslağı.* `KTDIP3` listeleri (`evodb`), kayıt çıktıları (`GetAdamMinerPool(H - 1, pView)`), `rewarddb` `ledger(H - 1)` kayıtları, `v2StakeModifier` (`src/chain.cpp`) ve CLTV/CSV fonlama yükseklikleri (`ResolveCoinOnBranch`) münhasıran kesinleşmiş ata zincir durumuna ve bloğun ebeveyn görünümüne `pView` dayandığından (duvar saati P2P varış zamanına veya `-txindex` veritabanlarına sıfır bağımlılık), özdeş ata zincirleri tüm doğrulayıcılarda zorunlu olarak özdeş komite/yeter çoğunluk/ağırlık/ödeme çıktıları doğurur (**i**). `fOfflineHeaderSync` veya `!fHasDip3HeaderList` / `!fHasDip3List` koşullarında `ContextualCheckAdamBlockHeader`, `CheckAdamBlockLlmqRules` (`src/validation_adam.cpp:87`) ve `CheckAdamBlockConsensus` (`src/validation_adam.cpp:198, 286–365`) yalnızca kendi kendine yeterli kriptografik tutarlılığı sınar ve bağlı/senkronize tam liste olmadan `DoS(100)` eş cezası kesmez (**ii**). $\blacksquare$

### 5.2 Otomatik Konsensüs Doğrulama Kapsamı

Tüm 3-epoklu `UpgradeIndex` geçişleri, MPA ağırlık yolları, canlı `PoL` öz-yenileme sınırları, KTIP-0016 `45/35/20` dağıtımı, `bad-txns-powlock-deprecated` reddi, KTIP-0015 `rewarddb` muhasebesi, `-5/+5/0` PoSe ve `45s -> 60s -> 120s` canlılık kurtarma durum makinesi Tablo 6'da özetlenen KristaTech'in C++ Boost birim ve Regtest Python işlevsel test takımlarında sürekli sınanmaktadır (`doc/MPA_Consensus_TR.md` §6).

**Tablo 6.** *Otomatik Birim ve İşlevsel Konsensüs Test Eşlemesi (`src/test/`, `test/functional/consensus_pombl.py`).*

| Doğrulama Paketi | Kapsam / Yürütme Katmanı | Doğrulanan Konsensüs Davranışları | Önlenen Hedef Tehdit |
| :--- | :--- | :--- | :--- |
| **`mpa_tests` (`test_kristatech`)** | `src/test/mpa_tests.cpp` | `PoS` (`1.0x`), `PoL` (`1.0x..3.0x`), `pol_self_renewal_coinstake_test`, `modeld_adam_validator_split_and_tier_payout_test` (`45/35/20`, `bad-txns-powlock-deprecated`), `pos_coordinator_share_and_fees_test` (`%17 + %3`), `llmq_signer_only_payout_and_pose_test`, `hardening_v4_quorum_threshold_equivocation_and_standby_pose_test` (`-5/+5/0` PoSe), `llmq_livelock_recovery_and_slot_sync_test`, `utxo_hygiene_burn_coalesce_epoch_treasury_test` | Stake bölme, erken kilit çözme, `10 KRISTA` PoW-Lock kaçağı, `vQuorumSig` şişmesi, eşdeğerlik, yakım harcama |
| **`adam_tests` & `consensus_chaos_tests`** | `src/test/adam_tests.cpp`, `src/test/consensus_chaos_tests.cpp` | `SelectAdamNodes` MN dışlama (`10` koltuk `5 CL + 5 Free`), `LLMQ_FALLBACK_COIN_LOCK_CAP = 2`, `1A` `90s` `"KTLQ"` baypas, `GetAdamEffectiveThreshold` (`5 -> 4 -> 3`), `HasStakeMinAgeOrDepth` (`#602+`) | Komite kilitlenmesi, erken MN tekelleşmesi, `"KTLQ"` sansürü |
| **`rewardledger_tests` & `network_upgrades_tests`** | `src/test/rewardledger_tests.cpp`, `src/test/upgrades_tests.cpp` | `3`-epoklu `UpgradeIndex` (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`), `4.20 KRISTA` eşik, `2,880`-blok hareketsizlik, `259,200`-blok toz yakımı, `L-1` korunum | Yükseltme sürüklenmesi, UTXO toz şişmesi, ödeme açlığı |
| **`consensus_pombl.py`** | `test/functional/consensus_pombl.py` (Regtest) | `UPGRADE_MODELD` (`200`) öncesi/sonrası, `< 12` sürümünde `bad-version` reddi, Sürüm `12` kabulü, yakım oluşturma ve harcama reddi | Eski sürüm düşürme ve harcanamaz yakım çıktısı UTXO tekrarı |

---

## 6. Tasarım Ödünleşimleri, Gelecek Araştırmalar ve Sonuç

**Tasarım Ödünleşimleri.** KristaTech `v2.4.0.0` içinde `3`-epoklu MPA, `45/35/20` rol ayrımı ve çok aşamalı canlılık mekanizmasını üç şeffaf mühendislik ödünleşimi belirler:
1. **Sabit `15s` Çift Öncelik Penceresi ve Ağ RTT'si:** `2,500ms` dönüşümlü slot penceresi (En İyi Çekirdek PoS taraması `256` + `800ms` `ThreadPoSCoordAuction` ile eşleşen ve `BASE_NETWORK` altında BIP-152 v2 `wtxid` kompakt blokları ile BIP-324 v2 şifreli aktarımıyla hızlanan kompakt blok yayılımının) `< 2.5s` gecikmeye sahip olduğu varsayımıyla kronik PoW-PoS açlığını önler; şiddetli WAN bölünmelerinde (`> 2.5s` gecikme) her iki motor `2.5s` sonunda canlılıktan ödün vermeden açık slot rekabetine geri döner.
2. **Katı Rol Ayrımı ile $T_{\min} = 3$ Madenci Gevşetmesi ($\Delta t \ge 120\text{s}$):** KTIP-0016'da Masternode'ları `vAdamMiners` dışına çıkarıp madenci eşiğini `10` koltukta `5 -> 3` tabanına indirmek, madenci komitesi canlılığını tek tek madenci düğüm kesintilerinden yalıtırken Bizans çatal güvenliğini doğrudan zorunlu `2/3` BFT LLMQ (`4-of-5`..`11-of-15`) + MN PoBLS Koordinatörü katmanına bağlar (`< 5` MN'de `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` korumasıyla).
3. **`10 KRISTA PoW-Lock` ve Gönüllü `PoB/PoM` Kaldırılması + `rewarddb` Ertelemesi:** `PoB 6.0x`, `PoM 1.25x` (`71001`) ve `10 KRISTA PoW-Lock` (`71009`) katmanlarının kaldırılması zorluk/kayıt karmaşıklığını ve ara Sybil arbitrajını kapatırken, KTIP-0015 `rewarddb` (`4.20 KRISTA` eşik, `<= 16` boşaltım/blok; `M < 25` erken-MN LLMQ ölçeklemesi dahil) `chainstate` üzerindeki yıllık UTXO büyümesini `%85–90` azaltır ve sahipsiz payların `%50`'sini anında sıfır-UTXO `OP_RETURN <"KTBRN">` yakımıyla deflasyona dönüştürür.

**Sonuç.** KristaTech `v2.4.0.0` (`PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`), birleştirilmiş **3 epoklu `UpgradeIndex` durum makinesini** (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`), saf **PoS (`1.0x`)** ve saklama-korumalı **canlı öz-yenilemeli PoL (`1.0x..3.0x`)** katmanlarını, En İyi Çekirdek taraması ve `ThreadPoSCoordAuction` destekli dönüşümlü Çift Madenciliği, birleşik `DGW3` zorluk ayarını, `ActiveProposalGuard` yerel karşılıklı dışlamayı, KTIP-0016 katı **3 katmanlı rol ayrımı ile `45/35/20` dağıtımını**, KTIP-0013 güvensiz paylaşımlı masternode'ları (`OP_CTV`, `MuSig2`, `shmnoffer 71011`), KTIP-0015 **`rewarddb` deterministik muhasebesini**, `-5 / +5 / 0` **PoSe** kurallarını, kompakt O(1) `0x02` BLS12-381 kurullarını, BIP-141/144/341 SegWit/Taproot desteğini ve sıkı sıralı `45s / 60s / 120s` dört aşamalı canlılık durum makinesini sıfır zincir sıfırlamayla birleştirerek Hiçbir-Şey-Riskte-Değil ikilemesini, hedef-sarma istismarlarını, yerel öz-çatallanmayı, IBD yasak fırtınalarını, UTXO toz şişmesini ve ilişkili doğrulayıcı komite kilitlenmelerini eşzamanlı olarak etkisiz kılmakta—ve onaylanan her Model D bloğunda `2/3` BFT Masternode kesinliğini koşulsuz korumaktadır.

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
[13] KristaTech Core Contributors, *KTIP-0003: PoMPA Weight & Dual Mining*, *KTIP-0006: Model D Network Upgrade*, *KTIP-0010: On-Chain Masternode Activity, Standby Handover & Time-Relaxed Quorums*, *KTIP-0015: Deterministic Accrued Reward Ledger (`rewarddb`)* ve *KTIP-0016: Architectural Simplification & Strict 3-Tier Role Separation*, 2026.  
[14] KristaTech Core Contributors, *MPA Konsensüs Şartnamesi (`doc/MPA_Consensus_TR.md`)* ve `src/{kernel,chain,pow,miner,llmq,main,validation_adam,masternode-payments}.cpp`, `src/adam/{adam_election,adam_registration}.cpp`, `src/evo/{deterministicmns,rewardledger}.cpp`, `src/consensus/{params.h,upgrades.cpp,adam_state_machine.h,tx_verify.cpp}` (`v2.4.0.0`, `PROTOCOL_VERSION = 71011`), 2026.
