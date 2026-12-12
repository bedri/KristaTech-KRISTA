// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2014 The Bitcoin developers
// Copyright (c) 2017-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_KEYSTORE_H
#define BITCOIN_KEYSTORE_H

#include "key.h"
#include "pubkey.h"
#include "script/script.h"
#include "sync.h"
#include "uint256.h"

#include <boost/signals2/signal.hpp>

#include <map>
#include <set>
#include <utility>
#include <vector>

class CScriptID;

struct TaprootSpendInfo
{
    CKeyID internalKeyID;
    CXOnlyPubKey internalPubKey;
    uint256 merkleRoot;
    bool hasMerkleRoot{false};
    bool untweakedOutputKey{false};
    std::map<std::vector<unsigned char>, std::pair<CScript, uint8_t>> tapLeafScripts;
};

/** A virtual base class for key stores */
class CKeyStore
{
public:
    // todo: Make it protected again once we are more advanced in the wallet/spkm decoupling.
    mutable RecursiveMutex cs_KeyStore;

    virtual ~CKeyStore() {}

    //! Add a key to the store.
    virtual bool AddKeyPubKey(const CKey& key, const CPubKey& pubkey) = 0;
    virtual bool AddKey(const CKey& key);

    //! Check whether a key corresponding to a given address is present in the store.
    virtual bool HaveKey(const CKeyID& address) const = 0;
    virtual bool GetKey(const CKeyID& address, CKey& keyOut) const = 0;
    virtual void GetKeys(std::set<CKeyID>& setAddress) const = 0;
    virtual bool GetPubKey(const CKeyID& address, CPubKey& vchPubKeyOut) const = 0;

    //! Support for BIP 0013 : see https://github.com/bitcoin/bips/blob/master/bip-0013.mediawiki
    virtual bool AddCScript(const CScript& redeemScript) = 0;
    virtual bool AddWitnessScript(const CScript& witnessScript) = 0;
    virtual bool HaveCScript(const CScriptID& hash) const = 0;
    virtual bool GetCScript(const CScriptID& hash, CScript& redeemScriptOut) const = 0;
    virtual bool GetWitnessScript(const uint256& hash, CScript& witnessScriptOut) const = 0;

    //! Support for Watch-only addresses
    virtual bool AddWatchOnly(const CScript& dest) = 0;
    virtual bool RemoveWatchOnly(const CScript& dest) = 0;
    virtual bool HaveWatchOnly(const CScript& dest) const = 0;
    virtual bool HaveWatchOnly() const = 0;

    //! Support for Taproot spend metadata (tweaked key-path & script trees)
    virtual bool AddTaprootSpendInfo(const CXOnlyPubKey& outputKey, const TaprootSpendInfo& info) { return false; }
    virtual bool GetTaprootSpendInfo(const CXOnlyPubKey& outputKey, TaprootSpendInfo& infoOut) const { return false; }
};

typedef std::map<CKeyID, CKey> KeyMap;
typedef std::map<CKeyID, CPubKey> WatchKeyMap;
typedef std::map<CScriptID, CScript> ScriptMap;
typedef std::map<uint256, CScript> WitnessScriptMap;
typedef std::set<CScript> WatchOnlySet;
typedef std::map<CXOnlyPubKey, TaprootSpendInfo> TaprootSpendInfoMap;

/** Basic key store, that keeps keys in an address->secret map */
class CBasicKeyStore : public CKeyStore
{
protected:
    KeyMap mapKeys;
    WatchKeyMap mapWatchKeys;
    ScriptMap mapScripts;
    WitnessScriptMap mapWitnessScripts;
    WatchOnlySet setWatchOnly;
    TaprootSpendInfoMap mapTaprootSpendInfo;

    void RegisterKeyPathTaprootLocked(const CPubKey& pubkey);

public:

    bool AddKeyPubKey(const CKey& key, const CPubKey& pubkey);
    bool GetPubKey(const CKeyID &address, CPubKey& vchPubKeyOut) const;
    bool HaveKey(const CKeyID& address) const;
    void GetKeys(std::set<CKeyID>& setAddress) const;
    bool GetKey(const CKeyID& address, CKey& keyOut) const;

    virtual bool AddCScript(const CScript& redeemScript);
    virtual bool AddWitnessScript(const CScript& witnessScript);
    virtual bool HaveCScript(const CScriptID& hash) const;
    virtual bool GetCScript(const CScriptID& hash, CScript& redeemScriptOut) const;
    virtual bool GetWitnessScript(const uint256& hash, CScript& witnessScriptOut) const;

    virtual bool AddWatchOnly(const CScript& dest);
    virtual bool RemoveWatchOnly(const CScript& dest);
    virtual bool HaveWatchOnly(const CScript& dest) const;
    virtual bool HaveWatchOnly() const;

    bool AddTaprootSpendInfo(const CXOnlyPubKey& outputKey, const TaprootSpendInfo& info) override;
    bool GetTaprootSpendInfo(const CXOnlyPubKey& outputKey, TaprootSpendInfo& infoOut) const override;
};

typedef std::vector<unsigned char, secure_allocator<unsigned char> > CKeyingMaterial;
typedef std::map<CKeyID, std::pair<CPubKey, std::vector<unsigned char> > > CryptedKeyMap;

#endif // BITCOIN_KEYSTORE_H
