// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "base58.h"
#include "crypto/musig2.h"
#include "key.h"
#include "keystore.h"
#include "main.h"
#include "pubkey.h"
#include "rpc/protocol.h"
#include "rpc/server.h"
#include "script/standard.h"
#include "test/test_kristatech.h"
#include "util.h"
#include "util/bip322.h"
#include "utilstrencodings.h"

#include <boost/test/unit_test.hpp>

#include <univalue.h>

namespace {

UniValue CallBIP322RPC(const std::string& method, const UniValue& params)
{
    JSONRPCRequest req;
    req.strMethod = method;
    req.params = params;
    req.fHelp = false;
    BOOST_REQUIRE(tableRPC[method]);
    return (*tableRPC[method]->actor)(req);
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(bip322_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(bip322_official_vectors)
{
    // BIP-322 Message Hashes (SHA256("BIP0322-signed-message") twice || msg)
    const uint256 emptyHash = BIP322MessageHash("");
    const uint256 helloHash = BIP322MessageHash("Hello World");
    BOOST_CHECK_EQUAL(HexStr(emptyHash.begin(), emptyHash.end()),
                      "c90c269c4f8fcbe6880f72a721ddfbf1914268a794cbb21cfafee13770ae19f1");
    BOOST_CHECK_EQUAL(HexStr(helloHash.begin(), helloHash.end()),
                      "f0eb03b1a75ac6d9847f55c624a99169b5dccba2a31f5b23bea77ba270de0a7a");

    // Official BIP-322 to_spend txids for scriptPubKey 00142b05d564e6a7a33c087f16e0f730d1440123799d
    const std::vector<unsigned char> spkBytes = ParseHex("00142b05d564e6a7a33c087f16e0f730d1440123799d");
    const CScript spk(spkBytes.begin(), spkBytes.end());

    const CTransaction toSpendEmpty(BuildBIP322ToSpend(spk, ""));
    const CTransaction toSpendHello(BuildBIP322ToSpend(spk, "Hello World"));
    BOOST_CHECK_EQUAL(toSpendEmpty.GetHash().GetHex(),
                      "c5680aa69bb8d860bf82d4e9cd3504b55dde018de765a91bb566283c545a99a7");
    BOOST_CHECK_EQUAL(toSpendHello.GetHash().GetHex(),
                      "b79d196740ad5217771c1098fc4a4b51e0535c32236c71f1ea4d61a2d603352b");
}

BOOST_AUTO_TEST_CASE(bip322_sign_and_verify_all_address_types)
{
    ECCVerifyHandle verifyHandle;

    CKey kLegacy, kSegwit, kShSegwit, kTaproot;
    kLegacy.MakeNewKey(true);
    kSegwit.MakeNewKey(true);
    kShSegwit.MakeNewKey(true);
    kTaproot.MakeNewKey(true);

    CBasicKeyStore keystore;
    BOOST_REQUIRE(keystore.AddKey(kLegacy));
    BOOST_REQUIRE(keystore.AddKey(kSegwit));
    BOOST_REQUIRE(keystore.AddKey(kShSegwit));
    BOOST_REQUIRE(keystore.AddKey(kTaproot));

    const CTxDestination destLegacy = kLegacy.GetPubKey().GetID();
    const CTxDestination destSegwit = WitnessV0KeyHash(kSegwit.GetPubKey().GetID());
    const CScript shRedeem = GetScriptForDestination(WitnessV0KeyHash(kShSegwit.GetPubKey().GetID()));
    BOOST_REQUIRE(keystore.AddCScript(shRedeem));
    const CTxDestination destShSegwit = CScriptID(shRedeem);
    const CXOnlyPubKey trOut(CXOnlyPubKey(kTaproot.GetPubKey()).CreateTapTweak(nullptr, nullptr));
    const CTxDestination destTaproot = WitnessV1Taproot(trOut);

    const std::string msg = "KristaTech BIP-322 test message #1";
    std::string sig, err;

    // 1. Legacy P2PKH: legacy SignCompact + bip322-full supported; bip322-simple rejected
    {
        const CScript spk = GetScriptForDestination(destLegacy);
        BOOST_CHECK(!SignMessageBIP322(keystore, spk, msg, BIP322Mode::SIMPLE, sig, err));

        BOOST_REQUIRE_MESSAGE(SignMessageBIP322(keystore, spk, msg, BIP322Mode::FULL, sig, err), err);
        BOOST_CHECK(VerifyMessageBIP322(spk, sig, msg, &err));

        UniValue vp(UniValue::VARR);
        vp.push_back(EncodeDestination(destLegacy));
        vp.push_back(sig);
        vp.push_back(msg);
        BOOST_CHECK_EQUAL(CallBIP322RPC("verifymessage", vp).get_bool(), true);

        // Legacy SignCompact compatibility check through verifymessage RPC
        CHashWriter ss(SER_GETHASH, 0);
        ss << strMessageMagic << msg;
        std::vector<unsigned char> vchCompact;
        BOOST_REQUIRE(kLegacy.SignCompact(ss.GetHash(), vchCompact));
        UniValue vpCompat(UniValue::VARR);
        vpCompat.push_back(EncodeDestination(destLegacy));
        vpCompat.push_back(EncodeBase64(&vchCompact[0], vchCompact.size()));
        vpCompat.push_back(msg);
        BOOST_CHECK_EQUAL(CallBIP322RPC("verifymessage", vpCompat).get_bool(), true);
    }

    // 2. P2SH-P2WPKH: bip322-full supported; bip322-simple rejected
    {
        const CScript spk = GetScriptForDestination(destShSegwit);
        BOOST_CHECK(!SignMessageBIP322(keystore, spk, msg, BIP322Mode::SIMPLE, sig, err));
        BOOST_REQUIRE_MESSAGE(SignMessageBIP322(keystore, spk, msg, BIP322Mode::FULL, sig, err), err);
        BOOST_CHECK(VerifyMessageBIP322(spk, sig, msg, &err));

        UniValue vp(UniValue::VARR);
        vp.push_back(EncodeDestination(destShSegwit));
        vp.push_back(sig);
        vp.push_back(msg);
        BOOST_CHECK_EQUAL(CallBIP322RPC("verifymessage", vp).get_bool(), true);
    }

    // 3. P2WPKH Bech32: simple & full
    {
        const CScript spk = GetScriptForDestination(destSegwit);
        for (BIP322Mode m : {BIP322Mode::SIMPLE, BIP322Mode::FULL}) {
            BOOST_REQUIRE_MESSAGE(SignMessageBIP322(keystore, spk, msg, m, sig, err), err);
            BOOST_CHECK(VerifyMessageBIP322(spk, sig, msg, &err));

            UniValue vp(UniValue::VARR);
            vp.push_back(EncodeDestination(destSegwit));
            vp.push_back(sig);
            vp.push_back(msg);
            BOOST_CHECK_EQUAL(CallBIP322RPC("verifymessage", vp).get_bool(), true);
        }
    }

    // 4. P2TR Bech32m: simple & full + tamper checks
    {
        const CScript spk = GetScriptForDestination(destTaproot);
        for (BIP322Mode m : {BIP322Mode::SIMPLE, BIP322Mode::FULL}) {
            BOOST_REQUIRE_MESSAGE(SignMessageBIP322(keystore, spk, msg, m, sig, err), err);
            BOOST_CHECK(VerifyMessageBIP322(spk, sig, msg, &err));

            UniValue vp(UniValue::VARR);
            vp.push_back(EncodeDestination(destTaproot));
            vp.push_back(sig);
            vp.push_back(msg);
            BOOST_CHECK_EQUAL(CallBIP322RPC("verifymessage", vp).get_bool(), true);

            // Tampered message
            BOOST_CHECK(!VerifyMessageBIP322(spk, sig, msg + "!", &err));
            // Wrong address
            BOOST_CHECK(!VerifyMessageBIP322(GetScriptForDestination(destSegwit), sig, msg, &err));
            // Tampered signature byte
            std::vector<unsigned char> rawSig = DecodeBase64(sig.c_str());
            BOOST_REQUIRE(!rawSig.empty());
            rawSig[rawSig.size() / 2] ^= 0x01;
            const std::string badSig = EncodeBase64(rawSig.data(), rawSig.size());
            BOOST_CHECK(!VerifyMessageBIP322(spk, badSig, msg, &err));
            // Trailing garbage byte
            std::vector<unsigned char> trailing = DecodeBase64(sig.c_str());
            trailing.push_back(0x00);
            BOOST_CHECK(!VerifyMessageBIP322(spk, EncodeBase64(trailing.data(), trailing.size()), msg, &err));
            // Embedded NUL
            std::string withNul = sig;
            withNul.push_back('\0');
            withNul += "AA";
            BOOST_CHECK(!VerifyMessageBIP322(spk, withNul, msg, &err));
        }
    }
}

BOOST_AUTO_TEST_CASE(bip322_musig2_taproot_sharedmn_end_to_end)
{
    ECCVerifyHandle verifyHandle;

    CKey k1, k2;
    k1.MakeNewKey(true);
    k2.MakeNewKey(true);
    std::vector<CPubKey> pubkeys = {k1.GetPubKey(), k2.GetPubKey()};

    CXOnlyPubKey aggXOnly;
    musig2::KeyAggCache cache;
    BOOST_REQUIRE(musig2::KeyAgg(pubkeys, aggXOnly, cache, /*fSort=*/true));

    CXOnlyPubKey tapOutXOnly;
    bool parity = false;
    BOOST_REQUIRE(musig2::ApplyTapTweak(cache, nullptr, tapOutXOnly, &parity));

    const std::string tapAddr = EncodeDestination(WitnessV1Taproot(tapOutXOnly));
    const std::string message = "SharedMN Collateral Proof of Ownership #77";

    // Step 1: Prepare sighash via createmusig2bip322 RPC
    UniValue prepParams(UniValue::VARR);
    prepParams.push_back("prepare");
    prepParams.push_back(tapAddr);
    prepParams.push_back(message);
    const UniValue prepRes = CallBIP322RPC("createmusig2bip322", prepParams);
    BOOST_CHECK_EQUAL(find_value(prepRes, "address").get_str(), tapAddr);

    const std::vector<unsigned char> sighashBytes = ParseHex(find_value(prepRes, "sighash").get_str());
    BOOST_REQUIRE_EQUAL(sighashBytes.size(), 32U);
    const uint256 sighash(sighashBytes);

    // Step 2: Two-party BIP-327 MuSig2 ceremony
    musig2::SecNonce sec1, sec2;
    musig2::PubNonce pub1, pub2;
    BOOST_REQUIRE(musig2::NonceGen(&k1, k1.GetPubKey(), sec1, pub1, &sighash, &cache));
    BOOST_REQUIRE(musig2::NonceGen(&k2, k2.GetPubKey(), sec2, pub2, &sighash, &cache));

    std::vector<musig2::PubNonce> nonces;
    // Match sorted key order expected by musig2_participants/AggNonce (NonceAgg takes sorted or participant order matching KeyAgg sorted order)
    if (std::lexicographical_compare(k1.GetPubKey().begin(), k1.GetPubKey().end(),
                                     k2.GetPubKey().begin(), k2.GetPubKey().end())) {
        nonces = {pub1, pub2};
    } else {
        nonces = {pub2, pub1};
    }
    musig2::AggNonce aggNonce;
    BOOST_REQUIRE(musig2::NonceAgg(nonces, aggNonce));

    musig2::Session session;
    BOOST_REQUIRE(musig2::SessionInit(aggNonce, sighash, cache, session));

    musig2::PartialSig psig1, psig2;
    BOOST_REQUIRE(musig2::PartialSign(sec1, k1, cache, session, psig1));
    BOOST_REQUIRE(musig2::PartialSign(sec2, k2, cache, session, psig2));
    BOOST_CHECK(!sec1.IsAvailable());
    BOOST_CHECK(!sec2.IsAvailable());

    BOOST_REQUIRE(musig2::PartialSigVerify(psig1, pub1, k1.GetPubKey(), cache, session));
    BOOST_REQUIRE(musig2::PartialSigVerify(psig2, pub2, k2.GetPubKey(), cache, session));

    std::vector<unsigned char> aggSig64;
    BOOST_REQUIRE(musig2::PartialSigAgg(session, {psig1, psig2}, aggSig64));
    BOOST_REQUIRE_EQUAL(aggSig64.size(), 64U);

    // Step 3: Finalize BIP-322 signature via createmusig2bip322 RPC & verify via verifymessage
    UniValue finParams(UniValue::VARR);
    finParams.push_back("finalize");
    finParams.push_back(tapAddr);
    finParams.push_back(message);
    finParams.push_back(HexStr(aggSig64.begin(), aggSig64.end()));
    const UniValue finRes = CallBIP322RPC("createmusig2bip322", finParams);
    BOOST_CHECK_EQUAL(find_value(finRes, "verified").get_bool(), true);

    const std::string proofB64 = find_value(finRes, "signature").get_str();
    UniValue verifyParams(UniValue::VARR);
    verifyParams.push_back(tapAddr);
    verifyParams.push_back(proofB64);
    verifyParams.push_back(message);
    BOOST_CHECK_EQUAL(CallBIP322RPC("verifymessage", verifyParams).get_bool(), true);

    // Altered message must fail verification
    UniValue verifyTampered(UniValue::VARR);
    verifyTampered.push_back(tapAddr);
    verifyTampered.push_back(proofB64);
    verifyTampered.push_back(message + " (tampered)");
    BOOST_CHECK_EQUAL(CallBIP322RPC("verifymessage", verifyTampered).get_bool(), false);
}

BOOST_AUTO_TEST_SUITE_END()
