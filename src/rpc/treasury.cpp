// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "activemasternodeman.h"
#include "adam.h"
#include "amount.h"
#include "base58.h"
#include "chainparams.h"
#include "coins.h"
#include "consensus/tx_verify.h"
#include "consensus/validation.h"
#include "core_io.h"
#include "crypto/bls.h"
#include "evo/deterministicmns.h"
#include "evo/rewardledger.h"
#include "key.h"
#include "llmq.h"
#include "main.h"
#include "miner.h"
#include "policy/policy.h"
#include "primitives/transaction.h"
#include "rpc/protocol.h"
#include "rpc/server.h"
#include "script/interpreter.h"
#include "script/sign.h"
#include "script/standard.h"
#include "streams.h"
#include "sync.h"
#include "tinyformat.h"
#include "txmempool.h"
#include "utilmoneystr.h"
#include "utilstrencodings.h"
#include "validation_treasury.h"
#include "version.h"

#ifdef ENABLE_WALLET
#include "wallet/wallet.h"
#endif

#include <univalue.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <limits>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

static constexpr size_t MAX_COMBINED_SHARES = 64;
static constexpr size_t MAX_SHARE_SIG_BYTES = 512;

bool IsOptionalNullArg(const UniValue& val)
{
    if (val.isNull()) {
        return true;
    }
    if (val.isStr()) {
        std::string s = val.get_str();
        std::transform(s.begin(), s.end(), s.begin(), [](unsigned char ch) {
            return static_cast<char>(std::tolower(ch));
        });
        return s.empty() || s == "null";
    }
    return false;
}

int64_t ParseInt64Arg(const UniValue& val, const std::string& name)
{
    if (val.isNum()) {
        return val.get_int64();
    }
    if (val.isStr()) {
        int64_t parsed = 0;
        if (!ParseInt64(val.get_str(), &parsed)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Invalid integer %s: %s", name, val.get_str()));
        }
        return parsed;
    }
    throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Invalid integer %s", name));
}

UniValue ParseJsonArg(const UniValue& val, const std::string& name, bool requireArray)
{
    UniValue parsed;
    if (val.isArray() || val.isObject()) {
        parsed = val;
    } else if (val.isStr()) {
        if (!parsed.read(val.get_str())) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Invalid JSON for %s", name));
        }
    } else {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("%s must be JSON text or array", name));
    }

    if (requireArray && !parsed.isArray()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("%s must be a JSON array", name));
    }
    return parsed;
}

uint256 ParseUint256HexArg(const UniValue& val, const std::string& name)
{
    if (!val.isStr()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("%s must be a 64-char hex string", name));
    }
    const std::string& s = val.get_str();
    if (s.size() != 64 || !IsHex(s)) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("%s must be a 64-char hex txid", name));
    }
    uint256 out;
    out.SetHex(s);
    return out;
}

CWallet* GetSigningWalletPtr()
{
#ifdef ENABLE_WALLET
    return pwalletMain;
#else
    return nullptr;
#endif
}

struct QuorumSpendContext {
    int nCurrentHeight{0};
    int nSpendHeight{0};
    const CBlockIndex* pindexPrev{nullptr};
    llmq::CQuorum quorum;
    size_t threshold{0};
    int nEpochInterval{1};
    int nBlocksUntilRotation{1};
    bool fGovernanceActive{false};
};

QuorumSpendContext ResolveQuorumSpendContext(const UniValue* pHeightArg)
{
    AssertLockHeld(cs_main);

    QuorumSpendContext ctx;
    ctx.nCurrentHeight = chainActive.Height();
    if (ctx.nCurrentHeight < 0) {
        throw JSONRPCError(RPC_IN_WARMUP, "Chain is not initialized");
    }

    ctx.nSpendHeight = ctx.nCurrentHeight + 1;
    if (pHeightArg && !IsOptionalNullArg(*pHeightArg)) {
        const int64_t parsed = ParseInt64Arg(*pHeightArg, "height");
        if (parsed < 0 || parsed > ctx.nCurrentHeight + 1) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Block height out of range");
        }
        ctx.nSpendHeight = static_cast<int>(parsed);
    }

    ctx.pindexPrev = (ctx.nSpendHeight > 0 && ctx.nSpendHeight - 1 <= ctx.nCurrentHeight)
        ? chainActive[ctx.nSpendHeight - 1]
        : chainActive.Tip();

    const Consensus::Params& consensus = Params().GetConsensus();
    ctx.fGovernanceActive = (consensus.nTreasuryGovernanceStartHeight >= 0 &&
                             ctx.nSpendHeight >= consensus.nTreasuryGovernanceStartHeight);

    const int nModelDHeight = consensus.vUpgrades[Consensus::UPGRADE_MODELD].nActivationHeight;
    if (ctx.nSpendHeight >= nModelDHeight) {
        ctx.nEpochInterval = (Params().NetworkID() == CBaseChainParams::MAIN) ? 100 : 10;
        const int nNextRotationHeight = ((ctx.nSpendHeight / ctx.nEpochInterval) + 1) * ctx.nEpochInterval;
        ctx.nBlocksUntilRotation = std::max(0, nNextRotationHeight - ctx.nSpendHeight);
    } else {
        ctx.nEpochInterval = 1;
        ctx.nBlocksUntilRotation = std::max(1, nModelDHeight - ctx.nSpendHeight);
    }

    const CCoinsViewCache* pQuorumView = (ctx.pindexPrev == chainActive.Tip() && pcoinsTip &&
                                          ctx.pindexPrev && pcoinsTip->GetBestBlock() == ctx.pindexPrev->GetBlockHash())
        ? pcoinsTip
        : nullptr;
    ctx.quorum = llmq::GetActiveQuorum(ctx.nSpendHeight, ctx.pindexPrev, pQuorumView);
    ctx.threshold = llmq::GetQuorumThreshold(ctx.quorum.members.size());
    return ctx;
}

struct LocalQuorumSignerInfo {
    size_t memberIdx{0};
    llmq::CQuorumMember member;
    CKey ecdsaKey;
    CBLSSecretKey blsKey;
    bool fOperatorBlsOnly{false};

    ~LocalQuorumSignerInfo()
    {
        blsKey.Reset();
        ecdsaKey = CKey();
    }
};

std::vector<LocalQuorumSignerInfo> ResolveLocalQuorumSigners(const QuorumSpendContext& ctx)
{
    std::vector<LocalQuorumSignerInfo> out;
    CWallet* pSigningWallet = GetSigningWalletPtr();
    for (size_t i = 0; i < ctx.quorum.members.size(); ++i) {
        LocalQuorumSignerInfo info;
        info.memberIdx = i;
        info.member = ctx.quorum.members[i];
        if (ResolveLocalSigningKey(info.member.pubKeyMasternode, pSigningWallet, ctx.nSpendHeight,
                                   info.ecdsaKey, info.blsKey, info.fOperatorBlsOnly, ctx.pindexPrev) &&
            info.blsKey.IsValid()) {
            out.push_back(std::move(info));
        }
    }
    return out;
}

CScript GetDeveloperFundCanonicalScript()
{
    return GetScriptForDestination(DecodeDestination(Params().DeveloperFundAddress()));
}

CPubKey GetValidatedTreasuryPubKey()
{
    CPubKey treasuryKey(ParseHex(Params().GetConsensus().strTreasuryPubKey));
    if (!treasuryKey.IsValid()) {
        throw JSONRPCError(RPC_INTERNAL_ERROR, "Consensus strTreasuryPubKey is invalid");
    }
    return treasuryKey;
}

bool TryExtractOpReturnPrintableText(const CScript& script, std::string& textOut)
{
    textOut.clear();
    CScript::const_iterator pc = script.begin();
    opcodetype op;
    std::vector<unsigned char> vch;
    if (!script.GetOp(pc, op) || op != OP_RETURN) {
        return false;
    }
    if (!script.GetOp(pc, op, vch) || op == 0 || op > OP_PUSHDATA4 || vch.empty() || pc != script.end()) {
        return false;
    }
    for (unsigned char ch : vch) {
        if (ch < 0x20 || ch > 0x7e) {
            return false;
        }
    }
    textOut.assign(vch.begin(), vch.end());
    return true;
}

struct TreasuryTxAnalysis {
    CTransaction tx;
    std::vector<Coin> vInputCoins;
    std::vector<bool> vHaveInputCoins;
    std::vector<unsigned int> vDevFundInputs;
    std::vector<std::vector<std::vector<unsigned char>>> vDevFundPushes;
    bool fAllInputsAvailable{true};
    bool fCanonicalTmpReady{false};
    CMutableTransaction txTmp;
    uint256 canonicalSigningHash;
    bool fEcdsaVerified{false};
    std::vector<std::string> vEcdsaErrors;
    bool fHasQuorumSig{false};
    bool fQuorumSigConsistent{true};
    std::vector<unsigned char> vQuorumSigBytes;
    bool fQuorumSigDeserialized{false};
    bool fQuorumSigValid{false};
    llmq::CQuorumSignature qsig;
    CAmount nTotalIn{0};
    CAmount nTreasuryIn{0};
    CAmount nTotalOut{0};
    CAmount nFee{0};
};

TreasuryTxAnalysis AnalyzeTreasuryTransaction(const CTransaction& tx, const QuorumSpendContext& ctx, const CCoinsViewCache& view)
{
    AssertLockHeld(cs_main);

    TreasuryTxAnalysis res;
    res.tx = tx;
    res.txTmp = CMutableTransaction(tx);
    res.nTotalOut = tx.GetValueOut();

    const CScript devFundScript = GetDeveloperFundCanonicalScript();
    const CPubKey treasuryKey = GetValidatedTreasuryPubKey();
    // Must mirror VerifyDeveloperFundInput() which overrides spent scriptPubKey to P2PKH(strTreasuryPubKey).
    const CScript treasuryVerifyScript = GetScriptForDestination(treasuryKey.GetID());

    res.vInputCoins.resize(tx.vin.size());
    res.vHaveInputCoins.resize(tx.vin.size(), false);
    res.vDevFundPushes.resize(tx.vin.size());

    for (unsigned int i = 0; i < tx.vin.size(); ++i) {
        const Coin& coin = view.AccessCoin(tx.vin[i].prevout);
        if (coin.IsSpent()) {
            res.fAllInputsAvailable = false;
            res.vEcdsaErrors.push_back(strprintf("input[%u] UTXO missing or already spent (%s:%u)",
                                                 i, tx.vin[i].prevout.hash.ToString(), tx.vin[i].prevout.n));
            continue;
        }
        res.vInputCoins[i] = coin;
        res.vHaveInputCoins[i] = true;
        res.nTotalIn += coin.out.nValue;

        if (coin.out.scriptPubKey == devFundScript) {
            res.vDevFundInputs.push_back(i);
            res.nTreasuryIn += coin.out.nValue;
        }
    }

    if (res.vDevFundInputs.empty()) {
        if (res.fAllInputsAvailable) {
            res.vEcdsaErrors.push_back("Transaction does not spend any DeveloperFundAddress UTXO");
        }
        return res;
    }

    bool fAllParseForCanonical = true;
    bool fAllEcdsa = res.fAllInputsAvailable;
    bool fAllHaveThreePushes = true;
    PrecomputedTransactionData precom(res.tx);

    for (unsigned int idx : res.vDevFundInputs) {
        std::vector<std::vector<unsigned char>>& vPushes = res.vDevFundPushes[idx];
        if (!ParseStrictDevFundScriptSig(tx.vin[idx].scriptSig, vPushes)) {
            res.vEcdsaErrors.push_back(strprintf("input[%u]: non-minimal or malformed scriptSig", idx));
            fAllParseForCanonical = false;
            fAllEcdsa = false;
            fAllHaveThreePushes = false;
            continue;
        }
        if (vPushes.empty()) {
            res.vEcdsaErrors.push_back(strprintf("input[%u]: unsigned (missing treasury ECDSA signature)", idx));
            fAllParseForCanonical = false;
            fAllEcdsa = false;
            fAllHaveThreePushes = false;
            continue;
        }
        if (vPushes.size() != 2 && vPushes.size() != 3) {
            res.vEcdsaErrors.push_back(strprintf("input[%u]: unexpected scriptSig push count (%u, expected 2 or 3)",
                                                 idx, static_cast<unsigned>(vPushes.size())));
            fAllParseForCanonical = false;
            fAllEcdsa = false;
            fAllHaveThreePushes = false;
            continue;
        }

        if (vPushes.size() == 3) {
            res.txTmp.vin[idx].scriptSig = (CScript() << vPushes[0] << vPushes[1]);
            if (res.vQuorumSigBytes.empty()) {
                res.vQuorumSigBytes = vPushes[2];
            } else if (res.vQuorumSigBytes != vPushes[2]) {
                res.fQuorumSigConsistent = false;
            }
        } else {
            fAllHaveThreePushes = false;
        }

        if (!res.vHaveInputCoins[idx]) {
            fAllEcdsa = false;
            continue;
        }

        if (!CheckSignatureEncoding(vPushes[0], SCRIPT_VERIFY_DERSIG | SCRIPT_VERIFY_LOW_S | SCRIPT_VERIFY_STRICTENC, nullptr)) {
            res.vEcdsaErrors.push_back(strprintf("input[%u]: non-canonical treasury ECDSA signature encoding", idx));
            fAllEcdsa = false;
            continue;
        }

        const CScript scriptSigOverride = (CScript() << vPushes[0] << vPushes[1]);
        ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
        const TransactionSignatureChecker checker(&res.tx, idx, res.vInputCoins[idx].out.nValue, precom);
        if (!VerifyScript(scriptSigOverride, treasuryVerifyScript, &res.tx.vin[idx].scriptWitness,
                          STANDARD_SCRIPT_VERIFY_FLAGS, checker, &serror)) {
            res.vEcdsaErrors.push_back(strprintf("input[%u]: treasury ECDSA signature failed (%s)",
                                                 idx, ScriptErrorString(serror)));
            fAllEcdsa = false;
        }
    }

    if (fAllParseForCanonical) {
        res.fCanonicalTmpReady = true;
        res.canonicalSigningHash = res.txTmp.GetHash();
    }
    res.fEcdsaVerified = (!res.vDevFundInputs.empty() && fAllParseForCanonical && fAllEcdsa);
    res.fHasQuorumSig = fAllHaveThreePushes && !res.vQuorumSigBytes.empty();

    if (res.fAllInputsAvailable) {
        res.nFee = res.nTotalIn - res.nTotalOut;
    }

    if (res.fHasQuorumSig && res.fQuorumSigConsistent && res.fCanonicalTmpReady) {
        try {
            CDataStream ss(res.vQuorumSigBytes, SER_NETWORK, PROTOCOL_VERSION);
            ss >> res.qsig;
            if (ss.empty() && res.qsig.IsPopulated()) {
                res.fQuorumSigDeserialized = true;
                res.fQuorumSigValid = res.qsig.Verify(res.canonicalSigningHash, ctx.quorum, ctx.pindexPrev,
                                                      BLSDomain::LLMQ_TREASURY, ctx.nSpendHeight);
            }
        } catch (const std::exception&) {
            res.fQuorumSigDeserialized = false;
            res.fQuorumSigValid = false;
        }
    }

    return res;
}

UniValue BuildOutputsJSON(const CTransaction& tx)
{
    const std::string& devAddr = Params().DeveloperFundAddress();
    UniValue outputs(UniValue::VARR);
    for (unsigned int idx = 0; idx < tx.vout.size(); ++idx) {
        const CTxOut& out = tx.vout[idx];
        UniValue o(UniValue::VOBJ);
        o.pushKV("n", static_cast<int>(idx));
        o.pushKV("value", ValueFromAmount(out.nValue));
        UniValue spkJson(UniValue::VOBJ);
        ScriptPubKeyToUniv(out.scriptPubKey, spkJson, true);
        o.pushKV("type", find_value(spkJson, "type"));
        CTxDestination dest;
        if (ExtractDestination(out.scriptPubKey, dest)) {
            const std::string addr = EncodeDestination(dest);
            o.pushKV("address", addr);
            o.pushKV("isChangeToTreasury", UniValue(addr == devAddr));
        } else {
            o.pushKV("isChangeToTreasury", UniValue(false));
        }
        std::string opRetText;
        if (TryExtractOpReturnPrintableText(out.scriptPubKey, opRetText)) {
            o.pushKV("opReturnText", opRetText);
        }
        o.pushKV("scriptPubKey", HexStr(out.scriptPubKey.begin(), out.scriptPubKey.end()));
        outputs.push_back(o);
    }
    return outputs;
}

UniValue BuildAcceptedSignerObj(size_t rank, const llmq::CQuorumMember& member, const std::vector<unsigned char>& blsPkBytes)
{
    UniValue obj(UniValue::VOBJ);
    obj.pushKV("rank", static_cast<int>(rank));
    obj.pushKV("txhash", member.collateralOutpoint.hash.ToString());
    obj.pushKV("outidx", static_cast<uint64_t>(member.collateralOutpoint.n));
    obj.pushKV("pubkey", HexStr(member.pubKeyMasternode));
    if (!blsPkBytes.empty()) {
        obj.pushKV("blsPubKey", HexStr(blsPkBytes.begin(), blsPkBytes.end()));
    }
    return obj;
}

UniValue BuildQuorumSignersArray(const TreasuryTxAnalysis& analysis, const llmq::CQuorum& quorum, size_t& signerCountOut)
{
    signerCountOut = 0;
    UniValue signers(UniValue::VARR);
    if (!analysis.fQuorumSigDeserialized) {
        return signers;
    }
    signerCountOut = analysis.qsig.GetSignerCount();
    for (size_t idx : analysis.qsig.GetSignerIndices(quorum.members.size())) {
        if (idx < quorum.members.size()) {
            const auto& m = quorum.members[idx];
            std::vector<unsigned char> blsPkBytes;
            if (m.blsPubKey.IsValid()) {
                blsPkBytes.assign(m.blsPubKey.begin(), m.blsPubKey.end());
            }
            signers.push_back(BuildAcceptedSignerObj(idx + 1, m, blsPkBytes));
        }
    }
    return signers;
}

UniValue BuildRejectedShareObj(size_t idx, const std::string& txhash, int64_t outidx, const std::string& reason)
{
    UniValue obj(UniValue::VOBJ);
    obj.pushKV("index", static_cast<int>(idx));
    obj.pushKV("txhash", txhash);
    if (outidx >= 0) {
        obj.pushKV("outidx", outidx);
    }
    obj.pushKV("reason", reason);
    return obj;
}

void EnsureValidTreasurySpendInputs(const TreasuryTxAnalysis& analysis)
{
    if (analysis.vDevFundInputs.empty()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER,
                           analysis.vEcdsaErrors.empty() ? "No DeveloperFundAddress inputs found" : analysis.vEcdsaErrors[0]);
    }
    if (!analysis.fAllInputsAvailable) {
        throw JSONRPCError(RPC_TRANSACTION_ERROR, analysis.vEcdsaErrors[0]);
    }
    if (!analysis.fEcdsaVerified || !analysis.fCanonicalTmpReady) {
        throw JSONRPCError(RPC_INVALID_PARAMETER,
                           analysis.vEcdsaErrors.empty()
                               ? "Proposal must have valid treasury ECDSA signatures before LLMQ signing/combining"
                               : analysis.vEcdsaErrors[0]);
    }
}

UniValue TreasuryInfo(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 2) {
        throw std::runtime_error(
            "treasury info ( height )\n"
            "\nReturns Developer Treasury governance parameters, rewarddb accrued balance, active LLMQ quorum, and local signer eligibility.\n"
            "\nArguments:\n"
            "1. height    (numeric, optional) Target spend block height (defaults to currentHeight + 1).\n");
    }

    LOCK(cs_main);
    const UniValue* pHeightArg = (request.params.size() > 1) ? &request.params[1] : nullptr;
    const QuorumSpendContext ctx = ResolveQuorumSpendContext(pHeightArg);
    std::vector<LocalQuorumSignerInfo> localSigners = ResolveLocalQuorumSigners(ctx);

    std::set<size_t> setLocalIdx;
    for (const auto& s : localSigners) {
        setLocalIdx.insert(s.memberIdx);
    }

    CAmount nAccruedBalance = 0;
    if (rewardLedgerManager) {
        rewardledger::CAccruedRewardEntry entry;
        if (rewardLedgerManager->GetEntry(GetDeveloperFundCanonicalScript(), entry)) {
            nAccruedBalance = entry.nBalance;
        }
    }

    UniValue members(UniValue::VARR);
    for (size_t i = 0; i < ctx.quorum.members.size(); ++i) {
        const llmq::CQuorumMember& m = ctx.quorum.members[i];
        UniValue mObj(UniValue::VOBJ);
        mObj.pushKV("rank", static_cast<int>(i + 1));
        mObj.pushKV("txhash", m.collateralOutpoint.hash.ToString());
        mObj.pushKV("outidx", static_cast<uint64_t>(m.collateralOutpoint.n));
        mObj.pushKV("pubkey", HexStr(m.pubKeyMasternode));
        mObj.pushKV("hasOnChainBls", UniValue(m.blsPubKey.IsValid()));
        if (m.blsPubKey.IsValid()) {
            mObj.pushKV("blsPubKey", HexStr(m.blsPubKey.begin(), m.blsPubKey.end()));
        }
        mObj.pushKV("isLocalSigner", UniValue(setLocalIdx.count(i) > 0));
        members.push_back(mObj);
    }

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("chain", Params().NetworkIDString());
    ret.pushKV("developerFundAddress", Params().DeveloperFundAddress());
    ret.pushKV("treasuryPubKey", Params().GetConsensus().strTreasuryPubKey);
    ret.pushKV("treasuryGovernanceStartHeight", Params().GetConsensus().nTreasuryGovernanceStartHeight);
    ret.pushKV("governanceActive", UniValue(ctx.fGovernanceActive));
    ret.pushKV("currentHeight", ctx.nCurrentHeight);
    ret.pushKV("targetSpendHeight", ctx.nSpendHeight);
    ret.pushKV("quorumHeight", ctx.quorum.nHeight);
    ret.pushKV("quorumHash", ctx.quorum.quorumHash.ToString());
    ret.pushKV("quorumSize", static_cast<int>(ctx.quorum.members.size()));
    ret.pushKV("threshold", static_cast<int>(ctx.threshold));
    ret.pushKV("quorumEpochInterval", ctx.nEpochInterval);
    ret.pushKV("blocksUntilNextRotation", ctx.nBlocksUntilRotation);
    ret.pushKV("blsDomainTag", GetBLSDomainTag(BLSDomain::LLMQ_TREASURY));
    ret.pushKV("accruedRewardDbBalance", ValueFromAmount(nAccruedBalance));
    ret.pushKV("localEligibleSignerCount", static_cast<int>(localSigners.size()));
    ret.pushKV("members", members);
    return ret;
}

UniValue TreasurySignProposal(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 2) {
        throw std::runtime_error(
            "treasury signproposal \"rawtx\"\n"
            "\nSign all DeveloperFundAddress inputs of a raw treasury spend transaction with the local wallet's strTreasuryPubKey ECDSA key.\n"
            "This produces the canonical 2-push ECDSA-signed proposal whose canonicalSigningHash is then signed by LLMQ Masternodes.\n"
            "\nArguments:\n"
            "1. \"rawtx\"    (string, required) Hex-encoded raw transaction.\n");
    }

#ifndef ENABLE_WALLET
    throw JSONRPCError(RPC_METHOD_NOT_FOUND, "treasury signproposal requires wallet support");
#else
    EnsureWalletIsUnlocked();

    if (!request.params[1].isStr()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "rawtx must be a hex string");
    }
    CTransaction txDecoded;
    if (!DecodeHexTx(txDecoded, request.params[1].get_str(), true)) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "TX decode failed");
    }

    const CScript devFundScript = GetDeveloperFundCanonicalScript();
    const CPubKey treasuryKey = GetValidatedTreasuryPubKey();
    const CKeyID treasuryKeyID = treasuryKey.GetID();
    const CScript treasuryVerifyScript = GetScriptForDestination(treasuryKeyID);

    std::vector<Coin> vInputCoins(txDecoded.vin.size());
    std::vector<unsigned int> vDevFundInputs;
    {
        LOCK2(cs_main, mempool.cs);
        if (!pcoinsTip) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "Coins view not available");
        }
        CCoinsViewMemPool viewMempool(pcoinsTip, mempool);
        CCoinsViewCache view(&viewMempool);
        for (unsigned int i = 0; i < txDecoded.vin.size(); ++i) {
            const Coin& coin = view.AccessCoin(txDecoded.vin[i].prevout);
            if (coin.IsSpent()) {
                throw JSONRPCError(RPC_TRANSACTION_ERROR,
                                   strprintf("Missing or already spent input %u (%s:%u)",
                                             i, txDecoded.vin[i].prevout.hash.ToString(), txDecoded.vin[i].prevout.n));
            }
            vInputCoins[i] = coin;
            if (coin.out.scriptPubKey == devFundScript) {
                vDevFundInputs.push_back(i);
            }
        }
    }

    if (vDevFundInputs.empty()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Transaction contains no DeveloperFundAddress inputs");
    }

    CMutableTransaction mtx(txDecoded);
    UniValue signedInputs(UniValue::VARR);
    {
        LOCK(pwalletMain->cs_wallet);
        if (!pwalletMain->HaveKey(treasuryKeyID)) {
            throw JSONRPCError(RPC_WALLET_ERROR,
                               strprintf("Wallet does not hold the treasury private key for strTreasuryPubKey (%s)",
                                         EncodeDestination(treasuryKeyID)));
        }
        CPubKey walletPubKey;
        if (!pwalletMain->GetPubKey(treasuryKeyID, walletPubKey) || walletPubKey != treasuryKey) {
            throw JSONRPCError(RPC_WALLET_ERROR,
                               "Wallet treasury public key compression/point does not match consensus strTreasuryPubKey");
        }

        for (unsigned int idx : vDevFundInputs) {
            mtx.vin[idx].scriptSig.clear();
            if (!SignSignature(*pwalletMain, treasuryVerifyScript, mtx, idx, vInputCoins[idx].out.nValue, SIGHASH_ALL)) {
                throw JSONRPCError(RPC_WALLET_ERROR, strprintf("Failed to ECDSA-sign treasury input %u", idx));
            }
            signedInputs.push_back(static_cast<int>(idx));
        }
    }

    const CTransaction signedTx(mtx);
    PrecomputedTransactionData precom(signedTx);
    for (unsigned int idx : vDevFundInputs) {
        std::vector<std::vector<unsigned char>> vPushes;
        if (!ParseStrictDevFundScriptSig(signedTx.vin[idx].scriptSig, vPushes) || vPushes.size() != 2 ||
            !CheckSignatureEncoding(vPushes[0], SCRIPT_VERIFY_DERSIG | SCRIPT_VERIFY_LOW_S | SCRIPT_VERIFY_STRICTENC, nullptr)) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, strprintf("Produced non-canonical treasury ECDSA signature on input %u", idx));
        }
        ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
        const TransactionSignatureChecker checker(&signedTx, idx, vInputCoins[idx].out.nValue, precom);
        if (!VerifyScript(signedTx.vin[idx].scriptSig, treasuryVerifyScript, &signedTx.vin[idx].scriptWitness,
                          STANDARD_SCRIPT_VERIFY_FLAGS, checker, &serror)) {
            throw JSONRPCError(RPC_INTERNAL_ERROR,
                               strprintf("Self-verification failed after treasury ECDSA signing on input %u (%s)",
                                         idx, ScriptErrorString(serror)));
        }
    }

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("hex", EncodeHexTx(signedTx));
    ret.pushKV("txid", signedTx.GetHash().ToString());
    ret.pushKV("canonicalSigningHash", signedTx.GetHash().ToString());
    ret.pushKV("signedInputs", signedInputs);
    ret.pushKV("treasuryInputCount", static_cast<int>(vDevFundInputs.size()));
    ret.pushKV("ecdsaVerified", UniValue(true));
    return ret;
#endif
}

UniValue TreasuryInspect(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 2 || request.params.size() > 3) {
        throw std::runtime_error(
            "treasury inspect \"rawtx\" ( height )\n"
            "\nDecodes and validates a treasury spend proposal (unsigned, ECDSA-signed, or LLMQ-finalized) for operator review.\n"
            "\nArguments:\n"
            "1. \"rawtx\"    (string, required) Hex-encoded raw transaction.\n"
            "2. height     (numeric, optional) Target spend block height (defaults to currentHeight + 1).\n");
    }

    if (!request.params[1].isStr()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "rawtx must be a hex string");
    }
    CTransaction txDecoded;
    if (!DecodeHexTx(txDecoded, request.params[1].get_str(), true)) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "TX decode failed");
    }

    LOCK2(cs_main, mempool.cs);
    if (!pcoinsTip) {
        throw JSONRPCError(RPC_INTERNAL_ERROR, "Coins view not available");
    }
    const UniValue* pHeightArg = (request.params.size() > 2) ? &request.params[2] : nullptr;
    const QuorumSpendContext ctx = ResolveQuorumSpendContext(pHeightArg);
    CCoinsViewMemPool viewMempool(pcoinsTip, mempool);
    CCoinsViewCache view(&viewMempool);
    const TreasuryTxAnalysis analysis = AnalyzeTreasuryTransaction(txDecoded, ctx, view);

    if (analysis.vDevFundInputs.empty() && analysis.fAllInputsAvailable) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Transaction does not spend any DeveloperFundAddress inputs");
    }

    UniValue ecdsaErrors(UniValue::VARR);
    for (const std::string& e : analysis.vEcdsaErrors) {
        ecdsaErrors.push_back(e);
    }

    size_t quorumSignerCount = 0;
    const UniValue quorumSigners = BuildQuorumSignersArray(analysis, ctx.quorum, quorumSignerCount);

    std::vector<LocalQuorumSignerInfo> localSigners = ResolveLocalQuorumSigners(ctx);
    UniValue localMembers(UniValue::VARR);
    for (const auto& s : localSigners) {
        std::vector<unsigned char> blsPkBytes;
        if (s.member.blsPubKey.IsValid()) {
            blsPkBytes.assign(s.member.blsPubKey.begin(), s.member.blsPubKey.end());
        } else {
            const CBLSPubKey derivedPk(s.blsKey);
            blsPkBytes.assign(derivedPk.begin(), derivedPk.end());
        }
        localMembers.push_back(BuildAcceptedSignerObj(s.memberIdx + 1, s.member, blsPkBytes));
    }

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("txid", analysis.tx.GetHash().ToString());
    if (analysis.fCanonicalTmpReady && analysis.fEcdsaVerified) {
        ret.pushKV("canonicalSigningHash", analysis.canonicalSigningHash.ToString());
    } else {
        ret.pushKV("canonicalSigningHash", UniValue());
    }
    ret.pushKV("developerFundAddress", Params().DeveloperFundAddress());
    ret.pushKV("treasuryPubKey", Params().GetConsensus().strTreasuryPubKey);
    ret.pushKV("spendHeight", ctx.nSpendHeight);
    ret.pushKV("governanceActive", UniValue(ctx.fGovernanceActive));
    ret.pushKV("quorumHeight", ctx.quorum.nHeight);
    ret.pushKV("quorumHash", ctx.quorum.quorumHash.ToString());
    ret.pushKV("quorumSize", static_cast<int>(ctx.quorum.members.size()));
    ret.pushKV("threshold", static_cast<int>(ctx.threshold));
    ret.pushKV("quorumEpochInterval", ctx.nEpochInterval);
    ret.pushKV("blocksUntilNextRotation", ctx.nBlocksUntilRotation);
    ret.pushKV("allInputsAvailable", UniValue(analysis.fAllInputsAvailable));
    ret.pushKV("treasuryInputCount", static_cast<int>(analysis.vDevFundInputs.size()));
    ret.pushKV("totalInputAmount", ValueFromAmount(analysis.nTotalIn));
    ret.pushKV("treasuryInputAmount", ValueFromAmount(analysis.nTreasuryIn));
    ret.pushKV("totalOutputAmount", ValueFromAmount(analysis.nTotalOut));
    if (analysis.fAllInputsAvailable) {
        ret.pushKV("fee", ValueFromAmount(analysis.nFee));
    } else {
        ret.pushKV("fee", UniValue());
    }
    ret.pushKV("ecdsaVerified", UniValue(analysis.fEcdsaVerified));
    ret.pushKV("ecdsaErrors", ecdsaErrors);
    ret.pushKV("hasQuorumSignature", UniValue(analysis.fHasQuorumSig));
    ret.pushKV("quorumSignatureConsistent", UniValue(analysis.fQuorumSigConsistent));
    ret.pushKV("quorumSignatureValid", UniValue(analysis.fQuorumSigValid));
    ret.pushKV("quorumSignerCount", static_cast<int>(quorumSignerCount));
    ret.pushKV("quorumSigners", quorumSigners);
    ret.pushKV("outputs", BuildOutputsJSON(analysis.tx));
    ret.pushKV("localEligibleSignerCount", static_cast<int>(localSigners.size()));
    ret.pushKV("localEligibleMembers", localMembers);
    return ret;
}

UniValue TreasurySignShare(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 2 || request.params.size() > 5 || request.params.size() == 4) {
        throw std::runtime_error(
            "treasury signshare \"rawtx\" ( height ) ( \"collateral_txid\" collateral_vout )\n"
            "\nSigns canonicalSigningHash with locally held LLMQ operator BLS keys under BLSDomain::LLMQ_TREASURY.\n"
            "Supports walletless Single-IP Multi-MN hot nodes automatically.\n"
            "\nArguments:\n"
            "1. \"rawtx\"             (string, required) ECDSA-signed treasury proposal hex.\n"
            "2. height              (numeric, optional) Target spend height (defaults to currentHeight + 1).\n"
            "3. \"collateral_txid\"   (string, optional) Restrict signing to a specific MN collateral txid.\n"
            "4. collateral_vout     (numeric, optional) Restrict signing to a specific MN collateral vout.\n");
    }

    if (!request.params[1].isStr()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "rawtx must be a hex string");
    }
    CTransaction txDecoded;
    if (!DecodeHexTx(txDecoded, request.params[1].get_str(), true)) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "TX decode failed");
    }

    bool fFilterCollateral = false;
    COutPoint filterOutpoint;
    if (request.params.size() == 5) {
        const uint256 colTxid = ParseUint256HexArg(request.params[3], "collateral_txid");
        const int64_t colVout = ParseInt64Arg(request.params[4], "collateral_vout");
        if (colVout < 0 || colVout > static_cast<int64_t>(std::numeric_limits<uint32_t>::max())) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "collateral_vout out of range");
        }
        filterOutpoint = COutPoint(colTxid, static_cast<uint32_t>(colVout));
        fFilterCollateral = true;
    }

    LOCK2(cs_main, mempool.cs);
    if (!pcoinsTip) {
        throw JSONRPCError(RPC_INTERNAL_ERROR, "Coins view not available");
    }
    const UniValue* pHeightArg = (request.params.size() > 2) ? &request.params[2] : nullptr;
    const QuorumSpendContext ctx = ResolveQuorumSpendContext(pHeightArg);
    if (!ctx.fGovernanceActive) {
        throw JSONRPCError(RPC_VERIFY_ERROR,
                           strprintf("Treasury governance is not active at spendHeight %d (starts at %d)",
                                     ctx.nSpendHeight, Params().GetConsensus().nTreasuryGovernanceStartHeight));
    }

    CCoinsViewMemPool viewMempool(pcoinsTip, mempool);
    CCoinsViewCache view(&viewMempool);
    const TreasuryTxAnalysis analysis = AnalyzeTreasuryTransaction(txDecoded, ctx, view);
    EnsureValidTreasurySpendInputs(analysis);

    std::vector<LocalQuorumSignerInfo> localSigners = ResolveLocalQuorumSigners(ctx);
    if (fFilterCollateral) {
        bool fInQuorum = false;
        for (const auto& m : ctx.quorum.members) {
            if (m.collateralOutpoint == filterOutpoint) {
                fInQuorum = true;
                break;
            }
        }
        if (!fInQuorum) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Specified collateral outpoint is not an active member of this LLMQ quorum");
        }
    }

    const std::string& treasuryDst = GetBLSDomainTag(BLSDomain::LLMQ_TREASURY);
    UniValue sharesArr(UniValue::VARR);
    for (auto& signer : localSigners) {
        if (fFilterCollateral && signer.member.collateralOutpoint != filterOutpoint) {
            continue;
        }
        std::vector<unsigned char> vchSig;
        if (!SignAdamOrDip3(analysis.canonicalSigningHash, signer.ecdsaKey, signer.blsKey,
                            signer.fOperatorBlsOnly, vchSig, treasuryDst)) {
            signer.blsKey.Reset();
            signer.ecdsaKey = CKey();
            throw JSONRPCError(RPC_INTERNAL_ERROR,
                               strprintf("Failed to produce LLMQ_TREASURY signature share for rank %u",
                                         static_cast<unsigned>(signer.memberIdx + 1)));
        }
        CBLSPubKey signedBlsPk;
        if (!VerifyAdamOrDip3Signature(analysis.canonicalSigningHash, signer.member.pubKeyMasternode, vchSig,
                                       ctx.nSpendHeight, ctx.pindexPrev, &signedBlsPk, nullptr, BLSDomain::LLMQ_TREASURY)) {
            signer.blsKey.Reset();
            signer.ecdsaKey = CKey();
            throw JSONRPCError(RPC_INTERNAL_ERROR,
                               strprintf("Self-verification failed for LLMQ_TREASURY share at rank %u",
                                         static_cast<unsigned>(signer.memberIdx + 1)));
        }
        signer.blsKey.Reset();
        signer.ecdsaKey = CKey();

        UniValue sObj(UniValue::VOBJ);
        sObj.pushKV("txhash", signer.member.collateralOutpoint.hash.ToString());
        sObj.pushKV("outidx", static_cast<uint64_t>(signer.member.collateralOutpoint.n));
        sObj.pushKV("rank", static_cast<int>(signer.memberIdx + 1));
        sObj.pushKV("blsPubKey", HexStr(signedBlsPk.begin(), signedBlsPk.end()));
        sObj.pushKV("sig", HexStr(vchSig.begin(), vchSig.end()));
        sharesArr.push_back(sObj);
    }

    if (sharesArr.empty()) {
        throw JSONRPCError(RPC_WALLET_ERROR,
                           fFilterCollateral
                               ? "Local node does not hold the active operator/MN signing key for the requested collateral"
                               : "Local node holds no active LLMQ quorum operator signing keys for target spendHeight");
    }

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("canonicalSigningHash", analysis.canonicalSigningHash.ToString());
    ret.pushKV("spendHeight", ctx.nSpendHeight);
    ret.pushKV("quorumHeight", ctx.quorum.nHeight);
    ret.pushKV("quorumHash", ctx.quorum.quorumHash.ToString());
    ret.pushKV("threshold", static_cast<int>(ctx.threshold));
    ret.pushKV("blsDomainTag", treasuryDst);
    ret.pushKV("shares", sharesArr);
    return ret;
}

UniValue TreasuryCombine(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 3 || request.params.size() > 4) {
        throw std::runtime_error(
            "treasury combine \"rawtx\" \"shares_json\" ( height )\n"
            "\nValidates LLMQ_TREASURY Masternode shares, aggregates them into CQuorumSignature, and attaches <qsig> to the transaction.\n"
            "\nArguments:\n"
            "1. \"rawtx\"          (string, required) ECDSA-signed treasury proposal hex.\n"
            "2. \"shares_json\"    (string/array, required) JSON array of {\"txhash\",\"outidx\",\"sig\"} share objects.\n"
            "3. height           (numeric, optional) Target spend block height (defaults to currentHeight + 1).\n");
    }

    if (!request.params[1].isStr()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "rawtx must be a hex string");
    }
    CTransaction txDecoded;
    if (!DecodeHexTx(txDecoded, request.params[1].get_str(), true)) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "TX decode failed");
    }

    const UniValue sharesArr = ParseJsonArg(request.params[2], "shares_json", /*requireArray=*/true);
    if (sharesArr.size() > MAX_COMBINED_SHARES) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("shares_json exceeds maximum allowed entries (%u)",
                                                           static_cast<unsigned>(MAX_COMBINED_SHARES)));
    }

    LOCK2(cs_main, mempool.cs);
    if (!pcoinsTip) {
        throw JSONRPCError(RPC_INTERNAL_ERROR, "Coins view not available");
    }
    const UniValue* pHeightArg = (request.params.size() > 3) ? &request.params[3] : nullptr;
    const QuorumSpendContext ctx = ResolveQuorumSpendContext(pHeightArg);
    if (!ctx.fGovernanceActive) {
        throw JSONRPCError(RPC_VERIFY_ERROR,
                           strprintf("Treasury governance is not active at spendHeight %d (starts at %d)",
                                     ctx.nSpendHeight, Params().GetConsensus().nTreasuryGovernanceStartHeight));
    }

    CCoinsViewMemPool viewMempool(pcoinsTip, mempool);
    CCoinsViewCache view(&viewMempool);
    const TreasuryTxAnalysis analysis = AnalyzeTreasuryTransaction(txDecoded, ctx, view);
    EnsureValidTreasurySpendInputs(analysis);

    std::vector<std::pair<COutPoint, std::vector<unsigned char>>> vValidShares;
    std::set<size_t> seenMemberIdx;
    std::set<CBLSPubKey> seenBlsKeys;
    UniValue acceptedSigners(UniValue::VARR);
    UniValue rejectedShares(UniValue::VARR);

    for (size_t i = 0; i < sharesArr.size(); ++i) {
        const UniValue& item = sharesArr[i];
        if (!item.isObject()) {
            rejectedShares.push_back(BuildRejectedShareObj(i, "", -1, "share entry is not a JSON object"));
            continue;
        }
        const UniValue& txhashVal = find_value(item, "txhash");
        const UniValue& outidxVal = find_value(item, "outidx");
        const UniValue& sigVal = find_value(item, "sig");
        if (!txhashVal.isStr() || txhashVal.get_str().size() != 64 || !IsHex(txhashVal.get_str())) {
            rejectedShares.push_back(BuildRejectedShareObj(i, txhashVal.isStr() ? txhashVal.get_str() : "", -1, "invalid txhash hex"));
            continue;
        }
        const std::string txhashStr = txhashVal.get_str();
        int64_t outidx = -1;
        try {
            outidx = ParseInt64Arg(outidxVal, "outidx");
        } catch (const UniValue&) {
            rejectedShares.push_back(BuildRejectedShareObj(i, txhashStr, -1, "invalid outidx integer"));
            continue;
        }
        if (outidx < 0 || outidx > static_cast<int64_t>(std::numeric_limits<uint32_t>::max())) {
            rejectedShares.push_back(BuildRejectedShareObj(i, txhashStr, outidx, "outidx out of uint32 range"));
            continue;
        }
        if (!sigVal.isStr() || sigVal.get_str().empty() || sigVal.get_str().size() > MAX_SHARE_SIG_BYTES * 2 ||
            (sigVal.get_str().size() % 2) != 0 || !IsHex(sigVal.get_str())) {
            rejectedShares.push_back(BuildRejectedShareObj(i, txhashStr, outidx, "invalid or oversized sig hex"));
            continue;
        }

        uint256 colHash;
        colHash.SetHex(txhashStr);
        const COutPoint outpoint(colHash, static_cast<uint32_t>(outidx));
        int memberIdx = -1;
        for (size_t mIdx = 0; mIdx < ctx.quorum.members.size(); ++mIdx) {
            if (ctx.quorum.members[mIdx].collateralOutpoint == outpoint) {
                memberIdx = static_cast<int>(mIdx);
                break;
            }
        }
        if (memberIdx < 0) {
            rejectedShares.push_back(BuildRejectedShareObj(i, txhashStr, outidx, "signer is not a member of active quorum"));
            continue;
        }
        if (seenMemberIdx.count(static_cast<size_t>(memberIdx)) > 0) {
            rejectedShares.push_back(BuildRejectedShareObj(i, txhashStr, outidx, "duplicate share for quorum member"));
            continue;
        }

        const std::vector<unsigned char> sigBytes = ParseHex(sigVal.get_str());
        if (!HasExactBLSSignedDataEncoding(sigBytes)) {
            rejectedShares.push_back(BuildRejectedShareObj(i, txhashStr, outidx, "non-canonical CBLSSignedData encoding"));
            continue;
        }

        const llmq::CQuorumMember& member = ctx.quorum.members[static_cast<size_t>(memberIdx)];
        CBLSPubKey blsPk;
        CBLSSignature blsSig;
        if (!VerifyAdamOrDip3Signature(analysis.canonicalSigningHash, member.pubKeyMasternode, sigBytes,
                                       ctx.nSpendHeight, ctx.pindexPrev, &blsPk, &blsSig, BLSDomain::LLMQ_TREASURY) ||
            !blsPk.IsValid() || !blsSig.IsValid()) {
            rejectedShares.push_back(BuildRejectedShareObj(i, txhashStr, outidx, "BLS signature verification failed under LLMQ_TREASURY"));
            continue;
        }
        if (member.blsPubKey.IsValid() && blsPk != member.blsPubKey) {
            rejectedShares.push_back(BuildRejectedShareObj(i, txhashStr, outidx, "BLS pubkey does not match on-chain member operator key"));
            continue;
        }
        if (!seenBlsKeys.insert(blsPk).second) {
            rejectedShares.push_back(BuildRejectedShareObj(i, txhashStr, outidx, "duplicate BLS operator public key across shares"));
            continue;
        }

        seenMemberIdx.insert(static_cast<size_t>(memberIdx));
        vValidShares.emplace_back(outpoint, sigBytes);
        const std::vector<unsigned char> blsPkBytes(blsPk.begin(), blsPk.end());
        acceptedSigners.push_back(BuildAcceptedSignerObj(static_cast<size_t>(memberIdx) + 1, member, blsPkBytes));
    }

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("canonicalSigningHash", analysis.canonicalSigningHash.ToString());
    ret.pushKV("spendHeight", ctx.nSpendHeight);
    ret.pushKV("quorumHeight", ctx.quorum.nHeight);
    ret.pushKV("quorumHash", ctx.quorum.quorumHash.ToString());
    ret.pushKV("validShareCount", static_cast<int>(vValidShares.size()));
    ret.pushKV("threshold", static_cast<int>(ctx.threshold));
    ret.pushKV("acceptedSigners", acceptedSigners);
    ret.pushKV("rejectedShares", rejectedShares);

    if (vValidShares.size() < ctx.threshold) {
        ret.pushKV("complete", UniValue(false));
        ret.pushKV("missingSignatures", static_cast<int>(ctx.threshold - vValidShares.size()));
        return ret;
    }

    llmq::CQuorumSignature qsig;
    if (!llmq::BuildCompactQuorumSignature(analysis.canonicalSigningHash, ctx.quorum, vValidShares, qsig,
                                           ctx.pindexPrev, BLSDomain::LLMQ_TREASURY, ctx.nSpendHeight)) {
        throw JSONRPCError(RPC_INTERNAL_ERROR, "BuildCompactQuorumSignature failed despite threshold valid shares");
    }

    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << qsig;
    const std::vector<unsigned char> qsigBytes(ss.begin(), ss.end());

    CMutableTransaction mtx(analysis.txTmp);
    for (unsigned int idx : analysis.vDevFundInputs) {
        const auto& vPushes = analysis.vDevFundPushes[idx];
        mtx.vin[idx].scriptSig = (CScript() << vPushes[0] << vPushes[1] << qsigBytes);
    }

    const CTransaction finalTx(mtx);
    PrecomputedTransactionData precom(finalTx);
    for (unsigned int idx : analysis.vDevFundInputs) {
        CValidationState state;
        CScript spkOverride;
        CScript sigOverride;
        if (!VerifyDeveloperFundInput(finalTx, idx, analysis.vInputCoins[idx].out.scriptPubKey, ctx.nSpendHeight,
                                      ctx.pindexPrev, view, state, &spkOverride, &sigOverride)) {
            throw JSONRPCError(RPC_VERIFY_ERROR,
                               strprintf("Final VerifyDeveloperFundInput failed on input %u: %s",
                                         idx, FormatStateMessage(state)));
        }
        ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
        const TransactionSignatureChecker checker(&finalTx, idx, analysis.vInputCoins[idx].out.nValue, precom);
        if (!VerifyScript(sigOverride, spkOverride, &finalTx.vin[idx].scriptWitness,
                          STANDARD_SCRIPT_VERIFY_FLAGS, checker, &serror)) {
            throw JSONRPCError(RPC_VERIFY_ERROR,
                               strprintf("Final ECDSA VerifyScript failed on input %u (%s)",
                                         idx, ScriptErrorString(serror)));
        }
    }

    ret.pushKV("complete", UniValue(true));
    ret.pushKV("verified", UniValue(true));
    ret.pushKV("hex", EncodeHexTx(finalTx));
    ret.pushKV("txid", finalTx.GetHash().ToString());
    ret.pushKV("quorumSigFormat", static_cast<int>(qsig.nFormat));
    ret.pushKV("quorumSigBytes", static_cast<int>(qsigBytes.size()));
    ret.pushKV("quorumSigHex", HexStr(qsigBytes.begin(), qsigBytes.end()));
    return ret;
}

UniValue TreasuryVerify(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 2 || request.params.size() > 3) {
        throw std::runtime_error(
            "treasury verify \"rawtx\" ( height )\n"
            "\nRuns full consensus VerifyDeveloperFundInput + ECDSA + policy checks on a finalized treasury transaction without broadcasting.\n"
            "\nArguments:\n"
            "1. \"rawtx\"    (string, required) Finalized hex-encoded treasury spend transaction.\n"
            "2. height     (numeric, optional) Target spend block height (defaults to currentHeight + 1).\n");
    }

    if (!request.params[1].isStr()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "rawtx must be a hex string");
    }
    CTransaction txDecoded;
    if (!DecodeHexTx(txDecoded, request.params[1].get_str(), true)) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "TX decode failed");
    }

    LOCK2(cs_main, mempool.cs);
    if (!pcoinsTip) {
        throw JSONRPCError(RPC_INTERNAL_ERROR, "Coins view not available");
    }
    const UniValue* pHeightArg = (request.params.size() > 2) ? &request.params[2] : nullptr;
    const QuorumSpendContext ctx = ResolveQuorumSpendContext(pHeightArg);
    CCoinsViewMemPool viewMempool(pcoinsTip, mempool);
    CCoinsViewCache view(&viewMempool);
    const TreasuryTxAnalysis analysis = AnalyzeTreasuryTransaction(txDecoded, ctx, view);

    bool fValid = true;
    std::string strErr;
    std::string strRejectCode;

    CValidationState txState;
    if (!CheckTransaction(txDecoded, txState)) {
        fValid = false;
        strRejectCode = txState.GetRejectReason();
        strErr = FormatStateMessage(txState);
    } else if (!analysis.fAllInputsAvailable) {
        fValid = false;
        strRejectCode = "missing-inputs";
        strErr = analysis.vEcdsaErrors.empty() ? "Missing or spent inputs" : analysis.vEcdsaErrors[0];
    } else if (analysis.vDevFundInputs.empty()) {
        fValid = false;
        strRejectCode = "no-treasury-inputs";
        strErr = "Transaction does not spend any DeveloperFundAddress inputs";
    } else if (!analysis.fQuorumSigConsistent) {
        fValid = false;
        strRejectCode = "inconsistent-quorum-sig";
        strErr = "Multiple treasury inputs carry mismatched <qsig> payloads";
    } else {
        CAmount nValueIn = 0;
        for (const Coin& coin : analysis.vInputCoins) {
            if (!Params().GetConsensus().MoneyRange(coin.out.nValue)) {
                fValid = false;
                strRejectCode = "bad-txns-inputvalues-outofrange";
                strErr = "Input value out of money range";
                break;
            }
            nValueIn += coin.out.nValue;
            if (!Params().GetConsensus().MoneyRange(nValueIn)) {
                fValid = false;
                strRejectCode = "bad-txns-inputvalues-outofrange";
                strErr = "Accumulated input value out of money range";
                break;
            }
        }
        if (fValid) {
            const CAmount nValueOut = txDecoded.GetValueOut();
            if (nValueIn < nValueOut || !Params().GetConsensus().MoneyRange(nValueIn - nValueOut)) {
                fValid = false;
                strRejectCode = "bad-txns-in-belowout";
                strErr = "Total input value is less than total output value";
            }
        }
        if (fValid) {
            PrecomputedTransactionData precom(txDecoded);
            for (unsigned int i = 0; i < txDecoded.vin.size(); ++i) {
                const Coin& coin = analysis.vInputCoins[i];
                CValidationState state;
                CScript spkOverride = coin.out.scriptPubKey;
                CScript sigOverride;
                if (!VerifyDeveloperFundInput(txDecoded, i, coin.out.scriptPubKey, ctx.nSpendHeight,
                                              ctx.pindexPrev, view, state, &spkOverride, &sigOverride)) {
                    fValid = false;
                    strRejectCode = state.GetRejectReason();
                    strErr = FormatStateMessage(state);
                    break;
                }
                const CScript& effectiveSig = sigOverride.empty() ? txDecoded.vin[i].scriptSig : sigOverride;
                ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
                const TransactionSignatureChecker checker(&txDecoded, i, coin.out.nValue, precom);
                if (!VerifyScript(effectiveSig, spkOverride, &txDecoded.vin[i].scriptWitness,
                                  STANDARD_SCRIPT_VERIFY_FLAGS, checker, &serror)) {
                    fValid = false;
                    strRejectCode = "mandatory-script-verify-flag-failed";
                    strErr = ScriptErrorString(serror);
                    break;
                }
            }
        }
        if (fValid && !AreInputsStandard(txDecoded, view)) {
            fValid = false;
            strRejectCode = "nonstandard-inputs";
            strErr = "Transaction inputs do not pass AreInputsStandard()";
        }
    }

    size_t signerCount = 0;
    const UniValue signers = BuildQuorumSignersArray(analysis, ctx.quorum, signerCount);

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("valid", UniValue(fValid));
    ret.pushKV("error", strErr);
    ret.pushKV("rejectCode", strRejectCode);
    ret.pushKV("txid", txDecoded.GetHash().ToString());
    if (analysis.fCanonicalTmpReady) {
        ret.pushKV("canonicalSigningHash", analysis.canonicalSigningHash.ToString());
    } else {
        ret.pushKV("canonicalSigningHash", UniValue());
    }
    ret.pushKV("spendHeight", ctx.nSpendHeight);
    ret.pushKV("quorumHeight", ctx.quorum.nHeight);
    ret.pushKV("quorumHash", ctx.quorum.quorumHash.ToString());
    ret.pushKV("signerCount", static_cast<int>(signerCount));
    ret.pushKV("threshold", static_cast<int>(ctx.threshold));
    ret.pushKV("signers", signers);
    return ret;
}

} // namespace

UniValue rpc_treasury(const JSONRPCRequest& request)
{
    std::string strCommand;
    if (request.params.size() >= 1 && request.params[0].isStr()) {
        strCommand = request.params[0].get_str();
    }

    if (request.fHelp || strCommand.empty()) {
        throw std::runtime_error(
            "treasury \"command\" ...\n"
            "\nKTIP-0011 SEC-09 Developer Treasury dual-custody LLMQ governance tools.\n"
            "\nAvailable commands:\n"
            "  info ( height )                                        Show treasury params, rewarddb balance, active LLMQ, and local signers\n"
            "  signproposal \"rawtx\"                                   Sign all treasury inputs with wallet strTreasuryPubKey ECDSA key\n"
            "  inspect \"rawtx\" ( height )                             Audit inputs, outputs, ECDSA sig, canonicalSigningHash, and LLMQ sig\n"
            "  signshare \"rawtx\" ( height ) ( \"col_txid\" col_vout )   Produce local Masternode BLS share(s) under BLSDomain::LLMQ_TREASURY\n"
            "  combine \"rawtx\" \"shares_json\" ( height )             Validate & aggregate MN shares into final 3-push treasury tx\n"
            "  verify \"rawtx\" ( height )                              Run full consensus + policy verification on finalized treasury tx\n");
    }

    if (strCommand == "info") {
        return TreasuryInfo(request);
    }
    if (strCommand == "signproposal") {
        return TreasurySignProposal(request);
    }
    if (strCommand == "inspect") {
        return TreasuryInspect(request);
    }
    if (strCommand == "signshare") {
        return TreasurySignShare(request);
    }
    if (strCommand == "combine") {
        return TreasuryCombine(request);
    }
    if (strCommand == "verify") {
        return TreasuryVerify(request);
    }

    throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Unknown treasury subcommand: %s", strCommand));
}
