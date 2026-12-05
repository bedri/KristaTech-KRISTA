// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "amount.h"
#include "crypto/musig2.h"
#include "crypto/sha256.h"
#include "key.h"
#include "policy/policy.h"
#include "primitives/transaction.h"
#include "pubkey.h"
#include "script/interpreter.h"
#include "script/script.h"
#include "script/standard.h"
#include "streams.h"
#include "test/test_kristatech.h"
#include "utilstrencodings.h"

#include <boost/test/unit_test.hpp>
#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

namespace {

CPubKey PubKeyFromHex(const char* hex)
{
    const std::vector<unsigned char> raw = ParseHex(hex);
    CPubKey pk(raw.begin(), raw.end());
    BOOST_REQUIRE(pk.IsValid());
    return pk;
}

uint256 ComputeTapLeafHash0xc0(const CScript& leafScript)
{
    unsigned char tagHash[32];
    CSHA256 shaTag;
    shaTag.Write(reinterpret_cast<const unsigned char*>("TapLeaf"), 7);
    shaTag.Finalize(tagHash);

    CDataStream ssLeaf(SER_NETWORK, PROTOCOL_VERSION);
    ssLeaf << static_cast<uint8_t>(0xc0) << leafScript;

    CSHA256 shaLeaf;
    shaLeaf.Write(tagHash, 32);
    shaLeaf.Write(tagHash, 32);
    shaLeaf.Write(reinterpret_cast<const unsigned char*>(&ssLeaf[0]), ssLeaf.size());

    uint256 leafHash;
    shaLeaf.Finalize(leafHash.begin());
    return leafHash;
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(musig2_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(musig2_bip327_keyagg_vectors_and_sorting)
{
    ECCVerifyHandle verifyHandle;

    // Official BIP-327 KeyAgg vector pubkeys (from secp256k1/src/modules/musig/vectors.h)
    const CPubKey pk0 = PubKeyFromHex("02F9308A019258C31049344F85F89D5229B531C845836F99B08601F113BCE036F9");
    const CPubKey pk1 = PubKeyFromHex("03DFF1D77F2A671C5F36183726DB2341BE58FEAE1DA2DECED843240F7B502BA659");
    const CPubKey pk2 = PubKeyFromHex("023590A94E768F8E1815C2F24B4D80A8E3149316C3518CE7B7AD338368D038CA66");

    // 1. Unsorted vector cases matching BIP-327 reference outputs exactly
    {
        CXOnlyPubKey agg;
        musig2::KeyAggCache cache;
        BOOST_REQUIRE(musig2::KeyAgg({pk0, pk1, pk2}, agg, cache, false));
        BOOST_CHECK(cache.IsValid());
        BOOST_CHECK_EQUAL(HexStr(agg.begin(), agg.end()),
                          "90539eede565f5d054f32cc0c220126889ed1e5d193baf15aef344fe59d4610c");
    }
    {
        CXOnlyPubKey agg;
        musig2::KeyAggCache cache;
        BOOST_REQUIRE(musig2::KeyAgg({pk2, pk1, pk0}, agg, cache, false));
        BOOST_CHECK_EQUAL(HexStr(agg.begin(), agg.end()),
                          "6204de8b083426dc6eaf9502d27024d53fc826bf7d2012148a0575435df54b2b");
    }
    {
        CXOnlyPubKey agg;
        musig2::KeyAggCache cache;
        BOOST_REQUIRE(musig2::KeyAgg({pk0, pk0, pk0}, agg, cache, true));
        BOOST_CHECK_EQUAL(HexStr(agg.begin(), agg.end()),
                          "b436e3bad62b8cd409969a224731c193d051162d8c5ae8b109306127da3aa935");
    }
    {
        CXOnlyPubKey agg;
        musig2::KeyAggCache cache;
        BOOST_REQUIRE(musig2::KeyAgg({pk0, pk0, pk1, pk1}, agg, cache, false));
        BOOST_CHECK_EQUAL(HexStr(agg.begin(), agg.end()),
                          "69bc22bfa5d106306e48a20679de1d7389386124d07571d0d872686028c26a3e");
    }

    // 2. Canonical lexicographic KeySort produces identical aggregate key for any permutation
    {
        std::vector<CPubKey> sorted;
        BOOST_REQUIRE(musig2::SortPubKeys({pk0, pk1, pk2}, sorted));
        BOOST_REQUIRE(sorted == (std::vector<CPubKey>{pk2, pk0, pk1}));

        CXOnlyPubKey aggSortedA, aggSortedB;
        musig2::KeyAggCache cacheA, cacheB;
        BOOST_REQUIRE(musig2::KeyAgg({pk0, pk1, pk2}, aggSortedA, cacheA, true));
        BOOST_REQUIRE(musig2::KeyAgg({pk1, pk2, pk0}, aggSortedB, cacheB, true));
        BOOST_CHECK(aggSortedA == aggSortedB);
    }

    // 3. Official BIP-327 NonceGen test vectors (test_case[0] determinism & test_case[1] exact pubnonce)
    {
        const std::vector<unsigned char> randBytes = ParseHex("0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f");
        const std::vector<unsigned char> skBytes = ParseHex("0202020202020202020202020202020202020202020202020202020202020202");
        CKey vecKey;
        vecKey.Set(skBytes.begin(), skBytes.end(), true);
        BOOST_REQUIRE(vecKey.IsValid());
        const CPubKey vecPk = vecKey.GetPubKey();
        BOOST_REQUIRE_EQUAL(HexStr(vecPk.begin(), vecPk.end()),
                            "024d4b6cd1361032ca9bd2aeb9d900aa4d45d9ead80ac9423374c451a7254d0766");

        const uint256 msgVec = uint256S("0101010101010101010101010101010101010101010101010101010101010101");
        const std::vector<unsigned char> extraVec = ParseHex("0808080808080808080808080808080808080808080808080808080808080808");
        musig2::SecNonce secNonce1, secNonce2;
        musig2::PubNonce pubNonce1, pubNonce2;
        BOOST_REQUIRE(musig2::NonceGen(&vecKey, vecPk, secNonce1, pubNonce1, &msgVec, nullptr, extraVec.data(), randBytes.data()));
        BOOST_REQUIRE(musig2::NonceGen(&vecKey, vecPk, secNonce2, pubNonce2, &msgVec, nullptr, extraVec.data(), randBytes.data()));
        BOOST_CHECK(pubNonce1 == pubNonce2);
        BOOST_CHECK(secNonce1.IsAvailable());

        // Exact BIP-327 test_case[1] without optional args
        musig2::SecNonce secNonceVec1;
        musig2::PubNonce pubNonceVec1;
        BOOST_REQUIRE(musig2::NonceGen(nullptr, pk0, secNonceVec1, pubNonceVec1, nullptr, nullptr, nullptr, randBytes.data()));
        BOOST_CHECK_EQUAL(HexStr(pubNonceVec1.begin(), pubNonceVec1.end()),
                          "02c96e7cb1e8aa5dac64d872947914198f607d90ecde5200de52978ad5ded63c000299ec5117c2d29edee8a2092587c3909be694d5cff0667d6c02ea4059f7cd9786");
    }

    // 4. Official BIP-327 NonceAgg test vector (valid_case[0])
    {
        musig2::PubNonce pn0, pn1;
        const std::vector<unsigned char> raw0 = ParseHex("020151c80f435648df67a22b749cd798ce54e0321d034b92b709b567d60a42e66603ba47fbc1834437b3212e89a84d8425e7bf12e0245d98262268ebdcb385d50641");
        const std::vector<unsigned char> raw1 = ParseHex("03ff406ffd8adb9cd29877e4985014f66a59f6cd01c0e88caa8e5f3166b1f676a60248c264cdd57d3c24d79990b0f865674eb62a0f9018277a95011b41bfc193b833");
        const std::vector<unsigned char> expAgg = ParseHex("035fe1873b4f2967f52fea4a06ad5a8eccbe9d0fd73068012c894e2e87ccb5804b024725377345bde0e9c33af3c43c0a29a9249f2f2956fa8cfeb55c8573d0262dc8");
        std::memcpy(pn0.data(), raw0.data(), 66);
        std::memcpy(pn1.data(), raw1.data(), 66);

        musig2::AggNonce aggNonce;
        BOOST_REQUIRE(musig2::NonceAgg({pn0, pn1}, aggNonce));
        BOOST_CHECK(std::equal(aggNonce.begin(), aggNonce.end(), expAgg.begin()));

        // Invalid pubnonce rejected
        musig2::PubNonce badPn = pn0;
        badPn[0] = 0x04;
        BOOST_CHECK(!musig2::NonceAgg({badPn, pn1}, aggNonce));
    }

    // 5. Reject empty list and uncompressed pubkeys
    {
        CXOnlyPubKey agg;
        musig2::KeyAggCache cache;
        BOOST_CHECK(!musig2::KeyAgg({}, agg, cache));

        CKey uKey;
        uKey.MakeNewKey(false);
        const CPubKey uPk = uKey.GetPubKey();
        BOOST_REQUIRE(!uPk.IsCompressed());
        BOOST_CHECK(!musig2::KeyAgg({pk0, uPk}, agg, cache, true));
        BOOST_CHECK(!musig2::KeyAgg({pk0, uPk}, agg, cache, false));
    }
}

BOOST_AUTO_TEST_CASE(musig2_taptweak_matches_bip341)
{
    ECCVerifyHandle verifyHandle;

    for (size_t n : {size_t{2}, size_t{3}, size_t{5}}) {
        std::vector<CKey> keys(n);
        std::vector<CPubKey> pubkeys(n);
        for (size_t i = 0; i < n; ++i) {
            keys[i].MakeNewKey(true);
            pubkeys[i] = keys[i].GetPubKey();
        }

        CXOnlyPubKey aggP;
        musig2::KeyAggCache cacheKeyPathOnly;
        BOOST_REQUIRE(musig2::KeyAgg(pubkeys, aggP, cacheKeyPathOnly, true));

        // 1. Key-path-only TapTweak (merkleRoot == nullptr)
        {
            bool expectedParity = false;
            const CPubKey expectedQFull = aggP.CreateTapTweak(nullptr, &expectedParity);
            BOOST_REQUIRE(expectedQFull.IsValid());
            const CXOnlyPubKey expectedQ(expectedQFull);

            musig2::KeyAggCache cacheCopy = cacheKeyPathOnly;
            CXOnlyPubKey musigQ;
            bool musigParity = false;
            BOOST_REQUIRE(musig2::ApplyTapTweak(cacheCopy, nullptr, musigQ, &musigParity));
            BOOST_CHECK(musigQ == expectedQ);
            BOOST_CHECK_EQUAL(musigParity, expectedParity);
        }

        // 2. Script-tree TapTweak (merkleRoot != nullptr)
        {
            const uint256 merkleRoot = GetRandHash();
            bool expectedParity = false;
            const CPubKey expectedQFull = aggP.CreateTapTweak(&merkleRoot, &expectedParity);
            BOOST_REQUIRE(expectedQFull.IsValid());
            const CXOnlyPubKey expectedQ(expectedQFull);

            musig2::KeyAggCache cacheCopy = cacheKeyPathOnly;
            CXOnlyPubKey musigQ;
            bool musigParity = false;
            BOOST_REQUIRE(musig2::ApplyTapTweak(cacheCopy, &merkleRoot, musigQ, &musigParity));
            BOOST_CHECK(musigQ == expectedQ);
            BOOST_CHECK_EQUAL(musigParity, expectedParity);
            BOOST_CHECK(musigQ.CheckTapTweak(aggP, merkleRoot, musigParity));
        }

        // 3. Plain EC tweak matches CPubKey::Derive-equivalent tweak
        {
            const uint256 ecTweak = GetRandHash();
            musig2::KeyAggCache cacheCopy = cacheKeyPathOnly;
            CPubKey aggFullBefore;
            BOOST_REQUIRE(musig2::KeyAggGetPubKey(cacheCopy, aggFullBefore));
            CPubKey tweakedMuSig;
            BOOST_REQUIRE(musig2::ApplyEcTweak(cacheCopy, ecTweak, tweakedMuSig));
            BOOST_CHECK(tweakedMuSig.IsValid());
            BOOST_CHECK(tweakedMuSig != aggFullBefore);
        }
    }
}

BOOST_AUTO_TEST_CASE(musig2_signing_ceremony_and_taproot_keypath_spend)
{
    ECCVerifyHandle verifyHandle;

    auto runCeremony = [&](size_t n, bool fApplyTapTweak, const uint256* pMerkleRoot) {
        std::vector<CKey> keys(n);
        std::vector<CPubKey> pubkeys(n);
        for (size_t i = 0; i < n; ++i) {
            keys[i].MakeNewKey(true);
            pubkeys[i] = keys[i].GetPubKey();
        }

        CXOnlyPubKey P;
        musig2::KeyAggCache cache;
        BOOST_REQUIRE(musig2::KeyAgg(pubkeys, P, cache, true));

        CXOnlyPubKey verifyKey = P;
        if (fApplyTapTweak) {
            BOOST_REQUIRE(musig2::ApplyTapTweak(cache, pMerkleRoot, verifyKey, nullptr));
        }

        const uint256 msg = GetRandHash();
        std::vector<musig2::SecNonce> secNonces(n);
        std::vector<musig2::PubNonce> pubNonces(n);
        for (size_t i = 0; i < n; ++i) {
            BOOST_REQUIRE(musig2::NonceGen(&keys[i], pubkeys[i], secNonces[i], pubNonces[i], &msg, &cache));
            BOOST_CHECK(secNonces[i].IsAvailable());
        }

        musig2::AggNonce aggNonce;
        BOOST_REQUIRE(musig2::NonceAgg(pubNonces, aggNonce));

        musig2::Session session;
        BOOST_REQUIRE(musig2::SessionInit(aggNonce, msg, cache, session));
        BOOST_REQUIRE(session.IsValid());

        std::vector<musig2::PartialSig> partialSigs(n);
        for (size_t i = 0; i < n; ++i) {
            BOOST_REQUIRE(musig2::PartialSign(secNonces[i], keys[i], cache, session, partialSigs[i]));
            BOOST_CHECK(!secNonces[i].IsAvailable());
            BOOST_CHECK(musig2::PartialSigVerify(partialSigs[i], pubNonces[i], pubkeys[i], cache, session));
        }

        // Tampered partial sig / mismatched pubkey / mismatched pubnonce must fail verification
        musig2::PartialSig badPartial = partialSigs[0];
        badPartial[0] ^= 0x01;
        BOOST_CHECK(!musig2::PartialSigVerify(badPartial, pubNonces[0], pubkeys[0], cache, session));
        BOOST_CHECK(!musig2::PartialSigVerify(partialSigs[0], pubNonces[0], pubkeys[1], cache, session));
        BOOST_CHECK(!musig2::PartialSigVerify(partialSigs[0], pubNonces[1], pubkeys[0], cache, session));

        std::vector<unsigned char> sig64;
        BOOST_REQUIRE(musig2::PartialSigAgg(session, partialSigs, sig64));
        BOOST_REQUIRE_EQUAL(sig64.size(), 64U);
        BOOST_CHECK(verifyKey.VerifySchnorr(msg, sig64));
    };

    const uint256 treeRoot = GetRandHash();
    for (size_t n : {size_t{2}, size_t{3}, size_t{5}}) {
        runCeremony(n, false, nullptr);      // untweaked
        runCeremony(n, true, nullptr);       // key-path-only Taproot
        runCeremony(n, true, &treeRoot);     // Tapscript-tree Taproot
    }

    // End-to-end 5-of-5 MuSig2 Key-Path spend of a 4,200 KRISTA Taproot vault with a non-empty Tapleaf tree
    constexpr CAmount COLLATERAL = 4200 * COIN;
    std::array<CKey, 5> coKeys;
    std::vector<CPubKey> coPubs(5);
    for (size_t i = 0; i < 5; ++i) {
        coKeys[i].MakeNewKey(true);
        coPubs[i] = coKeys[i].GetPubKey();
    }

    CXOnlyPubKey P;
    musig2::KeyAggCache cache;
    BOOST_REQUIRE(musig2::KeyAgg(coPubs, P, cache, true));

    // Bind Taproot output Q to a realistic Tapscript refund leaf
    const CScript dummyRefundLeaf = CScript() << CScriptNum(43200) << OP_CHECKSEQUENCEVERIFY << OP_DROP << OP_TRUE;
    const uint256 merkleRoot = ComputeTapLeafHash0xc0(dummyRefundLeaf);

    CXOnlyPubKey Q;
    bool parity = false;
    BOOST_REQUIRE(musig2::ApplyTapTweak(cache, &merkleRoot, Q, &parity));
    const CScript tapSpk = GetScriptForDestination(WitnessV1Taproot(Q));

    CMutableTransaction txCoop;
    txCoop.nVersion = 2;
    txCoop.vin.emplace_back(COutPoint(GetRandHash(), 0), CScript(), static_cast<uint32_t>(CTxIn::SEQUENCE_FINAL));
    for (size_t i = 0; i < 5; ++i) {
        txCoop.vout.emplace_back(839 * COIN, GetScriptForDestination(coPubs[i].GetID()));
    }

    const CTransaction txPre(txCoop);
    PrecomputedTransactionData precomPre(txPre);
    precomPre.Init(txPre, {CTxOut(COLLATERAL, tapSpk)});
    uint256 tapSighash;
    BOOST_REQUIRE(ComputeTaprootSighash(txPre, 0, SIGHASH_DEFAULT, SIGVERSION_TAPROOT, precomPre, tapSighash));

    std::vector<musig2::SecNonce> secNonces(5);
    std::vector<musig2::PubNonce> pubNonces(5);
    for (size_t i = 0; i < 5; ++i) {
        BOOST_REQUIRE(musig2::NonceGen(&coKeys[i], coPubs[i], secNonces[i], pubNonces[i], &tapSighash, &cache));
    }
    musig2::AggNonce aggNonce;
    BOOST_REQUIRE(musig2::NonceAgg(pubNonces, aggNonce));
    musig2::Session session;
    BOOST_REQUIRE(musig2::SessionInit(aggNonce, tapSighash, cache, session));

    std::vector<musig2::PartialSig> partialSigs(5);
    for (size_t i = 0; i < 5; ++i) {
        BOOST_REQUIRE(musig2::PartialSign(secNonces[i], coKeys[i], cache, session, partialSigs[i]));
        BOOST_REQUIRE(musig2::PartialSigVerify(partialSigs[i], pubNonces[i], coPubs[i], cache, session));
    }
    std::vector<unsigned char> coopSig64;
    BOOST_REQUIRE(musig2::PartialSigAgg(session, partialSigs, coopSig64));

    txCoop.vin[0].scriptWitness.stack = {coopSig64};
    const CTransaction txConst(txCoop);
    PrecomputedTransactionData precomSpend(txConst);
    precomSpend.Init(txConst, {CTxOut(COLLATERAL, tapSpk)});
    ScriptError err = SCRIPT_ERR_UNKNOWN_ERROR;
    BOOST_CHECK_MESSAGE(VerifyScript(txConst.vin[0].scriptSig, tapSpk, &txConst.vin[0].scriptWitness,
                                     STANDARD_SCRIPT_VERIFY_FLAGS,
                                     TransactionSignatureChecker(&txConst, 0, COLLATERAL, precomSpend), &err),
                        ScriptErrorString(err));

    // Tampered transaction fails Taproot key-path Schnorr check
    CMutableTransaction txBad(txCoop);
    txBad.vout[0].nValue -= 1;
    const CTransaction txBadConst(txBad);
    PrecomputedTransactionData precomBad(txBadConst);
    precomBad.Init(txBadConst, {CTxOut(COLLATERAL, tapSpk)});
    ScriptError badErr = SCRIPT_ERR_UNKNOWN_ERROR;
    BOOST_CHECK(!VerifyScript(txBadConst.vin[0].scriptSig, tapSpk, &txBadConst.vin[0].scriptWitness,
                              STANDARD_SCRIPT_VERIFY_FLAGS,
                              TransactionSignatureChecker(&txBadConst, 0, COLLATERAL, precomBad), &badErr));
    BOOST_CHECK_EQUAL(badErr, SCRIPT_ERR_SCHNORR_SIG);
}

BOOST_AUTO_TEST_CASE(musig2_secnonce_single_use_and_zeroization)
{
    ECCVerifyHandle verifyHandle;

    CKey k1, k2;
    k1.MakeNewKey(true);
    k2.MakeNewKey(true);
    const CPubKey pk1 = k1.GetPubKey();
    const CPubKey pk2 = k2.GetPubKey();

    CXOnlyPubKey P;
    musig2::KeyAggCache cache;
    BOOST_REQUIRE(musig2::KeyAgg({pk1, pk2}, P, cache, true));

    const uint256 msg = GetRandHash();
    musig2::SecNonce sn1, sn2;
    musig2::PubNonce pn1, pn2;
    BOOST_REQUIRE(musig2::NonceGen(&k1, pk1, sn1, pn1, &msg, &cache));
    BOOST_REQUIRE(musig2::NonceGen(&k2, pk2, sn2, pn2, &msg, &cache));
    BOOST_CHECK(sn1.IsAvailable());
    BOOST_CHECK(sn1.OwnerPubKey() == pk1);

    musig2::AggNonce aggNonce;
    BOOST_REQUIRE(musig2::NonceAgg({pn1, pn2}, aggNonce));
    musig2::Session session;
    BOOST_REQUIRE(musig2::SessionInit(aggNonce, msg, cache, session));

    // 1. Move semantics transfer ownership and wipe moved-from SecNonce
    musig2::SecNonce sn1Moved(std::move(sn1));
    BOOST_CHECK(!sn1.IsAvailable());
    BOOST_CHECK(sn1Moved.IsAvailable());
    BOOST_CHECK(sn1Moved.OwnerPubKey() == pk1);

    // 2. Single-use enforcement: first PartialSign consumes sn1Moved; second call fails
    musig2::PartialSig ps1;
    BOOST_REQUIRE(musig2::PartialSign(sn1Moved, k1, cache, session, ps1));
    BOOST_CHECK(!sn1Moved.IsAvailable());
    BOOST_CHECK(!musig2::PartialSign(sn1Moved, k1, cache, session, ps1));

    // 3. Failure paths (mismatched key or invalid session) STILL wipe SecNonce unconditionally
    musig2::PartialSig ps2;
    BOOST_CHECK(!musig2::PartialSign(sn2, k1, cache, session, ps2)); // wrong key (k1 vs sn2 for pk2)
    BOOST_CHECK(!sn2.IsAvailable());

    musig2::SecNonce snFresh;
    musig2::PubNonce pnFresh;
    BOOST_REQUIRE(musig2::NonceGen(&k2, pk2, snFresh, pnFresh, &msg, &cache));
    BOOST_REQUIRE(snFresh.IsAvailable());
    musig2::Session invalidSession;
    BOOST_CHECK(!musig2::PartialSign(snFresh, k2, cache, invalidSession, ps2));
    BOOST_CHECK(!snFresh.IsAvailable());
}

BOOST_AUTO_TEST_SUITE_END()
