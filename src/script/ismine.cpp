// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2014 The Bitcoin developers
// Copyright (c) 2016-2019 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "ismine.h"

#include "key.h"
#include "keystore.h"
#include "script/script.h"
#include "script/sign.h"
#include "script/standard.h"
#include "util.h"



typedef std::vector<unsigned char> valtype;

unsigned int HaveKeys(const std::vector<valtype>& pubkeys, const CKeyStore& keystore)
{
    unsigned int nResult = 0;
    for (const valtype& pubkey : pubkeys) {
        CKeyID keyID = CPubKey(pubkey).GetID();
        if(keystore.HaveKey(keyID))
            ++nResult;
    }
    return nResult;
}

isminetype IsMine(const CKeyStore& keystore, const CTxDestination& dest)
{
    CScript script = GetScriptForDestination(dest);
    return IsMine(keystore, script);
}

isminetype IsMine(const CKeyStore& keystore, const CScript& scriptPubKey)
{
    std::vector<valtype> vSolutions;
    txnouttype whichType;
    if(!Solver(scriptPubKey, whichType, vSolutions)) {
        if(keystore.HaveWatchOnly(scriptPubKey)) {
            return ISMINE_WATCH_ONLY;
        }

        return ISMINE_NO;
    }

    CKeyID keyID;
    switch (whichType) {
    case TX_NONSTANDARD:
    case TX_NULL_DATA:
        break;
    case TX_PUBKEY:
        keyID = CPubKey(vSolutions[0]).GetID();
        if(keystore.HaveKey(keyID))
            return ISMINE_SPENDABLE;
        break;
    case TX_PUBKEYHASH:
    case TX_ADAM_COINLOCK:
    case TX_ADAM_POWLOCK:
    case TX_CLTV_TIMELOCK:
        keyID = CKeyID(uint160(vSolutions[0]));
        if(keystore.HaveKey(keyID))
            return ISMINE_SPENDABLE;
        break;
    case TX_SCRIPTHASH: {
        CScriptID scriptID = CScriptID(uint160(vSolutions[0]));
        CScript subscript;
        if(keystore.GetCScript(scriptID, subscript)) {
            isminetype ret = IsMine(keystore, subscript);
            if(ret != ISMINE_NO)
                return ret;
        }
        break;
    }
    case TX_MULTISIG: {
        // Only consider transactions "mine" if we own ALL the
        // keys involved. multi-signature transactions that are
        // partially owned (somebody else has a key that can spend
        // them) enable spend-out-from-under-you attacks, especially
        // in shared-wallet situations.
        std::vector<valtype> keys(vSolutions.begin() + 1, vSolutions.begin() + vSolutions.size() - 1);
        if(HaveKeys(keys, keystore) == keys.size())
            return ISMINE_SPENDABLE;
        break;
    }
    case TX_MESCAL_CONTRACT: {
        if ((scriptPubKey.size() == 36 && scriptPubKey[0] == 33 && scriptPubKey[34] == OP_CHECKSIGVERIFY && scriptPubKey[35] == OP_1) ||
            (scriptPubKey.size() == 68 && scriptPubKey[0] == 65 && scriptPubKey[66] == OP_CHECKSIGVERIFY && scriptPubKey[67] == OP_1)) {
            CPubKey pubKey(scriptPubKey.begin() + 1, scriptPubKey.begin() + 1 + scriptPubKey[0]);
            if (pubKey.IsValid() && keystore.HaveKey(pubKey.GetID()))
                return ISMINE_SPENDABLE;
        }
        CScriptID mescalScriptID(scriptPubKey);
        if (keystore.HaveCScript(mescalScriptID)) {
            return ISMINE_WATCH_ONLY;
        }
        break;
    }
    case TX_WITNESS_V0_KEYHASH: {
        keyID = CKeyID(uint160(vSolutions[0]));
        if (keystore.HaveKey(keyID)) {
            CPubKey pubkey;
            if (keystore.GetPubKey(keyID, pubkey) && pubkey.IsCompressed()) {
                return ISMINE_SPENDABLE;
            }
        }
        break;
    }
    case TX_WITNESS_V0_SCRIPTHASH: {
        CScript subscript;
        if (keystore.GetWitnessScript(uint256(vSolutions[0]), subscript)) {
            isminetype ret = IsMine(keystore, subscript);
            if (ret != ISMINE_NO)
                return ret;
        }
        break;
    }
    case TX_WITNESS_V1_ANCHOR:
    case TX_WITNESS_UNKNOWN:
        break;
    case TX_WITNESS_V1_TAPROOT: {
        if (vSolutions.size() == 1 && vSolutions[0].size() == 32) {
            const CXOnlyPubKey qXOnly(vSolutions[0].data(), 32);
            TaprootSpendInfo tapInfo;
            if (keystore.GetTaprootSpendInfo(qXOnly, tapInfo)) {
                if (!tapInfo.internalKeyID.IsNull() && keystore.HaveKey(tapInfo.internalKeyID)) {
                    return ISMINE_SPENDABLE;
                }
                for (const auto& leafKv : tapInfo.tapLeafScripts) {
                    if (IsMine(keystore, leafKv.second.first) & ISMINE_SPENDABLE) {
                        return ISMINE_SPENDABLE;
                    }
                }
            }
            for (unsigned char prefix : {0x02, 0x03}) {
                std::vector<unsigned char> vchCompressed(33);
                vchCompressed[0] = prefix;
                memcpy(vchCompressed.data() + 1, vSolutions[0].data(), 32);
                CPubKey candidatePubKey(vchCompressed);
                if (candidatePubKey.IsValid() && keystore.HaveKey(candidatePubKey.GetID())) {
                    return ISMINE_WATCH_ONLY;
                }
            }
            CScriptID tapScriptID(scriptPubKey);
            if (keystore.HaveCScript(tapScriptID)) {
                return ISMINE_WATCH_ONLY;
            }
        }
        break;
    }
    }

    if (keystore.HaveWatchOnly(scriptPubKey)) {
        return ISMINE_WATCH_ONLY;
    }

    return ISMINE_NO;
}
