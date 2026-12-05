// Copyright (c) 2009-2012 The Bitcoin developers
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "activemasternode.h"
#include "activemasternodeman.h"
#include "chainparams.h"
#include "consensus/tx_verify.h"
#include "db.h"
#include "init.h"
#include "main.h"
#include "masternode.h"
#include "masternode-sync.h"
#include "netbase.h"
#include "policy/policy.h"
#include "rpc/server.h"
#include "utilmoneystr.h"
#include "utilstrencodings.h"
#include "crypto/bls.h"
#include "llmq.h"
#include "adam.h"
#include "base58.h"
#include "core_io.h"
#include "evo/deterministicmns.h"
#include "script/interpreter.h"
#include "script/sign.h"
#include "script/standard.h"
#include "tinyformat.h"

#include <cctype>
#ifdef ENABLE_WALLET
#include "support/cleanse.h"
#include "wallet/wallet.h"
#endif

#include <univalue.h>

UniValue listmasternodes(const JSONRPCRequest& request)
{
    std::string strFilter = "";

    if (request.params.size() == 1) strFilter = request.params[0].get_str();

    if (request.fHelp || (request.params.size() > 1))
        throw std::runtime_error(
            "listmasternodes ( \"filter\" )\n"
            "\nGet a ranked list of masternodes\n"

            "\nArguments:\n"
            "1. \"filter\"    (string, optional) Filter search text. Partial match by txhash, status, or addr.\n"

            "\nResult:\n"
            "[\n"
            "  {\n"
            "    \"rank\": n,           (numeric) Masternode Rank (or 0 if not enabled)\n"
            "    \"txhash\": \"hash\",  (string) Collateral transaction hash\n"
            "    \"outidx\": n,         (numeric) Collateral transaction output index\n"
            "    \"pubkey\": \"key\",   (string) Masternode public key used for message broadcasting\n"
            "    \"status\": s,         (string) Status (ENABLED/EXPIRED/REMOVE/etc)\n"
            "    \"addr\": \"addr\",    (string) Masternode KRISTA address\n"
            "    \"ip\": \"ip\",        (string) Masternode IP address\n"
            "    \"version\": v,        (numeric) Masternode protocol version\n"
            "    \"lastseen\": ttt,     (numeric) The time in seconds since epoch (Jan 1 1970 GMT) of the last seen\n"
            "    \"activetime\": ttt,   (numeric) The time in seconds since epoch (Jan 1 1970 GMT) masternode has been active\n"
            "    \"lastpaid\": ttt,     (numeric) The time in seconds since epoch (Jan 1 1970 GMT) masternode was last paid\n"
            "  }\n"
            "  ,...\n"
            "]\n"

            "\nExamples:\n" +
            HelpExampleCli("listmasternodes", "") + HelpExampleRpc("listmasternodes", ""));

    UniValue ret(UniValue::VARR);
    int nHeight = WITH_LOCK(cs_main, return chainActive.Height());
    if (nHeight < 0) return "[]";

    if (deterministicMNManager) {
        const dip3::CDeterministicMNList dip3List = deterministicMNManager->GetListAtChainTip();
        int rank = 0;
        for (const auto& kv : dip3List.mapMNs) {
            const dip3::CDeterministicMN& dmn = kv.second;

            const std::string strTxHash = dmn.collateralOutpoint.hash.ToString();
            const std::string strOwnerAddr = EncodeDestination(dmn.state.pubKeyOwner.GetID());
            const std::string strStatus = dmn.state.IsValid()
                ? "ENABLED"
                : (dmn.state.IsBanned() ? "POSE_BANNED" : "EXPIRED");
            const std::string strIp = dmn.state.addr.ToString();

            if (!strFilter.empty() &&
                strTxHash.find(strFilter) == std::string::npos &&
                strStatus.find(strFilter) == std::string::npos &&
                strOwnerAddr.find(strFilter) == std::string::npos &&
                strIp.find(strFilter) == std::string::npos &&
                dmn.proTxHash.ToString().find(strFilter) == std::string::npos) {
                continue;
            }

            std::string strHost;
            int port = 0;
            SplitHostPort(strIp, port, strHost);
            CNetAddr node;
            LookupHost(strHost.c_str(), node, false);
            const std::string strNetwork = GetNetworkName(node.GetNetwork());

            UniValue obj(UniValue::VOBJ);
            obj.push_back(Pair("rank", (strStatus == "ENABLED" ? ++rank : 0)));
            obj.push_back(Pair("network", strNetwork));
            obj.push_back(Pair("txhash", strTxHash));
            obj.push_back(Pair("outidx", (uint64_t)dmn.collateralOutpoint.n));
            obj.push_back(Pair("proTxHash", dmn.proTxHash.ToString()));
            obj.push_back(Pair("pubkey", HexStr(dmn.state.blsPubKeyOperator.begin(), dmn.state.blsPubKeyOperator.end())));
            obj.push_back(Pair("status", strStatus));
            obj.push_back(Pair("addr", strOwnerAddr));
            obj.push_back(Pair("ip", strIp));
            obj.push_back(Pair("version", PROTOCOL_VERSION));
            obj.push_back(Pair("registeredHeight", dmn.state.nRegisteredHeight));
            obj.push_back(Pair("lastpaid", (int64_t)dmn.state.nLastPaidHeight));
            obj.push_back(Pair("dip3", true));
            ret.push_back(obj);
        }
    }

    return ret;
}

UniValue getmasternodecount (const JSONRPCRequest& request)
{
    if (request.fHelp || (request.params.size() > 0))
        throw std::runtime_error(
            "getmasternodecount\n"
            "\nGet masternode count values\n"

            "\nResult:\n"
            "{\n"
            "  \"total\": n,        (numeric) Total masternodes\n"
            "  \"stable\": n,       (numeric) Stable count\n"
            "  \"enabled\": n,      (numeric) Enabled masternodes\n"
            "  \"inqueue\": n       (numeric) Masternodes in queue\n"
            "}\n"

            "\nExamples:\n" +
            HelpExampleCli("getmasternodecount", "") + HelpExampleRpc("getmasternodecount", ""));

    UniValue obj(UniValue::VOBJ);
    int ipv4 = 0, ipv6 = 0, onion = 0;

    int nChainHeight = WITH_LOCK(cs_main, return chainActive.Height());
    if (nChainHeight < 0) return "unknown";

    int dip3Total = 0;
    int dip3Valid = 0;
    if (deterministicMNManager) {
        const dip3::CDeterministicMNList dip3List = deterministicMNManager->GetListAtChainTip();
        for (const auto& kv : dip3List.mapMNs) {
            const dip3::CDeterministicMN& dmn = kv.second;
            ++dip3Total;
            if (dmn.state.IsValid()) ++dip3Valid;
            if (dmn.state.addr.IsIPv4()) ++ipv4;
            else if (dmn.state.addr.IsTor()) ++onion;
            else if (dmn.state.addr.IsIPv6()) ++ipv6;
        }
    }
    obj.push_back(Pair("total", dip3Total));
    obj.push_back(Pair("stable", dip3Valid));
    obj.push_back(Pair("enabled", dip3Valid));
    obj.push_back(Pair("inqueue", dip3Valid));
    obj.push_back(Pair("ipv4", ipv4));
    obj.push_back(Pair("ipv6", ipv6));
    obj.push_back(Pair("onion", onion));
    return obj;
}

UniValue createmasternodekey (const JSONRPCRequest& request)
{
    if (request.fHelp || (request.params.size() != 0))
        throw std::runtime_error(
            "createmasternodekey\n"
            "\nCreate a new masternode private key\n"

            "\nResult:\n"
            "\"key\"    (string) Masternode private key\n"

            "\nExamples:\n" +
            HelpExampleCli("createmasternodekey", "") + HelpExampleRpc("createmasternodekey", ""));

    CKey secret;
    secret.MakeNewKey(false);

    return EncodeSecret(secret);
}

UniValue createblsprivkey (const JSONRPCRequest& request)
{
    if (request.fHelp || (request.params.size() != 0))
        throw std::runtime_error(
            "createblsprivkey\n"
            "\nCreate a new cryptographically secure BLS private key in hex format\n"

            "\nResult:\n"
            "\"hex\"    (string) BLS private key in hex\n"

            "\nExamples:\n" +
            HelpExampleCli("createblsprivkey", "") + HelpExampleRpc("createblsprivkey", ""));

    CBLSSecretKey blsKey;
    blsKey.MakeNewKey();
    if (!blsKey.IsValid()) {
        throw JSONRPCError(RPC_INTERNAL_ERROR, "Failed to generate BLS key");
    }

    return HexStr(blsKey.begin(), blsKey.end());
}

UniValue getmasternodeoutputs (const JSONRPCRequest& request)
{
    if (request.fHelp || (request.params.size() != 0))
        throw std::runtime_error(
            "getmasternodeoutputs\n"
            "\nPrint all masternode transaction outputs\n"

            "\nResult:\n"
            "[\n"
            "  {\n"
            "    \"txhash\": \"xxxx\",    (string) output transaction hash\n"
            "    \"outputidx\": n       (numeric) output index number\n"
            "  }\n"
            "  ,...\n"
            "]\n"

            "\nExamples:\n" +
            HelpExampleCli("getmasternodeoutputs", "") + HelpExampleRpc("getmasternodeoutputs", ""));

    if (!pwalletMain) {
        throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not available");
    }

    // Find possible candidates
    LOCK2(cs_main, pwalletMain->cs_wallet);
    std::vector<COutput> possibleCoins;
    pwalletMain->AvailableCoins(&possibleCoins, nullptr, ONLY_10000);

    UniValue ret(UniValue::VARR);
    for (COutput& out : possibleCoins) {
        UniValue obj(UniValue::VOBJ);
        obj.push_back(Pair("txhash", out.tx->GetHash().ToString()));
        obj.push_back(Pair("outputidx", out.i));
        ret.push_back(obj);
    }

    return ret;
}

UniValue getmasternodestatus(const JSONRPCRequest& request)
{
    if (request.fHelp || (request.params.size() != 0))
        throw std::runtime_error(
            "getmasternodestatus\n"
            "\nPrint masternode status\n"

            "\nResult:\n"
            "{\n"
            "  \"txhash\": \"xxxx\",      (string) Collateral transaction hash\n"
            "  \"outputidx\": n,          (numeric) Collateral transaction output index number\n"
            "  \"netaddr\": \"xxxx\",     (string) Masternode network address\n"
            "  \"addr\": \"xxxx\",        (string) KRISTA address for masternode payments\n"
            "  \"status\": \"xxxx\",      (string) Masternode status\n"
            "  \"message\": \"xxxx\"      (string) Masternode status message\n"
            "}\n"

            "\nExamples:\n" +
            HelpExampleCli("getmasternodestatus", "") + HelpExampleRpc("getmasternodestatus", ""));

    if (!fMasterNode)
        throw JSONRPCError(RPC_MISC_ERROR, _("This is not a masternode."));

    if (deterministicMNManager) {
        amnodeman.ManageStatus();
    }

    UniValue resultsObj(UniValue::VARR);

    for (const auto& activeMasternode : amnodeman.GetActiveMasternodesCopy()) {
        if (activeMasternode.vin == nullopt) {
            UniValue mnObj(UniValue::VOBJ);
            mnObj.push_back(Pair("alias", activeMasternode.strAlias));
            mnObj.push_back(Pair("txhash", "N/A"));
            mnObj.push_back(Pair("outputidx", -1));
            mnObj.push_back(Pair("netaddr", activeMasternode.service.ToString()));
            mnObj.push_back(Pair("addr", "N/A"));
            mnObj.push_back(Pair("status", activeMasternode.GetStatus()));
            mnObj.push_back(Pair("message", activeMasternode.GetStatusMessage()));
            resultsObj.push_back(mnObj);
            continue;
        }

        const dip3::CDeterministicMNList mnList = deterministicMNManager
            ? deterministicMNManager->GetListAtChainTip()
            : dip3::CDeterministicMNList();
        const dip3::CDeterministicMN* dip3Mn = nullptr;
        if (activeMasternode.blsKeyMasternode.IsValid()) {
            dip3Mn = mnList.GetMNByOperator(CBLSPubKey(activeMasternode.blsKeyMasternode));
        }
        if (!dip3Mn) {
            dip3Mn = mnList.GetMNByCollateral(activeMasternode.vin->prevout);
        }

        if (dip3Mn) {
            UniValue mnObj(UniValue::VOBJ);
            mnObj.push_back(Pair("alias", activeMasternode.strAlias));
            mnObj.push_back(Pair("txhash", activeMasternode.vin->prevout.hash.ToString()));
            mnObj.push_back(Pair("outputidx", (uint64_t)activeMasternode.vin->prevout.n));
            mnObj.push_back(Pair("netaddr", activeMasternode.service.ToString()));
            mnObj.push_back(Pair("addr", EncodeDestination(dip3Mn->state.pubKeyOwner.GetID())));
            mnObj.push_back(Pair("status", activeMasternode.GetStatus()));
            mnObj.push_back(Pair("message", activeMasternode.GetStatusMessage() + " (KTDIP3)"));
            resultsObj.push_back(mnObj);
            continue;
        }

        throw std::runtime_error("Masternode not found in KTDIP3 registered list. Current status: " + activeMasternode.GetStatusMessage());
    }

    return resultsObj;
}

UniValue getactivequorum(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 1)
        throw std::runtime_error(
            "getactivequorum ( height )\n"
            "\nReturns the deterministic on-chain LLMQ quorum active at the given height (defaults to next block nSpendHeight = currentHeight + 1).\n"
            "\nArguments:\n"
            "1. height    (numeric, optional) Target block height (defaults to currentHeight + 1).\n");

    LOCK(cs_main);
    int nCurrentHeight = chainActive.Height();
    if (nCurrentHeight < 0)
        throw JSONRPCError(RPC_IN_WARMUP, "Chain is not initialized");

    int nTargetHeight = nCurrentHeight + 1;
    if (request.params.size() >= 1 && !request.params[0].isNull()) {
        nTargetHeight = request.params[0].get_int();
        if (nTargetHeight < 0 || nTargetHeight > nCurrentHeight + 1)
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Block height out of range");
    }

    const CBlockIndex* pindexPrev = (nTargetHeight > 0 && nTargetHeight - 1 <= nCurrentHeight)
        ? chainActive[nTargetHeight - 1]
        : chainActive.Tip();

    llmq::CQuorum quorum = llmq::GetActiveQuorum(nTargetHeight, pindexPrev);

    bool fRotationActive = false;
    if (Params().NetworkID() == CBaseChainParams::MAIN) {
        fRotationActive = (quorum.nHeight >= 200);
    } else if (Params().NetworkID() == CBaseChainParams::TESTNET) {
        fRotationActive = (quorum.nHeight >= 200);
    } else {
        fRotationActive = (quorum.nHeight >= 800);
    }
    int quorumEpochInterval = (Params().NetworkID() == CBaseChainParams::MAIN) ? 100 : 10;
    int seedHeight = quorum.nHeight - 1;
    if (fRotationActive) {
        seedHeight = (quorum.nHeight / quorumEpochInterval) * quorumEpochInterval - 1;
    }
    if (seedHeight < 0) seedHeight = 0;

    uint256 seed;
    if (seedHeight <= nCurrentHeight && chainActive[seedHeight]) {
        seed = GetAdamSeed(chainActive[seedHeight]);
    }

    const size_t threshold = llmq::GetQuorumThreshold(quorum.members.size());

    UniValue membersArr(UniValue::VARR);
    const dip3::CDeterministicMNList tipMnList = deterministicMNManager
        ? deterministicMNManager->GetListAtChainTip()
        : dip3::CDeterministicMNList();
    for (size_t i = 0; i < quorum.members.size(); ++i) {
        const llmq::CQuorumMember& m = quorum.members[i];
        UniValue mObj(UniValue::VOBJ);
        mObj.push_back(Pair("rank", (int)(i + 1)));
        mObj.push_back(Pair("txhash", m.collateralOutpoint.hash.ToString()));
        mObj.push_back(Pair("outidx", (uint64_t)m.collateralOutpoint.n));
        mObj.push_back(Pair("pubkey", HexStr(m.pubKeyMasternode)));

        std::string strAddr = EncodeDestination(m.pubKeyMasternode.GetID());
        if (pcoinsTip) {
            const Coin& coin = pcoinsTip->AccessCoin(m.collateralOutpoint);
            if (!coin.IsSpent()) {
                CTxDestination dest;
                if (ExtractDestination(coin.out.scriptPubKey, dest)) {
                    strAddr = EncodeDestination(dest);
                }
            }
        }
        const dip3::CDeterministicMN* dmn = tipMnList.GetMNByCollateral(m.collateralOutpoint);
        if (strAddr == EncodeDestination(m.pubKeyMasternode.GetID()) && dmn && dmn->state.pubKeyOwner.IsValid()) {
            strAddr = EncodeDestination(dmn->state.pubKeyOwner.GetID());
        }
        mObj.push_back(Pair("addr", strAddr));
        mObj.push_back(Pair("status", "ENABLED"));

        std::string strIp = "On-Chain MN";
        if (dmn && dmn->state.addr.IsValid()) {
            strIp = dmn->state.addr.ToString();
        }
        mObj.push_back(Pair("ip", strIp));
        mObj.push_back(Pair("hasOnChainBls", m.blsPubKey.IsValid()));
        if (m.blsPubKey.IsValid()) {
            mObj.push_back(Pair("blsPubKey", HexStr(m.blsPubKey.begin(), m.blsPubKey.end())));
        }
        membersArr.push_back(mObj);
    }

    UniValue ret(UniValue::VOBJ);
    ret.push_back(Pair("chain", Params().NetworkIDString()));
    ret.push_back(Pair("currentHeight", nCurrentHeight));
    ret.push_back(Pair("targetHeight", nTargetHeight));
    ret.push_back(Pair("quorumHeight", quorum.nHeight));
    ret.push_back(Pair("dkgHeight", quorum.nHeight));
    ret.push_back(Pair("quorumHash", quorum.quorumHash.ToString()));
    ret.push_back(Pair("seedHeight", seedHeight));
    ret.push_back(Pair("seed", seed.ToString()));
    ret.push_back(Pair("threshold", (int)threshold));
    ret.push_back(Pair("developerFundAddress", Params().DeveloperFundAddress()));
    ret.push_back(Pair("treasuryPubKey", Params().GetConsensus().strTreasuryPubKey));
    ret.push_back(Pair("treasuryGovernanceStartHeight", Params().GetConsensus().nTreasuryGovernanceStartHeight));
    ret.push_back(Pair("members", membersArr));
    return ret;
}

static UniValue DeterministicMNToJSON(const dip3::CDeterministicMN& mn)
{
    UniValue obj(UniValue::VOBJ);
    obj.push_back(Pair("proTxHash", mn.proTxHash.ToString()));
    obj.push_back(Pair("collateralHash", mn.collateralOutpoint.hash.ToString()));
    obj.push_back(Pair("collateralIndex", (int)mn.collateralOutpoint.n));
    obj.push_back(Pair("collateralType", mn.state.fTaprootCollateral ? "taproot" : "p2pkh"));
    obj.push_back(Pair("shared", mn.state.IsSharedOrTaproot()));
    obj.push_back(Pair("service", mn.state.addr.ToString()));
    obj.push_back(Pair("ownerAddress", EncodeDestination(mn.state.pubKeyOwner.GetID())));
    if (mn.state.fTaprootCollateral && mn.state.pubKeyOwner.IsCompressed() && mn.state.pubKeyOwner.size() == 33) {
        const CXOnlyPubKey q(mn.state.pubKeyOwner.begin() + 1, 32);
        obj.push_back(Pair("taprootCollateralAddress", EncodeDestination(WitnessV1Taproot(q))));
    }
    obj.push_back(Pair("votingAddress", EncodeDestination(mn.state.keyIDVoting)));
    obj.push_back(Pair("operatorPubKey", HexStr(mn.state.blsPubKeyOperator.begin(), mn.state.blsPubKeyOperator.end())));
    obj.push_back(Pair("operatorReward", (int)mn.state.nOperatorReward));
    CTxDestination payoutDest;
    if (ExtractDestination(mn.state.scriptPayout, payoutDest)) {
        obj.push_back(Pair("payoutAddress", EncodeDestination(payoutDest)));
    }
    UniValue payeesArr(UniValue::VARR);
    for (const auto& payee : mn.state.vPayees) {
        UniValue pObj(UniValue::VOBJ);
        CTxDestination pDest;
        if (ExtractDestination(payee.scriptPubKey, pDest)) {
            pObj.push_back(Pair("address", EncodeDestination(pDest)));
        }
        pObj.push_back(Pair("scriptPubKey", HexStr(payee.scriptPubKey.begin(), payee.scriptPubKey.end())));
        pObj.push_back(Pair("shareBps", (int)payee.nShareBps));
        pObj.push_back(Pair("sharePct", strprintf("%.2f%%", static_cast<double>(payee.nShareBps) / 100.0)));
        payeesArr.push_back(pObj);
    }
    obj.push_back(Pair("payees", payeesArr));
    obj.push_back(Pair("registeredHeight", mn.state.nRegisteredHeight));
    obj.push_back(Pair("lastPaidHeight", mn.state.nLastPaidHeight));
    obj.push_back(Pair("PoSePenalty", mn.state.nPoSePenalty));
    obj.push_back(Pair("PoSeRevivedHeight", mn.state.nPoSeRevivedHeight));
    obj.push_back(Pair("PoSeBanHeight", mn.state.nPoSeBanHeight));
    obj.push_back(Pair("revocationReason", (int)mn.state.nRevocationReason));
    obj.push_back(Pair("valid", mn.state.IsValid()));
    return obj;
}

#ifdef ENABLE_WALLET
namespace {
struct ScopedExcludeUnlock {
    const COutPoint* outpoint;
    bool locked{false};
    explicit ScopedExcludeUnlock(const COutPoint* p) : outpoint(p)
    {
        if (pwalletMain && outpoint && !outpoint->IsNull() &&
            !pwalletMain->IsLockedCoin(outpoint->hash, outpoint->n)) {
            pwalletMain->LockCoin(*outpoint);
            locked = true;
        }
    }
    void dismiss() { locked = false; }
    ~ScopedExcludeUnlock()
    {
        if (locked && pwalletMain && outpoint) {
            pwalletMain->UnlockCoin(*outpoint);
        }
    }
};

struct ScopedBlsSecretReset {
    CBLSSecretKey& key;
    explicit ScopedBlsSecretReset(CBLSSecretKey& k) : key(k) {}
    ~ScopedBlsSecretReset() { key.Reset(); }
};
} // namespace

template <typename SignPayloadFn>
static uint256 CreateAndSendProTx(const CScript& dummyScript, SignPayloadFn signPayloadFn, const COutPoint* pExcludeOutpoint = nullptr)
{
    if (!pwalletMain) {
        throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not available");
    }
    EnsureWalletIsUnlocked();

    LOCK2(cs_main, pwalletMain->cs_wallet);
    ScopedExcludeUnlock excludeGuard(pExcludeOutpoint);

    // Pad initial fee so replacing dummyScript + re-signing inputs never drops below minRelayTxFee
    // (which otherwise causes "insufficient priority (code 66)" when paytxfee == 0).
    constexpr int kMaxFeeAttempts = 3;
    CAmount nFeePay = ::minRelayTxFee.GetFee(dummyScript.size() + 384);

    for (int attempt = 0; attempt < kMaxFeeAttempts; ++attempt) {
        CWalletTx wtx;
        CReserveKey reservekey(pwalletMain);
        CAmount nFeeRequired = 0;
        std::string strError;

        if (!pwalletMain->CreateTransaction(dummyScript, 0, wtx, reservekey, nFeeRequired, strError, nullptr, ALL_COINS, nFeePay)) {
            throw JSONRPCError(RPC_WALLET_ERROR, strError.empty() ? "CreateTransaction failed" : strError);
        }

        CMutableTransaction mtx(static_cast<const CTransaction&>(wtx));
        const uint256 inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtx));
        CScript finalScript = signPayloadFn(inputsHash);

        bool replaced = false;
        for (auto& out : mtx.vout) {
            if (out.nValue == 0 && !out.scriptPubKey.empty() && out.scriptPubKey[0] == OP_RETURN) {
                out.scriptPubKey = finalScript;
                replaced = true;
                break;
            }
        }
        if (!replaced) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "Failed to locate OP_RETURN output in ProTx");
        }

        const CTransaction txConst(mtx);
        std::vector<CTxOut> spentOutputs;
        spentOutputs.reserve(mtx.vin.size());
        CAmount nValueIn = 0;
        for (unsigned int nIn = 0; nIn < mtx.vin.size(); ++nIn) {
            auto mi = pwalletMain->mapWallet.find(mtx.vin[nIn].prevout.hash);
            if (mi == pwalletMain->mapWallet.end() || mtx.vin[nIn].prevout.n >= mi->second.vout.size()) {
                throw JSONRPCError(RPC_WALLET_ERROR, "Input not found in wallet for ProTx signing");
            }
            const CTxOut& prevOut = mi->second.vout[mtx.vin[nIn].prevout.n];
            spentOutputs.push_back(prevOut);
            nValueIn += prevOut.nValue;
        }

        PrecomputedTransactionData precom(txConst);
        precom.Init(txConst, std::vector<CTxOut>(spentOutputs));
        for (unsigned int nIn = 0; nIn < mtx.vin.size(); ++nIn) {
            SignatureData sigdata;
            if (!ProduceSignature(TransactionSignatureCreator(pwalletMain, &txConst, nIn, spentOutputs[nIn].nValue, precom, SIGHASH_ALL),
                                  spentOutputs[nIn].scriptPubKey, sigdata)) {
                throw JSONRPCError(RPC_WALLET_ERROR, "Failed to sign ProTx input");
            }
            UpdateTransaction(mtx, nIn, sigdata);
        }

        const CTransaction txSigned(mtx);
        int64_t nSigOpCost = static_cast<int64_t>(GetLegacySigOpCount(txSigned)) * WITNESS_SCALE_FACTOR;
        for (unsigned int nIn = 0; nIn < txSigned.vin.size(); ++nIn) {
            if (spentOutputs[nIn].scriptPubKey.IsPayToScriptHash()) {
                nSigOpCost += static_cast<int64_t>(spentOutputs[nIn].scriptPubKey.GetSigOpCount(txSigned.vin[nIn].scriptSig)) * WITNESS_SCALE_FACTOR;
            }
            nSigOpCost += CountWitnessSigOps(txSigned.vin[nIn].scriptSig, spentOutputs[nIn].scriptPubKey, &txSigned.vin[nIn].scriptWitness, STANDARD_SCRIPT_VERIFY_FLAGS);
        }

        const unsigned int nFinalVSize = static_cast<unsigned int>(GetVirtualTransactionSize(txSigned, nSigOpCost));
        const CAmount nActualFee = nValueIn - txSigned.GetValueOut();
        const CAmount nMinFinalFee = ::minRelayTxFee.GetFee(nFinalVSize);

        if (nActualFee < nMinFinalFee) {
            reservekey.ReturnKey();
            if (attempt + 1 < kMaxFeeAttempts) {
                nFeePay = std::max(nFeePay + ::minRelayTxFee.GetFee(256), ::minRelayTxFee.GetFee(nFinalVSize + 128));
                continue;
            }
            throw JSONRPCError(RPC_WALLET_ERROR, "Failed to compute sufficient relay fee for ProTx");
        }

        CWalletTx wtxSigned(pwalletMain, txSigned);
        CWallet::CommitResult res = pwalletMain->CommitTransaction(wtxSigned, reservekey, g_connman.get());
        if (res.status != CWallet::CommitStatus::OK) {
            throw JSONRPCError(RPC_WALLET_ERROR, res.ToString());
        }
        excludeGuard.dismiss();
        return wtxSigned.GetHash();
    }

    throw JSONRPCError(RPC_WALLET_ERROR, "Failed to create ProTx transaction");
}

static uint256 SendProUpServTx(const COutPoint& collateralOutpoint,
                               const uint256& proTxHash,
                               const CService& addr,
                               const CScript& opPayout,
                               const CBLSSecretKey& opSk)
{
    dip3::CProUpServTx ptx;
    ptx.nVersion = 1;
    ptx.proTxHash = proTxHash;
    ptx.addr = addr;
    ptx.scriptOperatorPayout = opPayout;
    const std::string& servDst = GetBLSDomainTag(BLSDomain::PROTX_UPSERV);
    CScript dummyScript = dip3::BuildProTxScript(dip3::PROTX_UPSERV, ptx);
    uint256 txHash = CreateAndSendProTx(dummyScript, [&](const uint256& inputsHash) {
        ptx.inputsHash = inputsHash;
        if (!ptx.blsSig.Sign(opSk, ptx.GetSignHash(), servDst)) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Failed to BLS-sign ProUpServTx");
        }
        return dip3::BuildProTxScript(dip3::PROTX_UPSERV, ptx);
    });
    if (pwalletMain) {
        CMasternodeWalletRecord metaRec;
        if (pwalletMain->GetMasternodeMeta(collateralOutpoint, metaRec)) {
            pwalletMain->UpdateMasternodeProTxHash(collateralOutpoint, proTxHash, addr.ToString(), "");
        }
    }
    return txHash;
}

static bool TryResolveLocalOperatorPoP(const COutPoint* pColOut, const CBLSPubKey& opPubKey, CBLSSignature& popOut)
{
    popOut.Reset();
    if (!opPubKey.IsValid()) {
        return false;
    }
    for (const auto& activeMn : amnodeman.GetActiveMasternodesCopy()) {
        if (activeMn.blsKeyMasternode.IsValid() && CBLSPubKey(activeMn.blsKeyMasternode) == opPubKey) {
            if (popOut.SignPoP(activeMn.blsKeyMasternode) && popOut.VerifyPoP(opPubKey)) {
                return true;
            }
        }
    }
    if (pwalletMain) {
        if (pColOut) {
            CKey mnKey;
            CBLSSecretKey opSk;
            const bool gotColKey = pwalletMain->GetMasternodeOperatorKeys(*pColOut, mnKey, opSk);
            mnKey = CKey();
            if (gotColKey && opSk.IsValid() && CBLSPubKey(opSk) == opPubKey) {
                const bool ok = popOut.SignPoP(opSk) && popOut.VerifyPoP(opPubKey);
                opSk.Reset();
                if (ok) {
                    return true;
                }
            }
            opSk.Reset();
        }
        {
            LOCK(pwalletMain->cs_wallet);
            for (const auto& rec : pwalletMain->GetAllMasternodeMeta()) {
                if (rec.operatorKeyID.IsNull()) {
                    continue;
                }
                CBLSSecretKey opSk;
                if (pwalletMain->GetBLSKey(rec.operatorKeyID, opSk) && opSk.IsValid() && CBLSPubKey(opSk) == opPubKey) {
                    const bool ok = popOut.SignPoP(opSk) && popOut.VerifyPoP(opPubKey);
                    opSk.Reset();
                    if (ok) {
                        return true;
                    }
                }
                opSk.Reset();
            }
        }
    }
    return false;
}

bool RegisterDip3MasternodeFromWallet(const COutPoint& colOut,
                                      const CService& addr,
                                      const CBLSPubKey& opPubKey,
                                      std::string& strTxHashOut,
                                      std::string& strErrOut,
                                      uint16_t nOperatorRewardBps,
                                      const std::string& strPayoutAddress,
                                      const CBLSSignature* pBlsPoP)
{
    if (!pwalletMain) {
        strErrOut = "Wallet is not available.";
        return false;
    }
    if (!deterministicMNManager) {
        strErrOut = "Deterministic MN manager not initialized.";
        return false;
    }
    if (pwalletMain->IsLocked()) {
        strErrOut = "Wallet is locked. Please unlock the wallet first.";
        return false;
    }
    if (!addr.IsValid() || addr.GetPort() == 0) {
        strErrOut = "Invalid Masternode IP:port.";
        return false;
    }
    if (!opPubKey.IsValid()) {
        strErrOut = "Invalid BLS operator public key.";
        return false;
    }
    if (nOperatorRewardBps > 10000) {
        strErrOut = "Operator reward must be 0..10000 bps.";
        return false;
    }

    const dip3::CDeterministicMNList mnList = deterministicMNManager->GetListAtChainTip();
    if (mnList.GetMNByCollateral(colOut) != nullptr) {
        strErrOut = "Masternode collateral is already registered on-chain via KTDIP3.";
        return false;
    }

    {
        LOCK(mempool.cs);
        for (const auto& entry : mempool.mapTx) {
            std::vector<unsigned char> vchPayload;
            bool fMalformed = false;
            if (dip3::ExtractProTxPayload(entry.GetTx(), vchPayload, fMalformed) == dip3::PROTX_REG && !fMalformed) {
                try {
                    CDataStream ds(vchPayload, SER_NETWORK, PROTOCOL_VERSION);
                    dip3::CProRegTx pendingPtx;
                    ds >> pendingPtx;
                    if (pendingPtx.collateralOutpoint == colOut) {
                        strErrOut = "A KTDIP3 ProRegTx registration for this collateral is already pending in the mempool (waiting for next block).";
                        return false;
                    }
                } catch (...) {
                }
            }
        }
    }

    CTxOut collateralTxOut;
    int depth = 0;
    {
        LOCK2(cs_main, pwalletMain->cs_wallet);
        auto it = pwalletMain->mapWallet.find(colOut.hash);
        if (it != pwalletMain->mapWallet.end() && colOut.n < it->second.vout.size()) {
            collateralTxOut = it->second.vout[colOut.n];
            depth = it->second.GetDepthInMainChain();
        } else {
            Coin coin;
            if (!pcoinsTip || !pcoinsTip->GetCoin(colOut, coin) || coin.IsSpent()) {
                strErrOut = "Collateral UTXO not found or already spent.";
                return false;
            }
            collateralTxOut = coin.out;
            depth = chainActive.Height() - coin.nHeight + 1;
        }
    }

    if (depth < MASTERNODE_MIN_CONFIRMATIONS) {
        strErrOut = strprintf("Collateral requires %d confirmations before KTDIP3 registration (currently %d/%d).",
                              MASTERNODE_MIN_CONFIRMATIONS, std::max(0, depth), MASTERNODE_MIN_CONFIRMATIONS);
        return false;
    }

    CTxDestination colDest;
    if (!ExtractDestination(collateralTxOut.scriptPubKey, colDest)) {
        strErrOut = "Could not extract collateral address.";
        return false;
    }
    const CKeyID* colKeyID = boost::get<CKeyID>(&colDest);
    if (!colKeyID) {
        strErrOut = "Collateral output must be a P2PKH address.";
        return false;
    }
    CKey ownerKey;
    {
        LOCK(pwalletMain->cs_wallet);
        if (!pwalletMain->GetKey(*colKeyID, ownerKey)) {
            strErrOut = "Private key for collateral address not found in wallet.";
            return false;
        }
    }

    CScript scriptPayout = collateralTxOut.scriptPubKey;
    if (!strPayoutAddress.empty()) {
        CTxDestination payoutDest = DecodeDestination(strPayoutAddress);
        if (!IsValidDestination(payoutDest)) {
            strErrOut = "Invalid payout address.";
            return false;
        }
        scriptPayout = GetScriptForDestination(payoutDest);
    }

    CBLSSignature blsPoP;
    if (pBlsPoP && pBlsPoP->IsValid()) {
        if (!pBlsPoP->VerifyPoP(opPubKey)) {
            strErrOut = "Invalid BLS Proof-of-Possession signature for operator public key.";
            return false;
        }
        blsPoP = *pBlsPoP;
    } else {
        TryResolveLocalOperatorPoP(&colOut, opPubKey, blsPoP);
    }
    if (!blsPoP.IsValid() || !blsPoP.VerifyPoP(opPubKey)) {
        strErrOut = "KTDIP3 ProRegTx v2 requires a valid BLS operator Proof-of-Possession (generate <public, pop> with 'protx bls_generate' or 'protx bls_pop').";
        return false;
    }

    dip3::CProRegTx ptx;
    ptx.nVersion = 2;
    ptx.collateralOutpoint = colOut;
    ptx.addr = addr;
    ptx.pubKeyOwner = ownerKey.GetPubKey();
    ptx.blsPubKeyOperator = opPubKey;
    ptx.blsPoP = blsPoP;
    ptx.keyIDVoting = *colKeyID;
    ptx.nOperatorReward = nOperatorRewardBps;
    ptx.scriptPayout = scriptPayout;
    ptx.vchSig.resize(72, 0);

    try {
        CScript dummyScript = dip3::BuildProTxScript(dip3::PROTX_REG, ptx);
        uint256 txHash = CreateAndSendProTx(dummyScript, [&](const uint256& inputsHash) {
            ptx.inputsHash = inputsHash;
            ptx.vchSig.clear();
            if (!ownerKey.Sign(ptx.GetSignHash(), ptx.vchSig)) {
                throw JSONRPCError(RPC_WALLET_ERROR, "Failed to sign ProRegTx with owner key");
            }
            return dip3::BuildProTxScript(dip3::PROTX_REG, ptx);
        }, &colOut);
        strTxHashOut = txHash.ToString();
        pwalletMain->UpdateMasternodeProTxHash(colOut, txHash, addr.ToString(), HexStr(opPubKey.begin(), opPubKey.end()));
        return true;
    } catch (const UniValue& objError) {
        const UniValue& msgVal = find_value(objError, "message");
        strErrOut = msgVal.isStr() ? msgVal.get_str() : objError.write();
        return false;
    } catch (const std::exception& e) {
        strErrOut = e.what();
        return false;
    }
}

bool UpdateDip3ServiceFromWallet(const uint256& proTxHash,
                                 const CService& addr,
                                 const CBLSSecretKey& opSk,
                                 std::string& strTxHashOut,
                                 std::string& strErrOut,
                                 const std::string& strOpPayoutAddress)
{
    if (!pwalletMain) {
        strErrOut = "Wallet is not available.";
        return false;
    }
    if (!deterministicMNManager) {
        strErrOut = "Deterministic MN manager not initialized.";
        return false;
    }
    if (pwalletMain->IsLocked()) {
        strErrOut = "Wallet is locked. Please unlock the wallet first.";
        return false;
    }
    if (proTxHash.IsNull()) {
        strErrOut = "Invalid ProTx hash.";
        return false;
    }
    if (!addr.IsValid() || addr.GetPort() == 0) {
        strErrOut = "Invalid Masternode IP:port.";
        return false;
    }
    if (!opSk.IsValid()) {
        strErrOut = "Invalid BLS operator secret key.";
        return false;
    }

    const dip3::CDeterministicMNList mnList = deterministicMNManager->GetListAtChainTip();
    const dip3::CDeterministicMN* pmn = mnList.GetMN(proTxHash);
    if (!pmn) {
        strErrOut = "ProTx not found on-chain.";
        return false;
    }
    if (!pmn->state.blsPubKeyOperator.IsValid()) {
        strErrOut = "Masternode has been revoked on-chain and cannot be revived with ProUpServTx.";
        return false;
    }
    if (CBLSPubKey(opSk) != pmn->state.blsPubKeyOperator) {
        strErrOut = "Operator BLS secret key does not match the on-chain operator public key for this Masternode.";
        return false;
    }

    if (pmn->state.IsBanned() && pmn->state.nPoSeBanHeight >= 0) {
        int nNextHeight = 0;
        {
            LOCK(cs_main);
            nNextHeight = chainActive.Height() + 1;
        }
        const int nCooldown = Params().GetConsensus().nPoseReviveCooldownBlocks;
        if ((nNextHeight - pmn->state.nPoSeBanHeight) < nCooldown) {
            const int nRemaining = nCooldown - (nNextHeight - pmn->state.nPoSeBanHeight);
            strErrOut = strprintf(
                "PoSe revive cooldown active: wait %d more block(s) (banned at #%d, revivable at #%d).",
                nRemaining, pmn->state.nPoSeBanHeight, pmn->state.nPoSeBanHeight + nCooldown);
            return false;
        }
    }

    {
        LOCK(mempool.cs);
        for (const auto& entry : mempool.mapTx) {
            std::vector<unsigned char> vchPayload;
            bool fMalformed = false;
            if (dip3::ExtractProTxPayload(entry.GetTx(), vchPayload, fMalformed) == dip3::PROTX_UPSERV && !fMalformed) {
                try {
                    CDataStream ds(vchPayload, SER_NETWORK, PROTOCOL_VERSION);
                    dip3::CProUpServTx pendingUpServ;
                    ds >> pendingUpServ;
                    if (pendingUpServ.proTxHash == proTxHash) {
                        strErrOut = "A ProUpServTx update/revive for this Masternode is already pending in the mempool (waiting for next block).";
                        return false;
                    }
                } catch (...) {
                }
            }
        }
    }

    CScript opPayout = pmn->state.scriptOperatorPayout;
    if (!strOpPayoutAddress.empty()) {
        if (pmn->state.nOperatorReward == 0) {
            strErrOut = "Operator payout address cannot be set when operatorReward is 0.";
            return false;
        }
        CTxDestination dest = DecodeDestination(strOpPayoutAddress);
        if (!IsValidDestination(dest)) {
            strErrOut = "Invalid operator payout address.";
            return false;
        }
        opPayout = GetScriptForDestination(dest);
    }

    try {
        uint256 txHash = SendProUpServTx(pmn->collateralOutpoint, proTxHash, addr, opPayout, opSk);
        strTxHashOut = txHash.ToString();
        return true;
    } catch (const UniValue& objError) {
        const UniValue& msgVal = find_value(objError, "message");
        strErrOut = msgVal.isStr() ? msgVal.get_str() : objError.write();
        return false;
    } catch (const std::exception& e) {
        strErrOut = e.what();
        return false;
    }
}

namespace {

struct ScopedSharedExcludeUnlock {
    const COutPoint* outpoint;
    bool locked{false};
    explicit ScopedSharedExcludeUnlock(const COutPoint* p) : outpoint(p)
    {
        if (pwalletMain && outpoint && !outpoint->IsNull() &&
            !pwalletMain->IsLockedCoin(outpoint->hash, outpoint->n)) {
            pwalletMain->LockCoin(*outpoint);
            locked = true;
        }
    }
    void dismiss() { locked = false; }
    ~ScopedSharedExcludeUnlock()
    {
        if (locked && pwalletMain && outpoint) {
            pwalletMain->UnlockCoin(*outpoint);
        }
    }
};

std::string ProTxToLowerAscii(std::string s)
{
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

UniValue ParseProTxObjectArg(const UniValue& val, const std::string& name)
{
    if (val.isObject()) {
        return val;
    }
    if (val.isStr()) {
        const std::string lower = ProTxToLowerAscii(val.get_str());
        if (lower == "prepare") {
            UniValue obj(UniValue::VOBJ);
            obj.push_back(Pair("mode", "prepare"));
            return obj;
        }
        UniValue parsed;
        if (!parsed.read(val.get_str()) || !parsed.isObject()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Invalid JSON object for %s", name));
        }
        return parsed;
    }
    throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("%s must be a JSON object", name));
}

std::vector<unsigned char> ParseProTxHexField(const UniValue& obj, const char* key, const std::string& label, bool allowEmpty = false)
{
    const UniValue& v = find_value(obj, key);
    if (v.isNull()) {
        if (allowEmpty) {
            return {};
        }
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Missing '%s' in %s", key, label));
    }
    if (!v.isStr()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("'%s' in %s must be hex string", key, label));
    }
    const std::string& hexStr = v.get_str();
    if (hexStr.empty()) {
        if (allowEmpty) {
            return {};
        }
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("'%s' in %s must not be empty", key, label));
    }
    if ((hexStr.size() % 2) != 0 || !IsHex(hexStr)) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Invalid hex for '%s' in %s", key, label));
    }
    return ParseHex(hexStr);
}

CPubKey ParseSharedOwnerPubKey(const std::string& ownerArg)
{
    if (IsHex(ownerArg)) {
        const std::vector<unsigned char> raw = ParseHex(ownerArg);
        if (raw.size() == 33) {
            const CPubKey pk(raw);
            if (!pk.IsCompressed() || !pk.IsFullyValid()) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid 33-byte compressed owner public key");
            }
            return pk;
        }
        if (raw.size() == 32) {
            const CXOnlyPubKey q(raw);
            if (!q.IsFullyValid()) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid 32-byte x-only Taproot owner public key");
            }
            std::vector<unsigned char> canonical(33);
            canonical[0] = 0x02;
            std::memcpy(canonical.data() + 1, q.begin(), 32);
            const CPubKey pk(canonical);
            if (!pk.IsCompressed() || !pk.IsFullyValid()) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Failed to derive canonical owner public key from x-only key");
            }
            return pk;
        }
    }

    const CTxDestination dest = DecodeDestination(ownerArg);
    if (const WitnessV1Taproot* pTap = boost::get<WitnessV1Taproot>(&dest)) {
        if (!pTap->IsFullyValid()) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid Taproot owner address");
        }
        std::vector<unsigned char> canonical(33);
        canonical[0] = 0x02;
        std::memcpy(canonical.data() + 1, pTap->begin(), 32);
        const CPubKey pk(canonical);
        if (!pk.IsCompressed() || !pk.IsFullyValid()) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Failed to derive canonical owner pubkey from Taproot address");
        }
        return pk;
    }
    if (const CKeyID* pKeyId = boost::get<CKeyID>(&dest)) {
        if (!pwalletMain) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not available");
        }
        CPubKey pk;
        LOCK(pwalletMain->cs_wallet);
        if (!pwalletMain->GetPubKey(*pKeyId, pk) || !pk.IsCompressed() || !pk.IsFullyValid()) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Compressed public key for P2PKH ownerAddress not found in wallet");
        }
        return pk;
    }

    throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY,
                       "owner must be a 33-byte compressed pubkey hex, 32-byte x-only pubkey hex, Taproot address, or wallet P2PKH address");
}

void PrepareUnsignedProTx(const CScript& dummyScript,
                          size_t nReservePayloadBytes,
                          const COutPoint* pExcludeOutpoint,
                          CMutableTransaction& mtxOut,
                          uint256& inputsHashOut)
{
    if (!pwalletMain) {
        throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not available");
    }
    EnsureWalletIsUnlocked();

    LOCK2(cs_main, pwalletMain->cs_wallet);
    ScopedSharedExcludeUnlock excludeGuard(pExcludeOutpoint);

    const size_t nEstimatedPayload = std::max<size_t>(dummyScript.size(), nReservePayloadBytes);
    const CAmount nFeePay = ::minRelayTxFee.GetFee(nEstimatedPayload + 512);

    CWalletTx wtx;
    CReserveKey reservekey(pwalletMain);
    CAmount nFeeRequired = 0;
    std::string strError;
    if (!pwalletMain->CreateTransaction(dummyScript, 0, wtx, reservekey, nFeeRequired, strError, nullptr, ALL_COINS, nFeePay)) {
        throw JSONRPCError(RPC_WALLET_ERROR, strError.empty() ? "CreateTransaction failed" : strError);
    }
    reservekey.KeepKey();

    CMutableTransaction mtx(static_cast<const CTransaction&>(wtx));
    for (CTxIn& txin : mtx.vin) {
        txin.scriptSig.clear();
        txin.scriptWitness.SetNull();
    }
    inputsHashOut = dip3::CalcProTxInputsHash(CTransaction(mtx));
    mtxOut = std::move(mtx);
}

uint256 FinalizeAndBroadcastPreparedProTx(const std::string& txHex,
                                          const uint256& expectedInputsHash,
                                          const CScript& finalScript,
                                          const COutPoint* pExcludeOutpoint)
{
    if (!pwalletMain) {
        throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not available");
    }
    if (!deterministicMNManager) {
        throw JSONRPCError(RPC_INTERNAL_ERROR, "Deterministic MN manager not initialized");
    }
    EnsureWalletIsUnlocked();

    CTransaction txDecoded;
    if (!DecodeHexTx(txDecoded, txHex)) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "Failed to decode prepared ProTx hex");
    }
    CMutableTransaction mtx(txDecoded);
    if (dip3::CalcProTxInputsHash(txDecoded) != expectedInputsHash) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Prepared ProTx inputsHash mismatch");
    }

    bool replaced = false;
    size_t nOpReturnCount = 0;
    CAmount nValueOut = 0;
    for (auto& out : mtx.vout) {
        if (out.nValue == 0 && !out.scriptPubKey.empty() && out.scriptPubKey[0] == OP_RETURN) {
            ++nOpReturnCount;
            if (nOpReturnCount > 1) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Prepared ProTx cannot contain multiple OP_RETURN outputs");
            }
            if (!replaced) {
                out.scriptPubKey = finalScript;
                replaced = true;
            }
        } else {
            if (!Params().GetConsensus().MoneyRange(out.nValue) ||
                !Params().GetConsensus().MoneyRange(nValueOut + out.nValue)) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Prepared ProTx output value out of range");
            }
            if ((pwalletMain->IsMine(out) & ISMINE_SPENDABLE) == 0) {
                throw JSONRPCError(RPC_WALLET_ERROR, "Prepared ProTx contains non-wallet or non-spendable output");
            }
            nValueOut += out.nValue;
        }
    }
    if (!replaced) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Failed to locate OP_RETURN output in prepared ProTx");
    }

    LOCK2(cs_main, pwalletMain->cs_wallet);
    ScopedSharedExcludeUnlock excludeGuard(pExcludeOutpoint);

    const dip3::CDeterministicMNList mnList = deterministicMNManager->GetListAtChainTip();
    const CTransaction txConst(mtx);
    std::vector<CTxOut> spentOutputs;
    spentOutputs.reserve(mtx.vin.size());
    CAmount nValueIn = 0;
    for (unsigned int nIn = 0; nIn < mtx.vin.size(); ++nIn) {
        const COutPoint& prevOutpoint = mtx.vin[nIn].prevout;
        if (pExcludeOutpoint && prevOutpoint == *pExcludeOutpoint) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Prepared ProTx cannot spend its protected collateral outpoint");
        }
        if (pwalletMain->IsLockedCoin(prevOutpoint.hash, prevOutpoint.n)) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Prepared ProTx attempts to spend a locked coin");
        }
        if (mnList.HasCollateral(prevOutpoint)) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Prepared ProTx attempts to spend an active masternode collateral");
        }
        {
            LOCK(mempool.cs);
            if (mempool.mapProRegByCollateral.count(prevOutpoint) > 0) {
                throw JSONRPCError(RPC_WALLET_ERROR, "Prepared ProTx attempts to spend a pending ProRegTx collateral");
            }
        }
        auto mi = pwalletMain->mapWallet.find(prevOutpoint.hash);
        if (mi == pwalletMain->mapWallet.end() || prevOutpoint.n >= mi->second.vout.size()) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Prepared ProTx input not found in wallet");
        }
        const CTxOut& prevOut = mi->second.vout[prevOutpoint.n];
        if (!Params().GetConsensus().MoneyRange(prevOut.nValue) ||
            !Params().GetConsensus().MoneyRange(nValueIn + prevOut.nValue)) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Prepared ProTx input value out of range");
        }
        spentOutputs.push_back(prevOut);
        nValueIn += prevOut.nValue;
    }

    PrecomputedTransactionData precom(txConst);
    precom.Init(txConst, std::vector<CTxOut>(spentOutputs));
    for (unsigned int nIn = 0; nIn < mtx.vin.size(); ++nIn) {
        SignatureData sigdata;
        if (!ProduceSignature(TransactionSignatureCreator(pwalletMain, &txConst, nIn, spentOutputs[nIn].nValue, precom, SIGHASH_ALL),
                              spentOutputs[nIn].scriptPubKey, sigdata)) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Failed to sign prepared ProTx wallet input");
        }
        UpdateTransaction(mtx, nIn, sigdata);
    }

    const CTransaction txSigned(mtx);
    int64_t nSigOpCost = static_cast<int64_t>(GetLegacySigOpCount(txSigned)) * WITNESS_SCALE_FACTOR;
    for (unsigned int nIn = 0; nIn < txSigned.vin.size(); ++nIn) {
        if (spentOutputs[nIn].scriptPubKey.IsPayToScriptHash()) {
            nSigOpCost += static_cast<int64_t>(spentOutputs[nIn].scriptPubKey.GetSigOpCount(txSigned.vin[nIn].scriptSig)) * WITNESS_SCALE_FACTOR;
        }
        nSigOpCost += CountWitnessSigOps(txSigned.vin[nIn].scriptSig, spentOutputs[nIn].scriptPubKey, &txSigned.vin[nIn].scriptWitness, STANDARD_SCRIPT_VERIFY_FLAGS);
    }

    const unsigned int nFinalVSize = static_cast<unsigned int>(GetVirtualTransactionSize(txSigned, nSigOpCost));
    const CAmount nActualFee = nValueIn - nValueOut;
    const CAmount nMinFinalFee = ::minRelayTxFee.GetFee(nFinalVSize);
    const CAmount nMaxAllowedFee = std::max<CAmount>(maxTxFee, nMinFinalFee * 10);
    if (nActualFee < nMinFinalFee || nActualFee > nMaxAllowedFee) {
        throw JSONRPCError(RPC_WALLET_ERROR,
                           strprintf("Prepared ProTx fee (%lld sat) outside safe bounds [%lld, %lld] sat for %u vbytes",
                                     static_cast<long long>(nActualFee),
                                     static_cast<long long>(nMinFinalFee),
                                     static_cast<long long>(nMaxAllowedFee),
                                     nFinalVSize));
    }

    CValidationState state;
    if (!deterministicMNManager->CheckSpecialTx(txSigned, chainActive.Tip(), state, *pcoinsTip)) {
        throw JSONRPCError(RPC_VERIFY_ERROR, strprintf("ProTx rejected by consensus validation: %s", FormatStateMessage(state)));
    }

    CReserveKey dummyReserve(pwalletMain);
    CWalletTx wtxSigned(pwalletMain, txSigned);
    CWallet::CommitResult res = pwalletMain->CommitTransaction(wtxSigned, dummyReserve, g_connman.get());
    if (res.status != CWallet::CommitStatus::OK) {
        throw JSONRPCError(RPC_WALLET_ERROR, res.ToString());
    }
    excludeGuard.dismiss();
    return wtxSigned.GetHash();
}

template <typename ProTxT>
UniValue ExecuteSharedProTxAuth(dip3::ProTxType proTxType,
                                  const char* typeLabel,
                                  ProTxT& ptx,
                                  const CPubKey& ownerPubKey,
                                  const UniValue& authArg,
                                  const COutPoint* pExcludeOutpoint)
{
    const UniValue authObj = ParseProTxObjectArg(authArg, "auth_json");
    const UniValue& modeVal = find_value(authObj, "mode");
    if (!modeVal.isStr() || modeVal.get_str().empty()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "auth_json requires string field 'mode' ('prepare'|'keypath'|'tapscript'|'ecdsa')");
    }
    const std::string mode = ProTxToLowerAscii(modeVal.get_str());

    if (mode == "prepare") {
        ptx.nAuthMode = dip3::PROTX_AUTH_TAPROOT_KEYPATH;
        ptx.vchSig.resize(64, 0);
        const CScript dummyScript = dip3::BuildProTxScript(proTxType, ptx);

        CMutableTransaction mtxPrepared;
        uint256 inputsHash;
        PrepareUnsignedProTx(dummyScript, 1024, pExcludeOutpoint, mtxPrepared, inputsHash);

        ptx.inputsHash = inputsHash;
        ptx.vchSig.clear();
        const uint256 signHash = ptx.GetSignHash();
        const uint256 keyPathMsgHash = dip3::ComputeProTxKeyPathSigHash(signHash);

        UniValue res(UniValue::VOBJ);
        res.push_back(Pair("prepared", true));
        res.push_back(Pair("type", typeLabel));
        res.push_back(Pair("txHex", EncodeHexTx(CTransaction(mtxPrepared))));
        res.push_back(Pair("inputsHash", inputsHash.ToString()));
        res.push_back(Pair("signHash", HexStr(signHash.begin(), signHash.end())));
        res.push_back(Pair("keyPathMsgHash", HexStr(keyPathMsgHash.begin(), keyPathMsgHash.end())));

        const std::vector<unsigned char> leafBytes = ParseProTxHexField(authObj, "leafScript", "auth_json", /*allowEmpty=*/true);
        if (!leafBytes.empty()) {
            const CScript leafCScript(leafBytes.begin(), leafBytes.end());
            const uint256 leafHash = ComputeTapLeafHash(0xc0, leafCScript);
            const uint256 tapscriptMsgHash = dip3::ComputeProTxTapscriptSigHash(leafHash, signHash);
            res.push_back(Pair("leafHash", HexStr(leafHash.begin(), leafHash.end())));
            res.push_back(Pair("tapscriptMsgHash", HexStr(tapscriptMsgHash.begin(), tapscriptMsgHash.end())));
        }
        return res;
    }

    if (mode == "keypath") {
        if (!ownerPubKey.IsCompressed() || !ownerPubKey.IsFullyValid() || ownerPubKey[0] != 0x02) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "keypath mode requires canonical even-Y Taproot ownerPubKey (0x02 || Q)");
        }
        const UniValue& txHexVal = find_value(authObj, "txHex");
        if (!txHexVal.isStr() || txHexVal.get_str().empty()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "keypath mode requires 'txHex' from auth_json.mode='prepare'");
        }
        const std::vector<unsigned char> sigBytes = ParseProTxHexField(authObj, "signature", "auth_json");
        if (sigBytes.size() != 64) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "keypath 'signature' must be 64-byte Schnorr signature");
        }
        CTransaction txDecoded;
        if (!DecodeHexTx(txDecoded, txHexVal.get_str())) {
            throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "Invalid 'txHex' in auth_json");
        }
        const uint256 inputsHash = dip3::CalcProTxInputsHash(txDecoded);
        ptx.inputsHash = inputsHash;
        ptx.nAuthMode = dip3::PROTX_AUTH_TAPROOT_KEYPATH;
        ptx.vchSig = sigBytes;
        ptx.tapscriptAuth = dip3::CProTxTapscriptAuth();

        const CXOnlyPubKey Q(ownerPubKey.begin() + 1, 32);
        const uint256 msgHash = dip3::ComputeProTxKeyPathSigHash(ptx.GetSignHash());
        if (!Q.VerifySchnorr(msgHash, ptx.vchSig)) {
            throw JSONRPCError(RPC_VERIFY_ERROR, "keypath Schnorr signature failed verification against Taproot owner key Q");
        }

        const CScript finalScript = dip3::BuildProTxScript(proTxType, ptx);
        return FinalizeAndBroadcastPreparedProTx(txHexVal.get_str(), inputsHash, finalScript, pExcludeOutpoint).ToString();
    }

    if (mode == "tapscript") {
        const UniValue& txHexVal = find_value(authObj, "txHex");
        if (!txHexVal.isStr() || txHexVal.get_str().empty()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "tapscript mode requires 'txHex' from auth_json.mode='prepare'");
        }
        const UniValue& nestedTapVal = find_value(authObj, "tapscriptAuth");
        const UniValue& srcObj = nestedTapVal.isObject() ? nestedTapVal : authObj;

        const std::vector<unsigned char> leafBytes = ParseProTxHexField(srcObj, "leafScript", "auth_json");
        const std::vector<unsigned char> controlBlock = ParseProTxHexField(srcObj, "controlBlock", "auth_json");
        if (leafBytes.empty() || leafBytes.size() > dip3::MAX_PROTX_TAPSCRIPT_SIZE) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "tapscript leafScript exceeds maximum ProTx Tapscript size");
        }
        if (controlBlock.size() < 33 || controlBlock.size() > dip3::MAX_PROTX_CONTROL_BLOCK_SIZE ||
            ((controlBlock.size() - 33) % 32) != 0 || (controlBlock[0] & 0xfe) != 0xc0 ||
            !CXOnlyPubKey(&controlBlock[1], 32).IsFullyValid()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid Taproot control block in tapscript auth_json");
        }
        const UniValue& sigsVal = find_value(srcObj, "signatures");
        if (!sigsVal.isArray() || sigsVal.empty()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "tapscript mode requires non-empty 'signatures' JSON array");
        }

        std::vector<std::vector<unsigned char>> vchSigs;
        vchSigs.reserve(sigsVal.size());
        for (size_t i = 0; i < sigsVal.size(); ++i) {
            if (!sigsVal[i].isStr()) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("tapscript signatures[%u] must be hex string", static_cast<unsigned>(i)));
            }
            const std::string& s = sigsVal[i].get_str();
            if (s.empty()) {
                vchSigs.emplace_back();
            } else {
                if (s.size() != 128 || !IsHex(s)) {
                    throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("tapscript signatures[%u] must be empty or 64-byte Schnorr signature hex", static_cast<unsigned>(i)));
                }
                vchSigs.push_back(ParseHex(s));
            }
        }

        CTransaction txDecoded;
        if (!DecodeHexTx(txDecoded, txHexVal.get_str())) {
            throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "Invalid 'txHex' in auth_json");
        }
        const uint256 inputsHash = dip3::CalcProTxInputsHash(txDecoded);
        ptx.inputsHash = inputsHash;
        ptx.nAuthMode = dip3::PROTX_AUTH_TAPROOT_SCRIPT;
        ptx.vchSig.clear();
        ptx.tapscriptAuth.leafScript = leafBytes;
        ptx.tapscriptAuth.controlBlock = controlBlock;
        ptx.tapscriptAuth.vchSigs = std::move(vchSigs);

        const CScript finalScript = dip3::BuildProTxScript(proTxType, ptx);
        return FinalizeAndBroadcastPreparedProTx(txHexVal.get_str(), inputsHash, finalScript, pExcludeOutpoint).ToString();
    }

    if (mode == "ecdsa") {
        ptx.nAuthMode = dip3::PROTX_AUTH_ECDSA_P2PKH;
        ptx.tapscriptAuth = dip3::CProTxTapscriptAuth();

        const UniValue& txHexVal = find_value(authObj, "txHex");
        const UniValue& sigVal = find_value(authObj, "signature");
        if (!txHexVal.isNull() || !sigVal.isNull()) {
            if (!txHexVal.isStr() || txHexVal.get_str().empty() || !sigVal.isStr() || sigVal.get_str().empty()) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Prepared ecdsa mode requires both 'txHex' and 'signature'");
            }
            const std::vector<unsigned char> sigBytes = ParseProTxHexField(authObj, "signature", "auth_json");
            CTransaction txDecoded;
            if (!DecodeHexTx(txDecoded, txHexVal.get_str())) {
                throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "Invalid 'txHex' in auth_json");
            }
            const uint256 inputsHash = dip3::CalcProTxInputsHash(txDecoded);
            ptx.inputsHash = inputsHash;
            ptx.vchSig = sigBytes;
            if (!ownerPubKey.VerifyStrictDER(ptx.GetSignHash(), ptx.vchSig)) {
                throw JSONRPCError(RPC_VERIFY_ERROR, "ecdsa signature failed strict DER verification against ownerPubKey");
            }
            const CScript finalScript = dip3::BuildProTxScript(proTxType, ptx);
            return FinalizeAndBroadcastPreparedProTx(txHexVal.get_str(), inputsHash, finalScript, pExcludeOutpoint).ToString();
        }

        if (!pwalletMain) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not available");
        }
        EnsureWalletIsUnlocked();
        CKey ownerKey;
        {
            LOCK(pwalletMain->cs_wallet);
            if (!pwalletMain->GetKey(ownerPubKey.GetID(), ownerKey)) {
                throw JSONRPCError(RPC_WALLET_ERROR, "Owner private key not found in wallet for ECDSA signing");
            }
        }
        ptx.vchSig.resize(72, 0);
        const CScript dummyScript = dip3::BuildProTxScript(proTxType, ptx);
        const uint256 txHash = CreateAndSendProTx(dummyScript, [&](const uint256& inputsHash) {
            ptx.inputsHash = inputsHash;
            ptx.vchSig.clear();
            if (!ownerKey.Sign(ptx.GetSignHash(), ptx.vchSig)) {
                throw JSONRPCError(RPC_WALLET_ERROR, "Failed to ECDSA-sign ProTx with owner key");
            }
            return dip3::BuildProTxScript(proTxType, ptx);
        }, pExcludeOutpoint);
        return txHash.ToString();
    }

    throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Invalid auth_json mode '%s' (expected prepare|keypath|tapscript|ecdsa)", mode));
}

} // namespace
#endif // ENABLE_WALLET

static int ParseProTxIntArg(const UniValue& val, const std::string& name)
{
    if (val.isNum()) {
        return val.get_int();
    }
    if (val.isStr()) {
        int32_t out = 0;
        if (ParseInt32(val.get_str(), &out)) {
            return out;
        }
    }
    throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Invalid integer for %s", name));
}

static UniValue ParseProTxJsonArg(const UniValue& val, const std::string& name, bool requireArray = false, bool requireObject = false)
{
    UniValue parsed;
    if (val.isArray() || val.isObject()) {
        parsed = val;
    } else if (val.isStr()) {
        if (!parsed.read(val.get_str())) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Invalid JSON for %s", name));
        }
    } else {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("%s must be JSON text, array, or object", name));
    }
    if (requireArray && !parsed.isArray()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("%s must be a JSON array", name));
    }
    if (requireObject && !parsed.isObject()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("%s must be a JSON object", name));
    }
    return parsed;
}

static std::vector<dip3::CMasternodePayeeShare> ParseProTxPayeesJSON(const UniValue& val)
{
    const UniValue arr = ParseProTxJsonArg(val, "payees_json", /*requireArray=*/true);
    if (arr.empty() || arr.size() > dip3::MAX_SHARED_MN_PAYEES) {
        throw JSONRPCError(RPC_INVALID_PARAMETER,
                           strprintf("payees_json must contain 1..%u payees", static_cast<unsigned>(dip3::MAX_SHARED_MN_PAYEES)));
    }

    std::vector<dip3::CMasternodePayeeShare> vPayees;
    std::set<CScript> seenScripts;
    uint32_t nTotalBps = 0;
    vPayees.reserve(arr.size());

    for (size_t i = 0; i < arr.size(); ++i) {
        const UniValue& item = arr[i];
        if (!item.isObject()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("payees[%u] must be an object", static_cast<unsigned>(i)));
        }

        const UniValue& bpsVal = !find_value(item, "share_bps").isNull() ? find_value(item, "share_bps")
                               : !find_value(item, "shareBps").isNull() ? find_value(item, "shareBps")
                               : find_value(item, "bps");
        if (bpsVal.isNull()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("payees[%u] missing 'share_bps'", static_cast<unsigned>(i)));
        }
        const int nShareBps = ParseProTxIntArg(bpsVal, strprintf("payees[%u].share_bps", static_cast<unsigned>(i)));
        if (nShareBps < dip3::MIN_SHARED_MN_SHARE_BPS || nShareBps > dip3::SHARED_MN_TOTAL_BPS) {
            throw JSONRPCError(RPC_INVALID_PARAMETER,
                               strprintf("payees[%u].share_bps must be in %u..%u",
                                         static_cast<unsigned>(i), dip3::MIN_SHARED_MN_SHARE_BPS, dip3::SHARED_MN_TOTAL_BPS));
        }

        CScript scriptPayout;
        const UniValue& spkVal = !find_value(item, "scriptPubKey").isNull() ? find_value(item, "scriptPubKey") : find_value(item, "payoutScript");
        if (!spkVal.isNull()) {
            if (!spkVal.isStr() || spkVal.get_str().empty() || (spkVal.get_str().size() % 2) != 0 || !IsHex(spkVal.get_str())) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Invalid scriptPubKey hex in payees[%u]", static_cast<unsigned>(i)));
            }
            const std::vector<unsigned char> bytes = ParseHex(spkVal.get_str());
            scriptPayout = CScript(bytes.begin(), bytes.end());
        } else {
            const UniValue& addrVal = !find_value(item, "address").isNull() ? find_value(item, "address")
                                    : !find_value(item, "payout").isNull() ? find_value(item, "payout")
                                    : find_value(item, "payoutAddress");
            if (!addrVal.isStr() || addrVal.get_str().empty()) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("payees[%u] missing 'address' or 'scriptPubKey'", static_cast<unsigned>(i)));
            }
            const CTxDestination dest = DecodeDestination(addrVal.get_str());
            if (!IsValidDestination(dest)) {
                throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, strprintf("Invalid address in payees[%u]: %s", static_cast<unsigned>(i), addrVal.get_str()));
            }
            scriptPayout = GetScriptForDestination(dest);
        }

        if (!dip3::IsCanonicalSharedPayoutScript(scriptPayout)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Non-canonical payout script in payees[%u]", static_cast<unsigned>(i)));
        }
        if (!seenScripts.insert(scriptPayout).second) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Duplicate payout script in payees[%u]", static_cast<unsigned>(i)));
        }
        nTotalBps += static_cast<uint32_t>(nShareBps);
        vPayees.emplace_back(std::move(scriptPayout), static_cast<uint16_t>(nShareBps));
    }

    if (nTotalBps != dip3::SHARED_MN_TOTAL_BPS) {
        throw JSONRPCError(RPC_INVALID_PARAMETER,
                           strprintf("payees_json share_bps must sum to %u (got %u)", dip3::SHARED_MN_TOTAL_BPS, nTotalBps));
    }
    return vPayees;
}

UniValue protx(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1) {
        throw std::runtime_error(
            "protx \"command\" ...\n"
            "Manage and query KTIP-0014 (DIP3) and KTIP-0013 (Shared MN) deterministic masternodes.\n"
            "Commands:\n"
            "  bls_generate                                                              Generate a fresh BLS12-381 operator keypair & PoP\n"
            "  bls_pop <opBlsSecret>                                                     Compute BLS12-381 Proof-of-Possession for an existing secret key\n"
            "  list [registered|valid|detailed]                                          List deterministic masternodes at chain tip\n"
            "  info <proTxHash>                                                          Show detailed info for a deterministic masternode\n"
            "  register <colHash> <colIdx> <ip:port> <ownerAddr> <opBlsPub> <voteAddr> <opRewardBps> <payoutAddr> (<opBlsPoP>)\n"
            "  register_shared <colHash> <colIdx> <ip:port> <ownerPubKeyOrTaproot> <opBlsPub> <voteAddr> <opRewardBps> <payees_json> <auth_json> (<opBlsPoP>)\n"
            "  update_service <proTxHash> <ip:port> <opBlsSecret> (<opPayoutAddr>)       Update service IP:port / revive PoSe ban\n"
            "  update_registrar <proTxHash> <opBlsPub> <voteAddr> <payoutAddr> (<opBlsPoP>) Update operator / voting / payout\n"
            "  update_registrar_shared <proTxHash> <opBlsPub> <voteAddr> <auth_json> (<opBlsPoP>) Update shared MN operator / voting\n"
            "  revoke <proTxHash> <opBlsSecret> (<reason>)                               Revoke operator BLS key\n"
            "  wallet_list                                                               List wallet-managed masternodes & drafts (wallet.dat)\n"
            "  set_alias <outpoint_or_protxhash> <alias>                                 Set or rename local alias in wallet.dat\n"
            "  remove_meta <outpoint_or_protxhash_or_alias> (unlock_collateral)          Remove local metadata/draft from wallet.dat\n"
        );
    }

    const std::string cmd = request.params[0].get_str();

    if (cmd == "bls_generate") {
        CBLSSecretKey sk;
        sk.MakeNewKey();
        CBLSPubKey pk(sk);
        CBLSSignature pop;
        if (!pop.SignPoP(sk)) {
            sk.Reset();
            throw JSONRPCError(RPC_INTERNAL_ERROR, "Failed to sign BLS Proof-of-Possession");
        }
        UniValue obj(UniValue::VOBJ);
        obj.push_back(Pair("secret", HexStr(sk.begin(), sk.end())));
        obj.push_back(Pair("public", HexStr(pk.begin(), pk.end())));
        obj.push_back(Pair("pop", HexStr(pop.begin(), pop.end())));
        sk.Reset();
        return obj;
    }

    if (cmd == "bls_pop") {
        if (request.params.size() < 2) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "protx bls_pop requires <operatorSecretKey>");
        }
        std::vector<unsigned char> vchOpSk = ParseHexV(request.params[1], "operatorSecretKey");
        CBLSSecretKey sk;
        const bool fOk = sk.SetBuf(vchOpSk.data(), vchOpSk.size()) && sk.IsValid();
        if (!vchOpSk.empty()) {
            memory_cleanse(vchOpSk.data(), vchOpSk.size());
        }
        if (!fOk) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid 32-byte BLS operatorSecretKey");
        }
        CBLSPubKey pk(sk);
        CBLSSignature pop;
        const bool fPopOk = pk.IsValid() && pop.SignPoP(sk);
        sk.Reset();
        if (!fPopOk) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "Failed to sign BLS Proof-of-Possession");
        }
        UniValue obj(UniValue::VOBJ);
        obj.push_back(Pair("public", HexStr(pk.begin(), pk.end())));
        obj.push_back(Pair("pop", HexStr(pop.begin(), pop.end())));
        return obj;
    }

    if (!deterministicMNManager) {
        throw JSONRPCError(RPC_INTERNAL_ERROR, "Deterministic MN manager not initialized");
    }

    const dip3::CDeterministicMNList mnList = deterministicMNManager->GetListAtChainTip();

    if (cmd == "list") {
        std::string mode = (request.params.size() > 1) ? request.params[1].get_str() : "registered";
        UniValue arr(UniValue::VARR);
        for (const auto& kv : mnList.mapMNs) {
            if (mode == "valid" && !kv.second.state.IsValid()) {
                continue;
            }
            if (mode == "detailed") {
                arr.push_back(DeterministicMNToJSON(kv.second));
            } else {
                arr.push_back(kv.first.ToString());
            }
        }
        return arr;
    }

    if (cmd == "info") {
        if (request.params.size() < 2) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "protx info requires <proTxHash>");
        }
        uint256 proTxHash = ParseHashV(request.params[1], "proTxHash");
        const dip3::CDeterministicMN* pmn = mnList.GetMN(proTxHash);
        if (!pmn) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "ProTx not found");
        }
        return DeterministicMNToJSON(*pmn);
    }

#ifdef ENABLE_WALLET
    if (cmd == "register") {
        if (request.params.size() < 9) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "protx register requires 8 arguments: <colHash> <colIdx> <ip:port> <ownerAddr> <opBlsPub> <voteAddr> <opRewardBps> <payoutAddr>");
        }
        if (!pwalletMain) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not available");
        }

        uint256 colHash = ParseHashV(request.params[1], "collateralHash");
        int colIdx = ParseProTxIntArg(request.params[2], "collateralIndex");
        if (colIdx < 0) throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid collateralIndex");
        COutPoint colOut(colHash, (uint32_t)colIdx);

        CService addr;
        if (!Lookup(request.params[3].get_str().c_str(), addr, Params().GetDefaultPort(), false) || !addr.IsValid() || addr.GetPort() == 0) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid ipAndPort");
        }

        CTxDestination ownerDest = DecodeDestination(request.params[4].get_str());
        const CKeyID* ownerKeyID = boost::get<CKeyID>(&ownerDest);
        if (!ownerKeyID) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "ownerAddress must be a P2PKH address");
        }
        EnsureWalletIsUnlocked();
        CKey ownerKey;
        if (!pwalletMain->GetKey(*ownerKeyID, ownerKey)) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Private key for ownerAddress not found in wallet");
        }

        std::vector<unsigned char> vchOpPub = ParseHexV(request.params[5], "operatorPubKey");
        CBLSPubKey opPubKey;
        if (!opPubKey.SetBuf(vchOpPub.data(), vchOpPub.size()) || !opPubKey.IsValid()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid 48-byte BLS operatorPubKey");
        }

        CTxDestination voteDest = DecodeDestination(request.params[6].get_str());
        const CKeyID* voteKeyID = boost::get<CKeyID>(&voteDest);
        if (!voteKeyID) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "votingAddress must be a P2PKH address");
        }

        int opReward = ParseProTxIntArg(request.params[7], "operatorReward");
        if (opReward < 0 || opReward > 10000) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "operatorReward must be 0..10000 (bps)");
        }

        CTxDestination payoutDest = DecodeDestination(request.params[8].get_str());
        if (!IsValidDestination(payoutDest)) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid payoutAddress");
        }

        CBLSSignature blsPoP;
        if (request.params.size() > 9 && !request.params[9].get_str().empty()) {
            std::vector<unsigned char> vchPoP = ParseHexV(request.params[9], "operatorBlsPoP");
            if (vchPoP.size() != 96 || !blsPoP.SetBuf(vchPoP.data(), vchPoP.size()) || !blsPoP.VerifyPoP(opPubKey)) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid 96-byte BLS operatorBlsPoP for operatorPubKey");
            }
        } else {
            TryResolveLocalOperatorPoP(&colOut, opPubKey, blsPoP);
        }
        if (!blsPoP.IsValid() || !blsPoP.VerifyPoP(opPubKey)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "KTDIP3 ProRegTx v2 requires <operatorBlsPoP> (9th param) or local operator secret key");
        }

        dip3::CProRegTx ptx;
        ptx.nVersion = 2;
        ptx.collateralOutpoint = colOut;
        ptx.addr = addr;
        ptx.pubKeyOwner = ownerKey.GetPubKey();
        ptx.blsPubKeyOperator = opPubKey;
        ptx.blsPoP = blsPoP;
        ptx.keyIDVoting = *voteKeyID;
        ptx.nOperatorReward = (uint16_t)opReward;
        ptx.scriptPayout = GetScriptForDestination(payoutDest);
        ptx.vchSig.resize(72, 0);

        CScript dummyScript = dip3::BuildProTxScript(dip3::PROTX_REG, ptx);
        uint256 txHash = CreateAndSendProTx(dummyScript, [&](const uint256& inputsHash) {
            ptx.inputsHash = inputsHash;
            ptx.vchSig.clear();
            if (!ownerKey.Sign(ptx.GetSignHash(), ptx.vchSig)) {
                throw JSONRPCError(RPC_WALLET_ERROR, "Failed to sign ProRegTx with owner key");
            }
            return dip3::BuildProTxScript(dip3::PROTX_REG, ptx);
        }, &colOut);
        {
            CMasternodeWalletRecord metaRec;
            if (pwalletMain->GetMasternodeMeta(colOut, metaRec)) {
                pwalletMain->UpdateMasternodeProTxHash(colOut, txHash, addr.ToString(), HexStr(opPubKey.begin(), opPubKey.end()));
            } else {
                bool fTrackInWallet = false;
                {
                    LOCK(pwalletMain->cs_wallet);
                    if (pwalletMain->HaveKey(*ownerKeyID) || pwalletMain->HaveKey(*voteKeyID)) {
                        fTrackInWallet = true;
                    } else {
                        auto itCol = pwalletMain->mapWallet.find(colOut.hash);
                        if (itCol != pwalletMain->mapWallet.end() && colOut.n < itCol->second.vout.size() &&
                            pwalletMain->IsMine(itCol->second.vout[colOut.n]) != ISMINE_NO) {
                            fTrackInWallet = true;
                        }
                    }
                }
                if (fTrackInWallet) {
                    metaRec.collateralOutpoint = colOut;
                    metaRec.strService = addr.ToString();
                    metaRec.strOperatorBlsPubKey = HexStr(opPubKey.begin(), opPubKey.end());
                    if (blsPoP.IsValid()) {
                        metaRec.strOperatorBlsPoP = HexStr(blsPoP.begin(), blsPoP.end());
                    }
                    metaRec.proTxHash = txHash;
                    metaRec.nOperatorRewardBps = (uint16_t)opReward;
                    metaRec.strPayoutAddress = EncodeDestination(payoutDest);
                    metaRec.nCreateTime = GetTime();
                    pwalletMain->AddOrUpdateMasternodeMeta(metaRec);
                }
            }
        }
        return txHash.ToString();
    }

    if (cmd == "update_service") {
        if (request.params.size() < 4) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "protx update_service requires <proTxHash> <ip:port> <opBlsSecret> (<opPayoutAddr>)");
        }
        uint256 proTxHash = ParseHashV(request.params[1], "proTxHash");
        const dip3::CDeterministicMN* pmn = mnList.GetMN(proTxHash);
        if (!pmn) throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "ProTx not found");

        CService addr;
        if (!Lookup(request.params[2].get_str().c_str(), addr, Params().GetDefaultPort(), false) || !addr.IsValid() || addr.GetPort() == 0) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid ipAndPort");
        }

        std::vector<unsigned char> vchOpSk = ParseHexV(request.params[3], "operatorSecretKey");
        CBLSSecretKey opSk;
        ScopedBlsSecretReset opSkGuard(opSk);
        const bool fOpSkOk = opSk.SetBuf(vchOpSk.data(), vchOpSk.size()) && opSk.IsValid();
        if (!vchOpSk.empty()) {
            memory_cleanse(vchOpSk.data(), vchOpSk.size());
        }
        if (!fOpSkOk) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid 32-byte BLS operatorSecretKey");
        }

        CScript opPayout = pmn->state.scriptOperatorPayout;
        if (request.params.size() > 4 && !request.params[4].get_str().empty()) {
            CTxDestination dest = DecodeDestination(request.params[4].get_str());
            if (!IsValidDestination(dest)) throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid operatorPayoutAddress");
            opPayout = GetScriptForDestination(dest);
        }

        uint256 txHash = SendProUpServTx(pmn->collateralOutpoint, proTxHash, addr, opPayout, opSk);
        return txHash.ToString();
    }

    if (cmd == "update_registrar") {
        if (request.params.size() < 5) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "protx update_registrar requires <proTxHash> <opBlsPub> <voteAddr> <payoutAddr>");
        }
        if (!pwalletMain) throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not available");
        EnsureWalletIsUnlocked();

        uint256 proTxHash = ParseHashV(request.params[1], "proTxHash");
        const dip3::CDeterministicMN* pmn = mnList.GetMN(proTxHash);
        if (!pmn) throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "ProTx not found");

        CKey ownerKey;
        if (!pwalletMain->GetKey(pmn->state.pubKeyOwner.GetID(), ownerKey)) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Owner private key not found in wallet");
        }

        std::vector<unsigned char> vchOpPub = ParseHexV(request.params[2], "operatorPubKey");
        CBLSPubKey opPubKey;
        if (!opPubKey.SetBuf(vchOpPub.data(), vchOpPub.size()) || !opPubKey.IsValid()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid 48-byte BLS operatorPubKey");
        }

        CTxDestination voteDest = DecodeDestination(request.params[3].get_str());
        const CKeyID* voteKeyID = boost::get<CKeyID>(&voteDest);
        if (!voteKeyID) throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "votingAddress must be P2PKH");

        CTxDestination payoutDest = DecodeDestination(request.params[4].get_str());
        if (!IsValidDestination(payoutDest)) throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid payoutAddress");

        CBLSSignature blsPoP;
        if (request.params.size() > 5 && !request.params[5].get_str().empty()) {
            std::vector<unsigned char> vchPoP = ParseHexV(request.params[5], "operatorBlsPoP");
            if (vchPoP.size() != 96 || !blsPoP.SetBuf(vchPoP.data(), vchPoP.size()) || !blsPoP.VerifyPoP(opPubKey)) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid 96-byte BLS operatorBlsPoP for operatorPubKey");
            }
        } else {
            TryResolveLocalOperatorPoP(&pmn->collateralOutpoint, opPubKey, blsPoP);
        }
        if (!blsPoP.IsValid() || !blsPoP.VerifyPoP(opPubKey)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "KTDIP3 ProUpRegTx v2 requires <operatorBlsPoP> (5th param) or local operator secret key");
        }

        dip3::CProUpRegTx ptx;
        ptx.nVersion = 2;
        ptx.proTxHash = proTxHash;
        ptx.blsPubKeyOperator = opPubKey;
        ptx.blsPoP = blsPoP;
        ptx.keyIDVoting = *voteKeyID;
        ptx.scriptPayout = GetScriptForDestination(payoutDest);
        ptx.vchSig.resize(72, 0);

        CScript dummyScript = dip3::BuildProTxScript(dip3::PROTX_UPREG, ptx);
        uint256 txHash = CreateAndSendProTx(dummyScript, [&](const uint256& inputsHash) {
            ptx.inputsHash = inputsHash;
            ptx.vchSig.clear();
            if (!ownerKey.Sign(ptx.GetSignHash(), ptx.vchSig)) {
                throw JSONRPCError(RPC_WALLET_ERROR, "Failed to sign ProUpRegTx");
            }
            return dip3::BuildProTxScript(dip3::PROTX_UPREG, ptx);
        });
        return txHash.ToString();
    }

    if (cmd == "register_shared") {
        if (request.params.size() < 10) {
            throw JSONRPCError(RPC_INVALID_PARAMETER,
                               "protx register_shared requires <colHash> <colIdx> <ip:port> <ownerPubKeyOrTaproot> <opBlsPub> <voteAddr> <opRewardBps> <payees_json> <auth_json> (<opBlsPoP>)");
        }
        if (!pwalletMain) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not available");
        }

        const uint256 colHash = ParseHashV(request.params[1], "collateralHash");
        const int colIdx = ParseProTxIntArg(request.params[2], "collateralIndex");
        if (colIdx < 0) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid collateralIndex");
        }
        const COutPoint colOut(colHash, static_cast<uint32_t>(colIdx));

        CService addr;
        if (!Lookup(request.params[3].get_str().c_str(), addr, Params().GetDefaultPort(), false) || !addr.IsValid() || addr.GetPort() == 0) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid ipAndPort");
        }

        if (!request.params[4].isStr() || request.params[4].get_str().empty()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "ownerPubKeyOrTaproot must be a non-empty string");
        }
        const CPubKey ownerPubKey = ParseSharedOwnerPubKey(request.params[4].get_str());

        const std::vector<unsigned char> vchOpPub = ParseHexV(request.params[5], "operatorPubKey");
        CBLSPubKey opPubKey;
        if (!opPubKey.SetBuf(vchOpPub.data(), vchOpPub.size()) || !opPubKey.IsValid()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid 48-byte BLS operatorPubKey");
        }

        const CTxDestination voteDest = DecodeDestination(request.params[6].get_str());
        const CKeyID* voteKeyID = boost::get<CKeyID>(&voteDest);
        if (!voteKeyID) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "votingAddress must be a P2PKH address");
        }

        const int opReward = ParseProTxIntArg(request.params[7], "operatorReward");
        if (opReward < 0 || opReward > 10000) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "operatorReward must be 0..10000 (bps)");
        }

        const std::vector<dip3::CMasternodePayeeShare> vPayees = ParseProTxPayeesJSON(request.params[8]);

        CBLSSignature blsPoP;
        if (request.params.size() > 10 && !request.params[10].isNull() &&
            !(request.params[10].isStr() && request.params[10].get_str().empty())) {
            const std::vector<unsigned char> vchPoP = ParseHexV(request.params[10], "operatorBlsPoP");
            if (vchPoP.size() != 96 || !blsPoP.SetBuf(vchPoP.data(), vchPoP.size()) || !blsPoP.VerifyPoP(opPubKey)) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid 96-byte BLS operatorBlsPoP for operatorPubKey");
            }
        } else {
            TryResolveLocalOperatorPoP(&colOut, opPubKey, blsPoP);
        }
        if (!blsPoP.IsValid() || !blsPoP.VerifyPoP(opPubKey)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "KTDIP3 ProRegTx v3 requires <operatorBlsPoP> (10th param) or local operator secret key");
        }

        dip3::CProRegTx ptx;
        ptx.nVersion = 3;
        ptx.collateralOutpoint = colOut;
        ptx.addr = addr;
        ptx.pubKeyOwner = ownerPubKey;
        ptx.blsPubKeyOperator = opPubKey;
        ptx.blsPoP = blsPoP;
        ptx.keyIDVoting = *voteKeyID;
        ptx.nOperatorReward = static_cast<uint16_t>(opReward);
        ptx.vPayees = vPayees;
        ptx.scriptPayout = vPayees[0].scriptPubKey;

        const UniValue result = ExecuteSharedProTxAuth(dip3::PROTX_REG, "proreg", ptx, ownerPubKey, request.params[9], &colOut);
        if (result.isStr()) {
            const uint256 txHash = uint256S(result.get_str());
            CMasternodeWalletRecord metaRec;
            if (pwalletMain->GetMasternodeMeta(colOut, metaRec)) {
                pwalletMain->UpdateMasternodeProTxHash(colOut, txHash, addr.ToString(), HexStr(opPubKey.begin(), opPubKey.end()));
            } else {
                bool fTrackInWallet = false;
                {
                    LOCK(pwalletMain->cs_wallet);
                    if (pwalletMain->HaveKey(ownerPubKey.GetID()) || pwalletMain->HaveKey(*voteKeyID)) {
                        fTrackInWallet = true;
                    } else {
                        auto itCol = pwalletMain->mapWallet.find(colOut.hash);
                        if (itCol != pwalletMain->mapWallet.end() && colOut.n < itCol->second.vout.size() &&
                            pwalletMain->IsMine(itCol->second.vout[colOut.n]) != ISMINE_NO) {
                            fTrackInWallet = true;
                        }
                    }
                }
                if (fTrackInWallet) {
                    metaRec.collateralOutpoint = colOut;
                    metaRec.strService = addr.ToString();
                    metaRec.strOperatorBlsPubKey = HexStr(opPubKey.begin(), opPubKey.end());
                    metaRec.strOperatorBlsPoP = HexStr(blsPoP.begin(), blsPoP.end());
                    metaRec.proTxHash = txHash;
                    metaRec.nOperatorRewardBps = static_cast<uint16_t>(opReward);
                    CTxDestination firstDest;
                    if (ExtractDestination(vPayees[0].scriptPubKey, firstDest)) {
                        metaRec.strPayoutAddress = EncodeDestination(firstDest);
                    }
                    metaRec.nCreateTime = GetTime();
                    pwalletMain->AddOrUpdateMasternodeMeta(metaRec);
                }
            }
        }
        return result;
    }

    if (cmd == "update_registrar_shared") {
        if (request.params.size() < 5) {
            throw JSONRPCError(RPC_INVALID_PARAMETER,
                               "protx update_registrar_shared requires <proTxHash> <opBlsPub> <voteAddr> <auth_json> (<opBlsPoP>)");
        }
        if (!pwalletMain) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not available");
        }

        const uint256 proTxHash = ParseHashV(request.params[1], "proTxHash");
        const dip3::CDeterministicMN* pmn = mnList.GetMN(proTxHash);
        if (!pmn) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "ProTx not found");
        }
        if (!pmn->state.IsSharedOrTaproot()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Target masternode is not a KTIP-0013 shared/Taproot masternode; use 'protx update_registrar'");
        }

        const std::vector<unsigned char> vchOpPub = ParseHexV(request.params[2], "operatorPubKey");
        CBLSPubKey opPubKey;
        if (!opPubKey.SetBuf(vchOpPub.data(), vchOpPub.size()) || !opPubKey.IsValid()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid 48-byte BLS operatorPubKey");
        }

        const CTxDestination voteDest = DecodeDestination(request.params[3].get_str());
        const CKeyID* voteKeyID = boost::get<CKeyID>(&voteDest);
        if (!voteKeyID) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "votingAddress must be P2PKH");
        }

        CBLSSignature blsPoP;
        if (request.params.size() > 5 && !request.params[5].isNull() &&
            !(request.params[5].isStr() && request.params[5].get_str().empty())) {
            const std::vector<unsigned char> vchPoP = ParseHexV(request.params[5], "operatorBlsPoP");
            if (vchPoP.size() != 96 || !blsPoP.SetBuf(vchPoP.data(), vchPoP.size()) || !blsPoP.VerifyPoP(opPubKey)) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid 96-byte BLS operatorBlsPoP for operatorPubKey");
            }
        } else {
            TryResolveLocalOperatorPoP(&pmn->collateralOutpoint, opPubKey, blsPoP);
        }
        if (!blsPoP.IsValid() || !blsPoP.VerifyPoP(opPubKey)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "KTDIP3 ProUpRegTx v3 requires <operatorBlsPoP> (5th param) or local operator secret key");
        }

        dip3::CProUpRegTx ptx;
        ptx.nVersion = 3;
        ptx.proTxHash = proTxHash;
        ptx.blsPubKeyOperator = opPubKey;
        ptx.blsPoP = blsPoP;
        ptx.keyIDVoting = *voteKeyID;

        return ExecuteSharedProTxAuth(dip3::PROTX_UPREG, "proupreg", ptx, pmn->state.pubKeyOwner, request.params[4], &pmn->collateralOutpoint);
    }

    if (cmd == "revoke") {
        if (request.params.size() < 3) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "protx revoke requires <proTxHash> <opBlsSecret> (<reason>)");
        }
        uint256 proTxHash = ParseHashV(request.params[1], "proTxHash");
        std::vector<unsigned char> vchOpSk = ParseHexV(request.params[2], "operatorSecretKey");
        CBLSSecretKey opSk;
        const bool fRevSkOk = opSk.SetBuf(vchOpSk.data(), vchOpSk.size()) && opSk.IsValid();
        if (!vchOpSk.empty()) {
            memory_cleanse(vchOpSk.data(), vchOpSk.size());
        }
        if (!fRevSkOk) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid 32-byte BLS operatorSecretKey");
        }
        int reason = (request.params.size() > 3) ? ParseProTxIntArg(request.params[3], "reason") : 1;
        if (reason <= 0 || reason > 65535) throw JSONRPCError(RPC_INVALID_PARAMETER, "reason must be 1..65535");

        dip3::CProUpRevTx ptx;
        ptx.nVersion = 1;
        ptx.proTxHash = proTxHash;
        ptx.nReason = (uint16_t)reason;
        const std::string& revDst = GetBLSDomainTag(BLSDomain::PROTX_UPREV);
        CScript dummyScript = dip3::BuildProTxScript(dip3::PROTX_UPREV, ptx);
        uint256 txHash = CreateAndSendProTx(dummyScript, [&](const uint256& inputsHash) {
            ptx.inputsHash = inputsHash;
            if (!ptx.blsSig.Sign(opSk, ptx.GetSignHash(), revDst)) {
                throw JSONRPCError(RPC_WALLET_ERROR, "Failed to BLS-sign ProUpRevTx");
            }
            return dip3::BuildProTxScript(dip3::PROTX_UPREV, ptx);
        });
        opSk.Reset();
        return txHash.ToString();
    }

    if (cmd == "wallet_list") {
        if (!pwalletMain) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not available");
        }

        std::set<COutPoint> setMempoolPending;
        {
            LOCK(mempool.cs);
            for (const auto& entry : mempool.mapTx) {
                std::vector<unsigned char> vchPayload;
                bool fMalformed = false;
                if (dip3::ExtractProTxPayload(entry.GetTx(), vchPayload, fMalformed) == dip3::PROTX_REG && !fMalformed) {
                    try {
                        CDataStream ds(vchPayload, SER_NETWORK, PROTOCOL_VERSION);
                        dip3::CProRegTx pendingPtx;
                        ds >> pendingPtx;
                        setMempoolPending.insert(pendingPtx.collateralOutpoint);
                    } catch (...) {
                    }
                }
            }
        }

        LOCK2(cs_main, pwalletMain->cs_wallet);
        std::map<COutPoint, CMasternodeWalletRecord> mapMeta;
        std::vector<COutPoint> orderedOutpoints;
        std::set<COutPoint> seenOutpoints;
        for (const CMasternodeWalletRecord& rec : pwalletMain->GetAllMasternodeMeta()) {
            mapMeta[rec.collateralOutpoint] = rec;
            if (seenOutpoints.insert(rec.collateralOutpoint).second) {
                orderedOutpoints.push_back(rec.collateralOutpoint);
            }
        }
        for (const auto& kv : mnList.mapMNs) {
            const dip3::CDeterministicMN& dmn = kv.second;
            if (seenOutpoints.count(dmn.collateralOutpoint)) {
                continue;
            }
            bool fOwned = pwalletMain->HaveKey(dmn.state.pubKeyOwner.GetID()) || pwalletMain->HaveKey(dmn.state.keyIDVoting);
            if (!fOwned) {
                auto itCol = pwalletMain->mapWallet.find(dmn.collateralOutpoint.hash);
                if (itCol != pwalletMain->mapWallet.end() && dmn.collateralOutpoint.n < itCol->second.vout.size() &&
                    pwalletMain->IsMine(itCol->second.vout[dmn.collateralOutpoint.n]) != ISMINE_NO) {
                    fOwned = true;
                }
            }
            if (fOwned && seenOutpoints.insert(dmn.collateralOutpoint).second) {
                orderedOutpoints.push_back(dmn.collateralOutpoint);
            }
        }

        UniValue arr(UniValue::VARR);
        for (const COutPoint& colOut : orderedOutpoints) {
            const CMasternodeWalletRecord rec = mapMeta.count(colOut) ? mapMeta.at(colOut) : CMasternodeWalletRecord();
            const dip3::CDeterministicMN* dmn = mnList.GetMNByCollateral(colOut);

            int nConfirmations = 0;
            auto itWtx = pwalletMain->mapWallet.find(colOut.hash);
            if (itWtx != pwalletMain->mapWallet.end() && colOut.n < itWtx->second.vout.size()) {
                nConfirmations = itWtx->second.GetDepthInMainChain();
            } else if (pcoinsTip) {
                Coin coin;
                if (pcoinsTip->GetCoin(colOut, coin) && !coin.IsSpent() && coin.nHeight > 0 && chainActive.Height() >= (int)coin.nHeight) {
                    nConfirmations = chainActive.Height() - (int)coin.nHeight + 1;
                }
            }

            std::string strStatus;
            if (dmn) {
                if (dmn->state.nRevocationReason > 0) {
                    strStatus = "REVOKED";
                } else if (dmn->state.nPoSeBanHeight >= 0) {
                    strStatus = "POSE_BANNED";
                } else {
                    strStatus = "ENABLED";
                }
            } else if (setMempoolPending.count(colOut)) {
                strStatus = "PENDING_MEMPOOL";
            } else if (nConfirmations >= MASTERNODE_MIN_CONFIRMATIONS) {
                strStatus = "READY_FOR_PROTX";
            } else {
                strStatus = "DRAFT_PENDING_CONFS";
            }

            std::string strPayout = rec.strPayoutAddress;
            if (dmn) {
                CTxDestination payoutDest;
                if (ExtractDestination(dmn->state.scriptPayout, payoutDest)) {
                    strPayout = EncodeDestination(payoutDest);
                }
            }

            UniValue obj(UniValue::VOBJ);
            obj.push_back(Pair("alias", rec.strAlias));
            obj.push_back(Pair("collateralHash", colOut.hash.ToString()));
            obj.push_back(Pair("collateralIndex", (int)colOut.n));
            obj.push_back(Pair("collateralOutpoint", strprintf("%s:%u", colOut.hash.ToString(), colOut.n)));
            obj.push_back(Pair("service", dmn ? dmn->state.addr.ToString() : rec.strService));
            obj.push_back(Pair("operatorBlsPubKey", dmn ? HexStr(dmn->state.blsPubKeyOperator.begin(), dmn->state.blsPubKeyOperator.end()) : rec.strOperatorBlsPubKey));
            obj.push_back(Pair("hasLocalOperatorKey", pwalletMain->HasMasternodeOperatorKey(colOut)));
            obj.push_back(Pair("proTxHash", dmn ? dmn->proTxHash.ToString() : (rec.proTxHash.IsNull() ? "" : rec.proTxHash.ToString())));
            obj.push_back(Pair("onChain", dmn != nullptr));
            obj.push_back(Pair("status", strStatus));
            obj.push_back(Pair("confirmations", nConfirmations));
            obj.push_back(Pair("registeredHeight", dmn ? dmn->state.nRegisteredHeight : -1));
            obj.push_back(Pair("lastPaidHeight", dmn ? dmn->state.nLastPaidHeight : 0));
            obj.push_back(Pair("posePenalty", dmn ? dmn->state.nPoSePenalty : 0));
            obj.push_back(Pair("poseBanHeight", dmn ? dmn->state.nPoSeBanHeight : -1));
            obj.push_back(Pair("payoutAddress", strPayout));
            obj.push_back(Pair("operatorReward", dmn ? (int)dmn->state.nOperatorReward : (int)rec.nOperatorRewardBps));
            arr.push_back(obj);
        }
        return arr;
    }

    auto ResolveTargetOutpoint = [&](const std::string& target, COutPoint& colOutRet, uint256& proTxHashRet) -> bool {
        size_t colonPos = target.rfind(':');
        if (colonPos != std::string::npos) {
            std::string hashPart = target.substr(0, colonPos);
            std::string idxPart = target.substr(colonPos + 1);
            int64_t voutIdx64 = -1;
            if (IsHex(hashPart) && hashPart.size() == 64 &&
                ParseInt64(idxPart, &voutIdx64) && voutIdx64 >= 0 && voutIdx64 <= 0xffffffffLL) {
                colOutRet = COutPoint(uint256S(hashPart), static_cast<uint32_t>(voutIdx64));
                const dip3::CDeterministicMN* dmn = mnList.GetMNByCollateral(colOutRet);
                if (dmn) {
                    proTxHashRet = dmn->proTxHash;
                } else {
                    CMasternodeWalletRecord tmp;
                    if (pwalletMain->GetMasternodeMeta(colOutRet, tmp)) {
                        proTxHashRet = tmp.proTxHash;
                    }
                }
                return true;
            }
        }
        if (IsHex(target) && target.size() == 64) {
            uint256 h = uint256S(target);
            const dip3::CDeterministicMN* dmn = mnList.GetMN(h);
            if (dmn) {
                colOutRet = dmn->collateralOutpoint;
                proTxHashRet = dmn->proTxHash;
                return true;
            }
            CMasternodeWalletRecord rec;
            if (pwalletMain->GetMasternodeMetaByProTxHash(h, rec)) {
                colOutRet = rec.collateralOutpoint;
                proTxHashRet = rec.proTxHash;
                return true;
            }
        }
        CMasternodeWalletRecord byAlias;
        if (pwalletMain->GetMasternodeMetaByAlias(target, byAlias)) {
            colOutRet = byAlias.collateralOutpoint;
            const dip3::CDeterministicMN* dmn = mnList.GetMNByCollateral(colOutRet);
            proTxHashRet = dmn ? dmn->proTxHash : byAlias.proTxHash;
            return true;
        }
        return false;
    };

    if (cmd == "set_alias") {
        if (request.params.size() < 3) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "protx set_alias requires <outpoint_or_protxhash> <alias>");
        }
        if (!pwalletMain) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not available");
        }
        const std::string target = request.params[1].get_str();
        const std::string newAlias = request.params[2].get_str();
        COutPoint colOut;
        uint256 proTxHash;
        if (!ResolveTargetOutpoint(target, colOut, proTxHash)) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Masternode outpoint or proTxHash not found");
        }
        std::string strErr;
        if (!pwalletMain->SetMasternodeAlias(colOut, newAlias, strErr, proTxHash)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strErr);
        }
        UniValue ret(UniValue::VOBJ);
        ret.push_back(Pair("collateralOutpoint", strprintf("%s:%u", colOut.hash.ToString(), colOut.n)));
        ret.push_back(Pair("proTxHash", proTxHash.IsNull() ? "" : proTxHash.ToString()));
        ret.push_back(Pair("alias", newAlias));
        return ret;
    }

    if (cmd == "remove_meta") {
        if (request.params.size() < 2) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "protx remove_meta requires <outpoint_or_protxhash_or_alias> (unlock_collateral)");
        }
        if (!pwalletMain) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not available");
        }
        const std::string target = request.params[1].get_str();
        bool fUnlock = false;
        if (request.params.size() > 2 && !request.params[2].isNull()) {
            if (request.params[2].isBool()) {
                fUnlock = request.params[2].get_bool();
            } else if (request.params[2].isStr()) {
                const std::string& s = request.params[2].get_str();
                fUnlock = (s == "true" || s == "1");
            }
        }
        COutPoint colOut;
        uint256 proTxHash;
        if (!ResolveTargetOutpoint(target, colOut, proTxHash)) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Masternode metadata entry not found");
        }
        bool fPendingInMempool = false;
        {
            LOCK(mempool.cs);
            for (const auto& entry : mempool.mapTx) {
                std::vector<unsigned char> vchPayload;
                bool fMalformed = false;
                if (dip3::ExtractProTxPayload(entry.GetTx(), vchPayload, fMalformed) == dip3::PROTX_REG && !fMalformed) {
                    try {
                        CDataStream ds(vchPayload, SER_NETWORK, PROTOCOL_VERSION);
                        dip3::CProRegTx pendingPtx;
                        ds >> pendingPtx;
                        if (pendingPtx.collateralOutpoint == colOut) {
                            fPendingInMempool = true;
                            break;
                        }
                    } catch (...) {
                    }
                }
            }
        }
        const bool removed = pwalletMain->RemoveMasternodeMeta(colOut);
        bool unlocked = false;
        if (fUnlock && mnList.GetMNByCollateral(colOut) == nullptr && !fPendingInMempool) {
            LOCK(pwalletMain->cs_wallet);
            if (pwalletMain->IsLockedCoin(colOut.hash, colOut.n)) {
                pwalletMain->UnlockCoin(colOut);
                unlocked = true;
            }
        }
        UniValue ret(UniValue::VOBJ);
        ret.push_back(Pair("removed", removed));
        ret.push_back(Pair("collateralOutpoint", strprintf("%s:%u", colOut.hash.ToString(), colOut.n)));
        ret.push_back(Pair("unlocked", unlocked));
        ret.push_back(Pair("pendingInMempool", fPendingInMempool));
        return ret;
    }
#endif // ENABLE_WALLET

    throw JSONRPCError(RPC_INVALID_PARAMETER, "Unknown protx command");
}
