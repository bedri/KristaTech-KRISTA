# KristaTech'te Üç Katmanlı Rol Ayrımı, BLS+PoP Anahtar Bağlama, Uyarlanabilir Sıfır-Coin PoW ve 10 Koltuklu Kota-İzoleli Madenci Komitesi Seçimi

**Protokol Hedefi:** KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, KTIP-0006, KTIP-0009, KTIP-0010, KTIP-0013 Rev 3, KTIP-0014, KTIP-0015, KTIP-0016)  
**Uygulama Modülleri:** `src/adam.h`, `src/adam/adam_registration.cpp`, `src/adam/adam_election.cpp`, `src/adam/adam_cache.cpp`, `src/consensus/params.h`, `src/consensus/upgrades.cpp`, `src/consensus/tx_verify.cpp`, `src/llmq.cpp`, `src/evo/deterministicmns.cpp`, `src/evo/rewardledger.cpp`, `src/masternode-payments.cpp`, `src/main.cpp`, `src/miner_autoreg.cpp`, `src/rpc/mining.cpp`, `src/qt/kristatech/minerhubwidget.cpp`  
**Belge Sınıflandırması:** Biçimsel Doğrulayıcı Rol Ayrımı, Sybil Savunması, Kota Tahsisi ve İktisadi Denge Şartnamesi

---

## Özet

Komite temelli hibrit blokzincirleri temel bir katılım üçlemi (*onboarding trilemma*) ile karşı karşıyadır: izinsiz sıfır sermayeli giriş tekdüze piyangolarda yıkıcı Sybil taşkınlarına davetiye çıkarırken, yüksek sabit teminat eşikleri bireysel CPU/GPU madencilerini merkezsiz doğrulamadan dışlar; öte yandan altyapı düğümleriyle madencilerin aynı komite havuzunda karıştırılması kesinlik rollerini ve ceza muhasebesini bozar. Bu çalışmada, KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) bünyesinde **zincir sıfırlaması gerektirmeksizin** (`Genesis hash`, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` değişmeden) yürütülen **KTIP-0016 Katı 3 Katmanlı Rol Ayrımı (`0 -> 250 -> 4.200 KRISTA`)**, **Konsolide `3`-Epoklu `UpgradeIndex` Durum Makinesi** ve **10 Koltuklu (`5 + 5`) Çift Yönlü Kota-İzoleli Madenci Komitesi Seçimi (`ElectDualTrackValidators`)** biçimselleştirilmektedir. Önceki `15` (ve tarihsel `22`) yükseltme bayrağı `BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0`, KTIP-0013 Rev 3 `0xfffffffd` anlık ortak çıkış ve P2P pazar yeri `shmnoffer`/`shmnjoin`/`shmnocancel` dahil), `UPGRADE_MODELD` (`"ModelD"`, yükseklik `200`, En İyi Çekirdek PoS `STAKE_SCAN_BATCH_SIZE = 256` + `800 ms` `ThreadPoSCoordAuction` + `2.500 ms` ADAM slot önceliği dahil) ve `UPGRADE_TESTDUMMY` (`-1`) epoklarında birleştirilirken, ara katman olan `10 KRISTA` Fonlu `PoW-Lock` kalıcı olarak kullanımdan kaldırılmıştır (`"bad-txns-powlock-deprecated"`). Aktif Masternode'lar (`4.200 KRISTA`, KTDIP3) `SelectAdamNodes` içinde ADAM madenci havuzundan (`minerPool`) kesin olarak çıkarılarak (`nAdamQuorumResilienceHeight = 16600` Mainnet itibarıyla `GetAdamMinerPoolSnapshot` içinde pasif/PoSe-yasaklı MN sahip anahtarları da dışlanır) yalnızca dinamik `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQ kesinlik imzalama (`floor(2N/3)+1`: `4/5`, `7/9`, `8/11`, `11/15`; Mainnet `202+` / Testnet-Regtest `201+` `"KTLQ"` makbuzu, net ödülün kalıcı durumda `%35`'i yalnızca imzacılara [`M < 25` iken `%35 * max(1, M) / 25` olarak ölçeklenir ve artan pay `1:1` ADAM'a aktarılır], `16600` itibarıyla epok içi devirde sağ kalan `< 5` ise geçerli MN'lerden yedek takviye), Pasif MN kuyruğu (`%10`) ve PoBLS Koordinatörlüğü (`SHA256D(adamSeed || "ADAM_MN_COORD_V6")` + `45 sn` XOR sıralamalı MN yedek devri, PoS `%3` Koordinatör payı) görevlerini üstlenir. Masternode dışı madenciler ise **`10` koltuklu ADAM madenci komitesinde (`ADAM_MODELD_MINERS_COUNT = 10`, net havuzun kalıcı `%35`'i + `M < 25` rampa aktarımları, `nAdamEmergencyLivenessHeight = 12165` Mainnet itibarıyla `300s` acil canlılıkta `0`'a gevşeme dahil)** yarışmak üzere iki aktif yolla kaydolur: **`Coin-Lock` (`250 KRISTA` CLTV, `5` ayrılmış koltuk, `%17,5` net)** ve kalıcı olarak açık **`Açık Giriş` (`Free Entry`, `0 KRISTA`, `5` kalıcı koltuk, `%17,5` net)**. Her iki kulvar `BASE_NETWORK` (`nHeight >= 1`) altında `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` sabitlemesini (`CheckRegistrationBlsBinding`), Açık Giriş ise `20` blokluk tazelik penceresi (`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3 = 20`) ve `240` blokluk kira ile `15–19` bit Mainnet (`12–16` Testnet, `8–12` Regtest) uyarlanabilir 7 katmanlı özyinelemeli `HashX11KVS` (`"KRZC"` / `"SYBILV4"`) bulmacalarını zorunlu kılar. Yedi biçimsel teoremle BLS öne geçme bağışıklığı ve eski PoW-Lock kapatımı, uyarlanabilir maliyetli saldırgan kayıt hızı üst sınırları, `100` blokluk UTXO bölme ve VRF anahtar öğütme direnci, BFT LLMQ kesinliği ve `10` koltuklu (`5 -> 3 -> 0` gevşemeli) komite canlılığı, çift yönlü kota koruması, `%93` net havuz üzerinde `45 / 35 / 20` KTIP-0016 iktisadi dengesi + KTIP-0015 `rewarddb` (`4,20000000 KRISTA` eşiği, `'U'` undo otomatik geri sarma) + `-5 / +5 / 0` PoSe teşvik uyumluluğu ve kalıcı `adamregcache_v5` reorg determinizmi kanıtlanmaktadır.

---

## 1. Giriş, Katılım Üçlemi ve Konsolide `UpgradeIndex` Durum Makinesi

### 1.1 İzinsizlik–Sybil–Rol Çakışması Üçlemi

KristaTech'in **ADAM (A Decentralized Approach Model)** ve **PoMBL** işbirlikçi hibrit PoW/PoS/PoL konsensüs çerçevesi, blok doğrulaması ve kesinlik onayını birbirinden ayrık görevler arasında bölüştürür [1, 14, 16]. Yalnızca `4.200 KRISTA` teminatlı Masternode'lara dayalı kapalı bir ağ, `0 KRISTA` ile başlayan bireysel CPU/GPU madencilerinin merkezi havuzlara veya borsalara yaslanmadan ağa katılmasını engeller. Buna karşılık, hem Masternode'ları hem düşük teminatlı hem de sıfır sermayeli düğümleri aynı düz veya karma komite havuzunda yarıştırmak dört yapısal arıza üretir:

1. **Sıfır Maliyetli Sybil Ele Geçirmesi:** Hisse kilitlemeyen bir saldırgan ucuz anahtar üretimiyle yüzlerce geçici kimlik kaydedip madenci komitesini doldurabilir, çözümleri alıkoyarak komite eşiğini kilitleyebilir.
2. **Altyapı–Madenci Rol Çakışması ve Haksız PoSe Sapması:** Masternode'ların (`4.200 KRISTA`) hem BFT LLMQ kesinlik imzacısı hem de ADAM bulmaca çözücüsü olduğu erken dönem karma modellerde, madenci komitesindeki bir zaman aşımı veya yedek değişimi yüksek teminatlı LLMQ düğümlerine gereksiz PoSe cezası yansıtabiliyordu.
3. **Gereksiz Ara Katman Karmaşıklığı (`10 KRISTA PoW-Lock`):** `250 KRISTA` `Coin-Lock` ile `0 KRISTA` `Açık Giriş` arasında üçüncü bir `10 KRISTA` kulvarı tutmak, ayrı mempool/konsensüs dallanmaları, ayrı zorluk hedefleri ve bölünmüş likidite oluşturarak sıfır sermayeli madenciler için ayrılan koltukları daraltmaktaydı.
4. **BLS Sahte-Anahtar Saldırıları ve Bulmaca Öne Geçmesi (*Front-Running*):** İşlem yayın anahtarlarının (ECDSA secp256k1) hızlı doğrulama imzalama anahtarlarından (BLS12-381) ayrılması durumunda, PoW sınaması madencinin BLS anahtarına kriptografik olarak bağlanmazsa mempool'da geçerli bir nonce gözlemleyen saldırgan özgün `blsPubKey`'i değiştirerek onay öncesi kimlik çalabilir [4, 5, 12].

KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) bu sorunları KTIP-0016 [16] ile kökten çözer: `0 -> 250 -> 4.200 KRISTA` katman merdivenini netleştirir, Masternode'ları (`4.200 KRISTA`) madenci komitesinden tamamen ayırır, `10 KRISTA` PoW-Lock kulvarını kalıcı biçimde kapatır ve tüm blokzincir konsensüs geçişlerini `3` epoklu sadeleştirilmiş bir durum makinesinde birleştirir.

### 1.2 Konsolide `Consensus::UpgradeIndex` Durum Makinesi (`3` Epok)

Tarihsel gelişim sürecinde (`v2.0.0.1`–`v2.2.0.0`) KristaTech kod tabanı `15` aktif (ve öncesinde her zaman aktif `7` ek bayrakla birlikte `22`) adet ayrı `Consensus::UpgradeIndex` bayrağı ve çok sayıda yükseklik kapısı barındırmaktaydı. Mainnet/Testnet konsensüs kurallarında sıfır sapma ve **sıfır zincir sıfırlaması** (`Genesis hash`, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` aynen korunarak) sağlanarak `Consensus::UpgradeIndex` (`src/consensus/params.h`, `src/consensus/upgrades.cpp`, `src/chainparams.cpp`) tam olarak **3 epok** altında birleştirilmiştir:

$$\mathcal{U} = \{\texttt{BASE\_NETWORK} \;(0),\; \texttt{UPGRADE\_MODELD} \;(200),\; \texttt{UPGRADE\_TESTDUMMY} \;(-1)\}$$

Her blok yüksekliği $H \ge 0$ için durum geçiş fonksiyonu $\text{Epoch}(H)$ biçimsel olarak şöyle tanımlanır:

$$\text{Epoch}(H) = \begin{cases} \texttt{BASE\_NETWORK}, & 0 \le H < 200 \\ \texttt{UPGRADE\_MODELD}, & H \ge 200 \end{cases}$$

`"KTLQ"` LLMQ makbuzu zorunluluğu (`IsLlmqReceiptRequired`, `src/masternode-payments.cpp`) ise Mainnet üzerinde $H - 1 > \texttt{nAdamQuorumEnforcementHeight}$ ($200$) koşuluyla $H = 202+$ yüksekliğinde (Testnet ve Regtest üzerinde $H = 201+$ yüksekliğinde) etkinleşir ve en az `5` doğrulanmış KTDIP3 Masternode mevcutken `"KTLQ"` toplu BLS12-381 imzasını şart koşar.

**Tablo 1.** *KristaTech `v2.6.0.0` (`PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) Konsolide `Consensus::UpgradeIndex` Durum Makinesi.*

| Epok (`UpgradeIndex`) | Ağ Kimliği (`strName`) | Aktivasyon Yüksekliği (`Main / Test / Reg`) | Kapsadığı Kalıcı Konsensüs ve Kayıt Kuralları |
| :--- | :---: | :---: | :--- |
| **`BASE_NETWORK`** | `"Base"` | **`0`** (`ALWAYS_ACTIVE = 0`; kurallar `nHeight >= 1`) | Temel ağ + Blok-1 kalıcı kuralları: SegWit/Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` kompakt bloklar); UTXO Hijyeni (`OP_RETURN <"KTBRN">` sıfır-UTXO yakımı, `240`-blok epok temel hazinesi); Uyarlanabilir Kayıt PoW (`HashX11KVS`, `15–19` bit Mainnet / `12–16` Testnet / `8–12` Regtest, `20` blokluk tazelik, `240` blok kira, 150 tavan); KTDIP3 Deterministik Masternode'lar (`protx`, BLS12-381, KTIP-0013 Rev 3 `0xfffffffd` anlık ortak çıkış dahil); KTIP-0015 Birikimli Ödül Defteri (`rewarddb`) |
| **`UPGRADE_MODELD`** | `"ModelD"` | **`200`** / **`200`** / **`200`** | Birleşik Blok-200 Hibrit Geçiş Epoku: PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2 (`15 sn` slot, `14 sn` sapma), P2PKH blok imzaları, Stake Min Depth v2 (`600` onay Mainnet $\rightarrow$ `#602+` canlı PoS; `30` Testnet; `2` Regtest), En İyi Çekirdek PoS (`STAKE_SCAN_BATCH_SIZE = 256`), `10` koltuklu (`5+5`) ADAM/PoMBL işbirlikçi madencilik, PoBLS koordinatör devri (`45 sn -> 60 sn -> 120 sn -> 300 sn`, `800 ms` `ThreadPoSCoordAuction`, `2.500 ms` ADAM slot önceliği), KTIP-0016 Model D (`45/35/20`, `M < 25` erken-MN LLMQ rampasıyla) ekonomisi (`nAdamQuorumEnforcementHeight = 200` Mainnet, `nTreasuryGovernanceStartHeight = 200` Mainnet/Testnet). `"KTLQ"` makbuzları Mainnet'te Blok `202+` (Testnet/Regtest'te Blok `201+`) itibarıyla zorunludur. `UPGRADE_MODELD` içi yükseklik-kapılı dayanıklılık: `nAdamEmergencyLivenessHeight = 12165` (`1` TN/RT, `300s` acil canlılıkta `0`'a gevşeme) ve `nAdamQuorumResilienceHeight = 16600` (`1` TN/RT, epok içi LLMQ devir yedeği + pasif/PoSe-yasaklı MN sahip dışlama). |
| **`UPGRADE_TESTDUMMY`** | `"Test_dummy"` | **`-1`** (`NO_ACTIVATION_HEIGHT = -1`) | Standart test ve yükseltme çerçevesi yer tutucusu |

> *Tarihsel Evrim Notu:* `v2.3.1.0` öncesindeki belgeler ve sürümler (`v2.0.0.1`–`v2.2.0.0`), artık `Consensus::UpgradeIndex` enum yapısında yer almayan eski bayraklara (`UPGRADE_HARDENING_V1`..`V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM`, `UPGRADE_POMBL`) ve KTIP-0016 öncesi `15` koltuklu (`8 + 2 + 3 + 2`) / `11` koltuklu (`7 + 1 + 3`) komite yapılarına atıf yapmaktaydı. Bu kuralların tümü güncel mimaride kalıcı biçimde `BASE_NETWORK` ve `UPGRADE_MODELD` epoklarına emilmiş olup söz konusu eski bayraklar aktif enum girdisi değildir.

---

## 2. KTIP-0016 Katı 3 Katmanlı Rol Ayrımı, Kayıt Betikleri ve Uyarlanabilir `HashX11KVS`

### 2.1 Üç Ayrık Ağ Rolü (`0 -> 250 -> 4.200 KRISTA`) ve `10 KRISTA PoW-Lock` Kapatımı

KTIP-0016 kapsamında KristaTech protokolü tüm katılımcıları ekonomik işlevleri örtüşmeyen üç katmana ayırır:

1. **Masternode'lar (`4.200 KRISTA`, KTDIP3 `protx`, BLS12-381):** `SelectAdamNodes` (`src/adam/adam_election.cpp`) akışında `masternodeKeys` kümesi `minerPool` dışına çıkarılarak ADAM madenci komitesinden (`vAdamMiners` ve yedek madenci listesi) **kesin olarak dışlanır**. Masternode'lar yalnızca dinamik `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQ imzalama (`%35` net yalnızca imzacılara), Pasif MN kuyruğu (`%10` net) ve PoBLS Koordinatörlüğü (`Primary` + `45 sn` XOR sıralı MN yedek devri, PoS `%3` Koordinatör payı) yürütür.
2. **Coin-Lock Madencileri (`250 KRISTA` CLTV):** `MINER_REGISTRATION_LOCK_AMOUNT = 250 * COIN` kilitleyerek `10` koltuklu ADAM madenci komitesindeki **`5` ayrılmış koltuk (`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`, `%17,5` net)** için yarışır.
3. **Açık Giriş (Free Entry) Madencileri (`0 KRISTA`):** Hiç sermaye gerektirmeden uyarlanabilir `HashX11KVS` bulmacası çözerek Blok `1`'den (`BASE_NETWORK`) itibaren kalıcı açık tutulan **`5` izinsiz koltuk (`ADAM_MODELD_FREE_TRACK_QUOTA = 5`, `%17,5` net)** için yarışır.

Eski **`10 KRISTA` Fonlu `PoW-Lock`** katmanı (`POW_LOCK_*`, `GetMinerPoWLimit`, `"KRPL"`/`"POWLKv4"`) tamamen kaldırılmıştır. `MatchPoWLockRegistration` işlevi yalnızca `nValue == 0` ve `0x01:0` bekçi girdili `IsZeroCoinPoWTransaction` kayıtlarını eşleştirmek için korunmakta olup sıfır olmayan her `MatchPoWLockRegistration` çıktısı `CheckTransaction` (`src/consensus/tx_verify.cpp`), `AcceptToMemoryPoolWorker`, `CheckBlock` ve `ConnectBlock` (`src/main.cpp`) katmanlarında **`"bad-txns-powlock-deprecated"`** koduyla koşulsuz reddedilir.

### 2.2 Kanonik Kayıt Betikleri ve Zorunlu BLS+PoP Sabitlemesi

Aktif her iki madenci kayıt yolu (`MatchCoinLockRegistration` ve `MatchPoWLockRegistration`), `OP_CHECKLOCKTIMEVERIFY` (`< LOCKTIME_THRESHOLD = 500.000.000`, `nLockHeight <= nHeight + 5.760`) mutlak blok yüksekliği kilidinin önüne **`BASE_NETWORK` (`nHeight >= 1`)** altından itibaren kalıcı olarak `OP_2DROP` ile tüketilen iki öğeli bir BLS12-381 kimlik bağlama ön eki yerleştirmek ZORUNDADIR:

- **Coin-Lock Betiği (`MINER_REGISTRATION_LOCK_AMOUNT = 250 * COIN`):**
  $$\langle \text{blsPk}_{48} \rangle \;\langle \text{blsPoP}_{96} \rangle \;\texttt{OP\_2DROP}\; \langle \text{pk}_{33} \rangle \;\texttt{OP\_DROP}\; \langle \tau \rangle \;\texttt{OP\_CLTV}\; \texttt{OP\_DROP}\; \texttt{OP\_DUP}\; \texttt{OP\_HASH160}\; \langle h_{20} \rangle \;\texttt{OP\_EQUALVERIFY}\; \texttt{OP\_CHECKSIG}$$
- **Açık Giriş Sıfır-Coin PoW Betiği (`0 KRISTA`, `nValue = 0`, bekçi girdi `0x01:0`):**
  $$\langle \text{blsPk}_{48} \rangle \;\langle \text{blsPoP}_{96} \rangle \;\texttt{OP\_2DROP}\; \langle \text{nonce}_{\text{LE32}} \rangle \;\langle \text{challenge}_{32} \rangle \;\langle \text{pk}_{33} \rangle \;\texttt{OP\_DROP}\; \texttt{OP\_DROP}\; \texttt{OP\_DROP}\; \langle \tau \rangle \;\texttt{OP\_CLTV}\; \texttt{OP\_DROP}\; \texttt{OP\_DUP}\; \texttt{OP\_HASH160}\; \langle h_{20} \rangle \;\texttt{OP\_EQUALVERIFY}\; \texttt{OP\_CHECKSIG}$$

### 2.3 Dört Katmanlı BLS Bağlama ve Uyarlanabilir `HashX11KVS` (`"KRZC"` / `"SYBILV4"`)

Mempool kabulü (`AcceptToMemoryPoolWorker`), girdi/blok doğrulaması (`CheckInputs`, `CheckBlock`, `ConnectBlock`) ve havuz çıkarımı (`ExtractBlockMinerRegEntries`) öncesinde düğüm, `CheckRegistrationBlsBinding` (`src/adam/adam_cache.cpp`) ve uyarlanabilir 7 katmanlı özyinelemeli `HashX11KVS` (`src/adam/adam_registration.cpp`) doğrulamasını Algoritma 1'e göre çalıştırır:

```text
Algoritma 1: Kayıt BLS Bağlama, PoW-Lock Reddi ve Uyarlanabilir HashX11KVS Doğrulaması
Girdi : tx, minerPubKey (33B sıkıştırılmış), blsPk (48B), blsPoP (96B),
        nNonce (uint32), challenge (32B ata blockHash), kulvar track in {CL, ZC, LegacyPL},
        yükseklik H, ebeveyn pindexPrev, CoinsView pView, bayrak fCheckUniqueness
Çıktı : Konsensüs/mempool hata koduyla Geçerli veya Ret

1.  Eğer MatchPoWLockRegistration(txout) eşleşip (!IsZeroCoinPoWTransaction(tx) || txout.nValue > 0) ise:
      reddet("bad-txns-powlock-deprecated")  // CheckTransaction, ATMP, CheckBlock, ConnectBlock
2.  CheckRegistrationBlsBinding(minerPubKey, blsPk, blsPoP, H, pindexPrev, pView):
      a. Eğer !blsPk.IsValid() veya !blsPoP.IsValid() ise reddet("bad-txns-minerreg-missing-bls")
      b. Eğer !blsPoP.VerifyPoP(blsPk) ise reddet("bad-txns-minerreg-bls-pop")
      c. Eğer fCheckUniqueness ise:
           - Çatal-farkında PinnedBLSEntry (IsBLSPubKeyPinnedToOther): != anahtara bağlıysa reddet
           - KTDIP3 evodb mnList.GetMNByOperator(blsPk): pubKeyOwner != minerPubKey ise reddet
           - Etkin GetAdamMinerPool(nPoolHeight, pView) poolBlsKeys: != anahtara bağlıysa reddet
           -> herhangi bir çakışma "bad-txns-minerreg-dup-bls" ile reddeder
3.  Eğer track == CL (Coin-Lock) ise:
      nValue >= 250 * COIN, çıktı <= 1/tx, blok <= 1, her girdi >= 100 onay doğrula ve geçerli döndür
4.  Eğer track == ZC (Açık Giriş Free Entry, 0 KRISTA, vin[0] == 0x01:0, vout.size() == 1, nValue == 0):
      a. challenge güncelliğini zorunlu kıl:
           pindexChallenge ata zincirde && H - 20 <= pindexChallenge->nHeight < H
           (mempool kabulünde GetZeroCoinChallengeWindow(H) - 2 = 18 blok) -> aksi halde reddet
      b. BLS-bağlı meydan okuma hesapla: boundChallenge <- SHA256D(challenge || blsPk)
      c. 80-baytlık öngörüntüyü kur (BuildZeroCoinRegistrationHeaderPrefix):
           buf[0..79] <- "KRZC"[4] || boundChallenge[32] || minerPubKey[33] || "SYBILV4"[7] || LE32(nNonce)[4]
      d. Uyarlanabilir hedefi hesapla (GetAdaptiveZeroCoinPoWLimit):
           GetAdamMinerPool(pindexChallenge->nHeight, pView, ..., &nActive) // nZeroCoinCount
           extraBits <- (nActive < 15 ? 0 : nActive < 35 ? 1 : nActive < 70 ? 2 : nActive < 110 ? 3 : 4)
           target <- GetZeroCoinPoWLimit(networkId) >> extraBits  // Main: 15..19 bit, Test: 12..16, Reg: 8..12
      e. digest <- HashX11KVS(buf, buf + 80)   // 7 katmanlı özyinelemeli 127-dallı X11KV
      f. digest <= target zorunlu kıl ("bad-txns-zerocoin-pow-invalid")
```

**Teorem 1 (BLS Sahte-Anahtar Direnci, Öne Geçme Bağışıklığı ve Eski PoW-Lock Kapatımı).** *BLS12-381 Sahiplik Kanıtı (PoP) sağlamlığı, SHA-256D çakışma direnci ve `HashX11KVS` öngörüntü sertliği varsayımları altında:*
1. *(Sahte-Anahtar ve Katmanlar Arası Gasp Bağışıklığı)* *Hiçbir saldırgan, toplu eşleme imzalarında anahtar iptaline yol açan sahte bir BLS anahtarı kaydedemez veya üçüncü bir tarafın KTDIP3 Masternode operatör BLS anahtarını ya da `poolBlsKeys` kimliğini farklı bir `minerPubKey` altında yeniden kullanamaz.*
2. *(Mempool Öne Geçme Bağışıklığı)* *`boundChallenge = SHA256D(challenge || blsPk)` altında, mempool'da onaylanmamış bir Açık Giriş işlemini yakalayan saldırgan `blsPk_A != blsPk_V` veya `pk_A != pk_V` ile değiştirirken kurbanın `(nNonce, challenge)` çözümünü beklenen $2^{15 + b}$ ($b \in \{0, 1, 2, 3, 4\}$) maliyetli yeni bir `HashX11KVS` bulmacası çözmeden yeniden kullanamaz.*
3. *(Eski `PoW-Lock` Kanal Kapatımı)* *Sıfır olmayan herhangi bir `MatchPoWLockRegistration` çıktısı bağlamdan bağımsız `CheckTransaction` kuralıyla engellendiğinden, mempool ve blok üretimindeki hiçbir yol üzerinden `10 KRISTA` veya keyfi bakiye bağlı eski PoW-Lock kaydı zincire kabul edilemez.*

*İspat Taslağı.* Algoritma 1 adım 2b uyarınca her kayıt kabulden önce `blsPoP.VerifyPoP(blsPk)` doğrulamasından geçer; adım 2c ve `CheckBlock`/`ConnectBlock` içindeki blok içi benzersizlik (`seenBlockRegBls`) çatal-farkında `PinnedBLSEntry`, `evodb` KTDIP3 operatörleri ve etkin `GetAdamMinerPool` bağları arasında tekilliği güvenceler (**1**). `blsPk` veya `minerPubKey` değerini değiştirmek 80 baytlık `HashX11KVS` başlığındaki `buf[4..35]` (`boundChallenge`) veya `buf[36..68]` alanını değiştirdiğinden, çalınan `nNonce`'un hedefi sağlama olasılığı Ana ağda havuz doluluğuna göre $2^{-15}$ ile $2^{-19}$ arasındadır (**2**). `CheckTransaction` (`src/consensus/tx_verify.cpp`), `MatchPoWLockRegistration` eşleşen her çıktıda `!IsZeroCoinPoWTransaction(tx) || txout.nValue > 0` koşulunda `"bad-txns-powlock-deprecated"` döndürdüğünden `10 KRISTA` PoW-Lock tüm ağ düğümlerinde bağlamsız olarak reddedilir (**3**). $\blacksquare$

**Tablo 2.** *Güncel Kayıt Betik Düzenleri, Uyarlanabilir Zorluk Basamakları ve Ret Kodları (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`).*

| Kayıt Yolu | Teminat / Kısıt | 80-Bayt Öngörüntü & Betik Özeti | Hedef Bit (`Main / Test / Reg`) | Başlıca Konsensüs / Mempool Ret Kodları |
| :--- | :---: | :--- | :---: | :--- |
| **`Coin-Lock` (`250`)** | `>= 250 KRISTA` CLTV, `>= 100` onay | `<blsPk> <blsPoP> OP_2DROP <pk> OP_DROP <τ> OP_CLTV ...` | `N/A` | `bad-txns-coinlock-amount-too-small`, `bad-txns-coinlock-input-immature`, `bad-txns-too-many-coinlock`, `bad-blk-too-many-coinlock`, `bad-txns-minerlock-locktime` |
| **`Açık Giriş` (`0`)** | `0 KRISTA`, `0x01:0` bekçi girdi | `"KRZC"[4] \|\| SHA256D(chal \|\| blsPk)[32] \|\| pk[33] \|\| "SYBILV4"[7] \|\| LE32(nonce)[4]` | **`15–19`** / `12–16` / `8–12` (`+0..+4` ek bit) | `bad-zerocoin-pow-already-active`, `mempool-zerocoin-limit`, `bad-txns-zerocoin-stale-challenge`, `bad-txns-zerocoin-pow-invalid`, `bad-blk-too-many-zerocoin-pow` |
| **Tüm Aktif Hatlar** | `<blsPk(48B)> <blsPoP(96B)> OP_2DROP` | BLS12-381 PoP ve katmanlar arası benzersizlik | Eşleme PoP doğrulamalı | `bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls` |
| **`PoW-Lock` *(Kaldırıldı)*** | Her `nValue > 0` veya non-`0x01:0` PoW | `CheckTransaction`, `ATMP`, `CheckBlock`, `ConnectBlock` | Reddedildi (`10 KRISTA` yok) | **`bad-txns-powlock-deprecated`** |

---

## 3. Anti-Sybil Hız Sınırları, UTXO Olgunluğu, Uyarlanabilir Zorluk ve VRF Öğütme Savunması

Kriptografik bağlamaya ek olarak komite etkisi üretmeye çalışan bir saldırgan, Tablo 3'te özetlenen beş ortogonal konsensüs darboğazıyla karşılaşır:

1. **Blok ve İşlem Başına Ayrıştırılmış Yuva Tavanları (`1`'er Adet / Blok; Mempool `16`):** Konsensüs (`CheckBlock`, `ConnectBlock`) ve blok inşası (`CreateNewBlock`) işlem başına en fazla `1` kayıt çıktısına ve **her aktif kulvar için bağımsız olarak blok başına en fazla `1` kayıt işlemine** izin verir (`ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1` ve blok başına `1` Sıfır-Coin Açık Giriş PoW işlemi); mempool ise ağ genelinde en fazla `CTxMemPool::MAX_MEMPOOL_ZEROCOIN_REGS = 16` bekleyen Sıfır-Coin kaydını kuyruklar (`"mempool-zerocoin-limit"`). Bu ayrım, ücretsiz `0 KRISTA` spam patlamalarının meşru `250 KRISTA` Coin-Lock kayıtlarını bloke etmesini engeller.
2. **Asgari Girdi UTXO Derinliği (`100` Onay):** Bir `Coin-Lock` işlemini fonlayan her girdi $\ge 100$ blok onayına sahip olmalıdır (`ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100`), bu da tek blokta `1 -> k` UTXO bölmesiyle koltuk çoğaltmayı imkânsız kılar.
3. **`20` Blokluk Challenge Penceresi ve 150 tavanlı Kısa Kira:** Açık Giriş challenge blok özetleri zincirde yalnızca **`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3 = 20` blok** (mempool kabulünde `18` blok) geçerlidir. Etkin Açık Giriş kimlikleri **`ADAM_ZEROCOIN_POW_REG_PERIOD_V2 = 240` blokluk** kısa kira ile (`~2` saat Mainnet; Model D sonrası Testnet/Regtest'te `50` blok) sona erer ve aktif havuz en fazla **`MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150`** en yeni benzersiz anahtarı kabul eder.
4. **Uyarlanabilir Zorluk Çarpanı (`GetAdaptivePoWExtraBits`, `1x..16x`):** `GetAdaptiveZeroCoinPoWLimit` (`src/adam/adam_registration.cpp`), `pindexChallenge` bloğundaki etkin Sıfır-Coin anahtar sayısı $n_{\text{ZC}}$ arttıkça taban hedef bit sayısına ($15$ Mainnet, $12$ Testnet, $8$ Regtest) deterministik olarak ekstra bit ekler:
   $$b_{\text{extra}}(n_{\text{ZC}}) = \begin{cases} 0, & 0 \le n_{\text{ZC}} < 15 \quad (1\times,\; 15\text{ bit Mainnet}) \\ 1, & 15 \le n_{\text{ZC}} < 35 \quad (2\times,\; 16\text{ bit}) \\ 2, & 35 \le n_{\text{ZC}} < 70 \quad (4\times,\; 17\text{ bit}) \\ 3, & 70 \le n_{\text{ZC}} < 110 \quad (8\times,\; 18\text{ bit}) \\ 4, & 110 \le n_{\text{ZC}} \le 150 \quad (16\times,\; 19\text{ bit}) \end{cases}$$
5. **`100` Blokluk VRF Anahtar Olgunluğu (`ADAM_VRF_KEY_MATURITY = 100`):** `SelectAdamNodes` ve PoBLS yedek mesafe sıralaması (`RankValidatorsByPoBLSDistance`), `currentRefHeight + 1 - registrationHeight >= 100` şartını sağlamayan yeni anahtarları olgunlaşmış adayların (`maturedKeys`) gerisinde tutar; böylece son blok entropisini görerek anlık Koordinatör veya yedek sırası öğütmesi önlenir.

**Teorem 2 (Saldırgan Kayıt Debisi, Havuz Doygunluğu ve Uyarlanabilir PoW Maliyet Üst Sınırı).** *Ana ağda eşzamanlı etkin madenci kimliği sayısını azamileştirmeye çalışan yüksek hesaplama güçlü bir Sybil saldırganı için:*
1. *(Coin-Lock Sermaye ve Hız Sınırı)* *`2.880` blokluk (`24` saatlik) bir Mainnet döneminde tüm Coin-Lock yuvalarını ele geçiren saldırgan en fazla `2.880` Coin-Lock anahtarı sokabilir; bunun için en az `100` blok olgunlaşmış $2.880 \times 250 = 720.000\text{ KRISTA}$ teminat kilitlemek zorundadır.*
2. *(Açık Giriş Havuz Tavanı ve Uyarlanabilir Maliyet Sıçraması)* *Eşzamanlı etkin Açık Giriş kimlikleri kesin olarak $\min(240\text{ kira bloğu} \times 1,\; \texttt{MAX\_ZEROCOIN\_BOOTSTRAP\_MINERS\_FAIRNESS}) = 150$ anahtarla sınırlıdır. Uyarlanabilir `HashX11KVS` eğrisi altında boş bir havuzu `150` anahtarla doldurmanın beklenen toplam iş yükü:*
   $$W_{\text{fill}} = 15 \cdot 2^{15} + 20 \cdot 2^{16} + 35 \cdot 2^{17} + 40 \cdot 2^{18} + 40 \cdot 2^{19} = 37.847.040 \;\;(\approx 3{,}78 \times 10^7\text{ HashX11KVS})$$
   *ve `150` anahtar doygunluğunu (`110+` etkin anahtar) her `240` blokluk (`~2` saatlik) kira penceresinde sürdürmenin beklenen sürekli maliyeti $150 \cdot 2^{19} = 78.643.200$ ($\approx 7{,}86 \times 10^7$) `HashX11KVS` değerlendirmesidir.*
3. *(Kulvarlar Arası Aç-Bırakmama)* *Blok içi sayaçlar `(CoinLockCount, ZeroCoinCount)` değerlerini bağımsız (`<= 1`) saydığından, Açık Giriş kanalını doldurmak Coin-Lock blok kabul kapasitesinin `%0`'ını tüketir.*

*İspat Taslağı.* Sav (1), `ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1` ile `nRegPeriod = 2880` çarpımından ve `MINER_REGISTRATION_LOCK_AMOUNT = 250 * COIN` şartından elde edilir. Sav (2), `GetZeroCoinRegPeriod(H) = 240`, `MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150` ve `GetAdaptivePoWExtraBits` basamak genişliklerinin ($15, 20, 35, 40, 40$) beklenen `HashX11KVS` maliyetleri olan $2^{15}, 2^{16}, 2^{17}, 2^{18}, 2^{19}$ ile çarpımından doğrudan çıkar (`15*32768 + 20*65536 + 35*131072 + 40*262144 + 40*524288 = 37,847,040`; doygunlukta $150 \cdot 524,288 = 78,643,200$). Sav (3), `CheckBlock` içinde `nZeroCoinPoWTxCount > 1` ve `nCoinLockTxCount > ADAM_MAX_COIN_LOCK_TX_PER_BLOCK` sayaçlarının ayrık denetlenmesinden kaynaklanır. $\blacksquare$

**Teorem 3 (UTXO Bölme Direnci ve Uyarlanabilir Koordinatör/PoBLS Anahtar-Öğütme Bağışıklığı).** *`ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100` ve `ADAM_VRF_KEY_MATURITY = 100` sabitleri altında: (i) taze bir UTXO'ya sahip bir balina `1 -> k` UTXO bölmesiyle `< 100` blok (`~50` dk Mainnet) içinde Coin-Lock kimliği çoğaltamaz; ve (ii) $H - 1$ bloğunda `Seed_H` değerini gözlemleyen hiçbir saldırgan, $H - 1$ bloğunda veya mempool'da yeni bir anahtar kaydederek $H$ yüksekliğindeki MN Koordinatör seçimini veya olgun PoBLS yedek önceliğini anında yönlendiremez.*

*İspat Taslağı.* $H_0$ bloğunda bölünen her alt UTXO `coin.nHeight = H_0` alır ve sonraki `99` blok boyunca hem mempool (`AcceptToMemoryPoolWorker`) hem `ConnectBlock` içindeki `H - H_0 >= 100` denetiminde `"bad-txns-coinlock-input-immature"` ile reddedilir (**i**). Koordinatör çekilişi (`SelectAdamNodes`, `src/adam/adam_election.cpp`) aktif MN'ler arasında (`maturedMns`) ve `0`-MN soğuk başlangıç/PoBLS mesafe sıralamasında (`RankValidatorsByPoBLSDistance`) `(currentRefHeight + 1) - registrationHeight >= 100` şartını arar; ayrıca Aktif MN mevcutken Madenci havuzu birincil Koordinatör çekilişine hiç katılmaz (**ii**). $\blacksquare$

**Tablo 3.** *KTIP-0016 Üç Katmanının Anti-Sybil Konsensüs Limitleri, Pencereler ve Olgunluk Sabitleri.*

| Konsensüs Parametresi | Masternode (`4.200 KRISTA`) | Coin-Lock (`250 KRISTA`) | Açık Giriş (`0 KRISTA`) |
| :--- | :---: | :---: | :---: |
| **Kayıt Mekanizması & Çıktı/Tx** | KTDIP3 `ProRegTx` (`protx`) | `1` çıktı/tx, **`1`** tx/blok (`ADAM_MAX_COIN_LOCK_TX_PER_BLOCK`) | `1` (`0x01:0`, `nValue=0`), **`1`** tx/blok, **`16`** / mempool (`MAX_MEMPOOL_ZEROCOIN_REGS`) |
| **Girdi UTXO Onay Derinliği** | `4.200 KRISTA` harcanmamış teminat | **`100`** onay (`ADAM_COIN_LOCK_MIN_INPUT_DEPTH`) | `N/A` (`0x01:0` istisnası) |
| **Challenge Tazelik Penceresi** | `N/A` | `N/A` | Zincirde **`20`** blok (`V3`), mempool `18` blok |
| **Etkin Kira TTL (`Main` / `Test-Reg Model D`)** | Süresiz (PoSe banına dek; canlandırma soğuma `120`/`12` blok) | `2.880` (`~24s`) / `100` (`+20` tampon) | **`240`** (`~2s`) / `50` (`+20` tampon) |
| **Havuz Tavanı & Cüzdan Sınırı** | Sınırsız (ağ teminatına bağlı) | Sınırsız havuz / **`1`** aktif koltuk/cüzdan | **`150`** en yeni anahtar / **`1`** aktif koltuk/cüzdan |
| **Koordinatör & PoBLS Olgunluğu** | **`100`** blok (`ADAM_VRF_KEY_MATURITY`); tekdüze MN Koordinatörü | `0` MN-dışı Koord. ağırlığı (MN varken); PoBLS `100` blok | `0` Koordinatör VRF ağırlığı |

---

## 4. 10 Koltuklu (`5 + 5`) Kota-İzoleli Madenci Komitesi, Çift Yönlü Taşma ve BFT LLMQ Ayrımı

### 4.1 Deterministik Seçim (`SelectAdamNodes` ve `ElectDualTrackValidators`)

`UPGRADE_MODELD` (Mainnet, Testnet ve Regtest üzerinde Blok `200`) etkinleştiğinde `SelectAdamNodes` (`src/adam/adam_election.cpp`), önceki karma `15`-koltuklu (`8 + 2 + 3 + 2`) düzenin yerine kesin rol ayrımını uygular:

1. **Masternode Dışlaması ve MN PoBLS Koordinatörü:** `SelectAdamNodes`, `GetAdamMinerPool` çıktısından `masternodeKeys` kümesini çıkararak salt MN-dışı `minerPool` oluşturur (ve **`nAdamQuorumResilienceHeight = 16600`** Mainnet / `1` Testnet-Regtest itibarıyla `GetAdamMinerPoolSnapshot` pasif/PoSe-yasaklı MN sahip anahtarlarını `allRegisteredMnOwnerKeys` üzerinden madenci havuzundan dışlar). Aktif MN'ler mevcutsa (`!masternodeKeys.empty()`), birincil Koordinatör olgun Aktif MN'ler (`maturedMns`, yoksa `allMns`) arasından
   $$\text{idx}_{\text{coord}} = \text{SHA256D}(\text{adamSeed} \parallel \texttt{"ADAM\_MN\_COORD\_V6"}) \bmod |\text{drawMns}|$$
   ile **eşit olasılıkla** seçilir. `45` saniye (`FALLBACK_COORDINATOR_TIMEOUT_SECS`) sonunda devir açıldığında `GetAdamFallbackCoordinatorCandidates`, `>= 2` Aktif MN varsa yalnızca birincil hariç Aktif MN'lerden (`30 sn` slotlarla `RankValidatorsByPoBLSDistance` XOR mesafesine göre sıralı) yedek Koordinatör aday listesi üretir.
2. **10 Koltuklu Çift Yönlü Madenci Komitesi (`ElectDualTrackValidators`):** `minerPool` adayları $\text{SHA256D}(\text{Seed}_H \parallel \text{PubKey}_i)$ ile sıralanır ve **`5` Coin-Lock (`250 KRISTA`) + `5` Açık Giriş (`0 KRISTA`)** kotalarına ayrılır; boş kalan koltuklar karşı kulvardan **çift yönlü taşma** ile `ADAM_MODELD_MINERS_COUNT = 10` sınırına kadar doldurulur (Algoritma 2).

```text
Algoritma 2: Rol-Ayrıştırılmış 10 Koltuklu (5 + 5) Çift Yönlü Seçim (SelectAdamNodes & ElectDualTrackValidators)
Girdi : hashAdamSeed, minerPool (= pool \ masternodeKeys), masternodeKeys, coinLockKeys,
        vrfMaturedKeys, minCount = 10, nCoinLockQuota = 5, nFreeQuota = 5, threshold = 5 (Test: 3)
Çıktı : coordinatorOut, vSelectedMinersOut (boyut <= 10), vStandbyMinersOut

1.  Eğer |minerPool| < threshold ise false döndür.
2.  Koordinatör Seçimi:
      Eğer !masternodeKeys.empty() ise:
        drawMns <- (!maturedMns.empty() ? maturedMns : allMns)
        coordinatorOut <- drawMns[ SHA256D(hashAdamSeed || "ADAM_MN_COORD_V6") mod |drawMns| ]
      Aksi hâlde (0 MN soğuk başlangıç):
        rankedMiners arasından sırasıyla (olgun CL -> herhangi CL -> bootstrap -> ilk madenci) seç.
3.  minerPool listesini SHA256D(hashAdamSeed || key) sırasıyla iki ayrık vektöre böl:
      vCoinLockRanked (250 KRISTA), vFreeRanked (0 KRISTA Free Entry / Bootstrap)
4.  Birincil kotaları al (electCount = min(10, |minerPool|)):
      nTakeCL   <- min(|vCoinLockRanked|, min(5, electCount))
      nTakeFree <- min(|vFreeRanked|, min(5, electCount - nTakeCL))
5.  Çift Yönlü Taşma (nRem = electCount - (nTakeCL + nTakeFree) > 0 ise):
      a. Fazla vCoinLockRanked içinden min(nRem, |vCoinLockRanked| - nTakeCL) koltuk ekle
      b. Kalan nRem > 0 ise fazla vFreeRanked içinden min(nRem, |vFreeRanked| - nTakeFree) koltuk ekle
6.  Seçilenleri SHA256D(hashAdamSeed || key) ile sıralayıp vSelectedMinersOut olarak yayınla;
    seçilmeyen CL ve Free adaylarını aynı kulvar-içi yedek ikamesi için vStandbyMinersOut olarak döndür.
```

`src/adam.h`, `src/consensus/params.h` ve `src/chainparams.cpp` içinde derleme ve çalışma zamanı değişmezleri kilitlenir:
- `ADAM_MODELD_COIN_LOCK_TRACK_QUOTA (5) + ADAM_MODELD_FREE_TRACK_QUOTA (5) == ADAM_MODELD_MINERS_COUNT (10)`
- `nAdamThresholdModelD <= ADAM_MODELD_MINERS_COUNT` (`5 <= 10` Mainnet/Regtest; `3 <= 10` Testnet)
- `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3` (`120 sn` ardından her `60 sn`'de `1` adım gevşeme; `60 sn` ardından her `30 sn`'de aynı kulvar yedek ikamesi: `ResolveAdamCommitteeForTime` / `ValidateAdamCommitteeForTime`). **`nAdamEmergencyLivenessHeight = 12165`** Mainnet (`1` Testnet/Regtest) ve **`EMERGENCY_LIVENESS_TIMEOUT_SECS = 300`** (`src/consensus/adam_state_machine.h`) itibarıyla `GetAdamEffectiveThreshold` (`src/consensus/params.h`) eşiği `3` altından `0`'a kadar gevşetir (`300s -> 2`, `360s -> 1`, `420s+ -> 0`) ve etkin MN Koordinatörü bulunduğunda `SelectAdamNodes` `< 3` (`0`'a kadar) MN-dışı madenciye izin verir.

### 4.2 Dinamik BFT LLMQ Kesinliği (`5 -> 9 -> 11 -> 15`), `< 5` MN Bootstrap Tavanı ve `16600` Devir Dayanıklılığı

Madencilerden ayrılmış Masternode katmanı, `GetTargetQuorumSize` (`src/llmq.cpp`) uyarınca zincir üzerindeki doğrulanmış Aktif MN sayısına ($N_{\text{MN}}$) göre dinamik ölçeklenen BLS12-381 LLMQ komiteleri kurar:

$$N_{\text{LLMQ}}(N_{\text{MN}}) = \begin{cases} 5, & N_{\text{MN}} < 25 \\ 9, & 25 \le N_{\text{MN}} < 50 \\ 11, & 50 \le N_{\text{MN}} < 100 \\ 15, & N_{\text{MN}} \ge 100 \end{cases}, \qquad T_{\text{BFT}}(N) = \left\lfloor \frac{2N}{3} \right\rfloor + 1 \in \{4, 7, 8, 11\}$$

Ağ henüz olgunlaşmamışken ($N_{\text{MN}} < 5$), `ElectQuorumMembers` (`src/llmq.cpp`) mevcut `1..4` doğrulanmış Aktif MN'nin tamamını kesin olarak yeter sayıya alır ve yalnızca boş kalan yuvaları doldururken Coin-Lock yedek üyelerini **`LLMQ_FALLBACK_COIN_LOCK_CAP = 2`** ile sınırlandırıp kalanları Bootstrap/Açık Giriş ve sonrasında taşma Coin-Lock adaylarıyla tamamlar. Ayrıca **`nAdamQuorumResilienceHeight = 16600`** Mainnet (`1` Testnet/Regtest) itibarıyla epok ortası MN devirlerinde anlık görüntüde sağ kalan geçerli MN sayısı `< 5` altına düşerse `ElectQuorumMembers` deterministik olarak o an geçerli MN'lerden `fallbackMns` takviyesi yapar.

**Teorem 4 (Rol Ayrımı Değişmezliği, BFT LLMQ Kesinliği ve 10 Koltuklu Komite Canlılığı).** *KTIP-0016 Model D altında:*
1. *(Mutlak Rol Ayrımı)* *Her blok yüksekliği $H \ge 200$ için `masternodeKeys` $\cap$ `vAdamMiners` $= \emptyset$ (ve `nAdamQuorumResilienceHeight = 16600` itibarıyla pasif/PoSe-yasaklı MN sahip anahtarları da `GetAdamMinerPoolSnapshot` içinde dışlanır) ve $|v_{\text{Selected}}| \le 10$ değişmezi sağlanır.*
2. *(BFT LLMQ Güvenliği)* *$N_{\text{MN}} \ge 5$ olan tüm ağ ölçeklerinde, imza eşiği $T_{\text{BFT}}(N) = \lfloor 2N/3 \rfloor + 1$ kuralı $f < N/3$ Bizans hatalı MN'ye karşı çifte-kesinlik (equivocation) imkânsızlığını korur; $N_{\text{MN}} < 5$ bootstrap aşamasında ise `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` birincil olarak tek bir düşük teminatlı kümenin LLMQ yuvalarını boğmasını önler (`16600+` yüksekliğinde epok içi devirlerde sağ kalan `< 5` ise geçerli MN'lerle deterministik tamamlanır).*
3. *(Madenci Komitesi Canlılığı)* *`minerPool` en az $T_0 = 5$ (Testnet `3`) madenci içerdiğinde çift yönlü taşma ile komite kurulur; kısmi çevrimdışılıkta `60 sn` sonra aynı kulvar yedek ikamesi (`30 sn`/slot), `120 sn` sonra `5 -> 4 -> 3` (`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`) ve `nAdamEmergencyLivenessHeight = 12165` sonrasında `300 sn` acil canlılıkta `2 -> 1 -> 0` gevşemesi blok ilerleyişini sürdürür.*

*İspat Taslağı.* `SelectAdamNodes`, `minerPool` inşa ederken `if (!masternodeKeys.count(k))` filtresini doğrudan uygular ve `ElectDualTrackValidators` girdisine yalnızca `minerPool` aktarır (`GetAdamMinerPoolSnapshot` ise `16600+`'da `allRegisteredMnOwnerKeys` kümesini dışlar) (**1**). `GetQuorumThreshold(N)` her $N \in \{5, 9, 11, 15\}$ için $2 \cdot (\lfloor 2N/3 \rfloor + 1) > N + f$ ($f \le \lfloor (N-1)/3 \rfloor$) kesişim güvencesi verir ve `ElectQuorumMembers` `nVerifiedOnChainMNs < 5` durumunda tüm MN'leri önce ekleyip `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` tavanını uygular, `16600+` üzerinde ise anlık görüntüde `< 5` sağ kalan varsa `fallbackMns` takviyesi yapar (**2**). `GetAdamEffectiveThreshold` `nTimeElapsed >= 120` sonrasında her `60 sn`'de eşiği `1` düşürerek `3` tabanına, `nAdamEmergencyLivenessHeight = 12165` sonrasında `nTimeElapsed >= 300` olduğunda ise `2/1/0` düzeyine (`SelectAdamNodes` etkin MN Koordinatörü varken `< 3` madenci kabul ederek) indirdiğinden ağır çevrimdışılıkta dahi zincir kilitlenmez (**3**). $\blacksquare$

**Teorem 5 (İki Yönlü Kota Koruması, Çift Yönlü Taşma ve Kalıcı `0 KRISTA` Erişilebilirliği).** *Aktif havuz boyutları ne olursa olsun:*
1. *(Sıfır Kulvar Dışlaması)* *`250 KRISTA` Coin-Lock kayıtlarını keyfi artırmak ($n_{\text{CL}} \to \infty$) Açık Giriş adayları mevcutken `5` Açık Giriş koltuğunu daraltamaz; tersine Açık Giriş havuzunun 150 tavana dolması da Coin-Lock adayları mevcutken `5` Coin-Lock koltuğunu azaltamaz.*
2. *(Çift Yönlü Taşma ve Eşit Madenci Payı)* *Kulvarlardan biri kotasını dolduramazsa boş koltuklar karşı kulvara taşarak `10` koltuğa tamamlanır; çözülen her koltuk kulvardan bağımsız olarak madenci havuzunun eşit $1/10$'unu (`%3,50` net) kazanır.*

*İspat Taslağı.* Algoritma 2 adım 4'te `nTakeCL <= 5` ve `nTakeFree <= 5` birbirinden bağımsız kesilir (`5 + 5 = 10` olduğundan `electCount = 10` durumunda `electCount - nTakeCL >= 5` daima sağlanır). Dolayısıyla her iki kulvarda da yeterli aday varsa kesin `5` CL ve `5` Free seçilir (**1**). Adım 5 yalnızca `nTakeCL + nTakeFree < electCount` olduğunda tetiklenir ve sırasıyla kalan Coin-Lock veya kalan Free adaylarıyla boşluğu doldurur; `ComputeModelDValidatorSeatPayments` (`src/masternode-payments.cpp`) ise `%35` net ödülü `nCommitteeSlots` üzerinden eşit böler (**2**). $\blacksquare$

**Tablo 4.** *KTIP-0016 Üç Katmanlı Rol, Kota, Taşma ve Net Ödül Payları (`v2.6.0.0`, `%93` Net Havuz).*

| Rol / Kulvar | Kilit Teminatı | Rol Kapsamı (`v2.6.0.0`) | Komite Kotası / Ölçeği | Taşma Kuralı | Net Blok Payı (`%93` $R$) |
| :--- | :---: | :--- | :---: | :---: | :---: |
| **Masternode (KTDIP3)** | `4.200 KRISTA` | LLMQ + Pasif MN + PoBLS Koordinatörü *(ADAM madenci komitesi dışı)* | Dinamik LLMQ `5 -> 9 -> 11 -> 15` + `1` Pasif MN + `1` Koord. | PoBLS `>= 2` MN yedek devri (`45 sn`, `800 ms` PoS ihale) | **`%45,00`** (`%35` [`M < 25` rampa] LLMQ + `%10` Pasif MN), artı PoS `%3` Koord. |
| **Madenci Kulvarı 1: `Coin-Lock`** | `250 KRISTA` CLTV | İşbirlikçi ADAM bulmaca çözümü (`17` algo / `4.080` V12 perm.) | **`5` ayrılmış koltuk** | `Free Entry` ile çift yönlü taşma (`<= 10`) | **`%17,50`** (`5 x %3,50` = `0,55335000 KRISTA`/koltuk + rampa artanı) |
| **Madenci Kulvarı 2: `Açık Giriş`** | `0 KRISTA` (`HashX11KVS`) | Kalıcı izinsiz ADAM bulmaca çözümü (Blok `1+` açık) | **`5` kalıcı koltuk** (150 tavan) | `Coin-Lock` ile çift yönlü taşma (`<= 10`) | **`%17,50`** (`5 x %3,50` = `0,55335000 KRISTA`/koltuk + rampa artanı) |
| **Blok Üreticisi (PoW / PoS)** | Madencilik veya PoS/PoL (`1x–3x`) | Blok inşası ve zincir uzatımı (`v2.6.0.0` En İyi Çekirdek `v12`) | Blok başına `1` üretici | `N/A` | **`%20,00` + `%100` tx ücretleri** *(PoS `#602+`: `%17` Staker + `%3` MN Koord.)* |

---

## 5. İktisadi Denge (`45 / 35 / 20`), KTIP-0015 `rewarddb` ve On-Chain PoSe Analizi

### 5.1 KTIP-0016 Model D (`45 / 35 / 20`) Blok Ödülü ve KTIP-0015 `rewarddb` Denklemleri

Dönem $p \ge 0$'da ($259.200$ blokluk her dönemde $\%-2{,}15$ azalım; $p = 0$ için brüt blok ödülü $R_{\text{gross}}^{(0)} = 17{,}00\text{ KRISTA} = 1.700.000.000\text{ sat}$, günde $2.880$ blok) `EvaluateBlockModelDSplits` (`src/masternode-payments.cpp`) önce `240` blokluk durumsuz epok Temel Hazinesi için `%7` pay ayırır ($T_{\text{base}} = \lfloor 7 \cdot R_{\text{gross}} / 100 \rfloor$; Dönem 0'da $1{,}19000000\text{ KRISTA}$/blok). Kalan $\%93$'lük net havuz $R_{\text{net}} = R_{\text{gross}} - T_{\text{base}}$ (Dönem 0'da $15{,}81000000\text{ KRISTA} = 1.581.000.000\text{ sat}$) tam sayı `CAmount` aritmetiğiyle şu şekilde bölünür:

$$\begin{aligned}
S_{\text{PassiveMN}} &= \left\lfloor \frac{10 \cdot R_{\text{net}}}{100} \right\rfloor = 1{,}58100000\text{ KRISTA/blok} \quad (4.553{,}28\text{ KRISTA/gün}) \;\longrightarrow\; \texttt{rewarddb} \\
S_{\text{LLMQ}} &= \left\lfloor \frac{35 \cdot R_{\text{net}}}{100} \right\rfloor = 5{,}53350000\text{ KRISTA/blok} \quad (15.936{,}48\text{ KRISTA/gün}) \;\longrightarrow\; \texttt{rewarddb}\;\left(\frac{35\%}{N}\text{ / "KTLQ" imzacısı}\right) \\
S_{\text{ADAM}} &= \left\lfloor \frac{35 \cdot R_{\text{net}}}{100} \right\rfloor = 5{,}53350000\text{ KRISTA/blok} \quad (15.936{,}48\text{ KRISTA/gün}) \;\longrightarrow\; \texttt{rewarddb}\;\left(0{,}55335000\text{ / çözülen koltuk}\right) \\
S_{\text{Producer}} &= R_{\text{net}} - S_{\text{PassiveMN}} - S_{\text{LLMQ}} - S_{\text{ADAM}} = 3{,}16200000\text{ KRISTA/blok} + \text{Fees} \quad (9.106{,}56\text{ KRISTA/gün})
\end{aligned}$$

Blok üreticisi payı konsensüs tipine göre ayrışır:
- **PoW Bloğu:** Üretici $\%20{,}00$ ($3{,}16200000\text{ KRISTA}$ + $\%100$ işlem ücretleri) payını `vout[0]` içinde anında alır (kendi eşleşen `rewarddb` ödemesiyle katlanır).
- **PoS/PoL (`1x–3x`) Bloğu (`#602+` Mainnet):** Staker $\%17{,}00$ ($2{,}68770000\text{ KRISTA}$ + $\%100$ işlem ücretleri) coinstake çıktısında anında alırken, bloğu imzalayan PoBLS Koordinatörü $S_{\text{Coord}}^{\text{PoS}} = \lfloor 3 \cdot R_{\text{net}} / 100 \rfloor = 0{,}47430000\text{ KRISTA}$ payını `rewarddb` üzerinden biriktirir (`M < 25` erken-MN aşamasında kullanılmayan LLMQ payı `1:1` ADAM havuzuna eklenir).

Bununla birlikte `KTIP-0016`, hem imzalanmamış LLMQ yuvalarından hem de çözülmemiş ADAM madenci koltuklarından kalan sahipsiz payları $U = (S_{\text{LLMQ}} - S_{\text{LLMQ}}^{\text{paid}}) + (S_{\text{ADAM}} - S_{\text{ADAM}}^{\text{paid}})$ iki eşit parçaya böler: **%50 anında `OP_RETURN <"KTBRN">` sıfır-UTXO yakımı** ve **%50 `rewarddb` üzerinden Birikmiş Hazine**.

**KTIP-0015 `rewarddb` Parametreleri (`nHeight >= 1`):** Tüm gecikmeli dağıtımlar deterministik 1-blok gecikmeli FIFO kuyruğuyla `rewarddb` içinde biriktirilir (`src/evo/rewardledger.cpp`, `src/chainparams.cpp`):
- Ödeme eşiği: $\Theta_{\text{flush}} = \max\!\left(0{,}01\text{ KRISTA},\; \lfloor R_{\text{gross}} \cdot 21 / 85 \rfloor\right) = 4{,}20000000\text{ KRISTA}$ (Dönem 0).
- Hareketsizlik ödemesi: `2.880` blok (`24` saat Mainnet) işlem görmeyen ve bakiyesi $\ge 0{,}0001\text{ KRISTA}$ (`10.000 sat`) olan hesaplar ödenir.
- Toz yakım budaması: `259.200` blok (`90` gün) sonunda `< 0,0001 KRISTA` kalan alt-toz bakiyeler yakılarak budanır.
- Blok içi çıktı limiti: blok başına en fazla `16` ödeme çıktısı (`nRewardMaxFlushesPerBlock = 16`).

### 5.2 On-Chain PoSe Puanlama Modeli (`-5 / +5 / 0`)

Masternode'ların `vAdamMiners` dışına çıkarılmasıyla birlikte `src/evo/deterministicmns.cpp` içindeki zincir-üstü PoSe mekanizması yalnızca iki doğrulanabilir MN yükümlülüğünü ölçer:
1. **İyileşme (`-5` PoSe):** Bir önceki bloğu imzaladığı `"KTLQ"` makbuzuyla doğrulanan her LLMQ imzacısı (`vVerifiedLlmqSigners`) ve mevcut bloğu başarıyla imzalayan Koordinatör (`signingCoordKey`) `nPoSePenalty` puanında **`-5` iyileşme** (`std::max(0, nPoSePenalty - 5)`) alır.
2. **Ceza (`+5` PoSe):** Yalnızca zincir üstünde yedek Koordinatör tarafından ikame edildiği kanıtlanan kaçırılmış birincil Koordinatör (`missedPrimaryCoordKey`) **`+5` ceza** alır (`POSE_MAX_PENALTY` eşiğine ulaşıldığında yasaklanır; `nPoseReviveCooldownBlocks = 120` Mainnet, `12` Testnet/Regtest).
3. **Sıfır Haksız Ceza (`0` PoSe):** LLMQ imza paylaşımına katılmayan üyelere **`0` PoSe cezası** uygulanır (yalnızca `%35 / N` imzacı payından yoksun kalırlar); MN'ler artık `vAdamMiners` içinde olmadığından madenci komitesi yedek değişimlerinden de hiç etkilenmezler.

**Teorem 6 (KTIP-0016 Arz Korunumu, `rewarddb` Sınırlılığı ve PoSe Teşvik Uyumluluğu).** *Her geçerli Model D bloğu ($H \ge 200$) için:*
1. *(Tam Arz Korunumu)* *Brüt blok ödülü $R_{\text{gross}}$ ve toplam işlem ücretleri $F$; Temel Hazine ($T_{\text{base}}$), anında Üretici/Staker ödemeleri, `rewarddb` alacak kayıtları ($S_{\text{PassiveMN}}, S_{\text{LLMQ}}^{\text{paid}}, S_{\text{ADAM}}^{\text{paid}}, S_{\text{Coord}}^{\text{PoS}}, U/2$) ve `OP_RETURN <"KTBRN">` yakımı ($U/2$) arasında `CAmount` satoshi düzeyinde artıksız korunur ve blok içi coinbase/coinstake çıkış şişmesi $\le 16$ ödeme ile sınırlanır.*
2. *(PoSe Teşvik Uyumluluğu ve Cezasız LLMQ)* *Rasyonel bir Masternode operatörü için en yüksek beklenen getiri ve en düşük PoSe riski stratejisi, seçildiği her LLMQ turunda `"KTLQ"` paylaşımı imzalamak ve birincil Koordinatör olarak atandığında `45 sn` penceresi dolmadan blok başlığını imzalamaktır.*

*İspat Taslağı.* `EvaluateBlockModelDSplits`, her alt kalemi `R_net = R_gross - T_base` üzerinden türetip arta kalan kesirleri üreticiye veya `50/50` yakım/hazine bölüşümüne (`nUnclaimedPartSplit`) aktarır; `rewarddb` ise `nRewardMaxFlushesPerBlock = 16` ve `4,20000000 KRISTA` birikim eşiğiyle UTXO seti çoğalmasını sınırlar (**1**). İkinci savda, LLMQ üyesinin imza atması kendisine doğrudan $0{,}35 \cdot R_{\text{net}} / N$ (ör. $N=15$ iken blok başına $0{,}3689\text{ KRISTA}$) kazandırırken aynı anda `-5` PoSe iyileşmesi sağlar; imzalamaması `0` PoSe cezası doğursa da bu gelirden mahrum kalmasına yol açar. Birincil Koordinatör olarak sessiz kalmak ise `45 sn` sonrası yedek devri tetiklendiğinde `+5` PoSe cezası ve PoS bloklarında `%3` Koordinatör ödülü kaybı getirdiğinden dürüst ve zamanında katılım baskın stratejidir (**2**). $\blacksquare$

---

## 6. Kalıcı Önbellek (`adamregcache_v5`), Cüzdan Otomasyonu (`AutoRegisterMiner`) ve Qt Miner Hub

### 6.1 Soğuk Başlangıç İndeksi (`adamregcache_v5`) ve Bekçi `0x01:0` Güvenliği

Soğuk yeniden başlatmada etkin `Coin-Lock` ve `Açık Giriş` kayıtları ile BLS sabitlerini yeniden kurmak için diskten binlerce bloğu taramak açılış süresini ve `getadamminers` / `getadammininginfo` sorgularını yavaşlatırdı. KristaTech bunu LevelDB üzerinde tutulan **`adamregcache_v5`** (`src/txdb.h`, `src/adam/adam_registration.cpp`) deposu ve çatal-farkında `PinnedBLSEntry` (`MakeActiveChainPinPredicate`, `src/adam/adam_cache.cpp`) ile çözer; böylece yetim çatallarda kalan bloklar kazanan zincirdeki anahtarların BLS bağını kalıcı biçimde kilitlemez.

Sıfır bakiyeli Açık Giriş `0x01:0` çıktıları için `CheckTransaction` (`src/consensus/tx_verify.cpp`) ve `wallet.dat` çift yönlü güvenlik sağlar: konsensüs yalnızca tekil `0x01:0` girdili, tek `nValue == 0` çıktılı geçerli `IsZeroCoinPoWTransaction` betiklerine muafiyet tanır; cüzdan ise `0x01:0` girdisini çakışmasız bekçi girdi olarak işler ve işlemi kesinlikle mempool kabulü sonrasında kalıcılaştırır.

### 6.2 Otomatik Cüzdan Durum Makinesi (`AutoRegisterMiner`) ve Qt Miner Hub

Madencilik etkinleştirildiğinde (`setgenerate true` veya `gen=1`), `BitcoinMiner` arka plan kaydını yalnızca `!amnodeman.GetActiveMasternodesCopy().empty()` ile kapılar (MN çalıştırmayan düğümleri engellemez) ve `AutoRegisterMiner` (`src/miner_autoreg.cpp`) Algoritma 3'ü yürütür:

```text
Algoritma 3: Otomatik 2-Kulvarlı Kayıt ve Terfi Motoru (AutoRegisterMiner)
Girdi : Düğüm IBD/masternodeSync durumu, cüzdan kilit durumu, GetAdamMinerPoolDetailed(H),
        olgun bakiyeler (>= 100 onay), mempool/onaysız kayıtlar, nLastRegSendHeight
Çıktı : Otomatik kayıt yayını (Coin-Lock 250 veya Free Entry 0) veya sessiz dönüş

1.  Bekle: Regtest dışında IsInitialBlockDownload() || (IsModelDActive(H+1) && !masternodeSync.IsSynced())
    Veya (H - nLastRegSendHeight < 50) ise dön  // Spam freni
2.  Cüzdanın aktif & bekleyen kayıtlarını tara:
      - Cüzdanda aktif `masternode` varsa veya kalan süresi Mainnet > 240 blok (Model D sonrası Test/Reg > 15 blok)
        olan aktif `coin_lock` koltuğu varsa sessizce dön.
      - Cüzdanda yalnızca fonsuz (`zerocoin_pow` / `bootstrap`) koltuk varsa ve olgun (>= 100 onay) bakiye
        `>= 250,01 KRISTA` (ve `IsModelDActive(H)`) seviyesine ulaşmışsa `0 -> 250 KRISTA` terfisini başlat;
        aksi hâlde mevcut fonsuz koltuk yenileme penceresi dışındaysa sessizce dön.
3.  Cüzdan kilidini kontrol et; `DeriveBLSFromCKey` ile deterministik `minerBlsKey` + `SignPoP` üret.
4.  Kulvar seçimi (mempool ve aktif havuzdaki diğer `coin_lock` sayısı < 5 veya kendi yenilemesi, artı çakışma önleyici `IsCoinLockStaggerTurn`):
      a. [Otomatik Coin-Lock (250 KRISTA)]:
         IsModelDActive(H) [H >= 200] VE (kendi yenilemesi VEYA (aktif+bekleyen diğer CL < 5 VE IsCoinLockStaggerTurn(H, pubkey))) VE
         B_mature >= 250,01 KRISTA ise:
           `CCoinControl` ile >= 100 onaylı UTXO seç, `250 KRISTA` Coin-Lock gönder (kilit = H + 2.900)
           // Süresi dolmuş onaysız öz-gönderim TX_ADAM_COINLOCK işlemleri
           // CWallet::SweepExpiredCoinLockRegistrations (src/wallet/wallet.cpp) ile otomatik terk edilir
      b. [Otomatik Açık Giriş Sıfır-Coin PoW (0 KRISTA)]:
         Aksi hâlde mempool'da `zeroCoinSentinel` (ve ağ sınırı < 16) yoksa:
           `GetAdaptiveZeroCoinPoWLimit` (15..19 bit Mainnet) ve `BuildZeroCoinRegistrationHeaderPrefix`
           ("KRZC" ... "SYBILV4") ile `SolveMinerRegistrationPoW` çöz (12 blok kaymada challenge yenile)
           `0x01:0` girdili `0 KRISTA` Açık Giriş kaydını yayınla (kilit = H + GetZeroCoinRegPeriod + 20)
```

**Teorem 7 (Bekçi `0x01:0` Çakışmasızlık Sağlamlığı, `adamregcache_v5` ve Reorg Tutarlılığı).** *Düğüm yeniden başlatmaları, zincir yeniden düzenlemeleri ve otomatik `0 -> 250 KRISTA` terfileri boyunca:*
1. *(Sıfır Sahte Çakışma ve İzole Cüzdan Kotaları)* *`0x01:0` girdisine `wallet.dat` içinde çakışmasız bekçi girdi muamelesi yapılması harcanabilir UTXO bozulmasını imkânsız kılar ve sınırsız `4.200 KRISTA` Masternode yanında cüzdan başına en fazla `1` aktif Açık Giriş (`0 KRISTA`) ile `1` etkin `250 KRISTA` Coin-Lock koltuğunu kesin izole eder.*
2. *(Reorg ve Soğuk-Başlangıç Eşdeğerliği)* *`PinnedBLSEntry` sabitleri `MakeActiveChainPinPredicate` ile doğrulanan aktif zincir `blockHash` kayıtlarına bağladığından ve `adamregcache_v5` (`vRecentBlockRegs`, `vBootstrapBlockKeys`) blok düzeyi çıkarımları indekslediğinden, kopan çatallar dürüst anahtarları kilitlemez ve soğuk başlangıç sorguları doğrusal blok taramasıyla özdeş havuzu milisaniyede kurar.*

*İspat Taslağı.* Açık Giriş işlemleri yalnızca `0x01:0` sanal girdisini harcadığından cüzdandaki harcanabilir UTXO'lar hiçbir zaman kilitlenmez; `AutoRegisterMiner` ve `registerminer` ise aktif `coin_lock` ve `zerocoin_pow` kayıtlarını ayrı ayrı kontrol ederek en fazla birer aktif koltuk açar (**1**). `InitializeAdamMinerRegCache`, kayıtlı `cachedState.hashBestBlock` değerinin `chainActive.Contains(...)` üzerinde olduğunu doğruladıktan sonra yalnızca `nCachedHeight + 1 .. nTipHeight` fark bloklarını okur; `MakeActiveChainPinPredicate(pindexPrev)` ise aktif zincirde olmayan yan dal sabitlerini dinamik olarak yoksayar (**2**). $\blacksquare$

**Tablo 5.** *Operasyonel Arayüz Özeti: JSON-RPC, Otomatik Cüzdan Motoru ve Qt Miner Hub (`v2.6.0.0`).*

| Arayüz Katmanı | Sunulan Giriş Noktası / Özellik | Yetenekler ve Güvenceler |
| :--- | :--- | :--- |
| **JSON-RPC Komutları** | `registerminer "lock\|pow" [target] [addr_or_pk]`<br>`getadamminers`<br>`getadammininginfo`<br>`-adamminerseed` *(Yalnız Regtest)* | BLS+PoP türetir, `>= 100`-onaylı UTXO seçer, IBD/mükerrer kaydı ve eski PoW-Lock'u reddeder; `adamregcache_v5` sorgusu; `pool_cap: 150`, `active_mns`, `llmq_ramp_target_mns: 25`, `llmq_effective_pct`, `adam_effective_pct` & kulvar ROI telemetrisi; `-regtest` üzerinde `20` deterministik anahtar |
| **`AutoRegisterMiner`** | `setgenerate` / `gen=1` arka plan motoru (`src/miner_autoreg.cpp`) | `50` blokluk spam freni; çakışma önleyici `IsCoinLockStaggerTurn`; `5` Coin-Lock kotasına kadar doldurur veya Açık Giriş (`0 KRISTA`) başlatır; olgun `250,01 KRISTA` biriktiğinde otomatik `0 -> 250 KRISTA` terfi; `CWallet::SweepExpiredCoinLockRegistrations` (`src/wallet/wallet.cpp`) süresi dolmuş onaysız öz-gönderim `TX_ADAM_COINLOCK` işlemlerini otomatik terk eder |
| **Qt Miner Hub Arayüzü** | `MINER HUB` TopBar sekmesi (`src/qt/kristatech/minerhubwidget.cpp`) | `2` aktif kayıt kartı (`Coin-Lock 250 KRISTA` / `Free Entry 0 KRISTA`), arka planda arayüzü dondurmayan çözücü (`Solving PoW...`), `All`/`Active`/`Elected`/`Ext RPC`/`VPS MN`/`Expired` filtreleri, canlı `Puzzles: X / Y (Min T)` sayacı, `rewarddb` `Accruing` takibi (` • +X pending flush (~Yb)`), `1`-tık yenileme ve `F11` tam ekran |

---

## 7. Tasarım Ödünleşimleri, Korunan Çekirdek Mekanizmalar ve Sonuç

**Tasarım Ödünleşimleri.** KristaTech `v2.6.0.0` mimarisi dört bilinçli ödünleşim üzerine kuruludur:
1. **Blok Başına `1` Bağımsız Yuva vs. Ani Katılım:** Aktif kulvarları `30` saniyelik blok başına `1`'er işlemle sınırlamak ağ genişlemesini kulvar başına günde `2.880` kayıtla sınırlar; organik büyümeyi akıcı tutarken ani Sybil patlamalarını mempool'da (`MAX_MEMPOOL_ZEROCOIN_REGS = 16`) zararsızca kuyruklar.
2. **Uyarlanabilir `15–19` Bit ve `240`-Blokluk Kira vs. Zombi Şişkinliği:** `0 KRISTA` Açık Giriş kiralarını `240` blok (`~2` saat) ve `150` anahtarla sınırlayıp uyarlanabilir `1x -> 16x` zorluk (`15 / 35 / 70 / 110` eşikleri) uygulamak zombi anahtar birikimini önlerken, ödülleri biriken madencileri `250 KRISTA` Coin-Lock (`5` koltuk, `24` saat kira) ve `4.200 KRISTA` Masternode kademelerine yükselmeye yönlendirir.
3. **`10 KRISTA PoW-Lock` Kaldırımı ve MN Dışlaması:** Ara katmanı kaldırıp Masternode'ları madenci komitesinden çıkarmak kod yüzeyini basitleştirir; Açık Giriş (`%17,5`, `5` koltuk) ile Coin-Lock (`%17,5`, `5` koltuk) paylarını `%35` havuzunda (`M < 25` erken-MN ramp-in artanıyla daha da yüksek) dengelerken Masternode'lara `%45` (`%35` LLMQ + `%10` Pasif, artı `%3` PoS Koordinatörü) ve sıfır madenci-komitesi PoSe riski sağlar.
4. **KTIP-0015 `rewarddb` Biriktirmeli Ödeme vs. Anlık Dağıtım:** `4,20000000 KRISTA` ödeme eşiği ve blok başı en fazla `16` çıkış sınırı, blok başına `15+` küçük coinbase UTXO üretimi yerine kompakt ve ölçeklenebilir bir UTXO seti sağlar.

**Korunan Çekirdek Mekanizmalar.** Bu mimari sadeleştirme sırasında KristaTech'in temel güvenlik sütunlarının tamamı eksiksiz korunmuştur:
- `17` algoritmalı `3` permütasyonlu ADAM işbirlikçi bulmacası (`4.080` V12 permütasyonu),
- Canlı öz-yenilemeli PoL (`1x–3x`) ağırlıklı ve `STAKE_SCAN_BATCH_SIZE = 256` En İyi Çekirdek seçimli PoS staking çekirdeği (`#602+` Mainnet),
- `45 sn -> 60 sn -> 120 sn -> 300 sn` PoBLS koordinatör / komite yedek devri, eşik gevşetme ve acil canlılık zamanlayıcıları (`src/consensus/adam_state_machine.h`, `nAdamEmergencyLivenessHeight = 12165`), `800 ms` `ThreadPoSCoordAuction` ve `2.500 ms` ADAM slot öncelik penceresi,
- Dinamik `5 -> 9 -> 11 -> 15` (`floor(2N/3)+1`) BFT BLS12-381 LLMQ kesinlik imzaları (`nAdamQuorumResilienceHeight = 16600` epok içi devir yedeği ve pasif/PoSe-yasaklı MN sahip dışlama),
- BIP-141/143/144/341 SegWit/Taproot, BIP-324 v2 şifreli P2P aktarımı, MESCAL akıllı sözleşmeleri, KTIP-0013 Rev 3 (`0xfffffffd` anlık ortak çıkış ve P2P pazar yeri `shmnoffer`/`shmnjoin`/`shmnocancel` dahil) ve Sentry aktarım topolojisi.

**Sonuç.** KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) ve KTIP-0016, sıfır zincir sıfırlamasıyla konsolide `3`-epoklu `UpgradeIndex` durum makinesini (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`), katı `0 -> 250 -> 4.200 KRISTA` rol ayrımını, `10` koltuklu (`5` Coin-Lock + `5` Açık Giriş, çift yönlü taşmalı) madenci komitesini ve `%93` net havuz üzerinde `45 / 35 / 20` Model D + KTIP-0015 `rewarddb` ekonomisini bir araya getirir. Zorunlu BLS+PoP ön eki, `15–19` bit uyarlanabilir `"KRZC"/"SYBILV4"` bulmacaları, `"bad-txns-powlock-deprecated"` kapatımı, `IsCoinLockStaggerTurn` ve `CWallet::SweepExpiredCoinLockRegistrations` cüzdan hijyeni, `nAdamEmergencyLivenessHeight = 12165` acil canlılığı, `nAdamQuorumResilienceHeight = 16600` devir dayanıklılığı, kalıcı `adamregcache_v5` önbelleklemesi ve `-5 / +5 / 0` on-chain PoSe uyumu sayesinde KristaTech, `0 KRISTA` bireysel madenciden `4.200 KRISTA` Masternode operatörüne kadar her katılımcıya Sybil ele geçirmesine veya rol çakışmasına açık kapı bırakmadan doğrulanabilir biçimde güvenli bir katılım merdiveni sunar.

---

## Kaynakça

[1] J. Douceur, "The Sybil Attack," *Proc. International Workshop on Peer-to-Peer Systems (IPTPS)*, LNCS c. 2429, ss. 251–260, 2002.  
[2] C. Dwork and M. Naor, "Pricing via Processing or Combating Junk Mail," *Proc. CRYPTO*, LNCS c. 740, ss. 139–147, 1992.  
[3] S. Nakamoto, "Bitcoin: A Peer-to-Peer Electronic Cash System," Whitepaper, 2008.  
[4] D. Boneh, M. Drijvers, and G. Neven, "Compact Multi-Signatures for Smaller Blockchains (PoP Security)," *Proc. ASIACRYPT*, LNCS c. 11273, ss. 435–464, 2018.  
[5] T. Ristenpart and S. Yilek, "The Power of Proofs-of-Possession: Securing Multiparty Signatures against Rogue-Key Attacks," *Proc. EUROCRYPT*, LNCS c. 4515, ss. 228–245, 2007.  
[6] A. Back, "Hashcash - A Denial of Service Counter-Measure," Technical Report, 2002.  
[7] P. Todd, "BIP-65: OP_CHECKLOCKTIMEVERIFY," *Bitcoin Improvement Proposals*, 2014.  
[8] R. Pass and E. Shi, "FruitChains: A Fair Blockchain," *Proc. ACM PODC*, ss. 315–324, 2017.  
[9] B. Yu, J. Liu, A. Sakzad, S. Nepal, R. Steinfeld, P. Rimba, and M. H. Au, "Platform-Independent Secure Blockchain Consensus via VRF Committee Sampling," *IEEE Access*, 2019.  
[10] M. Castro and B. Liskov, "Practical Byzantine Fault Tolerance," *ACM TOCS*, c. 20, sayı 4, 2002.  
[11] E. Kokoris-Kogias et al., "OmniLedger: A Secure, Scale-Out, Decentralized Ledger via Sharding," *Proc. IEEE S&P*, ss. 583–598, 2018.  
[12] S. Eskandari et al., "SoK: Transparent Dishonesty: Front-Running Attacks on Blockchain," *Proc. Financial Cryptography*, ss. 170–189, 2020.  
[13] KristaTech Core Contributors, *KTIP-0006 (Model D)*, *KTIP-0009 (Madenci Kaydı & Çift Yönlü Komite)*, *KTIP-0010 (Canlılık ve Eşit Emek)* ve *KTIP-0014 (Deterministik Masternode'lar / KTDIP3)*, 2026.  
[14] KristaTech Core Contributors, *KTIP-0015: Deterministik Birikimli Ödül Defteri (`rewarddb`)*, *KTIP-0016: Mimari Sadeleştirme ve 3 Katmanlı Rol Ayrımı*, ve *KTIP-0013 Rev 3: Güvensiz Paylaşımlı Masternode'lar* (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`), 2026.  
[15] KristaTech Core Contributors, *Masternode Olmayan Madenci Kayıt Sistemi (`doc/Miner_Registration_TR.md`)*, 2026.  
[16] KristaTech Core Contributors, `src/adam.h`, `src/adam/{adam_registration,adam_election,adam_cache}.cpp`, `src/consensus/{params.h,upgrades.cpp,tx_verify.cpp,adam_state_machine.h}`, `src/llmq.cpp`, `src/evo/{deterministicmns,rewardledger}.cpp`, `src/{masternode-payments,main,miner_autoreg}.cpp`, `src/wallet/wallet.cpp`, `src/rpc/mining.cpp`, `src/qt/kristatech/minerhubwidget.cpp` (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`), 2026.
