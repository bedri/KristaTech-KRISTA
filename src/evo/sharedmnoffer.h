// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_EVO_SHAREDMNOFFER_H
#define KRISTATECH_EVO_SHAREDMNOFFER_H

#include "amount.h"
#include "fs.h"
#include "primitives/transaction.h"
#include "pubkey.h"
#include "serialize.h"
#include "sync.h"
#include "uint256.h"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <utility>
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

static constexpr uint8_t SHMN_JOIN_VERSION = 1;
static constexpr size_t MAX_JOIN_SERIALIZED_SIZE = 768;
static constexpr size_t MAX_JOIN_PAYOUT_ADDR_LEN = 96;
static constexpr size_t MAX_JOINS_PER_OFFER = 16;
static constexpr size_t MAX_JOINS_IN_POOL = 512;
static constexpr int64_t JOIN_MIN_P2P_REPLACE_INTERVAL_SECS = 60;
static constexpr const char* JOIN_PACKAGE_PREFIX = "KTSMJOIN1:";

static constexpr uint8_t SHMN_CANCEL_VERSION = 1;
static constexpr size_t MAX_CANCEL_SERIALIZED_SIZE = 256;
static constexpr size_t MAX_CANCELS_IN_POOL = 512;
static constexpr const char* OFFER_PERSIST_FILENAME = "sharedmn_offers.dat";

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

/** KTIP-0013 signed proof-of-funds join request for an open Shared MN offer. */
class CSharedMNJoinRequest
{
public:
    uint8_t nVersion{SHMN_JOIN_VERSION};
    uint32_t nNetworkMagic{0};
    uint256 offerId;
    uint8_t nSlotIndex{1};
    CPubKey fundsPubKey;
    COutPoint fundsOutpoint;
    CPubKey participantPubKey;
    std::string strPayoutAddress;
    std::string strContact;
    int64_t nCreatedTime{0};
    int64_t nExpiresAt{0};
    std::vector<unsigned char> vchSig;

    template <typename Stream>
    void SerializeUnsigned(Stream& s) const
    {
        ::Serialize(s, nVersion);
        ::Serialize(s, nNetworkMagic);
        ::Serialize(s, offerId);
        ::Serialize(s, nSlotIndex);
        ::Serialize(s, fundsPubKey);
        ::Serialize(s, fundsOutpoint);
        ::Serialize(s, participantPubKey);
        ::Serialize(s, strPayoutAddress);
        ::Serialize(s, strContact);
        ::Serialize(s, nCreatedTime);
        ::Serialize(s, nExpiresAt);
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
        if (nVersion != SHMN_JOIN_VERSION) {
            throw std::ios_base::failure("unsupported shared MN join request version");
        }
        ::Unserialize(s, nNetworkMagic);
        ::Unserialize(s, offerId);
        ::Unserialize(s, nSlotIndex);
        ::Unserialize(s, fundsPubKey);
        ::Unserialize(s, fundsOutpoint);
        ::Unserialize(s, participantPubKey);
        ::Unserialize(s, LIMITED_STRING(strPayoutAddress, MAX_JOIN_PAYOUT_ADDR_LEN));
        ::Unserialize(s, LIMITED_STRING(strContact, MAX_OFFER_CONTACT_LEN));
        ::Unserialize(s, nCreatedTime);
        ::Unserialize(s, nExpiresAt);
        const uint64_t nSigLen = ::ReadCompactSize(s);
        if (nSigLen == 0 || nSigLen > 80) {
            throw std::ios_base::failure("invalid shared MN join request signature length");
        }
        vchSig.resize(nSigLen);
        s.read(reinterpret_cast<char*>(vchSig.data()), nSigLen);
    }

    uint256 GetSignHash() const;
    uint256 GetId() const { return GetSignHash(); }
    size_t GetSerializedSize() const;

    bool Sign(const CKey& fundsKey);
    bool VerifySignature() const;
};

bool CheckJoinRequestContextFree(const CSharedMNJoinRequest& req, int64_t nNow, std::string& strErr, bool* pfTransientOut = nullptr);
bool CheckJoinRequestContextual(const CSharedMNJoinRequest& req, const CSharedMNOffer& targetOffer,
                                const CCoinsViewCache& view, int nTipHeight, std::string& strErr,
                                bool* pfTransientOut = nullptr, CAmount* pnFundsValueOut = nullptr);

std::string EncodeJoinRequestPackage(const CSharedMNJoinRequest& req);
bool DecodeJoinRequestPackage(const std::string& strPackage, CSharedMNJoinRequest& reqOut, std::string& strErr);

/** KTIP-0013 signed coordinator cancellation for an open Shared MN offer. */
class CSharedMNOfferCancel
{
public:
    uint8_t nVersion{SHMN_CANCEL_VERSION};
    uint32_t nNetworkMagic{0};
    uint256 offerId;
    CPubKey coordinatorPubKey;
    int64_t nCancelTime{0};
    std::vector<unsigned char> vchSig;

    template <typename Stream>
    void SerializeUnsigned(Stream& s) const
    {
        ::Serialize(s, nVersion);
        ::Serialize(s, nNetworkMagic);
        ::Serialize(s, offerId);
        ::Serialize(s, coordinatorPubKey);
        ::Serialize(s, nCancelTime);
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
        if (nVersion != SHMN_CANCEL_VERSION) {
            throw std::ios_base::failure("unsupported shared MN offer cancel version");
        }
        ::Unserialize(s, nNetworkMagic);
        ::Unserialize(s, offerId);
        ::Unserialize(s, coordinatorPubKey);
        ::Unserialize(s, nCancelTime);
        const uint64_t nSigLen = ::ReadCompactSize(s);
        if (nSigLen == 0 || nSigLen > 80) {
            throw std::ios_base::failure("invalid shared MN offer cancel signature length");
        }
        vchSig.resize(nSigLen);
        s.read(reinterpret_cast<char*>(vchSig.data()), nSigLen);
    }

    uint256 GetSignHash() const;
    uint256 GetId() const { return GetSignHash(); }
    size_t GetSerializedSize() const;

    bool Sign(const CKey& coordinatorKey);
    bool VerifySignature() const;
};

bool CheckOfferCancelContextFree(const CSharedMNOfferCancel& cancel, int64_t nNow, std::string& strErr, bool* pfTransientOut = nullptr);

enum class OfferSource : uint8_t {
    LOCAL = 0,
    IMPORTED = 1,
    P2P = 2,
};

enum class OfferAddResult {
    ADDED,        //!< New offer accepted (relay it)
    REPLACED,     //!< Newer offer replaced an older one from the same coordinator / funds UTXO (relay it)
    DUPLICATE,    //!< Already known
    STALE,        //!< Older than the offer already held for this coordinator / funds UTXO (or cancelled)
    POOL_FULL,    //!< Valid but the pool is full (drop without penalty)
    TRANSIENT,    //!< Expired, clock-skewed, or tip/UTXO-race failure (drop without penalty)
    INVALID,      //!< Fails validation (peer may be penalised)
};

struct COfferEntry {
    CSharedMNOffer offer;
    OfferSource source{OfferSource::P2P};
    int64_t nFirstSeen{0};
};

struct CJoinRequestEntry {
    CSharedMNJoinRequest request;
    OfferSource source{OfferSource::P2P};
    int64_t nFirstSeen{0};
    CAmount nFundsValue{0};
};

struct COfferCancelEntry {
    CSharedMNOfferCancel cancel;
    OfferSource source{OfferSource::P2P};
    int64_t nFirstSeen{0};
    int64_t nExpiresAt{0};
};

class CSharedMNOfferManager
{
private:
    mutable RecursiveMutex cs;
    std::map<uint256, COfferEntry> mapOffers;
    std::map<COutPoint, uint256> mapByFunds;
    std::map<CPubKey, uint256> mapByCoordinator;

    std::map<uint256, CJoinRequestEntry> mapJoins;
    std::map<uint256, std::set<uint256>> mapJoinsByOffer;
    std::map<std::pair<uint256, COutPoint>, uint256> mapJoinByOfferAndFunds;
    std::map<std::pair<uint256, CPubKey>, uint256> mapJoinByOfferAndParticipant;

    std::map<uint256, COfferCancelEntry> mapCancels;
    std::map<uint256, uint256> mapCancelByOffer;

    void EraseLocked(const uint256& id);
    void EraseJoinLocked(const uint256& joinId);
    void EraseJoinsForOfferLocked(const uint256& offerId);
    void EraseCancelLocked(const uint256& cancelId);

public:
    OfferAddResult AddOffer(const CSharedMNOffer& offer, OfferSource source, const CCoinsViewCache& view,
                            int nTipHeight, int64_t nNow, std::string& strErr, bool fAlreadyCheckedContextFree = false);
    OfferAddResult AddJoinRequest(const CSharedMNJoinRequest& req, OfferSource source, const CCoinsViewCache& view,
                                  int nTipHeight, int64_t nNow, std::string& strErr, bool fAlreadyCheckedContextFree = false);
    OfferAddResult CancelOffer(const CSharedMNOfferCancel& cancel, OfferSource source, int64_t nNow,
                               std::string& strErr, bool fAlreadyCheckedContextFree = false);

    /** Drop expired/invalid offers, dependent/invalid join requests, and expired cancel tombstones. Returns total removed. */
    size_t RemoveStale(const CCoinsViewCache& view, int nTipHeight, int64_t nNow);

    bool GetOffer(const uint256& id, COfferEntry& entryOut) const;
    bool HaveOffer(const uint256& id) const;
    std::vector<COfferEntry> GetOffers() const;
    size_t Size() const;

    bool GetJoinRequest(const uint256& joinId, CJoinRequestEntry& entryOut) const;
    bool HaveJoinRequest(const uint256& joinId) const;
    std::vector<CJoinRequestEntry> GetJoinRequests() const;
    std::vector<CJoinRequestEntry> GetJoinRequestsForOffer(const uint256& offerId) const;
    size_t GetJoinRequestCountForOffer(const uint256& offerId) const;

    bool GetCancel(const uint256& cancelId, COfferCancelEntry& entryOut) const;
    bool HaveCancel(const uint256& cancelId) const;
    std::vector<COfferCancelEntry> GetCancels() const;
    bool IsOfferCancelled(const uint256& offerId) const;

    bool SaveToFile(const fs::path& path) const;
    size_t LoadFromFile(const fs::path& path, const CCoinsViewCache& view, int nTipHeight, int64_t nNow);

    void Clear();
};

extern CSharedMNOfferManager g_sharedMNOffers;

/** Atomically persist g_sharedMNOffers to GetDataDir()/sharedmn_offers.dat. Safe to call without cs_main. */
void PersistSharedMNOffersToDisk();

} // namespace sharedmn

#endif // KRISTATECH_EVO_SHAREDMNOFFER_H
