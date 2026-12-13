// Copyright (c) 2018-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_SCRIPT_DESCRIPTOR_H
#define KRISTATECH_SCRIPT_DESCRIPTOR_H

#include "key.h"
#include "keystore.h"
#include "pubkey.h"
#include "script/keyorigin.h"
#include "script/script.h"
#include "script/standard.h"
#include "uint256.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

/**
 * Container for expanded signing metadata produced by descriptor expansion.
 */
struct FlatSigningProvider
{
    std::map<CKeyID, CPubKey> pubkeys;
    std::map<CKeyID, CKey> keys;
    std::map<CKeyID, KeyOriginInfo> origins;
    std::map<CScriptID, CScript> scripts;
    std::map<uint256, CScript> witness_scripts;
    std::map<CXOnlyPubKey, TaprootSpendInfo> taproot_spend_info;
    std::map<CPubKey, std::vector<CPubKey>> musig2_participants;

    void Merge(FlatSigningProvider&& other);
    void Merge(const FlatSigningProvider& other);
};

/**
 * Abstract base class representing a parsed BIP-380..390 Output Script Descriptor.
 */
class Descriptor
{
public:
    virtual ~Descriptor() = default;

    /** Whether expansion depends on a derivation index parameter (wildcard '*'). */
    virtual bool IsRange() const = 0;

    /** Whether sufficient script metadata is known to build solver/spending templates. */
    virtual bool IsSolvable() const = 0;

    /** Whether this descriptor object currently holds embedded private keys. */
    virtual bool HasPrivateKeys() const = 0;

    /** Canonical normalized public descriptor string with BIP-380 checksum (#xxxxxxxx). */
    virtual std::string ToString() const = 0;

    /** Canonical normalized public descriptor string without #checksum suffix. */
    virtual std::string ToStringNoChecksum() const = 0;

    /** Serialized descriptor string preserving private keys when available in descriptor, store, or extKeys (with #checksum). */
    virtual bool ToPrivateString(const CKeyStore& store,
                                 std::string& out,
                                 const std::vector<CExtKey>* extKeys = nullptr) const = 0;

    /** Descriptive function name prefix ("pk", "pkh", "wpkh", "sh", "wsh", "tr", "multi", "sortedmulti", "combo", "addr", "raw"). */
    virtual std::string GetDescriptorType() const = 0;

    /** Expand descriptor at derivation index `pos` into scriptPubKeys and signing metadata. */
    virtual bool Expand(int pos,
                        const CKeyStore* privStore,
                        std::vector<CScript>& output_scripts,
                        FlatSigningProvider& out,
                        std::string& error,
                        const std::vector<CExtKey>* extKeys = nullptr) const = 0;

    /** Collect embedded extended private keys held directly by parsed key providers. */
    virtual std::vector<CExtKey> GetExtKeys() const { return {}; }

    /** Collect embedded single WIF private keys held directly by parsed key providers. */
    virtual std::vector<CKey> GetKeys() const { return {}; }

    /** Collect BIP32 key origin entries present in key expressions. */
    virtual std::vector<KeyOriginInfo> GetOrigins() const { return {}; }
};

/**
 * Compute the 8-character BIP-380 Polymod checksum for `span` (without '#' suffix).
 * Returns empty string if `span` contains a character outside BIP-380 INPUT_CHARSET.
 */
std::string DescriptorChecksum(const std::string& span);

/** Append "#<checksum>" to a checksumless descriptor expression. */
std::string AddDescriptorChecksum(const std::string& desc);

/**
 * Validate optional or required BIP-380 checksum suffix on `desc`.
 * On success, sets `strippedOut` to the expression without "#checksum".
 */
bool CheckDescriptorChecksum(const std::string& desc,
                             std::string& strippedOut,
                             std::string& errorOut,
                             bool requireChecksum = false);

/**
 * Parse a BIP-380..390 descriptor string (expanding BIP-389 multipath `<a;b;...>` tuples if present).
 * When multipath is absent, produces a single descriptor in `out`.
 */
bool ParseDescriptors(const std::string& descriptor,
                      std::vector<std::unique_ptr<Descriptor>>& out,
                      std::string& error,
                      bool requireChecksum = false);

/** Convenience parser for single non-multipath descriptors (fails if multipath expands != 1 branch). */
std::unique_ptr<Descriptor> ParseDescriptor(const std::string& descriptor,
                                            std::string& error,
                                            bool requireChecksum = false);

/**
 * Infer a canonical descriptor (with checksum) for `script` using keys/scripts/origins from `keystore`.
 */
std::string InferDescriptor(const CScript& script,
                            const CKeyStore& keystore,
                            const std::map<CKeyID, KeyOriginInfo>* keyOrigins = nullptr);

/**
 * Reconstruct a canonical public multipath descriptor (with checksum) from expanded branches
 * without leaking any private keys (xprv/WIF). Fails if branches cannot be safely folded.
 */
bool GetCanonicalPublicMultipathDescriptor(const std::vector<std::unique_ptr<Descriptor>>& parsed,
                                           std::string& out,
                                           std::string& error);

#endif // KRISTATECH_SCRIPT_DESCRIPTOR_H
