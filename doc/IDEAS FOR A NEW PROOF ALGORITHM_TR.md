**YENİ BİR KANIT ALGORİTMASI İÇİN FİKİRLER**

> **Sürüm Hizalaması (`v2.4.0.0` / `PROTOCOL_VERSION = 71011`):** Başlangıçta KristaTech'in Çoklu Kanıt Algoritması (MPA) ve ADAM işbirlikçi konsensüsünün kavramsal taslağı olarak kaleme alınan bu belge, üretim `v2.4.0.0` (`PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`, `SHMN_OFFER_PROTO_VERSION = 71011`; genesis hash, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` değişmemiştir) kurallarıyla hizalanmıştır: birleştirilmiş **3 epoklu** yükseltmeler (`Consensus::BASE_NETWORK` @ `0`, `Consensus::UPGRADE_MODELD` @ `200`, `Consensus::UPGRADE_TESTDUMMY`), aktif **`PoS + canlı kendi kendini yenileyen PoL (1x–3x)`** staking çekirdeği (`CalculateMPAWeight`), `STAKE_SCAN_BATCH_SIZE = 256` / `ThreadPoSCoordAuction` (`800 ms`, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2.500 ms`), sıkı **KTIP-0016 3 katmanlı rol ayrımı** (`0 -> 250 -> 4.200 KRISTA`, `10` koltuklu MN-dışı ADAM komitesi = `5` Coin-Lock + `5` Ücretsiz Katılım, `10 KRISTA` PoW-Lock'un `bad-txns-powlock-deprecated` ile kaldırılması), **`%45 / %35 / %20` Model D** net bölüşümü (`M < 25` LLMQ ölçeklemesi dahil), KTIP-0013 güvensiz paylaşımlı masternode'lar (`OP_CTV`, `MuSig2`, `shmnoffer 71011`) ve **KTIP-0015 `rewarddb`** tahakkuk mutabakatı.

**Mevcut kanıt konseptleri:**

1) Proof of Work (PoW)  
2) Proof of Stake (PoS)  
3) Proof of Content (PoC)  
4) Proof of Storage (PoSt veya benzeri)  
5) Proof of Burn (PoB)  
6) Proof of Service (PoSE)

**Kullanılabilecek yeni kanıt konseptleri:**

1) Proof of Full Node (PoFN): Bu aslında PoSE tarafından sağlanmakta ve gereksinim duyulmaktadır, ancak yine de yeni bir kanıt / çoklu kanıt (multi-proof) konsepti için temel olarak kullanılabilir.  
     
2) Proof of Many Transactions (PoMT): Bu konsept, kullanıcının belirli sayıda işlem yaptığının veya belki de belirli sayıda işlemde belirli miktarda coin transfer ettiğinin bir kanıtını arar. İşlem özelliklerine göre başka kriterler de belirlenebilir.  
     
**Multi-Proof-Algorithm (MPA) Madencilik Sistemleri:**

1) **Aktif Üretim MPA Çekirdeği (`UPGRADE_MODELD` @ `200` altında `PoS + canlı kendi kendini yenileyen PoL`):** Üretim konsensüs sistemi, Proof of Stake (PoS) konseptini taban çizgisi (`nStakeMinDepthV2 = 600` onay Mainnet -> Blok 2 ilk coinbase'den PoS `#602+` blokta canlı, Testnet `30`, Regtest `2`; Time Protocol v2 `15` saniyelik slotlar; `ADAM_SLOT_PRIORITY_WINDOW_MS = 2.500 ms`; `v2.4.0.0` `STAKE_SCAN_BATCH_SIZE = 256` ve `ThreadPoSCoordAuction` `800 ms`) olarak kullanır ve bir blok staking kernel'inin konsensüs ağırlığını belirlemek için Proof-of-Lock (PoL) katmanını ekler. Toplam staking ağırlığı, `src/kernel.cpp` içindeki `CalculateMPAWeight()` aracılığıyla dinamik olarak hesaplanır (`MPA_WEIGHT_POL` -> `MPA_WEIGHT_POS`, `BASE_NETWORK` altında `nHeight > 0` itibaren tohumlanır):
   
   - **Proof of Stake (PoS - Taban Çizgisi):**
     
     $$W_{\text{PoS}} = \text{Amount}$$
     
     Standart staking UTXO'larının `1.0x` temel ağırlık çarpanıdır.
     
   - **Proof of Lock (PoL - Canlı Kendi Kendini Yenileyen):**
     `UPGRADE_MODELD` (`nHeight >= 200`) altında, en fazla $L_{\text{MAX}}$ olacak şekilde kalan $L$ blok süresince mutlak (`OP_CHECKLOCKTIMEVERIFY`) veya göreceli (`OP_CHECKSEQUENCEVERIFY`) zaman kilitleri (timelock) kullanılarak kilitlenen UTXO'lar için geçerlidir:
     
     $$W_{\text{PoL}} = \text{Amount} \times \left(1 + \gamma \cdot \min\left(\frac{L}{L_{\text{MAX}}}, 1.0\right)\right)$$
     
     Burada $\gamma = 2.0$ (`3.0x` kata kadar ağırlık bonusu verir) ve $L_{\text{MAX}} = 50.000$ bloktur. Standart `TX_CLTV_TIMELOCK` çıktıları da kilit süresinin dolmasını beklemeden kilit koruyan canlı yenileme (`IsValidPoLSelfRenewal`, `BASE_NETWORK` altında kalıcı olarak aktiftir) aracılığıyla `vin.size() == 1` ve `vout[1]` aynı kilit yüksekliği ile sahip anahtar hash'ini koruyacak (`>= prevout.nValue`) şekilde canlı staking yapabilir.

   - **Tarihsel Olarak Emekliye Ayrılan Staking Çarpanları *(`v2.0.0.1` / `PROTOCOL_VERSION = 71001` ile Kaldırıldı)*:**
     İlk MPA prototiplerinde ek olarak test edilen gönüllü `PoB` (`6.0x`) ve `PoM` (`1.25x`) çekirdek çarpanları `v2.0.0.1` (`71001`) ile `CalculateMPAWeight()` içinden çıkarılmıştır:
     - *Proof of Burn (PoB - Tarihsel):* Kayıtlı bir yakım adresine gönderilen coin'ler daha önce $W_{\text{PoB}} = \text{Amount} + \min(\text{BurnWeight}_{\text{aktif}}, \text{Amount} \times \beta)$ formülüyle azalıyordu ($\beta = 5.0$, $T_{\text{MAX}}$ `nBurnDecayBlocks = 500.000` Mainnet / `10.000` Testnet/Regtest). Güncel `v2.4.0.0` (`BASE_NETWORK`) sürümünde protokol düzeyindeki arz deflasyonu bunun yerine doğrudan `nMoneySupply` tutarından düşülen ve **sıfır** kişisel staking ağırlığı veren sıfır-UTXO `OP_RETURN <"KTBRN">` yakımlarını (talep edilmemiş LLMQ/madenci yuvalarının `%50`'si) kullanır.
     - *Proof of Masternode (PoM - Tarihsel):* Aktif Masternode'ların staking ağırlığı daha önce $W_{\text{PoM}} = C \times (1 + \alpha \cdot \min(t_{\text{active}} / T_{\text{MAX}}, 1.0))$ ile ölçekleniyordu (eski `UPGRADE_FAIRNESS` altında $\alpha = 0.25$ — `v2.3.1.0`'da `Consensus::UpgradeIndex` içinden kaldırılmıştır; $T_{\text{MAX}}$ `nMasternodeUptimeLimit = 100.000` Mainnet / `10.000` Testnet/Regtest). Aktif `4.200 KRISTA` KTDIP3 Masternode'ları artık yalnızca Model D'nin `%45` MN payı (`%10` Pasif MN + `%35` Yalnızca İmzacı LLMQ) ve `rewarddb` üzerindeki `%3` PoS Koordinatör payı üzerinden gelir elde eder.

2) **LLMQ Quorum Signatures (Dinamik `5 -> 9 -> 11 -> 15` BFT BLS12-381):**
   Konsensüs, `4.200 KRISTA` teminatlı KTDIP3 Masternode'ları üzerinde (`evodb`, `BASE_NETWORK` altında Blok `1`'den itibaren kalıcı olarak aktiftir) **BLS12-381** kompakt birleştirilmiş imza mimarisini (`FORMAT_COMPACT_AGG_BLS = 0x02` düz `99B` sertifikalar veya `< 5` MN bootstrap yedeğinde Coin-Lock yedek koltuklarını `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` ile sınırlayan `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03`) kullanan deterministik dinamik Uzun Ömürlü Masternode Quorum'undan (LLMQ) yararlanır. Dinamik komite boyutu $N$, aktif Masternode sayısına göre `GetTargetQuorumSize` ile `5`, `9`, `11` veya `15` üyeye ölçeklenir ve `UPGRADE_MODELD` (Mainnet, Testnet ve Regtest üzerinde yükseklik `200`; `nAdamQuorumEnforcementHeight = 200`) etkinleştiğinde `v12` blok başlıkları `llmq::GetQuorumThreshold(N)` ile katı dinamik $\lfloor 2N/3 \rfloor + 1$ BFT süper-çoğunluğunu (**`4-of-5`**, **`7-of-9`**, **`8-of-11`** veya **`11-of-15`**) zorunlu kılan `vQuorumSig` alanını taşır. 1 blok gecikmeli `"KTLQ"` quorum makbuzları Mainnet'te **`202+`** (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`), Testnet/Regtest'te **`201+`** (`UPGRADE_MODELD + 1`, `IsModelDActive(nHeight - 1)`) yüksekliğinde devreye girer ve net ödül havuzunun $M \ge 25$ kararlı durumda `%35`'ını (`M < 25` erken-MN geçişinde `%35 * max(1, M) / 25`, artan pay birebir ADAM'a aktarılır) yalnızca doğrulanmış `"KTLQ"` imzacılarına (`rewarddb` içinde her birine `%35 / N`) yönlendirirken `-5` PoSe ceza iyileştirmesi uygular (LLMQ imzalamayanlara `0` ceza).

**Genel Prosedür/Yaklaşım (ADAM + MPA, `v2.4.0.0` / KTIP-0016)**

1) **Sıkı 3 Katmanlı Rol Ayrımı (`0 -> 250 -> 4.200 KRISTA`):** `SelectAdamNodes`, `masternodeKeys` (`4.200 KRISTA` KTDIP3) anahtarlarını `minerPool` havuzundan kesin olarak dışlar. MN-dışı madenciler `GetAdamMinerPool` havuzuna **`250 KRISTA` Coin-Lock** (`CLTV`, `100+` onaylı girdi, blok başına en fazla `1` tx, tx başına `1` çıktı) veya **`0 KRISTA` Ücretsiz Katılım** (uyarlanabilir `HashX11KVS` Mainnet `15–19 bit` / Testnet `12–16` / Regtest `8–12`, `20` blokluk meydan okuma tazeliği, `240` blokluk kiralama, tavan 150) ile katılır; `10 KRISTA` PoW-Lock kullanımdan kaldırılmıştır ve `bad-txns-powlock-deprecated` ile reddedilir. Masternode'lar ise yalnızca `5 -> 9 -> 11 -> 15` LLMQ imzacısı (`%35`), Pasif MN (`%10`) ve PoBLS Koordinatörü (olgunlaşmış Aktif MN'ler arasından `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` ile eşit olasılıklı `Primary`, `>= 2` MN varken `45s` XOR sıralı `GetAdamFallbackCoordinatorCandidates` yedeği; yalnızca zincir üstünde değiştirilen kaçırılmış birincil Koordinatör için `+5` PoSe, aktif Koordinatör için `-5` iyileşme, Mainnet `nPoseReviveCooldownBlocks = 120`) olarak görev yapar.
2) **Rolling VRF Seed ve `10` Koltuklu MN-Dışı Komite Seçimi:** Her blok yüksekliği için deterministik olarak hesaplanan rolling VRF seed ile `ADAM_MODELD_MINERS_COUNT = 10` MN-dışı madenci seçilir: **`5` Coin-Lock (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`) + `5` Ücretsiz Katılım (`ADAM_MODELD_FREE_TRACK_QUOTA = 5`)** (iki yönlü taşma ile `10` koltuğa kadar).
3) **`17` Algoritmalı `3` Permütasyonlu ADAM Bulmacaları (`4.080` V12 Permütasyonu):** Seçilen komite madencileri hafif PoW bulmacalarını çözer; sessiz koltuklar için `60s`'de aynı kulvardan kilitlenmemiş yedek madenci ikamesi uygulanır.
4) **Koordinatör Toplaması ve Esneyen Quorum Eşiği:** PoBLS Koordinatörü, Mainnet ve Regtest'te `nAdamThresholdModelD = 5` (Testnet'te `3`; `GetAdamThreshold()` / `GetAdamEffectiveThreshold()` ile) eşik değerini karşılayan doğrulanmış çözümleri toplar; bu eşik `120s` sonrasında her `60s`'de `1` gevşeyerek `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3` düzeyine inebilir.
5) **Çift İmzalı Blok Üretimi ve `%45 / %35 / %20` `rewarddb` Mutabakatı:** PoW madencileri veya PoS/PoL staker'ları (`1x–3x` kernel) `v12` blok şablonlarını oluşturur; doğrulanmış `vAdamSolutions` çözümlerini, Koordinatörün VRF kanıtı ve imzasını, `vQuorumSig` alanını ve 1 blok gecikmeli `"KTLQ"` makbuzunu (`202+` Mainnet / `201+` TN-RT) ekleyerek bloğu (`vchBlockSig`) imzalar. Durumsuz `%7` `240` blokluk epok Temel Hazine (`BASE_NETWORK`) payı düşüldükten sonra (Dönem 0'da `17,00 KRISTA` brüt / `15,81 KRISTA` net, her `259.200` blokta `-%2,15` azalma), kalan `%93` net havuz **`%45` Masternode'lar** (`%10` Pasif `1,5810` + `%35` Yalnızca İmzacı LLMQ `5,5335`) / **`%35` `10` Koltuklu ADAM Komitesi** (`5,5335`: `%17,5` CL + `%17,5` Ücretsiz, çözülen koltuk başına `0,55335`) / **`%20` Blok Üreticisi** (`3,1620` + `%100` işlem ücreti; PoS `%17` Staker `2,6877` + `%3` Koordinatör `0,4743`) olarak dağıtılır; talep edilmeyen LLMQ/madenci yuvaları `%50` anında `OP_RETURN <"KTBRN">` Yakım + `%50` Tahakkuk Eden Hazine olarak ayrılır ve ertelenmiş ödemeler KTIP-0015 `rewarddb` (`4,20000000 KRISTA` Dönem 0 ödeme eşiği, `2.880` blok hareketsizlik ödemesi, `259.200` blok toz-altı yakım budaması, blok başına en fazla `16` ödeme) üzerinden kapatılır.

REFERANSLAR:

[1] https://en.bitcoin.it/wiki/Timelock
