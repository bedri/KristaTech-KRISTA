// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "util/bip322.h"

#include "keystore.h"
#include "policy/policy.h"
#include "script/interpreter.h"
#include "script/script_error.h"
#include "script/sign.h"
#include "script/standard.h"
#include "streams.h"
#include "utilstrencodings.h"
#include "version.h"

#include <exception>

namespace {

static constexpr size_t MAX_BIP322_SIG_BYTES = 100000;

bool IsNativeWitnessOutput(txnouttype whichType)
{
    return whichType == TX_WITNESS_V0_KEYHASH ||
           whichType == TX_WITNESS_V0_SCRIPTHASH ||
           whichType == TX_WITNESS_V1_TAPROOT;
}

bool VerifyBIP322ToSignTx(const CTransaction& toSign, const CScript& scriptPubKey, ScriptError& serrorOut)
{
    if (toSign.vin.size() != 1 || toSign.vout.size() != 1) {
        serrorOut = SCRIPT_ERR_UNKNOWN_ERROR;
        return false;
    }
    PrecomputedTransactionData precom(toSign);
    precom.Init(toSign, {CTxOut(0, scriptPubKey)});
    TransactionSignatureChecker checker(&toSign, 0, 0, precom);
    return VerifyScript(toSign.vin[0].scriptSig,
                        scriptPubKey,
                        &toSign.vin[0].scriptWitness,
                        STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_SIGPUSHONLY,
                        checker,
                        &serrorOut);
}

bool IsValidFullBIP322Structure(const CMutableTransaction& mtx, const CTransaction& toSpend)
{
    if (mtx.nVersion != 0 && mtx.nVersion != 2) {
        return false;
    }
    if (mtx.nLockTime != 0) {
        return false;
    }
    if (mtx.vin.size() != 1) {
        return false;
    }
    if (mtx.vin[0].prevout != COutPoint(toSpend.GetHash(), 0)) {
        return false;
    }
    if (mtx.vin[0].nSequence != 0) {
        return false;
    }
    if (mtx.vout.size() != 1) {
        return false;
    }
    if (mtx.vout[0].nValue != 0) {
        return false;
    }
    if (mtx.vout[0].scriptPubKey != (CScript() << OP_RETURN)) {
        return false;
    }
    return true;
}

} // namespace

uint256 BIP322MessageHash(const std::string& message)
{
    return ComputeTaggedHash("BIP0322-signed-message",
                             reinterpret_cast<const unsigned char*>(message.data()),
                             message.size());
}

CMutableTransaction BuildBIP322ToSpend(const CScript& scriptPubKey, const std::string& message)
{
    CMutableTransaction toSpend;
    toSpend.nVersion = 0;
    toSpend.nLockTime = 0;

    const uint256 msgHash = BIP322MessageHash(message);
    CScript scriptSig;
    scriptSig << OP_0 << ToByteVector(msgHash);

    toSpend.vin.emplace_back(COutPoint(uint256(), 0xFFFFFFFF), scriptSig, 0);
    toSpend.vout.emplace_back(0, scriptPubKey);
    return toSpend;
}

CMutableTransaction BuildBIP322ToSign(const CTransaction& toSpend,
                                      const CScript& scriptSig,
                                      const CScriptWitness& witness)
{
    CMutableTransaction toSign;
    toSign.nVersion = 0;
    toSign.nLockTime = 0;

    CTxIn in(COutPoint(toSpend.GetHash(), 0), scriptSig, 0);
    in.scriptWitness = witness;
    toSign.vin.push_back(std::move(in));
    toSign.vout.emplace_back(0, CScript() << OP_RETURN);
    return toSign;
}

bool SignMessageBIP322(const CKeyStore& keystore,
                       const CScript& scriptPubKey,
                       const std::string& message,
                       BIP322Mode mode,
                       std::string& sigBase64Out,
                       std::string& errOut)
{
    sigBase64Out.clear();
    errOut.clear();

    txnouttype whichType = TX_NONSTANDARD;
    std::vector<std::vector<unsigned char>> vSolutions;
    if (!Solver(scriptPubKey, whichType, vSolutions)) {
        errOut = "Unsupported or non-standard scriptPubKey for BIP-322 signing";
        return false;
    }
    if (mode == BIP322Mode::SIMPLE && !IsNativeWitnessOutput(whichType)) {
        errOut = "bip322-simple mode is only supported for native SegWit/Taproot addresses";
        return false;
    }

    const CTransaction toSpend(BuildBIP322ToSpend(scriptPubKey, message));
    CMutableTransaction toSign = BuildBIP322ToSign(toSpend);

    const int nHashType = (whichType == TX_WITNESS_V1_TAPROOT) ? 0 : SIGHASH_ALL;
    if (!SignSignature(keystore, scriptPubKey, toSign, 0, 0, nHashType)) {
        errOut = "Failed to sign virtual BIP-322 transaction (missing key or unsolvable script)";
        return false;
    }

    const CTransaction toSignConst(toSign);
    ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
    if (!VerifyBIP322ToSignTx(toSignConst, scriptPubKey, serror)) {
        errOut = std::string("Self-verification of BIP-322 signature failed: ") + ScriptErrorString(serror);
        return false;
    }

    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    if (mode == BIP322Mode::SIMPLE) {
        ss << toSign.vin[0].scriptWitness.stack;
    } else {
        ss << toSignConst;
    }

    if (ss.empty() || ss.size() > MAX_BIP322_SIG_BYTES) {
        errOut = "Serialized BIP-322 signature size out of bounds";
        return false;
    }

    sigBase64Out = EncodeBase64(reinterpret_cast<const unsigned char*>(&ss[0]), ss.size());
    return true;
}

bool VerifyMessageBIP322(const CScript& scriptPubKey,
                         const std::string& sigBase64,
                         const std::string& message,
                         std::string* errOut)
{
    if (sigBase64.empty() || sigBase64.find('\0') != std::string::npos) {
        if (errOut) *errOut = "Empty or malformed BIP-322 base64 signature";
        return false;
    }

    bool fInvalid = false;
    const std::vector<unsigned char> raw = DecodeBase64(sigBase64.c_str(), &fInvalid);
    if (fInvalid || raw.empty() || raw.size() > MAX_BIP322_SIG_BYTES) {
        if (errOut) *errOut = "Invalid base64 BIP-322 signature encoding or size";
        return false;
    }

    txnouttype whichType = TX_NONSTANDARD;
    std::vector<std::vector<unsigned char>> vSolutions;
    if (!Solver(scriptPubKey, whichType, vSolutions)) {
        if (errOut) *errOut = "Unsupported scriptPubKey";
        return false;
    }

    const CTransaction toSpend(BuildBIP322ToSpend(scriptPubKey, message));

    // Try BIP-322 simple (witness stack only) on native witness outputs first
    if (IsNativeWitnessOutput(whichType)) {
        try {
            CDataStream ss(reinterpret_cast<const char*>(raw.data()),
                           reinterpret_cast<const char*>(raw.data() + raw.size()),
                           SER_NETWORK,
                           PROTOCOL_VERSION);
            CScriptWitness witness;
            ss >> witness.stack;
            if (ss.empty() && !witness.IsNull()) {
                const CTransaction toSignConst(BuildBIP322ToSign(toSpend, CScript(), witness));
                ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
                if (VerifyBIP322ToSignTx(toSignConst, scriptPubKey, serror)) {
                    return true;
                }
            }
        } catch (const std::exception&) {
        }
    }

    // Try BIP-322 full (serialized to_sign transaction)
    try {
        CDataStream ss(reinterpret_cast<const char*>(raw.data()),
                       reinterpret_cast<const char*>(raw.data() + raw.size()),
                       SER_NETWORK,
                       PROTOCOL_VERSION);
        CMutableTransaction mtx;
        ss >> mtx;
        if (!ss.empty()) {
            if (errOut) *errOut = "Trailing bytes in BIP-322 signature payload";
            return false;
        }
        if (!IsValidFullBIP322Structure(mtx, toSpend)) {
            if (errOut) *errOut = "Invalid BIP-322 full transaction structure";
            return false;
        }
        const CTransaction toSignConst(mtx);
        ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
        if (VerifyBIP322ToSignTx(toSignConst, scriptPubKey, serror)) {
            return true;
        }
        if (errOut) *errOut = ScriptErrorString(serror);
        return false;
    } catch (const std::exception&) {
        if (errOut) *errOut = "Failed to deserialize BIP-322 signature";
        return false;
    }
}

bool CreateMuSig2BIP322Sighash(const CScript& taprootScriptPubKey,
                               const std::string& message,
                               uint256& toSpendTxidOut,
                               uint256& sighashOut,
                               std::string& errOut)
{
    toSpendTxidOut.SetNull();
    sighashOut.SetNull();
    errOut.clear();

    txnouttype whichType = TX_NONSTANDARD;
    std::vector<std::vector<unsigned char>> vSolutions;
    if (!Solver(taprootScriptPubKey, whichType, vSolutions) || whichType != TX_WITNESS_V1_TAPROOT) {
        errOut = "Target scriptPubKey must be a P2TR (Taproot v1) output";
        return false;
    }

    const CTransaction toSpend(BuildBIP322ToSpend(taprootScriptPubKey, message));
    const CTransaction toSign(BuildBIP322ToSign(toSpend));

    PrecomputedTransactionData precom(toSign);
    precom.Init(toSign, {CTxOut(0, taprootScriptPubKey)});

    if (!ComputeTaprootSighash(toSign, 0, /*nHashType=*/0, SIGVERSION_TAPROOT, precom, sighashOut)) {
        errOut = "Failed to compute BIP-341 Taproot sighash for BIP-322";
        return false;
    }

    toSpendTxidOut = toSpend.GetHash();
    return true;
}

bool FinalizeMuSig2BIP322(const CScript& taprootScriptPubKey,
                          const std::string& message,
                          const std::vector<unsigned char>& schnorrSig64,
                          std::string& sigBase64Out,
                          std::string& errOut)
{
    sigBase64Out.clear();
    errOut.clear();

    if (schnorrSig64.size() != 64) {
        errOut = "Expected a 64-byte BIP-340 Schnorr signature";
        return false;
    }

    txnouttype whichType = TX_NONSTANDARD;
    std::vector<std::vector<unsigned char>> vSolutions;
    if (!Solver(taprootScriptPubKey, whichType, vSolutions) || whichType != TX_WITNESS_V1_TAPROOT) {
        errOut = "Target scriptPubKey must be a P2TR (Taproot v1) output";
        return false;
    }

    CScriptWitness witness;
    witness.stack.push_back(schnorrSig64);

    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << witness.stack;
    const std::string candidate = EncodeBase64(reinterpret_cast<const unsigned char*>(&ss[0]), ss.size());

    std::string verifyErr;
    if (!VerifyMessageBIP322(taprootScriptPubKey, candidate, message, &verifyErr)) {
        errOut = verifyErr.empty() ? "Aggregate Schnorr signature failed BIP-322 verification" : verifyErr;
        return false;
    }

    sigBase64Out = candidate;
    return true;
}
