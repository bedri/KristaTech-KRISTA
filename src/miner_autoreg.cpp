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

#include <algorithm>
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

static std::vector<CPubKey> CollectMempoolCoinLockKeys()
{
    std::vector<CPubKey> vKeys;
    LOCK(mempool.cs);
    for (const auto& entry : mempool.mapTx) {
        const CTransaction& tx = entry.GetTx();
        for (const auto& vout : tx.vout) {
            CPubKey pkey;
            int64_t lockTime = 0;
            CKeyID pubkeyHash;
            if (vout.nValue >= MINER_REGISTRATION_LOCK_AMOUNT &&
                MatchCoinLockRegistration(vout.scriptPubKey, pkey, lockTime, pubkeyHash)) {
                vKeys.push_back(pkey);
            }
        }
    }
    return vKeys;
}

static bool IsCoinLockStaggerTurn(int nHeight, const CPubKey& pubkey)
{
    if (Params().IsRegTestNet()) {
        return true;
    }
    CHashWriter hw(SER_GETHASH, 0);
    hw << std::string("KRISTA_AUTOREG_COINLOCK_STAGGER") << pubkey;
    const int nSlotOffset = static_cast<int>(hw.GetHash().GetCheapHash() % 16);
    return (nHeight % 16) == nSlotOffset;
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
    int64_t nInitialUnlockHeight = 0;
    std::string strInitialTrack;
    const std::vector<CPubKey> vInitMempoolCoinLocks = CollectMempoolCoinLockKeys();
    {
        LOCK2(cs_main, pwallet->cs_wallet);
        const int nCurH = chainActive.Height();
        const int nCoinLockPeriod = ((Params().NetworkID() == CBaseChainParams::TESTNET || Params().NetworkID() == CBaseChainParams::REGTEST) &&
                                     IsModelDActive(nCurH + 1)) ? 100 : 2880;
        const int nFundedRenewWindow = ((Params().NetworkID() == CBaseChainParams::TESTNET || Params().NetworkID() == CBaseChainParams::REGTEST) &&
                                        IsModelDActive(nCurH + 1)) ? 15 : 240;
        const int nZeroRenewWindow = ((Params().NetworkID() == CBaseChainParams::TESTNET || Params().NetworkID() == CBaseChainParams::REGTEST) &&
                                      IsModelDActive(nCurH + 1)) ? 8 : 24;
        std::vector<CAdamValidatorPoolInfo> detailedPool = GetAdamMinerPoolDetailed(nCurH);
        std::set<CPubKey> setOtherCoinLockKeys;
        for (const auto& info : detailedPool) {
            const bool isMineKey = pwallet->HaveKey(info.pubkey.GetID());
            const bool isFundedKey = (info.track == "masternode" || info.track == "coin_lock");
            if (!isMineKey && info.track == "coin_lock") {
                setOtherCoinLockKeys.insert(info.pubkey);
            }
            if (ComparePubKeys(info.pubkey, pubkey)) {
                strInitialTrack = info.track;
                nInitialUnlockHeight = info.nUnlockHeight;
                if (isFundedKey) {
                    const int64_t nRem = (info.nUnlockHeight > 0) ? std::max<int64_t>(0, info.nUnlockHeight - nCurH) : nCoinLockPeriod;
                    if (info.track == "masternode" || nRem > nFundedRenewWindow) {
                        return;
                    }
                    if (info.track == "coin_lock") {
                        fWalletRenewingCoinLock = true;
                    }
                } else {
                    if (info.track == "zerocoin_pow") {
                        const int64_t nRemZero = (info.nUnlockHeight > nCurH) ? (info.nUnlockHeight - nCurH) : GetZeroCoinRegPeriod(nCurH);
                        if (nRemZero > nZeroRenewWindow) {
                            fKeyUnfundedInPool = true;
                        }
                    } else {
                        fKeyUnfundedInPool = true;
                    }
                }
            }
            if (isMineKey) {
                if (info.track == "masternode") {
                    // KTIP-0016: Masternodes do not hold ADAM miner seats; owning MNs must not block
                    // auto-registration/renewal of a separate non-MN ADAM miner key in this wallet.
                    continue;
                }
                if (info.track == "coin_lock") {
                    const int64_t nRem = (info.nUnlockHeight > 0) ? std::max<int64_t>(0, info.nUnlockHeight - nCurH) : nCoinLockPeriod;
                    if (nRem > nFundedRenewWindow) {
                        return;
                    }
                    fWalletRenewingCoinLock = true;
                } else if (info.track == "zerocoin_pow") {
                    const int64_t nRemZero = (info.nUnlockHeight > nCurH) ? (info.nUnlockHeight - nCurH) : GetZeroCoinRegPeriod(nCurH);
                    if (nRemZero > nZeroRenewWindow) {
                        fWalletHasActiveZeroCoinSeat = true;
                    }
                }
            }
        }
        for (const CPubKey& pkey : vInitMempoolCoinLocks) {
            if (!pwallet->HaveKey(pkey.GetID())) {
                setOtherCoinLockKeys.insert(pkey);
            }
        }
        if (fKeyUnfundedInPool || fWalletHasActiveZeroCoinSeat) {
            int nCoinLockQuota = Consensus::Params::ADAM_MODELD_COIN_LOCK_TRACK_QUOTA;
            int nFreeQuota = Consensus::Params::ADAM_MODELD_FREE_TRACK_QUOTA;
            Params().GetConsensus().GetAdamTrackQuotas(nCurH, nCoinLockQuota, nFreeQuota);
            (void)nFreeQuota;
            if (setOtherCoinLockKeys.size() >= (size_t)nCoinLockQuota || !IsCoinLockStaggerTurn(nCurH, pubkey)) {
                return;
            }
            // Only proceed if the wallet now holds matured funds (>= 100 confs) to upgrade to a 250 KRISTA Coin-Lock seat!
            CAmount nMatureCoinLockAvail = 0;
            std::vector<COutput> vCoins;
            pwallet->AvailableCoins(&vCoins, nullptr, ALL_COINS, true);
            for (const COutput& out : vCoins) {
                if (!out.fSpendable) continue;
                if (out.nDepth >= ADAM_COIN_LOCK_MIN_INPUT_DEPTH) {
                    nMatureCoinLockAvail += out.Value();
                }
            }
            const bool fCanUpgradeToCoinLock = (IsModelDActive(nCurH) && nMatureCoinLockAvail >= MINER_REGISTRATION_LOCK_AMOUNT + 1 * CENT);
            if (!fCanUpgradeToCoinLock) {
                return;
            }
            LogPrintf("AutoRegisterMiner: Upgrading unfunded validator seat to a 250 KRISTA Coin-Lock registration...\n");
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
                LogPrintf("AutoRegisterMiner: A Zero-Coin PoW registration transaction for this wallet is already in the mempool. Skipping.\n");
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
                            LogPrintf("AutoRegisterMiner: An unconfirmed Zero-Coin PoW registration transaction exists in the wallet. Skipping.\n");
                            return;
                        }
                    }
                }
            }
        }
    }

    static RecursiveMutex cs_last_reg_send;
    static int nNextRegRetryHeight = 0;
    {
        LOCK2(cs_main, cs_last_reg_send);
        if (nNextRegRetryHeight > 0 && chainActive.Height() < nNextRegRetryHeight) {
            // Backoff active from previous registration attempt or failure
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
    uint256 zeroChallengeHash;
    int64_t zeroLockTime = 0;
    CBLSPubKey zeroBlsPubKey;

    while (true) {
        if (ShutdownRequested() || !fGenerateBitcoins) return;
        CAmount nMatureCoinLockBal = 0;
        int nCurrentHeight = 0;
        std::set<CPubKey> setOtherCoinLockKeys;
        const std::vector<CPubKey> vPendingMempoolCoinLocks = CollectMempoolCoinLockKeys();
        {
            LOCK2(cs_main, pwallet->cs_wallet);
            nCurrentHeight = chainActive.Height();
            std::vector<COutput> vCoins;
            pwallet->AvailableCoins(&vCoins, nullptr, ALL_COINS, true);
            for (const COutput& out : vCoins) {
                if (out.fSpendable && out.nDepth >= ADAM_COIN_LOCK_MIN_INPUT_DEPTH) {
                    nMatureCoinLockBal += out.Value();
                }
            }
            std::vector<CAdamValidatorPoolInfo> curPool = GetAdamMinerPoolDetailed(nCurrentHeight);
            for (const auto& info : curPool) {
                if (pwallet->HaveKey(info.pubkey.GetID())) continue;
                if (info.track == "coin_lock") {
                    setOtherCoinLockKeys.insert(info.pubkey);
                }
            }
            for (const CPubKey& pkey : vPendingMempoolCoinLocks) {
                if (!pwallet->HaveKey(pkey.GetID())) {
                    setOtherCoinLockKeys.insert(pkey);
                }
            }
        }
        int nCoinLockQuota = Consensus::Params::ADAM_MODELD_COIN_LOCK_TRACK_QUOTA;
        int nFreeQuota = Consensus::Params::ADAM_MODELD_FREE_TRACK_QUOTA;
        Params().GetConsensus().GetAdamTrackQuotas(nCurrentHeight, nCoinLockQuota, nFreeQuota);
        (void)nFreeQuota;
        const bool fHasCoinLockQuotaRoom = (setOtherCoinLockKeys.size() < (size_t)nCoinLockQuota);
        const bool fCoinLockStaggerTurn = fWalletRenewingCoinLock || IsCoinLockStaggerTurn(nCurrentHeight, pubkey);
        const bool fShouldAutoSelectCoinLock = fHasCoinLockQuotaRoom && fCoinLockStaggerTurn;

        if (IsModelDActive(nCurrentHeight) && fShouldAutoSelectCoinLock && pubkey.IsCompressed() && nMatureCoinLockBal >= MINER_REGISTRATION_LOCK_AMOUNT + 1 * CENT) {
            // Renew our existing Coin-Lock seat or fill a vacant 250 KRISTA Coin-Lock quota slot!
            const int nCoinLockPeriodNow = ((Params().NetworkID() == CBaseChainParams::TESTNET || Params().NetworkID() == CBaseChainParams::REGTEST) &&
                                            IsModelDActive(nCurrentHeight + 1)) ? 100 : 2880;
            int64_t locktime = nCurrentHeight + nCoinLockPeriodNow + 20;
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
                                     << locktime << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                     << OP_DUP << OP_HASH160 << ToByteVector(pubkey.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
            nAmount = MINER_REGISTRATION_LOCK_AMOUNT;
            LogPrintf("AutoRegisterMiner: Selecting Coin-Lock (PoL) registration (lock amount: %d KRISTA, locktime: %d blocks)\n", MINER_REGISTRATION_LOCK_AMOUNT / COIN, locktime);
            break;
        } else {
            // Fallback to 0 KRISTA Free Entry Zero-Coin PoW registration (always open; pool cap 240)
            static const COutPoint zeroCoinSentinel(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);
            uint256 challengeHash;
            uint256 target;
            int64_t currentHeight = 0;
            int extraBits = 0;
            {
                LOCK(cs_main);
                CBlockIndex* pindexChallenge = chainActive.Tip();
                if (pindexChallenge) {
                    challengeHash = pindexChallenge->GetBlockHash();
                } else {
                    LogPrintf("AutoRegisterMiner: Chain tip is null. Cannot perform PoW registration.\n");
                    return;
                }
                currentHeight = pindexChallenge->nHeight;

                if (fKeyUnfundedInPool || fWalletHasActiveZeroCoinSeat) {
                    return;
                }
                if (!pubkey.IsCompressed()) {
                    LogPrintf("AutoRegisterMiner: Zero-Coin PoW requires a compressed public key.\n");
                    return;
                }
                nAmount = 0;
                target = GetAdaptiveZeroCoinPoWLimit(currentHeight + 1, pindexChallenge, nullptr, &extraBits);
                LOCK(mempool.cs);
                if (mempool.mapZeroCoinRegByPubKey.count(pubkey) > 0 ||
                    mempool.mapZeroCoinRegByPubKey.size() >= CTxMemPool::MAX_MEMPOOL_ZEROCOIN_REGS) {
                    LogPrintf("AutoRegisterMiner: Zero-Coin PoW registration for this key or mempool cap reached; deferring until next block.\n");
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
            BuildZeroCoinRegistrationHeaderPrefix(challengeHash, pubkey, powHeaderBuf, minerBlsPubKey);
            uint32_t nonce = 0;
            uint256 puzzleHash;
            LogPrintf("AutoRegisterMiner: Starting PoW search (Zero-Coin HashX11KVS, extra_bits=%d) for challenge %s...\n",
                      extraBits,
                      challengeHash.ToString());
            bool fOutdated = false;
            bool fAbortExit = false;
            uint32_t pollCount = 0;
            const int nSolverThreads = (int)GetArg("-genproclimit", -1);
            const int nMaxSearchBlockDrift = (currentHeight + 1 >= 1) ? 12 : 6;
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
                        std::vector<CAdamValidatorPoolInfo> poolNow = GetAdamMinerPoolDetailed(chainActive.Height());
                        for (const auto& info : poolNow) {
                            if (ComparePubKeys(info.pubkey, pubkey)) {
                                const bool fUpgradedOrRenewed = strInitialTrack.empty() ||
                                                                info.track != strInitialTrack ||
                                                                info.nUnlockHeight > nInitialUnlockHeight;
                                if (fUpgradedOrRenewed) {
                                    LogPrintf("AutoRegisterMiner: Key %s is now registered in the pool (track=%s, unlock=%lld). Aborting PoW search.\n",
                                              pubkey.GetID().ToString(), info.track, (long long)info.nUnlockHeight);
                                    fAbortExit = true;
                                    return true;
                                }
                                break;
                            }
                        }
                    }
                    if (ShutdownRequested() || !fGenerateBitcoins) {
                        fAbortExit = true;
                        return true;
                    }
                    {
                        LOCK(mempool.cs);
                        if (nAmount == 0 &&
                            (mempool.mapZeroCoinRegByPubKey.count(pubkey) > 0 ||
                             mempool.mapZeroCoinRegByPubKey.size() >= CTxMemPool::MAX_MEMPOOL_ZEROCOIN_REGS)) {
                            LogPrintf("AutoRegisterMiner: Zero-Coin PoW registration for this key or mempool cap reached. Deferring until next block.\n");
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

            int64_t locktime = currentHeight + GetZeroCoinRegPeriod(currentHeight + 1) + 20;
            zeroChallengeHash = challengeHash;
            zeroLockTime = locktime;
            zeroBlsPubKey = minerBlsPubKey;
            CDataStream ssNonce(SER_NETWORK, PROTOCOL_VERSION);
            ssNonce << nonce;
            scriptPubKey = CScript() << ToByteVector(minerBlsPubKey) << ToByteVector(minerBlsPoP) << OP_2DROP
                                     << std::vector<unsigned char>(ssNonce.begin(), ssNonce.end())
                                     << std::vector<unsigned char>(challengeHash.begin(), challengeHash.end())
                                     << std::vector<unsigned char>(pubkey.begin(), pubkey.end())
                                     << OP_DROP << OP_DROP << OP_DROP
                                     << locktime << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                     << OP_DUP << OP_HASH160 << ToByteVector(pubkey.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
            LogPrintf("AutoRegisterMiner: Selecting Free Entry Zero-Coin PoW registration (amount: %lld, locktime: %d blocks)\n", (long long)nAmount, locktime);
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
            LOCK(mempool.cs);
            if (mempool.mapZeroCoinRegByPubKey.count(pubkey) > 0 ||
                mempool.mapZeroCoinRegByPubKey.size() >= CTxMemPool::MAX_MEMPOOL_ZEROCOIN_REGS) {
                LogPrintf("AutoRegisterMiner: Zero-Coin PoW registration for this key or mempool cap reached; deferring until next block.\n");
                return;
            }
        }
        CKey minerPrivKey;
        {
            LOCK(pwallet->cs_wallet);
            if (!pwallet->GetKey(pubkey.GetID(), minerPrivKey) || !minerPrivKey.IsValid()) {
                LogPrintf("AutoRegisterMiner: Wallet key unavailable to sign Zero-Coin owner auth.\n");
                return;
            }
        }
        const uint256 authHash = ComputeZeroCoinOwnerAuthHash(pubkey, zeroBlsPubKey, zeroChallengeHash, zeroLockTime);
        std::vector<unsigned char> vchOwnerSig;
        if (!minerPrivKey.Sign(authHash, vchOwnerSig) || !pubkey.VerifyStrictDER(authHash, vchOwnerSig)) {
            LogPrintf("AutoRegisterMiner: Failed to sign Zero-Coin owner auth hash.\n");
            return;
        }
        CMutableTransaction mtx;
        mtx.nVersion = 1;
        mtx.nLockTime = 0;
        CTxIn txin;
        txin.prevout = zeroCoinSentinel;
        txin.scriptSig = CScript() << vchOwnerSig;
        mtx.vin.push_back(txin);
        CTxOut txout(0, scriptPubKey);
        mtx.vout.push_back(txout);
        wtx = CWalletTx(pwallet, mtx);
        wtx.fFromMe = true;
        created = true;
    } else {
        LOCK2(cs_main, pwallet->cs_wallet);
        if (nAmount == MINER_REGISTRATION_LOCK_AMOUNT) {
            const int nReqInputDepth = ADAM_COIN_LOCK_MIN_INPUT_DEPTH;
            CCoinControl regCoinControl;
            regCoinControl.fAllowOtherInputs = false;
            std::vector<COutput> vCoins;
            pwallet->AvailableCoins(&vCoins, nullptr, ALL_COINS, true);
            std::vector<COutput> vMature;
            for (const COutput& out : vCoins) {
                if (out.fSpendable && out.nDepth >= nReqInputDepth) {
                    vMature.push_back(out);
                }
            }
            std::sort(vMature.begin(), vMature.end(), [](const COutput& a, const COutput& b) {
                if (a.Value() != b.Value()) {
                    return a.Value() > b.Value();
                }
                return a.nDepth > b.nDepth;
            });
            CAmount nSelected = 0;
            size_t nSelectedCount = 0;
            CAmount nEstFee = COIN / 100;
            static constexpr size_t MAX_AUTOREG_INPUTS = 500;
            for (const COutput& out : vMature) {
                if (nSelectedCount >= MAX_AUTOREG_INPUTS) {
                    break;
                }
                regCoinControl.Select(COutPoint(out.tx->GetHash(), out.i));
                nSelected += out.Value();
                ++nSelectedCount;
                nEstFee = std::max<CAmount>(
                    COIN / 100,
                    ::minRelayTxFee.GetFee(nSelectedCount * 180 + 512) + CENT / 10);
                if (nSelected >= nAmount + nEstFee) {
                    break;
                }
            }
            if (!regCoinControl.HasSelected() || nSelected < nAmount + nEstFee) {
                LogPrintf("AutoRegisterMiner: Waiting for sufficient input UTXOs (%s/%s including est fee) with at least %d confirmations for registration.\n",
                          FormatMoney(nSelected), FormatMoney(nAmount + nEstFee), nReqInputDepth);
                {
                    LOCK(cs_last_reg_send);
                    nNextRegRetryHeight = chainActive.Height() + 20;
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
            nNextRegRetryHeight = chainActive.Height() + 20;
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
            nNextRegRetryHeight = chainActive.Height() + 20;
        }
        return;
    }

    {
        LOCK2(cs_main, cs_last_reg_send);
        nNextRegRetryHeight = chainActive.Height() + 50;
    }
    LogPrintf("AutoRegisterMiner: Successfully broadcasted registration transaction %s\n", wtx.GetHash().GetHex());
}
#else
bool TryAcquireMinerRegistrationSlot() { return false; }
void ReleaseMinerRegistrationSlot() {}
#endif // ENABLE_WALLET
