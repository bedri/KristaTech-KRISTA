// Copyright (c) 2009-2024 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "utxo_snapshot.h"

#include "base58.h"
#include "chainparams.h"
#include "coins.h"
#include "crypto/muhash.h"
#include "evo/deterministicmns.h"
#include "evo/rewardledger.h"
#include "hash.h"
#include "index/blockfilterindex.h"
#include "index/coinstatsindex.h"
#include "main.h"
#include "primitives/transaction.h"
#include "script/standard.h"
#include "streams.h"
#include "sync.h"
#include "tinyformat.h"
#include "txdb.h"
#include "txmempool.h"
#include "util.h"
#include "utilstrencodings.h"
#include "version.h"

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <errno.h>
#include <fcntl.h>
#include <map>
#include <sys/stat.h>
#include <unistd.h>
#include <unordered_set>
#include <utility>
#include <vector>

namespace {

static RecursiveMutex cs_assumeutxo;
static std::map<std::pair<int, uint256>, AssumeutxoData> g_trusted_assumeutxo GUARDED_BY(cs_assumeutxo);

struct SnapshotPayload {
    std::vector<std::pair<COutPoint, Coin>> coins;
    dip3::CDeterministicMNList dip3List;
    rewardledger::CRewardLedgerTipMeta rewardMeta;
    std::vector<std::pair<CScript, rewardledger::CAccruedRewardEntry>> rewardEntries;
};

bool VerifyAndReadSnapshotStream(FILE* fp, KristaSnapshotMetadata& metaOut,
                                 SnapshotPayload* payloadOut, bool& fTrustedOut, std::string& errOut)
{
    fTrustedOut = false;
    CAutoFile filein(fp, SER_DISK, CLIENT_VERSION);

    try {
        filein >> metaOut;
    } catch (const std::exception& e) {
        filein.release();
        errOut = std::string("Failed to read snapshot header: ") + e.what();
        return false;
    }

    if (std::memcmp(metaOut.magic, KRISTA_SNAPSHOT_MAGIC, sizeof(KRISTA_SNAPSHOT_MAGIC)) != 0) {
        filein.release();
        errOut = "Invalid snapshot magic bytes";
        return false;
    }
    if (metaOut.version != KRISTA_SNAPSHOT_VERSION) {
        filein.release();
        errOut = strprintf("Unsupported snapshot version %u", metaOut.version);
        return false;
    }

    const CMessageHeader::MessageStartChars& expectedNet = Params().MessageStart();
    if (std::memcmp(metaOut.network_magic, expectedNet, sizeof(expectedNet)) != 0) {
        filein.release();
        errOut = "Snapshot network magic does not match active chain";
        return false;
    }
    if (metaOut.base_height < 0 || metaOut.base_blockhash.IsNull()) {
        filein.release();
        errOut = "Invalid snapshot base block metadata";
        return false;
    }
    if (metaOut.coins_count > MAX_SNAPSHOT_COINS) {
        filein.release();
        errOut = "Snapshot coins count exceeds safety bound";
        return false;
    }

    MuHash3072 muhash;
    std::unordered_set<COutPoint, SaltedOutpointHasher> seenOutpoints;
    if (payloadOut) {
        payloadOut->coins.clear();
        if (metaOut.coins_count <= 1000000ULL) {
            payloadOut->coins.reserve(static_cast<size_t>(metaOut.coins_count));
        }
    }

    try {
        for (uint64_t i = 0; i < metaOut.coins_count; ++i) {
            COutPoint outpoint;
            Coin coin;
            filein >> outpoint >> coin;
            if (outpoint.IsNull() || coin.IsSpent() || coin.out.nValue < 0 ||
                !Params().GetConsensus().MoneyRange(coin.out.nValue) ||
                coin.out.scriptPubKey.IsUnspendable()) {
                filein.release();
                errOut = strprintf("Corrupt coin record at index %llu", (unsigned long long)i);
                return false;
            }
            if (!seenOutpoints.insert(outpoint).second) {
                filein.release();
                errOut = strprintf("Duplicate outpoint %s:%u in snapshot",
                                   outpoint.hash.ToString(), outpoint.n);
                return false;
            }
            ApplyCoinToMuHash(muhash, outpoint, coin, /*fInsert=*/true);
            if (payloadOut) {
                payloadOut->coins.emplace_back(outpoint, std::move(coin));
            }
        }
    } catch (const std::exception& e) {
        filein.release();
        errOut = std::string("Failed while reading snapshot UTXO stream: ") + e.what();
        return false;
    }

    const uint256 actualMuhash = muhash.GetHash();
    if (actualMuhash != metaOut.utxo_muhash) {
        filein.release();
        errOut = strprintf("UTXO MuHash mismatch (expected %s, got %s)",
                           metaOut.utxo_muhash.ToString(), actualMuhash.ToString());
        return false;
    }

    dip3::CDeterministicMNList dip3List;
    rewardledger::CRewardLedgerTipMeta rewardMeta;
    std::vector<std::pair<CScript, rewardledger::CAccruedRewardEntry>> rewardEntries;

    try {
        filein >> dip3List;
        filein >> rewardMeta;
        const uint64_t nEntries = ReadCompactSize(filein);
        if (nEntries > MAX_SNAPSHOT_REWARD_ENTRIES) {
            filein.release();
            errOut = "Snapshot reward entry count exceeds safety bound";
            return false;
        }
        rewardEntries.resize(static_cast<size_t>(nEntries));
        __int128 sumAccrued = 0;
        for (size_t i = 0; i < rewardEntries.size(); ++i) {
            filein >> *(CScriptBase*)(&rewardEntries[i].first);
            filein >> rewardEntries[i].second;
            if (rewardEntries[i].first.empty() || rewardEntries[i].second.nBalance <= 0) {
                filein.release();
                errOut = strprintf("Invalid reward ledger entry at index %zu", i);
                return false;
            }
            if (i > 0 && !(rewardEntries[i - 1].first < rewardEntries[i].first)) {
                filein.release();
                errOut = "Reward ledger entries are not strictly sorted/unique";
                return false;
            }
            sumAccrued += rewardEntries[i].second.nBalance;
        }
        if (rewardMeta.nTotalAccrued < 0 || sumAccrued != static_cast<__int128>(rewardMeta.nTotalAccrued)) {
            filein.release();
            errOut = "Reward ledger accrued total mismatch";
            return false;
        }
    } catch (const std::exception& e) {
        filein.release();
        errOut = std::string("Failed while reading snapshot DIP3/RewardDB payload: ") + e.what();
        return false;
    }

    // Ensure no trailing garbage follows the authenticated payload.
    const int trailing = std::fgetc(filein.Get());
    if (trailing != EOF) {
        filein.release();
        errOut = "Unexpected trailing bytes at end of snapshot file";
        return false;
    }
    filein.release();

    if (dip3List.nHeight != metaOut.base_height || dip3List.blockHash != metaOut.base_blockhash) {
        errOut = strprintf("Snapshot DIP3 list metadata mismatch (dip3=%d:%s, snapshot=%d:%s)",
                           dip3List.nHeight, dip3List.blockHash.ToString(),
                           metaOut.base_height, metaOut.base_blockhash.ToString());
        return false;
    }
    if ((rewardMeta.tipHeight != 0 || !rewardMeta.tipBlockHash.IsNull()) &&
        (rewardMeta.tipHeight != metaOut.base_height || rewardMeta.tipBlockHash != metaOut.base_blockhash)) {
        errOut = strprintf("Snapshot reward ledger metadata mismatch (reward=%d:%s, snapshot=%d:%s)",
                           rewardMeta.tipHeight, rewardMeta.tipBlockHash.ToString(),
                           metaOut.base_height, metaOut.base_blockhash.ToString());
        return false;
    }

    const uint256 actualDip3Hash = dip3::ComputeDeterministicMNListHash(dip3List);
    if (actualDip3Hash != metaOut.dip3_list_hash) {
        errOut = strprintf("DIP3 list hash mismatch (expected %s, got %s)",
                           metaOut.dip3_list_hash.ToString(), actualDip3Hash.ToString());
        return false;
    }

    const uint256 actualRewardHash = rewardledger::ComputeRewardLedgerStateHash(rewardMeta, rewardEntries);
    if (actualRewardHash != metaOut.reward_ledger_hash) {
        errOut = strprintf("Reward ledger hash mismatch (expected %s, got %s)",
                           metaOut.reward_ledger_hash.ToString(), actualRewardHash.ToString());
        return false;
    }

    const uint256 expectedCommitment = ComputeSnapshotCommitment(
        expectedNet, metaOut.base_blockhash, metaOut.base_height, metaOut.coins_count,
        actualMuhash, actualDip3Hash, actualRewardHash);
    if (expectedCommitment != metaOut.snapshot_hash) {
        errOut = strprintf("Snapshot commitment hash mismatch (expected %s, got %s)",
                           metaOut.snapshot_hash.ToString(), expectedCommitment.ToString());
        return false;
    }

    AssumeutxoData trusted;
    fTrustedOut = LookupTrustedAssumeutxo(metaOut.base_height, metaOut.base_blockhash, trusted) &&
                  trusted.snapshot_hash == metaOut.snapshot_hash;

    if (payloadOut) {
        payloadOut->dip3List = std::move(dip3List);
        payloadOut->rewardMeta = rewardMeta;
        payloadOut->rewardEntries = std::move(rewardEntries);
    }

    return true;
}

} // namespace

uint256 ComputeSnapshotCommitment(
    const CMessageHeader::MessageStartChars& networkMagic,
    const uint256& baseBlockHash,
    int32_t baseHeight,
    uint64_t coinsCount,
    const uint256& utxoMuhash,
    const uint256& dip3ListHash,
    const uint256& rewardLedgerHash)
{
    CHashWriter ss(SER_DISK, CLIENT_VERSION);
    const std::string tag = "KRISTA_ASSUMEUTXO_V1";
    ss << tag;
    ss.write(reinterpret_cast<const char*>(networkMagic), sizeof(CMessageHeader::MessageStartChars));
    ss << baseBlockHash << baseHeight << coinsCount << utxoMuhash << dip3ListHash << rewardLedgerHash;
    return ss.GetHash();
}

void RegisterTrustedAssumeutxo(const AssumeutxoData& data)
{
    LOCK(cs_assumeutxo);
    g_trusted_assumeutxo[std::make_pair(data.height, data.blockhash)] = data;
}

void ClearTrustedAssumeutxo()
{
    LOCK(cs_assumeutxo);
    g_trusted_assumeutxo.clear();
}

bool LookupTrustedAssumeutxo(int height, const uint256& blockhash, AssumeutxoData& out)
{
    LOCK(cs_assumeutxo);
    auto it = g_trusted_assumeutxo.find(std::make_pair(height, blockhash));
    if (it == g_trusted_assumeutxo.end()) {
        return false;
    }
    out = it->second;
    return true;
}

bool ParseAssumeutxoArg(const std::string& arg, AssumeutxoData& out, std::string& errOut)
{
    const size_t first = arg.find(':');
    const size_t second = (first != std::string::npos) ? arg.find(':', first + 1) : std::string::npos;
    if (first == std::string::npos || second == std::string::npos || arg.find(':', second + 1) != std::string::npos) {
        errOut = "Expected -assumeutxo format <height>:<blockhash>:<snapshot_hash>";
        return false;
    }

    const std::string strHeight = arg.substr(0, first);
    const std::string strBlockHash = arg.substr(first + 1, second - first - 1);
    const std::string strSnapHash = arg.substr(second + 1);

    int32_t height = 0;
    if (!ParseInt32(strHeight, &height) || height < 0) {
        errOut = strprintf("Invalid -assumeutxo height: %s", strHeight);
        return false;
    }
    if (strBlockHash.size() != 64 || !IsHex(strBlockHash)) {
        errOut = strprintf("Invalid -assumeutxo blockhash: %s", strBlockHash);
        return false;
    }
    if (strSnapHash.size() != 64 || !IsHex(strSnapHash)) {
        errOut = strprintf("Invalid -assumeutxo snapshot_hash: %s", strSnapHash);
        return false;
    }

    out.height = height;
    out.blockhash = uint256S(strBlockHash);
    out.snapshot_hash = uint256S(strSnapHash);
    out.nChainTx = 0;
    return true;
}

bool DumpKristaSnapshot(const fs::path& path, KristaSnapshotMetadata& metaOut, std::string& errOut)
{
    if (path.empty()) {
        errOut = "Snapshot path cannot be empty";
        return false;
    }

    boost::system::error_code ec;
    if (fs::exists(path, ec)) {
        errOut = strprintf("Refusing to overwrite existing snapshot file %s", path.string());
        return false;
    }

    fs::path tmpPath = path;
    tmpPath += ".tmp";
    if (fs::exists(tmpPath, ec)) {
        errOut = strprintf("Temporary snapshot file already exists: %s", tmpPath.string());
        return false;
    }

    if (!path.parent_path().empty()) {
        TryCreateDirectory(path.parent_path());
    }

    FlushStateToDisk();

#ifndef WIN32
    const int fd = ::open(tmpPath.string().c_str(), O_RDWR | O_CREAT | O_EXCL | O_NOFOLLOW, 0600);
    if (fd < 0) {
        errOut = strprintf("Cannot create snapshot temp file %s: %s", tmpPath.string(), std::strerror(errno));
        return false;
    }
    FILE* rawFp = ::fdopen(fd, "wb+");
    if (!rawFp) {
        ::close(fd);
        fs::remove(tmpPath, ec);
        errOut = "Failed to wrap file descriptor for snapshot dump";
        return false;
    }
#else
    FILE* rawFp = fsbridge::fopen(tmpPath, "wb+");
    if (!rawFp) {
        errOut = strprintf("Cannot create snapshot temp file %s", tmpPath.string());
        return false;
    }
#endif

    bool fRemoveTmp = true;
    struct TmpCleanupGuard {
        const fs::path& p;
        bool& active;
        ~TmpCleanupGuard()
        {
            if (active) {
                boost::system::error_code cleanEc;
                fs::remove(p, cleanEc);
            }
        }
    } tmpGuard{tmpPath, fRemoveTmp};

    {
        CAutoFile fileout(rawFp, SER_DISK, CLIENT_VERSION);
        LOCK(cs_main);
        const CBlockIndex* pTip = chainActive.Tip();
        if (!pTip || !pcoinsTip) {
            errOut = "Blockchain state is not initialized";
            return false;
        }

        metaOut = KristaSnapshotMetadata{};
        std::memcpy(metaOut.magic, KRISTA_SNAPSHOT_MAGIC, sizeof(KRISTA_SNAPSHOT_MAGIC));
        metaOut.version = KRISTA_SNAPSHOT_VERSION;
        const CMessageHeader::MessageStartChars& netMagic = Params().MessageStart();
        std::memcpy(metaOut.network_magic, netMagic, sizeof(netMagic));
        metaOut.base_blockhash = pTip->GetBlockHash();
        metaOut.base_height = pTip->nHeight;
        metaOut.coins_count = 0;

        // Write fixed-size placeholder header (183 bytes) to overwrite at offset 0 after streaming.
        fileout << metaOut;

        std::unique_ptr<CCoinsViewCursor> pcursor(pcoinsTip->Cursor());
        if (!pcursor) {
            errOut = "Unable to open chainstate UTXO cursor";
            return false;
        }

        MuHash3072 muhash;
        uint64_t coinsCount = 0;
        while (pcursor->Valid()) {
            COutPoint key;
            Coin coin;
            if (!pcursor->GetKey(key) || !pcursor->GetValue(coin)) {
                errOut = "Failed reading UTXO record during snapshot dump";
                return false;
            }
            if (!coin.IsSpent() && !coin.out.scriptPubKey.IsUnspendable()) {
                fileout << key << coin;
                ApplyCoinToMuHash(muhash, key, coin, /*fInsert=*/true);
                ++coinsCount;
            }
            pcursor->Next();
        }

        dip3::CDeterministicMNList dip3List;
        if (deterministicMNManager) {
            dip3List = deterministicMNManager->GetListForBlock(pTip);
        }
        dip3List.blockHash = metaOut.base_blockhash;
        dip3List.nHeight = metaOut.base_height;
        dip3List.prevBlockHash.SetNull();
        dip3List.nDiffChainLen = 0;
        dip3List.RebuildIndices();

        rewardledger::CRewardLedgerTipMeta rewardMeta;
        std::vector<std::pair<CScript, rewardledger::CAccruedRewardEntry>> rewardEntries;
        if (rewardLedgerManager) {
            rewardLedgerManager->ExportSnapshotState(rewardMeta, rewardEntries);
        }

        fileout << dip3List;
        fileout << rewardMeta;
        WriteCompactSize(fileout, rewardEntries.size());
        for (const auto& kv : rewardEntries) {
            fileout << *(const CScriptBase*)(&kv.first);
            fileout << kv.second;
        }

        metaOut.coins_count = coinsCount;
        metaOut.utxo_muhash = muhash.GetHash();
        metaOut.dip3_list_hash = dip3::ComputeDeterministicMNListHash(dip3List);
        metaOut.reward_ledger_hash = rewardledger::ComputeRewardLedgerStateHash(rewardMeta, rewardEntries);
        metaOut.snapshot_hash = ComputeSnapshotCommitment(
            netMagic, metaOut.base_blockhash, metaOut.base_height, metaOut.coins_count,
            metaOut.utxo_muhash, metaOut.dip3_list_hash, metaOut.reward_ledger_hash);

        if (std::fflush(fileout.Get()) != 0 || std::fseek(fileout.Get(), 0, SEEK_SET) != 0) {
            errOut = "Failed seeking to snapshot header to finalize metadata";
            return false;
        }
        fileout << metaOut;
        if (std::fflush(fileout.Get()) != 0 || std::ferror(fileout.Get())) {
            errOut = "Failed flushing snapshot file to disk";
            return false;
        }
        FileCommit(fileout.Get());
    }

    if (fs::exists(path, ec)) {
        errOut = strprintf("Snapshot destination %s appeared concurrently", path.string());
        return false;
    }
    fs::rename(tmpPath, path, ec);
    if (ec) {
        errOut = strprintf("Failed finalizing snapshot file %s: %s", path.string(), ec.message());
        return false;
    }
    fRemoveTmp = false;
    return true;
}

static bool OpenSnapshotRegularFile(const fs::path& path, FILE*& fpOut, std::string& errOut)
{
#ifndef WIN32
    const int fd = ::open(path.string().c_str(), O_RDONLY | O_NOFOLLOW);
    struct stat st{};
    if (fd < 0 || ::fstat(fd, &st) != 0 || !S_ISREG(st.st_mode)) {
        if (fd >= 0) ::close(fd);
        errOut = strprintf("Cannot open snapshot file (must be an existing regular file): %s", path.string());
        return false;
    }
    fpOut = ::fdopen(fd, "rb");
    if (!fpOut) {
        ::close(fd);
        errOut = "Failed to wrap snapshot file descriptor";
        return false;
    }
#else
    fpOut = fsbridge::fopen(path, "rb");
    if (!fpOut) {
        errOut = strprintf("Cannot open snapshot file: %s", path.string());
        return false;
    }
#endif
    return true;
}

bool VerifyKristaSnapshot(const fs::path& path, KristaSnapshotMetadata& metaOut, bool& fTrustedOut, std::string& errOut)
{
    FILE* fp = nullptr;
    if (!OpenSnapshotRegularFile(path, fp, errOut)) {
        fTrustedOut = false;
        return false;
    }
    struct FileGuard {
        FILE* f;
        ~FileGuard() { if (f) std::fclose(f); }
    } guard{fp};

    return VerifyAndReadSnapshotStream(fp, metaOut, /*payloadOut=*/nullptr, fTrustedOut, errOut);
}

bool LoadKristaSnapshot(const fs::path& path, KristaSnapshotMetadata& metaOut, std::string& errOut)
{
    FILE* fp = nullptr;
    if (!OpenSnapshotRegularFile(path, fp, errOut)) {
        return false;
    }

    SnapshotPayload payload;
    bool fTrusted = false;
    bool ok = false;
    {
        struct FileGuard {
            FILE* f;
            ~FileGuard() { if (f) std::fclose(f); }
        } guard{fp};
        ok = VerifyAndReadSnapshotStream(fp, metaOut, &payload, fTrusted, errOut);
    }
    if (!ok) {
        return false;
    }
    if (!fTrusted) {
        errOut = strprintf("Snapshot commitment %s at height %d is not in trusted -assumeutxo list",
                           metaOut.snapshot_hash.ToString(), metaOut.base_height);
        return false;
    }

    AssumeutxoData trusted;
    LookupTrustedAssumeutxo(metaOut.base_height, metaOut.base_blockhash, trusted);

    LOCK(cs_main);
    if (!pcoinsTip || !pblocktree) {
        errOut = "Node databases are not initialized";
        return false;
    }

    BlockMap::iterator it = mapBlockIndex.find(metaOut.base_blockhash);
    if (it == mapBlockIndex.end() || !it->second) {
        errOut = strprintf("Snapshot base block %s not found in block header index",
                           metaOut.base_blockhash.ToString());
        return false;
    }
    CBlockIndex* pindexSnapshot = it->second;
    if (pindexSnapshot->nHeight != metaOut.base_height) {
        errOut = strprintf("Snapshot height mismatch (header=%d, snapshot=%d)",
                           pindexSnapshot->nHeight, metaOut.base_height);
        return false;
    }
    if (pindexSnapshot->nStatus & BLOCK_FAILED_MASK) {
        errOut = "Snapshot base block belongs to an invalid chain";
        return false;
    }
    if (chainActive.Height() >= metaOut.base_height) {
        errOut = strprintf("Active chain (%d) is already at or beyond snapshot base height (%d)",
                           chainActive.Height(), metaOut.base_height);
        return false;
    }
    if (g_blockfilter_index || g_coinstats_index) {
        errOut = "Cannot load AssumeUTXO snapshot while -blockfilterindex or -coinstatsindex is active";
        return false;
    }

    // Clear existing coins from chainstate before writing the snapshot UTXO set.
    {
        std::vector<COutPoint> existingOutpoints;
        std::unique_ptr<CCoinsViewCursor> pcursor(pcoinsTip->Cursor());
        while (pcursor && pcursor->Valid()) {
            COutPoint existingKey;
            if (pcursor->GetKey(existingKey)) {
                existingOutpoints.push_back(existingKey);
            }
            pcursor->Next();
        }
        for (const COutPoint& outpoint : existingOutpoints) {
            pcoinsTip->SpendCoin(outpoint);
        }
    }

    const Consensus::Params& consensus = Params().GetConsensus();
    CAmount newSupply = 0;
    for (auto& kv : payload.coins) {
        const Coin& coin = kv.second;
        bool fBurned = false;
        CTxDestination dest;
        if (ExtractDestination(coin.out.scriptPubKey, dest)) {
            const std::string addr = EncodeDestination(dest);
            auto itBurn = consensus.mBurnAddresses.find(addr);
            if (itBurn != consensus.mBurnAddresses.end() && itBurn->second < metaOut.base_height) {
                fBurned = true;
            }
        }
        if (!fBurned) {
            newSupply += coin.out.nValue;
        }
        pcoinsTip->AddCoin(kv.first, Coin(coin), /*possible_overwrite=*/false);
    }
    pcoinsTip->SetBestBlock(metaOut.base_blockhash);
    if (!pcoinsTip->Flush()) {
        errOut = "Failed flushing loaded snapshot UTXO set to chainstate DB";
        return false;
    }

    if (deterministicMNManager &&
        !deterministicMNManager->ImportSnapshotList(metaOut.base_blockhash, payload.dip3List)) {
        errOut = "Failed importing snapshot DIP3 masternode list into evodb";
        return false;
    }
    if (rewardLedgerManager &&
        !rewardLedgerManager->ImportSnapshotState(payload.rewardMeta, payload.rewardEntries)) {
        errOut = "Failed importing snapshot Reward Ledger state into rewarddb";
        return false;
    }

    const unsigned int minChainTx = static_cast<unsigned int>(
        std::max<uint64_t>(1ULL, trusted.nChainTx ? trusted.nChainTx : std::max<uint64_t>(metaOut.coins_count, 1ULL)));
    if (pindexSnapshot->nChainTx == 0) {
        pindexSnapshot->nChainTx = minChainTx;
    }
    g_snapshot_base_height = metaOut.base_height;
    g_snapshot_base_hash = metaOut.base_blockhash;
    fAssumeUtxoLoaded = true;
    nMoneySupply = newSupply;

    if (!pblocktree->WriteFlag("assumeutxo_loaded", true) ||
        !pblocktree->Write(std::make_pair('U', std::string("assumeutxo_base")),
                           std::make_pair(metaOut.base_height, metaOut.base_blockhash)) ||
        !pblocktree->WriteInt("assumeutxo_chaintx", static_cast<int>(pindexSnapshot->nChainTx))) {
        errOut = "Failed persisting AssumeUTXO anchor metadata to blocktree DB";
        return false;
    }

    mempool.clear();
    ActivateAssumeUtxoTip(pindexSnapshot);
    return true;
}
