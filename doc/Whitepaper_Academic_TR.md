# KristaTech (KRISTA): Üç Katmanlı Kooperatif Konsensüs, Ultrametrik BLS Önerici Seçimi, Deterministik Ödül Defteri ve Bildirimsel Taproot Akıllı Sözleşmelerinin Biçimsel Spesifikasyonu

**Protokol Temeli:** `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, konsolide 3 epok: `BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`)  
**Belge Türü:** Bağımsız Akademik Teknik Rapor / Makale (`doc/Whitepaper_Academic_TR.md`)  
**Anahtar Kelimeler:** Bizans Hata Toleransı (BFT), Kooperatif Hibrit Konsensüs, Üç Katmanlı Rol Ayrımı (`KTIP-0016`), Doğrulanabilir Rastgele Fonksiyonlar (VRF), BLS12-381 Eşik İmzalar, Ultrametrik Lider Seçimi, Deterministik Birikimli Ödül Defteri (`KTIP-0015`), Yerel SegWit / Taproot (BIP-141/341), Turing-Bütünlüksüz Akıllı Sözleşmeler, Deflasyonist Kriptoekonomi.

---

## Özet

Açık blokzincir protokolleri; merkezsizlik, uyarlanabilir Hizmet Engelleme (DoS) ve lider hedefleme saldırılarına direnç, kısmi eşzamanlılık altında canlılık (liveness), UTXO durum şişkinliğinin (state bloat) sınırlandırılması ve genel amaçlı akıllı sözleşme sanal makinelerinin doğrulama karmaşıklığı arasında süregelen bir gerilimle karşı karşıyadır. Bu çalışmada, **zincir sıfırlaması gerektirmeksizin** (`Genesis hash`, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` değişmeden) konsolide edilmiş üç epoklu `Consensus::UpgradeIndex` durum makinesi (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`) üzerinde çalışan UTXO tabanlı hibrit Emek Kanıtı / Hisse Kanıtı (PoW/PoS) blokzinciri **KristaTech (KRISTA)** (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) protokolünün biçimsel mimari ve güvenlik spesifikasyonu sunulmaktadır.

KTIP-0016 mimarisi altında protokol, konsensüs aktörlerini kesin çizgilerle ayrılmış **üç katmana** (`0 -> 250 -> 4.200 KRISTA`) böler: (1) deterministik **KTDIP3** Masternode'lar (`4.200 KRISTA`; hem tek sahipli `v2` hem KTIP-0013 `v3` emanetsiz `OP_CTV + MuSig2 + Anında Ortak Çıkış + P2P shmnoffer/shmnjoin/shmnocancel` paylaşımlı Taproot kasaları dahil) **ADAM (A Decentralized Approach Model)** madenci komitesinden (`minerPool`) tamamen dışlanır (`nAdamQuorumResilienceHeight = 16600` Mainnet / `1` TN-RT itibarıyla aktif olmayan/PoSe yasaklı MN sahip anahtarları da `GetAdamMinerPoolSnapshot` içinde dışlanır) ve yalnızca dinamik **Uzun Ömürlü Masternode Quorumları (LLMQ)** ($N_Q \in \{5, 9, 11, 15\}$, eşik $\lfloor 2N_Q/3 \rfloor + 1$; `16600+` Mainnet / `1+` TN-RT'de epok ortası devir tamamlamasıyla) kesinliği, Pasif MN ödül seçimi ve `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` üzerinden tekdüze Birincil / `45sn` XOR sıralı PoBLS Koordinatörlüğü rollerini üstlenir; (2) **Coin-Lock** madencileri (`250 KRISTA` CLTV, `100+` onaylı girdi) **`10` koltuklu** (`ADAM_MODELD_MINERS_COUNT = 10`) ADAM madenci komitesinde **`5`** ayrılmış koltuk alır; (3) **Free Entry** madencileri (`0 KRISTA`, uyarlanabilir `15–19 bit` Mainnet `HashX11KVS` PoW, `20` blok meydan okuma tazeliği, `240` blok kira, 150 tavan) **`5`** kalıcı izinsiz koltukla katılır (`Coin-Lock <-> Free` çift yönlü taşma ile `10` koltuğa tamamlanır; eski `10 KRISTA` PoW-Lock basamağı `"bad-txns-powlock-deprecated"` ile kalıcı olarak kaldırılmıştır; ayrıca `nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` TN-RT itibarıyla **Aşama 4 Acil Durum Canlılığı** `300s+` sonunda eşiği `3`'ten `0`'a indirir). Önerici katmanında **Proof of BLS (PoBLS)**, $(\{0,1\}^{256}, \oplus)$ uzayında XOR uzaklığı $D_i = T_i \oplus T_{\text{target}}$ üzerinden bir ultrametrik yedek sıralaması tanımlar; **En İyi Çekirdek UTXO Seçimi (`256`'lık tarama)** ile **Birleşik Koordinatör PoS Müzayedesi (`800 ms` varsayılan, `ADAM_SLOT_PRIORITY_WINDOW_MS = 2.500 ms`)** ve $\mathbb{Z}_{2^{256}}$ halkası üzerinde tek asal çarpanlı (coprime) çarpanlarla ağırlıklandırılmış $P(17,3) = 4.080$ adet üç algoritmalı durumsuz (stateless) özetleme zinciri ile eşleştirilir. Blok kesinliği, `vQuorumSig` ve `vAdamCoordinatorSig` tanık verilerinin `SER_GETHASH` serileştirmesiyle `CBlockHeader::GetHash()` fonksiyonundan kriptografik olarak izole edildiği `FORMAT_COMPACT_AGG_BLS = 0x02` flat 99 baytlık $O(1)$ kompakt birleşik BLS12-381 sertifikaları (veya P2PK başlangıç yedeğinde `0x03`) ile sağlanır ve **Mainnet'te Blok `202+`** (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`; Testnet/Regtest'te `201+`) itibarıyla 1-blok gecikmeli `"KTLQ"` quorum makbuzlarıyla zincir üstünde belgelenir. Yürütme güvenliği, `BASE_NETWORK` (Blok `1`+) ile etkinleşen **Yerel SegWit Taproot** (`OP_1 <32B>`, BIP-141/143/144/173/340/341/342/350, `NODE_WITNESS`, `OP_CTV`, `wtxid` kompakt bloklar) betik-yolu taahhütlerine derlenen döngüsüz JSON-to-`CScript` bildirimsel dili **MESCAL** (maksimum derinlik `32`, AST adımı `2.048`) tarafından garanti edilir. Son olarak KRISTA; 2. bloktan itibaren başlayan ($17,00\text{ KRISTA}$ brüt / $15,81\text{ KRISTA}$ net) ve her `259.200` blokta `-%2,15` azalan geometrik emisyon eğrisiyle asimptotik **$210\text{M}$ sert arz tavanı** ($S_{\max} \approx 204,95\text{M}$) altında **KTIP-0016 `45 / 35 / 20` Model D** dağılımını (`%10` Pasif MN, `M < 25` iken `%35 * max(1, M) / 25` doğrusal rampalı en fazla `%35` İmzacı Odaklı `"KTLQ"` LLMQ [artığı 1:1 ADAM komitesine aktarılır], `%35+` `10` koltuklu ADAM madencileri [`%3,50` = `0,55335 KRISTA` taban/koltuk], `%20` Blok Üreticisi [PoS'ta `%17` Staker + `%3` MN Koordinatörü]) ve UTXO şişkinliğini `%85–90` azaltan **KTIP-0015 `rewarddb`** birikimli ödül defterini (`4,20 KRISTA` Dönem 0 eşiği, `2.880` blok hareketsizlik, `259.200` blok toz budaması, blok başı en fazla `16` ödeme, sahipsiz slotlarda `%50` anında `OP_RETURN <"KTBRN">` sıfır-UTXO yakımı + `%50` Birikimli Hazine) yürütür.

---

## 1. Giriş

Nakamoto konsensüsü [1], açık ve izinsiz ağların hesaplama çoğunluğu varsayımları altında yalnızca eklenebilir (append-only) bir dağıtık defteri sürdürebileceğini göstermiştir. Bununla birlikte, Emek Kanıtı (PoW), Hisse Kanıtı (PoS) ve masternode destekli mimarilerde on yılı aşkın saha deneyimi [2, 3, 4], dört yapısal zafiyeti sürekli biçimde ortaya koymuştur:

1. **Ekonomik Yoğunlaşma, Tek-Kaynak Tekeli ve Rol Çakışması:** Saf PoW sistemleri donanım ve enerji oligopolilerine yönelirken, saf PoS tasarımları dışsal bir fiziksel emek tabanı olmaksızın servet birikimine ("nothing-at-stake" ve maliyetsiz zincir simülasyonu) açıktır [5]. Öte yandan masternode'ların hem kesinlik quorumlarında hem de madencilik bulmaca komitelerinde eşzamanlı yer aldığı hibrit sistemlerde rol çakışması ve gereksiz CPU yükü doğar.
2. **Öngörülebilir Önerici Hedeflenebilirliği:** Gelecek blok önericisinin önceden bilinir veya öngörülebilir olduğu protokollerde uyarlanabilir bir saldırgan, slot öncesinde liderleri seçici biçimde DoS saldırısı, rüşvet veya izolasyonla hedef alarak canlılığı bozabilir ve sansür uygulayabilir.
3. **Entropi Öğütme (Grinding), Başlık Şekillendirilebilirliği ve Mikro-UTXO Şişkinliği:** Konsensüs tanıkları blok özeti türetimine katıldığında veya anahtar rotasyonları olgunlaşma gecikmesi olmadan anında yürürlüğe girdiğinde, blok üreticileri gelecekteki seçimleri yanlı hale getirmek için imza kombinasyonlarını öğütebilir. Ayrıca çok katılımcılı blok ödüllerinin her 30 saniyelik blokta doğrudan UTXO olarak basılması `chainstate` üzerinde yıllık on milyonlarca toz UTXO üretir.
4. **Sanal Makine Yürütme Riskleri:** Turing-bütünlüklü akıllı sözleşme çalışma zamanları; UTXO değer transferiyle doğrudan ilgisiz olan sınırsız durum patlaması, yeniden giriş (re-entrancy) vektörleri ve deterministik olmayan gas piyasaları üretir [6].

### Katkılar

Bu çalışma birleşik **KristaTech (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`)** protokol yığınını biçimselleştirerek beş somut katkı sunar:

- **K1 (Katı 3 Katmanlı Rol Ayrımı ve Sınırlı-Sybil Kooperatif Konsensüs):** `KTIP-0016` (`v2.3.1.0+`) spesifikasyonunu tanımlayarak; `4.200 KRISTA` Masternode'ların `SelectAdamNodes` içinde `minerPool`'dan tamamen dışlanmasının (`nAdamQuorumResilienceHeight = 16600` Mainnet / `1` TN-RT itibarıyla aktif olmayan/PoSe yasaklı MN sahiplerinin de dışlanmasıyla), `10` koltuklu ADAM madenci komitesinin `5` Coin-Lock (`250 KRISTA`) + `5` Free Entry (`0 KRISTA`, `15–19 bit` uyarlanabilir `HashX11KVS`, 150 tavan) biçiminde ayrılmasının (`10 KRISTA` PoW-Lock kaldırılarak) ve $T = 5$ nominal madenci eşiği ile $\lfloor 2N_Q/3 \rfloor + 1$ BFT LLMQ kesinlik izolasyonunun birleşiminin Sybil madencilik ele geçirmelerine karşı koşulsuz güvenlik sağlarken izinsiz erişimi koruduğunu ve dürüst katılımcıları sansürlemeye yönelik finansal teşviki sıfırladığını ispatlıyoruz (*Teorem 3 ve Teorem 6*).
- **K2 (Ultrametrik PoBLS MN Rotasyonu & Şekillendirilemez BLS12-381 Quorum Kesinliği):** `ADAM_MN_COORD_V6` üzerinden tekdüze Birincil MN seçimini ve $(\{0,1\}^{256}, \oplus)$ üzerinde yalnızca Aktif MN'ler ($\ge 2$ MN iken) arasında yürütülen PoBLS XOR yedek sıralamasını (*Teorem 1*), $\mathbb{Z}_{2^{256}}$ üzerinde birebir (biyektif) tek çarpanlı $P(17,3) = 4.080$ durumsuz bulmaca zinciriyle birleştiriyor (*Teorem 2*) ve `SER_GETHASH` ile tanık-izole edilmiş, Mainnet'te `202+` (Testnet/Regtest'te `201+`) bloklarında lag-1 `"KTLQ"` makbuzları, eşzamanlı imza (equivocation) korumaları ve `nAdamQuorumResilienceHeight = 16600` (Mainnet; `1` TN-RT) epok ortası devir tamamlamasıyla mühürlenen dinamik BFT LLMQ yapısını ($N_Q \in \{5, 9, 11, 15\}$, eşik $\lfloor 2N_Q/3 \rfloor + 1$) biçimselleştiriyoruz (*Teorem 4 ve Teorem 5*).
- **K3 (Konsolide 3-Epoklu Durum Makinesi ve Canlılığı Koruyan Dayanıklılık):** Tarihsel 22/15 yükseltme bayrağından **zincir sıfırlaması olmaksızın** konsolide edilmiş 3-epoklu `Consensus::UpgradeIndex` durum makinesini (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`) ve boş-vektör yer tutucular, P2P müsamaha pencereleri (`3.000 ms` ADAM, `1.000 ms` LLMQ), PoBLS MN yedek devri ($t \ge 45\text{sn}$), aynı-hat madenci yedek ikamesi ($t \ge 60\text{sn}$), sınırlı eşik gevşetmesi ($t \ge 120\text{sn}$, $5 \rightarrow 4 \rightarrow 3$) ile **Aşama 4 Acil Durum Canlılığını** (`nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` TN-RT, `EMERGENCY_LIVENESS_TIMEOUT_SECS = 300`: `300s -> 2`, `360s -> 1`, `420s+ -> 0`) birleştiren gerçek zamanlı kurtarma protokolünü tanımlıyoruz (*Teorem 8*).
- **K4 (Bildirimsel Turing-Bütünlüksüz Taproot Sözleşmeleri):** `BASE_NETWORK` Blok `1`+ yerel SegWit/Taproot altında **MESCAL** dilinin biçimsel BNF gramerini, derleme semantiğini, sonlanma sınırlarını ($E_{\max} = O(k)$, maksimum AST adımı $2.048$, maksimum derinlik $32$) ve `OP_CTV` + `MuSig2` ile zorunlu katı BIP-341 Taproot betik-yolu entegrasyonunu kanıtlıyoruz (*Teorem 9*).
- **K5 (`45 / 35 / 20` Model D Kriptoekonomisi ve KTIP-0015 `rewarddb` Parasal Korunumu):** $210\text{M}$ sert arz tavanı altında $S_{\max} \approx 204.948.837\text{ KRISTA}$ değerine kapalı-form geometrik yakınsamayı (*Teorem 10*) kanıtlıyor, `45 / 35 / 20` Model D dağılımını (`%10` Pasif MN, `%35` `"KTLQ"` LLMQ [`M < 25` iken `M/25` rampa], `%35+` ADAM madencileri, `%20` Üretici), `-5 / +5 / 0` PoSe puanlamasını ve Blok `1`+ itibarıyla UTXO şişkinliğini `%85–90` azaltan `KTIP-0015` `rewarddb` `L-1` parasal korunum özdeşliğini inceliyoruz.

### Çalışmanın Yapısı

Bölüm 2; sistem, kriptografik ve tehdit modellerini konsolide 3-epoklu `Consensus::UpgradeIndex` durum makinesi, yetkili `v2.6.0.0` (`71013`) parametreleri ve `v2.5.0.0`–`v2.6.0.0` düğüm/cüzdan/P2P modernizasyonuyla birlikte tanımlar. Bölüm 3; üç katmanlı rol ayrımını, ADAM, PoBLS, özetleme zincirini, MPA çekirdeği / PoS Müzayedesini ve dayanıklılık mekanizmalarını ayrıntılandırır. Bölüm 4 güvenlik ve canlılık teoremlerini kurar. Bölüm 5 MESCAL dilini biçimselleştirir. Bölüm 6 kriptoekonomik ispatları, `45 / 35 / 20` ödül dengesini ve `KTIP-0015` `rewarddb` muhasebesini sunar. Bölüm 7 ve 8, KRISTA'yı literatürle karşılaştırır ve eşzamanlılık varsayımları ile gelecek biçimsel doğrulama yönelimlerini değerlendirir. Bölüm 9 sonuçları özetler.

---

## 2. Sistem Modeli, Kriptografik İlkel Yapılar, Tehdit Modeli ve Durum Makinesi

### 2.1. Ağ ve Zamanlama Modeli

Düğümler, BIP-324 v2 şifreli P2P taşıma ve `NODE_WITNESS` (`wtxid` kompakt bloklar) yetenekleriyle **kısmi eşzamanlılığa (partial synchrony)** [7] tabi asenkron bir eşler-arası (P2P) ağ üzerinde haberleşir: bilinmeyen bir Küresel Kararlılık Zamanı'ndan ($\text{GST}$) sonra dürüst düğümler arasında gönderilen tüm iletiler sınırlı bir $\Delta$ gecikmesi içinde ulaşır. Dürüst düğümlerdeki yerel saatler, konsensüs blok zaman damgalarına (`nTargetSpacing = 30sn` Mainnet/Testnet, `10sn` Regtest; Blok `200`+'da Time Protocol v2 `nTimeSlotLength = 15sn` ve `14sn` azami gelecek sapması) kıyasla dar ve sınırlı bir sapma içinde senkronize kalır.

Blok zamanının ilerleyişi zaman tabanlı koordinasyon ve komite yedeklerini ($45\text{sn}$ PoBLS rotasyonu, $60\text{sn}$ aynı-hat madenci devri, $120\text{sn}$ eşik gevşetmesi ve `nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` TN-RT itibarıyla $300\text{sn}$ Aşama 4 Acil Durum Canlılığı) tetiklediğinden, her düğüm dürüst teslimatları değerlendirirken `3.000 ms` ADAM çözüm müsamaha penceresi (`ADAM_SOLUTION_GRACE_WINDOW_MS`) ve `1.000 ms` LLMQ imza müsamaha penceresi uygular.

### 2.2. Katılımcı Sınıfları ve KTIP-0016 Katı 3 Katmanlı Rol Ayrımı (`0 -> 250 -> 4.200 KRISTA`)

KTIP-0016 (`v2.3.1.0+` / `v2.6.0.0`) kapsamında ağ, konsensüs aktörlerini birbirinden kesin çizgilerle ayrılmış **üç UTXO-bağlantılı katmana** ayırır (artı hisse tabanlı PoS/PoL blok önericileri):

1. **Katman 1 — Aktif Masternode'lar (`4.200 KRISTA`, KTDIP3):** Blok `1` (`BASE_NETWORK`) itibarıyla deterministik `evodb` kayıt defterinde (`ProRegTx`, `ProUpServTx`, `ProUpRegTx`, `ProUpRevTx`; tek sahipli `v2` ve KTIP-0013 `v3` `OP_CTV + MuSig2 + Anında Ortak Çıkış + P2P shmnoffer/shmnjoin/shmnocancel` Taproot kasaları dahil) izlenen, tam `4.200 KRISTA` harcanmamış teminat kilitleyen tam düğümlerdir. Soğuk sahip anahtarı (`pubKeyOwner`) ve ödeme betiğini sıcak operatör BLS12-381 anahtarından (`blsPubKeyOperator`) ayırırlar. **KTIP-0016 rol ayrımı gereği Aktif Masternode'lar `SelectAdamNodes` içinde `minerPool`'dan tamamen çıkarılır** (`nAdamQuorumResilienceHeight = 16600` Mainnet / `1` TN-RT itibarıyla aktif olmayan/PoSe yasaklı MN sahip anahtarları da `GetAdamMinerPoolSnapshot` içinde dışlanır; `block.vAdamMiners` veya madenci yedek listesinde asla yer almazlar) ve yalnızca üç kesinlik/koordinasyon görevini icra ederler:
   - Dinamik `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQ imzalama ($\lfloor 2N_Q/3 \rfloor + 1$: `4/5`, `7/9`, `8/11`, `11/15`; Mainnet `202+` / Testnet & Regtest `201+` itibarıyla lag-1 `"KTLQ"` makbuzu, net havuzun **`%35`**'ine kadar yalnızca imzacılara);
   - Deterministik VRF Pasif Masternode ödemesi (`GetModelDPassiveMasternodePayee`, net havuzun **`%10`**'u);
   - Birincil (`SHA256D(adamSeed || "ADAM_MN_COORD_V6")`) ve `45sn` XOR sıralı yedek PoBLS Koordinatörlüğü (PoS bloklarında **`%3`** Koordinatör payı).
2. **Katman 2 — Coin-Lock Madencileri (`250 KRISTA` CLTV):** `OP_CHECKLOCKTIMEVERIFY` aracılığıyla tam `MINER_REGISTRATION_LOCK_AMOUNT = 250 * COIN` kilitleyen madencilerdir. `ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100` onaylı girdi, blok başına en fazla `1` Coin-Lock kayıt işlemi (`ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1`), işlem başına `1` çıktı ve zorunlu `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` BLS12-381 bağlaması (`CheckRegistrationBlsBinding`) gerektirir. **`10` koltuklu** ADAM madenci komitesinde (`ADAM_MODELD_MINERS_COUNT = 10`) **`5` ayrılmış koltuğa** (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`, net havuzun **`%17,5`**'i) sahiptir.
3. **Katman 3 — Free Entry (Ücretsiz Giriş) Madencileri (`0 KRISTA`):** Blok `1` (`BASE_NETWORK`) itibarıyla daima açık, teminatsız (`0 KRISTA` çıktı değerli) izinsiz madencilerdir. `"SYBILV4"` (`KRZC`) ön eki altında uyarlanabilir `HashX11KVS` PoW çözerler: temel zorluk Mainnet'te `15`, Testnet'te `12`, Regtest'te `8` önde gelen sıfır bitidir ve aktif Free Entry kayıt sayısına göre (`<15`, `<35`, `<70`, `<110`, `>=110`) `+0..+4` ek bit yükselerek Mainnet'te **`15–19 bit`** (`12–16` Testnet, `8–12` Regtest) aralığında ölçeklenir. Her kayıt **`20`-blok meydan okuma tazeliği** (`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3 = 20`), **`240`-blok kiralama ömrü** (`ADAM_ZEROCOIN_POW_REG_PERIOD_V2 = 240`; Model D Testnet/Regtest'te `50`), **`150` tekil anahtar havuz tavanı** (`MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150`) ve zorunlu BLS PoP bağlamasına tabidir. `10` koltuklu ADAM madenci komitesinde **`5` kalıcı izinsiz koltuğa** (`ADAM_MODELD_FREE_TRACK_QUOTA = 5`, net havuzun **`%17,5`**'i) sahiptir.
4. **PoS / PoL Paydaşları (Staker'lar):** `UPGRADE_MODELD` (`200`) sonrasında olgunlaşmış UTXO'ları (Mainnet'te `nStakeMinDepthV2 = 600` onay $\rightarrow$ `#602+` canlı PoS; Testnet'te `30`; Regtest'te `2`) temel PoS (`1.0x`) veya canlı kendi kendini yenileyen Kilit Kanıtı (`PoL`, `3.0x`'e kadar) altında stake eden coin sahipleridir (`%17` Staker + `%100` işlem ücretleri; blok koordinasyonu için `%3` Aktif MN Koordinatörüne ayrılır).

*Emekliye Ayrılan Ara Katman (`10 KRISTA` PoW-Lock):* Önceki sürümlerdeki `10 KRISTA` Fonlu `PoW-Lock` ara katmanı KTIP-0016 ile kalıcı olarak kaldırılmıştır; `0` değerinden büyük tüm `MatchPoWLockRegistration` çıktıları `CheckTransaction`, `AcceptToMemoryPoolWorker`, `CheckBlock` ve `ConnectBlock` içinde `"bad-txns-powlock-deprecated"` hatasıyla koşulsuz reddedilir (`MatchPoWLockRegistration` yalnızca `0 KRISTA` Free Entry `IsZeroCoinPoWTransaction` için korunmuştur).

### 2.3. Kriptografik İlkel Yapılar ve Varsayımlar

Özet fonksiyonları için Rastgele Kâhin Modeli (ROM) altında standart hesaplama zorluğu varsayımları benimsenir:
- **Özet İlkel Yapıları:** $\text{SHA256D}(\cdot)$, $\text{HASH160}(\cdot)$, `HashX11KVS` (7 seviyeli özyinelemeli çoklu-hash PoW kayıt bulmacası) ve `kUniformAlgos` içindeki 17 tek geçişli bulmaca fonksiyonu çarpışma-dirençli ve öngörüntü-dirençli rastgele kâhinler olarak modellenir.
- **Eliptik Eğri ve Eşleştirme (Pairing) Kriptografisi:** İşlem kimlik doğrulaması `secp256k1` ECDSA (katı kanonik düşük-S DER doğrulaması) ve Taproot harcamaları için BIP-340/BIP-341 Schnorr imzalarını kullanır. Konsensüs VRF kanıtları, PoBLS bilet doğrulaması ve LLMQ eşik birleştirmesi; $\mathbb{G}_1 \times \mathbb{G}_2 \rightarrow \mathbb{G}_T$ eşleştirmesi üzerinde co-CDH zorluğu ve rol başına katı Etki Alanı Ayrım Etiketleri (DST) artı zorunlu **Sahiplik Kanıtı (PoP)** (`BLSDomain::PROTX_POP` ve madenci `CheckRegistrationBlsBinding` `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP`) ile rogue-key direnci varsayımı altında BLS12-381 (`supranational/blst`) kullanır [8].

### 2.4. Düşman Modeli (Adversary Model)

Aşağıdaki yeteneklere sahip hesaplamalı olarak sınırlı bir Olasılıksal Polinom Zamanlı (PPT) Bizans düşmanı $\mathcal{A}$ ele alınmaktadır:
- İstenen sayıda Sybil ECDSA ve BLS anahtar çifti üretmek (`Free Entry` havuz tavanı `150` ve `15–19` bit uyarlanabilir `HashX11KVS` bütçeleri dahilinde);
- `10` koltuklu ADAM madenci komitesinin keyfi bir koalisyonunu (hatta tüm `5` Coin-Lock + `5` Free Entry koltuğunu) ve aktif LLMQ Masternode'larının en fazla $f \le \lfloor (N_Q - 1)/3 \rfloor$ azınlık kesimini kontrol etmek;
- İşlem/başlık öğütme, tanık imzası ikamesi, aynı öneri slotunda çift imza (equivocation), eş madenci çözümlerinin veya `H-1` `"KTLQ"` imzalarının sansürlenmesi ya da $\text{GST}$ öncesinde ağ iletilerinin seçici düşürülmesi girişimlerinde bulunmak.

$\mathcal{A}$'nın aynı anda aktif LLMQ Masternode'larının $\ge \lceil 2N_Q/3 \rceil$ çoğunluğunu kontrol **etmediği** ve $\lambda = 128$ güvenlik parametresinde (`secp256k1`/`BLS12-381`) ihmal edilebilir $\text{negl}(\lambda)$ olasılığı dışında temel kriptografik ilkelleri kıramadığı varsayılır.

### 2.5. Konsolide `Consensus::UpgradeIndex` Durum Makinesi

KristaTech `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`), tarihsel bayraklardan arındırılmış **`3` temiz epoklu (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`)** `Consensus::UpgradeIndex` yapısını sıfır konsensüs sapmasıyla ve **zincir sıfırlaması gerektirmeden** (`Genesis hash = 0x00000d7b4d97465272fa0873f3dd993ff58078430b1a2e944474c5c18565b86a`, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` tamamen aynı kalarak) sürdürür (`src/consensus/params.h`, `src/consensus/upgrades.cpp`).

**Tanım 1 (Konsolide Epok Geçiş Fonksiyonu).** *Her $H \ge 0$ blok yüksekliği için yükseltme durum makinesi $\mathcal{U} = \{\text{BASE\_NETWORK}, \text{UPGRADE\_MODELD}, \text{UPGRADE\_TESTDUMMY}\}$ indeks kümesi üzerinde $\text{NetworkUpgradeState}(H, \text{params}, \text{idx}) \in \{\text{ACTIVE}, \text{PENDING}, \text{DISABLED}\}$ değerini şu biçimde belirler:*

$$\text{NetworkUpgradeActive}(H, \text{idx}) \iff (a_{\text{idx}} \ne -1) \land (H \ge a_{\text{idx}})$$

1. **`BASE_NETWORK` (`"Base"`, $a_0 = \text{ALWAYS\_ACTIVE} = 0$):** Temel ağ parametrelerini ve Blok `1` ($H \ge 1$) itibarıyla doğrudan aktif kalıcı konsensüs kurallarını kapsar:
   - *Yerel SegWit & Taproot & KTIP-0013:* BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` kompakt blok aktarımı, `OP_CHECKTEMPLATEVERIFY` (`BIP-119`), `MuSig2` (`BIP-327`), `BIP-371/373` PSBT ve **KTIP-0013 Rev 3** (`v3` çoklu ödeme kasaları, Anında Ortak Çıkış `0xfffffffd`, P2P `shmnoffer`/`shmnjoin`/`shmnocancel`);
   - *UTXO Hijyeni (`IsUtxoHygieneActive`):* Sıfır-UTXO `OP_RETURN <"KTBRN">` protokol yakımı (`BuildProtocolBurnScript`), blok-içi ödeme birleştirme (`CoalescePayments`) ve `240`-blokluk epok temel geliştirici hazinesi (`GetEpochBaseTreasuryPayout`);
   - *Uyarlanabilir Kayıt PoW (`HashX11KVS`):* `15–19 bit` Mainnet / `12–16 bit` Testnet / `8–12 bit` Regtest zorluğu, `20`-blok meydan okuma tazeliği (`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3`), `240`-blok kira ve 150 havuz tavanı;
   - *KTDIP3 Deterministik Masternode'lar:* `protx` özel işlemleri, `evodb`, BLS12-381 operatör kimlikleri;
   - *KTIP-0015 Deterministik Birikimli Ödül Defteri (`IsRewardLedgerActive`):* $H \ge 1$ itibarıyla `rewarddb` (`CRewardLedgerManager`, `v2.5.0.0` itibarıyla kalıcı `'U'` geri-alma kayıtlarıyla başlangıç çökme-sonrası otomatik geri sarım) üzerinden birikimli yerleşim.
2. **`UPGRADE_MODELD` (`"ModelD"`, Mainnet, Testnet ve Regtest'te $a_1 = 200$):** Birleşik Blok-200 Hibrit Geçiş Epokudur. `IsModelDActive(H)` üzerinden `v12` blok biçimini, `BIP65` CLTV ve Time Protocol v2 (`nTimeSlotLength = 15sn`) kurallarını, P2PKH blok imzalarını, PoS/PoL (`nStakeMinDepthV2 = 600` Mainnet $\rightarrow$ `#602+` canlı PoS; `30` Testnet; `2` Regtest), `10` koltuklu ADAM/PoMBL işbirlikçi madenciliğini, PoBLS MN koordinatör devrini ve KTIP-0016 `45/35/20` Model D ekonomisini tek geçişte etkinleştirir. Ek olarak `nAdamQuorumEnforcementHeight = 200` (Testnet/Regtest `0`), `nTreasuryGovernanceStartHeight = 200` (Mainnet/Testnet; Regtest `100`), `nAdamEmergencyLivenessHeight = 12165` (Mainnet; Testnet/Regtest `1`) ve `nAdamQuorumResilienceHeight = 16600` (Mainnet; Testnet/Regtest `1`) geçerlidir. Lag-1 `"KTLQ"` LLMQ makbuzları `IsModelDActive(H - 1)` ve Mainnet'te `H - 1 > nAdamQuorumEnforcementHeight` şartları üzerinden Mainnet'te **Blok `202+`** (Testnet/Regtest'te **`201+`**) noktasında etkinleşir.
3. **`UPGRADE_TESTDUMMY` (`"Test_dummy"`, $a_2 = \text{NO\_ACTIVATION\_HEIGHT} = -1$):** Standart test ve yükseltme çerçevesi yer tutucusudur.

*Tarihsel Evrim Notu:* Önceki `v2.0.0.1–v2.2.0.0` sürümlerinde ayrı enum girdileri olarak tanımlanmış olan `19` eski bayrak (`UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, `UPGRADE_POMBL`) `v2.3.1.0`'da yukarıdaki 3 epok içinde birleştirilerek `Consensus::UpgradeIndex` yapısından tamamen kaldırılmıştır.

### 2.6. Yetkili Parametre Özeti (`v2.6.0.0` / `PROTOCOL_VERSION = 71013`)

| Parametre | Sembol / Tanımlayıcı | Mainnet Değeri | Testnet / Regtest / Notlar |
| :--- | :--- | :--- | :--- |
| Protokol & Sürüm | `PROTOCOL_VERSION`, `MIN_PEER_PROTO_VERSION` | `71013` / `71012` | `v2.6.0.0` (`SHMN_OFFER = 71011`, `SHMN_JOIN = 71013`); Genesis & zincir kimliği değişmez |
| Epok 0: Temel Ağ & Blok-1 | `BASE_NETWORK` (`"Base"`) | `ALWAYS_ACTIVE = 0` (`>= 1` kurallar) | SegWit/Taproot, `OP_CTV`, KTIP-0013 `v3`, UTXO Hijyeni, Uyarlanabilir PoW, KTDIP3, `rewarddb` |
| Epok 1: Hibrit Geçiş | `UPGRADE_MODELD` (`"ModelD"`) | Yükseklik `200` | Testnet/Regtest `200`; lag-1 `"KTLQ"` Mainnet `202+` (`201+` Test/Reg) |
| Epok 2: Test Yer Tutucu | `UPGRADE_TESTDUMMY` (`"Test_dummy"`) | `NO_ACTIVATION_HEIGHT = -1` | Devre dışı test çerçevesi yer tutucusu |
| Blok Aralığı & Stake Olgunluğu | `nTargetSpacing`, `nStakeMinDepthV2` | `30 sn`, `600 blok` (`#602+` PoS) | Testnet `30 sn`, `30 blok`; Regtest `10 sn`, `2 blok` |
| Maks. Arz & Başlangıç Ödülü | `nMaxMoneyOut`, $R_0$ | `210.000.000 KRISTA`, `17,00 KRISTA` | Blok `0–1` `0 KRISTA` basar (ön-kazı yok); `2.880` blok/gün |
| Çeyreklik Azalım | $d$, $B_{\text{blocks}}$ | `259.200 blokta -%2,15` (~90 gün) | Asimptot $S_{\max} \approx 204.948.837$ KRISTA |
| 3 Katmanlı Teminat Merdiveni | `MN : Coin-Lock : Free Entry` | `4.200 : 250 : 0 KRISTA` | `10 KRISTA` PoW-Lock kaldırıldı (`bad-txns-powlock-deprecated`) |
| ADAM Madenci Komite Kotaları | $N$, `(CoinLock, Free)` | `10` (`5 CL + 5 Free`) | Çift yönlü taşma; MN'ler komite dışı; `ADAM_MODELD_MINERS_COUNT = 10` |
| Madenci Komite Eşikleri | `nAdamThresholdModelD`, $T_{\min}$, Acil | `5`, `3` (`120s+`), `0` (`300s+`, `12165+`) | `EMERGENCY_LIVENESS_TIMEOUT_SECS = 300` (`300s->2`, `360s->1`, `420s+->0`); Test/Reg `1` |
| Quorum Dayanıklılık Kapısı | `nAdamQuorumResilienceHeight` | `16.600` (`1` TN/RT) | Epok ortası LLMQ tamamlaması (`< 5` sağ kalan) + aktif olmayan MN sahibi dışlama |
| Free Entry Uyarlanabilir PoW | `HashX11KVS` (`"SYBILV4"`) | `15–19 bit`, tazelik `20` blok, kira `240` | Testnet `12–16 bit`, Regtest `8–12 bit`; tavan 150 anahtar |
| Koordinatör Seçimi & PoSe | `"ADAM_MN_COORD_V6"`, `nPoseReviveCooldownBlocks` | Tekdüze olgunlaşmış Aktif MN (`100` blok); `120` blok | `45s` MN yedeği (`>= 2` MN); `-5` KTLQ/Coord, `+5` kaçan Coord, `0` non-signer |
| Dinamik LLMQ & BFT Eşiği | $N_Q \in \{5,9,11,15\}$, $T_Q = \lfloor 2N_Q/3 \rfloor + 1$ | `4/5, 7/9, 8/11, 11/15` | `< 5` MN yedeğinde `LLMQ_FALLBACK_COIN_LOCK_CAP = 2`; `25s` guard, `15s` settle |
| Temel Hazine & Birikim Defteri | `KTeRC2Kj...`, `rewarddb` | `%7,0` (`240` blokta bir), eşik `4,20 KRISTA` | `21/85` emisyon oranı, `2.880` blok hareketsizlik, `259.200` toz budama, maks `16`/blok |

### 2.7. Düğüm, Cüzdan, Gizlilik ve P2P Modernizasyonu (`v2.5.0.0`–`v2.6.0.0`)

Konsensüs değişmezlerinin ötesinde KristaTech Core `v2.5.0.0`–`v2.6.0.0` (`develop`, `HEAD = bfe02fba2`; `76` Boost C++ paketi / `509` test vakası, `2` Qt6 test sınıfı / `25` açık `Q_SLOTS` [`29` QTest denetimi] ve `21` LibFuzzer hedefi ile doğrulanmıştır), tam düğüm ve cüzdan yığınını sıfır zincir sıfırlamasıyla sertleştirir:

- **Sıfır-OpenSSL Kriptografi & Sertleştirilmiş Çalışma Zamanı:** OpenSSL bağlantısı tamamen kaldırılmıştır (`NO_OPENSSL_LINKED`); modern CSPRNG, ChaCha20-Poly1305/SHA/HMAC/AES, `secp256k1` ve `supranational/blst` kullanılır. Security Waves 1A–3C kapsamında `IsAllowedRPCOriginHost`, `MAX_REST_MEMPOOL_TXS = 5000` ve `check-security` ELF/PE ikili sertleştirmesi eklenmiştir.
- **Qt6 (`6.10.3`) & SQLite3 (`3.46.1`) Descriptor Cüzdanları:** Yeni cüzdanlar için statik SQLite3 varsayılan arka uçtur (`-legacywallet` BDB uyumluluğunu korur); kayıpsız yerinde `migratewallet` (`0600` `.legacy.bak`, SHA-256 eşliği, `PRAGMA integrity_check`, yeniden başlatma yok) ve `WalletManager` ile eşzamanlı çoklu-cüzdan daemon/RPC desteği (`-walletdir`, `-rpcwallet`, `createwallet`/`loadwallet`/`unloadwallet`/`listwallets`/`listwalletdir`; Qt GUI tek `WalletModel` bağlar) sunulur. BIP-84/86 Taproot harcanabilirliği (`src/script/ismine.cpp` içinde `GetTaprootSpendInfo` sahip olunan dahili anahtar veya harcanabilir Tapscript yaprağıyla eşleştiğinde `ISMINE_SPENDABLE`), BIP-380..390 Output Descriptors, POSIX-only HWI harici imzalayıcı (`-signer`, `enumeratesigners`, `walletprocesspsbt`, `30s` zaman aşımı, `4 MiB` sınırı), BIP-322 imzalama ve `v2.6.0.0` Coin-Lock RPC hijyeni (`WalletTxToJSON` içinde açık `"abandoned"`, `ListTransactions` içinde ücret-odaklı self-send görünürlüğü, `CWallet::SweepExpiredCoinLockRegistrations`, `IsCoinLockStaggerTurn`) aktiftir.
- **BIP-352 Sessiz Ödemeler & Durum Ölçeklenebilirliği:** Tekrar kullanılabilir ödemeler (`ktsp1q...`, `getsilentpaymentaddress`, `decodesilentpaymentaddress`, `sendsilentpayment`, `scansilentpayments`, tam Qt6 arayüzü) zincir üstünde adres tekrarı olmaksızın alıcı gizliliğini korur. Depolama ve IBD ölçeklenebilirliği; Blok Budama (`-prune >= 550` MiB, `pruneblockchain`, BIP-159 `NODE_NETWORK_LIMITED`), BIP-157/158 kompakt blok filtreleri, MuHash3072 / `-coinstatsindex`, UTXO MuHash + DIP3 MN listesi + KTIP-0015 Ödül Defteri + konsensüs yardımcı özetlerini taahhüt eden **Üç-Durumlu AssumeUTXO** (`dumptxoutset`, `verifytxoutset`, `loadtxoutset`, `-assumeutxo=<h>:<blk>:<snap>`) ve `rewarddb` kalıcı `'U'` undo kayıtlarıyla çökme-sonrası otomatik geri sarımı kapsar.
- **P2P Katmanı, Mempool Politikası & KTIP-0013 Pazar Yeri (`Proto 71013`):** Ağ ve aktarım katmanı; BIP-155 ADDRv2 (Tor v3 `ED25519-V3`, I2P, CJDNS; Tor v2 reddedilir), BIP-339 `WTXIDRELAY`, BIP-324 v2 P2P şifrelemesi, **BIP-330 Erlay** küme mutabakatı, `anchors.dat` giden güneş tutulması koruması ve **BIP-125 RBF / TRUC v3 / P2A / 1P1C paket aktarımı** (`bumpfee`, `psbtbumpfee`, 3-ufuklu ücret tahmincisi, `testmempoolaccept`) içerir. KTIP-0013 emanetsiz paylaşımlı masternode'lar (`src/evo/sharedmn.*`, `src/evo/sharedmnoffer.*`, `src/rpc/sharedmn.cpp`) `shmnoffer` (`MSG_SHMN_OFFER = 21`, `>= 71011`), `shmnjoin` (`MSG_SHMN_JOIN = 22`, `>= 71013`) ve `shmnocancel` (`MSG_SHMN_OFFER_CANCEL = 23`, `>= 71013`) iletileri, `KTSMOFFER1:`/`KTSMJOIN1:`/`KRISTA_SHMN_CANCEL_V1` paketleri, atomik `<datadir>/sharedmn_offers.dat` kalıcılığı, eş başı 60s kayan pencere DoS sınırları (`10` ilan / `20` katılım / `10` iptal), `14` `sharedmn` RPC alt komutu ve tam Qt6 `SharedMNOffersWidget` akışlarıyla eksiksiz bir P2P pazar yeri sağlar.

---

## 3. Kooperatif Üç Katmanlı Konsensüs Mimarisi

KristaTech, her $H$ yüksekliğinde blok doğrulamasını üç sıralı ve rol-izole faza ayırır: **Komite ve MN Koordinatör Seçimi (ADAM)**, **Madenci Bulmaca Çözümü ve MN PoBLS Sıralaması** ve **LLMQ BFT Birleştirme, `"KTLQ"` Makbuzu & Doğrulama**.

```text
[Blok H-1 Kesinleşti]
        |
        v
1. ADAM Rol-Ayrıştırılmış Seçim Katmanı:
   - VRF Tohumu: Seed_H = SHA256D(Seed_{H-1} || VRFProof_{H-1})
   - Rol Ayrımı: Aktif KTDIP3 MN'ler (4.200) minerPool'dan çıkarılır
   - Birincil Koordinatör C*: SHA256D(Seed_H || "ADAM_MN_COORD_V6") ile olgunlaşmış Aktif MN'ler üzerinde tekdüze
   - 10 Koltuklu Madenci Komitesi: 5 Coin-Lock (250) + 5 Free Entry (0) (çift yönlü taşma)
        |
        v
2. Çözümleme & PoBLS Katmanı:
   - 10 komite madencisi Seed_H || PubKey_i || Nonce üzerinde 3-perm (17 algo, P(17,3)=4080) çözer
   - t < 45sn: Birincil MN Coord | t >= 45sn: >=2 MN varsa yalnızca Aktif MN'lerde PoBLS XOR yedeği
   - t >= 60sn: Aynı-hat madenci yedek devri (CL->CL, Free->Free) | t >= 120sn: Eşik gevşemesi (5 -> 4 -> 3)
        |
        v
3. LLMQ Kesinleştirme, Lag-1 "KTLQ" & Doğrulama:
   - Aktif LLMQ (5->9->11->15, <5 MN'de max 2 CL yedek) BLSDomain::LLMQ_BLOCK ile blockHash imzalar
   - >= floor(2N_Q/3)+1 -> SER_GETHASH dışındaki izole tanık vQuorumSig; 201+'da H-1 "KTLQ" makbuzu
   - Eşler >= T_eff çözüm, VRF/Coord/Staker imzaları, vQuorumSig, PoSe (-5/+5/0) ve 45/35/20 + rewarddb doğrular
```

### 3.1. ADAM Deterministik Komite ve MN Koordinatör Seçimi

#### VRF Yuvarlanan Tohumlar ve Anahtar Olgunluğu
Blok-öğütme yoluyla entropi manipülasyonunu önlemek amacıyla, $H$ yüksekliğindeki seçim tohumu ardışık blok başlıkları boyunca zincirleme ilerler:

$$\text{Seed}_H = \text{SHA256D}\left(\text{Seed}_{H-1} \mathbin{\Vert} \text{VRFProof}_{H-1}\right)$$

Burada $\text{VRFProof}_{H-1}$, $(H-1)$ bloğunun Koordinatörü tarafından $\text{Seed}_{H-2}$ üzerinde `BLSDomain::ADAM_VRF` etki alanı etiketiyle hesaplanan deterministik BLS12-381 imzasıdır. `blst` üzerindeki BLS12-381 imzaları her `(sk, msg, DST)` üçlüsü için tekil (unique) olduğundan, bir Koordinatör $\text{Seed}_H$ değerini yanlı hale getirmek için alternatif kanıtlar üretemez. Anahtar rotasyonu öğütmesini önlemek üzere KTDIP3, `ProUpRegTx` operatör anahtarı güncellemeleri arasında `consensus.nProUpRegCooldownBlocks = 100` blok bekleme zorunlu kılar; `SelectAdamNodes` ise birincil Koordinatör çekilişini yalnızca `keyAge >= ADAM_VRF_KEY_MATURITY` ($100$ blok) koşulunu sağlayan olgunlaşmış Aktif Masternode'lar (`maturedMns`) kümesi üzerinde yapar ve yalnızca olgunlaşmış MN yoksa tüm Aktif MN'lere düşer.

#### Üç Katmanlı Kota Seçimi ve Tekdüze MN Koordinatörü
$H \ge 200$ (`UPGRADE_MODELD`) yüksekliğinde `SelectAdamNodes` (`src/adam/adam_election.cpp`), `evodb` içindeki Aktif KTDIP3 Masternode'larını (`masternodeKeys`) ve `CCoinsViewCache` / `adamregcache_v5` içindeki aktif kayıt UTXO'larını okur; geçerli $33$-bayt sıkıştırılmış açık anahtarlar ve zincir içi `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` BLS12-381 bağlaması (`CheckRegistrationBlsBinding`) zorunludur.

```text
Algoritma 1: SelectAdamNodes & ElectDualTrackValidators (KTIP-0016, 10 Madenci Koltuğu)
Girdi: Seed_H, Yükseklik H, Aktif MN'ler M, Coin-Lock CL, Free Entry ZC
Çıktı: Sıralı Madenci Komitesi V[0..9], Birincil Koordinatör C*, Yedek Madenci Havuzu

1. Rol Ayrımı: minerPool = (CL U ZC) \ M
   (`nAdamQuorumResilienceHeight = 16600` Mainnet / `1` TN-RT itibarıyla aktif olmayan/PoSe yasaklı MN sahipleri `GetAdamMinerPoolSnapshot` içinde çıkarılır).
   12165 öncesi Mainnet'te |minerPool| < min(nAdamThresholdModelD, 3) ise false döndür.
   H >= nAdamEmergencyLivenessHeight (12165 Mainnet / 1 TN-RT) iken |M| > 0 olduğu sürece |minerPool| < 3 (0 dahil) kabul edilir.
2. Koordinatör Seçimi:
   - Eğer |M| > 0 ise:
     maturedMns = {pk in M : keyAge(pk) >= 100}; drawMns = (maturedMns != empty) ? maturedMns : M.
     hCoord = SHA256D(Seed_H || "ADAM_MN_COORD_V6")
     C* = drawMns[hCoord mod |drawMns|]  (Aktif MN'ler üzerinde kesin tekdüze seçim).
   - Yalnız |M| == 0 soğuk başlangıcında minerPool içinden (olgunlaşmış CL -> CL -> bootstrap -> ZC) seç.
3. ElectDualTrackValidators(Seed_H, minerPool, CL, excludedCoord, 10):
   - minerPool içindeki her pk anahtarını R(pk) = SHA256D(Seed_H || pk) artan sırada diz.
   - Coin-Lock (q_CL = 5 koltuk): CL içindeki en üst sıralı en fazla 5 madenciyi al.
   - Free Entry (q_Free = 5 koltuk): ZC içindeki en üst sıralı en fazla 5 madenciyi al.
   - Çift Yönlü Taşma: |V| < 10 ise boş koltukları önce kalan CL, ardından kalan ZC ile 10'a tamamla.
   - Seçilen komiteyi R(pk) sırasına diz; seçilmeyen kalan CL ve ZC adaylarını yedek havuzuna aktar.
```

Cüzdan otomasyonu (`AutoRegisterMiner`, `src/miner_autoreg.cpp`) bu sade 3-katmanlı yapıyı operasyonel olarak izler: `IsModelDActive` altında cüzdan kendi mevcut `Coin-Lock` koltuğunu yenilerken ya da ağdaki aktif ve bekleyen `Coin-Lock` sayısı `ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5` kotasının altındayken `>= 100` onaylı `250 KRISTA` bakiye mevcutsa otomatik `Coin-Lock` kaydı oluşturur (veya mevcut bir `Free Entry` kaydını `250 KRISTA` `Coin-Lock`'a yükseltir); aksi durumda doğrudan `0 KRISTA` `Free Entry` (`HashX11KVS`) hattını kullanır.

---

### 3.2. PoBLS XOR-Metrik Önerici Sıralaması ve LLMQ BFT Sertifikasyonu

#### Ultrametrik Bilet Uzayı ve MN Yedek Koordinatörlüğü
Kısmi çözümler (`vAdamSolutions[i]`) içinde her madenci `BLSDomain::ADAM_SOL` altında bulmaca özeti üzerine üretilmiş deterministik BLS imzası $\sigma_i$ gömer (`ComputePoBLSTicket` işlevi çözüm doğrulamasında $T^{\text{sol}}_i = \text{SHA256D}(pk_{\text{bls},i} \mathbin{\Vert} \sigma_i \mathbin{\Vert} H)$ biletini üretir). Öte yandan `RankValidatorsByPoBLSDistance`, yedek önerici sırasının yerel düğüm çözüm önbelleklerine göre ayrışmasını tamamen ortadan kaldırmak için kanonik sırayı deterministik biçimde yalnızca blok yüksekliği, yuvarlanan tohum ve aday anahtar üzerinden hesaplar:

$$T_i = \text{SHA256D}(\text{Seed}_H \mathbin{\Vert} pk_i \mathbin{\Vert} H), \qquad T_{\text{target}} = \text{SHA256D}(\text{Seed}_H \mathbin{\Vert} H), \qquad D_i = T_i \oplus T_{\text{target}}$$

KTIP-0016 altında `GetAdamFallbackCoordinatorCandidates`, ağda en az `2` Aktif Masternode mevcutsa yedek koordinatör aday havuzunu **yalnızca birincil Koordinatör dışındaki Aktif Masternode'larla** sınırlar (`< 2` MN varken soğuk başlangıçta madencilere düşer) ve `RankValidatorsByPoBLSDistance` olgunlaşmış anahtarlara (`keyAge >= ADAM_VRF_KEY_MATURITY`) öncelik vererek $D_i$ değerine göre kesin artan sırada dizilir.

**Teorem 1 (PoBLS Uzaklığının Ultrametrikliği ve Eşit Olasılıklılığı).** *$\text{SHA256D}$ için Rastgele Kâhin varsayımı ve deterministik anahtar sabitlemesi altında, $d(x,y) = x \oplus y$ metriğiyle $(\{0,1\}^{256}, d)$ bir ultrametrik uzay oluşturur ve aynı olgunluk sınıfındaki her aday $i \in \{1, \dots, K\}$ bağımsız olarak $\min_j D_j$ değerine $1/K$ olasılıkla ulaşır.*

*İspat Taslağı.* Özdeşlik ($x \oplus y = 0 \iff x=y$) ve simetri ($x \oplus y = y \oplus x$) doğrudan $\mathbb{F}_2^{256}$ üzerinde bitsel XOR işleminden gelir. Herhangi bir $x, y, z \in \{0,1\}^{256}$ ve $k \in \{0, \dots, 255\}$ bit konumu için $(x_k \oplus z_k) = (x_k \oplus y_k) \oplus (y_k \oplus z_k)$ olduğundan, $x \oplus z$'nin en anlamlı farklı bit indeksi $\max(\text{msb}(x \oplus y), \text{msb}(y \oplus z))$ değerini aşamaz; bu da güçlü ultrametrik eşitsizlik olan $d(x,z) \le \max(d(x,y), d(y,z))$ koşulunu kanıtlar. $\text{Seed}_H$ $(H-1)$ bloğu kabul edilmeden önce sabitlenemediğinden ve $T_i = \text{SHA256D}(\text{Seed}_H \mathbin{\Vert} pk_i \mathbin{\Vert} H)$ ile $T_{\text{target}}$ sabit $H$ ve benzersiz $pk_i$ girdileri üzerinden bağımsız sözde-rastgele çekilişler ürettiğinden, sabit $T_{\text{target}}$ ile XOR işlemi $\{0,1\}^{256}$ üzerinde bir biyeksiyon oluşturarak düzgün dağılımı ve $\Pr[D_i = \min_j D_j] = 1/K$ simetrisini korur. $\blacksquare$

#### Dinamik BFT LLMQ'lar, Tanık İzolasyonu ve Lag-1 `"KTLQ"` Makbuzları
Aktif quorum boyutu `GetTargetQuorumSize(nHeight, nActiveOnChainMNs)` ile dinamik olarak ölçeklenir:
$$N_Q = \begin{cases} 5 & n_{\text{MN}} < 25 \\ 9 & 25 \le n_{\text{MN}} < 50 \\ 11 & 50 \le n_{\text{MN}} < 100 \\ 15 & n_{\text{MN}} \ge 100 \end{cases}$$

Mainnet ve Testnet'te $H \ge 200$ (`>= 800` Regtest) itibarıyla quorum rotasyonu etkinleşir (`GetActiveQuorum` / `BuildDeterministicQuorum(nHeight)`). Etkileşimli Feldman/Pedersen VSS/DKG turları yerine, `seedHeight = ((nHeight / quorumEpochInterval) * quorumEpochInterval) - 1` (`quorumEpochInterval = 100` Mainnet, `10` Testnet/Regtest) epok tohumuna karşı `pindexPrev` noktasındaki aktif Masternode'lar `seedHeight - 1` `evodb` anlık görüntüsüyle kesiştirilir, $\text{SHA256D}(\text{Seed} \mathbin{\Vert} \text{collateralOutpoint} \mathbin{\Vert} \text{proTxHash})$ ile deterministik olarak sıralanır ve 99 baytlık $O(1)$ kompakt birleşik BLS12-381 imzasıyla (`FORMAT_COMPACT_AGG_BLS = 0x02`, P2PK yedeğinde `FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03`) mühürlenir. `nHeight >= nAdamQuorumResilienceHeight` (`16600` Mainnet; `1` TN-RT) noktasında `ElectQuorumMembers` (`src/llmq.cpp`) epok ortası devir tamamlamasını etkinleştirir: anlık görüntüden sağ kalan MN sayısı `5`'in altına düşerse güncel geçerli MN'lerden deterministik tamamlama yapılır. Eğer doğrulanan aktif Masternode sayısı $n_{\text{MN}} < 5$ ise `ElectQuorumMembers`, mevcut `0..4` aktif Masternode'u garanti altına alır ve kalan koltukları `GetAdamMinerPool(nHeight - 1)` madenci adaylarıyla doldururken **`Coin-Lock` yedek koltuklarını en fazla `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` ile sınırlar** (ardından `Free Entry` ve kalan taşma adaylarıyla `N_Q = 5` tamamlanır).

Her quorum imza doğrulaması (`llmq::GetQuorumThreshold(N_Q)`), katı BFT $\lfloor 2N_Q/3 \rfloor + 1$ üst çoğunluğunu (`4/5`, `7/9`, `8/11`, `11/15`) zorunlu kılar ve şu eşleştirme denklemini doğrular:

$$e\left(g_1, \sum_{j \in S} \sigma_j\right) = e\left(\sum_{j \in S} pk_{\text{op},j}, H_{\mathbb{G}_2}(\text{blockHash}; \text{DST}_{\text{LLMQ\_BLOCK}})\right)$$

`blst` boş veya geçersiz anahtar/imza girdilerini hata durumunda reddeder (fail-closed). **Yapısal Tanık İzolasyonu:** `src/primitives/block.h` içinde `SER_GETHASH` serileştirmesi hem `vQuorumSig` hem de `vAdamCoordinatorSig` alanlarını `CBlockHeader::GetHash()` hesabından kesin biçimde dışlar (`vQuorumSig` bloğun PoW/ADAM başlık özetini değiştirmeyen harici bir tanık olarak taşınır). Buna ek olarak, **`UPGRADE_MODELD + 1` (`201+`) itibarıyla** `IsModelDActive(nHeight - 1)` üzerinden tetiklenen **1-blok gecikmeli `"KTLQ"` makbuzu** (`OP_RETURN <"KTLQ" || serialized CQuorumSignature>`, `0 KRISTA`, `IsLlmqReceiptRequired`; en az `5` aktif MN ve Mainnet'te `H - 1 > nAdamQuorumEnforcementHeight` ile), `H - 1` bloğunu fiilen imzalayan quorum alt kümesini `H` bloğunun coinbase/coinstake işlemine kriptografik olarak bağlayarak `%35` İmzacı Odaklı LLMQ ödülünün dağıtımını ve zincir-üstü `-5` PoSe iyileşmesini deterministik kılar. Eşler ayrıca `QUORUM_EQUIVOCATION_GUARD_SECS = 25` ve `QUORUM_MIN_SLOT_SETTLE_SECS = 15` (`ComputeQuorumProposalSlot`) ile aynı koordinatör slotunda çelişen blok özetlerinin imzalanmasını yasaklar.

---

### 3.3. Durumsuz Çok-Algoritmalı Blok Özetleme Zinciri

Her V12 blok başlığı dört ADAM uzantısı taşır: `vAdamMiners` (`std::vector<CPubKey>`), `vAdamSolutions` (`std::vector<std::vector<unsigned char>>`), `vAdamVRFProof` ve `vAdamCoordinatorSig`. `CBlockHeader::GetHash()` hesabını harici zincir durumundan bağımsız kılmak ve `vAdamCoordinatorSig` ile `vQuorumSig` verilerini (`SER_GETHASH` aracılığıyla) dışlamak için başlıklar, $M = |\text{vAdamMiners}|$ (Model D altında $M = 10$ madenci koltuğu) uzunluğunda deterministik bir sıralı özetleme zinciri çalıştırır:

**Sürüm 12 (`UPGRADE_MODELD`, Yükseklik 200+)** altında her $i \in \{0, \dots, M-1\}$ koltuğu için:
1. `roundHash_i = SHA256D(hashPrevBlock || i)` değerini ve tek eş-asal çarpanı $m_i = \max(3, \text{roundHash}_i[0] \mid 1)$ türet.
2. Asimetrik CPU avantajını engellemek amacıyla `X11KVS` (`11`) dışarıda bırakılarak `kUniformAlgos` içindeki $17$ tek geçişli algoritmadan (`blake`, `bmw`, `groestl`, `jh`, `keccak`, `skein`, `luffa`, `cubehash`, `shavite`, `simd`, `echo`, `DoubleSHA256`, `hamsi`, `fugue`, `shabal`, `whirlpool`, `haval`) `GetAdam3PermutationAlgos(hashPrevBlock, vAdamMiners[i])` ile bir 3-permütasyon $(\text{algo}_1, \text{algo}_2, \text{algo}_3)$ seç ($P(17,3) = 4.080$ ayrı zincir).
3. $X_0 = \text{SerializedHeader}$ (`SER_GETHASH`), $X_{i>0} = H_{i-1}$ ve $k_i = i + 1$ olmak üzere iç içe turları hesapla:

$$H_i^{(3)} = \text{Hash}_{\text{algo}_3}(X_i), \quad H_i^{(2)} = \text{Hash}_{\text{algo}_2}\big((H_i^{(3)} \cdot k_i) \bmod 2^{256}\big), \quad H_i = \big(\text{Hash}_{\text{algo}_1}((H_i^{(2)} \cdot k_i) \bmod 2^{256}) \cdot m_i\big) \bmod 2^{256}$$

Son tur çıktısı $H_{M-1}$ kanonik blok özetidir.

**Teorem 2 ($\mathbb{Z}_{2^{256}}$ Üzerinde Biyektivite ve Sıfır Entropi Kaybı).** *En düşük biti $1$ olan her tek çarpan $m_i \ge 3$ için $\phi_i(x) = (x \cdot m_i) \bmod 2^{256}$ dönüşümü $\mathbb{Z}_{2^{256}}$ üzerinde bir biyeksiyondur (birebir ve örten) ve sıfır entropi kaybı üretir.*

*İspat.* $m_i = \text{roundHash}_i[0] \mid 1$ en düşük anlamlı biti $1$ yaptığından $m_i$ kesinlikle tektir ($\gcd(m_i, 2) = 1$). $2^{256}$ modülünün tek asal çarpanı $2$ olduğu için $\gcd(m_i, 2^{256}) = 1$ sağlanır; Euler teoremi gereği $m_i \in \mathbb{Z}_{2^{256}}^{\times}$ tekil bir modüler çarpımsal terse ($m_i^{-1} \bmod 2^{256}$) sahiptir. Dolayısıyla $\phi_i$ tersinirdir, birebirdir, min-entropiyi $H_\infty(\phi_i(U)) = H_\infty(U)$ düzeyinde eksiksiz korur ve $i = 0 \dots M-1$ tur sırasını değiştirilemez biçimde bağlar. $\blacksquare$

---

### 3.4. Hibrit Stake Çekirdeği (MPA), En İyi Çekirdek Müzayedesi ve Çift İmzalı PoS Blokları

Blok `200` (`UPGRADE_MODELD`) itibarıyla KRISTA, **MPA** (`src/kernel.cpp` içinde `CalculateMPAWeight`) ile **PoS** mekanizmasını etkinleştirir (Mainnet `nStakeMinDepthV2 = 600` onay ile canlı PoS `#602+` bloklarında başlar; Testnet `30`, Regtest `2`). Tarihsel gönüllü Proof-of-Burn (`6.0x`) ve Proof-of-Masternode (`1.25x`) çarpanları kalıcı olarak devre dışı bırakılmış; çekirdek ağırlıklandırması dallanma-izole $256$-bit `v2StakeModifier` (`SetNewStakeModifier(prevoutId)`) ile beslenen iki doğrulanabilir stake taahhüdüne indirilmiştir:

1. **Hisse Kanıtı (PoS Temel Düzey):** $W_{\text{PoS}} = \text{Amount}$ (`1.0x`); Mainnet'te `nStakeMinDepthV2 = 600` (Testnet'te `30`, Regtest'te `2`) onay gerektirir.
2. **Canlı Kendi Kendini Yenileyen Kilit Kanıtı (`PoL`):** Kalan/göreli kilit süresi $L \ge 0$ blok olan mutlak (`OP_CHECKLOCKTIMEVERIFY`) veya göreli (`OP_CHECKSEQUENCEVERIFY`) blok-yüksekliği zaman kilitli çıktılar için (`0 < lockTime < 500.000.000`):

$$W_{\text{PoL}} = \text{Amount} \times \left(1 + \gamma \cdot \min\left(\frac{L}{L_{\max}}, 1.0\right)\right), \qquad \gamma = 2.0, \; L_{\max} = 50.000 \text{ blok}$$

`3.0x` seviyesine kadar çekirdek ağırlık çarpanı sağlar. `IsValidPoLSelfRenewal` altında kanonik `TX_CLTV_TIMELOCK` çıktıları; coinstake işleminin tam `1` girdi harcaması (`vin.size() == 1`), `vout[1].scriptPubKey == prevout.scriptPubKey` koşulunu koruması (aynı kilit yüksekliği ve sahip anahtar özeti; stake-bölme sıfır) ve `vout[1].nValue >= prevout.nValue` sağlaması (anapara + yeni stake ödülünün %100'ü kilit bitene kadar yeniden kilitli kalır — blok içinde başka adreslere `rewarddb` otomatik ödemeleri eşlik etse dahi kural korunur) koşuluyla kilit açılmadan canlı stake yapabilir. Süresi dolmamış CLTV çıktıları normal işlemlerde kesinlikle harcanamaz.

Çekirdek doğrulaması $\text{KernelHash} < \text{Target} \times \lfloor W_{\text{Total}} / 100 \rfloor$ koşulunu sınar. `v2.6.0.0` sürümünde **`CWallet::CreateCoinStake`** tüm uygun UTXO'ları `STAKE_SCAN_BATCH_SIZE = 256` gruplarıyla tarayıp `IsBetterPoSKernelScore` (`src/kernel.cpp`) ile top `MAX_BEST_STAKE_CANDIDATES = 4` adayı seçer; **`ThreadPoSCoordAuction`** (`src/adam/adam_pos_coord.cpp`) ise yerel ve uzak `POSCOORDREQ` (`32/15 sn` eş ve `64/15 sn` `/16` alt ağ hız sınırları) adaylarını `-poscoordauctionms` (`800 ms` varsayılan, azami `2.000 ms`, `MAX_CANDIDATES = 64`) müzayedede `ADAM_SLOT_PRIORITY_WINDOW_MS = 2.500 ms` penceresi içinde yarıştırır. Ayrıca **her PoS bloğu koşulsuz olarak iki bağımsız kriptografik imza gerektirir**:
- **`vAdamCoordinatorSig`:** Kooperatif komite konsensüsünü onaylayan Aktif MN Koordinatör BLS12-381 imzası;
- **`vchBlockSig`:** Stake edilen UTXO'nun sahibi tarafından bloktaki coinstake ve işlemleri kilitleyen `secp256k1` imzası.
Tek imzalı PoS blokları istisnasız her koşulda reddedilir.

---

### 3.5. Quorum Dayanıklılığı, Yer Tutucular, Yedek Devri ve Canlılık Protokolü

Güvenlikten ödün vermeden tek-düğüm tıkanma riskini ortadan kaldırmak için blok üretimi `pindexPrev->GetBlockTime()` anından geçen süreye göre dört aşamalı deterministik bir zaman çizelgesi izler (`src/consensus/adam_state_machine.h`):

| Geçen Süre ($t$) | Aktif Yetki ve Dayanıklılık Eylemi | Sansür-Karşıtı & Güvenlik Değişmezleri |
| :--- | :--- | :--- |
| $0 \le t < 45\text{sn}$ | **Birincil MN Koordinatör Münhasırlığı** (`C*`) `10` madenci koltuğundan kısmi çözümleri toplar. | Düğümler `3.000 ms` ADAM / `1.000 ms` LLMQ müsamaha penceresi uygular; sessiz koltuklara `std::vector<unsigned char>()` yer tutucusu konur. |
| $t \ge 45\text{sn}$ | **PoBLS MN Yedek Önerici Rotasyonu** (`FALLBACK_COORDINATOR_TIMEOUT_SECS`), her `30sn`'de `GetAdamFallbackCoordinatorCandidates` (`>= 2` MN varsa yalnız Aktif MN'ler) içinde en küçük $D_i = T_i \oplus T_{\text{target}}$ sırasındaki adaylara geçer. | İkincil MN önericileri aynı kooperatif kurallarına tabidir; kaçırılmış birincil MN Koordinatörüne zincir üstünde `+5` PoSe uygulanır, devralan imzalayıcı Koordinatör `-5` PoSe kazanır. |
| $t \ge 60\text{sn}$ | **Aynı-Hat Madenci Yedek Devri** (`COMMITTEE_FALLBACK_TIMEOUT_SECS`, `30sn` slotlar): sessiz birincil madenci koltuğu $i$ kesinlikle aynı hat içinde devredilir (`CL->CL`, `Free->Free`). | LLMQ'lar hem yerelde önbellekte bulunan birincil madenci çözümünü (`>= 5sn` `mapAdamSolutionFirstSeen` veya $t \ge 60\text{sn}$) ikame/ihmal eden hem de (`t < 90sn` iken) `>= 5sn` önce görülen `H-1` `"KTLQ"` imzacısını dışlayan `qblockprop` tekliflerini veto eder. |
| $120\text{sn} \le t < 300\text{sn}$ | **Sınırlı Eşik Gevşetmesi** (`THRESHOLD_RELAXATION_TIMEOUT_SECS`): gereken madenci çözüm eşiği her `60sn`'de `1` azalır (`5 -> 4 -> 3`). | Acil durum öncesi alt sınır `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3` (Testnet taban `3`), LLMQ BFT `vQuorumSig` ve MN Koordinatör `vAdamCoordinatorSig` zorunlulukları ise asla gevşetilmez. |
| $t \ge 300\text{sn}$ *(Aşama 4, `12165+` MN / `1+` TN-RT)* | **Acil Durum Canlılık Gevşetmesi** (`EMERGENCY_LIVENESS_TIMEOUT_SECS = 300`, `nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` TN-RT): `GetAdamEffectiveThreshold` eşiği `3`'ün altına `0`'a kadar indirir (`300s -> 2`, `360s -> 1`, `420s+ -> 0`); `SelectAdamNodes` aktif bir MN Koordinatörü varken `< 3` (`0` dahil) MN-dışı madenciye izin verir. | Tam MN-dışı madenci kesintisinde zincirin kalıcı durmasını engeller; zorunlu LLMQ BFT `vQuorumSig` ve MN Koordinatör `vAdamCoordinatorSig` asla gevşetilmez. |

`CheckBlock` (`src/validation_adam.cpp`) içinde eşler `t` süresi için `ValidateAdamCommitteeForTime(..., pView)` ile `10` koltuklu komiteyi doğrular, `vAdamSolutions.size() == vAdamMiners.size()` eşitliğini sınar, boş vektörleri **çözülmemiş yer tutucu** sayarak atlar (`0` çözüm, `%0` ödeme), boş olmayan her çözümün 3-permütasyon bulmaca zorluğunu ve `33`-bayt sıkıştırılmış açık anahtar imzasını doğrular ve `validSolutions >= GetAdamEffectiveThreshold(H, t)` şartını zorunlu kılar.

---

## 4. Biçimsel Güvenlik ve Canlılık Analizi

Birleşik `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) protokolünü yöneten altı temel güvenlik ve canlılık teoremini kanıtlıyoruz.

**Teorem 3 (Üç Katmanlı Rol Ayrımı, Sınırlı-Sybil Madencilik ve BFT Kesinlik Güvenliği).** *Bir düşman $\mathcal{A}$'nın `10` koltuklu ADAM madenci komitesindeki tüm `5` Coin-Lock koltuğunu ve tüm `5` Free Entry koltuğunu (ancak aktif LLMQ Masternode'larının en fazla $f_{\text{MN}} \le \lfloor (N_Q - 1)/3 \rfloor$ azınlık kesimini) kontrol ettiğini varsayalım. (a) Ağda $\ge 5$ dürüst Coin-Lock madencisi varken `Free Entry` (`0 KRISTA`) Sybil anahtarları en fazla `5` koltuk alabilir ve `T = 5` eşiğini tek başına karşılayan `5` Coin-Lock koltuğunu yerinden edemez; (b) $\mathcal{A}$ tüm `10` ADAM madenci koltuğunu ele geçirse dahi, $\ge \lfloor 2N_Q/3 \rfloor + 1$ BFT LLMQ Masternode imzası (`vQuorumSig`) ve Aktif MN Koordinatör imzası (`vAdamCoordinatorSig`) olmaksızın geçerli bir blok kesinleştiremez.*

*İspat Taslağı.* `src/consensus/params.h` ve `src/adam.h` içindeki derleme-zamanı değişmezlerinden (`static_assert`):
$$\text{ADAM\_MODELD\_COIN\_LOCK\_TRACK\_QUOTA} = 5 = n_{\text{AdamThresholdModelD}}, \qquad \text{ADAM\_MODELD\_COIN\_LOCK\_TRACK\_QUOTA} + \text{ADAM\_MODELD\_FREE\_TRACK\_QUOTA} = 5 + 5 = 10$$
(a) $\mathcal{A}$ kaç adet `Free Entry` (`0 KRISTA`) anahtarı üretirse üretsin — kaldı ki toplam havuz `MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150` ile sınırlıdır ve aktif sayı arttıkça `HashX11KVS` zorluğu `15`'ten `19` bite yükselir (`GetAdaptivePoWExtraBits`, `15 / 35 / 70 / 110` eşikleri) — `ElectDualTrackValidators`, $\ge 5$ dürüst `Coin-Lock` (`250 KRISTA`) madencisi varken `Free Entry` temsilini en fazla `5` koltukla sınırlar ve `5` Coin-Lock koltuğu tek başına $5 \ge T = 5$ eşiğini güvenceye alır. (b) Daha temelde, `SelectAdamNodes` akışı `masternodeKeys` kümesini `minerPool`'dan tamamen çıkardığından (`minerPool = (CL U ZC) \ M`), madencilik komitesi ele geçirilmesi `4.200 KRISTA` Masternode kesinlik kümesine hiçbir yetki sızdırmaz. `CheckAdamBlockLlmqRules` her blokta $N_Q \in \{5,9,11,15\}$ üzerinde $\lfloor 2N_Q/3 \rfloor + 1$ BFT LLMQ imzası (`vQuorumSig`) ve `ADAM_MN_COORD_V6` / MN yedek koordinatör imzası (`vAdamCoordinatorSig`) zorunlu kılar (`nVerifiedOnChainMNs < 5` önyüklemesinde dahi `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` ile Coin-Lock ağırlığı sınırlanır). $\mathcal{A}$'nın elindeki $f_{\text{MN}} \le \lfloor (N_Q-1)/3 \rfloor$ Masternode sayısı eşik altı kaldığından BFT kesinliği ve koordinasyon güvenliği korunur. $\blacksquare$

**Teorem 4 (Rogue-Key ve Etki Alanları Arası Tekrar Oynatma Direnci).** *BLS12-381 altında co-CDH varsayımı ve SHA-256 çarpışma direnci geçerliyken, $\mathcal{A}$ rogue-key sadeleştirmesiyle sahte toplu LLMQ imzası üretemez ve bir protokol alt-bağlamında (`ADAM_VRF`, `ADAM_COORD`, `ADAM_SOL`, `POS_BLOCK`, `POS_COORD_REQ`, `PROTX_UPSERV`, `PROTX_UPREV`, `LLMQ_BLOCK`, `LLMQ_TREASURY`) üretilmiş bir BLS imzasını başka bir bağlamda tekrar oynatamaz.*

*İspat Taslağı.* Doğrusal açık anahtar birleştirmeye ($\sum pk_j$) karşı rogue-key saldırıları $\text{dlog}(pk_{\text{adv}})$ bilinmeden $pk_{\text{adv}} = g_1^{sk^*} \cdot (\prod pk_{\text{honest}})^{-1}$ seçilmesini gerektirir [8]. KRISTA, her BLS anahtar kaydında açık bir Sahiplik Kanıtı (PoP) zorunlu kılar: `ProRegTx`/`ProUpRegTx` v2/v3 tekil `BLS_POP_BLS12381G2_XMD:SHA-256_SSWU_RO_POP_KRISTA_DIP3_POP_V1_` DST'si altında `blsPoP` doğrular; madenci kayıtları ise `adamregcache_v5` ve `evodb` tekillik kontrolüyle birlikte `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` bağlamasını zorlar (`CheckRegistrationBlsBinding`). Ayrıca `GetBLSDomainTag` (`src/crypto/bls.cpp`), her doğrulama bağlamını dokuz karşılıklı ayrık DST dizgesinden (`..._KRISTA_<DOMAIN>_V1_`) birine bağlayarak $H_{\mathbb{G}_2}(m; \text{DST}_a) \ne H_{\mathbb{G}_2}(m; \text{DST}_b)$ ayrımını garanti eder. $\blacksquare$

**Teorem 5 (Tohum Öğütülemezliği ve Tanık Şekillendirilemezliği).** *Bir Koordinatör, sabit $\text{Seed}_{H-2}$ üzerinde imzaları değiştirerek $\text{Seed}_H$'yi yanlı hale getiremez, anlık anahtar rotasyonuyla seçimi önden yakalayamaz (front-run) ve `vQuorumSig` içindeki LLMQ imzacı alt kümelerini değiştirerek eşleri tutarsız blok özetlerine bölemez.*

*İspat Taslağı.* (1) BLS12-381 imzaları sabit $(pk_{\text{bls}}, \text{msg}, \text{DST})$ için deterministik ve tekildir; dolayısıyla $\text{VRFProof}_{H-1}$'i öğütmeye imkân tanıyan nonce serbestlik derecesi yoktur (KTDIP3 operatörleri için boş `ecdsaSig`; madenci anahtarları için tekil sabitlenmiş `blsPubKey`). (2) `ProUpRegTx` `nProUpRegCooldownBlocks = 100` bekleme süresini zorunlu kılar ve `SelectAdamNodes`, yeni/değiştirilen Aktif MN anahtarlarının birincil `ADAM_MN_COORD_V6` kümesine öncelikli girmesinden önce `ADAM_VRF_KEY_MATURITY = 100` blok gerektirir. (3) `src/primitives/block.h` içindeki `SER_GETHASH` serileştirme kuralı `CBlockHeader::GetHash()` hesabından hem `vQuorumSig` hem de `vAdamCoordinatorSig` alanlarını tamamen dışlar; böylece özet sonrası imza alt kümeleri blok kimliği ve sonraki $\text{Seed}$ evrimi açısından değişmez kalır. $\blacksquare$

**Teorem 6 (KTIP-0016 `45 / 35 / 20` ve PoSe Puanlaması Altında Sansürün Kârsızlığı).** *Herhangi bir Model D ($H \ge 200$) bloğunda, zamanında sunulan geçerli bir madenci çözümü $s_i$'nin veya önceki bloğa ait geçerli bir `"KTLQ"` LLMQ imzasının dışlanması Koordinatör, Pasif MN Kazananı, diğer madenciler ve diğer LLMQ imzacıları için kesinlikle pozitif olmayan marjinal kazanç $\Delta \Pi_{\text{coord}} \le 0$ üretir ve PoSe skorunu kötüleştirir.*

*İspat Taslağı.* KTIP-0016 Model D (`45 / 35 / 20`) net havuzu (`%93`) şu sabit kurallarla böler:
- Blok Üreticisi / Koordinatörü payı, çözülen madenci sayısı $|\{i : s_i \ne \emptyset\}| \ge T_{\text{eff}}$ ve `"KTLQ"` imzacı sayısı $|S| \ge T_Q$ değerlerinden bağımsız olarak tam `%20` (PoW'da `%20`; PoS'ta `%17` Staker + `%3` MN Koordinatörü);
- Pasif MN Kazananı tam `%10`;
- ADAM Madenci Komitesi (`%35` taban + `M < 25` LLMQ artığı), çözülen koltuk başına **tam `%35 / 10 = %3,50`** (`0,55335000 KRISTA`, Dönem 0, $M \ge 25$);
- İmzacı Odaklı LLMQ havuzu (en fazla `%35`, $M < 25$ iken `%35 * max(1, M) / 25`), `IsLlmqReceiptRequired` aktifken doğrulanmış `"KTLQ"` imzacısı başına **kararlı durumda tam `%35 / N_Q`** (satoshi tamsayı bölümüyle; Dönem 0'da $N_Q=5$ için `1,10670000 KRISTA`, $N_Q=15$ için `0,36890000 KRISTA`).
Dışlanan hiçbir madenci koltuğu (`%3,50`) veya dışlanan hiçbir `"KTLQ"` imzacı payı (`%35 / N_Q`) diğer katılımcılara ya da Üreticiye yeniden dağıtılmaz; bunun yerine tüm sahipsiz paylar `nUnclaimedPartSplit` içinde toplanarak **%50 oranında anında `OP_RETURN <"KTBRN">` sıfır-UTXO yakımına** ve **%50 oranında Birikimli Hazineye (`rewarddb`)** aktarılır. Eşzamanlı olarak `qblockprop` işleyicisi (`src/net_processing.cpp`): (i) yerelde $\ge 5\text{sn}$ önce görülmüş (`mapAdamSolutionFirstSeen`) veya $t \ge 60\text{sn}$ yedek devrinde mevcut geçerli bir birincil madenci çözümünü dışlayan/ikame eden teklifleri ve (ii) $t < 90\text{sn}$ iken $\ge 5\text{sn}$ önce görülmüş (`mapQuorumSigFirstSeen`) geçerli bir `H-1` `"KTLQ"` imzacısını dışlayan teklifleri otomatik veto eder; bu da sansürleyen Koordinatörün bloğunun LLMQ imzası alamayıp `%20` (veya `%3`) payını kaybetmesine ve $t \ge 45\text{sn}$ yedek devri tetiklendiğinde zincir üstünde **`+5` PoSe cezası** (`missedPrimaryCoordKey`) almasına yol açar (buna karşılık dürüst `"KTLQ"` imzacıları ile imzalayan Koordinatör **`-5` PoSe iyileşmesi**, LLMQ imzalamayanlar ise **`0` ceza** alır). Dolayısıyla $\Delta \Pi_{\text{coord}} \le 0$ koşulsuz olarak geçerlidir. $\blacksquare$

**Teorem 7 (Nothing-at-Stake ve Ön-Hesaplama Direnci).** *Rakip bir azınlık çatalında (fork) alternatif blok üretmek en az $T_{\text{eff}}$ (`5 -> 3`) adet çok-algoritmalı PoW çözümü ve Mainnet'te $15\text{–}19$ bit uyarlanabilir `HashX11KVS` kayıt maliyeti gerektirir; $\text{Seed}_H$ öncesinde kazanan PoBLS bileti ön-hesaplama olasılığı ise $\le \text{negl}(\lambda)$ ile sınırlıdır.*

*İspat Taslağı.* PoS blokları (`#602+` Mainnet) dâhil `CheckBlock`, Aktif MN `vAdamCoordinatorSig`, BFT LLMQ `vQuorumSig` ve $\text{Seed}_H \mathbin{\Vert} pk_i \mathbin{\Vert} \text{Nonce}_i$'ye bağlı 3-permütasyon zincirlerinde ($17$ algoritma) $\ge T_{\text{eff}}$ geçerli bulmaca çözümü zorunlu kılar; bu da çatallar arası maliyetsiz PoS çift-imzalamasını engeller. `BASE_NETWORK` altında `"SYBILV4"` (`KRZC`) Free Entry kayıtları `Hash(challenge || blsPubKey)` bağlaması ve `20`-blok güncellik penceresi (`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3`) zorlar (eski `10 KRISTA` Funded PoW-Lock katmanı kaldırılmıştır), PoBLS biletleri $T_i$ ise yalnızca $(H-1)$ bloğu kabul edildikten sonra kesinleşen $\text{Seed}_H$ değerine bağlıdır. $\blacksquare$

**Teorem 8 (Çökme ve İhmal Hataları Altında Koşullu Canlılık).** *$\text{GST}$ sonrasında ileti gecikmesi $\Delta < 15\text{sn}$ ve en az $\lceil 2N_Q/3 \rceil$ aktif LLMQ Masternode'u çevrimiçi ve dürüst iken; KRISTA `12165` öncesi Mainnet'te en fazla $7$ birincil madenci koltuğunun çökme/ihmal hatası altında ve `nAdamEmergencyLivenessHeight` (`12165` Mainnet / `1` TN-RT) sonrasında tüm $10$ MN-dışı madenci koltuğu sessiz kalsa dahi sınırlı $t_{\max}$ süresi içinde sertifikalı bir blok üretir.*

*İspat Taslağı.* Birincil MN Koordinatör $C^*$ $t = 45\text{sn}$'ye kadar blok üretemezse, PoBLS yedek rotasyonu her `30sn`'de bir `GetAdamFallbackCoordinatorCandidates` içindeki çevrimiçi ve olgunlaşmış Aktif MN bilet sahiplerine geçerek dürüst bir ikincil önericiye ulaşır. `10` birincil madenci koltuğundan en fazla $7$'si sessiz kalırsa, $t = 60\text{sn}$ noktasında aynı-hat yedek ikamesi (`CL->CL`, `Free->Free`) sessiz koltukları canlı yedeklerle doldurur; tüm yedek madenciler tükense bile $t = 120\text{sn}$ itibarıyla eşik gevşetmesi `5 -> 4 -> 3` izleyerek $T_{\min} = 3$ ($3 \le 10 - 7$) seviyesine iner. $H \ge \text{nAdamEmergencyLivenessHeight}$ (`12165` Mainnet / `1` TN-RT) durumunda Aşama 4 Acil Durum Canlılığı $t = \text{EMERGENCY\_LIVENESS\_TIMEOUT\_SECS} = 300\text{sn}$ anında devreye girerek `GetAdamEffectiveThreshold` değerini `300s -> 2`, `360s -> 1`, `420s+ -> 0` olarak indirir ve `SelectAdamNodes` aktif bir MN Koordinatörü varken `< 3` (`0` dahil) MN-dışı madenciye izin verir. Eşzamanlı olarak $H \ge \text{nAdamQuorumResilienceHeight}$ (`16600` Mainnet / `1` TN-RT) noktasında `ElectQuorumMembers` anlık görüntüde `5`'in altına düşen sağ kalan MN'leri güncel geçerli MN'lerle tamamlar. Son olarak en az $\lceil 2N_Q/3 \rceil$ dürüst LLMQ Masternode'u $\Delta < \text{QUORUM\_MIN\_SLOT\_SETTLE\_SECS} = 15\text{sn}$ içinde tekil yerleşik geçerli teklifi görür ve `25sn` equivocation koruması slot sınırlarını koruyarak `vQuorumSig` imzasını $\lfloor 2N_Q/3 \rfloor + 1$ eşiğine ulaştırıp bloğu kesinleştirir. $\blacksquare$

---

## 5. MESCAL: Bildirimsel Durumsuz UTXO Harcama Politikası Dili

**MESCAL (Minimalistically Envisioned Smart Contract Assembling Language)** (`src/script/mescal.cpp`), küresel değiştirilebilir depolama içermeyen ve JSON politika şablonlarını doğrudan konsensüs onaylı `CScript` bayt koduna ve **Yerel SegWit Taproot** (`OP_1 <32B>`, BIP-141/143/144/173/340/341/342/350, `"target": "tapscript"` / `OP_CHECKSIGADD` çoklu imzası dâhil; tanıklar boş `scriptSig` ile `scriptWitness` içinde taşınır) yapraklarına derleyen bildirimsel **durumsuz bir UTXO harcama politikası dilidir** (Bitcoin Miniscript sınıfı).

### 5.1. Biçimsel Gramer ve Derleme Semantiği

Bir MESCAL programı $P$; bildirimleri (`basic`, isteğe bağlı `condition`), bir eylem hattını (`contract`) ve bir seçiciyi (`active_contract`) içeren bir JSON belgesidir. Backus-Naur Formu (BNF) cinsinden bağlamdan bağımsız grameri şöyledir:

```bnf
<contract_file>         ::= "{" <decl_section> "," <contract_section> "," <active_field> "}"
<decl_section>          ::= <basic_section> | <basic_section> "," <condition_section>
<basic_section>         ::= "\"basic\":" "{" <basic_map> "}"
<basic_map>             ::= <basic_entry> | <basic_map> "," <basic_entry>
<basic_entry>           ::= "\"" <id> "\":" "{" "\"role\":" <role> "," "\"inputs\":" "[" <inputs> "]" ["," <opts>] "}"
<condition_section>     ::= "\"condition\":" "{" <cond_map> "}"
<cond_map>              ::= <cond_entry> | <cond_map> "," <cond_entry>
<cond_entry>            ::= "\"" <id> "\":" "{" "\"role\":" "\"if-condition\"" ","
                            "\"expressions\":" "[" <action_list> "]" ","
                            "\"true\":" "[" <action_list> "]" ","
                            "\"false\":" "[" <action_list> "]" "}"
<contract_section>      ::= "\"contract\":" "{" "\"" <id> "\":" "{" "\"actions\":" "[" <action_list> "]" "}" "}"
<action_list>           ::= <action_ref> | <action_list> "," <action_ref>
<action_ref>            ::= "{" "\"type\":" ("\"basic\"" | "\"condition\"") "," "\"name\":" "\"" <id> "\"" "}"
<active_field>          ::= "\"active_contract\":" "\"" <id> "\""
```

### 5.2. İşlem Kodu (Opcode) Eşlemesi ve Statik Doğrulama Kısıtları

| MESCAL `role` | Doğrulama Değişmezleri | Derlenen `CScript` Çıktısı |
| :--- | :--- | :--- |
| `hash160` | Ham veri $\le 520\text{ B}$ (`MAX_SCRIPT_ELEMENT_SIZE`); `htlc-equal`/`hash-equalverify` `40`-hex ($20\text{ B}$) zorlar | `<data> OP_HASH160` / `OP_HASH160 <h20> OP_EQUAL[VERIFY]` |
| `check-signature-verification` | Kanonik sıkıştırılmış (`33 B`) veya sıkıştırılmamış (`65 B`) `secp256k1` eğri noktası | `<pubkey> OP_CHECKSIGVERIFY` (veya `"verify":false` ise `OP_CHECKSIG`) |
| `equalverify-checksig` | Tam $20$-bayt `pubkeyhash` (`40` hex karakter) | `OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG` |
| `multi-signature` | Geçerli $m$-of-$n$ eşik ve doğrulanmış `secp256k1` anahtarları | `<m> <pk_1> ... <pk_n> <n> OP_CHECKMULTISIG` |
| `lock-time` | Kesinlikle $0 \le \text{lockTime} \le 2^{32}-1$ (`ParseValidatedLockTime`) | `<locktime> OP_CHECKLOCKTIMEVERIFY OP_DROP` |
| `number`, `add`, `sub`, `bool-and`, `bool-or`, `num-equal`, `greater-than`, `drop` | İşaretli `int64_t` sabiti (`number`); tekli/ikili yığın aritmetiği | `<int64_t>`, `OP_ADD`, `OP_SUB`, `OP_BOOLAND`, `OP_BOOLOR`, `OP_NUMEQUAL`, `OP_GREATERTHAN`, `OP_DROP` |
| `stack-input` | **Yalnızca** `if-condition` `expressions` içinde kullanılabilir | `OP_IF` öncesinde tanık yığınından çalışma zamanı boolean değeri tüketir |
| `coin-lock-miner`, `pow-miner` | Madenci kimliği, `0 KRISTA` Free Entry nonce/meydan okuma (`pow-miner`), CLTV yüksekliği, P2PKH hedefi | Yapılandırılmış CLTV/meydan okuma + P2PKH ADAM madenci kayıt betiği |
| `if-condition` | Boş olmayan `expressions`; $\ge 1$ boş olmayan dal (`true`/`false`); derinlik $\le 32$, AST adımı $\le 2048$ | `<exprs> OP_IF <true> [OP_ELSE <false>] OP_ENDIF` |

**Teorem 9 (Statik Sınırlar, Doğrusal Sonlanma ve Gas-sız Sağlamlık).** *`CMescal::Compile` tarafından başarıyla derlenen her sözleşme, yürütmesi $O(k)$ yığın geçişinde ($k$ derlenmiş opcode sayısı) sonlanan sonlu, çevrimsiz bir `CScript` bayt kodu üretir; böylece gas ölçümü olmaksızın deterministik sonlanmayı garanti eder.*

*İspat Taslağı.* `CompileCondition` hem katı bir özyineleme derinliği sınırı `depth <= 32` (`MAX_MESCAL_CONDITION_DEPTH`) hem de monoton artan bir derleme adım sayacı `++nSteps <= 2048` uygular; çevrimsel veya üstel JSON AST genişlemelerini derleme zamanında reddeder. Ne izin verilen `CScript` alt kümesi ne de MESCAL rolleri geriye dönük sıçrama, döngü veya dinamik dolaylı çağrı içermediğinden, ortaya çıkan denetim akışı çizgesi sonlu bir yönlendirilmiş çevrimsiz çizgedir (DAG) ve yürütme izi derlenmiş betik boyutu $k \le O(\text{MAX\_SCRIPT\_SIZE})$ ile üstten sınırlıdır. $\blacksquare$

### 5.3. Taproot (P2TR) Entegrasyonu ve Ölü Adamın Anahtarı (Dead Man's Switch) Örneği

`compilemescaltotaproot` komutu aracılığıyla bir MESCAL JSON sözleşmesi bir Taproot yaprağına (`leafVersion = 0xc0`) derlenir, BIP-341 etiketli özeti $\text{TapLeaf} = H_{\text{TapLeaf}}(\text{0xc0} \mathbin{\Vert} \text{compact\_size}(S) \mathbin{\Vert} S)$ ile hesaplanarak dahili x-only açık anahtar $P$ değerini $Q = P + H_{\text{TapTweak}}(P \mathbin{\Vert} m) \cdot G$ çıktı anahtarına bükerek (tweak) Bech32m `P2TR` adresini ve `(scriptPubKey, leafScript, controlBlock)` üçlüsünü üretir.

`MANDATORY_SCRIPT_VERIFY_FLAGS` tüm işlemlerde `BASE_NETWORK` (Blok `1`+, `PROTOCOL_VERSION = 71013`) itibarıyla `SCRIPT_VERIFY_WITNESS | SCRIPT_VERIFY_NULLDUMMY | SCRIPT_VERIFY_TAPROOT | SCRIPT_VERIFY_TAPROOT_BIP341 | SCRIPT_VERIFY_CHECKTEMPLATEVERIFY` bayraklarını zorunlu kıldığından, yerel tanık Taproot (`v1` tanık programı `OP_1 <32-bayt x-only anahtar>`) harcamaları boş bir `scriptSig` ile `txinwitness` (`scriptWitness.stack`) üzerinden yürütülür. Hem 32-bayt Schnorr (`BIP-340`) anahtar-yolu/tapscript harcamaları hem de 33/65-bayt ECDSA tapscript harcamaları; harcanan çıktı tutarlarını, `scriptPubKey`, yaprak özetini ve `OP_CODESEPARATOR` indeksini taahhüt eden katı BIP-341 sighash hesaplar (işlem kimliği şekillendirilebilirliğini ve eski tutar ihmalini ortadan kaldırır).

**Örnek Durum — Güvenilir Aracısız Miras (*Dead Man's Switch*):** `expressions = [Heir-Sig]`, `true = [Lock-Time]`, `false = [Owner-Sig]` bağlaması deterministik olarak şu betiğe derlenir:

```text
<heir-pubkey> OP_CHECKSIGVERIFY OP_IF <expiry> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_ELSE <owner-pubkey> OP_CHECKSIGVERIFY OP_ENDIF
```

Bir Taproot yaprağına gömüldüğünde, mülk sahibi anahtar-yoluyla (`P2TR`) hiçbir betik açığa çıkarmadan harcama yapabilir; uzun süreli hareketsizlikte (`nLockTime >= expiry`) mirasçı aracı olmadan betik-yolunu çalıştırabilir.

---

## 6. Kriptoekonomik Model, `45 / 35 / 20` Dağılımı ve KTIP-0015 Ödül Defteri

KristaTech, **KTIP-0016 (`45 / 35 / 20`) Model D** ödül dağılımı ve **KTIP-0015 (`rewarddb`)** birikimli yerleşim mekanizması ile eşleştirilmiş asimptotik sınırlı bir emisyon eğrisi üzerinden erken dönem güvenlik likiditesini, çok on-yıllık öngörülebilirliği, altyapı kilitlemesini ve uzun vadeli UTXO hijyenini dengeler.

### 6.1. Emisyon Eğrisi ve Arz Yakınsaması

Blok emisyonu 2. blokta $R_0 = 17,00\text{ KRISTA}$ ile başlar (Mainnet'te Blok `0` ve `1`, **Sıfır Ön-Kazı** ilkesiyle `0 KRISTA` basar; günde `2.880` blok). Her $B_{\text{blocks}} = 259.200$ blokta (`nTargetSpacing = 30sn` ile $\approx 90$ günde bir) dönem indeksi $P(H) = \lfloor (H - 2) / 259200 \rfloor$ ilerler ve blok ödülü geometrik olarak $d = 0,0215$ (`-%2,15`) oranında azalır:

$$\text{Reward}(P) = R_0 \cdot (1 - d)^P = 17,00 \times (0,9785)^P \text{ KRISTA}$$

**Teorem 10 (Sert Arz Tavanının Altında Asimptotik Arz Yakınsaması).** *2. bloktan itibaren $R_0 = 17,00\text{ KRISTA}$ ile başlayan ve her $259.200$ blokta tam $\%2,15$ azalan emisyon altında, kümülatif brüt arz `nMaxMoneyOut = 210.000.000 KRISTA` tavanının kesinlikle altında yakınsar ve kalıcı `5.051.163 KRISTA` (`%2,41`) tutarında bir Boşluk Rezervi (Gap Reserve) bırakır.*

*İspat.* $P \ge 0$ tüm dönemleri üzerinden sürekli-eşdeğer geometrik emisyon serisini toplarsak:

$$S_{\max} = \sum_{P=0}^{\infty} B_{\text{blocks}} \cdot R_0 \cdot (1 - d)^P = \frac{259.200 \times 17,00}{1 - 0,9785} = \frac{4.406.400}{0,0215} \approx 204.948.837 \text{ KRISTA}$$

`CMasternode::GetBlockValue` içindeki $128$-bit `CAmount` tamsayı aşağı yuvarlaması (truncation) fiili kümülatif arzı $\le S_{\max}$ kılar. Sonuç olarak Boşluk Rezervi $G_{\text{reserve}} = 210.000.000 - 204.948.837 = 5.051.163\text{ KRISTA}$ (`nMaxMoneyOut` değerinin `%2,41`'i) olur ve $45$ yılı aşkın süre boyunca yarılanma şoku olmaksızın kesintisiz ödül dağılımı sağlar (1. Yıl: $17,07\text{M}$, 2. Yıl: $32,71\text{M}$, 5. Yıl: $72,25\text{M}$, 10. Yıl: $119,03\text{M}$). $\blacksquare$

### 6.2. KTIP-0016 Model D (`45 / 35 / 20`) Kooperatif Ödül Matrisi

Blok `2` itibarıyla brüt blok sübvansiyonunun `%7,0`'si (`1,19000000 KRISTA`/blok, Dönem 0) durumsuz `240`-blokluk epoklarda (`GetBlockBaseTreasurySplit` / `GetEpochBaseTreasuryPayout`; Testnet `20`, Regtest `10`) doğrudan Geliştirici Hazinesine (`KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP`, yönetişim Blok `200`+) aktarılır. Önyükleme Blokları `2–199` arasında `%93,0` net ödülün (`15,81000000 KRISTA`) tamamı PoW blok madencisine verilir. **Blok `200` (`UPGRADE_MODELD`) ve sonrasında KTIP-0016 Model D (`45 / 35 / 20`)**, `%93,0` net blok havuzunu (Dönem 0'da `15,81000000 KRISTA`/blok; `45.532,80 KRISTA`/gün) şu şekilde dağıtır:

| Alıcı Sınıfı | Net Havuz Payı | Dönem-0 / Blok (KRISTA) | Dönem-0 / Gün (`2.880` blok) | Hak Sahipliği ve Yerleşim Kanalı (`H >= 200`) |
| :--- | :---: | :---: | :---: | :--- |
| **Temel Geliştirici Hazinesi** | Brütün `%7,0`'si | `1,19000000` | `3.427,20` | Durumsuz `240`-blok epok sonunda `KTeRC2Kj...` adresine doğrudan ödeme (`GetEpochBaseTreasuryPayout`) |
| **Pasif Masternode Kuyruğu** | Netin **`%10,00`**'u | `1,58100000` | `4.553,28` | `rewarddb` birikimli; KTDIP3 operatör bps ayrımı korunur |
| **İmzacı Odaklı LLMQ (`"KTLQ"`)** | Netin **`%35,00`**'ı *(M>=25)* | `5,53350000` (`%35 / N_Q`) | `15.936,48` | `rewarddb` birikimli; Mainnet `202+` (`201+` Test/Reg) bloklarında yalnızca `H-1` `"KTLQ"` imzacılarına eşit (`M < 25`: `%35 * max(1, M) / 25`, artan pay 1:1 ADAM komitesine geçer) |
| **ADAM `10` Madenci Koltuğu** | Netin **`%35,00`**'u (`%17,5` CL + `%17,5` Free) | `5,53350000` (`0,55335000` $\times 10$) | `15.936,48` | `rewarddb` birikimli; çözülen her koltuğa taban `%3,50` (+ `M < 25` LLMQ artığı, `5` CL + `5` Free, çift yönlü taşma) |
| **Blok Üreticisi (PoW Blok)** | Netin **`%20,00`**'si | `3,16200000` + `%100 nFees` | `9.106,56` | Anında `tx[0].vout[0]` (aynı betiğe denk gelen `rewarddb` ödemesi `vout[0]` içine katlanır) |
| **Blok Üreticisi (PoS Blok, `#602+`)** | Netin **`%20,00`**'si (`%17` + `%3`) | `2,68770000` (`%17`) + `0,47430000` (`%3`) | `7.740,576` + `1.365,984` | `%17` Staker (`+ %100 nFees`) anında coinstake; **`%3` İmzalayan MN Koordinatörü `rewarddb`** |
| **Sahipsiz / Çözülmeyen Slotlar** | Kalan Pay (LLMQ + Madenci) | Değişken | Değişken | `%50` anında **`OP_RETURN <"KTBRN">`** sıfır-UTXO yakım (`BuildProtocolBurnScript`) + **`%50` Birikimli Hazine (`rewarddb`)** |

*(Erken-MN LLMQ Kademeli Geçiş Notu: Aktif KTDIP3 Masternode sayısı $M < 25$ (`MODEL_D_LLMQ_RAMP_MNS = 25`) iken `ComputeModelDNetSplits`, LLMQ payını doğrusal olarak `%35 × max(1, M) / 25` şeklinde ölçekler ve aradaki farkı (`%35 - llmqEff`) %0 ek enflasyonla `10` koltuklu ADAM madenci havuzuna aktarır.)*

### 6.3. KTIP-0015 Deterministik Birikimli Ödül Defteri (`rewarddb`) ve `L-1` Parasal Korunum

Blok `1` (`BASE_NETWORK`) itibarıyla aktif olan **KTIP-0015 (`CRewardLedgerManager`, `<datadir>/rewarddb`)**, 30 saniyelik bloklarda `chainstate` içine yıllık `~26–29 milyon` mikro ödül UTXO'su eklemek yerine Pasif MN (`%10`), İmzacı Odaklı LLMQ (`%35`), `10` koltuklu ADAM madencileri (`%35`), PoS Koordinatörü (`%3`) ve sahipsiz hazine (`%50`) kredilerini `scriptPubKey` bazında zincir üstü LevelDB'de (`'R'` hesaplar, `'U'` undo kayıtları, `'M'` uç metaverisi) deterministik olarak biriktirir.

1. **Emisyon-Ölçekli Eşik ve Açlıksız 3-Katmanlı FIFO:** Her $H$ yüksekliğinde ödeme eşiği 128-bit tam sayı aritmetiğiyle hesaplanır:
   $$\text{Threshold}(H) = \max\left(\text{nRewardFlushFloor},\; \left\lfloor \frac{\text{GetBlockValue}(\max(2, H)) \times 21}{85} \right\rfloor\right)$$
   Dönem 0'da (`17,00 KRISTA`) eşik **`4,20000000 KRISTA`** (`420.000.000` satoshi; Testnet/Regtest `1/10 = 1,70000000 KRISTA`; taban `0,01000000 KRISTA`)'dır ve her `259.200` blokta emisyonla paralel `-%2,15` ölçeklenir (`RealignThresholdIndex`). `SelectFlushesForHeight(H)` tamamen `ledger(H-1)` durumundan hesaplanır (1-blok gecikmeli determinizm), blok başına en fazla `nRewardMaxFlushesPerBlock = 16` ödeme yapar ve açlıksız üç katmanlı öncelik izler:
   - *Tier 0 (`nBalance >= Threshold(H)`):* İlk alacak yüksekliği `nFirstCreditHeight ASC, scriptPubKey ASC` sırasıyla ödenir (ardışık kazançlar `nFirstCreditHeight`'ı sıfırlamaz, kuyruk açlığını engeller);
   - *Tier 1 (`nBalance >= 10.000` sat ve `H - nLastCreditHeight >= 2.880` blok [24s]):* Hareketsiz hesaplar `nLastCreditHeight ASC` sırasıyla ödenir (Testnet `60`, Regtest `20` blok);
   - *Tier 2 (`0 < nBalance < 10.000` sat ve `H - nLastCreditHeight >= 259.200` blok [90g]):* Alt-toz hesaplar `OP_RETURN <"KTBRN">` yakımına katılarak kalıcı olarak budanır (Testnet `1.000`, Regtest `200` blok).
2. **`L-1` Parasal Korunum Özdeşliği:** Her blokta `ComputeBlockRewardLedgerAccounting` + `GetExpectedBlockMintLimit(H)` şu özdeşliği `1` satoshi sapmasız uygular:
   $$\text{ExpectedMint}(H) = G(H) - T_0(H) + T_{\text{epoch}}(H) - D_{\text{accrued}}(H) + F_{\text{flushed}}(H) + B_{\text{dust}}(H) + \text{Fees}(H)$$
   Tüm $0 \dots H$ blokları üzerinde toplam alındığında küresel parasal korunum sağlanır:
   $$\text{nMoneySupply}(H) + \text{TotalAccrued}(H) + \text{PendingEpochTreasury}(H) + \sum_{i=0}^{H} \text{ProtocolBurns}(i) \equiv \sum_{i=0}^{H} G(i)$$
3. **Atomik İşleme ve Kilit Disiplini:** `ConnectBlock` salt-okunur `PrepareBlock` sonrası `CommitBlock` (`CDBBatch`) yazar, `DisconnectBlock` uç-blok geri almayı zorunlu kılar, `VerifyDB` yalnızca bellekte (`mapMemoryVerifyUndos`) çalışır ve kilit hiyerarşisi kesin biçimde `cs_main -> cs_wallet -> rewardLedgerManager::cs` sırasını korur. Bu tasarım olgun UTXO artışını **`%85–90`** oranında düşürürken sıfır işlem ücretiyle otomatik ödeme sağlar.

### 6.4. Ekonomik Teşvik Dengesi

KTIP-0016'nın sade `0 -> 250 -> 4.200 KRISTA` sermaye merdiveni ve `45 / 35 / 20` pay dengesi üç aktör sınıfı arasında net bir teşvik uyumu kurar:
- **`4.200 KRISTA` Aktif Masternode'lar (`%45` Net Havuz + `%3` PoS Coord):** Madencilik bulmaca hesaplamasından tamamen kurtularak LLMQ BFT kesinliği (`%35` yalnızca `"KTLQ"` imzacılarına), Pasif MN kuyruğu (`%10`) ve MN Koordinatörlüğü (`%3` PoS) üzerinden güçlü bir uzun vadeli teminat kilitlemesi sağlar; `-5 / +5 / 0` PoSe kuralı yalnızca çevrimiçi sorumluluğu ödüllendirip geçici LLMQ katılım eksiklerini cezalandırmaz.
- **`250 KRISTA` Coin-Lock & `0 KRISTA` Free Entry Madencileri (`%35` Net Havuz):** `5` ayrılmış Coin-Lock koltuğu (`%17,5`) sermaye bağlayan küçük/orta ölçekli madencilere yüksek koltuk olasılığı sunarken, `5` kalıcı Free Entry koltuğu (`%17,5`) ağa sıfır sermayeyle katılan yeni madencilerin `Coin-Lock` ve `4.200 KRISTA` Masternode basamağına doğru organik birikim yapabilmesini garanti eder.
- **PoS/PoL Paydaşları (`%17 + %100 nFees`):** `1.0x–3.0x` canlı öz-yenilemeli `PoL` çekirdek ağırlığı üzerinden likidite kilitlemesini teşvik eder; eski `PoB 6x` / `PoM 1.25x` arbitrajları olmadığı için `OP_RETURN <"KTBRN">` yakımları yalnızca boş kalan quorum/madenci slotları ve 90 günlük toz budamasından doğan saf deflasyonist arz daralması işlevi görür.

---

## 7. Mevcut Protokollerle Karşılaştırmalı İnceleme

Tablo 4, KristaTech (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) protokolünü önde gelen Nakamoto, Masternode, Saf-PoS/BFT ve Bildirimsel Betik sistemleriyle karşılaştırır.

| Boyut | Bitcoin [1] | Dash [3] | Algorand [2] | Ouroboros [9] | HotStuff [10] | KristaTech (`v2.6.0.0`) |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| **Konsensüs Ailesi** | Nakamoto PoW | PoW + ChainLocks (LLMQ) | Saf PoS + BA$\star$ | Epok PoS + VRF | Lider BFT (3-aşama) | Rol-Ayrıştırılmış Hibrit PoW/PoS + ADAM + PoBLS + LLMQ |
| **Lider / Önerici Öngörülemezliği** | Öngörülemez (PoW yarışı) | Madenciler yarışır; MN pasif/quorum | Özel VRF kura çekimi | Epok VRF (öğütme dirençli) | Deterministik görünüm rotasyonu | Tekdüze MN `ADAM_MN_COORD_V6` + PoBLS XOR MN yedeği (`>=2` MN) |
| **Sybil Koruması** | Saf hash gücü | 1.000-coin MN teminatı | Hisse ağırlıklı VRF | Hisse ağırlıklı VRF | İzinli / Staked doğrulayıcı kümesi | 3 Katman (`0/250/4.200`), `5+5` madenci kotası (`15–19 bit` PoW, 150 cap) + BFT LLMQ kesinliği |
| **Tanık Şekillendirilebilirliği & UTXO Hijyeni** | SegWit tx tanığı | LLMQ ChainLocks (ileti tabanlı) | Öz-doğrulayan sertifikalar | Slot başına VRF sertifikası | QC özet bağlaması | **Yerel SegWit (`BASE_NETWORK` `1`+)** + `SER_GETHASH` izole `vQuorumSig` + `KTIP-0015` `rewarddb` (`%85–90` azalma) |
| **Harcama Politikası / Sözleşme Modeli** | Bitcoin Script / Miniscript [11] | Minimal Script / Evo | TEAL (sınırlı) | Plutus (eUTXO) | VM / EVM bağımlı | **MESCAL** (Durumsuz UTXO Politika DAG + Yerel SegWit Taproot BIP-341/342) |
| **Arz Eğrisi & Yakım Mekaniği** | $21\text{M}$, 4 yılda %50 yarılanma | $\approx 18,9\text{M}$, yıllık %7,14 azalım | $10\text{B}$ sabit tavan | Sabit / Enflasyonist | Uygulama bağımlı | $210\text{M}$ tavan, 90g/`-%2,15` azalım + `%50` sahipsiz `OP_RETURN <"KTBRN">` yakımı |

---

## 8. Eşzamanlılık Varsayımları, Mühendislik Ödünleşimleri ve Gelecek Yönelimler

Kısmi eşzamanlı BFT ve hibrit protokollerle ortak biçimde [7, 10], KristaTech açık mühendislik varsayımlarına ve dengeli tasarım ödünleşimlerine dayanır:

1. **Kısmi Eşzamanlılık Altında Zaman Aşımı Kalibrasyonu:** Dayanıklılık zamanlayıcıları (`45sn` PoBLS MN yedeği, `60sn` aynı-hat madenci devri, `120sn` eşik gevşetmesi `5 -> 3`, `nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` TN-RT itibarıyla `300sn` Aşama 4 Acil Durum Canlılığı `3 -> 0` ve `15sn` LLMQ slot oturması), $\text{GST}$ sonrasında iyi bağlantılı eşler arasındaki tek yönlü yayılım gecikmesinin rahatça $\Delta < 15\text{sn}$ (`3.000 ms` ADAM / `1.000 ms` LLMQ müsamaha pencereleri) içinde kalacağını varsayar. $\Delta$ sınırını geçici olarak aşan ağ bölünmeleri $\text{GST}$'ye kadar canlılığı erteleyebilse de, $\mathcal{A}$ $\lfloor 2N_Q/3 \rfloor + 1$ BFT varsayımına uyduğu sürece güvenlik (*Teorem 3–5*) tam asenkroni altında dahi korunur.
2. **Başlık Boyutu vs. Durumsuz Çok-Algoritmalı Doğrulama:** `10` madenci açık anahtarını ve kısmi çözümleri (`vAdamMiners`, `vAdamSolutions`) doğrudan blok başlığında taşımak harici komite aramaları olmadan durumsuz doğrulama sağlar; `15` koltuktan `10` koltuğa (`-%33`) yapılan KTIP-0016 sadeleştirmesi başlık ve `SER_GETHASH` yükünü önemli ölçüde küçültürken, `blockmaxsize = 500 KB` politikası `30sn` blok aralığında bant genişliğini düşük sınırlar içinde tutar.
3. **LLMQ Önyükleme ve Soğuk Başlangıç Rejimi ($n_{\text{MN}} < 5$):** Doğrulanmış Aktif Masternode sayısı `nVerifiedOnChainMNs < 5` iken `ElectQuorumMembers` (`src/llmq.cpp`) mevcut `0..4` Aktif Masternode'u quorumda kesin biçimde korur ve kalan koltukları `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` tavanıyla sınırlı Coin-Lock ve Free Entry madencileriyle doldurur; yalnızca `0` Aktif MN varken `SelectAdamNodes` birincil Koordinatörü `minerPool` içinden seçer. Ağda `>= 2` Aktif MN oluştuğu anda PoBLS yedek koordinatörlüğü yalnızca Aktif MN'ler üzerinde çalışır (`GetAdamFallbackCoordinatorCandidates`); `>= 5` Aktif MN ile Mainnet'te `202+` (Testnet/Regtest'te `201+`) sağlandığında ise lag-1 `"KTLQ"` imzacı makbuzu ile imzacı-odaklı dağılım ve `-5 / +5 / 0` PoSe tam olarak devreye girer (`#602+` Mainnet PoS).
4. **Gelecek Biçimsel Doğrulama Yol Haritası:** Öncelikli araştırma hedefleri şunları kapsar: (a) Coq veya Isabelle/HOL gibi ispat yardımcılarıyla **Teorem 9** (MESCAL AST-to-`CScript` derleme sağlamlığı ve yığın-tip koruması), **Teorem 10** (`GetBlockValue` içindeki 128-bit tamsayı emisyon sınırları) ve **KTIP-0015 `L-1` parasal korunum özdeşliği** için makine-denetimli ispatların üretilmesi; (b) düşmanca gecikme dağılımları altında KTDIP3 değişim, `"KTLQ"` makbuz doğrulaması ve PoBLS MN yedek rotasyonu için uzun ufuklu deneysel Monte Carlo kıyaslamaları; (c) çok-dallı MESCAL sözleşmeleri için statik Taproot yaprak-ağacı optimizasyon araçlarının genişletilmesi.

---

## 9. Sonuç

KristaTech (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`); **zincir sıfırlaması olmaksızın** konsolide edilen 3-epoklu `Consensus::UpgradeIndex` durum makinesini (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`), **KTIP-0016** katı 3 katmanlı rol ayrımını (`4.200` Masternode kesinlik/koordinasyon, `250` Coin-Lock [`5` koltuk], `0` Free Entry [`5` koltuk, `150` tavan], `10 KRISTA` PoW-Lock kaldırılmış; `12165+` Mainnet / `1+` TN-RT `300s+` Aşama 4 Acil Durum Canlılığı ve `16600+` Mainnet / `1+` TN-RT LLMQ devir tamamlaması / aktif olmayan MN dışlaması dahil), **KTIP-0013** emanetsiz paylaşımlı Masternode'ları (`OP_CTV + MuSig2 + Anında Ortak Çıkış + shmnoffer/shmnjoin/shmnocancel`), ultrametrik **PoBLS** MN önerici rotasyonunu + **En İyi Çekirdek PoS Müzayedesini (`800 ms`)**, durumsuz **4.080-permütasyonlu** eş-asal özetleme zincirlerini, `SER_GETHASH` ile tanık-izole edilmiş sıkıştırılmış **`0x02`/`0x03`** **BLS12-381 BFT LLMQ** kesinliğini ve Mainnet `202+` (`201+` Test/Reg) lag-1 `"KTLQ"` makbuzlarını, **KTIP-0015 `rewarddb`** birikimli ödül defterini (`'U'` undo otomatik geri sarım), yerel SegWit/Taproot tabanlı sınırlı-derinlikli **MESCAL** akıllı sözleşmelerini ve modern Sıfır-OpenSSL / SQLite3 / BIP-352 / Budama / Üç-Durumlu AssumeUTXO / Erlay / BIP-155 ADDRv2 / RBF-TRUC düğüm altyapısını tek bir UTXO mimarisi altında bütünleştirir. Rol izolasyonu (`minerPool \ M`, `5 + 5` izole madenci kotası ve $\lfloor 2N_Q/3 \rfloor + 1$ BFT kesinliği), bağlamlar arası BLS etki alanı ayrımı, `45 / 35 / 20` Model D (`+ M < 25` sıfır enflasyonlu erken-MN ramp-in) teşvikleri, `-5 / +5 / 0` PoSe puanlaması ve asimptotik $210\text{M}$ arz eğrisi sayesinde protokol; çökme ve ihmal hataları altında canlılığı korurken Sybil ele geçirmesine, tohum öğütmeye, tanık şekillendirilebilirliğine, UTXO şişkinliğine ve madenci/quorum sansürüne karşı biçimsel güvenlik sağlamaktadır.

---

## Kaynakça

[1] S. Nakamoto, "Bitcoin: A Peer-to-Peer Electronic Cash System," Teknik Rapor, 2008.

[2] Y. Gilad, R. Hemo, S. Micali, G. Vlachos ve N. Zeldovich, "Algorand: Scaling Byzantine Agreements for Cryptocurrencies," *Proc. 26th ACM Symp. on Operating Systems Principles (SOSP)*, 2017, ss. 51–68.

[3] E. Duffield ve D. Diaz, "Dash: A Payments-Focused Cryptocurrency," Dash Core Group Technical Paper, 2014–2018 (DIP3 Deterministik Masternode Listeleri & Uzun Ömürlü Masternode Quorumları).

[4] S. Micali, M. Rabin ve S. Vadhan, "Verifiable Random Functions," *Proc. 40th Annual IEEE Symp. on Foundations of Computer Science (FOCS)*, 1999, ss. 120–130.

[5] V. Bagaria vd., "Deconstructing the Blockchain to Approach Physical Limits," *Proc. ACM SIGSAC Conf. on Computer and Communications Security (CCS)*, 2019, ss. 1857–1873.

[6] G. Wood, "Ethereum: A Secure Decentralised Generalised Transaction Ledger," Ethereum Project Yellow Paper, 2014.

[7] C. Dwork, N. Lynch ve L. Stockmeyer, "Consensus in the Presence of Partial Synchrony," *Journal of the ACM*, c. 35, sy. 2, ss. 288–323, 1988.

[8] D. Boneh, C. Gentry, B. Lynn ve H. Shacham, "Aggregate and Verifiable Encrypted Signatures from Bilinear Maps," *Advances in Cryptology — EUROCRYPT 2003*, LNCS 2656, Springer, ss. 416–432 (ve IETF CFRG `draft-irtf-cfrg-bls-signature`).

[9] A. Kiayias, A. Russell, B. David ve R. Oliynykov, "Ouroboros: A Provably Secure Proof-of-Stake Blockchain Protocol," *Advances in Cryptology — CRYPTO 2017*, LNCS 10401, Springer, ss. 357–388.

[10] M. Yin, D. Malkhi, M. K. Reiter, G. G. Gueta ve I. Abraham, "HotStuff: BFT Consensus with Linearity and Responsiveness," *Proc. ACM Symp. on Principles of Distributed Computing (PODC)*, 2019, ss. 347–356.

[11] P. Wuille, A. Poelstra ve S. Narula, "Miniscript: A Structured Representation of Bitcoin Script," Bitcoin Core / Blockstream Research, 2019; bkz. P. Wuille, J. Nick ve A. Towns, "Taproot: SegWit version 1 spending rules (BIP 341)" ve "Tapscript (BIP 342)", 2020.

[12] P. Maymounkov ve D. Mazières, "Kademlia: A Peer-to-Peer Information System Based on the XOR Metric," *Proc. 1st Int. Workshop on Peer-to-Peer Systems (IPTPS)*, LNCS 2429, Springer, 2002, ss. 53–65.

[13] R. R. O'Connor, "Simplicity: A New Language for Blockchains," *Proc. ACM SIGPLAN Workshop on Programming Languages and Analysis for Security (PLAS)*, 2017, ss. 107–120.

[14] G. Sanders, J. Rubin ve KristaTech Core Developers, "KRISTA Improvement Proposals (KTIP-0002 to KTIP-0016): ADAM, PoBLS, Model D, MESCAL, KTDIP3, Reward Ledger (`rewarddb`), and 3-Tier Role Separation Specifications," `/doc/ktips/`, KristaTech Deposu, 2026.

[15] KristaTech Core Developers, "KristaTech (`v2.6.0.0`, `develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) Consensus Reference Implementation (`src/consensus/params.h`, `src/consensus/upgrades.cpp`, `src/adam/adam_election.cpp`, `src/adam/adam_registration.cpp`, `src/adam/adam_pos_coord.cpp`, `src/llmq.cpp`, `src/evo/sharedmn.h`, `src/evo/sharedmnoffer.h`, `src/rpc/sharedmn.cpp`, `src/kernel.cpp`, `src/script/mescal.cpp`, `src/masternode-payments.cpp`, `src/evo/rewardledger.cpp`, `src/evo/deterministicmns.cpp`)," 2026.
