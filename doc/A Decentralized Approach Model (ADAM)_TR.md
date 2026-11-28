# Ağ Hash Gücünü ve Ödül Dağıtımını Merkeziyetsizleştirmek İçin Blokzincirlerinin PoW Bulmacalarını Çözmeye Yönelik Merkeziyetsiz Bir Yaklaşım Modeli (ADAM)

**Bedri Özgür Güler**  
*bedriguler@gmail.com*  

---

> [!NOTE]  
> *Bu makale, ADAM (A Decentralized Approach Model - Merkeziyetsiz Bir Yaklaşım Modeli) mutabakat mekanizmasının kavramsal çerçevesini ve gerçek üretim uygulamasını sunmaktadır. Aslen Ravencoin'in algoritma tartışmaları için tasarlanan model, KristaTech blokzinciri için tamamen uygulanmış ve uyarlanmıştır.*

---

## Özet

Bu makalede, Özel Entegre Devrelerin (ASIC'ler) ve Alanda Programlanabilir Kapı Dizilerinin (FPGA'ler) blok üretimini domine ettiği Proof-of-Work (PoW) mutabakatlı blokzincirlerindeki hash gücü merkezileşmesinin kaynağını analiz ediyoruz. Geleneksel "hash gücü yarışı" yerine iş birlikçi, dağıtık bir problem çözme modeli koyan merkeziyetsiz bir yaklaşım modeli (ADAM) öneriyoruz. Her blok yuvası için rastgele bir madenci havuzu ve bir koordinatör seçerek, hafif paralelleştirilmiş PoW bulmacaları dağıtarak ve blok hash'ini oluşturmak için sıralı bir hashing zinciri kullanarak ADAM, ASIC üretmenin ekonomik olarak fizibil olmamasını sağlar. Ek olarak, güvenli ve çift imzalı hibrit bir mutabakat topolojisi oluşturmak için bu modeli Proof-of-Stake (PoS) ile entegre ediyoruz.

---

## 1. Giriş

Satoshi Nakamoto’nun orijinal Bitcoin protokolü [1], birden fazla tarafın çift-SHA256 PoW bulmacasını çözmek için yarıştığı rekabetçi bir mücadeleye dayanır. Geçerli bir çözümü ilk yayınlayan taraf blok ödülünü alır. Bu rekabetçi dinamik doğası gereği ölçeği ödüllendirir: Bir madenci ne kadar çok hash gücü kontrol ederse, blok ödülünü kazanma olasılığı o kadar yüksek olur. 

Bu yarış hızlı bir şekilde CPU'lardan GPU'lara, ardından FPGA'lere ve nihayetinde ASIC'lere geçti. Çeşitli projeler, bellek gereksinimlerini artırarak veya hashing sırasını dinamik olarak değiştirerek (örneğin X16R) [2] "ASIC-dirençli" algoritmalar tasarlamaya çalışmaktadır. Ancak, bir kripto para birimi yeterince yüksek bir piyasa değerine ulaştığında, özel ASIC'ler geliştirmek son derece karlı hale gelir ve bu da ağ hash gücünün kaçınılmaz olarak merkezileşmesine yol açar.

Hash gücü merkezileşmesi ciddi riskler barındırır:
1. **%51 Saldırıları**: Dominant havuzları kontrol eden tekil kuruluşlar veya karteller işlem geçmişini yeniden yazabilir.
2. **Ekonomik Dışlanma**: Standart donanımlar (CPU'lar/GPU'lar) kullanan bireysel madenciler sistem dışına itilir ve bu da ağ dağılımını azaltır.
3. **EKOLOJİK ATIK**: Yarışı kazanamadıkları için çözümleri çöpe atılan rakip madenciler tarafından muazzam miktarda enerji israf edilir.

ADAM (A Decentralized Approach Model), "rekabetçi yarış" yerine, rastgele seçilen düğümler arasında **hash gücünün ve ödüllerin iş birlikçi bir şekilde dağıtılmasını** koyarak bu sorunları çözer.

---

## 2. Merkeziyetsiz Bir Yaklaşım Modeli (ADAM)

### Motivasyon
ADAM'ın temel motivasyonu; karmaşık bir mutabakat bulmacasını daha basit, paralelleştirilmiş kısmi problemlere bölerek, bunları ağ mutabakatı tarafından seçilen bir grup düğüme dağıtarak ve kanıtlarını tek bir iş birlikçi blok doğrulaması halinde birleştirerek madenciliği demokratikleştirmektir.

ADAM üç kritik sorunu çözer:
1. **ASIC Dominasyonu**: Uygun madencilerin alt kümesi her blok için rastgele değiştiğinden ve gerekli hashing algoritmaları dinamik olarak atandığından, statik ASIC tasarımları baskın bir rekabet avantajı elde edemez.
2. **Enerji Verimliliği**: Tüm ağın yarışıp elektrik israf etmesi yerine, yalnızca seçilen madenciler belirli bir blok yuvası için iş yapar.
3. **Refah Dağıtımı**: Blok ödülleri, iş birlikçi tura katılan tüm katılımcılar (seçilen madenciler ve koordinatör) arasında paylaştırılarak "eşit işe eşit ücret" dağıtımı sağlanır.

---

## 3. Matematiksel Formülasyon

İş birlikçi problem çözmenin teorik kavramı ile gerçek blokzinciri kodu arasında köprü kurmak için hem soyut operatör formülasyonunu hem de somut üretim uygulamasını sunuyoruz.

### 3.1. Teorik Çerçeve (Kriptografik Fonksiyon Bileşimi)

Blok başlığı durumlarını ve iş birlikçi hashing işlemlerini temsil etmek için kriptografik fonksiyon bileşimlerini kullanan klasik bir matematiksel çerçeve tanımlıyoruz.

#### 1. Blok Başlığının Temsili
$B(q, s)$, bir blok başlığının serileştirilmiş durumunu temsil etsin; burada $q$ nonce değeri ve $s$ ise coinbase işlemindeki `extraNonce` değeridir (bu değer, bloğun Merkle kökü aracılığıyla kriptografik olarak taahhüt edilir). Basitlik adına, blok durumunu $B$ veya $k$. madenciye özel yapılandırılmış hali için $B_k$ olarak gösteriyoruz.

#### 2. Hashing İşlemleri
$H$ özetleme fonksiyonunu (örneğin SHA-256 veya X11) bir blok başlığı durumuna uygulamak şu şekilde tanımlanır:

$$
H(B(q, s)) = \text{hash}(B(q, s)) \in \lbrace 0, 1 \rbrace^{256}
$$

Burada $H$, tek bir hashing algoritmasını veya farklı algoritmaların zincirlenmiş bir dizisini temsil edebilir.

#### 3. Teorik İş Birlikçi Problem
İş birlikçi doğrulama modeli, hedef Proof-of-Work (PoW) bulmacasını, seçilen her bir $i \in \lbrace 1, \dots, N \rbrace$ madencisi tarafından paralel olarak çözülen $N$ adet alt probleme böler:

$$h_i = H_i(C_i(q_i))$$

burada:
* $N$, seçilen madenci havuzunun boyutudur.
* $H_i$, $i$. madenciye permütasyonla atanan özel hashing fonksiyonudur.
* $C_i(q_i)$, $i$. madenciye özel olarak yapılandırılmış; bloğun VRF tohumunu, madencinin açık anahtarını ve kişisel nonce değeri $q_i$'yi içeren bulmaca görevidir.
* $h_i$, $i$. madenci tarafından kendi hedef zorluk sınırının altında hesaplanan hafif bulmaca hash çözümüdür.

#### 4. Kriptografik Bağlama (Zincirleme Bileşimi)
Blok başlığını, seçilen tüm madencilerin işlerine kriptografik olarak bağlamak için, blok başlığı $B$ üzerinde sıralı ve doğrusal olmayan bir $\mathcal{F}$ bileşim fonksiyonu tanımlıyoruz:

$$H_{\text{block}} = \mathcal{F}(B) = \mathcal{H}_N \circ \mathcal{H}_{N-1} \circ \dots \circ \mathcal{H}_1(B)$$

Burada her bir $\mathcal{H}_i$ adımı, önceki durumdan türetilen algoritma permütasyonları ve aralarında asal çarpanlar $m_i$ ile parametrelendirilmiş bir bileşim fonksiyonudur:

$$\mathcal{H}_i(X) = \left( H_i^{(1)}\left( H_i^{(2)}\left( H_i^{(3)}(X) \times (i + 1) \right) \times (i + 1) \right) \times m_i \right) \pmod{2^{256}}$$

Bu sıralı zincirleme, blok hash'i $H_{\text{block}}$'un yalnızca seçilen her bir $i$ madencisinin kendi hafif PoW bulmacasını başarıyla tamamlaması durumunda geçerli olmasını garanti eder. Herhangi bir katkının değiştirilmesi veya eksik olması zinciri kırarak nihai blok hash'ini geçersiz kılar.

---

### 3.2. Uygulanan Üretim Matematiği (KristaTech Blokzinciri)

Canlı bir blokzinciri veritabanında, kayan noktalı (floating-point) gösterimleri ve çarpımların toplamı şeklindeki hash'leri dağıtık düğümler arasında deterministik olarak doğrulamak zordur. Bunu çözmek için KristaTech üretim kod tabanı, teorik lineer kombinasyonu iki somut yapı kullanarak uygular: **Hafif PoW Bulmacaları (Lightweight PoW Puzzles)** ve **Durumsuz Hashing Zinciri (Stateless Hashing Chain)**.

#### 1. Hafif Bulmaca Çözme (Lightweight Puzzle Solving)
Seçilen her $i \in \lbrace 0, \dots, N-1 \rbrace$ madencisi, hafif bir bulmacayı çözerek iş yaptıklarını kanıtlamalıdır:

$$\text{PuzzleHash}_i = \text{CalculateAdamPuzzleHash}\left(\text{algoIndex}_i, \text{Seed}_H \mathbin{\Vert} \text{MinerPubKey}_i \mathbin{\Vert} \text{Nonce}_i\right)$$

Aşağıdaki hedef zorluk sınırına tabi olarak:

$$\text{PuzzleHash}_i \le \text{scaledTarget}$$

burada:
* $\text{Seed}_H$, mevcut blok yüksekliği için sürekli güncellenen (rolling) VRF tohumudur (seed).
* $\text{MinerPubKey}_i$, seçilen madencinin açık anahtarıdır.
* Başlangıç zorluk hedef sınırı (`powLimit`), Mainnet ve Testnet üzerinde `~UINT256_ZERO >> 20` (veya `0x1e0ffff0` değerine eşdeğer) olarak ayarlanmıştır. Bu, genesis başlangıç aşaması (bootstrapping) sırasında mikrosaniyelik blokları ve mutabakat bölünmelerini önler.
* $\text{scaledTarget} = \min(\text{Target} \ll \text{activeShift}, \text{powLimit})$ (Mainnet ve Testnet üzerinde; Regtest `scaledTarget = ~UINT256_ZERO` kullanır). Bu bit kaydırma işlemi (bit-shift) zorluğu gevşeterek, bulmacanın hafif kalmasını ve hedef blok süresi (30 saniye) içinde çözülebilir olmasını sağlar:
  * Fallback Modunda (`nVersion == 11`, `!NetworkUpgradeActive(nHeight, Consensus::UPGRADE_MODELD)` veya `!NetworkUpgradeActive(nHeight, Consensus::UPGRADE_ADAM_V2)`) $\text{activeShift} = \text{nAdamDifficultyShiftV1}$ (`10`).
  * Standart Modda (`nVersion >= 12`) hem `Consensus::UPGRADE_MODELD` hem de `Consensus::UPGRADE_ADAM_V2` aktif olduğunda (Mainnet ve Testnet'te Blok `200` itibarıyla) $\text{activeShift} = \text{nAdamDifficultyShiftV2}$ (`6`).

Hashing algoritması indeksi ($\text{algoIndex}_i$) **`17` tek-geçişli (uniform) enerji tasarruflu algoritma** havuzundan (`UPGRADE_FAIRNESS` Blok 1'den itibaren asimetrik `HashX11KVS` [indeks `11`] hariç; Fairness öncesi 18 algoritma) dinamik olarak atanır:
* **Geri Çekilme Modu (Fallback Mode - Sürüm 11)**: $\text{algoIndex}_i = \text{kUniformAlgos}[\text{Hash}(\text{Seed}_H \mathbin{\Vert} \text{MinerPubKey}_i) \pmod{17}]$.
* **Standart Mod (Sürüm 12)**: Önceki bloğun hash'ine ve madencinin zorunlu 33 baytlık sıkıştırılmış açık anahtarına (`VerifyAdamSolution`) dayanarak, tek-geçişli 17 algoritma arasından (`4.080` farklı permütasyon; Fairness öncesi `4.896`) deterministik olarak 3 farklı hashing algoritmasını ($\text{algo1}$, $\text{algo2}$ ve $\text{algo3}$) seçen 3-permütasyonlu bir seçici şema $\text{GetAdam3PermutationAlgos}(\text{hashPrevBlock}, \text{MinerPubKey}_i)$ kullanır. Çözücü bu üç algoritmayı birleştirir:

  $$\text{PuzzleHash}_i = \text{algo1}\left( (\text{minerIdx} + 1) \times \text{algo2}\left( (\text{minerIdx} + 1) \times \text{algo3}(\text{Challenge}) \right) \right) \pmod{2^{256}}$$

#### 2. Durumsuz Hashing Zinciri (Blok Hashing)
Blok başlığını, seçilen tüm madencilerin işlerine kriptografik olarak bağlamak için, blok hash'i ($H_{\text{block}}$), seçilen tüm madencilerin hashing işlemlerini sıralı olarak zincirleyerek hesaplanır. 

Serileştirilmiş bir blok başlığı $S$ için:
1. Her $i \in \lbrace 0, \dots, M-1 \rbrace$ turu için `CBlockHeader::GetHash()`, `fFallbackMode = (nVersion == 11) || (vAdamMiners.size() == vAdamSolutions.size() + 1)` koşulunu değerlendirir: Sürüm 11 Fallback Modunda (veya sonuna Koordinatör eklenmiş başlıklarda) $M = \text{vAdamMiners.size()} - 1$ iken, Sürüm 12 Standart Modda (`vAdamMiners.size() == vAdamSolutions.size()`) $M = \text{vAdamMiners.size()}$ uygulanır; böylece tüm **15** Model D komite koltuğu (ve **11** Model D öncesi koltuk) 3-permütasyonlu modda sıralı olarak özetlenir. Hash entropisini korumak için tek bir aralarında asal çarpan $m_i$ hesaplanır:

   $$\text{roundHash}_i = \text{Hash}\left(\text{hashPrevBlock} \mathbin{\Vert} i\right)$$

   $$m_i = \max\left(\text{roundHash}_i[0] \mid 1, 3\right)$$

2. Sürüm 11 Fallback Modunda her $i$ turu $\text{algo}_i = \text{kUniformAlgos}[\text{Hash}(\text{hashPrevBlock} \mathbin{\Vert} \text{vAdamMiners}[i]) \pmod{17}]$ (`UPGRADE_FAIRNESS` altında asimetrik `X11KVS` hariç) ile tekli $\text{CalculateAdamPuzzleHash}(\text{algo}_i, \cdot) \times m_i \pmod{2^{256}}$ özeti uygular. Sürüm 12 Standart Modda ise 3-permütasyonlu turlar (`GetAdam3PermutationAlgos(hashPrevBlock, vAdamMiners[i])`) sıralı olarak zincirlenir:
   - **Tur 0**:
     * Madenci 0 için $\text{algo1}$, $\text{algo2}$ ve $\text{algo3}$ türetilir.
     * Hesaplama:

       $$H_0^{(3)} = \text{CalculateAdamPuzzleHash}(\text{algo3}, S)$$

       $$H_0^{(2)} = \text{CalculateAdamPuzzleHash}\left(\text{algo2}, \left( H_0^{(3)} \times 1 \right) \pmod{2^{256}}\right)$$

       $$H_0 = \text{CalculateAdamPuzzleHash}\left(\text{algo1}, \left( H_0^{(2)} \times 1 \right) \pmod{2^{256}}\right)$$

     * Çarpanı uygula:

       $$H_{\text{prev}} = (H_0 \times m_0) \pmod{2^{256}}$$

   - **Tur $i > 0$**:
     * Madenci $i$ için $\text{algo1}$, $\text{algo2}$ ve $\text{algo3}$ türetilir.
     * Hesaplama:

       $$H_i^{(3)} = \text{CalculateAdamPuzzleHash}(\text{algo3}, H_{\text{prev}})$$

       $$H_i^{(2)} = \text{CalculateAdamPuzzleHash}\left(\text{algo2}, \left( H_i^{(3)} \times (i + 1) \right) \pmod{2^{256}}\right)$$

       $$H_i = \text{CalculateAdamPuzzleHash}\left(\text{algo1}, \left( H_i^{(2)} \times (i + 1) \right) \pmod{2^{256}}\right)$$

     * Çarpanı uygula:

       $$H_{\text{prev}} = (H_i \times m_i) \pmod{2^{256}}$$

3. Nihai çıktı blok hash'idir:

   $$H_{\text{block}} = H_{\text{prev}}$$

Bu sıralı, lineer olmayan hashing zinciri, bir bloğun yalnızca katılan tüm iş birlikçi madencilik turlarının doğru matematiksel imzasını içermesi durumunda geçerli olmasını zorunlu kılar.

---

## 4. Uygulanan Üretim İşlem Yolu (Pipeline)

Mutabakat akışı, aşağıdaki işlem yoluna sahip bir **İş Birlikçi Hibrit Tur (Cooperative Hybrid Round)** olarak yapılandırılmıştır:

```mermaid
graph TD
    %% Havuz Oluşturma
    subgraph Pool_Construction ["1. Aday Düğüm Havuzu Oluşturulması (GetAdamMinerPool)"]
        A1["Aktif KTDIP3 Masternode'lar (4.200 KRISTA)"] --> A4["Birleşik Zincir Üstü Aday Havuzu"]
        A2["Kayıtlı Madenciler (V4 BLS+PoP Sabitleme: Coin-Lock 250 / PoW-Lock 10 / Zero-Coin 0, maks 240)"] --> A4
        A3["Başlangıç Anahtarları (Blok 1..199, Yükseklik < 2.500 Mainnet)"] --> A4
    end

    %% Doğrulama ve Tohum Hesaplama
    A4 --> B{"Havuz Boyutu >= Etkin Eşik?"}
    B -- "Hayır" --> C["Seçim Başarısız (Blok Erteleme)"]
    B -- "Evet" --> D["Sürekli Tohum: Seed_H = Hash(Seed_H-1 || VRFProof_H-1)"]

    %% Seçim Kuralları (UPGRADE_FAIRNESS)
    D --> E{"Havuzda Fonlu Doğrulayıcı Var mı?"}

    %% Orantılı Kilitli Sermaye VRF (Model D Öncesi ADAM_FAIR_COORD_V4 / Model D ADAM_FAIR_COORD_V5)
    E -- "Evet (4.200 : 250 : 10; 100-Blok VRF Olgunluk; V4 >=%75 MN | V5 Model D >=%55 MN)" --> F1["Orantılı Kilitli Sermaye VRF Koordinatörü Seçer"]
    F1 --> F3["Koordinatörü Havuzdan Çıkar"]
    F3 --> F4{"Model D Aktif mi? (>= 200 Mainnet / Testnet / Regtest)"}
    F4 -- "Model D Öncesi Yedek" --> F4A["11 Koltuklu Çift Kulvar (7 MN + 1 Coin-Lock + 2 PoW-Lock + 1 Open-Entry)"]
    F4 -- "Dengeli Model D (>= 200)" --> F4B["15 Koltuklu Çift Kulvar (8 MN + 2 Coin-Lock + 3 PoW-Lock + 2 Open-Entry)"]
    F4A --> F5["Seçilen Komite = 11 veya 15 Eşit Ödüllü Koltuk"]
    F4B --> F5

    %% Bootstrap / Zero-Coin Yedeği
    E -- "Hayır (Bootstrap / Zero-Coin Yedeği)" --> G1["Bootstrap -> Zero-Coin Adaylarını Hash(Seed_H || PubKey) ile Sırala"]
    G1 --> G3["Seçilen Koordinatör = En Yüksek Sıradaki Aday"]
    G3 --> G2["Seçilen Madenciler = Kalan 11 (Model D Öncesi) veya 15 (Model D) Eşit Ödüllü Koltuk"]

    %% Çalıştırma Aşaması
    F5 --> H["Madenciler 17 Tek-Geçişli Algoritmalı Bulmacaları Çözer (33B Anahtar)"]
    G2 --> H

    H --> I["Koordinatör Çözümleri Birleştirir (3.000 ms Bekleme; >=60sn Aynı Kulvar Yedek)"]
    F1 --> I
    G3 --> I

    I --> J{"Geçerli Çözüm >= Etkin Eşik? (7/11 Model D Öncesi; 8/15 Model D; V4 >=8 MN: 8)"}
    J -- "Hayır" --> K["Erteleme / Yedek Devri (>=60sn) ve Gevşetilmiş Eşik (>=120sn)"]

    J -- "Evet" --> L["Koordinatör VRFProof ve Blok Başlığını İmzalar (vAdamCoordinatorSig)"]
    L -- "PoW Bloğu" --> M1["PoW Üreticisi: %25 + İşlem Ücretleri (Model D ve Öncesi)"]
    L -- "PoS Bloğu (Canlı PoL CLTV Dahil)" --> M2["Staker vchBlockSig İmzalar: Model D %22 + Ücretler / %3 Koord (Öncesi: %20 / %5)"]
    M1 --> Q{"Model D Aktif mi? (>= 200 Mainnet & Testnet)"}
    M2 --> Q
    Q -- "Evet (Dengeli Model D)" --> Q1["BFT LLMQ vQuorumSig (4-of-5..11-of-15; 25s Koruma + 15s Slot; %10 1-Blok İmzacı + V4 M-4 PoSe) + %5 Pasif MN"]
    Q1 --> N1["Kesinleşen Model D Bloğu: %60/15 Eşit Koltuk (%4,00/koltuk) + %25 Üretici + %10 LLMQ + %5 MN; Sahipsizler %50 Yakım + %50 Hazine"]
    Q -- "Hayır (Model D Öncesi Yedek)" --> N2["Kesinleşen Model D Öncesi Blok: %75/11 Eşit Koltuk (~%6,818/koltuk) + %25 Üretici; Sahipsizler %50 Yakım + %50 Hazine"]
```

### 1. Aktif Düğüm Havuzu (Active Node Pool)
Aktif düğümlerin havuzu (`GetAdamMinerPool()`), ağdaki aktif KTDIP3 / eski Masternode'lardan (harcanmamış 4.200 KRISTA teminata ve son 2.880 blok içinde zincir üstü heartbeat ping'e sahip olanlar) ve aktif kayıtlı madencilerden zincir üstü deterministik olarak türetilir:
* **İki Yöntemle Madenci Kaydı**: Düğümler, madenci olarak iki yöntemden birini kullanarak kayıt olabilirler (ve `UPGRADE_HARDENING_V4` Yükseklik `1` altında tüm Coin-Lock, Fonlu PoW-Lock ve Zero-Coin çıktıları `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` ön ekini taşımak ZORUNDADIR; `CheckRegistrationBlsBinding` ile doğrulanır [`bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls`], `blockHash` ve aktif-zincir yüklemi izleyen çatal-farkındalıklı `PinnedBLSEntry` ile LevelDB `"adamregcache_v3"` içinde kalıcı tutulur ve olgun Koordinatör VRF / PoBLS yedek önceliğine girmeden önce **`ADAM_VRF_KEY_MATURITY = 100` blok** beklemesi gerekir):
  * **Coin-Lock (Bakiye Kilitleme) Kaydı**: En az 250 KRISTA (`MINER_REGISTRATION_LOCK_AMOUNT = 250 * COIN`) tutarının, en az 100 onaylı girdilerle en az `nRegPeriod` blok boyunca kilitli kalacak bir CLTV kayıt çıktısına gönderilmesini gerektirir (manuel `registerminer lock` RPC komutu ve konsensüs doğrulaması tüm yüksekliklerde geçerlidir; işlem başına 1 çıktı, blok başına 1 işlem ve cüzdan başına 1 aktif koltuk ile sınırlıdır).
  * **PoW-Lock (PoW Kilitleme) Kaydı**: V4 altında `Hash(challenge || blsPubKey)` bağlayan (`"POWLKv4"` / `"SYBILV4"` son ekleri, V4 öncesi `"POWLKv2"` / `"SYBILV2"` yerine) ve yakın tarihteki bir blok hash'ine eşlenen, çevrim dışı (out-of-band) çözülen bir Proof-of-Work bulmacasının, en az `nRegPeriod` blok boyunca geçerli bir CLTV kayıt çıktısında **10 KRISTA** (`POW_LOCK_REGISTRATION_AMOUNT = 10 * COIN`, en az 100 onaylı girdilerle fonlanan, işlem başına 1 çıktı, blok başına 1 fonlu işlem ve cüzdan başına 1 aktif koltuk) veya **0 KRISTA** (`Zero-Coin PoW`, Mainnet'te 240 blok, `UPGRADE_HARDENING_V2` altında Testnet/Regtest'te Model D sonrasında 50 blok kira ömrü — başlangıçta `nAdamOpenEntryHeight` öncesinde `< GetAdamMinersCount(h) + 2` [Model D altında `< 17`, Model D öncesinde `< 13`] fonlu havuz anahtarına sınırlandırılmışken, `nHeight >= consensus.nAdamOpenEntryHeight` [Mainnet, Testnet ve Regtest üzerinde blok `1`] itibarıyla Model D altında tavanlı **2** **Open-Entry** koltuğu [Model D öncesinde `1` koltuk] için kalıcı olarak açık olup `UPGRADE_FAIRNESS` ile `240` aktif anahtar kapasitesi, Mainnet `15`-bit `HashX11KVS` PoW ve `10` blokluk challenge penceresi sunar) kilitlenerek sunulmasını gerektirir.
* **Kayıt Geçerlilik Süresi (`nRegPeriod`)**: Madenci kaydının geçerlilik süresi Mainnet üzerinde `2880` blok, Testnet/Regtest üzerinde ise başlangıçta `2880` bloktur (Model D ağ güncellemesi aktif olduğunda bu süre `100` bloğa düşürülür).
* **Genesis Başlangıç Aşaması (Bootstrap Madenci Havuzu)**: Çok az masternode veya kayıtlı madencinin aktif olduğu erken aşamalarda zincirin durmasını önlemek için:
  * **Mainnet**: Blok yüksekliği `nAdamBootstrapLimit` (`UPGRADE_FAIRNESS` Blok 1 itibarıyla **2.500 blok**; Fairness öncesi 44.850 idi) değerinin altında olduğu sürece, havuz 1 ila 199. bloklar arasındaki blok üreticilerinin açık anahtarlarını otomatik olarak kaydeder. ADAM konsensüsü, POMBL (Standart Mod) ve Dengeli Model D Mainnet üzerinde blok **200**'de eşzamanlı olarak aktifleşir.
  * **Testnet**: Blok yüksekliği `nAdamBootstrapLimit` (100.000 blok) değerinin altında olduğu sürece, havuz 1 ila 199. bloklar arasındaki blok üreticilerinin açık anahtarlarını otomatik olarak kaydeder (Testnet üzerinde ADAM, POMBL ve Dengeli Model D blok **200**'de birleştirilmiştir).
* **Regtest**: Havuz, 15 koltuklu Model D komitesi, Koordinatör ve yedek yuvalar için otomatik testleri kolaylaştırmak amacıyla otomatik olarak 20 deterministik başlangıç açık anahtarını (`0..19`) içerir.

### 2. Deterministik Lider Seçimi (SSLE) ve Çift Kulvarlı (Dual-Track) Kotalar
ADAM ağ yükseltmesinin (`Consensus::UPGRADE_ADAM`) aktif olduğu her $H$ blok yüksekliği için ağ, deterministik bir tekli gizli lider seçimi (SSLE) algoritması (`SelectAdamNodes`) kullanır.
* Seçim işlemi sürekli güncellenen bir tohum (rolling seed) kullanır:

  $$\text{Seed}_H = \text{Hash}\left(\text{Seed}_{H-1} \mathbin{\Vert} \text{VRFProof}_{H-1}\right)$$

* Havuzdaki her düğüm sıralanır:

  $$\text{Rank}_i = \text{Hash}\left(\text{Seed}_H \mathbin{\Vert} \text{PubKey}_i\right)$$

* `UPGRADE_HARDENING_V2`, `UPGRADE_FAIRNESS` (Blok 1), `UPGRADE_HARDENING_V4` (Blok 1) ve `UPGRADE_MODELD` (`SelectAdamNodes` ve `ElectDualTrackValidators`) kapsamında:
  - **Orantılı Kilitli Sermaye Ağırlıklı VRF Koordinatör Seçimi (`4.200 : 250 : 10`, `100` Blok VRF Olgunluğu ve Model D `%55` / Öncesi `%75` MN Tabanı)**: Havuzda en az bir fonlu doğrulayıcı bulunduğunda `SelectAdamNodes`, en az **`ADAM_VRF_KEY_MATURITY = 100` blok** boyunca kesintisiz kayıtlı/döndürülmemiş anahtarlara (`maturedCandidates`, yalnızca hiç olgunlaşmış aday yoksa `weightedCandidates` havuzuna düşer; `consensus.nProUpRegCooldownBlocks = 100` ise `ProUpRegTx` operatör BLS rotasyonlarını `bad-proupreg-cooldown` ile sınırlar) öncelik verir, kulvar içi temsilci tavanı olmaksızın orantılı sermaye ağırlıkları (**Aktif Masternode = `4.200`, `Coin-Lock` = `250`, `Fonlu PoW-Lock` = `10`**) uygular ve Aktif MN güvenlik tabanı tetiklendiğinde MN ağırlıklarını 256-bit `arith_uint256` ile orantılı olarak ölçekler:
    - **Model D Öncesi Yedek (`ADAM_FAIR_COORD_V4`, `UPGRADE_MODELD` henüz aktif değilken)**: `3 * sumNonMN > sumMN` olduğunda **kesin `>= %75` Aktif MN tabanını** $\text{Hash}(\text{Seed}_H \mathbin{\Vert} \text{"ADAM\_FAIR\_COORD\_V4"}) \bmod W_{\text{draw}}$ üzerinden zorunlu kılar.
    - **Dengeli Model D (`ADAM_FAIR_COORD_V5`, Mainnet / Testnet / Regtest `>= 200`)**: `11 * sumNonMN > 9 * sumMN` olduğunda **kesin `>= %55` Aktif MN tabanını** $\text{Hash}(\text{Seed}_H \mathbin{\Vert} \text{"ADAM\_FAIR\_COORD\_V5"}) \bmod W_{\text{draw}}$ üzerinden zorunlu kılar (`0-KRISTA` Open-Entry madencileri fonlu doğrulayıcı varken `0` Koordinatör ağırlığı alır; yalnızca $W_{\text{funded}} = 0$ olduğunda Bootstrap $\rightarrow$ Zero-Coin VRF yedeğine düşülür).
  - **Çift Kulvarlı Komite Seçimi (Dengeli Model D `8 + 2 + 5` vs Model D Öncesi `7 + 1 + 3`)**: Seçilen Koordinatör hariç tutularak `nHeight >= consensus.nAdamDualTrackHeight` (`UPGRADE_ADAM` = Mainnet/Testnet'te blok 200, Regtest'te blok 1) olduğunda `ElectDualTrackValidators`, $M = \text{GetAdamMinersCount}(nHeight)$ komite koltuğunu (`UPGRADE_MODELD` altında `15`, öncesinde `11`) paylaştırır:
    - **Dengeli Model D (15 koltuk: `8 + 2 + 5`, `UPGRADE_MODELD` = Blok `200` itibarıyla)**: **1. Kulvar (`10` teminatlı koltuk)** içinde **`8` koltuk** Aktif Masternode'lara (`4.200 KRISTA`, `%32` doğrulayıcı payı) ve **`2` izole koltuk** Coin-Lock madencilerine (`250 KRISTA`, `%8`; boş Coin-Lock koltukları Aktif MN'lere devredilir); **2. Kulvar (`5` Açık PoW koltuğu, toplam `%20`)** içinde ise **`3` koltuk** Fonlu PoW-Lock madencilerine (`10 KRISTA`, `%12`, boşta ise Aktif MN / Bootstrap'a devredilir) ve **`2` kalıcı Ücretsiz Giriş koltuğu** (`ADAM_MODELD_ZERO_COIN_OPEN_SEATS = 2`, `%8`) `0 KRISTA` Open-Entry (`Kademe 2C`, `240` anahtara kadar Mainnet 15-bit `HashX11KVS` PoW, `10` blokluk challenge penceresi ve Mainnet'te `240` / Model D sonrası Testnet & Regtest'te `50` blokluk kira ömrü; boşta ise Fonlu PoW-Lock / Bootstrap'a devredilir) madencilerine tahsis edilir.
    - **Model D Öncesi Yedek (11 koltuk: `7 + 1 + 3`)**: **1. Kulvar (`8` koltuk)** `7` Aktif MN + `1` izole Coin-Lock; **2. Kulvar (`3` koltuk)** `2` Fonlu PoW-Lock + `1` `0 KRISTA` Open-Entry koltuğu ayırır.
    - Her iki dönemde de seçilemeyen `Coin-Lock` kayıtları `Kademe 2A` dışındadır (`AutoRegisterMiner` da otomatik Coin-Lock seçimini Model D altında Fonlu PoW-Lock'lar dolduktan sonra `< 2` Coin-Lock koltuğu [öncesinde `< 1`] koşuluna bağlar) ve yalnızca son çare canlılık yedeği olarak kullanılır. Boş koltuklar katı sırayla doldurulur (**Aktif Masternode $\to$ Açık PoW $\to$ Coin-Lock**); `UPGRADE_FAIRNESS` ile çözülen her koltuk kulvar ayrımı olmaksızın **bire bir eşit koltuk payı** kazanır (Model D altında koltuk başına net ödülün `%4,00`'ü).

* **Etkinleştirme Modları**:
  - **Geri Çekilme Modu (Fallback Mode - Blok Sürümü 11)**: `Consensus::UPGRADE_ADAM` ağ yükseltmesi aktif olduğunda (Mainnet/Testnet/Regtest üzerinde 200 yüksekliğinde) ve `Consensus::UPGRADE_POMBL` yükseltmesi henüz aktif olmadığında (ör. Regtest `200..299`) etkinleşir. Son madenci Koordinatör olacak şekilde esnek bir madenci listesi (`threshold` ile `GetAdamMinersCount(nHeight) + 3` arası — Model D öncesinde `14`, POMBL öncesi Model D aktifken örn. Regtest `200..299` aralığında `18`) bekler.
  - **Standart Mod (Blok Sürümü 12)**: `Consensus::UPGRADE_POMBL` ağ yükseltmesi aktif olduğunda (Mainnet ve Testnet'te 200, Regtest'te 300 yüksekliğinde) deterministik olarak etkinleşir. Tam olarak `GetAdamMinersCount(nHeight)` madenci (**Model D altında `15`**, öncesinde `11`) ve 1 bağımsız Koordinatör olmasını zorunlu kılar. `CBlockHeader::GetHash()`, `fFallbackMode = (nVersion == 11) || (vAdamMiners.size() == vAdamSolutions.size() + 1)` kontrolü sayesinde tüm **15** Sürüm 12 koltuğunu 3-permütasyonlu modda özetler.

### 3. Çözüm Aşaması (Hafif PoW)
Seçilen madenciler hafif PoW bulmacasını çözer ve kısmi çözümlerini P2P ağı üzerinden yayınlar (`ADAMSOL`, `VERACK` üzerinde güncel uca ait en fazla `MAX_ADAMSOL_SYNC_PER_PEER = 32` önbelleklenmiş çözüm senkronize edilir ve uç tıkandığında her `60s`'de bir yeniden yayınlanır). Çözüm şunları içerir:
* `nNonce`: Bulmacayı çözen 32-bitlik nonce değeri.
* `vchSig`: Madencinin çözülen `puzzleHash` üzerindeki kriptografik imzası; bu imza `VerifyAdamOrDip3Signature` üzerinden doğrulanır (`UPGRADE_DIP3` aktifken KTDIP3 deterministik Masternode'lar için boş `ecdsaSig` ile saf operatör BLS `blsPubKeyOperator` imzası, ve `UPGRADE_HARDENING_V4` altında Coin-Lock / PoW-Lock / Zero-Coin doğrulayıcıları için `VerifyBLSWithECDSAFallback` yanında yalnızca kayda sabitlenen BLS anahtarıyla imzalama zorunluluğu uygulanır).

### 4. Yetim Çözüm Önbelleği (Orphan Solution Cache)
Ağ yayılım gecikmesinin neden olduğu blok birleştirme durmalarını önlemek için düğümler, sırasız alınan çözümleri önbelleğe alır (`mapOrphanAdamSolutions`). Bir düğüm, önceli henüz işlenmemiş bir blok yüksekliği için bir bulmaca çözümü aldığında, bunu yetim önbelleğinde tutar ve öncel blok blok dizinine eklendiğinde işler.

### 5. Birleştirme, Doğrulama Çoğunluğu (Quorum), Yedek Koltuk Devri ve Zamana Bağlı Eşik Gevşetme
Koordinatör çözümleri birleştirir. Sabotajı veya çevrimdışı düğüm sorunlarını önlemek için ağ, seçilen madencilerden bir çoğunluk eşiği ($T = \text{GetAdamThreshold}(nHeight, nActiveMasternodes)$) zorunlu kılar:
* **Bootstrap Aşaması (`nHeight < nAdamThresholdBootstrapLimit`, yani Mainnet'te 50.000, Testnet'te 100.000, Regtest'te 1.000)**: Aktif Masternode sayısı `< 8` iken en az `5` geçerli çözüm gerektirir; Model D + `UPGRADE_HARDENING_V4` altında `nActiveMasternodes >= 8` olduğu anda ise derhal **`nAdamThresholdModelD = 8`** (`15` koltuktan `> 7` MN-dışı koltuk) zorunludur (Testnet'te `3`).
* **Bootstrap Sonrası (`nHeight >= nAdamThresholdBootstrapLimit`)**: Mainnet/Regtest üzerinde Dengeli Model D kapsamında en az **`nAdamThresholdModelD = 8` / `15`** (Model D öncesinde `nAdamThreshold = 7` / `11`) geçerli çözüm (Testnet'te `3`) gerektirir.
* **Yedek Doğrulayıcı Koltuk Devri ($t \ge 60\text{ sn}$)**: Birincil komite koltukları `nTimeElapsed >= 60 sn` (`ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS = 60`, her `ADAM_COMMITTEE_FALLBACK_SLOT_SECS = 30` saniyelik slotta ilerleyerek) boyunca sessiz kalırsa, `ResolveAdamCommitteeForTime` / `ValidateAdamCommitteeForTime` aktif Koordinatörün çözülmemiş birincil koltukları yalnızca aynı kulvardaki yedek adaylarla (`MN -> MN`, `Coin-Lock -> Coin-Lock`, `Open PoW -> Open PoW`; Model D'de yedek indeksler `m >= 15`, öncesinde `m = 11..16`) sıralı olarak değiştirmesine izin verir (bloğun kendi `CCoinsViewCache* pView` görünümüne göre doğrulanır).
* **Zamana Bağlı Eşik Gevşetme ($t \ge 120\text{ sn}$)**: Komite buna rağmen temel $T$ eşiğine ulaşamazsa, `GetAdamEffectiveThreshold(nHeight, nTimeElapsed, nActiveMasternodes)` fonksiyonu $t = 120\text{ sn}$'den itibaren her `60 sn`'de bir eşiği `1` düşürür:
  - **Dengeli Model D (`UPGRADE_MODELD`) + `UPGRADE_HARDENING_V4`**: `nActiveMasternodes >= 8` olduğunda (`< 50.000` bootstrap dönemi dahil) veya bootstrap sonrasında taban **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8`** değeridir (`> 7` MN-dışı koltuk [`2 Coin-Lock + 5 Open PoW`] ve `<= 8` MN koltuğu; daima en az `1` Aktif Masternode katılımını zorunlu kılar); yalnızca `< 50.000` bootstrap döneminde `< 8` MN varken temel `5` eşiği `ADAM_MIN_RELAXED_THRESHOLD_BOOTSTRAP = 3` tabanına iner.
  - **Model D Öncesi**: Bootstrap sonrasında veya aktif MN $\ge 7$ iken `ADAM_MIN_RELAXED_THRESHOLD = 5` (`> 4` MN-dışı koltuk), seyrek bootstrap döneminde (`< 7` MN) `ADAM_MIN_RELAXED_THRESHOLD_BOOTSTRAP = 3` tabanına iner.
* **Eşit Emek, Eşit Kazanç (`UPGRADE_FAIRNESS`, Blok 1), V4 `M-4` PoSe ve %50 Otomatik Protokol Yakımı**: Blok `200` (`IsAdamValidatorSplitActive`) itibarıyla `%7` Geliştirici Hazinesi (Dönem 0'da `1,1900 KRISTA`) ayrıldıktan sonra kalan `%93` net havuzdan (`15,8100 KRISTA`):
  - **Model D Öncesi Yedek (`UPGRADE_MODELD` pasifken)**: **`%25` Üretici (`3,9525 KRISTA`: PoS'ta `%20` Staker [`3,1620`] + `%5` Koordinatör [`0,7905`]) + `%75` Aktif Doğrulayıcılar (`11,8575 KRISTA`, `11` koltukta `~%6,818` / `1,07795454 KRISTA`)**.
  - **Dengeli Model D (Mainnet / Testnet / Regtest `200+`)**: **`%5` Pasif Masternode (`0,7905 KRISTA`) + `%10` 1-Blok Gecikmeli İmzacı Odaklı LLMQ (`1,5810 KRISTA`; V4 `M-4` PoSe adaleti altında imzalama `-5` PoSe iyileşmesi sağlarken LLMQ imzalamama artık `+5` ceza üretmez; `llmq::GetQuorumThreshold(N, h)` ile `4-of-5..11-of-15` BFT süper çoğunluğu, slot hizalı `QUORUM_EQUIVOCATION_GUARD_SECS = 25` + `QUORUM_MIN_SLOT_SETTLE_SECS = 15` [`ComputeQuorumProposalSlot`] ve R35-1 `qblockprop` `5s` birincil çözüm ihmal vetosuyla birlikte uygulanır) + `%60` Aktif Doğrulayıcılar (`9,4860 KRISTA`, `15` eşit koltukta tam `%4,00` / `0,6324 KRISTA`, `15/15` çözüldüğünde `0` kalan) + `%25` Üretici (`3,9525 KRISTA`: PoW'da `%25 + nFees` Koordinatör; PoS'ta `%22` Staker [`3,4782 KRISTA` + `%100` `nFees`] + `%3` İmzacı Koordinatör [`0,4743 KRISTA`])**.
  - Geçerli 33 baytlık pubkey ile bulmacasını çözen her koltuk (`!vAdamSolutions[i].empty()`, birincil veya aynı kulvar yedek) kulvar ayrımı olmaksızın eşit `nPartSplitTotal / GetAdamMinersCount(nHeight)` payını alır (kalan satoshiler yalnızca tüm `15/15` [veya Model D öncesi `11/11`] koltuklar çözüldüğünde verilir). Çözülmeyen koltuklar veya imzalamayan LLMQ üyeleri `%0` alırken Koordinatör bloğu kurtardığında tam üretici ödülünü korur (`M-4` kapsamında yedek ikameyle düşürülen sessiz birincil komite üyeleri `+5` ve kaçırılan birincil koordinatörler `+5` PoSe cezası alır); sahipsiz paylar (`nUnclaimedPartSplit`) **%50 Otomatik Protokol Yakımına (`nExpectedBurn = nUnclaimedPartSplit / 2`)** ve **%50 Geliştirici Hazinesine (`nExpectedTreasury = nTreasurySplit + (nUnclaimedPartSplit - nExpectedBurn)`)** bölüştürülür. (`ADAM_SOLUTION_GRACE_WINDOW_MS = 3.000 ms` ve `LLMQ_SIG_GRACE_WINDOW_MS = 1.000 ms` pencereleri yavaş doğrulayıcılara adil katılım süresi tanır ve V4 PoW bloklarına eklenen her `IsCoinStake()` işlemini `bad-cs-in-pow` ile reddeder.)

Çoğunluk sağlanırsa Koordinatör, sürekli güncellenen tohumu imzalayarak `vAdamVRFProof` üretir ve KTDIP3 deterministik Masternode'lar için `SignBLSOperatorOnly` (`UPGRADE_DIP3 = 1` Mainnet ve Testnet) veya eski / madenci kulvarları için hibrit BLS12-381 + ECDSA geri çekilme imza mekanizması (`SignBLSWithECDSAFallback`) kullanarak nihai blok başlığını imzalar (`vAdamCoordinatorSig`).

### 6. İş Birlikçi Proof-of-Stake (PoS)
$\ge 200$ bloklarında mutabakat PoS ile entegre olur. Staker'ın cüzdanı, çekirdek (kernel) hash zorluğunu doğrular (kümülatif `CalculateMPAWeight()` kullanarak). Geçerli bir staking UTXO'su bulunduğunda, staker'ın cüzdanı `SelectAdamNodes` aracılığıyla mevcut blok yüksekliği için seçilen madencileri alır ve bu seçilen madenciler tarafından çözülen hafif PoW bulmacalarını P2P ağı bellek önbelleğinden (`mapAdamSolutionsCache`) toplar. Çözüm çoğunluk eşiği henüz karşılanmamışsa blok şablonu üretimi ertelenir. Eşik karşılandığında, aktif Koordinatör anahtarı yerel düğümdeyse `vAdamVRFProof` ve `vAdamCoordinatorSig` doğrudan imzalanır; aktif Koordinatör uzak bir Masternode veya doğrulayıcı düğümdeyse staker P2P ağı üzerinden ECDSA kimlik doğrulamalı bir `POSCOORDREQ` (`SignPoSCoordRequest`) yayınlar, uzak Koordinatör ise `VerifyPoSCoordRequestAuth` ve `TestBlockValidity` kontrollerini geçirip `AcquireCoordinatorProposalSlot` yuvasını ayırarak `POSCOORDSIG` (`vAdamVRFProof` + `vAdamCoordinatorSig`) yanıtını döndürür (Model D aktifse ardından LLMQ `RequestBlockQuorumSig` alınır). Son olarak staker, staking UTXO gizli anahtarını (`vchBlockSig`) kullanarak bloğu imzalar; böylece tamamen bağımsız düğümler arasında dahi hem PoS hem de PoW güvenliğini birleştiren çift imza (PoS Blok İmzası + ADAM Koordinatör İmzası) kilidi sağlanır.

---

## 5. Güvenlik Analizi ve Önlemler

ADAM'ın KristaTech blokzincirindeki üretim uygulaması, birkaç standart mutabakat güvenlik açığına karşı sağlamlaştırılmıştır:

### A. Sybil Saldırıları
* **Tehdit**: Kötü niyetli bir aktör, oy gücünün çoğunluğunu elde etmek ve lider seçimini kontrol etmek için binlerce ucuz sanal özel sunucu (Sybil) kurar.
* **Önlem**: KristaTech, Mainnet ve Testnet üzerinde seçim havuzunu zincir üstü doğrulanabilir Sybil-dirençli kulvarlarla sınırlandırır: aktif KTDIP3 / eski Masternode'lar (`4.200 KRISTA` teminat), Coin-Lock doğrulayıcıları (`250 KRISTA` CLTV kilidi) ve PoW-Lock / Open-Entry / bootstrap doğrulayıcıları (`10 KRISTA` CLTV + 15-bit `HashX11KVS` PoW; `nAdamOpenEntryHeight` itibarıyla `UPGRADE_FAIRNESS` altında `240` aktif anahtara genişletilen Model D'de **2 adet** [Model D öncesinde `1` adet] tavanlı kalıcı `0 KRISTA` 15-bit `HashX11KVS` PoW Open-Entry Track 2 koltuğu ve `nAdamBootstrapLimit` öncesindeki Blok `1..199` coinbase geri dönüşü); ayrıca **`UPGRADE_HARDENING_V4` (`Yükseklik 1`)** ile zorunlu `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` sabitlemesi (`"POWLKv4"`/`"SYBILV4"` ile `Hash(challenge || blsPubKey)` bağlaması), **`ADAM_VRF_KEY_MATURITY = 100` blok** olgunluğu ve `ProUpRegTx` operatör rotasyonları arasında `nProUpRegCooldownBlocks = 100` bekleme süresi (`bad-proupreg-cooldown`) zorunlu kılınır. 20 anahtarlı deterministik kriptografik anahtar havuzu (keypool `0..19`) geri dönüşü ise **yalnızca Regtest** ortamındaki otomatik birim/fonksiyonel test altyapısı için tanımlıdır ve Mainnet veya Testnet üzerinde asla aktif değildir. Bu mimari, Sybil saldırılarını ekonomik ve hesaplamalı açıdan imkansız hale getirir.

### B. DDoS ve Lider Hedefleme
* **Tehdit**: Bir sonraki blok üreticisinin IP adresi önceden bilinirse, saldırganlar blokzincirini durdurmak için düğüme DDoS saldırısı düzenleyebilir.
* **Önlem**: Liderler, sürekli güncellenen VRF tohumu (rolling VRF seed) kullanılarak seçilir. Düğümler seçim sıralamalarını yerel olarak hesaplar. Tohum yinelemeli olarak güncellendiğinden ve imzalar deterministik olduğundan, bir sonraki liderin kimliği imzalı bir blok başlığı yayınlayana kadar gizli kalır ve bu da önleyici hedeflemeyi engeller.

### C. Sabotaj, Ağ Gecikmesi ve Kilitlenme Kurtarma
* **Tehdit**: Çevrimdışı madenciler, ağ gecikmesi veya Model D altında 8+ birincil koltuğun (Model D öncesinde 5+) aynı anda düşmesi, Koordinatörün yeterli çözümü toplamasını engelleyerek blok üretimini durdurur.
* **Önlem**: Ağ, seçilen `GetAdamMinersCount(nHeight)` (Model D'de `15`, öncesinde `11`) madenci arasından `GetAdamThreshold(nHeight, nActiveMasternodes)` (bootstrap süresince aktif MN `< 8` iken `5`, Model D + `UPGRADE_HARDENING_V4` ile `nActiveMasternodes >= 8` olduğunda derhal **`8` / `15`**; bootstrap sonrasında Mainnet/Regtest üzerinde Model D ile **`8` / `15`** [öncesinde `7` / `11`]; Testnet üzerinde `3`) ile tanımlanan bir çoğunluk eşiğini iki otomatik kurtarma mekanizmasıyla birlikte uygular: (1) **Aynı Kulvar Yedek Koltuk Devri ($t \ge 60\text{ sn}$)** ile sessiz kalan birincil koltukların aynı teminat kulvarındaki (`MN -> MN`, `Coin-Lock -> Coin-Lock`, `Open PoW -> Open PoW`; yedek indeksler Model D'de `m >= 15`, öncesinde `11..16`) sıradaki yedek doğrulayıcılarla değiştirilmesi ve (2) **Zamana Bağlı Eşik Gevşetme ($t \ge 120\text{ sn}$)** ile eşiğin her `60 sn`'de bir `1` düşürülerek Model D altında `nActiveMasternodes >= 8` iken veya bootstrap sonrasında **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 8`** (`> 7` MN-dışı koltuk; Model D öncesinde `5`; `< 8` MN olan seyrek bootstrap döneminde `3`) tabanına kadar gevşetilmesi. `VERACK` senkronizasyonu (`MAX_ADAMSOL_SYNC_PER_PEER = 32`) + `60s` tıkanma yeniden yayını, **Yetim Çözüm Önbelleği (Orphan Solution Cache)**, **`4-of-5..11-of-15`** LLMQ BFT süper çoğunluğu + **`45s` çifte-imza önleme koruması**, R35-1 `5s` birincil çözüm ihmal vetosu ve düğüm genelindeki **`ActiveProposalGuard`**, uç tıkanmalarını, sansürü ve aynı ebeveyn blok üzerinde çift PoW+PoS blok önerisini engeller.

### D. Çift İmza Güvenliği
* **Tehdit**: %51 PoW veya %51 PoS gücüne sahip bir saldırgan blokzincirini yeniden düzenlemeye (reorganize) çalışır.
* **Önlem**: Blokzincirini yeniden düzenlemek, *hem* staking ağırlığının %51'ini hem de seçilen ADAM koordinatörü ve madencilerinin gizli anahtarlarını kontrol etmeyi gerektirir. Bu çift imzalı kilitleme, geçmişin yeniden düzenlenmesini neredeyse imkansız hale getirir.

---

## 6. İstatistiksel Analiz

ASIC'lere karşı ekonomik korumayı göstermek için madencilik donanımı dağılımını analiz ediyoruz.

Şu tanımları yapalım:
* $N$, toplam madencilik istemcisi sayısı olsun.
* $K$, standart bir GPU istemcisinin hash hızı (hash rate) olsun.
* FPGA'ler, GPU'lardan $7 \times$ daha verimli olsun ($7K$).
* ASIC'ler, GPU'lardan $50 \times$ daha verimli olsun ($50K$).

### Durum 1: Rekabetçi Yarış (Geleneksel PoW)
Ağın %10'u ASIC'lerden oluşuyorsa:
* Toplam ASIC gücü: $0.1N \times 50K = 5N K$
* Toplam GPU gücü: $0.9N \times K = 0.9N K$
* Çıkarılan ASIC bloklarının oranı: $\frac{5}{5.9} \approx 84.7$%

ASIC madencileri blok ödüllerinin neredeyse %85'ini kazanarak ağı merkezileştirir ve GPU madencilerini ayrılmaya zorlar.

### Durum 2: İş Birlikçi Tur (ADAM)
ADAM'da yalnızca seçilen düğümler katılır. Bir ASIC düğümünün seçilme olasılığı $P_e$, hash gücüne değil, aktif Masternode teminatındaki payına orantılıdır. 

Seçildikten sonra hafif bulmaca, hem GPU'lar hem de ASIC'ler tarafından anında çözülür (çünkü hedef $2^{\text{activeShift}}$ kadar gevşetilmiştir). 
* Katılımcı doğrulayıcı havuzu (Dengeli Model D kapsamında net blok ödülünün `%60`'ı, Model D öncesinde `%75`'i), kulvar farkı olmaksızın tüm $M = 15$ komite koltuğu arasında **eşit `1/15 = %4,00` oranında** (Dönem 0'da `0,6324 KRISTA`, `15/15` çözüldüğünde sıfır kalan; Model D öncesinde $M = 11$ koltukta `~%6,818` [`1,07795454 KRISTA`]) dağıtılır.
* Seçilen tek bir koltuğun blok başına kazanabileceği maksimum ödül, tüketici sınıfı bir GPU veya endüstriyel bir ASIC kullanmasından bağımsız olarak sabit tekil koltuk payı ile sınırlıdır.
* Pahalı hashing ASIC'lerine yatırım yapmak koltuk başına ek bir blok ödülü getirmez, bu da ASIC geliştirmeyi ekonomik olarak elverişsiz kılar.

---

## Kaynaklar

* **[1]** Nakamoto, S. (2008). *Bitcoin: A Peer-to-Peer Electronic Cash System.*
* **[2]** Ravencoin Team. (2018). *X16R Whitepaper.*
