# KristaTech (KRISTA) Hazine Yönetişim Şartnamesi ve Şeffaflık Standardı (`v2.4.0.0`)

## 1. Amaç ve Temel İlke
Bağımsız bir Layer-1 ağının uzun ömürlü olabilmesi için güvenlik denetimleri (audit), bug bounty programları, halka açık block explorer'lar, seed sunucuları ve borsa entegrasyonları sürdürülebilir bütçe gerektirir. Buna karşın topluluk, hesap vermeyen "kara kutu" geliştirici vergilerine haklı olarak karşı çıkar.

KRISTA bu sorunu yalnızca sözlerle değil, **konsensüs katmanında** çözer: Blok `200`'den itibaren Geliştirici Hazinesi her tam düğüm tarafından doğrulanan **[KTIP-0011](./ktips/KTIP-0011_Sentry_FutureBlocks_Treasury_TR.md) (`SEC-09`) Çift Kriptografik Vesayeti** altında çalışır (`src/validation_treasury.cpp`). Bu yapı şimdi operatörlerin doğrudan kullanabileceği **`treasury` LLMQ imzalama RPC paketi** ve onaylı bütçeleri kilitleyen **zaman-kilitli/çoklu-imzalı MESCAL kasaları** ile tamamlanmıştır.

---

## 2. Zincir Üzeri Hazine Mekaniği (Koda Birebir Uygun)

### 2.1 Adresler, Anahtar ve Aktivasyon Parametreleri
| Parametre | Mainnet | Testnet | Regtest |
|---|---|---|---|
| **Hazine Adresi (`DeveloperFundAddress`)** | `KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP` | `ktEooARF3HdV8w59LUc5jaHrS7GBL7974Uy` | `kt5KNitasi4bEHbQQCrpy6445nJD7uSVNux` |
| **Hazine Anahtarı (`strTreasuryPubKey`)** | `022fde6139ab4727f5a3d60a716ad63c57a417e169ceec2c98cba5498df5e8340f` | `03b4394f...` | `043969b1...` (halka açık test anahtarı) |
| **Yönetişim Başlangıcı (`nTreasuryGovernanceStartHeight`)** | `200` | `200` | `100` |
| **Baz Hazine Ödeme Periyodu (`nTreasuryPayoutInterval`)** | `240` blok (`~2 saat`) | `20` blok | `10` blok |
| **LLMQ Quorum Epoch Penceresi** | `100` blok (`~50 dk`) | `10` blok | `10` blok |

### 2.2 Kesin Gelir Kaynakları (Sıfır Gizli Akış Politikası)
1. **Baz Geliştirici Hazinesi (Brüt Blok Ödülünün `%7,0`'ı):**
   - Blok `2`'den itibaren ayrılır (Period 0'da blok başına `1.19000000 KRISTA`; brüt emisyonla birlikte her çeyrekte `-2,15%` azalır).
   - Mainnet'te durumsuz `240` blokluk epoch'lar halinde ödenir (Period 0'da tam epoch başına `285.60 KRISTA`; `[2..240]` = `284.41 KRISTA`) ve doğrudan `KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP` adresine yazılır.
2. **Sahipsiz Pay Birikimi (`rewarddb` üzerinden `%50`, Kalıcı Yakımla Eşit):**
   - [KTIP-0015](./ktips/KTIP-0015_Reward_Ledger_TR.md) ve [KTIP-0016](./ktips/KTIP-0016_Role_Separation_Simplification_TR.md) (`src/masternode-payments.cpp`) gereğince bir blokta seçilen ADAM madenci koltuğu veya LLMQ imzacı payı sahipsiz kalırsa:
     - **`%50`'si** `OP_RETURN <"KTBRN">` çıktısıyla UTXO üretmeden anında ve geri dönüşsüz yakılır (toplam arzdan düşer),
     - **`%50`'si** ise `DeveloperFundAddress()` hesabına `rewarddb` içinde birikir ve Period 0 eşiğine (`4.20000000 KRISTA`) veya `2.880` blok hareketsizlik sınırına ulaştığında sıfır işlem ücretiyle zincire aktarılır.
   - Herkes canlı UTXO arzını ve hazine bakiyelerini `gettxoutsetinfo`, `getrewardledgerinfo`, `getaccruedreward KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP` ve `treasury info` komutlarıyla anlık doğrulayabilir.

### 2.3 `KTIP-0011` (`SEC-09`) Çift Kriptografik Vesayet
$H \ge nTreasuryGovernanceStartHeight$ yüksekliğinde `DeveloperFundAddress()` UTXO'su harcayan her işlem **`scriptSig` içinde tam 3 minimal push** taşımak zorundadır (`<ecdsaSig> <pubKey> <qsig>`):
1. **Kanonişleştirilmiş İmza Özeti (`txTmp.GetHash()`):** Tüm hazine girdilerindeki `<qsig>` çıkarılarak `<ecdsaSig> <pubKey>` bırakılmış `txTmp` oluşturulur.
2. **Dinamik `2/3` BFT LLMQ Quorum Onayı (`BLSDomain::LLMQ_TREASURY`):** `<qsig>` değeri, `"BLS_SIG_BLS12381G2_XMD:SHA-256_SSWU_RO_NUL_KRISTA_LLMQ_TREASURY_V1_"` domain etiketi altında aktif LLMQ Masternode üyelerinin en az $\lfloor 2N/3 \rfloor + 1$ imzasını (`4/5`, `7/9`, `8/11` veya `11/15`) taşımalıdır.
3. **Hazine Anahtarı ECDSA İmzası (`strTreasuryPubKey`):** `<ecdsaSig> <pubKey>`, sıkı kurallarla (`DERSIG | LOW_S | STRICTENC`) `strTreasuryPubKey` anahtarına karşı doğrulanır.

Özetle: Ne geliştirici (`strTreasuryPubKey`) tek başına fon çıkarabilir, ne de Masternode'lar tek başına el koyabilir.

### 2.4 `strTreasuryPubKey` Soğuk Saklama ve Uzun Vadeli Yol Haritası
- `strTreasuryPubKey` Mainnet'te tekil bir secp256k1 anahtarı olduğu için, çevrimdışı soğuk ortamda ve çok parçalı fiziksel yedeklerle (anahtar kaybının fonu kalıcı kilitlememesi için) muhafaza edilir.
- `v2.4.0.0` protokol kararlılığını bozan gereksiz hard-fork'lardan kaçınmak adına mevcut konsensüs korunur; uzun vadede planlı bir yükseltmede eşikli/Taproot script yapısına geçilebilir. Bugünden itibaren ise onaylanan tüm bütçeler doğrudan halka açık, zaman-kilitli **MESCAL Taproot Kasalarına** yönlendirilebilir (Bölüm 5).

---

## 3. Kamuya Açık Tahsis Çerçevesi ve Erken Dönem Disiplini (`M < 25`)

### 3.1 Hedef Bütçe Tavanları
Onaylanan harcamalar şu üst sınır oranlarına uyar:
- **%40 — Bağımsız Güvenlik Denetimleri ve Bug Bounty:** Dış C++/kriptografi denetimleri, zafiyet bildirim ödülleri ve MESCAL Bug Bounty emanetleri (Kasa B).
- **%30 — Çekirdek Protokol ve Açık Altyapı:** Halka açık Web Block Explorer, Seed düğümleri, imzalı Windows/Linux/macOS sürüm paketleri ve geliştirici hibeleri.
- **%20 — Ekosistem ve Borsa Entegrasyonları:** SDK'lar, izleme araçları, explorer API'leri ve borsa listeleme/likidite altyapısı.
- **%10 — Topluluk ve Eğitim Hibeleri:** Teknik rehberler, yerelleştirme, test kampanyaları ve topluluk araçları.

### 3.2 `M < 25` Erken Dönem Harcama Taahhüdü
Ağın ilk aşamasında (`aktif geçerli KTDIP3 Masternode sayısı M < 25`), kurucu sunucular LLMQ içinde yüksek paya sahiptir. Bu olgunlaşma eşiği geçilene kadar:
- Mainnet Hazinesinden **hiçbir keyfi veya operasyonel harcama yapılmayacaktır.**
- `M < 25` döneminde yapılacak olası her işlem yalnızca:
  1. Dış dünyaca doğrulanabilir **Güvenlik Denetimi / Bug Bounty** ödemeleri/emanetleri, veya
  2. Biriken bakiyenin, kilit açılış yüksekliği ve imzacıları halka açık **zaman-kilitli çoklu-imzalı MESCAL Rezerv Kasasına** (Kasa A) aktarılması ile sınırlıdır.

### 3.3 Aylık Zincir Üzeri Şeffaflık Raporu Formatı
Her ayın 1'inde tek sayfalık raporda şunlar yayınlanır:
1. Güncel `gettxoutsetinfo`, `getrewardledgerinfo` ve `treasury info` çıktıları (UTXO arzı + Baz Hazine bakiyesi + `rewarddb` birikimi).
2. Her harcama işleminin `txid`'si, okunabilir `OP_RETURN` etiketi (ör. `KT-TREASURY:AUDIT-2026-01`), kategori tahsisi ve onaylayan LLMQ `quorumHash` / üye indeksleri.
3. Aktif MESCAL kasalarının Taproot adresleri, derlenen JSON tanımları ve `CLTV` kilit yükseklikleri.

---

## 4. Operatör Yönetişim İş Akışı (`treasury` RPC / CLI)

Mainnet'te LLMQ komitesi her **100 blokta bir (~50 dakika)** döner. İmza toplarken `treasury info` içindeki `blocksUntilNextRotation` değerini kontrol edin ve imza turunu yeni bir rotation sınırından hemen sonra başlatın.

### Adım 1: Teklif Sahibi (Soğuk Hazine Anahtarı Sahibi)
`KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP` UTXO'larını harcayan (`createrawtransaction` yalnızca geçerli base58/bech32 adresleri kabul ettiği için `OP_RETURN` çıktısı `kristatech-tx outscript` ile eklenir) ham işlemi oluşturup ECDSA katmanını imzalar:
```bash
# 1) Ham işlem oluştur ve OP_RETURN teklif etiketini ("KT-TREASURY:AUDIT-01") ekle
RAWTX=$(kristatech-cli createrawtransaction \
  '[{"txid":"<TREASURY_UTXO_TXID>","vout":1}]' \
  '{"<ALICI_VEYA_MESCAL_KASASI>":500.0,"KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP":499.99}')
RAWTX=$(kristatech-tx "$RAWTX" outscript="0:RETURN 'KT-TREASURY:AUDIT-01'")

# 2) strTreasuryPubKey ile ECDSA imzala (2-push kanonik teklif oluşur)
SIGNED=$(kristatech-cli treasury signproposal "$RAWTX")
# SIGNED["hex"] ve hedef spendHeight değerini aktif LLMQ Masternode operatörleriyle paylaş
```

### Adım 2: Bağımsız Masternode Operatörleri (Cüzdansız Hot Node ve Masaüstü Uyumlu)
Her komite üyesi teklifi kendi düğümünde inceler (`ecdsaVerified: true`, çıktı adresleri, tutar, `opReturnText`, `blocksUntilNextRotation`) ve onaylıyorsa `BLSDomain::LLMQ_TREASURY` payını üretir:
```bash
# Aktif LLMQ quorumunu ve bu düğümde yetkili imzacı anahtar olup olmadığını gör
kristatech-cli treasury info <HEDEF_BLOK>

# İşlemi denetle: çıktılar, OP_RETURN açıklaması, ECDSA doğrulaması ve canonicalSigningHash
kristatech-cli treasury inspect "<TEKLIF_HEX>" <HEDEF_BLOK>

# Yerel LLMQ operatör anahtarıyla imzala (Single-IP Multi-MN düğümlerini otomatik algılar)
kristatech-cli treasury signshare "<TEKLIF_HEX>" <HEDEF_BLOK>

# Opsiyonel: Single-IP Multi-MN sunucuda yalnızca tek bir teminat için imzala
kristatech-cli treasury signshare "<TEKLIF_HEX>" <HEDEF_BLOK> "<COLLATERAL_TXID>" <COLLATERAL_VOUT>
```
Operatörler yalnızca dönen `"shares"` JSON nesnelerini (`{"txhash","outidx","sig"}`) paylaşır; hiçbir gizli anahtar dışarı çıkmaz.

### Adım 3: Birleştirici / Yayınlayıcı (Herhangi Bir Senkronize Düğüm)
En az $\text{threshold}$ geçerli pay toplandığında herkes birleştirip doğrulayabilir:
```bash
# Payları doğrula, 99 baytlık CQuorumSignature içine sıkıştır ve son tx'i üret (FINAL["hex"] çıkarılır)
FINAL=$(kristatech-cli treasury combine "<TEKLIF_HEX>" '[{"txhash":"...","outidx":0,"sig":"..."}, ...]' <HEDEF_BLOK>)

# Konsensüs ve policy doğrulamasını FINAL["hex"] üzerinde son kez kontrol et
kristatech-cli treasury verify "<FINAL_HEX>" <HEDEF_BLOK>

# Ağa yayınla
kristatech-cli sendrawtransaction "<FINAL_HEX>"
```

---

## 5. Derleyici Onaylı MESCAL Hazine Kasa Şablonları

Aşağıdaki üç şablon da KristaTech `CMescal` derleyicisiyle (`LEGACY` P2SH, `compilemescaltotaproot` P2TR ve `CMescal::Decompile` çift yönlü dönüşümü) test edilmiş ve doğrulanmıştır.

> [!IMPORTANT]
> **Gerçek Fon Kilitlemeden Önce Örnek Anahtarları Değiştirin:** Aşağıdaki 33 baytlık sıkıştırılmış örnek anahtarlar ve Taproot `internal_pubkey` değeri (tek taraflı key-path harcamasını imkansız kılan BIP-341 NUMS anahtarı `50929b74c1a04954b78b4b6035e97a5e078a5a0f28ec96d547bfee9ace803ac0`), `compilemescaltotaproot` ile anında test edebilmeniz için yerleştirilmiş geçerli eğri noktalarıdır. Mainnet kasası oluştururken tüm imzacı pubkey'lerini ve kilit blok yüksekliklerini gerçek komite anahtarlarıyla değiştirin.

### Kasa A: `3-of-5` Zaman-Kilitli Hazine Rezerv Kasası
Fonların harcanabilmesi için hem belirtilen blok yüksekliğinin geçmesini (`lock-time`) hem de 5 komite üyesinden en az 3'ünün imzasını zorunlu kılar:
```json
{
  "basic": {
    "ReserveUnlockHeight": {
      "role": "lock-time",
      "inputs": [
        { "name": "Lock-Until", "type": "timestamp-or-block-height", "value": 131400 }
      ]
    },
    "ReserveCommittee3of5": {
      "role": "multi-signature",
      "inputs": [
        { "name": "m", "type": "number", "value": 3 },
        { "name": "n", "type": "number", "value": 5 },
        {
          "name": "Signatures",
          "type": "array",
          "value": [
            "031b84c5567b126440995d3ed5aaba0565d71e1834604819ff9c17f5e9d5dd078f",
            "024d4b6cd1361032ca9bd2aeb9d900aa4d45d9ead80ac9423374c451a7254d0766",
            "02531fe6068134503d2723133227c867ac8fa6c83c537e9a44c3c5bdbdcb1fe337",
            "03462779ad4aad39514614751a71085f2f10e1c7a593e4e030efb5b8721ce55b0b",
            "0362c0a046dacce86ddd0343c6d3c7c79c2208ba0d9c9cf24a6d046d21d21f90f7"
          ]
        }
      ]
    }
  },
  "contract": {
    "TreasuryReserveVault": {
      "actions": [
        { "type": "basic", "name": "ReserveUnlockHeight" },
        { "type": "basic", "name": "ReserveCommittee3of5" }
      ]
    }
  },
  "active_contract": "TreasuryReserveVault"
}
```
Taproot (P2TR) adresini üretmek için:
```bash
kristatech-cli compilemescaltotaproot '<VAULT_A_JSON>' "50929b74c1a04954b78b4b6035e97a5e078a5a0f28ec96d547bfee9ace803ac0"
```

### Kasa B: Bug Bounty ve Güvenlik Denetimi Çift Yollu Emanet Kasası
- **`true` dalı (Witness `1`):** Geçerli güvenlik açığı veya audit raporu sonrası `2-of-3` (Araştırmacı + Baş Geliştirici + Bağımsız Denetçi) imzasıyla anında ödeme.
- **`false` dalı (Witness `0`):** Emanet süresi dolduğunda (`262800`), kullanılmamış bütçenin `2-of-2` Hazine Denetçisi tarafından geri alınabilmesi.
```json
{
  "basic": {
    "SelectEscrowBranch": {
      "role": "stack-input"
    },
    "BountyAward2of3": {
      "role": "multi-signature",
      "inputs": [
        { "name": "m", "type": "number", "value": 2 },
        { "name": "n", "type": "number", "value": 3 },
        {
          "name": "Signatures",
          "type": "array",
          "value": [
            "031b84c5567b126440995d3ed5aaba0565d71e1834604819ff9c17f5e9d5dd078f",
            "024d4b6cd1361032ca9bd2aeb9d900aa4d45d9ead80ac9423374c451a7254d0766",
            "02531fe6068134503d2723133227c867ac8fa6c83c537e9a44c3c5bdbdcb1fe337"
          ]
        }
      ]
    },
    "ClawbackLockHeight": {
      "role": "lock-time",
      "inputs": [
        { "name": "Lock-Until", "type": "timestamp-or-block-height", "value": 262800 }
      ]
    },
    "TreasuryClawback2of2": {
      "role": "multi-signature",
      "inputs": [
        { "name": "m", "type": "number", "value": 2 },
        { "name": "n", "type": "number", "value": 2 },
        {
          "name": "Signatures",
          "type": "array",
          "value": [
            "03462779ad4aad39514614751a71085f2f10e1c7a593e4e030efb5b8721ce55b0b",
            "0362c0a046dacce86ddd0343c6d3c7c79c2208ba0d9c9cf24a6d046d21d21f90f7"
          ]
        }
      ]
    }
  },
  "condition": {
    "BountyReleaseOrClawback": {
      "role": "if-condition",
      "expressions": [
        { "type": "basic", "name": "SelectEscrowBranch" }
      ],
      "true": [
        { "type": "basic", "name": "BountyAward2of3" }
      ],
      "false": [
        { "type": "basic", "name": "ClawbackLockHeight" },
        { "type": "basic", "name": "TreasuryClawback2of2" }
      ]
    }
  },
  "contract": {
    "BugBountyAuditEscrow": {
      "actions": [
        { "type": "condition", "name": "BountyReleaseOrClawback" }
      ]
    }
  },
  "active_contract": "BugBountyAuditEscrow"
}
```

### Kasa C: Çeyreklik Kilometre Taşı Dilim Kasası
Onaylanmış hibe/altyapı bütçesini yalnızca belirlenen çeyrek blok yüksekliğinden (`CLTV`) sonra `2-of-3` (Hibe Sahibi + Çekirdek Geliştirici + Topluluk Denetçisi) onayıyla serbest bırakır:
```json
{
  "basic": {
    "TrancheMaturity": {
      "role": "lock-time",
      "inputs": [
        { "name": "Lock-Until", "type": "timestamp-or-block-height", "value": 259200 }
      ]
    },
    "MilestoneSignoff2of3": {
      "role": "multi-signature",
      "inputs": [
        { "name": "m", "type": "number", "value": 2 },
        { "name": "n", "type": "number", "value": 3 },
        {
          "name": "Signatures",
          "type": "array",
          "value": [
            "031b84c5567b126440995d3ed5aaba0565d71e1834604819ff9c17f5e9d5dd078f",
            "024d4b6cd1361032ca9bd2aeb9d900aa4d45d9ead80ac9423374c451a7254d0766",
            "03462779ad4aad39514614751a71085f2f10e1c7a593e4e030efb5b8721ce55b0b"
          ]
        }
      ]
    }
  },
  "contract": {
    "QuarterlyTrancheVault": {
      "actions": [
        { "type": "basic", "name": "TrancheMaturity" },
        { "type": "basic", "name": "MilestoneSignoff2of3" }
      ]
    }
  },
  "active_contract": "QuarterlyTrancheVault"
}
```
