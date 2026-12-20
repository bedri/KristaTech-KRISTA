# Sentry Node (Sınır Düğümü) Kurulum Kılavuzu

Sentry Node mimarisi, KristaTech (**v2.6.0.0**, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) üzerinde gerçek `4.200 KRISTA` KTDIP3 Masternode'unuzu (ve operatör BLS quorum/koordinatör imzalama anahtarlarınızı) hedefli DDoS/DoS saldırılarından korumak için tasarlanmış gelişmiş bir altyapı çözümüdür.

Bu mimaride, gerçek masternode'unuz dış dünyaya tamamen kapatılır (yalnızca `127.0.0.1` loopback arayüzüne bağlanıp tüm genel gelen bağlantıları güvenlik duvarıyla reddeder) ve P2P ağıyla yalnızca DDoS korumalı public proxy düğümleri (Sentry Node) üzerinden BIP-324 v2 şifreli aktarımıyla (`v2transport=1` varsayılan olarak etkindir; hem Sentry hem de Masternode düğümleri **v2.6.0.0** / `PROTOCOL_VERSION = 71013` ve `MIN_PEER_PROTO_VERSION = 71012` sürümünü çalıştırmalıdır — `< 71012` eşlerinin bağlantısı kesilir) haberleşir.

---

## Mimarinin İşleyişi

```mermaid
graph TD
    Attacker["Saldırgan / Botnet"] -- "DDoS Saldırısı" --x Sentry["Sentry Node - DDoS Korumalı IP"]
    Sentry -- "Güvenli P2P Geçidi" --- Masternode["Masternode - Gizli/Private IP"]
    Masternode -- "outbound connection" --> Sentry
```

* **Sentry Node (Sınır Sunucusu):** DDoS korumalı (OVH, Path.net, Cloudflare Magic Transit vb.) herhangi bir public sunucu. Dış dünya sadece bu düğümün IP adresini görür.
* **Masternode (Ana Sunucu):** Masternode cüzdanınızın çalıştığı sunucu. `listen=1` + `bind=127.0.0.1` + UFW `deny incoming` ile dışarıdan hiçbir public bağlantıyı kabul etmez (`masternode=1` başlatma şartını koruyarak), sadece kendi Sentry düğümünüze dışa doğru (outbound) bağlanır.

---

## Kurulum Adımları

### 1. Sentry Node (Sınır Sunucusu) Yapılandırması
Sentry sunucusunda standart `kristatechd` daemon'ını kurun. Bu düğümün teminat, cüzdan bakiyesi veya masternode özel anahtarı barındırmasına gerek yoktur.

`kristatech.conf` dosyasını yalnızca aktarım (relay) izolasyonu sağlayan standart parametrelerle (yüksek bağlantı kapasitesi; cüzdan, staking ve masternode imzalama kapalı) düzenleyin:
```ini
# Sentry Node Yapılandırması (Durumsuz Açık Aktarım Düğümü, Protokol 71013 / min 71012 / BIP-324)
server=1
daemon=1
listen=1
port=27999
maxconnections=256
v2transport=1
masternode=0
staking=0
disablewallet=1
```

Sentry sunucusunun IP adresini kaydedin (Örn: `198.51.100.50`).

---

### 2. Gerçek Masternode Yapılandırması (Gizli)
Gizli masternode sunucunuzda `kristatech.conf` dosyasını dışa doğru P2P bağlantılarını **yalnızca** kendi Sentry düğüm(ler)inize açacak, sadece `127.0.0.1` arayüzünü dinleyecek (`src/init.cpp` gereği `masternode=1` iken `listen=1` zorunludur ve `-connect=` aksi hâlde `listen`'i kapatır) ve **kendi gerçek IP adresini asla ağa anons etmeyecek** şekilde düzenleyin (açıklama satırlarını ayrı satıra yazın):

```ini
# Masternode Yapılandırması (Gizli Doğrulayıcı)
server=1
daemon=1
txindex=1
# masternode=1 için zorunlu; dış internete kapalı kalmak için yalnızca loopback bağlanır
listen=1
bind=127.0.0.1
port=27999
# BIP-324 v2 şifreli P2P aktarımı (varsayılan: 1)
v2transport=1

# Sadece kendi Sentry düğüm(ler)inize bağlanın
connect=198.51.100.50:27999

# ÖNEMLİ: externalip= satırına gizli sunucunuzun gerçek IP adresini ASLA yazmayın!
# Soğuk kontrolcü cüzdandan yaptığınız ProRegTx kaydında herkese açık IP tanımlıyorsanız,
# DDoS korumalı Sentry IP adresinizi (198.51.100.50:27999) kullanın.

# Masternode Modu
masternode=1
```

> [!NOTE]
> Masternode anahtarları, tek IP üzerinde çoklu masternode (multi-masternode) desteği için `activemasternode.conf` üzerinden yönetilir (`kristatech.conf` içine `masternodeprivkey` yazılmaz). KRISTA konsensüsü aktif Masternode'ları **KTDIP3** (`BASE_NETWORK` kalıcı Blok `1` kuralları, Mainnet, Testnet & Regtest: `evodb`, harcanmamış `4.200 KRISTA` teminatlı `ProRegTx` v2 / Paylaşımlı MN `ProRegTx` v3 ve saf operatör `blsPubKeyOperator` konsensüs imzası) ve `UPGRADE_MODELD` (Blok `200`; Mainnet'te Blok `202+` ve Testnet/Regtest'te Blok `201+` itibarıyla 1-blok gecikmeli `"KTLQ"` makbuzları) üzerinden %100 zincir üstü deterministik olarak takip ederken KTIP-0016 Masternode'ları `10` koltuklu ADAM madenci komitesinden kesin olarak hariç tutar (`SelectAdamNodes`, `masternodeKeys` anahtarlarını `minerPool` havuzundan çıkarır). Gizli Masternode'unuz gerçek IP adresini hiç ifşa etmeden dışa doğru Sentry bağlantısı üzerinden **dinamik 2/3 BFT LLMQ kurullarına** (`5 -> 9 -> 11 -> 15` üye ölçeğinde `4-of-5`..`11-of-15`, `M < 25` iken `M/25` erken-MN artışı ile yalnızca imzacıya **%35'e kadar** net havuz), **Pasif MN kuyruğu (`%10`)** ödemelerine ve **PoBLS Koordinatör** görevlerine (`Primary` çekilişi olgunlaşmış Aktif MN'ler arasından `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` ile tekdüze, `45 sn` XOR sıralamalı yedek `GetAdamFallbackCoordinatorCandidates`, `%3` PoS payı, varsayılan `800ms` Birleşik Koordinatör PoS Açık Artırması) kesintisiz katılır. Tüm MN ödülleri KTIP-0015 `rewarddb` üzerinde birikir (Dönem 0 aktarım eşiği `4,20000000 KRISTA`; `getwalletaccruedrewards` ile izlenir) ve PoSe puanlaması doğrulanmış `"KTLQ"` imzacıları ile aktif imzacı Koordinatör için **`-5`** iyileşme, **YALNIZCA** zincir üstünde yedek tarafından ikame edilen kaçırılmış birincil Koordinatör için **`+5`** ceza ve LLMQ imzalamayanlar için **`0`** ceza uygular (Mainnet'te `nPoseReviveCooldownBlocks = 120`).

Düğümü başlatın:
```bash
kristatechd
```

---

## Güvenlik Duvarı (Firewall) Önlemleri

Gerçek masternode sunucusunda dışarıdan gelen tüm P2P trafiğini UFW ile engelleyin ve yalnızca kendi yönetim IP'nizden SSH erişimine izin verin (Sentry düğümünüze giden dışa doğru bağlantılar `default allow outgoing` ile açık kalır):

```bash
# UFW varsayılan kurallarını uygulayın (27999 dahil tüm gelen istekleri kapatır)
sudo ufw default deny incoming
sudo ufw default allow outgoing

# SSH portunu sadece kendi yönetim IP'nize açın (1.2.3.4 yerine kendi IP'nizi yazın)
sudo ufw allow from 1.2.3.4 to any port 22 proto tcp comment 'Safe SSH'

# UFW'yi aktif edin
sudo ufw enable
```

### Bu mimari neden güvenlidir:
1. Gizli Masternode sunucunuzun gerçek IP adresi P2P `addr` mesajlarında veya zincir üstü `ProRegTx` servis kaydında asla anons edilmez ve dışarıdan gelen tüm paketler hem UFW hem de `bind=127.0.0.1` loopback dinleyicisi katmanında düşürülür.
2. Masternode'unuz blok verilerini senkronize etmeyi (ve `ADAMSOL` gibi genel P2P aktarım mesajlarını iletmeyi), PoBLS Koordinatör blok önerilerini (`PROPOSEBLOCK`) yayınlamayı ve BFT LLMQ korum imza paylarını (`QUORUMSIGSHARE`) oylamayı tamamen DDoS korumalı Sentry sunucunuz üzerinden sürdürür.
3. Sentry sunucunuz yoğun bir hacimsel DDoS saldırısı altında kalsa bile imzalama anahtarlarınızın bulunduğu gizli masternode sunucunuz hiçbir zarar görmez; yeni bir Sentry IP'si ekleyip `connect=` satırını güncelleyerek kesintisiz devam edebilirsiniz.
