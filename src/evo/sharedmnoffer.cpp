// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "evo/sharedmnoffer.h"

#include "base58.h"
#include "chainparams.h"
#include "clientversion.h"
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
#include "util.h"
#include "utilstrencodings.h"
#include "version.h"

#include <algorithm>
#include <cstring>

namespace sharedmn {

CSharedMNOfferManager g_sharedMNOffers;

static const std::string OFFER_SIGN_DOMAIN = "KRISTA_SHMN_OFFER_V1";
static const std::string JOIN_SIGN_DOMAIN = "KRISTA_SHMN_JOIN_V1";
static const std::string CANCEL_SIGN_DOMAIN = "KRISTA_SHMN_CANCEL_V1";
static const char OFFER_PERSIST_MAGIC[4] = {'K', 'T', 'S', 'M'};
static constexpr uint32_t OFFER_PERSIST_VERSION = 1;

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

uint256 CSharedMNJoinRequest::GetSignHash() const
{
    CHashWriter ss(SER_GETHASH, PROTOCOL_VERSION);
    ss << JOIN_SIGN_DOMAIN;
    SerializeUnsigned(ss);
    return ss.GetHash();
}

size_t CSharedMNJoinRequest::GetSerializedSize() const
{
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << *this;
    return ss.size();
}

bool CSharedMNJoinRequest::Sign(const CKey& fundsKey)
{
    if (!fundsKey.IsValid() || fundsKey.GetPubKey() != fundsPubKey) {
        return false;
    }
    std::vector<unsigned char> sig;
    if (!fundsKey.Sign(GetSignHash(), sig)) {
        return false;
    }
    vchSig = std::move(sig);
    return VerifySignature();
}

bool CSharedMNJoinRequest::VerifySignature() const
{
    if (!fundsPubKey.IsCompressed() || !fundsPubKey.IsFullyValid() || vchSig.empty()) {
        return false;
    }
    if (!CPubKey::CheckLowS(vchSig)) {
        return false;
    }
    return fundsPubKey.VerifyStrictDER(GetSignHash(), vchSig);
}

bool CheckJoinRequestContextFree(const CSharedMNJoinRequest& req, int64_t nNow, std::string& strErr, bool* pfTransientOut)
{
    if (pfTransientOut) {
        *pfTransientOut = false;
    }
    if (req.nVersion != SHMN_JOIN_VERSION) {
        strErr = "unsupported join request version";
        return false;
    }
    if (req.nNetworkMagic != GetActiveNetworkMagic()) {
        strErr = "join request belongs to a different network";
        return false;
    }
    if (req.offerId.IsNull()) {
        strErr = "missing target offerId";
        return false;
    }
    if (req.nSlotIndex == 0 || req.nSlotIndex >= dip3::MAX_SHARED_MN_PAYEES) {
        strErr = strprintf("join slot index must be in 1..%u", static_cast<unsigned>(dip3::MAX_SHARED_MN_PAYEES - 1));
        return false;
    }
    if (!req.fundsPubKey.IsCompressed() || !req.fundsPubKey.IsFullyValid()) {
        strErr = "funds public key must be a valid compressed secp256k1 key";
        return false;
    }
    if (!req.participantPubKey.IsCompressed() || !req.participantPubKey.IsFullyValid()) {
        strErr = "participant public key must be a valid compressed secp256k1 key";
        return false;
    }
    if (req.fundsOutpoint.IsNull()) {
        strErr = "missing proof-of-funds outpoint";
        return false;
    }
    if (req.strPayoutAddress.empty() || req.strPayoutAddress.size() > MAX_JOIN_PAYOUT_ADDR_LEN) {
        strErr = "missing or oversized payout address";
        return false;
    }
    const CTxDestination payoutDest = DecodeDestination(req.strPayoutAddress);
    if (!IsValidDestination(payoutDest)) {
        strErr = "invalid payout address";
        return false;
    }
    if (req.strContact.size() > MAX_OFFER_CONTACT_LEN || !IsPrintableContact(req.strContact)) {
        strErr = strprintf("contact note must be printable ASCII up to %u characters", static_cast<unsigned>(MAX_OFFER_CONTACT_LEN));
        return false;
    }
    if (req.nCreatedTime <= 0) {
        strErr = "join request creation time is invalid";
        return false;
    }
    if (req.nCreatedTime > nNow + MAX_OFFER_CLOCK_SKEW_SECS) {
        if (pfTransientOut) *pfTransientOut = true;
        strErr = "join request creation time is in the future";
        return false;
    }
    if (req.nExpiresAt <= nNow) {
        if (pfTransientOut) *pfTransientOut = true;
        strErr = "join request has expired";
        return false;
    }
    if (req.nExpiresAt <= req.nCreatedTime || req.nExpiresAt - req.nCreatedTime > MAX_OFFER_LIFETIME_SECS) {
        strErr = "join request lifetime must be positive and at most 24 hours";
        return false;
    }
    if (req.GetSerializedSize() > MAX_JOIN_SERIALIZED_SIZE) {
        strErr = "join request exceeds maximum serialized size";
        return false;
    }
    if (!req.VerifySignature()) {
        strErr = "invalid join request signature";
        return false;
    }
    return true;
}

bool CheckJoinRequestContextual(const CSharedMNJoinRequest& req, const CSharedMNOffer& targetOffer,
                                const CCoinsViewCache& view, int nTipHeight, std::string& strErr,
                                bool* pfTransientOut, CAmount* pnFundsValueOut)
{
    if (pfTransientOut) {
        *pfTransientOut = false;
    }
    if (pnFundsValueOut) {
        *pnFundsValueOut = 0;
    }
    if (req.offerId != targetOffer.GetId()) {
        strErr = "join request offerId does not match target offer";
        return false;
    }
    if (req.nSlotIndex == 0 || req.nSlotIndex >= targetOffer.GetTotalSlots()) {
        strErr = "join request slot index is out of range for target offer";
        return false;
    }
    if (req.nExpiresAt > targetOffer.nExpiresAt) {
        strErr = "join request expiry exceeds target offer expiry";
        return false;
    }
    if (req.fundsOutpoint == targetOffer.fundsOutpoint) {
        strErr = "join request cannot reuse the coordinator proof-of-funds UTXO";
        return false;
    }
    Coin coin;
    if (!view.GetCoin(req.fundsOutpoint, coin) || coin.IsSpent()) {
        if (pfTransientOut) *pfTransientOut = true;
        strErr = "join request proof-of-funds UTXO is missing or spent";
        return false;
    }
    const CKeyID keyId = req.fundsPubKey.GetID();
    if (coin.out.scriptPubKey != GetScriptForDestination(keyId) &&
        coin.out.scriptPubKey != GetScriptForDestination(WitnessV0KeyHash(keyId))) {
        strErr = "join request proof-of-funds UTXO is not owned by fundsPubKey (P2PKH/P2WPKH required)";
        return false;
    }
    const CAmount nRequired = targetOffer.GetSlotAmount(req.nSlotIndex);
    if (nRequired <= 0 || coin.out.nValue < nRequired) {
        strErr = "join request proof-of-funds UTXO is smaller than the required slot share";
        return false;
    }
    const int nConfs = (coin.nHeight > 0 && nTipHeight >= static_cast<int>(coin.nHeight))
        ? nTipHeight - static_cast<int>(coin.nHeight) + 1
        : 0;
    if (nConfs < OFFER_MIN_FUNDS_CONFS) {
        if (pfTransientOut) *pfTransientOut = true;
        strErr = strprintf("join request proof-of-funds UTXO needs at least %d confirmations", OFFER_MIN_FUNDS_CONFS);
        return false;
    }
    if (pnFundsValueOut) {
        *pnFundsValueOut = coin.out.nValue;
    }
    return true;
}

std::string EncodeJoinRequestPackage(const CSharedMNJoinRequest& req)
{
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << req;
    const std::vector<unsigned char> data(ss.begin(), ss.end());
    return std::string(JOIN_PACKAGE_PREFIX) + EncodeBase64(data.data(), data.size()) + ":" + OfferPackageChecksum(data);
}

bool DecodeJoinRequestPackage(const std::string& strPackageIn, CSharedMNJoinRequest& reqOut, std::string& strErr)
{
    std::string strPackage = strPackageIn;
    strPackage.erase(std::remove_if(strPackage.begin(), strPackage.end(),
                                    [](unsigned char c) { return c == ' ' || c == '\n' || c == '\r' || c == '\t'; }),
                     strPackage.end());
    const std::string prefix(JOIN_PACKAGE_PREFIX);
    if (strPackage.size() > 4096 || strPackage.compare(0, prefix.size(), prefix) != 0) {
        strErr = "not a KTSMJOIN1 package";
        return false;
    }
    const std::string body = strPackage.substr(prefix.size());
    const size_t sep = body.rfind(':');
    if (sep == std::string::npos || body.size() - sep - 1 != 8) {
        strErr = "malformed join request package (missing checksum)";
        return false;
    }
    bool fInvalid = false;
    const std::vector<unsigned char> data = DecodeBase64(body.substr(0, sep).c_str(), &fInvalid);
    if (fInvalid || data.empty() || data.size() > MAX_JOIN_SERIALIZED_SIZE) {
        strErr = "malformed join request package (invalid base64 or size)";
        return false;
    }
    if (OfferPackageChecksum(data) != body.substr(sep + 1)) {
        strErr = "join request package checksum mismatch (copy error or tampering)";
        return false;
    }
    try {
        CDataStream ss(data, SER_NETWORK, PROTOCOL_VERSION);
        CSharedMNJoinRequest req;
        ss >> req;
        if (!ss.empty()) {
            strErr = "join request package has trailing data";
            return false;
        }
        reqOut = std::move(req);
    } catch (const std::exception& e) {
        strErr = std::string("failed to decode join request: ") + e.what();
        return false;
    }
    return true;
}

uint256 CSharedMNOfferCancel::GetSignHash() const
{
    CHashWriter ss(SER_GETHASH, PROTOCOL_VERSION);
    ss << CANCEL_SIGN_DOMAIN;
    SerializeUnsigned(ss);
    return ss.GetHash();
}

size_t CSharedMNOfferCancel::GetSerializedSize() const
{
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << *this;
    return ss.size();
}

bool CSharedMNOfferCancel::Sign(const CKey& coordinatorKey)
{
    if (!coordinatorKey.IsValid() || coordinatorKey.GetPubKey() != coordinatorPubKey) {
        return false;
    }
    std::vector<unsigned char> sig;
    if (!coordinatorKey.Sign(GetSignHash(), sig)) {
        return false;
    }
    vchSig = std::move(sig);
    return VerifySignature();
}

bool CSharedMNOfferCancel::VerifySignature() const
{
    if (!coordinatorPubKey.IsCompressed() || !coordinatorPubKey.IsFullyValid() || vchSig.empty()) {
        return false;
    }
    if (!CPubKey::CheckLowS(vchSig)) {
        return false;
    }
    return coordinatorPubKey.VerifyStrictDER(GetSignHash(), vchSig);
}

bool CheckOfferCancelContextFree(const CSharedMNOfferCancel& cancel, int64_t nNow, std::string& strErr, bool* pfTransientOut)
{
    if (pfTransientOut) {
        *pfTransientOut = false;
    }
    if (cancel.nVersion != SHMN_CANCEL_VERSION) {
        strErr = "unsupported offer cancel version";
        return false;
    }
    if (cancel.nNetworkMagic != GetActiveNetworkMagic()) {
        strErr = "offer cancel belongs to a different network";
        return false;
    }
    if (cancel.offerId.IsNull()) {
        strErr = "missing offerId in cancel message";
        return false;
    }
    if (!cancel.coordinatorPubKey.IsCompressed() || !cancel.coordinatorPubKey.IsFullyValid()) {
        strErr = "coordinator public key must be a valid compressed secp256k1 key";
        return false;
    }
    if (cancel.nCancelTime <= 0) {
        strErr = "invalid offer cancel timestamp";
        return false;
    }
    if (cancel.nCancelTime > nNow + MAX_OFFER_CLOCK_SKEW_SECS) {
        if (pfTransientOut) *pfTransientOut = true;
        strErr = "offer cancel timestamp is in the future";
        return false;
    }
    if (cancel.nCancelTime + MAX_OFFER_LIFETIME_SECS <= nNow) {
        if (pfTransientOut) *pfTransientOut = true;
        strErr = "offer cancel tombstone has expired";
        return false;
    }
    if (cancel.GetSerializedSize() > MAX_CANCEL_SERIALIZED_SIZE) {
        strErr = "offer cancel exceeds maximum serialized size";
        return false;
    }
    if (!cancel.VerifySignature()) {
        strErr = "invalid offer cancel signature";
        return false;
    }
    return true;
}

void CSharedMNOfferManager::EraseJoinLocked(const uint256& joinId)
{
    auto it = mapJoins.find(joinId);
    if (it == mapJoins.end()) {
        return;
    }
    const CSharedMNJoinRequest& req = it->second.request;
    auto itByOffer = mapJoinsByOffer.find(req.offerId);
    if (itByOffer != mapJoinsByOffer.end()) {
        itByOffer->second.erase(joinId);
        if (itByOffer->second.empty()) {
            mapJoinsByOffer.erase(itByOffer);
        }
    }
    const auto fundsKey = std::make_pair(req.offerId, req.fundsOutpoint);
    auto itF = mapJoinByOfferAndFunds.find(fundsKey);
    if (itF != mapJoinByOfferAndFunds.end() && itF->second == joinId) {
        mapJoinByOfferAndFunds.erase(itF);
    }
    const auto partKey = std::make_pair(req.offerId, req.participantPubKey);
    auto itP = mapJoinByOfferAndParticipant.find(partKey);
    if (itP != mapJoinByOfferAndParticipant.end() && itP->second == joinId) {
        mapJoinByOfferAndParticipant.erase(itP);
    }
    mapJoins.erase(it);
}

void CSharedMNOfferManager::EraseJoinsForOfferLocked(const uint256& offerId)
{
    auto itByOffer = mapJoinsByOffer.find(offerId);
    if (itByOffer == mapJoinsByOffer.end()) {
        return;
    }
    const std::vector<uint256> ids(itByOffer->second.begin(), itByOffer->second.end());
    for (const uint256& joinId : ids) {
        EraseJoinLocked(joinId);
    }
}

void CSharedMNOfferManager::EraseCancelLocked(const uint256& cancelId)
{
    auto it = mapCancels.find(cancelId);
    if (it == mapCancels.end()) {
        return;
    }
    auto itByOffer = mapCancelByOffer.find(it->second.cancel.offerId);
    if (itByOffer != mapCancelByOffer.end() && itByOffer->second == cancelId) {
        mapCancelByOffer.erase(itByOffer);
    }
    mapCancels.erase(it);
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
    EraseJoinsForOfferLocked(id);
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
    if (mapCancelByOffer.count(id)) {
        strErr = "offer has been cancelled by the coordinator";
        return OfferAddResult::STALE;
    }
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

OfferAddResult CSharedMNOfferManager::AddJoinRequest(const CSharedMNJoinRequest& req, OfferSource source, const CCoinsViewCache& view,
                                                     int nTipHeight, int64_t nNow, std::string& strErr, bool fAlreadyCheckedContextFree)
{
    bool fTransient = false;
    if (!fAlreadyCheckedContextFree && !CheckJoinRequestContextFree(req, nNow, strErr, &fTransient)) {
        return fTransient ? OfferAddResult::TRANSIENT : OfferAddResult::INVALID;
    }

    const uint256 joinId = req.GetId();
    LOCK(cs);
    if (mapJoins.count(joinId)) {
        strErr = "join request already known";
        return OfferAddResult::DUPLICATE;
    }
    if (mapCancelByOffer.count(req.offerId)) {
        strErr = "target offer has been cancelled";
        return OfferAddResult::STALE;
    }
    const auto itOffer = mapOffers.find(req.offerId);
    if (itOffer == mapOffers.end()) {
        strErr = "target offer not found (expired or not yet received)";
        return OfferAddResult::TRANSIENT;
    }
    const CSharedMNOffer& targetOffer = itOffer->second.offer;
    if (targetOffer.nExpiresAt <= nNow) {
        strErr = "target offer has expired";
        return OfferAddResult::TRANSIENT;
    }

    CAmount nFundsValue = 0;
    if (!CheckJoinRequestContextual(req, targetOffer, view, nTipHeight, strErr, &fTransient, &nFundsValue)) {
        return fTransient ? OfferAddResult::TRANSIENT : OfferAddResult::INVALID;
    }

    std::vector<uint256> vReplace;
    const auto fundsKey = std::make_pair(req.offerId, req.fundsOutpoint);
    const auto partKey = std::make_pair(req.offerId, req.participantPubKey);
    const uint256* prevFundsId = mapJoinByOfferAndFunds.count(fundsKey) ? &mapJoinByOfferAndFunds[fundsKey] : nullptr;
    const uint256* prevPartId = mapJoinByOfferAndParticipant.count(partKey) ? &mapJoinByOfferAndParticipant[partKey] : nullptr;
    for (const uint256* pPrev : {prevFundsId, prevPartId}) {
        if (!pPrev) continue;
        if (std::find(vReplace.begin(), vReplace.end(), *pPrev) != vReplace.end()) continue;
        const auto itPrev = mapJoins.find(*pPrev);
        if (itPrev == mapJoins.end()) continue;
        if (req.nCreatedTime <= itPrev->second.request.nCreatedTime) {
            strErr = "a newer or equal join request already exists for this offer and key/UTXO";
            return OfferAddResult::STALE;
        }
        if (source == OfferSource::P2P &&
            (req.nCreatedTime - itPrev->second.request.nCreatedTime) < JOIN_MIN_P2P_REPLACE_INTERVAL_SECS) {
            strErr = "Shared MN P2P join request replacement too frequent";
            return OfferAddResult::TRANSIENT;
        }
        vReplace.push_back(*pPrev);
    }

    if (vReplace.empty()) {
        // Evict expired join requests before enforcing caps
        std::vector<uint256> vExpired;
        for (const auto& kv : mapJoins) {
            if (kv.second.request.nExpiresAt <= nNow) vExpired.push_back(kv.first);
        }
        for (const uint256& e : vExpired) EraseJoinLocked(e);

        auto itSet = mapJoinsByOffer.find(req.offerId);
        if (itSet != mapJoinsByOffer.end() && itSet->second.size() >= MAX_JOINS_PER_OFFER) {
            strErr = "offer join request queue is full";
            return OfferAddResult::POOL_FULL;
        }
        if (mapJoins.size() >= MAX_JOINS_IN_POOL) {
            strErr = "global join request pool is full";
            return OfferAddResult::POOL_FULL;
        }
    }

    for (const uint256& r : vReplace) {
        EraseJoinLocked(r);
    }
    CJoinRequestEntry entry;
    entry.request = req;
    entry.source = source;
    entry.nFirstSeen = nNow;
    entry.nFundsValue = nFundsValue;
    mapJoins.emplace(joinId, std::move(entry));
    mapJoinsByOffer[req.offerId].insert(joinId);
    mapJoinByOfferAndFunds[fundsKey] = joinId;
    mapJoinByOfferAndParticipant[partKey] = joinId;
    return vReplace.empty() ? OfferAddResult::ADDED : OfferAddResult::REPLACED;
}

OfferAddResult CSharedMNOfferManager::CancelOffer(const CSharedMNOfferCancel& cancel, OfferSource source, int64_t nNow,
                                                  std::string& strErr, bool fAlreadyCheckedContextFree)
{
    bool fTransient = false;
    if (!fAlreadyCheckedContextFree && !CheckOfferCancelContextFree(cancel, nNow, strErr, &fTransient)) {
        return fTransient ? OfferAddResult::TRANSIENT : OfferAddResult::INVALID;
    }

    const uint256 cancelId = cancel.GetId();
    LOCK(cs);
    if (mapCancels.count(cancelId)) {
        strErr = "offer cancel already known";
        return OfferAddResult::DUPLICATE;
    }
    const auto itExistingCancel = mapCancelByOffer.find(cancel.offerId);
    if (itExistingCancel != mapCancelByOffer.end()) {
        const auto itEntry = mapCancels.find(itExistingCancel->second);
        if (itEntry != mapCancels.end()) {
            if (itEntry->second.cancel.coordinatorPubKey != cancel.coordinatorPubKey) {
                strErr = "cancel coordinator key does not match existing tombstone";
                return OfferAddResult::INVALID;
            }
            strErr = "offer already cancelled";
            return OfferAddResult::DUPLICATE;
        }
    }

    int64_t tombstoneExpires = cancel.nCancelTime + MAX_OFFER_LIFETIME_SECS;
    const auto itOffer = mapOffers.find(cancel.offerId);
    if (itOffer != mapOffers.end()) {
        if (itOffer->second.offer.coordinatorPubKey != cancel.coordinatorPubKey) {
            strErr = "cancel signature key does not match offer coordinator";
            return OfferAddResult::INVALID;
        }
        tombstoneExpires = std::max(tombstoneExpires, itOffer->second.offer.nExpiresAt);
        EraseLocked(cancel.offerId);
    }

    if (mapCancels.size() >= MAX_CANCELS_IN_POOL) {
        std::vector<uint256> vExpired;
        for (const auto& kv : mapCancels) {
            if (kv.second.nExpiresAt <= nNow) vExpired.push_back(kv.first);
        }
        for (const uint256& e : vExpired) EraseCancelLocked(e);
        if (mapCancels.size() >= MAX_CANCELS_IN_POOL) {
            strErr = "cancel tombstone pool is full";
            return OfferAddResult::POOL_FULL;
        }
    }

    COfferCancelEntry entry;
    entry.cancel = cancel;
    entry.source = source;
    entry.nFirstSeen = nNow;
    entry.nExpiresAt = tombstoneExpires;
    mapCancels.emplace(cancelId, std::move(entry));
    mapCancelByOffer[cancel.offerId] = cancelId;
    return OfferAddResult::ADDED;
}

size_t CSharedMNOfferManager::RemoveStale(const CCoinsViewCache& view, int nTipHeight, int64_t nNow)
{
    LOCK(cs);
    size_t nRemoved = 0;

    std::vector<uint256> vRemoveOffers;
    for (const auto& kv : mapOffers) {
        std::string err;
        if (kv.second.offer.nExpiresAt <= nNow || !CheckOfferContextual(kv.second.offer, view, nTipHeight, err)) {
            vRemoveOffers.push_back(kv.first);
        }
    }
    for (const uint256& id : vRemoveOffers) {
        auto itSet = mapJoinsByOffer.find(id);
        if (itSet != mapJoinsByOffer.end()) {
            nRemoved += itSet->second.size();
        }
        EraseLocked(id);
        ++nRemoved;
    }

    std::vector<uint256> vRemoveJoins;
    for (auto& kv : mapJoins) {
        const auto itOffer = mapOffers.find(kv.second.request.offerId);
        if (itOffer == mapOffers.end()) {
            vRemoveJoins.push_back(kv.first);
            continue;
        }
        std::string err;
        CAmount nFreshVal = 0;
        if (kv.second.request.nExpiresAt <= nNow ||
            !CheckJoinRequestContextual(kv.second.request, itOffer->second.offer, view, nTipHeight, err, nullptr, &nFreshVal)) {
            vRemoveJoins.push_back(kv.first);
            continue;
        }
        kv.second.nFundsValue = nFreshVal;
    }
    for (const uint256& joinId : vRemoveJoins) {
        EraseJoinLocked(joinId);
        ++nRemoved;
    }

    std::vector<uint256> vRemoveCancels;
    for (const auto& kv : mapCancels) {
        if (kv.second.nExpiresAt <= nNow) {
            vRemoveCancels.push_back(kv.first);
        }
    }
    for (const uint256& cancelId : vRemoveCancels) {
        EraseCancelLocked(cancelId);
        ++nRemoved;
    }

    return nRemoved;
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

bool CSharedMNOfferManager::GetJoinRequest(const uint256& joinId, CJoinRequestEntry& entryOut) const
{
    LOCK(cs);
    const auto it = mapJoins.find(joinId);
    if (it == mapJoins.end()) {
        return false;
    }
    entryOut = it->second;
    return true;
}

bool CSharedMNOfferManager::HaveJoinRequest(const uint256& joinId) const
{
    LOCK(cs);
    return mapJoins.count(joinId) > 0;
}

std::vector<CJoinRequestEntry> CSharedMNOfferManager::GetJoinRequests() const
{
    LOCK(cs);
    std::vector<CJoinRequestEntry> v;
    v.reserve(mapJoins.size());
    for (const auto& kv : mapJoins) {
        v.push_back(kv.second);
    }
    std::sort(v.begin(), v.end(), [](const CJoinRequestEntry& a, const CJoinRequestEntry& b) {
        return a.request.nCreatedTime > b.request.nCreatedTime;
    });
    return v;
}

std::vector<CJoinRequestEntry> CSharedMNOfferManager::GetJoinRequestsForOffer(const uint256& offerId) const
{
    LOCK(cs);
    std::vector<CJoinRequestEntry> v;
    const auto itSet = mapJoinsByOffer.find(offerId);
    if (itSet == mapJoinsByOffer.end()) {
        return v;
    }
    v.reserve(itSet->second.size());
    for (const uint256& joinId : itSet->second) {
        const auto it = mapJoins.find(joinId);
        if (it != mapJoins.end()) {
            v.push_back(it->second);
        }
    }
    std::sort(v.begin(), v.end(), [](const CJoinRequestEntry& a, const CJoinRequestEntry& b) {
        return a.request.nCreatedTime > b.request.nCreatedTime;
    });
    return v;
}

size_t CSharedMNOfferManager::GetJoinRequestCountForOffer(const uint256& offerId) const
{
    LOCK(cs);
    const auto itSet = mapJoinsByOffer.find(offerId);
    return itSet == mapJoinsByOffer.end() ? 0 : itSet->second.size();
}

bool CSharedMNOfferManager::GetCancel(const uint256& cancelId, COfferCancelEntry& entryOut) const
{
    LOCK(cs);
    const auto it = mapCancels.find(cancelId);
    if (it == mapCancels.end()) {
        return false;
    }
    entryOut = it->second;
    return true;
}

bool CSharedMNOfferManager::HaveCancel(const uint256& cancelId) const
{
    LOCK(cs);
    return mapCancels.count(cancelId) > 0;
}

std::vector<COfferCancelEntry> CSharedMNOfferManager::GetCancels() const
{
    LOCK(cs);
    std::vector<COfferCancelEntry> v;
    v.reserve(mapCancels.size());
    for (const auto& kv : mapCancels) {
        v.push_back(kv.second);
    }
    return v;
}

bool CSharedMNOfferManager::IsOfferCancelled(const uint256& offerId) const
{
    LOCK(cs);
    return mapCancelByOffer.count(offerId) > 0;
}

bool CSharedMNOfferManager::SaveToFile(const fs::path& path) const
{
    std::vector<COfferEntry> offersCopy;
    std::vector<CJoinRequestEntry> joinsCopy;
    std::vector<COfferCancelEntry> cancelsCopy;
    {
        LOCK(cs);
        offersCopy.reserve(mapOffers.size());
        for (const auto& kv : mapOffers) offersCopy.push_back(kv.second);
        joinsCopy.reserve(mapJoins.size());
        for (const auto& kv : mapJoins) joinsCopy.push_back(kv.second);
        cancelsCopy.reserve(mapCancels.size());
        for (const auto& kv : mapCancels) cancelsCopy.push_back(kv.second);
    }

    const fs::path tmpPath = path.string() + ".tmp";
    try {
        CAutoFile file(fsbridge::fopen(tmpPath, "wb"), SER_DISK, CLIENT_VERSION);
        if (file.IsNull()) {
            LogPrintf("%s: Failed to open %s for writing\n", __func__, tmpPath.string());
            return false;
        }
        file.write(OFFER_PERSIST_MAGIC, sizeof(OFFER_PERSIST_MAGIC));
        file << OFFER_PERSIST_VERSION;

        const uint32_t nOffers = static_cast<uint32_t>(offersCopy.size());
        file << nOffers;
        for (const COfferEntry& e : offersCopy) {
            file << e.offer << static_cast<uint8_t>(e.source) << e.nFirstSeen;
        }

        const uint32_t nJoins = static_cast<uint32_t>(joinsCopy.size());
        file << nJoins;
        for (const CJoinRequestEntry& e : joinsCopy) {
            file << e.request << static_cast<uint8_t>(e.source) << e.nFirstSeen;
        }

        const uint32_t nCancels = static_cast<uint32_t>(cancelsCopy.size());
        file << nCancels;
        for (const COfferCancelEntry& e : cancelsCopy) {
            file << e.cancel << static_cast<uint8_t>(e.source) << e.nFirstSeen;
        }
        file.fclose();
        if (!RenameOver(tmpPath, path)) {
            LogPrintf("%s: Failed to rename %s to %s\n", __func__, tmpPath.string(), path.string());
            return false;
        }
        return true;
    } catch (const std::exception& e) {
        LogPrintf("%s: Error writing %s: %s\n", __func__, path.string(), e.what());
        return false;
    }
}

size_t CSharedMNOfferManager::LoadFromFile(const fs::path& path, const CCoinsViewCache& view, int nTipHeight, int64_t nNow)
{
    size_t nRestored = 0;
    try {
        CAutoFile file(fsbridge::fopen(path, "rb"), SER_DISK, CLIENT_VERSION);
        if (file.IsNull()) {
            return 0;
        }
        char magic[4] = {};
        file.read(magic, sizeof(magic));
        if (memcmp(magic, OFFER_PERSIST_MAGIC, sizeof(OFFER_PERSIST_MAGIC)) != 0) {
            LogPrintf("%s: Invalid magic in %s, ignoring\n", __func__, path.string());
            return 0;
        }
        uint32_t nFileVersion = 0;
        file >> nFileVersion;
        if (nFileVersion != OFFER_PERSIST_VERSION) {
            LogPrintf("%s: Unsupported version %u in %s, ignoring\n", __func__, nFileVersion, path.string());
            return 0;
        }

        uint32_t nOffers = 0;
        file >> nOffers;
        if (nOffers > MAX_OFFERS_IN_POOL * 2) {
            return 0;
        }
        std::vector<std::pair<CSharedMNOffer, OfferSource>> vOffers;
        vOffers.reserve(nOffers);
        for (uint32_t i = 0; i < nOffers; ++i) {
            CSharedMNOffer offer;
            uint8_t srcByte = 0;
            int64_t firstSeen = 0;
            file >> offer >> srcByte >> firstSeen;
            const OfferSource src = (srcByte <= static_cast<uint8_t>(OfferSource::P2P)) ? static_cast<OfferSource>(srcByte) : OfferSource::P2P;
            vOffers.emplace_back(std::move(offer), src);
        }

        uint32_t nJoins = 0;
        file >> nJoins;
        if (nJoins > MAX_JOINS_IN_POOL * 2) {
            return 0;
        }
        std::vector<std::pair<CSharedMNJoinRequest, OfferSource>> vJoins;
        vJoins.reserve(nJoins);
        for (uint32_t i = 0; i < nJoins; ++i) {
            CSharedMNJoinRequest req;
            uint8_t srcByte = 0;
            int64_t firstSeen = 0;
            file >> req >> srcByte >> firstSeen;
            const OfferSource src = (srcByte <= static_cast<uint8_t>(OfferSource::P2P)) ? static_cast<OfferSource>(srcByte) : OfferSource::P2P;
            vJoins.emplace_back(std::move(req), src);
        }

        uint32_t nCancels = 0;
        file >> nCancels;
        if (nCancels > MAX_CANCELS_IN_POOL * 2) {
            return 0;
        }
        std::vector<std::pair<CSharedMNOfferCancel, OfferSource>> vCancels;
        vCancels.reserve(nCancels);
        for (uint32_t i = 0; i < nCancels; ++i) {
            CSharedMNOfferCancel cancel;
            uint8_t srcByte = 0;
            int64_t firstSeen = 0;
            file >> cancel >> srcByte >> firstSeen;
            const OfferSource src = (srcByte <= static_cast<uint8_t>(OfferSource::P2P)) ? static_cast<OfferSource>(srcByte) : OfferSource::P2P;
            vCancels.emplace_back(std::move(cancel), src);
        }

        std::string strErr;
        for (const auto& item : vOffers) {
            const OfferAddResult res = AddOffer(item.first, item.second, view, nTipHeight, nNow, strErr);
            if (res == OfferAddResult::ADDED || res == OfferAddResult::REPLACED) {
                ++nRestored;
            }
        }
        for (const auto& item : vCancels) {
            const OfferAddResult res = CancelOffer(item.first, item.second, nNow, strErr);
            if (res == OfferAddResult::ADDED) {
                ++nRestored;
            }
        }
        for (const auto& item : vJoins) {
            const OfferAddResult res = AddJoinRequest(item.first, item.second, view, nTipHeight, nNow, strErr);
            if (res == OfferAddResult::ADDED || res == OfferAddResult::REPLACED) {
                ++nRestored;
            }
        }
    } catch (const std::exception& e) {
        LogPrintf("%s: Error reading %s: %s\n", __func__, path.string(), e.what());
    }
    return nRestored;
}

void CSharedMNOfferManager::Clear()
{
    LOCK(cs);
    mapOffers.clear();
    mapByFunds.clear();
    mapByCoordinator.clear();
    mapJoins.clear();
    mapJoinsByOffer.clear();
    mapJoinByOfferAndFunds.clear();
    mapJoinByOfferAndParticipant.clear();
    mapCancels.clear();
    mapCancelByOffer.clear();
}

void PersistSharedMNOffersToDisk()
{
    try {
        if (GetDataDir(false).empty()) {
            return;
        }
        const fs::path path = GetDataDir() / OFFER_PERSIST_FILENAME;
        g_sharedMNOffers.SaveToFile(path);
    } catch (const std::exception& e) {
        LogPrintf("%s: Failed to persist shared MN offers: %s\n", __func__, e.what());
    }
}

} // namespace sharedmn
