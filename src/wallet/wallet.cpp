// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2014 The Bitcoin developers
// Copyright (c) 2014-2015 The Dash developers
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "wallet/wallet.h"
#include "wallet/walletmanager.h"
#include "adam.h"
#include "chainparams.h"
#include "consensus/tx_verify.h"
#include "crypto/bls.h"
#include "crypto/musig2.h"

#include "coincontrol.h"
#include "evo/deterministicmns.h"
#include "init.h"
#include "guiinterfaceutil.h"
#include "kernel.h"
#include "key_io.h"
#include "llmq.h"
#include "masternode.h"
#include "masternode-payments.h"
#include "netbase.h"
#include "policy/policy.h"
#include "policy/rbf.h"
#include "script/descriptor.h"
#include "script/mescal.h"
#include "script/sign.h"
#include "script/standard.h"
#include "support/cleanse.h"
#include "timedata.h"
#include "util.h"
#include "utilmoneystr.h"
#include "utilstrencodings.h"

#include <boost/algorithm/string/replace.hpp>
#include <boost/thread.hpp>
#include <fstream>
#include <limits>
#include <sstream>
#ifndef WIN32
#include <sys/stat.h>
#endif

CWallet* pwalletMain = nullptr;
/**
 * Settings
 */
CFeeRate payTxFee(DEFAULT_TRANSACTION_FEE);
CAmount maxTxFee = DEFAULT_TRANSACTION_MAXFEE;
unsigned int nTxConfirmTarget = 1;
bool bdisableSystemnotifications = false; // Those bubbles can be annoying and slow down the UI when you get lots of trx
bool fSendFreeTransactions = false;
bool fPayAtLeastCustomFee = true;
bool bSpendZeroConfChange = DEFAULT_SPEND_ZEROCONF_CHANGE;

const char * DEFAULT_WALLET_DAT = "wallet.dat";

/**
 * Fees smaller than this (in uKRISTA) are considered zero fee (for transaction creation)
 * We are ~100 times smaller then bitcoin now (2015-06-23), set minTxFee 10 times higher
 * so it's still 10 times lower comparing to bitcoin.
 * Override with -mintxfee
 */
CFeeRate CWallet::minTxFee = CFeeRate(10000);

/**
 * minimum accpeted value for stake split threshold
 */
CAmount CWallet::minStakeSplitThreshold = DEFAULT_MIN_STAKE_SPLIT_THRESHOLD;

const uint256 CMerkleTx::ABANDON_HASH(uint256S("0000000000000000000000000000000000000000000000000000000000000001"));

/** @defgroup mapWallet
 *
 * @{
 */

struct CompareValueOnly {
    bool operator()(const std::pair<CAmount, std::pair<const CWalletTx*, unsigned int> >& t1,
        const std::pair<CAmount, std::pair<const CWalletTx*, unsigned int> >& t2) const
    {
        return t1.first < t2.first;
    }
};

std::string COutput::ToString() const
{
    return strprintf("COutput(%s, %d, %d) [%s]", tx->GetHash().ToString(), i, nDepth, FormatMoney(tx->vout[i].nValue));
}

////////////////////////////////////////////////////////////////////////////////////////////////////

///////////////////////////////////////////////////////////////////////////////////////////////////

bool CWallet::SetupSPKM(bool newKeypool)
{
    if (m_spk_man->SetupGeneration(newKeypool, true)) {
        LogPrintf("%s : spkm setup completed\n", __func__);
        return true;
    }
    return false;
}

bool CWallet::IsHDEnabled() const
{
    return m_spk_man->IsHDEnabled();
}

const CWalletTx* CWallet::GetWalletTx(const uint256& hash) const
{
    LOCK(cs_wallet);
    std::map<uint256, CWalletTx>::const_iterator it = mapWallet.find(hash);
    if (it == mapWallet.end())
        return NULL;
    return &(it->second);
}

std::vector<CWalletTx> CWallet::getWalletTxs()
{
    LOCK(cs_wallet);
    std::vector<CWalletTx> result;
    result.reserve(mapWallet.size());
    for (const auto& entry : mapWallet) {
        result.emplace_back(entry.second);
    }
    return result;
}

PairResult CWallet::getNewAddress(CTxDestination& ret, std::string label){
    return getNewAddress(ret, label, AddressBook::AddressBookPurpose::RECEIVE);
}

PairResult CWallet::getNewAddress(CTxDestination& ret, const std::string addressLabel, const std::string purpose,
                                         const CChainParams::Base58Type addrType)
{
    LOCK(cs_wallet);

    if (IsWalletFlagSet(WALLET_FLAG_DESCRIPTORS)) {
        std::string err;
        std::string addrTypeStr = GetArg("-addresstype", "legacy");
        if (!GetNewDescriptorDestination(addrTypeStr, false, ret, err, addressLabel)) {
            return PairResult(false, new std::string(err));
        }
        if (!SetAddressBook(ret, addressLabel, purpose))
            throw std::runtime_error("CWallet::getNewAddress() : SetAddressBook failed");
        return PairResult(true);
    }

    // Refill keypool if wallet is unlocked
    if (!IsLocked())
        TopUpKeyPool();

    uint8_t type = HDChain::ChangeType::EXTERNAL;
    CPubKey newKey;
    // Get a key
    if (!GetKeyFromPool(newKey, type)) {
        // inform the user to top-up the keypool or unlock the wallet
        return PairResult(false, new std::string(
                        _("Keypool ran out, please call keypoolrefill first, or unlock the wallet.")));
    }
    CKeyID keyID = newKey.GetID();

    if (!SetAddressBook(keyID, addressLabel, purpose))
        throw std::runtime_error("CWallet::getNewAddress() : SetAddressBook failed");

    ret = CTxDestination(keyID);

    mapKeyMetadata[keyID].nCreateTime = GetTime();
    CWalletDB(strWalletFile).WriteKeyMetadata(newKey, mapKeyMetadata[keyID]);

    return PairResult(true);
}

static bool IsActiveTimelockScriptForWallet(const CScript& scriptPubKey, int nChainHeight, int64_t nMedianTimePast, bool fAllowRegistration)
{
    if (scriptPubKey.size() < 28) {
        return false;
    }
    int64_t lockTime = 0;
    CKeyID pubkeyHash;
    bool fMatched = false;
    if (fAllowRegistration && scriptPubKey.size() >= 60) {
        CPubKey pubkey;
        std::vector<unsigned char> nonce;
        uint256 challenge;
        fMatched = MatchCoinLockRegistration(scriptPubKey, pubkey, lockTime, pubkeyHash) ||
                   MatchPoWLockRegistration(scriptPubKey, nonce, challenge, pubkey, lockTime, pubkeyHash);
    }
    if (!fMatched && scriptPubKey.size() <= 35) {
        fMatched = MatchPoLTimelockScript(scriptPubKey, lockTime, pubkeyHash);
    }
    if (!fMatched) {
        return false;
    }
    return (lockTime < 500000000) ? (nChainHeight < lockTime) : (nMedianTimePast < lockTime);
}

int64_t CWallet::GetKeyCreationTime(CPubKey pubkey)
{
    LOCK(cs_wallet);
    auto it = mapKeyMetadata.find(pubkey.GetID());
    return (it != mapKeyMetadata.end()) ? it->second.nCreateTime : 0;
}

int64_t CWallet::GetKeyCreationTime(const CTxDestination& address)
{
    LOCK(cs_wallet);
    CKeyID keyID;
    if (const CKeyID* k = boost::get<CKeyID>(&address)) {
        keyID = *k;
    } else if (const WitnessV0KeyHash* wk = boost::get<WitnessV0KeyHash>(&address)) {
        keyID = CKeyID(*wk);
    } else if (const WitnessV1Taproot* tr = boost::get<WitnessV1Taproot>(&address)) {
        TaprootSpendInfo tapInfo;
        if (GetTaprootSpendInfo(*tr, tapInfo)) {
            keyID = tapInfo.internalKeyID;
        }
    } else if (const CScriptID* sid = boost::get<CScriptID>(&address)) {
        CScript subscript;
        txnouttype whichType;
        std::vector<std::vector<unsigned char>> vSolutions;
        if (GetCScript(*sid, subscript) && Solver(subscript, whichType, vSolutions) &&
            whichType == TX_WITNESS_V0_KEYHASH && vSolutions.size() == 1 && vSolutions[0].size() == 20) {
            keyID = CKeyID(uint160(vSolutions[0]));
        }
    }
    if (!keyID.IsNull()) {
        CPubKey keyRet;
        if (GetPubKey(keyID, keyRet)) {
            return GetKeyCreationTime(keyRet);
        }
    }
    return 0;
}

static uint256 GetBLSKeyIV(const CKeyID& keyid)
{
    CHashWriter ss(SER_GETHASH, 0);
    ss << std::string("blskey") << keyid;
    return ss.GetHash();
}

static uint256 GetDescKeyIV(const uint256& id)
{
    CHashWriter ss(SER_GETHASH, 0);
    ss << std::string("desckey") << id;
    return ss.GetHash();
}

static std::vector<unsigned char> SerializeExtKeyList(const std::vector<CExtKey>& extKeys)
{
    std::vector<unsigned char> raw(extKeys.size() * BIP32_EXTKEY_SIZE);
    for (size_t i = 0; i < extKeys.size(); ++i) {
        extKeys[i].Encode(raw.data() + i * BIP32_EXTKEY_SIZE);
    }
    return raw;
}

static bool UnserializeExtKeyList(const std::vector<unsigned char>& raw, std::vector<CExtKey>& extKeysOut)
{
    extKeysOut.clear();
    if (raw.empty() || (raw.size() % BIP32_EXTKEY_SIZE) != 0) {
        return false;
    }
    extKeysOut.reserve(raw.size() / BIP32_EXTKEY_SIZE);
    for (size_t off = 0; off < raw.size(); off += BIP32_EXTKEY_SIZE) {
        CExtKey ek;
        ek.Decode(raw.data() + off);
        if (!ek.key.IsValid()) {
            extKeysOut.clear();
            return false;
        }
        extKeysOut.push_back(std::move(ek));
    }
    return true;
}

static bool ValidateDescriptorExtKeysForRecord(const std::map<uint256, WalletDescriptorRecord>& mapDescs,
                                             const uint256& id,
                                             const std::vector<CExtKey>& decoded)
{
    if (decoded.empty()) {
        return false;
    }
    for (const CExtKey& ek : decoded) {
        if (!ek.key.IsValid()) {
            return false;
        }
    }
    auto it = mapDescs.find(id);
    if (it != mapDescs.end()) {
        for (const CExtKey& ek : decoded) {
            const std::string encodedXpub = KeyIO::EncodeExtPubKey(ek.Neuter());
            if (encodedXpub.empty() || it->second.descriptor.find(encodedXpub) == std::string::npos) {
                return false;
            }
        }
    }
    return true;
}

static uint256 ComputeDescriptorId(const std::string& canonicalPublicDesc)
{
    return Hash(canonicalPublicDesc.begin(), canonicalPublicDesc.end());
}

static bool ApplyProviderAtPos(CWallet* pwallet,
                               const FlatSigningProvider& provider,
                               const std::vector<CScript>& scripts,
                               uint64_t timestamp,
                               bool allowWatchOnlyImport,
                               bool writeDb,
                               std::string& errOut)
{
    AssertLockHeld(pwallet->cs_wallet);
    std::set<CKeyID> addedKeys;
    for (const auto& kv : provider.keys) {
        const CKeyID& kid = kv.first;
        const CKey& priv = kv.second;
        if (pwallet->IsPrivateKeysDisabled()) continue;
        auto itPk = provider.pubkeys.find(kid);
        if (itPk == provider.pubkeys.end()) continue;
        const CPubKey& pk = itPk->second;

        auto& meta = pwallet->mapKeyMetadata[kid];
        if (meta.nCreateTime == 0 && timestamp > 0) {
            meta.nCreateTime = static_cast<int64_t>(timestamp);
        } else if (meta.nCreateTime == 0) {
            meta.nCreateTime = GetTime();
        }
        auto itOrig = provider.origins.find(kid);
        if (itOrig != provider.origins.end()) {
            meta.key_origin = itOrig->second;
        }

        if (!pwallet->HaveKey(kid)) {
            if (pwallet->IsLocked()) {
                errOut = "Cannot import private keys while wallet is locked";
                return false;
            }
            if (!pwallet->AddKeyPubKey(priv, pk)) {
                errOut = "Failed storing derived private key in wallet";
                return false;
            }
        } else if (writeDb && pwallet->fFileBacked) {
            CWalletDB(pwallet->strWalletFile).WriteKeyMetadata(pk, meta);
        }
        addedKeys.insert(kid);
    }

    for (const auto& kv : provider.pubkeys) {
        const CKeyID& kid = kv.first;
        const CPubKey& pk = kv.second;
        auto& meta = pwallet->mapKeyMetadata[kid];
        if (meta.nCreateTime == 0 && timestamp > 0) {
            meta.nCreateTime = static_cast<int64_t>(timestamp);
        }
        auto itOrig = provider.origins.find(kid);
        if (itOrig != provider.origins.end()) {
            meta.key_origin = itOrig->second;
        }
        if (writeDb && pwallet->fFileBacked && !addedKeys.count(kid)) {
            CWalletDB(pwallet->strWalletFile).WriteKeyMetadata(pk, meta);
        }
        if (!pwallet->HaveKey(kid)) {
            // Expose watch/external-signer pubkeys in keystore so GetPubKey & BIP32 derivs resolve
            pwallet->LoadWatchOnly(GetScriptForRawPubKey(pk));
        }
    }

    for (const auto& kv : provider.scripts) {
        if (!pwallet->HaveCScript(kv.first)) {
            if (writeDb) {
                pwallet->AddCScript(kv.second);
            } else {
                pwallet->LoadCScript(kv.second);
            }
        }
    }
    for (const auto& kv : provider.witness_scripts) {
        CScript existing;
        if (!pwallet->GetWitnessScript(kv.first, existing)) {
            if (writeDb) {
                pwallet->AddWitnessScript(kv.second);
            } else {
                pwallet->LoadCScript(kv.second);
            }
        }
    }
    for (const auto& kv : provider.taproot_spend_info) {
        pwallet->AddTaprootSpendInfo(kv.first, kv.second);
    }

    if (allowWatchOnlyImport) {
        for (const CScript& spk : scripts) {
            const isminetype mine = ::IsMine(*pwallet, spk);
            if (!(mine & ISMINE_SPENDABLE) && !pwallet->HaveWatchOnly(spk)) {
                if (writeDb) {
                    pwallet->AddWatchOnly(spk);
                } else {
                    pwallet->LoadWatchOnly(spk);
                }
            }
        }
    }
    return true;
}

bool CWallet::LoadDescriptor(const uint256& id, const WalletDescriptorRecord& rec)
{
    AssertLockHeld(cs_wallet);
    mapDescriptors[id] = rec;
    return true;
}

bool CWallet::LoadDescExtKeys(const uint256& id, const std::vector<CExtKey>& extKeys)
{
    AssertLockHeld(cs_wallet);
    mapDescriptorExtKeys[id] = extKeys;
    return true;
}

bool CWallet::LoadCryptedDescExtKey(const uint256& id, const std::vector<unsigned char>& vchCryptedSecret)
{
    AssertLockHeld(cs_wallet);
    mapCryptedDescriptorExtKeys[id] = vchCryptedSecret;
    return true;
}

bool CWallet::AddDescriptorExtKeys(const uint256& id, const std::vector<CExtKey>& extKeys, CWalletDB* pwalletdbIn)
{
    AssertLockHeld(cs_wallet);
    if (extKeys.empty()) return true;

    std::vector<unsigned char> raw = SerializeExtKeyList(extKeys);
    CKeyingMaterial plain(raw.begin(), raw.end());
    memory_cleanse(raw.data(), raw.size());

    if (IsCrypted()) {
        LOCK(cs_KeyStore);
        if (IsLocked() || vMasterKey.empty()) {
            return false;
        }
        std::vector<unsigned char> vchCrypted;
        if (!EncryptAuthenticatedSecret(vMasterKey, plain, GetDescKeyIV(id), "cdesckey", vchCrypted)) {
            return false;
        }
        if (fFileBacked) {
            bool ok = pwalletdbIn
                ? pwalletdbIn->WriteCryptedDescExtKey(id, vchCrypted)
                : CWalletDB(strWalletFile).WriteCryptedDescExtKey(id, vchCrypted);
            if (!ok) return false;
        }
        mapCryptedDescriptorExtKeys[id] = std::move(vchCrypted);
        setLegacyUnencryptedDescExtKeys.erase(id);
        mapDescriptorExtKeys[id] = extKeys;
        return true;
    }

    if (fFileBacked) {
        std::vector<unsigned char> diskBytes(plain.begin(), plain.end());
        bool ok = pwalletdbIn
            ? pwalletdbIn->WriteDescExtKey(id, diskBytes)
            : CWalletDB(strWalletFile).WriteDescExtKey(id, diskBytes);
        memory_cleanse(diskBytes.data(), diskBytes.size());
        if (!ok) return false;
    }
    mapDescriptorExtKeys[id] = extKeys;
    return true;
}

bool CWallet::GetDescriptorExtKeys(const uint256& id, std::vector<CExtKey>& extKeysOut) const
{
    LOCK2(cs_wallet, cs_KeyStore);
    if (IsCrypted() && IsLocked()) {
        return false;
    }
    auto it = mapDescriptorExtKeys.find(id);
    if (it != mapDescriptorExtKeys.end() && !it->second.empty()) {
        extKeysOut = it->second;
        return true;
    }
    if (IsCrypted() && !IsLocked() && !vMasterKey.empty()) {
        auto itEnc = mapCryptedDescriptorExtKeys.find(id);
        if (itEnc != mapCryptedDescriptorExtKeys.end()) {
            CKeyingMaterial plain;
            bool fWasLegacy = false;
            if (DecryptAuthenticatedSecret(vMasterKey, itEnc->second, GetDescKeyIV(id), "cdesckey", plain, &fWasLegacy)) {
                std::vector<unsigned char> raw(plain.begin(), plain.end());
                std::vector<CExtKey> decoded;
                const bool ok = UnserializeExtKeyList(raw, decoded) &&
                                ValidateDescriptorExtKeysForRecord(mapDescriptors, id, decoded);
                if (!raw.empty()) memory_cleanse(raw.data(), raw.size());
                if (ok) {
                    extKeysOut = decoded;
                    const_cast<CWallet*>(this)->mapDescriptorExtKeys[id] = std::move(decoded);
                    return true;
                }
            }
            LogPrintf("CWallet::GetDescriptorExtKeys(): Failed authenticating or validating descriptor key %s\n", id.ToString());
        }
    }
    return false;
}

void CWallet::PopulateDescriptorCaches()
{
    AssertLockHeld(cs_wallet);
    for (const auto& kv : mapDescriptors) {
        const WalletDescriptorRecord& rec = kv.second;
        std::string err;
        auto parsed = ParseDescriptor(rec.descriptor, err, false);
        if (!parsed) continue;
        constexpr int64_t kMaxInt32 = std::numeric_limits<int32_t>::max();
        const int64_t start = parsed->IsRange() ? std::max<int64_t>(0, rec.range_start) : 0;
        const int64_t rawEnd = std::max<int64_t>(rec.range_end, rec.next_index);
        const int64_t end = parsed->IsRange() ? std::min<int64_t>({kMaxInt32, start + 10000, std::max<int64_t>(start, rawEnd)}) : 0;
        for (int64_t pos = start; pos <= end; ++pos) {
            std::vector<CScript> scripts;
            FlatSigningProvider provider;
            if (!parsed->Expand(static_cast<int32_t>(pos), this, scripts, provider, err)) {
                break;
            }
            for (const auto& pkKv : provider.pubkeys) {
                auto& meta = mapKeyMetadata[pkKv.first];
                auto itO = provider.origins.find(pkKv.first);
                if (itO != provider.origins.end()) {
                    meta.key_origin = itO->second;
                }
                if (!HaveKey(pkKv.first)) {
                    LoadWatchOnly(GetScriptForRawPubKey(pkKv.second));
                }
            }
            for (const auto& sKv : provider.scripts) {
                if (!HaveCScript(sKv.first)) {
                    LoadCScript(sKv.second);
                }
            }
            for (const auto& wKv : provider.witness_scripts) {
                CScript dummy;
                if (!GetWitnessScript(wKv.first, dummy)) {
                    LoadCScript(wKv.second);
                }
            }
            for (const auto& tKv : provider.taproot_spend_info) {
                AddTaprootSpendInfo(tKv.first, tKv.second);
            }
        }
    }
}

bool CWallet::ImportDescriptorRecord(const std::string& descStr,
                                     bool active,
                                     int32_t rangeStart,
                                     int32_t rangeEnd,
                                     int32_t nextIndex,
                                     uint64_t creationTime,
                                     bool internal,
                                     const std::string& label,
                                     std::vector<std::string>& warningsOut,
                                     std::string& errOut)
{
    AssertLockHeld(cs_wallet);
    warningsOut.clear();
    errOut.clear();

    std::string stripped;
    if (!CheckDescriptorChecksum(descStr, stripped, errOut, false)) {
        return false;
    }
    if (descStr.find('#') == std::string::npos) {
        warningsOut.push_back("Descriptor has no checksum; normalized checksum added automatically");
    }

    auto parsed = ParseDescriptor(descStr, errOut, false);
    if (!parsed) {
        return false;
    }

    const bool hasPrivate = parsed->HasPrivateKeys();
    if (hasPrivate && IsPrivateKeysDisabled()) {
        errOut = "Cannot import private keys to a wallet with private keys disabled";
        return false;
    }
    if (!hasPrivate && !IsPrivateKeysDisabled() && active) {
        errOut = "Cannot set an active descriptor without private keys in a private-key-enabled wallet";
        return false;
    }
    if ((hasPrivate || active) && IsLocked()) {
        errOut = "Wallet is locked; unlock before importing private or active descriptors";
        return false;
    }

    int32_t effStart = 0;
    int32_t effEnd = 0;
    int32_t effNext = 0;
    if (parsed->IsRange()) {
        const int64_t rStart64 = static_cast<int64_t>(rangeStart);
        const int64_t rEnd64 = static_cast<int64_t>(rangeEnd);
        if (rStart64 < 0 || rEnd64 < rStart64 || rEnd64 > std::numeric_limits<int32_t>::max() || (rEnd64 - rStart64) > 10000) {
            errOut = "Invalid descriptor range (must satisfy 0 <= start <= end <= INT32_MAX and span <= 10000)";
            return false;
        }
        effStart = static_cast<int32_t>(rStart64);
        effEnd = static_cast<int32_t>(rEnd64);
        effNext = std::max(effStart, std::min(nextIndex, effEnd));
    }

    const std::string canonicalPublic = parsed->ToString();
    if (canonicalPublic.find("/*h") != std::string::npos ||
        canonicalPublic.find("/*'") != std::string::npos) {
        errOut = "Hardened wildcard descriptors (*h / *') are not supported for wallet import";
        return false;
    }
    {
        std::string rtErr;
        auto rtParsed = ParseDescriptor(canonicalPublic, rtErr, /*requireChecksum=*/true);
        if (!rtParsed) {
            errOut = strprintf("Canonical descriptor round-trip validation failed: %s", rtErr);
            return false;
        }
    }
    const uint256 id = ComputeDescriptorId(canonicalPublic);

    // For active descriptors matching same type & internal flag, deactivate earlier ones cleanly
    if (active) {
        const std::string myType = parsed->GetDescriptorType();
        for (auto& kv : mapDescriptors) {
            if (kv.first == id || !kv.second.active || kv.second.internal != internal) continue;
            std::string dummyErr;
            auto other = ParseDescriptor(kv.second.descriptor, dummyErr, false);
            if (other && other->GetDescriptorType() == myType) {
                kv.second.active = false;
                if (fFileBacked) {
                    CWalletDB(strWalletFile).WriteDescriptor(kv.first, kv.second);
                }
            }
        }
    }

    const std::vector<CExtKey> descExtKeys = parsed->GetExtKeys();
    for (int64_t pos = effStart; pos <= static_cast<int64_t>(effEnd); ++pos) {
        FlatSigningProvider provider;
        std::vector<CScript> scripts;
        if (!parsed->Expand(static_cast<int32_t>(pos), this, scripts, provider, errOut, descExtKeys.empty() ? nullptr : &descExtKeys)) {
            return false;
        }
        if (!ApplyProviderAtPos(this, provider, scripts, creationTime, /*allowWatchOnly=*/!hasPrivate, /*writeDb=*/true, errOut)) {
            return false;
        }
        if (!internal && !label.empty() && !parsed->IsRange()) {
            for (const CScript& spk : scripts) {
                CTxDestination dest;
                if (ExtractDestination(spk, dest)) {
                    SetAddressBook(dest, label, AddressBook::AddressBookPurpose::RECEIVE);
                }
            }
        }
    }

    // Also store bare single WIF keys if any were present
    if (!descExtKeys.empty()) {
        if (!AddDescriptorExtKeys(id, descExtKeys)) {
            errOut = "Failed persisting descriptor extended keys";
            return false;
        }
    }

    WalletDescriptorRecord rec;
    rec.nVersion = WalletDescriptorRecord::CURRENT_VERSION;
    rec.descriptor = canonicalPublic;
    rec.creation_time = creationTime > 0 ? creationTime : static_cast<uint64_t>(GetTime());
    rec.range_start = effStart;
    rec.range_end = effEnd;
    rec.next_index = effNext;
    rec.active = active;
    rec.internal = internal;
    rec.label = label;

    mapDescriptors[id] = rec;
    if (fFileBacked && !CWalletDB(strWalletFile).WriteDescriptor(id, rec)) {
        errOut = "Failed writing descriptor to wallet database";
        return false;
    }
    if (rec.creation_time > 0) {
        m_spk_man->UpdateTimeFirstKey(static_cast<int64_t>(rec.creation_time));
    }
    return true;
}

bool CWallet::SetupDefaultDescriptors(bool deactivateExisting)
{
    AssertLockHeld(cs_wallet);
    if (IsPrivateKeysDisabled() || IsLocked()) {
        return false;
    }
    if (!m_spk_man || !m_spk_man->IsHDEnabled()) {
        return false;
    }

    if (deactivateExisting) {
        for (auto& kv : mapDescriptors) {
            if (kv.second.active) {
                kv.second.active = false;
                if (fFileBacked) {
                    CWalletDB(strWalletFile).WriteDescriptor(kv.first, kv.second);
                }
            }
        }
    }

    CKey seed;
    if (!GetKey(m_spk_man->GetHDChain().GetID(), seed)) {
        return false;
    }
    CExtKey masterKey;
    masterKey.SetSeed(seed.begin(), seed.size());
    const CKeyID masterId = masterKey.key.GetPubKey().GetID();
    const std::string masterFp = HexStr(masterId.begin(), masterId.begin() + 4);
    const uint64_t now = static_cast<uint64_t>(GetTime());

    const struct PurposeSpec {
        uint32_t purpose;
        const char* prefix;
        const char* suffix;
    } specs[] = {
        {44, "pkh(", ")"},
        {49, "sh(wpkh(", "))"},
        {84, "wpkh(", ")"},
        {86, "tr(", ")"},
    };

    auto cleanseExtKey = [](CExtKey& k) {
        memory_cleanse(k.chaincode.begin(), k.chaincode.size());
    };
    bool okAll = true;
    for (const auto& spec : specs) {
        CExtKey pKey, cKey, acctKey;
        if (!masterKey.Derive(pKey, spec.purpose | BIP32_HARDENED_KEY_LIMIT) ||
            !pKey.Derive(cKey, BIP32_HDCHAIN | BIP32_HARDENED_KEY_LIMIT) ||
            !cKey.Derive(acctKey, 0 | BIP32_HARDENED_KEY_LIMIT)) {
            cleanseExtKey(pKey);
            cleanseExtKey(cKey);
            cleanseExtKey(acctKey);
            okAll = false;
            break;
        }
        cleanseExtKey(pKey);
        cleanseExtKey(cKey);
        const std::string originStr = strprintf("[%s/%uh/%uh/0h]", masterFp, spec.purpose, BIP32_HDCHAIN);
        std::string xprvStr = KeyIO::EncodeExtKey(acctKey);
        cleanseExtKey(acctKey);
        for (int chainIdx = 0; chainIdx <= 1; ++chainIdx) {
            std::string expr = strprintf("%s%s%s/%d/*%s", spec.prefix, originStr, xprvStr, chainIdx, spec.suffix);
            std::vector<std::string> warnings;
            std::string err;
            const bool imported = ImportDescriptorRecord(expr, /*active=*/true, 0, 19, 0, now, /*internal=*/(chainIdx == 1), "", warnings, err);
            if (!expr.empty()) {
                memory_cleanse(&expr[0], expr.size());
            }
            if (!imported) {
                LogPrintf("CWallet::SetupDefaultDescriptors: failed purpose=%u internal=%d: %s\n", spec.purpose, chainIdx, err);
                okAll = false;
                break;
            }
        }
        if (!xprvStr.empty()) {
            memory_cleanse(&xprvStr[0], xprvStr.size());
        }
        if (!okAll) break;
    }
    cleanseExtKey(masterKey);
    return okAll;
}

bool CWallet::AdvanceDescriptorNextIndex(const uint256& id)
{
    LOCK(cs_wallet);
    auto it = mapDescriptors.find(id);
    if (it == mapDescriptors.end()) {
        return false;
    }
    WalletDescriptorRecord& rec = it->second;
    std::string parseErr;
    auto parsed = ParseDescriptor(rec.descriptor, parseErr, false);
    if (!parsed) {
        return false;
    }
    if (!parsed->IsRange()) {
        return true;
    }
    constexpr int64_t kMaxInt32 = std::numeric_limits<int32_t>::max();
    if (rec.next_index < 0 || rec.next_index >= std::numeric_limits<int32_t>::max()) {
        return false;
    }
    rec.next_index += 1;
    std::vector<CExtKey> extKeys;
    (void)GetDescriptorExtKeys(id, extKeys);
    if (static_cast<int64_t>(rec.next_index) + 5 > rec.range_end &&
        rec.range_end < kMaxInt32 &&
        !IsLocked() && !IsPrivateKeysDisabled() && !extKeys.empty()) {
        const int64_t newEnd64 = std::min<int64_t>(kMaxInt32, static_cast<int64_t>(rec.range_end) + 20);
        for (int64_t p = static_cast<int64_t>(rec.range_end) + 1; p <= newEnd64; ++p) {
            FlatSigningProvider topProv;
            std::vector<CScript> topScripts;
            std::string topErr;
            if (!parsed->Expand(static_cast<int32_t>(p), this, topScripts, topProv, topErr, &extKeys)) break;
            ApplyProviderAtPos(this, topProv, topScripts, GetTime(), false, true, topErr);
        }
        rec.range_end = static_cast<int32_t>(newEnd64);
    }
    if (fFileBacked) {
        CWalletDB(strWalletFile).WriteDescriptor(id, rec);
    }
    return true;
}

bool CWallet::GetNewDescriptorDestination(const std::string& addressType,
                                         bool internal,
                                         CTxDestination& destOut,
                                         std::string& errOut,
                                         const std::string& label,
                                         bool advanceIndex,
                                         uint256* matchedIdOut)
{
    AssertLockHeld(cs_wallet);
    std::string targetFunc;
    if (addressType == "legacy") targetFunc = "pkh";
    else if (addressType == "p2sh-segwit") targetFunc = "sh";
    else if (addressType == "bech32") targetFunc = "wpkh";
    else if (addressType == "bech32m") targetFunc = "tr";
    else {
        errOut = strprintf("Unknown address type '%s'", addressType);
        return false;
    }

    uint256 matchedId;
    WalletDescriptorRecord* matchedRec = nullptr;
    std::unique_ptr<Descriptor> matchedParsed;
    for (auto& kv : mapDescriptors) {
        if (!kv.second.active || kv.second.internal != internal) continue;
        std::string parseErr;
        auto parsed = ParseDescriptor(kv.second.descriptor, parseErr, false);
        if (!parsed) continue;
        if (parsed->GetDescriptorType() == targetFunc) {
            matchedId = kv.first;
            matchedRec = &kv.second;
            matchedParsed = std::move(parsed);
            break;
        }
    }
    if (!matchedRec || !matchedParsed) {
        errOut = strprintf("No active %s descriptor found for '%s'", internal ? "internal" : "receive", addressType);
        return false;
    }
    if (matchedIdOut) {
        *matchedIdOut = matchedId;
    }

    const int32_t idx = matchedParsed->IsRange() ? matchedRec->next_index : 0;
    if (matchedParsed->IsRange() && (idx < 0 || idx >= std::numeric_limits<int32_t>::max())) {
        errOut = "Descriptor index range exhausted";
        return false;
    }
    std::vector<CExtKey> extKeys;
    (void)GetDescriptorExtKeys(matchedId, extKeys);

    FlatSigningProvider provider;
    std::vector<CScript> scripts;
    if (!matchedParsed->Expand(idx, this, scripts, provider, errOut, extKeys.empty() ? nullptr : &extKeys) || scripts.empty()) {
        if (errOut.empty()) errOut = "Failed expanding active descriptor";
        return false;
    }

    // If unlocked & private keys exist for this index, ensure they are stored in DB/keystore.
    // Fail closed if a private-key-enabled wallet is locked past its pre-generated lookahead or yielded no keys.
    if (!IsPrivateKeysDisabled()) {
        if (!IsLocked()) {
            if (provider.keys.empty()) {
                errOut = "Unlocked descriptor wallet did not produce private keys for new destination";
                return false;
            }
            std::string applyErr;
            if (!ApplyProviderAtPos(this, provider, scripts, GetTime(), /*allowWatchOnly=*/false, /*writeDb=*/true, applyErr)) {
                errOut = applyErr;
                return false;
            }
        } else {
            if (provider.pubkeys.empty()) {
                errOut = "Wallet is locked and descriptor produced no pre-generated keys";
                return false;
            }
            for (const auto& pkKv : provider.pubkeys) {
                if (!HaveKey(pkKv.first)) {
                    errOut = "Descriptor keypool exhausted while wallet is locked; unlock wallet to generate new keys";
                    return false;
                }
                auto& meta = mapKeyMetadata[pkKv.first];
                if (meta.nCreateTime == 0) meta.nCreateTime = GetTime();
                auto itO = provider.origins.find(pkKv.first);
                if (itO != provider.origins.end()) meta.key_origin = itO->second;
            }
            for (const auto& sKv : provider.scripts) {
                if (!HaveCScript(sKv.first)) LoadCScript(sKv.second);
            }
            for (const auto& wKv : provider.witness_scripts) {
                CScript dummy;
                if (!GetWitnessScript(wKv.first, dummy)) LoadCScript(wKv.second);
            }
            for (const auto& tKv : provider.taproot_spend_info) {
                AddTaprootSpendInfo(tKv.first, tKv.second);
            }
        }
    } else {
        // Watch-only / external signer wallet: private keys are intentionally disabled.
        for (const auto& pkKv : provider.pubkeys) {
            auto& meta = mapKeyMetadata[pkKv.first];
            if (meta.nCreateTime == 0) meta.nCreateTime = GetTime();
            auto itO = provider.origins.find(pkKv.first);
            if (itO != provider.origins.end()) meta.key_origin = itO->second;
            if (!HaveKey(pkKv.first)) {
                LoadWatchOnly(GetScriptForRawPubKey(pkKv.second));
            }
        }
        for (const auto& sKv : provider.scripts) {
            if (!HaveCScript(sKv.first)) LoadCScript(sKv.second);
        }
        for (const auto& wKv : provider.witness_scripts) {
            CScript dummy;
            if (!GetWitnessScript(wKv.first, dummy)) LoadCScript(wKv.second);
        }
        for (const auto& tKv : provider.taproot_spend_info) {
            AddTaprootSpendInfo(tKv.first, tKv.second);
        }
        for (const CScript& spk : scripts) {
            if (!HaveWatchOnly(spk)) AddWatchOnly(spk);
        }
    }

    if (!ExtractDestination(scripts[0], destOut)) {
        errOut = "Descriptor script does not represent a standard destination";
        return false;
    }

    if (matchedParsed->IsRange() && advanceIndex) {
        matchedRec->next_index = idx + 1;
        // Top up keypool range lookahead if unlocked
        constexpr int64_t kMaxInt32 = std::numeric_limits<int32_t>::max();
        if (static_cast<int64_t>(matchedRec->next_index) + 5 > matchedRec->range_end &&
            matchedRec->range_end < kMaxInt32 &&
            !IsLocked() && !IsPrivateKeysDisabled() && !extKeys.empty()) {
            const int64_t newEnd64 = std::min<int64_t>(kMaxInt32, static_cast<int64_t>(matchedRec->range_end) + 20);
            for (int64_t p = static_cast<int64_t>(matchedRec->range_end) + 1; p <= newEnd64; ++p) {
                FlatSigningProvider topProv;
                std::vector<CScript> topScripts;
                std::string topErr;
                if (!matchedParsed->Expand(static_cast<int32_t>(p), this, topScripts, topProv, topErr, &extKeys)) break;
                ApplyProviderAtPos(this, topProv, topScripts, GetTime(), false, true, topErr);
            }
            matchedRec->range_end = static_cast<int32_t>(newEnd64);
        }
    }
    if (fFileBacked && advanceIndex) {
        CWalletDB(strWalletFile).WriteDescriptor(matchedId, *matchedRec);
    }
    if (!internal) {
        const std::string effLabel = !label.empty() ? label : matchedRec->label;
        SetAddressBook(destOut, effLabel, AddressBook::AddressBookPurpose::RECEIVE);
    }
    return true;
}

bool CWallet::FindDescriptorForScript(const CScript& script,
                                      std::string& concreteDescOut,
                                      std::string& fingerprintOut,
                                      int32_t maxProbeRange) const
{
    LOCK(cs_wallet);
    concreteDescOut.clear();
    fingerprintOut.clear();

    for (const auto& kv : mapDescriptors) {
        const WalletDescriptorRecord& rec = kv.second;
        std::string err;
        auto parsed = ParseDescriptor(rec.descriptor, err, false);
        if (!parsed) continue;
        constexpr int64_t kMaxInt32 = std::numeric_limits<int32_t>::max();
        const int64_t start = parsed->IsRange() ? std::max<int64_t>(0, rec.range_start) : 0;
        const int64_t rawLimit = std::max<int64_t>(rec.range_end, rec.next_index) + 20;
        const int64_t limit = parsed->IsRange() ? std::min<int64_t>({kMaxInt32, start + static_cast<int64_t>(maxProbeRange), std::max<int64_t>(start, rawLimit)}) : 0;
        for (int64_t pos = start; pos <= limit; ++pos) {
            std::vector<CScript> scripts;
            FlatSigningProvider prov;
            if (!parsed->Expand(static_cast<int32_t>(pos), this, scripts, prov, err)) break;
            for (const CScript& spk : scripts) {
                if (spk == script) {
                    if (!parsed->IsRange()) {
                        concreteDescOut = parsed->ToString();
                    } else {
                        std::string noCsum = parsed->ToStringNoChecksum();
                        std::string concrete;
                        size_t cur = 0;
                        while (true) {
                            const size_t star = noCsum.find("/*", cur);
                            if (star == std::string::npos) {
                                concrete.append(noCsum, cur, noCsum.size() - cur);
                                break;
                            }
                            concrete.append(noCsum, cur, star - cur);
                            concrete += "/";
                            concrete += std::to_string(pos);
                            cur = star + 2;
                        }
                        concreteDescOut = AddDescriptorChecksum(concrete);
                    }
                    const auto origins = parsed->GetOrigins();
                    if (!origins.empty()) {
                        fingerprintOut = HexStr(origins[0].fingerprint, origins[0].fingerprint + 4);
                    } else if (!prov.origins.empty()) {
                        const KeyOriginInfo& orig = prov.origins.begin()->second;
                        fingerprintOut = HexStr(orig.fingerprint, orig.fingerprint + 4);
                    }
                    return true;
                }
            }
        }
    }
    return false;
}

bool CWallet::AddBLSKey(const CKeyID& keyid, const CBLSSecretKey& blsKey)
{
    AssertLockHeld(cs_wallet);
    if (!blsKey.IsValid()) {
        return false;
    }
    if (IsCrypted()) {
        LOCK(cs_KeyStore);
        if (IsLocked() || vMasterKey.empty()) {
            return false;
        }
        CKeyingMaterial vchPlaintext(blsKey.begin(), blsKey.begin() + 32);
        std::vector<unsigned char> vchCryptedSecret;
        const bool fEncOk = EncryptAuthenticatedSecret(vMasterKey, vchPlaintext, GetBLSKeyIV(keyid), "cblskey", vchCryptedSecret);
        memory_cleanse(vchPlaintext.data(), vchPlaintext.size());
        if (!fEncOk) {
            return false;
        }
        if (fFileBacked) {
            bool fWritten = pwalletdbEncryption
                ? pwalletdbEncryption->WriteCryptedBLSKey(keyid, vchCryptedSecret)
                : CWalletDB(strWalletFile).WriteCryptedBLSKey(keyid, vchCryptedSecret);
            if (!fWritten) {
                return false;
            }
        }
        mapCryptedBLSKeys[keyid] = std::move(vchCryptedSecret);
        setLegacyUnencryptedBLSKeys.erase(keyid);
        mapBLSKeys[keyid] = blsKey;
        return true;
    }
    if (fFileBacked && !CWalletDB(strWalletFile).WriteBLSKey(keyid, blsKey)) {
        return false;
    }
    mapBLSKeys[keyid] = blsKey;
    return true;
}

bool CWallet::LoadBLSKey(const CKeyID& keyid, const CBLSSecretKey& blsKey)
{
    AssertLockHeld(cs_wallet);
    mapBLSKeys[keyid] = blsKey;
    return true;
}

bool CWallet::LoadCryptedBLSKey(const CKeyID& keyid, const std::vector<unsigned char>& vchCryptedSecret)
{
    AssertLockHeld(cs_wallet);
    mapCryptedBLSKeys[keyid] = vchCryptedSecret;
    return true;
}

bool CWallet::GetBLSKey(const CKeyID& keyid, CBLSSecretKey& blsSecretKeyOut) const
{
    AssertLockHeld(cs_wallet);

    if (IsCrypted()) {
        LOCK(cs_KeyStore);
        if (IsLocked()) {
            return false;
        }
    }

    auto itBLS = mapBLSKeys.find(keyid);
    if (itBLS != mapBLSKeys.end()) {
        blsSecretKeyOut = itBLS->second;
        return blsSecretKeyOut.IsValid();
    }

    if (IsCrypted()) {
        LOCK(cs_KeyStore);
        if (!IsLocked() && !vMasterKey.empty()) {
            auto itCrypted = mapCryptedBLSKeys.find(keyid);
            if (itCrypted != mapCryptedBLSKeys.end()) {
                CKeyingMaterial vchPlaintext;
                bool fWasLegacy = false;
                if (DecryptAuthenticatedSecret(vMasterKey, itCrypted->second, GetBLSKeyIV(keyid), "cblskey", vchPlaintext, &fWasLegacy) &&
                    vchPlaintext.size() == 32) {
                    CBLSSecretKey decryptedKey;
                    const bool fSetOk = decryptedKey.SetBuf(vchPlaintext.data(), vchPlaintext.size());
                    memory_cleanse(vchPlaintext.data(), vchPlaintext.size());
                    if (fSetOk && decryptedKey.IsValid()) {
                        blsSecretKeyOut = decryptedKey;
                        const_cast<CWallet*>(this)->mapBLSKeys[keyid] = decryptedKey;
                        return true;
                    }
                } else if (!vchPlaintext.empty()) {
                    memory_cleanse(vchPlaintext.data(), vchPlaintext.size());
                }
                LogPrintf("CWallet::GetBLSKey(): Failed authenticating or decoding encrypted BLS key for %s\n", keyid.ToString());
                return false;
            }
        }
    }

    // Auto-derive deterministically if we own the corresponding ECDSA key!
    if (HaveKey(keyid)) {
        CBLSSecretKey newBLSKey;
        CKey ecdsaKey;
        if (GetKey(keyid, ecdsaKey) && ecdsaKey.IsValid()) {
            newBLSKey = DeriveBLSFromCKey(ecdsaKey);
        } else {
            return false;
        }
        if (newBLSKey.IsValid()) {
            CWallet* mutableWallet = const_cast<CWallet*>(this);
            if (mutableWallet->AddBLSKey(keyid, newBLSKey)) {
                blsSecretKeyOut = newBLSKey;
                LogPrintf("CWallet::GetBLSKey: Automatically derived and saved BLS key for address %s\n", EncodeDestination(keyid));
                return true;
            }
        }
    }
    return false;
}

bool CWallet::AddKeyPubKey(const CKey& secret, const CPubKey& pubkey)
{
    AssertLockHeld(cs_wallet); // mapKeyMetadata
    if (!CCryptoKeyStore::AddKeyPubKey(secret, pubkey))
        return false;

    // TODO: Move the follow block entirely inside the spkm (including WriteKey to AddKeyPubKeyWithDB)
    // check if we need to remove from watch-only
    CScript script;
    script = GetScriptForDestination(pubkey.GetID());
    if (HaveWatchOnly(script))
        RemoveWatchOnly(script);

    script = GetScriptForRawPubKey(pubkey);
    if (HaveWatchOnly(script)) {
        RemoveWatchOnly(script);
    }

    if (pubkey.IsCompressed()) {
        CScript witnessScript = GetScriptForDestination(WitnessV0KeyHash(pubkey.GetID()));
        if (HaveWatchOnly(witnessScript)) {
            RemoveWatchOnly(witnessScript);
        }
        CScript p2shWitnessScript = GetScriptForDestination(CScriptID(witnessScript));
        if (HaveWatchOnly(p2shWitnessScript)) {
            RemoveWatchOnly(p2shWitnessScript);
        }
        const CXOnlyPubKey internal(pubkey.begin() + 1, 32);
        const CPubKey tweaked = internal.CreateTapTweak(nullptr, nullptr);
        if (tweaked.IsCompressed() && tweaked.IsValid()) {
            CScript tapScript = GetScriptForDestination(WitnessV1Taproot(CXOnlyPubKey(tweaked.begin() + 1, 32)));
            if (HaveWatchOnly(tapScript)) {
                RemoveWatchOnly(tapScript);
            }
        }
    }

    if (!fFileBacked)
        return true;
    if (!IsCrypted()) {
        return CWalletDB(strWalletFile).WriteKey(
                pubkey,
                secret.GetPrivKey(),
                mapKeyMetadata[pubkey.GetID()]);
    }
    return true;
}

bool CWallet::AddCryptedKey(const CPubKey& vchPubKey,
    const std::vector<unsigned char>& vchCryptedSecret)
{
    if (!CCryptoKeyStore::AddCryptedKey(vchPubKey, vchCryptedSecret))
        return false;
    if (!fFileBacked)
        return true;
    {
        LOCK(cs_wallet);
        if (pwalletdbEncryption)
            return pwalletdbEncryption->WriteCryptedKey(vchPubKey,
                vchCryptedSecret,
                mapKeyMetadata[vchPubKey.GetID()]);
        else
            return CWalletDB(strWalletFile).WriteCryptedKey(vchPubKey, vchCryptedSecret, mapKeyMetadata[vchPubKey.GetID()]);
    }
    return false;
}

bool CWallet::LoadKeyMetadata(const CPubKey& pubkey, const CKeyMetadata& meta)
{
    AssertLockHeld(cs_wallet); // mapKeyMetadata
    if (meta.nCreateTime && (!nTimeFirstKey || meta.nCreateTime < nTimeFirstKey))
        nTimeFirstKey = meta.nCreateTime;

    mapKeyMetadata[pubkey.GetID()] = meta;
    return true;
}

bool CWallet::LoadCryptedKey(const CPubKey& vchPubKey, const std::vector<unsigned char>& vchCryptedSecret)
{
    return CCryptoKeyStore::AddCryptedKey(vchPubKey, vchCryptedSecret);
}

bool CWallet::AddCScript(const CScript& redeemScript)
{
    if (!CCryptoKeyStore::AddCScript(redeemScript))
        return false;
    if (!fFileBacked)
        return true;
    return CWalletDB(strWalletFile).WriteCScript(Hash160(redeemScript), redeemScript);
}

bool CWallet::AddWitnessScript(const CScript& witnessScript)
{
    if (!CCryptoKeyStore::AddWitnessScript(witnessScript))
        return false;
    if (!fFileBacked)
        return true;
    return CWalletDB(strWalletFile).WriteCScript(Hash160(witnessScript), witnessScript);
}

void CWallet::LearnRelatedScripts(const CPubKey& key)
{
    if (key.IsCompressed()) {
        CScript witnessScript = GetScriptForDestination(WitnessV0KeyHash(key.GetID()));
        if (!HaveCScript(CScriptID(witnessScript))) {
            AddCScript(witnessScript);
        }
    }
}

bool CWallet::LoadCScript(const CScript& redeemScript)
{
    /* A sanity check was added in pull #3843 to avoid adding redeemScripts
     * that never can be redeemed. However, old wallets may still contain
     * these. Do not add them to the wallet and warn. */
    if (redeemScript.size() > MAX_SCRIPT_ELEMENT_SIZE) {
        if (redeemScript.size() <= MAX_STANDARD_P2WSH_SCRIPT_SIZE) {
            return CCryptoKeyStore::AddWitnessScript(redeemScript);
        }
        std::string strAddr = EncodeDestination(CScriptID(redeemScript));
        LogPrintf("%s: Warning: This wallet contains a redeemScript of size %i which exceeds maximum size %i thus can never be redeemed. Do not use address %s.\n",
            __func__, redeemScript.size(), MAX_SCRIPT_ELEMENT_SIZE, strAddr);
        return true;
    }

    return CCryptoKeyStore::AddCScript(redeemScript);
}

bool CWallet::AddWatchOnly(const CScript& dest)
{
    if (!CCryptoKeyStore::AddWatchOnly(dest))
        return false;
    nTimeFirstKey = 1; // No birthday information for watch-only keys.
    NotifyWatchonlyChanged(true);
    if (!fFileBacked)
        return true;
    return CWalletDB(strWalletFile).WriteWatchOnly(dest);
}

bool CWallet::RemoveWatchOnly(const CScript& dest)
{
    AssertLockHeld(cs_wallet);
    if (!CCryptoKeyStore::RemoveWatchOnly(dest))
        return false;
    if (!HaveWatchOnly())
        NotifyWatchonlyChanged(false);
    if (fFileBacked)
        if (!CWalletDB(strWalletFile).EraseWatchOnly(dest))
            return false;

    return true;
}

bool CWallet::LoadWatchOnly(const CScript& dest)
{
    return CCryptoKeyStore::AddWatchOnly(dest);
}

bool CWallet::Unlock(const SecureString& strWalletPassphrase, bool stakingOnly)
{
    CCrypter crypter;
    CKeyingMaterial vMasterKey;
    bool fUnlocked = false;

    {
        LOCK(cs_wallet);
        const bool prevStakingOnly = fWalletUnlockStaking;
        fWalletUnlockStaking = stakingOnly;
        for (const MasterKeyMap::value_type& pMasterKey : mapMasterKeys) {
            if (!crypter.SetKeyFromPassphrase(strWalletPassphrase, pMasterKey.second.vchSalt, pMasterKey.second.nDeriveIterations, pMasterKey.second.nDerivationMethod)) {
                fWalletUnlockStaking = prevStakingOnly;
                return false;
            }
            if (!crypter.Decrypt(pMasterKey.second.vchCryptedKey, vMasterKey))
                continue; // try another master key
            if (Unlock(vMasterKey)) {
                fUnlocked = true;
                break;
            }
        }
        if (!fUnlocked) {
            fWalletUnlockStaking = prevStakingOnly;
        }
    }
    if (fUnlocked && !stakingOnly && fFileBacked) {
        const fs::path legacyMnConf = GetDataDir() / "masternode.conf";
        if (fs::exists(legacyMnConf)) {
            MigrateLegacyMasternodeConfToWallet(this, legacyMnConf);
        }
    }
    return fUnlocked;
}

bool CWallet::Lock()
{
    if (!SetCrypted())
        return false;

    {
        LOCK2(cs_wallet, cs_KeyStore);
        if (!vMasterKey.empty()) {
            memory_cleanse(vMasterKey.data(), vMasterKey.size());
            CKeyingMaterial().swap(vMasterKey);
        }
        fWalletUnlockStaking = false;
        for (auto& kv : mapBLSKeys) {
            kv.second.Reset();
        }
        mapBLSKeys.clear();
        mapDescriptorExtKeys.clear();
    }

    musig2::ClearActiveMuSig2SecNonces();
    NotifyStatusChanged(this);
    return true;
}

bool CWallet::Unlock(const CKeyingMaterial& vMasterKeyIn)
{
    std::vector<std::pair<CKeyID, std::vector<unsigned char>>> vUpgradeCryptedBLS;
    std::vector<std::pair<uint256, std::vector<unsigned char>>> vUpgradeCryptedDesc;

    {
        LOCK2(cs_wallet, cs_KeyStore);
        if (!SetCrypted())
            return false;

        bool keyPass = false;
        bool keyFail = false;
        CryptedKeyMap::const_iterator mi = mapCryptedKeys.begin();
        for (; mi != mapCryptedKeys.end(); ++mi) {
            const CPubKey& vchPubKey = (*mi).second.first;
            const std::vector<unsigned char>& vchCryptedSecret = (*mi).second.second;
            CKeyingMaterial vchSecret;
            if (!DecryptSecret(vMasterKeyIn, vchCryptedSecret, vchPubKey.GetHash(), vchSecret)) {
                keyFail = true;
                break;
            }
            if (vchSecret.size() != 32) {
                keyFail = true;
                break;
            }
            CKey key;
            key.Set(vchSecret.begin(), vchSecret.end(), vchPubKey.IsCompressed());
            if (!key.IsValid() || key.GetPubKey() != vchPubKey) {
                keyFail = true;
                break;
            }
            keyPass = true;
            if (fDecryptionThoroughlyChecked)
                break;
        }

        if (keyPass && keyFail) {
            LogPrintf("The wallet is probably corrupted: Some keys decrypt but not all.\n");
            throw std::runtime_error("Error unlocking wallet: some keys decrypt but not all. Your wallet file may be corrupt.");
        }

        if (keyFail || !keyPass)
            return false;

        vMasterKey = vMasterKeyIn;
        fDecryptionThoroughlyChecked = true;

        for (const auto& kv : mapCryptedBLSKeys) {
            CKeyingMaterial vchPlaintext;
            bool fWasLegacy = false;
            bool fLoadedOk = false;
            if (DecryptAuthenticatedSecret(vMasterKeyIn, kv.second, GetBLSKeyIV(kv.first), "cblskey", vchPlaintext, &fWasLegacy) &&
                vchPlaintext.size() == 32) {
                CBLSSecretKey blsKey;
                if (blsKey.SetBuf(vchPlaintext.data(), vchPlaintext.size()) && blsKey.IsValid()) {
                    mapBLSKeys[kv.first] = blsKey;
                    fLoadedOk = true;
                    if (fWasLegacy) {
                        std::vector<unsigned char> vchUpgraded;
                        if (EncryptAuthenticatedSecret(vMasterKeyIn, vchPlaintext, GetBLSKeyIV(kv.first), "cblskey", vchUpgraded)) {
                            vUpgradeCryptedBLS.emplace_back(kv.first, std::move(vchUpgraded));
                        }
                    }
                }
            }
            if (!fLoadedOk) {
                LogPrintf("CWallet::Unlock(): Skipping invalid or tampered encrypted BLS key %s\n", kv.first.ToString());
            }
            if (!vchPlaintext.empty()) {
                memory_cleanse(vchPlaintext.data(), vchPlaintext.size());
            }
        }
        for (const auto& kv : mapCryptedDescriptorExtKeys) {
            CKeyingMaterial vchPlaintext;
            bool fWasLegacy = false;
            bool fLoadedOk = false;
            if (DecryptAuthenticatedSecret(vMasterKeyIn, kv.second, GetDescKeyIV(kv.first), "cdesckey", vchPlaintext, &fWasLegacy)) {
                std::vector<unsigned char> raw(vchPlaintext.begin(), vchPlaintext.end());
                std::vector<CExtKey> decoded;
                if (UnserializeExtKeyList(raw, decoded) &&
                    ValidateDescriptorExtKeysForRecord(mapDescriptors, kv.first, decoded)) {
                    mapDescriptorExtKeys[kv.first] = std::move(decoded);
                    fLoadedOk = true;
                    if (fWasLegacy) {
                        std::vector<unsigned char> vchUpgraded;
                        if (EncryptAuthenticatedSecret(vMasterKeyIn, vchPlaintext, GetDescKeyIV(kv.first), "cdesckey", vchUpgraded)) {
                            vUpgradeCryptedDesc.emplace_back(kv.first, std::move(vchUpgraded));
                        }
                    }
                }
                if (!raw.empty()) memory_cleanse(raw.data(), raw.size());
            }
            if (!fLoadedOk) {
                LogPrintf("CWallet::Unlock(): Skipping invalid or tampered encrypted descriptor extkeys %s\n", kv.first.ToString());
            }
            if (!vchPlaintext.empty()) {
                memory_cleanse(vchPlaintext.data(), vchPlaintext.size());
            }
        }
    }

    bool fMigratedAny = false;
    {
        LOCK(cs_wallet);
        if (!vUpgradeCryptedBLS.empty() || !vUpgradeCryptedDesc.empty()) {
            if (fFileBacked) {
                CWalletDB walletdb(strWalletFile);
                if (walletdb.TxnBegin()) {
                    bool fAllWritten = true;
                    for (const auto& item : vUpgradeCryptedBLS) {
                        if (!walletdb.WriteCryptedBLSKey(item.first, item.second)) {
                            fAllWritten = false;
                            break;
                        }
                    }
                    if (fAllWritten) {
                        for (const auto& item : vUpgradeCryptedDesc) {
                            if (!walletdb.WriteCryptedDescExtKey(item.first, item.second)) {
                                fAllWritten = false;
                                break;
                            }
                        }
                    }
                    if (fAllWritten && walletdb.TxnCommit()) {
                        fMigratedAny = true;
                        LOCK(cs_KeyStore);
                        for (auto& item : vUpgradeCryptedBLS) {
                            mapCryptedBLSKeys[item.first] = std::move(item.second);
                        }
                        for (auto& item : vUpgradeCryptedDesc) {
                            mapCryptedDescriptorExtKeys[item.first] = std::move(item.second);
                        }
                    } else {
                        walletdb.TxnAbort();
                        LogPrintf("CWallet::Unlock(): Failed committing authenticated KTA1 upgrade transaction\n");
                    }
                }
            } else {
                LOCK(cs_KeyStore);
                for (auto& item : vUpgradeCryptedBLS) {
                    mapCryptedBLSKeys[item.first] = std::move(item.second);
                }
                for (auto& item : vUpgradeCryptedDesc) {
                    mapCryptedDescriptorExtKeys[item.first] = std::move(item.second);
                }
            }
        }
        if (fFileBacked && !setLegacyUnencryptedBLSKeys.empty()) {
            struct MigratedBLSEntry {
                CKeyID keyid;
                std::vector<unsigned char> vchCryptedSecret;
                CBLSSecretKey blsKey;
            };
            std::vector<MigratedBLSEntry> vMigrated;
            {
                CWalletDB walletdb(strWalletFile);
                if (walletdb.TxnBegin()) {
                    for (const CKeyID& keyid : setLegacyUnencryptedBLSKeys) {
                        CBLSSecretKey legacyKey;
                        if (walletdb.ReadBLSKey(keyid, legacyKey) && legacyKey.IsValid()) {
                            CKeyingMaterial vchPlaintext(legacyKey.begin(), legacyKey.begin() + 32);
                            std::vector<unsigned char> vchCryptedSecret;
                            const bool fEnc = EncryptAuthenticatedSecret(vMasterKeyIn, vchPlaintext, GetBLSKeyIV(keyid), "cblskey", vchCryptedSecret);
                            memory_cleanse(vchPlaintext.data(), vchPlaintext.size());
                            if (fEnc && walletdb.WriteCryptedBLSKey(keyid, vchCryptedSecret)) {
                                vMigrated.push_back({keyid, std::move(vchCryptedSecret), legacyKey});
                            } else {
                                LogPrintf("CWallet::Unlock(): Failed to migrate legacy BLS key %s\n", keyid.ToString());
                            }
                        } else {
                            LogPrintf("CWallet::Unlock(): Failed to read legacy BLS key %s during migration\n", keyid.ToString());
                        }
                        legacyKey.Reset();
                    }
                    if (walletdb.TxnCommit()) {
                        fMigratedAny = !vMigrated.empty() || fMigratedAny;
                        LOCK(cs_KeyStore);
                        const bool fStillUnlocked = !IsLocked();
                        for (auto& item : vMigrated) {
                            mapCryptedBLSKeys[item.keyid] = std::move(item.vchCryptedSecret);
                            if (fStillUnlocked) {
                                mapBLSKeys[item.keyid] = item.blsKey;
                            }
                            setLegacyUnencryptedBLSKeys.erase(item.keyid);
                            item.blsKey.Reset();
                        }
                    } else {
                        for (auto& item : vMigrated) {
                            item.blsKey.Reset();
                        }
                        walletdb.TxnAbort();
                        LogPrintf("CWallet::Unlock(): TxnCommit failed during legacy BLS migration\n");
                    }
                }
            }
        }
        if (fFileBacked && !setLegacyUnencryptedDescExtKeys.empty()) {
            CWalletDB walletdb(strWalletFile);
            if (walletdb.TxnBegin()) {
                std::vector<std::pair<uint256, std::vector<unsigned char>>> migratedDesc;
                for (const uint256& did : setLegacyUnencryptedDescExtKeys) {
                    std::vector<unsigned char> rawExt;
                    if (walletdb.ReadDescExtKey(did, rawExt) && !rawExt.empty()) {
                        CKeyingMaterial plain(rawExt.begin(), rawExt.end());
                        memory_cleanse(rawExt.data(), rawExt.size());
                        std::vector<unsigned char> enc;
                        if (EncryptAuthenticatedSecret(vMasterKeyIn, plain, GetDescKeyIV(did), "cdesckey", enc) &&
                            walletdb.WriteCryptedDescExtKey(did, enc)) {
                            migratedDesc.emplace_back(did, std::move(enc));
                        }
                    }
                }
                if (walletdb.TxnCommit() && !migratedDesc.empty()) {
                    fMigratedAny = true;
                    LOCK(cs_KeyStore);
                    for (auto& kv : migratedDesc) {
                        mapCryptedDescriptorExtKeys[kv.first] = std::move(kv.second);
                        setLegacyUnencryptedDescExtKeys.erase(kv.first);
                    }
                } else if (migratedDesc.empty()) {
                    walletdb.TxnAbort();
                }
            }
        }
    }
    if (fMigratedAny) {
        CDB::Rewrite(strWalletFile);
    }

    NotifyStatusChanged(this);
    return true;
}

bool CWallet::ChangeWalletPassphrase(const SecureString& strOldWalletPassphrase, const SecureString& strNewWalletPassphrase)
{
    bool fWasLocked = IsLocked();
    SecureString strOldWalletPassphraseFinal = strOldWalletPassphrase;

    {
        LOCK(cs_wallet);
        Lock();

        CCrypter crypter;
        CKeyingMaterial vMasterKey;
        for (MasterKeyMap::value_type& pMasterKey : mapMasterKeys) {
            if (!crypter.SetKeyFromPassphrase(strOldWalletPassphraseFinal, pMasterKey.second.vchSalt, pMasterKey.second.nDeriveIterations, pMasterKey.second.nDerivationMethod))
                return false;
            if (!crypter.Decrypt(pMasterKey.second.vchCryptedKey, vMasterKey))
                return false;
            if (Unlock(vMasterKey)) {
                CMasterKey kMasterKey = pMasterKey.second;
                kMasterKey.vchSalt.resize(WALLET_CRYPTO_SALT_SIZE);
                GetStrongRandBytes(&kMasterKey.vchSalt[0], WALLET_CRYPTO_SALT_SIZE);

                int64_t nStartTime = GetTimeMillis();
                crypter.SetKeyFromPassphrase(strNewWalletPassphrase, kMasterKey.vchSalt, kMasterKey.nDeriveIterations, kMasterKey.nDerivationMethod);
                int64_t nElapsed = std::max<int64_t>(GetTimeMillis() - nStartTime, 1);
                kMasterKey.nDeriveIterations = static_cast<unsigned int>(std::min<double>(10000000.0, std::max<double>(25000.0, kMasterKey.nDeriveIterations * (100.0 / static_cast<double>(nElapsed)))));

                nStartTime = GetTimeMillis();
                crypter.SetKeyFromPassphrase(strNewWalletPassphrase, kMasterKey.vchSalt, kMasterKey.nDeriveIterations, kMasterKey.nDerivationMethod);
                nElapsed = std::max<int64_t>(GetTimeMillis() - nStartTime, 1);
                kMasterKey.nDeriveIterations = static_cast<unsigned int>(std::min<double>(10000000.0, std::max<double>(25000.0, (kMasterKey.nDeriveIterations + kMasterKey.nDeriveIterations * 100.0 / static_cast<double>(nElapsed)) / 2.0)));

                LogPrintf("Wallet passphrase changed to an nDeriveIterations of %i\n", kMasterKey.nDeriveIterations);

                if (!crypter.SetKeyFromPassphrase(strNewWalletPassphrase, kMasterKey.vchSalt, kMasterKey.nDeriveIterations, kMasterKey.nDerivationMethod) ||
                    !crypter.Encrypt(vMasterKey, kMasterKey.vchCryptedKey) ||
                    (fFileBacked && !CWalletDB(strWalletFile).WriteMasterKey(pMasterKey.first, kMasterKey))) {
                    if (fWasLocked) Lock();
                    return false;
                }
                pMasterKey.second = kMasterKey;
                if (fWasLocked)
                    Lock();

                return true;
            }
        }
    }

    return false;
}

void CWallet::SetBestChain(const CBlockLocator& loc)
{
    LOCK(cs_wallet);
    CWalletDB walletdb(strWalletFile);
    walletdb.WriteBestBlock(loc);
}

bool CWallet::SetMinVersion(enum WalletFeature nVersion, CWalletDB* pwalletdbIn, bool fExplicit)
{
    LOCK(cs_wallet); // nWalletVersion
    if (nWalletVersion >= nVersion)
        return true;

    // when doing an explicit upgrade, if we pass the max version permitted, upgrade all the way
    if (fExplicit && nVersion > nWalletMaxVersion) {

        WalletFeature features = FEATURE_PRE_SPLIT_KEYPOOL;

        nVersion = features;
    }

    nWalletVersion = nVersion;

    if (nVersion > nWalletMaxVersion)
        nWalletMaxVersion = nVersion;

    if (fFileBacked) {
        CWalletDB* pwalletdb = pwalletdbIn ? pwalletdbIn : new CWalletDB(strWalletFile);
        if (nWalletVersion > 40000)
            pwalletdb->WriteMinVersion(nWalletVersion);
        if (!pwalletdbIn)
            delete pwalletdb;
    }

    return true;
}

bool CWallet::SetMaxVersion(int nVersion)
{
    LOCK(cs_wallet); // nWalletVersion, nWalletMaxVersion
    // cannot downgrade below current version
    if (nWalletVersion > nVersion)
        return false;

    nWalletMaxVersion = nVersion;

    return true;
}

std::set<uint256> CWallet::GetConflicts(const uint256& txid) const
{
    std::set<uint256> result;
    AssertLockHeld(cs_wallet);

    std::map<uint256, CWalletTx>::const_iterator it = mapWallet.find(txid);
    if (it == mapWallet.end())
        return result;
    const CWalletTx& wtx = it->second;
    if (wtx.IsCoinBase() || IsZeroCoinPoWTransaction(wtx))
        return result;

    std::pair<TxSpends::const_iterator, TxSpends::const_iterator> range;

    for (const CTxIn& txin : wtx.vin) {
        if (mapTxSpends.count(txin.prevout) <= 1)
            continue; // No conflict if zero or one spends
        range = mapTxSpends.equal_range(txin.prevout);
        for (TxSpends::const_iterator it = range.first; it != range.second; ++it)
            result.insert(it->second);
    }
    return result;
}

void CWallet::SyncMetaData(std::pair<TxSpends::iterator, TxSpends::iterator> range)
{
    // We want all the wallet transactions in range to have the same metadata as
    // the oldest (smallest nOrderPos).
    // So: find smallest nOrderPos:

    int nMinOrderPos = std::numeric_limits<int>::max();
    const CWalletTx* copyFrom = nullptr;
    for (TxSpends::iterator it = range.first; it != range.second; ++it) {
        const CWalletTx* wtx = &mapWallet.at(it->second);
        int n = wtx->nOrderPos;
        if (n < nMinOrderPos) {
            nMinOrderPos = n;
            copyFrom = wtx;
        }
    }

    if (!copyFrom) {
        return;
    }

    // Now copy data from copyFrom to rest:
    for (TxSpends::iterator it = range.first; it != range.second; ++it) {
        const uint256& hash = it->second;
        CWalletTx* copyTo = &mapWallet[hash];
        if (copyFrom == copyTo) continue;
        assert(copyFrom && "Oldest wallet transaction in range assumed to have been found.");
        // Coinstakes, Coinbases, and Zero-Coin PoW sentinel registrations do not share metadata with other transactions
        if (copyFrom->IsCoinStake() || copyTo->IsCoinStake() ||
            copyFrom->IsCoinBase() || copyTo->IsCoinBase() ||
            IsZeroCoinPoWTransaction(*copyFrom) || IsZeroCoinPoWTransaction(*copyTo)) continue;
        //if (!copyFrom->IsEquivalentTo(*copyTo)) continue;
        const auto itReplaces = copyTo->mapValue.find("replaces_txid");
        const auto itReplacedBy = copyTo->mapValue.find("replaced_by_txid");
        const std::string savedReplaces = (itReplaces != copyTo->mapValue.end()) ? itReplaces->second : "";
        const std::string savedReplacedBy = (itReplacedBy != copyTo->mapValue.end()) ? itReplacedBy->second : "";
        copyTo->mapValue = copyFrom->mapValue;
        copyTo->mapValue.erase("replaces_txid");
        copyTo->mapValue.erase("replaced_by_txid");
        if (!savedReplaces.empty()) {
            copyTo->mapValue["replaces_txid"] = savedReplaces;
        }
        if (!savedReplacedBy.empty()) {
            copyTo->mapValue["replaced_by_txid"] = savedReplacedBy;
        }
        copyTo->vOrderForm = copyFrom->vOrderForm;
        // fTimeReceivedIsTxTime not copied on purpose
        // nTimeReceived not copied on purpose
        if (copyTo->hashBlock.IsNull()) {
            copyTo->nTimeSmart = copyFrom->nTimeSmart;
        }
        copyTo->fFromMe = copyFrom->fFromMe;
        copyTo->strFromAccount = copyFrom->strFromAccount;
        // nOrderPos not copied on purpose
        // cached members not copied on purpose
    }
}

///////// Init ////////////////

bool CWallet::ParameterInteraction()
{
    if (mapArgs.count("-mintxfee")) {
        CAmount n = 0;
        if (ParseMoney(mapArgs["-mintxfee"], n) && n > 0)
            CWallet::minTxFee = CFeeRate(n);
        else
            return UIError(AmountErrMsg("mintxfee", mapArgs["-mintxfee"]));
    }
    if (mapArgs.count("-paytxfee")) {
        CAmount nFeePerK = 0;
        if (!ParseMoney(mapArgs["-paytxfee"], nFeePerK))
            return UIError(AmountErrMsg("paytxfee", mapArgs["-paytxfee"]));
        if (nFeePerK > nHighTransactionFeeWarning)
            UIWarning(_("Warning: -paytxfee is set very high! This is the transaction fee you will pay if you send a transaction."));
        payTxFee = CFeeRate(nFeePerK, 1000);
        if (payTxFee < ::minRelayTxFee) {
            return UIError(strprintf(_("Invalid amount for -paytxfee=<amount>: '%s' (must be at least %s)"),
                                       mapArgs["-paytxfee"], ::minRelayTxFee.ToString()));
        }
    }
    if (mapArgs.count("-maxtxfee")) {
        CAmount nMaxFee = 0;
        if (!ParseMoney(mapArgs["-maxtxfee"], nMaxFee))
            return UIError(AmountErrMsg("maxtxfee", mapArgs["-maxtxfee"]));
        if (nMaxFee > nHighTransactionMaxFeeWarning)
            UIWarning(_("Warning: -maxtxfee is set very high! Fees this large could be paid on a single transaction."));
        maxTxFee = nMaxFee;
        if (CFeeRate(maxTxFee, 1000) < ::minRelayTxFee) {
            return UIError(strprintf(_("Invalid amount for -maxtxfee=<amount>: '%s' (must be at least the minrelay fee of %s to prevent stuck transactions)"),
                                       mapArgs["-maxtxfee"], ::minRelayTxFee.ToString()));
        }
    }
    if (mapArgs.count("-minstakesplit")) {
        CAmount n = 0;
        if (ParseMoney(mapArgs["-minstakesplit"], n) && n > 0)
            CWallet::minStakeSplitThreshold = n;
        else
            return UIError(AmountErrMsg("minstakesplit", mapArgs["-minstakesplit"]));
    }
    nTxConfirmTarget = GetArg("-txconfirmtarget", 1);
    bSpendZeroConfChange = GetBoolArg("-spendzeroconfchange", DEFAULT_SPEND_ZEROCONF_CHANGE);
    bdisableSystemnotifications = GetBoolArg("-disablesystemnotifications", false);
    fSendFreeTransactions = GetBoolArg("-sendfreetransactions", DEFAULT_SEND_FREE_TRANSACTIONS);

    if (mapArgs.count("-addresstype")) {
        const std::string addrType = GetArg("-addresstype", "");
        if (addrType != "legacy" && addrType != "p2sh-segwit" && addrType != "bech32" && addrType != "bech32m") {
            return UIError(strprintf(_("Unknown address type '%s' for -addresstype"), addrType));
        }
    }
    if (mapArgs.count("-changetype")) {
        const std::string changeType = GetArg("-changetype", "");
        if (changeType != "legacy" && changeType != "p2sh-segwit" && changeType != "bech32" && changeType != "bech32m") {
            return UIError(strprintf(_("Unknown change type '%s' for -changetype"), changeType));
        }
    }

    return true;
}

//////// End Init ////////////

const CKeyingMaterial& CWallet::GetEncryptionKey() const
{
    return vMasterKey;
}

bool CWallet::HasEncryptionKeys() const
{
    return !mapMasterKeys.empty();
}

ScriptPubKeyMan* CWallet::GetScriptPubKeyMan() const
{
    return m_spk_man.get();
}

/**
 * Outpoint is spent if any non-conflicted transaction
 * spends it:
 */
bool CWallet::IsSpent(const uint256& hash, unsigned int n) const
{
    const COutPoint outpoint(hash, n);
    std::pair<TxSpends::const_iterator, TxSpends::const_iterator> range;
    range = mapTxSpends.equal_range(outpoint);
    for (TxSpends::const_iterator it = range.first; it != range.second; ++it) {
        const uint256& wtxid = it->second;
        std::map<uint256, CWalletTx>::const_iterator mit = mapWallet.find(wtxid);
        if (mit != mapWallet.end()) {
            bool fConflicted;
            const int nDepth = mit->second.GetDepthAndMempool(fConflicted);
            // not in mempool txes can spend coins only if not coinstakes
            const bool fConflictedCoinstake = fConflicted && mit->second.IsCoinStake();
            if (nDepth > 0  || (nDepth == 0 && !mit->second.isAbandoned() && !fConflictedCoinstake) )
                return true; // Spent
        }
    }
    return false;
}

void CWallet::AddToSpends(const COutPoint& outpoint, const uint256& wtxid)
{
    mapTxSpends.insert(std::make_pair(outpoint, wtxid));
    setLockedCoins.erase(outpoint);

    std::pair<TxSpends::iterator, TxSpends::iterator> range;
    range = mapTxSpends.equal_range(outpoint);
    SyncMetaData(range);
}


void CWallet::AddToSpends(const uint256& wtxid)
{
    assert(mapWallet.count(wtxid));
    CWalletTx& thisTx = mapWallet[wtxid];
    if (thisTx.IsCoinBase() || IsZeroCoinPoWTransaction(thisTx)) // Coinbases and Zero-Coin PoW sentinel inputs don't spend real UTXOs!
        return;

    for (const CTxIn& txin : thisTx.vin)
        AddToSpends(txin.prevout, wtxid);
}

bool CWallet::GetVinAndKeysFromOutput(COutput out, CTxIn& txinRet, CPubKey& pubKeyRet, CKey& keyRet)
{
    // wait for reindex and/or import to finish
    if (fImporting || fReindex) return false;

    CScript pubScript;

    txinRet = CTxIn(out.tx->GetHash(), out.i);
    pubScript = out.tx->vout[out.i].scriptPubKey; // the inputs PubKey

    CTxDestination address1;
    ExtractDestination(pubScript, address1);

    CKeyID* keyID = boost::get<CKeyID>(&address1);
    if (!keyID) {
        LogPrintf("CWallet::GetVinAndKeysFromOutput -- Address does not refer to a key\n");
        return false;
    }

    if (!GetKey(*keyID, keyRet)) {
        LogPrintf("CWallet::GetVinAndKeysFromOutput -- Private key for address is not known\n");
        return false;
    }

    pubKeyRet = keyRet.GetPubKey();
    return true;
}

bool CWallet::EncryptWallet(const SecureString& strWalletPassphrase)
{
    if (IsCrypted())
        return false;

    CKeyingMaterial vMasterKey;

    vMasterKey.resize(WALLET_CRYPTO_KEY_SIZE);
    GetStrongRandBytes(&vMasterKey[0], WALLET_CRYPTO_KEY_SIZE);

    CMasterKey kMasterKey;

    kMasterKey.vchSalt.resize(WALLET_CRYPTO_SALT_SIZE);
    GetStrongRandBytes(&kMasterKey.vchSalt[0], WALLET_CRYPTO_SALT_SIZE);

    CCrypter crypter;
    int64_t nStartTime = GetTimeMillis();
    crypter.SetKeyFromPassphrase(strWalletPassphrase, kMasterKey.vchSalt, 25000, kMasterKey.nDerivationMethod);
    int64_t nElapsed = std::max<int64_t>(GetTimeMillis() - nStartTime, 1);
    kMasterKey.nDeriveIterations = static_cast<unsigned int>(std::min<double>(10000000.0, std::max<double>(25000.0, 2500000.0 / static_cast<double>(nElapsed))));

    nStartTime = GetTimeMillis();
    crypter.SetKeyFromPassphrase(strWalletPassphrase, kMasterKey.vchSalt, kMasterKey.nDeriveIterations, kMasterKey.nDerivationMethod);
    nElapsed = std::max<int64_t>(GetTimeMillis() - nStartTime, 1);
    kMasterKey.nDeriveIterations = static_cast<unsigned int>(std::min<double>(10000000.0, std::max<double>(25000.0, (kMasterKey.nDeriveIterations + kMasterKey.nDeriveIterations * 100.0 / static_cast<double>(nElapsed)) / 2.0)));

    LogPrintf("Encrypting Wallet with an nDeriveIterations of %i\n", kMasterKey.nDeriveIterations);

    if (!crypter.SetKeyFromPassphrase(strWalletPassphrase, kMasterKey.vchSalt, kMasterKey.nDeriveIterations, kMasterKey.nDerivationMethod))
        return false;
    if (!crypter.Encrypt(vMasterKey, kMasterKey.vchCryptedKey))
        return false;

    bool fOk = true;
    {
        LOCK(cs_wallet);
        mapMasterKeys[++nMasterKeyMaxID] = kMasterKey;
        if (fFileBacked) {
            assert(!pwalletdbEncryption);
            pwalletdbEncryption = new CWalletDB(strWalletFile);
            if (!pwalletdbEncryption->TxnBegin()) {
                delete pwalletdbEncryption;
                pwalletdbEncryption = NULL;
                return false;
            }
            pwalletdbEncryption->WriteMasterKey(nMasterKeyMaxID, kMasterKey);
        }

        if (!EncryptKeys(vMasterKey)) {
            if (fFileBacked) {
                pwalletdbEncryption->TxnAbort();
                delete pwalletdbEncryption;
                pwalletdbEncryption = NULL;
            }
            // We now probably have half of our keys encrypted in memory, and half not...
            // die and let the user reload their unencrypted wallet.
            assert(false);
        }

        for (auto& kv : mapBLSKeys) {
            if (!kv.second.IsValid()) {
                continue;
            }
            CKeyingMaterial vchPlaintext(kv.second.begin(), kv.second.begin() + 32);
            std::vector<unsigned char> vchCryptedSecret;
            const bool fEncOk = EncryptAuthenticatedSecret(vMasterKey, vchPlaintext, GetBLSKeyIV(kv.first), "cblskey", vchCryptedSecret);
            memory_cleanse(vchPlaintext.data(), vchPlaintext.size());
            if (!fEncOk ||
                (fFileBacked && !pwalletdbEncryption->WriteCryptedBLSKey(kv.first, vchCryptedSecret))) {
                if (fFileBacked) {
                    pwalletdbEncryption->TxnAbort();
                    delete pwalletdbEncryption;
                    pwalletdbEncryption = NULL;
                }
                assert(false);
            }
            mapCryptedBLSKeys[kv.first] = std::move(vchCryptedSecret);
            kv.second.Reset();
        }
        mapBLSKeys.clear();
        setLegacyUnencryptedBLSKeys.clear();

        for (const auto& kv : mapDescriptorExtKeys) {
            if (kv.second.empty()) continue;
            std::vector<unsigned char> raw = SerializeExtKeyList(kv.second);
            CKeyingMaterial vchPlaintext(raw.begin(), raw.end());
            memory_cleanse(raw.data(), raw.size());
            std::vector<unsigned char> vchCryptedSecret;
            const bool fEncOk = EncryptAuthenticatedSecret(vMasterKey, vchPlaintext, GetDescKeyIV(kv.first), "cdesckey", vchCryptedSecret);
            if (!fEncOk || (fFileBacked && !pwalletdbEncryption->WriteCryptedDescExtKey(kv.first, vchCryptedSecret))) {
                if (fFileBacked) {
                    pwalletdbEncryption->TxnAbort();
                    delete pwalletdbEncryption;
                    pwalletdbEncryption = NULL;
                }
                assert(false);
            }
            mapCryptedDescriptorExtKeys[kv.first] = std::move(vchCryptedSecret);
        }
        mapDescriptorExtKeys.clear();
        setLegacyUnencryptedDescExtKeys.clear();

        // Encryption was introduced in version 0.4.0
        SetMinVersion(FEATURE_WALLETCRYPT, pwalletdbEncryption, true);

        if (fFileBacked) {
            if (!pwalletdbEncryption->TxnCommit()) {
                delete pwalletdbEncryption;
                // We now have keys encrypted in memory, but not on disk...
                // die to avoid confusion and let the user reload their unencrypted wallet.
                assert(false);
            }

            delete pwalletdbEncryption;
            pwalletdbEncryption = NULL;
        }
        Lock();
        Unlock(strWalletPassphrase);
        // if we are using HD, replace the HD seed with a new one
        if (m_spk_man->IsHDEnabled()) {
            const bool useNewKeypool = !IsWalletFlagSet(WALLET_FLAG_DESCRIPTORS);
            if (!m_spk_man->SetupGeneration(useNewKeypool, true)) {
                fOk = false;
            }
            if (fOk && IsWalletFlagSet(WALLET_FLAG_DESCRIPTORS)) {
                if (!SetupDefaultDescriptors(!mapDescriptors.empty())) {
                    fOk = false;
                }
            }
        }
        if (fOk && IsSilentPaymentsEnabled()) {
            bool hasSilentOutputs = false;
            {
                LOCK(cs_KeyStore);
                for (const auto& kv : mapTaprootSpendInfo) {
                    if (kv.second.untweakedOutputKey) {
                        hasSilentOutputs = true;
                        break;
                    }
                }
            }
            if (!hasSilentOutputs) {
                m_sp_meta.SetNull();
                mapSPLabels.clear();
                mapSPLabels[0] = "change";
                std::string spErr;
                if (!InitSilentPaymentKeys(spErr)) {
                    LogPrintf("WARNING: EncryptWallet failed to re-derive BIP-352 Silent Payment keys after encryption: %s\n", spErr);
                }
            } else {
                LogPrintf("WARNING: EncryptWallet rotated wallet keys, but preserved existing BIP-352 Silent Payment metadata because received Silent Payment outputs exist.\n");
            }
        }
        Lock();
    }
    // Completely rewrite the wallet file outside cs_wallet (even if HD rotation failed)
    // so BerkeleyDB cannot retain unencrypted private keys in slack space.
    if (fFileBacked) {
        CDB::Rewrite(strWalletFile);
    }
    NotifyStatusChanged(this);

    return fOk;
}

int64_t CWallet::IncOrderPosNext(CWalletDB* pwalletdb)
{
    AssertLockHeld(cs_wallet); // nOrderPosNext
    int64_t nRet = nOrderPosNext++;
    if (pwalletdb) {
        pwalletdb->WriteOrderPosNext(nOrderPosNext);
    } else {
        CWalletDB(strWalletFile).WriteOrderPosNext(nOrderPosNext);
    }
    return nRet;
}

bool CWallet::IsKeyUsed(const CPubKey& vchPubKey) {
    if (vchPubKey.IsValid()) {
        CScript scriptPubKey = GetScriptForDestination(vchPubKey.GetID());
        CScript witnessPubKey;
        CScript p2shWitnessPubKey;
        if (vchPubKey.IsCompressed()) {
            witnessPubKey = GetScriptForDestination(WitnessV0KeyHash(vchPubKey.GetID()));
            p2shWitnessPubKey = GetScriptForDestination(CScriptID(witnessPubKey));
        }
        for (std::map<uint256, CWalletTx>::iterator it = mapWallet.begin();
             it != mapWallet.end() && vchPubKey.IsValid();
             ++it) {
            const CWalletTx& wtx = (*it).second;
            for (const CTxOut& txout : wtx.vout) {
                if (txout.scriptPubKey == scriptPubKey ||
                    (!witnessPubKey.empty() && (txout.scriptPubKey == witnessPubKey || txout.scriptPubKey == p2shWitnessPubKey)))
                    return true;
            }
        }
    }
    return false;
}

bool CWallet::GetLabelDestination(CTxDestination& dest, const std::string& label, bool bForceNew)
{
    CWalletDB walletdb(strWalletFile);
    CAccount account;
    walletdb.ReadAccount(label, account);

    if (!bForceNew) {
        // Check if the key is invalid or has been used
        bForceNew = !account.vchPubKey.IsValid() || IsKeyUsed(account.vchPubKey);
    }

    // Generate a new key
    if (bForceNew) {
        // double check for used keys. todo: research why we have sometimes used keys in the keypool..
        do {
            if (!GetKeyFromPool(account.vchPubKey))
                return false;
        } while (IsKeyUsed(account.vchPubKey));

        dest = account.vchPubKey.GetID();
        SetAddressBook(dest, label, AddressBook::AddressBookPurpose::RECEIVE);
        walletdb.WriteAccount(label, account);
    } else {
        dest = account.vchPubKey.GetID();
    }

    return true;
}

void CWallet::MarkDirty()
{
    {
        LOCK(cs_wallet);
        for (PAIRTYPE(const uint256, CWalletTx) & item : mapWallet)
            item.second.MarkDirty();
    }
}

bool CWallet::AddToWallet(const CWalletTx& wtxIn, bool fFlushOnClose)
{
    LOCK(cs_wallet);
    CWalletDB walletdb(strWalletFile, "r+", fFlushOnClose);
    uint256 hash = wtxIn.GetHash();

    // Inserts only if not already there, returns tx inserted or tx found
    std::pair<std::map<uint256, CWalletTx>::iterator, bool> ret = mapWallet.insert(std::make_pair(hash, wtxIn));
    CWalletTx& wtx = (*ret.first).second;
    wtx.BindWallet(this);
    bool fInsertedNew = ret.second;
    if (fInsertedNew) {
        wtx.nTimeReceived = GetAdjustedTime();
        wtx.nOrderPos = IncOrderPosNext(&walletdb);
        wtxOrdered.insert(std::make_pair(wtx.nOrderPos, TxPair(&wtx, (CAccountingEntry*)0)));
        wtx.UpdateTimeSmart();
        AddToSpends(hash);
    }

    bool fUpdated = false;
    if (!fInsertedNew) {
        // Merge
        if (!wtxIn.hashUnset() && wtxIn.hashBlock != wtx.hashBlock) {
            wtx.hashBlock = wtxIn.hashBlock;
            wtx.UpdateTimeSmart();
            fUpdated = true;
        }
        // If no longer abandoned, update
        if (wtxIn.hashBlock.IsNull() && wtx.isAbandoned()) {
            wtx.hashBlock = wtxIn.hashBlock;
            if (!fUpdated) wtx.UpdateTimeSmart();
            fUpdated = true;
        }
        if (wtxIn.nIndex != -1 && wtxIn.nIndex != wtx.nIndex) {
            wtx.nIndex = wtxIn.nIndex;
            fUpdated = true;
        }
        if (wtxIn.fFromMe && wtxIn.fFromMe != wtx.fFromMe) {
            wtx.fFromMe = wtxIn.fFromMe;
            fUpdated = true;
        }
    }

    //// debug print
    LogPrintf("AddToWallet %s  %s%s\n", wtxIn.GetHash().ToString(), (fInsertedNew ? "new" : ""), (fUpdated ? "update" : ""));

    // Write to disk
    if (fInsertedNew || fUpdated) {
        if (!walletdb.WriteTx(wtx))
            return false;
    }

    // Break debit/credit balance caches:
    wtx.MarkDirty();

    // Notify UI of new or updated transaction
    NotifyTransactionChanged(this, hash, fInsertedNew ? CT_NEW : CT_UPDATED);

    // notify an external script when a wallet transaction comes in or is updated
    std::string strCmd = GetArg("-walletnotify", "");

    if (!strCmd.empty()) {
        boost::replace_all(strCmd, "%s", wtxIn.GetHash().GetHex());
        boost::thread t(runCommand, strCmd); // thread runs free
    }
    return true;
}

bool CWallet::LoadToWallet(const CWalletTx& wtxIn)
{
    const uint256& hash = wtxIn.GetHash();
    mapWallet[hash] = wtxIn;
    CWalletTx& wtx = mapWallet[hash];
    wtx.BindWallet(this);
    wtx.UpdateTimeSmart();
    wtxOrdered.insert(std::make_pair(wtx.nOrderPos, TxPair(&wtx, (CAccountingEntry*)0)));
    AddToSpends(hash);
    if (!IsZeroCoinPoWTransaction(wtx)) {
        for (const CTxIn& txin : wtx.vin) {
            if (mapWallet.count(txin.prevout.hash)) {
                CWalletTx& prevtx = mapWallet[txin.prevout.hash];
                if (prevtx.nIndex == -1 && !prevtx.hashUnset()) {
                    MarkConflicted(prevtx.hashBlock, wtx.GetHash());
                }
            }
        }
    }
    return true;
}

/**
 * Add a transaction to the wallet, or update it.
 * pblock is optional, but should be provided if the transaction is known to be in a block.
 * If fUpdate is true, existing transactions will be updated.
 */
bool CWallet::AddToWalletIfInvolvingMe(const CTransaction& tx, const CBlockIndex* pIndex, int posInBlock, bool fUpdate, const std::vector<CTxOut>* pPrevouts)
{
    {
        AssertLockHeld(cs_wallet);

        if (posInBlock != -1 && !tx.IsCoinBase() && !IsZeroCoinPoWTransaction(tx)) {
            for (const CTxIn& txin : tx.vin) {
                std::pair<TxSpends::const_iterator, TxSpends::const_iterator> range = mapTxSpends.equal_range(txin.prevout);
                while (range.first != range.second) {
                    if (range.first->second != tx.GetHash()) {
                        LogPrintf("Transaction %s (in block %s) conflicts with wallet transaction %s (both spend %s:%i)\n", tx.GetHash().ToString(), pIndex->GetBlockHash().ToString(), range.first->second.ToString(), range.first->first.hash.ToString(), range.first->first.n);
                        MarkConflicted(pIndex->GetBlockHash(), range.first->second);
                    }
                    range.first++;
                }
            }
        }

        bool fExisted = mapWallet.count(tx.GetHash()) != 0;
        if (fExisted && !fUpdate) return false;
        const bool fSPDetected = ScanTransactionSilentPayments(tx, pPrevouts, pIndex, posInBlock);
        if (fExisted || IsMine(tx) || IsFromMe(tx)) {
            if (fSPDetected && fExisted) {
                mapWallet[tx.GetHash()].MarkDirty();
            }

            /* Check if any keys in the wallet keypool that were supposed to be unused
             * have appeared in a new transaction. If so, remove those keys from the keypool.
             * This can happen when restoring an old wallet backup that does not contain
             * the mostly recently created transactions from newer versions of the wallet.
             */

            // loop though all outputs
            for (const CTxOut& txout: tx.vout) {
                m_spk_man->MarkUnusedAddresses(txout.scriptPubKey);
            }

            CWalletTx wtx(this, tx);
            // Get merkle branch if transaction was found in a block
            if (posInBlock != -1)
                wtx.SetMerkleBranch(pIndex, posInBlock);

            return AddToWallet(wtx, false);
        }
    }
    return false;
}

bool CWallet::AbandonTransaction(const uint256& hashTx)
{
    LOCK2(cs_main, cs_wallet);

    CWalletDB walletdb(strWalletFile, "r+");

    std::set<uint256> todo;
    std::set<uint256> done;

    // Can't mark abandoned if confirmed or in mempool
    assert(mapWallet.count(hashTx));
    CWalletTx& origtx = mapWallet[hashTx];
    if (origtx.GetDepthInMainChain() > 0 || origtx.InMempool()) {
        return false;
    }

    todo.insert(hashTx);

    while (!todo.empty()) {
        uint256 now = *todo.begin();
        todo.erase(now);
        done.insert(now);
        assert(mapWallet.count(now));
        CWalletTx& wtx = mapWallet[now];
        int currentconfirm = wtx.GetDepthInMainChain();
        if (currentconfirm > 0) {
            // Cannot abandon a confirmed transaction (or its spends)
            continue;
        }
        // if (currentconfirm < 0) {Tx and spends are already conflicted, no need to abandon}
        if (currentconfirm == 0 && !wtx.isAbandoned()) {
            if (wtx.InMempool()) {
                continue;
            }
            wtx.nIndex = -1;
            wtx.setAbandoned();
            wtx.MarkDirty();
            walletdb.WriteTx(wtx);
            NotifyTransactionChanged(this, wtx.GetHash(), CT_UPDATED);
            // Iterate over all its outputs, and mark transactions in the wallet that spend them abandoned too
            TxSpends::const_iterator iter = mapTxSpends.lower_bound(COutPoint(now, 0));
            while (iter != mapTxSpends.end() && iter->first.hash == now) {
                if (!done.count(iter->second)) {
                    todo.insert(iter->second);
                }
                iter++;
            }
            // If a transaction changes 'conflicted' state, that changes the balance
            // available of the outputs it spends. So force those to be recomputed
            for (const CTxIn& txin: wtx.vin)
            {
                if (mapWallet.count(txin.prevout.hash))
                    mapWallet[txin.prevout.hash].MarkDirty();
            }
        }
    }

    return true;
}

void CWallet::MarkConflicted(const uint256& hashBlock, const uint256& hashTx)
{
    LOCK2(cs_main, cs_wallet);

    int conflictconfirms = 0;
    if (mapBlockIndex.count(hashBlock)) {
        CBlockIndex* pindex = mapBlockIndex[hashBlock];
        if (chainActive.Contains(pindex)) {
            conflictconfirms = -(chainActive.Height() - pindex->nHeight + 1);
        }
    }

    // If number of conflict confirms cannot be determined, this means
    // that the block is still unknown or not yet part of the main chain,
    // for example when loading the wallet during a reindex. Do nothing in that
    // case. Also do nothing during block verification / initial wallet loading
    // to avoid deadlocking BerkeleyDB while a cursor is open.
    if (fVerifyingBlocks || conflictconfirms >= 0)
        return;

    // Do not flush the wallet here for performance reasons
    CWalletDB walletdb(strWalletFile, "r+", false);

    std::set<uint256> todo;
    std::set<uint256> done;

    todo.insert(hashTx);

    while (!todo.empty()) {
        uint256 now = *todo.begin();
        todo.erase(now);
        done.insert(now);
        assert(mapWallet.count(now));
        CWalletTx& wtx = mapWallet[now];
        int currentconfirm = wtx.GetDepthInMainChain();
        if (conflictconfirms < currentconfirm) {
            // Block is 'more conflicted' than current confirm; update.
            // Mark transaction as conflicted with this block.
            wtx.nIndex = -1;
            wtx.hashBlock = hashBlock;
            wtx.MarkDirty();
            walletdb.WriteTx(wtx);
            // Iterate over all its outputs, and mark transactions in the wallet that spend them conflicted too
            TxSpends::const_iterator iter = mapTxSpends.lower_bound(COutPoint(now, 0));
            while (iter != mapTxSpends.end() && iter->first.hash == now) {
                 if (!done.count(iter->second)) {
                     todo.insert(iter->second);
                 }
                 iter++;
            }
            // If a transaction changes 'conflicted' state, that changes the balance
            // available of the outputs it spends. So force those to be recomputed
            for (const CTxIn& txin: wtx.vin)
            {
                if (mapWallet.count(txin.prevout.hash))
                    mapWallet[txin.prevout.hash].MarkDirty();
            }
        }
    }
}

void CWallet::SyncTransaction(const CTransaction& tx, const CBlockIndex *pindex, int posInBlock)
{
    LOCK(cs_wallet);
    if (!AddToWalletIfInvolvingMe(tx, pindex, posInBlock, true))
        return; // Not one of ours

    // If a transaction changes 'conflicted' state, that changes the balance
    // available of the outputs it spends. So force those to be
    // recomputed, also:
    for (const CTxIn& txin : tx.vin) {
        if (mapWallet.count(txin.prevout.hash))
            mapWallet[txin.prevout.hash].MarkDirty();
    }
}

void CWallet::EraseFromWallet(const uint256& hash)
{
    if (!fFileBacked)
        return;
    {
        LOCK(cs_wallet);
        if (mapWallet.erase(hash))
            CWalletDB(strWalletFile).EraseTx(hash);
        LogPrintf("%s: Erased wtx %s from wallet\n", __func__, hash.GetHex());
    }
    return;
}

isminetype CWallet::IsMine(const CTxIn& txin) const
{
    {
        LOCK(cs_wallet);
        std::map<uint256, CWalletTx>::const_iterator mi = mapWallet.find(txin.prevout.hash);
        if (mi != mapWallet.end()) {
            const CWalletTx& prev = (*mi).second;
            if (txin.prevout.n < prev.vout.size())
                return IsMine(prev.vout[txin.prevout.n]);
        }
    }
    return ISMINE_NO;
}

bool CWallet::IsUsed(const CTxDestination address) const
{
    LOCK(cs_wallet);
    CScript scriptPubKey = GetScriptForDestination(address);
    if (!::IsMine(*this, scriptPubKey)) {
        return false;
    }

    for (const auto& it : mapWallet) {
        const CWalletTx& wtx = it.second;
        if (wtx.IsCoinBase()) {
            continue;
        }
        for (const CTxOut& txout : wtx.vout) {
            if (txout.scriptPubKey == scriptPubKey)
                return true;
        }
    }
    return false;
}

CAmount CWallet::GetDebit(const CTxIn& txin, const isminefilter& filter) const
{
    {
        LOCK(cs_wallet);
        std::map<uint256, CWalletTx>::const_iterator mi = mapWallet.find(txin.prevout.hash);
        if (mi != mapWallet.end()) {
            const CWalletTx& prev = (*mi).second;
            if (txin.prevout.n < prev.vout.size())
                if (IsMine(prev.vout[txin.prevout.n]) & filter)
                    return prev.vout[txin.prevout.n].nValue;
        }
    }
    return 0;
}

bool CWallet::IsChange(const CTxOut& txout) const
{
    // TODO: fix handling of 'change' outputs. The assumption is that any
    // payment to a script that is ours, but is not in the address book
    // is change. That assumption is likely to break when we implement multisignature
    // wallets that return change back into a multi-signature-protected address;
    // a better way of identifying which outputs are 'the send' and which are
    // 'the change' will need to be implemented (maybe extend CWalletTx to remember
    // which output, if any, was change).
    if (::IsMine(*this, txout.scriptPubKey)) {
        CTxDestination address;
        if (!ExtractDestination(txout.scriptPubKey, address))
            return true;

        LOCK(cs_wallet);
        if (!mapAddressBook.count(address))
            return true;
    }
    return false;
}

int64_t CWalletTx::GetTxTime() const
{
    if (!hashBlock.IsNull()) {
        TRY_LOCK(cs_main, lockMain);
        if (lockMain) {
            BlockMap::const_iterator it = mapBlockIndex.find(hashBlock);
            if (it != mapBlockIndex.end() && it->second != nullptr) {
                return it->second->GetBlockTime();
            }
        }
    }
    int64_t n = nTimeSmart;
    return n ? n : nTimeReceived;
}

/**
 * Update smart timestamp for a transaction being added to the wallet.
 *
 * Logic:
 * - If the transaction is not yet part of a block, assign its timestamp to the current time.
 * - Else assign its timestamp to the block time
 */
void CWalletTx::UpdateTimeSmart()
{
    nTimeSmart = nTimeReceived;
    if (!hashBlock.IsNull()) {
        TRY_LOCK(cs_main, lockMain);
        if (lockMain) {
            BlockMap::const_iterator it = mapBlockIndex.find(hashBlock);
            if (it != mapBlockIndex.end() && it->second != nullptr) {
                nTimeSmart = it->second->GetBlockTime();
            } else {
                LogPrintf("%s : found %s in block %s not in index\n", __func__, GetHash().ToString(), hashBlock.ToString());
            }
        }
    }
}

CAmount CWalletTx::GetCachableAmount(AmountType type, const isminefilter& filter, bool recalculate) const
{
    auto& amount = m_amounts[type];
    if (recalculate || !amount.m_cached[filter]) {
        amount.Set(filter, type == DEBIT ? pwallet->GetDebit(*this, filter) : pwallet->GetCredit(*this, filter));
    }
    return amount.m_value[filter];
}

bool CWalletTx::IsAmountCached(AmountType type, const isminefilter& filter) const {
    return m_amounts[type].m_cached[filter];
}

//! filter decides which addresses will count towards the debit
CAmount CWalletTx::GetDebit(const isminefilter& filter) const
{
    if (vin.empty())
        return 0;

    CAmount debit = 0;
    if (filter & ISMINE_SPENDABLE) {
        debit += GetCachableAmount(DEBIT, ISMINE_SPENDABLE);
    }
    if (filter & ISMINE_WATCH_ONLY) {
        debit += GetCachableAmount(DEBIT, ISMINE_WATCH_ONLY);
    }
    return debit;
}

CAmount CWalletTx::GetCredit(const isminefilter& filter, bool recalculate) const
{
    CAmount credit = 0;
    if (filter & ISMINE_SPENDABLE) {
        // GetBalance can assume transactions in mapWallet won't change
        credit += GetCachableAmount(CREDIT, ISMINE_SPENDABLE, recalculate);
    }
    if (filter & ISMINE_WATCH_ONLY) {
        credit += GetCachableAmount(CREDIT, ISMINE_WATCH_ONLY, recalculate);
    }
    return credit;
}

CAmount CWalletTx::GetImmatureCredit(bool fUseCache, const isminefilter& filter) const
{
    LOCK(cs_main);
    if (IsInMainChainImmature()) {
        return GetCachableAmount(IMMATURE_CREDIT, filter, !fUseCache);
    }

    return 0;
}

CAmount CWalletTx::GetAvailableCredit(bool fUseCache, const isminefilter& filter) const
{
    if (!pwallet)
        return 0;

    // Avoid caching ismine for NO or ALL cases (could remove this check and simplify in the future).
    bool allow_cache = filter == ISMINE_SPENDABLE || filter == ISMINE_WATCH_ONLY;

    // Must wait until coinbase/coinstake is safely deep enough in the chain before valuing it
    if (GetBlocksToMaturity() > 0)
        return 0;

    if (fUseCache && allow_cache && m_amounts[AVAILABLE_CREDIT].m_cached[filter]) {
        return m_amounts[AVAILABLE_CREDIT].m_value[filter];
    }

    CAmount nCredit = 0;
    const uint256& hashTx = GetHash();
    int nDepth = GetDepthInMainChain();
    for (unsigned int i = 0; i < vout.size(); i++) {
        if (!pwallet->IsSpent(hashTx, i)) {
            if (pcoinsTip && nDepth > 0 && !pcoinsTip->HaveCoin(COutPoint(hashTx, i)))
                continue;
            const CTxOut &txout = vout[i];
            nCredit += pwallet->GetCredit(txout, filter);
            if (!Params().GetConsensus().MoneyRange(nCredit))
                throw std::runtime_error(std::string(__func__) + " : value out of range");
        }
    }

    if (allow_cache) {
        m_amounts[AVAILABLE_CREDIT].Set(filter, nCredit);
    }

    return nCredit;
}

// Return sum of locked coins
CAmount CWalletTx::GetLockedCredit() const
{
    if (pwallet == 0)
        return 0;

    // Must wait until coinbase/coinstake is safely deep enough in the chain before valuing it
    if (GetBlocksToMaturity() > 0)
        return 0;

    CAmount nCredit = 0;
    const uint256& hashTx = GetHash();
    int nDepth = -1;
    const CAmount collateralAmount = fMasterNode ? CMasternode::GetMasternodeNodeCollateral(chainActive.Height()) : 0;
    const int nChainHeight = chainActive.Height();
    const int64_t nMedianTimePast = chainActive.Tip() ? chainActive.Tip()->GetMedianTimePast() : GetAdjustedTime();
    const bool fAllowReg = !IsCoinBase() && !IsCoinStake();
    const bool fMatureForTimelock = !IsCoinBase() && !(IsCoinStake() && GetBlocksToMaturity() > 0);
    for (unsigned int i = 0; i < vout.size(); i++) {
        const CTxOut& txout = vout[i];

        const bool isCoinLocked = !pwallet->setLockedCoins.empty() && pwallet->IsLockedCoin(hashTx, i);
        const bool isMNCollateral = fMasterNode && (txout.nValue == collateralAmount);
        const bool isPossibleReg = fMatureForTimelock &&
            ((fAllowReg && txout.scriptPubKey.size() >= 60) ||
             (txout.scriptPubKey.size() >= 28 && txout.scriptPubKey.size() <= 35));
        if (!isCoinLocked && !isMNCollateral && !isPossibleReg) continue;

        // Skip spent coins
        if (pwallet->IsSpent(hashTx, i)) continue;
        if (nDepth == -1) nDepth = GetDepthInMainChain();
        if (pcoinsTip && nDepth > 0 && !pcoinsTip->HaveCoin(COutPoint(hashTx, i))) continue;

        // Add locked coins
        if (isCoinLocked) {
            nCredit += pwallet->GetCredit(txout, ISMINE_SPENDABLE_ALL);
        }

        // Add masternode collaterals which are handled like locked coins
        else if (isMNCollateral) {
            nCredit += pwallet->GetCredit(txout, ISMINE_SPENDABLE);
        }

        // Add timelocked miner registration and PoL collaterals
        else {
            if (IsActiveTimelockScriptForWallet(txout.scriptPubKey, nChainHeight, nMedianTimePast, fAllowReg)) {
                nCredit += pwallet->GetCredit(txout, ISMINE_SPENDABLE);
            }
        }

        if (!Params().GetConsensus().MoneyRange(nCredit))
            throw std::runtime_error("CWalletTx::GetLockedCredit() : value out of range");
    }

    return nCredit;
}

CAmount CWalletTx::GetImmatureWatchOnlyCredit(const bool& fUseCache) const
{
    LOCK(cs_main);
    if (IsInMainChainImmature()) {
        return GetCachableAmount(IMMATURE_CREDIT, ISMINE_WATCH_ONLY, !fUseCache);
    }

    return 0;
}

CAmount CWalletTx::GetAvailableWatchOnlyCredit(const bool& fUseCache) const
{
    return GetAvailableCredit(fUseCache, ISMINE_WATCH_ONLY);
}

void CWalletTx::GetAmounts(std::list<COutputEntry>& listReceived,
    std::list<COutputEntry>& listSent,
    CAmount& nFee,
    std::string& strSentAccount,
    const isminefilter& filter) const
{
    nFee = 0;
    listReceived.clear();
    listSent.clear();
    strSentAccount = strFromAccount;

    // Compute fee:
    CAmount nDebit = GetDebit(filter);
    if (nDebit > 0) // debit>0 means we signed/sent this transaction
    {
        CAmount nValueOut = GetValueOut();
        nFee = nDebit - nValueOut;
    }

    // Sent/received.
    for (unsigned int i = 0; i < vout.size(); ++i) {
        const CTxOut& txout = vout[i];
        isminetype fIsMine = pwallet->IsMine(txout);
        // Only need to handle txouts if AT LEAST one of these is true:
        //   1) they debit from us (sent)
        //   2) the output is to us (received)
        if (nDebit > 0) {
            // Don't report 'change' txouts
            if (pwallet->IsChange(txout))
                continue;
        } else if (!(fIsMine & filter))
            continue;

        // In either case, we need to get the destination address
        CTxDestination address;
        if (!ExtractDestination(txout.scriptPubKey, address)) {
            if (!IsCoinStake() && !IsCoinBase()) {
                LogPrintf("CWalletTx::GetAmounts: Unknown transaction type found, txid %s\n", this->GetHash().ToString());
            }
            address = CNoDestination();
        }

        COutputEntry output = {address, txout.nValue, (int)i};

        // If we are debited by the transaction, add the output as a "sent" entry
        if (nDebit > 0)
            listSent.push_back(output);

        // If we are receiving the output, add it as a "received" entry
        if (fIsMine & filter)
            listReceived.push_back(output);
    }
}

bool CWallet::Upgrade(std::string& error, const int& prevVersion)
{
    LOCK2(cs_wallet, cs_KeyStore);

    // Check if we need to upgrade to HD
    if (prevVersion < FEATURE_PRE_SPLIT_KEYPOOL) {
        if (!m_spk_man->Upgrade(prevVersion, error)) {
            return false;
        }
    }

    return true;
}

/**
 * Scan the block chain (starting in pindexStart) for transactions
 * from or to us. If fUpdate is true, found transactions that already
 * exist in the wallet will be updated.
 * @returns -1 if process was cancelled or the number of tx added to the wallet.
 */
int CWallet::ScanForWalletTransactions(CBlockIndex* pindexStart, bool fUpdate, bool fromStartup)
{
    int ret = 0;
    int64_t nNow = GetTime();

    const Consensus::Params& consensus = Params().GetConsensus();

    CBlockIndex* pindex = pindexStart;
    {
        LOCK2(cs_main, cs_wallet);

        // no need to read and scan block, if block was created before
        // our wallet birthday (as adjusted for block time variability)
        while (pindex && nTimeFirstKey && (pindex->GetBlockTime() < (nTimeFirstKey - 7200)) &&
                (pindex->nHeight < 1))
            pindex = chainActive.Next(pindex);

        ShowProgress(_("Rescanning..."), 0); // show rescan progress in GUI as dialog or on splashscreen, if -rescan on startup
        double dProgressStart = Checkpoints::GuessVerificationProgress(pindex, false);
        double dProgressTip = Checkpoints::GuessVerificationProgress(chainActive.Tip(), false);
        std::set<uint256> setAddedToWallet;
        bool fWarnedPruned = false;
        while (pindex) {
            if (pindex->nHeight % 100 == 0 && dProgressTip - dProgressStart > 0.0)
                ShowProgress(_("Rescanning..."), std::max(1, std::min(99, (int)((Checkpoints::GuessVerificationProgress(pindex, false) - dProgressStart) / (dProgressTip - dProgressStart) * 100))));

            if (fromStartup && ShutdownRequested()) {
                return -1;
            }

            if (!(pindex->nStatus & BLOCK_HAVE_DATA)) {
                if (!fWarnedPruned) {
                    LogPrintf("ScanForWalletTransactions: skipping pruned block(s) starting at height %d\n", pindex->nHeight);
                    fWarnedPruned = true;
                }
                pindex = chainActive.Next(pindex);
                continue;
            }

            CBlock block;
            if (ReadBlockFromDisk(block, pindex)) {
                CBlockUndo blockUndo;
                bool fHasUndo = false;
                if (IsSilentPaymentsEnabled() && !IsLocked() &&
                    pindex->pprev != nullptr && (pindex->nStatus & BLOCK_HAVE_UNDO) &&
                    !pindex->GetUndoPos().IsNull()) {
                    fHasUndo = UndoReadFromDisk(blockUndo, pindex->GetUndoPos(), pindex->pprev->GetBlockHash());
                }
                int posInBlock;
                for (posInBlock = 0; posInBlock < (int)block.vtx.size(); posInBlock++) {
                    std::vector<CTxOut> txPrevouts;
                    const std::vector<CTxOut>* pTxPrevouts = nullptr;
                    if (fHasUndo && posInBlock > 0 && static_cast<size_t>(posInBlock - 1) < blockUndo.vtxundo.size()) {
                        const CTxUndo& txUndo = blockUndo.vtxundo[posInBlock - 1];
                        if (txUndo.vprevout.size() == block.vtx[posInBlock].vin.size()) {
                            txPrevouts.reserve(txUndo.vprevout.size());
                            for (const Coin& c : txUndo.vprevout) {
                                txPrevouts.push_back(c.out);
                            }
                            pTxPrevouts = &txPrevouts;
                        }
                    }
                    if (AddToWalletIfInvolvingMe(block.vtx[posInBlock], pindex, posInBlock, fUpdate, pTxPrevouts))
                        ret++;
                }
            }

            pindex = chainActive.Next(pindex);
            if (pindex && GetTime() >= nNow + 60) {
                nNow = GetTime();
                LogPrintf("Still rescanning. At block %d. Progress=%f\n", pindex->nHeight, Checkpoints::GuessVerificationProgress(pindex));
            }
        }
        ShowProgress(_("Rescanning..."), 100); // hide progress dialog in GUI
    }
    return ret;
}

void CWallet::ReacceptWalletTransactions(bool fFirstLoad)
{
    LOCK2(cs_main, cs_wallet);

    // 1. First, match all unconfirmed, abandoned, or improperly indexed wallet transactions that are in blocks on the active chain
    CWalletDB walletdb(strWalletFile, "r+");
    std::map<uint256, CBlock> mapCachedBlocks;

    for (PAIRTYPE(const uint256, CWalletTx)& item: mapWallet) {
        CWalletTx& wtx = const_cast<CWalletTx&>(item.second);
        int nDepth = wtx.GetDepthInMainChain();
        if (!wtx.IsCoinBase() && !wtx.IsCoinStake() && (nDepth <= 0 || wtx.nIndex < 0 || wtx.isAbandoned())) {
            uint256 hashBlock;
            CTransaction tx;
            if (GetTransaction(wtx.GetHash(), tx, hashBlock, true) && !hashBlock.IsNull()) {
                BlockMap::iterator mi = mapBlockIndex.find(hashBlock);
                if (mi != mapBlockIndex.end() && chainActive.Contains(mi->second)) {
                    int pos = -1;
                    if (mapCachedBlocks.count(hashBlock) == 0) {
                        ReadBlockFromDisk(mapCachedBlocks[hashBlock], mi->second);
                    }
                    const CBlock& block = mapCachedBlocks[hashBlock];
                    for (int i = 0; i < (int)block.vtx.size(); i++) {
                        if (block.vtx[i].GetHash() == wtx.GetHash()) {
                            pos = i;
                            break;
                        }
                    }
                    if (pos != -1) {
                        wtx.SetMerkleBranch(mi->second, pos);
                        wtx.MarkDirty();
                        walletdb.WriteTx(wtx);
                        LogPrintf("ReacceptWalletTransactions: recovered tx %s in block %s (height %d, index %d)\n",
                                  wtx.GetHash().ToString(), hashBlock.ToString(), mi->second->nHeight, pos);
                    }
                }
            }
        }
    }

    // 2. Sort remaining pending wallet transactions based on their initial wallet insertion order
    std::multimap<int64_t, CWalletTx*> mapSorted;
    for (PAIRTYPE(const uint256, CWalletTx)& item: mapWallet) {
        CWalletTx& wtx = const_cast<CWalletTx&>(item.second);
        int nDepth = wtx.GetDepthInMainChain();
        if (!wtx.IsCoinBase() && !wtx.IsCoinStake() && nDepth == 0 && !wtx.isAbandoned()) {
            mapSorted.insert(std::make_pair(wtx.nOrderPos, &wtx));
        }
    }

    // Try to add remaining unconfirmed wallet transactions to memory pool
    static const COutPoint zeroCoinSentinel(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);
    auto shouldAbandonZeroCoinPoW = [](const CWalletTx& wtx) -> bool {
        if (wtx.vout.size() != 1) return true;
        std::vector<unsigned char> zNonce;
        uint256 zChallenge;
        CPubKey zPubKey;
        int64_t zLockTime = 0;
        CKeyID zPubKeyHash;
        if (!MatchPoWLockRegistration(wtx.vout[0].scriptPubKey, zNonce, zChallenge, zPubKey, zLockTime, zPubKeyHash) ||
            zPubKey.GetID() != zPubKeyHash) {
            return true;
        }
        const int nCurHeight = chainActive.Height();
        if (nCurHeight <= 0) return false;
        const int nNextHeight = nCurHeight + 1;
        const std::vector<CPubKey> activePool = GetAdamMinerPool(nCurHeight);
        for (const auto& k : activePool) {
            if (k == zPubKey) return true;
        }
        const int nMinZeroPeriod = GetZeroCoinRegPeriod(nNextHeight);
        if (zLockTime < nNextHeight + nMinZeroPeriod || zLockTime >= LOCKTIME_THRESHOLD || zLockTime > nNextHeight + 5760) {
            return true;
        }
        auto miChallenge = mapBlockIndex.find(zChallenge);
        if (miChallenge == mapBlockIndex.end() || !miChallenge->second) {
            return true;
        }
        const int nMaxChallengeAge = ADAM_ZEROCOIN_CHALLENGE_WINDOW_V2 - 2;
        CBlockIndex* pindexChallenge = miChallenge->second;
        if (pindexChallenge->nHeight < 0 || pindexChallenge->nHeight > nCurHeight ||
            !chainActive[pindexChallenge->nHeight] ||
            chainActive[pindexChallenge->nHeight]->GetBlockHash() != zChallenge ||
            pindexChallenge->nHeight < nNextHeight - nMaxChallengeAge || pindexChallenge->nHeight >= nNextHeight) {
            return true;
        }
        return false;
    };

    for (PAIRTYPE(const int64_t, CWalletTx*)& item: mapSorted)
    {
        CWalletTx& wtx = *(item.second);
        if (wtx.GetDepthInMainChain() > 0) continue;
        if (IsZeroCoinPoWTransaction(wtx)) {
            if (!IsInitialBlockDownload() && shouldAbandonZeroCoinPoW(wtx)) {
                AbandonTransaction(wtx.GetHash());
                continue;
            }
            CPubKey zPubKey;
            {
                std::vector<unsigned char> zNonce;
                uint256 zChallenge;
                int64_t zLockTime = 0;
                CKeyID zPubKeyHash;
                if (!wtx.vout.empty()) {
                    MatchPoWLockRegistration(wtx.vout[0].scriptPubKey, zNonce, zChallenge, zPubKey, zLockTime, zPubKeyHash);
                }
            }
            LOCK(mempool.cs);
            if (!mempool.exists(wtx.GetHash()) &&
                ((zPubKey.IsValid() && mempool.mapZeroCoinRegByPubKey.count(zPubKey) > 0) ||
                 mempool.mapZeroCoinRegByPubKey.size() >= CTxMemPool::MAX_MEMPOOL_ZEROCOIN_REGS)) {
                continue;
            }
            wtx.AcceptToMemoryPool(false);
            continue;
        }
        LOCK(mempool.cs);
        bool fSuccess = wtx.AcceptToMemoryPool(false);
        if (!fSuccess && fFirstLoad && !IsInitialBlockDownload() && wtx.hashUnset() && GetTime() - wtx.GetTxTime() > 12*60*60) {
            AbandonTransaction(wtx.GetHash());
        }
    }
}

bool CWalletTx::InMempool() const
{
    LOCK(mempool.cs);
    if (mempool.exists(GetHash())) {
        return true;
    }
    return false;
}

void CWalletTx::RelayWalletTransaction(CConnman* connman)
{
    LOCK(cs_main);
    if (!IsCoinBase() && !IsCoinStake()) {
        if (GetDepthInMainChain() == 0 && !isAbandoned()) {
            if (IsZeroCoinPoWTransaction(*this) && !InMempool()) {
                return;
            }
            uint256 hash = GetHash();
            uint256 wtxid = GetWitnessHash();
            LogPrintf("Relaying wtx %s\n", hash.ToString());

            if (connman) {
                connman->ForEachNode([&hash, &wtxid](CNode* pnode) {
                  pnode->PushTxInventory(hash, wtxid);
                });
            }
        }
    }
}

std::set<uint256> CWalletTx::GetConflicts() const
{
    std::set<uint256> result;
    if (pwallet != NULL) {
        uint256 myHash = GetHash();
        result = pwallet->GetConflicts(myHash);
        result.erase(myHash);
    }
    return result;
}

bool CWallet::Verify()
{
    std::string walletDirErr;
    fs::path walletDir = WalletManager::GetWalletDir(&walletDirErr);
    if (walletDir.empty()) {
        return UIError(walletDirErr);
    }

    std::vector<std::string> vWalletFiles = mapMultiArgs.count("-wallet")
        ? mapMultiArgs["-wallet"]
        : std::vector<std::string>{DEFAULT_WALLET_DAT};
    if (vWalletFiles.empty()) {
        vWalletFiles.push_back(DEFAULT_WALLET_DAT);
    }

    std::set<fs::path> seenPaths;
    std::set<std::string> seenNames;
    for (const std::string& rawWalletArg : vWalletFiles) {
        std::string valErr;
        if (!WalletManager::ValidateWalletName(rawWalletArg, valErr)) {
            return UIError(strprintf(_("Invalid wallet name '%s': %s"), rawWalletArg, valErr));
        }
        if (!seenNames.insert(rawWalletArg).second) {
            return UIError(strprintf(_("Duplicate -wallet option '%s' specified"), rawWalletArg));
        }

        fs::path absPath;
        std::string dbKey;
        std::string loadErr;
        if (WalletManager::ResolveWalletPathForLoad(rawWalletArg, absPath, dbKey, loadErr)) {
            if (!seenPaths.insert(absPath).second) {
                return UIError(strprintf(_("Duplicate wallet file '%s' specified"), absPath.string()));
            }
            LogPrintf("Using wallet %s\n", dbKey);
            uiInterface.InitMessage(_("Verifying wallet..."));

            const WalletDBFormat fmt = DetectWalletDBFormat(absPath);
            if (fmt == WalletDBFormat::SQLITE) {
                std::string sqlErr;
                if (!g_sqlitedb.Verify(dbKey, sqlErr)) {
                    return UIError(strprintf(_("SQLite wallet %s failed verification: %s"), dbKey, sqlErr));
                }
                continue;
            }
            if (fmt == WalletDBFormat::UNKNOWN && fs::file_size(absPath) > 0) {
                return UIError(strprintf(_("Wallet file %s has unrecognized or corrupt database format"), dbKey));
            }
        } else {
            fs::path newPath = (rawWalletArg.empty() ? (walletDir / DEFAULT_WALLET_DAT) : (walletDir / rawWalletArg)).lexically_normal();
            if (WalletManager::HasSymlinkInSubpath(newPath, walletDir, loadErr)) {
                return UIError(loadErr);
            }
            if (!seenPaths.insert(newPath).second) {
                return UIError(strprintf(_("Duplicate wallet file '%s' specified"), newPath.string()));
            }
            absPath = newPath;
            dbKey = rawWalletArg;
            LogPrintf("Using wallet %s\n", rawWalletArg);
            uiInterface.InitMessage(_("Verifying wallet..."));
            if (!GetBoolArg("-legacywallet", false)) {
                continue;
            }
        }

        if (!bitdb.Open(GetDataDir())) {
            fs::path pathDatabase = GetDataDir() / "database";
            fs::path pathDatabaseBak = GetDataDir() / strprintf("database.%d.bak", GetTime());
            try {
                fs::rename(pathDatabase, pathDatabaseBak);
                LogPrintf("Moved old %s to %s. Retrying.\n", pathDatabase.string(), pathDatabaseBak.string());
            } catch (const fs::filesystem_error&) {
            }

            if (!bitdb.Open(GetDataDir())) {
                return UIError(strprintf(_("Error initializing wallet database environment %s!"), GetDataDir().string()));
            }
        }

        if (GetBoolArg("-salvagewallet", false)) {
            if (!CWalletDB::Recover(bitdb, dbKey, true))
                return false;
        }

        if (fs::exists(absPath)) {
            CDBEnv::VerifyResult r = bitdb.Verify(dbKey, CWalletDB::Recover);
            if (r == CDBEnv::RECOVER_OK) {
                UIWarning(strprintf(_("Warning: wallet file corrupt, data salvaged!"
                                         " Original %s saved as %s in %s; if"
                                         " your balance or transactions are incorrect you should"
                                         " restore from a backup."),
                        dbKey, "wallet.{timestamp}.bak", GetDataDir().string()));
            }
            if (r == CDBEnv::RECOVER_FAIL)
                return UIError(strprintf(_("%s corrupt, salvage failed"), dbKey));
        }
    }

    return true;
}

int CWallet::SweepExpiredCoinLockRegistrations(int nNextHeight)
{
    LOCK2(cs_main, cs_wallet);
    int nCoinLockPeriod = 2880;
    if ((Params().NetworkID() == CBaseChainParams::TESTNET || Params().NetworkID() == CBaseChainParams::REGTEST) &&
        IsModelDActive(nNextHeight)) {
        nCoinLockPeriod = 100;
    }

    std::vector<uint256> vAbandon;
    for (const auto& item : mapWallet) {
        const CWalletTx& wtx = item.second;
        if (IsZeroCoinPoWTransaction(wtx) || wtx.IsCoinBase() || wtx.IsCoinStake() ||
            wtx.GetDepthInMainChain() != 0 || wtx.isAbandoned() || wtx.InMempool() ||
            !wtx.IsFromMe(ISMINE_SPENDABLE)) {
            continue;
        }

        bool hasExpiredCoinLock = false;
        bool allOutputsMine = !wtx.vout.empty();
        for (const CTxOut& txout : wtx.vout) {
            if (!(IsMine(txout) & ISMINE_SPENDABLE)) {
                allOutputsMine = false;
                break;
            }
            CPubKey regPubKey;
            int64_t nRegLockTime = 0;
            CKeyID regKeyId;
            if (MatchCoinLockRegistration(txout.scriptPubKey, regPubKey, nRegLockTime, regKeyId) &&
                nRegLockTime < LOCKTIME_THRESHOLD &&
                nRegLockTime < nNextHeight + nCoinLockPeriod) {
                hasExpiredCoinLock = true;
            }
        }

        if (hasExpiredCoinLock && allOutputsMine) {
            vAbandon.push_back(wtx.GetHash());
        }
    }

    for (const uint256& txid : vAbandon) {
        LogPrintf("SweepExpiredCoinLockRegistrations: Abandoning expired unconfirmed self-send Coin-Lock registration %s (nextHeight=%d, minPeriod=%d)\n",
                  txid.ToString(), nNextHeight, nCoinLockPeriod);
        AbandonTransaction(txid);
    }
    return static_cast<int>(vAbandon.size());
}

void CWallet::ResendWalletTransactions(CConnman* connman)
{
    if (!IsInitialBlockDownload()) {
        TRY_LOCK(cs_main, lockMain);
        if (lockMain && chainActive.Tip()) {
            TRY_LOCK(cs_wallet, lockWallet);
            if (lockWallet) {
                static uint256 hashLastZeroCoinSweep;
                const uint256 tipHash = chainActive.Tip()->GetBlockHash();
                if (tipHash != hashLastZeroCoinSweep) {
                    hashLastZeroCoinSweep = tipHash;
                    static const COutPoint zeroCoinSentinel(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);
                    const int nCurHeight = chainActive.Height();
                    const int nNextHeight = nCurHeight + 1;
                    const int nMinZeroPeriod = GetZeroCoinRegPeriod(nNextHeight);
                    const int nMaxChallengeAge = ADAM_ZEROCOIN_CHALLENGE_WINDOW_V2 - 2;
                    std::vector<uint256> vAbandon;
                    std::vector<std::pair<CWalletTx*, CPubKey>> vReaccept;
                    for (auto& item : mapWallet) {
                        CWalletTx& wtx = item.second;
                        if (!IsZeroCoinPoWTransaction(wtx) || wtx.GetDepthInMainChain() != 0 || wtx.isAbandoned() || wtx.InMempool()) {
                            continue;
                        }
                        std::vector<unsigned char> zNonce;
                        uint256 zChallenge;
                        CPubKey zPubKey;
                        int64_t zLockTime = 0;
                        CKeyID zPubKeyHash;
                        bool fValid = (wtx.vout.size() == 1 &&
                            MatchPoWLockRegistration(wtx.vout[0].scriptPubKey, zNonce, zChallenge, zPubKey, zLockTime, zPubKeyHash) &&
                            zPubKey.IsCompressed() &&
                            zPubKey.GetID() == zPubKeyHash &&
                            zLockTime >= nNextHeight + nMinZeroPeriod &&
                            zLockTime < LOCKTIME_THRESHOLD &&
                            zLockTime <= nNextHeight + 5760);
                        if (fValid) {
                            auto miChallenge = mapBlockIndex.find(zChallenge);
                            if (miChallenge == mapBlockIndex.end() || !miChallenge->second ||
                                miChallenge->second->nHeight < nNextHeight - nMaxChallengeAge ||
                                miChallenge->second->nHeight >= nNextHeight ||
                                !chainActive.Contains(miChallenge->second)) {
                                fValid = false;
                            }
                        }
                        if (fValid) {
                            const std::vector<CPubKey> activePool = GetAdamMinerPool(nCurHeight);
                            for (const auto& k : activePool) {
                                if (k == zPubKey) {
                                    fValid = false;
                                    break;
                                }
                            }
                        }
                        if (!fValid) {
                            vAbandon.push_back(wtx.GetHash());
                        } else {
                            vReaccept.emplace_back(&wtx, zPubKey);
                        }
                    }
                    for (const uint256& txid : vAbandon) {
                        LogPrintf("ResendWalletTransactions: Abandoning expired or superseded Zero-Coin PoW registration %s\n", txid.ToString());
                        AbandonTransaction(txid);
                    }
                    for (const auto& entry : vReaccept) {
                        CWalletTx* pwtx = entry.first;
                        const CPubKey& zPubKey = entry.second;
                        bool fAccepted = false;
                        {
                            LOCK(mempool.cs);
                            if (mempool.mapZeroCoinRegByPubKey.count(zPubKey) == 0 &&
                                mempool.mapZeroCoinRegByPubKey.size() < CTxMemPool::MAX_MEMPOOL_ZEROCOIN_REGS) {
                                fAccepted = pwtx->AcceptToMemoryPool(false);
                            }
                        }
                        if (fAccepted) {
                            LogPrintf("ResendWalletTransactions: Re-accepted evicted Zero-Coin PoW registration %s into mempool\n", pwtx->GetHash().ToString());
                            pwtx->RelayWalletTransaction(connman);
                        }
                    }
                    SweepExpiredCoinLockRegistrations(nNextHeight);
                }
            }
        }
    }

    // Do this infrequently and randomly to avoid giving away
    // that these are our transactions.
    if (GetTime() < nNextResend)
        return;
    bool fFirst = (nNextResend == 0);
    nNextResend = GetTime() + GetRand(30 * 60);
    if (fFirst)
        return;

    // Only do it if there's been a new block since last time
    if (nTimeBestReceived < nLastResend)
        return;
    nLastResend = GetTime();

    // Rebroadcast any of our txes that aren't in a block yet
    LogPrintf("ResendWalletTransactions()\n");
    {
        LOCK(cs_wallet);
        // Sort them in chronological order
        std::multimap<unsigned int, CWalletTx*> mapSorted;
        for (PAIRTYPE(const uint256, CWalletTx) & item : mapWallet) {
            CWalletTx& wtx = item.second;
            // Don't rebroadcast until it's had plenty of time that
            // it should have gotten in already by now.
            if (nTimeBestReceived - (int64_t)wtx.nTimeReceived > 5 * 60)
                mapSorted.insert(std::make_pair(wtx.nTimeReceived, &wtx));
        }
        for (PAIRTYPE(const unsigned int, CWalletTx*) & item : mapSorted) {
            CWalletTx& wtx = *item.second;
            wtx.RelayWalletTransaction(connman);
        }
    }
}

/** @} */ // end of mapWallet


/** @defgroup Actions
 *
 * @{
 */

CAmount CWallet::loopTxsBalance(std::function<void(const uint256&, const CWalletTx&, CAmount&)> method) const
{
    CAmount nTotal = 0;
    {
        LOCK2(cs_main, cs_wallet);
        for (const auto& it : mapWallet) {
            method(it.first, it.second, nTotal);
        }
    }
    return nTotal;
}

CAmount CWallet::GetAvailableBalance() const
{
    isminefilter filter = ISMINE_SPENDABLE;
    return GetAvailableBalance(filter, true, 0);
}

CAmount CWallet::GetAvailableBalance(isminefilter& filter, bool useCache, int minDepth) const
{
    return loopTxsBalance([filter, useCache, minDepth](const uint256& id, const CWalletTx& pcoin, CAmount& nTotal){
        bool fConflicted;
        int depth;
        if (pcoin.IsTrusted(depth, fConflicted) && depth >= minDepth) {
            nTotal += pcoin.GetAvailableCredit(useCache, filter);
        }
    });
}

CAmount CWallet::GetStakingBalance() const
{
    LOCK2(cs_main, cs_wallet);
    const int nChainHeight = chainActive.Height();
    const int nMinStakeDepth = Params().GetConsensus().NetworkUpgradeActive(std::max(0, nChainHeight + 1), Consensus::UPGRADE_MODELD) ?
            Params().GetConsensus().nStakeMinDepthV2 : Params().GetConsensus().nStakeMinDepth;
    const CAmount collateralAmount = fMasterNode ? CMasternode::GetMasternodeNodeCollateral(nChainHeight) : 0;
    const CScript devFundScript = GetScriptForDestination(DecodeDestination(Params().DeveloperFundAddress()));
    std::set<COutPoint> setMNOutpoints;
    for (const auto& kv : mapMasternodeMeta) {
        setMNOutpoints.insert(kv.first);
    }
    if (deterministicMNManager) {
        const dip3::CDeterministicMNList dip3List = deterministicMNManager->GetListAtChainTip();
        for (const auto& kv : dip3List.mapMNs) {
            setMNOutpoints.insert(kv.second.collateralOutpoint);
        }
    }
    return std::max(CAmount(0), loopTxsBalance(
            [this, nChainHeight, nMinStakeDepth, collateralAmount, &devFundScript, &setMNOutpoints](const uint256& id, const CWalletTx& pcoin, CAmount& nTotal) {
        bool fConflicted = false;
        int depth = 0;
        if (!pcoin.IsTrusted(depth, fConflicted) || depth < nMinStakeDepth || pcoin.GetBlocksToMaturity() > 0)
            return;
        const uint256& hashTx = pcoin.GetHash();
        for (unsigned int i = 0; i < pcoin.vout.size(); ++i) {
            if (IsSpent(hashTx, i))
                continue;
            if (pcoinsTip && depth > 0 && !pcoinsTip->HaveCoin(COutPoint(hashTx, i)))
                continue;
            const CTxOut& txout = pcoin.vout[i];
            if (!(IsMine(txout) & ISMINE_SPENDABLE))
                continue;
            if (!devFundScript.empty() && txout.scriptPubKey == devFundScript)
                continue;
            txnouttype whichType;
            std::vector<std::vector<unsigned char>> vSolutions;
            if (!Solver(txout.scriptPubKey, whichType, vSolutions))
                continue;
            if (whichType != TX_PUBKEY && whichType != TX_PUBKEYHASH && whichType != TX_CLTV_TIMELOCK)
                continue;
            if (whichType == TX_CLTV_TIMELOCK) {
                int64_t polLockTime = 0;
                CKeyID polPubkeyHash;
                if (!MatchPoLTimelockScript(txout.scriptPubKey, polLockTime, polPubkeyHash) ||
                    polLockTime <= 0 || polLockTime >= LOCKTIME_THRESHOLD || polLockTime <= nChainHeight + 1) {
                    continue;
                }
            }
            const COutPoint outpoint(hashTx, i);
            if (!setLockedCoins.empty() && IsLockedCoin(hashTx, i))
                continue;
            if (!setMNOutpoints.empty() && setMNOutpoints.count(outpoint))
                continue;
            if (fMasterNode && txout.nValue == collateralAmount)
                continue;
            if (txout.scriptPubKey.size() >= 60) {
                CPubKey pubkey;
                int64_t lockTime = 0;
                CKeyID pubkeyHash;
                std::vector<unsigned char> nonce;
                uint256 challenge;
                if (MatchCoinLockRegistration(txout.scriptPubKey, pubkey, lockTime, pubkeyHash) ||
                    MatchPoWLockRegistration(txout.scriptPubKey, nonce, challenge, pubkey, lockTime, pubkeyHash)) {
                    const bool isLocked = (lockTime < LOCKTIME_THRESHOLD) ?
                        (nChainHeight < lockTime) :
                        ((chainActive.Tip() ? chainActive.Tip()->GetMedianTimePast() : GetAdjustedTime()) < lockTime);
                    if (isLocked)
                        continue;
                }
            }
            nTotal += txout.nValue;
            if (!Params().GetConsensus().MoneyRange(nTotal))
                throw std::runtime_error(std::string(__func__) + " : value out of range");
        }
    }));
}

CAmount CWallet::GetLockedCoins() const
{
    if (fLiteMode) return 0;

    LOCK2(cs_main, cs_wallet);
    CAmount nTotal = 0;
    std::set<COutPoint> countedOutpoints;

    for (const COutPoint& outpoint : setLockedCoins) {
        if (IsSpent(outpoint.hash, outpoint.n)) continue;
        if (pcoinsTip && !pcoinsTip->HaveCoin(outpoint)) continue;

        auto it = mapWallet.find(outpoint.hash);
        if (it != mapWallet.end()) {
            const CWalletTx& wtx = it->second;
            if (!wtx.IsTrusted() || wtx.GetBlocksToMaturity() > 0) continue;
            if (outpoint.n < wtx.vout.size()) {
                nTotal += GetCredit(wtx.vout[outpoint.n], ISMINE_SPENDABLE_ALL);
                countedOutpoints.insert(outpoint);
            }
        } else if (pcoinsTip && pcoinsTip->HaveCoin(outpoint)) {
            Coin coin;
            if (pcoinsTip->GetCoin(outpoint, coin)) {
                if ((coin.IsCoinBase() || coin.IsCoinStake()) &&
                    (chainActive.Height() - static_cast<int>(coin.nHeight) + 1) <= Params().GetConsensus().nCoinbaseMaturity) {
                    continue;
                }
                nTotal += GetCredit(coin.out, ISMINE_SPENDABLE_ALL);
                countedOutpoints.insert(outpoint);
            }
        }
    }

    if (fMasterNode) {
        const CAmount collateralAmount = CMasternode::GetMasternodeNodeCollateral(chainActive.Height());
        for (const auto& item : mapWallet) {
            const CWalletTx& wtx = item.second;
            if (wtx.IsCoinBase() || wtx.IsCoinStake()) continue;
            bool hasCandidate = false;
            for (const CTxOut& txout : wtx.vout) {
                if (txout.nValue == collateralAmount) {
                    hasCandidate = true;
                    break;
                }
            }
            if (!hasCandidate) continue;
            if (!wtx.IsTrusted() || wtx.GetDepthInMainChain() == 0) continue;
            for (unsigned int i = 0; i < wtx.vout.size(); ++i) {
                if (wtx.vout[i].nValue != collateralAmount) continue;
                COutPoint outpoint(wtx.GetHash(), i);
                if (countedOutpoints.count(outpoint)) continue;
                if (!IsSpent(outpoint.hash, outpoint.n)) {
                    if (pcoinsTip && !pcoinsTip->HaveCoin(outpoint)) continue;
                    nTotal += GetCredit(wtx.vout[i], ISMINE_SPENDABLE);
                    countedOutpoints.insert(outpoint);
                }
            }
        }
    }

    const int nChainHeight = chainActive.Height();
    const int64_t nMedianTimePast = chainActive.Tip() ? chainActive.Tip()->GetMedianTimePast() : GetAdjustedTime();
    for (const auto& item : mapWallet) {
        const CWalletTx& wtx = item.second;
        if (wtx.IsCoinBase()) continue;
        const bool fAllowReg = !wtx.IsCoinStake();
        if (!fAllowReg && wtx.GetBlocksToMaturity() > 0) continue;

        bool hasCandidate = false;
        for (const CTxOut& txout : wtx.vout) {
            const bool fCandidateScript = (fAllowReg && txout.scriptPubKey.size() >= 60) ||
                                          (txout.scriptPubKey.size() >= 28 && txout.scriptPubKey.size() <= 35);
            if (fCandidateScript && txout.nValue > 0) {
                hasCandidate = true;
                break;
            }
        }
        if (!hasCandidate) continue;
        if (!wtx.IsTrusted() || wtx.GetDepthInMainChain() == 0) continue;
        for (unsigned int i = 0; i < wtx.vout.size(); ++i) {
            if (wtx.vout[i].nValue <= 0) continue;
            const bool fCandidateScript = (fAllowReg && wtx.vout[i].scriptPubKey.size() >= 60) ||
                                          (wtx.vout[i].scriptPubKey.size() >= 28 && wtx.vout[i].scriptPubKey.size() <= 35);
            if (!fCandidateScript) continue;
            COutPoint outpoint(wtx.GetHash(), i);
            if (countedOutpoints.count(outpoint)) continue;
            if (IsSpent(outpoint.hash, outpoint.n)) continue;
            if (pcoinsTip && !pcoinsTip->HaveCoin(outpoint)) continue;

            if (IsActiveTimelockScriptForWallet(wtx.vout[i].scriptPubKey, nChainHeight, nMedianTimePast, fAllowReg)) {
                nTotal += GetCredit(wtx.vout[i], ISMINE_SPENDABLE);
                countedOutpoints.insert(outpoint);
            }
        }
    }

    return nTotal;
}

CAmount CWallet::GetUnconfirmedBalance() const
{
    return loopTxsBalance([](const uint256& id, const CWalletTx& pcoin, CAmount& nTotal) {
            if (!pcoin.IsTrusted() && pcoin.GetDepthInMainChain() == 0 && pcoin.InMempool())
                nTotal += pcoin.GetAvailableCredit();
    });
}

CAmount CWallet::GetImmatureBalance() const
{
    return loopTxsBalance([](const uint256& id, const CWalletTx& pcoin, CAmount& nTotal) {
            if ((pcoin.IsCoinBase() || pcoin.IsCoinStake()) && pcoin.GetBlocksToMaturity() > 0)
                nTotal += pcoin.GetImmatureCredit(true);
    });
}

CAmount CWallet::GetWatchOnlyBalance() const
{
    return loopTxsBalance([](const uint256& id, const CWalletTx& pcoin, CAmount& nTotal) {
            if (pcoin.IsTrusted())
                nTotal += pcoin.GetAvailableWatchOnlyCredit();
    });
}

CAmount CWallet::GetUnconfirmedWatchOnlyBalance() const
{
    return loopTxsBalance([](const uint256& id, const CWalletTx& pcoin, CAmount& nTotal) {
            if (!pcoin.IsTrusted() && pcoin.GetDepthInMainChain() == 0 && pcoin.InMempool())
                nTotal += pcoin.GetAvailableWatchOnlyCredit();
    });
}

CAmount CWallet::GetImmatureWatchOnlyBalance() const
{
    return loopTxsBalance([](const uint256& id, const CWalletTx& pcoin, CAmount& nTotal) {
            nTotal += pcoin.GetImmatureWatchOnlyCredit();
    });
}

// Calculate total balance in a different way from GetBalance. The biggest
// difference is that GetBalance sums up all unspent TxOuts paying to the
// wallet, while this sums up both spent and unspent TxOuts paying to the
// wallet, and then subtracts the values of TxIns spending from the wallet. This
// also has fewer restrictions on which unconfirmed transactions are considered
// trusted.
CAmount CWallet::GetLegacyBalance(const isminefilter& filter, int minDepth, const std::string* account) const
{
    LOCK2(cs_main, cs_wallet);

    CAmount balance = 0;
    for (const auto& entry : mapWallet) {
        const CWalletTx& wtx = entry.second;
        bool fConflicted;
        const int depth = wtx.GetDepthAndMempool(fConflicted);
        if (!IsFinalTx(wtx) || wtx.GetBlocksToMaturity() > 0 || depth < 0 || fConflicted) {
            continue;
        }

        // Loop through tx outputs and add incoming payments. For outgoing txs,
        // treat change outputs specially, as part of the amount debited.
        CAmount debit = wtx.GetDebit(filter);
        const bool outgoing = debit > 0;
        for (const CTxOut& out : wtx.vout) {
            if (outgoing && IsChange(out)) {
                debit -= out.nValue;
            } else if (IsMine(out) & filter && depth >= minDepth && (!account || *account == GetAccountName(out.scriptPubKey))) {
                balance += out.nValue;
            }
        }

        // For outgoing txs, subtract amount debited.
        if (outgoing && (!account || *account == wtx.strFromAccount)) {
            balance -= debit;
        }
    }

    if (account) {
        balance += CWalletDB(strWalletFile).GetAccountCreditDebit(*account);
    }

    return balance;
}

/**
 * Test if the transaction is spendable.
 */
bool CheckTXAvailability(const CWalletTx* pcoin, bool fOnlyConfirmed, int& nDepth)
{
    if (!CheckFinalTx(*pcoin)) return false;
    bool fConflicted = false;
    if (fOnlyConfirmed) {
        if (!pcoin->IsTrusted(nDepth, fConflicted)) return false;
    } else {
        nDepth = pcoin->GetDepthAndMempool(fConflicted, false);
        if (nDepth < 0 || fConflicted) return false;
    }
    if ((pcoin->IsCoinBase() || pcoin->IsCoinStake()) && pcoin->GetBlocksToMaturity() > 0) return false;

    // We should not consider coins which aren't at least in our mempool
    // It's possible for these to be conflicted via ancestors which we may never be able to detect
    if (nDepth == 0 && !pcoin->InMempool()) return false;

    return true;
}

bool CWallet::GetMasternodeVinAndKeys(CTxIn& txinRet, CPubKey& pubKeyRet, CKey& keyRet, std::string strTxHash, std::string strOutputIndex, std::string& strError)
{
    // wait for reindex and/or import to finish
    if (fImporting || fReindex) return false;

    if (strTxHash.empty() || strOutputIndex.empty()) {
        strError = "Invalid masternode collateral hash or output index";
        return error("%s: %s", __func__, strError);
    }

    int nOutputIndex;
    try {
        nOutputIndex = std::stoi(strOutputIndex.c_str());
    } catch (const std::exception& e) {
        strError = "Invalid masternode output index";
        return error("%s: %s on strOutputIndex", __func__, e.what());
    }

    // Find specific vin
    uint256 txHash = uint256S(strTxHash);
    std::map<uint256, CWalletTx>::const_iterator mi = mapWallet.find(txHash);
    if (mi == mapWallet.end()) {
        strError = "collateral tx not found in the wallet";
        return error("%s: %s", __func__, strError);
    }

    const CWalletTx& wtx = mi->second;

    // Verify index limits
    if (nOutputIndex < 0 || nOutputIndex >= (int) wtx.vout.size()) {
        strError = "Invalid masternode output index";
        return error("%s: output index %d not found in %s", __func__, nOutputIndex, strTxHash);
    }

    CTxOut txOut = wtx.vout[nOutputIndex];

    // Masternode collateral value
    if (txOut.nValue != CMasternode::GetMasternodeNodeCollateral(chainActive.Height())) {
        strError = "Invalid collateral tx value";
        return error("%s: tx %s, index %d not a masternode collateral", __func__, strTxHash, nOutputIndex);
    }

    // Check availability
    int nDepth = 0;
    {
        LOCK(cs_main);
        if (!CheckTXAvailability(&wtx, true, nDepth)) {
            strError = "Not available collateral transaction";
            return error("%s: tx %s not available", __func__, strTxHash);
        }
    }

    // Skip spent coins
    if (IsSpent(txHash, nOutputIndex)) {
        strError = "Error: collateral already spent";
        return error("%s: tx %s already spent", __func__, strTxHash);
    }

    // Depth must be at least MASTERNODE_MIN_CONFIRMATIONS
    if (nDepth < MASTERNODE_MIN_CONFIRMATIONS) {
        strError = strprintf("Collateral tx must have at least %d confirmations", MASTERNODE_MIN_CONFIRMATIONS);
        return error("%s: %s", __func__, strError);
    }

    // utxo need to be mine.
    isminetype mine = IsMine(txOut);
    if (mine != ISMINE_SPENDABLE) {
        strError = "Invalid collateral transaction. Not from this wallet";
        return error("%s: tx %s not mine", __func__, strTxHash);
    }

    return GetVinAndKeysFromOutput(
            COutput(&wtx, nOutputIndex, nDepth, true, true),
            txinRet,
            pubKeyRet,
            keyRet);
}

/**
 * populate vCoins with vector of available COutputs.
 */
bool CWallet::AvailableCoins(std::vector<COutput>* pCoins,      // --> populates when != nullptr
                             const CCoinControl* coinControl,   // Default: nullptr
                             AvailableCoinsType nCoinType,      // Default: ALL_COINS
                             bool fOnlyConfirmed               // Default: true
                             ) const
{
    if (pCoins) pCoins->clear();
    const bool fCoinsSelected = (coinControl != nullptr) && coinControl->HasSelected();
    
    {
        LOCK2(cs_main, cs_wallet);
        const int nChainHeight = chainActive.Height();
        const int64_t nMedianTimePast = chainActive.Tip() ? chainActive.Tip()->GetMedianTimePast() : GetAdjustedTime();
        const int nMinStakeDepth = Params().GetConsensus().NetworkUpgradeActive(std::max(0, nChainHeight + 1), Consensus::UPGRADE_MODELD) ?
            Params().GetConsensus().nStakeMinDepthV2 : Params().GetConsensus().nStakeMinDepth;
        const CAmount nCollateralAmount = CMasternode::GetMasternodeNodeCollateral(nChainHeight);
        const CScript devFundScript = (nCoinType == STAKEABLE_COINS)
            ? GetScriptForDestination(DecodeDestination(Params().DeveloperFundAddress()))
            : CScript();
        std::set<COutPoint> setMNOutpoints;
        if (nCoinType != ONLY_10000) {
            for (const auto& kv : mapMasternodeMeta) {
                setMNOutpoints.insert(kv.first);
            }
            if (deterministicMNManager) {
                const dip3::CDeterministicMNList dip3List = deterministicMNManager->GetListAtChainTip();
                for (const auto& kv : dip3List.mapMNs) {
                    setMNOutpoints.insert(kv.second.collateralOutpoint);
                }
            }
        }
        struct CachedScriptAvailability {
            isminetype mine;
            bool solvable;
            bool stakeKernelCompatible;
        };
        std::map<CScript, CachedScriptAvailability> mapScriptCache;

        for (std::map<uint256, CWalletTx>::const_iterator it = mapWallet.begin(); it != mapWallet.end(); ++it) {
            const uint256& wtxid = it->first;
            const CWalletTx* pcoin = &(*it).second;

            // Check if the tx is selectable
            int nDepth;
            if (!CheckTXAvailability(pcoin, fOnlyConfirmed, nDepth))
                continue;

            // Check min depth requirement for stake inputs
            if (nCoinType == STAKEABLE_COINS && nDepth < nMinStakeDepth) continue;

            for (unsigned int i = 0; i < pcoin->vout.size(); i++) {
                // Check if we should include zero value utxo
                if (pcoin->vout[i].nValue <= 0) continue;

                if (fCoinsSelected && !coinControl->fAllowOtherInputs && !coinControl->IsSelected(COutPoint(wtxid, i)))
                    continue;

                // Check for only 10k utxo
                if (nCoinType == ONLY_10000 && pcoin->vout[i].nValue != nCollateralAmount) continue;

                // Skip developer fund UTXOs for staking
                if (nCoinType == STAKEABLE_COINS && !devFundScript.empty() && pcoin->vout[i].scriptPubKey == devFundScript) {
                    continue;
                }

                // Check if the utxo was spent.
                if (IsSpent(wtxid, i)) continue;
                if (pcoinsTip && nDepth > 0 && !pcoinsTip->HaveCoin(COutPoint(wtxid, i))) continue;

                isminetype mine;
                bool solvable;
                bool stakeKernelCompatible;
                auto cacheIt = mapScriptCache.find(pcoin->vout[i].scriptPubKey);
                if (cacheIt != mapScriptCache.end()) {
                    mine = cacheIt->second.mine;
                    solvable = cacheIt->second.solvable;
                    stakeKernelCompatible = cacheIt->second.stakeKernelCompatible;
                } else {
                    mine = IsMine(pcoin->vout[i]);
                    solvable = (mine != ISMINE_NO) ? IsSolvable(*this, pcoin->vout[i].scriptPubKey) : false;
                    stakeKernelCompatible = false;
                    if (nCoinType == STAKEABLE_COINS && mine != ISMINE_NO) {
                        txnouttype whichType;
                        std::vector<valtype> vSolutions;
                        if (Solver(pcoin->vout[i].scriptPubKey, whichType, vSolutions)) {
                            stakeKernelCompatible = (whichType == TX_PUBKEY || whichType == TX_PUBKEYHASH ||
                                whichType == TX_CLTV_TIMELOCK);
                        }
                    }
                    mapScriptCache.emplace(pcoin->vout[i].scriptPubKey, CachedScriptAvailability{mine, solvable, stakeKernelCompatible});
                }

                // Check If not mine
                if (mine == ISMINE_NO) continue;

                // Only select scripts supported by CPivStake::CreateTxOuts (TX_PUBKEY / TX_PUBKEYHASH) when staking
                if (nCoinType == STAKEABLE_COINS && !stakeKernelCompatible) continue;

                // Skip watch-only UTXOs unless explicitly opted in via CoinControl
                if (mine == ISMINE_WATCH_ONLY && (!coinControl || !coinControl->fAllowWatchOnly)) continue;

                // Skip locked utxo
                if (IsLockedCoin((*it).first, i) && nCoinType != ONLY_10000) continue;

                // Skip configured masternode collaterals
                if (nCoinType != ONLY_10000 && !setMNOutpoints.empty() && setMNOutpoints.count(COutPoint((*it).first, i))) continue;

                // Skip timelocked miner registrations
                if (nCoinType != ONLY_10000 && pcoin->vout[i].scriptPubKey.size() >= 60) {
                    CPubKey pubkey;
                    int64_t lockTime = 0;
                    CKeyID pubkeyHash;
                    std::vector<unsigned char> nonce;
                    uint256 challenge;
                    if (MatchCoinLockRegistration(pcoin->vout[i].scriptPubKey, pubkey, lockTime, pubkeyHash) ||
                        MatchPoWLockRegistration(pcoin->vout[i].scriptPubKey, nonce, challenge, pubkey, lockTime, pubkeyHash)) {
                        bool isLocked = (lockTime < 500000000) ?
                            (nChainHeight < lockTime) :
                            (nMedianTimePast < lockTime);
                        if (isLocked) continue;
                    }
                }

                // Skip active PoL timelocked UTXOs from normal spending; allow lock-preserving PoL staking
                if (nCoinType != ONLY_10000) {
                    int64_t polLockTime = 0;
                    CKeyID polPubkeyHash;
                    if (MatchPoLTimelockScript(pcoin->vout[i].scriptPubKey, polLockTime, polPubkeyHash)) {
                        if (nCoinType == STAKEABLE_COINS) {
                            if (polLockTime <= 0 || polLockTime >= 500000000 || polLockTime <= nChainHeight + 1) {
                                continue;
                            }
                        } else {
                            bool isLocked = (polLockTime < 500000000) ?
                                (nChainHeight < polLockTime) :
                                (nMedianTimePast < polLockTime);
                            if (isLocked) continue;
                        }
                    }
                }

                bool spendable = ((mine & ISMINE_SPENDABLE) != ISMINE_NO) ||
                        (((mine & ISMINE_WATCH_ONLY) != ISMINE_NO) && (coinControl && coinControl->fAllowWatchOnly && solvable));

                // found valid coin
                if (!pCoins) return true;
                pCoins->emplace_back(COutput(pcoin, i, nDepth, spendable, solvable));
            }
        }
        return (pCoins && pCoins->size() > 0);
    }
}

std::map<CTxDestination , std::vector<COutput> > CWallet::AvailableCoinsByAddress(bool fConfirmed, CAmount maxCoinValue)
{
    std::vector<COutput> vCoins;
    AvailableCoins(&vCoins,
            nullptr,            // coin control
            ALL_COINS,          // coin type
            fConfirmed);        // only confirmed

    std::map<CTxDestination, std::vector<COutput> > mapCoins;
    std::map<CScript, std::pair<bool, CTxDestination>> mapScriptDestCache;
    for (COutput& out : vCoins) {
        if (maxCoinValue > 0 && out.tx->vout[out.i].nValue > maxCoinValue)
            continue;

        const CScript& scriptPubKey = out.tx->vout[out.i].scriptPubKey;
        CTxDestination address;
        auto cacheIt = mapScriptDestCache.find(scriptPubKey);
        if (cacheIt != mapScriptDestCache.end()) {
            if (!cacheIt->second.first)
                continue;
            address = cacheIt->second.second;
        } else {
            bool ok = ExtractDestination(scriptPubKey, address);
            mapScriptDestCache.emplace(scriptPubKey, std::make_pair(ok, address));
            if (!ok)
                continue;
        }

        mapCoins[address].push_back(out);
    }

    return mapCoins;
}

static void ApproximateBestSubset(std::vector<std::pair<CAmount, std::pair<const CWalletTx*, unsigned int> > > vValue, const CAmount& nTotalLower, const CAmount& nTargetValue, std::vector<char>& vfBest, CAmount& nBest, int iterations = 1000)
{
    std::vector<char> vfIncluded;

    vfBest.assign(vValue.size(), true);
    nBest = nTotalLower;

    FastRandomContext insecure_rand;

    for (int nRep = 0; nRep < iterations && nBest != nTargetValue; nRep++) {
        vfIncluded.assign(vValue.size(), false);
        CAmount nTotal = 0;
        bool fReachedTarget = false;
        for (int nPass = 0; nPass < 2 && !fReachedTarget; nPass++) {
            for (unsigned int i = 0; i < vValue.size(); i++) {
                //The solver here uses a randomized algorithm,
                //the randomness serves no real security purpose but is just
                //needed to prevent degenerate behavior and it is important
                //that the rng is fast. We do not use a constant random sequence,
                //because there may be some privacy improvement by making
                //the selection random.
                if (nPass == 0 ? insecure_rand.randbool() : !vfIncluded[i]) {
                    nTotal += vValue[i].first;
                    vfIncluded[i] = true;
                    if (nTotal >= nTargetValue) {
                        fReachedTarget = true;
                        if (nTotal < nBest) {
                            nBest = nTotal;
                            vfBest = vfIncluded;
                        }
                        nTotal -= vValue[i].first;
                        vfIncluded[i] = false;
                    }
                }
            }
        }
    }
}


bool CWallet::StakeableCoins(std::vector<COutput>* pCoins)
{
    return AvailableCoins(pCoins,
            nullptr,            // coin control
            STAKEABLE_COINS);  // coin type
}

bool CWallet::SelectCoinsMinConf(const CAmount& nTargetValue, int nConfMine, int nConfTheirs, std::vector<COutput> vCoins, std::set<std::pair<const CWalletTx*, unsigned int> >& setCoinsRet, CAmount& nValueRet) const
{
    setCoinsRet.clear();
    nValueRet = 0;

    // List of values less than target
    std::pair<CAmount, std::pair<const CWalletTx*, unsigned int> > coinLowestLarger;
    coinLowestLarger.first = std::numeric_limits<CAmount>::max();
    coinLowestLarger.second.first = NULL;
    std::vector<std::pair<CAmount, std::pair<const CWalletTx*, unsigned int> > > vValue;
    CAmount nTotalLower = 0;

    random_shuffle(vCoins.begin(), vCoins.end(), GetRandInt);

    for (const COutput& output : vCoins) {
        if (!output.fSpendable)
            continue;

        const CWalletTx* pcoin = output.tx;

        if (output.nDepth < (pcoin->IsFromMe(ISMINE_ALL) ? nConfMine : nConfTheirs))
            continue;

        int i = output.i;
        CAmount n = pcoin->vout[i].nValue;

        std::pair<CAmount, std::pair<const CWalletTx*, unsigned int> > coin = std::make_pair(n, std::make_pair(pcoin, i));

        if (n == nTargetValue) {
            setCoinsRet.insert(coin.second);
            nValueRet += coin.first;
            return true;
        } else if (n < nTargetValue + CENT) {
            vValue.push_back(coin);
            nTotalLower += n;
        } else if (n < coinLowestLarger.first) {
            coinLowestLarger = coin;
        }
    }

    if (nTotalLower == nTargetValue) {
        for (unsigned int i = 0; i < vValue.size(); ++i) {
            setCoinsRet.insert(vValue[i].second);
            nValueRet += vValue[i].first;
        }
        return true;
    }

    if (nTotalLower < nTargetValue) {
        if (coinLowestLarger.second.first == NULL)
                return false;
        setCoinsRet.insert(coinLowestLarger.second);
        nValueRet += coinLowestLarger.first;
        return true;
    }

    // Solve subset sum by stochastic approximation
    std::sort(vValue.rbegin(), vValue.rend(), CompareValueOnly());
    std::vector<char> vfBest;
    CAmount nBest;

    ApproximateBestSubset(vValue, nTotalLower, nTargetValue, vfBest, nBest, 1000);
    if (nBest != nTargetValue && nTotalLower >= nTargetValue + CENT)
        ApproximateBestSubset(vValue, nTotalLower, nTargetValue + CENT, vfBest, nBest, 1000);

    // If we have a bigger coin and (either the stochastic approximation didn't find a good solution,
    //                                   or the next bigger coin is closer), return the bigger coin
    if (coinLowestLarger.second.first &&
        ((nBest != nTargetValue && nBest < nTargetValue + CENT) || coinLowestLarger.first <= nBest)) {
        setCoinsRet.insert(coinLowestLarger.second);
        nValueRet += coinLowestLarger.first;
    } else {
        std::string s = "CWallet::SelectCoinsMinConf best subset: ";
        for (unsigned int i = 0; i < vValue.size(); i++) {
            if (vfBest[i]) {
                setCoinsRet.insert(vValue[i].second);
                nValueRet += vValue[i].first;
                s += FormatMoney(vValue[i].first) + " ";
            }
        }
        LogPrintf("%s - total %s\n", s, FormatMoney(nBest));
    }

    // When a fragmented wallet causes stochastic subset selection to pick too many inputs
    // (approaching MAX_STANDARD_TX_SIZE), fall back to largest-first greedy selection to
    // minimize input count and transaction size.
    static const size_t MAX_PREFERRED_INPUTS = 600;
    if (setCoinsRet.size() > MAX_PREFERRED_INPUTS) {
        std::set<std::pair<const CWalletTx*, unsigned int> > setGreedy;
        CAmount nGreedyValue = 0;
        for (unsigned int i = 0; i < vValue.size(); i++) {
            setGreedy.insert(vValue[i].second);
            nGreedyValue += vValue[i].first;
            if (nGreedyValue >= nTargetValue) {
                break;
            }
        }
        if (nGreedyValue >= nTargetValue && setGreedy.size() < setCoinsRet.size()) {
            setCoinsRet.swap(setGreedy);
            nValueRet = nGreedyValue;
        }
    }

    return true;
}

bool CWallet::SelectCoinsToSpend(const std::vector<COutput>& vAvailableCoins, const CAmount& nTargetValue, std::set<std::pair<const CWalletTx*, unsigned int> >& setCoinsRet, CAmount& nValueRet, const CCoinControl* coinControl) const
{
    // Note: this function should never be used for "always free" tx types like dstx
    std::vector<COutput> vCoins(vAvailableCoins);

    // coin control -> return all selected outputs (we want all selected to go into the transaction for sure)
    if (coinControl && coinControl->HasSelected() && !coinControl->fAllowOtherInputs) {
        for (const COutput& out : vCoins) {
            if (!out.fSpendable)
                continue;

            nValueRet += out.tx->vout[out.i].nValue;
            setCoinsRet.insert(std::make_pair(out.tx, out.i));
        }
        return (nValueRet >= nTargetValue);
    }

    // calculate value from preset inputs and store them
    std::set<std::pair<const CWalletTx*, uint32_t> > setPresetCoins;
    CAmount nValueFromPresetInputs = 0;

    std::vector<COutPoint> vPresetInputs;
    if (coinControl)
        coinControl->ListSelected(vPresetInputs);
    for (const COutPoint& outpoint : vPresetInputs) {
        std::map<uint256, CWalletTx>::const_iterator it = mapWallet.find(outpoint.hash);
        if (it != mapWallet.end()) {
            const CWalletTx* pcoin = &it->second;
            // Clearly invalid input, fail
            if (pcoin->vout.size() <= outpoint.n)
                return false;
            nValueFromPresetInputs += pcoin->vout[outpoint.n].nValue;
            setPresetCoins.insert(std::make_pair(pcoin, outpoint.n));
        } else
            return false; // TODO: Allow non-wallet inputs
    }

    // remove preset inputs from vCoins
    for (std::vector<COutput>::iterator it = vCoins.begin(); it != vCoins.end() && coinControl && coinControl->HasSelected();) {
        if (setPresetCoins.count(std::make_pair(it->tx, it->i)))
            it = vCoins.erase(it);
        else
            ++it;
    }

    bool res = nTargetValue <= nValueFromPresetInputs ||
        SelectCoinsMinConf(nTargetValue - nValueFromPresetInputs, 1, 6, vCoins, setCoinsRet, nValueRet) ||
        SelectCoinsMinConf(nTargetValue - nValueFromPresetInputs, 1, 1, vCoins, setCoinsRet, nValueRet) ||
        (bSpendZeroConfChange && SelectCoinsMinConf(nTargetValue - nValueFromPresetInputs, 0, 1, vCoins, setCoinsRet, nValueRet));

    // because SelectCoinsMinConf clears the setCoinsRet, we now add the possible inputs to the coinset
    setCoinsRet.insert(setPresetCoins.begin(), setPresetCoins.end());

    // add preset inputs to the total value selected
    nValueRet += nValueFromPresetInputs;

    return res;
}

static bool ExtractRequiredCLTVLockTime(const CScript& scriptPubKey, int64_t& lockTimeOut)
{
    lockTimeOut = 0;
    CPubKey pubkey;
    CKeyID pubkeyHash;
    std::vector<unsigned char> nonce;
    uint256 challenge;
    int64_t lockTime = 0;
    if (MatchCoinLockRegistration(scriptPubKey, pubkey, lockTime, pubkeyHash) ||
        MatchPoWLockRegistration(scriptPubKey, nonce, challenge, pubkey, lockTime, pubkeyHash) ||
        MatchPoLTimelockScript(scriptPubKey, lockTime, pubkeyHash)) {
        if (lockTime > 0) {
            lockTimeOut = lockTime;
            return true;
        }
    }
    return false;
}

bool CWallet::FundTransaction(CMutableTransaction& tx, CAmount& nFeeRet, bool overrideEstimatedFeeRate, const CFeeRate& specificFeeRate, int& nChangePosInOut, std::string& strFailReason, bool includeWatching, bool lockUnspents, const CTxDestination& destChange, const std::string& changeType)
{
    std::vector<CRecipient> vecSend;

    // Turn the txout set into a CRecipient vector
    for (const CTxOut& txOut : tx.vout) {
        CRecipient recipient = {txOut.scriptPubKey, txOut.nValue, false};
        vecSend.push_back(recipient);
    }

    CCoinControl coinControl;
    coinControl.destChange = destChange;
    coinControl.strChangeType = changeType;
    coinControl.fAllowOtherInputs = true;
    coinControl.fAllowWatchOnly = includeWatching;
    coinControl.fOverrideFeeRate = overrideEstimatedFeeRate;
    coinControl.nFeeRate = specificFeeRate;

    for (const CTxIn& txin : tx.vin)
        coinControl.Select(txin.prevout);

    CReserveKey reservekey(this);
    CWalletTx wtx;
    if (!CreateTransaction(vecSend, wtx, reservekey, nFeeRet, nChangePosInOut, strFailReason, &coinControl, ALL_COINS, false))
        return false;

    if (nChangePosInOut != -1)
        tx.vout.insert(tx.vout.begin() + nChangePosInOut, wtx.vout[nChangePosInOut]);

    std::set<COutPoint> setNonFinalPrevouts;
    for (const CTxIn& txin : wtx.vin) {
        if (txin.nSequence != CTxIn::SEQUENCE_FINAL) {
            setNonFinalPrevouts.insert(txin.prevout);
        }
    }
    for (CTxIn& origIn : tx.vin) {
        if (origIn.nSequence == CTxIn::SEQUENCE_FINAL && setNonFinalPrevouts.count(origIn.prevout)) {
            origIn.nSequence = CTxIn::SEQUENCE_FINAL - 1;
        }
    }

    // Add new txins (keeping original txin scriptSig/order)
    for (const CTxIn& txin : wtx.vin) {
        if (!coinControl.IsSelected(txin.prevout)) {
            tx.vin.push_back(txin);

            if (lockUnspents) {
              LOCK2(cs_main, cs_wallet);
              LockCoin(txin.prevout);
            }
        }
    }
    if (wtx.nLockTime > 0) {
        if (tx.nLockTime == 0) {
            tx.nLockTime = wtx.nLockTime;
        } else if ((tx.nLockTime < LOCKTIME_THRESHOLD) == (wtx.nLockTime < LOCKTIME_THRESHOLD)) {
            tx.nLockTime = std::max(tx.nLockTime, wtx.nLockTime);
        } else {
            strFailReason = _("Incompatible CLTV locktime domains");
            return false;
        }
    }

    if (nChangePosInOut != -1) {
        reservekey.KeepKey();
    }

    return true;
}

bool CWallet::CreateTransaction(const std::vector<CRecipient>& vecSend,
    CWalletTx& wtxNew,
    CReserveKey& reservekey,
    CAmount& nFeeRet,
    int& nChangePosInOut,
    std::string& strFailReason,
    const CCoinControl* coinControl,
    AvailableCoinsType coin_type,
    bool sign,
    CAmount nFeePay)
{

    const Consensus::Params& consensus = Params().GetConsensus();
    CAmount nValue = 0;
    int nChangePosRequest = nChangePosInOut;

    for (const CRecipient& rec : vecSend) {
        if (rec.nAmount < 0 || !consensus.MoneyRange(rec.nAmount) || rec.nAmount > consensus.nMaxMoneyOut - nValue) {
            strFailReason = _("Transaction amounts must be positive");
            return false;
        }
        nValue += rec.nAmount;
    }
    if (vecSend.empty() || nValue < 0 || !consensus.MoneyRange(nValue)) {
        strFailReason = _("Transaction amounts must be positive");
        return false;
    }
    if (nFeePay < 0 || !consensus.MoneyRange(nFeePay)) {
        strFailReason = _("Invalid transaction fee");
        return false;
    }

    wtxNew.fTimeReceivedIsTxTime = true;
    wtxNew.BindWallet(this);
    CMutableTransaction txNew;
    CScript scriptChange;

    {
        LOCK2(cs_main, cs_wallet);
        {
            std::vector<COutput> vAvailableCoins;
            AvailableCoins(&vAvailableCoins,
                coinControl,
                coin_type,
                true                  // fOnlyConfirmed
            );

            nFeeRet = 0;
            if (nFeePay > 0) nFeeRet = nFeePay;
            CTxDestination cachedDescChangeDest = CNoDestination();
            uint256 cachedDescId;
            bool hasCachedDescChange = false;
            bool usedDescChange = false;
            while (true) {
                usedDescChange = false;
                bool pickedDescThisPass = false;
                nChangePosInOut = nChangePosRequest;
                txNew.vin.clear();
                txNew.vout.clear();
                txNew.nLockTime = 0;
                wtxNew.fFromMe = true;

                if (!consensus.MoneyRange(nFeeRet) || nFeeRet > consensus.nMaxMoneyOut - nValue) {
                    strFailReason = _("Transaction fee exceeds maximum money range");
                    return false;
                }
                CAmount nTotalValue = nValue + nFeeRet;
                double dPriority = 0;

                // vouts to the payees
                if (!coinControl || !coinControl->fSplitBlock) {
                    for (const CRecipient& rec : vecSend) {
                        CTxOut txout(rec.nAmount, rec.scriptPubKey);
                        if (txout.IsDust(::minRelayTxFee)) {
                            strFailReason = _("Transaction amount too small");
                            return false;
                        }
                        txNew.vout.push_back(txout);
                    }
                } else //UTXO Splitter Transaction
                {
                    int nSplitBlock = coinControl->nSplitBlock;
                    if (nSplitBlock <= 0) {
                        strFailReason = _("Invalid split block count");
                        return false;
                    }

                    for (const CRecipient& rec : vecSend) {
                        for (int i = 0; i < nSplitBlock; i++) {
                            CAmount nPart = rec.nAmount / nSplitBlock;
                            if (i == nSplitBlock - 1) {
                                nPart += rec.nAmount % nSplitBlock;
                            }
                            CTxOut txout(nPart, rec.scriptPubKey);
                            if (txout.IsDust(::minRelayTxFee)) {
                                strFailReason = _("Transaction amount too small");
                                return false;
                            }
                            txNew.vout.push_back(txout);
                        }
                    }
                }

                // Choose coins to use
                std::set<std::pair<const CWalletTx*, unsigned int> > setCoins;
                CAmount nValueIn = 0;

                if (!SelectCoinsToSpend(vAvailableCoins, nTotalValue, setCoins, nValueIn, coinControl)) {
                    if (coin_type == ALL_COINS) {
                        strFailReason = _("Insufficient funds.");
                    }
                    return false;
                }


                for (PAIRTYPE(const CWalletTx*, unsigned int) pcoin : setCoins) {
                    CAmount nCredit = pcoin.first->vout[pcoin.second].nValue;
                    //The coin age after the next block (depth+1) is used instead of the current,
                    //reflecting an assumption the user would accept a bit more delay for
                    //a chance at a free transaction.
                    //But mempool inputs might still be in the mempool, so their age stays 0
                    int age = pcoin.first->GetDepthInMainChain();
                    assert(age >= 0);
                    if (age != 0)
                        age += 1;
                    dPriority += (double)nCredit * age;
                }

                CAmount nChange = nValueIn - nValue - nFeeRet;

                if (nChange > 0) {
                    // Fill a vout to ourself
                    // TODO: pass in scriptChange instead of reservekey so
                    // change transaction isn't always pay-to-KRISTA-address
                    bool combineChange = false;

                    // coin control: send change to custom address
                    if (coinControl && IsValidDestination(coinControl->destChange)) {
                        scriptChange = GetScriptForDestination(coinControl->destChange);

                        std::vector<CTxOut>::iterator it = txNew.vout.begin();
                        while (it != txNew.vout.end()) {
                            if (scriptChange == it->scriptPubKey) {
                                it->nValue += nChange;
                                nChange = 0;
                                reservekey.ReturnKey();
                                combineChange = true;
                                break;
                            }
                            ++it;
                        }
                    }

                    // no coin control: send change to newly generated address
                    else {
                        std::string changeType = coinControl ? coinControl->strChangeType : "";
                        if (changeType.empty()) {
                            changeType = GetArg("-changetype", GetArg("-addresstype", "legacy"));
                        }
                        if (IsWalletFlagSet(WALLET_FLAG_DESCRIPTORS)) {
                            reservekey.ReturnKey();
                            if (!hasCachedDescChange) {
                                std::string descErr;
                                if (!GetNewDescriptorDestination(changeType, /*internal=*/true, cachedDescChangeDest, descErr, /*label=*/"", /*advanceIndex=*/false, &cachedDescId)) {
                                    strFailReason = descErr;
                                    scriptChange = CScript();
                                } else {
                                    hasCachedDescChange = true;
                                }
                            }
                            if (hasCachedDescChange) {
                                scriptChange = GetScriptForDestination(cachedDescChangeDest);
                                pickedDescThisPass = true;
                            }
                        } else {
                            // Reserve a new key pair from key pool. If it fails, provide a dummy
                            CPubKey vchPubKey;
                            if (!reservekey.GetReservedKey(vchPubKey, true)) {
                                strFailReason = _("Can't generate a change-address key. Please call keypoolrefill first.");
                                scriptChange = CScript();
                            } else {
                                if (changeType == "bech32m" && vchPubKey.IsCompressed()) {
                                    const CXOnlyPubKey internal(vchPubKey.begin() + 1, 32);
                                    const CPubKey tweaked = internal.CreateTapTweak(nullptr, nullptr);
                                    if (tweaked.IsCompressed() && tweaked.IsValid()) {
                                        scriptChange = GetScriptForDestination(WitnessV1Taproot(CXOnlyPubKey(tweaked.begin() + 1, 32)));
                                    } else {
                                        scriptChange = GetScriptForDestination(vchPubKey.GetID());
                                    }
                                } else if (changeType == "bech32" && vchPubKey.IsCompressed()) {
                                    scriptChange = GetScriptForDestination(WitnessV0KeyHash(vchPubKey.GetID()));
                                } else if (changeType == "p2sh-segwit" && vchPubKey.IsCompressed()) {
                                    LearnRelatedScripts(vchPubKey);
                                    scriptChange = GetScriptForDestination(CScriptID(GetScriptForDestination(WitnessV0KeyHash(vchPubKey.GetID()))));
                                } else {
                                    scriptChange = GetScriptForDestination(vchPubKey.GetID());
                                }
                            }
                        }
                    }

                    if (!combineChange) {
                        CTxOut newTxOut(nChange, scriptChange);

                        // Never create dust outputs; if we would, just
                        // add the dust to the fee.
                        if (newTxOut.IsDust(::minRelayTxFee)) {
                            nFeeRet += nChange;
                            nChange = 0;
                            reservekey.ReturnKey();
                            nChangePosInOut = -1;
                        } else {
                            if (pickedDescThisPass) {
                                usedDescChange = true;
                            }
                            if (nChangePosInOut == -1) {
                                // Insert change txn at random position:
                                nChangePosInOut = GetRandInt(txNew.vout.size()+1);
                            } else if (nChangePosInOut < 0 || (unsigned int) nChangePosInOut > txNew.vout.size()) {
                                strFailReason = _("Change index out of range");
                                return false;
                            }
                            std::vector<CTxOut>::iterator position = txNew.vout.begin() + nChangePosInOut;
                            txNew.vout.insert(position, newTxOut);
                        }
                    }
                } else
                    reservekey.ReturnKey();

                // Fill vin (signal BIP-125 RBF when -walletrbf is enabled, keeping CLTV compatibility)
                const uint32_t defaultSequence = GetBoolArg("-walletrbf", DEFAULT_WALLET_RBF) ? MAX_BIP125_RBF_SEQUENCE : CTxIn::SEQUENCE_FINAL;
                bool fHasHeightLock = false;
                bool fHasTimeLock = false;
                int64_t nMaxHeightLock = 0;
                int64_t nMaxTimeLock = 0;
                for (const PAIRTYPE(const CWalletTx*, unsigned int) & coin : setCoins) {
                    const CScript& prevScript = coin.first->vout[coin.second].scriptPubKey;
                    int64_t requiredLockTime = 0;
                    if (ExtractRequiredCLTVLockTime(prevScript, requiredLockTime)) {
                        if (requiredLockTime < LOCKTIME_THRESHOLD) {
                            fHasHeightLock = true;
                            if (requiredLockTime > nMaxHeightLock) {
                                nMaxHeightLock = requiredLockTime;
                            }
                        } else {
                            fHasTimeLock = true;
                            if (requiredLockTime > nMaxTimeLock) {
                                nMaxTimeLock = requiredLockTime;
                            }
                        }
                        const uint32_t cltvSeq = std::min<uint32_t>(defaultSequence, CTxIn::SEQUENCE_FINAL - 1);
                        txNew.vin.push_back(CTxIn(coin.first->GetHash(), coin.second, CScript(), cltvSeq));
                    } else {
                        txNew.vin.push_back(CTxIn(coin.first->GetHash(), coin.second, CScript(), defaultSequence));
                    }
                }
                if (fHasHeightLock && fHasTimeLock) {
                    strFailReason = _("Cannot spend height-locked and time-locked CLTV inputs in the same transaction");
                    return false;
                }
                if (fHasHeightLock) {
                    txNew.nLockTime = static_cast<uint32_t>(nMaxHeightLock);
                } else if (fHasTimeLock) {
                    txNew.nLockTime = static_cast<uint32_t>(nMaxTimeLock);
                }

                // Sign
                int nIn = 0;
                CTransaction txNewConst(txNew);
                PrecomputedTransactionData precom(txNewConst);
                if (sign) {
                    std::vector<CTxOut> spentOutputs;
                    spentOutputs.reserve(setCoins.size());
                    for (const PAIRTYPE(const CWalletTx*, unsigned int) & coin : setCoins) {
                        spentOutputs.push_back(coin.first->vout[coin.second]);
                    }
                    precom.Init(txNewConst, std::move(spentOutputs));
                }
                for (const PAIRTYPE(const CWalletTx*, unsigned int) & coin : setCoins) {
                    bool signSuccess;
                    const CScript& scriptPubKey = coin.first->vout[coin.second].scriptPubKey;
                    SignatureData sigdata;
                    if (sign) {
                        signSuccess = ProduceSignature(
                                TransactionSignatureCreator(this, &txNewConst, nIn, coin.first->vout[coin.second].nValue, precom, SIGHASH_ALL),
                                scriptPubKey,
                                sigdata
                        );
                    } else {
                        signSuccess = ProduceSignature(
                                DummySignatureCreator(this), scriptPubKey, sigdata);
                    }

                    if (!signSuccess) {
                        strFailReason = _("Signing transaction failed");
                        return false;
                    } else {
                        UpdateTransaction(txNew, nIn, sigdata);
                    }
                    nIn++;
                }

                const CTransaction txNewSigned(txNew);
                int64_t nSigOpCost = static_cast<int64_t>(GetLegacySigOpCount(txNewSigned)) * WITNESS_SCALE_FACTOR;
                {
                    unsigned int nInIdx = 0;
                    for (const PAIRTYPE(const CWalletTx*, unsigned int) & coin : setCoins) {
                        if (nInIdx >= txNewSigned.vin.size()) break;
                        const CScript& prevScript = coin.first->vout[coin.second].scriptPubKey;
                        if (prevScript.IsPayToScriptHash()) {
                            nSigOpCost += static_cast<int64_t>(prevScript.GetSigOpCount(txNewSigned.vin[nInIdx].scriptSig)) * WITNESS_SCALE_FACTOR;
                        }
                        nSigOpCost += CountWitnessSigOps(txNewSigned.vin[nInIdx].scriptSig, prevScript, &txNewSigned.vin[nInIdx].scriptWitness, STANDARD_SCRIPT_VERIFY_FLAGS);
                        nInIdx++;
                    }
                }
                unsigned int nBytes = static_cast<unsigned int>(GetVirtualTransactionSize(txNewSigned, nSigOpCost));
                const int64_t nWeight = GetTransactionWeight(txNewSigned);
                const unsigned int nStrippedBytes = ::GetSerializeSize(txNewSigned, SER_NETWORK, PROTOCOL_VERSION | SERIALIZE_TRANSACTION_NO_WITNESS);

                // Remove scriptSigs and scriptWitness if we used dummy signatures for fee calculation
                if (!sign) {
                    for (CTxIn& vin : txNew.vin) {
                        vin.scriptSig = CScript();
                        vin.scriptWitness.SetNull();
                    }
                }

                // Embed the constructed transaction data in wtxNew.
                *static_cast<CTransaction*>(&wtxNew) = CTransaction(txNew);

                // Limit size and weight
                if (nWeight > MAX_STANDARD_TX_WEIGHT || nStrippedBytes >= MAX_STANDARD_TX_SIZE) {
                    strFailReason = _("Transaction too large");
                    return false;
                }

                dPriority = wtxNew.ComputePriority(dPriority, nBytes);

                // Can we complete this as a free transaction?
                if (fSendFreeTransactions && nBytes <= MAX_FREE_TRANSACTION_CREATE_SIZE) {
                    // Not enough fee: enough priority?
                    double dPriorityNeeded = mempool.estimateSmartPriority(nTxConfirmTarget);
                    // Require at least hard-coded AllowFree.
                    if (dPriority >= dPriorityNeeded && AllowFree(dPriority))
                        break;
                }

                CAmount nFeeNeeded = std::max(nFeePay, GetMinimumFee(nBytes, nTxConfirmTarget, mempool));

                if (coinControl && nFeeNeeded > 0 && coinControl->nMinimumTotalFee > nFeeNeeded) {
                    nFeeNeeded = coinControl->nMinimumTotalFee;
                }
                if (coinControl && coinControl->fOverrideFeeRate)
                    nFeeNeeded = coinControl->nFeeRate.GetFee(nBytes);

                // If we made it here and we aren't even able to meet the relay fee on the next pass, give up
                // because we must be at the maximum allowed fee.
                if (nFeeNeeded < ::minRelayTxFee.GetFee(nBytes)) {
                    strFailReason = _("Transaction too large for fee policy");
                    return false;
                }

                if (nFeeRet >= nFeeNeeded) // Done, enough fee included
                    break;

                // Include more fee and try again.
                nFeeRet = nFeeNeeded;
                continue;
            }

            // Give up if change keypool ran out and we failed to find a solution without change:
            if (scriptChange.empty() && nChangePosInOut != -1) {
                return false;
            }
            if (usedDescChange && !cachedDescId.IsNull()) {
                (void)AdvanceDescriptorNextIndex(cachedDescId);
            }
        }
    }
    return true;
}

bool CWallet::CreateTransaction(CScript scriptPubKey, const CAmount& nValue, CWalletTx& wtxNew, CReserveKey& reservekey, CAmount& nFeeRet, std::string& strFailReason, const CCoinControl* coinControl, AvailableCoinsType coin_type, CAmount nFeePay)
{
    std::vector<CRecipient> vecSend;
    vecSend.emplace_back(scriptPubKey, nValue, false);
    int nChangePosInOut = -1;
    return CreateTransaction(vecSend, wtxNew, reservekey, nFeeRet, nChangePosInOut, strFailReason, coinControl, coin_type, true, nFeePay);
}

bool CWallet::CreateCoinStake(
        const CKeyStore& keystore,
        const CBlockIndex* pindexPrev,
        unsigned int nBits,
        CMutableTransaction& txNew,
        int64_t& nTxNewTime,
        std::vector<COutput>* availableCoins,
        const std::vector<CPubKey>* pvValidMiners,
        const CPubKey* pCoordinatorKey
        )
{

    if (!pindexPrev || !availableCoins) {
        return false;
    }

    const Consensus::Params& consensus = Params().GetConsensus();
    const int nNextHeight = pindexPrev->nHeight + 1;

    // Mark coin stake transaction
    txNew.vin.clear();
    txNew.vout.clear();
    txNew.vout.emplace_back(CTxOut(0, CScript()));

    // update staker status (hash)
    pStakerStatus->SetLastTip(pindexPrev);
    pStakerStatus->SetLastCoins((int) availableCoins->size());

    // P2PKH block signatures were not accepted before ModelD update.
    bool onlyP2PK = !consensus.NetworkUpgradeActive(nNextHeight, Consensus::UPGRADE_MODELD);

    // Precompute kernel evaluation time bounds matching Stake()
    const bool fRegTest = Params().IsRegTestNet();
    const bool fTimeProtocolV2 = consensus.IsTimeProtocolV2(nNextHeight) && !fRegTest;
    const int nTimeSlotLength = consensus.nTimeSlotLength;
    const int slotStep = fTimeProtocolV2 ? nTimeSlotLength : 1;
    int64_t nMinTimeTx = fTimeProtocolV2
        ? std::max(pindexPrev->MinPastBlockTime() + nTimeSlotLength, GetCurrentTimeSlot())
        : GetAdjustedTime();
    nMinTimeTx = (nMinTimeTx / slotStep) * slotStep;
    while (nMinTimeTx <= pindexPrev->MinPastBlockTime()) {
        nMinTimeTx += slotStep;
    }
    const int64_t nMaxTimeTx = fTimeProtocolV2
        ? pindexPrev->MaxFutureBlockTime()
        : (pindexPrev->GetBlockTime() + HASH_DRIFT);
    if (nMinTimeTx > nMaxTimeTx) {
        pStakerStatus->SetLastTime(nMinTimeTx);
        pStakerStatus->SetLastTries(0);
        return false;
    }

    const uint256 modV2 = ComputeStakeModifierV2ForKernel(pindexPrev);

    // Best-kernel scan across all stakeable UTXOs (batches keep locks short and avoid redundant CTransaction copies)
    struct CPreResolvedStakeCoin {
        const COutput* pOut;
        CBlockIndex* pIndexFrom;
        COutPoint outpoint;
        int nHeightFrom;
        uint32_t nTimeFrom;
        CAmount nStakeWeight;
    };
    struct CBestStakeCandidate {
        const COutput* pOut;
        CBlockIndex* pIndexFrom;
        CPoSKernelScore score;
    };
    static constexpr size_t STAKE_SCAN_BATCH_SIZE = 256;
    static constexpr size_t MAX_BEST_STAKE_CANDIDATES = 4;

    std::vector<CBestStakeCandidate> vBestCands;
    vBestCands.reserve(MAX_BEST_STAKE_CANDIDATES + 1);
    std::vector<CPreResolvedStakeCoin> vBatch;
    vBatch.reserve(STAKE_SCAN_BATCH_SIZE);

    int nAttempts = 0;
    const CWalletTx* pLastTx = nullptr;
    CBlockIndex* pLastIndexFrom = nullptr;
    const size_t nCoinsTotal = availableCoins->size();

    for (size_t batchStart = 0; batchStart < nCoinsTotal; batchStart += STAKE_SCAN_BATCH_SIZE) {
        if (IsLocked() || ShutdownRequested()) return false;

        const size_t batchEnd = std::min(nCoinsTotal, batchStart + STAKE_SCAN_BATCH_SIZE);
        vBatch.clear();
        {
            LOCK2(cs_main, cs_wallet);
            if (chainActive.Height() != pindexPrev->nHeight || chainActive.Tip() != pindexPrev) {
                return false;
            }
            for (size_t idx = batchStart; idx < batchEnd; ++idx) {
                const COutput& out = (*availableCoins)[idx];
                const uint256& txHash = out.tx->GetHash();
                const COutPoint outpoint(txHash, out.i);
                if (IsSpent(txHash, out.i) || IsLockedCoin(txHash, out.i) ||
                    (pcoinsTip && !pcoinsTip->HaveCoin(outpoint))) {
                    continue;
                }
                if (out.tx != pLastTx) {
                    pLastTx = out.tx;
                    pLastIndexFrom = nullptr;
                    if (!out.tx->hashUnset()) {
                        BlockMap::iterator mi = mapBlockIndex.find(out.tx->hashBlock);
                        if (mi != mapBlockIndex.end() && (*mi).second && chainActive.Contains((*mi).second)) {
                            pLastIndexFrom = (*mi).second;
                        }
                    }
                }
                if (!pLastIndexFrom) {
                    continue;
                }
                const CAmount nVal = (out.i >= 0 && static_cast<size_t>(out.i) < out.tx->vout.size())
                    ? out.tx->vout[out.i].nValue : 0;
                if (nVal <= 0) {
                    continue;
                }
                int nWeightType = MPA_WEIGHT_POS;
                const CAmount nStakeWeight = CalculateMPAWeight(
                    outpoint, nVal, static_cast<int>(nMinTimeTx), pindexPrev, nWeightType, pcoinsTip);
                if (nStakeWeight <= 0) {
                    continue;
                }
                vBatch.push_back(CPreResolvedStakeCoin{
                    &out,
                    pLastIndexFrom,
                    outpoint,
                    pLastIndexFrom->nHeight,
                    static_cast<uint32_t>(pLastIndexFrom->nTime),
                    nStakeWeight
                });
            }
        }

        for (const CPreResolvedStakeCoin& item : vBatch) {
            if (IsLocked() || ShutdownRequested()) return false;
            ++nAttempts;

            const int64_t nTimeLimit = (!vBestCands.empty() && vBestCands.front().score.nTime == nMinTimeTx)
                ? nMinTimeTx
                : ((vBestCands.size() >= MAX_BEST_STAKE_CANDIDATES) ? vBestCands.back().score.nTime : nMaxTimeTx);

            for (int64_t nTimeTry = nMinTimeTx; nTimeTry <= nTimeLimit; nTimeTry += slotStep) {
                if (!consensus.HasStakeMinAgeOrDepth(nNextHeight, static_cast<uint32_t>(nTimeTry),
                                                     item.nHeightFrom, item.nTimeFrom)) {
                    continue;
                }
                const uint256 hashKernel = ComputeStakeKernelHash(
                    modV2, static_cast<int>(item.nTimeFrom), item.outpoint, static_cast<int>(nTimeTry));
                if (CheckStakeKernelTarget(hashKernel, nBits, item.nStakeWeight, nNextHeight)) {
                    CBestStakeCandidate cand{
                        item.pOut,
                        item.pIndexFrom,
                        CPoSKernelScore{nTimeTry, hashKernel, item.nStakeWeight, item.outpoint}
                    };
                    vBestCands.push_back(std::move(cand));
                    std::sort(vBestCands.begin(), vBestCands.end(),
                        [](const CBestStakeCandidate& a, const CBestStakeCandidate& b) {
                            return IsBetterPoSKernelScore(a.score, b.score);
                        });
                    if (vBestCands.size() > MAX_BEST_STAKE_CANDIDATES) {
                        vBestCands.pop_back();
                    }
                    break;
                }
            }
        }
    }

    const int64_t nLastStatusTime = !vBestCands.empty()
        ? vBestCands.front().score.nTime
        : std::max(nMinTimeTx, nMaxTimeTx);
    pStakerStatus->SetLastTime(nLastStatusTime);
    pStakerStatus->SetLastTries(nAttempts);

    LogPrint(BCLog::STAKING, "%s: attempted staking %d times (candidates=%u)\n",
             __func__, nAttempts, static_cast<unsigned int>(vBestCands.size()));

    if (vBestCands.empty()) {
        return false;
    }

    // Build coinstake using the best candidate first (falling back only if output/input assembly fails)
    bool fKernelFound = false;
    for (const CBestStakeCandidate& cand : vBestCands) {
        txNew.vin.clear();
        txNew.vout.clear();
        txNew.vout.emplace_back(CTxOut(0, CScript()));

        CPivStake stakeInput;
        stakeInput.SetPrevout(*cand.pOut->tx, cand.pOut->i, cand.pIndexFrom);
        nTxNewTime = cand.score.nTime;

        const CAmount nBlockValActual = CMasternode::GetBlockValue(nNextHeight);
        const CAmount nCredit = stakeInput.GetValue() + nBlockValActual;
        CAmount nMasternodeCredit = CMasternode::GetMasternodePayment(nNextHeight);
        if (IsModelDActive(nNextHeight)) {
            const CAmount nTreasurySplit = (nNextHeight > 1) ? (nBlockValActual * 7 / 100) : 0;
            const CAmount nBlockVal = nBlockValActual - nTreasurySplit;
            const CAmount nCoordPoSShare = nBlockVal * 3 / 100;
            nMasternodeCredit = nTreasurySplit + (nBlockVal * 10 / 100) + (nBlockVal * 10 / 100) + (nBlockVal * 60 / 100) + nCoordPoSShare;
        }

        // Create the output transaction(s)
        std::vector<CTxOut> vout;
        if (!stakeInput.CreateTxOuts(this, vout, nCredit - nMasternodeCredit, onlyP2PK)) {
            LogPrintf("%s : failed to create output\n", __func__);
            continue;
        }
        txNew.vout.insert(txNew.vout.end(), vout.begin(), vout.end());

        // Set output amount
        int outputs = (int) txNew.vout.size() - 1;
        CAmount nRemaining = nCredit;
        if (outputs > 1) {
            // Split the stake across the outputs
            CAmount nShare = nRemaining / outputs;
            for (int i = 1; i < outputs; i++) {
                // loop through all but the last one.
                txNew.vout[i].nValue = nShare;
                nRemaining -= nShare;
            }
        }
        // put the remaining on the last output (which all into the first if only one output)
        txNew.vout[outputs].nValue += nRemaining;

        // Limit size
        unsigned int nBytes = ::GetSerializeSize(txNew, SER_NETWORK, PROTOCOL_VERSION);
        if (nBytes >= DEFAULT_BLOCK_MAX_SIZE / 5)
            return error("%s : exceeded coinstake size limit", __func__);

        // Masternode payment
        FillBlockPayee(txNew, pindexPrev, true, pvValidMiners, pCoordinatorKey);

        if (pindexPrev && IsLlmqReceiptRequired(nNextHeight, pindexPrev)) {
            llmq::CQuorumSignature qsigCheck;
            bool fFoundReceipt = false;
            if (!llmq::ExtractLlmqReceiptFromTx(txNew, qsigCheck, fFoundReceipt) || !fFoundReceipt) {
                LogPrintf("%s : failed to attach required lag-1 KTLQ receipt at height %d\n", __func__, nNextHeight);
                txNew.vin.clear();
                txNew.vout.clear();
                return false;
            }
        }

        const uint256& hashTxOut = txNew.GetHash();
        CTxIn in;
        if (!stakeInput.CreateTxIn(this, in, hashTxOut)) {
            LogPrintf("%s : failed to create TxIn\n", __func__);
            txNew.vin.clear();
            txNew.vout.clear();
            continue;
        }
        txNew.vin.emplace_back(in);

        LogPrintf("CreateCoinStake : kernel found (best of %d coins scanned, weight=%s)\n",
                  nAttempts, FormatMoney(cand.score.nStakeWeight));
        fKernelFound = true;
        break;
    }

    if (!fKernelFound)
        return false;

    // Sign it
    int nIn = 0;
    for (const CTxIn& txIn : txNew.vin) {
        const CWalletTx *wtx = GetWalletTx(txIn.prevout.hash);
        if (!SignSignature(*this, *wtx, txNew, nIn++, SIGHASH_ALL))
            return error("%s : failed to sign coinstake", __func__);
    }

    // Successfully generated coinstake
    return true;
}

std::string CWallet::CommitResult::ToString() const
{
    std::string strErrRet = strprintf(_("Failed to accept tx in the memory pool (reason: %s)\n"), FormatStateMessage(state));

    switch (status) {
        case CWallet::CommitStatus::OK:
            return _("No error");
        case CWallet::CommitStatus::Abandoned:
            strErrRet += _("Transaction canceled.");
            break;
        case CWallet::CommitStatus::NotAccepted:
            strErrRet += strprintf(_("WARNING: The transaction has been signed and recorded, so the wallet will try to re-send it. "
                    "Use 'abandontransaction' to cancel it. (txid: %s)"), hashTx.ToString());
            break;
        default:
            return _("Invalid status error.");
    }

    return strErrRet;
}

/**
 * Call after CreateTransaction unless you want to abort
 */
CWallet::CommitResult CWallet::CommitTransaction(CWalletTx& wtxNew, CReserveKey& reservekey, CConnman* connman)
{
    CommitResult res;
    {
        LOCK2(cs_main, cs_wallet);
        LogPrintf("%s:\n%s", __func__, wtxNew.ToString());
        res.hashTx = wtxNew.GetHash();

        if (IsZeroCoinPoWTransaction(wtxNew)) {
            CValidationState state;
            if (!AcceptToMemoryPool(mempool, state, wtxNew, false, nullptr, false, true, false)) {
                res.state = state;
                res.status = CWallet::CommitStatus::NotAccepted;
                reservekey.ReturnKey();
                LogPrintf("%s: ERROR: %s\n", __func__, res.ToString());
                return res;
            }
            reservekey.KeepKey();
            AddToWallet(wtxNew);
            res.status = CWallet::CommitStatus::OK;
            wtxNew.RelayWalletTransaction(connman);
            return res;
        }

        {
            // Take key pair from key pool so it won't be used again
            reservekey.KeepKey();

            // Add tx to wallet, because if it has change it's also ours,
            // otherwise just for transaction history.
            AddToWallet(wtxNew);

            // Notify that old coins are spent
            
            std::set<uint256> updated_hashes;
            for (const CTxIn& txin : wtxNew.vin) {
                // notify only once
                if (updated_hashes.find(txin.prevout.hash) != updated_hashes.end()) continue;

                auto it = mapWallet.find(txin.prevout.hash);
                if (it != mapWallet.end()) {
                    CWalletTx& coin = it->second;
                    coin.BindWallet(this);
                    NotifyTransactionChanged(this, txin.prevout.hash, CT_UPDATED);
                    updated_hashes.insert(txin.prevout.hash);
                }
            }
        }

        // Try ATMP. This must not fail. The transaction has already been signed and recorded.
        CValidationState state;
        if (!AcceptToMemoryPool(mempool, state, wtxNew, false, nullptr, false, true, false)) {
            res.state = state;
            // Abandon the transaction
            if (AbandonTransaction(res.hashTx)) {
                res.status = CWallet::CommitStatus::Abandoned;
                // Return the change key
                reservekey.ReturnKey();
            }

            LogPrintf("%s: ERROR: %s\n", __func__, res.ToString());
            return res;
        }

        res.status = CWallet::CommitStatus::OK;

        // Broadcast
        wtxNew.RelayWalletTransaction(connman);
    }
    return res;
}

bool CWallet::AddAccountingEntry(const CAccountingEntry& acentry, CWalletDB & pwalletdb)
{
    if (!pwalletdb.WriteAccountingEntry_Backend(acentry))
        return false;

    laccentries.push_back(acentry);
    CAccountingEntry & entry = laccentries.back();
    wtxOrdered.insert(std::make_pair(entry.nOrderPos, TxPair((CWalletTx*)0, &entry)));

    return true;
}

CAmount CWallet::GetRequiredFee(unsigned int nTxBytes)
{
    return std::max(minTxFee.GetFee(nTxBytes), ::minRelayTxFee.GetFee(nTxBytes));
}

CAmount CWallet::GetMinimumFee(unsigned int nTxBytes, unsigned int nConfirmTarget, const CTxMemPool& pool)
{
    // payTxFee is user-set "I want to pay this much"
    CAmount nFeeNeeded = payTxFee.GetFee(nTxBytes);
    // User didn't set: use -txconfirmtarget to estimate...
    if (nFeeNeeded == 0) {
        int estimateFoundTarget = (int) nConfirmTarget;
        nFeeNeeded = pool.estimateSmartFee((int) nConfirmTarget, &estimateFoundTarget).GetFee(nTxBytes);
        // ... unless we don't have enough mempool data for our desired target
        // so we make sure we're paying at least minTxFee
        if (nFeeNeeded == 0 || (unsigned int) estimateFoundTarget > nConfirmTarget)
            nFeeNeeded = std::max(nFeeNeeded, GetRequiredFee(nTxBytes));
    }
    // prevent user from paying a non-sense fee (like 1 satoshi): 0 < fee < minRelayFee
    if (nFeeNeeded < ::minRelayTxFee.GetFee(nTxBytes))
        nFeeNeeded = ::minRelayTxFee.GetFee(nTxBytes);
    // But always obey the maximum
    if (nFeeNeeded > maxTxFee)
        nFeeNeeded = maxTxFee;
    return nFeeNeeded;
}

DBErrors CWallet::LoadWallet(bool& fFirstRunRet)
{
    LOCK2(cs_main, cs_wallet);

    if (!fFileBacked)
        return DB_LOAD_OK;

    DBErrors nLoadWalletRet = CWalletDB(strWalletFile, "cr+").LoadWallet(this);
    if (nLoadWalletRet == DB_NEED_REWRITE) {
        if (CDB::Rewrite(strWalletFile, "\x04pool")) {
            // TODO: Implement spk_man->RewriteDB().
            m_spk_man->set_pre_split_keypool.clear();
            // Note: can't top-up keypool here, because wallet is locked.
            // User will be prompted to unlock wallet the next operation
            // the requires a new key.
        }
    }

    // This wallet is in its first run if all of these are empty
    fFirstRunRet = mapKeys.empty() && mapCryptedKeys.empty() && mapMasterKeys.empty() && setWatchOnly.empty() && mapScripts.empty() && mapDescriptors.empty();

    if (nLoadWalletRet != DB_LOAD_OK)
        return nLoadWalletRet;

    if (!mapDescriptors.empty()) {
        PopulateDescriptorCaches();
    }

    uiInterface.LoadWallet(this);

    return DB_LOAD_OK;
}


DBErrors CWallet::ZapWalletTx(std::vector<CWalletTx>& vWtx)
{
    if (!fFileBacked)
        return DB_LOAD_OK;
    DBErrors nZapWalletTxRet = CWalletDB(strWalletFile, "cr+").ZapWalletTx(this, vWtx);
    if (nZapWalletTxRet == DB_NEED_REWRITE) {
        if (CDB::Rewrite(strWalletFile, "\x04pool")) {
            LOCK(cs_wallet);
            m_spk_man->set_pre_split_keypool.clear();
            // Note: can't top-up keypool here, because wallet is locked.
            // User will be prompted to unlock wallet the next operation
            // that requires a new key.
        }
    }

    if (nZapWalletTxRet != DB_LOAD_OK)
        return nZapWalletTxRet;

    return DB_LOAD_OK;
}

std::string CWallet::ParseIntoAddress(const CTxDestination& dest, const std::string& purpose) {
    return EncodeDestination(dest, CChainParams::PUBKEY_ADDRESS);
}

bool CWallet::SetAddressBook(const CTxDestination& address, const std::string& strName, const std::string& strPurpose)
{
    bool fUpdated = false;
    std::string resolvedPurpose;
    {
        LOCK(cs_wallet); // mapAddressBook
        fUpdated = (mapAddressBook.count(address) > 0);
        mapAddressBook[address].name = strName;
        if (!strPurpose.empty()) /* update purpose only if requested */
            mapAddressBook[address].purpose = strPurpose;
        resolvedPurpose = mapAddressBook[address].purpose;
    }
    NotifyAddressBookChanged(this, address, strName, ::IsMine(*this, address) != ISMINE_NO,
            resolvedPurpose, (fUpdated ? CT_UPDATED : CT_NEW));
    if (!fFileBacked)
        return false;
    std::string addressStr = ParseIntoAddress(address, resolvedPurpose);
    if (!strPurpose.empty() && !CWalletDB(strWalletFile).WritePurpose(addressStr, strPurpose))
        return false;
    return CWalletDB(strWalletFile).WriteName(addressStr, strName);
}

bool CWallet::DelAddressBook(const CTxDestination& address, const CChainParams::Base58Type addrType)
{
    std::string strAddress =  EncodeDestination(address, addrType);
    std::string purpose = purposeForAddress(address);
    {
        LOCK(cs_wallet); // mapAddressBook

        if (fFileBacked) {
            // Delete destdata tuples associated with address
            for (const PAIRTYPE(std::string, std::string) & item : mapAddressBook[address].destdata) {
                CWalletDB(strWalletFile).EraseDestData(strAddress, item.first);
            }
        }
        mapAddressBook.erase(address);
    }

    NotifyAddressBookChanged(this, address, "", ::IsMine(*this, address) != ISMINE_NO, purpose, CT_DELETED);

    if (!fFileBacked)
        return false;
    CWalletDB(strWalletFile).ErasePurpose(strAddress);
    return CWalletDB(strWalletFile).EraseName(strAddress);
}

std::string CWallet::purposeForAddress(const CTxDestination& address) const
{
    {
        LOCK(cs_wallet);
        auto mi = mapAddressBook.find(address);
        if (mi != mapAddressBook.end()) {
            return mi->second.purpose;
        }
    }
    return "";
}

const std::string& CWallet::GetAccountName(const CScript& scriptPubKey) const
{
    CTxDestination address;
    if (ExtractDestination(scriptPubKey, address) && !scriptPubKey.IsUnspendable()) {
        auto mi = mapAddressBook.find(address);
        if (mi != mapAddressBook.end()) {
            return mi->second.name;
        }
    }
    // A scriptPubKey that doesn't have an entry in the address book is
    // associated with the default account ("").
    const static std::string DEFAULT_ACCOUNT_NAME;
    return DEFAULT_ACCOUNT_NAME;
}

bool CWallet::HasAddressBook(const CTxDestination& address) const
{
    LOCK(cs_wallet); // mapAddressBook
    std::map<CTxDestination, AddressBook::CAddressBookData>::const_iterator mi = mapAddressBook.find(address);
    return mi != mapAddressBook.end();
}

size_t CWallet::KeypoolCountExternalKeys()
{
    return m_spk_man->KeypoolCountExternalKeys();
}

bool CWallet::TopUpKeyPool(unsigned int kpSize)
{
    return m_spk_man->TopUp(kpSize);
}

void CWallet::KeepKey(int64_t nIndex)
{
    m_spk_man->KeepDestination(nIndex);
}

void CWallet::ReturnKey(int64_t nIndex, const bool& internal)
{
    // Return to key pool
    CTxDestination address; // This is not needed for now.
    uint8_t changeType = internal ? HDChain::ChangeType::INTERNAL : HDChain::ChangeType::EXTERNAL;
    m_spk_man->ReturnDestination(nIndex, changeType, address);
}

bool CWallet::GetKeyFromPool(CPubKey& result, const uint8_t& type)
{
    return m_spk_man->GetKeyFromPool(result, type);
}

int64_t CWallet::GetOldestKeyPoolTime()
{
    return WITH_LOCK(cs_wallet, return std::min(std::numeric_limits<int64_t>::max(), m_spk_man->GetOldestKeyPoolTime()));
}

std::map<CTxDestination, CAmount> CWallet::GetAddressBalances()
{
    std::map<CTxDestination, CAmount> balances;

    {
        LOCK(cs_wallet);
        for (const PAIRTYPE(uint256, CWalletTx)& walletEntry : mapWallet) {
            const CWalletTx* pcoin = &walletEntry.second;

            if (!IsFinalTx(*pcoin) || !pcoin->IsTrusted())
                continue;

            if (pcoin->IsCoinBase() && pcoin->GetBlocksToMaturity() > 0)
                continue;

            bool fConflicted;
            int nDepth = pcoin->GetDepthAndMempool(fConflicted);
            if (fConflicted)
                continue;
            if (nDepth < (pcoin->IsFromMe(ISMINE_ALL) ? 0 : 1))
                continue;

            for (unsigned int i = 0; i < pcoin->vout.size(); i++) {
                CTxDestination addr;
                if (!IsMine(pcoin->vout[i]))
                    continue;
                if (!ExtractDestination(pcoin->vout[i].scriptPubKey, addr))
                    continue;

                if (pcoinsTip && nDepth > 0 && !pcoinsTip->HaveCoin(COutPoint(walletEntry.first, i)))
                    continue;

                CAmount n = IsSpent(walletEntry.first, i) ? 0 : pcoin->vout[i].nValue;

                if (!balances.count(addr))
                    balances[addr] = 0;
                balances[addr] += n;
            }
        }
    }

    return balances;
}

std::set<std::set<CTxDestination> > CWallet::GetAddressGroupings()
{
    AssertLockHeld(cs_wallet); // mapWallet
    std::set<std::set<CTxDestination> > groupings;
    std::set<CTxDestination> grouping;

    for (const PAIRTYPE(uint256, CWalletTx)& walletEntry : mapWallet) {
        const CWalletTx* pcoin = &walletEntry.second;

        if (pcoin->vin.size() > 0) {
            bool any_mine = false;
            // group all input addresses with each other
            for (const CTxIn& txin : pcoin->vin) {
                CTxDestination address;
                if (!IsMine(txin)) /* If this input isn't mine, ignore it */
                    continue;
                auto itPrev = mapWallet.find(txin.prevout.hash);
                if (itPrev == mapWallet.end() || txin.prevout.n >= itPrev->second.vout.size())
                    continue;
                if (!ExtractDestination(itPrev->second.vout[txin.prevout.n].scriptPubKey, address))
                    continue;
                grouping.insert(address);
                any_mine = true;
            }

            // group change with input addresses
            if (any_mine) {
                for (const CTxOut& txout : pcoin->vout)
                    if (IsChange(txout)) {
                        CTxDestination txoutAddr;
                        if (!ExtractDestination(txout.scriptPubKey, txoutAddr))
                            continue;
                        grouping.insert(txoutAddr);
                    }
            }
            if (grouping.size() > 0) {
                groupings.insert(grouping);
                grouping.clear();
            }
        }

        // group lone addrs by themselves
        for (unsigned int i = 0; i < pcoin->vout.size(); i++)
            if (IsMine(pcoin->vout[i])) {
                CTxDestination address;
                if (!ExtractDestination(pcoin->vout[i].scriptPubKey, address))
                    continue;
                grouping.insert(address);
                groupings.insert(grouping);
                grouping.clear();
            }
    }

    std::set<std::set<CTxDestination>*> uniqueGroupings;        // a set of pointers to groups of addresses
    std::map<CTxDestination, std::set<CTxDestination>*> setmap; // map addresses to the unique group containing it
    for (std::set<CTxDestination> grouping : groupings) {
        // make a set of all the groups hit by this new group
        std::set<std::set<CTxDestination>*> hits;
        std::map<CTxDestination, std::set<CTxDestination>*>::iterator it;
        for (CTxDestination address : grouping)
            if ((it = setmap.find(address)) != setmap.end())
                hits.insert((*it).second);

        // merge all hit groups into a new single group and delete old groups
        std::set<CTxDestination>* merged = new std::set<CTxDestination>(grouping);
        for (std::set<CTxDestination>* hit : hits) {
            merged->insert(hit->begin(), hit->end());
            uniqueGroupings.erase(hit);
            delete hit;
        }
        uniqueGroupings.insert(merged);

        // update setmap
        for (CTxDestination element : *merged)
            setmap[element] = merged;
    }

    std::set<std::set<CTxDestination> > ret;
    for (std::set<CTxDestination>* uniqueGrouping : uniqueGroupings) {
        ret.insert(*uniqueGrouping);
        delete uniqueGrouping;
    }

    return ret;
}

void CWallet::DeleteLabel(const std::string &label)
{
    CWalletDB walletdb(strWalletFile);
    walletdb.EraseAccount(label);
}

std::set<CTxDestination> CWallet::GetLabelAddresses(const std::string& label) const
{
    LOCK(cs_wallet);
    std::set<CTxDestination> result;
    for (const std::pair<CTxDestination, AddressBook::CAddressBookData>& item : mapAddressBook) {
        const CTxDestination& address = item.first;
        const std::string& strName = item.second.name;
        if (strName == label)
            result.insert(address);
    }
    return result;
}

bool CReserveKey::GetReservedKey(CPubKey& pubkey, bool _internal)
{

    ScriptPubKeyMan* m_spk_man = pwallet->GetScriptPubKeyMan();
    if (!m_spk_man) {
        return false;
    }

    if (nIndex == -1) {

        // Fill the pool if needed
        m_spk_man->TopUp();
        internal = _internal;

        // Modify this for Staking addresses support if needed.
        uint8_t changeType = internal ? HDChain::ChangeType::INTERNAL : HDChain::ChangeType::EXTERNAL;
        CKeyPool keypool;
        if (!m_spk_man->GetReservedKey(changeType, nIndex, keypool))
            return false;

        if (nIndex != -1)
            vchPubKey = keypool.vchPubKey;
        else {
            return false;
        }
    }
    assert(vchPubKey.IsValid());
    pubkey = vchPubKey;
    return true;
}

void CReserveKey::KeepKey()
{
    if (nIndex != -1)
        pwallet->KeepKey(nIndex);
    nIndex = -1;
    vchPubKey = CPubKey();
}

void CReserveKey::ReturnKey()
{
    if (nIndex != -1)
        pwallet->ReturnKey(nIndex, internal);
    nIndex = -1;
    vchPubKey = CPubKey();
}

bool CWallet::UpdatedTransaction(const uint256& hashTx)
{
    {
        LOCK(cs_wallet);
        // Only notify UI if this transaction is in this wallet
        std::map<uint256, CWalletTx>::const_iterator mi = mapWallet.find(hashTx);
        if (mi != mapWallet.end()) {
            NotifyTransactionChanged(this, hashTx, CT_UPDATED);
            return true;
        }
    }
    return false;
}

void CWallet::LockCoin(const COutPoint& output)
{
    AssertLockHeld(cs_wallet); // setLockedCoins
    setLockedCoins.insert(output);
}

void CWallet::UnlockCoin(const COutPoint& output)
{
    AssertLockHeld(cs_wallet); // setLockedCoins
    setLockedCoins.erase(output);
}

void CWallet::UnlockAllCoins()
{
    AssertLockHeld(cs_wallet); // setLockedCoins
    setLockedCoins.clear();
}

bool CWallet::IsLockedCoin(const uint256& hash, unsigned int n) const
{
    AssertLockHeld(cs_wallet); // setLockedCoins
    const COutPoint outpt(hash, n);

    return (setLockedCoins.count(outpt) > 0);
}

void CWallet::ListLockedCoins(std::vector<COutPoint>& vOutpts)
{
    AssertLockHeld(cs_wallet); // setLockedCoins
    for (std::set<COutPoint>::iterator it = setLockedCoins.begin();
         it != setLockedCoins.end(); it++) {
        COutPoint outpt = (*it);
        vOutpts.push_back(outpt);
    }
}

/** @} */ // end of Actions

class CAffectedKeysVisitor : public boost::static_visitor<void>
{
private:
    const CKeyStore& keystore;
    std::vector<CKeyID>& vKeys;

public:
    CAffectedKeysVisitor(const CKeyStore& keystoreIn, std::vector<CKeyID>& vKeysIn) : keystore(keystoreIn), vKeys(vKeysIn) {}

    void Process(const CScript& script)
    {
        txnouttype type;
        std::vector<CTxDestination> vDest;
        int nRequired;
        if (ExtractDestinations(script, type, vDest, nRequired)) {
            for (const CTxDestination& dest : vDest)
                boost::apply_visitor(*this, dest);
        }
    }

    void operator()(const CKeyID& keyId)
    {
        if (keystore.HaveKey(keyId))
            vKeys.push_back(keyId);
    }

    void operator()(const CScriptID& scriptId)
    {
        CScript script;
        if (keystore.GetCScript(scriptId, script))
            Process(script);
    }

    void operator()(const WitnessV0KeyHash& id)
    {
        CKeyID keyId(id);
        if (keystore.HaveKey(keyId))
            vKeys.push_back(keyId);
    }

    void operator()(const WitnessV0ScriptHash& id)
    {
        CScript subscript;
        if (keystore.GetWitnessScript(uint256(id), subscript))
            Process(subscript);
    }

    void operator()(const WitnessV1Taproot& taproot)
    {
        std::set<CKeyID> setAddress;
        keystore.GetKeys(setAddress);
        for (const CKeyID& keyId : setAddress) {
            CPubKey pubkey;
            if (keystore.GetPubKey(keyId, pubkey)) {
                CXOnlyPubKey xonly(pubkey);
                if (xonly == taproot) {
                    vKeys.push_back(keyId);
                    break;
                }
            }
        }
    }

    void operator()(const WitnessUnknown& id) {}

    void operator()(const CNoDestination& none) {}
};

std::vector<CKeyID> CWallet::GetAffectedKeys(const CScript& spk)
{
    std::vector<CKeyID> ret;
    std::vector<CKeyID> vAffected;
    CAffectedKeysVisitor(*this, vAffected).Process(spk);
    for (const CKeyID& keyid : vAffected) {
        ret.push_back(keyid);
    }
    return ret;
}


void CWallet::GetKeyBirthTimes(std::map<CKeyID, int64_t>& mapKeyBirth) const
{
    AssertLockHeld(cs_wallet); // mapKeyMetadata
    mapKeyBirth.clear();

    // get birth times for keys with metadata
    for (std::map<CKeyID, CKeyMetadata>::const_iterator it = mapKeyMetadata.begin(); it != mapKeyMetadata.end(); it++)
        if (it->second.nCreateTime)
            mapKeyBirth[it->first] = it->second.nCreateTime;

    // map in which we'll infer heights of other keys
    CBlockIndex* pindexMax = chainActive[std::max(0, chainActive.Height() - 144)]; // the tip can be reorganised; use a 144-block safety margin
    std::map<CKeyID, CBlockIndex*> mapKeyFirstBlock;
    std::set<CKeyID> setKeys;
    GetKeys(setKeys);
    for (const CKeyID& keyid : setKeys) {
        if (mapKeyBirth.count(keyid) == 0)
            mapKeyFirstBlock[keyid] = pindexMax;
    }
    setKeys.clear();

    // if there are no such keys, we're done
    if (mapKeyFirstBlock.empty())
        return;

    // find first block that affects those keys, if there are any left
    std::vector<CKeyID> vAffected;
    for (std::map<uint256, CWalletTx>::const_iterator it = mapWallet.begin(); it != mapWallet.end(); it++) {
        // iterate over all wallet transactions...
        const CWalletTx& wtx = (*it).second;
        BlockMap::const_iterator blit = mapBlockIndex.find(wtx.hashBlock);
        if (blit != mapBlockIndex.end() && chainActive.Contains(blit->second)) {
            // ... which are already in a block
            int nHeight = blit->second->nHeight;
            for (const CTxOut& txout : wtx.vout) {
                // iterate over all their outputs
                CAffectedKeysVisitor(*this, vAffected).Process(txout.scriptPubKey);
                for (const CKeyID& keyid : vAffected) {
                    // ... and all their affected keys
                    std::map<CKeyID, CBlockIndex*>::iterator rit = mapKeyFirstBlock.find(keyid);
                    if (rit != mapKeyFirstBlock.end() && nHeight < rit->second->nHeight)
                        rit->second = blit->second;
                }
                vAffected.clear();
            }
        }
    }

    // Extract block timestamps for those keys
    for (std::map<CKeyID, CBlockIndex*>::const_iterator it = mapKeyFirstBlock.begin(); it != mapKeyFirstBlock.end(); it++)
        mapKeyBirth[it->first] = it->second->GetBlockTime() - 7200; // block times can be 2h off
}

bool CWallet::AddDestData(const CTxDestination& dest, const std::string& key, const std::string& value)
{
    if (!IsValidDestination(dest))
        return false;

    mapAddressBook[dest].destdata.insert(std::make_pair(key, value));
    if (!fFileBacked)
        return true;
    return CWalletDB(strWalletFile).WriteDestData(EncodeDestination(dest), key, value);
}

bool CWallet::EraseDestData(const CTxDestination& dest, const std::string& key)
{
    if (!mapAddressBook[dest].destdata.erase(key))
        return false;
    if (!fFileBacked)
        return true;
    return CWalletDB(strWalletFile).EraseDestData(EncodeDestination(dest), key);
}

bool CWallet::LoadDestData(const CTxDestination& dest, const std::string& key, const std::string& value)
{
    mapAddressBook[dest].destdata.insert(std::make_pair(key, value));
    return true;
}

void CWallet::AutoCombineDust(CConnman* connman)
{
    LOCK2(cs_main, cs_wallet);
    const CBlockIndex* tip = chainActive.Tip();
    if (!tip || tip->nTime < (GetAdjustedTime() - 300) || IsLocked() || fWalletUnlockStaking) {
        return;
    }

    std::map<CTxDestination, std::vector<COutput> > mapCoinsByAddress = AvailableCoinsByAddress(true, nAutoCombineThreshold * COIN);

    //coins are sectioned by address. This combination code only wants to combine inputs that belong to the same address
    for (std::map<CTxDestination, std::vector<COutput> >::iterator it = mapCoinsByAddress.begin(); it != mapCoinsByAddress.end(); it++) {
        std::vector<COutput> vCoins, vRewardCoins;
        bool maxSize = false;
        vCoins = it->second;

        // We don't want the tx to be refused for being too large
        // we use 50 bytes as a base tx size (2 output: 2*34 + overhead: 10 -> 90 to be certain)
        unsigned int txSizeEstimate = 90;

        //find masternode rewards that need to be combined
        CCoinControl coinControl;
        CAmount nTotalRewardsValue = 0;
        for (const COutput& out : vCoins) {
            if (!out.fSpendable)
                continue;
            //no coins should get this far if they dont have proper maturity, this is double checking
            if (out.tx->IsCoinStake() && out.tx->GetDepthInMainChain() < Params().GetConsensus().nCoinbaseMaturity + 1)
                continue;

            COutPoint outpt(out.tx->GetHash(), out.i);
            coinControl.Select(outpt);
            vRewardCoins.push_back(out);
            nTotalRewardsValue += out.Value();

            // Combine to the threshold and not way above
            if (nTotalRewardsValue > nAutoCombineThreshold * COIN)
                break;

            // Around 180 bytes per input. We use 190 to be certain
            txSizeEstimate += 190;
            if (txSizeEstimate >= MAX_STANDARD_TX_SIZE - 200) {
                maxSize = true;
                break;
            }
        }

        //if no inputs found then return
        if (!coinControl.HasSelected())
            continue;

        //we cannot combine one coin with itself
        if (vRewardCoins.size() <= 1)
            continue;

        std::vector<CRecipient> vecSend;
        CScript scriptPubKey = GetScriptForDestination(it->first);
        vecSend.emplace_back(scriptPubKey, nTotalRewardsValue, false);

        //Send change to same address
        CTxDestination destMyAddress;
        if (!ExtractDestination(scriptPubKey, destMyAddress)) {
            LogPrintf("AutoCombineDust: failed to extract destination\n");
            continue;
        }
        coinControl.destChange = destMyAddress;

        // Create the transaction and commit it to the network
        CWalletTx wtx;
        CReserveKey keyChange(this); // this change address does not end up being used, because change is returned with coin control switch
        std::string strErr;
        CAmount nFeeRet = 0;
        int nChangePosInOut = -1;

        // 10% safety margin to avoid "Insufficient funds" errors
        vecSend[0].nAmount = nTotalRewardsValue - (nTotalRewardsValue / 10);

        if (!CreateTransaction(vecSend, wtx, keyChange, nFeeRet, nChangePosInOut, strErr, &coinControl, ALL_COINS, true, CAmount(0))) {
            LogPrintf("AutoCombineDust createtransaction failed, reason: %s\n", strErr);
            continue;
        }

        //we don't combine below the threshold unless the fees are 0 to avoid paying fees over fees over fees
        if (!maxSize && nTotalRewardsValue < nAutoCombineThreshold * COIN && nFeeRet > 0)
            continue;

        const CWallet::CommitResult& res = CommitTransaction(wtx, keyChange, connman);
        if (res.status != CWallet::CommitStatus::OK) {
            LogPrintf("AutoCombineDust transaction commit failed\n");
            continue;
        }

        LogPrintf("AutoCombineDust sent transaction\n");
    }
}

std::string CWallet::GetWalletHelpString(bool showDebug)
{
    std::string strUsage = HelpMessageGroup(_("Wallet options:"));
    strUsage += HelpMessageOpt("-addresstype=<type>", _("What type of addresses to use (\"legacy\", \"p2sh-segwit\", \"bech32\", or \"bech32m\", default: \"legacy\")"));
    strUsage += HelpMessageOpt("-backuppath=<dir|file>", _("Specify custom backup path to add a copy of any wallet backup. If set as dir, every backup generates a timestamped file. If set as file, will rewrite to that file every backup."));
    strUsage += HelpMessageOpt("-changetype=<type>", _("What type of change to use (\"legacy\", \"p2sh-segwit\", \"bech32\", or \"bech32m\", default: fallback to -addresstype)"));
    strUsage += HelpMessageOpt("-signer=<cmd>", _("External signing tool, see doc/external-signer.md"));
    strUsage += HelpMessageOpt("-createwalletbackups=<n>", strprintf(_("Number of automatic wallet backups (default: %d)"), DEFAULT_CREATEWALLETBACKUPS));
    strUsage += HelpMessageOpt("-custombackupthreshold=<n>", strprintf(_("Number of custom location backups to retain (default: %d)"), DEFAULT_CUSTOMBACKUPTHRESHOLD));
    strUsage += HelpMessageOpt("-disablewallet", _("Do not load the wallet and disable wallet RPC calls"));
    strUsage += HelpMessageOpt("-keypool=<n>", strprintf(_("Set key pool size to <n> (default: %u)"), DEFAULT_KEYPOOL_SIZE));
    strUsage += HelpMessageOpt("-legacywallet", _("On first run, create a legacy wallet instead of a HD wallet"));
    strUsage += HelpMessageOpt("-maxtxfee=<amt>", strprintf(_("Maximum total fees to use in a single wallet transaction, setting too low may abort large transactions (default: %s)"), FormatMoney(maxTxFee)));
    strUsage += HelpMessageOpt("-mintxfee=<amt>", strprintf(_("Fees (in %s/Kb) smaller than this are considered zero fee for transaction creation (default: %s)"), CURRENCY_UNIT, FormatMoney(CWallet::minTxFee.GetFeePerK())));
    strUsage += HelpMessageOpt("-paytxfee=<amt>", strprintf(_("Fee (in %s/kB) to add to transactions you send (default: %s)"), CURRENCY_UNIT, FormatMoney(payTxFee.GetFeePerK())));
    strUsage += HelpMessageOpt("-rescan", _("Rescan the block chain for missing wallet transactions") + " " + _("on startup"));
    strUsage += HelpMessageOpt("-salvagewallet", _("Attempt to recover private keys from a corrupt wallet file") + " " + _("on startup"));
    strUsage += HelpMessageOpt("-sendfreetransactions", strprintf(_("Send transactions as zero-fee transactions if possible (default: %u)"), DEFAULT_SEND_FREE_TRANSACTIONS));
    strUsage += HelpMessageOpt("-txconfirmtarget=<n>", strprintf(_("If paytxfee is not set, include enough fee so transactions begin confirmation on average within n blocks (default: %u)"), 1));
    strUsage += HelpMessageOpt("-upgradewallet", _("Upgrade wallet to latest format") + " " + _("on startup"));
    strUsage += HelpMessageOpt("-wallet=<file>", _("Specify wallet file or name (may be specified multiple times, default: wallet.dat)"));
    strUsage += HelpMessageOpt("-walletdir=<dir>", _("Specify directory to hold wallets (default: <datadir>/wallets if exists or <datadir>)"));
    strUsage += HelpMessageOpt("-walletnotify=<cmd>", _("Execute command when a wallet transaction changes (%s in cmd is replaced by TxID)"));
    strUsage += HelpMessageOpt("-walletrbf", strprintf(_("Send transactions with full-RBF opt-in signaling (BIP-125, default: %u)"), DEFAULT_WALLET_RBF ? 1 : 0));
    strUsage += HelpMessageOpt("-zapwallettxes=<mode>", _("Delete all wallet transactions and only recover those parts of the blockchain through -rescan on startup") +
        " " + _("(1 = keep tx meta data e.g. account owner and payment request information, 2 = drop tx meta data)"));
    strUsage += HelpMessageGroup(_("Mining/Staking options:"));
    strUsage += HelpMessageOpt("-gen", strprintf(_("Generate coins (default: %u)"), DEFAULT_GENERATE));
    strUsage += HelpMessageOpt("-genproclimit=<n>", strprintf(_("Set the number of threads for coin generation if enabled (-1 = all cores, default: %d)"), DEFAULT_GENERATE_PROCLIMIT));
    strUsage += HelpMessageOpt("-minstakesplit=<amt>", strprintf(_("Minimum positive amount (in KRISTA) allowed by GUI and RPC for the stake split threshold (default: %s)"), FormatMoney(DEFAULT_MIN_STAKE_SPLIT_THRESHOLD)));
    strUsage += HelpMessageOpt("-staking=<n>", strprintf(_("Enable staking functionality (0-1, default: %u)"), DEFAULT_STAKING));
    if (showDebug) {
        strUsage += HelpMessageGroup(_("Wallet debugging/testing options:"));
        strUsage += HelpMessageOpt("-dblogsize=<n>", strprintf(_("Flush database activity from memory pool to disk log every <n> megabytes (default: %u)"), DEFAULT_WALLET_DBLOGSIZE));
        strUsage += HelpMessageOpt("-flushwallet", strprintf(_("Run a thread to flush wallet periodically (default: %u)"), DEFAULT_FLUSHWALLET));
        strUsage += HelpMessageOpt("-printcoinstake", _("Display verbose coin stake messages in the debug.log file."));
        strUsage += HelpMessageOpt("-printstakemodifier", _("Display the stake modifier calculations in the debug.log file."));
        strUsage += HelpMessageOpt("-privdb", strprintf(_("Sets the DB_PRIVATE flag in the wallet db environment (default: %u)"), DEFAULT_WALLET_PRIVDB));
    }

    return strUsage;
}

CWallet* CWallet::CreateWalletFromFile(const std::string walletFile)
{
    // needed to restore wallet transaction meta data after -zapwallettxes
    std::vector<CWalletTx> vWtx;

    if (GetBoolArg("-zapwallettxes", false)) {
        uiInterface.InitMessage(_("Zapping all transactions from wallet..."));

        CWallet *tempWallet = new CWallet(walletFile);
        DBErrors nZapWalletRet = tempWallet->ZapWalletTx(vWtx);
        if (nZapWalletRet != DB_LOAD_OK) {
            UIError(strprintf(_("Error loading %s: Wallet corrupted"), walletFile));
            return nullptr;
        }

        delete tempWallet;
        tempWallet = nullptr;
    }

    uiInterface.InitMessage(_("Loading wallet..."));
    fVerifyingBlocks = true;

    int64_t nStart = GetTimeMillis();
    bool fFirstRun = true;
    CWallet *walletInstance = new CWallet(walletFile);
    DBErrors nLoadWalletRet = walletInstance->LoadWallet(fFirstRun);
    if (nLoadWalletRet != DB_LOAD_OK) {
        if (nLoadWalletRet == DB_CORRUPT) {
            UIError(strprintf(_("Error loading %s: Wallet corrupted"), walletFile));
            return nullptr;
        } else if (nLoadWalletRet == DB_NONCRITICAL_ERROR) {
            UIWarning(strprintf(_("Warning: error reading %s! All keys read correctly, but transaction data"
                         " or address book entries might be missing or incorrect."), walletFile));
        } else if (nLoadWalletRet == DB_TOO_NEW) {
            UIError(strprintf(_("Error loading %s: Wallet requires newer version of KristaTech"), walletFile));
            return nullptr;
        } else if (nLoadWalletRet == DB_NEED_REWRITE) {
            UIError(_("Wallet needed to be rewritten: restart KristaTech to complete"));
            return nullptr;
        } else {
            UIError(strprintf(_("Error loading %s\n"), walletFile));
            return nullptr;
        }
    }

    // check minimum stake split threshold
    if (walletInstance->nStakeSplitThreshold && walletInstance->nStakeSplitThreshold < CWallet::minStakeSplitThreshold) {
        LogPrintf("WARNING: stake split threshold value %s too low. Restoring to minimum value %s.\n",
                FormatMoney(walletInstance->nStakeSplitThreshold), FormatMoney(CWallet::minStakeSplitThreshold));
        walletInstance->nStakeSplitThreshold = CWallet::minStakeSplitThreshold;
    }

    int prev_version = walletInstance->GetVersion();

    // Forced upgrade
    const bool fLegacyWallet = GetBoolArg("-legacywallet", false);
    if (GetBoolArg("-upgradewallet", fFirstRun && !fLegacyWallet)) {
        if (prev_version <= FEATURE_PRE_KRISTATECH && walletInstance->IsLocked()) {
            // Cannot upgrade a locked wallet
            UIError("Cannot upgrade a locked wallet.");
            return nullptr;
        }

        int nMaxVersion = GetArg("-upgradewallet", 0);
        if (nMaxVersion == 0) // the -upgradewallet without argument case
        {
            WalletFeature features = FEATURE_PRE_SPLIT_KEYPOOL;

            LogPrintf("Performing wallet upgrade to %i\n", features);
            nMaxVersion = features;
            walletInstance->SetMinVersion(features); // permanently upgrade the wallet immediately
        } else
            LogPrintf("Allowing wallet upgrade up to %i\n", nMaxVersion);
        if (nMaxVersion < walletInstance->GetVersion()) {
            UIError("Cannot downgrade wallet\n");
            return nullptr;
        }
        walletInstance->SetMaxVersion(nMaxVersion);
    }

    // Upgrade to HD only if explicit upgrade was requested
    if (GetBoolArg("-upgradewallet", false)) {
        std::string upgradeError;
        if (!walletInstance->Upgrade(upgradeError, prev_version)) {
            UIError(upgradeError);
            return nullptr;
        }
    }

    if (fFirstRun) {
        if (!fLegacyWallet) {
            // Create new HD Wallet
            LogPrintf("Creating HD Wallet\n");

            WalletFeature features = FEATURE_PRE_SPLIT_KEYPOOL;

            // Ensure this wallet can only be opened by clients supporting HD.
            walletInstance->SetMinVersion(features);
            walletInstance->SetupSPKM();
        } else {
            if (!Params().IsRegTestNet()) {
                UIError("Legacy wallets can only be created on RegTest.");
                return nullptr;
            }
            // Create legacy wallet
            LogPrintf("Creating Pre-HD Wallet\n");
            walletInstance->SetMaxVersion(FEATURE_PRE_KRISTATECH);
        }

        // Top up the keypool
        if (!walletInstance->TopUpKeyPool()) {
            // Error generating keys
            UIError("Unable to generate initial key!");
            return nullptr;
        }

        walletInstance->SetBestChain(chainActive.GetLocator());
    }

    {
        LOCK(walletInstance->cs_wallet);

        if(walletInstance->GetECommerceKeyPoolSize() == 0) {
            walletInstance->TopUpKeyPool();
        }
    }

    LogPrintf("Wallet completed loading in %15dms\n", GetTimeMillis() - nStart);

    RegisterValidationInterface(walletInstance);

    CBlockIndex* pindexRescan = chainActive.Tip();
    if (GetBoolArg("-rescan", false))
        pindexRescan = chainActive.Genesis();
    else {
        CWalletDB walletdb(walletFile);
        CBlockLocator locator;
        if (walletdb.ReadBestBlock(locator))
            pindexRescan = FindForkInGlobalIndex(chainActive, locator);
        else
            pindexRescan = chainActive.Genesis();
    }
    if (chainActive.Tip() && chainActive.Tip() != pindexRescan) {
        if (fHavePruned || fAssumeUtxoLoaded) {
            CBlockIndex* pFirstScan = (GetBoolArg("-rescan", false) || !pindexRescan || pindexRescan == chainActive.Genesis())
                ? chainActive.Genesis()
                : chainActive.Next(pindexRescan);
            if (pFirstScan && !(pFirstScan->nStatus & BLOCK_HAVE_DATA)) {
                UIError(_("Historical blocks are missing in pruned or AssumeUTXO mode and are required for wallet rescan."));
                return nullptr;
            }
        }
        uiInterface.InitMessage(_("Rescanning..."));
        LogPrintf("Rescanning last %i blocks (from block %i)...\n", chainActive.Height() - pindexRescan->nHeight, pindexRescan->nHeight);
        const int64_t nWalletRescanTime = GetTimeMillis();
        if (walletInstance->ScanForWalletTransactions(pindexRescan, true, true) == -1) {
            UIError(_("Shutdown requested over the txs scan. Exiting."));
            return nullptr;
        }
        LogPrintf("Rescan completed in %15dms\n", GetTimeMillis() - nWalletRescanTime);
        walletInstance->SetBestChain(chainActive.GetLocator());
        CWalletDB::IncrementUpdateCounter();

        // Restore wallet transaction metadata after -zapwallettxes=1
        if (GetBoolArg("-zapwallettxes", false) && GetArg("-zapwallettxes", "1") != "2") {
            CWalletDB walletdb(walletFile);
            for (const CWalletTx& wtxOld : vWtx) {
                uint256 hash = wtxOld.GetHash();
                std::map<uint256, CWalletTx>::iterator mi = walletInstance->mapWallet.find(hash);
                if (mi != walletInstance->mapWallet.end()) {
                    const CWalletTx* copyFrom = &wtxOld;
                    CWalletTx* copyTo = &mi->second;
                    copyTo->mapValue = copyFrom->mapValue;
                    copyTo->vOrderForm = copyFrom->vOrderForm;
                    copyTo->nTimeReceived = copyFrom->nTimeReceived;
                    copyTo->nTimeSmart = copyFrom->nTimeSmart;
                    copyTo->fFromMe = copyFrom->fFromMe;
                    copyTo->strFromAccount = copyFrom->strFromAccount;
                    copyTo->nOrderPos = copyFrom->nOrderPos;
                    walletdb.WriteTx(*copyTo);
                }
            }
        }
    }
    if (GetBoolArg("-zapwallettxes", false)) {
        const bool fDropAllMeta = (GetArg("-zapwallettxes", "1") == "2");
        if (fDropAllMeta || (chainActive.Tip() && chainActive.Height() > 0)) {
            const size_t nPrunedMnMeta = walletInstance->PruneStaleMasternodeMeta(fDropAllMeta);
            if (nPrunedMnMeta > 0) {
                LogPrintf("ZapWalletTx: Pruned %u stale masternode metadata record(s) (dropAll=%d)\n",
                          static_cast<unsigned int>(nPrunedMnMeta), fDropAllMeta ? 1 : 0);
            }
        }
    }
    fVerifyingBlocks = false;

    return walletInstance;
}

bool CWallet::InitLoadWallet()
{
    if (GetBoolArg("-disablewallet", DEFAULT_DISABLE_WALLET)) {
        pwalletMain = nullptr;
        LogPrintf("Wallet disabled!\n");
        return true;
    }

    const bool fExplicitWallet = mapMultiArgs.count("-wallet") && !mapMultiArgs["-wallet"].empty();
    std::vector<std::string> vWalletArgs = fExplicitWallet
        ? mapMultiArgs["-wallet"]
        : std::vector<std::string>{DEFAULT_WALLET_DAT};

    fs::path walletDir = WalletManager::GetWalletDir();
    for (size_t i = 0; i < vWalletArgs.size(); ++i) {
        const std::string& rawArg = vWalletArgs[i];
        fs::path absPath;
        std::string dbKey;
        std::string err;
        if (!WalletManager::ResolveWalletPathForLoad(rawArg, absPath, dbKey, err)) {
            dbKey = rawArg;
            if (!walletDir.empty() && walletDir != GetDataDir().lexically_normal()) {
                absPath = (walletDir / rawArg).lexically_normal();
                dbKey = absPath.string();
            } else {
                absPath = ResolveWalletDBPath(dbKey);
            }
        }

        if (fs::exists(absPath) && fs::file_size(absPath) > 0) {
            const WalletDBFormat fmt = DetectWalletDBFormat(absPath);
            if (fmt == WalletDBFormat::SQLITE) {
                g_sqlitedb.RegisterBackend(dbKey, WalletDBBackend::SQLITE);
            } else if (fmt == WalletDBFormat::BDB) {
                g_sqlitedb.RegisterBackend(dbKey, WalletDBBackend::BDB);
            }
        } else if (!bitdb.IsMock()) {
            g_sqlitedb.RegisterBackend(
                dbKey,
                GetBoolArg("-legacywallet", false) ? WalletDBBackend::BDB : WalletDBBackend::SQLITE);
        }

        CWallet* const pwalletRaw = CreateWalletFromFile(dbKey);
        if (!pwalletRaw) {
            g_wallet_manager.UnloadAllWallets();
            return false;
        }
        pwalletRaw->SetName(fExplicitWallet ? rawArg : "");
        std::shared_ptr<CWallet> pwallet(pwalletRaw);
        g_wallet_manager.AddWallet(pwallet);
    }

    return true;
}

std::atomic<bool> CWallet::fFlushThreadRunning(false);

void CWallet::postInitProcess(boost::thread_group& threadGroup)
{
    // Add wallet transactions that aren't already in a block to mapTransactions
    ReacceptWalletTransactions(/*fFirstLoad*/true);

    // Run a thread to flush wallet periodically
    if (!CWallet::fFlushThreadRunning.exchange(true)) {
        threadGroup.create_thread(ThreadFlushWalletDB);
    }
}

CKeyPool::CKeyPool()
{
    nTime = GetTime();
    type = HDChain::ChangeType::EXTERNAL;
    m_pre_split = false;
}

CKeyPool::CKeyPool(const CPubKey& vchPubKeyIn, const uint8_t& _type)
{
    nTime = GetTime();
    vchPubKey = vchPubKeyIn;
    type = _type;
    m_pre_split = false;
}

CWalletKey::CWalletKey(int64_t nExpires)
{
    nTimeCreated = (nExpires ? GetTime() : 0);
    nTimeExpires = nExpires;
}

void CMerkleTx::SetMerkleBranch(const CBlockIndex* pindex, int posInBlock)
{
    // Update the tx's hashBlock
    hashBlock = pindex->GetBlockHash();

    // set the position of the transaction in the block
    nIndex = posInBlock;
}

int CMerkleTx::GetDepthInMainChain(bool enableIX) const
{
    const CBlockIndex* pindexRet;
    return GetDepthInMainChain(pindexRet, enableIX);
}

int CMerkleTx::GetDepthInMainChain(const CBlockIndex*& pindexRet, bool enableIX) const
{
    if (hashUnset())
        return 0;
    AssertLockHeld(cs_main);
    int nResult;

    // Find the block it claims to be in
    BlockMap::iterator mi = mapBlockIndex.find(hashBlock);
    if (mi == mapBlockIndex.end()) {
        nResult = 0;
    } else {
        CBlockIndex* pindex = (*mi).second;
        if (!pindex || !chainActive.Contains(pindex)) {
            nResult = 0;
        } else {
            pindexRet = pindex;
            nResult = ((nIndex == -1) ? (-1) : 1) * (chainActive.Height() - pindex->nHeight + 1);
        }
    }

    return nResult;
}

int CMerkleTx::GetBlocksToMaturity() const
{
    LOCK(cs_main);
    if (!(IsCoinBase() || IsCoinStake()))
        return 0;
    return std::max(0, (Params().GetConsensus().nCoinbaseMaturity + 1) - GetDepthInMainChain());
}

bool CMerkleTx::IsInMainChain() const
{
    return GetDepthInMainChain(false) > 0;
}

bool CMerkleTx::IsInMainChainImmature() const
{
    if (!IsCoinBase() && !IsCoinStake()) return false;
    const int depth = GetDepthInMainChain(false);
    return (depth > 0 && depth <= Params().GetConsensus().nCoinbaseMaturity);
}


bool CMerkleTx::AcceptToMemoryPool(bool fLimitFree, bool fRejectInsaneFee, bool ignoreFees)
{
    CValidationState state;
    bool fAccepted = ::AcceptToMemoryPool(mempool, state, *this, fLimitFree, nullptr, false, fRejectInsaneFee, ignoreFees);
    if (!fAccepted)
        LogPrintf("%s : %s\n", __func__, state.GetRejectReason());
    return fAccepted;
}

std::string CWallet::GetUniqueWalletBackupName() const
{
    const std::string base = fs::path(strWalletFile).filename().string();
    return strprintf("%s%s", base.empty() ? DEFAULT_WALLET_DAT : base, DateTimeStrFormat(".%Y-%m-%d-%H-%M", GetTime()));
}

bool CWallet::SetWalletFlag(uint64_t flag)
{
    LOCK(cs_wallet);
    m_wallet_flags |= flag;
    if (fFileBacked) {
        return CWalletDB(strWalletFile).WriteWalletFlags(m_wallet_flags);
    }
    return true;
}

bool CWallet::UnsetWalletFlag(uint64_t flag)
{
    LOCK(cs_wallet);
    m_wallet_flags &= ~flag;
    if (fFileBacked) {
        return CWalletDB(strWalletFile).WriteWalletFlags(m_wallet_flags);
    }
    return true;
}

std::string CWallet::GetDBFormatName() const
{
    if (g_sqlitedb.IsSQLiteWallet(strWalletFile)) {
        return "sqlite";
    }
    return "bdb";
}

CWallet::CWallet()
{
    SetNull();
}

CWallet::CWallet(std::string strWalletFileIn)
{
    SetNull();

    strWalletFile = strWalletFileIn;
    fFileBacked = true;
}

CWallet::~CWallet()
{
    delete pwalletdbEncryption;
    delete pStakerStatus;
}

void CWallet::SetNull()
{
    nWalletVersion = FEATURE_BASE;
    nWalletMaxVersion = FEATURE_BASE;
    fFileBacked = false;
    m_wallet_flags = 0;
    m_nWalletUnlockTime = 0;
    nMasterKeyMaxID = 0;
    pwalletdbEncryption = NULL;
    nOrderPosNext = 0;
    nNextResend = 0;
    nLastResend = 0;
    nTimeFirstKey = 0;
    fWalletUnlockStaking = false;

    // Staker status (last hashed block and time)
    if (pStakerStatus) {
        pStakerStatus->SetNull();
    } else {
        pStakerStatus = new CStakerStatus();
    }
    // Stake split threshold
    nStakeSplitThreshold = DEFAULT_STAKE_SPLIT_THRESHOLD;

    // User-defined fee KRISTA/kb
    fUseCustomFee = false;
    nCustomFee = CWallet::minTxFee.GetFeePerK();

    //Auto Combine Dust
    fCombineDust = false;
    nAutoCombineThreshold = 0;

    mapMasternodeMeta.clear();
    m_sp_meta.SetNull();
    mapSPLabels.clear();
    mapDescriptors.clear();
    mapDescriptorExtKeys.clear();
    mapCryptedDescriptorExtKeys.clear();
    setLegacyUnencryptedDescExtKeys.clear();
}

bool CWallet::CanSupportFeature(enum WalletFeature wf)
{
    AssertLockHeld(cs_wallet);
    return nWalletMaxVersion >= wf;
}

bool CWallet::LoadMinVersion(int nVersion)
{
    AssertLockHeld(cs_wallet);
    nWalletVersion = nVersion;
    nWalletMaxVersion = std::max(nWalletMaxVersion, nVersion);
    return true;
}

isminetype CWallet::IsMine(const CTxOut& txout) const
{
    return ::IsMine(*this, txout.scriptPubKey);
}

CAmount CWallet::GetCredit(const CTxOut& txout, const isminefilter& filter) const
{
    if (!Params().GetConsensus().MoneyRange(txout.nValue))
        throw std::runtime_error("CWallet::GetCredit() : value out of range");
    return ((IsMine(txout) & filter) ? txout.nValue : 0);
}

CAmount CWallet::GetChange(const CTxOut& txout) const
{
    if (!Params().GetConsensus().MoneyRange(txout.nValue))
        throw std::runtime_error("CWallet::GetChange() : value out of range");
    return (IsChange(txout) ? txout.nValue : 0);
}

bool CWallet::IsMine(const CTransaction& tx) const
{
    for (const CTxOut& txout : tx.vout)
        if (IsMine(txout))
            return true;
    return false;
}

bool CWallet::IsFromMe(const CTransaction& tx) const
{
    return (GetDebit(tx, ISMINE_ALL) > 0);
}

CAmount CWallet::GetDebit(const CTransaction& tx, const isminefilter& filter) const
{
    CAmount nDebit = 0;
    for (const CTxIn& txin : tx.vin) {
        nDebit += GetDebit(txin, filter);
        if (!Params().GetConsensus().MoneyRange(nDebit))
            throw std::runtime_error("CWallet::GetDebit() : value out of range");
    }
    return nDebit;
}

CAmount CWallet::GetCredit(const CTransaction& tx, const isminefilter& filter) const
{
    CAmount nCredit = 0;
    for (unsigned int i = 0; i < tx.vout.size(); i++) {
        nCredit += GetCredit(tx.vout[i], filter);
    }
    if (!Params().GetConsensus().MoneyRange(nCredit))
        throw std::runtime_error("CWallet::GetCredit() : value out of range");
    return nCredit;
}

CAmount CWallet::GetChange(const CTransaction& tx) const
{
    CAmount nChange = 0;
    for (const CTxOut& txout : tx.vout) {
        nChange += GetChange(txout);
        if (!Params().GetConsensus().MoneyRange(nChange))
            throw std::runtime_error("CWallet::GetChange() : value out of range");
    }
    return nChange;
}

unsigned int CWallet::GetKeyPoolSize()
{
    return m_spk_man->GetKeyPoolSize();
}

unsigned int CWallet::GetECommerceKeyPoolSize()
{
    return m_spk_man->GetECommerceKeyPoolSize();
}

int CWallet::GetVersion()
{
    LOCK(cs_wallet);
    return nWalletVersion;
}

CWalletTx::CWalletTx()
{
    Init(NULL);
}

CWalletTx::CWalletTx(const CWallet* pwalletIn)
{
    Init(pwalletIn);
}

CWalletTx::CWalletTx(const CWallet* pwalletIn, const CMerkleTx& txIn) : CMerkleTx(txIn)
{
    Init(pwalletIn);
}

CWalletTx::CWalletTx(const CWallet* pwalletIn, const CTransaction& txIn) : CMerkleTx(txIn)
{
    Init(pwalletIn);
}

void CWalletTx::Init(const CWallet* pwalletIn)
{
    pwallet = pwalletIn;
    mapValue.clear();
    vOrderForm.clear();
    fTimeReceivedIsTxTime = false;
    nTimeReceived = 0;
    nTimeSmart = 0;
    fFromMe = false;
    strFromAccount.clear();
    fChangeCached = false;
    nChangeCached = 0;
    nOrderPos = -1;
}

bool CWalletTx::IsTrusted() const
{
    bool fConflicted = false;
    int nDepth = 0;
    return IsTrusted(nDepth, fConflicted);
}

bool CWalletTx::IsTrusted(int& nDepth, bool& fConflicted) const
{
    // Quick answer in most cases
    if (!IsFinalTx(*this))
        return false;

    nDepth = GetDepthAndMempool(fConflicted);

    if (fConflicted) // Don't trust unconfirmed transactions from us unless they are in the mempool.
        return false;
    if (nDepth >= 1)
        return true;
    if (nDepth < 0)
        return false;
    if (!bSpendZeroConfChange || !IsFromMe(ISMINE_ALL)) // using wtx's cached debit
        return false;

    // Trusted if all inputs are from us and are in the mempool:
    for (const CTxIn& txin : vin) {
        // Transactions not sent by us: not trusted
        const CWalletTx* parent = pwallet->GetWalletTx(txin.prevout.hash);
        if (parent == nullptr)
            return false;
        const CTxOut& parentOut = parent->vout[txin.prevout.n];
        if (pwallet->IsMine(parentOut) != ISMINE_SPENDABLE)
            return false;
    }
    return true;
}

int CWalletTx::GetDepthAndMempool(bool& fConflicted, bool enableIX) const
{
    int ret = GetDepthInMainChain(enableIX);
    fConflicted = (ret == 0 && !InMempool());  // not in chain nor in mempool
    return ret;
}

bool CWalletTx::IsEquivalentTo(const CWalletTx& _tx) const
{
    CMutableTransaction tx1 {*this};
    CMutableTransaction tx2 {_tx};
    for (auto& txin : tx1.vin) txin.scriptSig = CScript();
    for (auto& txin : tx2.vin) txin.scriptSig = CScript();
    return CTransaction(tx1) == CTransaction(tx2);
}

void CWalletTx::MarkDirty()
{
    m_amounts[DEBIT].Reset();
    m_amounts[CREDIT].Reset();
    m_amounts[IMMATURE_CREDIT].Reset();
    m_amounts[AVAILABLE_CREDIT].Reset();
    nChangeCached = 0;
    fChangeCached = false;
}

void CWalletTx::BindWallet(CWallet* pwalletIn)
{
    pwallet = pwalletIn;
    MarkDirty();
}

CAmount CWalletTx::GetChange() const
{
    if (fChangeCached)
        return nChangeCached;
    nChangeCached = pwallet->GetChange(*this);
    fChangeCached = true;
    return nChangeCached;
}

bool CWalletTx::IsFromMe(const isminefilter& filter) const
{
    return (GetDebit(filter) > 0);
}

bool CWallet::LoadMasternodeMeta(const COutPoint& outpoint, const CMasternodeWalletRecord& record)
{
    LOCK(cs_wallet);
    if (outpoint.IsNull()) {
        return false;
    }
    CMasternodeWalletRecord copy = record;
    copy.collateralOutpoint = outpoint;
    mapMasternodeMeta[outpoint] = copy;
    return true;
}

bool CWallet::AddOrUpdateMasternodeMeta(const CMasternodeWalletRecord& record)
{
    LOCK(cs_wallet);
    if (record.collateralOutpoint.IsNull()) {
        return false;
    }
    CMasternodeWalletRecord copy = record;
    if (copy.nCreateTime == 0) {
        copy.nCreateTime = GetTime();
    }
    if (fFileBacked && !CWalletDB(strWalletFile).WriteMasternodeMeta(copy.collateralOutpoint, copy)) {
        return false;
    }
    mapMasternodeMeta[copy.collateralOutpoint] = copy;
    return true;
}

bool CWallet::RemoveMasternodeMeta(const COutPoint& outpoint)
{
    LOCK(cs_wallet);
    if (outpoint.IsNull()) {
        return false;
    }
    if (mapMasternodeMeta.count(outpoint) == 0) {
        return false;
    }
    if (fFileBacked && !CWalletDB(strWalletFile).EraseMasternodeMeta(outpoint)) {
        return false;
    }
    mapMasternodeMeta.erase(outpoint);
    return true;
}

size_t CWallet::PruneStaleMasternodeMeta(bool fDropAll)
{
    const dip3::CDeterministicMNListCPtr dip3List = (!fDropAll && deterministicMNManager)
        ? deterministicMNManager->GetListAtChainTipPtr()
        : dip3::CDeterministicMNListCPtr();
    std::vector<COutPoint> staleOutpoints;
    {
        LOCK(cs_wallet);
        for (const auto& kv : mapMasternodeMeta) {
            const COutPoint& outpoint = kv.first;
            if (fDropAll) {
                staleOutpoints.push_back(outpoint);
                continue;
            }
            const bool fInWallet = (mapWallet.find(outpoint.hash) != mapWallet.end());
            const bool fInDip3 = (dip3List && dip3List->GetMNByCollateral(outpoint) != nullptr);
            if (!fInWallet && !fInDip3) {
                staleOutpoints.push_back(outpoint);
            }
        }
    }
    size_t nRemoved = 0;
    for (const COutPoint& outpoint : staleOutpoints) {
        if (RemoveMasternodeMeta(outpoint)) {
            ++nRemoved;
        }
    }
    return nRemoved;
}

bool CWallet::SetMasternodeAlias(const COutPoint& outpoint, const std::string& strNewAlias, std::string& strErrOut, const uint256& proTxHashHint)
{
    LOCK(cs_wallet);
    if (outpoint.IsNull()) {
        strErrOut = "Invalid collateral outpoint.";
        return false;
    }
    if (strNewAlias.empty()) {
        strErrOut = "Alias cannot be empty.";
        return false;
    }
    for (unsigned char ch : strNewAlias) {
        if (ch <= 0x20 || ch == 0x7f) {
            strErrOut = "Alias must not contain whitespace or control characters.";
            return false;
        }
    }
    if (HasMasternodeAlias(strNewAlias, &outpoint)) {
        strErrOut = strprintf("Alias '%s' is already in use by another Masternode.", strNewAlias);
        return false;
    }

    auto it = mapMasternodeMeta.find(outpoint);
    CMasternodeWalletRecord rec;
    if (it != mapMasternodeMeta.end()) {
        rec = it->second;
    } else {
        rec.collateralOutpoint = outpoint;
        rec.nCreateTime = GetTime();
    }
    rec.strAlias = strNewAlias;
    if (!proTxHashHint.IsNull() && rec.proTxHash.IsNull()) {
        rec.proTxHash = proTxHashHint;
    }
    if (!AddOrUpdateMasternodeMeta(rec)) {
        strErrOut = "Failed to persist Masternode alias to wallet database.";
        return false;
    }
    return true;
}

bool CWallet::UpdateMasternodeProTxHash(const COutPoint& outpoint, const uint256& proTxHash, const std::string& strService, const std::string& strOperatorBlsPubKey)
{
    LOCK(cs_wallet);
    auto it = mapMasternodeMeta.find(outpoint);
    if (it == mapMasternodeMeta.end()) {
        return false;
    }
    CMasternodeWalletRecord rec = it->second;
    rec.proTxHash = proTxHash;
    if (!strService.empty()) {
        rec.strService = strService;
    }
    if (!strOperatorBlsPubKey.empty()) {
        rec.strOperatorBlsPubKey = strOperatorBlsPubKey;
    }
    return AddOrUpdateMasternodeMeta(rec);
}

bool CWallet::GetMasternodeMeta(const COutPoint& outpoint, CMasternodeWalletRecord& recordOut) const
{
    LOCK(cs_wallet);
    auto it = mapMasternodeMeta.find(outpoint);
    if (it == mapMasternodeMeta.end()) {
        return false;
    }
    recordOut = it->second;
    return true;
}

bool CWallet::GetMasternodeMetaByAlias(const std::string& strAlias, CMasternodeWalletRecord& recordOut) const
{
    LOCK(cs_wallet);
    for (const auto& kv : mapMasternodeMeta) {
        if (kv.second.strAlias == strAlias) {
            recordOut = kv.second;
            return true;
        }
    }
    return false;
}

bool CWallet::GetMasternodeMetaByProTxHash(const uint256& proTxHash, CMasternodeWalletRecord& recordOut) const
{
    if (proTxHash.IsNull()) {
        return false;
    }
    LOCK(cs_wallet);
    for (const auto& kv : mapMasternodeMeta) {
        if (kv.second.proTxHash == proTxHash) {
            recordOut = kv.second;
            return true;
        }
    }
    return false;
}

bool CWallet::HasMasternodeAlias(const std::string& strAlias, const COutPoint* pIgnoreOutpoint) const
{
    if (strAlias.empty()) {
        return false;
    }
    LOCK(cs_wallet);
    for (const auto& kv : mapMasternodeMeta) {
        if (pIgnoreOutpoint && kv.first == *pIgnoreOutpoint) {
            continue;
        }
        if (kv.second.strAlias == strAlias) {
            return true;
        }
    }
    return false;
}

bool CWallet::HasMasternodeOperatorKey(const COutPoint& outpoint) const
{
    LOCK(cs_wallet);
    auto it = mapMasternodeMeta.find(outpoint);
    if (it == mapMasternodeMeta.end()) {
        return false;
    }
    const CKeyID& keyid = it->second.operatorKeyID;
    if (keyid.IsNull()) {
        return false;
    }
    return HaveKey(keyid);
}

bool CWallet::GetMasternodeOperatorKeys(const COutPoint& outpoint, CKey& ecdsaKeyOut, CBLSSecretKey& blsKeyOut) const
{
    LOCK(cs_wallet);
    auto it = mapMasternodeMeta.find(outpoint);
    if (it == mapMasternodeMeta.end()) {
        return false;
    }
    const CKeyID& keyid = it->second.operatorKeyID;
    if (keyid.IsNull()) {
        return false;
    }
    if (IsCrypted() && IsLocked()) {
        return false;
    }
    if (!GetKey(keyid, ecdsaKeyOut) || !ecdsaKeyOut.IsValid()) {
        return false;
    }
    if (!GetBLSKey(keyid, blsKeyOut) || !blsKeyOut.IsValid()) {
        blsKeyOut = DeriveBLSFromCKey(ecdsaKeyOut);
    }
    return blsKeyOut.IsValid();
}

bool CWallet::StoreMasternodeOperatorKeyPair(const CKey& ecdsaKey, CKeyID& keyIDOut, std::string& strBlsPubKeyOut)
{
    LOCK(cs_wallet);
    if (!ecdsaKey.IsValid()) {
        return false;
    }
    if (IsCrypted() && IsLocked()) {
        return false;
    }
    CPubKey pubkey = ecdsaKey.GetPubKey();
    if (!pubkey.IsValid()) {
        return false;
    }
    CBLSSecretKey blsKey = DeriveBLSFromCKey(ecdsaKey);
    if (!blsKey.IsValid()) {
        return false;
    }
    CBLSPubKey blsPub(blsKey);
    if (!blsPub.IsValid()) {
        blsKey.Reset();
        return false;
    }

    const CKeyID keyid = pubkey.GetID();
    if (mapKeyMetadata.count(keyid) == 0 || mapKeyMetadata[keyid].nCreateTime == 0) {
        mapKeyMetadata[keyid].nCreateTime = GetTime();
    }
    if (!HaveKey(keyid)) {
        if (!AddKeyPubKey(ecdsaKey, pubkey)) {
            blsKey.Reset();
            return false;
        }
    }
    if (!AddBLSKey(keyid, blsKey)) {
        blsKey.Reset();
        return false;
    }

    blsKey.Reset();
    keyIDOut = keyid;
    strBlsPubKeyOut = HexStr(blsPub.begin(), blsPub.end());
    return true;
}

std::vector<CMasternodeWalletRecord> CWallet::GetAllMasternodeMeta() const
{
    LOCK(cs_wallet);
    std::vector<CMasternodeWalletRecord> result;
    result.reserve(mapMasternodeMeta.size());
    for (const auto& kv : mapMasternodeMeta) {
        result.push_back(kv.second);
    }
    return result;
}

static void RestrictLegacyFilePermissions(const fs::path& filePath)
{
#ifndef WIN32
    chmod(filePath.string().c_str(), S_IRUSR | S_IWUSR);
#endif
}

bool MigrateLegacyMasternodeConfToWallet(CWallet* pwallet, const fs::path& legacyPath)
{
    if (!pwallet || !fs::exists(legacyPath)) {
        return true;
    }
    if (fs::is_symlink(legacyPath) || !fs::is_regular_file(legacyPath)) {
        LogPrintf("MigrateLegacyMasternodeConfToWallet: Refusing non-regular or symlink legacy file %s\n", legacyPath.string());
        return false;
    }

    RestrictLegacyFilePermissions(legacyPath);

    fs::ifstream streamConfig(legacyPath);
    if (!streamConfig.good()) {
        LogPrintf("MigrateLegacyMasternodeConfToWallet: Could not open legacy file %s\n", legacyPath.string());
        return false;
    }

    unsigned int nMigrated = 0;
    unsigned int nSkipped = 0;
    bool fNeedsUnlockForKeys = false;
    int linenumber = 0;
    std::vector<std::string> redactedLines;

    for (std::string line; std::getline(streamConfig, line);) {
        std::string privKey;
        struct LineCleaner {
            std::string& s;
            std::string& priv;
            LineCleaner(std::string& sIn, std::string& privIn) : s(sIn), priv(privIn) {}
            ~LineCleaner() {
                if (!s.empty()) memory_cleanse(&s[0], s.size());
                if (!priv.empty()) memory_cleanse(&priv[0], priv.size());
            }
        } lineCleaner(line, privKey);

        linenumber++;
        // Trim leading whitespace
        size_t firstNonWs = line.find_first_not_of(" \t\r\n");
        if (firstNonWs == std::string::npos || line[firstNonWs] == '#') {
            redactedLines.push_back(line);
            continue;
        }

        std::string alias, ip, txHash, outputIndex;
        {
            std::istringstream iss(line);
            if (!(iss >> alias >> ip >> privKey >> txHash >> outputIndex)) {
                LogPrintf("MigrateLegacyMasternodeConfToWallet: Skipping malformed line %d in %s\n", linenumber, legacyPath.string());
                nSkipped++;
                continue;
            }
        }

        int port = 0;
        std::string hostname;
        SplitHostPort(ip, port, hostname);
        if (hostname.empty() || port <= 0 || port > 65535) {
            LogPrintf("MigrateLegacyMasternodeConfToWallet: Skipping invalid service '%s' at line %d in %s\n", ip, linenumber, legacyPath.string());
            nSkipped++;
            continue;
        }

        if (!IsHex(txHash) || txHash.size() != 64) {
            LogPrintf("MigrateLegacyMasternodeConfToWallet: Skipping invalid collateral txid '%s' at line %d in %s\n", txHash, linenumber, legacyPath.string());
            nSkipped++;
            continue;
        }
        int64_t outIdx64 = -1;
        if (!ParseInt64(outputIndex, &outIdx64) || outIdx64 < 0 || outIdx64 > 0xffffffffLL) {
            LogPrintf("MigrateLegacyMasternodeConfToWallet: Skipping invalid output index '%s' at line %d in %s\n", outputIndex, linenumber, legacyPath.string());
            nSkipped++;
            continue;
        }
        const COutPoint outpoint(uint256S(txHash), static_cast<uint32_t>(outIdx64));

        CKey key = DecodeSecret(privKey);
        if (!privKey.empty()) {
            memory_cleanse(&privKey[0], privKey.size());
        }
        if (!key.IsValid()) {
            LogPrintf("MigrateLegacyMasternodeConfToWallet: Skipping invalid operator private key for '%s' at line %d in %s\n", alias, linenumber, legacyPath.string());
            nSkipped++;
            continue;
        }

        CMasternodeWalletRecord rec;
        const bool fAlreadyExists = pwallet->GetMasternodeMeta(outpoint, rec);
        if (!fAlreadyExists) {
            rec.SetNull();
            rec.collateralOutpoint = outpoint;
            rec.strService = ip;
            rec.nCreateTime = GetTime();

            std::string candidateAlias = alias;
            if (pwallet->HasMasternodeAlias(candidateAlias, &outpoint)) {
                int suffix = 2;
                while (pwallet->HasMasternodeAlias(strprintf("%s-%d", alias, suffix), &outpoint)) {
                    suffix++;
                }
                candidateAlias = strprintf("%s-%d", alias, suffix);
                LogPrintf("MigrateLegacyMasternodeConfToWallet: Alias collision for '%s', renamed to '%s'\n", alias, candidateAlias);
            }
            rec.strAlias = candidateAlias;
        } else {
            if (rec.strAlias.empty()) rec.strAlias = alias;
            if (rec.strService.empty()) rec.strService = ip;
        }

        // Always compute BLS public key from ECDSA key
        CBLSSecretKey derivedBls = DeriveBLSFromCKey(key);
        if (derivedBls.IsValid()) {
            CBLSPubKey blsPub(derivedBls);
            if (blsPub.IsValid()) {
                rec.strOperatorBlsPubKey = HexStr(blsPub.begin(), blsPub.end());
            }
            derivedBls.Reset();
        }

        // Store ECDSA & BLS operator keys into wallet keystore if unlocked / unencrypted
        CKeyID storedKeyID;
        std::string storedBlsHex;
        if (pwallet->StoreMasternodeOperatorKeyPair(key, storedKeyID, storedBlsHex)) {
            rec.operatorKeyID = storedKeyID;
            if (!storedBlsHex.empty()) {
                rec.strOperatorBlsPubKey = storedBlsHex;
            }
            redactedLines.push_back(strprintf("# migrated: %s %s ***REDACTED*** %s %s", alias, ip, txHash, outputIndex));
        } else {
            fNeedsUnlockForKeys = true;
            LogPrintf("MigrateLegacyMasternodeConfToWallet: Wallet is locked; saved non-secret metadata for '%s' (%s) and deferring private key import until unlock.\n",
                      rec.strAlias, outpoint.ToString());
        }

        if (pwallet->AddOrUpdateMasternodeMeta(rec)) {
            nMigrated++;
            if (GetBoolArg("-mnconflock", true)) {
                LOCK(pwallet->cs_wallet);
                pwallet->LockCoin(outpoint);
            }
        }
    }
    streamConfig.close();

    if (fNeedsUnlockForKeys) {
        LogPrintf("MigrateLegacyMasternodeConfToWallet: Saved %u metadata entries (%u skipped) to wallet.dat; retaining %s (chmod 0600) until wallet unlock completes private key import.\n",
                  nMigrated, nSkipped, legacyPath.string());
        return true;
    }

    if (nSkipped > 0) {
        LogPrintf("MigrateLegacyMasternodeConfToWallet: %u malformed entries skipped in %s; leaving legacy file in place (chmod 0600) for user inspection.\n",
                  nSkipped, legacyPath.string());
        return false;
    }

    fs::path migratedPath(legacyPath.string() + ".migrated");
    if (fs::exists(migratedPath)) {
        migratedPath = fs::path(strprintf("%s.migrated.%d", legacyPath.string(), GetTime()));
    }
    boost::system::error_code ec;
    fs::rename(legacyPath, migratedPath, ec);
    if (ec) {
        LogPrintf("MigrateLegacyMasternodeConfToWallet: Migrated %u entries to wallet.dat but failed to rename %s -> %s: %s\n",
                  nMigrated, legacyPath.string(), migratedPath.string(), ec.message());
        return false;
    }
    RestrictLegacyFilePermissions(migratedPath);
    // Redact plaintext WIF keys from archived .migrated file while keeping 0600 marker
    {
        fs::ofstream redactedOut(migratedPath, std::ios::out | std::ios::trunc);
        if (redactedOut.good()) {
            redactedOut << "# Migrated to encrypted/protected wallet.dat; secret keys redacted.\n";
            for (const std::string& rl : redactedLines) {
                redactedOut << rl << "\n";
            }
            redactedOut.flush();
            redactedOut.close();
        }
        RestrictLegacyFilePermissions(migratedPath);
    }
    LogPrintf("MigrateLegacyMasternodeConfToWallet: Successfully migrated %u masternode entry(s) to wallet.dat ('mnmeta') and archived %s -> %s (secrets redacted, chmod 0600).\n",
              nMigrated, legacyPath.string(), migratedPath.string());
    return true;
}

namespace {

void CleanseSilentPaymentLabelMap(std::map<CPubKey, silentpayments::SilentPaymentLabelEntry>& labelMap)
{
    for (auto& kv : labelMap) {
        memory_cleanse(kv.second.labelTweak.data(), kv.second.labelTweak.size());
    }
    labelMap.clear();
}

void CleanseSilentPaymentKeyList(std::vector<std::array<unsigned char, 32>>& keys)
{
    for (auto& k : keys) {
        memory_cleanse(k.data(), k.size());
    }
    keys.clear();
}

bool ExtractEligibleSilentPaymentInputKey(const CWallet& wallet,
                                          const CScript& scriptPubKey,
                                          std::array<unsigned char, 32>& privKeyOut)
{
    txnouttype whichType;
    std::vector<std::vector<unsigned char>> vSolutions;
    if (!Solver(scriptPubKey, whichType, vSolutions)) {
        return false;
    }

    if (whichType == TX_PUBKEYHASH || whichType == TX_WITNESS_V0_KEYHASH) {
        if (vSolutions.size() != 1 || vSolutions[0].size() != 20) {
            return false;
        }
        const CKeyID keyID{uint160(vSolutions[0])};
        CKey key;
        if (!wallet.GetKey(keyID, key) || !key.IsCompressed() || !key.IsValid()) {
            return false;
        }
        std::memcpy(privKeyOut.data(), key.begin(), 32);
        return true;
    }

    if (whichType == TX_SCRIPTHASH) {
        if (vSolutions.size() != 1 || vSolutions[0].size() != 20) {
            return false;
        }
        const CScriptID scriptID{uint160(vSolutions[0])};
        CScript redeemScript;
        if (!wallet.GetCScript(scriptID, redeemScript)) {
            return false;
        }
        txnouttype subType;
        std::vector<std::vector<unsigned char>> subSolutions;
        if (!Solver(redeemScript, subType, subSolutions) ||
            subType != TX_WITNESS_V0_KEYHASH ||
            subSolutions.size() != 1 || subSolutions[0].size() != 20) {
            return false;
        }
        const CKeyID keyID{uint160(subSolutions[0])};
        CKey key;
        if (!wallet.GetKey(keyID, key) || !key.IsCompressed() || !key.IsValid()) {
            return false;
        }
        std::memcpy(privKeyOut.data(), key.begin(), 32);
        return true;
    }

    if (whichType == TX_WITNESS_V1_TAPROOT) {
        if (vSolutions.size() != 1 || vSolutions[0].size() != 32) {
            return false;
        }
        const CXOnlyPubKey qXOnly(vSolutions[0].data(), 32);
        TaprootSpendInfo tapInfo;
        if (!wallet.GetTaprootSpendInfo(qXOnly, tapInfo) || tapInfo.internalKeyID.IsNull()) {
            return false;
        }
        CKey key;
        if (!wallet.GetKey(tapInfo.internalKeyID, key) || !key.IsValid()) {
            return false;
        }
        return silentpayments::PrepareSilentPaymentTaprootInputKey(
            key,
            tapInfo.untweakedOutputKey,
            tapInfo.hasMerkleRoot ? &tapInfo.merkleRoot : nullptr,
            qXOnly,
            privKeyOut);
    }

    return false;
}

} // namespace

bool CWallet::InitSilentPaymentKeys(std::string& errOut)
{
    errOut.clear();
    LOCK2(cs_wallet, cs_KeyStore);

    if (IsSilentPaymentsEnabled()) {
        return true;
    }
    if (IsPrivateKeysDisabled()) {
        errOut = "Cannot initialize Silent Payments in a watch-only / private-key-disabled wallet";
        return false;
    }
    if (IsLocked()) {
        errOut = "Wallet is locked; unlock wallet first to initialize Silent Payments";
        return false;
    }

    CKey scanKey;
    CKey spendKey;
    CKeyMetadata scanMeta(GetTime());
    CKeyMetadata spendMeta(GetTime());

    bool fDerivedHD = false;
    if (IsHDEnabled() && m_spk_man != nullptr) {
        CKey seed;
        const CKeyID seedID = m_spk_man->GetHDChain().GetID();
        if (GetKey(seedID, seed)) {
            CExtKey masterKey;
            masterKey.SetSeed(seed.begin(), seed.size());
            memory_cleanse(const_cast<unsigned char*>(seed.begin()), seed.size());

            CExtKey purposeKey, coinKey, acctKey, scanChainKey, spendChainKey, scanChild, spendChild;
            if (masterKey.Derive(purposeKey, 352U | BIP32_HARDENED_KEY_LIMIT) &&
                purposeKey.Derive(coinKey, BIP32_HDCHAIN | BIP32_HARDENED_KEY_LIMIT) &&
                coinKey.Derive(acctKey, 0U | BIP32_HARDENED_KEY_LIMIT) &&
                acctKey.Derive(scanChainKey, 1U | BIP32_HARDENED_KEY_LIMIT) &&
                acctKey.Derive(spendChainKey, 0U | BIP32_HARDENED_KEY_LIMIT) &&
                scanChainKey.Derive(scanChild, 0U) &&
                spendChainKey.Derive(spendChild, 0U) &&
                scanChild.key.IsValid() && spendChild.key.IsValid()) {
                scanKey = scanChild.key;
                spendKey = spendChild.key;
                const CKeyID masterId = masterKey.key.GetPubKey().GetID();

                scanMeta.hd_seed_id = seedID;
                std::copy(masterId.begin(), masterId.begin() + 4, scanMeta.key_origin.fingerprint);
                scanMeta.key_origin.path = {
                    352U | BIP32_HARDENED_KEY_LIMIT,
                    BIP32_HDCHAIN | BIP32_HARDENED_KEY_LIMIT,
                    0U | BIP32_HARDENED_KEY_LIMIT,
                    1U | BIP32_HARDENED_KEY_LIMIT,
                    0U
                };

                spendMeta.hd_seed_id = seedID;
                std::copy(masterId.begin(), masterId.begin() + 4, spendMeta.key_origin.fingerprint);
                spendMeta.key_origin.path = {
                    352U | BIP32_HARDENED_KEY_LIMIT,
                    BIP32_HDCHAIN | BIP32_HARDENED_KEY_LIMIT,
                    0U | BIP32_HARDENED_KEY_LIMIT,
                    0U | BIP32_HARDENED_KEY_LIMIT,
                    0U
                };
                fDerivedHD = true;
            }
        }
    }

    if (!fDerivedHD) {
        scanKey.MakeNewKey(true);
        spendKey.MakeNewKey(true);
    }

    const CPubKey scanPub = scanKey.GetPubKey();
    const CPubKey spendPub = spendKey.GetPubKey();
    if (!scanPub.IsCompressed() || !scanPub.IsFullyValid() ||
        !spendPub.IsCompressed() || !spendPub.IsFullyValid()) {
        errOut = "Generated invalid Silent Payment key pair";
        return false;
    }

    SetMinVersion(FEATURE_COMPRPUBKEY);
    mapKeyMetadata[scanPub.GetID()] = scanMeta;
    mapKeyMetadata[spendPub.GetID()] = spendMeta;
    if (m_spk_man) {
        m_spk_man->UpdateTimeFirstKey(scanMeta.nCreateTime);
    }

    if (!AddKeyPubKey(scanKey, scanPub) || !AddKeyPubKey(spendKey, spendPub)) {
        errOut = "Failed to persist Silent Payment keys to wallet";
        return false;
    }

    m_sp_meta.nVersion = SilentPaymentWalletMeta::CURRENT_VERSION;
    m_sp_meta.enabled = true;
    m_sp_meta.scanKeyID = scanPub.GetID();
    m_sp_meta.spendKeyID = spendPub.GetID();
    m_sp_meta.scanPubKey = scanPub;
    m_sp_meta.spendPubKey = spendPub;
    m_sp_meta.birthdayHeight = std::max(0, chainActive.Height());
    if (mapSPLabels.find(0) == mapSPLabels.end()) {
        mapSPLabels[0] = "change";
    }

    if (fFileBacked) {
        CWalletDB walletdb(strWalletFile);
        if (!walletdb.WriteSilentPaymentMeta(m_sp_meta) ||
            !walletdb.WriteSilentPaymentLabel(0, mapSPLabels[0])) {
            errOut = "Failed to write Silent Payment metadata to wallet database";
            return false;
        }
    }

    return true;
}

bool CWallet::GetSilentPaymentAddress(bool useLabel,
                                      uint32_t labelIndex,
                                      const std::string& labelName,
                                      std::string& addrOut,
                                      silentpayments::SilentPaymentAddress& parsedOut,
                                      std::string& errOut,
                                      bool allowReservedChange)
{
    errOut.clear();
    addrOut.clear();
    LOCK(cs_wallet);

    if (useLabel && labelIndex == 0 && !allowReservedChange) {
        errOut = "Silent Payment label index 0 is reserved for internal wallet change";
        return false;
    }

    if (!IsSilentPaymentsEnabled() && !InitSilentPaymentKeys(errOut)) {
        return false;
    }

    const std::string hrp = Params().SilentPaymentHRP();
    if (!useLabel) {
        parsedOut.version = silentpayments::SILENT_PAYMENT_ADDRESS_VERSION;
        parsedOut.scanPubKey = m_sp_meta.scanPubKey;
        parsedOut.spendPubKey = m_sp_meta.spendPubKey;
        addrOut = silentpayments::EncodeSilentPaymentAddress(parsedOut, hrp);
        if (addrOut.empty()) {
            errOut = "Failed to encode Silent Payment address";
            return false;
        }
        return true;
    }

    if (IsLocked()) {
        errOut = "Wallet is locked; unlock wallet first to derive labeled Silent Payment address";
        return false;
    }

    CKey scanKey;
    if (!GetKey(m_sp_meta.scanKeyID, scanKey)) {
        errOut = "Silent Payment scan key missing from wallet";
        return false;
    }

    CPubKey labelPub, labeledSpendPub;
    std::array<unsigned char, 32> labelTweak{};
    const bool ok = silentpayments::ComputeSilentPaymentLabel(
        scanKey, m_sp_meta.spendPubKey, labelIndex, labelPub, labelTweak, labeledSpendPub);
    memory_cleanse(labelTweak.data(), labelTweak.size());
    if (!ok) {
        errOut = "Failed to derive BIP-352 labeled spend public key";
        return false;
    }

    const std::string effectiveLabel = (labelIndex == 0 && labelName.empty()) ? "change" : labelName;
    mapSPLabels[labelIndex] = effectiveLabel;
    if (fFileBacked) {
        CWalletDB(strWalletFile).WriteSilentPaymentLabel(labelIndex, effectiveLabel);
    }

    parsedOut.version = silentpayments::SILENT_PAYMENT_ADDRESS_VERSION;
    parsedOut.scanPubKey = m_sp_meta.scanPubKey;
    parsedOut.spendPubKey = labeledSpendPub;
    addrOut = silentpayments::EncodeSilentPaymentAddress(parsedOut, hrp);
    if (addrOut.empty()) {
        errOut = "Failed to encode labeled Silent Payment address";
        return false;
    }
    return true;
}

void CWallet::LoadSilentPaymentMeta(const SilentPaymentWalletMeta& meta)
{
    AssertLockHeld(cs_wallet);
    m_sp_meta = meta;
    if (mapSPLabels.find(0) == mapSPLabels.end()) {
        mapSPLabels[0] = "change";
    }
}

void CWallet::LoadSilentPaymentLabel(uint32_t labelIndex, const std::string& labelName)
{
    AssertLockHeld(cs_wallet);
    mapSPLabels[labelIndex] = labelName;
}

void CWallet::LoadSilentPaymentOutputKey(const CXOnlyPubKey& outputXOnly, const CKeyID& keyID)
{
    AssertLockHeld(cs_wallet);
    TaprootSpendInfo info;
    info.internalKeyID = keyID;
    info.internalPubKey = outputXOnly;
    info.merkleRoot = uint256();
    info.hasMerkleRoot = false;
    info.untweakedOutputKey = true;
    AddTaprootSpendInfo(outputXOnly, info);
}

bool CWallet::AddSilentPaymentOutputKey(const CKey& derivedSpendKey,
                                        const CXOnlyPubKey& outputXOnly,
                                        bool hasLabel,
                                        uint32_t labelIndex)
{
    AssertLockHeld(cs_wallet);
    if (IsPrivateKeysDisabled() || IsLocked() || !derivedSpendKey.IsValid()) {
        return false;
    }

    const CPubKey derivedPub = derivedSpendKey.GetPubKey();
    if (!derivedPub.IsCompressed() || CXOnlyPubKey(derivedPub.begin() + 1, 32) != outputXOnly) {
        return false;
    }

    const CKeyID keyID = derivedPub.GetID();
    TaprootSpendInfo existing;
    if (HaveKey(keyID) && GetTaprootSpendInfo(outputXOnly, existing) &&
        existing.untweakedOutputKey && existing.internalKeyID == keyID) {
        return true;
    }

    if (!HaveKey(keyID)) {
        SetMinVersion(FEATURE_COMPRPUBKEY);
        CKeyMetadata meta(GetTime());
        mapKeyMetadata[keyID] = meta;
        if (m_spk_man) {
            m_spk_man->UpdateTimeFirstKey(meta.nCreateTime);
        }
        if (!AddKeyPubKey(derivedSpendKey, derivedPub)) {
            return false;
        }
    }

    TaprootSpendInfo info;
    info.internalKeyID = keyID;
    info.internalPubKey = outputXOnly;
    info.merkleRoot = uint256();
    info.hasMerkleRoot = false;
    info.untweakedOutputKey = true;
    if (!AddTaprootSpendInfo(outputXOnly, info)) {
        return false;
    }

    if (fFileBacked && !CWalletDB(strWalletFile).WriteSilentPaymentOutputKey(outputXOnly, keyID)) {
        return false;
    }

    // Reserve label 0 as internal change (excluded from address book so IsChange() returns true).
    if (!hasLabel || labelIndex != 0) {
        std::string labelStr;
        if (hasLabel) {
            auto itLabel = mapSPLabels.find(labelIndex);
            if (itLabel != mapSPLabels.end()) {
                labelStr = itLabel->second;
            }
        }
        const CTxDestination dest = WitnessV1Taproot(outputXOnly);
        if (!HasAddressBook(dest)) {
            SetAddressBook(dest, labelStr, AddressBook::AddressBookPurpose::RECEIVE);
        }
    }
    return true;
}

bool CWallet::BuildSilentPaymentLabelMap(std::map<CPubKey, silentpayments::SilentPaymentLabelEntry>& labelMapOut) const
{
    AssertLockHeld(cs_wallet);
    labelMapOut.clear();
    if (!IsSilentPaymentsEnabled() || IsLocked()) {
        return false;
    }

    CKey scanKey;
    if (!GetKey(m_sp_meta.scanKeyID, scanKey)) {
        return false;
    }

    std::set<uint32_t> indices;
    indices.insert(0);
    for (const auto& kv : mapSPLabels) {
        indices.insert(kv.first);
    }

    for (uint32_t idx : indices) {
        CPubKey labelPub, labeledSpend;
        std::array<unsigned char, 32> labelTweak{};
        if (silentpayments::ComputeSilentPaymentLabel(
                scanKey, m_sp_meta.spendPubKey, idx, labelPub, labelTweak, labeledSpend)) {
            silentpayments::SilentPaymentLabelEntry entry;
            entry.labelIndex = idx;
            entry.labelTweak = labelTweak;
            labelMapOut[labelPub] = entry;
            memory_cleanse(labelTweak.data(), labelTweak.size());
        }
    }
    return true;
}

bool CWallet::ScanTransactionSilentPayments(const CTransaction& tx,
                                            const std::vector<CTxOut>* pPrevouts,
                                            const CBlockIndex* pIndex,
                                            int posInBlock,
                                            size_t* pOutputsFound,
                                            CAmount* pAmountFound)
{
    AssertLockHeld(cs_wallet);
    if (pOutputsFound != nullptr) *pOutputsFound = 0;
    if (pAmountFound != nullptr) *pAmountFound = 0;

    if (!IsSilentPaymentsEnabled() || IsLocked() || IsPrivateKeysDisabled() ||
        tx.IsCoinBase() || IsZeroCoinPoWTransaction(tx) || tx.vin.empty()) {
        return false;
    }

    bool fHasP2TROut = false;
    for (const CTxOut& txout : tx.vout) {
        if (txout.scriptPubKey.size() == 34 && txout.scriptPubKey[0] == OP_1 && txout.scriptPubKey[1] == 32) {
            fHasP2TROut = true;
            break;
        }
    }
    if (!fHasP2TROut) {
        return false;
    }

    std::vector<CTxOut> resolvedPrevouts;
    const std::vector<CTxOut>* pUsePrevouts = nullptr;
    if (pPrevouts != nullptr && pPrevouts->size() == tx.vin.size()) {
        pUsePrevouts = pPrevouts;
    } else if (pIndex != nullptr && posInBlock > 0 && pIndex->pprev != nullptr &&
               (pIndex->nStatus & BLOCK_HAVE_UNDO) && !pIndex->GetUndoPos().IsNull()) {
        CBlockUndo blockUndo;
        if (UndoReadFromDisk(blockUndo, pIndex->GetUndoPos(), pIndex->pprev->GetBlockHash()) &&
            static_cast<size_t>(posInBlock - 1) < blockUndo.vtxundo.size()) {
            const CTxUndo& txUndo = blockUndo.vtxundo[posInBlock - 1];
            if (txUndo.vprevout.size() == tx.vin.size()) {
                resolvedPrevouts.reserve(txUndo.vprevout.size());
                for (const Coin& c : txUndo.vprevout) {
                    resolvedPrevouts.push_back(c.out);
                }
                pUsePrevouts = &resolvedPrevouts;
            }
        }
    } else {
        resolvedPrevouts.reserve(tx.vin.size());
        bool fAllResolved = true;
        TRY_LOCK(cs_main, lockMain);
        for (const CTxIn& txin : tx.vin) {
            bool fResolvedOne = false;
            auto wIt = mapWallet.find(txin.prevout.hash);
            if (wIt != mapWallet.end() && txin.prevout.n < wIt->second.vout.size()) {
                resolvedPrevouts.push_back(wIt->second.vout[txin.prevout.n]);
                fResolvedOne = true;
            }
            if (!fResolvedOne) {
                CTransaction memTx;
                if (mempool.lookup(txin.prevout.hash, memTx) && txin.prevout.n < memTx.vout.size()) {
                    resolvedPrevouts.push_back(memTx.vout[txin.prevout.n]);
                    fResolvedOne = true;
                }
            }
            if (!fResolvedOne && lockMain && pcoinsTip != nullptr) {
                Coin coin;
                if (pcoinsTip->GetCoin(txin.prevout, coin)) {
                    resolvedPrevouts.push_back(coin.out);
                    fResolvedOne = true;
                }
            }
            if (!fResolvedOne) {
                fAllResolved = false;
                break;
            }
        }
        if (fAllResolved && resolvedPrevouts.size() == tx.vin.size()) {
            pUsePrevouts = &resolvedPrevouts;
        }
    }

    if (pUsePrevouts == nullptr) {
        return false;
    }

    CKey scanKey, spendKey;
    if (!GetKey(m_sp_meta.scanKeyID, scanKey) || !GetKey(m_sp_meta.spendKeyID, spendKey)) {
        return false;
    }

    std::map<CPubKey, silentpayments::SilentPaymentLabelEntry> labelMap;
    BuildSilentPaymentLabelMap(labelMap);

    std::vector<silentpayments::SilentPaymentDetectedOutput> detected;
    const bool fMatched = silentpayments::ScanTransactionForSilentPayments(
        tx, *pUsePrevouts, scanKey, m_sp_meta.spendPubKey, &spendKey, labelMap, detected);
    CleanseSilentPaymentLabelMap(labelMap);
    if (!fMatched || detected.empty()) {
        return false;
    }

    size_t addedCount = 0;
    CAmount addedAmount = 0;
    for (const auto& det : detected) {
        if (AddSilentPaymentOutputKey(det.derivedSpendKey, det.outputXOnly, det.hasLabel, det.labelIndex)) {
            ++addedCount;
            addedAmount += det.amount;
        }
    }

    if (pOutputsFound != nullptr) *pOutputsFound = addedCount;
    if (pAmountFound != nullptr) *pAmountFound = addedAmount;
    return addedCount > 0;
}

bool CWallet::ScanBlockRangeForSilentPayments(int startHeight,
                                              int stopHeight,
                                              SilentPaymentScanResult& resOut,
                                              std::string& errOut)
{
    errOut.clear();
    resOut = SilentPaymentScanResult();
    LOCK2(cs_main, cs_wallet);

    if (IsPrivateKeysDisabled()) {
        errOut = "Silent Payments unavailable on watch-only wallet";
        return false;
    }
    if (IsLocked()) {
        errOut = "Wallet is locked; unlock wallet first to scan Silent Payments";
        return false;
    }
    if (!IsSilentPaymentsEnabled() && !InitSilentPaymentKeys(errOut)) {
        return false;
    }

    const int tipHeight = chainActive.Height();
    if (tipHeight < 0) {
        resOut.startHeight = 0;
        resOut.stopHeight = -1;
        return true;
    }
    if (startHeight < 0 || stopHeight < startHeight || stopHeight > tipHeight) {
        errOut = strprintf("Invalid block height range [%d, %d] (tip height %d)", startHeight, stopHeight, tipHeight);
        return false;
    }

    resOut.startHeight = startHeight;
    resOut.stopHeight = stopHeight;

    for (int h = startHeight; h <= stopHeight; ++h) {
        CBlockIndex* pindex = chainActive[h];
        if (!pindex || !(pindex->nStatus & BLOCK_HAVE_DATA)) {
            resOut.blocksSkippedPruned++;
            continue;
        }
        if (h > 0 && (!(pindex->nStatus & BLOCK_HAVE_UNDO) || pindex->GetUndoPos().IsNull() || pindex->pprev == nullptr)) {
            resOut.blocksSkippedPruned++;
            continue;
        }

        CBlock block;
        if (!ReadBlockFromDisk(block, pindex)) {
            resOut.blocksSkippedPruned++;
            continue;
        }

        CBlockUndo blockUndo;
        if (h > 0 && !UndoReadFromDisk(blockUndo, pindex->GetUndoPos(), pindex->pprev->GetBlockHash())) {
            resOut.blocksSkippedPruned++;
            continue;
        }

        resOut.blocksScanned++;
        for (int pos = 1; pos < static_cast<int>(block.vtx.size()); ++pos) {
            const CTransaction& tx = block.vtx[pos];
            if (tx.IsCoinBase() || IsZeroCoinPoWTransaction(tx)) {
                continue;
            }
            if (static_cast<size_t>(pos - 1) >= blockUndo.vtxundo.size()) {
                continue;
            }
            const CTxUndo& txUndo = blockUndo.vtxundo[pos - 1];
            if (txUndo.vprevout.size() != tx.vin.size()) {
                continue;
            }
            std::vector<CTxOut> prevouts;
            prevouts.reserve(txUndo.vprevout.size());
            for (const Coin& c : txUndo.vprevout) {
                prevouts.push_back(c.out);
            }

            resOut.txsScanned++;
            size_t foundInTx = 0;
            CAmount amountInTx = 0;
            if (ScanTransactionSilentPayments(tx, &prevouts, pindex, pos, &foundInTx, &amountInTx) && foundInTx > 0) {
                AddToWalletIfInvolvingMe(tx, pindex, pos, true, &prevouts);
                resOut.outputsFound += static_cast<int>(foundInTx);
                resOut.totalAmount += amountInTx;
            }
        }
    }

    return true;
}

bool CWallet::SendSilentPayment(const silentpayments::SilentPaymentAddress& recipientAddr,
                                CAmount nAmount,
                                bool fSubtractFeeFromAmount,
                                const std::string& strComment,
                                const std::string& strCommentTo,
                                CConnman* connman,
                                CWalletTx& wtxNew,
                                CScript& derivedScriptOut,
                                CAmount& nFeeRet,
                                std::string& errOut)
{
    errOut.clear();
    derivedScriptOut.clear();
    nFeeRet = 0;

    LOCK2(cs_main, cs_wallet);
    if (IsPrivateKeysDisabled()) {
        errOut = "Cannot send Silent Payments from a private-key-disabled wallet";
        return false;
    }
    if (IsLocked()) {
        errOut = "Wallet is locked; unlock wallet first";
        return false;
    }
    if (!recipientAddr.IsValid()) {
        errOut = "Invalid BIP-352 Silent Payment recipient address";
        return false;
    }
    const Consensus::Params& consensus = Params().GetConsensus();
    if (nAmount <= 0 || !consensus.MoneyRange(nAmount)) {
        errOut = "Invalid send amount";
        return false;
    }

    std::vector<COutput> vAvailableCoins;
    AvailableCoins(&vAvailableCoins, nullptr, ALL_COINS, true);

    std::vector<COutput> vEligibleCoins;
    vEligibleCoins.reserve(vAvailableCoins.size());
    CAmount totalEligible = 0;
    std::array<unsigned char, 32> dummyPriv{};
    for (const COutput& out : vAvailableCoins) {
        if (!out.fSpendable) {
            continue;
        }
        const CScript& spk = out.tx->vout[out.i].scriptPubKey;
        if (ExtractEligibleSilentPaymentInputKey(*this, spk, dummyPriv)) {
            vEligibleCoins.push_back(out);
            totalEligible += out.tx->vout[out.i].nValue;
        }
    }
    memory_cleanse(dummyPriv.data(), dummyPriv.size());

    if (vEligibleCoins.empty()) {
        errOut = "No BIP-352 eligible inputs available in wallet (P2PKH/P2WPKH/P2SH-P2WPKH/P2TR UTXOs required)";
        return false;
    }
    if (totalEligible < nAmount) {
        errOut = "Insufficient BIP-352 eligible funds";
        return false;
    }

    CAmount estFee = std::max<CAmount>(CWallet::minTxFee.GetFee(250), 1000);
    if (fSubtractFeeFromAmount && nAmount <= estFee && totalEligible <= estFee) {
        errOut = "Transaction amount is too small to cover minimum fee";
        return false;
    }

    CWalletTx candidateWtx;
    if (!strComment.empty()) {
        candidateWtx.mapValue["comment"] = strComment;
    }
    if (!strCommentTo.empty()) {
        candidateWtx.mapValue["to"] = strCommentTo;
    }

    CScript finalDerivedScript;
    CAmount finalFee = 0;
    bool converged = false;

    for (int attempt = 0; attempt < 5; ++attempt) {
        CAmount curSendAmount = nAmount;
        if (fSubtractFeeFromAmount) {
            if (nAmount <= estFee) {
                errOut = "Amount after subtracting fee is non-positive";
                return false;
            }
            curSendAmount = nAmount - estFee;
        }

        const CAmount selectionTarget = fSubtractFeeFromAmount ? nAmount : (nAmount + estFee);
        std::set<std::pair<const CWalletTx*, unsigned int>> setCoins;
        CAmount nValueIn = 0;
        if (!SelectCoinsToSpend(vEligibleCoins, selectionTarget, setCoins, nValueIn, nullptr) || setCoins.empty()) {
            errOut = "Insufficient BIP-352 eligible funds for amount plus fee";
            return false;
        }

        CCoinControl coinControl;
        coinControl.fAllowOtherInputs = false;
        std::vector<CTxIn> txVin;
        std::vector<std::array<unsigned char, 32>> inputPrivKeys;
        std::set<COutPoint> expectedPinned;
        std::map<COutPoint, CTxOut> mapSelectedPrevouts;
        txVin.reserve(setCoins.size());
        inputPrivKeys.reserve(setCoins.size());

        for (const auto& coin : setCoins) {
            const COutPoint op(coin.first->GetHash(), coin.second);
            coinControl.Select(op);
            expectedPinned.insert(op);
            mapSelectedPrevouts.emplace(op, coin.first->vout[coin.second]);
            txVin.emplace_back(op);

            std::array<unsigned char, 32> keyScalar{};
            if (!ExtractEligibleSilentPaymentInputKey(*this, coin.first->vout[coin.second].scriptPubKey, keyScalar)) {
                CleanseSilentPaymentKeyList(inputPrivKeys);
                errOut = "Selected input key became unavailable during BIP-352 derivation";
                return false;
            }
            inputPrivKeys.push_back(keyScalar);
            memory_cleanse(keyScalar.data(), keyScalar.size());
        }

        std::vector<silentpayments::SilentPaymentRecipient> recipients = {{recipientAddr, curSendAmount}};
        bool hasSpChange = false;
        if (IsSilentPaymentsEnabled()) {
            std::string spChangeAddrStr;
            silentpayments::SilentPaymentAddress selfChangeAddr;
            std::string spChangeErr;
            if (!GetSilentPaymentAddress(true, 0, "change", spChangeAddrStr, selfChangeAddr, spChangeErr, /*allowReservedChange=*/true)) {
                CleanseSilentPaymentKeyList(inputPrivKeys);
                errOut = spChangeErr.empty() ? "Failed to derive BIP-352 Silent Payment change address" : spChangeErr;
                return false;
            }
            recipients.push_back({selfChangeAddr, 0});
            hasSpChange = true;
        }
        std::vector<silentpayments::SilentPaymentDerivedOutput> derivedOutputs;
        std::string spErr;
        const bool okDerived = silentpayments::CreateSilentPaymentOutputs(
            txVin, inputPrivKeys, recipients, derivedOutputs, spErr);
        CleanseSilentPaymentKeyList(inputPrivKeys);
        const size_t expectedOutputs = hasSpChange ? 2 : 1;
        if (!okDerived || derivedOutputs.size() != expectedOutputs) {
            errOut = spErr.empty() ? "Failed to derive BIP-352 Silent Payment output" : spErr;
            return false;
        }
        if (hasSpChange) {
            coinControl.destChange = WitnessV1Taproot(derivedOutputs[1].outputXOnly);
        } else if (IsWalletFlagSet(WALLET_FLAG_DESCRIPTORS)) {
            bool hasInternalTr = false;
            for (const auto& kv : mapDescriptors) {
                if (!kv.second.active || !kv.second.internal) continue;
                std::string descParseErr;
                auto parsed = ParseDescriptor(kv.second.descriptor, descParseErr, false);
                if (parsed && parsed->GetDescriptorType() == "tr") {
                    hasInternalTr = true;
                    break;
                }
            }
            if (hasInternalTr) {
                coinControl.strChangeType = "bech32m";
            }
        } else {
            coinControl.strChangeType = "bech32m";
        }

        const CTxOut checkOut(curSendAmount, derivedOutputs[0].scriptPubKey);
        if (checkOut.IsDust(::minRelayTxFee)) {
            errOut = "Silent payment output amount is dust";
            return false;
        }

        candidateWtx = CWalletTx(this);
        candidateWtx.mapValue["silent_payment"] = "1";
        if (!strComment.empty()) {
            candidateWtx.mapValue["comment"] = strComment;
        }
        if (!strCommentTo.empty()) {
            candidateWtx.mapValue["to"] = strCommentTo;
        }
        CReserveKey reservekey(this);
        std::vector<CRecipient> vecSend;
        vecSend.emplace_back(derivedOutputs[0].scriptPubKey, curSendAmount, false);

        CAmount curFee = 0;
        int nChangePos = -1;
        std::string failReason;
        if (!CreateTransaction(vecSend, candidateWtx, reservekey, curFee, nChangePos, failReason, &coinControl, ALL_COINS, true)) {
            if (fSubtractFeeFromAmount && curFee > estFee && nAmount > curFee) {
                estFee = curFee;
                continue;
            }
            if (!fSubtractFeeFromAmount && curFee > estFee && nValueIn >= nAmount + curFee) {
                estFee = curFee;
                continue;
            }
            if (!fSubtractFeeFromAmount && totalEligible >= nAmount + std::max<CAmount>(estFee * 2, curFee + 10000)) {
                estFee = std::max<CAmount>(estFee * 2, curFee + 10000);
                continue;
            }
            errOut = failReason.empty() ? "CreateTransaction failed for Silent Payment" : failReason;
            return false;
        }

        if (fSubtractFeeFromAmount && curFee != estFee) {
            estFee = curFee;
            continue;
        }

        std::set<COutPoint> actualPinned;
        for (const CTxIn& vin : candidateWtx.vin) {
            actualPinned.insert(vin.prevout);
        }
        if (actualPinned != expectedPinned) {
            errOut = "Pinned input mismatch between BIP-352 derivation and CreateTransaction";
            return false;
        }

        const CommitResult commitRes = CommitTransaction(candidateWtx, reservekey, connman);
        if (commitRes.status != CommitStatus::OK) {
            errOut = commitRes.ToString();
            return false;
        }

        if (IsSilentPaymentsEnabled()) {
            std::vector<CTxOut> committedPrevouts;
            committedPrevouts.reserve(candidateWtx.vin.size());
            bool allPrevoutsKnown = true;
            for (const CTxIn& vin : candidateWtx.vin) {
                auto itPrev = mapSelectedPrevouts.find(vin.prevout);
                if (itPrev == mapSelectedPrevouts.end()) {
                    allPrevoutsKnown = false;
                    break;
                }
                committedPrevouts.push_back(itPrev->second);
            }
            if (allPrevoutsKnown &&
                ScanTransactionSilentPayments(candidateWtx, &committedPrevouts, nullptr, -1)) {
                MarkDirty();
            }
        }

        finalDerivedScript = derivedOutputs[0].scriptPubKey;
        finalFee = curFee;
        converged = true;
        break;
    }

    if (!converged) {
        errOut = "Fee estimation did not converge for Silent Payment transaction";
        return false;
    }

    wtxNew = candidateWtx;
    derivedScriptOut = finalDerivedScript;
    nFeeRet = finalFee;
    return true;
}

void CWallet::LockMasternodeCollaterals()
{
    LOCK(cs_wallet);
    LogPrintf("Locking Masternodes (%s):\n", m_name.empty() ? strWalletFile : m_name);
    std::set<COutPoint> walletMetaOutpoints;
    for (const CMasternodeWalletRecord& rec : GetAllMasternodeMeta()) {
        LogPrintf("  %s:%u (%s)\n", rec.collateralOutpoint.hash.ToString(), rec.collateralOutpoint.n, rec.strAlias);
        LockCoin(rec.collateralOutpoint);
        walletMetaOutpoints.insert(rec.collateralOutpoint);
    }
    if (deterministicMNManager) {
        const dip3::CDeterministicMNList dip3List = deterministicMNManager->GetListAtChainTip();
        for (const auto& kv : dip3List.mapMNs) {
            const dip3::CDeterministicMN& dmn = kv.second;
            const CWalletTx* colWtx = GetWalletTx(dmn.collateralOutpoint.hash);
            const bool hasColOut = (colWtx && dmn.collateralOutpoint.n < colWtx->vout.size() &&
                                    IsMine(colWtx->vout[dmn.collateralOutpoint.n]) != ISMINE_NO);
            if (hasColOut) {
                LockCoin(dmn.collateralOutpoint);
            } else if (!walletMetaOutpoints.count(dmn.collateralOutpoint)) {
                UnlockCoin(dmn.collateralOutpoint);
            }
        }
    }
}
