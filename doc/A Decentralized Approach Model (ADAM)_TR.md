# Ağ Hash Gücünü ve Ödül Dağıtımını Merkeziyetsizleştirmek İçin Blokzincirlerinin PoW Bulmacalarını Çözmeye Yönelik Merkeziyetsiz Bir Yaklaşım Modeli (ADAM)

**Bedri Özgür Güler**  
*bedriguler@gmail.com*  

---

> [!NOTE]  
> *Bu makale, ADAM (A Decentralized Approach Model - Merkeziyetsiz Bir Yaklaşım Modeli) mutabakat mekanizmasının kavramsal çerçevesini ve KristaTech blokzincirindeki `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, **KTIP-0013 & KTIP-0016**) üretim uygulamasını sunmaktadır. Aslen Ravencoin'in algoritma tartışmaları için tasarlanan model; sıfır zincir sıfırlaması (genesis hash, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` değişmeden) korunarak KristaTech blokzinciri için tamamen uygulanmış ve uyarlanmıştır.*

---

## Özet

Bu makalede, Özel Entegre Devrelerin (ASIC'ler) ve Alanda Programlanabilir Kapı Dizilerinin (FPGA'ler) blok üretimini domine ettiği Proof-of-Work (PoW) mutabakatlı blokzincirlerindeki hash gücü merkezileşmesinin kaynağını analiz ediyoruz. Geleneksel "hash gücü yarışı" yerine iş birlikçi, dağıtık bir problem çözme modeli koyan merkeziyetsiz bir yaklaşım modeli (ADAM) öneriyoruz. Her blok yuvası için Aktif Masternode havuzundan bir koordinatör ile MN-dışı madenci havuzundan rastgele bir `10` koltuklu madenci komitesi seçerek, hafif paralelleştirilmiş PoW bulmacaları dağıtarak ve blok hash'ini oluşturmak için sıralı bir hashing zinciri kullanarak ADAM, ASIC üretmenin ekonomik olarak fizibil olmamasını sağlar. Ek olarak, güvenli ve çoklu imzalı hibrit bir mutabakat topolojisi oluşturmak için bu modeli `PoS + canlı öz-yenilemeli PoL` ve deterministik BFT LLMQ kesinliği ile entegre ediyoruz.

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
* $\text{scaledTarget} = \min(\text{Target} \ll \text{nAdamDifficultyShiftV2}, \text{powLimit})$ (Mainnet ve Testnet üzerinde $\text{nAdamDifficultyShiftV2} = 6$; Regtest doğrulamada `scaledTarget = ~UINT256_ZERO` / hedef kontrolünü atlar). Bu bit kaydırma işlemi (bit-shift) zorluğu gevşeterek, `Consensus::UPGRADE_MODELD` (`"ModelD"`, Blok `200`, `nVersion = 12`) altında bulmacanın hafif kalmasını ve hedef blok süresi (30 saniye) içinde çözülebilir olmasını sağlar *(tarihsel evrim notu: `v2.3.1.0` öncesindeki ayrı `UPGRADE_ADAM_V2` kapısı, `nVersion == 11` Fallback Modu ve `nAdamDifficultyShiftV1 = 10` kaldırılarak `UPGRADE_MODELD` Blok `200` epokunda konsolide edilmiştir)*.

Hashing algoritması indeksi, asimetrik `HashX11KVS` (`indeks 11`) hariç **`17` tek-geçişli (uniform) enerji tasarruflu algoritma** havuzundan (`kUniformAlgos`, `GetAdam3PermutationAlgos`) dinamik olarak atanır:
* **Standart Mod (Sürüm 12 — `UPGRADE_MODELD` Blok `200+`)**: Önceki bloğun hash'ine ve madencinin zorunlu 33 baytlık sıkıştırılmış açık anahtarına (`VerifyAdamSolution`) dayanarak, tek-geçişli `17` algoritma arasından **`4.080` farklı permütasyon** içinden deterministik olarak 3 farklı hashing algoritmasını ($\text{algo1}$, $\text{algo2}$ ve $\text{algo3}$) seçen 3-permütasyonlu bir seçici şema $\text{GetAdam3PermutationAlgos}(\text{hashPrevBlock}, \text{MinerPubKey}_i)$ kullanır *(önceki `UPGRADE_FAIRNESS` bayrağı `BASE_NETWORK` içine alınmış olup `17` tek-geçişli algoritma artık yerleşik konsensüs kuralıdır)*. Çözücü bu üç algoritmayı birleştirir:

  $$\text{PuzzleHash}_i = \text{algo1}\left( (\text{minerIdx} + 1) \times \text{algo2}\left( (\text{minerIdx} + 1) \times \text{algo3}(\text{Challenge}) \right) \right) \pmod{2^{256}}$$

#### 2. Durumsuz Hashing Zinciri (Blok Hashing)
Blok başlığını, seçilen tüm madencilerin işlerine kriptografik olarak bağlamak için, blok hash'i ($H_{\text{block}}$), seçilen tüm madencilerin hashing işlemlerini sıralı olarak zincirleyerek hesaplanır. 

Serileştirilmiş bir blok başlığı $S$ (`vAdamCoordinatorSig` ve `vQuorumSig`, `SER_GETHASH` ile hariç tutulurken `vAdamVRFProof` dahil edilir) için:
1. `nVersion >= 12` (`UPGRADE_MODELD` Blok `200+`) altında `CBlockHeader::GetHash()` (`src/primitives/block.cpp`) doğrudan $M = \text{vAdamMiners.size()}$ (KTIP-0016 kapsamında tüm **`10` Model D madenci komitesi koltuğu**, $1 \le M \le 32$) turunu çalıştırır *(tarihsel `fFallbackMode` / Sürüm 11 tek-geçişli yolu `v2.3.1.0` ile kaldırılmıştır; `BASE_NETWORK` Blok `1..199` kapsamındaki klasik `nVersion = 3` blokları ise `HashX11KVS` kullanır)*. Her $i \in \lbrace 0, \dots, M-1 \rbrace$ turunda hash entropisini korumak için tek bir aralarında asal çarpan $m_i$ hesaplanır:

   $$\text{roundHash}_i = \text{Hash}\left(\text{hashPrevBlock} \mathbin{\Vert} i\right)$$

   $$m_i = \max\left(\text{roundHash}_i[0] \mid 1, 3\right)$$

2. Sürüm `12` altında her $i$ turu için 3-permütasyonlu özetleme (`GetAdam3PermutationAlgos(hashPrevBlock, vAdamMiners[i])`) sıralı olarak zincirlenir:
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

`v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) üretim mutabakat akışı, **KTIP-0016 katı 3 katmanlı rol ayrımı (`0 -> 250 -> 4.200 KRISTA`)** üzerine kurulu bir **İş Birlikçi Hibrit Tur (Cooperative Hybrid Round)** olarak yapılandırılmıştır:

```mermaid
graph TD
    %% Havuz Olusturma ve Rol Ayrimi
    subgraph Pool_Construction ["1. Aday Dugum Havuzu ve Rol Ayrimi (GetAdamMinerPool / SelectAdamNodes)"]
        A1["Aktif KTDIP3 Masternode'lar (4.200 KRISTA; evodb)"] --> MNR["MN Havuzu (Komite Disi: Yalniz LLMQ / Pasif / Koord.)"]
        A2["Coin-Lock Madencileri (250 KRISTA CLTV, 100+ onay, 48B BLS+96B PoP)"] --> A4["MN-Disi Madenci Havuzu (minerPool)"]
        A3["Free Entry (0 KRISTA, HashX11KVS 15-19 bit, cap 150, 20-blok) + Bootstrap (Blok 1..199)"] --> A4
    end

    %% Dogrulama ve Tohum Hesaplama
    A4 --> B{"minerPool Boyutu >= Etkin Esik? (Mainnet/Regtest 5->3; Testnet 3)"}
    B -- "Hayir" --> C["Secim Basarisiz (Blok Erteleme)"]
    B -- "Evet" --> D["Surekli Tohum: Seed_H = Hash(Seed_H-1 || VRFProof_H-1)"]

    %% Koordinator Secimi (ADAM_MN_COORD_V6 vs Soguk Baslangic)
    D --> E{"Aktif KTDIP3 Masternode Var mi?"}
    E -- "Evet (100-Blok Olgunluk)" --> F1["Birincil Koordinator = SHA256D(Seed_H || ADAM_MN_COORD_V6) mod |MaturedMNs|"]
    F1 --> F1B["45sn PoBLS Yedek Devri: >=2 MN varken yalniz Aktif MN'ler XOR sirali"]
    E -- "Hayir (0 MN Soguk Baslangic)" --> G1["minerPool VRF Sirasi: Olgun Coin-Lock -> Coin-Lock -> Bootstrap -> En Dusuk Rank"]

    %% 10 Koltuklu MN-Disi Madenci Komitesi (KTIP-0016)
    D --> K10["ElectDualTrackValidators (UPGRADE_MODELD >= 200): 10 Madenci Koltugu"]
    K10 --> F5["5 Coin-Lock (%17,5 net) + 5 Free Entry (%17,5 net) - Cift Yonlu Tasma ile 10 Koltuk"]

    %% Calistirma ve Birlestirme
    F5 --> H["10 Madenci 17 Tek-Gecisli 3-Permutasyon (4.080) Bulmacalari Cozer (33B Anahtar)"]
    H --> I["Koordinator Cozumleri Birlestirir (3.000 ms Bekleme; >=60sn Ayni Kulvar Yedek Madenci)"]
    F1B --> I
    G1 --> I

    I --> J{"Gecerli Cozum >= Etkin Esik? (Mainnet/Regtest 5->3; Testnet 3)"}
    J -- "Hayir" --> K["45sn Koord. Devri / >=60sn Ayni Kulvar Yedek / >=120sn Esik Gevsetme (min 3)"]
    J -- "Evet" --> L["Koordinator VRFProof ve Blok Basligini Imzalar (vAdamCoordinatorSig)"]

    %% Uretici ve LLMQ Kesinlestirme
    L -- "PoW Blogu" --> M1["PoW Ureticisi: %20 (3,1620 KRISTA) + %100 Islem Ucretleri (vout[0])"]
    L -- "PoS Blogu (#602+ Mainnet, 1x-3x PoL)" --> M2["Staker vchBlockSig Imzalar: %17 (2,6877) + Ucretler | %3 Koord. (0,4743 rewarddb)"]
    M1 --> Q1["BFT LLMQ vQuorumSig (5->9->11->15; floor(2N/3)+1; 25s Koruma + 15s Slot; %35 Imzaci [KTLQ 202+ MN / 201+ TN-RT] + %10 Pasif MN; PoSe -5/+5/0)"]
    M2 --> Q1
    Q1 --> N1["Kesinlesen Model D Blogu (%93 Net = 15,81 KRISTA): %45 MN (%35 LLMQ + %10 Pasif) + %35 Madenci (%17,5 CL + %17,5 Free) + %20 Uretici; rewarddb (4,20 esik); Sahipsizler %50 OP_RETURN Yakim + %50 Hazine"]
```

### 0. Konsolide `3`-Girdili `Consensus::UpgradeIndex` ve Protokol Çerçevesi
`v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) sürümünde genesis hash (`00000d7b4d97465272fa0873f3dd993ff58078430b1a2e944474c5c18565b86a`), `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` kesinlikle değiştirilmeden (**sıfır zincir sıfırlama**) `src/consensus/params.h` ve `src/consensus/upgrades.cpp` içindeki `Consensus::UpgradeIndex` tablosu önceki `15` girdiden **`3` konsolide girdiye** indirgenmiştir:
1. **`Consensus::BASE_NETWORK` (`"Base"`, `ALWAYS_ACTIVE = 0`)**: Temel ağ ve Blok `1`'den (`nHeight >= 1`) itibaren kalıcı kurallar: yerel **SegWit/Taproot** (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` kompakt bloklar), **UTXO Hijyeni** (sıfır-UTXO `OP_RETURN <"KTBRN">` protokol yakımı, `240`-blokluk epok temel hazinesi), **Uyarlanabilir Kayıt PoW** (`HashX11KVS`, Mainnet `15–19` bit / Testnet `12–16` bit / Regtest `8–12` bit, `20`-blokluk challenge tazeliği, `240`-blokluk kiralama, 150 tavan), **KTDIP3 Deterministik Masternode'lar** (`protx`, `v3` `1..5` çoklu alıcı $\ge 2000$ bps, `MAX_PROTX_PAYLOAD_SCRIPT_SIZE = 2048`, BLS12-381), **KTIP-0013 Güvensiz Paylaşımlı Masternode'lar** (`OP_CTV`, `MuSig2`, BIP-371/373 PSBT, `COOP_EXIT_SEQUENCE = 0xfffffffd` Anında İşbirlikçi Çıkış, P2P `shmnoffer` `71011`, `shmnjoin` & `shmnocancel` `71013`) ve **KTIP-0015 Deterministik Birikimli Ödül Defteri (`rewarddb`)**.
2. **`Consensus::UPGRADE_MODELD` (`"ModelD"`, Mainnet, Testnet ve Regtest üzerinde yükseklik `200`)**: `PoS/PoL v12`, `BIP65` CLTV, `Time Protocol v2`, P2PKH blok imzaları, `Stake Min Depth v2` (Mainnet `600` onay $\to$ Blok 2 ilk coinbase'den `#602+` itibarıyla canlı PoS; Testnet `30`; Regtest `2`), `10` koltuklu ADAM/PoMBL işbirlikçi madenciliği, PoBLS koordinatör devri ve **KTIP-0016 Model D (`45/35/20`)** ekonomisini kapsayan birleşik Blok-`200` Hibrit Geçiş Epoku. 1-blok gecikmeli `"KTLQ"` LLMQ makbuzları Mainnet üzerinde **`202+`** (`nPrevHeight > nAdamQuorumEnforcementHeight = 200`), Testnet/Regtest üzerinde **`201+`** (`UPGRADE_MODELD + 1`, `IsModelDActive(nHeight - 1)`) yüksekliğinde devreye girer; ayrıca `nAdamQuorumEnforcementHeight = 200` (Mainnet; `0` Testnet/Regtest) ve `nTreasuryGovernanceStartHeight = 200` (Mainnet/Testnet; `100` Regtest) uygulanır.
3. **`Consensus::UPGRADE_TESTDUMMY` (`"Test_dummy"`, `NO_ACTIVATION_HEIGHT = -1`)**: Standart test ve yükseltme çerçevesi yer tutucusu.

*(Tarihsel Evrim Notu: Önceki sürümlerde yer alan `UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS`, `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM` ve `UPGRADE_POMBL` bayrakları kaldırılmıştır; artık aktif `Consensus::UpgradeIndex` enum üyesi değildir ve yalnızca tarihsel evrimi anlatırken anılır.)*

*(Korunan Çekirdek Mekanizmalar: `17` algoritmalı `3`-permütasyonlu ADAM bulmacaları [`4.080` V12 permütasyon], `PoS + canlı öz-yenilemeli PoL (1x–3x)` stake çekirdeği, `45s -> 60s -> 120s` PoBLS koordinatör/yedek/gevşetme zamanlayıcıları, `2/3` BFT LLMQ yeter çoğunluğu, BIP-141/143/144/341 SegWit/Taproot, BIP-324 v2 şifreli taşıma, MESCAL akıllı sözleşmeleri ve Sentry aktarım topolojisi eksiksiz korunur.)*

### 1. Aktif Düğüm Havuzu (`GetAdamMinerPool`) ve Madenci Kaydı
Aktif düğüm havuzu (`GetAdamMinerPool()`), ağdaki aktif **KTDIP3 Masternode**'lardan (`evodb`, harcanmamış `4.200 KRISTA` teminata sahip olanlar) ve aktif kayıtlı **MN-dışı madencilerden** zincir üstü deterministik olarak türetilir (`BASE_NETWORK` Blok `1+` itibarıyla tüm `Coin-Lock` ve `Free Entry` kayıt çıktıları `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` ön ekini taşımak ZORUNDADIR; `CheckRegistrationBlsBinding` ile doğrulanır [`bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls`], `blockHash` ve aktif-zincir yüklemi izleyen çatal-farkındalıklı `PinnedBLSEntry` ile LevelDB `"adamregcache_v5"` içinde kalıcı tutulur ve olgun Koordinatör VRF / PoBLS yedek önceliğine girmeden önce **`ADAM_VRF_KEY_MATURITY = 100` blok** beklemesi gerekir):
* **İki Geçerli Madenci Kayıt Yolu (`Coin-Lock` ve `Free Entry`)**:
  * **Coin-Lock (Bakiye Kilitleme) Kaydı (`250 KRISTA`)**: En az `250 KRISTA` (`MINER_REGISTRATION_LOCK_AMOUNT = 250 * COIN`) tutarının, en az `100` onaylı girdilerle (`ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100`) en az `nRegPeriod` blok boyunca kilitli kalacak bir CLTV kayıt çıktısına gönderilmesini gerektirir (`registerminer lock` RPC komutu ve konsensüs doğrulaması tüm yüksekliklerde geçerlidir; işlem başına `1` çıktı, blok başına `1` işlem [`ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1`] ve cüzdan başına `1` aktif koltuk ile sınırlıdır).
  * **Free Entry (Ücretsiz Giriş / Zero-Coin PoW) Kaydı (`0 KRISTA`)**: `BuildZeroCoinRegistrationHeaderPrefix` (`MatchPoWLockRegistration` üzerinden `"KRZC"` / `"SYBILV4"` (`Hash(challenge || blsPubKey)`) domain bağlamalı ve yakın tarihteki bir blok hash'ine eşlenen çevrim dışı (out-of-band) 7-seviyeli uyarlanabilir `HashX11KVS` Proof-of-Work bulmacasının **`0 KRISTA`** değerinde geçerli bir CLTV kayıt çıktısında sunulmasını gerektirir. Blok `1`'den itibaren kalıcı olarak açık olan Free Entry katmanı **150 aktif anahtar tavanı** (`MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS = 150`), **`20` blokluk challenge tazelik penceresi** (`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3 = 20`), Mainnet üzerinde **`240` blokluk kiralama ömrü** (`ADAM_ZEROCOIN_POW_REG_PERIOD_V2 = 240`; `UPGRADE_MODELD` sonrası Testnet ve Regtest üzerinde `50` blok) ve havuz yoğunluğuna göre uyarlanan zorluk sunar: Mainnet'te **`15–19` bit** (`<15: 15`, `15–34: 16`, `35–69: 17`, `70–109: 18`, `110+: 19`), Testnet'te **`12–16` bit**, Regtest'te **`8–12` bit**.
  * **`10 KRISTA PoW-Lock` Kaldırıldı ve Yasaklandı (`v2.3.1.0+` / KTIP-0016; `v2.6.0.0` altında da geçerli)**: Ara katman olan `10 KRISTA` Fonlu `PoW-Lock` tamamen kaldırılmıştır. Sıfır değerinden büyük (`txout.nValue > 0`) tüm `MatchPoWLockRegistration` çıktıları konsensüs (`CheckTransaction`, `CheckBlock`, `ConnectBlock`), mempool, madenci, RPC ve Qt katmanlarında koşulsuz olarak **`"bad-txns-powlock-deprecated"`** ile reddedilir (`MatchPoWLockRegistration` yalnızca `0 KRISTA` Free Entry için korunmuştur).
* **Kayıt Geçerlilik Süresi (`nRegPeriod`)**: `Coin-Lock` kaydının geçerlilik süresi Mainnet üzerinde `2.880` bloktur; Testnet ve Regtest üzerinde başlangıçta `2.880` blok olup `UPGRADE_MODELD` aktif olduğunda `100` bloğa düşürülür.
* **Genesis Başlangıç Aşaması (Bootstrap Madenci Havuzu)**: Çok az kayıtlı madencinin aktif olduğu erken aşamalarda zincirin durmasını önlemek için:
  * **Mainnet (`nAdamBootstrapLimit = 2.500`)** ve **Testnet (`nAdamBootstrapLimit = 100.000`)**: Blok yüksekliği `nAdamBootstrapLimit` değerinin altında olduğu sürece, havuz Blok `1..199` arasındaki klasik tek-imzalı PoW (`nVersion = 3`) blok üreticilerinin MN-dışı açık anahtarlarını (`GetAdamMinersCount + 2 = 12` sınırına kadar) otomatik olarak kaydeder. `UPGRADE_MODELD` Mainnet, Testnet ve Regtest üzerinde blok **`200`**'de eşzamanlı olarak aktifleşir.
  * **Regtest (`nAdamBootstrapLimit = 1.000`)**: Havuz, **`10` koltuklu** Model D komitesi, Koordinatör ve yedek yuvalar için otomatik testleri kolaylaştırmak amacıyla otomatik olarak `20` deterministik başlangıç açık anahtarını (`0..19`) içerir.

### 2. Deterministik Lider Seçimi (SSLE), 3 Katmanlı Rol Ayrımı ve `10` Koltuklu Komite
`Consensus::UPGRADE_MODELD` (Blok `200`) aktif olduğu her $H$ blok yüksekliği için ağ, deterministik bir tekli gizli lider seçimi (SSLE) algoritması (`SelectAdamNodes`) kullanır:
* Seçim işlemi sürekli güncellenen bir tohum (rolling seed) ve hash sırası kullanır:

  $$\text{Seed}_H = \text{Hash}\left(\text{Seed}_{H-1} \mathbin{\Vert} \text{VRFProof}_{H-1}\right), \qquad \text{Rank}_i = \text{Hash}\left(\text{Seed}_H \mathbin{\Vert} \text{PubKey}_i\right)$$

* **KTIP-0016 Katı 3 Katmanlı Rol Ayrımı (`0 -> 250 -> 4.200 KRISTA`)**:
  1. **Masternode Katmanı (`4.200 KRISTA`, KTDIP3) — Komite Dışlaması ve `ADAM_MN_COORD_V6` Koordinatör Seçimi**: `SelectAdamNodes`, `masternodeKeys` kümesindeki tüm Aktif Masternode anahtarlarını `minerPool`'dan kesin olarak çıkarır; Masternode'lar asla `vAdamMiners` veya yedek madenci listesine girmez. Masternode'lar münhasıran şunları yürütür:
     - **Dinamik `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQ İmzalama**: `floor(2N/3) + 1` süper çoğunluğu (`4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`), `UPGRADE_MODELD + 1` (`202+` Mainnet / `201+` TN-RT; `IsModelDActive(nHeight - 1)`) üzerinden otomatik 1-blok gecikmeli `"KTLQ"` makbuzu ve net havuzun **`%35,00`**'ı ($M \ge 25$ kararlı durumda; $M < 25$ erken aşamada `%35 * max(1, M) / 25` ölçeklenip artan kısım 1:1 ADAM havuzuna aktarılır) yalnızca doğrulanan imzacılara (`rewarddb`). (`< 5` MN bulunan erken bootstrap LLMQ yedeğinde `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` ile en fazla `2` Coin-Lock yedek koltuğu alınır.)
     - **Pasif Masternode Ödülü**: Net havuzun **`%10,00`**'u (`rewarddb`).
     - **PoBLS Koordinatörlüğü**: Aktif Masternode'lar mevcutken (`!masternodeKeys.empty()`), birincil Koordinatör en az **`ADAM_VRF_KEY_MATURITY = 100` blok** olgunluktaki Aktif MN'ler arasından (`maturedMns`, henüz olgunlaşmış MN yoksa `allMns`; `nProUpRegCooldownBlocks = 100`) **`SHA256D(adamSeed || "ADAM_MN_COORD_V6")`** üzerinden tekdüze (uniform) deterministik olarak seçilir. $t = 45\text{ sn}$ sonunda yedek devir açıldığında, `>= 2` Aktif MN varsa `GetAdamFallbackCoordinatorCandidates` **yalnız Aktif MN'ler** arasından XOR mesafesi sıralı (`RankValidatorsByPoBLSDistance`, `GetAdamFallbackCoordinatorForSlot`) aday listesi üretir (yalnızca `0` Aktif MN bulunduğunda soğuk başlangıç / Regtest yedeği `minerPool` içinden seçer: olgun `Coin-Lock` $\to$ `Coin-Lock` $\to$ `Bootstrap` $\to$ en düşük rank). PoS bloklarında imzalayan Koordinatör net havuzun **`%3,00`**'ünü (`0,47430000 KRISTA`, `rewarddb`) alır.
  2. **Coin-Lock Madencileri (`250 KRISTA` CLTV, `100+` onaylı girdi, blok başı maks `1` tx, tx başı `1` çıktı)**: `ElectDualTrackValidators`, **`ADAM_MODELD_MINERS_COUNT = 10`** koltuklu komitede **`ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5`** ayrılmış koltuk tahsis eder (net havuzun **`%17,50`**'i; Dönem 0'da çözülen koltuk başı `%3,50` = `0,55335000 KRISTA`).
  3. **Free Entry Madencileri (`0 KRISTA`, uyarlanabilir `15–19 bit` `HashX11KVS` PoW, cap 150, her zaman açık)**: `ElectDualTrackValidators`, `10` koltuklu komitede **`ADAM_MODELD_FREE_TRACK_QUOTA = 5`** kalıcı izinsiz koltuk tahsis eder (net havuzun **`%17,50`**'si; Dönem 0'da çözülen koltuk başı `%3,50` = `0,55335000 KRISTA`).
  - **Çift Yönlü Taşma (`Bidirectional Spillover`)**: Kulvarlardan birinde yeterli aday yoksa boş kalan yuvalar `10` koltuğa tamamlanacak şekilde karşı kulvara (`Coin-Lock <-> Free Entry`) taşar; kalan tüm MN-dışı adaylar aynı kulvar yedek kuyruğuna (`m >= 10`) alınır.
* **Standart Mod (`nVersion = 12`)**: `UPGRADE_MODELD` (Blok `200` Mainnet, Testnet ve Regtest) aktif olduğunda tüm bloklar **`nVersion = 12`** ile üretilir ve tam olarak **`10` madenci** (`vAdamMiners.size() == 10`) ile `10` çözüm yuvası (`vAdamSolutions.size() == 10`) zorunludur *(tarihsel Versiyon 11 Fallback Modu `v2.3.1.0` ile kaldırılmıştır)*.

### 3. Çözüm Aşaması (Hafif PoW)
Seçilen `10` MN-dışı madenci hafif PoW bulmacasını çözer ve kısmi çözümlerini P2P ağı üzerinden yayınlar (`ADAMSOL`, `VERACK` üzerinde güncel uca ait en fazla `MAX_ADAMSOL_SYNC_PER_PEER = 32` önbelleklenmiş çözüm senkronize edilir ve uç tıkandığında her `60s`'de bir yeniden yayınlanır). Çözüm şunları içerir:
* `nNonce`: Bulmacayı çözen 32-bitlik nonce değeri.
* `vchSig`: Madencinin çözülen `puzzleHash` üzerindeki kriptografik imzası; bu imza `VerifyAdamOrDip3Signature` üzerinden doğrulanır (`BASE_NETWORK` altında KTDIP3 deterministik Masternode'lar için boş `ecdsaSig` ile saf operatör BLS `blsPubKeyOperator` imzası; `Coin-Lock` ve `Free Entry` madencileri için `VerifyBLSWithECDSAFallback` yanında yalnızca kayıt çıktısına sabitlenen `<blsPubKey(48B)> <blsPoP(96B)>` BLS anahtarıyla imzalama zorunluluğu uygulanır).

### 4. Yetim Çözüm Önbelleği (Orphan Solution Cache)
Ağ yayılım gecikmesinin neden olduğu blok birleştirme durmalarını önlemek için düğümler, sırasız alınan çözümleri önbelleğe alır (`mapOrphanAdamSolutions`). Bir düğüm, önceli henüz işlenmemiş bir blok yüksekliği için bir bulmaca çözümü aldığında, bunu yetim önbelleğinde tutar ve öncel blok blok dizinine eklendiğinde işler.

### 5. Birleştirme, Doğrulama Çoğunluğu, Zamanlayıcılar (`45s -> 60s -> 120s`), PoSe, `45/35/20` & `rewarddb`
Koordinatör çözümleri birleştirir. Sabotajı veya çevrimdışı düğüm sorunlarını önlemek için ağ, seçilen **`10`** madenciden (`ADAM_MODELD_MINERS_COUNT = 10`) bir çoğunluk eşiği ($T = \text{GetAdamThreshold}(nHeight)$) zorunlu kılar (`nAdamQuorumEnforcementHeight = 200` Mainnet; `0` Testnet/Regtest):
* **Komite İmza Eşiği (`nAdamThresholdModelD`)**: Mainnet ve Regtest üzerinde **`5` / `10`** (`nAdamThresholdModelD = 5`), Testnet üzerinde **`3` / `10`** geçerli çözüm gerektirir.
* **PoBLS Koordinatör Yedek Devri ($t \ge 45\text{ sn}$)**: Birincil Koordinatör `45 sn` (`ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS = 45`) içinde blok üretemezse, her `30 sn` (`FALLBACK_COORDINATOR_SLOT_SECS = 30`) slotta XOR mesafesi sıralı yedek Koordinatör devri açılır (`>= 2` Aktif MN varken `GetAdamFallbackCoordinatorCandidates` yalnızca Aktif MN'leri seçer).
* **Aynı Kulvar Yedek Madenci Koltuk Devri ($t \ge 60\text{ sn}$)**: Birincil komite koltukları `nTimeElapsed >= 60 sn` (`ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS = 60`, her `ADAM_COMMITTEE_FALLBACK_SLOT_SECS = 30` saniyelik slotta ilerleyerek) boyunca sessiz kalırsa, `ResolveAdamCommitteeForTime` / `ValidateAdamCommitteeForTime` aktif Koordinatörün çözülmemiş birincil koltuklarını yalnızca aynı kulvardaki yedek madencilerle (`Coin-Lock -> Coin-Lock`, `Free Entry -> Free Entry`; yedek indeksler `m >= 10`) sıralı olarak değiştirmesine izin verir (bloğun kendi `CCoinsViewCache* pView` görünümüne göre doğrulanır).
* **Zamana Bağlı Eşik Gevşetme ($t \ge 120\text{ sn}$)**: Komite buna rağmen temel $T$ eşiğine ulaşamazsa, `GetAdamEffectiveThreshold(nHeight, nTimeElapsed)` fonksiyonu $t = 120\text{ sn}$ (`ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS = 120`) itibarıyla her `60 sn`'de (`ADAM_THRESHOLD_RELAXATION_SLOT_SECS = 60`) bir eşiği `1` düşürerek Mainnet ve Regtest'te `5 -> 4 -> 3` üzerinden **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`** tabanına indirir (Testnet tabanı zaten `3` olduğundan sabit kalır).
* **KTIP-0016 Model D (`45 / 35 / 20`) Ödül Dağılımı, PoSe Puanlaması ve KTIP-0015 `rewarddb`**: Dönem `0`'da brüt blok ödülü **`17,00000000 KRISTA`** (`2.880` blok/gün, her `259.200` blokta `-%2,15` azalma) olup `BASE_NETWORK` (UTXO Hijyeni) kapsamında **`%7,00` durumsuz `240`-blokluk epok Temel Hazinesi** (`1,19000000 KRISTA`/blok) ayrıldıktan sonra kalan **`%93,00` Net Havuz (`15,81000000 KRISTA`/blok)** tam **`45 / 35 / 20`** oranında dağıtılır:
  - **Pasif Masternode (`%10,00`)**: `1,58100000 KRISTA`/blok (`4.553,28 KRISTA`/gün) — `rewarddb` içinde birikir.
  - **Yalnız İmzacılara BFT LLMQ (`%35,00`)**: `5,53350000 KRISTA`/blok (`15.936,48 KRISTA`/gün) — `UPGRADE_MODELD + 1` (`201`) itibarıyla `IsModelDActive(nHeight - 1)` ile zorunlu 1-blok gecikmeli `"KTLQ"` makbuzundaki doğrulanmış imzacılara eşit **`%35 / N`** payı (`llmq::GetQuorumThreshold(N)` = **`4-of-5`, `7-of-9`, `8-of-11`, `11-of-15`** BFT süper çoğunluğu; `< 5` MN bootstrap yedeğinde `LLMQ_FALLBACK_COIN_LOCK_CAP = 2`; slot hizalı `QUORUM_EQUIVOCATION_GUARD_SECS = 25` + `QUORUM_MIN_SLOT_SETTLE_SECS = 15` [`ComputeQuorumProposalSlot`] ve `qblockprop` `5s` ihmal vetosu); `rewarddb` içinde birikir.
  - **ADAM Madenci Komitesi (`10` Koltuk, `%35,00`)**: `5,53350000 KRISTA`/blok (`15.936,48 KRISTA`/gün) — `5` Coin-Lock (`%17,50`) + `5` Free Entry (`%17,50`); geçerli 33B sıkıştırılmış pubkey ile çözüm sunan (`!vAdamSolutions[i].empty()`) her koltuk kulvar ayrımı olmaksızın eşit **`%3,50` (`0,55335000 KRISTA`/çözülen koltuk)** alır (kalan satoshiler yalnız `10/10` çözüldüğünde verilir); `rewarddb` içinde birikir.
  - **Blok Üreticisi (`%20,00` + `%100` tx ücretleri)**: PoW bloklarında **`%20,00`** (`3,16200000 KRISTA` + ücretler, anında `vout[0]` — eşleşen `rewarddb` ödemesiyle birleşir); PoS bloklarında **`%17,00` Staker** (`2,68770000 KRISTA` + ücretler, anında coinstake) + **`%3,00` İmzacı Koordinatör** (`0,47430000 KRISTA`, `rewarddb` içinde birikir).
  - **Sahipsiz Paylar (`nUnclaimedPartSplit`)**: Çözülmeyen komite koltukları ve imzasız LLMQ yuvaları `%0` alırken sahipsiz paylar **%50 anında sıfır-UTXO `OP_RETURN <"KTBRN">` Protokol Yakımına** (`nExpectedBurn = nUnclaimedPartSplit / 2`) ve **%50 Birikimli Hazineye** (`rewarddb`) aktarılır.
  - **KTIP-0015 `rewarddb` Ödeme Parametreleri**: Blok `1`'den (`BASE_NETWORK`) itibaren aktif; Dönem 0 ödeme eşiği **`4,20000000 KRISTA`** (`max(0,01, GetBlockValue * 21 / 85)`), `2.880` blok (`24 saat`) hareketsizlik ödemesi (`>= 0,0001 KRISTA`), `259.200` blok (`90 gün`) toz altı (`< 0,0001 KRISTA`) yakım budaması, blok başına en fazla `16` ödeme, 1-blok gecikmeli FIFO.
  - **Güncel Zincir Üstü PoSe Puanlaması**: Doğrulanmış `"KTLQ"` LLMQ imzacıları (`vVerifiedLlmqSigners`) ve bloğu imzalayan aktif Koordinatör (`signingCoordKey`) **`-5` PoSe** iyileşmesi alırken, **`+5` PoSe** cezası **YALNIZCA** zincir üstünde yedek tarafından değiştirilen kaçırılmış birincil Koordinatöre (`missedPrimaryCoordKey`) uygulanır; LLMQ imzalamayanlara **`0` ceza** verilir ve `nPoseReviveCooldownBlocks = 120` (Mainnet; `12` Testnet/Regtest) geçerlidir. (`ADAM_SOLUTION_GRACE_WINDOW_MS = 3.000 ms` ve `LLMQ_SIG_GRACE_WINDOW_MS = 1.000 ms` pencereleri yavaş katılımcılara adil süre tanır; PoW bloklarında her `IsCoinStake()` işlemi `bad-cs-in-pow` ve sıfır olmayan PoW-Lock çıktısı `bad-txns-powlock-deprecated` ile reddedilir.)

Çoğunluk sağlanırsa Koordinatör, sürekli güncellenen tohumu imzalayarak `vAdamVRFProof` üretir ve KTDIP3 deterministik Masternode'lar için `SignBLSOperatorOnly` (`BASE_NETWORK` altında Blok `1+` kalıcı) veya `0`-MN soğuk başlangıç yedeğinde hibrit BLS12-381 + ECDSA geri çekilme imza mekanizması (`SignBLSWithECDSAFallback`) kullanarak nihai blok başlığını imzalar (`vAdamCoordinatorSig`).

### 6. İş Birlikçi Proof-of-Stake (PoS)
$\ge 200$ (`UPGRADE_MODELD`) bloklarında mutabakat PoS ile entegre olur (`Stake Min Depth v2` Mainnet'te `600` onay şartı koyduğundan canlı öz-yenilemeli PoL `1x–3x` PoS blokları Blok 2 ilk coinbase'den **`#602+`** itibarıyla başlar; Testnet `30`, Regtest `2`; `ADAM_SLOT_PRIORITY_WINDOW_MS = 2.500 ms`). `v2.4.0.0` altında staker'ın cüzdanı `STAKE_SCAN_BATCH_SIZE = 256` UTXO tarayarak `IsBetterPoSKernelScore` ile sıralanan en fazla `MAX_BEST_STAKE_CANDIDATES = 4` en iyi çekirdeği seçer ve çekirdek hash zorluğunu doğrular (kümülatif `CalculateMPAWeight()` kullanarak). Geçerli staking adayları bulunduğunda, staker'ın cüzdanı `SelectAdamNodes` aracılığıyla mevcut blok yüksekliği için seçilen `10` madenciyi (`5` Coin-Lock + `5` Free Entry) ve Aktif MN Koordinatörünü alır, ardından bu madenciler tarafından çözülen hafif PoW bulmacalarını P2P ağı bellek önbelleğinden (`mapAdamSolutionsCache`) toplar. Çözüm çoğunluk eşiği henüz karşılanmamışsa blok şablonu üretimi ertelenir. Eşik karşılandığında, aktif Koordinatör anahtarı yerel düğümdeyse `vAdamVRFProof` ve `vAdamCoordinatorSig` doğrudan imzalanır; aktif Koordinatör uzak bir Masternode düğümündeyse staker P2P ağı üzerinden ECDSA kimlik doğrulamalı bir `POSCOORDREQ` (`SignPoSCoordRequest`, `15 sn` içinde eş başı `32` ve `/16` alt ağ başı `64` hız sınırı) yayınlar, uzak Koordinatör ise `VerifyPoSCoordRequestAuth` ve `TestBlockValidity` kontrollerini geçirip `ThreadPoSCoordAuction` (`800 ms` varsayılan açık artırma penceresi) içinde adayları yarıştırır, `AcquireCoordinatorProposalSlot` yuvasını ayırarak kazanan çekirdek için `POSCOORDSIG` (`vAdamVRFProof` + `vAdamCoordinatorSig`) yanıtını döndürür (ardından LLMQ `RequestBlockQuorumSig` ile `4-of-5..11-of-15` `vQuorumSig` alınır). Son olarak staker, staking UTXO gizli anahtarını (`vchBlockSig`) kullanarak bloğu imzalar; böylece tamamen bağımsız düğümler arasında dahi PoS (`%17 + %100` ücretler anında coinstake), ADAM Koordinatör (`%3 rewarddb`) ve LLMQ BFT güvenliğini birleştiren çoklu imza kilidi sağlanır.

---

## 5. Güvenlik Analizi ve Önlemler

ADAM'ın KristaTech blokzincirindeki `v2.6.0.0` (`develop`) üretim uygulaması, birkaç standart mutabakat güvenlik açığına karşı sağlamlaştırılmıştır:

### A. Sybil Saldırıları
* **Tehdit**: Kötü niyetli bir aktör, oy gücünün çoğunluğunu elde etmek ve lider seçimini kontrol etmek için binlerce ucuz sanal özel sunucu (Sybil) kurar.
* **Önlem**: KristaTech, Mainnet ve Testnet üzerinde seçim havuzunu **KTIP-0016 katı 3 katmanlı rol ayrımı (`0 -> 250 -> 4.200 KRISTA`)** kapsamındaki zincir üstü doğrulanabilir Sybil-dirençli kulvarlarla sınırlandırır:
  - **Masternode'lar (`4.200 KRISTA`, KTDIP3)**: Yalnızca LLMQ / Pasif MN / PoBLS Koordinatörü rollerini yürütür ve `SelectAdamNodes` ile madenci komitesinden tamamen hariç tutulur.
  - **Coin-Lock Madencileri (`250 KRISTA` CLTV)**: En az `100` onaylı girdi, tx başına `1` çıktı ve blok başına en fazla `1` tx kısıtıyla `5` ayrılmış koltuğa erişir.
  - **Free Entry Madencileri (`0 KRISTA`)**: Blok `1`'den itibaren `5` kalıcı koltuk için açık olup **150 aktif anahtar tavanı**, uyarlanabilir **`15–19` bit Mainnet** (`12–16` Testnet, `8–12` Regtest) `HashX11KVS` PoW, **`20` blokluk challenge tazeliği**, Mainnet **`240` blokluk kiralama** ve `< 2.500` yüksekliği altında Blok `1..199` coinbase bootstrap yedeği ile sınırlandırılır.
  - **`10 KRISTA PoW-Lock` Kaldırılmıştır**: Sıfır olmayan tüm `MatchPoWLockRegistration` çıktıları `"bad-txns-powlock-deprecated"` ile reddedilir.
  - Ayrıca `BASE_NETWORK` (Blok `1+`) altında zorunlu `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` sabitlemesi (`"KRZC"`/`"SYBILV4"` ile `Hash(challenge || blsPubKey)` bağlaması), **`ADAM_VRF_KEY_MATURITY = 100` blok** olgunluğu, `nProUpRegCooldownBlocks = 100` (`bad-proupreg-cooldown`) ve `nPoseReviveCooldownBlocks = 120` bekleme süresi uygulanır. `20` anahtarlı deterministik keypool (`0..19`) geri dönüşü ise **yalnızca Regtest** test altyapısı içindir. Bu mimari, Sybil saldırılarını ekonomik ve hesaplamalı açıdan imkansız hale getirir.

### B. DDoS ve Lider Hedefleme
* **Tehdit**: Bir sonraki blok üreticisinin IP adresi önceden bilinirse, saldırganlar blokzincirini durdurmak için düğüme DDoS saldırısı düzenleyebilir.
* **Önlem**: Birincil Koordinatörler rolling VRF tohumu ve `SHA256D(adamSeed || "ADAM_MN_COORD_V6")` üzerinden, madenciler ise `Rank_i` üzerinden yerel olarak deterministik belirlenir. Tohum yinelemeli güncellendiğinden ve imzalar deterministik olduğundan, bir sonraki blok üreticisi ve Koordinatörün kimliği imzalı başlık yayınlanana kadar öngörülemez.

### C. Sabotaj, Ağ Gecikmesi ve Kilitlenme Kurtarma
* **Tehdit**: Çevrimdışı madenciler, ağ gecikmesi veya `10` birincil koltuktan `6+`'sının aynı anda düşmesi, Koordinatörün yeterli çözümü toplamasını engelleyerek blok üretimini durdurur.
* **Önlem**: Ağ, `ADAM_MODELD_MINERS_COUNT = 10` (`5` Coin-Lock + `5` Free Entry) madenci arasından **`nAdamThresholdModelD = 5`** (Mainnet & Regtest; Testnet `3`) çoğunluk eşiğini üç otomatik kurtarma katmanıyla (**`45s -> 60s -> 120s`**) birlikte uygular: (1) **$t \ge 45\text{ sn}$ PoBLS Koordinatör Yedek Devri** (`30 sn` slotlarla `GetAdamFallbackCoordinatorCandidates` XOR sıralaması; `>= 2` Aktif MN varken yalnız Aktif MN'ler), (2) **$t \ge 60\text{ sn}$ Aynı Kulvar Yedek Madenci Koltuk Devri** (`Coin-Lock -> Coin-Lock`, `Free Entry -> Free Entry`; `m >= 10`) ve (3) **$t \ge 120\text{ sn}$ Zamana Bağlı Eşik Gevşetme** (`60 sn`'de `1` düşerek **`ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3`** tabanına inmesi). `VERACK` senkronizasyonu (`MAX_ADAMSOL_SYNC_PER_PEER = 32`) + `60s` yeniden yayın, **Yetim Çözüm Önbelleği**, **`4-of-5..11-of-15`** LLMQ BFT süper çoğunluğu + **`25s` çift-imza önleme koruması** (`15s` yerleşme slotu), `5s` ihmal vetosu ve **`ActiveProposalGuard`**, uç tıkanmalarını, sansürü ve çift PoW+PoS önerisini engeller.

### D. Çift İmza Güvenliği
* **Tehdit**: %51 PoW veya %51 PoS gücüne sahip bir saldırgan blokzincirini yeniden düzenlemeye (reorganize) çalışır.
* **Önlem**: Blokzincirini yeniden düzenlemek, *hem* staking ağırlığının %51'ini hem de seçilen ADAM koordinatörü, `10` madenci komitesi ve `2/3` BFT LLMQ Masternode yeter çoğunluğunun gizli anahtarlarını kontrol etmeyi gerektirir. Bu çok katmanlı imza kilitlemesi, geçmişin yeniden düzenlenmesini neredeyse imkansız hale getirir.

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
ADAM'da yalnızca seçilen `10` MN-dışı madenci komitesi katılır (`Masternode` düğümleri madenci komitesine değil LLMQ, Pasif MN ve PoBLS Koordinatör katmanlarına katılır). Bir madenci düğümünün komiteye seçilme olasılığı $P_e$, ham PoW hash gücüne ($K$ veya $50K$) değil, kayıtlı kulvarındaki (`5` Coin-Lock veya `5` Free Entry koltuğu) tekil kayıtlı kimlik oranına bağlıdır.

Seçildikten sonra hafif 3-permütasyonlu (`17` tek-geçişli algoritma, `4.080` permütasyon) bulmaca, hem CPU/GPU'lar hem de ASIC'ler tarafından anında çözülür (çünkü hedef $2^{\text{nAdamDifficultyShiftV2}} = 2^6$ kadar gevşetilmiştir). 
* KTIP-0016 Model D kapsamında madenci komitesi havuzu (net blok ödülünün **`%35,00`**'u: `5` Coin-Lock = `%17,50` + `5` Free Entry = `%17,50`), tüm **$M = 10$** komite koltuğu arasında **eşit `1/10` = net havuzun `%3,50`'ü oranında** (Dönem 0'da koltuk başı `0,55335000 KRISTA`, `10/10` çözüldüğünde sıfır kalan satoshi; `rewarddb` üzerinden birikir) dağıtılır.
* Seçilen tek bir koltuğun blok başına kazanabileceği maksimum ödül, tüketici sınıfı bir CPU/GPU veya endüstriyel bir ASIC kullanmasından bağımsız olarak sabit tekil koltuk payı (`0,55335000 KRISTA`) ile sınırlıdır.
* Pahalı hashing ASIC'lerine yatırım yapmak koltuk başına ek bir blok ödülü getirmez, bu da ASIC geliştirmeyi ekonomik olarak elverişsiz kılar.

---

## Kaynaklar

* **[1]** Nakamoto, S. (2008). *Bitcoin: A Peer-to-Peer Electronic Cash System.*
* **[2]** Ravencoin Team. (2018). *X16R Whitepaper.*
