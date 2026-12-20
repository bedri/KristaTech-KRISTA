// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2016 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "net_processing.h"
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "main.h"
#include <fstream>
#include <unistd.h>
#include "adam.h"

#include "addrman.h"
#include "amount.h"
#include "blockfilter.h"
#include "blocksignature.h"
#include "chainparams.h"
#include "base58.h"
#include "checkpoints.h"
#include "checkqueue.h"
#include "consensus/consensus.h"
#include "consensus/merkle.h"
#include "consensus/tx_verify.h"
#include "consensus/validation.h"
#include "fs.h"
#include "index/blockfilterindex.h"
#include "init.h"
#include "kernel.h"
#include "llmq.h"
#include "llmq_messages.h"
#include "evo/sharedmnoffer.h"
#include "masternode-payments.h"
#include "merkleblock.h"
#include "miner.h"
#include "blockencodings.h"
#include "messagesigner.h"
#include "net.h"
#include "netmessagemaker.h"
#include "netbase.h"
#include "policy/packages.h"
#include "policy/policy.h"
#include "pow.h"
#include "txdb.h"
#include "txmempool.h"
#include "txorphanage.h"
#include "txreconciliation.h"
#include "guiinterface.h"
#include "util.h"
#include "utilmoneystr.h"
#include "utilstrencodings.h"
#include "validationinterface.h"

#ifdef ENABLE_WALLET
#include "wallet/wallet.h"
#include "wallet/walletmanager.h"
#endif

#include "masternode-sync.h"
#include <sstream>

#include <boost/algorithm/string/replace.hpp>
#include <boost/thread.hpp>
#include <boost/foreach.hpp>
#include <atomic>
#include <deque>
#include <queue>
#include <unordered_set>

struct PartiallyDownloadedBlock {
    CBlockHeader header;
    std::vector<unsigned char> vchBlockSig;
    std::vector<CTransaction> vtx;
    std::vector<uint16_t> missing_indexes;
    int64_t nAddedTime{0};
    size_t nApproxBytes{0};
};
static std::map<std::pair<NodeId, uint256>, PartiallyDownloadedBlock> mapPartiallyDownloadedBlocks;
static size_t nPartialBlocksTotalBytes = 0;
static constexpr int64_t PARTIAL_BLOCK_TTL_SECS = 45;
static constexpr size_t MAX_GLOBAL_PARTIAL_BLOCKS = 24;
static constexpr size_t MAX_GLOBAL_PARTIAL_BYTES = 48 * 1024 * 1024;
static constexpr size_t MAX_PEER_PARTIAL_BLOCKS = 4;
static RecursiveMutex cs_partiallyDownloadedBlocks;

static void ErasePartialBlockLocked(std::map<std::pair<NodeId, uint256>, PartiallyDownloadedBlock>::iterator it) EXCLUSIVE_LOCKS_REQUIRED(cs_partiallyDownloadedBlocks)
{
    nPartialBlocksTotalBytes -= std::min(nPartialBlocksTotalBytes, it->second.nApproxBytes);
    mapPartiallyDownloadedBlocks.erase(it);
}

static void EvictExpiredPartialBlocksLocked(int64_t nNow) EXCLUSIVE_LOCKS_REQUIRED(cs_partiallyDownloadedBlocks)
{
    for (auto it = mapPartiallyDownloadedBlocks.begin(); it != mapPartiallyDownloadedBlocks.end(); ) {
        if (nNow - it->second.nAddedTime > PARTIAL_BLOCK_TTL_SECS || it->second.nAddedTime > nNow + PARTIAL_BLOCK_TTL_SECS) {
            nPartialBlocksTotalBytes -= std::min(nPartialBlocksTotalBytes, it->second.nApproxBytes);
            it = mapPartiallyDownloadedBlocks.erase(it);
        } else {
            ++it;
        }
    }
}

struct PeerRateLimitEntry {
    int64_t nWindowStart{0};
    int nCount{0};
};

struct PeerTokenBucketEntry {
    double dTokens{0.0};
    int64_t nLastTimeMs{0};
    PeerTokenBucketEntry() = default;
    PeerTokenBucketEntry(double dTokensIn, int64_t nLastTimeMsIn)
        : dTokens(dTokensIn), nLastTimeMs(nLastTimeMsIn) {}
};

static bool AllowCFilterRequest(CNode* pfrom)
{
    if (!pfrom->fSuccessfullyConnected || pfrom->fPauseSend) {
        return false;
    }
    static constexpr double CFILTER_MAX_BUCKET = 4.0;
    static constexpr double CFILTER_REFILL_PER_SEC = 0.5;
    const int64_t now_us = GetTimeMicros();
    if (pfrom->nLastCFilterTokenUpdate == 0) {
        pfrom->nLastCFilterTokenUpdate = now_us;
        pfrom->nCFilterTokenBucket = CFILTER_MAX_BUCKET;
    } else if (now_us > pfrom->nLastCFilterTokenUpdate) {
        const double elapsed_sec = static_cast<double>(now_us - pfrom->nLastCFilterTokenUpdate) / 1000000.0;
        pfrom->nCFilterTokenBucket = std::min(CFILTER_MAX_BUCKET, pfrom->nCFilterTokenBucket + elapsed_sec * CFILTER_REFILL_PER_SEC);
        pfrom->nLastCFilterTokenUpdate = now_us;
    } else if (now_us < pfrom->nLastCFilterTokenUpdate) {
        pfrom->nLastCFilterTokenUpdate = now_us;
    }
    if (pfrom->nCFilterTokenBucket < 1.0) {
        return false;
    }
    pfrom->nCFilterTokenBucket -= 1.0;
    return true;
}

template <typename KeyT>
static bool CheckSlidingRateLimitLocked(std::map<KeyT, PeerRateLimitEntry>& table, const KeyT& key, int64_t now, int64_t windowSecs, int maxCount, size_t maxEntries = 2048)
{
    PeerRateLimitEntry& entry = table[key];
    if (now - entry.nWindowStart >= windowSecs) {
        entry.nWindowStart = now;
        entry.nCount = 0;
    }
    if (++entry.nCount > maxCount) {
        return false;
    }
    if (table.size() > maxEntries) {
        for (auto it = table.begin(); it != table.end(); ) {
            if (now - it->second.nWindowStart >= std::max<int64_t>(windowSecs * 2, 60)) {
                it = table.erase(it);
            } else {
                ++it;
            }
        }
        while (table.size() > maxEntries) {
            auto oldest = table.begin();
            for (auto it = table.begin(); it != table.end(); ++it) {
                if (it->second.nWindowStart < oldest->second.nWindowStart) {
                    oldest = it;
                }
            }
            table.erase(oldest);
        }
    }
    return true;
}

static bool CheckPeerTokenBucketLocked(std::map<NodeId, PeerTokenBucketEntry>& table, NodeId peerId, int64_t nowMs, double maxBurst, double refillPerSec, size_t maxEntries = 2048)
{
    auto it = table.find(peerId);
    if (it == table.end()) {
        if (table.size() >= maxEntries) {
            for (auto evIt = table.begin(); evIt != table.end(); ) {
                if (nowMs - evIt->second.nLastTimeMs >= 60000) {
                    evIt = table.erase(evIt);
                } else {
                    ++evIt;
                }
            }
            if (table.size() >= maxEntries) {
                table.erase(table.begin());
            }
        }
        it = table.emplace(peerId, PeerTokenBucketEntry{maxBurst, nowMs}).first;
    } else {
        double elapsedSecs = std::max<int64_t>(0, nowMs - it->second.nLastTimeMs) / 1000.0;
        it->second.dTokens = std::min(maxBurst, it->second.dTokens + elapsedSecs * refillPerSec);
        it->second.nLastTimeMs = nowMs;
    }
    if (it->second.dTokens < 1.0) {
        return false;
    }
    it->second.dTokens -= 1.0;
    return true;
}

static RecursiveMutex cs_p2p_rate;
static std::map<NodeId, PeerRateLimitEntry> mapPeerPoSCoordRate GUARDED_BY(cs_p2p_rate);
static std::map<std::vector<unsigned char>, PeerRateLimitEntry> mapSubnetPoSCoordRate GUARDED_BY(cs_p2p_rate);
static std::map<NodeId, PeerRateLimitEntry> mapPeerPoSCoordSigRate GUARDED_BY(cs_p2p_rate);
static std::map<NodeId, PeerRateLimitEntry> mapPeerAdamSolRate GUARDED_BY(cs_p2p_rate);
static std::map<NodeId, PeerRateLimitEntry> mapPeerAdamOrphanRate GUARDED_BY(cs_p2p_rate);
static std::map<NodeId, PeerRateLimitEntry> mapPeerProposeBlockRate GUARDED_BY(cs_p2p_rate);
static std::map<std::pair<NodeId, uint256>, PeerRateLimitEntry> mapPeerProposeReplyRate GUARDED_BY(cs_p2p_rate);
static std::map<NodeId, PeerRateLimitEntry> mapPeerQuorumSigShareRate GUARDED_BY(cs_p2p_rate);
static std::map<NodeId, PeerTokenBucketEntry> mapPeerGetBlocksRate GUARDED_BY(cs_p2p_rate);
static std::map<NodeId, PeerRateLimitEntry> mapPeerCmpctBlockRate GUARDED_BY(cs_p2p_rate);
static std::map<NodeId, PeerRateLimitEntry> mapPeerGetBlockTxnRate GUARDED_BY(cs_p2p_rate);
static std::map<NodeId, PeerRateLimitEntry> mapPeerShmnOfferRate GUARDED_BY(cs_p2p_rate);
static std::map<NodeId, PeerRateLimitEntry> mapPeerShmnOfferTransientRate GUARDED_BY(cs_p2p_rate);
static std::map<NodeId, PeerRateLimitEntry> mapPeerShmnJoinRate GUARDED_BY(cs_p2p_rate);
static std::map<NodeId, PeerRateLimitEntry> mapPeerShmnJoinTransientRate GUARDED_BY(cs_p2p_rate);
static std::map<NodeId, PeerRateLimitEntry> mapPeerShmnCancelRate GUARDED_BY(cs_p2p_rate);
static constexpr int SHMN_OFFER_MAX_TRANSIENT_PER_WINDOW = 8;
static constexpr int SHMN_JOIN_MAX_TRANSIENT_PER_WINDOW = 16;

// Must be invoked with NO locks held. Automatically assembles vQuorumSig and submits a cached
// PROPOSEBLOCK via ProcessNewBlock once >= threshold quorum shares arrive (preserving a short
// grace window so the originator can collect all shares first).
static void TryFinalizeProposedBlockIfReady(const uint256& blockHash, CConnman& connman)
{
    std::shared_ptr<CBlock> pProposed;
    int64_t nFirstSeen = 0;
    {
        LOCK(cs_seen_prop);
        auto itProp = mapProposedBlocks.find(blockHash);
        if (itProp == mapProposedBlocks.end()) {
            return;
        }
        pProposed = itProp->second.first;
        nFirstSeen = itProp->second.second;
    }
    if (!pProposed || pProposed->nVersion < 12) {
        return;
    }

    const CBlockIndex* pindexPrev = nullptr;
    int nHeight = 0;
    llmq::CQuorum quorum;
    {
        LOCK(cs_main);
        pindexPrev = chainActive.Tip();
        if (!pindexPrev || pindexPrev->GetBlockHash() != pProposed->hashPrevBlock) {
            return;
        }
        auto itIdx = mapBlockIndex.find(blockHash);
        if (itIdx != mapBlockIndex.end() && itIdx->second &&
            (itIdx->second->nStatus & (BLOCK_HAVE_DATA | BLOCK_FAILED_MASK))) {
            return;
        }
        nHeight = pindexPrev->nHeight + 1;
        quorum = llmq::GetActiveQuorum(nHeight, pindexPrev, pcoinsTip);
    }
    if (quorum.members.empty()) {
        return;
    }

    std::vector<std::pair<COutPoint, std::vector<unsigned char>>> vShares;
    {
        LOCK(cs_quorum_sigs);
        auto itSigs = mapQuorumBlockSigs.find(blockHash);
        if (itSigs == mapQuorumBlockSigs.end()) {
            return;
        }
        vShares.assign(itSigs->second.begin(), itSigs->second.end());
    }

    const size_t nThreshold = llmq::GetQuorumThreshold(quorum.members.size());
    if (vShares.size() < nThreshold) {
        return;
    }

    std::vector<std::pair<COutPoint, std::vector<unsigned char>>> vCollectedShares;
    std::set<COutPoint> seenShareOutpoints;
    std::set<CBLSPubKey> seenBlsKeys;
    for (const auto& pair : vShares) {
        if (vCollectedShares.size() >= quorum.members.size() ||
            pair.second.empty() || pair.second.size() > 512 ||
            !HasExactBLSSignedDataEncoding(pair.second)) {
            continue;
        }
        if (seenShareOutpoints.count(pair.first) > 0) {
            continue;
        }
        const llmq::CQuorumMember* pMember = nullptr;
        for (const auto& member : quorum.members) {
            if (member.collateralOutpoint == pair.first) {
                pMember = &member;
                break;
            }
        }
        if (!pMember) {
            continue;
        }
        CBLSPubKey blsPk;
        CBLSSignature blsSig;
        if (!VerifyAdamOrDip3Signature(blockHash, pMember->pubKeyMasternode, pair.second, nHeight, pindexPrev, &blsPk, &blsSig, BLSDomain::LLMQ_BLOCK) ||
            !blsPk.IsValid() || !blsSig.IsValid() ||
            (pMember->blsPubKey.IsValid() && blsPk != pMember->blsPubKey) ||
            !seenBlsKeys.insert(blsPk).second) {
            continue;
        }
        seenShareOutpoints.insert(pair.first);
        vCollectedShares.push_back(pair);
    }

    if (vCollectedShares.size() < nThreshold) {
        return;
    }

    // Preserve the proposer's grace window to include remaining signers before stepping in
    if (vCollectedShares.size() < quorum.members.size() && (GetTime() - nFirstSeen) < 5) {
        return;
    }

    llmq::CQuorumSignature qsig;
    if (!llmq::BuildCompactQuorumSignature(blockHash, quorum, vCollectedShares, qsig, pindexPrev, BLSDomain::LLMQ_BLOCK, nHeight)) {
        return;
    }

    {
        LOCK(cs_seen_prop);
        if (mapProposedBlocks.erase(blockHash) == 0) {
            return;
        }
    }

    CBlock finalizedBlock(*pProposed);
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << qsig;
    finalizedBlock.vQuorumSig = std::vector<unsigned char>(ss.begin(), ss.end());

    LogPrintf("TryFinalizeProposedBlockIfReady: Auto-finalizing block %s at height %d with %u/%u quorum signatures (format=0x%02x, bytes=%u)\n",
        blockHash.ToString(), nHeight,
        static_cast<unsigned int>(qsig.GetSignerCount()),
        static_cast<unsigned int>(quorum.members.size()),
        static_cast<unsigned int>(qsig.nFormat),
        static_cast<unsigned int>(finalizedBlock.vQuorumSig.size()));

    CValidationState state;
    ProcessNewBlock(state, nullptr, &finalizedBlock, nullptr, &connman);
}
static std::map<COutPoint, std::set<uint256>> mapSeenStakeCoordReqs GUARDED_BY(cs_pos_coord_sigs);
static uint256 hashSeenStakeCoordParent GUARDED_BY(cs_pos_coord_sigs);
static std::map<NodeId, std::deque<uint256>> mapPeerKnownProposals GUARDED_BY(cs_seen_prop);
static std::map<NodeId, std::deque<uint256>> mapPeerKnownPoSCoordReqs GUARDED_BY(cs_pos_coord_sigs);
static std::map<NodeId, std::vector<uint256>> mapPeerDeferredOffers GUARDED_BY(cs_main);
static std::map<NodeId, std::vector<uint256>> mapPeerDeferredJoins GUARDED_BY(cs_main);
static std::map<NodeId, std::vector<uint256>> mapPeerDeferredCancels GUARDED_BY(cs_main);

static void RecordPeerKnownHashLocked(std::map<NodeId, std::deque<uint256>>& table, NodeId peerId, const uint256& hash)
{
    auto& q = table[peerId];
    if (std::find(q.begin(), q.end(), hash) != q.end()) {
        return;
    }
    if (q.size() >= 64) {
        q.pop_front();
    }
    q.push_back(hash);
}

static bool PeerKnowsHashLocked(const std::map<NodeId, std::deque<uint256>>& table, NodeId peerId, const uint256& hash)
{
    auto it = table.find(peerId);
    if (it == table.end()) {
        return false;
    }
    return std::find(it->second.begin(), it->second.end(), hash) != it->second.end();
}

static constexpr int64_t HEADERS_PRESYNC_IDLE_TIMEOUT_SECS = 60;

struct HeadersSyncState {
    std::vector<CBlockHeader> vHeadersBuffer;
    arith_uint256 nBaseWork;
    arith_uint256 nAccumulatedWork;
    uint256 hashLast;
    size_t nPresyncBytes{0};
    int64_t nLastUpdateTime{0};
    int nLastHeight{0};
    uint32_t nBaseBits{0};
    uint32_t nLastBits{0};
};
static std::map<NodeId, HeadersSyncState> mapHeadersSyncState GUARDED_BY(cs_main);
static size_t nTotalPresyncBytes GUARDED_BY(cs_main) = 0;

static void EraseHeadersSyncStateLocked(NodeId id) EXCLUSIVE_LOCKS_REQUIRED(cs_main)
{
    auto it = mapHeadersSyncState.find(id);
    if (it != mapHeadersSyncState.end()) {
        nTotalPresyncBytes -= std::min(nTotalPresyncBytes, it->second.nPresyncBytes);
        mapHeadersSyncState.erase(it);
    }
}

static void EvictIdleHeadersSyncStatesLocked(int64_t nNow, NodeId skipPeer) EXCLUSIVE_LOCKS_REQUIRED(cs_main)
{
    for (auto it = mapHeadersSyncState.begin(); it != mapHeadersSyncState.end(); ) {
        if (it->first != skipPeer && it->second.nLastUpdateTime > 0 &&
            (nNow - it->second.nLastUpdateTime) > HEADERS_PRESYNC_IDLE_TIMEOUT_SECS) {
            nTotalPresyncBytes -= std::min(nTotalPresyncBytes, it->second.nPresyncBytes);
            it = mapHeadersSyncState.erase(it);
        } else {
            ++it;
        }
    }
}


static const uint64_t RANDOMIZER_ID_ADDRESS_RELAY = 0x3cac0035b5866b90ULL; // SHA256("main address relay")[0:8]

namespace {
/**
     * Sources of received blocks, to be able to send them reject messages or ban
     * them, if processing happens afterwards. Protected by cs_main.
     */
std::map<uint256, NodeId> mapBlockSource;

/**
     * Filter for transactions that were recently rejected by
     * AcceptToMemoryPool. These are not rerequested until the chain tip
     * changes, at which point the entire filter is reset. Protected by
     * cs_main.
     *
     * Without this filter we'd be re-requesting txs from each of our peers,
     * increasing bandwidth consumption considerably. For instance, with 100
     * peers, half of which relay a tx we don't accept, that might be a 50x
     * bandwidth increase. A flooding attacker attempting to roll-over the
     * filter using minimum-sized, 60byte, transactions might manage to send
     * 1000/sec if we have fast peers, so we pick 120,000 to give our peers a
     * two minute window to send invs to us.
     *
     * Decreasing the false positive rate is fairly cheap, so we pick one in a
     * million to make it highly unlikely for users to have issues with this
     * filter.
     *
     * Memory used: 1.7MB
     */
boost::scoped_ptr<CRollingBloomFilter> recentRejects;
boost::scoped_ptr<CRollingBloomFilter> recentRejectsWtxid;
uint256 hashRecentRejectsChainTip;

/** Blocks that are in flight, and that are in the queue to be downloaded. Protected by cs_main. */
struct QueuedBlock {
    uint256 hash;
    CBlockIndex* pindex;        //! Optional.
    int64_t nTime;              //! Time of "getdata" request in microseconds.
    int nValidatedQueuedBefore; //! Number of blocks queued with validated headers (globally) at the time this one is requested.
    bool fValidatedHeaders;     //! Whether this block has validated headers at the time of request.
};
std::map<uint256, std::pair<NodeId, std::list<QueuedBlock>::iterator> > mapBlocksInFlight;

/** Number of blocks in flight with validated headers. */
int nQueuedValidatedHeaders = 0;

/** Number of preferable block download peers. */
int nPreferredDownload = 0;

} // anon namespace

//////////////////////////////////////////////////////////////////////////////
//
// Registration of network node signals.
//

namespace
{
struct CBlockReject {
    unsigned char chRejectCode;
    std::string strRejectReason;
    uint256 hashBlock;
};


class CNodeBlocks
{
public:
    CNodeBlocks():
            maxSize(0),
            maxAvg(0)
    {
        maxSize = GetArg("-blockspamfiltermaxsize", DEFAULT_BLOCK_SPAM_FILTER_MAX_SIZE);
        maxAvg = GetArg("-blockspamfiltermaxavg", DEFAULT_BLOCK_SPAM_FILTER_MAX_AVG);
    }

    bool onBlockReceived(int nHeight) {
        if(nHeight > 0 && maxSize && maxAvg) {
            addPoint(nHeight);
            return true;
        }
        return false;
    }

    bool updateState(CValidationState& state, bool ret)
    {
        // No Blocks
        size_t size = points.size();
        if(size == 0)
            return ret;

        // Compute the number of the received blocks
        size_t nBlocks = 0;
        for(auto point : points)
        {
            nBlocks += point.second;
        }

        // Compute the average value per height
        double nAvgValue = (double)nBlocks / size;

        // Ban the node if try to spam
        bool banNode = (nAvgValue >= 1.5 * maxAvg && size >= maxAvg) ||
                       (nAvgValue >= maxAvg && nBlocks >= maxSize) ||
                       (nBlocks >= maxSize * 3);
        if(banNode)
        {
            // Clear the points and ban the node
            points.clear();
            return state.DoS(100, error("block-spam ban node for sending spam"));
        }

        return ret;
    }

private:
    void addPoint(int height)
    {
        // Remove the last element in the list
        if(points.size() == maxSize)
        {
            points.erase(points.begin());
        }

        // Add the point to the list
        int occurrence = 0;
        auto mi = points.find(height);
        if (mi != points.end())
            occurrence = (*mi).second;
        occurrence++;
        points[height] = occurrence;
    }

private:
    std::map<int,int> points;
    size_t maxSize;
    size_t maxAvg;
};



 /**
 * Maintain validation-specific state about nodes, protected by cs_main, instead
 * by CNode's own locks. This simplifies asynchronous operation, where
 * processing of incoming data is done after the ProcessMessage call returns,
 * and we're no longer holding the node's locks.
 */
struct CNodeState {
    //! The peer's address
    const CService address;
    //! Whether we have a fully established connection.
    bool fCurrentlyConnected;
    //! Accumulated misbehaviour score for this peer.
    int nMisbehavior;
    //! Whether this peer should be disconnected and banned (unless whitelisted).
    bool fShouldBan;
    //! String name of this peer (debugging/logging purposes).
    const std::string name;
    //! List of asynchronously-determined block rejections to notify this peer about.
    std::vector<CBlockReject> rejects;
    //! The best known block we know this peer has announced.
    CBlockIndex* pindexBestKnownBlock;
    //! The hash of the last unknown block this peer has announced.
    uint256 hashLastUnknownBlock;
    //! The last full block we both have.
    CBlockIndex* pindexLastCommonBlock;
    //! Whether we've started headers synchronization with this peer.
    bool fSyncStarted;
    int64_t nLastSyncReqTime;
    //! Since when we're stalling block download progress (in microseconds), or 0.
    int64_t nStallingSince;
    std::list<QueuedBlock> vBlocksInFlight;
    int nBlocksInFlight;
    //! Whether we consider this a preferred download peer.
    bool fPreferredDownload;
    //! Services advertised by this peer in VERSION.
    ServiceFlags nServices;

    CNodeBlocks nodeBlocks;

    CNodeState(CAddress addrIn, std::string addrNameIn) : address(addrIn), name(addrNameIn) {
        fCurrentlyConnected = false;
        nMisbehavior = 0;
        fShouldBan = false;
        pindexBestKnownBlock = NULL;
        hashLastUnknownBlock.SetNull();
        pindexLastCommonBlock = NULL;
        fSyncStarted = false;
        nLastSyncReqTime = 0;
        nStallingSince = 0;
        nBlocksInFlight = 0;
        fPreferredDownload = false;
        nServices = NODE_NONE;
    }
};

/** Map maintaining per-node state. Requires cs_main. */
std::map<NodeId, CNodeState> mapNodeState;

// Requires cs_main.
CNodeState* State(NodeId pnode)
{
    std::map<NodeId, CNodeState>::iterator it = mapNodeState.find(pnode);
    if (it == mapNodeState.end())
        return NULL;
    return &it->second;
}

void UpdatePreferredDownload(CNode* node, CNodeState* state)
{
    nPreferredDownload -= state->fPreferredDownload;

    // Whether this node should be marked as a preferred download node.
    state->fPreferredDownload = (!node->fInbound || node->fWhitelisted) && !node->fOneShot && !node->fClient;

    nPreferredDownload += state->fPreferredDownload;
}

void PushNodeVersion(CNode* pnode, CConnman& connman, int64_t nTime)
{
    ServiceFlags nLocalNodeServices = pnode->GetLocalServices();
    uint64_t nonce = pnode->GetLocalNonce();
    int nNodeStartingHeight = pnode->GetMyStartingHeight();
    NodeId nodeid = pnode->GetId();
    CAddress addr = pnode->addr;

    CAddress addrYou = (addr.IsRoutable() && !IsProxy(addr) ? addr : CAddress(CService(), addr.nServices));
    CAddress addrMe = CAddress(CService(), nLocalNodeServices);

    const bool fRelayTxs = !pnode->IsBlockOnlyConn() && !GetBoolArg("-blocksonly", false);
    connman.PushMessage(pnode, CNetMsgMaker(INIT_PROTO_VERSION).Make(NetMsgType::VERSION, PROTOCOL_VERSION, (uint64_t)nLocalNodeServices, nTime, addrYou, addrMe,
            nonce, strSubVersion, nNodeStartingHeight, fRelayTxs));

    if (fLogIPs)
        LogPrint(BCLog::NET, "send version message: version %d, blocks=%d, us=%s, them=%s, peer=%d\n", PROTOCOL_VERSION, nNodeStartingHeight, addrMe.ToString(), addrYou.ToString(), nodeid);
    else
        LogPrint(BCLog::NET, "send version message: version %d, blocks=%d, us=%s, peer=%d\n", PROTOCOL_VERSION, nNodeStartingHeight, addrMe.ToString(), nodeid);
}

void InitializeNode(CNode *pnode, CConnman& connman) {
    CAddress addr = pnode->addr;
    std::string addrName = pnode->GetAddrName();
    NodeId nodeid = pnode->GetId();
    {
        LOCK(cs_main);
        mapNodeState.emplace_hint(mapNodeState.end(), std::piecewise_construct, std::forward_as_tuple(nodeid), std::forward_as_tuple(addr, std::move(addrName)));
    }
    if(!pnode->fInbound)
        PushNodeVersion(pnode, connman, GetTime());
}

void FinalizeNode(NodeId nodeid, bool& fUpdateConnectionTime)
{
    fUpdateConnectionTime = false;
    LOCK(cs_main);
    CNodeState* state = State(nodeid);

    if (state->fSyncStarted)
        nSyncStarted--;

    if (state->nMisbehavior == 0 && state->fCurrentlyConnected) {
        fUpdateConnectionTime = true;
    }

    for (const QueuedBlock& entry : state->vBlocksInFlight)
        mapBlocksInFlight.erase(entry.hash);
    EraseOrphansFor(nodeid);
    EraseHeadersSyncStateLocked(nodeid);
    mapPeerDeferredOffers.erase(nodeid);
    mapPeerDeferredJoins.erase(nodeid);
    mapPeerDeferredCancels.erase(nodeid);
    {
        LOCK(cs_seen_prop);
        mapPeerKnownProposals.erase(nodeid);
    }
    {
        LOCK(cs_pos_coord_sigs);
        mapPeerKnownPoSCoordReqs.erase(nodeid);
    }
    {
        LOCK(cs_partiallyDownloadedBlocks);
        for (auto it = mapPartiallyDownloadedBlocks.begin(); it != mapPartiallyDownloadedBlocks.end(); ) {
            if (it->first.first == nodeid) {
                nPartialBlocksTotalBytes -= std::min(nPartialBlocksTotalBytes, it->second.nApproxBytes);
                it = mapPartiallyDownloadedBlocks.erase(it);
            } else {
                ++it;
            }
        }
    }
    {
        LOCK(cs_p2p_rate);
        mapPeerPoSCoordRate.erase(nodeid);
        mapPeerPoSCoordSigRate.erase(nodeid);
        mapPeerAdamSolRate.erase(nodeid);
        mapPeerAdamOrphanRate.erase(nodeid);
        mapPeerProposeBlockRate.erase(nodeid);
        for (auto it = mapPeerProposeReplyRate.begin(); it != mapPeerProposeReplyRate.end(); ) {
            if (it->first.first == nodeid) {
                it = mapPeerProposeReplyRate.erase(it);
            } else {
                ++it;
            }
        }
        mapPeerQuorumSigShareRate.erase(nodeid);
        mapPeerGetBlocksRate.erase(nodeid);
        mapPeerCmpctBlockRate.erase(nodeid);
        mapPeerGetBlockTxnRate.erase(nodeid);
        mapPeerShmnOfferRate.erase(nodeid);
        mapPeerShmnOfferTransientRate.erase(nodeid);
        mapPeerShmnJoinRate.erase(nodeid);
        mapPeerShmnJoinTransientRate.erase(nodeid);
        mapPeerShmnCancelRate.erase(nodeid);
    }
    for (auto itSrc = mapBlockSource.begin(); itSrc != mapBlockSource.end(); ) {
        if (itSrc->second == nodeid) {
            itSrc = mapBlockSource.erase(itSrc);
        } else {
            ++itSrc;
        }
    }
    nPreferredDownload -= state->fPreferredDownload;

    g_txreconciliation.ForgetPeer(nodeid);
    mapNodeState.erase(nodeid);
}

// Requires cs_main.
void MarkBlockAsReceived(const uint256& hash)
{
    std::map<uint256, std::pair<NodeId, std::list<QueuedBlock>::iterator> >::iterator itInFlight = mapBlocksInFlight.find(hash);
    if (itInFlight != mapBlocksInFlight.end()) {
        CNodeState* state = State(itInFlight->second.first);
        nQueuedValidatedHeaders -= itInFlight->second.second->fValidatedHeaders;
        state->vBlocksInFlight.erase(itInFlight->second.second);
        state->nBlocksInFlight--;
        state->nStallingSince = 0;
        mapBlocksInFlight.erase(itInFlight);
    }
}

// Requires cs_main.
void MarkBlockAsInFlight(NodeId nodeid, const uint256& hash, CBlockIndex* pindex = NULL)
{
    CNodeState* state = State(nodeid);
    assert(state != NULL);

    // Make sure it's not listed somewhere already.
    MarkBlockAsReceived(hash);

    QueuedBlock newentry = {hash, pindex, GetTimeMicros(), nQueuedValidatedHeaders, pindex != NULL};
    nQueuedValidatedHeaders += newentry.fValidatedHeaders;
    std::list<QueuedBlock>::iterator it = state->vBlocksInFlight.insert(state->vBlocksInFlight.end(), newentry);
    state->nBlocksInFlight++;
    mapBlocksInFlight[hash] = std::make_pair(nodeid, it);
}

/** Check whether the last unknown block a peer advertised is not yet known. */
void ProcessBlockAvailability(NodeId nodeid)
{
    CNodeState* state = State(nodeid);
    assert(state != NULL);

    if (!state->hashLastUnknownBlock.IsNull()) {
        BlockMap::iterator itOld = mapBlockIndex.find(state->hashLastUnknownBlock);
        if (itOld != mapBlockIndex.end() && itOld->second->nChainWork > 0) {
            if (state->pindexBestKnownBlock == NULL || itOld->second->nChainWork >= state->pindexBestKnownBlock->nChainWork)
                state->pindexBestKnownBlock = itOld->second;
            state->hashLastUnknownBlock.SetNull();
        }
    }
}

/** Update tracking information about which blocks a peer is assumed to have. */
void UpdateBlockAvailability(NodeId nodeid, const uint256& hash)
{
    CNodeState* state = State(nodeid);
    assert(state != NULL);

    ProcessBlockAvailability(nodeid);

    BlockMap::iterator it = mapBlockIndex.find(hash);
    if (it != mapBlockIndex.end() && it->second->nChainWork > 0) {
        // An actually better block was announced.
        if (state->pindexBestKnownBlock == NULL || it->second->nChainWork >= state->pindexBestKnownBlock->nChainWork)
            state->pindexBestKnownBlock = it->second;
    } else {
        // An unknown block was announced; just assume that the latest one is the best one.
        state->hashLastUnknownBlock = hash;
    }
}

/** Find the last common ancestor two blocks have.
 *  Both pa and pb must be non-NULL. */
CBlockIndex* LastCommonAncestor(CBlockIndex* pa, CBlockIndex* pb)
{
    if (pa->nHeight > pb->nHeight) {
        pa = pa->GetAncestor(pb->nHeight);
    } else if (pb->nHeight > pa->nHeight) {
        pb = pb->GetAncestor(pa->nHeight);
    }

    while (pa != pb && pa && pb) {
        pa = pa->pprev;
        pb = pb->pprev;
    }

    // Eventually all chain branches meet at the genesis block.
    assert(pa == pb);
    return pa;
}

/** Update pindexLastCommonBlock and add not-in-flight missing successors to vBlocks, until it has
 *  at most count entries. */
void FindNextBlocksToDownload(NodeId nodeid, unsigned int count, std::vector<CBlockIndex*>& vBlocks, NodeId& nodeStaller)
{
    if (count == 0)
        return;

    vBlocks.reserve(vBlocks.size() + count);
    CNodeState* state = State(nodeid);
    assert(state != NULL);

    // Make sure pindexBestKnownBlock is up to date, we'll need it.
    ProcessBlockAvailability(nodeid);

    if (state->pindexBestKnownBlock == NULL || state->pindexBestKnownBlock->nChainWork < chainActive.Tip()->nChainWork) {
        // This peer has nothing interesting.
        return;
    }

    if (state->pindexLastCommonBlock == NULL) {
        // Bootstrap quickly by guessing a parent of our best tip is the forking point.
        // Guessing wrong in either direction is not a problem.
        state->pindexLastCommonBlock = chainActive[std::min(state->pindexBestKnownBlock->nHeight, chainActive.Height())];
    }

    // If the peer reorganized, our previous pindexLastCommonBlock may not be an ancestor
    // of their current tip anymore. Go back enough to fix that.
    state->pindexLastCommonBlock = LastCommonAncestor(state->pindexLastCommonBlock, state->pindexBestKnownBlock);
    if (state->pindexLastCommonBlock == state->pindexBestKnownBlock)
        return;

    std::vector<CBlockIndex*> vToFetch;
    CBlockIndex* pindexWalk = state->pindexLastCommonBlock;
    // Never fetch further than the best block we know the peer has, or more than BLOCK_DOWNLOAD_WINDOW + 1 beyond the last
    // linked block we have in common with this peer. The +1 is so we can detect stalling, namely if we would be able to
    // download that next block if the window were 1 larger.
    int nWindowEnd = state->pindexLastCommonBlock->nHeight + BLOCK_DOWNLOAD_WINDOW;
    int nMaxHeight = std::min<int>(state->pindexBestKnownBlock->nHeight, nWindowEnd + 1);
    NodeId waitingfor = -1;
    while (pindexWalk->nHeight < nMaxHeight) {
        // Read up to 128 (or more, if more blocks than that are needed) successors of pindexWalk (towards
        // pindexBestKnownBlock) into vToFetch. We fetch 128, because CBlockIndex::GetAncestor may be as expensive
        // as iterating over ~100 CBlockIndex* entries anyway.
        int nToFetch = std::min(nMaxHeight - pindexWalk->nHeight, std::max<int>(count - vBlocks.size(), 128));
        vToFetch.resize(nToFetch);
        pindexWalk = state->pindexBestKnownBlock->GetAncestor(pindexWalk->nHeight + nToFetch);
        vToFetch[nToFetch - 1] = pindexWalk;
        for (unsigned int i = nToFetch - 1; i > 0; i--) {
            vToFetch[i - 1] = vToFetch[i]->pprev;
        }

        // Iterate over those blocks in vToFetch (in forward direction), adding the ones that
        // are not yet downloaded and not in flight to vBlocks. In the mean time, update
        // pindexLastCommonBlock as long as all ancestors are already downloaded.
        for (CBlockIndex* pindex : vToFetch) {
            if (!pindex->IsValid(BLOCK_VALID_TREE)) {
                // We consider the chain that this peer is on invalid.
                return;
            }
            if ((pindex->nStatus & BLOCK_HAVE_DATA) || chainActive.Contains(pindex)) {
                if (pindex->nChainTx)
                    state->pindexLastCommonBlock = pindex;
            } else if (mapBlocksInFlight.count(pindex->GetBlockHash()) == 0) {
                // BIP-159: Do not ask NODE_NETWORK_LIMITED-only peers for blocks outside their guaranteed 288-block window.
                if (!(state->nServices & NODE_NETWORK) && (state->nServices & NODE_NETWORK_LIMITED) &&
                    pindexBestHeader &&
                    pindex->nHeight < pindexBestHeader->nHeight - static_cast<int>(NODE_NETWORK_LIMITED_MIN_BLOCKS - 2)) {
                    return;
                }
                // The block is not already downloaded, and not yet in flight.
                if (pindex->nHeight > nWindowEnd) {
                    // We reached the end of the window.
                    if (vBlocks.size() == 0 && waitingfor != nodeid) {
                        // We aren't able to fetch anything, but we would be if the download window was one larger.
                        nodeStaller = waitingfor;
                    }
                    return;
                }
                vBlocks.push_back(pindex);
                if (vBlocks.size() == count) {
                    return;
                }
            } else if (waitingfor == -1) {
                // This is the first already-in-flight block.
                waitingfor = mapBlocksInFlight[pindex->GetBlockHash()].first;
            }
        }
    }
}

} // anon namespace

bool GetNodeStateStats(NodeId nodeid, CNodeStateStats& stats)
{
    LOCK(cs_main);
    CNodeState* state = State(nodeid);
    if (state == NULL)
        return false;
    stats.nMisbehavior = state->nMisbehavior;
    stats.nSyncHeight = state->pindexBestKnownBlock ? state->pindexBestKnownBlock->nHeight : -1;
    stats.nCommonHeight = state->pindexLastCommonBlock ? state->pindexLastCommonBlock->nHeight : -1;
    for (const QueuedBlock& queue : state->vBlocksInFlight) {
        if (queue.pindex)
            stats.vHeightInFlight.push_back(queue.pindex->nHeight);
    }
    return true;
}

void RegisterNodeSignals(CNodeSignals& nodeSignals)
{
    nodeSignals.ProcessMessages.connect(&ProcessMessages);
    nodeSignals.SendMessages.connect(&SendMessages);
    nodeSignals.InitializeNode.connect(&InitializeNode);
    nodeSignals.FinalizeNode.connect(&FinalizeNode);
}

void UnregisterNodeSignals(CNodeSignals& nodeSignals)
{
    nodeSignals.ProcessMessages.disconnect(&ProcessMessages);
    nodeSignals.SendMessages.disconnect(&SendMessages);
    nodeSignals.InitializeNode.disconnect(&InitializeNode);
    nodeSignals.FinalizeNode.disconnect(&FinalizeNode);
}


// Requires cs_main.
void Misbehaving(NodeId pnode, int howmuch) EXCLUSIVE_LOCKS_REQUIRED(cs_main)
{
    if (howmuch == 0)
        return;

    CNodeState* state = State(pnode);
    if (state == NULL)
        return;

    state->nMisbehavior += howmuch;
    int banscore = GetArg("-banscore", DEFAULT_BANSCORE_THRESHOLD);
    if (state->nMisbehavior >= banscore && state->nMisbehavior - howmuch < banscore) {
        LogPrintf("Misbehaving: %s (%d -> %d) BAN THRESHOLD EXCEEDED\n", state->name, state->nMisbehavior - howmuch, state->nMisbehavior);
        state->fShouldBan = true;
    } else
        LogPrintf("Misbehaving: %s (%d -> %d)\n", state->name, state->nMisbehavior - howmuch, state->nMisbehavior);
}


int nSyncStarted = 0;

void NotifyBlockReceivedFromPeer(const uint256& hash)
{
    MarkBlockAsReceived(hash);
}

void UpdatePeerBlockSourceAndTime(NodeId nodeId, const uint256& blockHash)
{
    if (mapBlockSource.size() >= 16384 && !mapBlockSource.count(blockHash)) {
        mapBlockSource.erase(mapBlockSource.begin());
    }
    mapBlockSource[blockHash] = nodeId;
    CNodeState* nodestate = State(nodeId);
    if (nodestate) nodestate->nLastSyncReqTime = GetTime();
}

bool CheckPeerBlockSpam(NodeId nodeId, int nHeight, CValidationState& state)
{
    CNodeState* nodestate = State(nodeId);
    if (nodestate == nullptr) return true;
    nodestate->nodeBlocks.onBlockReceived(nHeight);
    bool nodeStatus = nodestate->nodeBlocks.updateState(state, true);
    int nDoS = 0;
    if (state.IsInvalid(nDoS)) {
        if (nDoS > 0)
            Misbehaving(nodeId, nDoS);
        nodeStatus = false;
    }
    return nodeStatus;
}

void PenalizeInvalidBlockSource(const uint256& blockHash, unsigned char rejectCode, const std::string& rejectReason, int nDoS)
{
    std::map<uint256, NodeId>::iterator it = mapBlockSource.find(blockHash);
    if (it != mapBlockSource.end()) {
        if (State(it->second)) {
            CBlockReject reject = {rejectCode, rejectReason.substr(0, MAX_REJECT_MESSAGE_LENGTH), blockHash};
            State(it->second)->rejects.push_back(reject);
            if (nDoS > 0) {
                Misbehaving(it->second, nDoS);
            }
        }
        mapBlockSource.erase(it);
    }
}

void ErasePeerBlockSource(const uint256& blockHash)
{
    mapBlockSource.erase(blockHash);
}

void ClearNetProcessingState()
{
    mapBlockSource.clear();
    mapBlocksInFlight.clear();
    mapPeerDeferredOffers.clear();
    mapPeerDeferredJoins.clear();
    mapPeerDeferredCancels.clear();
    nQueuedValidatedHeaders = 0;
    nPreferredDownload = 0;
    mapNodeState.clear();
    mapHeadersSyncState.clear();
    nTotalPresyncBytes = 0;
    recentRejects.reset(nullptr);
    recentRejectsWtxid.reset(nullptr);
}

void ResetRecentRejects()
{
    recentRejects.reset(new CRollingBloomFilter(120000, 0.000001));
    recentRejectsWtxid.reset(new CRollingBloomFilter(120000, 0.000001));
}

bool static AlreadyHave(const CInv& inv) EXCLUSIVE_LOCKS_REQUIRED(cs_main)
{
    if (inv.type == MSG_TX || inv.type == MSG_WTX || (inv.type & MSG_TYPE_MASK) == MSG_TX) {
        assert(recentRejects);
        assert(recentRejectsWtxid);
        if (chainActive.Tip()->GetBlockHash() != hashRecentRejectsChainTip) {
            // If the chain tip has changed previously rejected transactions
            // might be now valid, e.g. due to a nLockTime'd tx becoming valid,
            // or a double-spend. Reset the rejects filters and give those
            // txs a second chance.
            hashRecentRejectsChainTip = chainActive.Tip()->GetBlockHash();
            recentRejects->reset();
            recentRejectsWtxid->reset();
        }
    }

    if (inv.type == MSG_WTX) {
        return recentRejectsWtxid->contains(inv.hash) ||
               mempool.exists_wtxid(inv.hash) ||
               g_txorphanage.HaveTx(inv.hash);
    }

    switch (inv.type & MSG_TYPE_MASK) {
    case MSG_TX: {
        return recentRejects->contains(inv.hash) ||
               mempool.exists(inv.hash) ||
               g_txorphanage.HaveTxFromTxid(inv.hash) ||
               pcoinsTip->HaveCoinInCache(COutPoint(inv.hash, 0)) || // Best effort: only try output 0 and 1
               pcoinsTip->HaveCoinInCache(COutPoint(inv.hash, 1));
    }

    case MSG_BLOCK: {
        auto mi = mapBlockIndex.find(inv.hash);
        return mi != mapBlockIndex.end() && mi->second &&
               ((mi->second->nStatus & (BLOCK_HAVE_DATA | BLOCK_FAILED_MASK)) ||
                ((fHavePruned || fAssumeUtxoLoaded) && chainActive.Contains(mi->second)));
    }

    case MSG_SHMN_OFFER:
        return sharedmn::g_sharedMNOffers.HaveOffer(inv.hash);

    case MSG_SHMN_JOIN:
        return sharedmn::g_sharedMNOffers.HaveJoinRequest(inv.hash);

    case MSG_SHMN_OFFER_CANCEL:
        return sharedmn::g_sharedMNOffers.HaveCancel(inv.hash);
    }
    // Don't know what it is, just say we already got one
    return true;
}

void RelaySharedMNOffer(const uint256& offerId, CConnman& connman, NodeId skipPeer)
{
    const CInv inv(MSG_SHMN_OFFER, offerId);
    connman.ForEachNode([&inv, skipPeer](CNode* pnode) {
        if (pnode->GetId() == skipPeer || pnode->fFeeler || pnode->IsBlockOnlyConn() ||
            !pnode->fSuccessfullyConnected || pnode->fPauseSend ||
            pnode->nVersion < SHMN_OFFER_PROTO_VERSION) {
            return;
        }
        pnode->PushInventory(inv);
    });
}

void RelaySharedMNJoinRequest(const uint256& joinId, CConnman& connman, NodeId skipPeer)
{
    const CInv inv(MSG_SHMN_JOIN, joinId);
    connman.ForEachNode([&inv, skipPeer](CNode* pnode) {
        if (pnode->GetId() == skipPeer || pnode->fFeeler || pnode->IsBlockOnlyConn() ||
            !pnode->fSuccessfullyConnected || pnode->fPauseSend ||
            pnode->nVersion < SHMN_JOIN_PROTO_VERSION) {
            return;
        }
        pnode->PushInventory(inv);
    });
}

void RelaySharedMNOfferCancel(const uint256& cancelId, CConnman& connman, NodeId skipPeer)
{
    const CInv inv(MSG_SHMN_OFFER_CANCEL, cancelId);
    connman.ForEachNode([&inv, skipPeer](CNode* pnode) {
        if (pnode->GetId() == skipPeer || pnode->fFeeler || pnode->IsBlockOnlyConn() ||
            !pnode->fSuccessfullyConnected || pnode->fPauseSend ||
            pnode->nVersion < SHMN_JOIN_PROTO_VERSION) {
            return;
        }
        pnode->PushInventory(inv);
    });
}

static void RelayTransaction(const CTransaction& tx, CConnman& connman)
{
    const uint256& txid = tx.GetHash();
    const uint256& wtxid = tx.GetWitnessHash();
    const int64_t nNowMicros = GetTimeMicros();
    size_t floodedOutboundErlay = 0;
    connman.ForEachNode([&](CNode* pnode)
    {
        if (pnode->IsBlockOnlyConn()) {
            return;
        }
        if (!pnode->m_txreconciliation.load()) {
            pnode->PushTxInventory(txid, wtxid);
            return;
        }
        if (pnode->HasInventoryKnown(wtxid) || pnode->HasInventoryKnown(txid)) {
            return;
        }
        if (!pnode->fInbound && !pnode->fFeeler && !pnode->fOneShot &&
            pnode->fRelayTxes && floodedOutboundErlay < erlay::ERLAY_FLOOD_OUTBOUND_TARGET) {
            ++floodedOutboundErlay;
            pnode->PushTxInventory(txid, wtxid);
            return;
        }
        const int64_t nEligibleUs = PoissonNextSend(
            nNowMicros,
            pnode->fInbound ? erlay::ERLAY_INBOUND_TRICKLE_AVG_SECS : erlay::ERLAY_OUTBOUND_TRICKLE_AVG_SECS);
        if (!g_txreconciliation.AddTxToReconcile(pnode->GetId(), wtxid, nEligibleUs)) {
            pnode->PushTxInventory(txid, wtxid);
        }
    });
}

static void RelayAddress(const CAddress& addr, bool fReachable, CConnman& connman)
{
    int nRelayNodes = fReachable ? 2 : 1; // limited relaying of addresses outside our network(s)

    // Relay to a limited number of other nodes
    // Use deterministic randomness to send to the same nodes for 24 hours
    // at a time so the addrKnowns of the chosen nodes prevent repeats
    uint64_t hashAddr = addr.GetHash();
    std::multimap<uint64_t, CNode*> mapMix;
    const CSipHasher hasher = connman.GetDeterministicRandomizer(RANDOMIZER_ID_ADDRESS_RELAY).Write(hashAddr << 32).Write((GetTime() + hashAddr) / (24*60*60));
    const bool fV1Compat = addr.IsAddrV1Compatible();

    auto sortfunc = [&mapMix, &hasher, fV1Compat](CNode* pnode) {
        if (!pnode->IsBlockOnlyConn() && pnode->nVersion >= CADDR_TIME_VERSION &&
            (fV1Compat || pnode->m_wants_addrv2.load())) {
            uint64_t hashKey = CSipHasher(hasher).Write(pnode->id).Finalize();
            mapMix.emplace(hashKey, pnode);
        }
    };

    auto pushfunc = [&addr, &mapMix, &nRelayNodes] {
        FastRandomContext insecure_rand;
        for (auto mi = mapMix.begin(); mi != mapMix.end() && nRelayNodes-- > 0; ++mi)
            mi->second->PushAddress(addr, insecure_rand);
    };

    connman.ForEachNodeThen(std::move(sortfunc), std::move(pushfunc));
}

void static ProcessGetData(CNode* pfrom, CConnman& connman, std::atomic<bool>& interruptMsgProc)
{
    AssertLockNotHeld(cs_main);

    std::deque<CInv>::iterator it = pfrom->vRecvGetData.begin();
    std::vector<CInv> vNotFound;
    CNetMsgMaker msgMaker(pfrom->GetSendVersion());
    LOCK(cs_main);

    while (it != pfrom->vRecvGetData.end()) {
        // Don't bother if send buffer is too full to respond anyway
        if (pfrom->fPauseSend)
            break;

        const CInv& inv = *it;
        {
            if (interruptMsgProc)
                return;
            it++;

            if (inv.type == MSG_BLOCK || inv.type == MSG_WITNESS_BLOCK || inv.type == MSG_FILTERED_BLOCK || inv.type == MSG_FILTERED_WITNESS_BLOCK || inv.type == MSG_CMPCT_BLOCK) {
                bool send = false;
                BlockMap::iterator mi = mapBlockIndex.find(inv.hash);
                if (mi != mapBlockIndex.end()) {
                    if (chainActive.Contains(mi->second)) {
                        send = true;
                    } else {
                        // To prevent fingerprinting attacks, only send blocks outside of the active
                        // chain if they are valid, and no more than a max reorg depth than the best header
                        // chain we know about.
                        send = mi->second->IsValid(BLOCK_VALID_SCRIPTS) && (pindexBestHeader != NULL) &&
                               (chainActive.Height() - mi->second->nHeight < GetArg("-maxreorg", DEFAULT_MAX_REORG_DEPTH));
                        if (!send) {
                            LogPrintf("ProcessGetData(): ignoring request from peer=%i for old block that isn't in the main chain\n", pfrom->GetId());
                        }
                    }
                }
                // Don't send not-validated or pruned blocks; report NOTFOUND if unavailable.
                if (send && (mi->second->nStatus & BLOCK_HAVE_DATA)) {
                    // Send block from disk
                    CBlock block;
                    if (!ReadBlockFromDisk(block, (*mi).second)) {
                        vNotFound.push_back(inv);
                    } else {
                        const int nSendFlags = (inv.type & MSG_WITNESS_FLAG) ? 0 : SERIALIZE_TRANSACTION_NO_WITNESS;
                        if (inv.type == MSG_BLOCK || inv.type == MSG_WITNESS_BLOCK)
                            connman.PushMessage(pfrom, msgMaker.Make(nSendFlags, NetMsgType::BLOCK, block));
                        else if (inv.type == MSG_CMPCT_BLOCK)
                        {
                            bool fUseWTXID = (pfrom->nCmpctBlockVersion == 2);
                            CBlockHeaderAndShortTxIDs cmpct(block, fUseWTXID);
                            connman.PushMessage(pfrom, msgMaker.Make(fUseWTXID ? 0 : SERIALIZE_TRANSACTION_NO_WITNESS, NetMsgType::CMPCTBLOCK, cmpct));
                        }
                        else // MSG_FILTERED_BLOCK / MSG_FILTERED_WITNESS_BLOCK
                        {
                            bool send = false;
                            CMerkleBlock merkleBlock;
                            {
                                LOCK(pfrom->cs_filter);
                                if (pfrom->pfilter) {
                                    send = true;
                                    merkleBlock = CMerkleBlock(block, *pfrom->pfilter);
                                }
                            }
                            if (send) {
                                connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::MERKLEBLOCK, merkleBlock));
                                typedef std::pair<unsigned int, uint256> PairType;
                                for (PairType& pair : merkleBlock.vMatchedTxn)
                                    connman.PushMessage(pfrom, msgMaker.Make(nSendFlags, NetMsgType::TX, block.vtx[pair.first]));
                            }
                        }

                        // Trigger them to send a getblocks request for the next batch of inventory
                        if (inv.hash == pfrom->hashContinue) {
                            std::vector<CInv> vInv;
                            vInv.push_back(CInv(MSG_BLOCK, chainActive.Tip()->GetBlockHash()));
                            connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::INV, vInv));
                            pfrom->hashContinue.SetNull();
                        }
                    }
                } else {
                    vNotFound.push_back(inv);
                }
            } else if (inv.IsKnownType()) {
                // Block-relay-only peers must never be served non-block inventory items
                bool pushed = false;
                if (!pfrom->IsBlockOnlyConn()) {
                    if (inv.type == MSG_TX || inv.type == MSG_WITNESS_TX || inv.type == MSG_WTX) {
                        CTransaction tx;
                        const bool found = (inv.type == MSG_WTX)
                            ? mempool.lookup_wtxid(inv.hash, tx)
                            : mempool.lookup(inv.hash, tx);
                        if (found) {
                            const int nTxSendFlags = ((inv.type & MSG_WITNESS_FLAG) || inv.type == MSG_WTX) ? 0 : SERIALIZE_TRANSACTION_NO_WITNESS;
                            connman.PushMessage(pfrom, msgMaker.Make(nTxSendFlags, NetMsgType::TX, tx));
                            pushed = true;
                        }
                    } else if (inv.type == MSG_SHMN_OFFER) {
                        if (pfrom->nVersion >= SHMN_OFFER_PROTO_VERSION && pcoinsTip) {
                            sharedmn::COfferEntry entry;
                            std::string strUnusedErr;
                            if (sharedmn::g_sharedMNOffers.GetOffer(inv.hash, entry) &&
                                entry.offer.nExpiresAt > GetAdjustedTime() &&
                                sharedmn::CheckOfferContextual(entry.offer, *pcoinsTip, std::max(0, chainActive.Height()), strUnusedErr)) {
                                connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::SHMNOFFER, entry.offer));
                                pfrom->AddInventoryKnown(inv);
                                pushed = true;
                            }
                        }
                    } else if (inv.type == MSG_SHMN_JOIN) {
                        if (pfrom->nVersion >= SHMN_JOIN_PROTO_VERSION && pcoinsTip) {
                            sharedmn::CJoinRequestEntry entry;
                            sharedmn::COfferEntry offerEntry;
                            std::string strUnusedErr;
                            if (sharedmn::g_sharedMNOffers.GetJoinRequest(inv.hash, entry) &&
                                entry.request.nExpiresAt > GetAdjustedTime() &&
                                sharedmn::g_sharedMNOffers.GetOffer(entry.request.offerId, offerEntry) &&
                                sharedmn::CheckJoinRequestContextual(entry.request, offerEntry.offer, *pcoinsTip, std::max(0, chainActive.Height()), strUnusedErr)) {
                                connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::SHMNJOIN, entry.request));
                                pfrom->AddInventoryKnown(inv);
                                pushed = true;
                            }
                        }
                    } else if (inv.type == MSG_SHMN_OFFER_CANCEL) {
                        if (pfrom->nVersion >= SHMN_JOIN_PROTO_VERSION) {
                            sharedmn::COfferCancelEntry entry;
                            if (sharedmn::g_sharedMNOffers.GetCancel(inv.hash, entry) &&
                                entry.nExpiresAt > GetAdjustedTime()) {
                                connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::SHMNOFFERCANCEL, entry.cancel));
                                pfrom->AddInventoryKnown(inv);
                                pushed = true;
                            }
                        }
                    }

                    if (!pushed && inv.type != MSG_SHMN_OFFER && inv.type != MSG_SHMN_JOIN && inv.type != MSG_SHMN_OFFER_CANCEL) {
                        const CInv lookupInv((inv.type == MSG_WITNESS_TX) ? MSG_TX : inv.type, inv.hash);
                        LOCK(cs_mapRelay);
                        std::map<CInv, CDataStream>::iterator mi = mapRelay.find(lookupInv);
                        if (mi != mapRelay.end()) {
                            if (inv.type == MSG_TX) {
                                CTransaction txRelay;
                                CDataStream ssCopy((*mi).second);
                                ssCopy >> txRelay;
                                connman.PushMessage(pfrom, msgMaker.Make(SERIALIZE_TRANSACTION_NO_WITNESS, NetMsgType::TX, txRelay));
                            } else {
                                connman.PushMessage(pfrom, msgMaker.Make(inv.GetCommand(), (*mi).second));
                            }
                            pushed = true;
                        }
                    }
                }

                if (!pushed) {
                    vNotFound.push_back(inv);
                }
            }

            if (inv.type == MSG_BLOCK || inv.type == MSG_WITNESS_BLOCK || inv.type == MSG_FILTERED_BLOCK || inv.type == MSG_FILTERED_WITNESS_BLOCK || inv.type == MSG_CMPCT_BLOCK)
                break;
        }
    }

    pfrom->vRecvGetData.erase(pfrom->vRecvGetData.begin(), it);

    if (!vNotFound.empty()) {
        // Let the peer know that we didn't find what it asked for, so it doesn't
        // have to wait around forever. Currently only SPV clients actually care
        // about this message: it's needed when they are recursively walking the
        // dependencies of relevant unconfirmed transactions. SPV clients want to
        // do that because they want to know about (and store and rebroadcast and
        // risk analyze) the dependencies of transactions relevant to them, without
        // having to download the entire memory pool.
        connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::NOTFOUND, vNotFound));
    }
}

static void HandleProcessedBlockResult(const char* strCommand, const CBlock& block, CValidationState& state, CNode* pfrom, CConnman& connman, CNetMsgMaker& msgMaker)
{
    const uint256 hashBlock = block.GetHash();
    const CInv inv(MSG_BLOCK, hashBlock);
    int nDoS = 0;
    if (state.IsInvalid(nDoS)) {
        if (state.GetRejectReason() != "time-too-new") {
            pfrom->AddInventoryKnown(inv);
        }
        if (state.GetRejectCode() < REJECT_INTERNAL) {
            connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::REJECT, std::string(strCommand), (unsigned char)state.GetRejectCode(),
                                           state.GetRejectReason().substr(0, MAX_REJECT_MESSAGE_LENGTH), inv.hash));
        }
        if (nDoS > 0) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), nDoS);
        }
    } else {
        pfrom->AddInventoryKnown(inv);
    }
}

bool ProcessHeadersMessage(CNode* pfrom, CDataStream& vRecv, CConnman& connman)
{
    CNetMsgMaker msgMaker(pfrom->GetSendVersion());
    std::vector<CBlockHeader> headers;

    // Bypass the normal CBlock deserialization, as we don't want to risk deserializing 2000 full blocks.
    unsigned int nCount = ReadCompactSize(vRecv);
    if (nCount > MAX_HEADERS_RESULTS) {
        LOCK(cs_main);
        Misbehaving(pfrom->GetId(), 20);
        return error("headers message size = %u", nCount);
    }
    headers.resize(nCount);
    for (unsigned int n = 0; n < nCount; n++) {
        vRecv >> headers[n];
        uint64_t nTxCount = ReadCompactSize(vRecv);
        if (nTxCount != 0) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return error("headers message non-zero tx count = %llu", (unsigned long long)nTxCount);
        }
    }

    if (nCount == 0) {
        // Nothing interesting. Stop asking this peer for more headers.
        return true;
    }

    {
        LOCK(cs_main);

        // HeadersSyncState low-work pre-sync protection: avoid polluting mapBlockIndex
        // with large low-work header chains before cumulative work reaches threshold.
        {
            const int64_t nPresyncNow = GetTime();
            EvictIdleHeadersSyncStatesLocked(nPresyncNow, pfrom->GetId());
            auto itSync = mapHeadersSyncState.find(pfrom->GetId());
            if (!headers.empty()) {
                const arith_uint256 nThresholdWork = chainActive.Tip() ? (UintToArith256(chainActive.Tip()->nChainWork) / 2) : arith_uint256(0);
                CBlockIndex* pindexPrevFirst = nullptr;
                auto miFirst = mapBlockIndex.find(headers[0].hashPrevBlock);
                if (miFirst != mapBlockIndex.end()) {
                    pindexPrevFirst = miFirst->second;
                }

                const bool fInPresync = (itSync != mapHeadersSyncState.end() && !itSync->second.vHeadersBuffer.empty());
                const bool fNeedPresync = fInPresync || (pindexPrevFirst != nullptr && nThresholdWork > 0 && UintToArith256(pindexPrevFirst->nChainWork) < nThresholdWork);

                if (fNeedPresync) {
                    HeadersSyncState& syncState = mapHeadersSyncState[pfrom->GetId()];
                    if (!fInPresync) {
                        syncState.nBaseWork = UintToArith256(pindexPrevFirst->nChainWork);
                        syncState.nAccumulatedWork = arith_uint256(0);
                        syncState.nPresyncBytes = 0;
                        syncState.nLastUpdateTime = nPresyncNow;
                        syncState.nLastHeight = pindexPrevFirst->nHeight;
                        syncState.nBaseBits = pindexPrevFirst->nBits;
                        syncState.nLastBits = pindexPrevFirst->nBits;
                    }
                    const size_t maxPresync = std::max<size_t>(16384, static_cast<size_t>(chainActive.Height()) + 2000);
                    static constexpr size_t MAX_PRESYNC_BYTES = 2 * 1024 * 1024;
                    static constexpr size_t MAX_GLOBAL_PRESYNC_BYTES = 32 * 1024 * 1024;
                    const arith_uint256 powLimit = UintToArith256(Params().GetConsensus().powLimit);
                    const Consensus::Params& presyncConsensus = Params().GetConsensus();
                    const arith_uint256 maxArith = ~arith_uint256(0);

                    for (const CBlockHeader& hdr : headers) {
                        if (!syncState.vHeadersBuffer.empty() && hdr.hashPrevBlock != syncState.hashLast) {
                            Misbehaving(pfrom->GetId(), 20);
                            EraseHeadersSyncStateLocked(pfrom->GetId());
                            return error("non-continuous presync headers sequence");
                        }
                        if (syncState.vHeadersBuffer.size() >= maxPresync) {
                            Misbehaving(pfrom->GetId(), 20);
                            EraseHeadersSyncStateLocked(pfrom->GetId());
                            return error("headers presync buffer exceeded without sufficient work");
                        }
                        const size_t hdrBytes = ::GetSerializeSize(hdr, SER_NETWORK, PROTOCOL_VERSION);
                        if (syncState.nPresyncBytes + hdrBytes > MAX_PRESYNC_BYTES) {
                            Misbehaving(pfrom->GetId(), 20);
                            EraseHeadersSyncStateLocked(pfrom->GetId());
                            return error("headers presync byte cap exceeded");
                        }
                        if (nTotalPresyncBytes + hdrBytes > MAX_GLOBAL_PRESYNC_BYTES) {
                            EvictIdleHeadersSyncStatesLocked(GetTime(), pfrom->GetId());
                        }
                        if (nTotalPresyncBytes + hdrBytes > MAX_GLOBAL_PRESYNC_BYTES) {
                            LogPrint(BCLog::NET, "Global headers presync byte cap reached (%u bytes), dropping presync buffer for peer=%d without penalty\n",
                                     static_cast<unsigned int>(nTotalPresyncBytes), pfrom->GetId());
                            EraseHeadersSyncStateLocked(pfrom->GetId());
                            return true;
                        }
                        const int nHdrHeight = syncState.nLastHeight + 1;
                        arith_uint256 bnTarget;
                        bool fNegative = false;
                        bool fOverflow = false;
                        bnTarget.SetCompact(hdr.nBits, &fNegative, &fOverflow);
                        CValidationState dummyHdrState;
                        const bool fIsAdamOrPoS = (hdr.nVersion >= 12) &&
                            (Params().IsRegTestNet() || presyncConsensus.NetworkUpgradeActive(nHdrHeight, Consensus::UPGRADE_MODELD));
                        if (fNegative || fOverflow || bnTarget == 0 || bnTarget > powLimit ||
                            !CheckBlockHeader(hdr, dummyHdrState, !fIsAdamOrPoS)) {
                            Misbehaving(pfrom->GetId(), 20);
                            EraseHeadersSyncStateLocked(pfrom->GetId());
                            return error("invalid presync header %s", hdr.GetHash().ToString());
                        }
                        if (fIsAdamOrPoS && !Params().IsRegTestNet() && IsAdamActive(nHdrHeight, presyncConsensus)) {
                            if (hdr.vAdamVRFProof.empty() || hdr.vAdamCoordinatorSig.empty()) {
                                Misbehaving(pfrom->GetId(), 20);
                                EraseHeadersSyncStateLocked(pfrom->GetId());
                                return error("missing ADAM proofs in presync header %s", hdr.GetHash().ToString());
                            }
                        }
                        syncState.nPresyncBytes += hdrBytes;
                        syncState.nLastUpdateTime = nPresyncNow;
                        nTotalPresyncBytes += hdrBytes;
                        syncState.vHeadersBuffer.push_back(hdr);
                        syncState.hashLast = hdr.GetHash();
                        CBlockIndex dummy;
                        dummy.nBits = hdr.nBits;
                        arith_uint256 hdrProof = UintToArith256(GetBlockProof(dummy));
                        if (fIsAdamOrPoS && syncState.nBaseBits != 0) {
                            // Anchor claimed per-header work gain during presync to the fork point's nBaseBits
                            // rather than ratcheting nLastBits per header.
                            CBlockIndex baseBitsIdx;
                            baseBitsIdx.nBits = syncState.nBaseBits;
                            const arith_uint256 baseProof = UintToArith256(GetBlockProof(baseBitsIdx));
                            const arith_uint256 maxStepProof = (baseProof > (maxArith >> 2)) ? maxArith : (baseProof * 4);
                            if (hdrProof > maxStepProof) {
                                hdrProof = maxStepProof;
                            }
                        }
                        syncState.nLastBits = hdr.nBits;
                        syncState.nLastHeight = nHdrHeight;
                        if (hdrProof > maxArith - syncState.nAccumulatedWork) {
                            syncState.nAccumulatedWork = maxArith;
                        } else {
                            syncState.nAccumulatedWork += hdrProof;
                        }
                    }
                    const arith_uint256 nTotalPresyncWork = (syncState.nBaseWork > maxArith - syncState.nAccumulatedWork)
                        ? maxArith
                        : (syncState.nBaseWork + syncState.nAccumulatedWork);
                    if (nTotalPresyncWork < nThresholdWork) {
                        if (nCount == MAX_HEADERS_RESULTS) {
                            CBlockLocator loc(std::vector<uint256>{syncState.hashLast});
                            connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::GETHEADERS, loc, UINT256_ZERO));
                        }
                        return true;
                    }
                    // Sufficient work reached: flush pre-synced headers into AcceptBlockHeader below and release state
                    headers.swap(syncState.vHeadersBuffer);
                    EraseHeadersSyncStateLocked(pfrom->GetId());
                }
            }
        }

        CBlockIndex* pindexLast = NULL;
        for (const CBlockHeader& header : headers) {
            CValidationState state;
            if (pindexLast != NULL && header.hashPrevBlock != pindexLast->GetBlockHash()) {
                Misbehaving(pfrom->GetId(), 20);
                return error("non-continuous headers sequence");
            }

            /*TODO: this has a CBlock cast on it so that it will compile. There should be a solution for this
             * before headers are reimplemented on mainnet
             */
            if (!AcceptBlockHeader((CBlock)header, state, &pindexLast)) {
                int nDoS;
                if (state.IsInvalid(nDoS)) {
                    if (nDoS > 0)
                        Misbehaving(pfrom->GetId(), nDoS);
                    std::string strError = "invalid header received " + header.GetHash().ToString();
                    return error(strError.c_str());
                }
            }
        }

        if (pindexLast)
            UpdateBlockAvailability(pfrom->GetId(), pindexLast->GetBlockHash());

        if (nCount == MAX_HEADERS_RESULTS && pindexLast) {
            // Headers message had its maximum size; the peer may have more headers.
            // TODO: optimize: if pindexLast is an ancestor of chainActive.Tip or pindexBestHeader, continue
            // from there instead.
            LogPrintf("more getheaders (%d) to end to peer=%d (startheight:%d)\n", pindexLast->nHeight, pfrom->id, pfrom->nStartingHeight);
            connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::GETHEADERS, chainActive.GetLocator(pindexLast), UINT256_ZERO));
        }

        CheckBlockIndex();
    }

    return true;
}

static bool ProcessAddrMessage(CNode* pfrom, CDataStream& vRecv, CConnman& connman, bool is_addrv2, const std::atomic<bool>& interruptMsgProc)
{
    if (is_addrv2) {
        vRecv.SetVersion(vRecv.GetVersion() | ADDRV2_FORMAT);
    }

    std::vector<CAddress> vAddr;
    vRecv >> vAddr;

    if (pfrom->IsBlockOnlyConn()) {
        LogPrint(BCLog::NET, "Ignoring %s message from block-relay-only peer=%d\n",
                 is_addrv2 ? NetMsgType::ADDRV2 : NetMsgType::ADDR, pfrom->id);
        return true;
    }

    // Don't want addr from older versions unless seeding
    if (!is_addrv2 && pfrom->nVersion < CADDR_TIME_VERSION && connman.GetAddressCount() > 1000)
        return true;
    if (vAddr.size() > 1000) {
        LOCK(cs_main);
        Misbehaving(pfrom->GetId(), 20);
        return error("message %s size() = %u", is_addrv2 ? "addrv2" : "addr", vAddr.size());
    }

    // Token-bucket rate limiting for ADDR/ADDRV2 messages (CVE-2021-3401 mitigation)
    const int64_t nAddrNow = GetTime();
    if (pfrom->nLastAddrTokenUpdate == 0) {
        pfrom->nLastAddrTokenUpdate = nAddrNow;
    } else if (nAddrNow > pfrom->nLastAddrTokenUpdate) {
        pfrom->nAddrTokenBucket = std::min(1000.0, pfrom->nAddrTokenBucket + 0.1 * (double)(nAddrNow - pfrom->nLastAddrTokenUpdate));
        pfrom->nLastAddrTokenUpdate = nAddrNow;
    }
    if (pfrom->nAddrTokenBucket < (double)vAddr.size() && !pfrom->fWhitelisted) {
        LogPrint(BCLog::NET, "%s rate limit exceeded from peer=%d (bucket=%.1f, count=%u)\n",
                 is_addrv2 ? "addrv2" : "addr", pfrom->id, pfrom->nAddrTokenBucket, vAddr.size());
        return true;
    }
    pfrom->nAddrTokenBucket = std::max(0.0, pfrom->nAddrTokenBucket - (double)vAddr.size());

    // Store the new addresses
    std::vector<CAddress> vAddrOk;
    int64_t nNow = GetAdjustedTime();
    int64_t nSince = nNow - 10 * 60;
    for (CAddress& addr : vAddr) {
        if (interruptMsgProc)
            return true;

        if (!addr.IsValid())
            continue;

        if (!(addr.nServices & (NODE_NETWORK | NODE_NETWORK_LIMITED)))
            continue;

        if (addr.nTime <= 100000000 || addr.nTime > nNow + 10 * 60)
            addr.nTime = nNow - 5 * 24 * 60 * 60;
        pfrom->AddAddressKnown(addr);
        bool fReachable = IsReachable(addr);
        if (addr.nTime > nSince && !pfrom->fGetAddr && vAddr.size() <= 10 && addr.IsRoutable()) {
            // Relay to a limited number of other nodes
            RelayAddress(addr, fReachable, connman);
        }
        // Do not store addresses outside our network
        if (fReachable)
            vAddrOk.push_back(addr);
    }
    connman.AddNewAddresses(vAddrOk, pfrom->addr, 2 * 60 * 60);
    if (vAddr.size() < 1000)
        pfrom->fGetAddr = false;
    if (pfrom->fOneShot)
        pfrom->fDisconnect = true;
    return true;
}

bool static ProcessMessage(CNode* pfrom, std::string strCommand, CDataStream& vRecv, int64_t nTimeReceived, CConnman& connman, std::atomic<bool>& interruptMsgProc)
{
    LogPrint(BCLog::NET, "received: %s (%u bytes) peer=%d\n", SanitizeString(strCommand), vRecv.size(), pfrom->id);
    if (mapArgs.count("-dropmessagestest") && GetRand(atoi(mapArgs["-dropmessagestest"])) == 0) {
        LogPrintf("dropmessagestest DROPPING RECV MESSAGE\n");
        return true;
    }

    if (strCommand == NetMsgType::VERSION) {
        // Each connection can only send one version message
        if (pfrom->nVersion != 0) {
            connman.PushMessage(pfrom, CNetMsgMaker(INIT_PROTO_VERSION).Make(NetMsgType::REJECT, strCommand, REJECT_DUPLICATE, std::string("Duplicate version message")));
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 1);
            return false;
        }

        int64_t nTime;
        CAddress addrMe;
        CAddress addrFrom;
        uint64_t nNonce = 1;
        uint64_t nServiceInt;
        ServiceFlags nServices;
        int nVersion;
        int nSendVersion;
        std::string strSubVer;
        std::string cleanSubVer;
        int nStartingHeight = -1;
        bool fRelay = true;
        vRecv >> nVersion >> nServiceInt >> nTime >> addrMe;
        nSendVersion = std::min(nVersion, PROTOCOL_VERSION);
        nServices = ServiceFlags(nServiceInt);
        if (!pfrom->fInbound) {
            connman.SetServices(pfrom->addr, nServices);
        }
        if (pfrom->nServicesExpected & ~nServices) {
            LogPrint(BCLog::NET, "peer=%d does not offer the expected services (%08x offered, %08x expected); disconnecting\n", pfrom->id, nServices, pfrom->nServicesExpected);
            connman.PushMessage(pfrom, CNetMsgMaker(INIT_PROTO_VERSION).Make(NetMsgType::REJECT, strCommand, REJECT_NONSTANDARD, strprintf("Expected to offer services %08x", pfrom->nServicesExpected)));
            pfrom->fDisconnect = true;
            return false;
        }

        if (pfrom->DisconnectOldProtocol(nVersion, ActiveProtocol(), strCommand))
            return false;

        if (nVersion == 10300)
            nVersion = 300;
        if (!vRecv.empty())
            vRecv >> addrFrom >> nNonce;
        if (!vRecv.empty()) {
            vRecv >> LIMITED_STRING(strSubVer, MAX_SUBVERSION_LENGTH);
            cleanSubVer = SanitizeString(strSubVer);
        }

        if (!vRecv.empty())
            vRecv >> nStartingHeight;
        if (!vRecv.empty())
            vRecv >> fRelay;

        // Disconnect if we connected to ourself
        if (pfrom->fInbound && !connman.CheckIncomingNonce(nNonce)) {
            LogPrintf("connected to self at %s, disconnecting\n", pfrom->addr.ToString());
            pfrom->fDisconnect = true;
            return true;
        }

        if (pfrom->fInbound && addrMe.IsRoutable()) {
            SeenLocal(addrMe);
        }

        // Be shy and don't send version until we hear
        if (pfrom->fInbound)
            PushNodeVersion(pfrom, connman, GetAdjustedTime());

        if (!pfrom->IsBlockOnlyConn()) {
            connman.PushMessage(pfrom, CNetMsgMaker(INIT_PROTO_VERSION).Make(NetMsgType::SENDADDRV2));
            if (!GetBoolArg("-blocksonly", false)) {
                connman.PushMessage(pfrom, CNetMsgMaker(INIT_PROTO_VERSION).Make(NetMsgType::WTXIDRELAY));
                if (fRelay && GetBoolArg("-txreconciliation", true) && !pfrom->fFeeler) {
                    const uint64_t localSalt = g_txreconciliation.PreRegisterPeer(pfrom->GetId());
                    connman.PushMessage(pfrom, CNetMsgMaker(INIT_PROTO_VERSION).Make(NetMsgType::SENDTXRCNCL, erlay::TXRECON_VERSION, localSalt));
                }
            }
        }

        connman.PushMessage(pfrom, CNetMsgMaker(INIT_PROTO_VERSION).Make(NetMsgType::VERACK));

        pfrom->nServices = nServices;
        pfrom->SetAddrLocal(addrMe);
        {
            LOCK(pfrom->cs_SubVer);
            pfrom->strSubVer = strSubVer;
            pfrom->cleanSubVer = cleanSubVer;
        }

        auto shortFromName = pfrom->cleanSubVer.substr(0, pfrom->cleanSubVer.find(':')).substr(0, pfrom->cleanSubVer.find(' '));
        auto shortName = CLIENT_NAME.substr(0, CLIENT_NAME.find(' '));

        for (auto & c: shortFromName) c = toupper(c);
        for (auto & c: shortName) c = toupper(c);

        shortFromName.erase(
            std::remove_if(
                shortFromName.begin(), 
                shortFromName.end(), 
                []( char const& c ) -> bool { return !std::isalnum(c); }), 
            shortFromName.end()
        );

        if (shortFromName.empty() || shortName.find(shortFromName) == std::string::npos) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 100);
            pfrom->fDisconnect = true;
            return error("Wrong user agent %s", pfrom->cleanSubVer);
        }

        pfrom->nStartingHeight = nStartingHeight;
        pfrom->fClient = !(nServices & (NODE_NETWORK | NODE_NETWORK_LIMITED));
        {
            LOCK(pfrom->cs_filter);
            pfrom->fRelayTxes = pfrom->IsBlockOnlyConn() ? false : fRelay; // set to true after we get the first filter* message
        }

        // Change version
        pfrom->SetSendVersion(nSendVersion);
        pfrom->nVersion = nVersion;

        {
            LOCK(cs_main);
            CNodeState* pstate = State(pfrom->GetId());
            if (pstate) {
                pstate->nServices = static_cast<ServiceFlags>(nServices);
                // Potentially mark this peer as a preferred download peer.
                UpdatePreferredDownload(pfrom, pstate);
            }
        }

        if (!pfrom->fInbound) {
            if (!pfrom->IsBlockOnlyConn()) {
                // Advertise our address
                if (fListen && !IsInitialBlockDownload()) {
                    CAddress addr = GetLocalAddress(&pfrom->addr, pfrom->GetLocalServices());
                    FastRandomContext insecure_rand;
                    if (addr.IsRoutable()) {
                        LogPrintf("ProcessMessages: advertising address %s\n", addr.ToString());
                        pfrom->PushAddress(addr, insecure_rand);
                    } else if (IsPeerAddrLocalGood(pfrom)) {
                        addr.SetIP(addrMe);
                        LogPrintf("ProcessMessages: advertising address %s\n", addr.ToString());
                        pfrom->PushAddress(addr, insecure_rand);
                    }
                }

                // Get recent addresses
                if (pfrom->fOneShot || pfrom->nVersion >= CADDR_TIME_VERSION || connman.GetAddressCount() < 1000) {
                    connman.PushMessage(pfrom, CNetMsgMaker(nSendVersion).Make(NetMsgType::GETADDR));
                    pfrom->fGetAddr = true;
                }
            }
            connman.MarkAddressGood(pfrom->addr);
        }

        std::string remoteAddr;
        if (fLogIPs)
            remoteAddr = ", peeraddr=" + pfrom->addr.ToString();

        LogPrintf("receive version message: %s: version %d, blocks=%d, us=%s, peer=%d%s\n",
            cleanSubVer, pfrom->nVersion,
            pfrom->nStartingHeight, addrMe.ToString(), pfrom->id,
            remoteAddr);

        int64_t nTimeOffset = nTime - GetTime();
        pfrom->nTimeOffset = nTimeOffset;
        const int nTimeSlotLength = Params().GetConsensus().nTimeSlotLength;
        if (abs64(nTimeOffset) < 16 * nTimeSlotLength) {
            AddTimeData(pfrom->addr, nTimeOffset, nTimeSlotLength);
        } else {
            LogPrintf("timeOffset (%d seconds) too large. Disconnecting node %s\n",
                nTimeOffset, pfrom->addr.ToString().c_str());
            pfrom->fDisconnect = true;
            CheckOffsetDisconnectedPeers(pfrom->addr);
        }

        // Feeler connections exist only to verify if address is online.
        if (pfrom->fFeeler) {
            assert(pfrom->fInbound == false);
            pfrom->fDisconnect = true;
        }

        return true;
    }


    else if (pfrom->nVersion == 0) {
        // Must have a version message before anything else
        LOCK(cs_main);
        Misbehaving(pfrom->GetId(), 1);
        return false;
    }

    // At this point, the outgoing message serialization version can't change.
    CNetMsgMaker msgMaker(pfrom->GetSendVersion());

    if (strCommand == NetMsgType::VERACK) {
        if (pfrom->fSuccessfullyConnected) {
            return true;
        }
        pfrom->SetRecvVersion(std::min(pfrom->nVersion.load(), PROTOCOL_VERSION));

        // Mark this node as currently connected, so we update its timestamp later.
        if (pfrom->fNetworkNode) {
            LOCK(cs_main);
            State(pfrom->GetId())->fCurrentlyConnected = true;
        }
        pfrom->fSuccessfullyConnected = true;

        if (GetBoolArg("-txreconciliation", true) &&
            !GetBoolArg("-blocksonly", false) &&
            !pfrom->IsBlockOnlyConn() &&
            !pfrom->fFeeler &&
            pfrom->fRelayTxes &&
            pfrom->m_wtxid_relay.load() &&
            pfrom->m_peer_sent_txrcncl.load() &&
            g_txreconciliation.RegisterPeer(
                pfrom->GetId(),
                pfrom->fInbound,
                pfrom->m_peer_recon_version.load(),
                pfrom->m_peer_recon_salt.load())) {
            pfrom->m_txreconciliation.store(true);
        } else {
            g_txreconciliation.ForgetPeer(pfrom->GetId());
        }

        // Sync cached current-tip ADAM solutions to newly connected peers so
        // reconnecting or restarting nodes receive solutions broadcast prior to VERACK.
        bool expectedAdamSolSync = false;
        if (!pfrom->fFeeler && !pfrom->IsBlockOnlyConn() && pfrom->GetSendVersion() >= MIN_PEER_PROTO_VERSION &&
            pfrom->fSentInitialAdamSolSync.compare_exchange_strong(expectedAdamSolSync, true)) {
            uint256 tipHash;
            bool fShouldSyncAdamSol = false;
            {
                LOCK(cs_main);
                const CBlockIndex* pindexTip = chainActive.Tip();
                if (pindexTip && !IsInitialBlockDownload() &&
                    IsAdamActive(pindexTip->nHeight + 1, Params().GetConsensus())) {
                    tipHash = pindexTip->GetBlockHash();
                    fShouldSyncAdamSol = true;
                }
            }
            if (fShouldSyncAdamSol) {
                for (const CAdamSolutionMsg& sol : CollectCachedAdamSolutionsForTip(tipHash)) {
                    connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::ADAMSOL, sol));
                }
            }
        }

        if (!pfrom->fFeeler && !pfrom->IsBlockOnlyConn() && pfrom->nVersion >= SHMN_OFFER_PROTO_VERSION && !GetBoolArg("-blocksonly", false)) {
            std::vector<sharedmn::COfferEntry> vOffers;
            std::vector<sharedmn::CJoinRequestEntry> vJoins;
            std::vector<sharedmn::COfferCancelEntry> vCancels;
            {
                LOCK(cs_main);
                if (pcoinsTip && !IsInitialBlockDownload()) {
                    sharedmn::g_sharedMNOffers.RemoveStale(*pcoinsTip, std::max(0, chainActive.Height()), GetAdjustedTime());
                    vOffers = sharedmn::g_sharedMNOffers.GetOffers();
                    if (pfrom->nVersion >= SHMN_JOIN_PROTO_VERSION) {
                        vJoins = sharedmn::g_sharedMNOffers.GetJoinRequests();
                        vCancels = sharedmn::g_sharedMNOffers.GetCancels();
                    }
                }
            }
            for (const sharedmn::COfferEntry& entry : vOffers) {
                pfrom->PushInventory(CInv(MSG_SHMN_OFFER, entry.offer.GetId()));
            }
            for (const sharedmn::COfferCancelEntry& entry : vCancels) {
                pfrom->PushInventory(CInv(MSG_SHMN_OFFER_CANCEL, entry.cancel.GetId()));
            }
            for (const sharedmn::CJoinRequestEntry& entry : vJoins) {
                pfrom->PushInventory(CInv(MSG_SHMN_JOIN, entry.request.GetId()));
            }
        }
    }


    else if (strCommand == NetMsgType::SENDADDRV2) {
        if (pfrom->fSuccessfullyConnected) {
            LogPrint(BCLog::NET, "Ignoring sendaddrv2 received after verack from peer=%d\n", pfrom->id);
            return true;
        }
        pfrom->m_wants_addrv2 = true;
        return true;
    }

    else if (strCommand == NetMsgType::WTXIDRELAY) {
        if (pfrom->fSuccessfullyConnected) {
            LogPrint(BCLog::NET, "Disconnecting peer=%d for sending wtxidrelay after verack\n", pfrom->id);
            pfrom->fDisconnect = true;
            return true;
        }
        pfrom->m_wtxid_relay = true;
        return true;
    }

    else if (strCommand == NetMsgType::SENDTXRCNCL) {
        if (pfrom->fSuccessfullyConnected) {
            LogPrint(BCLog::NET, "Disconnecting peer=%d for sending sendtxrcncl after verack\n", pfrom->id);
            pfrom->fDisconnect = true;
            return true;
        }
        uint32_t reconVersion = 0;
        uint64_t remoteSalt = 0;
        vRecv >> reconVersion >> remoteSalt;
        if (reconVersion < 1 || pfrom->m_peer_sent_txrcncl.load()) {
            LogPrint(BCLog::NET, "Ignoring invalid/duplicate sendtxrcncl (ver=%u) from peer=%d\n", reconVersion, pfrom->id);
            return true;
        }
        pfrom->m_peer_recon_version.store(reconVersion);
        pfrom->m_peer_recon_salt.store(remoteSalt);
        pfrom->m_peer_sent_txrcncl.store(true);
        return true;
    }

    else if (strCommand == NetMsgType::REQRECON) {
        if (!pfrom->fSuccessfullyConnected || !pfrom->m_txreconciliation.load()) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }
        uint16_t setSize = 0;
        uint16_t qCoeff = 0;
        vRecv >> setSize >> qCoeff;
        std::vector<unsigned char> sketchBytes;
        std::vector<uint256> vFloodFallback;
        const erlay::ReconResult res = g_txreconciliation.RespondToReqRecon(
            pfrom->GetId(), setSize, qCoeff, sketchBytes, vFloodFallback);
        if (res == erlay::ReconResult::RATE_LIMITED) {
            return true;
        }
        if (res == erlay::ReconResult::PROTOCOL_ERROR) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }
        if (res == erlay::ReconResult::FLOOD_FALLBACK) {
            for (const uint256& wtxid : vFloodFallback) {
                pfrom->PushInventory(CInv(MSG_WTX, wtxid));
            }
            connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::SKETCH, std::vector<unsigned char>{}));
            return true;
        }
        connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::SKETCH, sketchBytes));
        return true;
    }

    else if (strCommand == NetMsgType::REQSKETCHEXT) {
        if (!pfrom->fSuccessfullyConnected || !pfrom->m_txreconciliation.load()) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }
        std::vector<unsigned char> sketchBytes;
        std::vector<uint256> vFloodFallback;
        const erlay::ReconResult res = g_txreconciliation.RespondToReqSketchExt(
            pfrom->GetId(), sketchBytes, vFloodFallback);
        if (res == erlay::ReconResult::RATE_LIMITED) {
            return true;
        }
        if (res == erlay::ReconResult::PROTOCOL_ERROR) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }
        if (res == erlay::ReconResult::FLOOD_FALLBACK) {
            for (const uint256& wtxid : vFloodFallback) {
                pfrom->PushInventory(CInv(MSG_WTX, wtxid));
            }
            connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::SKETCH, std::vector<unsigned char>{}));
            return true;
        }
        connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::SKETCH, sketchBytes));
        return true;
    }

    else if (strCommand == NetMsgType::SKETCH) {
        if (!pfrom->fSuccessfullyConnected || !pfrom->m_txreconciliation.load()) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }
        const uint64_t nBytes = ReadCompactSize(vRecv);
        if (nBytes > erlay::MAX_ERLAY_SKETCH_CAPACITY * 4) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }
        std::vector<unsigned char> sketchBytes(static_cast<size_t>(nBytes));
        if (nBytes > 0) {
            vRecv.read(reinterpret_cast<char*>(sketchBytes.data()), static_cast<size_t>(nBytes));
        }
        std::vector<uint256> vMissingForRemote;
        std::vector<uint32_t> vAskShortIds;
        std::vector<uint256> vFloodFallback;
        const erlay::ReconResult res = g_txreconciliation.ProcessSketch(
            pfrom->GetId(), sketchBytes, vMissingForRemote, vAskShortIds, vFloodFallback);
        if (res == erlay::ReconResult::RATE_LIMITED) {
            return true;
        }
        if (res == erlay::ReconResult::PROTOCOL_ERROR) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }
        if (res == erlay::ReconResult::NEED_EXTENSION) {
            connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::REQSKETCHEXT));
            return true;
        }
        if (res == erlay::ReconResult::FLOOD_FALLBACK) {
            for (const uint256& wtxid : vFloodFallback) {
                pfrom->PushInventory(CInv(MSG_WTX, wtxid));
            }
            // Only notify responder if responder actually kept an open RESPONDING round (non-empty sketch).
            if (!sketchBytes.empty()) {
                std::vector<uint32_t> noIds;
                connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::RECONCILDIFF, false, noIds));
            }
            return true;
        }
        for (const uint256& wtxid : vMissingForRemote) {
            pfrom->PushInventory(CInv(MSG_WTX, wtxid));
        }
        connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::RECONCILDIFF, true, vAskShortIds));
        return true;
    }

    else if (strCommand == NetMsgType::RECONCILDIFF) {
        if (!pfrom->fSuccessfullyConnected || !pfrom->m_txreconciliation.load()) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }
        bool success = false;
        vRecv >> success;
        const uint64_t nAsk = ReadCompactSize(vRecv);
        if (nAsk > erlay::MAX_ERLAY_RECON_SET_SIZE) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }
        std::vector<uint32_t> askShortIds(static_cast<size_t>(nAsk));
        for (size_t i = 0; i < askShortIds.size(); ++i) {
            vRecv >> askShortIds[i];
        }
        std::vector<uint256> vWtxidsToAnnounce;
        const erlay::ReconResult res = g_txreconciliation.ProcessReconcilDiff(
            pfrom->GetId(), success, askShortIds, vWtxidsToAnnounce);
        if (res == erlay::ReconResult::RATE_LIMITED) {
            return true;
        }
        if (res == erlay::ReconResult::PROTOCOL_ERROR) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }
        for (const uint256& wtxid : vWtxidsToAnnounce) {
            pfrom->PushInventory(CInv(MSG_WTX, wtxid));
        }
        return true;
    }

    else if (strCommand == NetMsgType::ADDR) {
        return ProcessAddrMessage(pfrom, vRecv, connman, false, interruptMsgProc);
    }

    else if (strCommand == NetMsgType::ADDRV2) {
        return ProcessAddrMessage(pfrom, vRecv, connman, true, interruptMsgProc);
    }

    else if (strCommand == NetMsgType::GETCFILTERS) {
        uint8_t filter_type_u8;
        uint32_t start_height;
        uint256 stop_hash;
        vRecv >> filter_type_u8 >> start_height >> stop_hash;

        if (!(pfrom->GetLocalServices() & NODE_COMPACT_FILTERS)) {
            return true;
        }
        const BlockFilterType filter_type = static_cast<BlockFilterType>(filter_type_u8);
        BlockFilterIndex* filter_index = GetBlockFilterIndex(filter_type);
        if (!filter_index || !filter_index->IsSynced()) {
            return true;
        }
        if (!AllowCFilterRequest(pfrom)) {
            return true;
        }

        int start = 0;
        int count = 0;
        std::vector<uint256> block_hashes;
        {
            LOCK(cs_main);
            BlockMap::iterator mi = mapBlockIndex.find(stop_hash);
            const CBlockIndex* stop_index = (mi != mapBlockIndex.end()) ? mi->second : nullptr;
            if (!stop_index || !chainActive.Contains(stop_index)) {
                return true;
            }
            if (start_height > static_cast<uint32_t>(stop_index->nHeight) ||
                static_cast<uint32_t>(stop_index->nHeight) - start_height >= 1000) {
                Misbehaving(pfrom->GetId(), 20);
                return error("getcfilters range invalid from peer=%d (start=%u, stop=%d)",
                             pfrom->id, start_height, stop_index->nHeight);
            }
            start = static_cast<int>(start_height);
            count = stop_index->nHeight - start + 1;
            block_hashes.resize(static_cast<size_t>(count));
            const CBlockIndex* pwalk = stop_index;
            for (int i = count - 1; i >= 0; --i) {
                if (!pwalk) {
                    return true;
                }
                block_hashes[static_cast<size_t>(i)] = pwalk->GetBlockHash();
                pwalk = pwalk->pprev;
            }
        }

        for (int i = 0; i < count; ++i) {
            if (pfrom->fPauseSend || interruptMsgProc) {
                break;
            }
            BlockFilter filter;
            if (!filter_index->LookupFilterByHash(block_hashes[static_cast<size_t>(i)], start + i, filter)) {
                break;
            }
            connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::CFILTER, filter));
        }
        return true;
    }

    else if (strCommand == NetMsgType::GETCFHEADERS) {
        uint8_t filter_type_u8;
        uint32_t start_height;
        uint256 stop_hash;
        vRecv >> filter_type_u8 >> start_height >> stop_hash;

        if (!(pfrom->GetLocalServices() & NODE_COMPACT_FILTERS)) {
            return true;
        }
        const BlockFilterType filter_type = static_cast<BlockFilterType>(filter_type_u8);
        BlockFilterIndex* filter_index = GetBlockFilterIndex(filter_type);
        if (!filter_index || !filter_index->IsSynced()) {
            return true;
        }
        if (!AllowCFilterRequest(pfrom)) {
            return true;
        }

        int start = 0;
        int count = 0;
        bool has_prev = false;
        uint256 prev_block_hash;
        std::vector<uint256> block_hashes;
        {
            LOCK(cs_main);
            BlockMap::iterator mi = mapBlockIndex.find(stop_hash);
            const CBlockIndex* stop_index = (mi != mapBlockIndex.end()) ? mi->second : nullptr;
            if (!stop_index || !chainActive.Contains(stop_index)) {
                return true;
            }
            if (start_height > static_cast<uint32_t>(stop_index->nHeight) ||
                static_cast<uint32_t>(stop_index->nHeight) - start_height >= 2000) {
                Misbehaving(pfrom->GetId(), 20);
                return error("getcfheaders range invalid from peer=%d (start=%u, stop=%d)",
                             pfrom->id, start_height, stop_index->nHeight);
            }
            start = static_cast<int>(start_height);
            count = stop_index->nHeight - start + 1;
            has_prev = (start > 0);
            if (has_prev) {
                const CBlockIndex* prev_index = stop_index->GetAncestor(start - 1);
                if (!prev_index) {
                    return true;
                }
                prev_block_hash = prev_index->GetBlockHash();
            }
            block_hashes.resize(static_cast<size_t>(count));
            const CBlockIndex* pwalk = stop_index;
            for (int i = count - 1; i >= 0; --i) {
                if (!pwalk) {
                    return true;
                }
                block_hashes[static_cast<size_t>(i)] = pwalk->GetBlockHash();
                pwalk = pwalk->pprev;
            }
        }

        uint256 prev_header;
        if (has_prev && !filter_index->LookupFilterHeaderByHash(prev_block_hash, start - 1, prev_header)) {
            return true;
        }
        std::vector<uint256> filter_hashes(static_cast<size_t>(count));
        for (int i = 0; i < count; ++i) {
            if (interruptMsgProc ||
                !filter_index->LookupFilterHashByHash(block_hashes[static_cast<size_t>(i)], start + i, filter_hashes[static_cast<size_t>(i)])) {
                return true;
            }
        }

        connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::CFHEADERS, filter_type_u8, stop_hash, prev_header, filter_hashes));
        return true;
    }

    else if (strCommand == NetMsgType::GETCFCHECKPT) {
        uint8_t filter_type_u8;
        uint256 stop_hash;
        vRecv >> filter_type_u8 >> stop_hash;

        if (!(pfrom->GetLocalServices() & NODE_COMPACT_FILTERS)) {
            return true;
        }
        const BlockFilterType filter_type = static_cast<BlockFilterType>(filter_type_u8);
        BlockFilterIndex* filter_index = GetBlockFilterIndex(filter_type);
        if (!filter_index || !filter_index->IsSynced()) {
            return true;
        }
        if (!AllowCFilterRequest(pfrom)) {
            return true;
        }

        static constexpr int CFCHECKPT_INTERVAL = 1000;
        std::vector<std::pair<int, uint256>> checkpoint_blocks;
        {
            LOCK(cs_main);
            BlockMap::iterator mi = mapBlockIndex.find(stop_hash);
            const CBlockIndex* stop_index = (mi != mapBlockIndex.end()) ? mi->second : nullptr;
            if (!stop_index || !chainActive.Contains(stop_index)) {
                return true;
            }
            checkpoint_blocks.reserve(stop_index->nHeight / CFCHECKPT_INTERVAL);
            for (int h = CFCHECKPT_INTERVAL; h <= stop_index->nHeight; h += CFCHECKPT_INTERVAL) {
                const CBlockIndex* pcp = chainActive[h];
                if (!pcp) {
                    return true;
                }
                checkpoint_blocks.emplace_back(h, pcp->GetBlockHash());
            }
        }

        std::vector<uint256> headers;
        headers.reserve(checkpoint_blocks.size());
        for (const auto& cp : checkpoint_blocks) {
            if (interruptMsgProc) {
                return true;
            }
            uint256 header;
            if (!filter_index->LookupFilterHeaderByHash(cp.second, cp.first, header)) {
                return true;
            }
            headers.push_back(header);
        }

        connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::CFCHECKPT, filter_type_u8, stop_hash, headers));
        return true;
    }

    else if (strCommand == NetMsgType::CFILTER ||
             strCommand == NetMsgType::CFHEADERS ||
             strCommand == NetMsgType::CFCHECKPT) {
        // Consume unsolicited compact filter responses when received as a non-client peer.
        return true;
    }


    else if (strCommand == NetMsgType::INV) {
        std::vector<CInv> vInv;
        vRecv >> vInv;
        if (vInv.size() > MAX_INV_SZ) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return error("message inv size() = %u", vInv.size());
        }

        LOCK(cs_main);

        std::vector<CInv> vToFetch;
        size_t nOfferAsked = 0;
        size_t nJoinAsked = 0;
        size_t nCancelAsked = 0;

        for (unsigned int nInv = 0; nInv < vInv.size(); nInv++) {
            const CInv& inv = vInv[nInv];

            if (interruptMsgProc)
                return true;

            pfrom->AddInventoryKnown(inv);

            bool fAlreadyHave = AlreadyHave(inv);
            LogPrint(BCLog::NET, "got inv: %s  %s peer=%d\n", inv.ToString(), fAlreadyHave ? "have" : "new", pfrom->id);

            bool fBlocksOnly = GetBoolArg("-blocksonly", false) || pfrom->IsBlockOnlyConn();
            const int baseType = (inv.type & MSG_TYPE_MASK);
            const bool fIsBlock = (baseType == MSG_BLOCK);
            if (pfrom->IsBlockOnlyConn() && !fIsBlock) {
                continue;
            }
            if (baseType == MSG_SHMN_OFFER) {
                if (inv.type != MSG_SHMN_OFFER || pfrom->nVersion < SHMN_OFFER_PROTO_VERSION || fBlocksOnly) {
                    continue;
                }
                if (nOfferAsked >= sharedmn::MAX_OFFERS_IN_POOL) {
                    continue;
                }
            }
            if (baseType == MSG_SHMN_JOIN) {
                if (inv.type != MSG_SHMN_JOIN || pfrom->nVersion < SHMN_JOIN_PROTO_VERSION || fBlocksOnly) {
                    continue;
                }
                if (nJoinAsked >= sharedmn::MAX_JOINS_IN_POOL) {
                    continue;
                }
            }
            if (baseType == MSG_SHMN_OFFER_CANCEL) {
                if (inv.type != MSG_SHMN_OFFER_CANCEL || pfrom->nVersion < SHMN_JOIN_PROTO_VERSION || fBlocksOnly) {
                    continue;
                }
                if (nCancelAsked >= sharedmn::MAX_CANCELS_IN_POOL) {
                    continue;
                }
            }
            if (fBlocksOnly && (baseType == MSG_TX || inv.type == MSG_WTX)) {
                continue;
            }
            if (inv.type == MSG_WTX) {
                if (!pfrom->m_wtxid_relay.load()) {
                    continue;
                }
                if (pfrom->m_txreconciliation.load()) {
                    g_txreconciliation.RemoveTxFromReconcile(pfrom->GetId(), inv.hash);
                }
            }
            if (!fAlreadyHave && !fImporting && !fReindex && !fIsBlock) {
                if (inv.type == MSG_SHMN_OFFER) {
                    if (chainActive.Height() < pfrom->nStartingHeight || IsInitialBlockDownload()) {
                        auto& q = mapPeerDeferredOffers[pfrom->GetId()];
                        if (q.size() < sharedmn::MAX_OFFERS_IN_POOL &&
                            std::find(q.begin(), q.end(), inv.hash) == q.end()) {
                            q.push_back(inv.hash);
                        }
                        continue;
                    }
                    ++nOfferAsked;
                } else if (inv.type == MSG_SHMN_JOIN) {
                    if (chainActive.Height() < pfrom->nStartingHeight || IsInitialBlockDownload()) {
                        auto& q = mapPeerDeferredJoins[pfrom->GetId()];
                        if (q.size() < sharedmn::MAX_JOINS_IN_POOL &&
                            std::find(q.begin(), q.end(), inv.hash) == q.end()) {
                            q.push_back(inv.hash);
                        }
                        continue;
                    }
                    ++nJoinAsked;
                } else if (inv.type == MSG_SHMN_OFFER_CANCEL) {
                    if (chainActive.Height() < pfrom->nStartingHeight || IsInitialBlockDownload()) {
                        auto& q = mapPeerDeferredCancels[pfrom->GetId()];
                        if (q.size() < sharedmn::MAX_CANCELS_IN_POOL &&
                            std::find(q.begin(), q.end(), inv.hash) == q.end()) {
                            q.push_back(inv.hash);
                        }
                        continue;
                    }
                    ++nCancelAsked;
                }
                pfrom->AskFor(CInv(inv.type == MSG_WTX ? MSG_WTX : (inv.type & MSG_TYPE_MASK), inv.hash));
            }


            if (fIsBlock) {
                UpdateBlockAvailability(pfrom->GetId(), inv.hash);
                if (!fAlreadyHave && !fImporting && !fReindex && !mapBlocksInFlight.count(inv.hash) &&
                    vToFetch.size() < MAX_BLOCKS_IN_TRANSIT_PER_PEER) {
                    // Add this to the list of blocks to request (bounded per INV message)
                    vToFetch.push_back(CInv((pfrom->nServices & NODE_WITNESS) ? MSG_WITNESS_BLOCK : MSG_BLOCK, inv.hash));
                    LogPrint(BCLog::NET, "getblocks (%d) %s to peer=%d\n", pindexBestHeader ? pindexBestHeader->nHeight : -1, inv.hash.ToString(), pfrom->id);
                }
            }
        }

        if (!vToFetch.empty())
            connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::GETDATA, vToFetch));
    }


    else if (strCommand == NetMsgType::GETDATA) {
        std::vector<CInv> vInv;
        vRecv >> vInv;
        if (vInv.size() > MAX_INV_SZ) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return error("message getdata size() = %u", vInv.size());
        }

        if (vInv.size() != 1)
            LogPrint(BCLog::NET, "received getdata (%u invsz) peer=%d\n", vInv.size(), pfrom->id);

        if (vInv.size() > 0)
            LogPrint(BCLog::NET, "received getdata for: %s peer=%d\n", vInv[0].ToString(), pfrom->id);

        if (pfrom->vRecvGetData.size() + vInv.size() > MAX_INV_SZ) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return error("message getdata queue overflow (%u + %u)", pfrom->vRecvGetData.size(), vInv.size());
        }
        pfrom->vRecvGetData.insert(pfrom->vRecvGetData.end(), vInv.begin(), vInv.end());
        ProcessGetData(pfrom, connman, interruptMsgProc);
    }


    else if (strCommand == NetMsgType::GETHEADERS) {
        CBlockLocator locator;
        uint256 hashStop;
        vRecv >> locator >> hashStop;

        if (locator.vHave.size() > MAX_LOCATOR_SZ) {
            LogPrint(BCLog::NET, "getheaders locator size %lld > %d, disconnect peer=%d\n", locator.vHave.size(), MAX_LOCATOR_SZ, pfrom->GetId());
            pfrom->fDisconnect = true;
            return true;
        }

        if (!pfrom->fWhitelisted) {
            LOCK(cs_p2p_rate);
            if (!CheckPeerTokenBucketLocked(mapPeerGetBlocksRate, pfrom->GetId(), GetTimeMillis(), 64.0, 8.0)) {
                return true;
            }
        }
        if (pfrom->fPauseSend) {
            return true;
        }

        std::vector<CBlock> vHeaders;
        {
            LOCK(cs_main);
            CBlockIndex* pindex = nullptr;
            if (locator.IsNull()) {
                BlockMap::const_iterator mi = mapBlockIndex.find(hashStop);
                if (mi != mapBlockIndex.end() && chainActive.Contains(mi->second)) {
                    pindex = mi->second;
                }
            } else {
                pindex = FindForkInGlobalIndex(chainActive, locator);
                if (pindex) {
                    pindex = chainActive.Next(pindex);
                }
            }

            size_t nPayloadBytes = 8;
            static constexpr size_t MAX_HEADERS_MSG_PAYLOAD = MAX_PROTOCOL_MESSAGE_LENGTH - 4096;
            for (; pindex && vHeaders.size() < MAX_HEADERS_RESULTS; pindex = chainActive.Next(pindex)) {
                CBlock hdrBlk(pindex->GetBlockHeader());
                const size_t entrySize = ::GetSerializeSize(hdrBlk, SER_NETWORK, PROTOCOL_VERSION);
                if (!vHeaders.empty() && nPayloadBytes + entrySize > MAX_HEADERS_MSG_PAYLOAD) {
                    break;
                }
                nPayloadBytes += entrySize;
                vHeaders.push_back(std::move(hdrBlk));
                if (pindex->GetBlockHash() == hashStop) {
                    break;
                }
            }
        }
        LogPrint(BCLog::NET, "getheaders: sending %u headers to peer=%d\n", (unsigned int)vHeaders.size(), pfrom->id);
        connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::HEADERS, vHeaders));
    }


    else if (strCommand == NetMsgType::GETBLOCKS) {
        CBlockLocator locator;
        uint256 hashStop;
        vRecv >> locator >> hashStop;

        if (locator.vHave.size() > MAX_LOCATOR_SZ) {
            LogPrint(BCLog::NET, "getblocks locator size %lld > %d, disconnect peer=%d\n", locator.vHave.size(), MAX_LOCATOR_SZ, pfrom->GetId());
            pfrom->fDisconnect = true;
            return true;
        }

        if (!pfrom->fWhitelisted) {
            LOCK(cs_p2p_rate);
            if (!CheckPeerTokenBucketLocked(mapPeerGetBlocksRate, pfrom->GetId(), GetTimeMillis(), 64.0, 8.0)) {
                return true;
            }
        }
        if (pfrom->fPauseSend) {
            return true;
        }
        {
            LOCK(pfrom->cs_inventory);
            if (pfrom->vInventoryToSend.size() >= MAX_INV_SZ - 1024) {
                return true;
            }
        }

        LOCK(cs_main);

        // Find the last block the caller has in the main chain
        CBlockIndex* pindex = FindForkInGlobalIndex(chainActive, locator);

        // Send the rest of the chain
        if (pindex)
            pindex = chainActive.Next(pindex);
        int nLimit = 500;
        LogPrint(BCLog::NET, "getblocks %d to %s limit %d from peer=%d\n", (pindex ? pindex->nHeight : -1), hashStop.IsNull() ? "end" : hashStop.ToString(), nLimit, pfrom->id);
        for (; pindex; pindex = chainActive.Next(pindex)) {
            if (pfrom->fPauseSend) {
                break;
            }
            if (pindex->GetBlockHash() == hashStop) {
                LogPrint(BCLog::NET, "  getblocks stopping at %d %s\n", pindex->nHeight, pindex->GetBlockHash().ToString());
                break;
            }
            pfrom->PushInventory(CInv(MSG_BLOCK, pindex->GetBlockHash()));
            if (--nLimit <= 0) {
                // When this block is requested, we'll send an inv that'll make them
                // getblocks the next batch of inventory.
                LogPrint(BCLog::NET, "  getblocks stopping at limit %d %s\n", pindex->nHeight, pindex->GetBlockHash().ToString());
                pfrom->hashContinue = pindex->GetBlockHash();
                break;
            }
        }
    }


    else if (strCommand == NetMsgType::TX) {
        if (pfrom->IsBlockOnlyConn() || (GetBoolArg("-blocksonly", false) && !pfrom->fWhitelisted)) {
            return true;
        }
        CTransaction tx;

        //masternode signed transaction
        bool ignoreFees = false;

        vRecv >> tx;

        const uint256& txid = tx.GetHash();
        const uint256& wtxid = tx.GetWitnessHash();
        CInv inv(MSG_TX, txid);
        pfrom->AddInventoryKnown(inv);
        if (wtxid != txid) {
            pfrom->AddInventoryKnown(CInv(MSG_WTX, wtxid));
        }
        if (pfrom->m_txreconciliation.load()) {
            g_txreconciliation.RemoveTxFromReconcile(pfrom->GetId(), wtxid);
        }

        LOCK(cs_main);

        bool fMissingInputs = false;
        CValidationState state;

        mapAlreadyAskedFor.erase(inv);
        mapAlreadyAskedFor.erase(CInv(MSG_WTX, wtxid));

        if (AcceptToMemoryPool(mempool, state, tx, true, &fMissingInputs, false, ignoreFees)) {
            mempool.check(pcoinsTip);
            RelayTransaction(tx, connman);
            std::set<uint256> setWorkQueue;
            g_txorphanage.AddChildrenToWorkSet(tx, setWorkQueue);

            LogPrint(BCLog::MEMPOOL, "%s : peer=%d %s : accepted %s (poolsz %u txn, %u kB)\n",
                __func__, pfrom->id, pfrom->cleanSubVer, txid.ToString(),
                mempool.size(), mempool.DynamicMemoryUsage() / 1000);

            // Recursively process any orphan transactions that depended on this one
            std::set<NodeId> setMisbehaving;
            while (!setWorkQueue.empty()) {
                const uint256 orphanWtxid = *setWorkQueue.begin();
                setWorkQueue.erase(setWorkQueue.begin());

                CTransaction orphanTx;
                NodeId fromPeer = -1;
                if (!g_txorphanage.GetTx(orphanWtxid, orphanTx, fromPeer)) {
                    continue;
                }
                if (setMisbehaving.count(fromPeer)) {
                    continue;
                }

                bool fMissingInputs2 = false;
                // Use a dummy CValidationState so someone can't setup nodes to counter-DoS based on orphan
                // resolution (that is, feeding people an invalid transaction based on LegitTxX in order to get
                // anyone relaying LegitTxX banned)
                CValidationState stateDummy;
                if (AcceptToMemoryPool(mempool, stateDummy, orphanTx, true, &fMissingInputs2)) {
                    LogPrint(BCLog::MEMPOOL, "   accepted orphan tx %s\n", orphanTx.GetHash().ToString());
                    RelayTransaction(orphanTx, connman);
                    g_txorphanage.AddChildrenToWorkSet(orphanTx, setWorkQueue);
                    g_txorphanage.EraseTx(orphanWtxid);
                } else if (!fMissingInputs2) {
                    int nDos = 0;
                    if (stateDummy.IsInvalid(nDos) && nDos > 0) {
                        // Punish peer that gave us an invalid orphan tx
                        Misbehaving(fromPeer, nDos);
                        setMisbehaving.insert(fromPeer);
                        LogPrint(BCLog::MEMPOOL, "   invalid orphan tx %s\n", orphanTx.GetHash().ToString());
                    }
                    // Has inputs but not accepted to mempool
                    // Probably non-standard or insufficient fee/priority
                    LogPrint(BCLog::MEMPOOL, "   removed orphan tx %s\n", orphanTx.GetHash().ToString());
                    g_txorphanage.EraseTx(orphanWtxid);
                    assert(recentRejectsWtxid);
                    recentRejectsWtxid->insert(orphanWtxid);
                    if (!orphanTx.HasWitness()) {
                        assert(recentRejects);
                        recentRejects->insert(orphanTx.GetHash());
                    }
                }
                mempool.check(pcoinsTip);
            }
        } else if (fMissingInputs) {
            g_txorphanage.AddTx(tx, pfrom->GetId());

            if (!IsZeroCoinPoWTransaction(tx)) {
                std::set<uint256> missingParents;
                for (const CTxIn& txin : tx.vin) {
                    if (!mempool.exists(txin.prevout.hash) &&
                        (!pcoinsTip || !pcoinsTip->HaveCoin(txin.prevout))) {
                        missingParents.insert(txin.prevout.hash);
                    }
                }
                if (missingParents.size() == 1 && !g_txorphanage.HaveTxFromTxid(*missingParents.begin())) {
                    pfrom->AskFor(CInv(MSG_TX, *missingParents.begin()));
                }
            }

            // DoS prevention: do not allow orphanage to grow unbounded
            unsigned int nMaxOrphanTx = (unsigned int)std::max((int64_t)0, GetArg("-maxorphantx", DEFAULT_MAX_ORPHAN_TRANSACTIONS));
            unsigned int nEvicted = g_txorphanage.LimitOrphans(nMaxOrphanTx);
            if (nEvicted > 0)
                LogPrint(BCLog::MEMPOOL, "TxOrphanage overflow, removed %u tx\n", nEvicted);
        } else {
            // Opportunistic 1P1C package evaluation: if solo parent failed for low/zero fee or ephemeral dust,
            // pair it with a waiting orphan child and attempt atomic package acceptance.
            int nPreDoS = 0;
            const std::string& strRej = state.GetRejectReason();
            if (!mempool.exists(txid) && state.IsInvalid(nPreDoS) && nPreDoS == 0 &&
                (strRej == "insufficient fee" || strRej == "mempool min fee not met" ||
                 strRej == "zero-fee" || strRej == "dust")) {
                std::set<uint256> orphanWork;
                g_txorphanage.AddChildrenToWorkSet(tx, orphanWork);
                unsigned int nAttempts = 0;
                for (const uint256& orphanWtxid : orphanWork) {
                    if (nAttempts >= 4) {
                        break;
                    }
                    CTransaction orphanTx;
                    NodeId fromPeer = -1;
                    if (!g_txorphanage.GetTx(orphanWtxid, orphanTx, fromPeer)) {
                        continue;
                    }
                    const std::vector<CTransaction> pkg{tx, orphanTx};
                    if (!IsChildWithParents(pkg)) {
                        continue;
                    }
                    ++nAttempts;
                    PackageMempoolAcceptResult pkgRes;
                    std::vector<CTransaction> vAccepted;
                    if (AcceptPackage(mempool, pkg, pkgRes, false, CFeeRate(0), &vAccepted)) {
                        g_txorphanage.EraseTx(orphanWtxid);
                        for (const CTransaction& acceptedTx : vAccepted) {
                            RelayTransaction(acceptedTx, connman);
                        }
                        mempool.check(pcoinsTip);
                        FlushStateToDisk(state, FLUSH_STATE_PERIODIC);
                        return true;
                    }
                }
            }

            // AcceptToMemoryPool() returned false, possibly because the tx is
            // already in the mempool; if the tx isn't in the mempool that
            // means it was rejected and we shouldn't ask for it again.
            if (!mempool.exists(txid)) {
                assert(recentRejectsWtxid);
                recentRejectsWtxid->insert(wtxid);
                if (!tx.HasWitness()) {
                    assert(recentRejects);
                    recentRejects->insert(txid);
                }
            }
            if (pfrom->fWhitelisted) {
                // Always relay transactions received from whitelisted peers, even
                // if they were rejected from the mempool, allowing the node to
                // function as a gateway for nodes hidden behind it.
                //
                // FIXME: This includes invalid transactions, which means a
                // whitelisted peer could get us banned! We may want to change
                // that.
                RelayTransaction(tx, connman);
            }
        }

        int nDoS = 0;
        if (state.IsInvalid(nDoS)) {
            LogPrint(BCLog::MEMPOOLREJ, "%s from peer=%d %s was not accepted into the memory pool: %s\n", tx.GetHash().ToString(),
                pfrom->id, pfrom->cleanSubVer,
                FormatStateMessage(state));
            if (state.GetRejectCode() < REJECT_INTERNAL) // Never send AcceptToMemoryPool's internal codes over P2P
                connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::REJECT, strCommand, (unsigned char)state.GetRejectCode(),
                                               state.GetRejectReason().substr(0, MAX_REJECT_MESSAGE_LENGTH), inv.hash));
            if (nDoS > 0)
                Misbehaving(pfrom->GetId(), nDoS);
        }
        FlushStateToDisk(state, FLUSH_STATE_PERIODIC);
    }


    else if (strCommand == NetMsgType::HEADERS && Params().HeadersFirstSyncingActive() && !fImporting && !fReindex) // Ignore headers received while importing
    {
        return ProcessHeadersMessage(pfrom, vRecv, connman);
    }

    else if (strCommand == NetMsgType::BLOCK && !fImporting && !fReindex) // Ignore blocks received while importing
    {
        CBlock block;
        vRecv >> block;
        uint256 hashBlock = block.GetHash();
        CInv inv(MSG_BLOCK, hashBlock);
        LogPrint(BCLog::NET, "received block %s peer=%d\n", inv.hash.ToString(), pfrom->id);

        bool fHavePrev = false;
        bool fHaveBlock = false;
        CBlockLocator locator;
        {
            LOCK(cs_main);
            fHavePrev = (mapBlockIndex.count(block.hashPrevBlock) > 0);
            if (!fHavePrev) {
                locator = chainActive.GetLocator();
            } else {
                auto miBlock = mapBlockIndex.find(hashBlock);
                fHaveBlock = (miBlock != mapBlockIndex.end() && miBlock->second &&
                              ((miBlock->second->nStatus & (BLOCK_HAVE_DATA | BLOCK_FAILED_MASK)) ||
                               ((fHavePruned || fAssumeUtxoLoaded) && chainActive.Contains(miBlock->second))));
            }
        }

        //sometimes we will be sent their most recent block and its not the one we want, in that case tell where we are
        if (!fHavePrev) {
            if (pfrom->vBlockRequested.size() >= 64) {
                pfrom->vBlockRequested.erase(pfrom->vBlockRequested.begin());
            }
            if (find(pfrom->vBlockRequested.begin(), pfrom->vBlockRequested.end(), hashBlock) != pfrom->vBlockRequested.end()) {
                //we already asked for this block, so lets work backwards and ask for the previous block
                connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::GETBLOCKS, locator, block.hashPrevBlock));
                pfrom->vBlockRequested.push_back(block.hashPrevBlock);
            } else {
                //ask to sync to this block
                connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::GETBLOCKS, locator, hashBlock));
                pfrom->vBlockRequested.push_back(hashBlock);
            }
        } else {
            if (!fHaveBlock) {
                CValidationState state;
                ProcessNewBlock(state, pfrom, &block, nullptr, &connman);
                HandleProcessedBlockResult(NetMsgType::BLOCK, block, state, pfrom, connman, msgMaker);
                //disconnect this node if its old protocol version
                pfrom->DisconnectOldProtocol(pfrom->nVersion, ActiveProtocol(), strCommand);
            } else {
                pfrom->AddInventoryKnown(inv);
                LogPrint(BCLog::NET, "%s : Already processed block %s, skipping ProcessNewBlock()\n", __func__, block.GetHash().GetHex());
            }
        }
    }

    else if (strCommand == NetMsgType::FEEFILTER) {
        CAmount newFeeFilter = 0;
        vRecv >> newFeeFilter;
        if (pfrom->IsBlockOnlyConn()) {
            return true;
        }
        if (Params().GetConsensus().MoneyRange(newFeeFilter)) {
            pfrom->minFeeFilter = newFeeFilter;
            LogPrint(BCLog::NET, "received: feefilter of %s from peer=%d\n", CFeeRate(newFeeFilter).ToString(), pfrom->id);
        }
        return true;
    }

    else if (strCommand == NetMsgType::SENDCMPCT)
    {
        bool fHighBandwidth = false;
        uint64_t nVersion = 0;
        vRecv >> fHighBandwidth >> nVersion;
        if (nVersion == 1 || nVersion == 2) {
            if (pfrom->nCmpctBlockVersion == 0 || nVersion > pfrom->nCmpctBlockVersion) {
                pfrom->nCmpctBlockVersion = nVersion;
            }
            pfrom->fSupportsCompactBlocks = true;
            pfrom->fHighBandwidthCompactBlocks = fHighBandwidth;
            LogPrint(BCLog::CMPCTBLOCK, "sendcmpct: peer=%d, version=%llu, high_bandwidth=%d\n", pfrom->id, (unsigned long long)nVersion, fHighBandwidth);
        }
        return true;
    }

    else if (strCommand == NetMsgType::CMPCTBLOCK && !fImporting && !fReindex)
    {
        if (IsInitialBlockDownload()) {
            return true;
        }
        if (!pfrom->fWhitelisted) {
            LOCK(cs_p2p_rate);
            if (!CheckSlidingRateLimitLocked(mapPeerCmpctBlockRate, pfrom->GetId(), GetTime(), 10, 32)) {
                return true;
            }
        }

        CBlockHeaderAndShortTxIDs cmpct;
        vRecv >> cmpct;
        uint256 hashBlock = cmpct.header.GetHash();
        
        {
            CValidationState hdrState;
            if (!CheckBlockHeader(cmpct.header, hdrState, true)) {
                int nHdrDoS = 0;
                if (hdrState.IsInvalid(nHdrDoS) && nHdrDoS > 0) {
                    LOCK(cs_main);
                    Misbehaving(pfrom->GetId(), std::min(nHdrDoS, 20));
                }
                return error("cmpctblock: invalid block header %s: %s", hashBlock.ToString(), FormatStateMessage(hdrState));
            }
            bool fMissingParent = false;
            CBlockLocator missingParentLocator;
            {
                LOCK(cs_main);
                auto miBlock = mapBlockIndex.find(hashBlock);
                if (miBlock != mapBlockIndex.end() && miBlock->second &&
                    (miBlock->second->nStatus & (BLOCK_HAVE_DATA | BLOCK_FAILED_MASK))) {
                    // Already have block data or permanently failed block, ignore
                    return true;
                }

                auto miPrev = mapBlockIndex.find(cmpct.header.hashPrevBlock);
                if (miPrev == mapBlockIndex.end() || !miPrev->second) {
                    fMissingParent = true;
                    missingParentLocator = chainActive.GetLocator();
                } else if (!ContextualCheckBlockHeader(cmpct.header, hdrState, miPrev->second)) {
                    if (hdrState.GetRejectReason() == "time-too-new") {
                        return true;
                    }
                    int nHdrDoS = 0;
                    if (hdrState.IsInvalid(nHdrDoS) && nHdrDoS > 0) {
                        Misbehaving(pfrom->GetId(), nHdrDoS);
                    }
                    return error("cmpctblock: contextual header check failed %s: %s", hashBlock.ToString(), FormatStateMessage(hdrState));
                }
            }
            if (fMissingParent) {
                bool fAllowReq = pfrom->fWhitelisted;
                if (!fAllowReq) {
                    LOCK(cs_p2p_rate);
                    fAllowReq = CheckPeerTokenBucketLocked(mapPeerGetBlocksRate, pfrom->GetId(), GetTimeMillis(), 64.0, 8.0);
                }
                if (fAllowReq && !pfrom->fPauseSend) {
                    connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::GETHEADERS, missingParentLocator, UINT256_ZERO));
                }
                return true;
            }
        }

        const size_t totalTxCount = cmpct.prefilledtxn.size() + cmpct.shorttxids.size();
        if (totalTxCount == 0 || totalTxCount > std::numeric_limits<uint16_t>::max()) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 100);
            return error("cmpctblock: invalid transaction count (%u) in compact block", (unsigned int)totalTxCount);
        }

        CBlock block(cmpct.header);
        block.vtx.resize(totalTxCount);
        
        // Decode prefilled transactions
        uint32_t abs_index = 0;
        for (size_t i = 0; i < cmpct.prefilledtxn.size(); i++) {
            if (i == 0) {
                abs_index = cmpct.prefilledtxn[i].index;
            } else {
                abs_index += cmpct.prefilledtxn[i].index + 1;
            }
            if (abs_index >= block.vtx.size()) {
                LOCK(cs_main);
                Misbehaving(pfrom->GetId(), 100);
                return error("cmpctblock: invalid prefilled transaction index");
            }
            block.vtx[abs_index] = cmpct.prefilledtxn[i].tx;
        }
        
        // Map only mempool transactions whose short IDs are requested by this compact block
        std::map<uint64_t, CTransaction> mempool_shortids;
        std::set<uint64_t> collided_shortids;
        if (!cmpct.shorttxids.empty()) {
            std::unordered_set<uint64_t> neededShortIds(cmpct.shorttxids.begin(), cmpct.shorttxids.end());
            const bool fIncomingCmpctV2 =
                (pfrom->nCmpctBlockVersion == 2) ||
                (pfrom->fSentCmpct && ((pfrom->nServices & NODE_WITNESS) != 0));
            LOCK(mempool.cs);
            for (CTxMemPool::indexed_transaction_set::const_iterator mi = mempool.mapTx.begin(); mi != mempool.mapTx.end(); ++mi) {
                const CTransaction& tx = mi->GetTx();
                uint64_t sid = cmpct.GetShortID(fIncomingCmpctV2 ? tx.GetWitnessHash() : tx.GetHash());
                if (neededShortIds.count(sid) == 0) {
                    continue;
                }
                if (mempool_shortids.count(sid)) {
                    collided_shortids.insert(sid);
                } else {
                    mempool_shortids[sid] = tx;
                }
            }
        }
        
        // Match short IDs to mempool transactions
        std::vector<uint16_t> missing_indexes;
        uint32_t shorttxid_index = 0;
        for (size_t i = 0; i < block.vtx.size(); i++) {
            if (block.vtx[i].IsNull()) {
                if (shorttxid_index >= cmpct.shorttxids.size()) {
                    LOCK(cs_main);
                    Misbehaving(pfrom->GetId(), 100);
                    return error("cmpctblock: compact block size mismatch");
                }
                uint64_t sid = cmpct.shorttxids[shorttxid_index++];
                if (mempool_shortids.count(sid) && !collided_shortids.count(sid)) {
                    block.vtx[i] = mempool_shortids[sid];
                } else {
                    missing_indexes.push_back(i);
                }
            }
        }

        if (!missing_indexes.empty()) {
            size_t nEntryBytes = sizeof(PartiallyDownloadedBlock) +
                                 cmpct.vchBlockSig.size() +
                                 block.vtx.size() * sizeof(CTransaction) +
                                 missing_indexes.size() * sizeof(uint16_t);
            for (const CTransaction& ptx : block.vtx) {
                if (!ptx.IsNull()) {
                    nEntryBytes += ::GetSerializeSize(ptx, SER_NETWORK, PROTOCOL_VERSION);
                }
            }
            if (nEntryBytes > MAX_GLOBAL_PARTIAL_BYTES) {
                return true;
            }
            // Missing transactions, save bounded minimal state and send getblocktxn
            {
                LOCK(cs_partiallyDownloadedBlocks);
                const int64_t nNow = GetTime();
                EvictExpiredPartialBlocksLocked(nNow);
                auto key = std::make_pair(pfrom->GetId(), hashBlock);
                auto existingIt = mapPartiallyDownloadedBlocks.find(key);
                if (existingIt != mapPartiallyDownloadedBlocks.end()) {
                    ErasePartialBlockLocked(existingIt);
                }
                while (true) {
                    size_t peerCount = 0;
                    auto oldestPeerIt = mapPartiallyDownloadedBlocks.end();
                    for (auto it = mapPartiallyDownloadedBlocks.begin(); it != mapPartiallyDownloadedBlocks.end(); ++it) {
                        if (it->first.first == pfrom->GetId()) {
                            ++peerCount;
                            if (oldestPeerIt == mapPartiallyDownloadedBlocks.end() ||
                                it->second.nAddedTime < oldestPeerIt->second.nAddedTime) {
                                oldestPeerIt = it;
                            }
                        }
                    }
                    if (peerCount < MAX_PEER_PARTIAL_BLOCKS || oldestPeerIt == mapPartiallyDownloadedBlocks.end()) {
                        break;
                    }
                    ErasePartialBlockLocked(oldestPeerIt);
                }
                while (!mapPartiallyDownloadedBlocks.empty() &&
                       (mapPartiallyDownloadedBlocks.size() >= MAX_GLOBAL_PARTIAL_BLOCKS ||
                        nPartialBlocksTotalBytes + nEntryBytes > MAX_GLOBAL_PARTIAL_BYTES)) {
                    auto oldestGlobalIt = mapPartiallyDownloadedBlocks.begin();
                    for (auto it = mapPartiallyDownloadedBlocks.begin(); it != mapPartiallyDownloadedBlocks.end(); ++it) {
                        if (it->second.nAddedTime < oldestGlobalIt->second.nAddedTime) {
                            oldestGlobalIt = it;
                        }
                    }
                    ErasePartialBlockLocked(oldestGlobalIt);
                }
                PartiallyDownloadedBlock& pdb = mapPartiallyDownloadedBlocks[key];
                pdb.header = cmpct.header;
                pdb.vchBlockSig = std::move(cmpct.vchBlockSig);
                pdb.vtx = std::move(block.vtx);
                pdb.missing_indexes = missing_indexes;
                pdb.nAddedTime = nNow;
                pdb.nApproxBytes = nEntryBytes;
                nPartialBlocksTotalBytes += nEntryBytes;
            }
            BlockTransactionsRequest req;
            req.blockhash = hashBlock;
            req.indexes = missing_indexes;
            connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::GETBLOCKTXN, req));
            LogPrint(BCLog::CMPCTBLOCK, "cmpctblock: requesting %d missing transactions for block %s\n", missing_indexes.size(), hashBlock.ToString());
        } else {
            // Fill PoS block signature after full tx reconstruction
            if (block.IsProofOfStake()) {
                block.vchBlockSig = cmpct.vchBlockSig;
            }
            // Fully reconstructed block
            CValidationState state;
            ProcessNewBlock(state, pfrom, &block, nullptr, &connman);
            HandleProcessedBlockResult(NetMsgType::CMPCTBLOCK, block, state, pfrom, connman, msgMaker);
            LogPrint(BCLog::CMPCTBLOCK, "cmpctblock: successfully reconstructed block %s\n", hashBlock.ToString());
        }
        return true;
    }

    else if (strCommand == NetMsgType::GETBLOCKTXN)
    {
        if (!pfrom->fWhitelisted) {
            LOCK(cs_p2p_rate);
            if (!CheckSlidingRateLimitLocked(mapPeerGetBlockTxnRate, pfrom->GetId(), GetTime(), 10, 32)) {
                return true;
            }
        }
        if (pfrom->fPauseSend) {
            return true;
        }

        BlockTransactionsRequest req;
        vRecv >> req;
        
        LOCK(cs_main);
        BlockMap::iterator mi = mapBlockIndex.find(req.blockhash);
        if (mi == mapBlockIndex.end() || !(mi->second->nStatus & BLOCK_HAVE_DATA)) {
            return error("getblocktxn: do not have block data for %s", req.blockhash.ToString());
        }
        if ((mi->second->nStatus & BLOCK_FAILED_MASK) || !chainActive.Contains(mi->second) ||
            (chainActive.Height() - mi->second->nHeight) > 10) {
            return true;
        }
        
        CBlock block;
        if (!ReadBlockFromDisk(block, mi->second)) {
            return error("getblocktxn: failed to read block %s from disk", req.blockhash.ToString());
        }
        
        if (req.indexes.size() > block.vtx.size()) {
            Misbehaving(pfrom->GetId(), 100);
            return error("getblocktxn: requested %u indexes exceeds block tx count %u",
                         static_cast<unsigned int>(req.indexes.size()),
                         static_cast<unsigned int>(block.vtx.size()));
        }

        BlockTransactions resp(req);
        resp.txn.reserve(req.indexes.size());
        int32_t prevIdx = -1;
        for (uint16_t idx : req.indexes) {
            if (static_cast<int32_t>(idx) <= prevIdx || idx >= block.vtx.size()) {
                Misbehaving(pfrom->GetId(), 100);
                return error("getblocktxn: index %d out of order or out of bounds for block %s", idx, req.blockhash.ToString());
            }
            prevIdx = static_cast<int32_t>(idx);
            resp.txn.push_back(block.vtx[idx]);
        }
        
        connman.PushMessage(pfrom, msgMaker.Make((pfrom->nCmpctBlockVersion == 2 || (pfrom->nServices & NODE_WITNESS)) ? 0 : SERIALIZE_TRANSACTION_NO_WITNESS, NetMsgType::BLOCKTXN, resp));
        LogPrint(BCLog::CMPCTBLOCK, "getblocktxn: sent %d requested transactions for block %s\n", resp.txn.size(), req.blockhash.ToString());
        return true;
    }

    else if (strCommand == NetMsgType::BLOCKTXN && !fImporting && !fReindex)
    {
        BlockTransactions resp;
        vRecv >> resp;
        
        PartiallyDownloadedBlock pdb;
        {
            LOCK(cs_partiallyDownloadedBlocks);
            EvictExpiredPartialBlocksLocked(GetTime());
            auto it = mapPartiallyDownloadedBlocks.find(std::make_pair(pfrom->GetId(), resp.blockhash));
            if (it == mapPartiallyDownloadedBlocks.end()) {
                // Unexpected or expired blocktxn
                return true;
            }
            pdb = std::move(it->second);
            ErasePartialBlockLocked(it);
        }
        
        if (resp.txn.size() != pdb.missing_indexes.size()) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 100);
            return error("blocktxn: transaction count mismatch");
        }
        
        CBlock block(pdb.header);
        block.vtx = std::move(pdb.vtx);

        for (size_t i = 0; i < resp.txn.size(); i++) {
            uint16_t idx = pdb.missing_indexes[i];
            if (idx >= block.vtx.size()) {
                LOCK(cs_main);
                Misbehaving(pfrom->GetId(), 100);
                return error("blocktxn: invalid index in missing_indexes");
            }
            block.vtx[idx] = resp.txn[i];
        }

        if (block.IsProofOfStake()) {
            block.vchBlockSig = std::move(pdb.vchBlockSig);
        }
        
        CValidationState state;
        ProcessNewBlock(state, pfrom, &block, nullptr, &connman);
        HandleProcessedBlockResult(NetMsgType::BLOCKTXN, block, state, pfrom, connman, msgMaker);
        LogPrint(BCLog::CMPCTBLOCK, "blocktxn: successfully reconstructed and processed block %s\n", resp.blockhash.ToString());
        return true;
    }

    // This asymmetric behavior for inbound and outbound connections was introduced
    // to prevent a fingerprinting attack: an attacker can send specific fake addresses
    // to users' AddrMan and later request them by sending getaddr messages.
    // Making users (which are behind NAT and can only make outgoing connections) ignore
    // getaddr message mitigates the attack.
    else if ((strCommand == NetMsgType::GETADDR) && (pfrom->fInbound) && !pfrom->IsBlockOnlyConn()) {
        if (pfrom->fSentAddr) {
            return true;
        }
        pfrom->fSentAddr = true;
        pfrom->vAddrToSend.clear();
        std::vector<CAddress> vAddr = connman.GetAddresses();
        FastRandomContext insecure_rand;
        for (const CAddress& addr : vAddr)
            pfrom->PushAddress(addr, insecure_rand);
    }


    else if (strCommand == NetMsgType::MEMPOOL) {
        if (pfrom->IsBlockOnlyConn() || (GetBoolArg("-blocksonly", false) && !pfrom->fWhitelisted)) {
            return true;
        }
        const int64_t nNow = GetTime();
        const int64_t nLastReq = pfrom->nLastMempoolReq.load();
        if (!pfrom->fWhitelisted && nLastReq != 0 && (nNow - nLastReq) < 60) {
            return true;
        }
        if (pfrom->fPauseSend) {
            return true;
        }
        {
            LOCK(pfrom->cs_inventory);
            if (pfrom->vInventoryToSend.size() >= MAX_INV_SZ - 1024) {
                return true;
            }
        }
        pfrom->nLastMempoolReq.store(nNow);

        LOCK2(cs_main, pfrom->cs_filter);

        std::vector<uint256> vtxid;
        mempool.queryHashes(vtxid);
        std::vector<CInv> vInv;
        for (uint256& hash : vtxid) {
            if (pfrom->fPauseSend) {
                break;
            }
            CTransaction tx;
            bool fInMemPool = mempool.lookup(hash, tx);
            if (!fInMemPool) continue; // another thread removed since queryHashes, maybe...
            const CInv inv = pfrom->m_wtxid_relay.load()
                ? CInv(MSG_WTX, tx.GetWitnessHash())
                : CInv(MSG_TX, hash);
            if ((pfrom->pfilter && pfrom->pfilter->IsRelevantAndUpdate(tx)) ||
                (!pfrom->pfilter))
                vInv.push_back(inv);
            if (vInv.size() == MAX_INV_SZ) {
                connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::INV, vInv));
                vInv.clear();
            }
        }
        if (vInv.size() > 0 && !pfrom->fPauseSend)
            connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::INV, vInv));
    }


    else if (strCommand == NetMsgType::PING) {
        if (pfrom->nVersion > BIP0031_VERSION) {
            uint64_t nonce = 0;
            vRecv >> nonce;
            // Echo the message back with the nonce. This allows for two useful features:
            //
            // 1) A remote node can quickly check if the connection is operational
            // 2) Remote nodes can measure the latency of the network thread. If this node
            //    is overloaded it won't respond to pings quickly and the remote node can
            //    avoid sending us more work, like chain download requests.
            //
            // The nonce stops the remote getting confused between different pings: without
            // it, if the remote node sends a ping once per second and this node takes 5
            // seconds to respond to each, the 5th ping the remote sends would appear to
            // return very quickly.
            connman.PushMessage(pfrom, msgMaker.Make(NetMsgType::PONG, nonce));
        }
    }


    else if (strCommand == NetMsgType::PONG) {
        int64_t pingUsecEnd = nTimeReceived;
        uint64_t nonce = 0;
        size_t nAvail = vRecv.in_avail();
        bool bPingFinished = false;
        std::string sProblem;

        if (nAvail >= sizeof(nonce)) {
            vRecv >> nonce;

            // Only process pong message if there is an outstanding ping (old ping without nonce should never pong)
            if (pfrom->nPingNonceSent != 0) {
                if (nonce == pfrom->nPingNonceSent) {
                    // Matching pong received, this ping is no longer outstanding
                    bPingFinished = true;
                    int64_t pingUsecTime = pingUsecEnd - pfrom->nPingUsecStart;
                    if (pingUsecTime > 0) {
                        // Successful ping time measurement, replace previous
                        pfrom->nPingUsecTime = pingUsecTime;
                        pfrom->nMinPingUsecTime = std::min(pfrom->nMinPingUsecTime.load(), pingUsecTime);
                    } else {
                        // This should never happen
                        sProblem = "Timing mishap";
                    }
                } else {
                    // Nonce mismatches are normal when pings are overlapping
                    sProblem = "Nonce mismatch";
                    if (nonce == 0) {
                        // This is most likely a bug in another implementation somewhere, cancel this ping
                        bPingFinished = true;
                        sProblem = "Nonce zero";
                    }
                }
            } else {
                sProblem = "Unsolicited pong without ping";
            }
        } else {
            // This is most likely a bug in another implementation somewhere, cancel this ping
            bPingFinished = true;
            sProblem = "Short payload";
        }

        if (!(sProblem.empty())) {
            LogPrint(BCLog::NET, "pong peer=%d %s: %s, %x expected, %x received, %u bytes\n",
                pfrom->id,
                pfrom->cleanSubVer,
                sProblem,
                pfrom->nPingNonceSent,
                nonce,
                nAvail);
        }
        if (bPingFinished) {
            pfrom->nPingNonceSent = 0;
        }
    }

    else if (!(pfrom->GetLocalServices() & NODE_BLOOM) &&
             (strCommand == NetMsgType::FILTERLOAD ||
                 strCommand == NetMsgType::FILTERADD ||
                 strCommand == NetMsgType::FILTERCLEAR)) {
        LogPrintf("bloom message=%s\n", strCommand);
        LOCK(cs_main);
        Misbehaving(pfrom->GetId(), 100);
    }

    else if (strCommand == NetMsgType::FILTERLOAD) {
        CBloomFilter filter;
        vRecv >> filter;
        if (pfrom->IsBlockOnlyConn()) {
            return true;
        }

        if (!filter.IsWithinSizeConstraints()) {
            // There is no excuse for sending a too-large filter
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 100);
        } else {
            LOCK(pfrom->cs_filter);
            delete pfrom->pfilter;
            pfrom->pfilter = new CBloomFilter(filter);
            pfrom->pfilter->UpdateEmptyFull();
            pfrom->fRelayTxes = true;
        }
    }


    else if (strCommand == NetMsgType::FILTERADD) {
        std::vector<unsigned char> vData;
        vRecv >> vData;
        if (pfrom->IsBlockOnlyConn()) {
            return true;
        }

        // Nodes must NEVER send a data item > 520 bytes (the max size for a script data object,
        // and thus, the maximum size any matched object can have) in a filteradd message
        bool bad = false;
        if (vData.size() > MAX_SCRIPT_ELEMENT_SIZE) {
            bad = true;
        } else {
            LOCK(pfrom->cs_filter);
            if (pfrom->pfilter) {
                pfrom->pfilter->insert(vData);
            } else {
                bad = true;
            }
        }
        if (bad) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 100);
        }
    }


    else if (strCommand == NetMsgType::FILTERCLEAR) {
        if (pfrom->IsBlockOnlyConn()) {
            return true;
        }
        LOCK(pfrom->cs_filter);
        delete pfrom->pfilter;
        pfrom->pfilter = new CBloomFilter();
        pfrom->fRelayTxes = true;
    }


    else if (strCommand == NetMsgType::ADAMSOL) {
        if (!pfrom->fWhitelisted) {
            LOCK(cs_p2p_rate);
            if (!CheckSlidingRateLimitLocked(mapPeerAdamSolRate, pfrom->GetId(), GetTime(), 15, 32)) {
                return true;
            }
        }
        if (vRecv.size() > 1024) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        CAdamSolutionMsg msg;
        try {
            vRecv >> msg;
        } catch (const std::exception& e) {
            LogPrintf("ProcessMessage: adamsol: Failed to deserialize solution message: %s\n", e.what());
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        if (!msg.minerKey.IsValid() || msg.vchSolution.empty() || msg.vchSolution.size() > 512) {
            LogPrintf("ProcessMessage: adamsol: Invalid miner public key or solution size (%u) from peer %d\n", (unsigned int)msg.vchSolution.size(), pfrom->GetId());
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        uint256 prevBlockHash = msg.hashPrevBlock;
        {
            LOCK(cs_adam_solutions);
            auto itBlock = mapAdamSolutionsCache.find(prevBlockHash);
            if (itBlock != mapAdamSolutionsCache.end() && itBlock->second.count(msg.minerKey) > 0) {
                return true;
            }
        }

        CBlockIndex* pindexPrev = nullptr;
        uint256 activeTipHash;
        int activeHeight = 0;
        bool fPrevConnected = false;
        {
            LOCK(cs_main);
            if (mapBlockIndex.count(prevBlockHash)) {
                pindexPrev = mapBlockIndex[prevBlockHash];
            }
            if (chainActive.Tip()) {
                activeTipHash = chainActive.Tip()->GetBlockHash();
                activeHeight = chainActive.Height();
            }
            fPrevConnected = pindexPrev &&
                (pindexPrev->nStatus & BLOCK_HAVE_DATA) &&
                chainActive.Contains(pindexPrev);
        }

        if (pindexPrev && !activeTipHash.IsNull() &&
            (pindexPrev->nHeight + 2 < activeHeight ||
             pindexPrev->nHeight > activeHeight + 2)) {
            return true;
        }
        if (pindexPrev && !fPrevConnected && !activeTipHash.IsNull() && pindexPrev->nHeight < activeHeight) {
            return true;
        }

        if (!pindexPrev || !fPrevConnected) {
            if (!HasExactAdamSolutionEncoding(msg.vchSolution)) {
                LogPrintf("ProcessMessage: adamsol: Invalid orphan solution encoding from peer %d\n", pfrom->GetId());
                LOCK(cs_main);
                Misbehaving(pfrom->GetId(), 20);
                return true;
            }
            if (!pfrom->fWhitelisted) {
                LOCK(cs_p2p_rate);
                if (!CheckSlidingRateLimitLocked(mapPeerAdamOrphanRate, pfrom->GetId(), GetTime(), 60, 8)) {
                    return true;
                }
            }
            LogPrint(BCLog::MASTERNODE, "ProcessMessage: adamsol: Predecessor block not yet connected/available for hash %s, caching as orphan.\n", prevBlockHash.ToString());
            LOCK(cs_adam_solutions);
            if (mapOrphanAdamSolutions.size() >= 20 && !mapOrphanAdamSolutions.count(prevBlockHash)) {
                mapOrphanAdamSolutions.erase(mapOrphanAdamSolutions.begin());
            }
            auto& orphans = mapOrphanAdamSolutions[prevBlockHash];
            for (const auto& existing : orphans) {
                if (existing.minerKey == msg.minerKey) {
                    return true;
                }
            }
            if (orphans.size() >= 20) {
                orphans.erase(orphans.begin());
            }
            orphans.push_back(msg);
            return true;
        }

        uint256 adamSeed = GetAdamSeed(pindexPrev);
        const Consensus::Params& consensus = Params().GetConsensus();
        int nNextHeight = pindexPrev->nHeight + 1;

        std::vector<CPubKey> vExpectedMiners;
        std::vector<CPubKey> vStandbyMiners;
        CPubKey expectedCoordinator;
        if (!SelectAdamNodes(adamSeed, consensus, vExpectedMiners, expectedCoordinator, nNextHeight, nullptr, &vStandbyMiners, pindexPrev)) {
            LogPrintf("ProcessMessage: adamsol: SelectAdamNodes failed for seed %s\n", adamSeed.ToString());
            return true;
        }

        int electedIdx = -1;
        for (size_t i = 0; i < vExpectedMiners.size(); ++i) {
            if (vExpectedMiners[i] == msg.minerKey) {
                electedIdx = (int)i;
                break;
            }
        }
        if (electedIdx < 0) {
            for (size_t s = 0; s < vStandbyMiners.size(); ++s) {
                if (vStandbyMiners[s] == msg.minerKey) {
                    electedIdx = (int)vExpectedMiners.size() + (int)s;
                    break;
                }
            }
        }

        if (electedIdx < 0) {
            LogPrint(BCLog::MASTERNODE, "ProcessMessage: adamsol: miner key %s is not elected for tip %s\n",
                msg.minerKey.GetID().ToString(), prevBlockHash.ToString());
            return true;
        }

        if (!HasExactAdamSolutionEncoding(msg.vchSolution)) {
            LogPrintf("ProcessMessage: adamsol: Invalid solution encoding from peer %d\n", pfrom->GetId());
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        CBlockHeader dummyHeader;
        if (consensus.NetworkUpgradeActive(nNextHeight, Consensus::UPGRADE_MODELD)) {
            dummyHeader.nVersion = 12;
        } else {
            dummyHeader.nVersion = 11;
        }
        unsigned int nBits = GetNextWorkRequired(pindexPrev, &dummyHeader);

        if (!VerifyAdamSolution(prevBlockHash, adamSeed, msg.minerKey, msg.vchSolution, nBits, dummyHeader.nVersion, nNextHeight, electedIdx)) {
            LogPrintf("ProcessMessage: adamsol: VerifyAdamSolution failed for miner %s and tip %s\n",
                msg.minerKey.GetID().ToString(), prevBlockHash.ToString());
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 10);
            return true;
        }

        bool isNew = false;
        {
            LOCK(cs_adam_solutions);
            while (mapAdamSolutionsCache.size() > 1000 && !mapAdamSolutionsCache.count(prevBlockHash)) {
                if (!EvictOldestAdamSolutionBlockLocked(prevBlockHash, activeTipHash)) {
                    break;
                }
            }
            auto& solutionsForBlock = mapAdamSolutionsCache[prevBlockHash];
            if (solutionsForBlock.count(msg.minerKey) == 0) {
                solutionsForBlock[msg.minerKey] = msg.vchSolution;
                RecordAdamSolutionTimestampLocked(prevBlockHash, msg.minerKey);
                isNew = true;
            }
        }

        if (isNew) {
            LogPrint(BCLog::MASTERNODE, "ProcessMessage: Received and cached new adamsol for miner key %s and tip %s\n",
                msg.minerKey.GetID().ToString(), prevBlockHash.ToString());
            
            if (g_connman) {
                g_connman->ForEachNode([&msg, pfrom](CNode* pnode) {
                    if (pnode == pfrom || pnode->IsBlockOnlyConn() || !pnode->fSuccessfullyConnected || pnode->fDisconnect || pnode->fFeeler || pnode->fPauseSend) {
                        return;
                    }
                    g_connman->PushMessage(pnode, CNetMsgMaker(pnode->GetSendVersion()).Make(NetMsgType::ADAMSOL, msg));
                });
            }
            if (!fGenerateBitcoins) {
                TryAssembleCoordinatorBlockAsync(prevBlockHash);
            }
        }
    }

    else if (strCommand == NetMsgType::PROPOSEBLOCK) {
        if (!pfrom->fWhitelisted) {
            LOCK(cs_p2p_rate);
            if (!CheckSlidingRateLimitLocked(mapPeerProposeBlockRate, pfrom->GetId(), GetTime(), 15, 16)) {
                return true;
            }
        }
        if (vRecv.size() > MAX_BLOCK_SERIALIZED_SIZE + 8192) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        CBlockProposeMsg msg;
        try {
            vRecv >> msg;
        } catch (const std::exception& e) {
            LogPrintf("ProcessMessage: qblockprop: Failed to deserialize propose message: %s\n", e.what());
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        uint256 blockHash = msg.block.GetHash();

        // Track seen proposed blocks (and peer knowledge) to avoid infinite loop / double relay.
        // On a 4s coordinator re-broadcast, reply to pfrom with any cached quorum signature shares for this block (throttled per peer+block).
        bool fAlreadySeen = false;
        {
            LOCK(cs_seen_prop);
            RecordPeerKnownHashLocked(mapPeerKnownProposals, pfrom->GetId(), blockHash);
            fAlreadySeen = (setSeenProposedBlocks.count(blockHash) > 0);
        }
        if (fAlreadySeen) {
            if (!pfrom->fWhitelisted) {
                LOCK(cs_p2p_rate);
                if (!CheckSlidingRateLimitLocked(mapPeerProposeReplyRate, std::make_pair(pfrom->GetId(), blockHash), GetTime(), 2, 1)) {
                    return true;
                }
            }
            std::vector<CQuorumSigShareMsg> vCachedShares;
            {
                LOCK(cs_quorum_sigs);
                auto itBlock = mapQuorumBlockSigs.find(blockHash);
                if (itBlock != mapQuorumBlockSigs.end()) {
                    for (const auto& pair : itBlock->second) {
                        CQuorumSigShareMsg sigShare;
                        sigShare.blockHash = blockHash;
                        sigShare.collateralOutpoint = pair.first;
                        sigShare.vchSig = pair.second;
                        vCachedShares.push_back(std::move(sigShare));
                    }
                }
            }
            for (const auto& sigShare : vCachedShares) {
                connman.PushMessage(pfrom, CNetMsgMaker(pfrom->GetSendVersion()).Make(NetMsgType::QUORUMSIGSHARE, sigShare));
            }
            TryFinalizeProposedBlockIfReady(blockHash, connman);
            return true;
        }

        CBlockIndex* pindexPrev = nullptr;
        {
            LOCK(cs_main);
            auto mi = mapBlockIndex.find(msg.block.hashPrevBlock);
            if (mi != mapBlockIndex.end()) {
                pindexPrev = mi->second;
            }
        }
        if (!pindexPrev) {
            LogPrint(BCLog::MASTERNODE, "ProcessMessage: qblockprop: Predecessor index not found for proposed block %s\n", blockHash.ToString());
            return true;
        }

        if (msg.block.nVersion != 12) {
            LogPrintf("ProcessMessage: qblockprop: Rejecting non-v12 proposed block %s (version=%d)\n", blockHash.ToString(), msg.block.nVersion);
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        CValidationState state;
        if (!CheckBlockHeader(msg.block, state, !msg.block.IsProofOfStake())) {
            LogPrintf("ProcessMessage: qblockprop: Invalid block header for proposed block %s: %s\n", blockHash.ToString(), FormatStateMessage(state));
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        const Consensus::Params& consensus = Params().GetConsensus();
        const int nProposalHeight = pindexPrev->nHeight + 1;
        if (msg.block.GetBlockTime() <= pindexPrev->GetBlockTime()) {
            LogPrintf("ProcessMessage: qblockprop: Proposed block %s has timestamp <= parent timestamp\n", blockHash.ToString());
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }
        int64_t nBlockTimeDiff = std::max<int64_t>(0, msg.block.GetBlockTime() - pindexPrev->GetBlockTime());
        uint256 adamSeed;
        std::vector<CPubKey> vExpectedMiners;
        std::vector<CPubKey> vStandbyMiners;
        CPubKey expectedCoordinator;
        std::set<CPubKey> localCoinLockKeys;
        bool fHasTrackKeys = false;

        // Phase 1 (LOCK(cs_main)): Verify tip match, header timestamp/MaxFutureBlockTime, and snapshot ADAM pool
        {
            LOCK(cs_main);
            const CCoinsViewCache* pProposalView = nullptr;
            if (pindexPrev == chainActive.Tip() && pcoinsTip && pcoinsTip->GetBestBlock() == msg.block.hashPrevBlock) {
                pProposalView = pcoinsTip;
            }
            if (!pProposalView) {
                LogPrint(BCLog::MASTERNODE, "ProcessMessage: qblockprop: Deferring proposal %s because parent %s is not current tip\n",
                         blockHash.ToString(), msg.block.hashPrevBlock.ToString());
                return true;
            }

            CValidationState stateTime;
            if (!CheckBlockTime(msg.block, stateTime, pindexPrev)) {
                if (stateTime.GetRejectReason() != "time-too-new") {
                    int nTimeDoS = 0;
                    if (stateTime.IsInvalid(nTimeDoS) && nTimeDoS > 0) {
                        Misbehaving(pfrom->GetId(), nTimeDoS);
                    }
                }
                LogPrintf("ProcessMessage: qblockprop: Proposed block %s failed timestamp check: %s\n",
                          blockHash.ToString(), FormatStateMessage(stateTime));
                return true;
            }

            adamSeed = GetAdamSeed(pindexPrev);
            if (!SelectAdamNodes(adamSeed, consensus, vExpectedMiners, expectedCoordinator, nProposalHeight, pProposalView, &vStandbyMiners)) {
                LogPrintf("ProcessMessage: qblockprop: SelectAdamNodes failed for proposed block %s\n", blockHash.ToString());
                return true;
            }

            if (msg.block.vAdamMiners != vExpectedMiners) {
                GetAdamMinerPool(nProposalHeight - 1, pProposalView, nullptr, &localCoinLockKeys);
                fHasTrackKeys = true;
            }
        }

        // Phase 2 (NO cs_main): BLS encoding, committee solutions, coordinator signature, and VRF verification
        bool fCommitteeValid = ValidateAdamCommitteeForTime(
            msg.block.hashPrevBlock, adamSeed, nProposalHeight, nBlockTimeDiff,
            msg.block.nBits, msg.block.nVersion, msg.block.vAdamMiners, msg.block.vAdamSolutions,
            vExpectedMiners, vStandbyMiners,
            fHasTrackKeys ? &localCoinLockKeys : nullptr,
            nullptr);

        CPubKey signingCoordinator = expectedCoordinator;
        bool fCoordSigValid = false;
        bool fVrfValid = false;
        bool fBadAuthEncoding = false;
        if (fCommitteeValid) {
            if (!msg.block.vAdamCoordinatorSig.empty() && !msg.block.vAdamVRFProof.empty()) {
                if (msg.block.vAdamCoordinatorSig.size() > 512 || msg.block.vAdamVRFProof.size() > 512 ||
                    !HasExactBLSSignedDataEncoding(msg.block.vAdamCoordinatorSig) ||
                    !HasExactBLSSignedDataEncoding(msg.block.vAdamVRFProof)) {
                    fBadAuthEncoding = true;
                } else {
                    fCoordSigValid = VerifyAdamCoordinatorSig(msg.block, signingCoordinator, &blockHash, nProposalHeight, pindexPrev);
                    if (!fCoordSigValid && nBlockTimeDiff >= ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS) {
                        const std::map<CPubKey, std::vector<unsigned char>> emptySolutions;
                        const std::vector<CPubKey>& vFbMiners = !vExpectedMiners.empty()
                            ? vExpectedMiners : msg.block.vAdamMiners;
                        const std::vector<CPubKey> vFbCoords = GetAdamFallbackCoordinatorCandidates(
                            nProposalHeight, expectedCoordinator, vFbMiners, pindexPrev, nullptr);
                        CPubKey activeFallback, prevFallback;
                        int rotationIndex = 0;
                        if (GetAdamFallbackCoordinatorForSlot(adamSeed, nProposalHeight, nBlockTimeDiff, vFbCoords, emptySolutions, activeFallback, prevFallback, rotationIndex, pindexPrev)) {
                            if (VerifyAdamCoordinatorSig(msg.block, activeFallback, &blockHash, nProposalHeight, pindexPrev)) {
                                signingCoordinator = activeFallback;
                                fCoordSigValid = true;
                            } else if (VerifyAdamCoordinatorSig(msg.block, prevFallback, &blockHash, nProposalHeight, pindexPrev)) {
                                signingCoordinator = prevFallback;
                                fCoordSigValid = true;
                            }
                        }
                    }
                    if (fCoordSigValid) {
                        fVrfValid = VerifyAdamVRFProof(adamSeed, msg.block.vAdamVRFProof, signingCoordinator, nProposalHeight, pindexPrev);
                    }
                }
            }
        }

        // Phase 3 (LOCK(cs_main)): Re-verify active tip and validate full block state
        bool fProposalValid = false;
        {
            LOCK(cs_main);
            const CCoinsViewCache* pProposalView = nullptr;
            if (pindexPrev == chainActive.Tip() && pcoinsTip && pcoinsTip->GetBestBlock() == msg.block.hashPrevBlock) {
                pProposalView = pcoinsTip;
            }
            if (!pProposalView) {
                LogPrint(BCLog::MASTERNODE, "ProcessMessage: qblockprop: Deferring proposal %s because parent %s is no longer current tip\n",
                         blockHash.ToString(), msg.block.hashPrevBlock.ToString());
                return true;
            }
            if (fBadAuthEncoding) {
                LogPrintf("ProcessMessage: qblockprop: Malformed coordinator signature or VRF proof encoding for proposed block %s\n", blockHash.ToString());
                Misbehaving(pfrom->GetId(), 20);
                return true;
            }
            if (!fCommitteeValid) {
                LogPrintf("ProcessMessage: qblockprop: Elected miners or solutions mismatch for proposed block %s\n", blockHash.ToString());
                Misbehaving(pfrom->GetId(), 20);
                return true;
            }
            if (!fCoordSigValid || !fVrfValid) {
                LogPrintf("ProcessMessage: qblockprop: Invalid coordinator signature or VRF proof for proposed block %s\n", blockHash.ToString());
                Misbehaving(pfrom->GetId(), 20);
                return true;
            }

            // Validate cheap header/contextual checks BEFORE heavy CheckBlock/ConnectBlock validation
            const bool enableP2PKH = consensus.NetworkUpgradeActive(nProposalHeight, Consensus::UPGRADE_MODELD);
            if (!CheckWork(msg.block, pindexPrev) ||
                !ContextualCheckBlockHeader(msg.block, state, pindexPrev, /*fCheckQuorumSig=*/false)) {
                fProposalValid = false;
            } else {
                fProposalValid = CheckBlock(msg.block, state, true, true, false, pProposalView) &&
                                 ContextualCheckBlock(msg.block, state, pindexPrev);
                if (fProposalValid && msg.block.IsProofOfStake()) {
                    std::string strPoSError;
                    const CCoinsViewCache* pViewHint = (pindexPrev == chainActive.Tip() && pcoinsTip && pcoinsTip->GetBestBlock() == pindexPrev->GetBlockHash()) ? pcoinsTip : nullptr;
                    if (!CheckBlockSignature(msg.block, enableP2PKH, nProposalHeight) ||
                        !CheckProofOfStake(msg.block, strPoSError, pindexPrev, pViewHint)) {
                        fProposalValid = false;
                    }
                }
                if (fProposalValid && pindexPrev == chainActive.Tip() && pcoinsTip && pcoinsTip->GetBestBlock() == pindexPrev->GetBlockHash()) {
                    CCoinsViewCache viewNew(pcoinsTip);
                    CBlockIndex indexDummy(msg.block);
                    indexDummy.phashBlock = &blockHash;
                    indexDummy.pprev = pindexPrev;
                    indexDummy.nHeight = nProposalHeight;
                    if (!ConnectBlock(msg.block, state, &indexDummy, viewNew, true, true)) {
                        fProposalValid = false;
                    }
                }
            }
            if (!fProposalValid) {
                if (state.GetRejectReason() != "time-too-new" && pindexPrev == chainActive.Tip()) {
                    int nDoS = 0;
                    if (state.IsInvalid(nDoS) && nDoS > 0) {
                        Misbehaving(pfrom->GetId(), nDoS);
                    }
                }
                LogPrintf("ProcessMessage: qblockprop: Proposed block %s validation failed: %s\n", blockHash.ToString(), FormatStateMessage(state));
                return true;
            }
        }

        {
            LOCK(cs_seen_prop);
            if (!RecordSeenProposedBlockLocked(blockHash, msg.block.hashPrevBlock, std::make_shared<CBlock>(msg.block))) {
                return true;
            }
        }

        // Relay the verified PROPOSEBLOCK message to eligible connected peers not known to have it
        connman.ForEachNode([&msg, &blockHash, pfrom, &connman](CNode* pnode) {
            if (pnode == pfrom || !pnode->fSuccessfullyConnected || pnode->fDisconnect || pnode->fFeeler || pnode->fPauseSend) {
                return;
            }
            {
                LOCK(cs_seen_prop);
                if (PeerKnowsHashLocked(mapPeerKnownProposals, pnode->GetId(), blockHash)) {
                    return;
                }
                RecordPeerKnownHashLocked(mapPeerKnownProposals, pnode->GetId(), blockHash);
            }
            connman.PushMessage(pnode, CNetMsgMaker(pnode->GetSendVersion()).Make(NetMsgType::PROPOSEBLOCK, msg));
        });

        int nHeight = pindexPrev->nHeight + 1;

        // Quorum listesini al
        llmq::CQuorum quorum;
        {
            LOCK(cs_main);
            const CCoinsViewCache* pQuorumView = (pindexPrev == chainActive.Tip() && pcoinsTip && pcoinsTip->GetBestBlock() == pindexPrev->GetBlockHash()) ? pcoinsTip : nullptr;
            quorum = llmq::GetActiveQuorum(nHeight, pindexPrev, pQuorumView);
        }
        
        // Find all quorum members for which we hold the private keys (KTDIP3 operator BLS on hot node, or local ECDSA key)
        struct QuorumSigner {
            llmq::CQuorumMember member;
            CKey key;
            CBLSSecretKey blsKey;
            bool fOperatorBlsOnly;
        };
        std::vector<QuorumSigner> vSigners;
#ifdef ENABLE_WALLET
        std::shared_ptr<CWallet> pSigningWalletHolder = g_wallet_manager.GetPrimaryWallet();
        CWallet* pSigningWallet = pSigningWalletHolder.get();
#else
        CWallet* pSigningWallet = nullptr;
#endif
        for (const auto& member : quorum.members) {
            CKey keyMasternode;
            CBLSSecretKey blsKeyMasternode;
            bool fOpOnly = false;
            if (ResolveLocalSigningKey(member.pubKeyMasternode, pSigningWallet, nHeight, keyMasternode, blsKeyMasternode, fOpOnly, pindexPrev)) {
                vSigners.push_back({member, keyMasternode, blsKeyMasternode, fOpOnly});
            }
        }

        if (vSigners.empty()) {
            LogPrint(BCLog::MASTERNODE, "ProcessMessage: qblockprop: Not an active quorum member for height %d\n", nHeight);
            TryFinalizeProposedBlockIfReady(blockHash, connman);
            return true;
        }

        // LLMQ Primary-Solution Anti-Substitution & Omission Veto (R35-1):
        // Evaluated AFTER setSeenProposedBlocks insertion and P2P relay so non-LLMQ nodes still relay
        // valid proposals to LLMQ members and vetoed proposals are not re-validated repeatedly.
        {
            std::map<CPubKey, std::vector<unsigned char>> localSolutions;
            std::map<CPubKey, int64_t> localFirstSeen;
            {
                LOCK(cs_adam_solutions);
                auto itSol = mapAdamSolutionsCache.find(msg.block.hashPrevBlock);
                if (itSol != mapAdamSolutionsCache.end()) {
                    localSolutions = itSol->second;
                }
                auto itFirst = mapAdamSolutionFirstSeen.find(msg.block.hashPrevBlock);
                if (itFirst != mapAdamSolutionFirstSeen.end()) {
                    localFirstSeen = itFirst->second;
                }
            }
            if (!localSolutions.empty()) {
                const int64_t nowVeto = GetTime();
                for (size_t i = 0; i < vExpectedMiners.size() && i < msg.block.vAdamMiners.size() && i < msg.block.vAdamSolutions.size(); ++i) {
                    if (nBlockTimeDiff >= ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS && msg.block.vAdamMiners[i] != vExpectedMiners[i]) {
                        auto itPrimarySol = localSolutions.find(vExpectedMiners[i]);
                        if (itPrimarySol != localSolutions.end() && !itPrimarySol->second.empty() &&
                            VerifyAdamSolution(msg.block.hashPrevBlock, adamSeed, vExpectedMiners[i], itPrimarySol->second, msg.block.nBits, msg.block.nVersion, nProposalHeight, (int)i)) {
                            LogPrintf("ProcessMessage: qblockprop: Refusing to sign proposal %s that substitutes primary validator seat %d (%s) despite valid local solution\n",
                                      blockHash.ToString(), (int)i, vExpectedMiners[i].GetID().ToString());
                            return true;
                        }
                    } else if (msg.block.vAdamMiners[i] == vExpectedMiners[i] && msg.block.vAdamSolutions[i].empty()) {
                        auto itPrimarySol = localSolutions.find(vExpectedMiners[i]);
                        auto itFirstSeen = localFirstSeen.find(vExpectedMiners[i]);
                        if (itPrimarySol != localSolutions.end() && !itPrimarySol->second.empty() &&
                            itFirstSeen != localFirstSeen.end() && itFirstSeen->second > 0 &&
                            (nowVeto - itFirstSeen->second) >= 5 &&
                            VerifyAdamSolution(msg.block.hashPrevBlock, adamSeed, vExpectedMiners[i], itPrimarySol->second, msg.block.nBits, msg.block.nVersion, nProposalHeight, (int)i)) {
                            LogPrintf("ProcessMessage: qblockprop: Refusing to sign proposal %s that omits primary validator solution for seat %d (%s) seen %llds ago\n",
                                      blockHash.ToString(), (int)i, vExpectedMiners[i].GetID().ToString(), (long long)(nowVeto - itFirstSeen->second));
                            return true;
                        }
                    }
                }
            }
        }

        // LLMQ Lag-1 KTLQ Receipt Omission Veto (1A):
        // Refuse to sign a proposal for H if it omits a valid H-1 quorum signer share seen >= 5s ago
        // (bypassed after 90s block gap so deep stall recovery remains live).
        if (nBlockTimeDiff < 90 && IsLlmqReceiptRequired(nProposalHeight, pindexPrev)) {
            const CTransaction* pPropPayeeTx = (msg.block.vtx.size() >= (msg.block.IsProofOfStake() ? 2U : 1U))
                ? &(msg.block.IsProofOfStake() ? msg.block.vtx[1] : msg.block.vtx[0])
                : nullptr;
            llmq::CQuorumSignature qsigCommitted;
            bool fFoundCommitted = false;
            if (!pPropPayeeTx || !llmq::ExtractLlmqReceiptFromTx(*pPropPayeeTx, qsigCommitted, fFoundCommitted) || !fFoundCommitted) {
                return true;
            }
            const llmq::CQuorum quorumPrev = llmq::GetActiveQuorum(pindexPrev->nHeight, pindexPrev->pprev, nullptr);
            std::map<COutPoint, std::vector<unsigned char>> localPrevSigs;
            std::map<COutPoint, int64_t> localPrevFirstSeen;
            {
                LOCK(cs_quorum_sigs);
                auto itPrevSigs = mapQuorumBlockSigs.find(msg.block.hashPrevBlock);
                if (itPrevSigs != mapQuorumBlockSigs.end()) {
                    localPrevSigs = itPrevSigs->second;
                }
                auto itPrevSeen = mapQuorumSigFirstSeen.find(msg.block.hashPrevBlock);
                if (itPrevSeen != mapQuorumSigFirstSeen.end()) {
                    localPrevFirstSeen = itPrevSeen->second;
                }
            }
            if (!localPrevSigs.empty() && !quorumPrev.members.empty()) {
                const int64_t nowVeto = GetTime();
                for (size_t idx = 0; idx < quorumPrev.members.size(); ++idx) {
                    if ((qsigCommitted.nSignerMask & static_cast<uint16_t>(1u << idx)) != 0) {
                        continue;
                    }
                    const llmq::CQuorumMember& member = quorumPrev.members[idx];
                    auto itSig = localPrevSigs.find(member.collateralOutpoint);
                    auto itSeen = localPrevFirstSeen.find(member.collateralOutpoint);
                    if (itSig != localPrevSigs.end() && !itSig->second.empty() &&
                        itSeen != localPrevFirstSeen.end() && itSeen->second > 0 &&
                        (nowVeto - itSeen->second) >= 5 &&
                        VerifyAdamOrDip3Signature(msg.block.hashPrevBlock, member.pubKeyMasternode, itSig->second, pindexPrev->nHeight, pindexPrev->pprev, nullptr, nullptr, BLSDomain::LLMQ_BLOCK)) {
                        LogPrintf("ProcessMessage: qblockprop: Refusing to sign proposal %s that omits prev-block LLMQ signer %u (%s) seen %llds ago\n",
                                  blockHash.ToString(), static_cast<unsigned int>(idx), member.pubKeyMasternode.GetID().ToString(), (long long)(nowVeto - itSeen->second));
                        return true;
                    }
                }
            }
        }

        // Anti-equivocation & slot-aligned view-change: never let our quorum keys sign competing blocks within a slot
        const int64_t nProposalSlot = llmq::ComputeQuorumProposalSlot(
            pindexPrev ? pindexPrev->GetBlockTime() : 0, msg.block.GetBlockTime());
        if (!llmq::AllowQuorumSignature(msg.block.hashPrevBlock, signingCoordinator, blockHash, nProposalSlot)) {
            return true;
        }

        // Sign, cache locally, and broadcast signature shares to all peers (KTDIP3 pure BLS or hybrid ECDSA+BLS)
        const std::string& quorumDst = GetBLSDomainTag(BLSDomain::LLMQ_BLOCK);
        for (const auto& signer : vSigners) {
            std::vector<unsigned char> vchSig;
            if (!(signer.blsKey.IsValid() && SignAdamOrDip3(blockHash, signer.key, signer.blsKey, signer.fOperatorBlsOnly, vchSig, quorumDst))) {
                LogPrintf("ProcessMessage: qblockprop: Failed to sign proposed block hash %s\n", blockHash.ToString());
                continue;
            }

            std::set<uint256> seenPropsSnapshot;
            {
                LOCK(cs_seen_prop);
                seenPropsSnapshot = setSeenProposedBlocks;
            }
            {
                LOCK(cs_quorum_sigs);
                RecordQuorumSigShareLocked(blockHash, signer.member.collateralOutpoint, vchSig, GetTime(), &seenPropsSnapshot);
            }

            // Signature share mesajını oluştur ve tüm bağlı peer'lara yayınla
            CQuorumSigShareMsg sigShare;
            sigShare.blockHash = blockHash;
            sigShare.collateralOutpoint = signer.member.collateralOutpoint;
            sigShare.vchSig = vchSig;

            LogPrintf("ProcessMessage: qblockprop: Successfully signed block %s for height %d. Broadcasting signature share to peers\n",
                blockHash.ToString(), nHeight);

            connman.ForEachNode([&sigShare, &connman](CNode* pnode) {
                if (!pnode->fSuccessfullyConnected || pnode->fDisconnect || pnode->fFeeler || pnode->fPauseSend) {
                    return;
                }
                connman.PushMessage(pnode, CNetMsgMaker(pnode->GetSendVersion()).Make(NetMsgType::QUORUMSIGSHARE, sigShare));
            });
        }
        TryFinalizeProposedBlockIfReady(blockHash, connman);
    }

    else if (strCommand == NetMsgType::QUORUMSIGSHARE) {
        CQuorumSigShareMsg msg;
        try {
            vRecv >> msg;
        } catch (const std::exception& e) {
            LogPrintf("ProcessMessage: qsigshare: Failed to deserialize signature share: %s\n", e.what());
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        if (msg.vchSig.empty() || msg.vchSig.size() > 512) {
            LogPrintf("ProcessMessage: qsigshare: Invalid signature share size (%u) from peer %d\n", (unsigned int)msg.vchSig.size(), pfrom->GetId());
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        if (!pfrom->fWhitelisted) {
            LOCK(cs_p2p_rate);
            if (!CheckSlidingRateLimitLocked(mapPeerQuorumSigShareRate, pfrom->GetId(), GetTime(), 15, 64)) {
                return true;
            }
        }

        bool fSeenProposal = false;
        uint256 hashProposedPrev;
        {
            LOCK(cs_seen_prop);
            fSeenProposal = (setSeenProposedBlocks.count(msg.blockHash) > 0);
            auto itPrev = mapProposedBlockPrev.find(msg.blockHash);
            if (itPrev != mapProposedBlockPrev.end()) {
                hashProposedPrev = itPrev->second;
            }
        }
        {
            LOCK(cs_quorum_sigs);
            auto itBlock = mapQuorumBlockSigs.find(msg.blockHash);
            if (itBlock != mapQuorumBlockSigs.end() && itBlock->second.count(msg.collateralOutpoint)) {
                return true;
            }
        }

        // Evaluate either active tip+1 proposal OR late share for already-connected chainActive.Tip()
        bool fIsLateTipShare = false;
        int nEvalHeight = 0;
        const CBlockIndex* pindexTip = nullptr;
        const CBlockIndex* pEvalPrev = nullptr;
        llmq::CQuorum quorum;
        {
            LOCK(cs_main);
            pindexTip = chainActive.Tip();
            if (!pindexTip) {
                return true;
            }
            if (msg.blockHash == pindexTip->GetBlockHash()) {
                if (!pindexTip->pprev || !IsModelDActive(pindexTip->nHeight)) {
                    return true;
                }
                fIsLateTipShare = true;
                nEvalHeight = pindexTip->nHeight;
                pEvalPrev = pindexTip->pprev;
                quorum = llmq::GetActiveQuorum(nEvalHeight, pEvalPrev, nullptr);
            } else {
                if (!fSeenProposal) {
                    LogPrint(BCLog::MASTERNODE, "ProcessMessage: qsigshare: Unknown proposed block %s from peer %d\n", msg.blockHash.ToString(), pfrom->GetId());
                    return true;
                }
                if (!hashProposedPrev.IsNull()) {
                    auto miPrev = mapBlockIndex.find(hashProposedPrev);
                    if (miPrev == mapBlockIndex.end() || !miPrev->second || miPrev->second != pindexTip) {
                        // Proposal belongs to a non-tip/stale predecessor; benignly ignore share without penalizing peer.
                        return true;
                    }
                }
                nEvalHeight = pindexTip->nHeight + 1;
                pEvalPrev = pindexTip;
                quorum = llmq::GetActiveQuorum(nEvalHeight, pEvalPrev, pcoinsTip);
            }
        }
        bool found = false;
        CPubKey memberPubKey;
        for (const auto& member : quorum.members) {
            if (member.collateralOutpoint == msg.collateralOutpoint) {
                found = true;
                memberPubKey = member.pubKeyMasternode;
                break;
            }
        }

        if (!found) {
            LogPrint(BCLog::MASTERNODE, "QUORUMSIGSHARE: Signer %s is not a member of active quorum for block %s\n", msg.collateralOutpoint.ToString(), msg.blockHash.ToString());
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        if (!HasExactBLSSignedDataEncoding(msg.vchSig)) {
            LogPrintf("ProcessMessage: qsigshare: Invalid signature share encoding from peer %d\n", pfrom->GetId());
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        // Verify signature share using KTDIP3 pure operator BLS or hybrid BLS12-381 + secp256k1 authorization
        if (!VerifyAdamOrDip3Signature(msg.blockHash, memberPubKey, msg.vchSig, nEvalHeight, pEvalPrev, nullptr, nullptr, BLSDomain::LLMQ_BLOCK)) {
            LogPrintf("ProcessMessage: qsigshare: Invalid signature verification from outpoint %s for block %s\n",
                msg.collateralOutpoint.ToString(), msg.blockHash.ToString());
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 10);
            return true;
        }

        // Geçerli imzayı önbelleğe kaydet
        bool isNewSignature = false;
        size_t totalSigs = 0;
        std::set<uint256> seenPropsSnapshot;
        {
            LOCK(cs_seen_prop);
            seenPropsSnapshot = setSeenProposedBlocks;
        }
        {
            LOCK(cs_quorum_sigs);
            if (!mapQuorumBlockSigs.count(msg.blockHash) || !mapQuorumBlockSigs[msg.blockHash].count(msg.collateralOutpoint)) {
                RecordQuorumSigShareLocked(msg.blockHash, msg.collateralOutpoint, msg.vchSig, GetTime(), &seenPropsSnapshot);
                isNewSignature = true;
            }
            totalSigs = mapQuorumBlockSigs[msg.blockHash].size();
        }

        if (isNewSignature) {
            NotifyQuorumSigShareArrived();
            LogPrint(BCLog::MASTERNODE, "ProcessMessage: qsigshare: Valid %s signature share accepted from %s for block %s. Total signatures for this block: %d\n",
                fIsLateTipShare ? "late-tip" : "proposal", msg.collateralOutpoint.ToString(), msg.blockHash.ToString(), totalSigs);

            // Relay the QUORUMSIGSHARE message to all other peers
            connman.ForEachNode([&msg, pfrom, &connman](CNode* pnode) {
                if (pnode == pfrom || !pnode->fSuccessfullyConnected || pnode->fDisconnect || pnode->fFeeler || pnode->fPauseSend) {
                    return;
                }
                connman.PushMessage(pnode, CNetMsgMaker(pnode->GetSendVersion()).Make(NetMsgType::QUORUMSIGSHARE, msg));
            });
            if (!fIsLateTipShare) {
                TryFinalizeProposedBlockIfReady(msg.blockHash, connman);
            }
        }
    }

    else if (strCommand == NetMsgType::POSCOORDREQ) {
        if (!pfrom->fWhitelisted) {
            LOCK(cs_p2p_rate);
            const int64_t now = GetTime();
            if (!CheckSlidingRateLimitLocked(mapPeerPoSCoordRate, pfrom->GetId(), now, 15, 32)) {
                return true;
            }
            const std::vector<unsigned char> netGroup = pfrom->addr.GetGroup();
            if (!CheckSlidingRateLimitLocked(mapSubnetPoSCoordRate, netGroup, now, 15, 64)) {
                return true;
            }
        }
        if (vRecv.size() > MAX_BLOCK_SERIALIZED_SIZE + 8192) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        CPoSCoordSignRequestMsg msg;
        try {
            vRecv >> msg;
        } catch (const std::exception& e) {
            LogPrintf("ProcessMessage: poscoordreq: Failed to deserialize request: %s\n", e.what());
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        if (!msg.block.IsProofOfStake() || msg.block.nVersion < 12 || !msg.targetCoordinator.IsValid() ||
            msg.vchStakerAuthSig.empty() || msg.vchStakerAuthSig.size() > 512 ||
            msg.block.vtx.size() < 2 || msg.block.vtx[1].vin.empty()) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }
        {
            CValidationState stateHdr;
            if (!CheckBlockHeader(msg.block, stateHdr, false) ||
                GetBlockWeight(msg.block) > MAX_BLOCK_WEIGHT ||
                ::GetSerializeSize(msg.block, SER_NETWORK, PROTOCOL_VERSION) > MAX_BLOCK_SERIALIZED_SIZE) {
                LOCK(cs_main);
                Misbehaving(pfrom->GetId(), 20);
                return true;
            }
        }

        const Consensus::Params& consensus = Params().GetConsensus();
        const uint256 reqHash = ComputePoSCoordRequestHash(msg.block, msg.targetCoordinator);
        const COutPoint& stakePrevout = msg.block.vtx[1].vin[0].prevout;

        bool fAlreadySeen = false;
        CPoSCoordSigEntry cachedResp;
        bool fHaveCachedResp = false;
        bool fStakeQuotaExceeded = false;
        {
            LOCK(cs_pos_coord_sigs);
            RecordPeerKnownHashLocked(mapPeerKnownPoSCoordReqs, pfrom->GetId(), reqHash);
            fAlreadySeen = (mapSeenPoSCoordReqs.count(reqHash) > 0);
            auto itResp = mapPoSCoordSigs.find(reqHash);
            if (itResp != mapPoSCoordSigs.end()) {
                cachedResp = itResp->second;
                fHaveCachedResp = true;
            }
            if (!fAlreadySeen && hashSeenStakeCoordParent == msg.block.hashPrevBlock) {
                auto itStake = mapSeenStakeCoordReqs.find(stakePrevout);
                if (itStake != mapSeenStakeCoordReqs.end() && itStake->second.size() >= 2 && itStake->second.count(reqHash) == 0) {
                    fStakeQuotaExceeded = true;
                }
            }
        }
        if (fAlreadySeen) {
            if (fHaveCachedResp) {
                bool fAllowCachedReply = pfrom->fWhitelisted;
                if (!fAllowCachedReply) {
                    LOCK(cs_p2p_rate);
                    fAllowCachedReply = CheckSlidingRateLimitLocked(mapPeerProposeReplyRate, std::make_pair(pfrom->GetId(), reqHash), GetTime(), 2, 1);
                }
                if (fAllowCachedReply) {
                    CPoSCoordSignResponseMsg respMsg;
                    respMsg.reqHash = reqHash;
                    respMsg.coordinatorPubKey = cachedResp.coordinatorPubKey;
                    respMsg.vAdamVRFProof = cachedResp.vAdamVRFProof;
                    respMsg.vAdamCoordinatorSig = cachedResp.vAdamCoordinatorSig;
                    connman.PushMessage(pfrom, CNetMsgMaker(pfrom->GetSendVersion()).Make(NetMsgType::POSCOORDSIG, respMsg));
                }
            }
            return true;
        }
        if (fStakeQuotaExceeded) {
            return true;
        }

        CBlockIndex* pindexPrev = nullptr;
        int nProposalHeight = 0;
        bool enableP2PKH = false;
        uint256 adamSeed;
        {
            LOCK(cs_main);
            auto mi = mapBlockIndex.find(msg.block.hashPrevBlock);
            if (mi != mapBlockIndex.end()) {
                pindexPrev = mi->second;
            }
            if (!pindexPrev || pindexPrev != chainActive.Tip() || !pcoinsTip || pcoinsTip->GetBestBlock() != msg.block.hashPrevBlock) {
                return true;
            }
            nProposalHeight = pindexPrev->nHeight + 1;
            if (consensus.NetworkUpgradeActive(nProposalHeight, Consensus::UPGRADE_MODELD) && msg.block.nVersion != 12) {
                Misbehaving(pfrom->GetId(), 20);
                return true;
            }
            enableP2PKH = consensus.NetworkUpgradeActive(nProposalHeight, Consensus::UPGRADE_MODELD);

            CValidationState stateTime;
            if (!CheckBlockTime(msg.block, stateTime, pindexPrev) ||
                (!Params().IsRegTestNet() && msg.block.GetBlockTime() < pindexPrev->GetBlockTime() + consensus.nTargetSpacing)) {
                int nTimeDoS = 0;
                if (stateTime.GetRejectReason() != "time-too-new" && stateTime.IsInvalid(nTimeDoS) && nTimeDoS > 0) {
                    Misbehaving(pfrom->GetId(), nTimeDoS);
                }
                return true;
            }

            // Validate deterministic targetCoordinator BEFORE PoS kernel and staker BLS auth pairing
            adamSeed = GetAdamSeed(pindexPrev);
            const int64_t nBlockTimeDiff = std::max<int64_t>(0, msg.block.GetBlockTime() - pindexPrev->GetBlockTime());
            std::vector<CPubKey> vExpectedMiners;
            std::vector<CPubKey> vStandbyMiners;
            CPubKey expectedCoordinator;
            bool fValidTargetCoordinator = false;
            if (SelectAdamNodes(adamSeed, consensus, vExpectedMiners, expectedCoordinator, nProposalHeight, pcoinsTip, &vStandbyMiners, pindexPrev)) {
                if (msg.targetCoordinator == expectedCoordinator) {
                    fValidTargetCoordinator = true;
                } else if (nBlockTimeDiff >= ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS) {
                    const std::map<CPubKey, std::vector<unsigned char>> emptySolutions;
                    const std::vector<CPubKey>& vFbMiners = !vExpectedMiners.empty()
                        ? vExpectedMiners : msg.block.vAdamMiners;
                    const std::vector<CPubKey> vFbCoords = GetAdamFallbackCoordinatorCandidates(
                        nProposalHeight, expectedCoordinator, vFbMiners, pindexPrev, pcoinsTip);
                    CPubKey activeFallback, prevFallback;
                    int rotationIndex = 0;
                    if (GetAdamFallbackCoordinatorForSlot(adamSeed, nProposalHeight, nBlockTimeDiff, vFbCoords, emptySolutions, activeFallback, prevFallback, rotationIndex, pindexPrev) &&
                        (msg.targetCoordinator == activeFallback || msg.targetCoordinator == prevFallback)) {
                        fValidTargetCoordinator = true;
                    }
                }
            }
            if (!fValidTargetCoordinator) {
                LogPrintf("ProcessMessage: poscoordreq: Target coordinator %s is not valid for height %d (t+%ds)\n",
                    msg.targetCoordinator.GetID().ToString(), nProposalHeight, (int)nBlockTimeDiff);
                Misbehaving(pfrom->GetId(), 10);
                return true;
            }

            std::string strPoSError;
            if (!CheckWork(msg.block, pindexPrev) ||
                !CheckProofOfStake(msg.block, strPoSError, pindexPrev, pcoinsTip)) {
                LogPrint(BCLog::MASTERNODE, "ProcessMessage: poscoordreq: Early PoS kernel/work check failed on height %d (%s)\n",
                         nProposalHeight, strPoSError);
                return true;
            }
        }

        if (!HasExactBLSSignedDataEncoding(msg.vchStakerAuthSig) ||
            !VerifyPoSCoordRequestAuth(msg.block, reqHash, msg.vchStakerAuthSig, enableP2PKH, nProposalHeight)) {
            LogPrintf("ProcessMessage: poscoordreq: Invalid staker auth signature on req %s\n", reqHash.ToString());
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        {
            LOCK(cs_pos_coord_sigs);
            if (hashSeenStakeCoordParent != msg.block.hashPrevBlock) {
                hashSeenStakeCoordParent = msg.block.hashPrevBlock;
                mapSeenStakeCoordReqs.clear();
            } else if (mapSeenStakeCoordReqs.count(stakePrevout) == 0 && mapSeenStakeCoordReqs.size() >= 1024) {
                return true;
            }
            auto& seenSet = mapSeenStakeCoordReqs[stakePrevout];
            if (seenSet.size() >= 2 && seenSet.count(reqHash) == 0) {
                return true;
            }
            seenSet.insert(reqHash);
        }

        CKey coordKey;
        CBLSSecretKey blsKey;
        bool fOpOnly = false;
        const bool fLocalTargetCoord = ResolveLocalSigningKey(msg.targetCoordinator, nullptr, nProposalHeight, coordKey, blsKey, fOpOnly, pindexPrev) && blsKey.IsValid();

        bool fDraftValid = false;
        bool fPreConnectFailed = false;
        CPoSKernelScore candScore;
        bool fHaveCandScore = false;
        {
            LOCK(cs_main);
            if (!pindexPrev || pindexPrev != chainActive.Tip() || !pcoinsTip || pcoinsTip->GetBestBlock() != msg.block.hashPrevBlock) {
                return true;
            }

            CValidationState state;
            if (!CheckBlock(msg.block, state, false, true, false, pcoinsTip) ||
                !ContextualCheckBlock(msg.block, state, pindexPrev)) {
                fPreConnectFailed = true;
            } else if (pcoinsTip->HaveInputs(msg.block.vtx[1])) {
                CCoinsViewCache viewNew(pcoinsTip);
                const uint256 draftBlockHash = msg.block.GetHash();
                CBlockIndex indexDummy(msg.block);
                indexDummy.phashBlock = &draftBlockHash;
                indexDummy.pprev = pindexPrev;
                indexDummy.nHeight = nProposalHeight;
                if (ConnectBlock(msg.block, state, &indexDummy, viewNew, true, true)) {
                    fDraftValid = true;
                    if (fLocalTargetCoord && GetPoSCoordAuctionWindowMs() > 0) {
                        fHaveCandScore = ComputeBlockPoSKernelScore(msg.block, pindexPrev, pcoinsTip, candScore);
                    }
                }
            } else {
                state.DoS(0, false, REJECT_INVALID, "bad-pos-missing-inputs");
            }
            if (!fDraftValid) {
                int nDoS = 0;
                if (fPreConnectFailed &&
                    state.GetRejectReason() != "time-too-new" &&
                    state.GetRejectReason() != "bad-cb-payee" &&
                    state.IsInvalid(nDoS) && nDoS > 0) {
                    Misbehaving(pfrom->GetId(), std::min(nDoS, 20));
                }
                LogPrintf("ProcessMessage: poscoordreq: Draft PoS block validation failed on height %d (%s)\n",
                    nProposalHeight, FormatStateMessage(state));
                return true;
            }
        }

        if (!RecordSeenPoSCoordReq(reqHash, msg.targetCoordinator, msg.block, adamSeed)) {
            return true;
        }

        // Relay verified POSCOORDREQ across P2P to eligible peers not known to have it
        connman.ForEachNode([&msg, &reqHash, pfrom, &connman](CNode* pnode) {
            if (pnode == pfrom || !pnode->fSuccessfullyConnected || pnode->fDisconnect || pnode->fFeeler || pnode->fPauseSend) {
                return;
            }
            {
                LOCK(cs_pos_coord_sigs);
                if (PeerKnowsHashLocked(mapPeerKnownPoSCoordReqs, pnode->GetId(), reqHash)) {
                    return;
                }
                RecordPeerKnownHashLocked(mapPeerKnownPoSCoordReqs, pnode->GetId(), reqHash);
            }
            connman.PushMessage(pnode, CNetMsgMaker(pnode->GetSendVersion()).Make(NetMsgType::POSCOORDREQ, msg));
        });

        if (!fLocalTargetCoord) {
            return true;
        }
        struct LocalCoordKeyGuard {
            CKey& k;
            CBLSSecretKey& b;
            ~LocalCoordKeyGuard() {
                k = CKey();
                b.Reset();
            }
        } localCoordKeyGuard{coordKey, blsKey};

        if (GetPoSCoordAuctionWindowMs() > 0) {
            if (!fHaveCandScore) {
                LogPrint(BCLog::MASTERNODE, "ProcessMessage: poscoordreq: Failed to compute PoS kernel score for req %s on height %d\n",
                         reqHash.ToString(), nProposalHeight);
                return true;
            }
            if (!SubmitPoSCoordAuctionCandidate(
                    msg.block, reqHash, msg.targetCoordinator, adamSeed, nProposalHeight,
                    coordKey, blsKey, fOpOnly, candScore, /*fIsLocal=*/false)) {
                LogPrintf("ProcessMessage: poscoordreq: Declining req %s for coordinator %s (auction closed or slot already committed on parent %s)\n",
                    reqHash.ToString(), msg.targetCoordinator.GetID().ToString(), msg.block.hashPrevBlock.ToString());
            }
            return true;
        }

        RemoteCoordinatorProposalGuard coordSlotGuard;
        if (!coordSlotGuard.Acquire(msg.block.hashPrevBlock, msg.targetCoordinator, reqHash)) {
            LogPrintf("ProcessMessage: poscoordreq: Declining req %s for coordinator %s (slot already in-flight or committed on parent %s)\n",
                reqHash.ToString(), msg.targetCoordinator.GetID().ToString(), msg.block.hashPrevBlock.ToString());
            return true;
        }

        CBlock signedDraft = msg.block;
        signedDraft.vAdamVRFProof.clear();
        signedDraft.vAdamCoordinatorSig.clear();
        if (!SignAdamOrDip3(adamSeed, coordKey, blsKey, fOpOnly, signedDraft.vAdamVRFProof, GetBLSDomainTag(BLSDomain::ADAM_VRF)) ||
            !SignAdamOrDip3(signedDraft.GetHash(), coordKey, blsKey, fOpOnly, signedDraft.vAdamCoordinatorSig, GetBLSDomainTag(BLSDomain::ADAM_COORD))) {
            return true;
        }

        {
            LOCK(cs_main);
            if (chainActive.Tip() != pindexPrev) {
                return true;
            }
            CValidationState state;
            if (!TestBlockValidity(state, signedDraft, pindexPrev, false, true)) {
                LogPrintf("ProcessMessage: poscoordreq: TestBlockValidity failed after attaching coordinator proofs (%s)\n",
                    FormatStateMessage(state));
                return true;
            }
        }

        coordSlotGuard.MarkProduced();

        {
            LOCK(cs_pos_coord_sigs);
            RecordPoSCoordSigLocked(reqHash, {msg.targetCoordinator, signedDraft.vAdamVRFProof, signedDraft.vAdamCoordinatorSig});
        }

        CPoSCoordSignResponseMsg respMsg;
        respMsg.reqHash = reqHash;
        respMsg.coordinatorPubKey = msg.targetCoordinator;
        respMsg.vAdamVRFProof = std::move(signedDraft.vAdamVRFProof);
        respMsg.vAdamCoordinatorSig = std::move(signedDraft.vAdamCoordinatorSig);

        LogPrintf("ProcessMessage: poscoordreq: Co-signed cooperative PoS block request %s for height %d as coordinator %s\n",
            reqHash.ToString(), nProposalHeight, msg.targetCoordinator.GetID().ToString());

        connman.ForEachNode([&respMsg, &connman](CNode* pnode) {
            if (!pnode->fSuccessfullyConnected || pnode->fDisconnect || pnode->fFeeler || pnode->fPauseSend) {
                return;
            }
            connman.PushMessage(pnode, CNetMsgMaker(pnode->GetSendVersion()).Make(NetMsgType::POSCOORDSIG, respMsg));
        });
    }

    else if (strCommand == NetMsgType::POSCOORDSIG) {
        CPoSCoordSignResponseMsg msg;
        try {
            vRecv >> msg;
        } catch (const std::exception& e) {
            LogPrintf("ProcessMessage: poscoordsig: Failed to deserialize response: %s\n", e.what());
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        if (msg.reqHash.IsNull() || !msg.coordinatorPubKey.IsValid() ||
            msg.vAdamVRFProof.empty() || msg.vAdamVRFProof.size() > 512 ||
            msg.vAdamCoordinatorSig.empty() || msg.vAdamCoordinatorSig.size() > 512) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        if (!pfrom->fWhitelisted) {
            LOCK(cs_p2p_rate);
            if (!CheckSlidingRateLimitLocked(mapPeerPoSCoordSigRate, pfrom->GetId(), GetTime(), 15, 16)) {
                return true;
            }
        }

        CSeenPoSCoordReqEntry reqEntry;
        {
            LOCK(cs_pos_coord_sigs);
            if (mapPoSCoordSigs.count(msg.reqHash) > 0) {
                return true;
            }
            auto itReq = mapSeenPoSCoordReqs.find(msg.reqHash);
            if (itReq == mapSeenPoSCoordReqs.end()) {
                return true;
            }
            reqEntry = itReq->second;
        }

        if (msg.coordinatorPubKey != reqEntry.targetCoordinator || reqEntry.adamSeed.IsNull()) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        if (!HasExactBLSSignedDataEncoding(msg.vAdamVRFProof) ||
            !HasExactBLSSignedDataEncoding(msg.vAdamCoordinatorSig)) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        CBlockHeader signedHeader = reqEntry.draftHeader;
        signedHeader.vAdamVRFProof = msg.vAdamVRFProof;
        signedHeader.vAdamCoordinatorSig = msg.vAdamCoordinatorSig;
        const uint256 signedHeaderHash = signedHeader.GetHash();

        const CBlockIndex* pindexPrevSig = nullptr;
        int nCoordSigHeight = -1;
        {
            LOCK(cs_main);
            auto mi = mapBlockIndex.find(signedHeader.hashPrevBlock);
            if (mi != mapBlockIndex.end() && mi->second) {
                pindexPrevSig = mi->second;
                nCoordSigHeight = pindexPrevSig->nHeight + 1;
            }
        }
        CBLSPubKey vrfBlsPk, coordBlsPk;
        if (!VerifyAdamVRFProof(reqEntry.adamSeed, msg.vAdamVRFProof, reqEntry.targetCoordinator, nCoordSigHeight, pindexPrevSig) ||
            !VerifyAdamCoordinatorSig(signedHeader, reqEntry.targetCoordinator, &signedHeaderHash, nCoordSigHeight, pindexPrevSig) ||
            !ExtractBLSPubKeyFromSignedData(msg.vAdamVRFProof, vrfBlsPk) ||
            !ExtractBLSPubKeyFromSignedData(msg.vAdamCoordinatorSig, coordBlsPk) ||
            vrfBlsPk != coordBlsPk) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        bool fInserted = false;
        {
            LOCK(cs_pos_coord_sigs);
            if (mapPoSCoordSigs.count(msg.reqHash) == 0 && mapSeenPoSCoordReqs.count(msg.reqHash) > 0) {
                RecordPoSCoordSigLocked(msg.reqHash, {msg.coordinatorPubKey, msg.vAdamVRFProof, msg.vAdamCoordinatorSig});
                fInserted = true;
            }
        }

        if (fInserted) {
            NotifyPoSCoordSigArrived();
            connman.ForEachNode([&msg, pfrom, &connman](CNode* pnode) {
                if (pnode == pfrom || !pnode->fSuccessfullyConnected || pnode->fDisconnect || pnode->fFeeler || pnode->fPauseSend) {
                    return;
                }
                connman.PushMessage(pnode, CNetMsgMaker(pnode->GetSendVersion()).Make(NetMsgType::POSCOORDSIG, msg));
            });
        }
    }

    else if (strCommand == NetMsgType::SHMNOFFER) {
        if (pfrom->nVersion < SHMN_OFFER_PROTO_VERSION || GetBoolArg("-blocksonly", false)) {
            return true;
        }
        if (!pfrom->fWhitelisted) {
            LOCK(cs_p2p_rate);
            if (!CheckSlidingRateLimitLocked(mapPeerShmnOfferRate, pfrom->GetId(), GetTime(), 60, 10)) {
                LogPrint(BCLog::NET, "ProcessMessage: shmnoffer rate limit exceeded peer=%d\n", pfrom->GetId());
                return true;
            }
        }
        if (vRecv.size() > sharedmn::MAX_OFFER_SERIALIZED_SIZE) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        sharedmn::CSharedMNOffer offer;
        try {
            vRecv >> offer;
        } catch (const std::exception& e) {
            LogPrintf("ProcessMessage: shmnoffer: Failed to deserialize offer from peer=%d: %s\n", pfrom->GetId(), e.what());
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }
        if (!vRecv.empty()) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        const uint256 offerId = offer.GetId();
        pfrom->AddInventoryKnown(CInv(MSG_SHMN_OFFER, offerId));

        if (sharedmn::g_sharedMNOffers.HaveOffer(offerId)) {
            return true;
        }

        const int64_t nNow = GetAdjustedTime();
        std::string strErr;
        bool fTransient = false;
        if (!sharedmn::CheckOfferContextFree(offer, nNow, strErr, &fTransient)) {
            LogPrintf("ProcessMessage: shmnoffer: Invalid offer %s from peer=%d: %s\n", offerId.ToString(), pfrom->GetId(), strErr);
            if (!fTransient) {
                LOCK(cs_main);
                Misbehaving(pfrom->GetId(), 20);
            }
            return true;
        }
        if (IsInitialBlockDownload()) {
            return true;
        }

        sharedmn::OfferAddResult addRes = sharedmn::OfferAddResult::INVALID;
        {
            LOCK(cs_main);
            if (!pcoinsTip) {
                return true;
            }
            addRes = sharedmn::g_sharedMNOffers.AddOffer(offer, sharedmn::OfferSource::P2P, *pcoinsTip,
                                                         std::max(0, chainActive.Height()), nNow, strErr,
                                                         /*fAlreadyCheckedContextFree=*/true);
        }
        if (addRes == sharedmn::OfferAddResult::TRANSIENT) {
            LogPrintf("ProcessMessage: shmnoffer: Transient check failed for offer %s from peer=%d: %s\n",
                      offerId.ToString(), pfrom->GetId(), strErr);
            if (!pfrom->fWhitelisted) {
                bool fPenalize = false;
                {
                    LOCK(cs_p2p_rate);
                    fPenalize = !CheckSlidingRateLimitLocked(mapPeerShmnOfferTransientRate, pfrom->GetId(), GetTime(), 60, SHMN_OFFER_MAX_TRANSIENT_PER_WINDOW);
                }
                if (fPenalize) {
                    LOCK(cs_main);
                    Misbehaving(pfrom->GetId(), 10);
                }
            }
            return true;
        }
        if (addRes == sharedmn::OfferAddResult::INVALID) {
            LogPrintf("ProcessMessage: shmnoffer: Contextual check failed for offer %s from peer=%d: %s\n",
                      offerId.ToString(), pfrom->GetId(), strErr);
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }
        if (addRes == sharedmn::OfferAddResult::ADDED || addRes == sharedmn::OfferAddResult::REPLACED) {
            sharedmn::PersistSharedMNOffersToDisk();
            RelaySharedMNOffer(offerId, connman, pfrom->GetId());
            uiInterface.NotifySharedMNOfferChanged();
        }
    }

    else if (strCommand == NetMsgType::SHMNJOIN) {
        if (pfrom->nVersion < SHMN_JOIN_PROTO_VERSION || GetBoolArg("-blocksonly", false)) {
            return true;
        }
        if (!pfrom->fWhitelisted) {
            LOCK(cs_p2p_rate);
            if (!CheckSlidingRateLimitLocked(mapPeerShmnJoinRate, pfrom->GetId(), GetTime(), 60, 20)) {
                LogPrint(BCLog::NET, "ProcessMessage: shmnjoin rate limit exceeded peer=%d\n", pfrom->GetId());
                return true;
            }
        }
        if (vRecv.size() > sharedmn::MAX_JOIN_SERIALIZED_SIZE) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        sharedmn::CSharedMNJoinRequest req;
        try {
            vRecv >> req;
        } catch (const std::exception& e) {
            LogPrintf("ProcessMessage: shmnjoin: Failed to deserialize join request from peer=%d: %s\n", pfrom->GetId(), e.what());
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }
        if (!vRecv.empty()) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        const uint256 joinId = req.GetId();
        pfrom->AddInventoryKnown(CInv(MSG_SHMN_JOIN, joinId));

        if (sharedmn::g_sharedMNOffers.HaveJoinRequest(joinId)) {
            return true;
        }

        const int64_t nNow = GetAdjustedTime();
        std::string strErr;
        bool fTransient = false;
        if (!sharedmn::CheckJoinRequestContextFree(req, nNow, strErr, &fTransient)) {
            LogPrintf("ProcessMessage: shmnjoin: Invalid join request %s from peer=%d: %s\n", joinId.ToString(), pfrom->GetId(), strErr);
            if (!fTransient) {
                LOCK(cs_main);
                Misbehaving(pfrom->GetId(), 20);
            }
            return true;
        }
        if (IsInitialBlockDownload()) {
            return true;
        }

        sharedmn::OfferAddResult addRes = sharedmn::OfferAddResult::INVALID;
        {
            LOCK(cs_main);
            if (!pcoinsTip) {
                return true;
            }
            addRes = sharedmn::g_sharedMNOffers.AddJoinRequest(req, sharedmn::OfferSource::P2P, *pcoinsTip,
                                                               std::max(0, chainActive.Height()), nNow, strErr,
                                                               /*fAlreadyCheckedContextFree=*/true);
        }
        if (addRes == sharedmn::OfferAddResult::TRANSIENT) {
            LogPrint(BCLog::NET, "ProcessMessage: shmnjoin: Transient check failed for %s from peer=%d: %s\n",
                     joinId.ToString(), pfrom->GetId(), strErr);
            if (!pfrom->fWhitelisted) {
                bool fPenalize = false;
                {
                    LOCK(cs_p2p_rate);
                    fPenalize = !CheckSlidingRateLimitLocked(mapPeerShmnJoinTransientRate, pfrom->GetId(), GetTime(), 60, SHMN_JOIN_MAX_TRANSIENT_PER_WINDOW);
                }
                if (fPenalize) {
                    LOCK(cs_main);
                    Misbehaving(pfrom->GetId(), 10);
                }
            }
            return true;
        }
        if (addRes == sharedmn::OfferAddResult::INVALID) {
            LogPrintf("ProcessMessage: shmnjoin: Contextual check failed for %s from peer=%d: %s\n",
                      joinId.ToString(), pfrom->GetId(), strErr);
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }
        if (addRes == sharedmn::OfferAddResult::ADDED || addRes == sharedmn::OfferAddResult::REPLACED) {
            sharedmn::PersistSharedMNOffersToDisk();
            RelaySharedMNJoinRequest(joinId, connman, pfrom->GetId());
            uiInterface.NotifySharedMNOfferChanged();
        }
    }

    else if (strCommand == NetMsgType::SHMNOFFERCANCEL) {
        if (pfrom->nVersion < SHMN_JOIN_PROTO_VERSION || GetBoolArg("-blocksonly", false)) {
            return true;
        }
        if (!pfrom->fWhitelisted) {
            LOCK(cs_p2p_rate);
            if (!CheckSlidingRateLimitLocked(mapPeerShmnCancelRate, pfrom->GetId(), GetTime(), 60, 10)) {
                LogPrint(BCLog::NET, "ProcessMessage: shmnocancel rate limit exceeded peer=%d\n", pfrom->GetId());
                return true;
            }
        }
        if (vRecv.size() > sharedmn::MAX_CANCEL_SERIALIZED_SIZE) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        sharedmn::CSharedMNOfferCancel cancel;
        try {
            vRecv >> cancel;
        } catch (const std::exception& e) {
            LogPrintf("ProcessMessage: shmnocancel: Failed to deserialize cancel from peer=%d: %s\n", pfrom->GetId(), e.what());
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }
        if (!vRecv.empty()) {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }

        const uint256 cancelId = cancel.GetId();
        pfrom->AddInventoryKnown(CInv(MSG_SHMN_OFFER_CANCEL, cancelId));

        if (sharedmn::g_sharedMNOffers.HaveCancel(cancelId)) {
            return true;
        }

        const int64_t nNow = GetAdjustedTime();
        std::string strErr;
        bool fTransient = false;
        if (!sharedmn::CheckOfferCancelContextFree(cancel, nNow, strErr, &fTransient)) {
            LogPrintf("ProcessMessage: shmnocancel: Invalid cancel %s from peer=%d: %s\n", cancelId.ToString(), pfrom->GetId(), strErr);
            if (!fTransient) {
                LOCK(cs_main);
                Misbehaving(pfrom->GetId(), 20);
            }
            return true;
        }
        const sharedmn::OfferAddResult addRes = sharedmn::g_sharedMNOffers.CancelOffer(
            cancel, sharedmn::OfferSource::P2P, nNow, strErr, /*fAlreadyCheckedContextFree=*/true);
        if (addRes == sharedmn::OfferAddResult::INVALID) {
            LogPrintf("ProcessMessage: shmnocancel: Rejected cancel %s from peer=%d: %s\n", cancelId.ToString(), pfrom->GetId(), strErr);
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
            return true;
        }
        if (addRes == sharedmn::OfferAddResult::ADDED) {
            sharedmn::PersistSharedMNOffersToDisk();
            RelaySharedMNOfferCancel(cancelId, connman, pfrom->GetId());
            uiInterface.NotifySharedMNOfferChanged();
        }
    }

    else if (strCommand == NetMsgType::REJECT) {
        try {
            std::string strMsg;
            unsigned char ccode;
            std::string strReason;
            vRecv >> LIMITED_STRING(strMsg, CMessageHeader::COMMAND_SIZE) >> ccode >> LIMITED_STRING(strReason, MAX_REJECT_MESSAGE_LENGTH);

            std::ostringstream ss;
            ss << strMsg << " code " << itostr(ccode) << ": " << strReason;

            if (strMsg == NetMsgType::BLOCK || strMsg == NetMsgType::TX) {
                uint256 hash;
                vRecv >> hash;
                ss << ": hash " << hash.ToString();
            }
            LogPrint(BCLog::NET, "Reject %s\n", SanitizeString(ss.str()));
        } catch (const std::ios_base::failure& e) {
            // Avoid feedback loops by preventing reject messages from triggering a new reject message.
            LogPrint(BCLog::NET, "Unparseable reject message received\n");
        }
    } else {
        // Ignore unknown commands for extensibility (including retired spork/getsporks from unupgraded peers)
        LogPrint(BCLog::NET, "Unknown command \"%s\" from peer=%d\n", SanitizeString(strCommand), pfrom->id);
    }


    return true;
}

int ActiveProtocol()
{
    return MIN_PEER_PROTO_VERSION;
}

bool ProcessMessages(CNode* pfrom, CConnman& connman, std::atomic<bool>& interruptMsgProc)
{
    // Message format
    //  (4) message start
    //  (12) command
    //  (4) size
    //  (4) checksum
    //  (x) data
    //
    bool fMoreWork = false;

    if (!pfrom->vRecvGetData.empty())
        ProcessGetData(pfrom, connman, interruptMsgProc);

    if (pfrom->fDisconnect)
        return false;

    // this maintains the order of responses
    if (!pfrom->vRecvGetData.empty()) return true;

    // Don't bother if send buffer is too full to respond anyway
    if (pfrom->fPauseSend)
        return false;

    std::list<CNetMessage> msgs;
    {
        LOCK(pfrom->cs_vProcessMsg);
        if (pfrom->vProcessMsg.empty()) {
            pfrom->fPauseRecv = false;
            return false;
        }
        // Just take one message
        msgs.splice(msgs.begin(), pfrom->vProcessMsg, pfrom->vProcessMsg.begin());
        pfrom->nProcessQueueSize -= msgs.front().vRecv.size() + CMessageHeader::HEADER_SIZE;
        pfrom->fPauseRecv = pfrom->nProcessQueueSize > connman.GetReceiveFloodSize();
        fMoreWork = !pfrom->vProcessMsg.empty();
    }
    CNetMessage& msg(msgs.front());

    msg.SetVersion(pfrom->GetRecvVersion());
    // Scan for message start
    if (memcmp(msg.hdr.pchMessageStart, Params().MessageStart(), MESSAGE_START_SIZE) != 0) {
        LogPrintf("PROCESSMESSAGE: INVALID MESSAGESTART %s peer=%d\n", SanitizeString(msg.hdr.GetCommand()), pfrom->id);
        pfrom->fDisconnect = true;
        return false;
    }

    // Read header
    CMessageHeader& hdr = msg.hdr;
    if (!hdr.IsValid(Params().MessageStart())) {
        LogPrintf("PROCESSMESSAGE: ERRORS IN HEADER %s peer=%d\n", SanitizeString(hdr.GetCommand()), pfrom->id);
        return fMoreWork;
    }
    std::string strCommand = hdr.GetCommand();

    // Message size
    unsigned int nMessageSize = hdr.nMessageSize;

        // Checksum (skipped for BIP324 AEAD-authenticated v2 packets)
        CDataStream& vRecv = msg.vRecv;
        if (!msg.fValidatedChecksum) {
            uint256 hash = Hash(vRecv.begin(), vRecv.begin() + nMessageSize);
            if (memcmp(hash.begin(), hdr.pchChecksum, CMessageHeader::CHECKSUM_SIZE) != 0)
            {
                LogPrintf("%s(%s, %u bytes): CHECKSUM ERROR expected %s was %s\n", __func__,
                   SanitizeString(strCommand), nMessageSize,
                   HexStr(hash.begin(), hash.begin()+CMessageHeader::CHECKSUM_SIZE),
                   HexStr(hdr.pchChecksum, hdr.pchChecksum+CMessageHeader::CHECKSUM_SIZE));
                return fMoreWork;
            }
        }

    // Process message
    bool fRet = false;
    try {
        fRet = ProcessMessage(pfrom, strCommand, vRecv, msg.nTime, connman, interruptMsgProc);
        if (interruptMsgProc)
            return false;
        if (!pfrom->vRecvGetData.empty())
            fMoreWork = true;
    } catch (const std::ios_base::failure& e) {
        {
            LOCK(cs_main);
            Misbehaving(pfrom->GetId(), 20);
        }
        connman.PushMessage(pfrom, CNetMsgMaker(INIT_PROTO_VERSION).Make(NetMsgType::REJECT, strCommand, REJECT_MALFORMED, std::string("error parsing message")));
        if (strstr(e.what(), "end of data")) {
            // Allow exceptions from under-length message on vRecv
            LogPrintf("ProcessMessages(%s, %u bytes): Exception '%s' caught, normally caused by a message being shorter than its stated length\n", SanitizeString(strCommand), nMessageSize, e.what());
        } else if (strstr(e.what(), "size too large")) {
            // Allow exceptions from over-long size
            LogPrintf("ProcessMessages(%s, %u bytes): Exception '%s' caught\n", SanitizeString(strCommand), nMessageSize, e.what());
        } else {
            PrintExceptionContinue(&e, "ProcessMessages()");
        }
    } catch (const std::exception& e) {
        PrintExceptionContinue(&e, "ProcessMessages()");
    } catch (...) {
        PrintExceptionContinue(NULL, "ProcessMessages()");
    }

    if (!fRet)
        LogPrintf("ProcessMessage(%s, %u bytes) FAILED peer=%d\n", SanitizeString(strCommand), nMessageSize, pfrom->id);

    return fMoreWork;
}


bool SendMessages(CNode* pto, CConnman& connman, std::atomic<bool>& interruptMsgProc)
{
    {
        // Don't send anything until the version handshake is complete
        if (!pto->fSuccessfullyConnected || pto->fDisconnect)
            return true;

        // If we get here, the outgoing message serialization version is set and can't change.
        CNetMsgMaker msgMaker(pto->GetSendVersion());

        if (!pto->fSentCmpct) {
            bool fHighBandwidth = true;
            uint64_t nVersion = (pto->nServices & NODE_WITNESS) ? 2 : 1;
            connman.PushMessage(pto, msgMaker.Make(NetMsgType::SENDCMPCT, fHighBandwidth, nVersion));
            pto->fSentCmpct = true;
        }

        //
        // Message: ping
        //
        bool pingSend = false;
        if (pto->fPingQueued) {
            // RPC ping request by user
            pingSend = true;
        }
        if (pto->nPingNonceSent == 0 && pto->nPingUsecStart + PING_INTERVAL * 1000000 < GetTimeMicros()) {
            // Ping automatically sent as a latency probe & keepalive.
            pingSend = true;
        }
        if (pingSend) {
            uint64_t nonce = 0;
            while (nonce == 0) {
                GetRandBytes((unsigned char*)&nonce, sizeof(nonce));
            }
            pto->fPingQueued = false;
            pto->nPingUsecStart = GetTimeMicros();
            if (pto->nVersion > BIP0031_VERSION) {
                pto->nPingNonceSent = nonce;
                connman.PushMessage(pto, msgMaker.Make(NetMsgType::PING, nonce));
            } else {
                // Peer is too old to support ping command with nonce, pong will never arrive.
                pto->nPingNonceSent = 0;
                connman.PushMessage(pto, msgMaker.Make(NetMsgType::PING));
            }
        }

        TRY_LOCK(cs_main, lockMain); // Acquire cs_main for IsInitialBlockDownload() and CNodeState()
        if (!lockMain)
            return true;

        CNodeState& state = *State(pto->GetId());

        for (const CBlockReject& reject : state.rejects)
            connman.PushMessage(pto, msgMaker.Make(NetMsgType::REJECT, (std::string)NetMsgType::BLOCK, reject.chRejectCode, reject.strRejectReason, reject.hashBlock));
        state.rejects.clear();

        if (state.fShouldBan) {
            state.fShouldBan = false;
            if (pto->fWhitelisted)
                LogPrintf("Warning: not punishing whitelisted peer %s!\n", pto->addr.ToString());
            else {
                pto->fDisconnect = true;
                if (pto->addr.IsLocal())
                    LogPrintf("Warning: not banning local peer %s!\n", pto->addr.ToString());
                else {
                    connman.Ban(pto->addr, BanReasonNodeMisbehaving);
                }
                return true;
            }
        }

        // Address refresh broadcast
        int64_t nNow = GetTimeMicros();
        if (!pto->IsBlockOnlyConn()) {
            if (!IsInitialBlockDownload() && pto->nNextLocalAddrSend < nNow) {
                AdvertiseLocal(pto);
                pto->nNextLocalAddrSend = PoissonNextSend(nNow, AVG_LOCAL_ADDRESS_BROADCAST_INTERVAL);
            }

            //
            // Message: addr / addrv2
            //
            if (pto->nNextAddrSend < nNow) {
                pto->nNextAddrSend = PoissonNextSend(nNow, AVG_ADDRESS_BROADCAST_INTERVAL);
                const bool wantsAddrV2 = pto->m_wants_addrv2.load();
                const int addrSendFlags = wantsAddrV2 ? ADDRV2_FORMAT : 0;
                const char* addrCmd = wantsAddrV2 ? NetMsgType::ADDRV2 : NetMsgType::ADDR;
                std::vector<CAddress> vAddr;
                vAddr.reserve(pto->vAddrToSend.size());
                for (const CAddress& addr : pto->vAddrToSend) {
                    if (!wantsAddrV2 && !addr.IsAddrV1Compatible()) {
                        continue;
                    }
                    if (!pto->addrKnown.contains(addr.GetKey())) {
                        pto->addrKnown.insert(addr.GetKey());
                        vAddr.push_back(addr);
                        // receiver rejects addr messages larger than 1000
                        if (vAddr.size() >= 1000) {
                            connman.PushMessage(pto, msgMaker.Make(addrSendFlags, addrCmd, vAddr));
                            vAddr.clear();
                        }
                    }
                }
                pto->vAddrToSend.clear();
                if (!vAddr.empty())
                    connman.PushMessage(pto, msgMaker.Make(addrSendFlags, addrCmd, vAddr));
            }
        } else {
            pto->vAddrToSend.clear();
        }

        // Start block sync
        if (pindexBestHeader == NULL)
            pindexBestHeader = chainActive.Tip();
        bool fFetch = state.fPreferredDownload || (nPreferredDownload == 0 && !pto->fClient && !pto->fOneShot); // Download if this is a nice peer, or we have no nice peers and this one might do.
        if (fFetch && !pto->fClient && !fImporting && !fReindex && pto->nStartingHeight >= chainActive.Height()) {
            if (!state.fSyncStarted || (state.nLastSyncReqTime > 0 && GetTime() - state.nLastSyncReqTime > 60)) {
                state.fSyncStarted = true;
                state.nLastSyncReqTime = GetTime();
                CBlockIndex* pindexSync = pindexBestHeader ? pindexBestHeader : chainActive.Tip();
                if (pindexSync) {
                    if (Params().HeadersFirstSyncingActive()) {
                        connman.PushMessage(pto, msgMaker.Make(NetMsgType::GETHEADERS, chainActive.GetLocator(pindexSync), UINT256_ZERO));
                    }
                    connman.PushMessage(pto, msgMaker.Make(NetMsgType::GETBLOCKS, chainActive.GetLocator(pindexSync), UINT256_ZERO));
                }
            }
        }

        // Resend wallet transactions that haven't gotten in a block yet
        // Except during reindex, importing and IBD, when old wallet
        // transactions become unconfirmed and spams other nodes.
        if (!fReindex && !fImporting && !IsInitialBlockDownload()) {
            GetMainSignals().Broadcast(&connman);
        }

        //
        // Message: inventory
        //
        std::vector<CInv> vInv;
        std::vector<CInv> vInvWait;
        {
            bool fSendTrickle = pto->fWhitelisted;
            if (pto->nNextInvSend < nNow) {
                fSendTrickle = true;
                pto->nNextInvSend = PoissonNextSend(nNow, AVG_INVENTORY_BROADCAST_INTERVAL);
            }
            LOCK(mempool.cs);
            LOCK(pto->cs_vSend);
            LOCK(pto->cs_inventory);
            vInv.reserve(pto->vInventoryToSend.size());
            vInvWait.reserve(pto->vInventoryToSend.size());
            const bool fBlocksOnly = GetBoolArg("-blocksonly", false) || pto->IsBlockOnlyConn();
            for (const CInv& inv : pto->vInventoryToSend) {
                const bool isTxInv = (inv.type == MSG_TX || inv.type == MSG_WTX);
                const bool isShmnInv = (inv.type == MSG_SHMN_OFFER || inv.type == MSG_SHMN_JOIN || inv.type == MSG_SHMN_OFFER_CANCEL);
                if ((isTxInv || isShmnInv) && fBlocksOnly)
                    continue;
                if ((isTxInv || isShmnInv) && pto->filterInventoryKnown.contains(inv.hash))
                    continue;
                if (isTxInv && pto->minFeeFilter > 0) {
                    bool fFilterOut = false;
                    auto checkFeeFilter = [&](const CTxMemPoolEntry& entry) {
                        if (IsZeroCoinPoWTransaction(entry.GetTx())) {
                            if (pto->minFeeFilter >= Params().GetConsensus().nMaxMoneyOut) {
                                fFilterOut = true;
                            }
                        } else {
                            const CFeeRate txFeeRate(entry.GetFee(), entry.GetTxSize());
                            if (txFeeRate.GetFeePerK() < pto->minFeeFilter) {
                                fFilterOut = true;
                            }
                        }
                    };
                    if (inv.type == MSG_WTX) {
                        const auto& idxWtx = mempool.mapTx.get<index_by_wtxid>();
                        auto itTx = idxWtx.find(inv.hash);
                        if (itTx != idxWtx.end()) {
                            checkFeeFilter(*itTx);
                        }
                    } else {
                        auto itTx = mempool.mapTx.find(inv.hash);
                        if (itTx != mempool.mapTx.end()) {
                            checkFeeFilter(*itTx);
                        }
                    }
                    if (fFilterOut) {
                        continue;
                    }
                }

                // trickle out tx inv to protect privacy
                if (isTxInv && !fSendTrickle) {
                    // 1/4 of tx invs blast to all immediately
                    static uint256 hashSalt;
                    if (hashSalt.IsNull())
                        hashSalt = GetRandHash();
                    uint256 hashRand = inv.hash ^ hashSalt;
                    hashRand = Hash(BEGIN(hashRand), END(hashRand));
                    bool fTrickleWait = ((hashRand & 3) != 0);

                    if (fTrickleWait) {
                        vInvWait.push_back(inv);
                        continue;
                    }
                }

                pto->filterInventoryKnown.insert(inv.hash);

                vInv.push_back(inv);
                if (vInv.size() >= 1000) {
                    connman.PushMessage(pto, msgMaker.Make(NetMsgType::INV, vInv));
                    vInv.clear();
                }
            }
            pto->vInventoryToSend = vInvWait;
        }
        if (!vInv.empty())
            connman.PushMessage(pto, msgMaker.Make(NetMsgType::INV, vInv));

        // Periodically initiate BIP-330 Erlay set reconciliation with outbound full-relay peers
        if (pto->m_txreconciliation.load() && !pto->fInbound && pto->fSuccessfullyConnected &&
            !pto->IsBlockOnlyConn() && !GetBoolArg("-blocksonly", false)) {
            uint16_t setSize = 0;
            uint16_t qCoeff = 0;
            if (g_txreconciliation.MaybeBeginReconciliation(pto->GetId(), nNow, setSize, qCoeff)) {
                connman.PushMessage(pto, msgMaker.Make(NetMsgType::REQRECON, setSize, qCoeff));
            }
        }

        // Periodically send BIP133 feefilter
        if (pto->nNextSendFeefilter < nNow && pto->fSuccessfullyConnected && !pto->IsBlockOnlyConn()) {
            CAmount currentMinFee = GetBoolArg("-blocksonly", false)
                ? Params().GetConsensus().nMaxMoneyOut
                : std::max(::minRelayTxFee.GetFeePerK(),
                           mempool.GetMinFee(std::max<int64_t>(0, GetArg("-maxmempool", DEFAULT_MAX_MEMPOOL_SIZE)) * 1000000).GetFeePerK());
            connman.PushMessage(pto, msgMaker.Make(NetMsgType::FEEFILTER, currentMinFee));
            pto->nNextSendFeefilter = nNow + 600LL * 1000000LL;
        }

        // Detect whether we're stalling
        nNow = GetTimeMicros();
        if (state.nStallingSince && state.nStallingSince < nNow - 1000000 * BLOCK_STALLING_TIMEOUT) {
            // Stalling only triggers when the block download window cannot move. During normal steady state,
            // the download window should be much larger than the to-be-downloaded set of blocks, so disconnection
            // should only happen during initial block download.
            LogPrintf("Peer=%d is stalling block download, disconnecting\n", pto->id);
            pto->fDisconnect = true;
            return true;
        }
        // In case there is a block that has been in flight from this peer for (2 + 0.5 * N) times the block interval
        // (with N the number of validated blocks that were in flight at the time it was requested), disconnect due to
        // timeout. We compensate for in-flight blocks to prevent killing off peers due to our own downstream link
        // being saturated. We only count validated in-flight blocks so peers can't advertise nonexisting block hashes
        // to unreasonably increase our timeout.
        if (state.vBlocksInFlight.size() > 0 && state.vBlocksInFlight.front().nTime < nNow - 500000 * Params().GetConsensus().nTargetSpacing * (4 + state.vBlocksInFlight.front().nValidatedQueuedBefore)) {
            LogPrintf("Timeout downloading block %s from peer=%d, disconnecting\n", state.vBlocksInFlight.front().hash.ToString(), pto->id);
            pto->fDisconnect = true;
            return true;
        }

        //
        // Message: getdata (blocks)
        //
        std::vector<CInv> vGetData;
        if (!pto->fClient && fFetch && state.nBlocksInFlight < MAX_BLOCKS_IN_TRANSIT_PER_PEER) {
            std::vector<CBlockIndex*> vToDownload;
            NodeId staller = -1;
            FindNextBlocksToDownload(pto->GetId(), MAX_BLOCKS_IN_TRANSIT_PER_PEER - state.nBlocksInFlight, vToDownload, staller);
            for (CBlockIndex* pindex : vToDownload) {
                vGetData.push_back(CInv((pto->nServices & NODE_WITNESS) ? MSG_WITNESS_BLOCK : MSG_BLOCK, pindex->GetBlockHash()));
                MarkBlockAsInFlight(pto->GetId(), pindex->GetBlockHash(), pindex);
                LogPrintf("Requesting block %s (%d) peer=%d\n", pindex->GetBlockHash().ToString(),
                    pindex->nHeight, pto->id);
            }
            if (state.nBlocksInFlight == 0 && staller != -1) {
                if (State(staller)->nStallingSince == 0) {
                    State(staller)->nStallingSince = nNow;
                    LogPrint(BCLog::NET, "Stall started peer=%d\n", staller);
                }
            }
        }

        //
        // Message: getdata (non-blocks)
        //
        if (!pto->fClient && !pto->IsBlockOnlyConn() && !fImporting && !fReindex && !IsInitialBlockDownload() &&
            chainActive.Height() >= pto->nStartingHeight) {
            auto itDef = mapPeerDeferredOffers.find(pto->GetId());
            if (itDef != mapPeerDeferredOffers.end()) {
                for (const uint256& offerId : itDef->second) {
                    const CInv offerInv(MSG_SHMN_OFFER, offerId);
                    if (!AlreadyHave(offerInv)) {
                        pto->AskFor(offerInv);
                    }
                }
                mapPeerDeferredOffers.erase(itDef);
            }
            auto itDefC = mapPeerDeferredCancels.find(pto->GetId());
            if (itDefC != mapPeerDeferredCancels.end()) {
                for (const uint256& cancelId : itDefC->second) {
                    const CInv cancelInv(MSG_SHMN_OFFER_CANCEL, cancelId);
                    if (!AlreadyHave(cancelInv)) {
                        pto->AskFor(cancelInv);
                    }
                }
                mapPeerDeferredCancels.erase(itDefC);
            }
            auto itDefJ = mapPeerDeferredJoins.find(pto->GetId());
            if (itDefJ != mapPeerDeferredJoins.end()) {
                for (const uint256& joinId : itDefJ->second) {
                    const CInv joinInv(MSG_SHMN_JOIN, joinId);
                    if (!AlreadyHave(joinInv)) {
                        pto->AskFor(joinInv);
                    }
                }
                mapPeerDeferredJoins.erase(itDefJ);
            }
        }
        while (!pto->mapAskFor.empty() && (*pto->mapAskFor.begin()).first <= nNow) {
            const CInv& inv = (*pto->mapAskFor.begin()).second;
            if (!pto->IsBlockOnlyConn() && !AlreadyHave(inv)) {
                LogPrint(BCLog::NET, "Requesting %s peer=%d\n", inv.ToString(), pto->id);
                CInv sendInv = inv;
                if (sendInv.type == MSG_TX && (pto->nServices & NODE_WITNESS)) {
                    sendInv.type = MSG_WITNESS_TX;
                }
                vGetData.push_back(sendInv);
                if (vGetData.size() >= 1000) {
                    connman.PushMessage(pto, msgMaker.Make(NetMsgType::GETDATA, vGetData));
                    vGetData.clear();
                }
            }
            pto->mapAskFor.erase(pto->mapAskFor.begin());
        }
        if (!vGetData.empty())
            connman.PushMessage(pto, msgMaker.Make(NetMsgType::GETDATA, vGetData));
    }
    return true;
}

std::string CBlockFileInfo::ToString() const
{
    return strprintf("CBlockFileInfo(blocks=%u, size=%u, heights=%u...%u, time=%s...%s)", nBlocks, nSize, nHeightFirst, nHeightLast, DateTimeStrFormat("%Y-%m-%d", nTimeFirst), DateTimeStrFormat("%Y-%m-%d", nTimeLast));
}
