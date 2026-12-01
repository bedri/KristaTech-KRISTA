// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "miner_autoreg.h"

#include "adam.h"
#include "amount.h"
#include "base58.h"
#include "chainparams.h"
#include "consensus/tx_verify.h"
#include "crypto/bls.h"
#include "evo/deterministicmns.h"
#include "hash.h"
#include "init.h"
#include "llmq.h"
#include "main.h"
#include "masternode.h"
#include "masternode-sync.h"
#include "miner.h"
#include "primitives/transaction.h"
#include "script/standard.h"
#include "sync.h"
#include "timedata.h"
#include "txmempool.h"
#include "util.h"
#include "utilmoneystr.h"
#include "utilstrencodings.h"

#include <atomic>
#include <boost/thread.hpp>
#include <thread>

#ifdef ENABLE_WALLET
#include "coincontrol.h"
#include "wallet/wallet.h"

static std::atomic<bool> g_fSharedMinerRegInProgress{false};

bool TryAcquireMinerRegistrationSlot()
{
    bool expected = false;
    return g_fSharedMinerRegInProgress.compare_exchange_strong(expected, true, std::memory_order_acq_rel);
}

void ReleaseMinerRegistrationSlot()
{
    g_fSharedMinerRegInProgress.store(false, std::memory_order_release);
}

void AutoRegisterMiner(CWallet* pwallet, const CPubKey& pubkey)
{
    if (!pwallet || !pubkey.IsValid() || !pubkey.IsCompressed() || ShutdownRequested() || !fGenerateBitcoins) return;

    {
        bool fWaitingSync = false;
        if (!Params().IsRegTestNet()) {
            if (IsInitialBlockDownload()) {
                fWaitingSync = true;
            } else {
                LOCK(cs_main);
                if (IsModelDActive(chainActive.Height() + 1) && !masternodeSync.IsSynced()) {
                    fWaitingSync = true;
                }
            }
        }
        if (fWaitingSync) {
            return;
        }
    }

    CMinerRegistrationSlotGuard regSlotGuard;
    if (!regSlotGuard.fAcquired) {
        return;
    }

    if (ShutdownRequested() || !fGenerateBitcoins) return;

    // Check if this wallet already holds an active funded validator seat or unfunded seat in the ADAM pool
    bool fKeyUnfundedInPool = false;
    bool fWalletHasActiveZeroCoinSeat = false;
    bool fWalletRenewingCoinLock = false;
    {
        LOCK2(cs_main, pwallet->cs_wallet);
        const int nCurH = chainActive.Height();
        const int nFundedRenewWindow = ((Params().NetworkID() == CBaseChainParams::TESTNET || Params().NetworkID() == CBaseChainParams::REGTEST) &&
                                        IsModelDActive(nCurH + 1)) ? 15 : 240;
        const int nZeroRenewWindow = ((Params().NetworkID() == CBaseChainParams::TESTNET || Params().NetworkID() == CBaseChainParams::REGTEST) &&
                                      IsModelDActive(nCurH + 1)) ? 8 : 24;
        std::vector<CAdamValidatorPoolInfo> detailedPool = GetAdamMinerPoolDetailed(nCurH);
        for (const auto& info : detailedPool) {
            const bool isMineKey = pwallet->HaveKey(info.pubkey.GetID());
            const bool isFundedKey = (info.track == "masternode" || info.track == "coin_lock" || info.track == "pow_lock");
            if (ComparePubKeys(info.pubkey, pubkey)) {
                if (isFundedKey) {
                    const int64_t nRem = (info.nUnlockHeight > nCurH) ? (info.nUnlockHeight - nCurH) : 2880;
                    if (info.track == "masternode" || nRem > nFundedRenewWindow) {
                        return;
                    }
                    if (info.track == "coin_lock") {
                        fWalletRenewingCoinLock = true;
                    }
                } else {
                    fKeyUnfundedInPool = true;
                }
            }
            if (isMineKey) {
                if (info.track == "masternode") {
                    return;
                }
                if (info.track == "coin_lock" || info.track == "pow_lock") {
                    const int64_t nRem = (info.nUnlockHeight > nCurH) ? (info.nUnlockHeight - nCurH) : 2880;
                    if (nRem > nFundedRenewWindow) {
                        return;
                    }
                    if (info.track == "coin_lock") {
                        fWalletRenewingCoinLock = true;
                    }
                } else if (info.track == "zerocoin_pow") {
                    const int64_t nRemZero = (info.nUnlockHeight > nCurH) ? (info.nUnlockHeight - nCurH) : GetZeroCoinRegPeriod(nCurH);
                    if (nRemZero > nZeroRenewWindow) {
                        fWalletHasActiveZeroCoinSeat = true;
                    }
                }
            }
        }
        if (fKeyUnfundedInPool || fWalletHasActiveZeroCoinSeat) {
            // Only proceed if the wallet now holds matured funds (>= 100 confs) to upgrade to a Funded validator!
            const bool fDualTrackNext = IsAdamDualTrackActive(nCurH + 1);
            CAmount nMatureCoinLockAvail = 0;
            CAmount nMaturePoWLockAvail = 0;
            std::vector<COutput> vCoins;
            pwallet->AvailableCoins(&vCoins, nullptr, ALL_COINS, true);
            for (const COutput& out : vCoins) {
                if (!out.fSpendable) continue;
                if (!fDualTrackNext || out.nDepth >= ADAM_COIN_LOCK_MIN_INPUT_DEPTH) {
                    nMatureCoinLockAvail += out.Value();
                }
                if (!fDualTrackNext || out.nDepth >= ADAM_POW_LOCK_MIN_INPUT_DEPTH) {
                    nMaturePoWLockAvail += out.Value();
                }
            }
            const bool fCanUpgradeToCoinLock = (IsModelDActive(nCurH) && nMatureCoinLockAvail >= MINER_REGISTRATION_LOCK_AMOUNT + 1 * CENT);
            const bool fCanUpgradeToFundedPoW = (nMaturePoWLockAvail >= POW_LOCK_REGISTRATION_AMOUNT + (COIN / 100));
            if (!fCanUpgradeToCoinLock && !fCanUpgradeToFundedPoW) {
                return;
            }
            LogPrintf("AutoRegisterMiner: Upgrading unfunded validator seat to a Funded registration...\n");
        }
    }

    if (ShutdownRequested() || !fGenerateBitcoins) return;

    // Check if the mempool already contains any registration for this wallet or pubkey
    std::vector<CPubKey> vMempoolCoinLockKeys;
    std::vector<CPubKey> vMempoolPoWKeys;
    {
        LOCK(mempool.cs);
        for (const auto& entry : mempool.mapTx) {
            const CTransaction& tx = entry.GetTx();
            for (const auto& vout : tx.vout) {
                CPubKey pkey;
                int64_t lockTime = 0;
                CKeyID pubkeyHash;
                if (MatchCoinLockRegistration(vout.scriptPubKey, pkey, lockTime, pubkeyHash)) {
                    vMempoolCoinLockKeys.push_back(pkey);
                }
                std::vector<unsigned char> nonce;
                uint256 challenge;
                if (MatchPoWLockRegistration(vout.scriptPubKey, nonce, challenge, pkey, lockTime, pubkeyHash)) {
                    vMempoolPoWKeys.push_back(pkey);
                }
            }
        }
    }
    if (!vMempoolCoinLockKeys.empty() || !vMempoolPoWKeys.empty()) {
        LOCK(pwallet->cs_wallet);
        for (const CPubKey& pkey : vMempoolCoinLockKeys) {
            if (ComparePubKeys(pkey, pubkey) || pwallet->HaveKey(pkey.GetID())) {
                LogPrintf("AutoRegisterMiner: A Coin-Lock registration transaction for this wallet is already in the mempool. Skipping.\n");
                return;
            }
        }
        for (const CPubKey& pkey : vMempoolPoWKeys) {
            if (ComparePubKeys(pkey, pubkey) || pwallet->HaveKey(pkey.GetID())) {
                LogPrintf("AutoRegisterMiner: A PoW-Lock registration transaction for this wallet is already in the mempool. Skipping.\n");
                return;
            }
        }
    }

    if (ShutdownRequested() || !fGenerateBitcoins) return;

    // Check if there is an active unconfirmed registration in the wallet
    {
        LOCK2(cs_main, pwallet->cs_wallet);
        int64_t nNow = GetAdjustedTime();
        for (auto it = pwallet->wtxOrdered.rbegin(); it != pwallet->wtxOrdered.rend(); ++it) {
            const CWalletTx* pwtx = it->second.first;
            if (!pwtx) continue;
            const CWalletTx& wtx = *pwtx;
            if (wtx.GetDepthInMainChain() == 0 && !wtx.isAbandoned() && (wtx.InMempool() || nNow - wtx.nTimeReceived < 300)) {
                for (const auto& vout : wtx.vout) {
                    CPubKey pkey;
                    int64_t lockTime = 0;
                    CKeyID pubkeyHash;
                    if (MatchCoinLockRegistration(vout.scriptPubKey, pkey, lockTime, pubkeyHash)) {
                        if (ComparePubKeys(pkey, pubkey) || pwallet->HaveKey(pkey.GetID())) {
                            LogPrintf("AutoRegisterMiner: An unconfirmed Coin-Lock registration transaction exists in the wallet. Skipping.\n");
                            return;
                        }
                    }
                    std::vector<unsigned char> nonce;
                    uint256 challenge;
                    if (MatchPoWLockRegistration(vout.scriptPubKey, nonce, challenge, pkey, lockTime, pubkeyHash)) {
                        if (ComparePubKeys(pkey, pubkey) || pwallet->HaveKey(pkey.GetID())) {
                            LogPrintf("AutoRegisterMiner: An unconfirmed PoW-Lock registration transaction exists in the wallet. Skipping.\n");
                            return;
                        }
                    }
                }
            }
        }
    }

    static RecursiveMutex cs_last_reg_send;
    static int nLastRegSendHeight = 0;
    {
        LOCK2(cs_main, cs_last_reg_send);
        if (nLastRegSendHeight > 0 && chainActive.Height() - nLastRegSendHeight < 50) {
            // We already sent a registration transaction recently (less than 50 blocks ago)
            return;
        }
    }

    if (ShutdownRequested() || !fGenerateBitcoins) return;

    LogPrintf("AutoRegisterMiner: Miner key %s is not registered in the ADAM pool. Attempting auto-registration...\n", pubkey.GetID().ToString());

    if (pwallet->IsLocked()) {
        LogPrintf("AutoRegisterMiner: Wallet is locked. Cannot auto-register. Please unlock your wallet or run registerminer manually.\n");
        return;
    }

    // Deterministically derive and persist the canonical BLS key from the ECDSA private key
    CBLSSecretKey minerBlsKey;
    {
        LOCK(pwallet->cs_wallet);
        CKey minerPrivKey;
        if (pwallet->GetKey(pubkey.GetID(), minerPrivKey) && minerPrivKey.IsValid()) {
            CBLSSecretKey blsKey = DeriveBLSFromCKey(minerPrivKey);
            if (blsKey.IsValid()) {
                minerBlsKey = blsKey;
                CBLSSecretKey existingBls;
                if (!pwallet->GetBLSKey(pubkey.GetID(), existingBls) || CBLSPubKey(existingBls) != CBLSPubKey(blsKey)) {
                    pwallet->AddBLSKey(pubkey.GetID(), blsKey);
                }
            }
        }
        if (!minerBlsKey.IsValid()) {
            pwallet->GetBLSKey(pubkey.GetID(), minerBlsKey);
        }
    }

    CScript scriptPubKey;
    CAmount nAmount = 0;

    while (true) {
        if (ShutdownRequested() || !fGenerateBitcoins) return;
        CAmount nMatureCoinLockBal = 0;
        int nCurrentHeight = 0;
        size_t nOtherActiveCoinLocks = 0;
        size_t nOtherFundedPoWLocks = 0;
        {
            LOCK2(cs_main, pwallet->cs_wallet);
            nCurrentHeight = chainActive.Height();
            const bool fDualTrackNext = IsAdamDualTrackActive(nCurrentHeight + 1);
            std::vector<COutput> vCoins;
            pwallet->AvailableCoins(&vCoins, nullptr, ALL_COINS, true);
            for (const COutput& out : vCoins) {
                if (out.fSpendable && (!fDualTrackNext || out.nDepth >= ADAM_COIN_LOCK_MIN_INPUT_DEPTH)) {
                    nMatureCoinLockBal += out.Value();
                }
            }
            std::vector<CAdamValidatorPoolInfo> curPool = GetAdamMinerPoolDetailed(nCurrentHeight);
            for (const auto& info : curPool) {
                if (pwallet->HaveKey(info.pubkey.GetID())) continue;
                if (info.track == "coin_lock") {
                    ++nOtherActiveCoinLocks;
                } else if (info.track == "pow_lock") {
                    ++nOtherFundedPoWLocks;
                }
            }
        }
        size_t nPendingOtherCoinLocks = 0;
        {
            LOCK(mempool.cs);
            for (const auto& entry : mempool.mapTx) {
                const CTransaction& tx = entry.GetTx();
                for (const auto& vout : tx.vout) {
                    CPubKey pkey;
                    int64_t lockTime = 0;
                    CKeyID pubkeyHash;
                    if (vout.nValue >= MINER_REGISTRATION_LOCK_AMOUNT &&
                        MatchCoinLockRegistration(vout.scriptPubKey, pkey, lockTime, pubkeyHash)) {
                        ++nPendingOtherCoinLocks;
                    }
                }
            }
        }
        int nMnQuota = 7, nCoinLockQuota = 1, nOpenPoWQuota = 3, nZeroMax = 1;
        Params().GetConsensus().GetAdamTrackQuotas(nCurrentHeight, nMnQuota, nCoinLockQuota, nOpenPoWQuota, nZeroMax);
        const int nFundedPoWTarget = std::max(0, nOpenPoWQuota - nZeroMax);
        const bool fShouldAutoSelectCoinLock =
            fWalletRenewingCoinLock ||
            ((nOtherActiveCoinLocks + nPendingOtherCoinLocks) < (size_t)nCoinLockQuota &&
             nOtherFundedPoWLocks >= (size_t)nFundedPoWTarget);

        if (IsModelDActive(nCurrentHeight) && fShouldAutoSelectCoinLock && pubkey.IsCompressed() && nMatureCoinLockBal >= MINER_REGISTRATION_LOCK_AMOUNT + 1 * CENT) {
            // Renew our existing Coin-Lock seat or fill a vacant Coin-Lock quota slot once Funded PoW-Locks are populated!
            int64_t locktime = nCurrentHeight + 2900;
            if (!minerBlsKey.IsValid()) {
                LogPrintf("AutoRegisterMiner: Valid BLS key required to build Coin-Lock registration.\n");
                return;
            }
            CBLSPubKey minerBlsPubKey(minerBlsKey);
            CBLSSignature minerBlsPoP;
            if (!minerBlsPubKey.IsValid() || !minerBlsPoP.SignPoP(minerBlsKey) || !minerBlsPoP.IsValid()) {
                LogPrintf("AutoRegisterMiner: Failed to sign BLS PoP for Coin-Lock registration.\n");
                return;
            }
            scriptPubKey = CScript() << ToByteVector(minerBlsPubKey) << ToByteVector(minerBlsPoP) << OP_2DROP
                                     << std::vector<unsigned char>(pubkey.begin(), pubkey.end()) << OP_DROP
                                     << CScriptNum(locktime) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                     << OP_DUP << OP_HASH160 << ToByteVector(pubkey.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
            nAmount = MINER_REGISTRATION_LOCK_AMOUNT;
            LogPrintf("AutoRegisterMiner: Selecting Coin-Lock (PoL) registration (lock amount: %d KRISTA, locktime: %d blocks)\n", MINER_REGISTRATION_LOCK_AMOUNT / COIN, locktime);
            break;
        } else {
            // Fallback to PoW registration
            static const COutPoint zeroCoinSentinel(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);
            uint256 challengeHash;
            uint256 target;
            int64_t currentHeight = 0;
            int extraBits = 0;
            {
                LOCK2(cs_main, pwallet->cs_wallet);
                CBlockIndex* pindexChallenge = chainActive.Tip();
                if (pindexChallenge) {
                    challengeHash = pindexChallenge->GetBlockHash();
                } else {
                    LogPrintf("AutoRegisterMiner: Chain tip is null. Cannot perform PoW registration.\n");
                    return;
                }
                currentHeight = pindexChallenge->nHeight;
                const size_t nBootstrapGateCount = GetFundedAdamMinerPoolCount(currentHeight);
                const size_t maxBootstrapPoolSize = (size_t)(Params().GetConsensus().GetAdamMinersCount(currentHeight + 1) + 2);
                const bool fDualTrackNext = IsAdamDualTrackActive(currentHeight + 1);

                CAmount nMatureSelected = 0;
                std::vector<COutput> vCoins;
                pwallet->AvailableCoins(&vCoins, nullptr, ALL_COINS, true);
                for (const COutput& out : vCoins) {
                    if (out.fSpendable && (!fDualTrackNext || out.nDepth >= ADAM_POW_LOCK_MIN_INPUT_DEPTH)) {
                        if (out.nDepth >= ADAM_POW_LOCK_MIN_INPUT_DEPTH || (!fDualTrackNext && nBootstrapGateCount >= maxBootstrapPoolSize)) {
                            nMatureSelected += out.Value();
                        }
                    }
                }

                if (nMatureSelected >= POW_LOCK_REGISTRATION_AMOUNT + (COIN / 100)) {
                    if (!pubkey.IsCompressed()) {
                        LogPrintf("AutoRegisterMiner: Funded PoW-Lock requires a compressed public key.\n");
                        return;
                    }
                    nAmount = POW_LOCK_REGISTRATION_AMOUNT;
                    target = GetAdaptiveMinerPoWLimit(currentHeight + 1, pindexChallenge, nullptr, &extraBits);
                } else if (!fKeyUnfundedInPool && !fWalletHasActiveZeroCoinSeat &&
                           (Params().GetConsensus().IsAdamOpenEntryActive(currentHeight + 1) || nBootstrapGateCount < maxBootstrapPoolSize)) {
                    if (!pubkey.IsCompressed()) {
                        LogPrintf("AutoRegisterMiner: Zero-Coin PoW requires a compressed public key.\n");
                        return;
                    }
                    nAmount = 0;
                    target = GetAdaptiveZeroCoinPoWLimit(currentHeight + 1, pindexChallenge, nullptr, &extraBits);
                    LOCK(mempool.cs);
                    if (mempool.mapNextTx.count(zeroCoinSentinel) > 0) {
                        LogPrintf("AutoRegisterMiner: Another Zero-Coin PoW registration is already pending in mempool; deferring until next block.\n");
                        return;
                    }
                } else {
                    if (fWalletHasActiveZeroCoinSeat || fKeyUnfundedInPool) {
                        return;
                    }
                    LogPrintf("AutoRegisterMiner: Zero-Coin bootstrap pool is full (%u/%u funded validators) and wallet lacks 10.01 KRISTA with %d confirmations.\n",
                              (unsigned int)nBootstrapGateCount, (unsigned int)maxBootstrapPoolSize, ADAM_POW_LOCK_MIN_INPUT_DEPTH);
                    {
                        LOCK(cs_last_reg_send);
                        nLastRegSendHeight = currentHeight - 30;
                    }
                    return;
                }
            }

            if (!minerBlsKey.IsValid()) {
                LogPrintf("AutoRegisterMiner: Valid BLS key required to build PoW registration.\n");
                return;
            }
            CBLSPubKey minerBlsPubKey(minerBlsKey);
            CBLSSignature minerBlsPoP;
            if (!minerBlsPubKey.IsValid() || !minerBlsPoP.SignPoP(minerBlsKey) || !minerBlsPoP.IsValid()) {
                LogPrintf("AutoRegisterMiner: Failed to sign BLS PoP for PoW registration.\n");
                return;
            }
            unsigned char powHeaderBuf[80];
            if (nAmount == 0) {
                BuildZeroCoinRegistrationHeaderPrefix(challengeHash, pubkey, powHeaderBuf, minerBlsPubKey);
            } else {
                BuildMinerPoWRegistrationHeaderPrefix(challengeHash, pubkey, powHeaderBuf, minerBlsPubKey);
            }
            uint32_t nonce = 0;
            uint256 puzzleHash;
            LogPrintf("AutoRegisterMiner: Starting PoW search (%s, extra_bits=%d) for challenge %s...\n",
                      nAmount == 0 ? "Zero-Coin HashX11KVS" : "Funded HashX11KVS",
                      extraBits,
                      challengeHash.ToString());
            bool fOutdated = false;
            bool fAbortExit = false;
            uint32_t pollCount = 0;
            const int nSolverThreads = (int)GetArg("-genproclimit", -1);
            const int nMaxSearchBlockDrift = (nAmount == 0)
                ? (Params().GetConsensus().NetworkUpgradeActive(currentHeight + 1, Consensus::UPGRADE_ADAPTIVE_POW) ? 12 : 6)
                : 50;
            const bool fSolved = SolveMinerRegistrationPoW(powHeaderBuf, target, nSolverThreads, nonce, puzzleHash, [&]() -> bool {
                if (ShutdownRequested() || !fGenerateBitcoins) {
                    LogPrintf("AutoRegisterMiner: PoW search cancelled due to shutdown\n");
                    fAbortExit = true;
                    return true;
                }
                if ((pollCount++ & 0x7U) == 0) {
                    int nTipHeightNow = 0;
                    {
                        LOCK(cs_main);
                        nTipHeightNow = chainActive.Height();
                    }
                    if (nTipHeightNow - currentHeight >= nMaxSearchBlockDrift) {
                        LogPrintf("AutoRegisterMiner: Challenge hash is outdated (tip height: %d vs challenge height: %d). Restarting PoW search with latest block...\n",
                            nTipHeightNow, currentHeight);
                        fOutdated = true;
                        return true;
                    }
                    {
                        LOCK(cs_main);
                        std::set<CPubKey> mnKeys, coinLockKeys, fundedPoWKeys;
                        std::vector<CPubKey> pool = GetAdamMinerPool(chainActive.Height(), nullptr, &mnKeys, &coinLockKeys, nullptr, nullptr, &fundedPoWKeys);
                        for (const auto& key : pool) {
                            if (key == pubkey) {
                                const bool isNowFunded = mnKeys.count(key) || coinLockKeys.count(key) || fundedPoWKeys.count(key);
                                if (nAmount == 0 || isNowFunded) {
                                    LogPrintf("AutoRegisterMiner: Key %s is now registered in the pool. Aborting PoW search.\n", pubkey.GetID().ToString());
                                    fAbortExit = true;
                                    return true;
                                }
                            }
                        }
                    }
                    if (ShutdownRequested() || !fGenerateBitcoins) {
                        fAbortExit = true;
                        return true;
                    }
                    {
                        LOCK(mempool.cs);
                        if (nAmount == 0 && mempool.mapNextTx.count(zeroCoinSentinel) > 0) {
                            LogPrintf("AutoRegisterMiner: Another Zero-Coin PoW registration entered the mempool. Deferring until next block.\n");
                            fAbortExit = true;
                            return true;
                        }
                        for (const auto& entry : mempool.mapTx) {
                            const CTransaction& tx = entry.GetTx();
                            for (const auto& vout : tx.vout) {
                                CPubKey pkey;
                                int64_t lockTime = 0;
                                CKeyID pubkeyHash;
                                if (MatchCoinLockRegistration(vout.scriptPubKey, pkey, lockTime, pubkeyHash)) {
                                    if (pkey == pubkey) {
                                        LogPrintf("AutoRegisterMiner: A registration for key %s is now in the mempool. Aborting PoW search.\n", pubkey.GetID().ToString());
                                        fAbortExit = true;
                                        return true;
                                    }
                                }
                                std::vector<unsigned char> vchNonce;
                                uint256 challenge;
                                if (MatchPoWLockRegistration(vout.scriptPubKey, vchNonce, challenge, pkey, lockTime, pubkeyHash)) {
                                    if (pkey == pubkey) {
                                        LogPrintf("AutoRegisterMiner: A registration for key %s is now in the mempool. Aborting PoW search.\n", pubkey.GetID().ToString());
                                        fAbortExit = true;
                                        return true;
                                    }
                                }
                            }
                        }
                    }
                }
                return false;
            });
            if (fAbortExit) {
                return;
            }
            if (fOutdated || !fSolved) {
                continue; // Restart the outer loop to get a fresh challenge!
            }
            
            LogPrintf("AutoRegisterMiner: Found PoW solution! nonce=%u, hash=%s\n", nonce, puzzleHash.ToString());

            int64_t locktime = (nAmount == 0)
                ? (currentHeight + GetZeroCoinRegPeriod(currentHeight + 1) + 20)
                : (currentHeight + 2900);
            CDataStream ssNonce(SER_NETWORK, PROTOCOL_VERSION);
            ssNonce << nonce;
            scriptPubKey = CScript() << ToByteVector(minerBlsPubKey) << ToByteVector(minerBlsPoP) << OP_2DROP
                                     << std::vector<unsigned char>(ssNonce.begin(), ssNonce.end())
                                     << std::vector<unsigned char>(challengeHash.begin(), challengeHash.end())
                                     << std::vector<unsigned char>(pubkey.begin(), pubkey.end())
                                     << OP_DROP << OP_DROP << OP_DROP
                                     << CScriptNum(locktime) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                     << OP_DUP << OP_HASH160 << ToByteVector(pubkey.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
            LogPrintf("AutoRegisterMiner: Selecting PoW-Lock registration (amount: %lld, locktime: %d blocks)\n", (long long)nAmount, locktime);
            break;
        }
    }

    if (ShutdownRequested() || !fGenerateBitcoins) return;

    CReserveKey reservekey(pwallet);
    CAmount nFeeRequired;
    std::string strError;
    CWalletTx wtx;
    
    // Create and commit the transaction
    bool created = false;
    if (nAmount == 0) {
        static const COutPoint zeroCoinSentinel(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);
        {
            LOCK2(cs_main, mempool.cs);
            const int nTipNow = chainActive.Height();
            const size_t maxBootstrapPoolSize = (size_t)(Params().GetConsensus().GetAdamMinersCount(nTipNow + 1) + 2);
            const size_t nGateNow = GetFundedAdamMinerPoolCount(nTipNow);
            if (!Params().GetConsensus().IsAdamOpenEntryActive(nTipNow + 1) && nGateNow >= maxBootstrapPoolSize) {
                LogPrintf("AutoRegisterMiner: Funded validator pool reached %u/%u while solving Zero-Coin PoW; aborting.\n",
                          (unsigned int)nGateNow, (unsigned int)maxBootstrapPoolSize);
                return;
            }
            if (mempool.mapNextTx.count(zeroCoinSentinel) > 0) {
                LogPrintf("AutoRegisterMiner: Another Zero-Coin PoW registration is already in mempool; deferring until next block.\n");
                return;
            }
        }
        CMutableTransaction mtx;
        mtx.nVersion = 1;
        mtx.nLockTime = 0;
        CTxIn txin;
        txin.prevout = zeroCoinSentinel;
        mtx.vin.push_back(txin);
        CTxOut txout(0, scriptPubKey);
        mtx.vout.push_back(txout);
        wtx = CWalletTx(pwallet, mtx);
        wtx.fFromMe = true;
        created = true;
    } else {
        LOCK2(cs_main, pwallet->cs_wallet);
        if ((nAmount == POW_LOCK_REGISTRATION_AMOUNT || nAmount == MINER_REGISTRATION_LOCK_AMOUNT) &&
            IsAdamDualTrackActive(chainActive.Height() + 1)) {
            const int nReqInputDepth = (nAmount == MINER_REGISTRATION_LOCK_AMOUNT)
                ? ADAM_COIN_LOCK_MIN_INPUT_DEPTH
                : ADAM_POW_LOCK_MIN_INPUT_DEPTH;
            CCoinControl regCoinControl;
            regCoinControl.fAllowOtherInputs = false;
            std::vector<COutput> vCoins;
            pwallet->AvailableCoins(&vCoins, nullptr, ALL_COINS, true);
            CAmount nSelected = 0;
            const CAmount nMinRequired = nAmount + (COIN / 100);
            for (const COutput& out : vCoins) {
                if (out.fSpendable && out.nDepth >= nReqInputDepth) {
                    regCoinControl.Select(COutPoint(out.tx->GetHash(), out.i));
                    nSelected += out.Value();
                    if (nSelected >= nMinRequired) {
                        break;
                    }
                }
            }
            if (!regCoinControl.HasSelected() || nSelected < nAmount) {
                LogPrintf("AutoRegisterMiner: Waiting for an input UTXO with at least %d confirmations for registration.\n",
                          nReqInputDepth);
                {
                    LOCK(cs_last_reg_send);
                    nLastRegSendHeight = chainActive.Height() - 30;
                }
                return;
            }
            created = pwallet->CreateTransaction(scriptPubKey, nAmount, wtx, reservekey, nFeeRequired, strError, &regCoinControl, ALL_COINS, (CAmount)0);
        } else {
            created = pwallet->CreateTransaction(scriptPubKey, nAmount, wtx, reservekey, nFeeRequired, strError, nullptr, ALL_COINS, (CAmount)0);
        }
    }

    if (!created) {
        LogPrintf("AutoRegisterMiner ERROR: CreateTransaction failed: %s\n", strError);
        {
            LOCK2(cs_main, cs_last_reg_send);
            nLastRegSendHeight = chainActive.Height() - 30; // backoff 20 blocks before retrying
        }
        return;
    }

    if (ShutdownRequested() || !fGenerateBitcoins) return;

    CWallet::CommitResult res;
    {
        LOCK2(cs_main, pwallet->cs_wallet);
        res = pwallet->CommitTransaction(wtx, reservekey, g_connman.get());
    }

    if (res.status != CWallet::CommitStatus::OK) {
        LogPrintf("AutoRegisterMiner ERROR: CommitTransaction failed!\n");
        {
            LOCK2(cs_main, cs_last_reg_send);
            nLastRegSendHeight = chainActive.Height() - 30; // backoff 20 blocks before retrying
        }
        return;
    }

    {
        LOCK2(cs_main, cs_last_reg_send);
        nLastRegSendHeight = chainActive.Height();
    }
    LogPrintf("AutoRegisterMiner: Successfully broadcasted registration transaction %s\n", wtx.GetHash().GetHex());
}
#else
bool TryAcquireMinerRegistrationSlot() { return false; }
void ReleaseMinerRegistrationSlot() {}
#endif // ENABLE_WALLET
