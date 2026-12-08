```
KTIP: 0003
Başlık: PoMPA Ağırlık Modeli ve Çift Madencilik (PoMPA Weight & Dual Mining)
Yazar: KristaTech Core Developers
Durum: Active
Tür: Standard Track (Consensus)
Oluşturulma Tarihi: 2026-06-16
```

> [!NOTE]
> **[KTIP-0015](./KTIP-0015_Reward_Ledger_TR.md) ve [KTIP-0016](./KTIP-0016_Role_Separation_Simplification_TR.md) ile Güncellendi (`v2.4.0.0`, `PROTOCOL_VERSION = 71011`, `MIN_PEER_PROTO_VERSION = 71010`):** Tarihsel `UPGRADE_POS`, `UPGRADE_POMBL` ve `UPGRADE_MODELD` bayrakları (`BIP65` CLTV, Time Protocol v2, P2PKH blok imzaları ve Stake Min Depth v2 [Mainnet'te `600` onay -> PoS `#602+` itibarıyla canlı; Testnet `30`] dahil), `3`-enum `UpgradeIndex` yapısında (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`) **`UPGRADE_MODELD`** (`"ModelD"`, Mainnet/Testnet/Regtest'te blok `200`) altında birleştirilmiş; eski `UPGRADE_FAIRNESS` ve `UPGRADE_HARDENING_V4` bayrakları kaldırılmıştır. Çekirdek `PoS (1x) + canlı öz-yenilemeli PoL (1x–3x)` stake ağırlıkları ve `2/3` BFT LLMQ kurul imzalama (`floor(2N/3)+1`) mekanizması korunmuştur; ancak **3 katmanlı rol ayrımı** ve kararlı **`45 / 35 / 20`** net ödül paylaşımı (`BASE_NETWORK` `rewarddb` mutabakatlı) kapsamında Çift Madencilik artık PoS Staker (`%17` + tx ücretlerinin `%100`'ü anında) ile MN PoBLS Koordinatörünü (`%3` birikimli), **`10` koltuklu** MN-dışı ADAM madenci komitesi (`5 Coin-Lock + 5 Free Entry`, `%35+` net havuz; `10 KRISTA PoW-Lock` `bad-txns-powlock-deprecated` ile kaldırıldı) ve `%45` kararlı Masternode havuzu (`%10` Pasif MN + Mainnet `202+` / Testnet & Regtest `201+` yüksekliğinde 1-blok gecikmeli `"KTLQ"` imzacı LLMQ `%35`'e kadar; `M < 25` iken `%35 * max(1, M) / 25` ve artığı 1:1 ADAM madencilerine aktarılır) ile eşleştirir.

## Özet
Bu öneri, **PoMPA (Proof of Multi-Proof Algorithm)** ağırlık modelini ve **Çift Madencilik (Dual Mining)** konsensüs mekanizmasını tanımlamaktadır. PoMPA, standart Proof-of-Stake (PoS, `1x`) üzerine `UPGRADE_FAIRNESS` (Yükseklik `1`) altında canlı kilit koruyan **Proof of Lock (`PoL`, `3x`'e kadar)** ağırlığını ekler *(gönüllü `PoB 6x` ve `PoM 1,25x` çarpanları `v2.0.0.1` / `PROTOCOL_VERSION = 71001` ile kaldırılmıştır)*. Çift Madencilik, PoS staking ile ADAM işbirlikçi PoW madenciliğinin paralel çalışmasını güvence altına alır.

## Motivasyon
Standart PoS ağları, aşağıdakiler dahil olmak üzere çeşitli konsensüs güvenlik açıklarına sahiptir:
1. **Nothing-at-Stake**: Onaylayıcılar (validators), rakip çatallanmalar üzerinde aynı anda sıfır maliyetle blok imzalayabilir ve bu da çatallanmanın çözülmesini zorlaştırır.
2. **Servet Merkezileşmesi**: En zengin staking cüzdanlarının blok üretimini domine etmesi.
3. **Düşük Ekonomik Hız**: Coinleri cüzdanda pasif olarak tutmanın yüksek oranda ödüllendirilmesi, aktif ağ katılımını veya kilitlenmeleri caydırır.

PoMPA; pasif kilitsiz bakiye yerine gönüllü zaman kilitlemeyi (`PoL`) ödüllendiren bir staking ağırlık modeli sunarken, Çift Madencilik ise Nothing-at-Stake sorununu tamamen çözmek için fiziksel PoW'u PoS bloklarına bağlar.

## Teknik Özellikler

### 1. PoMPA Dinamik Ağırlık Modeli
Staking kernel hedef değerlendirmeleri (`src/kernel.cpp` içindeki `CStakeKernel::CheckKernelHash()`), `Consensus::UPGRADE_POMBL` aktifleştiğinde (Mainnet ve Testnet'te `200`, Regtest'te `300`) `CalculateMPAWeight()` aracılığıyla hesaplanan bir staking ağırlık çarpanı kullanır. `v2.0.0.1` (`71001`) itibarıyla `CalculateMPAWeight()`, `nHeight >= 2280` taşma korumasıyla **`1. PoL (3x'e kadar, canlı yenilenebilir CLTV/CSV) -> 2. PoS (1x)`** önceliğini uygular:

$$
W_{\text{effective}} \in \left\lbrace W_{\text{PoL}}, W_{\text{PoS}} \right\rbrace
$$

Her kademe aşağıda tanımlanmıştır:

#### A. Proof of Stake (PoS - Temel Ağırlık)
Temel ağırlık, cüzdanda tutulan kilitsiz, standart coin miktarına karşılık gelir:

$$W_{\text{PoS}} = \text{Amount}$$

---

#### B. Proof of Lock (PoL - Canlı Kilit Koruyucu Zaman Kilidi Bonusu)
Mutlak (`OP_CHECKLOCKTIMEVERIFY`) veya göreceli (`OP_CHECKSEQUENCEVERIFY`) script zaman kilitleri kullanılarak $L$ blok süresi boyunca kilitlenen coinler bir kilit çarpanı alır:

$$W_{\text{PoL}} = \text{Amount} \times \left(1 + \gamma \cdot \min\left(\frac{L}{L_{\text{MAX}}}, 1.0\right)\right)$$

Burada:
* $\gamma = 2.0$, maksimum %200 bonusu temsil eder (3 kata kadar ağırlık çarpanı sağlar).
* $L_{\text{MAX}} = 50,000$ blok, ödüllendirilen maksimum kilit süresini temsil eder.
* `UPGRADE_FAIRNESS` (Yükseklik `1`) kapsamında **canlı `TX_CLTV_TIMELOCK` kendi kendini yenileme** özelliği sayesinde, olgunlaşmış bir CLTV UTXO'su (`OP_CLTV` kilit yüksekliği henüz dolmadan bile) `vout[1].scriptPubKey == prevout.scriptPubKey` ve `vout[1].nValue >= prevout.nValue` şartlarını sağlayan tek-girdili coinstake üreterek anapara ve kilit betiğini koruyup stake edebilir.

---

#### C. Kaldırılan Çarpanlar (`PoB 6x` ve `PoM 1,25x` — `71001`'de Kaldırıldı)
* **Gönüllü `PoB` (`6x`)** ve **`PoM` (`1,25x`)** çarpanları `v2.0.0.1` (`PROTOCOL_VERSION = 71001`) ile lansman öncesinde sadeleştirilerek kaldırılmıştır. `CoinBase` / `CoinStake` çıktılarındaki sahipsiz Model D paylarının otomatik protokol yakımı `nMoneySupply` toplamından kalıcı biçimde düşülmeye devam eder; aktif Masternode'lar ise Seçenek A Model D altında doğrudan **%10 Pasif MN**, **%10 LLMQ** ve **8/15 Doğrulayıcı** konsensüs ödülleri alır.

---

### 2. Çift Madencilik ve Staking Entegrasyonu
Çift Madencilik (Dual Mining), PoS blok doğrulamasını ADAM işbirlikçi PoW çözücü ile birleştirir (işbirlikçi ADAM PoW bloklarıyla paralel çalışır ve `UPGRADE_MODELD` aktifleştiğinde ebeveyn blok türüne göre dönüşümlü `2.500 ms` `ADAM_SLOT_PRIORITY_WINDOW_MS` slot açılış önceliği ile `v2.4.0.0` en iyi çekirdek UTXO seçimi + `src/adam/adam_pos_coord.cpp` üzerinden birleşik `800 ms` varsayılan `-poscoordauctionms` koordinatör PoS açık artırmasını [`2.000 ms` tavan] uygular). İşbirlikçi bir PoS bloğu (`IsProofOfStake()`) ancak şu durumlarda ağ tarafından kabul edilir:
1. Staking kernel kontrolü hedef zorluğu karşılıyorsa:

   $$\text{kernelHash} < \left\lfloor \frac{W_{\text{total}}}{100} \right\rfloor \times \text{Target}$$

2. Blok başlığı, seçilen ADAM madencilerinden gelen geçerli, imzalanmış kısmi PoW çözümlerinin bir kuorumunu (quorum) içeriyorsa.
3. PoS bloğu, stake edenin anahtarı (`vchBlockSig`) ve seçilen ADAM koordinatörünün anahtarı (`vAdamCoordinatorSig`, ayrıca `UPGRADE_MODELD` aktifleştiğinde `GetTargetQuorumSize` ile `5 -> 9 -> 11 -> 15` ölçeklenen ve `UPGRADE_HARDENING_V4` [Yükseklik `1`] altında `llmq::GetQuorumThreshold(N) = floor(2N/3) + 1` ile `5'te 4`..`15'te 11` [V4 öncesi `5'te 3`..`15'te 8`] eşiği aranan dinamik BFT LLMQ `vQuorumSig` imzası) ile imzalanmışsa.

## Geriye Dönük Uyumluluk
* PoMPA ağırlıkları ve Çift Madencilik, blok yüksekliğine bağlı olarak koşullu şekilde etkinleştirilir:
  - PoS staking Mainnet/Testnet üzerinde `200`, Regtest üzerinde `251` blok yüksekliğinde etkinleşir (`Consensus::UPGRADE_POS`).
  - Standart Mod Sürüm 12 blok serileştirmesi (`Consensus::UPGRADE_POMBL`) Mainnet ve Testnet üzerinde `200`, Regtest üzerinde `300` yüksekliğinde etkinleşir.
* `UPGRADE_POS` öncesindeki eski PoW bloklarında PoMPA ağırlıkları değerlendirilmez.

## Referans Uygulama
* Ağırlık hesaplamaları ve kernel doğrulaması: `src/kernel.cpp` içindeki `CalculateMPAWeight()`, `CStakeKernel::CheckKernelHash()` ve `CheckProofOfStake()`.
* Staking madencilik iş parçacığı: `src/miner.cpp` içindeki `ThreadStakeMinter()`.
* Coinbase ve coinstake işlem doğrulaması: `src/main.cpp` içindeki `CheckBlock()`.
