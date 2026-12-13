// Copyright (c) 2018-2024 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "blockfilter.h"
#include "chainparams.h"
#include "hash.h"
#include "index/blockfilterindex.h"
#include "main.h"
#include "primitives/block.h"
#include "primitives/transaction.h"
#include "rpc/protocol.h"
#include "rpc/server.h"
#include "script/script.h"
#include "streams.h"
#include "test/test_kristatech.h"
#include "uint256.h"
#include "undo.h"
#include "utilstrencodings.h"

#include <boost/test/unit_test.hpp>
#include <univalue.h>

#include <set>
#include <stdexcept>
#include <vector>

namespace {

struct ScopedFilterIndexGuard {
    std::unique_ptr<BlockFilterIndex> prev;
    ScopedFilterIndexGuard() : prev(std::move(g_blockfilter_index)) {}
    ~ScopedFilterIndexGuard()
    {
        if (g_blockfilter_index) {
            g_blockfilter_index->Flush();
            g_blockfilter_index.reset();
        }
        g_blockfilter_index = std::move(prev);
    }
};

UniValue CallFilterRPC(const std::string& method, const UniValue& params)
{
    JSONRPCRequest req;
    req.strMethod = method;
    req.params = params;
    req.fHelp = false;
    BOOST_REQUIRE(tableRPC[method]);
    return (*tableRPC[method]->actor)(req);
}

GCSFilter::Element MakeElement(uint32_t idx)
{
    GCSFilter::Element el(4);
    el[0] = static_cast<unsigned char>(idx & 0xff);
    el[1] = static_cast<unsigned char>((idx >> 8) & 0xff);
    el[2] = static_cast<unsigned char>((idx >> 16) & 0xff);
    el[3] = static_cast<unsigned char>((idx >> 24) & 0xff);
    return el;
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(blockfilter_tests, TestingSetup)

BOOST_AUTO_TEST_CASE(filter_type_helpers)
{
    BOOST_CHECK_EQUAL(BlockFilterTypeName(BlockFilterType::BASIC), "basic");
    BOOST_CHECK_EQUAL(BlockFilterTypeName(BlockFilterType::INVALID), "");

    BlockFilterType parsed = BlockFilterType::INVALID;
    BOOST_CHECK(BlockFilterTypeByName("basic", parsed));
    BOOST_CHECK(parsed == BlockFilterType::BASIC);
    BOOST_CHECK(!BlockFilterTypeByName("unknown", parsed));

    BOOST_CHECK_EQUAL(AllBlockFilterTypes().size(), 1U);
    BOOST_CHECK(AllBlockFilterTypes().count(BlockFilterType::BASIC) == 1U);
    BOOST_CHECK_EQUAL(ListBlockFilterTypes(), "basic");
}

BOOST_AUTO_TEST_CASE(gcsfilter_roundtrip_and_match)
{
    const GCSFilter::Params params(0x0011223344556677ULL, 0x8899aabbccddeeffULL, BASIC_FILTER_P, BASIC_FILTER_M);

    // Empty filter behavior
    GCSFilter empty_filter(params);
    BOOST_CHECK_EQUAL(empty_filter.GetN(), 0U);
    BOOST_CHECK_EQUAL(empty_filter.GetEncoded().size(), 1U);
    BOOST_CHECK_EQUAL(empty_filter.GetEncoded()[0], 0);
    BOOST_CHECK(!empty_filter.Match(MakeElement(42)));

    // Populate 100 distinct elements
    GCSFilter::ElementSet included;
    for (uint32_t i = 0; i < 100; ++i) {
        included.insert(MakeElement(i));
    }

    GCSFilter built(params, included);
    BOOST_CHECK_EQUAL(built.GetN(), 100U);

    // Zero false negatives across all included elements
    for (uint32_t i = 0; i < 100; ++i) {
        BOOST_CHECK(built.Match(MakeElement(i)));
    }
    BOOST_CHECK(built.MatchAny(included));

    // Reconstruct from encoded bytes and confirm identical matching
    GCSFilter decoded(params, built.GetEncoded());
    BOOST_CHECK_EQUAL(decoded.GetN(), 100U);
    BOOST_CHECK(decoded.GetEncoded() == built.GetEncoded());
    for (uint32_t i = 0; i < 100; ++i) {
        BOOST_CHECK(decoded.Match(MakeElement(i)));
    }

    // Verify false positive rate across 2000 excluded items (expected ~ 2000/784931 << 1)
    int false_positives = 0;
    GCSFilter::ElementSet excluded_batch;
    for (uint32_t i = 10000; i < 12000; ++i) {
        const GCSFilter::Element el = MakeElement(i);
        excluded_batch.insert(el);
        if (decoded.Match(el)) {
            ++false_positives;
        }
    }
    BOOST_CHECK_LE(false_positives, 3);
    BOOST_CHECK_EQUAL(decoded.MatchAny(excluded_batch), false_positives > 0);
}

BOOST_AUTO_TEST_CASE(gcsfilter_golomb_msb_and_validation)
{
    // Exact BIP-158 bit encoding test with known small parameters (P=2, M=10, F=10):
    // N=1, element delta=9 -> q = 9 >> 2 = 2 (bits 1,1,0), r = 9 & 3 = 1 (bits 0,1)
    // Byte: 11001000 = 0xC8, prefixed by CompactSize(1) = 0x01.
    const GCSFilter::Params small_params(1, 2, 2, 10);
    std::vector<unsigned char> exact_encoded = {0x01, 0xC8};
    GCSFilter f(small_params, exact_encoded);
    BOOST_CHECK_EQUAL(f.GetN(), 1U);

    // Invalid P (> 32)
    BOOST_CHECK_THROW(GCSFilter(GCSFilter::Params(0, 0, 33, 10)), std::invalid_argument);
    BOOST_CHECK_THROW(GCSFilter(GCSFilter::Params(0, 0, 33, 10), exact_encoded), std::ios_base::failure);

    // Invalid M == 0
    BOOST_CHECK_THROW(GCSFilter(GCSFilter::Params(0, 0, 19, 0)), std::invalid_argument);

    // Domain violation: delta == F (for N=1, M=10, F=10: value 10 is outside [0, 10))
    // 10 = q=2 (110), r=2 (10) -> 0b11010000 = 0xD0
    BOOST_CHECK_THROW(GCSFilter(small_params, std::vector<unsigned char>{0x01, 0xD0}), std::ios_base::failure);

    // Non-zero trailing padding bit in last byte (for N=1, P=2, delta=0 -> 00000000 = 0x00 vs 0x01)
    BOOST_CHECK_THROW(GCSFilter(small_params, std::vector<unsigned char>{0x01, 0x01}), std::ios_base::failure);

    // Excess trailing bytes (>= 8 bits left)
    BOOST_CHECK_THROW(GCSFilter(small_params, std::vector<unsigned char>{0x01, 0x00, 0x00}), std::ios_base::failure);

    // Truncated stream (N=1 requires at least P+1 bits, empty bitstream fails)
    BOOST_CHECK_THROW(GCSFilter(small_params, std::vector<unsigned char>{0x01}), std::ios_base::failure);

    // skip_decode_check permits lazy construct while Match safely catches domain overflow without UB
    GCSFilter corrupt_skipped(small_params, std::vector<unsigned char>{0x01, 0xD0}, /*skip_decode_check=*/true);
    BOOST_CHECK(!corrupt_skipped.Match(MakeElement(0)));
}

BOOST_AUTO_TEST_CASE(blockfilter_basic_construction_and_header)
{
    CScript script_cb = CScript() << OP_DUP << OP_HASH160 << ParseHex("00112233445566778899aabbccddeeff00112233") << OP_EQUALVERIFY << OP_CHECKSIG;
    CScript script_op_ret = CScript() << OP_RETURN << ParseHex("deadbeef");
    CScript script_spent_in = CScript() << OP_1 << ParseHex("1111111111111111111111111111111111111111");
    CScript script_tx_out = CScript() << OP_2 << ParseHex("2222222222222222222222222222222222222222");
    CScript script_absent = CScript() << OP_3 << ParseHex("3333333333333333333333333333333333333333");

    CBlock block;
    block.nVersion = 12;
    block.nTime = 1700000000;
    block.nBits = 0x1e0fffff;
    block.nNonce = 7;

    CMutableTransaction cb;
    cb.vin.resize(1);
    cb.vin[0].prevout.SetNull();
    cb.vin[0].scriptSig = CScript() << 1 << OP_0;
    cb.vout.resize(2);
    cb.vout[0].nValue = 50 * COIN;
    cb.vout[0].scriptPubKey = script_cb;
    cb.vout[1].nValue = 0;
    cb.vout[1].scriptPubKey = script_op_ret;
    block.vtx.push_back(CTransaction(cb));

    CMutableTransaction tx1;
    tx1.vin.resize(1);
    tx1.vin[0].prevout = COutPoint(uint256S("0x1234"), 0);
    tx1.vout.resize(2);
    tx1.vout[0].nValue = 0;
    tx1.vout[0].scriptPubKey = CScript(); // empty coinstake-style marker omitted
    tx1.vout[1].nValue = 10 * COIN;
    tx1.vout[1].scriptPubKey = script_tx_out;
    block.vtx.push_back(CTransaction(tx1));

    CBlockUndo undo;
    undo.vtxundo.resize(1);
    undo.vtxundo[0].vprevout.emplace_back(CTxOut(10 * COIN, script_spent_in), 0, false, false);

    BlockFilter bf(BlockFilterType::BASIC, block, undo);
    BOOST_CHECK(bf.GetFilterType() == BlockFilterType::BASIC);
    BOOST_CHECK(bf.GetBlockHash() == block.GetHash());
    // Must contain coinbase output, spent prevout, and tx output, but NOT OP_RETURN or empty script
    BOOST_CHECK_EQUAL(bf.GetFilter().GetN(), 3U);
    BOOST_CHECK(bf.GetFilter().Match(GCSFilter::Element(script_cb.begin(), script_cb.end())));
    BOOST_CHECK(bf.GetFilter().Match(GCSFilter::Element(script_spent_in.begin(), script_spent_in.end())));
    BOOST_CHECK(bf.GetFilter().Match(GCSFilter::Element(script_tx_out.begin(), script_tx_out.end())));
    BOOST_CHECK(!bf.GetFilter().Match(GCSFilter::Element(script_op_ret.begin(), script_op_ret.end())));
    BOOST_CHECK(!bf.GetFilter().Match(GCSFilter::Element()));
    BOOST_CHECK(!bf.GetFilter().Match(GCSFilter::Element(script_absent.begin(), script_absent.end())));

    // Verify BIP-157 header chaining: dSHA256(filter_hash || prev_header)
    const uint256 prev_header = uint256S("0xaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    const uint256 fhash = bf.GetHash();
    const uint256 expected_header = Hash(fhash.begin(), fhash.end(), prev_header.begin(), prev_header.end());
    BOOST_CHECK(bf.ComputeHeader(prev_header) == expected_header);

    // Wire serialization round-trip
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << bf;
    BlockFilter bf2;
    ss >> bf2;
    BOOST_CHECK(bf2.GetFilterType() == BlockFilterType::BASIC);
    BOOST_CHECK(bf2.GetBlockHash() == bf.GetBlockHash());
    BOOST_CHECK(bf2.GetEncodedFilter() == bf.GetEncodedFilter());
    BOOST_CHECK(bf2.GetHash() == bf.GetHash());
}

BOOST_AUTO_TEST_CASE(blockfilter_index_sync_lookup_rewind_and_rpcs)
{
    ScopedFilterIndexGuard guard;

    // Memory-backed BlockFilterIndex initialized against TestingSetup's genesis chain
    g_blockfilter_index.reset(new BlockFilterIndex(BlockFilterType::BASIC, DEFAULT_FILTER_INDEX_CACHE, /*f_memory=*/true, /*f_wipe=*/true));
    BOOST_REQUIRE(g_blockfilter_index->Init(chainActive));
    BOOST_CHECK(g_blockfilter_index->IsSynced());
    BOOST_CHECK_EQUAL(g_blockfilter_index->GetBestBlockHeight(), 0);

    const CBlockIndex* genesis = chainActive.Genesis();
    BOOST_REQUIRE(genesis != nullptr);

    BlockFilter genesis_filter;
    uint256 genesis_header;
    BOOST_CHECK(g_blockfilter_index->LookupFilter(genesis, genesis_filter));
    BOOST_CHECK(g_blockfilter_index->LookupFilterHeader(genesis, genesis_header));
    BOOST_CHECK(genesis_filter.ComputeHeader(uint256()) == genesis_header);

    // Append synthetic connected block index at height 1 and write a filter
    CBlock blk1;
    blk1.nVersion = 1;
    blk1.hashPrevBlock = genesis->GetBlockHash();
    blk1.nTime = genesis->GetBlockTime() + 60;
    blk1.nBits = genesis->nBits;
    blk1.nNonce = 1;
    CMutableTransaction cb1;
    cb1.vin.resize(1);
    cb1.vin[0].prevout.SetNull();
    cb1.vin[0].scriptSig = CScript() << 1 << OP_1;
    cb1.vout.resize(1);
    cb1.vout[0].nValue = 10 * COIN;
    cb1.vout[0].scriptPubKey = CScript() << OP_TRUE;
    blk1.vtx.push_back(CTransaction(cb1));

    CBlockIndex* pindex1 = new CBlockIndex(blk1);
    pindex1->pprev = chainActive.Genesis();
    pindex1->nHeight = 1;
    uint256 hash1 = blk1.GetHash();
    pindex1->phashBlock = &mapBlockIndex.emplace(hash1, pindex1).first->first;
    pindex1->BuildSkip();
    CBlockUndo empty_undo;
    BOOST_CHECK(g_blockfilter_index->WriteBlock(blk1, pindex1, &empty_undo));
    BOOST_CHECK_EQUAL(g_blockfilter_index->GetBestBlockHeight(), 1);

    std::vector<BlockFilter> range_filters;
    std::vector<uint256> range_hashes;
    BOOST_CHECK(g_blockfilter_index->LookupFilterRange(0, pindex1, range_filters));
    BOOST_CHECK(g_blockfilter_index->LookupFilterHashRange(0, pindex1, range_hashes));
    BOOST_REQUIRE_EQUAL(range_filters.size(), 2U);
    BOOST_REQUIRE_EQUAL(range_hashes.size(), 2U);
    BOOST_CHECK(range_hashes[1] == range_filters[1].GetHash());

    uint256 hdr1;
    BOOST_CHECK(g_blockfilter_index->LookupFilterHeader(pindex1, hdr1));
    BOOST_CHECK(range_filters[1].ComputeHeader(genesis_header) == hdr1);

    // Lock-minimal hash-based lookups used by cs_main-free BIP-157 P2P handlers
    BlockFilter bf_by_hash;
    uint256 hdr_by_hash;
    uint256 fhash_by_hash;
    BOOST_CHECK(g_blockfilter_index->LookupFilterByHash(hash1, 1, bf_by_hash));
    BOOST_CHECK(bf_by_hash.GetEncodedFilter() == range_filters[1].GetEncodedFilter());
    BOOST_CHECK(g_blockfilter_index->LookupFilterHeaderByHash(hash1, 1, hdr_by_hash));
    BOOST_CHECK(hdr_by_hash == hdr1);
    BOOST_CHECK(g_blockfilter_index->LookupFilterHashByHash(hash1, 1, fhash_by_hash));
    BOOST_CHECK(fhash_by_hash == range_hashes[1]);
    BOOST_CHECK(!g_blockfilter_index->LookupFilterByHash(hash1, 2, bf_by_hash));
    BOOST_CHECK(!g_blockfilter_index->LookupFilterHeaderByHash(hash1, -1, hdr_by_hash));
    BOOST_CHECK(!g_blockfilter_index->LookupFilterHashByHash(hash1, 2, fhash_by_hash));

    // RPCs: getblockfilter & getindexinfo on genesis
    UniValue gbf_params(UniValue::VARR);
    gbf_params.push_back(genesis->GetBlockHash().GetHex());
    gbf_params.push_back("basic");
    UniValue gbf_res = CallFilterRPC("getblockfilter", gbf_params);
    BOOST_CHECK_EQUAL(gbf_res["header"].get_str(), genesis_header.GetHex());
    BOOST_CHECK_EQUAL(gbf_res["filter"].get_str(), HexStr(genesis_filter.GetEncodedFilter().begin(), genesis_filter.GetEncodedFilter().end()));

    UniValue idx_res = CallFilterRPC("getindexinfo", UniValue(UniValue::VARR));
    BOOST_REQUIRE(idx_res.exists("basic block filter index"));
    BOOST_CHECK_EQUAL(idx_res["basic block filter index"]["synced"].get_bool(), true);
    BOOST_CHECK_EQUAL(idx_res["basic block filter index"]["best_block_height"].get_int(), 1);

    // Rewind to genesis (height 0)
    BOOST_CHECK(g_blockfilter_index->RewindTo(genesis));
    BOOST_CHECK_EQUAL(g_blockfilter_index->GetBestBlockHeight(), 0);
    BOOST_CHECK(!g_blockfilter_index->LookupFilter(pindex1, genesis_filter));

    // RewindTo missing target header in DB must fail closed without advancing/clearing state
    BOOST_REQUIRE(g_blockfilter_index->WriteBlock(blk1, pindex1, &empty_undo));
    CBlockIndex unindexed;
    unindexed.nHeight = 0;
    const uint256 unindexedHash = uint256S("0xdeadbeef");
    unindexed.phashBlock = &unindexedHash;
    BOOST_CHECK(!g_blockfilter_index->RewindTo(&unindexed));
    BOOST_CHECK_EQUAL(g_blockfilter_index->GetBestBlockHeight(), 1);
    BOOST_CHECK(g_blockfilter_index->RewindTo(genesis));
}

BOOST_AUTO_TEST_SUITE_END()
