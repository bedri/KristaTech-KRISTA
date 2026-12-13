// Copyright (c) 2018-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "script/descriptor.h"

#include "base58.h"
#include "crypto/musig2.h"
#include "crypto/sha256.h"
#include "hash.h"
#include "key_io.h"
#include "policy/policy.h"
#include "script/interpreter.h"
#include "script/standard.h"
#include "support/cleanse.h"
#include "tinyformat.h"
#include "utilstrencodings.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <limits>
#include <set>
#include <sstream>

void FlatSigningProvider::Merge(FlatSigningProvider&& other)
{
    for (auto& kv : other.pubkeys) pubkeys.emplace(kv.first, kv.second);
    for (auto& kv : other.keys) keys.emplace(kv.first, kv.second);
    for (auto& kv : other.origins) origins.emplace(kv.first, std::move(kv.second));
    for (auto& kv : other.scripts) scripts.emplace(kv.first, std::move(kv.second));
    for (auto& kv : other.witness_scripts) witness_scripts.emplace(kv.first, std::move(kv.second));
    for (auto& kv : other.taproot_spend_info) taproot_spend_info.emplace(kv.first, std::move(kv.second));
    for (auto& kv : other.musig2_participants) musig2_participants.emplace(kv.first, std::move(kv.second));
}

void FlatSigningProvider::Merge(const FlatSigningProvider& other)
{
    FlatSigningProvider copy(other);
    Merge(std::move(copy));
}

namespace {

static constexpr uint32_t HARDENED_FLAG = 0x80000000U;
static constexpr size_t MAX_DESC_DEPTH = 32;
static constexpr size_t MAX_KEY_DERIV_DEPTH = 64;
static constexpr size_t MAX_MULTIPATH_BRANCHES = 16;
static constexpr size_t MAX_MULTIPATH_TUPLES = 32;
static constexpr size_t MAX_TAP_TREE_DEPTH = 16;
static constexpr int MAX_MULTISIG_KEYS = 20;
static constexpr int MAX_TAPSCRIPT_MULTI_KEYS = 999;

static const std::string BIP380_INPUT_CHARSET =
    "0123456789()[],'/*abcdefgh@:$%{}"
    "IJKLMNOPQRSTUVWXYZ&+-.;<=>?!^_|~"
    "ijklmnopqrstuvwxyzABCDEFGH`#\"\\ ";

static const std::string BIP380_CHECKSUM_CHARSET = "qpzry9x8gf2tvdw0s3jn54khce6mua7l";

uint64_t PolyMod(uint64_t c, int val)
{
    const uint8_t c0 = static_cast<uint8_t>(c >> 35);
    c = ((c & 0x7ffffffffULL) << 5) ^ static_cast<uint64_t>(val);
    if (c0 & 1) c ^= 0xf5dee51989ULL;
    if (c0 & 2) c ^= 0xa9fdca3312ULL;
    if (c0 & 4) c ^= 0x1bab10e32dULL;
    if (c0 & 8) c ^= 0x3706b1677aULL;
    if (c0 & 16) c ^= 0x644d626ffdULL;
    return c;
}

std::string FormatHardenedStep(uint32_t index)
{
    if (index & HARDENED_FLAG) {
        return std::to_string(index & ~HARDENED_FLAG) + "h";
    }
    return std::to_string(index);
}

std::string FormatOriginPrefix(const KeyOriginInfo& origin)
{
    std::string out = "[";
    out += HexStr(origin.fingerprint, origin.fingerprint + 4);
    for (uint32_t step : origin.path) {
        out += "/";
        out += FormatHardenedStep(step);
    }
    out += "]";
    return out;
}

bool ParseChildIndex(const std::string& token, uint32_t& outIndex, std::string& error)
{
    if (token.empty() || token.size() > 11) {
        error = "Invalid key derivation index";
        return false;
    }
    bool hardened = false;
    std::string numStr = token;
    const char last = numStr.back();
    if (last == '\'' || last == 'h' || last == 'H') {
        hardened = true;
        numStr.pop_back();
    }
    if (numStr.empty() || numStr.size() > 10) {
        error = "Invalid numeric derivation step";
        return false;
    }
    for (unsigned char ch : numStr) {
        if (!std::isdigit(ch)) {
            error = "Non-digit in derivation index";
            return false;
        }
    }
    if (numStr.size() > 1 && numStr[0] == '0') {
        error = "Leading zero in derivation index";
        return false;
    }
    uint64_t val = 0;
    for (unsigned char ch : numStr) {
        val = val * 10 + (ch - '0');
        if (val >= HARDENED_FLAG) {
            error = "Derivation index out of range";
            return false;
        }
    }
    outIndex = static_cast<uint32_t>(val) | (hardened ? HARDENED_FLAG : 0U);
    return true;
}

bool ParseDerivationPath(const std::string& str,
                         std::vector<uint32_t>& pathOut,
                         bool& hasWildcardOut,
                         bool& wildcardHardenedOut,
                         std::string& error)
{
    pathOut.clear();
    hasWildcardOut = false;
    wildcardHardenedOut = false;
    if (str.empty()) {
        return true;
    }

    size_t pos = 0;
    while (pos < str.size()) {
        if (str[pos] != '/') {
            error = "Expected '/' in derivation path";
            return false;
        }
        ++pos;
        if (pos >= str.size()) {
            error = "Trailing '/' in derivation path";
            return false;
        }
        const size_t next = str.find('/', pos);
        const std::string seg = (next == std::string::npos) ? str.substr(pos) : str.substr(pos, next - pos);
        if (seg == "*" || seg == "*'" || seg == "*h" || seg == "*H") {
            if (next != std::string::npos) {
                error = "Wildcard '*' must be the final derivation step";
                return false;
            }
            hasWildcardOut = true;
            wildcardHardenedOut = (seg.size() > 1);
            return true;
        }
        uint32_t idx = 0;
        if (!ParseChildIndex(seg, idx, error)) {
            return false;
        }
        if (pathOut.size() >= MAX_KEY_DERIV_DEPTH) {
            error = "Derivation path too deep";
            return false;
        }
        pathOut.push_back(idx);
        if (next == std::string::npos) {
            break;
        }
        pos = next;
    }
    return true;
}

std::vector<std::string> SplitTopLevelArgs(const std::string& inner, std::string& error)
{
    std::vector<std::string> args;
    int parenDepth = 0;
    int braceDepth = 0;
    int bracketDepth = 0;
    size_t start = 0;
    for (size_t i = 0; i < inner.size(); ++i) {
        const char ch = inner[i];
        if (ch == '(') ++parenDepth;
        else if (ch == ')') {
            if (parenDepth == 0) {
                error = "Unmatched ')'";
                return {};
            }
            --parenDepth;
        } else if (ch == '{') ++braceDepth;
        else if (ch == '}') {
            if (braceDepth == 0) {
                error = "Unmatched '}'";
                return {};
            }
            --braceDepth;
        } else if (ch == '[') ++bracketDepth;
        else if (ch == ']') {
            if (bracketDepth == 0) {
                error = "Unmatched ']'";
                return {};
            }
            --bracketDepth;
        } else if (ch == ',' && parenDepth == 0 && braceDepth == 0 && bracketDepth == 0) {
            args.push_back(inner.substr(start, i - start));
            start = i + 1;
        }
    }
    if (parenDepth != 0 || braceDepth != 0 || bracketDepth != 0) {
        error = "Unclosed delimiter in descriptor expression";
        return {};
    }
    args.push_back(inner.substr(start));
    return args;
}

bool ParseFuncExpr(const std::string& expr, std::string& funcOut, std::string& innerOut, std::string& error)
{
    const size_t open = expr.find('(');
    if (open == std::string::npos || expr.empty() || expr.back() != ')') {
        error = "Expected function call syntax func(...)";
        return false;
    }
    funcOut = expr.substr(0, open);
    innerOut = expr.substr(open + 1, expr.size() - open - 2);
    if (funcOut.empty()) {
        error = "Empty descriptor function name";
        return false;
    }
    return true;
}

bool ParseNonNegativeInt(const std::string& str, int& out, std::string& error)
{
    if (str.empty() || str.size() > 6) {
        error = "Invalid integer in descriptor";
        return false;
    }
    for (unsigned char ch : str) {
        if (!std::isdigit(ch)) {
            error = "Expected unsigned integer";
            return false;
        }
    }
    if (str.size() > 1 && str[0] == '0') {
        error = "Leading zero not allowed in threshold";
        return false;
    }
    int64_t v = 0;
    for (unsigned char ch : str) {
        v = v * 10 + (ch - '0');
        if (v > std::numeric_limits<int>::max()) {
            error = "Integer overflow";
            return false;
        }
    }
    out = static_cast<int>(v);
    return true;
}

ChainCode GetBIP328SyntheticChaincode()
{
    static const ChainCode cc = []() {
        ChainCode out;
        const std::vector<unsigned char> raw = ParseHex("868087ca02a6f974c4598924c36b57762d32cb45717167e300622c7167e38965");
        if (raw.size() == 32) {
            std::memcpy(out.begin(), raw.data(), 32);
        }
        return out;
    }();
    return cc;
}

class PubkeyProvider
{
public:
    virtual ~PubkeyProvider() = default;
    virtual bool IsRange() const = 0;
    virtual bool HasPrivateKey() const = 0;
    virtual std::string ToString() const = 0;
    virtual bool ToPrivateString(const CKeyStore& store, std::string& out, const std::vector<CExtKey>* extKeys = nullptr) const = 0;
    virtual bool GetPubKey(int pos,
                           const CKeyStore* privStore,
                           CPubKey& pubkeyOut,
                           KeyOriginInfo& originOut,
                           bool& hasOriginOut,
                           FlatSigningProvider& signingOut,
                           std::string& error,
                           bool allowXOnly = false,
                           CXOnlyPubKey* xonlyOut = nullptr,
                           const std::vector<CExtKey>* extKeys = nullptr) const = 0;
    virtual void CollectExtKeys(std::vector<CExtKey>& out) const {}
    virtual void CollectKeys(std::vector<CKey>& out) const {}
    virtual void CollectOrigins(std::vector<KeyOriginInfo>& out) const {}
};

class ConstPubkeyProvider final : public PubkeyProvider
{
private:
    bool m_hasOrigin{false};
    KeyOriginInfo m_origin;
    CPubKey m_pubkey;
    CXOnlyPubKey m_xonly;
    bool m_isXOnly{false};
    CKey m_key;

public:
    ConstPubkeyProvider(bool hasOrigin, const KeyOriginInfo& origin, const CPubKey& pk, const CKey& key = CKey())
        : m_hasOrigin(hasOrigin), m_origin(origin), m_pubkey(pk), m_isXOnly(false), m_key(key)
    {
    }
    ConstPubkeyProvider(bool hasOrigin, const KeyOriginInfo& origin, const CXOnlyPubKey& xonly)
        : m_hasOrigin(hasOrigin), m_origin(origin), m_xonly(xonly), m_isXOnly(true)
    {
    }

    bool IsRange() const override { return false; }
    bool HasPrivateKey() const override { return m_key.IsValid(); }

    std::string ToString() const override
    {
        std::string s = m_hasOrigin ? FormatOriginPrefix(m_origin) : "";
        if (m_isXOnly) {
            s += HexStr(m_xonly.begin(), m_xonly.end());
        } else {
            s += HexStr(m_pubkey.begin(), m_pubkey.end());
        }
        return s;
    }

    bool ToPrivateString(const CKeyStore& store, std::string& out, const std::vector<CExtKey>* = nullptr) const override
    {
        std::string prefix = m_hasOrigin ? FormatOriginPrefix(m_origin) : "";
        if (m_key.IsValid()) {
            out = prefix + KeyIO::EncodeSecret(m_key);
            return true;
        }
        if (!m_isXOnly) {
            CKey k;
            if (store.GetKey(m_pubkey.GetID(), k) && k.IsValid()) {
                out = prefix + KeyIO::EncodeSecret(k);
                return true;
            }
        }
        out = ToString();
        return !m_isXOnly;
    }

    bool GetPubKey(int,
                   const CKeyStore* privStore,
                   CPubKey& pubkeyOut,
                   KeyOriginInfo& originOut,
                   bool& hasOriginOut,
                   FlatSigningProvider& signingOut,
                   std::string& error,
                   bool allowXOnly,
                   CXOnlyPubKey* xonlyOut,
                   const std::vector<CExtKey>* = nullptr) const override
    {
        hasOriginOut = m_hasOrigin;
        if (m_hasOrigin) originOut = m_origin;
        if (m_isXOnly) {
            if (!allowXOnly || !xonlyOut) {
                error = "x-only pubkey is only allowed in Taproot contexts";
                return false;
            }
            if (!m_xonly.IsFullyValid()) {
                error = "Invalid x-only pubkey";
                return false;
            }
            *xonlyOut = m_xonly;
            pubkeyOut = CPubKey();
            return true;
        }
        if (!m_pubkey.IsFullyValid()) {
            error = "Invalid public key";
            return false;
        }
        pubkeyOut = m_pubkey;
        const CKeyID id = m_pubkey.GetID();
        signingOut.pubkeys[id] = m_pubkey;
        if (m_hasOrigin) signingOut.origins[id] = m_origin;
        if (m_key.IsValid()) {
            signingOut.keys[id] = m_key;
        } else if (privStore) {
            CKey k;
            if (privStore->GetKey(id, k) && k.IsValid()) {
                signingOut.keys[id] = k;
            }
        }
        if (xonlyOut) {
            if (!m_pubkey.IsCompressed()) {
                error = "Taproot requires compressed/x-only public keys";
                return false;
            }
            *xonlyOut = CXOnlyPubKey(m_pubkey.begin() + 1, 32);
        }
        return true;
    }

    void CollectKeys(std::vector<CKey>& out) const override
    {
        if (m_key.IsValid()) out.push_back(m_key);
    }
    void CollectOrigins(std::vector<KeyOriginInfo>& out) const override
    {
        if (m_hasOrigin) out.push_back(m_origin);
    }
};

class BIP32PubkeyProvider final : public PubkeyProvider
{
private:
    bool m_hasOrigin{false};
    KeyOriginInfo m_origin;
    bool m_hasExtKey{false};
    CExtKey m_extkey;
    CExtPubKey m_extpubkey;
    std::vector<uint32_t> m_path;
    bool m_isRange{false};
    bool m_wildcardHardened{false};

public:
    BIP32PubkeyProvider(bool hasOrigin,
                        const KeyOriginInfo& origin,
                        bool hasExtKey,
                        const CExtKey& extkey,
                        const CExtPubKey& extpubkey,
                        std::vector<uint32_t> path,
                        bool isRange,
                        bool wildcardHardened)
        : m_hasOrigin(hasOrigin),
          m_origin(origin),
          m_hasExtKey(hasExtKey),
          m_extkey(extkey),
          m_extpubkey(extpubkey),
          m_path(std::move(path)),
          m_isRange(isRange),
          m_wildcardHardened(wildcardHardened)
    {
    }

    bool IsRange() const override { return m_isRange; }
    bool HasPrivateKey() const override { return m_hasExtKey; }

    std::string FormatPathSuffix() const
    {
        std::string s;
        for (uint32_t step : m_path) {
            s += "/";
            s += FormatHardenedStep(step);
        }
        if (m_isRange) {
            s += m_wildcardHardened ? "/*h" : "/*";
        }
        return s;
    }

    std::string ToString() const override
    {
        // Canonical public normalization: if xprv has hardened path steps, advance xpub to the last hardened step
        // so the serialized public descriptor never contains hardened steps on an xpub.
        size_t lastHardenedPlusOne = 0;
        for (size_t i = 0; i < m_path.size(); ++i) {
            if (m_path[i] & HARDENED_FLAG) {
                lastHardenedPlusOne = i + 1;
            }
        }
        if (m_hasExtKey && lastHardenedPlusOne > 0 && !m_wildcardHardened) {
            CExtKey cur = m_extkey;
            KeyOriginInfo mergedOrigin = m_origin;
            if (!m_hasOrigin) {
                CKeyID fpId = m_extpubkey.pubkey.GetID();
                std::memcpy(mergedOrigin.fingerprint, fpId.begin(), 4);
            }
            bool ok = true;
            for (size_t i = 0; i < lastHardenedPlusOne; ++i) {
                CExtKey next;
                if (!cur.Derive(next, m_path[i])) {
                    ok = false;
                    break;
                }
                cur = next;
                mergedOrigin.path.push_back(m_path[i]);
            }
            if (ok) {
                std::string s = FormatOriginPrefix(mergedOrigin) + KeyIO::EncodeExtPubKey(cur.Neuter());
                for (size_t i = lastHardenedPlusOne; i < m_path.size(); ++i) {
                    s += "/";
                    s += FormatHardenedStep(m_path[i]);
                }
                if (m_isRange) s += "/*";
                return s;
            }
        }

        std::string s = m_hasOrigin ? FormatOriginPrefix(m_origin) : "";
        s += KeyIO::EncodeExtPubKey(m_extpubkey);
        s += FormatPathSuffix();
        return s;
    }

    bool FindExtKey(const std::vector<CExtKey>* extKeys, CExtKey& foundOut) const
    {
        if (m_hasExtKey) {
            foundOut = m_extkey;
            return true;
        }
        if (extKeys) {
            for (const CExtKey& ek : *extKeys) {
                if (ek.key.IsValid() && ek.Neuter() == m_extpubkey) {
                    foundOut = ek;
                    return true;
                }
            }
        }
        return false;
    }

    bool ToPrivateString(const CKeyStore&, std::string& out, const std::vector<CExtKey>* extKeys = nullptr) const override
    {
        CExtKey ek;
        if (!FindExtKey(extKeys, ek)) {
            out = ToString();
            return false;
        }
        std::string s = m_hasOrigin ? FormatOriginPrefix(m_origin) : "";
        s += KeyIO::EncodeExtKey(ek);
        s += FormatPathSuffix();
        out = std::move(s);
        return true;
    }

    bool GetPubKey(int pos,
                   const CKeyStore*,
                   CPubKey& pubkeyOut,
                   KeyOriginInfo& originOut,
                   bool& hasOriginOut,
                   FlatSigningProvider& signingOut,
                   std::string& error,
                   bool,
                   CXOnlyPubKey* xonlyOut,
                   const std::vector<CExtKey>* extKeys = nullptr) const override
    {
        if (m_isRange && (pos < 0 || static_cast<uint64_t>(pos) >= HARDENED_FLAG)) {
            error = "Derivation position out of range";
            return false;
        }

        std::vector<uint32_t> fullSteps = m_path;
        if (m_isRange) {
            fullSteps.push_back(static_cast<uint32_t>(pos) | (m_wildcardHardened ? HARDENED_FLAG : 0U));
        }

        KeyOriginInfo fullOrigin;
        if (m_hasOrigin) {
            fullOrigin = m_origin;
        } else {
            const CKeyID rootId = m_extpubkey.pubkey.GetID();
            std::memcpy(fullOrigin.fingerprint, rootId.begin(), 4);
        }
        fullOrigin.path.insert(fullOrigin.path.end(), fullSteps.begin(), fullSteps.end());

        CPubKey derivedPub;
        CKey derivedKey;
        CExtKey ek;
        if (FindExtKey(extKeys, ek)) {
            CExtKey cur = ek;
            for (uint32_t step : fullSteps) {
                CExtKey next;
                if (!cur.Derive(next, step)) {
                    error = "Failed BIP32 private derivation";
                    return false;
                }
                cur = next;
            }
            derivedKey = cur.key;
            derivedPub = derivedKey.GetPubKey();
        } else {
            CExtPubKey cur = m_extpubkey;
            for (uint32_t step : fullSteps) {
                if (step & HARDENED_FLAG) {
                    error = "Cannot derive hardened child from extended public key";
                    return false;
                }
                CExtPubKey next;
                if (!cur.Derive(next, step)) {
                    error = "Failed BIP32 public derivation";
                    return false;
                }
                cur = next;
            }
            derivedPub = cur.pubkey;
        }

        if (!derivedPub.IsCompressed() || !derivedPub.IsFullyValid()) {
            error = "Derived invalid BIP32 public key";
            return false;
        }

        pubkeyOut = derivedPub;
        hasOriginOut = true;
        originOut = fullOrigin;

        const CKeyID id = derivedPub.GetID();
        signingOut.pubkeys[id] = derivedPub;
        signingOut.origins[id] = fullOrigin;
        if (derivedKey.IsValid()) {
            signingOut.keys[id] = derivedKey;
        }
        if (xonlyOut) {
            *xonlyOut = CXOnlyPubKey(derivedPub.begin() + 1, 32);
        }
        return true;
    }

    void CollectExtKeys(std::vector<CExtKey>& out) const override
    {
        if (!m_hasExtKey) return;
        size_t lastHardenedPlusOne = 0;
        for (size_t i = 0; i < m_path.size(); ++i) {
            if (m_path[i] & HARDENED_FLAG) {
                lastHardenedPlusOne = i + 1;
            }
        }
        if (lastHardenedPlusOne > 0 && !m_wildcardHardened) {
            CExtKey cur = m_extkey;
            bool ok = true;
            for (size_t i = 0; i < lastHardenedPlusOne; ++i) {
                CExtKey next;
                if (!cur.Derive(next, m_path[i])) {
                    ok = false;
                    memory_cleanse(next.chaincode.begin(), next.chaincode.size());
                    break;
                }
                cur = next;
                memory_cleanse(next.chaincode.begin(), next.chaincode.size());
            }
            if (ok) {
                out.push_back(cur);
                memory_cleanse(cur.chaincode.begin(), cur.chaincode.size());
                return;
            }
            memory_cleanse(cur.chaincode.begin(), cur.chaincode.size());
        }
        out.push_back(m_extkey);
    }
    void CollectOrigins(std::vector<KeyOriginInfo>& out) const override
    {
        if (m_hasOrigin) out.push_back(m_origin);
    }
};

class MuSigPubkeyProvider final : public PubkeyProvider
{
private:
    std::vector<std::unique_ptr<PubkeyProvider>> m_participants;
    std::vector<uint32_t> m_path;
    bool m_isRange{false};

public:
    MuSigPubkeyProvider(std::vector<std::unique_ptr<PubkeyProvider>> participants,
                        std::vector<uint32_t> path,
                        bool isRange)
        : m_participants(std::move(participants)), m_path(std::move(path)), m_isRange(isRange)
    {
    }

    bool IsRange() const override
    {
        if (m_isRange) return true;
        for (const auto& p : m_participants) {
            if (p->IsRange()) return true;
        }
        return false;
    }

    bool HasPrivateKey() const override
    {
        for (const auto& p : m_participants) {
            if (p->HasPrivateKey()) return true;
        }
        return false;
    }

    std::string ToString() const override
    {
        std::string s = "musig(";
        for (size_t i = 0; i < m_participants.size(); ++i) {
            if (i > 0) s += ",";
            s += m_participants[i]->ToString();
        }
        s += ")";
        for (uint32_t step : m_path) {
            s += "/";
            s += FormatHardenedStep(step);
        }
        if (m_isRange) s += "/*";
        return s;
    }

    bool ToPrivateString(const CKeyStore& store, std::string& out, const std::vector<CExtKey>* extKeys = nullptr) const override
    {
        std::string s = "musig(";
        bool anyPriv = false;
        for (size_t i = 0; i < m_participants.size(); ++i) {
            if (i > 0) s += ",";
            std::string partStr;
            if (m_participants[i]->ToPrivateString(store, partStr, extKeys)) {
                anyPriv = true;
            }
            s += partStr;
        }
        s += ")";
        for (uint32_t step : m_path) {
            s += "/";
            s += FormatHardenedStep(step);
        }
        if (m_isRange) s += "/*";
        out = std::move(s);
        return anyPriv;
    }

    bool GetPubKey(int pos,
                   const CKeyStore* privStore,
                   CPubKey& pubkeyOut,
                   KeyOriginInfo& originOut,
                   bool& hasOriginOut,
                   FlatSigningProvider& signingOut,
                   std::string& error,
                   bool,
                   CXOnlyPubKey* xonlyOut,
                   const std::vector<CExtKey>* extKeys = nullptr) const override
    {
        hasOriginOut = false;
        std::vector<CPubKey> pks;
        pks.reserve(m_participants.size());
        for (const auto& part : m_participants) {
            CPubKey pk;
            KeyOriginInfo partOrigin;
            bool partHasOrigin = false;
            if (!part->GetPubKey(pos, privStore, pk, partOrigin, partHasOrigin, signingOut, error, /*allowXOnly=*/false, nullptr, extKeys)) {
                return false;
            }
            if (!pk.IsCompressed() || !pk.IsFullyValid()) {
                error = "musig() participants must be compressed public keys";
                return false;
            }
            pks.push_back(pk);
        }

        std::vector<CPubKey> sortedPks;
        if (!musig2::SortPubKeys(pks, sortedPks)) {
            error = "Failed to sort musig() participant public keys";
            return false;
        }
        CXOnlyPubKey aggXOnly;
        musig2::KeyAggCache cache;
        CPubKey aggPubKey;
        if (!musig2::KeyAgg(sortedPks, aggXOnly, cache, /*fSort=*/false) ||
            !musig2::KeyAggGetPubKey(cache, aggPubKey) ||
            !aggPubKey.IsCompressed()) {
            error = "Failed to aggregate musig() participant keys";
            return false;
        }

        signingOut.musig2_participants[aggPubKey] = sortedPks;
        signingOut.pubkeys[aggPubKey.GetID()] = aggPubKey;

        if (!m_path.empty() || m_isRange) {
            if (m_isRange && (pos < 0 || static_cast<uint64_t>(pos) >= HARDENED_FLAG)) {
                error = "musig() derivation position out of range";
                return false;
            }
            CExtPubKey xpub{};
            xpub.nDepth = 0;
            std::memset(xpub.vchFingerprint, 0, sizeof(xpub.vchFingerprint));
            xpub.nChild = 0;
            xpub.chaincode = GetBIP328SyntheticChaincode();
            xpub.pubkey = aggPubKey;

            std::vector<uint32_t> steps = m_path;
            if (m_isRange) steps.push_back(static_cast<uint32_t>(pos));
            for (uint32_t step : steps) {
                if (step & HARDENED_FLAG) {
                    error = "Hardened derivation is forbidden after musig()";
                    return false;
                }
                CExtPubKey next;
                if (!xpub.Derive(next, step)) {
                    error = "Failed BIP-328 derivation on musig() aggregate key";
                    return false;
                }
                xpub = next;
            }
            pubkeyOut = xpub.pubkey;
            signingOut.pubkeys[pubkeyOut.GetID()] = pubkeyOut;
        } else {
            pubkeyOut = aggPubKey;
        }

        if (xonlyOut) {
            *xonlyOut = CXOnlyPubKey(pubkeyOut.begin() + 1, 32);
        }
        return true;
    }

    void CollectExtKeys(std::vector<CExtKey>& out) const override
    {
        for (const auto& p : m_participants) p->CollectExtKeys(out);
    }
    void CollectKeys(std::vector<CKey>& out) const override
    {
        for (const auto& p : m_participants) p->CollectKeys(out);
    }
    void CollectOrigins(std::vector<KeyOriginInfo>& out) const override
    {
        for (const auto& p : m_participants) p->CollectOrigins(out);
    }
};

std::unique_ptr<PubkeyProvider> ParsePubkeyExpr(const std::string& expr,
                                                bool allowXOnly,
                                                bool allowMusig,
                                                size_t depth,
                                                std::string& error)
{
    if (depth > MAX_DESC_DEPTH) {
        error = "Descriptor nesting exceeds maximum depth";
        return nullptr;
    }
    if (expr.empty()) {
        error = "Empty key expression";
        return nullptr;
    }

    bool hasOrigin = false;
    KeyOriginInfo origin;
    origin.clear();
    std::string body = expr;

    if (body[0] == '[') {
        const size_t close = body.find(']');
        if (close == std::string::npos || close == 1) {
            error = "Malformed key origin [...]";
            return nullptr;
        }
        const std::string originBody = body.substr(1, close - 1);
        body = body.substr(close + 1);
        if (body.empty()) {
            error = "Missing key after origin [...]";
            return nullptr;
        }

        const size_t firstSlash = originBody.find('/');
        const std::string fpHex = (firstSlash == std::string::npos) ? originBody : originBody.substr(0, firstSlash);
        if (fpHex.size() != 8 || !IsHex(fpHex)) {
            error = "Key origin fingerprint must be 8 hex characters";
            return nullptr;
        }
        const std::vector<unsigned char> fpBytes = ParseHex(fpHex);
        std::memcpy(origin.fingerprint, fpBytes.data(), 4);

        if (firstSlash != std::string::npos) {
            bool dummyWild = false;
            bool dummyHard = false;
            if (!ParseDerivationPath(originBody.substr(firstSlash), origin.path, dummyWild, dummyHard, error)) {
                return nullptr;
            }
            if (dummyWild) {
                error = "Wildcard '*' is not allowed inside key origin [...]";
                return nullptr;
            }
        }
        hasOrigin = true;
    }

    if (body.rfind("musig(", 0) == 0) {
        if (!allowMusig) {
            error = "musig() is not allowed in this context";
            return nullptr;
        }
        if (hasOrigin) {
            error = "Key origin [...] cannot precede musig(); place origins on participants";
            return nullptr;
        }
        // Find matching ')' for musig(...)
        int pDepth = 0;
        size_t closePos = std::string::npos;
        for (size_t i = 5; i < body.size(); ++i) {
            if (body[i] == '(') ++pDepth;
            else if (body[i] == ')') {
                --pDepth;
                if (pDepth == 0) {
                    closePos = i;
                    break;
                }
            }
        }
        if (closePos == std::string::npos) {
            error = "Unclosed musig(...) expression";
            return nullptr;
        }
        const std::string inner = body.substr(6, closePos - 6);
        const std::string pathStr = body.substr(closePos + 1);
        if (!pathStr.empty() && pathStr[0] != '/') {
            error = "Unexpected trailing characters after musig(...)";
            return nullptr;
        }
        std::vector<uint32_t> path;
        bool isRange = false;
        bool wildHard = false;
        if (!ParseDerivationPath(pathStr, path, isRange, wildHard, error)) {
            return nullptr;
        }
        if (wildHard) {
            error = "Hardened wildcard is not allowed after musig()";
            return nullptr;
        }
        for (uint32_t s : path) {
            if (s & HARDENED_FLAG) {
                error = "Hardened derivation is not allowed after musig()";
                return nullptr;
            }
        }

        const std::vector<std::string> rawParts = SplitTopLevelArgs(inner, error);
        if (!error.empty()) return nullptr;
        if (rawParts.size() < 2 || rawParts.size() > 256) {
            error = "musig() requires between 2 and 256 participant keys";
            return nullptr;
        }
        std::vector<std::unique_ptr<PubkeyProvider>> participants;
        bool anyPartRange = false;
        for (const std::string& pStr : rawParts) {
            auto p = ParsePubkeyExpr(pStr, /*allowXOnly=*/false, /*allowMusig=*/false, depth + 1, error);
            if (!p) return nullptr;
            if (p->IsRange()) anyPartRange = true;
            participants.push_back(std::move(p));
        }
        if (anyPartRange && isRange) {
            error = "musig() cannot have wildcard both on participants and after musig()";
            return nullptr;
        }
        return std::unique_ptr<PubkeyProvider>(new MuSigPubkeyProvider(std::move(participants), std::move(path), isRange));
    }

    const size_t slashPos = body.find('/');
    const std::string keyToken = (slashPos == std::string::npos) ? body : body.substr(0, slashPos);
    const std::string pathStr = (slashPos == std::string::npos) ? "" : body.substr(slashPos);

    if (keyToken.empty()) {
        error = "Missing key token";
        return nullptr;
    }

    // Check extended keys (xpub / xprv)
    if (pathStr.empty()) {
        CExtKey extKey = KeyIO::DecodeExtKey(keyToken);
        CExtPubKey extPub = extKey.key.IsValid() ? extKey.Neuter() : KeyIO::DecodeExtPubKey(keyToken);
        if (extKey.key.IsValid() || extPub.pubkey.IsCompressed()) {
            return std::unique_ptr<PubkeyProvider>(new BIP32PubkeyProvider(
                hasOrigin, origin, extKey.key.IsValid(), extKey, extPub, {}, false, false));
        }
    } else {
        CExtKey extKey = KeyIO::DecodeExtKey(keyToken);
        CExtPubKey extPub = extKey.key.IsValid() ? extKey.Neuter() : KeyIO::DecodeExtPubKey(keyToken);
        if (!extKey.key.IsValid() && !extPub.pubkey.IsCompressed()) {
            error = "Derivation path requires valid extended key (xpub/xprv)";
            return nullptr;
        }
        std::vector<uint32_t> path;
        bool isRange = false;
        bool wildHard = false;
        if (!ParseDerivationPath(pathStr, path, isRange, wildHard, error)) {
            return nullptr;
        }
        if (!extKey.key.IsValid()) {
            if (wildHard) {
                error = "Hardened wildcard requires xprv";
                return nullptr;
            }
            for (uint32_t s : path) {
                if (s & HARDENED_FLAG) {
                    error = "Hardened derivation requires xprv";
                    return nullptr;
                }
            }
        }
        return std::unique_ptr<PubkeyProvider>(new BIP32PubkeyProvider(
            hasOrigin, origin, extKey.key.IsValid(), extKey, extPub, std::move(path), isRange, wildHard));
    }

    // Check WIF private key
    CKey wifKey = KeyIO::DecodeSecret(keyToken);
    if (wifKey.IsValid()) {
        return std::unique_ptr<PubkeyProvider>(new ConstPubkeyProvider(hasOrigin, origin, wifKey.GetPubKey(), wifKey));
    }

    // Check hex public key
    if (!IsHex(keyToken)) {
        error = "Invalid key expression (not valid hex pubkey, WIF, xpub, or xprv)";
        return nullptr;
    }
    const std::vector<unsigned char> rawBytes = ParseHex(keyToken);
    if (rawBytes.size() == 32) {
        if (!allowXOnly) {
            error = "32-byte x-only public keys are only valid in Taproot descriptors";
            return nullptr;
        }
        const CXOnlyPubKey xonly(rawBytes);
        if (!xonly.IsFullyValid()) {
            error = "Invalid x-only public key";
            return nullptr;
        }
        return std::unique_ptr<PubkeyProvider>(new ConstPubkeyProvider(hasOrigin, origin, xonly));
    }
    if (rawBytes.size() == CPubKey::COMPRESSED_PUBLIC_KEY_SIZE || rawBytes.size() == CPubKey::PUBLIC_KEY_SIZE) {
        CPubKey pk(rawBytes);
        if (!pk.IsFullyValid()) {
            error = "Invalid public key";
            return nullptr;
        }
        return std::unique_ptr<PubkeyProvider>(new ConstPubkeyProvider(hasOrigin, origin, pk));
    }

    error = "Invalid hex public key length";
    return nullptr;
}

class DescriptorImpl : public Descriptor
{
protected:
    std::string m_type;

public:
    explicit DescriptorImpl(std::string type) : m_type(std::move(type)) {}
    std::string GetDescriptorType() const override { return m_type; }
    std::string ToString() const override { return AddDescriptorChecksum(ToStringNoChecksum()); }
};

enum class ScriptContext {
    TOP,
    P2SH,
    P2WSH,
    TAPSCRIPT
};

class PKDescriptor final : public DescriptorImpl
{
private:
    std::unique_ptr<PubkeyProvider> m_key;
    bool m_xonlyTapscript{false};

public:
    PKDescriptor(std::unique_ptr<PubkeyProvider> key, bool xonlyTapscript)
        : DescriptorImpl("pk"), m_key(std::move(key)), m_xonlyTapscript(xonlyTapscript)
    {
    }

    bool IsRange() const override { return m_key->IsRange(); }
    bool IsSolvable() const override { return true; }
    bool HasPrivateKeys() const override { return m_key->HasPrivateKey(); }
    std::string ToStringNoChecksum() const override { return "pk(" + m_key->ToString() + ")"; }

    bool ToPrivateString(const CKeyStore& store, std::string& out, const std::vector<CExtKey>* extKeys = nullptr) const override
    {
        std::string ks;
        const bool ok = m_key->ToPrivateString(store, ks, extKeys);
        out = AddDescriptorChecksum("pk(" + ks + ")");
        return ok;
    }

    bool Expand(int pos,
                const CKeyStore* privStore,
                std::vector<CScript>& output_scripts,
                FlatSigningProvider& out,
                std::string& error,
                const std::vector<CExtKey>* extKeys = nullptr) const override
    {
        CPubKey pk;
        KeyOriginInfo origin;
        bool hasOrigin = false;
        CXOnlyPubKey xonly;
        if (!m_key->GetPubKey(pos, privStore, pk, origin, hasOrigin, out, error, m_xonlyTapscript, m_xonlyTapscript ? &xonly : nullptr, extKeys)) {
            return false;
        }
        if (m_xonlyTapscript) {
            output_scripts = {CScript() << std::vector<unsigned char>(xonly.begin(), xonly.end()) << OP_CHECKSIG};
        } else {
            output_scripts = {GetScriptForRawPubKey(pk)};
        }
        return true;
    }

    void CollectExtKeys(std::vector<CExtKey>& v) const { m_key->CollectExtKeys(v); }
    void CollectKeys(std::vector<CKey>& v) const { m_key->CollectKeys(v); }
    void CollectOrigins(std::vector<KeyOriginInfo>& v) const { m_key->CollectOrigins(v); }
    std::vector<CExtKey> GetExtKeys() const override { std::vector<CExtKey> v; CollectExtKeys(v); return v; }
    std::vector<CKey> GetKeys() const override { std::vector<CKey> v; CollectKeys(v); return v; }
    std::vector<KeyOriginInfo> GetOrigins() const override { std::vector<KeyOriginInfo> v; CollectOrigins(v); return v; }
};

class PKHDescriptor final : public DescriptorImpl
{
private:
    std::unique_ptr<PubkeyProvider> m_key;

public:
    explicit PKHDescriptor(std::unique_ptr<PubkeyProvider> key)
        : DescriptorImpl("pkh"), m_key(std::move(key))
    {
    }

    bool IsRange() const override { return m_key->IsRange(); }
    bool IsSolvable() const override { return true; }
    bool HasPrivateKeys() const override { return m_key->HasPrivateKey(); }
    std::string ToStringNoChecksum() const override { return "pkh(" + m_key->ToString() + ")"; }

    bool ToPrivateString(const CKeyStore& store, std::string& out, const std::vector<CExtKey>* extKeys = nullptr) const override
    {
        std::string ks;
        const bool ok = m_key->ToPrivateString(store, ks, extKeys);
        out = AddDescriptorChecksum("pkh(" + ks + ")");
        return ok;
    }

    bool Expand(int pos,
                const CKeyStore* privStore,
                std::vector<CScript>& output_scripts,
                FlatSigningProvider& out,
                std::string& error,
                const std::vector<CExtKey>* extKeys = nullptr) const override
    {
        CPubKey pk;
        KeyOriginInfo origin;
        bool hasOrigin = false;
        if (!m_key->GetPubKey(pos, privStore, pk, origin, hasOrigin, out, error, false, nullptr, extKeys)) {
            return false;
        }
        output_scripts = {GetScriptForDestination(pk.GetID())};
        return true;
    }

    std::vector<CExtKey> GetExtKeys() const override { std::vector<CExtKey> v; m_key->CollectExtKeys(v); return v; }
    std::vector<CKey> GetKeys() const override { std::vector<CKey> v; m_key->CollectKeys(v); return v; }
    std::vector<KeyOriginInfo> GetOrigins() const override { std::vector<KeyOriginInfo> v; m_key->CollectOrigins(v); return v; }
};

class WPKHDescriptor final : public DescriptorImpl
{
private:
    std::unique_ptr<PubkeyProvider> m_key;

public:
    explicit WPKHDescriptor(std::unique_ptr<PubkeyProvider> key)
        : DescriptorImpl("wpkh"), m_key(std::move(key))
    {
    }

    bool IsRange() const override { return m_key->IsRange(); }
    bool IsSolvable() const override { return true; }
    bool HasPrivateKeys() const override { return m_key->HasPrivateKey(); }
    std::string ToStringNoChecksum() const override { return "wpkh(" + m_key->ToString() + ")"; }

    bool ToPrivateString(const CKeyStore& store, std::string& out, const std::vector<CExtKey>* extKeys = nullptr) const override
    {
        std::string ks;
        const bool ok = m_key->ToPrivateString(store, ks, extKeys);
        out = AddDescriptorChecksum("wpkh(" + ks + ")");
        return ok;
    }

    bool Expand(int pos,
                const CKeyStore* privStore,
                std::vector<CScript>& output_scripts,
                FlatSigningProvider& out,
                std::string& error,
                const std::vector<CExtKey>* extKeys = nullptr) const override
    {
        CPubKey pk;
        KeyOriginInfo origin;
        bool hasOrigin = false;
        if (!m_key->GetPubKey(pos, privStore, pk, origin, hasOrigin, out, error, false, nullptr, extKeys)) {
            return false;
        }
        if (!pk.IsCompressed()) {
            error = "SegWit wpkh() requires compressed public key";
            return false;
        }
        output_scripts = {GetScriptForDestination(WitnessV0KeyHash(pk.GetID()))};
        return true;
    }

    std::vector<CExtKey> GetExtKeys() const override { std::vector<CExtKey> v; m_key->CollectExtKeys(v); return v; }
    std::vector<CKey> GetKeys() const override { std::vector<CKey> v; m_key->CollectKeys(v); return v; }
    std::vector<KeyOriginInfo> GetOrigins() const override { std::vector<KeyOriginInfo> v; m_key->CollectOrigins(v); return v; }
};

class ComboDescriptor final : public DescriptorImpl
{
private:
    std::unique_ptr<PubkeyProvider> m_key;

public:
    explicit ComboDescriptor(std::unique_ptr<PubkeyProvider> key)
        : DescriptorImpl("combo"), m_key(std::move(key))
    {
    }

    bool IsRange() const override { return m_key->IsRange(); }
    bool IsSolvable() const override { return true; }
    bool HasPrivateKeys() const override { return m_key->HasPrivateKey(); }
    std::string ToStringNoChecksum() const override { return "combo(" + m_key->ToString() + ")"; }

    bool ToPrivateString(const CKeyStore& store, std::string& out, const std::vector<CExtKey>* extKeys = nullptr) const override
    {
        std::string ks;
        const bool ok = m_key->ToPrivateString(store, ks, extKeys);
        out = AddDescriptorChecksum("combo(" + ks + ")");
        return ok;
    }

    bool Expand(int pos,
                const CKeyStore* privStore,
                std::vector<CScript>& output_scripts,
                FlatSigningProvider& out,
                std::string& error,
                const std::vector<CExtKey>* extKeys = nullptr) const override
    {
        CPubKey pk;
        KeyOriginInfo origin;
        bool hasOrigin = false;
        if (!m_key->GetPubKey(pos, privStore, pk, origin, hasOrigin, out, error, false, nullptr, extKeys)) {
            return false;
        }
        output_scripts.clear();
        output_scripts.push_back(GetScriptForRawPubKey(pk));
        output_scripts.push_back(GetScriptForDestination(pk.GetID()));
        if (pk.IsCompressed()) {
            CScript p2wpkh = GetScriptForDestination(WitnessV0KeyHash(pk.GetID()));
            output_scripts.push_back(p2wpkh);
            output_scripts.push_back(GetScriptForDestination(CScriptID(p2wpkh)));
            out.scripts[CScriptID(p2wpkh)] = p2wpkh;
        }
        return true;
    }

    std::vector<CExtKey> GetExtKeys() const override { std::vector<CExtKey> v; m_key->CollectExtKeys(v); return v; }
    std::vector<CKey> GetKeys() const override { std::vector<CKey> v; m_key->CollectKeys(v); return v; }
    std::vector<KeyOriginInfo> GetOrigins() const override { std::vector<KeyOriginInfo> v; m_key->CollectOrigins(v); return v; }
};

class MultisigDescriptor final : public DescriptorImpl
{
private:
    int m_threshold{0};
    std::vector<std::unique_ptr<PubkeyProvider>> m_keys;
    bool m_sorted{false};
    bool m_tapscript{false};
    bool m_requireCompressed{false};

public:
    MultisigDescriptor(int threshold,
                       std::vector<std::unique_ptr<PubkeyProvider>> keys,
                       bool sorted,
                       bool tapscript,
                       bool requireCompressed)
        : DescriptorImpl(tapscript ? (sorted ? "sortedmulti_a" : "multi_a")
                                   : (sorted ? "sortedmulti" : "multi")),
          m_threshold(threshold),
          m_keys(std::move(keys)),
          m_sorted(sorted),
          m_tapscript(tapscript),
          m_requireCompressed(requireCompressed)
    {
    }

    bool IsRange() const override
    {
        for (const auto& k : m_keys) {
            if (k->IsRange()) return true;
        }
        return false;
    }

    bool IsSolvable() const override { return true; }

    bool HasPrivateKeys() const override
    {
        for (const auto& k : m_keys) {
            if (k->HasPrivateKey()) return true;
        }
        return false;
    }

    std::string ToStringNoChecksum() const override
    {
        std::string s = m_type + "(" + std::to_string(m_threshold);
        for (const auto& k : m_keys) {
            s += "," + k->ToString();
        }
        s += ")";
        return s;
    }

    bool ToPrivateString(const CKeyStore& store, std::string& out, const std::vector<CExtKey>* extKeys = nullptr) const override
    {
        std::string s = m_type + "(" + std::to_string(m_threshold);
        bool anyPriv = false;
        for (const auto& k : m_keys) {
            std::string ks;
            if (k->ToPrivateString(store, ks, extKeys)) anyPriv = true;
            s += "," + ks;
        }
        s += ")";
        out = AddDescriptorChecksum(s);
        return anyPriv;
    }

    bool Expand(int pos,
                const CKeyStore* privStore,
                std::vector<CScript>& output_scripts,
                FlatSigningProvider& out,
                std::string& error,
                const std::vector<CExtKey>* extKeys = nullptr) const override
    {
        if (m_tapscript) {
            std::vector<CXOnlyPubKey> xkeys;
            xkeys.reserve(m_keys.size());
            for (const auto& k : m_keys) {
                CPubKey pk;
                KeyOriginInfo origin;
                bool hasOrigin = false;
                CXOnlyPubKey xonly;
                if (!k->GetPubKey(pos, privStore, pk, origin, hasOrigin, out, error, /*allowXOnly=*/true, &xonly, extKeys)) {
                    return false;
                }
                xkeys.push_back(xonly);
            }
            if (m_sorted) {
                std::sort(xkeys.begin(), xkeys.end());
            }
            CScript script;
            for (size_t i = 0; i < xkeys.size(); ++i) {
                script << std::vector<unsigned char>(xkeys[i].begin(), xkeys[i].end());
                script << (i == 0 ? OP_CHECKSIG : OP_CHECKSIGADD);
            }
            script << static_cast<int64_t>(m_threshold) << OP_NUMEQUAL;
            output_scripts = {std::move(script)};
            return true;
        }

        std::vector<CPubKey> pubkeys;
        pubkeys.reserve(m_keys.size());
        for (const auto& k : m_keys) {
            CPubKey pk;
            KeyOriginInfo origin;
            bool hasOrigin = false;
            if (!k->GetPubKey(pos, privStore, pk, origin, hasOrigin, out, error, false, nullptr, extKeys)) {
                return false;
            }
            if (m_requireCompressed && !pk.IsCompressed()) {
                error = "SegWit multisig requires compressed public keys";
                return false;
            }
            pubkeys.push_back(pk);
        }
        if (m_sorted) {
            std::sort(pubkeys.begin(), pubkeys.end(), [](const CPubKey& a, const CPubKey& b) {
                return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end());
            });
        }
        output_scripts = {GetScriptForMultisig(m_threshold, pubkeys)};
        return true;
    }

    std::vector<CExtKey> GetExtKeys() const override
    {
        std::vector<CExtKey> v;
        for (const auto& k : m_keys) k->CollectExtKeys(v);
        return v;
    }
    std::vector<CKey> GetKeys() const override
    {
        std::vector<CKey> v;
        for (const auto& k : m_keys) k->CollectKeys(v);
        return v;
    }
    std::vector<KeyOriginInfo> GetOrigins() const override
    {
        std::vector<KeyOriginInfo> v;
        for (const auto& k : m_keys) k->CollectOrigins(v);
        return v;
    }
};

class SHDescriptor final : public DescriptorImpl
{
private:
    std::unique_ptr<Descriptor> m_subdescriptor;

public:
    explicit SHDescriptor(std::unique_ptr<Descriptor> sub)
        : DescriptorImpl("sh"), m_subdescriptor(std::move(sub))
    {
    }

    bool IsRange() const override { return m_subdescriptor->IsRange(); }
    bool IsSolvable() const override { return m_subdescriptor->IsSolvable(); }
    bool HasPrivateKeys() const override { return m_subdescriptor->HasPrivateKeys(); }
    std::string ToStringNoChecksum() const override { return "sh(" + m_subdescriptor->ToStringNoChecksum() + ")"; }

    bool ToPrivateString(const CKeyStore& store, std::string& out, const std::vector<CExtKey>* extKeys = nullptr) const override
    {
        std::string subWithCsum;
        const bool ok = m_subdescriptor->ToPrivateString(store, subWithCsum, extKeys);
        std::string stripped;
        std::string err;
        if (!CheckDescriptorChecksum(subWithCsum, stripped, err, false)) {
            stripped = m_subdescriptor->ToStringNoChecksum();
        }
        out = AddDescriptorChecksum("sh(" + stripped + ")");
        return ok;
    }

    bool Expand(int pos,
                const CKeyStore* privStore,
                std::vector<CScript>& output_scripts,
                FlatSigningProvider& out,
                std::string& error,
                const std::vector<CExtKey>* extKeys = nullptr) const override
    {
        std::vector<CScript> subScripts;
        if (!m_subdescriptor->Expand(pos, privStore, subScripts, out, error, extKeys)) {
            return false;
        }
        output_scripts.clear();
        for (const CScript& sub : subScripts) {
            if (sub.size() > MAX_SCRIPT_ELEMENT_SIZE) {
                error = "P2SH redeemScript exceeds MAX_SCRIPT_ELEMENT_SIZE (520 bytes)";
                return false;
            }
            const CScriptID sid(sub);
            out.scripts[sid] = sub;
            output_scripts.push_back(GetScriptForDestination(sid));
        }
        return true;
    }

    std::vector<CExtKey> GetExtKeys() const override { return m_subdescriptor->GetExtKeys(); }
    std::vector<CKey> GetKeys() const override { return m_subdescriptor->GetKeys(); }
    std::vector<KeyOriginInfo> GetOrigins() const override { return m_subdescriptor->GetOrigins(); }
};

class WSHDescriptor final : public DescriptorImpl
{
private:
    std::unique_ptr<Descriptor> m_subdescriptor;

public:
    explicit WSHDescriptor(std::unique_ptr<Descriptor> sub)
        : DescriptorImpl("wsh"), m_subdescriptor(std::move(sub))
    {
    }

    bool IsRange() const override { return m_subdescriptor->IsRange(); }
    bool IsSolvable() const override { return m_subdescriptor->IsSolvable(); }
    bool HasPrivateKeys() const override { return m_subdescriptor->HasPrivateKeys(); }
    std::string ToStringNoChecksum() const override { return "wsh(" + m_subdescriptor->ToStringNoChecksum() + ")"; }

    bool ToPrivateString(const CKeyStore& store, std::string& out, const std::vector<CExtKey>* extKeys = nullptr) const override
    {
        std::string subWithCsum;
        const bool ok = m_subdescriptor->ToPrivateString(store, subWithCsum, extKeys);
        std::string stripped;
        std::string err;
        if (!CheckDescriptorChecksum(subWithCsum, stripped, err, false)) {
            stripped = m_subdescriptor->ToStringNoChecksum();
        }
        out = AddDescriptorChecksum("wsh(" + stripped + ")");
        return ok;
    }

    bool Expand(int pos,
                const CKeyStore* privStore,
                std::vector<CScript>& output_scripts,
                FlatSigningProvider& out,
                std::string& error,
                const std::vector<CExtKey>* extKeys = nullptr) const override
    {
        std::vector<CScript> subScripts;
        if (!m_subdescriptor->Expand(pos, privStore, subScripts, out, error, extKeys)) {
            return false;
        }
        output_scripts.clear();
        for (const CScript& sub : subScripts) {
            if (sub.size() > MAX_STANDARD_P2WSH_SCRIPT_SIZE) {
                error = "P2WSH witnessScript exceeds MAX_STANDARD_P2WSH_SCRIPT_SIZE";
                return false;
            }
            uint256 witnessHash;
            CSHA256().Write(sub.data(), sub.size()).Finalize(witnessHash.begin());
            out.witness_scripts[witnessHash] = sub;
            out.scripts[CScriptID(sub)] = sub;
            output_scripts.push_back(GetScriptForDestination(WitnessV0ScriptHash(witnessHash)));
        }
        return true;
    }

    std::vector<CExtKey> GetExtKeys() const override { return m_subdescriptor->GetExtKeys(); }
    std::vector<CKey> GetKeys() const override { return m_subdescriptor->GetKeys(); }
    std::vector<KeyOriginInfo> GetOrigins() const override { return m_subdescriptor->GetOrigins(); }
};

class RawDescriptor final : public DescriptorImpl
{
private:
    CScript m_script;

public:
    explicit RawDescriptor(CScript script) : DescriptorImpl("raw"), m_script(std::move(script)) {}

    bool IsRange() const override { return false; }
    bool IsSolvable() const override { return false; }
    bool HasPrivateKeys() const override { return false; }
    std::string ToStringNoChecksum() const override { return "raw(" + HexStr(m_script.begin(), m_script.end()) + ")"; }
    bool ToPrivateString(const CKeyStore&, std::string& out, const std::vector<CExtKey>* = nullptr) const override { out = ToString(); return false; }

    bool Expand(int,
                const CKeyStore*,
                std::vector<CScript>& output_scripts,
                FlatSigningProvider&,
                std::string&,
                const std::vector<CExtKey>* = nullptr) const override
    {
        output_scripts = {m_script};
        return true;
    }
};

class AddressDescriptor final : public DescriptorImpl
{
private:
    CTxDestination m_dest;

public:
    explicit AddressDescriptor(CTxDestination dest) : DescriptorImpl("addr"), m_dest(std::move(dest)) {}

    bool IsRange() const override { return false; }
    bool IsSolvable() const override { return false; }
    bool HasPrivateKeys() const override { return false; }
    std::string ToStringNoChecksum() const override { return "addr(" + EncodeDestination(m_dest) + ")"; }
    bool ToPrivateString(const CKeyStore&, std::string& out, const std::vector<CExtKey>* = nullptr) const override { out = ToString(); return false; }

    bool Expand(int,
                const CKeyStore*,
                std::vector<CScript>& output_scripts,
                FlatSigningProvider&,
                std::string&,
                const std::vector<CExtKey>* = nullptr) const override
    {
        output_scripts = {GetScriptForDestination(m_dest)};
        return true;
    }
};

struct TapTreeNode {
    bool isLeaf{false};
    std::unique_ptr<Descriptor> leafDesc;
    std::unique_ptr<TapTreeNode> left;
    std::unique_ptr<TapTreeNode> right;

    bool IsRange() const
    {
        if (isLeaf) return leafDesc->IsRange();
        return left->IsRange() || right->IsRange();
    }
    bool HasPrivateKeys() const
    {
        if (isLeaf) return leafDesc->HasPrivateKeys();
        return left->HasPrivateKeys() || right->HasPrivateKeys();
    }
    std::string ToString() const
    {
        if (isLeaf) return leafDesc->ToStringNoChecksum();
        return "{" + left->ToString() + "," + right->ToString() + "}";
    }
    bool ToPrivateString(const CKeyStore& store, std::string& out, const std::vector<CExtKey>* extKeys = nullptr) const
    {
        if (isLeaf) {
            std::string withCsum;
            const bool ok = leafDesc->ToPrivateString(store, withCsum, extKeys);
            std::string err;
            if (!CheckDescriptorChecksum(withCsum, out, err, false)) {
                out = leafDesc->ToStringNoChecksum();
            }
            return ok;
        }
        std::string l, r;
        const bool okL = left->ToPrivateString(store, l, extKeys);
        const bool okR = right->ToPrivateString(store, r, extKeys);
        out = "{" + l + "," + r + "}";
        return okL || okR;
    }
    void CollectExtKeys(std::vector<CExtKey>& out) const
    {
        if (isLeaf) {
            auto v = leafDesc->GetExtKeys();
            out.insert(out.end(), v.begin(), v.end());
        } else {
            left->CollectExtKeys(out);
            right->CollectExtKeys(out);
        }
    }
    void CollectKeys(std::vector<CKey>& out) const
    {
        if (isLeaf) {
            auto v = leafDesc->GetKeys();
            out.insert(out.end(), v.begin(), v.end());
        } else {
            left->CollectKeys(out);
            right->CollectKeys(out);
        }
    }
    void CollectOrigins(std::vector<KeyOriginInfo>& out) const
    {
        if (isLeaf) {
            auto v = leafDesc->GetOrigins();
            out.insert(out.end(), v.begin(), v.end());
        } else {
            left->CollectOrigins(out);
            right->CollectOrigins(out);
        }
    }

    struct BuiltLeaf {
        CScript script;
        uint8_t leafVersion{0xc0};
        std::vector<uint256> merkleBranch;
    };

    bool Build(int pos,
               const CKeyStore* privStore,
               FlatSigningProvider& out,
               uint256& hashOut,
               std::vector<BuiltLeaf>& leavesOut,
               std::string& error,
               const std::vector<CExtKey>* extKeys = nullptr) const
    {
        if (isLeaf) {
            std::vector<CScript> scripts;
            if (!leafDesc->Expand(pos, privStore, scripts, out, error, extKeys) || scripts.size() != 1) {
                if (error.empty()) error = "Taproot leaf expansion failed";
                return false;
            }
            if (scripts[0].size() > MAX_SCRIPT_SIZE) {
                error = "Tapscript leaf exceeds MAX_SCRIPT_SIZE";
                return false;
            }
            BuiltLeaf bl;
            bl.script = std::move(scripts[0]);
            bl.leafVersion = 0xc0;
            hashOut = ComputeTapLeafHash(bl.leafVersion, bl.script);
            leavesOut.push_back(std::move(bl));
            return true;
        }
        uint256 hLeft, hRight;
        std::vector<BuiltLeaf> lLeaves, rLeaves;
        if (!left->Build(pos, privStore, out, hLeft, lLeaves, error, extKeys)) return false;
        if (!right->Build(pos, privStore, out, hRight, rLeaves, error, extKeys)) return false;
        for (auto& l : lLeaves) l.merkleBranch.push_back(hRight);
        for (auto& r : rLeaves) r.merkleBranch.push_back(hLeft);
        hashOut = ComputeTapBranchHash(hLeft, hRight);
        leavesOut.insert(leavesOut.end(), std::make_move_iterator(lLeaves.begin()), std::make_move_iterator(lLeaves.end()));
        leavesOut.insert(leavesOut.end(), std::make_move_iterator(rLeaves.begin()), std::make_move_iterator(rLeaves.end()));
        return true;
    }
};

class TRDescriptor final : public DescriptorImpl
{
private:
    std::unique_ptr<PubkeyProvider> m_internalKey;
    std::unique_ptr<TapTreeNode> m_tree;

public:
    TRDescriptor(std::unique_ptr<PubkeyProvider> internalKey, std::unique_ptr<TapTreeNode> tree)
        : DescriptorImpl("tr"), m_internalKey(std::move(internalKey)), m_tree(std::move(tree))
    {
    }

    bool IsRange() const override { return m_internalKey->IsRange() || (m_tree && m_tree->IsRange()); }
    bool IsSolvable() const override { return true; }
    bool HasPrivateKeys() const override { return m_internalKey->HasPrivateKey() || (m_tree && m_tree->HasPrivateKeys()); }

    std::string ToStringNoChecksum() const override
    {
        if (m_tree) {
            return "tr(" + m_internalKey->ToString() + "," + m_tree->ToString() + ")";
        }
        return "tr(" + m_internalKey->ToString() + ")";
    }

    bool ToPrivateString(const CKeyStore& store, std::string& out, const std::vector<CExtKey>* extKeys = nullptr) const override
    {
        std::string ks;
        bool anyPriv = m_internalKey->ToPrivateString(store, ks, extKeys);
        std::string body = "tr(" + ks;
        if (m_tree) {
            std::string ts;
            if (m_tree->ToPrivateString(store, ts, extKeys)) anyPriv = true;
            body += "," + ts;
        }
        body += ")";
        out = AddDescriptorChecksum(body);
        return anyPriv;
    }

    bool Expand(int pos,
                const CKeyStore* privStore,
                std::vector<CScript>& output_scripts,
                FlatSigningProvider& out,
                std::string& error,
                const std::vector<CExtKey>* extKeys = nullptr) const override
    {
        CPubKey internalFullPk;
        KeyOriginInfo origin;
        bool hasOrigin = false;
        CXOnlyPubKey internalXOnly;
        if (!m_internalKey->GetPubKey(pos, privStore, internalFullPk, origin, hasOrigin, out, error, /*allowXOnly=*/true, &internalXOnly, extKeys)) {
            return false;
        }

        uint256 merkleRoot;
        bool hasMerkle = false;
        std::vector<TapTreeNode::BuiltLeaf> builtLeaves;
        if (m_tree) {
            hasMerkle = true;
            if (!m_tree->Build(pos, privStore, out, merkleRoot, builtLeaves, error, extKeys)) {
                return false;
            }
        }

        bool parity = false;
        const CPubKey tweaked = internalXOnly.CreateTapTweak(hasMerkle ? &merkleRoot : nullptr, &parity);
        if (!tweaked.IsCompressed() || !tweaked.IsValid()) {
            error = "Failed to tweak Taproot internal key";
            return false;
        }
        const CXOnlyPubKey outputKey(tweaked.begin() + 1, 32);

        TaprootSpendInfo spendInfo;
        spendInfo.internalPubKey = internalXOnly;
        if (internalFullPk.IsValid()) {
            spendInfo.internalKeyID = internalFullPk.GetID();
        } else {
            // Check if compressed even/odd candidate matches a key in privStore
            if (privStore) {
                for (unsigned char prefix : {0x02, 0x03}) {
                    std::vector<unsigned char> cand(33, prefix);
                    std::memcpy(cand.data() + 1, internalXOnly.begin(), 32);
                    CPubKey cp(cand);
                    if (cp.IsValid() && privStore->HaveKey(cp.GetID())) {
                        spendInfo.internalKeyID = cp.GetID();
                        break;
                    }
                }
            }
        }
        spendInfo.merkleRoot = merkleRoot;
        spendInfo.hasMerkleRoot = hasMerkle;

        for (const auto& leaf : builtLeaves) {
            std::vector<unsigned char> controlBlock;
            controlBlock.reserve(33 + 32 * leaf.merkleBranch.size());
            controlBlock.push_back(static_cast<unsigned char>((leaf.leafVersion & 0xfe) | (parity ? 1 : 0)));
            controlBlock.insert(controlBlock.end(), internalXOnly.begin(), internalXOnly.end());
            for (const uint256& sibling : leaf.merkleBranch) {
                controlBlock.insert(controlBlock.end(), sibling.begin(), sibling.end());
            }
            spendInfo.tapLeafScripts[std::move(controlBlock)] = std::make_pair(leaf.script, leaf.leafVersion);
        }

        out.taproot_spend_info[outputKey] = std::move(spendInfo);
        output_scripts = {GetScriptForDestination(WitnessV1Taproot(outputKey))};
        return true;
    }

    std::vector<CExtKey> GetExtKeys() const override
    {
        std::vector<CExtKey> v;
        m_internalKey->CollectExtKeys(v);
        if (m_tree) m_tree->CollectExtKeys(v);
        return v;
    }
    std::vector<CKey> GetKeys() const override
    {
        std::vector<CKey> v;
        m_internalKey->CollectKeys(v);
        if (m_tree) m_tree->CollectKeys(v);
        return v;
    }
    std::vector<KeyOriginInfo> GetOrigins() const override
    {
        std::vector<KeyOriginInfo> v;
        m_internalKey->CollectOrigins(v);
        if (m_tree) m_tree->CollectOrigins(v);
        return v;
    }
};

std::unique_ptr<Descriptor> ParseScriptDescriptor(const std::string& expr,
                                                  ScriptContext ctx,
                                                  size_t depth,
                                                  std::string& error);

std::unique_ptr<TapTreeNode> ParseTapTree(const std::string& expr, size_t depth, std::string& error)
{
    if (depth > MAX_TAP_TREE_DEPTH) {
        error = "Taproot script tree exceeds maximum depth";
        return nullptr;
    }
    if (expr.empty()) {
        error = "Empty Taproot script tree node";
        return nullptr;
    }
    if (expr[0] == '{') {
        if (expr.back() != '}') {
            error = "Unmatched '{' in Taproot tree";
            return nullptr;
        }
        const std::string inner = expr.substr(1, expr.size() - 2);
        const std::vector<std::string> branches = SplitTopLevelArgs(inner, error);
        if (!error.empty()) return nullptr;
        if (branches.size() != 2) {
            error = "Taproot branch {...} must have exactly 2 children";
            return nullptr;
        }
        auto left = ParseTapTree(branches[0], depth + 1, error);
        if (!left) return nullptr;
        auto right = ParseTapTree(branches[1], depth + 1, error);
        if (!right) return nullptr;
        std::unique_ptr<TapTreeNode> node(new TapTreeNode());
        node->isLeaf = false;
        node->left = std::move(left);
        node->right = std::move(right);
        return node;
    }

    auto leaf = ParseScriptDescriptor(expr, ScriptContext::TAPSCRIPT, depth + 1, error);
    if (!leaf) return nullptr;
    std::unique_ptr<TapTreeNode> node(new TapTreeNode());
    node->isLeaf = true;
    node->leafDesc = std::move(leaf);
    return node;
}

std::unique_ptr<Descriptor> ParseScriptDescriptor(const std::string& expr,
                                                  ScriptContext ctx,
                                                  size_t depth,
                                                  std::string& error)
{
    if (depth > MAX_DESC_DEPTH) {
        error = "Descriptor exceeds maximum recursion depth";
        return nullptr;
    }
    if (expr.empty()) {
        error = "Empty descriptor expression";
        return nullptr;
    }

    std::string func, inner;
    if (!ParseFuncExpr(expr, func, inner, error)) {
        return nullptr;
    }
    const std::vector<std::string> args = SplitTopLevelArgs(inner, error);
    if (!error.empty()) return nullptr;

    if (func == "pk") {
        if (args.size() != 1) {
            error = "pk() requires exactly 1 argument";
            return nullptr;
        }
        auto kp = ParsePubkeyExpr(args[0], /*allowXOnly=*/(ctx == ScriptContext::TAPSCRIPT), /*allowMusig=*/true, depth + 1, error);
        if (!kp) return nullptr;
        return std::unique_ptr<Descriptor>(new PKDescriptor(std::move(kp), ctx == ScriptContext::TAPSCRIPT));
    }

    if (func == "pkh") {
        if (ctx == ScriptContext::TAPSCRIPT) {
            error = "pkh() is not valid inside tr() script tree";
            return nullptr;
        }
        if (args.size() != 1) {
            error = "pkh() requires exactly 1 argument";
            return nullptr;
        }
        auto kp = ParsePubkeyExpr(args[0], /*allowXOnly=*/false, /*allowMusig=*/true, depth + 1, error);
        if (!kp) return nullptr;
        return std::unique_ptr<Descriptor>(new PKHDescriptor(std::move(kp)));
    }

    if (func == "wpkh") {
        if (ctx != ScriptContext::TOP && ctx != ScriptContext::P2SH) {
            error = "wpkh() can only be used at top level or inside sh()";
            return nullptr;
        }
        if (args.size() != 1) {
            error = "wpkh() requires exactly 1 argument";
            return nullptr;
        }
        auto kp = ParsePubkeyExpr(args[0], /*allowXOnly=*/false, /*allowMusig=*/true, depth + 1, error);
        if (!kp) return nullptr;
        return std::unique_ptr<Descriptor>(new WPKHDescriptor(std::move(kp)));
    }

    if (func == "combo") {
        if (ctx != ScriptContext::TOP) {
            error = "combo() can only be used at top level";
            return nullptr;
        }
        if (args.size() != 1) {
            error = "combo() requires exactly 1 argument";
            return nullptr;
        }
        auto kp = ParsePubkeyExpr(args[0], /*allowXOnly=*/false, /*allowMusig=*/false, depth + 1, error);
        if (!kp) return nullptr;
        return std::unique_ptr<Descriptor>(new ComboDescriptor(std::move(kp)));
    }

    if (func == "sh") {
        if (ctx != ScriptContext::TOP) {
            error = "sh() can only be used at top level";
            return nullptr;
        }
        if (args.size() != 1) {
            error = "sh() requires exactly 1 argument";
            return nullptr;
        }
        auto sub = ParseScriptDescriptor(args[0], ScriptContext::P2SH, depth + 1, error);
        if (!sub) return nullptr;
        const std::string subType = sub->GetDescriptorType();
        if (subType == "sh" || subType == "addr" || subType == "tr" || subType == "combo" ||
            subType == "multi_a" || subType == "sortedmulti_a") {
            error = "Invalid script inside sh()";
            return nullptr;
        }
        return std::unique_ptr<Descriptor>(new SHDescriptor(std::move(sub)));
    }

    if (func == "wsh") {
        if (ctx != ScriptContext::TOP && ctx != ScriptContext::P2SH) {
            error = "wsh() can only be used at top level or inside sh()";
            return nullptr;
        }
        if (args.size() != 1) {
            error = "wsh() requires exactly 1 argument";
            return nullptr;
        }
        auto sub = ParseScriptDescriptor(args[0], ScriptContext::P2WSH, depth + 1, error);
        if (!sub) return nullptr;
        const std::string subType = sub->GetDescriptorType();
        if (subType == "sh" || subType == "wsh" || subType == "wpkh" || subType == "addr" ||
            subType == "tr" || subType == "combo" || subType == "multi_a" || subType == "sortedmulti_a") {
            error = "Invalid script inside wsh()";
            return nullptr;
        }
        return std::unique_ptr<Descriptor>(new WSHDescriptor(std::move(sub)));
    }

    if (func == "multi" || func == "sortedmulti") {
        if (ctx == ScriptContext::TAPSCRIPT) {
            error = "Use multi_a() / sortedmulti_a() inside tr() script trees";
            return nullptr;
        }
        if (args.size() < 2) {
            error = func + "() requires threshold and at least 1 key";
            return nullptr;
        }
        int threshold = 0;
        if (!ParseNonNegativeInt(args[0], threshold, error)) {
            return nullptr;
        }
        const int numKeys = static_cast<int>(args.size() - 1);
        const int maxKeys = (ctx == ScriptContext::P2WSH) ? MAX_MULTISIG_KEYS : 16;
        if (threshold < 1 || numKeys < threshold || numKeys > maxKeys) {
            error = strprintf("Invalid %s threshold %d for %d keys", func, threshold, numKeys);
            return nullptr;
        }
        std::vector<std::unique_ptr<PubkeyProvider>> keys;
        keys.reserve(numKeys);
        for (size_t i = 1; i < args.size(); ++i) {
            auto kp = ParsePubkeyExpr(args[i], /*allowXOnly=*/false, /*allowMusig=*/false, depth + 1, error);
            if (!kp) return nullptr;
            keys.push_back(std::move(kp));
        }
        return std::unique_ptr<Descriptor>(new MultisigDescriptor(
            threshold, std::move(keys), func == "sortedmulti", /*tapscript=*/false, ctx == ScriptContext::P2WSH));
    }

    if (func == "multi_a" || func == "sortedmulti_a") {
        if (ctx != ScriptContext::TAPSCRIPT) {
            error = func + "() is only valid inside tr() script trees";
            return nullptr;
        }
        if (args.size() < 2) {
            error = func + "() requires threshold and at least 1 key";
            return nullptr;
        }
        int threshold = 0;
        if (!ParseNonNegativeInt(args[0], threshold, error)) {
            return nullptr;
        }
        const int numKeys = static_cast<int>(args.size() - 1);
        if (threshold < 1 || numKeys < threshold || numKeys > MAX_TAPSCRIPT_MULTI_KEYS) {
            error = strprintf("Invalid %s threshold %d for %d keys", func, threshold, numKeys);
            return nullptr;
        }
        std::vector<std::unique_ptr<PubkeyProvider>> keys;
        keys.reserve(numKeys);
        for (size_t i = 1; i < args.size(); ++i) {
            auto kp = ParsePubkeyExpr(args[i], /*allowXOnly=*/true, /*allowMusig=*/false, depth + 1, error);
            if (!kp) return nullptr;
            keys.push_back(std::move(kp));
        }
        return std::unique_ptr<Descriptor>(new MultisigDescriptor(
            threshold, std::move(keys), func == "sortedmulti_a", /*tapscript=*/true, true));
    }

    if (func == "tr") {
        if (ctx != ScriptContext::TOP) {
            error = "tr() can only be used at top level";
            return nullptr;
        }
        if (args.size() != 1 && args.size() != 2) {
            error = "tr() requires 1 or 2 arguments";
            return nullptr;
        }
        auto internalKey = ParsePubkeyExpr(args[0], /*allowXOnly=*/true, /*allowMusig=*/true, depth + 1, error);
        if (!internalKey) return nullptr;
        std::unique_ptr<TapTreeNode> tree;
        if (args.size() == 2) {
            tree = ParseTapTree(args[1], depth + 1, error);
            if (!tree) return nullptr;
        }
        return std::unique_ptr<Descriptor>(new TRDescriptor(std::move(internalKey), std::move(tree)));
    }

    if (func == "addr") {
        if (ctx != ScriptContext::TOP) {
            error = "addr() can only be used at top level";
            return nullptr;
        }
        if (args.size() != 1 || args[0].empty()) {
            error = "addr() requires 1 address argument";
            return nullptr;
        }
        const CTxDestination dest = DecodeDestination(args[0]);
        if (!IsValidDestination(dest)) {
            error = "Invalid address in addr()";
            return nullptr;
        }
        return std::unique_ptr<Descriptor>(new AddressDescriptor(dest));
    }

    if (func == "raw") {
        if (ctx != ScriptContext::TOP && ctx != ScriptContext::P2SH && ctx != ScriptContext::P2WSH && ctx != ScriptContext::TAPSCRIPT) {
            error = "raw() invalid context";
            return nullptr;
        }
        if (args.size() != 1 || (args[0].size() % 2) != 0 || !IsHex(args[0])) {
            error = "raw() requires valid even-length hex script";
            return nullptr;
        }
        if (args[0].size() / 2 > MAX_SCRIPT_SIZE) {
            error = "raw() script exceeds MAX_SCRIPT_SIZE";
            return nullptr;
        }
        const std::vector<unsigned char> rawBytes = ParseHex(args[0]);
        return std::unique_ptr<Descriptor>(new RawDescriptor(CScript(rawBytes.begin(), rawBytes.end())));
    }

    error = strprintf("Unknown descriptor function '%s'", func);
    return nullptr;
}

bool ExpandMultipathStrings(const std::string& stripped, std::vector<std::string>& out, std::string& error)
{
    out.clear();
    struct Slot {
        size_t start;
        size_t end;
        std::vector<std::string> items;
    };
    std::vector<Slot> slots;
    for (size_t i = 0; i < stripped.size(); ++i) {
        if (stripped[i] == '<') {
            if (slots.size() >= MAX_MULTIPATH_TUPLES) {
                error = "Too many multipath tuples in descriptor";
                return false;
            }
            const size_t close = stripped.find('>', i + 1);
            if (close == std::string::npos) {
                error = "Unclosed multipath '<...>'";
                return false;
            }
            const std::string inside = stripped.substr(i + 1, close - i - 1);
            if (inside.find('<') != std::string::npos) {
                error = "Nested multipath '<...>' is invalid";
                return false;
            }
            std::vector<std::string> items;
            std::set<std::string> seen;
            size_t segStart = 0;
            while (true) {
                const size_t sep = inside.find(';', segStart);
                const std::string item = (sep == std::string::npos) ? inside.substr(segStart) : inside.substr(segStart, sep - segStart);
                if (item.empty()) {
                    error = "Empty branch in multipath '<...>'";
                    return false;
                }
                if (item.find('*') != std::string::npos) {
                    error = "Wildcard '*' is not allowed inside multipath '<...>'";
                    return false;
                }
                // Validate derivation step(s) within multipath item
                bool dummyW = false, dummyH = false;
                std::vector<uint32_t> dummyPath;
                if (!ParseDerivationPath("/" + item, dummyPath, dummyW, dummyH, error)) {
                    return false;
                }
                if (!seen.insert(item).second) {
                    error = "Duplicate branch '" + item + "' in multipath '<...>'";
                    return false;
                }
                items.push_back(item);
                if (sep == std::string::npos) break;
                segStart = sep + 1;
            }
            if (items.size() > MAX_MULTIPATH_BRANCHES) {
                error = "Multipath tuple exceeds maximum branches (16)";
                return false;
            }
            if (!slots.empty() && items.size() != slots[0].items.size()) {
                error = "Mismatched multipath tuple lengths in descriptor";
                return false;
            }
            slots.push_back({i, close, std::move(items)});
            i = close;
        } else if (stripped[i] == '>') {
            error = "Unmatched '>' in descriptor";
            return false;
        }
    }

    if (slots.empty()) {
        out.push_back(stripped);
        return true;
    }

    const size_t nBranches = slots[0].items.size();
    out.reserve(nBranches);
    for (size_t b = 0; b < nBranches; ++b) {
        std::string expanded;
        size_t cursor = 0;
        for (const auto& sl : slots) {
            expanded.append(stripped, cursor, sl.start - cursor);
            expanded.append(sl.items[b]);
            cursor = sl.end + 1;
        }
        expanded.append(stripped, cursor, stripped.size() - cursor);
        out.push_back(std::move(expanded));
    }
    return true;
}

std::string FormatKeyWithOrigin(const CPubKey& pubkey, const std::map<CKeyID, KeyOriginInfo>* keyOrigins)
{
    std::string prefix;
    if (keyOrigins) {
        auto it = keyOrigins->find(pubkey.GetID());
        if (it != keyOrigins->end()) {
            const KeyOriginInfo& orig = it->second;
            const bool nonzeroFp = (orig.fingerprint[0] | orig.fingerprint[1] | orig.fingerprint[2] | orig.fingerprint[3]) != 0;
            if (nonzeroFp || !orig.path.empty()) {
                prefix = FormatOriginPrefix(orig);
            }
        }
    }
    return prefix + HexStr(pubkey.begin(), pubkey.end());
}

std::string InferScriptBody(const CScript& script,
                            const CKeyStore& keystore,
                            const std::map<CKeyID, KeyOriginInfo>* keyOrigins)
{
    txnouttype whichType = TX_NONSTANDARD;
    std::vector<std::vector<unsigned char>> vSolutions;
    if (!Solver(script, whichType, vSolutions)) {
        return "raw(" + HexStr(script.begin(), script.end()) + ")";
    }

    switch (whichType) {
    case TX_PUBKEY: {
        CPubKey pk(vSolutions[0]);
        if (pk.IsValid()) {
            return "pk(" + FormatKeyWithOrigin(pk, keyOrigins) + ")";
        }
        break;
    }
    case TX_PUBKEYHASH: {
        const CKeyID kid{uint160(vSolutions[0])};
        CPubKey pk;
        if (keystore.GetPubKey(kid, pk) && pk.IsValid()) {
            return "pkh(" + FormatKeyWithOrigin(pk, keyOrigins) + ")";
        }
        return "addr(" + EncodeDestination(kid) + ")";
    }
    case TX_WITNESS_V0_KEYHASH: {
        const CKeyID kid{uint160(vSolutions[0])};
        CPubKey pk;
        if (keystore.GetPubKey(kid, pk) && pk.IsCompressed() && pk.IsValid()) {
            return "wpkh(" + FormatKeyWithOrigin(pk, keyOrigins) + ")";
        }
        return "addr(" + EncodeDestination(WitnessV0KeyHash(kid)) + ")";
    }
    case TX_SCRIPTHASH: {
        const CScriptID sid{uint160(vSolutions[0])};
        CScript sub;
        if (keystore.GetCScript(sid, sub)) {
            return "sh(" + InferScriptBody(sub, keystore, keyOrigins) + ")";
        }
        return "addr(" + EncodeDestination(sid) + ")";
    }
    case TX_WITNESS_V0_SCRIPTHASH: {
        const uint256 whash{vSolutions[0]};
        CScript sub;
        if (keystore.GetWitnessScript(whash, sub)) {
            return "wsh(" + InferScriptBody(sub, keystore, keyOrigins) + ")";
        }
        return "addr(" + EncodeDestination(WitnessV0ScriptHash(whash)) + ")";
    }
    case TX_MULTISIG: {
        const int req = vSolutions.front()[0];
        std::string s = "multi(" + std::to_string(req);
        for (size_t i = 1; i + 1 < vSolutions.size(); ++i) {
            CPubKey pk(vSolutions[i]);
            s += "," + FormatKeyWithOrigin(pk, keyOrigins);
        }
        s += ")";
        return s;
    }
    case TX_WITNESS_V1_TAPROOT: {
        const CXOnlyPubKey qXOnly(vSolutions[0].data(), 32);
        TaprootSpendInfo tapInfo;
        if (keystore.GetTaprootSpendInfo(qXOnly, tapInfo) && tapInfo.internalPubKey.IsValid()) {
            if (!tapInfo.hasMerkleRoot && !tapInfo.internalKeyID.IsNull()) {
                CPubKey pk;
                if (keystore.GetPubKey(tapInfo.internalKeyID, pk) && pk.IsCompressed()) {
                    return "tr(" + FormatKeyWithOrigin(pk, keyOrigins) + ")";
                }
            }
            if (!tapInfo.hasMerkleRoot) {
                return "tr(" + HexStr(tapInfo.internalPubKey.begin(), tapInfo.internalPubKey.end()) + ")";
            }
        }
        return "addr(" + EncodeDestination(WitnessV1Taproot(qXOnly)) + ")";
    }
    default:
        break;
    }
    return "raw(" + HexStr(script.begin(), script.end()) + ")";
}

} // namespace

std::string DescriptorChecksum(const std::string& span)
{
    uint64_t c = 1;
    int cls = 0;
    int clscount = 0;
    for (const char ch : span) {
        const size_t pos = BIP380_INPUT_CHARSET.find(ch);
        if (pos == std::string::npos) {
            return "";
        }
        c = PolyMod(c, static_cast<int>(pos & 31));
        cls = cls * 3 + static_cast<int>(pos >> 5);
        if (++clscount == 3) {
            c = PolyMod(c, cls);
            cls = 0;
            clscount = 0;
        }
    }
    if (clscount > 0) {
        c = PolyMod(c, cls);
    }
    for (int j = 0; j < 8; ++j) {
        c = PolyMod(c, 0);
    }
    c ^= 1;

    std::string ret(8, ' ');
    for (int j = 0; j < 8; ++j) {
        ret[j] = BIP380_CHECKSUM_CHARSET[(c >> (5 * (7 - j))) & 31];
    }
    return ret;
}

std::string AddDescriptorChecksum(const std::string& desc)
{
    const std::string csum = DescriptorChecksum(desc);
    if (csum.empty()) return desc;
    return desc + "#" + csum;
}

bool CheckDescriptorChecksum(const std::string& desc,
                             std::string& strippedOut,
                             std::string& errorOut,
                             bool requireChecksum)
{
    errorOut.clear();
    const size_t hashPos = desc.find('#');
    if (hashPos == std::string::npos) {
        if (requireChecksum) {
            errorOut = "Missing checksum";
            return false;
        }
        for (const char ch : desc) {
            if (BIP380_INPUT_CHARSET.find(ch) == std::string::npos) {
                errorOut = "Invalid character in descriptor";
                return false;
            }
        }
        strippedOut = desc;
        return true;
    }

    if (desc.find('#', hashPos + 1) != std::string::npos) {
        errorOut = "Multiple '#' symbols in descriptor";
        return false;
    }
    strippedOut = desc.substr(0, hashPos);
    const std::string provided = desc.substr(hashPos + 1);
    if (provided.size() != 8) {
        errorOut = strprintf("Expected 8 character checksum, not %u characters", static_cast<unsigned>(provided.size()));
        return false;
    }
    for (const char ch : provided) {
        if (BIP380_CHECKSUM_CHARSET.find(ch) == std::string::npos) {
            errorOut = "Invalid character in checksum";
            return false;
        }
    }
    const std::string expected = DescriptorChecksum(strippedOut);
    if (expected.empty()) {
        errorOut = "Invalid character in descriptor";
        return false;
    }
    if (provided != expected) {
        errorOut = strprintf("Provided checksum '%s' does not match computed checksum '%s'", provided, expected);
        return false;
    }
    return true;
}

bool ParseDescriptors(const std::string& descriptor,
                      std::vector<std::unique_ptr<Descriptor>>& out,
                      std::string& error,
                      bool requireChecksum)
{
    out.clear();
    error.clear();
    std::string stripped;
    if (!CheckDescriptorChecksum(descriptor, stripped, error, requireChecksum)) {
        return false;
    }

    std::vector<std::string> expandedStrings;
    if (!ExpandMultipathStrings(stripped, expandedStrings, error)) {
        return false;
    }

    for (const std::string& singleExpr : expandedStrings) {
        auto parsed = ParseScriptDescriptor(singleExpr, ScriptContext::TOP, 0, error);
        if (!parsed) {
            out.clear();
            return false;
        }
        out.push_back(std::move(parsed));
    }
    return true;
}

std::unique_ptr<Descriptor> ParseDescriptor(const std::string& descriptor,
                                            std::string& error,
                                            bool requireChecksum)
{
    std::vector<std::unique_ptr<Descriptor>> vec;
    if (!ParseDescriptors(descriptor, vec, error, requireChecksum)) {
        return nullptr;
    }
    if (vec.size() != 1) {
        error = "Expected single descriptor (multipath is not allowed here)";
        return nullptr;
    }
    return std::move(vec[0]);
}

std::string InferDescriptor(const CScript& script,
                            const CKeyStore& keystore,
                            const std::map<CKeyID, KeyOriginInfo>* keyOrigins)
{
    return AddDescriptorChecksum(InferScriptBody(script, keystore, keyOrigins));
}

namespace {
std::vector<std::string> TokenizeDescriptorExpr(const std::string& expr)
{
    std::vector<std::string> tokens;
    std::string cur;
    auto isDelim = [](char c) {
        return c == '(' || c == ')' || c == ',' || c == '/' || c == '{' || c == '}';
    };
    for (char c : expr) {
        if (isDelim(c)) {
            if (!cur.empty()) {
                tokens.push_back(std::move(cur));
                cur.clear();
            }
            tokens.emplace_back(1, c);
        } else {
            cur.push_back(c);
        }
    }
    if (!cur.empty()) {
        tokens.push_back(std::move(cur));
    }
    return tokens;
}
} // namespace

bool GetCanonicalPublicMultipathDescriptor(const std::vector<std::unique_ptr<Descriptor>>& parsed,
                                           std::string& out,
                                           std::string& error)
{
    out.clear();
    error.clear();
    if (parsed.size() < 2) {
        error = "Multipath reconstruction requires at least 2 descriptor branches";
        return false;
    }

    std::vector<std::vector<std::string>> branchTokens;
    branchTokens.reserve(parsed.size());
    for (const auto& desc : parsed) {
        if (!desc) {
            error = "Null descriptor branch";
            return false;
        }
        branchTokens.push_back(TokenizeDescriptorExpr(desc->ToStringNoChecksum()));
    }

    const size_t tokCount = branchTokens[0].size();
    for (size_t b = 1; b < branchTokens.size(); ++b) {
        if (branchTokens[b].size() != tokCount) {
            error = "Cannot represent multipath descriptor as a canonical public multipath expression (branch structure mismatch)";
            return false;
        }
    }

    std::string combined;
    bool inOriginBrackets = false;
    size_t numTuples = 0;
    for (size_t t = 0; t < tokCount; ++t) {
        const std::string& first = branchTokens[0][t];
        bool allEqual = true;
        for (size_t b = 1; b < branchTokens.size(); ++b) {
            if (branchTokens[b][t] != first) {
                allEqual = false;
                break;
            }
        }

        if (allEqual) {
            for (char c : first) {
                if (c == '[') inOriginBrackets = true;
                else if (c == ']') inOriginBrackets = false;
            }
            combined += first;
            continue;
        }

        if (inOriginBrackets || t == 0 || branchTokens[0][t - 1] != "/") {
            error = "Cannot represent multipath descriptor with differing hardened or non-path keys as a canonical public multipath expression";
            return false;
        }

        if (++numTuples > MAX_MULTIPATH_TUPLES) {
            error = "Too many multipath tuples in canonical public descriptor";
            return false;
        }

        std::string tuple = "<";
        for (size_t b = 0; b < branchTokens.size(); ++b) {
            const std::string& tok = branchTokens[b][t];
            if (tok.empty()) {
                error = "Empty path token in multipath branch";
                return false;
            }
            std::vector<uint32_t> path;
            bool isW = false, isH = false;
            std::string pathErr;
            if (!ParseDerivationPath("/" + tok, path, isW, isH, pathErr) ||
                isW || isH || path.size() != 1 || (path[0] & HARDENED_FLAG) != 0) {
                error = "Cannot fold non-unhardened path token into canonical public multipath expression";
                return false;
            }
            if (b > 0) tuple += ";";
            tuple += tok;
        }
        tuple += ">";
        combined += tuple;
    }

    std::vector<std::unique_ptr<Descriptor>> roundTrip;
    if (!ParseDescriptors(combined, roundTrip, error, /*requireChecksum=*/false)) {
        error = "Reconstructed canonical public multipath descriptor failed validation";
        return false;
    }
    if (roundTrip.size() != parsed.size()) {
        error = "Reconstructed canonical public multipath branch count mismatch";
        return false;
    }
    for (const auto& d : roundTrip) {
        if (!d || d->HasPrivateKeys()) {
            error = "Canonical public multipath descriptor unexpectedly contained private keys";
            return false;
        }
    }

    out = AddDescriptorChecksum(combined);
    return !out.empty();
}
