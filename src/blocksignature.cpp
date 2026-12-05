// Copyright (c) 2017-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "blocksignature.h"
#include "adam.h"
#include "main.h"
#include "chainparams.h"
#include "crypto/bls.h"
#include "wallet/wallet.h"
#include "activemasternodeman.h"

bool SignBlockWithKey(CBlock& block, const CKey& key, const CBLSSecretKey& blsKey, int nHeight)
{
    if (!blsKey.IsValid())
        return error("%s: invalid BLS key passed for signing", __func__);
    const std::string dst = GetBLSDomainTag(BLSDomain::POS_BLOCK);
    if (!SignBLSWithECDSAFallback(block.GetHash(), key, blsKey, block.vchBlockSig, dst))
        return error("%s: failed to sign block hash with key", __func__);

    return true;
}

bool SignBlock(CBlock& block, const CKeyStore& keystore, int nHeight)
{
    CKeyID keyID;
    if (block.IsProofOfWork()) {
        bool fFoundID = false;
        for (const CTxOut& txout :block.vtx[0].vout) {
            if (!txout.GetKeyIDFromUTXO(keyID))
                continue;
            fFoundID = true;
            break;
        }
        if (!fFoundID)
            return error("%s: failed to find key for PoW", __func__);
    } else {
        if (!block.vtx[1].vout[1].GetKeyIDFromUTXO(keyID))
            return error("%s: failed to find key for PoS", __func__);
    }

    CKey key;
    if (!keystore.GetKey(keyID, key))
        return error("%s: failed to get key from keystore", __func__);

    CBLSSecretKey blsKey = DeriveBLSFromCKey(key);
    if (!blsKey.IsValid()) {
        const CWallet* pwallet = dynamic_cast<const CWallet*>(&keystore);
        if (pwallet) {
            LOCK(pwallet->cs_wallet);
            pwallet->GetBLSKey(keyID, blsKey);
        }
    }
    if (!blsKey.IsValid()) {
        for (const auto& activeMasternode : amnodeman.GetActiveMasternodesCopy()) {
            if (activeMasternode.pubKeyMasternode.GetID() == keyID && activeMasternode.blsKeyMasternode.IsValid()) {
                blsKey = activeMasternode.blsKeyMasternode;
                break;
            }
        }
    }

    if (!blsKey.IsValid())
        return error("%s: no direct BLS key associated with staking/mining key %s", __func__, keyID.ToString());

    return SignBlockWithKey(block, key, blsKey, nHeight);
}

bool CheckBlockSignature(const CBlock& block, const bool enableP2PKH, int nHeight)
{
    // if we have already a checkpoint newer than this block 
    // then bypass the signature check
    if (block.nTime <= Params().Checkpoints().nTimeLastCheckpoint)
        return true;

    if (block.IsProofOfWork())
        return block.vchBlockSig.empty();

    if (block.vchBlockSig.empty())
        return error("%s: vchBlockSig is empty!", __func__);

    /** Each block is signed by the private key of the input that is staked.
     * UTXO: The public key that signs must match the public key associated with the first utxo of the coinstake tx.
     */
    if (block.vtx.size() < 2 || block.vtx[1].vout.size() < 2)
        return false;

    CPubKey pubkey;

    txnouttype whichType;
    std::vector<valtype> vSolutions;
    const CTxOut& txout = block.vtx[1].vout[1];
    if (!Solver(txout.scriptPubKey, whichType, vSolutions))
        return false;

    if (!enableP2PKH) {
        // Before v5 activation, P2PKH was always failing.
        if (whichType == TX_PUBKEYHASH) {
            return false;
        }
    }

    if (whichType == TX_PUBKEY) {
        if (vSolutions.empty())
            return false;
        valtype& vchPubKey = vSolutions[0];
        pubkey = CPubKey(vchPubKey);
    } else if (whichType == TX_PUBKEYHASH || whichType == TX_CLTV_TIMELOCK) {
        if (block.vtx[1].vin.empty() || vSolutions.empty() || vSolutions[0].size() != 20)
            return false;
        const CTxIn& txin = block.vtx[1].vin[0];
        if (txin.scriptSig.size() == 73 || txin.scriptSig.empty()) {
            // Legacy P2PK scriptsig only contains signature (no pubkey to recover for P2PKH block signature check)
            return false;
        }
        CScript::const_iterator pc = txin.scriptSig.begin();
        opcodetype op1 = OP_INVALIDOPCODE;
        opcodetype op2 = OP_INVALIDOPCODE;
        std::vector<unsigned char> vchSigIn;
        std::vector<unsigned char> vchPubKeyIn;
        if (!txin.scriptSig.GetOp(pc, op1, vchSigIn) || vchSigIn.empty() ||
            !txin.scriptSig.GetOp(pc, op2, vchPubKeyIn) || vchPubKeyIn.empty() ||
            pc != txin.scriptSig.end()) {
            return false;
        }
        pubkey = CPubKey(vchPubKeyIn);
        if (!pubkey.IsValid() || pubkey.GetID() != CKeyID(uint160(vSolutions[0]))) {
            return false;
        }
    }

    if (!pubkey.IsValid())
        return error("%s: invalid pubkey %s", __func__, HexStr(pubkey));

    return VerifyBLSWithECDSAFallback(block.GetHash(), pubkey, block.vchBlockSig,
                                      GetBLSDomainTag(BLSDomain::POS_BLOCK),
                                      MakeActiveChainPinPredicate(block.hashPrevBlock));
}
