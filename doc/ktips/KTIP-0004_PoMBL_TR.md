```
KTIP: 0004
Başlık: PoMBL Çift İmza Doğrulama Kuralları (PoMBL Dual-Signature Validation)
Yazar: KristaTech Core Developers
Durum: Active
Tür: Standard Track (Consensus)
Oluşturulma Tarihi: 2026-06-16
```

> [!NOTE]
> **[KTIP-0015](./KTIP-0015_Reward_Ledger_TR.md) ve [KTIP-0016](./KTIP-0016_Role_Separation_Simplification_TR.md) ile Güncellendi (`v2.4.0.0`, `PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`):** Tarihsel `UPGRADE_POS`, `UPGRADE_ADAM`, `UPGRADE_POMBL` ve `UPGRADE_MODELD` bayrakları `3`-enum `UpgradeIndex` yapısında (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`) tek bir **`UPGRADE_MODELD`** (`"ModelD"`, Mainnet/Testnet/Regtest'te blok `200`; Mainnet'te `600` onay Stake Min Depth v2 -> PoS `#602+`; **Mainnet `202+`**, Testnet/Regtest `201+` bloklarında `M >= 5` iken 1-blok gecikmeli `"KTLQ"` makbuzları) altında birleştirilmiş; eski `UPGRADE_HARDENING_V4`, `ADAM_MODELD_MAX_CONSENSUS_THRESHOLD` ve `nAdamThresholdBootstrapLimit` alanları kaldırılmıştır. **3 katmanlı rol ayrımı** altında `vAdamCoordinatorSig` yalnızca Aktif Masternode'lar (`4.200 KRISTA` KTDIP3; birincil `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` ve `>= 2` MN varken `45s` `GetAdamFallbackCoordinatorCandidates` devri) tarafından imzalanır; Masternode'lar `vAdamMiners` dışına alınmış ve `10 KRISTA PoW-Lock` kaldırılmıştır (`bad-txns-powlock-deprecated`). ADAM doğrulaması **`10` koltuklu** madenci komitesini (`5 Coin-Lock + 5 Free Entry`) temel `nAdamThresholdModelD = 5` eşiğiyle (Mainnet/Regtest; Testnet `3`, `120s` sonrası `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`'e gevşer), `2/3` BFT `vQuorumSig` (`floor(2N/3)+1`) ve `BASE_NETWORK` `rewarddb` üzerinden kararlı `45 / 35 / 20` (`M < 25` LLMQ ramp-in ile) ödül dağıtımıyla birlikte denetler.

## Özet
Bu öneri, KRISTA ağında işbirlikçi Proof-of-Stake (PoS) blokları için uygulanan **PoMBL (Proof of Masternode and Block Lock)** çift imza doğrulama kuralını tanımlamaktadır. PoMBL, Proof-of-Stake (PoS) yükseltme yüksekliğinden itibaren üretilen her PoS bloğunun (`IsProofOfStake()`) iki farklı imza türü altında kilitlenmesini zorunlu kılar: stake edenin imzası (`vchBlockSig`) ve seçilen ADAM Koordinatörünün imzası (`vAdamCoordinatorSig`; ayrıca `UPGRADE_MODELD` aktifleştiğinde `GetTargetQuorumSize` ile `5 -> 9 -> 11 -> 15` ölçeklenen ve `UPGRADE_HARDENING_V4` [Yükseklik `1`] altında `llmq::GetQuorumThreshold(N) = floor(2N/3) + 1` ile `5'te 4`..`15'te 11` [V4 öncesi `5'te 3`..`15'te 8`] eşiği uygulanan dinamik BFT LLMQ `vQuorumSig` — işbirlikçi ADAM PoW blokları ise `vchBlockSig` alanı boş olarak `vAdamCoordinatorSig` ve `vQuorumSig` taşır). Bu imzalardan herhangi biri eksik olan veya geçersiz imza içeren PoS blokları konsensüs doğrulama kuralları tarafından kesin bir şekilde reddedilir.

## Motivasyon
Standart Proof-of-Stake ağlarında, blok üretimi yalnızca kazanan staker cüzdanının gizli anahtarı tarafından belirlenir. Bu model aşağıdaki sorunlara yol açar:
1. **Bencil Staking (Selfish Staking)**: Staker cüzdanlarının gizli zincirler oluşturmak için blokları saklaması.
2. **Onaylayıcı Rüşveti ve Hedefli DoS**: Sıradaki onaylayıcılar önceden bilinebildiği veya tahmin edilebildiği için, ağ saldırılarının veya rüşvet girişimlerinin hedefi haline gelirler.
3. **Nothing-at-Stake**: Rakip birden fazla çatallanma (fork) üzerinde blok başlığı imzalamanın maliyetsiz olması.

PoMBL, staker'ları bir blok yayılmadan önce dinamik olarak seçilen ADAM Koordinatöründen doğrulama kilidi almaya zorlayarak bu sorunları çözer.

## Teknik Özellikler

### 1. Çift İmza Yapısı
`Consensus::UPGRADE_POS` etkinleştiğinde (Mainnet/Testnet üzerinde `nHeight >= 200`, Regtest üzerinde `nHeight >= 251`) üretilen her işbirlikçi PoS bloğu (`src/primitives/block.h` içindeki `CBlock` / `CBlockHeader`) iki bağımsız kriptografik imza alanı içermelidir (işbirlikçi ADAM PoW bloklarında ise `vchBlockSig` boş bırakılarak `vAdamCoordinatorSig` doldurulur):

* `vchBlockSig`: Kazanan coin-stake girdi UTXO'sunun gizli anahtarı kullanılarak staker tarafından oluşturulan Proof-of-Stake blok imzası. Nihai blok başlığı hash değerini imzalar.
* `vAdamCoordinatorSig`: Belirlenimci hibrit BLS12-381 + ECDSA fallback imza şeması kullanılarak seçilen ADAM Koordinatörü tarafından oluşturulan koordinatör imzası. *Koordinatör imzasının kendisi ve varsa Versiyon 12'deki LLMQ imzası (`vQuorumSig`) hariç tutularak* hesaplanan blok başlığı hash değerini imzalar.

---

### 2. Doğrulama Kuralları
İşbirlikçi bir PoS bloğu doğrulayıcı düğümler tarafından işlendiğinde (`src/main.cpp` içindeki `CheckBlock()`), aşağıdaki doğrulama sırası zorunlu kılınır:

#### A. Proof-of-Stake Doğrulaması
1. `coinstake` işleminin yapısını doğrulayın.
2. Staking kernel hash değerinin hedef zorluğu karşıladığını doğrulayın:

   $$\text{kernelHash} < \left\lfloor \frac{W_{\text{total}}}{100} \right\rfloor \times \text{Target}$$

3. Stake edenin blok imzasını (`vchBlockSig`), kazanan coinstake UTXO'sunun açık anahtarına karşı doğrulayın.

---

#### B. ADAM Quorum Doğrulaması
1. `SelectAdamNodes()` aracılığıyla o blok yüksekliği için seçilen madenciler listesini sorgulayın ve `nTimeElapsed >= 60 sn` sonrasında gerçekleşen yedek doğrulayıcı devirlerini bloğun `CCoinsViewCache* pView` görünümüne karşı `ValidateAdamCommitteeForTime()` ile doğrulayın.
2. `vAdamSolutions` boyutunun seçilen madenci sayısıyla eşleştiğini doğrulayın.
3. `vAdamSolutions` dizisi üzerinde döngü gerçekleştirerek geçerli, boş olmayan, imzalı kısmi PoW çözümlerini sayın.
4. Geçerli çözümlerin sayısının gerekli konsensüs eşiğini ($T_{\text{eff}} = \text{GetAdamEffectiveThreshold}(nHeight, nTimeElapsed, nActiveMasternodes)$) karşıladığını doğrulayın:
   - **Temel Eşik (`nTimeElapsed < 120 sn`)**: Mainnet / Regtest üzerinde Model D altında bootstrap sonrasında `8` (`ADAM_MODELD_MAX_CONSENSUS_THRESHOLD = 8`; Model D öncesinde `7`, Testnet üzerinde `3`). Bootstrap süresince (`nHeight < nAdamThresholdBootstrapLimit`) Model D + `UPGRADE_HARDENING_V4` (Yükseklik `1`) kapsamında `GetAdamThreshold`, aktif Masternode sayısı `nActiveMasternodes >= 8` olduğu anda doğrudan **`8`** eşiğini zorunlu kılar (yalnızca aktif MN `< 8` iken `5`'e düşer; Testnet'te `3`; Model D / V4 öncesi bootstrap eşiği `5` idi).
   - **Zamana Bağlı Gevşetilmiş Eşik (`nTimeElapsed >= 120 sn`)**: Her `60 sn`'de bir `1` düşürülerek Model D altında `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8` değerine (`> 7` MN-dışı koltuk; bootstrap sonrasında veya aktif MN $\ge 8$ iken en az 1 Aktif Masternode katılımını zorunlu kılar; Model D öncesinde bootstrap sonrası veya aktif MN $\ge 7$ iken `ADAM_MIN_RELAXED_THRESHOLD = 5`; erken bootstrap aşamasında aktif MN Model D'de $< 8$ / öncesinde $< 7$ iken `ADAM_MIN_RELAXED_THRESHOLD_BOOTSTRAP = 3`) kadar gevşetilir.
5. Boş olmayan her bir çözümdeki madenci imzalarını, ilgili komite koltuğunun açık anahtarına (`block.vAdamMiners[i]`) karşı doğrulayın.

---

#### C. Koordinatör İmzası Doğrulaması
1. `SelectAdamNodes()` aracılığıyla o blok yüksekliği için seçilen Koordinatörün açık anahtarını sorgulayın.
2. `vAdamCoordinatorSig` (ve Versiyon 12'de `vQuorumSig`) hariç tutularak blok başlığı hash değerini hesaplayın.
3. `vAdamCoordinatorSig` imzasının, `VerifyBLSWithECDSAFallback()` kullanılarak hesaplanan blok başlığı hash değerini imzalayan beklenen Koordinatörün açık anahtarıyla eşleşen geçerli bir imza olduğunu doğrulayın.

---

### 3. Konsensüs Dayatması
Bir PoS bloğunda doğrulama adımlarından herhangi biri (PoS, ADAM Quorumu veya Koordinatör İmzası) başarısız olursa, blok konsensüs ihlali hatası (`bad-cb-length`, `bad-pos-sig`, `bad-adam-quorum` veya `bad-adam-coord-sig`) ile reddedilir. `vAdamCoordinatorSig` içermeyen tek imzalı PoS blokları kesinlikle geçersizdir.

```mermaid
graph TD
    BlockReceived["PoS Bloğunu Al"] --> CheckPoS["Staker Kernel ve vchBlockSig İmzasını Doğrula"]
    CheckPoS -- "Başarısız" --> Reject["Bloğu Reddet"]
    CheckPoS -- "Başarılı" --> CheckQuorum["ADAM Madenci Çözüm Kuorumunu Doğrula >= T"]
    CheckQuorum -- "Başarısız" --> Reject
    CheckQuorum -- "Başarılı" --> CheckCoordinator["Koordinatör İmzasını Doğrula vAdamCoordinatorSig"]
    CheckCoordinator -- "Başarısız" --> Reject
    CheckCoordinator -- "Başarılı" --> Accept["Bloğu Kabul Et ve İndekse Ekle"]
```

## Geriye Dönük Uyumluluk
* İşbirlikçi PoS çift imza doğrulama kuralları `Consensus::UPGRADE_POS` yüksekliğinde (Mainnet/Testnet üzerinde `200`, Regtest üzerinde `251`) etkinleşir (`Consensus::UPGRADE_ADAM` tüm ağlarda `200` yüksekliğinde, Sürüm 12 başlık serileştirmesi ise `Consensus::UPGRADE_POMBL` yüksekliğinde — Mainnet ve Testnet `200`, Regtest `300` — devreye girer).
* `UPGRADE_ADAM` (`< 200`) öncesindeki bloklar saf PoW bootstrap bloklarıdır ve PoS kernel doğrulamasını ya da koordinatör imzalarını zorunlu kılmaz.

## Referans Uygulama
* Blok ilkel (primitive) sınıf genişletmeleri: `src/primitives/block.h` ve `src/primitives/block.cpp`.
* Staker blok imzalama ve uzaktan koordinatör PoS ortak imzalama/açık artırma (`POSCOORDREQ` / `POSCOORDSIG`, `-poscoordauctionms` `800 ms` varsayılan): `src/blocksignature.cpp` içindeki `SignBlock()`, `src/miner.cpp` içindeki `ThreadStakeMinter()` ve `src/adam/adam_pos_coord.cpp` içindeki `ThreadPoSCoordAuction()` / `SubmitPoSCoordAuctionCandidate()`.
* Doğrulama kuralları: `src/main.cpp` içindeki `CheckBlock()` ve `ContextualCheckBlockHeader()`.
