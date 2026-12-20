// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "allocators.h"
#include "base58.h"
#include "chainparams.h"
#include "core_io.h"
#include "crypto/musig2.h"
#include "evo/deterministicmns.h"
#include "evo/sharedmn.h"
#include "evo/sharedmnoffer.h"
#include "guiinterface.h"
#include "init.h"
#include "keystore.h"
#include "main.h"
#include "masternode.h"
#include "net.h"
#include "net_processing.h"
#include "policy/policy.h"
#include "primitives/transaction.h"
#include "random.h"
#include "rpc/protocol.h"
#include "rpc/server.h"
#include "script/interpreter.h"
#include "script/standard.h"
#include "support/cleanse.h"
#include "sync.h"
#include "tinyformat.h"
#include "timedata.h"
#include "txmempool.h"
#include "utilstrencodings.h"

#ifdef ENABLE_WALLET
#include "wallet/wallet.h"
#endif

#include <univalue.h>

#include <algorithm>
#include <cctype>
#include <cstring>
#include <deque>
#include <limits>
#include <map>
#include <mutex>
#include <numeric>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

static constexpr size_t MAX_ACTIVE_SECNONCES = 256;

struct StoredSecNonce {
    musig2::SecNonce secNonce;
    CPubKey ownerPubKey;
    musig2::PubNonce pubNonce{};
};

struct ScopedSecNonceWipe {
    musig2::SecNonce& nonce;
    explicit ScopedSecNonceWipe(musig2::SecNonce& n) : nonce(n) {}
    ~ScopedSecNonceWipe() { nonce.Wipe(); }
};

struct ActiveSecNonceStore {
    Mutex cs;
    std::map<std::string, StoredSecNonce> mapActive GUARDED_BY(cs);
    std::deque<std::string> queueOrder GUARDED_BY(cs);
    ~ActiveSecNonceStore()
    {
        LOCK(cs);
        for (auto& kv : mapActive) {
            kv.second.secNonce.Wipe();
        }
        mapActive.clear();
        queueOrder.clear();
    }
};

ActiveSecNonceStore& GetActiveSecNonceStore()
{
    // Construct LockedPageManager first so LIFO static teardown destroys store
    // and its secure_allocator SecNonces while LockedPageManager is still alive.
    (void)LockedPageManager::Instance();
    static ActiveSecNonceStore store;
    return store;
}

void WipeAllActiveSecNoncesImpl()
{
    ActiveSecNonceStore& store = GetActiveSecNonceStore();
    LOCK(store.cs);
    for (auto& kv : store.mapActive) {
        kv.second.secNonce.Wipe();
    }
    store.mapActive.clear();
    store.queueOrder.clear();
}

std::string EncodeWireHash32(const uint256& h)
{
    return HexStr(h.begin(), h.end());
}

uint256 ParseWireHash32(const UniValue& val, const std::string& name)
{
    if (!val.isStr()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("%s must be a 64-char hex string", name));
    }
    const std::string& hexStr = val.get_str();
    if (hexStr.size() != 64 || !IsHex(hexStr)) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("%s must be a 64-char hex 32-byte digest", name));
    }
    const std::vector<unsigned char> bytes = ParseHex(hexStr);
    uint256 out;
    std::memcpy(out.begin(), bytes.data(), 32);
    return out;
}

std::string ToLowerAscii(std::string s)
{
    for (char& ch : s) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return s;
}

std::string GenerateNonceHandle()
{
    unsigned char rnd[16];
    GetStrongRandBytes(rnd, sizeof(rnd));
    std::string handle = "sn_" + HexStr(rnd, rnd + sizeof(rnd));
    memory_cleanse(rnd, sizeof(rnd));
    return handle;
}

void StoreSecNonce(const std::string& handle,
                   const CPubKey& ownerPubKey,
                   const musig2::PubNonce& pubNonce,
                   musig2::SecNonce&& secNonce)
{
    static std::once_flag regWiperOnce;
    std::call_once(regWiperOnce, []() {
        musig2::RegisterSecNonceWiper(&WipeAllActiveSecNoncesImpl);
    });
    ActiveSecNonceStore& store = GetActiveSecNonceStore();
    LOCK(store.cs);
    while (store.queueOrder.size() >= MAX_ACTIVE_SECNONCES) {
        const std::string oldHandle = store.queueOrder.front();
        store.queueOrder.pop_front();
        auto oldIt = store.mapActive.find(oldHandle);
        if (oldIt != store.mapActive.end()) {
            oldIt->second.secNonce.Wipe();
            store.mapActive.erase(oldIt);
        }
    }
    StoredSecNonce entry;
    entry.secNonce = std::move(secNonce);
    entry.ownerPubKey = ownerPubKey;
    entry.pubNonce = pubNonce;
    store.mapActive.emplace(handle, std::move(entry));
    store.queueOrder.push_back(handle);
}

bool TakeStoredSecNonce(const std::string& handle, StoredSecNonce& out)
{
    ActiveSecNonceStore& store = GetActiveSecNonceStore();
    LOCK(store.cs);
    auto it = store.mapActive.find(handle);
    if (it == store.mapActive.end()) {
        return false;
    }
    out = std::move(it->second);
    store.mapActive.erase(it);
    auto qIt = std::find(store.queueOrder.begin(), store.queueOrder.end(), handle);
    if (qIt != store.queueOrder.end()) {
        store.queueOrder.erase(qIt);
    }
    return true;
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

bool IsJsonArrayArg(const UniValue& val)
{
    if (val.isArray()) {
        return true;
    }
    if (val.isStr()) {
        const std::string& s = val.get_str();
        for (char ch : s) {
            if (!std::isspace(static_cast<unsigned char>(ch))) {
                return ch == '[';
            }
        }
    }
    return false;
}

bool ParseBoolArg(const UniValue& val, const std::string& name)
{
    if (val.isBool()) {
        return val.get_bool();
    }
    if (val.isStr()) {
        const std::string lower = ToLowerAscii(val.get_str());
        if (lower == "true" || lower == "1") {
            return true;
        }
        if (lower == "false" || lower == "0") {
            return false;
        }
    }
    if (val.isNum()) {
        const int64_t n = val.get_int64();
        if (n == 0 || n == 1) {
            return n == 1;
        }
    }
    throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Invalid boolean %s", name));
}

UniValue ParseJsonArg(const UniValue& val, const std::string& name, bool requireArray = false, bool requireObject = false)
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

sharedmn::VaultMode ParseVaultModeArg(const UniValue& val)
{
    if (!val.isStr()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "mode must be a string ('trustless' or 'consortium')");
    }
    const std::string mode = ToLowerAscii(val.get_str());
    if (mode == "trustless") {
        return sharedmn::VaultMode::TRUSTLESS;
    }
    if (mode == "consortium") {
        return sharedmn::VaultMode::CONSORTIUM;
    }
    throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Invalid mode '%s' (expected 'trustless' or 'consortium')", val.get_str()));
}

CPubKey ParseCompressedPubKeyArg(const UniValue& val, const std::string& name)
{
    if (!val.isStr()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("%s must be a 33-byte hex public key", name));
    }
    const std::string& hexStr = val.get_str();
    if (hexStr.size() != 66 || !IsHex(hexStr)) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("%s must be a 66-char hex compressed public key", name));
    }
    const std::vector<unsigned char> raw = ParseHex(hexStr);
    const CPubKey pk(raw);
    if (!pk.IsCompressed() || !pk.IsFullyValid()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("%s is not a valid compressed secp256k1 public key", name));
    }
    return pk;
}

std::vector<CPubKey> ParseCompressedPubKeysArray(const UniValue& val, const std::string& name, size_t maxCount = 32)
{
    const UniValue arr = ParseJsonArg(val, name, /*requireArray=*/true);
    if (arr.empty() || arr.size() > maxCount) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("%s must contain 1..%u public keys", name, static_cast<unsigned>(maxCount)));
    }
    std::vector<CPubKey> pubkeys;
    pubkeys.reserve(arr.size());
    for (size_t i = 0; i < arr.size(); ++i) {
        pubkeys.push_back(ParseCompressedPubKeyArg(arr[i], strprintf("%s[%u]", name, static_cast<unsigned>(i))));
    }
    return pubkeys;
}

template <size_t N>
std::array<unsigned char, N> ParseFixedHexArray(const UniValue& val, const std::string& name)
{
    if (!val.isStr()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("%s must be a %u-byte hex string", name, static_cast<unsigned>(N)));
    }
    const std::string& hexStr = val.get_str();
    if (hexStr.size() != N * 2 || !IsHex(hexStr)) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("%s must be a %u-char hex string", name, static_cast<unsigned>(N * 2)));
    }
    const std::vector<unsigned char> bytes = ParseHex(hexStr);
    std::array<unsigned char, N> out{};
    std::memcpy(out.data(), bytes.data(), N);
    return out;
}

const UniValue& FindAnyKey(const UniValue& obj, const std::vector<const char*>& keys)
{
    for (const char* k : keys) {
        const UniValue& v = find_value(obj, k);
        if (!v.isNull()) {
            return v;
        }
    }
    return NullUniValue;
}

CScript ParseCanonicalScriptField(const UniValue& addrVal, const UniValue& scriptVal, const std::string& label)
{
    if (!scriptVal.isNull()) {
        if (!scriptVal.isStr() || scriptVal.get_str().empty() || (scriptVal.get_str().size() % 2) != 0 || !IsHex(scriptVal.get_str())) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Invalid %s hex script", label));
        }
        const std::vector<unsigned char> bytes = ParseHex(scriptVal.get_str());
        const CScript s(bytes.begin(), bytes.end());
        if (!dip3::IsCanonicalSharedPayoutScript(s)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Non-canonical %s script", label));
        }
        return s;
    }
    if (!addrVal.isStr() || addrVal.get_str().empty()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Missing %s address or script", label));
    }
    const CTxDestination dest = DecodeDestination(addrVal.get_str());
    if (!IsValidDestination(dest)) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Invalid %s address: %s", label, addrVal.get_str()));
    }
    const CScript s = GetScriptForDestination(dest);
    if (!dip3::IsCanonicalSharedPayoutScript(s)) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Unsupported/non-canonical %s destination script", label));
    }
    return s;
}

std::vector<sharedmn::SharedMNParticipant> ParseParticipantsJSON(const UniValue& val)
{
    const UniValue arr = ParseJsonArg(val, "participants_json", /*requireArray=*/true);
    if (arr.empty() || arr.size() > dip3::MAX_SHARED_MN_PAYEES) {
        throw JSONRPCError(RPC_INVALID_PARAMETER,
                           strprintf("participants_json must contain 1..%u participants", static_cast<unsigned>(dip3::MAX_SHARED_MN_PAYEES)));
    }
    std::vector<sharedmn::SharedMNParticipant> out;
    out.reserve(arr.size());
    for (size_t i = 0; i < arr.size(); ++i) {
        const UniValue& item = arr[i];
        if (!item.isObject()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("participants[%u] must be an object", static_cast<unsigned>(i)));
        }
        const UniValue& pkVal = FindAnyKey(item, {"pubkey", "controlPubKey", "control_pubkey"});
        const UniValue& bpsVal = FindAnyKey(item, {"share_bps", "shareBps", "bps"});
        const UniValue& payoutAddrVal = FindAnyKey(item, {"payout", "payoutAddress", "payout_address", "address"});
        const UniValue& payoutScriptVal = FindAnyKey(item, {"payoutScript", "payout_script", "scriptPubKey"});
        const UniValue& refundAddrVal = FindAnyKey(item, {"refund", "refundAddress", "refund_address"});
        const UniValue& refundScriptVal = FindAnyKey(item, {"refundScript", "refund_script"});

        if (pkVal.isNull()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("participants[%u] missing 'pubkey'", static_cast<unsigned>(i)));
        }
        if (bpsVal.isNull()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("participants[%u] missing 'share_bps'", static_cast<unsigned>(i)));
        }

        sharedmn::SharedMNParticipant p;
        p.controlPubKey = ParseCompressedPubKeyArg(pkVal, strprintf("participants[%u].pubkey", static_cast<unsigned>(i)));
        p.xOnlyPubKey = CXOnlyPubKey(p.controlPubKey);

        const int64_t bps64 = ParseInt64Arg(bpsVal, strprintf("participants[%u].share_bps", static_cast<unsigned>(i)));
        if (bps64 < dip3::MIN_SHARED_MN_SHARE_BPS || bps64 > dip3::SHARED_MN_TOTAL_BPS) {
            throw JSONRPCError(RPC_INVALID_PARAMETER,
                               strprintf("participants[%u].share_bps must be in %u..%u",
                                         static_cast<unsigned>(i), dip3::MIN_SHARED_MN_SHARE_BPS, dip3::SHARED_MN_TOTAL_BPS));
        }
        p.nShareBps = static_cast<uint16_t>(bps64);
        p.payoutScript = ParseCanonicalScriptField(payoutAddrVal, payoutScriptVal, strprintf("participants[%u].payout", static_cast<unsigned>(i)));
        if (!refundAddrVal.isNull() || !refundScriptVal.isNull()) {
            p.refundScript = ParseCanonicalScriptField(refundAddrVal, refundScriptVal, strprintf("participants[%u].refund", static_cast<unsigned>(i)));
        } else {
            p.refundScript = p.payoutScript;
        }
        out.push_back(std::move(p));
    }
    return out;
}

uint32_t ParseCsvLockArg(const UniValue& val)
{
    const int64_t raw = ParseInt64Arg(val, "csv_lock");
    if (raw <= 0 || raw > std::numeric_limits<uint32_t>::max()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "csv_lock must be a positive 32-bit BIP-68 sequence value");
    }
    const uint32_t csvLock = static_cast<uint32_t>(raw);
    std::string strErr;
    if (!sharedmn::ValidateCsvLock(csvLock, strErr)) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strErr);
    }
    return csvLock;
}

uint16_t ParseAdminMArg(const UniValue& val, size_t nParticipants)
{
    const int64_t raw = ParseInt64Arg(val, "admin_m");
    if (raw <= 0 || raw > static_cast<int64_t>(nParticipants)) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("admin_m must be in 1..%u", static_cast<unsigned>(nParticipants)));
    }
    return static_cast<uint16_t>(raw);
}

CAmount ResolveDefaultCollateralAmount()
{
    LOCK(cs_main);
    const int nHeight = std::max(0, chainActive.Height());
    return CMasternode::GetMasternodeNodeCollateral(nHeight);
}

CAmount ParseCollateralAmountArg(const UniValue& val)
{
    if (val.isNull()) {
        return ResolveDefaultCollateralAmount();
    }
    const CAmount amt = AmountFromValue(val);
    if (amt <= 0) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "collateral_amount must be positive");
    }
    return amt;
}

CAmount ParseRefundFeeArg(const UniValue& val)
{
    if (val.isNull()) {
        return dip3::DEFAULT_CTV_REFUND_FEE;
    }
    const int64_t fee = ParseInt64Arg(val, "refund_fee_sat");
    if (fee < 1 || fee > sharedmn::MAX_CTV_REFUND_FEE) {
        throw JSONRPCError(RPC_INVALID_PARAMETER,
                           strprintf("refund_fee_sat must be in 1..%lld", static_cast<long long>(sharedmn::MAX_CTV_REFUND_FEE)));
    }
    return static_cast<CAmount>(fee);
}

UniValue VaultToJSON(const sharedmn::SharedMNVault& vault)
{
    UniValue obj(UniValue::VOBJ);
    obj.push_back(Pair("mode", vault.mode == sharedmn::VaultMode::TRUSTLESS ? "trustless" : "consortium"));
    obj.push_back(Pair("csvLock", static_cast<int64_t>(vault.nCsvLock)));
    obj.push_back(Pair("adminM", static_cast<int>(vault.nAdminThreshold)));
    obj.push_back(Pair("collateralAmountSat", static_cast<int64_t>(vault.nCollateralAmount)));
    obj.push_back(Pair("collateralAmount", ValueFromAmount(vault.nCollateralAmount)));
    obj.push_back(Pair("refundFeeSat", static_cast<int64_t>(vault.nRefundFeeSat)));
    obj.push_back(Pair("taprootAddress", vault.taprootAddress));
    obj.push_back(Pair("taprootScriptPubKey", HexStr(vault.taprootScriptPubKey.begin(), vault.taprootScriptPubKey.end())));
    obj.push_back(Pair("ownerPubKey", HexStr(vault.canonicalOwnerPubKey.begin(), vault.canonicalOwnerPubKey.end())));
    obj.push_back(Pair("internalPubKey", HexStr(vault.internalPubKey.begin(), vault.internalPubKey.end())));
    obj.push_back(Pair("outputPubKey", HexStr(vault.outputPubKey.begin(), vault.outputPubKey.end())));
    obj.push_back(Pair("outputParity", vault.fOutputParity));
    obj.push_back(Pair("merkleRoot", EncodeWireHash32(vault.merkleRoot)));
    obj.push_back(Pair("ctvRefundHash", EncodeWireHash32(vault.ctvRefundHash)));
    obj.push_back(Pair("refundTxTemplateHex", EncodeHexTx(CTransaction(vault.refundTxTemplate))));

    if (vault.mode == sharedmn::VaultMode::TRUSTLESS) {
        UniValue musigPks(UniValue::VARR);
        for (const CPubKey& pk : vault.musig2SortedPubKeys) {
            musigPks.push_back(HexStr(pk.begin(), pk.end()));
        }
        obj.push_back(Pair("musig2PubKeys", musigPks));
        obj.push_back(Pair("musig2AggPlainPubKey", HexStr(vault.musig2AggPlainPubKey.begin(), vault.musig2AggPlainPubKey.end())));
    }

    UniValue leaf0Obj(UniValue::VOBJ);
    leaf0Obj.push_back(Pair("leafHash", EncodeWireHash32(vault.leaf0Hash)));
    leaf0Obj.push_back(Pair("scriptHex", HexStr(vault.leaf0CtvScript.begin(), vault.leaf0CtvScript.end())));
    leaf0Obj.push_back(Pair("controlBlockHex", HexStr(vault.leaf0ControlBlock.begin(), vault.leaf0ControlBlock.end())));
    obj.push_back(Pair("leaf0Ctv", leaf0Obj));

    UniValue leaf1Obj(UniValue::VOBJ);
    leaf1Obj.push_back(Pair("leafHash", EncodeWireHash32(vault.leaf1Hash)));
    leaf1Obj.push_back(Pair("scriptHex", HexStr(vault.leaf1AdminScript.begin(), vault.leaf1AdminScript.end())));
    leaf1Obj.push_back(Pair("controlBlockHex", HexStr(vault.leaf1ControlBlock.begin(), vault.leaf1ControlBlock.end())));
    obj.push_back(Pair("leaf1Admin", leaf1Obj));

    UniValue payeesArr(UniValue::VARR);
    for (const auto& payee : vault.vPayees) {
        UniValue pObj(UniValue::VOBJ);
        CTxDestination dest;
        if (ExtractDestination(payee.scriptPubKey, dest)) {
            pObj.push_back(Pair("address", EncodeDestination(dest)));
        }
        pObj.push_back(Pair("scriptPubKey", HexStr(payee.scriptPubKey.begin(), payee.scriptPubKey.end())));
        pObj.push_back(Pair("shareBps", static_cast<int>(payee.nShareBps)));
        pObj.push_back(Pair("sharePct", strprintf("%.2f%%", static_cast<double>(payee.nShareBps) / 100.0)));
        payeesArr.push_back(pObj);
    }
    obj.push_back(Pair("payees", payeesArr));

    UniValue partsArr(UniValue::VARR);
    for (size_t i = 0; i < vault.participants.size(); ++i) {
        const auto& part = vault.participants[i];
        UniValue partObj(UniValue::VOBJ);
        partObj.push_back(Pair("index", static_cast<int>(i)));
        partObj.push_back(Pair("controlPubKey", HexStr(part.controlPubKey.begin(), part.controlPubKey.end())));
        partObj.push_back(Pair("xOnlyPubKey", HexStr(part.xOnlyPubKey.begin(), part.xOnlyPubKey.end())));
        partObj.push_back(Pair("shareBps", static_cast<int>(part.nShareBps)));
        CTxDestination payoutDest;
        if (ExtractDestination(part.payoutScript, payoutDest)) {
            partObj.push_back(Pair("payoutAddress", EncodeDestination(payoutDest)));
        }
        partObj.push_back(Pair("payoutScript", HexStr(part.payoutScript.begin(), part.payoutScript.end())));
        CTxDestination refundDest;
        if (ExtractDestination(part.refundScript, refundDest)) {
            partObj.push_back(Pair("refundAddress", EncodeDestination(refundDest)));
        }
        partObj.push_back(Pair("refundScript", HexStr(part.refundScript.begin(), part.refundScript.end())));
        partObj.push_back(Pair("refundAmountSat", static_cast<int64_t>(part.nRefundAmount)));
        partObj.push_back(Pair("refundAmount", ValueFromAmount(part.nRefundAmount)));
        partsArr.push_back(partObj);
    }
    obj.push_back(Pair("participants", partsArr));
    return obj;
}

struct TapscriptLeafToken {
    opcodetype op{OP_INVALIDOPCODE};
    std::vector<unsigned char> data;
};

bool ParseTapscriptSmallM(const TapscriptLeafToken& tok, uint16_t& mOut, size_t maxM)
{
    if (!tok.data.empty() || tok.op < OP_1 || tok.op > OP_16) {
        return false;
    }
    const int val = static_cast<int>(tok.op) - static_cast<int>(OP_1) + 1;
    if (val < 1 || static_cast<size_t>(val) > maxM) {
        return false;
    }
    mOut = static_cast<uint16_t>(val);
    return true;
}

bool ParseLeafXOnlyKey(const TapscriptLeafToken& tok, CXOnlyPubKey& pkOut, std::set<CXOnlyPubKey>& seen)
{
    if (tok.op != 32 || tok.data.size() != 32) {
        return false;
    }
    CXOnlyPubKey pk(tok.data);
    if (!pk.IsFullyValid() || !seen.insert(pk).second) {
        return false;
    }
    pkOut = pk;
    return true;
}

bool ParseAdminOrConsortiumLeaf(const std::vector<unsigned char>& leafBytes,
                                bool& fIsAdminTemplateOut,
                                uint16_t& nThresholdOut,
                                std::vector<CXOnlyPubKey>& vKeysOut,
                                bool& fRequireExactOut)
{
    fIsAdminTemplateOut = false;
    nThresholdOut = 0;
    vKeysOut.clear();
    fRequireExactOut = false;

    if (leafBytes.empty() || leafBytes.size() > dip3::MAX_PROTX_TAPSCRIPT_SIZE) {
        return false;
    }

    const CScript leaf(leafBytes.begin(), leafBytes.end());
    std::vector<TapscriptLeafToken> tokens;
    CScript::const_iterator pc = leaf.begin();
    while (pc < leaf.end()) {
        TapscriptLeafToken tok;
        if (!leaf.GetOp(pc, tok.op, tok.data)) {
            return false;
        }
        tokens.push_back(std::move(tok));
        if (tokens.size() > 32) {
            return false;
        }
    }
    if (tokens.empty()) {
        return false;
    }
    if (tokens.size() >= 2 &&
        (tokens[1].op == OP_CHECKSEQUENCEVERIFY || tokens[1].op == OP_CHECKLOCKTIMEVERIFY)) {
        return false;
    }

    std::set<CXOnlyPubKey> seenKeys;
    if (tokens[0].op == OP_FALSE && tokens[0].data.empty()) {
        static const unsigned char K_ADMIN_TAG[7] = {'K', 'T', 'P', 'R', 'O', 'T', 'X'};
        if (tokens.size() < 7 || tokens.size() > 6 + dip3::MAX_SHARED_MN_PAYEES) {
            return false;
        }
        if (tokens[1].op != OP_IF || !tokens[1].data.empty()) {
            return false;
        }
        if (tokens[2].op != 7 || tokens[2].data.size() != 7 ||
            std::memcmp(tokens[2].data.data(), K_ADMIN_TAG, 7) != 0) {
            return false;
        }
        if (!ParseTapscriptSmallM(tokens[3], nThresholdOut, dip3::MAX_SHARED_MN_PAYEES)) {
            return false;
        }
        if (tokens[tokens.size() - 2].op != OP_ENDIF || !tokens[tokens.size() - 2].data.empty() ||
            tokens[tokens.size() - 1].op != OP_FALSE || !tokens[tokens.size() - 1].data.empty()) {
            return false;
        }
        for (size_t i = 4; i < tokens.size() - 2; ++i) {
            CXOnlyPubKey pk;
            if (!ParseLeafXOnlyKey(tokens[i], pk, seenKeys)) {
                return false;
            }
            vKeysOut.push_back(pk);
        }
        if (vKeysOut.empty() || vKeysOut.size() > dip3::MAX_SHARED_MN_PAYEES || nThresholdOut > vKeysOut.size()) {
            return false;
        }
        fIsAdminTemplateOut = true;
        fRequireExactOut = false;
        return true;
    }

    if (tokens.size() < 2) {
        return false;
    }
    CXOnlyPubKey pk0;
    if (!ParseLeafXOnlyKey(tokens[0], pk0, seenKeys) || tokens[1].op != OP_CHECKSIG || !tokens[1].data.empty()) {
        return false;
    }
    vKeysOut.push_back(pk0);
    if (tokens.size() == 2) {
        nThresholdOut = 1;
        fIsAdminTemplateOut = false;
        fRequireExactOut = false;
        return true;
    }
    if ((tokens.size() % 2) != 0 || tokens.size() < 4 || tokens.size() > 2 * dip3::MAX_SHARED_MN_PAYEES + 2) {
        return false;
    }
    for (size_t i = 2; i < tokens.size() - 2; i += 2) {
        CXOnlyPubKey pk;
        if (!ParseLeafXOnlyKey(tokens[i], pk, seenKeys) ||
            tokens[i + 1].op != OP_CHECKSIGADD || !tokens[i + 1].data.empty()) {
            return false;
        }
        vKeysOut.push_back(pk);
    }
    if (vKeysOut.size() > dip3::MAX_SHARED_MN_PAYEES ||
        !ParseTapscriptSmallM(tokens[tokens.size() - 2], nThresholdOut, dip3::MAX_SHARED_MN_PAYEES) ||
        nThresholdOut > vKeysOut.size()) {
        return false;
    }
    const TapscriptLeafToken& tail = tokens.back();
    if (!tail.data.empty() || (tail.op != OP_NUMEQUAL && tail.op != OP_GREATERTHANOREQUAL)) {
        return false;
    }
    fIsAdminTemplateOut = false;
    fRequireExactOut = (tail.op == OP_NUMEQUAL);
    return true;
}

#ifdef ENABLE_WALLET
bool LookupWalletSigningKey(const std::string& strSigner, CKey& keyOut, CPubKey& pubKeyOut, std::string& strErr)
{
    if (!pwalletMain) {
        strErr = "Wallet is not available";
        return false;
    }
    EnsureWalletIsUnlocked();
    LOCK(pwalletMain->cs_wallet);

    std::vector<CKeyID> candidateIds;
    if (IsHex(strSigner)) {
        const std::vector<unsigned char> raw = ParseHex(strSigner);
        if (raw.size() == 33) {
            const CPubKey pk(raw);
            if (!pk.IsCompressed() || !pk.IsFullyValid()) {
                strErr = "Invalid 33-byte compressed signer public key";
                return false;
            }
            candidateIds.push_back(pk.GetID());
        } else if (raw.size() == 32) {
            std::vector<unsigned char> rawEven(33), rawOdd(33);
            rawEven[0] = 0x02;
            rawOdd[0] = 0x03;
            std::memcpy(rawEven.data() + 1, raw.data(), 32);
            std::memcpy(rawOdd.data() + 1, raw.data(), 32);
            const CPubKey pkEven(rawEven), pkOdd(rawOdd);
            if (pkEven.IsFullyValid()) {
                candidateIds.push_back(pkEven.GetID());
            }
            if (pkOdd.IsFullyValid()) {
                candidateIds.push_back(pkOdd.GetID());
            }
        }
    }

    if (candidateIds.empty()) {
        const CTxDestination dest = DecodeDestination(strSigner);
        if (const CKeyID* pKeyId = boost::get<CKeyID>(&dest)) {
            candidateIds.push_back(*pKeyId);
        } else if (const WitnessV0KeyHash* pWkh = boost::get<WitnessV0KeyHash>(&dest)) {
            candidateIds.push_back(CKeyID(*pWkh));
        } else {
            strErr = "Signer must be a 33-byte compressed pubkey hex, 32-byte x-only pubkey hex, or wallet key address";
            return false;
        }
    }

    for (const CKeyID& keyId : candidateIds) {
        CKey k;
        if (pwalletMain->GetKey(keyId, k)) {
            const CPubKey derived = k.GetPubKey();
            if (derived.IsCompressed() && derived.IsFullyValid()) {
                keyOut = std::move(k);
                pubKeyOut = derived;
                return true;
            }
        }
    }

    strErr = "Signing key not found in wallet";
    return false;
}
#endif // ENABLE_WALLET

bool ApplyOptionalTapTweak(const UniValue& merkleArg,
                           musig2::KeyAggCache& cache,
                           CXOnlyPubKey& tweakedOut,
                           bool& parityOut,
                           bool& fTweakedOut,
                           std::string& strErr)
{
    fTweakedOut = false;
    parityOut = false;
    if (merkleArg.isNull()) {
        return true;
    }
    if (!merkleArg.isStr()) {
        strErr = "merkle_root must be a 32-byte hex hash, 'taproot_keypath', or empty";
        return false;
    }
    const std::string s = merkleArg.get_str();
    if (s.empty() || ToLowerAscii(s) == "none") {
        return true;
    }
    const std::string lower = ToLowerAscii(s);
    if (lower == "taptweak" || lower == "taproot_keypath" || lower == "keypath_only") {
        if (!musig2::ApplyTapTweak(cache, nullptr, tweakedOut, &parityOut)) {
            strErr = "Failed to apply BIP-341 keypath-only TapTweak";
            return false;
        }
        fTweakedOut = true;
        return true;
    }
    const uint256 merkleRoot = ParseWireHash32(merkleArg, "merkle_root");
    if (!musig2::ApplyTapTweak(cache, &merkleRoot, tweakedOut, &parityOut)) {
        strErr = "Failed to apply BIP-341 TapTweak with merkle_root";
        return false;
    }
    fTweakedOut = true;
    return true;
}

std::vector<size_t> ComputeKeySortPermutation(const std::vector<CPubKey>& pubkeys)
{
    std::vector<size_t> perm(pubkeys.size());
    std::iota(perm.begin(), perm.end(), size_t{0});
    std::stable_sort(perm.begin(), perm.end(), [&](size_t a, size_t b) {
        return std::lexicographical_compare(pubkeys[a].begin(), pubkeys[a].end(),
                                            pubkeys[b].begin(), pubkeys[b].end());
    });
    return perm;
}

UniValue HandleSharedMnCreateOrVerify(const JSONRPCRequest& request, bool fVerify)
{
    const size_t minParams = fVerify ? 6 : 5;
    if (request.params.size() < minParams) {
        throw JSONRPCError(RPC_INVALID_PARAMETER,
                           fVerify
                               ? "sharedmn verify_vault <mode> <csv_lock> <admin_m> <participants_json> <expected_taproot_address> (<collateral_amount>) (<refund_fee_sat>)"
                               : "sharedmn create_vault <mode> <csv_lock> <admin_m> <participants_json> (<collateral_amount>) (<refund_fee_sat>)");
    }

    const sharedmn::VaultMode mode = ParseVaultModeArg(request.params[1]);
    const uint32_t csvLock = ParseCsvLockArg(request.params[2]);
    const std::vector<sharedmn::SharedMNParticipant> participants = ParseParticipantsJSON(request.params[4]);
    const uint16_t adminM = ParseAdminMArg(request.params[3], participants.size());

    size_t nextIdx = 5;
    std::string expectedAddr;
    if (fVerify) {
        if (!request.params[nextIdx].isStr() || request.params[nextIdx].get_str().empty()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "expected_taproot_address must be a non-empty Taproot address string");
        }
        expectedAddr = request.params[nextIdx].get_str();
        ++nextIdx;
    }

    const CAmount collateralAmount = (request.params.size() > nextIdx && !request.params[nextIdx].isNull())
        ? ParseCollateralAmountArg(request.params[nextIdx])
        : ResolveDefaultCollateralAmount();
    ++nextIdx;

    const CAmount refundFeeSat = (request.params.size() > nextIdx && !request.params[nextIdx].isNull())
        ? ParseRefundFeeArg(request.params[nextIdx])
        : dip3::DEFAULT_CTV_REFUND_FEE;

    sharedmn::SharedMNVault vault;
    std::string strErr;
    if (!sharedmn::DeriveSharedMNVault(mode, csvLock, adminM, collateralAmount, refundFeeSat, participants, vault, strErr)) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strErr);
    }

    UniValue obj = VaultToJSON(vault);
    if (fVerify) {
        bool valid = true;
        if (!expectedAddr.empty()) {
            const CTxDestination decoded = DecodeDestination(expectedAddr);
            const WitnessV1Taproot expectedTapDest(vault.outputPubKey);
            const bool matched = (vault.taprootAddress == expectedAddr) &&
                                 IsValidDestination(decoded) &&
                                 (GetScriptForDestination(decoded) == GetScriptForDestination(expectedTapDest));
            obj.push_back(Pair("expectedTaprootAddress", expectedAddr));
            obj.push_back(Pair("addressMatched", matched));
            if (!matched) {
                valid = false;
                obj.push_back(Pair("error", "Derived Taproot vault address does not match expected_taproot_address"));
            }
        }
        obj.push_back(Pair("valid", valid));
    }
    return obj;
}

UniValue HandleSharedMnSignProTxLeaf(const JSONRPCRequest& request)
{
    if (request.params.size() < 4) {
        throw JSONRPCError(RPC_INVALID_PARAMETER,
                           "sharedmn sign_protx_leaf <sign_hash_hex> <leaf_script_hex> <control_block_hex> (<signer_pubkey_or_addr>) (<existing_sigs_json>)");
    }

    const uint256 signHash = ParseWireHash32(request.params[1], "sign_hash_hex");
    const std::vector<unsigned char> leafBytes = ParseHexV(request.params[2], "leaf_script_hex");
    const std::vector<unsigned char> controlBlock = ParseHexV(request.params[3], "control_block_hex");

    if (leafBytes.empty() || leafBytes.size() > dip3::MAX_PROTX_TAPSCRIPT_SIZE) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "leaf_script_hex exceeds maximum ProTx Tapscript size");
    }
    if (controlBlock.size() < 33 || controlBlock.size() > dip3::MAX_PROTX_CONTROL_BLOCK_SIZE ||
        ((controlBlock.size() - 33) % 32) != 0 || (controlBlock[0] & 0xfe) != 0xc0 ||
        !CXOnlyPubKey(&controlBlock[1], 32).IsFullyValid()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid Taproot leaf control block");
    }

    bool fIsAdminTemplate = false;
    bool fRequireExactCount = false;
    uint16_t nThreshold = 0;
    std::vector<CXOnlyPubKey> vKeys;
    if (!ParseAdminOrConsortiumLeaf(leafBytes, fIsAdminTemplate, nThreshold, vKeys, fRequireExactCount)) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "leaf_script_hex is not a valid KTIP-0013 KTPROTX or OP_CHECKSIGADD Tapscript leaf");
    }

    const CScript leafScript(leafBytes.begin(), leafBytes.end());
    const uint256 leafHash = ComputeTapLeafHash(0xc0, leafScript);
    const uint256 msgHash = dip3::ComputeProTxTapscriptSigHash(leafHash, signHash);

    std::vector<std::vector<unsigned char>> vchSigs(vKeys.size());
    if (request.params.size() > 5 && !request.params[5].isNull() &&
        !(request.params[5].isStr() && request.params[5].get_str().empty())) {
        const UniValue sigArr = ParseJsonArg(request.params[5], "existing_sigs_json", /*requireArray=*/true);
        if (sigArr.size() != vKeys.size()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER,
                               strprintf("existing_sigs_json length (%u) must match leaf signer count (%u)",
                                         static_cast<unsigned>(sigArr.size()), static_cast<unsigned>(vKeys.size())));
        }
        for (size_t i = 0; i < sigArr.size(); ++i) {
            if (!sigArr[i].isStr()) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("existing_sigs_json[%u] must be a hex string", static_cast<unsigned>(i)));
            }
            const std::string& hexSig = sigArr[i].get_str();
            if (hexSig.empty()) {
                continue;
            }
            if (hexSig.size() != 128 || !IsHex(hexSig)) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("existing_sigs_json[%u] must be empty or 64-byte hex Schnorr signature", static_cast<unsigned>(i)));
            }
            const std::vector<unsigned char> sigBytes = ParseHex(hexSig);
            if (!vKeys[i].VerifySchnorr(msgHash, sigBytes)) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("existing_sigs_json[%u] failed Schnorr verification for leaf signer slot %u",
                                                                    static_cast<unsigned>(i), static_cast<unsigned>(i)));
            }
            vchSigs[i] = sigBytes;
        }
    }

    int signedSlot = -1;
    const std::string strSigner = (request.params.size() > 4 && !request.params[4].isNull()) ? request.params[4].get_str() : "";
    if (!strSigner.empty()) {
#ifndef ENABLE_WALLET
        throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not compiled");
#else
        CKey secKey;
        CPubKey signerPubKey;
        std::string strErr;
        if (!LookupWalletSigningKey(strSigner, secKey, signerPubKey, strErr)) {
            throw JSONRPCError(RPC_WALLET_ERROR, strErr);
        }
        const CXOnlyPubKey signerXOnly(signerPubKey);
        for (size_t i = 0; i < vKeys.size(); ++i) {
            if (vKeys[i] == signerXOnly) {
                signedSlot = static_cast<int>(i);
                break;
            }
        }
        if (signedSlot < 0) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Wallet signer key is not present in the ProTx Tapscript leaf");
        }
        std::vector<unsigned char> newSig;
        if (!secKey.SignSchnorr(msgHash, newSig) || newSig.size() != 64 || !signerXOnly.VerifySchnorr(msgHash, newSig)) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "Failed to produce valid BIP-340 Schnorr signature for ProTx Tapscript leaf");
        }
        vchSigs[static_cast<size_t>(signedSlot)] = std::move(newSig);
#endif
    }

    size_t nSigned = 0;
    UniValue pubkeysArr(UniValue::VARR);
    UniValue sigsArr(UniValue::VARR);
    for (size_t i = 0; i < vKeys.size(); ++i) {
        pubkeysArr.push_back(HexStr(vKeys[i].begin(), vKeys[i].end()));
        if (!vchSigs[i].empty()) {
            if (vchSigs[i].size() != 64 || !vKeys[i].VerifySchnorr(msgHash, vchSigs[i])) {
                throw JSONRPCError(RPC_INTERNAL_ERROR, "Leaf signature slot failed self-check");
            }
            ++nSigned;
            sigsArr.push_back(HexStr(vchSigs[i].begin(), vchSigs[i].end()));
        } else {
            sigsArr.push_back("");
        }
    }

    const bool fComplete = fRequireExactCount ? (nSigned == nThreshold) : (nSigned >= nThreshold);

    UniValue tapAuthObj(UniValue::VOBJ);
    tapAuthObj.push_back(Pair("leafScript", HexStr(leafBytes.begin(), leafBytes.end())));
    tapAuthObj.push_back(Pair("controlBlock", HexStr(controlBlock.begin(), controlBlock.end())));
    tapAuthObj.push_back(Pair("signatures", sigsArr));

    UniValue res(UniValue::VOBJ);
    res.push_back(Pair("signHash", EncodeWireHash32(signHash)));
    res.push_back(Pair("leafHash", EncodeWireHash32(leafHash)));
    res.push_back(Pair("msgHash", EncodeWireHash32(msgHash)));
    res.push_back(Pair("isAdminTemplate", fIsAdminTemplate));
    res.push_back(Pair("threshold", static_cast<int>(nThreshold)));
    res.push_back(Pair("requireExactCount", fRequireExactCount));
    res.push_back(Pair("signedSlot", signedSlot));
    res.push_back(Pair("signedCount", static_cast<int>(nSigned)));
    res.push_back(Pair("complete", fComplete));
    res.push_back(Pair("pubkeys", pubkeysArr));
    res.push_back(Pair("signatures", sigsArr));
    res.push_back(Pair("tapscriptAuth", tapAuthObj));
    return res;
}

UniValue HandleSharedMnBuildCtvExit(const JSONRPCRequest& request)
{
    if (request.params.size() < 5) {
        throw JSONRPCError(RPC_INVALID_PARAMETER,
                           "sharedmn build_ctv_exit <col_txid> <col_vout> <csv_lock> [<admin_m>] <participants_json> (<refund_fee_sat>) (<sign_with_wallet>) (<collateral_amount>) (<mode>)");
    }

    const uint256 colHash = ParseHashV(request.params[1], "col_txid");
    const int64_t colVout64 = ParseInt64Arg(request.params[2], "col_vout");
    if (colVout64 < 0 || colVout64 > std::numeric_limits<uint32_t>::max()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "col_vout must be a non-negative 32-bit integer");
    }
    const COutPoint collateralOutpoint(colHash, static_cast<uint32_t>(colVout64));
    const uint32_t csvLock = ParseCsvLockArg(request.params[3]);

    size_t idx = 4;
    bool hasExplicitAdminM = !IsJsonArrayArg(request.params[4]);
    UniValue adminMVal = NullUniValue;
    if (hasExplicitAdminM) {
        adminMVal = request.params[4];
        ++idx;
    }
    if (request.params.size() <= idx) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Missing participants_json");
    }
    const std::vector<sharedmn::SharedMNParticipant> participants = ParseParticipantsJSON(request.params[idx++]);
    uint16_t adminM = hasExplicitAdminM ? ParseAdminMArg(adminMVal, participants.size())
                                        : static_cast<uint16_t>(participants.size());

    const CAmount refundFeeSat = (request.params.size() > idx && !request.params[idx].isNull())
        ? ParseRefundFeeArg(request.params[idx])
        : dip3::DEFAULT_CTV_REFUND_FEE;
    ++idx;

    const bool fSignWithWallet = (request.params.size() > idx && !request.params[idx].isNull())
        ? ParseBoolArg(request.params[idx], "sign_with_wallet")
        : true;
    ++idx;

    bool hasExplicitCollateral = (request.params.size() > idx && !request.params[idx].isNull());
    CAmount collateralAmount = hasExplicitCollateral ? ParseCollateralAmountArg(request.params[idx]) : 0;
    ++idx;

    bool hasExplicitMode = (request.params.size() > idx && !request.params[idx].isNull());
    sharedmn::VaultMode mode = hasExplicitMode ? ParseVaultModeArg(request.params[idx]) : sharedmn::VaultMode::TRUSTLESS;

    // Auto-detect on-chain coin amount and mode (TRUSTLESS vs CONSORTIUM) when UTXO is available
    Coin coin;
    bool fFoundCoin = false;
    {
        LOCK(cs_main);
        if (pcoinsTip && pcoinsTip->GetCoin(collateralOutpoint, coin) && !coin.IsSpent()) {
            fFoundCoin = true;
        }
    }
    if (!fFoundCoin && !hasExplicitAdminM) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "admin_m is required when collateral UTXO is not available on-chain");
    }
    if (!hasExplicitCollateral) {
        collateralAmount = fFoundCoin ? coin.out.nValue : ResolveDefaultCollateralAmount();
    } else if (fFoundCoin && coin.out.nValue != collateralAmount) {
        throw JSONRPCError(RPC_INVALID_PARAMETER,
                           strprintf("Provided collateral_amount (%lld) differs from on-chain UTXO value (%lld)",
                                     static_cast<long long>(collateralAmount), static_cast<long long>(coin.out.nValue)));
    }

    sharedmn::SharedMNVault vault;
    std::string strErr;
    if (!sharedmn::DeriveSharedMNVault(mode, csvLock, adminM, collateralAmount, refundFeeSat, participants, vault, strErr)) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strErr);
    }

    if (fFoundCoin && coin.out.scriptPubKey != vault.taprootScriptPubKey) {
        bool fMatchedOnChain = false;
        std::vector<sharedmn::VaultMode> modesToTry{mode};
        if (!hasExplicitMode) {
            modesToTry.push_back(mode == sharedmn::VaultMode::TRUSTLESS ? sharedmn::VaultMode::CONSORTIUM : sharedmn::VaultMode::TRUSTLESS);
        }
        std::vector<uint16_t> adminMsToTry;
        if (hasExplicitAdminM) {
            adminMsToTry.push_back(adminM);
        } else {
            for (uint16_t candM = 1; candM <= static_cast<uint16_t>(participants.size()); ++candM) {
                adminMsToTry.push_back(candM);
            }
        }
        for (const sharedmn::VaultMode candMode : modesToTry) {
            for (const uint16_t candM : adminMsToTry) {
                sharedmn::SharedMNVault candVault;
                std::string candErr;
                if (sharedmn::DeriveSharedMNVault(candMode, csvLock, candM, collateralAmount, refundFeeSat, participants, candVault, candErr) &&
                    candVault.taprootScriptPubKey == coin.out.scriptPubKey) {
                    vault = std::move(candVault);
                    fMatchedOnChain = true;
                    break;
                }
            }
            if (fMatchedOnChain) break;
        }
        if (!fMatchedOnChain) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Derived vault scriptPubKey does not match on-chain collateral UTXO");
        }
    }

    const CKeyStore* pKeyStore = nullptr;
    if (fSignWithWallet) {
#ifndef ENABLE_WALLET
        throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not compiled");
#else
        if (!pwalletMain) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not available");
        }
        EnsureWalletIsUnlocked();
        pKeyStore = pwalletMain;
#endif
    }

    CMutableTransaction exitTx;
    bool fSigned = false;
    {
#ifdef ENABLE_WALLET
        if (pwalletMain) {
            LOCK(pwalletMain->cs_wallet);
            if (!sharedmn::BuildCtvRefundExitTransaction(vault, collateralOutpoint, pKeyStore, exitTx, fSigned, strErr)) {
                throw JSONRPCError(fSignWithWallet ? RPC_WALLET_ERROR : RPC_INVALID_PARAMETER, strErr);
            }
        } else
#endif
        {
            if (!sharedmn::BuildCtvRefundExitTransaction(vault, collateralOutpoint, nullptr, exitTx, fSigned, strErr)) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, strErr);
            }
        }
    }

    const CTransaction txFinal(exitTx);
    UniValue outputsArr(UniValue::VARR);
    for (const CTxOut& out : txFinal.vout) {
        UniValue outObj(UniValue::VOBJ);
        CTxDestination dest;
        if (ExtractDestination(out.scriptPubKey, dest)) {
            outObj.push_back(Pair("address", EncodeDestination(dest)));
        }
        outObj.push_back(Pair("scriptPubKey", HexStr(out.scriptPubKey.begin(), out.scriptPubKey.end())));
        outObj.push_back(Pair("amountSat", static_cast<int64_t>(out.nValue)));
        outObj.push_back(Pair("amount", ValueFromAmount(out.nValue)));
        outputsArr.push_back(outObj);
    }

    UniValue res(UniValue::VOBJ);
    res.push_back(Pair("mode", vault.mode == sharedmn::VaultMode::TRUSTLESS ? "trustless" : "consortium"));
    res.push_back(Pair("txid", txFinal.GetHash().ToString()));
    res.push_back(Pair("hex", EncodeHexTx(txFinal)));
    res.push_back(Pair("signed", fSigned));
    res.push_back(Pair("collateralHash", colHash.ToString()));
    res.push_back(Pair("collateralIndex", static_cast<int>(collateralOutpoint.n)));
    res.push_back(Pair("taprootAddress", vault.taprootAddress));
    res.push_back(Pair("taprootScriptPubKey", HexStr(vault.taprootScriptPubKey.begin(), vault.taprootScriptPubKey.end())));
    res.push_back(Pair("csvLock", static_cast<int64_t>(vault.nCsvLock)));
    res.push_back(Pair("refundFeeSat", static_cast<int64_t>(vault.nRefundFeeSat)));
    res.push_back(Pair("ctvRefundHash", EncodeWireHash32(vault.ctvRefundHash)));
    res.push_back(Pair("outputs", outputsArr));
    return res;
}

UniValue TxOutputsToJSON(const CTransaction& tx)
{
    UniValue outputsArr(UniValue::VARR);
    for (const CTxOut& out : tx.vout) {
        UniValue outObj(UniValue::VOBJ);
        CTxDestination dest;
        if (ExtractDestination(out.scriptPubKey, dest)) {
            outObj.push_back(Pair("address", EncodeDestination(dest)));
        }
        outObj.push_back(Pair("scriptPubKey", HexStr(out.scriptPubKey.begin(), out.scriptPubKey.end())));
        outObj.push_back(Pair("amountSat", static_cast<int64_t>(out.nValue)));
        outObj.push_back(Pair("amount", ValueFromAmount(out.nValue)));
        outputsArr.push_back(outObj);
    }
    return outputsArr;
}

UniValue HandleSharedMnBuildCoopExit(const JSONRPCRequest& request)
{
    if (request.params.size() < 6 || request.params.size() > 8) {
        throw JSONRPCError(RPC_INVALID_PARAMETER,
                           "sharedmn build_coop_exit <col_txid> <col_vout> <csv_lock> <admin_m> <participants_json> (<refund_fee_sat>) (<collateral_amount>)");
    }

    const uint256 colHash = ParseHashV(request.params[1], "col_txid");
    const int64_t colVout64 = ParseInt64Arg(request.params[2], "col_vout");
    if (colVout64 < 0 || colVout64 > std::numeric_limits<uint32_t>::max()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "col_vout must be a non-negative 32-bit integer");
    }
    const COutPoint collateralOutpoint(colHash, static_cast<uint32_t>(colVout64));
    const uint32_t csvLock = ParseCsvLockArg(request.params[3]);
    const std::vector<sharedmn::SharedMNParticipant> participants = ParseParticipantsJSON(request.params[5]);
    const uint16_t adminM = ParseAdminMArg(request.params[4], participants.size());
    const CAmount refundFeeSat = (request.params.size() > 6 && !request.params[6].isNull())
        ? ParseRefundFeeArg(request.params[6])
        : dip3::DEFAULT_CTV_REFUND_FEE;
    const bool hasExplicitCollateral = (request.params.size() > 7 && !request.params[7].isNull());

    Coin coin;
    bool fFoundCoin = false;
    {
        LOCK(cs_main);
        if (pcoinsTip && pcoinsTip->GetCoin(collateralOutpoint, coin) && !coin.IsSpent()) {
            fFoundCoin = true;
        }
    }
    if (!fFoundCoin) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Collateral UTXO not found or already spent on-chain");
    }
    const CAmount collateralAmount = hasExplicitCollateral ? ParseCollateralAmountArg(request.params[7]) : coin.out.nValue;
    if (collateralAmount != coin.out.nValue) {
        throw JSONRPCError(RPC_INVALID_PARAMETER,
                           strprintf("Provided collateral_amount (%lld) differs from on-chain UTXO value (%lld)",
                                     static_cast<long long>(collateralAmount), static_cast<long long>(coin.out.nValue)));
    }

    sharedmn::SharedMNVault vault;
    std::string strErr;
    if (!sharedmn::DeriveSharedMNVault(sharedmn::VaultMode::TRUSTLESS, csvLock, adminM, collateralAmount, refundFeeSat,
                                       participants, vault, strErr)) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strErr);
    }
    if (coin.out.scriptPubKey != vault.taprootScriptPubKey) {
        throw JSONRPCError(RPC_INVALID_PARAMETER,
                           "Derived trustless vault scriptPubKey does not match on-chain collateral UTXO "
                           "(check csv_lock, admin_m, participants, refund_fee_sat; consortium vaults have no cooperative key path)");
    }

    CMutableTransaction coopTx;
    uint256 keyPathSigHash;
    if (!sharedmn::BuildCoopExitTransaction(vault, collateralOutpoint, coopTx, keyPathSigHash, strErr)) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strErr);
    }

    const CTransaction txUnsigned(coopTx);
    UniValue musigPks(UniValue::VARR);
    for (const CPubKey& pk : vault.musig2SortedPubKeys) {
        musigPks.push_back(HexStr(pk.begin(), pk.end()));
    }

    UniValue res(UniValue::VOBJ);
    res.push_back(Pair("mode", "trustless"));
    res.push_back(Pair("txid", txUnsigned.GetHash().ToString()));
    res.push_back(Pair("hex", EncodeHexTx(txUnsigned)));
    res.push_back(Pair("keyPathMsgHash", EncodeWireHash32(keyPathSigHash)));
    res.push_back(Pair("merkleRoot", EncodeWireHash32(vault.merkleRoot)));
    res.push_back(Pair("musig2PubKeys", musigPks));
    res.push_back(Pair("requiredSigners", static_cast<int>(vault.musig2SortedPubKeys.size())));
    res.push_back(Pair("collateralHash", colHash.ToString()));
    res.push_back(Pair("collateralIndex", static_cast<int>(collateralOutpoint.n)));
    res.push_back(Pair("collateralAmountSat", static_cast<int64_t>(collateralAmount)));
    res.push_back(Pair("taprootAddress", vault.taprootAddress));
    res.push_back(Pair("feeSat", static_cast<int64_t>(vault.nRefundFeeSat)));
    res.push_back(Pair("outputs", TxOutputsToJSON(txUnsigned)));
    return res;
}

UniValue HandleSharedMnFinalizeCoopExit(const JSONRPCRequest& request)
{
    if (request.params.size() != 3) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "sharedmn finalize_coop_exit <tx_hex> <signature64_hex>");
    }
    if (!request.params[1].isStr()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "tx_hex must be a hex string");
    }
    CTransaction txDecoded;
    if (!DecodeHexTx(txDecoded, request.params[1].get_str(), true)) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "TX decode failed");
    }
    const std::vector<unsigned char> sig = ParseHexV(request.params[2], "signature64_hex");
    if (sig.size() != 64) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "signature64_hex must be a 64-byte BIP-340 Schnorr signature");
    }
    if (txDecoded.vin.size() != 1) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Cooperative exit transaction must have exactly one input");
    }

    Coin coin;
    {
        LOCK2(cs_main, mempool.cs);
        if (!pcoinsTip) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "Coins view not available");
        }
        CCoinsViewMemPool viewMempool(pcoinsTip, mempool);
        if (!viewMempool.GetCoin(txDecoded.vin[0].prevout, coin) || coin.IsSpent() ||
            mempool.isSpent(txDecoded.vin[0].prevout)) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Collateral UTXO not found or already spent");
        }
    }

    CMutableTransaction finalTx;
    std::string strErr;
    if (!sharedmn::FinalizeCoopExitTransaction(CMutableTransaction(txDecoded), coin.out, sig, finalTx, strErr)) {
        throw JSONRPCError(RPC_VERIFY_ERROR, strErr);
    }

    const CTransaction txFinal(finalTx);
    UniValue res(UniValue::VOBJ);
    res.push_back(Pair("txid", txFinal.GetHash().ToString()));
    res.push_back(Pair("hex", EncodeHexTx(txFinal)));
    res.push_back(Pair("verified", true));
    res.push_back(Pair("outputs", TxOutputsToJSON(txFinal)));
    return res;
}

const char* OfferSourceToString(sharedmn::OfferSource source)
{
    switch (source) {
    case sharedmn::OfferSource::LOCAL: return "local";
    case sharedmn::OfferSource::IMPORTED: return "imported";
    case sharedmn::OfferSource::P2P: return "p2p";
    }
    return "unknown";
}

const char* OfferAddResultToString(sharedmn::OfferAddResult res)
{
    switch (res) {
    case sharedmn::OfferAddResult::ADDED: return "added";
    case sharedmn::OfferAddResult::REPLACED: return "replaced";
    case sharedmn::OfferAddResult::DUPLICATE: return "duplicate";
    case sharedmn::OfferAddResult::STALE: return "stale";
    case sharedmn::OfferAddResult::POOL_FULL: return "pool_full";
    case sharedmn::OfferAddResult::TRANSIENT: return "transient";
    case sharedmn::OfferAddResult::INVALID: return "invalid";
    }
    return "unknown";
}

bool IsOfferCoordinatorMine(const sharedmn::CSharedMNOffer& offer)
{
#ifdef ENABLE_WALLET
    if (pwalletMain) {
        LOCK(pwalletMain->cs_wallet);
        return pwalletMain->HaveKey(offer.coordinatorPubKey.GetID());
    }
#endif
    return false;
}

bool IsJoinRequestMine(const sharedmn::CSharedMNJoinRequest& req)
{
#ifdef ENABLE_WALLET
    if (pwalletMain) {
        LOCK(pwalletMain->cs_wallet);
        if (pwalletMain->HaveKey(req.fundsPubKey.GetID()) || pwalletMain->HaveKey(req.participantPubKey.GetID())) {
            return true;
        }
    }
#endif
    return false;
}

bool IsJoinRequestForMyOffer(const sharedmn::CSharedMNJoinRequest& req)
{
    sharedmn::COfferEntry offerEntry;
    if (!sharedmn::g_sharedMNOffers.GetOffer(req.offerId, offerEntry)) {
        return false;
    }
    return IsOfferCoordinatorMine(offerEntry.offer);
}

CAmount LookupOfferFundsAmountSat(const sharedmn::CSharedMNOffer& offer)
{
    LOCK(cs_main);
    if (pcoinsTip) {
        Coin coin;
        if (pcoinsTip->GetCoin(offer.fundsOutpoint, coin) && !coin.IsSpent()) {
            return coin.out.nValue;
        }
    }
    return offer.GetCoordinatorShareAmount();
}

UniValue OfferEntryToJSON(const sharedmn::COfferEntry& entry, int64_t nNow)
{
    const sharedmn::CSharedMNOffer& offer = entry.offer;
    const int64_t nSpacing = std::max<int64_t>(1, Params().GetConsensus().nTargetSpacing);
    const bool fCsvTime = (offer.nCsvLock & CTxIn::SEQUENCE_LOCKTIME_TYPE_FLAG) != 0;
    const uint32_t csvUnits = offer.nCsvLock & CTxIn::SEQUENCE_LOCKTIME_MASK;
    const double csvDays = fCsvTime
        ? (static_cast<double>(csvUnits) * 512.0 / 86400.0)
        : (static_cast<double>(csvUnits) * static_cast<double>(nSpacing) / 86400.0);
    const uint256 offerId = offer.GetId();
    const CAmount nFundsAmountSat = LookupOfferFundsAmountSat(offer);

    UniValue obj(UniValue::VOBJ);
    obj.push_back(Pair("offerId", offerId.ToString()));
    obj.push_back(Pair("version", static_cast<int>(offer.nVersion)));
    obj.push_back(Pair("source", OfferSourceToString(entry.source)));
    obj.push_back(Pair("isMine", IsOfferCoordinatorMine(offer)));
    obj.push_back(Pair("coordinatorPubKey", HexStr(offer.coordinatorPubKey.begin(), offer.coordinatorPubKey.end())));
    obj.push_back(Pair("mode", "trustless"));
    obj.push_back(Pair("csvLock", static_cast<int64_t>(offer.nCsvLock)));
    obj.push_back(Pair("csvLockType", fCsvTime ? "time" : "blocks"));
    obj.push_back(Pair("csvLockDays", csvDays));
    obj.push_back(Pair("adminM", static_cast<int>(offer.nAdminThreshold)));
    obj.push_back(Pair("collateralAmountSat", static_cast<int64_t>(offer.nCollateral)));
    obj.push_back(Pair("collateralAmount", ValueFromAmount(offer.nCollateral)));
    obj.push_back(Pair("refundFeeSat", static_cast<int64_t>(offer.nRefundFeeSat)));
    obj.push_back(Pair("totalSlots", static_cast<int>(offer.GetTotalSlots())));
    obj.push_back(Pair("openSlots", static_cast<int>(offer.nOpenSlots)));
    obj.push_back(Pair("joinRequestCount", static_cast<int>(sharedmn::g_sharedMNOffers.GetJoinRequestCountForOffer(offerId))));
    UniValue slots(UniValue::VARR);
    for (size_t i = 0; i < offer.vSlotShareBps.size(); ++i) {
        const CAmount slotAmt = offer.GetSlotAmount(i);
        UniValue s(UniValue::VOBJ);
        s.push_back(Pair("slot", static_cast<int>(i)));
        s.push_back(Pair("role", i == 0 ? "coordinator" : "co-owner"));
        s.push_back(Pair("shareBps", static_cast<int>(offer.vSlotShareBps[i])));
        s.push_back(Pair("sharePct", strprintf("%.2f%%", static_cast<double>(offer.vSlotShareBps[i]) / 100.0)));
        s.push_back(Pair("amountSat", static_cast<int64_t>(slotAmt)));
        s.push_back(Pair("amount", ValueFromAmount(slotAmt)));
        slots.push_back(s);
    }
    obj.push_back(Pair("slots", slots));
    obj.push_back(Pair("createdTime", offer.nCreatedTime));
    obj.push_back(Pair("expiresAt", offer.nExpiresAt));
    obj.push_back(Pair("expiresInSecs", std::max<int64_t>(0, offer.nExpiresAt - nNow)));
    obj.push_back(Pair("fundsTxid", offer.fundsOutpoint.hash.ToString()));
    obj.push_back(Pair("fundsVout", static_cast<int>(offer.fundsOutpoint.n)));
    obj.push_back(Pair("fundsAmountSat", static_cast<int64_t>(nFundsAmountSat)));
    obj.push_back(Pair("fundsAmount", ValueFromAmount(nFundsAmountSat)));
    obj.push_back(Pair("contact", offer.strContact));
    obj.push_back(Pair("firstSeen", entry.nFirstSeen));
    return obj;
}

UniValue JoinRequestEntryToJSON(const sharedmn::CJoinRequestEntry& entry, int64_t nNow)
{
    const sharedmn::CSharedMNJoinRequest& req = entry.request;
    int shareBps = 0;
    CAmount slotAmountSat = 0;
    sharedmn::COfferEntry offerEntry;
    if (sharedmn::g_sharedMNOffers.GetOffer(req.offerId, offerEntry) &&
        req.nSlotIndex < offerEntry.offer.vSlotShareBps.size()) {
        shareBps = static_cast<int>(offerEntry.offer.vSlotShareBps[req.nSlotIndex]);
        slotAmountSat = offerEntry.offer.GetSlotAmount(req.nSlotIndex);
    }

    UniValue obj(UniValue::VOBJ);
    obj.push_back(Pair("joinId", req.GetId().ToString()));
    obj.push_back(Pair("offerId", req.offerId.ToString()));
    obj.push_back(Pair("slotIndex", static_cast<int>(req.nSlotIndex)));
    obj.push_back(Pair("shareBps", shareBps));
    obj.push_back(Pair("slotAmountSat", static_cast<int64_t>(slotAmountSat)));
    obj.push_back(Pair("slotAmount", ValueFromAmount(slotAmountSat)));
    obj.push_back(Pair("fundsTxid", req.fundsOutpoint.hash.ToString()));
    obj.push_back(Pair("fundsVout", static_cast<int>(req.fundsOutpoint.n)));
    obj.push_back(Pair("fundsAmountSat", static_cast<int64_t>(entry.nFundsValue)));
    obj.push_back(Pair("fundsAmount", ValueFromAmount(entry.nFundsValue)));
    obj.push_back(Pair("fundsPubKey", HexStr(req.fundsPubKey.begin(), req.fundsPubKey.end())));
    obj.push_back(Pair("participantPubKey", HexStr(req.participantPubKey.begin(), req.participantPubKey.end())));
    obj.push_back(Pair("payoutAddress", req.strPayoutAddress));
    obj.push_back(Pair("contact", req.strContact));
    obj.push_back(Pair("createdTime", req.nCreatedTime));
    obj.push_back(Pair("expiresAt", req.nExpiresAt));
    obj.push_back(Pair("expiresInSecs", std::max<int64_t>(0, req.nExpiresAt - nNow)));
    obj.push_back(Pair("source", OfferSourceToString(entry.source)));
    obj.push_back(Pair("isMine", IsJoinRequestMine(req)));
    obj.push_back(Pair("isForMyOffer", IsJoinRequestForMyOffer(req)));
    return obj;
}

int64_t ParseOfferOptionInt(const UniValue& opts, const std::string& key, int64_t nDefault)
{
    const UniValue& v = find_value(opts, key);
    return v.isNull() ? nDefault : ParseInt64Arg(v, key);
}

UniValue HandleSharedMnPublishOffer(const JSONRPCRequest& request)
{
    if (request.params.size() < 4 || request.params.size() > 5) {
        throw JSONRPCError(RPC_INVALID_PARAMETER,
                           "sharedmn publishoffer <funds_txid> <funds_vout> <slot_shares_json> (<options_json>)");
    }
#ifndef ENABLE_WALLET
    throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not compiled");
#else
    if (!pwalletMain) {
        throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not available");
    }
    EnsureWalletIsUnlocked();

    const uint256 fundsHash = ParseHashV(request.params[1], "funds_txid");
    const int64_t fundsVout = ParseInt64Arg(request.params[2], "funds_vout");
    if (fundsVout < 0 || fundsVout > std::numeric_limits<uint32_t>::max()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "funds_vout must be a non-negative 32-bit integer");
    }
    const UniValue sharesArr = ParseJsonArg(request.params[3], "slot_shares_json", /*requireArray=*/true);
    if (sharesArr.size() < 2 || sharesArr.size() > dip3::MAX_SHARED_MN_PAYEES) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("slot_shares_json must list 2..%u share_bps values (slot 0 = coordinator)",
                                                           static_cast<unsigned>(dip3::MAX_SHARED_MN_PAYEES)));
    }
    const UniValue opts = (request.params.size() > 4 && !request.params[4].isNull())
        ? ParseJsonArg(request.params[4], "options_json", /*requireArray=*/false, /*requireObject=*/true)
        : UniValue(UniValue::VOBJ);

    sharedmn::CSharedMNOffer offer;
    offer.nNetworkMagic = sharedmn::GetActiveNetworkMagic();
    for (size_t i = 0; i < sharesArr.size(); ++i) {
        const int64_t bps = ParseInt64Arg(sharesArr[i], "share_bps");
        if (bps <= 0 || bps > dip3::SHARED_MN_TOTAL_BPS) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "share_bps values must be in 1..10000");
        }
        offer.vSlotShareBps.push_back(static_cast<uint16_t>(bps));
    }
    const size_t nSlots = offer.vSlotShareBps.size();
    const int64_t csv = ParseOfferOptionInt(opts, "csv_lock", sharedmn::DEFAULT_OFFER_CSV_LOCK);
    const int64_t adminM = ParseOfferOptionInt(opts, "admin_m", static_cast<int64_t>(nSlots / 2 + 1));
    const int64_t openSlots = ParseOfferOptionInt(opts, "open_slots", static_cast<int64_t>(nSlots - 1));
    const int64_t lifetime = ParseOfferOptionInt(opts, "lifetime_secs", sharedmn::MAX_OFFER_LIFETIME_SECS);
    const int64_t refundFee = ParseOfferOptionInt(opts, "refund_fee_sat", dip3::DEFAULT_CTV_REFUND_FEE);
    if (csv <= 0 || csv > std::numeric_limits<uint32_t>::max() || adminM <= 0 || adminM > 0xffff ||
        openSlots <= 0 || openSlots > 0xff || lifetime < 600 || lifetime > sharedmn::MAX_OFFER_LIFETIME_SECS) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "invalid options (csv_lock, admin_m, open_slots, or lifetime_secs 600..86400)");
    }
    offer.nCsvLock = static_cast<uint32_t>(csv);
    offer.nAdminThreshold = static_cast<uint16_t>(adminM);
    offer.nOpenSlots = static_cast<uint8_t>(openSlots);
    offer.nRefundFeeSat = refundFee;
    const UniValue& contactVal = find_value(opts, "contact");
    if (!contactVal.isNull()) {
        if (!contactVal.isStr()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "contact must be a string");
        }
        offer.strContact = contactVal.get_str();
    }
    offer.fundsOutpoint = COutPoint(fundsHash, static_cast<uint32_t>(fundsVout));

    Coin fundsCoin;
    int nTipHeight = 0;
    {
        LOCK(cs_main);
        nTipHeight = std::max(0, chainActive.Height());
        if (!pcoinsTip || !pcoinsTip->GetCoin(offer.fundsOutpoint, fundsCoin) || fundsCoin.IsSpent()) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Proof-of-funds UTXO not found or already spent");
        }
    }
    offer.nCollateral = CMasternode::GetMasternodeNodeCollateral(nTipHeight + 1);

    CTxDestination fundsDest;
    CKeyID fundsKeyId;
    if (!ExtractDestination(fundsCoin.out.scriptPubKey, fundsDest)) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Proof-of-funds UTXO must pay to a P2PKH or P2WPKH address");
    }
    if (const CKeyID* pKeyId = boost::get<CKeyID>(&fundsDest)) {
        fundsKeyId = *pKeyId;
    } else if (const WitnessV0KeyHash* pWpkh = boost::get<WitnessV0KeyHash>(&fundsDest)) {
        fundsKeyId = CKeyID(static_cast<const uint160&>(*pWpkh));
    } else {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Proof-of-funds UTXO must pay to a P2PKH or P2WPKH address");
    }

    {
        LOCK(pwalletMain->cs_wallet);
        CKey key;
        if (!pwalletMain->GetKey(fundsKeyId, key) || !key.IsCompressed()) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Wallet does not hold the compressed key for the proof-of-funds UTXO");
        }
        offer.coordinatorPubKey = key.GetPubKey();
        offer.nCreatedTime = GetAdjustedTime();
        offer.nExpiresAt = offer.nCreatedTime + lifetime;
        if (!offer.Sign(key)) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "Failed to sign shared MN offer");
        }
    }

    std::string strErr;
    sharedmn::OfferAddResult res;
    {
        LOCK(cs_main);
        res = sharedmn::g_sharedMNOffers.AddOffer(offer, sharedmn::OfferSource::LOCAL, *pcoinsTip,
                                                  std::max(0, chainActive.Height()), GetAdjustedTime(), strErr);
    }
    if (res == sharedmn::OfferAddResult::INVALID || res == sharedmn::OfferAddResult::TRANSIENT ||
        res == sharedmn::OfferAddResult::STALE || res == sharedmn::OfferAddResult::POOL_FULL) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Offer rejected (%s): %s", OfferAddResultToString(res), strErr));
    }
    if ((res == sharedmn::OfferAddResult::ADDED || res == sharedmn::OfferAddResult::REPLACED)) {
        sharedmn::PersistSharedMNOffersToDisk();
        if (g_connman) {
            RelaySharedMNOffer(offer.GetId(), *g_connman);
        }
        uiInterface.NotifySharedMNOfferChanged();
    }

    sharedmn::COfferEntry entry;
    entry.offer = offer;
    entry.source = sharedmn::OfferSource::LOCAL;
    entry.nFirstSeen = GetAdjustedTime();
    UniValue ret(UniValue::VOBJ);
    ret.push_back(Pair("result", OfferAddResultToString(res)));
    ret.push_back(Pair("offerId", offer.GetId().ToString()));
    ret.push_back(Pair("package", sharedmn::EncodeOfferPackage(offer)));
    ret.push_back(Pair("offer", OfferEntryToJSON(entry, GetAdjustedTime())));
    return ret;
#endif
}

UniValue HandleSharedMnImportOffer(const JSONRPCRequest& request)
{
    if (request.params.size() != 2 || !request.params[1].isStr()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "sharedmn importoffer <offer_package>");
    }
    sharedmn::CSharedMNOffer offer;
    std::string strErr;
    if (!sharedmn::DecodeOfferPackage(request.params[1].get_str(), offer, strErr)) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, strErr);
    }
    sharedmn::OfferAddResult res;
    {
        LOCK(cs_main);
        if (!pcoinsTip) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "Coins view not available");
        }
        res = sharedmn::g_sharedMNOffers.AddOffer(offer, sharedmn::OfferSource::IMPORTED, *pcoinsTip,
                                                  std::max(0, chainActive.Height()), GetAdjustedTime(), strErr);
    }
    if (res == sharedmn::OfferAddResult::INVALID || res == sharedmn::OfferAddResult::TRANSIENT) {
        throw JSONRPCError(RPC_VERIFY_ERROR, "Offer rejected: " + strErr);
    }
    if ((res == sharedmn::OfferAddResult::ADDED || res == sharedmn::OfferAddResult::REPLACED)) {
        sharedmn::PersistSharedMNOffersToDisk();
        if (g_connman) {
            RelaySharedMNOffer(offer.GetId(), *g_connman);
        }
        uiInterface.NotifySharedMNOfferChanged();
    }
    UniValue ret(UniValue::VOBJ);
    ret.push_back(Pair("result", OfferAddResultToString(res)));
    ret.push_back(Pair("accepted", res == sharedmn::OfferAddResult::ADDED || res == sharedmn::OfferAddResult::REPLACED ||
                                       res == sharedmn::OfferAddResult::DUPLICATE));
    ret.push_back(Pair("offerId", offer.GetId().ToString()));
    if (!strErr.empty()) {
        ret.push_back(Pair("message", strErr));
    }
    sharedmn::COfferEntry entry;
    if (sharedmn::g_sharedMNOffers.GetOffer(offer.GetId(), entry)) {
        ret.push_back(Pair("offer", OfferEntryToJSON(entry, GetAdjustedTime())));
    }
    return ret;
}

UniValue HandleSharedMnListOffers(const JSONRPCRequest& request)
{
    if (request.params.size() != 1) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "sharedmn listoffers");
    }
    const int64_t nNow = GetAdjustedTime();
    {
        LOCK(cs_main);
        if (pcoinsTip) {
            sharedmn::g_sharedMNOffers.RemoveStale(*pcoinsTip, std::max(0, chainActive.Height()), nNow);
        }
    }
    UniValue arr(UniValue::VARR);
    for (const sharedmn::COfferEntry& entry : sharedmn::g_sharedMNOffers.GetOffers()) {
        arr.push_back(OfferEntryToJSON(entry, nNow));
    }
    return arr;
}

UniValue HandleSharedMnGetOffer(const JSONRPCRequest& request)
{
    if (request.params.size() != 2) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "sharedmn getoffer <offer_id>");
    }
    const uint256 id = ParseHashV(request.params[1], "offer_id");
    const int64_t nNow = GetAdjustedTime();
    {
        LOCK(cs_main);
        if (pcoinsTip) {
            sharedmn::g_sharedMNOffers.RemoveStale(*pcoinsTip, std::max(0, chainActive.Height()), nNow);
        }
    }
    sharedmn::COfferEntry entry;
    if (!sharedmn::g_sharedMNOffers.GetOffer(id, entry)) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Offer not found (expired, filled, or unknown)");
    }
    UniValue ret = OfferEntryToJSON(entry, nNow);
    ret.push_back(Pair("package", sharedmn::EncodeOfferPackage(entry.offer)));
    return ret;
}

UniValue HandleSharedMnCancelOffer(const JSONRPCRequest& request)
{
    if (request.params.size() != 2) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "sharedmn canceloffer <offer_id>");
    }
#ifndef ENABLE_WALLET
    throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not compiled");
#else
    if (!pwalletMain) {
        throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not available");
    }
    EnsureWalletIsUnlocked();

    const uint256 offerId = ParseHashV(request.params[1], "offer_id");
    sharedmn::COfferEntry entry;
    if (!sharedmn::g_sharedMNOffers.GetOffer(offerId, entry)) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Offer not found (expired, already cancelled, or unknown)");
    }

    sharedmn::CSharedMNOfferCancel cancel;
    cancel.nNetworkMagic = sharedmn::GetActiveNetworkMagic();
    cancel.offerId = offerId;
    cancel.coordinatorPubKey = entry.offer.coordinatorPubKey;
    cancel.nCancelTime = GetAdjustedTime();

    {
        LOCK(pwalletMain->cs_wallet);
        CKey key;
        if (!pwalletMain->GetKey(cancel.coordinatorPubKey.GetID(), key) || !key.IsCompressed()) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Wallet does not hold the coordinator key for this offer");
        }
        if (!cancel.Sign(key)) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "Failed to sign shared MN offer cancel");
        }
    }

    std::string strErr;
    const sharedmn::OfferAddResult res = sharedmn::g_sharedMNOffers.CancelOffer(
        cancel, sharedmn::OfferSource::LOCAL, GetAdjustedTime(), strErr);
    if (res == sharedmn::OfferAddResult::INVALID || res == sharedmn::OfferAddResult::TRANSIENT ||
        res == sharedmn::OfferAddResult::POOL_FULL) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Offer cancel rejected (%s): %s", OfferAddResultToString(res), strErr));
    }
    if (res == sharedmn::OfferAddResult::ADDED) {
        sharedmn::PersistSharedMNOffersToDisk();
        if (g_connman) {
            RelaySharedMNOfferCancel(cancel.GetId(), *g_connman);
        }
        uiInterface.NotifySharedMNOfferChanged();
    }

    UniValue ret(UniValue::VOBJ);
    ret.push_back(Pair("result", OfferAddResultToString(res)));
    ret.push_back(Pair("offerId", offerId.ToString()));
    ret.push_back(Pair("cancelId", cancel.GetId().ToString()));
    return ret;
#endif
}

UniValue HandleSharedMnJoinRequest(const JSONRPCRequest& request)
{
    if (request.params.size() < 7 || request.params.size() > 8) {
        throw JSONRPCError(RPC_INVALID_PARAMETER,
                           "sharedmn joinrequest <offer_id> <slot_index> <funds_txid> <funds_vout> <participant_pubkey> <payout_address> (<contact>)");
    }
#ifndef ENABLE_WALLET
    throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not compiled");
#else
    if (!pwalletMain) {
        throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not available");
    }
    EnsureWalletIsUnlocked();

    const uint256 offerId = ParseHashV(request.params[1], "offer_id");
    const int64_t slotIdx = ParseInt64Arg(request.params[2], "slot_index");
    const uint256 fundsHash = ParseHashV(request.params[3], "funds_txid");
    const int64_t fundsVout = ParseInt64Arg(request.params[4], "funds_vout");
    if (slotIdx <= 0 || slotIdx >= static_cast<int64_t>(dip3::MAX_SHARED_MN_PAYEES)) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "slot_index must be in 1..4");
    }
    if (fundsVout < 0 || fundsVout > std::numeric_limits<uint32_t>::max()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "funds_vout must be a non-negative 32-bit integer");
    }
    if (!request.params[5].isStr() || !request.params[6].isStr()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "participant_pubkey and payout_address must be strings");
    }
    const std::vector<unsigned char> partPkBytes = ParseHex(request.params[5].get_str());
    const CPubKey participantPubKey(partPkBytes.begin(), partPkBytes.end());
    if (!participantPubKey.IsCompressed() || !participantPubKey.IsFullyValid()) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid compressed participant_pubkey");
    }
    const std::string payoutAddr = request.params[6].get_str();
    if (!IsValidDestination(DecodeDestination(payoutAddr))) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid payout_address");
    }
    std::string contact;
    if (request.params.size() == 8 && !request.params[7].isNull()) {
        if (!request.params[7].isStr()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "contact must be a string");
        }
        contact = request.params[7].get_str();
    }

    sharedmn::COfferEntry offerEntry;
    if (!sharedmn::g_sharedMNOffers.GetOffer(offerId, offerEntry)) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Target offer not found (expired, cancelled, or unknown)");
    }

    const COutPoint fundsOutpoint(fundsHash, static_cast<uint32_t>(fundsVout));
    Coin fundsCoin;
    {
        LOCK(cs_main);
        if (!pcoinsTip || !pcoinsTip->GetCoin(fundsOutpoint, fundsCoin) || fundsCoin.IsSpent()) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Proof-of-funds UTXO not found or already spent");
        }
    }

    CTxDestination fundsDest;
    CKeyID fundsKeyId;
    if (!ExtractDestination(fundsCoin.out.scriptPubKey, fundsDest)) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Proof-of-funds UTXO must pay to a P2PKH or P2WPKH address");
    }
    if (const CKeyID* pKeyId = boost::get<CKeyID>(&fundsDest)) {
        fundsKeyId = *pKeyId;
    } else if (const WitnessV0KeyHash* pWpkh = boost::get<WitnessV0KeyHash>(&fundsDest)) {
        fundsKeyId = CKeyID(static_cast<const uint160&>(*pWpkh));
    } else {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Proof-of-funds UTXO must pay to a P2PKH or P2WPKH address");
    }

    const int64_t nNow = GetAdjustedTime();
    sharedmn::CSharedMNJoinRequest req;
    req.nNetworkMagic = sharedmn::GetActiveNetworkMagic();
    req.offerId = offerId;
    req.nSlotIndex = static_cast<uint8_t>(slotIdx);
    req.fundsOutpoint = fundsOutpoint;
    req.participantPubKey = participantPubKey;
    req.strPayoutAddress = payoutAddr;
    req.strContact = contact;
    req.nCreatedTime = nNow;
    req.nExpiresAt = std::min(offerEntry.offer.nExpiresAt, nNow + sharedmn::MAX_OFFER_LIFETIME_SECS);
    if (req.nExpiresAt <= req.nCreatedTime) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Target offer has already expired");
    }

    {
        LOCK(pwalletMain->cs_wallet);
        CKey key;
        if (!pwalletMain->GetKey(fundsKeyId, key) || !key.IsCompressed()) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Wallet does not hold the compressed key for the proof-of-funds UTXO");
        }
        req.fundsPubKey = key.GetPubKey();
        if (!req.Sign(key)) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "Failed to sign shared MN join request");
        }
    }

    std::string strErr;
    sharedmn::OfferAddResult res;
    {
        LOCK(cs_main);
        res = sharedmn::g_sharedMNOffers.AddJoinRequest(
            req, sharedmn::OfferSource::LOCAL, *pcoinsTip, std::max(0, chainActive.Height()), nNow, strErr);
    }
    if (res == sharedmn::OfferAddResult::INVALID || res == sharedmn::OfferAddResult::TRANSIENT ||
        res == sharedmn::OfferAddResult::STALE || res == sharedmn::OfferAddResult::POOL_FULL) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Join request rejected (%s): %s", OfferAddResultToString(res), strErr));
    }
    if (res == sharedmn::OfferAddResult::ADDED || res == sharedmn::OfferAddResult::REPLACED) {
        sharedmn::PersistSharedMNOffersToDisk();
        if (g_connman) {
            RelaySharedMNJoinRequest(req.GetId(), *g_connman);
        }
        uiInterface.NotifySharedMNOfferChanged();
    }

    sharedmn::CJoinRequestEntry entry;
    entry.request = req;
    entry.source = sharedmn::OfferSource::LOCAL;
    entry.nFirstSeen = nNow;
    entry.nFundsValue = fundsCoin.out.nValue;
    UniValue ret(UniValue::VOBJ);
    ret.push_back(Pair("result", OfferAddResultToString(res)));
    ret.push_back(Pair("joinId", req.GetId().ToString()));
    ret.push_back(Pair("package", sharedmn::EncodeJoinRequestPackage(req)));
    ret.push_back(Pair("request", JoinRequestEntryToJSON(entry, nNow)));
    return ret;
#endif
}

UniValue HandleSharedMnListJoinRequests(const JSONRPCRequest& request)
{
    if (request.params.size() > 2) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "sharedmn listjoinrequests (<offer_id>)");
    }
    const int64_t nNow = GetAdjustedTime();
    {
        LOCK(cs_main);
        if (pcoinsTip) {
            sharedmn::g_sharedMNOffers.RemoveStale(*pcoinsTip, std::max(0, chainActive.Height()), nNow);
        }
    }
    std::vector<sharedmn::CJoinRequestEntry> entries;
    if (request.params.size() == 2 && !request.params[1].isNull() && !request.params[1].get_str().empty()) {
        const uint256 offerId = ParseHashV(request.params[1], "offer_id");
        entries = sharedmn::g_sharedMNOffers.GetJoinRequestsForOffer(offerId);
    } else {
        entries = sharedmn::g_sharedMNOffers.GetJoinRequests();
    }
    UniValue arr(UniValue::VARR);
    for (const sharedmn::CJoinRequestEntry& entry : entries) {
        arr.push_back(JoinRequestEntryToJSON(entry, nNow));
    }
    return arr;
}

UniValue HandleSharedMnImportJoinRequest(const JSONRPCRequest& request)
{
    if (request.params.size() != 2 || !request.params[1].isStr()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "sharedmn importjoinrequest <join_package>");
    }
    sharedmn::CSharedMNJoinRequest req;
    std::string strErr;
    if (!sharedmn::DecodeJoinRequestPackage(request.params[1].get_str(), req, strErr)) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, strErr);
    }
    const int64_t nNow = GetAdjustedTime();
    sharedmn::OfferAddResult res;
    {
        LOCK(cs_main);
        if (!pcoinsTip) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "Coins view not available");
        }
        res = sharedmn::g_sharedMNOffers.AddJoinRequest(req, sharedmn::OfferSource::IMPORTED, *pcoinsTip,
                                                        std::max(0, chainActive.Height()), nNow, strErr);
    }
    if (res == sharedmn::OfferAddResult::INVALID || res == sharedmn::OfferAddResult::TRANSIENT) {
        throw JSONRPCError(RPC_VERIFY_ERROR, "Join request rejected: " + strErr);
    }
    if (res == sharedmn::OfferAddResult::ADDED || res == sharedmn::OfferAddResult::REPLACED) {
        sharedmn::PersistSharedMNOffersToDisk();
        if (g_connman) {
            RelaySharedMNJoinRequest(req.GetId(), *g_connman);
        }
        uiInterface.NotifySharedMNOfferChanged();
    }
    UniValue ret(UniValue::VOBJ);
    ret.push_back(Pair("result", OfferAddResultToString(res)));
    ret.push_back(Pair("accepted", res == sharedmn::OfferAddResult::ADDED || res == sharedmn::OfferAddResult::REPLACED ||
                                       res == sharedmn::OfferAddResult::DUPLICATE));
    ret.push_back(Pair("joinId", req.GetId().ToString()));
    if (!strErr.empty()) {
        ret.push_back(Pair("message", strErr));
    }
    sharedmn::CJoinRequestEntry entry;
    if (sharedmn::g_sharedMNOffers.GetJoinRequest(req.GetId(), entry)) {
        ret.push_back(Pair("request", JoinRequestEntryToJSON(entry, nNow)));
    }
    return ret;
}

} // namespace

UniValue rpc_sharedmn(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1) {
        throw std::runtime_error(
            "sharedmn \"command\" ...\n"
            "KTIP-0013 Rev 3 Trustless & Consortium Shared Masternode vault utilities.\n"
            "\nCommands:\n"
            "  create_vault <mode> <csv_lock> <admin_m> <participants_json> (<collateral_amount>) (<refund_fee_sat>)\n"
            "  verify_vault <mode> <csv_lock> <admin_m> <participants_json> <expected_taproot_address> (<collateral_amount>) (<refund_fee_sat>)\n"
            "  sign_protx_leaf <sign_hash_hex> <leaf_script_hex> <control_block_hex> (<signer_pubkey_or_addr>) (<existing_sigs_json>)\n"
            "  build_ctv_exit <col_txid> <col_vout> <csv_lock> [<admin_m>] <participants_json> (<refund_fee_sat>) (<sign_with_wallet>) (<collateral_amount>) (<mode>)\n"
            "  build_coop_exit <col_txid> <col_vout> <csv_lock> <admin_m> <participants_json> (<refund_fee_sat>) (<collateral_amount>)\n"
            "      Build the unsigned instant N-of-N MuSig2 key-path exit (trustless vaults; same payouts as CTV exit, no CSV wait)\n"
            "  finalize_coop_exit <tx_hex> <signature64_hex>\n"
            "      Attach and verify the aggregated 64-byte MuSig2 key-path signature for a cooperative exit\n"
            "  publishoffer <funds_txid> <funds_vout> <slot_shares_json> (<options_json>)\n"
            "      Sign and publish an open shared MN offer. slot_shares_json = [coordinator_bps, co_owner_bps, ...];\n"
            "      options_json keys: csv_lock (default 8640), admin_m, open_slots, lifetime_secs (600..86400), contact, refund_fee_sat\n"
            "  importoffer <offer_package>     Validate and add a KTSMOFFER1 package (pasted or from a .ktsm file)\n"
            "  listoffers                      List currently valid open shared MN offers\n"
            "  getoffer <offer_id>             Show one offer and its shareable KTSMOFFER1 package\n"
            "  canceloffer <offer_id>          Sign and broadcast cancellation for your own open offer\n"
            "  joinrequest <offer_id> <slot_index> <funds_txid> <funds_vout> <participant_pubkey> <payout_address> (<contact>)\n"
            "                                  Sign and broadcast a proof-of-funds join request (shmnjoin)\n"
            "  listjoinrequests (<offer_id>)   List valid join requests (all or for one offer)\n"
            "  importjoinrequest <join_pkg>    Validate and add a KTSMJOIN1 package\n"
            "\nExamples:\n" +
            HelpExampleCli("sharedmn", "create_vault trustless 43200 2 '[{\"pubkey\":\"02...\",\"payout\":\"K...\",\"share_bps\":5000},{\"pubkey\":\"03...\",\"payout\":\"K...\",\"share_bps\":5000}]'") +
            HelpExampleRpc("sharedmn", "\"create_vault\", \"trustless\", 43200, 2, [...]"));
    }

    RPCTypeCheck(request.params, {UniValue::VSTR});
    const std::string cmd = request.params[0].get_str();
    if (cmd == "create_vault") {
        return HandleSharedMnCreateOrVerify(request, /*fVerify=*/false);
    }
    if (cmd == "verify_vault") {
        return HandleSharedMnCreateOrVerify(request, /*fVerify=*/true);
    }
    if (cmd == "sign_protx_leaf") {
        return HandleSharedMnSignProTxLeaf(request);
    }
    if (cmd == "build_ctv_exit") {
        return HandleSharedMnBuildCtvExit(request);
    }
    if (cmd == "build_coop_exit") {
        return HandleSharedMnBuildCoopExit(request);
    }
    if (cmd == "finalize_coop_exit") {
        return HandleSharedMnFinalizeCoopExit(request);
    }
    if (cmd == "publishoffer") {
        return HandleSharedMnPublishOffer(request);
    }
    if (cmd == "importoffer") {
        return HandleSharedMnImportOffer(request);
    }
    if (cmd == "listoffers") {
        return HandleSharedMnListOffers(request);
    }
    if (cmd == "getoffer") {
        return HandleSharedMnGetOffer(request);
    }
    if (cmd == "canceloffer") {
        return HandleSharedMnCancelOffer(request);
    }
    if (cmd == "joinrequest") {
        return HandleSharedMnJoinRequest(request);
    }
    if (cmd == "listjoinrequests") {
        return HandleSharedMnListJoinRequests(request);
    }
    if (cmd == "importjoinrequest") {
        return HandleSharedMnImportJoinRequest(request);
    }
    throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Unknown sharedmn command '%s'", cmd));
}

UniValue rpc_musig2(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1) {
        throw std::runtime_error(
            "musig2 \"command\" ...\n"
            "BIP-327 MuSig2 key aggregation and RAM-only single-use nonce signing RPCs.\n"
            "\nCommands:\n"
            "  keyagg <pubkeys_json> (<merkle_root_hex>)\n"
            "  nonce_gen <signer_pubkey_or_addr> (<msg32_hex>) (<pubkeys_json>) (<merkle_root_hex>)\n"
            "  partial_sign <nonce_handle> <signer_pubkey_or_addr> <msg32_hex> <pubkeys_json> <pubnonces_json> (<merkle_root_hex>)\n"
            "  aggregate <pubkeys_json> <pubnonces_json> <msg32_hex> <partial_sigs_json> (<merkle_root_hex>)\n"
            "\nSecurity Note:\n"
            "  Secret nonces are stored exclusively in RAM and permanently scrubbed upon first partial_sign attempt.\n"
            "\nExamples:\n" +
            HelpExampleCli("musig2", "keyagg '[\"02...\",\"03...\"]'") +
            HelpExampleRpc("musig2", "\"keyagg\", [\"02...\", \"03...\"]"));
    }

    RPCTypeCheck(request.params, {UniValue::VSTR});
    const std::string cmd = request.params[0].get_str();

    if (cmd == "keyagg") {
        if (request.params.size() < 2) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "musig2 keyagg requires <pubkeys_json> (<merkle_root_hex>)");
        }
        const std::vector<CPubKey> rawPks = ParseCompressedPubKeysArray(request.params[1], "pubkeys_json");
        std::vector<CPubKey> sortedPks;
        if (!musig2::SortPubKeys(rawPks, sortedPks)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Failed BIP-327 KeySort on pubkeys_json");
        }
        CXOnlyPubKey internalXOnly;
        musig2::KeyAggCache cache;
        CPubKey plainAggPk;
        if (!musig2::KeyAgg(sortedPks, internalXOnly, cache, /*fSort=*/false) ||
            !musig2::KeyAggGetPubKey(cache, plainAggPk)) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "MuSig2 KeyAgg failed");
        }

        CXOnlyPubKey tweakedXOnly;
        bool fParity = false;
        bool fTweaked = false;
        std::string strErr;
        const UniValue& merkleArg = (request.params.size() > 2) ? request.params[2] : NullUniValue;
        if (!ApplyOptionalTapTweak(merkleArg, cache, tweakedXOnly, fParity, fTweaked, strErr)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strErr);
        }

        UniValue sortedArr(UniValue::VARR);
        for (const CPubKey& pk : sortedPks) {
            sortedArr.push_back(HexStr(pk.begin(), pk.end()));
        }

        UniValue res(UniValue::VOBJ);
        res.push_back(Pair("sortedPubKeys", sortedArr));
        res.push_back(Pair("internalPubKey", HexStr(internalXOnly.begin(), internalXOnly.end())));
        res.push_back(Pair("plainAggPubKey", HexStr(plainAggPk.begin(), plainAggPk.end())));
        if (fTweaked) {
            const WitnessV1Taproot tapDest(tweakedXOnly);
            const CScript tapSpk = GetScriptForDestination(tapDest);
            std::vector<unsigned char> ownerBytes(33);
            ownerBytes[0] = 0x02;
            std::memcpy(ownerBytes.data() + 1, tweakedXOnly.begin(), 32);
            res.push_back(Pair("tweakedOutputPubKey", HexStr(tweakedXOnly.begin(), tweakedXOnly.end())));
            res.push_back(Pair("tweakedParity", fParity));
            res.push_back(Pair("ownerPubKey", HexStr(ownerBytes.begin(), ownerBytes.end())));
            res.push_back(Pair("taprootAddress", EncodeDestination(tapDest)));
            res.push_back(Pair("taprootScriptPubKey", HexStr(tapSpk.begin(), tapSpk.end())));
        }
        return res;
    }

    if (cmd == "nonce_gen") {
        if (request.params.size() < 2) {
            throw JSONRPCError(RPC_INVALID_PARAMETER,
                               "musig2 nonce_gen requires <signer_pubkey_or_addr> (<msg32_hex>) (<pubkeys_json>) (<merkle_root_hex>)");
        }
#ifndef ENABLE_WALLET
        throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not compiled");
#else
        if (!request.params[1].isStr()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "signer_pubkey_or_addr must be a string");
        }
        CKey secKey;
        CPubKey signerPk;
        std::string strErr;
        if (!LookupWalletSigningKey(request.params[1].get_str(), secKey, signerPk, strErr)) {
            throw JSONRPCError(RPC_WALLET_ERROR, strErr);
        }

        uint256 msgHash;
        const uint256* pMsg = nullptr;
        if (request.params.size() > 2 && !request.params[2].isNull()) {
            if (!request.params[2].isStr() || !request.params[2].get_str().empty()) {
                msgHash = ParseWireHash32(request.params[2], "msg32_hex");
                pMsg = &msgHash;
            }
        }

        musig2::KeyAggCache cache;
        const musig2::KeyAggCache* pCache = nullptr;
        if (request.params.size() > 3 && !request.params[3].isNull()) {
            if (!(request.params[3].isStr() && request.params[3].get_str().empty())) {
                const std::vector<CPubKey> rawPks = ParseCompressedPubKeysArray(request.params[3], "pubkeys_json");
                std::vector<CPubKey> sortedPks;
                CXOnlyPubKey internalXOnly;
                if (!musig2::SortPubKeys(rawPks, sortedPks) ||
                    !musig2::KeyAgg(sortedPks, internalXOnly, cache, /*fSort=*/false)) {
                    throw JSONRPCError(RPC_INVALID_PARAMETER, "Failed MuSig2 KeyAgg for pubkeys_json");
                }
                CXOnlyPubKey tweakedXOnly;
                bool fParity = false;
                bool fTweaked = false;
                const UniValue& merkleArg = (request.params.size() > 4) ? request.params[4] : NullUniValue;
                if (!ApplyOptionalTapTweak(merkleArg, cache, tweakedXOnly, fParity, fTweaked, strErr)) {
                    throw JSONRPCError(RPC_INVALID_PARAMETER, strErr);
                }
                pCache = &cache;
            }
        }

        musig2::SecNonce secNonce;
        ScopedSecNonceWipe nonceGuard(secNonce);
        musig2::PubNonce pubNonce{};
        if (!musig2::NonceGen(&secKey, signerPk, secNonce, pubNonce, pMsg, pCache, nullptr, nullptr)) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "MuSig2 NonceGen failed");
        }

        const std::string handle = GenerateNonceHandle();
        StoreSecNonce(handle, signerPk, pubNonce, std::move(secNonce));

        UniValue res(UniValue::VOBJ);
        res.push_back(Pair("nonceHandle", handle));
        res.push_back(Pair("pubNonce", HexStr(pubNonce.begin(), pubNonce.end())));
        res.push_back(Pair("signerPubKey", HexStr(signerPk.begin(), signerPk.end())));
        return res;
#endif
    }

    if (cmd == "partial_sign") {
        if (request.params.size() < 6) {
            throw JSONRPCError(RPC_INVALID_PARAMETER,
                               "musig2 partial_sign requires <nonce_handle> <signer_pubkey_or_addr> <msg32_hex> <pubkeys_json> <pubnonces_json> (<merkle_root_hex>)");
        }
#ifndef ENABLE_WALLET
        throw JSONRPCError(RPC_WALLET_ERROR, "Wallet is not compiled");
#else
        if (!request.params[1].isStr() || !request.params[2].isStr()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "nonce_handle and signer_pubkey_or_addr must be strings");
        }
        const std::string handle = request.params[1].get_str();

        // Unconditionally pop and guard the SecNonce on first partial_sign attempt so even invalid/failed attempts scrub it.
        StoredSecNonce stored;
        if (!TakeStoredSecNonce(handle, stored) || !stored.secNonce.IsAvailable()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Unknown, evicted, or already-used nonce_handle");
        }
        ScopedSecNonceWipe nonceGuard(stored.secNonce);

        CKey secKey;
        CPubKey signerPk;
        std::string strErr;
        if (!LookupWalletSigningKey(request.params[2].get_str(), secKey, signerPk, strErr)) {
            throw JSONRPCError(RPC_WALLET_ERROR, strErr);
        }
        if (stored.ownerPubKey != signerPk) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "nonce_handle does not belong to signer_pubkey_or_addr");
        }

        const uint256 msgHash = ParseWireHash32(request.params[3], "msg32_hex");
        const std::vector<CPubKey> rawPks = ParseCompressedPubKeysArray(request.params[4], "pubkeys_json");
        const UniValue noncesArr = ParseJsonArg(request.params[5], "pubnonces_json", /*requireArray=*/true);
        if (noncesArr.size() != rawPks.size()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "pubnonces_json length must match pubkeys_json length");
        }

        std::vector<musig2::PubNonce> rawNonces;
        rawNonces.reserve(noncesArr.size());
        for (size_t i = 0; i < noncesArr.size(); ++i) {
            rawNonces.push_back(ParseFixedHexArray<musig2::PUBNONCE_SIZE>(noncesArr[i], strprintf("pubnonces[%u]", static_cast<unsigned>(i))));
        }

        const std::vector<size_t> perm = ComputeKeySortPermutation(rawPks);
        std::vector<CPubKey> sortedPks;
        std::vector<musig2::PubNonce> sortedNonces;
        sortedPks.reserve(perm.size());
        sortedNonces.reserve(perm.size());
        bool fSignerInGroup = false;
        bool fMatchedSignerPubNonce = false;
        for (size_t idx : perm) {
            sortedPks.push_back(rawPks[idx]);
            sortedNonces.push_back(rawNonces[idx]);
            if (rawPks[idx] == signerPk) {
                fSignerInGroup = true;
                if (rawNonces[idx] == stored.pubNonce) {
                    fMatchedSignerPubNonce = true;
                }
            }
        }
        if (!fSignerInGroup) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "signer_pubkey_or_addr is not present in pubkeys_json");
        }
        if (!fMatchedSignerPubNonce) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "pubnonces_json does not include the signer's matching pubNonce for nonce_handle");
        }

        CXOnlyPubKey internalXOnly;
        musig2::KeyAggCache cache;
        if (!musig2::KeyAgg(sortedPks, internalXOnly, cache, /*fSort=*/false)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "MuSig2 KeyAgg failed");
        }

        CXOnlyPubKey tweakedXOnly;
        bool fParity = false;
        bool fTweaked = false;
        const UniValue& merkleArg = (request.params.size() > 6) ? request.params[6] : NullUniValue;
        if (!ApplyOptionalTapTweak(merkleArg, cache, tweakedXOnly, fParity, fTweaked, strErr)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strErr);
        }

        musig2::AggNonce aggNonce{};
        musig2::Session session;
        musig2::PartialSig partialSig{};
        if (!musig2::NonceAgg(sortedNonces, aggNonce) ||
            !musig2::SessionInit(aggNonce, msgHash, cache, session) ||
            !musig2::PartialSign(stored.secNonce, secKey, cache, session, partialSig)) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "MuSig2 PartialSign failed");
        }
        if (!musig2::PartialSigVerify(partialSig, stored.pubNonce, signerPk, cache, session)) {
            memory_cleanse(partialSig.data(), partialSig.size());
            throw JSONRPCError(RPC_INTERNAL_ERROR, "Generated MuSig2 partial signature failed self-verification");
        }

        UniValue res(UniValue::VOBJ);
        res.push_back(Pair("partialSig", HexStr(partialSig.begin(), partialSig.end())));
        res.push_back(Pair("signerPubKey", HexStr(signerPk.begin(), signerPk.end())));
        res.push_back(Pair("aggNonce", HexStr(aggNonce.begin(), aggNonce.end())));
        res.push_back(Pair("signingPubKey", HexStr((fTweaked ? tweakedXOnly : internalXOnly).begin(),
                                                    (fTweaked ? tweakedXOnly : internalXOnly).end())));
        return res;
#endif
    }

    if (cmd == "aggregate") {
        if (request.params.size() < 5) {
            throw JSONRPCError(RPC_INVALID_PARAMETER,
                               "musig2 aggregate requires <pubkeys_json> <pubnonces_json> <msg32_hex> <partial_sigs_json> (<merkle_root_hex>)");
        }

        const std::vector<CPubKey> rawPks = ParseCompressedPubKeysArray(request.params[1], "pubkeys_json");
        const UniValue noncesArr = ParseJsonArg(request.params[2], "pubnonces_json", /*requireArray=*/true);
        const uint256 msgHash = ParseWireHash32(request.params[3], "msg32_hex");
        const UniValue sigsArr = ParseJsonArg(request.params[4], "partial_sigs_json", /*requireArray=*/true);

        if (noncesArr.size() != rawPks.size() || sigsArr.size() != rawPks.size()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "pubkeys_json, pubnonces_json, and partial_sigs_json must have equal length");
        }

        std::vector<musig2::PubNonce> rawNonces;
        std::vector<musig2::PartialSig> rawPartialSigs;
        rawNonces.reserve(rawPks.size());
        rawPartialSigs.reserve(rawPks.size());
        for (size_t i = 0; i < rawPks.size(); ++i) {
            rawNonces.push_back(ParseFixedHexArray<musig2::PUBNONCE_SIZE>(noncesArr[i], strprintf("pubnonces[%u]", static_cast<unsigned>(i))));
            rawPartialSigs.push_back(ParseFixedHexArray<musig2::PARTIAL_SIG_SIZE>(sigsArr[i], strprintf("partial_sigs[%u]", static_cast<unsigned>(i))));
        }

        const std::vector<size_t> perm = ComputeKeySortPermutation(rawPks);
        std::vector<CPubKey> sortedPks;
        std::vector<musig2::PubNonce> sortedNonces;
        std::vector<musig2::PartialSig> sortedPartialSigs;
        sortedPks.reserve(perm.size());
        sortedNonces.reserve(perm.size());
        sortedPartialSigs.reserve(perm.size());
        for (size_t idx : perm) {
            sortedPks.push_back(rawPks[idx]);
            sortedNonces.push_back(rawNonces[idx]);
            sortedPartialSigs.push_back(rawPartialSigs[idx]);
        }

        CXOnlyPubKey internalXOnly;
        musig2::KeyAggCache cache;
        if (!musig2::KeyAgg(sortedPks, internalXOnly, cache, /*fSort=*/false)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "MuSig2 KeyAgg failed");
        }

        CXOnlyPubKey tweakedXOnly;
        bool fParity = false;
        bool fTweaked = false;
        std::string strErr;
        const UniValue& merkleArg = (request.params.size() > 5) ? request.params[5] : NullUniValue;
        if (!ApplyOptionalTapTweak(merkleArg, cache, tweakedXOnly, fParity, fTweaked, strErr)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strErr);
        }

        musig2::AggNonce aggNonce{};
        musig2::Session session;
        if (!musig2::NonceAgg(sortedNonces, aggNonce) ||
            !musig2::SessionInit(aggNonce, msgHash, cache, session)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "MuSig2 NonceAgg / SessionInit failed");
        }

        for (size_t j = 0; j < sortedPks.size(); ++j) {
            if (!musig2::PartialSigVerify(sortedPartialSigs[j], sortedNonces[j], sortedPks[j], cache, session)) {
                throw JSONRPCError(RPC_INVALID_PARAMETER,
                                   strprintf("Invalid partial signature for signer key index %u (%s)",
                                             static_cast<unsigned>(perm[j]),
                                             HexStr(sortedPks[j].begin(), sortedPks[j].end())));
            }
        }

        std::vector<unsigned char> sig64;
        if (!musig2::PartialSigAgg(session, sortedPartialSigs, sig64) || sig64.size() != 64) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "MuSig2 PartialSigAgg failed");
        }

        const CXOnlyPubKey& verifyKey = fTweaked ? tweakedXOnly : internalXOnly;
        if (!verifyKey.VerifySchnorr(msgHash, sig64)) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "Aggregated Schnorr signature failed self-verification");
        }

        UniValue res(UniValue::VOBJ);
        res.push_back(Pair("signature", HexStr(sig64.begin(), sig64.end())));
        res.push_back(Pair("pubKey", HexStr(verifyKey.begin(), verifyKey.end())));
        res.push_back(Pair("aggNonce", HexStr(aggNonce.begin(), aggNonce.end())));
        res.push_back(Pair("valid", true));
        return res;
    }

    throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Unknown musig2 command '%s'", cmd));
}
