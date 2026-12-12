// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "crypto/bls.h"
#include "crypto/musig2.h"
#include "crypto/sha256.h"
#include "key.h"
#include "keystore.h"
#include "policy/policy.h"
#include "psbt.h"
#include "rpc/server.h"
#include "script/interpreter.h"
#include "script/sign.h"
#include "script/standard.h"
#include "test/test_kristatech.h"
#include "utilstrencodings.h"

#include <boost/test/unit_test.hpp>

BOOST_FIXTURE_TEST_SUITE(psbt_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(psbt_non_taproot_requires_non_witness_utxo)
{
    CKey key;
    key.MakeNewKey(true);
    CBasicKeyStore keystore;
    BOOST_REQUIRE(keystore.AddKey(key));

    CMutableTransaction txPrev;
    txPrev.nVersion = 1;
    txPrev.vin.resize(1);
    txPrev.vin[0].prevout = COutPoint(uint256S("01"), 0);
    txPrev.vout.resize(1);
    txPrev.vout[0].nValue = 50 * COIN;
    txPrev.vout[0].scriptPubKey = GetScriptForDestination(key.GetPubKey().GetID());

    CMutableTransaction txSpend;
    txSpend.nVersion = 1;
    txSpend.vin.resize(1);
    txSpend.vin[0].prevout = COutPoint(txPrev.GetHash(), 0);
    txSpend.vout.resize(1);
    txSpend.vout[0].nValue = 49 * COIN;
    txSpend.vout[0].scriptPubKey = GetScriptForDestination(key.GetPubKey().GetID());

    // 1. Supplying only witness_utxo for a non-Taproot input must be refused (M-04 fee-overpayment defense)
    PartiallySignedTransaction psbtWitnessOnly(txSpend);
    psbtWitnessOnly.inputs[0].witness_utxo = txPrev.vout[0];
    BOOST_CHECK(!SignPSBTInput(keystore, psbtWitnessOnly, 0));

    // 2. Supplying a mismatched non_witness_utxo hash must also fail
    CMutableTransaction txWrong = txPrev;
    txWrong.nLockTime = 42;
    PartiallySignedTransaction psbtMismatch(txSpend);
    psbtMismatch.inputs[0].non_witness_utxo = CTransaction(txWrong);
    psbtMismatch.inputs[0].has_non_witness_utxo = true;
    BOOST_CHECK(!SignPSBTInput(keystore, psbtMismatch, 0));

    // 3. Supplying the matching full non_witness_utxo must sign, serialize cleanly, and finalize
    PartiallySignedTransaction psbtValid(txSpend);
    psbtValid.inputs[0].non_witness_utxo = CTransaction(txPrev);
    psbtValid.inputs[0].has_non_witness_utxo = true;
    BOOST_CHECK(SignPSBTInput(keystore, psbtValid, 0));

    const std::string encoded = EncodeBase64PSBT(psbtValid);
    PartiallySignedTransaction decoded;
    std::string err;
    BOOST_REQUIRE(DecodeBase64PSBT(decoded, encoded, err));

    CMutableTransaction extracted;
    BOOST_REQUIRE(FinalizeAndExtractPSBT(decoded, extracted));

    ScriptError serror = SCRIPT_ERR_OK;
    const CTransaction extractedConst(extracted);
    BOOST_CHECK(VerifyScript(
        extracted.vin[0].scriptSig,
        txPrev.vout[0].scriptPubKey,
        &extractedConst.vin[0].scriptWitness,
        STANDARD_SCRIPT_VERIFY_FLAGS,
        TransactionSignatureChecker(&extractedConst, 0, txPrev.vout[0].nValue),
        &serror));
}

BOOST_AUTO_TEST_CASE(psbt_decode_rejects_embedded_nul_and_oversize)
{
    PartiallySignedTransaction psbt;
    std::string err;

    std::string withNul = "cHNidP8=";
    withNul.push_back('\0');
    withNul += "AAAA";
    BOOST_CHECK(!DecodeBase64PSBT(psbt, withNul, err));

    std::string huge(10000001, 'A');
    BOOST_CHECK(!DecodeBase64PSBT(psbt, huge, err));
}

BOOST_AUTO_TEST_CASE(psbt_sign_rejects_sighash_mismatch_and_accepts_match)
{
    CKey key;
    key.MakeNewKey(true);
    CBasicKeyStore keystore;
    BOOST_REQUIRE(keystore.AddKey(key));

    CMutableTransaction txPrev;
    txPrev.nVersion = 1;
    txPrev.vin.resize(1);
    txPrev.vin[0].prevout = COutPoint(uint256S("02"), 0);
    txPrev.vout.resize(1);
    txPrev.vout[0].nValue = 25 * COIN;
    txPrev.vout[0].scriptPubKey = GetScriptForDestination(key.GetPubKey().GetID());

    CMutableTransaction txSpend;
    txSpend.nVersion = 1;
    txSpend.vin.resize(1);
    txSpend.vin[0].prevout = COutPoint(txPrev.GetHash(), 0);
    txSpend.vout.resize(1);
    txSpend.vout[0].nValue = 24 * COIN;
    txSpend.vout[0].scriptPubKey = GetScriptForDestination(key.GetPubKey().GetID());

    // H-17: SignPSBTInput must refuse to sign if PSBT input specifies a different sighash_type
    PartiallySignedTransaction psbtMismatch(txSpend);
    psbtMismatch.inputs[0].non_witness_utxo = CTransaction(txPrev);
    psbtMismatch.inputs[0].has_non_witness_utxo = true;
    psbtMismatch.inputs[0].sighash_type = SIGHASH_NONE | SIGHASH_ANYONECANPAY;
    BOOST_CHECK(!SignPSBTInput(keystore, psbtMismatch, 0, SIGHASH_ALL));

    // H-17: Matching SIGHASH_ALL succeeds cleanly
    PartiallySignedTransaction psbtMatchAll(txSpend);
    psbtMatchAll.inputs[0].non_witness_utxo = CTransaction(txPrev);
    psbtMatchAll.inputs[0].has_non_witness_utxo = true;
    psbtMatchAll.inputs[0].sighash_type = SIGHASH_ALL;
    BOOST_CHECK(SignPSBTInput(keystore, psbtMatchAll, 0, SIGHASH_ALL));
    BOOST_CHECK(!psbtMatchAll.inputs[0].final_script_sig.empty());

    // Matching SIGHASH_NONE|ANYONECANPAY also succeeds when requested explicitly
    PartiallySignedTransaction psbtMatchCustom(txSpend);
    psbtMatchCustom.inputs[0].non_witness_utxo = CTransaction(txPrev);
    psbtMatchCustom.inputs[0].has_non_witness_utxo = true;
    psbtMatchCustom.inputs[0].sighash_type = SIGHASH_NONE | SIGHASH_ANYONECANPAY;
    BOOST_CHECK(SignPSBTInput(keystore, psbtMatchCustom, 0, SIGHASH_NONE | SIGHASH_ANYONECANPAY));
    BOOST_CHECK(!psbtMatchCustom.inputs[0].final_script_sig.empty());
}

BOOST_AUTO_TEST_CASE(psbt_taproot_p2sh_multisig_merge_and_cap_hardening)
{
    // 1. P2SH 2-of-3 Multisig partial signing across two wallets + Merge + Finalize + Extract
    CKey k1, k2, k3;
    k1.MakeNewKey(true);
    k2.MakeNewKey(true);
    k3.MakeNewKey(true);
    CScript redeemScript = GetScriptForMultisig(2, {k1.GetPubKey(), k2.GetPubKey(), k3.GetPubKey()});
    CScript p2shSpk = GetScriptForDestination(CScriptID(redeemScript));

    CBasicKeyStore ks1, ks2;
    BOOST_REQUIRE(ks1.AddKey(k1));
    BOOST_REQUIRE(ks2.AddKey(k2));

    CMutableTransaction txPrevMulti;
    txPrevMulti.nVersion = 1;
    txPrevMulti.vin.emplace_back(COutPoint(uint256S("03"), 0));
    txPrevMulti.vout.emplace_back(10 * COIN, p2shSpk);

    // 2. Taproot key-path input (BIP86 tweaked tap_internal_key)
    CKey tapInternalKey;
    tapInternalKey.MakeNewKey(true);
    CXOnlyPubKey internalXOnly(tapInternalKey.GetPubKey());
    CPubKey tweakedPub = internalXOnly.CreateTapTweak(nullptr, nullptr);
    BOOST_REQUIRE(tweakedPub.IsValid());
    CScript tapSpk = GetScriptForDestination(WitnessV1Taproot(CXOnlyPubKey(tweakedPub)));
    BOOST_REQUIRE(ks1.AddKey(tapInternalKey));
    BOOST_REQUIRE(ks2.AddKey(tapInternalKey));

    CMutableTransaction txPrevTap;
    txPrevTap.nVersion = 2;
    txPrevTap.vin.emplace_back(COutPoint(uint256S("04"), 0));
    txPrevTap.vout.emplace_back(5 * COIN, tapSpk);

    CMutableTransaction txSpend;
    txSpend.nVersion = 2;
    txSpend.vin.emplace_back(COutPoint(txPrevMulti.GetHash(), 0));
    txSpend.vin.emplace_back(COutPoint(txPrevTap.GetHash(), 0));
    txSpend.vout.emplace_back(14 * COIN, GetScriptForDestination(k3.GetPubKey().GetID()));

    PartiallySignedTransaction psbtA(txSpend);
    psbtA.inputs[0].non_witness_utxo = CTransaction(txPrevMulti);
    psbtA.inputs[0].has_non_witness_utxo = true;
    psbtA.inputs[0].redeem_script = redeemScript;
    psbtA.inputs[1].witness_utxo = txPrevTap.vout[0];
    psbtA.inputs[1].tap_internal_key = uint256(std::vector<unsigned char>(internalXOnly.begin(), internalXOnly.end()));

    PartiallySignedTransaction psbtB = psbtA;

    // Wallet 1 signs input 0 partially (1 of 2 multisig -> returns false until threshold reached) and input 1 completely
    BOOST_CHECK(!SignPSBTInput(ks1, psbtA, 0, SIGHASH_ALL));
    BOOST_CHECK_EQUAL(psbtA.inputs[0].partial_sigs.size(), 1U);
    BOOST_CHECK(psbtA.inputs[0].final_script_sig.empty());
    BOOST_CHECK(SignPSBTInput(ks1, psbtA, 1, 0 /* SIGHASH_DEFAULT */));
    BOOST_CHECK(psbtA.inputs[1].final_script_sig.empty());
    BOOST_CHECK(!psbtA.inputs[1].final_script_witness.IsNull());
    BOOST_CHECK_EQUAL(psbtA.inputs[1].tap_key_sig.size(), 64U);

    // Wallet 2 signs input 0 with second key
    BOOST_CHECK(!SignPSBTInput(ks2, psbtB, 0, SIGHASH_ALL));
    BOOST_CHECK_EQUAL(psbtB.inputs[0].partial_sigs.size(), 1U);

    // Reject mixing non_witness_utxo and witness_utxo during Merge
    PartiallySignedTransaction psbtMixed = psbtA;
    psbtMixed.inputs[0] = PSBTInput();
    psbtMixed.inputs[0].witness_utxo = txPrevMulti.vout[0];
    PartiallySignedTransaction psbtMergeTarget = psbtA;
    BOOST_CHECK(!psbtMergeTarget.Merge(psbtMixed));

    // Merge compatible PSBTs -> FinalizePSBT clears tap_key_sig/tap_internal_key and verifies scripts
    BOOST_REQUIRE(psbtA.Merge(psbtB));
    BOOST_CHECK_EQUAL(psbtA.inputs[0].partial_sigs.size(), 2U);
    BOOST_REQUIRE(FinalizePSBT(psbtA));
    BOOST_CHECK(!psbtA.inputs[0].final_script_sig.empty());
    BOOST_CHECK(psbtA.inputs[0].final_script_witness.IsNull());
    BOOST_CHECK(psbtA.inputs[0].partial_sigs.empty());
    BOOST_CHECK(psbtA.inputs[0].redeem_script.empty());
    BOOST_CHECK(psbtA.inputs[1].final_script_sig.empty());
    BOOST_CHECK(!psbtA.inputs[1].final_script_witness.IsNull());
    BOOST_CHECK(psbtA.inputs[1].tap_key_sig.empty());
    BOOST_CHECK(psbtA.inputs[1].tap_internal_key.IsNull());

    CMutableTransaction extracted;
    BOOST_REQUIRE(FinalizeAndExtractPSBT(psbtA, extracted));
    const CTransaction txConst(extracted);
    PrecomputedTransactionData precom(txConst);
    precom.Init(txConst, {txPrevMulti.vout[0], txPrevTap.vout[0]});
    ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
    BOOST_CHECK(VerifyScript(txConst.vin[0].scriptSig, p2shSpk, &txConst.vin[0].scriptWitness,
                             STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_SIGPUSHONLY,
                             TransactionSignatureChecker(&txConst, 0, 10 * COIN, precom), &serror));
    BOOST_CHECK(txConst.vin[1].scriptSig.empty());
    BOOST_CHECK(VerifyScript(txConst.vin[1].scriptSig, tapSpk, &txConst.vin[1].scriptWitness,
                             STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_SIGPUSHONLY,
                             TransactionSignatureChecker(&txConst, 1, 5 * COIN, precom), &serror));

    // 3. Reject PSBT with > 4096 inputs directly during Unserialize
    CMutableTransaction hugeTx;
    hugeTx.vin.resize(4097);
    PartiallySignedTransaction hugePsbt(hugeTx);
    CDataStream ssHuge(SER_NETWORK, PROTOCOL_VERSION);
    ssHuge << hugePsbt;
    PartiallySignedTransaction parsedHuge;
    BOOST_CHECK_THROW(ssHuge >> parsedHuge, std::ios_base::failure);

    // 4. Reject invalid PSBT_IN_TAP_KEY_SIG length != 64 && != 65 during Unserialize
    CMutableTransaction smallTx;
    smallTx.vin.resize(1);
    PartiallySignedTransaction badSigPsbt(smallTx);
    badSigPsbt.inputs[0].tap_key_sig.assign(10, 0xaa);
    CDataStream ssBadSig(SER_NETWORK, PROTOCOL_VERSION);
    ssBadSig << badSigPsbt;
    PartiallySignedTransaction parsedBadSig;
    BOOST_CHECK_THROW(ssBadSig >> parsedBadSig, std::ios_base::failure);
}

namespace {

template <typename Fn>
CDataStream BuildRawSingleInputPSBTStream(const CTransaction& unsignedTx, Fn writeInputKV)
{
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss.write(reinterpret_cast<const char*>(PSBT_MAGIC_BYTES), sizeof(PSBT_MAGIC_BYTES));
    std::vector<unsigned char> gkey{PSBT_GLOBAL_UNSIGNED_TX};
    CDataStream txds(SER_NETWORK, PROTOCOL_VERSION | SERIALIZE_TRANSACTION_NO_WITNESS);
    txds << unsignedTx;
    ss << gkey << std::vector<unsigned char>(txds.begin(), txds.end());
    ss << PSBT_SEPARATOR;
    writeInputKV(ss);
    ss << PSBT_SEPARATOR; // end input 0
    for (size_t i = 0; i < unsignedTx.vout.size(); ++i) {
        ss << PSBT_SEPARATOR;
    }
    return ss;
}

template <typename Fn>
CDataStream BuildRawSingleOutputPSBTStream(const CTransaction& unsignedTx, Fn writeOutputKV)
{
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss.write(reinterpret_cast<const char*>(PSBT_MAGIC_BYTES), sizeof(PSBT_MAGIC_BYTES));
    std::vector<unsigned char> gkey{PSBT_GLOBAL_UNSIGNED_TX};
    CDataStream txds(SER_NETWORK, PROTOCOL_VERSION | SERIALIZE_TRANSACTION_NO_WITNESS);
    txds << unsignedTx;
    ss << gkey << std::vector<unsigned char>(txds.begin(), txds.end());
    ss << PSBT_SEPARATOR;
    for (size_t i = 0; i < unsignedTx.vin.size(); ++i) {
        ss << PSBT_SEPARATOR;
    }
    writeOutputKV(ss);
    ss << PSBT_SEPARATOR; // end output 0
    return ss;
}

struct PsbtSortedCoOwner {
    CKey key;
    CPubKey pk;
    CXOnlyPubKey xonly;
};

std::vector<PsbtSortedCoOwner> MakeSortedCoOwners(size_t n)
{
    std::vector<PsbtSortedCoOwner> res(n);
    for (size_t i = 0; i < n; ++i) {
        res[i].key.MakeNewKey(true);
        res[i].pk = res[i].key.GetPubKey();
        res[i].xonly = CXOnlyPubKey(res[i].pk);
    }
    std::sort(res.begin(), res.end(), [](const PsbtSortedCoOwner& a, const PsbtSortedCoOwner& b) {
        return a.pk < b.pk;
    });
    return res;
}

std::vector<unsigned char> MakePsbtTwoLeafCB(const CXOnlyPubKey& internalKey, bool parity, const uint256& siblingHash)
{
    std::vector<unsigned char> cb;
    cb.reserve(65);
    cb.push_back(static_cast<unsigned char>(0xc0 | (parity ? 1 : 0)));
    cb.insert(cb.end(), internalKey.begin(), internalKey.end());
    cb.insert(cb.end(), siblingHash.begin(), siblingHash.end());
    return cb;
}

} // namespace

BOOST_AUTO_TEST_CASE(psbt_bip371_bip373_serialization_merge_and_validation)
{
    ECCVerifyHandle verifyHandle;
    const std::vector<PsbtSortedCoOwner> coOwners = MakeSortedCoOwners(3);
    std::vector<CPubKey> partPks = {coOwners[0].pk, coOwners[1].pk, coOwners[2].pk};

    CXOnlyPubKey internalXOnly;
    musig2::KeyAggCache cache;
    BOOST_REQUIRE(musig2::KeyAgg(partPks, internalXOnly, cache, /*fSort=*/false));
    CPubKey aggPk;
    BOOST_REQUIRE(musig2::KeyAggGetPubKey(cache, aggPk));

    const CScript leaf0 = CScript() << std::vector<unsigned char>(coOwners[0].xonly.begin(), coOwners[0].xonly.end()) << OP_CHECKSIG;
    const CScript leaf1 = CScript() << std::vector<unsigned char>(coOwners[1].xonly.begin(), coOwners[1].xonly.end()) << OP_CHECKSIG;
    const uint256 hLeaf0 = ComputeTapLeafHash(0xc0, leaf0);
    const uint256 hLeaf1 = ComputeTapLeafHash(0xc0, leaf1);
    const uint256 merkleRoot = ComputeTapBranchHash(hLeaf0, hLeaf1);

    CXOnlyPubKey tweakedQ;
    bool parity = false;
    BOOST_REQUIRE(musig2::ApplyTapTweak(cache, &merkleRoot, tweakedQ, &parity));
    const std::vector<unsigned char> cb0 = MakePsbtTwoLeafCB(internalXOnly, parity, hLeaf1);

    CMutableTransaction txPrev;
    txPrev.nVersion = 2;
    txPrev.vin.emplace_back(COutPoint(uint256S("11"), 0));
    txPrev.vout.emplace_back(10 * COIN, GetScriptForDestination(WitnessV1Taproot(tweakedQ)));

    CMutableTransaction txSpend;
    txSpend.nVersion = 2;
    txSpend.vin.emplace_back(COutPoint(txPrev.GetHash(), 0));
    txSpend.vout.emplace_back(9 * COIN, GetScriptForDestination(WitnessV1Taproot(tweakedQ)));

    PartiallySignedTransaction psbt(txSpend);
    PSBTInput& in = psbt.inputs[0];
    in.witness_utxo = txPrev.vout[0];
    in.tap_internal_key = uint256(std::vector<unsigned char>(internalXOnly.begin(), internalXOnly.end()));
    in.m_tap_merkle_root = merkleRoot;
    in.m_tap_leaf_scripts[cb0] = std::make_pair(leaf0, static_cast<uint8_t>(0xc0));
    in.m_tap_script_sigs[std::make_pair(coOwners[0].xonly, hLeaf0)] = std::vector<unsigned char>(64, 0x31);
    KeyOriginInfo origin0{{0xde, 0xad, 0xbe, 0xef}, {0x80000056U, 0x80000000U, 0U}};
    in.m_tap_bip32_paths[coOwners[0].xonly] = std::make_pair(std::set<uint256>{hLeaf0, hLeaf1}, origin0);

    in.m_musig2_participants[aggPk] = partPks;
    MuSig2SessionKey skKeyPath{coOwners[0].pk, aggPk, uint256(), false};
    MuSig2SessionKey skScriptPath{coOwners[1].pk, aggPk, hLeaf0, true};
    in.m_musig2_pubnonces[skKeyPath] = std::vector<unsigned char>(66, 0x42);
    in.m_musig2_pubnonces[skScriptPath] = std::vector<unsigned char>(66, 0x43);
    in.m_musig2_partial_sigs[skKeyPath] = std::vector<unsigned char>(32, 0x54);
    in.m_musig2_partial_sigs[skScriptPath] = std::vector<unsigned char>(32, 0x55);
    std::vector<unsigned char> propKey{PSBT_IN_PROPRIETARY, 'K', 'T', 0x01};
    in.unknown[propKey] = {0x99, 0x88};

    PSBTOutput& out = psbt.outputs[0];
    out.tap_internal_key = in.tap_internal_key;
    out.m_tap_tree = {{1, 0xc0, leaf0}, {1, 0xc0, leaf1}};
    out.m_tap_bip32_paths[coOwners[0].xonly] = std::make_pair(std::set<uint256>{hLeaf0}, origin0);
    out.m_musig2_participants[aggPk] = partPks;

    // 1. Full base64 wire round-trip of all 10 new BIP-371/373 key types + unknown proprietary key
    const std::string encoded = EncodeBase64PSBT(psbt);
    PartiallySignedTransaction decoded;
    std::string err;
    BOOST_REQUIRE_MESSAGE(DecodeBase64PSBT(decoded, encoded, err), err);
    BOOST_CHECK(!decoded.inputs[0].IsNull());
    BOOST_CHECK(!decoded.outputs[0].IsNull());
    BOOST_CHECK(decoded.inputs[0].m_tap_merkle_root == merkleRoot);
    BOOST_CHECK(decoded.inputs[0].m_tap_leaf_scripts == in.m_tap_leaf_scripts);
    BOOST_CHECK(decoded.inputs[0].m_tap_script_sigs == in.m_tap_script_sigs);
    BOOST_CHECK(decoded.inputs[0].m_tap_bip32_paths == in.m_tap_bip32_paths);
    BOOST_CHECK(decoded.inputs[0].m_musig2_participants == in.m_musig2_participants);
    BOOST_CHECK(decoded.inputs[0].m_musig2_pubnonces == in.m_musig2_pubnonces);
    BOOST_CHECK(decoded.inputs[0].m_musig2_partial_sigs == in.m_musig2_partial_sigs);
    BOOST_CHECK(decoded.inputs[0].unknown == in.unknown);
    BOOST_CHECK(decoded.outputs[0].m_tap_tree == out.m_tap_tree);
    BOOST_CHECK(decoded.outputs[0].m_tap_bip32_paths == out.m_tap_bip32_paths);
    BOOST_CHECK(decoded.outputs[0].m_musig2_participants == out.m_musig2_participants);

    // 2. Verify decodepsbt & analyzepsbt JSON output for BIP-371 & BIP-373
    {
        JSONRPCRequest rpcReq;
        rpcReq.params.setArray();
        rpcReq.params.push_back(encoded);
        const UniValue decJson = decodepsbt(rpcReq);
        const UniValue decIn0 = find_value(decJson, "inputs")[0];
        BOOST_CHECK_EQUAL(find_value(decIn0, "taproot_merkle_root").get_str(), HexStr(merkleRoot.begin(), merkleRoot.end()));
        BOOST_REQUIRE_EQUAL(find_value(decIn0, "taproot_script_path_sigs").size(), 1U);
        BOOST_REQUIRE_EQUAL(find_value(decIn0, "taproot_scripts").size(), 1U);
        BOOST_REQUIRE_EQUAL(find_value(decIn0, "taproot_bip32_derivs").size(), 1U);
        BOOST_REQUIRE_EQUAL(find_value(decIn0, "musig2_participant_pubkeys").size(), 1U);
        BOOST_REQUIRE_EQUAL(find_value(decIn0, "musig2_pubnonces").size(), 2U);
        BOOST_REQUIRE_EQUAL(find_value(decIn0, "musig2_partial_sigs").size(), 2U);

        const UniValue decOut0 = find_value(decJson, "outputs")[0];
        BOOST_REQUIRE_EQUAL(find_value(decOut0, "taproot_tree").size(), 2U);
        BOOST_REQUIRE_EQUAL(find_value(decOut0, "taproot_bip32_derivs").size(), 1U);
        BOOST_REQUIRE_EQUAL(find_value(decOut0, "musig2_participant_pubkeys").size(), 1U);

        const UniValue anaJson = analyzepsbt(rpcReq);
        BOOST_CHECK_EQUAL(find_value(anaJson, "inputs")[0]["next"].get_str(), "finalizer");
    }

    // 3. Reject malformed BIP-371 & BIP-373 encodings during Unserialize
    const CTransaction unsignedTx(psbt.tx);
    auto expectBadInput = [&](const std::vector<unsigned char>& rawKey, const std::vector<unsigned char>& rawVal) {
        CDataStream ss = BuildRawSingleInputPSBTStream(unsignedTx, [&](CDataStream& s) {
            s << rawKey << rawVal;
        });
        PartiallySignedTransaction bad;
        BOOST_CHECK_THROW(ss >> bad, std::ios_base::failure);
    };
    auto expectBadOutput = [&](const std::vector<unsigned char>& rawKey, const std::vector<unsigned char>& rawVal) {
        CDataStream ss = BuildRawSingleOutputPSBTStream(unsignedTx, [&](CDataStream& s) {
            s << rawKey << rawVal;
        });
        PartiallySignedTransaction bad;
        BOOST_CHECK_THROW(ss >> bad, std::ios_base::failure);
    };

    expectBadInput(std::vector<unsigned char>(64, PSBT_IN_TAP_SCRIPT_SIG), std::vector<unsigned char>(64, 0x11)); // key len 64 != 65
    expectBadInput(std::vector<unsigned char>(65, PSBT_IN_TAP_SCRIPT_SIG), std::vector<unsigned char>(63, 0x11)); // sig len 63
    {
        std::vector<unsigned char> kLeaf{PSBT_IN_TAP_LEAF_SCRIPT};
        kLeaf.insert(kLeaf.end(), cb0.begin(), cb0.end());
        std::vector<unsigned char> vBadVer(leaf0.begin(), leaf0.end());
        vBadVer.push_back(0xc2); // mismatched leaf version vs cb0[0]=0xc0
        expectBadInput(kLeaf, vBadVer);
        kLeaf.pop_back(); // bad cb size
        expectBadInput(kLeaf, std::vector<unsigned char>{0x51, 0xc0});
    }
    expectBadInput(std::vector<unsigned char>{PSBT_IN_TAP_MERKLE_ROOT}, std::vector<unsigned char>(31, 0xaa));
    expectBadInput(std::vector<unsigned char>(32, PSBT_IN_TAP_BIP32_DERIVATION), std::vector<unsigned char>(5, 0x00));
    {
        std::vector<unsigned char> kAgg{PSBT_IN_MUSIG2_PARTICIPANT_PUBKEYS};
        kAgg.insert(kAgg.end(), aggPk.begin(), aggPk.end());
        expectBadInput(kAgg, std::vector<unsigned char>(34, 0x02)); // non-33 multiple
        std::vector<unsigned char> badHeader(33, 0x04);
        expectBadInput(kAgg, badHeader); // uncompressed 0x04 header
    }
    {
        std::vector<unsigned char> kNonce{PSBT_IN_MUSIG2_PUB_NONCE};
        kNonce.insert(kNonce.end(), 67, 0x02); // len 68 != 67/99
        expectBadInput(kNonce, std::vector<unsigned char>(66, 0x11));
        std::vector<unsigned char> kGood = {PSBT_IN_MUSIG2_PUB_NONCE};
        kGood.insert(kGood.end(), coOwners[0].pk.begin(), coOwners[0].pk.end());
        kGood.insert(kGood.end(), aggPk.begin(), aggPk.end());
        expectBadInput(kGood, std::vector<unsigned char>(65, 0x11)); // val len != 66
        kGood[0] = PSBT_IN_MUSIG2_PARTIAL_SIG;
        expectBadInput(kGood, std::vector<unsigned char>(33, 0x11)); // val len != 32
    }
    {
        // Incomplete and invalid BIP-371 TapTrees
        expectBadOutput({PSBT_OUT_TAP_TREE}, {});
        expectBadOutput({PSBT_OUT_TAP_TREE}, psbt_detail::SerializeTapTreeValue({{1, 0xc0, leaf0}}));
        expectBadOutput({PSBT_OUT_TAP_TREE}, psbt_detail::SerializeTapTreeValue({{0, 0xc0, leaf0}, {0, 0xc0, leaf1}}));
        expectBadOutput({PSBT_OUT_TAP_TREE}, psbt_detail::SerializeTapTreeValue({{0, 0xc1, leaf0}}));
    }

    // 4. Merge conflict rejections leave destination untouched, while compatible unions merge cleanly
    {
        PartiallySignedTransaction base = psbt;
        PartiallySignedTransaction other = psbt;
        other.inputs[0].m_tap_merkle_root = GetRandHash();
        BOOST_CHECK(!base.Merge(other));

        other = psbt;
        other.inputs[0].m_tap_script_sigs[std::make_pair(coOwners[0].xonly, hLeaf0)][0] ^= 0xff;
        BOOST_CHECK(!base.Merge(other));

        other = psbt;
        other.inputs[0].m_tap_leaf_scripts[cb0].second = 0xc2;
        BOOST_CHECK(!base.Merge(other));

        other = psbt;
        other.inputs[0].m_tap_bip32_paths[coOwners[0].xonly].second.fingerprint[0] ^= 1;
        BOOST_CHECK(!base.Merge(other));

        other = psbt;
        std::reverse(other.inputs[0].m_musig2_participants[aggPk].begin(), other.inputs[0].m_musig2_participants[aggPk].end());
        BOOST_CHECK(!base.Merge(other));

        other = psbt;
        other.inputs[0].m_musig2_pubnonces[skKeyPath][0] ^= 0xff;
        BOOST_CHECK(!base.Merge(other));

        other = psbt;
        other.inputs[0].m_musig2_partial_sigs[skKeyPath][0] ^= 0xff;
        BOOST_CHECK(!base.Merge(other));

        // Conflicting output m_tap_tree rejects and preserves original base.inputs & outputs
        other = psbt;
        other.outputs[0].m_tap_tree = {{0, 0xc0, leaf0}};
        PartiallySignedTransaction partialNewNonce = psbt;
        MuSig2SessionKey sk2{coOwners[2].pk, aggPk, uint256(), false};
        other.inputs[0].m_musig2_pubnonces[sk2] = std::vector<unsigned char>(66, 0x77);
        BOOST_CHECK(!base.Merge(other));
        BOOST_CHECK_EQUAL(base.inputs[0].m_musig2_pubnonces.count(sk2), 0U);

        // Compatible BIP-32 leaf_hash union succeeds
        PartiallySignedTransaction pLeft(txSpend);
        pLeft.inputs[0].m_tap_bip32_paths[coOwners[0].xonly] = std::make_pair(std::set<uint256>{hLeaf0}, origin0);
        PartiallySignedTransaction pRight(txSpend);
        pRight.inputs[0].m_tap_bip32_paths[coOwners[0].xonly] = std::make_pair(std::set<uint256>{hLeaf1}, origin0);
        BOOST_REQUIRE(pLeft.Merge(pRight));
        BOOST_CHECK_EQUAL(pLeft.inputs[0].m_tap_bip32_paths[coOwners[0].xonly].first.size(), 2U);
    }
}

BOOST_AUTO_TEST_CASE(psbt_bip373_musig2_keypath_and_bip371_tapscript_ctv_exit)
{
    ECCVerifyHandle verifyHandle;
    const std::vector<PsbtSortedCoOwner> coOwners = MakeSortedCoOwners(3);
    const std::vector<CPubKey> partPks = {coOwners[0].pk, coOwners[1].pk, coOwners[2].pk};
    const std::vector<CXOnlyPubKey> xOnly3 = {coOwners[0].xonly, coOwners[1].xonly, coOwners[2].xonly};

    const CAmount COLLATERAL = 4200 * COIN;
    const CAmount REFUND_FEE = 100000;
    const CAmount NET_REFUND = COLLATERAL - REFUND_FEE;
    const uint32_t CSV_LOCK = 43200;

    const std::vector<CScript> refundScripts = {
        GetScriptForDestination(coOwners[0].pk.GetID()),
        GetScriptForDestination(WitnessV0KeyHash(coOwners[1].pk.GetID())),
        GetScriptForDestination(WitnessV1Taproot(coOwners[2].xonly)),
    };
    const CAmount amt0 = (NET_REFUND * 5000) / 10000;
    const CAmount amt1 = (NET_REFUND * 3000) / 10000;
    const CAmount amt2 = NET_REFUND - amt0 - amt1;

    CMutableTransaction txRefundTemplate;
    txRefundTemplate.nVersion = 2;
    txRefundTemplate.nLockTime = 0;
    txRefundTemplate.vin.emplace_back(COutPoint(), CScript(), CSV_LOCK);
    txRefundTemplate.vout.emplace_back(amt0, refundScripts[0]);
    txRefundTemplate.vout.emplace_back(amt1, refundScripts[1]);
    txRefundTemplate.vout.emplace_back(amt2, refundScripts[2]);
    const uint256 hCtvRefund = DefaultCheckTemplateVerifyHash(CTransaction(txRefundTemplate), 0);

    // KTIP-0013 Leaf 0: Unilateral CSV + OP_CTV refund covenant requiring 1-of-3 co-owner Schnorr sig
    const CScript leaf0 = CScript()
        << static_cast<int64_t>(CSV_LOCK) << OP_CHECKSEQUENCEVERIFY << OP_DROP
        << ToByteVector(hCtvRefund) << OP_CHECKTEMPLATEVERIFY << OP_DROP
        << std::vector<unsigned char>(xOnly3[0].begin(), xOnly3[0].end()) << OP_CHECKSIG
        << std::vector<unsigned char>(xOnly3[1].begin(), xOnly3[1].end()) << OP_CHECKSIGADD
        << std::vector<unsigned char>(xOnly3[2].begin(), xOnly3[2].end()) << OP_CHECKSIGADD
        << static_cast<int64_t>(1) << OP_GREATERTHANOREQUAL;

    // KTIP-0013 Leaf 1: Unspendable KTPROTX admin leaf (2-of-3)
    const CScript leaf1 = CScript() << OP_FALSE << OP_IF
        << std::vector<unsigned char>{'K', 'T', 'P', 'R', 'O', 'T', 'X'}
        << static_cast<int64_t>(2)
        << std::vector<unsigned char>(xOnly3[0].begin(), xOnly3[0].end())
        << std::vector<unsigned char>(xOnly3[1].begin(), xOnly3[1].end())
        << std::vector<unsigned char>(xOnly3[2].begin(), xOnly3[2].end())
        << OP_ENDIF << OP_FALSE;

    const uint256 hLeaf0 = ComputeTapLeafHash(0xc0, leaf0);
    const uint256 hLeaf1 = ComputeTapLeafHash(0xc0, leaf1);
    const uint256 merkleRoot = ComputeTapBranchHash(hLeaf0, hLeaf1);

    CXOnlyPubKey internalXOnly;
    musig2::KeyAggCache cache;
    BOOST_REQUIRE(musig2::KeyAgg(partPks, internalXOnly, cache, /*fSort=*/false));
    CPubKey aggPk;
    BOOST_REQUIRE(musig2::KeyAggGetPubKey(cache, aggPk));
    CXOnlyPubKey tweakedQ;
    bool parity = false;
    BOOST_REQUIRE(musig2::ApplyTapTweak(cache, &merkleRoot, tweakedQ, &parity));
    const CScript vaultSpk = GetScriptForDestination(WitnessV1Taproot(tweakedQ));

    CMutableTransaction txFund;
    txFund.nVersion = 2;
    txFund.vin.emplace_back(COutPoint(uint256S("aa"), 0));
    txFund.vout.emplace_back(COLLATERAL, vaultSpk);

    const unsigned int verifyFlags = STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_SIGPUSHONLY;

    // --- Subtest A: Cooperative Instant Exit via BIP-373 MuSig2 PSBT ---
    {
        CMutableTransaction txCoop;
        txCoop.nVersion = 2;
        txCoop.vin.emplace_back(COutPoint(txFund.GetHash(), 0));
        txCoop.vout.emplace_back(2099 * COIN, refundScripts[0]);
        txCoop.vout.emplace_back(1260 * COIN, refundScripts[1]);
        txCoop.vout.emplace_back(84099990000LL, refundScripts[2]); // fee 10,000 sat

        PartiallySignedTransaction basePsbt(txCoop);
        basePsbt.inputs[0].witness_utxo = txFund.vout[0];
        basePsbt.inputs[0].tap_internal_key = uint256(std::vector<unsigned char>(internalXOnly.begin(), internalXOnly.end()));
        basePsbt.inputs[0].m_tap_merkle_root = merkleRoot;
        basePsbt.inputs[0].m_musig2_participants[aggPk] = partPks;

        const CTransaction txCoopConst(basePsbt.tx);
        PrecomputedTransactionData precom(txCoopConst);
        precom.Init(txCoopConst, {txFund.vout[0]});
        uint256 msgHash;
        BOOST_REQUIRE(ComputeTaprootSighash(txCoopConst, 0, 0, SIGVERSION_TAPROOT, precom, msgHash));

        // Round 1: Nonce exchange & merge
        std::vector<musig2::SecNonce> secNonces(3);
        std::vector<musig2::PubNonce> pubNonces(3);
        PartiallySignedTransaction psbtWithNonces = basePsbt;
        for (size_t i = 0; i < 3; ++i) {
            BOOST_REQUIRE(musig2::NonceGen(&coOwners[i].key, coOwners[i].pk, secNonces[i], pubNonces[i], &msgHash, &cache));
            PartiallySignedTransaction pi = basePsbt;
            MuSig2SessionKey sk{coOwners[i].pk, aggPk, uint256(), false};
            pi.inputs[0].m_musig2_pubnonces[sk] = std::vector<unsigned char>(pubNonces[i].begin(), pubNonces[i].end());
            BOOST_REQUIRE(psbtWithNonces.Merge(pi));
        }
        musig2::AggNonce aggNonce;
        BOOST_REQUIRE(musig2::NonceAgg(pubNonces, aggNonce));
        musig2::Session session;
        BOOST_REQUIRE(musig2::SessionInit(aggNonce, msgHash, cache, session));

        // Round 2: Partial signatures & merge
        PartiallySignedTransaction psbtSigned = psbtWithNonces;
        for (size_t i = 0; i < 3; ++i) {
            musig2::PartialSig psig;
            BOOST_REQUIRE(musig2::PartialSign(secNonces[i], coOwners[i].key, cache, session, psig));
            PartiallySignedTransaction pi = psbtWithNonces;
            MuSig2SessionKey sk{coOwners[i].pk, aggPk, uint256(), false};
            pi.inputs[0].m_musig2_partial_sigs[sk] = std::vector<unsigned char>(psig.begin(), psig.end());
            BOOST_REQUIRE(psbtSigned.Merge(pi));
        }

        // analyzepsbt reports ready for finalizer
        {
            JSONRPCRequest req;
            req.params.setArray();
            req.params.push_back(EncodeBase64PSBT(psbtSigned));
            const UniValue ana = analyzepsbt(req);
            BOOST_CHECK_EQUAL(find_value(ana, "inputs")[0]["next"].get_str(), "finalizer");
        }

        // FinalizeAndExtractPSBT aggregates 64B Schnorr signature automatically and clears working fields
        CMutableTransaction extracted;
        BOOST_REQUIRE(FinalizeAndExtractPSBT(psbtSigned, extracted));
        BOOST_CHECK(psbtSigned.inputs[0].m_musig2_participants.empty());
        BOOST_CHECK(psbtSigned.inputs[0].m_musig2_pubnonces.empty());
        BOOST_CHECK(psbtSigned.inputs[0].m_musig2_partial_sigs.empty());
        BOOST_CHECK(psbtSigned.inputs[0].tap_internal_key.IsNull());
        BOOST_CHECK_EQUAL(extracted.vin[0].scriptWitness.stack.size(), 1U);
        BOOST_CHECK_EQUAL(extracted.vin[0].scriptWitness.stack[0].size(), 64U);

        const CTransaction txExtConst(extracted);
        PrecomputedTransactionData precomExt(txExtConst);
        precomExt.Init(txExtConst, {txFund.vout[0]});
        ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK_MESSAGE(
            VerifyScript(txExtConst.vin[0].scriptSig, vaultSpk, &txExtConst.vin[0].scriptWitness,
                         verifyFlags, TransactionSignatureChecker(&txExtConst, 0, COLLATERAL, precomExt), &serror),
            ScriptErrorString(serror));
    }

    // --- Subtest B: Unilateral Trustless OP_CTV + CSV Refund Exit via BIP-371 Tapscript PSBT ---
    {
        txRefundTemplate.vin[0].prevout = COutPoint(txFund.GetHash(), 0);
        const std::vector<unsigned char> cb0 = MakePsbtTwoLeafCB(internalXOnly, parity, hLeaf1);

        // Tampered output (-1 sat) violates OP_CTV template hash and fails finalization
        CMutableTransaction txTampered = txRefundTemplate;
        txTampered.vout[0].nValue -= 1;
        PartiallySignedTransaction psbtTampered(txTampered);
        psbtTampered.inputs[0].witness_utxo = txFund.vout[0];
        psbtTampered.inputs[0].m_tap_merkle_root = merkleRoot;
        psbtTampered.inputs[0].m_tap_leaf_scripts[cb0] = std::make_pair(leaf0, static_cast<uint8_t>(0xc0));

        CBasicKeyStore ksSingle;
        BOOST_REQUIRE(ksSingle.AddKey(coOwners[1].key)); // Only co-owner 1 signs
        BOOST_CHECK(!SignPSBTInput(ksSingle, psbtTampered, 0, 0 /* SIGHASH_DEFAULT */));

        // Exact CTV refund template succeeds with ONLY co-owner 1 signing
        PartiallySignedTransaction psbtRefund(txRefundTemplate);
        psbtRefund.inputs[0].witness_utxo = txFund.vout[0];
        psbtRefund.inputs[0].m_tap_merkle_root = merkleRoot;
        psbtRefund.inputs[0].m_tap_leaf_scripts[cb0] = std::make_pair(leaf0, static_cast<uint8_t>(0xc0));
        BOOST_REQUIRE(SignPSBTInput(ksSingle, psbtRefund, 0, 0));
        BOOST_CHECK(!psbtRefund.inputs[0].final_script_witness.IsNull());

        CMutableTransaction extractedRefund;
        BOOST_REQUIRE(FinalizeAndExtractPSBT(psbtRefund, extractedRefund));
        BOOST_CHECK(psbtRefund.inputs[0].m_tap_leaf_scripts.empty());
        BOOST_CHECK(psbtRefund.inputs[0].m_tap_script_sigs.empty());
        BOOST_CHECK(psbtRefund.inputs[0].m_tap_merkle_root.IsNull());

        const CTransaction txRefConst(extractedRefund);
        PrecomputedTransactionData precomRef(txRefConst);
        precomRef.Init(txRefConst, {txFund.vout[0]});
        ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK_MESSAGE(
            VerifyScript(txRefConst.vin[0].scriptSig, vaultSpk, &txRefConst.vin[0].scriptWitness,
                         verifyFlags, TransactionSignatureChecker(&txRefConst, 0, COLLATERAL, precomRef), &serror),
            ScriptErrorString(serror));

        // Also test explicit SIGHASH_ALL (65-byte sig in Tapscript)
        PartiallySignedTransaction psbtRefundAll(txRefundTemplate);
        psbtRefundAll.inputs[0].witness_utxo = txFund.vout[0];
        psbtRefundAll.inputs[0].sighash_type = SIGHASH_ALL;
        psbtRefundAll.inputs[0].m_tap_leaf_scripts[cb0] = std::make_pair(leaf0, static_cast<uint8_t>(0xc0));
        BOOST_REQUIRE(SignPSBTInput(ksSingle, psbtRefundAll, 0, SIGHASH_ALL));
        CMutableTransaction extractedAll;
        BOOST_REQUIRE(FinalizeAndExtractPSBT(psbtRefundAll, extractedAll));
        const CTransaction txAllConst(extractedAll);
        PrecomputedTransactionData precomAll(txAllConst);
        precomAll.Init(txAllConst, {txFund.vout[0]});
        BOOST_CHECK_MESSAGE(
            VerifyScript(txAllConst.vin[0].scriptSig, vaultSpk, &txAllConst.vin[0].scriptWitness,
                         verifyFlags, TransactionSignatureChecker(&txAllConst, 0, COLLATERAL, precomAll), &serror),
            ScriptErrorString(serror));
    }

    // --- Subtest C: Consortium 2-of-3 OP_CHECKSIGADD OP_NUMEQUAL Partial Signing + Merge + Over-Signed Cap ---
    {
        // BIP-341 NUMS point H as unspendable internal key for single-leaf Consortium vault
        const std::vector<unsigned char> numsRaw = ParseHex("50929b74c1a04954b78b4b6035e97a5e078a5a0f28ec96d547bfee9ace803ac0");
        const CXOnlyPubKey numsH(numsRaw);
        const CScript consLeaf = CScript()
            << std::vector<unsigned char>(xOnly3[0].begin(), xOnly3[0].end()) << OP_CHECKSIG
            << std::vector<unsigned char>(xOnly3[1].begin(), xOnly3[1].end()) << OP_CHECKSIGADD
            << std::vector<unsigned char>(xOnly3[2].begin(), xOnly3[2].end()) << OP_CHECKSIGADD
            << static_cast<int64_t>(2) << OP_NUMEQUAL;
        const uint256 hCons = ComputeTapLeafHash(0xc0, consLeaf);
        bool consParity = false;
        const CPubKey consQFull = numsH.CreateTapTweak(&hCons, &consParity);
        const CXOnlyPubKey consQ(consQFull);
        const CScript consSpk = GetScriptForDestination(WitnessV1Taproot(consQ));

        std::vector<unsigned char> cbCons;
        cbCons.push_back(static_cast<unsigned char>(0xc0 | (consParity ? 1 : 0)));
        cbCons.insert(cbCons.end(), numsH.begin(), numsH.end());

        CMutableTransaction txPrevCons;
        txPrevCons.nVersion = 2;
        txPrevCons.vin.emplace_back(COutPoint(uint256S("bb"), 0));
        txPrevCons.vout.emplace_back(COLLATERAL, consSpk);

        CMutableTransaction txSpendCons;
        txSpendCons.nVersion = 2;
        txSpendCons.vin.emplace_back(COutPoint(txPrevCons.GetHash(), 0));
        txSpendCons.vout.emplace_back(COLLATERAL - 10000, refundScripts[0]);

        PartiallySignedTransaction psbtBase(txSpendCons);
        psbtBase.inputs[0].witness_utxo = txPrevCons.vout[0];
        psbtBase.inputs[0].m_tap_merkle_root = hCons;
        psbtBase.inputs[0].m_tap_leaf_scripts[cbCons] = std::make_pair(consLeaf, static_cast<uint8_t>(0xc0));

        CBasicKeyStore ks0, ks1, ks2;
        BOOST_REQUIRE(ks0.AddKey(coOwners[0].key));
        BOOST_REQUIRE(ks1.AddKey(coOwners[1].key));
        BOOST_REQUIRE(ks2.AddKey(coOwners[2].key));

        PartiallySignedTransaction psbt0 = psbtBase;
        PartiallySignedTransaction psbt1 = psbtBase;
        PartiallySignedTransaction psbt2 = psbtBase;
        BOOST_CHECK(!SignPSBTInput(ks0, psbt0, 0, 0));
        BOOST_CHECK_EQUAL(psbt0.inputs[0].m_tap_script_sigs.size(), 1U);
        BOOST_CHECK(!SignPSBTInput(ks1, psbt1, 0, 0));
        BOOST_CHECK_EQUAL(psbt1.inputs[0].m_tap_script_sigs.size(), 1U);
        BOOST_CHECK(!SignPSBTInput(ks2, psbt2, 0, 0));
        BOOST_CHECK_EQUAL(psbt2.inputs[0].m_tap_script_sigs.size(), 1U);

        // Merge 0 and 1 -> 2-of-3 satisfies OP_2 OP_NUMEQUAL
        PartiallySignedTransaction psbt2of3 = psbt0;
        BOOST_REQUIRE(psbt2of3.Merge(psbt1));
        BOOST_CHECK_EQUAL(psbt2of3.inputs[0].m_tap_script_sigs.size(), 2U);

        CMutableTransaction ext2of3;
        BOOST_REQUIRE(FinalizeAndExtractPSBT(psbt2of3, ext2of3));
        const CTransaction tx2of3Const(ext2of3);
        PrecomputedTransactionData pre2of3(tx2of3Const);
        pre2of3.Init(tx2of3Const, {txPrevCons.vout[0]});
        ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK_MESSAGE(
            VerifyScript(tx2of3Const.vin[0].scriptSig, consSpk, &tx2of3Const.vin[0].scriptWitness,
                         verifyFlags, TransactionSignatureChecker(&tx2of3Const, 0, COLLATERAL, pre2of3), &serror),
            ScriptErrorString(serror));

        // Merge all 3 sigs -> Finalizer caps used sigs at exact OP_NUMEQUAL limit = 2 and still passes VerifyScript!
        PartiallySignedTransaction psbtAll3 = psbt0;
        BOOST_REQUIRE(psbtAll3.Merge(psbt1));
        BOOST_REQUIRE(psbtAll3.Merge(psbt2));
        BOOST_CHECK_EQUAL(psbtAll3.inputs[0].m_tap_script_sigs.size(), 3U);

        CMutableTransaction extAll3;
        BOOST_REQUIRE(FinalizeAndExtractPSBT(psbtAll3, extAll3));
        const CTransaction txAll3Const(extAll3);
        PrecomputedTransactionData preAll3(txAll3Const);
        preAll3.Init(txAll3Const, {txPrevCons.vout[0]});
        BOOST_CHECK_MESSAGE(
            VerifyScript(txAll3Const.vin[0].scriptSig, consSpk, &txAll3Const.vin[0].scriptWitness,
                         verifyFlags, TransactionSignatureChecker(&txAll3Const, 0, COLLATERAL, preAll3), &serror),
            ScriptErrorString(serror));
    }
}

BOOST_AUTO_TEST_CASE(security_audit_h7_h8_h9_m5_m6_regression_test)
{
    ECCVerifyHandle verifyHandle;

    CKey kTap;
    kTap.MakeNewKey(true);
    const CXOnlyPubKey internalXOnly(kTap.GetPubKey());
    CXOnlyPubKey tweakedQ;
    bool parity = false;
    BOOST_REQUIRE(internalXOnly.IsFullyValid());
    const CPubKey qFull = internalXOnly.CreateTapTweak(nullptr, &parity);
    tweakedQ = CXOnlyPubKey(qFull);
    const CScript p2trSpk = GetScriptForDestination(WitnessV1Taproot(tweakedQ));

    CMutableTransaction txPrevTap;
    txPrevTap.nVersion = 2;
    txPrevTap.vin.emplace_back(COutPoint(uint256S("0101"), 0));
    txPrevTap.vout.emplace_back(10 * COIN, p2trSpk);

    CMutableTransaction txSpendBase;
    txSpendBase.nVersion = 2;
    txSpendBase.vin.emplace_back(COutPoint(txPrevTap.GetHash(), 0));
    txSpendBase.vout.emplace_back(9 * COIN, p2trSpk);

    // Helper to serialize a raw PSBT from (globalKV, inKV, outKV)
    auto encodeRawPsbt = [&](const std::vector<std::pair<std::vector<unsigned char>, std::vector<unsigned char>>>& globalKV,
                             const std::vector<std::pair<std::vector<unsigned char>, std::vector<unsigned char>>>& in0KV) -> std::string {
        CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
        ss.write(reinterpret_cast<const char*>(PSBT_MAGIC_BYTES), sizeof(PSBT_MAGIC_BYTES));
        for (const auto& kv : globalKV) ss << kv.first << kv.second;
        ss << PSBT_SEPARATOR;
        for (const auto& kv : in0KV) ss << kv.first << kv.second;
        ss << PSBT_SEPARATOR;
        for (size_t i = 0; i < txSpendBase.vout.size(); ++i) ss << PSBT_SEPARATOR;
        return EncodeBase64(reinterpret_cast<const unsigned char*>(&ss[0]), ss.size());
    };

    CDataStream txNoWitDs(SER_NETWORK, PROTOCOL_VERSION | SERIALIZE_TRANSACTION_NO_WITNESS);
    txNoWitDs << CTransaction(txSpendBase);
    const std::vector<unsigned char> gTxKey{PSBT_GLOBAL_UNSIGNED_TX};
    const std::vector<unsigned char> gTxVal(txNoWitDs.begin(), txNoWitDs.end());

    // H-7: Negative witness_utxo value & trailing data inside PSBT_IN_WITNESS_UTXO are rejected
    {
        CDataStream negDs(SER_NETWORK, PROTOCOL_VERSION);
        negDs << CTxOut(-1, p2trSpk);
        PartiallySignedTransaction psbtOut;
        std::string err;
        BOOST_CHECK(!DecodeBase64PSBT(psbtOut, encodeRawPsbt({{gTxKey, gTxVal}}, {{{PSBT_IN_WITNESS_UTXO}, std::vector<unsigned char>(negDs.begin(), negDs.end())}}), err));

        CDataStream trailDs(SER_NETWORK, PROTOCOL_VERSION);
        trailDs << CTxOut(5 * COIN, p2trSpk) << static_cast<uint8_t>(0x99);
        BOOST_CHECK(!DecodeBase64PSBT(psbtOut, encodeRawPsbt({{gTxKey, gTxVal}}, {{{PSBT_IN_WITNESS_UTXO}, std::vector<unsigned char>(trailDs.begin(), trailDs.end())}}), err));
    }

    // H-8: Exceeding MAX_PSBT_UNKNOWN_ENTRIES (256) is rejected on decode
    {
        std::vector<std::pair<std::vector<unsigned char>, std::vector<unsigned char>>> gEntries;
        gEntries.emplace_back(gTxKey, gTxVal);
        for (size_t i = 0; i <= MAX_PSBT_UNKNOWN_ENTRIES; ++i) {
            std::vector<unsigned char> uKey{0xfe, static_cast<unsigned char>(i & 0xff), static_cast<unsigned char>((i >> 8) & 0xff)};
            std::vector<unsigned char> uVal{0x01};
            gEntries.emplace_back(std::move(uKey), std::move(uVal));
        }
        PartiallySignedTransaction psbtOut;
        std::string err;
        BOOST_CHECK(!DecodeBase64PSBT(psbtOut, encodeRawPsbt(gEntries, {}), err));
    }

    // M-5: SIGHASH_DEFAULT (0) preserves HasSighashType(), rejects conflicting Merge(), and enforces SignPSBTInput()
    {
        CBasicKeyStore ksTap;
        BOOST_REQUIRE(ksTap.AddKey(kTap));

        PartiallySignedTransaction psbtDef(txSpendBase);
        psbtDef.inputs[0].witness_utxo = txPrevTap.vout[0];
        psbtDef.inputs[0].has_witness_utxo = true;
        psbtDef.inputs[0].tap_internal_key = uint256(std::vector<unsigned char>(internalXOnly.begin(), internalXOnly.end()));
        psbtDef.inputs[0].sighash_type = 0; // SIGHASH_DEFAULT
        psbtDef.inputs[0].has_sighash_type = true;

        const std::string enc = EncodeBase64PSBT(psbtDef);
        PartiallySignedTransaction decoded;
        std::string err;
        BOOST_REQUIRE_MESSAGE(DecodeBase64PSBT(decoded, enc, err), err);
        BOOST_CHECK(decoded.inputs[0].HasSighashType());
        BOOST_CHECK_EQUAL(decoded.inputs[0].sighash_type, 0);

        PartiallySignedTransaction psbtAll = decoded;
        psbtAll.inputs[0].sighash_type = SIGHASH_ALL;
        psbtAll.inputs[0].has_sighash_type = true;
        BOOST_CHECK(!psbtAll.Merge(decoded));

        BOOST_CHECK(!SignPSBTInput(ksTap, decoded, 0, SIGHASH_ALL));
        BOOST_CHECK(SignPSBTInput(ksTap, decoded, 0, 0));
    }

    // H-9 (P2SH 2-of-3 & Tapscript 2-of-3): Poisoned invalid slot-0 signature must not block finalization of 2 valid sigs
    {
        const std::vector<PsbtSortedCoOwner> coOwners = MakeSortedCoOwners(3);
        const std::vector<CPubKey> pks{coOwners[0].pk, coOwners[1].pk, coOwners[2].pk};
        const CScript redeem2of3 = GetScriptForMultisig(2, pks);

        CMutableTransaction txPrevMulti;
        txPrevMulti.nVersion = 2;
        txPrevMulti.vin.emplace_back(COutPoint(uint256S("0202"), 0));
        txPrevMulti.vout.emplace_back(10 * COIN, GetScriptForDestination(CScriptID(redeem2of3)));

        CMutableTransaction txSpendMulti;
        txSpendMulti.nVersion = 2;
        txSpendMulti.vin.emplace_back(COutPoint(txPrevMulti.GetHash(), 0));
        txSpendMulti.vout.emplace_back(9 * COIN, GetScriptForDestination(coOwners[0].pk.GetID()));

        PartiallySignedTransaction psbtMulti(txSpendMulti);
        psbtMulti.inputs[0].non_witness_utxo = CTransaction(txPrevMulti);
        psbtMulti.inputs[0].has_non_witness_utxo = true;
        psbtMulti.inputs[0].redeem_script = redeem2of3;

        CBasicKeyStore ks23;
        BOOST_REQUIRE(ks23.AddKey(coOwners[1].key));
        BOOST_REQUIRE(ks23.AddKey(coOwners[2].key));
        BOOST_REQUIRE(ks23.AddCScript(redeem2of3));
        BOOST_CHECK(SignPSBTInput(ks23, psbtMulti, 0, SIGHASH_ALL));

        // Rebuild unsigned with partial sigs only (2 valid sigs from k1/k2 + poisoned slot-0 sig for k0)
        PartiallySignedTransaction psbtPoisoned(txSpendMulti);
        psbtPoisoned.inputs[0].non_witness_utxo = CTransaction(txPrevMulti);
        psbtPoisoned.inputs[0].has_non_witness_utxo = true;
        psbtPoisoned.inputs[0].redeem_script = redeem2of3;
        CBasicKeyStore ks1, ks2;
        BOOST_REQUIRE(ks1.AddKey(coOwners[1].key));
        BOOST_REQUIRE(ks2.AddKey(coOwners[2].key));
        BOOST_REQUIRE(ks1.AddCScript(redeem2of3));
        BOOST_REQUIRE(ks2.AddCScript(redeem2of3));
        PartiallySignedTransaction p1 = psbtPoisoned, p2 = psbtPoisoned;
        BOOST_CHECK(!SignPSBTInput(ks1, p1, 0, SIGHASH_ALL));
        BOOST_CHECK(!SignPSBTInput(ks2, p2, 0, SIGHASH_ALL));
        BOOST_REQUIRE(psbtPoisoned.Merge(p1));
        BOOST_REQUIRE(psbtPoisoned.Merge(p2));
        std::vector<unsigned char> poisonedDer(71, 0x30);
        poisonedDer.back() = SIGHASH_ALL;
        psbtPoisoned.inputs[0].partial_sigs[coOwners[0].pk.GetID()] = std::make_pair(coOwners[0].pk, poisonedDer);

        CMutableTransaction extMulti;
        BOOST_REQUIRE(FinalizeAndExtractPSBT(psbtPoisoned, extMulti));
        const CTransaction txMultiConst(extMulti);
        PrecomputedTransactionData preMulti(txMultiConst);
        ScriptError serMulti = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK(VerifyScript(txMultiConst.vin[0].scriptSig, txPrevMulti.vout[0].scriptPubKey, &txMultiConst.vin[0].scriptWitness,
                                 STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_SIGPUSHONLY,
                                 TransactionSignatureChecker(&txMultiConst, 0, 10 * COIN, preMulti), &serMulti));

        // Tapscript 2-of-3 with poisoned slot-0 Schnorr sig + valid slot-1 & slot-2 Schnorr sigs
        const CScript consLeaf = CScript()
            << std::vector<unsigned char>(coOwners[0].xonly.begin(), coOwners[0].xonly.end()) << OP_CHECKSIG
            << std::vector<unsigned char>(coOwners[1].xonly.begin(), coOwners[1].xonly.end()) << OP_CHECKSIGADD
            << std::vector<unsigned char>(coOwners[2].xonly.begin(), coOwners[2].xonly.end()) << OP_CHECKSIGADD
            << static_cast<int64_t>(2) << OP_NUMEQUAL;
        const uint256 hCons = ComputeTapLeafHash(0xc0, consLeaf);
        bool consPar = false;
        const CPubKey consQFull = internalXOnly.CreateTapTweak(&hCons, &consPar);
        const CScript consSpk = GetScriptForDestination(WitnessV1Taproot(CXOnlyPubKey(consQFull)));
        std::vector<unsigned char> cbCons{static_cast<unsigned char>(0xc0 | (consPar ? 1 : 0))};
        cbCons.insert(cbCons.end(), internalXOnly.begin(), internalXOnly.end());

        CMutableTransaction txPrevCons;
        txPrevCons.nVersion = 2;
        txPrevCons.vin.emplace_back(COutPoint(uint256S("0303"), 0));
        txPrevCons.vout.emplace_back(10 * COIN, consSpk);

        CMutableTransaction txSpendCons;
        txSpendCons.nVersion = 2;
        txSpendCons.vin.emplace_back(COutPoint(txPrevCons.GetHash(), 0));
        txSpendCons.vout.emplace_back(9 * COIN, consSpk);

        PartiallySignedTransaction psbtTap(txSpendCons);
        psbtTap.inputs[0].witness_utxo = txPrevCons.vout[0];
        psbtTap.inputs[0].has_witness_utxo = true;
        psbtTap.inputs[0].m_tap_merkle_root = hCons;
        psbtTap.inputs[0].m_tap_leaf_scripts[cbCons] = std::make_pair(consLeaf, static_cast<uint8_t>(0xc0));

        PartiallySignedTransaction pt1 = psbtTap, pt2 = psbtTap;
        BOOST_CHECK(!SignPSBTInput(ks1, pt1, 0, 0));
        BOOST_CHECK(!SignPSBTInput(ks2, pt2, 0, 0));
        BOOST_REQUIRE(psbtTap.Merge(pt1));
        BOOST_REQUIRE(psbtTap.Merge(pt2));
        psbtTap.inputs[0].m_tap_script_sigs[{coOwners[0].xonly, hCons}] = std::vector<unsigned char>(64, 0xaa);

        CMutableTransaction extTap;
        BOOST_REQUIRE(FinalizeAndExtractPSBT(psbtTap, extTap));
        const CTransaction txTapConst(extTap);
        PrecomputedTransactionData preTap(txTapConst);
        preTap.Init(txTapConst, {txPrevCons.vout[0]});
        ScriptError serTap = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK(VerifyScript(txTapConst.vin[0].scriptSig, consSpk, &txTapConst.vin[0].scriptWitness,
                                 STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_SIGPUSHONLY,
                                 TransactionSignatureChecker(&txTapConst, 0, 10 * COIN, preTap), &serTap));
    }

    // M-6: Hybrid legacy P2PKH (input 0) + Taproot CTV (input 1) FinalizePSBT re-checks populated scriptSigs
    {
        CKey kLeg;
        kLeg.MakeNewKey(true);
        const CScript spkLeg = GetScriptForDestination(kLeg.GetPubKey().GetID());
        CBasicKeyStore ksLeg, ksTap;
        BOOST_REQUIRE(ksLeg.AddKey(kLeg));
        BOOST_REQUIRE(ksTap.AddKey(kTap));

        CMutableTransaction txPrevLeg;
        txPrevLeg.nVersion = 2;
        txPrevLeg.vin.emplace_back(COutPoint(uint256S("0404"), 0));
        txPrevLeg.vout.emplace_back(5 * COIN, spkLeg);

        CMutableTransaction txHybridUnsigned;
        txHybridUnsigned.nVersion = 2;
        txHybridUnsigned.vin.emplace_back(COutPoint(txPrevLeg.GetHash(), 0));
        txHybridUnsigned.vin.emplace_back(COutPoint(uint256S("0505"), 0));
        txHybridUnsigned.vout.emplace_back(9 * COIN, spkLeg);

        // Compute stale CTV (assumes empty scriptSig on input 0) and exact post-signing CTV (includes input 0 scriptSig)
        const uint256 staleCtvHash = DefaultCheckTemplateVerifyHash(CTransaction(txHybridUnsigned), 1);

        // Probe signature for input 0 alone via P2PKH
        PartiallySignedTransaction psbtProbe(txHybridUnsigned);
        psbtProbe.inputs[0].non_witness_utxo = CTransaction(txPrevLeg);
        psbtProbe.inputs[0].has_non_witness_utxo = true;
        psbtProbe.inputs[1].witness_utxo = txPrevTap.vout[0]; // placeholder so GetInputUTXO passes if needed
        psbtProbe.inputs[1].has_witness_utxo = true;
        BOOST_REQUIRE(SignPSBTInput(ksLeg, psbtProbe, 0, SIGHASH_ALL));
        BOOST_REQUIRE(!psbtProbe.inputs[0].final_script_sig.empty());

        CMutableTransaction txWithSig0 = txHybridUnsigned;
        txWithSig0.vin[0].scriptSig = psbtProbe.inputs[0].final_script_sig;
        const uint256 exactCtvHash = DefaultCheckTemplateVerifyHash(CTransaction(txWithSig0), 1);
        BOOST_REQUIRE(exactCtvHash != staleCtvHash);

        const CXOnlyPubKey xTap(kTap.GetPubKey());
        BOOST_REQUIRE(xTap.IsFullyValid());
        auto buildCtvTapOutput = [&](const uint256& ctvHash, CScript& leafOut, uint256& merkleOut, std::vector<unsigned char>& cbOut, CTxOut& utxoOut) {
            leafOut = CScript() << ToByteVector(ctvHash) << OP_CHECKTEMPLATEVERIFY << OP_DROP
                                << std::vector<unsigned char>(xTap.begin(), xTap.end())
                                << OP_CHECKSIG;
            merkleOut = ComputeTapLeafHash(0xc0, leafOut);
            bool ctvPar = false;
            const CPubKey ctvQFull = internalXOnly.CreateTapTweak(&merkleOut, &ctvPar);
            cbOut = {static_cast<unsigned char>(0xc0 | (ctvPar ? 1 : 0))};
            cbOut.insert(cbOut.end(), internalXOnly.begin(), internalXOnly.end());
            utxoOut = CTxOut(5 * COIN, GetScriptForDestination(WitnessV1Taproot(CXOnlyPubKey(ctvQFull))));
        };

        // Case 1 (M-6 trap): Both inputs sign & pre-finalize independently against unsigned psbt.tx (empty vin[0].scriptSig),
        // then FinalizePSBT Pass-2 populates vin[0].scriptSig and catches the resulting OP_CTV failure!
        {
            CScript staleLeaf;
            uint256 staleMerkle;
            std::vector<unsigned char> staleCb;
            CTxOut staleUtxo;
            buildCtvTapOutput(staleCtvHash, staleLeaf, staleMerkle, staleCb, staleUtxo);

            CMutableTransaction mtxStalePrev = txPrevTap;
            mtxStalePrev.vout[0] = staleUtxo;
            txHybridUnsigned.vin[1].prevout = COutPoint(CTransaction(mtxStalePrev).GetHash(), 0);

            PartiallySignedTransaction psbtStale(txHybridUnsigned);
            psbtStale.inputs[0].non_witness_utxo = CTransaction(txPrevLeg);
            psbtStale.inputs[0].has_non_witness_utxo = true;
            psbtStale.inputs[1].witness_utxo = staleUtxo;
            psbtStale.inputs[1].has_witness_utxo = true;
            psbtStale.inputs[1].m_tap_merkle_root = staleMerkle;
            psbtStale.inputs[1].m_tap_leaf_scripts[staleCb] = std::make_pair(staleLeaf, static_cast<uint8_t>(0xc0));
            BOOST_REQUIRE(SignPSBTInput(ksLeg, psbtStale, 0, SIGHASH_ALL));
            BOOST_REQUIRE(SignPSBTInput(ksTap, psbtStale, 1, 0));
            BOOST_CHECK(!FinalizePSBT(psbtStale));
        }

        // Case 2 (M-6 positive): Hybrid legacy P2PKH (non-empty final_script_sig) + Taproot script-path (Schnorr) passes Pass-2 VerifyScript
        {
            const CScript schnorrLeaf = CScript() << std::vector<unsigned char>(xTap.begin(), xTap.end()) << OP_CHECKSIG;
            uint256 schnorrMerkle = ComputeTapLeafHash(0xc0, schnorrLeaf);
            bool sPar = false;
            const CPubKey sQFull = internalXOnly.CreateTapTweak(&schnorrMerkle, &sPar);
            std::vector<unsigned char> sCb{static_cast<unsigned char>(0xc0 | (sPar ? 1 : 0))};
            sCb.insert(sCb.end(), internalXOnly.begin(), internalXOnly.end());
            const CTxOut sUtxo(5 * COIN, GetScriptForDestination(WitnessV1Taproot(CXOnlyPubKey(sQFull))));

            CMutableTransaction mtxGoodPrev = txPrevTap;
            mtxGoodPrev.vout[0] = sUtxo;
            txHybridUnsigned.vin[1].prevout = COutPoint(CTransaction(mtxGoodPrev).GetHash(), 0);

            PartiallySignedTransaction psbtGood(txHybridUnsigned);
            psbtGood.inputs[0].non_witness_utxo = CTransaction(txPrevLeg);
            psbtGood.inputs[0].has_non_witness_utxo = true;
            psbtGood.inputs[1].witness_utxo = sUtxo;
            psbtGood.inputs[1].has_witness_utxo = true;
            psbtGood.inputs[1].m_tap_merkle_root = schnorrMerkle;
            psbtGood.inputs[1].m_tap_leaf_scripts[sCb] = std::make_pair(schnorrLeaf, static_cast<uint8_t>(0xc0));
            BOOST_REQUIRE(SignPSBTInput(ksLeg, psbtGood, 0, SIGHASH_ALL));
            BOOST_CHECK(SignPSBTInput(ksTap, psbtGood, 1, 0));

            CMutableTransaction extGood;
            BOOST_REQUIRE(FinalizeAndExtractPSBT(psbtGood, extGood));
            const CTransaction txGoodConst(extGood);
            PrecomputedTransactionData preGood(txGoodConst);
            preGood.Init(txGoodConst, {txPrevLeg.vout[0], sUtxo});
            ScriptError serGood = SCRIPT_ERR_UNKNOWN_ERROR;
            BOOST_CHECK(VerifyScript(txGoodConst.vin[0].scriptSig, txPrevLeg.vout[0].scriptPubKey, &txGoodConst.vin[0].scriptWitness,
                                     STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_SIGPUSHONLY,
                                     TransactionSignatureChecker(&txGoodConst, 0, txPrevLeg.vout[0].nValue, preGood), &serGood));
            BOOST_CHECK(VerifyScript(txGoodConst.vin[1].scriptSig, sUtxo.scriptPubKey, &txGoodConst.vin[1].scriptWitness,
                                     STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_SIGPUSHONLY,
                                     TransactionSignatureChecker(&txGoodConst, 1, sUtxo.nValue, preGood), &serGood));
        }
    }
}

BOOST_AUTO_TEST_CASE(psbt_dalga2b_merge_tapscript_and_p2wsh_coinlock_tests)
{
    const unsigned int verifyFlags = STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_SIGPUSHONLY;

    // 1. #20: SegWit v0 non_witness_utxo <-> witness_utxo merge reconciliation (-txindex=0 peer interop)
    {
        CKey kWit;
        kWit.MakeNewKey(true);
        const CScript p2wpkhSpk = GetScriptForDestination(WitnessV0KeyHash(kWit.GetPubKey().GetID()));

        CMutableTransaction txPrevW;
        txPrevW.nVersion = 2;
        txPrevW.vin.emplace_back(COutPoint(uint256S("1010"), 0));
        txPrevW.vout.emplace_back(10 * COIN, p2wpkhSpk);

        CMutableTransaction txSpendW;
        txSpendW.nVersion = 2;
        txSpendW.vin.emplace_back(COutPoint(txPrevW.GetHash(), 0));
        txSpendW.vout.emplace_back(9 * COIN, p2wpkhSpk);

        PartiallySignedTransaction psbtFull(txSpendW);
        psbtFull.inputs[0].non_witness_utxo = CTransaction(txPrevW);
        psbtFull.inputs[0].has_non_witness_utxo = true;

        PartiallySignedTransaction psbtWitOnly(txSpendW);
        psbtWitOnly.inputs[0].witness_utxo = txPrevW.vout[0];
        psbtWitOnly.inputs[0].has_witness_utxo = true;

        // Forward merge (non_witness_utxo + witness_utxo) succeeds and stays strictly non_witness_utxo
        PartiallySignedTransaction mergedAB = psbtFull;
        BOOST_CHECK(mergedAB.Merge(psbtWitOnly));
        BOOST_CHECK(mergedAB.inputs[0].has_non_witness_utxo);
        BOOST_CHECK(!mergedAB.inputs[0].HasWitnessUtxo());
        BOOST_CHECK(mergedAB.IsSane());

        // Reverse merge (witness_utxo + non_witness_utxo) upgrades cleanly to non_witness_utxo
        PartiallySignedTransaction mergedBA = psbtWitOnly;
        BOOST_CHECK(mergedBA.Merge(psbtFull));
        BOOST_CHECK(mergedBA.inputs[0].has_non_witness_utxo);
        BOOST_CHECK(!mergedBA.inputs[0].HasWitnessUtxo());
        BOOST_CHECK(mergedBA.IsSane());

        // Mismatched witness_utxo amount must reject merge
        PartiallySignedTransaction psbtBadAmt = psbtWitOnly;
        psbtBadAmt.inputs[0].witness_utxo.nValue -= 1;
        PartiallySignedTransaction mergedBad = psbtFull;
        BOOST_CHECK(!mergedBad.Merge(psbtBadAmt));

        // Legacy non-witness P2PKH UTXO must still reject witness_utxo merge
        const CScript p2pkhSpk = GetScriptForDestination(kWit.GetPubKey().GetID());
        CMutableTransaction txPrevLeg;
        txPrevLeg.nVersion = 1;
        txPrevLeg.vin.emplace_back(COutPoint(uint256S("2020"), 0));
        txPrevLeg.vout.emplace_back(10 * COIN, p2pkhSpk);
        CMutableTransaction txSpendLeg;
        txSpendLeg.nVersion = 1;
        txSpendLeg.vin.emplace_back(COutPoint(txPrevLeg.GetHash(), 0));
        txSpendLeg.vout.emplace_back(9 * COIN, p2pkhSpk);

        PartiallySignedTransaction psbtLegFull(txSpendLeg);
        psbtLegFull.inputs[0].non_witness_utxo = CTransaction(txPrevLeg);
        psbtLegFull.inputs[0].has_non_witness_utxo = true;
        PartiallySignedTransaction psbtLegWit(txSpendLeg);
        psbtLegWit.inputs[0].witness_utxo = txPrevLeg.vout[0];
        psbtLegWit.inputs[0].has_witness_utxo = true;
        BOOST_CHECK(!psbtLegFull.Merge(psbtLegWit));
    }

    // Shared internal key helper for Taproot script-path tests
    CKey kInt;
    kInt.MakeNewKey(true);
    const CXOnlyPubKey internalX(kInt.GetPubKey());
    BOOST_REQUIRE(internalX.IsFullyValid());

    auto makeSingleLeafTaproot = [&](const CScript& leaf, std::vector<unsigned char>& cbOut, uint256& leafHashOut, CTxOut& utxoOut) {
        leafHashOut = ComputeTapLeafHash(0xc0, leaf);
        uint256 merkleRoot = leafHashOut;
        bool parity = false;
        const CPubKey qFull = internalX.CreateTapTweak(&merkleRoot, &parity);
        BOOST_REQUIRE(qFull.IsValid());
        cbOut.clear();
        cbOut.push_back(static_cast<unsigned char>(0xc0 | (parity ? 1 : 0)));
        cbOut.insert(cbOut.end(), internalX.begin(), internalX.end());
        utxoOut = CTxOut(5 * COIN, GetScriptForDestination(WitnessV1Taproot(CXOnlyPubKey(qFull))));
    };

    // 2. #21: OP_GREATERTHANOREQUAL 1-of-3 selects strictly 1 signature (no witness bloat)
    {
        std::vector<CKey> keys(3);
        std::vector<CXOnlyPubKey> xkeys;
        for (size_t i = 0; i < 3; ++i) {
            keys[i].MakeNewKey(true);
            xkeys.emplace_back(keys[i].GetPubKey());
            BOOST_REQUIRE(xkeys.back().IsFullyValid());
        }
        const CScript leafGte = CScript()
            << std::vector<unsigned char>(xkeys[0].begin(), xkeys[0].end()) << OP_CHECKSIG
            << std::vector<unsigned char>(xkeys[1].begin(), xkeys[1].end()) << OP_CHECKSIGADD
            << std::vector<unsigned char>(xkeys[2].begin(), xkeys[2].end()) << OP_CHECKSIGADD
            << OP_1 << OP_GREATERTHANOREQUAL;

        std::vector<unsigned char> cb;
        uint256 leafHash;
        CTxOut utxo;
        makeSingleLeafTaproot(leafGte, cb, leafHash, utxo);

        CMutableTransaction txPrev;
        txPrev.nVersion = 2;
        txPrev.vin.emplace_back(COutPoint(uint256S("3030"), 0));
        txPrev.vout.push_back(utxo);

        CMutableTransaction txSpend;
        txSpend.nVersion = 2;
        txSpend.vin.emplace_back(COutPoint(txPrev.GetHash(), 0));
        txSpend.vout.emplace_back(499000000LL, GetScriptForDestination(WitnessV0KeyHash(keys[0].GetPubKey().GetID())));

        PartiallySignedTransaction psbt(txSpend);
        psbt.inputs[0].witness_utxo = utxo;
        psbt.inputs[0].has_witness_utxo = true;
        psbt.inputs[0].m_tap_merkle_root = leafHash;
        psbt.inputs[0].m_tap_leaf_scripts[cb] = std::make_pair(leafGte, static_cast<uint8_t>(0xc0));

        const CTransaction txConst(txSpend);
        PrecomputedTransactionData precom(txConst);
        precom.Init(txConst, {utxo});
        uint256 sighash;
        BOOST_REQUIRE(ComputeTaprootSighash(txConst, 0, 0, SIGVERSION_TAPSCRIPT, precom, sighash, &leafHash));

        for (size_t i = 0; i < 3; ++i) {
            std::vector<unsigned char> sig64;
            BOOST_REQUIRE(keys[i].SignSchnorr(sighash, sig64));
            psbt.inputs[0].m_tap_script_sigs[std::make_pair(xkeys[i], leafHash)] = sig64;
        }

        BOOST_REQUIRE(FinalizePSBT(psbt));
        BOOST_REQUIRE_EQUAL(psbt.inputs[0].final_script_witness.stack.size(), 5U);
        size_t nonEmptySigs = 0;
        for (size_t i = 0; i < 3; ++i) {
            if (!psbt.inputs[0].final_script_witness.stack[i].empty()) {
                ++nonEmptySigs;
            }
        }
        BOOST_CHECK_EQUAL(nonEmptySigs, 1U);
        ScriptError serr = SCRIPT_ERR_OK;
        BOOST_CHECK(VerifyScript(CScript(), utxo.scriptPubKey, &psbt.inputs[0].final_script_witness,
                                 verifyFlags, TransactionSignatureChecker(&txConst, 0, utxo.nValue, precom), &serr));
    }

    // 3. #21: MESCAL m=17 of 18 OP_NUMEQUAL decodes CScriptNum(17) and ignores excess 18th sig
    {
        std::vector<CKey> keys(18);
        std::vector<CXOnlyPubKey> xkeys;
        CScript leaf17;
        for (size_t i = 0; i < 18; ++i) {
            keys[i].MakeNewKey(true);
            xkeys.emplace_back(keys[i].GetPubKey());
            BOOST_REQUIRE(xkeys.back().IsFullyValid());
            leaf17 << std::vector<unsigned char>(xkeys.back().begin(), xkeys.back().end())
                   << (i == 0 ? OP_CHECKSIG : OP_CHECKSIGADD);
        }
        leaf17 << static_cast<int64_t>(17) << OP_NUMEQUAL;

        std::vector<unsigned char> cb;
        uint256 leafHash;
        CTxOut utxo;
        makeSingleLeafTaproot(leaf17, cb, leafHash, utxo);

        CMutableTransaction txSpend;
        txSpend.nVersion = 2;
        txSpend.vin.emplace_back(COutPoint(uint256S("4040"), 0));
        txSpend.vout.emplace_back(499000000LL, GetScriptForDestination(WitnessV0KeyHash(keys[0].GetPubKey().GetID())));

        PartiallySignedTransaction psbt(txSpend);
        psbt.inputs[0].witness_utxo = utxo;
        psbt.inputs[0].has_witness_utxo = true;
        psbt.inputs[0].m_tap_merkle_root = leafHash;
        psbt.inputs[0].m_tap_leaf_scripts[cb] = std::make_pair(leaf17, static_cast<uint8_t>(0xc0));

        const CTransaction txConst(txSpend);
        PrecomputedTransactionData precom(txConst);
        precom.Init(txConst, {utxo});
        uint256 sighash;
        BOOST_REQUIRE(ComputeTaprootSighash(txConst, 0, 0, SIGVERSION_TAPSCRIPT, precom, sighash, &leafHash));

        for (size_t i = 0; i < 18; ++i) {
            std::vector<unsigned char> sig64;
            BOOST_REQUIRE(keys[i].SignSchnorr(sighash, sig64));
            psbt.inputs[0].m_tap_script_sigs[std::make_pair(xkeys[i], leafHash)] = sig64;
        }

        BOOST_REQUIRE(FinalizePSBT(psbt));
        BOOST_REQUIRE_EQUAL(psbt.inputs[0].final_script_witness.stack.size(), 20U);
        size_t nonEmptySigs = 0;
        for (size_t i = 0; i < 18; ++i) {
            if (!psbt.inputs[0].final_script_witness.stack[i].empty()) {
                ++nonEmptySigs;
            }
        }
        BOOST_CHECK_EQUAL(nonEmptySigs, 17U);
        ScriptError serr = SCRIPT_ERR_OK;
        BOOST_CHECK(VerifyScript(CScript(), utxo.scriptPubKey, &psbt.inputs[0].final_script_witness,
                                 verifyFlags, TransactionSignatureChecker(&txConst, 0, utxo.nValue, precom), &serr));
    }

    // 4. #21: Tapscript SIGHASH_ANYONECANPAY single-input fallback succeeds, non-ANYONECANPAY with missing sibling fails
    {
        CKey kTap;
        kTap.MakeNewKey(true);
        const CXOnlyPubKey xTap(kTap.GetPubKey());
        BOOST_REQUIRE(xTap.IsFullyValid());
        const CScript leafSingle = CScript() << std::vector<unsigned char>(xTap.begin(), xTap.end()) << OP_CHECKSIG;

        std::vector<unsigned char> cb;
        uint256 leafHash;
        CTxOut utxo1;
        makeSingleLeafTaproot(leafSingle, cb, leafHash, utxo1);

        CMutableTransaction txMulti;
        txMulti.nVersion = 2;
        txMulti.vin.emplace_back(COutPoint(uint256S("5050"), 0)); // intentionally missing UTXO
        txMulti.vin.emplace_back(COutPoint(uint256S("5051"), 0));
        txMulti.vout.emplace_back(4 * COIN, GetScriptForDestination(WitnessV0KeyHash(kTap.GetPubKey().GetID())));

        const CTransaction txConst(txMulti);
        std::vector<CTxOut> singleSpent(2);
        singleSpent[1] = utxo1;
        PrecomputedTransactionData singlePrecom(txConst);
        singlePrecom.Init(txConst, std::move(singleSpent));

        // 4a. ANYONECANPAY (0x81) Tapscript finalizes when input 0 has no UTXO
        PartiallySignedTransaction psbtAcp(txMulti);
        psbtAcp.inputs[1].witness_utxo = utxo1;
        psbtAcp.inputs[1].has_witness_utxo = true;
        psbtAcp.inputs[1].m_tap_merkle_root = leafHash;
        psbtAcp.inputs[1].m_tap_leaf_scripts[cb] = std::make_pair(leafSingle, static_cast<uint8_t>(0xc0));

        uint256 acpHash;
        BOOST_REQUIRE(ComputeTaprootSighash(txConst, 1, SIGHASH_ALL | SIGHASH_ANYONECANPAY, SIGVERSION_TAPSCRIPT, singlePrecom, acpHash, &leafHash));
        std::vector<unsigned char> acpSig;
        BOOST_REQUIRE(kTap.SignSchnorr(acpHash, acpSig));
        acpSig.push_back(static_cast<unsigned char>(SIGHASH_ALL | SIGHASH_ANYONECANPAY));
        psbtAcp.inputs[1].m_tap_script_sigs[std::make_pair(xTap, leafHash)] = acpSig;

        SignatureData sigAcpOut;
        BOOST_CHECK(FinalizePSBTInput(psbtAcp, 1, sigAcpOut));
        ScriptError serr = SCRIPT_ERR_OK;
        BOOST_CHECK(VerifyScript(CScript(), utxo1.scriptPubKey, &sigAcpOut.scriptWitness,
                                 verifyFlags, TransactionSignatureChecker(&txConst, 1, utxo1.nValue, singlePrecom), &serr));

        // 4b. Non-ANYONECANPAY (SIGHASH_DEFAULT) Tapscript must be rejected when input 0 UTXO is absent
        PartiallySignedTransaction psbtDef(txMulti);
        psbtDef.inputs[1].witness_utxo = utxo1;
        psbtDef.inputs[1].has_witness_utxo = true;
        psbtDef.inputs[1].m_tap_merkle_root = leafHash;
        psbtDef.inputs[1].m_tap_leaf_scripts[cb] = std::make_pair(leafSingle, static_cast<uint8_t>(0xc0));

        uint256 defHash;
        BOOST_REQUIRE(ComputeTaprootSighash(txConst, 1, SIGHASH_DEFAULT, SIGVERSION_TAPSCRIPT, singlePrecom, defHash, &leafHash));
        std::vector<unsigned char> defSig;
        BOOST_REQUIRE(kTap.SignSchnorr(defHash, defSig));
        psbtDef.inputs[1].m_tap_script_sigs[std::make_pair(xTap, leafHash)] = defSig;

        SignatureData sigDefOut;
        BOOST_CHECK(!FinalizePSBTInput(psbtDef, 1, sigDefOut));
    }

    // 5. Low: SignPSBTInput on P2WSH TX_ADAM_COINLOCK signs & finalizes properly
    {
        CKey kCl;
        kCl.MakeNewKey(true);
        const CPubKey pkCl = kCl.GetPubKey();
        CBLSSecretKey blsSk;
        blsSk.MakeNewKey();
        const CBLSPubKey blsPk(blsSk);
        CBLSSignature blsPoP;
        BOOST_REQUIRE(blsPoP.SignPoP(blsSk));

        const int64_t lockHeight = 250;
        const CScript innerCoinLock = CScript()
            << std::vector<unsigned char>(blsPk.begin(), blsPk.end())
            << std::vector<unsigned char>(blsPoP.begin(), blsPoP.end())
            << OP_2DROP
            << std::vector<unsigned char>(pkCl.begin(), pkCl.end()) << OP_DROP
            << lockHeight << OP_CHECKLOCKTIMEVERIFY << OP_DROP
            << OP_DUP << OP_HASH160 << ToByteVector(pkCl.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;

        txnouttype innerType = TX_NONSTANDARD;
        std::vector<std::vector<unsigned char>> innerSols;
        BOOST_REQUIRE(Solver(innerCoinLock, innerType, innerSols));
        BOOST_CHECK_EQUAL(innerType, TX_ADAM_COINLOCK);
        BOOST_CHECK_EQUAL(innerSols.size(), 2U);

        uint256 wsHash;
        CSHA256().Write(innerCoinLock.data(), innerCoinLock.size()).Finalize(wsHash.begin());
        const CScript p2wshSpk = CScript() << OP_0 << ToByteVector(wsHash);

        CMutableTransaction txPrevCl;
        txPrevCl.nVersion = 2;
        txPrevCl.vin.emplace_back(COutPoint(uint256S("6060"), 0));
        txPrevCl.vout.emplace_back(250 * COIN, p2wshSpk);

        CMutableTransaction txSpendCl;
        txSpendCl.nVersion = 2;
        txSpendCl.nLockTime = static_cast<uint32_t>(lockHeight);
        txSpendCl.vin.emplace_back(COutPoint(txPrevCl.GetHash(), 0), CScript(), CTxIn::SEQUENCE_FINAL - 1);
        txSpendCl.vout.emplace_back(24999000000LL, GetScriptForDestination(WitnessV0KeyHash(pkCl.GetID())));

        PartiallySignedTransaction psbtCl(txSpendCl);
        psbtCl.inputs[0].non_witness_utxo = CTransaction(txPrevCl);
        psbtCl.inputs[0].has_non_witness_utxo = true;
        psbtCl.inputs[0].witness_script = innerCoinLock;

        CBasicKeyStore ksCl;
        BOOST_REQUIRE(ksCl.AddKeyPubKey(kCl, pkCl));
        BOOST_CHECK(SignPSBTInput(ksCl, psbtCl, 0, SIGHASH_ALL));
        BOOST_REQUIRE_EQUAL(psbtCl.inputs[0].final_script_witness.stack.size(), 3U);

        const CTransaction txClConst(txSpendCl);
        PrecomputedTransactionData preCl(txClConst);
        preCl.Init(txClConst, {txPrevCl.vout[0]});
        ScriptError serr = SCRIPT_ERR_OK;
        BOOST_CHECK(VerifyScript(CScript(), p2wshSpk, &psbtCl.inputs[0].final_script_witness,
                                 verifyFlags, TransactionSignatureChecker(&txClConst, 0, txPrevCl.vout[0].nValue, preCl), &serr));
    }

    // 6. Low: PartiallySignedTransaction::Merge rejects inputs/tx.vin size mismatch
    {
        CMutableTransaction txOne;
        txOne.nVersion = 2;
        txOne.vin.emplace_back(COutPoint(uint256S("7070"), 0));
        txOne.vout.emplace_back(1 * COIN, CScript() << OP_TRUE);

        PartiallySignedTransaction psbtA(txOne);
        PartiallySignedTransaction psbtB(txOne);
        psbtA.inputs.resize(2);
        psbtB.inputs.resize(2);
        BOOST_CHECK(!psbtA.Merge(psbtB));
    }
}

BOOST_AUTO_TEST_SUITE_END()
