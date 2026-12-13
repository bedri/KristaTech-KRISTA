// Copyright (c) 2009-2024 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "utxo_snapshot.h"

#include "adam.h"
#include "base58.h"
#include "chainparams.h"
#include "coins.h"
#include "crypto/bls.h"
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
#include <set>
#include <sys/stat.h>
#include <unistd.h>
#include <utility>
#include <vector>

namespace {

static RecursiveMutex cs_assumeutxo;
static std::map<std::pair<int, uint256>, AssumeutxoData> g_trusted_assumeutxo GUARDED_BY(cs_assumeutxo);

static constexpr uint64_t MAX_SNAPSHOT_ENTRIES_PER_BLOCK = 10000ULL;

struct KristaSnapshotAuxState {
    std::vector<std::pair<uint256, uint256>> vAdamSeeds;
    std::vector<dip3::CDeterministicMNList> vAuxDip3Lists;
    CAdamBlsPinCache adamBlsPins;
    CAdamBlockRegStateCache adamRegCache;

    ADD_SERIALIZE_METHODS;

    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action)
    {
        READWRITE(vAdamSeeds);
        READWRITE(vAuxDip3Lists);
        READWRITE(adamBlsPins);
        READWRITE(adamRegCache);
    }
};

std::vector<unsigned char> SerializeCoinOrderKey(const COutPoint& outpoint)
{
    CDataStream ss(SER_DISK, CLIENT_VERSION);
    ss << outpoint.hash;
    ss << VARINT(outpoint.n);
    return std::vector<unsigned char>(ss.begin(), ss.end());
}

int ComputeLlmqEpochSeedHeight(int nBlockHeight)
{
    bool fRotationActive = false;
    if (Params().NetworkID() == CBaseChainParams::MAIN || Params().NetworkID() == CBaseChainParams::TESTNET) {
        fRotationActive = (nBlockHeight >= 200);
    } else {
        fRotationActive = (nBlockHeight >= 800);
    }
    if (!fRotationActive) {
        return nBlockHeight - 1;
    }
    const int quorumEpochInterval = (Params().NetworkID() == CBaseChainParams::MAIN) ? 100 : 10;
    return (nBlockHeight / quorumEpochInterval) * quorumEpochInterval - 1;
}

uint256 ComputeSnapshotAuxStateHash(
    const uint256& stakeModifierV2,
    const uint256& adamSeed,
    const KristaSnapshotAuxState& aux)
{
    CHashWriter ss(SER_DISK, CLIENT_VERSION);
    const std::string tag = "KRISTA_ASSUMEUTXO_AUX_V2";
    ss << tag << stakeModifierV2 << adamSeed << aux;
    return ss.GetHash();
}

template <typename Stream>
bool DeserializeBoundedAuxState(Stream& s, int32_t baseHeight, KristaSnapshotAuxState& auxOut, std::string& errOut)
{
    auxOut = KristaSnapshotAuxState();

    const uint64_t nSeeds = ReadCompactSize(s);
    if (nSeeds > MAX_SNAPSHOT_AUX_SEEDS) {
        errOut = "Snapshot aux ADAM seed count exceeds safety bound";
        return false;
    }
    std::set<uint256> seenSeedHashes;
    for (uint64_t i = 0; i < nSeeds; ++i) {
        std::pair<uint256, uint256> kv;
        s >> kv;
        if (kv.first.IsNull() || kv.second.IsNull() || !seenSeedHashes.insert(kv.first).second) {
            errOut = "Invalid or duplicate aux ADAM seed in snapshot";
            return false;
        }
        auxOut.vAdamSeeds.emplace_back(std::move(kv));
    }

    const uint64_t nAuxLists = ReadCompactSize(s);
    if (nAuxLists > MAX_SNAPSHOT_AUX_DIP3_LISTS) {
        errOut = "Snapshot aux DIP3 list count exceeds safety bound";
        return false;
    }
    std::set<uint256> seenAuxListHashes;
    for (uint64_t i = 0; i < nAuxLists; ++i) {
        dip3::CDeterministicMNList auxList;
        s >> auxList;
        if (auxList.blockHash.IsNull() || auxList.nHeight < 0 || auxList.nHeight >= baseHeight ||
            !seenAuxListHashes.insert(auxList.blockHash).second) {
            errOut = "Invalid or duplicate aux DIP3 list metadata in snapshot";
            return false;
        }
        auxList.prevBlockHash.SetNull();
        auxList.nDiffChainLen = 0;
        auxList.RebuildIndices();
        auxOut.vAuxDip3Lists.emplace_back(std::move(auxList));
    }

    s >> auxOut.adamBlsPins.hashBestBlock;
    const uint64_t nPins = ReadCompactSize(s);
    if (nPins > MAX_SNAPSHOT_BLS_PINS) {
        errOut = "Snapshot ADAM BLS pin count exceeds safety bound";
        return false;
    }
    for (uint64_t i = 0; i < nPins; ++i) {
        CPubKey pk;
        std::pair<CBLSPubKey, int> val;
        s >> pk >> val;
        if (!pk.IsValid() || !val.first.IsValid() || val.second < 0 || val.second > baseHeight ||
            !auxOut.adamBlsPins.mapPinnedBLS.emplace(pk, val).second) {
            errOut = "Invalid or duplicate ADAM BLS pin entry in snapshot";
            return false;
        }
    }

    s >> auxOut.adamRegCache.hashBestBlock;
    s >> auxOut.adamRegCache.cachedGenesisHash;
    const uint64_t nBoot = ReadCompactSize(s);
    if (nBoot > MAX_SNAPSHOT_BOOTSTRAP_KEYS) {
        errOut = "Snapshot bootstrap key count exceeds safety bound";
        return false;
    }
    for (uint64_t i = 0; i < nBoot; ++i) {
        std::pair<uint256, CPubKey> item;
        s >> item;
        if (item.first.IsNull()) {
            errOut = "Invalid bootstrap block entry in snapshot";
            return false;
        }
        auxOut.adamRegCache.vBootstrapBlockKeys.emplace_back(std::move(item));
    }

    const uint64_t nRegBlocks = ReadCompactSize(s);
    if (nRegBlocks > MAX_SNAPSHOT_REG_BLOCKS) {
        errOut = "Snapshot ADAM reg block count exceeds safety bound";
        return false;
    }
    for (uint64_t b = 0; b < nRegBlocks; ++b) {
        uint256 blkHash;
        s >> blkHash;
        if (blkHash.IsNull()) {
            errOut = "Null block hash in snapshot ADAM reg cache";
            return false;
        }
        const uint64_t nRegEntries = ReadCompactSize(s);
        if (nRegEntries > MAX_SNAPSHOT_ENTRIES_PER_BLOCK) {
            errOut = "Snapshot ADAM reg entries per block exceeds safety bound";
            return false;
        }
        std::vector<CCachedBlockRegEntry> vecEntries;
        for (uint64_t e = 0; e < nRegEntries; ++e) {
            CCachedBlockRegEntry regEntry;
            s >> regEntry;
            vecEntries.emplace_back(std::move(regEntry));
        }
        auxOut.adamRegCache.vRecentBlockRegs.emplace_back(blkHash, std::move(vecEntries));
    }

    return true;
}

bool VerifyAndReadSnapshotStream(FILE* fp, KristaSnapshotMetadata& metaOut,
                                 bool& fTrustedOut, std::string& errOut)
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
    std::vector<unsigned char> prevKeyBytes;
    bool havePrevKey = false;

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
            std::vector<unsigned char> curKeyBytes = SerializeCoinOrderKey(outpoint);
            if (havePrevKey && !(curKeyBytes > prevKeyBytes)) {
                filein.release();
                errOut = strprintf("Unsorted or duplicate outpoint %s:%u in snapshot",
                                   outpoint.hash.ToString(), outpoint.n);
                return false;
            }
            prevKeyBytes = std::move(curKeyBytes);
            havePrevKey = true;
            ApplyCoinToMuHash(muhash, outpoint, coin, /*fInsert=*/true);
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
    uint256 actualRewardHash;
    KristaSnapshotAuxState auxState;

    try {
        filein >> dip3List;
        filein >> rewardMeta;
        const uint64_t nEntries = ReadCompactSize(filein);
        if (nEntries > MAX_SNAPSHOT_REWARD_ENTRIES) {
            filein.release();
            errOut = "Snapshot reward entry count exceeds safety bound";
            return false;
        }

        CHashWriter rewardHasher(SER_DISK, CLIENT_VERSION);
        rewardHasher << rewardMeta;
        WriteCompactSize(rewardHasher, nEntries);

        CScript prevScript;
        bool havePrevScript = false;
        __int128 sumAccrued = 0;
        for (uint64_t i = 0; i < nEntries; ++i) {
            CScript spk;
            rewardledger::CAccruedRewardEntry entry;
            filein >> *(CScriptBase*)(&spk);
            filein >> entry;
            if (spk.empty() || entry.nBalance <= 0) {
                filein.release();
                errOut = strprintf("Invalid reward ledger entry at index %llu", (unsigned long long)i);
                return false;
            }
            if (havePrevScript && !(prevScript < spk)) {
                filein.release();
                errOut = "Reward ledger entries are not strictly sorted/unique";
                return false;
            }
            prevScript = spk;
            havePrevScript = true;
            rewardHasher << *(const CScriptBase*)(&spk);
            rewardHasher << entry;
            sumAccrued += entry.nBalance;
        }
        if (rewardMeta.nTotalAccrued < 0 || sumAccrued != static_cast<__int128>(rewardMeta.nTotalAccrued)) {
            filein.release();
            errOut = "Reward ledger accrued total mismatch";
            return false;
        }
        actualRewardHash = rewardHasher.GetHash();

        if (!DeserializeBoundedAuxState(filein, metaOut.base_height, auxState, errOut)) {
            filein.release();
            return false;
        }
    } catch (const std::exception& e) {
        filein.release();
        errOut = std::string("Failed while reading snapshot DIP3/RewardDB/ADAM payload: ") + e.what();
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
    if (auxState.adamBlsPins.hashBestBlock != metaOut.base_blockhash ||
        auxState.adamRegCache.hashBestBlock != metaOut.base_blockhash) {
        errOut = "Snapshot ADAM auxiliary state tip hash mismatch";
        return false;
    }

    const uint256 actualDip3Hash = dip3::ComputeDeterministicMNListHash(dip3List);
    if (actualDip3Hash != metaOut.dip3_list_hash) {
        errOut = strprintf("DIP3 list hash mismatch (expected %s, got %s)",
                           metaOut.dip3_list_hash.ToString(), actualDip3Hash.ToString());
        return false;
    }

    if (actualRewardHash != metaOut.reward_ledger_hash) {
        errOut = strprintf("Reward ledger hash mismatch (expected %s, got %s)",
                           metaOut.reward_ledger_hash.ToString(), actualRewardHash.ToString());
        return false;
    }

    const uint256 actualAuxHash = ComputeSnapshotAuxStateHash(
        metaOut.stake_modifier_v2, metaOut.adam_seed, auxState);
    if (actualAuxHash != metaOut.consensus_aux_hash) {
        errOut = strprintf("Consensus aux state hash mismatch (expected %s, got %s)",
                           metaOut.consensus_aux_hash.ToString(), actualAuxHash.ToString());
        return false;
    }

    const uint256 expectedCommitment = ComputeSnapshotCommitment(
        expectedNet, metaOut.base_blockhash, metaOut.base_height, metaOut.coins_count,
        actualMuhash, actualDip3Hash, actualRewardHash,
        metaOut.stake_modifier_v2, metaOut.adam_seed, actualAuxHash);
    if (expectedCommitment != metaOut.snapshot_hash) {
        errOut = strprintf("Snapshot commitment hash mismatch (expected %s, got %s)",
                           metaOut.snapshot_hash.ToString(), expectedCommitment.ToString());
        return false;
    }

    AssumeutxoData trusted;
    fTrustedOut = LookupTrustedAssumeutxo(metaOut.base_height, metaOut.base_blockhash, trusted) &&
                  trusted.snapshot_hash == metaOut.snapshot_hash;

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
    const uint256& rewardLedgerHash,
    const uint256& stakeModifierV2,
    const uint256& adamSeed,
    const uint256& consensusAuxHash)
{
    CHashWriter ss(SER_DISK, CLIENT_VERSION);
    const std::string tag = "KRISTA_ASSUMEUTXO_V2";
    ss << tag;
    ss.write(reinterpret_cast<const char*>(networkMagic), sizeof(CMessageHeader::MessageStartChars));
    ss << baseBlockHash << baseHeight << coinsCount << utxoMuhash << dip3ListHash << rewardLedgerHash
       << stakeModifierV2 << adamSeed << consensusAuxHash;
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
        FlushStateToDisk();
        const CBlockIndex* pTip = chainActive.Tip();
        if (!pTip || !pcoinsTip) {
            errOut = "Blockchain state is not initialized";
            return false;
        }
        if (!pcoinsTip->Flush()) {
            errOut = "Failed flushing chainstate cache prior to snapshot dump";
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

        // Write fixed-size placeholder header (279 bytes) to overwrite at offset 0 after streaming.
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

        KristaSnapshotAuxState auxState;
        const int tipH = pTip->nHeight;
        const int seedCur = ComputeLlmqEpochSeedHeight(tipH);
        const int seedNext = ComputeLlmqEpochSeedHeight(tipH + 1);
        std::set<int> seedHeights;
        for (int sh : {tipH, tipH - 1, seedCur, seedNext}) {
            if (sh >= 0 && sh <= tipH) seedHeights.insert(sh);
        }
        for (int sh : seedHeights) {
            const CBlockIndex* pSeedIdx = pTip->GetAncestor(sh);
            if (!pSeedIdx) continue;
            const uint256 s = GetAdamSeed(pSeedIdx);
            if (!s.IsNull()) {
                auxState.vAdamSeeds.emplace_back(pSeedIdx->GetBlockHash(), s);
            }
        }

        std::set<int> auxListHeights;
        for (int lh : {tipH - 1, seedCur - 1, seedNext - 1}) {
            if (lh >= 1 && lh < tipH) auxListHeights.insert(lh);
        }
        if (deterministicMNManager) {
            for (int lh : auxListHeights) {
                const CBlockIndex* pListIdx = pTip->GetAncestor(lh);
                if (pListIdx && pListIdx->phashBlock && deterministicMNManager->HasListForBlock(pListIdx->GetBlockHash())) {
                    dip3::CDeterministicMNList auxList = deterministicMNManager->GetListForBlock(pListIdx);
                    auxList.blockHash = pListIdx->GetBlockHash();
                    auxList.nHeight = lh;
                    auxList.prevBlockHash.SetNull();
                    auxList.nDiffChainLen = 0;
                    auxList.RebuildIndices();
                    auxState.vAuxDip3Lists.emplace_back(std::move(auxList));
                }
            }
        }

        auxState.adamBlsPins.hashBestBlock = metaOut.base_blockhash;
        {
            std::map<CPubKey, std::pair<CBLSPubKey, int>> rawPins;
            ExportPinnedBLSPubKeys(rawPins);
            for (const auto& kv : rawPins) {
                if (kv.first.IsValid() && kv.second.first.IsValid() && kv.second.second >= 0 && kv.second.second <= tipH) {
                    auxState.adamBlsPins.mapPinnedBLS.emplace(kv.first, kv.second);
                }
            }
        }
        if (!ExportAdamMinerRegCacheSnapshot(metaOut.base_blockhash, auxState.adamRegCache)) {
            auxState.adamRegCache = CAdamBlockRegStateCache();
        }
        auxState.adamRegCache.hashBestBlock = metaOut.base_blockhash;

        fileout << dip3List;
        fileout << rewardMeta;
        WriteCompactSize(fileout, rewardEntries.size());
        for (const auto& kv : rewardEntries) {
            fileout << *(const CScriptBase*)(&kv.first);
            fileout << kv.second;
        }
        fileout << auxState;

        metaOut.coins_count = coinsCount;
        metaOut.utxo_muhash = muhash.GetHash();
        metaOut.dip3_list_hash = dip3::ComputeDeterministicMNListHash(dip3List);
        metaOut.reward_ledger_hash = rewardledger::ComputeRewardLedgerStateHash(rewardMeta, rewardEntries);
        metaOut.stake_modifier_v2 = pTip->GetStakeModifierV2();
        metaOut.adam_seed = GetAdamSeed(pTip);
        metaOut.consensus_aux_hash = ComputeSnapshotAuxStateHash(
            metaOut.stake_modifier_v2, metaOut.adam_seed, auxState);
        metaOut.snapshot_hash = ComputeSnapshotCommitment(
            netMagic, metaOut.base_blockhash, metaOut.base_height, metaOut.coins_count,
            metaOut.utxo_muhash, metaOut.dip3_list_hash, metaOut.reward_ledger_hash,
            metaOut.stake_modifier_v2, metaOut.adam_seed, metaOut.consensus_aux_hash);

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

    return VerifyAndReadSnapshotStream(fp, metaOut, fTrustedOut, errOut);
}

bool LoadKristaSnapshot(const fs::path& path, KristaSnapshotMetadata& metaOut, std::string& errOut)
{
    FILE* fp = nullptr;
    if (!OpenSnapshotRegularFile(path, fp, errOut)) {
        return false;
    }
    struct FileGuard {
        FILE* f;
        ~FileGuard() { if (f) std::fclose(f); }
    } guard{fp};

    bool fTrusted = false;
    if (!VerifyAndReadSnapshotStream(fp, metaOut, fTrusted, errOut)) {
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

    std::clearerr(fp);
    if (std::fseek(fp, 0, SEEK_SET) != 0) {
        errOut = "Failed seeking to beginning of snapshot file for streaming load";
        return false;
    }

    CAutoFile filein(fp, SER_DISK, CLIENT_VERSION);
    try {
        KristaSnapshotMetadata pass2Meta;
        filein >> pass2Meta;
        if (std::memcmp(pass2Meta.magic, metaOut.magic, sizeof(pass2Meta.magic)) != 0 ||
            pass2Meta.version != metaOut.version ||
            std::memcmp(pass2Meta.network_magic, metaOut.network_magic, sizeof(pass2Meta.network_magic)) != 0 ||
            pass2Meta.base_blockhash != metaOut.base_blockhash ||
            pass2Meta.base_height != metaOut.base_height ||
            pass2Meta.coins_count != metaOut.coins_count ||
            pass2Meta.utxo_muhash != metaOut.utxo_muhash ||
            pass2Meta.dip3_list_hash != metaOut.dip3_list_hash ||
            pass2Meta.reward_ledger_hash != metaOut.reward_ledger_hash ||
            pass2Meta.stake_modifier_v2 != metaOut.stake_modifier_v2 ||
            pass2Meta.adam_seed != metaOut.adam_seed ||
            pass2Meta.consensus_aux_hash != metaOut.consensus_aux_hash ||
            pass2Meta.snapshot_hash != metaOut.snapshot_hash) {
            filein.release();
            errOut = "Snapshot file header changed between verify and load passes";
            return false;
        }
    } catch (const std::exception& e) {
        filein.release();
        errOut = std::string("Failed re-reading snapshot header during load: ") + e.what();
        return false;
    }

    // Mark in-progress BEFORE mutating chainstate/evodb/rewarddb so crash leaves an explicit recovery marker.
    if (!pblocktree->WriteFlag("assumeutxo_in_progress", true)) {
        filein.release();
        errOut = "Failed setting assumeutxo_in_progress marker before load";
        return false;
    }

    // Flush dirty RAM entries to coinsdb BEFORE enumerating existing coins so spent UTXOs cannot resurrect.
    if (!pcoinsTip->Flush()) {
        filein.release();
        errOut = "Failed flushing chainstate cache prior to snapshot load";
        return false;
    }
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
    if (!pcoinsTip->Flush()) {
        filein.release();
        errOut = "Failed flushing cleared chainstate prior to snapshot load";
        return false;
    }

    const Consensus::Params& consensus = Params().GetConsensus();
    CAmount newSupply = 0;
    dip3::CDeterministicMNList dip3List;
    rewardledger::CRewardLedgerTipMeta rewardMeta;
    std::vector<std::pair<CScript, rewardledger::CAccruedRewardEntry>> rewardEntries;
    KristaSnapshotAuxState auxState;
    MuHash3072 pass2Muhash;
    uint256 pass2RewardHash;

    try {
        std::vector<unsigned char> prevKeyBytes;
        bool havePrevKey = false;
        for (uint64_t i = 0; i < metaOut.coins_count; ++i) {
            COutPoint outpoint;
            Coin coin;
            filein >> outpoint >> coin;
            if (outpoint.IsNull() || coin.IsSpent() || coin.out.nValue < 0 ||
                !consensus.MoneyRange(coin.out.nValue) ||
                coin.out.scriptPubKey.IsUnspendable()) {
                filein.release();
                errOut = strprintf("Corrupt coin record during snapshot load at index %llu", (unsigned long long)i);
                return false;
            }
            std::vector<unsigned char> curKeyBytes = SerializeCoinOrderKey(outpoint);
            if (havePrevKey && !(curKeyBytes > prevKeyBytes)) {
                filein.release();
                errOut = strprintf("Unsorted or duplicate outpoint %s:%u during snapshot load",
                                   outpoint.hash.ToString(), outpoint.n);
                return false;
            }
            prevKeyBytes = std::move(curKeyBytes);
            havePrevKey = true;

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
            ApplyCoinToMuHash(pass2Muhash, outpoint, coin, /*fInsert=*/true);
            pcoinsTip->AddCoin(outpoint, std::move(coin), /*possible_overwrite=*/false);
            if (((i + 1) % 100000ULL) == 0ULL && !pcoinsTip->Flush()) {
                filein.release();
                errOut = "Failed flushing periodic snapshot UTXO batch";
                return false;
            }
        }
        pcoinsTip->SetBestBlock(metaOut.base_blockhash);
        if (!pcoinsTip->Flush()) {
            filein.release();
            errOut = "Failed flushing loaded snapshot UTXO set to chainstate DB";
            return false;
        }

        filein >> dip3List;
        filein >> rewardMeta;
        const uint64_t nEntries = ReadCompactSize(filein);
        if (nEntries > MAX_SNAPSHOT_REWARD_ENTRIES) {
            filein.release();
            errOut = "Snapshot reward entry count exceeds safety bound";
            return false;
        }
        CHashWriter pass2RewardHasher(SER_DISK, CLIENT_VERSION);
        pass2RewardHasher << rewardMeta;
        WriteCompactSize(pass2RewardHasher, nEntries);

        CScript prevScript;
        bool havePrevScript = false;
        __int128 sumAccrued = 0;
        for (uint64_t i = 0; i < nEntries; ++i) {
            CScript spk;
            rewardledger::CAccruedRewardEntry entry;
            filein >> *(CScriptBase*)(&spk);
            filein >> entry;
            if (spk.empty() || entry.nBalance <= 0) {
                filein.release();
                errOut = strprintf("Invalid reward ledger entry during snapshot load at index %llu", (unsigned long long)i);
                return false;
            }
            if (havePrevScript && !(prevScript < spk)) {
                filein.release();
                errOut = "Reward ledger entries are not strictly sorted/unique during snapshot load";
                return false;
            }
            prevScript = spk;
            havePrevScript = true;
            pass2RewardHasher << *(const CScriptBase*)(&spk);
            pass2RewardHasher << entry;
            sumAccrued += entry.nBalance;
            rewardEntries.emplace_back(std::move(spk), std::move(entry));
        }
        if (rewardMeta.nTotalAccrued < 0 || sumAccrued != static_cast<__int128>(rewardMeta.nTotalAccrued)) {
            filein.release();
            errOut = "Reward ledger accrued total mismatch during snapshot load";
            return false;
        }
        pass2RewardHash = pass2RewardHasher.GetHash();

        if (!DeserializeBoundedAuxState(filein, metaOut.base_height, auxState, errOut)) {
            filein.release();
            return false;
        }
    } catch (const std::exception& e) {
        filein.release();
        errOut = std::string("Failed streaming verified snapshot during load: ") + e.what();
        return false;
    }
    const int trailing = std::fgetc(filein.Get());
    if (trailing != EOF) {
        filein.release();
        errOut = "Unexpected trailing bytes during snapshot load";
        return false;
    }
    filein.release();

    if (dip3List.nHeight != metaOut.base_height || dip3List.blockHash != metaOut.base_blockhash) {
        errOut = "Snapshot DIP3 list metadata mismatch during load";
        return false;
    }
    if ((rewardMeta.tipHeight != 0 || !rewardMeta.tipBlockHash.IsNull()) &&
        (rewardMeta.tipHeight != metaOut.base_height || rewardMeta.tipBlockHash != metaOut.base_blockhash)) {
        errOut = "Snapshot reward ledger metadata mismatch during load";
        return false;
    }
    if (auxState.adamBlsPins.hashBestBlock != metaOut.base_blockhash ||
        auxState.adamRegCache.hashBestBlock != metaOut.base_blockhash) {
        errOut = "Snapshot ADAM auxiliary state tip hash mismatch during load";
        return false;
    }

    const uint256 actualPass2Muhash = pass2Muhash.GetHash();
    const uint256 actualPass2Dip3Hash = dip3::ComputeDeterministicMNListHash(dip3List);
    const uint256 actualPass2AuxHash = ComputeSnapshotAuxStateHash(
        metaOut.stake_modifier_v2, metaOut.adam_seed, auxState);
    const uint256 actualPass2Commitment = ComputeSnapshotCommitment(
        Params().MessageStart(), metaOut.base_blockhash, metaOut.base_height, metaOut.coins_count,
        metaOut.utxo_muhash, metaOut.dip3_list_hash, metaOut.reward_ledger_hash,
        metaOut.stake_modifier_v2, metaOut.adam_seed, metaOut.consensus_aux_hash);
    if (actualPass2Muhash != metaOut.utxo_muhash ||
        actualPass2Dip3Hash != metaOut.dip3_list_hash ||
        pass2RewardHash != metaOut.reward_ledger_hash ||
        actualPass2AuxHash != metaOut.consensus_aux_hash ||
        actualPass2Commitment != trusted.snapshot_hash) {
        errOut = "Snapshot payload modified during load pass (commitment mismatch)";
        return false;
    }

    if (deterministicMNManager &&
        !deterministicMNManager->ImportSnapshotList(metaOut.base_blockhash, dip3List, auxState.vAuxDip3Lists)) {
        errOut = "Failed importing snapshot DIP3 masternode list into evodb";
        return false;
    }
    if (rewardLedgerManager &&
        !rewardLedgerManager->ImportSnapshotState(rewardMeta, rewardEntries)) {
        errOut = "Failed importing snapshot Reward Ledger state into rewarddb";
        return false;
    }

    if (!metaOut.stake_modifier_v2.IsNull()) {
        pindexSnapshot->SetStakeModifier(metaOut.stake_modifier_v2);
        pindexSnapshot->nFlags |= BLOCK_STAKE_MODIFIER;
        if (!pblocktree->WriteBlockIndex(CDiskBlockIndex(pindexSnapshot))) {
            errOut = "Failed persisting snapshot StakeModifierV2 to block index";
            return false;
        }
    }

    ClearAdamSeedCache();
    for (const auto& seedPair : auxState.vAdamSeeds) {
        SetAdamSeedForBlock(seedPair.first, seedPair.second);
    }
    if (!metaOut.adam_seed.IsNull()) {
        SetAdamSeedForBlock(metaOut.base_blockhash, metaOut.adam_seed);
    }
    ImportAdamSnapshotState(auxState.adamBlsPins, auxState.adamRegCache, pindexSnapshot);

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
        !pblocktree->WriteInt("assumeutxo_chaintx", static_cast<int>(pindexSnapshot->nChainTx)) ||
        !pblocktree->WriteFlag("assumeutxo_in_progress", false)) {
        errOut = "Failed persisting AssumeUTXO anchor metadata to blocktree DB";
        return false;
    }

    mempool.clear();
    ActivateAssumeUtxoTip(pindexSnapshot);
    return true;
}
