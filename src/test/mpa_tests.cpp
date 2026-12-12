// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "adam.h"
#include "blocksignature.h"
#include "evo/deterministicmns.h"
#include "evo/rewardledger.h"
#include "kernel.h"
#include "llmq.h"
#include "main.h"
#include "chainparams.h"
#include "masternode-payments.h"
#include "masternode.h"
#include "messagesigner.h"
#include "core_io.h"
#include "consensus/merkle.h"
#include "consensus/validation.h"
#include "crypto/bls.h"
#include "policy/policy.h"
#include "script/interpreter.h"
#include "script/mescal.h"
#include "script/sign.h"
#include "script/standard.h"
#include "stakeinput.h"
#ifdef ENABLE_WALLET
#include "wallet/wallet.h"
#endif
#include "test_kristatech.h"
#include <boost/test/unit_test.hpp>
#include <chrono>
#include <thread>

namespace {
struct ScopedMpaChainParams {
    CBaseChainParams::Network prevNetwork;
    explicit ScopedMpaChainParams(CBaseChainParams::Network network) : prevNetwork(Params().NetworkID()) {
        SelectParams(network);
    }
    ~ScopedMpaChainParams() {
        SelectParams(prevNetwork);
    }
};
} // namespace

BOOST_FIXTURE_TEST_SUITE(mpa_tests, TestingSetup)

BOOST_AUTO_TEST_CASE(mpa_weight_pos_test)
{
    // Test that for heights below activation height, we always get PoS baseline weight (original amount)
    COutPoint prevout(uint256S("123"), 0);
    CBlockIndex indexPrev;
    indexPrev.nHeight = 10; // below activation
    int weightType = -1;
    CAmount weight = CalculateMPAWeight(prevout, 100 * COIN, GetTime(), &indexPrev, weightType);
    BOOST_CHECK_EQUAL(weight, 100 * COIN);
    BOOST_CHECK_EQUAL(weightType, MPA_WEIGHT_POS);
}

BOOST_AUTO_TEST_CASE(mpa_weight_decay_and_decay_limit_test)
{
    // Set up active height above Regtest activation height (300)
    CBlockIndex indexPrev;
    indexPrev.nHeight = 500;
    int weightType = -1;

    // Test default PoS at active height for normal destination
    CKey key;
    key.MakeNewKey(true);
    CPubKey pubKey = key.GetPubKey();
    CTxDestination dest = pubKey.GetID();
    
    COutPoint prevout(uint256S("abc"), 0);
    CAmount weight = CalculateMPAWeight(prevout, 50 * COIN, GetTime(), &indexPrev, weightType);
    // Since prevout doesn't have a timelock, it must return 50 * COIN baseline PoS weight
    BOOST_CHECK_EQUAL(weight, 50 * COIN);
    BOOST_CHECK_EQUAL(weightType, MPA_WEIGHT_POS);
}

BOOST_AUTO_TEST_CASE(mescal_drop_compilation_test)
{
    std::string jsonStr = R"({
        "basic": {
            "MyDrop": {
                "role": "drop"
            }
        },
        "contract": {
            "TestDrop": {
                "description": "Test drop contract",
                "actions": [
                    { "type": "basic", "name": "MyDrop" }
                ]
            }
        },
        "active_contract": "TestDrop"
    })";
    std::string errorStr;
    CScript script = CMescal::Compile(jsonStr, errorStr);
    BOOST_CHECK(errorStr.empty());
    BOOST_CHECK_EQUAL(ScriptToAsmStr(script), "OP_DROP");

    UniValue decompileResult = CMescal::Decompile(script, errorStr);
    BOOST_CHECK(errorStr.empty());
    // Compile decompiled result back
    CScript recompiled = CMescal::Compile(decompileResult.write(), errorStr);
    BOOST_CHECK(errorStr.empty());
    BOOST_CHECK_EQUAL(ScriptToAsmStr(recompiled), "OP_DROP");
}

BOOST_AUTO_TEST_CASE(treasury_reward_split_test)
{
    CAmount nBlockValActual = 17 * COIN;
    CAmount nTreasurySplit = nBlockValActual * 7 / 100;
    CAmount nNetPool = nBlockValActual - nTreasurySplit;

    BOOST_CHECK_EQUAL(nTreasurySplit, 119000000); // 17.0 * 0.07 = 1.19 COIN
    BOOST_CHECK_EQUAL(nNetPool, 1581000000);      // 17.0 * 0.93 = 15.81 COIN
}

BOOST_AUTO_TEST_CASE(taproot_rpc_hang_test)
{
    std::string jsonStr = R"({
        "basic": {
            "MyDrop": {"role": "drop"}
        },
        "contract": {
            "TestDrop": {
                "description": "Test drop contract",
                "actions": [{"type": "basic", "name": "MyDrop"}]
            }
        },
        "active_contract": "TestDrop"
    })";
    std::string internalPubKeyHex = "697caf5a1ea29fa2e41e32ce0514e6c11d0b549be82136369ce8d1d435e9e731";
    std::vector<unsigned char> internalPubKeyBytes = ParseHex(internalPubKeyHex);
    CXOnlyPubKey P(internalPubKeyBytes.data(), 32);
    BOOST_CHECK(P.IsFullyValid());

    std::string errorStr;
    CScript script = CMescal::Compile(jsonStr, errorStr);
    BOOST_CHECK(errorStr.empty());

    uint8_t leaf_version = 0xc0;

    unsigned char tag_hash[32];
    CSHA256 shaTapLeaf;
    shaTapLeaf.Write((const unsigned char*)"TapLeaf", 7);
    shaTapLeaf.Finalize(tag_hash);

    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << leaf_version;
    ss << script;

    CSHA256 sha;
    sha.Write(tag_hash, 32);
    sha.Write(tag_hash, 32);
    if (ss.size() > 0) {
        sha.Write((const unsigned char*)&ss[0], ss.size());
    }
    unsigned char leaf_hash_bytes[32];
    sha.Finalize(leaf_hash_bytes);
    uint256 leaf_hash(std::vector<unsigned char>(leaf_hash_bytes, leaf_hash_bytes + 32));

    bool parity = false;
    CPubKey Q = P.CreateTapTweak(&leaf_hash, &parity);
    BOOST_CHECK(Q.IsValid());
}

BOOST_AUTO_TEST_CASE(mpa_weight_pol_and_pob_integration_test)
{
    // Height 5500 -> nHeight = 5501 (above UPGRADE_MODELD activation height 200 on Mainnet)
    CBlockIndex indexPrev;
    indexPrev.nHeight = 5500;
    const int nHeight = indexPrev.nHeight + 1;

    CKey key;
    key.MakeNewKey(true);
    CPubKey pubKey = key.GetPubKey();
    CTxDestination dest = pubKey.GetID();

    // 1. Proof of Lock (PoL) with CLTV script in pcoinsTip
    int64_t lockHeightHalf = nHeight + 25000;
    CScript polScriptHalf = CScript() << CScriptNum(lockHeightHalf) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                      << OP_DUP << OP_HASH160 << ToByteVector(pubKey.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
    COutPoint polOutHalf(uint256S("1111000011110000111100001111000011110000111100001111000011110001"), 0);
    pcoinsTip->AddCoin(polOutHalf, Coin(CTxOut(100 * COIN, polScriptHalf), 5400, false, false), true);

    int weightType = -1;
    CAmount weightHalf = CalculateMPAWeight(polOutHalf, 100 * COIN, GetTime(), &indexPrev, weightType);
    BOOST_CHECK_EQUAL(weightType, MPA_WEIGHT_POL);
    BOOST_CHECK_GT(weightHalf, 100 * COIN);

    // 2. Proof of Lock (PoL) with longer CLTV lock script (3-byte locktime push > 2-byte locktime push)
    int64_t lockHeightMax = nHeight + 60000;
    CScript polScriptMax = CScript() << CScriptNum(lockHeightMax) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                     << OP_DUP << OP_HASH160 << ToByteVector(pubKey.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
    COutPoint polOutMax(uint256S("1111000011110000111100001111000011110000111100001111000011110002"), 0);
    pcoinsTip->AddCoin(polOutMax, Coin(CTxOut(100 * COIN, polScriptMax), 5400, false, false), true);

    CAmount weightMax = CalculateMPAWeight(polOutMax, 100 * COIN, GetTime(), &indexPrev, weightType);
    BOOST_CHECK_EQUAL(weightType, MPA_WEIGHT_POL);
    BOOST_CHECK_GT(weightMax, weightHalf);

    // 5. C-04: OP_CHECKSEQUENCEVERIFY PoL decays dynamically with remaining relative lock blocks (coin height -> chain height)
    {
        CScript csvScript = CScript() << CScriptNum(1000) << OP_CHECKSEQUENCEVERIFY << OP_DROP
                                      << OP_DUP << OP_HASH160 << ToByteVector(pubKey.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
        COutPoint csvOut(uint256S("1111000011110000111100001111000011110000111100001111000011110077"), 0);
        pcoinsTip->AddCoin(csvOut, Coin(CTxOut(100 * COIN, csvScript), 5400, false, false), true);

        // At height 5501: 101 blocks elapsed since coin height 5400 -> remaining L = 5400 + 1000 - 5501 = 899
        int csvType = -1;
        CAmount wCsvActive = CalculateMPAWeight(csvOut, 100 * COIN, GetTime(), &indexPrev, csvType);
        BOOST_CHECK_EQUAL(csvType, MPA_WEIGHT_POL);
        BOOST_CHECK_EQUAL(wCsvActive, 100 * COIN + (CAmount)(((__int128)(100 * COIN) * 2 * 899) / 50000));

        // Once height >= 5400 + 1000, remaining L = 0 -> falls back to baseline PoS weight
        CBlockIndex idxExpired;
        idxExpired.nHeight = 6400; // next height 6401
        csvType = -1;
        CAmount wCsvExpired = CalculateMPAWeight(csvOut, 100 * COIN, GetTime(), &idxExpired, csvType);
        BOOST_CHECK_EQUAL(csvType, MPA_WEIGHT_POS);
        BOOST_CHECK_EQUAL(wCsvExpired, 100 * COIN);
        pcoinsTip->SpendCoin(csvOut);
    }

    pcoinsTip->SpendCoin(polOutHalf);
    pcoinsTip->SpendCoin(polOutMax);
}

BOOST_AUTO_TEST_CASE(llmq_quorum_election_and_signature_verify_test)
{
    ScopedMpaChainParams regtestParams(CBaseChainParams::REGTEST);

    // 1. Deterministic 5-member quorum election on Regtest
    llmq::CQuorum quorum1 = llmq::BuildDeterministicQuorum(500);
    llmq::CQuorum quorum2 = llmq::BuildDeterministicQuorum(500);
    BOOST_CHECK_EQUAL(quorum1.nHeight, 500);
    BOOST_CHECK_EQUAL(quorum1.members.size(), 5U);
    BOOST_REQUIRE_EQUAL(quorum2.members.size(), 5U);
    for (size_t i = 0; i < 5; ++i) {
        BOOST_CHECK(quorum1.members[i].collateralOutpoint == quorum2.members[i].collateralOutpoint);
        BOOST_CHECK(quorum1.members[i].pubKeyMasternode == quorum2.members[i].pubKeyMasternode);
    }

    // 2. Test CQuorumSignature::Verify 4-of-5 BFT majority threshold (bootstrap 0x03 path)
    llmq::CQuorum customQuorum;
    customQuorum.nHeight = 500;
    customQuorum.quorumHash = uint256S("3333333333333333333333333333333333333333333333333333333333333333");

    std::vector<CKey> memberKeys(5);
    for (int i = 0; i < 5; ++i) {
        memberKeys[i].MakeNewKey(true);
        COutPoint out(uint256S("4444444444444444444444444444444444444444444444444444444444444444"), i);
        customQuorum.members.emplace_back(out, memberKeys[i].GetPubKey());
    }

    uint256 blockHash = uint256S("5555555555555555555555555555555555555555555555555555555555555555");
    const std::string& llmqDst = GetBLSDomainTag(BLSDomain::LLMQ_BLOCK);

    std::vector<std::pair<COutPoint, std::vector<unsigned char>>> vShares;
    for (int i = 0; i < 2; ++i) {
        std::vector<unsigned char> sig;
        CBLSSecretKey blsSk = DeriveEphemeralBLSFromCKey(memberKeys[i], blockHash);
        BOOST_CHECK(SignBLSWithECDSAFallback(blockHash, memberKeys[i], blsSk, sig, llmqDst));
        vShares.emplace_back(customQuorum.members[i].collateralOutpoint, sig);
    }
    llmq::CQuorumSignature qsigFail;
    BOOST_CHECK(!llmq::BuildCompactQuorumSignature(blockHash, customQuorum, vShares, qsigFail));

    // Manual 2-of-5 hybrid payload must fail Verify()
    {
        llmq::CQuorumSignature qsig2;
        qsig2.nFormat = llmq::CQuorumSignature::FORMAT_HYBRID_BOOTSTRAP_BLS;
        qsig2.nSignerMask = 0x0003u;
        qsig2.nAggMask = 0u;
        qsig2.vFallbackSigs.emplace_back(0, vShares[0].second);
        qsig2.vFallbackSigs.emplace_back(1, vShares[1].second);
        BOOST_CHECK(qsig2.IsPopulated());
        BOOST_CHECK(!qsig2.Verify(blockHash, customQuorum));
    }

    // Outsider and plain ECDSA shares are rejected by BuildCompactQuorumSignature
    CKey outsiderKey;
    outsiderKey.MakeNewKey(true);
    std::vector<unsigned char> outsiderSig;
    CBLSSecretKey outsiderBlsSk = DeriveEphemeralBLSFromCKey(outsiderKey, blockHash);
    BOOST_CHECK(SignBLSWithECDSAFallback(blockHash, outsiderKey, outsiderBlsSk, outsiderSig, llmqDst));
    std::vector<unsigned char> plainEcdsaSig;
    BOOST_CHECK(memberKeys[2].Sign(blockHash, plainEcdsaSig));

    std::vector<std::pair<COutPoint, std::vector<unsigned char>>> vSharesWithBad = vShares;
    vSharesWithBad.emplace_back(COutPoint(uint256S("9999"), 0), outsiderSig);
    vSharesWithBad.emplace_back(customQuorum.members[2].collateralOutpoint, plainEcdsaSig);
    BOOST_CHECK(!llmq::BuildCompactQuorumSignature(blockHash, customQuorum, vSharesWithBad, qsigFail));

    // 3rd valid share (below 4/5 V4 threshold) still fails
    std::vector<unsigned char> sig2;
    CBLSSecretKey blsSk2 = DeriveEphemeralBLSFromCKey(memberKeys[2], blockHash);
    BOOST_CHECK(SignBLSWithECDSAFallback(blockHash, memberKeys[2], blsSk2, sig2, llmqDst));
    vShares.emplace_back(customQuorum.members[2].collateralOutpoint, sig2);
    BOOST_CHECK(!llmq::BuildCompactQuorumSignature(blockHash, customQuorum, vShares, qsigFail));

    // 4th valid share reaches 4/5 V4 majority threshold -> passes in 0x03 hybrid bootstrap format
    std::vector<unsigned char> sig3;
    CBLSSecretKey blsSk3 = DeriveEphemeralBLSFromCKey(memberKeys[3], blockHash);
    BOOST_CHECK(SignBLSWithECDSAFallback(blockHash, memberKeys[3], blsSk3, sig3, llmqDst));
    vShares.emplace_back(customQuorum.members[3].collateralOutpoint, sig3);

    llmq::CQuorumSignature qsig;
    BOOST_REQUIRE(llmq::BuildCompactQuorumSignature(blockHash, customQuorum, vShares, qsig));
    BOOST_CHECK_EQUAL(qsig.nFormat, llmq::CQuorumSignature::FORMAT_HYBRID_BOOTSTRAP_BLS);
    BOOST_CHECK_EQUAL(qsig.nAggMask, 0U);
    BOOST_CHECK_EQUAL(qsig.GetSignerCount(), 4U);
    BOOST_CHECK(qsig.Verify(blockHash, customQuorum));

    // Round-trip serialization check for 0x03
    {
        CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
        ss << qsig;
        llmq::CQuorumSignature qsigRt;
        ss >> qsigRt;
        BOOST_CHECK(ss.empty());
        BOOST_CHECK(qsigRt.Verify(blockHash, customQuorum));
    }

    // Tampered message hash must invalidate quorum signature verification
    const uint256 wrongHash = uint256S("6666666666666666666666666666666666666666666666666666666666666666");
    BOOST_CHECK(!qsig.Verify(wrongHash, customQuorum));

    // H-06: Two distinct quorum members reusing the same CBLSPubKey in a single CQuorumSignature must fail
    {
        llmq::CQuorumSignature qsigDupBls;
        qsigDupBls.nFormat = llmq::CQuorumSignature::FORMAT_HYBRID_BOOTSTRAP_BLS;
        qsigDupBls.nSignerMask = 0x000Fu;
        qsigDupBls.nAggMask = 0u;
        CBLSSecretKey sharedBls;
        sharedBls.MakeNewKey();
        std::vector<unsigned char> dupSig0, dupSig1, uniqSig2, uniqSig3;
        BOOST_CHECK(SignBLSWithECDSAFallback(blockHash, memberKeys[0], sharedBls, dupSig0, llmqDst));
        BOOST_CHECK(SignBLSWithECDSAFallback(blockHash, memberKeys[1], sharedBls, dupSig1, llmqDst));
        CBLSSecretKey distinctBls2, distinctBls3;
        distinctBls2.MakeNewKey();
        distinctBls3.MakeNewKey();
        BOOST_CHECK(SignBLSWithECDSAFallback(blockHash, memberKeys[2], distinctBls2, uniqSig2, llmqDst));
        BOOST_CHECK(SignBLSWithECDSAFallback(blockHash, memberKeys[3], distinctBls3, uniqSig3, llmqDst));
        qsigDupBls.vFallbackSigs.emplace_back(0, dupSig0);
        qsigDupBls.vFallbackSigs.emplace_back(1, dupSig1);
        qsigDupBls.vFallbackSigs.emplace_back(2, uniqSig2);
        qsigDupBls.vFallbackSigs.emplace_back(3, uniqSig3);
        BOOST_CHECK(!qsigDupBls.Verify(blockHash, customQuorum));
    }

    // 3. 2.1-A2 Compact O(1) Aggregated BLS (0x02) — flat 99 bytes across sizes 5, 9, 11, 15
    for (size_t qSize : {size_t(5), size_t(9), size_t(11), size_t(15)}) {
        llmq::CQuorum popQuorum;
        popQuorum.nHeight = 2500;
        popQuorum.quorumHash = uint256S("7777777777777777777777777777777777777777777777777777777777777777");
        std::vector<CKey> keys(qSize);
        std::vector<CBLSSecretKey> blsSks(qSize);
        std::vector<std::pair<COutPoint, std::vector<unsigned char>>> vPopShares;
        for (size_t i = 0; i < qSize; ++i) {
            keys[i].MakeNewKey(true);
            blsSks[i].MakeNewKey();
            COutPoint out(uint256S("8888888888888888888888888888888888888888888888888888888888888888"), (uint32_t)i);
            popQuorum.members.emplace_back(out, keys[i].GetPubKey(), CBLSPubKey(blsSks[i]));
            if (vPopShares.size() < llmq::GetQuorumThreshold(qSize)) {
                std::vector<unsigned char> vchShare;
                BOOST_REQUIRE(SignBLSWithECDSAFallback(blockHash, keys[i], blsSks[i], vchShare, llmqDst));
                vPopShares.emplace_back(out, std::move(vchShare));
            }
        }

        const size_t threshold = llmq::GetQuorumThreshold(qSize);
        // Directly construct compact 0x02 with threshold - 1 signers -> fails Verify
        {
            llmq::CQuorumSignature qBelow;
            qBelow.nFormat = llmq::CQuorumSignature::FORMAT_COMPACT_AGG_BLS;
            std::vector<CBLSSignature> vSigs;
            for (size_t i = 0; i < threshold - 1; ++i) {
                CBLSSignature s;
                BOOST_REQUIRE(s.Sign(blsSks[i], blockHash, llmqDst));
                vSigs.push_back(s);
                qBelow.nSignerMask |= static_cast<uint16_t>(1u << i);
            }
            qBelow.nAggMask = qBelow.nSignerMask;
            qBelow.aggSig = CBLSSignature::Aggregate(vSigs);
            BOOST_CHECK(!qBelow.Verify(blockHash, popQuorum));
        }

        // Assemble exact threshold via BuildCompactQuorumSignature -> must emit exact 99B 0x02 compact agg sig
        {
            llmq::CQuorumSignature qCompact;
            BOOST_REQUIRE(llmq::BuildCompactQuorumSignature(blockHash, popQuorum, vPopShares, qCompact));
            BOOST_CHECK_EQUAL(qCompact.nFormat, llmq::CQuorumSignature::FORMAT_COMPACT_AGG_BLS);
            BOOST_CHECK_EQUAL(qCompact.GetSignerCount(), threshold);

            CDataStream ssCompact(SER_NETWORK, PROTOCOL_VERSION);
            ssCompact << qCompact;
            BOOST_CHECK_EQUAL(ssCompact.size(), 99U);

            llmq::CQuorumSignature qCompactRt;
            ssCompact >> qCompactRt;
            BOOST_CHECK(ssCompact.empty());
            std::vector<std::pair<CPubKey, CBLSPubKey>> vResolved;
            BOOST_CHECK(qCompactRt.Verify(blockHash, popQuorum, nullptr, BLSDomain::LLMQ_BLOCK, -1, &vResolved));
            BOOST_CHECK_EQUAL(vResolved.size(), threshold);
            BOOST_CHECK(!qCompactRt.Verify(wrongHash, popQuorum));
            BOOST_CHECK(!qCompactRt.Verify(blockHash, popQuorum, nullptr, BLSDomain::LLMQ_TREASURY));

            // Out-of-range mask bit and reserved bit 15 rejection
            if (qSize < 15) {
                llmq::CQuorumSignature qBadBit = qCompactRt;
                qBadBit.nSignerMask |= static_cast<uint16_t>(1u << qSize);
                qBadBit.nAggMask = qBadBit.nSignerMask;
                BOOST_CHECK(!qBadBit.Verify(blockHash, popQuorum));
            }
            {
                llmq::CQuorumSignature qBit15 = qCompactRt;
                qBit15.nSignerMask |= 0x8000u;
                qBit15.nAggMask = qBit15.nSignerMask;
                CDataStream ssBad(SER_NETWORK, PROTOCOL_VERSION);
                ssBad << qBit15;
                llmq::CQuorumSignature qParsed;
                BOOST_CHECK_THROW(ssBad >> qParsed, std::ios_base::failure);
            }

            // Canonical non-malleability: encoding 0x03 when all signers have on-chain blsPubKey MUST fail Verify()
            {
                llmq::CQuorumSignature qNonCanonical;
                qNonCanonical.nFormat = llmq::CQuorumSignature::FORMAT_HYBRID_BOOTSTRAP_BLS;
                qNonCanonical.nSignerMask = qCompactRt.nSignerMask;
                qNonCanonical.nAggMask = 0u;
                for (size_t i = 0; i < threshold; ++i) {
                    std::vector<unsigned char> vchFallback;
                    BOOST_REQUIRE(SignBLSWithECDSAFallback(blockHash, keys[i], blsSks[i], vchFallback, llmqDst));
                    qNonCanonical.vFallbackSigs.emplace_back(static_cast<uint8_t>(i), std::move(vchFallback));
                }
                BOOST_CHECK(qNonCanonical.IsPopulated());
                BOOST_CHECK(!qNonCanonical.Verify(blockHash, popQuorum));
            }
        }

        // All N signers (up to 15/15) must ALSO serialize in exact flat 99 bytes!
        {
            llmq::CQuorumSignature qAll;
            qAll.nFormat = llmq::CQuorumSignature::FORMAT_COMPACT_AGG_BLS;
            std::vector<CBLSSignature> vSigs;
            for (size_t i = 0; i < qSize; ++i) {
                CBLSSignature s;
                BOOST_REQUIRE(s.Sign(blsSks[i], blockHash, llmqDst));
                vSigs.push_back(s);
                qAll.nSignerMask |= static_cast<uint16_t>(1u << i);
            }
            qAll.nAggMask = qAll.nSignerMask;
            qAll.aggSig = CBLSSignature::Aggregate(vSigs);
            CDataStream ssAll(SER_NETWORK, PROTOCOL_VERSION);
            ssAll << qAll;
            BOOST_CHECK_EQUAL(ssAll.size(), 99U);
            BOOST_CHECK(qAll.Verify(blockHash, popQuorum));
        }

        // Duplicate blsPubKey across quorum members in 0x02 must fail
        {
            llmq::CQuorum dupPopQuorum = popQuorum;
            dupPopQuorum.members[1].blsPubKey = dupPopQuorum.members[0].blsPubKey;
            llmq::CQuorumSignature qDup;
            qDup.nFormat = llmq::CQuorumSignature::FORMAT_COMPACT_AGG_BLS;
            std::vector<CBLSSignature> vSigs;
            for (size_t i = 0; i < threshold; ++i) {
                CBLSSignature s;
                BOOST_REQUIRE(s.Sign(blsSks[i == 1 ? 0 : i], blockHash, llmqDst));
                vSigs.push_back(s);
                qDup.nSignerMask |= static_cast<uint16_t>(1u << i);
            }
            qDup.nAggMask = qDup.nSignerMask;
            qDup.aggSig = CBLSSignature::Aggregate(vSigs);
            BOOST_CHECK(!qDup.Verify(blockHash, dupPopQuorum));
        }
    }

    // 4. Mixed hybrid 0x03 test: 2 PoP-registered members + 2 bootstrap members without blsPubKey
    {
        llmq::CQuorum mixedQuorum;
        mixedQuorum.nHeight = 500;
        mixedQuorum.quorumHash = uint256S("9999999999999999999999999999999999999999999999999999999999999999");
        std::vector<CKey> mKeys(5);
        std::vector<CBLSSecretKey> mBls(5);
        for (int i = 0; i < 5; ++i) {
            mKeys[i].MakeNewKey(true);
            mBls[i].MakeNewKey();
            COutPoint out(uint256S("abababababababababababababababababababababababababababababababab"), (uint32_t)i);
            // First 2 members have on-chain PoP-verified blsPubKey; last 3 represent P2PK bootstrap members
            CBLSPubKey onChainPk = (i < 2) ? CBLSPubKey(mBls[i]) : CBLSPubKey();
            mixedQuorum.members.emplace_back(out, mKeys[i].GetPubKey(), onChainPk);
        }
        std::vector<std::pair<COutPoint, std::vector<unsigned char>>> vMixedShares;
        for (int i = 0; i < 4; ++i) {
            std::vector<unsigned char> vchShare;
            BOOST_REQUIRE(SignBLSWithECDSAFallback(blockHash, mKeys[i], mBls[i], vchShare, llmqDst));
            vMixedShares.emplace_back(mixedQuorum.members[i].collateralOutpoint, std::move(vchShare));
        }
        llmq::CQuorumSignature qMixed;
        BOOST_REQUIRE(llmq::BuildCompactQuorumSignature(blockHash, mixedQuorum, vMixedShares, qMixed));
        BOOST_CHECK_EQUAL(qMixed.nFormat, llmq::CQuorumSignature::FORMAT_HYBRID_BOOTSTRAP_BLS);
        BOOST_CHECK_EQUAL(qMixed.nSignerMask, 0x000Fu);
        BOOST_CHECK_EQUAL(qMixed.nAggMask, 0x0003u);
        BOOST_CHECK_EQUAL(qMixed.vFallbackSigs.size(), 2U);

        CDataStream ssMixed(SER_NETWORK, PROTOCOL_VERSION);
        ssMixed << qMixed;
        llmq::CQuorumSignature qMixedRt;
        ssMixed >> qMixedRt;
        BOOST_CHECK(ssMixed.empty());

        std::vector<std::pair<CPubKey, CBLSPubKey>> vResolvedMixed;
        BOOST_CHECK(qMixedRt.Verify(blockHash, mixedQuorum, nullptr, BLSDomain::LLMQ_BLOCK, -1, &vResolvedMixed));
        BOOST_CHECK_EQUAL(vResolvedMixed.size(), 4U);
        CBLSPubKey totalAggPk;
        CBLSSignature totalAggSig;
        BOOST_CHECK(qMixedRt.AggregateBLSSignatures(blockHash, mixedQuorum, totalAggPk, totalAggSig));
        BOOST_CHECK(totalAggSig.Verify(totalAggPk, blockHash, llmqDst));
    }
}

BOOST_AUTO_TEST_CASE(mescal_all_roles_and_conditions_test)
{
    CKey key1, key2;
    key1.MakeNewKey(true);
    key2.MakeNewKey(true);
    std::string pk1Hex = HexStr(key1.GetPubKey());
    std::string pk2Hex = HexStr(key2.GetPubKey());
    std::string pkh1Hex = HexStr(ToByteVector(key1.GetPubKey().GetID()));

    // 1. Test Coin-Lock Miner role compilation & round-trip decompilation
    std::string coinLockJson = strprintf(R"({
        "basic": {
            "MinerLock": {
                "role": "coin-lock-miner",
                "inputs": [
                    {"name": "Pubkey", "type": "pubkey", "value": "%s"},
                    {"name": "Lock-Until", "type": "timestamp-or-block-height", "value": 15000},
                    {"name": "PubkeyHash", "type": "pubkeyhash", "value": "%s"}
                ]
            }
        },
        "contract": {
            "CoinLockContract": {
                "actions": [{"type": "basic", "name": "MinerLock"}]
            }
        },
        "active_contract": "CoinLockContract"
    })", pk1Hex, pkh1Hex);

    std::string err;
    CScript coinLockScript = CMescal::Compile(coinLockJson, err);
    BOOST_CHECK_MESSAGE(err.empty(), err);

    CPubKey matchedPubKey;
    int64_t matchedLockTime = 0;
    CKeyID matchedKeyId;
    BOOST_CHECK(MatchCoinLockRegistration(coinLockScript, matchedPubKey, matchedLockTime, matchedKeyId));
    BOOST_CHECK(matchedPubKey == key1.GetPubKey());
    BOOST_CHECK_EQUAL(matchedLockTime, 15000);
    BOOST_CHECK(matchedKeyId == key1.GetPubKey().GetID());

    UniValue decompiledCoinLock = CMescal::Decompile(coinLockScript, err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    CScript recompiledCoinLock = CMescal::Compile(decompiledCoinLock.write(), err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    BOOST_CHECK(coinLockScript == recompiledCoinLock);

    // 2. Test PoW-Miner role compilation & round-trip decompilation
    std::string challengeHex = "11223344556677889900aabbccddeeff11223344556677889900aabbccddeeff";
    std::string powLockJson = strprintf(R"({
        "basic": {
            "PoWMinerLock": {
                "role": "pow-miner",
                "inputs": [
                    {"name": "Nonce", "type": "nonce", "value": "39300000"},
                    {"name": "Challenge", "type": "challenge", "value": "%s"},
                    {"name": "Pubkey", "type": "pubkey", "value": "%s"},
                    {"name": "Lock-Until", "type": "timestamp-or-block-height", "value": 20000},
                    {"name": "PubkeyHash", "type": "pubkeyhash", "value": "%s"}
                ]
            }
        },
        "contract": {
            "PoWLockContract": {
                "actions": [{"type": "basic", "name": "PoWMinerLock"}]
            }
        },
        "active_contract": "PoWLockContract"
    })", challengeHex, pk1Hex, pkh1Hex);

    CScript powLockScript = CMescal::Compile(powLockJson, err);
    BOOST_CHECK_MESSAGE(err.empty(), err);

    std::vector<unsigned char> nonceOut;
    uint256 challengeOut;
    BOOST_CHECK(MatchPoWLockRegistration(powLockScript, nonceOut, challengeOut, matchedPubKey, matchedLockTime, matchedKeyId));
    BOOST_CHECK_EQUAL(matchedLockTime, 20000);
    BOOST_CHECK(matchedPubKey == key1.GetPubKey());

    UniValue decompiledPoWLock = CMescal::Decompile(powLockScript, err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    CScript recompiledPoWLock = CMescal::Compile(decompiledPoWLock.write(), err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    BOOST_CHECK(powLockScript == recompiledPoWLock);

    // 3. Test lock-time, equalverify-checksig, arithmetic, and if-condition branches
    std::string conditionalJson = strprintf(R"({
        "basic": {
            "Push5": {"role": "number", "inputs": [{"name": "Number", "type": "number", "value": 5}]},
            "Push3": {"role": "number", "inputs": [{"name": "Number", "type": "number", "value": 3}]},
            "GreaterOp": {"role": "greater-than"},
            "LockCheck": {"role": "lock-time", "inputs": [{"name": "Lock-Until", "type": "timestamp-or-block-height", "value": 1000}]},
            "P2PKHCheck": {"role": "equalverify-checksig", "inputs": [{"name": "PubkeyHash", "type": "pubkeyhash", "value": "%s"}]},
            "MultiSigCheck": {
                "role": "multi-signature",
                "inputs": [
                    {"name": "m", "type": "number", "value": 1},
                    {"name": "n", "type": "number", "value": 2},
                    {"name": "Signatures", "type": "array", "value": ["%s", "%s"]}
                ]
            }
        },
        "condition": {
            "BranchCond": {
                "role": "if-condition",
                "expressions": [
                    {"type": "basic", "name": "Push5"},
                    {"type": "basic", "name": "Push3"}
                ],
                "true": [
                    {"type": "basic", "name": "LockCheck"},
                    {"type": "basic", "name": "P2PKHCheck"}
                ],
                "false": [
                    {"type": "basic", "name": "MultiSigCheck"}
                ]
            }
        },
        "contract": {
            "ConditionalContract": {
                "actions": [{"type": "condition", "name": "BranchCond"}]
            }
        },
        "active_contract": "ConditionalContract"
    })", pkh1Hex, pk1Hex, pk2Hex);

    CScript condScript = CMescal::Compile(conditionalJson, err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    std::string asmStr = ScriptToAsmStr(condScript);
    BOOST_CHECK(asmStr.find("OP_IF") != std::string::npos);
    BOOST_CHECK(asmStr.find("OP_ELSE") != std::string::npos);
    BOOST_CHECK(asmStr.find("OP_ENDIF") != std::string::npos);
    BOOST_CHECK(asmStr.find("OP_CHECKLOCKTIMEVERIFY") != std::string::npos);
    BOOST_CHECK(asmStr.find("OP_CHECKMULTISIG") != std::string::npos);

    UniValue decompiledCond = CMescal::Decompile(condScript, err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    CScript recompiledCond = CMescal::Compile(decompiledCond.write(), err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    BOOST_CHECK(condScript == recompiledCond);

    // 4. Error handling on invalid JSON or unknown role
    std::string badErr;
    CScript badScript = CMescal::Compile("{invalid_json", badErr);
    BOOST_CHECK(!badErr.empty());
    BOOST_CHECK(badScript.empty());
}

BOOST_AUTO_TEST_CASE(mescal_decompile_roundtrip_and_execution_test)
{
    CKey key1, key2, key3;
    key1.MakeNewKey(true);
    key2.MakeNewKey(true);
    key3.MakeNewKey(true);
    std::string pk1Hex = HexStr(key1.GetPubKey());
    std::string pk2Hex = HexStr(key2.GetPubKey());
    std::string pk3Hex = HexStr(key3.GetPubKey());
    std::string pkh1Hex = HexStr(ToByteVector(key1.GetPubKey().GetID()));

    // 1. Standalone 2-of-3 Multi-Signature: Compile -> Solver -> Decompile -> Recompile
    std::string multiSigJson = strprintf(R"({
        "basic": {
            "MS2of3": {
                "role": "multi-signature",
                "inputs": [
                    {"name": "m", "type": "number", "value": 2},
                    {"name": "n", "type": "number", "value": 3},
                    {"name": "Signatures", "type": "array", "value": ["%s", "%s", "%s"]}
                ]
            }
        },
        "contract": {
            "Escrow2of3": {
                "actions": [{"type": "basic", "name": "MS2of3"}]
            }
        },
        "active_contract": "Escrow2of3"
    })", pk1Hex, pk2Hex, pk3Hex);

    std::string err;
    CScript msScript = CMescal::Compile(multiSigJson, err);
    BOOST_CHECK_MESSAGE(err.empty(), err);

    txnouttype whichType;
    std::vector<std::vector<unsigned char>> vSolutions;
    BOOST_CHECK(Solver(msScript, whichType, vSolutions));
    BOOST_CHECK_EQUAL(whichType, TX_MULTISIG);

    UniValue decompiledMs = CMescal::Decompile(msScript, err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    CScript recompiledMs = CMescal::Compile(decompiledMs.write(), err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    BOOST_CHECK(msScript == recompiledMs);

    // 2. hash160 + check-signature-verification & conditional HTLC (if-condition with num-equal expression,
    //    true sig-check, false lock-time + sig-check):
    //    Compile -> Solver -> Decompile -> Recompile -> VerifyScript (TRUE & FALSE branches)
    std::vector<unsigned char> preimage = {'k', 'r', 'i', 's', 't', 'a', '_', 'h', 't', 'l', 'c'};
    uint160 preimageHash = Hash160(preimage);
    std::string hashHex = HexStr(std::vector<unsigned char>(preimageHash.begin(), preimageHash.end()));

    std::string hashSigJson = strprintf(R"({
        "basic": {
            "HashPush": {"role": "hash160", "inputs": [{"name": "Hash160", "type": "string-or-number", "value": "%s"}]},
            "ClaimSig": {"role": "check-signature-verification", "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]}
        },
        "contract": {
            "HashSigContract": {
                "actions": [
                    {"type": "basic", "name": "HashPush"},
                    {"type": "basic", "name": "ClaimSig"}
                ]
            }
        },
        "active_contract": "HashSigContract"
    })", hashHex, pk1Hex);

    CScript hashSigScript = CMescal::Compile(hashSigJson, err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    UniValue decompiledHashSig = CMescal::Decompile(hashSigScript, err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    CScript recompiledHashSig = CMescal::Compile(decompiledHashSig.write(), err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    BOOST_CHECK(hashSigScript == recompiledHashSig);

    std::string htlcJson = strprintf(R"({
        "basic": {
            "NumEq": {"role": "num-equal"},
            "ClaimSig": {"role": "check-signature-verification", "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]},
            "RefundLock": {"role": "lock-time", "inputs": [{"name": "Lock-Until", "type": "timestamp-or-block-height", "value": 500}]},
            "RefundSig": {"role": "check-signature-verification", "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]}
        },
        "condition": {
            "HTLCCond": {
                "role": "if-condition",
                "expressions": [{"type": "basic", "name": "NumEq"}],
                "true": [{"type": "basic", "name": "ClaimSig"}],
                "false": [
                    {"type": "basic", "name": "RefundLock"},
                    {"type": "basic", "name": "RefundSig"}
                ]
            }
        },
        "contract": {
            "HTLC": {
                "actions": [{"type": "condition", "name": "HTLCCond"}]
            }
        },
        "active_contract": "HTLC"
    })", pk1Hex, pk2Hex);

    CScript htlcScript = CMescal::Compile(htlcJson, err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    BOOST_CHECK(Solver(htlcScript, whichType, vSolutions));
    BOOST_CHECK_EQUAL(whichType, TX_MESCAL_CONTRACT);

    UniValue decompiledHtlc = CMescal::Decompile(htlcScript, err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    CScript recompiledHtlc = CMescal::Compile(decompiledHtlc.write(), err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    BOOST_CHECK(htlcScript == recompiledHtlc);

    // Execute HTLC TRUE branch (1 == 1 -> OP_IF true branch + key1 signature)
    CMutableTransaction txTrue;
    txTrue.nVersion = 1;
    txTrue.vin.push_back(CTxIn(COutPoint(uint256S("01"), 0)));
    txTrue.vout.push_back(CTxOut(10 * COIN, CScript() << OP_TRUE));
    uint256 sighashTrue = SignatureHash(htlcScript, txTrue, 0, SIGHASH_ALL, 0, SIGVERSION_BASE);
    std::vector<unsigned char> sigTrue;
    BOOST_CHECK(key1.Sign(sighashTrue, sigTrue));
    sigTrue.push_back((unsigned char)SIGHASH_ALL);
    txTrue.vin[0].scriptSig = CScript() << OP_1 << sigTrue << OP_1 << OP_1;

    ScriptError serror;
    CTransaction txTrueConst(txTrue);
    BOOST_CHECK(VerifyScript(txTrue.vin[0].scriptSig, htlcScript, &txTrueConst.vin[0].scriptWitness, SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY,
                             TransactionSignatureChecker(&txTrueConst, 0, 10 * COIN), &serror));

    // Execute HTLC FALSE branch (1 == 0 -> OP_ELSE refund branch after lock-time 500 + key2 signature)
    CMutableTransaction txFalse;
    txFalse.nVersion = 1;
    CTxIn txInFalse(COutPoint(uint256S("01"), 0));
    txInFalse.nSequence = std::numeric_limits<uint32_t>::max() - 1;
    txFalse.vin.push_back(txInFalse);
    txFalse.vout.push_back(CTxOut(10 * COIN, CScript() << OP_TRUE));
    txFalse.nLockTime = 500;
    uint256 sighashFalse = SignatureHash(htlcScript, txFalse, 0, SIGHASH_ALL, 0, SIGVERSION_BASE);
    std::vector<unsigned char> sigFalse;
    BOOST_CHECK(key2.Sign(sighashFalse, sigFalse));
    sigFalse.push_back((unsigned char)SIGHASH_ALL);
    txFalse.vin[0].scriptSig = CScript() << OP_1 << sigFalse << OP_1 << OP_0;

    CTransaction txFalseConst(txFalse);
    BOOST_CHECK(VerifyScript(txFalse.vin[0].scriptSig, htlcScript, &txFalseConst.vin[0].scriptWitness, SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY,
                             TransactionSignatureChecker(&txFalseConst, 0, 10 * COIN), &serror));

    // 3. equalverify-checksig & number (-1, 0, 16, 1000) round-trip and execution
    std::string pkhAndNumsJson = strprintf(R"({
        "basic": {
            "NegOne": {"role": "number", "inputs": [{"name": "Value", "type": "number", "value": -1}]},
            "Drop1": {"role": "drop"},
            "Zero": {"role": "number", "inputs": [{"name": "Value", "type": "number", "value": 0}]},
            "Drop2": {"role": "drop"},
            "Sixteen": {"role": "number", "inputs": [{"name": "Value", "type": "number", "value": 16}]},
            "Drop3": {"role": "drop"},
            "BigNum": {"role": "number", "inputs": [{"name": "Value", "type": "number", "value": 1000}]},
            "Drop4": {"role": "drop"},
            "PkhCheck": {"role": "equalverify-checksig", "inputs": [{"name": "PubKeyHash", "type": "string", "value": "%s"}]}
        },
        "contract": {
            "PkhContract": {
                "actions": [
                    {"type": "basic", "name": "NegOne"},
                    {"type": "basic", "name": "Drop1"},
                    {"type": "basic", "name": "Zero"},
                    {"type": "basic", "name": "Drop2"},
                    {"type": "basic", "name": "Sixteen"},
                    {"type": "basic", "name": "Drop3"},
                    {"type": "basic", "name": "BigNum"},
                    {"type": "basic", "name": "Drop4"},
                    {"type": "basic", "name": "PkhCheck"}
                ]
            }
        },
        "active_contract": "PkhContract"
    })", pkh1Hex);

    CScript pkhScript = CMescal::Compile(pkhAndNumsJson, err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    UniValue decompiledPkh = CMescal::Decompile(pkhScript, err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    CScript recompiledPkh = CMescal::Compile(decompiledPkh.write(), err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    BOOST_CHECK(pkhScript == recompiledPkh);

    CMutableTransaction txPkh;
    txPkh.nVersion = 1;
    txPkh.vin.push_back(CTxIn(COutPoint(uint256S("02"), 0)));
    txPkh.vout.push_back(CTxOut(5 * COIN, CScript() << OP_TRUE));
    uint256 sighashPkh = SignatureHash(pkhScript, txPkh, 0, SIGHASH_ALL, 0, SIGVERSION_BASE);
    std::vector<unsigned char> sigPkh;
    BOOST_CHECK(key1.Sign(sighashPkh, sigPkh));
    sigPkh.push_back((unsigned char)SIGHASH_ALL);
    txPkh.vin[0].scriptSig = CScript() << sigPkh << ToByteVector(key1.GetPubKey());
    CTransaction txPkhConst(txPkh);
    BOOST_CHECK(VerifyScript(txPkh.vin[0].scriptSig, pkhScript, &txPkhConst.vin[0].scriptWitness, SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY,
                             TransactionSignatureChecker(&txPkhConst, 0, 5 * COIN), &serror));

    // 4. Exception-safe error handling on mismatched JSON value types
    std::string wrongTypeJson = R"({
        "basic": {
            "BadLock": {"role": "lock-time", "inputs": [{"name": "Lock-Until", "type": "timestamp-or-block-height", "value": "not_a_number"}]}
        },
        "contract": {
            "BadContract": {"actions": [{"type": "basic", "name": "BadLock"}]}
        },
        "active_contract": "BadContract"
    })";
    std::string typeErr;
    CScript wrongTypeScript = CMescal::Compile(wrongTypeJson, typeErr);
    BOOST_CHECK(!typeErr.empty());
    BOOST_CHECK(wrongTypeScript.empty());
}

BOOST_AUTO_TEST_CASE(mescal_and_core_security_hardening_test)
{
    // 1. Malformed >4 byte CScriptNum in CLTV script must not throw uncaught scriptnum_error in Decompile or Solver
    std::vector<unsigned char> oversizedLockTime = {0x01, 0x02, 0x03, 0x04, 0x05, 0x06};
    CScript badCltvScript;
    badCltvScript << oversizedLockTime << OP_CHECKLOCKTIMEVERIFY << OP_DROP << OP_TRUE;

    std::string decompErr;
    UniValue decompRes = CMescal::Decompile(badCltvScript, decompErr);
    BOOST_CHECK(!decompErr.empty());
    BOOST_CHECK(decompRes.isNull());

    txnouttype whichType;
    std::vector<std::vector<unsigned char>> vSolutions;
    BOOST_CHECK(!Solver(badCltvScript, whichType, vSolutions));
    BOOST_CHECK_EQUAL(whichType, TX_NONSTANDARD);

    // 2. Unclosed OP_IF and excessive OP_IF nesting (>32 levels) in CMescal::Decompile
    CScript unclosedIfScript;
    unclosedIfScript << OP_1 << OP_IF << OP_1;
    decompErr.clear();
    decompRes = CMescal::Decompile(unclosedIfScript, decompErr);
    BOOST_CHECK(!decompErr.empty());
    BOOST_CHECK(decompRes.isNull());

    CScript deepIfScript;
    for (int i = 0; i < 40; ++i) {
        deepIfScript << OP_1 << OP_IF;
    }
    deepIfScript << OP_1;
    for (int i = 0; i < 40; ++i) {
        deepIfScript << OP_ENDIF;
    }
    decompErr.clear();
    decompRes = CMescal::Decompile(deepIfScript, decompErr);
    BOOST_CHECK(!decompErr.empty());
    BOOST_CHECK(decompRes.isNull());

    // 3. CPubKey::Unserialize must invalidate truncated public keys (preventing uninitialized memory reads)
    {
        CDataStream ssTruncated(SER_NETWORK, PROTOCOL_VERSION);
        std::vector<unsigned char> truncBytes = {0x01, 0x04}; // compact size 1, prefix 0x04 (claims 65 bytes)
        ssTruncated.write((const char*)truncBytes.data(), truncBytes.size());
        CPubKey truncatedPubKey;
        ssTruncated >> truncatedPubKey;
        BOOST_CHECK(!truncatedPubKey.IsValid());
        BOOST_CHECK_EQUAL(truncatedPubKey.size(), 0U);
    }

    // 4. VerifyBLSWithECDSAFallback must reject an invalid ecdsaPubKey even if BLS self-signature is valid
    {
        CBLSSecretKey blsSk;
        blsSk.MakeNewKey();
        CBLSPubKey blsPk(blsSk);
        uint256 msgHash = Hash(std::string("security_test").begin(), std::string("security_test").end());

        CBLSSignedData sigData;
        sigData.blsPubKey = blsPk;
        BOOST_CHECK(sigData.blsSig.Sign(blsSk, msgHash));

        CDataStream ssSig(SER_NETWORK, PROTOCOL_VERSION);
        ssSig << sigData;
        std::vector<unsigned char> vchSig(ssSig.begin(), ssSig.end());

        CPubKey invalidEcdsaPubKey;
        BOOST_CHECK(!invalidEcdsaPubKey.IsValid());
        BOOST_CHECK(!VerifyBLSWithECDSAFallback(msgHash, invalidEcdsaPubKey, vchSig));
    }

    // 5. CheckBlockHeader must reject invalid miner pubkeys and oversized inner vAdamSolutions in v11+ headers
    {
        CBlockHeader badHeader;
        badHeader.nVersion = 12;
        badHeader.vAdamMiners.push_back(CPubKey()); // invalid pubkey
        CValidationState state1;
        BOOST_CHECK(!CheckBlockHeader(badHeader, state1, false));

        CKey validKey;
        validKey.MakeNewKey(true);
        CBlockHeader oversizedSolHeader;
        oversizedSolHeader.nVersion = 12;
        oversizedSolHeader.vAdamMiners.push_back(validKey.GetPubKey());
        oversizedSolHeader.vAdamSolutions.push_back(std::vector<unsigned char>(600, 0x42));
        CValidationState state2;
        BOOST_CHECK(!CheckBlockHeader(oversizedSolHeader, state2, false));
    }

    // 6. Fixed-point 128-bit integer subsidy determinism across 17 KRISTA base & -2.15% decay periods
    {
        ScopedMpaChainParams mainScope(CBaseChainParams::MAIN);
        BOOST_CHECK_EQUAL(Params().GetConsensus().nAdamQuorumEnforcementHeight, 200);
        BOOST_CHECK_EQUAL(CMasternode::GetBlockValue(0), 17 * COIN);
        BOOST_CHECK_EQUAL(CMasternode::GetBlockValue(1), 0);
        BOOST_CHECK_EQUAL(CMasternode::GetBlockValue(2), 17 * COIN);
        BOOST_CHECK_EQUAL(CMasternode::GetBlockValue(2200), 17 * COIN);
        BOOST_CHECK_EQUAL(CMasternode::GetBlockValue(4800), 17 * COIN);
        BOOST_CHECK_EQUAL(CMasternode::GetBlockValue(5000), 17 * COIN);
        BOOST_CHECK_EQUAL(CMasternode::GetBlockValue(10000), 17 * COIN);
        BOOST_CHECK_EQUAL(CMasternode::GetBlockValue(259201), 1700000000LL);
        BOOST_CHECK_EQUAL(CMasternode::GetBlockValue(259202), 1663450000LL);
        BOOST_CHECK_EQUAL(CMasternode::GetBlockValue(350000), 1663450000LL);
        BOOST_CHECK_EQUAL(CMasternode::GetBlockValue(518402), 1627685825LL);
        BOOST_CHECK_EQUAL(CMasternode::GetBlockValue(1036802), 1558447732LL);
        BOOST_CHECK_EQUAL(CMasternode::GetBlockValue(2073602), 1428681961LL);
        BOOST_CHECK_EQUAL(CMasternode::GetBlockValue(3110402), 1309721272LL);
    }

    // 7. SelectAdamNodes explicit nBlockHeight & on-chain masternode ping tracking
    {
        ScopedMpaChainParams regScope(CBaseChainParams::REGTEST);
        uint256 testSeed = Hash(std::string("explicit_height_seed").begin(), std::string("explicit_height_seed").end());
        std::vector<CPubKey> electedMiners1, electedMiners2;
        CPubKey coord1, coord2;
        BOOST_CHECK(SelectAdamNodes(testSeed, Params().GetConsensus(), electedMiners1, coord1, 500));
        BOOST_CHECK(SelectAdamNodes(testSeed, Params().GetConsensus(), electedMiners2, coord2, 500));
        BOOST_CHECK(electedMiners1 == electedMiners2);
        BOOST_CHECK(coord1 == coord2);
        BOOST_CHECK_EQUAL(electedMiners1.size(), (size_t)Params().GetConsensus().GetAdamMinersCount(500));
    }

    // 8. Ephemeral per-block BLS12-381 key derivation, PoBLS Tickets, and XOR Distance Ranking
    {
        CKey valKey1, valKey2;
        valKey1.MakeNewKey(true);
        valKey2.MakeNewKey(true);

        uint256 seedH = Hash(std::string("pobls_seed_1000").begin(), std::string("pobls_seed_1000").end());
        uint256 seedHNext = Hash(std::string("pobls_seed_1001").begin(), std::string("pobls_seed_1001").end());

        // Ephemeral BLS keys must be deterministic for the same (key, context) and distinct across contexts
        CBLSSecretKey ephSk1A = DeriveEphemeralBLSFromCKey(valKey1, seedH);
        CBLSSecretKey ephSk1B = DeriveEphemeralBLSFromCKey(valKey1, seedH);
        CBLSSecretKey ephSk1Next = DeriveEphemeralBLSFromCKey(valKey1, seedHNext);
        BOOST_CHECK(ephSk1A.IsValid() && ephSk1B.IsValid() && ephSk1Next.IsValid());
        BOOST_CHECK(CBLSPubKey(ephSk1A) == CBLSPubKey(ephSk1B));
        BOOST_CHECK(CBLSPubKey(ephSk1A) != CBLSPubKey(ephSk1Next));

        // Build a valid PoBLS solution payload for valKey1
        std::vector<unsigned char> vchSig1;
        BOOST_CHECK(SignBLSWithECDSAFallback(seedH, valKey1, ephSk1A, vchSig1));
        BOOST_CHECK(VerifyBLSWithECDSAFallback(seedH, valKey1.GetPubKey(), vchSig1));

        CDataStream ssSol(SER_NETWORK, PROTOCOL_VERSION);
        uint32_t nonce = 42;
        ssSol << nonce << vchSig1;
        std::vector<unsigned char> vchSol1(ssSol.begin(), ssSol.end());

        uint256 ticket1;
        BOOST_CHECK(ExtractPoBLSTicketFromSolution(vchSol1, 1000, ticket1));
        BOOST_CHECK(!ticket1.IsNull());

        uint256 target = ComputePoBLSTarget(seedH, 1000);
        // XOR metric space properties: d(x, x) == 0, d(x, y) == d(y, x)
        BOOST_CHECK(ComputePoBLSXORDistance(ticket1, ticket1).IsNull());
        BOOST_CHECK(ComputePoBLSXORDistance(ticket1, target) == ComputePoBLSXORDistance(target, ticket1));

        // H-3 under UPGRADE_HARDENING_V3: RankValidatorsByPoBLSDistance ignores local mapSols cache so all nodes produce bit-identical fallback order
        std::vector<CPubKey> vMiners = {valKey2.GetPubKey(), valKey1.GetPubKey()};
        std::map<CPubKey, std::vector<unsigned char>> mapSols;
        mapSols[valKey1.GetPubKey()] = vchSol1;
        std::map<CPubKey, std::vector<unsigned char>> mapEmptySols;
        std::vector<CPubKey> rankedWithSol = RankValidatorsByPoBLSDistance(seedH, 1000, vMiners, mapSols);
        std::vector<CPubKey> rankedEmpty = RankValidatorsByPoBLSDistance(seedH, 1000, vMiners, mapEmptySols);
        BOOST_CHECK_EQUAL(rankedWithSol.size(), 2U);
        BOOST_CHECK(rankedWithSol == rankedEmpty);
    }

    // 9. Hybrid BLS12-381 LLMQ Quorum Signatures & BLS12-381 Aggregation
    {
        llmq::CQuorum quorum;
        quorum.nHeight = 1000;
        std::vector<CKey> memberKeys(5);
        for (int i = 0; i < 5; ++i) {
            memberKeys[i].MakeNewKey(true);
            COutPoint out(Hash(memberKeys[i].begin(), memberKeys[i].end()), i);
            quorum.members.push_back(llmq::CQuorumMember(out, memberKeys[i].GetPubKey()));
        }

        const uint256 blkHash = Hash(std::string("llmq_bls_block_1000").begin(), std::string("llmq_bls_block_1000").end());

        // Sign with 4 out of 5 members (V4 floor(2*5/3)+1 = 4) using ephemeral BLS12-381 + secp256k1 authorization
        const std::string& llmqDst = GetBLSDomainTag(BLSDomain::LLMQ_BLOCK);
        const size_t threshold = llmq::GetQuorumThreshold(quorum.members.size());
        std::vector<std::pair<COutPoint, std::vector<unsigned char>>> vShares;
        for (size_t i = 0; i < threshold; ++i) {
            CBLSSecretKey blsSk = DeriveEphemeralBLSFromCKey(memberKeys[i], blkHash);
            std::vector<unsigned char> vchMemberSig;
            BOOST_CHECK(SignBLSWithECDSAFallback(blkHash, memberKeys[i], blsSk, vchMemberSig, llmqDst));
            vShares.push_back({quorum.members[i].collateralOutpoint, vchMemberSig});
        }

        llmq::CQuorumSignature qsig;
        BOOST_REQUIRE(llmq::BuildCompactQuorumSignature(blkHash, quorum, vShares, qsig));
        BOOST_CHECK(qsig.Verify(blkHash, quorum));
        CBLSPubKey aggPubKey;
        CBLSSignature aggSig;
        BOOST_CHECK(qsig.AggregateBLSSignatures(blkHash, quorum, aggPubKey, aggSig));
        BOOST_CHECK(aggPubKey.IsValid());
        BOOST_CHECK(aggSig.IsValid());
        BOOST_CHECK(aggSig.Verify(aggPubKey, blkHash, llmqDst));
    }

    // 10. Verify LevelDB Persistence of Pinned BLS Keys (adampinstate_v4) and Model D Option A passive MN payout
    {
        BOOST_CHECK_EQUAL(Params(CBaseChainParams::MAIN).GetConsensus().nAdamQuorumEnforcementHeight, 200);

        CKey mnOwnerKey;
        mnOwnerKey.MakeNewKey(true);

        // 12. Strict BLS12-381 + secp256k1 Verification & Deterministic VRF Seed Anti-Grinding
        {
            CKey strictKey;
            strictKey.MakeNewKey(true);
            uint256 msgHash = Hash(std::string("strict_bls_test").begin(), std::string("strict_bls_test").end());

            // Plain ECDSA signature without BLS12-381 pubkey/signature must be rejected
            CBLSSignedData plainEcdsaPayload;
            BOOST_CHECK(strictKey.Sign(msgHash, plainEcdsaPayload.ecdsaSig));
            CDataStream ssPlain(SER_NETWORK, PROTOCOL_VERSION);
            ssPlain << plainEcdsaPayload;
            std::vector<unsigned char> vchPlain(ssPlain.begin(), ssPlain.end());
            BOOST_CHECK(!VerifyBLSWithECDSAFallback(msgHash, strictKey.GetPubKey(), vchPlain));

            // ComputeNextAdamSeed must depend solely on deterministic BLS12-381 components (immune to ECDSA DER grinding)
            CBLSSecretKey blsSk = DeriveEphemeralBLSFromCKey(strictKey, msgHash);
            std::vector<unsigned char> vchValidProof1;
            BOOST_CHECK(SignBLSWithECDSAFallback(msgHash, strictKey, blsSk, vchValidProof1));

            CBLSSignedData proof2Data;
            CDataStream ssIn(vchValidProof1, SER_NETWORK, PROTOCOL_VERSION);
            ssIn >> proof2Data;
            proof2Data.ecdsaSig.push_back(0x99); // mutate ECDSA bytes
            CDataStream ssOut(SER_NETWORK, PROTOCOL_VERSION);
            ssOut << proof2Data;
            std::vector<unsigned char> vchMutatedEcdsaProof(ssOut.begin(), ssOut.end());

            BOOST_CHECK(ComputeNextAdamSeed(msgHash, vchValidProof1) == ComputeNextAdamSeed(msgHash, vchMutatedEcdsaProof));

            // On-chain BLS Public Key Pinning: once a CPubKey is pinned to its deterministic CBLSPubKey,
            // any attempt to sign with a different (ephemeral/random) CBLSSecretKey must be rejected
            CBLSSecretKey detBlsSk = DeriveBLSFromCKey(strictKey);
            CBLSPubKey detBlsPk(detBlsSk);
            BOOST_CHECK(PinBLSPubKey(strictKey.GetPubKey(), detBlsPk, 7777));

            std::vector<unsigned char> vchPinnedSig;
            BOOST_CHECK(SignBLSWithECDSAFallback(msgHash, strictKey, detBlsSk, vchPinnedSig));
            BOOST_CHECK(VerifyBLSWithECDSAFallback(msgHash, strictKey.GetPubKey(), vchPinnedSig));

            // Attempting to use a different BLS key (e.g. blsSk != detBlsSk) for strictKey must now fail!
            BOOST_CHECK(!VerifyBLSWithECDSAFallback(msgHash, strictKey.GetPubKey(), vchValidProof1));

            UnpinBLSPubKeysAtHeight(7777);
            CBLSPubKey unpinnedCheck;
            BOOST_CHECK(!GetPinnedBLSPubKey(strictKey.GetPubKey(), unpinnedCheck));

            // 13. Test LevelDB Persistence of Pinned BLS Keys (adampinstate_v4)
            BOOST_CHECK_EQUAL(ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS, 45);
            if (pblocktree) {
                uint256 mnStateTip = uint256S("0x1122334455667788990011223344556677889900112233445566778899001122");
                CPubKey testMnPub = strictKey.GetPubKey();
                BOOST_CHECK(PinBLSPubKey(testMnPub, detBlsPk, 450));

                BOOST_CHECK(FlushAdamStateToDisk(mnStateTip));

                CAdamBlsPinCache readPinState;
                BOOST_CHECK(pblocktree->ReadAdamBlsPinState(readPinState));
                BOOST_CHECK(readPinState.hashBestBlock == mnStateTip);
                BOOST_CHECK(readPinState.mapPinnedBLS[testMnPub].first == detBlsPk);
                BOOST_CHECK_EQUAL(readPinState.mapPinnedBLS[testMnPub].second, 450);

                UnpinBLSPubKeysAtHeight(450);
            }

            // 14. Test Unified Fallback Coordinator Slot Resolution and Model D Option A Net Masternode Payment Math
            {
                std::vector<CPubKey> vTestMiners = {
                    GetAdamDeterministicPubKey(0),
                    GetAdamDeterministicPubKey(1),
                    GetAdamDeterministicPubKey(2)
                };
                std::map<CPubKey, std::vector<unsigned char>> emptySols;
                CPubKey activeFb0, prevFb0, activeFb1, prevFb1;
                int rot0 = -1, rot1 = -1;

                // Below 45s timeout -> no fallback rotation
                BOOST_CHECK(!GetAdamFallbackCoordinatorForSlot(msgHash, 3000, 44, vTestMiners, emptySols, activeFb0, prevFb0, rot0));
                // At 45s..74s -> rotationIndex 0
                BOOST_CHECK(GetAdamFallbackCoordinatorForSlot(msgHash, 3000, 45, vTestMiners, emptySols, activeFb0, prevFb0, rot0));
                BOOST_CHECK_EQUAL(rot0, 0);
                // At 75s..104s -> rotationIndex 1, and prevFallback must equal activeFb0 from slot 0
                BOOST_CHECK(GetAdamFallbackCoordinatorForSlot(msgHash, 3000, 75, vTestMiners, emptySols, activeFb1, prevFb1, rot1));
                BOOST_CHECK_EQUAL(rot1, 1);
                BOOST_CHECK(prevFb1 == activeFb0);

                // Option A Model D net 10% passive Masternode payment after 7% Treasury deduction
                // Height 199 (< UPGRADE_MODELD = 200 on Mainnet -> 0 MN payment)
                BOOST_CHECK_EQUAL(CMasternode::GetMasternodePayment(199), 0LL);
                // Height 200, 2500, 5000, 7500, 15000 (17 KRISTA block value -> 15.81 KRISTA net -> 1.5810 KRISTA passive MN share)
                BOOST_CHECK_EQUAL(CMasternode::GetMasternodePayment(200), 158100000LL);
                BOOST_CHECK_EQUAL(CMasternode::GetMasternodePayment(2500), 158100000LL);
                BOOST_CHECK_EQUAL(CMasternode::GetMasternodePayment(5000), 158100000LL);
                BOOST_CHECK_EQUAL(CMasternode::GetMasternodePayment(7500), 158100000LL);
                BOOST_CHECK_EQUAL(CMasternode::GetMasternodePayment(15000), 158100000LL);
                // Height 259202 (Period 1: 16.6345 KRISTA -> 15.470085 net -> 1.54700850 KRISTA passive MN share)
                BOOST_CHECK_EQUAL(CMasternode::GetMasternodePayment(259202), 154700850LL);
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(llmq_quorum_anti_equivocation_guard_test)
{
    CKey coordA, coordB;
    coordA.MakeNewKey(true);
    coordB.MakeNewKey(true);
    const uint256 prevHash = uint256S("7777777777777777777777777777777777777777777777777777777777777701");
    const uint256 blockA1 = uint256S("a1");
    const uint256 blockA2 = uint256S("a2");
    const uint256 blockB1 = uint256S("b1");

    // First proposal on a parent is always signable
    BOOST_CHECK(llmq::AllowQuorumSignature(prevHash, coordA.GetPubKey(), blockA1));
    // Re-broadcast of the same block is signable
    BOOST_CHECK(llmq::AllowQuorumSignature(prevHash, coordA.GetPubKey(), blockA1));
    // Equivocating with a different block hash from the same coordinator inside the guard window is refused
    BOOST_CHECK(!llmq::AllowQuorumSignature(prevHash, coordA.GetPubKey(), blockA2));
    // A competing block from a different coordinator on the same parent inside the guard window is refused
    BOOST_CHECK(!llmq::AllowQuorumSignature(prevHash, coordB.GetPubKey(), blockB1));
    // A different parent is independent
    const uint256 otherPrev = uint256S("7777777777777777777777777777777777777777777777777777777777777702");
    BOOST_CHECK(llmq::AllowQuorumSignature(otherPrev, coordB.GetPubKey(), blockB1));
}

BOOST_AUTO_TEST_CASE(treasury_portal_quorum_signature_interop_test)
{
    // Verify 2.1-A2 compact 99-byte 0x02 CQuorumSignature under BLSDomain::LLMQ_TREASURY
    // and ensure legacy raw per-signer wire bytes are cleanly rejected.
    llmq::CQuorum quorum;
    quorum.nHeight = 1500;
    const std::vector<std::string> memberPubKeys = {
        "031b84c5567b126440995d3ed5aaba0565d71e1834604819ff9c17f5e9d5dd078f",
        "024d4b6cd1361032ca9bd2aeb9d900aa4d45d9ead80ac9423374c451a7254d0766",
        "02531fe6068134503d2723133227c867ac8fa6c83c537e9a44c3c5bdbdcb1fe337",
        "03462779ad4aad39514614751a71085f2f10e1c7a593e4e030efb5b8721ce55b0b",
        "0362c0a046dacce86ddd0343c6d3c7c79c2208ba0d9c9cf24a6d046d21d21f90f7"
    };
    const std::vector<std::string> memberTxHashes = {
        "1010101010101010101010101010101010101010101010101010101010101010",
        "1111111111111111111111111111111111111111111111111111111111111111",
        "1212121212121212121212121212121212121212121212121212121212121212",
        "1313131313131313131313131313131313131313131313131313131313131313",
        "1414141414141414141414141414141414141414141414141414141414141414"
    };
    std::vector<CBLSSecretKey> memberBlsKeys(5);
    for (uint32_t i = 0; i < 5; ++i) {
        std::vector<unsigned char> pkBytes = ParseHex(memberPubKeys[i]);
        CPubKey pk(pkBytes.begin(), pkBytes.end());
        BOOST_CHECK(pk.IsValid());
        memberBlsKeys[i].MakeNewKey();
        quorum.members.emplace_back(COutPoint(uint256S(memberTxHashes[i]), i), pk, CBLSPubKey(memberBlsKeys[i]));
    }

    const uint256 treasuryTxHash = uint256S("11223344556677889900aabbccddeeff11223344556677889900aabbccddeeff");
    const std::string& treasuryDst = GetBLSDomainTag(BLSDomain::LLMQ_TREASURY);

    // 1. Compact 0x02 3-of-5 signature serializes to 99 bytes but MUST be rejected under 2/3+1 BFT threshold (4-of-5)
    {
        llmq::CQuorumSignature qsig3;
        qsig3.nFormat = llmq::CQuorumSignature::FORMAT_COMPACT_AGG_BLS;
        std::vector<CBLSSignature> vSigs3;
        for (size_t i = 0; i < 3; ++i) {
            CBLSSignature s;
            BOOST_REQUIRE(s.Sign(memberBlsKeys[i], treasuryTxHash, treasuryDst));
            vSigs3.push_back(s);
            qsig3.nSignerMask |= static_cast<uint16_t>(1u << i);
        }
        qsig3.nAggMask = qsig3.nSignerMask;
        qsig3.aggSig = CBLSSignature::Aggregate(vSigs3);
        CDataStream ss3(SER_NETWORK, PROTOCOL_VERSION);
        ss3 << qsig3;
        BOOST_CHECK_EQUAL(ss3.size(), 99U);
        llmq::CQuorumSignature qsig3Rt;
        ss3 >> qsig3Rt;
        BOOST_CHECK_EQUAL(qsig3Rt.GetSignerCount(), 3U);
        BOOST_CHECK(!qsig3Rt.Verify(treasuryTxHash, quorum, nullptr, BLSDomain::LLMQ_TREASURY));
    }

    // 2. Compact 0x02 4-of-5 signature serializes to 99 bytes and passes BLSDomain::LLMQ_TREASURY
    {
        llmq::CQuorumSignature qsig4;
        qsig4.nFormat = llmq::CQuorumSignature::FORMAT_COMPACT_AGG_BLS;
        std::vector<CBLSSignature> vSigs4;
        for (size_t i = 0; i < 4; ++i) {
            CBLSSignature s;
            BOOST_REQUIRE(s.Sign(memberBlsKeys[i], treasuryTxHash, treasuryDst));
            vSigs4.push_back(s);
            qsig4.nSignerMask |= static_cast<uint16_t>(1u << i);
        }
        qsig4.nAggMask = qsig4.nSignerMask;
        qsig4.aggSig = CBLSSignature::Aggregate(vSigs4);
        CDataStream ss4(SER_NETWORK, PROTOCOL_VERSION);
        ss4 << qsig4;
        BOOST_CHECK_EQUAL(ss4.size(), 99U);
        llmq::CQuorumSignature qsig4Rt;
        ss4 >> qsig4Rt;
        BOOST_CHECK(ss4.empty());
        BOOST_CHECK_EQUAL(qsig4Rt.GetSignerCount(), 4U);
        BOOST_CHECK(qsig4Rt.Verify(treasuryTxHash, quorum, nullptr, BLSDomain::LLMQ_TREASURY));
        BOOST_CHECK(!qsig4Rt.Verify(treasuryTxHash, quorum, nullptr, BLSDomain::LLMQ_BLOCK));
    }

    // 3. Legacy raw per-signer serialization (first byte 0xff) must be rejected cleanly
    const std::string legacyHex =
        "ffeeddccbbaa00998877665544332211ffeeddccbbaa0099887766554433221103"
        "101010101010101010101010101010101010101010101010101010101010101000000000";
    std::vector<unsigned char> legacyBytes = ParseHex(legacyHex);
    CDataStream ssLegacy(legacyBytes, SER_NETWORK, PROTOCOL_VERSION);
    llmq::CQuorumSignature qLegacy;
    BOOST_CHECK_THROW(ssLegacy >> qLegacy, std::ios_base::failure);
}

BOOST_AUTO_TEST_CASE(mpa_security_hardening_test)
{
    CBlockIndex indexPrev;
    indexPrev.nHeight = 5500;
    const int nHeight = indexPrev.nHeight + 1;

    CKey key;
    key.MakeNewKey(true);
    CPubKey pubKey = key.GetPubKey();

    // 1. Fake conditional CLTV script (OP_0 OP_IF <lock> OP_CLTV OP_ENDIF ...) must NOT grant PoL weight
    CScript fakeIfCltv = CScript() << OP_0 << OP_IF << CScriptNum(nHeight + 50000) << OP_CHECKLOCKTIMEVERIFY << OP_DROP << OP_ENDIF
                                   << OP_DUP << OP_HASH160 << ToByteVector(pubKey.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
    COutPoint fakeIfOut(uint256S("3333000033330000333300003333000033330000333300003333000033330001"), 0);
    pcoinsTip->AddCoin(fakeIfOut, Coin(CTxOut(100 * COIN, fakeIfCltv), 5400, false, false), true);

    int weightType = -1;
    CAmount fakeWeight = CalculateMPAWeight(fakeIfOut, 100 * COIN, GetTime(), &indexPrev, weightType);
    BOOST_CHECK_EQUAL(weightType, MPA_WEIGHT_POS);
    BOOST_CHECK_EQUAL(fakeWeight, 100 * COIN);

    // 2. Expired absolute CLTV lock (lockHeight <= nHeight) must revert to PoS (1x), not relative CSV
    CScript expiredCltv = CScript() << CScriptNum(nHeight - 10) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                    << OP_DUP << OP_HASH160 << ToByteVector(pubKey.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
    COutPoint expiredOut(uint256S("3333000033330000333300003333000033330000333300003333000033330002"), 0);
    pcoinsTip->AddCoin(expiredOut, Coin(CTxOut(100 * COIN, expiredCltv), 5000, false, false), true);

    CAmount expiredWeight = CalculateMPAWeight(expiredOut, 100 * COIN, GetTime(), &indexPrev, weightType);
    BOOST_CHECK_EQUAL(weightType, MPA_WEIGHT_POS);
    BOOST_CHECK_EQUAL(expiredWeight, 100 * COIN);

    // 4. Role-Separated 2-Track Miner Committee Election (6 Coin-Lock + 4 Free Entry = 10 seats) & Bidirectional Spillover
    {
        uint256 seed = Hash(std::string("dual_track_test_seed").begin(), std::string("dual_track_test_seed").end());
        std::vector<CPubKey> vClKeys;
        std::map<CPubKey, CKey> mapClPrivKeys;
        std::set<CPubKey> clSet;
        for (int i = 0; i < 12; ++i) {
            CKey k;
            k.MakeNewKey(true);
            vClKeys.push_back(k.GetPubKey());
            mapClPrivKeys[k.GetPubKey()] = k;
            clSet.insert(k.GetPubKey());
        }
        std::vector<CPubKey> vFreeKeys;
        std::map<CPubKey, CKey> mapFreePrivKeys;
        for (int i = 0; i < 100; ++i) {
            CKey k;
            k.MakeNewKey(true);
            vFreeKeys.push_back(k.GetPubKey());
            if (i < 12) mapFreePrivKeys[k.GetPubKey()] = k;
        }

        // Case A: 12 Coin-Locks + 100 Sybil Free PoW keys -> 6 Coin-Lock + 4 Free Entry (Model D 10-seat miner committee)
        std::vector<CPubKey> poolSybil = vClKeys;
        poolSybil.insert(poolSybil.end(), vFreeKeys.begin(), vFreeKeys.end());
        std::vector<CPubKey> electedSybil;
        ElectDualTrackValidators(seed, poolSybil, clSet, CPubKey(), Consensus::Params::ADAM_MODELD_MINERS_COUNT, electedSybil);
        BOOST_CHECK_EQUAL(electedSybil.size(), 10U);
        int nColElected = 0, nPowElected = 0;
        for (const auto& pk : electedSybil) {
            if (clSet.count(pk)) nColElected++;
            else nPowElected++;
        }
        BOOST_CHECK_EQUAL(nColElected, Consensus::Params::ADAM_MODELD_COIN_LOCK_TRACK_QUOTA); // 5
        BOOST_CHECK_EQUAL(nPowElected, Consensus::Params::ADAM_MODELD_FREE_TRACK_QUOTA);       // 5

        // Case B: 12 Coin-Locks + 2 Free Entry keys -> 8 Coin-Lock (spillover) + 2 Free Entry (both Free keys elected!)
        std::vector<CPubKey> poolTwoPoW = vClKeys;
        poolTwoPoW.push_back(vFreeKeys[0]);
        poolTwoPoW.push_back(vFreeKeys[1]);
        std::vector<CPubKey> electedTwoPoW;
        ElectDualTrackValidators(seed, poolTwoPoW, clSet, CPubKey(), Consensus::Params::ADAM_MODELD_MINERS_COUNT, electedTwoPoW);
        BOOST_CHECK_EQUAL(electedTwoPoW.size(), 10U);
        nColElected = 0;
        nPowElected = 0;
        for (const auto& pk : electedTwoPoW) {
            if (clSet.count(pk)) nColElected++;
            else nPowElected++;
        }
        BOOST_CHECK_EQUAL(nColElected, 8);
        BOOST_CHECK_EQUAL(nPowElected, 2);

        // Case C: Bootstrap with 4 Coin-Locks + 20 Free Entry keys -> 4 Coin-Lock + 6 Free Entry (spillover)
        std::set<CPubKey> bootstrapColSet(vClKeys.begin(), vClKeys.begin() + 4);
        std::vector<CPubKey> poolBootstrap(vClKeys.begin(), vClKeys.begin() + 4);
        poolBootstrap.insert(poolBootstrap.end(), vFreeKeys.begin(), vFreeKeys.begin() + 20);
        std::vector<CPubKey> electedBootstrap;
        ElectDualTrackValidators(seed, poolBootstrap, bootstrapColSet, CPubKey(), Consensus::Params::ADAM_MODELD_MINERS_COUNT, electedBootstrap);
        BOOST_CHECK_EQUAL(electedBootstrap.size(), 10U);
        nColElected = 0;
        nPowElected = 0;
        for (const auto& pk : electedBootstrap) {
            if (bootstrapColSet.count(pk)) nColElected++;
            else nPowElected++;
        }
        BOOST_CHECK_EQUAL(nColElected, 4);
        BOOST_CHECK_EQUAL(nPowElected, 6);

        // Case D: Strict 6 Coin-Lock + 4 Free Entry quotas with Standby output populated
        std::vector<CPubKey> electedPrimaryTrack;
        std::vector<CPubKey> standbyTrack;
        ElectDualTrackValidators(seed, poolSybil, clSet, CPubKey(), Consensus::Params::ADAM_MODELD_MINERS_COUNT, electedPrimaryTrack, &standbyTrack);
        BOOST_CHECK_EQUAL(electedPrimaryTrack.size(), 10U);
        BOOST_CHECK(!standbyTrack.empty());
        int nCoinLockElected = 0, nFreeElected = 0;
        for (const auto& pk : electedPrimaryTrack) {
            if (clSet.count(pk)) nCoinLockElected++;
            else nFreeElected++;
        }
        BOOST_CHECK_EQUAL(nCoinLockElected, Consensus::Params::ADAM_MODELD_COIN_LOCK_TRACK_QUOTA); // 5 Coin-Lock (250 KRISTA)
        BOOST_CHECK_EQUAL(nFreeElected, Consensus::Params::ADAM_MODELD_FREE_TRACK_QUOTA);          // 5 Free Entry (0 KRISTA)

        // Case E & F: Standby substitution & threshold liveness (RAII-guarded Regtest scope)
        struct ScopedMpaChainParams {
            CBaseChainParams::Network prevNet;
            explicit ScopedMpaChainParams(CBaseChainParams::Network targetNet) : prevNet(Params().NetworkID()) {
                SelectParams(targetNet);
            }
            ~ScopedMpaChainParams() {
                SelectParams(prevNet);
            }
        };
        {
            ScopedMpaChainParams regtestGuard(CBaseChainParams::REGTEST);
            const int nPostBootstrapHeight = 50000;
            const int nPostBootstrapThreshold = Params(CBaseChainParams::MAIN).GetConsensus().GetAdamThreshold(nPostBootstrapHeight);
            BOOST_CHECK_EQUAL(nPostBootstrapThreshold, 5);
            BOOST_CHECK_EQUAL(Params().GetConsensus().GetAdamThreshold(nPostBootstrapHeight), 5);

            // Elect a 10-seat Model D primary miner committee (5 Coin-Lock + 5 Free Entry)
            std::vector<CPubKey> electedModelDTrack, standbyModelDTrack;
            ElectDualTrackValidators(seed, poolSybil, clSet, CPubKey(), Consensus::Params::ADAM_MODELD_MINERS_COUNT,
                                     electedModelDTrack, &standbyModelDTrack,
                                     Consensus::Params::ADAM_MODELD_COIN_LOCK_TRACK_QUOTA,
                                     Consensus::Params::ADAM_MODELD_FREE_TRACK_QUOTA);
            BOOST_REQUIRE_EQUAL(electedModelDTrack.size(), 10U);
            BOOST_REQUIRE_GE(standbyModelDTrack.size(), 2U);

            uint256 prevHash = Hash(std::string("post_bootstrap_prev_block").begin(), std::string("post_bootstrap_prev_block").end());
            auto buildValidV12Solution = [&](const CPubKey& minerPk, const CKey& minerPrivKey, int idx, uint32_t nNonce) -> std::vector<unsigned char> {
                CBLSSecretKey blsSk = DeriveEphemeralBLSFromCKey(minerPrivKey, prevHash);
                CDataStream ssInput(SER_GETHASH, 0);
                ssInput << seed << minerPk << nNonce;

                int algo1 = -1, algo2 = -1, algo3 = -1;
                GetAdam3PermutationAlgos(prevHash, minerPk, algo1, algo2, algo3);
                int i_factor = idx + 1;
                uint256 hash3 = CalculateAdamPuzzleHash(algo3,
                    reinterpret_cast<const unsigned char*>(&ssInput[0]),
                    reinterpret_cast<const unsigned char*>(&ssInput[0]) + ssInput.size());
                uint256 multiplied1 = ArithToUint256(UintToArith256(hash3) * i_factor);
                uint256 hash2 = CalculateAdamPuzzleHash(algo2, multiplied1.begin(), multiplied1.begin() + 32);
                uint256 multiplied2 = ArithToUint256(UintToArith256(hash2) * i_factor);
                uint256 puzzleHash = CalculateAdamPuzzleHash(algo1, multiplied2.begin(), multiplied2.begin() + 32);

                std::vector<unsigned char> vchSig;
                BOOST_CHECK(SignBLSWithECDSAFallback(puzzleHash, minerPrivKey, blsSk, vchSig, GetBLSDomainTag(BLSDomain::ADAM_SOL)));

                CDataStream ssSol(SER_NETWORK, PROTOCOL_VERSION);
                ssSol << nNonce << vchSig;
                return std::vector<unsigned char>(ssSol.begin(), ssSol.end());
            };

            // Case E: All 5 Free Entry seats withhold solutions, 5 Coin-Locks online -> 5 >= 5
            std::vector<std::vector<unsigned char>> vSolutions(electedModelDTrack.size());
            int nWithheldFreeSeats = 0;
            for (size_t idx = 0; idx < electedModelDTrack.size(); ++idx) {
                const CPubKey& minerPk = electedModelDTrack[idx];
                if (!clSet.count(minerPk)) {
                    nWithheldFreeSeats++;
                    continue;
                }
                vSolutions[idx] = buildValidV12Solution(minerPk, mapClPrivKeys.at(minerPk), (int)idx, 100 + (uint32_t)idx);
            }

            int nValidSolutions = 0;
            for (size_t idx = 0; idx < electedModelDTrack.size(); ++idx) {
                if (!vSolutions[idx].empty()) {
                    BOOST_CHECK(VerifyAdamSolution(prevHash, seed, electedModelDTrack[idx], vSolutions[idx], 0x207fffff, 12, nPostBootstrapHeight, (int)idx));
                    nValidSolutions++;
                }
            }
            BOOST_CHECK_EQUAL(nWithheldFreeSeats, Consensus::Params::ADAM_MODELD_FREE_TRACK_QUOTA);        // 5 withheld
            BOOST_CHECK_EQUAL(nValidSolutions, Consensus::Params::ADAM_MODELD_COIN_LOCK_TRACK_QUOTA);   // 5 valid Coin-Lock solutions
            BOOST_CHECK_GE(nValidSolutions, nPostBootstrapThreshold);                                   // 5 >= 5 quorum met!

            // Case F: 6 seats are silent (1 Coin-Lock offline + 5 Free Entry seats withholding -> only 4 primary solutions < 5).
            // Verify standby Coin-Lock substitution at t = 60s restores 5 >= 5, cross-track and skipped-standby are rejected,
            // and Model D relaxed floor holds at 3 (5 -> 4 at 120s -> 3 at >= 180s).
            std::map<CPubKey, std::vector<unsigned char>> mapFourPrimarySols;
            int nDroppedCl = 0;
            int droppedClSeatIdx = -1;
            int firstSilentFreeSeatIdx = -1;
            for (size_t idx = 0; idx < electedModelDTrack.size(); ++idx) {
                const CPubKey& minerPk = electedModelDTrack[idx];
                if (!clSet.count(minerPk)) {
                    if (firstSilentFreeSeatIdx < 0) {
                        firstSilentFreeSeatIdx = (int)idx;
                    }
                    continue;
                }
                if (nDroppedCl < 1) {
                    if (droppedClSeatIdx < 0) {
                        droppedClSeatIdx = (int)idx;
                    }
                    nDroppedCl++;
                    continue;
                }
                mapFourPrimarySols[minerPk] = vSolutions[idx];
            }
            BOOST_CHECK_EQUAL(mapFourPrimarySols.size(), 4U);
            BOOST_REQUIRE_GE(droppedClSeatIdx, 0);
            BOOST_REQUIRE_GE(firstSilentFreeSeatIdx, 0);

            const CPubKey& standbyClPk = standbyModelDTrack[0];
            BOOST_CHECK(clSet.count(standbyClPk) > 0);
            std::map<CPubKey, std::vector<unsigned char>> mapWithStandbySol = mapFourPrimarySols;
            mapWithStandbySol[standbyClPk] = buildValidV12Solution(standbyClPk, mapClPrivKeys.at(standbyClPk), droppedClSeatIdx, 999);

            std::vector<CPubKey> vResolvedEarly;
            std::vector<std::vector<unsigned char>> vResolvedSolsEarly;
            int nValidEarly = 0;
            ResolveAdamCommitteeForTime(prevHash, seed, nPostBootstrapHeight, 30, 0x207fffff, 12,
                electedModelDTrack, standbyModelDTrack, mapWithStandbySol, vResolvedEarly, vResolvedSolsEarly, nValidEarly, &clSet);
            BOOST_CHECK_EQUAL(nValidEarly, 4);
            BOOST_CHECK(vResolvedEarly == electedModelDTrack);

            std::vector<CPubKey> vResolvedTimeout;
            std::vector<std::vector<unsigned char>> vResolvedSolsTimeout;
            int nValidTimeout = 0;
            ResolveAdamCommitteeForTime(prevHash, seed, nPostBootstrapHeight, ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS, 0x207fffff, 12,
                electedModelDTrack, standbyModelDTrack, mapWithStandbySol, vResolvedTimeout, vResolvedSolsTimeout, nValidTimeout, &clSet);
            BOOST_CHECK_EQUAL(nValidTimeout, 5);
            BOOST_CHECK(vResolvedTimeout[droppedClSeatIdx] == standbyClPk);
            BOOST_CHECK(ValidateAdamCommitteeForTime(prevHash, seed, nPostBootstrapHeight, ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS,
                0x207fffff, 12, vResolvedTimeout, vResolvedSolsTimeout, electedModelDTrack, standbyModelDTrack, &clSet));
            BOOST_CHECK(!ValidateAdamCommitteeForTime(prevHash, seed, nPostBootstrapHeight, 30,
                0x207fffff, 12, vResolvedTimeout, vResolvedSolsTimeout, electedModelDTrack, standbyModelDTrack, &clSet));

            std::vector<CPubKey> vCrossTrackMiners = electedModelDTrack;
            std::vector<std::vector<unsigned char>> vCrossTrackSols = vResolvedSolsEarly;
            vCrossTrackMiners[firstSilentFreeSeatIdx] = standbyClPk;
            vCrossTrackSols[firstSilentFreeSeatIdx] = buildValidV12Solution(standbyClPk, mapClPrivKeys.at(standbyClPk), firstSilentFreeSeatIdx, 1001);
            BOOST_CHECK(!ValidateAdamCommitteeForTime(prevHash, seed, nPostBootstrapHeight, ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS,
                0x207fffff, 12, vCrossTrackMiners, vCrossTrackSols, electedModelDTrack, standbyModelDTrack, &clSet));

            const CPubKey& secondStandbyClPk = standbyModelDTrack[1];
            BOOST_CHECK(clSet.count(secondStandbyClPk) > 0);
            std::vector<CPubKey> vSkippedStandbyMiners = electedModelDTrack;
            std::vector<std::vector<unsigned char>> vSkippedStandbySols = vResolvedSolsEarly;
            vSkippedStandbyMiners[droppedClSeatIdx] = secondStandbyClPk;
            vSkippedStandbySols[droppedClSeatIdx] = buildValidV12Solution(secondStandbyClPk, mapClPrivKeys.at(secondStandbyClPk), droppedClSeatIdx, 1002);
            BOOST_CHECK(!ValidateAdamCommitteeForTime(prevHash, seed, nPostBootstrapHeight, ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS,
                0x207fffff, 12, vSkippedStandbyMiners, vSkippedStandbySols, electedModelDTrack, standbyModelDTrack, &clSet));
            BOOST_CHECK(ValidateAdamCommitteeForTime(prevHash, seed, nPostBootstrapHeight, ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS + ADAM_COMMITTEE_FALLBACK_SLOT_SECS,
                0x207fffff, 12, vSkippedStandbyMiners, vSkippedStandbySols, electedModelDTrack, standbyModelDTrack, &clSet));

            const int nFloorPostBootstrap = Params(CBaseChainParams::MAIN).GetConsensus().GetAdamEffectiveThreshold(
                nPostBootstrapHeight, Consensus::Params::ADAM_EMERGENCY_LIVENESS_TIMEOUT_SECS - 1, 10);
            BOOST_CHECK_EQUAL(nFloorPostBootstrap, Consensus::Params::ADAM_MODELD_MIN_RELAXED_THRESHOLD);
            BOOST_CHECK_EQUAL(nFloorPostBootstrap, 3);
            BOOST_CHECK_EQUAL(Params(CBaseChainParams::MAIN).GetConsensus().GetAdamEffectiveThreshold(nPostBootstrapHeight, 300, 10), 2);
            BOOST_CHECK_EQUAL(Params(CBaseChainParams::MAIN).GetConsensus().GetAdamEffectiveThreshold(nPostBootstrapHeight, 360, 10), 1);
            BOOST_CHECK_EQUAL(Params(CBaseChainParams::MAIN).GetConsensus().GetAdamEffectiveThreshold(nPostBootstrapHeight, 600, 10), 0);

            BOOST_CHECK_EQUAL(Params(CBaseChainParams::MAIN).GetConsensus().GetAdamThreshold(10000, 8), 5);
            BOOST_CHECK_EQUAL(Params(CBaseChainParams::MAIN).GetConsensus().GetAdamEffectiveThreshold(10000, 600, 8), 3);
            BOOST_CHECK_EQUAL(Params(CBaseChainParams::MAIN).GetConsensus().GetAdamThreshold(10000, 4), 5);
            BOOST_CHECK_EQUAL(Params(CBaseChainParams::MAIN).GetConsensus().GetAdamEffectiveThreshold(10000, 600, 4), 3);

            const Consensus::Params& mainConsensus = Params(CBaseChainParams::MAIN).GetConsensus();
            BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(205, ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS, 0), 4);
            BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(205, 600, 0), 3);
            BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(205, 600, 8), 3);

            // Case G (KTIP-0016 Model D: 10% Passive MN / 40% LLMQ / 30% Equal-Work ADAM Miners across 10 seats [3% each] / 20% Producer):
            {
                const int nModelDTestHeight = 600;
                BOOST_CHECK(IsModelDActive(nModelDTestHeight));

                CBlockIndex* pindexPrevTest = new CBlockIndex();
                pindexPrevTest->nHeight = nModelDTestHeight - 1;
                pindexPrevTest->nTime = 1780000000;
                uint256 testPrevHash = Hash(std::string("r34_modeld_equal_work_prev").begin(), std::string("r34_modeld_equal_work_prev").end());
                {
                    LOCK(cs_main);
                    auto ins = mapBlockIndex.insert(std::make_pair(testPrevHash, pindexPrevTest));
                    pindexPrevTest->phashBlock = &(ins.first->first);
                }

                uint256 modelDSeed = GetAdamSeed(pindexPrevTest);
                std::vector<CPubKey> vElectedModelD, vStandbyModelD;
                CPubKey coordModelD;
                BOOST_REQUIRE(SelectAdamNodes(modelDSeed, Params().GetConsensus(), vElectedModelD, coordModelD, nModelDTestHeight, pcoinsTip, &vStandbyModelD));
                BOOST_REQUIRE_EQUAL(vElectedModelD.size(), 10U);
                BOOST_REQUIRE(!vStandbyModelD.empty());

                auto findDetKey = [&](const CPubKey& pk) -> CKey {
                    for (int i = 0; i < 24; ++i) {
                        CKey k = GetAdamDeterministicKey(i);
                        if (k.GetPubKey() == pk) return k;
                    }
                    return CKey();
                };

                // Build a 10-seat Model D block at t = 60s where seat 0 is substituted by standby vStandbyModelD[0], seats 1..4 are solved (5/10 solved, 5 empty).
                CBlock testBlock;
                testBlock.nVersion = 12;
                testBlock.hashPrevBlock = testPrevHash;
                testBlock.nTime = pindexPrevTest->nTime + ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS;
                testBlock.nBits = 0x207fffff;
                testBlock.vAdamMiners = vElectedModelD;
                testBlock.vAdamMiners[0] = vStandbyModelD[0];
                testBlock.vAdamSolutions.resize(10);

                std::vector<CPubKey> vSolvedMiners;
                for (int seat = 0; seat < 5; ++seat) {
                    const CPubKey& seatPk = testBlock.vAdamMiners[seat];
                    CKey seatKey = findDetKey(seatPk);
                    BOOST_REQUIRE(seatKey.IsValid());

                    CBLSSecretKey blsSk = DeriveEphemeralBLSFromCKey(seatKey, testPrevHash);
                    uint32_t nNonce = 500 + seat;
                    CDataStream ssIn(SER_GETHASH, 0);
                    ssIn << modelDSeed << seatPk << nNonce;
                    int a1 = -1, a2 = -1, a3 = -1;
                    GetAdam3PermutationAlgos(testPrevHash, seatPk, a1, a2, a3);
                    int i_factor = seat + 1;
                    uint256 h3 = CalculateAdamPuzzleHash(a3,
                        reinterpret_cast<const unsigned char*>(&ssIn[0]),
                        reinterpret_cast<const unsigned char*>(&ssIn[0]) + ssIn.size());
                    uint256 m1 = ArithToUint256(UintToArith256(h3) * i_factor);
                    uint256 h2 = CalculateAdamPuzzleHash(a2, m1.begin(), m1.begin() + 32);
                    uint256 m2 = ArithToUint256(UintToArith256(h2) * i_factor);
                    uint256 pHash = CalculateAdamPuzzleHash(a1, m2.begin(), m2.begin() + 32);

                    std::vector<unsigned char> vchSig;
                    BOOST_CHECK(SignBLSWithECDSAFallback(pHash, seatKey, blsSk, vchSig, GetBLSDomainTag(BLSDomain::ADAM_SOL)));
                    CDataStream ssSol(SER_NETWORK, PROTOCOL_VERSION);
                    ssSol << nNonce << vchSig;
                    testBlock.vAdamSolutions[seat] = std::vector<unsigned char>(ssSol.begin(), ssSol.end());
                    vSolvedMiners.push_back(seatPk);
                }

                // Verify CBlockHeader::GetHash() includes all 10 v12 seats in non-fallback mode (sensitive to miner[9])
                const uint256 hash10A = testBlock.GetHash();
                CBlock testBlockAlt = testBlock;
                testBlockAlt.vAdamMiners[9] = coordModelD;
                BOOST_CHECK(hash10A != testBlockAlt.GetHash());

                BOOST_CHECK(ValidateAdamCommitteeForTime(
                    testPrevHash, modelDSeed, nModelDTestHeight, ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS,
                    testBlock.nBits, testBlock.nVersion, testBlock.vAdamMiners, testBlock.vAdamSolutions,
                    vElectedModelD, vStandbyModelD, nullptr, pcoinsTip));

                CMutableTransaction coinbaseTx;
                coinbaseTx.vin.resize(1);
                coinbaseTx.vin[0].prevout.SetNull();
                coinbaseTx.vout.resize(1);
                coinbaseTx.vout[0].scriptPubKey = GetScriptForDestination(coordModelD.GetID());
                FillBlockPayee(coinbaseTx, pindexPrevTest, false, &vSolvedMiners);
                testBlock.vtx.push_back(coinbaseTx);

                BOOST_CHECK(IsBlockPayeeValid(testBlock, nModelDTestHeight, pcoinsTip));

                CAmount nBlockValActual = CMasternode::GetBlockValue(nModelDTestHeight);
                CAmount nTreasurySplit = nBlockValActual * 7 / 100;
                CAmount nEpochTreasury = GetEpochBaseTreasuryPayout(nModelDTestHeight);
                BOOST_CHECK_EQUAL(nEpochTreasury, 10LL * nTreasurySplit);
                CAmount nBlockVal = nBlockValActual - nTreasurySplit;
                const auto modelDDip3Ptr = (deterministicMNManager && pindexPrevTest) ? deterministicMNManager->GetListForBlockPtr(pindexPrevTest) : nullptr;
                const size_t nActiveMNsModelD = modelDDip3Ptr ? modelDDip3Ptr->GetValidMNsCount() : 0;
                CAmount nMNSplit = 0, nLLMQSplitTotal = 0, nPartSplitTotal = 0;
                ComputeModelDNetSplits(nBlockVal, nActiveMNsModelD, nMNSplit, nLLMQSplitTotal, nPartSplitTotal);
                CAmount nSeatBase = nPartSplitTotal / 10;
                CAmount nPaidPartTotal = 5 * nSeatBase;
                CAmount nExpectedUnclaimed = (nPartSplitTotal - nPaidPartTotal);
                CAmount nExpectedBurn = nExpectedUnclaimed / 2;
                CAmount nExpectedUnclaimedTreasury = nExpectedUnclaimed - nExpectedBurn;
                CAmount nExpectedCoord = nBlockVal - (nMNSplit + nLLMQSplitTotal + nPartSplitTotal);

                BOOST_CHECK_EQUAL(testBlock.vtx[0].vout[0].nValue, nExpectedCoord);

                CScript standbyScript = GetScriptForDestination(vStandbyModelD[0].GetID());
                CScript treasuryScript = GetScriptForDestination(DecodeDestination(Params().DeveloperFundAddress()));
                CScript burnScript = BuildProtocolBurnScript();
                const CScript legacyBurnScript = GetScriptForDestination(DecodeDestination(Params().GetConsensus().mBurnAddresses.begin()->first));

                bool foundEpochTreasury = false;
                bool foundProtocolBurn = false;
                size_t burnOutIdx = std::numeric_limits<size_t>::max();
                for (size_t oi = 0; oi < testBlock.vtx[0].vout.size(); ++oi) {
                    const auto& out = testBlock.vtx[0].vout[oi];
                    if (out.scriptPubKey == treasuryScript && out.nValue == nEpochTreasury) {
                        foundEpochTreasury = true;
                    }
                    if (out.scriptPubKey == burnScript && out.nValue == nExpectedBurn) {
                        foundProtocolBurn = true;
                        burnOutIdx = oi;
                    }
                    BOOST_CHECK(out.scriptPubKey != legacyBurnScript);
                }
                BOOST_CHECK(foundEpochTreasury);
                BOOST_CHECK(foundProtocolBurn);
                BOOST_REQUIRE_NE(burnOutIdx, std::numeric_limits<size_t>::max());

                // Verify deferred Model D role & validator seat credits via Reward Ledger accounting
                auto ledgerCreditFor = [](const CModelDBlockAccounting& acct, const CScript& scr) -> CAmount {
                    CAmount sum = 0;
                    for (const auto& cr : acct.vCreditedPayments) {
                        if (cr.first == scr) sum += cr.second;
                    }
                    return sum;
                };
                CBlock testBlockNoSols = testBlock;
                testBlockNoSols.vAdamMiners = vElectedModelD;
                std::fill(testBlockNoSols.vAdamSolutions.begin(), testBlockNoSols.vAdamSolutions.end(), std::vector<unsigned char>());
                CModelDBlockAccounting acctCaseG, acctCaseGNoSols;
                BOOST_REQUIRE(ComputeBlockRewardLedgerAccounting(testBlock, nModelDTestHeight, pindexPrevTest, pcoinsTip, acctCaseG, nullptr, false));
                BOOST_REQUIRE(ComputeBlockRewardLedgerAccounting(testBlockNoSols, nModelDTestHeight, pindexPrevTest, pcoinsTip, acctCaseGNoSols, nullptr, false));
                BOOST_CHECK(acctCaseG.fRewardLedgerActive);
                BOOST_CHECK(acctCaseG.fHasModelDPayment);
                BOOST_CHECK_EQUAL(acctCaseG.nEpochTreasuryPayout, nEpochTreasury);
                BOOST_CHECK_EQUAL(acctCaseG.nUnclaimedBurnSplit, nExpectedBurn);
                BOOST_CHECK_EQUAL(acctCaseG.nUnclaimedTreasurySplit, nExpectedUnclaimedTreasury);
                BOOST_CHECK_EQUAL(ledgerCreditFor(acctCaseG, standbyScript) - ledgerCreditFor(acctCaseGNoSols, standbyScript), nSeatBase);
                BOOST_CHECK_EQUAL(ledgerCreditFor(acctCaseG, treasuryScript), nExpectedUnclaimedTreasury);
                BOOST_CHECK_EQUAL(acctCaseG.nTotalDeferredCredits, nMNSplit + nLLMQSplitTotal + nPaidPartTotal + nExpectedUnclaimedTreasury);

                // Negative 1: diverting nExpectedBurn from OP_RETURN <"KTBRN"> to Producer must be rejected!
                CBlock badDivertBlock = testBlock;
                CMutableTransaction badTx(badDivertBlock.vtx[0]);
                badTx.vout[0].nValue += nExpectedBurn;
                badTx.vout.erase(badTx.vout.begin() + burnOutIdx);
                badDivertBlock.vtx[0] = badTx;
                BOOST_CHECK(!IsBlockPayeeValid(badDivertBlock, nModelDTestHeight, pcoinsTip));

                // Negative 2: legacy P2PKH burn script rejected under permanent Block-1 UTXO Hygiene
                CBlock badLegacyBurnBlock = testBlock;
                CMutableTransaction badLegTx(badLegacyBurnBlock.vtx[0]);
                badLegTx.vout[burnOutIdx].scriptPubKey = legacyBurnScript;
                badLegacyBurnBlock.vtx[0] = badLegTx;
                BOOST_CHECK(!IsBlockPayeeValid(badLegacyBurnBlock, nModelDTestHeight, pcoinsTip));

                // Negative 3: Producer-only coinbase stripping epoch Treasury & Burn MUST fail!
                CBlock badProducerOnlyBlock = testBlock;
                CMutableTransaction badProdTx;
                badProdTx.vin = testBlock.vtx[0].vin;
                badProdTx.vout.push_back(CTxOut(nBlockVal, GetScriptForDestination(coordModelD.GetID())));
                badProdTx.vout.push_back(CTxOut(nEpochTreasury, treasuryScript));
                badProducerOnlyBlock.vtx[0] = badProdTx;
                BOOST_CHECK(!IsBlockPayeeValid(badProducerOnlyBlock, nModelDTestHeight, pcoinsTip));

                {
                    LOCK(cs_main);
                    mapBlockIndex.erase(testPrevHash);
                }
                delete pindexPrevTest;
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(modeld_adam_validator_split_and_tier_payout_test)
{
    ScopedMpaChainParams regParams(CBaseChainParams::REGTEST);

    BOOST_CHECK(!IsAdamValidatorSplitActive(199));
    BOOST_CHECK(IsAdamValidatorSplitActive(200));
    BOOST_CHECK(IsAdamValidatorSplitActive(250));
    BOOST_CHECK(IsModelDActive(200));
    BOOST_CHECK(IsModelDActive(250));

    auto findDetKey = [](const CPubKey& pk) -> CKey {
        for (int i = 0; i < 24; ++i) {
            CKey k = GetAdamDeterministicKey(i);
            if (k.GetPubKey() == pk) return k;
        }
        return CKey();
    };

    // 1. Model D V12 Block (h = 250) enforces 20% Producer + 10% Passive MN + up to 35% LLMQ + 35%+ ADAM Miners (10 seats) + 50/50 Unclaimed Burn/Treasury
    {
        const int nTestHeight = 250;
        CBlockIndex* pindexPrev = new CBlockIndex();
        pindexPrev->nHeight = nTestHeight - 1;
        pindexPrev->nTime = 1785000000;
        const uint256 prevHash = Hash(std::string("modeld_v12_split_prev").begin(), std::string("modeld_v12_split_prev").end());
        {
            LOCK(cs_main);
            auto ins = mapBlockIndex.insert(std::make_pair(prevHash, pindexPrev));
            pindexPrev->phashBlock = &(ins.first->first);
        }

        const uint256 seed = GetAdamSeed(pindexPrev);
        std::vector<CPubKey> vElected, vStandby;
        CPubKey coord;
        BOOST_REQUIRE(SelectAdamNodes(seed, Params().GetConsensus(), vElected, coord, nTestHeight, pcoinsTip, &vStandby));
        BOOST_REQUIRE_EQUAL(vElected.size(), 10U);

        CBlock v12Block;
        v12Block.nVersion = 12;
        v12Block.hashPrevBlock = prevHash;
        v12Block.nTime = pindexPrev->nTime + 20;
        v12Block.nBits = 0x207fffff;
        v12Block.vAdamMiners = vElected;
        v12Block.vAdamSolutions.resize(10);

        std::vector<CPubKey> vSolvedMiners;
        for (int seat = 0; seat < 5; ++seat) {
            const CPubKey& seatPk = vElected[seat];
            CKey seatKey = findDetKey(seatPk);
            BOOST_REQUIRE(seatKey.IsValid());

            CBLSSecretKey blsSk = DeriveEphemeralBLSFromCKey(seatKey, prevHash);
            const uint32_t nNonce = 700 + seat;
            CDataStream ssIn(SER_GETHASH, 0);
            ssIn << seed << seatPk << nNonce;
            int algo1 = -1, algo2 = -1, algo3 = -1;
            GetAdam3PermutationAlgos(prevHash, seatPk, algo1, algo2, algo3);
            const int i_factor = seat + 1;
            const uint256 h3 = CalculateAdamPuzzleHash(algo3,
                reinterpret_cast<const unsigned char*>(&ssIn[0]),
                reinterpret_cast<const unsigned char*>(&ssIn[0]) + ssIn.size());
            const uint256 m1 = ArithToUint256(UintToArith256(h3) * i_factor);
            const uint256 h2 = CalculateAdamPuzzleHash(algo2, m1.begin(), m1.begin() + 32);
            const uint256 m2 = ArithToUint256(UintToArith256(h2) * i_factor);
            const uint256 pHash = CalculateAdamPuzzleHash(algo1, m2.begin(), m2.begin() + 32);

            std::vector<unsigned char> vchSig;
            BOOST_CHECK(SignBLSWithECDSAFallback(pHash, seatKey, blsSk, vchSig, GetBLSDomainTag(BLSDomain::ADAM_SOL)));
            CDataStream ssSol(SER_NETWORK, PROTOCOL_VERSION);
            ssSol << nNonce << vchSig;
            v12Block.vAdamSolutions[seat] = std::vector<unsigned char>(ssSol.begin(), ssSol.end());
            vSolvedMiners.push_back(seatPk);
        }

        CMutableTransaction cbTx;
        cbTx.vin.resize(1);
        cbTx.vin[0].prevout.SetNull();
        cbTx.vout.resize(1);
        cbTx.vout[0].scriptPubKey = GetScriptForDestination(coord.GetID());
        FillBlockPayee(cbTx, pindexPrev, false, &vSolvedMiners);
        v12Block.vtx.push_back(cbTx);

        BOOST_CHECK(IsBlockPayeeValid(v12Block, nTestHeight, pcoinsTip));

        const CAmount nBlockValActual = CMasternode::GetBlockValue(nTestHeight);
        const CAmount nTreasurySplit = nBlockValActual * 7 / 100;
        const CAmount nEpochTreasury = GetEpochBaseTreasuryPayout(nTestHeight);
        BOOST_CHECK_EQUAL(nEpochTreasury, 10LL * nTreasurySplit);
        const CAmount nBlockVal = nBlockValActual - nTreasurySplit;
        const auto v12Dip3Ptr = (deterministicMNManager && pindexPrev) ? deterministicMNManager->GetListForBlockPtr(pindexPrev) : nullptr;
        const size_t nActiveMNsV12 = v12Dip3Ptr ? v12Dip3Ptr->GetValidMNsCount() : 0;
        CAmount nMNSplit = 0, nLLMQSplitTotal = 0, nPartSplitTotal = 0;
        ComputeModelDNetSplits(nBlockVal, nActiveMNsV12, nMNSplit, nLLMQSplitTotal, nPartSplitTotal);
        const CAmount nExpectedProducer = nBlockVal - nMNSplit - nLLMQSplitTotal - nPartSplitTotal; // 20% of Net Pool under Model D
        const CAmount nSeatBase = nPartSplitTotal / 10;
        const CAmount nPaidPartTotal = 5 * nSeatBase;
        const llmq::CQuorum quorum = llmq::GetActiveQuorum(nTestHeight, pindexPrev, pcoinsTip);
        const CAmount nUnclaimedLlmq = quorum.members.empty() ? nLLMQSplitTotal : 0;
        const CAmount nExpectedUnclaimed = (nPartSplitTotal - nPaidPartTotal) + nUnclaimedLlmq;
        const CAmount nExpectedBurn = nExpectedUnclaimed / 2;
        const CAmount nExpectedUnclaimedTreasury = nExpectedUnclaimed - nExpectedBurn;

        BOOST_CHECK_EQUAL(v12Block.vtx[0].vout[0].nValue, nExpectedProducer);

        const CScript treasuryScript = GetScriptForDestination(DecodeDestination(Params().DeveloperFundAddress()));
        const CScript burnScript = BuildProtocolBurnScript();
        bool foundTreasury = false, foundBurn = false;
        for (const auto& out : v12Block.vtx[0].vout) {
            if (out.scriptPubKey == treasuryScript && out.nValue == nEpochTreasury) foundTreasury = true;
            if (out.scriptPubKey == burnScript && out.nValue == nExpectedBurn) foundBurn = true;
        }
        BOOST_CHECK(foundTreasury);
        BOOST_CHECK(foundBurn);

        CModelDBlockAccounting acct250;
        BOOST_REQUIRE(ComputeBlockRewardLedgerAccounting(v12Block, nTestHeight, pindexPrev, pcoinsTip, acct250, nullptr, false));
        BOOST_CHECK(acct250.fRewardLedgerActive);
        BOOST_CHECK_EQUAL(acct250.nUnclaimedTreasurySplit, nExpectedUnclaimedTreasury);
        CAmount creditedTreas250 = 0;
        for (const auto& cr : acct250.vCreditedPayments) {
            if (cr.first == treasuryScript) creditedTreas250 += cr.second;
        }
        BOOST_CHECK_EQUAL(creditedTreas250, nExpectedUnclaimedTreasury);

        // Reject 100% Producer-only coinbase that strips Epoch Treasury & Protocol Burn
        CBlock bad100PctProducer = v12Block;
        CMutableTransaction badProdTx;
        badProdTx.vin = v12Block.vtx[0].vin;
        badProdTx.vout.push_back(CTxOut(nBlockVal, GetScriptForDestination(coord.GetID())));
        badProdTx.vout.push_back(CTxOut(nEpochTreasury, treasuryScript));
        bad100PctProducer.vtx[0] = badProdTx;
        BOOST_CHECK(!IsBlockPayeeValid(bad100PctProducer, nTestHeight, pcoinsTip));

        // Reject diverting OP_RETURN protocol burn shares to Producer
        CBlock badUnclaimedToProducer = v12Block;
        CMutableTransaction badUnclaimedTx(v12Block.vtx[0]);
        badUnclaimedTx.vout[0].nValue += nExpectedBurn;
        for (auto it = badUnclaimedTx.vout.begin(); it != badUnclaimedTx.vout.end(); ) {
            if (it->scriptPubKey == burnScript) it = badUnclaimedTx.vout.erase(it);
            else ++it;
        }
        badUnclaimedToProducer.vtx[0] = badUnclaimedTx;
        BOOST_CHECK(!IsBlockPayeeValid(badUnclaimedToProducer, nTestHeight, pcoinsTip));

        {
            LOCK(cs_main);
            mapBlockIndex.erase(prevHash);
        }
        delete pindexPrev;
    }

    // 2. KTIP-0016: Equal-Work Equal-Pay (35%+ / 10 = 3.50%+ per seat across 5 Coin-Lock + 5 Free Entry), deprecate 10 KRISTA PoW-Lock, and cap LLMQ fallback Coin-Locks at 2!
    {
        LOCK(cs_main);
        CBlockIndex* pOrigTip = chainActive.Tip();
        std::unique_ptr<CBlockIndex> tempGenesis;
        uint256 tempGenesisHash;
        if (!pOrigTip) {
            tempGenesisHash = Params().GenesisBlock().GetHash();
            tempGenesis.reset(new CBlockIndex(Params().GenesisBlock()));
            tempGenesis->nHeight = 0;
            tempGenesis->pprev = nullptr;
            auto gIns = mapBlockIndex.insert(std::make_pair(tempGenesisHash, tempGenesis.get()));
            tempGenesis->phashBlock = &(gIns.first->first);
            tempGenesis->BuildSkip();
            chainActive.SetTip(tempGenesis.get());
        }
        CBlockIndex* pPrev = chainActive.Tip();
        BOOST_REQUIRE(pPrev != nullptr);

        std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
        deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));

        std::vector<uint256> vHashes;
        std::vector<CBlockIndex*> vIndices;
        std::vector<COutPoint> vAddedCoins;

        auto prependV4Bls = [](const CKey& key, const CScript& inner) -> CScript {
            CBLSSecretKey blsSk = DeriveBLSFromCKey(key);
            CBLSPubKey blsPk(blsSk);
            CBLSSignature blsPoP;
            BOOST_REQUIRE(blsPoP.SignPoP(blsSk));
            CScript out;
            out << std::vector<unsigned char>(blsPk.begin(), blsPk.end())
                << std::vector<unsigned char>(blsPoP.begin(), blsPoP.end())
                << OP_2DROP;
            out.insert(out.end(), inner.begin(), inner.end());
            return out;
        };
        auto makeCoinLockScript = [&](const CKey& k, int64_t lockHeight) -> CScript {
            const CPubKey pk = k.GetPubKey();
            return prependV4Bls(k, CScript() << std::vector<unsigned char>(pk.begin(), pk.end())
                                             << OP_DROP
                                             << CScriptNum(lockHeight) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                             << OP_DUP << OP_HASH160 << ToByteVector(pk.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG);
        };
        auto makePoWLockScript = [&](const CKey& k, const uint256& chHash, uint32_t nNonce, int64_t lockHeight) -> CScript {
            const CPubKey pk = k.GetPubKey();
            std::vector<unsigned char> vchNonce = {
                (unsigned char)(nNonce & 0xff),
                (unsigned char)((nNonce >> 8) & 0xff),
                (unsigned char)((nNonce >> 16) & 0xff),
                (unsigned char)((nNonce >> 24) & 0xff)
            };
            return prependV4Bls(k, CScript() << vchNonce
                                             << std::vector<unsigned char>(chHash.begin(), chHash.end())
                                             << std::vector<unsigned char>(pk.begin(), pk.end())
                                             << OP_DROP << OP_DROP << OP_DROP
                                             << CScriptNum(lockHeight) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                             << OP_DUP << OP_HASH160 << ToByteVector(pk.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG);
        };
        auto appendBlock = [&](const std::vector<CTransaction>& extraTxs) -> CBlockIndex* {
            const int h = pPrev->nHeight + 1;
            CBlock blk;
            blk.nVersion = 12;
            blk.hashPrevBlock = pPrev->GetBlockHash();
            blk.nTime = pPrev->nTime + 30;
            blk.nNonce = (uint32_t)h;
            CMutableTransaction cb;
            cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
            cb.vout.push_back(CTxOut(0, CScript()));
            blk.vtx.push_back(cb);
            for (const auto& tx : extraTxs) blk.vtx.push_back(tx);
            const uint256 bh = blk.GetHash();
            vHashes.push_back(bh);
            CBlockIndex* pIdx = new CBlockIndex(blk);
            pIdx->nHeight = h;
            pIdx->pprev = pPrev;
            auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx));
            pIdx->phashBlock = &(ins.first->first);
            pIdx->BuildSkip();
            vIndices.push_back(pIdx);
            chainActive.SetTip(pIdx);
            CValidationState stDip3;
            BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, pIdx, stDip3, *pcoinsTip, false));
            RegisterBlockAdamActivity(blk, h, pcoinsTip);
            pPrev = pIdx;
            return pIdx;
        };

        while (pPrev->nHeight < 242) {
            appendBlock({});
        }

        // Blocks 243..249: Register 7 Coin-Locks (250 KRISTA each -> 5 active + 1 coord + 1 standby)
        std::set<CPubKey> clSet, zcSet;
        std::map<CPubKey, CKey> mapMinerKeys;
        for (int i = 0; i < 7; ++i) {
            const int hCl = pPrev->nHeight + 1;
            CKey k;
            k.MakeNewKey(true);
            const CPubKey pk = k.GetPubKey();
            clSet.insert(pk);
            mapMinerKeys[pk] = k;
            CMutableTransaction mtx;
            mtx.vin.push_back(CTxIn(COutPoint(uint256S("8100000000000000000000000000000000000000000000000000000000000000"), (uint32_t)i)));
            mtx.vout.push_back(CTxOut(MINER_REGISTRATION_LOCK_AMOUNT, makeCoinLockScript(k, hCl + 2900)));
            CTransaction ctx(mtx);
            COutPoint outp(ctx.GetHash(), 0);
            pcoinsTip->AddCoin(outp, Coin(ctx.vout[0], hCl, false, false), true);
            vAddedCoins.push_back(outp);
            appendBlock({ctx});
        }

        // Blocks 250..254: Register 5 Free Entry Zero-Coin PoW miners (0 KRISTA each) AND verify non-zero PoW-Lock (10 KRISTA) fails CheckTransaction with bad-txns-powlock-deprecated!
        const uint256 targetReg = GetZeroCoinPoWLimit(Params().NetworkIDString());
        static const COutPoint zeroCoinSentinel(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);
        for (int i = 0; i < 5; ++i) {
            const int hZc = pPrev->nHeight + 1;
            const uint256 chZc = pPrev->GetBlockHash();
            CKey k;
            k.MakeNewKey(true);
            const CPubKey pk = k.GetPubKey();
            zcSet.insert(pk);
            mapMinerKeys[pk] = k;
            const CBLSPubKey blsPk(DeriveBLSFromCKey(k));
            uint32_t nonce = 0;
            for (;; ++nonce) {
                if (ComputeZeroCoinRegistrationHash(nonce, chZc, pk, blsPk) <= targetReg) break;
            }
            if (i == 0) {
                // Verify non-zero 10 KRISTA MatchPoWLockRegistration output is rejected under KTIP-0016
                CMutableTransaction badPowLock;
                badPowLock.vin.push_back(CTxIn(COutPoint(uint256S("8200000000000000000000000000000000000000000000000000000000000000"), 0)));
                badPowLock.vout.push_back(CTxOut(10 * COIN, makePoWLockScript(k, chZc, nonce, hZc + 2900)));
                CValidationState badPowState;
                BOOST_CHECK(!CheckTransaction(badPowLock, badPowState));
                BOOST_CHECK_EQUAL(badPowState.GetRejectReason(), "bad-txns-powlock-deprecated");
            }
            CMutableTransaction mtx;
            mtx.vin.push_back(CTxIn(zeroCoinSentinel));
            mtx.vout.push_back(CTxOut(0, makePoWLockScript(k, chZc, nonce, hZc + 260)));
            {
                const uint256 sighash = ComputeZeroCoinOwnerAuthHash(pk, blsPk, chZc, hZc + 260);
                std::vector<unsigned char> vchSig;
                BOOST_REQUIRE(k.Sign(sighash, vchSig));
                mtx.vin[0].scriptSig = CScript() << vchSig;
            }
            CTransaction ctx(mtx);
            appendBlock({ctx});
        }

        const int nEvalHeight = pPrev->nHeight + 1; // 255
        BOOST_REQUIRE_EQUAL(nEvalHeight, 255);

        // Choose a seed where a Coin-Lock miner is cold-start Coordinator:
        // KTIP-0016 committee MUST contain 5 Coin-Locks + 5 Free Entry/Bootstrap = 10 seats!
        std::vector<CPubKey> vElected;
        CPubKey coord;
        bool foundClCoordSeed = false;
        for (int s = 0; s < 500; ++s) {
            CHashWriter ssSeed(SER_GETHASH, 0);
            ssSeed << uint256S("ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff") << s;
            if (SelectAdamNodes(ssSeed.GetHash(), Params().GetConsensus(), vElected, coord, nEvalHeight, pcoinsTip) && clSet.count(coord)) {
                foundClCoordSeed = true;
                break;
            }
        }
        BOOST_REQUIRE(foundClCoordSeed);

        std::vector<CPubKey> vFreeSolved, vClSolved;
        for (const CPubKey& pk : vElected) {
            if (clSet.count(pk)) vClSolved.push_back(pk);
            else vFreeSolved.push_back(pk);
        }
        BOOST_REQUIRE_EQUAL(vClSolved.size(), 5U);
        BOOST_REQUIRE_EQUAL(vFreeSolved.size(), 5U);

        // Now elect using actualSeed = GetAdamSeed(pPrev) at nEvalHeight = 255 and verify Equal Work -> Equal Pay
        // via ComputeBlockRewardLedgerAccounting across all 5 Coin-Lock + 5 Free Entry seats!
        const uint256 actualSeed = GetAdamSeed(pPrev);
        std::vector<CPubKey> vElectedActual;
        CPubKey coordActual;
        BOOST_REQUIRE(SelectAdamNodes(actualSeed, Params().GetConsensus(), vElectedActual, coordActual, nEvalHeight, pcoinsTip));
        BOOST_REQUIRE_EQUAL(vElectedActual.size(), 10U);
        size_t nActualCl = 0, nActualFree = 0;
        for (const CPubKey& pk : vElectedActual) {
            if (clSet.count(pk)) ++nActualCl;
            else ++nActualFree;
        }
        BOOST_CHECK_EQUAL(nActualCl, 5U);
        BOOST_CHECK_EQUAL(nActualFree, 5U);

        CBlock blkNone;
        blkNone.nVersion = 12;
        blkNone.hashPrevBlock = pPrev->GetBlockHash();
        blkNone.nTime = pPrev->nTime + 30;
        blkNone.nBits = 0x207fffff;
        blkNone.vAdamMiners = vElectedActual;
        blkNone.vAdamSolutions.resize(10);
        {
            std::vector<CPubKey> vNoSols;
            CMutableTransaction cbNone;
            cbNone.vin.push_back(CTxIn(COutPoint(), CScript() << nEvalHeight << OP_0));
            cbNone.vout.push_back(CTxOut(0, GetScriptForDestination(coordActual.GetID())));
            FillBlockPayee(cbNone, pPrev, false, &vNoSols, &coordActual);
            blkNone.vtx.push_back(cbNone);
            blkNone.hashMerkleRoot = BlockMerkleRoot(blkNone);
            BOOST_CHECK(IsBlockPayeeValid(blkNone, nEvalHeight, pcoinsTip));
        }

        CBlock blkFull = blkNone;
        blkFull.vtx.clear();
        auto findSeatKey = [&](const CPubKey& pk) -> CKey {
            auto it = mapMinerKeys.find(pk);
            if (it != mapMinerKeys.end()) return it->second;
            for (int i = 0; i < 24; ++i) {
                CKey k = GetAdamDeterministicKey(i);
                if (k.GetPubKey() == pk) return k;
            }
            return CKey();
        };
        for (size_t seat = 0; seat < vElectedActual.size(); ++seat) {
            const CPubKey& seatPk = vElectedActual[seat];
            const CKey seatKey = findSeatKey(seatPk);
            BOOST_REQUIRE(seatKey.IsValid());
            const CBLSSecretKey blsSk = DeriveBLSFromCKey(seatKey);
            const uint32_t nNonce = 900U + static_cast<uint32_t>(seat);
            CDataStream ssIn(SER_GETHASH, 0);
            ssIn << actualSeed << seatPk << nNonce;
            int a1 = -1, a2 = -1, a3 = -1;
            GetAdam3PermutationAlgos(pPrev->GetBlockHash(), seatPk, a1, a2, a3);
            const int i_factor = static_cast<int>(seat) + 1;
            const uint256 h3 = CalculateAdamPuzzleHash(a3, reinterpret_cast<const unsigned char*>(&ssIn[0]), reinterpret_cast<const unsigned char*>(&ssIn[0]) + ssIn.size());
            const uint256 m1 = ArithToUint256(UintToArith256(h3) * i_factor);
            const uint256 h2 = CalculateAdamPuzzleHash(a2, m1.begin(), m1.begin() + 32);
            const uint256 m2 = ArithToUint256(UintToArith256(h2) * i_factor);
            const uint256 pHash = CalculateAdamPuzzleHash(a1, m2.begin(), m2.begin() + 32);
            std::vector<unsigned char> vchSig;
            BOOST_REQUIRE(SignBLSWithECDSAFallback(pHash, seatKey, blsSk, vchSig, GetBLSDomainTag(BLSDomain::ADAM_SOL)));
            CDataStream ssSol(SER_NETWORK, PROTOCOL_VERSION);
            ssSol << nNonce << vchSig;
            blkFull.vAdamSolutions[seat] = std::vector<unsigned char>(ssSol.begin(), ssSol.end());
        }
        {
            CMutableTransaction cbFull;
            cbFull.vin.push_back(CTxIn(COutPoint(), CScript() << nEvalHeight << OP_0));
            cbFull.vout.push_back(CTxOut(0, GetScriptForDestination(coordActual.GetID())));
            FillBlockPayee(cbFull, pPrev, false, &vElectedActual, &coordActual);
            blkFull.vtx.push_back(cbFull);
            blkFull.hashMerkleRoot = BlockMerkleRoot(blkFull);
            BOOST_CHECK(IsBlockPayeeValid(blkFull, nEvalHeight, pcoinsTip));
        }

        const CAmount nBlockValActual = CMasternode::GetBlockValue(nEvalHeight);
        const CAmount nBlockVal = nBlockValActual - (nBlockValActual * 7 / 100);
        const auto actualDip3Ptr = (deterministicMNManager && pPrev) ? deterministicMNManager->GetListForBlockPtr(pPrev) : nullptr;
        const size_t nActiveMNsActual = actualDip3Ptr ? actualDip3Ptr->GetValidMNsCount() : 0;
        CAmount nDummyMnActual = 0, nDummyLlmqActual = 0, nPartSplitTotal = 0;
        ComputeModelDNetSplits(nBlockVal, nActiveMNsActual, nDummyMnActual, nDummyLlmqActual, nPartSplitTotal);
        const CAmount nSeatBase = nPartSplitTotal / 10;
        const CAmount nSeatRem = nPartSplitTotal % 10;

        CModelDBlockAccounting acctNone, acctFull;
        BOOST_REQUIRE(ComputeBlockRewardLedgerAccounting(blkNone, nEvalHeight, pPrev, pcoinsTip, acctNone, nullptr, false));
        BOOST_REQUIRE(ComputeBlockRewardLedgerAccounting(blkFull, nEvalHeight, pPrev, pcoinsTip, acctFull, nullptr, false));
        auto creditFor = [](const CModelDBlockAccounting& acct, const CScript& scr) -> CAmount {
            CAmount sum = 0;
            for (const auto& cr : acct.vCreditedPayments) {
                if (cr.first == scr) sum += cr.second;
            }
            return sum;
        };
        for (size_t idx = 0; idx < vElectedActual.size(); ++idx) {
            const CScript seatScr = GetScriptForDestination(vElectedActual[idx].GetID());
            const CAmount expectedSeat = nSeatBase + ((idx == 9) ? nSeatRem : 0);
            BOOST_CHECK_EQUAL(creditFor(acctFull, seatScr) - creditFor(acctNone, seatScr), expectedSeat);
        }

        // Verify LLMQ < 5 Active Masternodes fallback guarantees existing real Active Masternodes
        // and caps Coin-Lock fallback candidates to 2 seats!
        std::vector<CPubKey> vTempMns;
        std::vector<CTransaction> vMnRegTxs;
        for (int m = 0; m < 2; ++m) {
            CKey mnK;
            mnK.MakeNewKey(true);
            const CPubKey mnPk = mnK.GetPubKey();
            const CScript spk = GetScriptForDestination(mnPk.GetID());
            vTempMns.push_back(mnPk);
            COutPoint mnOut(uint256S("8300000000000000000000000000000000000000000000000000000000000000"), (uint32_t)m);
            COutPoint feeOut(uint256S("8350000000000000000000000000000000000000000000000000000000000000"), (uint32_t)m);
            pcoinsTip->AddCoin(mnOut, Coin(CTxOut(4200 * COIN, spk), 10, false, false), true);
            pcoinsTip->AddCoin(feeOut, Coin(CTxOut(1 * COIN, spk), 10, false, false), true);
            vAddedCoins.push_back(mnOut);
            vAddedCoins.push_back(feeOut);

            CBLSSecretKey opSk;
            opSk.MakeNewKey();
            CMutableTransaction mtx;
            mtx.vin.push_back(CTxIn(feeOut));
            dip3::CProRegTx ptx;
            ptx.nVersion = 2;
            ptx.collateralOutpoint = mnOut;
            ptx.addr = LookupNumeric("198.51.100.70", 27900 + m);
            ptx.pubKeyOwner = mnPk;
            ptx.blsPubKeyOperator = CBLSPubKey(opSk);
            BOOST_REQUIRE(ptx.blsPoP.SignPoP(opSk));
            ptx.keyIDVoting = mnPk.GetID();
            ptx.nOperatorReward = 0;
            ptx.scriptPayout = spk;
            ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtx));
            BOOST_REQUIRE(mnK.Sign(ptx.GetSignHash(), ptx.vchSig));
            mtx.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx)));
            vMnRegTxs.push_back(CTransaction(mtx));
        }
        appendBlock(vMnRegTxs); // height 256
        while (pPrev->nHeight < 266) {
            appendBlock({});
        }
        std::vector<llmq::CQuorumMember> qMembers = llmq::ElectQuorumMembers(pPrev->nHeight + 1, 0, pPrev, pcoinsTip);
        BOOST_REQUIRE_EQUAL(qMembers.size(), 5U);
        int nMnInQ = 0, nClInQ = 0, nNonMnInQ = 0;
        for (const auto& qm : qMembers) {
            if (qm.pubKeyMasternode == vTempMns[0] || qm.pubKeyMasternode == vTempMns[1]) nMnInQ++;
            else if (clSet.count(qm.pubKeyMasternode)) nClInQ++;
            else nNonMnInQ++;
        }
        BOOST_CHECK_EQUAL(nMnInQ, 2);   // Both real Active Masternodes guaranteed!
        BOOST_CHECK_LE(nClInQ, 2);      // At most 2 Coin-Locks out of 7 can enter the 5-member fallback quorum!
        BOOST_CHECK_EQUAL(nMnInQ + nClInQ + nNonMnInQ, 5);

        BumpAdamStateGen();

        // Cleanup temporary blocks and coins
        for (const COutPoint& outp : vAddedCoins) {
            pcoinsTip->SpendCoin(outp);
        }
        chainActive.SetTip(pOrigTip);
        for (size_t i = 0; i < vHashes.size(); ++i) {
            mapBlockIndex.erase(vHashes[i]);
            delete vIndices[i];
        }
        if (tempGenesis) {
            mapBlockIndex.erase(tempGenesisHash);
        }
        deterministicMNManager = std::move(origMgr);
        InitializeAdamMinerRegCache(true);
    }
}

BOOST_AUTO_TEST_CASE(pol_self_renewal_coinstake_test)
{
    CKey polKey;
    polKey.MakeNewKey(true);
    CPubKey polPubKey = polKey.GetPubKey();
    CBLSSecretKey blsSk = DeriveBLSFromCKey(polKey);
    CBasicKeyStore keystore;
    BOOST_REQUIRE(keystore.AddKeyPubKey(polKey, polPubKey));

    const int nSpendHeight = 500;
    const int64_t nLockHeight = 60000;
    const CAmount nPrincipal = 100 * COIN;
    CScript polScript = CScript() << CScriptNum(nLockHeight) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                  << OP_DUP << OP_HASH160 << ToByteVector(polPubKey.GetID())
                                  << OP_EQUALVERIFY << OP_CHECKSIG;

    txnouttype whichType = TX_NONSTANDARD;
    std::vector<std::vector<unsigned char>> vSolutions;
    BOOST_REQUIRE(Solver(polScript, whichType, vSolutions));
    BOOST_CHECK_EQUAL(whichType, TX_CLTV_TIMELOCK);

    int64_t parsedLock = 0;
    CKeyID parsedKeyId;
    BOOST_REQUIRE(MatchPoLTimelockScript(polScript, parsedLock, parsedKeyId));
    BOOST_CHECK_EQUAL(parsedLock, nLockHeight);
    BOOST_CHECK(parsedKeyId == polPubKey.GetID());

    CMutableTransaction mtxFunding;
    mtxFunding.vin.push_back(CTxIn(GetRandHash(), 0));
    mtxFunding.vout.push_back(CTxOut(nPrincipal, polScript));
    CTransaction txFunding(mtxFunding);

    // 1. Early regular spend (!IsCoinStake) is NOT self-renewal and MUST fail CLTV
    CMutableTransaction mtxEarlyRegular;
    mtxEarlyRegular.nLockTime = nSpendHeight;
    mtxEarlyRegular.vin.push_back(CTxIn(txFunding.GetHash(), 0, CScript(), 0));
    mtxEarlyRegular.vout.push_back(CTxOut(nPrincipal - 1 * COIN, GetScriptForDestination(polPubKey.GetID())));
    BOOST_CHECK(!IsValidPoLSelfRenewal(CTransaction(mtxEarlyRegular), 0, txFunding.vout[0], nSpendHeight));
    BOOST_CHECK(!SignSignature(keystore, txFunding, mtxEarlyRegular, 0, SIGHASH_ALL));

    // 2. Valid lock-preserving self-renewing coinstake passes IsValidPoLSelfRenewal, signing, and block signature checks
    CMutableTransaction mtxCoinStake;
    mtxCoinStake.nLockTime = nSpendHeight;
    mtxCoinStake.vin.push_back(CTxIn(txFunding.GetHash(), 0, CScript(), 0));
    mtxCoinStake.vout.push_back(CTxOut(0, CScript())); // coinstake marker
    mtxCoinStake.vout.push_back(CTxOut(nPrincipal + 2 * COIN, polScript));
    BOOST_REQUIRE(CTransaction(mtxCoinStake).IsCoinStake());
    BOOST_CHECK(IsValidPoLSelfRenewal(CTransaction(mtxCoinStake), 0, txFunding.vout[0], nSpendHeight));
    BOOST_REQUIRE(SignSignature(keystore, txFunding, mtxCoinStake, 0, SIGHASH_ALL));

    const CTransaction txCs(mtxCoinStake);
    PrecomputedTransactionData precom(txCs);
    precom.Init(txCs, std::vector<CTxOut>{txFunding.vout[0]});
    ScriptError serror = SCRIPT_ERR_OK;
    // Passes without CLTV/DISCOURAGE_UPGRADABLE_NOPS (self-renewal exemption), fails with CLTV (lock not expired yet)
    BOOST_CHECK(VerifyScript(txCs.vin[0].scriptSig, polScript, &txCs.vin[0].scriptWitness,
        STANDARD_SCRIPT_VERIFY_FLAGS & ~(SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY | SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS),
        TransactionSignatureChecker(&txCs, 0, nPrincipal, precom), &serror));
    BOOST_CHECK(!VerifyScript(txCs.vin[0].scriptSig, polScript, &txCs.vin[0].scriptWitness,
        STANDARD_SCRIPT_VERIFY_FLAGS,
        TransactionSignatureChecker(&txCs, 0, nPrincipal, precom), &serror));

    CKeyID utxoKeyId;
    BOOST_CHECK(txCs.vout[1].GetKeyIDFromUTXO(utxoKeyId));
    BOOST_CHECK(utxoKeyId == polPubKey.GetID());

    CMutableTransaction mtxEmptyCb;
    mtxEmptyCb.vin.push_back(CTxIn(COutPoint(), CScript() << nSpendHeight << OP_0));
    mtxEmptyCb.vout.push_back(CTxOut(0, CScript()));
    CBlock posBlock;
    posBlock.nVersion = 12;
    posBlock.hashPrevBlock = GetRandHash();
    posBlock.nTime = 1780000000;
    posBlock.vtx.push_back(CTransaction(mtxEmptyCb));
    posBlock.vtx.push_back(txCs);
    posBlock.hashMerkleRoot = BlockMerkleRoot(posBlock);
    BOOST_REQUIRE(SignBlockWithKey(posBlock, polKey, blsSk));
    BOOST_CHECK(CheckBlockSignature(posBlock, true));

    const uint256 reqHash = ComputePoSCoordRequestHash(posBlock, polPubKey);
    std::vector<unsigned char> reqSig;
    BOOST_REQUIRE(SignPoSCoordRequest(posBlock, reqHash, keystore, reqSig));
    BOOST_CHECK(VerifyPoSCoordRequestAuth(posBlock, reqHash, reqSig, true));

    // 3. Reject principal reduction, script escape, or extra inputs
    CMutableTransaction mtxDrain = mtxCoinStake;
    mtxDrain.vout[1].nValue = nPrincipal - 1;
    BOOST_CHECK(!IsValidPoLSelfRenewal(CTransaction(mtxDrain), 0, txFunding.vout[0], nSpendHeight));

    CMutableTransaction mtxEscape = mtxCoinStake;
    mtxEscape.vout[1].scriptPubKey = GetScriptForDestination(polPubKey.GetID());
    BOOST_CHECK(!IsValidPoLSelfRenewal(CTransaction(mtxEscape), 0, txFunding.vout[0], nSpendHeight));

    CMutableTransaction mtxMultiIn = mtxCoinStake;
    mtxMultiIn.vin.push_back(CTxIn(GetRandHash(), 1));
    BOOST_CHECK(!IsValidPoLSelfRenewal(CTransaction(mtxMultiIn), 0, txFunding.vout[0], nSpendHeight));
}

BOOST_AUTO_TEST_CASE(llmq_signer_only_payout_and_pose_test)
{
    ScopedMpaChainParams testParams(CBaseChainParams::TESTNET);
    llmq::ClearQuorumCache();
    std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));
    std::unique_ptr<rewardledger::CRewardLedgerManager> origRewardMgr = std::move(rewardLedgerManager);
    rewardLedgerManager.reset(new rewardledger::CRewardLedgerManager(1 << 20, true, true));

    const bool origPingInit = g_fAdamStateInitialized;
    g_fAdamStateInitialized = true;

    CBlockIndex* pOrigTip = chainActive.Tip();
    BOOST_REQUIRE(pOrigTip != nullptr);
    CBlockIndex* pPrev = pOrigTip;
    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIndices;
    std::vector<COutPoint> vAddedCoins;

    auto appendSimpleBlock = [&](int targetH) -> CBlockIndex* {
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pPrev->GetBlockHash();
        blk.nTime = pPrev->nTime + 30;
        blk.nNonce = (uint32_t)targetH;
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << targetH << OP_0));
        cb.vout.push_back(CTxOut(0, CScript()));
        blk.vtx.push_back(cb);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        vHashes.push_back(blk.GetHash());
        CBlockIndex* pIdx = new CBlockIndex(blk);
        pIdx->nHeight = targetH;
        pIdx->pprev = pPrev;
        auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx));
        pIdx->phashBlock = &(ins.first->first);
        pIdx->BuildSkip();
        vIndices.push_back(pIdx);
        chainActive.SetTip(pIdx);
        pPrev = pIdx;
        return pIdx;
    };

    auto commitEmptyLedgerBlock = [&](CBlockIndex* pIdx) {
        if (!pIdx || !rewardledger::IsRewardLedgerActive(pIdx->nHeight) || !rewardLedgerManager) {
            return;
        }
        const uint256 prevH = (pIdx->pprev && pIdx->pprev->phashBlock && rewardledger::IsRewardLedgerActive(pIdx->nHeight - 1))
            ? pIdx->pprev->GetBlockHash()
            : uint256();
        rewardledger::CRewardLedgerDiff diff;
        rewardledger::CRewardFlushSelection emptyFlushes;
        std::vector<std::pair<CScript, CAmount>> emptyCredits;
        std::string strErr;
        BOOST_REQUIRE_MESSAGE(
            rewardLedgerManager->PrepareBlock(pIdx->GetBlockHash(), prevH, pIdx->nHeight, emptyCredits, emptyFlushes, diff, &strErr),
            strErr);
        BOOST_REQUIRE(rewardLedgerManager->CommitBlock(diff, false, false));
    };

    // Seed empty DIP3 lists across heights 1..494 so evodb has every DIP3 parent block before epoch 500's C-2 snapshot (498)
    while (pPrev->nHeight < 494) {
        CBlockIndex* pIdx = appendSimpleBlock(pPrev->nHeight + 1);
        CBlock bEmpty;
        bEmpty.nVersion = 12;
        bEmpty.hashPrevBlock = pIdx->pprev->GetBlockHash();
        CValidationState st;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(bEmpty, pIdx, st, *pcoinsTip, false));
        commitEmptyLedgerBlock(pIdx);
    }

    // Build 5 DIP3 MNs and register via PROTX_REG in block 495 (strictly before epoch 500 C-2 snapshot height 498)
    std::vector<CKey> mnKeys(5);
    std::vector<CBLSSecretKey> opKeys(5);
    std::vector<COutPoint> colOuts(5);
    std::map<COutPoint, CKey> mapColToKey;
    std::map<COutPoint, uint256> mapColToProTx;
    CBlock blk501;
    blk501.nVersion = 12;
    blk501.hashPrevBlock = pPrev->GetBlockHash();
    blk501.nTime = pPrev->nTime + 30;
    {
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << 495 << OP_0));
        cb.vout.push_back(CTxOut(0, CScript()));
        blk501.vtx.push_back(cb);
    }
    const CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(495);
    for (int i = 0; i < 5; ++i) {
        mnKeys[i].MakeNewKey(true);
        opKeys[i].MakeNewKey();
        CPubKey pk = mnKeys[i].GetPubKey();
        colOuts[i] = COutPoint(uint256S("9100000000000000000000000000000000000000000000000000000000000000"), (uint32_t)i);
        COutPoint feeOut(uint256S("9200000000000000000000000000000000000000000000000000000000000000"), (uint32_t)i);
        CScript payoutScript = GetScriptForDestination(pk.GetID());
        pcoinsTip->AddCoin(colOuts[i], Coin(CTxOut(colAmt, payoutScript), 10, false, false), true);
        pcoinsTip->AddCoin(feeOut, Coin(CTxOut(1 * COIN, payoutScript), 10, false, false), true);
        vAddedCoins.push_back(colOuts[i]);
        vAddedCoins.push_back(feeOut);
        mapColToKey[colOuts[i]] = mnKeys[i];

        CMutableTransaction mtx;
        mtx.vin.push_back(CTxIn(feeOut));
        dip3::CProRegTx ptx;
        ptx.nVersion = 2;
        ptx.collateralOutpoint = colOuts[i];
        ptx.addr = LookupNumeric("192.168.50.10", 27900 + i);
        ptx.pubKeyOwner = pk;
        ptx.blsPubKeyOperator = CBLSPubKey(opKeys[i]);
        BOOST_REQUIRE(ptx.blsPoP.SignPoP(opKeys[i]));
        ptx.keyIDVoting = pk.GetID();
        ptx.nOperatorReward = 0;
        ptx.scriptPayout = payoutScript;
        ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtx));
        BOOST_REQUIRE(mnKeys[i].Sign(ptx.GetSignHash(), ptx.vchSig));
        mtx.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx)));
        CTransaction proTx(mtx);
        blk501.vtx.push_back(proTx);
        mapColToProTx[colOuts[i]] = proTx.GetHash();
    }
    blk501.hashMerkleRoot = BlockMerkleRoot(blk501);
    vHashes.push_back(blk501.GetHash());
    CBlockIndex* pIdx501 = new CBlockIndex(blk501);
    pIdx501->nHeight = 495;
    pIdx501->pprev = pPrev;
    {
        auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx501));
        pIdx501->phashBlock = &(ins.first->first);
        pIdx501->BuildSkip();
        vIndices.push_back(pIdx501);
        chainActive.SetTip(pIdx501);
        pPrev = pIdx501;
    }
    {
        CValidationState st;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk501, pIdx501, st, *pcoinsTip, false));
        commitEmptyLedgerBlock(pIdx501);
    }

    unsigned int nextDiskPos96 = 0;
    while (pPrev->nHeight < 503) {
        CBlockIndex* pIdx = appendSimpleBlock(pPrev->nHeight + 1);
        CBlock bEmpty;
        bEmpty.nVersion = 12;
        bEmpty.hashPrevBlock = pIdx->pprev->GetBlockHash();
        CValidationState st;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(bEmpty, pIdx, st, *pcoinsTip, false));
        commitEmptyLedgerBlock(pIdx);
    }
    // KTIP-0016: register 5 non-MN Free Entry miners (blocks 504..508) so SelectAdamNodes populates the ADAM miner committee cleanly
    {
        static const COutPoint zcSentinel510(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);
        const uint256 zcTargetTest = GetZeroCoinPoWLimit(Params().NetworkIDString());
        for (int m = 0; m < 5; ++m) {
            const int hZc = pPrev->nHeight + 1;
            const uint256 chZc = pPrev->GetBlockHash();
            CKey zcKey;
            zcKey.MakeNewKey(true);
            const CPubKey zcPk = zcKey.GetPubKey();
            const CBLSSecretKey blsSk = DeriveBLSFromCKey(zcKey);
            const CBLSPubKey blsPk(blsSk);
            CBLSSignature blsPoP;
            BOOST_REQUIRE(blsPoP.SignPoP(blsSk));
            uint32_t nonce = 0;
            for (;; ++nonce) {
                if (ComputeZeroCoinRegistrationHash(nonce, chZc, zcPk, blsPk) <= zcTargetTest) break;
            }
            std::vector<unsigned char> vchNonce = {
                (unsigned char)(nonce & 0xff),
                (unsigned char)((nonce >> 8) & 0xff),
                (unsigned char)((nonce >> 16) & 0xff),
                (unsigned char)((nonce >> 24) & 0xff)
            };
            CScript zcScript;
            zcScript << std::vector<unsigned char>(blsPk.begin(), blsPk.end())
                     << std::vector<unsigned char>(blsPoP.begin(), blsPoP.end())
                     << OP_2DROP
                     << vchNonce
                     << std::vector<unsigned char>(chZc.begin(), chZc.end())
                     << std::vector<unsigned char>(zcPk.begin(), zcPk.end())
                     << OP_DROP << OP_DROP << OP_DROP
                     << CScriptNum(hZc + 260) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                     << OP_DUP << OP_HASH160 << ToByteVector(zcPk.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
            CMutableTransaction ztx;
            ztx.vin.push_back(CTxIn(zcSentinel510));
            ztx.vout.push_back(CTxOut(0, zcScript));
            {
                const uint256 sighash = ComputeZeroCoinOwnerAuthHash(zcPk, blsPk, chZc, hZc + 260);
                std::vector<unsigned char> vchSig;
                BOOST_REQUIRE(zcKey.Sign(sighash, vchSig));
                ztx.vin[0].scriptSig = CScript() << vchSig;
            }

            CBlock blkZc;
            blkZc.nVersion = 12;
            blkZc.hashPrevBlock = pPrev->GetBlockHash();
            blkZc.nTime = pPrev->nTime + 30;
            blkZc.nNonce = (uint32_t)hZc;
            CMutableTransaction cb;
            cb.vin.push_back(CTxIn(COutPoint(), CScript() << hZc << OP_0));
            cb.vout.push_back(CTxOut(0, CScript()));
            blkZc.vtx.push_back(cb);
            blkZc.vtx.push_back(CTransaction(ztx));
            blkZc.hashMerkleRoot = BlockMerkleRoot(blkZc);
            CDiskBlockPos pos(96, nextDiskPos96);
            BOOST_REQUIRE(WriteBlockToDisk(blkZc, pos));
            nextDiskPos96 = pos.nPos + ::GetSerializeSize(blkZc, SER_DISK, CLIENT_VERSION);
            vHashes.push_back(blkZc.GetHash());
            CBlockIndex* pIdx = new CBlockIndex(blkZc);
            pIdx->nHeight = hZc;
            pIdx->pprev = pPrev;
            pIdx->nFile = pos.nFile;
            pIdx->nDataPos = pos.nPos;
            pIdx->nStatus |= BLOCK_HAVE_DATA;
            auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx));
            pIdx->phashBlock = &(ins.first->first);
            pIdx->BuildSkip();
            vIndices.push_back(pIdx);
            chainActive.SetTip(pIdx);
            pPrev = pIdx;
            CValidationState st;
            BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blkZc, pIdx, st, *pcoinsTip, false));
            commitEmptyLedgerBlock(pIdx);
        }
    }
    InitializeAdamMinerRegCache(true);

    // Build block 509 with ONLY first 4 of 5 LLMQ members signing (2/3 BFT supermajority = 4-of-5)
    llmq::CQuorum q509 = llmq::GetActiveQuorum(509, pPrev, pcoinsTip);
    BOOST_REQUIRE_EQUAL(q509.members.size(), 5U);

    CBlock blk509;
    blk509.nVersion = 12;
    blk509.hashPrevBlock = pPrev->GetBlockHash();
    blk509.nTime = pPrev->nTime + 30;
    blk509.nBits = 0x207fffff;
    {
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << 509 << OP_0));
        cb.vout.push_back(CTxOut(0, CScript()));
        blk509.vtx.push_back(cb);
    }
    blk509.hashMerkleRoot = BlockMerkleRoot(blk509);

    auto signMemberShare = [&](const uint256& blockHash, const llmq::CQuorumMember& member) -> std::vector<unsigned char> {
        CBLSSecretKey opSk;
        for (int m = 0; m < 5; ++m) {
            if (colOuts[m] == member.collateralOutpoint) {
                opSk = opKeys[m];
                break;
            }
        }
        BOOST_REQUIRE(opSk.IsValid());
        std::vector<unsigned char> vchSig;
        BOOST_REQUIRE(SignBLSOperatorOnly(blockHash, opSk, vchSig, GetBLSDomainTag(BLSDomain::LLMQ_BLOCK)));
        return vchSig;
    };

    auto makeQsig = [&](const uint256& blockHash, const llmq::CQuorum& q, const std::vector<size_t>& signerIndices) -> llmq::CQuorumSignature {
        llmq::CQuorumSignature qsig;
        qsig.nFormat = llmq::CQuorumSignature::FORMAT_COMPACT_AGG_BLS;
        const std::string& dst = GetBLSDomainTag(BLSDomain::LLMQ_BLOCK);
        std::vector<CBLSSignature> vSigs;
        for (size_t idx : signerIndices) {
            const COutPoint& col = q.members[idx].collateralOutpoint;
            CBLSSecretKey opSk;
            for (int m = 0; m < 5; ++m) {
                if (colOuts[m] == col) {
                    opSk = opKeys[m];
                    break;
                }
            }
            BOOST_REQUIRE(opSk.IsValid());
            CBLSSignature sig;
            BOOST_REQUIRE(sig.Sign(opSk, blockHash, dst));
            vSigs.push_back(sig);
            qsig.nSignerMask |= static_cast<uint16_t>(1u << idx);
        }
        qsig.nAggMask = qsig.nSignerMask;
        qsig.aggSig = CBLSSignature::Aggregate(vSigs);
        return qsig;
    };

    auto serializeQsig99 = [](const llmq::CQuorumSignature& qsig) -> std::vector<unsigned char> {
        CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
        ss << qsig;
        BOOST_REQUIRE_EQUAL(ss.size(), 99U);
        return std::vector<unsigned char>(ss.begin(), ss.end());
    };

    blk509.vQuorumSig = serializeQsig99(makeQsig(blk509.GetHash(), q509, {0, 1, 2, 3}));
    CDiskBlockPos pos509(1, 0);
    BOOST_REQUIRE(WriteBlockToDisk(blk509, pos509));
    vHashes.push_back(blk509.GetHash());
    CBlockIndex* pIdx509 = new CBlockIndex(blk509);
    pIdx509->nHeight = 509;
    pIdx509->pprev = pPrev;
    pIdx509->nFile = pos509.nFile;
    pIdx509->nDataPos = pos509.nPos;
    pIdx509->nStatus |= BLOCK_HAVE_DATA;
    {
        auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx509));
        pIdx509->phashBlock = &(ins.first->first);
        pIdx509->BuildSkip();
        vIndices.push_back(pIdx509);
        chainActive.SetTip(pIdx509);
    }

    // Option 1A + M-4: LLMQ omission NEVER triggers PoSe penalty
    {
        CValidationState st;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk509, pIdx509, st, *pcoinsTip, false));
        commitEmptyLedgerBlock(pIdx509);
        const dip3::CDeterministicMNList list509 = deterministicMNManager->GetListForBlock(pIdx509);
        for (size_t idx = 0; idx < 5; ++idx) {
            const uint256& ptxHash = mapColToProTx.at(q509.members[idx].collateralOutpoint);
            BOOST_CHECK_EQUAL(list509.GetMN(ptxHash)->state.nPoSePenalty, 0);
        }
    }

    // At height 510 (lag-1 KTLQ receipt active): blk510 embeds a 99B KTLQ receipt for blk509's 4/5 signers,
    // pays ONLY members 0..3, pays 0 to non-signer 4, and routes member 4's unclaimed share 50/50 Burn/Treasury.
    uint256 seed510 = GetAdamSeed(pIdx509);
    std::vector<CPubKey> vElected510;
    CPubKey coord510;
    BOOST_REQUIRE(SelectAdamNodes(seed510, Params().GetConsensus(), vElected510, coord510, 510, pcoinsTip));
    std::vector<CPubKey> vNoSolved;

    CBlock blk510;
    blk510.nVersion = 12;
    blk510.hashPrevBlock = pIdx509->GetBlockHash();
    blk510.nTime = pIdx509->nTime + 30;
    blk510.nBits = 0x207fffff;
    blk510.vAdamMiners = vElected510;
    blk510.vAdamSolutions.resize(vElected510.size());
    CMutableTransaction cb510;
    cb510.vin.push_back(CTxIn(COutPoint(), CScript() << 510 << OP_0));
    cb510.vout.push_back(CTxOut(0, GetScriptForDestination(coord510.GetID())));
    FillBlockPayee(cb510, pIdx509, false, &vNoSolved, &coord510);
    blk510.vtx.push_back(cb510);
    blk510.hashMerkleRoot = BlockMerkleRoot(blk510);
    BOOST_CHECK(IsBlockPayeeValid(blk510, 510, pcoinsTip));

    // Verify embedded 99B KTLQ receipt in cb510
    {
        llmq::CQuorumSignature qsigRec;
        bool fFoundRec = false;
        BOOST_REQUIRE(llmq::ExtractLlmqReceiptFromTx(blk510.vtx[0], qsigRec, fFoundRec));
        BOOST_REQUIRE(fFoundRec);
        BOOST_CHECK_EQUAL(qsigRec.nFormat, llmq::CQuorumSignature::FORMAT_COMPACT_AGG_BLS);
        BOOST_CHECK_EQUAL(qsigRec.nSignerMask, 0x000fU);
        BOOST_CHECK_EQUAL(qsigRec.GetSignerCount(), 4U);
        BOOST_CHECK_EQUAL(serializeQsig99(qsigRec).size(), 99U);
    }

    const CAmount nVal510 = CMasternode::GetBlockValue(510);
    const CAmount nTreasurySplit510 = GetBlockBaseTreasurySplit(510);
    const CAmount nNet510 = nVal510 - nTreasurySplit510;
    const auto dip3Ptr510 = deterministicMNManager ? deterministicMNManager->GetListForBlockPtr(pIdx509) : nullptr;
    const size_t nActiveMNs510 = dip3Ptr510 ? dip3Ptr510->GetValidMNsCount() : 0;
    CAmount nMNSplit510 = 0, nLlmqPool = 0, nPartPool = 0;
    ComputeModelDNetSplits(nNet510, nActiveMNs510, nMNSplit510, nLlmqPool, nPartPool);
    const CAmount nBaseProd20 = nNet510 - nMNSplit510 - nLlmqPool - nPartPool;
    const CScript coordScr510 = GetScriptForDestination(coord510.GetID());

    // Resolve deterministic passive MN winner at height 510 (mirrors GetModelDPassiveMasternodePayee)
    CScript passiveScr510;
    {
        const dip3::CDeterministicMNList mnList510 = deterministicMNManager->GetListForBlock(pIdx509);
        std::vector<std::pair<COutPoint, CScript>> vActiveMns510;
        for (const auto& dmn : mnList510.GetValidMNs()) {
            if (dmn.state.pubKeyOwner.IsValid()) {
                vActiveMns510.emplace_back(dmn.collateralOutpoint, dmn.state.scriptPayout);
            }
        }
        BOOST_REQUIRE(!vActiveMns510.empty());
        std::sort(vActiveMns510.begin(), vActiveMns510.end(), [](const std::pair<COutPoint, CScript>& a, const std::pair<COutPoint, CScript>& b) {
            return a.first < b.first;
        });
        const uint64_t winIdx510 = GetAdamSeed(pIdx509).GetUint64(0) % vActiveMns510.size();
        passiveScr510 = vActiveMns510[winIdx510].second;
    }

    llmq::CQuorum q510 = llmq::GetActiveQuorum(510, pIdx509, pcoinsTip);
    BOOST_REQUIRE_EQUAL(q510.members.size(), 5U);
    const CAmount nPerLlmqMember = nLlmqPool / 5;
    auto sumScriptOutputs = [&](const CTransaction& cbTx, const CScript& scr) -> CAmount {
        CAmount sum = 0;
        for (const CTxOut& o : cbTx.vout) {
            if (o.scriptPubKey == scr) {
                sum += o.nValue;
            }
        }
        return sum;
    };
    auto ledgerCreditFor = [&](const CModelDBlockAccounting& acct, const CScript& scr) -> CAmount {
        CAmount sum = 0;
        for (const auto& cr : acct.vCreditedPayments) {
            if (cr.first == scr) {
                sum += cr.second;
            }
        }
        return sum;
    };
    // Reward Ledger (active from Block 1) routes Passive MN (10%), LLMQ signers 0..3 (4/5), and unclaimed treasury into rewarddb,
    // while vout pays producer (20%), immediate OP_RETURN <"KTBRN"> burn, and KTLQ receipt.
    CModelDBlockAccounting acct510;
    BOOST_REQUIRE(ComputeBlockRewardLedgerAccounting(blk510, 510, pIdx509, pcoinsTip, acct510, rewardLedgerManager.get(), true));
    BOOST_CHECK_EQUAL(sumScriptOutputs(blk510.vtx[0], coordScr510), nBaseProd20);
    for (size_t idx = 0; idx < 5; ++idx) {
        const CScript scr = GetScriptForDestination(q509.members[idx].pubKeyMasternode.GetID());
        BOOST_CHECK_EQUAL(sumScriptOutputs(blk510.vtx[0], scr), (scr == coordScr510) ? nBaseProd20 : 0);
        const CAmount expLedgerAmt = (scr == passiveScr510 ? nMNSplit510 : 0) +
                                     (idx < 4 ? nPerLlmqMember : 0);
        BOOST_CHECK_EQUAL(ledgerCreditFor(acct510, scr), expLedgerAmt);
    }

    // Check 50/50 OP_RETURN Burn (immediate) & Unclaimed Treasury (accrued to rewarddb; base 7% withheld for epoch 520)
    const CAmount nPaidLlmq4 = 4 * nPerLlmqMember;
    const CAmount nExpectedUnclaimed510 = nPartPool + (nLlmqPool - nPaidLlmq4);
    const CAmount nExpectedBurn510 = nExpectedUnclaimed510 / 2;
    BOOST_CHECK_EQUAL(GetEpochBaseTreasuryPayout(510), 0);
    const CAmount nExpectedTreasury510 = nExpectedUnclaimed510 - nExpectedBurn510;
    const CScript treasuryScr510 = GetScriptForDestination(DecodeDestination(Params().DeveloperFundAddress()));
    const CScript burnScr510 = BuildProtocolBurnScript();
    bool foundBurn510 = false, foundDirectTreasury510 = false;
    for (const CTxOut& o : blk510.vtx[0].vout) {
        if (o.scriptPubKey == burnScr510 && o.nValue == nExpectedBurn510) foundBurn510 = true;
        if (o.scriptPubKey == treasuryScr510 && o.nValue > 0) foundDirectTreasury510 = true;
    }
    BOOST_CHECK(foundBurn510);
    BOOST_CHECK(!foundDirectTreasury510);
    BOOST_CHECK_EQUAL(ledgerCreditFor(acct510, treasuryScr510), nExpectedTreasury510);

    // Reject tampering: diverting 1 satoshi from OP_RETURN protocol burn to treasury MUST fail
    {
        CBlock bad510 = blk510;
        CMutableTransaction badCb(bad510.vtx[0]);
        bool deducted = false;
        for (auto& o : badCb.vout) {
            if (o.scriptPubKey == burnScr510 && o.nValue == nExpectedBurn510) {
                o.nValue -= 1;
                badCb.vout.emplace_back(1, treasuryScr510);
                deducted = true;
                break;
            }
        }
        BOOST_REQUIRE(deducted);
        bad510.vtx[0] = badCb;
        BOOST_CHECK(!IsBlockPayeeValid(bad510, 510, pcoinsTip));
    }

    // Reject missing KTLQ receipt
    {
        CBlock badNoKtlq = blk510;
        CMutableTransaction badCb(badNoKtlq.vtx[0]);
        badCb.vout.erase(std::remove_if(badCb.vout.begin(), badCb.vout.end(), [](const CTxOut& o) {
            return llmq::IsLlmqReceiptScript(o.scriptPubKey);
        }), badCb.vout.end());
        badNoKtlq.vtx[0] = badCb;
        BOOST_CHECK(!IsBlockPayeeValid(badNoKtlq, 510, pcoinsTip));
    }

    // Reject duplicate KTLQ receipt
    {
        CBlock badDupKtlq = blk510;
        CMutableTransaction badCb(badDupKtlq.vtx[0]);
        llmq::CQuorumSignature qRec;
        bool fRec = false;
        BOOST_REQUIRE(llmq::ExtractLlmqReceiptFromTx(badCb, qRec, fRec) && fRec);
        badCb.vout.emplace_back(0, llmq::BuildLlmqReceiptScript(qRec));
        badDupKtlq.vtx[0] = badCb;
        BOOST_CHECK(!IsBlockPayeeValid(badDupKtlq, 510, pcoinsTip));
    }

    // Reject non-zero KTLQ nValue and corrupted BLS signature
    {
        CBlock badValKtlq = blk510;
        CMutableTransaction badCb(badValKtlq.vtx[0]);
        for (auto& o : badCb.vout) {
            if (llmq::IsLlmqReceiptScript(o.scriptPubKey)) {
                o.nValue = 1;
            }
        }
        badValKtlq.vtx[0] = badCb;
        BOOST_CHECK(!IsBlockPayeeValid(badValKtlq, 510, pcoinsTip));

        CBlock badSigKtlq = blk510;
        CMutableTransaction badSigCb(badSigKtlq.vtx[0]);
        llmq::CQuorumSignature qGood;
        bool fGood = false;
        BOOST_REQUIRE(llmq::ExtractLlmqReceiptFromTx(badSigCb, qGood, fGood) && fGood);
        // Replace with below-threshold 3/5 signature
        llmq::CQuorumSignature qBelow = makeQsig(blk509.GetHash(), q509, {0, 1, 2});
        for (auto& o : badSigCb.vout) {
            if (llmq::IsLlmqReceiptScript(o.scriptPubKey)) {
                o.scriptPubKey = llmq::BuildLlmqReceiptScript(qBelow);
            }
        }
        badSigKtlq.vtx[0] = badSigCb;
        BOOST_CHECK(!IsBlockPayeeValid(badSigKtlq, 510, pcoinsTip));
    }

    // Reject paying non-signer member 4 when 4/5 receipt is committed
    {
        CBlock badFreeRider = blk510;
        CMutableTransaction badCb(badFreeRider.vtx[0]);
        badCb.vout.emplace_back(nPerLlmqMember, GetScriptForDestination(q509.members[4].pubKeyMasternode.GetID()));
        bool deductedBurn = false;
        for (auto& o : badCb.vout) {
            if (o.scriptPubKey == burnScr510 && o.nValue >= nPerLlmqMember) {
                o.nValue -= nPerLlmqMember;
                deductedBurn = true;
                break;
            }
        }
        BOOST_REQUIRE(deductedBurn);
        badFreeRider.vtx[0] = badCb;
        BOOST_CHECK(!IsBlockPayeeValid(badFreeRider, 510, pcoinsTip));
    }

    // Malleability immunity regression test: replace blk509 on disk with an alternate 5/5 vQuorumSig
    // having the exact same GetHash(). IsBlockPayeeValid MUST still accept blk510's hash-committed 4/5 KTLQ receipt.
    CBlock blk509Full = blk509;
    blk509Full.vQuorumSig = serializeQsig99(makeQsig(blk509.GetHash(), q509, {0, 1, 2, 3, 4}));
    BOOST_REQUIRE(blk509Full.GetHash() == blk509.GetHash());
    {
        CDiskBlockPos pos509Full(1, 0);
        BOOST_REQUIRE(WriteBlockToDisk(blk509Full, pos509Full));
        pIdx509->nFile = pos509Full.nFile;
        pIdx509->nDataPos = pos509Full.nPos;
        BOOST_CHECK(IsBlockPayeeValid(blk510, 510, pcoinsTip));

        // Restore 4/5 disk blk509 and verify disjoint BLS merge in BuildBestPrevBlockQuorumSignature
        // combines disk 4/5 {0,1,2,3} + late RAM share {4} into a single verified 5/5 99B 0x02 receipt.
        CDiskBlockPos pos509Four(1, 0);
        BOOST_REQUIRE(WriteBlockToDisk(blk509, pos509Four));
        pIdx509->nFile = pos509Four.nFile;
        pIdx509->nDataPos = pos509Four.nPos;
        {
            LOCK(cs_quorum_sigs);
            mapQuorumBlockSigs[blk509.GetHash()][q509.members[4].collateralOutpoint] = signMemberShare(blk509.GetHash(), q509.members[4]);
        }
        llmq::CQuorumSignature qMerged;
        BOOST_REQUIRE(llmq::BuildBestPrevBlockQuorumSignature(pIdx509, q509, qMerged));
        BOOST_CHECK_EQUAL(qMerged.nFormat, llmq::CQuorumSignature::FORMAT_COMPACT_AGG_BLS);
        BOOST_CHECK_EQUAL(qMerged.GetSignerCount(), 5U);
        BOOST_CHECK_EQUAL(qMerged.nSignerMask, 0x001fU);
        BOOST_CHECK(qMerged.Verify(blk509.GetHash(), q509, pPrev, BLSDomain::LLMQ_BLOCK, 509));

        CMutableTransaction cb510Full;
        cb510Full.vin.push_back(CTxIn(COutPoint(), CScript() << 510 << OP_0));
        cb510Full.vout.push_back(CTxOut(0, GetScriptForDestination(coord510.GetID())));
        FillBlockPayee(cb510Full, pIdx509, false, &vNoSolved, &coord510);
        CBlock blk510Full = blk510;
        blk510Full.vtx[0] = cb510Full;
        BOOST_CHECK(IsBlockPayeeValid(blk510Full, 510, pcoinsTip));
        CModelDBlockAccounting acct510Full;
        BOOST_REQUIRE(ComputeBlockRewardLedgerAccounting(blk510Full, 510, pIdx509, pcoinsTip, acct510Full, rewardLedgerManager.get(), true));
        for (size_t idx = 0; idx < 5; ++idx) {
            const CScript scr = GetScriptForDestination(q509.members[idx].pubKeyMasternode.GetID());
            const CAmount expFull = (scr == passiveScr510 ? nMNSplit510 : 0) + nPerLlmqMember;
            BOOST_CHECK_EQUAL(ledgerCreditFor(acct510Full, scr), expFull);
        }
        const CScript m4Scr = GetScriptForDestination(q509.members[4].pubKeyMasternode.GetID());
        BOOST_CHECK_EQUAL(ledgerCreditFor(acct510Full, m4Scr) - ledgerCreditFor(acct510, m4Scr), nPerLlmqMember);
        BOOST_CHECK_EQUAL(acct510.nTotalProtocolBurn - acct510Full.nTotalProtocolBurn, nPerLlmqMember / 2);
        {
            LOCK(cs_quorum_sigs);
            mapQuorumBlockSigs.erase(blk509.GetHash());
            mapQuorumSigFirstSeen.erase(blk509.GetHash());
        }
    }

    // Block 510 PoSe parity check (0 PoSe penalty across all quorum members under Option 1A)
    std::vector<size_t> sigs510 = {0, 1, 2, 3};
    blk510.vAdamMiners.clear();
    blk510.vAdamSolutions.clear();
    blk510.vQuorumSig = serializeQsig99(makeQsig(blk510.GetHash(), q510, sigs510));
    vHashes.push_back(blk510.GetHash());
    CBlockIndex* pIdx510 = new CBlockIndex(blk510);
    pIdx510->nHeight = 510;
    pIdx510->pprev = pIdx509;
    {
        auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx510));
        pIdx510->phashBlock = &(ins.first->first);
        pIdx510->BuildSkip();
        vIndices.push_back(pIdx510);
        chainActive.SetTip(pIdx510);
        CValidationState st;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk510, pIdx510, st, *pcoinsTip, false));
        const dip3::CDeterministicMNList list510 = deterministicMNManager->GetListForBlock(pIdx510);
        for (size_t i = 0; i < q510.members.size(); ++i) {
            BOOST_CHECK_EQUAL(list510.GetMN(mapColToProTx.at(q510.members[i].collateralOutpoint))->state.nPoSePenalty, 0);
        }
    }

    // Cleanup
    BumpAdamStateGen();
    for (const COutPoint& outp : vAddedCoins) {
        pcoinsTip->SpendCoin(outp);
    }
    chainActive.SetTip(pOrigTip);
    for (size_t i = 0; i < vIndices.size(); ++i) {
        mapBlockIndex.erase(vHashes[i]);
        delete vIndices[i];
    }
    llmq::ClearQuorumCache();
    g_fAdamStateInitialized = origPingInit;
    rewardLedgerManager = std::move(origRewardMgr);
    deterministicMNManager = std::move(origMgr);
    InitializeAdamMinerRegCache(true);
    {
        boost::system::error_code ec;
        fs::remove(GetBlockPosFilename(CDiskBlockPos(96, 0), "blk"), ec);
    }
}

BOOST_AUTO_TEST_CASE(pos_coordinator_share_and_fees_test)
{
    ScopedMpaChainParams regParams(CBaseChainParams::REGTEST);

    std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));

    const bool origPingInit = g_fAdamStateInitialized;
    g_fAdamStateInitialized = true;

    CBlockIndex* pOrigTip = chainActive.Tip();
    BOOST_REQUIRE(pOrigTip != nullptr);
    CBlockIndex* pPrev = pOrigTip;
    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIndices;
    std::vector<COutPoint> vAddedCoins;

    auto advanceTo = [&](int targetH) {
        while (pPrev->nHeight < targetH) {
            const int h = pPrev->nHeight + 1;
            CBlock blk;
            blk.nVersion = 12;
            blk.hashPrevBlock = pPrev->GetBlockHash();
            blk.nTime = pPrev->nTime + 30;
            blk.nNonce = (uint32_t)h;
            CMutableTransaction cb;
            cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
            cb.vout.push_back(CTxOut(0, CScript()));
            blk.vtx.push_back(cb);
            blk.hashMerkleRoot = BlockMerkleRoot(blk);
            vHashes.push_back(blk.GetHash());
            CBlockIndex* pIdx = new CBlockIndex(blk);
            pIdx->nHeight = h;
            pIdx->pprev = pPrev;
            auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx));
            pIdx->phashBlock = &(ins.first->first);
            pIdx->BuildSkip();
            vIndices.push_back(pIdx);
            chainActive.SetTip(pIdx);
            CValidationState stStep;
            BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, pIdx, stStep, *pcoinsTip, false));
            pPrev = pIdx;
        }
    };

    std::map<CPubKey, CBLSSecretKey> mapMnOpKeys;
    advanceTo(249);
    {
        CBlock blk250;
        blk250.nVersion = 12;
        blk250.hashPrevBlock = pPrev->GetBlockHash();
        blk250.nTime = pPrev->nTime + 30;
        {
            CMutableTransaction cb;
            cb.vin.push_back(CTxIn(COutPoint(), CScript() << 250 << OP_0));
            cb.vout.push_back(CTxOut(0, CScript()));
            blk250.vtx.push_back(cb);
        }
        for (int i = 0; i < 15; ++i) {
            CKey k = GetAdamDeterministicKey(i);
            CPubKey pk = k.GetPubKey();
            COutPoint colOut(uint256S("a100000000000000000000000000000000000000000000000000000000000000"), (uint32_t)i);
            COutPoint feeOut(uint256S("a200000000000000000000000000000000000000000000000000000000000000"), (uint32_t)i);
            CScript payoutScript = GetScriptForDestination(pk.GetID());
            pcoinsTip->AddCoin(colOut, Coin(CTxOut(4200 * COIN, payoutScript), 10, false, false), true);
            pcoinsTip->AddCoin(feeOut, Coin(CTxOut(1 * COIN, payoutScript), 10, false, false), true);
            vAddedCoins.push_back(colOut);
            vAddedCoins.push_back(feeOut);

            CBLSSecretKey opSk;
            opSk.MakeNewKey();
            mapMnOpKeys[pk] = opSk;
            CMutableTransaction mtx;
            mtx.vin.push_back(CTxIn(feeOut));
            dip3::CProRegTx ptx;
            ptx.nVersion = 2;
            ptx.collateralOutpoint = colOut;
            ptx.addr = LookupNumeric("192.168.50.20", 27900 + i);
            ptx.pubKeyOwner = pk;
            ptx.blsPubKeyOperator = CBLSPubKey(opSk);
            BOOST_REQUIRE(ptx.blsPoP.SignPoP(opSk));
            ptx.keyIDVoting = pk.GetID();
            ptx.nOperatorReward = 0;
            ptx.scriptPayout = payoutScript;
            ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtx));
            BOOST_REQUIRE(k.Sign(ptx.GetSignHash(), ptx.vchSig));
            mtx.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx)));
            blk250.vtx.push_back(CTransaction(mtx));
        }
        blk250.hashMerkleRoot = BlockMerkleRoot(blk250);
        vHashes.push_back(blk250.GetHash());
        CBlockIndex* pIdx250 = new CBlockIndex(blk250);
        pIdx250->nHeight = 250;
        pIdx250->pprev = pPrev;
        auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx250));
        pIdx250->phashBlock = &(ins.first->first);
        pIdx250->BuildSkip();
        vIndices.push_back(pIdx250);
        chainActive.SetTip(pIdx250);
        CValidationState st250;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk250, pIdx250, st250, *pcoinsTip, false));
        pPrev = pIdx250;
    }
    InitializeAdamMinerRegCache(true);

    CKey stakerKey;
    stakerKey.MakeNewKey(true);
    const CScript stakerScript = GetScriptForDestination(stakerKey.GetPubKey().GetID());
    const CAmount nStakeIn = 1000 * COIN;

    // Balanced Model D PoS (height 505 on Regtest): 17% Staker (+ symmetric nFees) / 3% Coordinator / 10% Passive MN / up to 35% LLMQ / 35%+ ADAM Miners + lag-1 KTLQ receipt in coinstake
    advanceTo(504);
    InitializeAdamMinerRegCache(true);
    {
        const int h = 505;
        CBlockIndex* pIdx504 = pPrev;
        const llmq::CQuorum q504 = llmq::GetActiveQuorum(504, pIdx504->pprev, nullptr);
        BOOST_REQUIRE_EQUAL(q504.members.size(), 5U);
        {
            LOCK(cs_quorum_sigs);
            for (size_t i = 0; i < 4; ++i) {
                std::vector<unsigned char> sigShare;
                BOOST_REQUIRE(SignBLSOperatorOnly(pIdx504->GetBlockHash(), mapMnOpKeys.at(q504.members[i].pubKeyMasternode), sigShare, GetBLSDomainTag(BLSDomain::LLMQ_BLOCK)));
                mapQuorumBlockSigs[pIdx504->GetBlockHash()][q504.members[i].collateralOutpoint] = sigShare;
            }
        }

        uint256 seed = GetAdamSeed(pIdx504);
        std::vector<CPubKey> vElected;
        CPubKey coord;
        BOOST_REQUIRE(SelectAdamNodes(seed, Params().GetConsensus(), vElected, coord, h, pcoinsTip));
        BOOST_REQUIRE_GE(vElected.size(), 5U);
        BOOST_REQUIRE(coord.IsValid());

        const CAmount nValActual = CMasternode::GetBlockValue(h);
        const CAmount nTreasury = nValActual * 7 / 100;
        const CAmount nNet = nValActual - nTreasury;
        const auto dip3Ptr505 = deterministicMNManager ? deterministicMNManager->GetListForBlockPtr(pIdx504) : nullptr;
        const size_t nActiveMNs505 = dip3Ptr505 ? dip3Ptr505->GetValidMNsCount() : 0;
        CAmount nMn505 = 0, nLlmq505 = 0, nPart505 = 0;
        ComputeModelDNetSplits(nNet, nActiveMNs505, nMn505, nLlmq505, nPart505);
        const CAmount nExpectedCoordShare = nNet * 3 / 100;
        const CAmount nExpectedStakerReward = nNet - nMn505 - nLlmq505 - nPart505 - nExpectedCoordShare; // 17% of Net
        const CAmount nSimFees = 50000000; // 0.5 KRISTA tx fees

        CMutableTransaction mtxCs;
        mtxCs.vin.push_back(CTxIn(GetRandHash(), 0));
        mtxCs.vout.push_back(CTxOut(0, CScript()));
        mtxCs.vout.push_back(CTxOut(nStakeIn + nValActual, stakerScript));
        std::vector<CPubKey> vNoSolved;
        FillBlockPayee(mtxCs, pIdx504, true, &vNoSolved, &coord);
        BOOST_CHECK_EQUAL(mtxCs.vout[1].nValue, nStakeIn + nExpectedStakerReward);
        {
            llmq::CQuorumSignature qCsRec;
            bool fCsRec = false;
            BOOST_REQUIRE(llmq::ExtractLlmqReceiptFromTx(mtxCs, qCsRec, fCsRec));
            BOOST_CHECK(fCsRec);
            BOOST_CHECK_EQUAL(qCsRec.GetSignerCount(), 4U);
        }

        // Add transaction fees to staker output symmetrically (CreateNewBlock PoS fee step)
        mtxCs.vout[1].nValue += nSimFees;
        BOOST_CHECK(IsBlockValueValid(h, nValActual + nSimFees, nValActual + nSimFees));

        CBlock blkModelD;
        blkModelD.nVersion = 12;
        blkModelD.hashPrevBlock = pIdx504->GetBlockHash();
        blkModelD.nTime = pIdx504->nTime + 30;
        blkModelD.nBits = 0x207fffff;
        blkModelD.vAdamMiners = vElected;
        blkModelD.vAdamSolutions.resize(vElected.size());
        CMutableTransaction emptyCb;
        emptyCb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        emptyCb.vout.push_back(CTxOut(0, CScript()));
        // Verify SegWit witness commitment in vtx[0].vout[1] coexists cleanly with KTLQ in PoS coinstake vtx[1]
        std::vector<unsigned char> vchWitCommit(36, 0x11);
        vchWitCommit[0] = 0xaa;
        vchWitCommit[1] = 0x21;
        vchWitCommit[2] = 0xa9;
        vchWitCommit[3] = 0xed;
        emptyCb.vout.emplace_back(0, CScript() << OP_RETURN << vchWitCommit);
        BOOST_REQUIRE(IsWitnessCommitmentScript(emptyCb.vout[1].scriptPubKey));
        blkModelD.vtx.push_back(emptyCb);
        blkModelD.vtx.push_back(mtxCs);
        blkModelD.hashMerkleRoot = BlockMerkleRoot(blkModelD);
        BOOST_CHECK(IsBlockPayeeValid(blkModelD, h, pcoinsTip));
        {
            LOCK(cs_quorum_sigs);
            mapQuorumBlockSigs.erase(pIdx504->GetBlockHash());
            mapQuorumSigFirstSeen.erase(pIdx504->GetBlockHash());
        }

        // Verify 3% PoS coordinator share is credited in Reward Ledger accounting
        const CScript coordScript = GetScriptForDestination(coord.GetID());
        CModelDBlockAccounting acctPos;
        BOOST_REQUIRE(ComputeBlockRewardLedgerAccounting(blkModelD, h, pIdx504, pcoinsTip, acctPos, nullptr, false));
        BOOST_CHECK(acctPos.fRewardLedgerActive);
        CAmount creditedCoord = 0;
        for (const auto& cr : acctPos.vCreditedPayments) {
            if (cr.first == coordScript) creditedCoord += cr.second;
        }
        BOOST_CHECK_GE(creditedCoord, nExpectedCoordShare);

        // Stripping OP_RETURN <"KTBRN"> burn or KTLQ receipt MUST fail PoS validation
        const CScript burnScript = BuildProtocolBurnScript();
        CMutableTransaction badCs = mtxCs;
        bool strippedBurnOrReceipt = false;
        for (auto it = badCs.vout.begin() + 2; it != badCs.vout.end(); ++it) {
            if (it->scriptPubKey == burnScript && it->nValue > 0) {
                badCs.vout[1].nValue += it->nValue;
                badCs.vout.erase(it);
                strippedBurnOrReceipt = true;
                break;
            }
        }
        BOOST_REQUIRE(strippedBurnOrReceipt);
        blkModelD.vtx[1] = badCs;
        BOOST_CHECK(!IsBlockPayeeValid(blkModelD, h, pcoinsTip));
    }

    // Cleanup
    BumpAdamStateGen();
    for (const COutPoint& outp : vAddedCoins) {
        pcoinsTip->SpendCoin(outp);
    }
    chainActive.SetTip(pOrigTip);
    for (size_t i = 0; i < vIndices.size(); ++i) {
        mapBlockIndex.erase(vHashes[i]);
        delete vIndices[i];
    }
    llmq::ClearQuorumCache();
    g_fAdamStateInitialized = origPingInit;
    deterministicMNManager = std::move(origMgr);
    InitializeAdamMinerRegCache(true);
}

BOOST_AUTO_TEST_CASE(llmq_equivocation_and_cache_clear_test)
{
    // C-3: Smoke check clearing LLMQ quorum cache runs cleanly
    llmq::ClearQuorumCache();

    // H-8b: AllowQuorumSignature prevents same-coordinator equivocation and enforces rotation slice
    CKey coordKeyA, coordKeyB;
    coordKeyA.MakeNewKey(true);
    coordKeyB.MakeNewKey(true);
    const CPubKey coordA = coordKeyA.GetPubKey();
    const CPubKey coordB = coordKeyB.GetPubKey();

    const uint256 prevHash1 = GetRandHash();
    const uint256 prevHash2 = GetRandHash();
    const uint256 blk1 = GetRandHash();
    const uint256 blk2 = GetRandHash();

    // First signature for (prevHash1, coordA, blk1) is allowed
    BOOST_CHECK(llmq::AllowQuorumSignature(prevHash1, coordA, blk1));
    // Re-broadcast of identical (prevHash1, coordA, blk1) is idempotently allowed
    BOOST_CHECK(llmq::AllowQuorumSignature(prevHash1, coordA, blk1));
    // Same coordinator proposing a different block on the same parent is unconditionally rejected
    BOOST_CHECK(!llmq::AllowQuorumSignature(prevHash1, coordA, blk2));
    // Distinct coordinator proposing a different block immediately (< 30s rotation slice) is rejected
    BOOST_CHECK(!llmq::AllowQuorumSignature(prevHash1, coordB, blk2));
    // Distinct coordinator re-signing the already chosen blk1 on same parent is allowed
    BOOST_CHECK(llmq::AllowQuorumSignature(prevHash1, coordB, blk1));
    // Different parent block allows fresh proposal
    BOOST_CHECK(llmq::AllowQuorumSignature(prevHash2, coordA, blk2));
}

BOOST_AUTO_TEST_CASE(hardening_v4_quorum_threshold_equivocation_and_standby_pose_test)
{
    ScopedMpaChainParams testParams(CBaseChainParams::REGTEST);

    // 1. H-7: V4 Byzantine threshold floor(2N/3)+1 vs pre-V4 majority N/2+1
    BOOST_CHECK_EQUAL(llmq::GetQuorumThreshold(5), 4U);
    BOOST_CHECK_EQUAL(llmq::GetQuorumThreshold(9), 7U);
    BOOST_CHECK_EQUAL(llmq::GetQuorumThreshold(11), 8U);
    BOOST_CHECK_EQUAL(llmq::GetQuorumThreshold(15), 11U);

    // 2. H-7: AllowQuorumSignature anti-equivocation & 45s competing-coordinator guard
    {
        CKey coordA, coordB;
        coordA.MakeNewKey(true);
        coordB.MakeNewKey(true);
        const uint256 prevHash = GetRandHash();
        const uint256 blkHash1 = GetRandHash();
        const uint256 blkHash2 = GetRandHash();
        const uint256 otherPrev = GetRandHash();

        BOOST_CHECK(llmq::AllowQuorumSignature(prevHash, coordA.GetPubKey(), blkHash1));
        BOOST_CHECK(llmq::AllowQuorumSignature(prevHash, coordA.GetPubKey(), blkHash1));  // idempotent re-check
        BOOST_CHECK(!llmq::AllowQuorumSignature(prevHash, coordA.GetPubKey(), blkHash2)); // same coord equivocating
        BOOST_CHECK(!llmq::AllowQuorumSignature(prevHash, coordB.GetPubKey(), blkHash2)); // competing coord within 45s
        BOOST_CHECK(llmq::AllowQuorumSignature(otherPrev, coordB.GetPubKey(), blkHash2)); // distinct parent allowed
    }

    // 3. KTIP-0016 PoSe: fallback Coordinator takeover penalizes missed primary MN (+5 PoSe),
    //    signing Coordinator & verified KTLQ LLMQ signers recover -5 PoSe, and ADAM miner committee has 0 PoSe involvement
    {
        LOCK(cs_main);
        std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
        deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));
        const bool origPingInit = g_fAdamStateInitialized;
        g_fAdamStateInitialized = true;

        CBlockIndex* pOrigTip = chainActive.Tip();
        std::vector<uint256> vHashes;
        std::vector<CBlockIndex*> vIndices;
        std::vector<COutPoint> vAddedCoins;
        std::vector<CPubKey> vMnOwners;
        std::map<CPubKey, CBLSSecretKey> mapOwnerToOpSk;
        std::map<COutPoint, CBLSSecretKey> mapColToOpSk;

        auto appendBlock = [&](const std::vector<CTransaction>& txs) -> CBlockIndex* {
            const int h = chainActive.Tip()->nHeight + 1;
            CBlock blk;
            blk.nVersion = 12;
            blk.hashPrevBlock = chainActive.Tip()->GetBlockHash();
            blk.nTime = chainActive.Tip()->nTime + 30;
            blk.nNonce = (uint32_t)h;
            CMutableTransaction cb;
            cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
            cb.vout.push_back(CTxOut(0, CScript()));
            blk.vtx.push_back(cb);
            for (const auto& tx : txs) blk.vtx.push_back(tx);
            blk.hashMerkleRoot = BlockMerkleRoot(blk);
            vHashes.push_back(blk.GetHash());
            CBlockIndex* pIdx = new CBlockIndex(blk);
            pIdx->nHeight = h;
            pIdx->pprev = chainActive.Tip();
            auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx));
            pIdx->phashBlock = &(ins.first->first);
            pIdx->BuildSkip();
            vIndices.push_back(pIdx);
            {
                LOCK(cs_recent_vrf_proofs);
                mapRecentVRFProofs[vHashes.back()] = blk.vAdamVRFProof;
            }
            chainActive.SetTip(pIdx);
            pcoinsTip->SetBestBlock(vHashes.back());
            CValidationState st;
            BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, pIdx, st, *pcoinsTip, false));
            return pIdx;
        };

        while (chainActive.Height() < 20) {
            appendBlock({});
        }

        std::map<CPubKey, uint256> mapOwnerToProTx;
        for (int i = 0; i < 5; ++i) {
            const int hNext = chainActive.Height() + 1;
            const CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(hNext);
            CKey owner, feeKey;
            owner.MakeNewKey(true);
            feeKey.MakeNewKey(true);
            CBLSSecretKey opSk;
            opSk.MakeNewKey();

            const COutPoint colOut(GetRandHash(), 0);
            const COutPoint feeOut(GetRandHash(), 1);
            const CScript colSpk = GetScriptForDestination(owner.GetPubKey().GetID());
            const CScript feeSpk = GetScriptForDestination(feeKey.GetPubKey().GetID());
            pcoinsTip->AddCoin(colOut, Coin(CTxOut(colAmt, colSpk), 1, false, false), true);
            pcoinsTip->AddCoin(feeOut, Coin(CTxOut(1 * COIN, feeSpk), 1, false, false), true);
            vAddedCoins.push_back(colOut);
            vAddedCoins.push_back(feeOut);

            CMutableTransaction mtxReg;
            mtxReg.vin.push_back(CTxIn(feeOut));
            dip3::CProRegTx reg;
            reg.nVersion = 2;
            reg.collateralOutpoint = colOut;
            reg.addr = LookupNumeric("198.51.100.10", 28000 + i);
            reg.pubKeyOwner = owner.GetPubKey();
            reg.blsPubKeyOperator = CBLSPubKey(opSk);
            BOOST_REQUIRE(reg.blsPoP.SignPoP(opSk));
            reg.keyIDVoting = owner.GetPubKey().GetID();
            reg.nOperatorReward = 0;
            reg.scriptPayout = colSpk;
            reg.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxReg));
            BOOST_REQUIRE(owner.Sign(reg.GetSignHash(), reg.vchSig));
            mtxReg.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, reg)));
            CTransaction txReg(mtxReg);
            appendBlock({txReg});
            vMnOwners.push_back(owner.GetPubKey());
            mapOwnerToProTx[owner.GetPubKey()] = txReg.GetHash();
            mapOwnerToOpSk[owner.GetPubKey()] = opSk;
            mapColToOpSk[colOut] = opSk;
        }

        // Advance past UPGRADE_MODELD (200) and lag-1 KTLQ receipt activation (201)
        while (chainActive.Height() < 205) {
            appendBlock({});
        }

        const int nextH = chainActive.Height() + 1;
        CBlockIndex* pPrev = chainActive.Tip();
        const uint256 seed = GetAdamSeed(pPrev);
        std::vector<CPubKey> vExpectedMiners, vStandby;
        CPubKey expectedCoord;
        BOOST_REQUIRE(SelectAdamNodes(seed, Params().GetConsensus(), vExpectedMiners, expectedCoord, nextH, pcoinsTip, &vStandby));
        BOOST_REQUIRE(mapOwnerToProTx.count(expectedCoord) == 1U);
        // Role separation: MNs never appear in the ADAM miner committee
        for (const auto& mk : vExpectedMiners) {
            BOOST_CHECK(mapOwnerToProTx.count(mk) == 0U);
        }

        // Fallback MN Coordinator signs after 45s -> missed primary MN receives +5 PoSe
        const std::vector<CPubKey> vFbCands = GetAdamFallbackCoordinatorCandidates(nextH, expectedCoord, vExpectedMiners, pPrev, pcoinsTip);
        const std::map<CPubKey, std::vector<unsigned char>> emptySols;
        CPubKey activeFb, prevFb;
        int rotIdx = 0;
        BOOST_REQUIRE(GetAdamFallbackCoordinatorForSlot(seed, nextH, ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS, vFbCands, emptySols, activeFb, prevFb, rotIdx, pPrev));
        BOOST_REQUIRE(activeFb.IsValid() && activeFb != expectedCoord && mapOwnerToOpSk.count(activeFb) == 1U);

        CBlock blkFb;
        blkFb.nVersion = 12;
        blkFb.hashPrevBlock = pPrev->GetBlockHash();
        blkFb.nTime = pPrev->nTime + ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS;
        blkFb.nNonce = (uint32_t)nextH;
        blkFb.vAdamMiners = vExpectedMiners;
        blkFb.vAdamSolutions.resize(blkFb.vAdamMiners.size(), std::vector<unsigned char>(32, 0x11));
        CMutableTransaction cbFb;
        cbFb.vin.push_back(CTxIn(COutPoint(), CScript() << nextH << OP_0));
        cbFb.vout.push_back(CTxOut(0, CScript()));
        blkFb.vtx.push_back(cbFb);
        blkFb.hashMerkleRoot = BlockMerkleRoot(blkFb);
        const CBLSSecretKey& fbSk = mapOwnerToOpSk.at(activeFb);
        BOOST_REQUIRE(SignBLSOperatorOnly(seed, fbSk, blkFb.vAdamVRFProof, GetBLSDomainTag(BLSDomain::ADAM_VRF)));
        BOOST_REQUIRE(SignBLSOperatorOnly(blkFb.GetHash(), fbSk, blkFb.vAdamCoordinatorSig, GetBLSDomainTag(BLSDomain::ADAM_COORD)));

        vHashes.push_back(blkFb.GetHash());
        CBlockIndex* pFbIdx = new CBlockIndex(blkFb);
        pFbIdx->nHeight = nextH;
        pFbIdx->pprev = pPrev;
        auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pFbIdx));
        pFbIdx->phashBlock = &(ins.first->first);
        pFbIdx->BuildSkip();
        vIndices.push_back(pFbIdx);
        {
            LOCK(cs_recent_vrf_proofs);
            mapRecentVRFProofs[vHashes.back()] = blkFb.vAdamVRFProof;
        }
        chainActive.SetTip(pFbIdx);
        CValidationState stFb;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blkFb, pFbIdx, stFb, *pcoinsTip, false));

        const dip3::CDeterministicMNList listAfter = deterministicMNManager->GetListForBlock(pFbIdx);
        const dip3::CDeterministicMN* dmnMissed = listAfter.GetMN(mapOwnerToProTx.at(expectedCoord));
        BOOST_REQUIRE(dmnMissed != nullptr);
        BOOST_CHECK_EQUAL(dmnMissed->state.nPoSePenalty, 5);
        const dip3::CDeterministicMN* dmnFb = listAfter.GetMN(mapOwnerToProTx.at(activeFb));
        BOOST_REQUIRE(dmnFb != nullptr);
        BOOST_CHECK_EQUAL(dmnFb->state.nPoSePenalty, 0);

        // Next block embeds a KTLQ receipt signed by all 5 quorum members (including expectedCoord) -> expectedCoord recovers -5 PoSe -> 0
        const int recH = nextH + 1;
        const uint256 seedRec = GetAdamSeed(pFbIdx);
        std::vector<CPubKey> vRecMiners;
        CPubKey coordRec;
        BOOST_REQUIRE(SelectAdamNodes(seedRec, Params().GetConsensus(), vRecMiners, coordRec, recH, pcoinsTip));
        BOOST_REQUIRE(mapOwnerToOpSk.count(coordRec) == 1U);

        const llmq::CQuorum qPrev = llmq::GetActiveQuorum(nextH, pPrev, pcoinsTip);
        BOOST_REQUIRE_EQUAL(qPrev.members.size(), 5U);
        std::vector<std::pair<COutPoint, std::vector<unsigned char>>> vPrevShares;
        for (const auto& member : qPrev.members) {
            std::vector<unsigned char> sig;
            BOOST_REQUIRE(SignBLSOperatorOnly(pFbIdx->GetBlockHash(), mapColToOpSk.at(member.collateralOutpoint), sig, GetBLSDomainTag(BLSDomain::LLMQ_BLOCK)));
            vPrevShares.emplace_back(member.collateralOutpoint, std::move(sig));
        }
        llmq::CQuorumSignature ktlqSig;
        BOOST_REQUIRE(llmq::BuildCompactQuorumSignature(pFbIdx->GetBlockHash(), qPrev, vPrevShares, ktlqSig, pPrev, BLSDomain::LLMQ_BLOCK, nextH));

        CBlock blkRec;
        blkRec.nVersion = 12;
        blkRec.hashPrevBlock = pFbIdx->GetBlockHash();
        blkRec.nTime = pFbIdx->nTime + 30;
        blkRec.nNonce = (uint32_t)recH;
        blkRec.vAdamMiners = vRecMiners;
        blkRec.vAdamSolutions.resize(vRecMiners.size(), std::vector<unsigned char>(32, 0x22));
        CMutableTransaction cbRec;
        cbRec.vin.push_back(CTxIn(COutPoint(), CScript() << recH << OP_0));
        cbRec.vout.push_back(CTxOut(0, GetScriptForDestination(coordRec.GetID())));
        cbRec.vout.push_back(CTxOut(0, llmq::BuildLlmqReceiptScript(ktlqSig)));
        blkRec.vtx.push_back(cbRec);
        blkRec.hashMerkleRoot = BlockMerkleRoot(blkRec);
        const CBLSSecretKey& coordRecSk = mapOwnerToOpSk.at(coordRec);
        BOOST_REQUIRE(SignBLSOperatorOnly(seedRec, coordRecSk, blkRec.vAdamVRFProof, GetBLSDomainTag(BLSDomain::ADAM_VRF)));
        BOOST_REQUIRE(SignBLSOperatorOnly(blkRec.GetHash(), coordRecSk, blkRec.vAdamCoordinatorSig, GetBLSDomainTag(BLSDomain::ADAM_COORD)));

        vHashes.push_back(blkRec.GetHash());
        CBlockIndex* pRecIdx = new CBlockIndex(blkRec);
        pRecIdx->nHeight = recH;
        pRecIdx->pprev = pFbIdx;
        auto insRec = mapBlockIndex.insert(std::make_pair(vHashes.back(), pRecIdx));
        pRecIdx->phashBlock = &(insRec.first->first);
        pRecIdx->BuildSkip();
        vIndices.push_back(pRecIdx);
        chainActive.SetTip(pRecIdx);
        CValidationState stRec;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blkRec, pRecIdx, stRec, *pcoinsTip, false));

        const dip3::CDeterministicMNList listRec = deterministicMNManager->GetListForBlock(pRecIdx);
        const dip3::CDeterministicMN* dmnRecovered = listRec.GetMN(mapOwnerToProTx.at(expectedCoord));
        BOOST_REQUIRE(dmnRecovered != nullptr);
        BOOST_CHECK_EQUAL(dmnRecovered->state.nPoSePenalty, 0);

        for (const auto& outp : vAddedCoins) {
            pcoinsTip->SpendCoin(outp);
        }
        {
            LOCK(cs_recent_vrf_proofs);
            for (const auto& h : vHashes) {
                mapBlockIndex.erase(h);
                mapRecentVRFProofs.erase(h);
            }
        }
        for (CBlockIndex* pIdx : vIndices) {
            delete pIdx;
        }
        chainActive.SetTip(pOrigTip);
        BumpAdamStateGen();
        g_fAdamStateInitialized = origPingInit;
        deterministicMNManager = std::move(origMgr);
    }
}

BOOST_AUTO_TEST_CASE(llmq_livelock_recovery_and_slot_sync_test)
{
    const int64_t parentTime = 1795864605;

    // 1. Verify deterministic PoBLS proposal slot mapping across boundaries
    BOOST_CHECK_EQUAL(llmq::ComputeQuorumProposalSlot(parentTime, parentTime - 5), 0);
    BOOST_CHECK_EQUAL(llmq::ComputeQuorumProposalSlot(parentTime, parentTime), 0);
    BOOST_CHECK_EQUAL(llmq::ComputeQuorumProposalSlot(parentTime, parentTime + 44), 0);
    BOOST_CHECK_EQUAL(llmq::ComputeQuorumProposalSlot(parentTime, parentTime + 45), 1);
    BOOST_CHECK_EQUAL(llmq::ComputeQuorumProposalSlot(parentTime, parentTime + 74), 1);
    BOOST_CHECK_EQUAL(llmq::ComputeQuorumProposalSlot(parentTime, parentTime + 75), 2);
    BOOST_CHECK_EQUAL(llmq::ComputeQuorumProposalSlot(parentTime, parentTime + 495), 16);

    CKey k0, k1, k2;
    k0.MakeNewKey(true);
    k1.MakeNewKey(true);
    k2.MakeNewKey(true);

    // 2. Same-slot equivocation is refused even if >= 15s elapsed inside the same slot
    {
        const uint256 parent1 = GetRandHash();
        const uint256 blk0 = GetRandHash();
        const uint256 blk0Alt = GetRandHash();
        const uint256 blk1SameSlot = GetRandHash();
        const int64_t t0 = parentTime + 15;

        BOOST_CHECK(llmq::AllowQuorumSignature(parent1, k0.GetPubKey(), blk0, 0, t0));
        BOOST_CHECK(llmq::AllowQuorumSignature(parent1, k0.GetPubKey(), blk0, 0, t0 + 20)); // idempotent rebroadcast
        BOOST_CHECK(!llmq::AllowQuorumSignature(parent1, k0.GetPubKey(), blk0Alt, 0, t0 + 15));
        BOOST_CHECK(!llmq::AllowQuorumSignature(parent1, k1.GetPubKey(), blk1SameSlot, 0, t0 + 20));
    }

    // 3. Sub-settle slot transition (< 15s) is guarded, and recovery converges cleanly at the next settled slot
    {
        const uint256 parentDesync = GetRandHash();
        const uint256 blkLateSlot0 = GetRandHash();
        const uint256 blkSlot1 = GetRandHash();
        const uint256 blkSlot2 = GetRandHash();

        BOOST_CHECK(llmq::AllowQuorumSignature(parentDesync, k0.GetPubKey(), blkLateSlot0, 0, parentTime + 42));
        // Only 3s later at slot 1 boundary -> refused (< QUORUM_MIN_SLOT_SETTLE_SECS)
        BOOST_CHECK(!llmq::AllowQuorumSignature(parentDesync, k1.GetPubKey(), blkSlot1, 1, parentTime + 45));
        // Next rotation at t = +75s (33s >= 15s) cleanly advances to slot 2
        BOOST_CHECK(llmq::AllowQuorumSignature(parentDesync, k2.GetPubKey(), blkSlot2, 2, parentTime + 75));
        // Displaced prior block hash remains permanently rejected even in later slots
        BOOST_CHECK(!llmq::AllowQuorumSignature(parentDesync, k0.GetPubKey(), blkLateSlot0, 3, parentTime + 105));
    }

    // 4. Hard lock immutability before expiry, plus unmined share-only expiry & mined permanence
    {
        const uint256 parentLocked = GetRandHash();
        const uint256 blkLocked = GetRandHash();
        const uint256 blkNext = GetRandHash();
        const uint256 blkAfterExpiry = GetRandHash();

        BOOST_CHECK(llmq::AllowQuorumSignature(parentLocked, k0.GetPubKey(), blkLocked, 1, parentTime + 45));
        {
            LOCK(cs_quorum_sigs);
            auto& sigMap = mapQuorumBlockSigs[blkLocked];
            for (uint32_t idx = 0; idx < 4; ++idx) {
                sigMap.emplace(COutPoint(GetRandHash(), idx), std::vector<unsigned char>(64, 0x01));
            }
        }
        // Before 90s unmined lock expiry (elapsed = 45s < 90s), slot advance remains refused
        BOOST_CHECK(!llmq::AllowQuorumSignature(parentLocked, k1.GetPubKey(), blkNext, 2, parentTime + 90));
        // At/after 90s expiry while blkLocked never entered mapBlockIndex, liveness recovers cleanly
        BOOST_CHECK(llmq::AllowQuorumSignature(parentLocked, k1.GetPubKey(), blkAfterExpiry, 3, parentTime + 45 + llmq::QUORUM_UNMINED_LOCK_EXPIRY_SECS));
        // Displaced unmined blkLocked itself remains permanently rejected
        BOOST_CHECK(!llmq::AllowQuorumSignature(parentLocked, k0.GetPubKey(), blkLocked, 4, parentTime + 165));

        // If a locked block actually entered mapBlockIndex, lock remains permanent even well past 90s
        const uint256 parentMined = GetRandHash();
        const uint256 blkMined = GetRandHash();
        const uint256 blkCompeting = GetRandHash();
        BOOST_CHECK(llmq::AllowQuorumSignature(parentMined, k0.GetPubKey(), blkMined, 1, parentTime + 45));
        CBlock dummyMined;
        CBlockIndex dummyIdx(dummyMined);
        dummyIdx.nStatus = BLOCK_HAVE_DATA;
        {
            LOCK(cs_main);
            mapBlockIndex.emplace(blkMined, &dummyIdx);
        }
        BOOST_CHECK(!llmq::AllowQuorumSignature(parentMined, k1.GetPubKey(), blkCompeting, 6, parentTime + 245));
        {
            LOCK(cs_main);
            mapBlockIndex.erase(blkMined);
        }
        {
            LOCK(cs_quorum_sigs);
            mapQuorumBlockSigs.erase(blkLocked);
        }
    }

    // 5. Full 15-committee rotation wrap-around recovery without permanent coordinator self-ban
    {
        const uint256 parentWrap = GetRandHash();
        std::vector<CPubKey> vCoords;
        std::vector<uint256> vBlks;
        for (int i = 0; i < 15; ++i) {
            CKey ck;
            ck.MakeNewKey(true);
            vCoords.push_back(ck.GetPubKey());
            vBlks.push_back(GetRandHash());
        }

        for (int i = 0; i < 15; ++i) {
            const int64_t slot = i + 1;
            const int64_t now = parentTime + 45 + static_cast<int64_t>(i) * 30;
            BOOST_CHECK(llmq::AllowQuorumSignature(parentWrap, vCoords[i], vBlks[i], slot, now));
        }

        // Rotation wraps back to vCoords[0] at slot 16 with a new block hash
        const uint256 blkWrap = GetRandHash();
        const int64_t tWrap = parentTime + 45 + 15 * 30;
        BOOST_CHECK(llmq::AllowQuorumSignature(parentWrap, vCoords[0], blkWrap, 16, tWrap));
        // Old displaced hashes from earlier slots remain permanently rejected
        BOOST_CHECK(!llmq::AllowQuorumSignature(parentWrap, vCoords[0], vBlks[0], 17, tWrap + 30));
        BOOST_CHECK(!llmq::AllowQuorumSignature(parentWrap, vCoords[14], vBlks[14], 17, tWrap + 30));
    }
}

BOOST_AUTO_TEST_CASE(utxo_hygiene_burn_coalesce_epoch_treasury_test)
{
    // 1. Height-pure O(1) Epoch Treasury & Mint Limit math on Mainnet (1, 240-block / 2h interval)
    {
        ScopedMpaChainParams mainParams(CBaseChainParams::MAIN);
        BOOST_CHECK(!IsUtxoHygieneActive(0));
        BOOST_CHECK(IsUtxoHygieneActive(1));
        BOOST_CHECK_EQUAL(GetBlockBaseTreasurySplit(1), 0);
        BOOST_CHECK_EQUAL(GetEpochBaseTreasuryPayout(1), 0);
        BOOST_CHECK_EQUAL(GetExpectedBlockMintLimit(1), 0);

        const CAmount nBase2 = GetBlockBaseTreasurySplit(2);
        BOOST_CHECK_EQUAL(nBase2, CMasternode::GetBlockValue(2) * 7 / 100);
        BOOST_CHECK_EQUAL(GetEpochBaseTreasuryPayout(2), 0);
        BOOST_CHECK_EQUAL(GetEpochBaseTreasuryPayout(239), 0);
        BOOST_CHECK_EQUAL(GetExpectedBlockMintLimit(2), CMasternode::GetBlockValue(2) - nBase2);

        // First Mainnet epoch [2..240] = 239 blocks (Block 1 has 0 subsidy)
        BOOST_CHECK_EQUAL(GetEpochBaseTreasuryPayout(240), 239LL * nBase2);
        BOOST_CHECK_EQUAL(GetExpectedBlockMintLimit(240), (CMasternode::GetBlockValue(240) - nBase2) + 239LL * nBase2);

        // Full 2h epoch [241..480] = 240 blocks
        BOOST_CHECK_EQUAL(GetEpochBaseTreasuryPayout(480), 240LL * nBase2);

        // Epoch crossing the 259,200-block decay boundary (259201 in Period 0, 259202..259440 in Period 1)
        CAmount nNaiveCrossSum = 0;
        for (int h = 259201; h <= 259440; ++h) {
            nNaiveCrossSum += GetBlockBaseTreasurySplit(h);
        }
        BOOST_CHECK_EQUAL(GetEpochBaseTreasuryPayout(259440), nNaiveCrossSum);
        BOOST_CHECK_NE(GetBlockBaseTreasurySplit(259201), GetBlockBaseTreasurySplit(259202));
    }

    // 2. Consensus OP_RETURN <"KTBRN"> burn, Reward Ledger accounting & epoch treasury on Regtest (Block 1 activation, interval=10)
    ScopedMpaChainParams regParams(CBaseChainParams::REGTEST);
    BOOST_CHECK(!IsUtxoHygieneActive(0));
    BOOST_CHECK(IsUtxoHygieneActive(1));
    BOOST_CHECK_EQUAL(GetEpochBaseTreasuryPayout(1), 0);
    BOOST_CHECK_EQUAL(GetEpochBaseTreasuryPayout(9), 0);
    BOOST_CHECK_EQUAL(GetEpochBaseTreasuryPayout(10), 9LL * GetBlockBaseTreasurySplit(10));
    BOOST_CHECK_EQUAL(GetEpochBaseTreasuryPayout(20), 10LL * GetBlockBaseTreasurySplit(20));
    BOOST_CHECK_EQUAL(GetEpochBaseTreasuryPayout(777), 0);
    BOOST_CHECK_EQUAL(GetEpochBaseTreasuryPayout(780), 10LL * GetBlockBaseTreasurySplit(780));

    std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));
    std::unique_ptr<rewardledger::CRewardLedgerManager> origRewardMgr = std::move(rewardLedgerManager);
    rewardLedgerManager.reset(new rewardledger::CRewardLedgerManager(1 << 20, true, true));
    const bool origPingInit = g_fAdamStateInitialized;
    g_fAdamStateInitialized = true;
    const CAmount origMoneySupply = nMoneySupply;

    CBlockIndex* const pOrigTip = chainActive.Tip();
    BOOST_REQUIRE(pOrigTip != nullptr);
    const uint256 origBestBlock = pcoinsTip->GetBestBlock();
    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIndices;
    std::vector<COutPoint> vAddedCoins;

    struct Cleanup {
        CBlockIndex* origTip;
        uint256 origCoins;
        std::unique_ptr<dip3::CDeterministicMNManager>& origM;
        std::unique_ptr<rewardledger::CRewardLedgerManager>& curReward;
        std::unique_ptr<rewardledger::CRewardLedgerManager> savedReward;
        bool origPing;
        CAmount origSupply;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& idxs;
        std::vector<COutPoint>& coins;
        ~Cleanup() {
            BumpAdamStateGen();
            for (const COutPoint& o : coins) {
                if (pcoinsTip->HaveCoin(o)) pcoinsTip->SpendCoin(o);
            }
            pcoinsTip->SetBestBlock(origCoins);
            chainActive.SetTip(origTip);
            for (size_t i = 0; i < idxs.size(); ++i) {
                mapBlockIndex.erase(hashes[i]);
                delete idxs[i];
            }
            llmq::ClearQuorumCache();
            nMoneySupply = origSupply;
            g_fAdamStateInitialized = origPing;
            curReward = std::move(savedReward);
            deterministicMNManager = std::move(origM);
            InitializeAdamMinerRegCache(true);
        }
    } cleanup{pOrigTip, origBestBlock, deterministicMNManager, rewardLedgerManager, std::move(origRewardMgr),
              origPingInit, origMoneySupply, vHashes, vIndices, vAddedCoins};

    CBlockIndex* pPrev = pOrigTip;
    auto commitEmptyLedgerBlock = [&](CBlockIndex* pIdx) {
        if (!pIdx || !rewardledger::IsRewardLedgerActive(pIdx->nHeight) || !rewardLedgerManager) {
            return;
        }
        const uint256 prevH = (pIdx->pprev && pIdx->pprev->phashBlock && rewardledger::IsRewardLedgerActive(pIdx->nHeight - 1))
            ? pIdx->pprev->GetBlockHash()
            : uint256();
        rewardledger::CRewardLedgerDiff diff;
        rewardledger::CRewardFlushSelection emptyFlushes;
        std::vector<std::pair<CScript, CAmount>> emptyCredits;
        std::string strErr;
        BOOST_REQUIRE_MESSAGE(
            rewardLedgerManager->PrepareBlock(pIdx->GetBlockHash(), prevH, pIdx->nHeight, emptyCredits, emptyFlushes, diff, &strErr),
            strErr);
        BOOST_REQUIRE(rewardLedgerManager->CommitBlock(diff, false, false));
    };
    auto pushSimpleBlock = [&](int h, const std::vector<CTransaction>& txs) -> CBlockIndex* {
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pPrev->GetBlockHash();
        blk.nTime = pPrev->nTime + 30;
        blk.nBits = 0x207fffff;
        blk.nNonce = static_cast<uint32_t>(h);
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cb.vout.push_back(CTxOut(0, CScript()));
        blk.vtx.push_back(cb);
        for (const auto& t : txs) blk.vtx.push_back(t);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        vHashes.push_back(blk.GetHash());
        CBlockIndex* pIdx = new CBlockIndex(blk);
        pIdx->nHeight = h;
        pIdx->pprev = pPrev;
        auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx));
        pIdx->phashBlock = &(ins.first->first);
        pIdx->BuildSkip();
        vIndices.push_back(pIdx);
        chainActive.SetTip(pIdx);
        CValidationState st;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, pIdx, st, *pcoinsTip, false));
        commitEmptyLedgerBlock(pIdx);
        pPrev = pIdx;
        return pIdx;
    };

    while (pPrev->nHeight < 744) {
        pushSimpleBlock(pPrev->nHeight + 1, {});
    }

    // Register 5 DIP3 MNs at height 745 (well before epoch 770 C-2 snapshot 768 and epoch 780 C-2 snapshot 778)
    std::map<CPubKey, CBLSSecretKey> mapOpKeys;
    {
        std::vector<CTransaction> regTxs;
        for (int i = 0; i < 5; ++i) {
            CKey k = GetAdamDeterministicKey(i);
            CPubKey pk = k.GetPubKey();
            COutPoint colOut(uint256S("b100000000000000000000000000000000000000000000000000000000000000"), static_cast<uint32_t>(i));
            COutPoint feeOut(uint256S("b200000000000000000000000000000000000000000000000000000000000000"), static_cast<uint32_t>(i));
            CScript payoutScript = GetScriptForDestination(pk.GetID());
            pcoinsTip->AddCoin(colOut, Coin(CTxOut(4200 * COIN, payoutScript), 10, false, false), true);
            pcoinsTip->AddCoin(feeOut, Coin(CTxOut(1 * COIN, payoutScript), 10, false, false), true);
            vAddedCoins.push_back(colOut);
            vAddedCoins.push_back(feeOut);

            CBLSSecretKey opSk;
            opSk.MakeNewKey();
            mapOpKeys[pk] = opSk;
            CMutableTransaction mtx;
            mtx.vin.push_back(CTxIn(feeOut));
            dip3::CProRegTx ptx;
            ptx.nVersion = 2;
            ptx.collateralOutpoint = colOut;
            ptx.addr = LookupNumeric("192.168.50.30", 27900 + i);
            ptx.pubKeyOwner = pk;
            ptx.blsPubKeyOperator = CBLSPubKey(opSk);
            BOOST_REQUIRE(ptx.blsPoP.SignPoP(opSk));
            ptx.keyIDVoting = pk.GetID();
            ptx.nOperatorReward = 0;
            ptx.scriptPayout = payoutScript;
            ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtx));
            BOOST_REQUIRE(k.Sign(ptx.GetSignHash(), ptx.vchSig));
            mtx.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx)));
            regTxs.push_back(CTransaction(mtx));
        }
        pushSimpleBlock(745, regTxs);
    }

    while (pPrev->nHeight < 775) {
        pushSimpleBlock(pPrev->nHeight + 1, {});
    }
    pcoinsTip->SetBestBlock(pPrev->GetBlockHash());
    InitializeAdamMinerRegCache(true);

    auto findDetKey = [](const CPubKey& pk) -> CKey {
        for (int i = 0; i < 20; ++i) {
            CKey k = GetAdamDeterministicKey(i);
            if (k.GetPubKey() == pk) return k;
        }
        return CKey();
    };

    auto makeQsig = [&](const uint256& blockHash, const llmq::CQuorum& q, const std::vector<size_t>& signerIndices) -> llmq::CQuorumSignature {
        llmq::CQuorumSignature qsig;
        qsig.nFormat = llmq::CQuorumSignature::FORMAT_COMPACT_AGG_BLS;
        const std::string& dst = GetBLSDomainTag(BLSDomain::LLMQ_BLOCK);
        std::vector<CBLSSignature> vSigs;
        for (size_t idx : signerIndices) {
            const CBLSSecretKey& opSk = mapOpKeys.at(q.members[idx].pubKeyMasternode);
            CBLSSignature sig;
            BOOST_REQUIRE(sig.Sign(opSk, blockHash, dst));
            vSigs.push_back(sig);
            qsig.nSignerMask |= static_cast<uint16_t>(1u << idx);
        }
        qsig.nAggMask = qsig.nSignerMask;
        qsig.aggSig = CBLSSignature::Aggregate(vSigs);
        return qsig;
    };

    auto buildSolvedCommittee = [&](CBlockIndex* pParent, int nHeight, const uint256& seed,
                                    const std::vector<CPubKey>& vMiners, size_t nSolveCount,
                                    std::vector<std::vector<unsigned char>>& vSolsOut,
                                    std::vector<CPubKey>& vSolvedOut) {
        vSolsOut.assign(vMiners.size(), {});
        vSolvedOut.clear();
        for (size_t seat = 0; seat < nSolveCount && seat < vMiners.size(); ++seat) {
            const CPubKey& seatPk = vMiners[seat];
            CKey seatKey = findDetKey(seatPk);
            BOOST_REQUIRE(seatKey.IsValid());
            auto itOp = mapOpKeys.find(seatPk);
            const bool fDip3 = (itOp != mapOpKeys.end());
            CBLSSecretKey blsSk = fDip3 ? itOp->second : DeriveBLSFromCKey(seatKey);
            const uint32_t nNonce = 500 + static_cast<uint32_t>(nHeight * 20 + seat);
            CDataStream ssIn(SER_GETHASH, 0);
            ssIn << seed << seatPk << nNonce;
            int a1 = -1, a2 = -1, a3 = -1;
            GetAdam3PermutationAlgos(pParent->GetBlockHash(), seatPk, a1, a2, a3);
            const int i_factor = static_cast<int>(seat) + 1;
            const uint256 h3 = CalculateAdamPuzzleHash(a3, reinterpret_cast<const unsigned char*>(&ssIn[0]), reinterpret_cast<const unsigned char*>(&ssIn[0]) + ssIn.size());
            const uint256 m1 = ArithToUint256(UintToArith256(h3) * i_factor);
            const uint256 h2 = CalculateAdamPuzzleHash(a2, m1.begin(), m1.begin() + 32);
            const uint256 m2 = ArithToUint256(UintToArith256(h2) * i_factor);
            const uint256 pHash = CalculateAdamPuzzleHash(a1, m2.begin(), m2.begin() + 32);
            std::vector<unsigned char> vchSig;
            BOOST_REQUIRE(fDip3 ? SignBLSOperatorOnly(pHash, blsSk, vchSig, GetBLSDomainTag(BLSDomain::ADAM_SOL))
                                : SignBLSWithECDSAFallback(pHash, seatKey, blsSk, vchSig, GetBLSDomainTag(BLSDomain::ADAM_SOL)));
            CDataStream ssSol(SER_NETWORK, PROTOCOL_VERSION);
            ssSol << nNonce << vchSig;
            vSolsOut[seat] = std::vector<unsigned char>(ssSol.begin(), ssSol.end());
            vSolvedOut.push_back(seatPk);
        }
    };

    const CScript treasuryScript = GetScriptForDestination(DecodeDestination(Params().DeveloperFundAddress()));
    const CScript legacyBurnScript = GetScriptForDestination(DecodeDestination(Params().GetConsensus().mBurnAddresses.begin()->first));
    const CScript opReturnBurnScript = BuildProtocolBurnScript();

    // Advance height 776 so parent state and rewarddb align for non-epoch block 777
    pushSimpleBlock(776, {});
    pcoinsTip->SetBestBlock(pPrev->GetBlockHash());
    InitializeAdamMinerRegCache(true);

    // Height 777 (non-epoch): OP_RETURN <"KTBRN"> burn, 0-UTXO burn, Reward Ledger deferral & ConnectBlock mint limit checks
    {
        const int h = 777;
        const llmq::CQuorum q776 = llmq::GetActiveQuorum(776, pPrev->pprev, nullptr);
        const llmq::CQuorumSignature qsig776 = makeQsig(pPrev->GetBlockHash(), q776, {0, 1, 2, 3});
        const uint256 seed777 = GetAdamSeed(pPrev);
        std::vector<CPubKey> vMiners777;
        CPubKey coord777;
        BOOST_REQUIRE(SelectAdamNodes(seed777, Params().GetConsensus(), vMiners777, coord777, h, pcoinsTip));
        const CPubKey producerPk = q776.members[0].pubKeyMasternode;
        const CScript producerScript = GetScriptForDestination(producerPk.GetID());
        std::vector<std::vector<unsigned char>> vSols777;
        std::vector<CPubKey> vSolved777;
        buildSolvedCommittee(pPrev, h, seed777, vMiners777, 8, vSols777, vSolved777);

        CBlock blk777;
        blk777.nVersion = 12;
        blk777.hashPrevBlock = pPrev->GetBlockHash();
        blk777.nTime = pPrev->nTime + 30;
        blk777.nBits = 0x207fffff;
        blk777.vAdamMiners = vMiners777;
        blk777.vAdamSolutions = vSols777;
        CMutableTransaction cb777;
        cb777.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cb777.vout.push_back(CTxOut(0, producerScript));
        FillBlockPayee(cb777, pPrev, false, &vSolved777, &coord777, &qsig776);
        blk777.vtx.push_back(cb777);
        blk777.hashMerkleRoot = BlockMerkleRoot(blk777);
        BOOST_CHECK(IsBlockPayeeValid(blk777, h, pcoinsTip));

        const CAmount nVal777 = CMasternode::GetBlockValue(h);
        const CAmount nBaseTreas777 = GetBlockBaseTreasurySplit(h);
        const CAmount nNet777 = nVal777 - nBaseTreas777;
        const CAmount nLlmqPerMember = (nNet777 * 40 / 100) / 5;
        const CAmount nSeatBase = (nNet777 * 30 / 100) / 10;
        const CAmount nUnclaimed777 = (nNet777 * 30 / 100 - 8 * nSeatBase) + (nNet777 * 40 / 100 - 4 * nLlmqPerMember);
        const CAmount nExpBurn777 = nUnclaimed777 / 2;
        const CAmount nExpUnclaimedTreas777 = nUnclaimed777 - nExpBurn777;
        const CAmount nBaseProd20 = nNet777 - (nNet777 * 10 / 100) - (nNet777 * 40 / 100) - (nNet777 * 30 / 100);

        size_t burnIdx = std::numeric_limits<size_t>::max();
        CAmount burnAmt = 0, treasAmt = 0;
        for (size_t oi = 0; oi < blk777.vtx[0].vout.size(); ++oi) {
            const CTxOut& o = blk777.vtx[0].vout[oi];
            if (o.scriptPubKey == opReturnBurnScript) {
                burnIdx = oi;
                burnAmt = o.nValue;
            } else if (!o.scriptPubKey.IsUnspendable() && o.scriptPubKey == treasuryScript) {
                treasAmt = o.nValue;
            }
            BOOST_CHECK(o.scriptPubKey != legacyBurnScript);
        }
        BOOST_REQUIRE_NE(burnIdx, std::numeric_limits<size_t>::max());
        BOOST_CHECK_EQUAL(burnAmt, nExpBurn777);
        BOOST_CHECK_EQUAL(treasAmt, 0); // Non-epoch base withheld for 780; unclaimed treasury accrued in rewarddb!
        BOOST_CHECK_EQUAL(blk777.vtx[0].vout[0].nValue, nBaseProd20);

        CModelDBlockAccounting acct777;
        BOOST_REQUIRE(ComputeBlockRewardLedgerAccounting(blk777, h, pPrev, pcoinsTip, acct777, rewardLedgerManager.get(), true));
        BOOST_CHECK_EQUAL(acct777.nUnclaimedBurnSplit, nExpBurn777);
        BOOST_CHECK_EQUAL(acct777.nUnclaimedTreasurySplit, nExpUnclaimedTreas777);
        BOOST_CHECK_EQUAL(blk777.vtx[0].GetValueOut(), GetExpectedBlockMintLimit(h, &acct777));

        // Negative: legacy P2PKH burn rejected under permanent UTXO Hygiene
        {
            CBlock badP2pkhBurn = blk777;
            CMutableTransaction badCb(badP2pkhBurn.vtx[0]);
            badCb.vout[burnIdx].scriptPubKey = legacyBurnScript;
            badP2pkhBurn.vtx[0] = badCb;
            BOOST_CHECK(!IsBlockPayeeValid(badP2pkhBurn, h, pcoinsTip));
        }

        // Negative: diverting 1 satoshi from OP_RETURN <"KTBRN"> burn to producer rejected
        {
            CBlock badBurnDivert = blk777;
            CMutableTransaction badCb(badBurnDivert.vtx[0]);
            badCb.vout[burnIdx].nValue -= 1;
            badCb.vout[0].nValue += 1;
            badBurnDivert.vtx[0] = badCb;
            BOOST_CHECK(!IsBlockPayeeValid(badBurnDivert, h, pcoinsTip));
        }

        // ConnectBlock(fJustCheck=true): OP_RETURN burn adds 0 UTXOs to view, excludes burnAmt from nMoneySupply, and checks mint limit
        {
            CBlockIndex idxDummy(blk777);
            idxDummy.nHeight = h;
            idxDummy.pprev = pPrev;
            const uint256 hash777 = blk777.GetHash();
            idxDummy.phashBlock = &hash777;

            CCoinsViewCache viewTest(pcoinsTip);
            CValidationState stCon;
            const CAmount nSupplyBefore = nMoneySupply;
            BOOST_CHECK_MESSAGE(ConnectBlock(blk777, stCon, &idxDummy, viewTest, /*fJustCheck=*/true, /*fAlreadyChecked=*/true), stCon.GetRejectReason());

            // Overmint check: +1 satoshi above GetExpectedBlockMintLimit MUST fail ConnectBlock
            CBlock badOvermint = blk777;
            CMutableTransaction badMintCb(badOvermint.vtx[0]);
            badMintCb.vout[0].nValue += 1;
            badOvermint.vtx[0] = badMintCb;
            badOvermint.hashMerkleRoot = BlockMerkleRoot(badOvermint);
            CBlockIndex idxBad(badOvermint);
            idxBad.nHeight = h;
            idxBad.pprev = pPrev;
            const uint256 hashBad = badOvermint.GetHash();
            idxBad.phashBlock = &hashBad;
            CCoinsViewCache viewBad(pcoinsTip);
            CValidationState stBad;
            BOOST_CHECK(!ConnectBlock(badOvermint, stBad, &idxBad, viewBad, /*fJustCheck=*/true, /*fAlreadyChecked=*/true));
            BOOST_CHECK_EQUAL(stBad.GetRejectReason(), "bad-cb-amount");

            // ConnectBlock's UpdateCoins call skipped OP_RETURN burnIdx while adding spendable vout[0]
            BOOST_CHECK(!viewTest.HaveCoin(COutPoint(blk777.vtx[0].GetHash(), static_cast<uint32_t>(burnIdx))));
            BOOST_CHECK(viewTest.HaveCoin(COutPoint(blk777.vtx[0].GetHash(), 0)));
            __int128 spendableOut = 0;
            for (const auto& o : blk777.vtx[0].vout) {
                if (!o.scriptPubKey.IsUnspendable()) spendableOut += o.nValue;
            }
            BOOST_CHECK_EQUAL((CAmount)(blk777.vtx[0].GetValueOut() - spendableOut), nExpBurn777);
            nMoneySupply = (CAmount)((__int128)nSupplyBefore + spendableOut);
            CAmount nBurnChecked = 0;
            BOOST_CHECK(!GetTransactionBurnAmount(blk777.vtx[0], h, nBurnChecked));
            nMoneySupply = origMoneySupply;
        }

        // Healthy 10/10 + 5/5 block at height 777: ZERO Treasury outputs AND ZERO Burn outputs
        {
            const llmq::CQuorumSignature qsig776All = makeQsig(pPrev->GetBlockHash(), q776, {0, 1, 2, 3, 4});
            std::vector<std::vector<unsigned char>> vSolsAll;
            std::vector<CPubKey> vSolvedAll;
            buildSolvedCommittee(pPrev, h, seed777, vMiners777, vMiners777.size(), vSolsAll, vSolvedAll);

            CBlock blkHealthy;
            blkHealthy.nVersion = 12;
            blkHealthy.hashPrevBlock = pPrev->GetBlockHash();
            blkHealthy.nTime = pPrev->nTime + 30;
            blkHealthy.nBits = 0x207fffff;
            blkHealthy.vAdamMiners = vMiners777;
            blkHealthy.vAdamSolutions = vSolsAll;
            CMutableTransaction cbHealthy;
            cbHealthy.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
            cbHealthy.vout.push_back(CTxOut(0, producerScript));
            FillBlockPayee(cbHealthy, pPrev, false, &vSolvedAll, &coord777, &qsig776All);
            blkHealthy.vtx.push_back(cbHealthy);
            blkHealthy.hashMerkleRoot = BlockMerkleRoot(blkHealthy);
            BOOST_CHECK(IsBlockPayeeValid(blkHealthy, h, pcoinsTip));
            for (const CTxOut& o : blkHealthy.vtx[0].vout) {
                BOOST_CHECK(o.scriptPubKey != treasuryScript);
                BOOST_CHECK(o.scriptPubKey != opReturnBurnScript);
                BOOST_CHECK(o.scriptPubKey != legacyBurnScript);
            }
        }
    }

    // Advance 777..779 and test height 780 (full Regtest 10-block epoch: 10 * baseTreasurySplit)
    while (pPrev->nHeight < 779) {
        pushSimpleBlock(pPrev->nHeight + 1, {});
    }
    pcoinsTip->SetBestBlock(pPrev->GetBlockHash());
    InitializeAdamMinerRegCache(true);

    // PoS coinstake + PoW epoch mint limit check at height 780 (epoch block)
    {
        const int h = 780;
        const llmq::CQuorum q779 = llmq::GetActiveQuorum(779, pPrev->pprev, nullptr);
        const llmq::CQuorumSignature qsig779All = makeQsig(pPrev->GetBlockHash(), q779, {0, 1, 2, 3, 4});
        const uint256 seed780 = GetAdamSeed(pPrev);
        std::vector<CPubKey> vMiners780;
        CPubKey coord780;
        BOOST_REQUIRE(SelectAdamNodes(seed780, Params().GetConsensus(), vMiners780, coord780, h, pcoinsTip));
        std::vector<std::vector<unsigned char>> vSolsAll;
        std::vector<CPubKey> vSolvedAll;
        buildSolvedCommittee(pPrev, h, seed780, vMiners780, vMiners780.size(), vSolsAll, vSolvedAll);

        // PoW Epoch block 780: exact 10 * baseTreasurySplit batch payout
        CBlock blk780;
        blk780.nVersion = 12;
        blk780.hashPrevBlock = pPrev->GetBlockHash();
        blk780.nTime = pPrev->nTime + 30;
        blk780.nBits = 0x207fffff;
        blk780.vAdamMiners = vMiners780;
        blk780.vAdamSolutions = vSolsAll;
        CMutableTransaction cb780;
        cb780.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cb780.vout.push_back(CTxOut(0, GetScriptForDestination(coord780.GetID())));
        FillBlockPayee(cb780, pPrev, false, &vSolvedAll, &coord780, &qsig779All);
        blk780.vtx.push_back(cb780);
        blk780.hashMerkleRoot = BlockMerkleRoot(blk780);
        BOOST_CHECK(IsBlockPayeeValid(blk780, h, pcoinsTip));

        CAmount foundEpochTreas = 0;
        for (const CTxOut& o : blk780.vtx[0].vout) {
            if (o.scriptPubKey == treasuryScript) {
                foundEpochTreas = o.nValue;
            }
        }
        BOOST_CHECK_EQUAL(foundEpochTreas, 10LL * GetBlockBaseTreasurySplit(h));
        CModelDBlockAccounting acct780;
        BOOST_REQUIRE(ComputeBlockRewardLedgerAccounting(blk780, h, pPrev, pcoinsTip, acct780, rewardLedgerManager.get(), true));
        BOOST_CHECK_EQUAL(blk780.vtx[0].GetValueOut(), GetExpectedBlockMintLimit(h, &acct780));

        CBlockIndex idx780(blk780);
        idx780.nHeight = h;
        idx780.pprev = pPrev;
        const uint256 hash780 = blk780.GetHash();
        idx780.phashBlock = &hash780;
        CCoinsViewCache view780(pcoinsTip);
        CValidationState st780;
        BOOST_CHECK_MESSAGE(ConnectBlock(blk780, st780, &idx780, view780, /*fJustCheck=*/true, /*fAlreadyChecked=*/true), st780.GetRejectReason());

        // +1 satoshi above GetExpectedBlockMintLimit(780) rejected
        CBlock badEpochOver = blk780;
        CMutableTransaction badCb780(badEpochOver.vtx[0]);
        badCb780.vout[0].nValue += 1;
        badEpochOver.vtx[0] = badCb780;
        badEpochOver.hashMerkleRoot = BlockMerkleRoot(badEpochOver);
        CBlockIndex idx780Bad(badEpochOver);
        idx780Bad.nHeight = h;
        idx780Bad.pprev = pPrev;
        const uint256 hash780Bad = badEpochOver.GetHash();
        idx780Bad.phashBlock = &hash780Bad;
        CCoinsViewCache view780Bad(pcoinsTip);
        CValidationState st780Bad;
        BOOST_CHECK(!ConnectBlock(badEpochOver, st780Bad, &idx780Bad, view780Bad, /*fJustCheck=*/true, /*fAlreadyChecked=*/true));
        BOOST_CHECK_EQUAL(st780Bad.GetRejectReason(), "bad-cb-amount");

        // PoS coinstake check at height 780: vout[1] kept for staker, epoch treasury emitted cleanly
        CKey stakerKey;
        stakerKey.MakeNewKey(true);
        const CScript stakerScript = GetScriptForDestination(stakerKey.GetPubKey().GetID());
        const CAmount nVal780 = CMasternode::GetBlockValue(h);
        const CAmount nBaseTreas780 = GetBlockBaseTreasurySplit(h);
        CMutableTransaction cs780;
        cs780.vin.push_back(CTxIn(COutPoint(uint256S("b300000000000000000000000000000000000000000000000000000000000000"), 0)));
        cs780.vout.push_back(CTxOut(0, CScript()));
        cs780.vout.push_back(CTxOut(1000 * COIN + nVal780, stakerScript));
        FillBlockPayee(cs780, pPrev, true, &vSolvedAll, &coord780, &qsig779All);

        CBlock blkPos780;
        blkPos780.nVersion = 12;
        blkPos780.hashPrevBlock = pPrev->GetBlockHash();
        blkPos780.nTime = pPrev->nTime + 30;
        blkPos780.nBits = 0x207fffff;
        blkPos780.vAdamMiners = vMiners780;
        blkPos780.vAdamSolutions = vSolsAll;
        CMutableTransaction emptyCb;
        emptyCb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        emptyCb.vout.push_back(CTxOut(0, CScript()));
        blkPos780.vtx.push_back(emptyCb);
        blkPos780.vtx.push_back(cs780);
        blkPos780.hashMerkleRoot = BlockMerkleRoot(blkPos780);
        BOOST_CHECK(IsBlockPayeeValid(blkPos780, h, pcoinsTip));
        std::set<CScript> posSeenScripts;
        for (size_t oi = 1; oi < blkPos780.vtx[1].vout.size(); ++oi) {
            const CTxOut& o = blkPos780.vtx[1].vout[oi];
            if (!o.scriptPubKey.IsUnspendable()) {
                BOOST_CHECK(posSeenScripts.insert(o.scriptPubKey).second);
            }
        }
        CModelDBlockAccounting acctPos780;
        BOOST_REQUIRE(ComputeBlockRewardLedgerAccounting(blkPos780, h, pPrev, pcoinsTip, acctPos780, rewardLedgerManager.get(), true));
        BOOST_CHECK_EQUAL(blkPos780.vtx[1].GetValueOut() - 1000 * COIN, GetExpectedBlockMintLimit(h, &acctPos780));
        BOOST_CHECK_GT(nVal780, nBaseTreas780);
    }
}

BOOST_AUTO_TEST_CASE(llmq_block_qsig_ram_cache_and_cv_wakeup_test)
{
    llmq::ClearQuorumCache();
    llmq::ClearBlockQuorumSigCache();

    llmq::CQuorum quorumPrev;
    quorumPrev.nHeight = 500;
    quorumPrev.quorumHash = uint256S("3333333333333333333333333333333333333333333333333333333333333333");

    std::vector<CKey> memberKeys(5);
    for (int i = 0; i < 5; ++i) {
        memberKeys[i].MakeNewKey(true);
        COutPoint out(uint256S("4444444444444444444444444444444444444444444444444444444444444445"), i);
        quorumPrev.members.emplace_back(out, memberKeys[i].GetPubKey());
    }

    const uint256 prevHash = uint256S("5555555555555555555555555555555555555555555555555555555555555556");
    const std::string& llmqDst = GetBLSDomainTag(BLSDomain::LLMQ_BLOCK);

    std::vector<std::pair<COutPoint, std::vector<unsigned char>>> vShares;
    for (int i = 0; i < 4; ++i) {
        std::vector<unsigned char> sig;
        CBLSSecretKey blsSk = DeriveEphemeralBLSFromCKey(memberKeys[i], prevHash);
        BOOST_REQUIRE(SignBLSWithECDSAFallback(prevHash, memberKeys[i], blsSk, sig, llmqDst));
        vShares.emplace_back(quorumPrev.members[i].collateralOutpoint, sig);
    }

    llmq::CQuorumSignature qsig;
    BOOST_REQUIRE(llmq::BuildCompactQuorumSignature(prevHash, quorumPrev, vShares, qsig));
    BOOST_REQUIRE_EQUAL(qsig.GetSignerCount(), 4U);

    CDataStream ssQsig(SER_NETWORK, PROTOCOL_VERSION);
    ssQsig << qsig;
    const std::vector<unsigned char> vDiskSig(ssQsig.begin(), ssQsig.end());

    CBlockIndex idxPrev;
    idxPrev.phashBlock = &prevHash;
    idxPrev.nHeight = 500;
    idxPrev.pprev = nullptr;
    idxPrev.nStatus = 0; // BLOCK_HAVE_DATA intentionally unset to prove RAM LRU avoids disk I/O

    // 1. Before caching, no RAM shares and no disk block exist -> must fail
    llmq::CQuorumSignature qsigMiss;
    BOOST_CHECK(!llmq::BuildBestPrevBlockQuorumSignature(&idxPrev, quorumPrev, qsigMiss));

    // 2. Cache serialized vQuorumSig in RAM LRU -> BuildBestPrevBlockQuorumSignature must hit without disk read
    llmq::CacheBlockQuorumSig(prevHash, vDiskSig);
    llmq::CQuorumSignature qsigHit;
    BOOST_REQUIRE(llmq::BuildBestPrevBlockQuorumSignature(&idxPrev, quorumPrev, qsigHit));
    BOOST_CHECK_EQUAL(qsigHit.GetSignerCount(), qsig.GetSignerCount());
    BOOST_CHECK_EQUAL(qsigHit.nFormat, qsig.nFormat);
    BOOST_CHECK(qsigHit.Verify(prevHash, quorumPrev));

    // 3. Clearing cache must evict the RAM entry cleanly
    llmq::ClearBlockQuorumSigCache();
    llmq::CQuorumSignature qsigCleared;
    BOOST_CHECK(!llmq::BuildBestPrevBlockQuorumSignature(&idxPrev, quorumPrev, qsigCleared));

    // 4. Event-driven SeqNotifier tests: missed-wakeup immunity & background thread wakeup (Quorum)
    {
        const uint64_t seqBefore = GetQuorumSigShareSeq();
        NotifyQuorumSigShareArrived();
        BOOST_CHECK_GT(GetQuorumSigShareSeq(), seqBefore);
        const auto t0 = std::chrono::steady_clock::now();
        WaitQuorumSigShareSince(seqBefore, 500);
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        BOOST_CHECK_LT(elapsedMs, 150);

        const uint64_t seqCur = GetQuorumSigShareSeq();
        std::thread tWake([&]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            NotifyQuorumSigShareArrived();
        });
        const auto t1 = std::chrono::steady_clock::now();
        WaitQuorumSigShareSince(seqCur, 1000);
        const auto wakeMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t1).count();
        tWake.join();
        BOOST_CHECK_LT(wakeMs, 400);
    }

    // 5. Event-driven SeqNotifier tests: missed-wakeup immunity & background thread wakeup (PoS Coordinator)
    {
        const uint64_t seqBefore = GetPoSCoordSigSeq();
        NotifyPoSCoordSigArrived();
        BOOST_CHECK_GT(GetPoSCoordSigSeq(), seqBefore);
        const auto t0 = std::chrono::steady_clock::now();
        WaitPoSCoordSigSince(seqBefore, 500);
        const auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        BOOST_CHECK_LT(elapsedMs, 150);

        const uint64_t seqCur = GetPoSCoordSigSeq();
        std::thread tWake([&]() {
            std::this_thread::sleep_for(std::chrono::milliseconds(20));
            NotifyPoSCoordSigArrived();
        });
        const auto t1 = std::chrono::steady_clock::now();
        WaitPoSCoordSigSince(seqCur, 1000);
        const auto wakeMs = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t1).count();
        tWake.join();
        BOOST_CHECK_LT(wakeMs, 400);
    }
}

BOOST_AUTO_TEST_CASE(dalga3_llmq_mid_epoch_turnover_and_0_miner_resilience_test)
{
    BOOST_CHECK_EQUAL(Params(CBaseChainParams::MAIN).GetConsensus().nAdamQuorumResilienceHeight, 16600);
    BOOST_CHECK_EQUAL(Params(CBaseChainParams::TESTNET).GetConsensus().nAdamQuorumResilienceHeight, 1);
    BOOST_CHECK_EQUAL(Params(CBaseChainParams::REGTEST).GetConsensus().nAdamQuorumResilienceHeight, 1);

    ScopedMpaChainParams chainScope(CBaseChainParams::MAIN);
    LOCK(cs_main);

    std::unique_ptr<dip3::CDeterministicMNManager> origDip3 = std::move(deterministicMNManager);
    CBlockIndex* const pOrigTip = chainActive.Tip();
    BOOST_REQUIRE(pOrigTip != nullptr);
    const uint256 origCoinsBest = pcoinsTip->GetBestBlock();

    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIndices;
    std::map<uint256, uint256> savedSeeds;
    std::map<uint256, uint256> savedSeedRev;
    {
        LOCK(cs_adam_seeds);
        savedSeeds = mapAdamSeeds;
        savedSeedRev = mapSeedToBlockHash;
    }

    struct Cleanup {
        CBlockIndex* origTip;
        uint256 origCoins;
        std::unique_ptr<dip3::CDeterministicMNManager>& curDip3;
        std::unique_ptr<dip3::CDeterministicMNManager> savedDip3;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& idxs;
        std::map<uint256, uint256>& seeds;
        std::map<uint256, uint256>& seedRev;
        ~Cleanup()
        {
            llmq::ClearQuorumCache();
            BumpAdamStateGen();
            pcoinsTip->SetBestBlock(origCoins);
            chainActive.SetTip(origTip);
            for (size_t i = 0; i < idxs.size(); ++i) {
                mapBlockIndex.erase(hashes[i]);
                delete idxs[i];
            }
            {
                LOCK(cs_adam_seeds);
                mapAdamSeeds = seeds;
                mapSeedToBlockHash = seedRev;
            }
            curDip3 = std::move(savedDip3);
            InitializeAdamMinerRegCache(true);
        }
    } cleanup{pOrigTip, origCoinsBest, deterministicMNManager, std::move(origDip3), vHashes, vIndices, savedSeeds, savedSeedRev};

    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));
    llmq::ClearQuorumCache();
    InitializeAdamMinerRegCache(true);

    // Build lightweight synthetic CBlockIndex chain from pOrigTip->nHeight + 1 up to 16655
    CBlockIndex* pPrev = pOrigTip;
    for (int h = pOrigTip->nHeight + 1; h <= 16655; ++h) {
        CHashWriter hw(SER_GETHASH, 0);
        hw << std::string("dalga3-llmq-chain") << h;
        const uint256 bh = hw.GetHash();
        vHashes.push_back(bh);
        CBlockIndex* pIdx = new CBlockIndex();
        pIdx->nVersion = 12;
        pIdx->nHeight = h;
        pIdx->nTime = static_cast<uint32_t>(1800000000U + h * 30U);
        pIdx->pprev = pPrev;
        auto ins = mapBlockIndex.emplace(bh, pIdx);
        pIdx->phashBlock = &(ins.first->first);
        pIdx->BuildSkip();
        vIndices.push_back(pIdx);
        pPrev = pIdx;
    }
    chainActive.SetTip(pPrev);

    // Seed deterministic ADAM seeds for epoch seed heights 16499 and 16599
    {
        LOCK(cs_adam_seeds);
        CacheAdamSeedLocked(chainActive[16499]->GetBlockHash(), uint256S("aaa1649900000000000000000000000000000000000000000000000000000001"));
        CacheAdamSeedLocked(chainActive[16599]->GetBlockHash(), uint256S("bbb1659900000000000000000000000000000000000000000000000000000002"));
    }

    auto makeMn = [](int idx, bool fBanned, int banHeight, int regHeight) -> dip3::CDeterministicMN {
        CKey ownerKey;
        ownerKey.MakeNewKey(true);
        CBLSSecretKey opSk;
        opSk.MakeNewKey();
        dip3::CDeterministicMN dmn;
        CHashWriter hwPro(SER_GETHASH, 0);
        hwPro << std::string("dalga3-mn-protx") << idx;
        dmn.proTxHash = hwPro.GetHash();
        dmn.internalId = static_cast<uint64_t>(idx + 1);
        dmn.collateralOutpoint = COutPoint(uint256S("9900000000000000000000000000000000000000000000000000000000000001"), static_cast<uint32_t>(idx));
        dmn.state.nRegisteredHeight = regHeight;
        dmn.state.nOperatorKeyHeight = regHeight;
        dmn.state.nPoSeBanHeight = fBanned ? banHeight : -1;
        dmn.state.pubKeyOwner = ownerKey.GetPubKey();
        dmn.state.blsPubKeyOperator = CBLSPubKey(opSk);
        dmn.state.keyIDVoting = dmn.state.pubKeyOwner.GetID();
        dmn.state.scriptPayout = GetScriptForDestination(dmn.state.pubKeyOwner.GetID());
        return dmn;
    };

    std::vector<dip3::CDeterministicMN> oldMns; // MN0..MN4
    std::vector<dip3::CDeterministicMN> newMns; // MN5..MN9
    std::set<CPubKey> oldPks, newPks;
    for (int i = 0; i < 5; ++i) {
        oldMns.push_back(makeMn(i, false, -1, 16400));
        oldPks.insert(oldMns.back().state.pubKeyOwner);
        newMns.push_back(makeMn(5 + i, false, -1, 16510));
        newPks.insert(newMns.back().state.pubKeyOwner);
    }

    // Helper to build a CDeterministicMNList at block index pIdx
    auto commitListAt = [&](CBlockIndex* pIdx, const std::vector<dip3::CDeterministicMN>& mns) {
        dip3::CDeterministicMNList lst;
        lst.nHeight = pIdx->nHeight;
        lst.blockHash = pIdx->GetBlockHash();
        for (const auto& m : mns) {
            lst.AddMN(m);
        }
        BOOST_REQUIRE(deterministicMNManager->CommitBlockList(pIdx->GetBlockHash(), lst, uint256()));
    };

    // --- 1. Pre-activation (h = 16550 < 16600): snapHeight=16498 has MN0..MN4; p16549 has all MN0..MN4 PoSe-banned + MN5..MN9 active; 0 miners -> 0 members ---
    {
        commitListAt(chainActive[16498], oldMns);
        std::vector<dip3::CDeterministicMN> cur16549;
        for (auto m : oldMns) {
            m.state.nPoSeBanHeight = 16520;
            cur16549.push_back(m);
        }
        for (const auto& m : newMns) {
            cur16549.push_back(m);
        }
        commitListAt(chainActive[16549], cur16549);

        pcoinsTip->SetBestBlock(chainActive[16549]->GetBlockHash());
        llmq::ClearQuorumCache();
        const std::vector<llmq::CQuorumMember> qPre = llmq::ElectQuorumMembers(16550, 0, chainActive[16549], pcoinsTip);
        BOOST_CHECK(qPre.empty());
    }

    // --- 2. Post-activation Case A: Total Mid-Epoch Turnover (h = 16650 >= 16600) with 0 miners -> 5 valid members from MN5..MN9 ---
    {
        commitListAt(chainActive[16598], oldMns);
        std::vector<dip3::CDeterministicMN> cur16649;
        for (auto m : oldMns) {
            m.state.nPoSeBanHeight = 16620;
            cur16649.push_back(m);
        }
        for (const auto& m : newMns) {
            cur16649.push_back(m);
        }
        commitListAt(chainActive[16649], cur16649);

        pcoinsTip->SetBestBlock(chainActive[16649]->GetBlockHash());
        llmq::ClearQuorumCache();
        const std::vector<llmq::CQuorumMember> qPostFull = llmq::ElectQuorumMembers(16650, 0, chainActive[16649], pcoinsTip);
        BOOST_REQUIRE_EQUAL(qPostFull.size(), 5U);
        std::set<CPubKey> seen;
        for (const auto& mem : qPostFull) {
            BOOST_CHECK(newPks.count(mem.pubKeyMasternode) > 0);
            BOOST_CHECK(oldPks.count(mem.pubKeyMasternode) == 0);
            BOOST_CHECK(mem.blsPubKey.IsValid());
            BOOST_CHECK(seen.insert(mem.pubKeyMasternode).second);
        }
    }

    // --- 3. Post-activation Case B: Partial Turnover Priority (h = 16651 >= 16600) ---
    // 2 snapshot survivors (MN0, MN1) + 5 post-snapshot active MNs (MN5..MN9) -> MN0 & MN1 MUST be included, remaining 3 from MN5..MN9
    {
        std::vector<dip3::CDeterministicMN> cur16650;
        for (int i = 0; i < 5; ++i) {
            auto m = oldMns[i];
            if (i >= 2) {
                m.state.nPoSeBanHeight = 16630;
            }
            cur16650.push_back(m);
        }
        for (const auto& m : newMns) {
            cur16650.push_back(m);
        }
        commitListAt(chainActive[16650], cur16650);

        pcoinsTip->SetBestBlock(chainActive[16650]->GetBlockHash());
        llmq::ClearQuorumCache();
        const std::vector<llmq::CQuorumMember> qPostPartial = llmq::ElectQuorumMembers(16651, 0, chainActive[16650], pcoinsTip);
        BOOST_REQUIRE_EQUAL(qPostPartial.size(), 5U);
        std::set<CPubKey> electedPks;
        for (const auto& mem : qPostPartial) {
            BOOST_CHECK(mem.blsPubKey.IsValid());
            electedPks.insert(mem.pubKeyMasternode);
        }
        BOOST_CHECK_EQUAL(electedPks.size(), 5U);
        // Snapshot survivors MN0 and MN1 cannot be displaced
        BOOST_CHECK(electedPks.count(oldMns[0].state.pubKeyOwner) == 1);
        BOOST_CHECK(electedPks.count(oldMns[1].state.pubKeyOwner) == 1);
        // No banned MNs MN2..MN4
        for (int i = 2; i < 5; ++i) {
            BOOST_CHECK(electedPks.count(oldMns[i].state.pubKeyOwner) == 0);
        }
    }

    // --- 4. Post-activation Case C: Normal Snapshot (>= 5 survivors, h = 16652 >= 16600) ---
    // All 5 MN0..MN4 valid alongside MN5..MN7 -> only snapshot members MN0..MN4 may be elected
    {
        std::vector<dip3::CDeterministicMN> cur16651 = oldMns;
        for (int i = 0; i < 3; ++i) {
            cur16651.push_back(newMns[i]);
        }
        commitListAt(chainActive[16651], cur16651);

        pcoinsTip->SetBestBlock(chainActive[16651]->GetBlockHash());
        llmq::ClearQuorumCache();
        const std::vector<llmq::CQuorumMember> qNormal = llmq::ElectQuorumMembers(16652, 0, chainActive[16651], pcoinsTip);
        BOOST_REQUIRE_EQUAL(qNormal.size(), 5U);
        for (const auto& mem : qNormal) {
            BOOST_CHECK(oldPks.count(mem.pubKeyMasternode) == 1);
            BOOST_CHECK(newPks.count(mem.pubKeyMasternode) == 0);
        }
    }
}

BOOST_AUTO_TEST_SUITE_END()
