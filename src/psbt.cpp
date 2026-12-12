// Copyright (c) 2009-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "psbt.h"

#include "chainparams.h"
#include "crypto/musig2.h"
#include "crypto/sha256.h"
#include "hash.h"
#include "keystore.h"
#include "policy/policy.h"
#include "script/interpreter.h"
#include "script/standard.h"
#include "utilstrencodings.h"

#include <algorithm>
#include <cstring>

namespace {

size_t CountPSBTInputEntries(const PSBTInput& in)
{
    size_t n = 0;
    if (in.has_non_witness_utxo) ++n;
    if (in.HasWitnessUtxo()) ++n;
    if (!in.final_script_sig.empty()) ++n;
    if (!in.final_script_witness.IsNull()) ++n;
    n += in.partial_sigs.size();
    if (in.HasSighashType()) ++n;
    if (!in.redeem_script.empty()) ++n;
    if (!in.witness_script.empty()) ++n;
    n += in.hd_keypaths.size();
    if (!in.tap_key_sig.empty()) ++n;
    n += in.m_tap_script_sigs.size();
    n += in.m_tap_leaf_scripts.size();
    n += in.m_tap_bip32_paths.size();
    if (!in.tap_internal_key.IsNull()) ++n;
    if (!in.m_tap_merkle_root.IsNull()) ++n;
    n += in.m_musig2_participants.size();
    n += in.m_musig2_pubnonces.size();
    n += in.m_musig2_partial_sigs.size();
    n += in.unknown.size();
    return n;
}

size_t CountPSBTOutputEntries(const PSBTOutput& out)
{
    size_t n = 0;
    if (!out.redeem_script.empty()) ++n;
    if (!out.witness_script.empty()) ++n;
    n += out.hd_keypaths.size();
    if (!out.tap_internal_key.IsNull()) ++n;
    if (!out.m_tap_tree.empty()) ++n;
    n += out.m_tap_bip32_paths.size();
    n += out.m_musig2_participants.size();
    n += out.unknown.size();
    return n;
}

template <typename MapType>
bool MergeMapNoConflict(MapType& dst, const MapType& src)
{
    for (const auto& kv : src) {
        auto it = dst.find(kv.first);
        if (it != dst.end()) {
            if (it->second != kv.second) {
                return false;
            }
        } else {
            dst.emplace(kv.first, kv.second);
        }
    }
    return true;
}

template <typename TapBip32Map>
bool MergeTapBip32Paths(TapBip32Map& dst, const TapBip32Map& src)
{
    for (const auto& kv : src) {
        auto it = dst.find(kv.first);
        if (it != dst.end()) {
            if (!(it->second.second == kv.second.second)) {
                return false;
            }
            it->second.first.insert(kv.second.first.begin(), kv.second.first.end());
        } else {
            dst.emplace(kv.first, kv.second);
        }
    }
    return true;
}

} // namespace

namespace psbt_detail {
bool IsValidPSBTAmount(CAmount amount)
{
    return Params().GetConsensus().MoneyRange(amount);
}
} // namespace psbt_detail

bool PSBTInput::IsNull() const
{
    return !has_non_witness_utxo && !HasWitnessUtxo() && partial_sigs.empty() &&
           unknown.empty() && hd_keypaths.empty() && redeem_script.empty() && witness_script.empty() &&
           final_script_sig.empty() && final_script_witness.IsNull() && tap_key_sig.empty() &&
           tap_internal_key.IsNull() && m_tap_script_sigs.empty() && m_tap_leaf_scripts.empty() &&
           m_tap_bip32_paths.empty() && m_tap_merkle_root.IsNull() && m_musig2_participants.empty() &&
           m_musig2_pubnonces.empty() && m_musig2_partial_sigs.empty() && !HasSighashType();
}

void PSBTInput::FillSignatureData(SignatureData& sigdata) const
{
    if (!final_script_sig.empty()) {
        sigdata.scriptSig = final_script_sig;
    }
    if (!final_script_witness.IsNull()) {
        sigdata.scriptWitness = final_script_witness;
    }
}

void PSBTInput::FromSignatureData(const SignatureData& sigdata)
{
    if (!sigdata.scriptSig.empty()) {
        final_script_sig = sigdata.scriptSig;
    }
    if (!sigdata.scriptWitness.IsNull()) {
        final_script_witness = sigdata.scriptWitness;
    }
}

bool PSBTInput::Merge(const PSBTInput& input, const COutPoint* prevout)
{
    if ((has_non_witness_utxo && HasWitnessUtxo()) ||
        (input.has_non_witness_utxo && input.HasWitnessUtxo())) {
        return false;
    }

    // Allow native SegWit (v0 / Taproot) reconciliation between a full non_witness_utxo node
    // and a -txindex=0 witness_utxo node only when prevout matches and outputs are identical.
    if ((has_non_witness_utxo && input.HasWitnessUtxo()) ||
        (HasWitnessUtxo() && input.has_non_witness_utxo)) {
        if (prevout == nullptr) {
            return false;
        }
        const CTransaction& fullTx = has_non_witness_utxo ? non_witness_utxo : input.non_witness_utxo;
        const CTxOut& witOut = HasWitnessUtxo() ? witness_utxo : input.witness_utxo;
        if (fullTx.GetHash() != prevout->hash || prevout->n >= fullTx.vout.size()) {
            return false;
        }
        if (!(fullTx.vout[prevout->n] == witOut)) {
            return false;
        }
        if (!Params().GetConsensus().MoneyRange(witOut.nValue)) {
            return false;
        }
        int witVer = 0;
        std::vector<unsigned char> witProg;
        if (!witOut.scriptPubKey.IsWitnessProgram(witVer, witProg)) {
            return false;
        }
    }
    if (has_non_witness_utxo && input.has_non_witness_utxo &&
        non_witness_utxo.GetHash() != input.non_witness_utxo.GetHash()) {
        return false;
    }
    if (HasWitnessUtxo() && input.HasWitnessUtxo() &&
        !(witness_utxo == input.witness_utxo)) {
        return false;
    }
    if (!redeem_script.empty() && !input.redeem_script.empty() &&
        redeem_script != input.redeem_script) {
        return false;
    }
    if (!witness_script.empty() && !input.witness_script.empty() &&
        witness_script != input.witness_script) {
        return false;
    }
    if (!final_script_sig.empty() && !input.final_script_sig.empty() &&
        final_script_sig != input.final_script_sig) {
        return false;
    }
    if (!final_script_witness.IsNull() && !input.final_script_witness.IsNull() &&
        final_script_witness.stack != input.final_script_witness.stack) {
        return false;
    }
    if (HasSighashType() && input.HasSighashType() &&
        sighash_type != input.sighash_type) {
        return false;
    }
    if (!tap_internal_key.IsNull() && !input.tap_internal_key.IsNull() &&
        tap_internal_key != input.tap_internal_key) {
        return false;
    }
    if (!m_tap_merkle_root.IsNull() && !input.m_tap_merkle_root.IsNull() &&
        m_tap_merkle_root != input.m_tap_merkle_root) {
        return false;
    }
    if (!tap_key_sig.empty() && !input.tap_key_sig.empty() &&
        tap_key_sig != input.tap_key_sig) {
        return false;
    }

    std::map<CKeyID, std::pair<CPubKey, std::vector<unsigned char>>> nextPartialSigs = partial_sigs;
    if (!MergeMapNoConflict(nextPartialSigs, input.partial_sigs)) return false;

    std::map<CKeyID, std::pair<CPubKey, KeyOriginInfo>> nextHdKeypaths = hd_keypaths;
    if (!MergeMapNoConflict(nextHdKeypaths, input.hd_keypaths)) return false;

    std::map<std::vector<unsigned char>, std::vector<unsigned char>> nextUnknown = unknown;
    if (!MergeMapNoConflict(nextUnknown, input.unknown)) return false;
    if (nextUnknown.size() > MAX_PSBT_UNKNOWN_ENTRIES) return false;

    std::map<std::pair<CXOnlyPubKey, uint256>, std::vector<unsigned char>> nextTapScriptSigs = m_tap_script_sigs;
    if (!MergeMapNoConflict(nextTapScriptSigs, input.m_tap_script_sigs)) return false;

    std::map<std::vector<unsigned char>, std::pair<CScript, uint8_t>> nextTapLeafScripts = m_tap_leaf_scripts;
    if (!MergeMapNoConflict(nextTapLeafScripts, input.m_tap_leaf_scripts)) return false;

    std::map<CXOnlyPubKey, std::pair<std::set<uint256>, KeyOriginInfo>> nextTapBip32 = m_tap_bip32_paths;
    if (!MergeTapBip32Paths(nextTapBip32, input.m_tap_bip32_paths)) return false;

    std::map<CPubKey, std::vector<CPubKey>> nextMusigParts = m_musig2_participants;
    if (!MergeMapNoConflict(nextMusigParts, input.m_musig2_participants)) return false;

    std::map<MuSig2SessionKey, std::vector<unsigned char>> nextMusigNonces = m_musig2_pubnonces;
    if (!MergeMapNoConflict(nextMusigNonces, input.m_musig2_pubnonces)) return false;

    std::map<MuSig2SessionKey, std::vector<unsigned char>> nextMusigSigs = m_musig2_partial_sigs;
    if (!MergeMapNoConflict(nextMusigSigs, input.m_musig2_partial_sigs)) return false;

    size_t mergedEntryCount = 0;
    if (has_non_witness_utxo || input.has_non_witness_utxo || HasWitnessUtxo() || input.HasWitnessUtxo()) ++mergedEntryCount;
    if (!final_script_sig.empty() || !input.final_script_sig.empty()) ++mergedEntryCount;
    if (!final_script_witness.IsNull() || !input.final_script_witness.IsNull()) ++mergedEntryCount;
    mergedEntryCount += nextPartialSigs.size();
    if (HasSighashType() || input.HasSighashType()) ++mergedEntryCount;
    if (!redeem_script.empty() || !input.redeem_script.empty()) ++mergedEntryCount;
    if (!witness_script.empty() || !input.witness_script.empty()) ++mergedEntryCount;
    mergedEntryCount += nextHdKeypaths.size();
    if (!tap_key_sig.empty() || !input.tap_key_sig.empty()) ++mergedEntryCount;
    mergedEntryCount += nextTapScriptSigs.size();
    mergedEntryCount += nextTapLeafScripts.size();
    mergedEntryCount += nextTapBip32.size();
    if (!tap_internal_key.IsNull() || !input.tap_internal_key.IsNull()) ++mergedEntryCount;
    if (!m_tap_merkle_root.IsNull() || !input.m_tap_merkle_root.IsNull()) ++mergedEntryCount;
    mergedEntryCount += nextMusigParts.size();
    mergedEntryCount += nextMusigNonces.size();
    mergedEntryCount += nextMusigSigs.size();
    mergedEntryCount += nextUnknown.size();
    if (mergedEntryCount > MAX_PSBT_ENTRIES_PER_MAP) return false;

    if (!has_non_witness_utxo && input.has_non_witness_utxo) {
        non_witness_utxo = input.non_witness_utxo;
        has_non_witness_utxo = true;
        witness_utxo = CTxOut();
        has_witness_utxo = false;
    } else if (!has_non_witness_utxo && !HasWitnessUtxo() && input.HasWitnessUtxo()) {
        witness_utxo = input.witness_utxo;
        has_witness_utxo = true;
    }
    partial_sigs.swap(nextPartialSigs);
    hd_keypaths.swap(nextHdKeypaths);
    unknown.swap(nextUnknown);
    if (redeem_script.empty() && !input.redeem_script.empty()) redeem_script = input.redeem_script;
    if (witness_script.empty() && !input.witness_script.empty()) witness_script = input.witness_script;
    if (final_script_sig.empty() && !input.final_script_sig.empty()) final_script_sig = input.final_script_sig;
    if (final_script_witness.IsNull() && !input.final_script_witness.IsNull()) final_script_witness = input.final_script_witness;
    if (tap_key_sig.empty() && !input.tap_key_sig.empty()) tap_key_sig = input.tap_key_sig;
    if (tap_internal_key.IsNull() && !input.tap_internal_key.IsNull()) tap_internal_key = input.tap_internal_key;
    if (m_tap_merkle_root.IsNull() && !input.m_tap_merkle_root.IsNull()) m_tap_merkle_root = input.m_tap_merkle_root;
    if (!HasSighashType() && input.HasSighashType()) {
        sighash_type = input.sighash_type;
        has_sighash_type = true;
    }
    m_tap_script_sigs.swap(nextTapScriptSigs);
    m_tap_leaf_scripts.swap(nextTapLeafScripts);
    m_tap_bip32_paths.swap(nextTapBip32);
    m_musig2_participants.swap(nextMusigParts);
    m_musig2_pubnonces.swap(nextMusigNonces);
    m_musig2_partial_sigs.swap(nextMusigSigs);
    return true;
}

bool PSBTInput::IsSane() const
{
    if (has_non_witness_utxo && HasWitnessUtxo()) {
        return false;
    }
    if (HasWitnessUtxo() && !Params().GetConsensus().MoneyRange(witness_utxo.nValue)) {
        return false;
    }
    return true;
}

bool PSBTOutput::IsNull() const
{
    return redeem_script.empty() && witness_script.empty() && hd_keypaths.empty() &&
           tap_internal_key.IsNull() && m_tap_tree.empty() && m_tap_bip32_paths.empty() &&
           m_musig2_participants.empty() && unknown.empty();
}

bool PSBTOutput::Merge(const PSBTOutput& output)
{
    if (!redeem_script.empty() && !output.redeem_script.empty() && redeem_script != output.redeem_script) {
        return false;
    }
    if (!witness_script.empty() && !output.witness_script.empty() && witness_script != output.witness_script) {
        return false;
    }
    if (!tap_internal_key.IsNull() && !output.tap_internal_key.IsNull() && tap_internal_key != output.tap_internal_key) {
        return false;
    }
    if (!m_tap_tree.empty() && !output.m_tap_tree.empty() && m_tap_tree != output.m_tap_tree) {
        return false;
    }
    std::map<CKeyID, std::pair<CPubKey, KeyOriginInfo>> nextHdKeypaths = hd_keypaths;
    if (!MergeMapNoConflict(nextHdKeypaths, output.hd_keypaths)) return false;

    std::map<std::vector<unsigned char>, std::vector<unsigned char>> nextUnknown = unknown;
    if (!MergeMapNoConflict(nextUnknown, output.unknown)) return false;
    if (nextUnknown.size() > MAX_PSBT_UNKNOWN_ENTRIES) return false;

    std::map<CXOnlyPubKey, std::pair<std::set<uint256>, KeyOriginInfo>> nextTapBip32 = m_tap_bip32_paths;
    if (!MergeTapBip32Paths(nextTapBip32, output.m_tap_bip32_paths)) return false;

    std::map<CPubKey, std::vector<CPubKey>> nextMusigParts = m_musig2_participants;
    if (!MergeMapNoConflict(nextMusigParts, output.m_musig2_participants)) return false;

    size_t mergedEntryCount = 0;
    if (!redeem_script.empty() || !output.redeem_script.empty()) ++mergedEntryCount;
    if (!witness_script.empty() || !output.witness_script.empty()) ++mergedEntryCount;
    mergedEntryCount += nextHdKeypaths.size();
    if (!tap_internal_key.IsNull() || !output.tap_internal_key.IsNull()) ++mergedEntryCount;
    if (!m_tap_tree.empty() || !output.m_tap_tree.empty()) ++mergedEntryCount;
    mergedEntryCount += nextTapBip32.size();
    mergedEntryCount += nextMusigParts.size();
    mergedEntryCount += nextUnknown.size();
    if (mergedEntryCount > MAX_PSBT_ENTRIES_PER_MAP) return false;

    hd_keypaths.swap(nextHdKeypaths);
    unknown.swap(nextUnknown);
    if (redeem_script.empty() && !output.redeem_script.empty()) redeem_script = output.redeem_script;
    if (witness_script.empty() && !output.witness_script.empty()) witness_script = output.witness_script;
    if (tap_internal_key.IsNull() && !output.tap_internal_key.IsNull()) tap_internal_key = output.tap_internal_key;
    if (m_tap_tree.empty() && !output.m_tap_tree.empty()) m_tap_tree = output.m_tap_tree;
    m_tap_bip32_paths.swap(nextTapBip32);
    m_musig2_participants.swap(nextMusigParts);
    return true;
}

PartiallySignedTransaction::PartiallySignedTransaction(const CMutableTransaction& tx_in)
    : tx(tx_in), has_tx(true)
{
    for (CTxIn& txin : tx.vin) {
        txin.scriptSig.clear();
        txin.scriptWitness.SetNull();
    }
    inputs.resize(tx.vin.size());
    outputs.resize(tx.vout.size());
}

bool PartiallySignedTransaction::Merge(const PartiallySignedTransaction& psbt)
{
    if (!has_tx || !psbt.has_tx || tx.GetHash() != psbt.tx.GetHash() ||
        inputs.size() != psbt.inputs.size() || outputs.size() != psbt.outputs.size() ||
        inputs.size() != tx.vin.size() || outputs.size() != tx.vout.size() ||
        inputs.size() > 4096 || outputs.size() > 4096) {
        return false;
    }
    std::vector<PSBTInput> mergedInputs = inputs;
    for (size_t i = 0; i < mergedInputs.size(); ++i) {
        if (!mergedInputs[i].Merge(psbt.inputs[i], &tx.vin[i].prevout)) {
            return false;
        }
    }
    std::vector<PSBTOutput> mergedOutputs = outputs;
    for (size_t i = 0; i < mergedOutputs.size(); ++i) {
        if (!mergedOutputs[i].Merge(psbt.outputs[i])) {
            return false;
        }
    }
    std::map<std::vector<unsigned char>, std::vector<unsigned char>> nextUnknown = unknown;
    if (!MergeMapNoConflict(nextUnknown, psbt.unknown)) {
        return false;
    }
    size_t totalUnknown = nextUnknown.size();
    size_t totalEntries = 1 + (m_version > 0 ? 1 : 0) + nextUnknown.size();
    if (totalEntries > MAX_PSBT_ENTRIES_PER_MAP) {
        return false;
    }
    for (const PSBTInput& in : mergedInputs) {
        totalUnknown += in.unknown.size();
        totalEntries += CountPSBTInputEntries(in);
    }
    for (const PSBTOutput& out : mergedOutputs) {
        totalUnknown += out.unknown.size();
        totalEntries += CountPSBTOutputEntries(out);
    }
    if (totalUnknown > MAX_PSBT_UNKNOWN_ENTRIES || totalEntries > MAX_PSBT_TOTAL_ENTRIES) {
        return false;
    }
    inputs.swap(mergedInputs);
    outputs.swap(mergedOutputs);
    unknown.swap(nextUnknown);
    return IsSane();
}

bool PartiallySignedTransaction::IsSane() const
{
    if (!has_tx || inputs.size() != tx.vin.size() || outputs.size() != tx.vout.size()) return false;
    if (inputs.size() > 4096 || outputs.size() > 4096) return false;
    const Consensus::Params& consensus = Params().GetConsensus();
    for (size_t i = 0; i < inputs.size(); ++i) {
        const PSBTInput& in = inputs[i];
        if (!in.IsSane()) return false;
        if (in.has_non_witness_utxo) {
            if (in.non_witness_utxo.GetHash() != tx.vin[i].prevout.hash ||
                tx.vin[i].prevout.n >= in.non_witness_utxo.vout.size() ||
                !consensus.MoneyRange(in.non_witness_utxo.vout[tx.vin[i].prevout.n].nValue)) {
                return false;
            }
        }
    }
    return true;
}

bool PartiallySignedTransaction::GetInputUTXO(CTxOut& utxo, int input_index) const
{
    if (input_index < 0 || static_cast<size_t>(input_index) >= inputs.size()) return false;
    const PSBTInput& input = inputs[input_index];
    if (input.has_non_witness_utxo) {
        const uint32_t prevout_n = tx.vin[input_index].prevout.n;
        if (input.non_witness_utxo.GetHash() != tx.vin[input_index].prevout.hash) return false;
        if (prevout_n >= input.non_witness_utxo.vout.size()) return false;
        const CTxOut& prevOut = input.non_witness_utxo.vout[prevout_n];
        if (!Params().GetConsensus().MoneyRange(prevOut.nValue)) return false;
        utxo = prevOut;
        return true;
    }
    if (input.HasWitnessUtxo()) {
        if (!Params().GetConsensus().MoneyRange(input.witness_utxo.nValue)) return false;
        utxo = input.witness_utxo;
        return true;
    }
    return false;
}

bool DecodeBase64PSBT(PartiallySignedTransaction& psbt, const std::string& base64_tx, std::string& error)
{
    if (base64_tx.find('\0') != std::string::npos) {
        error = "Invalid base64 encoding (embedded NUL)";
        return false;
    }
    if (base64_tx.size() > 10000000) {
        error = "PSBT exceeds maximum size";
        return false;
    }
    bool invalid = false;
    std::vector<unsigned char> raw = DecodeBase64(base64_tx.c_str(), &invalid);
    if (invalid || raw.empty()) {
        error = "Invalid base64 encoding";
        return false;
    }
    try {
        CDataStream ds(raw, SER_NETWORK, PROTOCOL_VERSION);
        ds >> psbt;
        if (!ds.empty()) {
            error = "Trailing data after PSBT";
            return false;
        }
        if (!psbt.IsSane()) {
            error = "PSBT is not sane";
            return false;
        }
    } catch (const std::exception& e) {
        error = std::string("TX decode failed: ") + e.what();
        return false;
    }
    return true;
}

std::string EncodeBase64PSBT(const PartiallySignedTransaction& psbt)
{
    CDataStream ds(SER_NETWORK, PROTOCOL_VERSION);
    ds << psbt;
    return EncodeBase64(reinterpret_cast<const unsigned char*>(&ds[0]), ds.size());
}

namespace {

bool BuildSpentOutputsPrecom(const PartiallySignedTransaction& psbt, const CTransaction& tx_const, PrecomputedTransactionData& txdataOut)
{
    std::vector<CTxOut> spentOutputs(psbt.tx.vin.size());
    for (size_t j = 0; j < psbt.tx.vin.size(); ++j) {
        if (!psbt.GetInputUTXO(spentOutputs[j], static_cast<int>(j))) {
            return false;
        }
    }
    txdataOut.Init(tx_const, std::move(spentOutputs));
    return true;
}

CScript PushAllPSBT(const std::vector<std::vector<unsigned char>>& values)
{
    CScript result;
    for (const auto& v : values) {
        if (v.empty()) {
            result << OP_0;
        } else if (v.size() == 1 && v[0] >= 1 && v[0] <= 16) {
            result << CScript::EncodeOP_N(v[0]);
        } else {
            result << v;
        }
    }
    return result;
}

bool BuildStackForInnerScript(const CScript& scriptPubKey, const PSBTInput& input,
                              std::vector<std::vector<unsigned char>>& outStack,
                              txnouttype& whichType, std::vector<std::vector<unsigned char>>& vSolutions,
                              const TransactionSignatureChecker* checker, SigVersion sigVer)
{
    if (!Solver(scriptPubKey, whichType, vSolutions)) {
        return false;
    }

    switch (whichType) {
    case TX_PUBKEY: {
        if (vSolutions.empty()) return false;
        const CKeyID keyID = CPubKey(vSolutions[0]).GetID();
        const auto it = input.partial_sigs.find(keyID);
        if (it == input.partial_sigs.end() || it->second.second.empty()) return false;
        outStack = {it->second.second};
        return true;
    }

    case TX_PUBKEYHASH:
    case TX_ADAM_COINLOCK:
    case TX_ADAM_POWLOCK:
    case TX_CLTV_TIMELOCK: {
        if (vSolutions.empty() || vSolutions[0].size() != 20) return false;
        const CKeyID keyID = CKeyID(uint160(vSolutions[0]));
        const auto it = input.partial_sigs.find(keyID);
        if (it == input.partial_sigs.end() || it->second.second.empty()) return false;
        outStack = {it->second.second, ToByteVector(it->second.first)};
        return true;
    }

    case TX_MULTISIG: {
        if (vSolutions.size() < 3 || vSolutions.front().empty()) return false;
        const size_t nRequired = vSolutions.front()[0];
        const size_t nPubKeys = vSolutions.size() - 2;
        if (nRequired == 0 || nRequired > nPubKeys) return false;
        std::vector<std::vector<unsigned char>> stack;
        stack.emplace_back(); // OP_0 dummy for CHECKMULTISIG
        size_t nFound = 0;
        for (size_t k = 0; k < nPubKeys && nFound < nRequired; ++k) {
            const CKeyID keyID = CPubKey(vSolutions[k + 1]).GetID();
            const auto it = input.partial_sigs.find(keyID);
            if (it != input.partial_sigs.end() && !it->second.second.empty()) {
                if (checker != nullptr && !checker->CheckSig(it->second.second, vSolutions[k + 1], scriptPubKey, sigVer)) {
                    continue;
                }
                stack.push_back(it->second.second);
                ++nFound;
            }
        }
        if (nFound != nRequired) return false;
        outStack = std::move(stack);
        return true;
    }

    case TX_MESCAL_CONTRACT: {
        if ((scriptPubKey.size() == 36 && scriptPubKey[0] == 33 && scriptPubKey[34] == OP_CHECKSIGVERIFY && scriptPubKey[35] == OP_1) ||
            (scriptPubKey.size() == 68 && scriptPubKey[0] == 65 && scriptPubKey[66] == OP_CHECKSIGVERIFY && scriptPubKey[67] == OP_1)) {
            const CPubKey pubKey(scriptPubKey.begin() + 1, scriptPubKey.begin() + 1 + scriptPubKey[0]);
            if (!pubKey.IsValid()) return false;
            const auto it = input.partial_sigs.find(pubKey.GetID());
            if (it == input.partial_sigs.end() || it->second.second.empty()) return false;
            outStack = {it->second.second};
            return true;
        }
        return false;
    }

    default:
        return false;
    }
}

bool BuildScriptsFromPSBTInput(const CScript& scriptPubKey, const PSBTInput& input,
                               const TransactionSignatureChecker& checker,
                               CScript& outScriptSig, CScriptWitness& outScriptWitness)
{
    outScriptSig.clear();
    outScriptWitness.SetNull();

    txnouttype whichType = TX_NONSTANDARD;
    std::vector<std::vector<unsigned char>> vSolutions;
    if (!Solver(scriptPubKey, whichType, vSolutions)) {
        return false;
    }

    bool fP2SH = false;
    CScript evalScript = scriptPubKey;
    if (whichType == TX_SCRIPTHASH) {
        if (vSolutions.empty() || vSolutions[0].size() != 20 || input.redeem_script.empty()) {
            return false;
        }
        if (Hash160(input.redeem_script.begin(), input.redeem_script.end()) != uint160(vSolutions[0])) {
            return false;
        }
        fP2SH = true;
        evalScript = input.redeem_script;
        if (!Solver(evalScript, whichType, vSolutions) || whichType == TX_SCRIPTHASH) {
            return false;
        }
    }

    if (whichType == TX_WITNESS_V1_TAPROOT) {
        if (fP2SH || input.tap_key_sig.empty()) return false;
        outScriptWitness.stack = {input.tap_key_sig};
        return true;
    }

    if (whichType == TX_WITNESS_V0_KEYHASH) {
        if (vSolutions.empty() || vSolutions[0].size() != 20) return false;
        const CKeyID keyID = CKeyID(uint160(vSolutions[0]));
        const auto it = input.partial_sigs.find(keyID);
        if (it == input.partial_sigs.end() || it->second.second.empty() || !it->second.first.IsCompressed()) {
            return false;
        }
        outScriptWitness.stack = {it->second.second, ToByteVector(it->second.first)};
        if (fP2SH) {
            outScriptSig = CScript() << std::vector<unsigned char>(input.redeem_script.begin(), input.redeem_script.end());
        }
        return true;
    }

    if (whichType == TX_WITNESS_V0_SCRIPTHASH) {
        if (vSolutions.empty() || vSolutions[0].size() != 32 || input.witness_script.empty()) return false;
        uint256 wsHash;
        CSHA256().Write(input.witness_script.data(), input.witness_script.size()).Finalize(wsHash.begin());
        if (wsHash != uint256(vSolutions[0])) return false;

        std::vector<std::vector<unsigned char>> stack;
        txnouttype innerType;
        std::vector<std::vector<unsigned char>> innerSolutions;
        if (!BuildStackForInnerScript(input.witness_script, input, stack, innerType, innerSolutions, &checker, SIGVERSION_WITNESS_V0)) {
            return false;
        }
        stack.emplace_back(input.witness_script.begin(), input.witness_script.end());
        outScriptWitness.stack = std::move(stack);
        if (fP2SH) {
            outScriptSig = CScript() << std::vector<unsigned char>(input.redeem_script.begin(), input.redeem_script.end());
        }
        return true;
    }

    std::vector<std::vector<unsigned char>> stack;
    if (!BuildStackForInnerScript(evalScript, input, stack, whichType, vSolutions, &checker, SIGVERSION_BASE)) {
        return false;
    }
    if (fP2SH) {
        stack.emplace_back(input.redeem_script.begin(), input.redeem_script.end());
    }
    outScriptSig = PushAllPSBT(stack);
    return true;
}

bool IsValidTaprootSighash(int sighash)
{
    if (sighash == 0) return true; // SIGHASH_DEFAULT
    if ((sighash & ~(0x03 | SIGHASH_ANYONECANPAY)) != 0) return false;
    const int base = sighash & (~SIGHASH_ANYONECANPAY);
    return base == SIGHASH_ALL || base == SIGHASH_NONE || base == SIGHASH_SINGLE;
}

bool AggregatePSBTMuSig2KeyPathWithContext(const PartiallySignedTransaction& psbt, size_t index,
                                           const CTransaction& tx_const, const PrecomputedTransactionData& txdata,
                                           std::vector<unsigned char>& sigOut)
{
    sigOut.clear();
    if (index >= psbt.inputs.size()) return false;
    const PSBTInput& input = psbt.inputs[index];
    if (input.m_musig2_participants.empty()) return false;

    CTxOut utxo;
    if (!psbt.GetInputUTXO(utxo, static_cast<int>(index))) return false;
    if (utxo.scriptPubKey.size() != 34 || utxo.scriptPubKey[0] != OP_1 || utxo.scriptPubKey[1] != 32) {
        return false;
    }
    if (!txdata.m_spent_outputs_ready) return false;
    const int useSighash = input.sighash_type;
    if (!IsValidTaprootSighash(useSighash)) return false;

    const CXOnlyPubKey qXOnly(utxo.scriptPubKey.data() + 2, 32);
    uint256 msgHash;
    if (!ComputeTaprootSighash(tx_const, static_cast<unsigned int>(index), useSighash, SIGVERSION_TAPROOT, txdata, msgHash)) {
        return false;
    }
    const uint256* pMerkle = input.m_tap_merkle_root.IsNull() ? nullptr : &input.m_tap_merkle_root;

    for (const auto& kv : input.m_musig2_participants) {
        const CPubKey& aggPk = kv.first;
        const std::vector<CPubKey>& parts = kv.second;
        if (parts.empty()) continue;

        CXOnlyPubKey internalXOnly;
        musig2::KeyAggCache cache;
        if (!musig2::KeyAgg(parts, internalXOnly, cache, /*fSort=*/false)) continue;

        CPubKey derivedAgg;
        if (!musig2::KeyAggGetPubKey(cache, derivedAgg) || derivedAgg != aggPk) continue;

        if (!input.tap_internal_key.IsNull()) {
            const CXOnlyPubKey expectedInternal(input.tap_internal_key.begin(), 32);
            if (expectedInternal != internalXOnly) continue;
        }

        CXOnlyPubKey tweakedQ;
        if (!musig2::ApplyTapTweak(cache, pMerkle, tweakedQ, nullptr) || tweakedQ != qXOnly) {
            continue;
        }

        std::vector<musig2::PubNonce> pubNonces;
        std::vector<musig2::PartialSig> partialSigs;
        pubNonces.reserve(parts.size());
        partialSigs.reserve(parts.size());
        bool haveAll = true;
        for (const CPubKey& partPk : parts) {
            MuSig2SessionKey sk;
            sk.participant_pubkey = partPk;
            sk.agg_pubkey = aggPk;
            sk.has_leaf_hash = false;
            const auto itNonce = input.m_musig2_pubnonces.find(sk);
            const auto itSig = input.m_musig2_partial_sigs.find(sk);
            if (itNonce == input.m_musig2_pubnonces.end() || itNonce->second.size() != musig2::PUBNONCE_SIZE ||
                itSig == input.m_musig2_partial_sigs.end() || itSig->second.size() != musig2::PARTIAL_SIG_SIZE) {
                haveAll = false;
                break;
            }
            musig2::PubNonce pn;
            std::memcpy(pn.data(), itNonce->second.data(), musig2::PUBNONCE_SIZE);
            pubNonces.push_back(pn);
            musig2::PartialSig ps;
            std::memcpy(ps.data(), itSig->second.data(), musig2::PARTIAL_SIG_SIZE);
            partialSigs.push_back(ps);
        }
        if (!haveAll) continue;

        musig2::AggNonce aggNonce;
        if (!musig2::NonceAgg(pubNonces, aggNonce)) continue;
        musig2::Session session;
        if (!musig2::SessionInit(aggNonce, msgHash, cache, session)) continue;

        bool sigsOk = true;
        for (size_t j = 0; j < parts.size(); ++j) {
            if (!musig2::PartialSigVerify(partialSigs[j], pubNonces[j], parts[j], cache, session)) {
                sigsOk = false;
                break;
            }
        }
        if (!sigsOk) continue;

        std::vector<unsigned char> sig64;
        if (!musig2::PartialSigAgg(session, partialSigs, sig64) || sig64.size() != 64) {
            continue;
        }
        if (useSighash != 0) {
            sig64.push_back(static_cast<unsigned char>(useSighash));
        }
        sigOut = std::move(sig64);
        return true;
    }
    return false;
}

void ExtractTapscriptXOnlyPubKeys(const CScript& leafScript, std::vector<CXOnlyPubKey>& keysOut, uint16_t& exactSigLimitOut)
{
    keysOut.clear();
    exactSigLimitOut = 0;

    struct ScriptTok {
        opcodetype op{OP_INVALIDOPCODE};
        std::vector<unsigned char> data;
    };
    std::vector<ScriptTok> tokens;
    CScript::const_iterator pc = leafScript.begin();
    while (pc < leafScript.end()) {
        ScriptTok tok;
        if (!leafScript.GetOp(pc, tok.op, tok.data)) {
            keysOut.clear();
            return;
        }
        tokens.push_back(std::move(tok));
    }

    for (size_t i = 0; i + 1 < tokens.size(); ++i) {
        if (tokens[i].op == 32 && tokens[i].data.size() == 32 &&
            tokens[i + 1].data.empty() &&
            (tokens[i + 1].op == OP_CHECKSIG ||
             tokens[i + 1].op == OP_CHECKSIGADD ||
             tokens[i + 1].op == OP_CHECKSIGVERIFY)) {
            const CXOnlyPubKey pk(tokens[i].data);
            if (pk.IsFullyValid()) {
                keysOut.push_back(pk);
            }
        }
    }

    if (tokens.size() >= 2 &&
        tokens.back().data.empty() &&
        (tokens.back().op == OP_NUMEQUAL || tokens.back().op == OP_GREATERTHANOREQUAL)) {
        const ScriptTok& mTok = tokens[tokens.size() - 2];
        int64_t threshold = 0;
        if (mTok.data.empty() && mTok.op >= OP_1 && mTok.op <= OP_16) {
            threshold = static_cast<int64_t>(mTok.op - OP_1 + 1);
        } else if (!mTok.data.empty() && mTok.data.size() <= 2 &&
                   mTok.op == static_cast<opcodetype>(mTok.data.size())) {
            try {
                threshold = CScriptNum(mTok.data, /*fRequireMinimal=*/true).getint64();
            } catch (const scriptnum_error&) {
                threshold = 0;
            }
        }
        if (threshold >= 1 && static_cast<size_t>(threshold) <= keysOut.size()) {
            exactSigLimitOut = static_cast<uint16_t>(threshold);
        }
    }
}

bool IsAnyoneCanPayTapSig(const std::vector<unsigned char>& sig)
{
    return sig.size() == 65 && (sig.back() & SIGHASH_ANYONECANPAY) != 0;
}

bool IsPreFinalizedTaprootAnyoneCanPayWitness(const CScriptWitness& witness)
{
    if (witness.stack.empty()) {
        return false;
    }
    size_t stackLen = witness.stack.size();
    if (stackLen >= 2 && !witness.stack.back().empty() && witness.stack.back()[0] == 0x50) {
        --stackLen;
    }
    if (stackLen == 1) {
        return IsAnyoneCanPayTapSig(witness.stack[0]);
    }
    if (stackLen >= 3) {
        const std::vector<unsigned char>& leafBytes = witness.stack[stackLen - 2];
        const CScript leafScript(leafBytes.begin(), leafBytes.end());
        std::vector<CXOnlyPubKey> leafKeys;
        uint16_t exactLimit = 0;
        ExtractTapscriptXOnlyPubKeys(leafScript, leafKeys, exactLimit);
        if (leafKeys.empty() || (stackLen - 2) != leafKeys.size()) {
            return false;
        }
        bool anyNonEmpty = false;
        for (size_t i = 0; i < stackLen - 2; ++i) {
            if (!witness.stack[i].empty()) {
                if (!IsAnyoneCanPayTapSig(witness.stack[i])) {
                    return false;
                }
                anyNonEmpty = true;
            }
        }
        return anyNonEmpty;
    }
    return false;
}

bool InputSupportsSingleInputTaprootAnyoneCanPay(const PSBTInput& input)
{
    if (IsAnyoneCanPayTapSig(input.tap_key_sig)) {
        return true;
    }
    if (!input.m_musig2_participants.empty() && input.HasSighashType() &&
        (input.sighash_type & SIGHASH_ANYONECANPAY) != 0) {
        return true;
    }
    if (!input.m_tap_leaf_scripts.empty() && !input.m_tap_script_sigs.empty()) {
        for (const auto& kv : input.m_tap_script_sigs) {
            if (IsAnyoneCanPayTapSig(kv.second)) {
                return true;
            }
        }
    }
    if (IsPreFinalizedTaprootAnyoneCanPayWitness(input.final_script_witness)) {
        return true;
    }
    return false;
}

bool TryFinalizeTaprootInput(const PartiallySignedTransaction& psbt, size_t index, const CTxOut& utxo,
                            const CTransaction& tx_const, const PrecomputedTransactionData& txdata,
                            unsigned int verifyFlags, CScriptWitness& witnessOut,
                            bool fRequireAnyoneCanPay = false)
{
    witnessOut.SetNull();
    const PSBTInput& input = psbt.inputs[index];
    if (utxo.scriptPubKey.size() != 34 || utxo.scriptPubKey[0] != OP_1 || utxo.scriptPubKey[1] != 32) {
        return false;
    }

    // 1. Direct Taproot key-path signature
    if (!input.tap_key_sig.empty() && (!fRequireAnyoneCanPay || IsAnyoneCanPayTapSig(input.tap_key_sig))) {
        witnessOut.stack = {input.tap_key_sig};
        TransactionSignatureChecker checker(&tx_const, static_cast<unsigned int>(index), utxo.nValue, txdata);
        ScriptError serror = SCRIPT_ERR_OK;
        if (VerifyScript(CScript(), utxo.scriptPubKey, &witnessOut, verifyFlags, checker, &serror)) {
            return true;
        }
        witnessOut.SetNull();
    }

    // 2. MuSig2 key-path aggregation
    if (!input.m_musig2_participants.empty() &&
        (!fRequireAnyoneCanPay || (input.HasSighashType() && (input.sighash_type & SIGHASH_ANYONECANPAY) != 0))) {
        std::vector<unsigned char> aggSig;
        if (AggregatePSBTMuSig2KeyPathWithContext(psbt, index, tx_const, txdata, aggSig)) {
            witnessOut.stack = {std::move(aggSig)};
            TransactionSignatureChecker checker(&tx_const, static_cast<unsigned int>(index), utxo.nValue, txdata);
            ScriptError serror = SCRIPT_ERR_OK;
            if (VerifyScript(CScript(), utxo.scriptPubKey, &witnessOut, verifyFlags, checker, &serror)) {
                return true;
            }
            witnessOut.SetNull();
        }
    }

    // 3. Tapscript script-path finalization
    if (!input.m_tap_leaf_scripts.empty() && !input.m_tap_script_sigs.empty() && txdata.m_spent_outputs_ready) {
        const CXOnlyPubKey qXOnly(utxo.scriptPubKey.data() + 2, 32);
        for (const auto& leafKv : input.m_tap_leaf_scripts) {
            const std::vector<unsigned char>& cb = leafKv.first;
            const CScript& leafScript = leafKv.second.first;
            const uint8_t leafVer = leafKv.second.second;
            if (leafVer != 0xc0 || cb.size() < 33 || ((cb.size() - 33) % 32) != 0) {
                continue;
            }
            const uint256 leafHash = ComputeTapLeafHash(leafVer, leafScript);
            const uint256 merkleRoot = DeriveTaprootMerkleRoot(cb, leafHash);
            const CXOnlyPubKey cbInternal(&cb[1], 32);
            const bool parity = (cb[0] & 1) != 0;
            if (!cbInternal.IsFullyValid() || !qXOnly.CheckTapTweak(cbInternal, merkleRoot, parity)) {
                continue;
            }
            if (!input.m_tap_merkle_root.IsNull() && merkleRoot != input.m_tap_merkle_root) {
                continue;
            }

            std::vector<CXOnlyPubKey> leafKeys;
            uint16_t exactLimit = 0;
            ExtractTapscriptXOnlyPubKeys(leafScript, leafKeys, exactLimit);
            if (leafKeys.empty()) {
                continue;
            }

            // Pick verified signatures respecting exact OP_NUMEQUAL / OP_GREATERTHANOREQUAL cap when present
            std::vector<std::vector<unsigned char>> chosenSigs(leafKeys.size());
            uint16_t usedCount = 0;
            for (size_t k = 0; k < leafKeys.size(); ++k) {
                const auto itSig = input.m_tap_script_sigs.find(std::make_pair(leafKeys[k], leafHash));
                if (itSig != input.m_tap_script_sigs.end() && !itSig->second.empty()) {
                    const std::vector<unsigned char>& candSig = itSig->second;
                    if (candSig.size() != 64 && candSig.size() != 65) {
                        continue;
                    }
                    const int candHashType = (candSig.size() == 65) ? static_cast<int>(candSig.back()) : 0;
                    if ((candSig.size() == 65 && candHashType == 0) || !IsValidTaprootSighash(candHashType)) {
                        continue;
                    }
                    if (fRequireAnyoneCanPay && (candHashType & SIGHASH_ANYONECANPAY) == 0) {
                        continue;
                    }
                    uint256 tapscriptSighash;
                    if (!ComputeTaprootSighash(tx_const, static_cast<unsigned int>(index), candHashType, SIGVERSION_TAPSCRIPT, txdata, tapscriptSighash, &leafHash)) {
                        continue;
                    }
                    const std::vector<unsigned char> sig64(candSig.begin(), candSig.begin() + 64);
                    if (!leafKeys[k].VerifySchnorr(tapscriptSighash, sig64)) {
                        continue;
                    }
                    if (exactLimit == 0 || usedCount < exactLimit) {
                        chosenSigs[k] = candSig;
                        ++usedCount;
                    }
                }
            }
            if (usedCount == 0 || (exactLimit > 0 && usedCount != exactLimit)) {
                continue;
            }

            // Tapscript executes keys in forward order, consuming stack top-to-bottom -> push sigs in reverse order
            CScriptWitness candWitness;
            for (size_t k = leafKeys.size(); k-- > 0; ) {
                candWitness.stack.push_back(chosenSigs[k]);
            }
            candWitness.stack.emplace_back(leafScript.begin(), leafScript.end());
            candWitness.stack.push_back(cb);

            TransactionSignatureChecker checker(&tx_const, static_cast<unsigned int>(index), utxo.nValue, txdata);
            ScriptError serror = SCRIPT_ERR_OK;
            if (VerifyScript(CScript(), utxo.scriptPubKey, &candWitness, verifyFlags, checker, &serror)) {
                witnessOut = std::move(candWitness);
                return true;
            }
        }
    }

    return false;
}

bool FinalizePSBTInputWithContext(const PartiallySignedTransaction& psbt, size_t index, SignatureData& sigdata,
                                  const CTransaction& tx_const, const PrecomputedTransactionData& txdata,
                                  bool fRequireAnyoneCanPay = false)
{
    if (index >= psbt.inputs.size()) return false;
    const PSBTInput& input = psbt.inputs[index];
    CTxOut utxo;
    if (!psbt.GetInputUTXO(utxo, static_cast<int>(index))) {
        return false;
    }

    const bool fIsTaproot = (utxo.scriptPubKey.size() == 34 && utxo.scriptPubKey[0] == OP_1 && utxo.scriptPubKey[1] == 32);
    if (fIsTaproot && !txdata.m_spent_outputs_ready) {
        return false;
    }
    const unsigned int verifyFlags = STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_SIGPUSHONLY;
    TransactionSignatureChecker checker(&tx_const, static_cast<unsigned int>(index), utxo.nValue, txdata);

    CScript candidateScriptSig = input.final_script_sig;
    CScriptWitness candidateWitness = input.final_script_witness;
    if (candidateScriptSig.empty() && candidateWitness.IsNull()) {
        if (fIsTaproot) {
            if (!TryFinalizeTaprootInput(psbt, index, utxo, tx_const, txdata, verifyFlags, candidateWitness, fRequireAnyoneCanPay)) {
                return false;
            }
            sigdata.scriptSig.clear();
            sigdata.scriptWitness = candidateWitness;
            return true;
        }
        if (!BuildScriptsFromPSBTInput(utxo.scriptPubKey, input, checker, candidateScriptSig, candidateWitness)) {
            return false;
        }
    }
    if (candidateScriptSig.empty() && candidateWitness.IsNull()) return false;

    if (fIsTaproot && fRequireAnyoneCanPay && !IsPreFinalizedTaprootAnyoneCanPayWitness(candidateWitness)) {
        return false;
    }

    ScriptError serror = SCRIPT_ERR_OK;
    if (!VerifyScript(candidateScriptSig, utxo.scriptPubKey, &candidateWitness, verifyFlags, checker, &serror)) {
        return false;
    }
    sigdata.scriptSig = candidateScriptSig;
    sigdata.scriptWitness = candidateWitness;
    return true;
}

bool LookupXOnlyKeyInStore(const CKeyStore& keystore, const CXOnlyPubKey& xonly, CKey& keyOut)
{
    std::vector<unsigned char> cand(33, 0x02);
    std::memcpy(cand.data() + 1, xonly.begin(), 32);
    if (keystore.GetKey(CPubKey(cand).GetID(), keyOut)) return true;
    cand[0] = 0x03;
    return keystore.GetKey(CPubKey(cand).GetID(), keyOut);
}

} // namespace

bool AggregatePSBTMuSig2KeyPath(const PartiallySignedTransaction& psbt, size_t index, std::vector<unsigned char>& sigOut)
{
    sigOut.clear();
    if (index >= psbt.inputs.size()) return false;
    const CTransaction tx_const(psbt.tx);
    PrecomputedTransactionData txdata(tx_const);
    if (!BuildSpentOutputsPrecom(psbt, tx_const, txdata)) {
        CTxOut utxo;
        if (!psbt.GetInputUTXO(utxo, static_cast<int>(index))) return false;
        const PSBTInput& input = psbt.inputs[index];
        if ((input.sighash_type & SIGHASH_ANYONECANPAY) != 0) {
            std::vector<CTxOut> singleSpent(psbt.tx.vin.size());
            singleSpent[index] = utxo;
            txdata.Init(tx_const, std::move(singleSpent));
        } else {
            return false;
        }
    }
    return AggregatePSBTMuSig2KeyPathWithContext(psbt, index, tx_const, txdata, sigOut);
}

bool FinalizePSBTInput(const PartiallySignedTransaction& psbt, size_t index, SignatureData& sigdata)
{
    if (index >= psbt.inputs.size()) return false;
    const CTransaction tx_const(psbt.tx);
    PrecomputedTransactionData txdata(tx_const);
    bool fRequireAnyoneCanPay = false;
    if (!BuildSpentOutputsPrecom(psbt, tx_const, txdata)) {
        // Fallback single-input precom for ANYONECANPAY Taproot inputs
        CTxOut utxo;
        if (!psbt.GetInputUTXO(utxo, static_cast<int>(index))) return false;
        const PSBTInput& input = psbt.inputs[index];
        const bool fIsTaproot = (utxo.scriptPubKey.size() == 34 && utxo.scriptPubKey[0] == OP_1 && utxo.scriptPubKey[1] == 32);
        if (fIsTaproot && InputSupportsSingleInputTaprootAnyoneCanPay(input)) {
            std::vector<CTxOut> singleSpent(psbt.tx.vin.size());
            singleSpent[index] = utxo;
            txdata.Init(tx_const, std::move(singleSpent));
            fRequireAnyoneCanPay = true;
        }
    }
    return FinalizePSBTInputWithContext(psbt, index, sigdata, tx_const, txdata, fRequireAnyoneCanPay);
}

bool FinalizePSBT(PartiallySignedTransaction& psbt)
{
    if (!psbt.IsSane()) return false;
    const std::vector<PSBTInput> origInputs = psbt.inputs;
    const CTransaction tx_const(psbt.tx);
    PrecomputedTransactionData txdata(tx_const);
    BuildSpentOutputsPrecom(psbt, tx_const, txdata);

    bool complete = true;
    bool anyFinalScriptSig = false;
    for (size_t i = 0; i < psbt.inputs.size(); ++i) {
        SignatureData sigdata;
        const bool ok = txdata.m_spent_outputs_ready
            ? FinalizePSBTInputWithContext(psbt, i, sigdata, tx_const, txdata)
            : FinalizePSBTInput(psbt, i, sigdata);
        if (ok) {
            psbt.inputs[i].final_script_sig = sigdata.scriptSig;
            psbt.inputs[i].final_script_witness = sigdata.scriptWitness;
            if (!sigdata.scriptSig.empty()) {
                anyFinalScriptSig = true;
            }
            psbt.inputs[i].partial_sigs.clear();
            psbt.inputs[i].redeem_script.clear();
            psbt.inputs[i].witness_script.clear();
            psbt.inputs[i].hd_keypaths.clear();
            psbt.inputs[i].sighash_type = 0;
            psbt.inputs[i].has_sighash_type = false;
            psbt.inputs[i].tap_key_sig.clear();
            psbt.inputs[i].tap_internal_key.SetNull();
            psbt.inputs[i].m_tap_script_sigs.clear();
            psbt.inputs[i].m_tap_leaf_scripts.clear();
            psbt.inputs[i].m_tap_bip32_paths.clear();
            psbt.inputs[i].m_tap_merkle_root.SetNull();
            psbt.inputs[i].m_musig2_participants.clear();
            psbt.inputs[i].m_musig2_pubnonces.clear();
            psbt.inputs[i].m_musig2_partial_sigs.clear();
        } else {
            complete = false;
        }
    }
    if (complete && anyFinalScriptSig) {
        CMutableTransaction candMtx = psbt.tx;
        for (size_t i = 0; i < candMtx.vin.size(); ++i) {
            candMtx.vin[i].scriptSig = psbt.inputs[i].final_script_sig;
            candMtx.vin[i].scriptWitness = psbt.inputs[i].final_script_witness;
        }
        const CTransaction candTx(candMtx);
        PrecomputedTransactionData candTxData(candTx);
        const bool haveAll = BuildSpentOutputsPrecom(psbt, candTx, candTxData);
        const unsigned int verifyFlags = STANDARD_SCRIPT_VERIFY_FLAGS | SCRIPT_VERIFY_SIGPUSHONLY;
        for (size_t i = 0; i < psbt.inputs.size(); ++i) {
            CTxOut utxo;
            if (!psbt.GetInputUTXO(utxo, static_cast<int>(i))) {
                psbt.inputs = origInputs;
                return false;
            }
            TransactionSignatureChecker checker(&candTx, static_cast<unsigned int>(i), utxo.nValue, candTxData);
            ScriptError serror = SCRIPT_ERR_OK;
            if (!haveAll && utxo.scriptPubKey.size() == 34 && utxo.scriptPubKey[0] == OP_1 && utxo.scriptPubKey[1] == 32) {
                std::vector<CTxOut> singleSpent(candTx.vin.size());
                singleSpent[i] = utxo;
                PrecomputedTransactionData singleData(candTx);
                singleData.Init(candTx, std::move(singleSpent));
                TransactionSignatureChecker singleChecker(&candTx, static_cast<unsigned int>(i), utxo.nValue, singleData);
                if (!VerifyScript(candTx.vin[i].scriptSig, utxo.scriptPubKey, &candTx.vin[i].scriptWitness, verifyFlags, singleChecker, &serror)) {
                    psbt.inputs = origInputs;
                    return false;
                }
            } else if (!VerifyScript(candTx.vin[i].scriptSig, utxo.scriptPubKey, &candTx.vin[i].scriptWitness, verifyFlags, checker, &serror)) {
                psbt.inputs = origInputs;
                return false;
            }
        }
    }
    return complete;
}

bool FinalizeAndExtractPSBT(PartiallySignedTransaction& psbt, CMutableTransaction& result)
{
    if (!FinalizePSBT(psbt)) return false;
    result = psbt.tx;
    for (size_t i = 0; i < result.vin.size(); ++i) {
        result.vin[i].scriptSig = psbt.inputs[i].final_script_sig;
        result.vin[i].scriptWitness = psbt.inputs[i].final_script_witness;
    }
    return true;
}

bool SignPSBTInput(const CKeyStore& keystore, PartiallySignedTransaction& psbt, size_t index, int sighash, SignatureData* out_sigdata)
{
    if (index >= psbt.inputs.size() || index >= psbt.tx.vin.size()) return false;
    if (!psbt.IsSane()) return false;
    CTxOut utxo;
    if (!psbt.GetInputUTXO(utxo, static_cast<int>(index))) {
        return false;
    }
    PSBTInput& input = psbt.inputs[index];
    int witVer = 0;
    std::vector<unsigned char> witProg;
    const bool fIsWitnessProgram = utxo.scriptPubKey.IsWitnessProgram(witVer, witProg);
    const bool fIsTaproot = (fIsWitnessProgram && witVer == 1 && witProg.size() == 32);
    if (!input.has_non_witness_utxo && !fIsTaproot) {
        // Non-Taproot inputs (including SegWit v0) must provide full non_witness_utxo (BIP-174 / H-7).
        return false;
    }
    if (!input.final_script_sig.empty() || !input.final_script_witness.IsNull()) {
        SignatureData verifySig;
        if (!FinalizePSBTInput(psbt, index, verifySig)) {
            return false;
        }
        if (out_sigdata) *out_sigdata = verifySig;
        return true;
    }

    if (input.HasSighashType() && input.sighash_type != sighash) {
        return false;
    }
    const int use_sighash = sighash;
    if (fIsTaproot) {
        if (!IsValidTaprootSighash(use_sighash)) return false;
    } else {
        const int base = use_sighash & (~SIGHASH_ANYONECANPAY);
        if (use_sighash == 0 || (base != SIGHASH_ALL && base != SIGHASH_NONE && base != SIGHASH_SINGLE)) {
            return false;
        }
    }

    const CTransaction tx_const(psbt.tx);
    PrecomputedTransactionData txdata(tx_const);
    bool haveAllUtxos = BuildSpentOutputsPrecom(psbt, tx_const, txdata);
    if (!haveAllUtxos && fIsTaproot && (use_sighash & SIGHASH_ANYONECANPAY)) {
        std::vector<CTxOut> singleSpent(psbt.tx.vin.size());
        singleSpent[index] = utxo;
        txdata.Init(tx_const, std::move(singleSpent));
    }

    if (fIsTaproot) {
        if (!txdata.m_spent_outputs_ready) return false;
        const CXOnlyPubKey qXOnly(utxo.scriptPubKey.data() + 2, 32);
        TaprootSpendInfo tapInfo;
        const bool haveTapInfo = keystore.GetTaprootSpendInfo(qXOnly, tapInfo);
        if (haveTapInfo) {
            if (input.tap_internal_key.IsNull() && tapInfo.internalPubKey.IsValid()) {
                std::memcpy(input.tap_internal_key.begin(), tapInfo.internalPubKey.begin(), 32);
            }
            if (input.m_tap_merkle_root.IsNull() && tapInfo.hasMerkleRoot) {
                input.m_tap_merkle_root = tapInfo.merkleRoot;
            }
            if (input.m_tap_leaf_scripts.empty() && !tapInfo.tapLeafScripts.empty()) {
                input.m_tap_leaf_scripts = tapInfo.tapLeafScripts;
            }
        }
        const uint256* pMerkle = input.m_tap_merkle_root.IsNull() ? nullptr : &input.m_tap_merkle_root;
        uint256 tapSighash;
        if (!ComputeTaprootSighash(tx_const, static_cast<unsigned int>(index), use_sighash, SIGVERSION_TAPROOT, txdata, tapSighash)) {
            return false;
        }
        std::vector<unsigned char> sigBytes;
        CKey signKey;
        if (!input.tap_internal_key.IsNull()) {
            const CXOnlyPubKey internalXOnly(input.tap_internal_key.begin(), 32);
            const CPubKey tweaked = internalXOnly.CreateTapTweak(pMerkle, nullptr);
            if (tweaked.IsValid() && std::memcmp(tweaked.begin() + 1, qXOnly.begin(), 32) == 0 &&
                LookupXOnlyKeyInStore(keystore, internalXOnly, signKey)) {
                if (!signKey.SignTaprootKeyPath(tapSighash, sigBytes, pMerkle)) {
                    return false;
                }
            }
        }
        if (sigBytes.empty() && LookupXOnlyKeyInStore(keystore, qXOnly, signKey)) {
            if (!signKey.SignSchnorr(tapSighash, sigBytes)) {
                return false;
            }
        }
        if (!sigBytes.empty()) {
            if (use_sighash != 0) {
                sigBytes.push_back(static_cast<unsigned char>(use_sighash));
            }
            input.tap_key_sig = sigBytes;
            SignatureData finSig;
            if (!FinalizePSBTInputWithContext(psbt, index, finSig, tx_const, txdata, !haveAllUtxos)) {
                return false;
            }
            input.final_script_sig = finSig.scriptSig;
            input.final_script_witness = finSig.scriptWitness;
            if (out_sigdata) *out_sigdata = finSig;
            return true;
        }

        // Script-path signing across registered Taproot leaf scripts
        if (!input.m_tap_leaf_scripts.empty()) {
            for (const auto& leafKv : input.m_tap_leaf_scripts) {
                const std::vector<unsigned char>& cb = leafKv.first;
                const CScript& leafScript = leafKv.second.first;
                const uint8_t leafVer = leafKv.second.second;
                if (leafVer != 0xc0 || cb.size() < 33 || ((cb.size() - 33) % 32) != 0) {
                    continue;
                }
                const uint256 leafHash = ComputeTapLeafHash(leafVer, leafScript);
                const uint256 merkleRoot = DeriveTaprootMerkleRoot(cb, leafHash);
                const CXOnlyPubKey cbInternal(&cb[1], 32);
                const bool parity = (cb[0] & 1) != 0;
                if (!cbInternal.IsFullyValid() || !qXOnly.CheckTapTweak(cbInternal, merkleRoot, parity)) {
                    continue;
                }
                if (pMerkle != nullptr && merkleRoot != *pMerkle) {
                    continue;
                }

                std::vector<CXOnlyPubKey> leafKeys;
                uint16_t exactLimit = 0;
                ExtractTapscriptXOnlyPubKeys(leafScript, leafKeys, exactLimit);
                if (leafKeys.empty()) {
                    continue;
                }

                uint256 tapscriptSighash;
                if (!ComputeTaprootSighash(tx_const, static_cast<unsigned int>(index), use_sighash, SIGVERSION_TAPSCRIPT, txdata, tapscriptSighash, &leafHash)) {
                    continue;
                }
                for (const CXOnlyPubKey& pk : leafKeys) {
                    const std::pair<CXOnlyPubKey, uint256> sigKeyPair(pk, leafHash);
                    if (input.m_tap_script_sigs.count(sigKeyPair)) {
                        continue;
                    }
                    CKey leafKey;
                    if (LookupXOnlyKeyInStore(keystore, pk, leafKey)) {
                        std::vector<unsigned char> scriptSigBytes;
                        if (leafKey.SignSchnorr(tapscriptSighash, scriptSigBytes)) {
                            if (use_sighash != 0) {
                                scriptSigBytes.push_back(static_cast<unsigned char>(use_sighash));
                            }
                            input.m_tap_script_sigs[sigKeyPair] = std::move(scriptSigBytes);
                        }
                    }
                }
            }
            SignatureData finSig;
            if (FinalizePSBTInputWithContext(psbt, index, finSig, tx_const, txdata, !haveAllUtxos)) {
                input.final_script_sig = finSig.scriptSig;
                input.final_script_witness = finSig.scriptWitness;
                if (out_sigdata) *out_sigdata = finSig;
                return true;
            }
        }
        return false;
    }

    txnouttype whichType = TX_NONSTANDARD;
    std::vector<std::vector<unsigned char>> vSolutions;
    if (!Solver(utxo.scriptPubKey, whichType, vSolutions)) {
        return false;
    }

    CScript signingScript = utxo.scriptPubKey;
    txnouttype innerType = whichType;
    std::vector<std::vector<unsigned char>> innerSolutions = vSolutions;
    if (whichType == TX_SCRIPTHASH) {
        if (vSolutions.size() != 1 || vSolutions[0].size() != 20) return false;
        if (input.redeem_script.empty()) {
            CScript rs;
            if (keystore.GetCScript(CScriptID(uint160(vSolutions[0])), rs)) {
                input.redeem_script = rs;
            }
        }
        if (input.redeem_script.empty() ||
            Hash160(input.redeem_script.begin(), input.redeem_script.end()) != uint160(vSolutions[0])) {
            return false;
        }
        signingScript = input.redeem_script;
        if (!Solver(signingScript, innerType, innerSolutions) || innerType == TX_SCRIPTHASH ||
            innerType == TX_WITNESS_V1_TAPROOT || innerType == TX_WITNESS_UNKNOWN) {
            return false;
        }
    }

    SigVersion sigVer = SIGVERSION_BASE;
    if (innerType == TX_WITNESS_V0_KEYHASH || innerType == TX_WITNESS_V0_SCRIPTHASH) {
        sigVer = SIGVERSION_WITNESS_V0;
    }

    const TransactionSignatureCreator creator = haveAllUtxos
        ? TransactionSignatureCreator(&keystore, &tx_const, static_cast<unsigned int>(index), utxo.nValue, txdata, use_sighash)
        : TransactionSignatureCreator(&keystore, &tx_const, static_cast<unsigned int>(index), utxo.nValue, use_sighash);

    if (innerType == TX_WITNESS_V0_KEYHASH) {
        if (innerSolutions.size() != 1 || innerSolutions[0].size() != 20) return false;
        const CKeyID kid = CKeyID(uint160(innerSolutions[0]));
        CPubKey pk;
        if (!keystore.GetPubKey(kid, pk) || !pk.IsValid() || !pk.IsCompressed()) return false;
        if (!input.partial_sigs.count(kid) && keystore.HaveKey(kid)) {
            CScript scriptCode = GetScriptForDestination(kid);
            std::vector<unsigned char> vchSig;
            if (creator.CreateSig(vchSig, kid, scriptCode, SIGVERSION_WITNESS_V0) && !vchSig.empty()) {
                input.partial_sigs[kid] = std::make_pair(pk, vchSig);
            }
        }
        SignatureData finSig;
        if (FinalizePSBTInputWithContext(psbt, index, finSig, tx_const, txdata)) {
            input.final_script_sig = finSig.scriptSig;
            input.final_script_witness = finSig.scriptWitness;
            if (out_sigdata) *out_sigdata = finSig;
            return true;
        }
        return false;
    }

    if (innerType == TX_WITNESS_V0_SCRIPTHASH) {
        if (innerSolutions.size() != 1 || innerSolutions[0].size() != 32) return false;
        if (input.witness_script.empty()) {
            CScript ws;
            if (keystore.GetWitnessScript(uint256(innerSolutions[0]), ws)) {
                input.witness_script = ws;
            }
        }
        uint256 wsHash;
        CSHA256().Write(input.witness_script.data(), input.witness_script.size()).Finalize(wsHash.begin());
        if (input.witness_script.empty() || wsHash != uint256(innerSolutions[0])) {
            return false;
        }
        signingScript = input.witness_script;
        if (!Solver(signingScript, innerType, innerSolutions) || innerType == TX_SCRIPTHASH ||
            innerType == TX_WITNESS_V0_KEYHASH || innerType == TX_WITNESS_V0_SCRIPTHASH ||
            innerType == TX_WITNESS_V1_TAPROOT || innerType == TX_WITNESS_UNKNOWN) {
            return false;
        }
    }

    if (innerType == TX_MULTISIG) {
        if (innerSolutions.size() < 3) return false;
        const size_t nPubKeys = innerSolutions.size() - 2;
        for (size_t k = 0; k < nPubKeys; ++k) {
            const CPubKey pk(innerSolutions[k + 1]);
            if (!pk.IsValid()) continue;
            if (sigVer == SIGVERSION_WITNESS_V0 && !pk.IsCompressed()) continue;
            const CKeyID kid = pk.GetID();
            if (input.partial_sigs.count(kid) || !keystore.HaveKey(kid)) continue;
            std::vector<unsigned char> vchSig;
            if (creator.CreateSig(vchSig, kid, signingScript, sigVer) && !vchSig.empty()) {
                input.partial_sigs[kid] = std::make_pair(pk, vchSig);
            }
        }
        SignatureData finSig;
        if (FinalizePSBTInputWithContext(psbt, index, finSig, tx_const, txdata)) {
            input.final_script_sig = finSig.scriptSig;
            input.final_script_witness = finSig.scriptWitness;
            if (out_sigdata) *out_sigdata = finSig;
            return true;
        }
        return false;
    }

    if (sigVer == SIGVERSION_WITNESS_V0) {
        // Single-key P2WSH / P2SH-P2WSH script
        if (innerType == TX_PUBKEY && innerSolutions.size() == 1) {
            const CPubKey pk(innerSolutions[0]);
            if (pk.IsValid() && pk.IsCompressed() && !input.partial_sigs.count(pk.GetID()) && keystore.HaveKey(pk.GetID())) {
                std::vector<unsigned char> vchSig;
                if (creator.CreateSig(vchSig, pk.GetID(), signingScript, SIGVERSION_WITNESS_V0) && !vchSig.empty()) {
                    input.partial_sigs[pk.GetID()] = std::make_pair(pk, vchSig);
                }
            }
        } else if ((innerType == TX_PUBKEYHASH || innerType == TX_ADAM_COINLOCK || innerType == TX_ADAM_POWLOCK || innerType == TX_CLTV_TIMELOCK) &&
                   !innerSolutions.empty() && innerSolutions[0].size() == 20) {
            const CKeyID kid = CKeyID(uint160(innerSolutions[0]));
            CPubKey pk;
            if (keystore.GetPubKey(kid, pk) && pk.IsValid() && pk.IsCompressed() && !input.partial_sigs.count(kid) && keystore.HaveKey(kid)) {
                std::vector<unsigned char> vchSig;
                if (creator.CreateSig(vchSig, kid, signingScript, SIGVERSION_WITNESS_V0) && !vchSig.empty()) {
                    input.partial_sigs[kid] = std::make_pair(pk, vchSig);
                }
            }
        }
        SignatureData finSig;
        if (FinalizePSBTInputWithContext(psbt, index, finSig, tx_const, txdata)) {
            input.final_script_sig = finSig.scriptSig;
            input.final_script_witness = finSig.scriptWitness;
            if (out_sigdata) *out_sigdata = finSig;
            return true;
        }
        return false;
    }

    if (whichType == TX_SCRIPTHASH) {
        SignatureData innerSigdata;
        if (!ProduceSignature(creator, signingScript, innerSigdata)) {
            return false;
        }
        CScript combined = innerSigdata.scriptSig;
        combined << std::vector<unsigned char>(input.redeem_script.begin(), input.redeem_script.end());
        input.final_script_sig = combined;
        SignatureData finSig;
        if (!FinalizePSBTInputWithContext(psbt, index, finSig, tx_const, txdata)) {
            input.final_script_sig.clear();
            return false;
        }
        if (out_sigdata) *out_sigdata = finSig;
        return true;
    }

    SignatureData sigdata;
    if (!ProduceSignature(creator, utxo.scriptPubKey, sigdata) || sigdata.scriptSig.empty()) {
        return false;
    }
    input.final_script_sig = sigdata.scriptSig;
    if (out_sigdata) *out_sigdata = sigdata;
    return true;
}
