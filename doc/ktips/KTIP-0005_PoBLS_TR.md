```
KTIP: 0005
Başlık: PoBLS (Proof of BLS) Hibrit ECDSA/BLS12-381 İmza Konsensüsü
Yazar: KristaTech Core Developers
Durum: Active
Tür: Standard Track (Consensus)
Oluşturulma Tarihi: 2026-06-16
```

> [!NOTE]
> **[KTIP-0015](./KTIP-0015_Reward_Ledger_TR.md) ve [KTIP-0016](./KTIP-0016_Role_Separation_Simplification_TR.md) ile Güncellendi (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`):** Tarihsel `UPGRADE_DIP3` ve `UPGRADE_HARDENING_V4` bayrakları `3`-enum konsolidasyonunda (`BASE_NETWORK`, `UPGRADE_MODELD`, `UPGRADE_TESTDUMMY`) ayrı `UpgradeIndex` girdileri olmaktan çıkarılmıştır: KTDIP3 deterministik Masternode'lar (BLS12-381 `protx`) ve Free Entry BLS+PoP sabitlemesi Blok `1`'den itibaren **`BASE_NETWORK`** (`ALWAYS_ACTIVE = 0`) altında kalıcıdır; v12 PoBLS koordinatör imzalama ve `2/3` BFT LLMQ birleştirme (`floor(2N/3)+1`: `5'te 4`..`15'te 11`) ise **`UPGRADE_MODELD`** (`200`, 1-blok gecikmeli `"KTLQ"` Mainnet'te `nAdamQuorumEnforcementHeight = 200` nedeniyle `202+`, Testnet/Regtest'te `201+`) ile etkinleşir. **3 katmanlı rol ayrımı** uyarınca `10 KRISTA PoW-Lock` kaldırılmıştır (`bad-txns-powlock-deprecated`); `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` yalnızca **`10` koltuklu** (`5 + 5`) komitedeki `Coin-Lock` (`250 KRISTA`) ve `Free Entry` (`0 KRISTA`) madencilerinde (`M >= 25` iken `%35` net havuz; `M < 25` iken `35% * max(1, M) / 25` erken-MN LLMQ kademeli geçişi ile kullanılmayan pay 1:1 ADAM havuzuna aktarılır) yer alırken, Aktif Masternode'lar (`4.200 KRISTA`, tavan `150`) yalnızca LLMQ (en fazla `%35`), Pasif MN (`%10`) ve PoBLS Koordinatörlüğü (`SHA256D(adamSeed || "ADAM_MN_COORD_V6")`, `>= 2` MN varken Aktif MN'ler üzerinde `45s` XOR sıralı `GetAdamFallbackCoordinatorCandidates` devri, `%3` PoS Koordinatör payı) yürütür ve tüm paylar **`45 / 35 / 20`** modelinde `rewarddb` (`KTIP-0015`) ile ödenir.

## Özet
Bu teklif, KRISTA ağında uygulanan hibrit ECDSA/BLS12-381 kriptografik yetkilendirme ve imza mekanizması olan **PoBLS (Proof of BLS)** protokolünü tanımlamaktadır. PoBLS, doğrulayıcı düğümlerin (validator nodes), ağın standart secp256k1 (ECDSA) adres altyapısıyla kimlik bağını ve uyumluluğunu korurken, BLS12-381 eğrisini kullanarak deterministik imzalama işlemlerini (blok koordinatör imzaları ve VRF seed kanıtları gibi) gerçekleştirmesine olanak tanır.

## Motivasyon
Standart kriptografik konsensüste:
1. **ECDSA İmzaları** (secp256k1 eğrisi üzerinde) deterministik değildir (RFC 6979 kullanılmadığında) ve imza birleştirmeyi (signature aggregation) desteklemez. Bu durum, onları ölçeklenebilir quorum'lar veya grinding (manipülasyon) saldırılarının önlenmesi gereken öngörülemez Doğrulanabilir Rastgele Fonksiyonlar (VRF) için elverişsiz kılar.
2. **BLS12-381 İmzaları** deterministiktir ve eşleme dostudur (pairing-friendly), bu da onları VRF'ler ve birleşik imzalar için ideal kılar.
3. Ancak, KRISTA ağının kimlik katmanları, cüzdanları ve masternode kayıtları secp256k1 üzerine kuruludur.

PoBLS, bir BLS anahtarının yetkilendirmesini bir ECDSA imzasıyla kanıtlayan ve mesajları bir BLS imzasıyla doğrulayan çift imzalı bir yetkilendirme şeması uygulayarak bu iki eğriyi birleştirir.

## Spesifikasyon

### 1. Anahtar Türetimi ve Eşleme (Pairing)
Her aktif doğrulayıcı (Masternode veya kayıtlı madenci), standart bir secp256k1 özel anahtarına ($s_{\text{ECDSA}}$) ve açık anahtarına ($P_{\text{ECDSA}}$) sahiptir.

PoBLS konsensüsüne katılmak için:
1. Düğüm, 32 baytlık `secp256k1` özel anahtarından RFC uyumlu `blst::SecretKey::keygen` (`src/crypto/bls.cpp` içindeki `DeriveBLSFromCKey`) veya bağlama duyarlı `DeriveEphemeralBLSFromCKey(key, contextHash)` aracılığıyla deterministik olarak bir BLS12-381 özel anahtarı ($s_{\text{BLS}}$) türetir:

   $$
   s_{\text{BLS}} = \text{BLST}\underline{\hspace{0.4em}}\text{KeyGen}(s_{\text{ECDSA}})
   $$

2. Karşılık gelen sıkıştırılmış 48 baytlık BLS12-381 açık anahtarı $P_{\text{BLS}}$, $G_1$ grubu üzerinde bir nokta olarak hesaplanır:

   $$P_{\text{BLS}} = s_{\text{BLS}} \times G_1$$

   Burada $G_1$, BLS12-381 eğrisi üzerindeki $G_1$ alt grubunun üretecidir (generator).

3. Türetilen BLS açık anahtarını düğümün `secp256k1` kimliğine bağlamak ve açık anahtar sahteciliği (public key spoofing) saldırılarını önlemek için, düğüm türetilen $P_{\text{BLS}}$ değerinin çift-SHA256 özetini `secp256k1` özel anahtarını kullanarak imzalar:

   $$\text{sig}_{\text{auth}} = \text{Sign}_{\text{ECDSA}}(\text{Hash}(P_{\text{BLS}}), s_{\text{ECDSA}})$$

   Ayrıca düğümün ilk geçerli zincir üstü katılımında $(P_{\text{ECDSA}} \mapsto P_{\text{BLS}})$ eşleşmesi LevelDB üzerinde sabitlenir (`PinBLSPubKey` / `GetPinnedBLSPubKey`); böylece sonradan BLS anahtar rotasyonu veya VRF/bilet öğütme (grinding) saldırıları engellenir. `UPGRADE_HARDENING_V4` (Yükseklik `1`) kapsamında `PinnedBLSEntry`, `nHeight` yanında `blockHash` bilgisini de saklar ve `MakeActiveChainPinPredicate` (`PinActivePredicate`) aracılığıyla çatala duyarlı (fork-aware) değerlendirilir; böylece kopmuş/eski çatal dallarındaki sabitlemeler aktif zincirle çakışmaz. Ayrıca V4 altında Coin-Lock, Fonlu PoW-Lock ve Zero-Coin kayıt çıktıları da `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` ile zincir üstünde sabitlenir (`VerifyAdamOrDip3Signature` bire bir bağlamı zorunlu kılar).

---

### 2. Mesaj İmzalama
Bir $M$ mesajı imzalanırken (bir blok başlığı hash'i veya önceki VRF rolling seed'i gibi):
1. Düğüm, G2 grubu üzerinde bir BLS12-381 imzası ($\text{sig}_{\text{BLS}}$) oluşturur:

   $$\text{sig}_{\text{BLS}} = \text{Sign}_{\text{BLS}}(M, s_{\text{BLS}})$$

2. Elde edilen hibrit imza yükü (payload) şu veri grubundan (tuple) oluşur:

   $$\text{HybridSignature} = \left(\text{sig}_{\text{BLS}}, P_{\text{BLS}}, \text{sig}_{\text{auth}}\right)$$

---

### 3. Doğrulama Protokolü (`VerifyBLSWithECDSAFallback`)
Bir hibrit imza, beklenen doğrulayıcının secp256k1 açık anahtarına ($P_{\text{ECDSA}}$) karşı doğrulanırken:

```mermaid
graph TD
    Start["Hibrit İmzayı Doğrula"] --> CheckECDSA["sig_auth imzasının P_ECDSA ile SHA256D(P_BLS) üzerinde geçerli ECDSA imzası olduğunu doğrula"]
    CheckECDSA -- "Başarısız" --> Reject["İmzayı Reddet"]
    CheckECDSA -- "Başarılı" --> CheckBLS["sig_BLS imzasının P_BLS altında M mesajı için geçerli BLS imzası olduğunu doğrula"]
    CheckBLS -- "Başarısız" --> Reject
    CheckBLS -- "Başarılı" --> Accept["İmzayı Kabul Et"]
```

1. **Adım 1: Yetkilendirme Kontrolü**:
   $\text{sig}_{\text{auth}}$ imzasının, $P_{\text{ECDSA}}$ açık anahtarı kullanılarak $\text{Hash}(P_{\text{BLS}})$ ($P_{\text{BLS}}$ verisinin çift-SHA256 özeti) üzerinde oluşturulmuş geçerli bir secp256k1 ECDSA imzası olduğunu doğrulayın.
   Eğer bu kontrol başarısız olursa, doğrulama durdurulur ve `false` döner. Bu durum, bir saldırganın kendi oluşturduğu fakat düğümün kimlik anahtarı ile yetkilendirmediği bir açık anahtarı kullanarak geçerli bir BLS imzası üretmesini engeller.

2. **Adım 2: BLS Doğrulaması**:
   $\text{sig}_{\text{BLS}}$ imzasının, $P_{\text{BLS}}$ açık anahtarı kullanılarak $M$ mesajının imzalandığı geçerli bir BLS12-381 imzası olduğunu doğrulayın.
   İmza, eşleme (pairing) yöntemiyle doğrulanır:

   $$e(\text{sig}_{\text{BLS}}, G_1) == e(H_2(M), P_{\text{BLS}})$$

   Burada $H_2(M)$, mesajı G2 grubu üzerindeki bir noktaya eşleyen hash-to-curve fonksiyonudur ve $e$ ise bilineer eşleme (bilinear pairing) operatörüdür.

Her iki kontrol de başarıyla tamamlanırsa (ve daha önce sabitlenmişse $P_{\text{BLS}}$ değeri aktif dal üzerindeki `GetPinnedBLSPubKey(..., MakeActiveChainPinPredicate(...))` kaydıyla / V4 kayıt havuzu sabitlemesiyle eşleşirse), hibrit imza geçerlidir.

---

### 4. PoBLS Bilet Türetimi ve XOR Mesafe Sıralaması
Her geçerli ADAM kısmi çözümü bir `CBLSSignedData` yükü $(P_{\text{BLS}, i}, \text{sig}_{\text{BLS}, i}, \text{sig}_{\text{auth}, i})$ barındırır. `ExtractPoBLSTicketFromSolution` (`src/adam/adam_election.cpp`) bu yükten deterministik 256-bitlik bir piyango bileti $T_i$ türetir:

$$T_i = \text{SHA256D}\left(P_{\text{BLS}, i} \mathbin{\Vert} \text{sig}_{\text{BLS}, i} \mathbin{\Vert} H\right)$$

Blok hedefi $T_{\text{target}} = \text{SHA256D}(\text{Seed}_H \mathbin{\Vert} H)$ (`ComputePoBLSTarget`) değerine karşı `ComputePoBLSXORDistance` fonksiyonu $D_i = |T_i \oplus T_{\text{target}}|$ metrik mesafesini hesaplar ve `RankValidatorsByPoBLSDistance` fonksiyonu deterministik yedek koordinatör rotasyonu (`GetAdamFallbackCoordinatorForSlot`) için seçilmiş doğrulayıcıları (`UPGRADE_HARDENING_V4` altında `ADAM_VRF_KEY_MATURITY = 100` blok olgunlaşmış anahtarlara öncelik vererek) artan $D_i$ mesafesine göre sıralar.

## Geriye Dönük Uyumluluk
* PoBLS imzaları, blok yüksekliği `200`'den itibaren başlayan tüm Sürüm 11 ve Sürüm 12 bloklarındaki VRF kanıtları (`vAdamVRFProof`), Koordinatör imzaları (`vAdamCoordinatorSig`) ve madenci kısmi çözümleri (`vAdamSolutions`) için zorunludur.
* **KTDIP3 Saf Operatör BLS (`KTIP-0014`)**: `UPGRADE_DIP3` (Mainnet ve Testnet'te `1`) aktifken deterministik Masternode'lar blokları ve VRF kanıtlarını `PinBLSPubKey` olmadan yalnızca operatör BLS anahtarıyla imzalar (`SignBLSOperatorOnly`, `ecdsaSig` boş bırakılır); bu imzalar eski / `Coin-Lock` / `PoW-Lock` doğrulayıcılarıyla birlikte `VerifyAdamOrDip3Signature` üzerinden tekdüze doğrulanır.
* Yükseklik 200'den önceki eski blok hash'leri PoBLS kullanmaz.

## Referans Uygulama
* Türetme, anahtar sabitleme (pinning) ve hibrit imza rutinleri: `src/crypto/bls.h` ve `src/crypto/bls.cpp`.
* VRF kanıtı serileştirme, PoBLS bilet XOR sıralaması ve doğrulama (`VerifyAdamOrDip3Signature`): `src/adam.h`, `src/adam/adam_election.cpp` ve `src/adam/adam_puzzle.cpp`.
* Dinamik BFT LLMQ (`5 -> 9 -> 11 -> 15` ölçekli, `UPGRADE_HARDENING_V4` [Yükseklik `1`] altında `llmq::GetQuorumThreshold(N) = floor(2N/3) + 1` ile `5'te 4`'ten `15'te 11`'e; V4 öncesi `5'te 3`'ten `15'te 8`'e) BLS12-381 imza birleştirme: `src/llmq.h` ve `src/llmq.cpp`.
