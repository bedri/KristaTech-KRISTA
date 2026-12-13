// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_EVO_DETERMINISTICMNS_H
#define KRISTATECH_EVO_DETERMINISTICMNS_H

#include "amount.h"
#include "crypto/bls.h"
#include "dbwrapper.h"
#include "netaddress.h"
#include "primitives/transaction.h"
#include "pubkey.h"
#include "script/script.h"
#include "serialize.h"
#include "sync.h"
#include "uint256.h"

#include <list>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <utility>
#include <vector>

class CBlock;
class CBlockIndex;
class CCoinsViewCache;
class CValidationState;

namespace dip3 {

static const char PROTX_MAGIC[6] = {'K', 'T', 'D', 'I', 'P', '3'};
static const int PROTX_MIN_COLLATERAL_CONFS = 15;
static const int POSE_MAX_PENALTY = 100;

static const size_t MAX_SHARED_MN_PAYEES = 5;
static const uint16_t MIN_SHARED_MN_SHARE_BPS = 2000;
static const uint16_t SHARED_MN_TOTAL_BPS = 10000;
static const size_t MAX_PROTX_PAYLOAD_SCRIPT_SIZE = 2048;
static const size_t MAX_PROTX_TAPSCRIPT_SIZE = 520;
static const size_t MAX_PROTX_CONTROL_BLOCK_DEPTH = 16;
static const size_t MAX_PROTX_CONTROL_BLOCK_SIZE = 33 + 32 * MAX_PROTX_CONTROL_BLOCK_DEPTH;
static const CAmount DEFAULT_CTV_REFUND_FEE = 100000;

enum ProTxAuthMode : uint8_t {
    PROTX_AUTH_ECDSA_P2PKH = 0,
    PROTX_AUTH_TAPROOT_KEYPATH = 1,
    PROTX_AUTH_TAPROOT_SCRIPT = 2,
};

struct CMasternodePayeeShare {
    CScript scriptPubKey;
    uint16_t nShareBps{0};

    CMasternodePayeeShare() = default;
    CMasternodePayeeShare(CScript scriptIn, uint16_t nShareBpsIn)
        : scriptPubKey(std::move(scriptIn)), nShareBps(nShareBpsIn) {}

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(*(CScriptBase*)(&scriptPubKey));
        READWRITE(nShareBps);
    }

    friend bool operator==(const CMasternodePayeeShare& a, const CMasternodePayeeShare& b) {
        return a.scriptPubKey == b.scriptPubKey && a.nShareBps == b.nShareBps;
    }
    friend bool operator!=(const CMasternodePayeeShare& a, const CMasternodePayeeShare& b) {
        return !(a == b);
    }
};

struct CProTxTapscriptAuth {
    std::vector<unsigned char> leafScript;
    std::vector<unsigned char> controlBlock;
    std::vector<std::vector<unsigned char>> vchSigs;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(leafScript);
        READWRITE(controlBlock);
        READWRITE(vchSigs);
    }
};

struct CDeterministicMNSharedMeta {
    uint8_t nCollateralType{0}; // 0 = P2PKH, 1 = WitnessV1Taproot
    std::vector<CMasternodePayeeShare> vPayees;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(nCollateralType);
        READWRITE(vPayees);
    }
};

uint256 ComputeProTxKeyPathSigHash(const uint256& signHash);
uint256 ComputeProTxTapscriptSigHash(const uint256& leafHash, const uint256& signHash);
CScript BuildKtProTxAdminLeafScript(uint16_t nThreshold, const std::vector<CXOnlyPubKey>& vPubKeys);
CScript BuildTapscriptMultisigLeafScript(uint16_t nThreshold, const std::vector<CXOnlyPubKey>& vPubKeys, bool fExactMatch = false);
bool IsCanonicalSharedPayoutScript(const CScript& script);

enum ProTxType : uint8_t {
    PROTX_NONE = 0,
    PROTX_REG = 1,
    PROTX_UPSERV = 2,
    PROTX_UPREG = 3,
    PROTX_UPREV = 4,
};

uint256 CalcProTxInputsHash(const CTransaction& tx);

class CProRegTx {
public:
    uint16_t nVersion{1};
    COutPoint collateralOutpoint;
    CService addr;
    CPubKey pubKeyOwner;
    CBLSPubKey blsPubKeyOperator;
    CBLSSignature blsPoP;
    CKeyID keyIDVoting;
    uint16_t nOperatorReward{0};
    CScript scriptPayout;
    uint256 inputsHash;
    std::vector<unsigned char> vchSig;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(nVersion);
        READWRITE(collateralOutpoint);
        READWRITE(addr);
        READWRITE(pubKeyOwner);
        READWRITE(blsPubKeyOperator);
        if (nVersion >= 2) {
            READWRITE(blsPoP);
        }
        READWRITE(keyIDVoting);
        READWRITE(nOperatorReward);
        if (nVersion >= 3) {
            READWRITE(vPayees);
            READWRITE(inputsHash);
            READWRITE(nAuthMode);
            if (nAuthMode == PROTX_AUTH_TAPROOT_SCRIPT) {
                READWRITE(tapscriptAuth);
            } else {
                READWRITE(vchSig);
            }
            if (ser_action.ForRead()) {
                scriptPayout = vPayees.empty() ? CScript() : vPayees[0].scriptPubKey;
            }
        } else {
            READWRITE(*(CScriptBase*)(&scriptPayout));
            READWRITE(inputsHash);
            READWRITE(vchSig);
        }
    }

    uint8_t nAuthMode{PROTX_AUTH_ECDSA_P2PKH};
    std::vector<CMasternodePayeeShare> vPayees;
    CProTxTapscriptAuth tapscriptAuth;

    uint256 GetSignHash() const;
    std::string ToString() const;
};

class CProUpServTx {
public:
    uint16_t nVersion{1};
    uint256 proTxHash;
    CService addr;
    CScript scriptOperatorPayout;
    uint256 inputsHash;
    CBLSSignature blsSig;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(nVersion);
        READWRITE(proTxHash);
        READWRITE(addr);
        READWRITE(*(CScriptBase*)(&scriptOperatorPayout));
        READWRITE(inputsHash);
        READWRITE(blsSig);
    }

    uint256 GetSignHash() const;
    std::string ToString() const;
};

class CProUpRegTx {
public:
    uint16_t nVersion{1};
    uint256 proTxHash;
    CBLSPubKey blsPubKeyOperator;
    CBLSSignature blsPoP;
    CKeyID keyIDVoting;
    CScript scriptPayout;
    uint256 inputsHash;
    std::vector<unsigned char> vchSig;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(nVersion);
        READWRITE(proTxHash);
        READWRITE(blsPubKeyOperator);
        if (nVersion >= 2) {
            READWRITE(blsPoP);
        }
        READWRITE(keyIDVoting);
        if (nVersion >= 3) {
            READWRITE(inputsHash);
            READWRITE(nAuthMode);
            if (nAuthMode == PROTX_AUTH_TAPROOT_SCRIPT) {
                READWRITE(tapscriptAuth);
            } else {
                READWRITE(vchSig);
            }
        } else {
            READWRITE(*(CScriptBase*)(&scriptPayout));
            READWRITE(inputsHash);
            READWRITE(vchSig);
        }
    }

    uint8_t nAuthMode{PROTX_AUTH_ECDSA_P2PKH};
    CProTxTapscriptAuth tapscriptAuth;

    uint256 GetSignHash() const;
    std::string ToString() const;
};

class CProUpRevTx {
public:
    uint16_t nVersion{1};
    uint256 proTxHash;
    uint16_t nReason{0};
    uint256 inputsHash;
    CBLSSignature blsSig;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(nVersion);
        READWRITE(proTxHash);
        READWRITE(nReason);
        READWRITE(inputsHash);
        READWRITE(blsSig);
    }

    uint256 GetSignHash() const;
    std::string ToString() const;
};

/** Check whether script is a KTDIP3 OP_RETURN special transaction payload (exempt from generic 83B OP_RETURN policy cap). */
bool IsProTxPayloadScript(const CScript& script);

/** Extract KTDIP3 OP_RETURN payload from a transaction if present. Returns PROTX_NONE if none, or PROTX_NONE with fMalformed=true if invalid encoding. */
ProTxType ExtractProTxPayload(const CTransaction& tx, std::vector<unsigned char>& vchPayloadOut, bool& fMalformed);

/** Build an OP_RETURN scriptPubKey carrying a KTDIP3 special transaction payload. */
template <typename T>
CScript BuildProTxScript(ProTxType type, const T& payload) {
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss.write(PROTX_MAGIC, sizeof(PROTX_MAGIC));
    uint8_t t = static_cast<uint8_t>(type);
    ss << t;
    ss << payload;
    std::vector<unsigned char> vch(ss.begin(), ss.end());
    return CScript() << OP_RETURN << vch;
}

class CDeterministicMNState {
public:
    int nRegisteredHeight{-1};
    int nOperatorKeyHeight{-1};
    int nLastPaidHeight{0};
    int nPoSePenalty{0};
    int nPoSeRevivedHeight{-1};
    int nPoSeBanHeight{-1};
    uint16_t nRevocationReason{0};

    CService addr;
    CPubKey pubKeyOwner;
    CBLSPubKey blsPubKeyOperator;
    CKeyID keyIDVoting;
    uint16_t nOperatorReward{0};
    CScript scriptPayout;
    CScript scriptOperatorPayout;
    bool fTaprootCollateral{false};
    std::vector<CMasternodePayeeShare> vPayees;

    bool IsSharedOrTaproot() const {
        return fTaprootCollateral || !vPayees.empty();
    }

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(nRegisteredHeight);
        READWRITE(nLastPaidHeight);
        READWRITE(nPoSePenalty);
        READWRITE(nPoSeRevivedHeight);
        READWRITE(nPoSeBanHeight);
        READWRITE(nRevocationReason);
        READWRITE(addr);
        READWRITE(pubKeyOwner);
        READWRITE(blsPubKeyOperator);
        READWRITE(keyIDVoting);
        READWRITE(nOperatorReward);
        READWRITE(*(CScriptBase*)(&scriptPayout));
        READWRITE(*(CScriptBase*)(&scriptOperatorPayout));
    }

    bool IsBanned() const { return nPoSeBanHeight != -1; }
    bool IsRevoked() const { return nRevocationReason != 0 || !blsPubKeyOperator.IsValid(); }
    bool IsValid() const { return !IsBanned() && !IsRevoked() && pubKeyOwner.IsValid(); }
};

class CDeterministicMN {
public:
    uint256 proTxHash;
    uint64_t internalId{0};
    COutPoint collateralOutpoint;
    CDeterministicMNState state;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(proTxHash);
        READWRITE(internalId);
        READWRITE(collateralOutpoint);
        READWRITE(state);
    }
};

using CDeterministicMNCPtr = std::shared_ptr<const CDeterministicMN>;

class CDeterministicMNList {
public:
    uint256 blockHash;
    uint256 prevBlockHash; // Transient in-memory parent hash used for diff serialization
    int nHeight{-1};
    uint16_t nDiffChainLen{0}; // Transient in-memory count of diffs since last full snapshot
    uint64_t nTotalRegisteredCount{0};
    std::map<uint256, CDeterministicMN> mapMNs;
    std::map<COutPoint, uint256> mapCollateralToProTx;
    std::map<CBLSPubKey, uint256> mapOperatorToProTx;
    std::map<CPubKey, uint256> mapOwnerToProTx;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(blockHash);
        READWRITE(nHeight);
        READWRITE(nTotalRegisteredCount);
        READWRITE(mapMNs);
        if (ser_action.ForRead()) {
            try {
                std::map<uint256, int> mapOpKeyHeights;
                READWRITE(mapOpKeyHeights);
                for (const auto& kv : mapOpKeyHeights) {
                    auto it = mapMNs.find(kv.first);
                    if (it != mapMNs.end()) {
                        it->second.state.nOperatorKeyHeight = kv.second;
                    }
                }
                try {
                    std::map<uint256, CDeterministicMNSharedMeta> mapSharedMeta;
                    READWRITE(mapSharedMeta);
                    for (const auto& kv : mapSharedMeta) {
                        auto it = mapMNs.find(kv.first);
                        if (it != mapMNs.end()) {
                            it->second.state.fTaprootCollateral = (kv.second.nCollateralType != 0);
                            it->second.state.vPayees = kv.second.vPayees;
                            if (!it->second.state.vPayees.empty()) {
                                it->second.state.scriptPayout = it->second.state.vPayees[0].scriptPubKey;
                            }
                        }
                    }
                } catch (const std::exception&) {
                    // Backward compatibility with legacy evodb lists lacking mapSharedMeta
                }
            } catch (const std::exception&) {
                // Backward compatibility with legacy evodb lists lacking mapOpKeyHeights
            }
            RebuildIndices();
        } else {
            std::map<uint256, int> mapOpKeyHeights;
            std::map<uint256, CDeterministicMNSharedMeta> mapSharedMeta;
            for (const auto& kv : mapMNs) {
                if (kv.second.state.nOperatorKeyHeight >= 0) {
                    mapOpKeyHeights.emplace(kv.first, kv.second.state.nOperatorKeyHeight);
                }
                if (kv.second.state.IsSharedOrTaproot()) {
                    CDeterministicMNSharedMeta meta;
                    meta.nCollateralType = kv.second.state.fTaprootCollateral ? 1 : 0;
                    meta.vPayees = kv.second.state.vPayees;
                    mapSharedMeta.emplace(kv.first, std::move(meta));
                }
            }
            READWRITE(mapOpKeyHeights);
            READWRITE(mapSharedMeta);
        }
    }

    void RebuildIndices();
    bool HasMN(const uint256& proTxHash) const { return mapMNs.count(proTxHash) > 0; }
    bool HasCollateral(const COutPoint& outpoint) const { return mapCollateralToProTx.count(outpoint) > 0; }
    bool HasOperator(const CBLSPubKey& pk) const { return mapOperatorToProTx.count(pk) > 0; }
    bool HasOwner(const CPubKey& pk) const { return mapOwnerToProTx.count(pk) > 0; }

    const CDeterministicMN* GetMN(const uint256& proTxHash) const;
    const CDeterministicMN* GetMNByCollateral(const COutPoint& outpoint) const;
    const CDeterministicMN* GetMNByOperator(const CBLSPubKey& pk) const;
    const CDeterministicMN* GetMNByOwner(const CPubKey& pk) const;

    void AddMN(const CDeterministicMN& mn);
    void UpdateMN(const uint256& proTxHash, const CDeterministicMNState& newState);
    void RemoveMN(const uint256& proTxHash);

    size_t GetAllMNsCount() const { return mapMNs.size(); }
    size_t GetValidMNsCount() const;
    std::vector<CDeterministicMN> GetValidMNs() const;
};

using CDeterministicMNListCPtr = std::shared_ptr<const CDeterministicMNList>;

class CDeterministicMNListDiff {
public:
    uint256 baseBlockHash;
    uint256 blockHash;
    int nHeight{-1};
    uint64_t nTotalRegisteredCount{0};
    std::vector<CDeterministicMN> addedMNs;
    std::vector<std::pair<uint256, CDeterministicMNState> > updatedMNs;
    std::vector<uint256> removedMNs;
    std::map<uint256, int> mapOpKeyHeights;
    std::map<uint256, CDeterministicMNSharedMeta> mapSharedMeta;

    ADD_SERIALIZE_METHODS;
    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action) {
        READWRITE(baseBlockHash);
        READWRITE(blockHash);
        READWRITE(nHeight);
        READWRITE(nTotalRegisteredCount);
        READWRITE(addedMNs);
        READWRITE(updatedMNs);
        READWRITE(removedMNs);
        READWRITE(mapOpKeyHeights);
        if (ser_action.ForRead()) {
            mapSharedMeta.clear();
            try {
                READWRITE(mapSharedMeta);
            } catch (const std::exception&) {
                mapSharedMeta.clear();
            }
        } else {
            READWRITE(mapSharedMeta);
        }
    }
};

class CDeterministicMNManager {
private:
    static const size_t MAX_LIST_CACHE_ENTRIES = 64;
    mutable RecursiveMutex cs;
    std::unique_ptr<CDBWrapper> db;
    mutable std::list<uint256> listCacheOrder; // front = MRU, back = LRU
    mutable std::map<uint256, std::pair<CDeterministicMNListCPtr, std::list<uint256>::iterator> > mapListCache;
    uint256 tipBlockHash;

    static CDeterministicMNListCPtr GetEmptyListPtr();
    void TouchCacheLocked(const uint256& blockHash, const CDeterministicMNListCPtr& listPtr) const;
    void EraseCacheLocked(const uint256& blockHash) const;
    CDeterministicMNListCPtr ReadListPtrFromDB(const uint256& blockHash) const;
    bool ReadListFromDB(const uint256& blockHash, CDeterministicMNList& listOut) const;
    bool WriteListToDB(const uint256& blockHash, const CDeterministicMNList& list, bool fSync, const uint256& pruneBlockHash = uint256());

public:
    static const int SNAPSHOT_INTERVAL = 64;

    CDeterministicMNManager(size_t nCacheSize = 4 << 20, bool fMemory = false, bool fWipe = false);

    bool HasListForBlock(const uint256& blockHash) const;
    bool HasSnapshotForBlock(const uint256& blockHash) const;
    bool HasDiffForBlock(const uint256& blockHash) const;
    uint256 GetTipBlockHash() const;
    bool SetTipBlockHash(const uint256& blockHash);
    bool CheckSpecialTx(const CTransaction& tx, const CBlockIndex* pindexPrev, CValidationState& state, const CCoinsViewCache& view, const CDeterministicMNList* pOverrideList = nullptr) const;
    bool ApplySpecialTxToList(const CTransaction& tx, int nHeight, CDeterministicMNList& mnList, std::set<COutPoint>* pNewCollateralsOut = nullptr) const;
    bool ProcessBlock(const CBlock& block, const CBlockIndex* pindex, CValidationState& state, const CCoinsViewCache& view, bool fJustCheck, CDeterministicMNList* pPreparedListOut = nullptr, uint256* pPruneHashOut = nullptr);
    bool CommitBlockList(const uint256& blockHash, const CDeterministicMNList& list, const uint256& pruneHash);
    bool PruneLists(const std::vector<uint256>& pruneHashes);
    bool UndoBlock(const CBlock& block, const CBlockIndex* pindex);
    bool ImportSnapshotList(const uint256& blockHash,
                            const CDeterministicMNList& list,
                            const std::vector<CDeterministicMNList>& auxLists = {});

    CDeterministicMNListCPtr GetListForBlockPtr(const CBlockIndex* pindex) const;
    CDeterministicMNListCPtr GetListAtChainTipPtr() const;
    CDeterministicMNList GetListForBlock(const CBlockIndex* pindex) const;
    CDeterministicMNList GetListAtChainTip() const;

    /** Apply PoSe penalty to a Masternode at current tip list (used when a committee member misses its duty). */
    void ApplyPoSePunishment(CDeterministicMNList& list, const uint256& proTxHash, int nPenalty, int nHeight) const;
};

/** Compute canonical deterministic hash over a full DIP3 masternode list snapshot. */
uint256 ComputeDeterministicMNListHash(const CDeterministicMNList& list);

} // namespace dip3

extern std::unique_ptr<dip3::CDeterministicMNManager> deterministicMNManager;

bool RegisterDip3MasternodeFromWallet(const COutPoint& colOut,
                                      const CService& addr,
                                      const CBLSPubKey& opPubKey,
                                      std::string& strTxHashOut,
                                      std::string& strErrOut,
                                      uint16_t nOperatorRewardBps = 0,
                                      const std::string& strPayoutAddress = "",
                                      const CBLSSignature* pBlsPoP = nullptr);

bool UpdateDip3ServiceFromWallet(const uint256& proTxHash,
                                 const CService& addr,
                                 const CBLSSecretKey& opSk,
                                 std::string& strTxHashOut,
                                 std::string& strErrOut,
                                 const std::string& strOpPayoutAddress = "");

#endif // KRISTATECH_EVO_DETERMINISTICMNS_H
