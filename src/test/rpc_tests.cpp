// Copyright (c) 2012-2013 The Bitcoin Core developers
// Copyright (c) 2017-2019 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "rpc/client.h"
#include "rpc/protocol.h"
#include "rpc/server.h"

#include "activemasternodeman.h"
#include "adam.h"
#include "base58.h"
#include "chainparams.h"
#include "chainparamsbase.h"
#include "consensus/merkle.h"
#include "consensus/tx_verify.h"
#include "consensus/validation.h"
#include "core_io.h"
#include "crypto/bls.h"
#include "crypto/musig2.h"
#include "evo/deterministicmns.h"
#include "evo/rewardledger.h"
#include "evo/sharedmn.h"
#include "evo/sharedmnoffer.h"
#include "httpserver.h"
#include "keystore.h"
#include "llmq.h"
#include "main.h"
#include "masternode.h"
#include "netbase.h"
#include "policy/policy.h"
#include "primitives/transaction.h"
#include "psbt.h"
#include "random.h"
#include "script/interpreter.h"
#include "script/sign.h"
#include "script/standard.h"
#include "txmempool.h"
#include "util.h"
#include "validation_treasury.h"

#include "test/test_kristatech.h"
#ifndef WIN32
#include <sys/stat.h>
#endif
#ifdef ENABLE_WALLET
#include "wallet/sqlite.h"
#include "wallet/test/wallet_test_fixture.h"
#include "wallet/wallet.h"
#include "wallet/walletmanager.h"
#endif

#include <boost/algorithm/string.hpp>
#include <boost/test/unit_test.hpp>

#include <limits>
#include <univalue.h>


UniValue
createArgs(int nRequired, const char* address1=NULL, const char* address2=NULL)
{
    UniValue result(UniValue::VARR);
    result.push_back(nRequired);
    UniValue addresses(UniValue::VARR);
    if (address1) addresses.push_back(address1);
    if (address2) addresses.push_back(address2);
    result.push_back(addresses);
    return result;
}

UniValue CallRPC(std::string args)
{
    std::vector<std::string> vArgs;
    boost::split(vArgs, args, boost::is_any_of(" \t"));
    std::string strMethod = vArgs[0];
    vArgs.erase(vArgs.begin());
    JSONRPCRequest request;
    request.strMethod = strMethod;
    request.params = RPCConvertValues(strMethod, vArgs);
    request.fHelp = false;
    BOOST_CHECK(tableRPC[strMethod]);
    rpcfn_type method = tableRPC[strMethod]->actor;
    try {
        UniValue result = (*method)(request);
        return result;
    }
    catch (const UniValue& objError) {
        throw std::runtime_error(find_value(objError, "message").get_str());
    }
}


BOOST_FIXTURE_TEST_SUITE(rpc_tests, TestingSetup)

BOOST_AUTO_TEST_CASE(rpc_rawparams)
{
    // Test raw transaction API argument handling
    UniValue r;

    BOOST_CHECK_THROW(CallRPC("getrawtransaction"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("getrawtransaction not_hex"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("getrawtransaction a3b807410df0b60fcb9736768df5823938b2f838694939ba45f3c0a1bff150ed not_int"), std::runtime_error);

    BOOST_CHECK_THROW(CallRPC("createrawtransaction"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("createrawtransaction null null"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("createrawtransaction not_array"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("createrawtransaction [] []"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("createrawtransaction {} {}"), std::runtime_error);
    BOOST_CHECK_NO_THROW(CallRPC("createrawtransaction [] {}"));
    BOOST_CHECK_THROW(CallRPC("createrawtransaction [] {} extra"), std::runtime_error);

    BOOST_CHECK_THROW(CallRPC("decoderawtransaction"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("decoderawtransaction null"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("decoderawtransaction DEADBEEF"), std::runtime_error);
    std::string rawtx = "0100000001a15d57094aa7a21a28cb20b59aab8fc7d1149a3bdbcddba9c622e4f5f6a99ece010000006c493046022100f93bb0e7d8db7bd46e40132d1f8242026e045f03a0efe71bbb8e3f475e970d790221009337cd7f1f929f00cc6ff01f03729b069a7c21b59b1736ddfee5db5946c5da8c0121033b9b137ee87d5a812d6f506efdd37f0affa7ffc310711c06c7f3e097c9447c52ffffffff0100e1f505000000001976a9140389035a9225b3839e2bbf32d826a1e222031fd888ac00000000";
    BOOST_CHECK_NO_THROW(r = CallRPC(std::string("decoderawtransaction ")+rawtx));
    BOOST_CHECK_EQUAL(find_value(r.get_obj(), "version").get_int(), 1);
    BOOST_CHECK_EQUAL(find_value(r.get_obj(), "locktime").get_int(), 0);
    BOOST_CHECK_THROW(r = CallRPC(std::string("decoderawtransaction ")+rawtx+" extra"), std::runtime_error);

    BOOST_CHECK_THROW(CallRPC("signrawtransaction"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("signrawtransaction null"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("signrawtransaction ff00"), std::runtime_error);
    BOOST_CHECK_NO_THROW(CallRPC(std::string("signrawtransaction ")+rawtx));
    BOOST_CHECK_NO_THROW(CallRPC(std::string("signrawtransaction ")+rawtx+" null null NONE|ANYONECANPAY"));
    BOOST_CHECK_NO_THROW(CallRPC(std::string("signrawtransaction ")+rawtx+" [] [] NONE|ANYONECANPAY"));
    BOOST_CHECK_THROW(CallRPC(std::string("signrawtransaction ")+rawtx+" null null badenum"), std::runtime_error);

    // Only check failure cases for sendrawtransaction, there's no network to send to...
    BOOST_CHECK_THROW(CallRPC("sendrawtransaction"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("sendrawtransaction null"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("sendrawtransaction DEADBEEF"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC(std::string("sendrawtransaction ")+rawtx+" extra"), std::runtime_error);
}

CKey DecodeSecretGeneric(const std::string& str)
{
    CKey key;
    std::vector<unsigned char> data;
    if (DecodeBase58Check(str, data)) {
        bool compressed = false;
        int key_size = 32;
        if (data.size() > 32 && data.back() == 1) {
            compressed = true;
            key_size = 33;
        }
        if (data.size() >= key_size) {
            key.Set(data.end() - key_size, data.end() - (compressed ? 1 : 0), compressed);
        }
    }
    return key;
}

BOOST_AUTO_TEST_CASE(rpc_rawsign)
{
    UniValue r;
    // input is a 1-of-2 multisig (so is output):
    std::string prevout =
      "[{\"txid\":\"dd2888870cdc3f6e92661f6b0829667ee4bb07ed086c44205e726bbf3338f726\","
      "\"vout\":1,\"scriptPubKey\":\"a914f5404a39a4799d8710e15db4c4512c5e06f97fed87\","
      "\"redeemScript\":\"5121021431a18c7039660cd9e3612a2a47dc53b69cb38ea4ad743b7df8245fd0438f8e21029bbeff390ce736bd396af43b52a1c14ed52c086b1e5585c15931f68725772bac52ae\"}]";
    
    CKey key;
    key.MakeNewKey(true);
    std::string validAddress = EncodeDestination(key.GetPubKey().GetID());

    r = CallRPC(std::string("createrawtransaction ")+prevout+" "+
      "{\"" + validAddress + "\":1}");
    std::string notsigned = r.get_str();
    
    CKey k1 = DecodeSecretGeneric("YVobcS47fr6kceZy9LzLJR8WQ6YRpUwYKoJhrnEXepebMxaSpbnn");
    CKey k2 = DecodeSecretGeneric("YRyMjG8hbm8jHeDMAfrzSeHq5GgAj7kuHFvJtMudCUH3sCkq1WtA");
    std::string privkey1 = "\"" + EncodeSecret(k1) + "\"";
    std::string privkey2 = "\"" + EncodeSecret(k2) + "\"";
    
    r = CallRPC(std::string("signrawtransaction ")+notsigned+" "+prevout+" "+"[]");
    BOOST_CHECK(find_value(r.get_obj(), "complete").get_bool() == false);
    r = CallRPC(std::string("signrawtransaction ")+notsigned+" "+prevout+" "+"["+privkey1+","+privkey2+"]");
    BOOST_CHECK(find_value(r.get_obj(), "complete").get_bool() == true);
}

BOOST_AUTO_TEST_CASE(rpc_format_monetary_values)
{
    BOOST_CHECK(ValueFromAmount(0LL).write() == "0.00000000");
    BOOST_CHECK(ValueFromAmount(1LL).write() == "0.00000001");
    BOOST_CHECK(ValueFromAmount(17622195LL).write() == "0.17622195");
    BOOST_CHECK(ValueFromAmount(50000000LL).write() == "0.50000000");
    BOOST_CHECK(ValueFromAmount(89898989LL).write() == "0.89898989");
    BOOST_CHECK(ValueFromAmount(100000000LL).write() == "1.00000000");
    BOOST_CHECK(ValueFromAmount(2099999999999990LL).write() == "20999999.99999990");
    BOOST_CHECK(ValueFromAmount(2099999999999999LL).write() == "20999999.99999999");

    BOOST_CHECK_EQUAL(ValueFromAmount(0).write(), "0.00000000");
    BOOST_CHECK_EQUAL(ValueFromAmount((COIN/10000)*123456789).write(), "12345.67890000");
    BOOST_CHECK_EQUAL(ValueFromAmount(-COIN).write(), "-1.00000000");
    BOOST_CHECK_EQUAL(ValueFromAmount(-COIN/10).write(), "-0.10000000");

    BOOST_CHECK_EQUAL(ValueFromAmount(COIN*100000000).write(), "100000000.00000000");
    BOOST_CHECK_EQUAL(ValueFromAmount(COIN*10000000).write(), "10000000.00000000");
    BOOST_CHECK_EQUAL(ValueFromAmount(COIN*1000000).write(), "1000000.00000000");
    BOOST_CHECK_EQUAL(ValueFromAmount(COIN*100000).write(), "100000.00000000");
    BOOST_CHECK_EQUAL(ValueFromAmount(COIN*10000).write(), "10000.00000000");
    BOOST_CHECK_EQUAL(ValueFromAmount(COIN*1000).write(), "1000.00000000");
    BOOST_CHECK_EQUAL(ValueFromAmount(COIN*100).write(), "100.00000000");
    BOOST_CHECK_EQUAL(ValueFromAmount(COIN*10).write(), "10.00000000");
    BOOST_CHECK_EQUAL(ValueFromAmount(COIN).write(), "1.00000000");
    BOOST_CHECK_EQUAL(ValueFromAmount(COIN/10).write(), "0.10000000");
    BOOST_CHECK_EQUAL(ValueFromAmount(COIN/100).write(), "0.01000000");
    BOOST_CHECK_EQUAL(ValueFromAmount(COIN/1000).write(), "0.00100000");
    BOOST_CHECK_EQUAL(ValueFromAmount(COIN/10000).write(), "0.00010000");
    BOOST_CHECK_EQUAL(ValueFromAmount(COIN/100000).write(), "0.00001000");
    BOOST_CHECK_EQUAL(ValueFromAmount(COIN/1000000).write(), "0.00000100");
    BOOST_CHECK_EQUAL(ValueFromAmount(COIN/10000000).write(), "0.00000010");
    BOOST_CHECK_EQUAL(ValueFromAmount(COIN/100000000).write(), "0.00000001");
}

static UniValue ValueFromString(const std::string &str)
{
    UniValue value;
    BOOST_CHECK(value.setNumStr(str));
    return value;
}

BOOST_AUTO_TEST_CASE(rpc_parse_monetary_values)
{
    BOOST_CHECK_EQUAL(AmountFromValue(ValueFromString("0.00000001")), 1LL);
    BOOST_CHECK_EQUAL(AmountFromValue(ValueFromString("0.17622195")), 17622195LL);
    BOOST_CHECK_EQUAL(AmountFromValue(ValueFromString("0.5")), 50000000LL);
    BOOST_CHECK_EQUAL(AmountFromValue(ValueFromString("0.50000000")), 50000000LL);
    BOOST_CHECK_EQUAL(AmountFromValue(ValueFromString("0.89898989")), 89898989LL);
    BOOST_CHECK_EQUAL(AmountFromValue(ValueFromString("1.00000000")), 100000000LL);
    BOOST_CHECK_EQUAL(AmountFromValue(ValueFromString("20999999.9999999")), 2099999999999990LL);
    BOOST_CHECK_EQUAL(AmountFromValue(ValueFromString("20999999.99999999")), 2099999999999999LL);

    BOOST_CHECK_EQUAL(AmountFromValue(ValueFromString("1e-8")), COIN/100000000);
    BOOST_CHECK_EQUAL(AmountFromValue(ValueFromString("0.1e-7")), COIN/100000000);
    BOOST_CHECK_EQUAL(AmountFromValue(ValueFromString("0.01e-6")), COIN/100000000);
    BOOST_CHECK_EQUAL(AmountFromValue(ValueFromString("0.0000000000000000000000000000000000000000000000000000000000000000000000000001e+68")), COIN/100000000);
    BOOST_CHECK_EQUAL(AmountFromValue(ValueFromString("10000000000000000000000000000000000000000000000000000000000000000e-64")), COIN);
    BOOST_CHECK_EQUAL(AmountFromValue(ValueFromString("0.000000000000000000000000000000000000000000000000000000000000000100000000000000000000000000000000000000000000000000000e64")), COIN);

    BOOST_CHECK_THROW(AmountFromValue(ValueFromString("1e-9")), UniValue); //should fail
    BOOST_CHECK_THROW(AmountFromValue(ValueFromString("0.000000019")), UniValue); //should fail
    BOOST_CHECK_EQUAL(AmountFromValue(ValueFromString("0.00000001000000")), 1LL); //should pass, cut trailing 0
    BOOST_CHECK_THROW(AmountFromValue(ValueFromString("19e-9")), UniValue); //should fail
    BOOST_CHECK_EQUAL(AmountFromValue(ValueFromString("0.19e-6")), 19); //should pass, leading 0 is present

    BOOST_CHECK_THROW(AmountFromValue(ValueFromString("92233720368.54775808")), UniValue); //overflow error
    BOOST_CHECK_THROW(AmountFromValue(ValueFromString("1e+11")), UniValue); //overflow error
    BOOST_CHECK_THROW(AmountFromValue(ValueFromString("1e11")), UniValue); //overflow error signless
    BOOST_CHECK_THROW(AmountFromValue(ValueFromString("93e+9")), UniValue); //overflow error
}

BOOST_AUTO_TEST_CASE(json_parse_errors)
{
    // Valid
    BOOST_CHECK_EQUAL(ParseNonRFCJSONValue("1.0").get_real(), 1.0);
    // Valid, with leading or trailing whitespace
    BOOST_CHECK_EQUAL(ParseNonRFCJSONValue(" 1.0").get_real(), 1.0);
    BOOST_CHECK_EQUAL(ParseNonRFCJSONValue("1.0 ").get_real(), 1.0);
    // Invalid, initial garbage
    BOOST_CHECK_THROW(ParseNonRFCJSONValue("[1.0"), std::runtime_error);
    BOOST_CHECK_THROW(ParseNonRFCJSONValue("a1.0"), std::runtime_error);
    // Invalid, trailing garbage
    BOOST_CHECK_THROW(ParseNonRFCJSONValue("1.0sds"), std::runtime_error);
    BOOST_CHECK_THROW(ParseNonRFCJSONValue("1.0]"), std::runtime_error);
    // BTC addresses should fail parsing
    BOOST_CHECK_THROW(ParseNonRFCJSONValue("175tWpb8K1S7NmH4Zx6rewF9WQrcZv245W"), std::runtime_error);
    BOOST_CHECK_THROW(ParseNonRFCJSONValue("3J98t1WpEZ73CNmQviecrnyiWrnqRhWNL"), std::runtime_error);
}

BOOST_AUTO_TEST_CASE(rpc_ban)
{
    BOOST_CHECK_NO_THROW(CallRPC(std::string("clearbanned")));

    UniValue r;
    BOOST_CHECK_NO_THROW(r = CallRPC(std::string("setban 127.0.0.0 add")));
    BOOST_CHECK_THROW(r = CallRPC(std::string("setban 127.0.0.0:8334")), std::runtime_error); //portnumber for setban not allowed
    BOOST_CHECK_NO_THROW(r = CallRPC(std::string("listbanned")));
    UniValue ar = r.get_array();
    UniValue o1 = ar[0].get_obj();
    UniValue adr = find_value(o1, "address");
    BOOST_CHECK_EQUAL(adr.get_str(), "127.0.0.0/32");
    BOOST_CHECK_NO_THROW(CallRPC(std::string("setban 127.0.0.0 remove")));;
    BOOST_CHECK_NO_THROW(r = CallRPC(std::string("listbanned")));
    ar = r.get_array();
    BOOST_CHECK_EQUAL(ar.size(), 0);

    BOOST_CHECK_NO_THROW(r = CallRPC(std::string("setban 127.0.0.0/24 add 2607731200 true")));
    BOOST_CHECK_NO_THROW(r = CallRPC(std::string("listbanned")));
    ar = r.get_array();
    o1 = ar[0].get_obj();
    adr = find_value(o1, "address");
    UniValue banned_until = find_value(o1, "banned_until");
    BOOST_CHECK_EQUAL(adr.get_str(), "127.0.0.0/24");
    BOOST_CHECK_EQUAL(banned_until.get_int64(), 2607731200); // absolute time check

    BOOST_CHECK_NO_THROW(CallRPC(std::string("clearbanned")));

    BOOST_CHECK_NO_THROW(r = CallRPC(std::string("setban 127.0.0.0/24 add 200")));
    BOOST_CHECK_NO_THROW(r = CallRPC(std::string("listbanned")));
    ar = r.get_array();
    o1 = ar[0].get_obj();
    adr = find_value(o1, "address");
    banned_until = find_value(o1, "banned_until");
    BOOST_CHECK_EQUAL(adr.get_str(), "127.0.0.0/24");
    int64_t now = GetTime();
    BOOST_CHECK(banned_until.get_int64() > now);
    BOOST_CHECK(banned_until.get_int64()-now <= 200);

    // must throw an exception because 127.0.0.1 is in already banned suubnet range
    BOOST_CHECK_THROW(r = CallRPC(std::string("setban 127.0.0.1 add")), std::runtime_error);

    BOOST_CHECK_NO_THROW(CallRPC(std::string("setban 127.0.0.0/24 remove")));;
    BOOST_CHECK_NO_THROW(r = CallRPC(std::string("listbanned")));
    ar = r.get_array();
    BOOST_CHECK_EQUAL(ar.size(), 0);

    BOOST_CHECK_NO_THROW(r = CallRPC(std::string("setban 127.0.0.0/255.255.0.0 add")));
    BOOST_CHECK_THROW(r = CallRPC(std::string("setban 127.0.1.1 add")), std::runtime_error);

    BOOST_CHECK_NO_THROW(CallRPC(std::string("clearbanned")));
    BOOST_CHECK_NO_THROW(r = CallRPC(std::string("listbanned")));
    ar = r.get_array();
    BOOST_CHECK_EQUAL(ar.size(), 0);

    BOOST_CHECK_THROW(r = CallRPC(std::string("setban test add")), std::runtime_error); //invalid IP

    //IPv6 tests
    BOOST_CHECK_NO_THROW(r = CallRPC(std::string("setban FE80:0000:0000:0000:0202:B3FF:FE1E:8329 add")));
    BOOST_CHECK_NO_THROW(r = CallRPC(std::string("listbanned")));
    ar = r.get_array();
    o1 = ar[0].get_obj();
    adr = find_value(o1, "address");
    BOOST_CHECK_EQUAL(adr.get_str(), "fe80::202:b3ff:fe1e:8329/128");

    BOOST_CHECK_NO_THROW(CallRPC(std::string("clearbanned")));
    BOOST_CHECK_NO_THROW(r = CallRPC(std::string("setban 2001:db8::/ffff:fffc:0:0:0:0:0:0 add")));
    BOOST_CHECK_NO_THROW(r = CallRPC(std::string("listbanned")));
    ar = r.get_array();
    o1 = ar[0].get_obj();
    adr = find_value(o1, "address");
    BOOST_CHECK_EQUAL(adr.get_str(), "2001:db8::/30");

    BOOST_CHECK_NO_THROW(CallRPC(std::string("clearbanned")));
    BOOST_CHECK_NO_THROW(r = CallRPC(std::string("setban 2001:4d48:ac57:400:cacf:e9ff:fe1d:9c63/128 add")));
    BOOST_CHECK_NO_THROW(r = CallRPC(std::string("listbanned")));
    ar = r.get_array();
    o1 = ar[0].get_obj();
    adr = find_value(o1, "address");
    BOOST_CHECK_EQUAL(adr.get_str(), "2001:4d48:ac57:400:cacf:e9ff:fe1d:9c63/128");
}

BOOST_AUTO_TEST_CASE(rpc_sendrawtransaction_lock)
{
    const std::string rawtx = "0100000001a15d57094aa7a21a28cb20b59aab8fc7d1149a3bdbcddba9c622e4f5f6a99ece010000006c493046022100f93bb0e7d8db7bd46e40132d1f8242026e045f03a0efe71bbb8e3f475e970d790221009337cd7f1f929f00cc6ff01f03729b069a7c21b59b1736ddfee5db5946c5da8c0121033b9b137ee87d5a812d6f506efdd37f0affa7ffc310711c06c7f3e097c9447c52ffffffff0100e1f505000000001976a9140389035a9225b3839e2bbf32d826a1e222031fd888ac00000000";
    BOOST_CHECK_EXCEPTION(
        CallRPC(std::string("sendrawtransaction ") + rawtx),
        std::runtime_error,
        [](const std::runtime_error& e) {
            return std::string(e.what()).find("Missing inputs") != std::string::npos;
        }
    );
}

BOOST_AUTO_TEST_CASE(rpc_dalga2b_treasury_verify_and_getblockindexstats)
{
    // 1. #23f: treasury verify must reject duplicate inputs cleanly via CheckTransaction()
    {
        CMutableTransaction mtxDup;
        mtxDup.nVersion = 2;
        const COutPoint dupOut(GetRandHash(), 0);
        mtxDup.vin.emplace_back(dupOut);
        mtxDup.vin.emplace_back(dupOut);
        mtxDup.vout.emplace_back(1 * COIN, GetScriptForDestination(DecodeDestination(Params().DeveloperFundAddress())));

        const UniValue res = CallRPC("treasury verify " + EncodeHexTx(CTransaction(mtxDup)));
        BOOST_CHECK_EQUAL(find_value(res, "valid").get_bool(), false);
        BOOST_CHECK_EQUAL(find_value(res, "rejectCode").get_str(), "bad-txns-inputs-duplicate");
    }

    // 2. #23c: getblockindexstats computes linear (not quadratic) fees and skips Zero-Coin PoW sentinel txs
    {
        CBlockIndex* pOrigTip = nullptr;
        {
            LOCK(cs_main);
            pOrigTip = chainActive.Tip();
        }
        BOOST_REQUIRE(pOrigTip != nullptr);

        uint256 addedBlockHash;
        CBlockIndex* addedIdx = nullptr;
        struct BlockStatsCleanup {
            CBlockIndex* origTip;
            uint256& hash;
            CBlockIndex*& idx;
            ~BlockStatsCleanup()
            {
                LOCK(cs_main);
                mempool.clear();
                chainActive.SetTip(origTip);
                if (!hash.IsNull()) {
                    mapBlockIndex.erase(hash);
                }
                delete idx;
                idx = nullptr;
            }
        } cleanup{pOrigTip, addedBlockHash, addedIdx};

        CKey kFund;
        kFund.MakeNewKey(true);
        const CScript spk = GetScriptForDestination(kFund.GetPubKey().GetID());

        auto makeParentTx = [&](const uint256& seedHash, CAmount val) -> CTransaction {
            CMutableTransaction mtx;
            mtx.nVersion = 1;
            mtx.vin.emplace_back(COutPoint(seedHash, 0));
            mtx.vout.emplace_back(val, spk);
            return CTransaction(mtx);
        };
        const CTransaction txPrev1 = makeParentTx(GetRandHash(), 5 * COIN);
        const CTransaction txPrev2 = makeParentTx(GetRandHash(), 8 * COIN);

        {
            LOCK(mempool.cs);
            mempool.addUnchecked(txPrev1.GetHash(), CTxMemPoolEntry(txPrev1, 0, GetTime(), 0.0, pOrigTip->nHeight, false, 0, false, 1));
            mempool.addUnchecked(txPrev2.GetHash(), CTxMemPoolEntry(txPrev2, 0, GetTime(), 0.0, pOrigTip->nHeight, false, 0, false, 1));
        }

        CMutableTransaction tx1;
        tx1.nVersion = 1;
        tx1.vin.emplace_back(COutPoint(txPrev1.GetHash(), 0));
        tx1.vout.emplace_back(5 * COIN - 10000, spk); // fee = 10,000 sat

        CMutableTransaction tx2;
        tx2.nVersion = 1;
        tx2.vin.emplace_back(COutPoint(txPrev2.GetHash(), 0));
        tx2.vout.emplace_back(8 * COIN - 20000, spk); // fee = 20,000 sat

        // Build Zero-Coin PoW registration tx using sentinel 0x01:0
        CKey kMiner;
        kMiner.MakeNewKey(true);
        const CPubKey minerPk = kMiner.GetPubKey();
        CBLSSecretKey blsSk;
        blsSk.MakeNewKey();
        const CBLSPubKey blsPk(blsSk);
        CBLSSignature blsPoP;
        BOOST_REQUIRE(blsPoP.SignPoP(blsSk));
        uint32_t zeroNonce = 7;
        CDataStream ssNonce(SER_NETWORK, PROTOCOL_VERSION);
        ssNonce << zeroNonce;
        const uint256 chHash = pOrigTip->GetBlockHash();
        const int64_t zeroLock = pOrigTip->nHeight + 300;
        const CScript zeroSpk = CScript()
            << std::vector<unsigned char>(blsPk.begin(), blsPk.end())
            << std::vector<unsigned char>(blsPoP.begin(), blsPoP.end())
            << OP_2DROP
            << std::vector<unsigned char>(ssNonce.begin(), ssNonce.end())
            << std::vector<unsigned char>(chHash.begin(), chHash.end())
            << std::vector<unsigned char>(minerPk.begin(), minerPk.end())
            << OP_DROP << OP_DROP << OP_DROP
            << zeroLock << OP_CHECKLOCKTIMEVERIFY << OP_DROP
            << OP_DUP << OP_HASH160 << ToByteVector(minerPk.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
        CMutableTransaction mtxZero;
        mtxZero.nVersion = 1;
        mtxZero.vin.emplace_back(COutPoint(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0));
        mtxZero.vout.emplace_back(0, zeroSpk);
        const CTransaction txZero(mtxZero);
        BOOST_REQUIRE(IsZeroCoinPoWTransaction(txZero));

        CMutableTransaction cb;
        cb.vin.emplace_back(COutPoint(), CScript() << (pOrigTip->nHeight + 1) << OP_0);
        cb.vout.emplace_back(0, spk);

        CBlock block;
        block.nVersion = 12;
        block.hashPrevBlock = pOrigTip->GetBlockHash();
        block.nTime = pOrigTip->nTime + 30;
        block.nBits = pOrigTip->nBits;
        block.nNonce = 1;
        block.vtx.push_back(CTransaction(cb));
        block.vtx.push_back(CTransaction(tx1));
        block.vtx.push_back(txZero);
        block.vtx.push_back(CTransaction(tx2));
        block.hashMerkleRoot = BlockMerkleRoot(block);

        CDiskBlockPos pos(0, 65536U);
        BOOST_REQUIRE(WriteBlockToDisk(block, pos));

        addedBlockHash = block.GetHash();
        addedIdx = new CBlockIndex(block);
        addedIdx->nHeight = pOrigTip->nHeight + 1;
        addedIdx->pprev = pOrigTip;
        addedIdx->nFile = pos.nFile;
        addedIdx->nDataPos = pos.nPos;
        addedIdx->nStatus |= BLOCK_HAVE_DATA;
        {
            LOCK(cs_main);
            auto ins = mapBlockIndex.emplace(addedBlockHash, addedIdx);
            addedIdx->phashBlock = &(ins.first->first);
            addedIdx->BuildSkip();
            chainActive.SetTip(addedIdx);
        }

        const UniValue stats = CallRPC(strprintf("getblockindexstats %d 1", addedIdx->nHeight));
        BOOST_CHECK_EQUAL(find_value(stats, "txcount").get_int64(), 3);
        BOOST_CHECK_EQUAL(find_value(stats, "txcount_all").get_int64(), 4);
        BOOST_CHECK_EQUAL(find_value(stats, "ttlfee").get_str(), "0.0003"); // linear: 0.0001 + 0.0002 (not 0.0004)
    }
}

BOOST_AUTO_TEST_CASE(rpc_savemempool)
{
    const fs::path dumpPath = GetDataDir() / "mempool.dat";
    boost::system::error_code ec;
    fs::remove(dumpPath, ec);

    // Fails while mempool is not yet loaded
    mempool.SetIsLoaded(false);
    BOOST_CHECK_THROW(CallRPC("savemempool"), std::runtime_error);

    // Succeeds once mempool is marked loaded and writes mempool.dat
    mempool.SetIsLoaded(true);
    const UniValue res = CallRPC("savemempool");
    BOOST_CHECK_EQUAL(find_value(res, "filename").get_str(), dumpPath.string());
    BOOST_CHECK(fs::exists(dumpPath));

    fs::remove(dumpPath, ec);
}

BOOST_AUTO_TEST_CASE(rpc_testmempoolaccept)
{
    mempool.clear();

    CKey key;
    key.MakeNewKey(true);
    CBasicKeyStore keystore;
    BOOST_REQUIRE(keystore.AddKey(key));
    const CScript spk = GetScriptForDestination(key.GetPubKey().GetID());

    const COutPoint fundingOutpoint(GetRandHash(), 0);
    {
        LOCK(cs_main);
        pcoinsTip->AddCoin(fundingOutpoint, Coin(CTxOut(50 * COIN, spk), 1, false, false), true);
    }

    auto makeSignedTx = [&](const COutPoint& prevout, CAmount inVal, CAmount outVal) -> CTransaction {
        CMutableTransaction mtx;
        mtx.nVersion = 2;
        mtx.vin.emplace_back(prevout);
        mtx.vout.emplace_back(outVal, spk);
        BOOST_REQUIRE(SignSignature(keystore, spk, mtx, 0, inVal, SIGHASH_ALL));
        return CTransaction(mtx);
    };

    // 1. Valid signed tx accepted in dry-run without mutating mempool
    const CTransaction txValid = makeSignedTx(fundingOutpoint, 50 * COIN, 50 * COIN - 100000);
    const UniValue resValid = CallRPC(strprintf("testmempoolaccept [\"%s\"]", EncodeHexTx(txValid)));
    BOOST_REQUIRE(resValid.isArray());
    BOOST_REQUIRE_EQUAL(resValid.size(), 1U);
    BOOST_CHECK_EQUAL(find_value(resValid[0], "txid").get_str(), txValid.GetHash().GetHex());
    BOOST_CHECK_EQUAL(find_value(resValid[0], "wtxid").get_str(), txValid.GetWitnessHash().GetHex());
    BOOST_CHECK_EQUAL(find_value(resValid[0], "allowed").get_bool(), true);
    BOOST_CHECK_GT(find_value(resValid[0], "vsize").get_int64(), 0);
    BOOST_CHECK_EQUAL(AmountFromValue(find_value(find_value(resValid[0], "fees"), "base")), 100000);
    BOOST_CHECK_EQUAL(mempool.size(), 0U);

    // 2. High fee tx exceeds default maxfeerate (0.10 KRISTA/kB), allowed when maxfeerate=0
    const CTransaction txHighFee = makeSignedTx(fundingOutpoint, 50 * COIN, 48 * COIN);
    const UniValue resHigh = CallRPC(strprintf("testmempoolaccept [\"%s\"]", EncodeHexTx(txHighFee)));
    BOOST_REQUIRE(resHigh.isArray());
    BOOST_REQUIRE_EQUAL(resHigh.size(), 1U);
    BOOST_CHECK_EQUAL(find_value(resHigh[0], "allowed").get_bool(), false);
    BOOST_CHECK_EQUAL(find_value(resHigh[0], "reject-reason").get_str(), "max-fee-exceeded");

    const UniValue resHighOverride = CallRPC(strprintf("testmempoolaccept [\"%s\"] 0", EncodeHexTx(txHighFee)));
    BOOST_REQUIRE(resHighOverride.isArray());
    BOOST_REQUIRE_EQUAL(resHighOverride.size(), 1U);
    BOOST_CHECK_EQUAL(find_value(resHighOverride[0], "allowed").get_bool(), true);
    BOOST_CHECK_EQUAL(mempool.size(), 0U);

    // 3. Missing inputs rejected cleanly
    const CTransaction txMissing = makeSignedTx(COutPoint(GetRandHash(), 0), 10 * COIN, 9 * COIN);
    const UniValue resMissing = CallRPC(strprintf("testmempoolaccept [\"%s\"]", EncodeHexTx(txMissing)));
    BOOST_REQUIRE(resMissing.isArray());
    BOOST_REQUIRE_EQUAL(resMissing.size(), 1U);
    BOOST_CHECK_EQUAL(find_value(resMissing[0], "allowed").get_bool(), false);
    BOOST_CHECK_EQUAL(find_value(resMissing[0], "reject-reason").get_str(), "missing-inputs");

    // 4. Invalid hex and empty array throw RPC errors
    BOOST_CHECK_THROW(CallRPC("testmempoolaccept [\"deadbeef\"]"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("testmempoolaccept []"), std::runtime_error);

    {
        LOCK(cs_main);
        pcoinsTip->SpendCoin(fundingOutpoint);
    }
    mempool.clear();
}

BOOST_AUTO_TEST_CASE(rpc_submitpackage_and_estimatesmartfee)
{
    mempool.clear();

    // 1. estimatesmartfee mode & bounds checks
    BOOST_CHECK_THROW(CallRPC("estimatesmartfee 0"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("estimatesmartfee 1009"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("estimatesmartfee 6 INVALID_MODE"), std::runtime_error);
    for (const char* cmd : {"estimatesmartfee 1 CONSERVATIVE", "estimatesmartfee 6 ECONOMICAL", "estimatesmartfee 1008 UNSET"}) {
        const UniValue res = CallRPC(cmd);
        BOOST_REQUIRE(res.isObject());
        BOOST_CHECK(res.exists("feerate"));
        BOOST_CHECK(res.exists("blocks"));
    }

    // 2. submitpackage error handling & valid 1P1C P2A package submission
    BOOST_CHECK_THROW(CallRPC("submitpackage []"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("submitpackage [\"badhex\"]"), std::runtime_error);

    CKey key;
    key.MakeNewKey(true);
    CBasicKeyStore keystore;
    BOOST_REQUIRE(keystore.AddKey(key));
    const CScript spk = GetScriptForDestination(key.GetPubKey().GetID());
    const COutPoint outP(GetRandHash(), 0);
    const COutPoint outC(GetRandHash(), 0);
    {
        LOCK(cs_main);
        pcoinsTip->AddCoin(outP, Coin(CTxOut(50 * COIN, spk), 1, false, false), true);
        pcoinsTip->AddCoin(outC, Coin(CTxOut(10 * COIN, spk), 1, false, false), true);
    }

    CMutableTransaction mtxP;
    mtxP.nVersion = 3;
    mtxP.vin.emplace_back(outP);
    mtxP.vout.emplace_back(50 * COIN, spk);
    mtxP.vout.emplace_back(0, GetPayToAnchorScript());
    BOOST_REQUIRE(SignSignature(keystore, spk, mtxP, 0, 50 * COIN, SIGHASH_ALL));
    const CTransaction txP(mtxP);

    CMutableTransaction mtxC;
    mtxC.nVersion = 3;
    mtxC.vin.emplace_back(COutPoint(txP.GetHash(), 1)); // P2A anchor
    mtxC.vin.emplace_back(outC);
    mtxC.vout.emplace_back(10 * COIN - 50000, spk);
    BOOST_REQUIRE(SignSignature(keystore, spk, mtxC, 1, 10 * COIN, SIGHASH_ALL));
    const CTransaction txC(mtxC);

    // Unsorted order [child, parent] returns package-not-sorted
    const UniValue resUnsorted = CallRPC(strprintf("submitpackage [\"%s\",\"%s\"]", EncodeHexTx(txC), EncodeHexTx(txP)));
    BOOST_CHECK_EQUAL(find_value(resUnsorted, "package_msg").get_str(), "package-not-sorted");

    // Valid order [parent, child] succeeds and adds both to mempool
    const UniValue resOk = CallRPC(strprintf("submitpackage [\"%s\",\"%s\"]", EncodeHexTx(txP), EncodeHexTx(txC)));
    BOOST_CHECK_EQUAL(find_value(resOk, "package_msg").get_str(), "success");
    const UniValue& txResults = find_value(resOk, "tx-results");
    BOOST_REQUIRE(txResults.isObject());
    BOOST_CHECK(txResults.exists(txP.GetWitnessHash().GetHex()));
    BOOST_CHECK(txResults.exists(txC.GetWitnessHash().GetHex()));
    BOOST_CHECK(mempool.exists(txP.GetHash()));
    BOOST_CHECK(mempool.exists(txC.GetHash()));

    mempool.clear();
    {
        LOCK(cs_main);
        pcoinsTip->SpendCoin(outP);
        pcoinsTip->SpendCoin(outC);
    }
}

BOOST_AUTO_TEST_SUITE_END()

#ifdef ENABLE_WALLET
BOOST_FIXTURE_TEST_SUITE(rpc_protx_tests, WalletTestingSetup)

BOOST_AUTO_TEST_CASE(rpc_protx_int_args)
{
    struct ResetDetMN {
        ~ResetDetMN() { deterministicMNManager.reset(); }
    } detMnGuard;
    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));

    UniValue blsRes = CallRPC("protx bls_generate");
    const std::string blsSec = find_value(blsRes.get_obj(), "secret").get_str();
    const std::string blsPub = find_value(blsRes.get_obj(), "public").get_str();
    const std::string ownerAddr = CallRPC("getnewaddress").get_str();
    const std::string dummyHash = "0000000000000000000000000000000000000000000000000000000000000001";

    // CLI string integer parameters for register must parse cleanly
    BOOST_CHECK_EXCEPTION(
        CallRPC("protx register " + dummyHash + " 0 127.0.0.1:27999 " + ownerAddr + " " + blsPub + " " + ownerAddr + " 10001 " + ownerAddr),
        std::runtime_error,
        [](const std::runtime_error& e) {
            return std::string(e.what()).find("operatorReward must be 0..10000 (bps)") != std::string::npos;
        }
    );
    BOOST_CHECK_EXCEPTION(
        CallRPC("protx register " + dummyHash + " abc 127.0.0.1:27999 " + ownerAddr + " " + blsPub + " " + ownerAddr + " 0 " + ownerAddr),
        std::runtime_error,
        [](const std::runtime_error& e) {
            return std::string(e.what()).find("Invalid integer for collateralIndex") != std::string::npos;
        }
    );
    BOOST_CHECK_EXCEPTION(
        CallRPC("protx register " + dummyHash + " -1 127.0.0.1:27999 " + ownerAddr + " " + blsPub + " " + ownerAddr + " 0 " + ownerAddr),
        std::runtime_error,
        [](const std::runtime_error& e) {
            return std::string(e.what()).find("Invalid collateralIndex") != std::string::npos;
        }
    );
    BOOST_CHECK_EXCEPTION(
        CallRPC("protx register " + dummyHash + " 0 127.0.0.1:27999 " + ownerAddr + " " + blsPub + " " + ownerAddr + " xyz " + ownerAddr),
        std::runtime_error,
        [](const std::runtime_error& e) {
            return std::string(e.what()).find("Invalid integer for operatorReward") != std::string::npos;
        }
    );

    // Direct JSON-RPC integer invocation remains supported
    JSONRPCRequest directReq;
    directReq.strMethod = "protx";
    directReq.fHelp = false;
    directReq.params = UniValue(UniValue::VARR);
    directReq.params.push_back("register");
    directReq.params.push_back(dummyHash);
    directReq.params.push_back(0);
    directReq.params.push_back("127.0.0.1:27999");
    directReq.params.push_back(ownerAddr);
    directReq.params.push_back(blsPub);
    directReq.params.push_back(ownerAddr);
    directReq.params.push_back(10001);
    directReq.params.push_back(ownerAddr);
    BOOST_REQUIRE(tableRPC["protx"]);
    BOOST_CHECK_EXCEPTION(
        (*tableRPC["protx"]->actor)(directReq),
        UniValue,
        [](const UniValue& objErr) {
            return find_value(objErr, "message").get_str().find("operatorReward must be 0..10000 (bps)") != std::string::npos;
        }
    );

    // CLI string integer parameters for revoke
    BOOST_CHECK_EXCEPTION(
        CallRPC("protx revoke " + dummyHash + " " + blsSec + " 0"),
        std::runtime_error,
        [](const std::runtime_error& e) {
            return std::string(e.what()).find("reason must be 1..65535") != std::string::npos;
        }
    );
    BOOST_CHECK_EXCEPTION(
        CallRPC("protx revoke " + dummyHash + " " + blsSec + " bad"),
        std::runtime_error,
        [](const std::runtime_error& e) {
            return std::string(e.what()).find("Invalid integer for reason") != std::string::npos;
        }
    );

    // String args at indices 2 and 3 in update_service must stay strings without parse failures
    BOOST_CHECK_EXCEPTION(
        CallRPC("protx update_service " + dummyHash + " 127.0.0.1:27999 " + blsSec),
        std::runtime_error,
        [](const std::runtime_error& e) {
            return std::string(e.what()).find("ProTx not found") != std::string::npos;
        }
    );
}

BOOST_AUTO_TEST_CASE(rpc_batch_limit_parse_and_validaterange_tests)
{
    UniValue oversizedBatch(UniValue::VARR);
    for (int i = 0; i < 1001; ++i) {
        oversizedBatch.push_back(UniValue(UniValue::VOBJ));
    }
    BOOST_CHECK_THROW(JSONRPCExecBatch(oversizedBatch), UniValue);

    UniValue obj(UniValue::VOBJ);
    obj.pushKV("num", 42);
    obj.pushKV("str", "not_a_num");
    obj.pushKV("flag", UniValue(true));
    BOOST_CHECK_EQUAL(ParseInt(obj, "num"), 42);
    BOOST_CHECK_THROW(ParseInt(obj, "str"), UniValue);
    BOOST_CHECK_EQUAL(ParseBool(obj, "flag"), true);
    BOOST_CHECK_THROW(ParseBool(obj, "num"), UniValue);

    int hStart = 0, hEnd = 0;
    UniValue negParams(UniValue::VARR);
    negParams.push_back(-1);
    negParams.push_back(1);
    BOOST_CHECK_THROW(validaterange(negParams, hStart, hEnd), UniValue);

    UniValue overflowParams(UniValue::VARR);
    overflowParams.push_back(0);
    overflowParams.push_back(std::numeric_limits<int>::max());
    BOOST_CHECK_THROW(validaterange(overflowParams, hStart, hEnd), UniValue);
}

BOOST_AUTO_TEST_CASE(http_host_header_rebinding_test)
{
    BOOST_CHECK(IsAllowedHTTPRequestHost("localhost"));
    BOOST_CHECK(IsAllowedHTTPRequestHost("LOCALHOST:27998"));
    BOOST_CHECK(IsAllowedHTTPRequestHost("127.0.0.1"));
    BOOST_CHECK(IsAllowedHTTPRequestHost("127.0.0.1:27998"));
    BOOST_CHECK(IsAllowedHTTPRequestHost("[::1]"));
    BOOST_CHECK(IsAllowedHTTPRequestHost("[::1]:27998"));
    BOOST_CHECK(IsAllowedHTTPRequestHost("168.119.227.178:27998"));

    BOOST_CHECK(!IsAllowedHTTPRequestHost(""));
    BOOST_CHECK(!IsAllowedHTTPRequestHost("evil.com"));
    BOOST_CHECK(!IsAllowedHTTPRequestHost("evil.com:27998"));
    BOOST_CHECK(!IsAllowedHTTPRequestHost("localhost.evil.com"));
    BOOST_CHECK(!IsAllowedHTTPRequestHost("evil.localhost:27998"));
    BOOST_CHECK(!IsAllowedHTTPRequestHost("user@127.0.0.1"));
    BOOST_CHECK(!IsAllowedHTTPRequestHost("localhost/admin"));
    BOOST_CHECK(!IsAllowedHTTPRequestHost("localhost?x=1"));
    BOOST_CHECK(!IsAllowedHTTPRequestHost("127.0.0.1,evil.com"));
    BOOST_CHECK(!IsAllowedHTTPRequestHost("[::1"));
    BOOST_CHECK(!IsAllowedHTTPRequestHost("[127.0.0.1]"));
    BOOST_CHECK(!IsAllowedHTTPRequestHost("127.0.0.1:99999"));

    const bool hadRpcBind = mapMultiArgs.count("-rpcbind") > 0;
    std::vector<std::string> prevRpcBind;
    if (hadRpcBind) prevRpcBind = mapMultiArgs["-rpcbind"];
    mapMultiArgs["-rpcbind"] = {"my-node.internal:27998"};
    BOOST_CHECK(IsAllowedHTTPRequestHost("my-node.internal:27998"));
    BOOST_CHECK(IsAllowedHTTPRequestHost("my-node.internal"));
    BOOST_CHECK(!IsAllowedHTTPRequestHost("other.internal"));
    if (hadRpcBind) mapMultiArgs["-rpcbind"] = prevRpcBind;
    else mapMultiArgs.erase("-rpcbind");
}

BOOST_AUTO_TEST_CASE(wave3c_http_origin_univalue_cookie_regressions)
{
    // 1. IsAllowedRPCOriginHost rejects external public IP literals unless explicitly bound via -rpcbind
    BOOST_CHECK(IsAllowedRPCOriginHost("localhost"));
    BOOST_CHECK(IsAllowedRPCOriginHost("LOCALHOST:27998"));
    BOOST_CHECK(IsAllowedRPCOriginHost("127.0.0.1"));
    BOOST_CHECK(IsAllowedRPCOriginHost("127.0.0.1:27998"));
    BOOST_CHECK(IsAllowedRPCOriginHost("[::1]"));
    BOOST_CHECK(IsAllowedRPCOriginHost("[::1]:27998"));
    BOOST_CHECK(!IsAllowedRPCOriginHost("168.119.227.178:27998"));
    BOOST_CHECK(!IsAllowedRPCOriginHost("8.8.8.8"));
    BOOST_CHECK(!IsAllowedRPCOriginHost("evil.com"));

    {
        const bool hadRpcBind = mapMultiArgs.count("-rpcbind") > 0;
        std::vector<std::string> prevRpcBind;
        if (hadRpcBind) prevRpcBind = mapMultiArgs["-rpcbind"];
        mapMultiArgs["-rpcbind"] = {"my-node.internal:27998", "168.119.227.178:27998"};
        BOOST_CHECK(IsAllowedRPCOriginHost("my-node.internal:27998"));
        BOOST_CHECK(IsAllowedRPCOriginHost("168.119.227.178:27998"));
        BOOST_CHECK(!IsAllowedRPCOriginHost("95.217.188.96:27998"));
        if (hadRpcBind) mapMultiArgs["-rpcbind"] = prevRpcBind;
        else mapMultiArgs.erase("-rpcbind");
    }

    // 2. UniValue::read bounds on exact non-NUL-terminated character arrays
    auto parseExact = [](const std::string& rawStr) -> bool {
        std::vector<char> exact(rawStr.begin(), rawStr.end());
        UniValue v;
        return v.read(exact.empty() ? "" : exact.data(), exact.size());
    };
    BOOST_CHECK(!parseExact("-"));
    BOOST_CHECK(parseExact("0"));
    BOOST_CHECK(parseExact("-0"));
    BOOST_CHECK(!parseExact("01"));
    BOOST_CHECK(!parseExact("-01"));
    BOOST_CHECK(parseExact("123"));
    BOOST_CHECK(parseExact("-0.5"));

    // 3. Auth cookie 0600 creation, symlink rejection, and DeleteAuthCookie cleanup
    const fs::path tmpDir = GetDataDir() / ("wave3c_cookie_" + GetRandHash().GetHex().substr(0, 10));
    fs::create_directories(tmpDir);
    const fs::path cookiePath = tmpDir / ".cookie";
    const bool hadCookieArg = mapArgs.count("-rpccookiefile") > 0;
    const std::string prevCookieArg = hadCookieArg ? mapArgs["-rpccookiefile"] : "";
    struct CookieTestCleanup {
        fs::path dir;
        bool hadArg;
        std::string prevArg;
        ~CookieTestCleanup()
        {
            if (hadArg) mapArgs["-rpccookiefile"] = prevArg;
            else mapArgs.erase("-rpccookiefile");
            boost::system::error_code ec;
            fs::remove_all(dir, ec);
        }
    } cleanupGuard{tmpDir, hadCookieArg, prevCookieArg};

    mapArgs["-rpccookiefile"] = cookiePath.string();
#ifndef WIN32
    const mode_t prevUmask = ::umask(0000);
    struct UmaskRestore {
        mode_t m;
        ~UmaskRestore() { ::umask(m); }
    } umaskGuard{prevUmask};
#endif
    std::string generatedCookie;
    BOOST_REQUIRE(GenerateAuthCookie(&generatedCookie));
    BOOST_CHECK(fs::exists(cookiePath));
#ifndef WIN32
    struct stat st{};
    BOOST_REQUIRE_EQUAL(::stat(cookiePath.string().c_str(), &st), 0);
    BOOST_CHECK_EQUAL(static_cast<unsigned int>(st.st_mode & 0777), 0600U);
#endif
    std::string readCookie;
    BOOST_REQUIRE(GetAuthCookie(&readCookie));
    BOOST_CHECK_EQUAL(readCookie, generatedCookie);

    DeleteAuthCookie();
    BOOST_CHECK(!fs::exists(cookiePath));

#ifndef WIN32
    const fs::path symlinkTarget = tmpDir / "target.txt";
    fs::create_symlink(symlinkTarget, cookiePath);
    std::string dummyCookie;
    BOOST_CHECK(!GenerateAuthCookie(&dummyCookie));
    BOOST_CHECK(!fs::exists(symlinkTarget));
#endif
}

BOOST_AUTO_TEST_CASE(rpc_help_examples_port_test)
{
    const std::string defaultRpcUrl = "http://127.0.0.1:" + std::to_string(BaseParams().RPCPort()) + "/";
    const std::string getinfoEx = HelpExampleRpc("getinfo", "");
    BOOST_CHECK(getinfoEx.find("__RPCPORT") == std::string::npos);
    BOOST_CHECK(getinfoEx.find(defaultRpcUrl) != std::string::npos);

    const bool hadRpcPort = mapArgs.count("-rpcport") > 0;
    const std::string prevRpcPort = hadRpcPort ? mapArgs["-rpcport"] : "";
    mapArgs["-rpcport"] = "27998";
    const std::string customEx = HelpExampleRpc("getinfo", "");
    BOOST_CHECK(customEx.find("http://127.0.0.1:27998/") != std::string::npos);
    if (hadRpcPort) mapArgs["-rpcport"] = prevRpcPort;
    else mapArgs.erase("-rpcport");

    const std::vector<std::string> commands = tableRPC.listCommands();
    BOOST_CHECK(!commands.empty());
    for (const std::string& cmd : commands) {
        const std::string helpText = tableRPC.help(cmd);
        BOOST_CHECK_MESSAGE(helpText.find("__RPCPORT") == std::string::npos,
                            "Unexpanded __RPCPORT placeholder in help for: " + cmd);
        BOOST_CHECK_MESSAGE(helpText.find("__PORT_") == std::string::npos,
                            "Unexpanded __PORT_ placeholder in help for: " + cmd);
    }

    const std::string p2pPortStr = std::to_string(Params().GetDefaultPort());
    for (const std::string& netCmd : {"addnode", "disconnectnode", "getaddednodeinfo"}) {
        const std::string netHelp = tableRPC.help(netCmd);
        BOOST_CHECK_MESSAGE(netHelp.find(p2pPortStr) != std::string::npos,
                            "Missing resolved P2P port in help for: " + netCmd);
        BOOST_CHECK_MESSAGE(netHelp.find("8333") == std::string::npos,
                            "Stale Bitcoin port 8333 in help for: " + netCmd);
    }
}

BOOST_AUTO_TEST_CASE(rpc_overflow_and_timer_cancel_guards)
{
    // Safe even when no timer matches
    BOOST_CHECK_NO_THROW(RPCCancelLater("nonexistent_rpc_timer"));

    // Signed integer overflow and invalid bounds checks in getfeeinfo
    BOOST_CHECK_THROW(CallRPC("getfeeinfo 0"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("getfeeinfo -1"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("getfeeinfo -2147483648"), std::runtime_error);

    // generate handles 0 cleanly and rejects negative / overflow counts
    const UniValue genZero = CallRPC("generate 0");
    BOOST_CHECK(genZero.isArray() && genZero.empty());
    BOOST_CHECK_THROW(CallRPC("generate -1"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("generate 2147483647"), std::runtime_error);
}

static UniValue CallRPCParams(const std::string& method, const UniValue& params)
{
    JSONRPCRequest request;
    request.strMethod = method;
    request.params = params;
    request.fHelp = false;
    BOOST_REQUIRE(tableRPC[method]);
    try {
        return (*tableRPC[method]->actor)(request);
    } catch (const UniValue& objError) {
        throw std::runtime_error(find_value(objError, "message").get_str());
    }
}

static std::pair<std::string, std::string> NewBech32AddrAndPubKey()
{
    UniValue params(UniValue::VARR);
    params.push_back("");
    params.push_back("bech32");
    const std::string addr = CallRPCParams("getnewaddress", params).get_str();
    const std::string pubHex = find_value(CallRPC("validateaddress " + addr), "pubkey").get_str();
    BOOST_REQUIRE_EQUAL(pubHex.size(), 66U);
    return {addr, pubHex};
}

static void InitCompressedHDWalletForTest()
{
    BOOST_REQUIRE(pwalletMain != nullptr);
    LOCK2(cs_main, pwalletMain->cs_wallet);
    pwalletMain->SetMinVersion(FEATURE_PRE_SPLIT_KEYPOOL);
    pwalletMain->SetupSPKM(false);
}

BOOST_AUTO_TEST_CASE(rpc_sharedmn_vault_musig2_and_ctv_exit_e2e)
{
    InitCompressedHDWalletForTest();
    const auto p1 = NewBech32AddrAndPubKey();
    const auto p2 = NewBech32AddrAndPubKey();
    const auto p3 = NewBech32AddrAndPubKey();
    const std::string& addr1 = p1.first;
    const std::string& addr2 = p2.first;
    const std::string& addr3 = p3.first;
    const std::string& pk1 = p1.second;
    const std::string& pk2 = p2.second;
    const std::string& pk3 = p3.second;

    UniValue participants(UniValue::VARR);
    auto makePart = [](const std::string& pk, const std::string& addr, int bps) {
        UniValue p(UniValue::VOBJ);
        p.push_back(Pair("pubkey", pk));
        p.push_back(Pair("payout", addr));
        p.push_back(Pair("share_bps", bps));
        return p;
    };
    participants.push_back(makePart(pk1, addr1, 5000));
    participants.push_back(makePart(pk2, addr2, 3000));
    participants.push_back(makePart(pk3, addr3, 2000));

    // 1. Derive trustless vault via sharedmn create_vault & verify via sharedmn verify_vault
    UniValue createParams(UniValue::VARR);
    createParams.push_back("create_vault");
    createParams.push_back("trustless");
    createParams.push_back(43200);
    createParams.push_back(2);
    createParams.push_back(participants);
    const UniValue vaultTrustless = CallRPCParams("sharedmn", createParams);

    const std::string tapAddr = find_value(vaultTrustless, "taprootAddress").get_str();
    const std::string merkleRootHex = find_value(vaultTrustless, "merkleRoot").get_str();
    const std::string outputPkHex = find_value(vaultTrustless, "outputPubKey").get_str();
    const std::string tapSpkHex = find_value(vaultTrustless, "taprootScriptPubKey").get_str();
    BOOST_CHECK(!tapAddr.empty());
    BOOST_CHECK_EQUAL(find_value(vaultTrustless, "mode").get_str(), "trustless");
    BOOST_CHECK_EQUAL(find_value(vaultTrustless, "payees").get_array().size(), 3U);

    UniValue verifyParams(UniValue::VARR);
    verifyParams.push_back("verify_vault");
    verifyParams.push_back("trustless");
    verifyParams.push_back(43200);
    verifyParams.push_back(2);
    verifyParams.push_back(participants);
    verifyParams.push_back(tapAddr);
    const UniValue verifyOk = CallRPCParams("sharedmn", verifyParams);
    BOOST_CHECK(find_value(verifyOk, "valid").get_bool());
    BOOST_CHECK(find_value(verifyOk, "addressMatched").get_bool());

    // Consortium mode derives distinct NUMS vault and verify detects address mismatch against trustless addr
    UniValue verifyMismatchParams(UniValue::VARR);
    verifyMismatchParams.push_back("verify_vault");
    verifyMismatchParams.push_back("consortium");
    verifyMismatchParams.push_back(43200);
    verifyMismatchParams.push_back(2);
    verifyMismatchParams.push_back(participants);
    verifyMismatchParams.push_back(tapAddr);
    const UniValue verifyBad = CallRPCParams("sharedmn", verifyMismatchParams);
    BOOST_CHECK(!find_value(verifyBad, "valid").get_bool());
    BOOST_CHECK(!find_value(verifyBad, "addressMatched").get_bool());
    BOOST_CHECK(find_value(verifyBad, "taprootAddress").get_str() != tapAddr);

    // 2. MuSig2 keyagg & 3-of-3 Taproot-tweaked signing (with intentionally reversed key order)
    UniValue pksUnsorted(UniValue::VARR);
    pksUnsorted.push_back(pk3);
    pksUnsorted.push_back(pk1);
    pksUnsorted.push_back(pk2);

    UniValue keyaggParams(UniValue::VARR);
    keyaggParams.push_back("keyagg");
    keyaggParams.push_back(pksUnsorted);
    keyaggParams.push_back(merkleRootHex);
    const UniValue keyaggRes = CallRPCParams("musig2", keyaggParams);
    BOOST_CHECK_EQUAL(find_value(keyaggRes, "tweakedOutputPubKey").get_str(), outputPkHex);
    BOOST_CHECK_EQUAL(find_value(keyaggRes, "taprootAddress").get_str(), tapAddr);

    const uint256 msg32Hash = GetRandHash();
    const std::string msg32 = HexStr(msg32Hash.begin(), msg32Hash.end());
    std::vector<std::string> signerPks = {pk3, pk1, pk2};
    std::vector<std::string> handles(3);
    UniValue pubNonces(UniValue::VARR);
    for (size_t i = 0; i < 3; ++i) {
        UniValue ngParams(UniValue::VARR);
        ngParams.push_back("nonce_gen");
        ngParams.push_back(signerPks[i]);
        ngParams.push_back(msg32);
        ngParams.push_back(pksUnsorted);
        ngParams.push_back(merkleRootHex);
        const UniValue ngRes = CallRPCParams("musig2", ngParams);
        handles[i] = find_value(ngRes, "nonceHandle").get_str();
        pubNonces.push_back(find_value(ngRes, "pubNonce").get_str());
    }

    UniValue partialSigs(UniValue::VARR);
    for (size_t i = 0; i < 3; ++i) {
        UniValue psParams(UniValue::VARR);
        psParams.push_back("partial_sign");
        psParams.push_back(handles[i]);
        psParams.push_back(signerPks[i]);
        psParams.push_back(msg32);
        psParams.push_back(pksUnsorted);
        psParams.push_back(pubNonces);
        psParams.push_back(merkleRootHex);
        const UniValue psRes = CallRPCParams("musig2", psParams);
        partialSigs.push_back(find_value(psRes, "partialSig").get_str());
    }

    // SecNonce handle must be permanently scrubbed after first partial_sign attempt
    {
        UniValue reuseParams(UniValue::VARR);
        reuseParams.push_back("partial_sign");
        reuseParams.push_back(handles[0]);
        reuseParams.push_back(signerPks[0]);
        reuseParams.push_back(msg32);
        reuseParams.push_back(pksUnsorted);
        reuseParams.push_back(pubNonces);
        reuseParams.push_back(merkleRootHex);
        BOOST_CHECK_THROW(CallRPCParams("musig2", reuseParams), std::runtime_error);
    }

    UniValue aggParams(UniValue::VARR);
    aggParams.push_back("aggregate");
    aggParams.push_back(pksUnsorted);
    aggParams.push_back(pubNonces);
    aggParams.push_back(msg32);
    aggParams.push_back(partialSigs);
    aggParams.push_back(merkleRootHex);
    const UniValue aggRes = CallRPCParams("musig2", aggParams);
    BOOST_CHECK(find_value(aggRes, "valid").get_bool());
    BOOST_CHECK_EQUAL(find_value(aggRes, "pubKey").get_str(), outputPkHex);
    const std::vector<unsigned char> aggSigBytes = ParseHex(find_value(aggRes, "signature").get_str());
    BOOST_REQUIRE_EQUAL(aggSigBytes.size(), 64U);
    const CXOnlyPubKey outXOnly(ParseHex(outputPkHex));
    BOOST_CHECK(outXOnly.VerifySchnorr(msg32Hash, aggSigBytes));

    // 3. Unilateral OP_CTV + CSV exit build (offline requires explicit admin_m, online probes omitted admin_m) & VerifyScript
    const uint256 colHash = GetRandHash();
    const CAmount colAmount = CMasternode::GetMasternodeNodeCollateral(0);
    const CAmount refundFeeSat = 100000;

    // L-2: Omitting admin_m when collateral UTXO is offline (not in UTXO set) must throw
    UniValue ctvParamsOfflineOmitted(UniValue::VARR);
    ctvParamsOfflineOmitted.push_back("build_ctv_exit");
    ctvParamsOfflineOmitted.push_back(colHash.ToString());
    ctvParamsOfflineOmitted.push_back(0);
    ctvParamsOfflineOmitted.push_back(43200);
    ctvParamsOfflineOmitted.push_back(participants);
    ctvParamsOfflineOmitted.push_back(refundFeeSat);
    ctvParamsOfflineOmitted.push_back(false);
    BOOST_CHECK_THROW(CallRPCParams("sharedmn", ctvParamsOfflineOmitted), std::runtime_error);

    // Offline build with explicit admin_m succeeds unsigned when sign_with_wallet=false
    UniValue ctvParamsUnsigned(UniValue::VARR);
    ctvParamsUnsigned.push_back("build_ctv_exit");
    ctvParamsUnsigned.push_back(colHash.ToString());
    ctvParamsUnsigned.push_back(0);
    ctvParamsUnsigned.push_back(43200);
    ctvParamsUnsigned.push_back(2);
    ctvParamsUnsigned.push_back(participants);
    ctvParamsUnsigned.push_back(refundFeeSat);
    ctvParamsUnsigned.push_back(false);
    const UniValue ctvUnsigned = CallRPCParams("sharedmn", ctvParamsUnsigned);
    BOOST_CHECK(!find_value(ctvUnsigned, "signed").get_bool());

    // L-2: When collateral UTXO exists on-chain, omitting admin_m probes and recovers the exact vault
    {
        const std::vector<unsigned char> probeTapSpkBytes = ParseHex(tapSpkHex);
        const CScript probeTapSpk(probeTapSpkBytes.begin(), probeTapSpkBytes.end());
        const COutPoint probeOut(colHash, 0);
        {
            LOCK(cs_main);
            BOOST_REQUIRE(pcoinsTip != nullptr);
            pcoinsTip->AddCoin(probeOut, Coin(CTxOut(colAmount, probeTapSpk), 100, false, false), true);
        }
        const UniValue ctvOnlineProbe = CallRPCParams("sharedmn", ctvParamsOfflineOmitted);
        BOOST_CHECK_EQUAL(find_value(ctvOnlineProbe, "taprootAddress").get_str(), tapAddr);
        {
            LOCK(cs_main);
            pcoinsTip->SpendCoin(probeOut);
        }
    }

    UniValue ctvParamsSigned(UniValue::VARR);
    ctvParamsSigned.push_back("build_ctv_exit");
    ctvParamsSigned.push_back(colHash.ToString());
    ctvParamsSigned.push_back(0);
    ctvParamsSigned.push_back(43200);
    ctvParamsSigned.push_back(2);
    ctvParamsSigned.push_back(participants);
    ctvParamsSigned.push_back(refundFeeSat);
    ctvParamsSigned.push_back(true);
    const UniValue ctvSigned = CallRPCParams("sharedmn", ctvParamsSigned);
    BOOST_CHECK(find_value(ctvSigned, "signed").get_bool());
    BOOST_CHECK_EQUAL(find_value(ctvSigned, "taprootAddress").get_str(), tapAddr);

    CTransaction txExit;
    BOOST_REQUIRE(DecodeHexTx(txExit, find_value(ctvSigned, "hex").get_str()));
    BOOST_CHECK_EQUAL(txExit.nVersion, 2);
    BOOST_REQUIRE_EQUAL(txExit.vin.size(), 1U);
    BOOST_CHECK(txExit.vin[0].prevout.hash == colHash);
    BOOST_CHECK_EQUAL(txExit.vin[0].prevout.n, 0U);
    BOOST_CHECK_EQUAL(txExit.vin[0].nSequence, 43200U);
    BOOST_CHECK_EQUAL(txExit.GetValueOut(), colAmount - refundFeeSat);

    const std::vector<unsigned char> tapSpkBytes = ParseHex(tapSpkHex);
    const CScript tapSpk(tapSpkBytes.begin(), tapSpkBytes.end());
    PrecomputedTransactionData precomExit(txExit);
    precomExit.Init(txExit, {CTxOut(colAmount, tapSpk)});
    ScriptError exitSer = SCRIPT_ERR_UNKNOWN_ERROR;
    BOOST_CHECK(VerifyScript(txExit.vin[0].scriptSig,
                             tapSpk,
                             &txExit.vin[0].scriptWitness,
                             STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_SIGPUSHONLY,
                             TransactionSignatureChecker(&txExit, 0, colAmount, precomExit),
                             &exitSer));
}

BOOST_AUTO_TEST_CASE(rpc_sharedmn_coop_exit_musig2_e2e)
{
    InitCompressedHDWalletForTest();
    const auto p1 = NewBech32AddrAndPubKey();
    const auto p2 = NewBech32AddrAndPubKey();
    const auto p3 = NewBech32AddrAndPubKey();

    UniValue participants(UniValue::VARR);
    auto makePart = [](const std::string& pk, const std::string& addr, int bps) {
        UniValue p(UniValue::VOBJ);
        p.push_back(Pair("pubkey", pk));
        p.push_back(Pair("payout", addr));
        p.push_back(Pair("share_bps", bps));
        return p;
    };
    participants.push_back(makePart(p1.second, p1.first, 5000));
    participants.push_back(makePart(p2.second, p2.first, 3000));
    participants.push_back(makePart(p3.second, p3.first, 2000));

    // 1. Derive trustless vault (default collateral + default refund fee) and fund it on-chain
    UniValue createParams(UniValue::VARR);
    createParams.push_back("create_vault");
    createParams.push_back("trustless");
    createParams.push_back(43200);
    createParams.push_back(2);
    createParams.push_back(participants);
    const UniValue vault = CallRPCParams("sharedmn", createParams);
    const std::string tapAddr = find_value(vault, "taprootAddress").get_str();
    const std::string merkleRootHex = find_value(vault, "merkleRoot").get_str();
    const CAmount colAmount = find_value(vault, "collateralAmountSat").get_int64();
    const CAmount refundFee = find_value(vault, "refundFeeSat").get_int64();
    const std::vector<unsigned char> tapSpkBytes = ParseHex(find_value(vault, "taprootScriptPubKey").get_str());
    const CScript tapSpk(tapSpkBytes.begin(), tapSpkBytes.end());

    const COutPoint colOut(GetRandHash(), 0);
    struct CoinCleanup {
        COutPoint out;
        ~CoinCleanup()
        {
            LOCK(cs_main);
            if (pcoinsTip) pcoinsTip->SpendCoin(out);
        }
    } coinCleanup{colOut};
    {
        LOCK(cs_main);
        BOOST_REQUIRE(pcoinsTip != nullptr);
        pcoinsTip->AddCoin(colOut, Coin(CTxOut(colAmount, tapSpk), 1, false, false), true);
    }

    auto makeExitParams = [&](const std::string& cmd, int adminM) {
        UniValue p(UniValue::VARR);
        p.push_back(cmd);
        p.push_back(colOut.hash.ToString());
        p.push_back(static_cast<int>(colOut.n));
        p.push_back(43200);
        p.push_back(adminM);
        p.push_back(participants);
        return p;
    };

    // 2. Build unsigned cooperative exit; outputs must match the CTV exit template byte-for-byte
    const UniValue coop = CallRPCParams("sharedmn", makeExitParams("build_coop_exit", 2));
    BOOST_CHECK_EQUAL(find_value(coop, "taprootAddress").get_str(), tapAddr);
    BOOST_CHECK_EQUAL(find_value(coop, "requiredSigners").get_int(), 3);
    BOOST_CHECK_EQUAL(find_value(coop, "merkleRoot").get_str(), merkleRootHex);
    BOOST_CHECK_EQUAL(find_value(coop, "feeSat").get_int64(), refundFee);
    const std::string coopHex = find_value(coop, "hex").get_str();
    const std::string msgHex = find_value(coop, "keyPathMsgHash").get_str();
    BOOST_REQUIRE_EQUAL(msgHex.size(), 64U);

    CTransaction txCoopUnsigned;
    BOOST_REQUIRE(DecodeHexTx(txCoopUnsigned, coopHex, true));
    BOOST_REQUIRE_EQUAL(txCoopUnsigned.vin.size(), 1U);
    BOOST_CHECK(txCoopUnsigned.vin[0].prevout == colOut);
    BOOST_CHECK_EQUAL(txCoopUnsigned.vin[0].nSequence, sharedmn::COOP_EXIT_SEQUENCE);
    BOOST_CHECK_EQUAL(txCoopUnsigned.GetValueOut(), colAmount - refundFee);

    UniValue ctvParams = makeExitParams("build_ctv_exit", 2);
    ctvParams.push_back(refundFee);
    ctvParams.push_back(false);
    const UniValue ctv = CallRPCParams("sharedmn", ctvParams);
    CTransaction txCtv;
    BOOST_REQUIRE(DecodeHexTx(txCtv, find_value(ctv, "hex").get_str(), true));
    BOOST_REQUIRE_EQUAL(txCtv.vout.size(), txCoopUnsigned.vout.size());
    for (size_t i = 0; i < txCtv.vout.size(); ++i) {
        BOOST_CHECK(txCtv.vout[i] == txCoopUnsigned.vout[i]);
    }

    // Wrong admin_m derives a different vault -> must be rejected; consortium vaults have no key path
    BOOST_CHECK_THROW(CallRPCParams("sharedmn", makeExitParams("build_coop_exit", 3)), std::runtime_error);
    {
        std::vector<sharedmn::SharedMNParticipant> parts(3);
        const std::vector<std::pair<std::string, std::string>> raw = {{p1.second, p1.first}, {p2.second, p2.first}, {p3.second, p3.first}};
        const uint16_t bps[3] = {5000, 3000, 2000};
        for (size_t i = 0; i < 3; ++i) {
            const std::vector<unsigned char> pkBytes = ParseHex(raw[i].first);
            parts[i].controlPubKey = CPubKey(pkBytes.begin(), pkBytes.end());
            parts[i].nShareBps = bps[i];
            parts[i].payoutScript = GetScriptForDestination(DecodeDestination(raw[i].second));
        }
        sharedmn::SharedMNVault consVault;
        std::string err;
        BOOST_REQUIRE_MESSAGE(sharedmn::DeriveSharedMNVault(sharedmn::VaultMode::CONSORTIUM, 43200, 2, colAmount, refundFee, parts, consVault, err), err);
        CMutableTransaction consTx;
        uint256 consHash;
        BOOST_CHECK(!sharedmn::BuildCoopExitTransaction(consVault, colOut, consTx, consHash, err));
    }

    // 3. 3-of-3 MuSig2 key-path signing round over keyPathMsgHash (reversed signer order on purpose)
    UniValue pksUnsorted(UniValue::VARR);
    pksUnsorted.push_back(p3.second);
    pksUnsorted.push_back(p1.second);
    pksUnsorted.push_back(p2.second);
    const std::vector<std::string> signerPks = {p3.second, p1.second, p2.second};
    std::vector<std::string> handles(3);
    UniValue pubNonces(UniValue::VARR);
    for (size_t i = 0; i < 3; ++i) {
        UniValue ng(UniValue::VARR);
        ng.push_back("nonce_gen");
        ng.push_back(signerPks[i]);
        ng.push_back(msgHex);
        ng.push_back(pksUnsorted);
        ng.push_back(merkleRootHex);
        const UniValue r = CallRPCParams("musig2", ng);
        handles[i] = find_value(r, "nonceHandle").get_str();
        pubNonces.push_back(find_value(r, "pubNonce").get_str());
    }
    UniValue partialSigs(UniValue::VARR);
    for (size_t i = 0; i < 3; ++i) {
        UniValue ps(UniValue::VARR);
        ps.push_back("partial_sign");
        ps.push_back(handles[i]);
        ps.push_back(signerPks[i]);
        ps.push_back(msgHex);
        ps.push_back(pksUnsorted);
        ps.push_back(pubNonces);
        ps.push_back(merkleRootHex);
        partialSigs.push_back(find_value(CallRPCParams("musig2", ps), "partialSig").get_str());
    }
    UniValue agg(UniValue::VARR);
    agg.push_back("aggregate");
    agg.push_back(pksUnsorted);
    agg.push_back(pubNonces);
    agg.push_back(msgHex);
    agg.push_back(partialSigs);
    agg.push_back(merkleRootHex);
    const UniValue aggRes = CallRPCParams("musig2", agg);
    BOOST_REQUIRE(find_value(aggRes, "valid").get_bool());
    const std::string sigHex = find_value(aggRes, "signature").get_str();
    BOOST_REQUIRE_EQUAL(sigHex.size(), 128U);

    // 4. Tampered signature and tampered outputs must be rejected by finalize_coop_exit
    {
        std::string badSig = sigHex;
        badSig[0] = (badSig[0] == '0') ? '1' : '0';
        UniValue fp(UniValue::VARR);
        fp.push_back("finalize_coop_exit");
        fp.push_back(coopHex);
        fp.push_back(badSig);
        BOOST_CHECK_THROW(CallRPCParams("sharedmn", fp), std::runtime_error);

        CMutableTransaction mtxTamper(txCoopUnsigned);
        mtxTamper.vout[0].nValue -= 1;
        UniValue ft(UniValue::VARR);
        ft.push_back("finalize_coop_exit");
        ft.push_back(EncodeHexTx(CTransaction(mtxTamper)));
        ft.push_back(sigHex);
        BOOST_CHECK_THROW(CallRPCParams("sharedmn", ft), std::runtime_error);
    }

    // 5. Finalize with the valid aggregate signature; result must pass VerifyScript and consensus CheckInputs
    UniValue fin(UniValue::VARR);
    fin.push_back("finalize_coop_exit");
    fin.push_back(coopHex);
    fin.push_back(sigHex);
    const UniValue finRes = CallRPCParams("sharedmn", fin);
    BOOST_CHECK(find_value(finRes, "verified").get_bool());
    CTransaction txFinal;
    BOOST_REQUIRE(DecodeHexTx(txFinal, find_value(finRes, "hex").get_str(), true));
    BOOST_CHECK(txFinal.GetHash() == txCoopUnsigned.GetHash()); // witness does not change txid
    BOOST_REQUIRE_EQUAL(txFinal.vin[0].scriptWitness.stack.size(), 1U);
    BOOST_CHECK_EQUAL(txFinal.vin[0].scriptWitness.stack[0].size(), 64U);

    PrecomputedTransactionData precom(txFinal);
    precom.Init(txFinal, {CTxOut(colAmount, tapSpk)});
    ScriptError ser = SCRIPT_ERR_UNKNOWN_ERROR;
    BOOST_CHECK(VerifyScript(txFinal.vin[0].scriptSig, tapSpk, &txFinal.vin[0].scriptWitness,
                             STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_SIGPUSHONLY,
                             TransactionSignatureChecker(&txFinal, 0, colAmount, precom), &ser));
    {
        LOCK(cs_main);
        PrecomputedTransactionData precomCheck(txFinal);
        CValidationState state;
        BOOST_CHECK_MESSAGE(CheckInputs(txFinal, state, *pcoinsTip, true, STANDARD_SCRIPT_VERIFY_FLAGS, false, precomCheck),
                            FormatStateMessage(state));
    }
}

BOOST_AUTO_TEST_CASE(rpc_sharedmn_offer_rpc_smoke)
{
    InitCompressedHDWalletForTest();
    sharedmn::g_sharedMNOffers.Clear();
    const UniValue empty = CallRPC("sharedmn listoffers");
    BOOST_CHECK(empty.isArray() && empty.empty());
    BOOST_CHECK_THROW(CallRPC("sharedmn importoffer KTSMOFFER1:AAAA:00000000"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("sharedmn importoffer garbage"), std::runtime_error);
    BOOST_CHECK_THROW(CallRPC("sharedmn getoffer " + GetRandHash().ToString()), std::runtime_error);

    UniValue shares(UniValue::VARR);
    shares.push_back(5000);
    shares.push_back(5000);
    UniValue pub(UniValue::VARR);
    pub.push_back("publishoffer");
    pub.push_back(GetRandHash().ToString());
    pub.push_back(0);
    pub.push_back(shares);
    BOOST_CHECK_THROW(CallRPCParams("sharedmn", pub), std::runtime_error); // proof-of-funds UTXO does not exist

    UniValue badShares(UniValue::VARR);
    badShares.push_back(10000);
    UniValue pubBad(UniValue::VARR);
    pubBad.push_back("publishoffer");
    pubBad.push_back(GetRandHash().ToString());
    pubBad.push_back(0);
    pubBad.push_back(badShares);
    BOOST_CHECK_THROW(CallRPCParams("sharedmn", pubBad), std::runtime_error); // needs >= 2 slots
}

BOOST_AUTO_TEST_CASE(rpc_protx_shared_register_upreg_and_info_e2e)
{
    InitCompressedHDWalletForTest();

    CBlockIndex* pOrigTip = nullptr;
    {
        LOCK(cs_main);
        pOrigTip = chainActive.Tip();
    }
    BOOST_REQUIRE(pOrigTip != nullptr);

    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIdxs;
    std::vector<COutPoint> vCoinsAdded;
    std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
    const CFeeRate origPayTxFee = payTxFee;
    const bool origSendFree = fSendFreeTransactions;

    struct SharedProTxCleanup {
        CBlockIndex* origTip;
        std::unique_ptr<dip3::CDeterministicMNManager> origMgr;
        CFeeRate origFee;
        bool origSendFree;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& idxs;
        std::vector<COutPoint>& coins;
        ~SharedProTxCleanup()
        {
            LOCK(cs_main);
            mempool.clear();
            deterministicMNManager = std::move(origMgr);
            chainActive.SetTip(origTip);
            if (origTip && origTip->phashBlock && pcoinsTip) {
                pcoinsTip->SetBestBlock(origTip->GetBlockHash());
            }
            {
                LOCK(cs_recent_vrf_proofs);
                for (const uint256& h : hashes) {
                    mapBlockIndex.erase(h);
                    mapRecentVRFProofs.erase(h);
                }
            }
            if (pcoinsTip) {
                for (const COutPoint& out : coins) {
                    pcoinsTip->SpendCoin(out);
                }
            }
            for (CBlockIndex* p : idxs) {
                delete p;
            }
            payTxFee = origFee;
            fSendFreeTransactions = origSendFree;
        }
    } cleanup{pOrigTip, std::move(origMgr), origPayTxFee, origSendFree, vHashes, vIdxs, vCoinsAdded};

    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, /*fMemory=*/true, /*fWipe=*/true));
    payTxFee = CFeeRate(0);
    fSendFreeTransactions = false;

    auto makeDisklessIdx = [&](const CBlock& blk, CBlockIndex* pParent, int h) -> CBlockIndex* {
        LOCK(cs_main);
        vHashes.push_back(blk.GetHash());
        {
            LOCK(cs_recent_vrf_proofs);
            mapRecentVRFProofs[vHashes.back()] = blk.vAdamVRFProof;
        }
        CBlockIndex* idx = new CBlockIndex(blk);
        idx->nHeight = h;
        idx->pprev = pParent;
        auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), idx));
        idx->phashBlock = &(ins.first->first);
        idx->BuildSkip();
        vIdxs.push_back(idx);
        chainActive.SetTip(idx);
        pcoinsTip->SetBestBlock(vHashes.back());
        return idx;
    };

    // Prepare 3 co-owners + operator BLS key + initial voting address
    const auto p1 = NewBech32AddrAndPubKey();
    const auto p2 = NewBech32AddrAndPubKey();
    const auto p3 = NewBech32AddrAndPubKey();
    const std::string& addr1 = p1.first;
    const std::string& addr2 = p2.first;
    const std::string& addr3 = p3.first;
    const std::string& pk1 = p1.second;
    const std::string& pk2 = p2.second;
    const std::string& pk3 = p3.second;
    const std::string voteAddr1 = CallRPC("getnewaddress").get_str();
    const std::string voteAddr2 = CallRPC("getnewaddress").get_str();

    const UniValue blsGen = CallRPC("protx bls_generate");
    const std::string opBlsPub = find_value(blsGen, "public").get_str();
    const std::string opBlsPoP = find_value(blsGen, "pop").get_str();

    UniValue participants(UniValue::VARR);
    auto makePart = [](const std::string& pk, const std::string& addr, int bps) {
        UniValue p(UniValue::VOBJ);
        p.push_back(Pair("pubkey", pk));
        p.push_back(Pair("payout", addr));
        p.push_back(Pair("share_bps", bps));
        return p;
    };
    participants.push_back(makePart(pk1, addr1, 5000));
    participants.push_back(makePart(pk2, addr2, 3000));
    participants.push_back(makePart(pk3, addr3, 2000));

    UniValue createParams(UniValue::VARR);
    createParams.push_back("create_vault");
    createParams.push_back("trustless");
    createParams.push_back(43200);
    createParams.push_back(2);
    createParams.push_back(participants);
    const UniValue vault = CallRPCParams("sharedmn", createParams);

    const std::string tapAddr = find_value(vault, "taprootAddress").get_str();
    const std::string ownerPubKeyHex = find_value(vault, "ownerPubKey").get_str();
    const std::string merkleRootHex = find_value(vault, "merkleRoot").get_str();
    const std::vector<unsigned char> tapSpkBytes = ParseHex(find_value(vault, "taprootScriptPubKey").get_str());
    const CScript tapSpk(tapSpkBytes.begin(), tapSpkBytes.end());
    const UniValue payeesArr = find_value(vault, "payees");
    const UniValue leaf1Obj = find_value(vault, "leaf1Admin");
    const std::string leaf1ScriptHex = find_value(leaf1Obj, "scriptHex").get_str();
    const std::string leaf1CbHex = find_value(leaf1Obj, "controlBlockHex").get_str();

    // Seed confirmed Taproot collateral UTXO and advance >= PROTX_MIN_COLLATERAL_CONFS blocks
    const int startH = pOrigTip->nHeight + 1;
    const COutPoint colOut(GetRandHash(), 0);
    {
        LOCK(cs_main);
        const CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(startH + 20);
        pcoinsTip->AddCoin(colOut, Coin(CTxOut(colAmt, tapSpk), startH, false, false), true);
        vCoinsAdded.push_back(colOut);
    }

    CBlockIndex* pCursor = pOrigTip;
    for (int h = startH; h < startH + 17; ++h) {
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pCursor->GetBlockHash();
        blk.nTime = pCursor->nTime + 30;
        blk.nNonce = static_cast<uint32_t>(h);
        CBlockIndex* idx = makeDisklessIdx(blk, pCursor, h);
        CValidationState st;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, idx, st, *pcoinsTip, false));
        pCursor = idx;
    }

    // Seed 2 confirmed wallet fee UTXOs
    auto addWalletFeeUtxo = [&](const std::string& feeAddr) {
        const CTxDestination dest = DecodeDestination(feeAddr);
        const CScript spk = GetScriptForDestination(dest);
        CMutableTransaction mtxFee;
        mtxFee.vin.push_back(CTxIn(COutPoint(GetRandHash(), 0)));
        mtxFee.vout.push_back(CTxOut(1 * COIN, spk));
        CWalletTx wtxFee(pwalletMain, CTransaction(mtxFee));
        wtxFee.hashBlock = pCursor->pprev->GetBlockHash();
        wtxFee.nIndex = 0;
        LOCK2(cs_main, pwalletMain->cs_wallet);
        BOOST_REQUIRE(pwalletMain->LoadToWallet(wtxFee));
        const COutPoint feeOut(wtxFee.GetHash(), 0);
        pcoinsTip->AddCoin(feeOut, Coin(mtxFee.vout[0], pCursor->pprev->nHeight, false, false), true);
        vCoinsAdded.push_back(feeOut);
    };
    addWalletFeeUtxo(addr1);
    addWalletFeeUtxo(addr2);

    // Step A: protx register_shared (prepare -> 3-of-3 MuSig2 keypath -> broadcast)
    auto makeRegParams = [&](const UniValue& auth) {
        UniValue p(UniValue::VARR);
        p.push_back("register_shared");
        p.push_back(colOut.hash.ToString());
        p.push_back(static_cast<int>(colOut.n));
        p.push_back("127.0.0.1:27999");
        p.push_back(ownerPubKeyHex);
        p.push_back(opBlsPub);
        p.push_back(voteAddr1);
        p.push_back(500);
        p.push_back(payeesArr);
        p.push_back(auth);
        p.push_back(opBlsPoP);
        return p;
    };
    UniValue authPrepareReg(UniValue::VOBJ);
    authPrepareReg.push_back(Pair("mode", "prepare"));

    const UniValue regPrepRes = CallRPCParams("protx", makeRegParams(authPrepareReg));
    BOOST_CHECK(find_value(regPrepRes, "prepared").get_bool());
    const std::string regTxHex = find_value(regPrepRes, "txHex").get_str();
    const std::string keyPathMsgHash = find_value(regPrepRes, "keyPathMsgHash").get_str();

    UniValue pksArr(UniValue::VARR);
    pksArr.push_back(pk1);
    pksArr.push_back(pk2);
    pksArr.push_back(pk3);
    std::vector<std::string> signerPks = {pk1, pk2, pk3};
    std::vector<std::string> noncesHandles(3);
    UniValue pubNonces(UniValue::VARR);
    for (size_t i = 0; i < 3; ++i) {
        UniValue ngParams(UniValue::VARR);
        ngParams.push_back("nonce_gen");
        ngParams.push_back(signerPks[i]);
        ngParams.push_back(keyPathMsgHash);
        ngParams.push_back(pksArr);
        ngParams.push_back(merkleRootHex);
        const UniValue ngRes = CallRPCParams("musig2", ngParams);
        noncesHandles[i] = find_value(ngRes, "nonceHandle").get_str();
        pubNonces.push_back(find_value(ngRes, "pubNonce").get_str());
    }
    UniValue pSigs(UniValue::VARR);
    for (size_t i = 0; i < 3; ++i) {
        UniValue psParams(UniValue::VARR);
        psParams.push_back("partial_sign");
        psParams.push_back(noncesHandles[i]);
        psParams.push_back(signerPks[i]);
        psParams.push_back(keyPathMsgHash);
        psParams.push_back(pksArr);
        psParams.push_back(pubNonces);
        psParams.push_back(merkleRootHex);
        pSigs.push_back(find_value(CallRPCParams("musig2", psParams), "partialSig").get_str());
    }
    UniValue aggParams(UniValue::VARR);
    aggParams.push_back("aggregate");
    aggParams.push_back(pksArr);
    aggParams.push_back(pubNonces);
    aggParams.push_back(keyPathMsgHash);
    aggParams.push_back(pSigs);
    aggParams.push_back(merkleRootHex);
    const std::string regAggSig = find_value(CallRPCParams("musig2", aggParams), "signature").get_str();

    UniValue authKeyPath(UniValue::VOBJ);
    authKeyPath.push_back(Pair("mode", "keypath"));
    authKeyPath.push_back(Pair("txHex", regTxHex));
    authKeyPath.push_back(Pair("signature", regAggSig));

    const std::string proTxHashStr = CallRPCParams("protx", makeRegParams(authKeyPath)).get_str();
    const uint256 proTxHash = uint256S(proTxHashStr);
    BOOST_REQUIRE(!proTxHash.IsNull());

    auto mineMempoolTx = [&](const uint256& txId) {
        CTransaction txFromMempool;
        {
            LOCK(mempool.cs);
            auto it = mempool.mapTx.find(txId);
            BOOST_REQUIRE(it != mempool.mapTx.end());
            txFromMempool = it->GetTx();
        }
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pCursor->GetBlockHash();
        blk.nTime = pCursor->nTime + 30;
        blk.nNonce = static_cast<uint32_t>(pCursor->nHeight + 1);
        blk.vtx.push_back(txFromMempool);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        CBlockIndex* idx = makeDisklessIdx(blk, pCursor, pCursor->nHeight + 1);
        CValidationState st;
        BOOST_REQUIRE_MESSAGE(deterministicMNManager->ProcessBlock(blk, idx, st, *pcoinsTip, false), st.GetRejectReason());
        std::list<CTransaction> txConflicted;
        mempool.removeForBlock(blk.vtx, static_cast<unsigned int>(idx->nHeight), txConflicted, false);
        pCursor = idx;
    };
    mineMempoolTx(proTxHash);

    // Step B: Verify protx info & protx list detailed reflect Taproot shared metadata and vPayees
    const UniValue info1 = CallRPC("protx info " + proTxHashStr);
    BOOST_CHECK_EQUAL(find_value(info1, "collateralType").get_str(), "taproot");
    BOOST_CHECK(find_value(info1, "shared").get_bool());
    BOOST_CHECK_EQUAL(find_value(info1, "taprootCollateralAddress").get_str(), tapAddr);
    BOOST_CHECK_EQUAL(find_value(info1, "votingAddress").get_str(), voteAddr1);
    const UniValue infoPayees = find_value(info1, "payees");
    BOOST_REQUIRE(infoPayees.isArray() && infoPayees.size() == 3U);

    const UniValue detailedList = CallRPC("protx list detailed");
    BOOST_REQUIRE(detailedList.isArray());
    bool foundDetailed = false;
    for (size_t i = 0; i < detailedList.size(); ++i) {
        if (find_value(detailedList[i], "proTxHash").get_str() == proTxHashStr) {
            BOOST_CHECK(find_value(detailedList[i], "shared").get_bool());
            foundDetailed = true;
        }
    }
    BOOST_CHECK(foundDetailed);

    // Step C: protx update_registrar_shared via 2-of-3 KTPROTX Tapscript leaf
    auto makeUpParams = [&](const UniValue& auth) {
        UniValue p(UniValue::VARR);
        p.push_back("update_registrar_shared");
        p.push_back(proTxHashStr);
        p.push_back(opBlsPub); // unchanged operator key avoids 100-block cooldown
        p.push_back(voteAddr2);
        p.push_back(auth);
        p.push_back(opBlsPoP);
        return p;
    };
    UniValue authPrepareUp(UniValue::VOBJ);
    authPrepareUp.push_back(Pair("mode", "prepare"));
    authPrepareUp.push_back(Pair("leafScript", leaf1ScriptHex));

    const UniValue upPrepRes = CallRPCParams("protx", makeUpParams(authPrepareUp));
    BOOST_CHECK(find_value(upPrepRes, "prepared").get_bool());
    const std::string upTxHex = find_value(upPrepRes, "txHex").get_str();
    const std::string upSignHash = find_value(upPrepRes, "signHash").get_str();

    UniValue signLeaf1Params(UniValue::VARR);
    signLeaf1Params.push_back("sign_protx_leaf");
    signLeaf1Params.push_back(upSignHash);
    signLeaf1Params.push_back(leaf1ScriptHex);
    signLeaf1Params.push_back(leaf1CbHex);
    signLeaf1Params.push_back(pk1);
    const UniValue leafSign1 = CallRPCParams("sharedmn", signLeaf1Params);
    BOOST_CHECK_EQUAL(find_value(leafSign1, "signedCount").get_int(), 1);
    BOOST_CHECK(!find_value(leafSign1, "complete").get_bool());

    // Negative check: 1-of-3 signature must be rejected on a 2-of-3 KTPROTX admin leaf
    {
        UniValue badTapAuth(UniValue::VOBJ);
        badTapAuth.push_back(Pair("mode", "tapscript"));
        badTapAuth.push_back(Pair("txHex", upTxHex));
        badTapAuth.push_back(Pair("tapscriptAuth", find_value(leafSign1, "tapscriptAuth")));
        BOOST_CHECK_THROW(CallRPCParams("protx", makeUpParams(badTapAuth)), std::runtime_error);
    }

    UniValue signLeaf2Params(UniValue::VARR);
    signLeaf2Params.push_back("sign_protx_leaf");
    signLeaf2Params.push_back(upSignHash);
    signLeaf2Params.push_back(leaf1ScriptHex);
    signLeaf2Params.push_back(leaf1CbHex);
    signLeaf2Params.push_back(pk2);
    signLeaf2Params.push_back(find_value(leafSign1, "signatures"));
    const UniValue leafSign2 = CallRPCParams("sharedmn", signLeaf2Params);
    BOOST_CHECK_EQUAL(find_value(leafSign2, "signedCount").get_int(), 2);
    BOOST_CHECK(find_value(leafSign2, "complete").get_bool());

    UniValue goodTapAuth(UniValue::VOBJ);
    goodTapAuth.push_back(Pair("mode", "tapscript"));
    goodTapAuth.push_back(Pair("txHex", upTxHex));
    goodTapAuth.push_back(Pair("tapscriptAuth", find_value(leafSign2, "tapscriptAuth")));

    const std::string upRegTxIdStr = CallRPCParams("protx", makeUpParams(goodTapAuth)).get_str();
    mineMempoolTx(uint256S(upRegTxIdStr));

    const UniValue info2 = CallRPC("protx info " + proTxHashStr);
    BOOST_CHECK_EQUAL(find_value(info2, "votingAddress").get_str(), voteAddr2);
    BOOST_CHECK_EQUAL(find_value(info2, "payees").write(), infoPayees.write());
}

BOOST_AUTO_TEST_CASE(rpc_sharedmn_5owner_full_lifecycle_e2e)
{
    InitCompressedHDWalletForTest();

    CBlockIndex* pOrigTip = nullptr;
    {
        LOCK(cs_main);
        pOrigTip = chainActive.Tip();
    }
    BOOST_REQUIRE(pOrigTip != nullptr);

    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIdxs;
    std::vector<COutPoint> vCoinsAdded;
    std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
    std::unique_ptr<rewardledger::CRewardLedgerManager> origReward = std::move(rewardLedgerManager);
    const CFeeRate origPayTxFee = payTxFee;
    const bool origSendFree = fSendFreeTransactions;

    struct FullLifecycleCleanup {
        CBlockIndex* origTip;
        std::unique_ptr<dip3::CDeterministicMNManager> origMgr;
        std::unique_ptr<rewardledger::CRewardLedgerManager> origReward;
        CFeeRate origFee;
        bool origSendFree;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& idxs;
        std::vector<COutPoint>& coins;
        ~FullLifecycleCleanup()
        {
            LOCK(cs_main);
            mempool.clear();
            rewardLedgerManager = std::move(origReward);
            deterministicMNManager = std::move(origMgr);
            chainActive.SetTip(origTip);
            if (origTip && origTip->phashBlock && pcoinsTip) {
                pcoinsTip->SetBestBlock(origTip->GetBlockHash());
            }
            {
                LOCK(cs_recent_vrf_proofs);
                for (const uint256& h : hashes) {
                    mapBlockIndex.erase(h);
                    mapRecentVRFProofs.erase(h);
                }
            }
            if (pcoinsTip) {
                for (const COutPoint& out : coins) {
                    pcoinsTip->SpendCoin(out);
                }
            }
            for (CBlockIndex* p : idxs) {
                delete p;
            }
            payTxFee = origFee;
            fSendFreeTransactions = origSendFree;
        }
    } cleanup{pOrigTip, std::move(origMgr), std::move(origReward), origPayTxFee, origSendFree, vHashes, vIdxs, vCoinsAdded};

    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, /*fMemory=*/true, /*fWipe=*/true));
    rewardLedgerManager.reset(new rewardledger::CRewardLedgerManager(1 << 20, /*fMemory=*/true, /*fWipe=*/true));
    payTxFee = CFeeRate(0);
    fSendFreeTransactions = false;

    auto makeDisklessIdx = [&](const CBlock& blk, CBlockIndex* pParent, int h) -> CBlockIndex* {
        LOCK(cs_main);
        vHashes.push_back(blk.GetHash());
        {
            LOCK(cs_recent_vrf_proofs);
            mapRecentVRFProofs[vHashes.back()] = blk.vAdamVRFProof;
        }
        CBlockIndex* idx = new CBlockIndex(blk);
        idx->nHeight = h;
        idx->pprev = pParent;
        auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), idx));
        idx->phashBlock = &(ins.first->first);
        idx->BuildSkip();
        vIdxs.push_back(idx);
        chainActive.SetTip(idx);
        pcoinsTip->SetBestBlock(vHashes.back());
        return idx;
    };

    // 1. Create 5 co-owners (2000 bps each), derive and verify trustless 3-of-5 admin vault
    std::vector<std::string> addrs(5);
    std::vector<std::string> pubHexes(5);
    UniValue participants(UniValue::VARR);
    UniValue pksArr(UniValue::VARR);
    for (size_t i = 0; i < 5; ++i) {
        const auto pairAddrPk = NewBech32AddrAndPubKey();
        addrs[i] = pairAddrPk.first;
        pubHexes[i] = pairAddrPk.second;
        UniValue p(UniValue::VOBJ);
        p.push_back(Pair("pubkey", pubHexes[i]));
        p.push_back(Pair("payout", addrs[i]));
        p.push_back(Pair("share_bps", 2000));
        participants.push_back(p);
        pksArr.push_back(pubHexes[i]);
    }
    const std::string voteAddr1 = CallRPC("getnewaddress").get_str();
    const std::string voteAddr2 = CallRPC("getnewaddress").get_str();
    const UniValue blsGen = CallRPC("protx bls_generate");
    const std::string opBlsPub = find_value(blsGen, "public").get_str();
    const std::string opBlsPoP = find_value(blsGen, "pop").get_str();

    UniValue createParams(UniValue::VARR);
    createParams.push_back("create_vault");
    createParams.push_back("trustless");
    createParams.push_back(43200);
    createParams.push_back(3);
    createParams.push_back(participants);
    const UniValue vault = CallRPCParams("sharedmn", createParams);
    const std::string tapAddr = find_value(vault, "taprootAddress").get_str();
    const std::string ownerPubKeyHex = find_value(vault, "ownerPubKey").get_str();
    const std::string merkleRootHex = find_value(vault, "merkleRoot").get_str();
    const std::vector<unsigned char> tapSpkBytes = ParseHex(find_value(vault, "taprootScriptPubKey").get_str());
    const CScript tapSpk(tapSpkBytes.begin(), tapSpkBytes.end());
    const UniValue payeesArr = find_value(vault, "payees");
    BOOST_REQUIRE_EQUAL(payeesArr.size(), 5U);
    const UniValue leaf1Obj = find_value(vault, "leaf1Admin");
    const std::string leaf1ScriptHex = find_value(leaf1Obj, "scriptHex").get_str();
    const std::string leaf1CbHex = find_value(leaf1Obj, "controlBlockHex").get_str();

    UniValue verifyParams(UniValue::VARR);
    verifyParams.push_back("verify_vault");
    verifyParams.push_back("trustless");
    verifyParams.push_back(43200);
    verifyParams.push_back(3);
    verifyParams.push_back(participants);
    verifyParams.push_back(tapAddr);
    const UniValue verifyRes = CallRPCParams("sharedmn", verifyParams);
    BOOST_CHECK(find_value(verifyRes, "valid").get_bool());
    BOOST_CHECK(find_value(verifyRes, "addressMatched").get_bool());

    // 2. Build & sign 5-input atomic PSBT co-funding exact 4,200 KRISTA collateral UTXO
    const int startH = pOrigTip->nHeight + 1;
    const CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(startH + 20);
    const CAmount perOwnerContrib = (colAmt / 5) + 10000;
    std::vector<CMutableTransaction> txFund(5);
    CMutableTransaction mtxCoFund;
    mtxCoFund.nVersion = 2;
    for (size_t i = 0; i < 5; ++i) {
        txFund[i].nVersion = 2;
        txFund[i].vin.emplace_back(COutPoint(GetRandHash(), static_cast<uint32_t>(i)));
        const CScript srcSpk = GetScriptForDestination(DecodeDestination(addrs[i]));
        txFund[i].vout.emplace_back(perOwnerContrib, srcSpk);
        mtxCoFund.vin.emplace_back(COutPoint(CTransaction(txFund[i]).GetHash(), 0));
    }
    mtxCoFund.vout.emplace_back(colAmt, tapSpk);

    PartiallySignedTransaction psbtCoFund(mtxCoFund);
    {
        LOCK(pwalletMain->cs_wallet);
        for (size_t i = 0; i < 5; ++i) {
            psbtCoFund.inputs[i].non_witness_utxo = CTransaction(txFund[i]);
            psbtCoFund.inputs[i].has_non_witness_utxo = true;
            BOOST_REQUIRE(SignPSBTInput(*pwalletMain, psbtCoFund, i, SIGHASH_ALL));
        }
    }
    CMutableTransaction mtxCoFunded;
    BOOST_REQUIRE(FinalizeAndExtractPSBT(psbtCoFund, mtxCoFunded));
    const CTransaction txCoFunded(mtxCoFunded);
    std::vector<CTxOut> spentCoFund(5);
    for (size_t i = 0; i < 5; ++i) {
        spentCoFund[i] = txFund[i].vout[0];
    }
    PrecomputedTransactionData preCoFund(txCoFunded);
    preCoFund.Init(txCoFunded, std::vector<CTxOut>(spentCoFund));
    for (size_t i = 0; i < 5; ++i) {
        ScriptError ser = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK(VerifyScript(txCoFunded.vin[i].scriptSig, spentCoFund[i].scriptPubKey, &txCoFunded.vin[i].scriptWitness,
                                 STANDARD_SCRIPT_VERIFY_FLAGS, TransactionSignatureChecker(&txCoFunded, i, spentCoFund[i].nValue, preCoFund), &ser));
    }

    const COutPoint colOut(txCoFunded.GetHash(), 0);
    {
        LOCK(cs_main);
        pcoinsTip->AddCoin(colOut, Coin(txCoFunded.vout[0], startH, false, false), true);
        vCoinsAdded.push_back(colOut);
    }

    CBlockIndex* pCursor = pOrigTip;
    for (int h = startH; h < startH + 17; ++h) {
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pCursor->GetBlockHash();
        blk.nTime = pCursor->nTime + 30;
        blk.nNonce = static_cast<uint32_t>(h);
        CBlockIndex* idx = makeDisklessIdx(blk, pCursor, h);
        CValidationState st;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, idx, st, *pcoinsTip, false));
        pCursor = idx;
    }

    auto addWalletFeeUtxo = [&](const std::string& feeAddr) {
        CMutableTransaction mtxFee;
        mtxFee.vin.push_back(CTxIn(COutPoint(GetRandHash(), 0)));
        mtxFee.vout.push_back(CTxOut(1 * COIN, GetScriptForDestination(DecodeDestination(feeAddr))));
        CWalletTx wtxFee(pwalletMain, CTransaction(mtxFee));
        wtxFee.hashBlock = pCursor->pprev->GetBlockHash();
        wtxFee.nIndex = 0;
        LOCK2(cs_main, pwalletMain->cs_wallet);
        BOOST_REQUIRE(pwalletMain->LoadToWallet(wtxFee));
        const COutPoint feeOut(wtxFee.GetHash(), 0);
        pcoinsTip->AddCoin(feeOut, Coin(mtxFee.vout[0], pCursor->pprev->nHeight, false, false), true);
        vCoinsAdded.push_back(feeOut);
    };
    addWalletFeeUtxo(voteAddr1);
    addWalletFeeUtxo(voteAddr2);

    // Helper for running 5-of-5 MuSig2 Taproot signing via RPC
    auto runMuSig2Sign5 = [&](const std::string& msgHex) -> std::string {
        std::vector<std::string> handles(5);
        UniValue pubNonces(UniValue::VARR);
        for (size_t i = 0; i < 5; ++i) {
            UniValue ngParams(UniValue::VARR);
            ngParams.push_back("nonce_gen");
            ngParams.push_back(pubHexes[i]);
            ngParams.push_back(msgHex);
            ngParams.push_back(pksArr);
            ngParams.push_back(merkleRootHex);
            const UniValue ngRes = CallRPCParams("musig2", ngParams);
            handles[i] = find_value(ngRes, "nonceHandle").get_str();
            pubNonces.push_back(find_value(ngRes, "pubNonce").get_str());
        }
        UniValue pSigs(UniValue::VARR);
        for (size_t i = 0; i < 5; ++i) {
            UniValue psParams(UniValue::VARR);
            psParams.push_back("partial_sign");
            psParams.push_back(handles[i]);
            psParams.push_back(pubHexes[i]);
            psParams.push_back(msgHex);
            psParams.push_back(pksArr);
            psParams.push_back(pubNonces);
            psParams.push_back(merkleRootHex);
            pSigs.push_back(find_value(CallRPCParams("musig2", psParams), "partialSig").get_str());
        }
        UniValue aggParams(UniValue::VARR);
        aggParams.push_back("aggregate");
        aggParams.push_back(pksArr);
        aggParams.push_back(pubNonces);
        aggParams.push_back(msgHex);
        aggParams.push_back(pSigs);
        aggParams.push_back(merkleRootHex);
        const UniValue aggRes = CallRPCParams("musig2", aggParams);
        BOOST_CHECK(find_value(aggRes, "valid").get_bool());
        return find_value(aggRes, "signature").get_str();
    };

    // 3. Register shared MN via protx register_shared (prepare -> 5-of-5 MuSig2 keypath)
    auto makeRegParams = [&](const UniValue& auth) {
        UniValue p(UniValue::VARR);
        p.push_back("register_shared");
        p.push_back(colOut.hash.ToString());
        p.push_back(static_cast<int>(colOut.n));
        p.push_back("127.0.0.1:27999");
        p.push_back(ownerPubKeyHex);
        p.push_back(opBlsPub);
        p.push_back(voteAddr1);
        p.push_back(0);
        p.push_back(payeesArr);
        p.push_back(auth);
        p.push_back(opBlsPoP);
        return p;
    };
    UniValue authPrepareReg(UniValue::VOBJ);
    authPrepareReg.push_back(Pair("mode", "prepare"));
    const UniValue regPrepRes = CallRPCParams("protx", makeRegParams(authPrepareReg));
    const std::string regTxHex = find_value(regPrepRes, "txHex").get_str();
    const std::string regKeyPathHash = find_value(regPrepRes, "keyPathMsgHash").get_str();

    UniValue authKeyPath(UniValue::VOBJ);
    authKeyPath.push_back(Pair("mode", "keypath"));
    authKeyPath.push_back(Pair("txHex", regTxHex));
    authKeyPath.push_back(Pair("signature", runMuSig2Sign5(regKeyPathHash)));

    const std::string proTxHashStr = CallRPCParams("protx", makeRegParams(authKeyPath)).get_str();
    const uint256 proTxHash = uint256S(proTxHashStr);
    BOOST_REQUIRE(!proTxHash.IsNull());

    auto mineMempoolTx = [&](const uint256& txId) {
        CTransaction txFromMempool;
        {
            LOCK(mempool.cs);
            auto it = mempool.mapTx.find(txId);
            BOOST_REQUIRE(it != mempool.mapTx.end());
            txFromMempool = it->GetTx();
        }
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pCursor->GetBlockHash();
        blk.nTime = pCursor->nTime + 30;
        blk.nNonce = static_cast<uint32_t>(pCursor->nHeight + 1);
        blk.vtx.push_back(txFromMempool);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        CBlockIndex* idx = makeDisklessIdx(blk, pCursor, pCursor->nHeight + 1);
        CValidationState st;
        BOOST_REQUIRE_MESSAGE(deterministicMNManager->ProcessBlock(blk, idx, st, *pcoinsTip, false), st.GetRejectReason());
        std::list<CTransaction> txConflicted;
        mempool.removeForBlock(blk.vtx, static_cast<unsigned int>(idx->nHeight), txConflicted, false);
        pCursor = idx;
    };
    mineMempoolTx(proTxHash);

    const UniValue info1 = CallRPC("protx info " + proTxHashStr);
    BOOST_CHECK_EQUAL(find_value(info1, "collateralType").get_str(), "taproot");
    BOOST_CHECK(find_value(info1, "shared").get_bool());
    BOOST_CHECK_EQUAL(find_value(info1, "taprootCollateralAddress").get_str(), tapAddr);
    BOOST_REQUIRE_EQUAL(find_value(info1, "payees").get_array().size(), 5U);

    // 4. Accrue 5-way split rewards into rewarddb & verify getwalletaccruedrewards sees all 5 co-owners
    {
        const CAmount perOwnerPassive = 10000000LL;
        const CAmount perOwnerLlmq = 30000000LL;
        const CAmount perOwnerTotal = perOwnerPassive + perOwnerLlmq;
        std::vector<std::pair<CScript, CAmount>> vCredits;
        std::map<CScript, rewardledger::CRewardBreakdown> mapBreakdowns;
        for (size_t i = 0; i < 5; ++i) {
            const CScript spk = GetScriptForDestination(DecodeDestination(addrs[i]));
            vCredits.emplace_back(spk, perOwnerTotal);
            rewardledger::CRewardBreakdown bd;
            bd.nPassiveMn = perOwnerPassive;
            bd.nLlmq = perOwnerLlmq;
            mapBreakdowns[spk] = bd;
        }
        rewardledger::CRewardLedgerDiff diff;
        std::string strLedgerErr;
        BOOST_REQUIRE_MESSAGE(
            rewardLedgerManager->PrepareBlock(GetRandHash(), uint256(), 1, vCredits,
                                              rewardledger::CRewardFlushSelection(), diff, &strLedgerErr, &mapBreakdowns),
            strLedgerErr);
        BOOST_REQUIRE(rewardLedgerManager->CommitBlock(diff, false, true));

        const UniValue accruedRes = CallRPC("getwalletaccruedrewards");
        BOOST_CHECK_EQUAL(AmountFromValue(find_value(accruedRes, "totalAccrued")), perOwnerTotal * 5);
        const UniValue entries = find_value(accruedRes, "entries").get_array();
        BOOST_REQUIRE_EQUAL(entries.size(), 5U);
        std::set<std::string> seenEntries;
        for (size_t i = 0; i < entries.size(); ++i) {
            seenEntries.insert(find_value(entries[i], "address").get_str());
            BOOST_CHECK_EQUAL(AmountFromValue(find_value(entries[i], "balance")), perOwnerTotal);
            const UniValue bdObj = find_value(entries[i], "breakdown");
            BOOST_CHECK_EQUAL(AmountFromValue(find_value(bdObj, "passiveMn")), perOwnerPassive);
            BOOST_CHECK_EQUAL(AmountFromValue(find_value(bdObj, "llmq")), perOwnerLlmq);
        }
        for (const std::string& a : addrs) {
            BOOST_CHECK(seenEntries.count(a) > 0);
        }
    }

    // 5. Operator / voting update via 3-of-5 KTPROTX Tapscript leaf (with immutable payees)
    auto makeUpParams = [&](const UniValue& auth) {
        UniValue p(UniValue::VARR);
        p.push_back("update_registrar_shared");
        p.push_back(proTxHashStr);
        p.push_back(opBlsPub);
        p.push_back(voteAddr2);
        p.push_back(auth);
        p.push_back(opBlsPoP);
        return p;
    };
    UniValue authPrepareUp(UniValue::VOBJ);
    authPrepareUp.push_back(Pair("mode", "prepare"));
    authPrepareUp.push_back(Pair("leafScript", leaf1ScriptHex));
    const UniValue upPrepRes = CallRPCParams("protx", makeUpParams(authPrepareUp));
    const std::string upTxHex = find_value(upPrepRes, "txHex").get_str();
    const std::string upSignHash = find_value(upPrepRes, "signHash").get_str();

    UniValue curSigs = NullUniValue;
    UniValue lastLeafRes;
    for (size_t i = 0; i < 3; ++i) {
        UniValue slParams(UniValue::VARR);
        slParams.push_back("sign_protx_leaf");
        slParams.push_back(upSignHash);
        slParams.push_back(leaf1ScriptHex);
        slParams.push_back(leaf1CbHex);
        slParams.push_back(pubHexes[i]);
        if (!curSigs.isNull()) {
            slParams.push_back(curSigs);
        }
        lastLeafRes = CallRPCParams("sharedmn", slParams);
        curSigs = find_value(lastLeafRes, "signatures");
        BOOST_CHECK_EQUAL(find_value(lastLeafRes, "signedCount").get_int(), static_cast<int>(i + 1));
        BOOST_CHECK_EQUAL(find_value(lastLeafRes, "complete").get_bool(), (i == 2));
    }

    UniValue goodTapAuth(UniValue::VOBJ);
    goodTapAuth.push_back(Pair("mode", "tapscript"));
    goodTapAuth.push_back(Pair("txHex", upTxHex));
    goodTapAuth.push_back(Pair("tapscriptAuth", find_value(lastLeafRes, "tapscriptAuth")));
    const std::string upRegTxIdStr = CallRPCParams("protx", makeUpParams(goodTapAuth)).get_str();
    mineMempoolTx(uint256S(upRegTxIdStr));

    const UniValue info2 = CallRPC("protx info " + proTxHashStr);
    BOOST_CHECK_EQUAL(find_value(info2, "votingAddress").get_str(), voteAddr2);
    BOOST_CHECK_EQUAL(find_value(info2, "payees").write(), find_value(info1, "payees").write());

    // 6a. Cooperative 5-of-5 MuSig2 key-path exit spend on the 4,200 KRISTA collateral UTXO
    {
        CMutableTransaction mtxCoop;
        mtxCoop.nVersion = 2;
        mtxCoop.vin.emplace_back(colOut, CScript(), static_cast<uint32_t>(CTxIn::SEQUENCE_FINAL));
        mtxCoop.vout.emplace_back(colAmt - 10000, GetScriptForDestination(DecodeDestination(addrs[0])));

        const CTransaction txCoopPre(mtxCoop);
        PrecomputedTransactionData preCoop(txCoopPre);
        preCoop.Init(txCoopPre, {txCoFunded.vout[0]});
        uint256 tapSighash;
        BOOST_REQUIRE(ComputeTaprootSighash(txCoopPre, 0, SIGHASH_DEFAULT, SIGVERSION_TAPROOT, preCoop, tapSighash));

        const std::vector<unsigned char> coopSig = ParseHex(runMuSig2Sign5(HexStr(tapSighash.begin(), tapSighash.end())));
        BOOST_REQUIRE_EQUAL(coopSig.size(), 64U);
        mtxCoop.vin[0].scriptWitness.stack.push_back(coopSig);

        const CTransaction txCoopSigned(mtxCoop);
        ScriptError ser = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK(VerifyScript(txCoopSigned.vin[0].scriptSig, tapSpk, &txCoopSigned.vin[0].scriptWitness,
                                 STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_SIGPUSHONLY,
                                 TransactionSignatureChecker(&txCoopSigned, 0, colAmt, preCoop), &ser));
    }

    // 6b. Unilateral post-CSV OP_CTV + CSV + 1-of-5 exit & negative CSV/CTV checks
    {
        UniValue ctvParams(UniValue::VARR);
        ctvParams.push_back("build_ctv_exit");
        ctvParams.push_back(colOut.hash.ToString());
        ctvParams.push_back(static_cast<int>(colOut.n));
        ctvParams.push_back(43200);
        ctvParams.push_back(3);
        ctvParams.push_back(participants);
        ctvParams.push_back(100000);
        ctvParams.push_back(true);
        const UniValue ctvRes = CallRPCParams("sharedmn", ctvParams);
        BOOST_CHECK(find_value(ctvRes, "signed").get_bool());

        CTransaction txExit;
        BOOST_REQUIRE(DecodeHexTx(txExit, find_value(ctvRes, "hex").get_str()));
        PrecomputedTransactionData preExit(txExit);
        preExit.Init(txExit, {txCoFunded.vout[0]});
        ScriptError serOk = SCRIPT_ERR_UNKNOWN_ERROR;
        BOOST_CHECK(VerifyScript(txExit.vin[0].scriptSig, tapSpk, &txExit.vin[0].scriptWitness,
                                 STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_SIGPUSHONLY,
                                 TransactionSignatureChecker(&txExit, 0, colAmt, preExit), &serOk));

        // Violate CSV lock (43199 < 43200) -> must fail VerifyScript
        CMutableTransaction mtxBadCsv(txExit);
        mtxBadCsv.vin[0].nSequence = 43199;
        const CTransaction txBadCsv(mtxBadCsv);
        PrecomputedTransactionData preBadCsv(txBadCsv);
        preBadCsv.Init(txBadCsv, {txCoFunded.vout[0]});
        ScriptError serBadCsv = SCRIPT_ERR_OK;
        BOOST_CHECK(!VerifyScript(txBadCsv.vin[0].scriptSig, tapSpk, &txBadCsv.vin[0].scriptWitness,
                                  STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_SIGPUSHONLY,
                                  TransactionSignatureChecker(&txBadCsv, 0, colAmt, preBadCsv), &serBadCsv));

        // Violate OP_CTV output template -> must fail VerifyScript
        CMutableTransaction mtxBadCtv(txExit);
        mtxBadCtv.vout[0].nValue -= 1;
        const CTransaction txBadCtv(mtxBadCtv);
        PrecomputedTransactionData preBadCtv(txBadCtv);
        preBadCtv.Init(txBadCtv, {txCoFunded.vout[0]});
        ScriptError serBadCtv = SCRIPT_ERR_OK;
        BOOST_CHECK(!VerifyScript(txBadCtv.vin[0].scriptSig, tapSpk, &txBadCtv.vin[0].scriptWitness,
                                  STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_SIGPUSHONLY,
                                  TransactionSignatureChecker(&txBadCtv, 0, colAmt, preBadCtv), &serBadCtv));
    }
}

BOOST_AUTO_TEST_CASE(rpc_security_audit_h5_h6_m1_m3_regression_test)
{
    InitCompressedHDWalletForTest();
    const auto p1 = NewBech32AddrAndPubKey();
    const auto p2 = NewBech32AddrAndPubKey();
    const std::string& addr1 = p1.first;
    const std::string& addr2 = p2.first;
    const std::string& pk1Hex = p1.second;
    const std::string& pk2Hex = p2.second;

    UniValue participants(UniValue::VARR);
    auto makePart = [](const std::string& pk, const std::string& addr, int bps) {
        UniValue p(UniValue::VOBJ);
        p.push_back(Pair("pubkey", pk));
        p.push_back(Pair("payout", addr));
        p.push_back(Pair("share_bps", bps));
        return p;
    };
    participants.push_back(makePart(pk1Hex, addr1, 5000));
    participants.push_back(makePart(pk2Hex, addr2, 5000));

    // H-6: DeriveSharedMNVault & sharedmn create_vault reject 0, sub-minRelayTxFee, and dust refund fees/outputs
    {
        std::vector<sharedmn::SharedMNParticipant> directParts(2);
        const std::vector<unsigned char> b1 = ParseHex(pk1Hex), b2 = ParseHex(pk2Hex);
        directParts[0].controlPubKey = CPubKey(b1);
        directParts[0].payoutScript = GetScriptForDestination(DecodeDestination(addr1));
        directParts[0].nShareBps = 5000;
        directParts[1].controlPubKey = CPubKey(b2);
        directParts[1].payoutScript = GetScriptForDestination(DecodeDestination(addr2));
        directParts[1].nShareBps = 5000;

        sharedmn::SharedMNVault vOut;
        std::string vErr;
        const CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(500);
        BOOST_CHECK(!sharedmn::DeriveSharedMNVault(sharedmn::VaultMode::TRUSTLESS, 43200, 2, colAmt, 0, directParts, vOut, vErr));
        BOOST_CHECK(!sharedmn::DeriveSharedMNVault(sharedmn::VaultMode::TRUSTLESS, 43200, 2, colAmt, 1, directParts, vOut, vErr));
        BOOST_CHECK(!sharedmn::DeriveSharedMNVault(sharedmn::VaultMode::TRUSTLESS, 43200, 2, 10000, 1000, directParts, vOut, vErr));

        for (const int badFeeSat : {0, 1}) {
            UniValue cv(UniValue::VARR);
            cv.push_back("create_vault");
            cv.push_back("trustless");
            cv.push_back(43200);
            cv.push_back(2);
            cv.push_back(participants);
            cv.push_back(4200);
            cv.push_back(badFeeSat);
            BOOST_CHECK_THROW(CallRPCParams("sharedmn", cv), std::runtime_error);
        }
    }

    // Derive valid vault for M-3, M-1, and H-5
    UniValue createParams(UniValue::VARR);
    createParams.push_back("create_vault");
    createParams.push_back("trustless");
    createParams.push_back(43200);
    createParams.push_back(2);
    createParams.push_back(participants);
    const UniValue vault = CallRPCParams("sharedmn", createParams);
    const std::string tapAddr = find_value(vault, "taprootAddress").get_str();
    const std::string ownerPubKeyHex = find_value(vault, "ownerPubKey").get_str();
    const std::string merkleRootHex = find_value(vault, "merkleRoot").get_str();
    const std::vector<unsigned char> tapSpkBytes = ParseHex(find_value(vault, "taprootScriptPubKey").get_str());
    const CScript tapSpk(tapSpkBytes.begin(), tapSpkBytes.end());
    const UniValue payeesArr = find_value(vault, "payees");

    // M-3: sharedmn verify_vault rejects missing, null, or empty expected_taproot_address
    {
        UniValue vMissing(UniValue::VARR);
        vMissing.push_back("verify_vault");
        vMissing.push_back("trustless");
        vMissing.push_back(43200);
        vMissing.push_back(2);
        vMissing.push_back(participants);
        BOOST_CHECK_THROW(CallRPCParams("sharedmn", vMissing), std::runtime_error);

        UniValue vNull = vMissing;
        vNull.push_back(NullUniValue);
        BOOST_CHECK_THROW(CallRPCParams("sharedmn", vNull), std::runtime_error);

        UniValue vEmpty = vMissing;
        vEmpty.push_back("");
        BOOST_CHECK_THROW(CallRPCParams("sharedmn", vEmpty), std::runtime_error);

        UniValue vOk = vMissing;
        vOk.push_back(tapAddr);
        const UniValue resOk = CallRPCParams("sharedmn", vOk);
        BOOST_CHECK(find_value(resOk, "valid").get_bool());
        BOOST_CHECK(find_value(resOk, "addressMatched").get_bool());
    }

    // M-1: musig2 partial_sign rejects swapped pubNonces and permanently consumes nonce_handle
    {
        UniValue pksArr(UniValue::VARR);
        pksArr.push_back(pk1Hex);
        pksArr.push_back(pk2Hex);
        const std::string dummyMsgHex = uint256S("1234567890abcdef1234567890abcdef1234567890abcdef1234567890abcdef").GetHex();

        auto genNonce = [&](const std::string& pkHex) -> std::pair<std::string, std::string> {
            UniValue ng(UniValue::VARR);
            ng.push_back("nonce_gen");
            ng.push_back(pkHex);
            ng.push_back(dummyMsgHex);
            ng.push_back(pksArr);
            ng.push_back(merkleRootHex);
            const UniValue res = CallRPCParams("musig2", ng);
            return {find_value(res, "nonceHandle").get_str(), find_value(res, "pubNonce").get_str()};
        };
        const auto ng1 = genNonce(pk1Hex);
        const auto ng2 = genNonce(pk2Hex);

        UniValue swappedNonces(UniValue::VARR);
        swappedNonces.push_back(ng2.second);
        swappedNonces.push_back(ng1.second);

        UniValue psSwap(UniValue::VARR);
        psSwap.push_back("partial_sign");
        psSwap.push_back(ng1.first);
        psSwap.push_back(pk1Hex);
        psSwap.push_back(dummyMsgHex);
        psSwap.push_back(pksArr);
        psSwap.push_back(swappedNonces);
        psSwap.push_back(merkleRootHex);
        BOOST_CHECK_THROW(CallRPCParams("musig2", psSwap), std::runtime_error);

        // Retrying with the same handle and correct order must fail because first attempt scrubbed secNonce
        UniValue goodNonces(UniValue::VARR);
        goodNonces.push_back(ng1.second);
        goodNonces.push_back(ng2.second);
        UniValue psRetry(UniValue::VARR);
        psRetry.push_back("partial_sign");
        psRetry.push_back(ng1.first);
        psRetry.push_back(pk1Hex);
        psRetry.push_back(dummyMsgHex);
        psRetry.push_back(pksArr);
        psRetry.push_back(goodNonces);
        psRetry.push_back(merkleRootHex);
        BOOST_CHECK_THROW(CallRPCParams("musig2", psRetry), std::runtime_error);

        // Drain ng2 handle cleanly too
        const auto ng2Alt = genNonce(pk1Hex);
        UniValue altNonces(UniValue::VARR);
        altNonces.push_back(ng2Alt.second);
        altNonces.push_back(ng2.second);
        UniValue psDrain(UniValue::VARR);
        psDrain.push_back("partial_sign");
        psDrain.push_back(ng2.first);
        psDrain.push_back(pk2Hex);
        psDrain.push_back(dummyMsgHex);
        psDrain.push_back(pksArr);
        psDrain.push_back(altNonces);
        psDrain.push_back(merkleRootHex);
        BOOST_CHECK_NO_THROW(CallRPCParams("musig2", psDrain));
    }

    // H-5: protx register_shared (keypath) rejects tampered txHex (external output, collateral spend, excessive fee)
    {
        CBlockIndex* const pOrigTip = chainActive.Tip();
        BOOST_REQUIRE(pOrigTip != nullptr);
        std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
        std::unique_ptr<rewardledger::CRewardLedgerManager> origReward = std::move(rewardLedgerManager);
        const CFeeRate origPayTxFee = payTxFee;
        const bool origSendFree = fSendFreeTransactions;
        std::vector<uint256> vHashes;
        std::vector<CBlockIndex*> vIdxs;
        std::vector<COutPoint> vCoinsAdded;
        struct CleanupH5 {
            CBlockIndex* origTip;
            std::unique_ptr<dip3::CDeterministicMNManager> origM;
            std::unique_ptr<rewardledger::CRewardLedgerManager> origR;
            CFeeRate origFee;
            bool origFree;
            std::vector<uint256>& hashes;
            std::vector<CBlockIndex*>& idxs;
            std::vector<COutPoint>& coins;
            ~CleanupH5() {
                LOCK(cs_main);
                mempool.clear();
                rewardLedgerManager = std::move(origR);
                deterministicMNManager = std::move(origM);
                chainActive.SetTip(origTip);
                if (origTip && origTip->phashBlock && pcoinsTip) {
                    pcoinsTip->SetBestBlock(origTip->GetBlockHash());
                }
                for (const COutPoint& op : coins) {
                    if (pcoinsTip) pcoinsTip->SpendCoin(op);
                }
                for (const uint256& h : hashes) mapBlockIndex.erase(h);
                for (CBlockIndex* p : idxs) delete p;
                payTxFee = origFee;
                fSendFreeTransactions = origFree;
            }
        } cleanupH5{pOrigTip, std::move(origMgr), std::move(origReward), origPayTxFee, origSendFree, vHashes, vIdxs, vCoinsAdded};

        deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, /*fMemory=*/true, /*fWipe=*/true));
        rewardLedgerManager.reset(new rewardledger::CRewardLedgerManager(1 << 20, /*fMemory=*/true, /*fWipe=*/true));
        payTxFee = CFeeRate(0);
        fSendFreeTransactions = false;

        const int startH = pOrigTip->nHeight + 1;
        const CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(startH + 5);
        const COutPoint colOut(GetRandHash(), 0);
        const std::string voteAddr = CallRPC("getnewaddress").get_str();
        const UniValue blsGen = CallRPC("protx bls_generate");
        const std::string opBlsPub = find_value(blsGen, "public").get_str();
        const std::string opBlsPoP = find_value(blsGen, "pop").get_str();

        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pOrigTip->GetBlockHash();
        blk.nTime = pOrigTip->nTime + 30;
        blk.nNonce = static_cast<uint32_t>(startH);
        vHashes.push_back(blk.GetHash());
        CBlockIndex* idx = new CBlockIndex(blk);
        idx->nHeight = startH;
        idx->pprev = pOrigTip;
        auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), idx));
        idx->phashBlock = &(ins.first->first);
        idx->BuildSkip();
        vIdxs.push_back(idx);
        chainActive.SetTip(idx);
        pcoinsTip->SetBestBlock(idx->GetBlockHash());
        {
            LOCK(cs_main);
            CValidationState st;
            BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, idx, st, *pcoinsTip, false));
            pcoinsTip->AddCoin(colOut, Coin(CTxOut(colAmt, tapSpk), startH, false, false), true);
            vCoinsAdded.push_back(colOut);
        }

        // Large wallet fee UTXO (10 KRISTA > maxTxFee) so stripping change triggers excessive fee check
        {
            CMutableTransaction mtxFee;
            mtxFee.vin.emplace_back(COutPoint(GetRandHash(), 0));
            mtxFee.vout.emplace_back(10 * COIN, GetScriptForDestination(DecodeDestination(voteAddr)));
            CWalletTx wtxFee(pwalletMain, CTransaction(mtxFee));
            wtxFee.hashBlock = pOrigTip->GetBlockHash();
            wtxFee.nIndex = 0;
            LOCK2(cs_main, pwalletMain->cs_wallet);
            BOOST_REQUIRE(pwalletMain->LoadToWallet(wtxFee));
            const COutPoint feeOut(wtxFee.GetHash(), 0);
            pcoinsTip->AddCoin(feeOut, Coin(mtxFee.vout[0], pOrigTip->nHeight, false, false), true);
            vCoinsAdded.push_back(feeOut);
        }

        auto makeRegParams = [&](const UniValue& auth) {
            UniValue p(UniValue::VARR);
            p.push_back("register_shared");
            p.push_back(colOut.hash.ToString());
            p.push_back(static_cast<int>(colOut.n));
            p.push_back("127.0.0.1:27998");
            p.push_back(ownerPubKeyHex);
            p.push_back(opBlsPub);
            p.push_back(voteAddr);
            p.push_back(0);
            p.push_back(payeesArr);
            p.push_back(auth);
            p.push_back(opBlsPoP);
            return p;
        };

        UniValue authPrep(UniValue::VOBJ);
        authPrep.push_back(Pair("mode", "prepare"));
        const UniValue prepRes = CallRPCParams("protx", makeRegParams(authPrep));
        const std::string prepHex = find_value(prepRes, "txHex").get_str();
        const std::string prepMsgHex = find_value(prepRes, "keyPathMsgHash").get_str();

        CTransaction prepTx;
        BOOST_REQUIRE(DecodeHexTx(prepTx, prepHex));

        auto sign2 = [&](const std::string& msgHex) -> std::string {
            UniValue pksArr(UniValue::VARR);
            pksArr.push_back(pk1Hex);
            pksArr.push_back(pk2Hex);
            UniValue handles(UniValue::VARR), nonces(UniValue::VARR), psigs(UniValue::VARR);
            for (const std::string& pk : {pk1Hex, pk2Hex}) {
                UniValue ng(UniValue::VARR);
                ng.push_back("nonce_gen");
                ng.push_back(pk);
                ng.push_back(msgHex);
                ng.push_back(pksArr);
                ng.push_back(merkleRootHex);
                const UniValue r = CallRPCParams("musig2", ng);
                handles.push_back(find_value(r, "nonceHandle").get_str());
                nonces.push_back(find_value(r, "pubNonce").get_str());
            }
            for (size_t i = 0; i < 2; ++i) {
                UniValue ps(UniValue::VARR);
                ps.push_back("partial_sign");
                ps.push_back(handles[i]);
                ps.push_back((i == 0) ? pk1Hex : pk2Hex);
                ps.push_back(msgHex);
                ps.push_back(pksArr);
                ps.push_back(nonces);
                ps.push_back(merkleRootHex);
                psigs.push_back(find_value(CallRPCParams("musig2", ps), "partialSig").get_str());
            }
            UniValue agg(UniValue::VARR);
            agg.push_back("aggregate");
            agg.push_back(pksArr);
            agg.push_back(nonces);
            agg.push_back(msgHex);
            agg.push_back(psigs);
            agg.push_back(merkleRootHex);
            const UniValue res = CallRPCParams("musig2", agg);
            BOOST_REQUIRE(find_value(res, "valid").get_bool());
            return find_value(res, "signature").get_str();
        };

        // 1) External non-wallet output in txHex must be rejected (inputs unchanged -> prepMsgHex signature is valid)
        {
            CKey kExt;
            kExt.MakeNewKey(true);
            CMutableTransaction mtxExt(prepTx);
            mtxExt.vout.emplace_back(5000, GetScriptForDestination(kExt.GetPubKey().GetID()));
            UniValue authExt(UniValue::VOBJ);
            authExt.push_back(Pair("mode", "keypath"));
            authExt.push_back(Pair("txHex", EncodeHexTx(CTransaction(mtxExt))));
            authExt.push_back(Pair("signature", sign2(prepMsgHex)));
            BOOST_CHECK_THROW(CallRPCParams("protx", makeRegParams(authExt)), std::runtime_error);
        }

        // 2) Excessive fee (> maxTxFee) from stripping change output must be rejected (inputs unchanged)
        {
            CMutableTransaction mtxNoChange(prepTx);
            mtxNoChange.vout.erase(
                std::remove_if(mtxNoChange.vout.begin(), mtxNoChange.vout.end(), [](const CTxOut& o) {
                    return !(o.nValue == 0 && !o.scriptPubKey.empty() && o.scriptPubKey[0] == OP_RETURN);
                }),
                mtxNoChange.vout.end());
            UniValue authFee(UniValue::VOBJ);
            authFee.push_back(Pair("mode", "keypath"));
            authFee.push_back(Pair("txHex", EncodeHexTx(CTransaction(mtxNoChange))));
            authFee.push_back(Pair("signature", sign2(prepMsgHex)));
            BOOST_CHECK_THROW(CallRPCParams("protx", makeRegParams(authFee)), std::runtime_error);
        }

        // 3) Spending protected collateral outpoint inside txHex must be rejected even with a valid signature
        {
            CMutableTransaction mtxCol(prepTx);
            mtxCol.vin.emplace_back(colOut);
            dip3::CProRegTx ptx;
            ptx.nVersion = 3;
            ptx.collateralOutpoint = colOut;
            BOOST_REQUIRE(Lookup("127.0.0.1:27998", ptx.addr, 27998, false));
            const std::vector<unsigned char> ownerRaw = ParseHex(ownerPubKeyHex);
            ptx.pubKeyOwner = CPubKey(ownerRaw);
            const std::vector<unsigned char> opPubRaw = ParseHex(opBlsPub);
            BOOST_REQUIRE(ptx.blsPubKeyOperator.SetBuf(opPubRaw.data(), opPubRaw.size()));
            const std::vector<unsigned char> opPopRaw = ParseHex(opBlsPoP);
            BOOST_REQUIRE(ptx.blsPoP.SetBuf(opPopRaw.data(), opPopRaw.size()));
            const CTxDestination voteDest = DecodeDestination(voteAddr);
            const CKeyID* pVoteId = boost::get<CKeyID>(&voteDest);
            BOOST_REQUIRE(pVoteId != nullptr);
            ptx.keyIDVoting = *pVoteId;
            ptx.nOperatorReward = 0;
            ptx.vPayees = {{GetScriptForDestination(DecodeDestination(addr1)), 5000},
                           {GetScriptForDestination(DecodeDestination(addr2)), 5000}};
            ptx.scriptPayout = ptx.vPayees[0].scriptPubKey;
            ptx.nAuthMode = dip3::PROTX_AUTH_TAPROOT_KEYPATH;
            ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxCol));
            const uint256 colMsgHash = dip3::ComputeProTxKeyPathSigHash(ptx.GetSignHash());

            UniValue authCol(UniValue::VOBJ);
            authCol.push_back(Pair("mode", "keypath"));
            authCol.push_back(Pair("txHex", EncodeHexTx(CTransaction(mtxCol))));
            authCol.push_back(Pair("signature", sign2(HexStr(colMsgHash.begin(), colMsgHash.end()))));
            BOOST_CHECK_THROW(CallRPCParams("protx", makeRegParams(authCol)), std::runtime_error);
        }
    }
}

BOOST_AUTO_TEST_CASE(rpc_treasury_llmq_governance_e2e)
{
    BOOST_REQUIRE(pwalletMain != nullptr);

    CBaseChainParams::Network origNet = Params().NetworkID();
    CBlockIndex* pOrigTip = nullptr;
    {
        LOCK(cs_main);
        pOrigTip = chainActive.Tip();
    }
    BOOST_REQUIRE(pOrigTip != nullptr);

    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIdxs;
    std::vector<COutPoint> vCoinsAdded;
    std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
    std::unique_ptr<rewardledger::CRewardLedgerManager> origReward = std::move(rewardLedgerManager);
    std::vector<CActiveMasternode> origActiveMns = amnodeman.GetActiveMasternodes();

    struct TreasuryRpcCleanup {
        CBaseChainParams::Network origNet;
        CBlockIndex* origTip;
        std::unique_ptr<dip3::CDeterministicMNManager> origMgr;
        std::unique_ptr<rewardledger::CRewardLedgerManager> origReward;
        std::vector<CActiveMasternode> origActiveMns;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& idxs;
        std::vector<COutPoint>& coins;
        ~TreasuryRpcCleanup()
        {
            {
                LOCK(cs_main);
                mempool.clear();
                rewardLedgerManager = std::move(origReward);
                deterministicMNManager = std::move(origMgr);
                chainActive.SetTip(origTip);
                if (origTip && origTip->phashBlock && pcoinsTip) {
                    pcoinsTip->SetBestBlock(origTip->GetBlockHash());
                }
                {
                    LOCK(cs_recent_vrf_proofs);
                    for (const uint256& h : hashes) {
                        mapBlockIndex.erase(h);
                        mapRecentVRFProofs.erase(h);
                    }
                }
                if (pcoinsTip) {
                    for (const COutPoint& out : coins) {
                        pcoinsTip->SpendCoin(out);
                    }
                }
                for (CBlockIndex* p : idxs) {
                    delete p;
                }
            }
            amnodeman.GetActiveMasternodes() = std::move(origActiveMns);
            llmq::ClearQuorumCache();
            llmq::ClearBlockQuorumSigCache();
            SelectParams(origNet);
        }
    } cleanup{origNet, pOrigTip, std::move(origMgr), std::move(origReward), std::move(origActiveMns), vHashes, vIdxs, vCoinsAdded};

    SelectParams(CBaseChainParams::REGTEST);
    llmq::ClearQuorumCache();
    llmq::ClearBlockQuorumSigCache();
    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, /*fMemory=*/true, /*fWipe=*/true));
    rewardLedgerManager.reset(new rewardledger::CRewardLedgerManager(1 << 20, /*fMemory=*/true, /*fWipe=*/true));
    amnodeman.GetActiveMasternodes().clear();

    // 1. Seed 5 KTDIP3 MN collaterals + fee inputs and build synthetic Regtest chain up to height 210
    const int startH = pOrigTip->nHeight + 1;
    const int regHeight = std::max(startH + 20, 70);
    const int tipHeight = 210;
    const CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(regHeight);

    std::vector<CKey> ownerKeys(5);
    std::vector<CBLSSecretKey> opBlsKeys(5);
    std::vector<COutPoint> colOuts(5), feeOuts(5);
    for (size_t i = 0; i < 5; ++i) {
        ownerKeys[i].MakeNewKey(true);
        opBlsKeys[i].MakeNewKey();
        colOuts[i] = COutPoint(GetRandHash(), 0);
        feeOuts[i] = COutPoint(GetRandHash(), 1);
        LOCK(cs_main);
        pcoinsTip->AddCoin(colOuts[i], Coin(CTxOut(colAmt, GetScriptForDestination(ownerKeys[i].GetPubKey().GetID())), 1, false, false), true);
        pcoinsTip->AddCoin(feeOuts[i], Coin(CTxOut(1 * COIN, GetScriptForDestination(ownerKeys[i].GetPubKey().GetID())), 1, false, false), true);
        vCoinsAdded.push_back(colOuts[i]);
        vCoinsAdded.push_back(feeOuts[i]);
    }

    auto makeDisklessBlock = [&](CBlock& blk, CBlockIndex* pParent, int h) -> CBlockIndex* {
        LOCK(cs_main);
        vHashes.push_back(blk.GetHash());
        CBlockIndex* idx = new CBlockIndex(blk);
        idx->nHeight = h;
        idx->pprev = pParent;
        auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), idx));
        idx->phashBlock = &(ins.first->first);
        idx->BuildSkip();
        vIdxs.push_back(idx);
        chainActive.SetTip(idx);
        pcoinsTip->SetBestBlock(vHashes.back());
        CValidationState st;
        BOOST_REQUIRE_MESSAGE(deterministicMNManager->ProcessBlock(blk, idx, st, *pcoinsTip, false), st.GetRejectReason());
        return idx;
    };

    CBlockIndex* pCursor = pOrigTip;
    for (int h = startH; h <= tipHeight; ++h) {
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pCursor->GetBlockHash();
        blk.nTime = pCursor->nTime + 30;
        blk.nNonce = static_cast<uint32_t>(h);
        if (h == regHeight) {
            for (size_t i = 0; i < 5; ++i) {
                CMutableTransaction mtx;
                mtx.vin.emplace_back(feeOuts[i]);
                dip3::CProRegTx ptx;
                ptx.nVersion = 2;
                ptx.collateralOutpoint = colOuts[i];
                ptx.addr = LookupNumeric("192.168.10.50", static_cast<int>(27999 + i));
                ptx.pubKeyOwner = ownerKeys[i].GetPubKey();
                ptx.blsPubKeyOperator = CBLSPubKey(opBlsKeys[i]);
                BOOST_REQUIRE(ptx.blsPoP.SignPoP(opBlsKeys[i]));
                ptx.keyIDVoting = ownerKeys[i].GetPubKey().GetID();
                ptx.nOperatorReward = 0;
                ptx.scriptPayout = GetScriptForDestination(ownerKeys[i].GetPubKey().GetID());
                ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtx));
                BOOST_REQUIRE(ownerKeys[i].Sign(ptx.GetSignHash(), ptx.vchSig));
                mtx.vout.emplace_back(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx));
                blk.vtx.push_back(CTransaction(mtx));
            }
            blk.hashMerkleRoot = BlockMerkleRoot(blk);
        }
        pCursor = makeDisklessBlock(blk, pCursor, h);
    }

    // Load all 5 operator BLS keys into local amnodeman (Single-IP Multi-MN hot-node simulation)
    for (size_t i = 0; i < 5; ++i) {
        CActiveMasternode amn;
        amn.blsKeyMasternode = opBlsKeys[i];
        amn.pubKeyMasternode = ownerKeys[i].GetPubKey();
        amnodeman.Add(amn);
    }

    // 2. Fund 2 mature DeveloperFundAddress UTXOs (500 KRISTA each) and accrue 12 KRISTA in rewarddb
    const std::string devAddr = Params().DeveloperFundAddress();
    const CScript devFundScript = GetScriptForDestination(DecodeDestination(devAddr));
    const COutPoint treasOut0(GetRandHash(), 0);
    const COutPoint treasOut1(GetRandHash(), 1);
    {
        LOCK(cs_main);
        pcoinsTip->AddCoin(treasOut0, Coin(CTxOut(500 * COIN, devFundScript), 1, false, false), true);
        pcoinsTip->AddCoin(treasOut1, Coin(CTxOut(500 * COIN, devFundScript), 1, false, false), true);
        vCoinsAdded.push_back(treasOut0);
        vCoinsAdded.push_back(treasOut1);
    }
    {
        rewardledger::CRewardLedgerDiff diff;
        std::string errLedger;
        std::vector<std::pair<CScript, CAmount>> credits = {{devFundScript, 12 * COIN}};
        std::map<CScript, rewardledger::CRewardBreakdown> bds;
        bds[devFundScript].nTreasury = 12 * COIN;
        BOOST_REQUIRE_MESSAGE(
            rewardLedgerManager->PrepareBlock(GetRandHash(), uint256(), 1, credits,
                                              rewardledger::CRewardFlushSelection(), diff, &errLedger, &bds),
            errLedger);
        BOOST_REQUIRE(rewardLedgerManager->CommitBlock(diff, false, true));
    }

    // 3. Test "treasury info"
    const UniValue infoRes = CallRPC("treasury info");
    BOOST_CHECK_EQUAL(find_value(infoRes, "developerFundAddress").get_str(), devAddr);
    BOOST_CHECK(find_value(infoRes, "governanceActive").get_bool());
    BOOST_CHECK_EQUAL(find_value(infoRes, "targetSpendHeight").get_int(), 211);
    BOOST_CHECK_EQUAL(find_value(infoRes, "quorumSize").get_int(), 5);
    BOOST_CHECK_EQUAL(find_value(infoRes, "threshold").get_int(), 4);
    BOOST_CHECK_EQUAL(find_value(infoRes, "quorumEpochInterval").get_int(), 10);
    BOOST_CHECK_EQUAL(find_value(infoRes, "localEligibleSignerCount").get_int(), 5);
    BOOST_CHECK_EQUAL(AmountFromValue(find_value(infoRes, "accruedRewardDbBalance")), 12 * COIN);

    // 4. Create an unsigned 2-input proposal spending both treasury UTXOs with OP_RETURN memo
    CKey recipientKey;
    recipientKey.MakeNewKey(true);
    const std::string recipientAddr = EncodeDestination(recipientKey.GetPubKey().GetID());
    const std::string memoText = "KT-TREASURY:AUDIT-2026";

    CMutableTransaction mtxUnsigned;
    mtxUnsigned.nVersion = 2;
    mtxUnsigned.vin.emplace_back(treasOut0);
    mtxUnsigned.vin.emplace_back(treasOut1);
    mtxUnsigned.vout.emplace_back(600 * COIN, GetScriptForDestination(DecodeDestination(recipientAddr)));
    mtxUnsigned.vout.emplace_back(39999000000LL, devFundScript);
    mtxUnsigned.vout.emplace_back(0, CScript() << OP_RETURN << std::vector<unsigned char>(memoText.begin(), memoText.end()));
    const std::string unsignedHex = EncodeHexTx(CTransaction(mtxUnsigned));

    // Inspect unsigned proposal: ecdsaVerified must be false, OP_RETURN text decoded
    {
        UniValue p(UniValue::VARR);
        p.push_back("inspect");
        p.push_back(unsignedHex);
        const UniValue insp = CallRPCParams("treasury", p);
        BOOST_CHECK(!find_value(insp, "ecdsaVerified").get_bool());
        BOOST_CHECK_EQUAL(find_value(insp, "treasuryInputCount").get_int(), 2);
        BOOST_CHECK_EQUAL(AmountFromValue(find_value(insp, "treasuryInputAmount")), 1000 * COIN);
        BOOST_CHECK_EQUAL(AmountFromValue(find_value(insp, "fee")), 1000000LL);
        BOOST_CHECK(find_value(insp, "canonicalSigningHash").isNull());
        const UniValue outs = find_value(insp, "outputs").get_array();
        BOOST_REQUIRE_EQUAL(outs.size(), 3U);
        BOOST_CHECK_EQUAL(find_value(outs[2], "opReturnText").get_str(), memoText);
    }

    // Refuse signshare on unsigned proposal
    {
        UniValue p(UniValue::VARR);
        p.push_back("signshare");
        p.push_back(unsignedHex);
        BOOST_CHECK_THROW(CallRPCParams("treasury", p), std::runtime_error);
    }

    // 5. Load Regtest's public test treasury key (from chainparams.cpp) & run "treasury signproposal"
    {
        const std::vector<unsigned char> regTestSkBytes =
            ParseHex("bd4960dcbd9e7f2223f24e7164ecb6f1fe96fc3a416f5d3a830ba5720c84b8ca");
        CKey regTestTreasKey;
        regTestTreasKey.Set(regTestSkBytes.begin(), regTestSkBytes.end(), /*fCompressed=*/false);
        BOOST_REQUIRE(regTestTreasKey.IsValid());
        BOOST_REQUIRE(HexStr(regTestTreasKey.GetPubKey()) == Params().GetConsensus().strTreasuryPubKey);
        LOCK(pwalletMain->cs_wallet);
        BOOST_REQUIRE(pwalletMain->AddKeyPubKey(regTestTreasKey, regTestTreasKey.GetPubKey()));
    }

    std::string proposalHex;
    std::string canonicalHashHex;
    {
        UniValue p(UniValue::VARR);
        p.push_back("signproposal");
        p.push_back(unsignedHex);
        const UniValue signedRes = CallRPCParams("treasury", p);
        BOOST_CHECK(find_value(signedRes, "ecdsaVerified").get_bool());
        BOOST_CHECK_EQUAL(find_value(signedRes, "treasuryInputCount").get_int(), 2);
        BOOST_CHECK_EQUAL(find_value(signedRes, "signedInputs").get_array().size(), 2U);
        proposalHex = find_value(signedRes, "hex").get_str();
        canonicalHashHex = find_value(signedRes, "canonicalSigningHash").get_str();
        BOOST_REQUIRE_EQUAL(canonicalHashHex.size(), 64U);
    }

    // Inspect ECDSA-signed proposal
    {
        UniValue p(UniValue::VARR);
        p.push_back("inspect");
        p.push_back(proposalHex);
        const UniValue insp = CallRPCParams("treasury", p);
        BOOST_CHECK(find_value(insp, "ecdsaVerified").get_bool());
        BOOST_CHECK(!find_value(insp, "hasQuorumSignature").get_bool());
        BOOST_CHECK_EQUAL(find_value(insp, "canonicalSigningHash").get_str(), canonicalHashHex);
    }

    // 6. Test "treasury signshare" (both filtered single-MN and full Multi-MN)
    const UniValue quorumMembers = find_value(infoRes, "members").get_array();
    BOOST_REQUIRE_EQUAL(quorumMembers.size(), 5U);
    {
        UniValue p(UniValue::VARR);
        p.push_back("signshare");
        p.push_back(proposalHex);
        p.push_back(211);
        p.push_back(find_value(quorumMembers[0], "txhash").get_str());
        p.push_back(find_value(quorumMembers[0], "outidx").get_int());
        const UniValue singleShareRes = CallRPCParams("treasury", p);
        const UniValue sharesArr = find_value(singleShareRes, "shares").get_array();
        BOOST_REQUIRE_EQUAL(sharesArr.size(), 1U);
        BOOST_CHECK_EQUAL(find_value(sharesArr[0], "txhash").get_str(), find_value(quorumMembers[0], "txhash").get_str());
    }

    UniValue allShares;
    {
        UniValue p(UniValue::VARR);
        p.push_back("signshare");
        p.push_back(proposalHex);
        p.push_back(211);
        const UniValue multiShareRes = CallRPCParams("treasury", p);
        BOOST_CHECK_EQUAL(find_value(multiShareRes, "canonicalSigningHash").get_str(), canonicalHashHex);
        allShares = find_value(multiShareRes, "shares").get_array();
        BOOST_REQUIRE_EQUAL(allShares.size(), 5U);
    }

    // 7. Test "treasury combine" with 3 valid shares + 1 forged wrong-domain share + 1 duplicate -> incomplete
    {
        UniValue mixedShares(UniValue::VARR);
        for (size_t i = 0; i < 3; ++i) {
            mixedShares.push_back(allShares[i]);
        }
        // Duplicate of member 0
        mixedShares.push_back(allShares[0]);

        // Forged wrong-domain (LLMQ_BLOCK instead of LLMQ_TREASURY) signature for member 4
        const std::string m4Txhash = find_value(allShares[4], "txhash").get_str();
        const uint32_t m4Outidx = static_cast<uint32_t>(find_value(allShares[4], "outidx").get_int());
        CBLSSecretKey m4Sk;
        for (size_t k = 0; k < 5; ++k) {
            if (colOuts[k].hash.ToString() == m4Txhash && colOuts[k].n == m4Outidx) {
                m4Sk = opBlsKeys[k];
                break;
            }
        }
        BOOST_REQUIRE(m4Sk.IsValid());
        std::vector<unsigned char> wrongDomainSig;
        BOOST_REQUIRE(SignBLSOperatorOnly(uint256S(canonicalHashHex), m4Sk, wrongDomainSig,
                                            GetBLSDomainTag(BLSDomain::LLMQ_BLOCK)));
        UniValue forgedObj(UniValue::VOBJ);
        forgedObj.pushKV("txhash", m4Txhash);
        forgedObj.pushKV("outidx", static_cast<int>(m4Outidx));
        forgedObj.pushKV("sig", HexStr(wrongDomainSig.begin(), wrongDomainSig.end()));
        mixedShares.push_back(forgedObj);

        UniValue p(UniValue::VARR);
        p.push_back("combine");
        p.push_back(proposalHex);
        p.push_back(mixedShares);
        p.push_back(211);
        const UniValue partialRes = CallRPCParams("treasury", p);
        BOOST_CHECK(!find_value(partialRes, "complete").get_bool());
        BOOST_CHECK_EQUAL(find_value(partialRes, "validShareCount").get_int(), 3);
        BOOST_CHECK_EQUAL(find_value(partialRes, "threshold").get_int(), 4);
        BOOST_CHECK_EQUAL(find_value(partialRes, "missingSignatures").get_int(), 1);
        BOOST_CHECK_EQUAL(find_value(partialRes, "rejectedShares").get_array().size(), 2U);
    }

    // 8. Test "treasury combine" with 4 valid shares -> finalized 99B compact O(1) qsig & full consensus validation
    std::string finalHex;
    {
        UniValue fourShares(UniValue::VARR);
        for (size_t i = 0; i < 4; ++i) {
            fourShares.push_back(allShares[i]);
        }
        UniValue p(UniValue::VARR);
        p.push_back("combine");
        p.push_back(proposalHex);
        p.push_back(fourShares);
        p.push_back(211);
        const UniValue finalRes = CallRPCParams("treasury", p);
        BOOST_CHECK(find_value(finalRes, "complete").get_bool());
        BOOST_CHECK(find_value(finalRes, "verified").get_bool());
        BOOST_CHECK_EQUAL(find_value(finalRes, "quorumSigFormat").get_int(), static_cast<int>(llmq::CQuorumSignature::FORMAT_COMPACT_AGG_BLS));
        BOOST_CHECK_EQUAL(find_value(finalRes, "quorumSigBytes").get_int(), 99);
        finalHex = find_value(finalRes, "hex").get_str();
    }

    // 9. Verify finalized tx via "treasury verify", "treasury inspect", and real consensus CheckInputs/AreInputsStandard
    {
        UniValue pv(UniValue::VARR);
        pv.push_back("verify");
        pv.push_back(finalHex);
        pv.push_back(211);
        const UniValue vRes = CallRPCParams("treasury", pv);
        BOOST_CHECK(find_value(vRes, "valid").get_bool());
        BOOST_CHECK_EQUAL(find_value(vRes, "signerCount").get_int(), 4);
        BOOST_CHECK_EQUAL(find_value(vRes, "threshold").get_int(), 4);

        UniValue pi(UniValue::VARR);
        pi.push_back("inspect");
        pi.push_back(finalHex);
        pi.push_back(211);
        const UniValue fInsp = CallRPCParams("treasury", pi);
        BOOST_CHECK(find_value(fInsp, "ecdsaVerified").get_bool());
        BOOST_CHECK(find_value(fInsp, "hasQuorumSignature").get_bool());
        BOOST_CHECK(find_value(fInsp, "quorumSignatureValid").get_bool());
        BOOST_CHECK_EQUAL(find_value(fInsp, "quorumSignerCount").get_int(), 4);
    }

    // Real consensus check on finalized multi-input transaction
    CTransaction finalTx;
    BOOST_REQUIRE(DecodeHexTx(finalTx, finalHex));
    {
        LOCK(cs_main);
        PrecomputedTransactionData precomFinal(finalTx);
        CValidationState stateFinal;
        BOOST_CHECK_MESSAGE(CheckInputs(finalTx, stateFinal, *pcoinsTip, true, STANDARD_SCRIPT_VERIFY_FLAGS, false, precomFinal),
                            FormatStateMessage(stateFinal));
        BOOST_CHECK(AreInputsStandard(finalTx, *pcoinsTip));
    }

    // Tampering output by 1 satoshi must fail "treasury verify"
    {
        CMutableTransaction mtxTamper(finalTx);
        mtxTamper.vout[0].nValue -= 1;
        UniValue pt(UniValue::VARR);
        pt.push_back("verify");
        pt.push_back(EncodeHexTx(CTransaction(mtxTamper)));
        pt.push_back(211);
        const UniValue tRes = CallRPCParams("treasury", pt);
        BOOST_CHECK(!find_value(tRes, "valid").get_bool());
    }
}

BOOST_AUTO_TEST_CASE(rpc_walletprocesspsbt_locked_utxo_and_sign_inputs)
{
    InitCompressedHDWalletForTest();
    const auto k0 = NewBech32AddrAndPubKey();
    const auto k1 = NewBech32AddrAndPubKey();
    const auto dest = NewBech32AddrAndPubKey();

    auto makeWalletCoin = [&](const std::string& addr, CAmount amt) -> COutPoint {
        CMutableTransaction mtx;
        mtx.nVersion = 2;
        mtx.vin.emplace_back(COutPoint(GetRandHash(), 0));
        mtx.vout.emplace_back(amt, GetScriptForDestination(DecodeDestination(addr)));
        CWalletTx wtx(pwalletMain, CTransaction(mtx));
        if (chainActive.Tip()) {
            wtx.hashBlock = chainActive.Tip()->GetBlockHash();
            wtx.nIndex = 0;
        }
        LOCK2(cs_main, pwalletMain->cs_wallet);
        BOOST_REQUIRE(pwalletMain->LoadToWallet(wtx));
        return COutPoint(wtx.GetHash(), 0);
    };

    const COutPoint out0 = makeWalletCoin(k0.first, 5 * COIN);
    const COutPoint out1 = makeWalletCoin(k1.first, 6 * COIN);

    CMutableTransaction mtxSpend;
    mtxSpend.nVersion = 2;
    mtxSpend.vin.emplace_back(out0);
    mtxSpend.vin.emplace_back(out1);
    mtxSpend.vout.emplace_back(10 * COIN, GetScriptForDestination(DecodeDestination(dest.first)));
    const std::string rawPsbt = EncodeBase64PSBT(PartiallySignedTransaction(mtxSpend));

    // Lock out0 cleanly in wallet
    {
        LOCK(pwalletMain->cs_wallet);
        pwalletMain->LockCoin(out0);
        BOOST_REQUIRE(pwalletMain->IsLockedCoin(out0.hash, out0.n));
    }

    // 1. Unrestricted walletprocesspsbt with sign=true must refuse to sign locked UTXO out0
    {
        UniValue p(UniValue::VARR);
        p.push_back(rawPsbt);
        p.push_back(true);
        BOOST_CHECK_THROW(CallRPCParams("walletprocesspsbt", p), std::runtime_error);
    }

    // 2. Targeting locked out0 explicitly via outpoint filter must also throw
    {
        UniValue filter(UniValue::VARR);
        filter.push_back(strprintf("%s:%u", out0.hash.ToString(), out0.n));
        UniValue p(UniValue::VARR);
        p.push_back(rawPsbt);
        p.push_back(true);
        p.push_back("ALL");
        p.push_back(true);
        p.push_back(filter);
        BOOST_CHECK_THROW(CallRPCParams("walletprocesspsbt", p), std::runtime_error);
    }

    // 3. Restricting sign_inputs to index [1] (unlocked out1) succeeds and signs ONLY input 1
    {
        UniValue filter(UniValue::VARR);
        filter.push_back(1);
        UniValue p(UniValue::VARR);
        p.push_back(rawPsbt);
        p.push_back(true);
        p.push_back("ALL");
        p.push_back(true);
        p.push_back(filter);
        const UniValue res = CallRPCParams("walletprocesspsbt", p);
        BOOST_CHECK(!find_value(res, "complete").get_bool());

        PartiallySignedTransaction partialPsbt;
        std::string decodeErr;
        BOOST_REQUIRE(DecodeBase64PSBT(partialPsbt, find_value(res, "psbt").get_str(), decodeErr));
        BOOST_CHECK(partialPsbt.inputs[0].partial_sigs.empty() && partialPsbt.inputs[0].final_script_witness.IsNull());
        BOOST_CHECK(!partialPsbt.inputs[1].final_script_witness.IsNull() || !partialPsbt.inputs[1].partial_sigs.empty());
    }

    // 4. After UnlockCoin(out0), full signing succeeds and completes the PSBT
    {
        LOCK(pwalletMain->cs_wallet);
        pwalletMain->UnlockCoin(out0);
    }
    {
        UniValue p(UniValue::VARR);
        p.push_back(rawPsbt);
        p.push_back(true);
        const UniValue res = CallRPCParams("walletprocesspsbt", p);
        BOOST_CHECK(find_value(res, "complete").get_bool());
    }
}

BOOST_AUTO_TEST_CASE(multiwallet_create_load_unload_routing_and_traversal)
{
    if (pwalletMain) {
        UnregisterValidationInterface(pwalletMain);
        delete pwalletMain;
        pwalletMain = nullptr;
    }
    g_wallet_manager.UnloadAllWallets();
    bitdb.Flush(true);
    bitdb.Reset();
    g_sqlitedb.Flush(true);
    g_sqlitedb.Reset();

    auto callURI = [&](const std::string& method, const UniValue& params, const std::string& uri) -> UniValue {
        JSONRPCRequest req;
        req.strMethod = method;
        req.params = params;
        req.URI = uri;
        req.fHelp = false;
        BOOST_REQUIRE(tableRPC[method]);
        return (*tableRPC[method]->actor)(req);
    };
    auto checkErrorCode = [&](const std::string& method, const UniValue& params, const std::string& uri, int expectedCode) {
        BOOST_CHECK_EXCEPTION(
            callURI(method, params, uri),
            UniValue,
            [&](const UniValue& errObj) {
                return find_value(errObj, "code").get_int() == expectedCode;
            }
        );
    };

    // Initially no managed wallets loaded
    BOOST_CHECK(callURI("listwallets", UniValue(UniValue::VARR), "").get_array().empty());

    // Traversal and unsupported feature flags must be rejected cleanly
    const std::vector<std::string> badNames = {"../evil", "a/../b", "/abs/path", "bad:colon", "bad\\slash", "."};
    for (const std::string& bad : badNames) {
        UniValue p(UniValue::VARR);
        p.push_back(bad);
        checkErrorCode("createwallet", p, "", RPC_INVALID_PARAMETER);
    }
    {
        UniValue pBadPass(UniValue::VARR);
        pBadPass.push_back("w_watch_pass");
        pBadPass.push_back(true);         // disable_private_keys
        pBadPass.push_back(false);        // blank
        pBadPass.push_back("secret");     // passphrase disallowed when disable_private_keys=true
        checkErrorCode("createwallet", pBadPass, "", RPC_INVALID_PARAMETER);
    }
    {
        UniValue pExt(UniValue::VARR);
        pExt.push_back("w_ext");
        pExt.push_back(false);
        pExt.push_back(false);
        pExt.push_back(NullUniValue);
        pExt.push_back(false);
        pExt.push_back(false);
        pExt.push_back(true); // external_signer
        checkErrorCode("createwallet", pExt, "", RPC_INVALID_PARAMETER);
    }

    // 1. Create primary SQLite wallet "w1"
    {
        UniValue p(UniValue::VARR);
        p.push_back("w1");
        const UniValue res = callURI("createwallet", p, "");
        BOOST_CHECK_EQUAL(find_value(res, "name").get_str(), "w1");
        BOOST_CHECK_EQUAL(find_value(res, "format").get_str(), "sqlite");
    }

    const UniValue info1 = callURI("getwalletinfo", UniValue(UniValue::VARR), "");
    BOOST_CHECK_EQUAL(find_value(info1, "walletname").get_str(), "w1");
    BOOST_CHECK_EQUAL(find_value(info1, "format").get_str(), "sqlite");
    BOOST_CHECK_EQUAL(find_value(info1, "private_keys_enabled").get_bool(), true);
    BOOST_CHECK_EQUAL(find_value(info1, "avoid_reuse").get_bool(), false);
    BOOST_CHECK_EQUAL(find_value(info1, "descriptors").get_bool(), false);
    BOOST_CHECK_EQUAL(find_value(info1, "external_signer").get_bool(), false);

    // 2. Create second watch-only blank SQLite wallet "w2_watch"
    {
        UniValue p(UniValue::VARR);
        p.push_back("w2_watch");
        p.push_back(true);         // disable_private_keys
        p.push_back(true);         // blank
        p.push_back(NullUniValue); // passphrase
        p.push_back(true);         // avoid_reuse
        const UniValue res = callURI("createwallet", p, "");
        BOOST_CHECK_EQUAL(find_value(res, "name").get_str(), "w2_watch");
        BOOST_CHECK_EQUAL(find_value(res, "format").get_str(), "sqlite");
    }

    const UniValue loaded = callURI("listwallets", UniValue(UniValue::VARR), "");
    BOOST_REQUIRE_EQUAL(loaded.size(), 2U);
    const UniValue dirRes = callURI("listwalletdir", UniValue(UniValue::VARR), "");
    BOOST_CHECK_GE(find_value(dirRes, "wallets").size(), 2U);

    // Multi-wallet bare call without /wallet/<name> must fail with RPC_WALLET_NOT_SPECIFIED
    checkErrorCode("getwalletinfo", UniValue(UniValue::VARR), "", RPC_WALLET_NOT_SPECIFIED);
    checkErrorCode("getwalletinfo", UniValue(UniValue::VARR), "/wallet/missing_wallet", RPC_WALLET_NOT_FOUND);
    checkErrorCode("getwalletinfo", UniValue(UniValue::VARR), "/wallet/../evil", RPC_INVALID_PARAMETER);

    // Explicit /wallet/<name> URI routing isolates w1 and w2_watch
    const UniValue r1 = callURI("getwalletinfo", UniValue(UniValue::VARR), "/wallet/w1");
    BOOST_CHECK_EQUAL(find_value(r1, "walletname").get_str(), "w1");
    BOOST_CHECK_EQUAL(find_value(r1, "private_keys_enabled").get_bool(), true);

    const UniValue r2 = callURI("getwalletinfo", UniValue(UniValue::VARR), "/wallet/w2_watch");
    BOOST_CHECK_EQUAL(find_value(r2, "walletname").get_str(), "w2_watch");
    BOOST_CHECK_EQUAL(find_value(r2, "private_keys_enabled").get_bool(), false);
    BOOST_CHECK_EQUAL(find_value(r2, "avoid_reuse").get_bool(), true);

    BOOST_CHECK(callURI("getnewaddress", UniValue(UniValue::VARR), "/wallet/w1").isStr());
    checkErrorCode("getnewaddress", UniValue(UniValue::VARR), "/wallet/w2_watch", RPC_WALLET_ERROR);

    // 3. Batch RPC routing via JSONRPCExecBatch(..., strURI)
    if (RPCIsInWarmup(nullptr)) {
        SetRPCWarmupFinished();
    }
    {
        UniValue batch(UniValue::VARR);
        {
            UniValue q1(UniValue::VOBJ);
            q1.pushKV("method", "getwalletinfo");
            q1.pushKV("id", 1);
            batch.push_back(q1);

            UniValue q2(UniValue::VOBJ);
            q2.pushKV("method", "getnewaddress");
            q2.pushKV("id", 2);
            batch.push_back(q2);
        }

        UniValue parsed1;
        BOOST_REQUIRE(parsed1.read(JSONRPCExecBatch(batch, "/wallet/w1")));
        BOOST_REQUIRE_EQUAL(parsed1.size(), 2U);
        BOOST_CHECK(find_value(parsed1[0], "error").isNull());
        BOOST_CHECK_EQUAL(find_value(find_value(parsed1[0], "result"), "walletname").get_str(), "w1");
        BOOST_CHECK(find_value(parsed1[1], "error").isNull());
        BOOST_CHECK(find_value(parsed1[1], "result").isStr());

        UniValue parsed2;
        BOOST_REQUIRE(parsed2.read(JSONRPCExecBatch(batch, "/wallet/w2_watch")));
        BOOST_REQUIRE_EQUAL(parsed2.size(), 2U);
        BOOST_CHECK(find_value(parsed2[0], "error").isNull());
        BOOST_CHECK_EQUAL(find_value(find_value(parsed2[0], "result"), "walletname").get_str(), "w2_watch");
        BOOST_CHECK(!find_value(parsed2[1], "error").isNull());
        BOOST_CHECK_EQUAL(find_value(find_value(parsed2[1], "error"), "code").get_int(), RPC_WALLET_ERROR);
    }

    // 4. unloadwallet & loadwallet roundtrip + ambiguity guards
    {
        UniValue pBoth(UniValue::VARR);
        pBoth.push_back("w1");
        checkErrorCode("unloadwallet", pBoth, "/wallet/w1", RPC_INVALID_PARAMETER);
        checkErrorCode("unloadwallet", UniValue(UniValue::VARR), "", RPC_WALLET_NOT_SPECIFIED);

        UniValue pUnload1(UniValue::VARR);
        pUnload1.push_back("w1");
        callURI("unloadwallet", pUnload1, "");
        BOOST_CHECK_EQUAL(callURI("listwallets", UniValue(UniValue::VARR), "").size(), 1U);

        UniValue pLoad1(UniValue::VARR);
        pLoad1.push_back("w1");
        const UniValue loadRes = callURI("loadwallet", pLoad1, "");
        BOOST_CHECK_EQUAL(find_value(loadRes, "name").get_str(), "w1");
        BOOST_CHECK_EQUAL(find_value(loadRes, "format").get_str(), "sqlite");
        checkErrorCode("loadwallet", pLoad1, "", RPC_WALLET_ALREADY_LOADED);

        callURI("unloadwallet", pUnload1, "");
        callURI("unloadwallet", UniValue(UniValue::VARR), ""); // only w2_watch remains
        BOOST_CHECK(callURI("listwallets", UniValue(UniValue::VARR), "").get_array().empty());
    }

    g_sqlitedb.Flush(true);
    g_sqlitedb.Reset();
    boost::system::error_code ec;
    fs::remove_all(WalletManager::GetWalletDir() / "wallets" / "w1", ec);
    fs::remove_all(WalletManager::GetWalletDir() / "wallets" / "w2_watch", ec);
}

BOOST_AUTO_TEST_SUITE_END()
#endif
