// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "crypto/musig2.h"

#include "crypto/sha256.h"
#include "random.h"
#include "support/cleanse.h"

#include <secp256k1.h>
#include <secp256k1_extrakeys.h>
#include <secp256k1_musig.h>

#include <algorithm>
#include <cassert>
#include <cstring>
#include <mutex>

namespace musig2 {

static_assert(KEYAGG_CACHE_SIZE == sizeof(secp256k1_musig_keyagg_cache), "KeyAggCache size mismatch");
static_assert(SECNONCE_SIZE == sizeof(secp256k1_musig_secnonce), "SecNonce size mismatch");
static_assert(SESSION_SIZE == sizeof(secp256k1_musig_session), "Session size mismatch");

namespace {

secp256k1_context* GetMuSig2Context()
{
    static secp256k1_context* ctx = []() {
        secp256k1_context* c = secp256k1_context_create(SECP256K1_CONTEXT_SIGN | SECP256K1_CONTEXT_VERIFY);
        assert(c != nullptr);
        unsigned char seed32[32];
        GetStrongRandBytes(seed32, sizeof(seed32));
        const int randomized = secp256k1_context_randomize(c, seed32);
        assert(randomized == 1);
        (void)randomized;
        memory_cleanse(seed32, sizeof(seed32));
        return c;
    }();
    return ctx;
}

bool ParseCompressedPubKey(const secp256k1_context* ctx, const CPubKey& pk, secp256k1_pubkey& out)
{
    if (!pk.IsCompressed() || !pk.IsFullyValid()) {
        return false;
    }
    return secp256k1_ec_pubkey_parse(ctx, &out, pk.begin(), pk.size()) == 1;
}

uint256 ComputeTapTweakHash(const unsigned char* pubkey32, const uint256* merkleRoot)
{
    unsigned char tagHash[32];
    CSHA256 shaTag;
    shaTag.Write(reinterpret_cast<const unsigned char*>("TapTweak"), 8);
    shaTag.Finalize(tagHash);

    CSHA256 sha;
    sha.Write(tagHash, 32);
    sha.Write(tagHash, 32);
    sha.Write(pubkey32, 32);
    if (merkleRoot != nullptr) {
        sha.Write(merkleRoot->begin(), 32);
    }
    uint256 result;
    sha.Finalize(result.begin());
    return result;
}

struct SecNonceWipeGuard {
    SecNonce& nonce;
    ~SecNonceWipeGuard() { nonce.Wipe(); }
};

} // namespace

SecNonce::~SecNonce()
{
    Wipe();
}

SecNonce::SecNonce(SecNonce&& other) noexcept
    : data(std::move(other.data)), ownerPubKey(other.ownerPubKey), fAvailable(other.fAvailable)
{
    other.Wipe();
}

SecNonce& SecNonce::operator=(SecNonce&& other) noexcept
{
    if (this != &other) {
        Wipe();
        data = std::move(other.data);
        ownerPubKey = other.ownerPubKey;
        fAvailable = other.fAvailable;
        other.Wipe();
    }
    return *this;
}

void SecNonce::Wipe()
{
    if (!data.empty()) {
        memory_cleanse(data.data(), data.size());
    }
    std::vector<unsigned char, secure_allocator<unsigned char>>().swap(data);
    ownerPubKey = CPubKey();
    fAvailable = false;
}

bool SortPubKeys(const std::vector<CPubKey>& pubkeysIn, std::vector<CPubKey>& sortedOut)
{
    sortedOut.clear();
    if (pubkeysIn.empty()) {
        return false;
    }
    for (const auto& pk : pubkeysIn) {
        if (!pk.IsCompressed() || !pk.IsFullyValid()) {
            return false;
        }
    }
    sortedOut = pubkeysIn;
    std::sort(sortedOut.begin(), sortedOut.end(), [](const CPubKey& a, const CPubKey& b) {
        return std::lexicographical_compare(a.begin(), a.end(), b.begin(), b.end());
    });
    return true;
}

bool KeyAgg(const std::vector<CPubKey>& pubkeys,
            CXOnlyPubKey& aggXOnlyOut,
            KeyAggCache& cacheOut,
            bool fSort)
{
    aggXOnlyOut = CXOnlyPubKey();
    cacheOut.fValid = false;
    memory_cleanse(cacheOut.data.data(), cacheOut.data.size());

    if (pubkeys.empty()) {
        return false;
    }

    const std::vector<CPubKey>* pList = &pubkeys;
    std::vector<CPubKey> sorted;
    if (fSort) {
        if (!SortPubKeys(pubkeys, sorted)) {
            return false;
        }
        pList = &sorted;
    }

    const secp256k1_context* ctx = GetMuSig2Context();
    std::vector<secp256k1_pubkey> parsed(pList->size());
    std::vector<const secp256k1_pubkey*> ptrs(pList->size());
    for (size_t i = 0; i < pList->size(); ++i) {
        if (!ParseCompressedPubKey(ctx, (*pList)[i], parsed[i])) {
            return false;
        }
        ptrs[i] = &parsed[i];
    }

    secp256k1_xonly_pubkey aggXOnly;
    secp256k1_musig_keyagg_cache rawCache;
    if (secp256k1_musig_pubkey_agg(ctx, &aggXOnly, &rawCache, ptrs.data(), ptrs.size()) != 1) {
        return false;
    }

    unsigned char xonly32[32];
    if (secp256k1_xonly_pubkey_serialize(ctx, xonly32, &aggXOnly) != 1) {
        return false;
    }
    aggXOnlyOut = CXOnlyPubKey(xonly32, sizeof(xonly32));
    std::memcpy(cacheOut.data.data(), &rawCache, sizeof(rawCache));
    cacheOut.fValid = aggXOnlyOut.IsFullyValid();
    return cacheOut.fValid;
}

bool KeyAggGetPubKey(const KeyAggCache& cache, CPubKey& aggPubKeyOut)
{
    aggPubKeyOut = CPubKey();
    if (!cache.IsValid()) {
        return false;
    }
    const secp256k1_context* ctx = GetMuSig2Context();
    secp256k1_musig_keyagg_cache rawCache;
    std::memcpy(&rawCache, cache.data.data(), sizeof(rawCache));

    secp256k1_pubkey pk;
    if (secp256k1_musig_pubkey_get(ctx, &pk, &rawCache) != 1) {
        return false;
    }
    unsigned char out33[33];
    size_t outLen = sizeof(out33);
    if (secp256k1_ec_pubkey_serialize(ctx, out33, &outLen, &pk, SECP256K1_EC_COMPRESSED) != 1 || outLen != 33) {
        return false;
    }
    aggPubKeyOut.Set(out33, out33 + 33);
    return aggPubKeyOut.IsFullyValid();
}

bool ApplyEcTweak(KeyAggCache& cache, const uint256& tweak, CPubKey& outputPubKeyOut)
{
    outputPubKeyOut = CPubKey();
    if (!cache.IsValid()) {
        return false;
    }
    const secp256k1_context* ctx = GetMuSig2Context();
    secp256k1_musig_keyagg_cache rawCache;
    std::memcpy(&rawCache, cache.data.data(), sizeof(rawCache));

    secp256k1_pubkey tweakedPk;
    if (secp256k1_musig_pubkey_ec_tweak_add(ctx, &tweakedPk, &rawCache, tweak.begin()) != 1) {
        return false;
    }
    unsigned char out33[33];
    size_t outLen = sizeof(out33);
    if (secp256k1_ec_pubkey_serialize(ctx, out33, &outLen, &tweakedPk, SECP256K1_EC_COMPRESSED) != 1 || outLen != 33) {
        return false;
    }
    outputPubKeyOut.Set(out33, out33 + 33);
    if (!outputPubKeyOut.IsFullyValid()) {
        outputPubKeyOut = CPubKey();
        return false;
    }
    std::memcpy(cache.data.data(), &rawCache, sizeof(rawCache));
    return true;
}

bool ApplyXOnlyTweak(KeyAggCache& cache,
                     const uint256& tweak,
                     CXOnlyPubKey& outputXOnlyOut,
                     bool* pParityOut)
{
    outputXOnlyOut = CXOnlyPubKey();
    if (pParityOut) {
        *pParityOut = false;
    }
    if (!cache.IsValid()) {
        return false;
    }

    const secp256k1_context* ctx = GetMuSig2Context();
    secp256k1_musig_keyagg_cache rawCache;
    std::memcpy(&rawCache, cache.data.data(), sizeof(rawCache));

    secp256k1_pubkey tweakedPk;
    if (secp256k1_musig_pubkey_xonly_tweak_add(ctx, &tweakedPk, &rawCache, tweak.begin()) != 1) {
        return false;
    }

    secp256k1_xonly_pubkey tweakedXOnly;
    int pkParity = 0;
    if (secp256k1_xonly_pubkey_from_pubkey(ctx, &tweakedXOnly, &pkParity, &tweakedPk) != 1) {
        return false;
    }

    unsigned char xonly32[32];
    if (secp256k1_xonly_pubkey_serialize(ctx, xonly32, &tweakedXOnly) != 1) {
        return false;
    }
    outputXOnlyOut = CXOnlyPubKey(xonly32, sizeof(xonly32));
    if (!outputXOnlyOut.IsFullyValid()) {
        outputXOnlyOut = CXOnlyPubKey();
        return false;
    }
    if (pParityOut) {
        *pParityOut = (pkParity != 0);
    }
    std::memcpy(cache.data.data(), &rawCache, sizeof(rawCache));
    return true;
}

bool ApplyTapTweak(KeyAggCache& cache,
                   const uint256* merkleRoot,
                   CXOnlyPubKey& outputXOnlyOut,
                   bool* pParityOut)
{
    outputXOnlyOut = CXOnlyPubKey();
    if (pParityOut) {
        *pParityOut = false;
    }
    CPubKey internalAggPk;
    if (!KeyAggGetPubKey(cache, internalAggPk)) {
        return false;
    }
    const CXOnlyPubKey internalXOnly(internalAggPk);
    if (!internalXOnly.IsFullyValid()) {
        return false;
    }
    const uint256 tapTweak = ComputeTapTweakHash(internalXOnly.begin(), merkleRoot);
    return ApplyXOnlyTweak(cache, tapTweak, outputXOnlyOut, pParityOut);
}

bool NonceGen(const CKey* pSecKey,
              const CPubKey& pubKey,
              SecNonce& secNonceOut,
              PubNonce& pubNonceOut,
              const uint256* pMsg,
              const KeyAggCache* pCache,
              const unsigned char* pExtraInput32,
              const unsigned char* pSessionSecRandOverride32)
{
    secNonceOut.Wipe();
    pubNonceOut.fill(0);

    const secp256k1_context* ctx = GetMuSig2Context();
    secp256k1_pubkey pk;
    if (!ParseCompressedPubKey(ctx, pubKey, pk)) {
        return false;
    }

    if (pSecKey != nullptr) {
        if (!pSecKey->IsValid() || pSecKey->GetPubKey() != pubKey) {
            return false;
        }
    }

    secp256k1_musig_keyagg_cache rawCache;
    const secp256k1_musig_keyagg_cache* pRawCache = nullptr;
    if (pCache != nullptr) {
        if (!pCache->IsValid()) {
            return false;
        }
        std::memcpy(&rawCache, pCache->data.data(), sizeof(rawCache));
        pRawCache = &rawCache;
    }

    unsigned char sessionSecRand32[32];
    if (pSessionSecRandOverride32 != nullptr) {
        std::memcpy(sessionSecRand32, pSessionSecRandOverride32, 32);
    } else {
        GetStrongRandBytes(sessionSecRand32, sizeof(sessionSecRand32));
    }

    secp256k1_musig_secnonce rawSecNonce;
    secp256k1_musig_pubnonce rawPubNonce;
    const int ok = secp256k1_musig_nonce_gen(
        ctx,
        &rawSecNonce,
        &rawPubNonce,
        sessionSecRand32,
        pSecKey ? pSecKey->begin() : nullptr,
        &pk,
        pMsg ? pMsg->begin() : nullptr,
        pRawCache,
        pExtraInput32);

    memory_cleanse(sessionSecRand32, sizeof(sessionSecRand32));

    if (ok != 1) {
        memory_cleanse(&rawSecNonce, sizeof(rawSecNonce));
        return false;
    }

    if (secp256k1_musig_pubnonce_serialize(ctx, pubNonceOut.data(), &rawPubNonce) != 1) {
        memory_cleanse(&rawSecNonce, sizeof(rawSecNonce));
        pubNonceOut.fill(0);
        return false;
    }

    secNonceOut.data.assign(SECNONCE_SIZE, 0);
    std::memcpy(secNonceOut.data.data(), &rawSecNonce, sizeof(rawSecNonce));
    memory_cleanse(&rawSecNonce, sizeof(rawSecNonce));
    secNonceOut.ownerPubKey = pubKey;
    secNonceOut.fAvailable = true;
    return true;
}

bool NonceAgg(const std::vector<PubNonce>& pubNonces, AggNonce& aggNonceOut)
{
    aggNonceOut.fill(0);
    if (pubNonces.empty()) {
        return false;
    }
    const secp256k1_context* ctx = GetMuSig2Context();
    std::vector<secp256k1_musig_pubnonce> parsed(pubNonces.size());
    std::vector<const secp256k1_musig_pubnonce*> ptrs(pubNonces.size());
    for (size_t i = 0; i < pubNonces.size(); ++i) {
        if (secp256k1_musig_pubnonce_parse(ctx, &parsed[i], pubNonces[i].data()) != 1) {
            return false;
        }
        ptrs[i] = &parsed[i];
    }

    secp256k1_musig_aggnonce aggNonce;
    if (secp256k1_musig_nonce_agg(ctx, &aggNonce, ptrs.data(), ptrs.size()) != 1) {
        return false;
    }
    return secp256k1_musig_aggnonce_serialize(ctx, aggNonceOut.data(), &aggNonce) == 1;
}

bool SessionInit(const AggNonce& aggNonce,
                 const uint256& msg,
                 const KeyAggCache& cache,
                 Session& sessionOut)
{
    sessionOut.fValid = false;
    sessionOut.data.fill(0);
    if (!cache.IsValid()) {
        return false;
    }

    const secp256k1_context* ctx = GetMuSig2Context();
    secp256k1_musig_aggnonce parsedAggNonce;
    if (secp256k1_musig_aggnonce_parse(ctx, &parsedAggNonce, aggNonce.data()) != 1) {
        return false;
    }

    secp256k1_musig_keyagg_cache rawCache;
    std::memcpy(&rawCache, cache.data.data(), sizeof(rawCache));

    secp256k1_musig_session rawSession;
    if (secp256k1_musig_nonce_process(ctx, &rawSession, &parsedAggNonce, msg.begin(), &rawCache) != 1) {
        return false;
    }

    std::memcpy(sessionOut.data.data(), &rawSession, sizeof(rawSession));
    sessionOut.fValid = true;
    return true;
}

bool PartialSign(SecNonce& secNonce,
                 const CKey& secKey,
                 const KeyAggCache& cache,
                 const Session& session,
                 PartialSig& partialSigOut)
{
    partialSigOut.fill(0);
    SecNonceWipeGuard wipeGuard{secNonce};

    if (!secNonce.IsAvailable() || !secKey.IsValid() || !cache.IsValid() || !session.IsValid()) {
        return false;
    }
    if (secKey.GetPubKey() != secNonce.OwnerPubKey()) {
        return false;
    }

    const secp256k1_context* ctx = GetMuSig2Context();
    secp256k1_keypair keypair;
    if (secp256k1_keypair_create(ctx, &keypair, secKey.begin()) != 1) {
        memory_cleanse(&keypair, sizeof(keypair));
        return false;
    }

    secp256k1_musig_secnonce rawSecNonce;
    if (secNonce.data.size() != sizeof(rawSecNonce)) {
        memory_cleanse(&keypair, sizeof(keypair));
        return false;
    }
    std::memcpy(&rawSecNonce, secNonce.data.data(), sizeof(rawSecNonce));
    // Immediately scrub secNonce before calling libsecp256k1 so even partial failure cannot reuse it.
    secNonce.Wipe();

    secp256k1_musig_keyagg_cache rawCache;
    std::memcpy(&rawCache, cache.data.data(), sizeof(rawCache));

    secp256k1_musig_session rawSession;
    std::memcpy(&rawSession, session.data.data(), sizeof(rawSession));

    secp256k1_musig_partial_sig partialSig;
    const int signOk = secp256k1_musig_partial_sign(ctx, &partialSig, &rawSecNonce, &keypair, &rawCache, &rawSession);
    memory_cleanse(&rawSecNonce, sizeof(rawSecNonce));
    memory_cleanse(&keypair, sizeof(keypair));

    if (signOk != 1) {
        return false;
    }
    return secp256k1_musig_partial_sig_serialize(ctx, partialSigOut.data(), &partialSig) == 1;
}

bool PartialSigVerify(const PartialSig& partialSig,
                      const PubNonce& pubNonce,
                      const CPubKey& pubKey,
                      const KeyAggCache& cache,
                      const Session& session)
{
    if (!cache.IsValid() || !session.IsValid()) {
        return false;
    }

    const secp256k1_context* ctx = GetMuSig2Context();
    secp256k1_musig_partial_sig parsedSig;
    if (secp256k1_musig_partial_sig_parse(ctx, &parsedSig, partialSig.data()) != 1) {
        return false;
    }
    secp256k1_musig_pubnonce parsedPubNonce;
    if (secp256k1_musig_pubnonce_parse(ctx, &parsedPubNonce, pubNonce.data()) != 1) {
        return false;
    }
    secp256k1_pubkey parsedPk;
    if (!ParseCompressedPubKey(ctx, pubKey, parsedPk)) {
        return false;
    }

    secp256k1_musig_keyagg_cache rawCache;
    std::memcpy(&rawCache, cache.data.data(), sizeof(rawCache));

    secp256k1_musig_session rawSession;
    std::memcpy(&rawSession, session.data.data(), sizeof(rawSession));

    return secp256k1_musig_partial_sig_verify(ctx, &parsedSig, &parsedPubNonce, &parsedPk, &rawCache, &rawSession) == 1;
}

bool PartialSigAgg(const Session& session,
                   const std::vector<PartialSig>& partialSigs,
                   std::vector<unsigned char>& sig64Out)
{
    sig64Out.clear();
    if (!session.IsValid() || partialSigs.empty()) {
        return false;
    }

    const secp256k1_context* ctx = GetMuSig2Context();
    std::vector<secp256k1_musig_partial_sig> parsed(partialSigs.size());
    std::vector<const secp256k1_musig_partial_sig*> ptrs(partialSigs.size());
    for (size_t i = 0; i < partialSigs.size(); ++i) {
        if (secp256k1_musig_partial_sig_parse(ctx, &parsed[i], partialSigs[i].data()) != 1) {
            return false;
        }
        ptrs[i] = &parsed[i];
    }

    secp256k1_musig_session rawSession;
    std::memcpy(&rawSession, session.data.data(), sizeof(rawSession));

    std::vector<unsigned char> out(64);
    if (secp256k1_musig_partial_sig_agg(ctx, out.data(), &rawSession, ptrs.data(), ptrs.size()) != 1) {
        return false;
    }
    sig64Out = std::move(out);
    return true;
}

namespace {
std::mutex& GetSecNonceWipersMutex()
{
    static std::mutex csSecNonceWipers;
    return csSecNonceWipers;
}
std::vector<SecNonceWipeHook>& GetSecNonceWipers()
{
    static std::vector<SecNonceWipeHook> wipers;
    return wipers;
}
} // namespace

void RegisterSecNonceWiper(SecNonceWipeHook fn)
{
    if (fn == nullptr) {
        return;
    }
    std::lock_guard<std::mutex> lock(GetSecNonceWipersMutex());
    auto& wipers = GetSecNonceWipers();
    if (std::find(wipers.begin(), wipers.end(), fn) == wipers.end()) {
        wipers.push_back(fn);
    }
}

void ClearActiveMuSig2SecNonces()
{
    std::vector<SecNonceWipeHook> snapshot;
    {
        std::lock_guard<std::mutex> lock(GetSecNonceWipersMutex());
        snapshot = GetSecNonceWipers();
    }
    for (SecNonceWipeHook fn : snapshot) {
        if (fn != nullptr) {
            fn();
        }
    }
}

} // namespace musig2
