// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_CRYPTO_MUSIG2_H
#define KRISTATECH_CRYPTO_MUSIG2_H

#include "allocators.h"
#include "key.h"
#include "pubkey.h"
#include "uint256.h"

#include <array>
#include <cstdint>
#include <vector>

namespace musig2 {

static constexpr size_t KEYAGG_CACHE_SIZE = 197;
static constexpr size_t SECNONCE_SIZE = 132;
static constexpr size_t PUBNONCE_SIZE = 66;
static constexpr size_t AGGNONCE_SIZE = 66;
static constexpr size_t SESSION_SIZE = 133;
static constexpr size_t PARTIAL_SIG_SIZE = 32;

using PubNonce = std::array<unsigned char, PUBNONCE_SIZE>;
using AggNonce = std::array<unsigned char, AGGNONCE_SIZE>;
using PartialSig = std::array<unsigned char, PARTIAL_SIG_SIZE>;

struct KeyAggCache {
    std::array<unsigned char, KEYAGG_CACHE_SIZE> data{};
    bool fValid{false};

    bool IsValid() const { return fValid; }
};

struct Session {
    std::array<unsigned char, SESSION_SIZE> data{};
    bool fValid{false};

    bool IsValid() const { return fValid; }
};

/**
 * Single-use secret nonce wrapper for BIP-327 MuSig2.
 * Non-copyable; automatically scrubbed on destruction and immediately upon PartialSign().
 */
class SecNonce {
private:
    std::vector<unsigned char, secure_allocator<unsigned char>> data;
    CPubKey ownerPubKey;
    bool fAvailable{false};

    friend bool NonceGen(const CKey* pSecKey,
                         const CPubKey& pubKey,
                         SecNonce& secNonceOut,
                         PubNonce& pubNonceOut,
                         const uint256* pMsg,
                         const KeyAggCache* pCache,
                         const unsigned char* pExtraInput32,
                         const unsigned char* pSessionSecRandOverride32);
    friend bool PartialSign(SecNonce& secNonce,
                            const CKey& secKey,
                            const KeyAggCache& cache,
                            const Session& session,
                            PartialSig& partialSigOut);

public:
    SecNonce() = default;
    ~SecNonce();

    SecNonce(const SecNonce&) = delete;
    SecNonce& operator=(const SecNonce&) = delete;

    SecNonce(SecNonce&& other) noexcept;
    SecNonce& operator=(SecNonce&& other) noexcept;

    bool IsAvailable() const { return fAvailable; }
    const CPubKey& OwnerPubKey() const { return ownerPubKey; }
    void Wipe();
};

/** Sort 33-byte compressed, fully-valid participant pubkeys lexicographically (BIP-327 KeySort). */
bool SortPubKeys(const std::vector<CPubKey>& pubkeysIn, std::vector<CPubKey>& sortedOut);

/** Aggregate participant compressed pubkeys into an x-only aggregate key and KeyAggCache. */
bool KeyAgg(const std::vector<CPubKey>& pubkeys,
            CXOnlyPubKey& aggXOnlyOut,
            KeyAggCache& cacheOut,
            bool fSort = true);

/** Extract the 33-byte compressed aggregate/tweaked pubkey stored inside a KeyAggCache. */
bool KeyAggGetPubKey(const KeyAggCache& cache, CPubKey& aggPubKeyOut);

/** Apply a plain 32-byte EC tweak to a KeyAggCache (e.g., BIP-32 derivation). */
bool ApplyEcTweak(KeyAggCache& cache, const uint256& tweak, CPubKey& outputPubKeyOut);

/** Apply a 32-byte x-only tweak to a KeyAggCache and return tweaked x-only pubkey + optional parity. */
bool ApplyXOnlyTweak(KeyAggCache& cache,
                     const uint256& tweak,
                     CXOnlyPubKey& outputXOnlyOut,
                     bool* pParityOut = nullptr);

/** Apply a BIP-341 TapTweak (optional Taproot Merkle root) to a KeyAggCache. */
bool ApplyTapTweak(KeyAggCache& cache,
                   const uint256* merkleRoot,
                   CXOnlyPubKey& outputXOnlyOut,
                   bool* pParityOut = nullptr);

/** Generate a fresh single-use SecNonce + 66-byte serialized PubNonce. */
bool NonceGen(const CKey* pSecKey,
              const CPubKey& pubKey,
              SecNonce& secNonceOut,
              PubNonce& pubNonceOut,
              const uint256* pMsg = nullptr,
              const KeyAggCache* pCache = nullptr,
              const unsigned char* pExtraInput32 = nullptr,
              const unsigned char* pSessionSecRandOverride32 = nullptr);

/** Aggregate 66-byte participant PubNonces into a 66-byte AggNonce. */
bool NonceAgg(const std::vector<PubNonce>& pubNonces, AggNonce& aggNonceOut);

/** Bind AggNonce, 32-byte message hash, and KeyAggCache into a signing Session. */
bool SessionInit(const AggNonce& aggNonce,
                 const uint256& msg,
                 const KeyAggCache& cache,
                 Session& sessionOut);

/** Produce a 32-byte partial signature and unconditionally wipe secNonce immediately. */
bool PartialSign(SecNonce& secNonce,
                 const CKey& secKey,
                 const KeyAggCache& cache,
                 const Session& session,
                 PartialSig& partialSigOut);

/** Verify an individual participant's 32-byte partial signature. */
bool PartialSigVerify(const PartialSig& partialSig,
                      const PubNonce& pubNonce,
                      const CPubKey& pubKey,
                      const KeyAggCache& cache,
                      const Session& session);

/** Aggregate partial signatures into a final 64-byte BIP-340 Schnorr signature. */
bool PartialSigAgg(const Session& session,
                   const std::vector<PartialSig>& partialSigs,
                   std::vector<unsigned char>& sig64Out);

/** Registry hooks for server/RPC-managed SecNonce tables to wipe on wallet lock / shutdown. */
using SecNonceWipeHook = void (*)();
void RegisterSecNonceWiper(SecNonceWipeHook fn);
void ClearActiveMuSig2SecNonces();

} // namespace musig2

#endif // KRISTATECH_CRYPTO_MUSIG2_H
