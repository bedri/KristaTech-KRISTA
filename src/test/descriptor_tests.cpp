// Copyright (c) 2018-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "base58.h"
#include "chainparams.h"
#include "coins.h"
#include "crypto/musig2.h"
#include "key.h"
#include "key_io.h"
#include "keystore.h"
#include "main.h"
#include "pubkey.h"
#include "random.h"
#include "rpc/protocol.h"
#include "rpc/server.h"
#include "script/descriptor.h"
#include "script/interpreter.h"
#include "script/standard.h"
#include "test/test_kristatech.h"
#include "utilstrencodings.h"
#ifdef ENABLE_WALLET
#include "wallet/wallet.h"
#endif

#include <boost/test/unit_test.hpp>
#include <limits>

#include <univalue.h>

namespace {

UniValue CallDescRPC(const std::string& method, const UniValue& params)
{
    JSONRPCRequest req;
    req.strMethod = method;
    req.params = params;
    req.fHelp = false;
    BOOST_REQUIRE(tableRPC[method]);
    return (*tableRPC[method]->actor)(req);
}

std::vector<unsigned char> ComputeExpectedTapControlBlock(const CXOnlyPubKey& internalPubKey,
                                                          bool parity,
                                                          uint8_t leafVersion,
                                                          const std::vector<uint256>& merklePath)
{
    std::vector<unsigned char> cb;
    cb.reserve(33 + 32 * merklePath.size());
    cb.push_back(static_cast<unsigned char>(leafVersion | (parity ? 1 : 0)));
    cb.insert(cb.end(), internalPubKey.begin(), internalPubKey.end());
    for (const uint256& node : merklePath) {
        cb.insert(cb.end(), node.begin(), node.end());
    }
    return cb;
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(descriptor_tests, TestingSetup)

BOOST_AUTO_TEST_CASE(descriptor_checksum_bip380)
{
    const std::string body = "wpkh(02f9308a019258c31049344f85f89d5229b531c845836f99b08601f113bce036f9)";
    const std::string csum = DescriptorChecksum(body);
    BOOST_REQUIRE_EQUAL(csum.size(), 8U);

    const std::string full = AddDescriptorChecksum(body);
    BOOST_CHECK_EQUAL(full, body + "#" + csum);

    std::string stripped;
    std::string err;
    BOOST_CHECK(CheckDescriptorChecksum(full, stripped, err, true));
    BOOST_CHECK_EQUAL(stripped, body);

    // Optional checksum when missing succeeds with requireChecksum=false, fails with true
    BOOST_CHECK(CheckDescriptorChecksum(body, stripped, err, false));
    BOOST_CHECK(!CheckDescriptorChecksum(body, stripped, err, true));

    // Single-character mutation in body or checksum must fail
    std::string mutatedBody = full;
    mutatedBody[10] = (mutatedBody[10] == 'a') ? 'b' : 'a';
    BOOST_CHECK(!CheckDescriptorChecksum(mutatedBody, stripped, err, false));

    std::string mutatedCsum = full;
    mutatedCsum.back() = (mutatedCsum.back() == 'q') ? 'p' : 'q';
    BOOST_CHECK(!CheckDescriptorChecksum(mutatedCsum, stripped, err, false));

    // Transposition in body must fail
    std::string transposed = full;
    std::swap(transposed[12], transposed[13]);
    BOOST_CHECK(!CheckDescriptorChecksum(transposed, stripped, err, false));

    // Character outside BIP-380 INPUT_CHARSET returns empty checksum
    BOOST_CHECK(DescriptorChecksum("wpkh(\n)").empty());
}

BOOST_AUTO_TEST_CASE(descriptor_all_types_and_expand)
{
    CKey k1, k2, k3;
    k1.MakeNewKey(true);
    k2.MakeNewKey(true);
    k3.MakeNewKey(true);

    const std::string h1 = HexStr(k1.GetPubKey());
    const std::string h2 = HexStr(k2.GetPubKey());
    const std::string h3 = HexStr(k3.GetPubKey());

    CBasicKeyStore inferKs;
    BOOST_REQUIRE(inferKs.AddKey(k1));
    std::string err;

    // 1. pk(), pkh(), wpkh(), sh(wpkh())
    {
        auto dPk = ParseDescriptor("pk(" + h1 + ")", err);
        BOOST_REQUIRE_MESSAGE(dPk != nullptr, err);
        BOOST_CHECK(!dPk->IsRange());
        BOOST_CHECK(dPk->IsSolvable());
        FlatSigningProvider prov;
        std::vector<CScript> spks;
        BOOST_REQUIRE(dPk->Expand(0, nullptr, spks, prov, err));
        BOOST_REQUIRE_EQUAL(spks.size(), 1U);
        CScript exp = CScript() << ToByteVector(k1.GetPubKey()) << OP_CHECKSIG;
        BOOST_CHECK(spks[0] == exp);
        BOOST_CHECK_EQUAL(InferDescriptor(spks[0], inferKs), dPk->ToString());
    }
    {
        auto dPkh = ParseDescriptor("pkh(" + h1 + ")", err);
        BOOST_REQUIRE_MESSAGE(dPkh != nullptr, err);
        FlatSigningProvider prov;
        std::vector<CScript> spks;
        BOOST_REQUIRE(dPkh->Expand(0, nullptr, spks, prov, err));
        BOOST_REQUIRE_EQUAL(spks.size(), 1U);
        BOOST_CHECK(spks[0] == GetScriptForDestination(k1.GetPubKey().GetID()));
        BOOST_CHECK_EQUAL(InferDescriptor(spks[0], inferKs), dPkh->ToString());
    }
    {
        auto dWpkh = ParseDescriptor("wpkh(" + h1 + ")", err);
        BOOST_REQUIRE_MESSAGE(dWpkh != nullptr, err);
        FlatSigningProvider prov;
        std::vector<CScript> spks;
        BOOST_REQUIRE(dWpkh->Expand(0, nullptr, spks, prov, err));
        BOOST_REQUIRE_EQUAL(spks.size(), 1U);
        BOOST_CHECK(spks[0] == GetScriptForDestination(WitnessV0KeyHash(k1.GetPubKey().GetID())));
        BOOST_CHECK_EQUAL(InferDescriptor(spks[0], inferKs), dWpkh->ToString());
    }
    {
        auto dShWpkh = ParseDescriptor("sh(wpkh(" + h1 + "))", err);
        BOOST_REQUIRE_MESSAGE(dShWpkh != nullptr, err);
        FlatSigningProvider prov;
        std::vector<CScript> spks;
        BOOST_REQUIRE(dShWpkh->Expand(0, nullptr, spks, prov, err));
        BOOST_REQUIRE_EQUAL(spks.size(), 1U);
        CScript redeem = GetScriptForDestination(WitnessV0KeyHash(k1.GetPubKey().GetID()));
        BOOST_CHECK(spks[0] == GetScriptForDestination(CScriptID(redeem)));

        CBasicKeyStore ks;
        BOOST_REQUIRE(ks.AddKey(k1));
        BOOST_REQUIRE(ks.AddCScript(redeem));
        BOOST_CHECK_EQUAL(InferDescriptor(spks[0], ks), dShWpkh->ToString());
    }

    // 2. sh(multi), wsh(multi), wsh(sortedmulti)
    {
        auto dShMulti = ParseDescriptor("sh(multi(2," + h1 + "," + h2 + "))", err);
        BOOST_REQUIRE_MESSAGE(dShMulti != nullptr, err);
        FlatSigningProvider prov;
        std::vector<CScript> spks;
        BOOST_REQUIRE(dShMulti->Expand(0, nullptr, spks, prov, err));
        BOOST_REQUIRE_EQUAL(spks.size(), 1U);
        CScript redeem = GetScriptForMultisig(2, {k1.GetPubKey(), k2.GetPubKey()});
        BOOST_CHECK(spks[0] == GetScriptForDestination(CScriptID(redeem)));
        BOOST_CHECK(!prov.scripts.empty());
    }
    {
        auto dWshMulti = ParseDescriptor("wsh(multi(2," + h1 + "," + h2 + "," + h3 + "))", err);
        BOOST_REQUIRE_MESSAGE(dWshMulti != nullptr, err);
        FlatSigningProvider prov;
        std::vector<CScript> spks;
        BOOST_REQUIRE(dWshMulti->Expand(0, nullptr, spks, prov, err));
        BOOST_REQUIRE_EQUAL(spks.size(), 1U);
        CScript wit = GetScriptForMultisig(2, {k1.GetPubKey(), k2.GetPubKey(), k3.GetPubKey()});
        BOOST_CHECK(spks[0] == GetScriptForDestination(WitnessV0ScriptHash(wit)));

        CBasicKeyStore ks;
        BOOST_REQUIRE(ks.AddWitnessScript(wit));
        BOOST_CHECK_EQUAL(InferDescriptor(spks[0], ks), dWshMulti->ToString());
    }
    {
        auto dSorted = ParseDescriptor("wsh(sortedmulti(2," + h1 + "," + h2 + "," + h3 + "))", err);
        BOOST_REQUIRE_MESSAGE(dSorted != nullptr, err);
        FlatSigningProvider prov;
        std::vector<CScript> spks;
        BOOST_REQUIRE(dSorted->Expand(0, nullptr, spks, prov, err));
        BOOST_REQUIRE_EQUAL(spks.size(), 1U);

        std::vector<CPubKey> sorted = {k1.GetPubKey(), k2.GetPubKey(), k3.GetPubKey()};
        std::sort(sorted.begin(), sorted.end(), [](const CPubKey& a, const CPubKey& b) {
            return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end());
        });
        CScript witSorted = GetScriptForMultisig(2, sorted);
        BOOST_CHECK(spks[0] == GetScriptForDestination(WitnessV0ScriptHash(witSorted)));
    }

    // 3. tr(KEY) (BIP-86 key-path) & InferDescriptor round-trip
    {
        auto dTr = ParseDescriptor("tr(" + h1 + ")", err);
        BOOST_REQUIRE_MESSAGE(dTr != nullptr, err);
        FlatSigningProvider prov;
        std::vector<CScript> spks;
        BOOST_REQUIRE(dTr->Expand(0, nullptr, spks, prov, err));
        BOOST_REQUIRE_EQUAL(spks.size(), 1U);

        const CXOnlyPubKey intXOnly(k1.GetPubKey());
        bool parity = false;
        const CXOnlyPubKey outXOnly(intXOnly.CreateTapTweak(nullptr, &parity));
        BOOST_CHECK(spks[0] == GetScriptForDestination(WitnessV1Taproot(outXOnly)));
        BOOST_CHECK(prov.taproot_spend_info.count(outXOnly) == 1);
        BOOST_CHECK(!prov.taproot_spend_info[outXOnly].hasMerkleRoot);
        BOOST_CHECK(prov.taproot_spend_info[outXOnly].internalPubKey == intXOnly);

        CBasicKeyStore ks;
        BOOST_REQUIRE(ks.AddTaprootSpendInfo(outXOnly, prov.taproot_spend_info[outXOnly]));
        BOOST_CHECK(InferDescriptor(spks[0], ks).find("tr(") == 0);
    }

    // 4. tr(KEY,{pk(A),pk(B)}) script-path Merkle root & control blocks
    {
        auto dTree = ParseDescriptor("tr(" + h1 + ",{pk(" + h2 + "),pk(" + h3 + ")})", err);
        BOOST_REQUIRE_MESSAGE(dTree != nullptr, err);
        FlatSigningProvider prov;
        std::vector<CScript> spks;
        BOOST_REQUIRE(dTree->Expand(0, nullptr, spks, prov, err));
        BOOST_REQUIRE_EQUAL(spks.size(), 1U);

        const CXOnlyPubKey intXOnly(k1.GetPubKey());
        const CXOnlyPubKey x2(k2.GetPubKey());
        const CXOnlyPubKey x3(k3.GetPubKey());
        CScript leafScriptA = CScript() << ToByteVector(x2) << OP_CHECKSIG;
        CScript leafScriptB = CScript() << ToByteVector(x3) << OP_CHECKSIG;
        uint256 leafHashA = ComputeTapLeafHash(0xc0, leafScriptA);
        uint256 leafHashB = ComputeTapLeafHash(0xc0, leafScriptB);
        uint256 merkleRoot = ComputeTapBranchHash(leafHashA, leafHashB);

        bool parity = false;
        const CXOnlyPubKey outXOnly(intXOnly.CreateTapTweak(&merkleRoot, &parity));
        BOOST_CHECK(spks[0] == GetScriptForDestination(WitnessV1Taproot(outXOnly)));
        BOOST_REQUIRE_EQUAL(prov.taproot_spend_info.count(outXOnly), 1U);
        const TaprootSpendInfo& tsi = prov.taproot_spend_info[outXOnly];
        BOOST_CHECK(tsi.hasMerkleRoot);
        BOOST_CHECK(tsi.merkleRoot == merkleRoot);
        BOOST_CHECK_EQUAL(tsi.tapLeafScripts.size(), 2U);

        const std::vector<unsigned char> cbA = ComputeExpectedTapControlBlock(intXOnly, parity, 0xc0, {leafHashB});
        const std::vector<unsigned char> cbB = ComputeExpectedTapControlBlock(intXOnly, parity, 0xc0, {leafHashA});
        BOOST_REQUIRE(tsi.tapLeafScripts.count(cbA) == 1);
        BOOST_CHECK(tsi.tapLeafScripts.at(cbA).first == leafScriptA);
        BOOST_REQUIRE(tsi.tapLeafScripts.count(cbB) == 1);
        BOOST_CHECK(tsi.tapLeafScripts.at(cbB).first == leafScriptB);
    }

    // 5. tr(musig(K1,K2)) & ranged tr(musig(xpub1,xpub2)/0/*) (BIP-390 + BIP-328 synthetic chaincode)
    {
        auto dMusigA = ParseDescriptor("tr(musig(" + h1 + "," + h2 + "))", err);
        auto dMusigB = ParseDescriptor("tr(musig(" + h2 + "," + h1 + "))", err);
        BOOST_REQUIRE_MESSAGE(dMusigA != nullptr, err);
        BOOST_REQUIRE_MESSAGE(dMusigB != nullptr, err);

        FlatSigningProvider provA, provB;
        std::vector<CScript> spksA, spksB;
        BOOST_REQUIRE(dMusigA->Expand(0, nullptr, spksA, provA, err));
        BOOST_REQUIRE(dMusigB->Expand(0, nullptr, spksB, provB, err));
        BOOST_REQUIRE_EQUAL(spksA.size(), 1U);
        BOOST_REQUIRE_EQUAL(spksB.size(), 1U);
        // musig() sorts participant pubkeys, so key order is invariant
        BOOST_CHECK(spksA[0] == spksB[0]);
        BOOST_CHECK_EQUAL(provA.musig2_participants.size(), 1U);
        BOOST_CHECK_EQUAL(provA.musig2_participants.begin()->second.size(), 2U);

        std::vector<unsigned char> seed1(32, 0x11), seed2(32, 0x22);
        CExtKey ext1, ext2;
        ext1.SetSeed(seed1.data(), seed1.size());
        ext2.SetSeed(seed2.data(), seed2.size());
        const std::string xpub1 = KeyIO::EncodeExtPubKey(ext1.Neuter());
        const std::string xpub2 = KeyIO::EncodeExtPubKey(ext2.Neuter());

        auto dMusigRanged = ParseDescriptor("tr(musig(" + xpub1 + "," + xpub2 + ")/0/*)", err);
        BOOST_REQUIRE_MESSAGE(dMusigRanged != nullptr, err);
        BOOST_CHECK(dMusigRanged->IsRange());
        FlatSigningProvider provR0, provR1;
        std::vector<CScript> spksR0, spksR1;
        BOOST_REQUIRE(dMusigRanged->Expand(0, nullptr, spksR0, provR0, err));
        BOOST_REQUIRE(dMusigRanged->Expand(1, nullptr, spksR1, provR1, err));
        BOOST_REQUIRE_EQUAL(spksR0.size(), 1U);
        BOOST_REQUIRE_EQUAL(spksR1.size(), 1U);
        BOOST_CHECK(spksR0[0] != spksR1[0]);
    }

    // 6. combo(), addr(), raw()
    {
        auto dCombo = ParseDescriptor("combo(" + h1 + ")", err);
        BOOST_REQUIRE_MESSAGE(dCombo != nullptr, err);
        FlatSigningProvider prov;
        std::vector<CScript> spks;
        BOOST_REQUIRE(dCombo->Expand(0, nullptr, spks, prov, err));
        BOOST_CHECK_EQUAL(spks.size(), 4U); // pk, pkh, wpkh, sh(wpkh) for compressed pubkey

        const std::string bechAddr = EncodeDestination(WitnessV0KeyHash(k1.GetPubKey().GetID()));
        auto dAddr = ParseDescriptor("addr(" + bechAddr + ")", err);
        BOOST_REQUIRE_MESSAGE(dAddr != nullptr, err);
        std::vector<CScript> spksAddr;
        FlatSigningProvider provAddr;
        BOOST_REQUIRE(dAddr->Expand(0, nullptr, spksAddr, provAddr, err));
        BOOST_REQUIRE_EQUAL(spksAddr.size(), 1U);
        BOOST_CHECK(spksAddr[0] == GetScriptForDestination(WitnessV0KeyHash(k1.GetPubKey().GetID())));

        const CScript rawScript = GetScriptForDestination(k2.GetPubKey().GetID());
        auto dRaw = ParseDescriptor("raw(" + HexStr(rawScript.begin(), rawScript.end()) + ")", err);
        BOOST_REQUIRE_MESSAGE(dRaw != nullptr, err);
        std::vector<CScript> spksRaw;
        FlatSigningProvider provRaw;
        BOOST_REQUIRE(dRaw->Expand(0, nullptr, spksRaw, provRaw, err));
        BOOST_REQUIRE_EQUAL(spksRaw.size(), 1U);
        BOOST_CHECK(spksRaw[0] == rawScript);
    }

    // 7. BIP-389 multipath <0;1>/* and key origin [fp/path]
    {
        std::vector<unsigned char> seed(32, 0x42);
        CExtKey master;
        master.SetSeed(seed.data(), seed.size());
        CExtKey acct;
        BOOST_REQUIRE(master.Derive(acct, 86 | 0x80000000U));
        const CKeyID fpId = master.Neuter().pubkey.GetID();
        const std::string fpHex = HexStr(fpId.begin(), fpId.begin() + 4);
        const std::string xpub = KeyIO::EncodeExtPubKey(acct.Neuter());

        std::vector<std::unique_ptr<Descriptor>> multiOut;
        BOOST_REQUIRE_MESSAGE(ParseDescriptors("tr([" + fpHex + "/86h/0h/0h]" + xpub + "/<0;1>/*)", multiOut, err), err);
        BOOST_REQUIRE_EQUAL(multiOut.size(), 2U);
        BOOST_CHECK(multiOut[0]->IsRange());
        BOOST_CHECK(multiOut[1]->IsRange());
        FlatSigningProvider p0, p1;
        std::vector<CScript> s0, s1;
        BOOST_REQUIRE(multiOut[0]->Expand(0, nullptr, s0, p0, err));
        BOOST_REQUIRE(multiOut[1]->Expand(0, nullptr, s1, p1, err));
        BOOST_CHECK(s0[0] != s1[0]);
        BOOST_CHECK(!multiOut[0]->GetOrigins().empty());
        BOOST_CHECK_EQUAL(p0.origins.size(), 1U);
    }
}

BOOST_AUTO_TEST_CASE(descriptor_rejects_invalid_and_edge_cases)
{
    std::string err;
    CKey k;
    k.MakeNewKey(true);
    const std::string hk = HexStr(k.GetPubKey());

    // Invalid syntax & checksum
    BOOST_CHECK(ParseDescriptor("", err) == nullptr);
    BOOST_CHECK(ParseDescriptor("unknown(" + hk + ")", err) == nullptr);
    BOOST_CHECK(ParseDescriptor("wpkh(" + hk + ")trailing", err) == nullptr);
    BOOST_CHECK(ParseDescriptor("wpkh(" + hk + ")#deadbeef", err) == nullptr);

    // Hardened derivation on public xpub must fail expansion/parsing
    std::vector<unsigned char> seed(32, 0x77);
    CExtKey ext;
    ext.SetSeed(seed.data(), seed.size());
    const std::string xpub = KeyIO::EncodeExtPubKey(ext.Neuter());
    {
        auto dHard = ParseDescriptor("wpkh(" + xpub + "/0'/*)", err);
        if (dHard) {
            FlatSigningProvider prov;
            std::vector<CScript> spks;
            BOOST_CHECK(!dHard->Expand(0, nullptr, spks, prov, err));
        }
    }

    // Invalid BIP-32 range index (negative or >= 0x80000000)
    {
        auto dRange = ParseDescriptor("wpkh(" + xpub + "/0/*)", err);
        BOOST_REQUIRE(dRange != nullptr);
        FlatSigningProvider prov;
        std::vector<CScript> spks;
        BOOST_CHECK(!dRange->Expand(-1, nullptr, spks, prov, err));
    }

    // Excessive script tree depth must be rejected
    std::string deep = "tr(" + hk + ",pk(" + hk + "))";
    std::string nested = "pk(" + hk + ")";
    for (int i = 0; i < 140; ++i) {
        nested = "{" + nested + ",pk(" + hk + ")}";
    }
    BOOST_CHECK(ParseDescriptor("tr(" + hk + "," + nested + ")", err) == nullptr);

    // sh(sh(...)) disallowed
    BOOST_CHECK(ParseDescriptor("sh(sh(pk(" + hk + ")))", err) == nullptr);
    // tr(multi(...)) disallowed directly inside tr()
    BOOST_CHECK(ParseDescriptor("tr(multi(1," + hk + "))", err) == nullptr);
}

BOOST_AUTO_TEST_CASE(descriptor_rpcs_getdescriptorinfo_deriveaddresses_and_scantxoutset)
{
    std::vector<unsigned char> seed(32, 0x99);
    CExtKey master;
    master.SetSeed(seed.data(), seed.size());
    const std::string xpub = KeyIO::EncodeExtPubKey(master.Neuter());
    const std::string rawDesc = "tr(" + xpub + "/0/*)";

    // 1. getdescriptorinfo
    UniValue infoParams(UniValue::VARR);
    infoParams.push_back(rawDesc);
    const UniValue infoRes = CallDescRPC("getdescriptorinfo", infoParams);
    const std::string canonDesc = find_value(infoRes, "descriptor").get_str();
    const std::string csum = find_value(infoRes, "checksum").get_str();
    BOOST_CHECK_EQUAL(canonDesc, AddDescriptorChecksum(rawDesc));
    BOOST_CHECK_EQUAL(csum.size(), 8U);
    BOOST_CHECK_EQUAL(find_value(infoRes, "isrange").get_bool(), true);
    BOOST_CHECK_EQUAL(find_value(infoRes, "issolvable").get_bool(), true);
    BOOST_CHECK_EQUAL(find_value(infoRes, "hasprivatekeys").get_bool(), false);

    // 2. deriveaddresses
    UniValue drvParams(UniValue::VARR);
    drvParams.push_back(canonDesc);
    UniValue rangeArr(UniValue::VARR);
    rangeArr.push_back(0);
    rangeArr.push_back(2);
    drvParams.push_back(rangeArr);
    const UniValue derived = CallDescRPC("deriveaddresses", drvParams);
    BOOST_REQUIRE(derived.isArray());
    BOOST_REQUIRE_EQUAL(derived.size(), 3U);
    for (size_t i = 0; i < derived.size(); ++i) {
        CTxDestination dest = DecodeDestination(derived[i].get_str());
        BOOST_CHECK(boost::get<WitnessV1Taproot>(&dest) != nullptr);
    }

    // 3. scantxoutset: status & abort when idle
    {
        UniValue pStatus(UniValue::VARR);
        pStatus.push_back("status");
        BOOST_CHECK(CallDescRPC("scantxoutset", pStatus).isNull());

        UniValue pAbort(UniValue::VARR);
        pAbort.push_back("abort");
        BOOST_CHECK_EQUAL(CallDescRPC("scantxoutset", pAbort).get_bool(), false);
    }

    // 4. Seed pcoinsTip with Legacy P2PKH, Bech32 P2WPKH, and Bech32m P2TR coins and scan
    CKey kLegacy, kSegwit;
    kLegacy.MakeNewKey(true);
    kSegwit.MakeNewKey(true);

    const CTxDestination destLegacy = kLegacy.GetPubKey().GetID();
    const CTxDestination destSegwit = WitnessV0KeyHash(kSegwit.GetPubKey().GetID());
    const CTxDestination destTaproot = DecodeDestination(derived[1].get_str());

    const COutPoint opLegacy(GetRandHash(), 0);
    const COutPoint opSegwit(GetRandHash(), 1);
    const COutPoint opTaproot(GetRandHash(), 0);

    BOOST_REQUIRE(pcoinsTip != nullptr);
    pcoinsTip->AddCoin(opLegacy, Coin(CTxOut(12 * COIN, GetScriptForDestination(destLegacy)), 10, false, false), true);
    pcoinsTip->AddCoin(opSegwit, Coin(CTxOut(23 * COIN, GetScriptForDestination(destSegwit)), 11, false, false), true);
    pcoinsTip->AddCoin(opTaproot, Coin(CTxOut(45 * COIN, GetScriptForDestination(destTaproot)), 12, false, false), true);
    BOOST_REQUIRE(pcoinsTip->Flush());

    UniValue scanObjs(UniValue::VARR);
    scanObjs.push_back(AddDescriptorChecksum("addr(" + EncodeDestination(destLegacy) + ")"));
    scanObjs.push_back(AddDescriptorChecksum("wpkh(" + HexStr(kSegwit.GetPubKey()) + ")"));
    {
        UniValue obj(UniValue::VOBJ);
        obj.pushKV("desc", canonDesc);
        UniValue r(UniValue::VARR);
        r.push_back(0);
        r.push_back(5);
        obj.pushKV("range", r);
        scanObjs.push_back(obj);
    }

    UniValue scanParams(UniValue::VARR);
    scanParams.push_back("start");
    scanParams.push_back(scanObjs);
    const UniValue scanRes = CallDescRPC("scantxoutset", scanParams);
    BOOST_CHECK_EQUAL(find_value(scanRes, "success").get_bool(), true);
    BOOST_CHECK_EQUAL(AmountFromValue(find_value(scanRes, "total_amount")), (12 + 23 + 45) * COIN);
    const UniValue& unspents = find_value(scanRes, "unspents");
    BOOST_REQUIRE_EQUAL(unspents.size(), 3U);

    // Clean up seeded coins so subsequent suites start with untouched UTXO set
    pcoinsTip->SpendCoin(opLegacy);
    pcoinsTip->SpendCoin(opSegwit);
    pcoinsTip->SpendCoin(opTaproot);
    BOOST_REQUIRE(pcoinsTip->Flush());
}

BOOST_AUTO_TEST_CASE(hardened_collect_extkeys_and_multipath_redaction)
{
    std::vector<unsigned char> seed(32, 0x42);
    CExtKey master;
    master.SetSeed(seed.data(), seed.size());
    const std::string xprvRoot = KeyIO::EncodeExtKey(master);

    CExtKey p84, c0, acct0;
    BOOST_REQUIRE(master.Derive(p84, 84 | 0x80000000U));
    BOOST_REQUIRE(p84.Derive(c0, 0 | 0x80000000U));
    BOOST_REQUIRE(c0.Derive(acct0, 0 | 0x80000000U));
    const std::string acctXpub = KeyIO::EncodeExtPubKey(acct0.Neuter());

    // 1. CollectExtKeys derives past hardened prefix so returned CExtKey matches neutered ToString()
    {
        const std::string privDescStr = "wpkh(" + xprvRoot + "/84h/0h/0h/0/*)";
        std::string err;
        auto parsed = ParseDescriptor(privDescStr, err, false);
        BOOST_REQUIRE_MESSAGE(parsed != nullptr, err);
        BOOST_CHECK(parsed->HasPrivateKeys());

        const std::vector<CExtKey> extKeys = parsed->GetExtKeys();
        BOOST_REQUIRE_EQUAL(extKeys.size(), 1U);
        BOOST_CHECK_EQUAL(KeyIO::EncodeExtPubKey(extKeys[0].Neuter()), acctXpub);

        const std::string canonPub = parsed->ToString();
        BOOST_CHECK(canonPub.find(acctXpub) != std::string::npos);
        BOOST_CHECK(canonPub.find("xprv") == std::string::npos);
        BOOST_CHECK(canonPub.find("tprv") == std::string::npos);

        auto neutered = ParseDescriptor(canonPub, err, true);
        BOOST_REQUIRE_MESSAGE(neutered != nullptr, err);
        BOOST_CHECK(!neutered->HasPrivateKeys());

        FlatSigningProvider provDirect, provNeutered;
        std::vector<CScript> spkDirect, spkNeutered;
        BOOST_REQUIRE(parsed->Expand(0, nullptr, spkDirect, provDirect, err));
        BOOST_REQUIRE(neutered->Expand(0, nullptr, spkNeutered, provNeutered, err, &extKeys));
        BOOST_REQUIRE_EQUAL(spkDirect.size(), 1U);
        BOOST_REQUIRE_EQUAL(spkNeutered.size(), 1U);
        BOOST_CHECK(spkDirect[0] == spkNeutered[0]);
        BOOST_CHECK_EQUAL(provNeutered.keys.size(), 1U);
        BOOST_CHECK(provDirect.keys == provNeutered.keys);
    }

    // 2. getdescriptorinfo redacts private multipath descriptors to canonical public multipath form
    {
        const std::string privMp = "wpkh(" + xprvRoot + "/84h/0h/0h/<0;1>/*)";
        UniValue params(UniValue::VARR);
        params.push_back(privMp);
        const UniValue res = CallDescRPC("getdescriptorinfo", params);
        BOOST_CHECK_EQUAL(find_value(res, "hasprivatekeys").get_bool(), true);
        BOOST_CHECK_EQUAL(find_value(res, "isrange").get_bool(), true);
        const std::string canonDesc = find_value(res, "descriptor").get_str();
        BOOST_CHECK(canonDesc.find("xprv") == std::string::npos);
        BOOST_CHECK(canonDesc.find("tprv") == std::string::npos);
        BOOST_CHECK(canonDesc.find(acctXpub) != std::string::npos);
        BOOST_CHECK(canonDesc.find("<0;1>") != std::string::npos);

        std::vector<std::unique_ptr<Descriptor>> rt;
        std::string rtErr;
        BOOST_REQUIRE_MESSAGE(ParseDescriptors(canonDesc, rt, rtErr, true), rtErr);
        BOOST_REQUIRE_EQUAL(rt.size(), 2U);
        BOOST_CHECK(!rt[0]->HasPrivateKeys());
        BOOST_CHECK(!rt[1]->HasPrivateKeys());
    }

    // 3. Hardened private multipath (<0h;1h>) cannot leak xprv in getdescriptorinfo result or error
    {
        const std::string badMp = "wpkh(" + xprvRoot + "/84h/0h/<0h;1h>/0/*)";
        UniValue params(UniValue::VARR);
        params.push_back(badMp);
        bool threw = false;
        try {
            (void)CallDescRPC("getdescriptorinfo", params);
        } catch (const UniValue& errObj) {
            threw = true;
            const std::string errTxt = errObj.write();
            BOOST_CHECK(errTxt.find(xprvRoot) == std::string::npos);
        }
        BOOST_CHECK(threw);
    }
}

BOOST_AUTO_TEST_CASE(wave3b_descriptor_range_and_advance_regressions)
{
    std::vector<unsigned char> seed(32, 0x51);
    CExtKey master, acct84;
    master.SetSeed(seed.data(), seed.size());
    BOOST_REQUIRE(master.Derive(acct84, 84U | 0x80000000U));
    const std::string wpkhDesc = AddDescriptorChecksum("wpkh(" + KeyIO::EncodeExtKey(acct84) + "/1/*)");
    const std::string wpkhPubDesc = AddDescriptorChecksum("wpkh(" + KeyIO::EncodeExtPubKey(acct84.Neuter()) + "/1/*)");

    // 1. deriveaddresses rejects range bounds exceeding INT32_MAX
    {
        UniValue params(UniValue::VARR);
        params.push_back(wpkhPubDesc);
        UniValue rArr(UniValue::VARR);
        rArr.push_back(int64_t{3000000000LL});
        rArr.push_back(int64_t{3000000005LL});
        params.push_back(rArr);
        bool threw = false;
        try {
            (void)CallDescRPC("deriveaddresses", params);
        } catch (const UniValue&) {
            threw = true;
        }
        BOOST_CHECK(threw);
    }

#ifdef ENABLE_WALLET
    // 2. ImportDescriptorRecord & deferred AdvanceDescriptorNextIndex at [INT32_MAX - 1, INT32_MAX]
    CWallet w;
    LOCK(w.cs_wallet);
    constexpr int32_t kIntMax = std::numeric_limits<int32_t>::max();
    std::vector<std::string> warnings;
    std::string err;

    BOOST_CHECK(!w.ImportDescriptorRecord(wpkhDesc, true, -1, 5, 0, 1, true, "", warnings, err));
    BOOST_CHECK(!w.ImportDescriptorRecord(wpkhDesc, true, 10, 5, 10, 1, true, "", warnings, err));

    BOOST_REQUIRE_MESSAGE(
        w.ImportDescriptorRecord(wpkhDesc, true, kIntMax - 1, kIntMax, kIntMax - 1, 1, true, "", warnings, err),
        err);
    BOOST_REQUIRE_EQUAL(w.mapDescriptors.size(), 1U);
    const uint256 expectedId = w.mapDescriptors.begin()->first;
    BOOST_CHECK_EQUAL(w.mapDescriptors.at(expectedId).next_index, kIntMax - 1);

    // Non-advancing fetch keeps next_index unchanged
    CTxDestination dest1, dest2;
    uint256 fetchedId;
    BOOST_REQUIRE_MESSAGE(
        w.GetNewDescriptorDestination("bech32", /*internal=*/true, dest1, err, "", /*advanceIndex=*/false, &fetchedId),
        err);
    BOOST_CHECK(fetchedId == expectedId);
    BOOST_CHECK_EQUAL(w.mapDescriptors.at(expectedId).next_index, kIntMax - 1);

    // Repeating with advanceIndex=false returns the same destination without skipping indices
    BOOST_REQUIRE_MESSAGE(
        w.GetNewDescriptorDestination("bech32", /*internal=*/true, dest2, err, "", /*advanceIndex=*/false, &fetchedId),
        err);
    BOOST_CHECK(dest1 == dest2);

    // Committing advances next_index to INT32_MAX cleanly without signed overflow
    BOOST_REQUIRE(w.AdvanceDescriptorNextIndex(expectedId));
    BOOST_CHECK_EQUAL(w.mapDescriptors.at(expectedId).next_index, kIntMax);

    // Next fetch fails closed when range hits INT32_MAX
    CTxDestination destExhausted;
    BOOST_CHECK(!w.GetNewDescriptorDestination("bech32", /*internal=*/true, destExhausted, err, "", true, &fetchedId));
#endif
}

BOOST_AUTO_TEST_SUITE_END()
