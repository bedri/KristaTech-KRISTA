// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "evo/sharedmn.h"

#include "base58.h"
#include "chainparams.h"
#include "crypto/musig2.h"
#include "keystore.h"
#include "main.h"
#include "policy/policy.h"
#include "psbt.h"
#include "script/interpreter.h"
#include "script/standard.h"
#include "tinyformat.h"
#include "utilstrencodings.h"

#include <algorithm>
#include <cstring>
#include <set>

namespace sharedmn {

namespace {

std::vector<unsigned char> BuildTwoLeafControlBlock(const CXOnlyPubKey& internalKey,
                                                    bool fParity,
                                                    const uint256& siblingHash)
{
    std::vector<unsigned char> cb;
    cb.reserve(65);
    cb.push_back(static_cast<unsigned char>(0xc0 | (fParity ? 1 : 0)));
    cb.insert(cb.end(), internalKey.begin(), internalKey.end());
    cb.insert(cb.end(), siblingHash.begin(), siblingHash.end());
    return cb;
}

} // namespace

bool ValidateCsvLock(uint32_t nCsvLock, std::string& strErr)
{
    if (nCsvLock == 0) {
        strErr = "csv_lock must be positive";
        return false;
    }
    if ((nCsvLock & CTxIn::SEQUENCE_LOCKTIME_DISABLE_FLAG) != 0) {
        strErr = "csv_lock must not set SEQUENCE_LOCKTIME_DISABLE_FLAG";
        return false;
    }
    const uint32_t allowedMask = CTxIn::SEQUENCE_LOCKTIME_TYPE_FLAG | CTxIn::SEQUENCE_LOCKTIME_MASK;
    if ((nCsvLock & ~allowedMask) != 0) {
        strErr = "csv_lock contains unsupported BIP-68 flags outside type and 16-bit counter";
        return false;
    }
    if ((nCsvLock & CTxIn::SEQUENCE_LOCKTIME_MASK) == 0) {
        strErr = "csv_lock BIP-68 relative value must be non-zero";
        return false;
    }
    return true;
}

bool DeriveSharedMNVault(VaultMode mode,
                         uint32_t nCsvLock,
                         uint16_t nAdminThreshold,
                         CAmount nCollateralAmount,
                         CAmount nRefundFeeSat,
                         const std::vector<SharedMNParticipant>& participantsIn,
                         SharedMNVault& vaultOut,
                         std::string& strErr)
{
    vaultOut = SharedMNVault();
    vaultOut.mode = mode;
    vaultOut.nCsvLock = nCsvLock;
    vaultOut.nAdminThreshold = nAdminThreshold;
    vaultOut.nCollateralAmount = nCollateralAmount;
    vaultOut.nRefundFeeSat = nRefundFeeSat;

    if (!ValidateCsvLock(nCsvLock, strErr)) {
        return false;
    }
    if (participantsIn.empty() || participantsIn.size() > dip3::MAX_SHARED_MN_PAYEES) {
        strErr = strprintf("Participant count must be 1..%u", static_cast<unsigned>(dip3::MAX_SHARED_MN_PAYEES));
        return false;
    }
    if (nAdminThreshold == 0 || nAdminThreshold > participantsIn.size()) {
        strErr = strprintf("admin_m (%u) must be in 1..%u", nAdminThreshold, static_cast<unsigned>(participantsIn.size()));
        return false;
    }
    if (nCollateralAmount <= 0 || !Params().GetConsensus().MoneyRange(nCollateralAmount)) {
        strErr = "collateralAmount must be positive and within valid money range";
        return false;
    }
    if (nRefundFeeSat <= 0 || nRefundFeeSat > MAX_CTV_REFUND_FEE || nRefundFeeSat >= nCollateralAmount) {
        strErr = strprintf("refund_fee_sat must be in 1..%lld and less than collateral", static_cast<long long>(MAX_CTV_REFUND_FEE));
        return false;
    }

    std::vector<SharedMNParticipant> sortedParts = participantsIn;
    std::set<CXOnlyPubKey> seenXOnly;
    std::set<CScript> seenPayouts;
    uint32_t nTotalBps = 0;

    for (SharedMNParticipant& p : sortedParts) {
        if (!p.controlPubKey.IsCompressed() || !p.controlPubKey.IsFullyValid()) {
            strErr = "Each participant control pubkey must be a valid 33-byte compressed secp256k1 key";
            return false;
        }
        const CXOnlyPubKey derivedXOnly(p.controlPubKey);
        if (p.xOnlyPubKey.IsValid() && p.xOnlyPubKey != derivedXOnly) {
            strErr = "Participant xOnlyPubKey does not match controlPubKey";
            return false;
        }
        p.xOnlyPubKey = derivedXOnly;
        if (!seenXOnly.insert(p.xOnlyPubKey).second) {
            strErr = "Duplicate participant control public key";
            return false;
        }
        if (p.nShareBps < dip3::MIN_SHARED_MN_SHARE_BPS || p.nShareBps > dip3::SHARED_MN_TOTAL_BPS) {
            strErr = strprintf("Participant shareBps (%u) must be in %u..%u",
                               p.nShareBps, dip3::MIN_SHARED_MN_SHARE_BPS, dip3::SHARED_MN_TOTAL_BPS);
            return false;
        }
        if (!dip3::IsCanonicalSharedPayoutScript(p.payoutScript)) {
            strErr = "Invalid or non-canonical participant payout script";
            return false;
        }
        if (!seenPayouts.insert(p.payoutScript).second) {
            strErr = "Duplicate participant payout script";
            return false;
        }
        if (p.refundScript.empty()) {
            p.refundScript = p.payoutScript;
        } else if (!dip3::IsCanonicalSharedPayoutScript(p.refundScript)) {
            strErr = "Invalid or non-canonical participant refund script";
            return false;
        }
        nTotalBps += p.nShareBps;
    }
    if (nTotalBps != dip3::SHARED_MN_TOTAL_BPS) {
        strErr = strprintf("Participant shares must sum to %u bps (got %u)", dip3::SHARED_MN_TOTAL_BPS, nTotalBps);
        return false;
    }

    // Sort canonically by 32-byte x-only pubkey
    std::sort(sortedParts.begin(), sortedParts.end(), [](const SharedMNParticipant& a, const SharedMNParticipant& b) {
        return a.xOnlyPubKey < b.xOnlyPubKey;
    });

    // Proportional CTV refund split with exact 128-bit integer arithmetic
    const CAmount nNetPrincipal = nCollateralAmount - nRefundFeeSat;
    CAmount nDistributed = 0;
    for (SharedMNParticipant& p : sortedParts) {
        p.nRefundAmount = static_cast<CAmount>(
            (static_cast<unsigned __int128>(nNetPrincipal) * p.nShareBps) / dip3::SHARED_MN_TOTAL_BPS);
        nDistributed += p.nRefundAmount;
    }
    sortedParts[0].nRefundAmount += (nNetPrincipal - nDistributed);
    for (const SharedMNParticipant& p : sortedParts) {
        if (p.nRefundAmount <= 0 || CTxOut(p.nRefundAmount, p.refundScript).IsDust(::minRelayTxFee)) {
            strErr = "Participant CTV refund amount is zero or below dust threshold";
            return false;
        }
    }

    vaultOut.refundTxTemplate = CMutableTransaction();
    vaultOut.refundTxTemplate.nVersion = 2;
    vaultOut.refundTxTemplate.nLockTime = 0;
    vaultOut.refundTxTemplate.vin.emplace_back(COutPoint(), CScript(), nCsvLock);
    std::vector<CXOnlyPubKey> vXOnlySorted;
    std::vector<CPubKey> vRawControlPks;
    vXOnlySorted.reserve(sortedParts.size());
    vRawControlPks.reserve(sortedParts.size());
    vaultOut.vPayees.reserve(sortedParts.size());

    for (const SharedMNParticipant& p : sortedParts) {
        vaultOut.refundTxTemplate.vout.emplace_back(p.nRefundAmount, p.refundScript);
        vaultOut.vPayees.emplace_back(p.payoutScript, p.nShareBps);
        vXOnlySorted.push_back(p.xOnlyPubKey);
        vRawControlPks.push_back(p.controlPubKey);
    }
    vaultOut.ctvRefundHash = DefaultCheckTemplateVerifyHash(CTransaction(vaultOut.refundTxTemplate), 0);
    if (vaultOut.ctvRefundHash.IsNull()) {
        strErr = "Failed to compute CTV refund hash";
        return false;
    }

    // Leaf 0: <csvLock> OP_CHECKSEQUENCEVERIFY OP_DROP <H_ctv_refund> OP_CHECKTEMPLATEVERIFY OP_DROP <1-of-N>
    const CScript sigGuard = dip3::BuildTapscriptMultisigLeafScript(1, vXOnlySorted, /*fExactMatch=*/false);
    if (sigGuard.empty()) {
        strErr = "Failed to build CTV refund signature guard script";
        return false;
    }
    vaultOut.leaf0CtvScript = CScript()
        << static_cast<int64_t>(nCsvLock) << OP_CHECKSEQUENCEVERIFY << OP_DROP
        << ToByteVector(vaultOut.ctvRefundHash) << OP_CHECKTEMPLATEVERIFY << OP_DROP;
    vaultOut.leaf0CtvScript.insert(vaultOut.leaf0CtvScript.end(), sigGuard.begin(), sigGuard.end());

    // Leaf 1: Unspendable KTPROTX (TRUSTLESS) or Spendable OP_CHECKSIGADD (CONSORTIUM)
    vaultOut.leaf1AdminScript = (mode == VaultMode::TRUSTLESS)
        ? dip3::BuildKtProTxAdminLeafScript(nAdminThreshold, vXOnlySorted)
        : dip3::BuildTapscriptMultisigLeafScript(nAdminThreshold, vXOnlySorted, /*fExactMatch=*/false);
    if (vaultOut.leaf1AdminScript.empty()) {
        strErr = "Failed to build admin Tapscript leaf";
        return false;
    }

    vaultOut.leaf0Hash = ComputeTapLeafHash(0xc0, vaultOut.leaf0CtvScript);
    vaultOut.leaf1Hash = ComputeTapLeafHash(0xc0, vaultOut.leaf1AdminScript);
    vaultOut.merkleRoot = ComputeTapBranchHash(vaultOut.leaf0Hash, vaultOut.leaf1Hash);

    if (mode == VaultMode::TRUSTLESS) {
        if (!musig2::SortPubKeys(vRawControlPks, vaultOut.musig2SortedPubKeys)) {
            strErr = "Failed BIP-327 KeySort on participant public keys";
            return false;
        }
        musig2::KeyAggCache cache;
        if (!musig2::KeyAgg(vaultOut.musig2SortedPubKeys, vaultOut.internalPubKey, cache, /*fSort=*/false) ||
            !musig2::KeyAggGetPubKey(cache, vaultOut.musig2AggPlainPubKey) ||
            !musig2::ApplyTapTweak(cache, &vaultOut.merkleRoot, vaultOut.outputPubKey, &vaultOut.fOutputParity)) {
            strErr = "MuSig2 KeyAgg / TapTweak failed for participant keys";
            return false;
        }
    } else {
        const std::vector<unsigned char> numsBytes = ParseHex(BIP341_NUMS_H_HEX);
        vaultOut.internalPubKey = CXOnlyPubKey(numsBytes);
        if (!vaultOut.internalPubKey.IsFullyValid()) {
            strErr = "Invalid BIP-341 NUMS internal key";
            return false;
        }
        const CPubKey qFull = vaultOut.internalPubKey.CreateTapTweak(&vaultOut.merkleRoot, &vaultOut.fOutputParity);
        if (!qFull.IsValid()) {
            strErr = "Failed to TapTweak NUMS internal key";
            return false;
        }
        vaultOut.outputPubKey = CXOnlyPubKey(qFull);
    }

    vaultOut.leaf0ControlBlock = BuildTwoLeafControlBlock(vaultOut.internalPubKey, vaultOut.fOutputParity, vaultOut.leaf1Hash);
    vaultOut.leaf1ControlBlock = BuildTwoLeafControlBlock(vaultOut.internalPubKey, vaultOut.fOutputParity, vaultOut.leaf0Hash);

    {
        CMutableTransaction dummyExit = vaultOut.refundTxTemplate;
        auto& stack = dummyExit.vin[0].scriptWitness.stack;
        for (size_t i = 0; i + 1 < sortedParts.size(); ++i) {
            stack.emplace_back();
        }
        stack.emplace_back(65, 0);
        stack.emplace_back(vaultOut.leaf0CtvScript.begin(), vaultOut.leaf0CtvScript.end());
        stack.push_back(vaultOut.leaf0ControlBlock);
        const int64_t maxExitVSize = GetVirtualTransactionSize(CTransaction(dummyExit), 0);
        const CAmount nMinExitFee = std::max<CAmount>(1, ::minRelayTxFee.GetFee(maxExitVSize));
        if (nRefundFeeSat < nMinExitFee) {
            strErr = strprintf("refund_fee_sat (%lld sat) is below minimum relay fee (%lld sat for %lld vbytes worst-case CTV exit)",
                               static_cast<long long>(nRefundFeeSat),
                               static_cast<long long>(nMinExitFee),
                               static_cast<long long>(maxExitVSize));
            return false;
        }
    }

    const WitnessV1Taproot tapDest(vaultOut.outputPubKey);
    vaultOut.taprootScriptPubKey = GetScriptForDestination(tapDest);
    vaultOut.taprootAddress = EncodeDestination(tapDest);
    if (vaultOut.taprootAddress.empty()) {
        strErr = "Failed to encode Taproot vault address";
        return false;
    }

    std::vector<unsigned char> ownerRaw(33);
    ownerRaw[0] = 0x02;
    std::memcpy(ownerRaw.data() + 1, vaultOut.outputPubKey.begin(), 32);
    vaultOut.canonicalOwnerPubKey = CPubKey(ownerRaw);
    if (!vaultOut.canonicalOwnerPubKey.IsCompressed() || !vaultOut.canonicalOwnerPubKey.IsFullyValid()) {
        strErr = "Failed to build canonical even-Y Taproot owner key bridge";
        return false;
    }

    vaultOut.participants = std::move(sortedParts);
    return true;
}

bool BuildCtvRefundExitTransaction(const SharedMNVault& vault,
                                   const COutPoint& collateralOutpoint,
                                   const CKeyStore* pKeyStore,
                                   CMutableTransaction& txOut,
                                   bool& fSignedOut,
                                   std::string& strErr)
{
    fSignedOut = false;
    if (collateralOutpoint.IsNull() || vault.refundTxTemplate.vin.empty()) {
        strErr = "Invalid collateral outpoint or uninitialized vault template";
        return false;
    }

    CMutableTransaction mtx = vault.refundTxTemplate;
    mtx.vin[0].prevout = collateralOutpoint;

    if (!pKeyStore) {
        txOut = std::move(mtx);
        return true;
    }

    PartiallySignedTransaction psbt(mtx);
    psbt.inputs[0].witness_utxo = CTxOut(vault.nCollateralAmount, vault.taprootScriptPubKey);
    psbt.inputs[0].m_tap_merkle_root = vault.merkleRoot;
    psbt.inputs[0].m_tap_leaf_scripts[vault.leaf0ControlBlock] = std::make_pair(vault.leaf0CtvScript, static_cast<uint8_t>(0xc0));

    if (!SignPSBTInput(*pKeyStore, psbt, 0, 0 /* SIGHASH_DEFAULT */)) {
        strErr = "No vault co-owner signing key found in wallet (or script/CTV verification failed) for OP_CTV refund leaf";
        return false;
    }

    CMutableTransaction finalized;
    if (!FinalizeAndExtractPSBT(psbt, finalized)) {
        strErr = "Failed to finalize OP_CTV refund PSBT";
        return false;
    }

    const CTransaction txConst(finalized);
    PrecomputedTransactionData txdata(txConst);
    txdata.Init(txConst, {psbt.inputs[0].witness_utxo});
    ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
    const unsigned int verifyFlags = STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_SIGPUSHONLY;
    if (!VerifyScript(txConst.vin[0].scriptSig, vault.taprootScriptPubKey, &txConst.vin[0].scriptWitness,
                      verifyFlags, TransactionSignatureChecker(&txConst, 0, vault.nCollateralAmount, txdata), &serror)) {
        strErr = std::string("CTV refund witness failed script verification: ") + ScriptErrorString(serror);
        return false;
    }

    txOut = std::move(finalized);
    fSignedOut = true;
    return true;
}

bool BuildCoopExitTransaction(const SharedMNVault& vault,
                              const COutPoint& collateralOutpoint,
                              CMutableTransaction& txOut,
                              uint256& keyPathSigHashOut,
                              std::string& strErr)
{
    keyPathSigHashOut.SetNull();
    if (vault.mode != VaultMode::TRUSTLESS) {
        strErr = "Instant cooperative exit requires a trustless vault (consortium vaults have no MuSig2 key path)";
        return false;
    }
    if (collateralOutpoint.IsNull() || vault.refundTxTemplate.vin.size() != 1 ||
        vault.refundTxTemplate.vout.empty() || vault.taprootScriptPubKey.empty()) {
        strErr = "Invalid collateral outpoint or uninitialized vault template";
        return false;
    }

    CMutableTransaction mtx = vault.refundTxTemplate;
    mtx.vin[0].prevout = collateralOutpoint;
    mtx.vin[0].nSequence = COOP_EXIT_SEQUENCE;
    mtx.vin[0].scriptSig.clear();
    mtx.vin[0].scriptWitness.stack.clear();

    const CTransaction txConst(mtx);
    PrecomputedTransactionData txdata(txConst);
    txdata.Init(txConst, {CTxOut(vault.nCollateralAmount, vault.taprootScriptPubKey)});
    uint256 sighash;
    if (!ComputeTaprootSighash(txConst, 0, 0 /* SIGHASH_DEFAULT */, SIGVERSION_TAPROOT, txdata, sighash) || sighash.IsNull()) {
        strErr = "Failed to compute BIP-341 key-path sighash for cooperative exit";
        return false;
    }

    txOut = std::move(mtx);
    keyPathSigHashOut = sighash;
    return true;
}

bool FinalizeCoopExitTransaction(const CMutableTransaction& txIn,
                                 const CTxOut& spentOutput,
                                 const std::vector<unsigned char>& vchSig64,
                                 CMutableTransaction& txOut,
                                 std::string& strErr)
{
    if (txIn.vin.size() != 1 || txIn.vout.empty()) {
        strErr = "Cooperative exit transaction must have exactly one input and at least one output";
        return false;
    }
    int witVersion = -1;
    std::vector<unsigned char> witProgram;
    if (!spentOutput.scriptPubKey.IsWitnessProgram(witVersion, witProgram) || witVersion != 1 || witProgram.size() != 32) {
        strErr = "Spent output is not a Taproot (witness v1) output";
        return false;
    }
    if (vchSig64.size() != 64) {
        strErr = "Key-path signature must be exactly 64 bytes (BIP-340, SIGHASH_DEFAULT)";
        return false;
    }

    CMutableTransaction mtx = txIn;
    mtx.vin[0].scriptSig.clear();
    mtx.vin[0].scriptWitness.stack.clear();
    mtx.vin[0].scriptWitness.stack.push_back(vchSig64);

    const CTransaction txConst(mtx);
    PrecomputedTransactionData txdata(txConst);
    txdata.Init(txConst, {spentOutput});
    uint256 sighash;
    if (!ComputeTaprootSighash(txConst, 0, 0 /* SIGHASH_DEFAULT */, SIGVERSION_TAPROOT, txdata, sighash)) {
        strErr = "Failed to compute BIP-341 key-path sighash";
        return false;
    }
    const CXOnlyPubKey outputKey(witProgram.data(), witProgram.size());
    if (!outputKey.IsFullyValid() || !outputKey.VerifySchnorr(sighash, vchSig64)) {
        strErr = "Signature does not match the vault output key for this transaction";
        return false;
    }

    ScriptError serror = SCRIPT_ERR_UNKNOWN_ERROR;
    const unsigned int verifyFlags = STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_SIGPUSHONLY;
    if (!VerifyScript(txConst.vin[0].scriptSig, spentOutput.scriptPubKey, &txConst.vin[0].scriptWitness,
                      verifyFlags, TransactionSignatureChecker(&txConst, 0, spentOutput.nValue, txdata), &serror)) {
        strErr = std::string("Cooperative exit witness failed script verification: ") + ScriptErrorString(serror);
        return false;
    }

    txOut = std::move(mtx);
    return true;
}

} // namespace sharedmn
