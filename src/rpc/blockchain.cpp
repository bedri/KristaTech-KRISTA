// Copyright (c) 2010 Satoshi Nakamoto
// Copyright (c) 2009-2014 The Bitcoin developers
// Copyright (c) 2014-2015 The Dash developers
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "adam.h"
#include "base58.h"
#include "blockfilter.h"
#include "checkpoints.h"
#include "clientversion.h"
#include "consensus/tx_verify.h"
#include "consensus/upgrades.h"
#include "crypto/muhash.h"
#include "evo/deterministicmns.h"
#include "evo/rewardledger.h"
#include "index/blockfilterindex.h"
#include "index/coinstatsindex.h"
#include "init.h"
#include "kernel.h"
#include "llmq.h"
#include "main.h"
#include "masternode-payments.h"
#include "policy/policy.h"
#include "rpc/server.h"
#include "script/descriptor.h"
#include "sync.h"
#include "txdb.h"
#include "utxo_snapshot.h"
#include "util.h"
#include "utilmoneystr.h"
#include "utilstrencodings.h"
#include "hash.h"
#include "wallet/wallet.h"

#include <algorithm>
#include <atomic>
#include <limits>
#include <stdint.h>
#include <fstream>
#include <iostream>
#include <univalue.h>
#include <vector>
#include <mutex>
#include <numeric>
#include <condition_variable>

#include <boost/thread/thread.hpp> // boost::thread::interrupt


struct CUpdatedBlock
{
    uint256 hash;
    int height;
};
static std::mutex cs_blockchange;
static std::condition_variable cond_blockchange;
static CUpdatedBlock latestblock;

extern void TxToJSON(const CTransaction& tx, const uint256 hashBlock, UniValue& entry);
void ScriptPubKeyToJSON(const CScript& scriptPubKey, UniValue& out, bool fIncludeHex);

double GetDifficulty(const CBlockIndex* blockindex)
{
    // Floating point number that is a multiple of the minimum difficulty,
    // minimum difficulty = 1.0.
    if (blockindex == NULL) {
        const CBlockIndex* pChainTip = GetChainTip();
        if (!pChainTip)
            return 1.0;
        else
            blockindex = pChainTip;
    }

    int nShift = (blockindex->nBits >> 24) & 0xff;

    double dDiff =
        (double)0x0000ffff / (double)(blockindex->nBits & 0x00ffffff);

    while (nShift < 29) {
        dDiff *= 256.0;
        nShift++;
    }
    while (nShift > 29) {
        dDiff /= 256.0;
        nShift--;
    }

    return dDiff;
}

UniValue blockheaderToJSON(const CBlockIndex* blockindex)
{
    AssertLockHeld(cs_main);
    UniValue result(UniValue::VOBJ);
    result.push_back(Pair("hash", blockindex->GetBlockHash().GetHex()));
    int confirmations = -1;
    // Only report confirmations if the block is on the main chain
    if (chainActive.Contains(blockindex))
        confirmations = chainActive.Height() - blockindex->nHeight + 1;
    result.push_back(Pair("confirmations", confirmations));
    result.push_back(Pair("height", blockindex->nHeight));
    result.push_back(Pair("version", blockindex->nVersion));
    result.push_back(Pair("merkleroot", blockindex->hashMerkleRoot.GetHex()));
    result.push_back(Pair("time", (int64_t)blockindex->nTime));
    result.push_back(Pair("mediantime", (int64_t)blockindex->GetMedianTimePast()));
    result.push_back(Pair("nonce", (uint64_t)blockindex->nNonce));
    result.push_back(Pair("bits", strprintf("%08x", blockindex->nBits)));
    result.push_back(Pair("difficulty", GetDifficulty(blockindex)));
    result.push_back(Pair("chainwork", blockindex->nChainWork.GetHex()));
    result.push_back(Pair("acc_checkpoint", blockindex->nAccumulatorCheckpoint.GetHex()));

    if (blockindex->pprev)
        result.push_back(Pair("previousblockhash", blockindex->pprev->GetBlockHash().GetHex()));
    CBlockIndex *pnext = chainActive.Next(blockindex);
    if (pnext)
        result.push_back(Pair("nextblockhash", pnext->GetBlockHash().GetHex()));
    return result;
}

UniValue blockToJSON(const CBlock& block, const CBlockIndex* blockindex, bool txDetails = false)
{
    AssertLockHeld(cs_main);
    UniValue result(UniValue::VOBJ);
    result.push_back(Pair("hash", block.GetHash().GetHex()));
    int confirmations = -1;
    // Only report confirmations if the block is on the main chain
    if (chainActive.Contains(blockindex))
        confirmations = chainActive.Height() - blockindex->nHeight + 1;
    result.push_back(Pair("confirmations", confirmations));
    result.push_back(Pair("strippedsize", (int)::GetSerializeSize(block, SER_NETWORK, PROTOCOL_VERSION | SERIALIZE_TRANSACTION_NO_WITNESS)));
    result.push_back(Pair("size", (int)::GetSerializeSize(block, SER_NETWORK, PROTOCOL_VERSION)));
    result.push_back(Pair("weight", (int)::GetBlockWeight(block)));
    result.push_back(Pair("height", blockindex->nHeight));
    result.push_back(Pair("version", block.nVersion));
    result.push_back(Pair("merkleroot", block.hashMerkleRoot.GetHex()));
    result.push_back(Pair("acc_checkpoint", block.nAccumulatorCheckpoint.GetHex()));
    UniValue txs(UniValue::VARR);
    for (const CTransaction& tx : block.vtx) {
        if (txDetails) {
            UniValue objTx(UniValue::VOBJ);
            TxToJSON(tx, UINT256_ZERO, objTx);
            txs.push_back(objTx);
        } else
            txs.push_back(tx.GetHash().GetHex());
    }
    result.push_back(Pair("tx", txs));
    result.push_back(Pair("time", block.GetBlockTime()));
    result.push_back(Pair("mediantime", (int64_t)blockindex->GetMedianTimePast()));
    result.push_back(Pair("nonce", (uint64_t)block.nNonce));
    result.push_back(Pair("bits", strprintf("%08x", block.nBits)));
    result.push_back(Pair("difficulty", GetDifficulty(blockindex)));
    result.push_back(Pair("chainwork", blockindex->nChainWork.GetHex()));

    if (blockindex->pprev)
        result.push_back(Pair("previousblockhash", blockindex->pprev->GetBlockHash().GetHex()));
    CBlockIndex* pnext = chainActive.Next(blockindex);
    if (pnext)
        result.push_back(Pair("nextblockhash", pnext->GetBlockHash().GetHex()));

    //////////
    ////////// Coin stake data ////////////////
    /////////
    if (block.IsProofOfStake()) {
        uint256 hashProofOfStakeRet;
        if (!GetStakeKernelHash(hashProofOfStakeRet, block, blockindex->pprev))
            throw JSONRPCError(RPC_INTERNAL_ERROR, "Cannot get proof of stake hash");

        std::string stakeModifier = blockindex->GetStakeModifierV2().GetHex();
        result.push_back(Pair("stakeModifier", stakeModifier));
        result.push_back(Pair("hashProofOfStake", hashProofOfStakeRet.GetHex()));
    }

    result.push_back(Pair("isProofOfStake", block.IsProofOfStake()));
    result.push_back(Pair("isProofOfWork", block.IsProofOfWork()));

    if (block.nVersion >= 12) {
        UniValue miners(UniValue::VARR);
        for (const CPubKey& miner : block.vAdamMiners) {
            miners.push_back(EncodeDestination(miner.GetID()));
        }
        result.push_back(Pair("vAdamMiners", miners));

        UniValue solutions(UniValue::VARR);
        for (const auto& sol : block.vAdamSolutions) {
            solutions.push_back(HexStr(sol.begin(), sol.end()));
        }
        result.push_back(Pair("vAdamSolutions", solutions));

        result.push_back(Pair("vAdamVRFProof", HexStr(block.vAdamVRFProof.begin(), block.vAdamVRFProof.end())));
        result.push_back(Pair("vAdamCoordinatorSig", HexStr(block.vAdamCoordinatorSig.begin(), block.vAdamCoordinatorSig.end())));

        const uint256 adamSeed = (blockindex && blockindex->pprev) ? GetAdamSeed(blockindex->pprev) : uint256();
        const size_t nCommitteeSeats = block.vAdamMiners.size();

        UniValue seatAlgos(UniValue::VARR);
        for (size_t i = 0; i < nCommitteeSeats; ++i) {
            int a1 = 0, a2 = 0, a3 = 0;
            GetAdam3PermutationAlgos(block.hashPrevBlock, block.vAdamMiners[i], a1, a2, a3);
            seatAlgos.push_back(GetAdamPuzzleAlgoName(a1) + "+" + GetAdamPuzzleAlgoName(a2) + "+" + GetAdamPuzzleAlgoName(a3));
        }
        result.push_back(Pair("adamSeatAlgos", seatAlgos));

        std::string strCoordAddr;
        const uint256 hashBlock = block.GetHash();
        if (blockindex && !block.vAdamCoordinatorSig.empty()) {
            CPubKey resolvedCoord;
            if (!adamSeed.IsNull()) {
                std::vector<CPubKey> vExpected;
                CPubKey expectedCoord;
                if (SelectAdamNodes(adamSeed, Params().GetConsensus(), vExpected, expectedCoord, blockindex->nHeight) &&
                    expectedCoord.IsValid() &&
                    VerifyAdamCoordinatorSig(block, expectedCoord, &hashBlock)) {
                    resolvedCoord = expectedCoord;
                }
            }
            if (!resolvedCoord.IsValid()) {
                for (const CPubKey& candKey : block.vAdamMiners) {
                    if (candKey.IsValid() && VerifyAdamCoordinatorSig(block, candKey, &hashBlock)) {
                        resolvedCoord = candKey;
                        break;
                    }
                }
            }
            if (!resolvedCoord.IsValid() && blockindex->nHeight > 0) {
                const std::vector<CPubKey> vPool = GetAdamMinerPool(blockindex->nHeight - 1);
                for (const CPubKey& candKey : vPool) {
                    if (candKey.IsValid() && VerifyAdamCoordinatorSig(block, candKey, &hashBlock)) {
                        resolvedCoord = candKey;
                        break;
                    }
                }
            }
            if (resolvedCoord.IsValid()) {
                strCoordAddr = EncodeDestination(resolvedCoord.GetID());
            } else if (block.IsProofOfWork() && !block.vtx.empty() && !block.vtx[0].vout.empty()) {
                CTxDestination dest;
                if (ExtractDestination(block.vtx[0].vout[0].scriptPubKey, dest)) {
                    strCoordAddr = EncodeDestination(dest);
                }
            }
        }
        result.push_back(Pair("adamCoordinator", strCoordAddr));

        if (block.nVersion >= 12) {
            result.push_back(Pair("vQuorumSig", HexStr(block.vQuorumSig.begin(), block.vQuorumSig.end())));
            if (!block.vQuorumSig.empty() && blockindex) {
                UniValue quorumObj(UniValue::VOBJ);
                int nSignedCount = 0;
                int nQuorumSize = 0;
                int nThreshold = 0;
                bool fQuorumVerified = false;
                UniValue signersArr(UniValue::VARR);
                std::string strFormat = "unknown";
                try {
                    CDataStream ssQ(block.vQuorumSig, SER_NETWORK, PROTOCOL_VERSION);
                    llmq::CQuorumSignature qsig;
                    ssQ >> qsig;
                    nSignedCount = static_cast<int>(qsig.GetSignerCount());
                    strFormat = (qsig.nFormat == llmq::CQuorumSignature::FORMAT_COMPACT_AGG_BLS) ? "compact_bls_v2" : "hybrid_bootstrap_v3";
                    const llmq::CQuorum quorum = llmq::GetActiveQuorum(blockindex->nHeight, blockindex->pprev);
                    if (!quorum.members.empty()) {
                        nQuorumSize = static_cast<int>(quorum.members.size());
                        nThreshold = static_cast<int>(llmq::GetQuorumThreshold(quorum.members.size()));
                        fQuorumVerified = qsig.Verify(blockindex->GetBlockHash(), quorum, blockindex->pprev, BLSDomain::LLMQ_BLOCK, blockindex->nHeight);
                        for (size_t idx : qsig.GetSignerIndices(quorum.members.size())) {
                            if (quorum.members[idx].pubKeyMasternode.IsValid()) {
                                signersArr.push_back(EncodeDestination(quorum.members[idx].pubKeyMasternode.GetID()));
                            }
                        }
                    }
                } catch (...) {
                }
                quorumObj.pushKV("format", strFormat);
                quorumObj.pushKV("bytes", (int)block.vQuorumSig.size());
                quorumObj.pushKV("signedCount", nSignedCount);
                quorumObj.pushKV("quorumSize", nQuorumSize);
                quorumObj.pushKV("threshold", nThreshold);
                quorumObj.pushKV("verified", fQuorumVerified);
                quorumObj.pushKV("signers", signersArr);
                result.push_back(Pair("adamQuorumSigners", quorumObj));
            }

            if (blockindex && blockindex->pprev && block.vtx.size() >= (block.IsProofOfStake() ? 2 : 1)) {
                const CTransaction& txPayee = block.IsProofOfStake() ? block.vtx[1] : block.vtx[0];
                llmq::CQuorumSignature qsigReceipt;
                bool fFoundReceipt = false;
                const bool fReceiptValidSyntax = llmq::ExtractLlmqReceiptFromTx(txPayee, qsigReceipt, fFoundReceipt);
                if (fFoundReceipt) {
                    UniValue receiptObj(UniValue::VOBJ);
                    receiptObj.pushKV("validSyntax", fReceiptValidSyntax);
                    if (fReceiptValidSyntax) {
                        const std::string strFmt = (qsigReceipt.nFormat == llmq::CQuorumSignature::FORMAT_COMPACT_AGG_BLS)
                            ? "compact_bls_v2"
                            : "hybrid_bootstrap_v3";
                        CDataStream ssRec(SER_NETWORK, PROTOCOL_VERSION);
                        ssRec << qsigReceipt;
                        receiptObj.pushKV("format", strFmt);
                        receiptObj.pushKV("signerMask", strprintf("0x%04x", (unsigned int)qsigReceipt.nSignerMask));
                        receiptObj.pushKV("signedCount", (int)qsigReceipt.GetSignerCount());
                        receiptObj.pushKV("bytes", (int)ssRec.size());
                        int nQuorumSize = 0;
                        bool fReceiptVerified = false;
                        UniValue creditedArr(UniValue::VARR);
                        const llmq::CQuorum quorumPrev = llmq::GetActiveQuorum(blockindex->nHeight - 1, blockindex->pprev->pprev);
                        if (!quorumPrev.members.empty()) {
                            nQuorumSize = static_cast<int>(quorumPrev.members.size());
                            fReceiptVerified = qsigReceipt.Verify(blockindex->pprev->GetBlockHash(), quorumPrev, blockindex->pprev->pprev, BLSDomain::LLMQ_BLOCK, blockindex->pprev->nHeight);
                            for (size_t idx : qsigReceipt.GetSignerIndices(quorumPrev.members.size())) {
                                if (quorumPrev.members[idx].pubKeyMasternode.IsValid()) {
                                    creditedArr.push_back(EncodeDestination(quorumPrev.members[idx].pubKeyMasternode.GetID()));
                                }
                            }
                        }
                        receiptObj.pushKV("quorumSize", nQuorumSize);
                        receiptObj.pushKV("verified", fReceiptVerified);
                        receiptObj.pushKV("signers", creditedArr);
                    }
                    result.push_back(Pair("llmqReceipt", receiptObj));
                }
            }

            if (block.vtx.size() >= (block.IsProofOfStake() ? 2 : 1)) {
                const CTransaction& txPayee = block.IsProofOfStake() ? block.vtx[1] : block.vtx[0];
                CAmount nProtocolBurn = 0;
                for (const CTxOut& out : txPayee.vout) {
                    if (IsProtocolBurnScript(out.scriptPubKey) && out.nValue > 0) {
                        nProtocolBurn += out.nValue;
                    }
                }
                if (nProtocolBurn > 0) {
                    result.push_back(Pair("protocolBurn", ValueFromAmount(nProtocolBurn)));
                }
            }
        }

        if (blockindex && rewardledger::IsRewardLedgerActive(blockindex->nHeight)) {
            UniValue ledgerObj(UniValue::VOBJ);
            ledgerObj.pushKV("flushThreshold", ValueFromAmount(rewardledger::GetRewardFlushThreshold(blockindex->nHeight)));

            const bool fHavePrevDip3 = !blockindex->pprev || blockindex->pprev->nHeight == 0 ||
                !deterministicMNManager || deterministicMNManager->HasListForBlock(blockindex->pprev->GetBlockHash());
            CModelDBlockAccounting acct;
            bool fComputedAcct = false;
            if (blockindex->pprev && fHavePrevDip3) {
                fComputedAcct = ComputeBlockRewardLedgerAccounting(
                    block, blockindex->nHeight, blockindex->pprev, nullptr, acct, nullptr, false);
            }
            if (fComputedAcct) {
                ledgerObj.pushKV("creditedTotal", ValueFromAmount(acct.nTotalDeferredCredits));
                UniValue creditsArr(UniValue::VARR);
                for (const auto& item : acct.vCreditedPayments) {
                    UniValue entry(UniValue::VOBJ);
                    CTxDestination dest;
                    if (ExtractDestination(item.first, dest)) {
                        entry.pushKV("address", EncodeDestination(dest));
                    } else {
                        entry.pushKV("scriptPubKey", HexStr(item.first.begin(), item.first.end()));
                    }
                    entry.pushKV("amount", ValueFromAmount(item.second));
                    creditsArr.push_back(entry);
                }
                ledgerObj.pushKV("credits", creditsArr);
            }

            if (block.vtx.size() >= (block.IsProofOfStake() ? 2 : 1)) {
                const CTransaction& txPayee = block.IsProofOfStake() ? block.vtx[1] : block.vtx[0];
                const CAmount nBlockValActual = CMasternode::GetBlockValue(blockindex->nHeight);
                const CAmount nEpochTreas = GetEpochBaseTreasuryPayout(blockindex->nHeight);
                const CScript treasuryScript = GetScriptForDestination(DecodeDestination(Params().DeveloperFundAddress()));
                size_t startIdx = 1;
                if (block.IsProofOfStake()) {
                    startIdx = 2;
                    while (startIdx < txPayee.vout.size() &&
                           txPayee.vout[startIdx].scriptPubKey == txPayee.vout[1].scriptPubKey &&
                           txPayee.vout[startIdx].nValue > nBlockValActual) {
                        ++startIdx;
                    }
                }
                bool fSkippedTreas = false;
                int nFlushedOutputs = 0;
                CAmount nFlushedOutputsTotal = 0;
                for (size_t oi = startIdx; oi < txPayee.vout.size(); ++oi) {
                    const CTxOut& out = txPayee.vout[oi];
                    if (out.scriptPubKey.IsUnspendable()) {
                        continue;
                    }
                    if (!fSkippedTreas && nEpochTreas > 0 && out.scriptPubKey == treasuryScript && out.nValue == nEpochTreas) {
                        fSkippedTreas = true;
                        continue;
                    }
                    ++nFlushedOutputs;
                    nFlushedOutputsTotal += out.nValue;
                }
                ledgerObj.pushKV("flushedOutputs", nFlushedOutputs);
                ledgerObj.pushKV("flushedOutputsTotal", ValueFromAmount(nFlushedOutputsTotal));
            }

            result.push_back(Pair("rewardLedger", ledgerObj));
        }
    }

    return result;
}

UniValue getblockcount(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "getblockcount\n"
            "\nReturns the number of blocks in the longest block chain.\n"

            "\nResult:\n"
            "n    (numeric) The current block count\n"

            "\nExamples:\n" +
            HelpExampleCli("getblockcount", "") + HelpExampleRpc("getblockcount", ""));

    LOCK(cs_main);
    return chainActive.Height();
}

UniValue getbestblockhash(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "getbestblockhash\n"
            "\nReturns the hash of the best (tip) block in the longest block chain.\n"

            "\nResult\n"
            "\"hex\"      (string) the block hash hex encoded\n"

            "\nExamples\n" +
            HelpExampleCli("getbestblockhash", "") + HelpExampleRpc("getbestblockhash", ""));

    LOCK(cs_main);
    if (!chainActive.Tip())
        throw JSONRPCError(RPC_IN_WARMUP, "Chain tip not available");
    return chainActive.Tip()->GetBlockHash().GetHex();
}

void RPCNotifyBlockChange(bool fInitialDownload, const CBlockIndex* pindex)
{
    if(pindex) {
        std::lock_guard<std::mutex> lock(cs_blockchange);
        latestblock.hash = pindex->GetBlockHash();
        latestblock.height = pindex->nHeight;
    }
    cond_blockchange.notify_all();
}

UniValue waitfornewblock(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 1)
        throw std::runtime_error(
            "waitfornewblock ( timeout )\n"
            "\nWaits for a specific new block and returns useful info about it.\n"
            "\nReturns the current block on timeout or exit.\n"

            "\nArguments:\n"
            "1. timeout (int, optional, default=0) Time in milliseconds to wait for a response. 0 indicates no timeout.\n"

            "\nResult:\n"
            "{                           (json object)\n"
            "  \"hash\" : {       (string) The blockhash\n"
            "  \"height\" : {     (int) Block height\n"
            "}\n"

            "\nExamples:\n"
            + HelpExampleCli("waitfornewblock", "1000")
            + HelpExampleRpc("waitfornewblock", "1000")
        );
    int timeout = 0;
    if (request.params.size() > 0)
        timeout = request.params[0].get_int();

    CUpdatedBlock block;
    {
        std::unique_lock<std::mutex> lock(cs_blockchange);
        block = latestblock;
        if(timeout)
            cond_blockchange.wait_for(lock, std::chrono::milliseconds(timeout), [&block]{return latestblock.height != block.height || latestblock.hash != block.hash || !IsRPCRunning(); });
        else
            cond_blockchange.wait(lock, [&block]{return latestblock.height != block.height || latestblock.hash != block.hash || !IsRPCRunning(); });
        block = latestblock;
    }
    UniValue ret(UniValue::VOBJ);
    ret.push_back(Pair("hash", block.hash.GetHex()));
    ret.push_back(Pair("height", block.height));
    return ret;
}

UniValue waitforblock(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "waitforblock blockhash ( timeout )\n"
            "\nWaits for a specific new block and returns useful info about it.\n"
            "\nReturns the current block on timeout or exit.\n"

            "\nArguments:\n"
            "1. \"blockhash\" (required, std::string) Block hash to wait for.\n"
            "2. timeout       (int, optional, default=0) Time in milliseconds to wait for a response. 0 indicates no timeout.\n"

            "\nResult:\n"
            "{                           (json object)\n"
            "  \"hash\" : {       (string) The blockhash\n"
            "  \"height\" : {     (int) Block height\n"
            "}\n"

            "\nExamples:\n"
            + HelpExampleCli("waitforblock", "\"0000000000079f8ef3d2c688c244eb7a4570b24c9ed7b4a8c619eb02596f8862\", 1000")
            + HelpExampleRpc("waitforblock", "\"0000000000079f8ef3d2c688c244eb7a4570b24c9ed7b4a8c619eb02596f8862\", 1000")
        );
    int timeout = 0;

    uint256 hash = uint256S(request.params[0].get_str());

    if (request.params.size() > 1)
        timeout = request.params[1].get_int();

    CUpdatedBlock block;
    {
        std::unique_lock<std::mutex> lock(cs_blockchange);
        if(timeout)
            cond_blockchange.wait_for(lock, std::chrono::milliseconds(timeout), [&hash]{return latestblock.hash == hash || !IsRPCRunning();});
        else
            cond_blockchange.wait(lock, [&hash]{return latestblock.hash == hash || !IsRPCRunning(); });
        block = latestblock;
    }

    UniValue ret(UniValue::VOBJ);
    ret.push_back(Pair("hash", block.hash.GetHex()));
    ret.push_back(Pair("height", block.height));
    return ret;
}

UniValue waitforblockheight(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "waitforblockheight height ( timeout )\n"
            "\nWaits for (at least) block height and returns the height and hash\n"
            "of the current tip.\n"
            "\nReturns the current block on timeout or exit.\n"

            "\nArguments:\n"
            "1. height  (required, int) Block height to wait for (int)\n"
            "2. timeout (int, optional, default=0) Time in milliseconds to wait for a response. 0 indicates no timeout.\n"

            "\nResult:\n"
            "{                           (json object)\n"
            "  \"hash\" : {       (string) The blockhash\n"
            "  \"height\" : {     (int) Block height\n"
            "}\n"

            "\nExamples:\n"
            + HelpExampleCli("waitforblockheight", "\"100\", 1000")
            + HelpExampleRpc("waitforblockheight", "\"100\", 1000")
        );
    int timeout = 0;

    int height = request.params[0].get_int();

    if (request.params.size() > 1)
        timeout = request.params[1].get_int();

    CUpdatedBlock block;
    {
        std::unique_lock<std::mutex> lock(cs_blockchange);
        if(timeout)
            cond_blockchange.wait_for(lock, std::chrono::milliseconds(timeout), [&height]{return latestblock.height >= height || !IsRPCRunning();});
        else
            cond_blockchange.wait(lock, [&height]{return latestblock.height >= height || !IsRPCRunning(); });
        block = latestblock;
    }
    UniValue ret(UniValue::VOBJ);
    ret.push_back(Pair("hash", block.hash.GetHex()));
    ret.push_back(Pair("height", block.height));
    return ret;
}

UniValue getdifficulty(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "getdifficulty\n"
            "\nReturns the proof-of-work difficulty as a multiple of the minimum difficulty.\n"

            "\nResult:\n"
            "n.nnn       (numeric) the proof-of-work difficulty as a multiple of the minimum difficulty.\n"

            "\nExamples:\n" +
            HelpExampleCli("getdifficulty", "") + HelpExampleRpc("getdifficulty", ""));

    LOCK(cs_main);
    return GetDifficulty();
}


UniValue mempoolToJSON(bool fVerbose = false)
{
    if (fVerbose) {
        LOCK(mempool.cs);
        UniValue o(UniValue::VOBJ);
        for (const CTxMemPoolEntry& e : mempool.mapTx) {
            const uint256& hash = e.GetTx().GetHash();
            UniValue info(UniValue::VOBJ);
            info.push_back(Pair("size", (int)e.GetTxSize()));
            info.push_back(Pair("vsize", (int)e.GetTxSize()));
            info.push_back(Pair("weight", (int)GetTransactionWeight(e.GetTx())));
            info.push_back(Pair("wtxid", e.GetTx().GetWitnessHash().ToString()));
            info.push_back(Pair("fee", ValueFromAmount(e.GetFee())));
            info.push_back(Pair("modifiedfee", ValueFromAmount(e.GetModifiedFee())));
            info.push_back(Pair("time", e.GetTime()));
            info.push_back(Pair("height", (int)e.GetHeight()));
            info.push_back(Pair("startingpriority", e.GetPriority(e.GetHeight())));
            info.push_back(Pair("currentpriority", e.GetPriority(chainActive.Height())));
            info.push_back(Pair("descendantcount", e.GetCountWithDescendants()));
            info.push_back(Pair("descendantsize", e.GetSizeWithDescendants()));
            info.push_back(Pair("descendantfees", e.GetFeesWithDescendants()));
            const CTransaction& tx = e.GetTx();
            std::set<std::string> setDepends;
            for (const CTxIn& txin : tx.vin) {
                if (mempool.exists(txin.prevout.hash))
                    setDepends.insert(txin.prevout.hash.ToString());
            }

            UniValue depends(UniValue::VARR);
            for (const std::string& dep : setDepends) {
                depends.push_back(dep);
            }

            info.push_back(Pair("depends", depends));
            o.push_back(Pair(hash.ToString(), info));
        }
        return o;
    } else {
        std::vector<uint256> vtxid;
        mempool.queryHashes(vtxid);

        UniValue a(UniValue::VARR);
        for (const uint256& hash : vtxid)
            a.push_back(hash.ToString());

        return a;
    }
}

UniValue getrawmempool(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 1)
        throw std::runtime_error(
            "getrawmempool ( verbose )\n"
            "\nReturns all transaction ids in memory pool as a json array of string transaction ids.\n"

            "\nArguments:\n"
            "1. verbose           (boolean, optional, default=false) true for a json object, false for array of transaction ids\n"

            "\nResult: (for verbose = false):\n"
            "[                     (json array of string)\n"
            "  \"transactionid\"     (string) The transaction id\n"
            "  ,...\n"
            "]\n"

            "\nResult: (for verbose = true):\n"
            "{                           (json object)\n"
            "  \"transactionid\" : {       (json object)\n"
            "    \"size\" : n,             (numeric) transaction size in bytes\n"
            "    \"fee\" : n,              (numeric) transaction fee in KRISTA\n"
            "    \"modifiedfee\" : n,      (numeric) transaction fee with fee deltas used for mining priority\n"
            "    \"time\" : n,             (numeric) local time transaction entered pool in seconds since 1 Jan 1970 GMT\n"
            "    \"height\" : n,           (numeric) block height when transaction entered pool\n"
            "    \"startingpriority\" : n, (numeric) priority when transaction entered pool\n"
            "    \"currentpriority\" : n,  (numeric) transaction priority now\n"
            "    \"descendantcount\" : n,  (numeric) number of in-mempool descendant transactions (including this one)\n"
            "    \"descendantsize\" : n,   (numeric) size of in-mempool descendants (including this one)\n"
            "    \"descendantfees\" : n,   (numeric) fees of in-mempool descendants (including this one)\n"
            "    \"depends\" : [           (array) unconfirmed transactions used as inputs for this transaction\n"
            "        \"transactionid\",    (string) parent transaction id\n"
            "       ... ]\n"
            "  }, ...\n"
            "]\n"

            "\nExamples\n" +
            HelpExampleCli("getrawmempool", "true") + HelpExampleRpc("getrawmempool", "true"));

    LOCK(cs_main);

    bool fVerbose = false;
    if (request.params.size() > 0)
        fVerbose = request.params[0].get_bool();

    return mempoolToJSON(fVerbose);
}

UniValue getblockhash(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "getblockhash index\n"
            "\nReturns hash of block in best-block-chain at index provided.\n"

            "\nArguments:\n"
            "1. index         (numeric, required) The block index\n"

            "\nResult:\n"
            "\"hash\"         (string) The block hash\n"

            "\nExamples:\n" +
            HelpExampleCli("getblockhash", "1000") + HelpExampleRpc("getblockhash", "1000"));

    LOCK(cs_main);

    int nHeight = request.params[0].get_int();
    if (nHeight < 0 || nHeight > chainActive.Height())
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Block height out of range");

    CBlockIndex* pblockindex = chainActive[nHeight];
    return pblockindex->GetBlockHash().GetHex();
}

UniValue getblock(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "getblock \"hash\" ( verbosity )\n"
            "\nIf verbosity is 0 (or false), returns a string that is serialized, hex-encoded data for block 'hash'.\n"
            "If verbosity is 1 (or true), returns an Object with information about block <hash>.\n"
            "If verbosity is 2, returns an Object with information about block <hash> and information about each transaction.\n"

            "\nArguments:\n"
            "1. \"hash\"          (string, required) The block hash\n"
            "2. verbosity         (numeric or boolean, optional, default=1) 0 for hex-encoded data, 1 for a json object, and 2 for json object with transaction data\n"

            "\nResult (for verbosity = 1):\n"
            "{\n"
            "  \"hash\" : \"hash\",     (string) the block hash (same as provided)\n"
            "  \"confirmations\" : n,   (numeric) The number of confirmations, or -1 if the block is not on the main chain\n"
            "  \"strippedsize\" : n,    (numeric) The block size excluding witness data\n"
            "  \"size\" : n,            (numeric) The block size\n"
            "  \"weight\" : n,          (numeric) The block weight as defined in BIP 141\n"
            "  \"height\" : n,          (numeric) The block height or index\n"
            "  \"version\" : n,         (numeric) The block version\n"
            "  \"merkleroot\" : \"xxxx\", (string) The merkle root\n"
            "  \"tx\" : [               (array of string) The transaction ids\n"
            "     \"transactionid\"     (string) The transaction id\n"
            "     ,...\n"
            "  ],\n"
            "  \"time\" : ttt,          (numeric) The block time in seconds since epoch (Jan 1 1970 GMT)\n"
            "  \"mediantime\" : ttt,    (numeric) The median block time in seconds since epoch (Jan 1 1970 GMT)\n"
            "  \"nonce\" : n,           (numeric) The nonce\n"
            "  \"bits\" : \"1d00ffff\", (string) The bits\n"
            "  \"difficulty\" : x.xxx,  (numeric) The difficulty\n"
            "  \"previousblockhash\" : \"hash\",  (string) The hash of the previous block\n"
            "  \"nextblockhash\" : \"hash\"       (string) The hash of the next block\n"
            "  \"stakeModifier\" : \"xxx\",       (string) Proof of Stake modifier\n"
            "  \"hashProofOfStake\" : \"hash\",   (string) Proof of Stake hash\n"
            "  }\n"
            "}\n"

            "\nResult (for verbose=false):\n"
            "\"data\"             (string) A string that is serialized, hex-encoded data for block 'hash'.\n"

            "\nExamples:\n" +
            HelpExampleCli("getblock", "\"00000000000fd08c2fb661d2fcb0d49abb3a91e5f27082ce64feed3b4dede2e2\"") +
            HelpExampleRpc("getblock", "\"00000000000fd08c2fb661d2fcb0d49abb3a91e5f27082ce64feed3b4dede2e2\""));

    LOCK(cs_main);

    std::string strHash = request.params[0].get_str();
    uint256 hash(uint256S(strHash));

    int verbosity = 1;
    if (request.params.size() > 1 && !request.params[1].isNull()) {
        if (request.params[1].isBool())
            verbosity = request.params[1].get_bool() ? 1 : 0;
        else
            verbosity = request.params[1].get_int();
    }

    if (verbosity < 0 || verbosity > 2)
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Verbosity must be 0, 1, or 2");

    if (mapBlockIndex.count(hash) == 0)
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Block not found");

    CBlock block;
    CBlockIndex* pblockindex = mapBlockIndex[hash];

    if (fHavePruned && !(pblockindex->nStatus & BLOCK_HAVE_DATA) && pblockindex->nTx > 0)
        throw JSONRPCError(RPC_MISC_ERROR, "Block not available (pruned data)");

    if (!ReadBlockFromDisk(block, pblockindex))
        throw JSONRPCError(RPC_INTERNAL_ERROR, "Can't read block from disk");

    if (verbosity == 0) {
        CDataStream ssBlock(SER_NETWORK, PROTOCOL_VERSION);
        ssBlock << block;
        std::string strHex = HexStr(ssBlock.begin(), ssBlock.end());
        return strHex;
    }

    return blockToJSON(block, pblockindex, verbosity >= 2);
}

UniValue getblockheader(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "getblockheader \"hash\" ( verbose )\n"
            "\nIf verbose is false, returns a string that is serialized, hex-encoded data for block 'hash' header.\n"
            "If verbose is true, returns an Object with information about block <hash> header.\n"

            "\nArguments:\n"
            "1. \"hash\"          (string, required) The block hash\n"
            "2. verbose           (boolean, optional, default=true) true for a json object, false for the hex encoded data\n"

            "\nResult (for verbose = true):\n"
            "{\n"
            "  \"version\" : n,         (numeric) The block version\n"
            "  \"previousblockhash\" : \"hash\",  (string) The hash of the previous block\n"
            "  \"merkleroot\" : \"xxxx\", (string) The merkle root\n"
            "  \"time\" : ttt,          (numeric) The block time in seconds since epoch (Jan 1 1970 GMT)\n"
            "  \"mediantime\" : ttt,    (numeric) The median block time in seconds since epoch (Jan 1 1970 GMT)\n"
            "  \"nonce\" : n,           (numeric) The nonce\n"
            "  \"bits\" : \"1d00ffff\", (string) The bits\n"
            "}\n"

            "\nResult (for verbose=false):\n"
            "\"data\"             (string) A string that is serialized, hex-encoded data for block 'hash' header.\n"

            "\nExamples:\n" +
            HelpExampleCli("getblockheader", "\"00000000000fd08c2fb661d2fcb0d49abb3a91e5f27082ce64feed3b4dede2e2\"") +
            HelpExampleRpc("getblockheader", "\"00000000000fd08c2fb661d2fcb0d49abb3a91e5f27082ce64feed3b4dede2e2\""));

    std::string strHash = request.params[0].get_str();
    uint256 hash(uint256S(strHash));

    bool fVerbose = true;
    if (request.params.size() > 1)
        fVerbose = request.params[1].get_bool();

    LOCK(cs_main);

    if (mapBlockIndex.count(hash) == 0)
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Block not found");

    CBlockIndex* pblockindex = mapBlockIndex[hash];

    if (!fVerbose) {
        CDataStream ssBlock(SER_NETWORK, PROTOCOL_VERSION);
        ssBlock << pblockindex->GetBlockHeader();
        std::string strHex = HexStr(ssBlock.begin(), ssBlock.end());
        return strHex;
    }

    return blockheaderToJSON(pblockindex);
}

struct CCoinsStats
{
    int nHeight;
    uint256 hashBlock;
    uint64_t nTransactions;
    uint64_t nTransactionOutputs;
    uint256 hashSerialized;
    uint64_t nDiskSize;
    CAmount nTotalAmount;

    CCoinsStats() : nHeight(0), nTransactions(0), nTransactionOutputs(0), nTotalAmount(0) {}
};

static void ApplyStats(CCoinsStats &stats, CHashWriter& ss, const uint256& hash, const std::map<uint32_t, Coin>& outputs)
{
    assert(!outputs.empty());
    ss << hash;
    const Coin& coin = outputs.begin()->second;
    ss << VARINT(coin.nHeight * 4 + (coin.fCoinBase ? 2 : 0) + (coin.fCoinStake ? 1 : 0));
    stats.nTransactions++;
    for (const auto output : outputs) {
        ss << VARINT(output.first + 1);
        ss << *(const CScriptBase*)(&output.second.out.scriptPubKey);
        ss << VARINT(output.second.out.nValue);
        stats.nTransactionOutputs++;
        stats.nTotalAmount += output.second.out.nValue;
    }
    ss << VARINT(0);
}

//! Calculate statistics about the unspent transaction output set
static bool GetUTXOStats(CCoinsView *view, CCoinsStats &stats)
{
    if (!view) {
        return false;
    }
    const Consensus::Params& consensus = Params().GetConsensus();
    std::unique_ptr<CCoinsViewCursor> pcursor(view->Cursor());
    if (!pcursor) {
        return false;
    }

    CHashWriter ss(SER_GETHASH, PROTOCOL_VERSION);
    stats.hashBlock = pcursor->GetBestBlock();
    {
        LOCK(cs_main);
        auto itBlock = mapBlockIndex.find(stats.hashBlock);
        if (itBlock == mapBlockIndex.end() || !itBlock->second) {
            return false;
        }
        stats.nHeight = itBlock->second->nHeight;
    }
    ss << stats.hashBlock;
    uint256 prevkey;
    std::map<uint32_t, Coin> outputs;
    while (pcursor->Valid()) {
        boost::this_thread::interruption_point();
        COutPoint key;
        Coin coin;
        if (pcursor->GetKey(key) && pcursor->GetValue(coin)) {
            // ----------- burn address scanning -----------
            CTxDestination source;
            if (ExtractDestination(coin.out.scriptPubKey, source)) {
                const std::string addr = EncodeDestination(source);
                if (consensus.mBurnAddresses.find(addr) != consensus.mBurnAddresses.end() &&
                    consensus.mBurnAddresses.at(addr) < stats.nHeight) 
                {
                    pcursor->Next();
                    continue;
                }
            }
            if (!outputs.empty() && key.hash != prevkey) {
                ApplyStats(stats, ss, prevkey, outputs);
                outputs.clear();
            }
            prevkey = key.hash;
            outputs[key.n] = std::move(coin);
        } else {
            return error("%s: unable to read value", __func__);
        }
        pcursor->Next();
    }
    if (!outputs.empty()) {
        ApplyStats(stats, ss, prevkey, outputs);
    }
    stats.hashSerialized = ss.GetHash();
    stats.nDiskSize = view->EstimateSize();
    return true;
}

static std::map<std::string, CAmount> GetBurnStats(CCoinsView* view, bool fWithValues, int nHeight)
{
    std::map<std::string, CAmount> ret;

    const Consensus::Params& consensus = Params().GetConsensus();

    for (const auto &p : consensus.mBurnAddresses ) {
        if(p.second <= nHeight) {
            ret[p.first] = 0;
        }
    }

    if(fWithValues && view) {
        std::unique_ptr<CCoinsViewCursor> pcursor(view->Cursor());
        if (!pcursor) {
            return ret;
        }

        while (pcursor->Valid()) {
            boost::this_thread::interruption_point();
            COutPoint key;
            Coin coin;
            if (pcursor->GetKey(key) && pcursor->GetValue(coin)) {
                CTxDestination source;
                if (ExtractDestination(coin.out.scriptPubKey, source)) {
                    const std::string addr = EncodeDestination(source);
                    if (consensus.mBurnAddresses.find(addr) != consensus.mBurnAddresses.end() &&
                        consensus.mBurnAddresses.at(addr) <= nHeight) {
                        ret[addr] = ret[addr] + coin.out.nValue;
                    }
                }
            } else {
                error("%s: unable to read value", __func__);
            }

            pcursor->Next();
        }
    }

    return ret;
}

UniValue gettxoutsetinfo(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 3)
        throw std::runtime_error(
            "gettxoutsetinfo ( \"hash_type\" hash_or_height use_index )\n"
            "\nReturns statistics about the unspent transaction output set.\n"
            "Note this call may take some time when scanning without coinstatsindex.\n"

            "\nArguments:\n"
            "1. hash_type         (string, optional, default=\"hash_serialized_2\") Hash type: \"hash_serialized_2\", \"muhash\", or \"none\".\n"
            "2. hash_or_height    (string or numeric, optional) Block hash or height (defaults to active tip).\n"
            "3. use_index         (boolean, optional, default=true) Use coinstatsindex if available.\n"

            "\nResult:\n"
            "{\n"
            "  \"height\":n,                    (numeric) The current block height (index)\n"
            "  \"bestblock\": \"hex\",          (string) the best block hash hex\n"
            "  \"txouts\": n,                   (numeric) The number of output transactions\n"
            "  \"bogosize\": n,                 (numeric) Compact database size metric (for muhash/none)\n"
            "  \"hash_serialized_2\": \"hash\", (string) Serialized hash (when hash_type=hash_serialized_2)\n"
            "  \"muhash\": \"hash\",            (string) MuHash3072 digest (when hash_type=muhash)\n"
            "  \"disk_size\": n,                (numeric) The estimated size of the chainstate on disk\n"
            "  \"total_amount\": x.xxx          (numeric) The total amount\n"
            "}\n"

            "\nExamples:\n" +
            HelpExampleCli("gettxoutsetinfo", "") +
            HelpExampleCli("gettxoutsetinfo", "\"muhash\"") +
            HelpExampleRpc("gettxoutsetinfo", "\"muhash\""));

    std::string hashType = "hash_serialized_2";
    if (request.params.size() > 0 && !request.params[0].isNull()) {
        hashType = request.params[0].get_str();
    }
    if (hashType != "hash_serialized_2" && hashType != "muhash" && hashType != "none") {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("'%s' is not a valid hash_type", hashType));
    }

    const bool useIndex = (request.params.size() > 2 && !request.params[2].isNull())
        ? request.params[2].get_bool()
        : true;

    UniValue ret(UniValue::VOBJ);
    LOCK(cs_main);

    const CBlockIndex* pindexTarget = chainActive.Tip();
    if (request.params.size() > 1 && !request.params[1].isNull()) {
        const UniValue& hh = request.params[1];
        if (hh.isNum()) {
            const int h = hh.get_int();
            if (h < 0 || h > chainActive.Height()) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Target block height out of range");
            }
            pindexTarget = chainActive[h];
        } else if (hh.isStr()) {
            const std::string& s = hh.get_str();
            int32_t hParsed = 0;
            if (s.size() == 64 && IsHex(s)) {
                auto mi = mapBlockIndex.find(uint256S(s));
                if (mi == mapBlockIndex.end() || !mi->second || !chainActive.Contains(mi->second)) {
                    throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Block not found in active chain");
                }
                pindexTarget = mi->second;
            } else if (ParseInt32(s, &hParsed) && hParsed >= 0 && hParsed <= chainActive.Height()) {
                pindexTarget = chainActive[hParsed];
            } else {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid hash_or_height parameter");
            }
        } else {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "hash_or_height must be block hash or height");
        }
    }

    if (!pindexTarget) {
        throw JSONRPCError(RPC_MISC_ERROR, "No active blockchain tip");
    }

    const bool fIsTip = (pindexTarget == chainActive.Tip());
    if (!fIsTip && (hashType == "hash_serialized_2" || !useIndex || !g_coinstats_index)) {
        throw JSONRPCError(RPC_MISC_ERROR, "Historical UTXO stats require -coinstatsindex with hash_type 'muhash' or 'none'");
    }

    if (hashType != "hash_serialized_2" && useIndex && g_coinstats_index) {
        CoinStatsEntry entry;
        if (g_coinstats_index->LookupStats(pindexTarget, entry)) {
            ret.pushKV("height", static_cast<int64_t>(pindexTarget->nHeight));
            ret.pushKV("bestblock", pindexTarget->GetBlockHash().GetHex());
            ret.pushKV("txouts", static_cast<int64_t>(entry.txouts));
            ret.pushKV("bogosize", static_cast<int64_t>(entry.bogo_size));
            if (hashType == "muhash") {
                ret.pushKV("muhash", entry.muhash.GetHex());
            }
            ret.pushKV("total_amount", ValueFromAmount(entry.total_amount));
            if (fIsTip && pcoinsTip) {
                ret.pushKV("disk_size", static_cast<int64_t>(pcoinsTip->EstimateSize()));
            }
            return ret;
        }
        if (!fIsTip) {
            throw JSONRPCError(RPC_MISC_ERROR, "CoinStatsIndex entry not found for requested block (index may still be syncing)");
        }
    }

    FlushStateToDisk();

    if (hashType == "hash_serialized_2") {
        CCoinsStats stats;
        if (GetUTXOStats(pcoinsTip, stats)) {
            ret.push_back(Pair("height", (int64_t)stats.nHeight));
            ret.push_back(Pair("bestblock", stats.hashBlock.GetHex()));
            ret.push_back(Pair("transactions", (int64_t)stats.nTransactions));
            ret.push_back(Pair("txouts", (int64_t)stats.nTransactionOutputs));
            ret.push_back(Pair("hash_serialized_2", stats.hashSerialized.GetHex()));
            ret.push_back(Pair("total_amount", ValueFromAmount(stats.nTotalAmount)));
            ret.push_back(Pair("disk_size", stats.nDiskSize));
        }
        return ret;
    }

    // Live MuHash3072 / none UTXO scan matching CoinStatsIndex (exact physical pcoinsTip view).
    if (!pcoinsTip) {
        throw JSONRPCError(RPC_INTERNAL_ERROR, "Coins view unavailable");
    }
    std::unique_ptr<CCoinsViewCursor> pcursor(pcoinsTip->Cursor());
    if (!pcursor) {
        throw JSONRPCError(RPC_INTERNAL_ERROR, "Unable to open chainstate cursor");
    }

    MuHash3072 muhash;
    uint64_t txouts = 0;
    uint64_t bogoSize = 0;
    CAmount totalAmount = 0;
    while (pcursor->Valid()) {
        boost::this_thread::interruption_point();
        COutPoint key;
        Coin coin;
        if (!pcursor->GetKey(key) || !pcursor->GetValue(coin)) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "Unable to read UTXO value");
        }
        if (!coin.IsSpent() && !coin.out.scriptPubKey.IsUnspendable()) {
            ++txouts;
            bogoSize += GetCoinBogoSize(coin.out.scriptPubKey);
            totalAmount += coin.out.nValue;
            if (hashType == "muhash") {
                ApplyCoinToMuHash(muhash, key, coin, /*fInsert=*/true);
            }
        }
        pcursor->Next();
    }

    ret.pushKV("height", static_cast<int64_t>(pindexTarget->nHeight));
    ret.pushKV("bestblock", pindexTarget->GetBlockHash().GetHex());
    ret.pushKV("txouts", static_cast<int64_t>(txouts));
    ret.pushKV("bogosize", static_cast<int64_t>(bogoSize));
    if (hashType == "muhash") {
        ret.pushKV("muhash", muhash.GetHash().GetHex());
    }
    ret.pushKV("total_amount", ValueFromAmount(totalAmount));
    ret.pushKV("disk_size", static_cast<int64_t>(pcoinsTip->EstimateSize()));
    return ret;
}

UniValue gettxout(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 2 || request.params.size() > 3)
        throw std::runtime_error(
            "gettxout \"txid\" n ( includemempool )\n"
            "\nReturns details about an unspent transaction output.\n"

            "\nArguments:\n"
            "1. \"txid\"       (string, required) The transaction id\n"
            "2. n              (numeric, required) vout value\n"
            "3. includemempool  (boolean, optional) Whether to included the mem pool\n"

            "\nResult:\n"
            "{\n"
            "  \"bestblock\" : \"hash\",    (string) the block hash\n"
            "  \"confirmations\" : n,       (numeric) The number of confirmations\n"
            "  \"value\" : x.xxx,           (numeric) The transaction value in KRISTA\n"
            "  \"scriptPubKey\" : {         (json object)\n"
            "     \"asm\" : \"code\",       (string) \n"
            "     \"hex\" : \"hex\",        (string) \n"
            "     \"reqSigs\" : n,          (numeric) Number of required signatures\n"
            "     \"type\" : \"pubkeyhash\", (string) The type, eg pubkeyhash\n"
            "     \"addresses\" : [          (array of string) array of KRISTA addresses\n"
            "     \"KRISTAaddress\"            (string) KRISTA address\n"
            "        ,...\n"
            "     ]\n"
            "  },\n"
            "  \"coinbase\" : true|false   (boolean) Coinbase or not\n"
            "}\n"

            "\nExamples:\n"
            "\nGet unspent transactions\n" +
            HelpExampleCli("listunspent", "") +
            "\nView the details\n" +
            HelpExampleCli("gettxout", "\"txid\" 1") +
            "\nAs a json rpc call\n" +
            HelpExampleRpc("gettxout", "\"txid\", 1"));

    LOCK(cs_main);

    UniValue ret(UniValue::VOBJ);

    std::string strHash = request.params[0].get_str();
    uint256 hash(uint256S(strHash));
    int n = request.params[1].get_int();
    COutPoint out(hash, n);
    bool fMempool = true;
    if (request.params.size() > 2)
        fMempool = request.params[2].get_bool();

    Coin coin;
    if (!pcoinsTip) {
        return NullUniValue;
    }
    if (fMempool) {
        LOCK(mempool.cs);
        CCoinsViewMemPool view(pcoinsTip, mempool);
        if (!view.GetCoin(out, coin) || mempool.isSpent(out)) {// TODO: filtering spent coins should be done by the CCoinsViewMemPool
            return NullUniValue;
        }
    } else {
        if (!pcoinsTip->GetCoin(out, coin)) {
            return NullUniValue;
        }
    }

    BlockMap::iterator it = mapBlockIndex.find(pcoinsTip->GetBestBlock());
    if (it == mapBlockIndex.end() || !it->second) {
        return NullUniValue;
    }
    CBlockIndex* pindex = it->second;
    ret.push_back(Pair("bestblock", pindex->GetBlockHash().GetHex()));
    if (coin.nHeight == MEMPOOL_HEIGHT) {
        ret.push_back(Pair("confirmations", 0));
    } else {
        ret.push_back(Pair("confirmations", (int64_t)(pindex->nHeight - coin.nHeight + 1)));
    }
    ret.push_back(Pair("value", ValueFromAmount(coin.out.nValue)));
    UniValue o(UniValue::VOBJ);
    ScriptPubKeyToJSON(coin.out.scriptPubKey, o, true);
    ret.push_back(Pair("scriptPubKey", o));
    ret.push_back(Pair("coinbase", (bool)coin.fCoinBase));

    return ret;
}

UniValue getburnaddresses(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 1)
        throw std::runtime_error(
            "getburnaddresses ( withvalues )\n"
            "\nReturns burn addresses. When an address is a burn address, it is also rejected from mempool and block inclusion, however a transaction to them is possible.\n"

            "\nArguments:\n"
            "1. withvalues  (boolean, optional) Whether to include address balance. Default = false\n"

            "\nResult:\n"
            "[\n"
            "{\n"
            "  \"address\": xxxxxx,        (string) The burn address\n"
            "  \"amount\": 123.45    (numeric) The balance of the burn address\n"
            "}\n"
            "]\n"

            "\nExamples:\n" +
            HelpExampleCli("getburnaddresses", "") + HelpExampleCli("getburnaddresses", "true") + HelpExampleRpc("getburnaddresses", ""));

    bool fWithValues = false;
    if (request.params.size() > 0)
        fWithValues = request.params[0].get_bool();

    UniValue ret(UniValue::VARR);
    LOCK(cs_main);
    int nHeight = chainActive.Height();
    if (nHeight < 0) return "[]";

    if (fWithValues) FlushStateToDisk();

    for (const auto& kv : GetBurnStats(pcoinsTip, fWithValues, nHeight)) {
        UniValue obj(UniValue::VOBJ);
        obj.push_back(Pair("address", kv.first));
        if (fWithValues) {
            obj.push_back(Pair("amount", ValueFromAmount(kv.second)));
        }
        ret.push_back(obj);
    }

    return ret;
}

UniValue verifychain(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 1)
        throw std::runtime_error(
            "verifychain ( numblocks )\n"
            "\nVerifies blockchain database.\n"

            "\nArguments:\n"
            "1. numblocks    (numeric, optional, default=288, 0=all) The number of blocks to check.\n"

            "\nResult:\n"
            "true|false       (boolean) Verified or not\n"

            "\nExamples:\n" +
            HelpExampleCli("verifychain", "") + HelpExampleRpc("verifychain", ""));

    LOCK(cs_main);

    int nCheckLevel = 4;
    int nCheckDepth = GetArg("-checkblocks", 288);
    if (request.params.size() > 0)
        nCheckDepth = request.params[0].get_int();

    fVerifyingBlocks = true;
    bool fVerified = CVerifyDB().VerifyDB(pcoinsTip, nCheckLevel, nCheckDepth);
    fVerifyingBlocks = false;

    return fVerified;
}

/** Implementation of IsSuperMajority with better feedback */
static UniValue SoftForkMajorityDesc(int version, const CBlockIndex* pindex, const Consensus::Params& consensusParams)
{
    UniValue rv(UniValue::VOBJ);
    Consensus::UpgradeIndex idx;
    switch(version) {
    case 1:
    case 2:
    case 3:
        idx = Consensus::BASE_NETWORK;
        break;
    case 4:
    case 5:
    case 6:
    case 7:
        idx = Consensus::UPGRADE_MODELD;
        break;
    default:
        rv.push_back(Pair("status", false));
        return rv;
    }
    rv.push_back(Pair("status", consensusParams.NetworkUpgradeActive(pindex->nHeight, idx)));
    return rv;
}

static UniValue SoftForkDesc(const std::string &name, int version, const CBlockIndex* pindex)
{
    const Consensus::Params& consensus = Params().GetConsensus();
    UniValue rv(UniValue::VOBJ);
    rv.push_back(Pair("id", name));
    rv.push_back(Pair("version", version));
    rv.push_back(Pair("reject", SoftForkMajorityDesc(version, pindex, consensus)));
    return rv;
}

static UniValue NetworkUpgradeDesc(const Consensus::Params& consensusParams, Consensus::UpgradeIndex idx, int height)
{
    UniValue rv(UniValue::VOBJ);
    auto upgrade = NetworkUpgradeInfo[idx];
    rv.push_back(Pair("activationheight", consensusParams.vUpgrades[idx].nActivationHeight));
    switch (NetworkUpgradeState(height, consensusParams, idx)) {
        case UPGRADE_DISABLED: rv.push_back(Pair("status", "disabled")); break;
        case UPGRADE_PENDING: rv.push_back(Pair("status", "pending")); break;
        case UPGRADE_ACTIVE: rv.push_back(Pair("status", "active")); break;
    }
    rv.push_back(Pair("info", upgrade.strInfo));
    return rv;
}

struct UpgradeDisplayEntry {
    int activationHeight;
    size_t order;
    std::string name;
    UniValue desc;
};

static void HeightGateUpgradePushBack(
        std::vector<UpgradeDisplayEntry>& entries,
        const std::string& name,
        int activationHeight,
        bool isActive,
        const std::string& info)
{
    UniValue rv(UniValue::VOBJ);
    rv.push_back(Pair("activationheight", activationHeight));
    rv.push_back(Pair("status", isActive ? "active" : "pending"));
    rv.push_back(Pair("info", info));
    UpgradeDisplayEntry entry;
    entry.activationHeight = activationHeight;
    entry.order = entries.size();
    entry.name = name;
    entry.desc = rv;
    entries.push_back(entry);
}

void NetworkUpgradeDescPushBack(
        UniValue& networkUpgrades,
        const Consensus::Params& consensusParams,
        Consensus::UpgradeIndex idx,
        int height)
{
    // Network upgrades with an activation height of NO_ACTIVATION_HEIGHT are
    // hidden. This is used when network upgrade implementations are merged
    // without specifying the activation height.
    if (consensusParams.vUpgrades[idx].nActivationHeight != Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT) {
        std::string name = NetworkUpgradeInfo[idx].strName;
        std::replace(name.begin(), name.end(), '_', ' '); // Beautify the name
        networkUpgrades.push_back(Pair(
                name,
                NetworkUpgradeDesc(consensusParams, idx, height)));
    }
}

UniValue getblockchaininfo(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "getblockchaininfo\n"
            "Returns an object containing various state info regarding block chain processing.\n"

            "\nResult:\n"
            "{\n"
            "  \"chain\": \"xxxx\",        (string) current network name as defined in BIP70 (main, test, regtest)\n"
            "  \"blocks\": xxxxxx,         (numeric) the current number of blocks processed in the server\n"
            "  \"headers\": xxxxxx,        (numeric) the current number of headers we have validated\n"
            "  \"bestblockhash\": \"...\", (string) the hash of the currently best block\n"
            "  \"difficulty\": xxxxxx,     (numeric) the current difficulty\n"
            "  \"verificationprogress\": xxxx, (numeric) estimate of verification progress [0..1]\n"
            "  \"chainwork\": \"xxxx\"     (string) total amount of work in active chain, in hexadecimal\n"
            "  \"size_on_disk\": xxxxxx,   (numeric) the estimated size of the block and undo files on disk\n"
            "  \"pruned\": xx,             (boolean) if the blocks are subject to pruning\n"
            "  \"pruneheight\": xxxxxx,    (numeric) lowest-height complete block stored (only present if pruning is enabled)\n"
            "  \"automatic_pruning\": xx,  (boolean) whether automatic pruning is enabled (only present if pruning is enabled)\n"
            "  \"prune_target_size\": xxx, (numeric) the target size used by pruning (only present if automatic pruning is enabled)\n"
            "  \"upgrades\": {                (object) status of network upgrades\n"
            "     \"name\" : {                (string) name of upgrade\n"
            "        \"activationheight\": xxxxxx,  (numeric) block height of activation\n"
            "        \"status\": \"xxxx\",      (string) status of upgrade\n"
            "        \"info\": \"xxxx\",        (string) additional information about upgrade\n"
            "     }, ...\n"
            "}\n"

            "\nExamples:\n" +
            HelpExampleCli("getblockchaininfo", "") + HelpExampleRpc("getblockchaininfo", ""));

    LOCK(cs_main);

    const Consensus::Params& consensusParams = Params().GetConsensus();
    const CBlockIndex* pChainTip = chainActive.Tip();
    int nTipHeight = pChainTip ? pChainTip->nHeight : -1;

    UniValue obj(UniValue::VOBJ);
    obj.push_back(Pair("chain", Params().NetworkIDString()));
    obj.push_back(Pair("blocks", nTipHeight));
    obj.push_back(Pair("headers", pindexBestHeader ? pindexBestHeader->nHeight : -1));
    obj.push_back(Pair("bestblockhash", pChainTip ? pChainTip->GetBlockHash().GetHex() : ""));
    obj.push_back(Pair("difficulty", (double)GetDifficulty()));
    obj.push_back(Pair("verificationprogress", Checkpoints::GuessVerificationProgress(pChainTip)));
    obj.push_back(Pair("chainwork", pChainTip ? pChainTip->nChainWork.GetHex() : ""));
    obj.push_back(Pair("size_on_disk", (int64_t)CalculateCurrentUsage()));
    obj.push_back(Pair("pruned", fHavePruned));
    if (fHavePruned) {
        obj.push_back(Pair("pruneheight", GetPruneHeight()));
        const bool fAutoPrune = fPruneMode && (nPruneTarget >= MIN_DISK_SPACE_FOR_BLOCK_FILES);
        obj.push_back(Pair("automatic_pruning", fAutoPrune));
        if (fAutoPrune) {
            obj.push_back(Pair("prune_target_size", (int64_t)nPruneTarget));
        }
    }
    if (fAssumeUtxoLoaded) {
        obj.push_back(Pair("snapshot_base_height", g_snapshot_base_height));
        obj.push_back(Pair("snapshot_base_hash", g_snapshot_base_hash.GetHex()));
    }
    UniValue upgrades(UniValue::VOBJ);

    if (nTipHeight >= 0) {
        std::vector<UpgradeDisplayEntry> upgradeEntries;
        for (int i = Consensus::BASE_NETWORK + 1; i < (int) Consensus::MAX_NETWORK_UPGRADES; i++) {
            Consensus::UpgradeIndex idx = Consensus::UpgradeIndex(i);
            if (consensusParams.vUpgrades[idx].nActivationHeight != Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT) {
                std::string name = NetworkUpgradeInfo[idx].strName;
                std::replace(name.begin(), name.end(), '_', ' '); // Beautify the name
                UpgradeDisplayEntry entry;
                entry.activationHeight = consensusParams.vUpgrades[idx].nActivationHeight;
                entry.order = upgradeEntries.size();
                entry.name = name;
                entry.desc = NetworkUpgradeDesc(consensusParams, idx, nTipHeight);
                upgradeEntries.push_back(entry);
            }
        }
        if (consensusParams.nAdamQuorumEnforcementHeight >= 0) {
            HeightGateUpgradePushBack(
                upgradeEntries, "ADAM Quorum Enforcement", consensusParams.nAdamQuorumEnforcementHeight,
                nTipHeight > consensusParams.nAdamQuorumEnforcementHeight,
                "ADAM mandatory quorum solution threshold enforcement (active strictly above height)");
        }
        if (consensusParams.nTreasuryGovernanceStartHeight >= 0) {
            HeightGateUpgradePushBack(
                upgradeEntries, "Treasury Governance", consensusParams.nTreasuryGovernanceStartHeight,
                nTipHeight >= consensusParams.nTreasuryGovernanceStartHeight,
                "Developer Treasury governance spending activation (Treasury Key + LLMQ)");
        }
        std::stable_sort(upgradeEntries.begin(), upgradeEntries.end(),
            [](const UpgradeDisplayEntry& a, const UpgradeDisplayEntry& b) {
                if (a.activationHeight != b.activationHeight) {
                    return a.activationHeight < b.activationHeight;
                }
                return a.order < b.order;
            });
        for (const auto& entry : upgradeEntries) {
            upgrades.push_back(Pair(entry.name, entry.desc));
        }
    }

    obj.push_back(Pair("upgrades", upgrades));

    return obj;
}

/** Comparison function for sorting the getchaintips heads.  */
struct CompareBlocksByHeight {
    bool operator()(const CBlockIndex* a, const CBlockIndex* b) const
    {
        /* Make sure that unequal blocks with the same height do not compare
           equal. Use the pointers themselves to make a distinction. */

        if (a->nHeight != b->nHeight)
            return (a->nHeight > b->nHeight);

        return a < b;
    }
};

UniValue getchaintips(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "getchaintips\n"
            "Return information about all known tips in the block tree,"
            " including the main chain as well as orphaned branches.\n"

            "\nResult:\n"
            "[\n"
            "  {\n"
            "    \"height\": xxxx,         (numeric) height of the chain tip\n"
            "    \"hash\": \"xxxx\",         (string) block hash of the tip\n"
            "    \"branchlen\": 0          (numeric) zero for main chain\n"
            "    \"status\": \"active\"      (string) \"active\" for the main chain\n"
            "  },\n"
            "  {\n"
            "    \"height\": xxxx,\n"
            "    \"hash\": \"xxxx\",\n"
            "    \"branchlen\": 1          (numeric) length of branch connecting the tip to the main chain\n"
            "    \"status\": \"xxxx\"        (string) status of the chain (active, valid-fork, valid-headers, headers-only, invalid)\n"
            "  }\n"
            "]\n"

            "Possible values for status:\n"
            "1.  \"invalid\"               This branch contains at least one invalid block\n"
            "2.  \"headers-only\"          Not all blocks for this branch are available, but the headers are valid\n"
            "3.  \"valid-headers\"         All blocks are available for this branch, but they were never fully validated\n"
            "4.  \"valid-fork\"            This branch is not part of the active chain, but is fully validated\n"
            "5.  \"active\"                This is the tip of the active main chain, which is certainly valid\n"

            "\nExamples:\n" +
            HelpExampleCli("getchaintips", "") + HelpExampleRpc("getchaintips", ""));

    LOCK(cs_main);

    /* Build up a list of chain tips.  We start with the list of all
       known blocks, and successively remove blocks that appear as pprev
       of another block.  */
    std::set<const CBlockIndex*, CompareBlocksByHeight> setTips;
    for (const PAIRTYPE(const uint256, CBlockIndex*) & item : mapBlockIndex)
        setTips.insert(item.second);
    for (const PAIRTYPE(const uint256, CBlockIndex*) & item : mapBlockIndex) {
        const CBlockIndex* pprev = item.second->pprev;
        if (pprev)
            setTips.erase(pprev);
    }

    // Always report the currently active tip.
    if (chainActive.Tip()) {
        setTips.insert(chainActive.Tip());
    }

    /* Construct the output array.  */
    UniValue res(UniValue::VARR);
    for (const CBlockIndex* block : setTips) {
        if (!block || !block->phashBlock) continue;
        const CBlockIndex* pfork = chainActive.FindFork(block);
        if (!pfork) continue;
        UniValue obj(UniValue::VOBJ);
        obj.push_back(Pair("height", block->nHeight));
        obj.push_back(Pair("hash", block->phashBlock->GetHex()));

        const int branchLen = block->nHeight - pfork->nHeight;
        obj.push_back(Pair("branchlen", branchLen));

        std::string status;
        if (chainActive.Contains(block)) {
            // This block is part of the currently active chain.
            status = "active";
        } else if (block->nStatus & BLOCK_FAILED_MASK) {
            // This block or one of its ancestors is invalid.
            status = "invalid";
        } else if (block->nChainTx == 0) {
            // This block cannot be connected because full block data for it or one of its parents is missing.
            status = "headers-only";
        } else if (block->IsValid(BLOCK_VALID_SCRIPTS)) {
            // This block is fully validated, but no longer part of the active chain. It was probably the active block once, but was reorganized.
            status = "valid-fork";
        } else if (block->IsValid(BLOCK_VALID_TREE)) {
            // The headers for this block are valid, but it has not been validated. It was probably never part of the most-work chain.
            status = "valid-headers";
        } else {
            // No clue.
            status = "unknown";
        }
        obj.push_back(Pair("status", status));

        res.push_back(obj);
    }

    return res;
}

UniValue getfeeinfo(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "getfeeinfo blocks\n"
            "\nReturns details of transaction fees over the last n blocks.\n"

            "\nArguments:\n"
            "1. blocks     (int, required) the number of blocks to get transaction data from\n"

            "\nResult:\n"
            "{\n"
            "  \"txcount\": xxxxx                (numeric) Current tx count\n"
            "  \"txbytes\": xxxxx                (numeric) Sum of all tx sizes\n"
            "  \"ttlfee\": xxxxx                 (numeric) Sum of all fees\n"
            "  \"feeperkb\": xxxxx               (numeric) Average fee per kb over the block range\n"
            "  \"rec_highpriorityfee_perkb\": xxxxx    (numeric) Recommended fee per kb to use for a high priority tx\n"
            "}\n"

            "\nExamples:\n" +
            HelpExampleCli("getfeeinfo", "5") + HelpExampleRpc("getfeeinfo", "5"));

    int nBlocks = request.params[0].get_int();
    if (nBlocks <= 0)
        throw JSONRPCError(RPC_INVALID_PARAMETER, "invalid number of blocks");
    int nBestHeight;
    {
        LOCK(cs_main);
        nBestHeight = chainActive.Height();
    }
    const int64_t nStartHeight64 = static_cast<int64_t>(nBestHeight) - static_cast<int64_t>(nBlocks);
    if (nStartHeight64 <= 0 || nStartHeight64 > std::numeric_limits<int>::max())
        throw JSONRPCError(RPC_INVALID_PARAMETER, "invalid start height");
    const int nStartHeight = static_cast<int>(nStartHeight64);

    JSONRPCRequest newRequest;
    UniValue newParams(UniValue::VARR);
    newParams.push_back(UniValue(nStartHeight));
    newParams.push_back(UniValue(nBlocks));
    newParams.push_back(UniValue(true));    // fFeeOnly
    newRequest.params = newParams;

    return getblockindexstats(newRequest);
}

UniValue mempoolInfoToJSON()
{
    UniValue ret(UniValue::VOBJ);
    ret.push_back(Pair("size", (int64_t) mempool.size()));
    ret.push_back(Pair("bytes", (int64_t) mempool.GetTotalTxSize()));
    ret.push_back(Pair("usage", (int64_t) mempool.DynamicMemoryUsage()));

    return ret;
}

UniValue getmempoolinfo(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "getmempoolinfo\n"
            "\nReturns details on the active state of the TX memory pool.\n"

            "\nResult:\n"
            "{\n"
            "  \"size\": xxxxx                (numeric) Current tx count\n"
            "  \"bytes\": xxxxx               (numeric) Sum of all tx sizes\n"
            "  \"usage\": xxxxx               (numeric) Total memory usage for the mempool\n"
            "}\n"

            "\nExamples:\n" +
            HelpExampleCli("getmempoolinfo", "") + HelpExampleRpc("getmempoolinfo", ""));

    return mempoolInfoToJSON();
}

UniValue savemempool(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "savemempool\n"
            "\nDumps the mempool to disk. It will fail until the previous dump is fully loaded.\n"

            "\nResult:\n"
            "{\n"
            "  \"filename\": \"...\"   (string) Path to the written mempool.dat file\n"
            "}\n"

            "\nExamples:\n" +
            HelpExampleCli("savemempool", "") + HelpExampleRpc("savemempool", ""));

    if (!mempool.IsLoaded()) {
        throw JSONRPCError(RPC_MISC_ERROR, "The mempool was not loaded yet");
    }

    const fs::path dumpPath = GetDataDir() / "mempool.dat";
    if (!DumpMempool(::mempool, dumpPath)) {
        throw JSONRPCError(RPC_MISC_ERROR, "Unable to dump mempool to disk");
    }

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("filename", dumpPath.string());
    return ret;
}

UniValue invalidateblock(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "invalidateblock \"hash\"\n"
            "\nPermanently marks a block as invalid, as if it violated a consensus rule.\n"

            "\nArguments:\n"
            "1. hash   (string, required) the hash of the block to mark as invalid\n"

            "\nExamples:\n" +
            HelpExampleCli("invalidateblock", "\"blockhash\"") + HelpExampleRpc("invalidateblock", "\"blockhash\""));

    std::string strHash = request.params[0].get_str();
    uint256 hash(uint256S(strHash));
    CValidationState state;

    {
        LOCK(cs_main);
        LOCK(cs_main);

    if (mapBlockIndex.count(hash) == 0)
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Block not found");

        CBlockIndex* pblockindex = mapBlockIndex[hash];
        InvalidateBlock(state, pblockindex);
    }

    if (state.IsValid()) {
        ActivateBestChain(state, nullptr, false, g_connman.get());
    }

    if (!state.IsValid()) {
        throw JSONRPCError(RPC_DATABASE_ERROR, state.GetRejectReason());
    }

    return NullUniValue;
}

UniValue reconsiderblock(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "reconsiderblock \"hash\"\n"
            "\nRemoves invalidity status of a block and its descendants, reconsider them for activation.\n"
            "This can be used to undo the effects of invalidateblock.\n"

            "\nArguments:\n"
            "1. hash   (string, required) the hash of the block to reconsider\n"

            "\nExamples:\n" +
            HelpExampleCli("reconsiderblock", "\"blockhash\"") + HelpExampleRpc("reconsiderblock", "\"blockhash\""));

    std::string strHash = request.params[0].get_str();
    uint256 hash(uint256S(strHash));
    CValidationState state;

    {
        LOCK(cs_main);
        LOCK(cs_main);

    if (mapBlockIndex.count(hash) == 0)
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Block not found");

        CBlockIndex* pblockindex = mapBlockIndex[hash];
        ReconsiderBlock(state, pblockindex);
    }

    if (state.IsValid()) {
        ActivateBestChain(state, nullptr, false, g_connman.get());
    }

    if (!state.IsValid()) {
        throw JSONRPCError(RPC_DATABASE_ERROR, state.GetRejectReason());
    }

    return NullUniValue;
}

void validaterange(const UniValue& params, int& heightStart, int& heightEnd, int minHeightStart)
{
    if (params.size() < 2) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Not enough parameters in validaterange");
    }

    int nBestHeight;
    {
        LOCK(cs_main);
        nBestHeight = chainActive.Height();
    }

    if (!params[0].isNum() || !params[1].isNum()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid parameter type: height and range must be integers.");
    }

    heightStart = params[0].get_int();
    if (heightStart < 0 || heightStart > nBestHeight) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Invalid starting block (%d). Out of range.", heightStart));
    }

    const int64_t range = params[1].get_int64();
    if (range < 1) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid block range. Must be strictly positive.");
    }
    if (range > 10000) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid block range. Maximum allowed range is 10000.");
    }

    const int64_t end64 = static_cast<int64_t>(heightStart) + range - 1;
    if (end64 > nBestHeight) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Invalid ending block (%lld). Out of range.", static_cast<long long>(end64)));
    }
    heightEnd = static_cast<int>(end64);

    if (heightStart < minHeightStart && heightEnd >= minHeightStart) {
        heightStart = minHeightStart;
    }
}

UniValue getblockindexstats(const JSONRPCRequest& request) {
    if (request.fHelp || request.params.size() < 2 || request.params.size() > 3)
        throw std::runtime_error(
                "getblockindexstats height range ( fFeeOnly )\n"
                "\nReturns aggregated BlockIndex data for blocks "
                "\n[height, height+1, height+2, ..., height+range-1]\n"

                "\nArguments:\n"
                "1. height             (numeric, required) block height where the search starts.\n"
                "2. range              (numeric, required) number of blocks to include.\n"
                "3. fFeeOnly           (boolean, optional, default=False) return only fee info.\n"

                "\nResult:\n"
                "{\n"
                "  \"first_block\": \"x\"            (integer) First counted block\n"
                "  \"last_block\": \"x\"             (integer) Last counted block\n"
                "  \"txcount\": xxxxx                (numeric) tx count (excluding coinbase/coinstake)\n"
                "  \"txcount_all\": xxxxx            (numeric) tx count (including coinbase/coinstake)\n"
                "  \"txbytes\": xxxxx                (numeric) Sum of the size of all txes over block range\n"
                "  \"ttlfee\": xxxxx                 (numeric) Sum of the fee amount of all txes over block range\n"
                "  \"feeperkb\": xxxxx               (numeric) Average fee per kb\n"
                "}\n"

                "\nExamples:\n" +
                HelpExampleCli("getblockindexstats", "1200000 1000") +
                HelpExampleRpc("getblockindexstats", "1200000, 1000"));

    int heightStart, heightEnd;
    validaterange(request.params, heightStart, heightEnd);
    // return object
    UniValue ret(UniValue::VOBJ);
    ret.push_back(Pair("Starting block", heightStart));
    ret.push_back(Pair("Ending block", heightEnd));

    bool fFeeOnly = false;
    if (request.params.size() > 2) {
        fFeeOnly = request.params[2].get_bool();
    }

    CAmount nFees = 0;
    int64_t nBytes = 0;
    int64_t nTxCount = 0;
    int64_t nTxCount_all = 0;

    CBlockIndex* pindex = nullptr;
    {
        LOCK(cs_main);
        pindex = chainActive[heightStart];
    }

    if (!pindex)
        throw JSONRPCError(RPC_INVALID_PARAMETER, "invalid block height");

    while (pindex != nullptr) {
        CBlock block;
        if (!ReadBlockFromDisk(block, pindex)) {
            throw JSONRPCError(RPC_DATABASE_ERROR, "failed to read block from disk");
        }

        const int ntx = block.vtx.size();
        nTxCount_all += ntx;
        nTxCount = block.IsProofOfStake() ? nTxCount + ntx - 2 : nTxCount + ntx - 1;

        // loop through each tx in block and save size and fee
        for (const CTransaction& tx : block.vtx) {
            if (tx.IsCoinBase() || tx.IsCoinStake())
                continue;

            if (IsZeroCoinPoWTransaction(tx)) {
                nBytes += GetSerializeSize(tx, SER_NETWORK, CLIENT_VERSION);
                continue;
            }

            CAmount nValueIn = 0;
            CAmount nValueOut = 0;

            // fetch input value from prevouts and count spends
            for (unsigned int j = 0; j < tx.vin.size(); j++) {

                COutPoint prevout = tx.vin[j].prevout;
                CTransaction txPrev;
                uint256 hashBlock;
                if(!GetTransaction(prevout.hash, txPrev, hashBlock, true))
                    throw JSONRPCError(RPC_DATABASE_ERROR, "failed to read tx from disk");
                if (prevout.n >= txPrev.vout.size())
                    throw JSONRPCError(RPC_DATABASE_ERROR, "previous output index out of range");
                nValueIn += txPrev.vout[prevout.n].nValue;
            }

            // sum output values in nValueOut
            for (unsigned int j = 0; j < tx.vout.size(); j++) {
                nValueOut += tx.vout[j].nValue;
            }

            // update sums
            nFees += nValueIn - nValueOut;
            nBytes += GetSerializeSize(tx, SER_NETWORK, CLIENT_VERSION);

        }

        if (pindex->nHeight < heightEnd) {
            LOCK(cs_main);
            pindex = chainActive.Next(pindex);
        } else {
            break;
        }
    }

    // get fee rate
    CFeeRate nFeeRate = CFeeRate(nFees, nBytes);

    // return UniValue object
    ret.push_back(Pair("txcount", (int64_t)nTxCount));
    ret.push_back(Pair("txcount_all", (int64_t)nTxCount_all));
    ret.push_back(Pair("txbytes", (int64_t)nBytes));
    ret.push_back(Pair("ttlfee", FormatMoney(nFees)));
    ret.push_back(Pair("feeperkb", FormatMoney(nFeeRate.GetFeePerK())));

    return ret;

}

UniValue getrewardledgerinfo(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "getrewardledgerinfo\n"
            "\nReturns global state and parameters of the KTIP-0015 deterministic accrued reward ledger.\n"
            "\nResult:\n"
            "{\n"
            "  \"active\": true|false,                  (boolean) whether Reward Ledger (active from Block 1) is active at the chain tip\n"
            "  \"activationHeight\": n,                 (numeric) upgrade activation height (1)\n"
            "  \"tipHeight\": n,                        (numeric) last block height committed to rewarddb (-1 if not active)\n"
            "  \"tipBlockHash\": \"hash\",              (string) last block hash committed to rewarddb\n"
            "  \"flushThreshold\": x.xxxx,              (numeric) current emission-scaled auto-flush threshold in KRISTA\n"
            "  \"flushFloor\": x.xxxx,                  (numeric) minimum floor threshold in KRISTA\n"
            "  \"inactivityFlushBlocks\": n,            (numeric) blocks of inactivity before spendable balance auto-flushes\n"
            "  \"minInactivityFlush\": x.xxxx,          (numeric) minimum balance eligible for inactivity auto-flush\n"
            "  \"dustPruneBlocks\": n,                  (numeric) blocks of inactivity before sub-dust balances burn\n"
            "  \"maxFlushesPerBlock\": n,               (numeric) maximum auto-flush outputs per block\n"
            "  \"accountCount\": n,                     (numeric) number of scripts with non-zero accrued balance\n"
            "  \"totalAccrued\": x.xxxx,                (numeric) total accrued KRISTA awaiting flush across all accounts\n"
            "  \"pendingThresholdQueue\": n,            (numeric) accounts ready for threshold auto-flush\n"
            "  \"pendingInactivityQueue\": n            (numeric) accounts ready for inactivity auto-flush\n"
            "}\n"
            "\nExamples:\n" +
            HelpExampleCli("getrewardledgerinfo", "") + HelpExampleRpc("getrewardledgerinfo", ""));

    LOCK(cs_main);
    const Consensus::Params& consensus = Params().GetConsensus();
    const int nTipH = chainActive.Height();
    const int nNextH = std::max(1, nTipH + 1);
    const CAmount nThresh = rewardledger::GetRewardFlushThreshold(nNextH);

    size_t nThreshReady = 0;
    size_t nInactReady = 0;
    if (rewardLedgerManager) {
        rewardLedgerManager->GetPendingQueueCounts(nNextH, nThreshReady, nInactReady);
    }

    UniValue obj(UniValue::VOBJ);
    obj.pushKV("active", UniValue(rewardledger::IsRewardLedgerActive(nTipH)));
    obj.pushKV("activationHeight", 1);
    obj.pushKV("tipHeight", rewardLedgerManager ? rewardLedgerManager->GetTipHeight() : -1);
    obj.pushKV("tipBlockHash", rewardLedgerManager ? rewardLedgerManager->GetTipBlockHash().GetHex() : uint256().GetHex());
    obj.pushKV("flushThreshold", ValueFromAmount(nThresh));
    obj.pushKV("flushFloor", ValueFromAmount(consensus.nRewardFlushFloor));
    obj.pushKV("inactivityFlushBlocks", consensus.nRewardInactivityFlushBlocks);
    obj.pushKV("minInactivityFlush", ValueFromAmount(consensus.nRewardMinInactivityFlush));
    obj.pushKV("dustPruneBlocks", consensus.nRewardDustPruneBlocks);
    obj.pushKV("maxFlushesPerBlock", consensus.nRewardMaxFlushesPerBlock);
    obj.pushKV("accountCount", static_cast<int64_t>(rewardLedgerManager ? rewardLedgerManager->GetAccountCount() : 0));
    obj.pushKV("totalAccrued", ValueFromAmount(rewardLedgerManager ? rewardLedgerManager->GetTotalAccrued() : 0));
    obj.pushKV("pendingThresholdQueue", static_cast<int64_t>(nThreshReady));
    obj.pushKV("pendingInactivityQueue", static_cast<int64_t>(nInactReady));
    return obj;
}

UniValue getaccruedreward(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "getaccruedreward \"address\"\n"
            "\nReturns the live accrued reward ledger balance and flush status for a KRISTA address.\n"
            "\nArguments:\n"
            "1. \"address\"    (string, required) The KRISTA address to query\n"
            "\nExamples:\n" +
            HelpExampleCli("getaccruedreward", "\"KT...\"") + HelpExampleRpc("getaccruedreward", "\"KT...\""));

    const std::string strAddr = request.params[0].get_str();
    const CTxDestination dest = DecodeDestination(strAddr);
    if (!IsValidDestination(dest)) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid KRISTA address");
    }
    const CScript script = GetScriptForDestination(dest);

    LOCK(cs_main);
    const Consensus::Params& consensus = Params().GetConsensus();
    const int nTipH = chainActive.Height();
    const int nNextH = std::max(1, nTipH + 1);
    const CAmount nThresh = rewardledger::GetRewardFlushThreshold(nNextH);

    rewardledger::CAccruedRewardEntry entry;
    const bool fHasEntry = rewardLedgerManager && rewardLedgerManager->GetEntry(script, entry);
    const CAmount nBalance = fHasEntry ? entry.nBalance : 0;
    const double dProgress = (nThresh > 0) ? (100.0 * static_cast<double>(nBalance) / static_cast<double>(nThresh)) : 0.0;
    const int nBlocksSince = fHasEntry ? std::max(0, nTipH - entry.nLastCreditHeight) : 0;
    const int nBlocksUntilInact = fHasEntry ? std::max(0, consensus.nRewardInactivityFlushBlocks - nBlocksSince) : 0;

    bool fEligibleNext = false;
    if (fHasEntry && rewardLedgerManager && rewardledger::IsRewardLedgerActive(nNextH)) {
        rewardledger::CRewardFlushSelection flushes;
        rewardLedgerManager->SelectFlushesForHeight(nNextH, flushes);
        for (const auto& fl : flushes.vFlushes) {
            if (fl.first == script) {
                fEligibleNext = true;
                break;
            }
        }
    }

    UniValue obj(UniValue::VOBJ);
    obj.pushKV("address", strAddr);
    obj.pushKV("hasEntry", UniValue(fHasEntry));
    obj.pushKV("balance", ValueFromAmount(nBalance));
    obj.pushKV("flushThreshold", ValueFromAmount(nThresh));
    obj.pushKV("progressPct", dProgress);
    obj.pushKV("firstCreditHeight", fHasEntry ? entry.nFirstCreditHeight : 0);
    obj.pushKV("lastCreditHeight", fHasEntry ? entry.nLastCreditHeight : 0);
    obj.pushKV("blocksSinceLastCredit", nBlocksSince);
    obj.pushKV("blocksUntilInactivityFlush", nBlocksUntilInact);
    obj.pushKV("eligibleForNextFlush", UniValue(fEligibleNext));
    if (fHasEntry && rewardLedgerManager) {
        rewardledger::CRewardBreakdown bd;
        if (rewardLedgerManager->GetAccruedBreakdown(script, bd)) {
            UniValue bdObj(UniValue::VOBJ);
            bdObj.pushKV("passiveMn", ValueFromAmount(bd.nPassiveMn));
            bdObj.pushKV("llmq", ValueFromAmount(bd.nLlmq));
            bdObj.pushKV("adam", ValueFromAmount(bd.nAdam));
            bdObj.pushKV("coordPos", ValueFromAmount(bd.nCoordPos));
            bdObj.pushKV("treasury", ValueFromAmount(bd.nTreasury));
            obj.pushKV("breakdown", bdObj);
        }
    }
    return obj;
}

namespace {
std::atomic<bool> g_scantxoutset_in_progress{false};
std::atomic<bool> g_scantxoutset_abort{false};
std::atomic<int> g_scantxoutset_progress_x100{0};

struct ScanTxOutSetGuard {
    bool active{false};
    ~ScanTxOutSetGuard() {
        if (active) {
            g_scantxoutset_abort.store(false);
            g_scantxoutset_progress_x100.store(0);
            g_scantxoutset_in_progress.store(false);
        }
    }
};
} // namespace

UniValue scantxoutset(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "scantxoutset \"action\" ( [scanobjects,...] )\n"
            "\nScans the unspent transaction output set for entries that match certain output descriptors.\n"
            "\nArguments:\n"
            "1. action                        (string, required) The action to execute\n"
            "                                 \"start\" for starting a scan\n"
            "                                 \"abort\" for aborting the scan (returns true when aborted)\n"
            "                                 \"status\" for progress report (in %) of the current scan\n"
            "2. scanobjects                   (array, optional) Array of scan objects. Required for \"start\" action\n"
            "   [\n"
            "     \"descriptor\",             (string) An output descriptor\n"
            "     {\n"
            "       \"desc\": \"descriptor\", (string, required) An output descriptor\n"
            "       \"range\": n | [begin,end] (numeric or array, optional) Range for ranged descriptors (default=[0, 1000])\n"
            "     }, ...\n"
            "   ]\n"
            "\nResult:\n"
            "{\n"
            "  \"success\": true|false,\n"
            "  \"txouts\": n,\n"
            "  \"bogosize\": n,\n"
            "  \"total_amount\": x.xxx,\n"
            "  \"height\": n,\n"
            "  \"bestblock\": \"hex\",\n"
            "  \"unspents\": [...]\n"
            "}\n");

    const std::string action = request.params[0].get_str();
    if (action == "status") {
        if (request.params.size() != 1) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "scantxoutset status takes no extra arguments");
        }
        if (!g_scantxoutset_in_progress.load()) {
            return NullUniValue;
        }
        UniValue ret(UniValue::VOBJ);
        ret.pushKV("progress", static_cast<double>(g_scantxoutset_progress_x100.load()) / 100.0);
        return ret;
    }
    if (action == "abort") {
        if (request.params.size() != 1) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "scantxoutset abort takes no extra arguments");
        }
        if (g_scantxoutset_in_progress.load()) {
            g_scantxoutset_abort.store(true);
            return true;
        }
        return false;
    }
    if (action != "start") {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid action: must be \"start\", \"abort\", or \"status\"");
    }
    if (request.params.size() != 2 || !request.params[1].isArray() || request.params[1].empty()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "scanobjects must be a non-empty array for \"start\" action");
    }

    static constexpr size_t MAX_SCAN_SCRIPTS = 100000;
    std::map<CScript, std::string> needles;
    const UniValue& scanObjects = request.params[1];
    for (size_t i = 0; i < scanObjects.size(); ++i) {
        const UniValue& item = scanObjects[i];
        std::string descStr;
        int64_t rangeBegin = 0;
        int64_t rangeEnd = 1000;
        bool hasExplicitRange = false;
        if (item.isStr()) {
            descStr = item.get_str();
        } else if (item.isObject()) {
            if (!item.exists("desc") || !item["desc"].isStr()) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Scan object missing required string field 'desc'");
            }
            descStr = item["desc"].get_str();
            if (item.exists("range") && !item["range"].isNull()) {
                hasExplicitRange = true;
                const UniValue& rv = item["range"];
                if (rv.isNum()) {
                    rangeEnd = rv.get_int64();
                    if (rangeEnd < 0 || rangeEnd > static_cast<int64_t>(MAX_SCAN_SCRIPTS)) {
                        throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid range end");
                    }
                } else if (rv.isArray() && rv.size() == 2 && rv[0].isNum() && rv[1].isNum()) {
                    rangeBegin = rv[0].get_int64();
                    rangeEnd = rv[1].get_int64();
                    if (rangeBegin < 0 || rangeEnd < rangeBegin ||
                        rangeEnd > static_cast<int64_t>(std::numeric_limits<int32_t>::max()) ||
                        (rangeEnd - rangeBegin) > static_cast<int64_t>(MAX_SCAN_SCRIPTS)) {
                        throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid range [begin, end]");
                    }
                } else {
                    throw JSONRPCError(RPC_INVALID_PARAMETER, "range must be numeric or [begin, end] array");
                }
            }
        } else {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "scanobjects entries must be descriptor strings or objects");
        }

        std::vector<std::unique_ptr<Descriptor>> parsed;
        std::string parseErr;
        if (!ParseDescriptors(descStr, parsed, parseErr, false) || parsed.empty()) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, parseErr.empty() ? "Invalid descriptor" : parseErr);
        }
        for (const auto& d : parsed) {
            const int64_t startPos = d->IsRange() ? rangeBegin : 0;
            const int64_t endPos = d->IsRange() ? rangeEnd : 0;
            if (!d->IsRange() && hasExplicitRange) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "range should not be specified for an un-ranged descriptor");
            }
            for (int64_t pos = startPos; pos <= endPos; ++pos) {
                if (needles.size() >= MAX_SCAN_SCRIPTS) {
                    throw JSONRPCError(RPC_INVALID_PARAMETER, "Total expanded scan scripts exceeds limit (100000)");
                }
                FlatSigningProvider prov;
                std::vector<CScript> scripts;
                std::string expErr;
                if (!d->Expand(static_cast<int>(pos), nullptr, scripts, prov, expErr)) {
                    throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, expErr);
                }
                for (const CScript& spk : scripts) {
                    needles[spk] = d->ToString();
                }
            }
        }
    }

    bool expected = false;
    if (!g_scantxoutset_in_progress.compare_exchange_strong(expected, true)) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Scan already in progress");
    }
    ScanTxOutSetGuard guard{true};
    g_scantxoutset_abort.store(false);
    g_scantxoutset_progress_x100.store(0);

    UniValue unspents(UniValue::VARR);
    CAmount totalAmount = 0;
    uint64_t txouts = 0;
    uint64_t bogosize = 0;
    uint256 bestBlockHash;
    int tipHeight = 0;
    bool aborted = false;

    {
        LOCK(cs_main);
        if (!pcoinsTip) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "UTXO set database not initialized");
        }
        if (pblocktree) {
            FlushStateToDisk();
        } else {
            pcoinsTip->Flush();
        }

        std::unique_ptr<CCoinsViewCursor> pcursor(pcoinsTip->Cursor());
        if (!pcursor) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "Unable to open UTXO set cursor");
        }
        bestBlockHash = pcursor->GetBestBlock();
        auto itBlock = mapBlockIndex.find(bestBlockHash);
        if (itBlock != mapBlockIndex.end() && itBlock->second) {
            tipHeight = itBlock->second->nHeight;
        } else {
            tipHeight = chainActive.Height();
        }

        const uint64_t estTotal = std::max<uint64_t>(1, static_cast<uint64_t>(pcoinsTip->EstimateSize()) / 48ULL);
        while (pcursor->Valid()) {
            boost::this_thread::interruption_point();
            if (g_scantxoutset_abort.load() || ShutdownRequested()) {
                aborted = true;
                break;
            }
            COutPoint key;
            Coin coin;
            if (pcursor->GetKey(key) && pcursor->GetValue(coin)) {
                ++txouts;
                bogosize += 50ULL + static_cast<uint64_t>(coin.out.scriptPubKey.size());
                if ((txouts & 0xFFULL) == 0) {
                    const int pct = static_cast<int>(std::min<uint64_t>(9999, (txouts * 10000ULL) / estTotal));
                    g_scantxoutset_progress_x100.store(pct);
                }
                auto itMatch = needles.find(coin.out.scriptPubKey);
                if (itMatch != needles.end()) {
                    UniValue entry(UniValue::VOBJ);
                    entry.pushKV("txid", key.hash.GetHex());
                    entry.pushKV("vout", static_cast<int64_t>(key.n));
                    entry.pushKV("scriptPubKey", HexStr(coin.out.scriptPubKey.begin(), coin.out.scriptPubKey.end()));
                    entry.pushKV("desc", itMatch->second);
                    entry.pushKV("amount", ValueFromAmount(coin.out.nValue));
                    entry.pushKV("coinbase", static_cast<bool>(coin.fCoinBase));
                    entry.pushKV("height", static_cast<int64_t>(coin.nHeight));
                    unspents.push_back(entry);
                    totalAmount += coin.out.nValue;
                }
            }
            pcursor->Next();
        }
    }

    g_scantxoutset_progress_x100.store(aborted ? g_scantxoutset_progress_x100.load() : 10000);

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("success", !aborted);
    ret.pushKV("searched_items", static_cast<int64_t>(needles.size()));
    ret.pushKV("txouts", static_cast<int64_t>(txouts));
    ret.pushKV("bogosize", static_cast<int64_t>(bogosize));
    ret.pushKV("height", static_cast<int64_t>(tipHeight));
    ret.pushKV("bestblock", bestBlockHash.GetHex());
    ret.pushKV("unspents", unspents);
    ret.pushKV("total_amount", ValueFromAmount(totalAmount));
    return ret;
}

UniValue pruneblockchain(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "pruneblockchain height\n"
            "\nArguments:\n"
            "1. \"height\"       (numeric, required) The block height to prune up to. May be set to a discrete height, or a unix timestamp\n"
            "                  to prune blocks whose block time is at least 2 hours older than the provided timestamp.\n"
            "\nResult:\n"
            "n    (numeric) Height of the last block pruned.\n"
            "\nExamples:\n" +
            HelpExampleCli("pruneblockchain", "1000") +
            HelpExampleRpc("pruneblockchain", "1000"));

    if (!fPruneMode) {
        throw JSONRPCError(RPC_MISC_ERROR, "Cannot prune blocks because node is not in prune mode.");
    }

    int64_t heightParam = request.params[0].get_int64();
    if (heightParam < 0) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Negative block height.");
    }

    int height = 0;
    {
        LOCK(cs_main);
        // Heights above 1000000000 are interpreted as UNIX timestamps (matching Bitcoin Core).
        if (heightParam > 1000000000LL) {
            const CBlockIndex* pindexMatch = nullptr;
            const int tipHeight = chainActive.Height();
            for (int h = 0; h <= tipHeight; ++h) {
                const CBlockIndex* pindex = chainActive[h];
                if (pindex && pindex->GetBlockTime() >= heightParam) {
                    pindexMatch = pindex;
                    break;
                }
            }
            if (!pindexMatch) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Could not find any block with timestamp >= parameter.");
            }
            height = pindexMatch->nHeight;
        } else {
            height = static_cast<int>(std::min<int64_t>(heightParam, std::numeric_limits<int>::max()));
        }
    }

    const int nChainHeight = [&] {
        LOCK(cs_main);
        return chainActive.Height();
    }();
    height = std::min(height, nChainHeight);
    return PruneBlockFilesManual(height);
}

UniValue getblockfilter(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "getblockfilter \"blockhash\" ( \"filtertype\" )\n"
            "\nRetrieve a BIP 157 content filter for a particular block.\n"
            "\nArguments:\n"
            "1. blockhash     (string, required) The hash of the block\n"
            "2. filtertype    (string, optional, default=\"basic\") The type name of the filter\n"
            "\nResult:\n"
            "{\n"
            "  \"filter\" : \"hex\",    (string) the hex-encoded filter data\n"
            "  \"header\" : \"hex\"     (string) the hex-encoded filter header\n"
            "}\n"
            "\nExamples:\n" +
            HelpExampleCli("getblockfilter", "\"00000000000fd08c2fb661d2fcb0d49abb3a91e5f27082ce64feed3b4dede2e2\" \"basic\"") +
            HelpExampleRpc("getblockfilter", "\"00000000000fd08c2fb661d2fcb0d49abb3a91e5f27082ce64feed3b4dede2e2\", \"basic\""));

    uint256 blockHash = ParseHashV(request.params[0], "blockhash");

    BlockFilterType filtertype = BlockFilterType::BASIC;
    if (request.params.size() > 1 && !request.params[1].isNull()) {
        const std::string& filtertypeName = request.params[1].get_str();
        if (!BlockFilterTypeByName(filtertypeName, filtertype)) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, strprintf("Unknown filtertype %s", filtertypeName));
        }
    }

    BlockFilterIndex* index = GetBlockFilterIndex(filtertype);
    if (!index) {
        throw JSONRPCError(RPC_MISC_ERROR, "Index is not enabled for filtertype " + BlockFilterTypeName(filtertype));
    }

    const CBlockIndex* pindex = nullptr;
    {
        LOCK(cs_main);
        BlockMap::iterator mi = mapBlockIndex.find(blockHash);
        if (mi == mapBlockIndex.end() || !mi->second) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Block not found");
        }
        pindex = mi->second;
        if (!chainActive.Contains(pindex)) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Block not in active chain");
        }
    }

    BlockFilter filter;
    uint256 header;
    if (!index->LookupFilter(pindex, filter) || !index->LookupFilterHeader(pindex, header)) {
        throw JSONRPCError(RPC_MISC_ERROR, "Block filter not found (index may still be syncing)");
    }

    UniValue ret(UniValue::VOBJ);
    const std::vector<unsigned char>& encoded = filter.GetEncodedFilter();
    ret.pushKV("filter", HexStr(encoded.begin(), encoded.end()));
    ret.pushKV("header", header.GetHex());
    return ret;
}

UniValue getindexinfo(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 1)
        throw std::runtime_error(
            "getindexinfo ( \"index_name\" )\n"
            "\nReturns the status of one or all available indices currently running in the node.\n"
            "\nArguments:\n"
            "1. index_name    (string, optional) Filter results for an index with a specific name.\n"
            "\nResult:\n"
            "{\n"
            "  \"name\" : {\n"
            "    \"synced\" : true|false,\n"
            "    \"best_block_height\" : n\n"
            "  }\n"
            "}\n"
            "\nExamples:\n" +
            HelpExampleCli("getindexinfo", "") +
            HelpExampleRpc("getindexinfo", ""));

    std::string indexName;
    if (request.params.size() > 0 && !request.params[0].isNull()) {
        indexName = request.params[0].get_str();
    }

    UniValue result(UniValue::VOBJ);
    LOCK(cs_main);

    if (fTxIndex && (indexName.empty() || indexName == "txindex")) {
        UniValue txindexObj(UniValue::VOBJ);
        txindexObj.pushKV("synced", true);
        txindexObj.pushKV("best_block_height", chainActive.Tip() ? chainActive.Height() : 0);
        result.pushKV("txindex", txindexObj);
    }

    if (g_blockfilter_index) {
        const BlockFilterIndex::Summary summary = g_blockfilter_index->GetSummary();
        const std::string filterIndexName = summary.name + " block filter index";
        if (indexName.empty() || indexName == filterIndexName) {
            UniValue bfObj(UniValue::VOBJ);
            bfObj.pushKV("synced", summary.synced);
            bfObj.pushKV("best_block_height", summary.best_block_height);
            result.pushKV(filterIndexName, bfObj);
        }
    }

    if (g_coinstats_index) {
        const CoinStatsIndex::Summary summary = g_coinstats_index->GetSummary();
        if (indexName.empty() || indexName == summary.name) {
            UniValue csObj(UniValue::VOBJ);
            csObj.pushKV("synced", summary.synced);
            csObj.pushKV("best_block_height", summary.best_block_height);
            result.pushKV(summary.name, csObj);
        }
    }

    return result;
}

UniValue dumptxoutset(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "dumptxoutset \"path\"\n"
            "\nWrite the serialized UTXO set, DIP3 masternode list, and Reward Ledger snapshot to disk.\n"
            "\nArguments:\n"
            "1. path    (string, required) Output file path (refuses to overwrite existing file)\n"
            "\nResult:\n"
            "{\n"
            "  \"coins_written\": n,\n"
            "  \"base_hash\": \"hex\",\n"
            "  \"base_height\": n,\n"
            "  \"path\": \"str\",\n"
            "  \"utxo_muhash\": \"hex\",\n"
            "  \"dip3_list_hash\": \"hex\",\n"
            "  \"reward_ledger_hash\": \"hex\",\n"
            "  \"snapshot_hash\": \"hex\"\n"
            "}\n"
            "\nExamples:\n" +
            HelpExampleCli("dumptxoutset", "\"utxo.dat\"") +
            HelpExampleRpc("dumptxoutset", "\"utxo.dat\""));

    const fs::path outPath = AbsPathForConfigVal(fs::path(request.params[0].get_str()));
    KristaSnapshotMetadata meta;
    std::string err;
    if (!DumpKristaSnapshot(outPath, meta, err)) {
        throw JSONRPCError(RPC_MISC_ERROR, err);
    }

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("coins_written", static_cast<int64_t>(meta.coins_count));
    ret.pushKV("base_hash", meta.base_blockhash.GetHex());
    ret.pushKV("base_height", static_cast<int64_t>(meta.base_height));
    ret.pushKV("path", outPath.string());
    ret.pushKV("utxo_muhash", meta.utxo_muhash.GetHex());
    ret.pushKV("dip3_list_hash", meta.dip3_list_hash.GetHex());
    ret.pushKV("reward_ledger_hash", meta.reward_ledger_hash.GetHex());
    ret.pushKV("stake_modifier_v2", meta.stake_modifier_v2.GetHex());
    ret.pushKV("adam_seed", meta.adam_seed.GetHex());
    ret.pushKV("consensus_aux_hash", meta.consensus_aux_hash.GetHex());
    ret.pushKV("snapshot_hash", meta.snapshot_hash.GetHex());
    return ret;
}

UniValue verifytxoutset(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "verifytxoutset \"path\"\n"
            "\nVerify integrity and tri-state cryptographic commitments of a KristaTech snapshot file.\n"
            "\nArguments:\n"
            "1. path    (string, required) Snapshot file path\n"
            "\nResult:\n"
            "{\n"
            "  \"valid\": true,\n"
            "  \"trusted\": true|false,\n"
            "  \"coins_count\": n,\n"
            "  \"base_hash\": \"hex\",\n"
            "  \"base_height\": n,\n"
            "  \"utxo_muhash\": \"hex\",\n"
            "  \"dip3_list_hash\": \"hex\",\n"
            "  \"reward_ledger_hash\": \"hex\",\n"
            "  \"stake_modifier_v2\": \"hex\",\n"
            "  \"adam_seed\": \"hex\",\n"
            "  \"consensus_aux_hash\": \"hex\",\n"
            "  \"snapshot_hash\": \"hex\"\n"
            "}\n"
            "\nExamples:\n" +
            HelpExampleCli("verifytxoutset", "\"utxo.dat\"") +
            HelpExampleRpc("verifytxoutset", "\"utxo.dat\""));

    const fs::path inPath = AbsPathForConfigVal(fs::path(request.params[0].get_str()));
    KristaSnapshotMetadata meta;
    bool fTrusted = false;
    std::string err;
    if (!VerifyKristaSnapshot(inPath, meta, fTrusted, err)) {
        throw JSONRPCError(RPC_MISC_ERROR, err);
    }

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("valid", true);
    ret.pushKV("trusted", fTrusted);
    ret.pushKV("coins_count", static_cast<int64_t>(meta.coins_count));
    ret.pushKV("base_hash", meta.base_blockhash.GetHex());
    ret.pushKV("base_height", static_cast<int64_t>(meta.base_height));
    ret.pushKV("utxo_muhash", meta.utxo_muhash.GetHex());
    ret.pushKV("dip3_list_hash", meta.dip3_list_hash.GetHex());
    ret.pushKV("reward_ledger_hash", meta.reward_ledger_hash.GetHex());
    ret.pushKV("stake_modifier_v2", meta.stake_modifier_v2.GetHex());
    ret.pushKV("adam_seed", meta.adam_seed.GetHex());
    ret.pushKV("consensus_aux_hash", meta.consensus_aux_hash.GetHex());
    ret.pushKV("snapshot_hash", meta.snapshot_hash.GetHex());
    return ret;
}

UniValue loadtxoutset(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "loadtxoutset \"path\"\n"
            "\nVerify and load a trusted AssumeUTXO tri-state snapshot into chainstate, evodb, and rewarddb.\n"
            "\nArguments:\n"
            "1. path    (string, required) Snapshot file path\n"
            "\nResult:\n"
            "{\n"
            "  \"coins_loaded\": n,\n"
            "  \"tip_hash\": \"hex\",\n"
            "  \"base_height\": n,\n"
            "  \"utxo_muhash\": \"hex\",\n"
            "  \"dip3_list_hash\": \"hex\",\n"
            "  \"reward_ledger_hash\": \"hex\",\n"
            "  \"stake_modifier_v2\": \"hex\",\n"
            "  \"adam_seed\": \"hex\",\n"
            "  \"consensus_aux_hash\": \"hex\",\n"
            "  \"snapshot_hash\": \"hex\",\n"
            "  \"path\": \"str\"\n"
            "}\n"
            "\nExamples:\n" +
            HelpExampleCli("loadtxoutset", "\"utxo.dat\"") +
            HelpExampleRpc("loadtxoutset", "\"utxo.dat\""));

    const fs::path inPath = AbsPathForConfigVal(fs::path(request.params[0].get_str()));
    KristaSnapshotMetadata meta;
    std::string err;
    if (!LoadKristaSnapshot(inPath, meta, err)) {
        throw JSONRPCError(RPC_MISC_ERROR, err);
    }

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("coins_loaded", static_cast<int64_t>(meta.coins_count));
    ret.pushKV("tip_hash", meta.base_blockhash.GetHex());
    ret.pushKV("base_height", static_cast<int64_t>(meta.base_height));
    ret.pushKV("utxo_muhash", meta.utxo_muhash.GetHex());
    ret.pushKV("dip3_list_hash", meta.dip3_list_hash.GetHex());
    ret.pushKV("reward_ledger_hash", meta.reward_ledger_hash.GetHex());
    ret.pushKV("stake_modifier_v2", meta.stake_modifier_v2.GetHex());
    ret.pushKV("adam_seed", meta.adam_seed.GetHex());
    ret.pushKV("consensus_aux_hash", meta.consensus_aux_hash.GetHex());
    ret.pushKV("snapshot_hash", meta.snapshot_hash.GetHex());
    ret.pushKV("path", inPath.string());
    return ret;
}


