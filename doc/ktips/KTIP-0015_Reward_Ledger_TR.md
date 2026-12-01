# KTIP-0015: Deterministik Birikimli Ödül Defteri ve Otomatik Ödeme (`UPGRADE_REWARD_LEDGER`)

- **KTIP**: 0015
- **Başlık**: Emisyon-Ölçekli Eşik ve Hareketsizlik Otomatik Ödemeli Deterministik Birikimli Ödül Defteri
- **Yazar**: KristaTech Core Developers
- **Durum**: Uygulandı (`v2.2.0.0`, `PROTOCOL_VERSION = 71007`)
- **Tür**: Konsensüs ve Protokol Yükseltmesi (`UPGRADE_REWARD_LEDGER`)
- **Oluşturulma**: 2026-12-01

---

## Özet

KTIP-0015, **`UPGRADE_REWARD_LEDGER` (`"Reward_Ledger"`)** ile Mainnet ve Testnet'te **`1`** (**Regtest** üzerinde **`850`**) yüksekliğinde devreye giren zincir üstü deterministik bir **Birikimli Ödül Defteri (`rewarddb` / `CRewardLedgerManager`)** tanımlar. Her 30 saniyelik blokta `chainstate` içine `~28–33` adet mikro ödül UTXO'su (`100+` Masternode'da yılda `~29–35 milyon` yeni UTXO) eklemek yerine; Model D Pasif MN, LLMQ imzacı, ADAM doğrulayıcı, PoS koordinatörü ve sahipsiz hazine payları `scriptPubKey` bazında `rewarddb` içinde deterministik olarak birikir. Hesap bakiyesi **emisyonla orantılı eşiğe (`4,20000000 KRISTA`, Dönem 0)** ulaştığında veya **24 saatlik hareketsizlik penceresini (`2.880` blok)** doldurduğunda protokol `0` ücretle otomatik ve temiz bir UTXO öder; blok başına ödeme ise açlıksız FIFO sıralamasıyla **en fazla `16` çıktı** ile sınırlandırılır.

---

## Motivasyon

`UPGRADE_UTXO_HYGIENE` (`v2.1.2.0` / `v2.1.3.1`), `OP_RETURN <"KTBRN">` ile sıfır-UTXO yakımı, `2` saatlik dönemlik (%7 temel) hazineyi (`240` blok) ve blok-içi birleştirmeyi (`CoalescePayments`) getirmişti. Ancak farklı kazananlara giden `1` Pasif MN (`1,5810 KRISTA`), `15` LLMQ imzacısı (`0,1054 KRISTA`) ve `15` ADAM doğrulayıcı koltuğu (`0,6324 KRISTA`) yılda hâlâ `~29–35 milyon` küçük UTXO üretmeye (ertelenmiş [KTIP-0013](./KTIP-0013_Trustless_Shared_Masternodes_TR.md) ile `~105–125M/yıl` düzeyine çıkmaya) devam ederek sık toz birleştirme ihtiyacına yol açıyordu.

Buna karşılık tüm kullanıcıları günde yalnızca `1` ödeme almaya zorlamak, gün içinde sık ve canlı ödül hareketi görmeye alışkın KRISTA madencileri ve MN operatörleri açısından kötü bir deneyim yaratır. KTIP-0015 iki sorunu aynı anda çözer:

1. **`%88–92` UTXO Azalması:** Blok başına ertelenen ödül miktarı sabit, ödeme eşiği ise `4,20 KRISTA` (Dönem 0) ile emisyona paralel olduğu için olgun UTXO üretimi ağdaki MN veya ortak sayısından bağımsız olarak yılda `~3,2–4,2M` toplam UTXO tavanına iner.
2. **Anlık Canlı Geri Bildirim:** `getwalletinfo`, `getwalletaccruedrewards`, `getaccruedreward`, `getrewardledgerinfo` RPC'leri ile Qt cüzdan (`TopBar`, `StatsWidget`, `MinerHubWidget`) 30 saniyede bir büyüyen canlı biriken bakiyeyi ve `0` ücretli otomatik ödemeye kalan yüzdeyi gösterir.
3. **Sıfır Talep Ücreti / Sıfır Ek İşlem Tipi:** Ödemeler kullanıcı işlemi veya fee gerektirmeden doğrudan coinbase (`tx[0]`) veya coinstake (`tx[1]`) içinde otomatik gerçekleşir.

---

## Teknik Şartname

### 1. Aktivasyon Takvimi ve Konsensüs Parametreleri

| Parametre | Mainnet | Testnet | Regtest | Kaynak |
|---|---|---|---|---|
| `UPGRADE_REWARD_LEDGER` Yüksekliği | **`1`** | **`1`** | **`850`** | [src/chainparams.cpp](../../src/chainparams.cpp) |
| Eşik Oranı (`nRewardFlushNumerator / Denom`) | **`21 / 85`** | **`1 / 10`** | **`1 / 10`** | `rewardledger::GetRewardFlushThreshold` |
| Dönem 0 Ödeme Eşiği (`17,00 KRISTA`) | **`4,20000000 KRISTA`** (`420.000.000` sat) | **`1,70000000 KRISTA`** | **`1,70000000 KRISTA`** | `GetBlockValue(max(2, H)) * Num / Denom` |
| Taban Eşik (`nRewardFlushFloor`) | **`0,01000000 KRISTA`** (`COIN / 100`) | `0,01000000 KRISTA` | `0,01000000 KRISTA` | [src/consensus/params.h](../../src/consensus/params.h) |
| Hareketsizlik Süresi (`nRewardInactivityFlushBlocks`) | **`2.880` blok (`24s`)** | **`60` blok (`30 dk`)** | **`20` blok** | `SelectFlushesForHeight` Tier 1 |
| Asgari Harcanabilir Bakiye (`nRewardMinInactivityFlush`) | **`10.000` sat (`0,0001 KRISTA`)** | `10.000` sat | `10.000` sat | Ağ aktarım tozu sınırının üstü |
| Toz Yakım Budaması (`nRewardDustPruneBlocks`) | **`259.200` blok (`90 gün`)** | **`1.000` blok** | **`200` blok** | `OP_RETURN <"KTBRN">` içine katılır |
| Blok Başı Azami Ödeme (`nRewardMaxFlushesPerBlock`) | **`16`** | **`16`** | **`16`** | Sabit coinbase/coinstake sınırı |

---

### 2. Ödeme Yönlendirme Tablosu: Doğrudan vs. Birikimli

`UPGRADE_REWARD_LEDGER` aktif tüm bloklarda (`H >= UPGRADE_REWARD_LEDGER`):

| Pay | Yönlendirme | Yerleşim Mekanizması |
|---|---|---|
| **PoW Blok Üreticisi (`%20` + işlem ücretleri)** | **Anlık (`tx[0].vout[0]`)** | Doğrudan ödenir; aynı adrese ait otomatik ödeme `vout[0]` içine katlanır (`nProducerAmt += flush`) |
| **PoS Staker (`%17` + işlem ücretleri)** | **Anlık (`tx[1].vout[1..k]`)** | Coinstake içinde kalır; `flush > nBlockValActual` olsa dahi `IsValidPoLSelfRenewal` CLTV kuralı bozulmaz |
| **Temel Geliştirici Hazinesi (`%7`)** | **Durumsuz Dönem (`GetEpochBaseTreasuryPayout`)** | `nTreasuryPayoutInterval` blokta bir (`240` Mainnet / `20` Testnet / `10` Regtest) ödenir |
| **Protokol Yakımı (Sahipsiz `%50` + Toz Budama)** | **Anlık `OP_RETURN <"KTBRN">`** | Sıfır-UTXO kanıtlanabilir yakım (`BuildProtocolBurnScript`) |
| **Pasif Masternode (`%10`)** | **`rewarddb`'de Birikir** | `scriptPubKey` bazında birleştirilir (KTDIP3 operatör bps bölüşümü korunur) |
| **LLMQ İmzacıları (`%10`, KTLQ imzacıları)** | **`rewarddb`'de Birikir** | `scriptPubKey` bazında birleştirilir |
| **ADAM 15 Doğrulayıcı Koltuğu (`%60`, koltuk başı `%4`)** | **`rewarddb`'de Birikir** | `scriptPubKey` bazında birleştirilir (`8 MN + 2 Coin-Lock + 5 Open PoW`) |
| **PoS İmzalayan Koordinatör (`%3`)** | **`rewarddb`'de Birikir** | `scriptPubKey` bazında birleştirilir |
| **Sahipsiz Hazine (`%50`)** | **`rewarddb`'de Birikir** | `DeveloperFundAddress()` adresine yazılır (`>= 4,20 KRISTA` veya 24s eşiğinde toplu ödenir) |

---

### 3. Emisyonla Orantılı Eşik Formülü

128-bit tam sayı aritmetiğiyle hesaplanır ([src/evo/rewardledger.cpp](../../src/evo/rewardledger.cpp)):

```cpp
int nEffHeight = (nHeight <= 1) ? 2 : nHeight;
CAmount nBlockVal = CMasternode::GetBlockValue(nEffHeight); // Kuyruk bitiminde 0 -> nFloor
CAmount nScaled = (unsigned __int128)nBlockVal * nRewardFlushNumerator / nRewardFlushDenominator;
return std::max(nRewardFlushFloor, nScaled);
```

- **Mainnet Dönem 0 (`H <= 259.201`, `17,00 KRISTA`):** `1.700.000.000 * 21 / 85 = 420.000.000` sat = **`4,20000000 KRISTA`**.
- **Mainnet Dönem 1 (`259.202..518.401`, `16,6345 KRISTA`):** `1.663.450.000 * 21 / 85 = 410.970.000` sat = **`4,10970000 KRISTA`**.
- Eşik her 259.200 blokta bir emisyonla paralel `-%2,15` küçüldüğü için ağ olgunlaştıkça ödeme süreleri yapay olarak uzamaz; sınır geçişinde (`259.202`) önceki eşiğin altında bekleyen hesaplar (`ör. 4,15 KRISTA`) `RealignThresholdIndex` ile otomatik olarak eşik-hazır kuyruğuna terfi eder.

---

### 4. Determinizm, 1-Blok Gecikmeli Seçim ve Açlıksız FIFO

#### 1-Blok Gecikmeli Seçim (`ledger(H-1)` $\rightarrow$ `blok(H)`)
`H` bloğunda ödenecek otomatik ödemeler (`vFlushes`) ve toz yakımları (`vDustPrunes`), tamamen `H - 1` bloğunun ardından kesinleşmiş `rewarddb` durumundan hesaplanır (`SelectFlushesForHeight(H)`). Bu sayede seçim `H` bloğunun PoS yedek koordinatörüne, işlem sırasına veya `"KTLQ"` imzacı alt kümesine bağımlı olmaz; madenci (`CreateCoinbaseTx`), staker (`CreateCoinStake`) ve doğrulayıcı düğümler (`CheckBlock` / `ConnectBlock` / `IsBlockPayeeValid`) daha blok kurulmadan birebir aynı ödeme listesinde mutabık kalır.

#### Hesap Durumu ve FIFO Öncelik Kuralları
Her sıfır olmayan hesap `(nBalance, nFirstCreditHeight, nLastCreditHeight)` kaydını tutar:

- **`nFirstCreditHeight`** yalnızca hesap bakiyesi `0 -> >0` olduğunda atanır (veya hesap `H` bloğunda hem ödenip hem aynı blokta yeniden kredi alırsa `H` olarak sıfırlanır). Sonraki yeni krediler **`nLastCreditHeight = H`** değerini günceller ama `nFirstCreditHeight`'ı sıfırlamaz; böylece sürekli kazanan madenci/MN hesapları daha yeni hesaplar tarafından kuyruk arkasına itilmez (sıfır açlık).
- **Tier 0 (Eşik Aşanlar, `nBalance >= threshold(H)`):** Kesin olarak `(nFirstCreditHeight ASC, scriptPubKey ASC)` sırasıyla seçilir; `16` blokluk kotada Tier 1'in önünde tam önceliğe sahiptir.
- **Tier 1 (Hareketsizlik Ödemeleri, `nBalance >= 10.000` sat ve `H - nLastCreditHeight >= nRewardInactivityFlushBlocks`):** Kalan kota içinde `(nLastCreditHeight ASC, scriptPubKey ASC)` sırasıyla ödenir.
- **Tier 2 (Toz Budama, `0 < nBalance < 10.000` sat ve `H - nLastCreditHeight >= nRewardDustPruneBlocks`):** En fazla `16` kayıt `(nLastCreditHeight ASC, scriptPubKey ASC)` sırasıyla seçilip tek `OP_RETURN <"KTBRN">` yakımına eklenir.

---

### 5. `L-1` Parasal Korunum Özdeşliği

KristaTech'te (`src/main.cpp`) `nMoneySupply` harcanabilir çıktıları toplayıp `IsUnspendable()` (`OP_RETURN <"KTBRN">`) çıktılarını hariç tutarken, `IsBlockValueValid` içindeki `nMint128` bloktaki **tüm** çıktıları (yakım dahil) toplar. Her aktif blokta `ComputeBlockRewardLedgerAccounting` + `GetExpectedBlockMintLimit(H, &rewardAccounting)` şu özdeşliği 1 satoshi sapmasız uygular:

$$\text{ExpectedMint}(H) = G(H) - T_0(H) + T_{\text{epoch}}(H) - D_{\text{accrued}}(H) + F_{\text{flushed}}(H) + B_{\text{dust}}(H) + \text{Fees}(H)$$

Tüm $0 \dots H$ blokları üzerinden toplam alındığında:

$$\text{nMoneySupply}(H) + \text{TotalAccrued}(H) + \text{PendingEpochTreasury}(H) + \sum \text{ProtocolBurns}(0..H) \equiv \sum_{i=0}^{H} G(i)$$

---

### 6. Veritabanı (`rewarddb`), Reorg ve `VerifyDB`

- **Depolama (`<datadir>/rewarddb`):** `CRewardLedgerManager` ([src/evo/rewardledger.h](../../src/evo/rewardledger.h) / [src/evo/rewardledger.cpp](../../src/evo/rewardledger.cpp)) tarafından yönetilen ayrı LevelDB (`'R'` hesaplar, `'U'` blok undo kayıtları, `'M'` uç metaverisi `tipBlockHash`/`tipHeight`/`nTotalAccrued`).
- **Atomik İşleme ve Geri Alma:** `ConnectBlock`, `UpdateCoins` öncesinde salt-okunur `PrepareBlock` çalıştırır, `GetExpectedBlockMintLimit` sonrası `CommitBlock` (`CDBBatch`) ile `evodb` commit'i yanında atomik yazar. `DisconnectBlock` ise `UndoBlock(blockHash, expectedPrevHash, fVerifyingBlocks)` ile yalnızca uçtaki bloğun geri alınmasını zorunlu kılar.
- **`VerifyDB` Güvenliği:** Başlangıçtaki `VerifyDB` kontrolünde (`fVerifyingBlocks = true`) `CRewardLedgerManager` yalnızca bellekte (`mapMemoryVerifyUndos`, `fVerifyDirty = true`) çalışır ve `~SecVerifyingBlocks()` çıkışında `ReloadFromDiskIfDirty()` ile diski temiz yükler.
- **Kilit Sırası Disiplini:** Kesin sıra `cs_main -> cs_wallet -> rewardLedgerManager::cs` şeklindedir. `CRewardLedgerManager` hiçbir zaman `cs_main`, `cs_wallet` veya `deterministicMNManager->cs` almaz.

---

### 7. RPC ve Qt Masaüstü Cüzdan Arayüzü

- **Blokzincir / Defter RPC'leri ([src/rpc/blockchain.cpp](../../src/rpc/blockchain.cpp)):**
  - `getrewardledgerinfo`, `getaccruedreward "address"`, `getblock` (`rewardLedger` nesnesi).
- **Cüzdan RPC'leri ([src/wallet/rpcwallet.cpp](../../src/wallet/rpcwallet.cpp)):**
  - `getwalletaccruedrewards ( includeWatchOnly )` ve `getwalletinfo.accrued_rewards`.
- **Qt Cüzdan ([src/interface/wallet.cpp](../../src/interface/wallet.cpp), [src/qt/kristatech/topbar.cpp](../../src/qt/kristatech/topbar.cpp), [statswidget.cpp](../../src/qt/kristatech/statswidget.cpp), [minerhubwidget.cpp](../../src/qt/kristatech/minerhubwidget.cpp)):**
  - Üst çubuk (`TopBar`), İstatistik ekranı (`StatsWidget`) ve `MinerHubWidget` özet şeridi canlı birikimli ödülleri ve mevcut emisyon-ölçekli eşiğe göre doluluk oranını anlık gösterir.
