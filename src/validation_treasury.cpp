// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "validation_treasury.h"

#include "base58.h"
#include "chain.h"
#include "chainparams.h"
#include "coins.h"
#include "consensus/params.h"
#include "consensus/validation.h"
#include "llmq.h"
#include "main.h"
#include "primitives/block.h"
#include "primitives/transaction.h"
#include "script/interpreter.h"
#include "script/standard.h"
#include "streams.h"
#include "util.h"
#include "utilstrencodings.h"
#include "version.h"

#include <exception>
#include <string>

bool IsMinimalDevFundPush(const std::vector<unsigned char>& data, opcodetype opcode)
{
    if (data.empty()) {
        return opcode == OP_0;
    }
    if (data.size() == 1 && data[0] >= 1 && data[0] <= 16) {
        return opcode == OP_1 + (data[0] - 1);
    }
    if (data.size() == 1 && data[0] == 0x81) {
        return opcode == OP_1NEGATE;
    }
    if (data.size() <= 75) {
        return opcode == data.size();
    }
    if (data.size() <= 255) {
        return opcode == OP_PUSHDATA1;
    }
    if (data.size() <= 65535) {
        return opcode == OP_PUSHDATA2;
    }
    return false;
}

bool ParseStrictDevFundScriptSig(const CScript& scriptSig, std::vector<std::vector<unsigned char>>& vPushesOut)
{
    vPushesOut.clear();
    CScript::const_iterator pc = scriptSig.begin();
    opcodetype opcode;
    std::vector<unsigned char> vch;
    while (pc < scriptSig.end()) {
        if (!scriptSig.GetOp(pc, opcode, vch)) {
            return false;
        }
        if (opcode > OP_PUSHDATA4 || opcode < 0) {
            return false;
        }
        if (!IsMinimalDevFundPush(vch, opcode)) {
            return false;
        }
        vPushesOut.push_back(std::move(vch));
    }
    return pc == scriptSig.end();
}

bool VerifyDeveloperFundInput(const CTransaction& tx,
                              unsigned int nIn,
                              const CScript& prevScriptPubKey,
                              int nSpendHeight,
                              const CBlockIndex* pindexPrev,
                              const CCoinsViewCache& view,
                              CValidationState& state,
                              CScript* pScriptPubKeyOverride,
                              CScript* pScriptSigOverride)
{
    const CTxDestination devFundDest = DecodeDestination(Params().DeveloperFundAddress());
    const CScript devFundCanonicalScript = GetScriptForDestination(devFundDest);
    if (prevScriptPubKey != devFundCanonicalScript) {
        txnouttype type;
        std::vector<CTxDestination> addresses;
        int nRequired;
        if (ExtractDestinations(prevScriptPubKey, type, addresses, nRequired)) {
            for (const auto& addr : addresses) {
                if (EncodeDestination(addr) == Params().DeveloperFundAddress()) {
                    return state.DoS(100, error("VerifyDeveloperFundInput() : non-canonical developer fund script"),
                        REJECT_INVALID, "bad-txns-malformed-quorum-sig");
                }
            }
        }
        return true;
    }

    if (nSpendHeight < Params().GetConsensus().nTreasuryGovernanceStartHeight) {
        return state.DoS(100, error("VerifyDeveloperFundInput() : spending from developer fund before start height is prohibited"),
            REJECT_INVALID, "bad-txns-spend-devfund-early");
    }

    std::vector<std::vector<unsigned char>> vPushes;
    if (!ParseStrictDevFundScriptSig(tx.vin[nIn].scriptSig, vPushes)) {
        return state.DoS(100, error("VerifyDeveloperFundInput() : malformed scriptSig for developer fund spend"),
            REJECT_INVALID, "bad-txns-malformed-quorum-sig");
    }
    if (vPushes.size() < 3) {
        return state.DoS(100, error("VerifyDeveloperFundInput() : missing quorum signature for developer fund spend"),
            REJECT_INVALID, "bad-txns-missing-quorum-sig");
    }
    if (vPushes.size() != 3) {
        return state.DoS(100, error("VerifyDeveloperFundInput() : unexpected push count for developer fund spend"),
            REJECT_INVALID, "bad-txns-malformed-quorum-sig");
    }

    llmq::CQuorumSignature qsig;
    try {
        CDataStream ss(vPushes[2], SER_NETWORK, PROTOCOL_VERSION);
        ss >> qsig;
        if (!ss.empty() || !qsig.IsPopulated()) {
            return state.DoS(100, error("VerifyDeveloperFundInput() : trailing bytes or malformed quorum signature"),
                REJECT_INVALID, "bad-txns-malformed-quorum-sig");
        }
    } catch (const std::exception& e) {
        return state.DoS(100, error("VerifyDeveloperFundInput() : failed to deserialize quorum signature: %s", e.what()),
            REJECT_INVALID, "bad-txns-malformed-quorum-sig");
    }

    const CBlockIndex* pindexPrevSpend = pindexPrev;
    if (!pindexPrevSpend && !view.GetBestBlock().IsNull()) {
        auto itPrevSpend = mapBlockIndex.find(view.GetBestBlock());
        if (itPrevSpend != mapBlockIndex.end()) {
            pindexPrevSpend = itPrevSpend->second;
        }
    }
    llmq::CQuorum quorum = llmq::GetActiveQuorum(nSpendHeight, pindexPrevSpend, &view);

    CMutableTransaction txTmp(tx);
    for (unsigned int idx = 0; idx < txTmp.vin.size(); ++idx) {
        if (txTmp.vin[idx].prevout == tx.vin[nIn].prevout ||
            view.AccessCoin(txTmp.vin[idx].prevout).out.scriptPubKey == devFundCanonicalScript) {
            std::vector<std::vector<unsigned char>> vPushesTmp;
            if (!ParseStrictDevFundScriptSig(txTmp.vin[idx].scriptSig, vPushesTmp) || vPushesTmp.size() != 3) {
                return state.DoS(100, error("VerifyDeveloperFundInput() : malformed co-input scriptSig for developer fund spend"),
                    REJECT_INVALID, "bad-txns-malformed-quorum-sig");
            }
            CScript scriptSigTmp;
            scriptSigTmp << vPushesTmp[0] << vPushesTmp[1];
            txTmp.vin[idx].scriptSig = scriptSigTmp;
        }
    }
    if (!qsig.Verify(txTmp.GetHash(), quorum, pindexPrevSpend, BLSDomain::LLMQ_TREASURY, nSpendHeight)) {
        return state.DoS(100, error("VerifyDeveloperFundInput() : invalid quorum signature for developer fund spend"),
            REJECT_INVALID, "bad-txns-invalid-quorum-sig");
    }

    if (!CheckSignatureEncoding(vPushes[0], SCRIPT_VERIFY_DERSIG | SCRIPT_VERIFY_LOW_S | SCRIPT_VERIFY_STRICTENC, nullptr)) {
        return state.DoS(100, error("VerifyDeveloperFundInput() : non-canonical treasury ECDSA signature for developer fund spend"),
            REJECT_INVALID, "bad-txns-invalid-treasury-sig");
    }

    CPubKey treasuryKey(ParseHex(Params().GetConsensus().strTreasuryPubKey));
    if (!treasuryKey.IsValid()) {
        return state.DoS(100, error("VerifyDeveloperFundInput() : invalid treasury public key"),
            REJECT_INVALID, "bad-txns-invalid-treasury-key");
    }
    if (pScriptPubKeyOverride) {
        *pScriptPubKeyOverride = GetScriptForDestination(treasuryKey.GetID());
    }
    if (pScriptSigOverride) {
        *pScriptSigOverride = (CScript() << vPushes[0] << vPushes[1]);
    }
    return true;
}

bool CheckBlockBurnAddressSpends(const CBlock& block, int nHeight, CValidationState& state)
{
    const Consensus::Params& consensus = Params().GetConsensus();
    if (!consensus.mBurnAddresses.empty()) {
        for (const CTransaction& tx : block.vtx) {
            if (!tx.IsCoinBase()) {
                for (unsigned int i = 0; i < tx.vin.size(); ++i) {
                    uint256 hashBlock;
                    CTransaction txPrev;
                    if (GetTransaction(tx.vin[i].prevout.hash, txPrev, hashBlock, true)) { // get the vin's previous transaction
                        if (tx.vin[i].prevout.n >= txPrev.vout.size()) {
                            return state.DoS(100, false, REJECT_INVALID, "bad-txns-prevout-null");
                        }
                        CTxDestination source;
                        if (ExtractDestination(txPrev.vout[tx.vin[i].prevout.n].scriptPubKey, source)) { // extract the destination of the previous transaction's vout[n]
                            const std::string addr = EncodeDestination(source);
                            if (consensus.mBurnAddresses.find(addr) != consensus.mBurnAddresses.end() &&
                                consensus.mBurnAddresses.at(addr) < nHeight) {
                                return state.DoS(100, error("%s : Burned address %s tried to send a transaction %s (rejecting it).", __func__, addr.c_str(), txPrev.GetHash().ToString().c_str()), REJECT_INVALID, "bad-txns-banned");
                            }
                        }
                    }
                }
            }
        }
    }
    return true;
}
