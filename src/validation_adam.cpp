// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "validation_adam.h"

#include "adam.h"
#include "chain.h"
#include "chainparams.h"
#include "consensus/consensus.h"
#include "consensus/params.h"
#include "consensus/validation.h"
#include "crypto/bls.h"
#include "evo/deterministicmns.h"
#include "llmq.h"
#include "main.h"
#include "primitives/block.h"
#include "streams.h"
#include "sync.h"
#include "util.h"
#include "version.h"

#include <algorithm>
#include <iterator>
#include <map>
#include <set>
#include <vector>

bool CheckAdamBlockLlmqRules(
    const CBlock& block,
    CValidationState& state,
    bool fCheckSig,
    const CCoinsViewCache* pView,
    const CBlockIndex* pindexPrev,
    int nHeight,
    bool fBlockOfflineSync,
    bool fHasDip3List,
    const uint256& hashBlock,
    const std::function<bool(const CPubKey&, const CBLSPubKey&)>& checkIntraBlockBlsConsistency)
{
    if (!pindexPrev) {
        return true;
    }

    if (Params().GetConsensus().NetworkUpgradeActive(nHeight, Consensus::UPGRADE_MODELD)) {
        const Consensus::Params& consensus = Params().GetConsensus();
        if (block.nVersion != 12) {
            return state.DoS(100, false, REJECT_INVALID, "bad-version", false, "block version must be 12 for MPA consensus");
        }

        if (fCheckSig && IsModelDActive(nHeight) && !Params().IsRegTestNet() && nHeight > consensus.nAdamQuorumEnforcementHeight && block.vQuorumSig.empty()) {
            return state.DoS(100, false, REJECT_INVALID, "missing-quorum-sig", false, "missing LLMQ quorum signature");
        }

        if (fCheckSig && !block.vQuorumSig.empty()) {
            llmq::CQuorumSignature qsigCheck;
            try {
                CDataStream ss(block.vQuorumSig, SER_NETWORK, PROTOCOL_VERSION);
                ss >> qsigCheck;
                if (!ss.empty() || !qsigCheck.IsPopulated()) {
                    return state.DoS(100, false, REJECT_INVALID, "bad-quorum-sig-format", false, "malformed or trailing bytes in LLMQ quorum signature");
                }
            } catch (...) {
                return state.DoS(100, false, REJECT_INVALID, "bad-quorum-sig-format", false, "failed to deserialize LLMQ quorum signature");
            }
        }

        if (fCheckSig && !fBlockOfflineSync) {
            // Validate LLMQ Quorum Signature for Version 12 blocks
            if (IsModelDActive(nHeight)) {
                llmq::CQuorum quorum = llmq::GetActiveQuorum(nHeight, pindexPrev, pView);
                if (!quorum.members.empty()) {
                    if (block.vQuorumSig.empty()) {
                        return state.DoS(100, false, REJECT_INVALID, "missing-quorum-sig", false, "missing LLMQ quorum signature");
                    }
                    llmq::CQuorumSignature qsig;
                    try {
                        CDataStream ss(block.vQuorumSig, SER_NETWORK, PROTOCOL_VERSION);
                        ss >> qsig;
                        if (!ss.empty() || !qsig.IsPopulated()) {
                            return state.DoS(100, false, REJECT_INVALID, "bad-quorum-sig-format", false, "malformed or trailing bytes in LLMQ quorum signature");
                        }
                    } catch (...) {
                        return state.DoS(100, false, REJECT_INVALID, "bad-quorum-sig-format", false, "failed to deserialize LLMQ quorum signature");
                    }

                    std::vector<std::pair<CPubKey, CBLSPubKey>> vVerifiedSigners;
                    if (!qsig.Verify(hashBlock, quorum, pindexPrev, BLSDomain::LLMQ_BLOCK, nHeight, &vVerifiedSigners)) {
                        const int nQuorumRejectDoS = (fHasDip3List && !fBlockOfflineSync) ? 100 : 0;
                        return state.DoS(nQuorumRejectDoS, false, REJECT_INVALID, "bad-quorum-sig-verify", false, "LLMQ quorum signature verification failed");
                    }
                    for (const auto& signerEntry : vVerifiedSigners) {
                        if (signerEntry.first.IsValid() && signerEntry.second.IsValid() &&
                            !checkIntraBlockBlsConsistency(signerEntry.first, signerEntry.second)) {
                            return state.DoS(100, false, REJECT_INVALID, "bad-intra-block-bls-key", false, "conflicting BLS public keys for same secp256k1 identity within block");
                        }
                    }
                } else {
                    // If there are no masternodes active yet (e.g. at the start of regtest),
                    // allow block without quorum signature to avoid getting stuck.
                    if (!Params().IsRegTestNet() && nHeight > consensus.nAdamQuorumEnforcementHeight) {
                        return state.DoS(100, false, REJECT_INVALID, "empty-quorum-members", false, "LLMQ elected quorum is empty");
                    }
                }
            }
        }
    }
    return true;
}

bool CheckAdamBlockConsensus(
    const CBlock& block,
    CValidationState& state,
    bool fCheckSig,
    const CCoinsViewCache* pView,
    int nHeight,
    bool fBlockOfflineSync,
    bool fHasDip3List,
    const uint256& hashBlock,
    const std::function<bool(const CPubKey&, const CBLSPubKey&)>& checkIntraBlockBlsConsistency)
{
    int nAdamActualHeight = nHeight;
    if (nAdamActualHeight == 0 && !block.vtx.empty() && !block.vtx[0].vin.empty()) {
        const CScript& scriptSig = block.vtx[0].vin[0].scriptSig;
        CScript::const_iterator pc = scriptSig.begin();
        opcodetype opcode;
        std::vector<unsigned char> vch;
        if (scriptSig.GetOp(pc, opcode, vch) && !vch.empty()) {
            try {
                CScriptNum nHeightNum(vch, false);
                nAdamActualHeight = nHeightNum.getint();
            } catch (...) {}
        }
    }

    const Consensus::Params& consensus = Params().GetConsensus();
    if (hashBlock != consensus.hashGenesisBlock &&
        (block.nVersion >= 12 || (block.IsProofOfWork() && IsAdamActive(nAdamActualHeight, consensus) && nAdamActualHeight < 10000000))) {
        // 1. Verify block version
        if (block.nVersion < 12) {
            return state.DoS(100, error("CheckBlock() : ADAM block version must be >= 12"),
                REJECT_INVALID, "bad-version");
        }
        
        // Resolve pindexPrev to compute the rolling seed
        CBlockIndex* pindexPrev = nullptr;
        {
            LOCK(cs_main);
            if (chainActive.Tip() != nullptr && chainActive.Tip()->GetBlockHash() == block.hashPrevBlock) {
                pindexPrev = chainActive.Tip();
            } else {
                BlockMap::iterator mi = mapBlockIndex.find(block.hashPrevBlock);
                if (mi != mapBlockIndex.end() && (*mi).second) {
                    pindexPrev = (*mi).second;
                }
            }
        }
        
        if (pindexPrev == nullptr) {
            return state.DoS(100, error("CheckBlock() : predecessor index not found for ADAM block"),
                REJECT_INVALID, "bad-adam-predecessor");
        }
        if (nAdamActualHeight == 0) {
            nAdamActualHeight = pindexPrev->nHeight + 1;
        }
        if (block.nVersion >= 12 && !consensus.NetworkUpgradeActive(nAdamActualHeight, Consensus::UPGRADE_MODELD)) {
            return state.DoS(100, error("CheckBlock() : rejected v12+ block version %d before UPGRADE_MODELD at height %d",
                                         block.nVersion, nAdamActualHeight),
                             REJECT_INVALID, "bad-version");
        }
        if (!fVerifyingBlocks && !fReindex && !fImporting && !Params().IsRegTestNet()) {
            LOCK(cs_main);
            const int nChainHeight = chainActive.Height();
            const int nMaxReorgDepth = GetArg("-maxreorg", DEFAULT_MAX_REORG_DEPTH);
            if (nMaxReorgDepth > 0 && nChainHeight - nAdamActualHeight >= nMaxReorgDepth) {
                return state.DoS(1, error("CheckBlock() : forked ADAM block older than max reorganization depth (height %d, tip %d)",
                                          nAdamActualHeight, nChainHeight),
                                 REJECT_INVALID, "bad-adam-deep-fork");
            }
        }
        
        uint256 adamSeed = GetAdamSeed(pindexPrev);
        int64_t nBlockTimeDiff = std::max<int64_t>(0, block.GetBlockTime() - pindexPrev->GetBlockTime());
        int threshold = consensus.GetAdamEffectiveThreshold(nAdamActualHeight, nBlockTimeDiff);
        bool fAllowCoordinatorRotation = (nBlockTimeDiff >= ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS);

        if (!fBlockOfflineSync || Params().IsRegTestNet()) {
            // 2. Select expected miners and coordinator
            std::vector<CPubKey> vExpectedMiners;
            std::vector<CPubKey> vStandbyMiners;
            CPubKey expectedCoordinator;

            if (!SelectAdamNodes(adamSeed, consensus, vExpectedMiners, expectedCoordinator, nAdamActualHeight, pView, &vStandbyMiners, pindexPrev)) {
                return state.DoS(100, error("CheckBlock() : failed to select ADAM nodes"),
                    REJECT_INVALID, "bad-adam-election");
            }

            if (block.vAdamSolutions.size() != block.vAdamMiners.size()) {
                return state.DoS(100, error("CheckBlock() : solutions size mismatch"),
                    REJECT_INVALID, "bad-adam-solutions-size");
            }

            if (!ValidateAdamCommitteeForTime(
                    block.hashPrevBlock, adamSeed, nAdamActualHeight, nBlockTimeDiff,
                    block.nBits, block.nVersion, block.vAdamMiners, block.vAdamSolutions,
                    vExpectedMiners, vStandbyMiners, nullptr, pView)) {
                LogPrintf("CheckBlock: miners mismatch! height: %d, version: %d, block.vAdamMiners.size(): %d, vExpectedMiners.size(): %d\n",
                    nAdamActualHeight, block.nVersion, block.vAdamMiners.size(), vExpectedMiners.size());
                for (size_t i = 0; i < block.vAdamMiners.size(); ++i) {
                    LogPrintf("  block miner %d: %s\n", i, block.vAdamMiners[i].GetID().ToString());
                }
                for (size_t i = 0; i < vExpectedMiners.size(); ++i) {
                    LogPrintf("  expected miner %d: %s\n", i, vExpectedMiners[i].GetID().ToString());
                }
                return state.DoS((fHasDip3List && !fBlockOfflineSync) ? 100 : 0, error("CheckBlock() : elected miners mismatch"),
                    REJECT_INVALID, "bad-adam-miners");
            }
            
            // 4. Verify partial solutions
            int validSolutionsCount = 0;
            size_t minersToVerify = block.vAdamMiners.size();
            for (size_t i = 0; i < minersToVerify; ++i) {
                if (!block.vAdamSolutions[i].empty()) {
                    if (VerifyAdamSolution(block.hashPrevBlock, adamSeed, block.vAdamMiners[i], block.vAdamSolutions[i], block.nBits, block.nVersion, pindexPrev->nHeight + 1, (int)i, pView)) {
                        validSolutionsCount++;
                        try {
                            CDataStream ssSol(block.vAdamSolutions[i], SER_NETWORK, PROTOCOL_VERSION);
                            uint32_t nNonce = 0;
                            std::vector<unsigned char> vchSig;
                            ssSol >> nNonce >> vchSig;
                            CBLSPubKey solBlsPk;
                            if (ExtractBLSPubKeyFromSignedData(vchSig, solBlsPk) &&
                                !checkIntraBlockBlsConsistency(block.vAdamMiners[i], solBlsPk)) {
                                return state.DoS(100, error("CheckBlock() : conflicting BLS public keys for validator at index %u", (unsigned int)i),
                                    REJECT_INVALID, "bad-intra-block-bls-key");
                            }
                        } catch (...) {}
                    } else if (nAdamActualHeight > consensus.nAdamQuorumEnforcementHeight) {
                        return state.DoS(100, error("CheckBlock() : invalid non-empty ADAM solution at index %u", (unsigned int)i),
                            REJECT_INVALID, "bad-adam-solution-invalid");
                    }
                }
            }

            if (nAdamActualHeight > consensus.nAdamQuorumEnforcementHeight && validSolutionsCount < threshold) {
                return state.DoS(0, error("CheckBlock() : quorum threshold not met (valid=%d vs threshold=%d)", 
                    validSolutionsCount, threshold),
                    REJECT_INVALID, "bad-adam-quorum");
            }
            
            CPubKey signingCoordinator = expectedCoordinator;
            bool fCoordSigChecked = false;
            bool fCoordSigValid = false;
            if (block.nVersion >= 12 && (fCheckSig || !block.vAdamCoordinatorSig.empty())) {
                fCoordSigChecked = true;
                // If primary coordinator did not sign, check if the PoBLS XOR-ranked fallback coordinator signed
                if (VerifyAdamCoordinatorSig(block, signingCoordinator, &hashBlock, nAdamActualHeight, pindexPrev)) {
                    fCoordSigValid = true;
                } else if (fAllowCoordinatorRotation) {
                    const std::map<CPubKey, std::vector<unsigned char>> emptySolutions;
                    const std::vector<CPubKey>& vFbMiners = !vExpectedMiners.empty()
                        ? vExpectedMiners : block.vAdamMiners;
                    const std::vector<CPubKey> vFbCands = GetAdamFallbackCoordinatorCandidates(
                        nAdamActualHeight, expectedCoordinator, vFbMiners, pindexPrev, pView);
                    CPubKey activeFallback, prevFallback;
                    int rotationIndex = 0;
                    if (GetAdamFallbackCoordinatorForSlot(adamSeed, nAdamActualHeight, nBlockTimeDiff, vFbCands, emptySolutions, activeFallback, prevFallback, rotationIndex, pindexPrev)) {
                        if (VerifyAdamCoordinatorSig(block, activeFallback, &hashBlock, nAdamActualHeight, pindexPrev)) {
                            signingCoordinator = activeFallback;
                            fCoordSigValid = true;
                        } else if (VerifyAdamCoordinatorSig(block, prevFallback, &hashBlock, nAdamActualHeight, pindexPrev)) {
                            signingCoordinator = prevFallback;
                            fCoordSigValid = true;
                        }
                    }
                }
            }

            // 5. Verify coordinator VRF proof
            if (fCheckSig && !VerifyAdamVRFProof(adamSeed, block.vAdamVRFProof, signingCoordinator, nAdamActualHeight, pindexPrev)) {
                return state.DoS(0, error("CheckBlock() : invalid coordinator VRF proof"),
                    REJECT_INVALID, "bad-adam-vrf-proof");
            }
            
            // 6. Verify coordinator signature
            if (fCheckSig && !(fCoordSigChecked ? fCoordSigValid : VerifyAdamCoordinatorSig(block, signingCoordinator, &hashBlock, nAdamActualHeight, pindexPrev))) {
                return state.DoS(0, error("CheckBlock() : invalid coordinator signature"),
                    REJECT_INVALID, "bad-adam-coord-sig");
            }
            if (fCheckSig && !block.vAdamVRFProof.empty() && !block.vAdamCoordinatorSig.empty()) {
                CBLSPubKey vrfBlsPk, coordBlsPk;
                if (!ExtractBLSPubKeyFromSignedData(block.vAdamVRFProof, vrfBlsPk) ||
                    !ExtractBLSPubKeyFromSignedData(block.vAdamCoordinatorSig, coordBlsPk) ||
                    vrfBlsPk != coordBlsPk) {
                    return state.DoS(100, error("CheckBlock() : coordinator VRF and block signature BLS public keys do not match"),
                        REJECT_INVALID, "bad-adam-vrf-coord-bls-mismatch");
                }
                if (!checkIntraBlockBlsConsistency(signingCoordinator, coordBlsPk)) {
                    return state.DoS(100, error("CheckBlock() : coordinator BLS public key conflicts with another signature in block"),
                        REJECT_INVALID, "bad-intra-block-bls-key");
                }
            }
        } else if (fCheckSig && nAdamActualHeight > consensus.nAdamQuorumEnforcementHeight && !adamSeed.IsNull()) {
            // Self-contained cryptographic verification during offline sync / IBD
            if (block.vAdamMiners.size() < (size_t)threshold || block.vAdamSolutions.size() != block.vAdamMiners.size()) {
                return state.DoS(100, error("CheckBlock() : invalid ADAM miners or solutions size during sync"),
                    REJECT_INVALID, "bad-adam-solutions-size");
            }
            int validSolutionsCount = 0;
            size_t minersToVerify = block.vAdamMiners.size();
            std::set<CPubKey> seenMiners;
            for (size_t i = 0; i < minersToVerify; ++i) {
                if (!block.vAdamMiners[i].IsValid() || !seenMiners.insert(block.vAdamMiners[i]).second) {
                    return state.DoS(100, error("CheckBlock() : duplicate or invalid ADAM miner at index %u during sync", (unsigned int)i),
                        REJECT_INVALID, "bad-adam-duplicate-miner");
                }
                if (!block.vAdamSolutions[i].empty()) {
                    if (!HasExactAdamSolutionEncoding(block.vAdamSolutions[i])) {
                        return state.DoS(100, error("CheckBlock() : malformed ADAM solution at index %u during sync", (unsigned int)i),
                            REJECT_INVALID, "bad-adam-solution-invalid");
                    }
                    if (VerifyAdamSolution(block.hashPrevBlock, adamSeed, block.vAdamMiners[i], block.vAdamSolutions[i], block.nBits, block.nVersion, pindexPrev->nHeight + 1, (int)i, pView)) {
                        validSolutionsCount++;
                    } else if (nBlockTimeDiff >= ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS) {
                        // Standby solver uses pool index (vExpectedMiners.size() + s), which may shift after chainActive.Tip();
                        // defer final standby poolIdx verification to connected ConnectBlock (!block.fChecked).
                        validSolutionsCount++;
                    } else {
                        return state.DoS(100, error("CheckBlock() : invalid non-empty ADAM solution at index %u during sync", (unsigned int)i),
                            REJECT_INVALID, "bad-adam-solution-invalid");
                    }
                }
            }
            if (validSolutionsCount < threshold) {
                return state.DoS(0, error("CheckBlock() : quorum threshold not met during sync (valid=%d vs threshold=%d)",
                    validSolutionsCount, threshold),
                    REJECT_INVALID, "bad-adam-quorum");
            }
            // Verify that the block coordinator signature and VRF proof are cryptographically valid even during IBD
            CPubKey syncCoordinator;
            bool fSyncCoordValid = false;
            if (!fSyncCoordValid) {
                std::vector<CPubKey> vExpectedSyncMiners;
                CPubKey expectedSyncCoord;
                if (SelectAdamNodes(adamSeed, consensus, vExpectedSyncMiners, expectedSyncCoord, nAdamActualHeight, pView, nullptr, pindexPrev) &&
                    VerifyAdamCoordinatorSig(block, expectedSyncCoord, &hashBlock, nAdamActualHeight, pindexPrev)) {
                    syncCoordinator = expectedSyncCoord;
                    fSyncCoordValid = true;
                }
            }
            if (!fSyncCoordValid) {
                for (auto it = block.vAdamMiners.rbegin(); it != block.vAdamMiners.rend(); ++it) {
                    if (VerifyAdamCoordinatorSig(block, *it, &hashBlock, nAdamActualHeight, pindexPrev)) {
                        syncCoordinator = *it;
                        fSyncCoordValid = true;
                        break;
                    }
                }
            }
            if (!fSyncCoordValid) {
                std::vector<CPubKey> vSyncPool = GetAdamMinerPool(nAdamActualHeight - 1, pView, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, pindexPrev);
                for (const auto& candKey : vSyncPool) {
                    if (VerifyAdamCoordinatorSig(block, candKey, &hashBlock, nAdamActualHeight, pindexPrev)) {
                        syncCoordinator = candKey;
                        fSyncCoordValid = true;
                        break;
                    }
                }
            }
            if (fSyncCoordValid) {
                if (!VerifyAdamVRFProof(adamSeed, block.vAdamVRFProof, syncCoordinator, nAdamActualHeight, pindexPrev)) {
                    return state.DoS(100, error("CheckBlock() : invalid coordinator VRF proof during sync"),
                        REJECT_INVALID, "bad-adam-vrf-proof");
                }
            } else {
                // Historical / in-flight IBD block where primary coordinator is not yet in local GetAdamMinerPool:
                // verify full cryptographic self-consistency of the BLS12-381 VRF proof and coordinator signature
                CBLSPubKey vrfBlsPk, coordBlsPk;
                if (!VerifySelfContainedBLSSignedData(adamSeed, block.vAdamVRFProof, vrfBlsPk, GetBLSDomainTag(BLSDomain::ADAM_VRF), false) ||
                    !VerifySelfContainedBLSSignedData(hashBlock, block.vAdamCoordinatorSig, coordBlsPk, GetBLSDomainTag(BLSDomain::ADAM_COORD), false) ||
                    vrfBlsPk != coordBlsPk) {
                    return state.DoS(100, error("CheckBlock() : invalid coordinator signature or VRF proof during sync"),
                        REJECT_INVALID, "bad-adam-coord-sig");
                }
            }
            if (!block.vAdamVRFProof.empty() && !block.vAdamCoordinatorSig.empty()) {
                CBLSPubKey vrfBlsPk, coordBlsPk;
                if (!ExtractBLSPubKeyFromSignedData(block.vAdamVRFProof, vrfBlsPk) ||
                    !ExtractBLSPubKeyFromSignedData(block.vAdamCoordinatorSig, coordBlsPk) ||
                    vrfBlsPk != coordBlsPk) {
                    return state.DoS(100, error("CheckBlock() : coordinator VRF and block signature BLS public keys do not match during sync"),
                        REJECT_INVALID, "bad-adam-vrf-coord-bls-mismatch");
                }
            }
        }
    }
    return true;
}

bool ContextualCheckAdamBlockHeader(
    const CBlockHeader& block,
    CValidationState& state,
    CBlockIndex* const pindexPrev,
    bool fCheckQuorumSig)
{
    if (!pindexPrev) {
        return true;
    }
    const Consensus::Params& consensus = Params().GetConsensus();
    const uint256 hash = block.GetHash();
    const int nHeight = pindexPrev->nHeight + 1;

    if (block.nVersion >= 12 && IsAdamActive(nHeight, consensus) && !Params().IsRegTestNet()) {
        uint256 adamSeed = GetAdamSeed(pindexPrev);
        const bool fOfflineHeaderSync = IsInitialBlockDownload() || fReindex || fVerifyingBlocks ||
                                        (pindexBestHeader && chainActive.Height() + 6 < pindexBestHeader->nHeight);
        const bool fDip3Header = (deterministicMNManager != nullptr);
        const bool fHasDip3HeaderList = fDip3Header &&
                                        (pindexPrev->nHeight == 0 || deterministicMNManager->HasListForBlock(pindexPrev->GetBlockHash()));
        int64_t nHeaderTimeDiff = std::max<int64_t>(0, block.GetBlockTime() - pindexPrev->GetBlockTime());
        int threshold = consensus.GetAdamEffectiveThreshold(nHeight, nHeaderTimeDiff);
        size_t expectedSols = block.vAdamMiners.size();
        size_t minMiners = (size_t)threshold;
        if (block.vAdamMiners.size() < minMiners ||
            block.vAdamSolutions.size() != expectedSols ||
            block.vAdamVRFProof.empty() ||
            block.vAdamCoordinatorSig.empty()) {
            return state.DoS(100, error("%s : missing ADAM header proofs at height %d", __func__, nHeight), REJECT_INVALID, "bad-adam-header");
        }
        std::set<CPubKey> seenMiners;
        for (size_t i = 0; i < expectedSols; ++i) {
            if (!block.vAdamMiners[i].IsValid() || !seenMiners.insert(block.vAdamMiners[i]).second) {
                return state.DoS(100, error("%s : duplicate or invalid ADAM miner in header at height %d", __func__, nHeight),
                    REJECT_INVALID, "bad-adam-header-duplicate-miner");
            }
        }
        CBLSPubKey vrfBlsPk, coordBlsPk;
        const bool fVrfOk = !adamSeed.IsNull()
            ? VerifySelfContainedBLSSignedData(adamSeed, block.vAdamVRFProof, vrfBlsPk, GetBLSDomainTag(BLSDomain::ADAM_VRF), false)
            : ExtractBLSPubKeyFromSignedData(block.vAdamVRFProof, vrfBlsPk);
        if (!fVrfOk ||
            !VerifySelfContainedBLSSignedData(hash, block.vAdamCoordinatorSig, coordBlsPk, GetBLSDomainTag(BLSDomain::ADAM_COORD), false) ||
            vrfBlsPk != coordBlsPk) {
            return state.DoS(100, error("%s : invalid ADAM header coordinator BLS proof at height %d", __func__, nHeight), REJECT_INVALID, "bad-adam-header-sig");
        }
        if (!fOfflineHeaderSync && fHasDip3HeaderList && !adamSeed.IsNull() && nHeight > consensus.nAdamQuorumEnforcementHeight) {
            std::vector<CPubKey> vExpectedHdrMiners;
            CPubKey expectedHdrCoord;
            if (SelectAdamNodes(adamSeed, consensus, vExpectedHdrMiners, expectedHdrCoord, nHeight, nullptr, nullptr, pindexPrev)) {
                CPubKey verifiedHdrCoord;
                bool fDetCoordValid = false;
                if (VerifyAdamCoordinatorSig(block, expectedHdrCoord, &hash, nHeight, pindexPrev)) {
                    verifiedHdrCoord = expectedHdrCoord;
                    fDetCoordValid = true;
                } else if (block.nVersion >= 12 && nHeaderTimeDiff >= ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS) {
                    const std::vector<CPubKey>& vFbMiners = !vExpectedHdrMiners.empty()
                        ? vExpectedHdrMiners : block.vAdamMiners;
                    const std::vector<CPubKey> vFbCands = GetAdamFallbackCoordinatorCandidates(
                        nHeight, expectedHdrCoord, vFbMiners, pindexPrev);
                    std::map<CPubKey, std::vector<unsigned char>> emptySols;
                    CPubKey activeFb, prevFb;
                    int rotIdx = 0;
                    if (GetAdamFallbackCoordinatorForSlot(adamSeed, nHeight, nHeaderTimeDiff, vFbCands, emptySols, activeFb, prevFb, rotIdx, pindexPrev)) {
                        if (VerifyAdamCoordinatorSig(block, activeFb, &hash, nHeight, pindexPrev)) {
                            verifiedHdrCoord = activeFb;
                            fDetCoordValid = true;
                        } else if (VerifyAdamCoordinatorSig(block, prevFb, &hash, nHeight, pindexPrev)) {
                            verifiedHdrCoord = prevFb;
                            fDetCoordValid = true;
                        }
                    }
                }
                if (!fDetCoordValid || !VerifyAdamVRFProof(adamSeed, block.vAdamVRFProof, verifiedHdrCoord, nHeight, pindexPrev)) {
                    return state.DoS(100, error("%s : header coordinator/VRF does not match deterministic committee at height %d", __func__, nHeight), REJECT_INVALID, "bad-adam-header-sig");
                }
            }
        }
        int nonEmptySols = 0;
        const bool fCanVerifyHeaderStandby = (!fOfflineHeaderSync && fHasDip3HeaderList);
        for (size_t i = 0; i < expectedSols; ++i) {
            if (!block.vAdamSolutions[i].empty()) {
                if (!HasExactAdamSolutionEncoding(block.vAdamSolutions[i])) {
                    return state.DoS(100, error("%s : malformed ADAM solution in header at height %d", __func__, nHeight), REJECT_INVALID, "bad-adam-header-solution");
                }
                if (!adamSeed.IsNull() &&
                    !VerifyAdamSolution(block.hashPrevBlock, adamSeed, block.vAdamMiners[i], block.vAdamSolutions[i], block.nBits, block.nVersion, nHeight, (int)i)) {
                    if (fCanVerifyHeaderStandby || nHeaderTimeDiff < ADAM_COMMITTEE_FALLBACK_TIMEOUT_SECS) {
                        return state.DoS(100, error("%s : invalid ADAM solution in header at height %d", __func__, nHeight), REJECT_INVALID, "bad-adam-header-solution");
                    }
                }
                nonEmptySols++;
            }
        }
        if (nonEmptySols < threshold) {
            return state.DoS(100, error("%s : insufficient ADAM solutions in header at height %d (%d < %d)", __func__, nHeight, nonEmptySols, threshold), REJECT_INVALID, "bad-adam-header-quorum");
        }
        if (block.nVersion >= 12 && IsModelDActive(nHeight) && nHeight > consensus.nAdamQuorumEnforcementHeight) {
            if (fCheckQuorumSig && block.vQuorumSig.empty()) {
                return state.DoS(100, error("%s : missing Model D LLMQ quorum signature at height %d", __func__, nHeight), REJECT_INVALID, "missing-quorum-sig");
            }
            if (!block.vQuorumSig.empty()) {
                if (block.vQuorumSig.size() > 4096) {
                    return state.DoS(100, error("%s : oversized Model D LLMQ quorum signature at height %d", __func__, nHeight), REJECT_INVALID, "missing-quorum-sig");
                }
                llmq::CQuorumSignature qsigHdr;
                try {
                    CDataStream ssQ(block.vQuorumSig, SER_NETWORK, PROTOCOL_VERSION);
                    ssQ >> qsigHdr;
                    if (!ssQ.empty() || !qsigHdr.IsPopulated()) {
                        return state.DoS(100, error("%s : malformed Model D LLMQ quorum signature at height %d", __func__, nHeight), REJECT_INVALID, "bad-quorum-sig-format");
                    }
                } catch (...) {
                    return state.DoS(100, error("%s : failed to deserialize Model D LLMQ quorum signature at height %d", __func__, nHeight), REJECT_INVALID, "bad-quorum-sig-format");
                }
                if (fCheckQuorumSig && !fOfflineHeaderSync && fHasDip3HeaderList && !adamSeed.IsNull()) {
                    llmq::CQuorum quorum = llmq::GetActiveQuorum(nHeight, pindexPrev);
                    if (!quorum.members.empty() && !qsigHdr.Verify(hash, quorum, pindexPrev, BLSDomain::LLMQ_BLOCK, nHeight)) {
                        return state.DoS(100, error("%s : invalid Model D LLMQ quorum signature at height %d", __func__, nHeight), REJECT_INVALID, "bad-quorum-sig-verify");
                    }
                }
            }
        }
        if (block.vAdamVRFProof.size() <= 512) {
            LOCK(cs_recent_vrf_proofs);
            if (mapRecentVRFProofs.size() >= 500 && !mapRecentVRFProofs.count(hash)) {
                auto itEvict = mapRecentVRFProofs.begin();
                if (chainActive.Tip() && itEvict->first == chainActive.Tip()->GetBlockHash() && std::next(itEvict) != mapRecentVRFProofs.end()) {
                    ++itEvict;
                }
                mapRecentVRFProofs.erase(itEvict);
            }
            mapRecentVRFProofs[hash] = block.vAdamVRFProof;
        }
    }
    return true;
}
