// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_EVO_SHAREDMNOFFER_H
#define KRISTATECH_EVO_SHAREDMNOFFER_H

#include "amount.h"
#include "primitives/transaction.h"
#include "pubkey.h"
#include "serialize.h"
#include "sync.h"
#include "uint256.h"

#include <cstdint>
#include <map>
#include <string>
#include <vector>

class CCoinsViewCache;
class CKey;

namespace sharedmn {

/** KTIP-0013 open Shared Masternode offer (non-consensus discovery announcement). */
static constexpr uint8_t SHMN_OFFER_VERSION = 1;
static constexpr size_t MAX_OFFER_SERIALIZED_SIZE = 1024;
static constexpr int64_t MAX_OFFER_LIFETIME_SECS = 24 * 60 * 60;
static constexpr int64_t MAX_OFFER_CLOCK_SKEW_SECS = 10 * 60;
static constexpr size_t MAX_OFFER_CONTACT_LEN = 64;
static constexpr size_t MAX_OFFERS_IN_POOL = 256;
static constexpr int OFFER_MIN_FUNDS_CONFS = 15;
static constexpr int64_t OFFER_MIN_P2P_REPLACE_INTERVAL_SECS = 600;
static constexpr uint32_t DEFAULT_OFFER_CSV_LOCK = 8640; // ~3 days on 30s blocks
static constexpr const char* OFFER_PACKAGE_PREFIX = "KTSMOFFER1:";

class CSharedMNOffer
{
public:
    uint8_t nVersion{SHMN_OFFER_VERSION};
    uint32_t nNetworkMagic{0};
    CPubKey coordinatorPubKey;
    uint32_t nCsvLock{DEFAULT_OFFER_CSV_LOCK};
    uint16_t nAdminThreshold{0};
    CAmount nCollateral{0};
    CAmount nRefundFeeSat{0};
    uint8_t nOpenSlots{0};
    std::vector<uint16_t> vSlotShareBps; // slot 0 = coordinator's own slot
    int64_t nCreatedTime{0};
    int64_t nExpiresAt{0};
    COutPoint fundsOutpoint;
    std::string strContact;
    std::vector<unsigned char> vchSig;

    template <typename Stream>
    void SerializeUnsigned(Stream& s) const
    {
        ::Serialize(s, nVersion);
        ::Serialize(s, nNetworkMagic);
        ::Serialize(s, coordinatorPubKey);
        ::Serialize(s, nCsvLock);
        ::Serialize(s, nAdminThreshold);
        ::Serialize(s, nCollateral);
        ::Serialize(s, nRefundFeeSat);
        ::Serialize(s, nOpenSlots);
        const uint8_t nSlots = static_cast<uint8_t>(vSlotShareBps.size());
        ::Serialize(s, nSlots);
        for (uint16_t bps : vSlotShareBps) {
            ::Serialize(s, bps);
        }
        ::Serialize(s, nCreatedTime);
        ::Serialize(s, nExpiresAt);
        ::Serialize(s, fundsOutpoint);
        ::Serialize(s, strContact);
    }

    template <typename Stream>
    void Serialize(Stream& s) const
    {
        SerializeUnsigned(s);
        ::Serialize(s, vchSig);
    }

    template <typename Stream>
    void Unserialize(Stream& s)
    {
        ::Unserialize(s, nVersion);
        if (nVersion != SHMN_OFFER_VERSION) {
            throw std::ios_base::failure("unsupported shared MN offer version");
        }
        ::Unserialize(s, nNetworkMagic);
        ::Unserialize(s, coordinatorPubKey);
        ::Unserialize(s, nCsvLock);
        ::Unserialize(s, nAdminThreshold);
        ::Unserialize(s, nCollateral);
        ::Unserialize(s, nRefundFeeSat);
        ::Unserialize(s, nOpenSlots);
        uint8_t nSlots = 0;
        ::Unserialize(s, nSlots);
        if (nSlots == 0 || nSlots > 5) {
            throw std::ios_base::failure("invalid shared MN offer slot count");
        }
        vSlotShareBps.assign(nSlots, 0);
        for (uint8_t i = 0; i < nSlots; ++i) {
            ::Unserialize(s, vSlotShareBps[i]);
        }
        ::Unserialize(s, nCreatedTime);
        ::Unserialize(s, nExpiresAt);
        ::Unserialize(s, fundsOutpoint);
        ::Unserialize(s, LIMITED_STRING(strContact, MAX_OFFER_CONTACT_LEN));
        const uint64_t nSigLen = ::ReadCompactSize(s);
        if (nSigLen == 0 || nSigLen > 80) {
            throw std::ios_base::failure("invalid shared MN offer signature length");
        }
        vchSig.resize(nSigLen);
        s.read(reinterpret_cast<char*>(vchSig.data()), nSigLen);
    }

    /** Domain-separated hash of all fields except the signature; used as the stable offer ID. */
    uint256 GetSignHash() const;
    uint256 GetId() const { return GetSignHash(); }
    size_t GetSerializedSize() const;

    uint8_t GetTotalSlots() const { return static_cast<uint8_t>(vSlotShareBps.size()); }
    /** Amount (sat) the coordinator contributes for slot 0, computed with exact 128-bit integer math. */
    CAmount GetCoordinatorShareAmount() const;
    CAmount GetSlotAmount(size_t nSlot) const;

    bool Sign(const CKey& key);
    bool VerifySignature() const;
};

/** Network magic (pchMessageStart, little-endian) for the active chain. */
uint32_t GetActiveNetworkMagic();

/** Context-free checks: version, network, slots, shares, csv, admin_m, fee, times relative to nNow, contact, size, signature. */
bool CheckOfferContextFree(const CSharedMNOffer& offer, int64_t nNow, std::string& strErr, bool* pfTransientOut = nullptr);

/** Contextual checks: collateral amount for nNextHeight, and proof-of-funds UTXO (unspent, owned by coordinator via
 *  P2PKH/P2WPKH, >= coordinator share, >= OFFER_MIN_FUNDS_CONFS confirmations at nTipHeight). */
bool CheckOfferContextual(const CSharedMNOffer& offer, const CCoinsViewCache& view, int nTipHeight, std::string& strErr, bool* pfTransientOut = nullptr);

std::string EncodeOfferPackage(const CSharedMNOffer& offer);
bool DecodeOfferPackage(const std::string& strPackage, CSharedMNOffer& offerOut, std::string& strErr);

enum class OfferSource : uint8_t {
    LOCAL = 0,
    IMPORTED = 1,
    P2P = 2,
};

enum class OfferAddResult {
    ADDED,        //!< New offer accepted (relay it)
    REPLACED,     //!< Newer offer replaced an older one from the same coordinator / funds UTXO (relay it)
    DUPLICATE,    //!< Already known
    STALE,        //!< Older than the offer already held for this coordinator / funds UTXO
    POOL_FULL,    //!< Valid but the pool is full (drop without penalty)
    TRANSIENT,    //!< Expired, clock-skewed, or tip/UTXO-race failure (drop without penalty)
    INVALID,      //!< Fails validation (peer may be penalised)
};

struct COfferEntry {
    CSharedMNOffer offer;
    OfferSource source{OfferSource::P2P};
    int64_t nFirstSeen{0};
};

class CSharedMNOfferManager
{
private:
    mutable RecursiveMutex cs;
    std::map<uint256, COfferEntry> mapOffers;
    std::map<COutPoint, uint256> mapByFunds;
    std::map<CPubKey, uint256> mapByCoordinator;

    void EraseLocked(const uint256& id);

public:
    OfferAddResult AddOffer(const CSharedMNOffer& offer, OfferSource source, const CCoinsViewCache& view,
                            int nTipHeight, int64_t nNow, std::string& strErr, bool fAlreadyCheckedContextFree = false);
    /** Drop expired offers and offers whose proof-of-funds is no longer valid. Returns number removed. */
    size_t RemoveStale(const CCoinsViewCache& view, int nTipHeight, int64_t nNow);
    bool GetOffer(const uint256& id, COfferEntry& entryOut) const;
    bool HaveOffer(const uint256& id) const;
    std::vector<COfferEntry> GetOffers() const;
    size_t Size() const;
    void Clear();
};

extern CSharedMNOfferManager g_sharedMNOffers;

} // namespace sharedmn

#endif // KRISTATECH_EVO_SHAREDMNOFFER_H
