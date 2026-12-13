// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "evo/sharedmnoffer.h"

#include "chainparams.h"
#include "coins.h"
#include "crypto/common.h"
#include "crypto/sha256.h"
#include "evo/deterministicmns.h"
#include "evo/sharedmn.h"
#include "hash.h"
#include "key.h"
#include "masternode.h"
#include "script/standard.h"
#include "streams.h"
#include "tinyformat.h"
#include "utilstrencodings.h"
#include "version.h"

#include <algorithm>

namespace sharedmn {

CSharedMNOfferManager g_sharedMNOffers;

static const std::string OFFER_SIGN_DOMAIN = "KRISTA_SHMN_OFFER_V1";

uint256 CSharedMNOffer::GetSignHash() const
{
    CHashWriter ss(SER_GETHASH, PROTOCOL_VERSION);
    ss << OFFER_SIGN_DOMAIN;
    SerializeUnsigned(ss);
    return ss.GetHash();
}

size_t CSharedMNOffer::GetSerializedSize() const
{
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << *this;
    return ss.size();
}

CAmount CSharedMNOffer::GetSlotAmount(size_t nSlot) const
{
    if (nSlot >= vSlotShareBps.size() || nCollateral <= 0) {
        return 0;
    }
    return static_cast<CAmount>((static_cast<unsigned __int128>(nCollateral) * vSlotShareBps[nSlot]) / dip3::SHARED_MN_TOTAL_BPS);
}

CAmount CSharedMNOffer::GetCoordinatorShareAmount() const
{
    return GetSlotAmount(0);
}

bool CSharedMNOffer::Sign(const CKey& key)
{
    if (!key.IsValid() || key.GetPubKey() != coordinatorPubKey) {
        return false;
    }
    std::vector<unsigned char> sig;
    if (!key.Sign(GetSignHash(), sig)) {
        return false;
    }
    vchSig = std::move(sig);
    return VerifySignature();
}

bool CSharedMNOffer::VerifySignature() const
{
    if (!coordinatorPubKey.IsCompressed() || !coordinatorPubKey.IsFullyValid() || vchSig.empty()) {
        return false;
    }
    if (!CPubKey::CheckLowS(vchSig)) {
        return false;
    }
    return coordinatorPubKey.VerifyStrictDER(GetSignHash(), vchSig);
}

uint32_t GetActiveNetworkMagic()
{
    const CMessageHeader::MessageStartChars& start = Params().MessageStart();
    return ReadLE32(reinterpret_cast<const unsigned char*>(start));
}

static bool IsPrintableContact(const std::string& s)
{
    for (unsigned char ch : s) {
        if (ch < 0x20 || ch > 0x7e) {
            return false;
        }
    }
    return true;
}

bool CheckOfferContextFree(const CSharedMNOffer& offer, int64_t nNow, std::string& strErr, bool* pfTransientOut)
{
    if (pfTransientOut) {
        *pfTransientOut = false;
    }
    if (offer.nVersion != SHMN_OFFER_VERSION) {
        strErr = "unsupported offer version";
        return false;
    }
    if (offer.nNetworkMagic != GetActiveNetworkMagic()) {
        strErr = "offer belongs to a different network";
        return false;
    }
    if (!offer.coordinatorPubKey.IsCompressed() || !offer.coordinatorPubKey.IsFullyValid()) {
        strErr = "coordinator public key must be a valid compressed secp256k1 key";
        return false;
    }
    const size_t nSlots = offer.vSlotShareBps.size();
    if (nSlots < 2 || nSlots > dip3::MAX_SHARED_MN_PAYEES) {
        strErr = strprintf("offer must have 2..%u slots", static_cast<unsigned>(dip3::MAX_SHARED_MN_PAYEES));
        return false;
    }
    if (offer.nOpenSlots == 0 || offer.nOpenSlots >= nSlots) {
        strErr = "open slot count must be in 1..(total slots - 1)";
        return false;
    }
    uint32_t nTotalBps = 0;
    for (uint16_t bps : offer.vSlotShareBps) {
        if (bps < dip3::MIN_SHARED_MN_SHARE_BPS || bps > dip3::SHARED_MN_TOTAL_BPS) {
            strErr = strprintf("each slot share must be in %u..%u bps", dip3::MIN_SHARED_MN_SHARE_BPS, dip3::SHARED_MN_TOTAL_BPS);
            return false;
        }
        nTotalBps += bps;
    }
    if (nTotalBps != dip3::SHARED_MN_TOTAL_BPS) {
        strErr = strprintf("slot shares must sum to %u bps", dip3::SHARED_MN_TOTAL_BPS);
        return false;
    }
    if (!ValidateCsvLock(offer.nCsvLock, strErr)) {
        return false;
    }
    if (offer.nAdminThreshold == 0 || offer.nAdminThreshold > nSlots) {
        strErr = "admin_m must be in 1..total slots";
        return false;
    }
    if (offer.nRefundFeeSat <= 0 || offer.nRefundFeeSat > MAX_CTV_REFUND_FEE ||
        offer.nCollateral <= 0 || offer.nRefundFeeSat >= offer.nCollateral) {
        strErr = "invalid collateral or refund fee";
        return false;
    }
    if (offer.nCreatedTime <= 0) {
        strErr = "offer creation time is invalid";
        return false;
    }
    if (offer.nCreatedTime > nNow + MAX_OFFER_CLOCK_SKEW_SECS) {
        if (pfTransientOut) *pfTransientOut = true;
        strErr = "offer creation time is in the future";
        return false;
    }
    if (offer.nExpiresAt <= nNow) {
        if (pfTransientOut) *pfTransientOut = true;
        strErr = "offer has expired";
        return false;
    }
    if (offer.nExpiresAt <= offer.nCreatedTime || offer.nExpiresAt - offer.nCreatedTime > MAX_OFFER_LIFETIME_SECS) {
        strErr = "offer lifetime must be positive and at most 24 hours";
        return false;
    }
    if (offer.fundsOutpoint.IsNull()) {
        strErr = "missing proof-of-funds outpoint";
        return false;
    }
    if (offer.strContact.size() > MAX_OFFER_CONTACT_LEN || !IsPrintableContact(offer.strContact)) {
        strErr = strprintf("contact note must be printable ASCII up to %u characters", static_cast<unsigned>(MAX_OFFER_CONTACT_LEN));
        return false;
    }
    if (offer.GetSerializedSize() > MAX_OFFER_SERIALIZED_SIZE) {
        strErr = "offer exceeds maximum serialized size";
        return false;
    }
    if (!offer.VerifySignature()) {
        strErr = "invalid coordinator signature";
        return false;
    }
    return true;
}

bool CheckOfferContextual(const CSharedMNOffer& offer, const CCoinsViewCache& view, int nTipHeight, std::string& strErr, bool* pfTransientOut)
{
    if (pfTransientOut) {
        *pfTransientOut = false;
    }
    if (offer.nCollateral != CMasternode::GetMasternodeNodeCollateral(nTipHeight + 1)) {
        strErr = "offer collateral does not match the network Masternode collateral";
        return false;
    }
    Coin coin;
    if (!view.GetCoin(offer.fundsOutpoint, coin) || coin.IsSpent()) {
        if (pfTransientOut) *pfTransientOut = true;
        strErr = "proof-of-funds UTXO is missing or spent";
        return false;
    }
    const CKeyID keyId = offer.coordinatorPubKey.GetID();
    if (coin.out.scriptPubKey != GetScriptForDestination(keyId) &&
        coin.out.scriptPubKey != GetScriptForDestination(WitnessV0KeyHash(keyId))) {
        strErr = "proof-of-funds UTXO is not owned by the coordinator key (P2PKH/P2WPKH required)";
        return false;
    }
    if (coin.out.nValue < offer.GetCoordinatorShareAmount()) {
        strErr = "proof-of-funds UTXO is smaller than the coordinator share";
        return false;
    }
    const int nConfs = (coin.nHeight > 0 && nTipHeight >= static_cast<int>(coin.nHeight))
        ? nTipHeight - static_cast<int>(coin.nHeight) + 1
        : 0;
    if (nConfs < OFFER_MIN_FUNDS_CONFS) {
        if (pfTransientOut) *pfTransientOut = true;
        strErr = strprintf("proof-of-funds UTXO needs at least %d confirmations", OFFER_MIN_FUNDS_CONFS);
        return false;
    }
    return true;
}

static std::string OfferPackageChecksum(const std::vector<unsigned char>& data)
{
    unsigned char digest[CSHA256::OUTPUT_SIZE];
    CSHA256().Write(data.data(), data.size()).Finalize(digest);
    return HexStr(digest, digest + 4);
}

std::string EncodeOfferPackage(const CSharedMNOffer& offer)
{
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << offer;
    const std::vector<unsigned char> data(ss.begin(), ss.end());
    return std::string(OFFER_PACKAGE_PREFIX) + EncodeBase64(data.data(), data.size()) + ":" + OfferPackageChecksum(data);
}

bool DecodeOfferPackage(const std::string& strPackageIn, CSharedMNOffer& offerOut, std::string& strErr)
{
    std::string strPackage = strPackageIn;
    strPackage.erase(std::remove_if(strPackage.begin(), strPackage.end(),
                                    [](unsigned char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t'; }),
                     strPackage.end());
    const std::string prefix(OFFER_PACKAGE_PREFIX);
    if (strPackage.size() > 4096 || strPackage.compare(0, prefix.size(), prefix) != 0) {
        strErr = "not a KTSMOFFER1 package";
        return false;
    }
    const std::string body = strPackage.substr(prefix.size());
    const size_t sep = body.rfind(':');
    if (sep == std::string::npos || body.size() - sep - 1 != 8) {
        strErr = "malformed offer package (missing checksum)";
        return false;
    }
    bool fInvalid = false;
    const std::vector<unsigned char> data = DecodeBase64(body.substr(0, sep).c_str(), &fInvalid);
    if (fInvalid || data.empty() || data.size() > MAX_OFFER_SERIALIZED_SIZE) {
        strErr = "malformed offer package (invalid base64 or size)";
        return false;
    }
    if (OfferPackageChecksum(data) != body.substr(sep + 1)) {
        strErr = "offer package checksum mismatch (copy error or tampering)";
        return false;
    }
    try {
        CDataStream ss(data, SER_NETWORK, PROTOCOL_VERSION);
        CSharedMNOffer offer;
        ss >> offer;
        if (!ss.empty()) {
            strErr = "offer package has trailing data";
            return false;
        }
        offerOut = std::move(offer);
    } catch (const std::exception& e) {
        strErr = std::string("failed to decode offer: ") + e.what();
        return false;
    }
    return true;
}

void CSharedMNOfferManager::EraseLocked(const uint256& id)
{
    auto it = mapOffers.find(id);
    if (it == mapOffers.end()) {
        return;
    }
    auto itF = mapByFunds.find(it->second.offer.fundsOutpoint);
    if (itF != mapByFunds.end() && itF->second == id) {
        mapByFunds.erase(itF);
    }
    auto itC = mapByCoordinator.find(it->second.offer.coordinatorPubKey);
    if (itC != mapByCoordinator.end() && itC->second == id) {
        mapByCoordinator.erase(itC);
    }
    mapOffers.erase(it);
}

OfferAddResult CSharedMNOfferManager::AddOffer(const CSharedMNOffer& offer, OfferSource source, const CCoinsViewCache& view,
                                               int nTipHeight, int64_t nNow, std::string& strErr, bool fAlreadyCheckedContextFree)
{
    bool fTransient = false;
    if (!fAlreadyCheckedContextFree && !CheckOfferContextFree(offer, nNow, strErr, &fTransient)) {
        return fTransient ? OfferAddResult::TRANSIENT : OfferAddResult::INVALID;
    }
    if (!CheckOfferContextual(offer, view, nTipHeight, strErr, &fTransient)) {
        return fTransient ? OfferAddResult::TRANSIENT : OfferAddResult::INVALID;
    }
    const uint256 id = offer.GetId();

    LOCK(cs);
    if (mapOffers.count(id)) {
        strErr = "offer already known";
        return OfferAddResult::DUPLICATE;
    }

    std::vector<uint256> vReplace;
    for (const uint256* pPrev : {mapByFunds.count(offer.fundsOutpoint) ? &mapByFunds[offer.fundsOutpoint] : nullptr,
                                 mapByCoordinator.count(offer.coordinatorPubKey) ? &mapByCoordinator[offer.coordinatorPubKey] : nullptr}) {
        if (!pPrev) continue;
        const auto itPrev = mapOffers.find(*pPrev);
        if (itPrev == mapOffers.end()) continue;
        if (offer.nCreatedTime <= itPrev->second.offer.nCreatedTime) {
            strErr = "a newer or equal offer already exists for this coordinator or proof-of-funds UTXO";
            return OfferAddResult::STALE;
        }
        if (source == OfferSource::P2P &&
            (offer.nCreatedTime - itPrev->second.offer.nCreatedTime) < OFFER_MIN_P2P_REPLACE_INTERVAL_SECS) {
            strErr = "Shared MN P2P offer replacement too frequent";
            return OfferAddResult::TRANSIENT;
        }
        vReplace.push_back(*pPrev);
    }

    if (vReplace.empty() && mapOffers.size() >= MAX_OFFERS_IN_POOL) {
        // Make room by dropping already-expired offers first
        std::vector<uint256> vExpired;
        for (const auto& kv : mapOffers) {
            if (kv.second.offer.nExpiresAt <= nNow) vExpired.push_back(kv.first);
        }
        for (const uint256& e : vExpired) EraseLocked(e);
        if (mapOffers.size() >= MAX_OFFERS_IN_POOL) {
            strErr = "offer pool is full";
            return OfferAddResult::POOL_FULL;
        }
    }

    for (const uint256& r : vReplace) {
        EraseLocked(r);
    }
    COfferEntry entry;
    entry.offer = offer;
    entry.source = source;
    entry.nFirstSeen = nNow;
    mapOffers.emplace(id, std::move(entry));
    mapByFunds[offer.fundsOutpoint] = id;
    mapByCoordinator[offer.coordinatorPubKey] = id;
    return vReplace.empty() ? OfferAddResult::ADDED : OfferAddResult::REPLACED;
}

size_t CSharedMNOfferManager::RemoveStale(const CCoinsViewCache& view, int nTipHeight, int64_t nNow)
{
    LOCK(cs);
    std::vector<uint256> vRemove;
    for (const auto& kv : mapOffers) {
        std::string err;
        if (kv.second.offer.nExpiresAt <= nNow || !CheckOfferContextual(kv.second.offer, view, nTipHeight, err)) {
            vRemove.push_back(kv.first);
        }
    }
    for (const uint256& id : vRemove) {
        EraseLocked(id);
    }
    return vRemove.size();
}

bool CSharedMNOfferManager::GetOffer(const uint256& id, COfferEntry& entryOut) const
{
    LOCK(cs);
    const auto it = mapOffers.find(id);
    if (it == mapOffers.end()) {
        return false;
    }
    entryOut = it->second;
    return true;
}

bool CSharedMNOfferManager::HaveOffer(const uint256& id) const
{
    LOCK(cs);
    return mapOffers.count(id) > 0;
}

std::vector<COfferEntry> CSharedMNOfferManager::GetOffers() const
{
    LOCK(cs);
    std::vector<COfferEntry> v;
    v.reserve(mapOffers.size());
    for (const auto& kv : mapOffers) {
        v.push_back(kv.second);
    }
    std::sort(v.begin(), v.end(), [](const COfferEntry& a, const COfferEntry& b) {
        return a.offer.nExpiresAt < b.offer.nExpiresAt;
    });
    return v;
}

size_t CSharedMNOfferManager::Size() const
{
    LOCK(cs);
    return mapOffers.size();
}

void CSharedMNOfferManager::Clear()
{
    LOCK(cs);
    mapOffers.clear();
    mapByFunds.clear();
    mapByCoordinator.clear();
}

} // namespace sharedmn
