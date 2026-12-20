// Copyright (c) 2011-2014 The Bitcoin Core developers
// Copyright (c) 2019 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

//
// Unit tests for denial-of-service detection/prevention code
//



#include "adam.h"
#include "arith_uint256.h"
#include "base58.h"
#include "blockencodings.h"
#include "chainparams.h"
#include "consensus/merkle.h"
#include "evo/deterministicmns.h"
#include "evo/sharedmnoffer.h"
#include "hash.h"
#include "keystore.h"
#include "llmq.h"
#include "main.h"
#include "txmempool.h"
#include "txorphanage.h"
#include "masternode.h"
#include "net.h"
#include "net_processing.h"
#include "netmessagemaker.h"
#include "pow.h"
#include "primitives/block.h"
#include "script/sign.h"
#include "serialize.h"
#include "util.h"

#include "test/test_kristatech.h"

#include <cstring>
#include <stdint.h>

#include <boost/assign/list_of.hpp> // for 'map_list_of()'
#include <boost/date_time/posix_time/posix_time_types.hpp>
#include <boost/test/unit_test.hpp>

// Tests these internal-to-main.cpp orphan helpers backed by TxOrphanage:
extern bool AddOrphanTx(const CTransaction& tx, NodeId peer);
extern void EraseOrphansFor(NodeId peer);
extern unsigned int LimitOrphanTxSize(unsigned int nMaxOrphans);

CService ip(uint32_t i)
{
    struct in_addr s;
    s.s_addr = i;
    return CService(CNetAddr(s), Params().GetDefaultPort());
}

static NodeId id = 0;

BOOST_FIXTURE_TEST_SUITE(DoS_tests, TestingSetup)

void misbehave(NodeId id, int value) {
    LOCK(cs_main);
    Misbehaving(id, value); // Should get banned
}

BOOST_AUTO_TEST_CASE(DoS_banning)
{
    std::atomic<bool> interruptDummy(false);

    connman->ClearBanned();
    CAddress addr1(ip(0xa0b0c001), NODE_NONE);
    CNode dummyNode1(id++, NODE_NETWORK, 0, INVALID_SOCKET, addr1, 0, 0, "", true);
    dummyNode1.SetSendVersion(PROTOCOL_VERSION);
    GetNodeSignals().InitializeNode(&dummyNode1, *connman);
    dummyNode1.nVersion = 1;
    dummyNode1.fSuccessfullyConnected = true;
    misbehave(dummyNode1.GetId(), 100); // Should get banned
    SendMessages(&dummyNode1, *connman, interruptDummy);
    BOOST_CHECK(connman->IsBanned(addr1));
    BOOST_CHECK(!connman->IsBanned(ip(0xa0b0c001|0x0000ff00))); // Different IP, not banned

    CAddress addr2(ip(0xa0b0c002), NODE_NONE);
    CNode dummyNode2(id++, NODE_NETWORK, 0, INVALID_SOCKET, addr2, 1, 1, "", true);
    dummyNode2.SetSendVersion(PROTOCOL_VERSION);
    GetNodeSignals().InitializeNode(&dummyNode2, *connman);
    dummyNode2.nVersion = 1;
    dummyNode2.fSuccessfullyConnected = true;
    misbehave(dummyNode2.GetId(), 50);
    SendMessages(&dummyNode2, *connman, interruptDummy);
    BOOST_CHECK(!connman->IsBanned(addr2)); // 2 not banned yet...
    BOOST_CHECK(connman->IsBanned(addr1));  // ... but 1 still should be
    misbehave(dummyNode2.GetId(), 50);
    SendMessages(&dummyNode2, *connman, interruptDummy);
    BOOST_CHECK(connman->IsBanned(addr2));
}

BOOST_AUTO_TEST_CASE(DoS_banscore)
{
    std::atomic<bool> interruptDummy(false);

    connman->ClearBanned();
    mapArgs["-banscore"] = "111"; // because 11 is my favorite number
    CAddress addr1(ip(0xa0b0c001), NODE_NONE);
    CNode dummyNode1(id++, NODE_NETWORK, 0, INVALID_SOCKET, addr1, 3, 1, "", true);
    dummyNode1.SetSendVersion(PROTOCOL_VERSION);
    GetNodeSignals().InitializeNode(&dummyNode1, *connman);
    dummyNode1.nVersion = 1;
    dummyNode1.fSuccessfullyConnected = true;
    misbehave(dummyNode1.GetId(), 100);
    SendMessages(&dummyNode1, *connman, interruptDummy);
    BOOST_CHECK(!connman->IsBanned(addr1));
    misbehave(dummyNode1.GetId(), 10);
    SendMessages(&dummyNode1, *connman, interruptDummy);
    BOOST_CHECK(!connman->IsBanned(addr1));
    misbehave(dummyNode1.GetId(), 1);
    SendMessages(&dummyNode1, *connman, interruptDummy);
    BOOST_CHECK(connman->IsBanned(addr1));
    mapArgs.erase("-banscore");
}

BOOST_AUTO_TEST_CASE(DoS_bantime)
{
    std::atomic<bool> interruptDummy(false);

    connman->ClearBanned();
    int64_t nStartTime = GetTime();
    SetMockTime(nStartTime); // Overrides future calls to GetTime()

    CAddress addr(ip(0xa0b0c001), NODE_NONE);
    CNode dummyNode(id++, NODE_NETWORK, 0, INVALID_SOCKET, addr, 4, 4, "", true);
    dummyNode.SetSendVersion(PROTOCOL_VERSION);
    GetNodeSignals().InitializeNode(&dummyNode, *connman);
    dummyNode.nVersion = 1;
    dummyNode.fSuccessfullyConnected = true;

    misbehave(dummyNode.GetId(), 100);
    SendMessages(&dummyNode, *connman, interruptDummy);
    BOOST_CHECK(connman->IsBanned(addr));

    SetMockTime(nStartTime+60*60);
    BOOST_CHECK(connman->IsBanned(addr));

    SetMockTime(nStartTime+60*60*24+1);
    BOOST_CHECK(!connman->IsBanned(addr));
}

CTransaction RandomOrphan()
{
    CTransaction tx;
    BOOST_CHECK(g_txorphanage.GetRandomOrphan(tx));
    return tx;
}

BOOST_AUTO_TEST_CASE(DoS_mapOrphans)
{
    CKey key;
    key.MakeNewKey(true);
    CBasicKeyStore keystore;
    keystore.AddKey(key);

    // 50 orphan transactions:
    for (int i = 0; i < 50; i++)
    {
        CMutableTransaction tx;
        tx.vin.resize(1);
        tx.vin[0].prevout.n = 0;
        tx.vin[0].prevout.hash = InsecureRand256();
        tx.vin[0].scriptSig << OP_1;
        tx.vout.resize(1);
        tx.vout[0].nValue = 1*CENT;
        tx.vout[0].scriptPubKey = GetScriptForDestination(key.GetPubKey().GetID());

        AddOrphanTx(tx, i);
    }

    // ... and 50 that depend on other orphans:
    for (int i = 0; i < 50; i++)
    {
        CTransaction txPrev = RandomOrphan();

        CMutableTransaction tx;
        tx.vin.resize(1);
        tx.vin[0].prevout.n = 0;
        tx.vin[0].prevout.hash = txPrev.GetHash();
        tx.vout.resize(1);
        tx.vout[0].nValue = 1*CENT;
        tx.vout[0].scriptPubKey = GetScriptForDestination(key.GetPubKey().GetID());
        SignSignature(keystore, txPrev, tx, 0, SIGHASH_ALL);

        AddOrphanTx(tx, i);
    }

    // This really-big orphan should be ignored:
    for (int i = 0; i < 10; i++)
    {
        CTransaction txPrev = RandomOrphan();

        CMutableTransaction tx;
        tx.vout.resize(1);
        tx.vout[0].nValue = 1*CENT;
        tx.vout[0].scriptPubKey = GetScriptForDestination(key.GetPubKey().GetID());
        tx.vin.resize(500);
        for (unsigned int j = 0; j < tx.vin.size(); j++)
        {
            tx.vin[j].prevout.n = j;
            tx.vin[j].prevout.hash = txPrev.GetHash();
        }
        SignSignature(keystore, txPrev, tx, 0, SIGHASH_ALL);
        // Re-use same signature for other inputs
        // (they don't have to be valid for this test)
        for (unsigned int j = 1; j < tx.vin.size(); j++)
            tx.vin[j].scriptSig = tx.vin[0].scriptSig;

        BOOST_CHECK(!AddOrphanTx(tx, i));
    }

    // Test EraseOrphansFor:
    for (NodeId i = 0; i < 3; i++)
    {
        size_t sizeBefore = g_txorphanage.Size();
        EraseOrphansFor(i);
        BOOST_CHECK(g_txorphanage.Size() < sizeBefore);
    }

    // Test LimitOrphanTxSize() function:
    LimitOrphanTxSize(40);
    BOOST_CHECK(g_txorphanage.Size() <= 40);
    LimitOrphanTxSize(10);
    BOOST_CHECK(g_txorphanage.Size() <= 10);
    LimitOrphanTxSize(0);
    BOOST_CHECK_EQUAL(g_txorphanage.Size(), 0U);
    BOOST_CHECK_EQUAL(g_txorphanage.OutpointIndexSize(), 0U);
}

BOOST_AUTO_TEST_CASE(txorphanage_wtxid_fair_eviction_and_expiry)
{
    g_txorphanage.Clear();

    // 1. Two witness-malleated txs sharing identical txid but distinct wtxid
    CMutableTransaction parent;
    parent.vout.resize(1);
    parent.vout[0].nValue = 10 * COIN;
    parent.vout[0].scriptPubKey = CScript() << OP_TRUE;
    CTransaction txParent(parent);

    CMutableTransaction mtxA;
    mtxA.vin.resize(1);
    mtxA.vin[0].prevout = COutPoint(txParent.GetHash(), 0);
    mtxA.vin[0].scriptWitness.stack.push_back(std::vector<unsigned char>{0x01});
    mtxA.vout.resize(1);
    mtxA.vout[0].nValue = 9 * COIN;
    mtxA.vout[0].scriptPubKey = CScript() << OP_TRUE;

    CMutableTransaction mtxB = mtxA;
    mtxB.vin[0].scriptWitness.stack[0] = std::vector<unsigned char>{0x02};

    CTransaction txA(mtxA);
    CTransaction txB(mtxB);
    BOOST_CHECK(txA.GetHash() == txB.GetHash());
    BOOST_CHECK(txA.GetWitnessHash() != txB.GetWitnessHash());

    BOOST_CHECK(g_txorphanage.AddTx(txA, 1));
    BOOST_CHECK(!g_txorphanage.AddTx(txA, 2)); // same wtxid rejected
    BOOST_CHECK(g_txorphanage.AddTx(txB, 2));  // same txid, different wtxid accepted
    BOOST_CHECK_EQUAL(g_txorphanage.Size(), 2U);
    BOOST_CHECK(g_txorphanage.HaveTx(txA.GetWitnessHash()));
    BOOST_CHECK(g_txorphanage.HaveTx(txB.GetWitnessHash()));
    BOOST_CHECK(g_txorphanage.HaveTxFromTxid(txA.GetHash()));

    std::set<uint256> workSet;
    g_txorphanage.AddChildrenToWorkSet(txParent, workSet);
    BOOST_CHECK_EQUAL(workSet.size(), 2U);
    BOOST_CHECK(workSet.count(txA.GetWitnessHash()) == 1U);
    BOOST_CHECK(workSet.count(txB.GetWitnessHash()) == 1U);

    // 2. Fair per-peer eviction protects honest peers
    g_txorphanage.Clear();
    for (int i = 0; i < 2; ++i) {
        CMutableTransaction mtx;
        mtx.vin.resize(1);
        mtx.vin[0].prevout = COutPoint(InsecureRand256(), i);
        mtx.vout.resize(1);
        mtx.vout[0].nValue = 1 * COIN;
        BOOST_CHECK(g_txorphanage.AddTx(CTransaction(mtx), 10));
    }
    for (int i = 0; i < 10; ++i) {
        CMutableTransaction mtx;
        mtx.vin.resize(1);
        mtx.vin[0].prevout = COutPoint(InsecureRand256(), i + 100);
        mtx.vout.resize(1);
        mtx.vout[0].nValue = 1 * COIN;
        BOOST_CHECK(g_txorphanage.AddTx(CTransaction(mtx), 20));
    }
    BOOST_CHECK_EQUAL(g_txorphanage.Size(), 12U);
    g_txorphanage.LimitOrphans(4);
    BOOST_CHECK_EQUAL(g_txorphanage.Size(), 4U);
    BOOST_CHECK_EQUAL(g_txorphanage.PeerOrphanCount(10), 2U);
    BOOST_CHECK_EQUAL(g_txorphanage.PeerOrphanCount(20), 2U);

    // 3. EraseForBlock removes confirmed and conflicting orphans while keeping unrelated ones
    g_txorphanage.Clear();
    COutPoint sharedOutpoint(InsecureRand256(), 0);
    CMutableTransaction orphanConflict;
    orphanConflict.vin.resize(1);
    orphanConflict.vin[0].prevout = sharedOutpoint;
    orphanConflict.vout.resize(1);
    orphanConflict.vout[0].nValue = 1 * COIN;

    CMutableTransaction orphanConfirmed;
    orphanConfirmed.vin.resize(1);
    orphanConfirmed.vin[0].prevout = COutPoint(InsecureRand256(), 1);
    orphanConfirmed.vout.resize(1);
    orphanConfirmed.vout[0].nValue = 2 * COIN;

    CMutableTransaction orphanUnrelated;
    orphanUnrelated.vin.resize(1);
    orphanUnrelated.vin[0].prevout = COutPoint(InsecureRand256(), 2);
    orphanUnrelated.vout.resize(1);
    orphanUnrelated.vout[0].nValue = 3 * COIN;

    CTransaction txConflict(orphanConflict);
    CTransaction txConfirmed(orphanConfirmed);
    CTransaction txUnrelated(orphanUnrelated);
    BOOST_CHECK(g_txorphanage.AddTx(txConflict, 30));
    BOOST_CHECK(g_txorphanage.AddTx(txConfirmed, 30));
    BOOST_CHECK(g_txorphanage.AddTx(txUnrelated, 30));

    CMutableTransaction blockSpender;
    blockSpender.vin.resize(1);
    blockSpender.vin[0].prevout = sharedOutpoint;
    blockSpender.vout.resize(1);
    blockSpender.vout[0].nValue = 5 * COIN;

    CBlock block;
    block.vtx.push_back(CTransaction(blockSpender));
    block.vtx.push_back(txConfirmed);
    g_txorphanage.EraseForBlock(block);

    BOOST_CHECK(!g_txorphanage.HaveTx(txConflict.GetWitnessHash()));
    BOOST_CHECK(!g_txorphanage.HaveTx(txConfirmed.GetWitnessHash()));
    BOOST_CHECK(g_txorphanage.HaveTx(txUnrelated.GetWitnessHash()));

    // 4. Time expiration via nNow parameter
    const int64_t now = GetTime();
    BOOST_CHECK_EQUAL(g_txorphanage.LimitOrphans(100, now + ORPHAN_TX_EXPIRE_TIME - 10), 0U);
    BOOST_CHECK(g_txorphanage.HaveTx(txUnrelated.GetWitnessHash()));
    BOOST_CHECK_EQUAL(g_txorphanage.LimitOrphans(100, now + ORPHAN_TX_EXPIRE_TIME + 10), 1U);
    BOOST_CHECK_EQUAL(g_txorphanage.Size(), 0U);
    BOOST_CHECK_EQUAL(g_txorphanage.OutpointIndexSize(), 0U);
}

static void PushV1WireMessage(CNode& node, const std::string& strCommand, const std::string& payloadBytes, CConnman& connman)
{
    CMessageHeader hdr(Params().MessageStart(), strCommand.c_str(), static_cast<unsigned int>(payloadBytes.size()));
    uint256 h = Hash(payloadBytes.begin(), payloadBytes.end());
    std::memcpy(hdr.pchChecksum, h.begin(), CMessageHeader::CHECKSUM_SIZE);

    CDataStream wire(SER_NETWORK, PROTOCOL_VERSION);
    wire << hdr;
    if (!payloadBytes.empty()) {
        wire.write(payloadBytes.data(), payloadBytes.size());
    }
    const std::string wireStr = wire.str();
    bool complete = false;
    BOOST_REQUIRE(node.ReceiveMsgBytes(wireStr.data(), static_cast<unsigned int>(wireStr.size()), complete));
    BOOST_REQUIRE(complete);
    node.QueueCompleteRecvMessages(connman.GetReceiveFloodSize());
    std::atomic<bool> interruptDummy(false);
    while (GetNodeSignals().ProcessMessages(&node, connman, interruptDummy)) {}
}

BOOST_AUTO_TEST_CASE(DoS_cblockheader_oversized_deser_misbehaves)
{
    // C-4: ProcessMessages catching std::ios_base::failure on oversized CBlockHeader fields must apply Misbehaving(20)
    connman->ClearBanned();
    CAddress addr(ip(0xa0b0c101), NODE_NONE);
    CNode dummyNode(id++, NODE_NETWORK, 0, INVALID_SOCKET, addr, 0, 0, "", true);
    dummyNode.fV2AutoDetect = false;
    dummyNode.fV2Transport = false;
    dummyNode.SetSendVersion(PROTOCOL_VERSION);
    GetNodeSignals().InitializeNode(&dummyNode, *connman);
    dummyNode.nVersion = PROTOCOL_VERSION;
    dummyNode.SetRecvVersion(PROTOCOL_VERSION);
    dummyNode.fSuccessfullyConnected = true;

    CDataStream payload(SER_NETWORK, PROTOCOL_VERSION);
    CBlockHeader base;
    base.nVersion = 12;
    payload << base.nVersion << base.hashPrevBlock << base.hashMerkleRoot << base.nTime << base.nBits << base.nNonce;
    WriteCompactSize(payload, 33ULL); // > 32 max vAdamMiners -> throws std::ios_base::failure

    PushV1WireMessage(dummyNode, NetMsgType::PROPOSEBLOCK, payload.str(), *connman);

    CNodeStateStats stats;
    BOOST_REQUIRE(GetNodeStateStats(dummyNode.GetId(), stats));
    BOOST_CHECK_GE(stats.nMisbehavior, 20);

    bool fUpdate = false;
    GetNodeSignals().FinalizeNode(dummyNode.GetId(), fUpdate);
}

BOOST_AUTO_TEST_CASE(DoS_verack_duplicate_and_adamsol_sync_guard)
{
    // H-10: Duplicate VERACK must be ignored once connected, and initial ADAMSOL sync runs at most once per peer
    connman->ClearBanned();
    const CBaseChainParams::Network prevNet = Params().NetworkID();
    CBlockIndex* pOrigTip = chainActive.Tip();
    CBlockIndex* pOrigBestHeader = pindexBestHeader;
    BOOST_REQUIRE(pOrigTip != nullptr);
    SelectParams(CBaseChainParams::REGTEST);

    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIndices;
    CBlockIndex* pPrev = pOrigTip;
    for (int i = 0; i < 205; ++i) {
        CBlockIndex* pIdx = new CBlockIndex();
        pIdx->pprev = pPrev;
        pIdx->nHeight = pPrev->nHeight + 1;
        pIdx->nTime = static_cast<unsigned int>(GetTime());
        pIdx->nBits = pOrigTip->nBits;
        pIdx->nChainWork = ArithToUint256(arith_uint256(i + 1));
        uint256 h = InsecureRand256();
        auto itMap = mapBlockIndex.emplace(h, pIdx).first;
        pIdx->phashBlock = &itMap->first;
        pIdx->BuildSkip();
        vHashes.push_back(h);
        vIndices.push_back(pIdx);
        pPrev = pIdx;
    }
    chainActive.SetTip(pPrev);
    pindexBestHeader = pPrev;

    CKey k;
    k.MakeNewKey(true);
    const uint256 tipHash = pPrev->GetBlockHash();
    {
        LOCK(cs_adam_solutions);
        mapAdamSolutionsCache[tipHash][k.GetPubKey()] = {0x01, 0x02, 0x03};
    }

    CAddress addr(ip(0xa0b0c102), NODE_NONE);
    CNode dummyNode(id++, NODE_NETWORK, 0, INVALID_SOCKET, addr, 0, 0, "", true);
    dummyNode.fV2AutoDetect = false;
    dummyNode.fV2Transport = false;
    dummyNode.fFeeler = false;
    dummyNode.SetSendVersion(PROTOCOL_VERSION);
    GetNodeSignals().InitializeNode(&dummyNode, *connman);
    dummyNode.nVersion = PROTOCOL_VERSION;
    dummyNode.fSuccessfullyConnected = false;

    // 1st VERACK sets fSuccessfullyConnected and fSentInitialAdamSolSync and queues ADAMSOL once
    PushV1WireMessage(dummyNode, NetMsgType::VERACK, "", *connman);
    BOOST_CHECK(dummyNode.fSuccessfullyConnected);
    BOOST_CHECK(dummyNode.fSentInitialAdamSolSync.load());
    size_t sendCountAfterFirst = 0;
    {
        LOCK(dummyNode.cs_vSend);
        sendCountAfterFirst = dummyNode.vSendMsg.size();
        dummyNode.vSendMsg.clear();
        dummyNode.nSendSize = 0;
    }
    BOOST_CHECK_GT(sendCountAfterFirst, 0U);

    // 2nd VERACK (even if atomic flag were reset) is ignored due to fSuccessfullyConnected guard
    dummyNode.fSentInitialAdamSolSync.store(false);
    PushV1WireMessage(dummyNode, NetMsgType::VERACK, "", *connman);
    {
        LOCK(dummyNode.cs_vSend);
        BOOST_CHECK_EQUAL(dummyNode.vSendMsg.size(), 0U);
    }

    bool fUpdate = false;
    GetNodeSignals().FinalizeNode(dummyNode.GetId(), fUpdate);
    {
        LOCK(cs_adam_solutions);
        mapAdamSolutionsCache.erase(tipHash);
    }
    {
        LOCK(cs_main);
        pindexBestHeader = pOrigBestHeader;
        chainActive.SetTip(pOrigTip);
        for (const uint256& h : vHashes) {
            mapBlockIndex.erase(h);
        }
    }
    for (CBlockIndex* pIdx : vIndices) {
        delete pIdx;
    }
    SelectParams(prevNet);
}

BOOST_AUTO_TEST_CASE(DoS_headers_presync_validation_and_nonzero_txcount)
{
    connman->ClearBanned();

    // 1. Disabled HEADERS wire path safely ignores unsolicited HEADERS without touching mapBlockIndex
    BOOST_CHECK(!Params().HeadersFirstSyncingActive());

    // 2. Non-zero tx count inside HEADERS triggers Misbehaving(20)
    {
        CAddress addr(ip(0xa0b0c103), NODE_NONE);
        CNode dummyNode(id++, NODE_NETWORK, 0, INVALID_SOCKET, addr, 0, 0, "", true);
        dummyNode.fV2AutoDetect = false;
        dummyNode.fV2Transport = false;
        dummyNode.SetSendVersion(PROTOCOL_VERSION);
        GetNodeSignals().InitializeNode(&dummyNode, *connman);
        dummyNode.nVersion = PROTOCOL_VERSION;
        dummyNode.SetRecvVersion(PROTOCOL_VERSION);
        dummyNode.fSuccessfullyConnected = true;

        CDataStream payload(SER_NETWORK, PROTOCOL_VERSION);
        CBlockHeader hdr;
        hdr.nVersion = 12;
        WriteCompactSize(payload, 1ULL);
        payload << hdr;
        WriteCompactSize(payload, 1ULL); // non-zero tx count invalid in HEADERS
        PushV1WireMessage(dummyNode, NetMsgType::HEADERS, payload.str(), *connman);
        BOOST_CHECK_EQUAL(mapBlockIndex.count(hdr.GetHash()), 0U);

        CDataStream directPayload(SER_NETWORK, PROTOCOL_VERSION);
        WriteCompactSize(directPayload, 1ULL);
        directPayload << hdr;
        WriteCompactSize(directPayload, 1ULL);
        BOOST_CHECK(!ProcessHeadersMessage(&dummyNode, directPayload, *connman));

        CNodeStateStats stats;
        BOOST_REQUIRE(GetNodeStateStats(dummyNode.GetId(), stats));
        BOOST_CHECK_GE(stats.nMisbehavior, 20);

        bool fUpdate = false;
        GetNodeSignals().FinalizeNode(dummyNode.GetId(), fUpdate);
    }

    // 3. Presync header with invalid compact nBits (0) must trigger Misbehaving(20) and not enter mapBlockIndex
    {
        CBlockIndex* pOrigTip = chainActive.Tip();
        BOOST_REQUIRE(pOrigTip != nullptr);

        CBlockIndex* pHighTip = new CBlockIndex();
        pHighTip->pprev = pOrigTip;
        pHighTip->nHeight = pOrigTip->nHeight + 1;
        pHighTip->nTime = static_cast<unsigned int>(GetTime());
        pHighTip->nBits = pOrigTip->nBits;
        pHighTip->nChainWork = ArithToUint256(arith_uint256(1) << 100);
        uint256 highHash = InsecureRand256();
        auto itHigh = mapBlockIndex.emplace(highHash, pHighTip).first;
        pHighTip->phashBlock = &itHigh->first;
        pHighTip->BuildSkip();

        CBlockIndex* pLowFork = new CBlockIndex();
        pLowFork->pprev = pOrigTip;
        pLowFork->nHeight = pOrigTip->nHeight + 1;
        pLowFork->nTime = pOrigTip->GetBlockTime() + 60;
        pLowFork->nBits = pOrigTip->nBits;
        pLowFork->nChainWork = ArithToUint256(arith_uint256(1));
        uint256 lowHash = InsecureRand256();
        auto itLow = mapBlockIndex.emplace(lowHash, pLowFork).first;
        pLowFork->phashBlock = &itLow->first;
        pLowFork->BuildSkip();

        chainActive.SetTip(pHighTip);

        CAddress addr(ip(0xa0b0c104), NODE_NONE);
        CNode dummyNode(id++, NODE_NETWORK, 0, INVALID_SOCKET, addr, 0, 0, "", true);
        dummyNode.fV2AutoDetect = false;
        dummyNode.fV2Transport = false;
        dummyNode.SetSendVersion(PROTOCOL_VERSION);
        GetNodeSignals().InitializeNode(&dummyNode, *connman);
        dummyNode.nVersion = PROTOCOL_VERSION;
        dummyNode.SetRecvVersion(PROTOCOL_VERSION);
        dummyNode.fSuccessfullyConnected = true;

        CBlockHeader badHdr;
        badHdr.nVersion = 12;
        badHdr.hashPrevBlock = lowHash;
        badHdr.nTime = pLowFork->GetBlockTime() + 60;
        badHdr.nBits = 0; // Invalid zero target during presync

        CDataStream payload(SER_NETWORK, PROTOCOL_VERSION);
        WriteCompactSize(payload, 1ULL);
        payload << badHdr;
        WriteCompactSize(payload, 0ULL);
        BOOST_CHECK(!ProcessHeadersMessage(&dummyNode, payload, *connman));

        CNodeStateStats stats;
        BOOST_REQUIRE(GetNodeStateStats(dummyNode.GetId(), stats));
        BOOST_CHECK_GE(stats.nMisbehavior, 20);
        BOOST_CHECK_EQUAL(mapBlockIndex.count(badHdr.GetHash()), 0U);

        bool fUpdate = false;
        GetNodeSignals().FinalizeNode(dummyNode.GetId(), fUpdate);
        {
            LOCK(cs_main);
            chainActive.SetTip(pOrigTip);
            mapBlockIndex.erase(lowHash);
            mapBlockIndex.erase(highHash);
        }
        delete pLowFork;
        delete pHighTip;
    }
}

BOOST_AUTO_TEST_CASE(DoS_cmpctblock_empty_shorttxids)
{
    connman->ClearBanned();
    CBlockIndex* pTip = chainActive.Tip();
    BOOST_REQUIRE(pTip != nullptr);

    CAddress addr(ip(0xa0b0c105), NODE_NONE);
    CNode dummyNode(id++, NODE_NETWORK, 0, INVALID_SOCKET, addr, 0, 0, "", true);
    dummyNode.fV2AutoDetect = false;
    dummyNode.fV2Transport = false;
    dummyNode.SetSendVersion(PROTOCOL_VERSION);
    GetNodeSignals().InitializeNode(&dummyNode, *connman);
    dummyNode.nVersion = PROTOCOL_VERSION;
    dummyNode.SetRecvVersion(PROTOCOL_VERSION);
    dummyNode.fSuccessfullyConnected = true;

    CBlock block;
    block.nVersion = 12;
    block.hashPrevBlock = pTip->GetBlockHash();
    block.nTime = pTip->GetBlockTime() + 60;
    block.nBits = GetNextWorkRequired(pTip, &block);
    block.nNonce = 1;

    CMutableTransaction cb;
    cb.vin.resize(1);
    cb.vin[0].prevout.SetNull();
    cb.vin[0].scriptSig = CScript() << 1 << OP_0;
    cb.vout.resize(1);
    cb.vout[0].nValue = 0;
    cb.vout[0].scriptPubKey = CScript() << OP_TRUE;
    block.vtx.push_back(CTransaction(cb));
    block.hashMerkleRoot = BlockMerkleRoot(block);

    CBlockHeaderAndShortTxIDs cmpct;
    cmpct.header = block.GetBlockHeader();
    cmpct.nonce = 0;
    cmpct.shorttxids.clear();
    cmpct.prefilledtxn.push_back(PrefilledTransaction{0, block.vtx[0]});

    CDataStream payload(SER_NETWORK, PROTOCOL_VERSION);
    payload << cmpct;
    PushV1WireMessage(dummyNode, NetMsgType::CMPCTBLOCK, payload.str(), *connman);

    CNodeStateStats stats;
    BOOST_REQUIRE(GetNodeStateStats(dummyNode.GetId(), stats));
    BOOST_CHECK(!dummyNode.fDisconnect);

    bool fUpdate = false;
    GetNodeSignals().FinalizeNode(dummyNode.GetId(), fUpdate);
}

BOOST_AUTO_TEST_CASE(DoS_shmnoffer_p2p_relay_version_gate_and_ratelimit)
{
    connman->ClearBanned();
    sharedmn::g_sharedMNOffers.Clear();
    const CBaseChainParams::Network prevNet = Params().NetworkID();
    CBlockIndex* pOrigTip = chainActive.Tip();
    CBlockIndex* pOrigBestHeader = pindexBestHeader;
    BOOST_REQUIRE(pOrigTip != nullptr);
    SelectParams(CBaseChainParams::REGTEST);

    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIndices;
    std::vector<COutPoint> vAddedCoins;
    CBlockIndex* pPrev = pOrigTip;
    const int64_t nNow = GetAdjustedTime();
    for (int i = 0; i < 205; ++i) {
        CBlockIndex* pIdx = new CBlockIndex();
        pIdx->pprev = pPrev;
        pIdx->nHeight = pPrev->nHeight + 1;
        pIdx->nTime = static_cast<unsigned int>(GetTime());
        pIdx->nBits = pOrigTip->nBits;
        pIdx->nChainWork = ArithToUint256(arith_uint256(i + 1));
        uint256 h = InsecureRand256();
        auto itMap = mapBlockIndex.emplace(h, pIdx).first;
        pIdx->phashBlock = &itMap->first;
        pIdx->BuildSkip();
        vHashes.push_back(h);
        vIndices.push_back(pIdx);
        pPrev = pIdx;
    }
    chainActive.SetTip(pPrev);
    pindexBestHeader = pPrev;
    const int nTipHeight = pPrev->nHeight;

    auto makeValidOffer = [&](const CKey& key, int64_t createdOffset = 0, const std::string& contact = "desk: coord") {
        const COutPoint fundsOut(InsecureRand256(), 0);
        const CAmount shareAmt = CMasternode::GetMasternodeNodeCollateral(nTipHeight + 1) * 4000 / dip3::SHARED_MN_TOTAL_BPS;
        {
            LOCK(cs_main);
            pcoinsTip->AddCoin(fundsOut,
                               Coin(CTxOut(shareAmt, GetScriptForDestination(WitnessV0KeyHash(key.GetPubKey().GetID()))),
                                    nTipHeight - sharedmn::OFFER_MIN_FUNDS_CONFS, false, false),
                               false);
        }
        vAddedCoins.push_back(fundsOut);

        sharedmn::CSharedMNOffer offer;
        offer.nNetworkMagic = sharedmn::GetActiveNetworkMagic();
        offer.coordinatorPubKey = key.GetPubKey();
        offer.nCsvLock = sharedmn::DEFAULT_OFFER_CSV_LOCK;
        offer.nAdminThreshold = 2;
        offer.nCollateral = CMasternode::GetMasternodeNodeCollateral(nTipHeight + 1);
        offer.nRefundFeeSat = dip3::DEFAULT_CTV_REFUND_FEE;
        offer.nOpenSlots = 2;
        offer.vSlotShareBps = {4000, 3000, 3000};
        offer.nCreatedTime = nNow + createdOffset;
        offer.nExpiresAt = offer.nCreatedTime + 3600;
        offer.fundsOutpoint = fundsOut;
        offer.strContact = contact;
        BOOST_REQUIRE(offer.Sign(key));
        return offer;
    };

    CKey kLocal;
    kLocal.MakeNewKey(true);
    const sharedmn::CSharedMNOffer localOffer = makeValidOffer(kLocal);
    {
        LOCK(cs_main);
        std::string err;
        BOOST_CHECK(sharedmn::g_sharedMNOffers.AddOffer(localOffer, sharedmn::OfferSource::LOCAL, *pcoinsTip, nTipHeight, nNow, err) ==
                    sharedmn::OfferAddResult::ADDED);
    }

    // 1. Legacy peer (71010) must NOT receive MSG_SHMN_OFFER on VERACK or INV(MSG_SHMN_OFFER) AskFor
    CAddress addrOld(ip(0xa0b0c201), NODE_NONE);
    CNode oldPeer(id++, NODE_NETWORK, 0, INVALID_SOCKET, addrOld, 0, 0, "", true);
    oldPeer.fV2AutoDetect = false;
    oldPeer.fV2Transport = false;
    oldPeer.SetSendVersion(SHMN_OFFER_PROTO_VERSION - 1);
    GetNodeSignals().InitializeNode(&oldPeer, *connman);
    oldPeer.nVersion = SHMN_OFFER_PROTO_VERSION - 1;
    PushV1WireMessage(oldPeer, NetMsgType::VERACK, "", *connman);
    BOOST_CHECK(oldPeer.vInventoryToSend.empty());

    // Even if a legacy peer receives an INV for MSG_SHMN_OFFER, it must not schedule AskFor or disconnect
    {
        std::vector<CInv> vInv = {CInv(MSG_SHMN_OFFER, InsecureRand256())};
        CDataStream ssInv(SER_NETWORK, SHMN_OFFER_PROTO_VERSION - 1);
        ssInv << vInv;
        PushV1WireMessage(oldPeer, NetMsgType::INV, ssInv.str(), *connman);
        BOOST_CHECK(oldPeer.mapAskFor.empty());
        BOOST_CHECK(!oldPeer.fDisconnect);
    }

    // 2. Upgraded peer (71011) receives local offer inv on VERACK and GETDATA returns SHMNOFFER
    CAddress addrNew(ip(0xa0b0c202), NODE_NONE);
    CNode newPeer(id++, NODE_NETWORK, 0, INVALID_SOCKET, addrNew, 0, 0, "", true);
    newPeer.fV2AutoDetect = false;
    newPeer.fV2Transport = false;
    newPeer.SetSendVersion(PROTOCOL_VERSION);
    GetNodeSignals().InitializeNode(&newPeer, *connman);
    newPeer.nVersion = PROTOCOL_VERSION;
    PushV1WireMessage(newPeer, NetMsgType::VERACK, "", *connman);
    {
        LOCK(newPeer.cs_inventory);
        BOOST_CHECK_EQUAL(newPeer.vInventoryToSend.size(), 1U);
        BOOST_CHECK_EQUAL(newPeer.vInventoryToSend[0].type, static_cast<int>(MSG_SHMN_OFFER));
        BOOST_CHECK(newPeer.vInventoryToSend[0].hash == localOffer.GetId());
    }
    std::atomic<bool> interruptDummy(false);
    SendMessages(&newPeer, *connman, interruptDummy);
    {
        LOCK(newPeer.cs_vSend);
        BOOST_CHECK(!newPeer.vSendMsg.empty());
        newPeer.vSendMsg.clear();
        newPeer.nSendSize = 0;
        newPeer.fPauseSend = false;
    }
    // Now PushInventory for the same offer must be suppressed by filterInventoryKnown
    newPeer.PushInventory(CInv(MSG_SHMN_OFFER, localOffer.GetId()));
    {
        LOCK(newPeer.cs_inventory);
        BOOST_CHECK(newPeer.vInventoryToSend.empty());
    }
    // GETDATA for the offer returns SHMNOFFER
    {
        std::vector<CInv> vGet = {CInv(MSG_SHMN_OFFER, localOffer.GetId())};
        CDataStream ssGet(SER_NETWORK, PROTOCOL_VERSION);
        ssGet << vGet;
        PushV1WireMessage(newPeer, NetMsgType::GETDATA, ssGet.str(), *connman);
        LOCK(newPeer.cs_vSend);
        BOOST_REQUIRE_EQUAL(newPeer.vSendMsg.size(), 2U);
        CMessageHeader sentHdr(Params().MessageStart());
        CDataStream ssHdr(newPeer.vSendMsg[0], SER_NETWORK, INIT_PROTO_VERSION);
        ssHdr >> sentHdr;
        BOOST_CHECK_EQUAL(sentHdr.GetCommand(), std::string(NetMsgType::SHMNOFFER));
        sharedmn::CSharedMNOffer sentOffer;
        CDataStream ssPayload(newPeer.vSendMsg[1], SER_NETWORK, PROTOCOL_VERSION);
        ssPayload >> sentOffer;
        BOOST_CHECK(sentOffer.GetId() == localOffer.GetId());
        newPeer.vSendMsg.clear();
        newPeer.nSendSize = 0;
        newPeer.fPauseSend = false;
    }
    // INV for unknown MSG_SHMN_OFFER schedules AskFor immediately when synced
    {
        const uint256 unseenId = InsecureRand256();
        std::vector<CInv> vInv = {CInv(MSG_SHMN_OFFER, unseenId)};
        CDataStream ssInv(SER_NETWORK, PROTOCOL_VERSION);
        ssInv << vInv;
        PushV1WireMessage(newPeer, NetMsgType::INV, ssInv.str(), *connman);
        BOOST_CHECK_EQUAL(newPeer.mapAskFor.size(), 1U);
        newPeer.mapAskFor.clear();
    }
    // INV for unknown MSG_SHMN_OFFER from an ahead peer is deferred until chain catches up, then drained in SendMessages
    {
        const uint256 deferredId = InsecureRand256();
        newPeer.nStartingHeight = nTipHeight + 5;
        std::vector<CInv> vInv = {CInv(MSG_SHMN_OFFER, deferredId)};
        CDataStream ssInv(SER_NETWORK, PROTOCOL_VERSION);
        ssInv << vInv;
        PushV1WireMessage(newPeer, NetMsgType::INV, ssInv.str(), *connman);
        BOOST_CHECK(newPeer.mapAskFor.empty());

        // Once tip reaches peer height, SendMessages drains deferred offer invs into GETDATA
        newPeer.nStartingHeight = nTipHeight;
        SendMessages(&newPeer, *connman, interruptDummy);
        LOCK(newPeer.cs_vSend);
        bool sawGetData = false;
        for (size_t i = 0; i + 1 < newPeer.vSendMsg.size(); i += 2) {
            CMessageHeader hdr(Params().MessageStart());
            CDataStream ssHdr(newPeer.vSendMsg[i], SER_NETWORK, INIT_PROTO_VERSION);
            ssHdr >> hdr;
            if (hdr.GetCommand() == NetMsgType::GETDATA) {
                std::vector<CInv> vGot;
                CDataStream ssBody(newPeer.vSendMsg[i + 1], SER_NETWORK, PROTOCOL_VERSION);
                ssBody >> vGot;
                for (const CInv& item : vGot) {
                    if (item.type == MSG_SHMN_OFFER && item.hash == deferredId) {
                        sawGetData = true;
                    }
                }
            }
        }
        BOOST_CHECK(sawGetData);
        newPeer.vSendMsg.clear();
        newPeer.nSendSize = 0;
        newPeer.fPauseSend = false;
    }

    // 3. Per-peer sliding rate limit: 10 offers / 60s allowed, 11th dropped WITHOUT Misbehaving
    for (int i = 0; i < 11; ++i) {
        CKey k;
        k.MakeNewKey(true);
        const sharedmn::CSharedMNOffer peerOffer = makeValidOffer(k, -i);
        CDataStream ssOffer(SER_NETWORK, PROTOCOL_VERSION);
        ssOffer << peerOffer;
        PushV1WireMessage(newPeer, NetMsgType::SHMNOFFER, ssOffer.str(), *connman);
        if (i < 10) {
            BOOST_CHECK(sharedmn::g_sharedMNOffers.HaveOffer(peerOffer.GetId()));
        } else {
            BOOST_CHECK(!sharedmn::g_sharedMNOffers.HaveOffer(peerOffer.GetId()));
        }
    }
    CNodeStateStats statsNew;
    BOOST_REQUIRE(GetNodeStateStats(newPeer.GetId(), statsNew));
    BOOST_CHECK_EQUAL(statsNew.nMisbehavior, 0);
    BOOST_CHECK(!connman->IsBanned(addrNew));

    // 4. Separate peer sending invalid signature or unbacked proof-of-funds or oversized payload gets Misbehaving(20)
    CAddress addrBad(ip(0xa0b0c203), NODE_NONE);
    CNode badPeer(id++, NODE_NETWORK, 0, INVALID_SOCKET, addrBad, 0, 0, "", true);
    badPeer.fV2AutoDetect = false;
    badPeer.fV2Transport = false;
    badPeer.SetSendVersion(PROTOCOL_VERSION);
    GetNodeSignals().InitializeNode(&badPeer, *connman);
    badPeer.nVersion = PROTOCOL_VERSION;
    PushV1WireMessage(badPeer, NetMsgType::VERACK, "", *connman);

    CKey kBad;
    kBad.MakeNewKey(true);
    sharedmn::CSharedMNOffer badSigOffer = makeValidOffer(kBad);
    badSigOffer.vchSig[0] ^= 0xff;
    {
        CDataStream ssBad(SER_NETWORK, PROTOCOL_VERSION);
        ssBad << badSigOffer;
        PushV1WireMessage(badPeer, NetMsgType::SHMNOFFER, ssBad.str(), *connman);
        CNodeStateStats statsBad;
        BOOST_REQUIRE(GetNodeStateStats(badPeer.GetId(), statsBad));
        BOOST_CHECK_GE(statsBad.nMisbehavior, 20);
    }

    // Missing proof-of-funds UTXO is transient (propagation/race) and must NOT penalize peer
    {
        sharedmn::CSharedMNOffer missingUtxoOffer = localOffer;
        missingUtxoOffer.fundsOutpoint = COutPoint(InsecureRand256(), 1);
        BOOST_REQUIRE(missingUtxoOffer.Sign(kLocal));
        CDataStream ssMissing(SER_NETWORK, PROTOCOL_VERSION);
        ssMissing << missingUtxoOffer;
        PushV1WireMessage(badPeer, NetMsgType::SHMNOFFER, ssMissing.str(), *connman);
        CNodeStateStats statsBad;
        BOOST_REQUIRE(GetNodeStateStats(badPeer.GetId(), statsBad));
        BOOST_CHECK_LT(statsBad.nMisbehavior, 40);
    }

    // Wrong-owner proof-of-funds UTXO (exists in pcoinsTip for kLocal, claimed by kWrongOwner) adds Misbehaving(20)
    {
        CKey kWrongOwner;
        kWrongOwner.MakeNewKey(true);
        sharedmn::CSharedMNOffer wrongOwnerOffer = makeValidOffer(kWrongOwner);
        wrongOwnerOffer.fundsOutpoint = localOffer.fundsOutpoint;
        BOOST_REQUIRE(wrongOwnerOffer.Sign(kWrongOwner));
        CDataStream ssWrong(SER_NETWORK, PROTOCOL_VERSION);
        ssWrong << wrongOwnerOffer;
        PushV1WireMessage(badPeer, NetMsgType::SHMNOFFER, ssWrong.str(), *connman);
        CNodeStateStats statsBad;
        BOOST_REQUIRE(GetNodeStateStats(badPeer.GetId(), statsBad));
        BOOST_CHECK_GE(statsBad.nMisbehavior, 40);
    }

    // Trailing garbage triggers Misbehaving(20)
    {
        CDataStream ssTrail(SER_NETWORK, PROTOCOL_VERSION);
        ssTrail << localOffer << static_cast<uint8_t>(0x42);
        PushV1WireMessage(badPeer, NetMsgType::SHMNOFFER, ssTrail.str(), *connman);
        CNodeStateStats statsBad;
        BOOST_REQUIRE(GetNodeStateStats(badPeer.GetId(), statsBad));
        BOOST_CHECK_GE(statsBad.nMisbehavior, 60);
    }

    // 3. SHMNJOIN / SHMNOFFERCANCEL version gate (71012 legacy vs 71013 upgraded)
    CKey kJoinFunds, kJoinPart;
    kJoinFunds.MakeNewKey(true);
    kJoinPart.MakeNewKey(true);
    const COutPoint joinFundsOut(InsecureRand256(), 2);
    {
        LOCK(cs_main);
        pcoinsTip->AddCoin(joinFundsOut, Coin(CTxOut(2000 * COIN, GetScriptForDestination(WitnessV0KeyHash(kJoinFunds.GetPubKey().GetID()))), nTipHeight - 30, false, false), false);
    }
    sharedmn::CSharedMNJoinRequest joinReq;
    joinReq.nNetworkMagic = sharedmn::GetActiveNetworkMagic();
    joinReq.offerId = localOffer.GetId();
    joinReq.nSlotIndex = 1;
    joinReq.fundsPubKey = kJoinFunds.GetPubKey();
    joinReq.fundsOutpoint = joinFundsOut;
    joinReq.participantPubKey = kJoinPart.GetPubKey();
    joinReq.strPayoutAddress = EncodeDestination(WitnessV0KeyHash(kJoinPart.GetPubKey().GetID()));
    joinReq.strContact = "joiner";
    joinReq.nCreatedTime = nNow;
    joinReq.nExpiresAt = nNow + 1800;
    BOOST_REQUIRE(joinReq.Sign(kJoinFunds));
    {
        CDataStream ssJoin(SER_NETWORK, PROTOCOL_VERSION);
        ssJoin << joinReq;
        PushV1WireMessage(newPeer, NetMsgType::SHMNJOIN, ssJoin.str(), *connman);
        BOOST_CHECK(sharedmn::g_sharedMNOffers.HaveJoinRequest(joinReq.GetId()));
    }

    // 71012 peer must NOT receive MSG_SHMN_JOIN or MSG_SHMN_OFFER_CANCEL on VERACK
    CAddress addr71012(ip(0xa0b0c205), NODE_NONE);
    CNode peer71012(id++, NODE_NETWORK, 0, INVALID_SOCKET, addr71012, 0, 0, "", true);
    peer71012.fV2AutoDetect = false;
    peer71012.fV2Transport = false;
    peer71012.SetSendVersion(SHMN_JOIN_PROTO_VERSION - 1);
    GetNodeSignals().InitializeNode(&peer71012, *connman);
    peer71012.nVersion = SHMN_JOIN_PROTO_VERSION - 1;
    PushV1WireMessage(peer71012, NetMsgType::VERACK, "", *connman);
    {
        LOCK(peer71012.cs_inventory);
        for (const CInv& inv : peer71012.vInventoryToSend) {
            BOOST_CHECK(inv.type != MSG_SHMN_JOIN);
            BOOST_CHECK(inv.type != MSG_SHMN_OFFER_CANCEL);
        }
    }

    // Invalid signature on SHMNJOIN (distinct ID not already in pool) penalizes peer
    sharedmn::CSharedMNJoinRequest badJoin = joinReq;
    badJoin.nCreatedTime = nNow + 1;
    badJoin.strContact = "bad-joiner";
    BOOST_REQUIRE(badJoin.Sign(kJoinFunds));
    badJoin.vchSig[0] ^= 0xff;
    {
        CNodeStateStats beforeStats;
        BOOST_REQUIRE(GetNodeStateStats(badPeer.GetId(), beforeStats));
        CDataStream ssBadJoin(SER_NETWORK, PROTOCOL_VERSION);
        ssBadJoin << badJoin;
        PushV1WireMessage(badPeer, NetMsgType::SHMNJOIN, ssBadJoin.str(), *connman);
        CNodeStateStats afterStats;
        BOOST_REQUIRE(GetNodeStateStats(badPeer.GetId(), afterStats));
        BOOST_CHECK_GE(afterStats.nMisbehavior, beforeStats.nMisbehavior + 20);
    }

    // Valid SHMNOFFERCANCEL removes offer + join request
    sharedmn::CSharedMNOfferCancel cancelMsg;
    cancelMsg.nNetworkMagic = sharedmn::GetActiveNetworkMagic();
    cancelMsg.offerId = localOffer.GetId();
    cancelMsg.coordinatorPubKey = kLocal.GetPubKey();
    cancelMsg.nCancelTime = nNow + 10;
    BOOST_REQUIRE(cancelMsg.Sign(kLocal));
    {
        CDataStream ssCancel(SER_NETWORK, PROTOCOL_VERSION);
        ssCancel << cancelMsg;
        PushV1WireMessage(newPeer, NetMsgType::SHMNOFFERCANCEL, ssCancel.str(), *connman);
        BOOST_CHECK(sharedmn::g_sharedMNOffers.IsOfferCancelled(localOffer.GetId()));
        BOOST_CHECK(!sharedmn::g_sharedMNOffers.HaveOffer(localOffer.GetId()));
        BOOST_CHECK(!sharedmn::g_sharedMNOffers.HaveJoinRequest(joinReq.GetId()));
    }

    bool fUpdate = false;
    GetNodeSignals().FinalizeNode(oldPeer.GetId(), fUpdate);
    GetNodeSignals().FinalizeNode(peer71012.GetId(), fUpdate);
    GetNodeSignals().FinalizeNode(newPeer.GetId(), fUpdate);
    GetNodeSignals().FinalizeNode(badPeer.GetId(), fUpdate);
    sharedmn::g_sharedMNOffers.Clear();
    {
        LOCK(cs_main);
        pindexBestHeader = pOrigBestHeader;
        chainActive.SetTip(pOrigTip);
        for (const COutPoint& out : vAddedCoins) {
            pcoinsTip->SpendCoin(out);
        }
        for (const uint256& h : vHashes) {
            mapBlockIndex.erase(h);
        }
    }
    for (CBlockIndex* pIdx : vIndices) {
        delete pIdx;
    }
    SelectParams(prevNet);
}

BOOST_AUTO_TEST_CASE(dalga1_header_blackhole_and_mempool_minfee)
{
    // #1: Header-only mapBlockIndex entry (without BLOCK_HAVE_DATA) or BLOCK_FAILED_* entry must NOT lock LLMQ view-change
    {
        CKey k1, k2;
        k1.MakeNewKey(true);
        k2.MakeNewKey(true);
        const int64_t t0 = GetTime();

        auto testLockWithStatus = [&](uint32_t status) -> bool {
            const uint256 prevHash = InsecureRand256();
            const uint256 blk1 = InsecureRand256();
            const uint256 blk2 = InsecureRand256();
            CBlockIndex* pIdx = new CBlockIndex();
            {
                LOCK(cs_main);
                auto it = mapBlockIndex.emplace(blk1, pIdx).first;
                pIdx->phashBlock = &it->first;
                pIdx->nStatus = status;
            }
            BOOST_REQUIRE(llmq::AllowQuorumSignature(prevHash, k1.GetPubKey(), blk1, 0, t0));
            const bool fAllowed = llmq::AllowQuorumSignature(prevHash, k2.GetPubKey(), blk2, 1, t0 + 100);
            {
                LOCK(cs_main);
                mapBlockIndex.erase(blk1);
            }
            delete pIdx;
            return fAllowed;
        };

        BOOST_CHECK(testLockWithStatus(0));
        BOOST_CHECK(!testLockWithStatus(BLOCK_HAVE_DATA));
        BOOST_CHECK(testLockWithStatus(BLOCK_HAVE_DATA | BLOCK_FAILED_VALID));
    }

    // #11: AcceptToMemoryPool must reject low-fee tx early with "mempool min fee not met" when mempool.GetMinFee is elevated
    {
        LOCK2(cs_main, mempool.cs);
        mempool.clear();

        CMutableTransaction mtxFill;
        mtxFill.vin.resize(1);
        mtxFill.vin[0].prevout = COutPoint(InsecureRand256(), 0);
        mtxFill.vout.resize(1);
        mtxFill.vout[0].nValue = 0;
        mtxFill.vout[0].scriptPubKey = CScript() << OP_RETURN << std::vector<unsigned char>(32, 0x11);
        CTransaction txFill(mtxFill);
        CTxMemPoolEntry fillEntry(txFill, 1 * COIN, GetTime(), 1.0, 0, true, 1 * COIN, false, 0);
        mempool.addUnchecked(txFill.GetHash(), fillEntry);
        mempool.TrimToSize(1);
        BOOST_REQUIRE_GT(mempool.GetMinFee(GetArg("-maxmempool", 300) * 1000000).GetFeePerK(), 0);

        CKey key;
        key.MakeNewKey(true);
        CBasicKeyStore keystore;
        keystore.AddKey(key);
        const CScript spk = GetScriptForDestination(key.GetPubKey().GetID());
        const COutPoint spendOut(InsecureRand256(), 0);
        const CAmount nCoinVal = 1 * COIN;
        pcoinsTip->AddCoin(spendOut, Coin(CTxOut(nCoinVal, spk), 0, false, false), false);

        CMutableTransaction mtxLow;
        mtxLow.vin.push_back(CTxIn(spendOut));
        mtxLow.vout.push_back(CTxOut(nCoinVal - 5000, spk)); // > minRelayTxFee, << elevated rolling min fee
        BOOST_REQUIRE(SignSignature(keystore, spk, mtxLow, 0, nCoinVal, SIGHASH_ALL));

        CValidationState stLow;
        bool fMissing = false;
        BOOST_CHECK(!AcceptToMemoryPool(mempool, stLow, CTransaction(mtxLow), false, &fMissing, false, false));
        BOOST_CHECK(!fMissing);
        BOOST_CHECK_EQUAL(stLow.GetRejectReason(), "mempool min fee not met");

        mempool.clear();
        pcoinsTip->SpendCoin(spendOut);
    }
}

BOOST_AUTO_TEST_CASE(DoS_disconnect_old_protocol_and_cmpctblock_v2)
{
    connman->ClearBanned();
    const CBaseChainParams::Network prevNet = Params().NetworkID();
    CBlockIndex* pOrigTip = chainActive.Tip();
    CBlockIndex* pOrigBestHeader = pindexBestHeader;
    BOOST_REQUIRE(pOrigTip != nullptr);
    SelectParams(CBaseChainParams::REGTEST);

    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIndices;
    std::vector<NodeId> vNodesToFinalize;

    struct Cleanup {
        CBaseChainParams::Network net;
        CBlockIndex* origTip;
        CBlockIndex* origHeader;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& idxs;
        std::vector<NodeId>& nodeIds;
        ~Cleanup()
        {
            for (NodeId nid : nodeIds) {
                bool fUpdate = false;
                GetNodeSignals().FinalizeNode(nid, fUpdate);
            }
            mempool.clear();
            {
                LOCK(cs_main);
                chainActive.SetTip(origTip);
                pindexBestHeader = origHeader;
                for (size_t i = 0; i < idxs.size(); ++i) {
                    mapBlockIndex.erase(hashes[i]);
                    delete idxs[i];
                }
            }
            SelectParams(net);
        }
    } cleanup{prevNet, pOrigTip, pOrigBestHeader, vHashes, vIndices, vNodesToFinalize};

    // 1. CNode::DisconnectOldProtocol must NOT resurrect fDisconnect=true when nVersionIn >= nVersionRequired
    {
        CAddress addrAlive(ip(0xa0b0c301), NODE_NONE);
        CNode nodeKeepDisc(id++, NODE_NETWORK, 0, INVALID_SOCKET, addrAlive, 0, 0, "", true);
        nodeKeepDisc.fV2AutoDetect = false;
        nodeKeepDisc.fV2Transport = false;
        nodeKeepDisc.fDisconnect = true;
        BOOST_CHECK(!nodeKeepDisc.DisconnectOldProtocol(ActiveProtocol(), ActiveProtocol(), "block"));
        BOOST_CHECK(nodeKeepDisc.fDisconnect);

        CAddress addrObs(ip(0xa0b0c302), NODE_NONE);
        CNode nodeOld(id++, NODE_NETWORK, 0, INVALID_SOCKET, addrObs, 0, 0, "", true);
        nodeOld.fV2AutoDetect = false;
        nodeOld.fV2Transport = false;
        nodeOld.fDisconnect = false;
        BOOST_CHECK(nodeOld.DisconnectOldProtocol(ActiveProtocol() - 1, ActiveProtocol(), "version"));
        BOOST_CHECK(nodeOld.fDisconnect);
    }

    // 2. Advance regtest tip to recent time so IsInitialBlockDownload() == false
    CBlockIndex* pRecentTip = new CBlockIndex();
    pRecentTip->pprev = pOrigTip;
    pRecentTip->nHeight = pOrigTip->nHeight + 1;
    pRecentTip->nTime = static_cast<unsigned int>(GetTime() - 120);
    pRecentTip->nBits = 0x207fffff;
    pRecentTip->nChainWork = ArithToUint256(UintToArith256(pOrigTip->nChainWork) + 1);
    const uint256 recentHash = InsecureRand256();
    {
        LOCK(cs_main);
        auto it = mapBlockIndex.emplace(recentHash, pRecentTip).first;
        pRecentTip->phashBlock = &it->first;
        pRecentTip->BuildSkip();
        vHashes.push_back(recentHash);
        vIndices.push_back(pRecentTip);
        chainActive.SetTip(pRecentTip);
        pindexBestHeader = pRecentTip;
    }
    BOOST_REQUIRE(!IsInitialBlockDownload());

    auto makeValidPoWNonce = [](CBlock& blk) {
        blk.nNonce = 0;
        while (!CheckProofOfWork(blk.GetHash(), blk.nBits)) {
            ++blk.nNonce;
        }
    };

    // Put a SegWit transaction in mempool (wtxid != txid due to witness stack)
    CMutableTransaction mtxSw;
    mtxSw.nVersion = 2;
    mtxSw.vin.emplace_back(COutPoint(InsecureRand256(), 0));
    mtxSw.vin[0].scriptWitness.stack.emplace_back(std::vector<unsigned char>(32, 0xAB));
    mtxSw.vout.emplace_back(1 * COIN, CScript() << OP_TRUE);
    const CTransaction txSw(mtxSw);
    BOOST_REQUIRE(txSw.GetWitnessHash() != txSw.GetHash());
    {
        LOCK(mempool.cs);
        mempool.addUnchecked(txSw.GetHash(), CTxMemPoolEntry(txSw, 10000, GetTime(), 0.0, pRecentTip->nHeight, false, 0, false, 10000));
    }

    CMutableTransaction cb;
    cb.vin.emplace_back(COutPoint(), CScript() << (pRecentTip->nHeight + 1) << OP_0);

    CBlock blkV2;
    blkV2.nVersion = 3;
    blkV2.hashPrevBlock = recentHash;
    blkV2.nTime = pRecentTip->nTime + 30;
    blkV2.nBits = 0x207fffff;
    blkV2.vtx.push_back(CTransaction(cb));
    blkV2.vtx.push_back(txSw);
    blkV2.hashMerkleRoot = BlockMerkleRoot(blkV2);
    makeValidPoWNonce(blkV2);

    const CBlockHeaderAndShortTxIDs cmpctV2(blkV2, /*fUseWTXID=*/true);
    BOOST_REQUIRE_EQUAL(cmpctV2.shorttxids.size(), 1U);

    // 2a. Peer with fSentCmpct=true and NODE_WITNESS must resolve v2 WTXID shortid (no GETBLOCKTXN sent)
    {
        CAddress addrV2(ip(0xa0b0c303), NODE_NONE);
        CNode peerV2(id++, static_cast<ServiceFlags>(NODE_NETWORK | NODE_WITNESS), 0, INVALID_SOCKET, addrV2, 0, 0, "", true);
        peerV2.fV2AutoDetect = false;
        peerV2.fV2Transport = false;
        peerV2.SetSendVersion(PROTOCOL_VERSION);
        GetNodeSignals().InitializeNode(&peerV2, *connman);
        vNodesToFinalize.push_back(peerV2.GetId());
        peerV2.nVersion = PROTOCOL_VERSION;
        peerV2.SetRecvVersion(PROTOCOL_VERSION);
        peerV2.nServices = static_cast<ServiceFlags>(NODE_NETWORK | NODE_WITNESS);
        peerV2.fSentCmpct = true;
        peerV2.nCmpctBlockVersion = 0; // simulate peer not yet echoed SENDCMPCT(2) back
        peerV2.fSuccessfullyConnected = true;

        CDataStream ssV2(SER_NETWORK, PROTOCOL_VERSION);
        ssV2 << cmpctV2;
        PushV1WireMessage(peerV2, NetMsgType::CMPCTBLOCK, ssV2.str(), *connman);

        LOCK(peerV2.cs_vSend);
        for (size_t i = 0; i + 1 < peerV2.vSendMsg.size(); i += 2) {
            CMessageHeader sentHdr(Params().MessageStart());
            CDataStream ssHdr(peerV2.vSendMsg[i], SER_NETWORK, INIT_PROTO_VERSION);
            ssHdr >> sentHdr;
            BOOST_CHECK_NE(sentHdr.GetCommand(), std::string(NetMsgType::GETBLOCKTXN));
        }
    }

    // 2b. Contrast: peer explicitly on v1 must fail WTXID match and request GETBLOCKTXN
    {
        CMutableTransaction cb1;
        cb1.vin.emplace_back(COutPoint(), CScript() << (pRecentTip->nHeight + 1) << OP_1);

        CBlock blkV1;
        blkV1.nVersion = 3;
        blkV1.hashPrevBlock = recentHash;
        blkV1.nTime = pRecentTip->nTime + 31;
        blkV1.nBits = 0x207fffff;
        blkV1.vtx.push_back(CTransaction(cb1));
        blkV1.vtx.push_back(txSw);
        blkV1.hashMerkleRoot = BlockMerkleRoot(blkV1);
        makeValidPoWNonce(blkV1);

        const CBlockHeaderAndShortTxIDs cmpctV1(blkV1, /*fUseWTXID=*/true);
        BOOST_REQUIRE_EQUAL(cmpctV1.shorttxids.size(), 1U);

        CAddress addrV1(ip(0xa0b0c304), NODE_NONE);
        CNode peerV1(id++, NODE_NETWORK, 0, INVALID_SOCKET, addrV1, 0, 0, "", true);
        peerV1.fV2AutoDetect = false;
        peerV1.fV2Transport = false;
        peerV1.SetSendVersion(PROTOCOL_VERSION);
        GetNodeSignals().InitializeNode(&peerV1, *connman);
        vNodesToFinalize.push_back(peerV1.GetId());
        peerV1.nVersion = PROTOCOL_VERSION;
        peerV1.SetRecvVersion(PROTOCOL_VERSION);
        peerV1.fSentCmpct = false;
        peerV1.nCmpctBlockVersion = 1;
        peerV1.fSuccessfullyConnected = true;

        CDataStream ssV1(SER_NETWORK, PROTOCOL_VERSION);
        ssV1 << cmpctV1;
        PushV1WireMessage(peerV1, NetMsgType::CMPCTBLOCK, ssV1.str(), *connman);

        LOCK(peerV1.cs_vSend);
        BOOST_REQUIRE_EQUAL(peerV1.vSendMsg.size(), 2U);
        CMessageHeader sentHdr(Params().MessageStart());
        CDataStream ssHdr(peerV1.vSendMsg[0], SER_NETWORK, INIT_PROTO_VERSION);
        ssHdr >> sentHdr;
        BOOST_CHECK_EQUAL(sentHdr.GetCommand(), std::string(NetMsgType::GETBLOCKTXN));
    }

    // 2c. Missing-parent CMPCTBLOCK must send GETHEADERS with hashStop == UINT256_ZERO
    {
        CBlock blkOrphan;
        blkOrphan.nVersion = 3;
        blkOrphan.hashPrevBlock = InsecureRand256(); // unknown parent
        blkOrphan.nTime = pRecentTip->nTime + 60;
        blkOrphan.nBits = 0x207fffff;
        blkOrphan.vtx.push_back(CTransaction(cb));
        blkOrphan.hashMerkleRoot = BlockMerkleRoot(blkOrphan);
        makeValidPoWNonce(blkOrphan);

        const CBlockHeaderAndShortTxIDs cmpctOrphan(blkOrphan, true);
        CAddress addrOrph(ip(0xa0b0c305), NODE_NONE);
        CNode peerOrph(id++, static_cast<ServiceFlags>(NODE_NETWORK | NODE_WITNESS), 0, INVALID_SOCKET, addrOrph, 0, 0, "", true);
        peerOrph.fV2AutoDetect = false;
        peerOrph.fV2Transport = false;
        peerOrph.SetSendVersion(PROTOCOL_VERSION);
        GetNodeSignals().InitializeNode(&peerOrph, *connman);
        vNodesToFinalize.push_back(peerOrph.GetId());
        peerOrph.nVersion = PROTOCOL_VERSION;
        peerOrph.SetRecvVersion(PROTOCOL_VERSION);
        peerOrph.fSuccessfullyConnected = true;

        CDataStream ssOrph(SER_NETWORK, PROTOCOL_VERSION);
        ssOrph << cmpctOrphan;
        PushV1WireMessage(peerOrph, NetMsgType::CMPCTBLOCK, ssOrph.str(), *connman);

        LOCK(peerOrph.cs_vSend);
        BOOST_REQUIRE_EQUAL(peerOrph.vSendMsg.size(), 2U);
        CMessageHeader sentHdr(Params().MessageStart());
        CDataStream ssHdr(peerOrph.vSendMsg[0], SER_NETWORK, INIT_PROTO_VERSION);
        ssHdr >> sentHdr;
        BOOST_CHECK_EQUAL(sentHdr.GetCommand(), std::string(NetMsgType::GETHEADERS));

        CBlockLocator loc;
        uint256 hashStop;
        CDataStream ssPay(peerOrph.vSendMsg[1], SER_NETWORK, PROTOCOL_VERSION);
        ssPay >> loc >> hashStop;
        BOOST_CHECK(hashStop == UINT256_ZERO);
    }
}

BOOST_AUTO_TEST_SUITE_END()
