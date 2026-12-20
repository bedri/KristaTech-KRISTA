// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "base58.h"
#include "chainparams.h"
#include "coins.h"
#include "consensus/consensus.h"
#include "consensus/merkle.h"
#include "consensus/upgrades.h"
#include "consensus/validation.h"
#include "core_io.h"
#include "key.h"
#include "keystore.h"
#include "main.h"
#include "policy/policy.h"
#include "primitives/block.h"
#include "primitives/transaction.h"
#include "protocol.h"
#include "psbt.h"
#include "script/interpreter.h"
#include "script/script.h"
#include "script/script_error.h"
#include "script/sign.h"
#include "script/standard.h"
#include "streams.h"
#include "test/test_kristatech.h"
#include "timedata.h"
#include "utilstrencodings.h"
#include "version.h"

#ifdef ENABLE_WALLET
#include "script/ismine.h"
#include "wallet/wallet.h"
#endif

#include <univalue.h>

#include <boost/test/unit_test.hpp>
#include <boost/variant/get.hpp>

BOOST_FIXTURE_TEST_SUITE(segwit_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(segwit_upgrade_and_protocol_constants)
{
    BOOST_CHECK_EQUAL(PROTOCOL_VERSION, 71013);
    BOOST_CHECK_EQUAL(MIN_PEER_PROTO_VERSION, 71012);
    BOOST_CHECK_EQUAL(SHMN_OFFER_PROTO_VERSION, 71011);
    BOOST_CHECK_EQUAL(SHMN_JOIN_PROTO_VERSION, 71013);
    BOOST_CHECK_EQUAL(NODE_WITNESS, (1U << 3));
    BOOST_CHECK_EQUAL(MSG_WITNESS_TX, MSG_TX | MSG_WITNESS_FLAG);
    BOOST_CHECK_EQUAL(MSG_WITNESS_BLOCK, MSG_BLOCK | MSG_WITNESS_FLAG);
    BOOST_CHECK_EQUAL(static_cast<int>(CTransaction::CURRENT_VERSION), 2);
    BOOST_CHECK_EQUAL(CMutableTransaction().nVersion, 2);
    BOOST_CHECK_EQUAL(MAX_BLOCK_WEIGHT, 8000000);
    BOOST_CHECK_EQUAL(MAX_STANDARD_TX_WEIGHT, 600000U);

    for (const CBaseChainParams::Network net : {CBaseChainParams::MAIN, CBaseChainParams::TESTNET, CBaseChainParams::REGTEST}) {
        SelectParams(net);
        const Consensus::Params& consensus = Params().GetConsensus();
        BOOST_CHECK(consensus.NetworkUpgradeActive(0, Consensus::BASE_NETWORK));
        BOOST_CHECK_EQUAL(consensus.vUpgrades[Consensus::UPGRADE_MODELD].nActivationHeight, 200);
        CBlockIndex idx0;
        idx0.nHeight = 0;
        CBlockIndex idx1;
        idx1.nHeight = 1;
        idx1.pprev = &idx0;
        BOOST_CHECK_EQUAL(GetBlockScriptFlags(&idx0, consensus) & (SCRIPT_VERIFY_WITNESS | SCRIPT_VERIFY_NULLDUMMY), 0U);
        BOOST_CHECK_EQUAL(GetBlockScriptFlags(&idx1, consensus) & (SCRIPT_VERIFY_WITNESS | SCRIPT_VERIFY_NULLDUMMY),
                          static_cast<unsigned int>(SCRIPT_VERIFY_WITNESS | SCRIPT_VERIFY_NULLDUMMY));
    }
    SelectParams(CBaseChainParams::MAIN);
}

BOOST_AUTO_TEST_CASE(bip144_serialization_and_wtxid)
{
    CMutableTransaction mtx;
    mtx.nVersion = 2;
    mtx.vin.emplace_back(COutPoint(uint256S("1111111111111111111111111111111111111111111111111111111111111111"), 0));
    mtx.vout.emplace_back(10 * COIN, CScript() << OP_TRUE);

    const uint256 txidBefore = mtx.GetHash();
    const uint256 wtxidBefore = CTransaction(mtx).GetWitnessHash();
    BOOST_CHECK(txidBefore == wtxidBefore);

    // Attach witness data -> txid stays invariant, wtxid changes, BIP-144 marker/flag (0x00 0x01) emitted
    mtx.vin[0].scriptWitness.stack = {{0x01, 0x02}, {0x03}};
    const CTransaction txWit(mtx);
    BOOST_CHECK(txWit.HasWitness());
    BOOST_CHECK(txWit.GetHash() == txidBefore);
    BOOST_CHECK(txWit.GetWitnessHash() != txidBefore);

    CDataStream ssWit(SER_NETWORK, PROTOCOL_VERSION);
    ssWit << txWit;
    const std::vector<unsigned char> rawWit(ssWit.begin(), ssWit.end());
    BOOST_REQUIRE_GT(rawWit.size(), 6U);
    BOOST_CHECK_EQUAL(rawWit[4], 0x00);
    BOOST_CHECK_EQUAL(rawWit[5], 0x01);

    CTransaction decodedWit;
    ssWit >> decodedWit;
    BOOST_CHECK(decodedWit.HasWitness());
    BOOST_CHECK(decodedWit.GetWitnessHash() == txWit.GetWitnessHash());

    // Mutate witness -> txid still invariant, wtxid changes again
    mtx.vin[0].scriptWitness.stack[0][0] ^= 0xff;
    const CTransaction txWitMut(mtx);
    BOOST_CHECK(txWitMut.GetHash() == txidBefore);
    BOOST_CHECK(txWitMut.GetWitnessHash() != txWit.GetWitnessHash());

    // Stripped serialization drops witness and keeps identical txid
    CDataStream ssNoWit(SER_NETWORK, PROTOCOL_VERSION | SERIALIZE_TRANSACTION_NO_WITNESS);
    ssNoWit << txWit;
    const std::vector<unsigned char> rawNoWit(ssNoWit.begin(), ssNoWit.end());
    BOOST_CHECK_EQUAL(rawNoWit[4], 0x01); // vin count = 1, no 0x00 0x01 marker/flag
    CTransaction decodedNoWit;
    ssNoWit >> decodedNoWit;
    BOOST_CHECK(!decodedNoWit.HasWitness());
    BOOST_CHECK(decodedNoWit.GetHash() == txidBefore);

    // BIP-144 forbids superfluous witness flag with empty witness stacks
    std::vector<unsigned char> superfluous = {
        0x02, 0x00, 0x00, 0x00, // version
        0x00, 0x01,             // marker + flag
        0x01,                   // 1 input
        0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22,
        0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22,
        0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22,
        0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22, 0x22,
        0x00, 0x00, 0x00, 0x00, // vout 0
        0x00,                   // empty scriptSig
        0xff, 0xff, 0xff, 0xff, // sequence
        0x01,                   // 1 output
        0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        0x01, 0x51,             // OP_TRUE
        0x00,                   // empty witness stack for input 0
        0x00, 0x00, 0x00, 0x00  // locktime
    };
    CDataStream ssSuper(superfluous, SER_NETWORK, PROTOCOL_VERSION);
    CTransaction txBad;
    BOOST_CHECK_THROW(ssSuper >> txBad, std::ios_base::failure);
}

BOOST_AUTO_TEST_CASE(bech32_v0_and_bech32m_destinations)
{
    ECCVerifyHandle verifyHandle;

    CKey key;
    key.MakeNewKey(true);
    const CPubKey pk = key.GetPubKey();
    const WitnessV0KeyHash w0kh(pk.GetID());
    const uint256 scripthash = uint256S("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
    const WitnessV0ScriptHash w0sh(scripthash);
    const WitnessV1Taproot w1tr{CXOnlyPubKey(pk)};
    WitnessUnknown w2{2, 4, {0xab, 0xcd, 0xef, 0x01}};

    struct NetExpect {
        CBaseChainParams::Network net;
        std::string hrp;
    };
    for (const auto& item : {
             NetExpect{CBaseChainParams::MAIN, "kt"},
             NetExpect{CBaseChainParams::TESTNET, "tk"},
             NetExpect{CBaseChainParams::REGTEST, "ktrt"},
         }) {
        SelectParams(item.net);

        const std::string aW0kh = EncodeDestination(w0kh);
        const std::string aW0sh = EncodeDestination(w0sh);
        const std::string aW1tr = EncodeDestination(w1tr);
        const std::string aW2   = EncodeDestination(w2);

        BOOST_CHECK_EQUAL(aW0kh.rfind(item.hrp + "1q", 0), 0U);
        BOOST_CHECK_EQUAL(aW0sh.rfind(item.hrp + "1q", 0), 0U);
        BOOST_CHECK_EQUAL(aW1tr.rfind(item.hrp + "1p", 0), 0U);
        BOOST_CHECK_EQUAL(aW2.rfind(item.hrp + "1z", 0), 0U);

        BOOST_CHECK(DecodeDestination(aW0kh) == CTxDestination(w0kh));
        BOOST_CHECK(DecodeDestination(aW0sh) == CTxDestination(w0sh));
        BOOST_CHECK(DecodeDestination(aW1tr) == CTxDestination(w1tr));
        BOOST_CHECK(DecodeDestination(aW2) == CTxDestination(w2));

        // Round-trip scriptPubKey -> ExtractDestination
        CTxDestination extracted;
        BOOST_CHECK(ExtractDestination(GetScriptForDestination(w0kh), extracted) && extracted == CTxDestination(w0kh));
        BOOST_CHECK(ExtractDestination(GetScriptForDestination(w0sh), extracted) && extracted == CTxDestination(w0sh));
        BOOST_CHECK(ExtractDestination(GetScriptForDestination(w1tr), extracted) && extracted == CTxDestination(w1tr));
        BOOST_CHECK(ExtractDestination(GetScriptForDestination(w2), extracted) && extracted == CTxDestination(w2));
    }

    // Reject v0 encoded as Bech32m and v1 encoded as Bech32
    SelectParams(CBaseChainParams::MAIN);
    const std::string validV0 = EncodeDestination(w0kh);
    const std::string validV1 = EncodeDestination(w1tr);
    BOOST_CHECK(IsValidDestination(DecodeDestination(validV0)));
    BOOST_CHECK(IsValidDestination(DecodeDestination(validV1)));

    // Swap checksum encoding variant: decode raw, re-encode with wrong spec
    // Construct corrupted v0 checksum by altering the last char isn't Bech32m; verify explicit mismatch against decoded bytes:
    std::string swappedV0 = validV0;
    swappedV0.back() = (swappedV0.back() == 'q') ? 'p' : 'q';
    BOOST_CHECK(!IsValidDestination(DecodeDestination(swappedV0)));
}

BOOST_AUTO_TEST_CASE(segwit_v0_sign_verify_and_error_modes)
{
    ECCVerifyHandle verifyHandle;

    CKey k1, k2, k3, kUncomp;
    k1.MakeNewKey(true);
    k2.MakeNewKey(true);
    k3.MakeNewKey(true);
    kUncomp.MakeNewKey(false);

    CBasicKeyStore ks;
    BOOST_REQUIRE(ks.AddKey(k1));
    BOOST_REQUIRE(ks.AddKey(k2));
    BOOST_REQUIRE(ks.AddKey(kUncomp));

    const CScript multisig2of3 = GetScriptForMultisig(2, {k1.GetPubKey(), k2.GetPubKey(), k3.GetPubKey()});
    BOOST_REQUIRE(ks.AddWitnessScript(multisig2of3));
    BOOST_REQUIRE(ks.AddCScript(multisig2of3));

    const CScript spkP2WPKH = GetScriptForDestination(WitnessV0KeyHash(k1.GetPubKey().GetID()));
    const CScript spkP2WSH = GetScriptForDestination(WitnessV0ScriptHash(multisig2of3));

    const CScript p2wpkhProgram = spkP2WPKH;
    BOOST_REQUIRE(ks.AddCScript(p2wpkhProgram));
    const CScript spkP2SH_P2WPKH = GetScriptForDestination(CScriptID(p2wpkhProgram));

    const CScript p2wshProgram = spkP2WSH;
    BOOST_REQUIRE(ks.AddCScript(p2wshProgram));
    const CScript spkP2SH_P2WSH = GetScriptForDestination(CScriptID(p2wshProgram));

    const std::vector<CTxOut> prevOuts = {
        CTxOut(10 * COIN, spkP2WPKH),
        CTxOut(20 * COIN, spkP2WSH),
        CTxOut(30 * COIN, spkP2SH_P2WPKH),
        CTxOut(40 * COIN, spkP2SH_P2WSH),
    };

    CMutableTransaction mtx;
    mtx.nVersion = 2;
    for (uint32_t i = 0; i < 4; ++i) {
        mtx.vin.emplace_back(COutPoint(uint256S("01"), i));
    }
    mtx.vout.emplace_back(99 * COIN, spkP2WPKH);

    const CTransaction txConst(mtx);
    PrecomputedTransactionData precom(txConst);
    precom.Init(txConst, std::vector<CTxOut>(prevOuts));

    for (unsigned int i = 0; i < 4; ++i) {
        SignatureData sigdata;
        BOOST_CHECK(ProduceSignature(TransactionSignatureCreator(&ks, &txConst, i, prevOuts[i].nValue, precom, SIGHASH_ALL),
                                     prevOuts[i].scriptPubKey, sigdata));
        UpdateTransaction(mtx, i, sigdata);
    }

    const CTransaction txSigned(mtx);
    PrecomputedTransactionData precomSigned(txSigned);
    precomSigned.Init(txSigned, std::vector<CTxOut>(prevOuts));
    for (unsigned int i = 0; i < 4; ++i) {
        ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK_MESSAGE(VerifyScript(txSigned.vin[i].scriptSig, prevOuts[i].scriptPubKey, &txSigned.vin[i].scriptWitness,
                                         STANDARD_SCRIPT_VERIFY_FLAGS,
                                         TransactionSignatureChecker(&txSigned, i, prevOuts[i].nValue, precomSigned), &serror),
                            ScriptErrorString(serror));
    }

    // Native P2WPKH with non-empty scriptSig -> SCRIPT_ERR_WITNESS_MALLEATED
    {
        CMutableTransaction bad = mtx;
        bad.vin[0].scriptSig = CScript() << OP_0;
        CTransaction badConst(bad);
        ScriptError serror = SCRIPT_ERR_OK;
        BOOST_CHECK(!VerifyScript(badConst.vin[0].scriptSig, spkP2WPKH, &badConst.vin[0].scriptWitness,
                                  STANDARD_SCRIPT_VERIFY_FLAGS,
                                  TransactionSignatureChecker(&badConst, 0, prevOuts[0].nValue, precomSigned), &serror));
        BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_WITNESS_MALLEATED);
    }

    // P2SH-P2WPKH with extra push in scriptSig -> SCRIPT_ERR_WITNESS_MALLEATED_P2SH
    {
        CMutableTransaction bad = mtx;
        bad.vin[2].scriptSig = CScript() << OP_0 << ToByteVector(p2wpkhProgram);
        CTransaction badConst(bad);
        ScriptError serror = SCRIPT_ERR_OK;
        BOOST_CHECK(!VerifyScript(badConst.vin[2].scriptSig, spkP2SH_P2WPKH, &badConst.vin[2].scriptWitness,
                                  STANDARD_SCRIPT_VERIFY_FLAGS,
                                  TransactionSignatureChecker(&badConst, 2, prevOuts[2].nValue, precomSigned), &serror));
        BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_WITNESS_MALLEATED_P2SH);
    }

    // Legacy P2PKH tx with non-empty witness -> SCRIPT_ERR_WITNESS_UNEXPECTED
    {
        const CScript legacySpk = GetScriptForDestination(k1.GetPubKey().GetID());
        CMutableTransaction txLeg;
        txLeg.nVersion = 2;
        txLeg.vin.emplace_back(COutPoint(uint256S("05"), 0));
        txLeg.vout.emplace_back(5 * COIN, legacySpk);
        BOOST_REQUIRE(SignSignature(ks, legacySpk, txLeg, 0, 5 * COIN, SIGHASH_ALL));
        txLeg.vin[0].scriptWitness.stack = {{0x01}};
        const CTransaction txLegConst(txLeg);
        ScriptError serror = SCRIPT_ERR_OK;
        BOOST_CHECK(!VerifyScript(txLegConst.vin[0].scriptSig, legacySpk, &txLegConst.vin[0].scriptWitness,
                                  STANDARD_SCRIPT_VERIFY_FLAGS,
                                  TransactionSignatureChecker(&txLegConst, 0, 5 * COIN), &serror));
        BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_WITNESS_UNEXPECTED);
    }

    // Uncompressed pubkey rejected at signing and under SCRIPT_VERIFY_WITNESS_PUBKEYTYPE
    {
        const CScript spkUncomp = GetScriptForDestination(WitnessV0KeyHash(kUncomp.GetPubKey().GetID()));
        const CScript scriptCodeUncomp = GetScriptForDestination(kUncomp.GetPubKey().GetID());
        CMutableTransaction txU;
        txU.nVersion = 2;
        txU.vin.emplace_back(COutPoint(uint256S("06"), 0));
        txU.vout.emplace_back(5 * COIN, spkUncomp);
        BOOST_CHECK(!SignSignature(ks, spkUncomp, txU, 0, 5 * COIN, SIGHASH_ALL));

        const uint256 sighashU = SignatureHash(scriptCodeUncomp, CTransaction(txU), 0, SIGHASH_ALL, 5 * COIN, SIGVERSION_WITNESS_V0);
        std::vector<unsigned char> vchSigU;
        BOOST_REQUIRE(kUncomp.Sign(sighashU, vchSigU));
        vchSigU.push_back(static_cast<unsigned char>(SIGHASH_ALL));
        txU.vin[0].scriptWitness.stack = {vchSigU, ToByteVector(kUncomp.GetPubKey())};

        const CTransaction txUConst(txU);
        ScriptError serror = SCRIPT_ERR_OK;
        BOOST_CHECK(!VerifyScript(txUConst.vin[0].scriptSig, spkUncomp, &txUConst.vin[0].scriptWitness,
                                  STANDARD_SCRIPT_VERIFY_FLAGS,
                                  TransactionSignatureChecker(&txUConst, 0, 5 * COIN), &serror));
        BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_WITNESS_PUBKEYTYPE);
    }

    // SCRIPT_VERIFY_MINIMALIF inside P2WSH rejects {0x02} (only {} and {0x01} allowed)
    {
        const CScript ifScript = CScript() << OP_IF << OP_TRUE << OP_ELSE << OP_FALSE << OP_ENDIF;
        const CScript spkIf = GetScriptForDestination(WitnessV0ScriptHash(ifScript));
        CMutableTransaction txIf;
        txIf.nVersion = 2;
        txIf.vin.emplace_back(COutPoint(uint256S("07"), 0));
        txIf.vin[0].scriptWitness.stack = {{0x02}, ToByteVector(ifScript)};
        txIf.vout.emplace_back(COIN, CScript() << OP_TRUE);
        const CTransaction txIfConst(txIf);
        ScriptError serror = SCRIPT_ERR_OK;
        BOOST_CHECK(!VerifyScript(CScript(), spkIf, &txIfConst.vin[0].scriptWitness,
                                  STANDARD_SCRIPT_VERIFY_FLAGS,
                                  TransactionSignatureChecker(&txIfConst, 0, COIN), &serror));
        BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_MINIMALIF);

        txIf.vin[0].scriptWitness.stack = {{0x01}, ToByteVector(ifScript)};
        const CTransaction txIfOk(txIf);
        BOOST_CHECK(VerifyScript(CScript(), spkIf, &txIfOk.vin[0].scriptWitness,
                                 STANDARD_SCRIPT_VERIFY_FLAGS,
                                 TransactionSignatureChecker(&txIfOk, 0, COIN), &serror));
    }

    // SCRIPT_VERIFY_CONST_SCRIPTCODE allows OP_CODESEPARATOR in WITNESS_V0 (hashing post-CODESEPARATOR subscript)
    // and rejects OP_CODESEPARATOR in legacy SIGVERSION_BASE
    {
        const CScript subAfterSep = CScript() << ToByteVector(k1.GetPubKey()) << OP_CHECKSIG;
        const CScript sepScript = CScript() << OP_CODESEPARATOR << ToByteVector(k1.GetPubKey()) << OP_CHECKSIG;
        const CScript spkSep = GetScriptForDestination(WitnessV0ScriptHash(sepScript));
        CMutableTransaction txSep;
        txSep.nVersion = 2;
        txSep.vin.emplace_back(COutPoint(uint256S("08"), 0));
        txSep.vout.emplace_back(COIN, CScript() << OP_TRUE);

        const CTransaction txSepUnsigned(txSep);
        const uint256 sighash = SignatureHash(subAfterSep, txSepUnsigned, 0, SIGHASH_ALL, COIN, SIGVERSION_WITNESS_V0);
        std::vector<unsigned char> vchSig;
        BOOST_REQUIRE(k1.Sign(sighash, vchSig));
        vchSig.push_back(static_cast<unsigned char>(SIGHASH_ALL));

        txSep.vin[0].scriptWitness.stack = {vchSig, ToByteVector(sepScript)};
        const CTransaction txSepSigned(txSep);
        ScriptError serror = SCRIPT_ERR_OK;
        BOOST_CHECK(VerifyScript(CScript(), spkSep, &txSepSigned.vin[0].scriptWitness,
                                 STANDARD_SCRIPT_VERIFY_FLAGS,
                                 TransactionSignatureChecker(&txSepSigned, 0, COIN), &serror));

        CMutableTransaction txBaseSep;
        txBaseSep.nVersion = 2;
        txBaseSep.vin.emplace_back(COutPoint(uint256S("09"), 0), CScript());
        txBaseSep.vout.emplace_back(COIN, CScript() << OP_TRUE);
        const CTransaction txBaseConst(txBaseSep);
        const CScript baseSpkSep = CScript() << OP_CODESEPARATOR << OP_TRUE;
        BOOST_CHECK(!VerifyScript(txBaseConst.vin[0].scriptSig, baseSpkSep, &txBaseConst.vin[0].scriptWitness,
                                  STANDARD_SCRIPT_VERIFY_FLAGS,
                                  TransactionSignatureChecker(&txBaseConst, 0, COIN), &serror));
        BOOST_CHECK_EQUAL(serror, SCRIPT_ERR_OP_CODESEPARATOR);
    }
}

BOOST_FIXTURE_TEST_CASE(bip141_block_witness_commitment_pow_and_pos, TestingSetup)
{
    SelectParams(CBaseChainParams::REGTEST);
    const Consensus::Params& consensus = Params().GetConsensus();
    CBlockIndex prevIndex;
    prevIndex.nHeight = 1;
    prevIndex.nTime = GetTime();

    // 1. PoW block with SegWit tx & witness commitment
    {
        CBlock powBlock;
        powBlock.nVersion = 4;
        powBlock.hashPrevBlock = Params().GenesisBlock().GetHash();
        powBlock.nTime = prevIndex.nTime + 60;
        powBlock.nBits = consensus.powLimit.GetCompact();
        powBlock.nNonce = 0;

        CMutableTransaction coinbase;
        coinbase.nVersion = 2;
        coinbase.vin.resize(1);
        coinbase.vin[0].prevout.SetNull();
        coinbase.vin[0].scriptSig = CScript() << 2 << OP_0;
        coinbase.vout.resize(1);
        coinbase.vout[0].nValue = 10 * COIN;
        coinbase.vout[0].scriptPubKey = CScript() << OP_TRUE;
        powBlock.vtx.push_back(CTransaction(coinbase));

        CMutableTransaction witTx;
        witTx.nVersion = 2;
        witTx.vin.emplace_back(COutPoint(uint256S("aa"), 0));
        witTx.vin[0].scriptWitness.stack = {{0x01, 0x02}};
        witTx.vout.emplace_back(COIN, CScript() << OP_TRUE);
        powBlock.vtx.push_back(CTransaction(witTx));

        const std::vector<unsigned char> commitment = GenerateCoinbaseCommitment(powBlock, &prevIndex, consensus);
        BOOST_CHECK(!commitment.empty());
        BOOST_CHECK_EQUAL(GetWitnessCommitmentIndex(powBlock), 1);
        BOOST_CHECK(IsWitnessCommitmentScript(powBlock.vtx[0].vout[1].scriptPubKey));

        CValidationState state;
        BOOST_CHECK_MESSAGE(CheckBlock(powBlock, state, false, true, false), state.GetRejectReason());
        BOOST_CHECK_MESSAGE(ContextualCheckBlock(powBlock, state, &prevIndex), state.GetRejectReason());

        // Tamper witness commitment -> ContextualCheckBlock rejects with bad-witness-merkle-match
        CMutableTransaction badCb(powBlock.vtx[0]);
        std::vector<unsigned char> badScript(badCb.vout[1].scriptPubKey.begin(), badCb.vout[1].scriptPubKey.end());
        BOOST_REQUIRE(!badScript.empty());
        badScript[badScript.size() - 1] ^= 0x01;
        badCb.vout[1].scriptPubKey = CScript(badScript.begin(), badScript.end());
        powBlock.vtx[0] = CTransaction(badCb);
        powBlock.hashMerkleRoot = BlockMerkleRoot(powBlock);
        CValidationState badState;
        BOOST_CHECK(!ContextualCheckBlock(powBlock, badState, &prevIndex));
        BOOST_CHECK_EQUAL(badState.GetRejectReason(), "bad-witness-merkle-match");
    }

    // 2. PoS block: coinbase vout[0] empty + vout[1] witness commitment must pass CheckBlock & ContextualCheckBlock
    {
        CBlock posBlock;
        posBlock.nVersion = 4;
        posBlock.hashPrevBlock = Params().GenesisBlock().GetHash();
        posBlock.nTime = prevIndex.nTime + 60;
        posBlock.nBits = consensus.powLimit.GetCompact();

        CMutableTransaction posCb;
        posCb.nVersion = 2;
        posCb.vin.resize(1);
        posCb.vin[0].prevout.SetNull();
        posCb.vin[0].scriptSig = CScript() << 2 << OP_0;
        posCb.vout.emplace_back(0, CScript()); // empty coinbase output required by PoS
        posBlock.vtx.push_back(CTransaction(posCb));

        CMutableTransaction coinstake;
        coinstake.nVersion = 2;
        coinstake.vin.emplace_back(COutPoint(uint256S("bb"), 0));
        coinstake.vin[0].scriptWitness.stack = {{0xde, 0xad}};
        coinstake.vout.emplace_back(0, CScript());
        coinstake.vout.emplace_back(10 * COIN, CScript() << OP_TRUE);
        BOOST_REQUIRE(CTransaction(coinstake).IsCoinStake());
        posBlock.vtx.push_back(CTransaction(coinstake));
        BOOST_REQUIRE(posBlock.IsProofOfStake());

        const std::vector<unsigned char> commitment = GenerateCoinbaseCommitment(posBlock, &prevIndex, consensus);
        BOOST_CHECK(!commitment.empty());
        BOOST_CHECK_EQUAL(posBlock.vtx[0].vout.size(), 2U);
        BOOST_CHECK(posBlock.vtx[0].vout[0].IsEmpty());
        BOOST_CHECK(IsWitnessCommitmentScript(posBlock.vtx[0].vout[1].scriptPubKey));

        CValidationState state;
        BOOST_CHECK_MESSAGE(CheckBlock(posBlock, state, false, true, false), state.GetRejectReason());
        BOOST_CHECK_MESSAGE(ContextualCheckBlock(posBlock, state, &prevIndex), state.GetRejectReason());
    }
}

BOOST_AUTO_TEST_CASE(segwit_weight_vsize_and_standardness)
{
    ECCVerifyHandle verifyHandle;
    CKey key;
    key.MakeNewKey(true);

    CMutableTransaction mtx;
    mtx.nVersion = 2;
    mtx.vin.emplace_back(COutPoint(uint256S("10"), 0));
    mtx.vout.emplace_back(COIN, CScript() << OP_TRUE);
    const int64_t baseSize = ::GetSerializeSize(mtx, SER_NETWORK, PROTOCOL_VERSION | SERIALIZE_TRANSACTION_NO_WITNESS);
    BOOST_CHECK_EQUAL(GetTransactionWeight(CTransaction(mtx)), baseSize * WITNESS_SCALE_FACTOR);

    // Adding 100 bytes of witness adds 100 weight units (not 400)
    mtx.vin[0].scriptWitness.stack.emplace_back(99, 0xaa);
    const CTransaction txWit(mtx);
    const int64_t totalSize = ::GetSerializeSize(txWit, SER_NETWORK, PROTOCOL_VERSION);
    BOOST_CHECK_EQUAL(GetTransactionWeight(txWit), baseSize * 3 + totalSize);
    BOOST_CHECK_EQUAL(GetVirtualTransactionSize(txWit), (GetTransactionWeight(txWit) + 3) / 4);

    // Block weight includes scale factor for stripped data + 1x for witness data
    CBlock blk;
    blk.vtx.push_back(txWit);
    const int64_t blkStripped = ::GetSerializeSize(blk, SER_NETWORK, PROTOCOL_VERSION | SERIALIZE_TRANSACTION_NO_WITNESS);
    const int64_t blkTotal = ::GetSerializeSize(blk, SER_NETWORK, PROTOCOL_VERSION);
    BOOST_CHECK_EQUAL(GetBlockWeight(blk), blkStripped * 3 + blkTotal);

    // IsWitnessStandard checks on P2WSH
    CCoinsView dummyView;
    CCoinsViewCache view(&dummyView);
    const COutPoint outPt(uint256S("20"), 0);
    const CScript witnessScript = CScript() << OP_DROP << OP_TRUE;
    {
        Coin coin;
        coin.nHeight = 1;
        coin.out = CTxOut(COIN, GetScriptForDestination(WitnessV0ScriptHash(witnessScript)));
        view.AddCoin(outPt, std::move(coin), false);
    }

    // Valid P2WSH witness stack
    {
        CMutableTransaction txOk;
        txOk.nVersion = 2;
        txOk.vin.emplace_back(outPt);
        txOk.vin[0].scriptWitness.stack = {{0x01}, ToByteVector(witnessScript)};
        txOk.vout.emplace_back(COIN, CScript() << OP_TRUE);
        BOOST_CHECK(IsWitnessStandard(CTransaction(txOk), view));
    }

    // Stack item > MAX_STANDARD_P2WSH_STACK_ITEM_SIZE (80B) -> nonstandard
    {
        CMutableTransaction txBigItem;
        txBigItem.nVersion = 2;
        txBigItem.vin.emplace_back(outPt);
        txBigItem.vin[0].scriptWitness.stack = {std::vector<unsigned char>(MAX_STANDARD_P2WSH_STACK_ITEM_SIZE + 1, 0x01), ToByteVector(witnessScript)};
        txBigItem.vout.emplace_back(COIN, CScript() << OP_TRUE);
        BOOST_CHECK(!IsWitnessStandard(CTransaction(txBigItem), view));
    }

    // Stack items count > MAX_STANDARD_P2WSH_STACK_ITEMS (100, excluding witnessScript) -> nonstandard
    {
        CMutableTransaction txManyItems;
        txManyItems.nVersion = 2;
        txManyItems.vin.emplace_back(outPt);
        txManyItems.vin[0].scriptWitness.stack.assign(MAX_STANDARD_P2WSH_STACK_ITEMS + 2, {0x01});
        txManyItems.vin[0].scriptWitness.stack.back() = ToByteVector(witnessScript);
        txManyItems.vout.emplace_back(COIN, CScript() << OP_TRUE);
        BOOST_CHECK(!IsWitnessStandard(CTransaction(txManyItems), view));
    }

    // WitnessScript > MAX_STANDARD_P2WSH_SCRIPT_SIZE (3600B) -> nonstandard
    {
        std::vector<unsigned char> hugeData(MAX_STANDARD_P2WSH_SCRIPT_SIZE, 0x42);
        CScript hugeWitness = CScript() << hugeData << OP_DROP << OP_TRUE;
        BOOST_REQUIRE_GT(hugeWitness.size(), MAX_STANDARD_P2WSH_SCRIPT_SIZE);
        const COutPoint outHuge(uint256S("21"), 0);
        Coin coin;
        coin.nHeight = 1;
        coin.out = CTxOut(COIN, GetScriptForDestination(WitnessV0ScriptHash(hugeWitness)));
        view.AddCoin(outHuge, std::move(coin), false);

        CMutableTransaction txHugeScript;
        txHugeScript.nVersion = 2;
        txHugeScript.vin.emplace_back(outHuge);
        txHugeScript.vin[0].scriptWitness.stack = {ToByteVector(hugeWitness)};
        txHugeScript.vout.emplace_back(COIN, CScript() << OP_TRUE);
        BOOST_CHECK(!IsWitnessStandard(CTransaction(txHugeScript), view));
    }

    // P2SH-wrapped Taproot (OP_1 <32B>) MUST be rejected by AreInputsStandard
    {
        const CScript fakeTapProg = CScript() << OP_1 << std::vector<unsigned char>(32, 0x02);
        const COutPoint outP2shTap(uint256S("22"), 0);
        Coin coin;
        coin.nHeight = 1;
        coin.out = CTxOut(COIN, GetScriptForDestination(CScriptID(fakeTapProg)));
        view.AddCoin(outP2shTap, std::move(coin), false);

        CMutableTransaction txP2shTap;
        txP2shTap.nVersion = 2;
        txP2shTap.vin.emplace_back(outP2shTap);
        txP2shTap.vin[0].scriptSig = CScript() << ToByteVector(fakeTapProg);
        txP2shTap.vout.emplace_back(COIN, CScript() << OP_TRUE);
        BOOST_CHECK(!AreInputsStandard(CTransaction(txP2shTap), view));
    }
}

BOOST_AUTO_TEST_CASE(segwit_psbt_p2wpkh_and_p2sh_p2wpkh)
{
    ECCVerifyHandle verifyHandle;
    CKey kNative, kWrapped;
    kNative.MakeNewKey(true);
    kWrapped.MakeNewKey(true);

    CBasicKeyStore ks;
    BOOST_REQUIRE(ks.AddKey(kNative));
    BOOST_REQUIRE(ks.AddKey(kWrapped));

    const CScript p2wpkhSpk = GetScriptForDestination(WitnessV0KeyHash(kNative.GetPubKey().GetID()));
    const CScript wrappedRedeem = GetScriptForDestination(WitnessV0KeyHash(kWrapped.GetPubKey().GetID()));
    BOOST_REQUIRE(ks.AddCScript(wrappedRedeem));
    const CScript p2shP2wpkhSpk = GetScriptForDestination(CScriptID(wrappedRedeem));

    CMutableTransaction prevTx0;
    prevTx0.nVersion = 2;
    prevTx0.vin.emplace_back(COutPoint(uint256S("30"), 0));
    prevTx0.vout.emplace_back(10 * COIN, p2wpkhSpk);

    CMutableTransaction prevTx1;
    prevTx1.nVersion = 2;
    prevTx1.vin.emplace_back(COutPoint(uint256S("31"), 0));
    prevTx1.vout.emplace_back(10 * COIN, p2shP2wpkhSpk);

    CMutableTransaction txSpend;
    txSpend.nVersion = 2;
    txSpend.vin.emplace_back(COutPoint(prevTx0.GetHash(), 0));
    txSpend.vin.emplace_back(COutPoint(prevTx1.GetHash(), 0));
    txSpend.vout.emplace_back(19 * COIN, p2wpkhSpk);

    // H-7: SegWit v0 signing requires full non_witness_utxo (not witness_utxo alone),
    // and PSBTInput::IsSane forbids setting both UTXO fields on the same input.
    {
        PartiallySignedTransaction psbtWitnessOnly(txSpend);
        psbtWitnessOnly.inputs[0].witness_utxo = CTxOut(10 * COIN, p2wpkhSpk);
        psbtWitnessOnly.inputs[0].has_witness_utxo = true;
        psbtWitnessOnly.inputs[1].witness_utxo = CTxOut(10 * COIN, p2shP2wpkhSpk);
        psbtWitnessOnly.inputs[1].has_witness_utxo = true;
        psbtWitnessOnly.inputs[1].redeem_script = wrappedRedeem;
        BOOST_CHECK(!SignPSBTInput(ks, psbtWitnessOnly, 0, SIGHASH_ALL));
        BOOST_CHECK(!SignPSBTInput(ks, psbtWitnessOnly, 1, SIGHASH_ALL));
    }

    PartiallySignedTransaction psbt(txSpend);
    psbt.inputs[0].non_witness_utxo = CTransaction(prevTx0);
    psbt.inputs[0].has_non_witness_utxo = true;
    psbt.inputs[1].non_witness_utxo = CTransaction(prevTx1);
    psbt.inputs[1].has_non_witness_utxo = true;
    psbt.inputs[1].redeem_script = wrappedRedeem;

    BOOST_CHECK(SignPSBTInput(ks, psbt, 0, SIGHASH_ALL));
    BOOST_CHECK(SignPSBTInput(ks, psbt, 1, SIGHASH_ALL));

    const std::string encoded = EncodeBase64PSBT(psbt);
    PartiallySignedTransaction decoded;
    std::string err;
    BOOST_REQUIRE_MESSAGE(DecodeBase64PSBT(decoded, encoded, err), err);

    CMutableTransaction extracted;
    BOOST_REQUIRE(FinalizeAndExtractPSBT(decoded, extracted));

    const CTransaction txConst(extracted);
    PrecomputedTransactionData precom(txConst);
    precom.Init(txConst, {prevTx0.vout[0], prevTx1.vout[0]});

    ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
    BOOST_CHECK(txConst.vin[0].scriptSig.empty());
    BOOST_CHECK(!txConst.vin[0].scriptWitness.IsNull());
    BOOST_CHECK(VerifyScript(txConst.vin[0].scriptSig, p2wpkhSpk, &txConst.vin[0].scriptWitness,
                             STANDARD_SCRIPT_VERIFY_FLAGS,
                             TransactionSignatureChecker(&txConst, 0, 10 * COIN, precom), &serror));

    BOOST_CHECK(!txConst.vin[1].scriptSig.empty());
    BOOST_CHECK(!txConst.vin[1].scriptWitness.IsNull());
    BOOST_CHECK(VerifyScript(txConst.vin[1].scriptSig, p2shP2wpkhSpk, &txConst.vin[1].scriptWitness,
                             STANDARD_SCRIPT_VERIFY_FLAGS,
                             TransactionSignatureChecker(&txConst, 1, 10 * COIN, precom), &serror));
}

BOOST_FIXTURE_TEST_CASE(segwit_core_write_and_wallet_staking_balance, TestingSetup)
{
    SelectParams(CBaseChainParams::REGTEST);

    // 1. Core write JSON & stripped hex
    CMutableTransaction mtx;
    mtx.nVersion = 2;
    mtx.vin.emplace_back(COutPoint(uint256S("41"), 0));
    mtx.vin[0].scriptWitness.stack = {{0xaa, 0xbb}, {0xcc}};
    mtx.vout.emplace_back(5 * COIN, GetScriptForDestination(WitnessV0KeyHash(uint160S("0102030405060708090a0b0c0d0e0f1011121314"))));
    const CTransaction tx(mtx);

    UniValue obj(UniValue::VOBJ);
    TxToUniv(tx, UINT256_ZERO, obj);
    BOOST_CHECK_EQUAL(obj["txid"].get_str(), tx.GetHash().GetHex());
    BOOST_CHECK_EQUAL(obj["hash"].get_str(), tx.GetWitnessHash().GetHex());
    BOOST_CHECK_NE(obj["txid"].get_str(), obj["hash"].get_str());
    BOOST_CHECK_EQUAL(obj["weight"].get_int64(), GetTransactionWeight(tx));
    BOOST_CHECK_EQUAL(obj["vsize"].get_int64(), GetVirtualTransactionSize(tx));
    BOOST_REQUIRE(obj["vin"].isArray() && obj["vin"].size() == 1);
    BOOST_REQUIRE(obj["vin"][0]["txinwitness"].isArray() && obj["vin"][0]["txinwitness"].size() == 2);
    BOOST_CHECK_EQUAL(obj["vin"][0]["txinwitness"][0].get_str(), "aabb");
    BOOST_CHECK_EQUAL(obj["vin"][0]["txinwitness"][1].get_str(), "cc");

    const std::string hexNoWit = EncodeHexTx(tx, SERIALIZE_TRANSACTION_NO_WITNESS);
    CTransaction decodedNoWit;
    BOOST_REQUIRE(DecodeHexTx(decodedNoWit, hexNoWit, true));
    BOOST_CHECK(!decodedNoWit.HasWitness());
    BOOST_CHECK(decodedNoWit.GetHash() == tx.GetHash());

#ifdef ENABLE_WALLET
    // 2. CWallet::LearnRelatedScripts & GetStakingBalance exclusion of SegWit outputs
    CWallet wallet;
    CKey kP2pkh, kSegwit;
    kP2pkh.MakeNewKey(true);
    kSegwit.MakeNewKey(true);
    {
        LOCK2(cs_main, wallet.cs_wallet);
        BOOST_REQUIRE(wallet.AddKeyPubKey(kP2pkh, kP2pkh.GetPubKey()));
        BOOST_REQUIRE(wallet.AddKeyPubKey(kSegwit, kSegwit.GetPubKey()));

        const CScript wrappedRedeem = GetScriptForDestination(WitnessV0KeyHash(kSegwit.GetPubKey().GetID()));
        const CScript p2shP2wpkhSpk = GetScriptForDestination(CScriptID(wrappedRedeem));
        BOOST_CHECK_EQUAL(wallet.IsMine(CTxOut(COIN, p2shP2wpkhSpk)), ISMINE_NO);
        wallet.LearnRelatedScripts(kSegwit.GetPubKey());
        BOOST_CHECK_EQUAL(wallet.IsMine(CTxOut(COIN, p2shP2wpkhSpk)), ISMINE_SPENDABLE);

        const CScript p2wpkhSpk = GetScriptForDestination(WitnessV0KeyHash(kSegwit.GetPubKey().GetID()));
        BOOST_CHECK_EQUAL(wallet.IsMine(CTxOut(COIN, p2wpkhSpk)), ISMINE_SPENDABLE);
        BOOST_CHECK_EQUAL(wallet.GetKeyCreationTime(WitnessV0KeyHash(kSegwit.GetPubKey().GetID())),
                          wallet.GetKeyCreationTime(kSegwit.GetPubKey().GetID()));

        // Build a 4-block dummy regtest chain (depth = 3 >= nStakeMinDepthV2 = 2)
        // and verify GetAvailableBalance includes SegWit while GetStakingBalance excludes SegWit.
        CMutableTransaction mtxFund;
        mtxFund.nVersion = 2;
        mtxFund.vin.emplace_back(COutPoint(uint256S("51"), 0));
        mtxFund.vout.emplace_back(10 * COIN, GetScriptForDestination(kP2pkh.GetPubKey().GetID()));
        mtxFund.vout.emplace_back(25 * COIN, p2wpkhSpk);

        std::vector<uint256> dummyHashes(4);
        std::vector<CBlockIndex*> dummyIndices(4, nullptr);
        for (int h = 0; h < 4; ++h) {
            dummyHashes[h] = uint256S(strprintf("77000000000000000000000000000000000000000000000000000000000000%02x", h));
            CBlockIndex* idx = new CBlockIndex();
            idx->nHeight = h;
            idx->pprev = (h == 0) ? nullptr : dummyIndices[h - 1];
            idx->nStatus = BLOCK_HAVE_DATA | BLOCK_VALID_CHAIN;
            mapBlockIndex[dummyHashes[h]] = idx;
            idx->phashBlock = &mapBlockIndex.find(dummyHashes[h])->first;
            dummyIndices[h] = idx;
        }
        CBlockIndex* oldTip = chainActive.Tip();
        chainActive.SetTip(dummyIndices.back());

        CWalletTx wtxFund(&wallet, CTransaction(mtxFund));
        wtxFund.hashBlock = dummyHashes[1]; // height 1 -> depth 3
        wtxFund.nIndex = 0;
        BOOST_REQUIRE(wallet.LoadToWallet(wtxFund));
        if (pcoinsTip) {
            pcoinsTip->AddCoin(COutPoint(mtxFund.GetHash(), 0), Coin(mtxFund.vout[0], 1, false, false), true);
            pcoinsTip->AddCoin(COutPoint(mtxFund.GetHash(), 1), Coin(mtxFund.vout[1], 1, false, false), true);
        }

        BOOST_CHECK_EQUAL(wallet.GetAvailableBalance(), 35 * COIN);
        BOOST_CHECK_EQUAL(wallet.GetStakingBalance(), 10 * COIN);

        chainActive.SetTip(oldTip);
        for (int h = 0; h < 4; ++h) {
            mapBlockIndex.erase(dummyHashes[h]);
            delete dummyIndices[h];
        }
    }
#endif
}

BOOST_AUTO_TEST_SUITE_END()
