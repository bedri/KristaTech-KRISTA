# Masternode Olmayan Madenci Kayıt Sistemi

**ADAM (A Decentralized Approach Model)** konsensüs yapısı altında işbirlikçi blok üretimini desteklemek için KristaTech Core (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`), bir **Masternode Olmayan Madenci Kayıt Sistemi** uygular.

**KTIP-0016 katı 3 katmanlı rol ayrımı (`0 -> 250 -> 4.200 KRISTA`)** kapsamında **Masternode'lar (`4.200 KRISTA`, KTDIP3)** **ADAM madenci komitesinden kesin olarak hariç tutulur** (`SelectAdamNodes`, `masternodeKeys` kümesini `minerPool` içinden çıkarır). Masternode'lar yalnızca dinamik `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQ imzalama (`M >= 25` için `%35` net havuz yalnızca imzacılara; `M < 25` iken `%35 * max(1, M) / 25` oranında kademeli ölçeklenir ve artan pay `1:1` ADAM havuzuna kayar), Pasif MN kuyruğu (`%10` net havuz) ve PoBLS Koordinatör görevlerini (`Primary` olgun Aktif MN'ler arasından `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` ile tekdüze; `>= 2` MN varken `45 sn` XOR sıralamalı yedek `GetAdamFallbackCoordinatorCandidates`, `800 ms` `ThreadPoSCoordAuction`; PoS Koordinatör payı `%3`) yürütür. Masternode olmayan düğümler, **`10` koltuklu ADAM madenci komitesi (`ADAM_MODELD_MINERS_COUNT = 10`, `%35` temel net havuz = Dönem 0'da çözülen koltuk başına `0,55335000 KRISTA`, ayrıca `M < 25` iken sıfır enflasyonla aktarılan LLMQ artanıyla `%68,60` / `1,08456600 KRISTA`'ya kadar ve `2.500 ms` ADAM slot öncelik korumasıyla)** için yarışmak üzere **iki aktif kulvardan** birini kullanarak kaydolur ve kazanılan ödüller **KTIP-0015 `rewarddb`** defterinde birikir.

---

## 1. Kayıt Yöntemleri

Masternode olmayan madenciler **iki aktif kriptografik kayıt yolu** (`250 KRISTA` Coin-Lock CLTV ve `0 KRISTA` Açık Giriş Sıfır-Coin PoW) üzerinden sisteme katılır. Eski `10 KRISTA` Fonlu PoW-Lock yolu KTIP-0016 kapsamında kalıcı olarak kullanımdan kaldırılmıştır (bkz. Bölüm 1.C).

**`UPGRADE_MODELD`** (`"ModelD"`, Mainnet, Testnet ve Regtest üzerinde Yükseklik `200`) altında **`10` koltuklu ADAM madenci komitesi** (`%93` net blok ödülünün kararlı durumda `%35,00`'i = Dönem 0'da blok başına `5,53350000 KRISTA`, günlük `15.936,48 KRISTA`; `M < 25` erken-MN aşamasında kullanılmayan `%35 - %35 * max(1, M) / 25` LLMQ payı sıfır enflasyonla 1:1 ADAM'a kayar; `%7` Temel Hazine sonrası `17,00 KRISTA` brüt / `15,81 KRISTA` net, her `259.200` blokta `%-2,15` azalma) **`5` Coin-Lock koltuğu** + **`5` Açık Giriş (Free Entry) koltuğu** tahsis eder ve boş kalan koltuklar **`10` koltuğa kadar çift yönlü taşma (bidirectional spillover)** ile doldurulur (`ElectDualTrackValidators`). Çözüm üreten her komite koltuğu `rewarddb` içinde biriken **eşit `1/10` madenci payı (`%3,50+` net = Dönem 0 kararlı durumda çözülen koltuk başına `0,55335000 KRISTA`)** kazanırken, sahipsiz kalan madenci veya LLMQ slotları **`%50` anlık `OP_RETURN <"KTBRN">` yakımı + `%50` Birikmiş Hazine (`rewarddb`)** olarak bölünür. Komite imza/çözüm eşiği Mainnet ve Regtest üzerinde **`nAdamThresholdModelD = 5`** (Testnet üzerinde `3`) olup `120 sn` ardından her `60 sn`'de `1` gevşeyerek **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`** değerine iner (`60 sn` ardından her `30 sn`'de aynı kulvar yedek ikamesiyle). **`nAdamEmergencyLivenessHeight = 12165`** (Mainnet; Testnet/Regtest `1`) itibarıyla **`EMERGENCY_LIVENESS_TIMEOUT_SECS = 300`** sonrasında `GetAdamEffectiveThreshold` eşiği `3`'ün altına `0`'a kadar gevşetir (`300s -> 2`, `360s -> 1`, `420s+ -> 0`) ve `SelectAdamNodes` aktif bir MN Koordinatörü varken `< 3` (`0`'a kadar) MN-dışı madenciye izin verir.

### A. Coin-Lock Kaydı (`lock`)
**Coin-Lock** yolu, bir düğümün kendi cüzdanı içinde teminat kilitleyerek `10` koltuklu ADAM madenci komitesindeki **`5` ayrılmış koltuk (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`, `%17,5` net havuz)** için yarışmasını sağlar (ayrıca dolmamış Açık Giriş koltuklarına çift yönlü taşma hakkı vardır).
* **Teminat Tutarı:** **250 KRISTA** (`MINER_REGISTRATION_LOCK_AMOUNT = 250 * COIN`, mempool'da `bad-txns-coinlock-amount-too-small` ile ve `GetAdamMinerPool` içinde zorunludur). Konsensüs ve manuel `registerminer lock` **tüm blok yüksekliklerinde** (`nHeight >= 1`) `250 KRISTA` Coin-Lock kabul ederken, arka plan `AutoRegisterMiner` bootstrap ödüllerini likit tutmak için `>= 200` (`IsModelDActive`) yüksekliğini bekler.
* **Anti-Sybil Konsensüs ve Cüzdan Sınırları:** Bir `Coin-Lock` işlemini besleyen her girdi UTXO'su en az **`ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100` onaya** (`bad-txns-coinlock-input-immature`) sahip olmalıdır; konsensüs (`CheckBlock` / `ConnectBlock`), mempool (`AcceptToMemoryPoolWorker`) ve `ExtractBlockMinerRegEntries` işlem başına en fazla **`1` adet `Coin-Lock` çıktısı** (`bad-txns-too-many-coinlock`) ve blok başına en fazla **`ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1` adet `Coin-Lock` işlemi** (`bad-blk-too-many-coinlock`) kabul eder; cüzdan/RPC/GUI katmanı ise **cüzdan başına aynı anda en fazla `1` aktif `Coin-Lock` koltuğuna** izin verir (Mainnet'te son `240` blokta, Model D sonrası Testnet/Regtest'te son `15` blokta yenilenebilir).
* **Zaman Kilidi (Timelock) Süresi:** Kayıt yüksekliğinden itibaren en az **2.880 blok** (`nRegPeriod`, Mainnet'te ~30 sn blok süresiyle yaklaşık 24 saat; `UPGRADE_MODELD` aktif olduğunda Testnet/Regtest üzerinde `100 blok`, Model D öncesinde `2.880 blok`) ve en fazla `mevcutYükseklik + 5.760` (`nRegPeriod` üzerine `+2.880`) boyunca kilitlenmelidir. Varsayılan RPC ve `AutoRegisterMiner` kilit hedefi `mevcutYükseklik + 2.900` bloktur (`2.880` blokluk Mainnet süresinin üzerine `+20` onay tamponu).
* **Script Yapısı ve Zorunlu BLS+PoP Sabitlemesi (`MatchCoinLockRegistration`, `CheckRegistrationBlsBinding`):** 33 baytlık sıkıştırılmış açık anahtar ile mutlak `OP_CHECKLOCKTIMEVERIFY` (CLTV; Yükseklik `200`'de `UPGRADE_MODELD` kapsamında konsensüsle zorunlu) script çıktılarını kullanır. **`BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0`, kurallar `nHeight >= 1` itibarıyla aktif)** altında kalıcı olarak tüm Coin-Lock çıktıları başına **`<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP`** eklemek ZORUNDADIR:
  ```text
  <blsPubKey(48B)> <blsPoP(96B)> OP_2DROP <pubkey(33B)> OP_DROP <locktime> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <pubkeyHash(20B)> OP_EQUALVERIFY OP_CHECKSIG
  ```
  Konsensüs ve mempool doğrulaması eksik/geçersiz BLS anahtarı veya PoP'u (**`bad-txns-minerreg-missing-bls`**), başarısız Proof-of-Possession doğrulamasını (**`bad-txns-minerreg-bls-pop`**) ya da başka bir ECDSA sahibine sabitlenmiş/kayıtlı mükerrer BLS anahtarını (**`bad-txns-minerreg-dup-bls`**) kesin olarak reddeder. Ayrıca `VerifyAdamOrDip3Signature` imzalamayı yalnızca bu kayda sabitlenen BLS anahtarıyla sınırlar (`blockHash` ve aktif-zincir yüklemi izleyen çatal-farkındalıklı `PinnedBLSEntry` içinde tutulur) ve yeni kayıtlı anahtarlar olgun PoBLS yedek sıralamasına (`RankValidatorsByPoBLSDistance`) veya `0`-MN soğuk başlangıç koordinatör yedek önceliğine (`SelectAdamNodes`) girmeden önce **`ADAM_VRF_KEY_MATURITY = 100` blok** beklemelidir. Aktif Masternode'lar mevcutken PoBLS Koordinatör görevlerini MN'ler yürütür (`SelectAdamNodes` / `GetAdamFallbackCoordinatorCandidates`); LLMQ bootstrap aşamasında (`< 5` MN) ise Coin-Lock yedek LLMQ koltukları **`LLMQ_FALLBACK_COIN_LOCK_CAP = 2`** ile sınırlandırılır. Kilitlenen `250 KRISTA` madencinin cüzdanından asla çıkmaz ve blok yüksekliği kilit açma hedefine ulaştığında yeniden harcanabilir hale gelir.

### B. Açık Giriş (Free Entry) Sıfır-Coin PoW Kaydı (`pow`)
**Açık Giriş (`0 KRISTA`)** yolu, `250 KRISTA` teminatı olmayan herhangi bir düğümün CPU-bağımlı bir `HashX11KVS` bulmacası çözerek Blok `1`'den itibaren (`BASE_NETWORK` üzerinden `nHeight >= 1`) aktif madenci havuzuna anında katılmasını sağlar.
* **Kalıcı `0 KRISTA` Açık Giriş Koltukları (`ADAM_MODELD_FREE_TRACK_QUOTA = 5`):** Sıfır-Coin PoW, `nHeight >= 1` (`BASE_NETWORK`) itibarıyla **kalıcı olarak açıktır**; `10` koltuklu ADAM madenci komitesi içinde **`5` kalıcı izinsiz koltuğa** (`%17,5` net havuz = `5 * %3,50` = Dönem 0'da çözülen koltuk başına `0,55335000 KRISTA`, ayrıca dolmamış Coin-Lock koltuklarına çift yönlü taşma hakkı) ve Sıfır-Coin havuzunda **`MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150`** aktif anahtar kapasitesine sahiptir (Aktif MN'ler varken `0` Koordinatör ağırlığı). Bakiyesi `0 KRISTA` olan yeni bir kullanıcı musluk (faucet), havuz veya borsa gerektirmeden hemen solo madenciliğe başlayabilir, `rewarddb` ödemeleriyle `250 KRISTA` biriktirip Coin-Lock koltuğuna (veya `4.200 KRISTA` Masternode'a) yükselebilir.
* **CPU-Bağımlı `HashX11KVS` Bulmacası, Zorunlu BLS+PoP Sabitlemesi, Uyarlanabilir Zorluk (`15–19` Bit Mainnet) ve `20` Blokluk Challenge Tazeliği:**
  - Her Açık Giriş çıktısı başına **`<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP`** eklemek ZORUNDADIR (`bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls`) ve **`nValue = 0`** ile **`0x01:0` sentinel girdisi** üzerinden `MatchPoWLockRegistration` koşulunu sağlamalıdır (`IsZeroCoinPoWTransaction`):
    ```text
    <blsPubKey(48B)> <blsPoP(96B)> OP_2DROP <nonce(4B)> <challenge(32B)> <pubkey(33B)> OP_DROP OP_DROP OP_DROP <locktime> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <pubkeyHash(20B)> OP_EQUALVERIFY OP_CHECKSIG
    ```
  - `BuildZeroCoinRegistrationHeaderPrefix` / `ComputeZeroCoinRegistrationHash` deterministik 80 baytlık bir ön-görüntü (preimage) oluşturur:
    ```text
    "KRZC"[4] || Hash(challenge || blsPubKey)[32] || compressedPubKey[33] || "SYBILV4"[7] || le32(nNonce)[4]
    ```
    ve bunu 7 seviyeli özyinelemeli **`HashX11KVS`** ile özetler (`SolveMinerRegistrationPoW`, `-genproclimit` veya en fazla 4 iş parçacığı kullanır).
  - **Temel ve Uyarlanabilir Zorluk (`BASE_NETWORK` üzerinden `nHeight >= 1`):** Temel sıfır-bit hedefleri (`GetZeroCoinPoWLimit` / `GetBasePoWLeadingZeroBits`) Mainnet üzerinde **15 bit** (`0001ffff...`, tek çekirdek CPU'da ~14,8 sn), Testnet üzerinde **12 bit** (`000fffff...`, ~1,8 sn) ve Regtest üzerinde **8 bit** (`00ffffff...`, ~0,11 sn) düzeyindedir. `GetAdaptiveZeroCoinPoWLimit` / `GetAdaptivePoWExtraBits`, `pindexChallenge` bloğundaki aktif Sıfır-Coin havuz boyutuna bağlı olarak deterministik biçimde **`+0..+4` ek bit** (`1x..16x`) ekler:
    - `0–14` aktif anahtar: `+0` bit (`1x`: `15` bit Mainnet / `12` Testnet / `8` Regtest)
    - `15–34` aktif anahtar: `+1` bit (`2x`: `16` / `13` / `9` bit)
    - `35–69` aktif anahtar: `+2` bit (`4x`: `17` / `14` / `10` bit)
    - `70–109` aktif anahtar: `+3` bit (`8x`: `18` / `15` / `11` bit)
    - `110+` aktif anahtar (150 tavanına kadar): `+4` bit (`16x`: **`19` bit Mainnet** / **`16` bit Testnet** / **`12` bit Regtest**)
  - **Challenge Penceresi (`20` Blok):** `GetZeroCoinChallengeWindow(nHeight)`, `nHeight >= 1` için **`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3 = 20` blok** tazelik penceresini zorunlu kılar (mempool / `registerminer pow` gecikme kontrolünde `18` blok; çözücüler zincir ucu `12` blok kaydığında challenge bloğunu otomatik yeniler).
* **Seçilene Kadar Boşta Bekleme (Idle-Until-Elected) ve `getadammininginfo` Telemetrisi:** Kayıtlı madenciler beklerken **7/24 sıfır CPU** harcar; yalnızca komiteye seçilen koltuklar blok başına tek bir kısa bulmaca çözer. Kayıt öncesinde canlı kulvar havuz sayılarını, uyarlanabilir bit hedeflerini, seçilme olasılığını ve tahmini günlük ödülleri görmek için **`getadammininginfo`** komutunu kullanın.
* **Konsensüs ve Cüzdan Güvenliği:** Kayıt işlemi **`0 KRISTA`** çıktısı (`nValue = 0`) ve sentinel girdi outpoint **`0x01:0`** kullanır (blok başına en fazla `1` [`bad-blk-too-many-zerocoin-pow`] ve mempool'da ağ genelinde en fazla `CTxMemPool::MAX_MEMPOOL_ZEROCOIN_REGS = 16` bekleyen işlem [`mempool-zerocoin-limit`]; `GetAdamMinerPool` içinde zaten aktif olan anahtarlar mempool'dan `bad-zerocoin-pow-already-active` ile reddedilir). Konsensüs kuralları (`CheckTransaction`) geçerli `IsZeroCoinPoWTransaction` betikleri için açık istisna tanır; cüzdan katmanı `0x01:0` sentinel girdilerini coinbase girdisi gibi işleyerek sahte çifte-harcama çakışması üretmez, Sıfır-Coin PoW işlemlerini yalnızca mempool kabulünden geçtikten sonra `wallet.dat` içine yazar ve sınırsız `4.200 KRISTA` Masternode'a ek olarak her cüzdanı en fazla **`1` aktif Açık Giriş (`0 KRISTA`) koltuğu** ve **`1` aktif Coin-Lock (`250 KRISTA`) koltuğu** ile sınırlandırır.
* **Kısa Kira Süresi (`240` Blok):** Sıfır-Coin PoW kayıtlarının aktif havuz ömrü **`240` blok** (Mainnet'te `~2 saat`; Model D sonrası Testnet/Regtest üzerinde **`50` blok**) olarak belirlenmiştir (`ADAM_ZEROCOIN_POW_REG_PERIOD_V2 = 240`, cüzdan/RPC kilit yüksekliği `mevcutYükseklik + GetZeroCoinRegPeriod + 20`, yani Mainnet'te `+260`; Mainnet'te son `24` blokta, Model D sonrası Testnet/Regtest'te son `8` blokta yenilenebilir).

### C. Kullanımdan Kaldırılan Özellik: `10 KRISTA` Fonlu PoW-Lock
**KTIP-0016 (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`)** kapsamında eski **`10 KRISTA` Fonlu PoW-Lock** (`POW_LOCK_REGISTRATION_AMOUNT`) kulvarı **kalıcı olarak kullanımdan kaldırılmıştır**:
* **`MatchPoWLockRegistration` Yalnızca Sıfır-Coin İçindir:** `MatchPoWLockRegistration` işlevi **yalnızca `0 KRISTA` Açık Giriş (`IsZeroCoinPoWTransaction`)** kayıtlarını kabul edecek şekilde tutulmaktadır.
* **Koşulsuz `"bad-txns-powlock-deprecated"` Reddi:** Sıfır olmayan herhangi bir `MatchPoWLockRegistration` çıktısı (yani `txout.nValue > 0` olan veya `0x01:0` sentinel dışı herhangi bir `MatchPoWLockRegistration` işlemi) konsensüs (`src/consensus/tx_verify.cpp` içinde `CheckTransaction`, `src/main.cpp` içinde `CheckBlock` ve `ConnectBlock`), mempool (`AcceptToMemoryPoolWorker`), blok üretimi (`CreateNewBlock` / `ExtractBlockMinerRegEntries`), RPC (`registerminer`) ve Qt (`MinerHubWidget`) katmanlarının tamamında **`"bad-txns-powlock-deprecated"`** hatasıyla koşulsuz reddedilir.
* **Birleştirilmiş `Consensus::UpgradeIndex` (3 Girdi) ve Tarihsel Bağlam:**
  KristaTech, `Consensus::UpgradeIndex` enum yapısını 15 eski bayraktan **3 aktif girdiye** indirgemiştir (genesis hash, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` kesinlikle değişmeden — sıfır zincir sıfırlaması):
  1. `BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0`): Temel ağ + kalıcı Blok-1 kuralları (`nHeight >= 1`); SegWit/Taproot, UTXO Hijyeni, Uyarlanabilir Kayıt PoW (`15–19` bit Mainnet / `12–16` Testnet / `8–12` Regtest, `20` blokluk challenge penceresi, `240` blokluk kira, `150` kapasite), KTDIP3 Deterministik Masternode'lar (`protx`, ayrıca `0xfffffffd` anlık ortak çıkışlı KTIP-0013 Rev 3 Paylaşımlı Masternode'lar) ve KTIP-0015 `rewarddb` dahil.
  2. `UPGRADE_MODELD` (`"ModelD"`, Mainnet, Testnet ve Regtest üzerinde yükseklik `200`): PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2, P2PKH blok imzaları, Stake Min Depth v2 (`600` onay Mainnet -> PoS `#602+` blokta canlı; `30` Testnet), `10` koltuklu ADAM/PoMBL işbirlikçi madencilik, PoBLS koordinatör devri (`800 ms` `ThreadPoSCoordAuction`) ve KTIP-0016 Model D (`45/35/20`, `M < 25` erken-MN LLMQ rampasıyla) ekonomisini birleştiren Blok-200 Hibrit Geçiş Çağı. `"KTLQ"` LLMQ yeter sayı makbuzları Mainnet'te `nPrevHeight > nAdamQuorumEnforcementHeight = 200` üzerinden Blok `202+` ve Testnet/Regtest üzerinde Blok `201+` itibarıyla zorunludur (`nTreasuryGovernanceStartHeight = 200`).
  3. `UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NO_ACTIVATION_HEIGHT = -1`): Standart test/yükseltme yer tutucusu.
  *Tarihsel not:* `v2.3.1.0` öncesi sürümler eski `UpgradeIndex` bayraklarına (`UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, `UPGRADE_POMBL`) ve KTIP-0016 öncesi `15` koltuklu (`8 MN + 2 Coin-Lock + 3 Fonlu PoW-Lock + 2 Free`) / `11` koltuklu (`7 + 1 + 3`) komite düzenlerine atıf yapmaktaydı. Bu bayraklar `Consensus::UpgradeIndex` içinden kaldırılmıştır; aktif kuralları artık kalıcı biçimde `BASE_NETWORK` ve `UPGRADE_MODELD` içinde yer alır.

---

## 2. Komut Satırı ve Yapılandırma Seçenekleri (Yalnızca Regtest)

**Yalnızca Regtest (`-regtest`) modunda**, yerel birim ve fonksiyonel test paketlerini desteklemek üzere düğüm başlangıcında deterministik açık/gizli anahtarlar türetilir (Mainnet ve Testnet üzerinde asla aktif değildir).

### `-adamminerseed` *(Yalnızca Regtest)*
- 20 Regtest deterministik anahtarının türetildiği temel seed dizisini yapılandırır.
- **Varsayılan:** `"adam_miner_seed_"`
- **Kullanım:**
  ```bash
  ./src/kristatechd -regtest -adamminerseed=my_secret_miner_seed_string
  ```

---

## 3. RPC Komutları

Madenciler ve operatörler, kayıt sistemiyle aşağıdaki JSON-RPC komutlarını kullanarak etkileşime girerler:

### `registerminer`
Bir madenci kayıt işlemi (transaction) oluşturur; `DeriveBLSFromCKey` ile deterministik BLS12-381 anahtarını + sahiplik kanıtını (`SignPoP`) `wallet.dat` içerisine eşler, `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` ön ekini ekler, `"pow"` için `"KRZC" ... "SYBILV4"` üzerinden `Hash(challenge || blsPubKey)` bağlamasını kurar ve `250 KRISTA` `Coin-Lock` için `CCoinControl` ile $\ge 100$ onaylı UTXO seçerek işlemi imzalayıp ağa yayınlar. Düğüm hâlâ İlk Blok İndirme (`IsInitialBlockDownload`) aşamasındaysa, cüzdan hedef açık anahtarın özel anahtarına sahip değilse, cüzdan talep edilen kulvarda yenileme penceresi dışında zaten aktif veya bekleyen bir koltuğa sahipse (cüzdan başına `1` aktif `250 KRISTA` `Coin-Lock` koltuğu + `1` aktif `0 KRISTA` `Açık Giriş` koltuğu; `registerminer lock` ile `0 -> 250 KRISTA` terfisi her an serbest), anahtar zaten aktif havuzda/mempool'daysa veya mempool'da halihazırda cüzdana ait bir `zeroCoinSentinel` işlemi ya da ağ genelinde `CTxMemPool::MAX_MEMPOOL_ZEROCOIN_REGS` (`16`) Sıfır-Coin PoW işlemi bekliyorsa (`mempool-zerocoin-limit`) PoW çözmeden açıklayıcı hata ile erken döner. Sıfır olmayan herhangi bir `MatchPoWLockRegistration` çıktısı konsensüs ve mempool seviyesinde `"bad-txns-powlock-deprecated"` ile reddedilir.

#### Argümanlar:
1. `mode` (string, gerekli): Kayıt modu, `"lock"` (`250 KRISTA` Coin-Lock CLTV) veya `"pow"` (`0 KRISTA` Açık Giriş Sıfır-Coin PoW) olmalıdır.
2. `target` (string/numeric, isteğe bağlı):
   - `"lock"` için: Teminatın kilidinin açılacağı hedef blok yüksekliği (`< 500.000.000` [`LOCKTIME_THRESHOLD`] blok yüksekliği olmalı, en az `mevcut yükseklik + nMinLockPeriod` [Mainnet'te `2.880`, Model D sonrası Testnet/Regtest'te `100`] ve en fazla `mevcut yükseklik + 5.760` olmalıdır; boş bırakılırsa otomatik olarak `mevcut yükseklik + 2.900` seçilir).
   - `"pow"` için: Bulmaca sınaması olarak kullanılan mevcut uç (tip) blok hash'i (boş bırakılırsa veya `""` verilirse otomatik olarak `chainActive.Tip()->GetBlockHash()` seçilir; mempool penceresi `GetZeroCoinChallengeWindow - 2` = `18` blok içinde olmalıdır).
3. `address_or_pubkey` (string, isteğe bağlı):
   - Yerel cüzdana ait bir KRISTA adresi veya hex kodlu sıkıştırılmış açık anahtar. Boş bırakılırsa veya `"default"` verilirse cüzdan anahtar havuzundan (veya Regtest'te `GetAdamDeterministicPubKey(0)`) otomatik olarak yeni bir anahtar ayrılır.

#### Örnek (Tek Argümanlı Otomatik Mod):
```bash
# Otomatik olarak uç blok hash'ini ve yeni bir cüzdan anahtarını seçer (0 KRISTA Açık Giriş Sıfır-Coin PoW)
./src/kristatech-cli registerminer pow

# Otomatik olarak mevcut yükseklik + 2900 ve yeni bir cüzdan adresini seçer (250 KRISTA Coin-Lock, manuel RPC her yükseklikte geçerlidir)
./src/kristatech-cli registerminer lock
```

#### Örnek (Açık Coin-Lock):
```bash
# Belirli bir cüzdan adresi için 3800. bloğa kadar 250 KRISTA kilitleyin
./src/kristatech-cli registerminer lock 3800 KTiwjsc71G7gyd3yhk6Ycrg3DFLy1wq7G8J
```

#### Örnek (Açık Giriş Sıfır-Coin PoW):
```bash
# En iyi blok hash'ini getirin
best_hash=$(./src/kristatech-cli getbestblockhash)
# Kaydedilecek sıkıştırılmış bir açık anahtar (pubkey) alın
pubkey=$(./src/kristatech-cli validateaddress KTiwjsc71G7gyd3yhk6Ycrg3DFLy1wq7G8J | jq -r .pubkey)
# 0-KRISTA Açık Giriş PoW kaydını gönderin
./src/kristatech-cli registerminer pow "$best_hash" "$pubkey"
```

### `getadamminers`
Şu anda aktif ve kayıtlı olan tüm havuz üyelerinin listesini (`index`, `address`, `pubkey`, `track` [`"masternode"`, `"coin_lock"`, `"zerocoin_pow"`, `"bootstrap"`] ve `unlock_height`) döndürür; LevelDB **`adamregcache_v5`** kalıcı önbelleği (`CCachedBlockRegEntry::blsPubKey` ve reorg-güvenli blok-hash anahtarlı `vBootstrapBlockKeys` içerir) sayesinde soğuk başlangıçta geçmiş blokları diskten yeniden taramadan milisaniyeler içinde yanıt verir. (Eski `"pow_lock"` kayıtları artık üretilmez.)

#### Örnek:
```bash
./src/kristatech-cli getadamminers
```

### `getadammininginfo`
KTIP-0016 Model D altında canlı ADAM doğrulayıcı kulvar havuz metriklerini, uyarlanabilir Sıfır-Coin Açık Giriş PoW parametrelerini ve tahmini günlük ödülleri döndürür:
* Üst düzey alanlar: `blocks`, `next_height`, `model_d_active`, `active_mns`, `llmq_ramp_target_mns` (`25`), `llmq_effective_pct`, `adam_effective_pct`, `block_reward`, `validator_share_per_seat` (net ödülün `%3,50+`'i = Dönem 0 kalıcı durumda `0,55335000 KRISTA`, `active_mns < 25` iken daha yüksek), `blocks_per_day` (`2.880`).
* `adaptive_pow.zerocoin`: `active_pool`, `pool_cap` (`150`), `base_bits` (`15` Mainnet / `12` Testnet / `8` Regtest), `extra_bits` (`0..4`), `bits` (`15..19` Mainnet), `multiplier` (`1..16`), `target`, `challenge_window` (`20`), `lease_blocks` (`240` Mainnet / Model D sonrası Testnet & Regtest'te `50`).
* `tracks`: `masternode` (`role`: `"LLMQ (35%) + Passive MN (10%) + PoBLS Coordinator (3% PoS)"`), `coin_lock` (`5` koltuk) ve `zerocoin_pow` (`5` koltuk, `pool_cap: 150`) için ayrı ayrı `active_pool`, `seats`, `est_selection_pct`, `est_daily_hits` ve `est_daily_krista` özeti.

#### Örnek:
```bash
./src/kristatech-cli getadammininginfo
```

---

## 4. Konsensüs ve Demokratik Doğrulama

Bir blok oluşturulduğunda veya doğrulandığında (`BASE_NETWORK` `nHeight >= 1` itibarıyla; `UPGRADE_MODELD` ve Mainnet'te `nAdamQuorumEnforcementHeight = 200` [Testnet/Regtest `0`] ise Blok `200`'den; `nAdamEmergencyLivenessHeight = 12165` Mainnet [`1` Testnet/Regtest]; `nAdamQuorumResilienceHeight = 16600` Mainnet [`1` Testnet/Regtest] itibaren aktiftir) düğüm aktif madenci havuzunu tarar. `nAdamQuorumResilienceHeight` itibarıyla `GetAdamMinerPoolSnapshot` (`src/adam/adam_registration.cpp`), pasif veya PoSe-yasaklı MN sahip anahtarlarını da ADAM madenci havuzundan dışlar. Seçilen madenci kümesi için:
1. Blok zinciri, her Coin-Lock kayıt işlemi çıktısının **harcanmamış** (unspent) olarak kaldığını ve blokta sıfır olmayan hiçbir `MatchPoWLockRegistration` çıktısı bulunmadığını (`bad-txns-powlock-deprecated`) doğrular.
2. Konsensüs motoru, kaydın süresinin dolmadığını (zaman kilidinin / kiranın hala aktif olduğunu ve kalan blokları olduğunu) doğrular.
3. **`BASE_NETWORK` (`nHeight >= 1`)** altında kalıcı olarak `CheckRegistrationBlsBinding` ve `GetAdamMinerPool`, tüm aktif Coin-Lock ve Sıfır-Coin Açık Giriş kayıtlarında geçerli `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` sabitlemesini zorunlu kılar (`VerifyAdamOrDip3Signature` imzalamayı yalnızca bu sabitlenen BLS anahtarıyla sınırlar; `blockHash` + aktif-zincir yüklemi izleyen çatal-farkındalıklı `PinnedBLSEntry` yapısında tutulur) ve yeni kayıtlı anahtarlar olgun PoBLS mesafe sıralamasına (`RankValidatorsByPoBLSDistance`) veya `0`-MN soğuk başlangıç koordinatör yedek önceliğine (`SelectAdamNodes`) girmeden önce **`ADAM_VRF_KEY_MATURITY = 100` blok** olgunluk şartı arar.
4. Kayıtlı bir madencinin kira/zaman kilidi süresi yakında dolacaksa (Coin-Lock için son `240`, `100`, `20`, `5` blok; Sıfır-Coin Açık Giriş için son `24`, `10`, `5` blok kaldığında), operatörü kaydını yenilemesi konusunda uyarmak için günlük dosyasında (log) uyarılar gösterir.

---

## 5. Otomatik Madenci Kaydı (`setgenerate`)

Bir düğüm (node) blok üretimini etkinleştirdiğinde (`setgenerate true` komutu veya konfigürasyondaki `gen=1` aracılığıyla), `BitcoinMiner` otomatik madenci kaydını kesin olarak **`!amnodeman.GetActiveMasternodesCopy().empty()`** koşuluyla sınırlar (böylece yerel aktif Masternode çalıştırmayan düğümler yalnızca `fMasterNode` bayrağı yüzünden engellenmez; Regtest dışı ağlarda ayrıca IBD tamamlanmasını ve `IsModelDActive(height + 1)` sonrasında `masternodeSync.IsSynced()` durumunu bekler) ve `AutoRegisterMiner` arka planda kaydı otomatik yönetir:

1. **Aktif Havuz, Yenileme Penceresi ve Otomatik `0 -> 250 KRISTA` Terfi Kontrolü**:
   Motor, `GetAdamMinerPoolDetailed` (ve mempool/onaysız cüzdan kayıtları) üzerinden cüzdanın kalan süresi `240` bloktan (`15` blok Model D sonrası Testnet/Regtest) fazla olan aktif bir `masternode` veya `coin_lock` kaydına sahip olup olmadığını kontrol eder; varsa otomatik kayıt sessizce sonlandırılır. Cüzdanda yalnızca **fonsuz** bir kayıt (`zerocoin_pow` veya `bootstrap`) bulunuyorsa, `IsModelDActive(nCurH)` sağlanana ve olgunlaşmış ($\ge 100$ onaylı) bakiye `250,01 KRISTA` düzeyine ulaşana dek sessizce bekler; koşullar sağlandığında düğümü doğrudan **`250 KRISTA` Coin-Lock** koltuğuna otomatik terfi ettirir.

2. **Spam Önleme**:
   Kayıt işlemlerinin (transaction) ağda spam oluşturmasını önlemek için motor, son yayınlanan kaydın blok yüksekliğini takip eder. Eğer son kayıt **50 bloktan** daha kısa bir süre önce gönderildiyse otomatik kayıt ertelenir (UTXO veya işlem oluşturma hatasında 20 blok geri çekilme uygulanır).

3. **Anahtar Yönetimi ve BLS+PoP Sabitlemesi**:
   Motor, madenci açık anahtarı için deterministik BLS12-381 anahtarını (`DeriveBLSFromCKey` -> `minerBlsKey`) otomatik olarak türetip cüzdana kaydeder ve `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` ön ekini oluşturmak için sahiplik kanıtını (`SignPoP`) imzalar. Cüzdan kilitliyse, şu uyarıyı kaydeder:
   `AutoRegisterMiner: Wallet is locked. Cannot auto-register. Please unlock your wallet or run registerminer manually.`

4. **Mod Seçimi ve Teminat Kontrolü**:
   Motor, iki aktif kulvar arasında seçim yapmak için cüzdanın olgunlaşmış ($\ge 100$ onaylı) bakiyesini, kulvar doluluğunu ve mevcut blok yüksekliğini değerlendirir:
   - **Coin-Lock (PoL) Modu (`250 KRISTA`)**: Mevcut blok yüksekliği $\ge$ `200` (`IsModelDActive`) ise, en az 100 onaylı UTXO'larda en az **250,01 KRISTA** (`MINER_REGISTRATION_LOCK_AMOUNT + 0,01 KRISTA` ücret tamponu) bakiye varsa ve ya cüzdan kendi süresi dolmak üzere olan `Coin-Lock` koltuğunu yeniliyorsa ya da toplam aktif/bekleyen `Coin-Lock` koltuğu sayısı **`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`** altındaysa (eşzamanlı otomatik kayıtları yüksekliklere dağıtmak için `src/miner_autoreg.cpp` içindeki `IsCoinLockStaggerTurn` ile kapılanır), motor **`mevcutYükseklik + 2.900`** hedefine kilitli (ve `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` ön ekli) bir Coin-Lock CLTV işlemi oluşturur. Süresi dolmuş ve onaylanmamış saf öz-gönderim (self-send) `TX_ADAM_COINLOCK` işlemleri `CWallet::SweepExpiredCoinLockRegistrations` (`src/wallet/wallet.cpp`) tarafından otomatik terk edilerek (`abandoned`) cüzdanın Coin-Lock kotasını kalıcı olarak kilitlemesi önlenir (`WalletTxToJSON` içinde `confirms == 0` iken açık `"abandoned": true` alanı döndürülür).
   - **Açık Giriş Sıfır-Coin PoW Modu (`0 KRISTA`)**: Aksi durumda (yükseklik `200` altında, olgun bakiye `< 250,01 KRISTA` veya `5` Coin-Lock koltuğunun tamamı dolu/beklemede iken), cüzdanda henüz aktif fonsuz bir koltuk yoksa ve mempool'da bekleyen başka bir Sıfır-Coin PoW işlemi (`zeroCoinSentinel`) bulunmuyorsa, harcanacak UTXO gerektirmeden uyarlanabilir **`HashX11KVS` Sıfır-Coin Açık Giriş PoW bulmacasını** (`GetAdaptiveZeroCoinPoWLimit`, Mainnet'te `15–19` bit, `"KRZC" ... "SYBILV4"` altında `Hash(challenge || blsPubKey)` bağlar) çözer ve **`GetZeroCoinRegPeriod(currentHeight + 1) + 20`** blok (`Mainnet`'te `260`) kilitli (`<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` ön ekli ve `0x01:0` sentinel girdili) 0-değerli bir kayıt işlemi oluşturur.

5. **Yayınlama**:
   Oluşturulan işlem (transaction) `AcceptToMemoryPool` doğrulamasından geçirildikten sonra cüzdana kaydedilir ve ağa yayınlanır (broadcast).

---

## 6. Qt Cüzdan Madenci Merkezi (Miner Hub)

KristaTech-Qt masaüstü cüzdanı, **HOME** özet sayfasından (`Total Balance` / `Spendable` / `Locked Collateral` / `Immature Rewards` / `Accruing Rewards` 5'li KPI şeridi, `Recent Transactions` ve sürükle-bırak ile sıralanabilen sağ sütun kartları `Earnings Snapshot`, `Node & Consensus`, `My Masternodes`) ayrı olarak üst gezinme çubuğunda müstakil bir **MINER HUB** sekmesi sunar (`src/qt/kristatech/minerhubwidget.cpp`):
* **Tek Tıkla İşbirlikçi CPU Madenciliği**: `-` / `+` iş parçacığı seçicisiyle dahili çok iş parçacıklı CPU madenciliğini (`GenerateBitcoins`) tek tıkla başlatır veya durdurur.
* **Müstakil TopBar Sekmesi & Tam Ekran (`Full Screen`) İzleme Modu**: Üst çubuktaki **MINER HUB** sekmesinden açılan tam çalışma alanı, **`Full Screen` (`F11` / `Esc`)** düğmesiyle tam ekrana büyütülebilir ve **`Hide Track Cards` / `Register Tracks`** düğmesiyle kayıt kartları açılıp kapatılabilir.
* **Arayüzü Dondurmayan Bağlamsal Tek Tıkla Kulvar Kaydı (2 Aktif Kulvar Kartı)**: **Coin-Lock (`Dedicated Seat — Coin-Lock (250 KRISTA)`, `5` ayrılmış koltuk, `%17,5` net)** ve **Açık Giriş (`Free Entry — Zero-Coin PoW (0 KRISTA)`, `5` kalıcı koltuk, `%17,5` net, `150` kapasite, uyarlanabilir `HashX11KVS` zorluk)** için canlı koltuk durumuna duyarlı (`Coin-Lock Pending...`, `Coin-Lock Active (Xb left)`, `Renew Coin-Lock (250 KRISTA)`, `Register Coin-Lock (250 KRISTA)`, `PoW Seat Pending...`, `Zero-PoW Active (Xb left)`, `Free Entry Pool Full (150/150)`, `Renew Free Entry (0 KRISTA)`, `Register Free Entry (0 KRISTA)`) tek tıkla kayıt butonları sunar. Açık Giriş PoW bulmaca çözümü arka plan iş parçacığında asenkron olarak (`Solving PoW...`) yürütülür ve Qt arayüzünü dondurmaz.
* **5 Metrikli Özet Şeridi ve Canlı Doğrulayıcı/Komite Tablosu**: Özet şeridi `My Registered Seats`, `Rewards Won`, `Total Earned`, `Immature (101 Conf)` ve `Accruing (Auto-Flush)` metriklerini gösterir. Altındaki tablo ise cüzdandaki tüm kayıtları (`Lock 250` Coin-Lock, `Zero-PoW` Açık Giriş), Blok `1..199` coinbase dolgu anahtarlarını (`Bootstrap`), aktif/kontrolcü Masternode'ları (`activemasternode.conf` & `wallet.dat` `mnmeta`) ve son 65 saniye içinde RPC yoklaması yapan kayıtsız harici madencileri (`cpuminer (CPU)` / `ccminer (GPU)`) tek tabloda listeler. Kayıtsız harici madenciler en üstte satır içi `Reg` menüsüyle (`Register Free Entry (0 KRISTA + PoW)` ve `Register Coin-Lock (250 KRISTA)`) gösterilir (cüzdan kotası veya olgun bakiye yetersizse `Registration Not Possible` diyaloğu ile nedenini bildirir). Her satır canlı durumu, bir sonraki bloktaki komite rolüyle birlikte aktif hash algoritmasını (Bootstrap Blok `1..199` aşamasında `X11KVS`, ADAM Blok `200+` aşamasında 17 algoritma / 4.080 permütasyonluk `algo1→algo2→algo3` V12 3-permütasyonlu bulmaca hattı), kalan kilit süresi ve yüzdesini, kazanılan ödülleri ve canlı KTIP-0015 `Accruing` defter bakiyesini (bekleyen bir defter ödemesi varken ` • +X pending flush (~Yb)` etiketiyle), çözülen komite bulmacası sayılarını, harici madenciler için son görülme süresini (`Xs ago`) ve `Copy`, `CLI` (`cpuminer` komutu), `Edit` (etiket), `Renew` ile `Reg` eylem düğmelerini gösterir.
* **Canlı `Puzzles` Sayacı, Çok Boyutlu Filtreler ve Sıralama**: Üst başlıkta bir sonraki blok için `Puzzles: X / Y (Min T) • Zs / 30s` çözüm sayacı ve blok yaşı rozeti (`lblAdamSolutionsLive`) gösterilir; tablo araç çubuğunda ise `All` / `Active` / `Elected` / `Ext RPC` / `VPS MN` / `Expired` filtreleri, Track seçici (`All Tracks`, `Masternode`, `Coin-Lock (250)`, `Zero-Coin (0)`, `Unregistered`), anlık adres/etiket araması, `X / Y` eşleşme sayacı ve sütun başlıklarıyla sayısal sıralama bulunur.
