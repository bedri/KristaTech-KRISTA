// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_UTIL_BIP322_H
#define KRISTATECH_UTIL_BIP322_H

#include "primitives/transaction.h"
#include "script/script.h"
#include "uint256.h"

#include <string>
#include <vector>

class CKeyStore;

enum class BIP322Mode {
    SIMPLE,
    FULL,
};

/** Compute the BIP-322 tagged message hash: SHA256("BIP0322-signed-message") || ... || msg. */
uint256 BIP322MessageHash(const std::string& message);

/** Construct the virtual BIP-322 to_spend transaction committing to scriptPubKey and message. */
CMutableTransaction BuildBIP322ToSpend(const CScript& scriptPubKey, const std::string& message);

/** Construct the virtual BIP-322 to_sign transaction spending to_spend:0. */
CMutableTransaction BuildBIP322ToSign(const CTransaction& toSpend,
                                      const CScript& scriptSig = CScript(),
                                      const CScriptWitness& witness = CScriptWitness());

/**
 * Sign a message under BIP-322 (simple or full mode) using keys in keystore for scriptPubKey.
 * Simple mode requires a native witness program (P2WPKH, P2WSH, or P2TR).
 */
bool SignMessageBIP322(const CKeyStore& keystore,
                       const CScript& scriptPubKey,
                       const std::string& message,
                       BIP322Mode mode,
                       std::string& sigBase64Out,
                       std::string& errOut);

/** Verify a Base64-encoded BIP-322 signature (simple or full) against scriptPubKey and message. */
bool VerifyMessageBIP322(const CScript& scriptPubKey,
                         const std::string& sigBase64,
                         const std::string& message,
                         std::string* errOut = nullptr);

/**
 * Prepare a BIP-341 Taproot key-path sighash (SIGHASH_DEFAULT) for a BIP-322 message proof
 * so external co-signers (e.g., Shared MN MuSig2 participants) can jointly sign it.
 */
bool CreateMuSig2BIP322Sighash(const CScript& taprootScriptPubKey,
                               const std::string& message,
                               uint256& toSpendTxidOut,
                               uint256& sighashOut,
                               std::string& errOut);

/**
 * Package and verify a 64-byte aggregate BIP-340 Schnorr signature into a BIP-322 simple
 * Base64 signature proof for taprootScriptPubKey and message.
 */
bool FinalizeMuSig2BIP322(const CScript& taprootScriptPubKey,
                          const std::string& message,
                          const std::vector<unsigned char>& schnorrSig64,
                          std::string& sigBase64Out,
                          std::string& errOut);

#endif // KRISTATECH_UTIL_BIP322_H
