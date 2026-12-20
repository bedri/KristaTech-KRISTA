# MESCAL: UTXO Blokzincirleri İçin Sınırlı, Durumsuz Bildirimsel Akıllı Sözleşme Dili ve Taproot Taahhüt Mimarisi

**Protokol Hedefi:** KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`; birleştirilmiş 3-epoklu `UpgradeIndex`: `BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`; KTIP-0008, KTIP-0013, KTIP-0015, KTIP-0016)  
**Uygulama Modülleri:** `src/script/mescal.h`, `src/script/mescal.cpp`, `src/script/interpreter.cpp`, `src/script/sigcache.cpp`, `src/script/standard.cpp`, `src/script/ismine.cpp`, `src/rpc/rawtransaction.cpp`, `src/consensus/params.h`, `src/consensus/upgrades.cpp`, `src/consensus/tx_verify.cpp`, `src/adam/adam_election.cpp`, `src/evo/deterministicmns.cpp`, `src/evo/rewardledger.cpp`, `src/masternode-payments.cpp`  
**Belge Sınıflandırması:** Biçimsel Programlama Dilleri ve Kriptografik Sistemler Şartnamesi

---

**Özet**

Yüksek ifade gücüne sahip akıllı sözleşme platformları, Turing tamlığı uğruna genellikle statik öngörülebilirlikten ödün vererek konsensüs düğümlerini yeniden giriş (*reentrancy*), sınırsız durum büyümesi, gaz tahmin hataları ve karmaşık statik analiz engellerine açık hâle getirir. Buna karşılık ham yığın tabanlı UTXO betik dilleri deterministik doğrulamayı sağlarken kırılgan geliştirici ergonomisine ve manuel yığın çerçevesi mühendisliğine mahkûm kalır. Bu çalışmada, **KristaTech Core `v2.6.0.0`** (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`; sıfır zincir sıfırlaması—genesis hash, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` kesinlikle korunarak) bünyesinde Blok `1`'den (`BASE_NETWORK`, `ALWAYS_ACTIVE = 0`) itibaren kalıcı biçimde yürürlükte olan **durumsuz UTXO harcama politikası dili** ve **Yerel SegWit Taproot** taahhüt katmanı (BIP-141/143/144/173 tanık ayrımı ile `NODE_WITNESS` ve `wtxid` kompakt bloklar, BIP-340/341/342 betik ve BIP-350 Bech32m çıktı kodlaması; hem anahtar-yolu hem betik-yolu tanıkları boş `scriptSig` ile yerel `scriptWitness` içinde taşınır) **MESCAL** (*Minimalistically Envisioned Smart Contract Assembling Language*) sunulmaktadır. MESCAL; insan tarafından denetlenebilir JSON soyut sözdizimi ağacını (AST) tamamen durumsuz, ileri dallanmalı Bitcoin tarzı işlem kodlarına derleyen (`CMescal::Compile`), önceliklendirilmiş örüntü eşleme tabanlı bir geri derleyici (`CMescal::Decompile`) ve yerel BIP-341/342/350 Taproot-MAST kapsüllemesi (`compilemescaltotaproot`, `1..520` bayt yaprak betiği) içeren bütünleşik bir mimari benimser. Paylaşılan koşul takma adları üzerinden üstel Yönlü Çevrimsiz Çizge (DAG) patlamasına açık kalan salt AST derinlik sınırlamasına bel bağlamak yerine MESCAL, derinlik tavanı (`MAX_MESCAL_CONDITION_DEPTH = 32`), `1 MB` JSON boyutu sınırı, `520` bayt veri itme üst limiti, `10.000` bayt çıkış betiği sınırı ve standart yalın `TX_MESCAL_CONTRACT` sınırlarıyla (`MAX_STANDARD_BARE_MESCAL_SIZE = 1.650`, `MAX_STANDARD_BARE_MESCAL_SIGOPS = 15`) birlikte küresel bir monoton adım bütçesi (`nSteps <= 2048`) zorunlu kılar. Eşzamanlı olarak KristaTech konsensüs yorumlayıcısı, eski durumlu VM işlem kodlarını (`OP_MLOAD`–`OP_UPDATE_STATUS`) ve sınırsız aritmetik/dize ilkellerini (`OP_MUL`, `OP_DIV`, `OP_MOD`, `OP_LSHIFT`, `OP_RSHIFT`, `OP_CAT` vb.) devre dışı bırakıp `MANDATORY_SCRIPT_VERIFY_FLAGS` altında `OP_CHECKTEMPLATEVERIFY` (`0xb3`) ile `NULLDUMMY` kurallarını dayatırken, cüzdan saklama izolasyonu (`SEC-13` + `src/script/ismine.cpp` BIP-86 Taproot harcanabilirliği) Proof-of-Stake (PoS) ve canlı öz-yenilemeli Proof-of-Lock (`1x–3x` PoL) bütünlüğünü korumak amacıyla özel `TX_MESCAL_CONTRACT` çıktılarını ve yalnızca tanınmayan/salt-izleme `TX_WITNESS_V1_TAPROOT` çıktıları ya da ham `HaveCScript` eşleşmelerini `ISMINE_WATCH_ONLY` sınıfına ayırır; `GetTaprootSpendInfo` sahip olunan bir dahili anahtar veya harcanabilir Tapscript yaprağı eşleştirdiğinde ise `ISMINE_SPENDABLE` döndürür. Ayrıca KristaTech `v2.6.0.0`'ın konsolide **3 epoklu `Consensus::UpgradeIndex` durum makinesi** (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`) ile **KTIP-0016 sıkı 3 katmanlı rol ayrımı (`0 -> 250 -> 4.200 KRISTA`)** biçimselleştirilmektedir: buna göre KTDIP3 Masternode'lar (`4.200 KRISTA`) `10` koltuklu ADAM madenci komitesinden (`5` adet `250 KRISTA` `coin-lock-miner` + `5` adet `0 KRISTA` Ücretsiz Katılım `pow-miner`, havuz tavanı `150`, bellek havuzu kuyruğu `16`, blok başına konsensüs sınırı `1`) tamamen dışlanır, eski `10 KRISTA PoW-Lock` çıktıları koşulsuz reddedilir (`bad-txns-powlock-deprecated`) ve `%93` net Model D ödül havuzu KTIP-0015 `rewarddb` (`4,20000000 KRISTA` Dönem 0 eşiği) üzerinden **`%45 / %35 / %20`** (`M < 25` erken-MN LLMQ ramp-in ile) oranında (`%10` Pasif MN, `%35` İmzacı-Odaklı gecikme-1 `"KTLQ"` LLMQ [`202+` Mainnet / `201+` TN-RT], `%35` ADAM madencileri, `%20` Blok Üreticisi [PoS `%17` Staker + `%3` Koordinatör]) ile `-5 / +5 / 0` zincir-üstü PoSe puanlaması, `300s` Acil Canlılık (`nAdamEmergencyLivenessHeight = 12165`) ve yeter sayı dayanıklılığı (`nAdamQuorumResilienceHeight = 16600`) eşliğinde dağıtılır. Çalışmada MESCAL'in Genişletilmiş BNF dilbilgisi ve `16` temel rol ile koşullu birleştiriciler üzerindeki işlemsel anlambilimi biçimselleştirilmekte; polinom derleme sınırları, kısmi gidiş-dönüş tersinirliği, sonlanma determinizmi, Taproot öngörüntü bağlayıcılığı, doğrulama ağırlığı sağlamlığı, `SEC-13` saklama ayrımı (ve BIP-86 `GetTaprootSpendInfo` harcanabilirliği) ve `45/35/20` rol-ayrık ekonomik/PoSe dengesini kanıtlayan **yedi biçimsel teorem** ispatlanmakta ve `compilemescal` ile doğrulanan dört eksiksiz sözleşme belirtimi analiz edilmektedir.

---

## 1. Giriş ve Tasarım Felsefesi

Dağıtık defterler *sözleşme ifade gücü* ile *konsensüs doğrulanabilirliği* arasında temel bir tasarım gerilimiyle karşı karşıyadır. Hesap tabanlı sanal makineler (başta Ethereum Sanal Makinesi, EVM [4] olmak üzere) küresel değiştirilebilir depolama, dinamik mesaj çağrıları ve çalışma zamanında gaz ölçümüyle sınırlandırılan Turing-tam döngüler sunar. Bu paradigma zengin durum makinelerine imkân tanısa da, devreye alma öncesi biçimsel doğrulamayı genel durumda karar verilemez (*undecidable*) hâle getirir ve tarihsel olarak yeniden giriş, depolama yuvası çakışmaları, aritmetik taşmalar ve gaz tükenmesi hizmet engelleme (DoS) vektörleri gibi tümleşik zafiyet sınıflarına yol açmıştır [5].

Bitcoin'in [1] öncülük ettiği Harcanmamış İşlem Çıktısı (UTXO) blokzincirleri ise dikey bir yaklaşım sergiler: her işlem çıktısı, sağlanması yalnızca harcama anındaki işlem bağlamına, zaman kilidi kısıtlarına ve tanık (*witness*) verisine bağlı durumsuz bir harcama yüklemi (*predicate*) kodlar. Ne var ki karmaşık kovenantları (*covenants*), çok taraflı emanet sözleşmelerini, zaman kilitli kurtarma yollarını veya Karma Zaman Kilitli Sözleşmeleri (HTLC) doğrudan ham yığın işlem kodlarıyla yazmak hataya açık, denetçiler için okunması güç ve düşük seviyeli yığın manipülasyonuna sıkı sıkıya bağımlı kalır [2, 3].

**MESCAL** (*Minimalistically Envisioned Smart Contract Assembling Language*), KristaTech (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, KTIP-0008 [14] ve uyumlu KTIP-0013 / KTIP-0015 [15] / KTIP-0016 [16] şartnameleri) içerisinde *KISS* (*Keep It Simple, Stupid*) mühendislik ilkesi altında bu ödünleşimi çözer. Değişken küresel durum veya durumlu sanal makine eklentileri eklemek yerine MESCAL, yapısal yüklem bileşimini durumsuz KristaTech Betik koduna ve isteğe bağlı olarak gizlilik koruyucu BIP-341 Taproot Merkle Soyut Sözdizimi Ağaçlarına (MAST) [8] deterministik biçimde derlenen bildirimsel bir JSON şartnamesine yükseltir.

Bu çalışma, doğrudan KristaTech `v2.6.0.0`'ın `CMescal` derleyicisi (`src/script/mescal.h`, `src/script/mescal.cpp`), konsensüs yorumlayıcısı (`src/script/interpreter.cpp`), yükseltme durum makinesi (`src/consensus/params.h`, `src/consensus/upgrades.cpp`), cüzdan saklama kuralları (`src/script/standard.cpp`, `src/script/ismine.cpp`) ve KTIP-0013/0015/0016 ekonomik/konsensüs katmanlarına dayanarak altı özgün teknik katkı sunmaktadır:

1. **Biçimsel Dil Tanımı:** MESCAL'in dört bölümlü bildirimsel şeması (`basic`, `condition`, `contract`, `active_contract`) için tam Genişletilmiş Backus–Naur Formu (EBNF) dilbilgisi ile tüm `16` temel `basic` rolü ve iç içe `if-condition` dallanmasına ilişkin tipleme kısıtları ortaya konmaktadır.
2. **Sınırlı DAG-Güvenli Derleme ve Yapısal Geri Derleme:** KristaTech derleyicisi (`Algoritma 1`) ile örüntü-öncelikli geri derleyicisi (`Algoritma 2`) biçimselleştirilmekte; derinlik tavanının (`MAX_MESCAL_CONDITION_DEPTH = 32`) küresel monoton adım sayacı (`++nSteps <= 2048`) ile eşleştirilmesinin üstel DAG-bombası derleme saldırılarını nasıl engellediği (**Teorem 1**) ve tam ile normalleştirilmiş gidiş-dönüş tersinirlik sınırları (**Teorem 2**) kanıtlanmaktadır.
3. **Durumsuz Yürütme ve Durumlu İşlem Kodlarının Kullanımdan Kaldırılması:** KristaTech'in eski SWMP/DECENOMY durumlu VM işlem kodlarını (`OP_MLOAD`–`OP_UPDATE_STATUS`) ve sınırsız aritmetik/dize işlem kodlarını `SCRIPT_ERR_DISABLED_OPCODE` yoluyla nasıl devre dışı bıraktığı belgelenerek sonlu yürütme (**Teorem 3**) ispatlanmaktadır.
4. **Taproot MAST Bağlayıcılığı, Çift Şemalı Tapscript Doğrulaması ve 3 Epoklu Durum Makinesi:** `compilemescaltotaproot` algoritması (`Algoritma 3`), sözlükbilimsel `ComputeTapBranchHash` taahhütleri (**Teorem 4**), `SIGVERSION_TAPSCRIPT` altında hem `32` baytlık BIP-340 Schnorr hem de `33/65` baytlık ECDSA imzalarını `'S'` alan ayrımı yapan SigCache ve doğrusal doğrulama ağırlığı bütçesiyle doğrulayan kurallar (**Teorem 5**) ve sıfır zincir sıfırlamasıyla 15/19 eski bayrağı soğuran konsolide **3 epoklu `Consensus::UpgradeIndex` durum makinesi** (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`) biçimselleştirilmektedir.
5. **Saklama Ayrımı (`SEC-13`) ve KTIP-0016 3 Katmanlı Rol Bağlantıları:** BIP-86 Taproot harcanabilirliğiyle (`IsMine`, `keystore.GetTaprootSpendInfo` sahip olunan bir dahili anahtar veya harcanabilir Tapscript yaprağı eşleştirdiğinde `ISMINE_SPENDABLE` döndürür) birlikte `SEC-13` cüzdan izolasyonu (yalnızca tanınmayan/salt-izleme `TX_WITNESS_V1_TAPROOT` çıktıları, ham `HaveCScript` eşleşmeleri ve genel `TX_MESCAL_CONTRACT` betikleri için `ISMINE_WATCH_ONLY`) ile kanonik `TX_CLTV_TIMELOCK` PoS/PoL stake etme ayrımı (**Teorem 6**); ayrıca KTIP-0016 3 katmanlı rol ayrımı altında protokole bağlı madenci kayıt şablonları (`250 KRISTA` için `coin-lock-miner`, ve `10 KRISTA PoW-Lock`'ın `"bad-txns-powlock-deprecated"` ile koşulsuz reddi sonrasında yalnızca `0 KRISTA` Ücretsiz Katılım için korunan `pow-miner` / `MatchPoWLockRegistration` ile `BASE_NETWORK` `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` ön ekleri) incelenmektedir.
6. **`45 / 35 / 20` Teşvik Dengesi, `rewarddb` Ertelenmiş Ödeme ve PoSe Sağlamlığı:** MN-dışı `10` koltuklu ADAM komitesi (`5` Coin-Lock + `5` Ücretsiz Katılım, Mainnet `202+` / Testnet-Regtest `201+` gecikme-1 `"KTLQ"` zorunluluğu), Masternode münhasırlığı (`LLMQ` `5 -> 9 -> 11 -> 15`, Pasif MN, PoBLS Koordinatörü, KTIP-0013 `0xfffffffd` bölüşüm eşliği), `45 / 35 / 20` Model D net ödül denklemleri (`%7` durumsuz `240`-blokluk epok Temel Hazinesi düşüldükten sonra `17,00 KRISTA` brüt / `15,81 KRISTA` net, `M < 25` erken-MN LLMQ ramp-in ile), KTIP-0015 `rewarddb` ödemeleri (`4,20000000 KRISTA` eşik) ve `-5 / +5 / 0` zincir-üstü PoSe puanlaması (**Teorem 7**) ile dört eksiksiz sözleşme inşası analiz edilmektedir.

---

## 2. Tehdit Modeli, Dil Mimarisi ve Biçimsel Dilbilgisi

### 2.1 Yürütme Modeli, Tehdit Modeli ve Durumsuz Güvenceler

Karşılıklı olarak güvenilmeyen katılımcıların tam düğümler tarafından doğrulanan UTXO kilitleme betikleri yazdığı, yayınladığı, derlediği, geri derlediği ve harcadığı kısmi eşzamanlı (*partially synchronous*) halka açık bir Bizans konsensüs ağı ele alınmaktadır. Bir saldırgan $\mathcal{A}$, betik ve kayıt katmanlarına karşı beş ana saldırı sınıfı deneyebilir:

- **Derleyici Hizmet Engelleme (DAG Bombaları ve Bellek Tükenmesi):** RPC veya UI derleyici uç noktalarına bozuk, aşırı iç içe geçmiş ya da kombinatoryal olarak takma ad veren JSON tanımları göndererek yığın taşması, üstel AST gezinme süresi veya bellek tükenmesi tetiklemek.
- **Konsensüs Yorumlayıcısı DoS (Karesel/Üstel Doğrulama):** Blok doğrulamayı kilitlemek için aşırı imza kontrolü, kısıtsız döngü yapıları veya dev yığın itmeleri içeren betikler üretmek.
- **Bozulabilirlik (*Malleability*) ve Öngörüntü/Çakışma Eşdeğerliği:** Tanık kodlamalarını değiştirmek (`NULLFAIL` ihlalleri), Merkle ağacındaki harcama koşullarını ikame etmek veya bağlamlar arası imza tekrarından (*replay*) yararlanmak.
- **Cüzdan Muhasebesi ve Stake Karıştırma (`SEC-13`):** Kurban bir doğrulayıcı cüzdana doğrulanmamış üçüncü taraf öngörüntülerine veya karmaşık koşullara bağlı kovenant UTXO'ları göndererek harcanabilir bakiyeyi şişirmek ya da geçersiz PoS coinstake blok üretimini tetiklemek.
- **Protokol Kayıt ve Rol Sınırı Yanıltmacası (`KTIP-0016`):** Kullanımdan kaldırılmış `10 KRISTA` sıfır-dışı `pow-miner` çıktıları enjekte etmek, sahte PoW kayıt yüklerini yürütülmeyen `if-condition` dallarına gizlemek ya da bir `4.200 KRISTA` Masternode'u `vAdamMiners` içine çift kaydettirmeye veya geçerli PoP olmadan BLS komite koltuklarını ele geçirmeye çalışmak.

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
MescalDoc     ::= "{" [ TargetSection "," ] [ BasicSection "," ] [ CondSection "," ]
                      [ ContractSection "," ] [ ActiveSection ] "}"
TargetSection ::= '"target"' ":" ( '"legacy"' | '"tapscript"' )
BasicSection  ::= '"basic"' ":" "{" [ BasicBinding { "," BasicBinding } ] "}"
BasicBinding  ::= Ident ":" BasicObj
CondSection   ::= '"condition"' ":" "{" [ CondBinding { "," CondBinding } ] "}"
CondBinding   ::= Ident ":" CondObj
ContractSection ::= '"contract"' ":" "{" [ ContractBind { "," ContractBind } ] "}"
ContractBind  ::= Ident ":" "{" [ '"description"' ":" String "," ]
                      '"actions"' ":" "[" ActionRef { "," ActionRef } "]" "}"
ActiveSection ::= '"active_contract"' ":" Ident

ActionRef     ::= "{" '"type"' ":" '"basic"' "," '"name"' ":" Ident [ "," InlineBasicBody ] "}"
                | "{" '"type"' ":" '"condition"' "," '"name"' ":" Ident [ "," InlineCondBody ] "}"

CondObj       ::= "{" '"role"' ":" '"if-condition"' ","
                      '"expressions"' ":" "[" ExprItem { "," ExprItem } "]" ","
                      '"true"' ":" "[" [ ActionRef { "," ActionRef } ] "]"
                      [ "," '"false"' ":" "[" [ ActionRef { "," ActionRef } ] "]" ] "}"
                  (* Anlamsal kısıt: "true" veya "false" dallarından en az biri boş olmamalıdır *)

ExprItem      ::= "{" '"type"' ":" '"basic"' "," '"name"' ":" Ident [ "," InlineBasicBody ] "}"
                  (* Bağlamsal kısıt: iç içe condition, lock-time, drop, coin-lock-miner, pow-miner
                     ve verify=true yasaktır; stack-input izinlidir;
                     hash160 yalnızca "mode": "htlc-equal" veya girdi name/type "hash160" ile kullanılabilir *)

InputObj      ::= "{" [ '"name"' ":" String "," ] [ '"type"' ":" String "," ]
                      '"value"' ":" ( String | Integer | StringArray ) "}"

BasicObj      ::= Hash160Obj | CheckSigObj | EqualVerifySigObj | NumberObj
                | MultiSigObj | LockTimeObj | BinaryArithLogicObj | DropObj
                | CoinLockMinerObj | PowMinerObj | StackInputObj

Hash160Obj    ::= "{" '"role"' ":" '"hash160"'
                      [ "," '"mode"' ":" ( '"htlc-equal"' | '"hash-equalverify"' ) ] ","
                      '"inputs"' ":" "[" HashInputObj "]" "}"
CheckSigObj   ::= "{" '"role"' ":" '"check-signature-verification"' ","
                      [ '"verify"' ":" Boolean "," ]
                      '"inputs"' ":" "[" PubkeyInputObj "]" "}"
EqualVerifySigObj ::= "{" '"role"' ":" '"equalverify-checksig"' ","
                          '"inputs"' ":" "[" Hash20InputObj "]" "}"
NumberObj     ::= "{" '"role"' ":" '"number"' ","
                      '"inputs"' ":" "[" Int32CScriptNumInputObj "]" "}"
MultiSigObj   ::= "{" '"role"' ":" '"multi-signature"' ","
                      '"inputs"' ":" "[" MInputObj "," NInputObj "," SigsInputObj "]" "}"
                  (* MInputObj: name="m", NInputObj: name="n", SigsInputObj: name="Signatures"; 1 <= m <= n <= 20 *)
LockTimeObj   ::= "{" '"role"' ":" '"lock-time"' ","
                      '"inputs"' ":" "[" Uint32InputObj "]" "}"
BinaryArithLogicObj ::= "{" '"role"' ":" ( '"add"' | '"sub"' | '"bool-and"' | '"bool-or"'
                                         | '"num-equal"' | '"greater-than"' ) "}"
DropObj       ::= "{" '"role"' ":" '"drop"' "}"
CoinLockMinerObj ::= "{" '"role"' ":" '"coin-lock-miner"' ","
                         '"inputs"' ":" "[" Hex33Input "," Uint32Input "," Hex20Input "]" "}"
PowMinerObj   ::= "{" '"role"' ":" '"pow-miner"' ","
                      '"inputs"' ":" "[" Hex1To520Input "," Hex32Input "," Hex33Input ","
                      Uint32Input "," Hex20Input "]" "}"
StackInputObj ::= "{" '"role"' ":" '"stack-input"' "}"
```

**Tablo 1.** *Durumlu Sanal Makineler, Ham Yığın Betikleri ve MESCAL Arasındaki Mimari Karşılaştırma.*

| Mimari Boyut | Hesap Tabanlı Durumlu VM'ler (örn. EVM) | Ham Bitcoin Tarzı Yığın Betiği | MESCAL (`v2.6.0.0` / KTIP-0008, KTIP-0016) |
| :--- | :--- | :--- | :--- |
| **Durum Paradigması** | Küresel kalıcı değiştirilebilir depolama (`SLOAD`/`SSTORE`) | Durumsuz UTXO harcama yüklemi | Durumsuz UTXO harcama yüklemi (durumlu kodlar devre dışı; `BASE_NETWORK` altında Blok `1+`) |
| **Denetim Akışı** | Dinamik sıçramalar, döngüler, çapraz çağrılar | İleri `OP_IF`/`OP_ELSE`/`OP_ENDIF` | İleri `OP_IF`/`OP_ELSE`/`OP_ENDIF` üzerinde yapısal `if-condition` AST |
| **Sonlanma ve Karmaşıklık** | Genel durumda karar verilemez; gaz sayacı | Garantili sonlanma ($O(\lvert\text{betik}\rvert)$ işlem) | Garantili sonlanma + derleme anı DAG sınırı (`nSteps <= 2048`) |
| **Statik Denetlenebilirlik** | Düşük; dinamik çağrı hedefleri ve bellek örtüşmesi | Orta; ham işlem kodları niyeti gizler | Yüksek; adlandırılmış bildirimsel roller + Taproot yaprak izolasyonu |
| **Geri Derleme / İnceleme** | Sezgisel bayt kodu ayrıştırması | Doğrudan işlem kodu dökümü | Örüntü-öncelikli yapısal yeniden kurulum (`CMescal::Decompile`) |
| **Gizlilik ve Boyut Ölçeklemesi** | Açık yürütme izi ve sözleşme kodu | Tüm politika `scriptPubKey`/P2SH içinde açık | Kullanılmayan dallar BIP-341 Taproot MAST yapraklarında gizlenir |
| **Anahtar / Stake Güvenliği** | Keyfi çağrılar cüzdan durumunu riske atar | Manuel `IsMine` sezgilerine bağımlıdır | Açık `SEC-13` `ISMINE_WATCH_ONLY` karantinası + `bad-txns-powlock-deprecated` koruması |

---

## 3. Derleyici, Geri Derleyici ve İşlemsel Anlambilim

### 3.1 İşlem Kodu İlkel Eşlemesi ve Bağlamsal Tipleme

MESCAL derleyicisi her `basic` rolünü $\rho \in \mathcal{R}_{\text{basic}}$ deterministik biçimde kanonik yığın işlemlerine çevirirken alan denetimlerini (bayt genişlikleri, sıkıştırılmış/sıkıştırılmamış/x-only açık anahtar boyutları, 32-bit kilit süresi sınırları ve `inConditionExpr` bağlam bayrakları) zorunlu kılar. $\langle x \rangle$ `CScript` içindeki en küçük veri itme (*minimal pushdata*) kodlamasını, $\mathbb{B}_{k}$ $k$-baytlık diziler kümesini ve $\mathbb{U}_{32} = [0, 2^{32}-1]$ aralığını temsil etsin. Her ilkelin ürettiği bayt kodu parçası ve bağlamsal kısıtları Tablo 2'de eksiksiz sıralanmıştır.

**Tablo 2.** *Eksiksiz MESCAL İlkel-İşlem Kodu Anlambilimi ve Bağlamsal Kısıtları (`src/script/mescal.cpp`). Parametreli her rol tiplenmiş `"value"` işlenen(ler)ini JSON `"inputs"` dizisinden okur.*

| # | Rol Tanımlayıcısı | `"inputs"` Girdileri ve İsteğe Bağlı Alanlar | Üretilen `CScript` Bayt Kodu Dizisi | Bağlamsal ve Alan Kısıtları |
| :-: | :--- | :--- | :--- | :--- |
| **1** | `hash160` | `inputs[0].value` (`raw` veya `h20`), isteğe bağlı `"mode"` (`"htlc-equal"` / `"hash-equalverify"`) veya `inputs[0].name/type == "hash160"` | Varsayılan: `<data> OP_HASH160`<br>`htlc-equal`: `OP_HASH160 <h20> OP_EQUAL`<br>`hash-equalverify`: `OP_HASH160 <h20> OP_EQUALVERIFY` | `rawData.size() <= 520` B; `h20` $\in \mathbb{B}_{20}$; **`expressions` içinde `htlc-equal` (`OP_EQUAL`) zorunludur** |
| **2** | `check-signature-verification` | `inputs[0].value` (`pk`), isteğe bağlı `"verify"` (bool, varsayılan `!inConditionExpr`) | `verify=true`: `<pk> OP_CHECKSIGVERIFY`<br>`verify=false`: `<pk> OP_CHECKSIG` | `legacy`: $\mathbb{B}_{33} \cup \mathbb{B}_{65}$; `"target": "tapscript"`: ek olarak $\mathbb{B}_{32}$ x-only Schnorr; `expressions` içinde `verify=true` yasaktır |
| **3** | `equalverify-checksig` | `inputs[0].value` (`h20`) | `OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG` | `h20` $\in \mathbb{B}_{20}$; kanonik P2PKH harcama soneki |
| **4** | `number` | `inputs[0].value` (tam sayı) | `<val>` (`CScriptNum`) | En küçük kodlamalı işaretli 4-bayt `CScriptNum` aralığı `[-2147483647, 2147483647]` |
| **5** | `multi-signature` | `inputs`: `"m"` ($m$), `"n"` ($n$), `"Signatures"` ($[pk_1,\dots,pk_n]$) | `legacy`: `<m> <pk_1> ... <pk_n> <n> OP_CHECKMULTISIG`<br>`tapscript`: `<pk_1> OP_CHECKSIG [<pk_2> OP_CHECKSIGADD ...] <m> OP_NUMEQUAL` | $1 \le m \le n \le 20$; `legacy`: $\mathbb{B}_{33} \cup \mathbb{B}_{65}$; `tapscript` / `compilemescaltotaproot`: $\mathbb{B}_{32} \cup \mathbb{B}_{33} \cup \mathbb{B}_{65}$ |
| **6** | `lock-time` | `inputs[0].value` ($\tau$) | `<tau> OP_CHECKLOCKTIMEVERIFY OP_DROP` | $0 \le \tau \le 4294967295$ (`0xFFFFFFFF`); $\tau < 500{,}000{,}000$ ise blok yüksekliği, aksi hâlde UNIX zaman damgası (`UPGRADE_MODELD = 200` altında `BIP65`); `expressions` içinde yasaktır |
| **7** | `add` | Yok | `OP_ADD` | Yığından iki betik sayısını ($a, b$) çeker; $a + b$ iter |
| **8** | `sub` | Yok | `OP_SUB` | Yığından iki betik sayısını ($a, b$) çeker; $a - b$ iter |
| **9** | `bool-and` | Yok | `OP_BOOLAND` | $a \ne 0 \land b \ne 0$ ise `1`, aksi hâlde `0` iter |
| **10** | `bool-or` | Yok | `OP_BOOLOR` | $a \ne 0 \lor b \ne 0$ ise `1`, aksi hâlde `0` iter |
| **11** | `num-equal` | Yok | `OP_NUMEQUAL` | $a = b$ ise `1`, aksi hâlde `0` iter |
| **12** | `greater-than` | Yok | `OP_GREATERTHAN` | $a > b$ ise `1`, aksi hâlde `0` iter |
| **13** | `drop` | Yok | `OP_DROP` | Yığının en üstündeki öğeyi atar; `expressions` içinde yasaktır |
| **14** | `coin-lock-miner` | `inputs[0..2].value`: `[pk, tau, h20]` | `<pk> OP_DROP <tau> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG` | `pk` $\in \mathbb{B}_{33}$ (yalnız sıkıştırılmış); $\tau \in \mathbb{U}_{32}$; `h20` $\in \mathbb{B}_{20}$; `expressions` içinde yasak; `BASE_NETWORK` zincirde `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` ön eki zorunlu kılar (`250 KRISTA` Katman 2, `5` ADAM koltuğu / `%17,5` taban net havuz) |
| **15** | `pow-miner` | `inputs[0..4].value`: `[nonce, challenge, pk, tau, h20]` | `<nonce> <challenge> <pk> OP_DROP OP_DROP OP_DROP <tau> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG` | `nonce` çift hex $1..520$ B (konsensüste `4` B); `challenge` $\in \mathbb{B}_{32}$; `pk` $\in \mathbb{B}_{33}$; **`expressions` içinde YASAK**; KTIP-0016 kapsamında `MatchPoWLockRegistration` + `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` **yalnızca `0 KRISTA` Ücretsiz Katılım** (`0x01:0` gözcü, `5` koltuk / `%17,5` taban net havuz, tavan `150`, bellek havuzu `16`, blok başı `1`) ile sınırlıdır; sıfır-dışı (`10 KRISTA`) çıktılar reddedilir (`bad-txns-powlock-deprecated`) |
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

## 4. Konsensüs Yürütmesi, Yükseltme Durum Makinesi, Durumlu İşlem Kodlarının Kaldırılması ve Taproot Entegrasyonu

### 4.1 Zorunlu Konsensüs Bayrakları ve Durumlu İşlem Kodu İzolasyonu

Blok doğrulama ve mempool kabulü sırasında `Consensus::BASE_NETWORK` (`ALWAYS_ACTIVE = 0`, `nHeight >= 1` itibarıyla kalıcı olarak etkin) kapsamında KristaTech `v2.6.0.0` (`PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, `src/script/interpreter.cpp`, `src/script/standard.h`, `src/policy/policy.h`) katı zorunlu betik doğrulama bayrakları dayatır:

$$\texttt{MANDATORY\_SCRIPT\_VERIFY\_FLAGS} = \texttt{P2SH} \;\|\; \texttt{DERSIG} \;\|\; \texttt{WITNESS} \;\|\; \texttt{NULLDUMMY} \;\|\; \texttt{TAPROOT} \;\|\; \texttt{TAPROOT\_BIP341} \;\|\; \texttt{CHECKTEMPLATEVERIFY}$$

Daha eski deneysel çatallamalar (SWMP/DECENOMY soyu), zincir içi sözleşme belleği ve kalıcı depolama mutasyonu için durumlu sanal makine işlem kodları tanımlamıştı: `OP_MLOAD`, `OP_MSTORE`, `OP_SLOAD`, `OP_SSTORE`, `OP_PUBLISH`, `OP_RUN` ve `OP_UPDATE_STATUS`. KristaTech `v2.6.0.0`, bu yedi durumlu işlem kodunun tamamını Bitcoin'de tarihsel olarak devre dışı bırakılan aritmetik ve dize komutlarıyla (`OP_CAT`, `OP_SUBSTR`, `OP_LEFT`, `OP_RIGHT`, `OP_INVERT`, `OP_AND`, `OP_OR`, `OP_XOR`, `OP_2MUL`, `OP_2DIV`, `OP_MUL`, `OP_DIV`, `OP_MOD`, `OP_LSHIFT`, `OP_RSHIFT`) birlikte `EvalScript` içinde açıkça izole eder ve kod çözme aşamasında—konsensüsün devre dışı kod temizliği gerektirdiği çalıştırılmayan `OP_IF` dalları da dâhil olmak üzere—derhâl `SCRIPT_ERR_DISABLED_OPCODE` döndürür; bunun yanında güvene dayalı olmayan paylaşımlı masternode ödeme kovenantları için `OP_CHECKTEMPLATEVERIFY` (`0xb3`, KTIP-0013 / BIP-119) ve `NULLDUMMY` kurallarını zorunlu kılar.

**Teorem 3 (`EvalScript` İçinde Garantili Sonlanma ve Sınırlı Yürütme Karmaşıklığı).** *`MANDATORY_SCRIPT_VERIFY_FLAGS` altında geçerli kabul edilen her `CScript` (ister MESCAL tarafından derlensin ister doğrudan yazılsın), bayt kodu uzunluğunda doğrusal sonlu deterministik adımlarda sonlanır (Tapscript dışı değerlendirmede `MAX_OPS_PER_SCRIPT` kapsamında betik başına $\le 201$ itme-dışı işlem kodu ile $O(\lvert\text{betik}\rvert)$, veya `SIGVERSION_TAPSCRIPT` altında doğrusal tanık-baytı ağırlığı) ve UTXO'nun harcanması dışında hiçbir kalıcı durumu değiştirmez.*

*İspat Taslağı.* Bitcoin türevi `EvalScript`, komut işaretçisi `pc`'yi `begin()` konumundan `end()` konumuna dek yalnızca ileri taradığından (koşullu `OP_IF`/`OP_ELSE`/`OP_ENDIF` etkin olmayan alt blokları da yalnızca ileri atlar), her bayt konumu en fazla bir kez işlenir: $|\text{adımlar}| \le \lvert\text{betik}\rvert \le \texttt{MAX\_SCRIPT\_SIZE} = 10{,}000$ (legacy/v0 betiklerde doğrudan `EvalScript` içinde, Tapscript'te ise tanık ağırlığı üzerinden sınırlandırılır). İtme-dışı işlem kodları (`SIGVERSION_TAPSCRIPT` dışında) `MAX_OPS_PER_SCRIPT = 201` ile, öğe bayt genişlikleri `MAX_SCRIPT_ELEMENT_SIZE = 520` ile ve eski P2SH sigop sayısı `MAX_P2SH_SIGOPS = 15` ile sınırlıdır. Yedi durum değiştirici kodun tamamı (`OP_MLOAD`, `OP_MSTORE`, `OP_SLOAD`, `OP_SSTORE`, `OP_PUBLISH`, `OP_RUN`, `OP_UPDATE_STATUS`) ile doğrusal olmayan/dize genişletme komutları (`OP_LSHIFT`, `OP_RSHIFT`, `OP_MUL`, `OP_DIV`, `OP_MOD`, `OP_CAT` vb.) koşulsuz biçimde `SCRIPT_ERR_DISABLED_OPCODE` ile durduğundan, `EvalScript` içinde hiçbir döngü, özyineleme, yığın taşması veya küresel durum büyütme yolu kalmaz. $\blacksquare$

### 4.2 BIP-341 MAST Taahhütleri, BIP-350 Bech32m ve `compilemescaltotaproot`

Karmaşık çok dallı sözleşmeleri doğrudan zincir üzerinde açık etmek hem gizliliği hem de blok alanı verimliliğini düşürür: işbirlikçi yürütme sırasında dahi kullanılmayan yedek dallar (ör. zaman kilitli miras yolları veya hakem müdahaleleri) gereksiz yere ağa yayınlanır. KristaTech bunu aşmak amacıyla Blok `1`'den (`nHeight >= 1`) itibaren **`Consensus::BASE_NETWORK`** (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `ALWAYS_ACTIVE = 0`; tarihsel olarak `v2.1.0.0` / `71002` sürümünde eski `UPGRADE_SEGWIT` kapısıyla devreye alınmıştır) altında kalıcı olarak aktif olan **Yerel SegWit Taproot** standardını—BIP-141/143/144/173 tanık ayrımı (`NODE_WITNESS`, `wtxid` kompakt bloklar), BIP-341 anahtar bükme (*tweaking*) ve BIP-350 Bech32m `OP_1 <Q_x>` çıktı kodlamasını (`TX_WITNESS_V1_TAPROOT`, boş `scriptSig` ile anahtar-yolu/betik-yolu kanıtları yerel `scriptWitness` içinde taşınır)—`compilemescaltotaproot` RPC ilkeli (`src/rpc/rawtransaction.cpp`, `doc/ktips/KTIP-0008_MESCAL_TR.md`) üzerinden uygular.

Derlenmiş bir MESCAL yaprak betiği $S$ (`compilemescaltotaproot` içinde `1 <= |S| <= MAX_SCRIPT_ELEMENT_SIZE (520)` bayt ve Tapscript içinde `OP_CHECKMULTISIG`/`OP_CHECKMULTISIGVERIFY` yasak) ile `32` baytlık dahili x-only açık anahtar $P \in \mathbb{B}_{32}$ (varsayılan olarak harcanamaz bir NUMS noktası veya işbirlikçi MuSig/Schnorr toplu anahtarı) verildiğinde, alan ayrımlı etiketlenmiş özetler `TaggedHash(tag, m) = SHA256(SHA256(tag) || SHA256(tag) || m)` tek-yapraklı RPC taahhüdünü (ve sözlükbilimsel `ComputeTapBranchHash` ile çok-yapraklı MAST ağaçlarına genelleştirilen yapıyı) Algoritma 3'te biçimselleştirildiği şekilde inşa eder:

```
Algoritma 3: MESCAL'den Taproot MAST Derlemesi (compilemescaltotaproot)
Girdi : MESCAL şartnamesi JSON dizesi jsonStr (tek-yapraklı RPC; L_1..L_k yaprakları için özyinelemeli genellenir),
        32 baytlık x-only dahili açık anahtar onaltılığı internalPubKey
Çıktı : { address (Bech32m), scriptPubKey (OP_1 <Q_x>), leafScript, controlBlock }

1.  Tek-yapraklı compilemescaltotaproot RPC için (veya her yaprak j in {1..k} için):
      S_j <- CMescal::Compile(jsonStr_j, err, TAPSCRIPT)   // BIP-342 OP_CHECKSIGADD + Algoritma 1 sınırları
      1 <= |S_j| <= MAX_SCRIPT_ELEMENT_SIZE (520) ve OP_CHECKMULTISIG{,VERIFY} olmadığını doğrula
      h_j <- TaggedHash("TapLeaf", 0xc0 || CompactSize(|S_j|) || S_j)
2.  Yaprak/Merkle kökü M'yi hesapla (compilemescaltotaproot tek yaprakta M = h_1; k > 1 için ikili Merkle ağacı):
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
7.  Bech32m adresini, scriptPubKey hex değerini, derlenmiş leafScript S_1 hex değerini
    ve 33 baytlık controlBlock (0xc0 | parityBit) || P_x (k > 1 iken Merkle kanıt kardeşleri dahil) döndür.
```

### 4.3 `SIGVERSION_TAPSCRIPT` Doğrulaması, Çift İmza Desteği ve Doğrulama Ağırlığı Bütçesi

Bir `TX_WITNESS_V1_TAPROOT` çıktısı **anahtar yolu** (*key path*) üzerinden harcandığında `scriptWitness`, doğrudan çıktı anahtarı $Q_x$'e karşı doğrulanan tek bir `64` baytlık (veya açık sighash son ekiyle `65` baytlık) BIP-340 Schnorr imzası sağlar (zincire sıfır betik baytı açığa çıkar). **Betik yolu** (*script path*) üzerinden harcandığında ise `VerifyWitnessProgram`, BIP-341 kontrol bloğu üyelik kanıtını $Q_x$'e karşı doğruladıktan sonra `ExecuteWitnessScript` ile `SIGVERSION_TAPSCRIPT` (BIP-342) kipine geçer ve `scriptSig` kesin boş olmak zorundadır (`SCRIPT_ERR_WITNESS_MALLEATED`).

KristaTech'in `SIGVERSION_TAPSCRIPT` uygulaması (`src/script/interpreter.cpp`, `src/script/sigcache.cpp`), Tablo 3'teki protokol parametreleriyle birlikte dört konsensüs mekanizmasını zorunlu kılar:

1. **Katı Bağlam Ayrımlı Çift İmza Kriptografik Desteği:** Yerel Tapscript işlemleri ortak doğrulama önbelleğinde eski ECDSA girdileriyle özet çakışmalarını önlemek için açık `'S'` alan baytıyla `SignatureCache` üzerinden doğrulanan `32` baytlık x-only BIP-340 Schnorr anahtarları kullanırken, `SIGVERSION_TAPSCRIPT` içindeki `EvalScript`, MESCAL yapraklarında `33`/`65` baytlık ECDSA açık anahtarları bulunduğunda bunları katı BIP-341 Tapscript sighash (`SignatureHashTaproot` — tüm girdi tutarlarını, `scriptPubKey`'leri, `tapleaf` özetini, `key_version = 0x00` ve `codesep_pos` alanlarını taahhüt eder) ile doğrular; böylece mevcut secp256k1 ECDSA MESCAL sözleşmeleri anahtar rotasyonu gerektirmeden Taproot yapraklarına doğrudan sarılabilir.
2. **`OP_CHECKMULTISIG` Yerine `OP_CHECKSIGADD` (`0xba`) Kullanımı:** BIP-342 uyarınca eski `OP_CHECKMULTISIG` ve `OP_CHECKMULTISIGVERIFY` **`SIGVERSION_TAPSCRIPT` içinde devre dışıdır** (`SCRIPT_ERR_TAPSCRIPT_CHECKMULTISIG`); bunun yerine Tapscript, `(sig, n, pubkey)` öğelerini çekip geçerli boş olmayan imzada `n + 1`, boş imzada `n` iten (ve herhangi bir boş olmayan geçersiz imzada `NULLFAIL` uygulayan) `OP_CHECKSIGADD` (`0xba`) kodunu sunar.
3. **Tanık-Orantılı Doğrulama Ağırlığı Bütçesi:** `SIGVERSION_TAPSCRIPT` içinde eski `MAX_OPS_PER_SCRIPT` ve küresel sigop sınırlarının yerini, KristaTech'in `VerifyWitnessProgram` uygulamasında `nValidationWeightBudget = 50 + (int64_t)::GetSerializeSize(witness.stack, SER_NETWORK, PROTOCOL_VERSION)` olarak başlatılan ve `OP_CHECKSIG`, `OP_CHECKSIGVERIFY` ile `OP_CHECKSIGADD` üzerinde değerlendirilen her boş olmayan imza için `50` ağırlık birimi düşen BIP-342 doğrulama ağırlığı bütçesi alır. Bütçenin aşılması (`nValidationWeightBudget < 0`) betik doğrulamayı derhâl başarısız kılar (`SCRIPT_ERR_TAPSCRIPT_VALIDATION_WEIGHT`).
4. **Zorunlu `NULLFAIL` Bozulmazlığı:** Doğrulamadan geçemeyen herhangi bir boş olmayan imza, `false` döndürmek yerine betik yürütmesini tamamen durdurarak (`SCRIPT_ERR_SIG_NULLFAIL`) başarısız çoklu dal denemelerinde üçüncü taraf imza bit-çevirme bozulmalarını (*malleability*) engeller.

**Tablo 3.** *KristaTech `v2.6.0.0` (`PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`) Taproot, Tapscript ve Konsensüs Doğrulama Parametreleri.*

| Konsensüs Parametresi / Mekanizma | Kesin Sabit / Davranış | Kaynak Konumu / Standart | Güvenlik Rolü |
| :--- | :--- | :--- | :--- |
| **Zorunlu Betik Bayrakları** | `P2SH \| DERSIG \| WITNESS \| NULLDUMMY \| TAPROOT \| TAPROOT_BIP341 \| CHECKTEMPLATEVERIFY` | `src/script/standard.h`, `src/script/interpreter.cpp` | Blok `1`'den (`BASE_NETWORK`) itibaren Yerel SegWit Taproot, `SIGVERSION_TAPSCRIPT`, `NULLDUMMY`, `OP_CHECKTEMPLATEVERIFY` (`0xb3`) ve katı DER dayatır |
| **Devre Dışı VM İşlem Kodları** | `OP_MLOAD`–`OP_UPDATE_STATUS`, `OP_MUL`, `OP_DIV`, `OP_MOD`, `OP_LSHIFT`, `OP_RSHIFT`, `OP_CAT`–`OP_2DIV` | `src/script/interpreter.cpp` | `SCRIPT_ERR_DISABLED_OPCODE`; durumsuz UTXO determinizmini güvenceler |
| **Bech32 / Bech32m Kodlaması** | `BECH32` (`1`) / `BECH32M` (`0x2bc830a3`); HRP'ler `kt` / `tk` / `ktrt` | `src/bech32.cpp`, BIP-173, BIP-350 | SegWit v0 (`kt1q...`) ve P2TR v1 (`kt1p...`) adreslerinde en fazla 4 karakter değişim hatasını yakalar |
| **Tapscript Yaprak Sürümü** | `0xc0` (`TAPROOT_LEAF_TAPSCRIPT`) | `src/script/interpreter.cpp`, BIP-341 | TapLeaf özeti alan ayrımı (`TaggedHash("TapLeaf", ...)`) |
| **SigCache Schnorr İzolasyonu** | Önbellek demetinde açık `'S'` alan etiketi | `src/script/sigcache.cpp` | ECDSA ve BIP-340 Schnorr önbellek girdilerinin çakışmasını önler |
| **Tapscript Doğrulama Bütçesi** | `nValidationWeightBudget = 50 + ::GetSerializeSize(witness.stack, SER_NETWORK, PROTOCOL_VERSION)`, boş olmayan imza başı `50` | `src/script/interpreter.cpp`, BIP-342 | İmza doğrulama CPU maliyetini serileştirilmiş tanık baytında kesin doğrusal sınırlar |
| **Tapscript Çoklu İmza İlkeli** | `OP_CHECKSIGADD = 0xba` (`OP_CHECKMULTISIG` sonucu `SCRIPT_ERR_TAPSCRIPT_CHECKMULTISIG`) | `src/script/script.h`, `src/script/interpreter.cpp`, BIP-342 | Sahte yığın öğesi olmaksızın toplu doğrulanabilir eşik imzalamayı sağlar |
| **İşlem / Betik Sınırları** | `MAX_SCRIPT_SIZE = 10,000`, `MAX_OPS_PER_SCRIPT = 201`, `MAX_SCRIPT_ELEMENT_SIZE = 520`, `MAX_STANDARD_BARE_MESCAL_SIZE = 1,650`, `MAX_STANDARD_BARE_MESCAL_SIGOPS = 15`, `MAX_P2SH_SIGOPS = 15`, `MAX_STANDARD_TX_WEIGHT = 600,000` | `src/script/script.h`, `src/script/standard.h`, `src/policy/policy.h` | Ayrıştırıcı, yığın, tanık-ağırlığı, yalın MESCAL ve eski sigop kaynak tükenmesini önler |

**Teorem 4 (Sözlükbilimsel MAST Taahhütlerinin Öngörüntü Direnci ve Tanık Bağlama Sağlamlığı).** *SHA-256'nın çakışma dirençli olduğu ve $n$ asal mertebeli `secp256k1` grubunda ayrık logaritmanın zor olduğu varsayılsın. Algoritma 3 aracılığıyla dahili $P$ anahtarı ve MAST kökü $M$'den türetilen bir Bech32m `OP_1 <Q_x>` çıktısı için: (i) saldırgan, SHA-256 çakışma direncini veya ayrık logaritma varsayımını kırmadan aynı $(P, M)$ taahhüdüne karşı doğrulanan iki farklı geçerli MESCAL yaprak betiği $S \ne S'$ ya da farklı kontrol blokları üretemez; ve (ii) kardeş dal özetlerinin `ComputeTapBranchHash(a, b) = TaggedHash("TapBranch", min(a, b) || max(a, b))` ile sıralanması dağıtık doğrulayıcılar arasında sol/sağ kardeş yer değişimi belirsizliğini ortadan kaldırır.*

*İspat Taslağı.* (i) Saldırganın aynı bükülmüş çıktı anahtarını $Q_x = x(P + tG) = x(P' + t'G)$ veren bir kontrol bloğu $(c', P', \pi')$ eşliğinde $S' \ne S$ ürettiğini varsayalım. BIP-341 altında $P' \neq P$ durumu $P' - P = (t - t')G$ ($t = H_{\text{TapTweak}}(P \parallel M)$, $t' = H_{\text{TapTweak}}(P' \parallel M')$ — ayrık logaritma veya özet seçili tuzak kapı kırımı) gerektirir; ya da $P' = P$ ise $t' \equiv t \pmod n$ olur ve bu da `TapTweak`, `TapBranch` veya uzunluk ön ekli `TapLeaf` (`0xc0 || CompactSize(|S|) || S`) katmanında çakışma zorlar. CompactSize çerçevelemesi $S$ ile $S'$ arasındaki uzunluk uzatma belirsizliğini önler. (ii) Sözlükbilimsel sıralama $\texttt{ComputeTapBranchHash}(a, b) = \texttt{ComputeTapBranchHash}(b, a)$ eşitliğini garanti ettiğinden, kontrol blokları yalnızca kök yolu üzerindeki sırasız kardeş özetlerini kodlayarak kanıt boyutunu $32 \cdot \lceil \log_2 k \rceil$ bayta indirir ve düğümler arası serileştirme ayrışmalarını önler. $\blacksquare$

**Teorem 5 (Doğrulama Ağırlığı Doğrusal Üst Sınırı ve `NULLFAIL` Bozulmazlığı).** *`SIGVERSION_TAPSCRIPT` altında herhangi bir Tapscript yaprağının yürütülmesi sırasında `OP_CHECKSIG`, `OP_CHECKSIGVERIFY` ve `OP_CHECKSIGADD` boyunca yürütülen boş olmayan kriptografik imza kontrollerinin toplam sayısı hiçbir zaman $\lfloor (50 + \lvert\text{witness}\rvert_{\text{ser}}) / 50 \rfloor$ değerini aşamaz; ayrıca geçerli bir betiği sağlayan hiçbir tanıktaki boş olmayan imza, alternatif bir geçerli tanık üretmek üzere geçersiz bir boş olmayan bayt dizisiyle değiştirilemez.*

*İspat Taslağı.* `VerifyWitnessProgram` içindeki inşa gereği `nValidationWeightBudget` $50 + \lvert\text{witness}\rvert_{\text{ser}}$ (`GetSerializeSize(witness.stack, SER_NETWORK, PROTOCOL_VERSION)`) değerinden başlar ve `OP_CHECKSIG`, `OP_CHECKSIGVERIFY` veya `OP_CHECKSIGADD` içinde boş olmayan bir imza argümanı imza doğrulamasına her ulaştığında tam olarak $50$ azalır; `nValidationWeightBudget < 0` olursa `EvalScript` derhâl başarısız sayılır (`SCRIPT_ERR_TAPSCRIPT_VALIDATION_WEIGHT`). Dolayısıyla $50 \cdot N_{\text{sig}} \le 50 + \lvert\text{witness}\rvert_{\text{ser}}$ olur ve maliyetli eliptik eğri doğrulamalarını sağlanan tanık yükü baytlarıyla kesin doğrusal olarak sınırlar. Dahası `SIGVERSION_TAPSCRIPT` içinde `NULLFAIL` koşulsuz etkin olduğundan, doğrulamayı geçemeyen boş olmayan bir imza yığına `OP_FALSE` itmek yerine betik yürütmesinin tamamını iptal eder ve imza geçerlilik bayraklarını sınayan koşullu dallarda üçüncü taraf tanık mutasyonunu imkânsız kılar. $\blacksquare$

### 4.4 Konsolide 3-Epoklu `Consensus::UpgradeIndex` Durum Makinesi (`v2.6.0.0`)

MESCAL zaman kilitleri (`BIP65` CLTV), Taproot doğrulaması, madenci kayıt betikleri (`coin-lock-miner`, `pow-miner`) ve PoS coinstake ayrımı doğrudan ağ yükseltme kapılarına bağlı olduğundan KristaTech `v2.6.0.0` (`PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`, KTIP-0016 [16]), parçalı eski yükseltme bayraklarını deterministik **3 epoklu `Consensus::UpgradeIndex` durum makinesiyle** (`src/consensus/params.h`, `src/consensus/upgrades.cpp`, `src/chainparams.cpp`) değiştirir ve **sıfır zincir sıfırlaması** sağlar (`Genesis hash`, `pszTimestamp`, `pchMessageStart` ve `strTreasuryPubKey` kesinlikle değişmez).

Yapılandırılmış aktivasyon yüksekliği $h_\iota \in \mathbb{Z}_{\ge 0} \cup \{-1\}$ (`ALWAYS_ACTIVE = 0`, `NO_ACTIVATION_HEIGHT = -1`) olan herhangi bir yükseltme indeksi $\iota \in \mathcal{I} = \{\texttt{BASE\_NETWORK}, \texttt{UPGRADE\_MODELD}, \texttt{UPGRADE\_TESTDUMMY}\}$ ve blok yüksekliği $H \ge 0$ için `NetworkUpgradeState`, deterministik geçiş fonksiyonunu tanımlar:

$$\mathcal{S}_{\text{up}}(H, \iota) = \begin{cases} \texttt{UPGRADE\_DISABLED}, & \text{if } h_\iota = -1, \\ \texttt{UPGRADE\_ACTIVE}, & \text{if } h_\iota \ge 0 \land H \ge h_\iota, \\ \texttt{UPGRADE\_PENDING}, & \text{if } h_\iota \ge 0 \land H < h_\iota. \end{cases}$$

Buna ek olarak, 1-blok gecikmeli `"KTLQ"` LLMQ yeter sayı makbuzları (`IsLlmqReceiptRequired`), $H$ bloğunu türetilmiş gecikme-1 yüklemi altında $H-1$ bloğunun yeter sayı imzasına bağlar:

$$\text{Active}_{\text{KTLQ}}(H) \iff \text{IsModelDActive}(H - 1) \land \big(|\mathcal{M}_{H-2}| \ge 5\big) \land \big(\text{RegTest} \lor (H - 1) > h_{\text{enforce}}\big)$$

buna göre `IsLlmqReceiptRequired`, $|\mathcal{M}_{H-2}| \ge 5$ olduğunda `IsModelDActive(nHeight - 1)` üzerinden Testnet/Regtest'te **`201+`** ($h_{\text{enforce}} = 0$), Mainnet'te ise **`202+`** (`nPrevHeight >` $h_{\text{enforce}} = \texttt{nAdamQuorumEnforcementHeight} = 200$) yüksekliğinde gecikme-1 `"KTLQ"` zorunluluğunu devreye alır; ayrıca `nTreasuryGovernanceStartHeight = 200` (`Regtest`'te `100`) geçerlidir. Tablo 4 tam 3-epoklu yapıyı özetlemektedir.

**Tablo 4.** *KristaTech `v2.6.0.0` (`PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) İçindeki Konsolide 3-Epoklu `Consensus::UpgradeIndex` Durum Makinesi.*

| `UpgradeIndex` Enum | `"strName"` | Aktivasyon Yüksekliği (`MN` / `TN` / `RT`) | Birleştirilmiş Konsensüs ve Betik Kuralları |
| :--- | :--- | :--- | :--- |
| **`BASE_NETWORK`** | `"Base"` | `ALWAYS_ACTIVE = 0` (`nHeight >= 1` kuralları) | Temel ağ + kalıcı Blok-1 kuralları: Yerel SegWit/Taproot (BIP-141/143/144/173/341/350, `NODE_WITNESS`, `wtxid` kompakt bloklar), `MANDATORY_SCRIPT_VERIFY_FLAGS` altında `OP_CHECKTEMPLATEVERIFY` (`0xb3`) ve `NULLDUMMY`, yalın MESCAL sınırları (`1.650 B / 15 sigop`), UTXO Hijyeni (`OP_RETURN <"KTBRN">` sıfır-UTXO yakım, `240`-blok epok Temel Hazinesi), Uyarlanabilir Kayıt PoW (`HashX11KVS` Mainnet `15–19` bit / Testnet `12–16` bit / Regtest `8–12` bit, `20` blok tazelik, `240` blok kira, `150` tavan, `16` bellek havuzu kuyruğu, blok başı `1`), `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP` kayıt sabitlemesi, KTDIP3 Deterministik Masternode'lar (`protx`, BLS12-381) ve KTIP-0015 `rewarddb` (`4,20000000 KRISTA` Dönem 0 eşiği). |
| **`UPGRADE_MODELD`** | `"ModelD"` | `200` (`MN` / `TN` / `RT`) | Blok-200 Birleşik Hibrit Geçiş Epoku (`nVersion = 12`): PoS/PoL `v12`, `BIP65` CLTV, Time Protocol v2 (`15s` dilimler), P2PKH blok imzaları, Stake Min Depth v2 (Mainnet `600` onay + prevout derinliği $\to$ `#602+` canlı PoS; Testnet `30`; Regtest `2`), Best-Kernel blok seçimi (`800 ms` grace / `2500 ms` çözüm ihalesi), `10` koltuklu MN-dışı ADAM/PoMBL işbirlikçi madencilik, PoBLS koordinatör devri (`45s -> 60s -> 120s`) ve KTIP-0016 Model D (`45/35/20`, `M < 25` erken-MN LLMQ ramp-in ile) ekonomisi (`nAdamQuorumEnforcementHeight = 200`, `nTreasuryGovernanceStartHeight = 200`). Gecikme-1 `"KTLQ"` makbuzları Mainnet `202+` (Testnet/Regtest `201+`) yüksekliğinde otomatik devreye girer. |
| **`UPGRADE_TESTDUMMY`** | `"Test_dummy"` | `NO_ACTIVATION_HEIGHT = -1` | Standart test/yükseltme çerçevesi yer tutucusu (canlı ağlarda `UPGRADE_DISABLED`). |

> *Tarihsel Evrim Notu:* `v2.3.1.0` öncesi sürümler bu kuralları `22` `UpgradeIndex` girdisine bölmekteydi (`7` tarihsel olarak her zaman aktif kapı `UPGRADE_HARDENING_V1..V4`, `UPGRADE_ADAM_V2`, `UPGRADE_DIP3`, `UPGRADE_FAIRNESS` ile `UPGRADE_SEGWIT`, `UPGRADE_UTXO_HYGIENE`, `UPGRADE_ADAPTIVE_POW`, `UPGRADE_REWARD_LEDGER`, `UPGRADE_LLMQ_RECEIPT`, `UPGRADE_POS`, `UPGRADE_BIP65`, `UPGRADE_TIME_PROTOCOL_V2`, `UPGRADE_P2PKH_BLOCK_SIGNATURES`, `UPGRADE_STAKE_MIN_DEPTH_V2`, `UPGRADE_ADAM` ve `UPGRADE_POMBL` dâhil `15` ara epok). Kaldırılan bu `19` eski bayrağın tamamı `v2.6.0.0` sürümünde de `Consensus::UpgradeIndex` dışındadır; sıfır zincir sıfırlamasıyla kalıcı olarak `BASE_NETWORK` ve `UPGRADE_MODELD` altında birleştirilmiştir. Ek olarak `UPGRADE_MODELD` içinde yükseklik kapılı iki ana ağ dayanıklılık kilometre taşı çalışır: `nAdamEmergencyLivenessHeight = 12165` (Testnet/Regtest `1`; `EMERGENCY_LIVENESS_TIMEOUT_SECS = 300`, `GetAdamEffectiveThreshold` eşiğini `3` altından `0`'a `300s -> 2`, `360s -> 1`, `420s+ -> 0` gevşetir) ve `nAdamQuorumResilienceHeight = 16600` (Testnet/Regtest `1`; epok içi LLMQ devir yedeği ile pasif/PoSe-yasaklı MN sahip anahtarlarının ADAM madenci havuzundan dışlanması).

---

## 5. Kriptografik Saklama Ayrımı (`SEC-13`), KTIP-0016 3 Katmanlı Rol Mimarisi ve Ekonomik Dengeler

### 5.1 Yalnızca İzleme Saklama İzolasyonu (`SEC-13`) ve Yerel PoS/PoL Stake Etme Ayrımı

Standart tek anahtarlı Pay-to-Public-Key-Hash (`TX_PUBKEYHASH`) veya deterministik CheckLockTimeVerify (`TX_CLTV_TIMELOCK`) çıktılarından farklı olarak, keyfi `TX_MESCAL_CONTRACT` betikleri ve SegWit v1 `TX_WITNESS_V1_TAPROOT` çıktıları cüzdanın bilmediği üçüncü taraf zaman kilitleri, gizli öngörüntü değerleri, çok taraflı ortak imzacılar veya karmaşık koşullu yüklemler içerebilir. Bu tür çıktıları varsayılan cüzdan anahtar yönetimi yordamları tarafından koşulsuz harcanabilir saymak asimetrik bir zafiyet doğurur: bir saldırgan, cüzdan bakiyesinde görünüp blok üretimi sırasında coinstake imzalamada başarısız olan ya da otomatik para seçimini geçersiz blok inşasına sürükleyen kovenant UTXO'larıyla bir PoS doğrulayıcısına toz saldırısı (*dusting*) düzenleyebilir.

KristaTech bunu `src/script/standard.cpp` ve `src/script/ismine.cpp` içindeki **`SEC-13`** kuralıyla önler:
- `ExtractDestinations`, otomatik cüzdan sahipliği sezgilerini değerlendirirken özel `TX_MESCAL_CONTRACT` betikleri (ve `TX_NULL_DATA` / eski `TX_CONTRACT_*` türleri) için hedef çıkarımını açıkça reddeder (`false`); `ExtractDestination` ise `TX_WITNESS_V1_TAPROOT` çıktılarını yalnızca Bech32m gösterimi (`WitnessV1Taproot`) için çözer.
- `IsMine` (`src/script/ismine.cpp`), `TX_WITNESS_V1_TAPROOT` çıktılarını koşulsuz olarak `ISMINE_WATCH_ONLY` sınıfına **ayırmaz**: Faz 4.2 (BIP-86 Taproot harcanabilirliği) itibarıyla `keystore.GetTaprootSpendInfo(qXOnly, tapInfo)` sahip olunan bir dahili anahtarla (`!tapInfo.internalKeyID.IsNull() && keystore.HaveKey(tapInfo.internalKeyID)`) veya harcanabilir herhangi bir Tapscript yaprağıyla (`IsMine(keystore, leafKv.second.first) & ISMINE_SPENDABLE`) eşleştiğinde `IsMine` doğrudan **`ISMINE_SPENDABLE`** döndürür. **`ISMINE_WATCH_ONLY`** geri dönüşü **yalnızca** tanınmayan/salt-izleme Taproot çıktılarında (`TaprootSpendInfo` olmaksızın aday sıkıştırılmış x-only anahtarın `HaveKey` ile eşleşmesi) veya ham `HaveCScript(tapScriptID)` eşleşmelerinde uygulanır. Kayıtlı genel `TX_MESCAL_CONTRACT` betikleri (`HaveCScript(mescalScriptID)`) ise kesin biçimde **`ISMINE_WATCH_ONLY`** olarak etiketlenmeye devam eder (yalnızca anahtar deposunun sahip olduğu tek anahtarlı `<pk(33/65B)> OP_CHECKSIGVERIFY OP_1` çıktılarına `ISMINE_SPENDABLE` tanınır).
- Otomatik Proof-of-Stake coinstake seçimi (`Staker` / `CreateCoinStake`, Mainnet'te `UPGRADE_MODELD` sonrası `nStakeMinDepthV2 = 600` onay ve prevout derinliği olgunlaştığında `#602+` blokta canlı; Testnet `30`, Regtest `2`; `800 ms` grace ve `2500 ms` çözüm ihalesi pencereli Best-Kernel blok seçimi ile yönetilir), yalnızca standart harcanabilir `ISMINE_SPENDABLE` anahtar sahipliğindeki UTXO'ları ve kanonik zaman kilidi sınırlarını ($0 < \texttt{lockTime} < 500{,}000{,}000$ blok yüksekliği kilidi) sağlayan kanonik **`TX_CLTV_TIMELOCK`** çıktılarını canlı öz-yenilemeli Proof-of-Lock (**PoL `1x–3x`**) üzerinden kabul eder; yalnızca izlenen MESCAL ve tanınmayan Taproot kovenantlarını gözetimsiz otomatik blok üretiminden dışlarken `tx[1]` coinstake içindeki KTIP-0015 `rewarddb` ödemeleri yanında `IsValidPoLSelfRenewal` CLTV değişmezliğini korur.

**Teorem 6 (`SEC-13` ve BIP-86 Taproot Harcanabilirliği Altında Saklama Karışmazlığı ve PoS Stake Kaçırma Bağışıklığı).** *KristaTech `SEC-13` cüzdan kuralları (`src/script/ismine.cpp`, `src/script/standard.cpp`) altında, özel bir `TX_MESCAL_CONTRACT` betiğini veya tanınmayan/salt-izleme bir `TX_WITNESS_V1_TAPROOT` çıktısını hedefleyen hiçbir üçüncü taraf işlemi düğümün `ISMINE_SPENDABLE` bakiyesini şişiremez ya da PoS coinstake motorunu harcanamaz/geçersiz bir blok coinstake'i üretmeye yönlendiremez; yalnızca `keystore.GetTaprootSpendInfo(qXOnly, tapInfo)` ile (sahip olunan `internalKeyID` veya harcanabilir Tapscript yaprağı üzerinden) açıkça harcanabilirliği doğrulanan `TX_WITNESS_V1_TAPROOT` çıktıları `ISMINE_SPENDABLE` sayılırken kanonik `TX_CLTV_TIMELOCK` stake'leri (`0 < lockTime < 500,000,000`) kesintisiz `1x–3x` PoL öz-yenileme uygunluğunu korur.*

*İspat Taslağı.* Otomatik PoS girdi toplayıcısı yalnızca `ISMINE_SPENDABLE` olarak sınıflandırılmış UTXO'ları (standart anahtar kontrollü çıktılar, `internalKeyID` veya harcanabilir Tapscript yaprağı üzerinden `GetTaprootSpendInfo` ile doğrulanmış Taproot çıktıları ya da tek iç P2PK/P2PKH hedefi `IsMine == ISMINE_SPENDABLE` ve $0 < \tau < 500{,}000{,}000$ koşulunu sağlayan kanonik `TX_CLTV_TIMELOCK` çıktıları) sorgular. `IsMine` (`src/script/ismine.cpp`), genel `HaveCScript` `TX_MESCAL_CONTRACT` kovenantlarını ve eşleşen `GetTaprootSpendInfo` kaydından yoksun tüm `TX_WITNESS_V1_TAPROOT` çıktılarını (yalnızca aday sıkıştırılmış x-only anahtar veya ham `HaveCScript(tapScriptID)` ile eşleşenleri) kesin olarak `ISMINE_WATCH_ONLY` sınıfına ayırdığından (ve `ExtractDestinations` `TX_MESCAL_CONTRACT` betiklerini reddettiğinden), hasmane bir kovenant çıktısı hiçbir zaman otomatik bakiye toplamına veya `CreateCoinStake` işlemine girmez; sahte bakiye yanıltmacası ve geçersiz coinstake üretimi engellenirken cüzdanın sahip olduğu BIP-86/Tapscript harcamaları açık Taproot/MESCAL PSBT veya RPC imzalama akışlarıyla birlikte sorunsuz kullanılabilir. $\blacksquare$

### 5.2 KTIP-0016 3 Katmanlı Rol Ayrımı (`0 -> 250 -> 4.200 KRISTA`) ve MESCAL Kayıt İlkelleri

`v2.6.0.0` sürümünde KTIP-0016 [16], ağ katılımını `SelectAdamNodes` (`src/adam/adam_election.cpp`), `CheckTransaction` (`src/consensus/tx_verify.cpp`), `src/main.cpp` ve `CMescal` (`src/script/mescal.cpp`) katmanlarında zorunlu kılınan **üç kesin ayrık katmana (`0 -> 250 -> 4.200 KRISTA`)** ayırır:

1. **Katman 1 — KTDIP3 Deterministik Masternode'lar (`4.200 KRISTA`, `vAdamMiners` Dışında):** Aktif Masternode'lar (`evodb` içindeki `CDeterministicMNManager` tarafından sağlanan `masternodeKeys`), `SelectAdamNodes` içinde `minerPool`'dan **kesin olarak çıkarılır** ve hiçbir zaman ADAM madenci komitesi (`block.vAdamMiners`) veya yedek madenci listesinde yer almaz. Bunun yerine Masternode'lar münhasıran şu görevleri icra eder:
   - Dinamik `5 -> 9 -> 11 -> 15` BFT BLS12-381 LLMQ imzalama ($\lfloor 2N_Q/3 \rfloor + 1$: `4/5`, `7/9`, `8/11`, `11/15`), Mainnet `202+` / Testnet-Regtest `201+` bloklarında gecikme-1 `"KTLQ"` makbuzları üretme (`%35` taban net imzacı havuzu; `M < 25` erken-MN döneminde $\max(1, \min(M, 25))/25$ oranında doğrusal ölçeklenir);
   - Deterministik Pasif Masternode seçimi (`GetModelDPassiveMasternodePayee` ile `%10` net havuz; KTIP-0013 güvene dayalı olmayan paylaşımlı masternode `0xfffffffd` bölüşümlerini `OP_CHECKTEMPLATEVERIFY` ile destekler); ve
   - PoBLS Koordinatörlüğü: Birincil Koordinatör, olgunlaşmış Aktif MN'ler (`ADAM_VRF_KEY_MATURITY = 100`) üzerinden $\text{SHA256D}(\text{adamSeed} \parallel \texttt{"ADAM\_MN\_COORD\_V6"})$ ile tekdüze seçilir; `>= 2` Aktif MN bulunduğunda `45s` (`ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS`) sonrasında Aktif MN'ler üzerinden XOR sıralı yedek aday listesi `GetAdamFallbackCoordinatorCandidates` işletilir (`%3` PoS Koordinatör payı; MN-dışı madencilere yalnızca `0` veya `< 2` Aktif MN bulunan soğuk başlangıçta başvurulur). Önyükleme sırasında `< 5` MN varsa `ElectQuorumMembers` (`src/llmq.cpp`) önce tüm gerçek MN'leri alır ve yedek Coin-Lock yeter sayı koltuklarını `LLMQ_FALLBACK_COIN_LOCK_CAP = 2` ile sınırlar.
2. **Katman 2 — `coin-lock-miner` (`250 KRISTA` CLTV, `5` Ayrılmış Komite Koltuğu):** Teminatlı MN-dışı madenci taahhütlerini (`MINER_REGISTRATION_LOCK_AMOUNT = 250 * COIN`) modeller; `ADAM_COIN_LOCK_MIN_INPUT_DEPTH = 100` onaylı girdiler, işlem başına en fazla `1` çıktı ve blok başına `ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1` işlem, `2.880+` blok kilit süresi (Model D sonrası Testnet/Regtest'te `100`) ve `ADAM_MODELD_COIN_LOCK_TRACK_QUOTA = 5` ayrılmış koltuk (`%17,5` taban net havuz + ramp-in yarısı) kurallarıyla şu tam 9 belirteçlik MESCAL şablonunu kullanır:
   $$\langle pk_{33} \rangle \;\texttt{OP\_DROP}\; \langle \tau \rangle \;\texttt{OP\_CHECKLOCKTIMEVERIFY}\; \texttt{OP\_DROP}\; \texttt{OP\_DUP}\; \texttt{OP\_HASH160}\; \langle h_{20} \rangle \;\texttt{OP\_EQUALVERIFY}\; \texttt{OP\_CHECKSIG}$$
3. **Katman 3 — `pow-miner` Ücretsiz Katılım (`0 KRISTA` Uyarlanabilir `HashX11KVS`, `5` Kalıcı İzinsiz Koltuk):** `IsZeroCoinPoWTransaction` (tekil `0x01:0` gözcü girdisi, `nValue = 0`, konsensüste `4` bayt nonce), uyarlanabilir `HashX11KVS` zorluğu (Mainnet `15–19` bit / Testnet `12–16` bit / Regtest `8–12` bit), `20` blokluk tazelik penceresi (`ADAM_ZEROCOIN_CHALLENGE_WINDOW_V3 = 20`), `240` blokluk kira (Model D sonrası Testnet/Regtest `50`), `150` aktif havuz tavanı (`MAX_MEMPOOL_ZEROCOIN_REGS = 16` bellek havuzu kuyruğu, blok başına konsensüs sınırı `1` — `"bad-blk-too-many-zerocoin-pow"`), Blok `1`'den itibaren daima açık katılım ve `ADAM_MODELD_FREE_TRACK_QUOTA = 5` koltuk (`%17,5` taban net havuz + ramp-in yarısı) ile şu 12 belirteçlik MESCAL şablonunu kullanır:
   $$\langle \text{nonce}_{1..520} \rangle \;\langle \text{challenge}_{32} \rangle \;\langle pk_{33} \rangle \;\texttt{OP\_DROP}\; \texttt{OP\_DROP}\; \texttt{OP\_DROP}\; \langle \tau \rangle \;\texttt{OP\_CHECKLOCKTIMEVERIFY}\; \texttt{OP\_DROP}\; \texttt{OP\_DUP}\; \texttt{OP\_HASH160}\; \langle h_{20} \rangle \;\texttt{OP\_EQUALVERIFY}\; \texttt{OP\_CHECKSIG}$$

Kalıcı **`BASE_NETWORK`** kuralları (`nHeight >= 1`; tarihsel olarak `v2.0.0.1` / `71001`'de V4 sertleştirmesiyle eklenmiştir) kapsamında zincir üstündeki her `coin-lock-miner` ve `pow-miner` kayıt çıktısı doğrulayıcının BLS kimliğini ve Sahiplik Kanıtını başına eklemek ZORUNDADIR:
$$\langle \text{blsPubKey}_{48} \rangle \;\langle \text{blsPoP}_{96} \rangle \;\texttt{OP\_2DROP} \;\parallel\; \text{Script}_{\text{MESCAL\_Miner}}$$
bu kural `CheckRegistrationBlsBinding` (`bad-txns-minerreg-missing-bls`, `bad-txns-minerreg-bls-pop`, `bad-txns-minerreg-dup-bls`) ve `VerifyAdamOrDip3Signature` tarafından dayatılırken, `CMescal::Compile` çalıştırılmayan dallara sahte kayıt gizlenmesini önlemek için `if-condition` `expressions` içinde `pow-miner` kullanımını yasaklar. **`10` koltuklu ADAM madenci komitesi** (`ADAM_MODELD_MINERS_COUNT = 10`), `5` Coin-Lock + `5` Ücretsiz Katılım koltuğunu `10` koltuğa kadar **çift yönlü taşmayla** doldurur (`ElectDualTrackValidators`); komite imza eşiği Mainnet ve Regtest'te `nAdamThresholdModelD = 5` (Testnet `3`) olup `120s` sonrası her `60s`'de `1` gevşeyerek `ADAM_MODELD_MIN_RELAXED_THRESHOLD = 3` tabanına iner ve `nAdamEmergencyLivenessHeight = 12165` Mainnet (`1` Testnet/Regtest) itibarıyla `EMERGENCY_LIVENESS_TIMEOUT_SECS = 300` sonrasında `GetAdamEffectiveThreshold` (`src/consensus/params.h`) aracılığıyla `0`'a kadar gevşerken (`300s -> 2`, `360s -> 1`, `420s+ -> 0`) etkin MN Koordinatörü mevcut olduğu sürece `SelectAdamNodes` `< 3` (`0`'a kadar) MN-dışı madenciye izin verir ve `17` algoritmalı `3` permütasyonlu (`4.080` V12 permütasyon) ADAM bulmacalarını çözer.

**`10 KRISTA` Fonlu `PoW-Lock` Katmanının Kaldırılması ve Koşulsuz Reddi:** KTIP-0016 (`v2.6.0.0`) kapsamında ara katman olan `10 KRISTA` Fonlu `PoW-Lock` kalıcı olarak kaldırılmıştır. `MatchPoWLockRegistration` **münhasıran `0 KRISTA` Ücretsiz Katılım (`IsZeroCoinPoWTransaction`)** çıktıları için korunur; sıfır-dışı herhangi bir `MatchPoWLockRegistration` çıktısı (`!IsZeroCoinPoWTransaction(tx) || txout.nValue > 0`) `CheckTransaction` (`src/consensus/tx_verify.cpp`), `AcceptToMemoryPoolWorker`, `CheckBlock` ve `ConnectBlock` (`src/main.cpp`) katmanlarında **`"bad-txns-powlock-deprecated"`** ile koşulsuz reddedilir, `ExtractBlockMinerRegEntries` içinde yok sayılır ve `CreateNewBlock`, `AutoRegisterMiner`, RPC ile Qt arayüzünden tamamen çıkarılmıştır.

### 5.3 KTIP-0016 Model D (`45 / 35 / 20`), Erken-MN Ramp-In, `rewarddb` Ödemeleri ve PoSe Kanıtları

Her Model D bloğunda (`UPGRADE_MODELD`, yükseklik $H \ge 200$), brüt blok sübvansiyonu $R_{\text{gross}}(H)$ önce sabit $\%7$ durumsuz `240`-blok epok Temel Geliştirici Hazinesini (`GetBlockBaseTreasurySplit` / `GetEpochBaseTreasuryPayout`) ayırarak $\%93$ Net Havuzu üretir:

$$R_{\text{net}}(H) = R_{\text{gross}}(H) - \left\lfloor \frac{7 \cdot R_{\text{gross}}(H)}{100} \right\rfloor$$

Dönem 0'da ($R_{\text{gross}} = 17{,}00\text{ KRISTA}$, $R_{\text{net}} = 15{,}81\text{ KRISTA}$, $2{.}880\text{ blok/gün}$, her $259{.}200$ blokta $-\%2{,}15$ azalım), kararlı durum ($M \ge 25$ aktif MN) net havuzu `R_net`, KTIP-0015 **`rewarddb`** (`src/evo/rewardledger.cpp`, `BASE_NETWORK` altında Blok `1`'den aktif) aracılığıyla kesin biçimde **`45 / 35 / 20`** (Masternode / ADAM Madencileri / Blok Üreticisi) oranında paylaştırılır; erken-MN döneminde (`MODEL_D_LLMQ_RAMP_MNS = 25`, `src/masternode-payments.cpp` içindeki `ComputeModelDNetSplits`) LLMQ havuzu $\lfloor 0{,}35\,R_{\text{net}} \cdot \max(1, \min(M, 25)) / 25 \rfloor$ biçiminde doğrusal ölçeklenir ve kalan fark $10$ ADAM madenci koltuğuna kaydırılır:

$$R_{\text{net}} = \underbrace{\left(0{,}10\,R_{\text{net}} + 0{,}35\,R_{\text{net}}\right)}_{\text{\%45 Masternode (Pasif + LLMQ, } M \ge 25\text{)}} + \underbrace{\left(0{,}175\,R_{\text{net}} + 0{,}175\,R_{\text{net}}\right)}_{\text{\%35 ADAM 10 Koltuk (5 CL + 5 Free)}} + \underbrace{0{,}20\,R_{\text{net}}}_{\text{\%20 Blok Üreticisi (+ \%100 Ücretler)}}$$

Özellikle $N_Q$ üyeli bir yeter sayıdaki ($S_Q \subseteq \mathcal{Q}$, $|S_Q| \ge \lfloor 2N_Q/3 \rfloor + 1$) her doğrulanmış `"KTLQ"` imzacısı ve çözülen her ADAM madenci koltuğu ($S_A \subseteq [0..9]$, `!vAdamSolutions[i].empty()`) için:
- **İmzacı-Odaklı LLMQ Ödemesi:** Ramp ayarlı havuz $R_{\text{LLMQ}}(M) = \lfloor 0{,}35\,R_{\text{net}} \cdot \max(1, \min(M, 25)) / 25 \rfloor$ olmak üzere, her $u \in S_Q$ üyesi `rewarddb`'de $\lfloor R_{\text{LLMQ}}(M) / N_Q \rfloor$ biriktirir ($M \ge 25$ iken $0{,}35\,R_{\text{net}} / N_Q$); imzalamayan her üye ($N_Q - |S_Q|$) payını kaybeder.
- **ADAM Madenci Koltuğu Ödemesi:** Etkin madenci havuzu $R_{\text{part}}(M) = \lfloor 0{,}35\,R_{\text{net}} \rfloor + (0{,}35\,R_{\text{net}} - R_{\text{LLMQ}}(M))$ olmak üzere, çözülen her $i \in S_A$ koltuğu `rewarddb`'de $\lfloor R_{\text{part}}(M) / 10 \rfloor$ ($M \ge 25$ iken $0{,}035\,R_{\text{net}}$ = Dönem 0'da `0,55335000 KRISTA`) biriktirir; çözülmeyen her koltuk ($10 - |S_A|$) payını kaybeder.
- **Sahipsiz / Çözülmeyen Yuva Korunumu:** Kaybedilen toplam tutar $\Delta_{\text{unclaimed}}$ simetrik olarak bölünür: $\%50$ anında sıfır-UTXO `OP_RETURN <"KTBRN">` yakımı ve $\%50$ `rewarddb` Birikimli Hazine alacağı.
- **PoW ve PoS Üretici Dağılımı:** PoW blok üreticisi $0{,}20\,R_{\text{net}} + \text{Ücretler}$ (Dönem 0'da `3,16200000 KRISTA` + ücretler) tutarını anında `tx[0].vout[0]` üzerinden alır (eşleşen `rewarddb` ödemesini doğrudan `vout[0]` içine katlayarak); PoS blok üreticisi ise $\%20$'yi anında `%17,00` Staker coinstake (`2,68770000 KRISTA` + `tx[1]` ücretleri) ve `rewarddb`'de biriken `%3,00` PoS Koordinatör (`0,47430000 KRISTA`) paylarına böler.

**Tablo 5.** *KTIP-0016 Model D (`45 / 35 / 20`, `M < 25` Ramp-In ile) Blok Ödül Dağılımı ve KTIP-0015 `rewarddb` Parametreleri (`v2.6.0.0`).*

| Pay / Defter Parametresi | Kararlı Net Havuz Oranı ($M \ge 25$) | Dönem 0 / Blok (`15,81 KRISTA` Net) | Dönem 0 / Gün (`2.880` blok) | Ödeme / Konsensüs Mekanizması |
| :--- | :--- | :--- | :--- | :--- |
| **Pasif Masternode (`4.200 KRISTA`)** | **`%10,00`** | `1,58100000 KRISTA` | `4.553,28 KRISTA` | `rewarddb` birikimli (`GetModelDPassiveMasternodePayee`; KTIP-0013 `0xfffffffd` bölüşümlerini destekler) |
| **İmzacı-Odaklı LLMQ (`5 -> 9 -> 11 -> 15`)** | **`%35,00`** ($M < 25$: `%35 * M/25`) | `5,53350000 KRISTA` (`%35 / N_Q`) | `15.936,48 KRISTA` | `rewarddb` birikimli (Mainnet `202+` / TN-RT `201+` yalnız `"KTLQ"` gecikme-1 imzacıları) |
| **ADAM `10` Koltuk (`5 CL + 5 Free`)** | **`%35,00`** (`%17,5 + %17,5` + ramp kayması) | `5,53350000 KRISTA` (koltuk başı `0,55335000`) | `15.936,48 KRISTA` | `rewarddb` birikimli (`!vAdamSolutions[i].empty()`) |
| **Blok Üreticisi (`PoW` / `PoS`)** | **`%20,00` + `%100` Ücretler** | `3,16200000 KRISTA` (PoS: `%17` `2,6877` + `%3` Koord. `0,4743`) | `9.106,56 KRISTA` | PoW `%20` (`vout[0]` katlama) & PoS `%17` anında; PoS Koord. `%3` `rewarddb` |
| **Sahipsiz LLMQ / Madenci Yuvaları** | `%50` Yakım / `%50` Hazine | Değişken | Değişken | Anında `OP_RETURN <"KTBRN">` yakım + `rewarddb` Birikimli Hazine |
| **KTIP-0015 `rewarddb` Eşikleri** | Blok `1+` Aktif (`BASE_NETWORK`) | Ödeme Eşiği: **`4,20000000 KRISTA`** (`max(0,01, Val * 21 / 85)`) | `2.880`-blok (`24s`) hareketsizlik (`>= 0,0001`) | `259.200`-blok (`90g`) toz yakım budaması; blok başı maks `16` ödeme; 1-blok gecikmeli FIFO |

**Zincir-Üstü PoSe Puanlama Kuralları (`src/evo/deterministicmns.cpp`):** Masternode'lar artık `vAdamMiners` içinde madencilik yapmadığından ADAM komite yer değişimleri MN PoSe puanını etkilemez. Her blokta `CDeterministicMNManager`, `nPoSePenalty` değerini kesin biçimde şu kuralla günceller:

$$\Delta_{\text{PoSe}}(v) = \begin{cases} -5 \text{ (taban } 0\text{'da sabitlenir)}, & \text{eğer } v \in \texttt{vVerifiedLlmqSigners} \cup \{\texttt{signingCoordKey}\}, \\ +5, & \text{eğer } v = \texttt{missedPrimaryCoordKey} \text{ (zincir üstünde yedekle ikame edilmiş)}, \\ 0, & \text{eğer } v \in \mathcal{Q} \setminus S_Q \text{ (LLMQ imzalamayan; yalnız } \frac{R_{\text{LLMQ}}(M)}{N_Q}\text{ payı kaybedilir)}, \end{cases}$$

buna Mainnet üzerinde `nPoseReviveCooldownBlocks = 120` (Testnet/Regtest `12`) eşlik eder.

**Teorem 7 (Konsolide Epok Sağlamlığı, 3 Katmanlı Rol Ayrıklığı, `45/35/20` Korunumu ve PoSe Dengesi).** *KristaTech `v2.6.0.0` (`PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`) altında: (i) 3-epoklu `UpgradeIndex` durum makinesi blok yüksekliklerini sıfır zincir sıfırlamasıyla Model D Öncesi (`1 <= H < 200`, `BASE_NETWORK` kuralları aktif), Model D Geçişi (`H = 200`) ve Kararlı Durum Gecikme-1 `"KTLQ"` Zorunluluğu (`H >= 202` Mainnet / `H >= 201` Testnet ve Regtest) bölgelerine tekil olarak ayırır; (ii) aktif Masternode'lar ($\mathcal{M}_H$), Coin-Lock madencileri ($\mathcal{C}_H$) ve Ücretsiz Katılım madencileri ($\mathcal{F}_H$) $\mathcal{M}_H \cap \text{vAdamMiners}_H = \emptyset$ koşulunu sağlar (ve `nAdamQuorumResilienceHeight = 16600` Mainnet itibarıyla pasif/PoSe-yasaklı MN sahip anahtarları `GetAdamMinerPoolSnapshot` içinde ADAM madenci havuzundan dışlanır) ve hiçbir sıfır-dışı `MatchPoWLockRegistration` çıktısı (`10 KRISTA`) mempool'a veya zincir durumuna giremez (`bad-txns-powlock-deprecated`); (iii) blok başına ihraç artı `rewarddb` durum değişimleri `GetExpectedBlockMintLimit` altında karşılıksız enflasyon olmaksızın $R_{\text{gross}}(H)$ değerini kesin korur; ve (iv) dürüst Masternode'lar beklenen değerde negatif veya sıfır PoSe sürüklenmesi ($\mathbb{E}[\Delta_{\text{PoSe}}] \le 0$) yaşarken kaçırılan birincil Koordinatör canlılık hataları deterministik olarak sınırlandırılır.*

*İspat Taslağı.* (i) `NetworkUpgradeState` (`src/consensus/upgrades.cpp`) gereği `BASE_NETWORK` (`h = 0`) tüm $H \ge 0$ için `UPGRADE_ACTIVE` durumundadır (Blok `1`'den itibaren SegWit/Taproot, `OP_CHECKTEMPLATEVERIFY`, `rewarddb`, Uyarlanabilir PoW ve BLS sabitlemesini dayatır); `UPGRADE_MODELD` $H = 200$ yüksekliğinde monoton olarak etkinleşir; `IsLlmqReceiptRequired` ise $|\mathcal{M}_{H-2}| \ge 5$ olduğunda `IsModelDActive(H - 1)` üzerinden Testnet/Regtest'te `201` ve Mainnet'te **`202+`** (`H - 1 > nAdamQuorumEnforcementHeight = 200`) itibarıyla tetiklenir; `UPGRADE_TESTDUMMY` (`h = -1`) daima `UPGRADE_DISABLED` kalır. (ii) `SelectAdamNodes` içinde `minerPool`, `ElectDualTrackValidators` `10` koltuğu (`5` Coin-Lock + `5` Ücretsiz Katılım, çift yönlü taşma ile) doldurmadan önce $k \in \texttt{masternodeKeys}$ olan tüm anahtarları açıkça eler; `CheckTransaction` (`src/consensus/tx_verify.cpp`) ise `!IsZeroCoinPoWTransaction(tx) || txout.nValue > 0` koşulunu ihlal eden her `MatchPoWLockRegistration` çıktılı işlemi durumsuz biçimde `bad-txns-powlock-deprecated` ile reddeder. (iii) `ComputeModelDNetSplits` altında her $M \ge 0$ için $R_{\text{MN}} + R_{\text{LLMQ}}(M) + R_{\text{part}}(M) = 0{,}80\,R_{\text{net}}$ geçerlidir; $H$ yüksekliğinde `rewarddb`'ye yazılan her alacak $c_i$ (Pasif MN `%10`, doğrulanmış `"KTLQ"` imzacıları $\lfloor R_{\text{LLMQ}}(M) / N_Q \rfloor$, çözülen ADAM koltukları $\lfloor R_{\text{part}}(M) / 10 \rfloor$, PoS Koordinatör `%3` ve `%50` sahipsiz Hazine; `0xfffffffd` MN payları KTIP-0013 bölüşümleriyle yönlendirilerek), `GetExpectedBlockMintLimit` içinden birebir düşülür (`limit128 -= nTotalDeferredCredits`) ve yalnızca 1-blok gecikmeli FIFO ödeme kuyruğundan çıktığında geri eklenir (`limit128 += nTotalFlushed + nTotalDustBurned`); böylece keyfi ödeme eşikleri (`4,20000000 KRISTA`) ve `2.880`-blokluk hareketsizlik taramaları boyunca tam 128-bit tam sayı korunumu garanti edilir. (iv) Dürüst aktif Masternode'lar seçildiklerinde `"KTLQ"` makbuzlarını ve Koordinatör görevlerini imzalayarak olay başına $-5$ iyileşme kazanırken, geçici ağ gecikmelerinde LLMQ imzalamamak `0` PoSe cezası doğurur (yalnızca $\frac{R_{\text{LLMQ}}(M)}{N_Q}$ payı $\%50$ yakım / $\%50$ hazineye aktarılır); yalnızca `GetAdamFallbackCoordinatorCandidates` ile zincir üstünde ikame edilen kaçırılmış birincil Koordinatör yuvaları $+5$ ceza alır ve kalıcı yanıt vermeyen liderler `nPoseReviveCooldownBlocks = 120` ile sınırlandırılır. $\blacksquare$

---

## 6. Biçimsel Sözleşme Örnekleri ve Ekosistem Araçları

### 6.1 İşlenmiş Sözleşme İnşaları

MESCAL'in bildirimsel JSON'dan derlenmiş işlem kodlarına ve tanık tatminine uzanan uçtan uca kesinliğini göstermek için, `doc/MESCAL.md`, `doc/MESCAL_Usecases.md` ve `src/script/mescal.cpp` kaynaklarına dayanan dört temsili üretim örüntüsü incelenmektedir.

#### Sözleşme I: Çapraz Zincir Atomik Takaslar İçin Güvenilir Karma Zaman Kilitli Sözleşme (HTLC)

**Politika:** Alice, fonları $\text{HASH160}(x) = H_{\text{swap}}$ koşulunu sağlayan öngörüntü $x$'i açıkladığı anda Bob tarafından çekilebilecek, aksi hâlde $\tau = 900{,}000$ blok yüksekliğinden (`OP_CHECKLOCKTIMEVERIFY`) sonra Alice tarafından geri alınabilecek biçimde kilitler.

```json
{
  "basic": {
    "verify-secret": {
      "role": "hash160",
      "mode": "htlc-equal",
      "inputs": [
        { "name": "Hash160", "type": "string-or-number", "value": "89abcdef0123456789abcdef0123456789abcdef" }
      ]
    },
    "bob-sig": {
      "role": "equalverify-checksig",
      "inputs": [
        { "name": "PubkeyHash", "type": "pubkeyhash", "value": "1111111111111111111111111111111111111111" }
      ]
    },
    "refund-time": {
      "role": "lock-time",
      "inputs": [
        { "name": "Lock-Until", "type": "timestamp-or-block-height", "value": 900000 }
      ]
    },
    "alice-sig": {
      "role": "equalverify-checksig",
      "inputs": [
        { "name": "PubkeyHash", "type": "pubkeyhash", "value": "2222222222222222222222222222222222222222" }
      ]
    }
  },
  "condition": {
    "htlc-branch": {
      "role": "if-condition",
      "expressions": [
        { "type": "basic", "name": "verify-secret" }
      ],
      "true": [
        { "type": "basic", "name": "bob-sig" }
      ],
      "false": [
        { "type": "basic", "name": "refund-time" },
        { "type": "basic", "name": "alice-sig" }
      ]
    }
  },
  "contract": {
    "atomic-swap": {
      "actions": [
        { "type": "condition", "name": "htlc-branch" }
      ]
    }
  },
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

**Politika:** Alıcı, Satıcı ve Hakem 2/3 işbirlikçi çoklu imza saklama yolunu (`"m": 2`, `"n": 3`, `[pk_Alıcı, pk_Satıcı, pk_Hakem]`) paylaşır; her iki taraf ve hakem ortadan kaybolursa $\tau = 950{,}000$ bloğundan sonra Alıcıya tek taraflı iade hakkı tanıyan `stack-input` tabanlı bir dış `if-condition` eklenir.

```json
{
  "basic": {
    "escrow-guard": { "role": "stack-input" },
    "coop-2of3": {
      "role": "multi-signature",
      "inputs": [
        { "name": "m", "type": "number", "value": 2 },
        { "name": "n", "type": "number", "value": 3 },
        {
          "name": "Signatures",
          "type": "array",
          "value": [
            "02ee1fb80068f574b0d110009f110f703161cd358889a7bc48c613aa898136660f",
            "03ee1fb80068f574b0d110009f110f703161cd358889a7bc48c613aa898136660a",
            "02cd98ef1234a567bcde0123ef5678cd12345678ab12345678cd12345678ef1234"
          ]
        }
      ]
    },
    "expiry": {
      "role": "lock-time",
      "inputs": [
        { "name": "Lock-Until", "type": "timestamp-or-block-height", "value": 950000 }
      ]
    },
    "buyer-refund": {
      "role": "equalverify-checksig",
      "inputs": [
        { "name": "PubkeyHash", "type": "pubkeyhash", "value": "3333333333333333333333333333333333333333" }
      ]
    }
  },
  "condition": {
    "escrow-policy": {
      "role": "if-condition",
      "expressions": [
        { "type": "basic", "name": "escrow-guard" }
      ],
      "true": [
        { "type": "basic", "name": "coop-2of3" }
      ],
      "false": [
        { "type": "basic", "name": "expiry" },
        { "type": "basic", "name": "buyer-refund" }
      ]
    }
  },
  "contract": {
    "mediated-escrow": {
      "actions": [
        { "type": "condition", "name": "escrow-policy" }
      ]
    }
  },
  "active_contract": "mediated-escrow"
}
```

- **Derlenmiş `CScript` ASM:**
  `OP_IF <2> <pk_Alıcı> <pk_Satıcı> <pk_Hakem> <3> OP_CHECKMULTISIG OP_ELSE <950000> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <pkH_Alıcı> OP_EQUALVERIFY OP_CHECKSIG OP_ENDIF`
- **Tatmin Tanıkları:**
  - *İşbirlikçi / Tahkimli Harcama:* `OP_0 <sig_1> <sig_2> OP_1` (`OP_0`, eski P2SH'deki tarihsel `OP_CHECKMULTISIG` fazladan yığın çekimini karşılar; `OP_1` ise `OP_IF` dalını seçer).
  - *Zaman Kilidi Süre Sonu Kurtarması ($\ge 950{,}000$):* `<sig_Alıcı> <pk_Alıcı> OP_0` (`OP_0`, `OP_IF` kontrolünü `OP_ELSE` dalına yönlendirir).
- **Biçimsel Güvenlik Değişmezi:** İşbirlikçi $\ge 2$ eşiği sağlanmadan ne Hakem ne de Satıcı tek başına fon çıkarabilir; Alıcı da `950000` bloğundan önce tek taraflı geri alma yapamaz (`nLockTime < 950000` veya `nSequence == 0xFFFFFFFF` ise `CheckLockTimeVerify` başarısız olur).

#### Sözleşme III: `BASE_NETWORK` BLS Ön Ekli Protokole Bağlı `coin-lock-miner` (`250 KRISTA`) Kaydı

**Politika:** KTIP-0016 3 katmanlı rol ayrımı (`0 -> 250 -> 4.200 KRISTA`) kapsamında bir Katman 2 madencisi `100+` onaylı girdilerden (blok başı en fazla `1` tx, tx başı `1` çıktı) **`250 KRISTA`** (`MINER_REGISTRATION_LOCK_AMOUNT`) kilitleyerek kimlik anahtarı `pk_33`, bitiş zaman kilidi $\tau = 1{,}050{,}000$ ve ödeme özeti `h20` değerlerini protokole bağlı bir kayıt taahhüdü altında güvenceye alır; işlem inşası sırasında `BASE_NETWORK` (`nHeight >= 1`) uyarınca başına 48 baytlık BLS açık anahtarı ve 96 baytlık BLS Sahiplik Kanıtı (PoP) eklenerek **`5` ayrılmış koltuk** (`%17,5` taban net havuz = Dönem 0 kararlı durumda `rewarddb` üzerinde çözülen koltuk başı `0,55335000 KRISTA`) için yarışır. Buna karşılık Katman 3 Ücretsiz Katılım madencileri (`0 KRISTA`, `5` koltuk / `%17,5` taban net havuz) `pow-miner` (`MatchPoWLockRegistration`, `0x01:0` gözcü, uyarlanabilir `HashX11KVS` `15–19` bit Mainnet, `150` tavan, `16` bellek havuzu kuyruğu, blok başı `1`) kullanırken, eski `10 KRISTA` sıfır-dışı `MatchPoWLockRegistration` çıktıları koşulsuz reddedilir (`bad-txns-powlock-deprecated`).

```json
{
  "basic": {
    "tier2-reg": {
      "role": "coin-lock-miner",
      "inputs": [
        {
          "name": "Pubkey",
          "type": "pubkey",
          "value": "03ab89ef1234a567bcde0123ef5678cd12345678ab12345678cd12345678ef1235"
        },
        { "name": "Lock-Until", "type": "timestamp-or-block-height", "value": 1050000 },
        {
          "name": "PubkeyHash",
          "type": "pubkeyhash",
          "value": "4444444444444444444444444444444444444444"
        }
      ]
    }
  },
  "contract": {
    "miner-reg": {
      "actions": [
        { "type": "basic", "name": "tier2-reg" }
      ]
    }
  },
  "active_contract": "miner-reg"
}
```

- **MESCAL Derlenmiş `CScript` ASM:**
  `<pk_33> OP_DROP <1050000> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG`
- **Tam `BASE_NETWORK` Zincir İçi Çıktı Ön Eki:**
  `<blsPubKey(48B)> <blsPoP(96B)> OP_2DROP <pk_33> OP_DROP <1050000> OP_CHECKLOCKTIMEVERIFY OP_DROP OP_DUP OP_HASH160 <h20> OP_EQUALVERIFY OP_CHECKSIG`
- **Biçimsel Güvenlik Değişmezi:** `CMescal::Decompile`, iç betikte `tier2-reg` örüntüsünü **Öncelik 1** düzeyinde deterministik olarak tanırken `CheckRegistrationBlsBinding` ve `GetAdamMinerPool` `<blsPubKey(48B)>` öğesini çıkarır, `<blsPoP(96B)>` imzasını sahte-anahtar saldırılarına karşı doğrular, `4.200 KRISTA` Masternode'ları `vAdamMiners`'tan dışlar ve üçüncü tarafların `<h20>` hedefine yönlenen komite ödüllerini taklit etmesine izin vermeden kazanılan `%3,50` koltuk alacaklarını doğrudan `rewarddb` içine işler.

#### Sözleşme IV: Taproot MAST Çıktısına Gömülü İki Yollu Ölü Adam Anahtarı (`compilemescaltotaproot`)

**Politika:** Olağan günlük transferler, sıfır betik iziyle dahili anahtar $P$ (veya bükülmüş toplu anahtar) üzerinden **Taproot Anahtar Yolu** ile gerçekleşir. Sahip $\tau = 1{,}200{,}000$ bloğuna kadar hareketsiz kalırsa, bir varis MESCAL'den derlenmiş Tapscript **Betik Yolu** yaprağı üzerinden fonları talep edebilir:

```json
{
  "target": "tapscript",
  "basic": {
    "inactivity-delay": {
      "role": "lock-time",
      "inputs": [
        { "name": "Lock-Until", "type": "timestamp-or-block-height", "value": 1200000 }
      ]
    },
    "heir-auth": {
      "role": "check-signature-verification",
      "verify": false,
      "inputs": [
        {
          "name": "Pubkey",
          "type": "pubkey",
          "value": "02cd98ef1234a567bcde0123ef5678cd12345678ab12345678cd12345678ef1236"
        }
      ]
    }
  },
  "contract": {
    "inheritance-leaf": {
      "actions": [
        { "type": "basic", "name": "inactivity-delay" },
        { "type": "basic", "name": "heir-auth" }
      ]
    }
  },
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

MESCAL, KristaTech'in RPC katmanına (`src/rpc/rawtransaction.cpp`, `src/rpc/server.cpp`) üç birincil uç nokta—`compilemescal "json"`, `decompilemescal "hex"` ve `compilemescaltotaproot "json" "internal_pubkey"`—üzerinden entegre olur; ayrıca Qt masaüstü cüzdanındaki `VisualDesignerDialog` ve gömülü YAML/JSON düzenleyicisi (`doc/MESCAL_TR.md`) ile bütünleşir. Yukarıdaki dört işlenmiş sözleşmeye ek olarak `doc/MESCAL_Usecases_TR.md`, Tablo 6'da özetlenen `6` uygulama dikeyine yayılmış `20` standart sözleşme belirtimini belgelemektedir.

**Tablo 6.** *MESCAL Uygulamalı Sözleşme Dikeyleri (`doc/MESCAL_Usecases_TR.md`) ve Doğrulama İlkellerinin Özeti.*

| Sözleşme Uygulama Dikeyi | `doc/MESCAL_Usecases_TR.md` İçindeki Temsili Kullanım Alanları | Temel Rol Bileşimi | Başlıca Konsensüs Güvencesi |
| :--- | :--- | :--- | :--- |
| **Kişisel Güvenlik ve Saklama** | Kasa Dondurma, Ölü Adam Anahtarı, 2FA Çoklu Cihaz, Çok Yollu Kurtarma | `lock-time`, `check-signature-verification`, `multi-signature`, `if-condition` | $\tau$ öncesi harcanamaz; tanık-gizli Taproot yedek yaprakları |
| **DeFi ve Güvenilir Takaslar** | Çapraz Zincir HTLC Atomik Takaslar, Teminatlı Zaman Emanetleri | `hash160` (`htlc-equal`), `lock-time`, `equalverify-checksig` | `expressions` içinde sonlandırmayan `OP_EQUAL` (`OP_IF` uyumlu) |
| **E-Ticaret ve Tedarik Zinciri** | Hakemli 2/3 Emanet, Kilometre Taşı Teslimat Ödemesi | `multi-signature`, `stack-input`, `lock-time`, `hash160` | Belirsiz olmayan Öncelik-3 P2SH çoklu imza ve iade sınırları |
| **Kurumsal Yönetişim ve DAO** | Eşik Yönetim Kurulu Harcaması, Zaman Kilitli Hazine Hak Edişi | `multi-signature`, `lock-time`, `greater-than`, `num-equal` | `SEC-13` `ISMINE_WATCH_ONLY` yabancı stake bulaşmasını engeller |
| **Oyun ve Tahmin Piyasaları** | Özet Taahhüt-Açıklama Bahisleri, Sınırlı Aritmetik Çözümleme | `hash160`, `add`, `sub`, `greater-than`, `bool-and` | Devre dışı `OP_MUL`/`OP_DIV`/`OP_LSHIFT`/`OP_RSHIFT` taşma büyümesini önler |
| **IoT, Kahinler ve Madencilik** | Kahin Eşik Serbest Bırakma, 3 Katmanlı `250 KRISTA` `coin-lock-miner` / `0 KRISTA` `pow-miner` | `coin-lock-miner`, `pow-miner`, `check-signature-verification` | `expressions` içinde yasaklı `pow-miner`; `BASE_NETWORK` `48B+96B` BLS `OP_2DROP`; `10 KRISTA` reddi (`bad-txns-powlock-deprecated`) |

---

## 7. Tasarım Ödünleşimleri, Biçimsel Doğrulama Yol Haritası ve Sonuç

**Bilinçli Tasarım Ödünleşimleri ve Tapscript Geçiş Yolu.** Akademik şeffaflık, KristaTech `v2.6.0.0` uygulamasında yer alan üç mimari sınırın açıkça belirtilmesini gerektirir:

1. **Çift Hedefli `multi-signature` Kod Üretimi (`legacy` ve `tapscript` `OP_CHECKSIGADD`):** `SIGVERSION_TAPSCRIPT` BIP-342 altında `OP_CHECKMULTISIG`'i devre dışı bıraktığından (`SCRIPT_ERR_TAPSCRIPT_CHECKMULTISIG`), `CMescal::Compile` `MescalCompileTarget` (`"target": "legacy" | "tapscript"`; P2SH geriye uyumluluğu için varsayılan `LEGACY`, `compilemescaltotaproot` içinde otomatik `TAPSCRIPT`) kipini destekler: `TAPSCRIPT` kipinde `multi-signature`, hem `32` bayt x-only Schnorr hem `33/65` bayt ECDSA anahtarlarını kabul eden kanonik BIP-342 `<pk_1> OP_CHECKSIG [<pk_2> OP_CHECKSIGADD ...] <m> OP_NUMEQUAL` zinciri üretir ve `CMescal::Decompile` tam gidiş-dönüş eşdeğerliği için köke `"target": "tapscript"` yazar.
2. **`Decompile` İçinde Kanonik Normalleştirme ve Bit-Birebir Gidiş-Dönüş:** Ayrı adlandırılmış `"basic"` etiketleri ve gereksiz yığın işaretçileri (`drop`, basit sayısal ifadeler) derleme sırasında öncelikli şablonlara indirgenebildiği veya normalleşebildiği için `CMescal::Decompile`, `active_contract` içinde etkin olmayan ölü `contract` sözlük etiketlerini ya da özgün değişken adlarını bit-birebir korumak yerine anlamsal eşdeğerliği ($\equiv_{\text{sem}}$) ve kanonik AST yapısını garanti eder.
3. **Durumsuzluk ile İşlemler Arası Paylaşılan Değiştirilebilir Durum:** `OP_MLOAD`–`OP_UPDATE_STATUS` kodlarını devre dışı bırakarak MESCAL, eşzamanlı koordine edilmemiş yazıcılar içeren açık AMM likidite havuzları gibi keyfi küresel paylaşılan değiştirilebilir durumlardan bilinçli olarak vazgeçip bunun karşılığında salt UTXO determinizmini, sınırlı doğrulamayı (`MAX_OPS_PER_SCRIPT = 201` Tapscript dışı) ve bloklar arasında zahmetsiz paralel doğrulamayı seçer.

**Biçimsel Doğrulama Yol Haritası.** Açık EBNF dilbilgisi (§2.3), sonlu `16` rollü ilkel kümesi (Tablo 2), 3-epoklu `UpgradeIndex` durum makinesi (§4.4) ve geriye sıçramaların yokluğu MESCAL'i makine denetimli doğrulama için ideal bir hedef kılar: (i) her rol sınır koşulu üzerinde **Teorem 1–2**'yi makineyle doğrulamak üzere `CMescal::Compile` ve `CMescal::Decompile` anlambiliminin Coq veya Lean 4'e aktarılması; (ii) fonlama öncesinde her sözleşmenin en az bir tatmin edilebilir dala sahip olduğunu kanıtlamak için `VisualDesignerDialog` içinde derlenmiş `CScript` çıktıları üzerinde SMT destekli sembolik yürütme bağlanması; ve (iii) makine denetimli kanıtların `rewarddb` 128-bit ödeme korunumu ile PoSe sınırlılığına (**Teorem 7**) genişletilmesi. Yerel `"target": "tapscript"` (`OP_CHECKSIGADD`) derleme ve gidiş-dönüş geri derleme desteği ise `CMescal` (`src/script/mescal.{h,cpp}`) içine doğrudan eklenmiş bulunmaktadır.

**Sonuç.** MESCAL, UTXO blokzincirlerinin Turing-tam değişken sanal makinelerin denetlenebilirlik riskleri ile elle yazılmış ham yığın montaj dilinin kırılganlığı arasında seçim yapmak zorunda olmadığını göstermektedir. Küresel DAG adım muhasebesiyle (`nSteps <= 2048`) sınırlandırılmış kompakt bildirimsel JSON AST, örüntü-öncelikli geri derleme, eski durumlu VM işlem kodlarının devre dışı bırakılması, `SIGVERSION_TAPSCRIPT` doğrulama-ağırlığı sınırlarıyla BIP-141/144/341/342/350 Yerel SegWit Taproot-MAST kapsüllemesi, yalın `TX_MESCAL_CONTRACT` politika sınırları (`1.650 B / 15 sigop`), zorunlu `OP_CHECKTEMPLATEVERIFY` (`0xb3`) ve `NULLDUMMY` kuralları ile `SEC-13` cüzdan saklama izolasyonu (BIP-86 `GetTaprootSpendInfo` Taproot harcanabilirliğiyle birlikte) aracılığıyla **KristaTech Core `v2.6.0.0` (`develop`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`, `SHMN_OFFER_PROTO_VERSION = 71011`, `SHMN_JOIN_PROTO_VERSION = 71013`)**, doğrulanabilir akıllı sözleşmeleri konsolide 3 epoklu mimari (`BASE_NETWORK = 0`, `UPGRADE_MODELD = 200`, `UPGRADE_TESTDUMMY = -1`) ve KTIP-0016 sıkı 3 katmanlı rol ayrımı (`0 -> 250 -> 4.200 KRISTA`, `5 + 5` koltuk, `M < 25` ramp-in ile `45/35/20`) içine yerleştirir—bunu yaparken `17` algoritmalı `3` permütasyonlu (`4.080` permütasyon) ADAM bulmacalarını, `PoS + live öz-yenilemeli PoL (1x–3x)` Best-Kernel stake mekanizmasını (`#602+`), `45s -> 60s -> 120s -> 300s` PoBLS koordinatör/yedek/gevşeme/acil-canlılık zamanlayıcılarını (`nAdamEmergencyLivenessHeight = 12165`), `2/3` BFT LLMQ'ları (`5 -> 9 -> 11 -> 15`, `"KTLQ"` `202+` MN / `201+` TN-RT, `nAdamQuorumResilienceHeight = 16600`), KTIP-0013 güvene dayalı olmayan paylaşımlı masternode'ları (`0xfffffffd`, P2P pazar yeri `shmnoffer`/`shmnjoin`/`shmnocancel`), BIP-324 v2 aktarımını, Sentry aktarım topolojisini ve KTIP-0015 `rewarddb` ertelenmiş ödemelerini (`4,20000000 KRISTA`, başlangıçta `'U'` undo kaydıyla otomatik geri sarma) sıfır zincir sıfırlamasıyla eksiksiz korur.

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
[14] KristaTech Core Contributors, *KTIP-0008: MESCAL Bildirimsel Akıllı Sözleşmeleri (`doc/ktips/KTIP-0008_MESCAL_TR.md`)*, *MESCAL Teknik Şartnamesi (`doc/MESCAL_TR.md`)*, *MESCAL Kullanım Senaryoları (`doc/MESCAL_Usecases_TR.md`)* ve `src/script/mescal.{h,cpp}` (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`), 2026.  
[15] KristaTech Core Contributors, *KTIP-0015: Deterministik Birikimli Ödül Defteri (`doc/ktips/KTIP-0015_Reward_Ledger_TR.md`)* ve `src/evo/rewardledger.{h,cpp}`, 2026.  
[16] KristaTech Core Contributors, *KTIP-0016: Mimari Sadeleştirme ve 3 Katmanlı Rol Ayrımı (`doc/ktips/KTIP-0016_Role_Separation_Simplification_TR.md`)*, `src/consensus/params.h`, `src/consensus/upgrades.cpp`, `src/adam/adam_election.cpp` ve `src/masternode-payments.cpp` (`v2.6.0.0`, `PROTOCOL_VERSION = 71013`, `MIN_PEER_PROTO_VERSION = 71012`), 2026.  
[17] KristaTech Core Contributors, *KTIP-0009: Masternode-Dışı Madenci Kaydı (`doc/ktips/KTIP-0009_Miner_Registration_Dual_Track_TR.md`, `doc/Miner_Registration_TR.md`)* ve *KTIP-0006: Model D İşbirlikçi Ekonomisi (`doc/ktips/KTIP-0006_Model_D_TR.md`)*, 2026.  
[18] KristaTech Core Contributors, *KTIP-0014: Deterministik Masternode'lar (`doc/ktips/KTIP-0014_Deterministic_Masternodes_TR.md`)* ve `src/evo/deterministicmns.{h,cpp}`, 2026.
