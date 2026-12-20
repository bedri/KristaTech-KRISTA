# Proof of BLS (PoBLS) Consensus: Konsensüs ve Teşvik Yapısı

Bu doküman, KristaTech (KRISTA) blokzinciri için geliştirilen **Proof of BLS (PoBLS)** konsensüs mekanizmasının kavramsal tasarımını, güvenlik analizini, üretim entegrasyonunu ve **v2.6.0.0** (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) ile birleşik 3-dönemli `UpgradeIndex` mimarisi (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`) kapsamındaki KTIP-0016 Model D (`%45/%35/%20`) ödül yapısını belgelemektedir.

---

## 1. Giriş ve Arka Plan

Geleneksel Proof of Work (PoW) yüksek enerji tüketimine yol açarken; standart Proof of Stake (PoS) ise zenginlerin daha çok kazandığı ("rich get richer") ve ağ kontrolünü kolayca ele geçirebildiği bir yapıya evrilebilir. 

**Proof of BLS (PoBLS)**, her blokta düğümlerin (peers) geçici (ephemeral) kriptografik anahtarlar üreterek katıldığı, merkeziyetsiz bir **kriptografik çekiliş (cryptographic lottery)** modelidir. Bu model, madencilik için yüksek işlem gücü gereksinimini ortadan kaldırırken, ağdaki tüm aktif katılımcılara adil bir blok üretme şansı sunar.

---

## 2. Adım Adım Çalışma Mekanizması (Kavramsal Tasarım)

> [!NOTE]
> **Kavramsal ve Üretim Yürütmesi Ayrımı (`v2.6.0.0`):** Bölüm 2–4, bağımsız PoBLS tasarımının kavramsal modelini ve tehdit analizini sunar. Bölüm 5.4 ise doğrudan üretim C++ uygulamasını (`src/adam/` modülleri [`adam_election.cpp`, `adam_puzzle.cpp`, `adam_registration.cpp`, `adam_cache.cpp`, `adam_pos_coord.cpp`], `src/llmq.cpp`, `src/crypto/bls.cpp`, `src/masternode-payments.cpp`, `src/evo/deterministicmns.cpp`, `src/evo/rewardledger.cpp`) belgeler: Kalıcı Blok-1 `BASE_NETWORK` kuralları ve `UPGRADE_MODELD` (`200`) altında KTDIP3 Masternode'lar (`4.200 KRISTA`) yalnızca zincir üstü kayıtlı `blsPubKeyOperator` anahtarıyla (`SignBLSOperatorOnly` / `VerifyAdamOrDip3Signature`, boş `ecdsaSig`) imzalar; MN dışı madencilerde (`250 KRISTA` Coin-Lock ve `0 KRISTA` Ücretsiz Katılım) deterministik `DeriveBLSFromCKey` anahtarları `secp256k1` (`VerifyStrictDER` + `blockHash` ve aktif-zincir yüklemi izleyen çatal-farkındalıklı `PinBLSPubKey`, artı zorunlu `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` madenci kayıt sabitlemesi) ile yetkilendirilir; `ComputePoBLSTicket` komite `ADAMSOL` çözümleri içinden özel anahtarı hash'lemeden `SHA256D(blsPubKey || blsSig || nBlockHeight)` biletini türetir; $t \ge 45\text{ sn}$ anında ise `GetAdamFallbackCoordinatorCandidates` $\ge 2$ Aktif MN varken PoBLS XOR yedeğini yalnızca Aktif Masternode'larla sınırlar (madenci yedeği yalnızca $< 2$ MN varken devreye girer) ve önbellekten bağımsız (`H-3`) ağırlıksız XOR mesafesi (`ComputePoBLSXORDistance`) ile `ADAM_VRF_KEY_MATURITY = 100` blok önceliğini koruyarak (`RankValidatorsByPoBLSDistance`) yedek koordinatörleri sıralar.

Ağdaki her blok döngüsünde (örneğin her 30 saniyede bir) kavramsal modelde şu adımlar izlenir:

### 2.1. Bilet Üretimi (Ticket Generation)
1. Her aktif cüzdan/düğüm $i$, o blok yüksekliği ($H$) için özel yeni bir geçici **BLS anahtar çifti** üretir:
   
   $$\text{BLS Keypair}_i = (sk_i, pk_i)$$
   
2. Düğüm, gizli anahtar (private key) ve açık anahtarın (public key) kombinasyonunu blok yüksekliği ile birleştirerek bir hash (bilet) oluşturur:
   
   $$T_i = \text{Hash}(sk_i \parallel pk_i \parallel H)$$
   
3. Düğüm, gizli anahtarını ağa ifşa etmeden sahipliğini kanıtlamak için, bir önceki bloğun hash değerini ($Hash$) bu yeni geçici anahtarla imzalar:
   
   $$\sigma_i = \text{Sign}_{sk_i}(Hash_{prev})$$
   
4. Düğüm, ağa açık anahtarını ($pk$), imzasını ($\sigma$) ve bilet hash'ini ($T$) içeren bir **PoBLS Katılım Mesajı** yayınlar.

### 2.2. Bilet Toplama ve Zaman Penceresi (Submission Window)
* Blok süresinin çok küçük bir diliminde (örneğin ilk 5-10 saniye içinde) tüm düğümler katılım mesajlarını ağa veya aktif **LLMQ Quorum** (Long-Living Masternode Quorum) düğümlerine gönderir.
* LLMQ üyeleri gelen tüm biletleri doğrular ($\sigma$ imzasının $pk$ ile uyuşup uyuşmadığını kontrol eder) ve listeler.

### 2.3. Kazananın Belirlenmesi (Winner Selection)
1. O blok için ağ tarafından belirlenen bir **Hedef Hash** ($T_{target}$) hesaplanır (Örn: Bir önceki bloğun hash değeri veya aktif VRF tohumu).
2. Toplanan geçerli biletlerin hedef hash'e olan mesafesi (XOR metriği veya mutlak fark) hesaplanır:
   
   $$D_i = |T_i \oplus T_{target}|$$
   
3. Hedef hash'e **en yakın** (en küçük $D$ mesafesine sahip) bileti üreten düğüm, o blok için **blok üretme hakkını (block production right)** kazanır.
4. LLMQ Quorum'u, en yakın mesafedeki kazananı doğrular ve ortak bir eşik imzası (threshold signature) ile onaylayarak ağa duyurur.

### 2.4. Blok Üretimi ve Doğrulama
* Kazanan düğüm, bloğu hazırlar. Coinbase işleminde kendi bilet detaylarını ($pk_i, \sigma_i$) sunar.
* Diğer düğümler bloğu aldıklarında, kazananın biletinin gerçekten de LLMQ tarafından toplanan ve hedefe en yakın bilet olduğunu doğrular ve bloğu zincire ekler.

---

## 3. Güvenlik ve Tehdit Analizi

### 3.1. Sybil Saldırıları (Sybil Attacks) ve Önleme Yolları
> [!WARNING]
> Bilet üretmek tamamen ücretsiz olursa, bir saldırgan AWS/GCP üzerinde 100.000 ucuz sanal sunucu açarak 100.000 bilet üretebilir ve her bloğu kazanma şansını %99'a çıkarabilir.

**Çözüm Önerileri:**
* **Masternode Tabanlı PoBLS:** Bilet gönderme hakkı sadece teminatı (4.200 KRISTA) olan aktif masternode'lara verilir. Bu durumda Sybil saldırısı yapmak, devasa miktarda KRISTA satın alıp kilitlemeyi gerektireceğinden ekonomik olarak imkansızlaşır.
* **Stake Ağırlıklı Mesafe (Stake-Weighted Distance):** Herhangi bir cüzdan bilet gönderebilir, ancak hesaplanan mesafe ($D_i$) cüzdandaki coin miktarı ile bölünür:
  
  $$D_{weighted} = \frac{D_i}{\text{Balance}}$$
  
  Bu sayede daha çok bakiyesi olan cüzdanların biletleri hedefe daha yakın hale gelir (hibrid PoS/PoBLS yapısı).

### 3.2. Nothing-at-Stake ve Ön-Hesaplama (Pre-computation) Saldırısı
> [!CAUTION]
> Bir düğüm, gizli anahtarı kendisi ürettiği için yerel olarak saniyede milyonlarca BLS anahtar çifti üretip, hedef hash'e en yakın olanı seçip sadece onu gönderebilir. Bu durum PoBLS'i bir anda işlemci gücüne dayalı klasik bir PoW yarışına dönüştürür.

**Çözüm Önerisi:**
* Bilet üretiminde kullanılan BLS anahtar çiftinin deterministik olarak düğümün sabit kimliğine (node ID/Masternode UTXO) ve bir önceki bloğun verilerine bağlı olması gerekir. Örneğin:
  
  $$pk_i = \text{DeriveKey}(sk_{node}, Hash_{prev})$$
  
  Düğümler rastgele anahtar üretemez; her düğümün o blok için üretebileceği sadece tek bir geçerli bilet olabilir. Bu, pre-computation yarışını tamamen engeller.

---

## 4. Performans ve Ağ Yükü

* Her blokta binlerce düğümün tüm ağa bilet yayınlaması ciddi bir ağ trafiğine (network congestion) neden olur.
* **LLMQ Çözümü:** Ağ, coğrafi veya topolojik olarak LLMQ Quorum'larına bölünür. Her düğüm biletini kendi bölgesindeki en yakın LLMQ masternode'una gönderir. LLMQ kendi içinde sadece en yakın ilk 5 bileti üst quoruma veya ana ağa iletir. Bu sayede ağ trafiği minimumda tutulur.

---

## 5. ADAM Konsensüsü ile Entegrasyon (ADAM + PoBLS Hibrit Yapısı)

PoBLS'in KristaTech'in çekirdek teknolojisi olan **ADAM (A Decentralized Approach Model)** kooperatif konsensüsü ile entegre edilmesi en üst düzeyde güvenlik, kesin rol ayrımı ve DDoS direnci sağlar.

### 5.1. Seçim Katmanı Olarak ADAM (Sybil Direnci ve Kesin 3-Kademeli Rol Ayrımı)
* **KTIP-0016 (`v2.6.0.0`, Blok `200` üzerinde `UPGRADE_MODELD`)** kapsamında KristaTech kesin 3-kademeli rol ayrımı (`0 -> 250 -> 4.200 KRISTA`) uygular:
  * **Masternode'lar (`4.200 KRISTA`, KTDIP3):** ADAM madenci komitesinden kesinlikle hariç tutulur (`SelectAdamNodes`, `masternodeKeys` kümesini `minerPool` dışına çıkarır). Masternode'lar yalnızca dinamik `2/3` BFT LLMQ imzalama, Pasif MN seçimi ve PoBLS Koordinatör görevlerini yürütür.
  * **Coin-Lock Madencileri (`250 KRISTA` CLTV):** `100+` onaylı girdiler, blok başına en fazla `1` işlem ve işlem başına `1` çıktı kuralıyla `10` koltuklu ADAM madenci komitesinde **`5` tahsisli koltuk** (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`) alır.
  * **Ücretsiz Katılım Madencileri (`0 KRISTA` Free Entry):** İzin gerektirmeyen uyarlanabilir `HashX11KVS` PoW (`Mainnet` `15-19` bit / `Testnet` `12-16` bit / `Regtest` `8-12` bit, `20`-blok meydan okuma tazeliği, `240`-blok kiralama, 150 tavanı) ile `10` koltuklu ADAM madenci komitesinde **`5` kalıcı koltuk** (`ADAM_MODELD_FREE_TRACK_QUOTA = 5`) alır (`10` koltuğa kadar çift yönlü taşma desteğiyle).
* **PoBLS Entegrasyonu:** Yalnızca ADAM tarafından seçilen **`10` MN dışı madenci** bloğun kooperatif PoW bulmacalarını çözer ve BLS-bağlı `ADAMSOL` biletleri (`ComputePoBLSTicket`) sunar; Aktif KTDIP3 Masternode'lar ise Koordinatör devir teslimini ve BFT kesinliğini yönetir. Böylece hem madenci komitesinde hem de koordinatör kümesinde Sybil riski ortadan kaldırılır.

### 5.2. Koordinatör Devri Olarak PoBLS (DDoS ve Sansür Koruması)
* **Birincil Koordinatör (`t < 45 sn`):** `SelectAdamNodes`, birincil Koordinatörü `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` üzerinden olgunlaşmış Aktif Masternode'lar (`ADAM_VRF_KEY_MATURITY = 100` blok; olgunlaşmış aday yoksa tüm Aktif MN'ler, `0` Aktif MN bulunan soğuk başlangıçta ise yalnızca madenciler) arasından tekdüze (uniform) biçimde çeker.
* **PoBLS XOR-Mesafe Yedeği (`t >= 45 sn`):** Bir saldırgan bilinen birincil Koordinatöre DDoS hedeflemesi yapabileceğinden, $t \ge 45\text{ sn}$ anında `GetAdamFallbackCoordinatorCandidates` üzerinden deterministik **PoBLS XOR-mesafe yedek rotasyonu** (`30 sn` slotlar) devreye girer. **`>= 2` Aktif Masternode bulunduğunda** yedek adaylar **yalnızca Aktif Masternode'lardır** (birincil Koordinatör hariç); madenci yedeği **yalnızca `< 2` Aktif MN varken** kullanılır.
* **Komite Yükseltmesi ve Eşik Gevşemesi (`60 sn -> 120 sn`):** $t \ge 60\text{ sn}$ itibarıyla sessiz komite koltukları için aynı kulvar yedek ikamesi (`30 sn` slot başına kulvar başı `1` yedek) açılır. Komite imza eşiği (`nAdamThresholdModelD = 5` Mainnet ve Regtest; `Testnet` üzerinde `3`), $t \ge 120\text{ sn}$ anından başlayarak her `60 sn`'de bir `1` düşer (`120 sn`'de `5 -> 4`, `180 sn`'de `4 -> 3`) ve **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`** tabanına iner.

### 5.3. Entegrasyon İş Akışı (Workflow)

```mermaid
sequenceDiagram
    autonumber
    participant Network as Ağ / Blokzincir
    participant ADAM as ADAM Seçim Katmanı (VRF Rolling Seed)
    participant Coord as MN Koordinatör (Birincil / 45s XOR Yedek)
    participant Miners as 10 Seçilen Madenci (5 CL + 5 Ücretsiz)
    participant LLMQ as LLMQ Quorum (5/9/11/15 MN)

    Network->>ADAM: Blok yüksekliği H ve VRF Rolling Seed
    Note over ADAM: ADAM_MN_COORD_V6 ile MN-özel Birincil Koordinatör<br/>MN'leri 10 koltuklu Madenci Komitesinden (5 CL + 5 Ücretsiz) ayırır
    ADAM->>Coord: Birincil MN Koordinatörü (veya >= 45s XOR MN Yedeği) ata
    ADAM->>Miners: 10 MN dışı madenci (+ yedek sırası) seç

    Note over Miners: 17-algo 3-perm PoW bulmacalarını çöz<br/>BLS ADAMSOL biletleri imzala (eşik 120s+ sonrası 5 -> 3)
    Miners->>Coord: ADAMSOL çözümlerini yayınla (ComputePoBLSTicket)

    Coord->>LLMQ: qblockprop ile v12 blok + lag-1 KTLQ makbuzu (202+ MN / 201+ TN-RT) öner
    Note over LLMQ: Komite eşiğini, Koordinatör VRF/imzasını,<br/>25s/15s çifte-imza korumasını ve 5s ihmal vetolarını doğrula
    LLMQ-->>Coord: 2/3 BFT BLS12-381 paylarını döndür (4/5..11/15)

    Note over Coord: Kompakt 0x02 vQuorumSig birleştir<br/>ve rewarddb %45/%35/%20 alacaklarını işle
    Coord->>Network: Kesinleşmiş v12 bloğunu yayınla
```

### 5.4. Üretim (Production) Konsensüs Uygulaması (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`)
Üretim C++ kod tabanında (`src/adam/adam_election.cpp`, `src/adam/adam_puzzle.cpp`, `src/adam/adam_registration.cpp`, `src/adam/adam_cache.cpp`, `src/adam/adam_pos_coord.cpp`, `src/llmq.cpp`, `src/crypto/bls.cpp`, `src/masternode-payments.cpp`, `src/evo/deterministicmns.cpp`, `src/evo/rewardledger.cpp`, `src/consensus/params.h`, `src/consensus/adam_state_machine.h`) PoBLS + ADAM iş akışı **`PROTOCOL_VERSION = 71013` / `MIN_PEER_PROTO_VERSION = 71012`** (`SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) altında sıfır zincir sıfırlamayla (`hashGenesisBlock`, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` kesinlikle değiştirilmeden) yürütülür:

* **Birleşik 3-Dönemli `Consensus::UpgradeIndex` Düzeni (`src/consensus/params.h`, `src/consensus/upgrades.cpp`):**
  1. `BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0`): Temel ağ + kalıcı Blok-1 kuralları (`nHeight >= 1` doğrudan etkin): SegWit/Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` kompakt bloklar), UTXO Hijyeni (`OP_RETURN <"KTBRN">` sıfır-UTXO yakımı, `240`-blok dönemli taban hazine), Uyarlanabilir Kayıt PoW'u (`HashX11KVS`, `Mainnet` `15-19` bit / `Testnet` `12-16` bit / `Regtest` `8-12` bit, `20`-blok meydan okuma tazeliği, `240`-blok kiralama, 150 tavanı), KTDIP3 Deterministik Masternode'lar (`protx`, `v3` `1..5` çoklu alıcı $\ge 2000$ bps, `MAX_PROTX_PAYLOAD_SCRIPT_SIZE = 2048`, BLS12-381), KTIP-0013 Güvensiz Paylaşımlı Masternode'lar (`OP_CTV`, `MuSig2`, BIP-371/373 PSBT, `COOP_EXIT_SEQUENCE = 0xfffffffd` Anında İşbirlikçi Çıkış, P2P `shmnoffer 71011`, `shmnjoin` & `shmnocancel 71013`) ve KTIP-0015 Deterministik Tahakkuk Ödül Defteri (`rewarddb`).
  2. `UPGRADE_MODELD` (`"ModelD"`, Mainnet, Testnet ve Regtest üzerinde yükseklik **`200`**): PoS/PoL `v12`, `BIP65` CLTV, Zaman Protokolü v2, P2PKH blok imzaları, Stake Minimum Derinliği v2 (`Mainnet` `600` onay $\to$ Blok 2 ilk coinbase'den `#602+` itibarıyla canlı; `Testnet` `30`; `Regtest` `2`), En İyi Çekirdek PoS taraması (`STAKE_SCAN_BATCH_SIZE = 256`, `MAX_BEST_STAKE_CANDIDATES = 4`, `IsBetterPoSKernelScore`) ve Birleşik Koordinatör PoS Açık Artırması (`ThreadPoSCoordAuction`, `800 ms` varsayılan, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2.500 ms`), `10`-koltuklu ADAM/PoMBL kooperatif madenciliği, PoBLS koordinatör devri ve KTIP-0016 Model D (`%45/%35/%20`) ekonomisini birleştiren Blok-200 Hibrit Geçiş Dönemi. Lag-1 `"KTLQ"` LLMQ quorum makbuzları Mainnet'te **`202+`** (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`), Testnet/Regtest'te **`201+`** (`UPGRADE_MODELD + 1`, `IsModelDActive(nHeight - 1)`) yüksekliğinde etkinleşir. Ayrıca `nAdamQuorumEnforcementHeight = 200` (Mainnet; Testnet/Regtest `0`) ve `nTreasuryGovernanceStartHeight = 200` (Mainnet/Testnet; Regtest `100`) uygulanır.
  3. `UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NO_ACTIVATION_HEIGHT = -1`): Standart test/yükseltme yer tutucusu.
  *(Tarihsel not: `v2.3.1.0`, kullanımdan kaldırılan tüm eski yükseltme bayraklarını—`UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM` ve `UPGRADE_POMBL` dahil—bu 3-enum düzeninde birleştirmiştir.)*

1. **MN-Özel Birincil Koordinatör ve `10`-Koltuklu MN Dışı Madenci Seçimi (`SelectAdamNodes` & `ElectDualTrackValidators` — `src/adam/adam_election.cpp`):**
   * Döngüsel VRF tohumu $\text{Seed}_H = \text{SHA256D}(\text{Seed}_{H-1} \parallel \text{blsPubKey}_{H-1} \parallel \text{blsSig}_{H-1})$ (`ComputeNextAdamSeed`) kullanılarak `SelectAdamNodes`, MN'lerin madenci komitesine asla girmemesi için `masternodeKeys` kümesini `minerPool` dışına ayırır.
   * **Birincil Koordinatör (`ADAM_MN_COORD_V6`):** `!masternodeKeys.empty()` iken `SelectAdamNodes`, **`ADAM_VRF_KEY_MATURITY = 100` blok** olgunluk kuralını uygulayan `maturedMns` kümesini oluşturur (`ProUpRegTx` operatör BLS rotasyonları arasında `consensus.nProUpRegCooldownBlocks = 100` blok bekleme süresi ve `bad-proupreg-cooldown` ile korunur; yalnızca olgunlaşmış MN yoksa `allMns` kullanılır) ve $\text{SHA256D}(\text{Seed}_H \parallel \text{"ADAM\_MN\_COORD\_V6"}) \bmod |\text{drawMns}|$ ile Birincil Koordinatörü **tekdüze** çeker. Madencilere soğuk-başlangıç düşüşü (öncelik: olgunlaşmış Coin-Lock $\to$ Coin-Lock $\to$ Bootstrap $\to$ sıralı madenciler) yalnızca `0` Aktif Masternode varken tetiklenir.
   * **`10`-Koltuklu Madenci Komitesi (`ADAM_MODELD_MINERS_COUNT = 10`):** `minerPool` adayları $\text{SHA256D}(\text{Seed}_H \parallel \text{PubKey}_i)$ ile deterministik olarak sıralanır ve **`5` Coin-Lock koltuğu (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`, `250 KRISTA` CLTV, `100+` onaylı girdiler, blok başına en fazla `1` işlem, işlem başına `1` çıktı)** + **`5` Ücretsiz Katılım koltuğu (`ADAM_MODELD_FREE_TRACK_QUOTA = 5`, `0 KRISTA` uyarlanabilir `HashX11KVS` / Bootstrap)** olarak **`10` koltuğa kadar çift yönlü taşma** ile tahsis edilir (`ElectDualTrackValidators`; Regtest `GetAdamMinerPool` içinde `20` deterministik anahtar korur). Sıfır olmayan `MatchPoWLockRegistration` çıktıları (`10 KRISTA` PoW-Lock, kullanımdan kaldırıldı) konsensüs, mempool, madenci, RPC ve Qt genelinde koşulsuz olarak `"bad-txns-powlock-deprecated"` ile reddedilir.
   * **Canlılık Durum Makinesi ve Eşik (`src/consensus/adam_state_machine.h`, `src/consensus/params.h`):** Temel komite çözüm eşiği **`nAdamThresholdModelD = 5`** (Mainnet ve Regtest; `Testnet` üzerinde **`3`**) düzeyindedir. Canlılık zamanlayıcıları kesin sıra izler: `FALLBACK_COORDINATOR_TIMEOUT_SECS = 45` (`30 sn` XOR rotasyon slotları) $<$ `COMMITTEE_FALLBACK_TIMEOUT_SECS = 60` (`ResolveAdamCommitteeForTime` / `ValidateAdamCommitteeForTime` ile `30 sn` aynı kulvar yedek slotları) $<$ `THRESHOLD_RELAXATION_TIMEOUT_SECS = 120` (`GetAdamEffectiveThreshold` her `60 sn`'de [`THRESHOLD_RELAXATION_SLOT_SECS = 60`] eşiği `1` gevşeterek **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`** tabanına indirir).
2. **10-Alan Ayrıştırılmış BLS12-381 Anahtarları, Strict DER, Çatal-Farkındalıklı `PinBLSPubKey` ve Blok-1 Kayıt Sabitlemesi (`SignBLSOperatorOnly`, `GetBLSDomainTag`, `VerifyStrictDER` & `ComputePoBLSTicket`):**
   * `BASE_NETWORK` altında Blok 1'den itibaren aktif olan BLS12-381 imzaları, protokoller arası imza tekrarını önlemek için 10 ayrı DST (`ADAM_VRF`, `ADAM_COORD`, `ADAM_SOL`, `LLMQ_BLOCK`, `LLMQ_TREASURY`, `POS_BLOCK`, `POS_COORD_REQ`, `PROTX_UPSERV`, `PROTX_UPREV`, `PROTX_POP` / `blsPoP`) zorunlu kılar.
   * Kayıtlı KTDIP3 Masternode'lar yalnızca zincir üstü operatör anahtarı `blsPubKeyOperator` ile (`SignBLSOperatorOnly` / `VerifyAdamOrDip3Signature`, kesin boş `ecdsaSig` zorunluluğu ve yasaklı/iptal edilmiş MN durumunda hata kapalı [fail-closed] ret) imzalar.
   * Tüm Coin-Lock (`250 KRISTA`) ve Ücretsiz Katılım (`0 KRISTA`) madenci kayıtları `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` ön ekini taşımak ZORUNDADIR (`CheckRegistrationBlsBinding`: `bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls`). Ücretsiz Katılım `0 KRISTA` PoW ön-görüntüleri (`"KRZC"` / `"SYBILV4"`), `HashX11KVS` altında (`Mainnet` `15-19` bit, `Testnet` `12-16` bit, `Regtest` `8-12` bit, `20`-blok meydan okuma tazeliği, `240`-blok kiralama, 150 tavanı) `Hash(challenge || blsPubKey)` bağlar ve LevelDB `"adamregcache_v5"` içinde kalıcı tutulur. MN dışı madenciler `DeriveBLSFromCKey` / `DeriveBLSFromSeed` (`blst`) ile deterministik BLS12-381 anahtarları türetip strict-DER/low-S `secp256k1` (`VerifyStrictDER` / `SignBLSWithECDSAFallback`) ile yetkilendirir ve çatal-farkındalıklı `PinBLSPubKey` (`PinnedBLSEntry` + `MakeActiveChainPinPredicate`) ile sabitleyerek `ADAMSOL` biletlerini $T_i = \text{SHA256D}(pk_i \parallel \sigma_i \parallel H)$ biçiminde hesaplar.
3. **Deterministik XOR Metrik Mesafe Yedek Sıralaması (`GetAdamFallbackCoordinatorCandidates`, `ComputePoBLSXORDistance`, `RankValidatorsByPoBLSDistance`, `GetAdamFallbackCoordinatorForSlot`):**
   * $t \ge 45\text{ sn}$ anında `GetAdamFallbackCoordinatorCandidates`, **`>= 2` Aktif Masternode** bulunduğu sürece yedek adayları yalnızca **Aktif Masternode'larla** (birincil Koordinatör hariç) sınırlar; madenci yedeğine yalnızca `< 2` Aktif Masternode varken izin verilir.
   * Blok hedefi $T_{\text{target}} = \text{SHA256D}(\text{Seed}_H \parallel H)$ değerine karşı `RankValidatorsByPoBLSDistance`, yerel `mapSolutions` önbelleklerini kesinlikle yok sayarak (`H-3` önbellek bağımsızlığı) her aday için deterministik $\text{SHA256D}(\text{Seed}_H \parallel \text{PubKey}_i \parallel H)$ biletini ve $(\lbrace 0, 1 \rbrace^{256}, \oplus)$ üzerinde ağırlıksız XOR mesafesini $D_i = |T_i \oplus T_{\text{target}}|$ hesaplar; artan XOR mesafesinden önce VRF-olgunlaşmış anahtarları (`ADAM_VRF_KEY_MATURITY = 100` blok) öne alır. Slotlar her `30 sn`'de bir döner ve sınır geçişlerinde `prevFallbackOut` için `5 sn` çakışma toleransı tanınır.
4. **Aktif MN Sayısına Göre Dinamik Ölçeklenen `2/3` BFT LLMQ, Bootstrap Tavanı, Çifte-İmza Önleme, Kompakt İmzalar ve Lag-1 `"KTLQ"` Makbuzu (`src/llmq.cpp`, `src/net_processing.cpp`):**
   * `BASE_NETWORK` + `UPGRADE_MODELD` (`IsModelDActive(nHeight - 1)` ile `202+` Mainnet / `201+` TN-RT yüksekliğinde etkinleşen lag-1 `"KTLQ"`) altında Masternode korumu, aktif MN sayısına (`<25`, `>=25`, `>=50`, `>=100`) göre $N \in \lbrace 5, 9, 11, 15 \rbrace$ ve `llmq::GetQuorumThreshold(N)` ile **`T = floor(2N/3) + 1 in {4, 7, 8, 11}`** (`4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`; `H-7`) ölçeklemesini uygular ($M < \text{MODEL\_D\_LLMQ\_RAMP\_MNS} = 25$ erken-MN geçişinde LLMQ ödül payı `%35 * max(1, M) / 25` ölçeklenir ve artan pay 1:1 ADAM havuzuna eklenir).
   * **Bootstrap Yedeği (`< 5` MN):** `< 5` doğrulanmış Aktif Masternode varken mevcut `1..4` gerçek Aktif MN korumda garanti edilir ve kalan koltuklar **`LLMQ_FALLBACK_COIN_LOCK_CAP = 2`** sınırıyla doldurulur (önce en fazla 2 Coin-Lock adayı, ardından Bootstrap/Zero-Coin, en son taşma Coin-Lock).
   * **`QUORUM_EQUIVOCATION_GUARD_SECS = 25`**, **`QUORUM_MIN_SLOT_SETTLE_SECS = 15`** ve **`QUORUM_UNMINED_LOCK_EXPIRY_SECS = 90`** (`ComputeQuorumProposalSlot`, `AllowQuorumSignature`, `rejectedBlocks`) uygular; `pindexPrev` üzerindeki geçerli KTDIP3 MN'leri `seedHeight - 1` yüksekliğindeki ön-tohum `evodb` anlık görüntüsüyle kesiştirir (`C-2`), BLS12-381 paylarını flat 99 baytlık `O(1)` `FORMAT_COMPACT_AGG_BLS = 0x02` sertifikalarına (P2PK yedek aşamasında `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03`) paketler, `prevBlock` için lag-1 `"KTLQ"` `OP_RETURN` makbuzunu (`202+` Mainnet / `201+` TN-RT) gömer ve `qblockprop` üzerinde `5 sn` birincil madenci çözümü ile `5 sn` `H-1` LLMQ imzacı ihmal vetolarını (`nBlockTimeDiff < 90 sn`) uygular.
5. **Zincir Üstü Deterministik PoSe Puanlaması (`src/evo/deterministicmns.cpp`):**
   * Doğrulanmış lag-1 `"KTLQ"` LLMQ imzacıları (`vVerifiedLlmqSigners`) ve aktif imzacı PoBLS Koordinatörü (`signingCoordKey`) **`-5` deterministik PoSe iyileşmesi** kazanır.
   * Zincir üstünde ikame edilen kaçırılmış birincil Koordinatör (`missedPrimaryCoordKey`) **`+5` PoSe cezası** alır.
   * LLMQ imzalamayanlar **`0` PoSe cezası** alır (hak edilmeyen `%35 / N` imzacı payını doğrudan kaybederler). Canlandırma bekleme süresi Mainnet'te `nPoseReviveCooldownBlocks = 120` bloktur (`Testnet` ve `Regtest` üzerinde `12`).

### 5.5. Başlangıç Zorluğu ve Bootstrap Zaman Aralığı
* Ağın başlangıçta (genesis) istikrarlı blok sürelerine (~30 saniye) sahip olması ve zincir durumunun sağlıklı bir şekilde yayılması için, `consensus.powLimit` değeri hem Mainnet hem de Testnet üzerinde `~UINT256_ZERO >> 20` (genesis bloğunun `nBits` değeri olan `0x1e0ffff0` ile birebir uyumlu olacak şekilde) olarak sıkılaştırılmıştır.
* Başlangıç hedef zorluğunun artırılması, ilk 199 bloğun mikrosaniyeler içinde kazılmasını engelleyerek düğümlerin P2P ağ bağlantılarını kurmasını sağlar ve `UPGRADE_MODELD` Blok `200` üzerinde devreye girmeden önceki genesis bootstrapping aşamasındaki zincir bölünmelerini (fork splits) önler.

---

## 6. Ödül Dağılımı ve Teşvik Yapısı (Reward Distribution under PoBLS)

Üç tarihsel kavramsal temel model (başlangıçta `11` doğrulayıcılı bir komite üzerinde örneklenmiştir), KristaTech'in aktif **v2.6.0.0 KTIP-0016 Model D (`%45/%35/%20`)** üretim mimarisine (`UPGRADE_MODELD = 200` Mainnet, Testnet ve Regtest; `202+` Mainnet / `201+` TN-RT itibarıyla lag-1 `"KTLQ"`) giden tasarım evrimini gösterir:

### Model A: Kazanan Hepsini Alır (Winner-Takes-All - Tarihsel Kavramsal Temel)
* **Mantık:** PoBLS bilet çekilişini kazanan (hedefe en yakın XOR mesafesine sahip) tek bir validator, o blok için ayrılan %40'lık validator payının ve işlem ücretlerinin tamamını alır.
* **Dağılım Oranları:**
  * **Masternode Payı (%60):** Klasik sıradaki Masternode'a gider.
  * **Kazanan Validator Payı (%40):** Çekilişi kazanan ve bloğu üreten tek cüzdana gider.
* **Değerlendirme:**
  * **Artıları:** Uygulaması en basit olan modeldir. Ekstra coinbase çıktısı gerektirmez.
  * **Eksileri:** Seçilen 11 kavramsal validatorün sadece 1 tanesi ödül kazandığı için diğer 10 validatorün o turda harcadığı kaynak ödüllendirilmez. Gelir dalgalanması (variance) yüksektir.

### Model B: Kooperatif Ödül Paylaşımı (Cooperative Reward Sharing - Tarihsel Kavramsal Temel)
* **Mantık:** ADAM'ın "kooperatif konsensüs" felsefesine tam uyum sağlamak amacıyla, validator payı seçilen ve bilet gönderen validatorler arasında paylaştırılır. Bu sayede aktif katılım sürekli ödüllendirilir.
* **Dağılım Oranları:**
  * **Masternode Payı (%60):** Sıradaki Masternode'a gider.
  * **Kazanan Validator Payı (%30):** Bloğu üreten ve çekilişi kazanan validatore gider (Aslan payı + İşlem ücretleri).
  * **Katılımcı Validator Payı (%10):** Çekilişi kazanamayan ancak geçerli bilet gönderen diğer 10 validatore eşit olarak bölünür (Her biri blok ödülünün %1,00'ini alır).
* **Değerlendirme:**
  * **Artıları:** Ağ güvenliğini maksimumda tutar. Seçilen validatorlerin çevrimdışı olmasını önler; çünkü bilet gönderdikleri sürece kazanamasalar dahi ödül alırlar. Gelir dalgalanmasını düşürür.
  * **Eksileri:** Coinbase işleminde 12 farklı çıktı (1 MN + 11 validator) oluşturulması gerekir. Çok az miktar işlem boyutu (tx size) artışına sebep olur.

### Model C: Quorum (LLMQ) Teşviki (Tarihsel Kavramsal Temel)
* **Mantık:** Biletleri toplayan, doğrulayan ve kazananı eşik imzası (threshold signature) ile onaylayan aktif LLMQ quorum üyelerine de ağın güvenliğini sağladıkları için ufak bir pay verilir.
* **Dağılım Oranları:**
  * **Masternode Payı (%50):** Sıradaki Masternode'a gider.
  * **LLMQ Quorum Payı (%10):** O bloktaki bilet toplama ve doğrulama işlemini yürüten aktif LLMQ üyelerine eşit dağıtılır.
  * **Kazanan Validator Payı (%40):** Çekilişi kazanan validatore gider.
* **Değerlendirme:**
  * **Artıları:** Masternode'ların sadece pasif kalmasını değil, quorum görevlerini de dürüstçe yerine getirmesini doğrudan ödüllendirir.
  * **Eksileri:** Quorum üyeleri zaten masternode olduklarından ve %50-%60 havuzundan yararlandıklarından çifte teşvik (double reward) algısı yaratabilir.

### KTIP-0016 Model D: `%45/%35/%20` Rol-Ayrıştırılmış Kooperatif Hibrit Modeli (Aktif Üretim Modeli)
* **Mantık:** Kesin 3-kademeli rol ayrımı (`0 -> 250 -> 4.200 KRISTA`) uygular: Aktif Masternode'lar (`4.200 KRISTA`) yalnızca LLMQ imzalama, Pasif MN seçimi ve PoBLS Koordinatör görevlerine adanırken, **`10`-koltuklu ADAM kooperatif madencilik komitesi (`5 Coin-Lock + 5 Ücretsiz Katılım`)** yalnızca MN dışı madencilere aittir. Ertelenen ödemeler (Blok `1`'den itibaren aktif olan) **KTIP-0015 `rewarddb` Tahakkuk Ödül Defteri** aracılığıyla deterministik biçimde takas edilir.
* **Dağılım Oranları (`240`-blokluk durumsuz dönem Taban Hazinesi olan `%7,0` düşüldükten sonra kalan `%100` Dağıtılabilir Net Havuz `nBlockVal` Üzerinden; Dönem 0 Brüt = `17,00 KRISTA` $\to$ Net = `15,81000000 KRISTA`, her `259.200` blokta `-%2,15` azalım, günde `2.880` blok):**
  * **Masternode Altyapısı (`%45,00` = Dönem 0'da blok başına `7,11450000 KRISTA`, `rewarddb` içinde tahakkuk eder):**
    * **Pasif MN Payı (`%10,00` — blok başına `1,58100000 KRISTA`, günde `4.553,28 KRISTA`):** `seed.GetUint64(0) % vActiveMns.size()` (`GetModelDPassiveMasternodePayee`) ile deterministik olarak seçilen Aktif Masternode'a `AppendDip3OrDirectPayment` (`nOperatorReward` bps bölünmesi dahil) üzerinden atanır ve `rewarddb` içinde birikir.
    * **Yalnızca-İmzacı LLMQ Quorum Payı (`%35,00` kararlı durum — blok başına `5,53350000 KRISTA`, günde `15.936,48 KRISTA`):** $N \in \{5, 9, 11, 15\}$ quorum slotlarına (**`"KTLQ"` imzacısı başına `%35 / N`**; $M < \text{MODEL\_D\_LLMQ\_RAMP\_MNS} = 25$ erken-MN geçişinde `%35 * max(1, M) / 25` ölçeklenip kalan pay 1:1 ADAM havuzuna aktarılır) bölünür ve **1-blok gecikmeyle yalnızca `prevBlock` bloğunu `"KTLQ"` makbuzu üzerinden imzalayan doğrulanmış üyelere** (`IsLlmqReceiptRequired`, Mainnet `202+` [`nPrevHeight > nAdamQuorumEnforcementHeight = 200`] / TN-RT `201+`) `rewarddb` içinde alacaklandırılır. Doğrulanmış `"KTLQ"` imzacıları ve aktif imzacı Koordinatör `-5` PoSe iyileşmesi alır; zincir üstünde ikame edilen kaçırılmış birincil Koordinatör `+5` PoSe cezası alır; LLMQ imzalamayanlar `0` PoSe alır (`nPoseReviveCooldownBlocks = 120` Mainnet / `12` Testnet ve Regtest). İmzalanmayan LLMQ payları **`%50` anlık `OP_RETURN <"KTBRN">` Yakımı + `%50` Tahakkuk Eden Hazine (`rewarddb`)** olarak kaybedilir.
  * **ADAM Madenci Komitesi (`%35,00` = Dönem 0'da blok başına `5,53350000 KRISTA`, günde `15.936,48 KRISTA`, `rewarddb` içinde tahakkuk eder):**
    * **`10` MN dışı komite koltuğu** arasında **eşit** bölünür (`%35 / 10 = %3,50` = Dönem 0'da çözülen koltuk başına **`0,55335000 KRISTA`**, `10/10` koltukta kalan `0`): **`5` Coin-Lock koltuğu (`%17,50` = `2,76675000 KRISTA`/blok)** + **`5` Ücretsiz Katılım koltuğu (`%17,50` = `2,76675000 KRISTA`/blok)** (`10` koltuğa kadar çift yönlü taşma ile). Çözülemeyen/boş koltuklar `%0` alır; sahipsiz paylar **`%50` anlık `OP_RETURN <"KTBRN">` Yakımı + `%50` Tahakkuk Eden Hazine (`rewarddb`)** olarak bölünür.
  * **Blok Üreticisi / Koordinatör Simetrisi (`%20,00` = blok başına `3,16200000 KRISTA` + `nFees`'in `%100`'ü):**
    * **PoW Blokları:** **`%20,00`** (`3,16200000 KRISTA` + `nFees`'in `%100`'ü) imzacı PoBLS Koordinatörüne **`vout[0]` içinde anında** ödenir (eşleşen planlı `rewarddb` ödemesiyle birleştirilerek).
    * **PoS Blokları:** Simetrik biçimde **`%17,00` Staker (`2,68770000 KRISTA` + PoS `nFees` `%100`'ü, anında coinstake)** + **`%3,00` PoS İmzacı Koordinatör (`0,47430000 KRISTA`, `rewarddb` içinde tahakkuk)** olarak bölünür.
  * **KTIP-0015 `rewarddb` Takas Kuralları:**
    * Dönem 0'da **`4,20000000 KRISTA`** ödeme eşiğinde (`max(0,01 KRISTA, GetBlockValue * 21 / 85)`) veya bakiye $\ge 0,0001$ KRISTA (`10.000` satoshi) ise **`2.880` blokluk (`24 saat`) hareketsizlik** sonrasında **1-blok-gecikmeli FIFO** sırasıyla blok başına en fazla **`16` ödeme (flush)** gerçekleştirir; **`259.200` blok (`90 gün`)** boyunca hareketsiz kalan toz-altı bakiyeler `OP_RETURN <"KTBRN">` Yakımına budanır.
* **Değerlendirme:**
  * **Artıları:** Rol çakışmasını ve coinbase UTXO şişkinliğini tamamen ortadan kaldırır—`%45` Masternode güvenliğini (`%35` aktif yalnızca-imzacı LLMQ + `%10` pasif), `%35` `10`-koltuklu MN dışı kooperatif madenciliği (`5` Coin-Lock + `5` Ücretsiz Katılım) ve `%20` PoW/PoS blok üretimini temiz `rewarddb` toplu ödemeleriyle birleştirir.
  * **Eksileri:** `evodb` yanında deterministik `rewarddb` durumunun korunmasını gerektirir ve `4,20 KRISTA` altı bakiyeler için eşik/`24 saat` takas gecikmesi oluşturur.

### 6.1. Model D Aktivasyon Zamanlaması ve Ağ Fazları (Activation Timing & Network Phases)

**v2.6.0.0** kapsamında birleşik 3-dönemli `Consensus::UpgradeIndex` yapısı Model D ve PoBLS'i tüm ağlarda aynı anda etkinleştirir (Mainnet `12165` acil canlılık, `16600` LLMQ dönem içi devir yedeği, Güvenlik Dalgaları 1–3 ve `rewarddb` başlangıç çökme kurtarma korumalarıyla):
* **`BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0`)**: Temel ağ + kalıcı Blok-1 kuralları (Mainnet, Testnet ve Regtest üzerinde `nHeight >= 1`: SegWit/Taproot, UTXO Hijyeni + `240`-blok dönemli taban hazine, Uyarlanabilir Kayıt PoW'u `HashX11KVS`, KTDIP3 Deterministik Masternode'lar `v3`, KTIP-0013 Güvensiz Paylaşımlı Masternode'lar `OP_CTV` + `MuSig2` + `shmnoffer` `71011` + `shmnjoin`/`shmnocancel` `71013`, ve KTIP-0015 `rewarddb`).
* **`UPGRADE_MODELD` (`"ModelD"`, yükseklik `200`)**: **Mainnet, Testnet ve Regtest** üzerinde blok **`200`** yüksekliğinde aktifleşir (Mainnet `nAdamQuorumEnforcementHeight = 200`; Mainnet/Testnet `nTreasuryGovernanceStartHeight = 200`). Lag-1 `"KTLQ"` LLMQ quorum makbuzları Mainnet'te **`202+`** (`nPrevHeight > nAdamQuorumEnforcementHeight`), Testnet/Regtest'te **`201+`** (`UPGRADE_MODELD + 1`, `IsModelDActive(nHeight - 1)`) yüksekliğinde etkinleşir.
* **`UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NO_ACTIVATION_HEIGHT = -1`)**: Standart test/yükseltme yer tutucusu.

Ağ döngüsü aşamaları şu şekilde yapılandırılmıştır:

1. **Klasik PoW Başlangıç Aşaması (`Blok 2 - 199`)**:
   * **Mainnet, Testnet & Regtest**: Blok `200` öncesinde `%0` pasif MN / `%0` LLMQ: ilk coinbase UTXO'ları, KTDIP3 Masternode'lar ve `250 KRISTA` Coin-Lock / `0 KRISTA` Ücretsiz Katılım madenci kayıtları oluşurken net havuzun `%100`'ü (`240`-blokluk dönemler için biriktirilen `%7` Taban Hazine sonrası) Klasik PoW Madencisine gider. `BASE_NETWORK` Blok-1 kuralları (`rewarddb`, `OP_RETURN <"KTBRN">`, Uyarlanabilir PoW, SegWit/Taproot, KTDIP3) zaten aktiftir. *(Tarihsel not: v2.3.0.0 birleşmesi öncesinde Regtest'te 200 öncesi ara bölünme ve `UPGRADE_POMBL = 300` aralığı bulunuyordu; v2.3.1.0+ itibarıyla tüm ağlar doğrudan `UPGRADE_MODELD = 200` noktasında birleştirilmiştir.)*
2. **Birleşik Model D + PoBLS ve Lag-1 `"KTLQ"` Aktivasyonu (`Blok 200` / `201+`–`202+`)**:
   * **Blok `200` (`UPGRADE_MODELD`)**: Sürüm 12 blokları, `10`-koltuklu MN dışı ADAM kooperatif madenciliğini (`5` Coin-Lock + `5` Ücretsiz Katılım, Mainnet/Regtest eşiği `5` [`Testnet` `3`], `120 sn` sonrası her `60 sn`'de `1` gevşeyerek `3`'e iner), MN-özel birincil Koordinatörü (`ADAM_MN_COORD_V6`) + Aktif MN'ler üzerinde `45 sn` XOR yedeğini (`>= 2` MN), `2/3` BFT LLMQ quorum imzalarını (`4-of-5..11-of-15`), `BIP65` CLTV'yi, Zaman Protokolü v2'yi, P2PKH blok imzalarını, Stake Minimum Derinliği v2'yi ve `rewarddb` içinde KTIP-0016 **`%45/%35/%20`** ödül muhasebesini zorunlu kılar.
   * **Mainnet `Blok 202+` / Testnet & Regtest `Blok 201+`**: Zorunlu lag-1 `"KTLQ"` makbuzlarını etkinleştirerek `%35` LLMQ havuzunu (`M < 25` erken-MN geçişinde `%35 * max(1, M) / 25` ölçekli) yalnızca doğrulanmış `prevBlock` imzacılarıyla sınırlar ve zincir üstü deterministik `-5`/`+5`/`0` PoSe puanlamasını başlatır.
3. **PoS / Canlı PoL Aktivasyonu (Mainnet üzerinde `Blok 602+`)**:
   * Stake Minimum Derinliği v2 (`Mainnet` `600` onay, `Testnet` `30`, `Regtest` `2`) `UPGRADE_MODELD` içine alındığından, Blok 2'nin ilk coinbase girdisi `600` onaya ulaştığında (`Mainnet` `#602+`) PoS + canlı kendi kendini yenileyen `PoL (1x-3x)` stake etme devreye girer ve blok başına `%20` üretici payını simetrik olarak paylaşır (`%17 + nFees` Staker / `%3` Koordinatör `rewarddb` üzerinden). `v2.4.0.0` altında staker'lar `STAKE_SCAN_BATCH_SIZE = 256` UTXO tarar (`MAX_BEST_STAKE_CANDIDATES = 4`, `IsBetterPoSKernelScore`) ve `ThreadPoSCoordAuction` (`800 ms` pencere, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2.500 ms`) üzerinden yarışır.

---

## 7. Madencilerin (PoW) ve Staker'ların (PoS) Konumu ve Ödüllendirilmesi

KristaTech (KRISTA) hibrit (dual) bir ağ yapısına sahiptir. KTIP-0016 Model D (`%45/%35/%20`) altında PoW ve PoS ödül dağılımı blok türüne göre simetrik biçimde uyarlanır.

> [!IMPORTANT]
> **PoW Hiçbir Zaman Bitmez:** Staking (PoS) bloklarının başlaması, PoW madenciliğinin sona erdiği veya devre dışı kaldığı anlamına gelmez. Ağda bloklar teknik olarak PoW bloğu (kooperatif madencilik sonrası Koordinatör tarafından teklif edilen) ve PoS bloğu (stakerlar tarafından teklif edilen) olarak ayrılsa da, her iki blok türü de `10`-koltuklu ADAM Proof-of-Work işbirlikçi madencilik döngüsünü (`17`-algoritmalı `3`-permütasyon bulmacaları) ve LLMQ BFT çift imzalama mekanizmasını tam olarak çalıştırır. Tek imzalı (geçici veya kalıcı) herhangi bir blok yapısı kesinlikle yasaktır.

### 7.1. PoW ve PoS Bloklarının Ayrımı
`UPGRADE_MODELD` (ve Stake Minimum Derinliği v2 olgunluğu) sonrasında ağdaki her blok **ya bir PoW bloğudur** (PoBLS Koordinatörü tarafından kesinleştirilir) **ya da bir PoS bloğudur** (cüzdanında KRISTA bulunduran staker tarafından stake edilir ve PoBLS Koordinatörü tarafından ortak imzalanır).

### 7.2. PoW Bloklarında Ödül Dağılımı (`KTIP-0016 %45/%35/%20`)
`UPGRADE_MODELD` altında PoW blokları, net blok ödülünü (`240`-blokluk dönem Taban Hazinesi `%7` düşüldükten sonra `%93`; Dönem 0'da blok başına `15,81000000 KRISTA`, artı PoW işlem ücretlerinin `%100`'ü) şu şekilde dağıtır:
* **Masternode Altyapısı (`%45,00` = `7,11450000 KRISTA`, `rewarddb` üzerinden):** **`%10,00`** (`1,58100000 KRISTA`/blok, `4.553,28 KRISTA`/gün) deterministik Pasif MN kazanana; **`%35,00`** (`5,53350000 KRISTA`/blok, `15.936,48 KRISTA`/gün) aktif LLMQ quorum slotları (`%35 / N`, $N \in \{5, 9, 11, 15\}$) arasında **1-blok gecikmeyle yalnızca bir önceki bloğun `"KTLQ"` imzacılarına** dağıtılır (imzalamayan paylar `%50` anlık `OP_RETURN <"KTBRN">` Yakımı + `%50` Tahakkuk Eden Hazine `rewarddb` olur).
* **ADAM Madenci Komitesi (`%35,00` = `5,53350000 KRISTA`, `rewarddb` üzerinden):** **`10` MN dışı koltuk** (`5` Coin-Lock [`%17,50`] + `5` Ücretsiz Katılım [`%17,50`], `10` koltuğa kadar çift yönlü taşma ile) arasında **eşit** bölünür (`%3,50` = Dönem 0'da çözülen koltuk başına **`0,55335000 KRISTA`**, `15.936,48 KRISTA`/gün); çözülemeyen koltuklar `%0` alır ve sahipsiz paylar `%50` anlık Yakım + `%50` `rewarddb` içinde Tahakkuk Eden Hazine olur.
* **PoW Blok Üreticisi / PoBLS Koordinatörü (`%20,00` = `3,16200000 KRISTA` + `nFees`'in `%100`'ü):** İmzacı PoBLS Koordinatörüne **`vout[0]` içinde anında** ödenir (eşleşen planlı `rewarddb` ödemesiyle birleştirilerek).

### 7.3. PoS Bloklarında Ödül Dağılımı (`KTIP-0016 %45/%35/%20`)
Bir blok PoS + canlı kendi kendini yenileyen `PoL (1x-3x)` (`Mainnet` `#602+`; `STAKE_SCAN_BATCH_SIZE = 256`, `MAX_BEST_STAKE_CANDIDATES = 4`, `ThreadPoSCoordAuction` `800 ms`, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2.500 ms`) ile üretildiğinde ödül dağılımı staker güvenliğini, PoBLS koordinasyonunu, LLMQ kesinliğini ve ADAM PoW madencilerini dengeler:
* **Masternode Altyapısı (`%45,00` = `7,11450000 KRISTA`, `rewarddb` üzerinden):** **`%10,00`** (`1,58100000 KRISTA`) Pasif MN kazanana, **`%35,00`** (`5,53350000 KRISTA`) bir önceki bloğun doğrulanmış `"KTLQ"` LLMQ imzacılarına (`%35 / N`) gider.
* **ADAM Madenci Komitesi (`%35,00` = `5,53350000 KRISTA`, `rewarddb` üzerinden):** Blok için PoW bulmacalarını çözen **`10` MN dışı madenci koltuğu** (`5` Coin-Lock + `5` Ücretsiz Katılım) arasında **eşit** (`%3,50` = çözülen koltuk başına `0,55335000 KRISTA`) dağıtılır.
* **PoS Staker ve PoBLS Koordinatörü (`%20,00` = `3,16200000 KRISTA` + `nFees`'in `%100`'ü):** **`%17,00`** (`2,68770000 KRISTA` + **PoS işlem ücretlerinin `nFees` `%100`'ü**) coinstake içinde **anında** PoS Staker'a ödenir ve **`%3,00`** (`0,47430000 KRISTA`) imzacı **PoBLS Koordinatörüne `rewarddb` üzerinden** alacaklandırılır.
