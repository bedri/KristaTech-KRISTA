// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "adam.h"
#include "adam/adam_internal.h"
#include "crypto/bls.h"
#include "hash.h"
#include "keystore.h"
#include "primitives/block.h"
#include "script/standard.h"
#include "sync.h"
#include "util.h"
#include "utiltime.h"

RecursiveMutex cs_pos_coord_sigs;
std::map<uint256, CPoSCoordSigEntry> mapPoSCoordSigs;
std::map<uint256, CSeenPoSCoordReqEntry> mapSeenPoSCoordReqs;

bool RecordSeenPoSCoordReq(const uint256& reqHash, const CPubKey& targetCoordinator, const CBlockHeader& draftHeader, const uint256& adamSeed)
{
    LOCK(cs_pos_coord_sigs);
    if (mapSeenPoSCoordReqs.count(reqHash) > 0) {
        return false;
    }
    if (mapSeenPoSCoordReqs.size() >= 1000) {
        auto itOldest = mapSeenPoSCoordReqs.begin();
        for (auto it = mapSeenPoSCoordReqs.begin(); it != mapSeenPoSCoordReqs.end(); ++it) {
            if (it->second.nTime < itOldest->second.nTime) {
                itOldest = it;
            }
        }
        if (itOldest != mapSeenPoSCoordReqs.end()) {
            mapSeenPoSCoordReqs.erase(itOldest);
        }
    }
    CBlockHeader cleanHeader = draftHeader;
    cleanHeader.vAdamVRFProof.clear();
    cleanHeader.vAdamCoordinatorSig.clear();
    cleanHeader.vQuorumSig.clear();
    CSeenPoSCoordReqEntry entry;
    entry.targetCoordinator = targetCoordinator;
    entry.draftHeader = std::move(cleanHeader);
    entry.adamSeed = adamSeed;
    entry.nTime = GetTime();
    mapSeenPoSCoordReqs[reqHash] = std::move(entry);
    return true;
}

uint256 ComputePoSCoordRequestHash(const CBlock& block, const CPubKey& targetCoordinator)
{
    CHashWriter ss(SER_GETHASH, PROTOCOL_VERSION);
    static const std::string strDomain = "KRISTA_POS_COORD_REQ_V1";
    ss << strDomain;
    ss << block.nVersion;
    ss << block.hashPrevBlock;
    ss << block.hashMerkleRoot;
    ss << block.nTime;
    ss << block.nBits;
    ss << block.nNonce;
    ss << block.vAdamMiners;
    ss << block.vAdamSolutions;
    ss << block.vtx;
    ss << targetCoordinator;
    return ss.GetHash();
}

bool SignPoSCoordRequest(const CBlock& block, const uint256& reqHash, const CKeyStore& keystore, std::vector<unsigned char>& vchSigOut, int /*nHeight*/)
{
    vchSigOut.clear();
    if (!block.IsProofOfStake() || block.vtx.size() < 2 || block.vtx[1].vout.size() < 2) {
        return false;
    }
    CKeyID keyID;
    if (!block.vtx[1].vout[1].GetKeyIDFromUTXO(keyID)) {
        return false;
    }
    CKey key;
    if (!keystore.GetKey(keyID, key) || !key.IsValid()) {
        return false;
    }
    CBLSSecretKey blsKey = DeriveBLSFromCKey(key);
    if (!blsKey.IsValid()) {
        return false;
    }
    const std::string& dst = GetBLSDomainTag(BLSDomain::POS_COORD_REQ);
    return SignBLSWithECDSAFallback(reqHash, key, blsKey, vchSigOut, dst);
}

bool VerifyPoSCoordRequestAuth(const CBlock& block, const uint256& reqHash, const std::vector<unsigned char>& vchSig, bool enableP2PKH, int /*nHeight*/)
{
    if (vchSig.empty() || vchSig.size() > 512 || !HasExactBLSSignedDataEncoding(vchSig)) {
        return false;
    }
    if (!block.IsProofOfStake() || block.vtx.size() < 2 || block.vtx[1].vin.empty() || block.vtx[1].vout.size() < 2) {
        return false;
    }
    txnouttype whichType;
    std::vector<std::vector<unsigned char>> vSolutions;
    const CTxOut& txout = block.vtx[1].vout[1];
    if (!Solver(txout.scriptPubKey, whichType, vSolutions)) {
        return false;
    }
    CPubKey pubkey;
    if (whichType == TX_PUBKEY) {
        pubkey = CPubKey(vSolutions[0]);
    } else if (whichType == TX_PUBKEYHASH || whichType == TX_CLTV_TIMELOCK) {
        if (!enableP2PKH) {
            return false;
        }
        const CScript& scriptSig = block.vtx[1].vin[0].scriptSig;
        CScript::const_iterator pc = scriptSig.begin();
        opcodetype op1, op2;
        std::vector<unsigned char> vchSigIn, vchPubKeyIn;
        if (!scriptSig.GetOp(pc, op1, vchSigIn) || vchSigIn.empty() ||
            !scriptSig.GetOp(pc, op2, vchPubKeyIn) || vchPubKeyIn.empty()) {
            return false;
        }
        pubkey = CPubKey(vchPubKeyIn);
        if (!pubkey.IsValid() || pubkey.GetID() != CKeyID(uint160(vSolutions[0]))) {
            return false;
        }
    } else {
        return false;
    }
    if (!pubkey.IsValid()) {
        return false;
    }
    return VerifyBLSWithECDSAFallback(reqHash, pubkey, vchSig,
                                      GetBLSDomainTag(BLSDomain::POS_COORD_REQ),
                                      MakeActiveChainPinPredicate());
}
