# MESCAL: UTXO Blokzincirleri İçin Sınırlı, Durumsuz Bildirimsel Akıllı Sözleşme Dili ve Taproot Taahhüt Mimarisi

**Protokol Hedefi:** KristaTech Core `v2.1.0.0` (`PROTOCOL_VERSION = 71002`, `UPGRADE_SEGWIT = 1`, KTIP-0008 `v1.0.0`)  
**Uygulama Modülleri:** `src/script/mescal.h`, `src/script/mescal.cpp`, `src/script/interpreter.cpp`, `src/rpc/rawtransaction.cpp`, `src/script/sigcache.cpp`  
**Belge Sınıflandırması:** Biçimsel Programlama Dilleri ve Kriptografik Sistemler Şartnamesi

---

**Özet**

Yüksek ifade gücüne sahip akıllı sözleşme platformları, Turing tamlığı uğruna genellikle statik öngörülebilirlikten ödün vererek konsensüs düğümlerini yeniden giriş (*reentrancy*), sınırsız durum büyümesi, gaz tahmin hataları ve karmaşık statik analiz engellerine açık hâle getirir. Buna karşılık ham yığın tabanlı UTXO betik dilleri deterministik doğrulamayı sağlarken kırılgan geliştirici ergonomisine ve manuel yığın çerçevesi mühendisliğine mahkûm kalır. Bu çalışmada, KristaTech `v2.1.0.0` (`PROTOCOL_VERSION = 71002`, KTIP-0008 şartnamesi) bünyesinde devreye alınan **durumsuz UTXO harcama politikası dili** ve **Yerel SegWit Taproot** taahhüt katmanı (BIP-141/143/144/173 tanık ayrımı ile BIP-340/341/342 betik ve BIP-350 Bech32m çıktı katmanı; hem anahtar-yolu hem betik-yolu tanıkları boş `scriptSig` ile yerel `scriptWitness` içinde taşınır) **MESCAL** (*Minimalistically Envisioned Smart Contract Assembling Language*) sunulmaktadır. MESCAL; insan tarafından denetlenebilir JSON soyut sözdizimi ağacını (AST) tamamen durumsuz, ileri dallanmalı Bitcoin tarzı işlem kodlarına derleyen (`CMescal::Compile`), önceliklendirilmiş örüntü eşleme tabanlı bir geri derleyici (`CMescal::Decompile`) ve yerel BIP-341/342/350 Taproot-MAST kapsüllemesi (`compilemescaltotaproot`) içeren bütünleşik bir mimari benimser. Paylaşılan koşul takma adları üzerinden üstel Yönlü Çevrimsiz Çizge (DAG) patlamasına açık kalan salt AST derinlik sınırlamasına bel bağlamak yerine MESCAL, derinlik tavanı (`MAX_MESCAL_CONDITION_DEPTH = 32`), `1 MB` JSON boyutu sınırı, `520` bayt veri itme üst limiti ve `10.000` bayt çıkış betiği sınırıyla birlikte küresel bir monoton adım bütçesi (`nSteps <= 2048`) zorunlu kılar. Eşzamanlı olarak KristaTech konsensüs yorumlayıcısı, eski durumlu VM işlem kodlarını (`OP_MLOAD`, `OP_MSTORE`, `OP_SLOAD`, `OP_SSTORE`, `OP_PUBLISH`, `OP_RUN`, `OP_UPDATE_STATUS`) ve sınırsız aritmetik ilkelleri (`OP_MUL`, `OP_DIV`, `OP_MOD`, `OP_LSHIFT`, `OP_RSHIFT`) devre dışı bırakırken, cüzdan saklama izolasyonu (`SEC-13`) Proof-of-Stake (PoS) bütünlüğünü korumak amacıyla özel MESCAL ve Taproot çıktılarını `ISMINE_WATCH_ONLY` sınıfına ayırır. Çalışmada MESCAL'in Genişletilmiş BNF dilbilgisi ve `16` temel rol ile koşullu birleştiriciler üzerindeki işlemsel anlambilimi biçimselleştirilmekte; polinom derleme sınırları, kısmi gidiş-dönüş tersinirliği, sonlanma determinizmi, Taproot öngörüntü bağlayıcılığı, doğrulama ağırlığı sağlamlığı ve `SEC-13` saklama ayrımını kanıtlayan altı biçimsel teorem ispatlanmakta ve HTLC atomik takaslar, hakemli emanet, protokole bağlı madenci kaydı ile Taproot ölü adam anahtarını (*dead man's switch*) kapsayan dört eksiksiz sözleşme belirtimi analiz edilmektedir.

---

## 1. Giriş ve Tasarım Felsefesi

Dağıtık defterler *sözleşme ifade gücü* ile *konsensüs doğrulanabilirliği* arasında temel bir tasarım gerilimiyle karşı karşıyadır. Hesap tabanlı sanal makineler (başta Ethereum Sanal Makinesi, EVM [4] olmak üzere) küresel değiştirilebilir depolama, dinamik mesaj çağrıları ve çalışma zamanında gaz ölçümüyle sınırlandırılan Turing-tam döngüler sunar. Bu paradigma zengin durum makinelerine imkân tanısa da, devreye alma öncesi biçimsel doğrulamayı genel durumda karar verilemez (*undecidable*) hâle getirir ve tarihsel olarak yeniden giriş, depolama yuvası çakışmaları, aritmetik taşmalar ve gaz tükenmesi hizmet engelleme (DoS) vektörleri gibi tümleşik zafiyet sınıflarına yol açmıştır [5].

Bitcoin'in [1] öncülük ettiği Harcanmamış İşlem Çıktısı (UTXO) blokzincirleri ise dikey bir yaklaşım sergiler: her işlem çıktısı, sağlanması yalnızca harcama anındaki işlem bağlamına, zaman kilidi kısıtlarına ve tanık (*witness*) verisine bağlı durumsuz bir harcama yüklemi (*predicate*) kodlar. Ne var ki karmaşık kovenantları (*covenants*), çok taraflı emanet sözleşmelerini, zaman kilitli kurtarma yollarını veya Karma Zaman Kilitli Sözleşmeleri (HTLC) doğrudan ham yığın işlem kodlarıyla yazmak hataya açık, denetçiler için okunması güç ve düşük seviyeli yığın manipülasyonuna sıkı sıkıya bağımlı kalır [2, 3].

**MESCAL** (*Minimalistically Envisioned Smart Contract Assembling Language*), KristaTech (`v2.1.0.0`, `PROTOCOL_VERSION = 71002`, KTIP-0008 [14]) içerisinde *KISS* (*Keep It Simple, Stupid*) mühendislik ilkesi altında bu ödünleşimi çözer. Değişken küresel durum veya durumlu sanal makine eklentileri eklemek yerine MESCAL, yapısal yüklem bileşimini durumsuz KristaTech Betik koduna ve isteğe bağlı olarak gizlilik koruyucu BIP-341 Taproot Merkle Soyut Sözdizimi Ağaçlarına (MAST) [8] deterministik biçimde derlenen bildirimsel bir JSON şartnamesine yükseltir.

Bu çalışma, doğrudan KristaTech `v2.1.0.0`'ın `CMescal` derleyicisi (`src/script/mescal.h`, `src/script/mescal.cpp`), konsensüs yorumlayıcısı (`src/script/interpreter.cpp`) ve cüzdan saklama kurallarına dayanarak beş özgün teknik katkı sunmaktadır:

1. **Biçimsel Dil Tanımı:** MESCAL'in dört bölümlü bildirimsel şeması (`basic`, `condition`, `contract`, `active_contract`) için tam Genişletilmiş Backus–Naur Formu (EBNF) dilbilgisi ile tüm `16` temel `basic` rolü ve iç içe `if-condition` dallanmasına ilişkin tipleme kısıtları ortaya konmaktadır.
2. **Sınırlı DAG-Güvenli Derleme ve Yapısal Geri Derleme:** KristaTech derleyicisi (`Algoritma 1`) ile örüntü-öncelikli geri derleyicisi (`Algoritma 2`) biçimselleştirilmekte; derinlik tavanının (`MAX_MESCAL_CONDITION_DEPTH = 32`) küresel monoton adım sayacı (`++nSteps <= 2048`) ile eşleştirilmesinin üstel DAG-bombası derleme saldırılarını nasıl engellediği (**Teorem 1**) ve tam ile normalleştirilmiş gidiş-dönüş tersinirlik sınırları (**Teorem 2**) kanıtlanmaktadır.
3. **Durumsuz Yürütme ve Durumlu İşlem Kodlarının Kullanımdan Kaldırılması:** KristaTech'in eski SWMP/DECENOMY durumlu VM işlem kodlarını (`OP_MLOAD`–`OP_UPDATE_STATUS`) ve sınırsız aritmetik işlem kodlarını `SCRIPT_ERR_DISABLED_OPCODE` yoluyla nasıl devre dışı bıraktığı belgelenerek sonlu yürütme (**Teorem 3**) ispatlanmaktadır.
4. **Taproot MAST Bağlayıcılığı ve Çift Şemalı Tapscript Doğrulaması:** `compilemescaltotaproot` algoritması (`Algoritma 3`), sözlükbilimsel `ComputeTapBranchHash` taahhütleri (**Teorem 4**) ve KristaTech'in `SIGVERSION_TAPSCRIPT` altında hem `32` baytlık BIP-340 Schnorr hem de `33/65` baytlık ECDSA imzalarını `'S'` alan ayrımı yapan SigCache ve doğrusal doğrulama ağırlığı bütçesiyle doğrulayan kuralları (**Teorem 5**) biçimselleştirilmektedir.
5. **Saklama Ayrımı ve Protokol Bağlantıları:** Özel Yerel SegWit Taproot/MESCAL betikleri için `SEC-13` cüzdan izolasyonu (`ISMINE_WATCH_ONLY`) ile kanonik `TX_CLTV_TIMELOCK` Proof-of-Stake stake etme ayrımı (**Teorem 6**), protokole bağlı madenci kaydı ilkelleri (`coin-lock-miner`, `pow-miner` ve V4 `48B + 96B` BLS ön ekleri), gidiş-dönüş geri derlemeli çift hedefli `"legacy"`/`"tapscript"` (`OP_CHECKSIGADD`) kod üretimi ve dört eksiksiz sözleşme inşası incelenmektedir.

---

## 2. Tehdit Modeli, Dil Mimarisi ve Biçimsel Dilbilgisi

### 2.1 Yürütme Modeli, Tehdit Modeli ve Durumsuz Güvenceler

Karşılıklı olarak güvenilmeyen katılımcıların tam düğümler tarafından doğrulanan UTXO kilitleme betikleri yazdığı, yayınladığı, derlediği, geri derlediği ve harcadığı kısmi eşzamanlı (*partially synchronous*) halka açık bir Bizans konsensüs ağı ele alınmaktadır. Bir saldırgan $\mathcal{A}$, betik katmanına karşı dört ana saldırı sınıfı deneyebilir:

- **Derleyici Hizmet Engelleme (DAG Bombaları ve Bellek Tükenmesi):** RPC veya UI derleyici uç noktalarına bozuk, aşırı iç içe geçmiş ya da kombinatoryal olarak takma ad veren JSON tanımları göndererek yığın taşması, üstel AST gezinme süresi veya bellek tükenmesi tetiklemek.
- **Konsensüs Yorumlayıcısı DoS (Karesel/Üstel Doğrulama):** Blok doğrulamayı kilitlemek için aşırı imza kontrolü, kısıtsız döngü yapıları veya dev yığın itmeleri içeren betikler üretmek.
- **Bozulabilirlik (*Malleability*) ve Öngörüntü/Çakışma Eşdeğerliği:** Tanık kodlamalarını değiştirmek (`NULLFAIL` ihlalleri), Merkle ağacındaki harcama koşullarını ikame etmek veya bağlamlar arası imza tekrarından (*replay*) yararlanmak.
- **Cüzdan Muhasebesi ve Stake Karıştırma (`SEC-13`):** Kurban bir doğrulayıcı cüzdana doğrulanmamış üçüncü taraf öngörüntülerine veya karmaşık koşullara bağlı kovenant UTXO'ları göndererek harcanabilir bakiyeyi şişirmek ya da geçersiz PoS coinstake blok üretimini tetiklemek.

Durumlu zafiyet sınıflarını tasarım gereği ortadan kaldırmak için MESCAL **salt UTXO durumsuzluğu** uygular: betik yürütme girdi olarak yalnızca harcama tanık yığınını, serileştirilmiş betik baytlarını ve değiştirilemez işlem/blok yüksekliği üstverisini (`nLockTime`) alır; kalıcı depolama yan etkisi üretmeksizin yalnızca bir Boole kabul kararı döndürür.

### 2.2 Bildirimsel Dört Bloklu Şema

KTIP-0008 ve `doc/MESCAL.md` uyarınca üst düzey bir MESCAL şartnamesi, toplam boyutu `jsonStr.size() <= 1,000,000` bayt ile sınırlandırılmış en fazla dört yapılandırılmış sözlük içeren bir UTF-8 JSON nesnesidir:

1. **`basic`**: Kullanıcı tanımlı sembolik tanımlayıcıları $\mathit{id} \in \Sigma^+$ temel eylem tanımlayıcılarına eşleyen bir sözlüktür; her girdi kapalı $\mathcal{R}_{\text{basic}}$ kümesinden (`16` rol) zorunlu bir `"role"` etiketi taşır.
2. **`condition`**: Adlandırılmış koruma tanımlayıcılarını koşullu dallanma düğümlerine (`"role": "if-condition"`) eşler; her düğüm sıralı bir `"expressions"` dizisi (`OP_IF` öncesinde değerlendirilen Boole yüklemleri), yığının en üstü doğru olduğunda çalışan `"true"` eylem listesi ve `OP_ELSE` sonrasında üretilen isteğe bağlı `"false"` eylem listesi içerir.
3. **`contract`**: Adlandırılmış bileşik harcama politikaları sözlüğüdür; her girdi bir sözleşme adını `basic` veya `condition` anahtarlarından seçilen sıralı bir sembol referans dizisine bağlar.
4. **`active_contract`**: Çok politikalı şartnamelerde veya UI yönetiminde `contract` içerisindeki hangi girdinin hedef `CScript` bayt koduna derleneceğini seçen ayırt edici dizedir.

Referans verilen tüm eylemler derleme anında kapsayıcı şartname içinde ad aramasıyla statik olarak çözülür; MESCAL dinamik yönlendirmeyi (*dynamic dispatch*), çalışma zamanı bellek ayırmayı ve kullanıcı tanımlı döngüleri kasıtlı olarak dışlar.

### 2.3 Genişletilmiş BNF Dilbilgisi

$\mathbb{Z}_{64}$ işaretli 64-bit tam sayıları (`int64_t`), $\mathbb{U}_{32} = [0, 4294967295]$ (`0xFFFFFFFF`) geçerli işaretsiz 32-bit kilit sürelerini, $\mathcal{H}_{k}$ tam olarak $k$ ham baytı temsil eden çift uzunluklu onaltılık (*hex*) dizeyi ve $\mathcal{H}_{1..520}$ çözüldüğünde $1 \le |\text{bayt}| \le 520$ üreten onaltılık dizeleri göstersin. MESCAL tarafından kabul edilen somut sözdizimi aşağıdaki EBNF dilbilgisiyle verilmektedir:

```ebnf
MescalDoc     ::= "{" [ BasicSection "," ] [ CondSection "," ]
                      [ ContractSection "," ] [ ActiveSection ] "}"
BasicSection  ::= '"basic"' ":" "{" [ BasicBinding { "," BasicBinding } ] "}"
BasicBinding  ::= Ident ":" BasicObj
CondSection   ::= '"condition"' ":" "{" [ CondBinding { "," CondBinding } ] "}"
CondBinding   ::= Ident ":" CondObj
ContractSection ::= '"contract"' ":" "{" [ PolicyBind { "," PolicyBind } ] "}"
PolicyBind    ::= Ident ":" "[" ActionRef { "," ActionRef } "]"
ActiveSection ::= '"active_contract"' ":" Ident

ActionRef     ::= Ident | BasicObj | CondObj

CondObj       ::= "{" '"role"' ":" '"if-condition"' ","
                      '"expressions"' ":" "[" ExprItem { "," ExprItem } "]" ","
                      '"true"' ":" "[" [ ActionRef { "," ActionRef } ] "]"
                      [ "," '"false"' ":" "[" [ ActionRef { "," ActionRef } ] "]" ] "}"
                  (* Anlamsal kısıt: "true" veya "false" dallarından en az biri boş olmamalıdır *)

ExprItem      ::= Ident | BasicObj
                  (* Bağlamsal kısıt: pow-miner yasaktır; stack-input yalnızca burada izinlidir;
                     hash160 yalnızca "mode": "htlc-equal" biçiminde kullanılabilir *)

BasicObj      ::= Hash160Obj | CheckSigObj | EqualVerifySigObj | NumberObj
                | MultiSigObj | LockTimeObj | BinaryArithLogicObj | DropObj
                | CoinLockMinerObj | PowMinerObj | StackInputObj

Hash160Obj    ::= "{" '"role"' ":" '"hash160"' ","
                      ( '"data"' ":" String
                      | '"mode"' ":" ( '"htlc-equal"' | '"hash-equalverify"' ) ","
                        '"hash"' ":" Hex20 ) "}"
CheckSigObj   ::= "{" '"role"' ":" '"check-signature-verification"' ","
                      '"pubkey"' ":" ( Hex33 | Hex65 )
                      [ "," '"verify"' ":" Boolean ] "}"
EqualVerifySigObj ::= "{" '"role"' ":" '"equalverify-checksig"' ","
                          '"pubkeyhash"' ":" Hex20 "}"
NumberObj     ::= "{" '"role"' ":" '"number"' "," '"value"' ":" Int64 "}"
MultiSigObj   ::= "{" '"role"' ":" '"multi-signature"' ","
                      '"required"' ":" Integer ","
                      '"pubkeys"' ":" "[" ( Hex33 | Hex65 ) { "," ( Hex33 | Hex65 ) } "]" "}"
LockTimeObj   ::= "{" '"role"' ":" '"lock-time"' "," '"locktime"' ":" Uint32 "}"
BinaryArithLogicObj ::= "{" '"role"' ":" ( '"add"' | '"sub"' | '"bool-and"' | '"bool-or"'
                                         | '"num-equal"' | '"greater-than"' ) "}"
DropObj       ::= "{" '"role"' ":" '"drop"' "}"
CoinLockMinerObj ::= "{" '"role"' ":" '"coin-lock-miner"' ","
                         '"pubkey"' ":" Hex33 ","
                         '"locktime"' ":" Uint32 ","
                         '"pubkeyhash"' ":" Hex20 "}"
PowMinerObj   ::= "{" '"role"' ":" '"pow-miner"' ","
                      '"nonce"' ":" Hex1To520 ","
                      '"challenge"' ":" Hex32 ","
                      '"pubkey"' ":" Hex33 ","
                      '"locktime"' ":" Uint32 ","
                      '"pubkeyhash"' ":" Hex20 "}"
StackInputObj ::= "{" '"role"' ":" '"stack-input"' "}"
```

**Tablo 1.** *Durumlu Sanal Makineler, Ham Yığın Betikleri ve MESCAL Arasındaki Mimari Karşılaştırma.*

| Mimari Boyut | Hesap Tabanlı Durumlu VM'ler (örn. EVM) | Ham Bitcoin Tarzı Yığın Betiği | MESCAL (`v2.1.0.0` / KTIP-0008) |
| :--- | :--- | :--- | :--- |
| **Durum Paradigması** | Küresel kalıcı değiştirilebilir depolama (`SLOAD`/`SSTORE`) | Durumsuz UTXO harcama yüklemi | Durumsuz UTXO harcama yüklemi (durumlu kodlar devre dışı) |
| **Denetim Akışı** | Dinamik sıçramalar, döngüler, çapraz çağrılar | İleri `OP_IF`/`OP_ELSE`/`OP_ENDIF` | İleri `OP_IF`/`OP_ELSE`/`OP_ENDIF` üzerinde yapısal `if-condition` AST |
| **Sonlanma ve Karmaşıklık** | Genel durumda karar verilemez; gaz sayacı | Garantili sonlanma ($O(\lvert\text{betik}\rvert)$ işlem) | Garantili sonlanma + derleme anı DAG sınırı (`nSteps <= 2048`) |
| **Statik Denetlenebilirlik** | Düşük; dinamik çağrı hedefleri ve bellek örtüşmesi | Orta; ham işlem kodları niyeti gizler | Yüksek; adlandırılmış bildirimsel roller + Taproot yaprak izolasyonu |
| **Geri Derleme / İnceleme** | Sezgisel bayt kodu ayrıştırması | Doğrudan işlem kodu dökümü | Örüntü-öncelikli yapısal yeniden kurulum (`CMescal::Decompile`) |
| **Gizlilik ve Boyut Ölçeklemesi** | Açık yürütme izi ve sözleşme kodu | Tüm politika `scriptPubKey`/P2SH içinde açık | Kullanılmayan dallar BIP-341 Taproot MAST yapraklarında gizlenir |
| **Anahtar / Stake Güvenliği** | Keyfi çağrılar cüzdan durumunu riske atar | Manuel `IsMine` sezgilerine bağımlıdır | Özel betikler için açık `SEC-13` `ISMINE_WATCH_ONLY` karantinası |

---

## 3. Derleyici, Geri Derleyici ve İşlemsel Anlambilim

### 3.1 İşlem Kodu İlkel Eşlemesi ve Bağlamsal Tipleme

MESCAL derleyicisi her `basic` rolünü $\rho \in \mathcal{R}_{\text{basic}}$ deterministik biçimde kanonik yığın işlemlerine çevirirken alan denetimlerini (bayt genişlikleri, sıkıştırılmış/sıkıştırılmamış açık anahtar boyutları, 32-bit kilit süresi sınırları ve `inConditionExpr` bağlam bayrakları) zorunlu kılar. $\langle x \rangle$ `CScript` içindeki en küçük veri itme (*minimal pushdata*) kodlamasını, $\mathbb{B}_{k}$ $k$-baytlık diziler kümesini ve $\mathbb{Z}_n = [0, 2^{32}-1]$ aralığını temsil etsin. Her ilkelin ürettiği bayt kodu parçası ve bağlamsal kısıtları Tablo 2'de eksiksiz sıralanmıştır.

**Tablo 2.** *Eksiksiz MESCAL İlkel-İşlem Kodu Anlambilimi ve Bağlamsal Kısıtları (`src/script/mescal.cpp`).*

| # | Rol Tanımlayıcısı | Zorunlu / İsteğe Bağlı Alanlar | Üretilen `CScript` Bayt Kodu Dizisi | Bağlamsal ve Alan Kısıtları |
| :-: | :--- | :--- | :--- | :--- |
| **1** | `hash160` | `"data"` (varsayılan) VEYA `"mode"` + `"hash"` | Varsayılan: `<data> OP_HASH160`<br>`htlc-equal`: `OP_HASH160 <h20> OP_EQUAL`<br>`hash-equalverify`: `OP_HASH160 <h20> OP_EQUALVERIFY` | `rawData.size() <= 520` B; `h20` $\in \mathbb{B}_{20}$; **`expressions` içinde YALNIZCA `"mode": "htlc-equal"` izinlidir** |
| **2** | `check-signature-verification` | `"pubkey"`, isteğe bağlı `"verify"` (bool, varsayılan `true`) | `verify=true`: `<pk> OP_CHECKSIGVERIFY`<br>`verify=false`: `<pk> OP_CHECKSIG` | `legacy`: $\mathbb{B}_{33} \cup \mathbb{B}_{65}$; `"target": "tapscript"`: ek olarak $\mathbb{B}_{32}$ x-only Schnorr |
| **3** | `equalverify-checksig` | `"pubkeyhash"` | `OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG` | `h20` $\in \mathbb{B}_{20}$; kanonik P2PKH harcama soneki |
| **4** | `number` | `"value"` | `<int64_t>` (`CScriptNum`) | En küçük kodlamalı işaretli 64-bit tam sayı |
| **5** | `multi-signature` | `"m"` ($m$), `"n"` ($n$), `"Signatures"` ($[pk_1,\dots,pk_n]$) | `legacy`: `<m> <pk_1> ... <pk_n> <n> OP_CHECKMULTISIG`<br>`tapscript`: `<pk_1> OP_CHECKSIG [<pk_2> OP_CHECKSIGADD ...] <m> OP_NUMEQUAL` | $1 \le m \le n \le 20$; `legacy`: $\mathbb{B}_{33} \cup \mathbb{B}_{65}$; `tapscript` / `compilemescaltotaproot`: $\mathbb{B}_{32} \cup \mathbb{B}_{33} \cup \mathbb{B}_{65}$ |
| **6** | `lock-time` | `"locktime"` ($\tau$) | `<tau> OP_CHECKLOCKTIMEVERIFY OP_DROP` | $0 \le \tau \le 4294967295$ (`0xFFFFFFFF`); $\tau < 500{,}000{,}000$ ise blok yüksekliği, aksi hâlde UNIX zaman damgası |
| **7** | `add` | Yok | `OP_ADD` | Yığından iki betik sayısını ($a, b$) çeker; $a + b$ iter |
| **8** | `sub` | Yok | `OP_SUB` | Yığından iki betik sayısını ($a, b$) çeker; $a - b$ iter |
| **9** | `bool-and` | Yok | `OP_BOOLAND` | $a \ne 0 \land b \ne 0$ ise `1`, aksi hâlde `0` iter |
| **10** | `bool-or` | Yok | `OP_BOOLOR` | $a \ne 0 \lor b \ne 0$ ise `1`, aksi hâlde `0` iter |
| **11** | `num-equal` | Yok | `OP_NUMEQUAL` | $a = b$ ise `1`, aksi hâlde `0` iter |
| **12** | `greater-than` | Yok | `OP_GREATERTHAN` | $a > b$ ise `1`, aksi hâlde `0` iter |
| **13** | `drop` | Yok | `OP_DROP` | Yığının en üstündeki öğeyi atar |
| **14** | `coin-lock-miner` | `"pubkey"`, `"locktime"`, `"pubkeyhash"` | `<pk> OP_DROP <tau> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG` | `pk` $\in \mathbb{B}_{33}$ (yalnız sıkıştırılmış); $\tau \in \mathbb{U}_{32}$; `h20` $\in \mathbb{B}_{20}$; V4 kayıtta zincirde başına `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` eklenir |
| **15** | `pow-miner` | `"nonce"`, `"challenge"`, `"pubkey"`, `"locktime"`, `"pubkeyhash"` | `<nonce> <challenge> <pk> OP_DROP OP_DROP OP_DROP <tau> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG` | `nonce` çift hex $1..520$ B; `challenge` $\in \mathbb{B}_{32}$; `pk` $\in \mathbb{B}_{33}$; **`if-condition` `expressions` içinde YASAK**; V4'te `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` ön eki alır |
| **16** | `stack-input` | Yok | *(İşlem kodu üretmez)* | **YALNIZCA `inConditionExpr == true` iken izin verilir**; `OP_IF` öncesi tanık yığınından Boole tüketimini bildirir |
| **17** | `if-condition` (`condition`) | `"expressions"`, `"true"`, isteğe bağlı `"false"` | `<expr_1> [<expr_2> OP_BOOLAND ...] OP_IF <true> [OP_ELSE <false>] OP_ENDIF` | Boş olmayan `"expressions"`; en az bir boş olmayan dal (`"true"` veya `"false"`); derinlik $\le 32$ |

Bağlamsal tiplemenin (`inConditionExpr`) kritik rolü şunları sağlar:
- `stack-input` hiç bayt üretmez (AST içinde yer tutucu işaretçidir); çünkü koşullu ayırt edici bayrak `OP_IF` öncesinde hâlihazırda tanık yığınının tepesinde bulunur. `stack-input` kullanımının `expressions` dışında serbest bırakılması anlamsız ölü ifadelerle gerçek dalları ayırt edilemez kılacağından `CMescal::Compile` bunu kesinlikle reddeder.
- Tersine `expressions` içerisinde çıplak `<data> OP_HASH160` bir Boole doğruluk değeri değil 20 baytlık bir özet üretir; `hash-equalverify` ise `OP_IF` için yığında bayrak bırakmadan `OP_EQUALVERIFY` üzerinden yürütmeyi erken sonlandırır. Yalnızca `"mode": "htlc-equal"` (`OP_HASH160 <h20> OP_EQUAL`) zorunluluğu her alt-ifadenin temiz bir Boole sonucu bırakmasını güvence altına alır ve çoklu yüklem dizileri soldan sağa deterministik biçimde `OP_BOOLAND` ile birleştirilir:
$$\text{emit}(\langle e_1, e_2, \dots, e_k \rangle) = \text{emit}(e_1) \parallel \text{emit}(e_2) \parallel \texttt{OP\_BOOLAND} \parallel \dots \parallel \text{emit}(e_k) \parallel \texttt{OP\_BOOLAND}$$

### 3.2 DAG Genişleme Denetimi ve Sınırlı Derleme

Bildirimsel makro/AST derleyicilerinde bilinen sinsi bir tehlike **DAG-bombası** (*billion laughs*) problemidir: döngüsel referanslar yasaklansa ve yapısal özyineleme derinliği `MAX_MESCAL_CONDITION_DEPTH = 32` ile sınırlansa bile, `"condition"` içinde her $C_i$'nin hem `"true"` hem `"false"` dalında $C_{i+1}$'e iki kez referans verdiği $32$ adlandırılmış koşuldan oluşan bir zincir ($C_1, C_2, \dots, C_{32}$), ufak (< 4 KB) bir JSON girdisinde $2^{32} > 4{,}29 \times 10^9$ eylem değerlendirmelik üstel açılıma neden olabilir.

KristaTech hem döngüsel özyinelemeyi hem de üstel DAG genişlemesini, `CompileCondition` ve `CompileAction` boyunca aktarılan iki dikey değişmezle etkisiz hâle getirir: $d \le 32$ derinlik dizini ve tüm dallar, birleştirilmiş ifadeler ve iç içe alt sözleşmeler boyunca değiştirilebilir referansla geçirilen **paylaşılan monoton adım sayacı** `nSteps`:

```
Algoritma 1: Sınırlı Özyinelemeli Derleme (CMescal::Compile)
Girdi : UTF-8 JSON dizesi jsonStr
Çıktı : CScript outScript veya hata dizesi errorStr

1.  Eğer |jsonStr| > 1,000,000 ise iptal et("JSON input exceeds maximum allowed size")
2.  Ayrıştır doc <- UniValue::read(jsonStr); doc.isObject() koşulunu doğrula
3.  Küresel adım sayacı nSteps <- 0, outScript <- boş CScript olarak başlat
4.  doc["contract"][doc["active_contract"]] üzerinden etkin contractActions seç
    (active_contract ve başvurulan üst düzey sözlükleri doğrulayarak)
5.  CompileAction(actionRef, depth, nSteps, inConditionExpr, outScript) tanımla:
      a. nSteps <- nSteps + 1 artır
      b. Eğer nSteps > 2048 ise iptal et("Compiled action step limit exceeded")
      c. Eğer depth > 32 ise iptal et("Maximum condition nesting depth exceeded")
      d. actionRef'i doc["condition"] veya doc["basic"] (ya da satır içi nesne) içinde çöz
      e. Hedef if-condition ise:
            döndür CompileCondition(target, depth + 1, nSteps, outScript)
      f. Aksi hâlde Tablo 2 alan denetimleri altında temel işlem kodu dizisini üret:
            - |rawData| <= 520 ve 0 <= lockTime <= 0xFFFFFFFF denetle
            - stack-input <=> (inConditionExpr == true) zorunlu kıl
            - pow-miner => (inConditionExpr == false) zorunlu kıl
            - (inConditionExpr && role == "hash160") => (mode == "htlc-equal") zorunlu kıl
      g. Eğer |outScript| > 10,000 ise iptal et("Compiled script exceeds MAX_SCRIPT_SIZE")

6.  CompileCondition(condObj, depth, nSteps, outScript) tanımla:
      a. nSteps <- nSteps + 1 artır; nSteps > 2048 ise iptal et
      b. Eğer depth > 32 ise iptal et("Maximum condition depth exceeded")
      c. Boş olmayan condObj["expressions"] dizisini ve boş olmayan ("true" U "false") dalı zorunlu kıl
      d. i <- 0 .. |expressions| - 1 için:
            CompileAction(expressions[i], depth, nSteps, inConditionExpr=true, outScript)
            i > 0 ise outScript sonuna OP_BOOLAND ekle
      e. outScript sonuna OP_IF ekle
      f. condObj["true"] içindeki her act için:
            CompileAction(act, depth, nSteps, inConditionExpr=false, outScript)
      g. Eğer condObj boş olmayan "false" dizisi içeriyorsa:
            outScript sonuna OP_ELSE ekle
            condObj["false"] içindeki her act için:
               CompileAction(act, depth, nSteps, inConditionExpr=false, outScript)
      h. outScript sonuna OP_ENDIF ekle
      i. Eğer |outScript| > 10,000 ise iptal et

7.  contractActions içindeki her rootAction için:
      CompileAction(rootAction, depth=0, nSteps, inConditionExpr=false, outScript)
8.  döndür outScript
```

**Teorem 1 (Derlemenin Polinom Zaman ve Sınırlı Bellek Karmaşıklığı).** *$|J|$ bayt uzunluğundaki herhangi bir aday $J$ şartnamesi için `CMescal::Compile` deterministik olarak en fazla $2048$ toplam derleme düğümü ziyaretinde (`CompileAction` / `CompileCondition`), en fazla `MAX_MESCAL_CONDITION_DEPTH = 32` özyineleme yığın derinliğinde, $|J|$ açısından en kötü durumda polinom zamanda (kesin olarak $O(|J| + N_{\max} \cdot K)$; burada $N_{\max} = 2048$ ve $K \le 520$ bayt azami öğe kodlamasıdır) sonlanır ve en fazla `MAX_SCRIPT_SIZE = 10,000` bayt uzunluğunda bayt kodu üretir.*

*İspat Taslağı.* Algoritma 1'in 1–2. satırları gereği `UniValue::read` ile JSON ayrıştırma $|J| \le 10^6$-baytlık katı bir tampon üzerinde $O(|J|)$ doğrusal zamanda çalışır. `CompileAction` ve `CompileCondition` işlevlerinin her özyinelemeli çağrısı, `expressions`, `"true"` veya `"false"` içine inmeden önce paylaşılan değiştirilebilir `nSteps` tam sayısını kesin biçimde artırır. Negatif azaltma hiç yapılmadığından ve `nSteps > 2048` olduğunda yürütme derhâl hata ile durduğundan, `"condition"` içindeki paylaşılan koşul takma adlarının dallanma derecesi ne olursa olsun ($2^{32}$ DAG genişlemesini tamamen eleyerek) toplam çağrı ağacı boyutu katı biçimde $2048$ düğümle sınırlıdır. Ayrıca her koşul dalı özyinelemesi `depth` değerini $+1$ artırır ve çağrı yığını yüksekliğini $33$ çerçevede sınırlar (`depth > 32` durdurur). Son olarak `outScript.size() <= MAX_SCRIPT_SIZE` (`10,000` bayt) ve `rawData.size() <= MAX_SCRIPT_ELEMENT_SIZE` (`520` bayt) sert sabit çıktı ve bellek üst sınırları dayatır. $\blacksquare$

### 3.3 Yapısal Geri Derleme ve Örüntü-Öncelikli Evirme

Kilitli fonları denetlemek veya imzalamadan önce üçüncü taraf kovenant bayt kodunu doğrulamak amacıyla KristaTech, ham `CScript` kodundan açgözlü en uzun şablon eşleştirmesi ve özyinelemeli `OP_IF`/`OP_ELSE`/`OP_ENDIF` ayrıştırması yoluyla okunabilir JSON sözleşme sözlükleri kurtaran `CMescal::Decompile(script, errorStr, depth)` (`src/script/mescal.cpp`) işlevini sunar:

```
Algoritma 2: Örüntü-Öncelikli Geri Derleme (CMescal::Decompile)
Girdi : CScript bayt kodu script, özyineleme derinliği depth (varsayılan 0)
Çıktı : UniValue JSON sözleşme temsili veya errorStr

1.  Eğer depth > 32 ise iptal et("Maximum decompile condition depth exceeded")
2.  Eğer |script| > 10,000 ise iptal et("Script exceeds MAX_SCRIPT_SIZE")
3.  Betiği pc <- script.begin() ile ardışık belirteçlere ayır:
4.  Geçerli pc konumunda bileşik örüntüleri KATI öncelik sırasıyla sına:
      a. [Öncelik 1 — Coin-Lock Miner (9 belirteç)]:
         <pk(33B)> OP_DROP <tau> OP_CHECKLOCKTIMEVERIFY OP_DROP
         OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG
         => temel rol "coin-lock-miner" üret
      b. [Öncelik 2 — PoW Miner (12 belirteç)]:
         <nonce(1..520B)> <challenge(32B)> <pk(33B)> OP_DROP OP_DROP OP_DROP
         <tau> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG
         => temel rol "pow-miner" üret
      c. [Öncelik 3 — Multi-Signature (Legacy & Tapscript)]:
         - Legacy: <m in 1..20> <pk_1> ... <pk_n> <n in m..20> OP_CHECKMULTISIG
         - Tapscript: <pk_1> OP_CHECKSIG (<pk_2..n> OP_CHECKSIGADD)* <m in 1..n> OP_NUMEQUAL
         => temel rol "multi-signature" üret (Tapscript biçiminde köke "target": "tapscript" ekle)
      d. [Öncelik 4 — Temel Bileşik ve Atomik Diziler]:
         - OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG  -> "equalverify-checksig"
         - OP_HASH160 <h20> OP_EQUALVERIFY                     -> "hash160" (mode: "hash-equalverify")
         - OP_HASH160 <h20> OP_EQUAL                           -> "hash160" (mode: "htlc-equal")
         - <data> OP_HASH160                                   -> "hash160" (varsayılan data kipi)
         - <tau> OP_CHECKLOCKTIMEVERIFY OP_DROP                -> "lock-time"
         - <pk(32B|33B|65B)> (OP_CHECKSIGVERIFY | OP_CHECKSIG) -> "check-signature-verification" (32B ise "target": "tapscript" işaretler)
         - Tekli kodlar: OP_ADD, OP_SUB, OP_BOOLAND, OP_BOOLOR, OP_NUMEQUAL,
                         OP_GREATERTHAN, OP_DROP, küçük/minimal tam sayı -> ilgili basic rolü
      e. [Öncelik 5 — Koşullu Denetim Akışı Yeniden Kurulumu]:
         - OP_NOTIF üzerinde: iptal et("Unsupported OP_NOTIF")
         - OP_IF üzerinde: iç içe geçmeyi (ifDepth) izleyerek eşleşen tekil
           OP_ELSE (ifDepth == 1 iken çift OP_ELSE'i reddederek) ve kapanış OP_ENDIF
           konumlarını bul (kapanmamış OP_IF'i reddederek); önceki Boole ifade işlemlerini
           "expressions" içine ayır (geriye ifade yüklemi kalmadığında veya tanık Boole tüketildiğinde
           örtük "stack-input" ekleyerek) ve trueSlice ile varsa falseSlice üzerinde
           Decompile(..., depth + 1) çağır
      f. Eşleşmeyen veya bozuk işlem kodu/itme dizisinde -> iptal et("Unsupported opcode")
5.  Normalleştirilmiş "basic", "condition" ve "contract" JSON sözlüklerini sentezle.
```

**Teorem 2 (Kısmi Gidiş-Dönüş Tersinirliği ve Kanonik Ayrıklık).** *$\mathcal{L}_{\text{canon}}$, ölü `drop`-maskeli takma adlardan ve boş dal yer tutucularından arınmış iyi tiplenmiş MESCAL şartnamelerini (`depth <= 32`) göstersin; $\Pi_{\text{comp}}$ ve $\Pi_{\text{decomp}}$ ise sözlük anahtarı yeniden adlandırmasına ($\alpha$-eşdeğerliği) kadar sırasıyla derleme ve geri derlemeyi ifade etsin. Bu durumda:*
1. *Her yüksek seviyeli madenci şablonu (`coin-lock-miner`, `pow-miner`), çoklu imza bloğu ve P2PKH soneki, ikişerli önek/belirteç açısından ayrık bir işlem kodu dilbilgisi sınıfında yer alır; bu da `Decompile` içinde geri izleme patlaması olmadan belirsizlikten arınmış deterministik sınıflandırmayı güvence altına alır.*
2. *Keyfi satır içi Boole ifade permütasyonları dışındaki her AST düğümü için $\Pi_{\text{decomp}}(\Pi_{\text{comp}}(C)) \equiv_{\text{sem}} C$ birebir aynı yürütme anlambilimini korur ve yapısal koşullu blokları (`true`, `false`, `expressions`) geri kurar; öte yandan MESCAL dışı işlem kodları (`OP_NOTIF` gibi), çift `OP_ELSE` blokları ve kapanmamış `OP_IF` yapıları koşulsuz reddedilir.*

*İspat Taslağı.* Öncelik 1, 2 ve 4 karşılaştırıldığında: `coin-lock-miner` `[<33B>, OP_DROP, <num>, OP_CLTV, OP_DROP, OP_DUP, ...]` biçimindeki 9 öğeli bir önbakış tüketirken `pow-miner` `[<1..520B>, <32B>, <33B>, OP_DROP, OP_DROP, OP_DROP, ...]` ile başlar (`1`'e karşı art arda `3` adet `OP_DROP`), standart `equalverify-checksig` ise doğrudan `OP_DUP` ile açılır. Dolayısıyla aynı imleç konumunda (`pc`) hiçbir işlem kodu akışı birden fazla şablonla çakışmaz (sıfır belirsizlik). Öncelik 3 (`multi-signature`), $1 \le m \le n \le 20$ olmak üzere `<m> <pk_1>...<pk_n> <n> OP_CHECKMULTISIG` gerektirir ve tekli tam sayı sabitleriyle karışmaz. Koşul sınırları dengeli `OP_IF`/`OP_ENDIF` parantezlerini (`ifDepth`) eşleştirir, `ifDepth == 1` düzeyinde tekil `OP_ELSE` dayatır ve `OP_NOTIF` kodunu reddeder; böylece geçerli özyinelemeli ağaçlar `32` derinliğe kadar temiz bölünerek sentetik `"basic"`/`"condition"` etiketlerinin $\alpha$-yeniden adlandırılması altında tam anlamsal eşdeğerliği ($\equiv_{\text{sem}}$) korur. $\blacksquare$

---

## 4. Konsensüs Yürütmesi, Durumlu İşlem Kodlarının Kaldırılması ve Taproot Entegrasyonu

### 4.1 Zorunlu Konsensüs Bayrakları ve Durumlu İşlem Kodu İzolasyonu

Blok doğrulama ve mempool kabulü sırasında KristaTech (`src/script/interpreter.cpp`, `src/policy/policy.h`) katı zorunlu betik doğrulama bayrakları dayatır:

$$\texttt{MANDATORY\_SCRIPT\_VERIFY\_FLAGS} = \texttt{P2SH} \;\|\; \texttt{DERSIG} \;\|\; \texttt{WITNESS} \;\|\; \texttt{TAPROOT} \;\|\; \texttt{TAPROOT\_BIP341}$$

Daha eski deneysel çatallamalar (SWMP/DECENOMY soyu), zincir içi sözleşme belleği ve kalıcı depolama mutasyonu için durumlu sanal makine işlem kodları tanımlamıştı: `OP_MLOAD`, `OP_MSTORE`, `OP_SLOAD`, `OP_SSTORE`, `OP_PUBLISH`, `OP_RUN` ve `OP_UPDATE_STATUS`. KristaTech `v2.1.0.0`, bu yedi durumlu işlem kodunun tamamını Bitcoin'de tarihsel olarak devre dışı bırakılan aritmetik komutlarla (`OP_MUL`, `OP_DIV`, `OP_MOD`, `OP_LSHIFT`, `OP_RSHIFT`) birlikte `EvalScript` içinde açıkça izole eder ve kod çözme aşamasında—konsensüsün devre dışı kod temizliği gerektirdiği çalıştırılmayan `OP_IF` dalları da dâhil olmak üzere—derhâl `SCRIPT_ERR_DISABLED_OPCODE` döndürür.

**Teorem 3 (`EvalScript` İçinde Garantili Sonlanma ve Sınırlı Yürütme Karmaşıklığı).** *`MANDATORY_SCRIPT_VERIFY_FLAGS` altında geçerli kabul edilen her `CScript` (ister MESCAL tarafından derlensin ister doğrudan yazılsın), bayt kodu uzunluğunda doğrusal sonlu deterministik adımlarda sonlanır (`MAX_OPS_PER_SCRIPT` kapsamında betik başına $\le 201$ itme-dışı işlem kodu ile $O(\lvert\text{betik}\rvert)$) ve UTXO'nun harcanması dışında hiçbir kalıcı durumu değiştirmez.*

*İspat Taslağı.* Bitcoin türevi `EvalScript`, komut işaretçisi `pc`'yi `begin()` konumundan `end()` konumuna dek yalnızca ileri taradığından (koşullu `OP_IF`/`OP_ELSE`/`OP_ENDIF` etkin olmayan alt blokları da yalnızca ileri atlar), her bayt konumu en fazla bir kez işlenir: $|\text{adımlar}| \le \lvert\text{betik}\rvert \le \texttt{MAX\_SCRIPT\_SIZE} = 10{,}000$. İtme-dışı işlem kodları `MAX_OPS_PER_SCRIPT = 201` ile, öğe bayt genişlikleri `MAX_SCRIPT_ELEMENT_SIZE = 520` ile ve eski P2SH sigop sayısı `MAX_P2SH_SIGOPS = 15` ile sınırlıdır. Yedi durum değiştirici kodun tamamı (`OP_MLOAD`, `OP_MSTORE`, `OP_SLOAD`, `OP_SSTORE`, `OP_PUBLISH`, `OP_RUN`, `OP_UPDATE_STATUS`) ile doğrusal olmayan genişleme kaydırmaları (`OP_LSHIFT`, `OP_RSHIFT`, `OP_MUL`, `OP_DIV`, `OP_MOD`) koşulsuz biçimde `SCRIPT_ERR_DISABLED_OPCODE` ile durduğundan, `EvalScript` içinde hiçbir döngü, özyineleme, yığın taşması veya küresel durum büyütme yolu kalmaz. $\blacksquare$

### 4.2 BIP-341 MAST Taahhütleri, BIP-350 Bech32m ve `compilemescaltotaproot`

Karmaşık çok dallı sözleşmeleri doğrudan zincir üzerinde açık etmek hem gizliliği hem de blok alanı verimliliğini düşürür: işbirlikçi yürütme sırasında dahi kullanılmayan yedek dallar (ör. zaman kilitli miras yolları veya hakem müdahaleleri) gereksiz yere ağa yayınlanır. KristaTech bunu aşmak amacıyla `compilemescaltotaproot` ilkeli (`src/rpc/rawtransaction.cpp`, `doc/ktips/KTIP-0008_MESCAL.md`) üzerinden **Yerel SegWit Taproot** — BIP-141/144 tanık ayrımı (`wtxid`), BIP-341 anahtar bükme (*tweaking*) ve BIP-350 Bech32m `OP_1 <Q_x>` çıktı kodlaması (boş `scriptSig` ile tanık kanıtları yerel `scriptWitness` içinde taşınır) — uygular.

Derlenmiş bir MESCAL yaprak betiği (veya politika ağacı) $S$ ile dahili x-only açık anahtar $P \in \mathbb{B}_{32}$ (varsayılan olarak harcanamaz bir NUMS noktası veya işbirlikçi MuSig/Schnorr toplu anahtarı) verildiğinde, alan ayrımlı etiketlenmiş özetler `TaggedHash(tag, m) = SHA256(SHA256(tag) || SHA256(tag) || m)` Taproot taahhüdünü Algoritma 3'te biçimselleştirildiği şekilde inşa eder:

```
Algoritma 3: MESCAL'den Taproot MAST Derlemesi (compilemescaltotaproot)
Girdi : MESCAL şartnamesi JSON dizesi jsonStr (veya L_1..L_k politika yaprakları dizisi),
        32 baytlık x-only dahili açık anahtar onaltılığı internalPubKey
Çıktı : { taprootAddress (Bech32m), witnessProgram (OP_1 <32B>), outputPubKey Q_x,
          merkleRoot, controlBlockPrefix, compiledLeafScripts[] }

1.  Her politika yaprağı j in {1..k} için:
      S_j <- CMescal::Compile(jsonStr_j, err, TAPSCRIPT)   // BIP-342 OP_CHECKSIGADD + Algoritma 1 sınırları
      h_j <- TaggedHash("TapLeaf", 0xc0 || CompactSize(|S_j|) || S_j)
2.  {h_1..h_k} yaprakları üzerinde özyinelemeli ikili Merkle ağacı kur:
      Her kardeş düğüm çifti (a, b) için:
        (x, y) <- LexicographicalSort(a, b)      // ComputeTapBranchHash(a,b) == (b,a) eşitliğini sağlar
        h_{ab} <- TaggedHash("TapBranch", x || y)
      32 baytlık merkleRoot M'yi elde et
3.  TapTweak skalerini hesapla:
      t <- TaggedHash("TapTweak", P_x || M) mod n_secp256k1
      t >= n_secp256k1 veya P eğri üzerinde değilse iptal et
4.  Bükülmüş çıktı anahtarını hesapla Q = lift_x(P_x) + t * G (BIP-341 uyarınca çift-y pariteli):
      Q_x <- x_only(Q), parityBit <- y(Q) mod 2
5.  Taproot P2TR scriptPubKey oluştur: OP_1 <Q_x>   // Yerel BIP-141/341 SegWit v1 32 baytlık program (scriptWitness ile harcanır)
6.  Q_x değerini BIP-350 Bech32m (sabit 0x2bc830a3) ile kodla:
      Mainnet HRP "kt"   -> kt1p...
      Testnet HRP "tk"   -> tk1p...
      Regtest HRP "ktrt" -> ktrt1p...
7.  Bech32m adresini, kontrol bloğu ön ekini (0xc0 | parityBit) || P_x || MerklePath
    ve derlenmiş Tapscript yapraklarını S_1..S_k döndür.
```

### 4.3 `SIGVERSION_TAPSCRIPT` Doğrulaması, Çift İmza Desteği ve Doğrulama Ağırlığı Bütçesi

Bir `TX_WITNESS_V1_TAPROOT` çıktısı **anahtar yolu** (*key path*) üzerinden harcandığında `scriptWitness`, doğrudan çıktı anahtarı $Q_x$'e karşı doğrulanan tek bir `64` baytlık (veya açık sighash son ekiyle `65` baytlık) BIP-340 Schnorr imzası sağlar (zincire sıfır betik baytı açığa çıkar). **Betik yolu** (*script path*) üzerinden harcandığında ise `VerifyWitnessProgram`, BIP-341 kontrol bloğu üyelik kanıtını $Q_x$'e karşı doğruladıktan sonra `ExecuteWitnessScript` ile `SIGVERSION_TAPSCRIPT` (BIP-342) kipine geçer ve `scriptSig` kesin boş olmak zorundadır (`SCRIPT_ERR_WITNESS_MALLEATED`).

KristaTech'in `SIGVERSION_TAPSCRIPT` uygulaması (`src/script/interpreter.cpp`, `src/script/sigcache.cpp`), Tablo 3'teki protokol parametreleriyle birlikte dört konsensüs mekanizmasını zorunlu kılar:

1. **Katı Bağlam Ayrımlı Çift İmza Kriptografik Desteği:** Yerel Tapscript işlemleri ortak doğrulama önbelleğinde eski ECDSA girdileriyle özet çakışmalarını önlemek için açık `'S'` alan baytıyla `SignatureCache` üzerinden doğrulanan `32` baytlık x-only BIP-340 Schnorr anahtarları kullanırken, `SIGVERSION_TAPSCRIPT` içindeki `EvalScript`, MESCAL yapraklarında `33`/`65` baytlık ECDSA açık anahtarları bulunduğunda bunları katı BIP-341 Tapscript sighash (`SignatureHashTaproot` — tüm girdi tutarlarını, `scriptPubKey`'leri, `tapleaf` özetini, `key_version = 0x00` ve `codesep_pos` alanlarını taahhüt eder) ile doğrular; böylece mevcut secp256k1 ECDSA MESCAL sözleşmeleri anahtar rotasyonu gerektirmeden Taproot yapraklarına doğrudan sarılabilir.
2. **`OP_CHECKMULTISIG` Yerine `OP_CHECKSIGADD` (`0xba`) Kullanımı:** BIP-342 uyarınca eski `OP_CHECKMULTISIG` ve `OP_CHECKMULTISIGVERIFY` **`SIGVERSION_TAPSCRIPT` içinde devre dışıdır**; bunun yerine Tapscript, `(sig, n, pubkey)` öğelerini çekip geçerli boş olmayan imzada `n + 1`, boş imzada `n` iten (ve herhangi bir boş olmayan geçersiz imzada `NULLFAIL` uygulayan) `OP_CHECKSIGADD` (`0xba`) kodunu sunar.
3. **Tanık-Orantılı Doğrulama Ağırlığı Bütçesi:** `SIGVERSION_TAPSCRIPT` içinde eski `MAX_OPS_PER_SCRIPT` ve küresel sigop sınırlarının yerini, KristaTech'in `VerifyWitnessProgram` uygulamasında `nValidationWeightBudget = 50 + (int64_t)::GetSerializeSize(witness.stack, SER_NETWORK, PROTOCOL_VERSION)` olarak başlatılan ve `OP_CHECKSIG`, `OP_CHECKSIGVERIFY` ile `OP_CHECKSIGADD` üzerinde değerlendirilen her boş olmayan imza için `50` ağırlık birimi düşen BIP-342 doğrulama ağırlığı bütçesi alır. Bütçenin aşılması (`nValidationWeightBudget < 0`) betik doğrulamayı derhâl başarısız kılar (`SCRIPT_ERR_TAPSCRIPT_VALIDATION_WEIGHT`).
4. **Zorunlu `NULLFAIL` Bozulmazlığı:** Doğrulamadan geçemeyen herhangi bir boş olmayan imza, `false` döndürmek yerine betik yürütmesini tamamen durdurarak başarısız çoklu dal denemelerinde üçüncü taraf imza bit-çevirme bozulmalarını (*malleability*) engeller.

**Tablo 3.** *KristaTech `v2.1.0.0` (`PROTOCOL_VERSION = 71002`) Taproot, Tapscript ve Konsensüs Doğrulama Parametreleri.*

| Konsensüs Parametresi / Mekanizma | Kesin Sabit / Davranış | Kaynak Konumu / Standart | Güvenlik Rolü |
| :--- | :--- | :--- | :--- |
| **Zorunlu Betik Bayrakları** | `P2SH \| DERSIG \| WITNESS \| TAPROOT \| TAPROOT_BIP341` | `src/script/standard.h`, `src/script/interpreter.cpp` | Her yerde Yerel SegWit (BIP-141/341) Taproot, `SIGVERSION_TAPSCRIPT` ve katı DER dayatır |
| **Devre Dışı VM İşlem Kodları** | `OP_MLOAD`, `OP_MSTORE`, `OP_SLOAD`, `OP_SSTORE`, `OP_PUBLISH`, `OP_RUN`, `OP_UPDATE_STATUS`, `OP_MUL`, `OP_DIV`, `OP_MOD`, `OP_LSHIFT`, `OP_RSHIFT` | `src/script/interpreter.cpp` | `SCRIPT_ERR_DISABLED_OPCODE`; durumsuz UTXO determinizmini güvenceler |
| **Bech32 / Bech32m Kodlaması** | `BECH32` (`1`) / `BECH32M` (`0x2bc830a3`); HRP'ler `kt` / `tk` / `ktrt` | `src/bech32.cpp`, BIP-173, BIP-350 | SegWit v0 (`kt1q...`) ve P2TR v1 (`kt1p...`) adreslerinde en fazla 4 karakter değişim hatasını yakalar |
| **Tapscript Yaprak Sürümü** | `0xc0` (`TAPROOT_LEAF_TAPSCRIPT`) | `src/script/interpreter.cpp`, BIP-341 | TapLeaf özeti alan ayrımı (`TaggedHash("TapLeaf", ...)`) |
| **SigCache Schnorr İzolasyonu** | Önbellek demetinde açık `'S'` alan etiketi | `src/script/sigcache.cpp` | ECDSA ve BIP-340 Schnorr önbellek girdilerinin çakışmasını önler |
| **Tapscript Doğrulama Bütçesi** | `nValidationWeightBudget = 50 + ::GetSerializeSize(witness.stack, SER_NETWORK, PROTOCOL_VERSION)`, boş olmayan imza başı `50` | `src/script/interpreter.cpp`, BIP-342 | İmza doğrulama CPU maliyetini serileştirilmiş tanık baytında kesin doğrusal sınırlar |
| **Tapscript Çoklu İmza İlkeli** | `OP_CHECKSIGADD = 0xba` (`OP_CHECKMULTISIG` yerine) | `src/script/script.h`, BIP-342 | Sahte yığın öğesi olmaksızın toplu doğrulanabilir eşik imzalamayı sağlar |
| **İşlem / Betik Sınırları** | `MAX_SCRIPT_SIZE = 10,000`, `MAX_OPS_PER_SCRIPT = 201`, `MAX_SCRIPT_ELEMENT_SIZE = 520`, `MAX_P2SH_SIGOPS = 15`, `MAX_STANDARD_TX_WEIGHT = 600,000` | `src/script/script.h`, `src/policy/policy.h` | Ayrıştırıcı, yığın, tanık-ağırlığı ve eski sigop kaynak tükenmesini önler |

**Teorem 4 (Sözlükbilimsel MAST Taahhütlerinin Öngörüntü Direnci ve Tanık Bağlama Sağlamlığı).** *SHA-256'nın çakışma dirençli olduğu ve $n$ asal mertebeli `secp256k1` grubunda ayrık logaritmanın zor olduğu varsayılsın. Algoritma 3 aracılığıyla dahili $P$ anahtarı ve MAST kökü $M$'den türetilen bir Bech32m `OP_1 <Q_x>` çıktısı için: (i) saldırgan, SHA-256 çakışma direncini veya ayrık logaritma varsayımını kırmadan aynı $(P, M)$ taahhüdüne karşı doğrulanan iki farklı geçerli MESCAL yaprak betiği $S \ne S'$ ya da farklı kontrol blokları üretemez; ve (ii) kardeş dal özetlerinin `ComputeTapBranchHash(a, b) = TaggedHash("TapBranch", min(a, b) || max(a, b))` ile sıralanması dağıtık doğrulayıcılar arasında sol/sağ kardeş yer değişimi belirsizliğini ortadan kaldırır.*

*İspat Taslağı.* (i) Saldırganın aynı bükülmüş çıktı anahtarını $Q_x = x(P + tG) = x(P' + t'G)$ veren bir kontrol bloğu $(c', P', \pi')$ eşliğinde $S' \ne S$ ürettiğini varsayalım. BIP-341 altında $P' \neq P$ durumu $P' - P = (t - t')G$ ($t = H_{\text{TapTweak}}(P \parallel M)$, $t' = H_{\text{TapTweak}}(P' \parallel M')$ — ayrık logaritma veya özet seçili tuzak kapı kırımı) gerektirir; ya da $P' = P$ ise $t' \equiv t \pmod n$ olur ve bu da `TapTweak`, `TapBranch` veya uzunluk ön ekli `TapLeaf` (`0xc0 || CompactSize(|S|) || S`) katmanında çakışma zorlar. CompactSize çerçevelemesi $S$ ile $S'$ arasındaki uzunluk uzatma belirsizliğini önler. (ii) Sözlükbilimsel sıralama $\texttt{ComputeTapBranchHash}(a, b) = \texttt{ComputeTapBranchHash}(b, a)$ eşitliğini garanti ettiğinden, kontrol blokları yalnızca kök yolu üzerindeki sırasız kardeş özetlerini kodlayarak kanıt boyutunu $32 \cdot \lceil \log_2 k \rceil$ bayta indirir ve düğümler arası serileştirme ayrışmalarını önler. $\blacksquare$

**Teorem 5 (Doğrulama Ağırlığı Doğrusal Üst Sınırı ve `NULLFAIL` Bozulmazlığı).** *`SIGVERSION_TAPSCRIPT` altında herhangi bir Tapscript yaprağının yürütülmesi sırasında `OP_CHECKSIG`, `OP_CHECKSIGVERIFY` ve `OP_CHECKSIGADD` boyunca yürütülen boş olmayan kriptografik imza kontrollerinin toplam sayısı hiçbir zaman $\lfloor (50 + \lvert\text{witness}\rvert_{\text{ser}}) / 50 \rfloor$ değerini aşamaz; ayrıca geçerli bir betiği sağlayan hiçbir tanıktaki boş olmayan imza, alternatif bir geçerli tanık üretmek üzere geçersiz bir boş olmayan bayt dizisiyle değiştirilemez.*

*İspat Taslağı.* `VerifyWitnessProgram` içindeki inşa gereği `nValidationWeightBudget` $50 + \lvert\text{witness}\rvert_{\text{ser}}$ (`GetSerializeSize(witness.stack, SER_NETWORK, PROTOCOL_VERSION)`) değerinden başlar ve `OP_CHECKSIG`, `OP_CHECKSIGVERIFY` veya `OP_CHECKSIGADD` içinde boş olmayan bir imza argümanı imza doğrulamasına her ulaştığında tam olarak $50$ azalır; `nValidationWeightBudget < 0` olursa `EvalScript` derhâl başarısız sayılır (`SCRIPT_ERR_TAPSCRIPT_VALIDATION_WEIGHT`). Dolayısıyla $50 \cdot N_{\text{sig}} \le 50 + \lvert\text{witness}\rvert_{\text{ser}}$ olur ve maliyetli eliptik eğri doğrulamalarını sağlanan tanık yükü baytlarıyla kesin doğrusal olarak sınırlar. Dahası `SIGVERSION_TAPSCRIPT` içinde `NULLFAIL` koşulsuz etkin olduğundan, doğrulamayı geçemeyen boş olmayan bir imza yığına `OP_FALSE` itmek yerine betik yürütmesinin tamamını iptal eder ve imza geçerlilik bayraklarını sınayan koşullu dallarda üçüncü taraf tanık mutasyonunu imkânsız kılar. $\blacksquare$

---

## 5. Kriptografik Saklama Ayrımı, Madenci Kayıt Bağlantıları ve Cüzdan İzolasyonu (`SEC-13`)

### 5.1 Yalnızca İzleme Saklama İzolasyonu (`SEC-13`) ve Yerel PoS Stake Etme Ayrımı

Standart tek anahtarlı Pay-to-Public-Key-Hash (`TX_PUBKEYHASH`) veya deterministik CheckLockTimeVerify (`TX_CLTV_TIMELOCK`) çıktılarından farklı olarak, keyfi `TX_MESCAL_CONTRACT` betikleri ve SegWit v1 `TX_WITNESS_V1_TAPROOT` çıktıları cüzdanın bilmediği üçüncü taraf zaman kilitleri, gizli öngörüntü değerleri, çok taraflı ortak imzacılar veya karmaşık koşullu yüklemler içerebilir. Bu tür çıktıları varsayılan cüzdan anahtar yönetimi yordamları tarafından koşulsuz harcanabilir saymak asimetrik bir zafiyet doğurur: bir saldırgan, cüzdan bakiyesinde görünüp blok üretimi sırasında coinstake imzalamada başarısız olan ya da otomatik para seçimini geçersiz blok inşasına sürükleyen kovenant UTXO'larıyla bir PoS doğrulayıcısına toz saldırısı (*dusting*) düzenleyebilir.

KristaTech bunu `src/script/standard.cpp` ve `src/wallet/ismine.cpp` içindeki **`SEC-13`** kuralıyla önler:
- `ExtractDestinations`, otomatik cüzdan sahipliği sezgilerini değerlendirirken standart dışı `TX_MESCAL_CONTRACT` betikleri ve opak `TX_WITNESS_V1_TAPROOT` programları için anahtar çıkarımını açıkça reddeder.
- `IsMine`, hem `TX_WITNESS_V1_TAPROOT` hem de genel `TX_MESCAL_CONTRACT` çıktılarını kesin olarak **`ISMINE_WATCH_ONLY`** sınıfına ayırır.
- Otomatik Proof-of-Stake coinstake seçimi (`Staker` / `CreateCoinStake`) yalnızca standart harcanabilir `ISMINE_SPENDABLE` anahtar sahipliğindeki UTXO'ları ve kanonik zaman kilidi sınırlarını ($0 < \texttt{lockTime} < 500{,}000{,}000$ blok yüksekliği kilidi) sağlayan kanonik **`TX_CLTV_TIMELOCK`** çıktılarını canlı Proof-of-Lock (PoL) öz-yenileme (*self-renewal*) üzerinden kabul eder; yalnızca izlenen MESCAL kovenantlarını ise gözetimsiz otomatik blok üretiminden açıkça dışlar.

### 5.2 Protokole Bağlı Çift Hatlı Madenci Kayıt İlkelleri

MESCAL, KristaTech'in Çift Hatlı Madenci Kaydı taahhütlerini (KTIP-0009, ADAM Konsensüsü) hem `CMescal::Compile` hem de `CMescal::Decompile` tarafından doğrudan doğrulanan iki birinci sınıf rol üzerinden yerel olarak modeller:

1. **`coin-lock-miner` (Hat 1B — Ekonomik Zaman Kilitli Madenci Taahhüdü):** `33` baytlık sıkıştırılmış bir kimlik anahtarını (`pk`), dönem bitiş zaman kilidini ($\tau \in \mathbb{U}_{32}$) ve `20` baytlık ödeme hedefini (`pubkeyhash`) tam olarak şu 9 belirteçlik şablona bağlar:
   $$\langle pk_{33} \rangle \;\texttt{OP\_DROP}\; \langle \tau \rangle \;\texttt{OP\_CHECKLOCKTIMEVERIFY}\; \texttt{OP\_DROP}\; \texttt{OP\_DUP}\; \texttt{OP\_HASH160}\; \langle h_{20} \rangle \;\texttt{OP\_EQUALVERIFY}\; \texttt{OP\_CHECKSIG}$$
2. **`pow-miner` (Hat 2 — İş Kanıtlı Madenci Kaydı):** Çift uzunluklu onaltılık bir `nonce` (`1..520` B), `32` baytlık dönem `challenge` özetini, `33` baytlık sıkıştırılmış madenci anahtarını (`pk`), zaman kilidini ($\tau$) ve ödeme özetini (`h20`) 12 belirteçlik şablona bağlar:
   $$\langle \text{nonce}_{1..520} \rangle \;\langle \text{challenge}_{32} \rangle \;\langle pk_{33} \rangle \;\texttt{OP\_DROP}\; \texttt{OP\_DROP}\; \texttt{OP\_DROP}\; \langle \tau \rangle \;\texttt{OP\_CHECKLOCKTIMEVERIFY}\; \texttt{OP\_DROP}\; \texttt{OP\_DUP}\; \texttt{OP\_HASH160}\; \langle h_{20} \rangle \;\texttt{OP\_EQUALVERIFY}\; \texttt{OP\_CHECKSIG}$$

**V4 konsensüs kayıt işlemlerinde** (`v2.0.0.1` / `71001`'de eklenip `v2.1.0.0` / `71002`'de sürdürülen), konsensüs katmanları ayrıca doğrulayıcının 48 baytlık BLS açık anahtarını ve 96 baytlık Sahiplik Kanıtını (PoP) doğrudan kayıt çıktısı betiğinin başına ekler:
$$\langle \text{blsPubKey}_{48} \rangle \;\langle \text{blsPoP}_{96} \rangle \;\texttt{OP\_2DROP} \;\parallel\; \text{Script}_{\text{MESCAL\_Miner}}$$
`OP_2DROP` iç MESCAL betiği çalışmadan önce bu iki BLS öğesini temiz biçimde yığından attığından, taahhüt doğrulayıcının BLS komite anahtarını sahte-anahtar (*rogue-key*) saldırılarına karşı zincir üzerinde kriptografik olarak sabitlerken $\tau$ zaman kilidi olgunlaştığında P2PKH anahtar sahibinin UTXO itfasını eksiksiz korur. Ayrıca `CMescal::Compile` içindeki bilinçli güvenlik kısıtına dikkat edilmelidir: `pow-miner` **`if-condition` `expressions` içinde yasaklanmıştır**; böylece bir saldırganın çalıştırılmayan koşullu dalların arkasına sahte PoW kayıt yükleri gizlemesi önlenir.

**Teorem 6 (`SEC-13` Altında Saklama Karışmazlığı ve PoS Stake Kaçırma Bağışıklığı).** *KristaTech `SEC-13` cüzdan kuralları altında, özel bir `TX_MESCAL_CONTRACT` veya `TX_WITNESS_V1_TAPROOT` betiğini hedefleyen hiçbir üçüncü taraf işlemi düğümün `ISMINE_SPENDABLE` bakiyesini şişiremez ya da PoS coinstake motorunu harcanamaz/geçersiz bir blok coinstake'i üretmeye yönlendiremez; buna karşılık kanonik `TX_CLTV_TIMELOCK` stake'leri (`0 < lockTime < 500,000,000`) kesintisiz PoL öz-yenileme uygunluğunu korur.*

*İspat Taslağı.* Otomatik PoS girdi toplayıcısı yalnızca `ISMINE_SPENDABLE` olarak sınıflandırılmış UTXO'ları (standart anahtar kontrollü çıktılar veya tek iç P2PK/P2PKH hedefi `IsMine == ISMINE_SPENDABLE` ve $0 < \tau < 500{,}000{,}000$ koşulunu sağlayan kanonik `TX_CLTV_TIMELOCK` çıktıları) sorgular. `ExtractDestinations` özel MESCAL sözleşmeleri ve Taproot v1 tanık programları üzerinde `false` döndürdüğünden, gömülü anahtarlardan biri cüzdan deposunda bulunsa dahi `IsMine` bunları kesin biçimde `ISMINE_WATCH_ONLY` olarak etiketler. Böylece hasmane bir kovenant çıktısı hiçbir zaman otomatik bakiye toplamına veya `CreateCoinStake` işlemine girmez; sahte bakiye yanıltmacası ve geçersiz coinstake üretimi engellenirken, açık harcama iş akışları Taproot/MESCAL PSBT veya RPC imzalama üzerinden temiz biçimde ayrılmış kalır. $\blacksquare$

---

## 6. Biçimsel Sözleşme Örnekleri ve Ekosistem Araçları

### 6.1 İşlenmiş Sözleşme İnşaları

MESCAL'in bildirimsel JSON'dan derlenmiş işlem kodlarına ve tanık tatminine uzanan uçtan uca kesinliğini göstermek için, `doc/MESCAL.md`, `doc/MESCAL_Usecases.md` ve `src/script/mescal.cpp` kaynaklarına dayanan dört temsili üretim örüntüsü incelenmektedir.

#### Sözleşme I: Çapraz Zincir Atomik Takaslar İçin Güvenilir Karma Zaman Kilitli Sözleşme (HTLC)

**Politika:** Alice, fonları $\text{HASH160}(x) = H_{\text{swap}}$ koşulunu sağlayan öngörüntü $x$'i açıkladığı anda Bob tarafından çekilebilecek, aksi hâlde $\tau = 900{,}000$ blok yüksekliğinden (`OP_CHECKLOCKTIMEVERIFY`) sonra Alice tarafından geri alınabilecek biçimde kilitler.

```json
{
  "basic": {
    "verify-secret": { "role": "hash160", "mode": "htlc-equal", "hash": "89abcdef0123456789abcdef0123456789abcdef" },
    "bob-sig":       { "role": "equalverify-checksig", "pubkeyhash": "1111111111111111111111111111111111111111" },
    "refund-time":   { "role": "lock-time", "locktime": 900000 },
    "alice-sig":     { "role": "equalverify-checksig", "pubkeyhash": "2222222222222222222222222222222222222222" }
  },
  "condition": {
    "htlc-branch": {
      "role": "if-condition",
      "expressions": ["verify-secret"],
      "true":  ["bob-sig"],
      "false": ["refund-time", "alice-sig"]
    }
  },
  "contract": { "atomic-swap": ["htlc-branch"] },
  "active_contract": "atomic-swap"
}
```

- **Derlenmiş `CScript` ASM:**
  `OP_HASH160 <H_swap(20B)> OP_EQUAL OP_IF OP_DUP OP_HASH160 <pkH_Bob> OP_EQUALVERIFY OP_CHECKSIG OP_ELSE <900000> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <pkH_Alice> OP_EQUALVERIFY OP_CHECKSIG OP_ENDIF`
- **Tatmin Tanıkları (*Witness*):**
  - *Takas Yolu:* `<sig_Bob> <pk_Bob> <preimage_x>` (burada `OP_HASH160 <H_swap> OP_EQUAL`, $x$'i `true` olarak değerlendirip Bob'un `equalverify-checksig` adımını çalıştıran `OP_IF` dalına girer).
  - *İade Yolu ($\ge 900{,}000$):* `<sig_Alice> <pk_Alice> <non_matching_dummy>` (`OP_EQUAL` yanlış döndürür, `OP_ELSE` dalına geçer, `tx.nLockTime >= 900000` denetler ve Alice'in imzasını doğrular).
- **Biçimsel Güvenlik Değişmezi:** `"mode": "htlc-equal"` durdurucu `OP_EQUALVERIFY` yerine `OP_EQUAL` ürettiğinden, eşleşmeyen bir sahte bayt göndermek doğrulamayı çökertmek yerine yürütmeyi temiz biçimde Alice'in `OP_ELSE` iade yoluna yönlendirir; buna karşılık `preimage_x` zincirde yayınlandığında karşı zincir için $x$'i atomik olarak açığa çıkarır.

#### Sözleşme II: Deterministik Zaman Kilitli Yedekli Hakemli 2/3 Emanet (*Escrow*)

**Politika:** Alıcı, Satıcı ve Hakem 2/3 işbirlikçi çoklu imza saklama yolunu (`required: 2`, `[pk_Alıcı, pk_Satıcı, pk_Hakem]`) paylaşır; her iki taraf ve hakem ortadan kaybolursa $\tau = 950{,}000$ bloğundan sonra Alıcıya tek taraflı iade hakkı tanıyan `stack-input` tabanlı bir dış `if-condition` eklenir.

```json
{
  "basic": {
    "escrow-guard": { "role": "stack-input" },
    "coop-2of3":    { "role": "multi-signature", "required": 2,
                      "pubkeys": ["02aaaa...33B", "02bbbb...33B", "03cccc...33B"] },
    "expiry":       { "role": "lock-time", "locktime": 950000 },
    "buyer-refund": { "role": "equalverify-checksig", "pubkeyhash": "3333333333333333333333333333333333333333" }
  },
  "condition": {
    "escrow-policy": {
      "role": "if-condition",
      "expressions": ["escrow-guard"],
      "true":  ["coop-2of3"],
      "false": ["expiry", "buyer-refund"]
    }
  },
  "contract": { "mediated-escrow": ["escrow-policy"] },
  "active_contract": "mediated-escrow"
}
```

- **Derlenmiş `CScript` ASM:**
  `OP_IF <2> <pk_Alıcı> <pk_Satıcı> <pk_Hakem> <3> OP_CHECKMULTISIG OP_ELSE <950000> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <pkH_Alıcı> OP_EQUALVERIFY OP_CHECKSIG OP_ENDIF`
- **Tatmin Tanıkları:**
  - *İşbirlikçi / Tahkimli Harcama:* `OP_0 <sig_1> <sig_2> OP_1` (`OP_0`, eski P2SH'deki tarihsel `OP_CHECKMULTISIG` fazladan yığın çekimini karşılar; `OP_1` ise `OP_IF` dalını seçer).
  - *Zaman Kilidi Süre Sonu Kurtarması ($\ge 950{,}000$):* `<sig_Alıcı> <pk_Alıcı> OP_0` (`OP_0`, `OP_IF` kontrolünü `OP_ELSE` dalına yönlendirir).
- **Biçimsel Güvenlik Değişmezi:** İşbirlikçi $\ge 2$ eşiği sağlanmadan ne Hakem ne de Satıcı tek başına fon çıkarabilir; Alıcı da `950000` bloğundan önce tek taraflı geri alma yapamaz (`nLockTime < 950000` veya `nSequence == 0xFFFFFFFF` ise `CheckLockTimeVerify` başarısız olur).

#### Sözleşme III: V4 BLS Zincir İçi Ön Ekli Protokole Bağlı `coin-lock-miner` Kaydı

**Politika:** Bir doğrulayıcı, kimlik anahtarı `pk_33`, bitiş zaman kilidi $\tau = 1{,}050{,}000$ ve ödeme özeti `h20` değerlerini protokole bağlı bir kayıt taahhüdü altında kilitler; V4 işlem inşası sırasında başına 48 baytlık BLS açık anahtarı ve 96 baytlık BLS Sahiplik Kanıtı (PoP) eklenir.

```json
{
  "basic": {
    "track1b-reg": {
      "role": "coin-lock-miner",
      "pubkey": "02deadbeef...33B",
      "locktime": 1050000,
      "pubkeyhash": "4444444444444444444444444444444444444444"
    }
  },
  "contract": { "miner-reg": ["track1b-reg"] },
  "active_contract": "miner-reg"
}
```

- **MESCAL Derlenmiş `CScript` ASM:**
  `<pk_33> OP_DROP <1050000> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG`
- **Tam V4 Zincir İçi Çıktı Ön Eki:**
  `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP <pk_33> OP_DROP <1050000> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG`
- **Biçimsel Güvenlik Değişmezi:** `CMescal::Decompile`, iç betikte `track1b-reg` örüntüsünü **Öncelik 1** düzeyinde deterministik olarak tanırken ADAM anlık görüntü konsensüsü `<blsPubKey(48B)>` öğesini çıkarır, `<blsPoP(96B)>` imzasını sahte-anahtar saldırılarına karşı doğrular ve üçüncü tarafların `<h20>` hedefine yönlenen komite ödüllerini taklit etmesine veya ele geçirmesine izin vermeksizin seçim uygunluğunu doğrudan `<pk_33>` anahtarına eşler.

#### Sözleşme IV: Taproot MAST Çıktısına Gömülü İki Yollu Ölü Adam Anahtarı (`compilemescaltotaproot`)

**Politika:** Olağan günlük transferler, sıfır betik iziyle dahili anahtar $P$ (veya bükülmüş toplu anahtar) üzerinden **Taproot Anahtar Yolu** ile gerçekleşir. Sahip $\tau = 1{,}200{,}000$ bloğuna kadar hareketsiz kalırsa, bir varis MESCAL'den derlenmiş Tapscript **Betik Yolu** yaprağı üzerinden fonları talep edebilir:

```json
{
  "basic": {
    "inactivity-delay": { "role": "lock-time", "locktime": 1200000 },
    "heir-auth":        { "role": "check-signature-verification", "pubkey": "03998877...33B", "verify": false }
  },
  "contract": { "inheritance-leaf": ["inactivity-delay", "heir-auth"] },
  "active_contract": "inheritance-leaf"
}
```

- **Derlenmiş Tapscript Yaprağı $S_1$:**
  `<1200000> OP_CHECKLOCKTIMEVERIFY OP_DROP <pk_Varis(33B)> OP_CHECKSIG`
- **Taproot Çıktısı (`compilemescaltotaproot`):**
  $h_1 = H_{\text{TapLeaf}}(\texttt{0xc0} \parallel |S_1| \parallel S_1)$, $t = H_{\text{TapTweak}}(P_x \parallel h_1)$ ve `OP_1 <Q_x>` programını kapsülleyen `kt1p...` Bech32m adresini üretir.
- **Tatmin Tanıkları:**
  - *Birincil Anahtar Yolu:* `[<schnorrSig(64B)>]` (`scriptWitness` içinde, boş `scriptSig`) — zincir üzerinde sıradan bir ödemeden ayırt edilemez.
  - *Varis Betik Yolu ($\ge 1{,}200{,}000$):* `scriptWitness` içinde `[<ecdsaSig_Varis>, <S_1>, <controlBlock((0xc0 | parite) || P_x)>]` (boş `scriptSig` ile) — `nValidationWeightBudget = 50 + ::GetSerializeSize(witness.stack, SER_NETWORK, PROTOCOL_VERSION)` bütçesinden $50$ birim düşer, `SignatureHashTaproot` kontrolünden geçer ve `SIGVERSION_TAPSCRIPT` (ECDSA kolu) altında `heir-auth` doğrulamasını tamamlar.

### 6.2 RPC Hattı, Görsel Tasarımcı ve Uygulama Alanı Kapsamı

MESCAL, KristaTech'in RPC katmanına (`src/rpc/rawtransaction.cpp`, `src/rpc/server.cpp`) üç birincil uç nokta—`compilemescal "json"`, `decompilemescal "hex"` ve `compilemescaltotaproot "json" "internal_pubkey"`—üzerinden entegre olur; ayrıca Qt masaüstü cüzdanındaki `VisualDesignerDialog` ve gömülü YAML/JSON düzenleyicisi (`doc/MESCAL.md`) ile bütünleşir. Yukarıdaki dört işlenmiş sözleşmeye ek olarak `doc/MESCAL_Usecases.md`, Tablo 4'te özetlenen `6` uygulama dikeyine yayılmış `20` standart sözleşme belirtimini belgelemektedir.

**Tablo 4.** *MESCAL Uygulamalı Sözleşme Dikeyleri (`doc/MESCAL_Usecases.md`) ve Doğrulama İlkellerinin Özeti.*

| Sözleşme Uygulama Dikeyi | `doc/MESCAL_Usecases.md` İçindeki Temsili Kullanım Alanları | Temel Rol Bileşimi | Başlıca Konsensüs Güvencesi |
| :--- | :--- | :--- | :--- |
| **Kişisel Güvenlik ve Saklama** | Kasa Dondurma, Ölü Adam Anahtarı, 2FA Çoklu Cihaz, Çok Yollu Kurtarma | `lock-time`, `check-signature-verification`, `multi-signature`, `if-condition` | $\tau$ öncesi harcanamaz; tanık-gizli Taproot yedek yaprakları |
| **DeFi ve Güvenilir Takaslar** | Çapraz Zincir HTLC Atomik Takaslar, Teminatlı Zaman Emanetleri | `hash160` (`htlc-equal`), `lock-time`, `equalverify-checksig` | `expressions` içinde sonlandırmayan `OP_EQUAL` (`OP_IF` uyumlu) |
| **E-Ticaret ve Tedarik Zinciri** | Hakemli 2/3 Emanet, Kilometre Taşı Teslimat Ödemesi | `multi-signature`, `stack-input`, `lock-time`, `hash160` | Belirsiz olmayan Öncelik-3 P2SH çoklu imza ve iade sınırları |
| **Kurumsal Yönetişim ve DAO** | Eşik Yönetim Kurulu Harcaması, Zaman Kilitli Hazine Hak Edişi | `multi-signature`, `lock-time`, `greater-than`, `num-equal` | `SEC-13` `ISMINE_WATCH_ONLY` yabancı stake bulaşmasını engeller |
| **Oyun ve Tahmin Piyasaları** | Özet Taahhüt-Açıklama Bahisleri, Sınırlı Aritmetik Çözümleme | `hash160`, `add`, `sub`, `greater-than`, `bool-and` | Devre dışı `OP_MUL`/`OP_DIV`/`OP_LSHIFT`/`OP_RSHIFT` taşma büyümesini önler |
| **IoT, Kahinler ve Madencilik** | Kahin Eşik Serbest Bırakma, Çift Hatlı `coin-lock-miner` / `pow-miner` | `coin-lock-miner`, `pow-miner`, `check-signature-verification` | `expressions` içinde yasaklı `pow-miner`; V4 `48B+96B` BLS `OP_2DROP` bağı |

---

## 7. Tasarım Ödünleşimleri, Biçimsel Doğrulama Yol Haritası ve Sonuç

**Bilinçli Tasarım Ödünleşimleri ve Tapscript Geçiş Yolu.** Akademik şeffaflık, KristaTech `v2.1.0.0` uygulamasında yer alan üç mimari sınırın açıkça belirtilmesini gerektirir:

1. **Çift Hedefli `multi-signature` Kod Üretimi (`legacy` ve `tapscript` `OP_CHECKSIGADD`):** `SIGVERSION_TAPSCRIPT` BIP-342 altında `OP_CHECKMULTISIG`'i devre dışı bıraktığından, `CMescal::Compile` `MescalCompileTarget` (`"target": "legacy" | "tapscript"`; P2SH geriye uyumluluğu için varsayılan `LEGACY`, `compilemescaltotaproot` içinde otomatik `TAPSCRIPT`) kipini destekler: `TAPSCRIPT` kipinde `multi-signature`, hem `32` bayt x-only Schnorr hem `33/65` bayt ECDSA anahtarlarını kabul eden kanonik BIP-342 `<pk_1> OP_CHECKSIG [<pk_2> OP_CHECKSIGADD ...] <m> OP_NUMEQUAL` zinciri üretir ve `CMescal::Decompile` tam gidiş-dönüş eşdeğerliği için köke `"target": "tapscript"` yazar.
2. **`Decompile` İçinde Kanonik Normalleştirme ve Bit-Birebir Gidiş-Dönüş:** Ayrı adlandırılmış `"basic"` etiketleri ve gereksiz yığın işaretçileri (`drop`, basit sayısal ifadeler) derleme sırasında öncelikli şablonlara indirgenebildiği veya normalleşebildiği için `CMescal::Decompile`, `active_contract` içinde etkin olmayan ölü `contract` sözlük etiketlerini ya da özgün değişken adlarını bit-birebir korumak yerine anlamsal eşdeğerliği ($\equiv_{\text{sem}}$) ve kanonik AST yapısını garanti eder.
3. **Durumsuzluk ile İşlemler Arası Paylaşılan Değiştirilebilir Durum:** `OP_MLOAD`–`OP_UPDATE_STATUS` kodlarını devre dışı bırakarak MESCAL, eşzamanlı koordine edilmemiş yazıcılar içeren açık AMM likidite havuzları gibi keyfi küresel paylaşılan değiştirilebilir durumlardan bilinçli olarak vazgeçip bunun karşılığında salt UTXO determinizmini, sınırlı doğrulamayı (`MAX_OPS_PER_SCRIPT = 201`) ve bloklar arasında zahmetsiz paralel doğrulamayı seçer.

**Biçimsel Doğrulama Yol Haritası.** Açık EBNF dilbilgisi (§2.3), sonlu `16` rollü ilkel kümesi (Tablo 2) ve geriye sıçramaların yokluğu MESCAL'i makine denetimli doğrulama için ideal bir hedef kılar: (i) her rol sınır koşulu üzerinde **Teorem 1–2**'yi makineyle doğrulamak üzere `CMescal::Compile` ve `CMescal::Decompile` anlambiliminin Coq veya Lean 4'e aktarılması; (ii) fonlama öncesinde her sözleşmenin en az bir tatmin edilebilir dala sahip olduğunu kanıtlamak için `VisualDesignerDialog` içinde derlenmiş `CScript` çıktıları üzerinde SMT destekli sembolik yürütme bağlanması; öte yandan yerel `"target": "tapscript"` (`OP_CHECKSIGADD`) derleme ve gidiş-dönüş geri derleme desteği `CMescal` (`src/script/mescal.{h,cpp}`) içine doğrudan eklenmiş bulunmaktadır.

**Sonuç.** MESCAL, UTXO blokzincirlerinin Turing-tam değişken sanal makinelerin denetlenebilirlik riskleri ile elle yazılmış ham yığın montaj dilinin kırılganlığı arasında seçim yapmak zorunda olmadığını göstermektedir. Küresel DAG adım muhasebesiyle (`nSteps <= 2048`) sınırlandırılmış kompakt bildirimsel JSON AST, örüntü-öncelikli geri derleme, eski durumlu VM işlem kodlarının devre dışı bırakılması, `SIGVERSION_TAPSCRIPT` doğrulama-ağırlığı sınırlarıyla BIP-141/144/341/342/350 Yerel SegWit Taproot-MAST kapsüllemesi ve `SEC-13` cüzdan saklama izolasyonu aracılığıyla KristaTech `v2.1.0.0`, güvenli ve doğrulanabilir akıllı sözleşmeler ile protokole bağlı madencilik taahhütleri için matematiksel olarak disiplinli bir temel sunmaktadır.

---

## Kaynakça

[1] S. Nakamoto, "Bitcoin: A Peer-to-Peer Electronic Cash System," Whitepaper, 2008.  
[2] Bitcoin Core Developers, "BIP-16: Pay to Script Hash," *Bitcoin Improvement Proposals*, 2012.  
[3] P. Todd, "BIP-65: OP_CHECKLOCKTIMEVERIFY," *Bitcoin Improvement Proposals*, 2014.  
[4] G. Wood, "Ethereum: A Secure Decentralised Generalised Transaction Ledger," *Yellow Paper*, 2014.  
[5] N. Atzei, M. Bartoletti, and T. Cimoli, "A Survey of Attacks on Ethereum Smart Contracts (SoK)," *Proc. Principles of Security and Trust (POST)*, LNCS vol. 10204, ss. 164–186, 2017.  
[6] P. Wuille, J. Nick, and T. Ruffing, "BIP-340: Schnorr Signatures for secp256k1," *Bitcoin Improvement Proposals*, 2020.  
[7] P. Wuille, J. Nick, and A. Towns, "BIP-341: Taproot: SegWit version 1 spending rules," *Bitcoin Improvement Proposals*, 2020.  
[8] P. Wuille, J. Nick, and A. Towns, "BIP-342: Validation of Taproot Scripts," *Bitcoin Improvement Proposals*, 2020.  
[9] P. Wuille, "BIP-350: Bech32m format for v1+ witness addresses," *Bitcoin Improvement Proposals*, 2020.  
[10] P. Wuille, "BIP-146: Dealing with signature encoding malleability (LOW_S and NULLFAIL)," *Bitcoin Improvement Proposals*, 2016.  
[11] R. O'Connor, "Simplicity: A New Language for Blockchains," *Proc. ACM SIGPLAN Workshop on Programming Languages and Analysis for Security (PLAS)*, ss. 107–120, 2017.  
[12] A. Poelstra, P. Wuille, and S. Sanket, "Miniscript: Structured Bitcoin Script Composition & Static Analysis," *Blockstream Research Specification*, 2019.  
[13] M. Bartoletti and R. Zunino, "BitML: A Calculus for Bitcoin Smart Contracts," *Proc. ACM SIGSAC Conference on Computer and Communications Security (CCS)*, ss. 83–100, 2018.  
[14] KristaTech Core Contributors, *KTIP-0008: MESCAL Smart Contracts (`v1.0.0`)*, *MESCAL Architecture Reference (`doc/MESCAL.md`)*, *MESCAL Usecases (`doc/MESCAL_Usecases.md`)* ve `src/script/mescal.{h,cpp}` (`v2.1.0.0`, `PROTOCOL_VERSION = 71002`), 2026.
