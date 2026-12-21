```
KTIP: 0001
Başlık: KTIP Süreci (KTIP Process)
Yazar: KristaTech Core Developers
Durum: Active
Tür: Process
Oluşturulma Tarihi: 2026-06-16
```

## Özet
Bu belge, KristaTech İyileştirme Önerisi (KTIP) sürecini tanımlamaktadır. Bir KTIP; KristaTech topluluğuna bilgi sağlayan, KristaTech için yeni bir özelliği, süreçlerini veya ortamını açıklayan bir tasarım belgesidir.

## Motivasyon
KristaTech; ağ iyileştirmelerini, protokol değişikliklerini ve konsensüs güncellemelerini tanıtmak, tartışmak ve belgelemek için standartlaştırılmış, şeffaf ve yapılandırılmış bir sürece ihtiyaç duyar. KTIP sürecini kurarak, teknik özelliklerin ayrıntılı bir şekilde sunulmasını, geriye dönük uyumluluğun değerlendirilmesini ve uygulama ayrıntılarının geliştiriciler ile ağ katılımcıları için arşivlenmesini sağlıyoruz.

## KTIP Türleri
KTIP'leri üç farklı kategoride sınıflandırıyoruz:
1. **Standart Yolda (Standard Track)**: Çekirdek protokolü, blok doğrulama kurallarını, konsensüs parametrelerini, kriptografik ilkelere (primitives), P2P ağ serileştirmesini veya RPC arayüzünü etkileyen her türlü değişiklik.
2. **Bilgilendirici (Informational)**: Ekosistem, geliştiriciler ve madencilik havuzları için yararlı yönergeler, tasarım şablonları veya genel bilgiler.
3. **Süreç (Process)**: Geliştirme iş akışını, kod derleme yönergelerini, sürekli entegrasyon (CI) hattını veya belgelendirme yapılarını değiştirmeye yönelik öneriler.

## KTIP Yaşam Döngüsü
Bir KTIP, ömrü boyunca aşağıdaki durumlardan geçer:

```mermaid
stateDiagram-v2
    [*] --> Draft : Yazar taslağı sunar
    Draft --> Proposed : Akran denetimi talep edilir
    Proposed --> Active : Testnet/Regtest üzerinde konuşlandırıldı
    Proposed --> Rejected : Terk edildi veya reddedildi
    Active --> Final : Konsensüs yüksekliği ile Mainnet'te etkinleştirildi
    Active --> Rejected : Geri alındı/Değiştirildi
```

* **Taslak (Draft)**: Öneri hazırlık aşamasındadır ve yazarlar tarafından aktif olarak düzenlenmektedir.
* **Önerilen (Proposed)**: Öneri tamamlanmış, resmi olarak sunulmuş ve çekirdek geliştiriciler ile topluluk tarafından inceleme sürecindedir.
* **Aktif (Active)**: Öneri onaylanmış ve uygulaması Testnet ve Regtest ortamlarında test edilmek üzere devreye alınmıştır.
* **Nihai (Final)**: Öneri, deterministik bir `Consensus::UPGRADE_*` blok yüksekliği tetikleyicisi aracılığıyla Mainnet üzerinde başarıyla etkinleştirilmiştir.
* **Reddedildi (Rejected)**: Güvenlik açıkları, fikir birliği eksikliği veya daha üstün bir öneriyle değiştirilmesi nedeniyle öneri etkinleştirilmeden kapatılmıştır.

## Belge Şablonu
Her KTIP, bir üst bilgi bloğu ile başlamalı (bir metin bloğu içinde) ve aşağıdaki yapılandırılmış bölümleri içermelidir:
1. **Abstract (Özet)**: Önerilen değişikliğin kısa bir teknik özeti (200 kelimenin altında).
2. **Motivation (Motivasyon)**: Mevcut protokolün neden yetersiz olduğunu ve güncellemenin neden gerekli olduğunu açıklayan gerekçe.
3. **Specification (Teknik Özellikler)**: Matematiksel formüller, veri yapıları, durum makineleri ve konsensüs parametreleri dahil olmak üzere önerinin kesin teknik ayrıntıları.
4. **Backward Compatibility (Geriye Dönük Uyumluluk)**: Güncellemenin eski düğümler üzerindeki etkisinin değerlendirilmesi (örn. Soft Fork veya Blok Yüksekliği Kapılı Hard Fork).
5. **Reference Implementation (Referans Uygulama)**: Spesifikasyonu uygulayan pull request'lere, commit'lere veya kaynak kod dosyalarına bağlantılar.

## Aktif KTIP Dizini

| KTIP | Başlık | Tür | Durum | Belgeler |
| :--- | :--- | :--- | :--- | :--- |
| **KTIP-0001** | KTIP Süreci | Process | Active | [EN](KTIP-0001_KTIP_Process.md) / [TR](KTIP-0001_KTIP_Process_TR.md) |
| **KTIP-0002** | ADAM İşbirlikçi Konsensüsü | Standard Track (Consensus) | Active | [EN](KTIP-0002_ADAM.md) / [TR](KTIP-0002_ADAM_TR.md) |
| **KTIP-0003** | PoMPA Ağırlık Modeli ve Çift Madencilik | Standard Track (Consensus) | Active | [EN](KTIP-0003_PoMPA_Dual_Mining.md) / [TR](KTIP-0003_PoMPA_Dual_Mining_TR.md) |
| **KTIP-0004** | PoMBL Çift İmza Doğrulama Kuralları | Standard Track (Consensus) | Active | [EN](KTIP-0004_PoMBL.md) / [TR](KTIP-0004_PoMBL_TR.md) |
| **KTIP-0005** | PoBLS Hibrit ECDSA/BLS12-381 İmza Konsensüsü | Standard Track (Consensus) | Active | [EN](KTIP-0005_PoBLS.md) / [TR](KTIP-0005_PoBLS_TR.md) |
| **KTIP-0006** | Model D Ağ Güncellemesi (LLMQ, Deterministik Kurullar ve Ödül Dağılımları) | Standard Track (Consensus) | Active (KTIP-0015/0016 ile Güncellendi) | [EN](KTIP-0006_Model_D.md) / [TR](KTIP-0006_Model_D_TR.md) |
| **KTIP-0007** | Protokol Ölçeklendirme Güncellemesi (8 MB Blok, 30sn Süre, BIP152) | Standard Track (Consensus) | Active | [EN](KTIP-0007_Scaling_Upgrade.md) / [TR](KTIP-0007_Scaling_Upgrade_TR.md) |
| **KTIP-0008** | MESCAL Bildirimsel Akıllı Sözleşmeleri ve Taproot (P2TR / BIP-350) | Standard Track (Consensus / Script) | Active | [EN](KTIP-0008_MESCAL.md) / [TR](KTIP-0008_MESCAL_TR.md) |
| **KTIP-0009** | Çift Yöntemli Madenci Kaydı ve Kotalar (5 Coin-Lock + 5 Free Entry) | Standard Track (Consensus) | Active (KTIP-0016 ile Güncellendi) | [EN](KTIP-0009_Miner_Registration_Dual_Track.md) / [TR](KTIP-0009_Miner_Registration_Dual_Track_TR.md) |
| **KTIP-0010** | Zincir Üstü Heartbeat Pingleri, Yedek Koltuk Devri, Eşik Gevşetme ve Eşit Emek Teşvikleri | Standard Track (Consensus / Economics) | Active | [EN](KTIP-0010_Consensus_Liveness_Incentives.md) / [TR](KTIP-0010_Consensus_Liveness_Incentives_TR.md) |
| **KTIP-0011** | Sentry Düğüm DDoS Kalkanı, Sınırlı Gelecek Blok Kuyruğu ve LLMQ Hazine Yönetişimi | Standard Track (Network / Governance) | Active | [EN](KTIP-0011_Sentry_FutureBlocks_Treasury.md) / [TR](KTIP-0011_Sentry_FutureBlocks_Treasury_TR.md) |
| **KTIP-0012** | Taproot/CSV/BIP68 Konsensüs Zorunluluğu, P2P/DoS Sıkılaştırması, BIP324 v2 Taşıma, HeadersSyncState ve PSBT | Standard Track (Consensus / Network / Wallet) | Active | [EN](KTIP-0012_Security_BIP324_HeadersSync_PSBT.md) / [TR](KTIP-0012_Security_BIP324_HeadersSync_PSBT_TR.md) |
| **KTIP-0013** | Taproot, `OP_CTV`, `MuSig2`, BIP-371/373 PSBT ve KTDIP3 v3 ile Güvensiz Paylaşımlı Masternode (Rev 3) | Standard Track (Consensus / Masternode / Wallet) | Active (`v2.4.0.0`; Proto `71013` ile genişletildi) | [EN](KTIP-0013_Trustless_Shared_Masternodes.md) / [TR](KTIP-0013_Trustless_Shared_Masternodes_TR.md) |
| **KTIP-0014** | Zincir Üstü Deterministik Masternode'lar (KRISTA-DIP3, v2 Sıcak/Soğuk BLS ve v3 Paylaşımlı MN) | Standard Track (Consensus / Masternode) | Active | [EN](KTIP-0014_Deterministic_Masternodes.md) / [TR](KTIP-0014_Deterministic_Masternodes_TR.md) |
| **KTIP-0015** | Deterministik Birikimli Ödül Defteri ve Otomatik Ödeme (`rewarddb`) | Standard Track (Consensus / Economics) | Active | [EN](KTIP-0015_Reward_Ledger.md) / [TR](KTIP-0015_Reward_Ledger_TR.md) |
| **KTIP-0016** | 3 Katmanlı Rol Ayrımı (`0 -> 250 -> 4.200`), 3-Enum Konsolidasyonu ve Model D `45/35/20` | Standard Track (Consensus / Economics) | Active | [EN](KTIP-0016_Role_Separation_Simplification.md) / [TR](KTIP-0016_Role_Separation_Simplification_TR.md) |
| **KTIP-0017** | KristaTech Katman-2 Tokenizasyon ve Deterministik WASM-Lite Akıllı Sözleşme Makinesi (KRX-L2) | Standard Track (Layer 2 / Smart Contracts / Tokenization) | Draft | [EN](KTIP-0017_L2_Smart_Contract_Machine.md) / [TR](KTIP-0017_L2_Smart_Contract_Machine_TR.md) |
