```
KTIP: 0010
Başlık: Zincir Üstü Masternode Heartbeat Pingleri, Yedek Koltuk Devri, Zamana Bağlı Eşik Gevşetme ve Eşit Emek Teşvik Uyumu
Yazar: KristaTech Çekirdek Geliştiricileri
Durum: Aktif
Tür: Standart Takip (Konsensüs / Ekonomi)
Oluşturulma Tarihi: 2026-11-09
```

> [!NOTE]
> **v2.6.0.0 (`PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) ve v2.4.0.0–v2.4.1.0 Konsolidasyonu ([KTIP-0015](./KTIP-0015_Reward_Ledger_TR.md), [KTIP-0016](./KTIP-0016_Role_Separation_Simplification_TR.md)):**
> - **3 Girdili `UpgradeIndex` Konsolidasyonu:** Aşağıda anılan tarihsel bayraklar (`UPGRADE_HARDENING_V4`, `UPGRADE_FAIRNESS`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_ADAM`, `nLlmqWitnessIsolationHeight`) kaldırılmış ve **`BASE_NETWORK`** (`ALWAYS_ACTIVE = 0`, `rewarddb` ve sıfır-UTXO `OP_RETURN <"KTBRN">` yakımı dahil `nHeight >= 1` Blok-1 kuralları) ile **`UPGRADE_MODELD`** (Mainnet, Testnet ve Regtest'te `200`; `M >= 5` iken 1-blok gecikmeli `"KTLQ"` kurul makbuzları **Mainnet'te `202+`**, Testnet/Regtest'te `201+` bloklarında aktiftir; `UPGRADE_TESTDUMMY = -1`) altında birleştirilmiştir.
> - **3 Katmanlı Rol Ayrımı, `10` Koltuklu ADAM Komitesi ve `v2.4.1.0` Acil Canlılık (`nAdamEmergencyLivenessHeight = 12165` Mainnet / `1` Testnet ve Regtest):** Masternode'lar (`4.200 KRISTA`) ADAM madenci komitesinden kesin olarak çıkarılmıştır (`SelectAdamNodes`) ve `10 KRISTA PoW-Lock` kaldırılmıştır (`bad-txns-powlock-deprecated`). Model D ADAM komitesi **`10` koltuktan** oluşur (`5` Coin-Lock + `5` Ücretsiz Giriş, çift yönlü taşma; eşik Mainnet/Regtest'te `nAdamThresholdModelD = 5` [Testnet `3`], `120 sn` sonrası her `60 sn`'de `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3` tabanına gevşer ve `nHeight >= nAdamEmergencyLivenessHeight` sonrasında `ADAM_EMERGENCY_LIVENESS_TIMEOUT_SECS = 300 sn` ardından `300 sn -> 2`, `360 sn -> 1`, `>=420 sn -> 0` basamaklarıyla acil canlılık gevşemesi uygular; aktif MN'ler Koordinatör + `2/3` BFT LLMQ güvenliğini sağlarken `SelectAdamNodes` `< 3` MN-dışı madenciyle de seçim yapabilir); `45 sn` PoBLS yedeği (`GetAdamFallbackCoordinatorCandidates`) ise `>= 2` Aktif MN varken Aktif MN'ler arasından seçilir.
> - **Kurul Dayanıklılığı (`nAdamQuorumResilienceHeight = 16600` Mainnet / `1` Testnet ve Regtest):** Epok ortası devirde anlık görüntüden sağ kalan üye sayısı `< 5` olduğunda güncel geçerli MN'lerden tamamlama yapan yükseklik-kapılı LLMQ yedeği (`src/llmq.cpp`) ve etkin olmayan/PoSe banlı MN sahip anahtarlarının ADAM madenci havuzundan dışlanması (`src/adam/adam_registration.cpp`, `GetAdamMinerPoolSnapshot`).
> - **Yeniden Dengelenen `45 / 35 / 20` Dağılım, `M < 25` Ramp-In, `rewarddb` ve Güncel PoSe:** Kararlı durumda (`M >= 25`) net (`%93`) Model D ödülleri `%10` Pasif MN + **en fazla `%35` İmzacı Odaklı LLMQ** (`%35 * max(1, min(M, 25)) / 25`, `"KTLQ"` imzacılarına eşit ödenir ve `M < 25` iken kalan pay 1:1 ADAM madencilerine aktarılır) + **`%35+` ADAM Komitesi** (Dönem 0'da çözülen koltuk başına `0,55335000+ KRISTA`) + **`%20` Üretici** (PoW `%20` anında; PoS `%17` Staker anında + `%3` Koordinatör birikimli) olarak bölünür. Pasif MN, `"KTLQ"` LLMQ, ADAM komitesi, PoS Koordinatörü ve sahipsiz payların `%50` Hazine kısmı **`rewarddb`** üzerinde birikir (Dönem 0 eşiği `4,20000000 KRISTA`, `2.880` blok hareketsizlik ödemesi, blok başı azami `16` ödeme); sahipsiz payların kalan `%50`'si ise sıfır-UTXO `OP_RETURN <"KTBRN">` ile anında yakılır. Zincir üstü PoSe, doğrulanmış `"KTLQ"` imzacılarına ve aktif imzalayan Koordinatöre **`-5`** iyileşme, yalnızca zincir üstünde değiştirilen kaçırılmış birincil Koordinatöre **`+5`** ceza ve LLMQ imzalamayanlara **`0`** ceza uygular (MN'ler artık `vAdamMiners` komitesinde yer almadığından koltuk ikame cezası MN'lere uygulanmaz).

## Özet
Bu öneri; **%100 Zincir Üstü Masternode Aktifliği (`KTDIP3`)**, **Aynı Kulvar Yedek Doğrulayıcı Koltuk Devri ($t \ge 60\text{ sn}$)**, **Zamana Bağlı Eşik Gevşetme ($t \ge 120\text{ sn}$)**, **Eşit Emeğe Eşit Kazanç (`%60 / 15 = %4,00` Seçenek A Model D, `%75 / 11 ≈ %6,818` Model D öncesi) ve %50 Otomatik Protokol Yakımı / %50 Hazine Bölüşümü**, **LLMQ İkame Vetosu** ve **Düğüm Genelinde Ebeveyn Başına Tek Blok Koruması (`ActiveProposalGuard`)** mekanizmalarını tanımlar. Bu kurallar birlikte senkronizasyondan bağımsız deterministik konsensüs doğrulamasını, Model D altında `8` veya daha fazla birincil doğrulayıcının (Model D öncesinde `5+`) aynı anda çevrimdışı kalması durumunda kilitlenme kurtarmayı ve dürüst doğrulayıcıları sansürlemenin veya yedek anahtar ikamesinin sıfır maddi kazanç sağladığı tam teşvik uyumunu garanti eder.

## Motivasyon
`KTIP-0010` öncesinde dört yapısal uç durum bulunmaktaydı:
1. **Senkronizasyon/Reorg Sırasında P2P Durum Ayrışması (`SEC-12`)**: Komite veya kurul seçimlerinde yerel bellek içi `mnodeman` P2P durumuna güvenilmesi, yeni senkronize olan veya ağ bölünmesi yaşayan düğümlerin farklı aktif Masternode kümeleri hesaplamasına yol açabiliyordu.
2. **Takılan Blok Kilitlenmesi (`R31-1`)**: `SelectAdamNodes` yalnızca ebeveyn bloğun VRF tohumuna bağlı olduğundan, seçilen `15` birincil doğrulayıcıdan `8`'inin (Model D öncesinde `11` doğrulayıcıdan `5`'inin) aynı anda çevrimdışı olması durumunda blok `8` çoğunluk eşiğine (öncesinde `7`) hiçbir zaman ulaşamıyor; zincir yüksekliği ilerlemediği için 2.880 blokluk aktiflik penceresi de çevrimdışı düğümleri düşüremiyordu.
3. **Yedek İkame İstismarı (`R32-2` / `R33-4` / `R35-2`)**: Koordinatörün 60 saniye bekleyip birincil koltukları kendi yedek anahtarlarıyla değiştirerek o koltuğun ödülünü alabilmesi (veya düşürülen koltukların payını kalan koltuklara dağıtabilmesi), rasyonel bir Koordinatör için dürüst doğrulayıcıları dışlama teşviki oluşturuyordu.
4. **Aynı Ebeveyn Üzerinde Çift PoW+PoS Önerisi (`R32-1`)**: Hem PoW hem PoS iş parçacıklarını çalıştıran bir düğümün aynı ebeveyn blok üzerinde hem PoW hem de PoS bloğu önermesi, yetim çatallara ve Model D altında LLMQ oylarının bölünmesine yol açıyordu.

## Teknik Özellikler

### 1. %100 Zincir Üstü Masternode Listesi (`KTDIP3`, Eski Ping'ler `71001`'de Kaldırıldı)
Bir Masternode'un $H$ blok yüksekliğinde konsensüs seçimlerine (`SelectAdamNodes`, `ElectQuorumMembers` ve `FillBlockPayee` / `IsBlockPayeeValid`) katılabilmesi `CDeterministicMNManager` / `evodb` üzerindeki deterministik zincir üstü kayıtla belirlenir (`ProRegTx` / `ProUpServTx` / `ProUpRegTx` / `ProUpRevTx` kuralları için `KTIP-0014` dokümanına bakınız; eski heartbeat ping işlemleri ve `mnpingstate_v3`, `v2.0.0.1` / `PROTOCOL_VERSION = 71001` ile kaldırılmıştır).

---

### 2. Aynı Kulvar Yedek Doğrulayıcı Koltuk Devri ($t \ge 60\text{ sn}$)
$\Delta t = \text{block.nTime} - \text{pindexPrev->GetBlockTime()}$ geçen blok süresi olsun.
* $\Delta t < 60\text{ sn}$ (`ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS = 60`) için `block.vAdamMiners` dizisi Dengeli Model D altında `15` birincil doğrulayıcı (`vExpectedMiners`; Model D öncesinde `11`) ile birebir aynı olmalıdır.
* $\Delta t \ge 60\text{ sn}$ için (`ADAM_COMMITTEE_FALLBACK_SLOT_SECS = 30` saniyelik dilimlerle ilerleyerek) **kulvar başına** en fazla $n_{\text{slot}}(\Delta t)$ sessiz birincil koltuk `vStandbyMiners` içindeki aynı kulvar yedek adaylarla sıralı olarak değiştirilebilir (`src/adam/adam_election.cpp` içindeki `ResolveAdamCommitteeForTime` / `ValidateAdamCommitteeForTime`):

  $$
  n_{\text{slot}}(\Delta t) = \left\lfloor \frac{\Delta t - 60}{30} \right\rfloor + 1, \quad \text{trackStandbyIdx} < \text{nReplacedInTrack}[t] + n_{\text{slot}}(\Delta t)
  $$

* **Katı Aynı Kulvar Değişimi (`pView` ile `GetCandidateTrack`)**:
  - Bir **Masternode** birincil koltuğu (`Kulvar 0`) yalnızca yedek bir **Masternode** (`Kulvar 0`) ile değiştirilebilir.
  - Bir **Coin-Lock** birincil koltuğu (`Kulvar 1`) yalnızca yedek bir **Coin-Lock** doğrulayıcısı (`Kulvar 1`) ile değiştirilebilir.
  - Bir **Açık PoW** birincil koltuğu (`Kulvar 2`) yalnızca yedek bir **Açık PoW** madencisi (`Kulvar 2`) ile değiştirilebilir.
* **Sıralı Rank Zorunluluğu ve Boş Olmayan Çözüm Şartı**: Her kulvar içinde yedek doğrulayıcılar katı artan rank sırasıyla kullanılmalıdır (`trackStandbyIdx <= prevStandbyIdxInTrack[expectedTrack]` reddedilir) ve değiştirilen her `i` koltuğu geçerli, boş olmayan bir PoW çözümü (`!vAdamSolutions[i].empty()`) içermek zorundadır.

---

### 3. Zamana Bağlı Eşik Gevşetme ($t \ge 120\text{ sn}$)
Yedek devri başladıktan sonra komite hâlâ temel $T_0 = \text{GetAdamThreshold}(H, nActiveMasternodes)$ eşiğine (Dengeli Model D + `UPGRADE_HARDENING_V4` Yükseklik `1` altında Mainnet / Regtest üzerinde `nActiveMasternodes >= 8` olduğunda bootstrap süresince dahi `8`'dir; yalnızca aktif MN `< 8` iken `5`'e veya Testnet'te `3`'e düşer) ulaşamazsa, `GetAdamEffectiveThreshold(nHeight, nElapsedSecs, nActiveMasternodes)` (`src/consensus/params.h`) fonksiyonu $\Delta t = 120\text{ sn}$'den itibaren her `60 saniyede` bir eşiği `1` düşürür:

$$
T_{\text{eff}}(H, \Delta t) = \max\left(\min(T_0, T_{\min}), T_0 - \left(\left\lfloor \frac{\Delta t - 120}{60} \right\rfloor + 1\right)\right) \quad (\Delta t \ge 120\text{ sn})
$$

Burada alt sınır $T_{\min}$:
* `UPGRADE_MODELD` aktifken VE (`H >= nAdamThresholdBootstrapLimit` VEYA `nActiveMasternodes >= 8`) olduğunda **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8`** değeridir. Model D altında Masternode olmayan koltuklar `2 Coin-Lock + 5 Açık PoW = 7 koltuk` ile sınırlı olduğundan, **`8 > 7`** alt sınırı **en az 1 Aktif Masternode'un (`4.200 KRISTA`)** her blokta geçerli çözüm sunmasını zorunlu kılar (Testnet'te `nAdamThresholdModelD = 3` olduğundan $T_0 = 3$ ile sınırlanır).
* Model D öncesinde `H >= nAdamThresholdBootstrapLimit` VEYA `nActiveMasternodes >= 7` iken **`ADAM_MIN_RELAXED_THRESHOLD = 5`** (`> 4` MN-dışı koltuk: `1 Coin-Lock + 3 Açık PoW`).
* Yalnızca `H < nAdamThresholdBootstrapLimit` VE `nActiveMasternodes` Model D'de `< 8` (Model D öncesinde `< 7`) olan erken bootstrap aşamasında **`ADAM_MIN_RELAXED_THRESHOLD_BOOTSTRAP = 3`** değeridir.
* **Senkronizasyon Güvenli Başlık Doğrulaması (`R34-2`)**: `ContextualCheckBlockHeader`, senkronize olan düğümlerin zincir ucuna bağlı MN sayısı nedeniyle dürüst eşleri yanlışlıkla banlamasını (`Misbehaving(100)`) önlemek için `nActiveMasternodes = 0` geçirir; tam blok doğrulaması (`CheckBlock` içindeki `CheckFormsOfWork`) ise bloğun kendi ebeveyn görünümündeki `GetActiveMasternodePoolCount(H - 1, pView)` değerini zorunlu kılar.

---

### 4. Eşit Emeğe Eşit Kazanç ve %50 Otomatik Protokol Yakımı / %50 Hazine Bölüşümü
`UPGRADE_FAIRNESS` (Yükseklik `1`) ve Seçenek A Model D (`src/masternode-payments.cpp` içindeki `FillBlockPayee` ve `IsBlockPayeeValid`) kapsamında **%60**'lık Katılımcı Doğrulayıcı havuzu (`nParticipantSplit`, Model D öncesinde **%75**) ile **%20**'lik Koordinatör/Üretici havuzu (`nProducerSplit`, Model D öncesinde **%25**) üç kuralla yönetilir:
1. **Çözülen Koltuk Başına Eşit Kazanç** (Model D altında $M = \text{vCommitteeMiners.size()} = 15$, Model D öncesinde $11$):

   $$
   \text{nPartPaymentPerSeat}[i] = \begin{cases}
   \lfloor \text{nPartSplitTotal} / M \rfloor & < M \text{ koltuk çözüldüyse (Model D } \%60/15 = \%4,00\text{, öncesi } {\sim}\%6,818) \\
   \lfloor \text{nPartSplitTotal} / M \rfloor + (\text{kalan satoshi son çözülen koltuğa}) & \text{tüm } M/M \text{ koltuklar çözüldüyse (}15/15\text{ Model D, }11/11\text{ öncesi)}
   \end{cases}
   $$

   Zorunlu 33 baytlık sıkıştırılmış pubkey ile geçerli ve boş olmayan çözüm sunan (`!block.vAdamSolutions[i].empty()`, birincil veya $\Delta t \ge 60\text{ sn}$ aynı kulvar yedek doğrulayıcısı) her $i \in \lbrace 0, \dots, M - 1 \rbrace$ koltuğu (Model D'de `0..14`, öncesinde `0..10`) kulvar ayrımı olmadan eşit `nPartPaymentPerSeat[i]` ödülü alır (Dönem 0'da Model D altında `15/15` çözümlemede `0` satoshi artıkla `0,6324 KRISTA`/koltuk); kurtarma Koordinatörü ise birincil Koordinatör münhasırlığı $\Delta t = 45\text{ sn}$'de dolduğu ve LLMQ `qblockprop` üzerinde ikame ve `5 sn` birincil dışlama vetolarını uyguladığı için tam **%20** (`PoS'ta Model D'de %17 Staker + %3 Koordinatör`, Model D öncesinde `%20 Staker + %5 Koordinatör`) ödülünü korur.
2. **Çözülmeyen Koltuklar ve Sahipsiz Paylar**:
   Boş bırakılan her yer tutucu koltuk (`block.vAdamSolutions[i].empty()`) **%0** alır ve sahipsiz kalan koltuk payı `nUnclaimedPartSplit` tutarına eklenir.
3. **%50 Otomatik Protokol Yakımı ve %50 Geliştirici Hazinesi Bölüşümü**:
   `nUnclaimedPartSplit > 0` olduğunda, bu tutarın **%50'si (`nProtocolBurnSplit = nUnclaimedPartSplit / 2`)** otomatik olarak zincir üstünde birincil konsensüs yakım adresine (`KTburnCYcDjF1GsXa5k3tc3eZrVVbqefyWr`) yakılır (dolaşımdaki `nMoneySupply` arzından saf deflasyon olarak kalıcı biçimde düşülür, blok üreticilerinin komite çözümlerini sansürleme teşvikini önler); kalan **%50'si (`nUnclaimedPartSplit - nProtocolBurnSplit`)** ise `nExpectedTreasury` tutarına eklenir:

   $$
   \text{nExpectedBurn} = \lfloor \text{nUnclaimedPartSplit} / 2 \rfloor, \quad \text{nExpectedTreasury} = \text{nTreasurySplit} + (\text{nUnclaimedPartSplit} - \text{nExpectedBurn})
   $$

---

### 5. LLMQ `qblockprop` İkame / `5 sn` Dışlama Vetosu, `M-4` PoSe Adaleti ve `ActiveProposalGuard`
1. **LLMQ `qblockprop` İkame ve R35-1 `5 sn` Birincil Dışlama Vetosu (`src/net_processing.cpp`)**:
   - Yalnızca LLMQ üyesinin aktif zincir ucu `msg.block.hashPrevBlock` ile eşleştiğinde (`pProposalView != nullptr`) çalıştırılır.
   - $\Delta t \ge 60\text{ sn}$ sonrasında önerilen blok $i$. koltuğu değiştirmişse (`msg.block.vAdamMiners[i] != vExpectedMiners[i]`) ve LLMQ üyesinin `mapAdamSolutionsCache` önbelleğinde asıl sahip `vExpectedMiners[i]`'ye ait geçerli çözüm zaten mevcutsa, LLMQ üyesi öneriyi veto eder.
   - **R35-1 `5 sn` Birincil Dışlama Vetosu (`mapAdamSolutionFirstSeen`)**: Önerilen blok beklenen bir birincil koltuğu boş bırakmışsa (`msg.block.vAdamMiners[i] == vExpectedMiners[i] && msg.block.vAdamSolutions[i].empty()`), LLMQ üyesinin `mapAdamSolutionsCache` önbelleğinde `vExpectedMiners[i]` için geçerli bir çözüm mevcutsa ve `mapAdamSolutionFirstSeen` içinde ilk görülme zamanından bu yana **`>= 5 sn`** geçmişse (`nowVeto - itFirstSeen->second >= 5`) öneri veto edilir (`5 sn`'den daha yeni görülen çözümler ağ yayılımının hızlı blokları geciktirmemesi için tolere edilir). *(V4 öncesi tarihsel davranış: boş bırakılan birincil koltuklar daha önce hiç veto edilmezdi.)*
2. **`M-4` PoSe Adaleti (`UPGRADE_HARDENING_V4`, `src/evo/deterministicmns.cpp` içinde Yükseklik `1`)**:
   - Yedek ikamesiyle yeri doldurulan sessiz birincil ADAM komitesi üyeleri (`block.vAdamMiners[i] != vExpectedMiners[i]`) **`+5` PoSe** cezası alır (slotunu kaçıran birincil Koordinatörün `+5` PoSe cezası yanında).
   - **LLMQ Tanık İzolasyonu (`nLlmqWitnessIsolationHeight = 1`)** ile `vQuorumSig` tanık dövülebilirliğine kapalı bir sonlandırma tanığı olarak kalır (`>= threshold` zorunlu). **Seçenek `1A` (`UPGRADE_LLMQ_RECEIPT` `"LLMQ_Receipt"`, Mainnet `202` / Testnet & Regtest `201`)** ise blok `H` içindeki `txPayee` (`vtx[0]` PoW / `vtx[1]` PoS coinstake) sonuna 99 baytlık hash-taahhütlü `"KTLQ"` `OP_RETURN` makbuzunu yerleştirir: doğrulama diskte `block(H-1)` veya RAM'de `mapQuorumBlockSigs` okumadan yalnızca `H-2` DIP3 durumu ve `H-1` başlık özetine bakar, yalnız `nSignerMask` imzacılara `%10 / N` öder, eksik payları `%50` Yakım + `%50` Hazine olarak ayırır, **LLMQ PoSe cezası `0`** kalır, gecikmiş `QUORUMSIGSHARE` yayını (`BroadcastLateQuorumSigIfNeeded`) + ayrık `0x02` BLS birleştirme desteklenir ve `PROPOSEBLOCK` yerelde `>= 5 sn` görülen `H-1` imzacısını dışlayan teklifi (`>= 90 sn` blok boşluğunda devre dışı kalmak üzere) veto eder.
3. **Düğüm Genelinde Ebeveyn Başına Tek Blok Koruması (`src/miner.cpp` içindeki `ActiveProposalGuard`)**:
   - Tüm blok sürümlerinde (`v11` ve `v12`) `(parentHash, coordKey)` başına devam eden (`mapInFlightParentCoord`) ve tamamlanan (`mapProducedParentCoord`) blok önerilerini yıkıcı olmayan FIFO/yaş tahliyesiyle (`PruneParentCoordMap`) takip ederek bir düğümün aynı ebeveyn üzerinde hem PoW hem PoS bloğu üretmesini engeller.

## Geriye Dönük Uyumluluk
* İlk olarak `v1.4.5.9+` ile etkinleştirildi; Mainnet, Testnet ve Regtest üzerinde güncel `v2.6.0.0` (`PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`; `KTIP-0015` / `KTIP-0016` ile konsolide edilmiş, Mainnet'te `nAdamEmergencyLivenessHeight = 12165` acil canlılık ve `nAdamQuorumResilienceHeight = 16600` kurul dayanıklılığı kapılarıyla [Testnet/Regtest: `1`]) sürümünde aktiftir.

## Referans Uygulama
* Yedek koltuk devri ve kulvar doğrulaması: `src/adam/adam_election.cpp` içindeki `ResolveAdamCommitteeForTime` ve `ValidateAdamCommitteeForTime`.
* Zamana bağlı eşik gevşetme: `src/consensus/params.h` içindeki `GetAdamEffectiveThreshold`.
* Eşit emek ödemeleri ve %50 otomatik protokol yakımı / %50 hazine bölüşümü: `src/masternode-payments.cpp` içindeki `FillBlockPayee` ve `IsBlockPayeeValid`.
* LLMQ ikame ve `5 sn` dışlama vetosu, `M-4` PoSe adaleti ve tekil blok öneri koruması: `src/net_processing.cpp`, `src/evo/deterministicmns.cpp`, `src/main.cpp` ve `src/miner.cpp`.
