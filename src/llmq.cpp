// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "llmq.h"
#include "main.h"
#include "activemasternodeman.h"
#include "adam.h"
#include "evo/deterministicmns.h"
#include "masternode.h"
#include "util.h"
#include "sync.h"
#include "messagesigner.h"
#include "chainparams.h"
#include "support/cleanse.h"
#include "utilstrencodings.h"
#include "uint256.h"

#ifdef ENABLE_WALLET
#include "wallet/wallet.h"
#endif

#include <algorithm>
#include <deque>
#include <list>
#include <set>
#include <utility>

namespace llmq {

constexpr uint8_t CQuorumSignature::FORMAT_COMPACT_AGG_BLS;
constexpr uint8_t CQuorumSignature::FORMAT_HYBRID_BOOTSTRAP_BLS;
constexpr size_t CQuorumSignature::MAX_QUORUM_MEMBERS;

static RecursiveMutex cs_quorum_cache;
static std::map<std::pair<int, uint256>, CQuorum> mapQuorumCache;
static uint64_t cachedQuorumPingGen = 0;

static const size_t MAX_BLOCK_QSIG_CACHE_ENTRIES = 32;
static RecursiveMutex cs_block_qsig_cache;
static std::list<uint256> listBlockQsigOrder;
static std::map<uint256, std::pair<std::vector<unsigned char>, std::list<uint256>::iterator> > mapBlockQsigCache;

void CacheBlockQuorumSig(const uint256& blockHash, const std::vector<unsigned char>& vQuorumSig)
{
    if (blockHash.IsNull() || vQuorumSig.empty()) {
        return;
    }
    LOCK(cs_block_qsig_cache);
    auto it = mapBlockQsigCache.find(blockHash);
    if (it != mapBlockQsigCache.end()) {
        it->second.first = vQuorumSig;
        listBlockQsigOrder.splice(listBlockQsigOrder.begin(), listBlockQsigOrder, it->second.second);
        return;
    }
    listBlockQsigOrder.push_front(blockHash);
    mapBlockQsigCache.emplace(blockHash, std::make_pair(vQuorumSig, listBlockQsigOrder.begin()));
    while (mapBlockQsigCache.size() > MAX_BLOCK_QSIG_CACHE_ENTRIES && !listBlockQsigOrder.empty()) {
        const uint256 oldest = listBlockQsigOrder.back();
        listBlockQsigOrder.pop_back();
        mapBlockQsigCache.erase(oldest);
    }
}

void ClearBlockQuorumSigCache()
{
    LOCK(cs_block_qsig_cache);
    mapBlockQsigCache.clear();
    listBlockQsigOrder.clear();
}

static bool LookupBlockQuorumSig(const uint256& blockHash, std::vector<unsigned char>& vOut)
{
    if (blockHash.IsNull()) {
        return false;
    }
    LOCK(cs_block_qsig_cache);
    auto it = mapBlockQsigCache.find(blockHash);
    if (it == mapBlockQsigCache.end()) {
        return false;
    }
    listBlockQsigOrder.splice(listBlockQsigOrder.begin(), listBlockQsigOrder, it->second.second);
    vOut = it->second.first;
    return true;
}

void ClearQuorumCache()
{
    {
        LOCK(cs_quorum_cache);
        mapQuorumCache.clear();
    }
    ClearBlockQuorumSigCache();
}

size_t GetQuorumThreshold(size_t nQuorumSize)
{
    size_t threshold = (2 * nQuorumSize) / 3 + 1;
    if (threshold < 2) threshold = 2;
    if (nQuorumSize < threshold) threshold = nQuorumSize;
    return threshold;
}

static CKeyID GetCompressedKeyID(const CPubKey& pubkey) {
    if (pubkey.IsCompressed()) return pubkey.GetID();
    if (pubkey.size() == 65) {
        unsigned char comp_vch[33];
        comp_vch[0] = (pubkey[64] % 2 == 0) ? 0x02 : 0x03;
        memcpy(comp_vch + 1, pubkey.begin() + 1, 32);
        return CPubKey(comp_vch, comp_vch + 33).GetID();
    }
    return pubkey.GetID();
}

static bool ComparePubKeys(const CPubKey& pk1, const CPubKey& pk2) {
    if (pk1 == pk2) return true;
    if (!pk1.IsValid() || !pk2.IsValid()) return false;
    return CXOnlyPubKey(pk1) == CXOnlyPubKey(pk2);
}

static inline size_t CountMaskBits(uint16_t mask)
{
    size_t count = 0;
    while (mask != 0) {
        count += (mask & 1u);
        mask >>= 1;
    }
    return count;
}

size_t CQuorumSignature::GetSignerCount() const
{
    return CountMaskBits(static_cast<uint16_t>(nSignerMask & 0x7FFFu));
}

bool CQuorumSignature::IsPopulated() const
{
    if (nSignerMask == 0 || (nSignerMask & 0x8000u) != 0) {
        return false;
    }
    if (nFormat == FORMAT_COMPACT_AGG_BLS) {
        return nAggMask == nSignerMask && aggSig.IsValid() && vFallbackSigs.empty();
    }
    if (nFormat == FORMAT_HYBRID_BOOTSTRAP_BLS) {
        if ((nAggMask & ~nSignerMask) != 0 || nAggMask == nSignerMask) {
            return false;
        }
        if (nAggMask != 0) {
            if (!aggSig.IsValid()) {
                return false;
            }
        } else if (aggSig.IsValid()) {
            return false;
        }
        if (vFallbackSigs.empty() || vFallbackSigs.size() > MAX_QUORUM_MEMBERS) {
            return false;
        }
        int prevIdx = -1;
        uint16_t fallbackMask = 0;
        for (const auto& entry : vFallbackSigs) {
            if (entry.first >= MAX_QUORUM_MEMBERS || static_cast<int>(entry.first) <= prevIdx) {
                return false;
            }
            if (entry.second.empty() || entry.second.size() > 512 || !HasExactBLSSignedDataEncoding(entry.second)) {
                return false;
            }
            prevIdx = static_cast<int>(entry.first);
            fallbackMask |= static_cast<uint16_t>(1u << entry.first);
        }
        return fallbackMask == static_cast<uint16_t>(nSignerMask & ~nAggMask);
    }
    return false;
}

std::vector<size_t> CQuorumSignature::GetSignerIndices(size_t nMaxMembers) const
{
    std::vector<size_t> indices;
    const size_t limit = std::min(nMaxMembers, MAX_QUORUM_MEMBERS);
    for (size_t i = 0; i < limit; ++i) {
        if ((nSignerMask & static_cast<uint16_t>(1u << i)) != 0) {
            indices.push_back(i);
        }
    }
    return indices;
}

static bool VerifyQuorumSignatureInternal(
    const CQuorumSignature& qsig,
    const uint256& msgHash,
    const CQuorum& quorum,
    const CBlockIndex* pindexPrev,
    BLSDomain domain,
    int nVerifyHeight,
    std::vector<std::pair<CPubKey, CBLSPubKey>>* pVerifiedSignersOut,
    CBLSPubKey* pAggPubKeyOut,
    CBLSSignature* pAggSigOut)
{
    if (pVerifiedSignersOut) pVerifiedSignersOut->clear();
    if (pAggPubKeyOut) pAggPubKeyOut->Reset();
    if (pAggSigOut) pAggSigOut->Reset();

    if (quorum.members.empty() || quorum.members.size() > CQuorumSignature::MAX_QUORUM_MEMBERS || !qsig.IsPopulated()) {
        return false;
    }

    const size_t nMembers = quorum.members.size();
    const uint16_t validMemberMask = static_cast<uint16_t>((1u << nMembers) - 1u);
    if ((qsig.nSignerMask & ~validMemberMask) != 0) {
        return false;
    }

    const size_t threshold = GetQuorumThreshold(nMembers);
    if (qsig.GetSignerCount() < threshold) {
        return false;
    }

    uint16_t onChainBlsMask = 0;
    for (size_t i = 0; i < nMembers; ++i) {
        if (quorum.members[i].blsPubKey.IsValid()) {
            onChainBlsMask |= static_cast<uint16_t>(1u << i);
        }
    }

    const int nSigHeight = (nVerifyHeight >= 0) ? nVerifyHeight : (pindexPrev ? (pindexPrev->nHeight + 1) : quorum.nHeight);
    const std::string& aggDst = GetBLSDomainTag(domain);

    std::set<CBLSPubKey> verifiedBlsKeys;
    std::vector<std::pair<CPubKey, CBLSPubKey>> vResolvedSigners;
    std::vector<CBLSPubKey> vAllBlsPks;
    std::vector<CBLSSignature> vAllBlsSigs;

    auto collectAggregatedSigners = [&](uint16_t mask, std::vector<CBLSPubKey>& vAggPksOut) -> bool {
        for (size_t i = 0; i < nMembers; ++i) {
            if ((mask & static_cast<uint16_t>(1u << i)) == 0) {
                continue;
            }
            const CQuorumMember& member = quorum.members[i];
            if (!member.pubKeyMasternode.IsValid() || !member.blsPubKey.IsValid()) {
                return false;
            }
            if (!verifiedBlsKeys.insert(member.blsPubKey).second) {
                return false;
            }
            vAggPksOut.push_back(member.blsPubKey);
            vAllBlsPks.push_back(member.blsPubKey);
            vResolvedSigners.emplace_back(member.pubKeyMasternode, member.blsPubKey);
        }
        return !vAggPksOut.empty();
    };

    if (qsig.nFormat == CQuorumSignature::FORMAT_COMPACT_AGG_BLS) {
        if ((qsig.nSignerMask & ~onChainBlsMask) != 0) {
            return false;
        }
        std::vector<CBLSPubKey> vAggPks;
        if (!collectAggregatedSigners(qsig.nSignerMask, vAggPks)) {
            return false;
        }
        const CBLSPubKey aggPk = CBLSPubKey::Aggregate(vAggPks);
        if (!aggPk.IsValid() || !qsig.aggSig.IsValid() || !qsig.aggSig.Verify(aggPk, msgHash, aggDst)) {
            return false;
        }
        if (pAggPubKeyOut) *pAggPubKeyOut = aggPk;
        if (pAggSigOut) *pAggSigOut = qsig.aggSig;
        if (pVerifiedSignersOut) *pVerifiedSignersOut = std::move(vResolvedSigners);
        return true;
    }

    if (qsig.nFormat == CQuorumSignature::FORMAT_HYBRID_BOOTSTRAP_BLS) {
        const uint16_t expectedFallbackMask = static_cast<uint16_t>(qsig.nSignerMask & ~onChainBlsMask);
        // Canonical rule: reject hybrid format when every signer has an on-chain PoP-verified BLS key
        if (expectedFallbackMask == 0 || qsig.nAggMask != static_cast<uint16_t>(qsig.nSignerMask & onChainBlsMask)) {
            return false;
        }
        if (qsig.nAggMask != 0) {
            std::vector<CBLSPubKey> vAggPks;
            if (!collectAggregatedSigners(qsig.nAggMask, vAggPks)) {
                return false;
            }
            const CBLSPubKey partialAggPk = CBLSPubKey::Aggregate(vAggPks);
            if (!partialAggPk.IsValid() || !qsig.aggSig.IsValid() || !qsig.aggSig.Verify(partialAggPk, msgHash, aggDst)) {
                return false;
            }
            vAllBlsSigs.push_back(qsig.aggSig);
        }
        if (qsig.vFallbackSigs.size() != CountMaskBits(expectedFallbackMask)) {
            return false;
        }
        for (const auto& entry : qsig.vFallbackSigs) {
            const size_t idx = entry.first;
            if (idx >= nMembers || (expectedFallbackMask & static_cast<uint16_t>(1u << idx)) == 0) {
                return false;
            }
            const CQuorumMember& member = quorum.members[idx];
            if (!member.pubKeyMasternode.IsValid() || member.blsPubKey.IsValid()) {
                return false;
            }
            CBLSPubKey verifiedBlsPk;
            CBLSSignature verifiedBlsSig;
            if (!VerifyAdamOrDip3Signature(msgHash, member.pubKeyMasternode, entry.second, nSigHeight, pindexPrev, &verifiedBlsPk, &verifiedBlsSig, domain) ||
                !verifiedBlsPk.IsValid() || !verifiedBlsSig.IsValid()) {
                return false;
            }
            if (!verifiedBlsKeys.insert(verifiedBlsPk).second) {
                return false;
            }
            vAllBlsPks.push_back(verifiedBlsPk);
            vAllBlsSigs.push_back(verifiedBlsSig);
            vResolvedSigners.emplace_back(member.pubKeyMasternode, verifiedBlsPk);
        }
        if (vResolvedSigners.size() < threshold) {
            return false;
        }
        if (pAggPubKeyOut || pAggSigOut) {
            const CBLSPubKey totalAggPk = CBLSPubKey::Aggregate(vAllBlsPks);
            const CBLSSignature totalAggSig = CBLSSignature::Aggregate(vAllBlsSigs);
            if (!totalAggPk.IsValid() || !totalAggSig.IsValid() || !totalAggSig.Verify(totalAggPk, msgHash, aggDst)) {
                return false;
            }
            if (pAggPubKeyOut) *pAggPubKeyOut = totalAggPk;
            if (pAggSigOut) *pAggSigOut = totalAggSig;
        }
        if (pVerifiedSignersOut) *pVerifiedSignersOut = std::move(vResolvedSigners);
        return true;
    }

    return false;
}

bool CQuorumSignature::Verify(const uint256& msgHash, const CQuorum& quorum, const CBlockIndex* pindexPrev, BLSDomain domain, int nVerifyHeight, std::vector<std::pair<CPubKey, CBLSPubKey>>* pVerifiedSignersOut) const
{
    return VerifyQuorumSignatureInternal(*this, msgHash, quorum, pindexPrev, domain, nVerifyHeight, pVerifiedSignersOut, nullptr, nullptr);
}

bool CQuorumSignature::AggregateBLSSignatures(const uint256& msgHash, const CQuorum& quorum, CBLSPubKey& aggPubKeyOut, CBLSSignature& aggSigOut, const CBlockIndex* pindexPrev, BLSDomain domain, int nVerifyHeight) const
{
    return VerifyQuorumSignatureInternal(*this, msgHash, quorum, pindexPrev, domain, nVerifyHeight, nullptr, &aggPubKeyOut, &aggSigOut);
}

bool BuildCompactQuorumSignature(
    const uint256& msgHash,
    const CQuorum& quorum,
    const std::vector<std::pair<COutPoint, std::vector<unsigned char>>>& vShares,
    CQuorumSignature& qsigOut,
    const CBlockIndex* pindexPrev,
    BLSDomain domain,
    int nVerifyHeight)
{
    qsigOut = CQuorumSignature();
    if (quorum.members.empty() || quorum.members.size() > CQuorumSignature::MAX_QUORUM_MEMBERS) {
        return false;
    }

    const int nSigHeight = (nVerifyHeight >= 0) ? nVerifyHeight : (pindexPrev ? (pindexPrev->nHeight + 1) : quorum.nHeight);
    const size_t threshold = GetQuorumThreshold(quorum.members.size());

    uint16_t signerMask = 0;
    uint16_t aggMask = 0;
    std::set<CBLSPubKey> seenBlsKeys;
    std::vector<CBLSSignature> vAggSigs;
    std::vector<std::pair<uint8_t, std::vector<unsigned char>>> vFallback;

    for (const auto& share : vShares) {
        if (share.second.empty() || share.second.size() > 512 || !HasExactBLSSignedDataEncoding(share.second)) {
            continue;
        }
        int memberIdx = -1;
        for (size_t i = 0; i < quorum.members.size(); ++i) {
            if (quorum.members[i].collateralOutpoint == share.first) {
                memberIdx = static_cast<int>(i);
                break;
            }
        }
        if (memberIdx < 0) {
            continue;
        }
        const uint16_t bit = static_cast<uint16_t>(1u << memberIdx);
        if ((signerMask & bit) != 0) {
            continue;
        }
        const CQuorumMember& member = quorum.members[static_cast<size_t>(memberIdx)];
        if (!member.pubKeyMasternode.IsValid()) {
            continue;
        }
        CBLSPubKey blsPk;
        CBLSSignature blsSig;
        if (!VerifyAdamOrDip3Signature(msgHash, member.pubKeyMasternode, share.second, nSigHeight, pindexPrev, &blsPk, &blsSig, domain) ||
            !blsPk.IsValid() || !blsSig.IsValid()) {
            continue;
        }
        if (member.blsPubKey.IsValid() && blsPk != member.blsPubKey) {
            continue;
        }
        if (!seenBlsKeys.insert(blsPk).second) {
            continue;
        }
        signerMask |= bit;
        if (member.blsPubKey.IsValid()) {
            aggMask |= bit;
            vAggSigs.push_back(blsSig);
        } else {
            vFallback.emplace_back(static_cast<uint8_t>(memberIdx), share.second);
        }
    }

    if (CountMaskBits(signerMask) < threshold) {
        return false;
    }

    std::sort(vFallback.begin(), vFallback.end(), [](const std::pair<uint8_t, std::vector<unsigned char>>& a, const std::pair<uint8_t, std::vector<unsigned char>>& b) {
        return a.first < b.first;
    });

    if (vFallback.empty()) {
        qsigOut.nFormat = CQuorumSignature::FORMAT_COMPACT_AGG_BLS;
        qsigOut.nSignerMask = signerMask;
        qsigOut.nAggMask = signerMask;
        qsigOut.aggSig = CBLSSignature::Aggregate(vAggSigs);
        qsigOut.vFallbackSigs.clear();
    } else {
        qsigOut.nFormat = CQuorumSignature::FORMAT_HYBRID_BOOTSTRAP_BLS;
        qsigOut.nSignerMask = signerMask;
        qsigOut.nAggMask = aggMask;
        qsigOut.aggSig = vAggSigs.empty() ? CBLSSignature() : CBLSSignature::Aggregate(vAggSigs);
        qsigOut.vFallbackSigs = std::move(vFallback);
    }

    return qsigOut.Verify(msgHash, quorum, pindexPrev, domain, nVerifyHeight);
}

static bool ParseLlmqReceiptPayload(const CScript& script, std::vector<unsigned char>& vchPayloadOut)
{
    vchPayloadOut.clear();
    CScript::const_iterator pc = script.begin();
    opcodetype opcode;
    std::vector<unsigned char> vch;
    if (!script.GetOp(pc, opcode) || opcode != OP_RETURN) {
        return false;
    }
    if (!script.GetOp(pc, opcode, vch) || opcode == 0 || opcode > OP_PUSHDATA4 || pc != script.end()) {
        return false;
    }
    if (vch.size() < sizeof(LLMQ_RECEIPT_TAG) ||
        memcmp(vch.data(), LLMQ_RECEIPT_TAG, sizeof(LLMQ_RECEIPT_TAG)) != 0) {
        return false;
    }
    vchPayloadOut = std::move(vch);
    return true;
}

CScript BuildLlmqReceiptScript(const CQuorumSignature& qsig)
{
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << qsig;
    std::vector<unsigned char> vchPayload(LLMQ_RECEIPT_TAG, LLMQ_RECEIPT_TAG + sizeof(LLMQ_RECEIPT_TAG));
    vchPayload.insert(vchPayload.end(), ss.begin(), ss.end());
    return CScript() << OP_RETURN << vchPayload;
}

bool IsLlmqReceiptScript(const CScript& script)
{
    std::vector<unsigned char> vchDummy;
    return ParseLlmqReceiptPayload(script, vchDummy);
}

bool ExtractLlmqReceiptFromTx(const CTransaction& tx, CQuorumSignature& qsigOut, bool& fFoundOut, size_t* pOutIdxOut)
{
    qsigOut = CQuorumSignature();
    fFoundOut = false;
    if (pOutIdxOut) {
        *pOutIdxOut = std::numeric_limits<size_t>::max();
    }

    size_t nMatches = 0;
    size_t matchIdx = 0;
    std::vector<unsigned char> vchPayload;
    for (size_t i = 0; i < tx.vout.size(); ++i) {
        std::vector<unsigned char> vchCur;
        if (ParseLlmqReceiptPayload(tx.vout[i].scriptPubKey, vchCur)) {
            if (nMatches == 0) {
                matchIdx = i;
                vchPayload = std::move(vchCur);
            }
            ++nMatches;
        }
    }

    if (nMatches == 0) {
        return true;
    }
    fFoundOut = true;
    if (nMatches > 1) {
        return false;
    }
    if (tx.vout[matchIdx].nValue != 0 || vchPayload.size() <= sizeof(LLMQ_RECEIPT_TAG)) {
        return false;
    }

    try {
        CDataStream ss(reinterpret_cast<const char*>(vchPayload.data() + sizeof(LLMQ_RECEIPT_TAG)),
                       reinterpret_cast<const char*>(vchPayload.data() + vchPayload.size()),
                       SER_NETWORK, PROTOCOL_VERSION);
        CQuorumSignature qsig;
        ss >> qsig;
        if (!ss.empty() || !qsig.IsPopulated()) {
            return false;
        }
        qsigOut = std::move(qsig);
        if (pOutIdxOut) {
            *pOutIdxOut = matchIdx;
        }
        return true;
    } catch (...) {
        return false;
    }
}

bool BuildBestPrevBlockQuorumSignature(const CBlockIndex* pindexPrev, const CQuorum& quorumPrev, CQuorumSignature& qsigOut)
{
    qsigOut = CQuorumSignature();
    if (!pindexPrev || !pindexPrev->phashBlock || quorumPrev.members.empty() ||
        quorumPrev.members.size() > CQuorumSignature::MAX_QUORUM_MEMBERS) {
        return false;
    }

    const uint256 hashPrev = pindexPrev->GetBlockHash();
    const CBlockIndex* pPrevPrev = pindexPrev->pprev;
    const int nVerifyHeight = pindexPrev->nHeight;

    std::vector<std::pair<COutPoint, std::vector<unsigned char>>> vRamShares;
    {
        LOCK(cs_quorum_sigs);
        auto itSigs = mapQuorumBlockSigs.find(hashPrev);
        if (itSigs != mapQuorumBlockSigs.end()) {
            vRamShares.assign(itSigs->second.begin(), itSigs->second.end());
        }
    }

    CQuorumSignature qsigRam;
    bool fRamOk = false;
    if (!vRamShares.empty()) {
        fRamOk = BuildCompactQuorumSignature(hashPrev, quorumPrev, vRamShares, qsigRam, pPrevPrev, BLSDomain::LLMQ_BLOCK, nVerifyHeight);
    }

    if (fRamOk && qsigRam.nFormat == CQuorumSignature::FORMAT_COMPACT_AGG_BLS &&
        qsigRam.GetSignerCount() >= quorumPrev.members.size()) {
        qsigOut = qsigRam;
        return true;
    }

    std::vector<unsigned char> vDiskQsigBytes;
    bool fHaveDiskQsigBytes = LookupBlockQuorumSig(hashPrev, vDiskQsigBytes);
    if (!fHaveDiskQsigBytes && (pindexPrev->nStatus & BLOCK_HAVE_DATA) != 0) {
        CBlock prevBlock;
        if (ReadBlockFromDisk(prevBlock, pindexPrev) && !prevBlock.vQuorumSig.empty()) {
            vDiskQsigBytes = std::move(prevBlock.vQuorumSig);
            CacheBlockQuorumSig(hashPrev, vDiskQsigBytes);
            fHaveDiskQsigBytes = true;
        }
    }

    CQuorumSignature qsigDisk;
    bool fDiskOk = false;
    if (fHaveDiskQsigBytes && !vDiskQsigBytes.empty()) {
        try {
            CDataStream ssDisk(vDiskQsigBytes, SER_NETWORK, PROTOCOL_VERSION);
            ssDisk >> qsigDisk;
            if (ssDisk.empty() && qsigDisk.Verify(hashPrev, quorumPrev, pPrevPrev, BLSDomain::LLMQ_BLOCK, nVerifyHeight)) {
                fDiskOk = true;
            }
        } catch (...) {
            fDiskOk = false;
        }
    }

    CQuorumSignature qsigMerged;
    bool fMergedOk = false;
    if (fDiskOk && qsigDisk.nFormat == CQuorumSignature::FORMAT_COMPACT_AGG_BLS && !vRamShares.empty()) {
        uint16_t extraMask = 0;
        std::set<CBLSPubKey> seenExtraBls;
        std::vector<CBLSSignature> vMergeSigs;
        vMergeSigs.push_back(qsigDisk.aggSig);
        for (const auto& share : vRamShares) {
            if (share.second.empty() || share.second.size() > 512 || !HasExactBLSSignedDataEncoding(share.second)) {
                continue;
            }
            int memberIdx = -1;
            for (size_t i = 0; i < quorumPrev.members.size(); ++i) {
                if (quorumPrev.members[i].collateralOutpoint == share.first) {
                    memberIdx = static_cast<int>(i);
                    break;
                }
            }
            if (memberIdx < 0) {
                continue;
            }
            const uint16_t bit = static_cast<uint16_t>(1u << memberIdx);
            if ((qsigDisk.nSignerMask & bit) != 0 || (extraMask & bit) != 0) {
                continue;
            }
            const CQuorumMember& member = quorumPrev.members[static_cast<size_t>(memberIdx)];
            if (!member.pubKeyMasternode.IsValid() || !member.blsPubKey.IsValid()) {
                continue;
            }
            CBLSPubKey blsPk;
            CBLSSignature blsSig;
            if (!VerifyAdamOrDip3Signature(hashPrev, member.pubKeyMasternode, share.second, nVerifyHeight, pPrevPrev, &blsPk, &blsSig, BLSDomain::LLMQ_BLOCK) ||
                !blsPk.IsValid() || !blsSig.IsValid() || blsPk != member.blsPubKey) {
                continue;
            }
            if (!seenExtraBls.insert(blsPk).second) {
                continue;
            }
            extraMask |= bit;
            vMergeSigs.push_back(blsSig);
        }
        if (extraMask != 0) {
            qsigMerged.nFormat = CQuorumSignature::FORMAT_COMPACT_AGG_BLS;
            qsigMerged.nSignerMask = static_cast<uint16_t>(qsigDisk.nSignerMask | extraMask);
            qsigMerged.nAggMask = qsigMerged.nSignerMask;
            qsigMerged.aggSig = CBLSSignature::Aggregate(vMergeSigs);
            qsigMerged.vFallbackSigs.clear();
            if (qsigMerged.Verify(hashPrev, quorumPrev, pPrevPrev, BLSDomain::LLMQ_BLOCK, nVerifyHeight)) {
                fMergedOk = true;
            }
        }
    }

    const CQuorumSignature* pBest = nullptr;
    auto considerCandidate = [&](bool fOk, const CQuorumSignature& cand) {
        if (!fOk) {
            return;
        }
        if (!pBest) {
            pBest = &cand;
            return;
        }
        const size_t nCand = cand.GetSignerCount();
        const size_t nBest = pBest->GetSignerCount();
        if (nCand > nBest ||
            (nCand == nBest && cand.nFormat == CQuorumSignature::FORMAT_COMPACT_AGG_BLS &&
             pBest->nFormat != CQuorumSignature::FORMAT_COMPACT_AGG_BLS)) {
            pBest = &cand;
        }
    };
    considerCandidate(fRamOk, qsigRam);
    considerCandidate(fDiskOk, qsigDisk);
    considerCandidate(fMergedOk, qsigMerged);

    if (!pBest) {
        return false;
    }
    qsigOut = *pBest;
    return true;
}

int GetTargetQuorumSize(int nHeight, size_t nActiveOnChainMNs)
{
    if (nHeight <= 0) {
        return 5;
    }
    if (nActiveOnChainMNs >= 100) return 15;
    if (nActiveOnChainMNs >= 50)  return 11;
    if (nActiveOnChainMNs >= 25)  return 9;
    return 5;
}

std::vector<CQuorumMember> ElectQuorumMembers(int nHeight, int nQuorumSize, const CBlockIndex* pindexPrev, const CCoinsViewCache* pView)
{
    std::vector<CQuorumMember> members;

    // Get rolling seed (prev block seed or epoch seed if rotation is active)
    uint256 seed;
    bool fRotationActive = false;
    if (Params().NetworkID() == CBaseChainParams::MAIN) {
        fRotationActive = (nHeight >= 200);
    } else if (Params().NetworkID() == CBaseChainParams::TESTNET) {
        fRotationActive = (nHeight >= 200);
    } else { // regtest
        fRotationActive = (nHeight >= 800);
    }

    int seedHeight = nHeight - 1;
    if (fRotationActive) {
        int quorumEpochInterval = (Params().NetworkID() == CBaseChainParams::MAIN) ? 100 : 10;
        seedHeight = (nHeight / quorumEpochInterval) * quorumEpochInterval - 1;
    }

    struct QuorumCandidate {
        COutPoint collateralOutpoint;
        CPubKey pubKeyMasternode;
        uint256 proTxHash;
    };

    const CBlockIndex* pSnapshotIdx = nullptr;
    std::vector<QuorumCandidate> enabledMns;
    std::vector<QuorumCandidate> fallbackMns;
    dip3::CDeterministicMNListCPtr mnList;
    const bool fUseDip3 = (deterministicMNManager != nullptr);
    {
        LOCK(cs_main);
        const CBlockIndex* pSeedIndex = nullptr;
        if (pindexPrev) {
            if (pindexPrev->nHeight == seedHeight) {
                pSeedIndex = pindexPrev;
            } else if (pindexPrev->nHeight > seedHeight) {
                pSeedIndex = pindexPrev->GetAncestor(seedHeight);
            }
        }
        if (!pSeedIndex && chainActive.Tip() && seedHeight <= chainActive.Height()) {
            pSeedIndex = chainActive[seedHeight];
        }
        if (pSeedIndex) {
            seed = GetAdamSeed(pSeedIndex);
        }
        if (seedHeight > 1) {
            const int snapHeight = seedHeight - 1;
            if (pindexPrev && pindexPrev->nHeight >= snapHeight) {
                pSnapshotIdx = pindexPrev->GetAncestor(snapHeight);
            } else if (chainActive.Tip() && snapHeight <= chainActive.Height()) {
                pSnapshotIdx = chainActive[snapHeight];
            }
        }

        // Get active masternodes with strict on-chain 4,200 KRISTA collateral + authorization verification
        int refHeight = (nHeight > 0) ? (nHeight - 1) : (chainActive.Tip() ? chainActive.Tip()->nHeight : 0);
        std::set<COutPoint> seenOutpoints;
        if (fUseDip3) {
            const CBlockIndex* pListIdx = pindexPrev;
            if (!pListIdx && refHeight >= 0 && chainActive.Tip() && refHeight <= chainActive.Height()) {
                pListIdx = chainActive[refHeight];
            }
            mnList = pListIdx
                ? deterministicMNManager->GetListForBlockPtr(pListIdx)
                : deterministicMNManager->GetListAtChainTipPtr();

            bool fHasSnapshot = false;
            dip3::CDeterministicMNListCPtr snapshotList;
            if (pSnapshotIdx && pSnapshotIdx->nHeight > 0 &&
                deterministicMNManager->HasListForBlock(pSnapshotIdx->GetBlockHash())) {
                snapshotList = deterministicMNManager->GetListForBlockPtr(pSnapshotIdx);
                fHasSnapshot = true;
            }

            for (const auto& kv : mnList->mapMNs) {
                const dip3::CDeterministicMN& dmn = kv.second;
                if (!dmn.state.IsValid()) {
                    continue;
                }
                if (fHasSnapshot && snapshotList) {
                    const dip3::CDeterministicMN* snapDmn = snapshotList->GetMN(dmn.proTxHash);
                    if (!snapDmn || !snapDmn->state.IsValid()) {
                        continue;
                    }
                }
                if (dmn.state.pubKeyOwner.IsValid() && seenOutpoints.insert(dmn.collateralOutpoint).second) {
                    enabledMns.push_back(QuorumCandidate{dmn.collateralOutpoint, dmn.state.pubKeyOwner, dmn.proTxHash});
                }
            }

            // Height-gated mid-epoch turnover resilience: if snapshot survivors drop below 5,
            // deterministically top up / fall back to currently valid MNs before returning empty or hitting 0-miner halt.
            if (fHasSnapshot && enabledMns.size() < 5 &&
                nHeight >= Params().GetConsensus().nAdamQuorumResilienceHeight) {
                for (const auto& kv : mnList->mapMNs) {
                    const dip3::CDeterministicMN& dmn = kv.second;
                    if (!dmn.state.IsValid()) {
                        continue;
                    }
                    if (dmn.state.pubKeyOwner.IsValid() && seenOutpoints.insert(dmn.collateralOutpoint).second) {
                        fallbackMns.push_back(QuorumCandidate{dmn.collateralOutpoint, dmn.state.pubKeyOwner, dmn.proTxHash});
                    }
                }
            }
        }
    }

    const size_t nVerifiedOnChainMNs = enabledMns.size() + fallbackMns.size();
    const int nEffectiveQuorumSize = (nQuorumSize > 0) ? nQuorumSize : GetTargetQuorumSize(nHeight, nVerifiedOnChainMNs);

    auto scoreCandidate = [&](const COutPoint& prevout, const uint256& proTxHash) -> uint256 {
        CHashWriter ss(SER_GETHASH, PROTOCOL_VERSION);
        ss << seed;
        ss << prevout.hash;
        ss << prevout.n;
        ss << proTxHash;
        return ss.GetHash();
    };

    std::set<CPubKey> selectedPubKeys;
    std::set<CBLSPubKey> seenQuorumBlsKeys;
    auto appendRankedCandidates = [&](std::vector<QuorumCandidate>& cands) {
        std::sort(cands.begin(), cands.end(), [](const QuorumCandidate& a, const QuorumCandidate& b) {
            if (a.collateralOutpoint != b.collateralOutpoint) {
                return a.collateralOutpoint < b.collateralOutpoint;
            }
            if (a.proTxHash != b.proTxHash) {
                return a.proTxHash < b.proTxHash;
            }
            return a.pubKeyMasternode < b.pubKeyMasternode;
        });

        // Sort verified Active Masternodes deterministically by score(seed, collateral outpoint, proTxHash)
        std::vector<std::pair<uint256, QuorumCandidate>> sortedMns;
        sortedMns.reserve(cands.size());
        for (const auto& cand : cands) {
            sortedMns.push_back({scoreCandidate(cand.collateralOutpoint, cand.proTxHash), cand});
        }
        std::sort(sortedMns.begin(), sortedMns.end(), [](const std::pair<uint256, QuorumCandidate>& a, const std::pair<uint256, QuorumCandidate>& b) {
            if (a.first != b.first) {
                return a.first < b.first;
            }
            if (a.second.collateralOutpoint != b.second.collateralOutpoint) {
                return a.second.collateralOutpoint < b.second.collateralOutpoint;
            }
            return a.second.proTxHash < b.second.proTxHash;
        });

        for (size_t i = 0; i < sortedMns.size() && members.size() < (size_t)nEffectiveQuorumSize; ++i) {
            const QuorumCandidate& mn = sortedMns[i].second;
            CBLSPubKey onChainBls;
            if (fUseDip3 && mnList) {
                const dip3::CDeterministicMN* dmn = mnList->GetMNByOwner(mn.pubKeyMasternode);
                if (dmn && dmn->state.blsPubKeyOperator.IsValid()) {
                    onChainBls = dmn->state.blsPubKeyOperator;
                }
            }
            CBLSPubKey dedupBls = onChainBls;
            if (!dedupBls.IsValid() && !fUseDip3) {
                GetPinnedBLSPubKey(mn.pubKeyMasternode, dedupBls, MakeActiveChainPinPredicate(pindexPrev));
            }
            if (dedupBls.IsValid() && !seenQuorumBlsKeys.insert(dedupBls).second) {
                continue;
            }
            members.push_back(CQuorumMember(mn.collateralOutpoint, mn.pubKeyMasternode, onChainBls));
            selectedPubKeys.insert(mn.pubKeyMasternode);
        }
    };

    appendRankedCandidates(enabledMns);
    if (!fallbackMns.empty() && members.size() < (size_t)nEffectiveQuorumSize) {
        appendRankedCandidates(fallbackMns);
    }

    // Bootstrap fallback when < 5 verified Active Masternodes exist:
    // Keep all 1..4 real Active Masternodes guaranteed in the quorum and fill ONLY the remaining slots
    // using quota-isolated miner candidates (max 2 Coin-Locks, then Bootstrap/Zero-Coin, then overflow Coin-Lock).
    if (nVerifiedOnChainMNs < 5 && members.size() < (size_t)nEffectiveQuorumSize) {
        std::set<CPubKey> mnPoolKeys, coinLockKeys, bootstrapKeys;
        std::map<CPubKey, CBLSPubKey> poolBlsKeys;
        std::vector<CPubKey> pool = GetAdamMinerPool(nHeight - 1, pView, &mnPoolKeys, &coinLockKeys, nullptr, nullptr, &bootstrapKeys, nullptr, &poolBlsKeys, nullptr, pindexPrev);

        std::vector<std::pair<uint256, CQuorumMember>> vCoinLockRanked;
        std::vector<std::pair<uint256, CQuorumMember>> vBootstrapRanked;
        std::vector<std::pair<uint256, CQuorumMember>> vZeroOrUntieredRanked;

        for (size_t i = 0; i < pool.size(); ++i) {
            const CPubKey& pk = pool[i];
            if (selectedPubKeys.count(pk) || mnPoolKeys.count(pk)) continue;
            CBLSPubKey candBls;
            auto itBls = poolBlsKeys.find(pk);
            if (itBls != poolBlsKeys.end() && itBls->second.IsValid()) {
                candBls = itBls->second;
            }
            const COutPoint synthOut(Hash(pk.begin(), pk.end()), static_cast<uint32_t>(i));
            const std::pair<uint256, CQuorumMember> item(scoreCandidate(synthOut, UINT256_ZERO), CQuorumMember(synthOut, pk, candBls));
            if (coinLockKeys.count(pk)) {
                vCoinLockRanked.push_back(item);
            } else if (bootstrapKeys.count(pk)) {
                vBootstrapRanked.push_back(item);
            } else {
                vZeroOrUntieredRanked.push_back(item);
            }
        }

        auto cmpScore = [](const std::pair<uint256, CQuorumMember>& a, const std::pair<uint256, CQuorumMember>& b) {
            return a.first < b.first;
        };
        std::sort(vCoinLockRanked.begin(), vCoinLockRanked.end(), cmpScore);
        std::sort(vBootstrapRanked.begin(), vBootstrapRanked.end(), cmpScore);
        std::sort(vZeroOrUntieredRanked.begin(), vZeroOrUntieredRanked.end(), cmpScore);

        static constexpr size_t LLMQ_FALLBACK_COIN_LOCK_CAP = 2;
        const size_t nClPrimary = std::min<size_t>(vCoinLockRanked.size(), LLMQ_FALLBACK_COIN_LOCK_CAP);

        auto appendUpToQuorum = [&](const std::vector<std::pair<uint256, CQuorumMember>>& vec, size_t startIdx, size_t maxCount = std::numeric_limits<size_t>::max()) {
            const size_t limit = (maxCount == std::numeric_limits<size_t>::max()) ? vec.size() : std::min(vec.size(), maxCount);
            for (size_t i = startIdx; i < limit && members.size() < (size_t)nEffectiveQuorumSize; ++i) {
                const CPubKey& candPk = vec[i].second.pubKeyMasternode;
                if (selectedPubKeys.count(candPk)) {
                    continue;
                }
                CBLSPubKey candBls = vec[i].second.blsPubKey;
                if (!candBls.IsValid()) {
                    GetPinnedBLSPubKey(candPk, candBls, MakeActiveChainPinPredicate(pindexPrev));
                }
                if (candBls.IsValid() && !seenQuorumBlsKeys.insert(candBls).second) {
                    continue;
                }
                if (selectedPubKeys.insert(candPk).second) {
                    members.push_back(vec[i].second);
                }
            }
        };

        appendUpToQuorum(vCoinLockRanked, 0, nClPrimary);
        appendUpToQuorum(vBootstrapRanked, 0);
        appendUpToQuorum(vZeroOrUntieredRanked, 0);
        appendUpToQuorum(vCoinLockRanked, nClPrimary);
    }

    LogPrint(BCLog::MASTERNODE, "%s: Elected %d members for quorum at height %d (verified active masternodes: %d)\n",
             __func__, members.size(), nHeight, nVerifiedOnChainMNs);

    return members;
}

CQuorum BuildDeterministicQuorum(int nHeight, const CBlockIndex* pindexPrev, const CCoinsViewCache* pView)
{
    CQuorum quorum;
    quorum.nHeight = nHeight;
    
    uint256 blockHash;
    if (pindexPrev) {
        if (pindexPrev->nHeight == nHeight) {
            quorum.quorumHash = pindexPrev->GetBlockHash();
        } else if (pindexPrev->nHeight > nHeight) {
            const CBlockIndex* pAncestor = pindexPrev->GetAncestor(nHeight);
            if (pAncestor) quorum.quorumHash = pAncestor->GetBlockHash();
        }
    }
    if (quorum.quorumHash.IsNull()) {
        if (GetBlockHash(blockHash, nHeight)) {
            quorum.quorumHash = blockHash;
        }
    }
    
    quorum.members = ElectQuorumMembers(nHeight, 0, pindexPrev, pView); // Dynamically scaled quorum size (5 -> 9 -> 11 -> 15)
    return quorum;
}

CQuorum GetActiveQuorum(int nHeight, const CBlockIndex* pindexPrev, const CCoinsViewCache* pView)
{
    // Check if Quorum Rotation is active
    bool fRotationActive = false;
    if (Params().NetworkID() == CBaseChainParams::MAIN) {
        fRotationActive = (nHeight >= 200);
    } else if (Params().NetworkID() == CBaseChainParams::TESTNET) {
        fRotationActive = (nHeight >= 200);
    } else { // regtest
        fRotationActive = (nHeight >= 800);
    }

    int nTargetHeight = nHeight;
    if (!fRotationActive) {
        nTargetHeight = (nHeight / 100) * 100;
        if (Params().NetworkID() == CBaseChainParams::TESTNET || Params().NetworkID() == CBaseChainParams::REGTEST) {
            nTargetHeight = (nHeight / 10) * 10;
        }
        int nPoMBLHeight = Params().GetConsensus().vUpgrades[Consensus::UPGRADE_MODELD].nActivationHeight;
        if (nTargetHeight < nPoMBLHeight) {
            nTargetHeight = nPoMBLHeight;
        }
    }

    bool fCanLookupCache = false;
    bool fCanPopulateCache = false;
    uint256 prevBlockHash;
    if (pindexPrev) {
        prevBlockHash = pindexPrev->GetBlockHash();
        const bool fViewMatchesPrev = !pView ||
            pView == pcoinsTip ||
            (!pView->GetBestBlock().IsNull() && pView->GetBestBlock() == prevBlockHash);
        if (fViewMatchesPrev) {
            bool fOnActiveChain = false;
            bool fCoinsTipAtPrev = false;
            bool fIsPrevOfTipWithDip3Mns = false;
            {
                LOCK(cs_main);
                fOnActiveChain = chainActive.Contains(pindexPrev);
                fCoinsTipAtPrev = (pcoinsTip && !pcoinsTip->GetBestBlock().IsNull() && pcoinsTip->GetBestBlock() == prevBlockHash);
                if (!fCoinsTipAtPrev && fOnActiveChain && chainActive.Tip() && chainActive.Tip()->pprev == pindexPrev &&
                    deterministicMNManager && pindexPrev->nHeight > 0 && deterministicMNManager->HasListForBlock(prevBlockHash)) {
                    const dip3::CDeterministicMNListCPtr prevMnList = deterministicMNManager->GetListForBlockPtr(pindexPrev);
                    if (prevMnList && prevMnList->GetValidMNsCount() >= 5) {
                        fIsPrevOfTipWithDip3Mns = true;
                    }
                }
            }
            const bool fDip3Required = deterministicMNManager && pindexPrev->nHeight > 0;
            const bool fDip3Ready = !fDip3Required || deterministicMNManager->HasListForBlock(prevBlockHash);
            fCanLookupCache = fOnActiveChain && fDip3Ready && !prevBlockHash.IsNull();
            fCanPopulateCache = fCanLookupCache && (fCoinsTipAtPrev || fIsPrevOfTipWithDip3Mns);
        }
    }

    if (fCanLookupCache) {
        const auto cacheKey = std::make_pair(nTargetHeight, prevBlockHash);
        uint64_t stateGenBefore = 0;
        {
            LOCK(cs_quorum_cache);
            stateGenBefore = g_nAdamStateGen.load();
            if (cachedQuorumPingGen != stateGenBefore) {
                mapQuorumCache.clear();
                cachedQuorumPingGen = stateGenBefore;
            }
            auto it = mapQuorumCache.find(cacheKey);
            if (it != mapQuorumCache.end()) {
                return it->second;
            }
        }
        CQuorum q = BuildDeterministicQuorum(nTargetHeight, pindexPrev, pView);
        if (fCanPopulateCache && !q.members.empty()) {
            LOCK(cs_quorum_cache);
            const uint64_t stateGenAfter = g_nAdamStateGen.load();
            if (cachedQuorumPingGen != stateGenAfter) {
                mapQuorumCache.clear();
                cachedQuorumPingGen = stateGenAfter;
            }
            // Skip cache insertion if a reorg bumped g_nAdamStateGen mid-computation.
            if (stateGenAfter == stateGenBefore) {
                if (mapQuorumCache.size() >= 64) {
                    mapQuorumCache.erase(mapQuorumCache.begin());
                }
                mapQuorumCache[cacheKey] = q;
            }
        }
        return q;
    }

    return BuildDeterministicQuorum(nTargetHeight, pindexPrev, pView);
}

bool GetMasternodePrivKey(const CPubKey& pubKey, CKey& key)
{
    // 1. Try to find key in local active masternode list or config
    for (const auto& activeMasternode : amnodeman.GetActiveMasternodesCopy()) {
        if (ComparePubKeys(activeMasternode.pubKeyMasternode, pubKey)) {
            if (activeMasternode.keyMasternode.IsValid()) {
                key = activeMasternode.keyMasternode;
                return true;
            }
        }
    }
    std::string strMnPrivKey = GetArg("-masternodeprivkey", "");
    struct MnPrivCleanse {
        std::string& s;
        ~MnPrivCleanse() { if (!s.empty()) memory_cleanse(&s[0], s.size()); }
    } mnPrivGuard{strMnPrivKey};
    if (!strMnPrivKey.empty()) {
        CKey k;
        CPubKey pk;
        if (CMessageSigner::GetKeysFromSecret(strMnPrivKey, k, pk)) {
            if (ComparePubKeys(pk, pubKey)) {
                key = k;
                return true;
            }
        }
    }
    // NOTE: Cold controller wallet metadata is intentionally NOT consulted here. LLMQ /
    // coordinator signing must happen exclusively on the hot node (activemasternode.conf), otherwise the
    // cold wallet would impersonate its masternodes and mask hot-node downtime.

    // 2. Try to find the key in the wallet
#ifdef ENABLE_WALLET
    if (pwalletMain) {
        if (pwalletMain->GetKey(pubKey.GetID(), key)) {
            return true;
        }
        CKeyID compID = GetCompressedKeyID(pubKey);
        if (compID != pubKey.GetID() && pwalletMain->GetKey(compID, key)) {
            return true;
        }
    }
#endif



    // 3. For Regtest only, check deterministic keys or derive from public key hash
    if (Params().IsRegTestNet()) {
        for (int i = 0; i < 20; ++i) {
            if (ComparePubKeys(GetAdamDeterministicPubKey(i), pubKey)) {
                key = GetAdamDeterministicKey(i);
                return true;
            }
        }
        uint256 hash = Hash(pubKey.begin(), pubKey.end());
        key.Set(hash.begin(), hash.end(), true);
        return true;
    }

    return false;
}

namespace {
static const int64_t QUORUM_FALLBACK_ROTATION_SLICE_SECS = Consensus::AdamStateMachine::FALLBACK_COORDINATOR_SLOT_SECS;

struct CoordProposalRecord {
    uint256 blockHash;
    int64_t nSlot{-1};
    int64_t nTime{0};
    CoordProposalRecord() = default;
    CoordProposalRecord(const uint256& hashIn, int64_t slotIn, int64_t timeIn)
        : blockHash(hashIn), nSlot(slotIn), nTime(timeIn) {}
};

struct SignedProposal {
    uint256 blockHash;
    CPubKey coordinator;
    int64_t nTime{0};
    int64_t nSlot{-1};
    std::map<CPubKey, CoordProposalRecord> mapCoordProposals;
    std::set<uint256> rejectedBlocks;
};
RecursiveMutex cs_signed_proposals;
std::map<uint256, SignedProposal> mapSignedProposalByPrev;
std::deque<uint256> dequeSignedProposalOrder;

void EvictOldSignedProposalsLocked(int64_t now)
{
    if (mapSignedProposalByPrev.size() > 1000) {
        size_t nChecks = 0;
        const size_t nMaxChecks = dequeSignedProposalOrder.size();
        while (!dequeSignedProposalOrder.empty() && nChecks < nMaxChecks && mapSignedProposalByPrev.size() > 1000) {
            ++nChecks;
            const uint256 frontHash = dequeSignedProposalOrder.front();
            auto itMap = mapSignedProposalByPrev.find(frontHash);
            if (itMap == mapSignedProposalByPrev.end()) {
                dequeSignedProposalOrder.pop_front();
                continue;
            }
            if (now - itMap->second.nTime > 3600) {
                mapSignedProposalByPrev.erase(itMap);
                dequeSignedProposalOrder.pop_front();
            } else {
                break;
            }
        }
        if (mapSignedProposalByPrev.size() > 1500) {
            for (auto it = mapSignedProposalByPrev.begin(); it != mapSignedProposalByPrev.end();) {
                if (now - it->second.nTime > 3600) it = mapSignedProposalByPrev.erase(it);
                else ++it;
            }
        }
    }
    while (mapSignedProposalByPrev.size() >= 2000) {
        while (!dequeSignedProposalOrder.empty()) {
            const uint256 frontHash = dequeSignedProposalOrder.front();
            dequeSignedProposalOrder.pop_front();
            if (mapSignedProposalByPrev.erase(frontHash) > 0) {
                break;
            }
        }
        if (dequeSignedProposalOrder.empty() && mapSignedProposalByPrev.size() >= 2000) {
            mapSignedProposalByPrev.erase(mapSignedProposalByPrev.begin());
        }
    }
}

bool IsAnyProposalLocked(const uint256& prevHash, const std::vector<uint256>& vCandidates, bool fAllowShareOnlyLock)
{
    if (vCandidates.empty()) {
        return false;
    }
    CBlockIndex* pPrevIdx = nullptr;
    {
        LOCK(cs_main);
        for (const uint256& candHash : vCandidates) {
            if (!candHash.IsNull()) {
                auto miCand = mapBlockIndex.find(candHash);
                if (miCand != mapBlockIndex.end() && miCand->second &&
                    (miCand->second->nStatus & BLOCK_HAVE_DATA) &&
                    !(miCand->second->nStatus & BLOCK_FAILED_MASK)) {
                    return true;
                }
            }
        }
        auto miPrev = mapBlockIndex.find(prevHash);
        if (miPrev != mapBlockIndex.end()) {
            pPrevIdx = miPrev->second;
        }
    }

    if (!fAllowShareOnlyLock) {
        return false;
    }

    size_t nMaxShares = 0;
    {
        LOCK(cs_quorum_sigs);
        for (const uint256& candHash : vCandidates) {
            if (candHash.IsNull()) {
                continue;
            }
            auto itSigs = mapQuorumBlockSigs.find(candHash);
            if (itSigs != mapQuorumBlockSigs.end()) {
                nMaxShares = std::max(nMaxShares, itSigs->second.size());
            }
        }
    }
    if (nMaxShares == 0) {
        return false;
    }

    int nEvalHeight = pPrevIdx ? (pPrevIdx->nHeight + 1) : 1;
    size_t nQuorumSize = 5;
    if (pPrevIdx) {
        const CQuorum q = GetActiveQuorum(nEvalHeight, pPrevIdx);
        if (!q.members.empty()) {
            nQuorumSize = q.members.size();
        }
    }
    return nMaxShares >= GetQuorumThreshold(nQuorumSize);
}

bool CanCoordAdvanceSlot(const SignedProposal& prev, const CPubKey& coordinator, int64_t nProposalSlot, int64_t now, std::string* pReasonOut = nullptr, CoordProposalRecord* pPriorRecOut = nullptr)
{
    auto itCoord = prev.mapCoordProposals.find(coordinator);
    if (itCoord == prev.mapCoordProposals.end()) {
        return true;
    }
    const CoordProposalRecord& rec = itCoord->second;
    if (pPriorRecOut) {
        *pPriorRecOut = rec;
    }
    if (nProposalSlot >= 0 && rec.nSlot >= 0 && nProposalSlot > rec.nSlot &&
        (now - rec.nTime) >= QUORUM_MIN_SLOT_SETTLE_SECS) {
        return true;
    }
    if (pReasonOut) {
        *pReasonOut = strprintf("coordinator already signed different block %s (slot %lld vs %lld, %llds ago)",
            rec.blockHash.ToString(), (long long)rec.nSlot, (long long)nProposalSlot, (long long)(now - rec.nTime));
    }
    return false;
}

bool CanViewChangePrev(const SignedProposal& prev, const CPubKey& coordinator, int64_t nProposalSlot, int64_t now)
{
    if (nProposalSlot >= 0 && prev.nSlot >= 0) {
        return nProposalSlot > prev.nSlot && (now - prev.nTime) >= QUORUM_MIN_SLOT_SETTLE_SECS;
    }
    return coordinator != prev.coordinator && (now - prev.nTime) >= QUORUM_EQUIVOCATION_GUARD_SECS;
}

void RecordAcceptedProposal(SignedProposal& prev, const uint256& blockHash, const CPubKey& coordinator, int64_t nProposalSlot, int64_t now, bool fDisplacePrev)
{
    if (fDisplacePrev && prev.blockHash != blockHash) {
        prev.rejectedBlocks.insert(prev.blockHash);
    }
    prev.blockHash = blockHash;
    prev.coordinator = coordinator;
    prev.nTime = now;
    prev.nSlot = nProposalSlot;
    prev.mapCoordProposals[coordinator] = CoordProposalRecord{blockHash, nProposalSlot, now};
}
} // namespace

int64_t ComputeQuorumProposalSlot(int64_t nParentBlockTime, int64_t nProposalBlockTime)
{
    return Consensus::AdamStateMachine::ComputeAdamProposalSlot(nParentBlockTime, nProposalBlockTime);
}

bool AllowQuorumSignature(const uint256& prevHash, const CPubKey& coordinator, const uint256& blockHash, int64_t nProposalSlot, int64_t nNowOverride)
{
    const int64_t now = (nNowOverride >= 0) ? nNowOverride : GetTime();
    uint256 prevHashCandidate;
    uint256 coordPriorHashCandidate;
    int64_t minCandAge = 0;

    {
        LOCK(cs_signed_proposals);

        EvictOldSignedProposalsLocked(now);

        auto it = mapSignedProposalByPrev.find(prevHash);
        if (it == mapSignedProposalByPrev.end()) {
            SignedProposal sp;
            RecordAcceptedProposal(sp, blockHash, coordinator, nProposalSlot, now, false);
            mapSignedProposalByPrev.emplace(prevHash, std::move(sp));
            dequeSignedProposalOrder.push_back(prevHash);
            return true;
        }
        SignedProposal& prev = it->second;
        if (prev.rejectedBlocks.count(blockHash) > 0) {
            LogPrintf("%s: Refusing displaced block %s from coordinator %s on parent %s\n",
                __func__, blockHash.ToString(), coordinator.GetID().ToString(), prevHash.ToString());
            return false;
        }
        if (prev.blockHash == blockHash) {
            prev.mapCoordProposals.emplace(coordinator, CoordProposalRecord{blockHash, nProposalSlot, now});
            return true; // re-broadcast / duplicate of the current signed block
        }
        std::string strCoordReason;
        CoordProposalRecord priorRec;
        if (!CanCoordAdvanceSlot(prev, coordinator, nProposalSlot, now, &strCoordReason, &priorRec)) {
            LogPrintf("%s: Refusing equivocating block %s from coordinator %s on parent %s: %s\n",
                __func__, blockHash.ToString(), coordinator.GetID().ToString(), prevHash.ToString(), strCoordReason);
            return false;
        }
        if (!CanViewChangePrev(prev, coordinator, nProposalSlot, now)) {
            LogPrintf("%s: Refusing to sign block %s from coordinator %s (slot %lld) on parent %s: already signed block %s from coordinator %s (slot %lld) %llds ago\n",
                __func__, blockHash.ToString(), coordinator.GetID().ToString(), (long long)nProposalSlot, prevHash.ToString(),
                prev.blockHash.ToString(), prev.coordinator.GetID().ToString(), (long long)prev.nSlot, (long long)(now - prev.nTime));
            return false;
        }
        prevHashCandidate = prev.blockHash;
        coordPriorHashCandidate = priorRec.blockHash;
        minCandAge = std::max<int64_t>(0, now - prev.nTime);
        if (!priorRec.blockHash.IsNull() && priorRec.blockHash != prev.blockHash) {
            minCandAge = std::min(minCandAge, std::max<int64_t>(0, now - priorRec.nTime));
        }
    }

    // Outside cs_signed_proposals: check whether the prior proposal(s) already reached quorum lock or entered mapBlockIndex.
    std::vector<uint256> vCandidates{prevHashCandidate};
    if (!coordPriorHashCandidate.IsNull() && coordPriorHashCandidate != prevHashCandidate) {
        vCandidates.push_back(coordPriorHashCandidate);
    }
    const bool fAllowShareOnlyLock = (minCandAge < QUORUM_UNMINED_LOCK_EXPIRY_SECS);
    const bool fPrevLocked = IsAnyProposalLocked(prevHash, vCandidates, fAllowShareOnlyLock);

    LOCK(cs_signed_proposals);
    auto it = mapSignedProposalByPrev.find(prevHash);
    if (it == mapSignedProposalByPrev.end()) {
        SignedProposal sp;
        RecordAcceptedProposal(sp, blockHash, coordinator, nProposalSlot, now, false);
        mapSignedProposalByPrev.emplace(prevHash, std::move(sp));
        dequeSignedProposalOrder.push_back(prevHash);
        return true;
    }
    SignedProposal& prev = it->second;
    if (fPrevLocked) {
        LogPrintf("%s: Refusing to sign block %s from coordinator %s on parent %s: previous block %s is already locked in block index or quorum shares\n",
            __func__, blockHash.ToString(), coordinator.GetID().ToString(), prevHash.ToString(), prevHashCandidate.ToString());
        return false;
    }
    if (prev.blockHash != prevHashCandidate) {
        return prev.blockHash == blockHash && !prev.rejectedBlocks.count(blockHash);
    }
    if (prev.rejectedBlocks.count(blockHash) > 0) {
        return false;
    }
    if (CanCoordAdvanceSlot(prev, coordinator, nProposalSlot, now) &&
        CanViewChangePrev(prev, coordinator, nProposalSlot, now)) {
        RecordAcceptedProposal(prev, blockHash, coordinator, nProposalSlot, now, true);
        return true;
    }
    return false;
}

bool CanSignConnectedTipBlock(const uint256& prevHash, const uint256& blockHash)
{
    if (prevHash.IsNull() || blockHash.IsNull()) {
        return false;
    }
    const int64_t now = GetTime();
    LOCK(cs_signed_proposals);
    EvictOldSignedProposalsLocked(now);
    auto it = mapSignedProposalByPrev.find(prevHash);
    if (it == mapSignedProposalByPrev.end()) {
        SignedProposal sp;
        sp.blockHash = blockHash;
        sp.nTime = now;
        sp.nSlot = -1;
        mapSignedProposalByPrev.emplace(prevHash, std::move(sp));
        dequeSignedProposalOrder.push_back(prevHash);
        return true;
    }
    if (it->second.blockHash == blockHash) {
        return true;
    }
    LogPrintf("%s: Refusing to sign connected tip %s on parent %s: already signed competing block %s\n",
        __func__, blockHash.ToString(), prevHash.ToString(), it->second.blockHash.ToString());
    return false;
}

} // namespace llmq
