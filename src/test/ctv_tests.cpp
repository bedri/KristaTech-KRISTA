// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "amount.h"
#include "chain.h"
#include "chainparams.h"
#include "core_io.h"
#include "crypto/common.h"
#include "crypto/sha256.h"
#include "key.h"
#include "main.h"
#include "policy/policy.h"
#include "primitives/transaction.h"
#include "pubkey.h"
#include "script/interpreter.h"
#include "script/script.h"
#include "script/script_error.h"
#include "script/standard.h"
#include "streams.h"
#include "test/test_kristatech.h"

#include <boost/test/unit_test.hpp>
#include <algorithm>
#include <array>
#include <cstring>
#include <vector>

namespace {

uint256 ManualBip119Hash(const CTransaction& tx, unsigned int nIn)
{
    CSHA256 sha;
    unsigned char buf4[4];
    unsigned char buf8[8];

    WriteLE32(buf4, static_cast<uint32_t>(tx.nVersion));
    sha.Write(buf4, 4);

    WriteLE32(buf4, tx.nLockTime);
    sha.Write(buf4, 4);

    bool hasScriptSigs = false;
    for (const auto& vin : tx.vin) {
        if (!vin.scriptSig.empty()) {
            hasScriptSigs = true;
            break;
        }
    }
    if (hasScriptSigs) {
        CSHA256 shaSigs;
        for (const auto& vin : tx.vin) {
            CDataStream ds(SER_NETWORK, PROTOCOL_VERSION);
            ds << static_cast<const CScriptBase&>(vin.scriptSig);
            if (!ds.empty()) {
                shaSigs.Write(reinterpret_cast<const unsigned char*>(&ds[0]), ds.size());
            }
        }
        unsigned char sigsHash[32];
        shaSigs.Finalize(sigsHash);
        sha.Write(sigsHash, 32);
    }

    WriteLE32(buf4, static_cast<uint32_t>(tx.vin.size()));
    sha.Write(buf4, 4);

    {
        CSHA256 shaSeq;
        for (const auto& vin : tx.vin) {
            WriteLE32(buf4, vin.nSequence);
            shaSeq.Write(buf4, 4);
        }
        unsigned char seqHash[32];
        shaSeq.Finalize(seqHash);
        sha.Write(seqHash, 32);
    }

    WriteLE32(buf4, static_cast<uint32_t>(tx.vout.size()));
    sha.Write(buf4, 4);

    {
        CSHA256 shaOut;
        for (const auto& vout : tx.vout) {
            WriteLE64(buf8, static_cast<uint64_t>(vout.nValue));
            shaOut.Write(buf8, 8);
            CDataStream ds(SER_NETWORK, PROTOCOL_VERSION);
            ds << static_cast<const CScriptBase&>(vout.scriptPubKey);
            if (!ds.empty()) {
                shaOut.Write(reinterpret_cast<const unsigned char*>(&ds[0]), ds.size());
            }
        }
        unsigned char outHash[32];
        shaOut.Finalize(outHash);
        sha.Write(outHash, 32);
    }

    WriteLE32(buf4, nIn);
    sha.Write(buf4, 4);

    unsigned char finalHash[32];
    sha.Finalize(finalHash);
    return uint256(std::vector<unsigned char>(finalHash, finalHash + 32));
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

BOOST_FIXTURE_TEST_SUITE(ctv_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(ctv_hash_preimage_and_invariants)
{
    // 1. SegWit / Taproot style transaction with all empty scriptSigs (scriptSigs hash omitted)
    CMutableTransaction mtx;
    mtx.nVersion = 2;
    mtx.nLockTime = 0;
    mtx.vin.emplace_back(COutPoint(uint256S("1111111111111111111111111111111111111111111111111111111111111111"), 0), CScript(), 43200);
    mtx.vin.emplace_back(COutPoint(uint256S("2222222222222222222222222222222222222222222222222222222222222222"), 1), CScript(), static_cast<uint32_t>(CTxIn::SEQUENCE_FINAL));
    mtx.vout.emplace_back(1680 * COIN, CScript() << OP_TRUE);
    mtx.vout.emplace_back(2519 * COIN, CScript() << OP_1 << std::vector<unsigned char>(32, 0x42));

    const CTransaction txBase(mtx);
    const PrecomputedTransactionData cacheBase(txBase);
    BOOST_CHECK(!cacheBase.m_has_scriptsigs);

    const uint256 h0 = DefaultCheckTemplateVerifyHash(txBase, 0, nullptr);
    const uint256 h0Cached = DefaultCheckTemplateVerifyHash(txBase, 0, &cacheBase);
    BOOST_CHECK(h0 == h0Cached);
    BOOST_CHECK(h0 == ManualBip119Hash(txBase, 0));

    const uint256 h1 = DefaultCheckTemplateVerifyHash(txBase, 1, &cacheBase);
    BOOST_CHECK(h1 == ManualBip119Hash(txBase, 1));
    BOOST_CHECK(h0 != h1); // input index sensitivity

    // Invariance to prevout and scriptWitness (critical for non-circular template commitments)
    CMutableTransaction mtxWit(mtx);
    mtxWit.vin[0].prevout = COutPoint(uint256S("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa"), 7);
    mtxWit.vin[0].scriptWitness.stack = {std::vector<unsigned char>(64, 0xaa)};
    const CTransaction txWit(mtxWit);
    const PrecomputedTransactionData cacheWit(txWit);
    BOOST_CHECK(DefaultCheckTemplateVerifyHash(txWit, 0, &cacheWit) == h0);

    // Sensitivity to every committed field:
    {
        CMutableTransaction m(mtx);
        m.nVersion = 1;
        BOOST_CHECK(DefaultCheckTemplateVerifyHash(CTransaction(m), 0) != h0);
    }
    {
        CMutableTransaction m(mtx);
        m.nLockTime = 500;
        BOOST_CHECK(DefaultCheckTemplateVerifyHash(CTransaction(m), 0) != h0);
    }
    {
        CMutableTransaction m(mtx);
        m.vin[1].nSequence = 100;
        BOOST_CHECK(DefaultCheckTemplateVerifyHash(CTransaction(m), 0) != h0);
    }
    {
        CMutableTransaction m(mtx);
        m.vout[0].nValue -= 1;
        BOOST_CHECK(DefaultCheckTemplateVerifyHash(CTransaction(m), 0) != h0);
    }
    {
        CMutableTransaction m(mtx);
        m.vout[1].scriptPubKey = CScript() << OP_1 << std::vector<unsigned char>(32, 0x43);
        BOOST_CHECK(DefaultCheckTemplateVerifyHash(CTransaction(m), 0) != h0);
    }
    {
        CMutableTransaction m(mtx);
        m.vin.emplace_back(COutPoint(uint256S("33"), 0), CScript(), static_cast<uint32_t>(CTxIn::SEQUENCE_FINAL));
        BOOST_CHECK(DefaultCheckTemplateVerifyHash(CTransaction(m), 0) != h0);
    }
    {
        CMutableTransaction m(mtx);
        m.vout.emplace_back(1000, CScript() << OP_TRUE);
        BOOST_CHECK(DefaultCheckTemplateVerifyHash(CTransaction(m), 0) != h0);
    }

    // 2. Non-empty scriptSig on any input triggers conditional scriptSigs SHA256 commitment
    CMutableTransaction mtxSig(mtx);
    mtxSig.vin[1].scriptSig = CScript() << std::vector<unsigned char>{0x01, 0x02, 0x03};
    const CTransaction txSig(mtxSig);
    const PrecomputedTransactionData cacheSig(txSig);
    BOOST_CHECK(cacheSig.m_has_scriptsigs);
    const uint256 hSig = DefaultCheckTemplateVerifyHash(txSig, 0, &cacheSig);
    BOOST_CHECK(hSig == DefaultCheckTemplateVerifyHash(txSig, 0, nullptr));
    BOOST_CHECK(hSig == ManualBip119Hash(txSig, 0));
    BOOST_CHECK(hSig != h0);
}

BOOST_AUTO_TEST_CASE(ctv_eval_semantics_and_upgrade_hook)
{
    CMutableTransaction mtxCredit;
    mtxCredit.nVersion = 2;
    mtxCredit.vin.resize(1);
    mtxCredit.vout.resize(1);
    mtxCredit.vout[0].nValue = 10 * COIN;

    CMutableTransaction mtxSpend;
    mtxSpend.nVersion = 2;
    mtxSpend.vin.emplace_back(COutPoint(mtxCredit.GetHash(), 0), CScript(), static_cast<uint32_t>(CTxIn::SEQUENCE_FINAL));
    mtxSpend.vout.emplace_back(9 * COIN, CScript() << OP_TRUE);
    const CTransaction txSpend(mtxSpend);
    const PrecomputedTransactionData cache(txSpend);
    const uint256 expectedHash = DefaultCheckTemplateVerifyHash(txSpend, 0, &cache);
    const std::vector<unsigned char> expectedBytes(expectedHash.begin(), expectedHash.end());

    // 1. Flag OFF: behaves as NOP (passes without DISCOURAGE_UPGRADABLE_NOPS; fails with it)
    {
        CScript spk = CScript() << OP_CHECKTEMPLATEVERIFY << OP_TRUE;
        ScriptError err = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK(VerifyScript(CScript(), spk, nullptr, SCRIPT_VERIFY_NONE,
                                 TransactionSignatureChecker(&txSpend, 0, 10 * COIN, cache), &err));
        BOOST_CHECK(!VerifyScript(CScript(), spk, nullptr, SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS,
                                  TransactionSignatureChecker(&txSpend, 0, 10 * COIN, cache), &err));
        BOOST_CHECK_EQUAL(err, SCRIPT_ERR_DISCOURAGE_UPGRADABLE_NOPS);
    }

    // 2. Flag ON + empty stack -> SCRIPT_ERR_INVALID_STACK_OPERATION
    {
        CScript spk = CScript() << OP_CHECKTEMPLATEVERIFY << OP_TRUE;
        ScriptError err = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK(!VerifyScript(CScript(), spk, nullptr, SCRIPT_VERIFY_CHECKTEMPLATEVERIFY,
                                  TransactionSignatureChecker(&txSpend, 0, 10 * COIN, cache), &err));
        BOOST_CHECK_EQUAL(err, SCRIPT_ERR_INVALID_STACK_OPERATION);
    }

    // 3. Flag ON + non-32-byte stack top (0B, 31B, 33B) -> upgrade hook NOP unless DISCOURAGE_UPGRADABLE_NOPS
    for (size_t badLen : {size_t{0}, size_t{31}, size_t{33}}) {
        std::vector<unsigned char> item(badLen, 0x55);
        CScript spk = CScript() << item << OP_CHECKTEMPLATEVERIFY << OP_DROP << OP_TRUE;
        ScriptError err = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK(VerifyScript(CScript(), spk, nullptr, SCRIPT_VERIFY_CHECKTEMPLATEVERIFY | SCRIPT_VERIFY_CLEANSTACK,
                                 TransactionSignatureChecker(&txSpend, 0, 10 * COIN, cache), &err));
        BOOST_CHECK(!VerifyScript(CScript(), spk, nullptr,
                                  SCRIPT_VERIFY_CHECKTEMPLATEVERIFY | SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS,
                                  TransactionSignatureChecker(&txSpend, 0, 10 * COIN, cache), &err));
        BOOST_CHECK_EQUAL(err, SCRIPT_ERR_DISCOURAGE_UPGRADABLE_NOPS);
    }

    // 4. Flag ON + 32-byte mismatch -> SCRIPT_ERR_TEMPLATE_MISMATCH
    {
        std::vector<unsigned char> wrongHash = expectedBytes;
        wrongHash[31] ^= 0x01;
        CScript spk = CScript() << wrongHash << OP_CHECKTEMPLATEVERIFY << OP_DROP << OP_TRUE;
        ScriptError err = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK(!VerifyScript(CScript(), spk, nullptr, STANDARD_SCRIPT_VERIFY_FLAGS,
                                  TransactionSignatureChecker(&txSpend, 0, 10 * COIN, cache), &err));
        BOOST_CHECK_EQUAL(err, SCRIPT_ERR_TEMPLATE_MISMATCH);
    }

    // 5. Flag ON + 32-byte match leaves hash on stack (verified via OP_EQUAL)
    {
        CScript spk = CScript() << expectedBytes << OP_CHECKTEMPLATEVERIFY << expectedBytes << OP_EQUAL;
        ScriptError err = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK_MESSAGE(VerifyScript(CScript(), spk, nullptr, STANDARD_SCRIPT_VERIFY_FLAGS,
                                         TransactionSignatureChecker(&txSpend, 0, 10 * COIN, cache), &err),
                            ScriptErrorString(err));
    }

    // 6. BaseSignatureChecker fails closed on 32-byte CTV check
    {
        std::vector<std::vector<unsigned char>> stack{expectedBytes};
        CScript script = CScript() << OP_CHECKTEMPLATEVERIFY;
        ScriptError err = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK(!EvalScript(stack, script, SCRIPT_VERIFY_CHECKTEMPLATEVERIFY, BaseSignatureChecker(), SIGVERSION_BASE, &err));
        BOOST_CHECK_EQUAL(err, SCRIPT_ERR_TEMPLATE_MISMATCH);
    }
}

BOOST_AUTO_TEST_CASE(ctv_tapscript_shared_mn_refund_vault)
{
    ECCVerifyHandle verifyHandle;

    // 3 co-owners sharing 4,200 KRISTA collateral (4000 / 3500 / 2500 bps), DEFAULT_CTV_REFUND_FEE = 100,000 sat
    constexpr CAmount COLLATERAL = 4200 * COIN;
    constexpr CAmount REFUND_FEE = 100000;
    constexpr CAmount NET_PRINCIPAL = COLLATERAL - REFUND_FEE;
    const std::array<uint16_t, 3> shares = {4000, 3500, 2500};

    std::array<CKey, 3> ownerKeys;
    std::array<CXOnlyPubKey, 3> ownerXOnly;
    std::array<CScript, 3> refundScripts;
    for (size_t i = 0; i < 3; ++i) {
        ownerKeys[i].MakeNewKey(true);
        ownerXOnly[i] = CXOnlyPubKey(ownerKeys[i].GetPubKey());
        BOOST_REQUIRE(ownerXOnly[i].IsFullyValid());
        refundScripts[i] = GetScriptForDestination(WitnessV1Taproot(ownerXOnly[i]));
    }

    std::array<CAmount, 3> refundAmts{};
    CAmount sumRefund = 0;
    for (size_t i = 0; i < 3; ++i) {
        refundAmts[i] = static_cast<CAmount>((static_cast<unsigned __int128>(NET_PRINCIPAL) * shares[i]) / 10000);
        sumRefund += refundAmts[i];
    }
    refundAmts[0] += (NET_PRINCIPAL - sumRefund);
    BOOST_REQUIRE_EQUAL(refundAmts[0] + refundAmts[1] + refundAmts[2], NET_PRINCIPAL);

    // Test both block-based CSV (43,200 blocks = 15 days) and BIP-68 time-based CSV (0x004013C7 = ~30 days)
    for (uint32_t csvLock : {uint32_t{43200}, uint32_t{0x004013C7}}) {
        CMutableTransaction txRefund;
        txRefund.nVersion = 2;
        txRefund.nLockTime = 0;
        txRefund.vin.emplace_back(COutPoint(GetRandHash(), 0), CScript(), csvLock);
        for (size_t i = 0; i < 3; ++i) {
            txRefund.vout.emplace_back(refundAmts[i], refundScripts[i]);
        }
        const uint256 ctvRefundHash = DefaultCheckTemplateVerifyHash(CTransaction(txRefund), 0);
        const std::vector<unsigned char> ctvHashBytes(ctvRefundHash.begin(), ctvRefundHash.end());

        // Leaf 0: <csvLock> OP_CSV OP_DROP <H_ctv_refund> OP_CTV OP_DROP <pk1> OP_CHECKSIG <pk2> OP_CHECKSIGADD <pk3> OP_CHECKSIGADD OP_1 OP_GREATERTHANOREQUAL
        CScript leaf0;
        leaf0 << CScriptNum(static_cast<int64_t>(csvLock)) << OP_CHECKSEQUENCEVERIFY << OP_DROP
              << ctvHashBytes << OP_CHECKTEMPLATEVERIFY << OP_DROP
              << std::vector<unsigned char>(ownerXOnly[0].begin(), ownerXOnly[0].end()) << OP_CHECKSIG
              << std::vector<unsigned char>(ownerXOnly[1].begin(), ownerXOnly[1].end()) << OP_CHECKSIGADD
              << std::vector<unsigned char>(ownerXOnly[2].begin(), ownerXOnly[2].end()) << OP_CHECKSIGADD
              << OP_1 << OP_GREATERTHANOREQUAL;
        const std::vector<unsigned char> leaf0Bytes(leaf0.begin(), leaf0.end());
        const uint256 leafHash = ComputeTapLeafHash0xc0(leaf0);

        CKey internalKey;
        internalKey.MakeNewKey(true);
        const CXOnlyPubKey P(internalKey.GetPubKey());
        bool parity = false;
        const CPubKey Q = P.CreateTapTweak(&leafHash, &parity);
        BOOST_REQUIRE(Q.IsValid());
        const CScript tapSpk = GetScriptForDestination(WitnessV1Taproot(CXOnlyPubKey(Q)));
        std::vector<unsigned char> controlBlock(33);
        controlBlock[0] = 0xc0 | (parity ? 1 : 0);
        std::memcpy(controlBlock.data() + 1, P.begin(), 32);

        auto signRefundForOwner = [&](const CMutableTransaction& mtxToSign, size_t ownerIdx, std::vector<unsigned char>& sigOut) {
            const CTransaction txConst(mtxToSign);
            PrecomputedTransactionData precom(txConst);
            precom.Init(txConst, {CTxOut(COLLATERAL, tapSpk)});
            uint256 sighash;
            BOOST_REQUIRE(ComputeTaprootSighash(txConst, 0, SIGHASH_DEFAULT, SIGVERSION_TAPSCRIPT, precom, sighash, &leafHash));
            BOOST_REQUIRE(ownerKeys[ownerIdx].SignSchnorr(sighash, sigOut));
            BOOST_REQUIRE_EQUAL(sigOut.size(), 64U);
        };

        auto runSpend = [&](const CMutableTransaction& mtxIn, const std::vector<std::vector<unsigned char>>& stack, ScriptError& errOut) -> bool {
            CMutableTransaction mtx(mtxIn);
            mtx.vin[0].scriptWitness.stack = stack;
            const CTransaction txConst(mtx);
            PrecomputedTransactionData precom(txConst);
            precom.Init(txConst, {CTxOut(COLLATERAL, tapSpk)});
            return VerifyScript(txConst.vin[0].scriptSig, tapSpk, &txConst.vin[0].scriptWitness,
                                STANDARD_SCRIPT_VERIFY_FLAGS,
                                TransactionSignatureChecker(&txConst, 0, COLLATERAL, precom), &errOut);
        };

        // A. Valid unilateral 1-of-3 exit (owner 1 only: witness [sig3='', sig2=sig1, sig1='', leaf0, control])
        {
            std::vector<unsigned char> sigOwner1;
            signRefundForOwner(txRefund, 1, sigOwner1);
            ScriptError err = SCRIPT_ERR_UNKNOWN_ERROR;
            const std::vector<std::vector<unsigned char>> stack{
                {}, sigOwner1, {}, leaf0Bytes, controlBlock
            };
            BOOST_CHECK_MESSAGE(runSpend(txRefund, stack, err), ScriptErrorString(err));
        }

        // B. Premature exit (nSequence = csvLock - 1) -> SCRIPT_ERR_UNSATISFIED_LOCKTIME
        {
            CMutableTransaction txEarly(txRefund);
            txEarly.vin[0].nSequence = csvLock - 1;
            std::vector<unsigned char> sigOwner0;
            signRefundForOwner(txEarly, 0, sigOwner0);
            ScriptError err = SCRIPT_ERR_UNKNOWN_ERROR;
            BOOST_CHECK(!runSpend(txEarly, {{}, {}, sigOwner0, leaf0Bytes, controlBlock}, err));
            BOOST_CHECK_EQUAL(err, SCRIPT_ERR_UNSATISFIED_LOCKTIME);
        }

        // C. Tampered output amount by 1 satoshi -> SCRIPT_ERR_TEMPLATE_MISMATCH
        {
            CMutableTransaction txSteal(txRefund);
            txSteal.vout[0].nValue += 1;
            txSteal.vout[2].nValue -= 1;
            std::vector<unsigned char> sigOwner0;
            signRefundForOwner(txSteal, 0, sigOwner0);
            ScriptError err = SCRIPT_ERR_UNKNOWN_ERROR;
            BOOST_CHECK(!runSpend(txSteal, {{}, {}, sigOwner0, leaf0Bytes, controlBlock}, err));
            BOOST_CHECK_EQUAL(err, SCRIPT_ERR_TEMPLATE_MISMATCH);
        }

        // D. Tampered destination scriptPubKey -> SCRIPT_ERR_TEMPLATE_MISMATCH
        {
            CMutableTransaction txDivert(txRefund);
            txDivert.vout[1].scriptPubKey = refundScripts[0];
            std::vector<unsigned char> sigOwner0;
            signRefundForOwner(txDivert, 0, sigOwner0);
            ScriptError err = SCRIPT_ERR_UNKNOWN_ERROR;
            BOOST_CHECK(!runSpend(txDivert, {{}, {}, sigOwner0, leaf0Bytes, controlBlock}, err));
            BOOST_CHECK_EQUAL(err, SCRIPT_ERR_TEMPLATE_MISMATCH);
        }

        // E. Extra output added -> SCRIPT_ERR_TEMPLATE_MISMATCH
        {
            CMutableTransaction txExtra(txRefund);
            txExtra.vout.emplace_back(1000, refundScripts[0]);
            std::vector<unsigned char> sigOwner0;
            signRefundForOwner(txExtra, 0, sigOwner0);
            ScriptError err = SCRIPT_ERR_UNKNOWN_ERROR;
            BOOST_CHECK(!runSpend(txExtra, {{}, {}, sigOwner0, leaf0Bytes, controlBlock}, err));
            BOOST_CHECK_EQUAL(err, SCRIPT_ERR_TEMPLATE_MISMATCH);
        }

        // F. Outsider 0-of-3 trigger (all empty signatures) -> SCRIPT_ERR_EVAL_FALSE
        {
            ScriptError err = SCRIPT_ERR_UNKNOWN_ERROR;
            BOOST_CHECK(!runSpend(txRefund, {{}, {}, {}, leaf0Bytes, controlBlock}, err));
            BOOST_CHECK_EQUAL(err, SCRIPT_ERR_EVAL_FALSE);
        }

        // G. Invalid non-empty Schnorr signature -> SCRIPT_ERR_SCHNORR_SIG
        {
            std::vector<unsigned char> badSig;
            signRefundForOwner(txRefund, 2, badSig);
            badSig[0] ^= 0xff;
            ScriptError err = SCRIPT_ERR_UNKNOWN_ERROR;
            BOOST_CHECK(!runSpend(txRefund, {badSig, {}, {}, leaf0Bytes, controlBlock}, err));
            BOOST_CHECK_EQUAL(err, SCRIPT_ERR_SCHNORR_SIG);
        }
    }
}

BOOST_AUTO_TEST_CASE(ctv_block_flags_and_opcode_aliases)
{
    for (const CBaseChainParams::Network net : {CBaseChainParams::MAIN, CBaseChainParams::TESTNET, CBaseChainParams::REGTEST}) {
        SelectParams(net);
        const Consensus::Params& consensus = Params().GetConsensus();
        CBlockIndex idx0;
        idx0.nHeight = 0;
        CBlockIndex idx1;
        idx1.nHeight = 1;
        idx1.pprev = &idx0;
        BOOST_CHECK((GetBlockScriptFlags(&idx0, consensus) & SCRIPT_VERIFY_CHECKTEMPLATEVERIFY) != 0);
        BOOST_CHECK((GetBlockScriptFlags(&idx1, consensus) & SCRIPT_VERIFY_CHECKTEMPLATEVERIFY) != 0);
    }
    SelectParams(CBaseChainParams::MAIN);

    const CScript expected = CScript() << OP_CHECKTEMPLATEVERIFY;
    BOOST_CHECK(ParseScript("OP_CHECKTEMPLATEVERIFY") == expected);
    BOOST_CHECK(ParseScript("CHECKTEMPLATEVERIFY") == expected);
    BOOST_CHECK(ParseScript("OP_NOP4") == expected);
    BOOST_CHECK(ParseScript("NOP4") == expected);
    BOOST_CHECK(ParseScript("OP_CTV") == expected);
    BOOST_CHECK(ParseScript("CTV") == expected);
    BOOST_CHECK_EQUAL(std::string(GetOpName(OP_CHECKTEMPLATEVERIFY)), "OP_CHECKTEMPLATEVERIFY");
}

BOOST_AUTO_TEST_CASE(c1_negative_tx_version_enforces_csv_sequence_locks)
{
    CCoinsView dummyView;
    CCoinsViewCache view(&dummyView);

    const COutPoint coinOut(uint256S("4242424242424242424242424242424242424242424242424242424242424242"), 0);
    view.AddCoin(coinOut, Coin(CTxOut(50 * COIN, CScript() << OP_TRUE), 100, false, false), false);

    std::vector<CBlockIndex> chain(110);
    for (int h = 0; h < 110; ++h) {
        chain[h].nHeight = h;
        chain[h].pprev = (h > 0) ? &chain[h - 1] : nullptr;
        chain[h].nTime = 1700000000 + h * 30;
        chain[h].BuildSkip();
    }

    CMutableTransaction mtx;
    mtx.nVersion = -1; // Unsigned nVersion is >= 2; must enforce BIP-68 CSV locks
    mtx.vin.emplace_back(coinOut, CScript(), 10U);
    mtx.vout.emplace_back(49 * COIN, CScript() << OP_TRUE);

    // At height 106 (pindexPrev=105): 100 + 10 - 1 = 109 > 105 -> immature
    BOOST_CHECK(!CheckSequenceLocks(CTransaction(mtx), view, &chain[105]));
    // At height 110 (pindexPrev=109): 109 <= 109 -> mature
    BOOST_CHECK(CheckSequenceLocks(CTransaction(mtx), view, &chain[109]));

    mtx.nVersion = 2;
    BOOST_CHECK(!CheckSequenceLocks(CTransaction(mtx), view, &chain[105]));
    BOOST_CHECK(CheckSequenceLocks(CTransaction(mtx), view, &chain[109]));

    mtx.nVersion = 1;
    BOOST_CHECK(CheckSequenceLocks(CTransaction(mtx), view, &chain[105]));
}

BOOST_AUTO_TEST_SUITE_END()
