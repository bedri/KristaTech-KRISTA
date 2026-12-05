// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "adam.h"
#include "adam/adam_internal.h"
#include "arith_uint256.h"
#include "chainparams.h"
#include "crypto/bls.h"
#include "evo/deterministicmns.h"
#include "main.h"
#include "primitives/block.h"
#include "sync.h"
#include "util.h"

std::string GetAdamPuzzleAlgoName(int algoIndex) {
    switch (algoIndex) {
        case 0: return "blake";
        case 1: return "bmw";
        case 2: return "groestl";
        case 3: return "jh";
        case 4: return "keccak";
        case 5: return "skein";
        case 6: return "luffa";
        case 7: return "cubehash";
        case 8: return "shavite";
        case 9: return "simd";
        case 10: return "echo";
        case 11: return "X11KVS";
        case 12: return "DoubleSHA256";
        case 13: return "hamsi";
        case 14: return "fugue";
        case 15: return "shabal";
        case 16: return "whirlpool";
        case 17: return "haval";
        default: return "DoubleSHA256";
    }
}

bool ResolveDip3OperatorBlsPubKey(const CPubKey& ownerPubKey, int nHeight, CBLSPubKey& blsPubKeyOut, const CBlockIndex* pindexRef) {
    blsPubKeyOut.Reset();
    if (!ownerPubKey.IsValid() || !deterministicMNManager) return false;
    int effHeight = nHeight;
    if (effHeight < 0) {
        if (pindexRef) {
            effHeight = pindexRef->nHeight + 1;
        } else {
            LOCK(cs_main);
            effHeight = chainActive.Tip() ? (chainActive.Height() + 1) : 0;
        }
    }
    const CBlockIndex* pListIndex = pindexRef;
    if (!pListIndex && effHeight > 0) {
        LOCK(cs_main);
        if (chainActive.Tip() && (effHeight - 1) <= chainActive.Height()) {
            pListIndex = chainActive[effHeight - 1];
        }
    }
    const dip3::CDeterministicMNListCPtr mnList = pListIndex
        ? deterministicMNManager->GetListForBlockPtr(pListIndex)
        : deterministicMNManager->GetListAtChainTipPtr();
    const dip3::CDeterministicMN* pmn = mnList->GetMNByOwner(ownerPubKey);
    if (!pmn || !pmn->state.IsValid() || !pmn->state.blsPubKeyOperator.IsValid()) {
        return false;
    }
    blsPubKeyOut = pmn->state.blsPubKeyOperator;
    return true;
}

bool ResolveDip3OwnerByOperatorBls(const CBLSPubKey& operatorBlsPubKey, int nHeight, CPubKey& ownerPubKeyOut, const CBlockIndex* pindexRef) {
    ownerPubKeyOut = CPubKey();
    if (!operatorBlsPubKey.IsValid() || !deterministicMNManager) return false;
    int effHeight = nHeight;
    if (effHeight < 0) {
        if (pindexRef) {
            effHeight = pindexRef->nHeight + 1;
        } else {
            LOCK(cs_main);
            effHeight = chainActive.Tip() ? (chainActive.Height() + 1) : 0;
        }
    }
    const CBlockIndex* pListIndex = pindexRef;
    if (!pListIndex && effHeight > 0) {
        LOCK(cs_main);
        if (chainActive.Tip() && (effHeight - 1) <= chainActive.Height()) {
            pListIndex = chainActive[effHeight - 1];
        }
    }
    const dip3::CDeterministicMNListCPtr mnList = pListIndex
        ? deterministicMNManager->GetListForBlockPtr(pListIndex)
        : deterministicMNManager->GetListAtChainTipPtr();
    const dip3::CDeterministicMN* pmn = mnList->GetMNByOperator(operatorBlsPubKey);
    if (!pmn || !pmn->state.IsValid() || !pmn->state.pubKeyOwner.IsValid()) {
        return false;
    }
    ownerPubKeyOut = pmn->state.pubKeyOwner;
    return true;
}

bool VerifyAdamOrDip3Signature(const uint256& hash, const CPubKey& ownerPubKey, const std::vector<unsigned char>& vchSig, int nHeight, const CBlockIndex* pindexRef, CBLSPubKey* pBlsPubKeyOut, CBLSSignature* pBlsSigOut, BLSDomain domain) {
    if (vchSig.empty() || !ownerPubKey.IsValid()) return false;
    if (!HasExactBLSSignedDataEncoding(vchSig)) return false;

    int effHeight = nHeight;
    if (effHeight < 0) {
        if (pindexRef) {
            effHeight = pindexRef->nHeight + 1;
        } else {
            LOCK(cs_main);
            effHeight = chainActive.Tip() ? (chainActive.Height() + 1) : 0;
        }
    }
    const std::string& dst = GetBLSDomainTag(domain);

    bool fUseDip3 = false;
    dip3::CDeterministicMNListCPtr mnList;
    if (deterministicMNManager) {
        fUseDip3 = true;
        const CBlockIndex* pListIndex = pindexRef;
        if (!pListIndex && effHeight > 0) {
            LOCK(cs_main);
            if (chainActive.Tip() && (effHeight - 1) <= chainActive.Height()) {
                pListIndex = chainActive[effHeight - 1];
            }
        }
        mnList = pListIndex
            ? deterministicMNManager->GetListForBlockPtr(pListIndex)
            : deterministicMNManager->GetListAtChainTipPtr();
        const dip3::CDeterministicMN* pmn = mnList->GetMNByOwner(ownerPubKey);
        if (pmn) {
            if (pmn->state.IsValid() && pmn->state.blsPubKeyOperator.IsValid()) {
                return VerifyDip3OperatorBLS(hash, pmn->state.blsPubKeyOperator, vchSig, pBlsPubKeyOut, pBlsSigOut, dst);
            }
            return false;
        }
    }

    CBLSPubKey extractedBlsPk;
    if (!ExtractBLSPubKeyFromSignedData(vchSig, extractedBlsPk) || !extractedBlsPk.IsValid()) {
        return false;
    }
    const PinActivePredicate pinPred = MakeActiveChainPinPredicate(pindexRef);
    if (IsBLSPubKeyPinnedToOther(ownerPubKey, extractedBlsPk, pinPred)) {
        return false;
    }
    if (fUseDip3 && mnList && mnList->HasOperator(extractedBlsPk)) {
        return false;
    }
    const int nPoolH = pindexRef ? pindexRef->nHeight : (effHeight > 0 ? (effHeight - 1) : -1);
    if (nPoolH >= 0) {
        const CAdamMinerPoolSnapshotCPtr poolSnap = GetAdamMinerPoolSnapshot(nPoolH, nullptr, pindexRef);
        auto itPin = poolSnap->mapPoolBlsKeys.find(ownerPubKey);
        if (itPin != poolSnap->mapPoolBlsKeys.end() && itPin->second.IsValid() && extractedBlsPk != itPin->second) {
            return false;
        }
        auto itOwner = poolSnap->mapBlsToOwner.find(extractedBlsPk);
        if (itOwner != poolSnap->mapBlsToOwner.end() && itOwner->second != ownerPubKey) {
            return false;
        }
    }
    if (!VerifyBLSWithECDSAFallback(hash, ownerPubKey, vchSig, dst, pinPred)) {
        return false;
    }
    if (pBlsPubKeyOut || pBlsSigOut) {
        try {
            CDataStream ss(vchSig, SER_NETWORK, PROTOCOL_VERSION);
            CBLSSignedData signedData;
            ss >> signedData;
            if (!ss.empty()) return false;
            if (pBlsPubKeyOut) *pBlsPubKeyOut = signedData.blsPubKey;
            if (pBlsSigOut) *pBlsSigOut = signedData.blsSig;
        } catch (...) {
            return false;
        }
    }
    return true;
}

bool HasExactAdamSolutionEncoding(const std::vector<unsigned char>& vchSolution) {
    if (vchSolution.empty()) {
        return false;
    }
    try {
        CDataStream ss(vchSolution, SER_NETWORK, PROTOCOL_VERSION);
        uint32_t nNonce;
        std::vector<unsigned char> vchSig;
        ss >> nNonce >> vchSig;
        return ss.empty() && HasExactBLSSignedDataEncoding(vchSig);
    } catch (...) {
        return false;
    }
}

bool VerifyAdamSolution(const uint256& hashPrevBlock, const uint256& hashAdamSeed, const CPubKey& minerKey, const std::vector<unsigned char>& vchSolution, unsigned int nBits, int nVersion, int nHeight, int knownMinerIdx, const CCoinsViewCache* pView) {
    if (vchSolution.empty()) {
        return false;
    }
    try {
        CDataStream ss(vchSolution, SER_NETWORK, PROTOCOL_VERSION);
        uint32_t nNonce;
        std::vector<unsigned char> vchSig;
        ss >> nNonce >> vchSig;
        if (!ss.empty()) {
            return false;
        }

        unsigned char inputBuf[104];
        const unsigned int keyLen = minerKey.size();
        memcpy(inputBuf, hashAdamSeed.begin(), 32);
        inputBuf[32] = static_cast<unsigned char>(keyLen);
        if (keyLen > 0) {
            memcpy(inputBuf + 33, minerKey.begin(), keyLen);
        }
        WriteLE32(inputBuf + 33 + keyLen, nNonce);
        const size_t inputLen = 37 + keyLen;

        const CBlockIndex* pindexRef = nullptr;
        int effHeight = nHeight;
        if (!hashPrevBlock.IsNull()) {
            LOCK(cs_main);
            auto itPrev = mapBlockIndex.find(hashPrevBlock);
            if (itPrev != mapBlockIndex.end() && itPrev->second) {
                pindexRef = itPrev->second;
                if (effHeight < 0) effHeight = pindexRef->nHeight + 1;
            }
        }
        if (effHeight > 0) {
            if (!minerKey.IsValid() || !minerKey.IsCompressed() || minerKey.size() != 33) {
                return false;
            }
        }

        uint256 scaledTarget;
        const bool fCheckTarget = !Params().IsRegTestNet();
        if (fCheckTarget) {
            bool fNegative = false;
            bool fOverflow = false;
            uint256 bnTarget;
            bnTarget.SetCompact(nBits, &fNegative, &fOverflow);
            if (fNegative || bnTarget.IsNull() || fOverflow) return false;

            int height = nHeight;
            if (height == -1) {
                if (pindexRef) {
                    height = pindexRef->nHeight + 1;
                } else {
                    LOCK(cs_main);
                    BlockMap::iterator mi = mapBlockIndex.find(hashPrevBlock);
                    if (mi != mapBlockIndex.end() && mi->second) {
                        height = mi->second->nHeight + 1;
                    } else {
                        height = chainActive.Height() + 1;
                    }
                }
            }
            const auto& consensusParams = Params().GetConsensus();
            int shift = consensusParams.nAdamDifficultyShiftV2;
            scaledTarget = bnTarget << shift;
            uint256 powLimit = consensusParams.powLimit;
            if (scaledTarget > powLimit || scaledTarget < bnTarget) {
                scaledTarget = powLimit;
            }
        }
        auto meetsTarget = [&](const uint256& h) -> bool {
            return !fCheckTarget || h <= scaledTarget;
        };

        uint256 puzzleHash;
        bool verifyRes = false;
        if (nVersion >= 12) {
            auto computeV12PuzzleHash = [&](int idx) -> uint256 {
                int algo1 = -1, algo2 = -1, algo3 = -1;
                GetAdam3PermutationAlgos(hashPrevBlock, minerKey, algo1, algo2, algo3);
                uint256 hash3 = CalculateAdamPuzzleHash(algo3, inputBuf, inputBuf + inputLen);
                int i_factor = idx + 1;
                arith_uint256 val1 = UintToArith256(hash3) * i_factor;
                uint256 multiplied1 = ArithToUint256(val1);
                uint256 hash2 = CalculateAdamPuzzleHash(algo2, multiplied1.begin(), multiplied1.begin() + 32);
                arith_uint256 val2 = UintToArith256(hash2) * i_factor;
                uint256 multiplied2 = ArithToUint256(val2);
                return CalculateAdamPuzzleHash(algo1, multiplied2.begin(), multiplied2.begin() + 32);
            };

            int minerIdx = knownMinerIdx;
            if (minerIdx >= 0) {
                puzzleHash = computeV12PuzzleHash(minerIdx);
                if (meetsTarget(puzzleHash)) {
                    verifyRes = VerifyAdamOrDip3Signature(puzzleHash, minerKey, vchSig, effHeight, pindexRef, nullptr, nullptr, BLSDomain::ADAM_SOL);
                }
            }
            if (!verifyRes) {
                std::vector<CPubKey> vExpectedMiners;
                std::vector<CPubKey> vStandbyMiners;
                CPubKey expectedCoordinator;
                int poolIdx = -1;
                if (SelectAdamNodes(hashAdamSeed, Params().GetConsensus(), vExpectedMiners, expectedCoordinator, nHeight, pView, &vStandbyMiners, pindexRef)) {
                    for (size_t i = 0; i < vExpectedMiners.size(); ++i) {
                        if (vExpectedMiners[i] == minerKey) {
                            poolIdx = (int)i;
                            break;
                        }
                    }
                    if (poolIdx < 0) {
                        for (size_t s = 0; s < vStandbyMiners.size(); ++s) {
                            if (vStandbyMiners[s] == minerKey) {
                                poolIdx = (int)vExpectedMiners.size() + (int)s;
                                break;
                            }
                        }
                    }
                }
                if (poolIdx >= 0 && poolIdx != minerIdx) {
                    puzzleHash = computeV12PuzzleHash(poolIdx);
                    if (meetsTarget(puzzleHash)) {
                        verifyRes = VerifyAdamOrDip3Signature(puzzleHash, minerKey, vchSig, effHeight, pindexRef, nullptr, nullptr, BLSDomain::ADAM_SOL);
                    }
                }
            }
        } else {
            puzzleHash = CalculateAdamPuzzleHash(12, inputBuf, inputBuf + inputLen);
            if (!meetsTarget(puzzleHash)) {
                return false;
            }
            verifyRes = VerifyAdamOrDip3Signature(puzzleHash, minerKey, vchSig, effHeight, pindexRef, nullptr, nullptr, BLSDomain::ADAM_SOL);
        }

        if (!verifyRes) {
            return false;
        }

        return true;
    } catch (...) {
        return false;
    }
}

bool VerifyAdamVRFProof(const uint256& prevSeed, const std::vector<unsigned char>& vchProof, const CPubKey& coordinatorKey, int nHeight, const CBlockIndex* pindexRef) {
    if (vchProof.empty()) return false;
    return VerifyAdamOrDip3Signature(prevSeed, coordinatorKey, vchProof, nHeight, pindexRef, nullptr, nullptr, BLSDomain::ADAM_VRF);
}

bool VerifyAdamCoordinatorSig(const CBlockHeader& block, const CPubKey& coordinatorKey, const uint256* pBlockHash, int nHeight, const CBlockIndex* pindexRef) {
    if (block.vAdamCoordinatorSig.empty()) {
        LogPrintf("VerifyAdamCoordinatorSig: Signature is empty!\n");
        return false;
    }
    const CBlockIndex* pPrevRef = pindexRef;
    int effHeight = nHeight;
    if ((!pPrevRef || effHeight < 0) && !block.hashPrevBlock.IsNull()) {
        LOCK(cs_main);
        auto itPrev = mapBlockIndex.find(block.hashPrevBlock);
        if (itPrev != mapBlockIndex.end() && itPrev->second) {
            if (!pPrevRef) pPrevRef = itPrev->second;
            if (effHeight < 0) effHeight = pPrevRef->nHeight + 1;
        }
    }
    const uint256 blockHash = pBlockHash ? *pBlockHash : block.GetHash();
    bool result = VerifyAdamOrDip3Signature(blockHash, coordinatorKey, block.vAdamCoordinatorSig, effHeight, pPrevRef, nullptr, nullptr, BLSDomain::ADAM_COORD);
    LogPrint(BCLog::MASTERNODE, "VerifyAdamCoordinatorSig: key: %s, hash: %s, sig_size: %d, result: %d\n",
        coordinatorKey.GetID().ToString(), blockHash.ToString(), block.vAdamCoordinatorSig.size(), result);
    LogPrint(BCLog::MASTERNODE, "VerifyAdamCoordinatorSig details: ver=%d, prev=%s, merkle=%s, time=%u, bits=%08x, nonce=%u, miners=%d, solutions=%d, vrf=%d, sig=%d\n",
        block.nVersion, block.hashPrevBlock.ToString(), block.hashMerkleRoot.ToString(), block.nTime, block.nBits, block.nNonce,
        block.vAdamMiners.size(), block.vAdamSolutions.size(), block.vAdamVRFProof.size(), block.vAdamCoordinatorSig.size());
    return result;
}
