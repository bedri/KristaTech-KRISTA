// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "adam.h"
#include "chainparams.h"
#include "coins.h"
#include "consensus/tx_verify.h"
#include "core_io.h"
#include "hash.h"
#include "key.h"
#include "main.h"
#include "pubkey.h"
#include "primitives/transaction.h"
#include "policy/policy.h"
#include "rpc/server.h"
#include "script/interpreter.h"
#include "script/mescal.h"
#include "script/sigcache.h"
#include "script/standard.h"
#include "test/test_kristatech.h"
#include "utilstrencodings.h"

#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_schnorrsig.h>

#include <boost/test/unit_test.hpp>
#include <limits>

BOOST_FIXTURE_TEST_SUITE(mescal_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(mescal_compile_decompile_and_depth_limit_test)
{
    CKey key1, key2;
    key1.MakeNewKey(true);
    key2.MakeNewKey(true);
    std::string pk1Hex = HexStr(key1.GetPubKey());
    std::string pk2Hex = HexStr(key2.GetPubKey());
    std::string pkh1Hex = HexStr(ToByteVector(key1.GetPubKey().GetID()));

    // 1. Test arithmetic + boolean + lock-time + equalverify-checksig compilation & decompilation round-trip
    std::string contractJson = strprintf(R"({
        "basic": {
            "Push10": {"role": "number", "inputs": [{"name": "Number", "type": "number", "value": 10}]},
            "Push4": {"role": "number", "inputs": [{"name": "Number", "type": "number", "value": 4}]},
            "SubOp": {"role": "sub"},
            "Push6": {"role": "number", "inputs": [{"name": "Number", "type": "number", "value": 6}]},
            "EqOp": {"role": "num-equal"},
            "TimeLock": {"role": "lock-time", "inputs": [{"name": "Lock-Until", "type": "timestamp-or-block-height", "value": 2500}]},
            "P2PKH": {"role": "equalverify-checksig", "inputs": [{"name": "PubkeyHash", "type": "pubkeyhash", "value": "%s"}]}
        },
        "condition": {
            "MathCheck": {
                "role": "if-condition",
                "expressions": [
                    {"type": "basic", "name": "EqOp"}
                ],
                "true": [
                    {"type": "basic", "name": "TimeLock"},
                    {"type": "basic", "name": "P2PKH"}
                ],
                "false": []
            }
        },
        "contract": {
            "TestMathLock": {
                "actions": [
                    {"type": "basic", "name": "Push10"},
                    {"type": "basic", "name": "Push4"},
                    {"type": "basic", "name": "SubOp"},
                    {"type": "basic", "name": "Push6"},
                    {"type": "condition", "name": "MathCheck"}
                ]
            }
        },
        "active_contract": "TestMathLock"
    })", pkh1Hex);

    std::string err;
    CScript compiled = CMescal::Compile(contractJson, err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    BOOST_CHECK(!compiled.empty());

    UniValue decompiled = CMescal::Decompile(compiled, err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    CScript recompiled = CMescal::Compile(decompiled.write(), err);
    BOOST_CHECK_MESSAGE(err.empty(), err);
    BOOST_CHECK(compiled == recompiled);

    // 2. Test MAX_MESCAL_CONDITION_DEPTH (32) DoS protection during Decompile
    CScript deepScript;
    for (int i = 0; i < 35; ++i) {
        deepScript << OP_1 << OP_IF;
    }
    deepScript << OP_1;
    for (int i = 0; i < 35; ++i) {
        deepScript << OP_ENDIF;
    }
    std::string depthErr;
    UniValue deepDecompiled = CMescal::Decompile(deepScript, depthErr);
    BOOST_CHECK(!depthErr.empty());
    BOOST_CHECK(deepDecompiled.isNull());

    // 3. Test HTLC hash160 (htlc-equal: OP_HASH160 <20B> OP_EQUAL) & check-signature-verification (verify: false -> OP_CHECKSIG)
    // alongside legacy hash160 (<val> OP_HASH160) & check-signature-verification (verify: true -> OP_CHECKSIGVERIFY)
    std::string htlcEnterpriseJson = strprintf(R"({
        "basic": {
            "SecretLock": {
                "role": "hash160",
                "mode": "htlc-equal",
                "inputs": [{"name": "hash160", "type": "hash160", "value": "%s"}]
            },
            "ClaimSig": {
                "role": "check-signature-verification",
                "verify": false,
                "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]
            },
            "RefundTime": {
                "role": "lock-time",
                "inputs": [{"name": "Lock-Until", "type": "timestamp-or-block-height", "value": 1500}]
            },
            "RefundSigVerify": {
                "role": "check-signature-verification",
                "verify": true,
                "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]
            },
            "LegacyHash": {
                "role": "hash160",
                "inputs": [{"name": "String-or-Number-to-Hash", "type": "string-or-number", "value": "deadbeef"}]
            }
        },
        "condition": {
            "HTLCFlow": {
                "role": "if-condition",
                "expressions": [{"type": "basic", "name": "SecretLock"}],
                "true": [{"type": "basic", "name": "ClaimSig"}],
                "false": [
                    {"type": "basic", "name": "RefundTime"},
                    {"type": "basic", "name": "RefundSigVerify"},
                    {"type": "basic", "name": "LegacyHash"}
                ]
            }
        },
        "contract": {
            "EnterpriseHTLC": {
                "actions": [{"type": "condition", "name": "HTLCFlow"}]
            }
        },
        "active_contract": "EnterpriseHTLC"
    })", pkh1Hex, pk1Hex, pk2Hex);

    std::string htlcErr;
    CScript compiledEnterprise = CMescal::Compile(htlcEnterpriseJson, htlcErr);
    BOOST_CHECK_MESSAGE(htlcErr.empty(), htlcErr);

    CScript expectedEnterprise;
    expectedEnterprise << OP_HASH160 << ParseHex(pkh1Hex) << OP_EQUAL
                       << OP_IF
                       << ParseHex(pk1Hex) << OP_CHECKSIG
                       << OP_ELSE
                       << CScriptNum(1500) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                       << ParseHex(pk2Hex) << OP_CHECKSIGVERIFY
                       << ParseHex("deadbeef") << OP_HASH160
                       << OP_ENDIF;
    BOOST_CHECK(compiledEnterprise == expectedEnterprise);

    UniValue decompiledEnterprise = CMescal::Decompile(compiledEnterprise, htlcErr);
    BOOST_CHECK_MESSAGE(htlcErr.empty(), htlcErr);
    CScript recompiledEnterprise = CMescal::Compile(decompiledEnterprise.write(), htlcErr);
    BOOST_CHECK_MESSAGE(htlcErr.empty(), htlcErr);
    BOOST_CHECK(compiledEnterprise == recompiledEnterprise);
}

BOOST_AUTO_TEST_CASE(mescal_htlc_timelock_boundary_rejection_test)
{
    CKey claimKey, refundKey, wrongKey;
    claimKey.MakeNewKey(true);
    refundKey.MakeNewKey(true);
    wrongKey.MakeNewKey(true);
    std::string claimPkHex = HexStr(claimKey.GetPubKey());
    std::string refundPkHex = HexStr(refundKey.GetPubKey());

    const int64_t nLockExpiry = 1200;
    std::string htlcJson = strprintf(R"({
        "basic": {
            "NumEq": {"role": "num-equal"},
            "ClaimSig": {"role": "check-signature-verification", "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]},
            "RefundLock": {"role": "lock-time", "inputs": [{"name": "Lock-Until", "type": "timestamp-or-block-height", "value": %d}]},
            "RefundSig": {"role": "check-signature-verification", "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]}
        },
        "condition": {
            "HTLCBranch": {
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
                "actions": [{"type": "condition", "name": "HTLCBranch"}]
            }
        },
        "active_contract": "HTLC"
    })", claimPkHex, (int)nLockExpiry, refundPkHex);

    std::string err;
    CScript htlcScript = CMescal::Compile(htlcJson, err);
    BOOST_REQUIRE_MESSAGE(err.empty(), err);

    const unsigned int flags = SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY;

    // Case 1: Attempting refund BEFORE nLockExpiry (tx.nLockTime = 1199 < 1200) -> MUST FAIL with SCRIPT_ERR_UNSATISFIED_LOCKTIME
    {
        CMutableTransaction txEarly;
        txEarly.nVersion = 1;
        CTxIn txIn(COutPoint(uint256S("01"), 0));
        txIn.nSequence = std::numeric_limits<uint32_t>::max() - 1;
        txEarly.vin.push_back(txIn);
        txEarly.vout.push_back(CTxOut(10 * COIN, CScript() << OP_TRUE));
        txEarly.nLockTime = nLockExpiry - 1;

        uint256 sighash = SignatureHash(htlcScript, txEarly, 0, SIGHASH_ALL, 0, SIGVERSION_BASE);
        std::vector<unsigned char> sig;
        BOOST_CHECK(refundKey.Sign(sighash, sig));
        sig.push_back((unsigned char)SIGHASH_ALL);
        txEarly.vin[0].scriptSig = CScript() << OP_1 << sig << OP_1 << OP_0;

        ScriptError serror = SCRIPT_ERR_OK;
        CTransaction txConst(txEarly);
        BOOST_CHECK(!VerifyScript(txEarly.vin[0].scriptSig, htlcScript, &txConst.vin[0].scriptWitness, flags,
                                  TransactionSignatureChecker(&txConst, 0, 10 * COIN), &serror));
        BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_UNSATISFIED_LOCKTIME);
    }

    // Case 2: Attempting refund AT nLockExpiry (tx.nLockTime = 1200) but with finalized sequence (SEQUENCE_FINAL) -> MUST FAIL
    {
        CMutableTransaction txFinalSeq;
        txFinalSeq.nVersion = 1;
        CTxIn txIn(COutPoint(uint256S("01"), 0));
        txIn.nSequence = CTxIn::SEQUENCE_FINAL;
        txFinalSeq.vin.push_back(txIn);
        txFinalSeq.vout.push_back(CTxOut(10 * COIN, CScript() << OP_TRUE));
        txFinalSeq.nLockTime = nLockExpiry;

        uint256 sighash = SignatureHash(htlcScript, txFinalSeq, 0, SIGHASH_ALL, 0, SIGVERSION_BASE);
        std::vector<unsigned char> sig;
        BOOST_CHECK(refundKey.Sign(sighash, sig));
        sig.push_back((unsigned char)SIGHASH_ALL);
        txFinalSeq.vin[0].scriptSig = CScript() << OP_1 << sig << OP_1 << OP_0;

        ScriptError serror = SCRIPT_ERR_OK;
        CTransaction txConst(txFinalSeq);
        BOOST_CHECK(!VerifyScript(txFinalSeq.vin[0].scriptSig, htlcScript, &txConst.vin[0].scriptWitness, flags,
                                  TransactionSignatureChecker(&txConst, 0, 10 * COIN), &serror));
        BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_UNSATISFIED_LOCKTIME);
    }

    // Case 3: Attempting refund AT nLockExpiry (tx.nLockTime = 1200) with wrong signer key -> MUST FAIL
    {
        CMutableTransaction txWrongSigner;
        txWrongSigner.nVersion = 1;
        CTxIn txIn(COutPoint(uint256S("01"), 0));
        txIn.nSequence = std::numeric_limits<uint32_t>::max() - 1;
        txWrongSigner.vin.push_back(txIn);
        txWrongSigner.vout.push_back(CTxOut(10 * COIN, CScript() << OP_TRUE));
        txWrongSigner.nLockTime = nLockExpiry;

        uint256 sighash = SignatureHash(htlcScript, txWrongSigner, 0, SIGHASH_ALL, 0, SIGVERSION_BASE);
        std::vector<unsigned char> sig;
        BOOST_CHECK(wrongKey.Sign(sighash, sig));
        sig.push_back((unsigned char)SIGHASH_ALL);
        txWrongSigner.vin[0].scriptSig = CScript() << OP_1 << sig << OP_1 << OP_0;

        ScriptError serror = SCRIPT_ERR_OK;
        CTransaction txConst(txWrongSigner);
        BOOST_CHECK(!VerifyScript(txWrongSigner.vin[0].scriptSig, htlcScript, &txConst.vin[0].scriptWitness, flags,
                                  TransactionSignatureChecker(&txConst, 0, 10 * COIN), &serror));
        BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_CHECKSIGVERIFY);
    }

    // Case 4: Valid refund AT nLockExpiry (tx.nLockTime = 1200, non-final sequence, valid refundKey sig) -> MUST PASS
    {
        CMutableTransaction txValidRefund;
        txValidRefund.nVersion = 1;
        CTxIn txIn(COutPoint(uint256S("01"), 0));
        txIn.nSequence = std::numeric_limits<uint32_t>::max() - 1;
        txValidRefund.vin.push_back(txIn);
        txValidRefund.vout.push_back(CTxOut(10 * COIN, CScript() << OP_TRUE));
        txValidRefund.nLockTime = nLockExpiry;

        uint256 sighash = SignatureHash(htlcScript, txValidRefund, 0, SIGHASH_ALL, 0, SIGVERSION_BASE);
        std::vector<unsigned char> sig;
        BOOST_CHECK(refundKey.Sign(sighash, sig));
        sig.push_back((unsigned char)SIGHASH_ALL);
        txValidRefund.vin[0].scriptSig = CScript() << OP_1 << sig << OP_1 << OP_0;

        ScriptError serror = SCRIPT_ERR_OK;
        CTransaction txConst(txValidRefund);
        BOOST_CHECK(VerifyScript(txValidRefund.vin[0].scriptSig, htlcScript, &txConst.vin[0].scriptWitness, flags,
                                 TransactionSignatureChecker(&txConst, 0, 10 * COIN), &serror));
    }
}

BOOST_AUTO_TEST_CASE(mescal_taproot_ptlc_script_path_boundary_test)
{
    // Compile a MESCAL timelock + numeric secret (lock-time + number + num-equal) contract and commit it inside a Taproot (BIP341) leaf
    CKey internalKey;
    internalKey.MakeNewKey(true);

    const int64_t tapLockHeight = 25000;
    const int64_t expectedSecret = 987654;

    std::string leafJson = strprintf(R"({
        "basic": {
            "CheckCLTV": {"role": "lock-time", "inputs": [{"name": "Lock-Until", "type": "timestamp-or-block-height", "value": %d}]},
            "PushExpectedSecret": {"role": "number", "inputs": [{"name": "Number", "type": "number", "value": %d}]},
            "CheckSecretEq": {"role": "num-equal"}
        },
        "contract": {
            "TapLeafMESCAL": {
                "actions": [
                    {"type": "basic", "name": "CheckCLTV"},
                    {"type": "basic", "name": "PushExpectedSecret"},
                    {"type": "basic", "name": "CheckSecretEq"}
                ]
            }
        },
        "active_contract": "TapLeafMESCAL"
    })", (int)tapLockHeight, (int)expectedSecret);

    std::string err;
    CScript leafScript = CMescal::Compile(leafJson, err);
    BOOST_REQUIRE_MESSAGE(err.empty(), err);

    CXOnlyPubKey internalXOnly(internalKey.GetPubKey());
    BOOST_REQUIRE(internalXOnly.IsFullyValid());

    // Compute BIP341 TapLeaf hash: TaggedHash("TapLeaf", 0xc0 || compact_size(script) || script)
    uint8_t leafVersion = 0xc0;
    unsigned char tagHash[32];
    CSHA256 shaTag;
    shaTag.Write((const unsigned char*)"TapLeaf", 7);
    shaTag.Finalize(tagHash);

    CDataStream ssLeaf(SER_NETWORK, PROTOCOL_VERSION);
    ssLeaf << leafVersion;
    ssLeaf << leafScript;

    CSHA256 shaLeaf;
    shaLeaf.Write(tagHash, 32);
    shaLeaf.Write(tagHash, 32);
    if (ssLeaf.size() > 0) {
        shaLeaf.Write((const unsigned char*)&ssLeaf[0], ssLeaf.size());
    }
    uint256 merkleRoot;
    shaLeaf.Finalize(merkleRoot.begin());

    bool parity = false;
    CPubKey outputPubKey = internalXOnly.CreateTapTweak(&merkleRoot, &parity);
    BOOST_REQUIRE(outputPubKey.IsValid());
    CXOnlyPubKey outputXOnly(outputPubKey);

    CScript taprootScriptPubKey = CScript() << OP_1 << ToByteVector(outputXOnly);

    // Control block: [leafVersion | parityBit] || 32-byte internalXOnly
    std::vector<unsigned char> controlBlock(33);
    controlBlock[0] = leafVersion | (parity ? 1 : 0);
    memcpy(controlBlock.data() + 1, internalXOnly.begin(), 32);

    std::vector<unsigned char> scriptBytes(leafScript.begin(), leafScript.end());
    const unsigned int tapFlags = SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY | SCRIPT_VERIFY_WITNESS | SCRIPT_VERIFY_TAPROOT;

    // 1. Valid MESCAL Tapscript spend with valid secret and satisfied nLockTime -> MUST PASS
    {
        CMutableTransaction txSpend;
        txSpend.nVersion = 1;
        txSpend.nLockTime = tapLockHeight;
        txSpend.vin.push_back(CTxIn(COutPoint(uint256S("02"), 0), CScript(), CTxIn::SEQUENCE_FINAL - 1));
        txSpend.vout.push_back(CTxOut(5 * COIN, CScript() << OP_TRUE));
        txSpend.vin[0].scriptWitness.stack = {CScriptNum(expectedSecret).getvch(), scriptBytes, controlBlock};

        ScriptError serror = SCRIPT_ERR_OK;
        CTransaction txConst(txSpend);
        PrecomputedTransactionData txdataVerify(txConst);
        txdataVerify.Init(txConst, {CTxOut(5 * COIN, taprootScriptPubKey)});
        BOOST_CHECK(VerifyScript(txSpend.vin[0].scriptSig, taprootScriptPubKey, &txConst.vin[0].scriptWitness, tapFlags,
                                 TransactionSignatureChecker(&txConst, 0, 5 * COIN, txdataVerify), &serror));

        // Legacy Non-SegWit scriptSig Taproot MUST fail with SCRIPT_ERR_WITNESS_MALLEATED
        CMutableTransaction txLegacyNonSegWit(txSpend);
        txLegacyNonSegWit.vin[0].scriptSig = CScript() << CScriptNum(expectedSecret) << scriptBytes << controlBlock;
        CTransaction txLegConst(txLegacyNonSegWit);
        PrecomputedTransactionData txdataLeg(txLegConst);
        txdataLeg.Init(txLegConst, {CTxOut(5 * COIN, taprootScriptPubKey)});
        BOOST_CHECK(!VerifyScript(txLegConst.vin[0].scriptSig, taprootScriptPubKey, &txLegConst.vin[0].scriptWitness, tapFlags,
                                  TransactionSignatureChecker(&txLegConst, 0, 5 * COIN, txdataLeg), &serror));
        BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_WITNESS_MALLEATED);
    }

    // 2. Pre-expiry inside Tapscript (tx.nLockTime < tapLockHeight) -> MUST FAIL with SCRIPT_ERR_UNSATISFIED_LOCKTIME
    {
        CMutableTransaction txTooEarly;
        txTooEarly.nVersion = 1;
        txTooEarly.nLockTime = tapLockHeight - 1;
        txTooEarly.vin.push_back(CTxIn(COutPoint(uint256S("02"), 0), CScript(), CTxIn::SEQUENCE_FINAL - 1));
        txTooEarly.vout.push_back(CTxOut(5 * COIN, CScript() << OP_TRUE));
        txTooEarly.vin[0].scriptWitness.stack = {CScriptNum(expectedSecret).getvch(), scriptBytes, controlBlock};

        ScriptError serror = SCRIPT_ERR_OK;
        CTransaction txConst(txTooEarly);
        PrecomputedTransactionData txdataVerify(txConst);
        txdataVerify.Init(txConst, {CTxOut(5 * COIN, taprootScriptPubKey)});
        BOOST_CHECK(!VerifyScript(txTooEarly.vin[0].scriptSig, taprootScriptPubKey, &txConst.vin[0].scriptWitness, tapFlags,
                                  TransactionSignatureChecker(&txConst, 0, 5 * COIN, txdataVerify), &serror));
        BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_UNSATISFIED_LOCKTIME);
    }

    // 3. Wrong secret inside Tapscript -> MUST FAIL with SCRIPT_ERR_EVAL_FALSE
    {
        CMutableTransaction txWrongSecret;
        txWrongSecret.nVersion = 1;
        txWrongSecret.nLockTime = tapLockHeight;
        txWrongSecret.vin.push_back(CTxIn(COutPoint(uint256S("02"), 0), CScript(), CTxIn::SEQUENCE_FINAL - 1));
        txWrongSecret.vout.push_back(CTxOut(5 * COIN, CScript() << OP_TRUE));
        txWrongSecret.vin[0].scriptWitness.stack = {CScriptNum(expectedSecret + 1).getvch(), scriptBytes, controlBlock};

        ScriptError serror = SCRIPT_ERR_OK;
        CTransaction txConst(txWrongSecret);
        PrecomputedTransactionData txdataVerify(txConst);
        txdataVerify.Init(txConst, {CTxOut(5 * COIN, taprootScriptPubKey)});
        BOOST_CHECK(!VerifyScript(txWrongSecret.vin[0].scriptSig, taprootScriptPubKey, &txConst.vin[0].scriptWitness, tapFlags,
                                  TransactionSignatureChecker(&txConst, 0, 5 * COIN, txdataVerify), &serror));
        BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_EVAL_FALSE);
    }

    // 4. Tampered control block (flipped parity bit) -> MUST FAIL with SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH
    {
        std::vector<unsigned char> badControlBlock = controlBlock;
        badControlBlock[0] ^= 0x01; // flip parity bit

        CMutableTransaction txBadControl;
        txBadControl.nVersion = 1;
        txBadControl.nLockTime = tapLockHeight;
        txBadControl.vin.push_back(CTxIn(COutPoint(uint256S("02"), 0), CScript(), CTxIn::SEQUENCE_FINAL - 1));
        txBadControl.vout.push_back(CTxOut(5 * COIN, CScript() << OP_TRUE));
        txBadControl.vin[0].scriptWitness.stack = {CScriptNum(expectedSecret).getvch(), scriptBytes, badControlBlock};

        ScriptError serror = SCRIPT_ERR_OK;
        CTransaction txConst(txBadControl);
        PrecomputedTransactionData txdataVerify(txConst);
        txdataVerify.Init(txConst, {CTxOut(5 * COIN, taprootScriptPubKey)});
        BOOST_CHECK(!VerifyScript(txBadControl.vin[0].scriptSig, taprootScriptPubKey, &txConst.vin[0].scriptWitness, tapFlags,
                                  TransactionSignatureChecker(&txConst, 0, 5 * COIN, txdataVerify), &serror));
        BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);
    }

    // 5. Unsupported TapLeaf version (0xc2 instead of 0xc0) -> MUST FAIL under DISCOURAGE_UPGRADABLE_TAPROOT_VERSION, succeed without it
    {
        const uint8_t leafVersionC2 = 0xc2;
        CDataStream ssLeafC2(SER_NETWORK, PROTOCOL_VERSION);
        ssLeafC2 << leafVersionC2;
        ssLeafC2 << leafScript;

        CSHA256 shaLeafC2;
        shaLeafC2.Write(tagHash, 32);
        shaLeafC2.Write(tagHash, 32);
        if (ssLeafC2.size() > 0) {
            shaLeafC2.Write((const unsigned char*)&ssLeafC2[0], ssLeafC2.size());
        }
        uint256 merkleRootC2;
        shaLeafC2.Finalize(merkleRootC2.begin());

        bool parityC2 = false;
        CPubKey outputPubKeyC2 = internalXOnly.CreateTapTweak(&merkleRootC2, &parityC2);
        BOOST_REQUIRE(outputPubKeyC2.IsValid());
        CScript taprootScriptPubKeyC2 = CScript() << OP_1 << ToByteVector(CXOnlyPubKey(outputPubKeyC2));

        std::vector<unsigned char> badLeafVerControl(33);
        badLeafVerControl[0] = leafVersionC2 | (parityC2 ? 1 : 0);
        memcpy(badLeafVerControl.data() + 1, internalXOnly.begin(), 32);

        CMutableTransaction txBadLeafVer;
        txBadLeafVer.nVersion = 1;
        txBadLeafVer.nLockTime = tapLockHeight;
        txBadLeafVer.vin.push_back(CTxIn(COutPoint(uint256S("02"), 0), CScript(), CTxIn::SEQUENCE_FINAL - 1));
        txBadLeafVer.vout.push_back(CTxOut(5 * COIN, CScript() << OP_TRUE));
        txBadLeafVer.vin[0].scriptWitness.stack = {CScriptNum(expectedSecret).getvch(), scriptBytes, badLeafVerControl};

        ScriptError serror = SCRIPT_ERR_OK;
        CTransaction txConst(txBadLeafVer);
        PrecomputedTransactionData txdataVerify(txConst);
        txdataVerify.Init(txConst, {CTxOut(5 * COIN, taprootScriptPubKeyC2)});
        BOOST_CHECK(!VerifyScript(txBadLeafVer.vin[0].scriptSig, taprootScriptPubKeyC2, &txConst.vin[0].scriptWitness,
                                  tapFlags | SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_TAPROOT_VERSION,
                                  TransactionSignatureChecker(&txConst, 0, 5 * COIN, txdataVerify), &serror));
        BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_DISCOURAGE_UPGRADABLE_TAPROOT_VERSION);

        serror = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK(VerifyScript(txBadLeafVer.vin[0].scriptSig, taprootScriptPubKeyC2, &txConst.vin[0].scriptWitness,
                                 tapFlags,
                                 TransactionSignatureChecker(&txConst, 0, 5 * COIN, txdataVerify), &serror));
    }

    // 6. MESCAL Tapscript leaf with 33-byte ECDSA pubkey + DER signature (equalverify-checksig + lock-time)
    {
        CKey ecdsaKey;
        ecdsaKey.MakeNewKey(true);
        CPubKey ecdsaPubKey = ecdsaKey.GetPubKey();
        BOOST_REQUIRE_EQUAL(ecdsaPubKey.size(), 33U);
        std::string pubKeyHashHex = HexStr(ecdsaPubKey.GetID());

        std::string sigLeafJson = strprintf(R"({
            "basic": {
                "CheckCLTV": {"role": "lock-time", "inputs": [{"name": "Lock-Until", "type": "timestamp-or-block-height", "value": %d}]},
                "CheckRecipientSig": {"role": "equalverify-checksig", "inputs": [{"name": "Recipient-PubkeyHash", "type": "pubkeyhash", "value": "%s"}]}
            },
            "contract": {
                "TapLeafECDSA": {
                    "actions": [
                        {"type": "basic", "name": "CheckCLTV"},
                        {"type": "basic", "name": "CheckRecipientSig"}
                    ]
                }
            },
            "active_contract": "TapLeafECDSA"
        })", (int)tapLockHeight, pubKeyHashHex);

        std::string sigErr;
        CScript sigLeafScript = CMescal::Compile(sigLeafJson, sigErr);
        BOOST_REQUIRE_MESSAGE(sigErr.empty(), sigErr);

        CDataStream ssSigLeaf(SER_NETWORK, PROTOCOL_VERSION);
        ssSigLeaf << leafVersion;
        ssSigLeaf << sigLeafScript;

        CSHA256 shaSigLeaf;
        shaSigLeaf.Write(tagHash, 32);
        shaSigLeaf.Write(tagHash, 32);
        shaSigLeaf.Write((const unsigned char*)&ssSigLeaf[0], ssSigLeaf.size());
        uint256 sigMerkleRoot;
        shaSigLeaf.Finalize(sigMerkleRoot.begin());

        bool sigParity = false;
        CPubKey sigOutputPubKey = internalXOnly.CreateTapTweak(&sigMerkleRoot, &sigParity);
        BOOST_REQUIRE(sigOutputPubKey.IsValid());
        CXOnlyPubKey sigOutputXOnly(sigOutputPubKey);
        CScript sigTaprootSpk = CScript() << OP_1 << ToByteVector(sigOutputXOnly);

        std::vector<unsigned char> sigControlBlock(33);
        sigControlBlock[0] = leafVersion | (sigParity ? 1 : 0);
        memcpy(sigControlBlock.data() + 1, internalXOnly.begin(), 32);
        std::vector<unsigned char> sigLeafBytes(sigLeafScript.begin(), sigLeafScript.end());

        CMutableTransaction txEcdsaTap;
        txEcdsaTap.nVersion = 1;
        txEcdsaTap.nLockTime = tapLockHeight;
        txEcdsaTap.vin.push_back(CTxIn(COutPoint(uint256S("03"), 0), CScript(), CTxIn::SEQUENCE_FINAL - 1));
        txEcdsaTap.vout.push_back(CTxOut(5 * COIN, CScript() << OP_TRUE));

        CTransaction txPreSign(txEcdsaTap);
        PrecomputedTransactionData txdataSign(txPreSign);
        txdataSign.Init(txPreSign, {CTxOut(5 * COIN, sigTaprootSpk)});
        uint256 sighash;
        BOOST_REQUIRE(ComputeTaprootSighash(txPreSign, 0, SIGHASH_ALL, SIGVERSION_TAPSCRIPT, txdataSign, sighash, &sigMerkleRoot));
        std::vector<unsigned char> vchDerSig;
        BOOST_REQUIRE(ecdsaKey.Sign(sighash, vchDerSig));
        vchDerSig.push_back((unsigned char)SIGHASH_ALL);

        txEcdsaTap.vin[0].scriptWitness.stack = {vchDerSig, ToByteVector(ecdsaPubKey), sigLeafBytes, sigControlBlock};

        const unsigned int strictTapFlags = tapFlags | SCRIPT_VERIFY_DERSIG | SCRIPT_VERIFY_LOW_S | SCRIPT_VERIFY_STRICTENC | SCRIPT_VERIFY_TAPROOT_BIP341;
        ScriptError serror = SCRIPT_ERR_OK;
        CTransaction txConst(txEcdsaTap);
        PrecomputedTransactionData txdataVerify(txConst);
        txdataVerify.Init(txConst, {CTxOut(5 * COIN, sigTaprootSpk)});
        BOOST_CHECK_MESSAGE(VerifyScript(txEcdsaTap.vin[0].scriptSig, sigTaprootSpk, &txConst.vin[0].scriptWitness, strictTapFlags,
                                         TransactionSignatureChecker(&txConst, 0, 5 * COIN, txdataVerify), &serror),
                            ScriptErrorString(serror));

        // Corrupt signature byte -> MUST FAIL
        std::vector<unsigned char> badDerSig = vchDerSig;
        badDerSig[badDerSig.size() / 2] ^= 0x01;
        txEcdsaTap.vin[0].scriptWitness.stack = {badDerSig, ToByteVector(ecdsaPubKey), sigLeafBytes, sigControlBlock};
        CTransaction txBadConst(txEcdsaTap);
        PrecomputedTransactionData txdataBad(txBadConst);
        txdataBad.Init(txBadConst, {CTxOut(5 * COIN, sigTaprootSpk)});
        BOOST_CHECK(!VerifyScript(txEcdsaTap.vin[0].scriptSig, sigTaprootSpk, &txBadConst.vin[0].scriptWitness, strictTapFlags,
                                  TransactionSignatureChecker(&txBadConst, 0, 5 * COIN, txdataBad), &serror));
    }
}

BOOST_AUTO_TEST_CASE(mescal_hash_equalverify_and_locktime_bounds_test)
{
    CKey claimKey, refundKey;
    claimKey.MakeNewKey(true);
    refundKey.MakeNewKey(true);
    const std::string claimPkHex = HexStr(claimKey.GetPubKey());
    const std::string refundPkHex = HexStr(refundKey.GetPubKey());

    const std::string secretStr = "krista-htlc-preimage-test";
    const std::vector<unsigned char> preimage(secretStr.begin(), secretStr.end());
    const std::vector<unsigned char> wrongPreimage = {'w', 'r', 'o', 'n', 'g'};
    const uint160 secretHash = Hash160(preimage);
    const std::string hashHex = HexStr(std::vector<unsigned char>(secretHash.begin(), secretHash.end()));

    // 1. Standalone Hash-Lock (hash-equalverify) compile, decompile, Solver, and script execution
    {
        std::string jsonStr = strprintf(R"({
            "basic": {
                "Hash-Check": {
                    "role": "hash160",
                    "mode": "hash-equalverify",
                    "inputs": [{"name": "hash160", "type": "hash160", "value": "%s"}]
                },
                "Recipient-Sig": {
                    "role": "check-signature-verification",
                    "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]
                }
            },
            "contract": {
                "HashLockedClaim": {
                    "actions": [
                        {"type": "basic", "name": "Hash-Check"},
                        {"type": "basic", "name": "Recipient-Sig"}
                    ]
                }
            },
            "active_contract": "HashLockedClaim"
        })", hashHex, claimPkHex);

        std::string err;
        CScript script = CMescal::Compile(jsonStr, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);

        CScript expected;
        expected << OP_HASH160 << ParseHex(hashHex) << OP_EQUALVERIFY << ParseHex(claimPkHex) << OP_CHECKSIGVERIFY;
        BOOST_CHECK(script == expected);

        txnouttype whichType = TX_NONSTANDARD;
        std::vector<std::vector<unsigned char>> vSolutions;
        BOOST_CHECK(Solver(script, whichType, vSolutions));
        BOOST_CHECK_EQUAL(whichType, TX_MESCAL_CONTRACT);

        UniValue decomp = CMescal::Decompile(script, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        CScript recompiled = CMescal::Compile(decomp.write(), err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK(script == recompiled);

        CMutableTransaction txSpend;
        txSpend.nVersion = 1;
        txSpend.vin.push_back(CTxIn(COutPoint(uint256S("01"), 0)));
        txSpend.vout.push_back(CTxOut(5 * COIN, CScript() << OP_TRUE));
        uint256 sighash = SignatureHash(script, txSpend, 0, SIGHASH_ALL, 5 * COIN, SIGVERSION_BASE);
        std::vector<unsigned char> vchSig;
        BOOST_REQUIRE(claimKey.Sign(sighash, vchSig));
        vchSig.push_back((unsigned char)SIGHASH_ALL);

        const unsigned int flags = SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY;
        ScriptError serror = SCRIPT_ERR_OK;
        CTransaction txConst(txSpend);

        txSpend.vin[0].scriptSig = CScript() << OP_1 << vchSig << preimage;
        txConst = CTransaction(txSpend);
        BOOST_CHECK_MESSAGE(VerifyScript(txSpend.vin[0].scriptSig, script, &txConst.vin[0].scriptWitness, flags,
                                         TransactionSignatureChecker(&txConst, 0, 5 * COIN), &serror),
                            ScriptErrorString(serror));

        txSpend.vin[0].scriptSig = CScript() << OP_1 << vchSig << wrongPreimage;
        txConst = CTransaction(txSpend);
        BOOST_CHECK(!VerifyScript(txSpend.vin[0].scriptSig, script, &txConst.vin[0].scriptWitness, flags,
                                  TransactionSignatureChecker(&txConst, 0, 5 * COIN), &serror));
    }

    // 2. HTLC (htlc-equal inside if-condition expressions) TRUE and FALSE branches
    {
        const int64_t lockExpiry = 1500;
        std::string htlcJson = strprintf(R"({
            "basic": {
                "SecretLock": {
                    "role": "hash160",
                    "mode": "htlc-equal",
                    "inputs": [{"name": "hash160", "type": "hash160", "value": "%s"}]
                },
                "ClaimSig": {
                    "role": "check-signature-verification",
                    "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]
                },
                "RefundLock": {
                    "role": "lock-time",
                    "inputs": [{"name": "Lock-Until", "type": "timestamp-or-block-height", "value": %d}]
                },
                "RefundSig": {
                    "role": "check-signature-verification",
                    "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]
                }
            },
            "condition": {
                "HTLCCond": {
                    "role": "if-condition",
                    "expressions": [{"type": "basic", "name": "SecretLock"}],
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
        })", hashHex, claimPkHex, (int)lockExpiry, refundPkHex);

        std::string err;
        CScript htlcScript = CMescal::Compile(htlcJson, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);

        const unsigned int flags = SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY;
        ScriptError serror = SCRIPT_ERR_OK;

        // TRUE branch: preimage + claimKey signature
        {
            CMutableTransaction txTrue;
            txTrue.nVersion = 1;
            txTrue.vin.push_back(CTxIn(COutPoint(uint256S("02"), 0)));
            txTrue.vout.push_back(CTxOut(5 * COIN, CScript() << OP_TRUE));
            uint256 sighash = SignatureHash(htlcScript, txTrue, 0, SIGHASH_ALL, 5 * COIN, SIGVERSION_BASE);
            std::vector<unsigned char> sigTrue;
            BOOST_REQUIRE(claimKey.Sign(sighash, sigTrue));
            sigTrue.push_back((unsigned char)SIGHASH_ALL);
            txTrue.vin[0].scriptSig = CScript() << OP_1 << sigTrue << preimage;

            CTransaction txConst(txTrue);
            BOOST_CHECK_MESSAGE(VerifyScript(txTrue.vin[0].scriptSig, htlcScript, &txConst.vin[0].scriptWitness, flags,
                                             TransactionSignatureChecker(&txConst, 0, 5 * COIN), &serror),
                                ScriptErrorString(serror));
        }

        // FALSE branch: OP_0 + refundKey signature after lockExpiry
        {
            CMutableTransaction txFalse;
            txFalse.nVersion = 1;
            txFalse.nLockTime = lockExpiry;
            txFalse.vin.push_back(CTxIn(COutPoint(uint256S("03"), 0), CScript(), CTxIn::SEQUENCE_FINAL - 1));
            txFalse.vout.push_back(CTxOut(5 * COIN, CScript() << OP_TRUE));
            uint256 sighash = SignatureHash(htlcScript, txFalse, 0, SIGHASH_ALL, 5 * COIN, SIGVERSION_BASE);
            std::vector<unsigned char> sigFalse;
            BOOST_REQUIRE(refundKey.Sign(sighash, sigFalse));
            sigFalse.push_back((unsigned char)SIGHASH_ALL);
            txFalse.vin[0].scriptSig = CScript() << OP_1 << sigFalse << OP_0;

            CTransaction txConst(txFalse);
            BOOST_CHECK_MESSAGE(VerifyScript(txFalse.vin[0].scriptSig, htlcScript, &txConst.vin[0].scriptWitness, flags,
                                             TransactionSignatureChecker(&txConst, 0, 5 * COIN), &serror),
                                ScriptErrorString(serror));
        }
    }

    // 3. Reject invalid hash160 lengths for htlc-equal and hash-equalverify
    for (const char* mode : {"htlc-equal", "hash-equalverify"}) {
        std::string badHashJson = strprintf(R"({
            "basic": {
                "H": {"role": "hash160", "mode": "%s", "inputs": [{"name": "hash160", "type": "hash160", "value": "deadbeef"}]}
            },
            "contract": {"Bad": {"actions": [{"type": "basic", "name": "H"}]}},
            "active_contract": "Bad"
        })", mode);
        std::string err;
        CScript badScript = CMescal::Compile(badHashJson, err);
        BOOST_CHECK(!err.empty());
        BOOST_CHECK(badScript.empty());
    }

    // 4. Reject out-of-range and non-numeric lock-time values
    for (const std::string& valToken : {std::string("-1"), std::string("4294967296"), std::string("\"2026-12-31\"")}) {
        std::string badLockJson = strprintf(R"({
            "basic": {
                "L": {"role": "lock-time", "inputs": [{"name": "Lock-Until", "type": "timestamp-or-block-height", "value": %s}]}
            },
            "contract": {"BadLock": {"actions": [{"type": "basic", "name": "L"}]}},
            "active_contract": "BadLock"
        })", valToken);
        std::string err;
        CScript badScript = CMescal::Compile(badLockJson, err);
        BOOST_CHECK(!err.empty());
        BOOST_CHECK(badScript.empty());
    }
}

BOOST_AUTO_TEST_CASE(mescal_faz2_h04_compiler_and_branch_reachability_test)
{
    std::vector<CKey> keys(5);
    std::vector<std::string> pkHex(5);
    for (size_t i = 0; i < 5; ++i) {
        keys[i].MakeNewKey(true);
        pkHex[i] = HexStr(keys[i].GetPubKey());
    }

    const unsigned int flags = STANDARD_SCRIPT_VERIFY_FLAGS;
    ScriptError serror = SCRIPT_ERR_OK;

    // 1. IF-condition defaulting expr checksig to verify=false (OP_CHECKSIG), TRUE=[number 1],
    //    FALSE=[lock-time, 2-of-3 multisig] reachable both WITH and WITHOUT primary key.
    {
        const uint32_t lockHeight = 150;
        std::string vaultJson = strprintf(R"({
            "basic": {
                "PrimarySig": {"role": "check-signature-verification", "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]},
                "PassOne": {"role": "number", "inputs": [{"name": "Value", "type": "number", "value": 1}]},
                "Delay": {"role": "lock-time", "inputs": [{"name": "Lock-Until", "type": "timestamp-or-block-height", "value": %u}]},
                "BackupMulti": {"role": "multi-signature", "inputs": [
                    {"name": "m", "type": "number", "value": 2},
                    {"name": "n", "type": "number", "value": 3},
                    {"name": "Signatures", "type": "array", "value": ["%s", "%s", "%s"]}
                ]}
            },
            "condition": {
                "Vault": {
                    "role": "if-condition",
                    "expressions": [{"type": "basic", "name": "PrimarySig"}],
                    "true": [{"type": "basic", "name": "PassOne"}],
                    "false": [{"type": "basic", "name": "Delay"}, {"type": "basic", "name": "BackupMulti"}]
                }
            },
            "contract": {"Vault": {"actions": [{"type": "condition", "name": "Vault"}]}},
            "active_contract": "Vault"
        })", pkHex[0], lockHeight, pkHex[1], pkHex[2], pkHex[3]);

        std::string err;
        CScript vaultScript = CMescal::Compile(vaultJson, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_REQUIRE(!vaultScript.empty());

        // Verify OP_CHECKSIG precedes OP_IF (never OP_CHECKSIGVERIFY)
        CScript::const_iterator pc = vaultScript.begin();
        opcodetype prevOp = OP_INVALIDOPCODE, curOp = OP_INVALIDOPCODE;
        bool checkedExprChecksig = false;
        while (pc < vaultScript.end()) {
            BOOST_REQUIRE(vaultScript.GetOp(pc, curOp));
            if (curOp == OP_IF) {
                BOOST_CHECK_EQUAL(prevOp, OP_CHECKSIG);
                checkedExprChecksig = true;
                break;
            }
            prevOp = curOp;
        }
        BOOST_CHECK(checkedExprChecksig);

        // TRUE spend (primary key immediate, nLockTime = 0)
        CMutableTransaction txTrue;
        txTrue.vin.push_back(CTxIn(COutPoint(uint256S("11"), 0), CScript(), CTxIn::SEQUENCE_FINAL));
        txTrue.vout.push_back(CTxOut(5 * COIN, CScript() << OP_TRUE));
        uint256 sighashTrue = SignatureHash(vaultScript, txTrue, 0, SIGHASH_ALL, 5 * COIN, SIGVERSION_BASE);
        std::vector<unsigned char> sig0;
        BOOST_REQUIRE(keys[0].Sign(sighashTrue, sig0));
        sig0.push_back((unsigned char)SIGHASH_ALL);
        txTrue.vin[0].scriptSig = CScript() << sig0;
        CTransaction txTrueConst(txTrue);
        BOOST_CHECK_MESSAGE(VerifyScript(txTrue.vin[0].scriptSig, vaultScript, &txTrueConst.vin[0].scriptWitness, flags,
                                         TransactionSignatureChecker(&txTrueConst, 0, 5 * COIN), &serror),
                            ScriptErrorString(serror));

        // FALSE spend before lock-time must fail CLTV
        CMutableTransaction txEarly;
        txEarly.nLockTime = lockHeight - 1;
        txEarly.vin.push_back(CTxIn(COutPoint(uint256S("12"), 0), CScript(), CTxIn::SEQUENCE_FINAL - 1));
        txEarly.vout.push_back(CTxOut(5 * COIN, CScript() << OP_TRUE));
        uint256 sighashEarly = SignatureHash(vaultScript, txEarly, 0, SIGHASH_ALL, 5 * COIN, SIGVERSION_BASE);
        std::vector<unsigned char> eSig1, eSig2;
        BOOST_REQUIRE(keys[1].Sign(sighashEarly, eSig1));
        BOOST_REQUIRE(keys[2].Sign(sighashEarly, eSig2));
        eSig1.push_back((unsigned char)SIGHASH_ALL);
        eSig2.push_back((unsigned char)SIGHASH_ALL);
        txEarly.vin[0].scriptSig = CScript() << OP_0 << eSig1 << eSig2 << OP_0;
        CTransaction txEarlyConst(txEarly);
        BOOST_CHECK(!VerifyScript(txEarly.vin[0].scriptSig, vaultScript, &txEarlyConst.vin[0].scriptWitness, flags,
                                  TransactionSignatureChecker(&txEarlyConst, 0, 5 * COIN), &serror));

        // FALSE recovery spend at lockHeight (primary key missing; uses OP_0 for OP_IF FALSE branch)
        CMutableTransaction txRecovery;
        txRecovery.nLockTime = lockHeight;
        txRecovery.vin.push_back(CTxIn(COutPoint(uint256S("13"), 0), CScript(), CTxIn::SEQUENCE_FINAL - 1));
        txRecovery.vout.push_back(CTxOut(5 * COIN, CScript() << OP_TRUE));
        uint256 sighashRec = SignatureHash(vaultScript, txRecovery, 0, SIGHASH_ALL, 5 * COIN, SIGVERSION_BASE);
        std::vector<unsigned char> rSig1, rSig2;
        BOOST_REQUIRE(keys[1].Sign(sighashRec, rSig1));
        BOOST_REQUIRE(keys[2].Sign(sighashRec, rSig2));
        rSig1.push_back((unsigned char)SIGHASH_ALL);
        rSig2.push_back((unsigned char)SIGHASH_ALL);
        txRecovery.vin[0].scriptSig = CScript() << OP_0 << rSig1 << rSig2 << OP_0;
        CTransaction txRecoveryConst(txRecovery);
        BOOST_CHECK_MESSAGE(VerifyScript(txRecovery.vin[0].scriptSig, vaultScript, &txRecoveryConst.vin[0].scriptWitness, flags,
                                         TransactionSignatureChecker(&txRecoveryConst, 0, 5 * COIN), &serror),
                            ScriptErrorString(serror));
    }

    // 2. Dead Man's Switch pattern: expr=Heir checksig, TRUE=[lock-time, number 1], FALSE=[Owner checksigverify]
    {
        const uint32_t lockHeight = 250;
        std::string dmsJson = strprintf(R"({
            "basic": {
                "Heir": {"role": "check-signature-verification", "verify": false, "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]},
                "Wait": {"role": "lock-time", "inputs": [{"name": "Lock-Until", "type": "timestamp-or-block-height", "value": %u}]},
                "Ok": {"role": "number", "inputs": [{"name": "Value", "type": "number", "value": 1}]},
                "Owner": {"role": "check-signature-verification", "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]}
            },
            "condition": {
                "DMS": {
                    "role": "if-condition",
                    "expressions": [{"type": "basic", "name": "Heir"}],
                    "true": [{"type": "basic", "name": "Wait"}, {"type": "basic", "name": "Ok"}],
                    "false": [{"type": "basic", "name": "Owner"}]
                }
            },
            "contract": {"DMS": {"actions": [{"type": "condition", "name": "DMS"}]}},
            "active_contract": "DMS"
        })", pkHex[0], lockHeight, pkHex[1]);

        std::string err;
        CScript dmsScript = CMescal::Compile(dmsJson, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);

        // Owner immediate cancel (FALSE branch, nLockTime=0)
        CMutableTransaction txOwner;
        txOwner.vin.push_back(CTxIn(COutPoint(uint256S("21"), 0), CScript(), CTxIn::SEQUENCE_FINAL));
        txOwner.vout.push_back(CTxOut(5 * COIN, CScript() << OP_TRUE));
        uint256 hOwner = SignatureHash(dmsScript, txOwner, 0, SIGHASH_ALL, 5 * COIN, SIGVERSION_BASE);
        std::vector<unsigned char> ownerSig;
        BOOST_REQUIRE(keys[1].Sign(hOwner, ownerSig));
        ownerSig.push_back((unsigned char)SIGHASH_ALL);
        txOwner.vin[0].scriptSig = CScript() << OP_1 << ownerSig << OP_0;
        CTransaction txOwnerConst(txOwner);
        BOOST_CHECK_MESSAGE(VerifyScript(txOwner.vin[0].scriptSig, dmsScript, &txOwnerConst.vin[0].scriptWitness, flags,
                                         TransactionSignatureChecker(&txOwnerConst, 0, 5 * COIN), &serror),
                            ScriptErrorString(serror));

        // Heir before lockHeight must fail
        CMutableTransaction txHeirEarly;
        txHeirEarly.nLockTime = lockHeight - 1;
        txHeirEarly.vin.push_back(CTxIn(COutPoint(uint256S("22"), 0), CScript(), CTxIn::SEQUENCE_FINAL - 1));
        txHeirEarly.vout.push_back(CTxOut(5 * COIN, CScript() << OP_TRUE));
        uint256 hEarly = SignatureHash(dmsScript, txHeirEarly, 0, SIGHASH_ALL, 5 * COIN, SIGVERSION_BASE);
        std::vector<unsigned char> heirSigEarly;
        BOOST_REQUIRE(keys[0].Sign(hEarly, heirSigEarly));
        heirSigEarly.push_back((unsigned char)SIGHASH_ALL);
        txHeirEarly.vin[0].scriptSig = CScript() << heirSigEarly;
        CTransaction txHeirEarlyConst(txHeirEarly);
        BOOST_CHECK(!VerifyScript(txHeirEarly.vin[0].scriptSig, dmsScript, &txHeirEarlyConst.vin[0].scriptWitness, flags,
                                  TransactionSignatureChecker(&txHeirEarlyConst, 0, 5 * COIN), &serror));

        // Heir at lockHeight succeeds
        CMutableTransaction txHeirOk;
        txHeirOk.nLockTime = lockHeight;
        txHeirOk.vin.push_back(CTxIn(COutPoint(uint256S("23"), 0), CScript(), CTxIn::SEQUENCE_FINAL - 1));
        txHeirOk.vout.push_back(CTxOut(5 * COIN, CScript() << OP_TRUE));
        uint256 hHeir = SignatureHash(dmsScript, txHeirOk, 0, SIGHASH_ALL, 5 * COIN, SIGVERSION_BASE);
        std::vector<unsigned char> heirSig;
        BOOST_REQUIRE(keys[0].Sign(hHeir, heirSig));
        heirSig.push_back((unsigned char)SIGHASH_ALL);
        txHeirOk.vin[0].scriptSig = CScript() << heirSig;
        CTransaction txHeirOkConst(txHeirOk);
        BOOST_CHECK_MESSAGE(VerifyScript(txHeirOk.vin[0].scriptSig, dmsScript, &txHeirOkConst.vin[0].scriptWitness, flags,
                                         TransactionSignatureChecker(&txHeirOkConst, 0, 5 * COIN), &serror),
                            ScriptErrorString(serror));
    }

    // 3. HTLC with lock-time inside FALSE branch (immediate claim allowed; refund locked until expiry)
    {
        const std::string preimageStr = "h04-atomic-secret";
        const std::vector<unsigned char> preimageVec(preimageStr.begin(), preimageStr.end());
        uint160 h160 = Hash160(preimageVec);
        std::vector<unsigned char> h160Vec(h160.begin(), h160.end());
        const uint32_t lockHeight = 350;

        std::string htlcJson = strprintf(R"({
            "basic": {
                "Hash": {"role": "hash160", "mode": "htlc-equal", "inputs": [{"name": "hash160", "type": "hash160", "value": "%s"}]},
                "Recip": {"role": "check-signature-verification", "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]},
                "Wait": {"role": "lock-time", "inputs": [{"name": "Lock-Until", "type": "timestamp-or-block-height", "value": %u}]},
                "Sender": {"role": "check-signature-verification", "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]}
            },
            "condition": {
                "HTLC": {
                    "role": "if-condition",
                    "expressions": [{"type": "basic", "name": "Hash"}],
                    "true": [{"type": "basic", "name": "Recip"}],
                    "false": [{"type": "basic", "name": "Wait"}, {"type": "basic", "name": "Sender"}]
                }
            },
            "contract": {"HTLC": {"actions": [{"type": "condition", "name": "HTLC"}]}},
            "active_contract": "HTLC"
        })", HexStr(h160Vec), pkHex[0], lockHeight, pkHex[1]);

        std::string err;
        CScript htlcScript = CMescal::Compile(htlcJson, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);

        // Recipient immediate claim with nLockTime = 0 (< 350) MUST succeed
        CMutableTransaction txClaim;
        txClaim.vin.push_back(CTxIn(COutPoint(uint256S("31"), 0), CScript(), CTxIn::SEQUENCE_FINAL));
        txClaim.vout.push_back(CTxOut(5 * COIN, CScript() << OP_TRUE));
        uint256 hClaim = SignatureHash(htlcScript, txClaim, 0, SIGHASH_ALL, 5 * COIN, SIGVERSION_BASE);
        std::vector<unsigned char> claimSig;
        BOOST_REQUIRE(keys[0].Sign(hClaim, claimSig));
        claimSig.push_back((unsigned char)SIGHASH_ALL);
        txClaim.vin[0].scriptSig = CScript() << OP_1 << claimSig << preimageVec;
        CTransaction txClaimConst(txClaim);
        BOOST_CHECK_MESSAGE(VerifyScript(txClaim.vin[0].scriptSig, htlcScript, &txClaimConst.vin[0].scriptWitness, flags,
                                         TransactionSignatureChecker(&txClaimConst, 0, 5 * COIN), &serror),
                            ScriptErrorString(serror));

        // Sender refund at 349 must fail; at 350 succeeds
        CMutableTransaction txRefund;
        txRefund.nLockTime = lockHeight - 1;
        txRefund.vin.push_back(CTxIn(COutPoint(uint256S("32"), 0), CScript(), CTxIn::SEQUENCE_FINAL - 1));
        txRefund.vout.push_back(CTxOut(5 * COIN, CScript() << OP_TRUE));
        uint256 hRefundEarly = SignatureHash(htlcScript, txRefund, 0, SIGHASH_ALL, 5 * COIN, SIGVERSION_BASE);
        std::vector<unsigned char> refSig;
        BOOST_REQUIRE(keys[1].Sign(hRefundEarly, refSig));
        refSig.push_back((unsigned char)SIGHASH_ALL);
        txRefund.vin[0].scriptSig = CScript() << OP_1 << refSig << OP_0;
        CTransaction txRefundEarlyConst(txRefund);
        BOOST_CHECK(!VerifyScript(txRefund.vin[0].scriptSig, htlcScript, &txRefundEarlyConst.vin[0].scriptWitness, flags,
                                  TransactionSignatureChecker(&txRefundEarlyConst, 0, 5 * COIN), &serror));

        txRefund.nLockTime = lockHeight;
        uint256 hRefundOk = SignatureHash(htlcScript, txRefund, 0, SIGHASH_ALL, 5 * COIN, SIGVERSION_BASE);
        refSig.clear();
        BOOST_REQUIRE(keys[1].Sign(hRefundOk, refSig));
        refSig.push_back((unsigned char)SIGHASH_ALL);
        txRefund.vin[0].scriptSig = CScript() << OP_1 << refSig << OP_0;
        CTransaction txRefundOkConst(txRefund);
        BOOST_CHECK_MESSAGE(VerifyScript(txRefund.vin[0].scriptSig, htlcScript, &txRefundOkConst.vin[0].scriptWitness, flags,
                                         TransactionSignatureChecker(&txRefundOkConst, 0, 5 * COIN), &serror),
                            ScriptErrorString(serror));
    }

    // 4. Reject malformed keys, m>n / n>20 / sigs!=n, out-of-range numbers, forbidden IF expressions, empty branches/actions
    const std::string offCurvePk = "03de76ef1234a567bcde0123ef5678cd12345678ab12345678cd12345678ef1237";
    const std::vector<std::string> invalidContracts = {
        // Explicit verify=true inside IF expression
        strprintf(R"({"basic":{"S":{"role":"check-signature-verification","verify":true,"inputs":[{"name":"Pubkey","type":"pubkey","value":"%s"}]},"O":{"role":"number","inputs":[{"name":"Value","type":"number","value":1}]}},"condition":{"C":{"role":"if-condition","expressions":[{"type":"basic","name":"S"}],"true":[{"type":"basic","name":"O"}]}},"contract":{"X":{"actions":[{"type":"condition","name":"C"}]}},"active_contract":"X"})", pkHex[0]),
        // Off-curve pubkey in check-signature-verification
        strprintf(R"({"basic":{"S":{"role":"check-signature-verification","inputs":[{"name":"Pubkey","type":"pubkey","value":"%s"}]}},"contract":{"X":{"actions":[{"type":"basic","name":"S"}]}},"active_contract":"X"})", offCurvePk),
        // Invalid pubkey hex / short pubkey
        R"({"basic":{"S":{"role":"check-signature-verification","inputs":[{"name":"Pubkey","type":"pubkey","value":"nothex00"}]}},"contract":{"X":{"actions":[{"type":"basic","name":"S"}]}},"active_contract":"X"})",
        // Invalid pubkeyhash in equalverify-checksig
        R"({"basic":{"P":{"role":"equalverify-checksig","inputs":[{"name":"PubkeyHash","type":"pubkeyhash","value":"abcd"}]}},"contract":{"X":{"actions":[{"type":"basic","name":"P"}]}},"active_contract":"X"})",
        // Multisig m > n (3-of-2)
        strprintf(R"({"basic":{"M":{"role":"multi-signature","inputs":[{"name":"m","type":"number","value":3},{"name":"n","type":"number","value":2},{"name":"Signatures","type":"array","value":["%s","%s"]}]}},"contract":{"X":{"actions":[{"type":"basic","name":"M"}]}},"active_contract":"X"})", pkHex[0], pkHex[1]),
        // Multisig Signatures length mismatch (n=3, 2 keys)
        strprintf(R"({"basic":{"M":{"role":"multi-signature","inputs":[{"name":"m","type":"number","value":2},{"name":"n","type":"number","value":3},{"name":"Signatures","type":"array","value":["%s","%s"]}]}},"contract":{"X":{"actions":[{"type":"basic","name":"M"}]}},"active_contract":"X"})", pkHex[0], pkHex[1]),
        // Number outside 4-byte CScriptNum range
        R"({"basic":{"N":{"role":"number","inputs":[{"name":"Value","type":"number","value":2147483648}]}},"contract":{"X":{"actions":[{"type":"basic","name":"N"}]}},"active_contract":"X"})",
        R"({"basic":{"N":{"role":"number","inputs":[{"name":"Value","type": "number","value":-2147483648}]}},"contract":{"X":{"actions":[{"type":"basic","name":"N"}]}},"active_contract":"X"})",
        // Non-boolean roles inside IF expressions: lock-time, drop, hash-equalverify
        R"({"basic":{"L":{"role":"lock-time","inputs":[{"name":"Lock-Until","type":"timestamp-or-block-height","value":100}]},"O":{"role":"number","inputs":[{"name":"Value","type":"number","value":1}]}},"condition":{"C":{"role":"if-condition","expressions":[{"type":"basic","name":"L"}],"true":[{"type":"basic","name":"O"}]}},"contract":{"X":{"actions":[{"type":"condition","name":"C"}]}},"active_contract":"X"})",
        R"({"basic":{"D":{"role":"drop"},"O":{"role":"number","inputs":[{"name":"Value","type":"number","value":1}]}},"condition":{"C":{"role":"if-condition","expressions":[{"type":"basic","name":"D"}],"true":[{"type":"basic","name":"O"}]}},"contract":{"X":{"actions":[{"type":"condition","name":"C"}]}},"active_contract":"X"})",
        R"({"basic":{"H":{"role":"hash160","mode":"hash-equalverify","inputs":[{"name":"hash160","type":"hash160","value":"b5a9c9f285d893ce71ab9de8f5c09d765ee982ba"}]},"O":{"role":"number","inputs":[{"name":"Value","type":"number","value":1}]}},"condition":{"C":{"role":"if-condition","expressions":[{"type":"basic","name":"H"}],"true":[{"type":"basic","name":"O"}]}},"contract":{"X":{"actions":[{"type":"condition","name":"C"}]}},"active_contract":"X"})",
        // Empty actions, empty expressions, both empty true+false branches
        R"({"contract":{"X":{"actions":[]}},"active_contract":"X"})",
        R"({"basic":{"O":{"role":"number","inputs":[{"name":"Value","type":"number","value":1}]}},"condition":{"C":{"role":"if-condition","expressions":[],"true":[{"type":"basic","name":"O"}]}},"contract":{"X":{"actions":[{"type":"condition","name":"C"}]}},"active_contract":"X"})",
        R"({"basic":{"O":{"role":"number","inputs":[{"name":"Value","type":"number","value":1}]}},"condition":{"C":{"role":"if-condition","expressions":[{"type":"basic","name":"O"}],"true":[],"false":[]}},"contract":{"X":{"actions":[{"type":"condition","name":"C"}]}},"active_contract":"X"})"
    };

    for (const std::string& badJson : invalidContracts) {
        std::string err;
        CScript badScript = CMescal::Compile(badJson, err);
        BOOST_CHECK_MESSAGE(!err.empty(), "Expected error for: " + badJson);
        BOOST_CHECK_MESSAGE(badScript.empty(), "Expected empty script for: " + badJson);
    }

    // Valid max 4-byte CScriptNum (2147483647) compiles cleanly
    {
        std::string err;
        CScript okScript = CMescal::Compile(R"({"basic":{"N":{"role":"number","inputs":[{"name":"Value","type":"number","value":2147483647}]}},"contract":{"X":{"actions":[{"type":"basic","name":"N"}]}},"active_contract":"X"})", err);
        BOOST_CHECK_MESSAGE(err.empty(), err);
        BOOST_CHECK(!okScript.empty());
    }
}

namespace {
class CodesepProbeChecker : public TapscriptSignatureChecker {
public:
    using TapscriptSignatureChecker::TapscriptSignatureChecker;
    mutable std::vector<uint32_t> observedCodesepPositions;
    bool CheckSig(const std::vector<unsigned char>& vchSig, const std::vector<unsigned char>& vchPubKey, const CScript& scriptCode, SigVersion sigversion) const override {
        return CheckSig(vchSig, vchPubKey, scriptCode, sigversion, SCRIPT_VERIFY_NONE);
    }
    bool CheckSig(const std::vector<unsigned char>& vchSig, const std::vector<unsigned char>& vchPubKey, const CScript& scriptCode, SigVersion sigversion, unsigned int flags) const override {
        if (sigversion == SIGVERSION_TAPSCRIPT && vchPubKey.size() == 32 && !vchSig.empty()) {
            observedCodesepPositions.push_back(GetCodesepPos());
            return true;
        }
        return TapscriptSignatureChecker::CheckSig(vchSig, vchPubKey, scriptCode, sigversion, flags);
    }
};
} // namespace

BOOST_AUTO_TEST_CASE(tapscript_bip342_hardening_test)
{
    ECCVerifyHandle handle;
    CKey ecdsaKey;
    ecdsaKey.MakeNewKey(true);
    std::vector<unsigned char> xonlyP(32, 0x07);
    CXOnlyPubKey internalXOnly(xonlyP.data(), 32);
    uint8_t leafVersion = 0xc0;

    auto makeTaprootForLeaf = [&](const CScript& leafScript, std::vector<unsigned char>& leafBytesOut, std::vector<unsigned char>& ctrlOut, CScript& spkOut) {
        leafBytesOut.assign(leafScript.begin(), leafScript.end());
        unsigned char tagHash[32];
        CSHA256 shaTag;
        shaTag.Write((const unsigned char*)"TapLeaf", 7);
        shaTag.Finalize(tagHash);

        CDataStream ssLeaf(SER_NETWORK, PROTOCOL_VERSION);
        ssLeaf << leafVersion << leafScript;
        CSHA256 shaLeaf;
        shaLeaf.Write(tagHash, 32);
        shaLeaf.Write(tagHash, 32);
        shaLeaf.Write((const unsigned char*)&ssLeaf[0], ssLeaf.size());
        uint256 merkleRoot;
        shaLeaf.Finalize(merkleRoot.begin());

        bool parity = false;
        CPubKey outPk = internalXOnly.CreateTapTweak(&merkleRoot, &parity);
        BOOST_REQUIRE(outPk.IsValid());
        CXOnlyPubKey outXOnly(outPk);
        spkOut = CScript() << OP_1 << ToByteVector(outXOnly);
        ctrlOut.assign(33, 0);
        ctrlOut[0] = leafVersion | (parity ? 1 : 0);
        memcpy(ctrlOut.data() + 1, internalXOnly.begin(), 32);
    };

    const unsigned int flags = SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_DERSIG | SCRIPT_VERIFY_LOW_S | SCRIPT_VERIFY_STRICTENC | SCRIPT_VERIFY_WITNESS | SCRIPT_VERIFY_TAPROOT;
    ScriptError serror = SCRIPT_ERR_OK;

    // 1. M-07: Empty pubkey in Tapscript (OP_CHECKSIG and OP_CHECKSIGADD) must fail with SCRIPT_ERR_TAPSCRIPT_EMPTY_PUBKEY
    {
        CScript leafEmptyPk = CScript() << OP_DROP << OP_CHECKSIG;
        std::vector<unsigned char> leafBytes, ctrl;
        CScript spk;
        makeTaprootForLeaf(leafEmptyPk, leafBytes, ctrl, spk);

        CMutableTransaction mtx;
        mtx.vin.emplace_back(COutPoint(uint256S("01"), 0));
        mtx.vin[0].scriptWitness.stack = {{}, {}, {}, leafBytes, ctrl};
        mtx.vout.emplace_back(COIN, CScript() << OP_TRUE);
        CTransaction txConst(mtx);
        PrecomputedTransactionData precom(txConst);
        precom.Init(txConst, {CTxOut(COIN, spk)});
        BOOST_CHECK(!VerifyScript(mtx.vin[0].scriptSig, spk, &txConst.vin[0].scriptWitness, flags,
                                  TransactionSignatureChecker(&txConst, 0, COIN, precom), &serror));
        BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_TAPSCRIPT_EMPTY_PUBKEY);

        CScript leafCsaEmptyPk = CScript() << OP_0 << OP_SWAP << OP_0 << OP_CHECKSIGADD << OP_EQUAL;
        makeTaprootForLeaf(leafCsaEmptyPk, leafBytes, ctrl, spk);
        CMutableTransaction mtx2;
        mtx2.vin.emplace_back(COutPoint(uint256S("02"), 0));
        mtx2.vin[0].scriptWitness.stack = {{}, {}, leafBytes, ctrl};
        mtx2.vout.emplace_back(COIN, CScript() << OP_TRUE);
        CTransaction tx2Const(mtx2);
        PrecomputedTransactionData precom2(tx2Const);
        precom2.Init(tx2Const, {CTxOut(COIN, spk)});
        BOOST_CHECK(!VerifyScript(mtx2.vin[0].scriptSig, spk, &tx2Const.vin[0].scriptWitness, flags,
                                  TransactionSignatureChecker(&tx2Const, 0, COIN, precom2), &serror));
        BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_TAPSCRIPT_EMPTY_PUBKEY);
    }

    // 2. M-07: OP_CHECKSIGADD enforces CheckSignatureEncoding (SCRIPT_VERIFY_DERSIG) on 33-byte ECDSA pubkey
    {
        CScript leafCsaEcdsa = CScript() << OP_0 << ToByteVector(ecdsaKey.GetPubKey()) << OP_CHECKSIGADD << OP_0 << OP_EQUAL;
        std::vector<unsigned char> leafBytes, ctrl;
        CScript spk;
        makeTaprootForLeaf(leafCsaEcdsa, leafBytes, ctrl, spk);

        std::vector<unsigned char> nonDerSig{0xde, 0xad, 0xbe, 0xef, 0x01};
        CMutableTransaction mtx;
        mtx.vin.emplace_back(COutPoint(uint256S("03"), 0));
        mtx.vin[0].scriptWitness.stack = {nonDerSig, leafBytes, ctrl};
        mtx.vout.emplace_back(COIN, CScript() << OP_TRUE);
        CTransaction txConst(mtx);
        PrecomputedTransactionData precom(txConst);
        precom.Init(txConst, {CTxOut(COIN, spk)});
        BOOST_CHECK(!VerifyScript(mtx.vin[0].scriptSig, spk, &txConst.vin[0].scriptWitness, flags,
                                  TransactionSignatureChecker(&txConst, 0, COIN, precom), &serror));
        BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_SIG_DER);
    }

    // 3. H-05: BIP342 validation weight budget (50 + serialized witness size) rejects excessive non-empty OP_CHECKSIGADD ops
    {
        std::vector<unsigned char> sig64(64, 0x11);
        std::vector<unsigned char> xonly32(32, 0x22);
        CScript denseLeaf = CScript() << xonly32 << OP_0;
        // stack: [sig64, xonly32, acc]
        for (int i = 0; i < 5; ++i) {
            denseLeaf << OP_2 << OP_PICK << OP_SWAP << OP_2 << OP_PICK << OP_CHECKSIGADD; // costs 50 each; compact 6 bytes per loop in leaf
        }
        denseLeaf << OP_2DROP << OP_DROP << OP_TRUE;
        std::vector<unsigned char> leafBytes, ctrl;
        CScript spk;
        makeTaprootForLeaf(denseLeaf, leafBytes, ctrl, spk);

        CMutableTransaction mtx;
        mtx.vin.emplace_back(COutPoint(uint256S("04"), 0));
        mtx.vin[0].scriptWitness.stack = {sig64, leafBytes, ctrl};
        mtx.vout.emplace_back(COIN, CScript() << OP_TRUE);
        const int64_t witnessBudget = 50 + static_cast<int64_t>(::GetSerializeSize(mtx.vin[0].scriptWitness.stack, SER_NETWORK, PROTOCOL_VERSION));
        BOOST_REQUIRE_LT(witnessBudget, 5 * 50);

        CTransaction txConst(mtx);
        PrecomputedTransactionData precom(txConst);
        precom.Init(txConst, {CTxOut(COIN, spk)});
        CodesepProbeChecker checker(&txConst, 0, COIN, precom, uint256(), 0xffffffff);
        std::vector<std::vector<unsigned char>> stack{sig64};
        BOOST_CHECK(!EvalScript(stack, denseLeaf, flags, checker, SIGVERSION_TAPSCRIPT, &serror, witnessBudget));
        BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_TAPSCRIPT_VALIDATION_WEIGHT);
    }

    // 4. M-07: OP_CODESEPARATOR inside SIGVERSION_TAPSCRIPT updates codesep_pos to exact 0-based opcode position
    {
        std::vector<unsigned char> sig64(64, 0xaa);
        std::vector<unsigned char> xonly32(32, 0x33);
        CScript sepLeaf = CScript() << OP_NOP << OP_CODESEPARATOR << xonly32 << OP_CHECKSIGVERIFY
                                    << OP_NOP << OP_CODESEPARATOR << xonly32 << OP_CHECKSIG;
        CMutableTransaction mtx;
        mtx.vin.emplace_back(COutPoint(uint256S("05"), 0));
        mtx.vout.emplace_back(COIN, CScript() << OP_TRUE);
        CTransaction txConst(mtx);
        PrecomputedTransactionData precom(txConst);
        CodesepProbeChecker checker(&txConst, 0, COIN, precom, uint256S("77"), 0xffffffff);
        std::vector<std::vector<unsigned char>> stack{sig64, sig64};
        BOOST_CHECK(EvalScript(stack, sepLeaf, flags, checker, SIGVERSION_TAPSCRIPT, &serror, 1000));
        BOOST_REQUIRE_EQUAL(checker.observedCodesepPositions.size(), 2U);
        BOOST_CHECK_EQUAL(checker.observedCodesepPositions[0], 1U);
        BOOST_CHECK_EQUAL(checker.observedCodesepPositions[1], 5U);
    }
}

BOOST_AUTO_TEST_CASE(mescal_taproot_bip341_and_policy_phase2_test)
{
    ECCVerifyHandle handle;

    // 1. H-15: BIP 341 Strict Taproot Sighash (SCRIPT_VERIFY_TAPROOT_BIP341) vs Legacy Sighash
    {
        secp256k1_context* ctx = secp256k1_context_create(SECP256K1_CONTEXT_SIGN | SECP256K1_CONTEXT_VERIFY);
        BOOST_REQUIRE(ctx != nullptr);

        CKey privKey;
        privKey.MakeNewKey(true);
        secp256k1_keypair keypair;
        BOOST_REQUIRE_EQUAL(secp256k1_keypair_create(ctx, &keypair, privKey.begin()), 1);
        secp256k1_xonly_pubkey xonlyPk;
        BOOST_REQUIRE_EQUAL(secp256k1_keypair_xonly_pub(ctx, &xonlyPk, nullptr, &keypair), 1);
        unsigned char xonly32[32];
        BOOST_REQUIRE_EQUAL(secp256k1_xonly_pubkey_serialize(ctx, xonly32, &xonlyPk), 1);
        CXOnlyPubKey outXOnly(xonly32, 32);
        const CScript tapSpk = CScript() << OP_1 << ToByteVector(outXOnly);

        auto computeKeyPathBip341Sighash = [&](const CTransaction& tx, unsigned int nIn, uint8_t hashType, const PrecomputedTransactionData& cache, bool fIncludeInputIdx) -> uint256 {
            unsigned char tagHash[32];
            CSHA256 shaTag;
            shaTag.Write((const unsigned char*)"TapSighash", 10);
            shaTag.Finalize(tagHash);

            CSHA256 sha;
            sha.Write(tagHash, 32);
            sha.Write(tagHash, 32);
            uint8_t epoch = 0;
            sha.Write(&epoch, 1);
            sha.Write(&hashType, 1);
            unsigned char buf[4];
            WriteLE32(buf, tx.nVersion);
            sha.Write(buf, 4);
            WriteLE32(buf, tx.nLockTime);
            sha.Write(buf, 4);

            const bool acp = (hashType & SIGHASH_ANYONECANPAY) != 0;
            const uint8_t outType = (hashType == SIGHASH_DEFAULT) ? SIGHASH_ALL : (hashType & 0x1f);
            if (!acp) {
                sha.Write(cache.hashPrevoutsSingle.begin(), 32);
                sha.Write(cache.hashSpentAmounts.begin(), 32);
                sha.Write(cache.hashSpentScripts.begin(), 32);
                sha.Write(cache.hashSequenceSingle.begin(), 32);
            }
            if (outType != SIGHASH_NONE && outType != SIGHASH_SINGLE) {
                sha.Write(cache.hashOutputsSingle.begin(), 32);
            }
            uint8_t spendType = 0; // key-path
            sha.Write(&spendType, 1);
            if (!acp && fIncludeInputIdx) {
                WriteLE32(buf, nIn);
                sha.Write(buf, 4);
            }
            if (acp) {
                sha.Write(tx.vin[nIn].prevout.hash.begin(), 32);
                WriteLE32(buf, tx.vin[nIn].prevout.n);
                sha.Write(buf, 4);
                unsigned char amt[8];
                WriteLE64(amt, cache.spentOutputs[nIn].nValue);
                sha.Write(amt, 8);
                CDataStream stream(SER_NETWORK, PROTOCOL_VERSION);
                stream << static_cast<const CScriptBase&>(cache.spentOutputs[nIn].scriptPubKey);
                sha.Write((const unsigned char*)&stream[0], stream.size());
                WriteLE32(buf, tx.vin[nIn].nSequence);
                sha.Write(buf, 4);
            }
            if (outType == SIGHASH_SINGLE) {
                CSHA256 ssOut;
                CDataStream stream(SER_NETWORK, PROTOCOL_VERSION);
                stream << tx.vout[nIn];
                ssOut.Write((const unsigned char*)&stream[0], stream.size());
                uint256 hOut;
                ssOut.Finalize(hOut.begin());
                sha.Write(hOut.begin(), 32);
            }
            uint256 res;
            sha.Finalize(res.begin());
            return res;
        };

        auto signKeyPath = [&](const uint256& msg) -> std::vector<unsigned char> {
            std::vector<unsigned char> sig(64);
            BOOST_REQUIRE_EQUAL(secp256k1_schnorrsig_sign32(ctx, sig.data(), msg.begin(), &keypair, nullptr), 1);
            return sig;
        };

        CMutableTransaction mtx;
        mtx.nVersion = 2;
        mtx.vin.emplace_back(COutPoint(GetRandHash(), 0));
        mtx.vin.emplace_back(COutPoint(GetRandHash(), 1));
        mtx.vout.emplace_back(CTxOut(5 * COIN, CScript() << OP_TRUE));
        const CTransaction tx(mtx);
        PrecomputedTransactionData precom(tx);
        precom.Init(tx, {CTxOut(3 * COIN, tapSpk), CTxOut(3 * COIN, tapSpk)});

        const unsigned int flagsBip341 = SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_WITNESS | SCRIPT_VERIFY_TAPROOT | SCRIPT_VERIFY_TAPROOT_BIP341;
        ScriptError serror = SCRIPT_ERR_OK;

        // 1a. 64-byte SIGHASH_DEFAULT (0x00) passes under BIP 341
        {
            const uint256 hDef = computeKeyPathBip341Sighash(tx, 1, SIGHASH_DEFAULT, precom, true);
            const std::vector<unsigned char> sig64 = signKeyPath(hDef);
            CMutableTransaction mtxRun(tx);
            mtxRun.vin[1].scriptWitness.stack = {sig64};
            CTransaction txRun(mtxRun);
            BOOST_CHECK(VerifyScript(txRun.vin[1].scriptSig, tapSpk, &txRun.vin[1].scriptWitness, flagsBip341,
                TransactionSignatureChecker(&txRun, 1, 3 * COIN, precom), &serror));
        }

        // 1b. 65-byte SIGHASH_ALL (0x01) passes under BIP 341, whereas 65-byte explicit 0x00 MUST fail
        {
            const uint256 hAll = computeKeyPathBip341Sighash(tx, 0, SIGHASH_ALL, precom, true);
            std::vector<unsigned char> sigAll = signKeyPath(hAll);
            sigAll.push_back((unsigned char)SIGHASH_ALL);
            CMutableTransaction mtxRun(tx);
            mtxRun.vin[0].scriptWitness.stack = {sigAll};
            CTransaction txRun(mtxRun);
            BOOST_CHECK(VerifyScript(txRun.vin[0].scriptSig, tapSpk, &txRun.vin[0].scriptWitness, flagsBip341,
                TransactionSignatureChecker(&txRun, 0, 3 * COIN, precom), &serror));

            // Invalid explicit 0x00 in 65-byte sig must fail BIP 341
            const uint256 hDef = computeKeyPathBip341Sighash(tx, 0, SIGHASH_DEFAULT, precom, true);
            std::vector<unsigned char> sigBad65 = signKeyPath(hDef);
            sigBad65.push_back((unsigned char)SIGHASH_DEFAULT);
            mtxRun.vin[0].scriptWitness.stack = {sigBad65};
            CTransaction txBad65(mtxRun);
            BOOST_CHECK(!VerifyScript(txBad65.vin[0].scriptSig, tapSpk, &txBad65.vin[0].scriptWitness, flagsBip341,
                TransactionSignatureChecker(&txBad65, 0, 3 * COIN, precom), &serror));
        }

        // 1c. 65-byte SIGHASH_ALL|ANYONECANPAY (0x81) passes (input_index omitted per BIP 341), whereas 0x04 fails
        {
            const uint256 hAcp = computeKeyPathBip341Sighash(tx, 0, SIGHASH_ALL | SIGHASH_ANYONECANPAY, precom, true);
            std::vector<unsigned char> sigAcp = signKeyPath(hAcp);
            sigAcp.push_back((unsigned char)(SIGHASH_ALL | SIGHASH_ANYONECANPAY));
            CMutableTransaction mtxRun(tx);
            mtxRun.vin[0].scriptWitness.stack = {sigAcp};
            CTransaction txRun(mtxRun);
            BOOST_CHECK(VerifyScript(txRun.vin[0].scriptSig, tapSpk, &txRun.vin[0].scriptWitness, flagsBip341,
                TransactionSignatureChecker(&txRun, 0, 3 * COIN, precom), &serror));

            std::vector<unsigned char> sigInvalidType = sigAcp;
            sigInvalidType.back() = 0x04;
            mtxRun.vin[0].scriptWitness.stack = {sigInvalidType};
            CTransaction txInvalidType(mtxRun);
            BOOST_CHECK(!VerifyScript(txInvalidType.vin[0].scriptSig, tapSpk, &txInvalidType.vin[0].scriptWitness, flagsBip341,
                TransactionSignatureChecker(&txInvalidType, 0, 3 * COIN, precom), &serror));
        }

        // 1d. SIGHASH_SINGLE with nIn >= vout.size() fails, and missing m_spent_outputs_ready fails
        {
            const uint256 hSingle = computeKeyPathBip341Sighash(tx, 0, SIGHASH_SINGLE, precom, true);
            std::vector<unsigned char> sigSingle = signKeyPath(hSingle);
            sigSingle.push_back((unsigned char)SIGHASH_SINGLE);
            CMutableTransaction mtxRun(tx);
            mtxRun.vin[1].scriptWitness.stack = {sigSingle}; // input 1 >= vout.size() (1)
            CTransaction txRun(mtxRun);
            BOOST_CHECK(!VerifyScript(txRun.vin[1].scriptSig, tapSpk, &txRun.vin[1].scriptWitness, flagsBip341,
                TransactionSignatureChecker(&txRun, 1, 3 * COIN, precom), &serror));

            PrecomputedTransactionData uninitPrecom(tx); // m_spent_outputs_ready == false
            const uint256 hDef = computeKeyPathBip341Sighash(tx, 0, SIGHASH_DEFAULT, precom, true);
            mtxRun.vin[0].scriptWitness.stack = {signKeyPath(hDef)};
            CTransaction txNoSpent(mtxRun);
            BOOST_CHECK(!VerifyScript(txNoSpent.vin[0].scriptSig, tapSpk, &txNoSpent.vin[0].scriptWitness, flagsBip341,
                TransactionSignatureChecker(&txNoSpent, 0, 3 * COIN, uninitPrecom), &serror));
        }

        // 1e. Legacy non-BIP341 sighash (hashType=0x01 with input_index) on 64-byte sig MUST fail under BIP 341 & mandatory flags
        {
            const uint256 hLeg = computeKeyPathBip341Sighash(tx, 1, SIGHASH_ALL, precom, true);
            CMutableTransaction mtxRun(tx);
            mtxRun.vin[1].scriptWitness.stack = {signKeyPath(hLeg)};
            CTransaction txLeg(mtxRun);
            BOOST_CHECK(!VerifyScript(txLeg.vin[1].scriptSig, tapSpk, &txLeg.vin[1].scriptWitness, MANDATORY_SCRIPT_VERIFY_FLAGS,
                TransactionSignatureChecker(&txLeg, 1, 3 * COIN, precom), &serror));
            BOOST_CHECK(!VerifyScript(txLeg.vin[1].scriptSig, tapSpk, &txLeg.vin[1].scriptWitness, flagsBip341,
                TransactionSignatureChecker(&txLeg, 1, 3 * COIN, precom), &serror));
        }

        secp256k1_context_destroy(ctx);
    }

    // 2. M-12: Remove 0xb1 dust bypass, enforce MAX_P2SH_SIGOPS on P2SH MESCAL scripts, and 5-byte CLTV CScriptNum
    {
        CKey k;
        k.MakeNewKey(true);
        const CPubKey pk = k.GetPubKey();

        // 2a. Arbitrary 0xb1 (OP_CLTV) non-ADAM dust output MUST be rejected as "dust"
        CMutableTransaction mtxDust;
        mtxDust.vin.emplace_back(COutPoint(GetRandHash(), 0));
        CScript nonAdamCltv = CScript() << CScriptNum(500000000LL) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                        << ToByteVector(pk) << OP_CHECKSIG;
        BOOST_REQUIRE_GT(nonAdamCltv.size(), 10U);
        mtxDust.vout.emplace_back(100, nonAdamCltv); // 100 sat < GetDustThreshold
        std::string dustReason;
        BOOST_CHECK(!IsStandardTx(CTransaction(mtxDust), dustReason));
        BOOST_CHECK_EQUAL(dustReason, "dust");

        // 2b. P2SH wrapping a TX_MESCAL_CONTRACT with > MAX_P2SH_SIGOPS (16 OP_CHECKSIGs) rejected by AreInputsStandard
        CScript heavyMescalRedeem;
        for (int i = 0; i < 15; ++i) {
            heavyMescalRedeem << ToByteVector(pk) << OP_CHECKSIGVERIFY;
        }
        heavyMescalRedeem << ToByteVector(pk) << OP_CHECKSIG;
        std::string heavyErr;
        CMescal::Decompile(heavyMescalRedeem, heavyErr);
        BOOST_REQUIRE_MESSAGE(heavyErr.empty(), heavyErr);
        txnouttype mType = TX_NONSTANDARD;
        std::vector<std::vector<unsigned char>> mSols;
        BOOST_REQUIRE(Solver(heavyMescalRedeem, mType, mSols));
        BOOST_REQUIRE_EQUAL(mType, TX_MESCAL_CONTRACT);
        BOOST_REQUIRE_GT(heavyMescalRedeem.GetSigOpCount(true), MAX_P2SH_SIGOPS);

        const COutPoint p2shOut(GetRandHash(), 0);
        CCoinsView coinsDummy;
        CCoinsViewCache view(&coinsDummy);
        view.AddCoin(p2shOut, Coin(CTxOut(COIN, GetScriptForDestination(CScriptID(heavyMescalRedeem))), 1, false, false), false);
        CMutableTransaction mtxSpendP2SH;
        std::vector<unsigned char> redeemBytes(heavyMescalRedeem.begin(), heavyMescalRedeem.end());
        CScript sigScript;
        for (int i = 0; i < 16; ++i) sigScript << std::vector<unsigned char>(64, 0x01);
        sigScript << redeemBytes;
        mtxSpendP2SH.vin.emplace_back(p2shOut, sigScript);
        mtxSpendP2SH.vout.emplace_back(COIN - 1000, CScript() << OP_TRUE);
        BOOST_CHECK(!AreInputsStandard(CTransaction(mtxSpendP2SH), view));

        // 2c. 5-byte CLTV CScriptNum (2500000000LL > INT32_MAX, year ~2049) parses cleanly across CoinLock, PoWLock, and MESCAL
        const int64_t lock5B = 2500000000LL;
        BOOST_REQUIRE_EQUAL(CScriptNum::serialize(lock5B).size(), 5U);

        CScript coinLock5B = CScript() << ToByteVector(pk) << OP_DROP
                                       << CScriptNum(lock5B) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                       << OP_DUP << OP_HASH160 << ToByteVector(pk.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
        CPubKey parsedPk;
        int64_t parsedLock = 0;
        CKeyID parsedKeyId;
        BOOST_CHECK(MatchCoinLockRegistration(coinLock5B, parsedPk, parsedLock, parsedKeyId));
        BOOST_CHECK_EQUAL(parsedLock, lock5B);

        std::vector<unsigned char> nonce(4, 0x01);
        uint256 ch = GetRandHash();
        CScript powLock5B = CScript() << nonce << std::vector<unsigned char>(ch.begin(), ch.end())
                                      << ToByteVector(pk) << OP_DROP << OP_DROP << OP_DROP
                                      << CScriptNum(lock5B) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                      << OP_DUP << OP_HASH160 << ToByteVector(pk.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
        std::vector<unsigned char> pNonce;
        uint256 pCh;
        int64_t powParsedLock = 0;
        BOOST_CHECK(MatchPoWLockRegistration(powLock5B, pNonce, pCh, parsedPk, powParsedLock, parsedKeyId));
        BOOST_CHECK_EQUAL(powParsedLock, lock5B);

        CScript mescalLock5B = CScript() << CScriptNum(lock5B) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                         << ToByteVector(pk) << OP_CHECKSIG;
        std::string decompErr;
        CMescal::Decompile(mescalLock5B, decompErr);
        BOOST_CHECK_MESSAGE(decompErr.empty(), decompErr);
    }
}

BOOST_AUTO_TEST_CASE(taproot_branch_lex_ecdsa_sigcache_and_mescal_hardening_test)
{
    // 1. Bip-341 ComputeTapBranchHash must use byte-order memcmp, not uint256::operator< (MSB-first vs LSB-first),
    //    and VerifyScript must preserve CachingTransactionSignatureChecker for ECDSA-in-Tapscript.
    CKey internalKey;
    internalKey.MakeNewKey(true);
    CXOnlyPubKey internalXOnly(internalKey.GetPubKey());
    BOOST_REQUIRE(internalXOnly.IsFullyValid());

    CKey ecdsaKey;
    ecdsaKey.MakeNewKey(true);
    const CPubKey ecdsaPk = ecdsaKey.GetPubKey();

    auto tapLeafHashFn = [](const CScript& leafScript) -> uint256 {
        unsigned char tag[32];
        CSHA256 sTag;
        sTag.Write((const unsigned char*)"TapLeaf", 7);
        sTag.Finalize(tag);
        CDataStream ds(SER_NETWORK, PROTOCOL_VERSION);
        ds << static_cast<uint8_t>(0xc0) << leafScript;
        unsigned char res[32];
        CSHA256 s;
        s.Write(tag, 32);
        s.Write(tag, 32);
        s.Write(reinterpret_cast<const unsigned char*>(&ds[0]), ds.size());
        s.Finalize(res);
        return uint256(std::vector<unsigned char>(res, res + 32));
    };

    CScript leafA = CScript() << ToByteVector(ecdsaPk) << OP_CHECKSIG;
    uint256 hashA = tapLeafHashFn(leafA);

    // Find sibling script leafB so hashA[0] vs hashB[0] disagrees with uint256::operator< (high byte hashA[31] vs hashB[31])
    CScript leafB;
    uint256 hashB;
    bool foundDisagreeingPair = false;
    for (int salt = 1; salt < 20000; ++salt) {
        CScript cand = CScript() << CScriptNum(salt) << OP_DROP << OP_TRUE;
        uint256 h = tapLeafHashFn(cand);
        const bool memLess = std::memcmp(hashA.begin(), h.begin(), 32) < 0;
        const bool arithLess = (hashA < h);
        if (memLess != arithLess) {
            leafB = cand;
            hashB = h;
            foundDisagreeingPair = true;
            break;
        }
    }
    BOOST_REQUIRE(foundDisagreeingPair);

    unsigned char tagBr[32];
    CSHA256 sTagBr;
    sTagBr.Write((const unsigned char*)"TapBranch", 9);
    sTagBr.Finalize(tagBr);
    CSHA256 sBr;
    sBr.Write(tagBr, 32);
    sBr.Write(tagBr, 32);
    if (std::memcmp(hashA.begin(), hashB.begin(), 32) < 0) {
        sBr.Write(hashA.begin(), 32);
        sBr.Write(hashB.begin(), 32);
    } else {
        sBr.Write(hashB.begin(), 32);
        sBr.Write(hashA.begin(), 32);
    }
    unsigned char brBytes[32];
    sBr.Finalize(brBytes);
    uint256 merkleRoot(std::vector<unsigned char>(brBytes, brBytes + 32));

    bool parity = false;
    CPubKey qFull = internalXOnly.CreateTapTweak(&merkleRoot, &parity);
    BOOST_REQUIRE(qFull.IsValid());
    CScript tapSpk = GetScriptForDestination(WitnessV1Taproot(CXOnlyPubKey(qFull)));

    std::vector<unsigned char> controlBlock(65);
    controlBlock[0] = 0xc0 | (parity ? 1 : 0);
    std::memcpy(controlBlock.data() + 1, internalXOnly.begin(), 32);
    std::memcpy(controlBlock.data() + 33, hashB.begin(), 32);

    CMutableTransaction txSpend;
    txSpend.nVersion = 2;
    txSpend.vin.emplace_back(COutPoint(GetRandHash(), 0), CScript(), CTxIn::SEQUENCE_FINAL - 1);
    txSpend.vout.emplace_back(4 * COIN, CScript() << OP_TRUE);
    const CTransaction txTmp(txSpend);
    PrecomputedTransactionData precom(txTmp);
    precom.Init(txTmp, {CTxOut(5 * COIN, tapSpk)});

    uint256 bip341TapSighash;
    BOOST_REQUIRE(ComputeTaprootSighash(txTmp, 0, SIGHASH_ALL, SIGVERSION_TAPSCRIPT, precom, bip341TapSighash, &hashA, 0xffffffff));
    std::vector<unsigned char> tapSig;
    BOOST_REQUIRE(ecdsaKey.Sign(bip341TapSighash, tapSig));
    tapSig.push_back(static_cast<unsigned char>(SIGHASH_ALL));

    txSpend.vin[0].scriptWitness.stack = {tapSig, std::vector<unsigned char>(leafA.begin(), leafA.end()), controlBlock};
    const CTransaction txValid(txSpend);
    PrecomputedTransactionData precomValid(txValid);
    precomValid.Init(txValid, {CTxOut(5 * COIN, tapSpk)});

    const unsigned int flagsBip341 = SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_DERSIG | SCRIPT_VERIFY_STRICTENC |
                                     SCRIPT_VERIFY_LOW_S | SCRIPT_VERIFY_WITNESS | SCRIPT_VERIFY_TAPROOT | SCRIPT_VERIFY_TAPROOT_BIP341;
    ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
    CachingTransactionSignatureChecker cacheStore(&txValid, 0, 5 * COIN, true, precomValid);
    BOOST_CHECK_MESSAGE(VerifyScript(txValid.vin[0].scriptSig, tapSpk, &txValid.vin[0].scriptWitness, flagsBip341, cacheStore, &serror), ScriptErrorString(serror));
    // Re-verify using CachingTransactionSignatureChecker store=false (consumes cached entry)
    CachingTransactionSignatureChecker cacheHit(&txValid, 0, 5 * COIN, false, precomValid);
    BOOST_CHECK(VerifyScript(txValid.vin[0].scriptSig, tapSpk, &txValid.vin[0].scriptWitness, flagsBip341, cacheHit, &serror));

    // Legacy SIGVERSION_BASE ECDSA signature inside Tapscript MUST FAIL under SCRIPT_VERIFY_TAPROOT_BIP341
    uint256 legacySighash = SignatureHash(leafA, txValid, 0, SIGHASH_ALL, 5 * COIN, SIGVERSION_BASE);
    std::vector<unsigned char> legacySig;
    BOOST_REQUIRE(ecdsaKey.Sign(legacySighash, legacySig));
    legacySig.push_back(static_cast<unsigned char>(SIGHASH_ALL));
    CMutableTransaction txBad(txSpend);
    txBad.vin[0].scriptWitness.stack = {legacySig, std::vector<unsigned char>(leafA.begin(), leafA.end()), controlBlock};
    const CTransaction txBadConst(txBad);
    PrecomputedTransactionData precomBad(txBadConst);
    precomBad.Init(txBadConst, {CTxOut(5 * COIN, tapSpk)});
    BOOST_CHECK(!VerifyScript(txBadConst.vin[0].scriptSig, tapSpk, &txBadConst.vin[0].scriptWitness, flagsBip341,
                              TransactionSignatureChecker(&txBadConst, 0, 5 * COIN, precomBad), &serror));

    // 2. MESCAL compile/decompile hardening: empty-stack OP_IF preserves stack-input roundtrip,
    //    duplicate OP_ELSE / nested OP_NOTIF / uncompressed miner pubkeys / >520B hash160 are rejected.
    {
        CKey k;
        k.MakeNewKey(false); // 65-byte uncompressed pubkey
        const std::string uncompHex = HexStr(k.GetPubKey());
        const std::string h160Hex = HexStr(ToByteVector(k.GetPubKey().GetID()));
        std::string err;

        CScript badCl = CMescal::Compile(
            "{\"basic\":{\"M\":{\"role\":\"coin-lock-miner\",\"inputs\":[{\"value\":\"" + uncompHex + "\"},{\"value\":100},{\"value\":\"" + h160Hex + "\"}]}},\"contract\":{\"X\":{\"actions\":[{\"type\":\"basic\",\"name\":\"M\"}]}},\"active_contract\":\"X\"}",
            err);
        BOOST_CHECK(badCl.empty() && !err.empty());

        err.clear();
        CScript badPow = CMescal::Compile(
            "{\"basic\":{\"P\":{\"role\":\"pow-miner\",\"inputs\":[{\"value\":\"0102\"},{\"value\":\"abcd\"},{\"value\":\"" + HexStr(ecdsaPk) + "\"},{\"value\":100},{\"value\":\"" + h160Hex + "\"}]}},\"contract\":{\"X\":{\"actions\":[{\"type\":\"basic\",\"name\":\"P\"}]}},\"active_contract\":\"X\"}",
            err);
        BOOST_CHECK(badPow.empty() && !err.empty());

        err.clear();
        std::string hugeHex(1042, 'a'); // 521 bytes
        CScript badHash = CMescal::Compile(
            "{\"basic\":{\"H\":{\"role\":\"hash160\",\"inputs\":[{\"value\":\"" + hugeHex + "\"}]}},\"contract\":{\"X\":{\"actions\":[{\"type\":\"basic\",\"name\":\"H\"}]}},\"active_contract\":\"X\"}",
            err);
        BOOST_CHECK(badHash.empty() && !err.empty());

        err.clear();
        CScript dupElse = CScript() << OP_1 << OP_IF << OP_1 << OP_ELSE << OP_2 << OP_ELSE << OP_3 << OP_ENDIF;
        BOOST_CHECK(CMescal::Decompile(dupElse, err).isNull() && !err.empty());

        err.clear();
        CScript nestedNotIf = CScript() << OP_1 << OP_IF << OP_1 << OP_NOTIF << OP_2 << OP_ENDIF << OP_ENDIF;
        BOOST_CHECK(CMescal::Decompile(nestedNotIf, err).isNull() && !err.empty());

        // Empty-stack OP_IF decompiles to stack-input and compiles back identically without injecting OP_1
        err.clear();
        CScript stackIf = CScript() << OP_IF << OP_2 << OP_ELSE << OP_3 << OP_ENDIF;
        UniValue decomp = CMescal::Decompile(stackIf, err);
        BOOST_CHECK_MESSAGE(err.empty(), err);
        CScript recompiled = CMescal::Compile(decomp.write(), err);
        BOOST_CHECK_MESSAGE(err.empty(), err);
        BOOST_CHECK(recompiled == stackIf);
    }
}

BOOST_AUTO_TEST_CASE(mescal_tapscript_checksigadd_multisig_test)
{
    CKey k0, k1, k2, internalKey;
    k0.MakeNewKey(true);
    k1.MakeNewKey(true);
    k2.MakeNewKey(true);
    internalKey.MakeNewKey(true);

    const CXOnlyPubKey x0(k0.GetPubKey());
    const CXOnlyPubKey x1(k1.GetPubKey());
    const CXOnlyPubKey x2(k2.GetPubKey());
    const CXOnlyPubKey internalXOnly(internalKey.GetPubKey());
    BOOST_REQUIRE(x0.IsFullyValid() && x1.IsFullyValid() && x2.IsFullyValid() && internalXOnly.IsFullyValid());

    const std::string x0Hex = HexStr(ToByteVector(x0));
    const std::string x1Hex = HexStr(ToByteVector(x1));
    const std::string x2Hex = HexStr(ToByteVector(x2));
    const std::string pk0Hex = HexStr(k0.GetPubKey());
    const std::string pk1Hex = HexStr(k1.GetPubKey());
    const std::string pk2Hex = HexStr(k2.GetPubKey());
    const std::string internalHex = HexStr(ToByteVector(internalXOnly));

    const unsigned int strictTapFlags = SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_STRICTENC |
                                        SCRIPT_VERIFY_DERSIG | SCRIPT_VERIFY_LOW_S |
                                        SCRIPT_VERIFY_WITNESS | SCRIPT_VERIFY_TAPROOT | SCRIPT_VERIFY_TAPROOT_BIP341;

    auto computeTapLeafSpk = [&](const CScript& leafScript, uint256& merkleRootOut,
                                 CScript& spkOut, std::vector<unsigned char>& controlBlockOut) {
        const uint8_t leafVersion = 0xc0;
        unsigned char tagHash[32];
        CSHA256 shaTag;
        shaTag.Write((const unsigned char*)"TapLeaf", 7);
        shaTag.Finalize(tagHash);

        CDataStream ssLeaf(SER_NETWORK, PROTOCOL_VERSION);
        ssLeaf << leafVersion << leafScript;

        CSHA256 shaLeaf;
        shaLeaf.Write(tagHash, 32);
        shaLeaf.Write(tagHash, 32);
        shaLeaf.Write((const unsigned char*)&ssLeaf[0], ssLeaf.size());
        shaLeaf.Finalize(merkleRootOut.begin());

        bool parity = false;
        CPubKey outPk = internalXOnly.CreateTapTweak(&merkleRootOut, &parity);
        BOOST_REQUIRE(outPk.IsValid());
        CXOnlyPubKey outXOnly(outPk);
        spkOut = CScript() << OP_1 << ToByteVector(outXOnly);

        controlBlockOut.assign(33, 0);
        controlBlockOut[0] = leafVersion | (parity ? 1 : 0);
        memcpy(controlBlockOut.data() + 1, internalXOnly.begin(), 32);
    };

    // 1. 2-of-3 Tapscript multisig with 32-byte x-only BIP-340 Schnorr pubkeys
    {
        const std::string xOnlyJsonNoTarget = strprintf(R"({
            "basic": {
                "SchnorrMS": {
                    "role": "multi-signature",
                    "inputs": [
                        {"name": "m", "type": "number", "value": 2},
                        {"name": "n", "type": "number", "value": 3},
                        {"name": "Signatures", "type": "array", "value": ["%s", "%s", "%s"]}
                    ]
                }
            },
            "contract": {"TapMS": {"actions": [{"type": "basic", "name": "SchnorrMS"}]}},
            "active_contract": "TapMS"
        })", x0Hex, x1Hex, x2Hex);

        const std::string xOnlyJsonWithTarget = strprintf(R"({
            "target": "tapscript",
            "basic": {
                "SchnorrMS": {
                    "role": "multi-signature",
                    "inputs": [
                        {"name": "m", "type": "number", "value": 2},
                        {"name": "n", "type": "number", "value": 3},
                        {"name": "Signatures", "type": "array", "value": ["%s", "%s", "%s"]}
                    ]
                }
            },
            "contract": {"TapMS": {"actions": [{"type": "basic", "name": "SchnorrMS"}]}},
            "active_contract": "TapMS"
        })", x0Hex, x1Hex, x2Hex);

        // Legacy compiler mode must reject 32-byte x-only keys
        std::string err;
        BOOST_CHECK(CMescal::Compile(xOnlyJsonNoTarget, err).empty() && !err.empty());

        err.clear();
        CScript leafParam = CMescal::Compile(xOnlyJsonNoTarget, err, MescalCompileTarget::TAPSCRIPT);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        CScript leafTagged = CMescal::Compile(xOnlyJsonWithTarget, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK(leafParam == leafTagged);

        const std::string asmStr = ScriptToAsmStr(leafParam);
        BOOST_CHECK(asmStr.find("OP_CHECKSIGADD") != std::string::npos);
        BOOST_CHECK(asmStr.find("OP_NUMEQUAL") != std::string::npos);
        BOOST_CHECK(asmStr.find("OP_CHECKMULTISIG") == std::string::npos);

        // Round-trip Decompile -> Recompile (default target honors "target": "tapscript")
        UniValue decomp = CMescal::Decompile(leafParam, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_REQUIRE(decomp.exists("target") && decomp["target"].isStr());
        BOOST_CHECK_EQUAL(decomp["target"].get_str(), "tapscript");
        CScript recompiled = CMescal::Compile(decomp.write(), err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK(recompiled == leafParam);

        // Real SIGVERSION_TAPSCRIPT VerifyScript with k0 + k2 Schnorr signatures (k1 omitted)
        uint256 merkleRoot;
        CScript tapSpk;
        std::vector<unsigned char> controlBlock;
        computeTapLeafSpk(leafParam, merkleRoot, tapSpk, controlBlock);
        const std::vector<unsigned char> leafBytes(leafParam.begin(), leafParam.end());

        CMutableTransaction txSpend;
        txSpend.nVersion = 1;
        txSpend.vin.push_back(CTxIn(COutPoint(uint256S("04"), 0), CScript(), CTxIn::SEQUENCE_FINAL));
        txSpend.vout.push_back(CTxOut(5 * COIN, CScript() << OP_TRUE));

        CTransaction txPre(txSpend);
        PrecomputedTransactionData precomPre(txPre);
        precomPre.Init(txPre, {CTxOut(5 * COIN, tapSpk)});
        uint256 sighash;
        BOOST_REQUIRE(ComputeTaprootSighash(txPre, 0, 0, SIGVERSION_TAPSCRIPT, precomPre, sighash, &merkleRoot));

        std::vector<unsigned char> sig0, sig2;
        BOOST_REQUIRE(k0.SignSchnorr(sighash, sig0));
        BOOST_REQUIRE(k2.SignSchnorr(sighash, sig2));
        BOOST_REQUIRE_EQUAL(sig0.size(), 64U);
        BOOST_REQUIRE_EQUAL(sig2.size(), 64U);

        // Reverse order on stack so sig0 feeds pk0 OP_CHECKSIG, empty feeds pk1 OP_CHECKSIGADD, sig2 feeds pk2 OP_CHECKSIGADD
        txSpend.vin[0].scriptWitness.stack = {sig2, {}, sig0, leafBytes, controlBlock};
        ScriptError serror = SCRIPT_ERR_OK;
        CTransaction txOk(txSpend);
        PrecomputedTransactionData precomOk(txOk);
        precomOk.Init(txOk, {CTxOut(5 * COIN, tapSpk)});
        BOOST_CHECK_MESSAGE(VerifyScript(txOk.vin[0].scriptSig, tapSpk, &txOk.vin[0].scriptWitness, strictTapFlags,
                                         TransactionSignatureChecker(&txOk, 0, 5 * COIN, precomOk), &serror),
                            ScriptErrorString(serror));

        // 1-of-3 when 2 required -> MUST FAIL
        txSpend.vin[0].scriptWitness.stack = {{}, {}, sig0, leafBytes, controlBlock};
        CTransaction txOneSig(txSpend);
        PrecomputedTransactionData precomOne(txOneSig);
        precomOne.Init(txOneSig, {CTxOut(5 * COIN, tapSpk)});
        BOOST_CHECK(!VerifyScript(txOneSig.vin[0].scriptSig, tapSpk, &txOneSig.vin[0].scriptWitness, strictTapFlags,
                                  TransactionSignatureChecker(&txOneSig, 0, 5 * COIN, precomOne), &serror));

        // Corrupted Schnorr signature -> MUST FAIL with SCRIPT_ERR_SCHNORR_SIG
        std::vector<unsigned char> badSig2 = sig2;
        badSig2[0] ^= 0x01;
        txSpend.vin[0].scriptWitness.stack = {badSig2, {}, sig0, leafBytes, controlBlock};
        CTransaction txBadSig(txSpend);
        PrecomputedTransactionData precomBad(txBadSig);
        precomBad.Init(txBadSig, {CTxOut(5 * COIN, tapSpk)});
        BOOST_CHECK(!VerifyScript(txBadSig.vin[0].scriptSig, tapSpk, &txBadSig.vin[0].scriptWitness, strictTapFlags,
                                  TransactionSignatureChecker(&txBadSig, 0, 5 * COIN, precomBad), &serror));
        BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_SCHNORR_SIG);
    }

    // 2. Nested OP_IF + Tapscript multisig round-trip preserves "target": "tapscript"
    {
        const std::string nestedJson = strprintf(R"({
            "target": "tapscript",
            "basic": {
                "CondFlag": {"role": "stack-input"},
                "BranchMS": {
                    "role": "multi-signature",
                    "inputs": [
                        {"name": "m", "type": "number", "value": 2},
                        {"name": "n", "type": "number", "value": 2},
                        {"name": "Signatures", "type": "array", "value": ["%s", "%s"]}
                    ]
                },
                "FallbackKey": {
                    "role": "check-signature-verification",
                    "verify": false,
                    "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]
                }
            },
            "condition": {
                "Choose": {
                    "role": "if-condition",
                    "expressions": [{"type": "basic", "name": "CondFlag"}],
                    "true": [{"type": "basic", "name": "BranchMS"}],
                    "false": [{"type": "basic", "name": "FallbackKey"}]
                }
            },
            "contract": {"NestedTap": {"actions": [{"type": "condition", "name": "Choose"}]}},
            "active_contract": "NestedTap"
        })", x0Hex, x1Hex, x2Hex);

        std::string err;
        CScript nestedScript = CMescal::Compile(nestedJson, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        UniValue decomp = CMescal::Decompile(nestedScript, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_REQUIRE(decomp.exists("target") && decomp["target"].isStr());
        BOOST_CHECK_EQUAL(decomp["target"].get_str(), "tapscript");
        CScript recompiled = CMescal::Compile(decomp.write(), err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK(recompiled == nestedScript);
    }

    // 3. 2-of-3 Tapscript multisig with 33-byte compressed ECDSA keys + legacy regression check
    {
        const std::string ecdsaJson = strprintf(R"({
            "basic": {
                "EcdsaMS": {
                    "role": "multi-signature",
                    "inputs": [
                        {"name": "m", "type": "number", "value": 2},
                        {"name": "n", "type": "number", "value": 3},
                        {"name": "Signatures", "type": "array", "value": ["%s", "%s", "%s"]}
                    ]
                }
            },
            "contract": {"EcdsaTapMS": {"actions": [{"type": "basic", "name": "EcdsaMS"}]}},
            "active_contract": "EcdsaTapMS"
        })", pk0Hex, pk1Hex, pk2Hex);

        // Legacy default preserves OP_CHECKMULTISIG and omits "target": "tapscript"
        std::string err;
        CScript legacyScript = CMescal::Compile(ecdsaJson, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK(ScriptToAsmStr(legacyScript).find("OP_CHECKMULTISIG") != std::string::npos);
        BOOST_CHECK(ScriptToAsmStr(legacyScript).find("OP_CHECKSIGADD") == std::string::npos);
        UniValue legacyDecomp = CMescal::Decompile(legacyScript, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK(!legacyDecomp.exists("target"));
        BOOST_CHECK(CMescal::Compile(legacyDecomp.write(), err) == legacyScript);

        // Tapscript compile emits OP_CHECKSIGADD and validates in SIGVERSION_TAPSCRIPT with ECDSA SIGHASH_ALL
        CScript tapEcdsaLeaf = CMescal::Compile(ecdsaJson, err, MescalCompileTarget::TAPSCRIPT);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK(ScriptToAsmStr(tapEcdsaLeaf).find("OP_CHECKSIGADD") != std::string::npos);

        UniValue tapDecomp = CMescal::Decompile(tapEcdsaLeaf, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_REQUIRE(tapDecomp.exists("target"));
        BOOST_CHECK_EQUAL(tapDecomp["target"].get_str(), "tapscript");
        BOOST_CHECK(CMescal::Compile(tapDecomp.write(), err) == tapEcdsaLeaf);

        uint256 merkleRoot;
        CScript tapSpk;
        std::vector<unsigned char> controlBlock;
        computeTapLeafSpk(tapEcdsaLeaf, merkleRoot, tapSpk, controlBlock);
        const std::vector<unsigned char> leafBytes(tapEcdsaLeaf.begin(), tapEcdsaLeaf.end());

        CMutableTransaction txEcdsa;
        txEcdsa.nVersion = 1;
        txEcdsa.vin.push_back(CTxIn(COutPoint(uint256S("05"), 0), CScript(), CTxIn::SEQUENCE_FINAL));
        txEcdsa.vout.push_back(CTxOut(5 * COIN, CScript() << OP_TRUE));

        CTransaction txPre(txEcdsa);
        PrecomputedTransactionData precomPre(txPre);
        precomPre.Init(txPre, {CTxOut(5 * COIN, tapSpk)});
        uint256 sighash;
        BOOST_REQUIRE(ComputeTaprootSighash(txPre, 0, SIGHASH_ALL, SIGVERSION_TAPSCRIPT, precomPre, sighash, &merkleRoot));

        std::vector<unsigned char> sig0, sig1;
        BOOST_REQUIRE(k0.Sign(sighash, sig0));
        BOOST_REQUIRE(k1.Sign(sighash, sig1));
        sig0.push_back((unsigned char)SIGHASH_ALL);
        sig1.push_back((unsigned char)SIGHASH_ALL);

        txEcdsa.vin[0].scriptWitness.stack = {{}, sig1, sig0, leafBytes, controlBlock};
        ScriptError serror = SCRIPT_ERR_OK;
        CTransaction txOk(txEcdsa);
        PrecomputedTransactionData precomOk(txOk);
        precomOk.Init(txOk, {CTxOut(5 * COIN, tapSpk)});
        BOOST_CHECK_MESSAGE(VerifyScript(txOk.vin[0].scriptSig, tapSpk, &txOk.vin[0].scriptWitness, strictTapFlags,
                                         TransactionSignatureChecker(&txOk, 0, 5 * COIN, precomOk), &serror),
                            ScriptErrorString(serror));

        txEcdsa.vin[0].scriptWitness.stack = {{}, {}, sig0, leafBytes, controlBlock};
        CTransaction txInsufficient(txEcdsa);
        PrecomputedTransactionData precomIns(txInsufficient);
        precomIns.Init(txInsufficient, {CTxOut(5 * COIN, tapSpk)});
        BOOST_CHECK(!VerifyScript(txInsufficient.vin[0].scriptSig, tapSpk, &txInsufficient.vin[0].scriptWitness, strictTapFlags,
                                  TransactionSignatureChecker(&txInsufficient, 0, 5 * COIN, precomIns), &serror));

        // 4. compilemescaltotaproot RPC must automatically compile multi-signature to OP_CHECKSIGADD
        JSONRPCRequest rpcReq;
        rpcReq.params = UniValue(UniValue::VARR);
        rpcReq.params.push_back(ecdsaJson);
        rpcReq.params.push_back(internalHex);
        UniValue rpcRes = compilemescaltotaproot(rpcReq);
        BOOST_REQUIRE(rpcRes.isObject());
        BOOST_CHECK(rpcRes.exists("address") && !rpcRes["address"].get_str().empty());
        BOOST_CHECK(rpcRes.exists("leafScript") && rpcRes["leafScript"].get_str() == HexStr(tapEcdsaLeaf));

        // Explicit "target": "legacy" must be rejected by compilemescaltotaproot
        const std::string explicitLegacyJson = strprintf(R"({
            "target": "legacy",
            "basic": {
                "EcdsaMS": {
                    "role": "multi-signature",
                    "inputs": [
                        {"name": "m", "type": "number", "value": 2},
                        {"name": "n", "type": "number", "value": 3},
                        {"name": "Signatures", "type": "array", "value": ["%s", "%s", "%s"]}
                    ]
                }
            },
            "contract": {"EcdsaTapMS": {"actions": [{"type": "basic", "name": "EcdsaMS"}]}},
            "active_contract": "EcdsaTapMS"
        })", pk0Hex, pk1Hex, pk2Hex);
        JSONRPCRequest badRpcReq;
        badRpcReq.params = UniValue(UniValue::VARR);
        badRpcReq.params.push_back(explicitLegacyJson);
        badRpcReq.params.push_back(internalHex);
        BOOST_CHECK_THROW(compilemescaltotaproot(badRpcReq), UniValue);
    }
}

BOOST_AUTO_TEST_CASE(mescal_bare_standard_limits_and_prefilter)
{
    CKey key;
    key.MakeNewKey(true);
    const std::string pkHex = HexStr(key.GetPubKey());
    const std::string pkhHex = HexStr(ToByteVector(key.GetPubKey().GetID()));

    // 1. Small valid bare MESCAL script (<= 1650 bytes and <= 15 sigops) must remain standard
    {
        const std::string smallJson = strprintf(R"({
            "basic": {
                "PadHash": {"role": "hash160", "inputs": [{"name": "String-or-Number-to-Hash", "type": "string-or-number", "value": "deadbeef"}]},
                "P2PKH": {"role": "equalverify-checksig", "inputs": [{"name": "PubkeyHash", "type": "pubkeyhash", "value": "%s"}]}
            },
            "contract": {"SmallContract": {"actions": [{"type": "basic", "name": "PadHash"}, {"type": "basic", "name": "P2PKH"}]}},
            "active_contract": "SmallContract"
        })", pkhHex);
        std::string err;
        CScript smallScript = CMescal::Compile(smallJson, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK_LE(smallScript.size(), MAX_STANDARD_BARE_MESCAL_SIZE);

        txnouttype whichType = TX_NONSTANDARD;
        std::vector<std::vector<unsigned char>> vSolutions;
        BOOST_CHECK(Solver(smallScript, whichType, vSolutions));
        BOOST_CHECK_EQUAL(whichType, TX_MESCAL_CONTRACT);
        BOOST_CHECK(IsStandard(smallScript, whichType));
        BOOST_CHECK_EQUAL(whichType, TX_MESCAL_CONTRACT);
    }

    // 2. Valid bare MESCAL script exceeding MAX_STANDARD_BARE_MESCAL_SIZE (1650 bytes) is rejected by Solver()/IsStandard() before Decompile()
    {
        const std::string payload400(400, 'a');
        std::string actionsJson;
        for (int i = 0; i < 10; ++i) {
            if (i > 0) actionsJson += ", ";
            actionsJson += R"({"type": "basic", "name": "PadHash"})";
        }
        actionsJson += R"(, {"type": "basic", "name": "P2PKH"})";

        const std::string bigJson = strprintf(R"({
            "basic": {
                "PadHash": {"role": "hash160", "inputs": [{"name": "String-or-Number-to-Hash", "type": "string-or-number", "value": "%s"}]},
                "P2PKH": {"role": "equalverify-checksig", "inputs": [{"name": "PubkeyHash", "type": "pubkeyhash", "value": "%s"}]}
            },
            "contract": {"BigBareContract": {"actions": [%s]}},
            "active_contract": "BigBareContract"
        })", payload400, pkhHex, actionsJson);

        std::string err;
        CScript bigScript = CMescal::Compile(bigJson, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK_GT(bigScript.size(), MAX_STANDARD_BARE_MESCAL_SIZE);
        BOOST_CHECK_LE(bigScript.GetSigOpCount(true), MAX_STANDARD_BARE_MESCAL_SIGOPS);

        std::string decErr;
        UniValue decBig = CMescal::Decompile(bigScript, decErr);
        BOOST_CHECK_MESSAGE(decErr.empty(), decErr);
        BOOST_CHECK(!decBig.isNull());

        txnouttype whichType = TX_PUBKEYHASH;
        std::vector<std::vector<unsigned char>> vSolutions;
        BOOST_CHECK(!Solver(bigScript, whichType, vSolutions));
        BOOST_CHECK_EQUAL(whichType, TX_NONSTANDARD);
        BOOST_CHECK(!IsStandard(bigScript, whichType));
    }

    // 3. Valid bare MESCAL script <= 1650 bytes with > MAX_STANDARD_BARE_MESCAL_SIGOPS (15) fails IsStandard()
    {
        std::string actionsJson;
        for (int i = 0; i < 16; ++i) {
            if (i > 0) actionsJson += ", ";
            actionsJson += R"({"type": "basic", "name": "SigAction"})";
        }
        const std::string sigHeavyJson = strprintf(R"({
            "basic": {
                "SigAction": {
                    "role": "check-signature-verification",
                    "verify": false,
                    "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]
                }
            },
            "contract": {"SigHeavyContract": {"actions": [%s]}},
            "active_contract": "SigHeavyContract"
        })", pkHex, actionsJson);

        std::string err;
        CScript sigHeavyScript = CMescal::Compile(sigHeavyJson, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK_LE(sigHeavyScript.size(), MAX_STANDARD_BARE_MESCAL_SIZE);
        BOOST_CHECK_GT(sigHeavyScript.GetSigOpCount(true), MAX_STANDARD_BARE_MESCAL_SIGOPS);

        txnouttype whichType = TX_NONSTANDARD;
        std::vector<std::vector<unsigned char>> vSolutions;
        BOOST_CHECK(Solver(sigHeavyScript, whichType, vSolutions));
        BOOST_CHECK_EQUAL(whichType, TX_MESCAL_CONTRACT);
        BOOST_CHECK(!IsStandard(sigHeavyScript, whichType));
    }

    // 4. Oversized non-MESCAL script with unsupported opcode (OP_CAT) is rejected cleanly as TX_NONSTANDARD by Solver()
    {
        CScript fakeScript;
        const std::vector<unsigned char> chunk(80, 0xaa);
        for (int i = 0; i < 120; ++i) {
            fakeScript << chunk << OP_DROP;
        }
        fakeScript << OP_CAT << OP_TRUE;
        BOOST_CHECK_GT(fakeScript.size(), 9000U);

        txnouttype whichType = TX_MESCAL_CONTRACT;
        std::vector<std::vector<unsigned char>> vSolutions;
        BOOST_CHECK(!Solver(fakeScript, whichType, vSolutions));
        BOOST_CHECK_EQUAL(whichType, TX_NONSTANDARD);
    }
}

BOOST_AUTO_TEST_CASE(mescal_bare_multisig_tokenized_asset_standard_test)
{
    auto makePubKeyArrayJson = [](const std::vector<std::string>& pks) {
        std::string arr = "[";
        for (size_t i = 0; i < pks.size(); ++i) {
            if (i > 0) arr += ", ";
            arr += "\"" + pks[i] + "\"";
        }
        arr += "]";
        return arr;
    };

    CKey sellerKey, buyerKey, mediatorKey;
    sellerKey.MakeNewKey(true);
    buyerKey.MakeNewKey(true);
    mediatorKey.MakeNewKey(true);
    const std::string sellerHex = HexStr(sellerKey.GetPubKey());
    const std::string buyerHex = HexStr(buyerKey.GetPubKey());
    const std::string mediatorHex = HexStr(mediatorKey.GetPubKey());

    // A. Tokenized Asset template: IF check-sig THEN [lock-time, 1] ELSE [2-of-3 multi-sig]
    {
        const std::string assetJson = strprintf(R"({
            "basic": {
                "SellerSig": {"role": "check-signature-verification", "verify": false, "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]},
                "Timeout": {"role": "lock-time", "inputs": [{"name": "Lock-Until", "type": "timestamp-or-block-height", "value": 1798802260}]},
                "PushOne": {"role": "number", "inputs": [{"name": "Value", "type": "number", "value": 1}]},
                "Escrow": {"role": "multi-signature", "inputs": [{"name": "m", "type": "number", "value": 2}, {"name": "n", "type": "number", "value": 3}, {"name": "Signatures", "type": "array", "value": %s}]}
            },
            "condition": {
                "AssetCond": {
                    "role": "if-condition",
                    "expressions": [{"type": "basic", "name": "SellerSig"}],
                    "true": [{"type": "basic", "name": "Timeout"}, {"type": "basic", "name": "PushOne"}],
                    "false": [{"type": "basic", "name": "Escrow"}]
                }
            },
            "contract": {"TokenizedAsset": {"actions": [{"type": "condition", "name": "AssetCond"}]}},
            "active_contract": "TokenizedAsset"
        })", sellerHex, makePubKeyArrayJson({sellerHex, buyerHex, mediatorHex}));

        std::string err;
        const CScript script = CMescal::Compile(assetJson, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK_LE(script.size(), MAX_STANDARD_BARE_MESCAL_SIZE);
        BOOST_CHECK_EQUAL(script.GetSigOpCount(false), 21U);
        BOOST_CHECK_EQUAL(script.GetSigOpCount(true), 4U);

        txnouttype whichType = TX_NONSTANDARD;
        std::vector<std::vector<unsigned char>> vSolutions;
        BOOST_CHECK(Solver(script, whichType, vSolutions));
        BOOST_CHECK_EQUAL(whichType, TX_MESCAL_CONTRACT);
        BOOST_CHECK(IsStandard(script, whichType));
        BOOST_CHECK_EQUAL(whichType, TX_MESCAL_CONTRACT);

        CMutableTransaction mtx;
        mtx.vin.emplace_back(COutPoint(GetRandHash(), 0));
        mtx.vout.emplace_back(74 * COIN, script);
        LOCK(cs_main);
        std::string reason;
        BOOST_CHECK_MESSAGE(IsStandardTx(CTransaction(mtx), reason), reason);
        BOOST_CHECK(reason.empty());
    }

    // B. Dual-multisig conditional template (e.g. Weighted Board Voting): IF 2-of-2 THEN [1] ELSE [3-of-3]
    {
        const std::string dualJson = strprintf(R"({
            "basic": {
                "TrueMulti": {"role": "multi-signature", "inputs": [{"name": "m", "type": "number", "value": 2}, {"name": "n", "type": "number", "value": 2}, {"name": "Signatures", "type": "array", "value": %s}]},
                "PushOne": {"role": "number", "inputs": [{"name": "Value", "type": "number", "value": 1}]},
                "FalseMulti": {"role": "multi-signature", "inputs": [{"name": "m", "type": "number", "value": 3}, {"name": "n", "type": "number", "value": 3}, {"name": "Signatures", "type": "array", "value": %s}]}
            },
            "condition": {
                "BoardCond": {
                    "role": "if-condition",
                    "expressions": [{"type": "basic", "name": "TrueMulti"}],
                    "true": [{"type": "basic", "name": "PushOne"}],
                    "false": [{"type": "basic", "name": "FalseMulti"}]
                }
            },
            "contract": {"BoardVoting": {"actions": [{"type": "condition", "name": "BoardCond"}]}},
            "active_contract": "BoardVoting"
        })", makePubKeyArrayJson({sellerHex, buyerHex}), makePubKeyArrayJson({sellerHex, buyerHex, mediatorHex}));

        std::string err;
        const CScript script = CMescal::Compile(dualJson, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK_EQUAL(script.GetSigOpCount(false), 40U);
        BOOST_CHECK_EQUAL(script.GetSigOpCount(true), 5U);

        txnouttype whichType = TX_NONSTANDARD;
        std::vector<std::vector<unsigned char>> vSolutions;
        BOOST_CHECK(Solver(script, whichType, vSolutions));
        BOOST_CHECK_EQUAL(whichType, TX_MESCAL_CONTRACT);
        BOOST_CHECK(IsStandard(script, whichType));
    }

    // Helper for C & D: IF SellerSig THEN [1] ELSE [2-of-N multisig]
    auto compileSigPlusNKeyMultisig = [&](size_t nKeys) {
        std::vector<std::string> keys;
        keys.reserve(nKeys);
        for (size_t i = 0; i < nKeys; ++i) {
            CKey k;
            k.MakeNewKey(true);
            keys.push_back(HexStr(k.GetPubKey()));
        }
        const std::string json = strprintf(R"({
            "basic": {
                "SellerSig": {"role": "check-signature-verification", "verify": false, "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]},
                "PushOne": {"role": "number", "inputs": [{"name": "Value", "type": "number", "value": 1}]},
                "HeavyMulti": {"role": "multi-signature", "inputs": [{"name": "m", "type": "number", "value": 2}, {"name": "n", "type": "number", "value": %u}, {"name": "Signatures", "type": "array", "value": %s}]}
            },
            "condition": {
                "HeavyCond": {
                    "role": "if-condition",
                    "expressions": [{"type": "basic", "name": "SellerSig"}],
                    "true": [{"type": "basic", "name": "PushOne"}],
                    "false": [{"type": "basic", "name": "HeavyMulti"}]
                }
            },
            "contract": {"HeavyContract": {"actions": [{"type": "condition", "name": "HeavyCond"}]}},
            "active_contract": "HeavyContract"
        })", sellerHex, static_cast<unsigned int>(nKeys), makePubKeyArrayJson(keys));
        std::string err;
        CScript script = CMescal::Compile(json, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        return script;
    };

    // C. Accurate sigop cap enforcement: 1 + 15 = 16 > MAX_STANDARD_BARE_MESCAL_SIGOPS (15)
    {
        const CScript script = compileSigPlusNKeyMultisig(15);
        BOOST_CHECK_LE(script.size(), MAX_STANDARD_BARE_MESCAL_SIZE);
        BOOST_CHECK_EQUAL(script.GetSigOpCount(true), 16U);

        txnouttype whichType = TX_NONSTANDARD;
        std::vector<std::vector<unsigned char>> vSolutions;
        BOOST_CHECK(Solver(script, whichType, vSolutions));
        BOOST_CHECK_EQUAL(whichType, TX_MESCAL_CONTRACT);
        BOOST_CHECK(!IsStandard(script, whichType));
    }

    // D. Non-OP_N (>16) multisig cap enforcement: 1 + MAX_PUBKEYS_PER_MULTISIG(20) = 21 > 15
    {
        const CScript script = compileSigPlusNKeyMultisig(17);
        BOOST_CHECK_LE(script.size(), MAX_STANDARD_BARE_MESCAL_SIZE);
        BOOST_CHECK_EQUAL(script.GetSigOpCount(true), 21U);

        txnouttype whichType = TX_NONSTANDARD;
        std::vector<std::vector<unsigned char>> vSolutions;
        BOOST_CHECK(Solver(script, whichType, vSolutions));
        BOOST_CHECK_EQUAL(whichType, TX_MESCAL_CONTRACT);
        BOOST_CHECK(!IsStandard(script, whichType));
    }
}

BOOST_AUTO_TEST_CASE(mescal_chained_booland_and_nested_condition_expr)
{
    CKey key;
    key.MakeNewKey(true);
    const std::string pkhHex = HexStr(ToByteVector(key.GetPubKey().GetID()));

    auto verifyMultiExprCondition = [&](size_t exprCount) {
        std::string basicJson;
        std::string exprsJson;
        for (size_t i = 0; i < exprCount; ++i) {
            if (i > 0) {
                basicJson += ", ";
                exprsJson += ", ";
            }
            basicJson += strprintf(R"("E%u": {"role": "number", "inputs": [{"name": "Number", "type": "number", "value": %u}]})",
                                   static_cast<unsigned int>(i), static_cast<unsigned int>(i + 1));
            exprsJson += strprintf(R"({"type": "basic", "name": "E%u"})", static_cast<unsigned int>(i));
        }
        basicJson += strprintf(R"(, "P2PKH": {"role": "equalverify-checksig", "inputs": [{"name": "PubkeyHash", "type": "pubkeyhash", "value": "%s"}]})", pkhHex);

        const std::string contractJson = strprintf(R"({
            "basic": {%s},
            "condition": {
                "ChainCond": {
                    "role": "if-condition",
                    "expressions": [%s],
                    "true": [{"type": "basic", "name": "P2PKH"}],
                    "false": []
                }
            },
            "contract": {"ChainedExprContract": {"actions": [{"type": "condition", "name": "ChainCond"}]}},
            "active_contract": "ChainedExprContract"
        })", basicJson, exprsJson);

        std::string err;
        CScript compiled = CMescal::Compile(contractJson, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);

        UniValue decomp = CMescal::Decompile(compiled, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_REQUIRE(decomp.exists("actions") && decomp["actions"].isArray());
        BOOST_REQUIRE_EQUAL(decomp["actions"].size(), 1U);
        const UniValue& condObj = decomp["actions"][0];
        BOOST_REQUIRE(condObj.exists("type") && condObj["type"].isStr());
        BOOST_CHECK_EQUAL(condObj["type"].get_str(), "condition");
        BOOST_REQUIRE(condObj.exists("expressions") && condObj["expressions"].isArray());
        BOOST_CHECK_EQUAL(condObj["expressions"].size(), exprCount);

        CScript recompiled = CMescal::Compile(decomp.write(), err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK(compiled == recompiled);
    };

    verifyMultiExprCondition(3);
    verifyMultiExprCondition(4);

    // Nested condition blocks inside "expressions" must be rejected
    const std::string nestedCondExprJson = strprintf(R"({
        "basic": {
            "Flag1": {"role": "number", "inputs": [{"name": "Number", "type": "number", "value": 1}]},
            "Flag2": {"role": "number", "inputs": [{"name": "Number", "type": "number", "value": 2}]},
            "P2PKH": {"role": "equalverify-checksig", "inputs": [{"name": "PubkeyHash", "type": "pubkeyhash", "value": "%s"}]}
        },
        "condition": {
            "InnerCond": {
                "role": "if-condition",
                "expressions": [{"type": "basic", "name": "Flag1"}],
                "true": [{"type": "basic", "name": "Flag2"}],
                "false": []
            },
            "OuterCond": {
                "role": "if-condition",
                "expressions": [{"type": "condition", "name": "InnerCond"}],
                "true": [{"type": "basic", "name": "P2PKH"}],
                "false": []
            }
        },
        "contract": {"BadNested": {"actions": [{"type": "condition", "name": "OuterCond"}]}},
        "active_contract": "BadNested"
    })", pkhHex);

    std::string nestedErr;
    CScript badNested = CMescal::Compile(nestedCondExprJson, nestedErr);
    BOOST_CHECK(!nestedErr.empty());
    BOOST_CHECK(badNested.empty());
}

BOOST_AUTO_TEST_CASE(s4_tapscript_ecdsa_sighash_default_rejected_test)
{
    CKey internalKey, ecdsaKey;
    internalKey.MakeNewKey(true);
    ecdsaKey.MakeNewKey(true);
    const CXOnlyPubKey internalXOnly(internalKey.GetPubKey());
    BOOST_REQUIRE(internalXOnly.IsFullyValid());
    const CPubKey ecdsaPk = ecdsaKey.GetPubKey();

    CScript leaf = CScript() << ToByteVector(ecdsaPk) << OP_CHECKSIG;
    const std::vector<unsigned char> leafBytes(leaf.begin(), leaf.end());

    // Single-leaf TapLeaf hash & Taproot output script
    unsigned char tagHash[32];
    CSHA256 shaTag;
    shaTag.Write((const unsigned char*)"TapLeaf", 7);
    shaTag.Finalize(tagHash);
    CDataStream ssLeaf(SER_NETWORK, PROTOCOL_VERSION);
    ssLeaf << static_cast<uint8_t>(0xc0) << leaf;
    uint256 tapLeafHash;
    CSHA256 shaLeaf;
    shaLeaf.Write(tagHash, 32);
    shaLeaf.Write(tagHash, 32);
    shaLeaf.Write(reinterpret_cast<const unsigned char*>(&ssLeaf[0]), ssLeaf.size());
    shaLeaf.Finalize(tapLeafHash.begin());

    bool parity = false;
    CPubKey outPk = internalXOnly.CreateTapTweak(&tapLeafHash, &parity);
    BOOST_REQUIRE(outPk.IsValid());
    const CScript tapSpk = GetScriptForDestination(WitnessV1Taproot(CXOnlyPubKey(outPk)));
    std::vector<unsigned char> controlBlock(33, 0);
    controlBlock[0] = 0xc0 | (parity ? 1 : 0);
    std::memcpy(controlBlock.data() + 1, internalXOnly.begin(), 32);

    const unsigned int blockFlags = SCRIPT_VERIFY_P2SH | SCRIPT_VERIFY_DERSIG | SCRIPT_VERIFY_CHECKSEQUENCEVERIFY |
                                    SCRIPT_VERIFY_WITNESS | SCRIPT_VERIFY_NULLDUMMY |
                                    SCRIPT_VERIFY_TAPROOT | SCRIPT_VERIFY_TAPROOT_BIP341;

    CMutableTransaction txSpend;
    txSpend.nVersion = 2;
    txSpend.vin.emplace_back(COutPoint(GetRandHash(), 0), CScript(), CTxIn::SEQUENCE_FINAL + 0U);
    txSpend.vout.emplace_back(4 * COIN, CScript() << OP_TRUE);

    const CTransaction txPre(txSpend);
    PrecomputedTransactionData precomPre(txPre);
    precomPre.Init(txPre, {CTxOut(5 * COIN, tapSpk)});

    // 1. SIGHASH_ALL (0x01) succeeds under both blockFlags and STANDARD_SCRIPT_VERIFY_FLAGS
    {
        uint256 hAll;
        BOOST_REQUIRE(ComputeTaprootSighash(txPre, 0, SIGHASH_ALL, SIGVERSION_TAPSCRIPT, precomPre, hAll, &tapLeafHash));
        std::vector<unsigned char> sigAll;
        BOOST_REQUIRE(ecdsaKey.Sign(hAll, sigAll));
        sigAll.push_back(static_cast<unsigned char>(SIGHASH_ALL));

        CMutableTransaction txOk(txSpend);
        txOk.vin[0].scriptWitness.stack = {sigAll, leafBytes, controlBlock};
        const CTransaction txOkConst(txOk);
        PrecomputedTransactionData precomOk(txOkConst);
        precomOk.Init(txOkConst, {CTxOut(5 * COIN, tapSpk)});
        ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK_MESSAGE(VerifyScript(txOkConst.vin[0].scriptSig, tapSpk, &txOkConst.vin[0].scriptWitness, blockFlags,
                                         TransactionSignatureChecker(&txOkConst, 0, 5 * COIN, precomOk), &serror),
                            ScriptErrorString(serror));
        BOOST_CHECK_MESSAGE(VerifyScript(txOkConst.vin[0].scriptSig, tapSpk, &txOkConst.vin[0].scriptWitness, STANDARD_SCRIPT_VERIFY_FLAGS,
                                         TransactionSignatureChecker(&txOkConst, 0, 5 * COIN, precomOk), &serror),
                            ScriptErrorString(serror));
    }

    // 2. Explicit SIGHASH_DEFAULT (0x00) rejected in consensus (blockFlags), policy (STANDARD_SCRIPT_VERIFY_FLAGS), and direct CheckSig
    {
        uint256 hDef;
        BOOST_REQUIRE(ComputeTaprootSighash(txPre, 0, SIGHASH_DEFAULT, SIGVERSION_TAPSCRIPT, precomPre, hDef, &tapLeafHash));
        std::vector<unsigned char> sigDef;
        BOOST_REQUIRE(ecdsaKey.Sign(hDef, sigDef));
        sigDef.push_back(static_cast<unsigned char>(SIGHASH_DEFAULT));

        CMutableTransaction txDef(txSpend);
        txDef.vin[0].scriptWitness.stack = {sigDef, leafBytes, controlBlock};
        const CTransaction txDefConst(txDef);
        PrecomputedTransactionData precomDef(txDefConst);
        precomDef.Init(txDefConst, {CTxOut(5 * COIN, tapSpk)});

        ScriptError serrorBlk = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK(!VerifyScript(txDefConst.vin[0].scriptSig, tapSpk, &txDefConst.vin[0].scriptWitness, blockFlags,
                                  TransactionSignatureChecker(&txDefConst, 0, 5 * COIN, precomDef), &serrorBlk));
        BOOST_CHECK_EQUAL(serrorBlk, SCRIPT_ERR_SIG_HASHTYPE);

        ScriptError serrorStd = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK(!VerifyScript(txDefConst.vin[0].scriptSig, tapSpk, &txDefConst.vin[0].scriptWitness, STANDARD_SCRIPT_VERIFY_FLAGS,
                                  TransactionSignatureChecker(&txDefConst, 0, 5 * COIN, precomDef), &serrorStd));
        BOOST_CHECK_EQUAL(serrorStd, SCRIPT_ERR_SIG_HASHTYPE);

        TapscriptSignatureChecker directChecker(&txDefConst, 0, 5 * COIN, precomDef, tapLeafHash, 0xffffffff);
        BOOST_CHECK(!directChecker.CheckSig(sigDef, ToByteVector(ecdsaPk), CScript(), SIGVERSION_TAPSCRIPT, blockFlags));
    }

    // 3. Undefined hashtype 0x80 (SIGHASH_ANYONECANPAY | 0x00) rejected under blockFlags with SCRIPT_ERR_SIG_HASHTYPE
    {
        uint256 hAll;
        BOOST_REQUIRE(ComputeTaprootSighash(txPre, 0, SIGHASH_ALL, SIGVERSION_TAPSCRIPT, precomPre, hAll, &tapLeafHash));
        std::vector<unsigned char> sigBad;
        BOOST_REQUIRE(ecdsaKey.Sign(hAll, sigBad));
        sigBad.push_back(0x80);

        CMutableTransaction txBad(txSpend);
        txBad.vin[0].scriptWitness.stack = {sigBad, leafBytes, controlBlock};
        const CTransaction txBadConst(txBad);
        PrecomputedTransactionData precomBad(txBadConst);
        precomBad.Init(txBadConst, {CTxOut(5 * COIN, tapSpk)});
        ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK(!VerifyScript(txBadConst.vin[0].scriptSig, tapSpk, &txBadConst.vin[0].scriptWitness, blockFlags,
                                  TransactionSignatureChecker(&txBadConst, 0, 5 * COIN, precomBad), &serror));
        BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_SIG_HASHTYPE);
    }

    // 4. Empty signature {} with OP_CHECKSIGADD still evaluates to false cleanly (non-failing)
    {
        CScript leafAdd = CScript() << OP_0 << ToByteVector(ecdsaPk) << OP_CHECKSIGADD << OP_0 << OP_NUMEQUAL;
        const std::vector<unsigned char> leafAddBytes(leafAdd.begin(), leafAdd.end());
        CDataStream ssLeafAdd(SER_NETWORK, PROTOCOL_VERSION);
        ssLeafAdd << static_cast<uint8_t>(0xc0) << leafAdd;
        uint256 tapLeafAddHash;
        CSHA256 shaLeafAdd;
        shaLeafAdd.Write(tagHash, 32);
        shaLeafAdd.Write(tagHash, 32);
        shaLeafAdd.Write(reinterpret_cast<const unsigned char*>(&ssLeafAdd[0]), ssLeafAdd.size());
        shaLeafAdd.Finalize(tapLeafAddHash.begin());

        bool parityAdd = false;
        CPubKey outPkAdd = internalXOnly.CreateTapTweak(&tapLeafAddHash, &parityAdd);
        BOOST_REQUIRE(outPkAdd.IsValid());
        const CScript tapAddSpk = GetScriptForDestination(WitnessV1Taproot(CXOnlyPubKey(outPkAdd)));
        std::vector<unsigned char> cbAdd(33, 0);
        cbAdd[0] = 0xc0 | (parityAdd ? 1 : 0);
        std::memcpy(cbAdd.data() + 1, internalXOnly.begin(), 32);

        CMutableTransaction txAdd(txSpend);
        txAdd.vin[0].scriptWitness.stack = {{}, leafAddBytes, cbAdd};
        const CTransaction txAddConst(txAdd);
        PrecomputedTransactionData precomAdd(txAddConst);
        precomAdd.Init(txAddConst, {CTxOut(5 * COIN, tapAddSpk)});
        ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
        const bool fAddOk = VerifyScript(txAddConst.vin[0].scriptSig, tapAddSpk, &txAddConst.vin[0].scriptWitness, blockFlags,
                                         TransactionSignatureChecker(&txAddConst, 0, 5 * COIN, precomAdd), &serror);
        BOOST_CHECK_MESSAGE(fAddOk, ScriptErrorString(serror));
    }
}

BOOST_AUTO_TEST_CASE(mescal_h10_small_locktime_and_m12_tapscript_solver_test)
{
    CKey key;
    key.MakeNewKey(true);
    const std::string pkHex = HexStr(key.GetPubKey());
    const std::string pkhHex = HexStr(ToByteVector(key.GetPubKey().GetID()));
    const std::string chHex = uint256S("0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20").GetHex();

    // H-10: Small lockTime in 1..16 uses canonical OP_1..OP_16 and round-trips through Decompile & Solver/Match helpers
    {
        const std::string lock1Json = strprintf(R"({
            "basic": {
                "Lock1": {"role": "lock-time", "inputs": [{"value": 1}]},
                "Lock16": {"role": "lock-time", "inputs": [{"value": 16}]},
                "P2PKH": {"role": "equalverify-checksig", "inputs": [{"name": "PubkeyHash", "type": "pubkeyhash", "value": "%s"}]}
            },
            "contract": {"SmallLock": {"actions": [{"type": "basic", "name": "Lock1"}, {"type": "basic", "name": "Lock16"}, {"type": "basic", "name": "P2PKH"}]}},
            "active_contract": "SmallLock"
        })", pkhHex);
        std::string err;
        const CScript lockScript = CMescal::Compile(lock1Json, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK(lockScript.end() - lockScript.begin() > 0);
        // Must contain OP_1 and OP_16 opcodes (not 2-byte push 0x01 0x01 / 0x01 0x10)
        CScript expectedPrefix = CScript() << static_cast<int64_t>(1) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                           << static_cast<int64_t>(16) << OP_CHECKLOCKTIMEVERIFY << OP_DROP;
        BOOST_CHECK(std::equal(expectedPrefix.begin(), expectedPrefix.end(), lockScript.begin()));

        UniValue dec = CMescal::Decompile(lockScript, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        const CScript recompiled = CMescal::Compile(dec.write(), err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK(lockScript == recompiled);

        // M-12: Solver allows bare TX_MESCAL_CONTRACT for legacy scripts, but rejects Tapscript-targeted MESCAL scripts
        txnouttype mType = TX_NONSTANDARD;
        std::vector<std::vector<unsigned char>> mSols;
        BOOST_CHECK(Solver(lockScript, mType, mSols));
        BOOST_CHECK_EQUAL(mType, TX_MESCAL_CONTRACT);

        const CXOnlyPubKey xOnly(key.GetPubKey());
        const std::string xOnlyHex = HexStr(xOnly.begin(), xOnly.end());
        const std::string tapJson = strprintf(R"({
            "target": "tapscript",
            "basic": {
                "Lock1": {"role": "lock-time", "inputs": [{"value": 1}]},
                "CheckTap": {"role": "check-signature-verification", "inputs": [{"name": "Pubkey", "type": "pubkey", "value": "%s"}]}
            },
            "contract": {"TapLock": {"actions": [{"type": "basic", "name": "Lock1"}, {"type": "basic", "name": "CheckTap"}]}},
            "active_contract": "TapLock"
        })", xOnlyHex);
        const CScript tapScript = CMescal::Compile(tapJson, err, MescalCompileTarget::TAPSCRIPT);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        UniValue tapDec = CMescal::Decompile(tapScript, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK_EQUAL(tapDec["target"].get_str(), "tapscript");

        txnouttype tapType = TX_PUBKEYHASH;
        std::vector<std::vector<unsigned char>> tapSols;
        BOOST_CHECK(!Solver(tapScript, tapType, tapSols));
        BOOST_CHECK_EQUAL(tapType, TX_NONSTANDARD);
    }

    // H-10: coin-lock-miner with lockTime = 5 and pow-miner with lockTime = 12 match strict decoders cleanly
    {
        const std::string coinLockJson = strprintf(R"({
            "basic": {
                "CL": {
                    "role": "coin-lock-miner",
                    "inputs": [{"value": "%s"}, {"value": 5}, {"value": "%s"}]
                }
            },
            "contract": {"CoinLock5": {"actions": [{"type": "basic", "name": "CL"}]}},
            "active_contract": "CoinLock5"
        })", pkHex, pkhHex);
        std::string err;
        const CScript clScript = CMescal::Compile(coinLockJson, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        CPubKey outPk;
        int64_t outLock = 0;
        CKeyID outId;
        BOOST_CHECK(MatchCoinLockRegistration(clScript, outPk, outLock, outId));
        BOOST_CHECK_EQUAL(outLock, 5);
        UniValue decCl = CMescal::Decompile(clScript, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK(CMescal::Compile(decCl.write(), err) == clScript);

        const std::string powLockJson = strprintf(R"({
            "basic": {
                "PL": {
                    "role": "pow-miner",
                    "inputs": [{"value": "01020304"}, {"value": "%s"}, {"value": "%s"}, {"value": 12}, {"value": "%s"}]
                }
            },
            "contract": {"PoWLock12": {"actions": [{"type": "basic", "name": "PL"}]}},
            "active_contract": "PoWLock12"
        })", chHex, pkHex, pkhHex);
        const CScript powScript = CMescal::Compile(powLockJson, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        std::vector<unsigned char> outNonce;
        uint256 outCh;
        BOOST_CHECK(MatchPoWLockRegistration(powScript, outNonce, outCh, outPk, outLock, outId));
        BOOST_CHECK_EQUAL(outLock, 12);
        UniValue decPow = CMescal::Decompile(powScript, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK(CMescal::Compile(decPow.write(), err) == powScript);
    }
}

BOOST_AUTO_TEST_CASE(mescal_treasury_vault_templates_test)
{
    // Exact compiler verification of the 3 public MESCAL Treasury Vault JSON templates in doc/Treasury_Governance.md
    const std::string numsInternalPubKey = "50929b74c1a04954b78b4b6035e97a5e078a5a0f28ec96d547bfee9ace803ac0";

    const std::string vaultAJson = R"({
      "basic": {
        "ReserveUnlockHeight": {
          "role": "lock-time",
          "inputs": [
            { "name": "Lock-Until", "type": "timestamp-or-block-height", "value": 131400 }
          ]
        },
        "ReserveCommittee3of5": {
          "role": "multi-signature",
          "inputs": [
            { "name": "m", "type": "number", "value": 3 },
            { "name": "n", "type": "number", "value": 5 },
            {
              "name": "Signatures",
              "type": "array",
              "value": [
                "031b84c5567b126440995d3ed5aaba0565d71e1834604819ff9c17f5e9d5dd078f",
                "024d4b6cd1361032ca9bd2aeb9d900aa4d45d9ead80ac9423374c451a7254d0766",
                "02531fe6068134503d2723133227c867ac8fa6c83c537e9a44c3c5bdbdcb1fe337",
                "03462779ad4aad39514614751a71085f2f10e1c7a593e4e030efb5b8721ce55b0b",
                "0362c0a046dacce86ddd0343c6d3c7c79c2208ba0d9c9cf24a6d046d21d21f90f7"
              ]
            }
          ]
        }
      },
      "contract": {
        "TreasuryReserveVault": {
          "actions": [
            { "type": "basic", "name": "ReserveUnlockHeight" },
            { "type": "basic", "name": "ReserveCommittee3of5" }
          ]
        }
      },
      "active_contract": "TreasuryReserveVault"
    })";

    const std::string vaultBJson = R"({
      "basic": {
        "SelectEscrowBranch": {
          "role": "stack-input"
        },
        "BountyAward2of3": {
          "role": "multi-signature",
          "inputs": [
            { "name": "m", "type": "number", "value": 2 },
            { "name": "n", "type": "number", "value": 3 },
            {
              "name": "Signatures",
              "type": "array",
              "value": [
                "031b84c5567b126440995d3ed5aaba0565d71e1834604819ff9c17f5e9d5dd078f",
                "024d4b6cd1361032ca9bd2aeb9d900aa4d45d9ead80ac9423374c451a7254d0766",
                "02531fe6068134503d2723133227c867ac8fa6c83c537e9a44c3c5bdbdcb1fe337"
              ]
            }
          ]
        },
        "ClawbackLockHeight": {
          "role": "lock-time",
          "inputs": [
            { "name": "Lock-Until", "type": "timestamp-or-block-height", "value": 262800 }
          ]
        },
        "TreasuryClawback2of2": {
          "role": "multi-signature",
          "inputs": [
            { "name": "m", "type": "number", "value": 2 },
            { "name": "n", "type": "number", "value": 2 },
            {
              "name": "Signatures",
              "type": "array",
              "value": [
                "03462779ad4aad39514614751a71085f2f10e1c7a593e4e030efb5b8721ce55b0b",
                "0362c0a046dacce86ddd0343c6d3c7c79c2208ba0d9c9cf24a6d046d21d21f90f7"
              ]
            }
          ]
        }
      },
      "condition": {
        "BountyReleaseOrClawback": {
          "role": "if-condition",
          "expressions": [
            { "type": "basic", "name": "SelectEscrowBranch" }
          ],
          "true": [
            { "type": "basic", "name": "BountyAward2of3" }
          ],
          "false": [
            { "type": "basic", "name": "ClawbackLockHeight" },
            { "type": "basic", "name": "TreasuryClawback2of2" }
          ]
        }
      },
      "contract": {
        "BugBountyAuditEscrow": {
          "actions": [
            { "type": "condition", "name": "BountyReleaseOrClawback" }
          ]
        }
      },
      "active_contract": "BugBountyAuditEscrow"
    })";

    const std::string vaultCJson = R"({
      "basic": {
        "TrancheMaturity": {
          "role": "lock-time",
          "inputs": [
            { "name": "Lock-Until", "type": "timestamp-or-block-height", "value": 259200 }
          ]
        },
        "MilestoneSignoff2of3": {
          "role": "multi-signature",
          "inputs": [
            { "name": "m", "type": "number", "value": 2 },
            { "name": "n", "type": "number", "value": 3 },
            {
              "name": "Signatures",
              "type": "array",
              "value": [
                "031b84c5567b126440995d3ed5aaba0565d71e1834604819ff9c17f5e9d5dd078f",
                "024d4b6cd1361032ca9bd2aeb9d900aa4d45d9ead80ac9423374c451a7254d0766",
                "03462779ad4aad39514614751a71085f2f10e1c7a593e4e030efb5b8721ce55b0b"
              ]
            }
          ]
        }
      },
      "contract": {
        "QuarterlyTrancheVault": {
          "actions": [
            { "type": "basic", "name": "TrancheMaturity" },
            { "type": "basic", "name": "MilestoneSignoff2of3" }
          ]
        }
      },
      "active_contract": "QuarterlyTrancheVault"
    })";

    const std::vector<std::string> templates = {vaultAJson, vaultBJson, vaultCJson};
    for (size_t i = 0; i < templates.size(); ++i) {
        std::string err;
        // 1. Legacy P2SH compilation + Decompile round-trip
        const CScript legacyScript = CMescal::Compile(templates[i], err, MescalCompileTarget::LEGACY);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK(!legacyScript.empty());
        const UniValue legacyDec = CMescal::Decompile(legacyScript, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK(CMescal::Compile(legacyDec.write(), err) == legacyScript);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);

        // 2. BIP-342 Tapscript compilation + Decompile round-trip + size/opcode checks
        const CScript tapScript = CMescal::Compile(templates[i], err, MescalCompileTarget::TAPSCRIPT);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK(tapScript.size() >= 1 && tapScript.size() <= MAX_SCRIPT_ELEMENT_SIZE);
        CScript::const_iterator pc = tapScript.begin();
        opcodetype op;
        while (pc < tapScript.end()) {
            BOOST_REQUIRE(tapScript.GetOp(pc, op));
            BOOST_CHECK(op != OP_CHECKMULTISIG && op != OP_CHECKMULTISIGVERIFY);
        }
        const UniValue tapDec = CMescal::Decompile(tapScript, err);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);
        BOOST_CHECK_EQUAL(tapDec["target"].get_str(), "tapscript");
        BOOST_CHECK(CMescal::Compile(tapDec.write(), err, MescalCompileTarget::TAPSCRIPT) == tapScript);
        BOOST_REQUIRE_MESSAGE(err.empty(), err);

        // 3. compilemescaltotaproot P2TR derivation (Mainnet kt1p...)
        JSONRPCRequest rpcReq;
        rpcReq.params = UniValue(UniValue::VARR);
        rpcReq.params.push_back(templates[i]);
        rpcReq.params.push_back(numsInternalPubKey);
        const UniValue res = compilemescaltotaproot(rpcReq);
        BOOST_REQUIRE(res.isObject());
        const std::string addr = find_value(res, "address").get_str();
        BOOST_CHECK_EQUAL(addr.substr(0, 4), "kt1p");
        BOOST_CHECK(!find_value(res, "scriptPubKey").get_str().empty());
        BOOST_CHECK_EQUAL(find_value(res, "leafScript").get_str(), HexStr(tapScript));
        BOOST_CHECK_EQUAL(find_value(res, "controlBlock").get_str().size(), 66U); // 33 bytes
    }
}

BOOST_AUTO_TEST_SUITE_END()
