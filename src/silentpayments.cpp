// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "silentpayments.h"

#include "bech32.h"
#include "crypto/common.h"
#include "crypto/sha256.h"
#include "hash.h"
#include "random.h"
#include "support/cleanse.h"
#include "utilstrencodings.h"

#include <secp256k1.h>
#include <secp256k1_extrakeys.h>

#include <algorithm>
#include <cassert>
#include <cstring>
#include <vector>

namespace silentpayments {
namespace {

// BIP-341 provably unspendable NUMS internal key H:
// 0x50929b74c1a04954b78b4b6035e97a5e078a5a0f28ec96d547bfee9ace803ac0
constexpr unsigned char TAPROOT_NUMS_H[32] = {
    0x50, 0x92, 0x9b, 0x74, 0xc1, 0xa0, 0x49, 0x54,
    0xb7, 0x8b, 0x4b, 0x60, 0x35, 0xe9, 0x7a, 0x5e,
    0x07, 0x8a, 0x5a, 0x0f, 0x28, 0xec, 0x96, 0xd5,
    0x47, 0xbf, 0xee, 0x9a, 0xce, 0x80, 0x3a, 0xc0
};

secp256k1_context* GetSilentPaymentsContext()
{
    static secp256k1_context* ctx = []() {
        secp256k1_context* c = secp256k1_context_create(SECP256K1_CONTEXT_SIGN | SECP256K1_CONTEXT_VERIFY);
        assert(c != nullptr);
        unsigned char seed32[32];
        GetStrongRandBytes(seed32, sizeof(seed32));
        const int randomized = secp256k1_context_randomize(c, seed32);
        assert(randomized == 1);
        (void)randomized;
        memory_cleanse(seed32, sizeof(seed32));
        return c;
    }();
    return ctx;
}

void TaggedHash(const char* tag, const unsigned char* data, size_t len, unsigned char out32[32])
{
    unsigned char tagHash[32];
    CSHA256()
        .Write(reinterpret_cast<const unsigned char*>(tag), std::strlen(tag))
        .Finalize(tagHash);

    CSHA256()
        .Write(tagHash, 32)
        .Write(tagHash, 32)
        .Write(data, len)
        .Finalize(out32);
}

bool ParseCompressedSecpPubKey(const secp256k1_context* ctx, const CPubKey& pk, secp256k1_pubkey& out)
{
    if (!pk.IsCompressed() || !pk.IsValid()) {
        return false;
    }
    return secp256k1_ec_pubkey_parse(ctx, &out, pk.begin(), pk.size()) == 1;
}

bool ParseCompressedBytes(const secp256k1_context* ctx, const unsigned char* bytes33, secp256k1_pubkey& out)
{
    if (bytes33[0] != 0x02 && bytes33[0] != 0x03) {
        return false;
    }
    return secp256k1_ec_pubkey_parse(ctx, &out, bytes33, 33) == 1;
}

CPubKey SerializeCompressed(const secp256k1_context* ctx, const secp256k1_pubkey& pk)
{
    unsigned char buf[33];
    size_t outLen = 33;
    if (secp256k1_ec_pubkey_serialize(ctx, buf, &outLen, &pk, SECP256K1_EC_COMPRESSED) != 1 || outLen != 33) {
        return CPubKey();
    }
    return CPubKey(buf, buf + 33);
}

bool PubKeyToXOnly(const secp256k1_context* ctx, const secp256k1_pubkey& pk, CXOnlyPubKey& xonlyOut)
{
    secp256k1_xonly_pubkey xpub;
    if (secp256k1_xonly_pubkey_from_pubkey(ctx, &xpub, nullptr, &pk) != 1) {
        return false;
    }
    unsigned char buf[32];
    if (secp256k1_xonly_pubkey_serialize(ctx, buf, &xpub) != 1) {
        return false;
    }
    xonlyOut = CXOnlyPubKey(buf, 32);
    return true;
}

bool ExtractSinglePush(const CScript& script, std::vector<unsigned char>& pushOut)
{
    CScript::const_iterator pc = script.begin();
    opcodetype opcode;
    if (!script.GetOp(pc, opcode, pushOut)) {
        return false;
    }
    if (pc != script.end() || opcode == OP_0 || opcode > OP_PUSHDATA4) {
        return false;
    }
    return !pushOut.empty();
}

bool IsP2PKHScript(const CScript& spk, uint160& hashOut)
{
    if (spk.size() == 25 && spk[0] == OP_DUP && spk[1] == OP_HASH160 &&
        spk[2] == 20 && spk[23] == OP_EQUALVERIFY && spk[24] == OP_CHECKSIG) {
        std::memcpy(hashOut.begin(), &spk[3], 20);
        return true;
    }
    return false;
}

bool IsP2TRScript(const CScript& spk, CXOnlyPubKey& xonlyOut)
{
    if (spk.size() == 34 && spk[0] == OP_1 && spk[1] == 32) {
        xonlyOut = CXOnlyPubKey(&spk[2], 32);
        return true;
    }
    return false;
}

struct PendingP2TROutput
{
    uint32_t voutIndex{0};
    CXOnlyPubKey xonly;
    CAmount amount{0};
};

bool DeriveSpendKey(const secp256k1_context* ctx,
                    const CKey& spendKey,
                    const unsigned char tweak32[32],
                    const std::array<unsigned char, 32>* labelTweakOpt,
                    const CXOnlyPubKey& expectedXOnly,
                    CKey& derivedOut)
{
    if (!spendKey.IsValid()) {
        return false;
    }
    unsigned char scalar[32];
    std::memcpy(scalar, spendKey.begin(), 32);
    bool ok = (secp256k1_ec_seckey_tweak_add(ctx, scalar, tweak32) == 1);
    if (ok && labelTweakOpt != nullptr) {
        ok = (secp256k1_ec_seckey_tweak_add(ctx, scalar, labelTweakOpt->data()) == 1);
    }
    if (ok && secp256k1_ec_seckey_verify(ctx, scalar) != 1) {
        ok = false;
    }
    if (ok) {
        derivedOut.Set(scalar, scalar + 32, true);
        if (!derivedOut.IsValid()) {
            ok = false;
        } else {
            const CPubKey derivedPub = derivedOut.GetPubKey();
            if (!derivedPub.IsCompressed() || CXOnlyPubKey(derivedPub.begin() + 1, 32) != expectedXOnly) {
                ok = false;
            }
        }
    }
    memory_cleanse(scalar, sizeof(scalar));
    return ok;
}

} // namespace

std::string EncodeSilentPaymentAddress(const SilentPaymentAddress& addr, const std::string& hrp)
{
    if (!addr.IsValid() || hrp.empty()) {
        return "";
    }
    for (unsigned char ch : hrp) {
        if (ch < 'a' || ch > 'z') {
            if (ch < '0' || ch > '9') {
                if (ch != '-') {
                    return "";
                }
            }
        }
    }

    unsigned char payload[66];
    std::memcpy(payload, addr.scanPubKey.begin(), 33);
    std::memcpy(payload + 33, addr.spendPubKey.begin(), 33);

    std::vector<uint8_t> data;
    data.reserve(1 + 106);
    data.push_back(addr.version);
    ConvertBits<8, 5, true>([&](uint8_t val) { data.push_back(val); }, payload, payload + sizeof(payload));

    return bech32::Encode(hrp, data, bech32::Encoding::BECH32M);
}

bool DecodeSilentPaymentAddress(const std::string& encoded,
                                const std::string& expectedHrp,
                                SilentPaymentAddress& addrOut,
                                std::string& errOut,
                                std::string* matchedHrpOut)
{
    errOut.clear();
    const bech32::DecodeResult dec = bech32::Decode(encoded);
    if (dec.encoding != bech32::Encoding::BECH32M) {
        errOut = "Silent payment address must use valid Bech32m encoding";
        return false;
    }
    if (!expectedHrp.empty() && dec.hrp != expectedHrp) {
        errOut = "Silent payment address network prefix mismatch (expected '" + expectedHrp + "', got '" + dec.hrp + "')";
        return false;
    }
    if (dec.data.empty()) {
        errOut = "Missing silent payment version byte";
        return false;
    }
    const uint8_t version = dec.data[0];
    if (version > 16) {
        errOut = "Invalid silent payment version";
        return false;
    }
    if (version != SILENT_PAYMENT_ADDRESS_VERSION) {
        errOut = "Unsupported silent payment address version";
        return false;
    }

    std::vector<unsigned char> payload;
    payload.reserve((dec.data.size() - 1) * 5 / 8 + 1);
    if (!ConvertBits<5, 8, false>([&](unsigned char b) { payload.push_back(b); }, dec.data.begin() + 1, dec.data.end())) {
        errOut = "Invalid Bech32m padding in silent payment address";
        return false;
    }
    if (payload.size() != 66) {
        errOut = "Invalid silent payment payload size (expected 66 bytes)";
        return false;
    }

    const secp256k1_context* ctx = GetSilentPaymentsContext();
    secp256k1_pubkey parsedScan, parsedSpend;
    if (!ParseCompressedBytes(ctx, payload.data(), parsedScan)) {
        errOut = "Invalid scan public key in silent payment address";
        return false;
    }
    if (!ParseCompressedBytes(ctx, payload.data() + 33, parsedSpend)) {
        errOut = "Invalid spend public key in silent payment address";
        return false;
    }

    addrOut.version = version;
    addrOut.scanPubKey = CPubKey(payload.data(), payload.data() + 33);
    addrOut.spendPubKey = CPubKey(payload.data() + 33, payload.data() + 66);
    if (!addrOut.IsValid()) {
        errOut = "Silent payment public keys failed full validation";
        return false;
    }
    if (matchedHrpOut != nullptr) {
        *matchedHrpOut = dec.hrp;
    }
    return true;
}

bool ComputeSilentPaymentLabel(const CKey& scanKey,
                               const CPubKey& spendPubKey,
                               uint32_t labelIndex,
                               CPubKey& labelPubOut,
                               std::array<unsigned char, 32>& labelTweakOut,
                               CPubKey& labeledSpendPubOut)
{
    if (!scanKey.IsValid() || !spendPubKey.IsCompressed() || !spendPubKey.IsValid()) {
        return false;
    }
    unsigned char buf[36];
    std::memcpy(buf, scanKey.begin(), 32);
    WriteBE32(buf + 32, labelIndex);
    TaggedHash("BIP0352/Label", buf, sizeof(buf), labelTweakOut.data());
    memory_cleanse(buf, sizeof(buf));

    const secp256k1_context* ctx = GetSilentPaymentsContext();
    if (secp256k1_ec_seckey_verify(ctx, labelTweakOut.data()) != 1) {
        memory_cleanse(labelTweakOut.data(), labelTweakOut.size());
        return false;
    }

    secp256k1_pubkey labelPt, spendPt, combinedPt;
    if (secp256k1_ec_pubkey_create(ctx, &labelPt, labelTweakOut.data()) != 1 ||
        !ParseCompressedSecpPubKey(ctx, spendPubKey, spendPt)) {
        memory_cleanse(labelTweakOut.data(), labelTweakOut.size());
        return false;
    }

    const secp256k1_pubkey* pts[2] = {&spendPt, &labelPt};
    if (secp256k1_ec_pubkey_combine(ctx, &combinedPt, pts, 2) != 1) {
        memory_cleanse(labelTweakOut.data(), labelTweakOut.size());
        return false;
    }

    labelPubOut = SerializeCompressed(ctx, labelPt);
    labeledSpendPubOut = SerializeCompressed(ctx, combinedPt);
    return labelPubOut.IsCompressed() && labeledSpendPubOut.IsCompressed();
}

bool PrepareSilentPaymentTaprootInputKey(const CKey& key,
                                         bool untweakedOutputKey,
                                         const uint256* merkleRootOpt,
                                         const CXOnlyPubKey& expectedOutputXOnly,
                                         std::array<unsigned char, 32>& privKeyOut)
{
    if (!key.IsValid() || expectedOutputXOnly.size() != 32) {
        return false;
    }

    const secp256k1_context* ctx = GetSilentPaymentsContext();
    std::array<unsigned char, 32> scalar{};
    std::memcpy(scalar.data(), key.begin(), 32);

    if (!untweakedOutputKey) {
        secp256k1_pubkey internalPt;
        if (secp256k1_ec_pubkey_create(ctx, &internalPt, scalar.data()) != 1) {
            memory_cleanse(scalar.data(), scalar.size());
            return false;
        }
        unsigned char compressed[33];
        size_t len = 33;
        secp256k1_ec_pubkey_serialize(ctx, compressed, &len, &internalPt, SECP256K1_EC_COMPRESSED);
        if (compressed[0] == 0x03) {
            if (secp256k1_ec_seckey_negate(ctx, scalar.data()) != 1) {
                memory_cleanse(scalar.data(), scalar.size());
                return false;
            }
        }

        unsigned char tweakInput[64];
        std::memcpy(tweakInput, compressed + 1, 32);
        size_t tweakInputLen = 32;
        if (merkleRootOpt != nullptr) {
            std::memcpy(tweakInput + 32, merkleRootOpt->begin(), 32);
            tweakInputLen = 64;
        }
        unsigned char tapTweak[32];
        TaggedHash("TapTweak", tweakInput, tweakInputLen, tapTweak);
        if (secp256k1_ec_seckey_tweak_add(ctx, scalar.data(), tapTweak) != 1) {
            memory_cleanse(tapTweak, sizeof(tapTweak));
            memory_cleanse(scalar.data(), scalar.size());
            return false;
        }
        memory_cleanse(tapTweak, sizeof(tapTweak));
    }

    secp256k1_pubkey finalPt;
    if (secp256k1_ec_pubkey_create(ctx, &finalPt, scalar.data()) != 1) {
        memory_cleanse(scalar.data(), scalar.size());
        return false;
    }
    unsigned char finalCompressed[33];
    size_t finalLen = 33;
    secp256k1_ec_pubkey_serialize(ctx, finalCompressed, &finalLen, &finalPt, SECP256K1_EC_COMPRESSED);
    if (std::memcmp(finalCompressed + 1, expectedOutputXOnly.begin(), 32) != 0) {
        memory_cleanse(scalar.data(), scalar.size());
        return false;
    }
    if (finalCompressed[0] == 0x03) {
        if (secp256k1_ec_seckey_negate(ctx, scalar.data()) != 1) {
            memory_cleanse(scalar.data(), scalar.size());
            return false;
        }
    }

    privKeyOut = scalar;
    memory_cleanse(scalar.data(), scalar.size());
    return true;
}

bool ComputeLowestOutpointBytes(const std::vector<CTxIn>& vin, std::array<unsigned char, 36>& out)
{
    if (vin.empty()) {
        return false;
    }
    bool first = true;
    std::array<unsigned char, 36> best{};
    for (const CTxIn& txin : vin) {
        std::array<unsigned char, 36> cur{};
        std::memcpy(cur.data(), txin.prevout.hash.begin(), 32);
        WriteLE32(cur.data() + 32, txin.prevout.n);
        if (first || std::memcmp(cur.data(), best.data(), 36) < 0) {
            best = cur;
            first = false;
        }
    }
    out = best;
    return true;
}

uint256 ComputeSilentPaymentInputHash(const std::array<unsigned char, 36>& lowestOutpoint,
                                      const CPubKey& sumPubKey)
{
    uint256 out;
    if (!sumPubKey.IsCompressed()) {
        return out;
    }
    unsigned char buf[69];
    std::memcpy(buf, lowestOutpoint.data(), 36);
    std::memcpy(buf + 36, sumPubKey.begin(), 33);
    TaggedHash("BIP0352/Inputs", buf, sizeof(buf), out.begin());
    return out;
}

bool CreateSilentPaymentOutputs(const std::vector<CTxIn>& txVin,
                                const std::vector<std::array<unsigned char, 32>>& inputPrivKeys,
                                const std::vector<SilentPaymentRecipient>& recipients,
                                std::vector<SilentPaymentDerivedOutput>& outputsOut,
                                std::string& errOut)
{
    errOut.clear();
    outputsOut.clear();

    if (txVin.empty() || inputPrivKeys.empty() || recipients.empty()) {
        errOut = "Silent payment derivation requires non-empty inputs and recipients";
        return false;
    }

    const secp256k1_context* ctx = GetSilentPaymentsContext();
    std::array<unsigned char, 32> aSum = inputPrivKeys[0];
    if (secp256k1_ec_seckey_verify(ctx, aSum.data()) != 1) {
        memory_cleanse(aSum.data(), aSum.size());
        errOut = "Invalid sender input private key";
        return false;
    }
    for (size_t i = 1; i < inputPrivKeys.size(); ++i) {
        if (secp256k1_ec_seckey_verify(ctx, inputPrivKeys[i].data()) != 1 ||
            secp256k1_ec_seckey_tweak_add(ctx, aSum.data(), inputPrivKeys[i].data()) != 1 ||
            secp256k1_ec_seckey_verify(ctx, aSum.data()) != 1) {
            memory_cleanse(aSum.data(), aSum.size());
            errOut = "Input private keys sum to zero or invalid scalar";
            return false;
        }
    }

    secp256k1_pubkey sumPt;
    if (secp256k1_ec_pubkey_create(ctx, &sumPt, aSum.data()) != 1) {
        memory_cleanse(aSum.data(), aSum.size());
        errOut = "Failed to derive sum public key A_sum";
        return false;
    }
    const CPubKey sumPubKey = SerializeCompressed(ctx, sumPt);
    if (!sumPubKey.IsCompressed()) {
        memory_cleanse(aSum.data(), aSum.size());
        errOut = "Failed to serialize sum public key";
        return false;
    }

    std::array<unsigned char, 36> lowestOutpoint{};
    if (!ComputeLowestOutpointBytes(txVin, lowestOutpoint)) {
        memory_cleanse(aSum.data(), aSum.size());
        errOut = "Failed to compute lowest outpoint";
        return false;
    }
    const uint256 inputHash = ComputeSilentPaymentInputHash(lowestOutpoint, sumPubKey);

    std::array<unsigned char, 32> ecdhScalar = aSum;
    memory_cleanse(aSum.data(), aSum.size());
    if (secp256k1_ec_seckey_tweak_mul(ctx, ecdhScalar.data(), inputHash.begin()) != 1 ||
        secp256k1_ec_seckey_verify(ctx, ecdhScalar.data()) != 1) {
        memory_cleanse(ecdhScalar.data(), ecdhScalar.size());
        errOut = "Failed to compute ECDH scalar";
        return false;
    }

    // Group recipient indices by scanPubKey so k increments per distinct scan key.
    std::map<CPubKey, std::vector<size_t>> grouped;
    for (size_t idx = 0; idx < recipients.size(); ++idx) {
        if (!recipients[idx].address.IsValid()) {
            memory_cleanse(ecdhScalar.data(), ecdhScalar.size());
            errOut = "Recipient contains invalid Silent Payment address";
            return false;
        }
        grouped[recipients[idx].address.scanPubKey].push_back(idx);
    }

    outputsOut.resize(recipients.size());
    for (const auto& kv : grouped) {
        secp256k1_pubkey scanPt;
        if (!ParseCompressedSecpPubKey(ctx, kv.first, scanPt) ||
            secp256k1_ec_pubkey_tweak_mul(ctx, &scanPt, ecdhScalar.data()) != 1) {
            memory_cleanse(ecdhScalar.data(), ecdhScalar.size());
            outputsOut.clear();
            errOut = "Failed to compute shared secret point";
            return false;
        }
        const CPubKey sharedSecretPt = SerializeCompressed(ctx, scanPt);
        if (!sharedSecretPt.IsCompressed()) {
            memory_cleanse(ecdhScalar.data(), ecdhScalar.size());
            outputsOut.clear();
            errOut = "Failed to serialize shared secret point";
            return false;
        }

        unsigned char ssBuf[37];
        std::memcpy(ssBuf, sharedSecretPt.begin(), 33);

        uint32_t k = 0;
        for (size_t origIdx : kv.second) {
            WriteBE32(ssBuf + 33, k);
            unsigned char tk[32];
            TaggedHash("BIP0352/SharedSecret", ssBuf, sizeof(ssBuf), tk);

            secp256k1_pubkey outPt;
            if (!ParseCompressedSecpPubKey(ctx, recipients[origIdx].address.spendPubKey, outPt) ||
                secp256k1_ec_seckey_verify(ctx, tk) != 1 ||
                secp256k1_ec_pubkey_tweak_add(ctx, &outPt, tk) != 1) {
                memory_cleanse(tk, sizeof(tk));
                memory_cleanse(ssBuf, sizeof(ssBuf));
                memory_cleanse(ecdhScalar.data(), ecdhScalar.size());
                outputsOut.clear();
                errOut = "Failed to tweak recipient spend public key";
                return false;
            }
            memory_cleanse(tk, sizeof(tk));

            CXOnlyPubKey outXOnly;
            if (!PubKeyToXOnly(ctx, outPt, outXOnly)) {
                memory_cleanse(ssBuf, sizeof(ssBuf));
                memory_cleanse(ecdhScalar.data(), ecdhScalar.size());
                outputsOut.clear();
                errOut = "Failed to serialize derived x-only output key";
                return false;
            }

            SilentPaymentDerivedOutput outEntry;
            outEntry.outputXOnly = outXOnly;
            outEntry.amount = recipients[origIdx].amount;
            outEntry.k = k;
            outEntry.scriptPubKey = CScript() << OP_1 << std::vector<unsigned char>(outXOnly.begin(), outXOnly.end());
            outputsOut[origIdx] = std::move(outEntry);
            ++k;
        }
        memory_cleanse(ssBuf, sizeof(ssBuf));
    }

    memory_cleanse(ecdhScalar.data(), ecdhScalar.size());
    return true;
}

bool ExtractEligibleInputPubKeySum(const CTransaction& tx,
                                   const std::vector<CTxOut>& prevouts,
                                   CPubKey& sumPubKeyOut)
{
    if (tx.vin.empty() || prevouts.size() != tx.vin.size()) {
        return false;
    }

    const secp256k1_context* ctx = GetSilentPaymentsContext();
    std::vector<secp256k1_pubkey> parsedPubKeys;
    parsedPubKeys.reserve(tx.vin.size());

    for (size_t i = 0; i < tx.vin.size(); ++i) {
        const CTxIn& txin = tx.vin[i];
        const CScript& spk = prevouts[i].scriptPubKey;
        const std::vector<std::vector<unsigned char>>& stack = txin.scriptWitness.stack;

        int witver = -1;
        std::vector<unsigned char> witprog;
        if (spk.IsWitnessProgram(witver, witprog)) {
            if (witver > 1) {
                // BIP-352 forward compatibility: skip transactions spending unknown witness versions.
                return false;
            }
            if (witver == 1 && witprog.size() == 32) {
                // P2TR input: exclude script-path spends using BIP-341 NUMS_H internal key.
                size_t effSize = stack.size();
                if (effSize >= 2 && !stack.back().empty() && stack.back()[0] == 0x50) {
                    --effSize;
                }
                if (effSize >= 2) {
                    const std::vector<unsigned char>& controlBlock = stack[effSize - 1];
                    if (controlBlock.size() >= 33 &&
                        std::memcmp(controlBlock.data() + 1, TAPROOT_NUMS_H, 32) == 0) {
                        continue;
                    }
                }
                unsigned char compressed[33];
                compressed[0] = 0x02;
                std::memcpy(compressed + 1, witprog.data(), 32);
                secp256k1_pubkey pt;
                if (ParseCompressedBytes(ctx, compressed, pt)) {
                    parsedPubKeys.push_back(pt);
                }
            } else if (witver == 0 && witprog.size() == 20) {
                // P2WPKH input: require 2 witness elements with compressed 33-byte pubkey matching hash160.
                if (stack.size() == 2 && stack[1].size() == 33) {
                    const uint160 pkHash = Hash160(stack[1]);
                    if (std::memcmp(pkHash.begin(), witprog.data(), 20) == 0) {
                        secp256k1_pubkey pt;
                        if (ParseCompressedBytes(ctx, stack[1].data(), pt)) {
                            parsedPubKeys.push_back(pt);
                        }
                    }
                }
            }
            continue;
        }

        if (spk.IsPayToScriptHash() && spk.size() == 23) {
            std::vector<unsigned char> redeemBytes;
            if (!ExtractSinglePush(txin.scriptSig, redeemBytes)) {
                continue;
            }
            const uint160 redeemHash = Hash160(redeemBytes);
            if (std::memcmp(redeemHash.begin(), &spk[2], 20) != 0) {
                continue;
            }
            const CScript redeemScript(redeemBytes.begin(), redeemBytes.end());
            int p2shWitVer = -1;
            std::vector<unsigned char> p2shWitProg;
            if (redeemScript.IsWitnessProgram(p2shWitVer, p2shWitProg)) {
                if (p2shWitVer > 1) {
                    return false;
                }
                if (p2shWitVer == 0 && p2shWitProg.size() == 20 && stack.size() == 2 && stack[1].size() == 33) {
                    const uint160 pkHash = Hash160(stack[1]);
                    if (std::memcmp(pkHash.begin(), p2shWitProg.data(), 20) == 0) {
                        secp256k1_pubkey pt;
                        if (ParseCompressedBytes(ctx, stack[1].data(), pt)) {
                            parsedPubKeys.push_back(pt);
                        }
                    }
                }
            }
            continue;
        }

        uint160 p2pkhHash;
        if (IsP2PKHScript(spk, p2pkhHash)) {
            if (!txin.scriptSig.IsPushOnly()) {
                continue;
            }
            CScript::const_iterator pc = txin.scriptSig.begin();
            opcodetype opcode;
            std::vector<unsigned char> pushVal;
            std::vector<unsigned char> matchedPubKey;
            while (pc < txin.scriptSig.end() && txin.scriptSig.GetOp(pc, opcode, pushVal)) {
                if (pushVal.size() == 33 && (pushVal[0] == 0x02 || pushVal[0] == 0x03)) {
                    const uint160 h = Hash160(pushVal);
                    if (h == p2pkhHash) {
                        matchedPubKey = pushVal;
                    }
                }
            }
            if (matchedPubKey.size() == 33) {
                secp256k1_pubkey pt;
                if (ParseCompressedBytes(ctx, matchedPubKey.data(), pt)) {
                    parsedPubKeys.push_back(pt);
                }
            }
        }
    }

    if (parsedPubKeys.empty()) {
        return false;
    }

    std::vector<const secp256k1_pubkey*> ptrs;
    ptrs.reserve(parsedPubKeys.size());
    for (const secp256k1_pubkey& pk : parsedPubKeys) {
        ptrs.push_back(&pk);
    }

    secp256k1_pubkey sumPt;
    if (secp256k1_ec_pubkey_combine(ctx, &sumPt, ptrs.data(), ptrs.size()) != 1) {
        return false;
    }

    sumPubKeyOut = SerializeCompressed(ctx, sumPt);
    return sumPubKeyOut.IsCompressed() && sumPubKeyOut.IsFullyValid();
}

bool ScanTransactionForSilentPayments(const CTransaction& tx,
                                      const std::vector<CTxOut>& prevouts,
                                      const CKey& scanKey,
                                      const CPubKey& spendPubKey,
                                      const CKey* pSpendKeyOpt,
                                      const std::map<CPubKey, SilentPaymentLabelEntry>& labelMap,
                                      std::vector<SilentPaymentDetectedOutput>& detectedOut)
{
    detectedOut.clear();
    if (!scanKey.IsValid() || !spendPubKey.IsCompressed() || !spendPubKey.IsValid()) {
        return false;
    }
    if (pSpendKeyOpt != nullptr && (!pSpendKeyOpt->IsValid() || pSpendKeyOpt->GetPubKey() != spendPubKey)) {
        return false;
    }

    std::vector<PendingP2TROutput> pending;
    pending.reserve(tx.vout.size());
    for (uint32_t voutIdx = 0; voutIdx < tx.vout.size(); ++voutIdx) {
        CXOnlyPubKey outXOnly;
        if (IsP2TRScript(tx.vout[voutIdx].scriptPubKey, outXOnly)) {
            pending.push_back({voutIdx, outXOnly, tx.vout[voutIdx].nValue});
        }
    }
    if (pending.empty()) {
        return false;
    }

    CPubKey sumPubKey;
    if (!ExtractEligibleInputPubKeySum(tx, prevouts, sumPubKey)) {
        return false;
    }

    std::array<unsigned char, 36> lowestOutpoint{};
    if (!ComputeLowestOutpointBytes(tx.vin, lowestOutpoint)) {
        return false;
    }
    const uint256 inputHash = ComputeSilentPaymentInputHash(lowestOutpoint, sumPubKey);

    const secp256k1_context* ctx = GetSilentPaymentsContext();
    secp256k1_pubkey sumPt, spendPt;
    if (!ParseCompressedSecpPubKey(ctx, sumPubKey, sumPt) ||
        !ParseCompressedSecpPubKey(ctx, spendPubKey, spendPt)) {
        return false;
    }

    unsigned char tweakScan[32];
    std::memcpy(tweakScan, scanKey.begin(), 32);
    if (secp256k1_ec_seckey_tweak_mul(ctx, tweakScan, inputHash.begin()) != 1 ||
        secp256k1_ec_seckey_verify(ctx, tweakScan) != 1) {
        memory_cleanse(tweakScan, sizeof(tweakScan));
        return false;
    }

    secp256k1_pubkey ecdhPt = sumPt;
    if (secp256k1_ec_pubkey_tweak_mul(ctx, &ecdhPt, tweakScan) != 1) {
        memory_cleanse(tweakScan, sizeof(tweakScan));
        return false;
    }
    memory_cleanse(tweakScan, sizeof(tweakScan));

    const CPubKey sharedSecretPt = SerializeCompressed(ctx, ecdhPt);
    if (!sharedSecretPt.IsCompressed()) {
        return false;
    }

    unsigned char ssBuf[37];
    std::memcpy(ssBuf, sharedSecretPt.begin(), 33);

    for (uint32_t k = 0; !pending.empty(); ++k) {
        WriteBE32(ssBuf + 33, k);
        unsigned char tk[32];
        TaggedHash("BIP0352/SharedSecret", ssBuf, sizeof(ssBuf), tk);
        if (secp256k1_ec_seckey_verify(ctx, tk) != 1) {
            memory_cleanse(tk, sizeof(tk));
            break;
        }

        secp256k1_pubkey pkPt = spendPt;
        if (secp256k1_ec_pubkey_tweak_add(ctx, &pkPt, tk) != 1) {
            memory_cleanse(tk, sizeof(tk));
            break;
        }
        CXOnlyPubKey pkXOnly;
        if (!PubKeyToXOnly(ctx, pkPt, pkXOnly)) {
            memory_cleanse(tk, sizeof(tk));
            break;
        }

        bool matchedThisK = false;

        // First check direct unlabeled match P_k.x == Q_x.
        for (size_t idx = 0; idx < pending.size(); ++idx) {
            if (pending[idx].xonly == pkXOnly) {
                SilentPaymentDetectedOutput det;
                det.voutIndex = pending[idx].voutIndex;
                det.outputXOnly = pending[idx].xonly;
                det.amount = pending[idx].amount;
                det.k = k;
                det.hasLabel = false;
                det.labelIndex = 0;
                if (pSpendKeyOpt != nullptr &&
                    !DeriveSpendKey(ctx, *pSpendKeyOpt, tk, nullptr, det.outputXOnly, det.derivedSpendKey)) {
                    memory_cleanse(tk, sizeof(tk));
                    memory_cleanse(ssBuf, sizeof(ssBuf));
                    return false;
                }
                detectedOut.push_back(std::move(det));
                pending.erase(pending.begin() + static_cast<std::ptrdiff_t>(idx));
                matchedThisK = true;
                break;
            }
        }

        // Next check labeled outputs: label_cand = (+/- Q) - P_k.
        if (!matchedThisK && !labelMap.empty()) {
            secp256k1_pubkey negPkPt = pkPt;
            if (secp256k1_ec_pubkey_negate(ctx, &negPkPt) == 1) {
                for (size_t idx = 0; idx < pending.size() && !matchedThisK; ++idx) {
                    unsigned char qBytes[33];
                    qBytes[0] = 0x02;
                    std::memcpy(qBytes + 1, pending[idx].xonly.begin(), 32);

                    secp256k1_pubkey qPt;
                    if (secp256k1_ec_pubkey_parse(ctx, &qPt, qBytes, 33) != 1) {
                        continue;
                    }

                    for (int parityAttempt = 0; parityAttempt < 2; ++parityAttempt) {
                        if (parityAttempt == 1) {
                            if (secp256k1_ec_pubkey_negate(ctx, &qPt) != 1) {
                                break;
                            }
                        }
                        secp256k1_pubkey candPt;
                        const secp256k1_pubkey* pts[2] = {&qPt, &negPkPt};
                        if (secp256k1_ec_pubkey_combine(ctx, &candPt, pts, 2) != 1) {
                            continue;
                        }
                        const CPubKey candPub = SerializeCompressed(ctx, candPt);
                        auto labelIt = labelMap.find(candPub);
                        if (labelIt != labelMap.end()) {
                            SilentPaymentDetectedOutput det;
                            det.voutIndex = pending[idx].voutIndex;
                            det.outputXOnly = pending[idx].xonly;
                            det.amount = pending[idx].amount;
                            det.k = k;
                            det.hasLabel = true;
                            det.labelIndex = labelIt->second.labelIndex;
                            if (pSpendKeyOpt != nullptr &&
                                !DeriveSpendKey(ctx, *pSpendKeyOpt, tk, &labelIt->second.labelTweak, det.outputXOnly, det.derivedSpendKey)) {
                                memory_cleanse(tk, sizeof(tk));
                                memory_cleanse(ssBuf, sizeof(ssBuf));
                                return false;
                            }
                            detectedOut.push_back(std::move(det));
                            pending.erase(pending.begin() + static_cast<std::ptrdiff_t>(idx));
                            matchedThisK = true;
                            break;
                        }
                    }
                }
            }
        }

        memory_cleanse(tk, sizeof(tk));
        if (!matchedThisK) {
            break;
        }
    }

    memory_cleanse(ssBuf, sizeof(ssBuf));
    return !detectedOut.empty();
}

} // namespace silentpayments
