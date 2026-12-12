// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2014 The Bitcoin developers
// Copyright (c) 2017-2019 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "keystore.h"

#include "crypter.h"
#include "crypto/sha256.h"
#include "key.h"
#include "policy/policy.h"
#include "script/script.h"
#include "script/standard.h"
#include "util.h"


bool CKeyStore::AddKey(const CKey& key)
{
    return AddKeyPubKey(key, key.GetPubKey());
}

bool CBasicKeyStore::GetPubKey(const CKeyID &address, CPubKey &vchPubKeyOut) const
{
    CKey key;
    if (!GetKey(address, key)) {
        WatchKeyMap::const_iterator it = mapWatchKeys.find(address);
        if (it != mapWatchKeys.end()) {
            vchPubKeyOut = it->second;
            return true;
        }
        return false;
    }
    vchPubKeyOut = key.GetPubKey();
    return true;
}

void CBasicKeyStore::RegisterKeyPathTaprootLocked(const CPubKey& pubkey)
{
    if (!pubkey.IsCompressed() || !pubkey.IsValid()) {
        return;
    }
    const CXOnlyPubKey internal(pubkey.begin() + 1, 32);
    if (!internal.IsFullyValid()) {
        return;
    }
    const CPubKey tweaked = internal.CreateTapTweak(nullptr, nullptr);
    if (!tweaked.IsCompressed() || !tweaked.IsValid()) {
        return;
    }
    const CXOnlyPubKey outKey(tweaked.begin() + 1, 32);
    auto it = mapTaprootSpendInfo.find(outKey);
    if (it != mapTaprootSpendInfo.end() && (it->second.hasMerkleRoot || !it->second.tapLeafScripts.empty())) {
        return;
    }
    TaprootSpendInfo info;
    info.internalKeyID = pubkey.GetID();
    info.internalPubKey = internal;
    info.merkleRoot = uint256();
    info.hasMerkleRoot = false;
    mapTaprootSpendInfo[outKey] = std::move(info);
}

bool CBasicKeyStore::AddKeyPubKey(const CKey& key, const CPubKey& pubkey)
{
    LOCK(cs_KeyStore);
    mapKeys[pubkey.GetID()] = key;
    RegisterKeyPathTaprootLocked(pubkey);
    return true;
}

bool CBasicKeyStore::AddTaprootSpendInfo(const CXOnlyPubKey& outputKey, const TaprootSpendInfo& info)
{
    if (!outputKey.IsFullyValid()) {
        return false;
    }
    LOCK(cs_KeyStore);
    auto it = mapTaprootSpendInfo.find(outputKey);
    if (it != mapTaprootSpendInfo.end() &&
        (it->second.hasMerkleRoot || !it->second.tapLeafScripts.empty()) &&
        !info.hasMerkleRoot && info.tapLeafScripts.empty()) {
        // Keep existing script-tree commitment metadata, updating internal key linkage if missing
        if (it->second.internalKeyID.IsNull() && !info.internalKeyID.IsNull()) {
            it->second.internalKeyID = info.internalKeyID;
        }
        return true;
    }
    mapTaprootSpendInfo[outputKey] = info;
    return true;
}

bool CBasicKeyStore::GetTaprootSpendInfo(const CXOnlyPubKey& outputKey, TaprootSpendInfo& infoOut) const
{
    LOCK(cs_KeyStore);
    auto it = mapTaprootSpendInfo.find(outputKey);
    if (it == mapTaprootSpendInfo.end()) {
        return false;
    }
    infoOut = it->second;
    return true;
}

bool CBasicKeyStore::AddCScript(const CScript& redeemScript)
{
    if (redeemScript.size() > MAX_SCRIPT_ELEMENT_SIZE)
        return error("CBasicKeyStore::AddCScript() : redeemScripts > %i bytes are invalid", MAX_SCRIPT_ELEMENT_SIZE);

    uint256 witnessHash;
    CSHA256().Write(redeemScript.data(), redeemScript.size()).Finalize(witnessHash.begin());

    LOCK(cs_KeyStore);
    mapScripts[CScriptID(redeemScript)] = redeemScript;
    mapWitnessScripts[witnessHash] = redeemScript;
    return true;
}

bool CBasicKeyStore::AddWitnessScript(const CScript& witnessScript)
{
    if (witnessScript.size() > MAX_STANDARD_P2WSH_SCRIPT_SIZE)
        return error("CBasicKeyStore::AddWitnessScript() : witnessScripts > %i bytes are invalid", MAX_STANDARD_P2WSH_SCRIPT_SIZE);

    uint256 witnessHash;
    CSHA256().Write(witnessScript.data(), witnessScript.size()).Finalize(witnessHash.begin());

    LOCK(cs_KeyStore);
    mapWitnessScripts[witnessHash] = witnessScript;
    return true;
}

bool CBasicKeyStore::HaveCScript(const CScriptID& hash) const
{
    LOCK(cs_KeyStore);
    return mapScripts.count(hash) > 0;
}

bool CBasicKeyStore::GetCScript(const CScriptID& hash, CScript& redeemScriptOut) const
{
    LOCK(cs_KeyStore);
    ScriptMap::const_iterator mi = mapScripts.find(hash);
    if (mi != mapScripts.end()) {
        redeemScriptOut = (*mi).second;
        return true;
    }
    return false;
}

bool CBasicKeyStore::GetWitnessScript(const uint256& hash, CScript& witnessScriptOut) const
{
    LOCK(cs_KeyStore);
    WitnessScriptMap::const_iterator mi = mapWitnessScripts.find(hash);
    if (mi != mapWitnessScripts.end()) {
        witnessScriptOut = mi->second;
        return true;
    }
    return false;
}

static bool ExtractPubKey(const CScript &dest, CPubKey& pubKeyOut)
{
    //TODO: Use Solver to extract this?
    CScript::const_iterator pc = dest.begin();
    opcodetype opcode;
    std::vector<unsigned char> vch;
    if (!dest.GetOp(pc, opcode, vch) || vch.size() < 33 || vch.size() > 65)
        return false;
    pubKeyOut = CPubKey(vch);
    if (!pubKeyOut.IsFullyValid())
        return false;
    if (!dest.GetOp(pc, opcode, vch) || opcode != OP_CHECKSIG || dest.GetOp(pc, opcode, vch))
        return false;
    return true;
}

bool CBasicKeyStore::AddWatchOnly(const CScript& dest)
{
    LOCK(cs_KeyStore);
    setWatchOnly.insert(dest);
    CPubKey pubKey;
    if (ExtractPubKey(dest, pubKey))
        mapWatchKeys[pubKey.GetID()] = pubKey;
    return true;
}

bool CBasicKeyStore::RemoveWatchOnly(const CScript& dest)
{
    LOCK(cs_KeyStore);
    setWatchOnly.erase(dest);
    CPubKey pubKey;
    if (ExtractPubKey(dest, pubKey))
        mapWatchKeys.erase(pubKey.GetID());
    return true;
}

bool CBasicKeyStore::HaveWatchOnly(const CScript& dest) const
{
    LOCK(cs_KeyStore);
    return setWatchOnly.count(dest) > 0;
}

bool CBasicKeyStore::HaveWatchOnly() const
{
    LOCK(cs_KeyStore);
    return (!setWatchOnly.empty());
}

bool CBasicKeyStore::HaveKey(const CKeyID& address) const
{
    bool result;
    {
        LOCK(cs_KeyStore);
        result = (mapKeys.count(address) > 0);
    }
    return result;
}

void CBasicKeyStore::GetKeys(std::set<CKeyID>& setAddress) const
{
    setAddress.clear();
    {
        LOCK(cs_KeyStore);
        KeyMap::const_iterator mi = mapKeys.begin();
        while (mi != mapKeys.end()) {
            setAddress.insert((*mi).first);
            mi++;
        }
    }
}

bool CBasicKeyStore::GetKey(const CKeyID& address, CKey& keyOut) const
{
    {
        LOCK(cs_KeyStore);
        KeyMap::const_iterator mi = mapKeys.find(address);
        if (mi != mapKeys.end()) {
            keyOut = mi->second;
            return true;
        }
    }
    return false;
}
