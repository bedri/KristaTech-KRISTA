# KristaTech Masternode Kurulum Rehberi (VPS / Cold Node)

Bu rehber, KristaTech (KRISTA) ağı (**v2.6.0.0**, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`; `< 71012` sürümündeki eşler reddedilir) üzerinde güvenli bir şekilde Masternode (Cold Node) kurulumu gerçekleştirmek için gerekli adımları içermektedir. Modern cüzdan sürümünde kullanılan **Multinode** desteği ve dinamik ağ eşlemesi sayesinde VPS sunucusunda harici IP adresi belirtme zorunluluğu (`masternodeaddr`) ortadan kalkmıştır. KTIP-0016 katı 3 katmanlı rol ayrımı (`0 -> 250 -> 4.200 KRISTA`) kapsamında `4.200 KRISTA` teminatlı KTDIP3 Masternode'ları yalnızca **BFT LLMQ korum imzalama (`M < 25` erken dönem ölçeklemesiyle `%35`'e kadar)**, **Pasif MN kuyruğu (`%10`)** ve **PoBLS Koordinatör (`%3` PoS payı)** görevlerini üstlenir; ADAM madenci komitesi koltuklarından hariç tutulur ve kazançları `rewarddb` üzerinde biriktirilir. Tek bir `4.200 KRISTA` Masternode'u 5'e kadar bağımsız cüzdan arasında emanetsiz ortaklaştırmak (**KTIP-0013 Rev 3**) için [Trustless_Shared_Masternode_Demo_TR.md](Trustless_Shared_Masternode_Demo_TR.md) rehberini inceleyebilirsiniz.

---

## 1. Gereksinimler

Masternode çalıştırmak için aşağıdaki bileşenlere ihtiyacınız vardır:
* **Teminat (Collateral):** Tam olarak **4200 KRISTA** coin.
* **Soğuk Cüzdan (Controller Wallet):** KRISTA-QT (Arayüzlü masaüstü cüzdanı). Coinlerinizi güvenli bir şekilde saklar ve masternode'u yönetir.
* **Sıcak Cüzdan (VPS Node / Sunucu):** Masternode'un 7/24 çalışacağı sanal sunucu (VPS).
  * **Önerilen VPS Özellikleri:**
    * İşletim Sistemi: Ubuntu 24.04 veya 26.04 LTS (x64)
    * Donanım: En az 1 vCPU, 2 GB RAM, 20 GB SSD
    * Ağ: 1 adet Sabit Statik IPv4 adresi
    * Varsayılan Bağlantı Portu: `27999` (Ağda masternode için bu port zorunludur)

---

## 2. Adım 1: Soğuk Cüzdan (Controller) Yapılandırması

### Yöntem A: GUI Sihirbazı (`Create Masternode Controller` / `Masternode Kontrolörü Yarat`) — Önerilen

Debug Console açmadan tüm soğuk cüzdan adımlarını doğrudan arayüzden tamamlayabilirsiniz; takma adlar (alias), 15 onay bekleyen taslaklar ve şifreli operatör anahtarları otomatik olarak `wallet.dat` içine (`mnmeta`) kaydedilir (`masternode.conf` dosyası kaldırılmıştır):

1. **KRISTA-QT** masaüstü cüzdanınızı açın, senkronizasyonun tamamlanmasını bekleyin ve kullanılabilir bakiyenizin en az `4200 KRISTA` (+ küçük işlem ücreti) olduğundan emin olun.
2. TopBar'dan **`MORE ▾ -> Masternodes`** menüsünü açın (veya **Settings -> Display & Units -> `Pin advanced tabs to top bar`** etkinse doğrudan üst çubuktaki **MASTERNODES** sekmesine geçin) ve sağ alttaki **Masternode Kontrolörü Yarat (Create Masternode Controller)** butonuna tıklayın.
3. **1. Adım (Giriş)**: Sihirbaz cüzdanınızda boşta bir `4200 KRISTA` teminat UTXO'su olup olmadığını kontrol eder (yoksa otomatik oluşturmaya hazırlanır). **İLERİ (NEXT)** butonuna basın.
4. **2. Adım (İsim)**: Boşluk içermeyen benzersiz bir takma ad girin (örn. `mn1`) ve **İLERİ (NEXT)** butonuna basın.
5. **3. Adım (Adres & BLS Anahtarı)**:
   - VPS sunucunuzun genel IPv4 adresini (örn. `157.90.130.224`) ve P2P portunu (varsayılan `27999`; Rule 8 ile aynı IP'de birden fazla node desteklenir) girin.
   - **Operator BLS Public Key (optional)** alanını boş bırakırsanız cüzdan şifreli operatör ECDSA+BLS anahtar çiftini (`DeriveBLSFromCKey`) otomatik üretip `wallet.dat` içine kaydeder ve `<alias> <privkey> <bls_privkey_hex>` satırını üretir; ayrı bir Sıcak Düğümde `protx bls_generate` veya `protx bls_pop` ile ürettiğiniz harici `<opPub>:<opPoP>` (veya 288-hex `<opPub><opPoP>`) değerini yapıştırırsanız (`BASE_NETWORK` kapsamında Blok `1`'den itibaren v2 `blsPoP` zorunludur) Sıcak/Soğuk ayrımı korunarak `operatorPubKey=<hex>` çıktısı verilir.
   - **CREATE** butonuna basın.
6. Cüzdan otomatik olarak `4200 KRISTA` teminat işlemini oluşturup kilitler (çok parçalı/`>600` girdili cüzdanlarda en büyükten küçüğe (`largest-first`) girdi seçim yedeğini uygular ve `TransactionTooLarge` durumunda yeniden denemeden önce doğrudan **UTXO konsolidasyonu** teklif eder), taslağı/takma adı/anahtarları `wallet.dat` veritabanına yazar ve ekranda `activemasternode.conf` satırını (`<alias> <privkey> <bls_privkey_hex>` veya harici operatör anahtarı seçildiyse `operatorPubKey=<hex>`) gösterir. **COPY LINE** ile kopyalayıp Adım 2'de VPS sunucunuzdaki `~/.kristatech/activemasternode.conf` dosyasına uygulayın. Yerel operatör satırını daha sonra da cüzdan kilidini açıp **Bilgi -> Dışa Aktar (Export)** üzerinden kopyalayabilirsiniz.
7. Olgunlaşma beklenirken bekleyen teminat satırında canlı **`"Confirming (X/15)"`** ilerleme rozeti görünür. Teminat işlemi **15 onaya** ulaştığında **`MORE ▾ -> Masternodes`** ekranında ilgili satırdaki **Start** butonuna tıklamanız yeterlidir; cüzdan KTDIP3 `ProRegTx` kaydını otomatik imzalayıp ağa gönderir (mempool'dayken `PRE_ENABLED`, blok onayından sonra `ENABLED` olur). Toplu durumu **HOME** özetindeki sıralanabilir **My Masternodes** kartından da izleyebilirsiniz.

> [!NOTE]
> **Eski `masternode.conf` kurulumundan geçiş:** Güncel KristaTech sürümü başlatıldığında veri dizinindeki eski `masternode.conf` dosyası tek seferde otomatik olarak `wallet.dat` içine (`mnmeta` + anahtar deposu) aktarılır ve düz metin WIF özel anahtarları `***REDACTED***` olarak sansürlenmiş `0600` izinli `masternode.conf.migrated` dosyasına dönüştürülür. Açılışta cüzdan şifreli ve kilitliyse meta veriler hemen yüklenir, özel anahtar aktarımı ise cüzdan kilidi açıldığı anda otomatik tamamlanır.

---

### Yöntem B: Konsol Üzerinden Manuel Kurulum (İleri Düzey)

Tüm KRISTA coinlerinizi kontrol ettiğiniz ve bilgisayarınızda çalışan masaüstü cüzdanı üzerinde aşağıdaki adımları sırayla uygulayın:

### 2.1. Masternode Adresi Oluşturma ve Teminat Gönderimi
1. Cüzdanınızı açın ve senkronize olmasını bekleyin.
2. **Alım (Receive)** kısmından masternode'unuza bir takma ad vererek (örn. `mn1`) yeni bir adres üretin.
3. Bu adrese **tam olarak 4200 KRISTA** gönderin.
4. Gönderim işleminin blok zincirinde en az **15 onay (confirmation)** almasını bekleyin.

> [!IMPORTANT]
> 3. adımda gönderim yaparken işlem ücretinin (tx fee) 4200 KRISTA miktarından düşülmediğinden emin olun. İşlem sonrasında cüzdanınızda tek bir işlemde tam olarak `4200 KRISTA` içeren bir tx çıktısı (UTXO) oluşmalıdır.

### 2.2. Masternode Özel Anahtarlarını (ECDSA ve BLS) Üretme
1. Cüzdanda **Ayarlar (Settings) -> RPC Debug Console** ekranını açın (veya TopBar'daki **Debug Console** simgesine tıklayın).
2. Masternode için benzersiz bir ECDSA anahtarı (ve Sıcak/Soğuk KTDIP3 kurulumlarında ayrık operatör BLS anahtarı için `protx bls_generate`) üretmek üzere şu komutu yazın:
   ```bash
   createmasternodekey
   ```
   ```bash
   protx bls_generate
   ```
   *Konsolda size uzun bir anahtar üretilecektir (örn: `93HaYBVUCYjEMeeH1Y4sBGLALQZE1Yc1K64xiqgX37tGBDQL8Xg`). Bu anahtarı güvenli bir yere not edin. Bu sizin **Masternode Private Key (ECDSA)** anahtarınızdır.*
3. **(İsteğe Bağlı / Eski Yöntem)** BLS12-381 imzalama anahtarları, her Masternode veya doğrulayıcı `secp256k1` ECDSA özel anahtarından `DeriveBLSFromCKey` (`BLST_KeyGen(sk_ecdsa)` / HKDF-SHA256) aracılığıyla deterministik olarak türetilir ve `wallet.dat` içerisine otomatik olarak kaydedilir (`AddBLSKey` veya tek argümanlı `setblsprivkey <adres>` RPC komutu ile). Bu nedenle manuel BLS anahtarı üretilmesi **gerekli değildir**; `createblsprivkey` komutu yalnızca geriye dönük uyumluluk amacıyla isteğe bağlı olarak korunmaktadır:
   ```bash
   createblsprivkey
   ```
   *Manuel olarak çalıştırıldığında konsol 64 karakterli hex formatında bir BLS gizli anahtarı döndürür. Standart kurulumlarda `activemasternode.conf` dosyasındaki isteğe bağlı 3. sütunu boş bırakarak daemon'ın kanonik `DeriveBLSFromCKey` anahtar çiftini deterministik olarak türetmesini ve mıhlamasını sağlayın.*

### 2.3. Teminat Girdi Bilgilerini Alma (UTXO / Transaction Hash)
1. Hata ayıklama konsolunda aşağıdaki komutu çalıştırın:
   ```bash
   getmasternodeoutputs
   ```
2. Çıktı şu şekilde olacaktır:
   ```json
   [
     {
       "txhash": "b2c0199e7152063fb55848c9497e28a47895e6cd4fb5d7c34b69c45a7b6b1234",
       "outputidx": 0
     }
   ]
   ```
   Buradaki `"txhash"` değerini (Transaction ID) ve `"outputidx"` (Output Index) değerini not edin.

### 2.4. Zincir Üstü Kayıt ve `wallet.dat` İçinde Takma Ad Yönetimi (CLI / Debug Console)
Düz metin `masternode.conf` dosyası ve kaldırılan eski RPC'ler (`startmasternode` / `listmasternodeconf` / `createmasternodebroadcast`) yerine KTDIP3 kayıtları ve yerel takma adlar doğrudan `wallet.dat` içinde saklanır:
1. `4200 KRISTA` teminatınız `>= 15` onaya ulaştığında zincir üstü kaydı yayınlayın (`BASE_NETWORK` kalıcı Blok `1` kuralları kapsamında Blok `1`'den itibaren `ProRegTx` v2, operatör gizli anahtarı yerel `wallet.dat` içinde değilse `protx bls_generate` ile üretilen `<OPERATOR_BLS_POP>` argümanını zorunlu kılar; GUI Sihirbazı 3. Adımında bu çift `<opPub>:<opPoP>` biçiminde girilir):
   ```bash
   protx register <txhash> <outputidx> <VPS_IP_ADRESINIZ:27999> <SAHIP_ADRESI> <OPERATOR_BLS_PUBKEY> <OYLAMA_ADRESI> 0 <ODUL_ADRESI> <OPERATOR_BLS_POP>
   ```
2. Yerel takma ad atayın ve `wallet.dat` kayıtlarını doğrulayın:
   ```bash
   protx set_alias <txhash>:<outputidx> mn1
   protx wallet_list
   ```
3. İleride yerel takma adı silmek isterseniz `protx remove_meta mn1 [unlock_collateral]` kullanabilirsiniz (zincir üstünde aktif düğümlerin teminatı güvenli olarak kilitli kalır).

---

## 3. Adım 2: Sıcak Cüzdan (VPS Sunucusu) Yapılandırması

VPS sunucunuzda aşağıdaki adımları izleyerek KRISTA daemon'ını (`kristatechd`) kurup yapılandırın.

### 3.1. Gerekli Kütüphanelerin Kurulumu ve Derleme / İndirme
Sunucunuzda sistem kütüphanelerini güncelleyin (`libgmp-dev` zorunludur; `blst` 0.3.17, `sqlite` 3.46.1 ve Berkeley DB 4.8 `depends/` üzerinden derlenebilir veya `libsqlite3-dev` + `./contrib/install_db4.sh` / `--with-incompatible-bdb` kullanılabilir — OpenSSL gerekmez, bkz. [build-unix.md](build-unix.md)):
```bash
sudo apt update && sudo apt upgrade -y
sudo apt install build-essential libtool autotools-dev autoconf pkg-config libsqlite3-dev libgmp-dev libevent-dev bsdmainutils python3 libboost-system-dev libboost-filesystem-dev libboost-chrono-dev libboost-program-options-dev libboost-test-dev libboost-thread-dev libminiupnpc-dev libzmq3-dev -y
```
KRISTA cüzdanını derleyin veya binary dosyalarını sunucunuza aktarın.

### 3.2. Sunucu `kristatech.conf` Ayarları
Sunucunuzda veri dizinini (varsayılan: `~/.kristatech/`) oluşturun ve `kristatech.conf` dosyasını düzenleyin:
```bash
mkdir -p ~/.kristatech
nano ~/.kristatech/kristatech.conf
```
Aşağıdaki yapılandırmayı yapıştırın:
```ini
# VPS / Masternode Ayarları
masternode=1
listen=1
txindex=1
server=1
daemon=1

# RPC Bağlantı Ayarları (Sadece yerel bağlantıya izin verilmesi önerilir)
rpcuser=kristarpc
rpcpassword=SunucuİçinÇokGüçlüBirŞifreBelirleyin
rpcallowip=127.0.0.1

# Harici Ağ Ayarları
maxconnections=256
```
> [!IMPORTANT]
> `kristatech.conf` dosyasına kesinlikle `masternodeaddr` veya `masternodeprivkey` parametresi **eklemeyin**. Bu ayarlar artık kullanılmamakta veya başka bir dosyada saklanmaktadır.

### 3.3. Sunucu `activemasternode.conf` Ayarları (Multinode Desteği)
Cüzdanın yeni sürümündeki **Multinode** yapısı gereği masternode özel anahtar(lar)ı `activemasternode.conf` dosyasında saklanır.
```bash
nano ~/.kristatech/activemasternode.conf
```
Aşağıdaki formatta soğuk cüzdanda 2.2. adımda ürettiğiniz **Masternode Private Key**'i girin:
```text
# Format: [alias] [activemasternodeprivkey] (isteğe bağlı: bls_privkey_hex)
mn1 93HaYBVUCYjEMeeH1Y4sBGLALQZE1Yc1K64xiqgX37tGBDQL8Xg
```
*Eğer **tek bir IPv4 adresi** (veya birden fazla IP adresi) üzerinde birden fazla masternode'u tek bir `kristatechd` servisiyle yönetmek istiyorsanız, her bir masternode'un takma adını ve özel anahtarını alt alta satırlar halinde ekleyebilirsiniz (bkz. [Multi_Masternode_Single_IP_TR.md](Multi_Masternode_Single_IP_TR.md)).*

> [!NOTE]
> `bls_privkey_hex` parametresinin girilmesi isteğe bağlıdır. Boş bırakılması durumunda cüzdan daemon'ı Masternode ECDSA özel anahtarından deterministik BLS12-381 anahtarını (`DeriveBLSFromCKey`) otomatik olarak türetir veya cüzdan veritabanında kayıtlı yerel BLS anahtarını yükler.

> [!TIP]
> **Katı Rol Ayrımı, Hot/Cold İmza İzolasyonu ve KTDIP3 Deterministik Durum (Hot Wallet):**
> * **Katı 3 Katmanlı Rol Ayrımı ve Hot/Cold İmza İzolasyonu**: `BASE_NETWORK` kalıcı Blok `1` kuralları (`nHeight >= 1`, Mainnet, Testnet ve Regtest; `v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) ve `UPGRADE_MODELD` (Blok `200`) kapsamında KTIP-0016 katı rol ayrımını (`0 -> 250 -> 4.200 KRISTA`) uygular: `4.200 KRISTA` teminatlı KTDIP3 Masternode'ları `10` koltuklu ADAM madenci komitesinden **kesin olarak hariç tutulur** (`SelectAdamNodes`, `masternodeKeys` anahtarlarını `minerPool` havuzundan çıkarır; Mainnet `nAdamQuorumResilienceHeight = 16600` [Testnet/Regtest `1`] itibarıyla pasif/PoSe-yasaklı MN sahip anahtarları da `GetAdamMinerPoolSnapshot` içinde hariç tutulur) ve yalnızca dinamik `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQ imzalama (`floor(2N/3)+1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`, yalnızca imzacıya `%35`'e kadar net havuz), Pasif MN kuyruğu (`%10`) ve PoBLS Koordinatör görevlerini (`Primary` çekilişi olgunlaşmış Aktif MN'ler arasından `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` ile tekdüze, `>= 2` MN varsa `45 sn` XOR sıralamalı yedek `GetAdamFallbackCoordinatorCandidates`; `%3` PoS Koordinatör payı) yürütür. Soğuk Cüzdan (`wallet.dat` `mnmeta`) yalnızca zincir üstü `ProRegTx` / `ProUpServTx` / `ProUpRegTx` / `ProUpRevTx` işlemlerini yayınlayan kontrolcü olarak görev yapar; LLMQ korum paylarını veya koordinatör mesajlarını asla imzalamaz. Sıcak Düğüm (`masternode=1` + `activemasternode.conf`), kimliğini boş `ecdsaSig` ile saf operatör BLS anahtarıyla (`blsPubKeyOperator` + `SignBLSOperatorOnly`) doğrular; böylece operatör anahtarları sahip teminatından ve `scriptPayout` / `scriptOperatorPayout` ödeme betiklerinden (`AppendDip3OrDirectPayment`) ayrıştırılır.
> * **Deterministik Zincir Üstü Durum ve PoSe (`CDeterministicMNManager`)**: Her aktif Masternode'un durumu `evodb` içinde (`4.200 KRISTA` teminatı `>= 15` onaylı `ProRegTx` v2/v3, `blsPubKeyOperator` + `blsPoP` ve `ip:port`) deterministik olarak tutulur; böylece eski P2P `mnb`/`mnp` senkron kaymaları ortadan kalkar. `BASE_NETWORK` (Blok `1`) altında `ProUpRegTx` ile operatör anahtarı döndürme **`100` blokluk bekleme süresine (`cooldown`)** tabidir (`consensus.nProUpRegCooldownBlocks = 100`, `bad-proupreg-cooldown`, `nOperatorKeyHeight`), `ADAM_VRF_KEY_MATURITY` süresi `100` bloktur ve `ProUpServTx` (`protx update_service`) üzerinden servis güncellemesi veya PoSe kurtarması **Mainnet'te `120` blokluk PoSe diriltme bekleme süresine** (`consensus.nPoseReviveCooldownBlocks = 120`; Testnet/Regtest'te `12` blok) tabidir. Zincir üstü PoSe puanlaması; doğrulanmış 1-blok gecikmeli `"KTLQ"` LLMQ imzacıları ile aktif imzacı Koordinatör için **`-5` iyileşme**, **YALNIZCA** zincir üstünde yedek tarafından ikame edilen kaçırılmış birincil Koordinatör için **`+5` ceza**, LLMQ imzasına katılmayanlar için ise **`0` ceza** uygular.
> * **Canlılık ve Quorum Dayanıklılık Yükseklik Kapıları (`v2.6.0.0`)**: **`nAdamEmergencyLivenessHeight = 12165`** (Mainnet; Testnet/Regtest `1`) itibarıyla `EMERGENCY_LIVENESS_TIMEOUT_SECS = 300` sonrasında `GetAdamEffectiveThreshold` eşiği `3`'ün altına `0`'a kadar gevşetir (`300s -> 2`, `360s -> 1`, `420s+ -> 0`) ve `SelectAdamNodes` aktif bir MN Koordinatörü varken `< 3` (`0`'a kadar) MN-dışı madenciye izin verir. **`nAdamQuorumResilienceHeight = 16600`** (Mainnet; Testnet/Regtest `1`) itibarıyla `src/llmq.cpp` epoch anlık görüntüsünde sağ kalan MN sayısı `< 5` olursa mevcut geçerli MN'lerden tamamlama (mid-epoch turnover fallback) yapar ve `GetAdamMinerPoolSnapshot` (`src/adam/adam_registration.cpp`) pasif/PoSe-yasaklı MN sahip anahtarlarını ADAM madenci havuzundan dışlar.

### 3.4. VPS Daemon'ını Başlatma
Sunucuyu çalıştırın:
```bash
kristatechd
```
> [!NOTE]
> Eğer cüzdan ilk kez `txindex=1` ile başlatılıyorsa veya daha önce indekssiz çalıştıysa, cüzdanın indeksleri yeniden oluşturması için ilk başlangıçta şu şekilde çalıştırılmalıdır:
> `kristatechd -reindex`

Masternode'un ağa senkronize olmasını şu komutla izleyebilirsiniz:
```bash
kristatech-cli getblockchaininfo
kristatech-cli mnsync status
```
*`mnsync status` çıktısındaki `"IsBlockchainSynced": true` ve `"RequestedMasternodeAssets": 999` (`MASTERNODE_SYNC_FINISHED`) olana kadar bekleyin.*

---

## 4. Adım 3: Masternode'u Ağa Kaydetme ve Başlatma

1. VPS sunucunuzun tamamen senkronize olduğundan ve soğuk cüzdanınızdaki 4200 KRISTA transfer işleminin en az 15 onay aldığından emin olun.
2. Soğuk Cüzdanda (Controller):
   * Cüzdan kilitli ise kilidini açın (**TopBar -> Wallet Locked -> Unlock Wallet**).
   * **`MORE ▾ -> Masternodes`** menüsüne (veya sabitlenmiş **MASTERNODES** sekmesine) gelin. `mn1` masternode'unuzu olgunlaşma sırasında `"Confirming (X/15)"`, sonrasında `"MISSING"` veya `"PRE_ENABLED"` durumunda göreceksiniz.
   * **KTDIP3 (Önerilen, GUI Tek Tık)**: Masternode satırındaki **Start** (veya **Start All** / **Start Inactive/s**) butonuna tıklayın. `BASE_NETWORK` (Blok `1`'den itibaren kalıcı KTDIP3) altında cüzdan tanımlanan/türetilen `blsPubKeyOperator` + `blsPoP` değerlerini otomatik kullanır ve zincir üstü `ProRegTx` v2 işlemini imzalayıp yayınlar (mempool'da beklerken `PRE_ENABLED`, blok onayından sonra `ENABLED` olur). RPC Debug Console veya CLI gerekmez.
   * **Manuel CLI / RPC (İsteğe Bağlı)**: İsterseniz harici operatör anahtar çiftini ve Proof-of-Possession imzasını `protx bls_generate` ile üreterek (`public` ve `pop` — GUI sihirbazında `<opPub>:<opPoP>`, CLI'da ayrı argümanlar olarak) `protx register <colHash> <colIdx> <ip:port> <ownerAddr> <opBlsPub> <voteAddr> <opRewardBps> <payoutAddr> <opBlsPoP>` komutuyla kayıt yapabilir, `protx list detailed` veya `listmasternodes` ile doğrulayabilirsiniz.

---

## 5. Durum Kontrolü ve İzleme

Masternode'un başarıyla aktif edildiğini doğrulamak için **VPS Sunucusunda** şu komutu çalıştırın:
```bash
kristatech-cli getmasternodestatus
```

Başarılı bir kurulumda çıktı şu şekilde olmalıdır:
```json
[
  {
    "alias": "mn1",
    "txhash": "b2c0199e7152063fb55848c9497e28a47895e6cd4fb5d7c34b69c45a7b6b1234",
    "outputidx": 0,
    "netaddr": "VPS_IP_ADRESINIZ:27999",
    "addr": "kristacollateraladdress...",
    "status": 4,
    "message": "Masternode successfully started (KTDIP3)"
  }
]
```

Eğer `"status": 4` ve `"message": "Masternode successfully started (KTDIP3)"` mesajını görüyorsanız masternode'unuz başarıyla çalışıyor ve zincir üstünde aktiftir.

Otomatik ödemeye aktarılmayı (`flush`) bekleyen KTIP-0015 `rewarddb` birikmiş kazançlarınızı (ödül cüzdanınızda veya herhangi bir ödül adresinde) izlemek için şu komutları çalıştırabilirsiniz:
```bash
kristatech-cli getwalletaccruedrewards
kristatech-cli getaccruedreward "<ODUL_ADRESI>"
kristatech-cli getrewardledgerinfo
```

### Sık Karşılaşılan Durum Kodları (Status Codes):
* `0 (ACTIVE_MASTERNODE_INITIAL)`: Düğüm yeni başladı, henüz soğuk cüzdandan anons edilmedi.
* `1 (ACTIVE_MASTERNODE_SYNC_IN_PROCESS)`: Düğüm senkronize ediliyor, bitmesi beklenmeli.
* `3 (ACTIVE_MASTERNODE_NOT_CAPABLE)`: Masternode çalışmaya uygun değil (IP eşleşmedi, cüzdan kilitli vb.). Detay için `message` alanını okuyun.
* `4 (ACTIVE_MASTERNODE_STARTED)`: Masternode sorunsuz çalışıyor.

---

## 6. Model D Ödülleri, KTIP-0015 `rewarddb` Birikmiş Ödemeleri ve Staking Notları
* **Geliştirici Fonunun Staking'den Muaf Tutulması**: Konsensüs ağırlığının geliştirici hazinesinde merkezileşmesini önlemek ve maksimum merkeziyetsizliği sağlamak amacıyla, protokol Geliştirici Fonu (Developer Fund) çıktılarını Proof-of-Stake staking hakkından kesin olarak muaf tutar.
* **Birleştirilmiş Yükseltme Dönemleri (`v2.6.0.0`, Protokol `71013`, `MIN_PEER_PROTO_VERSION = 71012`)**: Masternode kurulumları blok yüksekliğinden bağımsız olarak **herhangi bir zamanda** yapılabilir (zincir sıfırlaması yoktur; genesis hash, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` aynen korunur). Konsensüs yükseltmeleri 3 birleştirilmiş `UpgradeIndex` döneminden oluşur:
  1. **`BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0`)**: Temel ağ kuralları ile Blok `1` itibarıyla kalıcı kurallar (`nHeight >= 1` doğrudan aktif): KTDIP3 Deterministik Masternode'lar (`protx`, BLS12-381), **KTIP-0013 Rev 3 Emanetsiz Paylaşımlı Masternode'lar (`OP_CHECKTEMPLATEVERIFY` BIP-119, `MuSig2` BIP-327, BIP-371/373 PSBT ve değişmez çoklu ödemeli KTDIP3 `v3` `vPayees`)**, KTIP-0015 Deterministik Birikmiş Ödül Defteri (`rewarddb`), SegWit/Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` compact blocks), UTXO Hijyeni (`OP_RETURN <"KTBRN">` sıfır-UTXO yakımı, `240` blokluk dönem temel hazinesi) ve Uyarlanabilir Kayıt PoW'u (`HashX11KVS`, Mainnet `15-19` bit / Testnet `12-16` bit / Regtest `8-12` bit, `20` blok tazelik, `240` blok kiralama, 150 tavan).
  2. **`UPGRADE_MODELD` (`"ModelD"`, Mainnet, Testnet ve Regtest üzerinde Blok `200`)**: PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2, P2PKH blok imzaları, Stake Min Depth v2 (Mainnet'te `600` onay + prevout derinliği -> PoS `#602+` yüksekliğinde canlı; Testnet'te `30`), `10` koltuklu ADAM/PoMBL kooperatif madencilik, PoBLS koordinatör devri ve KTIP-0016 Model D (`45/35/20`, `M < 25` erken-MN LLMQ ramp-in ile) ekonomisini birleştiren Blok-200 Hibrit Geçiş Dönemi (`nAdamQuorumEnforcementHeight = 200`, `nTreasuryGovernanceStartHeight = 200`). 1-blok gecikmeli `"KTLQ"` LLMQ korum makbuzları `IsModelDActive(nHeight - 1)` üzerinden **Mainnet `202+` (Testnet/Regtest `201+`)** itibarıyla otomatik etkinleşir.
  3. **`UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NO_ACTIVATION_HEIGHT = -1`)**: Standart test/yükseltme iskeleti yer tutucusu.
* **KTIP-0016 Katı 3 Katmanlı Rol Ayrımı ve Model D Dağılımı (`%93` Net Havuzun `45 / 35 / 20` Paylaşımı)**: `240` blokluk dönemdeki `%7` durumsuz Temel Hazine payı düşüldükten sonra (Dönem 0 = `17,00 KRISTA` Brüt / `15,81 KRISTA` Net; her `259.200` blokta `-%2,15` azalım, günlük `2.880` blok), ödüller katı rol ayrımına göre dağıtılır (`0 -> 250 -> 4.200 KRISTA`; eski `10 KRISTA PoW-Lock` kaldırılmıştır ve `"bad-txns-powlock-deprecated"` hatasıyla reddedilir):
  * **Masternode'lar (`4.200 KRISTA`, KTDIP3 — ADAM Madenciliğinden Hariç Tutulur)**: `SelectAdamNodes` işlevi `masternodeKeys` anahtarlarını `minerPool` havuzundan kesin olarak çıkarır. MN'ler yalnızca şu rolleri üstlenir:
    * **İmzacı-Odaklı LLMQ Korumu (Kararlı Durum `M >= 25` Net Havuzun `%35,00`'ı)**: Blok başına `5,53350000 KRISTA` (Dönem 0'da günlük `15.936,48 KRISTA`), dinamik `5 -> 9 -> 11 -> 15` BFT BLS12-381 korumlarında (`floor(2N/3)+1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`) doğrulanan 1-blok gecikmeli `"KTLQ"` imzacıları arasında `35% / N` oranında eşit bölünür (`M < 25` erken dönemde `%35 * max(1, M) / 25` ölçeğinde başlar ve kalan pay ADAM madencilerine aktarılır) ve `rewarddb` üzerinde biriktirilir.
    * **Pasif Masternode Kuyruğu (Net Havuzun `%10,00`'u)**: Blok başına `1,58100000 KRISTA` (Dönem 0'da günlük `4.553,28 KRISTA`), `rewarddb` üzerinde biriktirilir.
    * **PoBLS Koordinatörü (PoS Bloklarında `%3,00`)**: Olgunlaşmış Aktif MN'ler arasından tekdüze birincil seçim (`SHA256D(adamSeed || "ADAM_MN_COORD_V6")`) ve `>= 2` MN varken `45 sn` XOR sıralamalı yedek (`GetAdamFallbackCoordinatorCandidates`) ile yürütülür (PoS bloklarında `%3,00` = `0,47430000 KRISTA`/blok `rewarddb` üzerinde biriktirilir; PoW blok üreticisi `%20,00` = `3,16200000 KRISTA` + `%100` işlem ücretlerini eşleşen flush ile anında `vout[0]` üzerinden alır; PoS Staker `%17,00` = `2,68770000 KRISTA` + `%100` işlem ücretlerini anında coinstake olarak alır).
  * **ADAM Madenci Komitesi (`10` MN-Dışı Koltukta Net Havuzun `%35,00`'u)**: Blok başına `5,53350000 KRISTA` (günlük `15.936,48 KRISTA`; Dönem 0'da çözülen koltuk başına `0,55335000 KRISTA`); çift yönlü taşma (`spillover`) ile `5` Coin-Lock (`250 KRISTA`, `%17,5`) + `5` Ücretsiz Giriş (`0 KRISTA`, `%17,5`) koltuğuna ayrılır (`nAdamThresholdModelD = 5` Mainnet/Regtest, `3` Testnet, en fazla `3`'e esner; `< 5` MN durumunda Coin-Lock yedeği `2` koltukla sınırlanır), `rewarddb` üzerinde biriktirilir.
  * **Talep Edilmeyen LLMQ / Madenci Yuvaları**: `%50` anında `OP_RETURN <"KTBRN">` yakımı + `%50` Birikmiş Hazine (`rewarddb`).
  * **Zincir Üstü PoSe Kuralları (`v2.6.0.0`)**: Doğrulanmış 1-blok gecikmeli `"KTLQ"` imzacıları ve aktif imzacı Koordinatör **`-5`** PoSe iyileşmesi alır; **`+5`** ceza **YALNIZCA** zincir üstünde yedek tarafından ikame edilen kaçırılmış birincil Koordinatöre uygulanır; LLMQ imzasına katılmayan düğümlere **`0`** ceza uygulanır (Mainnet'te `nPoseReviveCooldownBlocks = 120`, Testnet/Regtest'te `12`). PoSe cezalı bir VPS düzeltildikten sonra KRISTA-QT içindeki **Revive** (`ReviveMNDialog`, bekleme süresi dolunca `ProUpServTx` yayınlar) veya `protx update_service` ile canlandırılabilir.
* **KTIP-0015 Deterministik Birikmiş Ödül Defteri (`rewarddb`)**: Blok `1` (`BASE_NETWORK`) itibarıyla aktiftir. Pasif MN (`%10`), LLMQ İmzacı (`%35`), PoS Koordinatör (`%3`) ve ADAM Madenci Komitesi (`%35`) ödülleri her blokta dağınık mikro UTXO üretmek yerine `AppendDip3OrDirectPayment` aracılığıyla tanımlı ödül betiği (`scriptPayout` / isteğe bağlı `scriptOperatorPayout`) altında `rewarddb` üzerinde deterministik olarak birikir. Birikmiş bakiyeler; adres emisyona bağlı eşiğe (Dönem 0'da **`4,20000000 KRISTA`**; `max(0.01, GetBlockValue * 21 / 85)`) ulaştığında veya **`2.880` blok (`24 saat`)** işlem görmediğinde (`>= 0,0001 KRISTA` için) 1-blok gecikmeli FIFO sırasıyla (blok başına en fazla `16` aktarım) otomatik olarak zincir üstüne ödenir (`< 0,0001 KRISTA` toz altı bakiyeler `259.200` blok / `90 gün` sonra yakılarak budanır). Bekleyen ödemelerinizi **`getwalletaccruedrewards`** (veya `getaccruedreward "<adres>"` / `getrewardledgerinfo`) ile izleyebilirsiniz.

---

## 7. Güvenlik ve DoS/DDoS Koruması

Masternode IP adresleri P2P ağında anons edildiği için, aktif LLMQ Quorum üyeleri hedefli servis dışı bırakma (DoS/DDoS) saldırısı riski altındadır. Düğümünüzün ve ağın kararlılığı için aşağıdaki güvenlik standartlarının uygulanması **şiddetle tavsiye edilir**.

### A. UFW Güvenlik Duvarı Yapılandırması
Sunucuda sadece P2P bağlantı portunu (`27999`) dış dünyaya açın. RPC (`27979`) ve SSH (`22`) portlarını güvenli hale getirin.

```bash
# UFW'yi temizleyin ve varsayılan kuralları uygulayın
sudo ufw default deny incoming
sudo ufw default allow outgoing

# Sadece P2P portunu herkese açın
sudo ufw allow 27999/tcp comment 'KristaTech P2P'

# SSH portunu sadece kendi belirlediğiniz güvenli IP'ye açın (Örn: 1.2.3.4 yerine kendi IP'nizi yazın)
# UYARI: Kendi IP'nizi eklemeden SSH portunu kapatırsanız sunucuya erişiminizi kaybedersiniz!
sudo ufw allow from 1.2.3.4 to any port 22 proto tcp comment 'Safe SSH'

# RPC portunu sadece localhost veya portal sunucunuza açın
sudo ufw allow from 127.0.0.1 to any port 27979 proto tcp comment 'Local RPC'

# Güvenlik duvarını aktif edin
sudo ufw enable
```

### B. Fail2Ban ile DDoS ve Kaynak Tüketim Koruması
P2P portuna geçersiz veri göndererek düğümü kilitlemeye çalışan saldırganları engellemek için `fail2ban` kurun:

```bash
sudo apt-get install fail2ban -y
```

`/etc/fail2ban/jail.local` dosyasına aşağıdaki yapılandırmayı ekleyin:

```ini
[kristatech-p2p]
enabled = true
port = 27999
filter = nosmtp
logpath = /root/.kristatech/debug.log
maxretry = 5
findtime = 600
bantime = 86400
action = iptables-multiport[name=kristatech, port="27999", protocol=tcp]
```

### C. kristatech.conf Optimizasyonları
Düğümünüzün bellek (RAM) ve işlemci tüketimini sınırlandırmak için aşağıdaki parametreleri `kristatech.conf` dosyanıza ekleyin:

```ini
# Maksimum aktif P2P bağlantısı sayısını sınırlandırın (varsayılan: 256)
maxconnections=64

# BIP-324 v2 şifreli P2P aktarımı (varsayılan: 1, protokol 71013, min 71012) ve localhost RPC kısıtlaması
v2transport=1
server=1
rpcallowip=127.0.0.1
```

> [!TIP]
> **Sentry Düğüm ve Emanetsiz Paylaşımlı Masternode Seçenekleri:** Masternode'unuzu internete doğrudan açmadan DDoS korumalı Sentry sunucuları arkasında çalıştırmak için [Sentry_Node_Setup_TR.md](Sentry_Node_Setup_TR.md) rehberine; `4.200 KRISTA` teminatı 2–5 bağımsız cüzdan arasında doğrudan Qt6 masaüstü cüzdanında (**Masternode'lar -> Paylaşımlı -> + Paylaşımlı MN Oluştur / Katıl**, `sharedmn_offers.dat` disk kalıcılığına sahip canlı P2P `shmnoffer` [`>= 71011`] / `shmnjoin` ve `shmnocancel` [`>= 71013`] pazar yeri keşfi, `KTSMOFFER1:`/`KTSMJOIN1:` pano paketleri, Tek Tıkla Katıl ve `.ktsm` koordinasyonu ile) veya CLI üzerinden `OP_CTV + MuSig2 + BIP-371 PSBT` + anında ortak çıkış (14 `sharedmn` RPC alt komutu) ile kurmak için [Trustless_Shared_Masternode_Demo_TR.md](Trustless_Shared_Masternode_Demo_TR.md) rehberine göz atın.

