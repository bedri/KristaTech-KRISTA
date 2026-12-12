// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_SILENTPAYMENTS_H
#define KRISTATECH_SILENTPAYMENTS_H

#include "amount.h"
#include "key.h"
#include "primitives/transaction.h"
#include "pubkey.h"
#include "script/script.h"
#include "uint256.h"

#include <array>
#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace silentpayments {

static constexpr uint8_t SILENT_PAYMENT_ADDRESS_VERSION = 0;

/**
 * BIP-352 static Silent Payment address: version + compressed scan pubkey + compressed spend pubkey.
 */
struct SilentPaymentAddress
{
    uint8_t version{SILENT_PAYMENT_ADDRESS_VERSION};
    CPubKey scanPubKey;
    CPubKey spendPubKey;

    bool IsValid() const
    {
        return version == SILENT_PAYMENT_ADDRESS_VERSION &&
               scanPubKey.IsCompressed() && scanPubKey.IsFullyValid() &&
               spendPubKey.IsCompressed() && spendPubKey.IsFullyValid();
    }

    friend bool operator==(const SilentPaymentAddress& a, const SilentPaymentAddress& b)
    {
        return a.version == b.version &&
               a.scanPubKey == b.scanPubKey &&
               a.spendPubKey == b.spendPubKey;
    }

    friend bool operator!=(const SilentPaymentAddress& a, const SilentPaymentAddress& b)
    {
        return !(a == b);
    }
};

/** Recipient entry passed to BIP-352 sender output derivation. */
struct SilentPaymentRecipient
{
    SilentPaymentAddress address;
    CAmount amount{0};
};

/** Derived BIP-352 P2TR output produced for a single recipient. */
struct SilentPaymentDerivedOutput
{
    CScript scriptPubKey;
    CXOnlyPubKey outputXOnly;
    CAmount amount{0};
    uint32_t k{0};
};

/** Precomputed BIP-352 receiver label index and scalar tweak (t_m). */
struct SilentPaymentLabelEntry
{
    uint32_t labelIndex{0};
    std::array<unsigned char, 32> labelTweak{};
};

/** Output matched during BIP-352 receiver transaction scanning. */
struct SilentPaymentDetectedOutput
{
    uint32_t voutIndex{0};
    CXOnlyPubKey outputXOnly;
    CAmount amount{0};
    uint32_t k{0};
    bool hasLabel{false};
    uint32_t labelIndex{0};
    CKey derivedSpendKey;
};

/**
 * Encode a BIP-352 Silent Payment address with Bech32m using the supplied HRP
 * (e.g. "ktsp", "tksp", "ktrtsp", or "sp" for protocol vectors).
 */
std::string EncodeSilentPaymentAddress(const SilentPaymentAddress& addr, const std::string& hrp);

/**
 * Decode and validate a BIP-352 Silent Payment Bech32m address.
 * If expectedHrp is non-empty, requires dec.hrp == expectedHrp.
 * If matchedHrpOut is non-null, writes the decoded lowercase HRP.
 */
bool DecodeSilentPaymentAddress(const std::string& encoded,
                                const std::string& expectedHrp,
                                SilentPaymentAddress& addrOut,
                                std::string& errOut,
                                std::string* matchedHrpOut = nullptr);

/**
 * Compute BIP-352 label scalar tweak and labeled spend pubkey for label index m:
 *   label_tweak = TaggedHash("BIP0352/Label", b_scan || BE32(m))
 *   B_m = B_spend + label_tweak * G
 */
bool ComputeSilentPaymentLabel(const CKey& scanKey,
                               const CPubKey& spendPubKey,
                               uint32_t labelIndex,
                               CPubKey& labelPubOut,
                               std::array<unsigned char, 32>& labelTweakOut,
                               CPubKey& labeledSpendPubOut);

/**
 * Compute the BIP-352 sender private key scalar (a_i) for a Taproot input.
 * Handles both standard BIP-341 tweaked P2TR inputs (untweakedOutputKey=false)
 * and untweaked P2TR inputs such as re-spent Silent Payment outputs (untweakedOutputKey=true),
 * negating the resulting scalar when the output point Y coordinate is odd so a_i * G == 0x02 || outputXOnly.
 */
bool PrepareSilentPaymentTaprootInputKey(const CKey& key,
                                         bool untweakedOutputKey,
                                         const uint256* merkleRootOpt,
                                         const CXOnlyPubKey& expectedOutputXOnly,
                                         std::array<unsigned char, 32>& privKeyOut);

/** Compute the lexicographically smallest 36-byte serialized COutPoint across all vin entries. */
bool ComputeLowestOutpointBytes(const std::vector<CTxIn>& vin, std::array<unsigned char, 36>& out);

/** Compute BIP-352 TaggedHash("BIP0352/Inputs", lowestOutpoint || sumPubKey). */
uint256 ComputeSilentPaymentInputHash(const std::array<unsigned char, 36>& lowestOutpoint,
                                      const CPubKey& sumPubKey);

/**
 * Derive P2TR output scripts for one or more BIP-352 recipients given the transaction's
 * full vin vector and the eligible input spending scalars (already even-Y adjusted for P2TR).
 */
bool CreateSilentPaymentOutputs(const std::vector<CTxIn>& txVin,
                                const std::vector<std::array<unsigned char, 32>>& inputPrivKeys,
                                const std::vector<SilentPaymentRecipient>& recipients,
                                std::vector<SilentPaymentDerivedOutput>& outputsOut,
                                std::string& errOut);

/**
 * Extract all BIP-352 eligible input public keys from tx + prevouts and sum them into A_sum.
 * Returns false if any input uses an unknown witness version (> 1), if no eligible inputs exist,
 * or if the sum equals the point at infinity.
 */
bool ExtractEligibleInputPubKeySum(const CTransaction& tx,
                                   const std::vector<CTxOut>& prevouts,
                                   CPubKey& sumPubKeyOut);

/**
 * Scan a transaction's P2TR outputs for payments matching (scanKey, spendPubKey) and optional labels.
 * If pSpendKeyOpt is provided and valid, also derives each detected output's spending CKey.
 */
bool ScanTransactionForSilentPayments(const CTransaction& tx,
                                      const std::vector<CTxOut>& prevouts,
                                      const CKey& scanKey,
                                      const CPubKey& spendPubKey,
                                      const CKey* pSpendKeyOpt,
                                      const std::map<CPubKey, SilentPaymentLabelEntry>& labelMap,
                                      std::vector<SilentPaymentDetectedOutput>& detectedOut);

} // namespace silentpayments

#endif // KRISTATECH_SILENTPAYMENTS_H
