// Copyright (c) 2018-2024 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "adam.h"
#include "chainparams.h"
#include "fs.h"
#include "index/blockfilterindex.h"
#include "main.h"
#include "primitives/block.h"
#include "rpc/protocol.h"
#include "rpc/server.h"
#include "streams.h"
#include "test/test_kristatech.h"
#include "txdb.h"
#include "uint256.h"
#include "util.h"

#include <boost/test/unit_test.hpp>
#include <univalue.h>

#include <cstdio>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

extern void CheckBlockIndex();

namespace {

UniValue CallPruneRPC(const std::string& method, const UniValue& params)
{
    JSONRPCRequest req;
    req.strMethod = method;
    req.params = params;
    req.fHelp = false;
    BOOST_REQUIRE(tableRPC[method]);
    return (*tableRPC[method]->actor)(req);
}

struct PruneTestStateGuard {
    bool prevPruneMode;
    bool prevHavePruned;
    uint64_t prevPruneTarget;
    bool prevCheckForPruning;
    bool prevTxIndex;
    CBaseChainParams::Network prevNetwork;
    std::map<std::string, std::string> prevMapArgs;
    std::unique_ptr<BlockFilterIndex> prevFilterIndex;

    PruneTestStateGuard()
        : prevPruneMode(fPruneMode),
          prevHavePruned(fHavePruned),
          prevPruneTarget(nPruneTarget),
          prevCheckForPruning(fCheckForPruning),
          prevTxIndex(fTxIndex),
          prevNetwork(Params().NetworkID()),
          prevMapArgs(mapArgs),
          prevFilterIndex(std::move(g_blockfilter_index))
    {
    }

    ~PruneTestStateGuard()
    {
        if (g_blockfilter_index) {
            g_blockfilter_index->Flush();
            g_blockfilter_index.reset();
        }
        g_blockfilter_index = std::move(prevFilterIndex);
        fPruneMode = prevPruneMode;
        fHavePruned = prevHavePruned;
        nPruneTarget = prevPruneTarget;
        fCheckForPruning = prevCheckForPruning;
        fTxIndex = prevTxIndex;
        mapArgs = prevMapArgs;
        UnloadBlockIndex();
        SelectParams(prevNetwork);
    }
};

void WriteDummyDataFile(int nFile, const char* prefix, size_t byteSize)
{
    CDiskBlockPos pos(nFile, 0);
    const fs::path path = GetBlockPosFilename(pos, prefix);
    fs::create_directories(path.parent_path());
    FILE* f = fsbridge::fopen(path, "wb");
    BOOST_REQUIRE(f != nullptr);
    std::vector<unsigned char> zeros(byteSize, 0xaa);
    BOOST_REQUIRE_EQUAL(std::fwrite(zeros.data(), 1, zeros.size(), f), zeros.size());
    std::fclose(f);
}

// Populate regtest block files 0, 1, 2 spanning heights 0..320 and reload via LoadBlockIndex().
void BuildMultiFileRegtestChain(CCoinsViewDB*& pcoinsdbview,
                                int tipHeight, int file0End, int file1End,
                                uint64_t f0BlkSize, uint64_t f0UndoSize,
                                uint64_t f1BlkSize, uint64_t f1UndoSize,
                                uint64_t f2BlkSize, uint64_t f2UndoSize)
{
    UnloadBlockIndex();
    SelectParams(CBaseChainParams::REGTEST);
    delete pcoinsTip;
    pcoinsTip = nullptr;
    delete pcoinsdbview;
    pcoinsdbview = nullptr;
    delete pblocktree;
    pblocktree = new CBlockTreeDB(1 << 20, true);
    pcoinsdbview = new CCoinsViewDB(1 << 23, true);
    pcoinsTip = new CCoinsViewCache(pcoinsdbview);
    fTxIndex = false;
    mapArgs["-txindex"] = "0";

    BOOST_REQUIRE(InitBlockIndex());
    {
        CValidationState state;
        BOOST_REQUIRE(ActivateBestChain(state));
    }
    CBlockIndex* pindexGenesis = chainActive.Genesis();
    BOOST_REQUIRE(pindexGenesis != nullptr);

    std::vector<CBlockIndex*> ownedNodes;
    std::vector<const CBlockIndex*> vBlocks;

    pindexGenesis->nFile = 0;
    pindexGenesis->nDataPos = 8;
    pindexGenesis->nUndoPos = 0;
    pindexGenesis->nTx = 1;
    pindexGenesis->nStatus = BLOCK_VALID_SCRIPTS | BLOCK_HAVE_DATA | BLOCK_HAVE_UNDO;
    vBlocks.push_back(pindexGenesis);

    CBlockIndex* pPrev = pindexGenesis;
    for (int h = 1; h <= tipHeight; ++h) {
        CBlockIndex* pNode = new CBlockIndex();
        pNode->nHeight = h;
        pNode->pprev = pPrev;
        pNode->nVersion = 1;
        pNode->hashMerkleRoot = uint256S("0x1111");
        pNode->nTime = pPrev->nTime + 60;
        pNode->nBits = pPrev->nBits;
        pNode->nNonce = static_cast<unsigned int>(h);
        pNode->nTx = 1;
        const int fileNo = (h <= file0End) ? 0 : ((h <= file1End) ? 1 : 2);
        pNode->nFile = fileNo;
        pNode->nDataPos = static_cast<unsigned int>(8 + h * 100);
        pNode->nUndoPos = static_cast<unsigned int>(8 + h * 20);
        pNode->nStatus = BLOCK_VALID_SCRIPTS | BLOCK_HAVE_DATA | BLOCK_HAVE_UNDO;
        ownedNodes.push_back(pNode);
        vBlocks.push_back(pNode);
        pPrev = pNode;
    }

    // Populate phashBlock temporaries for CDiskBlockIndex serialization
    std::vector<uint256> hashes(ownedNodes.size());
    for (size_t i = 0; i < ownedNodes.size(); ++i) {
        CBlockHeader hdr;
        hdr.nVersion = ownedNodes[i]->nVersion;
        hdr.hashPrevBlock = ownedNodes[i]->pprev->GetBlockHash();
        hdr.hashMerkleRoot = ownedNodes[i]->hashMerkleRoot;
        hdr.nTime = ownedNodes[i]->nTime;
        hdr.nBits = ownedNodes[i]->nBits;
        hdr.nNonce = ownedNodes[i]->nNonce;
        hashes[i] = hdr.GetHash();
        ownedNodes[i]->phashBlock = &hashes[i];
    }

    CBlockFileInfo f0, f1, f2;
    f0.nBlocks = static_cast<unsigned int>(file0End + 1);
    f0.nSize = static_cast<unsigned int>(f0BlkSize);
    f0.nUndoSize = static_cast<unsigned int>(f0UndoSize);
    f0.nHeightFirst = 0;
    f0.nHeightLast = static_cast<unsigned int>(file0End);
    f0.nTimeFirst = pindexGenesis->nTime;
    f0.nTimeLast = vBlocks[file0End]->nTime;

    f1.nBlocks = static_cast<unsigned int>(file1End - file0End);
    f1.nSize = static_cast<unsigned int>(f1BlkSize);
    f1.nUndoSize = static_cast<unsigned int>(f1UndoSize);
    f1.nHeightFirst = static_cast<unsigned int>(file0End + 1);
    f1.nHeightLast = static_cast<unsigned int>(file1End);
    f1.nTimeFirst = vBlocks[file0End + 1]->nTime;
    f1.nTimeLast = vBlocks[file1End]->nTime;

    f2.nBlocks = static_cast<unsigned int>(tipHeight - file1End);
    f2.nSize = static_cast<unsigned int>(f2BlkSize);
    f2.nUndoSize = static_cast<unsigned int>(f2UndoSize);
    f2.nHeightFirst = static_cast<unsigned int>(file1End + 1);
    f2.nHeightLast = static_cast<unsigned int>(tipHeight);
    f2.nTimeFirst = vBlocks[file1End + 1]->nTime;
    f2.nTimeLast = vBlocks[tipHeight]->nTime;

    WriteDummyDataFile(0, "blk", f0BlkSize);
    WriteDummyDataFile(0, "rev", f0UndoSize);
    WriteDummyDataFile(1, "blk", f1BlkSize);
    WriteDummyDataFile(1, "rev", f1UndoSize);
    WriteDummyDataFile(2, "blk", f2BlkSize);
    WriteDummyDataFile(2, "rev", f2UndoSize);

    std::vector<std::pair<int, const CBlockFileInfo*>> vFiles = {
        {0, &f0}, {1, &f1}, {2, &f2}
    };
    BOOST_REQUIRE(pblocktree->WriteBatchSync(vFiles, 2, vBlocks));
    BOOST_REQUIRE(pblocktree->WriteFlag("txindex", false));
    BOOST_REQUIRE(pblocktree->WriteFlag("shutdown", true));

    const uint256 tipHash = pPrev->GetBlockHash();
    for (CBlockIndex* pNode : ownedNodes) {
        delete pNode;
    }

    pcoinsTip->SetBestBlock(tipHash);
    BOOST_REQUIRE(pcoinsTip->Flush());

    UnloadBlockIndex();
    std::string strError;
    BOOST_REQUIRE(LoadBlockIndex(strError));
    BOOST_REQUIRE_EQUAL(chainActive.Height(), tipHeight);
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(prune_tests, TestingSetup)

BOOST_AUTO_TEST_CASE(prune_min_blocks_and_filter_cap)
{
    PruneTestStateGuard guard;

    // Mainnet safety horizon aligns above evodb/rewarddb and 2880-block ADAM window
    SelectParams(CBaseChainParams::MAIN);
    BOOST_CHECK_GE(KRISTA_MAINNET_MIN_BLOCKS_TO_KEEP, 3500U);
    BOOST_CHECK_EQUAL(GetPruneMinBlocksToKeep(), KRISTA_MAINNET_MIN_BLOCKS_TO_KEEP);

    // Regtest uses 288-block safety horizon
    BuildMultiFileRegtestChain(pcoinsdbview, /*tipHeight=*/320, /*file0End=*/15, /*file1End=*/30,
                               200000, 10000, 200000, 10000, 100000, 5000);
    BOOST_CHECK_EQUAL(GetPruneMinBlocksToKeep(), MIN_BLOCKS_TO_KEEP);

    LOCK(cs_main);
    BOOST_CHECK_EQUAL(CalculateCurrentUsage(), uint64_t(210000 + 210000 + 105000));
    // Tip 320 - 288 = 32
    BOOST_CHECK_EQUAL(CalculateMaxPruneHeight(), 32);

    // With an unsynced/genesis-only BlockFilterIndex, pruning must NOT advance past filter height 0
    g_blockfilter_index.reset(new BlockFilterIndex(BlockFilterType::BASIC, DEFAULT_FILTER_INDEX_CACHE, /*f_memory=*/true, /*f_wipe=*/true));
    // Mark block 0 filter indexed via WriteBlock on genesis (unneeded undo)
    CBlock genesisBlock;
    CBlockUndo emptyUndo;
    genesisBlock = Params().GenesisBlock();
    BOOST_REQUIRE(g_blockfilter_index->WriteBlock(genesisBlock, chainActive.Genesis(), &emptyUndo));
    BOOST_CHECK_EQUAL(CalculateMaxPruneHeight(), 0);
}

BOOST_AUTO_TEST_CASE(prune_auto_unlink_and_checkblockindex)
{
    PruneTestStateGuard guard;

    BuildMultiFileRegtestChain(pcoinsdbview, /*tipHeight=*/320, /*file0End=*/15, /*file1End=*/30,
                               20000000, 1000000, 20000000, 1000000, 500000, 50000);

    {
        LOCK(cs_main);
        // nPruneTarget slightly above file1+file2 buffer -> should prune file 0 ONLY (leaving file1 + file2)
        fPruneMode = true;
        nPruneTarget = 22000000ULL + BLOCKFILE_CHUNK_SIZE + UNDOFILE_CHUNK_SIZE;

        std::set<int> setFiles;
        FindFilesToPrune(setFiles, 0);
        BOOST_REQUIRE_EQUAL(setFiles.size(), 1U);
        BOOST_CHECK(setFiles.count(0) == 1U);

        fHavePruned = true;
        BOOST_REQUIRE(pblocktree->WriteFlag("prunedblockfiles", true));
        UnlinkPrunedFiles(setFiles);

        // File 0 deleted on disk; files 1 and 2 preserved
        BOOST_CHECK(!fs::exists(GetBlockPosFilename(CDiskBlockPos(0, 0), "blk")));
        BOOST_CHECK(!fs::exists(GetBlockPosFilename(CDiskBlockPos(0, 0), "rev")));
        BOOST_CHECK(fs::exists(GetBlockPosFilename(CDiskBlockPos(1, 0), "blk")));
        BOOST_CHECK(fs::exists(GetBlockPosFilename(CDiskBlockPos(2, 0), "blk")));

        // Block 15 (file 0) lost BLOCK_HAVE_DATA; Block 16 (file 1) retains it
        BOOST_CHECK(!(chainActive[15]->nStatus & BLOCK_HAVE_DATA));
        BOOST_CHECK(chainActive[16]->nStatus & BLOCK_HAVE_DATA);
        BOOST_CHECK_EQUAL(GetPruneHeight(), 16);

        // CheckBlockIndex must succeed cleanly under fHavePruned == true
        CheckBlockIndex();
    }
}

BOOST_AUTO_TEST_CASE(prune_manual_rpc_and_blockchaininfo)
{
    PruneTestStateGuard guard;

    BuildMultiFileRegtestChain(pcoinsdbview, /*tipHeight=*/320, /*file0End=*/15, /*file1End=*/30,
                               200000, 10000, 200000, 10000, 100000, 5000);

    // Reject pruneblockchain when not in prune mode
    fPruneMode = false;
    UniValue pArgs(UniValue::VARR);
    pArgs.push_back(30);
    BOOST_CHECK_THROW(CallPruneRPC("pruneblockchain", pArgs), UniValue);

    // Enable manual prune mode and prune up to height 30 (covers both file 0 and file 1, never file 2)
    fPruneMode = true;
    nPruneTarget = 0;

    UniValue pruned = CallPruneRPC("pruneblockchain", pArgs);
    // Blocks 0..30 pruned -> last pruned block height = 30
    BOOST_CHECK_EQUAL(pruned.get_int(), 30);

    BOOST_CHECK(!fs::exists(GetBlockPosFilename(CDiskBlockPos(0, 0), "blk")));
    BOOST_CHECK(!fs::exists(GetBlockPosFilename(CDiskBlockPos(1, 0), "blk")));
    BOOST_CHECK(fs::exists(GetBlockPosFilename(CDiskBlockPos(2, 0), "blk")));

    UniValue info = CallPruneRPC("getblockchaininfo", UniValue(UniValue::VARR));
    BOOST_CHECK_EQUAL(info["pruned"].get_bool(), true);
    BOOST_CHECK_EQUAL(info["pruneheight"].get_int(), 31);
    BOOST_CHECK_EQUAL(info["automatic_pruning"].get_bool(), false);
    BOOST_CHECK_EQUAL(info["size_on_disk"].get_int64(), int64_t(105000));

    // Requesting a pruned block via getblock throws JSONRPCError
    UniValue gbArgs(UniValue::VARR);
    gbArgs.push_back(chainActive.Genesis()->GetBlockHash().GetHex());
    BOOST_CHECK_THROW(CallPruneRPC("getblock", gbArgs), UniValue);

    // CheckBlockIndex remains valid after full manual pruning
    LOCK(cs_main);
    CheckBlockIndex();
}

BOOST_AUTO_TEST_CASE(adam_seed_persists_across_pruning_and_cache_clear)
{
    PruneTestStateGuard guard;

    BuildMultiFileRegtestChain(pcoinsdbview, /*tipHeight=*/220, /*file0End=*/100, /*file1End=*/210,
                               200000, 10000, 200000, 10000, 100000, 5000);

    LOCK(cs_main);
    CBlockIndex* pIdx = chainActive[205];
    BOOST_REQUIRE(pIdx != nullptr);
    BOOST_REQUIRE(IsAdamActive(pIdx->nHeight, Params().GetConsensus()));

    const uint256 expectedSeed = uint256S("0xfeedfacecafebeef0123456789abcdef0123456789abcdef0123456789abcdef");
    SetAdamSeedForBlock(pIdx->GetBlockHash(), expectedSeed);

    for (int h = 0; h <= 210; ++h) {
        if (chainActive[h]) {
            chainActive[h]->nStatus &= ~(BLOCK_HAVE_DATA | BLOCK_HAVE_UNDO);
        }
    }

    ClearAdamSeedCache();
    {
        LOCK(cs_recent_vrf_proofs);
        mapRecentVRFProofs.clear();
    }

    BOOST_CHECK(GetAdamSeed(pIdx) == expectedSeed);
    ClearAdamSeedCache();
}

BOOST_AUTO_TEST_SUITE_END()
