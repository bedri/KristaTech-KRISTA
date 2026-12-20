# MPA (Multi-Proof Algorithm) Konsensüs Özellikleri

> **Sürüm Hizalaması (`v2.6.0.0` / `PROTOCOL_VERSION = 71013`):** Bu teknik şartname; birleştirilmiş **3 epoklu** yükseltme mimarisini (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`), KTIP-0016 Model D (`%45/%35/%20`) sıkı 3 katmanlı rol ayrımını (`0 -> 250 -> 4.200 KRISTA`), `10` koltuklu ADAM komitesini (`5` Coin-Lock + `5` Ücretsiz Katılım), `M < 25` erken-MN LLMQ ölçeklemesini, PoS `%17` Staker + `%3` Koordinatör paylaşımını, KTIP-0013 güvensiz paylaşımlı masternode'ları (`OP_CTV`, `MuSig2`, `shmnoffer` `71011`, `shmnjoin` & `shmnocancel` `71013`), En İyi Çekirdek PoS + Birleşik Koordinatör PoS Açık Artırmasını (`800 ms`, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2.500 ms`), `10 KRISTA PoW-Lock` yapısının kaldırılmasını, Mainnet `12165` acil canlılığı, `16600` LLMQ dönem içi devir yedeğini, Güvenlik Dalgaları 1–3 / `CheckProofOfStake` bayrak hizalamasını ve KTIP-0015 `rewarddb` tahakkuk mutabakatı ile çökme kurtarmasını yansıtır (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`; genesis hash, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` kesinlikle değiştirilmemiştir — sıfır zincir sıfırlama).

## 1. Giriş ve Arka Plan

**Multi-Proof-Algorithm (MPA)**, ADAM işbirlikçi konsensüs çerçevesinin üzerine uygulanan hibrit bir konsensüs mekanizmasıdır. Düğüm (node) operatörlerini teşvik etmek, likiditeyi kilitlemek ve güvenli blok üretimini sağlamak için Proof-of-Stake (PoS) ile özel kriptografik kanıt mekanizmalarını birleştirir.

MPA, bir arada var olan iki staking kanıt türü sunar *(tarihsel olarak gönüllü `PoB` `6,0x` ve `PoM` `1,25x` çarpanları `v2.0.0.1` / `PROTOCOL_VERSION = 71001` ile sadeleştirilerek kaldırılmıştır)*:
1. **Proof of Stake (PoS - Temel)**: `UPGRADE_MODELD` kapsamında Stake Min Depth v2 (`nStakeMinDepthV2`) kurallarına tabi standart UTXO tabanlı blok üretimi (`1,0x`).
2. **Proof of Lock (PoL)**: `CLTV` veya `CSV` zaman kilitleri (timelocks) içeren çıktı betikleri kullanılarak yapılan staking olup, kalan kilit sürelerine göre `3,0x`'e kadar ekstra madencilik ağırlığı ve kilit koruyan canlı yenileme desteği sağlar.

Bu ağırlık metrikleri, blok doğrulama sırasında zorluk hedeflerini (difficulty targets) doğrudan ölçeklendirerek, kaynak taahhüdünün doğrudan konsensüs gücüne dönüştüğü çok katmanlı bir konsensüs topolojisi oluşturur.

---

## 2. Konsensüs Mimarisi ve Parametreleri

`v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`) sürümünde `src/consensus/params.h` ve `src/consensus/upgrades.cpp` içindeki `Consensus::UpgradeIndex` yapısı, eski 15 bayraktan **3 kanonik yükseltme epokuna** birleştirilmiştir:

1. **`Consensus::BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0`)**: Temel ağ ve kalıcı Blok-1 (`nHeight >= 1`) konsensüs kuralları: SegWit/Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` kompakt bloklar), UTXO Hijyeni (`OP_RETURN <"KTBRN">` sıfır-UTXO yakım, Mainnet'te `240` blokluk epok temel hazinesi), Adaptif Kayıt PoW'u (`HashX11KVS`, Mainnet `15–19` bit / Testnet `12–16` bit / Regtest `8–12` bit, `20` blokluk challenge tazeliği, Mainnet `240` blokluk kiralama, `150` üst sınırı), KTDIP3 Deterministik Masternode'lar (`protx`, `v3` `1..5` çoklu alıcı $\ge 2000$ bps, BLS12-381), KTIP-0013 Güvensiz Paylaşımlı Masternode'lar (`OP_CTV`, `MuSig2`, BIP-371/373 PSBT, Anında İşbirlikçi Çıkış `COOP_EXIT_SEQUENCE = 0xfffffffd`, P2P `shmnoffer 71011`, `shmnjoin` & `shmnocancel 71013`) ve KTIP-0015 Deterministik Tahakkuk Ödül Defteri (`rewarddb`).
2. **`Consensus::UPGRADE_MODELD` (`"ModelD"`, Mainnet, Testnet ve Regtest üzerinde `200` yüksekliği)**: MPA PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2 (`15` sn zaman dilimleri), P2PKH blok imzaları, Stake Min Depth v2 (Mainnet `600` onay -> PoS `#602+` blokta canlı; Testnet `30`; Regtest `2`), `10` koltuklu ADAM/PoMBL işbirlikçi madencilik (`5` Coin-Lock + `5` Ücretsiz Katılım), PoBLS koordinatör devri ve KTIP-0016 Model D (`%45/%35/%20`) ekonomisini etkinleştiren birleşik Blok-200 Hibrit Geçiş Epoku. Gecikmeli-1 (lag-1) `"KTLQ"` LLMQ kurul makbuzları Mainnet'te **`202+`** (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`), Testnet/Regtest'te **`201+`** (`UPGRADE_MODELD + 1`, `IsModelDActive(nHeight - 1)`) yüksekliğinde etkinleşir (Mainnet'te `nAdamQuorumEnforcementHeight = 200`).
3. **`Consensus::UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NO_ACTIVATION_HEIGHT = -1`)**: Standart test ve yükseltme altyapısı yer tutucusu.

> **Tarihsel Evrim Notu:** Eski `UpgradeIndex` bayrakları (`UPGRADE_POMBL`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT` ve `UPGRADE_HARDENING_V1..V4`) `v2.3.1.0` ile enum girdisi olmaktan çıkarılmış ve doğrudan `BASE_NETWORK` (Blok `1+`) ile `UPGRADE_MODELD` (Blok `200+`) içine dahil edilmiştir.

### Temel Parametreler (`src/consensus/params.h` ve `src/chainparams.cpp`)
* **`PROTOCOL_VERSION` / `MIN_PEER_PROTO_VERSION`**: `71013` / `71012` (`SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`; genesis hash, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` değişmemiştir).
* **`vUpgrades[Consensus::BASE_NETWORK].nActivationHeight`**: `ALWAYS_ACTIVE` (`0`); Blok-1 kuralları `nHeight >= 1` itibarıyla uygulanır.
* **`vUpgrades[Consensus::UPGRADE_MODELD].nActivationHeight`**: **Mainnet**, **Testnet** ve **Regtest** genelinde `200` yüksekliği. `200` yüksekliğinin altında ağ `BASE_NETWORK` PoW kurallarıyla çalışır.
* **`nAdamQuorumEnforcementHeight` / `nTreasuryGovernanceStartHeight`**: Mainnet'te `200` / `200` (Testnet'te `0` / `200`; Regtest'te `0` / `100`); `nTreasuryPayoutInterval = 240` blok Mainnet (`20` Testnet, `10` Regtest).
* **`nStakeMinDepthV2`**: Mainnet'te `600` onay (PoS `#602+` blokta canlı), Testnet'te `30`, Regtest'te `2` (`HasStakeMinAgeOrDepth`, `UPGRADE_MODELD` ile eski `nStakeMinAge` kontrolünden derinlik kontrolüne geçer).
* **`nTargetSpacing` / `nTimeSlotLength`**: Hedef blok aralığı Mainnet ve Testnet'te `30` saniye (Regtest'te `10` saniye); Time Protocol v2 `UPGRADE_MODELD` altında `15` saniyelik zaman dilimlerini (`FutureBlockTimeDrift = 14` saniye) zorunlu kılar.
* **`mBurnAddresses`**: Genesis'ten itibaren aktif kayıtlı harcanamaz yakma adresleri (Mainnet'te `KTburn...`, Testnet/Regtest'te `ktBurn...`), `nHeight >= 1` itibarıyla kanıtlanabilir şekilde harcanamaz sıfır-UTXO `OP_RETURN <"KTBRN">` protokol yakımlarıyla tamamlanır.

### Ağ Etkinleştirme Yükseklikleri
| Ağ | `BASE_NETWORK` | `UPGRADE_MODELD` (MPA `PoS/PoL`, `v12`, `ADAM/PoMBL`, `Model D`) | Lag-1 `"KTLQ"` Makbuzu (`IsModelDActive(nHeight - 1)`) | `nStakeMinDepthV2` | Zorunlu Blok Sürümü (`>= 200`) |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Mainnet** | `0` (`ALWAYS_ACTIVE`) | `200` | `201` (`>= 5` MN ile `nAdamQuorumEnforcementHeight = 200` sonrasında `202+` blokta zorunlu) | `600` onay (`#602+`) | Sürüm `12` |
| **Testnet** | `0` (`ALWAYS_ACTIVE`) | `200` | `201` (`>= 5` MN ile) | `30` onay | Sürüm `12` |
| **Regtest** | `0` (`ALWAYS_ACTIVE`) | `200` | `201` (`>= 5` MN ile) | `2` onay | Sürüm `12` |

---

## 3. Madencilik Çekirdek Ağırlığı Hesaplamaları ve Model D Mutabakatı

Hibrit MPA sistemi altında bir sonraki bloğu stake etme olasılığı, çekirdek değerlendirme (kernel evaluation) denklemi tarafından yönetilir (`src/kernel.cpp` içindeki `CStakeKernel::CheckKernelHash`):

$$\text{KernelHash} < \text{Target} \times \lfloor \text{Weight}_{\text{Total}} / 100 \rfloor$$

*(`nHeight >= 2280` için `CheckKernelHash`, 256-bit taşmayı önlemek üzere `Target * floor(Weight_Total / 100)` çarpımını `~UINT256_ZERO` ile sınırlar.)*

Verilen bir işlem çıktısı (UTXO) için madencilik $\text{Weight}_{\text{Total}}$ değeri, `src/kernel.cpp` içerisindeki `CalculateMPAWeight()` fonksiyonunda (`UPGRADE_MODELD` ile `nHeight >= 200` koşuluna bağlı PoL ağırlıklandırmasıyla) **1. PoL $\rightarrow$ 2. PoS** öncelik sırasıyla hesaplanır *(gönüllü `PoB` ve `PoM` çarpanları `71001` ile kaldırılmıştır)* ve `nHeight > 0` itibarıyla kalıcı olarak (`BASE_NETWORK`, tarihsel olarak eski `UPGRADE_HARDENING_V3` ile eklenmiştir) dal-izoleli çatal işleme ile `SetNewStakeModifier(prevoutId)` üzerinden deterministik olarak hesaplanan 256-bitlik bir `v2StakeModifier` (`CBlockIndex::GetStakeModifierV2`) ile tohumlanır:

### 3.1. Proof of Stake (PoS - Temel)

$$W_{\text{PoS}} = \text{Amount}$$

### 3.2. Proof of Lock (PoL) — Canlı Kendi Kendini Yenileme
`UPGRADE_MODELD` (`nHeight >= 200`) kapsamında, blok yüksekliği tabanlı mutlak (`OP_CHECKLOCKTIMEVERIFY`) veya göreceli (`OP_CHECKSEQUENCEVERIFY`) zaman kilitleri (timelocks) kullanılarak $L_{\text{MAX}}$ değerine kadar kalan/göreceli $L$ blok süresi boyunca kilitlenen işlem çıktılarına uygulanır:

$$W_{\text{PoL}} = \text{Amount} \times \left(1 + \gamma \cdot \min\left(\frac{L}{L_{\text{MAX}}}, 1.0\right)\right)$$

* $\gamma$ kilit çarpanı parametresidir (varsayılan: `2.0`, 3 kata kadar ağırlık bonusu verir).
* $L_{\text{MAX}}$ değerlendirilen maksimum kilit süresidir (varsayılan: `50.000` blok).
* **Kilit Koruyan Canlı Yenileme (`BASE_NETWORK` / `CheckTxInputs` içinde kalıcı; tarihsel olarak eski `UPGRADE_FAIRNESS` ile eklenmiştir)**: Standart blok yüksekliği CLTV `TX_CLTV_TIMELOCK` çıktıları (`<lockTime> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <20B pubkeyHash> OP_EQUALVERIFY OP_CHECKSIG`, `0 < lockTime < 500.000.000`) `CWallet::AvailableCoins(STAKEABLE_COINS)` tarafından seçilebilir ve kilit süresinin dolmasını beklemeden canlı staking yapabilir (`src/kernel.cpp` içindeki `IsValidPoLSelfRenewal`): coinstake işlemi tam `1` girdi (`vin.size() == 1`) harcar, `vout[0].IsEmpty()` koşulunu sağlar, `vout[1].scriptPubKey == prevout.scriptPubKey` koşulunu (kilit yüksekliğini ve sahip anahtar hash'ini, bölünme olmadan) korur ve `vout[1].nValue >= prevout.nValue` tutarını (ana para + yeni staking ödülü kilit bitimine dek kilitli kalır) garanti eder. KTIP-0016 Model D kapsamında PoS staker `%93` net havuzun **`%17,00`** payını (Dönem 0'da blok başına `2,68770000 KRISTA`) artı işlem ücretlerinin `%100`'ünü alırken, **`%3,00`** (`0,47430000 KRISTA`/blok) payı PoS imzalayan Koordinatör için `rewarddb` defterine tahakkuk ettirilir. Süresi dolmamış `TX_CLTV_TIMELOCK` UTXO'ları standart transferlerde harcanamaz kalır.

### 3.3. KTIP-0016 Model D (`%45/%35/%20`) Ekonomisi, Protokol Yakımı ve KTIP-0015 `rewarddb`
Gönüllü `PoB (6x)` (`burncache_v3`, `"KTPOB"`) ve `PoM (1,25x)` çekirdek ağırlık çarpanları `v2.0.0.1` (`71001`) ile kaldırılmıştır. `v2.3.1.0+` (`v2.6.0.0` / `71013`'te aktif) sürümünde **KTIP-0016** ek olarak `10 KRISTA PoW-Lock` madenci kayıtlarını yürürlükten kaldırıp koşulsuz olarak reddeder (`bad-txns-powlock-deprecated`) ve **`%45 / %35 / %20` Net Blok Ödül Dağılımı** üzerinde sıkı **3 katmanlı rol ayrımını (`0 -> 250 -> 4.200 KRISTA`)** zorunlu kılar (`src/masternode-payments.cpp`, `src/evo/rewardledger.cpp`):

* **Durumsuz Temel Hazine (Brüt `%7,00` -> `240` blokluk epok)**: `nHeight > 1` itibarıyla brüt blok sübvansiyonunun `%7`'si (Dönem 0'da `17,00 KRISTA`, her `259.200` blokta `-%2,15` azalım; günde `2.880` blok) blok başına ayrılır ve Mainnet'te her `240` blokta bir (`Testnet`'te `20`, `Regtest`'te `10`) deterministik olarak ödenir; böylece Dönem 0'da **`%93` Net Havuz = `15,81000000 KRISTA`/blok** oluşur.
* **Net Havuz Dağılımı (`%45 / %35 / %20`)**:

| Katman / Alıcı | Net Havuz Payı | Dönem 0 / Blok (`KRISTA`) | Dönem 0 / Gün (`2.880` blok) | Mutabakat Mekanizması |
| :--- | :--- | :--- | :--- | :--- |
| **Pasif Masternode** (`4.200 KRISTA` KTDIP3) | `%10,00` | `1,58100000` | `4.553,28` | `rewarddb` defterinde tahakkuk |
| **Yalnızca-İmzacı LLMQ Kurulu** (`4.200 KRISTA` KTDIP3) | $M \ge 25$ kararlı durumda `%35,00` (`"KTLQ"` imzacı başına `%35 / N`; $M < 25$ erken-MN geçişinde `%35 * max(1, M) / 25` ölçeklenip artan pay 1:1 ADAM havuzuna aktarılır) | `5,53350000` | `15.936,48` | `rewarddb` defterinde tahakkuk |
| **ADAM Madenci Komitesi (`10` MN-Dışı Koltuk)** | `%35,00` (`%17,5` CL + `%17,5` Ücretsiz; koltuk başı `0,55335000`) | `5,53350000` | `15.936,48` | `rewarddb` defterinde tahakkuk |
| **Blok Üreticisi — PoW** (`%20` + `%100` ücretler) | `%20,00` | `3,16200000` + ücretler | `9.106,56` + ücretler | Anında `vout[0]` (eşleşen flush ile birleşir) |
| **Blok Üreticisi — PoS Staker** (`%17` + `%100` ücretler) | `%17,00` | `2,68770000` + ücretler | — | Anında coinstake çıktısı |
| **Blok Üreticisi — PoS Koordinatör** (Olgun MN) | `%3,00` | `0,47430000` | — | `rewarddb` defterinde tahakkuk |

* **Sahipsiz LLMQ / Madenci Koltukları ve Sıfır-UTXO Yakım**: Ödenmeyen LLMQ veya ADAM madenci koltuğu payları **`%50` anında sıfır-UTXO `OP_RETURN <"KTBRN">` Yakımı** (`GetExpectedBlockMintLimit` / `nMoneySupply` toplamından kalıcı düşüm; kişisel staking ağırlığı **vermez**) + **`%50` Tahakkuk Hazinesi** (`rewarddb` alacağı) olarak bölünür.
* **KTIP-0015 Deterministik Tahakkuk Ödül Defteri (`rewarddb`)**: Blok `1` (`BASE_NETWORK`) itibarıyla aktiftir. Küçük blok başı Pasif MN, Yalnızca-İmzacı LLMQ, ADAM Madenci koltuğu, PoS Koordinatör ve sahipsiz Hazine alacaklarını UTXO dışı LevelDB `rewarddb` içinde biriktirir; Dönem 0 eşiği olan **`4,20000000 KRISTA`** (`max(0,01, GetBlockValue * 21 / 85)`) tutarına ulaşıldığında, **`2.880` blokluk (`24` saat) hareketsizlik boşaltımında** (`>= 0,0001 KRISTA`) veya **`259.200` blokluk (`90` gün) toz-altı `OP_RETURN <"KTBRN">` yakım temizliğinde**, blok başına en fazla **`16` boşaltım** ve 1-blok-gecikmeli FIFO sırasıyla zincire öder.

---

## 4. Uzun Ömürlü Masternode Kurulları (LLMQs) ve PoBLS Koordinasyonu

Güvenli lider seçimi ve imza birleştirmeyi desteklemek için LLMQ'lar, **`BLSDomain::LLMQ_BLOCK` (`"BLS_SIG_BLS12381G2_XMD:SHA-256_SSWU_RO_NUL_KRISTA_LLMQ_BLOCK_V1_"`)** ve hazine ödemeleri için **`BLSDomain::LLMQ_TREASURY` (`"BLS_SIG_BLS12381G2_XMD:SHA-256_SSWU_RO_NUL_KRISTA_LLMQ_TREASURY_V1_"`)** üzerinden alan-ayrıştırılmış (domain-separated) ve hata durumunda kapalı (`fail-closed` `Aggregate` kontrollü) **BLS12-381** (`blst`) kompakt eşik imzalarını (`src/llmq.cpp` içindeki `BuildCompactQuorumSignature` ile üretilen flat 99 bayt O(1) `FORMAT_COMPACT_AGG_BLS = 0x02` veya geri çekilme durumunda `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03`; `CQuorumSignature::Verify` / `CQuorumSignature::AggregateBLSSignatures` ile doğrulanır) kullanır. Birleşik **KTDIP3 (`BASE_NETWORK`, Blok `1` itibarıyla aktif)** kapsamında kurul üyeleri (`4.200 KRISTA` teminat) doğrudan `evodb` içinde kayıtlı operatör BLS anahtarıyla (`blsPubKeyOperator`, boş `ecdsaSig` zorunlu) `blockHash` özetini imzalar; MN-dışı bootstrap yedek üyeleri ise `CBLSSignedData` (`secp256k1` strict DER + çatal-farkındalıklı `PinBLSPubKey`) ile yetkilendirilmiş deterministik `DeriveBLSFromCKey` anahtarlarını kullanır. Doğrulama aşamasında (`CQuorumSignature::Verify(msgHash, quorum, ...)`), üye kimlikleri doğrulandıktan sonra imzalayan üyelerin BLS12-381 açık anahtarları (`CBLSPubKey::Aggregate`) ve imzaları (`CBLSSignature::Aggregate`) tek bir eşleşme denklemiyle doğrulanır.

### Kurul Seçimi, Boyut ve Rotasyon
* **Dinamik Kurul Boyutu ve BFT Eşiği (`GetTargetQuorumSize`, `llmq::GetQuorumThreshold`)**: Komite boyutu $N$ ve gerekli BFT eşiği (`llmq::GetQuorumThreshold(N) = floor(2N/3) + 1`), zincir üstü doğrulanmış aktif KTDIP3 Masternode (`evodb`) sayısına göre dinamik ölçeklenir: `<25` MN için **`5`** (**`4-of-5`**), `25–49` için **`9`** (**`7-of-9`**), `50–99` için **`11`** (**`8-of-11`**) ve `>=100` MN için **`15`** (**`11-of-15`**); ayrıca **`QUORUM_EQUIVOCATION_GUARD_SECS = 25`** ve **`QUORUM_MIN_SLOT_SETTLE_SECS = 15`** slot-hizalı görünüm değişimi (`ComputeQuorumProposalSlot` / `AllowQuorumSignature`) ile korunur (`AllowQuorumSignature` aynı koordinatör/aynı slot rakip blok çifte-imza girişimini `12s` yeniden deneme olmaksızın reddeder ve önceki öneri `mapBlockIndex`'e girmiş veya `QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90` içinde eşik paya ulaşmışsa geçişi durdurup elenen özetleri `rejectedBlocks` içinde izler).
* **Kurul Epok Aralığı, Ön-Tohum Anlık Görüntüsü ve Blok Bazlı Rotasyon**: `src/llmq.cpp` içinde `ElectQuorumMembers` / `GetActiveQuorum`, blok bazlı dönen rotasyonu (`fRotationActive`) Mainnet ve Testnet'te `nHeight >= 200` (Regtest'te `nHeight >= 800`) itibarıyla etkinleştirir ve Mainnet'te `quorumEpochInterval = 100`, Testnet/Regtest'te `10` (`seedHeight = (nHeight / quorumEpochInterval) * quorumEpochInterval - 1`) kullanır. `pindexPrev` üzerindeki KTDIP3 adayları **`seedHeight - 1`** yüksekliğindeki ön-tohum `evodb` anlık görüntüsüyle kesiştirilir ve `seed`, `collateralOutpoint` ve `proTxHash` üzerinden deterministik olarak puanlanır. `fRotationActive` öncesinde (Regtest'te `800` altında) `GetActiveQuorum`, `nTargetHeight` değerini `10` blokluk epoklara (taban `UPGRADE_MODELD` `200` yüksekliği) hizalar.
* **Aktif Masternode Filtreleme**: Herhangi bir ağda (Mainnet, Testnet veya Regtest) sabit kodlanmış anahtar kimliği filtrelemesi veya yerel cüzdan kısıtlaması uygulanmaz. Seçim, ağdaki tüm aktif ve geçerli KTDIP3 Masternode'lar (`4.200 KRISTA`, `evodb`) arasından dinamik olarak yapılır.
* **Belirleyici Bootstrap Geri Çekilme (`< 5` Aktif MN)**: 5'ten az aktif KTDIP3 Masternode mevcutsa, `ElectQuorumMembers` gerçek Aktif Masternode'ları (`1..4`) kurulda korur ve yalnızca `5`'e kadar eksik kalan koltukları `GetAdamMinerPool(nHeight - 1)` içindeki MN-dışı adaylardan doldurur: önce en fazla **`LLMQ_FALLBACK_COIN_LOCK_CAP = 2`** Coin-Lock (`250 KRISTA`) madencisi, ardından Bootstrap / Zero-Coin (`0 KRISTA` Ücretsiz Katılım) madencileri, ardından taşan Coin-Lock madencileri seçilir. Regtest'te ise `GetAdamMinerPool`, otomatik testleri kolaylaştırmak amacıyla **20 deterministik anahtar** (`GetAdamDeterministicPubKey(0..19)`) içerir.

### PoBLS Koordinatör, PoSe Puanlaması ve Kurul Eşik Doğrulaması
* **PoBLS Koordinatör Devri (`45s -> 60s -> 120s`)**: `SelectAdamNodes` (`src/adam/adam_election.cpp`) kapsamında aktif Masternode'lar mevcutsa, Birincil Koordinatör olgunlaşmış Aktif MN'ler arasından `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` ile tekdüze seçilir. Birincil koordinatör slotu kaçırırsa `GetAdamFallbackCoordinatorCandidates`, **`45s`** (`FALLBACK_COORDINATOR_TIMEOUT_SECS`) itibarıyla diğer tüm Aktif MN'leri (`>= 2` MN varsa) PoBLS XOR metrik mesafesine göre sıralayarak **`30s`** yedek slotlarda (`FALLBACK_COORDINATOR_SLOT_SECS`) devralır. **`60s`** (`COMMITTEE_FALLBACK_TIMEOUT_SECS`) itibarıyla kilidi açılmış aynı-kulvar yedek ADAM madencileri sessiz koltukların yerini alır; **`120s`** (`THRESHOLD_RELAXATION_TIMEOUT_SECS`) itibarıyla ADAM madenci komitesi bulmaca eşiği her `60s`'de `1` gevşeyerek `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3` tabanına iner.
* **Deterministik Zincir Üstü PoSe Puanlaması (`src/evo/deterministicmns.cpp`)**: Doğrulanmış `"KTLQ"` LLMQ makbuz imzacıları ve aktif imzalayan Koordinatör **`-5`** PoSe cezası iyileşmesi alır; **`+5`** ceza **yalnızca** zincir üstünde yerini yedek koordinatöre kaptıran kaçırılmış birincil Koordinatöre uygulanır, LLMQ imzalamayan üyelere ise **`0`** ceza yazılır (`nPoseReviveCooldownBlocks = 120` Mainnet; `12` Testnet/Regtest).
* **İmza, Lag-1 `"KTLQ"` Makbuzu ve Eşik Doğrulaması**:
  - **`UPGRADE_MODELD` Öncesi (`!NetworkUpgradeActive(nHeight, Consensus::UPGRADE_MODELD)`)**: Kurul doğrulama eşiği **0 imzadır** (Model D öncesi PoW aşaması).
  - **`UPGRADE_MODELD` Aktif Olduktan Sonra (Mainnet, Testnet ve Regtest `nHeight >= 200`)**: Blok başlıkları sürüm `12` ve `vQuorumSig` taşır; hem blok üretimi (`miner.cpp`) hem konsensüs doğrulaması (`llmq.cpp` / `validation_adam.cpp`) `llmq::GetQuorumThreshold(quorum.members.size())` ile katı **`floor(2N/3) + 1` BFT süper çoğunluğunu** (**`4-of-5`**, **`7-of-9`**, **`8-of-11`** veya **`11-of-15`**) zorunlu kılar (Mainnet'te `nHeight > nAdamQuorumEnforcementHeight = 200` sonrası koşulsuz zorunludur).
  - **Lag-1 `"KTLQ"` Makbuzu (`UPGRADE_MODELD + 1`)**: `202+` Mainnet / `201+` TN-RT (`IsModelDActive(nHeight - 1)` üzerinden **`201`**) yüksekliğinde otomatik etkinleşir (`src/masternode-payments.cpp` içindeki `IsLlmqReceiptRequired`; `>= 5` geçerli KTDIP3 MN ve Regtest dışı ağlarda `nPrevHeight > nAdamQuorumEnforcementHeight` koşuluyla) ve önceki bloğun doğrulanmış kompakt kurul imzasını (`vout` sıfır-değerli `OP_RETURN <"KTLQ" || qsig>`) gömerek `%35` Yalnızca-İmzacı LLMQ ödemelerini ve PoSe puanlamasını yönetir.

> [!NOTE]
> **ADAM Madenci Komitesi ile LLMQ Eşiği Arasındaki Fark (`v2.6.0.0` / KTIP-0016):**
> **ADAM İşbirlikçi Madenci Komitesi Eşiği** (`vAdamSolutions` içinde Mainnet/Regtest için `10` MN-dışı koltuktan `5`, Testnet için `3`) ile **LLMQ İmza Doğrulama Eşiği** (`vQuorumSig` ve `"KTLQ"` makbuzları için `4.200 KRISTA` KTDIP3 Masternode'ların `floor(2N/3) + 1` BFT süper çoğunluğu) karıştırılmamalıdır:
> * **ADAM Madenci Komitesi ve Eşiği**: KTIP-0016 sıkı 3 katmanlı rol ayrımı uyarınca `SelectAdamNodes`, **`masternodeKeys` kümesini `minerPool` dışına kesin olarak çıkarır**. `GetAdamMinersCount`, **`ADAM_MODELD_MINERS_COUNT = 10` madenci koltuğu** seçer — **`5` Coin-Lock (`250 KRISTA`, `ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`) + `5` Ücretsiz Katılım (`0 KRISTA` adaptif `HashX11KVS`, `ADAM_MODELD_FREE_TRACK_QUOTA = 5`)**, `10` koltuğa kadar çift yönlü taşmalı (`bidirectional spillover`, `17` algoritma / `3`-permütasyonlu ADAM bulmacaları). `GetAdamEffectiveThreshold`, `vAdamSolutions` içinde Mainnet ve Regtest üzerinde **`nAdamThresholdModelD = 5`** (Testnet üzerinde **`3`**) geçerli çözüm şart koşar; $t \ge 120\text{ sn}$ olduğunda her `60s`'de `1` gevşeyerek **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`** tabanına iner.
> * **LLMQ Eşiği**: Aktif LLMQ üyelerinden en az `4-of-5`, `7-of-9`, `8-of-11` veya `11-of-15` tanesinin (`floor(2N/3) + 1`) BLS12-381 anahtarlarıyla blok özetini imzalamış olmasını (`vQuorumSig` ve lag-1 `"KTLQ"` makbuzu) şart koşar. Masternode'lar yalnızca LLMQ imzalama, Pasif MN seçimi ve PoBLS Koordinasyonunda görev alır.

---

## 5. Konsensüs Dayatmaları ve Doğrulama Kuralları

`src/main.cpp` (`CheckBlock`, `ContextualCheckBlockHeader`, `CheckTxInputs`, `ConnectBlock`, `AcceptToMemoryPool`), `src/validation_adam.cpp`, `src/consensus/tx_verify.cpp` ve `src/masternode-payments.cpp` genelinde düğümler, `BASE_NETWORK` (`nHeight >= 1`) ve `UPGRADE_MODELD` (Mainnet, Testnet ve Regtest üzerinde `nHeight >= 200`) kapsamında aşağıdaki kuralları zorunlu kılar:

1. **Blok Sürüm Zorunluluğu (`UPGRADE_MODELD`)**: `nHeight >= 200` için blok başlıkları `nVersion == 12` olmak zorundadır (`ContextualCheckBlockHeader` ve `CheckAdamBlockLlmqRules` diğer tüm sürümleri `bad-version` ile reddeder; `BASE_NETWORK` `nHeight >= 1` için `nVersion >= 3` şartı uygular).
2. **Yakma Çıktısı Bütünlüğü ve Sıfır-UTXO Protokol Yakımı**: Kayıtlı bir yakma adresinden (`mBurnAddresses`) harcama yapan işlem girdileri mempool katmanında (`AcceptToMemoryPool`: `bad-txns-invalid-outputs`) ve blok bağlantı katmanında (`ConnectBlock`: `bad-txns-spend-burn-address`) kesinlikle reddedilir; otomatik protokol yakımları ise kanıtlanabilir biçimde harcanamaz sıfır-UTXO `OP_RETURN <"KTBRN">` çıktılarıyla (`BASE_NETWORK`, `nHeight >= 1`) gerçekleştirilir.
3. **Kaldırılan `10 KRISTA` PoW-Lock Reddi**: Sıfır olmayan `MatchPoWLockRegistration` çıktıları `CheckTransaction`, `AcceptToMemoryPool`, `CheckBlock` ve `ConnectBlock` katmanlarında koşulsuz olarak **`bad-txns-powlock-deprecated`** koduyla reddedilir (`MatchPoWLockRegistration` yalnızca `0 KRISTA` Ücretsiz Katılım adaptif `HashX11KVS` kayıtları için korunur).
4. **Kilit Süresi Betiği Zorunluluğu (`BIP65` CLTV ve PoL)**: PoL için kullanılan kilitli işlem çıktıları (`CLTV`/`CSV`), belirtilen kilit yüksekliği/zaman damgası geçene kadar standart işlemlerde harcanamaz; yalnızca kanonik tek-girdili canlı PoL kendi kendini yenilemesi (`IsValidPoLSelfRenewal`) `CheckTxInputs` içinde muaf tutulur.
5. **Kurul Oyu, Lag-1 `"KTLQ"` ve `rewarddb` Mutabakat Doğrulaması**: Blok başlığı `vQuorumSig` aktif LLMQ (`4-of-5..11-of-15`) karşısında doğrulanır, `10` koltuklu ADAM bulmaca çözümleri ile PoBLS koordinatör VRF/imza kanıtları denetlenir ve `IsBlockPayeeValid` / `ComputeBlockRewardLedgerAccounting` fonksiyonları `%7` `240` blokluk epok temel hazinesini, lag-1 `"KTLQ"` makbuzlarını (`202+` Mainnet / `201+` TN-RT; `IsModelDActive(nHeight - 1)` ile), `OP_RETURN <"KTBRN">` yakımlarını ve KTIP-0015 `rewarddb` boşaltımlarını (blok başına en fazla `16`) doğrular.
6. **PoW CoinStake Yasağı (`BASE_NETWORK`)**: `src/main.cpp` içindeki kalıcı `CheckBlock` kuralları uyarınca (tarihsel olarak eski `UPGRADE_HARDENING_V4` ile eklenmiştir) bir PoW bloğuna (`!block.IsProofOfStake()`) dahil edilen her `IsCoinStake()` işlemi **`bad-cs-in-pow`** ile kesinlikle reddedilir ve `fAllowCoinStake` parametresi `CheckTxInputs` muafiyetlerini yalnızca doğrulanmış PoS bloklarıyla sınırlar.

---

## 6. Test Etme ve Doğrulama

MPA, Model D ve `rewarddb` konsensüs kuralları birim ve fonksiyonel test paketleriyle kapsanmaktadır:

### 6.1. Birim Testleri (`test_kristatech --run_test=mpa_tests`)
`src/test/mpa_tests.cpp` dosyasındaki C++ birim testleri şunları doğrular:
* Temel PoS (`1,0x`) ve `CLTV`/`CSV` Proof of Lock (`PoL`, `3,0x`'e kadar) ağırlık hesaplamaları (`mpa_weight_pos_test`, `mpa_weight_decay_and_decay_limit_test`, `mpa_weight_pol_and_pob_integration_test`) ve kilit koruyan canlı PoL yenilemesi (`pol_self_renewal_coinstake_test`).
* `10` koltuklu (`5` Coin-Lock + `5` Ücretsiz Katılım) ADAM komite ödemeleriyle KTIP-0016 Model D (`%45/%35/%20`) dağılımı, PoS `%17` Staker + `%3` Koordinatör paylaşımı ve `10 KRISTA` PoW-Lock çıktılarının koşulsuz `bad-txns-powlock-deprecated` reddi (`modeld_adam_validator_split_and_tier_payout_test`, `pos_coordinator_share_and_fees_test`).
* Lag-1 `"KTLQ"` yalnızca-imzacı ödemeleri, `4-of-5..11-of-15` BFT eşikleri, çifte-imza önleme (anti-equivocation) slot korumaları ve deterministik PoSe `-5`/`+5`/`0` puanlaması (`llmq_signer_only_payout_and_pose_test`, `hardening_v4_quorum_threshold_equivocation_and_standby_pose_test`, `llmq_quorum_anti_equivocation_guard_test`, `llmq_livelock_recovery_and_slot_sync_test`).
* Sıfır-UTXO `OP_RETURN <"KTBRN">` yakımı, `240` blokluk (Regtest `10` blokluk) epok temel hazinesi ve KTIP-0015 `rewarddb` defter muhasebesi (`utxo_hygiene_burn_coalesce_epoch_treasury_test`).

### 6.2. Fonksiyonel Testler (`consensus_pombl.py`)
Python fonksiyonel test paketi `test/functional/consensus_pombl.py`, `UPGRADE_MODELD` aktivasyonunu yerel bir Regtest ağı üzerinde `200` yüksekliğinde doğrular:
* `200` aktivasyon sınırına kadar blok üretimi simüle eder.
* `200` yüksekliğinde sürümü `12`'den küçük blokların (`bad-version`) reddedildiğini onaylar.
* `200` yüksekliğinde sürüm `12` bloklarının kabul edildiğini onaylar.
* Regtest yakma adresine (`ktBurn42LtQP2pJ2fS5X2kpRx4Sd86kNgx4`) fon gönderilmesinin kabul edildiğini doğrular.
* Bir yakma adresinden harcama yapma girişimlerinin konsensüs tarafından engellendiğini ve reddedildiğini doğrular.
