// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_EVO_SHAREDMN_H
#define KRISTATECH_EVO_SHAREDMN_H

#include "amount.h"
#include "evo/deterministicmns.h"
#include "primitives/transaction.h"
#include "pubkey.h"
#include "script/script.h"
#include "uint256.h"

#include <cstdint>
#include <string>
#include <vector>

class CKeyStore;

namespace sharedmn {

static constexpr const char* BIP341_NUMS_H_HEX =
    "50929b74c1a04954b78b4b6035e97a5e078a5a0f28ec96d547bfee9ace803ac0";
static constexpr uint32_t DEFAULT_SHARED_MN_CSV_LOCK = 43200; // ~15 days on 30s blocks
static constexpr CAmount MAX_CTV_REFUND_FEE = 10000000;      // 0.1 KRISTA

enum class VaultMode {
    TRUSTLESS = 0,
    CONSORTIUM = 1,
};

struct SharedMNParticipant {
    CPubKey controlPubKey;
    CXOnlyPubKey xOnlyPubKey;
    uint16_t nShareBps{0};
    CScript payoutScript;
    CScript refundScript;
    CAmount nRefundAmount{0};
};

struct SharedMNVault {
    VaultMode mode{VaultMode::TRUSTLESS};
    uint32_t nCsvLock{DEFAULT_SHARED_MN_CSV_LOCK};
    uint16_t nAdminThreshold{0};
    CAmount nCollateralAmount{0};
    CAmount nRefundFeeSat{dip3::DEFAULT_CTV_REFUND_FEE};

    std::vector<SharedMNParticipant> participants; // Sorted canonically by 32B xOnlyPubKey
    std::vector<CPubKey> musig2SortedPubKeys;      // Sorted by BIP-327 33B KeySort
    CPubKey musig2AggPlainPubKey;

    CXOnlyPubKey internalPubKey;
    CXOnlyPubKey outputPubKey;
    bool fOutputParity{false};
    CScript taprootScriptPubKey;
    std::string taprootAddress;
    CPubKey canonicalOwnerPubKey; // 0x02 || outputPubKey

    uint256 ctvRefundHash;
    CMutableTransaction refundTxTemplate;
    CScript leaf0CtvScript;
    uint256 leaf0Hash;
    std::vector<unsigned char> leaf0ControlBlock;
    CScript leaf1AdminScript;
    uint256 leaf1Hash;
    std::vector<unsigned char> leaf1ControlBlock;
    uint256 merkleRoot;

    std::vector<dip3::CMasternodePayeeShare> vPayees;
};

/** Validate a BIP-68 relative locktime sequence number suitable for OP_CSV exit leaves. */
bool ValidateCsvLock(uint32_t nCsvLock, std::string& strErr);

/** Deterministically derive a KTIP-0013 Stage B (Trustless or Consortium) Shared MN Taproot vault. */
bool DeriveSharedMNVault(VaultMode mode,
                         uint32_t nCsvLock,
                         uint16_t nAdminThreshold,
                         CAmount nCollateralAmount,
                         CAmount nRefundFeeSat,
                         const std::vector<SharedMNParticipant>& participantsIn,
                         SharedMNVault& vaultOut,
                         std::string& strErr);

/** Reconstruct and optionally sign the unilateral OP_CTV + CSV refund transaction for a vault collateral UTXO. */
bool BuildCtvRefundExitTransaction(const SharedMNVault& vault,
                                   const COutPoint& collateralOutpoint,
                                   const CKeyStore* pKeyStore,
                                   CMutableTransaction& txOut,
                                   bool& fSignedOut,
                                   std::string& strErr);

/** nSequence used by the instant cooperative exit input (no relative timelock, RBF-signalling). */
static constexpr uint32_t COOP_EXIT_SEQUENCE = 0xfffffffd;

/** Build the unsigned instant cooperative (N-of-N MuSig2 key-path) exit for a TRUSTLESS vault collateral UTXO.
 *  Outputs are byte-identical to the CTV refund template (same per-participant payouts and fee), but the input
 *  carries no CSV wait. Returns the BIP-341 SIGHASH_DEFAULT key-path sighash that all co-owners MuSig2-sign. */
bool BuildCoopExitTransaction(const SharedMNVault& vault,
                              const COutPoint& collateralOutpoint,
                              CMutableTransaction& txOut,
                              uint256& keyPathSigHashOut,
                              std::string& strErr);

/** Attach a 64-byte BIP-340 Schnorr key-path signature to a single-input Taproot spend of spentOutput,
 *  verify it against the output key and BIP-341 sighash, and run full standard script verification. */
bool FinalizeCoopExitTransaction(const CMutableTransaction& txIn,
                                 const CTxOut& spentOutput,
                                 const std::vector<unsigned char>& vchSig64,
                                 CMutableTransaction& txOut,
                                 std::string& strErr);

} // namespace sharedmn

#endif // KRISTATECH_EVO_SHAREDMN_H
