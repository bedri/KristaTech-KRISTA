// Copyright (c) 2010 Satoshi Nakamoto
// Copyright (c) 2009-2014 The Bitcoin developers
// Copyright (c) 2014-2015 The Dash developers
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "amount.h"
#include "base58.h"
#include "chainparams.h"
#include "core_io.h"
#include "init.h"
#include "main.h"
#include "miner.h"
#include "masternode.h"
#include "masternode-payments.h"
#include "messagesigner.h"

#include "adam.h"
#include "crypto/bls.h"
#include "hash.h"
#include "key_io.h"
#include "llmq.h"
#include "net.h"
#include "policy/fees.h"
#include "pow.h"
#include "netmessagemaker.h"
#include "rpc/server.h"
#include "util.h"
#include "validationinterface.h"
#ifdef ENABLE_WALLET
#include "coincontrol.h"
#include "wallet/db.h"
#include "wallet/wallet.h"
#endif

#include <atomic>
#include <chrono>
#include <cmath>
#include <limits>
#include <map>
#include <mutex>
#include <stdint.h>

#include <boost/assign/list_of.hpp>

#include <univalue.h>

namespace {
struct ExtMinerPollEntry {
    std::chrono::steady_clock::time_point time{};
    ExternalMinerKind kind = ExternalMinerKind::UNKNOWN;
};
std::mutex g_ext_miner_polls_mutex;
std::map<CKeyID, ExtMinerPollEntry> mapLastExtMinerPoll;
std::chrono::steady_clock::time_point timeLastWildcardExtPoll{};
bool fHasWildcardExtPoll = false;
} // namespace

void RecordExternalAdamMinerPoll(const CKeyID& targetKeyId, bool fWildcardWalletPoll, ExternalMinerKind kind)
{
    std::lock_guard<std::mutex> lock(g_ext_miner_polls_mutex);
    const auto now = std::chrono::steady_clock::now();
    if (fWildcardWalletPoll) {
        timeLastWildcardExtPoll = now;
        fHasWildcardExtPoll = true;
    }
    if (!targetKeyId.IsNull()) {
        ExtMinerPollEntry& entry = mapLastExtMinerPoll[targetKeyId];
        entry.time = now;
        if (kind != ExternalMinerKind::UNKNOWN) {
            entry.kind = kind;
        }
        if (mapLastExtMinerPoll.size() > 256) {
            const auto cutoff = now - std::chrono::seconds(60);
            for (auto it = mapLastExtMinerPoll.begin(); it != mapLastExtMinerPoll.end(); ) {
                if (it->second.time < cutoff) {
                    it = mapLastExtMinerPoll.erase(it);
                } else {
                    ++it;
                }
            }
            while (mapLastExtMinerPoll.size() > 256) {
                auto oldestIt = mapLastExtMinerPoll.begin();
                for (auto it = mapLastExtMinerPoll.begin(); it != mapLastExtMinerPoll.end(); ++it) {
                    if (it->second.time < oldestIt->second.time) {
                        oldestIt = it;
                    }
                }
                mapLastExtMinerPoll.erase(oldestIt);
            }
        }
    }
}

bool IsExternalAdamMinerActive(const CKeyID& keyId, int64_t nMaxAgeSecs)
{
    std::lock_guard<std::mutex> lock(g_ext_miner_polls_mutex);
    const auto cutoff = std::chrono::steady_clock::now() - std::chrono::seconds(std::max<int64_t>(1, nMaxAgeSecs));
    if (fHasWildcardExtPoll && timeLastWildcardExtPoll >= cutoff) {
        return true;
    }
    if (!keyId.IsNull()) {
        auto it = mapLastExtMinerPoll.find(keyId);
        if (it != mapLastExtMinerPoll.end() && it->second.time >= cutoff) {
            return true;
        }
    }
    return false;
}

bool HasAnyActiveExternalAdamMiner(int64_t nMaxAgeSecs)
{
    std::lock_guard<std::mutex> lock(g_ext_miner_polls_mutex);
    const auto cutoff = std::chrono::steady_clock::now() - std::chrono::seconds(std::max<int64_t>(1, nMaxAgeSecs));
    if (fHasWildcardExtPoll && timeLastWildcardExtPoll >= cutoff) {
        return true;
    }
    for (const auto& kv : mapLastExtMinerPoll) {
        if (kv.second.time >= cutoff) {
            return true;
        }
    }
    return false;
}

std::vector<ExternalAdamMinerInfo> GetActiveExternalAdamMiners(int64_t nMaxAgeSecs)
{
    std::vector<ExternalAdamMinerInfo> result;
    std::lock_guard<std::mutex> lock(g_ext_miner_polls_mutex);
    const auto cutoff = std::chrono::steady_clock::now() - std::chrono::seconds(std::max<int64_t>(1, nMaxAgeSecs));
    for (const auto& kv : mapLastExtMinerPoll) {
        if (!kv.first.IsNull() && kv.second.time >= cutoff) {
            ExternalAdamMinerInfo info;
            info.keyId = kv.first;
            info.kind = kv.second.kind;
            result.push_back(info);
        }
    }
    return result;
}

ExternalMinerKind GetExternalAdamMinerKind(const CKeyID& keyId, int64_t nMaxAgeSecs)
{
    std::lock_guard<std::mutex> lock(g_ext_miner_polls_mutex);
    const auto cutoff = std::chrono::steady_clock::now() - std::chrono::seconds(std::max<int64_t>(1, nMaxAgeSecs));
    auto it = mapLastExtMinerPoll.find(keyId);
    if (it != mapLastExtMinerPoll.end() && it->second.time >= cutoff) {
        return it->second.kind;
    }
    return ExternalMinerKind::UNKNOWN;
}

int64_t GetExternalAdamMinerAgeSecs(const CKeyID& keyId, int64_t nMaxAgeSecs)
{
    std::lock_guard<std::mutex> lock(g_ext_miner_polls_mutex);
    const auto now = std::chrono::steady_clock::now();
    const auto cutoff = now - std::chrono::seconds(std::max<int64_t>(1, nMaxAgeSecs));
    auto it = mapLastExtMinerPoll.find(keyId);
    if (it != mapLastExtMinerPoll.end() && it->second.time >= cutoff) {
        return std::max<int64_t>(0, std::chrono::duration_cast<std::chrono::seconds>(now - it->second.time).count());
    }
    return -1;
}

uint64_t GetExternalAdamMinerActivityDigest(int64_t nMaxAgeSecs)
{
    std::lock_guard<std::mutex> lock(g_ext_miner_polls_mutex);
    const auto cutoff = std::chrono::steady_clock::now() - std::chrono::seconds(std::max<int64_t>(1, nMaxAgeSecs));
    uint64_t hash = 0ULL;
    bool any = false;
    if (fHasWildcardExtPoll && timeLastWildcardExtPoll >= cutoff) {
        hash = 14695981039346656037ULL ^ 0xFFULL;
        hash *= 1099511628211ULL;
        any = true;
    }
    for (const auto& kv : mapLastExtMinerPoll) {
        if (kv.second.time >= cutoff) {
            if (!any) {
                hash = 14695981039346656037ULL;
                any = true;
            }
            for (const unsigned char* p = kv.first.begin(); p != kv.first.end(); ++p) {
                hash ^= static_cast<uint64_t>(*p);
                hash *= 1099511628211ULL;
            }
            hash ^= static_cast<uint64_t>(kv.second.kind);
            hash *= 1099511628211ULL;
        }
    }
    return any ? (hash == 0ULL ? 1ULL : hash) : 0ULL;
}

static CKeyID GetCompressedKeyID(const CPubKey& pubkey) {
    if (pubkey.IsCompressed()) return pubkey.GetID();
    if (pubkey.size() == 65) {
        unsigned char comp_vch[33];
        comp_vch[0] = (pubkey[64] % 2 == 0) ? 0x02 : 0x03;
        memcpy(comp_vch + 1, pubkey.begin() + 1, 32);
        return CPubKey(comp_vch, comp_vch + 33).GetID();
    }
    return pubkey.GetID();
}

static bool ComparePubKeys(const CPubKey& pk1, const CPubKey& pk2) {
    if (pk1 == pk2) return true;
    if (!pk1.IsValid() || !pk2.IsValid()) return false;
    return CXOnlyPubKey(pk1) == CXOnlyPubKey(pk2);
}


/**
 * Return average network hashes per second based on the last 'lookup' blocks,
 * or from the last difficulty change if 'lookup' is nonpositive.
 * If 'height' is nonnegative, compute the estimate at the time when a given block was found.
 */
UniValue GetNetworkHashPS(int lookup, int height)
{
    CBlockIndex *pb = chainActive.Tip();

    if (height >= 0 && height < chainActive.Height())
        pb = chainActive[height];

    if (pb == NULL || !pb->nHeight)
        return 0;

    // If lookup is -1, then use blocks since last difficulty change.
    if (lookup <= 0)
        lookup = pb->nHeight % 2016 + 1;

    // If lookup is larger than chain, then set it to chain length.
    if (lookup > pb->nHeight)
        lookup = pb->nHeight;

    CBlockIndex* pb0 = pb;
    int64_t minTime = pb0->GetBlockTime();
    int64_t maxTime = minTime;
    for (int i = 0; i < lookup; i++) {
        pb0 = pb0->pprev;
        int64_t time = pb0->GetBlockTime();
        minTime = std::min(time, minTime);
        maxTime = std::max(time, maxTime);
    }

    // In case there's a situation where minTime == maxTime, we don't want a divide by zero exception.
    if (minTime == maxTime)
        return 0;

    uint256 workDiff = pb->nChainWork - pb0->nChainWork;
    int64_t timeDiff = maxTime - minTime;

    return (int64_t)(workDiff.getdouble() / timeDiff);
}

UniValue getnetworkhashps(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 2)
        throw std::runtime_error(
            "getnetworkhashps ( blocks height )\n"
            "\nReturns the estimated network hashes per second based on the last n blocks.\n"
            "Pass in [blocks] to override # of blocks, -1 specifies since last difficulty change.\n"
            "Pass in [height] to estimate the network speed at the time when a certain block was found.\n"

            "\nArguments:\n"
            "1. blocks     (numeric, optional, default=120) The number of blocks, or -1 for blocks since last difficulty change.\n"
            "2. height     (numeric, optional, default=-1) To estimate at the time of the given height.\n"

            "\nResult:\n"
            "x             (numeric) Hashes per second estimated\n"
            "\nExamples:\n" +
            HelpExampleCli("getnetworkhashps", "") + HelpExampleRpc("getnetworkhashps", ""));

    LOCK(cs_main);
    return GetNetworkHashPS(request.params.size() > 0 ? request.params[0].get_int() : 120, request.params.size() > 1 ? request.params[1].get_int() : -1);
}

#ifdef ENABLE_WALLET
UniValue getgenerate(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "getgenerate\n"
            "\nReturn if the server is set to generate coins or not. The default is false.\n"
            "It is set with the command line argument -gen (or kristatech.conf setting gen)\n"
            "It can also be set with the setgenerate call.\n"

            "\nResult\n"
            "true|false      (boolean) If the server is set to generate coins or not\n"

            "\nExamples:\n" +
            HelpExampleCli("getgenerate", "") + HelpExampleRpc("getgenerate", ""));

    return fGenerateBitcoins.load();
}

UniValue generate(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 1)
        throw std::runtime_error(
            "generate numblocks\n"
            "\nMine blocks immediately (before the RPC call returns)\n"

            "\nArguments:\n"
            "1. numblocks    (numeric, required) How many blocks to generate.\n"

            "\nResult\n"
            "[ blockhashes ]     (array) hashes of blocks generated\n"

            "\nExamples:\n"
            "\nGenerate 11 blocks\n"
            + HelpExampleCli("generate", "11")
        );

    const int64_t nGenerate = request.params[0].get_int64();
    if (nGenerate < 0) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Number of blocks to generate cannot be negative");
    }
    if (nGenerate == 0) {
        return UniValue(UniValue::VARR);
    }
    int nHeightEnd = 0;
    int nHeight = 0;

    {   // Don't keep cs_main locked
        LOCK(cs_main);
        nHeight = chainActive.Height();
        if (nGenerate > 100000 || nGenerate > static_cast<int64_t>(std::numeric_limits<int>::max() - nHeight)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Number of blocks to generate is too large");
        }
        nHeightEnd = nHeight + static_cast<int>(nGenerate);
    }

    const Consensus::Params& consensus = Params().GetConsensus();
    bool fPoS = consensus.NetworkUpgradeActive(nHeight + 1, Consensus::UPGRADE_MODELD);

    EnsureWallet();
    if (fPoS) {
        // If we are in PoS, wallet must be unlocked.
        EnsureWalletIsUnlocked();
    }

    UniValue blockHashes(UniValue::VARR);
    CReserveKey reservekey(pwalletMain);
    unsigned int nExtraNonce = 0;

    while (nHeight < nHeightEnd && !ShutdownRequested()) {

        // Get available coins
        std::vector<COutput> availableCoins;
        if (fPoS && !pwalletMain->StakeableCoins(&availableCoins)) {
            throw JSONRPCError(RPC_WALLET_INSUFFICIENT_FUNDS, "No available coins to stake");
        }

        std::unique_ptr<CBlockTemplate> pblocktemplate(fPoS ?
                                                       CreateNewBlock(CScript(), pwalletMain, true, &availableCoins) :
                                                       CreateNewBlockWithKey(reservekey, pwalletMain));
        if (!pblocktemplate.get()) break;
        CBlock *pblock = &pblocktemplate->block;

        if(!fPoS) {
            if (pblock->nVersion < 12) {
                LOCK(cs_main);
                IncrementExtraNonce(pblock, chainActive.Tip(), nExtraNonce);
            }
            if (pblock->nVersion >= 12) {
                // For ADAM blocks, sign the block with the coordinator's key
                CBlockIndex* pindexTip = nullptr;
                uint256 adamSeed;
                std::vector<CPubKey> vExpectedMiners;
                CPubKey expectedCoordinator;
                bool fSelected = false;
                {
                    LOCK(cs_main);
                    pindexTip = chainActive.Tip();
                    if (pindexTip) {
                        adamSeed = GetAdamSeed(pindexTip);
                        fSelected = SelectAdamNodes(adamSeed, consensus, vExpectedMiners, expectedCoordinator, pindexTip->nHeight + 1);
                    }
                }
                if (fSelected && pindexTip) {
                    CKey coordKey;
                    CBLSSecretKey blsKey;
                    bool fOpOnly = false;
                    if (ResolveLocalSigningKey(expectedCoordinator, pwalletMain, pindexTip->nHeight + 1, coordKey, blsKey, fOpOnly, pindexTip) &&
                        blsKey.IsValid()) {
                        if (!SignAdamOrDip3(adamSeed, coordKey, blsKey, fOpOnly, pblock->vAdamVRFProof, GetBLSDomainTag(BLSDomain::ADAM_VRF))) {
                            LogPrintf("generate RPC: Failed to sign VRF proof as coordinator\n");
                        }
                        if (!SignAdamOrDip3(pblock->GetHash(), coordKey, blsKey, fOpOnly, pblock->vAdamCoordinatorSig, GetBLSDomainTag(BLSDomain::ADAM_COORD))) {
                            LogPrintf("generate RPC: Failed to sign ADAM block as coordinator\n");
                        } else {
                            LogPrintf("generate RPC: Signed ADAM block as coordinator, hash: %s\n", pblock->GetHash().ToString());
                        }
                    } else {
                        LogPrintf("generate RPC ERROR: Cannot sign because no direct BLS key is associated with expected coordinator %s\n", expectedCoordinator.GetID().ToString());
                    }
                }
            } else {
                while (pblock->nNonce < std::numeric_limits<uint32_t>::max() &&
                        !CheckProofOfWork(pblock->GetHash(), pblock->nBits)) {
                    ++pblock->nNonce;
                }
                if (ShutdownRequested()) break;
                if (pblock->nNonce == std::numeric_limits<uint32_t>::max()) continue;
            }
        }

        CValidationState state;
        if (!ProcessNewBlock(state, nullptr, pblock, nullptr, g_connman.get()))
            throw JSONRPCError(RPC_INTERNAL_ERROR, "ProcessNewBlock, block not accepted");

        ++nHeight;
        blockHashes.push_back(pblock->GetHash().GetHex());

        // Check PoS if needed.
        if (!fPoS)
            fPoS = consensus.NetworkUpgradeActive(nHeight + 1, Consensus::UPGRADE_MODELD);
    }

    const int nGenerated = blockHashes.size();
    if (nGenerated == 0 || (!fPoS && nGenerated < nGenerate))
        throw JSONRPCError(RPC_INTERNAL_ERROR, "Couldn't create new blocks");

    return blockHashes;
}

UniValue setgenerate(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "setgenerate generate ( genproclimit )\n"
            "\nSet 'generate' true or false to turn generation on or off.\n"
            "Generation is limited to 'genproclimit' processors, -1 is unlimited.\n"
            "See the getgenerate call for the current setting.\n"

            "\nArguments:\n"
            "1. generate         (boolean, required) Set to true to turn on generation, false to turn off.\n"
            "2. genproclimit     (numeric, optional) Set the processor limit for when generation is on. Can be -1 for unlimited.\n"

            "\nExamples:\n"
            "\nSet the generation on with a limit of one processor\n" +
            HelpExampleCli("setgenerate", "true 1") +
            "\nCheck the setting\n" + HelpExampleCli("getgenerate", "") +
            "\nTurn off generation\n" + HelpExampleCli("setgenerate", "false") +
            "\nUsing json rpc\n" + HelpExampleRpc("setgenerate", "true, 1"));

    if (pwalletMain == NULL)
        throw JSONRPCError(RPC_METHOD_NOT_FOUND, "Method not found (disabled)");

    if (Params().IsRegTestNet())
        throw JSONRPCError(RPC_INVALID_REQUEST, "Use the generate method instead of setgenerate on regtest");

    bool fGenerate = true;
    if (request.params.size() > 0)
        fGenerate = request.params[0].get_bool();


    int nGenProcLimit = -1;
    if (request.params.size() > 1) {
        nGenProcLimit = request.params[1].get_int();
        if (nGenProcLimit == 0)
            fGenerate = false;
    }

    SetGenProcLimit(nGenProcLimit);
    GenerateBitcoins(fGenerate, pwalletMain, nGenProcLimit);

    return NullUniValue;
}

UniValue gethashespersec(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "gethashespersec\n"
            "\nReturns a recent hashes per second performance measurement while generating.\n"
            "See the getgenerate and setgenerate calls to turn generation on and off.\n"

            "\nResult:\n"
            "n            (numeric) The recent hashes per second when generation is on (will return 0 if generation is off)\n"

            "\nExamples:\n" +
            HelpExampleCli("gethashespersec", "") + HelpExampleRpc("gethashespersec", ""));

    if (GetTimeMillis() - nHPSTimerStart > 8000)
        return (int64_t)0;
    return (int64_t)dHashesPerSec;
}
#endif


UniValue getmininginfo(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "getmininginfo\n"
            "\nReturns a json object containing mining-related information."

            "\nResult:\n"
            "{\n"
            "  \"blocks\": nnn,             (numeric) The current block\n"
            "  \"currentblocksize\": nnn,   (numeric) The last block size\n"
            "  \"currentblocktx\": nnn,     (numeric) The last block transaction\n"
            "  \"difficulty\": xxx.xxxxx    (numeric) The current difficulty\n"
            "  \"errors\": \"...\"          (string) Current errors\n"
            "  \"generate\": true|false     (boolean) If the generation is on or off (see getgenerate or setgenerate calls)\n"
            "  \"genproclimit\": n          (numeric) The processor limit for generation. -1 if no generation. (see getgenerate or setgenerate calls)\n"
            "  \"hashespersec\": n          (numeric) The hashes per second of the generation, or 0 if no generation.\n"
            "  \"pooledtx\": n              (numeric) The size of the mem pool\n"
            "  \"testnet\": true|false      (boolean) If using testnet or not\n"
            "  \"chain\": \"xxxx\",         (string) current network name as defined in BIP70 (main, test, regtest)\n"
            "  \"adam_adaptive_pow_active\": true|false, (boolean) Whether Adaptive Registration PoW (active from Block 1) is active for registration puzzles\n"
            "  \"adam_zerocoin_pow_bits\": n (numeric) Current required leading-zero bits for Zero-Coin (0 KRISTA) registration PoW\n"
            "}\n"

            "\nExamples:\n" +
            HelpExampleCli("getmininginfo", "") + HelpExampleRpc("getmininginfo", ""));

    LOCK(cs_main);

    const CAdamAdaptivePoWStats powStats = GetAdamAdaptivePoWStats();

    UniValue obj(UniValue::VOBJ);
    obj.push_back(Pair("blocks", (int)chainActive.Height()));
    obj.push_back(Pair("currentblocksize", (uint64_t)nLastBlockSize));
    obj.push_back(Pair("currentblocktx", (uint64_t)nLastBlockTx));
    obj.push_back(Pair("difficulty", (double)GetDifficulty()));
    obj.push_back(Pair("errors", GetWarnings("statusbar")));
    obj.push_back(Pair("genproclimit", (int)GetArg("-genproclimit", -1)));
    obj.push_back(Pair("networkhashps", getnetworkhashps(request)));
    obj.push_back(Pair("pooledtx", (uint64_t)mempool.size()));
    obj.push_back(Pair("testnet", Params().NetworkID() == CBaseChainParams::TESTNET));
    obj.push_back(Pair("chain", Params().NetworkIDString()));
    obj.push_back(Pair("adam_adaptive_pow_active", powStats.fAdaptiveActive));
    obj.push_back(Pair("adam_zerocoin_pow_bits", powStats.nZeroCoinBits));
#ifdef ENABLE_WALLET
    obj.push_back(Pair("generate", getgenerate(request)));
    obj.push_back(Pair("hashespersec", gethashespersec(request)));
#endif
    return obj;
}


// NOTE: Unlike wallet RPC (which use BTC values), mining RPCs follow GBT (BIP 22) in using satoshi amounts
UniValue prioritisetransaction(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 3)
        throw std::runtime_error(
            "prioritisetransaction <txid> <priority delta> <fee delta>\n"
            "Accepts the transaction into mined blocks at a higher (or lower) priority\n"

            "\nArguments:\n"
            "1. \"txid\"       (string, required) The transaction id.\n"
            "2. priority delta (numeric, required) The priority to add or subtract.\n"
            "                  The transaction selection algorithm considers the tx as it would have a higher priority.\n"
            "                  (priority of a transaction is calculated: coinage * value_in_uKRISTA / txsize) \n"
            "3. fee delta      (numeric, required) The fee value (in uKRISTA) to add (or subtract, if negative).\n"
            "                  The fee is not actually paid, only the algorithm for selecting transactions into a block\n"
            "                  considers the transaction as it would have paid a higher (or lower) fee.\n"

            "\nResult\n"
            "true              (boolean) Returns true\n"

            "\nExamples:\n" +
            HelpExampleCli("prioritisetransaction", "\"txid\" 0.0 10000") + HelpExampleRpc("prioritisetransaction", "\"txid\", 0.0, 10000"));

    LOCK(cs_main);

    uint256 hash = ParseHashStr(request.params[0].get_str(), "txid");
    CAmount nAmount = request.params[2].get_int64();

    mempool.PrioritiseTransaction(hash, request.params[0].get_str(), request.params[1].get_real(), nAmount);
    return true;
}


// NOTE: Assumes a conclusive result; if result is inconclusive, it must be handled by caller
static UniValue BIP22ValidationResult(const CValidationState& state)
{
    if (state.IsValid())
        return NullUniValue;

    std::string strRejectReason = state.GetRejectReason();
    if (state.IsError())
        throw JSONRPCError(RPC_VERIFY_ERROR, strRejectReason);
    if (state.IsInvalid()) {
        if (strRejectReason.empty())
            return "rejected";
        return strRejectReason;
    }
    // Should be impossible
    return "valid?";
}

UniValue getblocktemplate(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 1)
        throw std::runtime_error(
            "getblocktemplate ( \"jsonrequestobject\" )\n"
            "\nIf the request parameters include a 'mode' key, that is used to explicitly select between the default 'template' request or a 'proposal'.\n"
            "It returns data needed to construct a block to work on.\n"
            "See https://en.bitcoin.it/wiki/BIP_0022 for full specification.\n"

            "\nArguments:\n"
            "1. \"jsonrequestobject\"       (string, optional) A json object in the following spec\n"
            "     {\n"
            "       \"mode\":\"template\"    (string, optional) This must be set to \"template\" or omitted\n"
            "       \"capabilities\":[       (array, optional) A list of strings\n"
            "           \"support\"           (string) client side supported feature, 'longpoll', 'coinbasetxn', 'coinbasevalue', 'proposal', 'serverlist', 'workid'\n"
            "           ,...\n"
            "         ]\n"
            "     }\n"
            "\n"

            "\nResult:\n"
            "{\n"
            "  \"version\" : n,                    (numeric) The block version\n"
            "  \"previousblockhash\" : \"xxxx\",    (string) The hash of current highest block\n"
            "  \"transactions\" : [                (array) contents of non-coinbase transactions that should be included in the next block\n"
            "      {\n"
            "         \"data\" : \"xxxx\",          (string) transaction data encoded in hexadecimal (byte-for-byte)\n"
            "         \"txid\" : \"xxxx\",          (string) transaction id encoded in little-endian hexadecimal\n"
            "         \"hash\" : \"xxxx\",          (string) hash encoded in little-endian hexadecimal (including witness data)\n"
            "         \"depends\" : [              (array) array of numbers \n"
            "             n                        (numeric) transactions before this one (by 1-based index in 'transactions' list) that must be present in the final block if this one is\n"
            "             ,...\n"
            "         ],\n"
            "         \"fee\": n,                   (numeric) difference in value between transaction inputs and outputs (in uKRISTA); for coinbase transactions, this is a negative Number of the total collected block fees (ie, not including the block subsidy); if key is not present, fee is unknown and clients MUST NOT assume there isn't one\n"
            "         \"sigops\" : n,               (numeric) total SigOps cost, as counted for purposes of block limits; if key is not present, sigop count is unknown and clients MUST NOT assume there aren't any\n"
            "         \"weight\" : n,               (numeric) total transaction weight, as counted for purposes of block limits\n"
            "         \"required\" : true|false     (boolean) if provided and true, this transaction must be in the final block\n"
            "      }\n"
            "      ,...\n"
            "  ],\n"
            "  \"coinbaseaux\" : {                  (json object) data that should be included in the coinbase's scriptSig content\n"
            "      \"flags\" : \"flags\"            (string) \n"
            "  },\n"
            "  \"coinbasevalue\" : n,               (numeric) maximum allowable input to coinbase transaction, including the generation award and transaction fees (in uKRISTA)\n"
            "  \"coinbasetxn\" : { ... },           (json object) information for coinbase transaction\n"
            "  \"target\" : \"xxxx\",               (string) The hash target\n"
            "  \"mintime\" : xxx,                   (numeric) The minimum timestamp appropriate for next block time in seconds since epoch (Jan 1 1970 GMT)\n"
            "  \"mutable\" : [                      (array of string) list of ways the block template may be changed \n"
            "     \"value\"                         (string) A way the block template may be changed, e.g. 'time', 'transactions', 'prevblock'\n"
            "     ,...\n"
            "  ],\n"
            "  \"noncerange\" : \"00000000ffffffff\",   (string) A range of valid nonces\n"
            "  \"sigoplimit\" : n,                 (numeric) limit of sigops in blocks\n"
            "  \"sizelimit\" : n,                  (numeric) limit of block size\n"
            "  \"weightlimit\" : n,                (numeric) limit of block weight\n"
            "  \"curtime\" : ttt,                  (numeric) current timestamp in seconds since epoch (Jan 1 1970 GMT)\n"
            "  \"bits\" : \"xxx\",                 (string) compressed target of next block\n"
            "  \"height\" : n,                     (numeric) The height of the next block\n"
            "  \"default_witness_commitment\" : \"xxxx\", (string, optional) a valid witness commitment for the unmodified block template\n"
            "  \"payee\" : \"xxx\",                (string) required payee for the next block\n"
            "  \"payee_amount\" : n,               (numeric) required amount to pay\n"
            "  \"votes\" : [\n                     (array) show vote candidates\n"
            "        { ... }                       (json object) vote candidate\n"
            "        ,...\n"
            "  ],\n"
            "  \"enforce_masternode_payments\" : true|false  (boolean) true, if masternode payments are enforced\n"
            "}\n"

            "\nExamples:\n" +
            HelpExampleCli("getblocktemplate", "") + HelpExampleRpc("getblocktemplate", ""));

    LOCK(cs_main);

    std::string strMode = "template";
    UniValue lpval = NullUniValue;
    CKeyID requestedMinerKeyID;
    bool fHasRequestedMiner = false;
    ExternalMinerKind requestedMinerKind = ExternalMinerKind::UNKNOWN;
    if (request.params.size() > 0) {
        const UniValue& oparam = request.params[0].get_obj();
        const UniValue& modeval = find_value(oparam, "mode");
        if (modeval.isStr())
            strMode = modeval.get_str();
        else if (modeval.isNull()) {
            /* Do nothing */
        } else
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid mode");
        lpval = find_value(oparam, "longpollid");

        const bool fHasCaps = find_value(oparam, "capabilities").isArray();
        const UniValue& mineraddrval = find_value(oparam, "mineraddress");
        if (mineraddrval.isStr() && !mineraddrval.get_str().empty()) {
            CTxDestination dest = DecodeDestination(mineraddrval.get_str());
            if (IsValidDestination(dest)) {
                const CKeyID* keyID = boost::get<CKeyID>(&dest);
                if (keyID && !keyID->IsNull()) {
                    requestedMinerKeyID = *keyID;
                    fHasRequestedMiner = true;
                }
            } else if (IsHex(mineraddrval.get_str())) {
                CPubKey reqPk(ParseHex(mineraddrval.get_str()));
                if (reqPk.IsValid()) {
                    requestedMinerKeyID = reqPk.GetID();
                    fHasRequestedMiner = true;
                }
            }
        }
        if (fHasRequestedMiner) {
            requestedMinerKind = fHasCaps ? ExternalMinerKind::CPUMINER : ExternalMinerKind::CCMINER;
        }

        if (strMode == "proposal") {
            const UniValue& dataval = find_value(oparam, "data");
            if (!dataval.isStr())
                throw JSONRPCError(RPC_TYPE_ERROR, "Missing data String key for proposal");

            CBlock block;
            if (!DecodeHexBlk(block, dataval.get_str()))
                throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "Block decode failed");

            uint256 hash = block.GetHash();
            BlockMap::iterator mi = mapBlockIndex.find(hash);
            if (mi != mapBlockIndex.end()) {
                CBlockIndex* pindex = mi->second;
                if (pindex->IsValid(BLOCK_VALID_SCRIPTS))
                    return "duplicate";
                if (pindex->nStatus & BLOCK_FAILED_MASK)
                    return "duplicate-invalid";
                return "duplicate-inconclusive";
            }

            CBlockIndex* const pindexPrev = chainActive.Tip();
            // TestBlockValidity only supports blocks built on the current Tip
            if (!pindexPrev || block.hashPrevBlock != pindexPrev->GetBlockHash())
                return "inconclusive-not-best-prevblk";
            CValidationState state;
            TestBlockValidity(state, block, pindexPrev, false, true);
            return BIP22ValidationResult(state);
        }
    }

    if (strMode != "template")
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid mode");

    RecordExternalAdamMinerPoll(requestedMinerKeyID, !fHasRequestedMiner, requestedMinerKind);

    CBlockIndex* pindexPrevTmp = chainActive.Tip();
    if (pindexPrevTmp && IsAdamActive(pindexPrevTmp->nHeight + 1, Params().GetConsensus())) {
        uint256 adamSeed = GetAdamSeed(pindexPrevTmp);
        const Consensus::Params& consensus = Params().GetConsensus();
        std::vector<CPubKey> vExpectedMiners;
        std::vector<CPubKey> vStandbyMiners;
        CPubKey expectedCoordinator;
        if (SelectAdamNodes(adamSeed, consensus, vExpectedMiners, expectedCoordinator, pindexPrevTmp->nHeight + 1, nullptr, &vStandbyMiners)) {
            const size_t nPrimarySize = vExpectedMiners.size();
            std::vector<bool> vStandbyUnlocked(vStandbyMiners.size(), false);
            int64_t nElapsedTipSecs = std::max<int64_t>(0, GetAdjustedTime() - pindexPrevTmp->GetBlockTime());
            if (nElapsedTipSecs >= ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS && !vStandbyMiners.empty()) {
                int nSlot = 1 + (int)((nElapsedTipSecs - ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS) / ADAM_COMMITTEE_FALLBACK_SLOT_SECS);
                std::set<CPubKey> coinLockKeys;
                GetAdamMinerPool(pindexPrevTmp->nHeight, nullptr, nullptr, &coinLockKeys);
                auto getTrack = [&](const CPubKey& k) -> int {
                    return (coinLockKeys.count(k) > 0) ? 0 : 1;
                };
                size_t nPrimaryInTrack[2] = {0, 0};
                for (const auto& pk : vExpectedMiners) {
                    nPrimaryInTrack[getTrack(pk)]++;
                }
                size_t nStandbySeenInTrack[2] = {0, 0};
                for (size_t s = 0; s < vStandbyMiners.size(); ++s) {
                    int t = getTrack(vStandbyMiners[s]);
                    if (nStandbySeenInTrack[t] < nPrimaryInTrack[t] + (size_t)nSlot) {
                        vStandbyUnlocked[s] = true;
                    }
                    nStandbySeenInTrack[t]++;
                    vExpectedMiners.push_back(vStandbyMiners[s]);
                }
            }
            int minerIdx = -1;
            int matchedRequestedIdx = -1;
            std::vector<size_t> vUnsolvedLocalIndices;
            CPubKey myMinerKey;
            for (size_t i = 0; i < vExpectedMiners.size(); ++i) {
                if (i >= nPrimarySize && !vStandbyUnlocked[i - nPrimarySize]) {
                    continue;
                }
                // External GBT puzzleheader is fixed at 80 bytes (32B seed + 1B len + 33B compressed pubkey + 10B pad + 4B nonce).
                // Skip 65-byte uncompressed keys here to prevent CWE-122 buffer overflow; internal SolveAdamPuzzle handles uncompressed keys.
                if (!vExpectedMiners[i].IsCompressed() || vExpectedMiners[i].size() != 33) {
                    continue;
                }
                CKey dummyKey;
                CBLSSecretKey dummyBls;
                bool fOpOnly = false;
#ifdef ENABLE_WALLET
                CWallet* pSigningWallet = pwalletMain;
#else
                CWallet* pSigningWallet = nullptr;
#endif
                bool hasKey = ResolveLocalSigningKey(vExpectedMiners[i], pSigningWallet, pindexPrevTmp->nHeight + 1, dummyKey, dummyBls, fOpOnly, pindexPrevTmp);
                if (hasKey) {
                    bool alreadySolved = false;
                    std::vector<unsigned char> vchCachedSol;
                    bool hasCachedSol = false;
                    {
                        LOCK(cs_adam_solutions);
                        auto it = mapAdamSolutionsCache.find(pindexPrevTmp->GetBlockHash());
                        if (it != mapAdamSolutionsCache.end()) {
                            auto solIt = it->second.find(vExpectedMiners[i]);
                            if (solIt != it->second.end()) {
                                vchCachedSol = solIt->second;
                                hasCachedSol = true;
                            }
                        }
                    }
                    if (hasCachedSol) {
                        int nNextHeight = pindexPrevTmp->nHeight + 1;
                        int nVersion = consensus.NetworkUpgradeActive(nNextHeight, Consensus::UPGRADE_MODELD) ? 12 : 3;
                        CBlockHeader dummyHeader;
                        dummyHeader.nVersion = nVersion;
                        unsigned int nBits = GetNextWorkRequired(pindexPrevTmp, &dummyHeader);
                        if (VerifyAdamSolution(pindexPrevTmp->GetBlockHash(), adamSeed, vExpectedMiners[i], vchCachedSol, nBits, nVersion, nNextHeight, (int)i)) {
                            alreadySolved = true;
                        } else {
                            LOCK(cs_adam_solutions);
                            auto it = mapAdamSolutionsCache.find(pindexPrevTmp->GetBlockHash());
                            if (it != mapAdamSolutionsCache.end()) {
                                it->second.erase(vExpectedMiners[i]);
                            }
                        }
                    }
                    if (!alreadySolved) {
                        vUnsolvedLocalIndices.push_back(i);
                        if (fHasRequestedMiner && matchedRequestedIdx < 0 && vExpectedMiners[i].GetID() == requestedMinerKeyID) {
                            matchedRequestedIdx = (int)i;
                        }
                    }
                }
            }
            if (matchedRequestedIdx >= 0) {
                minerIdx = matchedRequestedIdx;
                myMinerKey = vExpectedMiners[minerIdx];
            } else if (!vUnsolvedLocalIndices.empty()) {
                size_t pickPos = 0;
                if (fHasRequestedMiner) {
                    CHashWriter ssPick(SER_GETHASH, 0);
                    ssPick << pindexPrevTmp->GetBlockHash() << requestedMinerKeyID;
                    pickPos = (size_t)(ssPick.GetHash().GetUint64(0) % vUnsolvedLocalIndices.size());
                }
                minerIdx = (int)vUnsolvedLocalIndices[pickPos];
                myMinerKey = vExpectedMiners[minerIdx];
            }

            int algo1 = -1, algo2 = -1, algo3 = -1;
            if (minerIdx >= 0) {
                if (myMinerKey.IsValid()) {
                    RecordExternalAdamMinerPoll(myMinerKey.GetID(), false);
                }
                GetAdam3PermutationAlgos(pindexPrevTmp->GetBlockHash(), myMinerKey, algo1, algo2, algo3);

                CBlockHeader dummyHeader;
                int nNextHeight = pindexPrevTmp->nHeight + 1;
                dummyHeader.nVersion = 12;
                unsigned int nBits = GetNextWorkRequired(pindexPrevTmp, &dummyHeader);
                uint256 bnTarget = uint256().SetCompact(nBits);
                uint256 scaledTarget = bnTarget;
                if (!Params().IsRegTestNet()) {
                    scaledTarget = bnTarget << consensus.nAdamDifficultyShiftV2;
                    uint256 powLimit = consensus.powLimit;
                    if (scaledTarget > powLimit || scaledTarget < bnTarget) {
                        scaledTarget = powLimit;
                    }
                } else {
                    scaledTarget = ~UINT256_ZERO;
                }

                CDataStream ssInput(SER_GETHASH, 0);
                ssInput << adamSeed;
                ssInput << myMinerKey;

                std::vector<unsigned char> puzzleHeader(80, 0);
                if (ssInput.size() > 76) {
                    throw JSONRPCError(RPC_INTERNAL_ERROR, "Serialized ADAM puzzle input exceeds 76-byte header prefix");
                }
                memcpy(&puzzleHeader[0], &ssInput[0], ssInput.size());

                UniValue aCaps(UniValue::VARR);
                UniValue result(UniValue::VOBJ);
                result.push_back(Pair("capabilities", aCaps));
                result.push_back(Pair("version", dummyHeader.nVersion));
                result.push_back(Pair("previousblockhash", pindexPrevTmp->GetBlockHash().GetHex()));
                result.push_back(Pair("transactions", UniValue(UniValue::VARR)));
                result.push_back(Pair("target", scaledTarget.GetHex()));
                result.push_back(Pair("bits", strprintf("%08x", nBits)));
                result.push_back(Pair("height", (int64_t)nNextHeight));
                result.push_back(Pair("curtime", (int64_t)GetTime()));
                result.push_back(Pair("puzzleheader", HexStr(puzzleHeader.begin(), puzzleHeader.end())));
                std::string powalgo = GetAdamPuzzleAlgoName(algo1) + "+" + GetAdamPuzzleAlgoName(algo2) + "+" + GetAdamPuzzleAlgoName(algo3) + "+" + std::to_string(minerIdx);
                result.push_back(Pair("powalgo", powalgo));
                return result;
            }

            // Node is not elected for the current block (or already solved its puzzle for this tip).
            // Return a clean waiting response without falling through to CreateNewBlock(OP_TRUE).
            UniValue aCaps(UniValue::VARR);
            UniValue result(UniValue::VOBJ);
            result.push_back(Pair("capabilities", aCaps));
            result.push_back(Pair("version", 12));
            result.push_back(Pair("previousblockhash", pindexPrevTmp->GetBlockHash().GetHex()));
            result.push_back(Pair("transactions", UniValue(UniValue::VARR)));
            result.push_back(Pair("height", (int64_t)(pindexPrevTmp->nHeight + 1)));
            result.push_back(Pair("curtime", (int64_t)GetTime()));
            result.push_back(Pair("status", "waiting_for_election"));
            return result;
        }

        // Active quorum / miner pool is empty (SelectAdamNodes == false); return waiting_for_election without falling through to classic BIP22
        UniValue aCaps(UniValue::VARR);
        UniValue result(UniValue::VOBJ);
        result.push_back(Pair("capabilities", aCaps));
        result.push_back(Pair("version", 12));
        result.push_back(Pair("previousblockhash", pindexPrevTmp->GetBlockHash().GetHex()));
        result.push_back(Pair("transactions", UniValue(UniValue::VARR)));
        result.push_back(Pair("height", (int64_t)(pindexPrevTmp->nHeight + 1)));
        result.push_back(Pair("curtime", (int64_t)GetTime()));
        result.push_back(Pair("status", "waiting_for_election"));
        return result;
    }

    if(!g_connman)
        throw JSONRPCError(RPC_CLIENT_P2P_DISABLED, "Error: Peer-to-peer functionality missing or disabled");

    // if (g_connman->GetNodeCount(CConnman::CONNECTIONS_ALL) == 0)
    //     throw JSONRPCError(RPC_CLIENT_NOT_CONNECTED, "KRISTA is not connected!");

    if (IsInitialBlockDownload())
        throw JSONRPCError(RPC_CLIENT_IN_INITIAL_DOWNLOAD, "KRISTA is downloading blocks...");

    static unsigned int nTransactionsUpdatedLast;

    if (!lpval.isNull()) {
        // Wait to respond until either the best block changes, OR a minute has passed and there are more transactions
        uint256 hashWatchedChain;
        std::chrono::steady_clock::time_point checktxtime;
        unsigned int nTransactionsUpdatedLastLP;

        if (lpval.isStr()) {
            // Format: <hashBestChain><nTransactionsUpdatedLast>
            std::string lpstr = lpval.get_str();
            if (lpstr.size() < 64) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid longpollid");
            }

            hashWatchedChain.SetHex(lpstr.substr(0, 64));
            nTransactionsUpdatedLastLP = atoi64(lpstr.substr(64));
        } else {
            // NOTE: Spec does not specify behaviour for non-string longpollid, but this makes testing easier
            CBlockIndex* pTip = chainActive.Tip();
            if (!pTip)
                throw JSONRPCError(RPC_IN_WARMUP, "Chain tip not available");
            hashWatchedChain = pTip->GetBlockHash();
            nTransactionsUpdatedLastLP = nTransactionsUpdatedLast;
        }

        // Release the wallet and main lock while waiting
        LEAVE_CRITICAL_SECTION(cs_main);
        {
            checktxtime = std::chrono::steady_clock::now() + std::chrono::minutes(1);

            WAIT_LOCK(g_best_block_mutex, lock);
            while (g_best_block == hashWatchedChain && IsRPCRunning()) {
                if (g_best_block_cv.wait_until(lock, checktxtime) == std::cv_status::timeout)
                {
                    // Timeout: Check transactions for update
                    if (mempool.GetTransactionsUpdated() != nTransactionsUpdatedLastLP)
                        break;
                    checktxtime += std::chrono::seconds(10);
                }
            }
        }
        ENTER_CRITICAL_SECTION(cs_main);

        if (!IsRPCRunning())
            throw JSONRPCError(RPC_CLIENT_NOT_CONNECTED, "Shutting down");
        // TODO: Maybe recheck connections/IBD and (if something wrong) send an expires-immediately template to stop miners?
    }

    // Update block
    static CBlockIndex* pindexPrev;
    static int64_t nStart;
    static CBlockTemplate* pblocktemplate;
    if (pindexPrev != chainActive.Tip() ||
        (mempool.GetTransactionsUpdated() != nTransactionsUpdatedLast && GetTime() - nStart > 5)) {
        // Clear pindexPrev so future calls make a new block, despite any failures from here on
        pindexPrev = NULL;

        // Store the chainActive.Tip() used before CreateNewBlock, to avoid races
        nTransactionsUpdatedLast = mempool.GetTransactionsUpdated();
        CBlockIndex* pindexPrevNew = chainActive.Tip();
        nStart = GetTime();

        // Create new block
        if (pblocktemplate) {
            delete pblocktemplate;
            pblocktemplate = NULL;
        }
        CScript scriptDummy = CScript() << OP_TRUE;
        pblocktemplate = CreateNewBlock(scriptDummy, pwalletMain, false);
        if (!pblocktemplate)
            throw JSONRPCError(RPC_OUT_OF_MEMORY, "Out of memory");

        // Need to update only after we know CreateNewBlock succeeded
        pindexPrev = pindexPrevNew;
    }
    CBlock* pblock = &pblocktemplate->block; // pointer for convenience

    // Update nTime
    UpdateTime(pblock, pindexPrev);
    pblock->nNonce = 0;

    const bool fSegWitActive = (pindexPrev->nHeight + 1 >= 1);

    UniValue aCaps(UniValue::VARR); aCaps.push_back("proposal");

    UniValue transactions(UniValue::VARR);
    std::map<uint256, int64_t> setTxIndex;
    int i = 0;
    for (CTransaction& tx : pblock->vtx) {
        uint256 txHash = tx.GetHash();
        setTxIndex[txHash] = i++;

        if (tx.IsCoinBase())
            continue;

        UniValue entry(UniValue::VOBJ);

        entry.push_back(Pair("data", EncodeHexTx(tx)));

        entry.push_back(Pair("txid", txHash.GetHex()));
        entry.push_back(Pair("hash", tx.GetWitnessHash().GetHex()));

        UniValue deps(UniValue::VARR);
        for (const CTxIn& in : tx.vin) {
            if (setTxIndex.count(in.prevout.hash))
                deps.push_back(setTxIndex[in.prevout.hash]);
        }
        entry.push_back(Pair("depends", deps));

        int index_in_template = i - 1;
        entry.push_back(Pair("fee", pblocktemplate->vTxFees[index_in_template]));
        entry.push_back(Pair("sigops", pblocktemplate->vTxSigOps[index_in_template]));
        entry.push_back(Pair("weight", (int64_t)GetTransactionWeight(tx)));

        transactions.push_back(entry);
    }

    UniValue aux(UniValue::VOBJ);
    aux.push_back(Pair("flags", HexStr(COINBASE_FLAGS.begin(), COINBASE_FLAGS.end())));

    uint256 hashTarget = uint256().SetCompact(pblock->nBits);

    static UniValue aMutable(UniValue::VARR);
    if (aMutable.empty()) {
        aMutable.push_back("time");
        aMutable.push_back("transactions");
        aMutable.push_back("prevblock");
    }

    UniValue aVotes(UniValue::VARR);

    UniValue result(UniValue::VOBJ);
    result.push_back(Pair("capabilities", aCaps));
    result.push_back(Pair("version", pblock->nVersion));
    result.push_back(Pair("previousblockhash", pblock->hashPrevBlock.GetHex()));
    result.push_back(Pair("transactions", transactions));
    result.push_back(Pair("coinbaseaux", aux));
    result.push_back(Pair("coinbasevalue", (int64_t)pblock->vtx[0].GetValueOut()));
    CBlockIndex* pTipCur = chainActive.Tip();
    result.push_back(Pair("longpollid", (pTipCur ? pTipCur->GetBlockHash() : pblock->hashPrevBlock).GetHex() + i64tostr(nTransactionsUpdatedLast)));
    result.push_back(Pair("target", hashTarget.GetHex()));
    result.push_back(Pair("mintime", (int64_t)pindexPrev->GetMedianTimePast() + 1));
    result.push_back(Pair("mutable", aMutable));
    result.push_back(Pair("noncerange", "00000000ffffffff"));
    if (fSegWitActive) {
        UniValue aRules(UniValue::VARR);
        aRules.push_back("segwit");
        result.push_back(Pair("rules", aRules));
        result.push_back(Pair("sigoplimit", (int64_t)MAX_BLOCK_SIGOPS_COST));
        result.push_back(Pair("sizelimit", (int64_t)MAX_BLOCK_WEIGHT));
        result.push_back(Pair("weightlimit", (int64_t)MAX_BLOCK_WEIGHT));
        if (!pblocktemplate->vchCoinbaseCommitment.empty()) {
            result.push_back(Pair("default_witness_commitment", HexStr(pblocktemplate->vchCoinbaseCommitment)));
        }
    } else {
        result.push_back(Pair("sigoplimit", (int64_t)MAX_BLOCK_SIGOPS_CURRENT));
        result.push_back(Pair("sizelimit", (int64_t)MAX_BLOCK_SIZE_CURRENT));
    }
    result.push_back(Pair("curtime", pblock->GetBlockTime()));
    result.push_back(Pair("bits", strprintf("%08x", pblock->nBits)));
    result.push_back(Pair("height", (int64_t)(pindexPrev->nHeight + 1)));
    result.push_back(Pair("votes", aVotes));
    result.push_back(Pair("enforce_masternode_payments", true));

    if (pblock->nVersion >= 12) {
        UniValue miners(UniValue::VARR);
        for (const auto& key : pblock->vAdamMiners) {
            miners.push_back(HexStr(key.begin(), key.end()));
        }
        result.push_back(Pair("adamminers", miners));

        UniValue solutions(UniValue::VARR);
        for (const auto& sol : pblock->vAdamSolutions) {
            solutions.push_back(HexStr(sol.begin(), sol.end()));
        }
        result.push_back(Pair("adamsolutions", solutions));

        result.push_back(Pair("adamvrfproof", HexStr(pblock->vAdamVRFProof.begin(), pblock->vAdamVRFProof.end())));
        result.push_back(Pair("adamcoordinatorsig", HexStr(pblock->vAdamCoordinatorSig.begin(), pblock->vAdamCoordinatorSig.end())));
    }

    return result;
}

class submitblock_StateCatcher : public CValidationInterface
{
public:
    uint256 hash;
    bool found;
    CValidationState state;

    submitblock_StateCatcher(const uint256& hashIn) : hash(hashIn), found(false), state(){};

protected:
    virtual void BlockChecked(const CBlock& block, const CValidationState& stateIn)
    {
        if (block.GetHash() != hash)
            return;
        found = true;
        state = stateIn;
    };
};

UniValue submitblock(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "submitblock \"hexdata\" ( \"jsonparametersobject\" )\n"
            "\nAttempts to submit new block to network.\n"
            "The 'jsonparametersobject' parameter is currently ignored.\n"
            "See https://en.bitcoin.it/wiki/BIP_0022 for full specification.\n"

            "\nArguments\n"
            "1. \"hexdata\"    (string, required) the hex-encoded block data to submit\n"
            "2. \"jsonparametersobject\"     (string, optional) object of optional parameters\n"
            "    {\n"
            "      \"workid\" : \"id\"    (string, optional) if the server provided a workid, it MUST be included with submissions\n"
            "    }\n"

            "\nResult:\n"

            "\nExamples:\n" +
            HelpExampleCli("submitblock", "\"mydata\"") + HelpExampleRpc("submitblock", "\"mydata\""));

    std::string hexData = request.params[0].get_str();
    if (hexData.size() == 160) {
        if (!IsHex(hexData)) {
            throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "Block decode failed: invalid hex data");
        }
        std::vector<unsigned char> puzData = ParseHex(hexData);
        if (puzData.size() != 80) {
            throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "Block decode failed: invalid puzzle data length");
        }
        uint256 adamSeed;
        memcpy(adamSeed.begin(), &puzData[0], 32);
        
        CPubKey minerKey;
        minerKey.Set(&puzData[33], &puzData[33] + 33);
        
        uint32_t nNonce;
        memcpy(&nNonce, &puzData[76], 4);

        CDataStream ssInput(SER_GETHASH, 0);
        ssInput << adamSeed;
        ssInput << minerKey;
        ssInput << nNonce;

        CBlockIndex* pindexPrev = nullptr;
        uint256 tipHash;
        int nNextHeight = 0;
        int algo1 = -1, algo2 = -1, algo3 = -1;
        int minerIdx = -1;
        unsigned int nBits = 0;
        CBlockHeader dummyHeader;
        {
            LOCK(cs_main);
            pindexPrev = chainActive.Tip();
            if (!pindexPrev || adamSeed != GetAdamSeed(pindexPrev)) {
                LogPrintf("submitblock: Stale ADAM puzzle solution rejected (submitted seed=%s, current seed=%s)\n",
                    adamSeed.ToString(), pindexPrev ? GetAdamSeed(pindexPrev).ToString() : "null");
                return "stale-prevblk";
            }
            tipHash = pindexPrev->GetBlockHash();
            nNextHeight = pindexPrev->nHeight + 1;
            std::vector<CPubKey> vExpectedMiners;
            std::vector<CPubKey> vStandbyMiners;
            CPubKey expectedCoordinator;
            if (SelectAdamNodes(adamSeed, Params().GetConsensus(), vExpectedMiners, expectedCoordinator, nNextHeight, nullptr, &vStandbyMiners)) {
                for (size_t i = 0; i < vExpectedMiners.size(); ++i) {
                    if (vExpectedMiners[i] == minerKey) {
                        minerIdx = i;
                        break;
                    }
                }
                if (minerIdx < 0) {
                    for (size_t s = 0; s < vStandbyMiners.size(); ++s) {
                        if (vStandbyMiners[s] == minerKey) {
                            minerIdx = (int)vExpectedMiners.size() + (int)s;
                            break;
                        }
                    }
                }
                if (minerIdx >= 0) {
                    GetAdam3PermutationAlgos(tipHash, minerKey, algo1, algo2, algo3);
                }
            }
            dummyHeader.nVersion = 12;
            nBits = GetNextWorkRequired(pindexPrev, &dummyHeader);
        }

        CKey privKey;
        CBLSSecretKey blsKey;
        bool fOpOnly = false;
#ifdef ENABLE_WALLET
        CWallet* pSigningWallet = pwalletMain;
#else
        CWallet* pSigningWallet = nullptr;
#endif
        if (!ResolveLocalSigningKey(minerKey, pSigningWallet, nNextHeight, privKey, blsKey, fOpOnly, pindexPrev) ||
            !blsKey.IsValid()) {
            LogPrintf("submitblock: Signing key for miner %s not found\n", minerKey.GetID().ToString());
            return "miner-key-not-found";
        }

        if (minerIdx < 0) {
            LogPrintf("submitblock: Miner %s was not elected for height %d\n", minerKey.GetID().ToString(), nNextHeight);
            return "not-elected";
        }
        uint256 hash3 = CalculateAdamPuzzleHash(algo3, (const unsigned char*)&ssInput[0], (const unsigned char*)&ssInput[0] + ssInput.size());
        int i_factor = minerIdx + 1;
        arith_uint256 val1 = UintToArith256(hash3) * i_factor;
        uint256 multiplied1 = ArithToUint256(val1);

        uint256 hash2 = CalculateAdamPuzzleHash(algo2, multiplied1.begin(), multiplied1.begin() + 32);
        arith_uint256 val2 = UintToArith256(hash2) * i_factor;
        uint256 multiplied2 = ArithToUint256(val2);

        uint256 puzzleHash = CalculateAdamPuzzleHash(algo1, multiplied2.begin(), multiplied2.begin() + 32);

        uint256 bnTarget = uint256().SetCompact(nBits);
        uint256 scaledTarget = bnTarget;
        if (!Params().IsRegTestNet()) {
            const auto& consensusParams = Params().GetConsensus();
            scaledTarget = bnTarget << consensusParams.nAdamDifficultyShiftV2;
            uint256 powLimit = Params().GetConsensus().powLimit;
            if (scaledTarget > powLimit || scaledTarget < bnTarget) {
                scaledTarget = powLimit;
            }
        } else {
            scaledTarget = ~UINT256_ZERO;
        }

        if (puzzleHash > scaledTarget) {
            LogPrintf("submitblock: Puzzle hash does not meet difficulty target. puzzleHash=%s, scaledTarget=%s, nBits=%08x\n",
                puzzleHash.ToString(), scaledTarget.ToString(), nBits);
            return "high-hash";
        }

        std::vector<unsigned char> vchSig;
        if (blsKey.IsValid()) {
            const std::string& solDst = GetBLSDomainTag(BLSDomain::ADAM_SOL);
            if (!SignAdamOrDip3(puzzleHash, privKey, blsKey, fOpOnly, vchSig, solDst)) {
                LogPrintf("submitblock: Failed to sign puzzle hash for miner %s\n", minerKey.GetID().ToString());
                return "bls-sign-failed";
            }
        } else {
            LogPrintf("submitblock: No direct BLS key is associated with miner key %s\n", minerKey.GetID().ToString());
            return "bls-key-missing";
        }

        CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
        ss << nNonce << vchSig;
        std::vector<unsigned char> vchSolution(ss.begin(), ss.end());

        {
            LOCK(cs_main);
            if (!VerifyAdamSolution(tipHash, adamSeed, minerKey, vchSolution, nBits, dummyHeader.nVersion, nNextHeight, minerIdx)) {
                LogPrintf("submitblock: Constructed solution failed VerifyAdamSolution for miner %s\n", minerKey.GetID().ToString());
                return "invalid-solution";
            }
        }

        bool shouldBroadcast = false;
        {
            LOCK(cs_adam_solutions);
            auto& solutionsForBlock = mapAdamSolutionsCache[tipHash];
            if (solutionsForBlock.find(minerKey) == solutionsForBlock.end()) {
                solutionsForBlock[minerKey] = vchSolution;
                shouldBroadcast = true;
            }
            RecordAdamSolutionTimestampLocked(tipHash, minerKey);
        }

        if (shouldBroadcast) {
            CAdamSolutionMsg solMsg;
            solMsg.hashPrevBlock = tipHash;
            solMsg.minerKey = minerKey;
            solMsg.vchSolution = vchSolution;

            if (g_connman) {
                g_connman->ForEachNode([&solMsg](CNode* pnode) {
                    if (!pnode->fSuccessfullyConnected || pnode->fDisconnect || pnode->fFeeler || pnode->fPauseSend) {
                        return;
                    }
                    g_connman->PushMessage(pnode, CNetMsgMaker(pnode->GetSendVersion()).Make(NetMsgType::ADAMSOL, solMsg));
                });
                LogPrintf("submitblock: Broadcasted adamsol solved via cpuminer-opt for miner key %s and tip %s\n",
                    minerKey.GetID().ToString(), tipHash.ToString());
            }
        }
        if (!fGenerateBitcoins) {
            TryAssembleCoordinatorBlockAsync(tipHash);
        }
        return "valid";
    }

    CBlock block;
    if (!DecodeHexBlk(block, hexData))
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "Block decode failed");

    if (block.vtx.empty() || !block.vtx[0].IsCoinBase()) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "Block does not start with a coinbase");
    }

    if (block.nVersion >= 12 && block.vAdamCoordinatorSig.empty()) {
        CBlockIndex* pindexTip = nullptr;
        uint256 adamSeed;
        std::vector<CPubKey> vExpectedMiners;
        CPubKey expectedCoordinator;
        bool fSelected = false;
        {
            LOCK(cs_main);
            pindexTip = chainActive.Tip();
            if (pindexTip) {
                adamSeed = GetAdamSeed(pindexTip);
                fSelected = SelectAdamNodes(adamSeed, Params().GetConsensus(), vExpectedMiners, expectedCoordinator, pindexTip->nHeight + 1);
            }
        }
        if (fSelected && pindexTip) {
            CKey coordKey;
            CBLSSecretKey blsKey;
            bool fOpOnly = false;
#ifdef ENABLE_WALLET
            CWallet* pSigningWallet = pwalletMain;
#else
            CWallet* pSigningWallet = nullptr;
#endif
            if (ResolveLocalSigningKey(expectedCoordinator, pSigningWallet, pindexTip->nHeight + 1, coordKey, blsKey, fOpOnly, pindexTip) &&
                blsKey.IsValid()) {
                const std::string& coordDst = GetBLSDomainTag(BLSDomain::ADAM_COORD);
                if (SignAdamOrDip3(block.GetHash(), coordKey, blsKey, fOpOnly, block.vAdamCoordinatorSig, coordDst)) {
                    LogPrintf("submitblock: Signed ADAM block as coordinator, hash: %s\n", block.GetHash().ToString());
                } else {
                    LogPrintf("submitblock ERROR: Failed to sign ADAM block as coordinator\n");
                }
            } else {
                LogPrintf("submitblock ERROR: Cannot sign block as coordinator because no direct BLS key is associated with expected coordinator %s\n", expectedCoordinator.GetID().ToString());
            }
        }
    }

    uint256 hash = block.GetHash();
    bool fBlockPresent = false;
    {
        LOCK(cs_main);
        BlockMap::iterator mi = mapBlockIndex.find(hash);
        if (mi != mapBlockIndex.end()) {
            CBlockIndex* pindex = mi->second;
            if (pindex->IsValid(BLOCK_VALID_SCRIPTS))
                return "duplicate";
            if (pindex->nStatus & BLOCK_FAILED_MASK)
                return "duplicate-invalid";
            // Otherwise, we might only have the header - process the block before returning
            fBlockPresent = true;
        }
    }

    CValidationState state;
    submitblock_StateCatcher sc(block.GetHash());
    RegisterValidationInterface(&sc);
    struct ValidationUnregisterGuard {
        submitblock_StateCatcher* catcher;
        ~ValidationUnregisterGuard() { UnregisterValidationInterface(catcher); }
    } scGuard{&sc};
    bool fAccepted = ProcessNewBlock(state, nullptr, &block, nullptr, g_connman.get());
    if (fBlockPresent) {
        if (fAccepted && !sc.found)
            return "duplicate-inconclusive";
        return "duplicate";
    }
    if (fAccepted) {
        if (!sc.found)
            return "inconclusive";
        state = sc.state;
    }
    return BIP22ValidationResult(state);
}

UniValue estimatefee(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "estimatefee nblocks\n"
            "\nEstimates the approximate fee per kilobyte\n"
            "needed for a transaction to begin confirmation\n"
            "within nblocks blocks.\n"

            "\nArguments:\n"
            "1. nblocks     (numeric)\n"

            "\nResult:\n"
            "n :    (numeric) estimated fee-per-kilobyte\n"
            "\n"
            "-1.0 is returned if not enough transactions and\n"
            "blocks have been observed to make an estimate.\n"

            "\nExample:\n" +
            HelpExampleCli("estimatefee", "6"));

    RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VNUM));

    int nBlocks = request.params[0].get_int();
    if (nBlocks < 1)
        nBlocks = 1;

    CFeeRate feeRate = mempool.estimateFee(nBlocks);
    if (feeRate == CFeeRate(0))
        return -1.0;

    return ValueFromAmount(feeRate.GetFeePerK());
}

UniValue estimatesmartfee(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
                "estimatesmartfee conf_target ( \"estimate_mode\" )\n"
                "\nEstimates the approximate fee per kilobyte needed for a transaction to begin\n"
                "confirmation within conf_target blocks if possible and return the number of blocks\n"
                "for which the estimate is valid. Uses virtual transaction size as defined in BIP 141.\n"
                "\nArguments:\n"
                "1. conf_target     (numeric) Confirmation target in blocks (1 - 1008)\n"
                "2. estimate_mode   (string, optional, default=CONSERVATIVE) The fee estimate mode.\n"
                "                   Whether to return a more conservative estimate which also satisfies\n"
                "                   a longer history. A conservative estimate potentially returns a\n"
                "                   higher feerate and is more likely to be sufficient for the desired\n"
                "                   target, but is not as responsive to short term drops in the\n"
                "                   prevailing fee market. Must be one of:\n"
                "       \"UNSET\"\n"
                "       \"ECONOMICAL\"\n"
                "       \"CONSERVATIVE\"\n"
                "\nResult:\n"
                "{\n"
                "  \"feerate\" : x.x,     (numeric, optional) estimate fee rate in " + CURRENCY_UNIT + "/kB\n"
                "  \"errors\": [ str... ] (json array of strings, optional) Errors encountered during processing\n"
                "  \"blocks\" : n         (numeric) block number where estimate was found\n"
                "}\n"
                "\nExample:\n"
                + HelpExampleCli("estimatesmartfee", "6")
                + HelpExampleRpc("estimatesmartfee", "6, \"ECONOMICAL\"")
        );

    RPCTypeCheck(request.params, {UniValue::VNUM, UniValue::VSTR}, true);
    if (request.params[0].isNull() || !request.params[0].isNum()) {
        throw JSONRPCError(RPC_TYPE_ERROR, "Invalid type for conf_target, expected number");
    }

    int maxTarget = static_cast<int>(LONG_BLOCK_PERIODS * LONG_SCALE);
    int nBlocks = request.params[0].get_int();
    if (nBlocks < 1 || nBlocks > maxTarget) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Invalid conf_target, must be between 1 and %d", maxTarget));
    }

    bool conservative = true;
    if (request.params.size() > 1 && !request.params[1].isNull()) {
        std::string mode = request.params[1].get_str();
        for (char& ch : mode) {
            if (ch >= 'a' && ch <= 'z') {
                ch = static_cast<char>(ch - 'a' + 'A');
            }
        }
        if (mode == "CONSERVATIVE" || mode == "UNSET") {
            conservative = true;
        } else if (mode == "ECONOMICAL") {
            conservative = false;
        } else {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid estimate_mode parameter, must be one of UNSET, ECONOMICAL, CONSERVATIVE");
        }
    }

    UniValue result(UniValue::VOBJ);
    FeeCalculation feeCalc;
    CFeeRate feeRate = mempool.estimateSmartFee(nBlocks, &feeCalc, conservative);
    UniValue errors(UniValue::VARR);
    if (feeRate == CFeeRate(0)) {
        errors.push_back("Insufficient data or no feerate found");
        result.pushKV("feerate", -1.0);
    } else {
        result.pushKV("feerate", ValueFromAmount(feeRate.GetFeePerK()));
    }
    if (!errors.empty()) {
        result.pushKV("errors", errors);
    }
    result.pushKV("blocks", feeCalc.returnedTarget);
    return result;
}

UniValue getadamminers(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 0)
        throw std::runtime_error(
            "getadamminers\n"
            "\nReturns the current pool of public keys for ADAM cooperative consensus.\n"
            "\nResult:\n"
            "[\n"
            "  {\n"
            "    \"index\" : n,\n"
            "    \"address\" : \"xxxx\",\n"
            "    \"pubkey\" : \"xxxx\",\n"
            "    \"track\" : \"masternode|coin_lock|zerocoin_pow|bootstrap\",\n"
            "    \"unlock_height\" : n\n"
            "  },...\n"
            "]\n"
        );

    std::vector<CAdamValidatorPoolInfo> pool = GetAdamMinerPoolDetailed();
    UniValue result(UniValue::VARR);
    for (size_t i = 0; i < pool.size(); ++i) {
        const CAdamValidatorPoolInfo& info = pool[i];
        std::string addr = EncodeDestination(info.pubkey.GetID());

        UniValue obj(UniValue::VOBJ);
        obj.pushKV("index", (int)i);
        obj.pushKV("address", addr);
        obj.pushKV("pubkey", HexStr(info.pubkey));
        obj.pushKV("track", info.track);
        obj.pushKV("unlock_height", info.nUnlockHeight);
        result.push_back(obj);
    }
    return result;
}

UniValue getadammininginfo(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "getadammininginfo\n"
            "\nReturns live ADAM validator track pool metrics, adaptive registration PoW targets, and estimated daily rewards.\n"
            "\nResult:\n"
            "{\n"
            "  \"blocks\": n,                        (numeric) Current tip block height\n"
            "  \"next_height\": n,                   (numeric) Next block height being evaluated\n"
            "  \"model_d_active\": true|false,       (boolean) Whether Model D validator split is active at next_height\n"
            "  \"active_mns\": n,                    (numeric) Active valid KTDIP3 Masternodes\n"
            "  \"llmq_ramp_target_mns\": n,          (numeric) Active MN count for full 35% LLMQ pool (25)\n"
            "  \"llmq_effective_pct\": x.xx,         (numeric) Effective net LLMQ pool % at next_height\n"
            "  \"adam_effective_pct\": x.xx,         (numeric) Effective net ADAM miner pool % at next_height\n"
            "  \"block_reward\": x.xxxxxxxx,         (numeric) Total gross block reward at next_height\n"
            "  \"validator_share_per_seat\": x.xxxx, (numeric) Model D payout per solved committee seat (3.50%+ of net reward)\n"
            "  \"blocks_per_day\": n,                (numeric) Target blocks per 24h day\n"
            "  \"adaptive_pow\": { ... },            (object) Current adaptive registration PoW status for Zero-Coin Free Entry\n"
            "  \"tracks\": { ... }                   (object) Per-tier/track pool count, seats, selection %, and estimated daily KRISTA\n"
            "}\n"
            "\nExamples:\n"
            + HelpExampleCli("getadammininginfo", "") + HelpExampleRpc("getadammininginfo", "")
        );

    LOCK(cs_main);

    const Consensus::Params& consensus = Params().GetConsensus();
    const CAdamAdaptivePoWStats stats = GetAdamAdaptivePoWStats();
    const int nEvalHeight = stats.nEvalHeight;
    const bool fModelDActive = IsModelDActive(nEvalHeight);
    const int nModelDHeight = consensus.vUpgrades[Consensus::UPGRADE_MODELD].nActivationHeight;
    const int nRefRewardHeight = fModelDActive ? nEvalHeight : std::max(nEvalHeight, nModelDHeight);
    const CAmount nEvalBlockReward = CMasternode::GetBlockValue(nEvalHeight);
    const int nActiveMNs = static_cast<int>(stats.nMasternodeCount);
    const CAmount nSeatPayout = GetModelDValidatorSeatPayout(nRefRewardHeight, nActiveMNs);
    const CAmount nRefTreasury = (nRefRewardHeight > 1) ? (CMasternode::GetBlockValue(nRefRewardHeight) * 7 / 100) : 0;
    const CAmount nRefNetReward = std::max<CAmount>(1, CMasternode::GetBlockValue(nRefRewardHeight) - nRefTreasury);
    CAmount nRefMnSplit = 0, nRefLlmqSplit = 0, nRefPartSplit = 0;
    ComputeModelDNetSplits(nRefNetReward, stats.nMasternodeCount, nRefMnSplit, nRefLlmqSplit, nRefPartSplit);
    const double dLlmqEffPct = std::round((100.0 * static_cast<double>(nRefLlmqSplit) / static_cast<double>(nRefNetReward)) * 100.0) / 100.0;
    const double dAdamEffPct = std::round((100.0 * static_cast<double>(nRefPartSplit) / static_cast<double>(nRefNetReward)) * 100.0) / 100.0;
    const int64_t nBlocksPerDay = 86400 / std::max<int64_t>(1, consensus.nTargetSpacing);

    int nCoinLockSeats = 0;
    int nFreeSeats = 0;
    consensus.GetAdamTrackQuotas(nRefRewardHeight, nCoinLockSeats, nFreeSeats);

    const int nZeroLeaseBlocks = GetZeroCoinRegPeriod(nEvalHeight);

    auto buildAdaptivePowTrackObj = [](size_t activePool, size_t poolCap, int baseBits, int extraBits, int bits,
                                       uint64_t multiplier, const uint256& target, int challengeWin, int leaseBlocks) {
        UniValue obj(UniValue::VOBJ);
        obj.pushKV("active_pool", (uint64_t)activePool);
        if (poolCap > 0) {
            obj.pushKV("pool_cap", (uint64_t)poolCap);
        }
        obj.pushKV("base_bits", baseBits);
        obj.pushKV("extra_bits", extraBits);
        obj.pushKV("bits", bits);
        obj.pushKV("multiplier", (uint64_t)multiplier);
        obj.pushKV("target", target.GetHex());
        obj.pushKV("challenge_window", challengeWin);
        obj.pushKV("lease_blocks", leaseBlocks);
        return obj;
    };

    UniValue adaptivePowObj(UniValue::VOBJ);
    adaptivePowObj.pushKV("active", stats.fAdaptiveActive);
    adaptivePowObj.pushKV("activation_height", stats.nActivationHeight);
    adaptivePowObj.pushKV("zerocoin", buildAdaptivePowTrackObj(
        stats.nZeroCoinCount,
        MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS,
        stats.nZeroCoinBaseBits,
        stats.nZeroCoinExtraBits,
        stats.nZeroCoinBits,
        stats.nZeroCoinMultiplier,
        stats.zeroCoinTarget,
        stats.nZeroCoinChallengeWindow,
        nZeroLeaseBlocks));

    struct TrackSpec {
        const char* key;
        size_t activePool;
        int seats;
        size_t poolCap;
    };
    const TrackSpec trackSpecs[] = {
        { "masternode",   stats.nMasternodeCount, 0,              0 },
        { "coin_lock",    stats.nCoinLockCount,   nCoinLockSeats, 0 },
        { "zerocoin_pow", stats.nZeroCoinCount,   nFreeSeats,     MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS },
    };

    UniValue tracksObj(UniValue::VOBJ);
    for (const TrackSpec& spec : trackSpecs) {
        const CAdamTrackEstimate est = EstimateAdamTrackEconomy(spec.activePool, spec.seats, nRefRewardHeight, consensus.nTargetSpacing, nActiveMNs);
        UniValue tObj(UniValue::VOBJ);
        tObj.pushKV("active_pool", (uint64_t)spec.activePool);
        tObj.pushKV("seats", spec.seats);
        if (spec.poolCap > 0) {
            tObj.pushKV("pool_cap", (uint64_t)spec.poolCap);
        }
        if (std::string(spec.key) == "masternode") {
            tObj.pushKV("role", "LLMQ (up to 35%, M/25 ramp) + Passive MN (10%) + PoBLS Coordinator (3% PoS)");
        }
        tObj.pushKV("est_selection_pct", std::round(est.dSelectionProb * 10000.0) / 100.0);
        tObj.pushKV("est_daily_hits", std::round(est.dEstDailyHits * 100.0) / 100.0);
        tObj.pushKV("est_daily_krista", ValueFromAmount(est.nEstDailyReward));
        tracksObj.pushKV(spec.key, tObj);
    }

    UniValue result(UniValue::VOBJ);
    result.pushKV("blocks", stats.nTipHeight);
    result.pushKV("next_height", nEvalHeight);
    result.pushKV("model_d_active", fModelDActive);
    result.pushKV("active_mns", (uint64_t)stats.nMasternodeCount);
    result.pushKV("llmq_ramp_target_mns", (uint64_t)MODEL_D_LLMQ_RAMP_MNS);
    result.pushKV("llmq_effective_pct", dLlmqEffPct);
    result.pushKV("adam_effective_pct", dAdamEffPct);
    result.pushKV("block_reward", ValueFromAmount(nEvalBlockReward));
    result.pushKV("validator_share_per_seat", ValueFromAmount(nSeatPayout));
    result.pushKV("blocks_per_day", (int64_t)nBlocksPerDay);
    result.pushKV("adaptive_pow", adaptivePowObj);
    result.pushKV("tracks", tracksObj);
    return result;
}

static std::atomic<bool> g_fCancelMinerPoWReg{false};

void CancelMinerPoWRegistration()
{
    g_fCancelMinerPoWReg.store(true, std::memory_order_relaxed);
}

void ResetMinerPoWRegistrationCancel()
{
    g_fCancelMinerPoWReg.store(false, std::memory_order_relaxed);
}

bool IsMinerPoWRegistrationCancelled()
{
    return g_fCancelMinerPoWReg.load(std::memory_order_relaxed);
}

UniValue registerminer(const JSONRPCRequest& request)
{
#ifndef ENABLE_WALLET
    throw JSONRPCError(RPC_METHOD_NOT_FOUND, "Method not found (disabled)");
#else
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 3)
        throw std::runtime_error(
            "registerminer \"type\" ( parameter \"address_or_pubkey\" )\n"
            "\nRegister a miner address/pubkey in the ADAM miner pool.\n"
            "\nArguments:\n"
            "1. \"type\"               (string, required) The registration type: 'lock' or 'pow'\n"
            "2. \"parameter\"          (numeric/string, optional)\n"
            "                          For 'lock': The lock height (default: current height + 2900)\n"
            "                          For 'pow': The challenge block hash (default: active chain tip hash; 0-KRISTA Free Entry)\n"
            "3. \"address_or_pubkey\"  (string, optional) Hex-encoded compressed public key or base58 address to register\n"
            "                          (default: reserved wallet key)\n"
            "\nResult:\n"
            "\"txid\"                  (string) The registration transaction ID\n"
            "\nExamples:\n"
            + HelpExampleCli("registerminer", "lock")
            + HelpExampleCli("registerminer", "pow")
            + HelpExampleCli("registerminer", "lock 10000 default")
        );

    EnsureWallet();
    EnsureWalletIsUnlocked();

    if (!Params().IsRegTestNet() && IsInitialBlockDownload()) {
        throw JSONRPCError(RPC_CLIENT_IN_INITIAL_DOWNLOAD, "KRISTA is downloading blocks...");
    }

    std::string type = request.params[0].get_str();
    if (type != "lock" && type != "pow") {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid registration type, must be 'lock' or 'pow'");
    }

    CMinerRegistrationSlotGuard regProgressGuard;
    if (!regProgressGuard.fAcquired) {
        throw JSONRPCError(RPC_MISC_ERROR, "Another miner registration is already in progress");
    }

    CPubKey pubkey;
    Optional<CReserveKey> opDefaultKeyReserve{nullopt};
    std::string strAddrOrPubKey = "";
    if (request.params.size() > 2) {
        strAddrOrPubKey = request.params[2].get_str();
    }

    if (strAddrOrPubKey.empty() || strAddrOrPubKey == "default") {
        if (Params().IsRegTestNet()) {
            pubkey = GetAdamDeterministicPubKey(0);
        } else {
            opDefaultKeyReserve = CReserveKey(pwalletMain);
            if (!opDefaultKeyReserve->GetReservedKey(pubkey, false) || !pubkey.IsFullyValid()) {
                throw JSONRPCError(RPC_WALLET_KEYPOOL_RAN_OUT, "Error: Keypool ran out, please call keypoolrefill first");
            }
        }
    } else {
        if (IsHex(strAddrOrPubKey)) {
            pubkey = CPubKey(ParseHex(strAddrOrPubKey));
        } else {
            CTxDestination dest = DecodeDestination(strAddrOrPubKey);
            if (IsValidDestination(dest)) {
                const CKeyID* keyID = boost::get<CKeyID>(&dest);
                if (keyID) {
                    LOCK(pwalletMain->cs_wallet);
                    pwalletMain->GetPubKey(*keyID, pubkey);
                }
            }
        }
        if (!pubkey.IsFullyValid()) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid public key or address specified");
        }
    }

    // Deterministically derive and store canonical BLS key if we own the ECDSA private key
    CBLSSecretKey minerBlsKey;
    {
        LOCK(pwalletMain->cs_wallet);
        CKeyID keyID = pubkey.GetID();
        CKey minerPrivKey;
        if (pwalletMain->GetKey(keyID, minerPrivKey) && minerPrivKey.IsValid()) {
            CBLSSecretKey blsKey = DeriveBLSFromCKey(minerPrivKey);
            if (blsKey.IsValid()) {
                minerBlsKey = blsKey;
                CBLSSecretKey existingBls;
                if (!pwalletMain->GetBLSKey(keyID, existingBls) || CBLSPubKey(existingBls) != CBLSPubKey(blsKey)) {
                    pwalletMain->AddBLSKey(keyID, blsKey);
                }
            }
        }
    }

    // Reject early if this pubkey is already active as a MN/Coin-Lock/Bootstrap validator OR if this wallet already holds an active Coin-Lock seat
    bool fKeyBootstrapInPool = false;
    {
        LOCK2(cs_main, pwalletMain->cs_wallet);
        const int nTipNow = chainActive.Height();
        if (!minerBlsKey.IsValid()) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Miner registration requires wallet private key ownership to sign BLS proof-of-possession");
        }
        const int nCoinLockPeriod = ((Params().NetworkID() == CBaseChainParams::TESTNET || Params().NetworkID() == CBaseChainParams::REGTEST) &&
                                     IsModelDActive(nTipNow + 1)) ? 100 : 2880;
        const int nFundedRenewWindow = ((Params().NetworkID() == CBaseChainParams::TESTNET || Params().NetworkID() == CBaseChainParams::REGTEST) &&
                                        IsModelDActive(nTipNow + 1)) ? 15 : 240;
        std::vector<CAdamValidatorPoolInfo> detailedPool = GetAdamMinerPoolDetailed(nTipNow);
        for (const auto& info : detailedPool) {
            const bool isFundedKey = (info.track == "masternode" || info.track == "coin_lock");
            if (info.pubkey == pubkey) {
                if (isFundedKey) {
                    const int64_t nRem = (info.nUnlockHeight > 0) ? std::max<int64_t>(0, info.nUnlockHeight - nTipNow) : nCoinLockPeriod;
                    if (info.track == "masternode" || nRem > nFundedRenewWindow) {
                        throw JSONRPCError(RPC_MISC_ERROR, "Miner key is already active in the ADAM validator pool");
                    }
                } else if (info.track == "bootstrap") {
                    fKeyBootstrapInPool = true;
                }
            }
            if (pwalletMain->HaveKey(info.pubkey.GetID())) {
                if (type == "lock" && info.track == "coin_lock") {
                    const int64_t nRem = (info.nUnlockHeight > 0) ? std::max<int64_t>(0, info.nUnlockHeight - nTipNow) : nCoinLockPeriod;
                    if (nRem > nFundedRenewWindow) {
                        throw JSONRPCError(RPC_MISC_ERROR,
                            strprintf("This wallet already holds an active 250-KRISTA Coin-Lock seat (%s, %d blocks remaining). Coin-Lock has 5 dedicated seats; early renewal opens in the final %d blocks, or register a 0-KRISTA Free Entry seat / 4,200-KRISTA Masternode.",
                                      EncodeDestination(info.pubkey.GetID()), (int)nRem, nFundedRenewWindow));
                    }
                }
            }
        }
    }

    // Reject early if a registration for this pubkey or same-track wallet seat is already waiting in the mempool
    std::vector<CPubKey> vMempoolCoinLockKeys;
    std::vector<CPubKey> vMempoolPoWKeys;
    {
        LOCK(mempool.cs);
        for (const auto& entry : mempool.mapTx) {
            const CTransaction& tx = entry.GetTx();
            for (const auto& vout : tx.vout) {
                CPubKey pkey;
                int64_t existingLockTime = 0;
                CKeyID pubkeyHash;
                if (MatchCoinLockRegistration(vout.scriptPubKey, pkey, existingLockTime, pubkeyHash)) {
                    vMempoolCoinLockKeys.push_back(pkey);
                }
                std::vector<unsigned char> existingNonce;
                uint256 existingChallenge;
                if (MatchPoWLockRegistration(vout.scriptPubKey, existingNonce, existingChallenge, pkey, existingLockTime, pubkeyHash)) {
                    vMempoolPoWKeys.push_back(pkey);
                }
            }
        }
    }
    if (!vMempoolCoinLockKeys.empty() || !vMempoolPoWKeys.empty()) {
        LOCK(pwalletMain->cs_wallet);
        for (const CPubKey& pkey : vMempoolCoinLockKeys) {
            if (pkey == pubkey) {
                throw JSONRPCError(RPC_MISC_ERROR, "A Coin-Lock registration transaction for this miner key is already pending in the mempool");
            }
            if (type == "lock" && pwalletMain->HaveKey(pkey.GetID())) {
                throw JSONRPCError(RPC_MISC_ERROR,
                    strprintf("This wallet already has a pending 250-KRISTA Coin-Lock registration (%s) in the mempool; please wait for block confirmation.",
                              EncodeDestination(pkey.GetID())));
            }
        }
        for (const CPubKey& pkey : vMempoolPoWKeys) {
            if (pkey == pubkey) {
                throw JSONRPCError(RPC_MISC_ERROR, "A Free Entry PoW registration transaction for this miner key is already pending in the mempool");
            }
            if (type == "pow" && pwalletMain->HaveKey(pkey.GetID())) {
                throw JSONRPCError(RPC_MISC_ERROR,
                    strprintf("This wallet already has a pending PoW registration (%s) in the mempool; please wait for block confirmation.",
                              EncodeDestination(pkey.GetID())));
            }
        }
    }

    CScript scriptPubKey;
    CAmount nAmount = 0;
    uint256 zeroChallengeHash;
    int64_t zeroLockTime = 0;
    CBLSPubKey zeroBlsPubKey;

    if (type == "lock") {
        int64_t locktime = 0;
        {
            LOCK(cs_main);
            const int nTip = chainActive.Height();
            const int nMinLockPeriod = ((Params().NetworkID() == CBaseChainParams::TESTNET || Params().NetworkID() == CBaseChainParams::REGTEST) &&
                                        IsModelDActive(nTip + 1)) ? 100 : 2880;
            locktime = nTip + nMinLockPeriod + 20;
        }
        if (request.params.size() > 1 && !request.params[1].isNull()) {
            if (request.params[1].isNum()) {
                locktime = request.params[1].get_int64();
            } else if (request.params[1].isStr()) {
                try {
                    locktime = std::stoll(request.params[1].get_str());
                } catch (const std::exception& e) {
                    throw JSONRPCError(RPC_INVALID_PARAMETER, "Locktime must be a valid integer value");
                }
            } else {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Locktime must be an integer or string");
            }
        }
        {
            LOCK2(cs_main, pwalletMain->cs_wallet);
            const int nTip = chainActive.Height();
            if (!minerBlsKey.IsValid()) {
                throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Miner registration requires wallet private key ownership to sign BLS proof-of-possession");
            }
            if (!pubkey.IsCompressed()) {
                throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Coin-Lock registration requires a compressed public key");
            }
            const int nMinLockPeriod = ((Params().NetworkID() == CBaseChainParams::TESTNET || Params().NetworkID() == CBaseChainParams::REGTEST) &&
                                        IsModelDActive(nTip + 1)) ? 100 : 2880;
            if (locktime < nTip + nMinLockPeriod) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Locktime must be at least %d blocks in the future", nMinLockPeriod));
            }
            if (locktime >= LOCKTIME_THRESHOLD) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Locktime must be a block height (< 500000000), not a Unix timestamp");
            }
            const int64_t nMaxLock = static_cast<int64_t>(nTip) + 1 + nMinLockPeriod + 2880;
            if (locktime > nMaxLock) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Locktime cannot exceed %lld (next height + period + 2880 blocks)", (long long)nMaxLock));
            }
        }

        CBLSPubKey minerBlsPubKey(minerBlsKey);
        CBLSSignature blsPoP;
        if (!minerBlsPubKey.IsValid() || !blsPoP.SignPoP(minerBlsKey) || !blsPoP.IsValid()) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Failed to sign BLS proof-of-possession for miner registration");
        }
        scriptPubKey = CScript() << ToByteVector(minerBlsPubKey) << ToByteVector(blsPoP) << OP_2DROP
                                 << std::vector<unsigned char>(pubkey.begin(), pubkey.end()) << OP_DROP
                                 << locktime << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                 << OP_DUP << OP_HASH160 << ToByteVector(pubkey.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
        nAmount = MINER_REGISTRATION_LOCK_AMOUNT;
    } else if (type == "pow") {
        static const COutPoint zeroCoinSentinel(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);
        uint256 challengeHash;
        uint256 target;
        int64_t currentHeight = 0;
        int challengeHeight = 0;
        int extraBits = 0;
        const bool fAutoChallenge = (request.params.size() <= 1 || request.params[1].isNull() || request.params[1].get_str().empty());
        {
            LOCK2(cs_main, pwalletMain->cs_wallet);
            if (!chainActive.Tip()) {
                throw JSONRPCError(RPC_CLIENT_IN_INITIAL_DOWNLOAD, "Chain tip is not available");
            }
            if (!fAutoChallenge) {
                challengeHash.SetHex(request.params[1].get_str());
            } else {
                challengeHash = chainActive.Tip()->GetBlockHash();
            }

            if (!mapBlockIndex.count(challengeHash)) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Challenge block hash not found in main chain");
            }
            CBlockIndex* pindexChallenge = mapBlockIndex[challengeHash];
            if (!chainActive.Contains(pindexChallenge)) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Challenge block hash is not in active main chain");
            }
            challengeHeight = pindexChallenge->nHeight;

            currentHeight = chainActive.Height();
            if (fKeyBootstrapInPool) {
                throw JSONRPCError(RPC_WALLET_INSUFFICIENT_FUNDS,
                    strprintf("Miner key is already active in the ADAM bootstrap pool; upgrading to 250 KRISTA Coin-Lock requires 'registerminer lock' with %d+ confirmations",
                              ADAM_COIN_LOCK_MIN_INPUT_DEPTH));
            }
            if (!pubkey.IsCompressed()) {
                throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Zero-Coin PoW registration requires a compressed public key");
            }
            const int nAllowedChallengeLag = std::max(1, GetZeroCoinChallengeWindow(currentHeight + 1) - 2);
            if (challengeHeight < (currentHeight + 1) - nAllowedChallengeLag) {
                throw JSONRPCError(RPC_INVALID_PARAMETER,
                    strprintf("Challenge block hash is too old for Zero-Coin PoW registration (must be within the last %d blocks)", nAllowedChallengeLag));
            }
            if (!Params().IsRegTestNet()) {
                const int nZeroRenewWindow = ((Params().NetworkID() == CBaseChainParams::TESTNET || Params().NetworkID() == CBaseChainParams::REGTEST) &&
                                              IsModelDActive(currentHeight + 1)) ? 8 : 24;
                std::set<CPubKey> mnKeys, coinLockKeys, bootstrapKeys;
                std::vector<CPubKey> activePool = GetAdamMinerPool(currentHeight, nullptr, &mnKeys, &coinLockKeys, nullptr, nullptr, &bootstrapKeys);
                for (const auto& k : activePool) {
                    if (!mnKeys.count(k) && !coinLockKeys.count(k) && !bootstrapKeys.count(k) &&
                        pwalletMain->HaveKey(k.GetID())) {
                        int64_t nLatestZeroExpiry = -1;
                        for (const auto& wpair : pwalletMain->mapWallet) {
                            const CWalletTx& wtx = wpair.second;
                            if (wtx.GetDepthInMainChain() <= 0 || wtx.hashBlock.IsNull() || wtx.vout.empty() || wtx.vout[0].nValue != 0) continue;
                            auto miBlk = mapBlockIndex.find(wtx.hashBlock);
                            if (miBlk == mapBlockIndex.end() || !miBlk->second) continue;
                            std::vector<unsigned char> zN;
                            uint256 zC;
                            CPubKey zPk;
                            int64_t zLt = 0;
                            CKeyID zKid;
                            if (MatchPoWLockRegistration(wtx.vout[0].scriptPubKey, zN, zC, zPk, zLt, zKid) && zPk == k) {
                                const int nRegH = miBlk->second->nHeight;
                                const int64_t nEffExp = std::min<int64_t>(zLt, (int64_t)nRegH + GetZeroCoinRegPeriod(nRegH));
                                if (nEffExp > nLatestZeroExpiry) nLatestZeroExpiry = nEffExp;
                            }
                        }
                        const int64_t nRemZeroBlocks = (nLatestZeroExpiry > 0)
                            ? (nLatestZeroExpiry - currentHeight)
                            : GetZeroCoinRegPeriod(currentHeight);
                        if (nRemZeroBlocks > nZeroRenewWindow) {
                            throw JSONRPCError(RPC_WALLET_INSUFFICIENT_FUNDS,
                                strprintf("This wallet already holds an active 0-KRISTA Free Entry seat (%s, %d blocks remaining). Early renewal opens in the final %d blocks, or upgrade anytime with 250 KRISTA Coin-Lock (%d+ confirmations).",
                                          EncodeDestination(k.GetID()), (int)nRemZeroBlocks, nZeroRenewWindow, ADAM_COIN_LOCK_MIN_INPUT_DEPTH));
                        }
                    }
                }
            }
            nAmount = 0;
            target = GetAdaptiveZeroCoinPoWLimit(currentHeight + 1, pindexChallenge, nullptr, &extraBits);
            LOCK(mempool.cs);
            if (mempool.mapZeroCoinRegByPubKey.count(pubkey) > 0 ||
                mempool.mapZeroCoinRegByPubKey.size() >= CTxMemPool::MAX_MEMPOOL_ZEROCOIN_REGS) {
                throw JSONRPCError(RPC_MISC_ERROR, "A Zero-Coin PoW registration for this key is already pending or mempool limit reached; please retry after the next block");
            }
        }

        if (!minerBlsKey.IsValid()) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Miner registration requires wallet private key ownership to sign BLS proof-of-possession");
        }
        CBLSPubKey minerBlsPubKey(minerBlsKey);
        CBLSSignature minerBlsPoP;
        if (!minerBlsPubKey.IsValid() || !minerBlsPoP.SignPoP(minerBlsKey) || !minerBlsPoP.IsValid()) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Failed to sign BLS proof-of-possession for miner registration");
        }
        uint32_t nonce = 0;
        uint256 puzzleHash;
        const int nSolverThreads = (int)GetArg("-genproclimit", -1);
        while (true) {
            unsigned char powHeaderBuf[80];
            BuildZeroCoinRegistrationHeaderPrefix(challengeHash, pubkey, powHeaderBuf, minerBlsPubKey);
            LogPrintf("registerminer pow: Starting CPU search (Zero-Coin HashX11KVS, extra_bits=%d) for challenge %s...\n",
                      extraBits,
                      challengeHash.ToString());
            bool fCancelled = false;
            bool fMempoolConflict = false;
            bool fDrifted = false;
            uint32_t pollCount = 0;
            const bool fSolved = SolveMinerRegistrationPoW(powHeaderBuf, target, nSolverThreads, nonce, puzzleHash, [&]() -> bool {
                if (ShutdownRequested() || IsMinerPoWRegistrationCancelled()) {
                    fCancelled = true;
                    return true;
                }
                if ((pollCount++ & 0x7U) == 0) {
                    {
                        LOCK(mempool.cs);
                        if (mempool.mapZeroCoinRegByPubKey.count(pubkey) > 0 ||
                            mempool.mapZeroCoinRegByPubKey.size() >= CTxMemPool::MAX_MEMPOOL_ZEROCOIN_REGS) {
                            fMempoolConflict = true;
                            return true;
                        }
                    }
                    if (fAutoChallenge) {
                        LOCK(cs_main);
                        const int nMaxDrift = (currentHeight + 1 >= 1) ? 12 : 6;
                        if (chainActive.Tip() && chainActive.Height() - challengeHeight >= nMaxDrift) {
                            fDrifted = true;
                            return true;
                        }
                    }
                }
                return false;
            });
            if (fCancelled) {
                throw JSONRPCError(RPC_INTERNAL_ERROR, "PoW search cancelled");
            }
            if (fMempoolConflict) {
                throw JSONRPCError(RPC_MISC_ERROR, "A Zero-Coin PoW registration for this key or mempool limit reached; please retry after the next block");
            }
            if (fDrifted || (!fSolved && fAutoChallenge)) {
                LOCK(cs_main);
                if (!chainActive.Tip()) {
                    throw JSONRPCError(RPC_CLIENT_IN_INITIAL_DOWNLOAD, "Chain tip is not available");
                }
                currentHeight = chainActive.Height();
                CBlockIndex* pindexNewChal = chainActive.Tip();
                challengeHeight = pindexNewChal->nHeight;
                challengeHash = pindexNewChal->GetBlockHash();
                target = GetAdaptiveZeroCoinPoWLimit(currentHeight + 1, pindexNewChal, nullptr, &extraBits);
                continue;
            }
            if (!fSolved) {
                throw JSONRPCError(RPC_INTERNAL_ERROR, "PoW search failed to find a valid nonce");
            }
            break;
        }
        LogPrintf("registerminer pow: Found solution! nonce=%u, hash=%s\n", nonce, puzzleHash.ToString());

        int64_t locktime = currentHeight + GetZeroCoinRegPeriod(currentHeight + 1) + 20;
        zeroChallengeHash = challengeHash;
        zeroLockTime = locktime;
        zeroBlsPubKey = minerBlsPubKey;

        CDataStream ssNonce(SER_NETWORK, PROTOCOL_VERSION);
        ssNonce << nonce;
        scriptPubKey = CScript() << ToByteVector(minerBlsPubKey) << ToByteVector(minerBlsPoP) << OP_2DROP
                                 << std::vector<unsigned char>(ssNonce.begin(), ssNonce.end())
                                 << std::vector<unsigned char>(challengeHash.begin(), challengeHash.end())
                                 << std::vector<unsigned char>(pubkey.begin(), pubkey.end())
                                 << OP_DROP << OP_DROP << OP_DROP
                                 << locktime << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                 << OP_DUP << OP_HASH160 << ToByteVector(pubkey.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
    }

    if (ShutdownRequested() || IsMinerPoWRegistrationCancelled() || !pwalletMain || !pcoinsTip) {
        throw JSONRPCError(RPC_INTERNAL_ERROR, "Miner registration cancelled during shutdown");
    }

    CReserveKey reservekey(pwalletMain);
    CAmount nFeeRequired;
    std::string strError;
    CWalletTx wtx;
    {
        LOCK2(cs_main, pwalletMain->cs_wallet);
        if (ShutdownRequested() || IsMinerPoWRegistrationCancelled() || !pcoinsTip) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "Miner registration cancelled during shutdown");
        }
        {
            const int nTipNow = chainActive.Height();
            const int nCoinLockPeriod = ((Params().NetworkID() == CBaseChainParams::TESTNET || Params().NetworkID() == CBaseChainParams::REGTEST) &&
                                         IsModelDActive(nTipNow + 1)) ? 100 : 2880;
            const int nFundedRenewWindow = ((Params().NetworkID() == CBaseChainParams::TESTNET || Params().NetworkID() == CBaseChainParams::REGTEST) &&
                                            IsModelDActive(nTipNow + 1)) ? 15 : 240;
            std::vector<CAdamValidatorPoolInfo> detailedPool = GetAdamMinerPoolDetailed(nTipNow);
            for (const auto& info : detailedPool) {
                const bool isNowFunded = (info.track == "masternode" || info.track == "coin_lock");
                if (info.pubkey == pubkey && (nAmount == 0 || isNowFunded)) {
                    const int64_t nRem = (info.nUnlockHeight > 0) ? std::max<int64_t>(0, info.nUnlockHeight - nTipNow) : nCoinLockPeriod;
                    if (!isNowFunded || info.track == "masternode" || nRem > nFundedRenewWindow) {
                        throw JSONRPCError(RPC_MISC_ERROR, "Miner key became active in the ADAM validator pool while solving PoW");
                    }
                }
                if (pwalletMain->HaveKey(info.pubkey.GetID())) {
                    if (type == "lock" && info.track == "coin_lock") {
                        const int64_t nRem = (info.nUnlockHeight > 0) ? std::max<int64_t>(0, info.nUnlockHeight - nTipNow) : nCoinLockPeriod;
                        if (nRem > nFundedRenewWindow) {
                            throw JSONRPCError(RPC_MISC_ERROR, "This wallet already holds an active 250-KRISTA Coin-Lock seat");
                        }
                    }
                }
            }
        }
        {
            LOCK(mempool.cs);
            for (const auto& entry : mempool.mapTx) {
                const CTransaction& tx = entry.GetTx();
                for (const auto& vout : tx.vout) {
                    CPubKey pkey;
                    int64_t existingLockTime = 0;
                    CKeyID pubkeyHash;
                    if (MatchCoinLockRegistration(vout.scriptPubKey, pkey, existingLockTime, pubkeyHash)) {
                        if (pkey == pubkey || (type == "lock" && pwalletMain->HaveKey(pkey.GetID()))) {
                            throw JSONRPCError(RPC_MISC_ERROR, "A Coin-Lock registration transaction for this wallet is already pending in the mempool");
                        }
                    }
                    std::vector<unsigned char> existingNonce;
                    uint256 existingChallenge;
                    if (MatchPoWLockRegistration(vout.scriptPubKey, existingNonce, existingChallenge, pkey, existingLockTime, pubkeyHash)) {
                        if (pkey == pubkey || (type == "pow" && pwalletMain->HaveKey(pkey.GetID()))) {
                            throw JSONRPCError(RPC_MISC_ERROR, "A Free Entry PoW registration transaction for this wallet is already pending in the mempool");
                        }
                    }
                }
            }
        }
        bool created = false;
        if (nAmount == 0) {
            static const COutPoint zeroCoinSentinel(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);
            {
                LOCK(mempool.cs);
                if (mempool.mapZeroCoinRegByPubKey.count(pubkey) > 0 ||
                    mempool.mapZeroCoinRegByPubKey.size() >= CTxMemPool::MAX_MEMPOOL_ZEROCOIN_REGS) {
                    throw JSONRPCError(RPC_MISC_ERROR, "A Zero-Coin PoW registration for this key or mempool limit reached; please retry after the next block");
                }
            }
            CKey minerPrivKey;
            if (!pwalletMain->GetKey(pubkey.GetID(), minerPrivKey) || !minerPrivKey.IsValid()) {
                throw JSONRPCError(RPC_WALLET_UNLOCK_NEEDED, "Wallet key unavailable to sign Zero-Coin PoW owner authentication");
            }
            const uint256 authHash = ComputeZeroCoinOwnerAuthHash(pubkey, zeroBlsPubKey, zeroChallengeHash, zeroLockTime);
            std::vector<unsigned char> vchOwnerSig;
            if (!minerPrivKey.Sign(authHash, vchOwnerSig) || !pubkey.VerifyStrictDER(authHash, vchOwnerSig)) {
                throw JSONRPCError(RPC_WALLET_ERROR, "Failed to sign Zero-Coin PoW owner authentication");
            }
            CMutableTransaction mtx;
            mtx.nVersion = 1;
            mtx.nLockTime = 0;
            CTxIn txin;
            txin.prevout = zeroCoinSentinel;
            txin.scriptSig = CScript() << vchOwnerSig;
            mtx.vin.push_back(txin);
            CTxOut txout(0, scriptPubKey);
            mtx.vout.push_back(txout);
            wtx = CWalletTx(pwalletMain, mtx);
            wtx.fFromMe = true;
            created = true;
        } else if (type == "lock") {
            const int nRequiredDepth = ADAM_COIN_LOCK_MIN_INPUT_DEPTH;
            CCoinControl regCoinControl;
            regCoinControl.fAllowOtherInputs = false;
            std::vector<COutput> vCoins;
            pwalletMain->AvailableCoins(&vCoins, nullptr, ALL_COINS, true);
            CAmount nSelected = 0;
            const CAmount nMinRequired = nAmount + (COIN / 100);
            for (const COutput& out : vCoins) {
                if (out.fSpendable && out.nDepth >= nRequiredDepth) {
                    regCoinControl.Select(COutPoint(out.tx->GetHash(), out.i));
                    nSelected += out.Value();
                    if (nSelected >= nMinRequired) {
                        break;
                    }
                }
            }
            if (!regCoinControl.HasSelected() || nSelected < nAmount) {
                throw JSONRPCError(RPC_WALLET_INSUFFICIENT_FUNDS,
                    strprintf("Coin-Lock registration requires at least %d.01 KRISTA in UTXOs with at least %d confirmations",
                              nAmount / COIN, nRequiredDepth));
            }
            created = pwalletMain->CreateTransaction(scriptPubKey, nAmount, wtx, reservekey, nFeeRequired, strError, &regCoinControl, ALL_COINS, (CAmount)0);
        } else {
            created = pwalletMain->CreateTransaction(scriptPubKey, nAmount, wtx, reservekey, nFeeRequired, strError, nullptr, ALL_COINS, (CAmount)0);
        }
        if (!created) {
            throw JSONRPCError(RPC_WALLET_ERROR, strError);
        }
        const CWallet::CommitResult&& res = pwalletMain->CommitTransaction(wtx, reservekey, g_connman.get());
        if (res.status != CWallet::CommitStatus::OK) {
            throw JSONRPCError(RPC_WALLET_ERROR, res.ToString());
        }
        if (opDefaultKeyReserve) {
            opDefaultKeyReserve->KeepKey();
        }
    }
    return wtx.GetHash().GetHex();
#endif
}

UniValue setblsprivkey(const JSONRPCRequest& request)
{
#ifndef ENABLE_WALLET
    throw JSONRPCError(RPC_METHOD_NOT_FOUND, "Method not found (disabled)");
#else
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "setblsprivkey \"address\" ( \"bls_privkey_hex\" )\n"
            "\nDerive or synchronize the deterministic BLS12-381 key associated with a wallet ECDSA address.\n"
            "Note: Consensus signing always derives the canonical BLS12-381 key deterministically from the ECDSA private key (HKDF-SHA256).\n"
            "\nArguments:\n"
            "1. \"address\"          (string, required) The base58 ECDSA address of the miner or coordinator\n"
            "2. \"bls_privkey_hex\"   (string, optional) Optional hex-encoded 32-byte BLS key (must match deterministic derivation if used for consensus)\n"
            "\nResult:\n"
            "\"hex\"                  (string) The hex-encoded BLS private key configured for the address\n"
            "\nExamples:\n"
            + HelpExampleCli("setblsprivkey", "\"KTXj95tYUCFhCKfNcTPP5BEZJhxPjDUsean\"")
        );

    EnsureWallet();
    EnsureWalletIsUnlocked();

    std::string strAddress = request.params[0].get_str();
    CBLSSecretKey blsKey;

    CTxDestination dest = DecodeDestination(strAddress);
    if (!IsValidDestination(dest)) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid ECDSA address");
    }

    const CKeyID* keyID = boost::get<CKeyID>(&dest);
    if (!keyID) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Address does not refer to a key");
    }

    if (!pwalletMain->HaveKey(*keyID)) {
        throw JSONRPCError(RPC_WALLET_ERROR, "Address is not in the wallet");
    }

    if (request.params.size() == 2) {
        std::string strBLSKeyHex = request.params[1].get_str();
        if (!IsHex(strBLSKeyHex)) {
            if (!strBLSKeyHex.empty()) memory_cleanse(&strBLSKeyHex[0], strBLSKeyHex.size());
            throw JSONRPCError(RPC_INVALID_PARAMETER, "BLS private key must be a hex string");
        }
        std::vector<unsigned char> vchBLSKey = ParseHex(strBLSKeyHex);
        if (!strBLSKeyHex.empty()) memory_cleanse(&strBLSKeyHex[0], strBLSKeyHex.size());
        const bool fSetOk = blsKey.SetBuf(vchBLSKey.data(), vchBLSKey.size());
        if (!vchBLSKey.empty()) memory_cleanse(vchBLSKey.data(), vchBLSKey.size());
        if (!fSetOk) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid BLS private key size (must be 32 bytes)");
        }
    } else {
        LOCK(pwalletMain->cs_wallet);
        CKey ecdsaKey;
        if (!pwalletMain->GetKey(*keyID, ecdsaKey) || !ecdsaKey.IsValid()) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Failed to read ECDSA private key from wallet");
        }
        blsKey = DeriveBLSFromCKey(ecdsaKey);
        if (!blsKey.IsValid()) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Failed to derive deterministic BLS key");
        }
    }

    {
        LOCK(pwalletMain->cs_wallet);
        if (!pwalletMain->AddBLSKey(*keyID, blsKey)) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Failed to write BLS key to database");
        }
    }

    return HexStr(blsKey.begin(), blsKey.end());
#endif
}


