# Tek IP Üzerinde Çoklu Masternode (Multi-Masternode) Mantığı ve Yapılandırması

KristaTech (**v2.6.0.0**, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) üzerinde tek bir fiziksel sunucu (ve tek bir IPv4 adresi) üzerinde birden fazla `4.200 KRISTA` KTDIP3 masternode (tek sahipli `CProRegTx v2` ve KTIP-0013 emanetsiz Paylaşımlı Masternode `CProRegTx v3` kimlikleri dahil) çalıştırmak mümkündür. Bu doküman, bu mimarinin çalışma mantığını ve yapılandırma esaslarını açıklamaktadır.

---

## 1. Çalışma Mantığı (Mimarisi)

Geleneksel Dash/PIVX masternode yapısında, her masternode için ayrı bir IP adresi ve ayrı bir cüzdan sürecinin (process/daemon) çalışması gerekirdi. Bu durum sunucu tarafında yüksek RAM/CPU tüketimine ve her yeni düğüm için ek IP maliyetlerine yol açardı.

KristaTech'in dayandığı **DECENOMY** çekirdeği ise, tek bir çalışan `kristatechd` süreci (daemon) içerisinde **birden fazla masternode'u** aynı anda yönetme yeteneğine (Multi-Masternode) sahiptir.

### Temel Prensipler:
1. **Tek Süreç, Tek Port:** Sunucu üzerinde sadece varsayılan portta (`27999`) çalışan tek bir `kristatechd` süreci bulunur.
2. **Çoklu Kimlik (`v2` ve Paylaşımlı `v3`):** Bu tek süreç, `~/.kristatech/activemasternode.conf` dosyasında tanımlanan tüm özel anahtarları yükler. Her yapılandırılmış kimlik için (aynı `activemasternode.conf` sıcak düğümü üzerinde çalışan hem standart tek sahipli `CProRegTx v2` hem de çoklu ödemeli KTIP-0013 Paylaşımlı Masternode `CProRegTx v3` düğümleri dahil) deterministik KTDIP3 durumunu, dinamik BFT LLMQ korum imzalamayı (`QUORUMSIGSHARE`) ve PoBLS Koordinatör blok önerilerini (`PROPOSEBLOCK`) bağımsız olarak yönetir (eski P2P `mnb`/`mnp` heartbeat ping mekanizması kaldırılmıştır).
3. **Ağ Doğrulaması:** Soğuk cüzdan (Controller), her bir masternode için ayrı ayrı 4200 KRISTA teminat işlemini (collateral) kilitler ve ağa yayınlar. Düğümlerin hepsi aynı IP:27999 adresini paylaşsa da, her masternode'un benzersiz bir özel anahtarı ve TxID'si olduğu için ağ tarafından ayrı birer düğüm olarak kabul edilirler (`Rule 8`).
4. **Katı Rol Ayrımı ve Hot/Cold İmza İzolasyonu (KTDIP3 + KTIP-0016):** `BASE_NETWORK` kalıcı Blok `1` kuralları (KTDIP3 Mainnet, Testnet & Regtest Blok `#1`'den itibaren aktif; protokol `71013`, min `71012`) ve `UPGRADE_MODELD` (Blok `200`) kapsamında tüm `4.200 KRISTA` Masternode'lar `10` koltuklu ADAM madenci komitesinden **kesin olarak hariç tutulur** (`SelectAdamNodes`, `masternodeKeys` anahtarlarını `minerPool` havuzundan çıkarır; Mainnet `nAdamQuorumResilienceHeight = 16600` [Testnet/Regtest `1`] itibarıyla pasif/PoSe-yasaklı MN sahip anahtarları da `GetAdamMinerPoolSnapshot` içinde hariç tutulur) ve yalnızca dinamik `5 -> 9 -> 11 -> 15` (`floor(2N/3)+1`: `4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`, **Mainnet Blok `202+`** / Testnet & Regtest `201+` üzerinde 1-blok gecikmeli `"KTLQ"` makbuzu) LLMQ BFT imzalama (`M < 25` iken `M/25` ölçeklemesiyle yalnızca imzacıya `%35`'e kadar net havuz), Pasif MN kuyruğu (`%10`) ve PoBLS Koordinatör görevlerini (`Primary` çekilişi olgunlaşmış Aktif MN'ler arasından `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` ile tekdüze, `>= 2` MN varken `45 sn` XOR sıralamalı yedek `GetAdamFallbackCoordinatorCandidates`; `%3` PoS Koordinatör payı) yürütür. Soğuk cüzdan; taslakları, yerel takma adları (alias) ve şifreli operatör anahtarlarını doğrudan `wallet.dat` içindeki `mnmeta` kayıtlarında saklar (eski `masternode.conf` dosyası kaldırılmıştır) ve tek tık GUI **Start** veya `protx register` ile yalnızca zincir üstü `ProRegTx` / `ProUpServTx` / `ProUpRegTx` / `ProUpRevTx` işlemlerini yayınlar — LLMQ korum paylarını veya koordinatör mesajlarını asla imzalamaz. VPS Sıcak Düğümü (`masternode=1` + `activemasternode.conf`) kimliğini saf operatör BLS anahtarı (`blsPubKeyOperator` ve `SignBLSOperatorOnly`, boş `ecdsaSig`) ile doğrular; böylece operatör anahtarları sahip teminatından ve `scriptPayout` / `scriptOperatorPayout` ödül adreslerinden (`AppendDip3OrDirectPayment`) tamamen ayrılır.
5. **KTIP-0015 `rewarddb` Ödemeleri ve Zincir Üstü PoSe Adaleti:** Blok `1` (`BASE_NETWORK`) itibarıyla tüm Pasif MN (`%10`), LLMQ İmzacı (`%35`) ve PoS Koordinatör (`%3`) ödülleri `rewarddb` üzerinde deterministik olarak birikir ve bir ödül adresi Dönem 0'da **`4,20000000 KRISTA`** eşiğine (`max(0.01, GetBlockValue * 21 / 85)`) ulaştığında veya `2.880` blok (`24 saat`) işlem görmediğinde (`>= 0,0001 KRISTA`) 1-blok gecikmeli FIFO sırasıyla (blok başına en fazla `16` aktarım) otomatik olarak zincir üstüne aktarılır (`getwalletaccruedrewards` / `getaccruedreward "<adres>"` ile izlenebilir). Kimlik başına zincir üstü PoSe puanlaması; doğrulanmış `"KTLQ"` imzacıları ve aktif imzacı Koordinatör için **`-5`** iyileşme, **YALNIZCA** zincir üstünde yedek tarafından ikame edilen kaçırılmış birincil Koordinatör için **`+5`** ceza, LLMQ imzalamayanlar için ise **`0`** ceza uygular (Mainnet'te `ProUpServTx` diriltmesi için `nPoseReviveCooldownBlocks = 120`, Testnet/Regtest'te `12`; `ProUpRegTx` anahtar rotasyonu için `nProUpRegCooldownBlocks = 100`).

---

## 2. Kontrolcü Depolaması (`wallet.dat`) ve Sıcak Düğüm Yapılandırması

### A. Soğuk Cüzdan (Controller / Host) — `wallet.dat` (`mnmeta` + `protx`)
Soğuk kontrolcü meta verileri (takma adlar, `IP:port`, 15 onay bekleyen taslaklar ve şifreli operatör anahtarları) doğrudan şifreli `wallet.dat` veritabanında (`mnmeta`) tutulur. Artık elle `masternode.conf` düzenlemeye gerek yoktur (mevcut eski `masternode.conf` dosyaları ilk açılışta otomatik olarak `wallet.dat`'a aktarılıp düz metin WIF özel anahtarları `***REDACTED***` olarak sansürlenmiş ve `0600` izinli `masternode.conf.migrated` olarak arşivlenir):

```bash
# Sıcak düğümde operatör BLS anahtar çifti & Proof-of-Possession üretin (BASE_NETWORK altında Blok 1'den itibaren ProRegTx v2 için blsPoP zorunludur):
# protx bls_generate  -> {"secret": "...", "public": "<MN1_BLS_PUB>", "pop": "<MN1_BLS_POP>"}
# Aynı VPS IP'sini paylaşan birden fazla düğümü zincir üstüne kaydedin:
# - GUI Sihirbazı 3. Adım: Operator BLS Public Key alanına <MN1_BLS_PUB>:<MN1_BLS_POP> yapıştırın
# - CLI/RPC: <MN1_BLS_PUB> değerini 5. argüman, <MN1_BLS_POP> değerini 9. argüman olarak geçin (operatör anahtarı wallet.dat içindeyse isteğe bağlıdır)
protx register <MN1_TXID> 1 203.0.113.10:27999 <MN1_OWNER_ADDR> <MN1_BLS_PUB> <MN1_VOTE_ADDR> 0 <MN1_PAYOUT_ADDR> <MN1_BLS_POP>
protx set_alias <MN1_TXID>:1 mn1_203
protx wallet_list
```

*Farklı takma adlar aynı IP adresini ve varsayılan portu paylaşabilir (`Rule 8`).*

### B. Sıcak Düğüm (VPS Sunucu) - `activemasternode.conf`
VPS sunucusundaki veri dizininde (`~/.kristatech/activemasternode.conf`) o sunucu üzerinde barındırılacak tüm masternode özel anahtarları listelenir:

```text
# Format: alias activemasternodeprivkey [bls_privkey_hex]
# (bls_privkey_hex belirtilmezse KristaTech Core, activemasternodeprivkey üzerinden BLST_KeyGen ile BLS12-381 anahtarını deterministik olarak türetir.)
mn1_203 <MN1_PRIVKEY_WIF> <MN1_BLS_PRIVKEY_HEX>
mn2_203 <MN2_PRIVKEY_WIF> <MN2_BLS_PRIVKEY_HEX>
mn3_203 <MN3_PRIVKEY_WIF> <MN3_BLS_PRIVKEY_HEX>
```

### C. Sıcak Düğüm (VPS Sunucu) - `kristatech.conf`
VPS sunucusundaki veri dizininde (`~/.kristatech/kristatech.conf`), herhangi bir masternode özel anahtarı yazmadan çoklu-masternode modunu etkinleştirin:

```ini
masternode=1
listen=1
txindex=1
server=1
daemon=1
v2transport=1
```

> [!IMPORTANT]
> Sıcak Düğümdeki `kristatech.conf` dosyasına **asla** `masternodeprivkey=...` veya `masternodeaddr=...` satırı yazmayın. Sunucudaki tüm aktif masternode özel anahtarları yalnızca `activemasternode.conf` (`0600` izinli) dosyasında tutulmalı, `kristatech.conf` içerisinde yalnızca `masternode=1` bulunmalıdır.

---

## 3. Avantajları

1. **Düşük Kaynak Tüketimi:** Her masternode için ayrı bir `kristatechd` süreci çalıştırmak yerine tek bir süreç çalıştığı için sunucu belleği (RAM) ve işlemci (CPU) kullanımı minimumda kalır.
2. **IP Tasarrufu:** Ekstra IPv4 veya IPv6 adresi satın alma gereksinimi olmadan, tek bir IPv4 adresi üzerinden sınırsız masternode (bakiye yettiği ölçüde) çalıştırılabilir.
3. **Port Karışıklığı Yoktur:** Ağ kurallarının gerektirdiği varsayılan `27999` portundan sapmaya gerek kalmaz.
4. **Basit Yönetim:** Sunucuda ağ ayarları (bind, route, virtual interfaces vb.) ile uğraşmaya gerek yoktur.
