# ADAM (A Decentralized Approach Model) İşbirlikçi Konsensüsü (`v2.6.0.0` / `PROTOCOL_VERSION = 71013`)

## 1. Giriş ve Arka Plan

**ADAM (A Decentralized Approach Model)** konsensüs mekanizması; blok zincirini madencilik merkezileşmesine, bencil madenciliğe (selfish mining), blok grinding işlemlerine ve blok liderlerine yönelik hedefli Denial-of-Service (DoS) saldırılarına karşı güçlendirmek için tasarlanmış işbirlikçi bir hibrit konsensüs modelidir (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`).

Geleneksel Proof-of-Work (PoW) ve Proof-of-Stake (PoS) protokolleri belirgin güvenlik açıklarına sahiptir:
* PoW modelinde, devasa işlem (hashing) gücüne sahip madenciler blok üretimine hakim olur ve bu durum konsensüsü merkezileştiren havuzların oluşmasına yol açar.
* PoS modelinde, en zengin stake eden cüzdanların blok üretme olasılığı orantısız şekilde daha yüksektir.
* Her iki modelde de, bir sonraki blok üreticisinin kimliği önceden biliniyorsa (önceden seçilmişse), DoS saldırılarının veya rüşvet girişimlerinin hedefi haline gelirler. Eğer blok içerikleri bir sonraki bloğun rastgeleliğini değiştirecek şekilde manipüle edilebiliyorsa, madenciler gelecekteki lider seçimlerini saptırmak için *grinding saldırıları* gerçekleştirebilirler.

ADAM, blok üretim sürecini katı **3 katmanlı rol ayrımına (`0 -> 250 -> 4.200 KRISTA`)** dayanan bir **İşbirlikçi Hibrit Turuna** bölerek bu sorunları çözer:
1. **Seçim Aşaması (Election Phase)**: Her blok slotu için, dönen VRF tohumu (`adamSeed`) MN-dışı havuzdan deterministik olarak **$N = 10$ adet Madenci** (`5` adet `250 KRISTA` Coin-Lock + `5` adet `0 KRISTA` Free Entry) ve **Aktif Masternode** (`4.200 KRISTA`, KTDIP3) havuzundan **1 adet Koordinatör** seçer; Masternode'lar madenci komitesine kesinlikle dahil edilmez.
2. **Çözme Aşaması (Solving Phase)**: Seçilen 10 Madenci, mevcut bloğun hedefine bağlı olarak `17` tek-geçişli algoritma arasından seçilen `3`-permütasyonlu (`4.080` permütasyon) hafif ve paralel hale getirilmiş PoW bulmacalarını (kısmi çözümler) çözer ve `ADAMSOL` ile ağa yayar.
3. **Birleştirme ve Kesinleştirme Aşaması (Aggregation & Finalization Phase)**: Seçilen Koordinatör kısmi çözümleri toplar, doğrular, bunları Versiyon `12` blok şablonuna paketler, kendi VRF kanıtını (`vAdamVRFProof`) ve blok imzasını (`vAdamCoordinatorSig`) ekler, ardından `2/3` BFT LLMQ (`5 -> 9 -> 11 -> 15` Aktif Masternode) kuorum sertifikasını (`vQuorumSig`) toplayarak nihai bloğu yayınlar. Çekirdek mekanizmalar arasında `PoS + canlı öz-yenilemeli PoL (1x–3x)` stake çekirdeği, `45s -> 60s -> 120s` PoBLS zamanlayıcıları, BIP-141/143/144/341 SegWit/Taproot, BIP-324 v2 şifreli taşıma, MESCAL akıllı sözleşmeleri, KTIP-0015 `rewarddb` ödül defteri ve Sentry aktarım topolojisi eksiksiz korunur.

---

## 2. Konsensüs Mimarisi, Yükseltmeler ve Parametreler

ADAM konsensüsü ve hibrit PoS/LLMQ mimarisi, blok yüksekliğine bağlı deterministik yükseltmelerle yönetilir. Temel parametreler `src/consensus/params.h` ve `src/consensus/upgrades.cpp` dosyalarında tanımlanmış, ağ bazında ise `src/chainparams.cpp` dosyasında yapılandırılmıştır. `v2.6.0.0` (`develop`, `71013`) sürümünde genesis bloğu hash'i (`00000d7b4d97465272fa0873f3dd993ff58078430b1a2e944474c5c18565b86a`), `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` kesinlikle değiştirilmez (**sıfır zincir sıfırlama**).

### A. Temel Ağ Bootstrap Dönemi (`BASE_NETWORK`, Blok 1–199, Versiyon 3)
`BASE_NETWORK` (`ALWAYS_ACTIVE = 0`) kapsamında Blok `1`'den (`nHeight >= 1`) itibaren kalıcı temel kurallar doğrudan etkindir; `1..199` aralığında bloklar klasik tek-imzalı PoW (`nVersion = 3`, `17,00 KRISTA` brüt / `15,81 KRISTA` net ödül, `%7` temel hazine kesintisi) ile üretilerek ilk dağıtımın gerçekleşmesi sağlanır:
* **Blok `1`'den İtibaren Kalıcı Kurallar (`nHeight >= 1`)**:
  - **Yerel SegWit, Taproot & KTIP-0013 Paylaşımlı MN'ler**: BIP-141/143/144/173/341/350, `NODE_WITNESS = (1 << 3)` servis biti, `wtxid` tabanlı BIP-152 v2 kompakt bloklar (`kt1q...` / `kt1p...`), `OP_CHECKTEMPLATEVERIFY` (`BIP-119`), `MuSig2` (`BIP-327`), `BIP-371/373` PSBT ve **KTIP-0013 Rev 3** (`v3` çoklu ödeme kasaları, Anında N-de-N Coop Exit `0xfffffffd`, P2P `shmnoffer` `71011`, `shmnjoin` & `shmnocancel` `71013`).
  - **UTXO Hijyeni**: Protokol yakımları için sıfır-UTXO `OP_RETURN <"KTBRN">` çıktısı, blok içi alıcı birleştirme ve durumsuz **`240` blokluk** (`2 saat` Mainnet; `20` Testnet; `10` Regtest) epok temel hazinesi (`%7`).
  - **Uyarlanabilir Kayıt PoW (`HashX11KVS`)**: `0 KRISTA` Free Entry (`Zero-Coin PoW`) madenci kayıtları için 150 havuz tavanı, `20` blokluk challenge tazeliği (`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3`), `240` blokluk kiralama süresi (Model D sonrası Testnet/Regtest `50`) ve havuz büyüklüğüne bağlı uyarlanabilir zorluk (Mainnet `15–19` bit, Testnet `12–16` bit, Regtest `8–12` bit).
  - **KTDIP3 Deterministik Masternode'lar**: `evodb` tabanlı `ProRegTx` / `ProUpServTx` / `ProUpRegTx` / `ProUpRevTx` `v2`/`v3` özel işlemleri (`<= 2.048 B`), `4.200 KRISTA` sabit teminat ve saf operatör BLS12-381 anahtarı (`blsPubKeyOperator`).
  - **KTIP-0015 Deterministik Birikimli Ödül Defteri (`rewarddb`)**: Blok `1`'den itibaren aktif birikimli ödeme defteri (Dönem 0 ödeme eşiği `4,20000000 KRISTA`, `2.880` blok hareketsizlik ödemesi, `259.200` blok toz altı yakım budaması, blok başına en fazla `16` ödeme, 1-blok gecikmeli FIFO).

### B. Birleşik Hibrit Geçiş Epoku (`UPGRADE_MODELD`, Blok 200+, Versiyon 12)
`UPGRADE_MODELD` (`"ModelD"`), Mainnet, Testnet ve Regtest üzerinde **Blok `200`** yüksekliğinde devreye girer ve tüm hibrit ADAM / PoS / LLMQ / Model D kurallarını tek atomik blok versiyonunda (**`nVersion = 12`**) birleştirir (`PoS/PoL v12`, `BIP65` CLTV, `TimeProtocolV2` [15 sn slot], P2PKH blok imzaları, `Stake Min Depth v2` [Mainnet `600` onay $\to$ PoS `#602+` canlı; Testnet `30`; Regtest `2`], `10` koltuklu ADAM/PoMBL işbirlikçi madenciliği, PoBLS koordinatör devri ve KTIP-0016 `45/35/20` Model D ekonomisi):
* **ADAM Madenci Sayısı ($N$)**: `GetAdamMinersCount(nHeight)` = **`ADAM_MODELD_MINERS_COUNT = 10`** (`5` Coin-Lock + `5` Free Entry; çift yönlü taşma ile). Masternode'lar (`4.200 KRISTA`) `minerPool` dışındadır ve hiçbir zaman `vAdamMiners` içine alınmaz.
* **ADAM Komite İmza Eşiği ($T$)**: `GetAdamThreshold(nHeight)` değeri Mainnet ve Regtest üzerinde **`nAdamThresholdModelD = 5`**, Testnet üzerinde **`3`** olarak tanımlıdır. Blok $t \ge 120\text{ sn}$ gecikirse `GetAdamEffectiveThreshold` eşiği her `60 sn`'de `1` gevşeterek **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`** tabanına indirir.
* **Seçilen Koordinatör**: Aktif Masternode'lar mevcutken (`!masternodeKeys.empty()`), birincil Koordinatör `ADAM_VRF_KEY_MATURITY = 100` blok olgunluğa ulaşmış Aktif Masternode'lar arasından (`maturedMns`, hiç olgunlaşmış yoksa `allMns`) `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` üzerinden tekdüze deterministik olarak seçilir ve `10` koltuklu `vAdamMiners` listesinden tamamen ayrıdır (`0` MN varken soğuk başlangıç yedeği madenci havuzundan seçer).
* **Otomatik 1-Blok Gecikmeli `"KTLQ"` Makbuzu ve Zorunlu LLMQ**: `nAdamQuorumEnforcementHeight = 200` (Mainnet; Testnet/Regtest `0`) ve `nTreasuryGovernanceStartHeight = 200` (Mainnet/Testnet; Regtest `100`) geçerlidir; 1-blok gecikmeli `"KTLQ"` LLMQ makbuzları `IsModelDActive(nHeight - 1)` ve `RegTest || (H-1) > nAdamQuorumEnforcementHeight` üzerinden **`H-2`'de `>= 5` geçerli DIP3 MN mevcutken Mainnet'te Blok `202+`** (`Testnet/Regtest`'te **`201+`**) yüksekliğinde zorunlu olarak devreye girer.
* **Tarihsel Not (Versiyon 11 Fallback Mode)**: Önceki sürümlerde (`v1.x–v2.2`) ayrı `UPGRADE_ADAM` / `UPGRADE_POMBL` kapılarıyla yönetilen Versiyon 11 Fallback Mode ve `nAdamDifficultyShiftV1 = 10`, `v2.3.1.0` ile kaldırılarak doğrudan Blok `200` `UPGRADE_MODELD` (Versiyon `12`) geçişi altında konsolide edilmiştir.

### C. Konsolide `3` Girdili `Consensus::UpgradeIndex` ve Ağ Parametreleri
`src/consensus/params.h` ve `src/consensus/upgrades.cpp` içindeki yükseltme tablosu **`3` temiz enum girdisiyle** çalışır (`v2.6.0.0`, `develop`, `71013`):
1. **`Consensus::BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0`)**: Temel ağ ve Blok `1`'den itibaren kalıcı tüm protokol kuralları (`SegWit/Taproot`, `OP_CTV`, KTIP-0013 `v3` + `shmnoffer` `71011` + `shmnjoin`/`shmnocancel` `71013`, `UTXO Hijyeni`, `Uyarlanabilir Kayıt PoW`, `KTDIP3`, `KTIP-0015 rewarddb`).
2. **`Consensus::UPGRADE_MODELD` (`"ModelD"`, Blok `200`)**: Birleşik Blok-`200` Hibrit Geçiş Epoku (`PoS/PoL v12`, `BIP65` CLTV, `TimeProtocolV2`, P2PKH blok imzaları, `Stake Min Depth v2`, `10` koltuklu ADAM/PoMBL, PoBLS koordinatör devri, KTIP-0016 `45/35/20` ekonomisi; Mainnet `202+` / Testnet & Regtest `201+` otomatik `"KTLQ"` makbuzları).
3. **`Consensus::UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NO_ACTIVATION_HEIGHT = -1`)**: Standart test ve yükseltme çerçevesi yer tutucusu.

*(Tarihsel evrim notu: Daha önce ayrı enum girdisi olarak bulunan `UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM` ve `UPGRADE_POMBL` bayrakları `v2.3.1.0`'da kaldırılmış olup artık `Consensus::UpgradeIndex` üyesi değildir.)*

| Ağ | `BASE_NETWORK` | `UPGRADE_MODELD` (Std V12 / PoS / Model D) | `UPGRADE_TESTDUMMY` | `nAdamThresholdModelD` (`taban`) | `nStakeMinDepthV2` | `nAdamQuorumEnforcementHeight` / `"KTLQ"` | Hedef Blok Süresi |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **Mainnet** | `ALWAYS_ACTIVE` (`0`; Blok `1+` kuralları) | Blok `200` | `-1` (Kapalı) | `5` (`3`) / `10` koltuk (`5 CL + 5 Free`) | `600` onay (`#602+` canlı PoS) | `200` / Blok `202+` | `30` saniye |
| **Testnet** | `ALWAYS_ACTIVE` (`0`; Blok `1+` kuralları) | Blok `200` | `-1` (Kapalı) | `3` (`3`) / `10` koltuk (`5 CL + 5 Free`) | `30` onay | `0` / Blok `201+` | `30` saniye |
| **Regtest** | `ALWAYS_ACTIVE` (`0`; Blok `1+` kuralları) | Blok `200` | `-1` (Kapalı) | `5` (`3`) / `10` koltuk (`5 CL + 5 Free`) | `2` onay | `0` / Blok `201+` | `10` saniye |

### D. Bulmaca Zorluğu Bit Kaydırma (Bit-Shift) Parametreleri
Farklı blok yüksekliklerinde dinamik ve yapılandırılabilir zorluk ölçeklendirmesini korurken, ağ üzerinde bulmaca çözümlerinin "yanlış pozitif seline" (false-positive flood) yol açmasını önlemek için ADAM, `Consensus::Params` (`src/adam/adam_puzzle.cpp` ve `src/rpc/mining.cpp`) içinde tanımlanan **`nAdamDifficultyShiftV2 = 6`** zorluk bit kaydırma çarpanını uygular (Mainnet, Testnet ve Regtest üzerinde tanımlıdır).

Mainnet ve Testnet üzerinde Versiyon `12` bulmaca doğrulaması sırasında `scaledTarget` değeri, konsensüs hedefinin (`Target`) `nAdamDifficultyShiftV2` (`6`) bit sola kaydırılıp `powLimit` ile sınırlandırılmasıyla elde edilir (Regtest ortamı ise otomatik testler için `VerifyAdamSolution` ve `getblocktemplate` içinde hedef sınırını atlar ve `scaledTarget = ~UINT256_ZERO` değerini kullanır):

$$\text{scaledTarget} = \min\left(\text{Target} \ll \text{nAdamDifficultyShiftV2}, \text{powLimit}\right), \quad \text{nAdamDifficultyShiftV2} = 6$$

### E. Başlangıç Zorluk Limiti (powLimit)
1–199 arasındaki blokların çok hızlı kazılmasını (çatallanmaları) önlemek için, başlangıç zorluk hedefi `powLimit` şu şekilde ayarlanmıştır:

$$
\text{powLimit} = ({\sim}\text{UINT256}\underline{\hspace{0.4em}}\text{ZERO}) \gg 20
$$

Mainnet ve Testnet üzerinde bu değer tam olarak `1/2^20`'dir (genesis bloğunun `0x1e0ffff0` olan `nBits` değerine eşdeğerdir). Bu, blokların genesis'ten itibaren doğal olarak yaklaşık 30 saniye aralıklarla yerleşmesini sağlayarak düğümlerin kararlı P2P bağlantıları kurmasına ve birleşik bir zincir ucunu (chain tip) sürdürmesine olanak tanır.

---

## 3. Doğrulanabilir Rastgele Fonksiyon (VRF) ve Rolling Seed Yapısı

Madencilerin blok $H$ hash'ini manipüle etmek için işlemleri veya nonce'ları değiştirmesini ve böylece blok $H+1$ için yapılacak lider seçimini saptırmasını (yani **grinding saldırılarını**) önlemek amacıyla ADAM, bir **Doğrulanabilir Rastgele Fonksiyon (VRF) Rolling Seed** modeli uygular.

### Matematiksel Formülasyon
`Consensus::UPGRADE_MODELD` yükseltmesinin (`H >= 200`) aktif olduğu herhangi bir $H$ blok yüksekliği için:

$$\text{Seed}_H = \text{Hash}\left(\text{Seed}_{H-1} \mathbin{\Vert} \text{VRFProof}_{H-1}\right)$$

Burada:
* $H$ yüksekliğindeki seçim seed'i ($\text{Seed}$), blok $H+1$ için liderleri belirlemek üzere kullanılır.
* $H-1$ yüksekliğindeki VRF kanıtı ($\text{VRFProof}$), $H-1$ bloğunun seçilen **Koordinatörü** tarafından $H-2$ yüksekliğindeki önceki seed üzerinde üretilen deterministik imzadır: kayıtlı **KTDIP3** Masternode'lar (`nHeight >= 1`) doğrudan zincir üstü kayıtlı `blsPubKeyOperator` anahtarıyla imzalarken (`SignBLSOperatorOnly` / `VerifyAdamOrDip3Signature`, boş `ecdsaSig`), MN-dışı madenciler (yalnızca `0` Aktif MN içeren soğuk başlangıç durumlarında) hibrit BLS12-381 + ECDSA fallback mekanizmasını (`SignBLSWithECDSAFallback` / `VerifyBLSWithECDSAFallback`) kullanır. Blok `1`'den itibaren tüm `Coin-Lock` (`250 KRISTA`) ve `Free Entry` (`0 KRISTA`) madenci kayıtları çıktı betiklerinin başına `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` eklemek ZORUNDADIR (`bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls`), `VerifyAdamOrDip3Signature` imzalamayı yalnızca o kayda sabitlenen BLS anahtarıyla sınırlar ve **`ADAM_VRF_KEY_MATURITY = 100` blok** (`src/adam.h`) ile `consensus.nProUpRegCooldownBlocks = 100` (`nOperatorKeyHeight` üzerinden `ProUpRegTx` operatör anahtar rotasyonlarında `bad-proupreg-cooldown`) yeni kayıtlı veya döndürülmüş anahtarların olgunlaşmadan Koordinatör VRF / PoBLS yedek önceliğine girmesini önler.
* Hibrit şemada doğrulayıcı BLS açık anahtarını ECDSA özel anahtarıyla yetkilendirirken (`48` baytlık BLS anahtarı + `96` baytlık PoP doğrudan kayıt çıktısına ve `blockHash` + aktif-zincir yüklemi izleyen çatal-farkındalıklı `PinnedBLSEntry` yapısına sabitlenir), KTDIP3 `blsPubKeyOperator` anahtarını doğrudan `ProRegTx` / `evodb` içinde bağlar. Her iki yol da verilen seed için tekil ve deterministik bir BLS imzası üretir; bu da rolling seed yapısını Koordinatör imzalayıp yayınlayana kadar tamamen değiştirilemez ve tahmin edilemez kılar.

### Düğüm Seçimi (SSLE) ve KTIP-0016 3 Katmanlı Rol Ayrımı
Madencilerin ve koordinatörün seçimi `src/adam/adam_election.cpp` içindeki `SelectAdamNodes()` tarafından gerçekleştirilir:
1. Aktif düğüm havuzu (`GetAdamMinerPool`: kayıtlı KTDIP3 Masternode listesi, aktif `250 KRISTA` Coin-Lock madencileri ve aktif `0 KRISTA` Free Entry / Bootstrap madencileri) derlenir. **KTIP-0016 katı rol ayrımı** gereğince `SelectAdamNodes`, `masternodeKeys` kümesindeki tüm Aktif Masternode anahtarlarını `minerPool` dışına çıkarır; Masternode'lar yalnızca LLMQ, Pasif MN ve PoBLS Koordinatörlüğü görevlerini üstlenir.
2. Seçim havuzu ağa bağlıdır:
   * **Mainnet & Testnet**: Havuz, aktif Masternode'lardan ve aktif kayıtlı MN-dışı madencilerden dinamik olarak oluşturulur. Bununla birlikte, aktif kayıtlar tam olarak kurulmadan önce blok üretiminin kararlı kalmasını sağlamak amacıyla, blok yüksekliği bootstrap limitinin altında olduğu sürece (Mainnet üzerinde `nAdamBootstrapLimit = 2.500`, Testnet üzerinde `100.000` blok), ağ, blok `1..199` arasındaki blok üreticilerini (coinbase çıktıları) reorg-güvenli blok-hash anahtarlı önbellekten tarar ve MN-dışı açık anahtarlarını (`GetAdamMinersCount + 2 = 12` sınırına kadar) madenci havuzuna ekler.
   * **Regtest**: Havuz, 10 koltuklu Model D komitesi, Koordinatör ve yedek yuvalar için otomatik testleri kolaylaştırmak amacıyla `20` adet deterministik bootstrap açık anahtarı (`0..19`) içerir:

     $$
     \text{Pool}_{\text{bootstrap}} = \lbrace \text{DeterministicPubKey}_0, \dots, \text{DeterministicPubKey}_{19} \rbrace
     $$

3. **Rolling seed'e dayanarak MN-dışı madenci havuzundaki her bir düğüm için benzersiz bir hash sırası (hash rank) hesaplanır**:

   $$\text{Rank}_i = \text{Hash}\left(\text{Seed}_H \mathbin{\Vert} \text{PubKey}_i\right)$$

4. **Madenci havuzu, $\text{Rank}_i$ değerlerine göre artan düzende sıralanır**.
5. **Katı 3 Katmanlı Rol Ayrımı (`0 -> 250 -> 4.200 KRISTA`) ve `10` Koltuklu (`5` Coin-Lock + `5` Free Entry) Komite Seçimi (`ElectDualTrackValidators`)**:
   `UPGRADE_MODELD` (Blok `200`) ile ağ birbirinden kesin çizgilerle ayrılmış 3 rol ve `ADAM_MODELD_MINERS_COUNT = 10` madenci koltuğu çalıştırır:
   * **Katman 1 — Masternode'lar (`4.200 KRISTA`, KTDIP3, `0` Madenci Koltuğu)**: `SelectAdamNodes`, `masternodeKeys`'i `minerPool`'dan tamamen hariç tutar; Masternode'lar `block.vAdamMiners` veya yedek madenci kuyruğunda asla yer almaz. Yalnızca dinamik `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQ imzalama (`floor(2N/3) + 1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`, 1-blok gecikmeli `"KTLQ"` makbuzu, net havuzun `%35`'ı yalnızca imzacılara), Pasif MN (`%10`) ve PoBLS Koordinatörlüğü (PoS bloklarında `%3` Koordinatör payı) rollerini yürütürler.
   * **Katman 2 — Coin-Lock Madencileri (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5` koltuk [`%17,5` net havuz])**: `250 KRISTA` CLTV zaman kilitli teminat (`100+` onaylı girdi zorunluluğu, blok başına en fazla `1` tx [`ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1`], tx başına en fazla `1` kayıt çıktısı; Mainnet `2.880` blok, Testnet/Regtest Model D sonrası `100` blok kilit süresi) sunan madencilere **`5` ayrılmış koltuk** tahsis edilir (Dönem 0'da çözülen koltuk başı `%3,50` = `0,55335000 KRISTA`).
   * **Katman 3 — Free Entry Madencileri (`ADAM_MODELD_FREE_TRACK_QUOTA = 5` koltuk [`%17,5` net havuz])**: `0 KRISTA` (`Zero-Coin PoW`) ve `1..199` Bootstrap madencilerine **`5` kalıcı izinsiz koltuk** tahsis edilir (Dönem 0'da çözülen koltuk başı `%3,50` = `0,55335000 KRISTA`). `Free Entry` kayıtları Blok `1`'den itibaren kalıcı olarak açıktır: `MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150` aktif anahtar kapasitesi, `"SYBILV4"` etki alanı (`Hash(challenge || blsPubKey)`) ile uyarlanabilir 7-seviyeli `HashX11KVS` PoW (Mainnet **`15–19` bit** [`0–14: 15`, `15–34: 16`, `35–69: 17`, `70–109: 18`, `110+: 19`], Testnet **`12–16` bit**, Regtest **`8–12` bit**; `pindexChallenge` havuz sayısına kilitli), `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` sabitlemesi, reorg-güvenli blok-hash anahtarlı LevelDB `"adamregcache_v5"`, **`20` blokluk** challenge tazelik penceresi (`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3`) ve Mainnet'te **`240` blokluk** (Model D sonrası Testnet & Regtest'te `50` blokluk) kiralama ömrü uygular.
   * **`10 KRISTA` PoW-Lock Kaldırılması**: Ara katman olan `10 KRISTA` Fonlu `PoW-Lock` `v2.3.1.0` (KTIP-0016) ile kaldırılmıştır. Sıfır olmayan (`txout.nValue > 0` veya `!IsZeroCoinPoWTransaction`) tüm `MatchPoWLockRegistration` çıktıları `CheckTransaction` (`src/consensus/tx_verify.cpp`), mempool (`AcceptToMemoryPoolWorker`), `CheckBlock` ve `ConnectBlock` (`src/main.cpp`) katmanlarında koşulsuz olarak **`"bad-txns-powlock-deprecated"`** ile reddedilir (`MatchPoWLockRegistration` yalnızca `0 KRISTA` Free Entry için korunmuştur).
   * **Çift Yönlü Taşma (Bidirectional Spillover)**: `ElectDualTrackValidators` içinde `Coin-Lock` adayı `5` koltuktan azsa boş koltuklar `Free Entry / Bootstrap` madencilerine devredilir; tersine `Free Entry / Bootstrap` adayı `5` koltuktan azsa boş koltuklar kalan `Coin-Lock` adaylarına devredilir (toplam `10` koltuk hedefi ve `Coin-Lock` $\to$ `Free Entry` yedek kuyruğu korunur).
   * **Bekleme Pencereleri ($3.000\text{ ms}$ / $1.000\text{ ms}$), Yedek Madenci Devri ($t \ge 60\text{ sn}$), Eşit Emeğe Eşit Kazanç & `45 / 35 / 20` Dağılımı**:
     - Regtest hariç, `CreateNewBlock` eşik sağlandıktan sonra geride kalan komite imzalarını toplamak için **`ADAM_SOLUTION_GRACE_WINDOW_MS = 3.000 ms`** (`10/10` çözüme kadar) ve LLMQ korum imzalarını toplamak için **`LLMQ_SIG_GRACE_WINDOW_MS = 1.000 ms`** bekleme penceresi uygular.
     - Bir bloğun üretimi $\ge 60\text{ sn}$ gecikirse (`ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS = 60`, `30 sn` slotlarla ilerleyen `ADAM_COMMITTEE_FALLBACK_SLOT_SECS`), sessiz koltuklar yalnızca **aynı kulvardaki** (`Coin-Lock -> Coin-Lock`, `Free Entry / Bootstrap -> Free Entry / Bootstrap`; yedek `poolIdx = 10 + s`) yedek madencilere devredilebilir.
     - **KTIP-0016 Model D Net Ödül Paylaşımı (`%93` Net Havuzda `45 / 35 / 20`) ve KTIP-0015 `rewarddb`**: Brüt blok ödülünden (Dönem 0'da `17,00 KRISTA`, Blok `2`'den başlayarak her `259.200` blokta `-%2,15` azalma, `2.880` blok/gün) `%7` (`1,19000000 KRISTA`) durumsuz `240`-blok epok Temel Hazinesi (`GetEpochBaseTreasuryPayout`) düşüldükten sonra kalan **`%93` Net Havuz (`15,81000000 KRISTA`)** kararlı durumda (`M >= 25` Aktif MN) **`45 / 35 / 20`** şeklinde dağıtılır; aktif KTDIP3 Masternode sayısı `M < 25` iken (`MODEL_D_LLMQ_RAMP_MNS = 25`), LLMQ havuzu doğrusal olarak **`%35 * max(1, M) / 25`** oranında ölçeklenir ve artan fark `1:1` ADAM madenci komitesine aktarılır (`%0` ek enflasyon):
       1. **Pasif Masternode (`%10,00`)**: `1,58100000 KRISTA`/blok (`4.553,28 KRISTA`/gün) — `rewarddb` içinde birikir.
       2. **Yalnız İmzacılara LLMQ Kuorumu (en fazla `%35,00`)**: `5,53350000 KRISTA`/blok (`M >= 25`, `15.936,48 KRISTA`/gün; `M < 25` iken `M/25` ölçekli) — 1-blok gecikmeli `"KTLQ"` makbuzundaki doğrulanmış her imzacıya eşit `35% / N` payı (artık satoshiler yalnızca `N/N` tamamı imzaladığında son imzacıya verilir); `rewarddb` içinde birikir.
       3. **ADAM Madenci Komitesi (`10` Koltuk, `%35,00+`)**: `5,53350000 KRISTA`/blok (`M >= 25` tabanı, `15.936,48 KRISTA`/gün; çözülen koltuk başı `%3,50` = `0,55335000 KRISTA` taban + varsa `M < 25` LLMQ artığı; `5` Coin-Lock = `%17,5` + `5` Free Entry = `%17,5`). **Eşit Emeğe Eşit Kazanç** ilkesiyle geçerli 33B sıkıştırılmış pubkey ile çözüm sunan (`!vAdamSolutions[i].empty()`) her koltuk kulvar ayrımı olmadan eşit `nPartSplitTotal / 10` payı alır (kalan satoshiler yalnız `10/10` çözüldüğünde verilir); `rewarddb` içinde birikir.
       4. **Blok Üreticisi (`%20,00` + `%100` tx ücretleri)**: PoW bloklarında **`%20,00`** (`3,16200000 KRISTA` + ücretler, anında `vout[0]` — eşleşen `rewarddb` ödemesiyle birleşir); PoS bloklarında **`%17,00` Staker** (`2,68770000 KRISTA` + ücretler, anında coinstake) + **`%3,00` PoS Koordinatörü** (`0,47430000 KRISTA`, `rewarddb` içinde birikir).
       5. **Sahipsiz / Çözülmeyen LLMQ & Madenci Koltukları (`nUnclaimedPartSplit`)**: **%50** anında sıfır-UTXO `OP_RETURN <"KTBRN">` Protokol Yakımı + **%50** Birikimli Hazine (`rewarddb`).
       6. **KTIP-0015 `rewarddb` Ödeme Kuralları**: Blok `1`'den itibaren aktif; Dönem 0 ödeme eşiği **`4,20000000 KRISTA`** (`max(0,01, GetBlockValue * 21 / 85)`), `2.880` blok (`24 saat`) hareketsizlik ödemesi (`>= 0,0001 KRISTA`), `259.200` blok (`90 gün`) toz altı (`< 0,0001 KRISTA`) yakım budaması (`OP_RETURN <"KTBRN">`), blok başına en fazla `16` ödeme, 1-blok gecikmeli FIFO.
     - **Güncel Zincir Üstü PoSe Puanlaması (`src/evo/deterministicmns.cpp`)**: Doğrulanmış `"KTLQ"` makbuzu LLMQ imzacıları (`vVerifiedLlmqSigners`) ve bloğu imzalayan aktif Koordinatör (`signingCoordKey`) **`-5` PoSe** iyileşmesi alır; **`+5` PoSe** cezası YALNIZCA zincir üstünde yedek tarafından değiştirilen kaçırılmış birincil Koordinatöre (`missedPrimaryCoordKey`) uygulanır; LLMQ imzalamayanlara **`0` ceza** verilir ve `nPoseReviveCooldownBlocks = 120` (Mainnet; `12` Testnet/Regtest) geçerlidir. Ayrıca LLMQ (`qblockprop`, yalnızca düğümün mevcut ucu `msg.block.hashPrevBlock` ile eşleştiğinde), $t \ge 60\text{ sn}$ anındaki birincil koltuk ikame vetosunun (`vAdamMiners[i] != vExpectedMiners[i]`) yanı sıra yerelde **`>= 5 sn`** süredir önbellekte bulunan (`mapAdamSolutionFirstSeen`) birincil madenci çözümünü atlayan önerileri ve `>= 5 sn` görülen `H-1` `"KTLQ"` imzacısını atlayan önerileri (`< 90 sn` blok boşluğunda) veto ederek `QUORUMSIGSHARE` imzalamayı reddeder.
     - **Eşik Gevşemesi ($t \ge 120\text{ sn}$)**: Blok üretimi $\ge 120\text{ sn}$ tıkanırsa (`ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS = 120`), `GetAdamEffectiveThreshold(nHeight, nTimeElapsed)` eşiği her `60 sn`'de `1` azaltarak temel **`nAdamThresholdModelD = 5`** (Mainnet & Regtest) değerinden **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`** tabanına indirir (Testnet'te temel eşik zaten `3` olduğundan sabit kalır). `ActiveProposalGuard` aynı ebeveyn blok üzerinde eşzamanlı PoW/PoS üretimini engeller.
6. **Masternode Öncelikli VRF Koordinatör Seçimi (`SelectAdamNodes` — `ADAM_MN_COORD_V6`)**:
   * **Aktif Masternode Havuzu Mevcutken (`!masternodeKeys.empty()`)**: Birincil Koordinatör, en az **`ADAM_VRF_KEY_MATURITY = 100` blok** kesintisiz kayıtlı/değişmemiş Aktif Masternode'lar (`maturedMns`; henüz olgunlaşmış MN yoksa tüm `allMns`) arasından **`SHA256D(adamSeed || "ADAM_MN_COORD_V6") mod |drawMns|`** ile tekdüze (uniform) deterministik olarak seçilir. `Coin-Lock` ve `Free Entry` madencilerinin Aktif MN mevcutken Koordinatör seçilme olasılığı `0`'dır.
   * **Soğuk Başlangıç / Regtest Yedeği (`masternodeKeys.empty()`, `0` Aktif MN)**: Yalnızca zincir üstünde hiç Aktif Masternode bulunmadığında birincil Koordinatör `minerPool` içindeki VRF sıralamasından seçilir (`olgunlaşmış Coin-Lock` $\to$ `Coin-Lock` $\to$ `Blok 1..199 Bootstrap` $\to$ en düşük VRF rank'lı madenci).

---

## 4. Blok Başlığı Uzantıları ve Serileştirme (Serialization)

`Consensus::UPGRADE_MODELD` (Blok `200`) aktif olduğunda, tüm bloklar **Versiyon 12** (`CBlockHeader::CURRENT_VERSION = 12`) blok yapısı kullanılarak serileştirilir. `src/primitives/block.h` dosyasındaki `CBlockHeader` sınıfı ADAM ve MPA/LLMQ alanlarıyla genişletilmiştir:

```cpp
class CBlockHeader {
public:
    static const int32_t CURRENT_VERSION = 12;
    // Legacy fields...
    int32_t nVersion;
    uint256 hashPrevBlock;
    uint256 hashMerkleRoot;
    uint32_t nTime;
    uint32_t nBits;
    uint32_t nNonce;

    // ADAM consensus fields (Version >= 12)
    std::vector<CPubKey> vAdamMiners;                  // Public keys of elected 10-seat ADAM committee miners (non-MN)
    std::vector<std::vector<unsigned char>> vAdamSolutions; // Serialized partial solutions (nonce + miner BLS signature)
    std::vector<unsigned char> vAdamVRFProof;          // Coordinator's VRF signature on previous seed
    std::vector<unsigned char> vAdamCoordinatorSig;    // Coordinator's signature on final block header hash

    // MPA / LLMQ consensus field (Version >= 12)
    std::vector<unsigned char> vQuorumSig;             // O(1) compact 99B aggregated BLS12-381 LLMQ signature
};
```

### 4.1 Hashing ve Serileştirme Sıralaması
Nihai blok başlığı hash'ini imzalayan ve `SER_GETHASH` sırasında (`GetHash()` dışında) tutulan `vAdamCoordinatorSig` ve `vQuorumSig` alanlarının aksine, `vAdamVRFProof` blok hash'i hesaplanmadan *önce* üretilir. `GetHash()` sırasında blok başlığı serileştirmesine dahil edilir, bu da VRF kanıtının başlığa kriptografik olarak kilitlenmesini sağlar.

### 4.2 Durumsuz Blok Hashing Zinciri (Stateless)
Blok hash'ini (`CBlockHeader::GetHash()`, `src/primitives/block.cpp`) hesaplamak için ADAM (`nVersion >= 12`), serileştirilmiş başlığı (`vAdamCoordinatorSig` ve LLMQ `vQuorumSig` `SER_GETHASH` ile hariç tutularak), $M = \text{vAdamMiners.size()}$ (`10` Model D madenci koltuğunun tamamı; $1 \le M \le 32$) adet ardışık 3-permütasyonlu hashing turundan oluşan bir zincir boyunca hash'ler *(tarihsel Versiyon 11 tek-geçişli Fallback hashing yolu `v2.3.1.0` ile kaldırılmıştır)*:

Her bir $i \in \lbrace 0, \dots, M-1 \rbrace$ turu için:
1. Önceki blok hash'inden ve tur endeksinden benzersiz bir tur hash'i türetilir:

   $$\text{roundHash}_i = \text{Hash}\left(\text{hashPrevBlock} \mathbin{\Vert} i\right)$$

2. İlk bayt $v_i = \text{roundHash}_i[0]$ elde edilir.
3. Tek bir ortak asal (coprime) çarpanı $m_i$ hesaplanır:

   $$m_i = v_i \mid 1$$

   Eğer $m_i < 3$ ise, $m_i = 3$ olarak ayarlanır. Bu, çarpanların $2^{256}$ değerine göre aralarında asal olmasını sağlayarak %100 entropiyi korur.
4. Tur hashing işlemi (**Versiyon 12 — 3-Permütasyon Zinciri**) gerçekleştirilir:
   - **Tur 0**:
     * `GetAdam3PermutationAlgos(hashPrevBlock, vAdamMiners[0])` ile `17` tek-geçişli algoritma arasından 3-permütasyon algoritmaları $\text{algo1}$, $\text{algo2}$, $\text{algo3}$ türetilir.
     * Hesaplama yapılır:

       $$H_0^{(3)} = \text{CalculateAdamPuzzleHash}(\text{algo3}, \text{SerializedHeader})$$

       $$H_0^{(2)} = \text{CalculateAdamPuzzleHash}\left(\text{algo2}, \left( H_0^{(3)} \times 1 \right) \pmod{2^{256}}\right)$$

       $$H_0 = \text{CalculateAdamPuzzleHash}\left(\text{algo1}, \left( H_0^{(2)} \times 1 \right) \pmod{2^{256}}\right)$$

     * Çarpan uygulanır:

       $$H_{\text{prev}} = (H_0 \times m_0) \pmod{2^{256}}$$

   - **Tur $i > 0$**:
     * `GetAdam3PermutationAlgos(hashPrevBlock, vAdamMiners[i])` ile 3-permütasyon algoritmaları $\text{algo1}$, $\text{algo2}$, $\text{algo3}$ türetilir.
     * Hesaplama yapılır:

       $$H_i^{(3)} = \text{CalculateAdamPuzzleHash}(\text{algo3}, H_{\text{prev}})$$

       $$H_i^{(2)} = \text{CalculateAdamPuzzleHash}\left(\text{algo2}, \left( H_i^{(3)} \times (i + 1) \right) \pmod{2^{256}}\right)$$

       $$H_i = \text{CalculateAdamPuzzleHash}\left(\text{algo1}, \left( H_i^{(2)} \times (i + 1) \right) \pmod{2^{256}}\right)$$

     * Çarpan uygulanır:

       $$H_{\text{prev}} = (H_i \times m_i) \pmod{2^{256}}$$

$M - 1$ turunun sonundaki nihai hash $H_{\text{prev}}$, blok hash'i olarak döndürülür.

---

## 5. Konsensüs Doğrulama Kuralları

Bir blok alındığında, `Consensus::UPGRADE_MODELD` (`nHeight >= 200`) aktifse, `src/main.cpp` ve `src/validation_adam.cpp` içindeki `CheckBlock()`, `CheckAdamBlockConsensus()`, `CheckAdamBlockLlmqRules()` ve `ContextualCheckAdamBlockHeader()` fonksiyonları aşağıdaki doğrulamaları zorunlu kılar:

1. **Versiyon Zorunluluğu ve Sürüm Düşürme (Downgrade) Koruması**:
   - `Consensus::UPGRADE_MODELD` (`nHeight >= 200` Mainnet, Testnet ve Regtest) aktif olduğunda hem `CheckAdamBlockLlmqRules` hem de `CheckAdamBlockConsensus` fonksiyonları `block.nVersion == 12` (`block.nVersion >= 12` ve `!= 12` ise ret) olmasını zorunlu kılar ve sürüm düşürme saldırılarını önlemek amacıyla diğer tüm sürümleri `bad-version` (`DoS = 100`) hatası ile reddeder.

2. **Madenciler ve Çözüm Boyutları (Versiyon 12 — `10` Koltuklu Model D Komitesi)**:
   - `vAdamMiners` boyutu tam olarak `GetAdamMinersCount(nHeight)` = **`10`** (`5` Coin-Lock + `5` Free Entry, çift yönlü taşma dahil; çevrimdışı IBD senkronizasyonunda `>= threshold`) değerine eşit olmalıdır. Masternode (`4.200 KRISTA`) anahtarları hiçbir zaman `vAdamMiners` içinde yer alamaz.
   - `vAdamSolutions` boyutu tam olarak `vAdamMiners.size()` (**`10`**) değerine eşit olmalıdır (`bad-adam-solutions-size`).
   - Koordinatör, `SelectAdamNodes` ($t \ge 45\text{ sn}$ sonrasında `GetAdamFallbackCoordinatorCandidates` + `GetAdamFallbackCoordinatorForSlot`) algoritmasından türetilir.

3. **VRF Kanıtı Doğrulaması**: `vAdamVRFProof`, önceki rolling seed $\text{Seed}_{H-1}$'e göre doğrulanmalıdır (`bad-adam-vrf-proof`) ve `VerifyAdamOrDip3Signature(..., BLSDomain::ADAM_VRF)` kullanılarak beklenen Koordinatörün açık anahtarıyla — kayıtlı **KTDIP3** `blsPubKeyOperator` anahtarıyla veya `0`-MN soğuk başlangıçta kayıt betiğine sabitlenen BLS anahtarıyla — eşleşen geçerli bir imza olmalıdır. Ayrıca `vAdamVRFProof` ve `vAdamCoordinatorSig` içindeki BLS açık anahtarlarının birebir eşleşmesi (`bad-adam-vrf-coord-bls-mismatch`) ve blok içi BLS kimlik tutarlılığı (`bad-intra-block-bls-key`) zorunludur.

4. **Seçim Yolu Doğrulaması (Election Path Validation)**: Çevrimdışı IBD dışı normal doğrulamada (ve Regtest'te), `ValidateAdamCommitteeForTime` komite açık anahtarlarının (`vAdamMiners[0..9]`) `SelectAdamNodes` çıktısıyla (veya $t \ge 60\text{ sn}$ sonrasında meşru aynı kulvar yedek devriyle) eşleştiğini doğrular (`bad-adam-miners`).

5. **Kısmi Çözümler Doğrulaması (Partial Solutions Validation)**:
   - `nHeight > nAdamQuorumEnforcementHeight` (Mainnet'te `200`, Testnet/Regtest'te `0`) için geçerli kısmi çözüm sayısı `GetAdamEffectiveThreshold(nHeight, nBlockTimeDiff)` fonksiyonunun belirlediği etkin çoğunluk eşiğini karşılamalıdır (`bad-adam-quorum`): temel eşik `nAdamThresholdModelD = 5` (Mainnet & Regtest; Testnet `3`) olup $t \ge 120\text{ sn}$ sonrasında her `60 sn`'de `1` gevşeyerek **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`** tabanına iner.
   - Her çözüm (`HasExactAdamSolutionEncoding`) bir `nonce` ve bir BLS `signature` (imza) olarak ayrıştırılır (`bad-adam-solution-invalid`).
   - **Versiyon 12 (Standart Mod)** bulmaca hash'i: Önceki bloğun hash'ine ve madencinin zorunlu **33 baytlık sıkıştırılmış açık anahtarına** dayanarak **`17` tek-geçişli algoritma arasından (`4.080` permütasyon, `X11KVS` hariç)** deterministik olarak 3 farklı hashing algoritmasını ($\text{algo1}$, $\text{algo2}$ ve $\text{algo3}$) seçen $\text{GetAdam3PermutationAlgos}(\text{hashPrevBlock}, \text{MinerPubKey}_i)$ kullanılır. Çözücü bu üç algoritmayı birleştirir:

     $$\text{PuzzleHash} = \text{algo1}\left( (\text{minerIdx} + 1) \times \text{algo2}\left( (\text{minerIdx} + 1) \times \text{algo3}(\text{Challenge}) \right) \right) \pmod{2^{256}}$$

     Burada $\text{Challenge} = \text{Seed}_H \mathbin{\Vert} \text{MinerPubKey}_i \mathbin{\Vert} \text{Nonce}_i$ şeklindedir.
   - `PuzzleHash`, `nBits` ile tanımlanan hedef zorluğu karşılamalıdır (Bölüm 2.D'de açıklandığı gibi Mainnet ve Testnet üzerinde $\text{scaledTarget} = \min(\text{Target} \ll 6, \text{powLimit})$).
   - İmza, `PuzzleHash`'i imzalayan `MinerPubKey_i`'ye ve kayda sabitlenen BLS anahtarına göre `VerifyAdamOrDip3Signature(..., BLSDomain::ADAM_SOL)` üzerinden doğrulanmalıdır.

6. **Koordinatör İmzası, PoW CoinStake Yasağı ve Deprecated PoW-Lock Reddi**: `vAdamCoordinatorSig`, `VerifyAdamCoordinatorSig` (`BLSDomain::ADAM_COORD`) kullanılarak nihai blok başlığı hash'ini imzalayan beklenen Koordinatörün (KTDIP3 `blsPubKeyOperator` veya soğuk başlangıçta sabitli BLS anahtarı) anahtarına göre doğrulanmalıdır (`bad-adam-coord-sig`). Bir PoW bloğuna (`!block.IsProofOfStake()`) dahil edilen her `IsCoinStake()` işlemi **`bad-cs-in-pow`** ile kesinlikle reddedilir. Ayrıca KTIP-0016 kapsamında sıfır olmayan (`txout.nValue > 0` veya `!IsZeroCoinPoWTransaction`) tüm `MatchPoWLockRegistration` çıktıları `CheckTransaction`, mempool, `CheckBlock` ve `ConnectBlock` içinde **`bad-txns-powlock-deprecated`** (`DoS = 100`) ile reddedilir.

---

## 6. Cüzdan ve RPC API Entegrasyonu

Geliştiricileri ve madencilik havuzu operatörlerini desteklemek amacıyla RPC API, işbirlikçi konsensüs ve 3 katmanlı rol ayrımı alanlarını dışarıya sunar (expose):

### `getblocktemplate` ve Madencilik RPC'leri
Harici madenci yazılımları (`cpuminer-opt -a adam`, `ccminer -a adam`), cüzdanda kayıtlı belirli bir MN-dışı madenci koltuğunu (`Coin-Lock` veya `Free Entry`) hedeflemek üzere `"mineraddress"` içeren bir JSON şablon isteği (`{"mineraddress": "<KRISTA_adresi>"}`) gönderebilir.
`nVersion >= 12` olduğunda `getblocktemplate`, çağrıyı yapan düğümün/adresin mevcut turdaki rolüne göre iki farklı yanıt modu sunar:
* **Harici Komite Bulmaca İş Yanıtı** (yerel cüzdandaki bir madenci anahtarı veya belirtilen `"mineraddress"` mevcut turda `10` koltuklu komiteye seçildiğinde ve bu uç için bulmacasını henüz çözmediğinde döner):
  * `capabilities`, `version` (`12` Standart PoMBL Modu), `previousblockhash`, `transactions` (`[]`), `bits`, `height`, `curtime`
  * `target`: Hex-kodlu 256-bit gevşetilmiş bulmaca hedefi (`scaledTarget = Target << 6`; Regtest'te `~UINT256_ZERO`).
  * `puzzleheader`: 80-bayt hex-kodlu bulmaca girdi ön eki (`32-bayt adamSeed || 0x21 || 33-bayt sıkıştırılmış myMinerKey || 10-bayt sıfır dolgusu || 4-bayt nonce yuvası`).
  * `powalgo`: Atanan 3-permütasyon bulmaca algoritması tanımı — `"<algo1>+<algo2>+<algo3>+<minerIdx>"` (örn. `"whirlpool+fugue+haval+0"`).
* **Bekleme Yanıtı** (yerel/belirtilen madenci anahtarı mevcut turda seçilmediğinde, mevcut uç için bulmacasını zaten çözdüğünde veya aktif havuz boş olduğunda döner — klasik BIP22 şablonuna düşmeden gereksiz CPU/GPU tüketimini önler):
  * `capabilities`, `version`, `previousblockhash`, `transactions` (`[]`), `height`, `curtime` ve `"status": "waiting_for_election"`.
* **Koordinatör Tam Blok Şablonu ve `getblock` JSON Alanları Ayrımı**:
  * `getblocktemplate` tam bir Koordinatör blok şablonu oluşturduğunda (`src/rpc/mining.cpp`), küçük harfli `adamminers` (hex-kodlu sıkıştırılmış açık anahtar dizisi), `adamsolutions`, `adamvrfproof` ve `adamcoordinatorsig` alanlarını döndürür.
  * `getblock` onaylanmış veya aday bir bloğu `blockToJSON` (`src/rpc/blockchain.cpp`) üzerinden serileştirdiğinde ise camelCase `vAdamMiners` (`EncodeDestination(miner.GetID())` ile Base58Check KRISTA adresleri dizisi), `vAdamSolutions`, `adamSeatAlgos` (her komite koltuğuna atanan 3-permütasyonlu algoritma dizgisi), `adamCoordinator` (çözümlenen Koordinatör KRISTA adresi), `vAdamVRFProof`, `vAdamCoordinatorSig`, `vQuorumSig`, `adamQuorumSigners` (`signedCount`, `quorumSize`, `threshold`, `verified` ve `signers` dizisi), `llmqReceipt`, `protocolBurn` ve `rewardLedger` alanlarını döndürür.
* **`registerminer` ve `getadammininginfo`**: `registerminer` komutu KTIP-0016 kapsamında yalnızca `'lock'` (`250 KRISTA` Coin-Lock) ve `'pow'` (`0 KRISTA` Free Entry Zero-Coin PoW) yollarını kabul eder (`10 KRISTA` PoW-Lock kaldırılmıştır). `getadammininginfo` RPC'si ise üst düzey `active_mns`, `llmq_ramp_target_mns` (`25`), `llmq_effective_pct`, `adam_effective_pct` alanlarıyla birlikte `masternode` (`seats: 0`, `role: "LLMQ (up to 35%, M/25 ramp) + Passive MN (10%) + PoBLS Coordinator (3% PoS)"`), `coin_lock` (`5` koltuk) ve `zerocoin_pow` (`5` koltuk, `pool_cap: 150`, uyarlanabilir zorluk) katmanlarının canlı metriklerini döndürür.

### `generate` RPC ve Qt Cüzdan Madenci Merkezi (Miner Hub)
`generate` / `setgenerate` RPC komutları ve **KristaTech-Qt Madenci Merkezi** (`MINER HUB` sekmesi, `MinerHubWidget`), ADAM blokları için işbirlikçi bulmaca çözümünü ve blok birleştirme sürecini yönetir. Geleneksel yüksek zorluklu hash yarışması yapmak yerine düğüm:
1. Dönen VRF tohumuna dayanarak yerel cüzdan/Masternode anahtarlarından hangilerinin `10` koltuklu Komite Madencisi veya Aktif MN Koordinatörü olarak seçildiğini belirler.
2. Seçilen tüm yerel madenci koltukları için hafif kısmi PoW bulmacalarını çözer ve `ADAMSOL` mesajlarıyla ağa yayar (ayrıca eş `VERACK` bağlantısında `CollectCachedAdamSolutionsForTip` ile güncel uca ait en fazla `MAX_ADAMSOL_SYNC_PER_PEER = 32` önbelleklenmiş `ADAMSOL` mesajını iletir ve uç geciktiğinde her `60s`'de bir yeniden yayınlar; `AutoRegisterMiner` aktif MN varsa `!amnodeman.GetActiveMasternodesCopy().empty()` kontrolüyle atlanır, MN-dışı düğümlerde `UPGRADE_MODELD` sonrası `Coin-Lock` [`< 5` koltuk / yenileme, `IsCoinLockStaggerTurn`] veya `Free Entry (0 KRISTA)` kaydı açar ve `v2.6.0.0` ile `CWallet::SweepExpiredCoinLockRegistrations` süresi dolmuş, onaylanmamış saf kendine-gönderim `TX_ADAM_COINLOCK` kayıt işlemlerini otomatik olarak terk edilmiş işaretler).
3. Koordinatör olarak seçildiyse çözümleri toplar, PoW Blok Üreticisi coinbase payını (`%20` + ücretler, `vout[0]`) doğrudan seçilen Koordinatörün kendi adresine (`4.200 KRISTA` KTDIP3 teminatlı bir Masternode ise `scriptPayout` ve varsa `scriptOperatorPayout` payına; eşleşen `rewarddb` ödemesiyle birleşik) yönlendirir, VRF kanıtını ve nihai blok özetini deterministik olarak imzalar (Model D aktif olduğunda aktif MN sayısına göre ölçeklenen LLMQ `vQuorumSig` — `floor(2N/3)+1`: **5'te 4, 9'da 7, 11'de 8 veya 15'te 11** — sertifikası alır; kalan Pasif MN `%10`, LLMQ `%35` ve Madenci `%35` payları KTIP-0015 `rewarddb` içinde birikir) ve tamamlanmış bloğu ağa sunar. Bağımsız **MINER HUB** üst çubuk sekmesi **Tam Ekran (`F11` / `Esc`)** izleme, tek tıkla CPU madenciliği, arayüzü dondurmayan tek tıkla `Free Entry (0 KRISTA)` / `Coin-Lock (250 KRISTA)` kaydı, `0 KRISTA -> PoS / 250 KRISTA -> 4.200 KRISTA` katılım merdiveni, `< 240` blok (`<= 24` blok kiralama) kalan/dolan kilitler için satır içi `Unlock & Renew` uyarısı, harici RPC madenci (`cpuminer`/`ccminer`) algılama, canlı komite rolü ve `ADAMSOL` rozetleri, sıralanabilir sütunlar, özel etiketler ve maskeli `cpuminer` komutu kopyalama özelliklerini sunar (`10 KRISTA PoW-Lock` kartı kaldırılmıştır).

---

## 7. Proof-of-Stake (PoS) Entegrasyonu ve İşbirlikçi PoS

ADAM, Proof-of-Stake (PoS) mekanizmasının yerine geçmez, aksine onunla entegre olarak PoS (`PoS + canlı öz-yenilemeli PoL 1x–3x` stake çekirdeği, `IsValidPoLSelfRenewal`) ile PoW'un (ADAM işbirlikçi madenciliği) birlikte çalıştığı bir **Hibrit İşbirlikçi PoS (Hybrid Cooperative PoS)** konsensüs mekanizması oluşturur.

Geleneksel PoS modelinde, blok üretimi yalnızca stake ağırlığına (cüzdanda tutulan coin miktarı) göre belirlenir. ADAM'da bu süreç, blok grinding'i, bencil staking'i ve hedefli lider DoS saldırılarını önlemek için işbirlikçi madenci-koordinatör doğrulama döngüsüyle birleştirilir.

### Staking ve İşbirlikçi Yaşam Döngüsü (Blok yüksekliği $\ge$ 200)

Birleşik yükseltme `Consensus::UPGRADE_MODELD` etkinleştirildiğinde (Mainnet, Testnet ve Regtest üzerinde **200. blok** yüksekliğinde; `Stake Min Depth v2` Mainnet'te `600` onay şartı koyduğundan ilk olgun PoS bloğu **`#602+`** itibarıyla canlıdır, Testnet'te `30` onay), blok üretimi saf İşbirlikçi PoW'dan, PoW işbirlikçi madenciliği ile PoS staking'in paralel olarak çalıştığı Hibrit İşbirlikçi PoS modeline geçer:

> [!IMPORTANT]
> **Tek İmzalı PoS Bloklarına İzin Verilmez:** Proof-of-Work (ADAM işbirlikçi madenciliği) asla sonlanmaz veya PoS lehine devre dışı bırakılmaz. KristaTech bünyesindeki her PoS bloğu hibrittir; seçilen `10` ADAM madencisi tarafından çözülen PoW bulmacalarının doğrulanmasını gerektirir ve hem stake edenin anahtarı (`vchBlockSig`) hem de seçilen ADAM koordinatörünün anahtarı (`vAdamCoordinatorSig`) ile çift imzalanmış (double-signed) olması gerekir. Tek imzalı bloklar, konsensüs doğrulama kuralları tarafından kesin bir şekilde reddedilir.

1. **En İyi Çekirdek UTXO Seçimi (`CWallet::CreateCoinStake`)**:
   Cüzdanın staking iş parçacığı (`ThreadStakeMinter` / `CWallet::CreateCoinStake`, `src/wallet/wallet.cpp`), uygun tüm UTXO'ları (`nStakeMinDepthV2`: Mainnet `600` / Testnet `30` / Regtest `2`) `STAKE_SCAN_BATCH_SIZE = 256` gruplarıyla tarar ve coin ağırlığı ile `1x–3x` PoL kilit çarpanına göre `IsBetterPoSKernelScore` (`src/kernel.cpp`: önce daha erken `nTime`, ardından en küçük 320-bit `a.hashKernel * b.nStakeWeight`) sıralamasıyla en iyi `MAX_BEST_STAKE_CANDIDATES = 4` adayı belirler.
   
2. **İşbirlikçi Bulmaca Toplama ve Dönüşümlü Slot Açılış Önceliği**:
   Her 15 saniyelik `TimeProtocolV2` slot açılışında (`src/miner.cpp` içindeki `ADAM_SLOT_PRIORITY_WINDOW_MS = 2500` ms), PoW ve PoS önceliği ebeveyn bloğun türüne göre (`pindexPrev->IsProofOfStake()`) dönüşümlü olarak verilir: önceki blok PoW ise PoS paydaşları beklemesiz (`0 ms`) başlarken PoW koordinatörleri (`BitcoinMiner` ve `TryAssembleCoordinatorBlockAsync`) `2500 ms` bekler; önceki blok PoS ise PoW koordinatörleri beklemesiz (`0 ms`) başlarken PoS paydaşları (`ThreadStakeMinter`) `2500 ms` bekler (öncelikli taraf bu pencerede blok üretmezse diğer taraf aynı 15 saniyelik slot içinde kesintisiz devreye girer). Staking iş parçacığı sırası geldiğinde geçerli bir çekirdek bulduğunda **Versiyon 12** aday blok şablonunu oluşturur.
   Paydaş (staker), `SelectAdamNodes` ($t \ge 60\text{ sn}$ durumunda `ResolveAdamCommitteeForTime`) aracılığıyla seçilen `10` madenciyi alır ve `mapAdamSolutionsCache` önbelleğinden kısmi PoW bulmaca çözümlerini toplar; etkin çoğunluk eşiği (`GetAdamEffectiveThreshold`: Mainnet'te `5 -> 3`, Testnet'te `3`) sağlanana kadar şablonun kesinleştirilmesi ertelenir.

3. **Birleşik Koordinatör PoS Müzayedesi ve Merkeziyetsiz Ortak İmzalama (`ThreadPoSCoordAuction`, `POSCOORDREQ` / `POSCOORDSIG`)**:
   - **Birleşik Müzayede (`src/adam/adam_pos_coord.cpp`)**: `ThreadPoSCoordAuction` aynı `(parentHash, targetCoordinator)` için hem yerel hem de uzak `POSCOORDREQ` adaylarını `-poscoordauctionms` (`DEFAULT_POS_COORD_AUCTION_WINDOW_MS = 800` ms varsayılan, azami `2000` ms, `MAX_CANDIDATES = 64`) penceresinde yarıştırır (`POSCOORDREQ` P2P hız sınırları: eş başı `32/15 sn` ve `/16` alt ağ başı `64/15 sn`) ve kazanan en iyi çekirdeği `AcquireCoordinatorProposalSlot` ile imzalar.
   - **Uzak Koordinatör (P2P Ortak İmzalama)**: Aktif Koordinatör ayrı bir Masternode düğümündeyse, paydaş `ComputePoSCoordRequestHash` özetini coinstake girdisinin ECDSA anahtarıyla imzalar (`SignPoSCoordRequest`) ve P2P ağı üzerinden çok sekmeli (multi-hop) yayılan bir `POSCOORDREQ` mesajı gönderir. Eş düğümler iletim öncesinde `CheckBlockTime`, `CheckBlock(..., fCheckSig=false)`, `ContextualCheckBlock`, `CheckProofOfStake` ve `ConnectBlock(..., fJustCheck=true)` kontrollerini yürütür; aktif Sıcak Koordinatör ise ek olarak `VerifyPoSCoordRequestAuth` ve `TestBlockValidity` kontrollerini doğrular, müzayede kazananı için `AcquireCoordinatorProposalSlot` yuvasını kilitler, `vAdamVRFProof` + `vAdamCoordinatorSig` imzalarını üretir ve P2P üzerinden `POSCOORDSIG` yanıtını yayınlar. Paydaş ardından aktif BFT LLMQ `vQuorumSig` sertifikasını (`RequestBlockQuorumSig`, **`4-of-5`..`11-of-15`**) talep eder. (PoS bloklarında Staker `%17,00 + %100` işlem ücretlerini anında coinstake çıktısında alırken, imzalayan Koordinatörün `%3,00` payı `rewarddb`'ye işlenir.)

4. **Stake Eden Blok İmzası (Çift Kilitleme)**:
   Tamamlanan blok, iki ayrı imza türü kullanılarak güvence altına alınır:
   - **ADAM İmzası (`vAdamCoordinatorSig`)**: İşbirlikçi PoW turunun ve VRF tohum geçişinin geçerliliğini onaylamak üzere aktif Koordinatör tarafından (yerel olarak veya `POSCOORDSIG` aracılığıyla) oluşturulur.
   - **PoS Blok İmzası (`vchBlockSig`)**: Stake edenin cüzdanı tarafından `SignBlock` kullanılarak oluşturulur (stake edilen UTXO'nun gizli anahtarı kullanılarak nihai blok hash'i imzalanır).

### Ağ Üzerinde Çift Doğrulama (Dual Validation)

Bir eş düğüm (peer) İşbirlikçi bir PoS bloğu aldığında, `CheckBlock` içindeki doğrulama kuralları her iki konsensüs kontrolünün de geçmesini zorunlu kılar:
1. **Proof-of-Stake Doğrulaması**: Düğüm, `coinstake` işlemini doğrular, kernel hash hedef zorluğunu kontrol eder ve stake edenin blok imzasını (`vchBlockSig`) doğrular.
2. **ADAM İşbirlikçi PoW Doğrulaması**: Düğüm, seçilen `10` madencinin kısmi PoW bulmaca çözümlerini ($T$ kuorum eşiğini karşılayan `vAdamSolutions`), Koordinatörün VRF kanıtını (`vAdamVRFProof`), Koordinatörün imzasını (`vAdamCoordinatorSig`) ve LLMQ kuorum imzasını (`vQuorumSig`, ayrıca Mainnet `202+` / Testnet & Regtest `201+` bloklarında `"KTLQ"` makbuzunu) doğrular.

---

## 8. LLMQ (Long-Living Masternode Quorums) ve Deterministik Kurul BLS Çoklu İmzaları

Standart Mod altında Versiyon 12 blok şablonlarını doğrulamak ve imzalamak için ağ, etkileşimli Feldman/Pedersen VSS/DKG turları yerine deterministik komite seçimi (`BuildDeterministicQuorum`) ve `BuildCompactQuorumSignature` / `FORMAT_COMPACT_AGG_BLS = 0x02` (flat 99 bayt O(1) birleşik BLS12-381 sertifikası; P2PK yedekleri için `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03`) kullanan **Deterministik Kurul BLS Çoklu İmzalı** **Uzun Ömürlü Masternode Kuorumlarına (LLMQ)** dayanır.

> [!NOTE]
> **Eşik Değerleri Arasındaki Fark:**
> **ADAM İşbirlikçi Madencilik Eşiği** (MN-dışı `10` madenci komitesinin `vAdamSolutions` çözümleri için uygulanan `10`'da `5` kuralı) ile **LLMQ İmza Doğrulama Eşiği** (Aktif Masternode'ların `vQuorumSig` blok imzası için uygulanan dinamik BFT süper çoğunluğu) karıştırılmamalıdır:
> * **ADAM Eşiği**: KTIP-0016 Model D kapsamında seçilen `10` MN-dışı madenciden (`5` Coin-Lock + `5` Free Entry) en az **`5`**'inin (`nAdamThresholdModelD = 5` Mainnet/Regtest üzerinde, `3` Testnet üzerinde; $t \ge 120\text{ sn}$ sonrasında her `60 sn`'de `1` gevşeyerek **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`** tabanına iner) PoW bulmaca çözümünü (`vAdamSolutions`) çözmüş ve göndermiş olmasını şart koşar. Bu kural ADAM işbirlikçi bulmaca doğrulama katmanına aittir.
> * **LLMQ Eşiği**: Blok hash'inin geçerli sayılabilmesi için aktif LLMQ Masternode üyelerinden en az `llmq::GetQuorumThreshold(N)` tanesinin — **`floor(2N/3) + 1`** (**`4-of-5`**, **`7-of-9`**, **`8-of-11`** veya **`11-of-15`**, `GetTargetQuorumSize` ile aktif Masternode sayısına göre dinamik ölçekli) — BLS12-381 anahtarlarıyla (KTDIP3 `blsPubKeyOperator` veya soğuk başlangıç yedeğinde `DeriveBLSFromCKey`, `BuildCompactQuorumSignature` / `CQuorumSignature` üzerinden `vQuorumSig` içine paketlenip `qsig.Verify(header.GetHash(), quorum, ...)` ile doğrulanarak) bloğu imzalamış olmasını şart koşar. Bu kural merkeziyetsiz blok doğrulama katmanına aittir.

### A. Kuorum Topolojisi ve Parametreleri
* **Kuorum Boyutu ve Eşiği**: `GetTargetQuorumSize` ve `llmq::GetQuorumThreshold(N)` (`src/llmq.cpp`) kapsamında her aktif LLMQ doğrulanmış aktif Masternode sayısına göre dinamik ölçeklenir ve **`floor(2N/3) + 1`** BFT süper çoğunluğunu uygular: `<25` MN için **`5`** (**`4-of-5`**), `25–49` için **`9`** (**`7-of-9`**), `50–99` için **`11`** (**`8-of-11`**) ve `>=100` MN için **`15`** (**`11-of-15`**).
* **Epoch Aralıkları ve Blok Bazlı Kuorum Rotasyonu**:
  - **Epoch Tohumu Aralığı (`quorumEpochInterval`)**: Mainnet'te her **`100` blokta** bir ve Testnet/Regtest'te her **`10` blokta** bir epoch tohumu yenilenir (`GetActiveQuorum`).
  - **Blok Bazlı Kuorum Rotasyonu**: Kuorum rotasyonu aktifleştiğinde (Mainnet'te **`>= 200`**, Testnet'te **`>= 200`** ve Regtest'te **`>= 800`** blok yüksekliğinde), `GetActiveQuorum` ve `ElectQuorumMembers` her blok yüksekliğinde `seedHeight = ((nHeight / quorumEpochInterval) * quorumEpochInterval) - 1` yüksekliğindeki epoch tohumunu kullanarak `BuildDeterministicQuorum(nHeight)` çalıştırır.
* **Kuorum İmzası Doğrulama Eşiği (`CQuorumSignature::Verify`) ve `"KTLQ"` Makbuzları**:
  - **Tüm Ağlar (Mainnet, Testnet, Regtest)**: `UPGRADE_MODELD` (Blok `200`) aktif olduğunda `CQuorumSignature::Verify`, `llmq::GetQuorumThreshold(quorum.members.size())` ile **`floor(2N/3) + 1`** BFT süper çoğunluğunu (**`4-of-5`**, **`7-of-9`**, **`8-of-11`** veya **`11-of-15`**) zorunlu kılar (`nHeight > nAdamQuorumEnforcementHeight` Mainnet'te `200`; `vQuorumSig` boşsa `missing-quorum-sig`). 1-blok gecikmeli `"KTLQ"` LLMQ makbuzları ise `IsModelDActive(nHeight - 1)` üzerinden **`201`** yüksekliğinde otomatik olarak zorunlu hale gelir.

### B. Aktif Masternode Filtreleme (%100 Zincir Üstü Deterministik Havuz)
- Kuorumlar ve doğrulayıcı seçimleri, yerel P2P bellek listesine (`mnodeman`) bağımlı olmaksızın %100 zincir üstü doğrulanmış Masternode durumundan — **`CDeterministicMNManager` (`evodb` KTDIP3)** — deterministik olarak seçilir.
- Zincir üstünde `< 5` doğrulanmış aktif Masternode kayıtlıysa, `ElectQuorumMembers` tüm gerçek Aktif Masternode'ları (`1..4`) kurulda kesin olarak korur ve yalnızca `5`'e kadar eksik kalan koltukları `src/llmq.cpp` içindeki kota-izoleli LLMQ yedek adaylarından (`GetAdamMinerPool(nHeight - 1, pView)`: **`LLMQ_FALLBACK_COIN_LOCK_CAP = 2`** ile en fazla **`2` Coin-Lock**, ardından `Bootstrap`, ardından `Zero-Coin Free Entry`, ardından taşan `Coin-Lock` — `10` koltuklu `5 CL + 5 Free` ADAM madenci komitesinden bağımsızdır) deterministik olarak doldurur.
- Mainnet, Testnet veya Regtest üzerinde kod içinde sabitlenmiş (hardcoded) herhangi bir anahtar kimliği (key ID) filtrelemesi veya yerel cüzdan kısıtlaması uygulanmaz, bu da tamamen merkeziyetsiz ve güven gerektirmeyen (trustless) bir konsensüs ortamı sağlar.

### C. Deterministik Epoch-Tohum Hash Sıralaması ve Blok Bazlı Canlılık Denetimi
Tüm düğümlerin kuorum üyeliği üzerinde %100 mutabakata varmasını sağlarken kuorum üyelerini hedefli DoS/DDoS saldırılarına karşı korumak amacıyla (`src/llmq.cpp` içindeki `ElectQuorumMembers`):
- Zincir üstü aktif her KTDIP3 Masternode'u (`evodb` yasaksız geçerli listesi ve `seedHeight - 1` anlık görüntü geçerliliği ile doğrulanır), epoch ADAM tohumu, kendi teminat UTXO çıktısı ve `proTxHash` değeri kullanılarak deterministik olarak puanlanır:

  $$\text{Score}_i = \text{SHA256D}\left(\text{Seed}_{\text{seedHeight}} \mathbin{\Vert} \text{collateralTxid}_i \mathbin{\Vert} \text{collateralVout}_i \mathbin{\Vert} \text{proTxHash}_i\right)$$

- Adaylar $\text{Score}_i$ değerine göre artan sırada dizilir ve **ilk $N$** aday (`nQuorumSize` $\in \{5, 9, 11, 15\}$) aktif kuorumu oluşturur. Zincir üstü aktif Masternode sayısı `5`'in altındaysa, `ElectQuorumMembers` gerçek Aktif Masternode'ları (`1..4`) korur ve yalnızca eksik koltukları `GetAdamMinerPool(nHeight - 1, pView)` içindeki kota-izoleli LLMQ yedek adaylarından (**`LLMQ_FALLBACK_COIN_LOCK_CAP = 2`** ile en fazla `2` Coin-Lock $\to$ `Bootstrap` $\to$ `Zero-Coin Free Entry` $\to$ taşan `Coin-Lock`) deterministik olarak doldurur.
- **Epoch Tohumu ve Blok Bazlı Canlılık**: Rotasyon aktifleştiğinde (`nHeight >= 200` Mainnet/Testnet, `>= 800` Regtest) `GetActiveQuorum`, `seedHeight = ((nHeight / quorumEpochInterval) * quorumEpochInterval) - 1` (`quorumEpochInterval = 100` Mainnet, `10` Testnet/Regtest) yüksekliğindeki deterministik epoch tohumunu kullanarak zincir üstü Masternode canlılığını **her blok yüksekliğinde** (`BuildDeterministicQuorum(nHeight)`) yeniden denetler (öncesinde `nTargetHeight = max(UPGRADE_MODELD, (nHeight / quorumEpochInterval) * quorumEpochInterval)` kullanılır). Böylece dönem boyunca kararlı epok kuorum kimliği korunurken teminatı harcanan veya PoSe cezasıyla yasaklanan düğümler anında rotasyon dışına çıkarılır.

---

## 9. Çevrimdışı Koordinatör Geri Çekilme Rotasyonu (`GetAdamFallbackCoordinatorForSlot`)

Birincil seçilen Koordinatörün çevrimdışı olması durumunda **Versiyon 12** bloklarında (`UPGRADE_MODELD`, Blok `200+`) zincirin kilitlenmesini önlemek amacıyla:

### A. Birincil Koordinatör Münhasırlık Penceresi ($t < 45\text{ sn}$)
Ebeveyn bloğun zaman damgasından itibaren geçen ilk **45 saniye** boyunca (`nBlockTimeDiff < ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45`):
* Hem `CheckBlock` (`src/validation_adam.cpp`) hem de blok üretimi (`src/miner.cpp`), `vAdamVRFProof` ve `vAdamCoordinatorSig` alanlarını **yalnızca** `SelectAdamNodes` tarafından seçilen birincil `expectedCoordinator` anahtarının (`SHA256D(adamSeed || "ADAM_MN_COORD_V6")`) imzalamasını zorunlu kılar. $t < 45\text{ sn}$ içinde yapılan erken yedek rotasyon denemeleri Koordinatör imzası doğrulamasından geçemez ve reddedilir (`bad-adam-coord-sig`).

### B. PoBLS XOR Sıralamalı Yedek Rotasyon ($t \ge 45\text{ sn}$)
`nBlockTimeDiff >= 45` saniye olduğunda, koordinatörlük yetkisi `GetAdamFallbackCoordinatorCandidates` ve `GetAdamFallbackCoordinatorForSlot` (`src/adam/adam_election.cpp`) aracılığıyla **30 saniyelik dilimlerle** (`FALLBACK_COORDINATOR_SLOT_SECS = 30`) döndürülür:
1. **Aday Havuzu (`GetAdamFallbackCoordinatorCandidates`)**: Zincir üstünde **`>= 2` Aktif Masternode** varsa, aday listesi KTIP-0016 rol ayrımını korumak üzere **yalnızca birincil Koordinatör dışındaki Aktif Masternode'lardan** oluşur (`10` koltuklu madenci komitesi Koordinatör yedeğine girmez). Yalnızca `< 2` Aktif MN mevcutsa kalan MN + `vExpectedMiners` (`10` madenci) havuza dahil edilir.
2. **VRF Olgunluğu ve PoBLS XOR Sıralaması (`RankValidatorsByPoBLSDistance`)**: Adaylar önce VRF anahtar olgunluğuna göre (`ADAM_VRF_KEY_MATURITY = 100` blok, `maturedKeys` öncelikli) ve ardından `ticketHash = Hash(adamSeed || candidateKey || nBlockHeight)` ile `targetHash = Hash(adamSeed || nBlockHeight)` arasındaki PoBLS XOR mesafesi $D_i = \text{ticketHash}_i \oplus \text{targetHash}$ artan sırada deterministik olarak sıralanır.
3. **`30s` Dilim Seçimi ve `5s` Sınır Toleransı**: `nRawSlot = (nBlockTimeDiff - 45) / 30` dilimi (`nSlotOffset = (nBlockTimeDiff - 45) % 30`) için aktif yedek Koordinatör (`activeFallback`) sıralı aday listesi üzerinden modüler olarak seçilir; `CheckBlock` ise 30 saniyelik slot geçişlerindeki küçük P2P yayılım gecikmelerini tolere etmek amacıyla `expectedCoordinator`, `activeFallback` veya 5 saniyelik sınır tolerans penceresi içinde (`nRawSlot > 0 && nSlotOffset < 5`) bir önceki dilimin `prevFallback` anahtarını geçerli kabul eder.
4. **`10`-Koltuklu Başlık Düzeninin Korunması**: Versiyon `12` bloklarında `vAdamMiners` her zaman tam `GetAdamMinersCount(nHeight)` (`10` madenci koltuğu / `vAdamSolutions.size() == 10`) düzenini korur; yedek Koordinatör `vAdamMiners` dizisinin boyutunu değiştirmeden doğrudan `vAdamVRFProof` ve `vAdamCoordinatorSig` alanlarını imzalar (ve zincir üstünde yerini aldığı `missedPrimaryCoordKey` `+5` PoSe cezası alırken imzalayan yedek Koordinatör `-5` PoSe iyileşmesi kazanır).

---

## 10. Konsensüs Kesinliği, Çatal Çözümü (Fork Resolution) ve Protokol Evrimi (`v1.4.5.9 – v2.6.0.0`)

### A. Deterministik Eşit İş (Equal-Work) Çatal Çözücü (`CBlockIndexWorkComparator`)
30 saniyelik işbirlikçi PoW/PoS hibrit zincirinde, ağ bölünmeleri veya eşzamanlı geri çekilme rotasyonları aynı yükseklikte ve eşit kümülatif zincir işine (`nChainWork`) sahip rakip bloklar üretebilir. `src/chain.h` içindeki `CBlockIndexWorkComparator`, `pa->nChainWork == pb->nChainWork` olduğunda yerel geliş sırasına (`nSequenceId`) bakmadan önce sayısal olarak daha küçük blok özetine (`pa->GetBlockHash() < pb->GetBlockHash()`) sahip blok indeksini deterministik olarak tercih eder; böylece ağ bölünmesi iyileştiğinde tüm düğümler anında (`< 1s` içinde) aynı kanonik zincir ucunda birleşir.

### B. LLMQ Çifte İmza Önleme (Anti-Equivocation) ve Çok Sekmeli (Multi-Hop) Gossip İletimi
* **Ebeveyn Blok Bazlı Slot Hizalı Çifte İmza Koruması (`llmq::AllowQuorumSignature` / `ComputeQuorumProposalSlot` / `mapSignedProposalByPrev`)**: `src/llmq.cpp` içinde her LLMQ kurul üyesi `mapSignedProposalByPrev[prevHash]` kaydını ve aday bloğun deterministik geri çekilme slotunu (`ComputeQuorumProposalSlot(prevTime, proposalTime)`) tutar. Bir kurul üyesi belirli bir `prevHash` üzerinde geçerli bir `PROPOSEBLOCK` imzaladığında, aynı slot içindeki rakip blok çifte imzalarını **`QUORUM_EQUIVOCATION_GUARD_SECS = 25`** saniye boyunca (`30s` PoBLS yedek rotasyon diliminden kesin olarak daha kısa tutularak saat sapmalarının slot geçişlerini kilitlemesini önler) engeller, bir üst slota (`nProposalSlot > prev.nSlot`) geçmeden önce en az **`QUORUM_MIN_SLOT_SETTLE_SECS = 15`** saniyelik yerel yerleşme süresi zorunlu kılar ve aynı slotta/aynı koordinatörden gelen rakip blok girişimlerini (`mapCoordProposals` — yalnızca birebir aynı `blockHash` yeniden yayınına izin verilir) reddeder. Yerleşme/koruma penceresi geçtikten sonra dahi önceki öneri `mapBlockIndex`'e girmiş veya eşik imza payına (`GetQuorumThreshold`) ulaşmışsa geçiş reddedilir ve elenen blok özetleri bir daha önerilemeyecek şekilde `rejectedBlocks` içinde izlenir. Bu sayede yedek kurul kilitlenmesi önlenirken rakip iki bloğun birden BFT korum sertifikası (`vQuorumSig`: **`4-of-5`..`11-of-15`** [`floor(2N/3)+1`]) alması imkansızlaşır.
* **Çok Sekmeli Gossip İletimi (`setSeenProposedBlocks`, `mapQuorumBlockSigs`)**: `PROPOSEBLOCK` (`qblockprop`) ve `QUORUMSIGSHARE` (`qsigshare`) P2P mesajları tekilleştirilerek tüm bağlı eşlere iletilir; böylece doğrudan (tek sekmede) bağlı olmayan korum üyeleri ve blok önericileri de öneri ve imza paylarını eksiksiz alır.
* **`ElectQuorumMembers` İçinde %100 Zincir Üstü (On-Chain) Yedek Havuz**: Zincir üstü aktif Masternode sayısı (`evodb` KTDIP3 yasaksız MN'ler) `5` değerinin altındaysa, `ElectQuorumMembers` fonksiyonu gerçek Aktif Masternode'ları (`1..4`) korur ve yalnızca `5`'e kadar eksik kalan koltukları bellek içi P2P `mnodeman` durumuna başvurmadan doğrudan zincir üstü `GetAdamMinerPool(nHeight - 1, pView)` kota-izoleli aday havuzundan (**`LLMQ_FALLBACK_COIN_LOCK_CAP = 2`** ile en fazla `2` Coin-Lock $\to$ `Bootstrap` $\to$ `Zero-Coin Free Entry` $\to$ taşan `Coin-Lock`) deterministik olarak tamamlar.

### C. Eski Zincir Üstü Masternode Heartbeat Ping Desteği ve Özel `OP_RETURN` Politikası *(v2.0.0.1 / `71001` ile Kaldırıldı)*
* **KTDIP3 (`evodb`) ve Standart `OP_RETURN` (`83 B`) Politikası:** Eski zincir üstü Masternode ping/delegasyon akışı (`ExtractOnChainMasternodePing`, `mnpingstate_v3`) ve `1000x` özel `OP_RETURN` iletim ücreti çarpanı lansman öncesinde `v2.0.0.1` (`71001`) ile kaldırılmıştır. Masternode kimlik ve canlılığı yalnızca zincir üstü KTDIP3 (`ProRegTx`, `ProUpServTx`, `ProUpRegTx`, `ProUpRevTx` `v2`/`v3`) üzerinden yürütülür; `CAdamBlsPinCache` `"adampinstate_v4"` ve kayıt önbelleği `"adamregcache_v5"` altında kalıcı tutulur; `GetMinRelayFee` ise yalnızca `dip3::IsProTxPayloadScript` (`<= 2.048 B`, `MAX_PROTX_PAYLOAD_SCRIPT_SIZE = 2048` `src/evo/deterministicmns.h`, `"KTDIP3"`) muafiyetiyle standart `MAX_OP_RETURN_RELAY = 83` bayt kuralını uygular.

### D. Kilitsiz (Lock-Free) Zincir Ucu Erişimi (`CChain::AtomicTip()`)
* `CChain` (`src/chain.h` / `src/chain.cpp`), `CChain::SetTip()` içinde güncellenen atomik bir `std::atomic<CBlockIndex*> pAtomicTip` işaretçisi tutar.
* `GetChainTip()` (`src/main.cpp`), `cs_main` kilidini almadan doğrudan `chainActive.AtomicTip()` değerini okur; böylece P2P mesaj işleme, RPC sorguları ve staking/madencilik iş parçacıkları arasındaki kilit çekişmesi (lock contention) ortadan kaldırılır.

### E. Merkeziyetsiz PoS Ortak İmzalama, Birleşik Müzayede ve Tek Dağıtıcılı Çözücü
* **Birleşik `ThreadPoSCoordAuction` ve `POSCOORDREQ` / `POSCOORDSIG` P2P Ortak İmzalama**: `CWallet::CreateCoinStake` (`STAKE_SCAN_BATCH_SIZE = 256`, `IsBetterPoSKernelScore` ile top `4` aday) ve `ThreadPoSCoordAuction` (`-poscoordauctionms` varsayılan `800 ms`, tavan `2.000 ms`, `MAX_CANDIDATES = 64`) hem yerel hem de uzak `POSCOORDREQ` (`32/15 sn` eş, `64/15 sn` `/16` hız sınırları) adaylarını yarıştırır; `VerifyPoSCoordRequestAuth`, `TestBlockValidity` ve `AcquireCoordinatorProposalSlot` ile çift PoW+PoS üretimini önleyip `POSCOORDSIG` yayınlar.
* **Sınırlandırılmış `mapFutureBlocks` Kriptografik Ön-Doğrulaması *(v2.0.0.1 / `71001` ile Kaldırıldı)*:** Spekülatif gelecek blok kuyruğu (`mapFutureBlocks`, `IsFutureBlockPreVerified`, `ProcessFutureBlocks`) `v2.0.0.1` (`71001`) ile kaldırılmış olup standart `MAX_FUTURE_BLOCK_TIME` reddi doğrudan uygulanır.
* **Tek Dağıtıcılı Strided Çözücü, Deterministik `DeriveBLSFromCKey` ve Yaşam Döngüsü Korumalı Koordinatör Birleştirme (`O2`–`O5` / `R42-F3`)**: Çok çekirdekli `BitcoinMiner` bulmaca aramasını mükerrer nonce taraması olmadan koordine eder, `AutoRegisterMiner` ve `registerminer` yollarını ortak `CMinerRegistrationSlotGuard` ve deterministik `DeriveBLSFromCKey` ile birleştirir, `TryAssembleCoordinatorBlockAsync` iş parçacığını `GenerateBitcoins` geçişlerinde ve `g_connman.reset()` sonrası kapanışta güvenli biçimde sonlandırır ve `ccminer` tarafına Versiyon 12 3-permütasyonlu bileşik bulmaca desteğini (`<a1>+<a2>+<a3>+<minerIdx>`) ekler.

### F. Tarihsel Evrim: Sertleştirme Katmanları (`UPGRADE_HARDENING_V4`) ve `ADAMSOL` P2P Yakınsaması
*(Not: Aşağıdaki maddeler `v1.5.x` tarihsel sertleştirme dönemine aittir; ilgili `UPGRADE_HARDENING_V4` enum bayrağı `v2.3.1.0`'da `BASE_NETWORK` altında konsolide edilerek kaldırılmış, `10 KRISTA PoW-Lock` ve `15` koltuklu MN+madenci karışık komitesi ise KTIP-0016 ile yenilenmiştir.)*
* **Tarihsel Sertleştirme Temeli (`v1.5.x`)**:
  - **LLMQ `floor(2N/3) + 1` ve Slot Hizalı Çifte İmza Önleme**: `llmq::GetQuorumThreshold(N)` (`4-of-5..11-of-15`), `QUORUM_EQUIVOCATION_GUARD_SECS = 25` ve `QUORUM_MIN_SLOT_SETTLE_SECS = 15` (`ComputeQuorumProposalSlot`, `rejectedBlocks`).
  - **VRF Anahtar Olgunluğu ve `ProUpRegTx` Bekleme Süresi**: `ADAM_VRF_KEY_MATURITY = 100` blok ve `consensus.nProUpRegCooldownBlocks = 100` (`bad-proupreg-cooldown`).
  - **Zorunlu BLS+PoP Madenci Kayıt Sabitlemesi ve PoW CoinStake Yasağı**: `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` (`bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls`), `"SYBILV4"` (`Hash(challenge || blsPubKey)`), LevelDB `"adamregcache_v4"`, `CAdamBlsPinCache` `"adampinstate_v4"` ve PoW bloklarında `IsCoinStake()` reddi (`bad-cs-in-pow`). *(Gönüllü `PoB` `burncache_v3`, `PoM` `1,25x` `v2.0.0.1` ile; `10 KRISTA` `PoW-Lock` `"POWLKv4"` ise `v2.3.1.0` ile kaldırılmıştır.)*
  - **R35-1 `5s` İhmal Vetosu ve `ADAMSOL` `VERACK` Eşitlemesi (`63475e416`)**: `mapAdamSolutionFirstSeen` (`>= 5s` önbelleklenmiş birincil çözüm atlamasına veto), `VERACK` üzerinde `MAX_ADAMSOL_SYNC_PER_PEER = 32` (`CollectCachedAdamSolutionsForTip`), `60s` tıkanma yeniden yayını (`ADAMSOL_REBROADCAST_INTERVAL_SECS = 60`) ve `!amnodeman.GetActiveMasternodesCopy().empty()` ile `AutoRegisterMiner` kilidi.

### G. Tarihsel Evrim: `v1.6.0.0` Protokol Temizliği (`PROTOCOL_VERSION = 70984`)
* **Merkezi Spork Alt Sisteminin Kaldırılması ve Birleşik `#200` Geçişi**: Tüm merkezi Spork kodu (`spork.*`, `sporkdb.*`, `rpc/spork.cpp`, `nSporkKey`) kalıcı olarak kaldırıldı, `consensus.strTreasuryPubKey` zincir parametrelerinde sabitlendi ve tarihsel Blok `1` / Blok `200` yükseltmeleri hizalandı (`v2.3.1.0`'da bu bayraklar `BASE_NETWORK` ve `UPGRADE_MODELD` altında konsolide edilmiştir).
* **Yedek Kurul Kilitlenme Çözümü (`#542`)**: `ComputeQuorumProposalSlot`, `ActiveProposalGuard::MarkBroadcastAttempted()` ve `CreateNewBlock`, `ThreadBitcoinMiner` ile `TryAssembleCoordinatorBlockAsync` genelinde yetkili yedek koordinatör devri eklendi.

### H. Tarihsel Evrim: `v2.1.0.0` Yerel SegWit, DKG Temizliği ve O(1) Kompakt BLS Kuorumları (`PROTOCOL_VERSION = 71002`)
*(Not: `UPGRADE_SEGWIT` bayrağı `v2.3.1.0`'da Blok `1` kalıcı kuralı olarak `BASE_NETWORK` altına alınmıştır.)*
* **BIP-141/143/144/173/341/350 Tam SegWit ve Yerel Tanık Taproot**: `NODE_WITNESS = (1 << 3)` servis biti, `CTransaction::CURRENT_VERSION = 2`, `MAX_BLOCK_WEIGHT = 8000000` (`WITNESS_SCALE_FACTOR = 4`), `wtxid` BIP-152 v2 kompakt bloklar, `kt1q...` (v0) ve `kt1p...` (v1 Taproot) `scriptWitness` izolasyonu (PoS coinbase'de `vout[0].IsEmpty()` + `vout[1]` `0xaa21a9ed`).
* **O(1) Kompakt 99B Kurul İmzaları (`src/llmq.{h,cpp}`)**: `BuildDeterministicQuorum` / `quorumEpochInterval`, tek argümanlı `llmq::GetQuorumThreshold(size_t)` ve `BuildCompactQuorumSignature` ile flat 99 baytlık `FORMAT_COMPACT_AGG_BLS = 0x02` (`1B format | 2B uint16_t nSignerMask | 96B aggSig`) + P2PK yedeği `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03`.

### I. Tarihsel Evrim: `v2.1.1.0` Hash-Taahhütlü 1-Blok Gecikmeli `KTLQ` Kurul Makbuzu (`PROTOCOL_VERSION = 71003–71004`)
*(Not: Tarihsel `UPGRADE_LLMQ_RECEIPT` bayrağı `v2.3.1.0`'da kaldırılmış olup `"KTLQ"` makbuzları `IsModelDActive(nHeight - 1)` üzerinden `UPGRADE_MODELD + 1` = `201` yüksekliğinde otomatik etkinleşir.)*
* **`txPayee` İçinde Hash-Taahhütlü 99B `"KTLQ"` Makbuzu**: `IsLlmqReceiptRequired` (`IsModelDActive(H-1)`, `(RegTest || (H-1) > nAdamQuorumEnforcementHeight)`, `H-2`'de `>= 5` DIP3 MN) aktifken `txPayee` sonuna `OP_RETURN <"KTLQ" (4B) || seri CQuorumSignature (99B)>` eklenir ve yalnız `H-2` DIP3 durumu + `H-1` başlık özetine karşı doğrulanır.
* **Yalnız İmzacılara Ödeme + Gecikmiş Pay Penceresi**: `ComputeModelDLlmqPayments` yalnızca `qsigReceipt.nSignerMask` imzacılarına ödeme yapar, imzasız koltukları `%50/%50` Yakım/Hazine'ye aktarır (`0` LLMQ PoSe cezası); `BroadcastLateQuorumSigIfNeeded`, `BuildBestPrevBlockQuorumSignature` ve `< 90 sn` blok boşluğunda `>= 5 sn` görülen `H-1` imzacısını dışlayan `KTLQ` önerisine veto uygulanır.

### J. Tarihsel Evrim: `v2.1.2.0`–`v2.1.3.1` UTXO Hijyeni ve Uyarlanabilir Kayıt PoW (`PROTOCOL_VERSION = 71004–71006`)
*(Not: Tarihsel `UPGRADE_UTXO_HYGIENE` ve `UPGRADE_ADAPTIVE_POW` bayrakları `v2.3.1.0`'da Blok `1` kalıcı kuralı olarak `BASE_NETWORK` altına alınmıştır.)*
* **Sıfır-UTXO `OP_RETURN <"KTBRN">` Yakımı, Blok İçi Birleştirme ve Durumsuz `240`-Blok Epok Temel Hazinesi (`src/masternode-payments.cpp`)**: Protokol yakımları `OP_RETURN <"KTBRN">` ile `chainstate` dışında tutulur (`nMoneySupply`'dan tek seferde düşülür), epok dışı `%7` Temel Hazine payları `nHeight % 240 == 0` bloklarında (`2 saat` Mainnet; `20` Testnet; `10` Regtest) O(1) dönem-gruplu tam sayı aritmetiğiyle (`GetEpochBaseTreasuryPayout`) ödenir ve `GetExpectedBlockMintLimit` ile doğrulanır.
* **Uyarlanabilir `HashX11KVS` Kayıt PoW (`adamregcache_v4`)**: Zero-Coin Free Entry (`0 KRISTA`, 150 havuz tavanı, `20` blokluk challenge penceresi, `240` blok kiralama) Mainnet `15–19` bit (`0/15/35/70/110`) uyarlanabilir zorluk ve reorg-güvenli blok-hash anahtarlı `vBootstrapBlockKeys` önbelleği (`adamregcache_v4`) eklendi.

### K. Tarihsel Evrim: `v2.2.0.0` — KTIP-0015 Deterministik Birikimli Ödül Defteri (`rewarddb`, `PROTOCOL_VERSION = 71007`)
*(Not: Tarihsel `UPGRADE_REWARD_LEDGER` bayrağı `v2.3.1.0`'da `BASE_NETWORK` altında Blok `1` kalıcı kuralına dönüştürülmüştür.)*
* **Doğrudan vs. Birikimli Ödeme Yönlendirmesi (`src/evo/rewardledger.{h,cpp}`, `src/masternode-payments.cpp`)**: PoW Üreticisi (`%20` + ücretler, eşleşen flush ile `vout[0]`'da birleşik), PoS Staker (`%17` + ücretler, `IsValidPoLSelfRenewal` CLTV korumalı ayrı coinstake çıktıları), durumsuz `240`-blok Temel Hazine (`%7`) ve `OP_RETURN <"KTBRN">` anında kalırken; Pasif MN, LLMQ imzacıları, ADAM madencileri, PoS Koordinatörü (`%3`) ve Sahipsiz Hazine payları `<datadir>/rewarddb` içinde `scriptPubKey` bazında birikir.
* **Emisyon Ölçekli Eşik, Hareketsizlik Ödemesi ve `L-1` Korunumu**: Mainnet eşiği `max(0,01 KRISTA, GetBlockValue * 21 / 85)` Dönem 0'da tam **`4,20000000 KRISTA`**dır (`-%2,15` çeyreklik azalmayla ölçeklenir); `>= 0,0001 KRISTA` bakiyeler **`2.880` blok (`24 saat`)** hareketsizlik sonrası otomatik ödenir; `< 0,0001 KRISTA` toz altı bakiyeler **`259.200` blok (`90 gün`)** sonrası `OP_RETURN <"KTBRN">` yakımıyla budanır; blok başına en fazla `16` ödeme 1-blok gecikmeli FIFO (`Tier 0` eşik $\to$ `Tier 1` hareketsizlik) ile işlenir ve `ComputeBlockRewardLedgerAccounting` + `GetExpectedBlockMintLimit` tam satoshi korunumunu zorunlu kılar.

### L. Tarihsel Kilometre Taşı: `v2.3.1.0` — KTIP-0016 Mimari Sadeleştirme, `15 -> 3` Konsolidasyon ve 3 Katmanlı Rol Ayrımı (`PROTOCOL_VERSION = 71009`)
* **Protokol & `15 -> 3` `Consensus::UpgradeIndex` Konsolidasyonu (`src/consensus/params.h`, `src/consensus/upgrades.cpp`)**: Yalnızca **`BASE_NETWORK`** (`ALWAYS_ACTIVE = 0`, Blok `1+` kalıcı kuralları), **`UPGRADE_MODELD`** (Mainnet/Testnet/Regtest Blok `200`; `"KTLQ"` makbuzu Mainnet `202+` / Testnet & Regtest `201+`, `nAdamQuorumEnforcementHeight = 200`, `nTreasuryGovernanceStartHeight = 200`) ve **`UPGRADE_TESTDUMMY`** (`-1`) bırakıldı; önceki tüm tekil yükseltme bayrakları enum'dan kaldırıldı (genesis hash, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` değişmedi).
* **Katı 3 Katmanlı Rol Ayrımı (`0 -> 250 -> 4.200 KRISTA`) ve `10 KRISTA PoW-Lock` Kaldırılması**:
  - **Masternode (`4.200 KRISTA`)**: `SelectAdamNodes` içinde `minerPool`'dan çıkarıldı (`0` madenci koltuğu); yalnızca LLMQ (en fazla `%35`, `M < 25` iken `35% * max(1, M) / 25` rampa), Pasif MN (`%10`) ve PoBLS Koordinatörü (`SHA256D(adamSeed || "ADAM_MN_COORD_V6")`, `45s` yalnız-MN yedek adayları `GetAdamFallbackCoordinatorCandidates`, PoS `%3`) olarak görev yapar; PoSe puanlaması `"KTLQ"` imzacılarına ve imzalayan Koordinatöre `-5`, yalnızca kaçırılan birincil Koordinatöre `+5`, LLMQ imzalamayanlara `0` ceza uygular (`nPoseReviveCooldownBlocks = 120`).
  - **`10` Koltuklu ADAM Madenci Komitesi (`5` Coin-Lock + `5` Free Entry)**: `%35+` net havuz (`17.5%` CL + `17.5%` Free taban; koltuk başı `0,55335000 KRISTA` Dönem 0'da), çift yönlü taşma ve `5 -> 3` gevşemeli eşik (`3` Testnet) ile yalnızca MN-dışı madencilerden oluşur.
  - **`10 KRISTA PoW-Lock` Kaldırıldı**: Sıfır olmayan tüm `MatchPoWLockRegistration` çıktıları consensus/mempool/miner/RPC/Qt genelinde **`"bad-txns-powlock-deprecated"`** ile reddedilir (`0 KRISTA` Free Entry korunur).
* **KTIP-0016 Model D `45 / 35 / 20` Dağılımı**: `%7` epok temel hazinesi sonrası net `15,81 KRISTA`: **`%10` Pasif MN + en fazla `%35` LLMQ + `%35+` ADAM `10` Madenci + `%20` Üretici (`PoW %20+fee` / `PoS %17+fee + %3 Koord.`)**; sahipsiz paylar `%50` `OP_RETURN <"KTBRN">` yakımı + `%50` `rewarddb` hazinesi olarak bölüştürülür.

### M. `v2.4.0.0` — KTIP-0013 Paylaşımlı Masternode'lar, Birleşik PoS Müzayedesi ve `adamregcache_v5` (`PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`, `SHMN_OFFER_PROTO_VERSION = 71011`) *(Tarihsel Temel)*
* **KTIP-0013 Rev 3 Emanetsiz Paylaşımlı Masternode'lar**: `OP_CTV`, `MuSig2`, `BIP-371/373` PSBT, `v3` `1..5` paydaşlı `protx` (`MAX_PROTX_PAYLOAD_SCRIPT_SIZE = 2048`), **Anında N-de-N Ortak Çıkış (`COOP_EXIT_SEQUENCE = 0xfffffffd`)** ve P2P **`shmnoffer`** açık teklif havuzu.
* **En İyi Çekirdek PoS Müzayedesi ve Önbellek Güncellemesi**: `CWallet::CreateCoinStake` `256`'lık tam UTXO taraması (`MAX_BEST_STAKE_CANDIDATES = 4`, `IsBetterPoSKernelScore`), `ThreadPoSCoordAuction` (`800 ms` varsayılan, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2.500 ms`, `POSCOORDREQ` `32/15 sn` & `64/15 sn`) ve reorg-güvenli **`"adamregcache_v5"`**.

### N. `v2.4.1.0` & `v2.5.0.0` — Acil Canlılık, LLMQ Devir Yedeği, Modernizasyon ve Güvenlik Dalgaları 1–3 (`PROTOCOL_VERSION = 71012`) *(Tarihsel Temel)*
* **Acil Duraksama Canlılığı (`v2.4.1.0`, Mainnet `nAdamEmergencyLivenessHeight = 12165` / Testnet & Regtest `1`, `71012`):** `300s` sonrasında (`300–359s -> 2`, `360–419s -> 1`, `>= 420s -> 0`) eşiği gevşetirken PoBLS VRF/BLS imzası ve `2/3` BFT LLMQ kesinliğini korur; KTIP-0016 sıcak/soğuk `gen=1` otomatik kaydını ve `zerocoin_pow` vade öncesi yenilemesini (`nZeroRenewWindow = 24`) düzeltir.
* **Dalga 3 LLMQ Dönem İçi Devir Yedeği (`nAdamQuorumResilienceHeight = 16600` Mainnet / `1` Testnet & Regtest):** PoSe-yasaklı MN'leri deterministik dışlar ve yükseklik-kapılı LLMQ dönem içi devir yedeğini (`src/llmq.cpp`) etkinleştirir.
* **Modernizasyon Faz 1–5.3B, Güvenlik Dalgaları 1A–3C ve `rewarddb` Çökme Kurtarma (`v2.5.0.0`):** OpenSSL tamamen kaldırılmıştır (`GetStrongRandBytes` CSPRNG); `-asmap`/BIP-155/339/330 Erlay/BIP-352 Silent Payments/RBF-TRUC-1P1C/SQLite3/BIP-380/HWI `--stdin`/AssumeUTXO, `CheckProofOfStake` disk-öncesi bayrak ve `DisconnectBlocks` sınır düzeltmeleri ile indeks-öncesi `rewarddb` çökme geri sarması (`make -C src check-security` + `505` Boost + `27` Qt6 + `21` fuzz hedefi) eklenmiştir.

### O. Güncel Spec: `v2.6.0.0` (`develop`, `bfe02fba2`) — KTIP-0013 P2P Paylaşımlı MN Pazaryeri ve Cüzdan Çekirdek Sertleştirmesi (`PROTOCOL_VERSION = 71013`)
* **KTIP-0013 P2P Pazaryeri (`src/evo/sharedmn.*`, `src/evo/sharedmnoffer.*`, `src/rpc/sharedmn.cpp`):** `shmnoffer` (`MSG_SHMN_OFFER = 21`, `SHMN_OFFER_PROTO_VERSION = 71011`), `shmnjoin` (`MSG_SHMN_JOIN = 22`, `SHMN_JOIN_PROTO_VERSION = 71013`) ve `shmnocancel` (`MSG_SHMN_OFFER_CANCEL = 23`, `SHMN_JOIN_PROTO_VERSION = 71013`) mesajları, `<datadir>/sharedmn_offers.dat` (`KTSM` v1) atomik kalıcılığı, 60 sn kayan pencereli DoS/hız sınırları ve 14 `sharedmn` RPC alt komutu (`MIN_PEER_PROTO_VERSION = 71012` korunur).
* **Cüzdan Çekirdeği ve Coin-Lock Hijyeni (`v2.6.0.0`, `96feddaf9`):** `WalletTxToJSON` içinde `confirms == 0` için açık `"abandoned"` boolean alanı, `ListTransactions` içinde yalnızca ücretli kendine-gönderim görünürlüğü, `AutoRegisterMiner` içinde `IsCoinLockStaggerTurn` ve süresi dolmuş, onaylanmamış saf kendine-gönderim `TX_ADAM_COINLOCK` kayıtlarını otomatik terk edilmiş işaretleyen `CWallet::SweepExpiredCoinLockRegistrations` eklendi.
* **Doğrulama Tabanı (`bfe02fba2`):** `76` Boost test paketi / `509` test vakası (`src/test/test_kristatech`), `2` Qt6 GUI test sınıfı / `25` açık `private Q_SLOTS` yöntemi (`29` QTest kontrolü, `src/qt/test/test_kristatech-qt`) ve `21` LibFuzzer hedefi (`src/test/fuzz_kristatech`).

