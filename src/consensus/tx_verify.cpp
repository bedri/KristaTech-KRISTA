// Copyright (c) 2017-2017 The Bitcoin Core developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "tx_verify.h"

#include "consensus/consensus.h"
#include "main.h"
#include "script/interpreter.h"
#include "adam.h"

bool IsFinalTx(const CTransaction& tx, int nBlockHeight, int64_t nBlockTime)
{
    AssertLockHeld(cs_main);
    // Time based nLockTime implemented in 0.1.6
    if (tx.nLockTime == 0)
        return true;
    if (nBlockHeight == 0)
        nBlockHeight = chainActive.Height();
    if (nBlockTime == 0)
        nBlockTime = GetAdjustedTime();
    if ((int64_t)tx.nLockTime < ((int64_t)tx.nLockTime < LOCKTIME_THRESHOLD ? (int64_t)nBlockHeight : nBlockTime))
        return true;
    for (const CTxIn& txin : tx.vin)
        if (!txin.IsFinal())
            return false;
    return true;
}

unsigned int GetLegacySigOpCount(const CTransaction& tx)
{
    unsigned int nSigOps = 0;
    for (const CTxIn& txin : tx.vin) {
        nSigOps += txin.scriptSig.GetSigOpCount(false);
    }
    for (const CTxOut& txout : tx.vout) {
        nSigOps += txout.scriptPubKey.GetSigOpCount(false);
    }
    return nSigOps;
}

unsigned int GetP2SHSigOpCount(const CTransaction& tx, const CCoinsViewCache& inputs)
{
    if (tx.IsCoinBase())
        return 0;

    unsigned int nSigOps = 0;
    for (unsigned int i = 0; i < tx.vin.size(); i++) {
        const CTxOut& prevout = inputs.AccessCoin(tx.vin[i].prevout).out;
        if (prevout.scriptPubKey.IsPayToScriptHash())
            nSigOps += prevout.scriptPubKey.GetSigOpCount(tx.vin[i].scriptSig);
    }
    return nSigOps;
}

int64_t GetTransactionSigOpCost(const CTransaction& tx, const CCoinsViewCache& inputs, int flags)
{
    int64_t nSigOps = GetLegacySigOpCount(tx) * WITNESS_SCALE_FACTOR;

    if (tx.IsCoinBase())
        return nSigOps;

    if (flags & SCRIPT_VERIFY_P2SH) {
        nSigOps += GetP2SHSigOpCount(tx, inputs) * WITNESS_SCALE_FACTOR;
    }

    for (unsigned int i = 0; i < tx.vin.size(); i++) {
        const Coin& coin = inputs.AccessCoin(tx.vin[i].prevout);
        if (!coin.IsSpent()) {
            nSigOps += CountWitnessSigOps(tx.vin[i].scriptSig, coin.out.scriptPubKey, &tx.vin[i].scriptWitness, flags);
        }
    }
    return nSigOps;
}

bool CheckTransaction(const CTransaction& tx, CValidationState& state)
{
    // Basic checks that don't depend on any context
    if (tx.vin.empty())
        return state.DoS(10, false, REJECT_INVALID, "bad-txns-vin-empty");
    if (tx.vout.empty())
        return state.DoS(10, false, REJECT_INVALID, "bad-txns-vout-empty");

    // Size limits (this doesn't take the witness into account, as that hasn't been checked for malleability)
    if (::GetSerializeSize(tx, SER_NETWORK, PROTOCOL_VERSION | SERIALIZE_TRANSACTION_NO_WITNESS) > MAX_STANDARD_TX_SIZE ||
        GetTransactionWeight(tx) > MAX_BLOCK_WEIGHT)
        return state.DoS(100, false, REJECT_INVALID, "bad-txns-oversize");

    // Check for negative or overflow output values
    const Consensus::Params& consensus = Params().GetConsensus();
    const bool fZeroCoinTx = IsZeroCoinPoWTransaction(tx);
    CAmount nValueOut = 0;
    for (const CTxOut& txout : tx.vout) {
        if (txout.IsEmpty() && !tx.IsCoinBase() && !tx.IsCoinStake())
            return state.DoS(100, false, REJECT_INVALID, "bad-txns-vout-empty");
        if (txout.nValue < 0)
            return state.DoS(100, false, REJECT_INVALID, "bad-txns-vout-negative");
        if (txout.nValue > consensus.nMaxMoneyOut)
            return state.DoS(100, false, REJECT_INVALID, "bad-txns-vout-toolarge");
        nValueOut += txout.nValue;
        if (!consensus.MoneyRange(nValueOut))
            return state.DoS(100, false, REJECT_INVALID, "bad-txns-txouttotal-toolarge");
        {
            std::vector<unsigned char> vchNonce;
            uint256 hashChallenge;
            CPubKey regPubKey;
            int64_t nRegLockTime = 0;
            CKeyID regKeyId;
            if (tx.IsCoinBase() || tx.IsCoinStake()) {
                if (MatchCoinLockRegistration(txout.scriptPubKey, regPubKey, nRegLockTime, regKeyId) ||
                    MatchPoWLockRegistration(txout.scriptPubKey, vchNonce, hashChallenge, regPubKey, nRegLockTime, regKeyId)) {
                    return state.DoS(100, false, REJECT_INVALID, "bad-txns-minerreg-invalid-tx-type");
                }
            } else if (MatchPoWLockRegistration(txout.scriptPubKey, vchNonce, hashChallenge, regPubKey, nRegLockTime, regKeyId)) {
                if (!fZeroCoinTx || txout.nValue > 0) {
                    return state.DoS(100, false, REJECT_INVALID, "bad-txns-powlock-deprecated");
                }
            }
        }
    }

    std::set<COutPoint> vInOutPoints;
    for (const CTxIn& txin : tx.vin) {
        // Check for duplicate inputs
        if (vInOutPoints.count(txin.prevout))
            return state.DoS(100, false, REJECT_INVALID, "bad-txns-inputs-duplicate");
        else
            vInOutPoints.insert(txin.prevout);
    }

    if (tx.IsCoinBase()) {
        if (tx.vin[0].scriptSig.size() < 2 || tx.vin[0].scriptSig.size() > 150)
            return state.DoS(100, false, REJECT_INVALID, "bad-cb-length");
    } else {
        static const uint256 zeroCoinSentinelHash = uint256S("0000000000000000000000000000000000000000000000000000000000000001");
        for (const CTxIn& txin : tx.vin) {
            if (txin.prevout.IsNull() || (txin.prevout.hash == zeroCoinSentinelHash && txin.prevout.n == 0)) {
                if (!IsZeroCoinPoWTransaction(tx)) {
                    return state.DoS(10, false, REJECT_INVALID, "bad-txns-prevout-null");
                }
            }
        }
    }

    return true;
}

bool IsZeroCoinPoWTransaction(const CTransaction& tx)
{
    if (tx.IsCoinBase() || tx.IsCoinStake())
        return false;
    if (tx.vin.size() != 1 || tx.vout.size() != 1)
        return false;

    // Zero-coin PoW registrations use the single 0x01:0 sentinel outpoint and a single 0-value output
    static const uint256 zeroCoinSentinelHash = uint256S("0000000000000000000000000000000000000000000000000000000000000001");
    if (tx.vin[0].prevout.hash != zeroCoinSentinelHash || tx.vin[0].prevout.n != 0)
        return false;
    if (tx.vout[0].nValue != 0 || tx.GetValueOut() != 0)
        return false;

    std::vector<unsigned char> nonce;
    uint256 challenge;
    CPubKey pubkey;
    int64_t lockTime = 0;
    CKeyID pubkeyHash;
    if (MatchPoWLockRegistration(tx.vout[0].scriptPubKey, nonce, challenge, pubkey, lockTime, pubkeyHash)) {
        if (pubkey.IsValid() && pubkey.GetID() == pubkeyHash && nonce.size() == 4) {
            return true;
        }
    }
    return false;
}
