// Copyright (c) 2009-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_PSBT_H
#define BITCOIN_PSBT_H

#include "primitives/transaction.h"
#include "pubkey.h"
#include "script/keyorigin.h"
#include "script/script.h"
#include "script/sign.h"
#include "serialize.h"
#include "streams.h"
#include "uint256.h"

#include <map>
#include <set>
#include <string>
#include <vector>

static constexpr uint8_t PSBT_MAGIC_BYTES[5] = {'p', 's', 'b', 't', 0xff};

// Global types
static constexpr uint8_t PSBT_GLOBAL_UNSIGNED_TX = 0x00;
static constexpr uint8_t PSBT_GLOBAL_XPUB = 0x01;
static constexpr uint8_t PSBT_GLOBAL_VERSION = 0xFB;
static constexpr uint8_t PSBT_GLOBAL_PROPRIETARY = 0xFC;

// Per-input types
static constexpr uint8_t PSBT_IN_NON_WITNESS_UTXO = 0x00;
static constexpr uint8_t PSBT_IN_WITNESS_UTXO = 0x01;
static constexpr uint8_t PSBT_IN_PARTIAL_SIG = 0x02;
static constexpr uint8_t PSBT_IN_SIGHASH = 0x03;
static constexpr uint8_t PSBT_IN_REDEEMSCRIPT = 0x04;
static constexpr uint8_t PSBT_IN_WITNESSSCRIPT = 0x05;
static constexpr uint8_t PSBT_IN_BIP32_DERIVATION = 0x06;
static constexpr uint8_t PSBT_IN_SCRIPTSIG = 0x07;
static constexpr uint8_t PSBT_IN_SCRIPTWITNESS = 0x08;
static constexpr uint8_t PSBT_IN_TAP_KEY_SIG = 0x13;
static constexpr uint8_t PSBT_IN_TAP_SCRIPT_SIG = 0x14;
static constexpr uint8_t PSBT_IN_TAP_LEAF_SCRIPT = 0x15;
static constexpr uint8_t PSBT_IN_TAP_BIP32_DERIVATION = 0x16;
static constexpr uint8_t PSBT_IN_TAP_INTERNAL_KEY = 0x17;
static constexpr uint8_t PSBT_IN_TAP_MERKLE_ROOT = 0x18;
static constexpr uint8_t PSBT_IN_MUSIG2_PARTICIPANT_PUBKEYS = 0x1a;
static constexpr uint8_t PSBT_IN_MUSIG2_PUB_NONCE = 0x1b;
static constexpr uint8_t PSBT_IN_MUSIG2_PARTIAL_SIG = 0x1c;
static constexpr uint8_t PSBT_IN_PROPRIETARY = 0xFC;

// Per-output types
static constexpr uint8_t PSBT_OUT_REDEEMSCRIPT = 0x00;
static constexpr uint8_t PSBT_OUT_WITNESSSCRIPT = 0x01;
static constexpr uint8_t PSBT_OUT_BIP32_DERIVATION = 0x02;
static constexpr uint8_t PSBT_OUT_TAP_INTERNAL_KEY = 0x05;
static constexpr uint8_t PSBT_OUT_TAP_TREE = 0x06;
static constexpr uint8_t PSBT_OUT_TAP_BIP32_DERIVATION = 0x07;
static constexpr uint8_t PSBT_OUT_MUSIG2_PARTICIPANT_PUBKEYS = 0x08;
static constexpr uint8_t PSBT_OUT_PROPRIETARY = 0xFC;

static constexpr uint8_t PSBT_SEPARATOR = 0x00;
static constexpr uint32_t PSBT_HIGHEST_VERSION = 0;

static constexpr size_t MAX_PSBT_ENTRIES_PER_MAP = 1024;
static constexpr size_t MAX_PSBT_TOTAL_ENTRIES = 16384;
static constexpr size_t MAX_PSBT_UNKNOWN_ENTRIES = 256;
static constexpr size_t MAX_PSBT_WITNESS_STACK_ITEMS = 1000;

struct TapTreeLeaf {
    uint8_t depth{0};
    uint8_t leaf_version{0xc0};
    CScript script;

    friend bool operator==(const TapTreeLeaf& a, const TapTreeLeaf& b) {
        return a.depth == b.depth && a.leaf_version == b.leaf_version && a.script == b.script;
    }
    friend bool operator!=(const TapTreeLeaf& a, const TapTreeLeaf& b) {
        return !(a == b);
    }
};

struct MuSig2SessionKey {
    CPubKey participant_pubkey;
    CPubKey agg_pubkey;
    uint256 leaf_hash;
    bool has_leaf_hash{false};

    friend bool operator==(const MuSig2SessionKey& a, const MuSig2SessionKey& b) {
        return a.participant_pubkey == b.participant_pubkey &&
               a.agg_pubkey == b.agg_pubkey &&
               a.has_leaf_hash == b.has_leaf_hash &&
               (!a.has_leaf_hash || a.leaf_hash == b.leaf_hash);
    }
    friend bool operator!=(const MuSig2SessionKey& a, const MuSig2SessionKey& b) {
        return !(a == b);
    }
    friend bool operator<(const MuSig2SessionKey& a, const MuSig2SessionKey& b) {
        if (a.participant_pubkey != b.participant_pubkey) return a.participant_pubkey < b.participant_pubkey;
        if (a.agg_pubkey != b.agg_pubkey) return a.agg_pubkey < b.agg_pubkey;
        if (a.has_leaf_hash != b.has_leaf_hash) return a.has_leaf_hash < b.has_leaf_hash;
        if (a.has_leaf_hash && a.leaf_hash != b.leaf_hash) return a.leaf_hash < b.leaf_hash;
        return false;
    }
};

namespace psbt_detail {

bool IsValidPSBTAmount(CAmount amount);

inline std::vector<unsigned char> SerializeTapBip32PathValue(const std::set<uint256>& leaf_hashes, const KeyOriginInfo& origin) {
    CDataStream ds(SER_NETWORK, PROTOCOL_VERSION);
    WriteCompactSize(ds, leaf_hashes.size());
    for (const uint256& lh : leaf_hashes) {
        ds.write(reinterpret_cast<const char*>(lh.begin()), 32);
    }
    ds.write(reinterpret_cast<const char*>(origin.fingerprint), sizeof(origin.fingerprint));
    for (uint32_t idx : origin.path) {
        ds << idx;
    }
    return std::vector<unsigned char>(ds.begin(), ds.end());
}

inline void UnserializeTapBip32PathValue(const std::vector<unsigned char>& val,
                                         std::set<uint256>& leaf_hashes_out,
                                         KeyOriginInfo& origin_out) {
    CDataStream ds(val, SER_NETWORK, PROTOCOL_VERSION);
    const uint64_t num_hashes = ReadCompactSize(ds);
    if (num_hashes > 1024) {
        throw std::ios_base::failure("Too many leaf hashes in PSBT_TAP_BIP32_DERIVATION");
    }
    leaf_hashes_out.clear();
    for (uint64_t i = 0; i < num_hashes; ++i) {
        if (ds.size() < 32) {
            throw std::ios_base::failure("Truncated leaf hash in PSBT_TAP_BIP32_DERIVATION");
        }
        std::vector<unsigned char> buf(32);
        ds.read(reinterpret_cast<char*>(buf.data()), 32);
        leaf_hashes_out.insert(uint256(buf));
    }
    if (ds.size() < 4 || (ds.size() % 4) != 0) {
        throw std::ios_base::failure("Invalid BIP32 path in PSBT_TAP_BIP32_DERIVATION");
    }
    origin_out.path.clear();
    ds.read(reinterpret_cast<char*>(origin_out.fingerprint), sizeof(origin_out.fingerprint));
    while (!ds.empty()) {
        uint32_t idx = 0;
        ds >> idx;
        origin_out.path.push_back(idx);
    }
}

inline std::vector<unsigned char> SerializeMuSig2ParticipantsValue(const std::vector<CPubKey>& participants) {
    std::vector<unsigned char> val;
    val.reserve(participants.size() * 33);
    for (const CPubKey& pk : participants) {
        if (!pk.IsCompressed() || !pk.IsValid()) {
            throw std::ios_base::failure("Invalid participant pubkey for PSBT_MUSIG2_PARTICIPANT_PUBKEYS");
        }
        val.insert(val.end(), pk.begin(), pk.end());
    }
    return val;
}

inline void UnserializeMuSig2ParticipantsValue(const std::vector<unsigned char>& val, std::vector<CPubKey>& participants_out) {
    if (val.size() < 33 || (val.size() % 33) != 0 || val.size() > 33 * 1024) {
        throw std::ios_base::failure("Invalid PSBT_MUSIG2_PARTICIPANT_PUBKEYS value size");
    }
    participants_out.clear();
    participants_out.reserve(val.size() / 33);
    for (size_t off = 0; off < val.size(); off += 33) {
        CPubKey pk(val.begin() + off, val.begin() + off + 33);
        if (!pk.IsCompressed() || !pk.IsValid()) {
            throw std::ios_base::failure("Invalid participant pubkey in PSBT_MUSIG2_PARTICIPANT_PUBKEYS");
        }
        participants_out.push_back(pk);
    }
}

inline std::vector<unsigned char> SerializeMuSig2SessionKeyData(const MuSig2SessionKey& sk) {
    std::vector<unsigned char> key_data;
    key_data.reserve(sk.has_leaf_hash ? 98 : 66);
    key_data.insert(key_data.end(), sk.participant_pubkey.begin(), sk.participant_pubkey.end());
    key_data.insert(key_data.end(), sk.agg_pubkey.begin(), sk.agg_pubkey.end());
    if (sk.has_leaf_hash) {
        key_data.insert(key_data.end(), sk.leaf_hash.begin(), sk.leaf_hash.end());
    }
    return key_data;
}

inline MuSig2SessionKey UnserializeMuSig2SessionKeyData(const std::vector<unsigned char>& full_key) {
    if (full_key.size() != 67 && full_key.size() != 99) {
        throw std::ios_base::failure("Invalid MuSig2 PSBT key length");
    }
    MuSig2SessionKey sk;
    sk.participant_pubkey = CPubKey(full_key.begin() + 1, full_key.begin() + 34);
    sk.agg_pubkey = CPubKey(full_key.begin() + 34, full_key.begin() + 67);
    if (!sk.participant_pubkey.IsCompressed() || !sk.participant_pubkey.IsValid() ||
        !sk.agg_pubkey.IsCompressed() || !sk.agg_pubkey.IsValid()) {
        throw std::ios_base::failure("Invalid pubkey in MuSig2 PSBT key");
    }
    if (full_key.size() == 99) {
        sk.has_leaf_hash = true;
        sk.leaf_hash = uint256(std::vector<unsigned char>(full_key.begin() + 67, full_key.end()));
    }
    return sk;
}

inline std::vector<unsigned char> SerializeTapTreeValue(const std::vector<TapTreeLeaf>& tree) {
    CDataStream ds(SER_NETWORK, PROTOCOL_VERSION);
    for (const TapTreeLeaf& leaf : tree) {
        ds << leaf.depth << leaf.leaf_version << *(const CScriptBase*)(&leaf.script);
    }
    return std::vector<unsigned char>(ds.begin(), ds.end());
}

inline void UnserializeTapTreeValue(const std::vector<unsigned char>& val, std::vector<TapTreeLeaf>& tree_out) {
    if (val.empty()) {
        throw std::ios_base::failure("Empty PSBT_OUT_TAP_TREE");
    }
    CDataStream ds(val, SER_NETWORK, PROTOCOL_VERSION);
    tree_out.clear();
    std::vector<uint8_t> stack;
    while (!ds.empty()) {
        if (tree_out.size() >= 1024) {
            throw std::ios_base::failure("TapTree exceeds maximum leaf count");
        }
        TapTreeLeaf leaf;
        ds >> leaf.depth >> leaf.leaf_version >> *(CScriptBase*)(&leaf.script);
        if (leaf.depth > 128 || (leaf.leaf_version & 1) != 0 || leaf.script.size() > MAX_SCRIPT_SIZE) {
            throw std::ios_base::failure("Invalid leaf in PSBT_OUT_TAP_TREE");
        }
        if (stack.size() == 1 && stack[0] == 0) {
            throw std::ios_base::failure("Extra leaves after complete PSBT_OUT_TAP_TREE");
        }
        uint8_t d = leaf.depth;
        while (!stack.empty() && stack.back() == d) {
            if (d == 0) {
                throw std::ios_base::failure("Invalid depth-0 sibling merge in PSBT_OUT_TAP_TREE");
            }
            stack.pop_back();
            --d;
        }
        stack.push_back(d);
        tree_out.push_back(std::move(leaf));
    }
    if (tree_out.empty() || stack.size() != 1 || stack[0] != 0) {
        throw std::ios_base::failure("Incomplete or invalid binary tree in PSBT_OUT_TAP_TREE");
    }
}

} // namespace psbt_detail

struct PSBTInput {
    CTransaction non_witness_utxo;
    bool has_non_witness_utxo{false};
    CTxOut witness_utxo;
    bool has_witness_utxo{false};
    CScript redeem_script;
    CScript witness_script;
    CScript final_script_sig;
    CScriptWitness final_script_witness;
    std::map<CKeyID, std::pair<CPubKey, KeyOriginInfo>> hd_keypaths;
    std::map<CKeyID, std::pair<CPubKey, std::vector<unsigned char>>> partial_sigs;
    std::vector<unsigned char> tap_key_sig;
    uint256 tap_internal_key;
    std::map<std::pair<CXOnlyPubKey, uint256>, std::vector<unsigned char>> m_tap_script_sigs;
    std::map<std::vector<unsigned char>, std::pair<CScript, uint8_t>> m_tap_leaf_scripts;
    std::map<CXOnlyPubKey, std::pair<std::set<uint256>, KeyOriginInfo>> m_tap_bip32_paths;
    uint256 m_tap_merkle_root;
    std::map<CPubKey, std::vector<CPubKey>> m_musig2_participants;
    std::map<MuSig2SessionKey, std::vector<unsigned char>> m_musig2_pubnonces;
    std::map<MuSig2SessionKey, std::vector<unsigned char>> m_musig2_partial_sigs;
    int sighash_type{0};
    bool has_sighash_type{false};
    std::map<std::vector<unsigned char>, std::vector<unsigned char>> unknown;

    bool HasWitnessUtxo() const { return has_witness_utxo || !witness_utxo.IsNull(); }
    bool HasSighashType() const { return has_sighash_type || sighash_type != 0; }
    bool IsNull() const;
    void FillSignatureData(SignatureData& sigdata) const;
    void FromSignatureData(const SignatureData& sigdata);
    bool Merge(const PSBTInput& input, const COutPoint* prevout = nullptr);
    bool IsSane() const;

    template <typename Stream>
    inline void Serialize(Stream& s) const {
        auto write_kv = [&](uint8_t type, const std::vector<unsigned char>& key_data, const std::vector<unsigned char>& val) {
            std::vector<unsigned char> key;
            key.push_back(type);
            key.insert(key.end(), key_data.begin(), key_data.end());
            s << key << val;
        };
        if (has_non_witness_utxo) {
            CDataStream ds(SER_NETWORK, PROTOCOL_VERSION);
            ds << non_witness_utxo;
            write_kv(PSBT_IN_NON_WITNESS_UTXO, {}, std::vector<unsigned char>(ds.begin(), ds.end()));
        }
        if (HasWitnessUtxo()) {
            CDataStream ds(SER_NETWORK, PROTOCOL_VERSION);
            ds << witness_utxo;
            write_kv(PSBT_IN_WITNESS_UTXO, {}, std::vector<unsigned char>(ds.begin(), ds.end()));
        }
        if (final_script_sig.empty() && final_script_witness.IsNull()) {
            for (const auto& kv : partial_sigs) {
                std::vector<unsigned char> pub(kv.second.first.begin(), kv.second.first.end());
                write_kv(PSBT_IN_PARTIAL_SIG, pub, kv.second.second);
            }
            if (HasSighashType()) {
                CDataStream ds(SER_NETWORK, PROTOCOL_VERSION);
                ds << static_cast<uint32_t>(sighash_type);
                write_kv(PSBT_IN_SIGHASH, {}, std::vector<unsigned char>(ds.begin(), ds.end()));
            }
            if (!redeem_script.empty()) {
                write_kv(PSBT_IN_REDEEMSCRIPT, {}, std::vector<unsigned char>(redeem_script.begin(), redeem_script.end()));
            }
            if (!witness_script.empty()) {
                write_kv(PSBT_IN_WITNESSSCRIPT, {}, std::vector<unsigned char>(witness_script.begin(), witness_script.end()));
            }
            for (const auto& kv : hd_keypaths) {
                std::vector<unsigned char> pub(kv.second.first.begin(), kv.second.first.end());
                CDataStream ds(SER_NETWORK, PROTOCOL_VERSION);
                ds.write(reinterpret_cast<const char*>(kv.second.second.fingerprint), sizeof(kv.second.second.fingerprint));
                for (uint32_t idx : kv.second.second.path) ds << idx;
                write_kv(PSBT_IN_BIP32_DERIVATION, pub, std::vector<unsigned char>(ds.begin(), ds.end()));
            }
            if (!tap_key_sig.empty()) {
                write_kv(PSBT_IN_TAP_KEY_SIG, {}, tap_key_sig);
            }
            for (const auto& kv : m_tap_script_sigs) {
                std::vector<unsigned char> key_data;
                key_data.reserve(64);
                key_data.insert(key_data.end(), kv.first.first.begin(), kv.first.first.end());
                key_data.insert(key_data.end(), kv.first.second.begin(), kv.first.second.end());
                write_kv(PSBT_IN_TAP_SCRIPT_SIG, key_data, kv.second);
            }
            for (const auto& kv : m_tap_leaf_scripts) {
                std::vector<unsigned char> val(kv.second.first.begin(), kv.second.first.end());
                val.push_back(kv.second.second);
                write_kv(PSBT_IN_TAP_LEAF_SCRIPT, kv.first, val);
            }
            for (const auto& kv : m_tap_bip32_paths) {
                std::vector<unsigned char> key_data(kv.first.begin(), kv.first.end());
                write_kv(PSBT_IN_TAP_BIP32_DERIVATION, key_data,
                         psbt_detail::SerializeTapBip32PathValue(kv.second.first, kv.second.second));
            }
            if (!tap_internal_key.IsNull()) {
                write_kv(PSBT_IN_TAP_INTERNAL_KEY, {}, std::vector<unsigned char>(tap_internal_key.begin(), tap_internal_key.end()));
            }
            if (!m_tap_merkle_root.IsNull()) {
                write_kv(PSBT_IN_TAP_MERKLE_ROOT, {}, std::vector<unsigned char>(m_tap_merkle_root.begin(), m_tap_merkle_root.end()));
            }
            for (const auto& kv : m_musig2_participants) {
                std::vector<unsigned char> key_data(kv.first.begin(), kv.first.end());
                write_kv(PSBT_IN_MUSIG2_PARTICIPANT_PUBKEYS, key_data,
                         psbt_detail::SerializeMuSig2ParticipantsValue(kv.second));
            }
            for (const auto& kv : m_musig2_pubnonces) {
                write_kv(PSBT_IN_MUSIG2_PUB_NONCE, psbt_detail::SerializeMuSig2SessionKeyData(kv.first), kv.second);
            }
            for (const auto& kv : m_musig2_partial_sigs) {
                write_kv(PSBT_IN_MUSIG2_PARTIAL_SIG, psbt_detail::SerializeMuSig2SessionKeyData(kv.first), kv.second);
            }
        } else {
            if (!final_script_sig.empty()) {
                write_kv(PSBT_IN_SCRIPTSIG, {}, std::vector<unsigned char>(final_script_sig.begin(), final_script_sig.end()));
            }
            if (!final_script_witness.IsNull()) {
                CDataStream ds(SER_NETWORK, PROTOCOL_VERSION);
                ds << final_script_witness.stack;
                write_kv(PSBT_IN_SCRIPTWITNESS, {}, std::vector<unsigned char>(ds.begin(), ds.end()));
            }
        }
        for (const auto& kv : unknown) {
            s << kv.first << kv.second;
        }
        s << PSBT_SEPARATOR;
    }

    template <typename Stream>
    inline void UnserializeWithLimits(Stream& s, size_t& totalEntries, size_t& totalUnknown) {
        std::set<std::vector<unsigned char>> key_lookup;
        std::vector<unsigned char> key;
        size_t mapEntries = 0;
        while (true) {
            s >> key;
            if (key.empty()) break;
            if (++mapEntries > MAX_PSBT_ENTRIES_PER_MAP || ++totalEntries > MAX_PSBT_TOTAL_ENTRIES) {
                throw std::ios_base::failure("PSBTInput map entry limit exceeded");
            }
            if (!key_lookup.insert(key).second) {
                throw std::ios_base::failure("Duplicate Key in PSBTInput");
            }
            std::vector<unsigned char> val;
            s >> val;
            switch (key[0]) {
                case PSBT_IN_NON_WITNESS_UTXO: {
                    if (key.size() != 1) throw std::ios_base::failure("Invalid PSBT_IN_NON_WITNESS_UTXO key");
                    CDataStream ds(val, SER_NETWORK, PROTOCOL_VERSION);
                    CMutableTransaction mtx;
                    ds >> mtx;
                    if (!ds.empty()) {
                        throw std::ios_base::failure("Trailing data in PSBT_IN_NON_WITNESS_UTXO");
                    }
                    non_witness_utxo = CTransaction(mtx);
                    has_non_witness_utxo = true;
                    break;
                }
                case PSBT_IN_WITNESS_UTXO: {
                    if (key.size() != 1) throw std::ios_base::failure("Invalid PSBT_IN_WITNESS_UTXO key");
                    CDataStream ds(val, SER_NETWORK, PROTOCOL_VERSION);
                    ds >> witness_utxo;
                    if (!ds.empty()) {
                        throw std::ios_base::failure("Trailing data in PSBT_IN_WITNESS_UTXO");
                    }
                    if (!psbt_detail::IsValidPSBTAmount(witness_utxo.nValue)) {
                        throw std::ios_base::failure("Invalid amount in PSBT_IN_WITNESS_UTXO");
                    }
                    has_witness_utxo = true;
                    break;
                }
                case PSBT_IN_PARTIAL_SIG: {
                    CPubKey pub(key.begin() + 1, key.end());
                    if (!pub.IsValid() || val.empty() || val.size() > 73) {
                        throw std::ios_base::failure("Invalid pubkey or signature in PSBT_IN_PARTIAL_SIG");
                    }
                    partial_sigs[pub.GetID()] = std::make_pair(pub, val);
                    break;
                }
                case PSBT_IN_SIGHASH: {
                    if (key.size() != 1 || val.size() != 4) throw std::ios_base::failure("Invalid PSBT_IN_SIGHASH");
                    CDataStream ds(val, SER_NETWORK, PROTOCOL_VERSION);
                    uint32_t sh = 0;
                    ds >> sh;
                    const uint32_t base = sh & ~static_cast<uint32_t>(SIGHASH_ANYONECANPAY);
                    const bool validBase = (base == SIGHASH_ALL || base == SIGHASH_NONE || base == SIGHASH_SINGLE);
                    const bool validBits = (sh == 0) || ((sh & ~(0x03U | static_cast<uint32_t>(SIGHASH_ANYONECANPAY))) == 0 && validBase);
                    if (!validBits) {
                        throw std::ios_base::failure("Invalid sighash type in PSBT_IN_SIGHASH");
                    }
                    sighash_type = static_cast<int>(sh);
                    has_sighash_type = true;
                    break;
                }
                case PSBT_IN_REDEEMSCRIPT: {
                    if (key.size() != 1 || val.size() > MAX_SCRIPT_SIZE) {
                        throw std::ios_base::failure("Invalid PSBT_IN_REDEEMSCRIPT");
                    }
                    redeem_script.assign(val.begin(), val.end());
                    break;
                }
                case PSBT_IN_WITNESSSCRIPT: {
                    if (key.size() != 1 || val.size() > MAX_SCRIPT_SIZE) {
                        throw std::ios_base::failure("Invalid PSBT_IN_WITNESSSCRIPT");
                    }
                    witness_script.assign(val.begin(), val.end());
                    break;
                }
                case PSBT_IN_BIP32_DERIVATION: {
                    CPubKey pub(key.begin() + 1, key.end());
                    if (!pub.IsValid() || val.size() < 4 || (val.size() % 4) != 0) {
                        throw std::ios_base::failure("Invalid PSBT_IN_BIP32_DERIVATION");
                    }
                    KeyOriginInfo origin;
                    CDataStream ds(val, SER_NETWORK, PROTOCOL_VERSION);
                    ds.read(reinterpret_cast<char*>(origin.fingerprint), sizeof(origin.fingerprint));
                    while (!ds.empty()) {
                        uint32_t idx = 0;
                        ds >> idx;
                        origin.path.push_back(idx);
                    }
                    hd_keypaths[pub.GetID()] = std::make_pair(pub, origin);
                    break;
                }
                case PSBT_IN_SCRIPTSIG: {
                    if (key.size() != 1 || val.size() > MAX_SCRIPT_SIZE) {
                        throw std::ios_base::failure("Invalid PSBT_IN_SCRIPTSIG");
                    }
                    final_script_sig.assign(val.begin(), val.end());
                    break;
                }
                case PSBT_IN_SCRIPTWITNESS: {
                    if (key.size() != 1) {
                        throw std::ios_base::failure("Invalid PSBT_IN_SCRIPTWITNESS");
                    }
                    CDataStream ds(val, SER_NETWORK, PROTOCOL_VERSION);
                    ds >> final_script_witness.stack;
                    if (!ds.empty()) {
                        throw std::ios_base::failure("Trailing data in PSBT_IN_SCRIPTWITNESS");
                    }
                    if (final_script_witness.stack.size() > MAX_PSBT_WITNESS_STACK_ITEMS) {
                        throw std::ios_base::failure("Witness stack exceeds maximum item count in PSBT_IN_SCRIPTWITNESS");
                    }
                    break;
                }
                case PSBT_IN_TAP_KEY_SIG: {
                    if (key.size() != 1 || (val.size() != 64 && val.size() != 65)) {
                        throw std::ios_base::failure("Invalid PSBT_IN_TAP_KEY_SIG");
                    }
                    tap_key_sig = val;
                    break;
                }
                case PSBT_IN_TAP_SCRIPT_SIG: {
                    if (key.size() != 65 || (val.size() != 64 && val.size() != 65)) {
                        throw std::ios_base::failure("Invalid PSBT_IN_TAP_SCRIPT_SIG");
                    }
                    const CXOnlyPubKey xonly(std::vector<unsigned char>(key.begin() + 1, key.begin() + 33));
                    const uint256 leaf_hash(std::vector<unsigned char>(key.begin() + 33, key.end()));
                    m_tap_script_sigs[std::make_pair(xonly, leaf_hash)] = val;
                    break;
                }
                case PSBT_IN_TAP_LEAF_SCRIPT: {
                    if (key.size() < 34 || key.size() > 1 + 33 + 32 * 128 || ((key.size() - 34) % 32) != 0 ||
                        val.empty() || (val.size() - 1) > MAX_SCRIPT_SIZE) {
                        throw std::ios_base::failure("Invalid PSBT_IN_TAP_LEAF_SCRIPT");
                    }
                    if ((key[1] & 0xfe) != val.back()) {
                        throw std::ios_base::failure("Mismatched leaf version in PSBT_IN_TAP_LEAF_SCRIPT");
                    }
                    std::vector<unsigned char> cb(key.begin() + 1, key.end());
                    CScript leaf_script(val.begin(), val.end() - 1);
                    m_tap_leaf_scripts[cb] = std::make_pair(std::move(leaf_script), val.back());
                    break;
                }
                case PSBT_IN_TAP_BIP32_DERIVATION: {
                    if (key.size() != 33) {
                        throw std::ios_base::failure("Invalid PSBT_IN_TAP_BIP32_DERIVATION key");
                    }
                    const CXOnlyPubKey xonly(std::vector<unsigned char>(key.begin() + 1, key.end()));
                    std::set<uint256> leaf_hashes;
                    KeyOriginInfo origin;
                    psbt_detail::UnserializeTapBip32PathValue(val, leaf_hashes, origin);
                    m_tap_bip32_paths[xonly] = std::make_pair(std::move(leaf_hashes), std::move(origin));
                    break;
                }
                case PSBT_IN_TAP_INTERNAL_KEY: {
                    if (key.size() != 1 || val.size() != 32) throw std::ios_base::failure("Invalid PSBT_IN_TAP_INTERNAL_KEY");
                    tap_internal_key = uint256(val);
                    break;
                }
                case PSBT_IN_TAP_MERKLE_ROOT: {
                    if (key.size() != 1 || val.size() != 32) throw std::ios_base::failure("Invalid PSBT_IN_TAP_MERKLE_ROOT");
                    m_tap_merkle_root = uint256(val);
                    break;
                }
                case PSBT_IN_MUSIG2_PARTICIPANT_PUBKEYS: {
                    if (key.size() != 34) {
                        throw std::ios_base::failure("Invalid PSBT_IN_MUSIG2_PARTICIPANT_PUBKEYS key");
                    }
                    CPubKey agg_pk(key.begin() + 1, key.end());
                    if (!agg_pk.IsCompressed() || !agg_pk.IsValid()) {
                        throw std::ios_base::failure("Invalid aggregate pubkey in PSBT_IN_MUSIG2_PARTICIPANT_PUBKEYS");
                    }
                    std::vector<CPubKey> participants;
                    psbt_detail::UnserializeMuSig2ParticipantsValue(val, participants);
                    m_musig2_participants[agg_pk] = std::move(participants);
                    break;
                }
                case PSBT_IN_MUSIG2_PUB_NONCE: {
                    if (val.size() != 66) {
                        throw std::ios_base::failure("Invalid PSBT_IN_MUSIG2_PUB_NONCE value size");
                    }
                    MuSig2SessionKey sk = psbt_detail::UnserializeMuSig2SessionKeyData(key);
                    m_musig2_pubnonces[sk] = val;
                    break;
                }
                case PSBT_IN_MUSIG2_PARTIAL_SIG: {
                    if (val.size() != 32) {
                        throw std::ios_base::failure("Invalid PSBT_IN_MUSIG2_PARTIAL_SIG value size");
                    }
                    MuSig2SessionKey sk = psbt_detail::UnserializeMuSig2SessionKeyData(key);
                    m_musig2_partial_sigs[sk] = val;
                    break;
                }
                default:
                    if (++totalUnknown > MAX_PSBT_UNKNOWN_ENTRIES) {
                        throw std::ios_base::failure("Exceeded maximum unknown PSBT entries");
                    }
                    unknown[key] = val;
                    break;
            }
        }
    }

    template <typename Stream>
    inline void Unserialize(Stream& s) {
        size_t totalEntries = 0;
        size_t totalUnknown = 0;
        UnserializeWithLimits(s, totalEntries, totalUnknown);
    }
};

struct PSBTOutput {
    CScript redeem_script;
    CScript witness_script;
    std::map<CKeyID, std::pair<CPubKey, KeyOriginInfo>> hd_keypaths;
    uint256 tap_internal_key;
    std::vector<TapTreeLeaf> m_tap_tree;
    std::map<CXOnlyPubKey, std::pair<std::set<uint256>, KeyOriginInfo>> m_tap_bip32_paths;
    std::map<CPubKey, std::vector<CPubKey>> m_musig2_participants;
    std::map<std::vector<unsigned char>, std::vector<unsigned char>> unknown;

    bool IsNull() const;
    bool Merge(const PSBTOutput& output);

    template <typename Stream>
    inline void Serialize(Stream& s) const {
        auto write_kv = [&](uint8_t type, const std::vector<unsigned char>& key_data, const std::vector<unsigned char>& val) {
            std::vector<unsigned char> key;
            key.push_back(type);
            key.insert(key.end(), key_data.begin(), key_data.end());
            s << key << val;
        };
        if (!redeem_script.empty()) {
            write_kv(PSBT_OUT_REDEEMSCRIPT, {}, std::vector<unsigned char>(redeem_script.begin(), redeem_script.end()));
        }
        if (!witness_script.empty()) {
            write_kv(PSBT_OUT_WITNESSSCRIPT, {}, std::vector<unsigned char>(witness_script.begin(), witness_script.end()));
        }
        for (const auto& kv : hd_keypaths) {
            std::vector<unsigned char> pub(kv.second.first.begin(), kv.second.first.end());
            CDataStream ds(SER_NETWORK, PROTOCOL_VERSION);
            ds.write(reinterpret_cast<const char*>(kv.second.second.fingerprint), sizeof(kv.second.second.fingerprint));
            for (uint32_t idx : kv.second.second.path) ds << idx;
            write_kv(PSBT_OUT_BIP32_DERIVATION, pub, std::vector<unsigned char>(ds.begin(), ds.end()));
        }
        if (!tap_internal_key.IsNull()) {
            write_kv(PSBT_OUT_TAP_INTERNAL_KEY, {}, std::vector<unsigned char>(tap_internal_key.begin(), tap_internal_key.end()));
        }
        if (!m_tap_tree.empty()) {
            write_kv(PSBT_OUT_TAP_TREE, {}, psbt_detail::SerializeTapTreeValue(m_tap_tree));
        }
        for (const auto& kv : m_tap_bip32_paths) {
            std::vector<unsigned char> key_data(kv.first.begin(), kv.first.end());
            write_kv(PSBT_OUT_TAP_BIP32_DERIVATION, key_data,
                     psbt_detail::SerializeTapBip32PathValue(kv.second.first, kv.second.second));
        }
        for (const auto& kv : m_musig2_participants) {
            std::vector<unsigned char> key_data(kv.first.begin(), kv.first.end());
            write_kv(PSBT_OUT_MUSIG2_PARTICIPANT_PUBKEYS, key_data,
                     psbt_detail::SerializeMuSig2ParticipantsValue(kv.second));
        }
        for (const auto& kv : unknown) {
            s << kv.first << kv.second;
        }
        s << PSBT_SEPARATOR;
    }

    template <typename Stream>
    inline void UnserializeWithLimits(Stream& s, size_t& totalEntries, size_t& totalUnknown) {
        std::set<std::vector<unsigned char>> key_lookup;
        std::vector<unsigned char> key;
        size_t mapEntries = 0;
        while (true) {
            s >> key;
            if (key.empty()) break;
            if (++mapEntries > MAX_PSBT_ENTRIES_PER_MAP || ++totalEntries > MAX_PSBT_TOTAL_ENTRIES) {
                throw std::ios_base::failure("PSBTOutput map entry limit exceeded");
            }
            if (!key_lookup.insert(key).second) {
                throw std::ios_base::failure("Duplicate Key in PSBTOutput");
            }
            std::vector<unsigned char> val;
            s >> val;
            switch (key[0]) {
                case PSBT_OUT_REDEEMSCRIPT: {
                    if (key.size() != 1 || val.size() > MAX_SCRIPT_SIZE) throw std::ios_base::failure("Invalid PSBT_OUT_REDEEMSCRIPT key");
                    redeem_script.assign(val.begin(), val.end());
                    break;
                }
                case PSBT_OUT_WITNESSSCRIPT: {
                    if (key.size() != 1 || val.size() > MAX_SCRIPT_SIZE) throw std::ios_base::failure("Invalid PSBT_OUT_WITNESSSCRIPT key");
                    witness_script.assign(val.begin(), val.end());
                    break;
                }
                case PSBT_OUT_BIP32_DERIVATION: {
                    CPubKey pub(key.begin() + 1, key.end());
                    if (!pub.IsValid() || val.size() < 4 || (val.size() % 4) != 0) {
                        throw std::ios_base::failure("Invalid PSBT_OUT_BIP32_DERIVATION");
                    }
                    KeyOriginInfo origin;
                    CDataStream ds(val, SER_NETWORK, PROTOCOL_VERSION);
                    ds.read(reinterpret_cast<char*>(origin.fingerprint), sizeof(origin.fingerprint));
                    while (!ds.empty()) {
                        uint32_t idx = 0;
                        ds >> idx;
                        origin.path.push_back(idx);
                    }
                    hd_keypaths[pub.GetID()] = std::make_pair(pub, origin);
                    break;
                }
                case PSBT_OUT_TAP_INTERNAL_KEY: {
                    if (key.size() != 1 || val.size() != 32) throw std::ios_base::failure("Invalid PSBT_OUT_TAP_INTERNAL_KEY");
                    tap_internal_key = uint256(val);
                    break;
                }
                case PSBT_OUT_TAP_TREE: {
                    if (key.size() != 1) throw std::ios_base::failure("Invalid PSBT_OUT_TAP_TREE key");
                    psbt_detail::UnserializeTapTreeValue(val, m_tap_tree);
                    break;
                }
                case PSBT_OUT_TAP_BIP32_DERIVATION: {
                    if (key.size() != 33) {
                        throw std::ios_base::failure("Invalid PSBT_OUT_TAP_BIP32_DERIVATION key");
                    }
                    const CXOnlyPubKey xonly(std::vector<unsigned char>(key.begin() + 1, key.end()));
                    std::set<uint256> leaf_hashes;
                    KeyOriginInfo origin;
                    psbt_detail::UnserializeTapBip32PathValue(val, leaf_hashes, origin);
                    m_tap_bip32_paths[xonly] = std::make_pair(std::move(leaf_hashes), std::move(origin));
                    break;
                }
                case PSBT_OUT_MUSIG2_PARTICIPANT_PUBKEYS: {
                    if (key.size() != 34) {
                        throw std::ios_base::failure("Invalid PSBT_OUT_MUSIG2_PARTICIPANT_PUBKEYS key");
                    }
                    CPubKey agg_pk(key.begin() + 1, key.end());
                    if (!agg_pk.IsCompressed() || !agg_pk.IsValid()) {
                        throw std::ios_base::failure("Invalid aggregate pubkey in PSBT_OUT_MUSIG2_PARTICIPANT_PUBKEYS");
                    }
                    std::vector<CPubKey> participants;
                    psbt_detail::UnserializeMuSig2ParticipantsValue(val, participants);
                    m_musig2_participants[agg_pk] = std::move(participants);
                    break;
                }
                default:
                    if (++totalUnknown > MAX_PSBT_UNKNOWN_ENTRIES) {
                        throw std::ios_base::failure("Exceeded maximum unknown PSBT entries");
                    }
                    unknown[key] = val;
                    break;
            }
        }
    }

    template <typename Stream>
    inline void Unserialize(Stream& s) {
        size_t totalEntries = 0;
        size_t totalUnknown = 0;
        UnserializeWithLimits(s, totalEntries, totalUnknown);
    }
};

struct PartiallySignedTransaction {
    CMutableTransaction tx;
    bool has_tx{false};
    uint32_t m_version{0};
    std::vector<PSBTInput> inputs;
    std::vector<PSBTOutput> outputs;
    std::map<std::vector<unsigned char>, std::vector<unsigned char>> unknown;

    PartiallySignedTransaction() = default;
    explicit PartiallySignedTransaction(const CMutableTransaction& tx_in);

    bool IsNull() const { return !has_tx && inputs.empty() && outputs.empty() && unknown.empty(); }
    bool Merge(const PartiallySignedTransaction& psbt);
    bool IsSane() const;
    bool GetInputUTXO(CTxOut& utxo, int input_index) const;

    template <typename Stream>
    inline void Serialize(Stream& s) const {
        s.write(reinterpret_cast<const char*>(PSBT_MAGIC_BYTES), sizeof(PSBT_MAGIC_BYTES));
        if (has_tx) {
            std::vector<unsigned char> key{PSBT_GLOBAL_UNSIGNED_TX};
            CDataStream ds(SER_NETWORK, PROTOCOL_VERSION | SERIALIZE_TRANSACTION_NO_WITNESS);
            ds << tx;
            s << key << std::vector<unsigned char>(ds.begin(), ds.end());
        }
        if (m_version > 0) {
            std::vector<unsigned char> key{PSBT_GLOBAL_VERSION};
            CDataStream ds(SER_NETWORK, PROTOCOL_VERSION);
            ds << m_version;
            s << key << std::vector<unsigned char>(ds.begin(), ds.end());
        }
        for (const auto& kv : unknown) {
            s << kv.first << kv.second;
        }
        s << PSBT_SEPARATOR;

        for (const PSBTInput& input : inputs) s << input;
        for (const PSBTOutput& output : outputs) s << output;
    }

    template <typename Stream>
    inline void Unserialize(Stream& s) {
        uint8_t magic[sizeof(PSBT_MAGIC_BYTES)];
        s.read(reinterpret_cast<char*>(magic), sizeof(magic));
        if (std::memcmp(magic, PSBT_MAGIC_BYTES, sizeof(magic)) != 0) {
            throw std::ios_base::failure("Invalid PSBT magic bytes");
        }

        std::set<std::vector<unsigned char>> key_lookup;
        std::vector<unsigned char> key;
        size_t globalEntries = 0;
        size_t totalEntries = 0;
        size_t totalUnknown = 0;
        while (true) {
            s >> key;
            if (key.empty()) break;
            if (++globalEntries > MAX_PSBT_ENTRIES_PER_MAP || ++totalEntries > MAX_PSBT_TOTAL_ENTRIES) {
                throw std::ios_base::failure("PSBT global map entry limit exceeded");
            }
            if (!key_lookup.insert(key).second) {
                throw std::ios_base::failure("Duplicate Key in PSBT global map");
            }
            std::vector<unsigned char> val;
            s >> val;
            switch (key[0]) {
                case PSBT_GLOBAL_UNSIGNED_TX: {
                    if (key.size() != 1) throw std::ios_base::failure("Invalid PSBT_GLOBAL_UNSIGNED_TX key");
                    CDataStream ds(val, SER_NETWORK, PROTOCOL_VERSION | SERIALIZE_TRANSACTION_NO_WITNESS);
                    ds >> tx;
                    if (!ds.empty()) {
                        throw std::ios_base::failure("Trailing data in PSBT_GLOBAL_UNSIGNED_TX");
                    }
                    has_tx = true;
                    for (const CTxIn& txin : tx.vin) {
                        if (!txin.scriptSig.empty() || !txin.scriptWitness.IsNull()) {
                            throw std::ios_base::failure("Unsigned tx has non-empty scriptSig or witness");
                        }
                    }
                    break;
                }
                case PSBT_GLOBAL_VERSION: {
                    if (key.size() != 1 || val.size() != 4) throw std::ios_base::failure("Invalid PSBT_GLOBAL_VERSION");
                    CDataStream ds(val, SER_NETWORK, PROTOCOL_VERSION);
                    ds >> m_version;
                    if (m_version > PSBT_HIGHEST_VERSION) {
                        throw std::ios_base::failure("Unsupported PSBT version");
                    }
                    break;
                }
                default:
                    if (++totalUnknown > MAX_PSBT_UNKNOWN_ENTRIES) {
                        throw std::ios_base::failure("Exceeded maximum unknown PSBT entries");
                    }
                    unknown[key] = val;
                    break;
            }
        }
        if (!has_tx) {
            throw std::ios_base::failure("PSBT missing global unsigned transaction");
        }
        if (tx.vin.size() > 4096 || tx.vout.size() > 4096) {
            throw std::ios_base::failure("PSBT input/output count exceeds maximum (4096)");
        }

        inputs.resize(tx.vin.size());
        for (size_t i = 0; i < tx.vin.size(); ++i) inputs[i].UnserializeWithLimits(s, totalEntries, totalUnknown);
        outputs.resize(tx.vout.size());
        for (size_t i = 0; i < tx.vout.size(); ++i) outputs[i].UnserializeWithLimits(s, totalEntries, totalUnknown);
    }
};

bool DecodeBase64PSBT(PartiallySignedTransaction& psbt, const std::string& base64_tx, std::string& error);
std::string EncodeBase64PSBT(const PartiallySignedTransaction& psbt);

bool FinalizePSBTInput(const PartiallySignedTransaction& psbt, size_t index, SignatureData& sigdata);
bool FinalizePSBT(PartiallySignedTransaction& psbt);
bool FinalizeAndExtractPSBT(PartiallySignedTransaction& psbt, CMutableTransaction& result);
bool AggregatePSBTMuSig2KeyPath(const PartiallySignedTransaction& psbt, size_t index, std::vector<unsigned char>& sigOut);
bool SignPSBTInput(const CKeyStore& keystore, PartiallySignedTransaction& psbt, size_t index, int sighash = SIGHASH_ALL, SignatureData* out_sigdata = nullptr);

#endif // BITCOIN_PSBT_H
