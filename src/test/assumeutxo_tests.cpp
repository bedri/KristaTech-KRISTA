// Copyright (c) 2020-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "adam.h"
#include "chainparams.h"
#include "coins.h"
#include "consensus/validation.h"
#include "crypto/bls.h"
#include "crypto/muhash.h"
#include "evo/deterministicmns.h"
#include "evo/rewardledger.h"
#include "fs.h"
#include "index/blockfilterindex.h"
#include "index/coinstatsindex.h"
#include "key.h"
#include "main.h"
#include "netbase.h"
#include "primitives/block.h"
#include "primitives/transaction.h"
#include "rpc/server.h"
#include "script/script.h"
#include "test/test_kristatech.h"
#include "txdb.h"
#include "uint256.h"
#include "undo.h"
#include "util.h"
#include "utxo_snapshot.h"

#include <boost/test/unit_test.hpp>
#include <univalue.h>

#include <cstdio>
#include <cstring>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

extern void CheckBlockIndex();

namespace {

UniValue CallBlockchainRPC(const std::string& method, const UniValue& params)
{
    JSONRPCRequest req;
    req.strMethod = method;
    req.params = params;
    req.fHelp = false;
    BOOST_REQUIRE(tableRPC[method]);
    return (*tableRPC[method]->actor)(req);
}

UniValue CallBlockchainRPCOk(const std::string& method, const UniValue& params)
{
    try {
        return CallBlockchainRPC(method, params);
    } catch (const UniValue& e) {
        BOOST_FAIL(method + " failed: " + e.write());
        return UniValue();
    }
}

struct AssumeUtxoTestGuard {
    CBaseChainParams::Network prevNetwork;
    std::map<std::string, std::string> prevMapArgs;
    bool prevCheckBlockIndex;
    bool prevAssumeUtxoLoaded;
    int prevSnapshotBaseHeight;
    uint256 prevSnapshotBaseHash;
    std::unique_ptr<CoinStatsIndex> prevCoinStats;
    std::unique_ptr<BlockFilterIndex> prevFilterIndex;
    std::unique_ptr<dip3::CDeterministicMNManager> prevMnMgr;
    std::unique_ptr<rewardledger::CRewardLedgerManager> prevRewardMgr;

    AssumeUtxoTestGuard()
        : prevNetwork(Params().NetworkID()),
          prevMapArgs(mapArgs),
          prevCheckBlockIndex(fCheckBlockIndex),
          prevAssumeUtxoLoaded(fAssumeUtxoLoaded),
          prevSnapshotBaseHeight(g_snapshot_base_height),
          prevSnapshotBaseHash(g_snapshot_base_hash),
          prevCoinStats(std::move(g_coinstats_index)),
          prevFilterIndex(std::move(g_blockfilter_index)),
          prevMnMgr(std::move(deterministicMNManager)),
          prevRewardMgr(std::move(rewardLedgerManager))
    {
    }

    ~AssumeUtxoTestGuard()
    {
        if (g_coinstats_index) {
            g_coinstats_index->Flush();
            g_coinstats_index.reset();
        }
        if (g_blockfilter_index) {
            g_blockfilter_index->Flush();
            g_blockfilter_index.reset();
        }
        ClearTrustedAssumeutxo();
        UnloadBlockIndex();

        deterministicMNManager = std::move(prevMnMgr);
        rewardLedgerManager = std::move(prevRewardMgr);
        g_coinstats_index = std::move(prevCoinStats);
        g_blockfilter_index = std::move(prevFilterIndex);

        fCheckBlockIndex = prevCheckBlockIndex;
        fAssumeUtxoLoaded = prevAssumeUtxoLoaded;
        g_snapshot_base_height = prevSnapshotBaseHeight;
        g_snapshot_base_hash = prevSnapshotBaseHash;
        mapArgs = prevMapArgs;
        SelectParams(prevNetwork);
    }
};

void ResetCleanRegtestEnv(CCoinsViewDB*& coinsdb)
{
    UnloadBlockIndex();
    SelectParams(CBaseChainParams::REGTEST);
    delete pcoinsTip;
    pcoinsTip = nullptr;
    delete coinsdb;
    coinsdb = nullptr;
    delete pblocktree;
    pblocktree = new CBlockTreeDB(1 << 20, true);
    coinsdb = new CCoinsViewDB(1 << 23, true);
    pcoinsTip = new CCoinsViewCache(coinsdb);
    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, /*fMemory=*/true, /*fWipe=*/true));
    rewardLedgerManager.reset(new rewardledger::CRewardLedgerManager(1 << 20, /*fMemory=*/true, /*fWipe=*/true));
    fTxIndex = false;
    mapArgs["-txindex"] = "0";
    fAssumeUtxoLoaded = false;
    g_snapshot_base_height = -1;
    g_snapshot_base_hash.SetNull();

    BOOST_REQUIRE(InitBlockIndex());
    {
        CValidationState state;
        BOOST_REQUIRE(ActivateBestChain(state));
    }
}

CScript MakeTestP2PKH(unsigned char tag)
{
    std::vector<unsigned char> hash(20, tag);
    return CScript() << OP_DUP << OP_HASH160 << hash << OP_EQUALVERIFY << OP_CHECKSIG;
}

std::vector<unsigned char> ReadBinaryFile(const fs::path& p)
{
    FILE* f = fsbridge::fopen(p, "rb");
    BOOST_REQUIRE(f != nullptr);
    BOOST_REQUIRE_EQUAL(std::fseek(f, 0, SEEK_END), 0);
    const long sz = std::ftell(f);
    BOOST_REQUIRE(sz >= 0);
    BOOST_REQUIRE_EQUAL(std::fseek(f, 0, SEEK_SET), 0);
    std::vector<unsigned char> buf(static_cast<size_t>(sz));
    if (!buf.empty()) {
        BOOST_REQUIRE_EQUAL(std::fread(buf.data(), 1, buf.size(), f), buf.size());
    }
    std::fclose(f);
    return buf;
}

void WriteBinaryFile(const fs::path& p, const std::vector<unsigned char>& buf)
{
    FILE* f = fsbridge::fopen(p, "wb");
    BOOST_REQUIRE(f != nullptr);
    if (!buf.empty()) {
        BOOST_REQUIRE_EQUAL(std::fwrite(buf.data(), 1, buf.size(), f), buf.size());
    }
    std::fclose(f);
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(assumeutxo_tests, TestingSetup)

BOOST_AUTO_TEST_CASE(assumeutxo_arg_parsing)
{
    AssumeutxoData parsed;
    std::string err;
    const std::string blkHex = uint256S("0x0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef").GetHex();
    const std::string snapHex = uint256S("0xfedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210").GetHex();

    BOOST_CHECK(ParseAssumeutxoArg("500:" + blkHex + ":" + snapHex, parsed, err));
    BOOST_CHECK_EQUAL(parsed.height, 500);
    BOOST_CHECK_EQUAL(parsed.blockhash.GetHex(), blkHex);
    BOOST_CHECK_EQUAL(parsed.snapshot_hash.GetHex(), snapHex);

    BOOST_CHECK(!ParseAssumeutxoArg("-1:" + blkHex + ":" + snapHex, parsed, err));
    BOOST_CHECK(!ParseAssumeutxoArg("500:" + blkHex, parsed, err));
    BOOST_CHECK(!ParseAssumeutxoArg("500:" + blkHex + ":" + snapHex + ":extra", parsed, err));
    BOOST_CHECK(!ParseAssumeutxoArg("500:deadbeef:" + snapHex, parsed, err));
    BOOST_CHECK(!ParseAssumeutxoArg("500:" + blkHex + ":not_hex", parsed, err));
}

BOOST_AUTO_TEST_CASE(gettxoutsetinfo_and_coinstatsindex_rpc)
{
    AssumeUtxoTestGuard guard;
    ResetCleanRegtestEnv(pcoinsdbview);

    fCheckBlockIndex = false;
    LOCK(cs_main);
    CBlockIndex* pindex0 = chainActive.Genesis();
    BOOST_REQUIRE(pindex0 != nullptr);

    g_coinstats_index.reset(new CoinStatsIndex(DEFAULT_COINSTATS_INDEX_CACHE, /*f_memory=*/true, /*f_wipe=*/true));
    CBlockUndo emptyUndo;
    BOOST_REQUIRE(g_coinstats_index->WriteBlock(Params().GenesisBlock(), pindex0, &emptyUndo));

    std::vector<uint256> ownedHashes(2);
    std::vector<CBlockIndex*> ownedNodes;
    auto pushBlock = [&](CBlockIndex* prev, int h, const CBlock& blk, const CBlockUndo& undo) -> CBlockIndex* {
        CBlockIndex* node = new CBlockIndex();
        node->pprev = prev;
        node->nHeight = h;
        node->nTime = prev->nTime + 60;
        node->nBits = prev->nBits;
        node->nNonce = static_cast<unsigned int>(h);
        ownedHashes[h - 1] = blk.GetHash();
        node->phashBlock = &ownedHashes[h - 1];
        node->nStatus = BLOCK_VALID_SCRIPTS;
        ownedNodes.push_back(node);
        chainActive.SetTip(node);
        mapBlockIndex[ownedHashes[h - 1]] = node;
        BOOST_REQUIRE(g_coinstats_index->WriteBlock(blk, node, &undo));
        return node;
    };

    // Block 1: 50 KRISTA
    CMutableTransaction tx1;
    tx1.vin.resize(1);
    tx1.vin[0].prevout.SetNull();
    tx1.vout.emplace_back(50 * COIN, MakeTestP2PKH(0x11));
    CBlock blk1;
    blk1.hashPrevBlock = pindex0->GetBlockHash();
    blk1.vtx.emplace_back(tx1);
    UpdateCoins(blk1.vtx[0], *pcoinsTip, 1);
    CBlockUndo undo1;
    CBlockIndex* pindex1 = pushBlock(pindex0, 1, blk1, undo1);

    // Block 2: 25 KRISTA
    CMutableTransaction tx2;
    tx2.vin.resize(1);
    tx2.vin[0].prevout.SetNull();
    tx2.vout.emplace_back(25 * COIN, MakeTestP2PKH(0x22));
    CBlock blk2;
    blk2.hashPrevBlock = pindex1->GetBlockHash();
    blk2.vtx.emplace_back(tx2);
    UpdateCoins(blk2.vtx[0], *pcoinsTip, 2);
    CBlockUndo undo2;
    CBlockIndex* pindex2 = pushBlock(pindex1, 2, blk2, undo2);
    pcoinsTip->SetBestBlock(pindex2->GetBlockHash());
    BOOST_REQUIRE(pcoinsTip->Flush());

    // 1. Default hash_serialized_2
    UniValue resSer = CallBlockchainRPC("gettxoutsetinfo", UniValue(UniValue::VARR));
    BOOST_CHECK_EQUAL(resSer["height"].get_int(), 2);
    BOOST_CHECK_EQUAL(resSer["txouts"].get_int64(), 2);
    BOOST_CHECK(resSer.exists("hash_serialized_2"));

    // 2. MuHash via index vs direct live scan must agree bit-for-bit
    UniValue argsIdx(UniValue::VARR);
    argsIdx.push_back("muhash");
    argsIdx.push_back(NullUniValue);
    argsIdx.push_back(true);
    UniValue resMhIdx = CallBlockchainRPC("gettxoutsetinfo", argsIdx);

    UniValue argsLive(UniValue::VARR);
    argsLive.push_back("muhash");
    argsLive.push_back(NullUniValue);
    argsLive.push_back(false);
    UniValue resMhLive = CallBlockchainRPC("gettxoutsetinfo", argsLive);

    BOOST_CHECK_EQUAL(resMhIdx["muhash"].get_str(), resMhLive["muhash"].get_str());
    BOOST_CHECK_EQUAL(resMhIdx["txouts"].get_int64(), 2);
    BOOST_CHECK_EQUAL(resMhIdx["bogosize"].get_int64(), resMhLive["bogosize"].get_int64());
    BOOST_CHECK_EQUAL(AmountFromValue(resMhIdx["total_amount"]), 75 * COIN);

    // 3. Historical height lookup (height 1) via CoinStatsIndex
    UniValue argsHist(UniValue::VARR);
    argsHist.push_back("muhash");
    argsHist.push_back(1);
    argsHist.push_back(true);
    UniValue resHist = CallBlockchainRPC("gettxoutsetinfo", argsHist);
    BOOST_CHECK_EQUAL(resHist["height"].get_int(), 1);
    BOOST_CHECK_EQUAL(resHist["bestblock"].get_str(), pindex1->GetBlockHash().GetHex());
    BOOST_CHECK_EQUAL(resHist["txouts"].get_int64(), 1);
    BOOST_CHECK_EQUAL(AmountFromValue(resHist["total_amount"]), 50 * COIN);

    // 4. hash_type="none" omits both hash fields
    UniValue argsNone(UniValue::VARR);
    argsNone.push_back("none");
    UniValue resNone = CallBlockchainRPC("gettxoutsetinfo", argsNone);
    BOOST_CHECK(!resNone.exists("muhash"));
    BOOST_CHECK(!resNone.exists("hash_serialized_2"));
    BOOST_CHECK_EQUAL(resNone["txouts"].get_int64(), 2);

    // 5. Invalid hash_type throws JSONRPCError
    UniValue argsBad(UniValue::VARR);
    argsBad.push_back("bogus_hash");
    BOOST_CHECK_THROW(CallBlockchainRPC("gettxoutsetinfo", argsBad), UniValue);

    // 6. getindexinfo surfaces coinstatsindex metadata
    UniValue argsIdxInfo(UniValue::VARR);
    argsIdxInfo.push_back("coinstatsindex");
    UniValue idxInfo = CallBlockchainRPC("getindexinfo", argsIdxInfo);
    BOOST_REQUIRE(idxInfo.exists("coinstatsindex"));
    BOOST_CHECK_EQUAL(idxInfo["coinstatsindex"]["synced"].get_bool(), true);
    BOOST_CHECK_EQUAL(idxInfo["coinstatsindex"]["best_block_height"].get_int(), 2);

    for (size_t i = 0; i < ownedHashes.size(); ++i) {
        mapBlockIndex.erase(ownedHashes[i]);
    }
    chainActive.SetTip(pindex0);
    for (CBlockIndex* p : ownedNodes) {
        delete p;
    }
}

BOOST_AUTO_TEST_CASE(tristate_snapshot_dump_verify_tamper_load_and_restart)
{
    AssumeUtxoTestGuard guard;
    ResetCleanRegtestEnv(pcoinsdbview);
    fCheckBlockIndex = false;

    const fs::path snapPath = GetDataDir() / "snapshot_h5.dat";
    const fs::path redumpPath = GetDataDir() / "snapshot_h5_redump.dat";

    uint256 tipHash;
    const uint256 expectedStakeMod = uint256S("0x112233445566778899aabbccddeeff00112233445566778899aabbccddeeff");
    uint256 expectedProTxHash = uint256S("0xaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    CScript rewardScript1 = MakeTestP2PKH(0xa1);
    CScript rewardScript2 = MakeTestP2PKH(0xb2);
    if (!(rewardScript1 < rewardScript2)) {
        std::swap(rewardScript1, rewardScript2);
    }

    // Build synthetic active chain at height 5 with UTXOs, a DIP3 MN, and RewardDB balances
    std::vector<uint256> dumpHashes(5);
    std::vector<CBlockIndex*> dumpNodes;
    {
        LOCK(cs_main);
        CBlockIndex* prev = chainActive.Genesis();
        BOOST_REQUIRE(prev != nullptr);
        for (int h = 1; h <= 5; ++h) {
            CBlockHeader hdr;
            hdr.nVersion = 1;
            hdr.hashPrevBlock = prev->GetBlockHash();
            hdr.hashMerkleRoot = uint256S("0x3333");
            hdr.nTime = prev->nTime + 60;
            hdr.nBits = prev->nBits;
            hdr.nNonce = static_cast<unsigned int>(h);

            CBlockIndex* node = new CBlockIndex(hdr);
            node->pprev = prev;
            node->nHeight = h;
            node->nTx = 1;
            node->nChainTx = static_cast<unsigned int>(h + 1);
            node->nStatus = BLOCK_VALID_SCRIPTS;
            if (h == 5) {
                node->SetStakeModifier(expectedStakeMod);
                node->nFlags |= BLOCK_STAKE_MODIFIER;
            }
            dumpHashes[h - 1] = hdr.GetHash();
            node->phashBlock = &dumpHashes[h - 1];
            node->BuildSkip();
            dumpNodes.push_back(node);
            mapBlockIndex[dumpHashes[h - 1]] = node;
            prev = node;
        }
        tipHash = prev->GetBlockHash();
        chainActive.SetTip(prev);

        // Populate 2 UTXOs in pcoinsTip
        CMutableTransaction txCoin1;
        txCoin1.vin.resize(1);
        txCoin1.vin[0].prevout.SetNull();
        txCoin1.vout.emplace_back(4200 * COIN, MakeTestP2PKH(0x51));
        UpdateCoins(CTransaction(txCoin1), *pcoinsTip, 5);

        CMutableTransaction txCoin2;
        txCoin2.vin.resize(1);
        txCoin2.vin[0].prevout.SetNull();
        txCoin2.vout.emplace_back(77 * COIN, MakeTestP2PKH(0x52));
        UpdateCoins(CTransaction(txCoin2), *pcoinsTip, 5);
        pcoinsTip->SetBestBlock(tipHash);
        BOOST_REQUIRE(pcoinsTip->Flush());

        // Populate 1 DIP3 MN in deterministicMNManager
        CKey ownerKey, votingKey;
        ownerKey.MakeNewKey(true);
        votingKey.MakeNewKey(true);
        CBLSSecretKey opSk;
        opSk.MakeNewKey();

        dip3::CDeterministicMN mn;
        mn.proTxHash = expectedProTxHash;
        mn.internalId = 1;
        mn.collateralOutpoint = COutPoint(CTransaction(txCoin1).GetHash(), 0);
        mn.state.nRegisteredHeight = 5;
        mn.state.nLastPaidHeight = 0;
        mn.state.addr = CService(LookupNumeric("127.0.0.1", 27999));
        mn.state.pubKeyOwner = ownerKey.GetPubKey();
        mn.state.blsPubKeyOperator = CBLSPubKey(opSk);
        mn.state.keyIDVoting = votingKey.GetPubKey().GetID();
        mn.state.scriptPayout = MakeTestP2PKH(0x53);

        dip3::CDeterministicMNList auxMnList;
        auxMnList.blockHash = dumpHashes[3];
        auxMnList.nHeight = 4;
        auxMnList.nTotalRegisteredCount = 1;
        auxMnList.mapMNs.emplace(mn.proTxHash, mn);
        auxMnList.RebuildIndices();
        BOOST_REQUIRE(deterministicMNManager->CommitBlockList(dumpHashes[3], auxMnList, uint256()));

        dip3::CDeterministicMNList mnList;
        mnList.blockHash = tipHash;
        mnList.nHeight = 5;
        mnList.nTotalRegisteredCount = 1;
        mnList.mapMNs.emplace(mn.proTxHash, mn);
        mnList.RebuildIndices();
        BOOST_REQUIRE(deterministicMNManager->CommitBlockList(tipHash, mnList, uint256()));

        // Populate 2 sorted Reward Ledger entries
        rewardledger::CRewardLedgerTipMeta rMeta;
        rMeta.tipBlockHash = tipHash;
        rMeta.tipHeight = 5;
        rMeta.nTotalAccrued = 15 * COIN;
        rewardledger::CAccruedRewardEntry e1{10 * COIN, 2, 5};
        rewardledger::CAccruedRewardEntry e2{5 * COIN, 3, 5};
        std::vector<std::pair<CScript, rewardledger::CAccruedRewardEntry>> rEntries = {
            {rewardScript1, e1},
            {rewardScript2, e2},
        };
        BOOST_REQUIRE(rewardLedgerManager->ImportSnapshotState(rMeta, rEntries));
    }

    // 1. Dump tri-state snapshot via RPC
    UniValue dumpArgs(UniValue::VARR);
    dumpArgs.push_back(snapPath.string());
    UniValue dumpRes = CallBlockchainRPCOk("dumptxoutset", dumpArgs);
    BOOST_CHECK_EQUAL(dumpRes["coins_written"].get_int64(), 2);
    BOOST_CHECK_EQUAL(dumpRes["base_height"].get_int(), 5);
    BOOST_CHECK_EQUAL(dumpRes["base_hash"].get_str(), tipHash.GetHex());
    BOOST_CHECK_EQUAL(dumpRes["stake_modifier_v2"].get_str(), expectedStakeMod.GetHex());
    BOOST_CHECK(!dumpRes["adam_seed"].get_str().empty());
    BOOST_CHECK(dumpRes.exists("consensus_aux_hash"));

    // Parity against gettxoutsetinfo "muhash"
    UniValue mhArgs(UniValue::VARR);
    mhArgs.push_back("muhash");
    UniValue mhRes = CallBlockchainRPCOk("gettxoutsetinfo", mhArgs);
    BOOST_CHECK_EQUAL(dumpRes["utxo_muhash"].get_str(), mhRes["muhash"].get_str());

    // Refusing overwrite
    BOOST_CHECK_THROW(CallBlockchainRPC("dumptxoutset", dumpArgs), UniValue);

    // 2. verifytxoutset untrusted -> trusted after RegisterTrustedAssumeutxo
    UniValue verifyArgs(UniValue::VARR);
    verifyArgs.push_back(snapPath.string());
    UniValue verifyUntrusted = CallBlockchainRPCOk("verifytxoutset", verifyArgs);
    BOOST_CHECK_EQUAL(verifyUntrusted["valid"].get_bool(), true);
    BOOST_CHECK_EQUAL(verifyUntrusted["trusted"].get_bool(), false);

    AssumeutxoData trustedEntry;
    trustedEntry.height = 5;
    trustedEntry.blockhash = tipHash;
    trustedEntry.snapshot_hash = uint256S(dumpRes["snapshot_hash"].get_str());
    RegisterTrustedAssumeutxo(trustedEntry);

    UniValue verifyTrusted = CallBlockchainRPCOk("verifytxoutset", verifyArgs);
    BOOST_CHECK_EQUAL(verifyTrusted["valid"].get_bool(), true);
    BOOST_CHECK_EQUAL(verifyTrusted["trusted"].get_bool(), true);

    // 3. Tamper-detection checks across header, UTXO, RewardDB, and trailing bytes
    const std::vector<unsigned char> origBytes = ReadBinaryFile(snapPath);
    BOOST_REQUIRE(origBytes.size() > 250);
    {
        auto tamperCheck = [&](const std::string& name, const std::vector<unsigned char>& badBytes) {
            const fs::path p = GetDataDir() / name;
            WriteBinaryFile(p, badBytes);
            KristaSnapshotMetadata m;
            bool fTrusted = false;
            std::string e;
            BOOST_CHECK_MESSAGE(!VerifyKristaSnapshot(p, m, fTrusted, e), name + " should have failed verification");
        };

        std::vector<unsigned char> badMagic = origBytes;
        badMagic[0] = 'X';
        tamperCheck("bad_magic.dat", badMagic);

        std::vector<unsigned char> badTrailing = origBytes;
        badTrailing.push_back(0xAA);
        tamperCheck("bad_trailing.dat", badTrailing);

        const size_t kHeaderSize = ::GetSerializeSize(KristaSnapshotMetadata{}, SER_DISK, CLIENT_VERSION);
        std::vector<unsigned char> badUtxo = origBytes;
        badUtxo[kHeaderSize] ^= 0x01; // Flip bit in first UTXO outpoint hash
        tamperCheck("bad_utxo.dat", badUtxo);

        std::vector<unsigned char> badHeaderMh = origBytes;
        badHeaderMh[5 + 2 + 4 + 32 + 4 + 8] ^= 0x01; // Flip bit in utxo_muhash metadata
        tamperCheck("bad_header_muhash.dat", badHeaderMh);

        std::vector<unsigned char> badSnapHash = origBytes;
        badSnapHash[kHeaderSize - 32] ^= 0x01; // Flip bit in snapshot_hash
        tamperCheck("bad_snap_hash.dat", badSnapHash);

        std::vector<unsigned char> badPayloadTail = origBytes;
        badPayloadTail[badPayloadTail.size() - 1] ^= 0x01; // Flip bit in last RewardDB entry field
        tamperCheck("bad_payload_tail.dat", badPayloadTail);
    }

    // Load must fail when chainActive is already at height >= snapshot base_height
    UniValue loadArgs(UniValue::VARR);
    loadArgs.push_back(snapPath.string());
    BOOST_CHECK_THROW(CallBlockchainRPC("loadtxoutset", loadArgs), UniValue);

    // Free dump fixture headers cleanly before building header-only target node
    {
        LOCK(cs_main);
        for (const uint256& h : dumpHashes) {
            mapBlockIndex.erase(h);
        }
        chainActive.SetTip(nullptr);
    }
    for (CBlockIndex* p : dumpNodes) {
        delete p;
    }
    dumpNodes.clear();

    // 4. Reset to fresh genesis + header-only headers 1..5 + header-only sibling fork at height 5 off block 4
    ResetCleanRegtestEnv(pcoinsdbview);
    {
        LOCK(cs_main);
        CBlockIndex* genesis = chainActive.Genesis();
        BOOST_REQUIRE(genesis != nullptr);
        std::vector<CBlockIndex*> hdrOwned;
        std::vector<const CBlockIndex*> vDiskBlocks = {genesis};
        CBlockIndex* prev = genesis;
        for (int h = 1; h <= 5; ++h) {
            CBlockHeader hdr;
            hdr.nVersion = 1;
            hdr.hashPrevBlock = prev->GetBlockHash();
            hdr.hashMerkleRoot = uint256S("0x3333");
            hdr.nTime = prev->nTime + 60;
            hdr.nBits = prev->nBits;
            hdr.nNonce = static_cast<unsigned int>(h);

            CBlockIndex* node = new CBlockIndex(hdr);
            node->pprev = prev;
            node->nHeight = h;
            node->nTx = 0;
            node->nChainTx = 0;
            node->nStatus = BLOCK_VALID_TREE;
            node->phashBlock = &dumpHashes[h - 1];
            node->BuildSkip();
            hdrOwned.push_back(node);
            vDiskBlocks.push_back(node);
            prev = node;
        }
        // Sibling header-only fork off block 4 (exercises CheckBlockIndex DFS backtrack)
        CBlockIndex* b4 = hdrOwned[3];
        CBlockHeader forkHdr;
        forkHdr.nVersion = 1;
        forkHdr.hashPrevBlock = b4->GetBlockHash();
        forkHdr.hashMerkleRoot = uint256S("0x9999");
        forkHdr.nTime = b4->nTime + 60;
        forkHdr.nBits = b4->nBits;
        forkHdr.nNonce = 999U;
        uint256 forkHash = forkHdr.GetHash();
        CBlockIndex* forkNode = new CBlockIndex(forkHdr);
        forkNode->pprev = b4;
        forkNode->nHeight = 5;
        forkNode->nTx = 0;
        forkNode->nChainTx = 0;
        forkNode->nStatus = BLOCK_VALID_TREE;
        forkNode->phashBlock = &forkHash;
        forkNode->BuildSkip();
        hdrOwned.push_back(forkNode);
        vDiskBlocks.push_back(forkNode);

        BOOST_REQUIRE(pblocktree->WriteBatchSync({}, 0, vDiskBlocks));
        for (CBlockIndex* p : hdrOwned) {
            delete p;
        }
    }

    UnloadBlockIndex();
    std::string loadErr;
    BOOST_REQUIRE_MESSAGE(LoadBlockIndex(loadErr), loadErr);
    BOOST_REQUIRE_EQUAL(chainActive.Height(), 0);

    fCheckBlockIndex = true;
    CheckBlockIndex();

    // Must reject untrusted snapshot when trust registry is empty
    ClearTrustedAssumeutxo();
    BOOST_CHECK_THROW(CallBlockchainRPC("loadtxoutset", loadArgs), UniValue);

    // Must reject when -coinstatsindex is active
    RegisterTrustedAssumeutxo(trustedEntry);
    g_coinstats_index.reset(new CoinStatsIndex(DEFAULT_COINSTATS_INDEX_CACHE, /*f_memory=*/true, /*f_wipe=*/true));
    BOOST_CHECK_THROW(CallBlockchainRPC("loadtxoutset", loadArgs), UniValue);
    g_coinstats_index.reset();

    // 5. Load trusted snapshot into chainstate + evodb + rewarddb
    UniValue loadRes = CallBlockchainRPCOk("loadtxoutset", loadArgs);
    BOOST_CHECK_EQUAL(loadRes["coins_loaded"].get_int64(), 2);
    BOOST_CHECK_EQUAL(loadRes["base_height"].get_int(), 5);
    BOOST_CHECK_EQUAL(loadRes["tip_hash"].get_str(), tipHash.GetHex());
    BOOST_CHECK_EQUAL(loadRes["snapshot_hash"].get_str(), trustedEntry.snapshot_hash.GetHex());

    BOOST_CHECK_EQUAL(chainActive.Height(), 5);
    BOOST_CHECK(fAssumeUtxoLoaded);
    BOOST_CHECK_EQUAL(g_snapshot_base_height, 5);
    BOOST_CHECK(g_snapshot_base_hash == tipHash);

    UniValue chainInfo = CallBlockchainRPCOk("getblockchaininfo", UniValue(UniValue::VARR));
    BOOST_CHECK_EQUAL(chainInfo["blocks"].get_int(), 5);
    BOOST_CHECK_EQUAL(chainInfo["snapshot_base_height"].get_int(), 5);
    BOOST_CHECK_EQUAL(chainInfo["snapshot_base_hash"].get_str(), tipHash.GetHex());

    // UTXO MuHash matches original dump
    UniValue postMh = CallBlockchainRPCOk("gettxoutsetinfo", mhArgs);
    BOOST_CHECK_EQUAL(postMh["muhash"].get_str(), dumpRes["utxo_muhash"].get_str());
    BOOST_CHECK_EQUAL(AmountFromValue(postMh["total_amount"]), 4277 * COIN);

    // DIP3 MN and RewardDB restored accurately
    {
        LOCK(cs_main);
        dip3::CDeterministicMNList restoredList = deterministicMNManager->GetListForBlock(chainActive.Tip());
        BOOST_CHECK_EQUAL(restoredList.GetAllMNsCount(), 1U);
        const dip3::CDeterministicMN* restoredMn = restoredList.GetMN(expectedProTxHash);
        BOOST_REQUIRE(restoredMn != nullptr);
        BOOST_CHECK_EQUAL(restoredMn->state.nRegisteredHeight, 5);
        BOOST_CHECK(chainActive.Tip()->GetStakeModifierV2() == expectedStakeMod);
        BOOST_CHECK(chainActive.Tip()->GeneratedStakeModifier());
        BOOST_CHECK(deterministicMNManager->HasListForBlock(dumpHashes[3]));
    }
    BOOST_CHECK_EQUAL(rewardLedgerManager->GetTipHeight(), 5);
    BOOST_CHECK(rewardLedgerManager->GetTipBlockHash() == tipHash);
    BOOST_CHECK_EQUAL(rewardLedgerManager->GetTotalAccrued(), 15 * COIN);
    rewardledger::CAccruedRewardEntry loadedEntry;
    BOOST_REQUIRE(rewardLedgerManager->GetEntry(rewardScript1, loadedEntry));
    BOOST_CHECK_EQUAL(loadedEntry.nBalance, 10 * COIN);

    // Re-dump produces bit-identical commitment hash
    UniValue redumpArgs(UniValue::VARR);
    redumpArgs.push_back(redumpPath.string());
    UniValue redumpRes = CallBlockchainRPCOk("dumptxoutset", redumpArgs);
    BOOST_CHECK_EQUAL(redumpRes["snapshot_hash"].get_str(), dumpRes["snapshot_hash"].get_str());

    // 6. Simulate node restart: UnloadBlockIndex() -> LoadBlockIndex() -> CheckBlockIndex()
    UnloadBlockIndex();
    BOOST_REQUIRE_MESSAGE(LoadBlockIndex(loadErr), loadErr);
    CheckBlockIndex();
    BOOST_CHECK(fAssumeUtxoLoaded);
    BOOST_CHECK_EQUAL(g_snapshot_base_height, 5);
    BOOST_CHECK(g_snapshot_base_hash == tipHash);
    BOOST_CHECK_EQUAL(chainActive.Height(), 5);
    BOOST_REQUIRE(chainActive.Tip() != nullptr);
    BOOST_CHECK(chainActive.Tip()->GetBlockHash() == tipHash);
    BOOST_CHECK(chainActive.Tip()->GetStakeModifierV2() == expectedStakeMod);
    BOOST_CHECK(chainActive.Tip()->GeneratedStakeModifier());
}

BOOST_AUTO_TEST_CASE(assumeutxo_v2_flush_oom_recovery_and_reorg_guards)
{
    AssumeUtxoTestGuard guard;
    ResetCleanRegtestEnv(pcoinsdbview);
    fCheckBlockIndex = false;

    const uint256 genesisHash = Params().GenesisBlock().GetHash();
    const CMessageHeader::MessageStartChars& netMagic = Params().MessageStart();

    // (a) Reward entry OOM / safety-bound guards reject huge declared nEntries without OOM
    const uint64_t badEntryCounts[] = {
        MAX_SNAPSHOT_REWARD_ENTRIES,
        static_cast<uint64_t>(MAX_SNAPSHOT_REWARD_ENTRIES + 1)
    };
    for (const uint64_t declaredEntries : badEntryCounts) {
        const fs::path badPath = GetDataDir() / strprintf("bad_oom_%llu.dat", (unsigned long long)declaredEntries);
        FILE* f = fsbridge::fopen(badPath, "wb");
        BOOST_REQUIRE(f != nullptr);
        {
            CAutoFile fileout(f, SER_DISK, CLIENT_VERSION);
            KristaSnapshotMetadata meta;
            std::memcpy(meta.magic, KRISTA_SNAPSHOT_MAGIC, sizeof(KRISTA_SNAPSHOT_MAGIC));
            meta.version = KRISTA_SNAPSHOT_VERSION;
            std::memcpy(meta.network_magic, netMagic, sizeof(netMagic));
            meta.base_blockhash = genesisHash;
            meta.base_height = 0;
            meta.coins_count = 0;
            meta.utxo_muhash = MuHash3072().GetHash();

            dip3::CDeterministicMNList emptyDip3;
            emptyDip3.blockHash = genesisHash;
            emptyDip3.nHeight = 0;
            rewardledger::CRewardLedgerTipMeta emptyReward;
            emptyReward.tipBlockHash = genesisHash;
            emptyReward.tipHeight = 0;

            fileout << meta << emptyDip3 << emptyReward;
            WriteCompactSize(fileout, declaredEntries);
        }
        KristaSnapshotMetadata readMeta;
        bool fTrusted = false;
        std::string err;
        BOOST_CHECK(!VerifyKristaSnapshot(badPath, readMeta, fTrusted, err));
        BOOST_CHECK(!fTrusted);
    }

    // Build a valid v2 snapshot at height 5 with 1 coin
    const fs::path snapPath = GetDataDir() / "snapshot_v2_guards.dat";
    std::vector<uint256> dumpHashes(5);
    std::vector<CBlockIndex*> dumpNodes;
    uint256 tipHash;
    COutPoint snapOutpoint;
    {
        LOCK(cs_main);
        CBlockIndex* prev = chainActive.Genesis();
        BOOST_REQUIRE(prev != nullptr);
        for (int h = 1; h <= 5; ++h) {
            CBlockHeader hdr;
            hdr.nVersion = 1;
            hdr.hashPrevBlock = prev->GetBlockHash();
            hdr.hashMerkleRoot = uint256S("0x4444");
            hdr.nTime = prev->nTime + 60;
            hdr.nBits = prev->nBits;
            hdr.nNonce = static_cast<unsigned int>(h + 10);

            CBlockIndex* node = new CBlockIndex(hdr);
            node->pprev = prev;
            node->nHeight = h;
            node->nTx = 1;
            node->nChainTx = static_cast<unsigned int>(h + 1);
            node->nStatus = BLOCK_VALID_SCRIPTS;
            dumpHashes[h - 1] = hdr.GetHash();
            node->phashBlock = &dumpHashes[h - 1];
            node->BuildSkip();
            dumpNodes.push_back(node);
            mapBlockIndex[dumpHashes[h - 1]] = node;
            prev = node;
        }
        tipHash = prev->GetBlockHash();
        chainActive.SetTip(prev);

        CMutableTransaction txCoin;
        txCoin.vin.resize(1);
        txCoin.vin[0].prevout.SetNull();
        txCoin.vout.emplace_back(123 * COIN, MakeTestP2PKH(0x61));
        UpdateCoins(CTransaction(txCoin), *pcoinsTip, 5);
        snapOutpoint = COutPoint(CTransaction(txCoin).GetHash(), 0);
        pcoinsTip->SetBestBlock(tipHash);
        BOOST_REQUIRE(pcoinsTip->Flush());

        dip3::CDeterministicMNList mnList;
        mnList.blockHash = tipHash;
        mnList.nHeight = 5;
        mnList.RebuildIndices();
        BOOST_REQUIRE(deterministicMNManager->CommitBlockList(tipHash, mnList, uint256()));

        rewardledger::CRewardLedgerTipMeta rMeta;
        rMeta.tipBlockHash = tipHash;
        rMeta.tipHeight = 5;
        rMeta.nTotalAccrued = 0;
        BOOST_REQUIRE(rewardLedgerManager->ImportSnapshotState(rMeta, {}));
    }

    KristaSnapshotMetadata dumpMeta;
    std::string dumpErr;
    BOOST_REQUIRE_MESSAGE(DumpKristaSnapshot(snapPath, dumpMeta, dumpErr), dumpErr);

    AssumeutxoData trustedEntry;
    trustedEntry.height = 5;
    trustedEntry.blockhash = tipHash;
    trustedEntry.snapshot_hash = dumpMeta.snapshot_hash;
    RegisterTrustedAssumeutxo(trustedEntry);

    {
        LOCK(cs_main);
        for (const uint256& h : dumpHashes) {
            mapBlockIndex.erase(h);
        }
        chainActive.SetTip(nullptr);
    }
    for (CBlockIndex* p : dumpNodes) {
        delete p;
    }
    dumpNodes.clear();

    // Target header-only node at headers 0..5
    ResetCleanRegtestEnv(pcoinsdbview);
    {
        LOCK(cs_main);
        CBlockIndex* genesis = chainActive.Genesis();
        std::vector<CBlockIndex*> hdrOwned;
        std::vector<const CBlockIndex*> vDiskBlocks = {genesis};
        CBlockIndex* prev = genesis;
        for (int h = 1; h <= 5; ++h) {
            CBlockHeader hdr;
            hdr.nVersion = 1;
            hdr.hashPrevBlock = prev->GetBlockHash();
            hdr.hashMerkleRoot = uint256S("0x4444");
            hdr.nTime = prev->nTime + 60;
            hdr.nBits = prev->nBits;
            hdr.nNonce = static_cast<unsigned int>(h + 10);

            CBlockIndex* node = new CBlockIndex(hdr);
            node->pprev = prev;
            node->nHeight = h;
            node->nTx = 0;
            node->nChainTx = 0;
            node->nStatus = BLOCK_VALID_TREE;
            node->phashBlock = &dumpHashes[h - 1];
            node->BuildSkip();
            hdrOwned.push_back(node);
            vDiskBlocks.push_back(node);
            prev = node;
        }
        BOOST_REQUIRE(pblocktree->WriteBatchSync({}, 0, vDiskBlocks));
        for (CBlockIndex* p : hdrOwned) {
            delete p;
        }
    }

    UnloadBlockIndex();
    std::string loadErr;
    BOOST_REQUIRE_MESSAGE(LoadBlockIndex(loadErr), loadErr);
    fCheckBlockIndex = true;
    CheckBlockIndex();

    // (b) Dirty un-flushed RAM-spent coin in pcoinsTip must flush cleanly and never resurrect
    const COutPoint dirtyOut(GetRandHash(), 0);
    {
        LOCK(cs_main);
        pcoinsTip->AddCoin(dirtyOut, Coin(CTxOut(50 * COIN, MakeTestP2PKH(0x62)), 1, false, false), false);
        BOOST_REQUIRE(pcoinsTip->Flush());
        pcoinsTip->SpendCoin(dirtyOut); // deliberately dirty in RAM (not flushed)
        BOOST_REQUIRE(!pcoinsTip->HaveCoin(dirtyOut));
    }

    KristaSnapshotMetadata loadMeta;
    std::string snapLoadErr;
    BOOST_REQUIRE_MESSAGE(LoadKristaSnapshot(snapPath, loadMeta, snapLoadErr), snapLoadErr);
    {
        LOCK(cs_main);
        BOOST_CHECK(!pcoinsTip->HaveCoin(dirtyOut));
        BOOST_CHECK(pcoinsTip->HaveCoin(snapOutpoint));
    }
    BOOST_CHECK_EQUAL(chainActive.Height(), 5);

    // (c) Incomplete AssumeUTXO crash marker aborts LoadBlockIndex cleanly until cleared
    BOOST_REQUIRE(pblocktree->WriteFlag("assumeutxo_in_progress", true));
    UnloadBlockIndex();
    std::string crashErr;
    BOOST_CHECK(!LoadBlockIndex(crashErr));
    BOOST_CHECK(!crashErr.empty());

    BOOST_REQUIRE(pblocktree->WriteFlag("assumeutxo_in_progress", false));
    UnloadBlockIndex();
    BOOST_REQUIRE_MESSAGE(LoadBlockIndex(loadErr), loadErr);
    CheckBlockIndex();
    BOOST_CHECK(fAssumeUtxoLoaded);
    BOOST_CHECK_EQUAL(chainActive.Height(), 5);
    BOOST_REQUIRE(chainActive.Tip() != nullptr);
    BOOST_CHECK(!(chainActive.Tip()->nStatus & BLOCK_HAVE_DATA));

    // (d) InvalidateBlock and DisconnectBlocks fail gracefully without AbortNode below snapshot base
    {
        LOCK(cs_main);
        CValidationState invState;
        BOOST_CHECK(!InvalidateBlock(invState, chainActive.Tip()));
        BOOST_CHECK(invState.IsError());
        BOOST_CHECK(!(chainActive.Tip()->nStatus & BLOCK_FAILED_MASK));
        BOOST_CHECK_EQUAL(chainActive.Height(), 5);

        BOOST_CHECK(DisconnectBlocks(0));
        BOOST_CHECK_EQUAL(chainActive.Height(), 5);
        BOOST_CHECK(!DisconnectBlocks(1));
        BOOST_CHECK_EQUAL(chainActive.Height(), 5);
    }
}

BOOST_AUTO_TEST_SUITE_END()
