// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "base58.h"
#include "bech32.h"
#include "chainparams.h"
#include "coins.h"
#include "crypto/sha256.h"
#include "hash.h"
#include "key.h"
#include "keystore.h"
#include "main.h"
#include "primitives/transaction.h"
#include "pubkey.h"
#include "random.h"
#include "rpc/protocol.h"
#include "rpc/server.h"
#include "script/interpreter.h"
#include "script/sign.h"
#include "script/standard.h"
#include "silentpayments.h"
#include "test/test_kristatech.h"
#include "utilstrencodings.h"
#ifdef ENABLE_WALLET
#include "wallet/db.h"
#include "wallet/sqlite.h"
#include "wallet/wallet.h"
#include "wallet/walletmanager.h"
#include "wallet/test/wallet_test_fixture.h"
#endif

#include <boost/test/unit_test.hpp>

#include <cstring>
#include <vector>

namespace {

UniValue CallSPRPC(const std::string& method, const UniValue& params)
{
    JSONRPCRequest req;
    req.strMethod = method;
    req.params = params;
    req.fHelp = false;
    BOOST_REQUIRE(tableRPC[method] != nullptr);
    return (*tableRPC[method]->actor)(req);
}

void MakeCompressedKeyWithParity(CKey& keyOut, bool wantOddOutputY, bool taprootTweaked, CPubKey& outPubRet)
{
    for (int i = 0; i < 64; ++i) {
        keyOut.MakeNewKey(true);
        const CPubKey pub = keyOut.GetPubKey();
        if (!taprootTweaked) {
            if ((pub[0] == 0x03) == wantOddOutputY) {
                outPubRet = pub;
                return;
            }
        } else {
            const CXOnlyPubKey internal(pub.begin() + 1, 32);
            bool parity = false;
            const CPubKey tweaked = internal.CreateTapTweak(nullptr, &parity);
            if (tweaked.IsCompressed() && parity == wantOddOutputY) {
                outPubRet = tweaked;
                return;
            }
        }
    }
    BOOST_FAIL("Failed to sample key with target parity within 64 tries");
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(silentpayments_tests, TestingSetup)

BOOST_AUTO_TEST_CASE(sp_bech32m_address_codec)
{
    CKey scanKey, spendKey;
    scanKey.MakeNewKey(true);
    spendKey.MakeNewKey(true);

    silentpayments::SilentPaymentAddress addr;
    addr.version = 0;
    addr.scanPubKey = scanKey.GetPubKey();
    addr.spendPubKey = spendKey.GetPubKey();
    BOOST_REQUIRE(addr.IsValid());

    // Round-trip across network HRPs + canonical BIP-352 "sp"
    for (const std::string& hrp : {std::string("ktsp"), std::string("tksp"), std::string("ktrtsp"), std::string("sp")}) {
        const std::string encoded = silentpayments::EncodeSilentPaymentAddress(addr, hrp);
        BOOST_REQUIRE(!encoded.empty());
        BOOST_CHECK_EQUAL(encoded.substr(0, hrp.size() + 2), hrp + "1q");

        silentpayments::SilentPaymentAddress decoded;
        std::string err, matchedHrp;
        BOOST_CHECK_MESSAGE(silentpayments::DecodeSilentPaymentAddress(encoded, hrp, decoded, err, &matchedHrp), err);
        BOOST_CHECK_EQUAL(matchedHrp, hrp);
        BOOST_CHECK(decoded == addr);

        // Wrong expected HRP must fail
        BOOST_CHECK(!silentpayments::DecodeSilentPaymentAddress(encoded, "other", decoded, err));
    }

    // Reject Bech32 (non-Bech32m) encoding
    {
        unsigned char payload[66];
        std::memcpy(payload, addr.scanPubKey.begin(), 33);
        std::memcpy(payload + 33, addr.spendPubKey.begin(), 33);
        std::vector<uint8_t> data = {0};
        ConvertBits<8, 5, true>([&](uint8_t v) { data.push_back(v); }, payload, payload + 66);
        const std::string legacyBech32 = bech32::Encode("ktsp", data, bech32::Encoding::BECH32);
        silentpayments::SilentPaymentAddress decoded;
        std::string err;
        BOOST_CHECK(!silentpayments::DecodeSilentPaymentAddress(legacyBech32, "ktsp", decoded, err));
    }

    // Reject unsupported version != 0 and invalid payload lengths
    {
        unsigned char payload[66];
        std::memcpy(payload, addr.scanPubKey.begin(), 33);
        std::memcpy(payload + 33, addr.spendPubKey.begin(), 33);
        std::vector<uint8_t> v1Data = {1};
        ConvertBits<8, 5, true>([&](uint8_t v) { v1Data.push_back(v); }, payload, payload + 66);
        const std::string v1Addr = bech32::Encode("ktsp", v1Data, bech32::Encoding::BECH32M);
        silentpayments::SilentPaymentAddress decoded;
        std::string err;
        BOOST_CHECK(!silentpayments::DecodeSilentPaymentAddress(v1Addr, "ktsp", decoded, err));

        std::vector<uint8_t> shortData = {0};
        ConvertBits<8, 5, true>([&](uint8_t v) { shortData.push_back(v); }, payload, payload + 65);
        const std::string shortAddr = bech32::Encode("ktsp", shortData, bech32::Encoding::BECH32M);
        BOOST_CHECK(!silentpayments::DecodeSilentPaymentAddress(shortAddr, "ktsp", decoded, err));
    }

    // Reject invalid curve pubkey inside payload
    {
        unsigned char payload[66];
        std::memset(payload, 0, sizeof(payload));
        payload[0] = 0x02;
        payload[33] = 0x04; // invalid header for compressed pubkey
        std::vector<uint8_t> data = {0};
        ConvertBits<8, 5, true>([&](uint8_t v) { data.push_back(v); }, payload, payload + 66);
        const std::string badPkAddr = bech32::Encode("ktsp", data, bech32::Encoding::BECH32M);
        silentpayments::SilentPaymentAddress decoded;
        std::string err;
        BOOST_CHECK(!silentpayments::DecodeSilentPaymentAddress(badPkAddr, "ktsp", decoded, err));
    }

    // Check RPC decodesilentpaymentaddress for valid + invalid inputs
    const std::string validKtsp = silentpayments::EncodeSilentPaymentAddress(addr, Params().SilentPaymentHRP());
    UniValue p(UniValue::VARR);
    p.push_back(validKtsp);
    const UniValue decRes = CallSPRPC("decodesilentpaymentaddress", p);
    BOOST_CHECK_EQUAL(find_value(decRes, "isvalid").get_bool(), true);
    BOOST_CHECK_EQUAL(find_value(decRes, "hrp").get_str(), Params().SilentPaymentHRP());
    BOOST_CHECK_EQUAL(find_value(decRes, "network_match").get_bool(), true);
    BOOST_CHECK_EQUAL(find_value(decRes, "version").get_int(), 0);
    BOOST_CHECK_EQUAL(find_value(decRes, "scan_pubkey").get_str(), HexStr(addr.scanPubKey));
    BOOST_CHECK_EQUAL(find_value(decRes, "spend_pubkey").get_str(), HexStr(addr.spendPubKey));

    UniValue badP(UniValue::VARR);
    badP.push_back("ktsp1invalidchecksum");
    const UniValue badRes = CallSPRPC("decodesilentpaymentaddress", badP);
    BOOST_CHECK_EQUAL(find_value(badRes, "isvalid").get_bool(), false);
}

BOOST_AUTO_TEST_CASE(sp_sender_receiver_roundtrip_all_input_types)
{
    // Prepare receiver keys & labels (change 0 + user labels 1, 2)
    CKey recvScanKey, recvSpendKey, thirdScanKey, thirdSpendKey;
    recvScanKey.MakeNewKey(true);
    recvSpendKey.MakeNewKey(true);
    thirdScanKey.MakeNewKey(true);
    thirdSpendKey.MakeNewKey(true);

    silentpayments::SilentPaymentAddress recvBase{0, recvScanKey.GetPubKey(), recvSpendKey.GetPubKey()};
    silentpayments::SilentPaymentAddress thirdBase{0, thirdScanKey.GetPubKey(), thirdSpendKey.GetPubKey()};

    std::map<CPubKey, silentpayments::SilentPaymentLabelEntry> labelMap;
    std::vector<silentpayments::SilentPaymentAddress> labeledAddrs;
    for (uint32_t m : {0U, 1U, 2U}) {
        CPubKey labelPub, labeledSpend;
        std::array<unsigned char, 32> labelTweak{};
        BOOST_REQUIRE(silentpayments::ComputeSilentPaymentLabel(
            recvScanKey, recvBase.spendPubKey, m, labelPub, labelTweak, labeledSpend));
        labelMap[labelPub] = {m, labelTweak};
        labeledAddrs.push_back({0, recvBase.scanPubKey, labeledSpend});
    }

    // Prepare sender inputs covering P2PKH, P2WPKH, P2SH-P2WPKH, P2TR even-Y, P2TR odd-Y, P2TR untweaked, NUMS_H P2TR
    CKey kP2PKH, kP2WPKH, kP2SH, kP2TREven, kP2TROdd, kP2TRUntweaked;
    kP2PKH.MakeNewKey(true);
    kP2WPKH.MakeNewKey(true);
    kP2SH.MakeNewKey(true);
    CPubKey pubP2TREven, pubP2TROdd, pubP2TRUntweaked;
    MakeCompressedKeyWithParity(kP2TREven, false, true, pubP2TREven);
    MakeCompressedKeyWithParity(kP2TROdd, true, true, pubP2TROdd);
    MakeCompressedKeyWithParity(kP2TRUntweaked, true, false, pubP2TRUntweaked);

    // P2SH-P2WPKH redeem script
    const CScript innerWpkh = GetScriptForDestination(WitnessV0KeyHash(kP2SH.GetPubKey().GetID()));

    // BIP-341 NUMS H script-path control block (must be excluded by BIP-352, but its outpoint still counts for lowest_outpoint!)
    std::vector<unsigned char> numsHControl = {
        0xc0,
        0x50, 0x92, 0x9b, 0x74, 0xc1, 0xa0, 0x49, 0x54,
        0xb7, 0x8b, 0x4b, 0x60, 0x35, 0xe9, 0x7a, 0x5e,
        0x07, 0x8a, 0x5a, 0x0f, 0x28, 0xec, 0x96, 0xd5,
        0x47, 0xbf, 0xee, 0x9a, 0xce, 0x80, 0x3a, 0xc0
    };
    const CXOnlyPubKey numsHXOnly(numsHControl.data() + 1, 32);

    CMutableTransaction mtx;
    std::vector<CTxOut> prevouts;
    std::vector<std::array<unsigned char, 32>> senderScalars;

    // Give NUMS_H input the smallest outpoint (all-zeros hash, n=0) to prove lowest_outpoint includes ineligible inputs!
    {
        CTxIn inNums(COutPoint(uint256(), 0));
        inNums.scriptWitness.stack.push_back(std::vector<unsigned char>{0x01});
        inNums.scriptWitness.stack.push_back(std::vector<unsigned char>{OP_TRUE});
        inNums.scriptWitness.stack.push_back(numsHControl);
        mtx.vin.push_back(inNums);
        prevouts.emplace_back(1 * COIN, GetScriptForDestination(WitnessV1Taproot(numsHXOnly)));
    }
    // Input 1: P2PKH
    {
        CTxIn in1(COutPoint(uint256S("1111111111111111111111111111111111111111111111111111111111111111"), 1));
        in1.scriptSig = CScript() << std::vector<unsigned char>(64, 0xaa) << ToByteVector(kP2PKH.GetPubKey());
        mtx.vin.push_back(in1);
        prevouts.emplace_back(2 * COIN, GetScriptForDestination(kP2PKH.GetPubKey().GetID()));
        std::array<unsigned char, 32> sc{};
        std::memcpy(sc.data(), kP2PKH.begin(), 32);
        senderScalars.push_back(sc);
    }
    // Input 2: P2WPKH
    {
        CTxIn in2(COutPoint(uint256S("2222222222222222222222222222222222222222222222222222222222222222"), 0));
        in2.scriptWitness.stack.push_back(std::vector<unsigned char>(64, 0xbb));
        in2.scriptWitness.stack.push_back(ToByteVector(kP2WPKH.GetPubKey()));
        mtx.vin.push_back(in2);
        prevouts.emplace_back(3 * COIN, GetScriptForDestination(WitnessV0KeyHash(kP2WPKH.GetPubKey().GetID())));
        std::array<unsigned char, 32> sc{};
        std::memcpy(sc.data(), kP2WPKH.begin(), 32);
        senderScalars.push_back(sc);
    }
    // Input 3: P2SH-P2WPKH
    {
        CTxIn in3(COutPoint(uint256S("3333333333333333333333333333333333333333333333333333333333333333"), 2));
        in3.scriptSig = CScript() << ToByteVector(innerWpkh);
        in3.scriptWitness.stack.push_back(std::vector<unsigned char>(64, 0xcc));
        in3.scriptWitness.stack.push_back(ToByteVector(kP2SH.GetPubKey()));
        mtx.vin.push_back(in3);
        prevouts.emplace_back(4 * COIN, GetScriptForDestination(CScriptID(innerWpkh)));
        std::array<unsigned char, 32> sc{};
        std::memcpy(sc.data(), kP2SH.begin(), 32);
        senderScalars.push_back(sc);
    }
    // Input 4: P2TR tweaked even-Y
    {
        const CXOnlyPubKey qXOnly(pubP2TREven.begin() + 1, 32);
        CTxIn in4(COutPoint(uint256S("4444444444444444444444444444444444444444444444444444444444444444"), 0));
        in4.scriptWitness.stack.push_back(std::vector<unsigned char>(64, 0xdd));
        mtx.vin.push_back(in4);
        prevouts.emplace_back(5 * COIN, GetScriptForDestination(WitnessV1Taproot(qXOnly)));
        std::array<unsigned char, 32> sc{};
        BOOST_REQUIRE(silentpayments::PrepareSilentPaymentTaprootInputKey(kP2TREven, false, nullptr, qXOnly, sc));
        senderScalars.push_back(sc);
    }
    // Input 5: P2TR tweaked odd-Y
    {
        const CXOnlyPubKey qXOnly(pubP2TROdd.begin() + 1, 32);
        CTxIn in5(COutPoint(uint256S("5555555555555555555555555555555555555555555555555555555555555555"), 0));
        in5.scriptWitness.stack.push_back(std::vector<unsigned char>(64, 0xee));
        mtx.vin.push_back(in5);
        prevouts.emplace_back(6 * COIN, GetScriptForDestination(WitnessV1Taproot(qXOnly)));
        std::array<unsigned char, 32> sc{};
        BOOST_REQUIRE(silentpayments::PrepareSilentPaymentTaprootInputKey(kP2TROdd, false, nullptr, qXOnly, sc));
        senderScalars.push_back(sc);
    }
    // Input 6: P2TR untweaked (odd-Y) — re-spending a Silent Payment output!
    {
        const CXOnlyPubKey qXOnly(pubP2TRUntweaked.begin() + 1, 32);
        CTxIn in6(COutPoint(uint256S("6666666666666666666666666666666666666666666666666666666666666666"), 0));
        in6.scriptWitness.stack.push_back(std::vector<unsigned char>(64, 0xff));
        mtx.vin.push_back(in6);
        prevouts.emplace_back(7 * COIN, GetScriptForDestination(WitnessV1Taproot(qXOnly)));
        std::array<unsigned char, 32> sc{};
        BOOST_REQUIRE(silentpayments::PrepareSilentPaymentTaprootInputKey(kP2TRUntweaked, true, nullptr, qXOnly, sc));
        senderScalars.push_back(sc);
    }

    // Derive multiple outputs: base (k=0), label 1 (k=1), third-party base, label 0 change (k=2)
    std::vector<silentpayments::SilentPaymentRecipient> recipients = {
        {recvBase, 10 * COIN},
        {labeledAddrs[1], 4 * COIN},
        {thirdBase, 5 * COIN},
        {labeledAddrs[0], 2 * COIN},
    };
    std::vector<silentpayments::SilentPaymentDerivedOutput> derived;
    std::string spErr;
    BOOST_REQUIRE_MESSAGE(silentpayments::CreateSilentPaymentOutputs(mtx.vin, senderScalars, recipients, derived, spErr), spErr);
    BOOST_REQUIRE_EQUAL(derived.size(), 4U);
    BOOST_CHECK_EQUAL(derived[0].k, 0U);
    BOOST_CHECK_EQUAL(derived[1].k, 1U);
    BOOST_CHECK_EQUAL(derived[2].k, 0U);
    BOOST_CHECK_EQUAL(derived[3].k, 2U);

    // Shuffle outputs into tx.vout (plus an unrelated OP_RETURN) to confirm order-independent detection
    mtx.vout.emplace_back(0, CScript() << OP_RETURN << std::vector<unsigned char>{0xde, 0xad});
    mtx.vout.emplace_back(derived[3].amount, derived[3].scriptPubKey); // label 0 (k=2)
    mtx.vout.emplace_back(derived[2].amount, derived[2].scriptPubKey); // third recipient
    mtx.vout.emplace_back(derived[0].amount, derived[0].scriptPubKey); // base (k=0)
    mtx.vout.emplace_back(derived[1].amount, derived[1].scriptPubKey); // label 1 (k=1)

    const CTransaction tx(mtx);

    std::vector<silentpayments::SilentPaymentDetectedOutput> detected;
    BOOST_REQUIRE(silentpayments::ScanTransactionForSilentPayments(
        tx, prevouts, recvScanKey, recvBase.spendPubKey, &recvSpendKey, labelMap, detected));
    BOOST_REQUIRE_EQUAL(detected.size(), 3U);

    BOOST_CHECK_EQUAL(detected[0].voutIndex, 3U);
    BOOST_CHECK_EQUAL(detected[0].k, 0U);
    BOOST_CHECK_EQUAL(detected[0].hasLabel, false);
    BOOST_CHECK_EQUAL(detected[0].amount, 10 * COIN);

    BOOST_CHECK_EQUAL(detected[1].voutIndex, 4U);
    BOOST_CHECK_EQUAL(detected[1].k, 1U);
    BOOST_CHECK_EQUAL(detected[1].hasLabel, true);
    BOOST_CHECK_EQUAL(detected[1].labelIndex, 1U);
    BOOST_CHECK_EQUAL(detected[1].amount, 4 * COIN);

    BOOST_CHECK_EQUAL(detected[2].voutIndex, 1U);
    BOOST_CHECK_EQUAL(detected[2].k, 2U);
    BOOST_CHECK_EQUAL(detected[2].hasLabel, true);
    BOOST_CHECK_EQUAL(detected[2].labelIndex, 0U);
    BOOST_CHECK_EQUAL(detected[2].amount, 2 * COIN);

    // Confirm third recipient also detects its output independently
    std::vector<silentpayments::SilentPaymentDetectedOutput> detThird;
    std::map<CPubKey, silentpayments::SilentPaymentLabelEntry> emptyLabels;
    BOOST_REQUIRE(silentpayments::ScanTransactionForSilentPayments(
        tx, prevouts, thirdScanKey, thirdBase.spendPubKey, &thirdSpendKey, emptyLabels, detThird));
    BOOST_REQUIRE_EQUAL(detThird.size(), 1U);
    BOOST_CHECK_EQUAL(detThird[0].voutIndex, 2U);
    BOOST_CHECK_EQUAL(detThird[0].amount, 5 * COIN);

    // BIP-352 forward-compatibility: adding a witness v2 input must cause scanning to skip entire tx
    CMutableTransaction mtxWit2(tx);
    mtxWit2.vin.emplace_back(COutPoint(uint256S("7777777777777777777777777777777777777777777777777777777777777777"), 0));
    std::vector<CTxOut> prevoutsWit2 = prevouts;
    prevoutsWit2.emplace_back(1 * COIN, CScript() << OP_2 << std::vector<unsigned char>(32, 0x11));
    CPubKey dummySum;
    BOOST_CHECK(!silentpayments::ExtractEligibleInputPubKeySum(CTransaction(mtxWit2), prevoutsWit2, dummySum));
    std::vector<silentpayments::SilentPaymentDetectedOutput> detWit2;
    BOOST_CHECK(!silentpayments::ScanTransactionForSilentPayments(
        CTransaction(mtxWit2), prevoutsWit2, recvScanKey, recvBase.spendPubKey, &recvSpendKey, labelMap, detWit2));
}

BOOST_AUTO_TEST_CASE(sp_untweaked_taproot_spend_verify)
{
    // Derive a Silent Payment output and verify CKey::SignSchnorr via TaprootSpendInfo(untweakedOutputKey=true)
    CKey scanKey, spendKey, inputKey;
    scanKey.MakeNewKey(true);
    spendKey.MakeNewKey(true);
    inputKey.MakeNewKey(true);

    silentpayments::SilentPaymentAddress addr{0, scanKey.GetPubKey(), spendKey.GetPubKey()};
    CMutableTransaction fundingTx;
    fundingTx.vin.emplace_back(COutPoint(GetRandHash(), 0));
    fundingTx.vin[0].scriptWitness.stack.push_back(std::vector<unsigned char>(64, 0x42));
    fundingTx.vin[0].scriptWitness.stack.push_back(ToByteVector(inputKey.GetPubKey()));

    std::vector<CTxOut> fundingPrevouts = {
        CTxOut(20 * COIN, GetScriptForDestination(WitnessV0KeyHash(inputKey.GetPubKey().GetID())))
    };
    std::array<unsigned char, 32> scalar{};
    std::memcpy(scalar.data(), inputKey.begin(), 32);

    std::vector<silentpayments::SilentPaymentDerivedOutput> derived;
    std::string spErr;
    BOOST_REQUIRE_MESSAGE(silentpayments::CreateSilentPaymentOutputs(
        fundingTx.vin, {scalar}, {{addr, 15 * COIN}}, derived, spErr), spErr);
    fundingTx.vout.emplace_back(15 * COIN, derived[0].scriptPubKey);

    std::map<CPubKey, silentpayments::SilentPaymentLabelEntry> noLabels;
    std::vector<silentpayments::SilentPaymentDetectedOutput> detected;
    BOOST_REQUIRE(silentpayments::ScanTransactionForSilentPayments(
        CTransaction(fundingTx), fundingPrevouts, scanKey, addr.spendPubKey, &spendKey, noLabels, detected));
    BOOST_REQUIRE_EQUAL(detected.size(), 1U);

    // Build spend transaction consuming fundingTx:0
    CKey destKey;
    destKey.MakeNewKey(true);
    CMutableTransaction spendTx;
    spendTx.vin.emplace_back(COutPoint(fundingTx.GetHash(), 0));
    spendTx.vout.emplace_back(14 * COIN, GetScriptForDestination(destKey.GetPubKey().GetID()));

    const CTransaction spendConst(spendTx);
    PrecomputedTransactionData precom(spendConst);
    precom.Init(spendConst, std::vector<CTxOut>{fundingTx.vout[0]});

    // Sign with untweakedOutputKey=true -> VerifyScript MUST succeed under Taproot flags
    CBasicKeyStore ksUntweaked;
    BOOST_REQUIRE(ksUntweaked.AddKey(detected[0].derivedSpendKey));
    TaprootSpendInfo spInfo;
    spInfo.internalKeyID = detected[0].derivedSpendKey.GetPubKey().GetID();
    spInfo.internalPubKey = detected[0].outputXOnly;
    spInfo.hasMerkleRoot = false;
    spInfo.untweakedOutputKey = true;
    BOOST_REQUIRE(ksUntweaked.AddTaprootSpendInfo(detected[0].outputXOnly, spInfo));

    SignatureData sigUntweaked;
    BOOST_REQUIRE(ProduceSignature(
        TransactionSignatureCreator(&ksUntweaked, &spendConst, 0, fundingTx.vout[0].nValue, precom, SIGHASH_ALL),
        fundingTx.vout[0].scriptPubKey,
        sigUntweaked));

    CMutableTransaction signedUntweakedTx(spendConst);
    UpdateTransaction(signedUntweakedTx, 0, sigUntweaked);
    const CTransaction signedUntweakedConst(signedUntweakedTx);

    const unsigned int verifyFlags = SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_WITNESS | SCRIPT_VERIFY_TAPROOT | SCRIPT_VERIFY_TAPROOT_BIP341;
    ScriptError serror = SCRIPT_ERR_OK;
    BOOST_CHECK_MESSAGE(
        VerifyScript(signedUntweakedConst.vin[0].scriptSig,
                     fundingTx.vout[0].scriptPubKey,
                     &signedUntweakedConst.vin[0].scriptWitness,
                     verifyFlags,
                     TransactionSignatureChecker(&signedUntweakedConst, 0, fundingTx.vout[0].nValue, precom),
                     &serror),
        ScriptErrorString(serror));
    BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_OK);

    // Contrast: signing with standard BIP-341 tweaked keypath (untweakedOutputKey=false) MUST fail!
    TaprootSpendInfo tweakedInfo = spInfo;
    tweakedInfo.untweakedOutputKey = false;
    BOOST_REQUIRE(ksUntweaked.AddTaprootSpendInfo(detected[0].outputXOnly, tweakedInfo));
    SignatureData sigTweaked;
    BOOST_CHECK(!ProduceSignature(
        TransactionSignatureCreator(&ksUntweaked, &spendConst, 0, fundingTx.vout[0].nValue, precom, SIGHASH_ALL),
        fundingTx.vout[0].scriptPubKey,
        sigTweaked));
    std::vector<unsigned char> rawTweakedSig;
    BOOST_REQUIRE(TransactionSignatureCreator(&ksUntweaked, &spendConst, 0, fundingTx.vout[0].nValue, precom, SIGHASH_ALL)
                      .CreateSig(rawTweakedSig, spInfo.internalKeyID, fundingTx.vout[0].scriptPubKey, SIGVERSION_TAPROOT));
    CMutableTransaction signedTweakedTx(spendConst);
    signedTweakedTx.vin[0].scriptWitness.stack = {rawTweakedSig};
    const CTransaction signedTweakedConst(signedTweakedTx);
    ScriptError serrorFail = SCRIPT_ERR_OK;
    BOOST_CHECK(!VerifyScript(signedTweakedConst.vin[0].scriptSig,
                              fundingTx.vout[0].scriptPubKey,
                              &signedTweakedConst.vin[0].scriptWitness,
                              verifyFlags,
                              TransactionSignatureChecker(&signedTweakedConst, 0, fundingTx.vout[0].nValue, precom),
                              &serrorFail));
}

BOOST_AUTO_TEST_SUITE_END()

#ifdef ENABLE_WALLET
BOOST_FIXTURE_TEST_SUITE(silentpayments_wallet_tests, WalletTestingSetup)

BOOST_AUTO_TEST_CASE(sp_wallet_rpc_detect_persist_and_spend)
{
    BOOST_REQUIRE(pwalletMain != nullptr);
    {
        LOCK(pwalletMain->cs_wallet);
        if (!pwalletMain->IsHDEnabled()) {
            BOOST_REQUIRE(pwalletMain->SetupSPKM(true));
        }
    }

    // 1. Derive base + labeled BIP-352 addresses via RPC
    const UniValue baseRes = CallSPRPC("getsilentpaymentaddress", UniValue(UniValue::VARR));
    const std::string baseAddr = find_value(baseRes, "address").get_str();
    BOOST_CHECK_EQUAL(find_value(baseRes, "hrp").get_str(), Params().SilentPaymentHRP());
    BOOST_CHECK_EQUAL(find_value(baseRes, "labeled").get_bool(), false);

    UniValue lblParams(UniValue::VARR);
    lblParams.push_back(1);
    lblParams.push_back("donations");
    const UniValue lblRes = CallSPRPC("getsilentpaymentaddress", lblParams);
    const std::string lblAddr = find_value(lblRes, "address").get_str();
    BOOST_CHECK_EQUAL(find_value(lblRes, "labeled").get_bool(), true);
    BOOST_CHECK_EQUAL(find_value(lblRes, "label_index").get_int(), 1);
    BOOST_CHECK_EQUAL(find_value(lblRes, "label").get_str(), "donations");
    BOOST_CHECK(lblAddr != baseAddr);

    // 2. Construct external funding tx sending 25 KRISTA to labeled SP address
    silentpayments::SilentPaymentAddress parsedLbl;
    std::string spErr;
    BOOST_REQUIRE(silentpayments::DecodeSilentPaymentAddress(lblAddr, Params().SilentPaymentHRP(), parsedLbl, spErr));

    CKey senderKey;
    senderKey.MakeNewKey(true);
    CMutableTransaction txFund;
    txFund.vin.emplace_back(COutPoint(GetRandHash(), 0));
    txFund.vin[0].scriptWitness.stack.push_back(std::vector<unsigned char>(64, 0x33));
    txFund.vin[0].scriptWitness.stack.push_back(ToByteVector(senderKey.GetPubKey()));
    std::vector<CTxOut> fundPrevouts = {
        CTxOut(30 * COIN, GetScriptForDestination(WitnessV0KeyHash(senderKey.GetPubKey().GetID())))
    };
    std::array<unsigned char, 32> senderScalar{};
    std::memcpy(senderScalar.data(), senderKey.begin(), 32);

    std::vector<silentpayments::SilentPaymentDerivedOutput> derivedOuts;
    BOOST_REQUIRE_MESSAGE(silentpayments::CreateSilentPaymentOutputs(
        txFund.vin, {senderScalar}, {{parsedLbl, 25 * COIN}}, derivedOuts, spErr), spErr);
    txFund.vout.emplace_back(25 * COIN, derivedOuts[0].scriptPubKey);
    const CTransaction txFundConst(txFund);

    // Feed into wallet via AddToWalletIfInvolvingMe with explicit prevouts (and seed pcoinsTip so coin counts as spendable!)
    {
        LOCK2(cs_main, pwalletMain->cs_wallet);
        BOOST_REQUIRE(pwalletMain->AddToWalletIfInvolvingMe(txFundConst, nullptr, -1, true, &fundPrevouts));
        BOOST_CHECK(pwalletMain->IsMine(txFundConst.vout[0]) == ISMINE_SPENDABLE);
        BOOST_CHECK(!pwalletMain->IsChange(txFundConst.vout[0]));
        BOOST_CHECK_EQUAL(pwalletMain->mapAddressBook[WitnessV1Taproot(derivedOuts[0].outputXOnly)].name, "donations");

        // Mark txFundConst as confirmed in wallet and pcoinsTip so CreateTransaction & SendSilentPayment can spend it
        auto wIt = pwalletMain->mapWallet.find(txFundConst.GetHash());
        BOOST_REQUIRE(wIt != pwalletMain->mapWallet.end());
        if (chainActive.Tip() != nullptr) {
            wIt->second.hashBlock = chainActive.Tip()->GetBlockHash();
            wIt->second.nIndex = 0;
        }
    }
    const COutPoint receivedOut(txFundConst.GetHash(), 0);
    pcoinsTip->AddCoin(receivedOut, Coin(txFundConst.vout[0], 1, false, false), true);
    pcoinsTip->Flush();

    // 3. Reload wallet DB from mock bitdb and confirm "spmeta", "splabel", and "spkey" survive restart!
    bitdb.Flush(false);
    {
        std::unique_ptr<CWallet> reloaded(new CWallet("test_wallet.dat"));
        bool firstRun = false;
        BOOST_REQUIRE_EQUAL(reloaded->LoadWallet(firstRun), DB_LOAD_OK);
        LOCK(reloaded->cs_wallet);
        BOOST_CHECK(reloaded->IsSilentPaymentsEnabled());
        std::string reloadedBaseAddr, err;
        silentpayments::SilentPaymentAddress reloadedParsed;
        BOOST_REQUIRE(reloaded->GetSilentPaymentAddress(false, 0, "", reloadedBaseAddr, reloadedParsed, err));
        BOOST_CHECK_EQUAL(reloadedBaseAddr, baseAddr);
        BOOST_CHECK_EQUAL(reloaded->mapSPLabels[1], "donations");

        TaprootSpendInfo loadedTapInfo;
        BOOST_REQUIRE(reloaded->GetTaprootSpendInfo(derivedOuts[0].outputXOnly, loadedTapInfo));
        BOOST_CHECK_EQUAL(loadedTapInfo.untweakedOutputKey, true);
        BOOST_CHECK(reloaded->IsMine(txFundConst.vout[0]) == ISMINE_SPENDABLE);
    }

    // 4. Spend the received Silent Payment UTXO to another Silent Payment address using SendSilentPayment (tests P2TR untweaked input!)
    const UniValue thirdSP = CallSPRPC("getsilentpaymentaddress", UniValue(UniValue::VARR));
    silentpayments::SilentPaymentAddress parsedSelf;
    BOOST_REQUIRE(silentpayments::DecodeSilentPaymentAddress(
        find_value(thirdSP, "address").get_str(), Params().SilentPaymentHRP(), parsedSelf, spErr));

    CWalletTx spendWtx;
    CScript spendDerivedScript;
    CAmount spendFee = 0;
    std::string sendErr;
    BOOST_REQUIRE_MESSAGE(pwalletMain->SendSilentPayment(
        parsedSelf, 10 * COIN, false, "spend-sp-utxo", "self", nullptr, spendWtx, spendDerivedScript, spendFee, sendErr),
        sendErr);
    BOOST_CHECK(spendFee > 0);
    BOOST_REQUIRE_EQUAL(spendWtx.vin.size(), 1U);
    BOOST_CHECK(spendWtx.vin[0].prevout == receivedOut);

    // Verify script on the real signed spending transaction passes Taproot consensus flags!
    PrecomputedTransactionData precom(spendWtx);
    precom.Init(spendWtx, std::vector<CTxOut>{txFundConst.vout[0]});
    ScriptError serror = SCRIPT_ERR_OK;
    BOOST_CHECK_MESSAGE(
        VerifyScript(spendWtx.vin[0].scriptSig,
                     txFundConst.vout[0].scriptPubKey,
                     &spendWtx.vin[0].scriptWitness,
                     SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_WITNESS | SCRIPT_VERIFY_TAPROOT | SCRIPT_VERIFY_TAPROOT_BIP341,
                     TransactionSignatureChecker(&spendWtx, 0, txFundConst.vout[0].nValue, precom),
                     &serror),
        ScriptErrorString(serror));

    // And confirm wallet also detected the self-sent Silent Payment output!
    {
        LOCK(pwalletMain->cs_wallet);
        bool fFoundDerived = false;
        bool fFoundChange = false;
        for (const CTxOut& out : spendWtx.vout) {
            if (out.scriptPubKey == spendDerivedScript) {
                BOOST_CHECK(pwalletMain->IsMine(out) == ISMINE_SPENDABLE);
                fFoundDerived = true;
            } else {
                BOOST_CHECK_EQUAL(out.scriptPubKey.size(), 34U);
                BOOST_CHECK_EQUAL(out.scriptPubKey[0], OP_1);
                BOOST_CHECK_EQUAL(out.scriptPubKey[1], 32);
                BOOST_CHECK(pwalletMain->IsMine(out) == ISMINE_SPENDABLE);
                BOOST_CHECK(pwalletMain->IsChange(out));
                TaprootSpendInfo chgInfo;
                const CXOnlyPubKey chgXOnly(&out.scriptPubKey[2], 32);
                BOOST_REQUIRE(pwalletMain->GetTaprootSpendInfo(chgXOnly, chgInfo));
                BOOST_CHECK_EQUAL(chgInfo.untweakedOutputKey, true);
                fFoundChange = true;
            }
        }
        BOOST_CHECK(fFoundDerived);
        BOOST_CHECK(fFoundChange);
    }

    // 5. scansilentpayments on genesis-only chain returns 0 outputs without error
    const UniValue scanRes = CallSPRPC("scansilentpayments", UniValue(UniValue::VARR));
    BOOST_CHECK(find_value(scanRes, "outputs_found").get_int() >= 0);

    // Clean up seeded coin in pcoinsTip
    pcoinsTip->SpendCoin(receivedOut);
    pcoinsTip->Flush();
}

BOOST_AUTO_TEST_CASE(wave3b_silentpayments_wallet_regressions)
{
    // 1. Reserved label index 0: rejected externally (default/RPC), allowed internally
    {
        LOCK(pwalletMain->cs_wallet);
        std::string addr, err;
        silentpayments::SilentPaymentAddress parsed;
        BOOST_CHECK(!pwalletMain->GetSilentPaymentAddress(true, 0, "reserved", addr, parsed, err));
        BOOST_CHECK(pwalletMain->GetSilentPaymentAddress(true, 0, "change", addr, parsed, err, /*allowReservedChange=*/true));
    }
    {
        UniValue zeroParams(UniValue::VARR);
        zeroParams.push_back(0);
        bool threw = false;
        try {
            (void)CallSPRPC("getsilentpaymentaddress", zeroParams);
        } catch (const UniValue&) {
            threw = true;
        }
        BOOST_CHECK(threw);
    }

    // 2. EncryptWallet rotates SP keys if no received SP outputs exist, and preserves if any exist
    boost::system::error_code ecClean;
    const std::string tag = GetRandHash().GetHex().substr(0, 10);
    const std::string nameA = "sp_enc_rot_" + tag;
    const std::string nameB = "sp_enc_keep_" + tag;
    std::string warn, err;
    int rpcErr = 0;

    std::shared_ptr<CWallet> wA = g_wallet_manager.CreateWallet(
        nameA, false, false, SecureString(), false, false, false,
        WalletDBBackend::SQLITE, warn, err, rpcErr);
    BOOST_REQUIRE_MESSAGE(wA != nullptr, err);
    {
        LOCK(wA->cs_wallet);
        if (!wA->IsHDEnabled()) {
            BOOST_REQUIRE(wA->SetupSPKM(true));
        }
        BOOST_REQUIRE_MESSAGE(wA->InitSilentPaymentKeys(err), err);
        const CPubKey origScan = wA->m_sp_meta.scanPubKey;
        BOOST_REQUIRE(wA->EncryptWallet(SecureString("SpPassA#2026!")));
        BOOST_CHECK(wA->IsSilentPaymentsEnabled());
        BOOST_CHECK(wA->m_sp_meta.scanPubKey != origScan);
    }
    wA.reset();

    std::shared_ptr<CWallet> wB = g_wallet_manager.CreateWallet(
        nameB, false, false, SecureString(), false, false, false,
        WalletDBBackend::SQLITE, warn, err, rpcErr);
    BOOST_REQUIRE_MESSAGE(wB != nullptr, err);
    {
        LOCK(wB->cs_wallet);
        if (!wB->IsHDEnabled()) {
            BOOST_REQUIRE(wB->SetupSPKM(true));
        }
        BOOST_REQUIRE_MESSAGE(wB->InitSilentPaymentKeys(err), err);
        const CPubKey origScan = wB->m_sp_meta.scanPubKey;

        CKey spOutKey;
        spOutKey.MakeNewKey(true);
        const CPubKey spOutPub = spOutKey.GetPubKey();
        const CXOnlyPubKey spXOnly(spOutPub.begin() + 1, 32);
        BOOST_REQUIRE(wB->AddSilentPaymentOutputKey(spOutKey, spXOnly, false, 0));

        BOOST_REQUIRE(wB->EncryptWallet(SecureString("SpPassB#2026!")));
        BOOST_CHECK(wB->IsSilentPaymentsEnabled());
        BOOST_CHECK(wB->m_sp_meta.scanPubKey == origScan);
    }
    wB.reset();

    g_wallet_manager.UnloadWallet(nameA, warn, err, rpcErr);
    g_wallet_manager.UnloadWallet(nameB, warn, err, rpcErr);
    g_sqlitedb.Flush(true);
    fs::remove_all(GetDataDir() / nameA, ecClean);
    fs::remove_all(GetDataDir() / nameB, ecClean);
}

BOOST_AUTO_TEST_SUITE_END()
#endif
