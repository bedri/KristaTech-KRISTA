// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTA_LLMQ_H
#define KRISTA_LLMQ_H

#include "main.h"
#include "masternode.h"
#include "uint256.h"
#include "key.h"
#include "crypto/bls.h"
#include "serialize.h"
#include "consensus/adam_state_machine.h"

#include <vector>
#include <map>

namespace llmq {

class CQuorumMember {
public:
    COutPoint collateralOutpoint;
    CPubKey pubKeyMasternode;
    CBLSPubKey blsPubKey; // RAM-only on-chain PoP-verified BLS pubkey (invalid for P2PK bootstrap keys)

    CQuorumMember() = default;
    CQuorumMember(const COutPoint& out, const CPubKey& pub, const CBLSPubKey& blsPk = CBLSPubKey())
        : collateralOutpoint(out), pubKeyMasternode(pub), blsPubKey(blsPk) {}

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(collateralOutpoint);
        READWRITE(pubKeyMasternode);
    }
};

class CQuorum {
public:
    int nHeight{0};
    uint256 quorumHash;
    std::vector<CQuorumMember> members;

    CQuorum() = default;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(nHeight);
        READWRITE(quorumHash);
        READWRITE(members);
    }
};

class CQuorumSignature {
public:
    static constexpr uint8_t FORMAT_COMPACT_AGG_BLS = 0x02;
    static constexpr uint8_t FORMAT_HYBRID_BOOTSTRAP_BLS = 0x03;
    static constexpr size_t MAX_QUORUM_MEMBERS = 15;

    uint8_t nFormat{FORMAT_COMPACT_AGG_BLS};
    uint16_t nSignerMask{0};
    uint16_t nAggMask{0};
    CBLSSignature aggSig;
    std::vector<std::pair<uint8_t, std::vector<unsigned char>>> vFallbackSigs; // sorted ascending memberIdx -> CBLSSignedData

    CQuorumSignature() = default;

    template <typename Stream>
    inline void Serialize(Stream& s) const {
        ::Serialize(s, nFormat);
        ::Serialize(s, nSignerMask);
        if (nFormat == FORMAT_COMPACT_AGG_BLS) {
            ::Serialize(s, aggSig);
        } else if (nFormat == FORMAT_HYBRID_BOOTSTRAP_BLS) {
            ::Serialize(s, nAggMask);
            if (nAggMask != 0) {
                ::Serialize(s, aggSig);
            }
            ::WriteCompactSize(s, vFallbackSigs.size());
            for (const auto& entry : vFallbackSigs) {
                ::Serialize(s, entry.first);
                ::WriteCompactSize(s, entry.second.size());
                if (!entry.second.empty()) {
                    s.write((const char*)entry.second.data(), entry.second.size());
                }
            }
        } else {
            throw std::ios_base::failure("invalid CQuorumSignature format");
        }
    }

    template <typename Stream>
    inline void Unserialize(Stream& s) {
        ::Unserialize(s, nFormat);
        ::Unserialize(s, nSignerMask);
        if (nSignerMask == 0 || (nSignerMask & 0x8000u) != 0) {
            throw std::ios_base::failure("invalid CQuorumSignature signer mask");
        }
        if (nFormat == FORMAT_COMPACT_AGG_BLS) {
            ::Unserialize(s, aggSig);
            if (!aggSig.IsValid()) {
                throw std::ios_base::failure("invalid aggregated BLS signature");
            }
            nAggMask = nSignerMask;
            vFallbackSigs.clear();
        } else if (nFormat == FORMAT_HYBRID_BOOTSTRAP_BLS) {
            ::Unserialize(s, nAggMask);
            if ((nAggMask & ~nSignerMask) != 0 || nAggMask == nSignerMask) {
                throw std::ios_base::failure("invalid hybrid quorum aggregation mask");
            }
            if (nAggMask != 0) {
                ::Unserialize(s, aggSig);
                if (!aggSig.IsValid()) {
                    throw std::ios_base::failure("invalid hybrid aggregated BLS signature");
                }
            } else {
                aggSig.Reset();
            }
            const uint64_t nCount = ::ReadCompactSize(s);
            if (nCount == 0 || nCount > MAX_QUORUM_MEMBERS) {
                throw std::ios_base::failure("invalid hybrid fallback signature count");
            }
            vFallbackSigs.clear();
            vFallbackSigs.reserve(nCount);
            int prevIdx = -1;
            uint16_t fallbackMask = 0;
            for (uint64_t i = 0; i < nCount; ++i) {
                uint8_t idx = 0;
                ::Unserialize(s, idx);
                if (idx >= MAX_QUORUM_MEMBERS || static_cast<int>(idx) <= prevIdx) {
                    throw std::ios_base::failure("non-canonical fallback member index");
                }
                prevIdx = static_cast<int>(idx);
                fallbackMask |= static_cast<uint16_t>(1u << idx);
                const uint64_t sigLen = ::ReadCompactSize(s);
                if (sigLen == 0 || sigLen > 512) {
                    throw std::ios_base::failure("invalid fallback signature length");
                }
                std::vector<unsigned char> sig(sigLen);
                s.read((char*)sig.data(), sigLen);
                vFallbackSigs.emplace_back(idx, std::move(sig));
            }
            if (fallbackMask != static_cast<uint16_t>(nSignerMask & ~nAggMask)) {
                throw std::ios_base::failure("hybrid fallback mask mismatch");
            }
        } else {
            throw std::ios_base::failure("unknown CQuorumSignature format");
        }
    }

    size_t GetSignerCount() const;
    bool IsPopulated() const;
    std::vector<size_t> GetSignerIndices(size_t nMaxMembers = MAX_QUORUM_MEMBERS) const;

    bool Verify(const uint256& msgHash, const CQuorum& quorum, const CBlockIndex* pindexPrev = nullptr, BLSDomain domain = BLSDomain::LLMQ_BLOCK, int nVerifyHeight = -1, std::vector<std::pair<CPubKey, CBLSPubKey>>* pVerifiedSignersOut = nullptr) const;
    bool AggregateBLSSignatures(const uint256& msgHash, const CQuorum& quorum, CBLSPubKey& aggPubKeyOut, CBLSSignature& aggSigOut, const CBlockIndex* pindexPrev = nullptr, BLSDomain domain = BLSDomain::LLMQ_BLOCK, int nVerifyHeight = -1) const;
};

/** Assemble a canonical compact O(1) (0x02) or hybrid bootstrap (0x03) quorum signature from raw member shares. */
bool BuildCompactQuorumSignature(
    const uint256& msgHash,
    const CQuorum& quorum,
    const std::vector<std::pair<COutPoint, std::vector<unsigned char>>>& vShares,
    CQuorumSignature& qsigOut,
    const CBlockIndex* pindexPrev = nullptr,
    BLSDomain domain = BLSDomain::LLMQ_BLOCK,
    int nVerifyHeight = -1);

/** 4-byte OP_RETURN tag identifying a hash-committed lag-1 LLMQ receipt in coinbase/coinstake. */
static constexpr uint8_t LLMQ_RECEIPT_TAG[4] = {'K', 'T', 'L', 'Q'};

/** Build the OP_RETURN <"KTLQ" || serialized CQuorumSignature> receipt script. */
CScript BuildLlmqReceiptScript(const CQuorumSignature& qsig);

/** Return true iff script is an exact single-push OP_RETURN receipt prefixed by LLMQ_RECEIPT_TAG. */
bool IsLlmqReceiptScript(const CScript& script);

/** Extract and deserialize a KTLQ receipt from a coinbase/coinstake transaction.
 *  Returns true if absent (fFoundOut=false) or valid single 0-value receipt (fFoundOut=true);
 *  returns false on duplicate KTLQ outputs, non-zero value, or malformed serialization. */
bool ExtractLlmqReceiptFromTx(const CTransaction& tx, CQuorumSignature& qsigOut, bool& fFoundOut, size_t* pOutIdxOut = nullptr);

/** Build the highest-signer-count valid CQuorumSignature for pindexPrev by combining
 *  in-memory quorum shares with disk pindexPrev->vQuorumSig (including disjoint BLS share merging). */
bool BuildBestPrevBlockQuorumSignature(const CBlockIndex* pindexPrev, const CQuorum& quorumPrev, CQuorumSignature& qsigOut);

/** Anti-equivocation check before emitting a late QUORUMSIGSHARE for an already-connected tip. */
bool CanSignConnectedTipBlock(const uint256& prevHash, const uint256& blockHash);

// Compute target LLMQ quorum size from verified on-chain active Masternode count (5 -> 9 -> 11 -> 15)
int GetTargetQuorumSize(int nHeight, size_t nActiveOnChainMNs);

// Select M members deterministically based on seed (if nQuorumSize <= 0, scales dynamically via GetTargetQuorumSize)
std::vector<CQuorumMember> ElectQuorumMembers(int nHeight, int nQuorumSize = 0, const CBlockIndex* pindexPrev = nullptr, const CCoinsViewCache* pView = nullptr);

// Build the deterministic BLS multi-signature quorum committee for nHeight
CQuorum BuildDeterministicQuorum(int nHeight, const CBlockIndex* pindexPrev = nullptr, const CCoinsViewCache* pView = nullptr);

// Get BFT signature threshold for a quorum of nQuorumSize (floor(2N/3)+1)
size_t GetQuorumThreshold(size_t nQuorumSize);

// Get the active quorum for a given block height
CQuorum GetActiveQuorum(int nHeight, const CBlockIndex* pindexPrev = nullptr, const CCoinsViewCache* pView = nullptr);
void ClearQuorumCache();
void CacheBlockQuorumSig(const uint256& blockHash, const std::vector<unsigned char>& vQuorumSig);
void ClearBlockQuorumSigCache();

// Retrieve private key for a masternode (local or deterministic regtest)
bool GetMasternodePrivKey(const CPubKey& pubKey, CKey& key);

/** A quorum member signs at most one block per parent within the active proposal slot window,
 *  using a local guard strictly shorter than the 30s PoBLS fallback slice so modest clock skew
 *  never spills across fallback rotations. */
static const int64_t QUORUM_EQUIVOCATION_GUARD_SECS = Consensus::AdamStateMachine::QUORUM_EQUIVOCATION_GUARD_SECS;

/** Minimum local dwell time before a quorum member switches to a strictly higher proposal slot. */
static const int64_t QUORUM_MIN_SLOT_SETTLE_SECS = Consensus::AdamStateMachine::QUORUM_MIN_SLOT_SETTLE_SECS;

/** Maximum duration a quorum-share-only lock (where the candidate block never reached mapBlockIndex)
 *  may block view-change to a strictly higher proposal slot. Blocks already in mapBlockIndex
 *  remain permanently locked. */
static const int64_t QUORUM_UNMINED_LOCK_EXPIRY_SECS = Consensus::AdamStateMachine::QUORUM_UNMINED_LOCK_EXPIRY_SECS;

/** Compute the deterministic PoBLS proposal slot index for a candidate block timestamp on top of prevTime.
 *  Returns 0 during the primary coordinator window (< ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS),
 *  and 1 + (elapsed - 45) / 30 for subsequent PoBLS fallback rotation slices. */
int64_t ComputeQuorumProposalSlot(int64_t nParentBlockTime, int64_t nProposalBlockTime);

/** Anti-equivocation and slot-aligned view-change guard for local quorum signing. Returns true (and records
 *  the decision) if this node may sign blockHash proposed by coordinator on top of prevHash; refuses same-slot
 *  equivocation, displaced hashes, locked proposals, and rapid sub-settle slot switches. */
bool AllowQuorumSignature(const uint256& prevHash, const CPubKey& coordinator, const uint256& blockHash, int64_t nProposalSlot = -1, int64_t nNowOverride = -1);

} // namespace llmq

#endif // KRISTA_LLMQ_H
