// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2014 The Bitcoin developers
// Copyright (c) 2014-2015 The Dash developers
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "wallet/walletdb.h"

#include "fs.h"

#include "base58.h"
#include "init.h"
#include "protocol.h"
#include "serialize.h"
#include "support/cleanse.h"
#include "sync.h"
#include "txdb.h"
#include "util.h"
#include "utiltime.h"
#include "wallet/wallet.h"
#include "wallet/walletmanager.h"
#include "crypto/bls.h"

#include <atomic>
#include <boost/scoped_ptr.hpp>
#include <boost/thread.hpp>
#include <cerrno>
#include <cstring>
#include <fstream>
#ifndef WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif


static uint64_t nAccountingEntryNumber = 0;

static std::atomic<unsigned int> nWalletDBUpdateCounter;

//
// CWalletDB
//

bool CWalletDB::WriteName(const std::string& strAddress, const std::string& strName)
{
    nWalletDBUpdateCounter++;
    return Write(std::make_pair(std::string("name"), strAddress), strName);
}

bool CWalletDB::EraseName(const std::string& strAddress)
{
    // This should only be used for sending addresses, never for receiving addresses,
    // receiving addresses must always have an address book entry if they're not change return.
    nWalletDBUpdateCounter++;
    return Erase(std::make_pair(std::string("name"), strAddress));
}

bool CWalletDB::WritePurpose(const std::string& strAddress, const std::string& strPurpose)
{
    nWalletDBUpdateCounter++;
    return Write(std::make_pair(std::string("purpose"), strAddress), strPurpose);
}

bool CWalletDB::ErasePurpose(const std::string& strPurpose)
{
    nWalletDBUpdateCounter++;
    return Erase(std::make_pair(std::string("purpose"), strPurpose));
}

bool CWalletDB::WriteTx(const CWalletTx& wtx)
{
    nWalletDBUpdateCounter++;
    return Write(std::make_pair(std::string("tx"), wtx.GetHash()), wtx);
}

bool CWalletDB::EraseTx(uint256 hash)
{
    nWalletDBUpdateCounter++;
    return Erase(std::make_pair(std::string("tx"), hash));
}

bool CWalletDB::WriteKey(const CPubKey& vchPubKey, const CPrivKey& vchPrivKey, const CKeyMetadata& keyMeta)
{
    nWalletDBUpdateCounter++;

    if (!Write(std::make_pair(std::string("keymeta"), vchPubKey),
            keyMeta, false))
        return false;

    // hash pubkey/privkey to accelerate wallet load (without extra heap copy of vchPrivKey)
    uint256 keyHash;
    CHash256()
        .Write(vchPubKey.begin(), vchPubKey.size())
        .Write(vchPrivKey.data(), vchPrivKey.size())
        .Finalize(keyHash.begin());

    return Write(std::make_pair(std::string("key"), vchPubKey), std::make_pair(vchPrivKey, keyHash), false);
}

bool CWalletDB::WriteBLSKey(const CKeyID& keyid, const CBLSSecretKey& blsKey)
{
    nWalletDBUpdateCounter++;
    return Write(std::make_pair(std::string("blskey"), keyid), blsKey, true);
}

bool CWalletDB::WriteCryptedBLSKey(const CKeyID& keyid, const std::vector<unsigned char>& vchCryptedSecret)
{
    nWalletDBUpdateCounter++;
    if (!Write(std::make_pair(std::string("cblskey"), keyid), vchCryptedSecret, true)) {
        return false;
    }
    Erase(std::make_pair(std::string("blskey"), keyid));
    return true;
}

bool CWalletDB::ReadBLSKey(const CKeyID& keyid, CBLSSecretKey& blsKey)
{
    return Read(std::make_pair(std::string("blskey"), keyid), blsKey);
}

bool CWalletDB::EraseBLSKey(const CKeyID& keyid)
{
    nWalletDBUpdateCounter++;
    return Erase(std::make_pair(std::string("blskey"), keyid));
}

bool CWalletDB::WriteKeyMetadata(const CPubKey& vchPubKey, const CKeyMetadata& keyMeta) {
    nWalletDBUpdateCounter++;

    return Write(std::make_pair(std::string("keymeta"), vchPubKey), keyMeta, true);
}

bool CWalletDB::WriteCryptedKey(const CPubKey& vchPubKey,
    const std::vector<unsigned char>& vchCryptedSecret,
    const CKeyMetadata& keyMeta)
{
    const bool fEraseUnencryptedKey = true;
    nWalletDBUpdateCounter++;

    if (!Write(std::make_pair(std::string("keymeta"), vchPubKey),
            keyMeta))
        return false;

    if (!Write(std::make_pair(std::string("ckey"), vchPubKey), vchCryptedSecret, false))
        return false;
    if (fEraseUnencryptedKey) {
        Erase(std::make_pair(std::string("key"), vchPubKey));
        Erase(std::make_pair(std::string("wkey"), vchPubKey));
    }
    return true;
}

bool CWalletDB::WriteMasterKey(unsigned int nID, const CMasterKey& kMasterKey)
{
    nWalletDBUpdateCounter++;
    return Write(std::make_pair(std::string("mkey"), nID), kMasterKey, true);
}

bool CWalletDB::WriteCScript(const uint160& hash, const CScript& redeemScript)
{
    nWalletDBUpdateCounter++;
    return Write(std::make_pair(std::string("cscript"), hash), *(const CScriptBase*)(&redeemScript), false);
}

bool CWalletDB::WriteWatchOnly(const CScript& dest)
{
    nWalletDBUpdateCounter++;
    return Write(std::make_pair(std::string("watchs"), *(const CScriptBase*)(&dest)), '1');
}

bool CWalletDB::EraseWatchOnly(const CScript& dest)
{
    nWalletDBUpdateCounter++;
    return Erase(std::make_pair(std::string("watchs"), *(const CScriptBase*)(&dest)));
}

bool CWalletDB::WriteMultiSig(const CScript& dest)
{
    nWalletDBUpdateCounter++;
    return Write(std::make_pair(std::string("multisig"), *(const CScriptBase*)(&dest)), '1');
}

bool CWalletDB::EraseMultiSig(const CScript& dest)
{
    nWalletDBUpdateCounter++;
    return Erase(std::make_pair(std::string("multisig"), *(const CScriptBase*)(&dest)));
}

bool CWalletDB::WriteBestBlock(const CBlockLocator& locator)
{
    nWalletDBUpdateCounter++;
    Write(std::string("bestblock"), CBlockLocator()); // Write empty block locator so versions that require a merkle branch automatically rescan
    return Write(std::string("bestblock_nomerkle"), locator);
}

bool CWalletDB::ReadBestBlock(CBlockLocator& locator)
{
    if (Read(std::string("bestblock"), locator) && !locator.vHave.empty()) return true;
    return Read(std::string("bestblock_nomerkle"), locator);
}

bool CWalletDB::WriteOrderPosNext(int64_t nOrderPosNext)
{
    nWalletDBUpdateCounter++;
    return Write(std::string("orderposnext"), nOrderPosNext);
}

bool CWalletDB::WriteStakeSplitThreshold(const CAmount& nStakeSplitThreshold)
{
    nWalletDBUpdateCounter++;
    return Write(std::string("stakeSplitThreshold"), nStakeSplitThreshold);
}

bool CWalletDB::WriteUseCustomFee(bool fUse)
{
    nWalletDBUpdateCounter++;
    return Write(std::string("fUseCustomFee"), fUse);
}

bool CWalletDB::WriteCustomFeeValue(const CAmount& nFee)
{
    nWalletDBUpdateCounter++;
    return Write(std::string("nCustomFee"), nFee);
}


bool CWalletDB::WriteAutoCombineSettings(bool fEnable, CAmount nCombineThreshold)
{
    nWalletDBUpdateCounter++;
    std::pair<bool, CAmount> pSettings;
    pSettings.first = fEnable;
    pSettings.second = nCombineThreshold;
    return Write(std::string("autocombinesettings"), pSettings, true);
}

bool CWalletDB::ReadPool(int64_t nPool, CKeyPool& keypool)
{
    return Read(std::make_pair(std::string("pool"), nPool), keypool);
}

bool CWalletDB::WritePool(int64_t nPool, const CKeyPool& keypool)
{
    nWalletDBUpdateCounter++;
    return Write(std::make_pair(std::string("pool"), nPool), keypool);
}

bool CWalletDB::ErasePool(int64_t nPool)
{
    nWalletDBUpdateCounter++;
    return Erase(std::make_pair(std::string("pool"), nPool));
}

bool CWalletDB::WriteMinVersion(int nVersion)
{
    return Write(std::string("minversion"), nVersion);
}

bool CWalletDB::WriteWalletFlags(uint64_t nFlags)
{
    nWalletDBUpdateCounter++;
    return Write(std::string("flags"), nFlags);
}

bool CWalletDB::WriteHDChain(const CHDChain& chain)
{
    nWalletDBUpdateCounter++;
    std::string key = std::string("hdchain");
    return Write(key, chain);
}

bool CWalletDB::WriteHDPurposeCounter(uint32_t purpose, uint8_t changeType, uint32_t counter)
{
    nWalletDBUpdateCounter++;
    return Write(std::make_pair(std::string("hdpurpose"), std::make_pair(purpose, changeType)), counter);
}

bool CWalletDB::WriteDescriptor(const uint256& id, const WalletDescriptorRecord& rec)
{
    nWalletDBUpdateCounter++;
    return Write(std::make_pair(std::string("desc"), id), rec);
}

bool CWalletDB::EraseDescriptor(const uint256& id)
{
    nWalletDBUpdateCounter++;
    return Erase(std::make_pair(std::string("desc"), id));
}

bool CWalletDB::WriteDescExtKey(const uint256& id, const std::vector<unsigned char>& extKeyBytes)
{
    nWalletDBUpdateCounter++;
    return Write(std::make_pair(std::string("desckey"), id), extKeyBytes, true);
}

bool CWalletDB::WriteCryptedDescExtKey(const uint256& id, const std::vector<unsigned char>& vchCryptedSecret)
{
    nWalletDBUpdateCounter++;
    if (!Write(std::make_pair(std::string("cdesckey"), id), vchCryptedSecret, true)) {
        return false;
    }
    Erase(std::make_pair(std::string("desckey"), id));
    return true;
}

bool CWalletDB::ReadDescExtKey(const uint256& id, std::vector<unsigned char>& extKeyBytesOut)
{
    return Read(std::make_pair(std::string("desckey"), id), extKeyBytesOut);
}

bool CWalletDB::EraseDescExtKey(const uint256& id)
{
    nWalletDBUpdateCounter++;
    return Erase(std::make_pair(std::string("desckey"), id));
}

bool CWalletDB::ReadAccount(const std::string& strAccount, CAccount& account)
{
    account.SetNull();
    return Read(std::make_pair(std::string("acc"), strAccount), account);
}

bool CWalletDB::WriteAccount(const std::string& strAccount, const CAccount& account)
{
    return Write(std::make_pair(std::string("acc"), strAccount), account);
}

bool CWalletDB::EraseAccount(const std::string& strAccount)
{
    return Erase(std::make_pair(std::string("acc"), strAccount));
}

bool CWalletDB::WriteAccountingEntry(const uint64_t nAccEntryNum, const CAccountingEntry& acentry)
{
    return Write(std::make_pair(std::string("acentry"), std::make_pair(acentry.strAccount, nAccEntryNum)), acentry);
}

bool CWalletDB::WriteAccountingEntry_Backend(const CAccountingEntry& acentry)
{
    return WriteAccountingEntry(++nAccountingEntryNumber, acentry);
}

CAmount CWalletDB::GetAccountCreditDebit(const std::string& strAccount)
{
    std::list<CAccountingEntry> entries;
    ListAccountCreditDebit(strAccount, entries);

    CAmount nCreditDebit = 0;
    for (const CAccountingEntry& entry : entries)
        nCreditDebit += entry.nCreditDebit;

    return nCreditDebit;
}

void CWalletDB::ListAccountCreditDebit(const std::string& strAccount, std::list<CAccountingEntry>& entries)
{
    bool fAllAccounts = (strAccount == "*");

    std::unique_ptr<CDBCursor> pcursor = GetCursor();
    if (!pcursor)
        throw std::runtime_error("CWalletDB::ListAccountCreditDebit() : cannot create DB cursor");
    unsigned int fFlags = DB_SET_RANGE;
    while (true) {
        // Read next record
        CDataStream ssKey(SER_DISK, CLIENT_VERSION);
        if (fFlags == DB_SET_RANGE)
            ssKey << std::make_pair(std::string("acentry"), std::make_pair((fAllAccounts ? std::string("") : strAccount), uint64_t(0)));
        CDataStream ssValue(SER_DISK, CLIENT_VERSION);
        int ret = ReadAtCursor(pcursor.get(), ssKey, ssValue, fFlags);
        fFlags = DB_NEXT;
        if (ret == DB_NOTFOUND)
            break;
        else if (ret != 0) {
            pcursor->close();
            throw std::runtime_error("CWalletDB::ListAccountCreditDebit() : error scanning DB");
        }

        // Unserialize
        std::string strType;
        ssKey >> strType;
        if (strType != "acentry")
            break;
        CAccountingEntry acentry;
        ssKey >> acentry.strAccount;
        if (!fAllAccounts && acentry.strAccount != strAccount)
            break;

        ssValue >> acentry;
        ssKey >> acentry.nEntryNo;
        entries.push_back(acentry);
    }

    pcursor->close();
}

DBErrors CWalletDB::ReorderTransactions(CWallet* pwallet)
{
    LOCK(pwallet->cs_wallet);
    // Old wallets didn't have any defined order for transactions
    // Probably a bad idea to change the output of this

    // First: get all CWalletTx and CAccountingEntry into a sorted-by-time multimap.
    typedef std::pair<CWalletTx*, CAccountingEntry*> TxPair;
    typedef std::multimap<int64_t, TxPair> TxItems;
    TxItems txByTime;

    for (std::map<uint256, CWalletTx>::iterator it = pwallet->mapWallet.begin(); it != pwallet->mapWallet.end(); ++it) {
        CWalletTx* wtx = &((*it).second);
        txByTime.insert(std::make_pair(wtx->nTimeReceived, TxPair(wtx, (CAccountingEntry*)0)));
    }
    std::list<CAccountingEntry> acentries;
    ListAccountCreditDebit("", acentries);
    for (CAccountingEntry& entry : acentries) {
        txByTime.insert(std::make_pair(entry.nTime, TxPair((CWalletTx*)0, &entry)));
    }

    int64_t& nOrderPosNext = pwallet->nOrderPosNext;
    nOrderPosNext = 0;
    std::vector<int64_t> nOrderPosOffsets;
    for (TxItems::iterator it = txByTime.begin(); it != txByTime.end(); ++it) {
        CWalletTx* const pwtx = (*it).second.first;
        CAccountingEntry* const pacentry = (*it).second.second;
        int64_t& nOrderPos = (pwtx != 0) ? pwtx->nOrderPos : pacentry->nOrderPos;

        if (nOrderPos == -1) {
            nOrderPos = nOrderPosNext++;
            nOrderPosOffsets.push_back(nOrderPos);

            if (pwtx) {
                if (!WriteTx(*pwtx))
                    return DB_LOAD_FAIL;
            } else if (!WriteAccountingEntry(pacentry->nEntryNo, *pacentry))
                return DB_LOAD_FAIL;
        } else {
            int64_t nOrderPosOff = 0;
            for (const int64_t& nOffsetStart : nOrderPosOffsets) {
                if (nOrderPos >= nOffsetStart)
                    ++nOrderPosOff;
            }
            nOrderPos += nOrderPosOff;
            nOrderPosNext = std::max(nOrderPosNext, nOrderPos + 1);

            if (!nOrderPosOff)
                continue;

            // Since we're changing the order, write it back
            if (pwtx) {
                if (!WriteTx(*pwtx))
                    return DB_LOAD_FAIL;
            } else if (!WriteAccountingEntry(pacentry->nEntryNo, *pacentry))
                return DB_LOAD_FAIL;
        }
    }
    WriteOrderPosNext(nOrderPosNext);

    return DB_LOAD_OK;
}

class CWalletScanState
{
public:
    unsigned int nKeys;
    unsigned int nCKeys;
    unsigned int nKeyMeta;
    unsigned int nZKeys;
    unsigned int nZKeyMeta;
    unsigned int nSapZAddrs;
    bool fIsEncrypted;
    bool fAnyUnordered;
    int nFileVersion;
    std::vector<uint256> vWalletUpgrade;

    CWalletScanState()
    {
        nKeys = nCKeys = nKeyMeta = nZKeys = nZKeyMeta = nSapZAddrs = 0;
        fIsEncrypted = false;
        fAnyUnordered = false;
        nFileVersion = 0;
    }
};

bool ReadKeyValue(CWallet* pwallet, CDataStream& ssKey, CDataStream& ssValue, CWalletScanState& wss, std::string& strType, std::string& strErr)
{
    try {
        // Unserialize
        // Taking advantage of the fact that pair serialization
        // is just the two items serialized one after the other
        ssKey >> strType;
        if (strType == "name") {
            std::string strAddress;
            ssKey >> strAddress;
            ssValue >> pwallet->mapAddressBook[DecodeDestination(strAddress)].name;
        } else if (strType == "purpose") {
            std::string strAddress;
            ssKey >> strAddress;
            ssValue >> pwallet->mapAddressBook[DecodeDestination(strAddress)].purpose;
        } else if (strType == "tx") {
            uint256 hash;
            ssKey >> hash;
            CWalletTx wtx;
            ssValue >> wtx;
            if (wtx.GetHash() != hash)
                return false;

            // Undo serialize changes in 31600
            if (31404 <= wtx.fTimeReceivedIsTxTime && wtx.fTimeReceivedIsTxTime <= 31703) {
                if (!ssValue.empty()) {
                    char fTmp;
                    char fUnused;
                    ssValue >> fTmp >> fUnused >> wtx.strFromAccount;
                    strErr = strprintf("LoadWallet() upgrading tx ver=%d %d '%s' %s",
                        wtx.fTimeReceivedIsTxTime, fTmp, wtx.strFromAccount, hash.ToString());
                    wtx.fTimeReceivedIsTxTime = fTmp;
                } else {
                    strErr = strprintf("LoadWallet() repairing tx ver=%d %s", wtx.fTimeReceivedIsTxTime, hash.ToString());
                    wtx.fTimeReceivedIsTxTime = 0;
                }
                wss.vWalletUpgrade.push_back(hash);
            }

            if (wtx.nOrderPos == -1)
                wss.fAnyUnordered = true;

            pwallet->LoadToWallet(wtx);
        } else if (strType == "acentry") {
            std::string strAccount;
            ssKey >> strAccount;
            uint64_t nNumber;
            ssKey >> nNumber;
            if (nNumber > nAccountingEntryNumber)
                nAccountingEntryNumber = nNumber;

            if (!wss.fAnyUnordered) {
                CAccountingEntry acentry;
                ssValue >> acentry;
                if (acentry.nOrderPos == -1)
                    wss.fAnyUnordered = true;
            }
        } else if (strType == "watchs") {
            CScript script;
            ssKey >> *(CScriptBase*)(&script);
            char fYes;
            ssValue >> fYes;
            if (fYes == '1')
                pwallet->LoadWatchOnly(script);

            // Watch-only addresses have no birthday information for now,
            // so set the wallet birthday to the beginning of time.
            pwallet->nTimeFirstKey = 1;
        } else if (strType == "blskey") {
            CKeyID keyid;
            ssKey >> keyid;
            CBLSSecretKey blsKey;
            ssValue >> blsKey;
            pwallet->LoadBLSKey(keyid, blsKey);
            blsKey.Reset();
        } else if (strType == "key" || strType == "wkey") {
            CPubKey vchPubKey;
            ssKey >> vchPubKey;
            if (!vchPubKey.IsValid()) {
                strErr = "Error reading wallet database: CPubKey corrupt";
                return false;
            }
            CKey key;
            CPrivKey pkey;
            uint256 hash;

            if (strType == "key") {
                wss.nKeys++;
                ssValue >> pkey;
            } else {
                CWalletKey wkey;
                ssValue >> wkey;
                pkey = wkey.vchPrivKey;
            }

            // Old wallets store keys as "key" [pubkey] => [privkey]
            // ... which was slow for wallets with lots of keys, because the public key is re-derived from the private key
            // using EC operations as a checksum.
            // Newer wallets store keys as "key"[pubkey] => [privkey][hash(pubkey,privkey)], which is much faster while
            // remaining backwards-compatible.
            try {
                ssValue >> hash;
            } catch (...) {
            }

            bool fSkipCheck = false;

            if (!hash.IsNull()) {
                // hash pubkey/privkey to accelerate wallet load without extra plaintext copy
                uint256 computedHash;
                CHash256()
                    .Write(vchPubKey.begin(), vchPubKey.size())
                    .Write(pkey.data(), pkey.size())
                    .Finalize(computedHash.begin());

                if (computedHash != hash) {
                    strErr = "Error reading wallet database: CPubKey/CPrivKey corrupt";
                    return false;
                }

                fSkipCheck = true;
            }

            if (!key.Load(pkey, vchPubKey, fSkipCheck)) {
                strErr = "Error reading wallet database: CPrivKey corrupt";
                return false;
            }
            if (!pwallet->LoadKey(key, vchPubKey)) {
                strErr = "Error reading wallet database: LoadKey failed";
                return false;
            }
        } else if (strType == "mkey") {
            unsigned int nID;
            ssKey >> nID;
            CMasterKey kMasterKey;
            ssValue >> kMasterKey;
            if (pwallet->mapMasterKeys.count(nID) != 0) {
                strErr = strprintf("Error reading wallet database: duplicate CMasterKey id %u", nID);
                return false;
            }
            pwallet->mapMasterKeys[nID] = kMasterKey;
            if (pwallet->nMasterKeyMaxID < nID)
                pwallet->nMasterKeyMaxID = nID;
        } else if (strType == "ckey") {
            CPubKey vchPubKey;
            ssKey >> vchPubKey;
            std::vector<unsigned char> vchPrivKey;
            ssValue >> vchPrivKey;
            wss.nCKeys++;

            if (!pwallet->LoadCryptedKey(vchPubKey, vchPrivKey)) {
                strErr = "Error reading wallet database: LoadCryptedKey failed";
                return false;
            }
            wss.fIsEncrypted = true;
        } else if (strType == "cblskey") {
            CKeyID keyid;
            ssKey >> keyid;
            std::vector<unsigned char> vchCryptedSecret;
            ssValue >> vchCryptedSecret;
            if (!pwallet->LoadCryptedBLSKey(keyid, vchCryptedSecret)) {
                strErr = "Error reading wallet database: LoadCryptedBLSKey failed";
                return false;
            }
            wss.fIsEncrypted = true;
        } else if (strType == "keymeta") {
            CPubKey vchPubKey;
            ssKey >> vchPubKey;
            CKeyMetadata keyMeta;
            ssValue >> keyMeta;
            wss.nKeyMeta++;

            pwallet->LoadKeyMetadata(vchPubKey, keyMeta);

            // find earliest key creation time, as wallet birthday
            if (!pwallet->nTimeFirstKey ||
                (keyMeta.nCreateTime < pwallet->nTimeFirstKey))
                pwallet->nTimeFirstKey = keyMeta.nCreateTime;
        } else if (strType == "defaultkey") {
            // We don't want or need the default key, but if there is one set,
            // we want to make sure that it is valid so that we can detect corruption
            CPubKey vchPubKey;
            ssValue >> vchPubKey;
            if (!vchPubKey.IsValid()) {
                strErr = "Error reading wallet database: Default Key corrupt";
                return false;
            }
        } else if (strType == "pool") {
            int64_t nIndex;
            ssKey >> nIndex;
            CKeyPool keypool;
            ssValue >> keypool;
            pwallet->GetScriptPubKeyMan()->LoadKeyPool(nIndex, keypool);
        } else if (strType == "version") {
            ssValue >> wss.nFileVersion;
            if (wss.nFileVersion == 10300)
                wss.nFileVersion = 300;
        } else if (strType == "cscript") {
            uint160 hash;
            ssKey >> hash;
            CScript script;
            ssValue >> *(CScriptBase*)(&script);
            if (!pwallet->LoadCScript(script)) {
                strErr = "Error reading wallet database: LoadCScript failed";
                return false;
            }
        } else if (strType == "orderposnext") {
            ssValue >> pwallet->nOrderPosNext;
        } else if (strType == "stakeSplitThreshold") {
            ssValue >> pwallet->nStakeSplitThreshold;
            // originally saved as integer
            if (pwallet->nStakeSplitThreshold < COIN)
                pwallet->nStakeSplitThreshold *= COIN;
        } else if (strType == "fUseCustomFee") {
            ssValue >> pwallet->fUseCustomFee;
        } else if (strType == "nCustomFee") {
            ssValue >> pwallet->nCustomFee;
        } else if (strType == "autocombinesettings") {
            std::pair<bool, CAmount> pSettings;
            ssValue >> pSettings;
            pwallet->fCombineDust = pSettings.first;
            pwallet->nAutoCombineThreshold = pSettings.second;
        } else if (strType == "destdata") {
            std::string strAddress, strKey, strValue;
            ssKey >> strAddress;
            ssKey >> strKey;
            ssValue >> strValue;
            if (!pwallet->LoadDestData(DecodeDestination(strAddress), strKey, strValue)) {
                strErr = "Error reading wallet database: LoadDestData failed";
                return false;
            }
        } else if (strType == "hdchain") { // Regular key chain counter
            CHDChain chain;
            ssValue >> chain;
            pwallet->GetScriptPubKeyMan()->SetHDChain(chain, true);
        } else if (strType == "hdpurpose") {
            std::pair<uint32_t, uint8_t> pkey;
            uint32_t counter = 0;
            ssKey >> pkey;
            ssValue >> counter;
            pwallet->GetScriptPubKeyMan()->LoadPurposeCounter(pkey.first, pkey.second, counter);
        } else if (strType == "desc") {
            uint256 id;
            WalletDescriptorRecord rec;
            ssKey >> id;
            ssValue >> rec;
            pwallet->LoadDescriptor(id, rec);
        } else if (strType == "desckey") {
            uint256 id;
            std::vector<unsigned char> rawExt;
            ssKey >> id;
            ssValue >> rawExt;
            if (rawExt.empty() || (rawExt.size() % BIP32_EXTKEY_SIZE) != 0) {
                if (!rawExt.empty()) memory_cleanse(rawExt.data(), rawExt.size());
                strErr = "Error reading wallet database: desckey corrupt";
                return false;
            }
            std::vector<CExtKey> extKeys;
            extKeys.reserve(rawExt.size() / BIP32_EXTKEY_SIZE);
            for (size_t off = 0; off < rawExt.size(); off += BIP32_EXTKEY_SIZE) {
                CExtKey ek;
                ek.Decode(rawExt.data() + off);
                if (!ek.key.IsValid()) {
                    memory_cleanse(rawExt.data(), rawExt.size());
                    strErr = "Error reading wallet database: desckey contains invalid key";
                    return false;
                }
                extKeys.push_back(std::move(ek));
            }
            memory_cleanse(rawExt.data(), rawExt.size());
            pwallet->LoadDescExtKeys(id, extKeys);
        } else if (strType == "cdesckey") {
            uint256 id;
            std::vector<unsigned char> encExt;
            ssKey >> id;
            ssValue >> encExt;
            pwallet->LoadCryptedDescExtKey(id, encExt);
            wss.fIsEncrypted = true;
        } else if (strType == "mnmeta") {
            COutPoint outpoint;
            ssKey >> outpoint;
            CMasternodeWalletRecord record;
            ssValue >> record;
            if (record.collateralOutpoint.IsNull()) {
                record.collateralOutpoint = outpoint;
            }
            pwallet->LoadMasternodeMeta(outpoint, record);
        } else if (strType == "spmeta") {
            SilentPaymentWalletMeta meta;
            ssValue >> meta;
            pwallet->LoadSilentPaymentMeta(meta);
        } else if (strType == "splabel") {
            uint32_t labelIdx = 0;
            std::string labelName;
            ssKey >> labelIdx;
            ssValue >> labelName;
            pwallet->LoadSilentPaymentLabel(labelIdx, labelName);
        } else if (strType == "spkey") {
            CXOnlyPubKey outputXOnly;
            CKeyID keyID;
            ssKey >> outputXOnly;
            ssValue >> keyID;
            pwallet->LoadSilentPaymentOutputKey(outputXOnly, keyID);
        } else if (strType == "flags") {
            uint64_t nFlags = 0;
            ssValue >> nFlags;
            pwallet->LoadWalletFlags(nFlags);
        }
    } catch (...) {
        return false;
    }
    return true;
}

static bool IsKeyType(std::string strType)
{
    return (strType == "key" || strType == "wkey" ||
            strType == "mkey" || strType == "ckey" ||
            strType == "blskey" || strType == "cblskey" ||
            strType == "desckey" || strType == "cdesckey" ||
            strType == "spmeta" || strType == "spkey" ||
            strType == "sapzkey" || strType == "csapzkey");
}

DBErrors CWalletDB::LoadWallet(CWallet* pwallet)
{
    CWalletScanState wss;
    bool fNoncriticalErrors = false;
    DBErrors result = DB_LOAD_OK;

    LOCK(pwallet->cs_wallet);
    try {
        int nMinVersion = 0;
        if (Read((std::string) "minversion", nMinVersion)) {
            if (nMinVersion > CLIENT_VERSION)
                return DB_TOO_NEW;
            pwallet->LoadMinVersion(nMinVersion);
        }

        // Get cursor
        std::unique_ptr<CDBCursor> pcursor = GetCursor();
        if (!pcursor) {
            LogPrintf("Error getting wallet database cursor\n");
            return DB_CORRUPT;
        }

        while (true) {
            // Read next record
            CDataStream ssKey(SER_DISK, CLIENT_VERSION);
            CDataStream ssValue(SER_DISK, CLIENT_VERSION);
            int ret = ReadAtCursor(pcursor.get(), ssKey, ssValue);
            if (ret == DB_NOTFOUND)
                break;
            else if (ret != 0) {
                LogPrintf("Error reading next record from wallet database\n");
                return DB_CORRUPT;
            }

            // Try to be tolerant of single corrupt records:
            std::string strType, strErr;
            if (!ReadKeyValue(pwallet, ssKey, ssValue, wss, strType, strErr)) {
                // losing keys is considered a catastrophic error, anything else
                // we assume the user can live with:
                if (IsKeyType(strType) || strType == "defaultkey")
                    result = DB_CORRUPT;
                else {
                    std::cout << strType << " - " << strErr << std::endl;
                    // Leave other errors alone, if we try to fix them we might make things worse.
                    fNoncriticalErrors = true; // ... but do warn the user there is something wrong.
                    if (strType == "tx")
                        // Rescan if there is a bad transaction record:
                        SoftSetBoolArg("-rescan", true);
                }
            }
            if (!strErr.empty())
                LogPrintf("%s\n", strErr);
        }
        pcursor->close();
    } catch (const boost::thread_interrupted&) {
        throw;
    } catch (...) {
        result = DB_CORRUPT;
    }

    if (fNoncriticalErrors && result == DB_LOAD_OK)
        result = DB_NONCRITICAL_ERROR;

    // For encrypted wallets (including upgrades from v1.5.8.0 where BLS keys were stored
    // as plaintext "blskey"), never keep unencrypted BLS/descriptor ext keys in RAM while locked.
    // Remove duplicate plaintext entries if encrypted version already exists (only when DB_LOAD_OK),
    // and ALWAYS purge plaintext RAM entries and mark legacy keys for migration on first Unlock().
    const bool fWalletEncrypted = wss.fIsEncrypted || (wss.nCKeys > 0) || pwallet->IsCrypted() ||
                                  !pwallet->mapMasterKeys.empty() || !pwallet->mapCryptedBLSKeys.empty() ||
                                  !pwallet->mapCryptedDescriptorExtKeys.empty();
    if (fWalletEncrypted && !pwallet->mapBLSKeys.empty()) {
        std::vector<CKeyID> vDuplicatePlain;
        for (auto& kv : pwallet->mapBLSKeys) {
            if (pwallet->mapCryptedBLSKeys.count(kv.first) > 0) {
                vDuplicatePlain.push_back(kv.first);
            } else {
                pwallet->setLegacyUnencryptedBLSKeys.insert(kv.first);
            }
            kv.second.Reset();
        }
        pwallet->mapBLSKeys.clear();
        if (result == DB_LOAD_OK) {
            for (const CKeyID& dupId : vDuplicatePlain) {
                EraseBLSKey(dupId);
            }
        }
    }
    if (fWalletEncrypted && !pwallet->mapDescriptorExtKeys.empty()) {
        std::vector<uint256> vDupDesc;
        for (const auto& kv : pwallet->mapDescriptorExtKeys) {
            if (pwallet->mapCryptedDescriptorExtKeys.count(kv.first) > 0) {
                vDupDesc.push_back(kv.first);
            } else {
                pwallet->setLegacyUnencryptedDescExtKeys.insert(kv.first);
            }
        }
        pwallet->mapDescriptorExtKeys.clear();
        if (result == DB_LOAD_OK) {
            for (const uint256& dupId : vDupDesc) {
                EraseDescExtKey(dupId);
            }
        }
    }

    // Any wallet corruption at all: skip any further rewriting or upgrading.
    if (result != DB_LOAD_OK)
        return result;

    LogPrintf("nFileVersion = %d\n", wss.nFileVersion);

    LogPrintf("Keys: %u plaintext, %u encrypted, %u w/ metadata, %u total\n",
        wss.nKeys, wss.nCKeys, wss.nKeyMeta, wss.nKeys + wss.nCKeys);

    LogPrintf("ZKeys: %u plaintext, -- encrypted, %u w/metadata, %u total\n",
              wss.nZKeys, wss.nZKeyMeta, wss.nZKeys + 0);

    // nTimeFirstKey is only reliable if all keys have metadata
    if ((wss.nKeys + wss.nCKeys) != wss.nKeyMeta)
        pwallet->nTimeFirstKey = 1; // 0 would be considered 'no value'

    for (uint256 hash : wss.vWalletUpgrade)
        WriteTx(pwallet->mapWallet[hash]);

    // Rewrite encrypted wallets of versions 0.4.0 and 0.5.0rc:
    if (wss.fIsEncrypted && (wss.nFileVersion == 40000 || wss.nFileVersion == 50000))
        return DB_NEED_REWRITE;

    if (wss.nFileVersion < CLIENT_VERSION) // Update
        WriteVersion(CLIENT_VERSION);

    if (wss.fAnyUnordered)
        result = ReorderTransactions(pwallet);

    pwallet->laccentries.clear();
    ListAccountCreditDebit("*", pwallet->laccentries);
    for (CAccountingEntry& entry : pwallet->laccentries) {
        pwallet->wtxOrdered.insert(std::make_pair(entry.nOrderPos, CWallet::TxPair((CWalletTx*)0, &entry)));
    }

    return result;
}

DBErrors CWalletDB::FindWalletTx(CWallet* pwallet, std::vector<uint256>& vTxHash, std::vector<CWalletTx>& vWtx)
{
    bool fNoncriticalErrors = false;
    DBErrors result = DB_LOAD_OK;

    try {
        LOCK(pwallet->cs_wallet);
        int nMinVersion = 0;
        if (Read((std::string) "minversion", nMinVersion)) {
            if (nMinVersion > CLIENT_VERSION)
                return DB_TOO_NEW;
            pwallet->LoadMinVersion(nMinVersion);
        }

        // Get cursor
        std::unique_ptr<CDBCursor> pcursor = GetCursor();
        if (!pcursor) {
            LogPrintf("Error getting wallet database cursor\n");
            return DB_CORRUPT;
        }

        while (true) {
            // Read next record
            CDataStream ssKey(SER_DISK, CLIENT_VERSION);
            CDataStream ssValue(SER_DISK, CLIENT_VERSION);
            int ret = ReadAtCursor(pcursor.get(), ssKey, ssValue);
            if (ret == DB_NOTFOUND)
                break;
            else if (ret != 0) {
                LogPrintf("Error reading next record from wallet database\n");
                return DB_CORRUPT;
            }

            std::string strType;
            ssKey >> strType;
            if (strType == "tx") {
                uint256 hash;
                ssKey >> hash;

                CWalletTx wtx;
                ssValue >> wtx;

                vTxHash.push_back(hash);
                vWtx.push_back(wtx);
            }
        }
        pcursor->close();
    } catch (const boost::thread_interrupted&) {
        throw;
    } catch (...) {
        result = DB_CORRUPT;
    }

    if (fNoncriticalErrors && result == DB_LOAD_OK)
        result = DB_NONCRITICAL_ERROR;

    return result;
}

DBErrors CWalletDB::ZapWalletTx(CWallet* pwallet, std::vector<CWalletTx>& vWtx)
{
    // build list of wallet TXs
    std::vector<uint256> vTxHash;
    DBErrors err = FindWalletTx(pwallet, vTxHash, vWtx);
    if (err != DB_LOAD_OK)
        return err;

    // erase each wallet TX
    for (uint256& hash : vTxHash) {
        if (!EraseTx(hash))
            return DB_CORRUPT;
    }

    return DB_LOAD_OK;
}

void ThreadFlushWalletDB()
{
    // Make this thread recognisable as the wallet flushing thread
    util::ThreadRename("kristatech-wallet");

    static bool fOneThread;
    if (fOneThread)
        return;
    fOneThread = true;
    if (!GetBoolArg("-flushwallet", DEFAULT_FLUSHWALLET))
        return;

    unsigned int nLastSeen = CWalletDB::GetUpdateCounter();
    unsigned int nLastFlushed = CWalletDB::GetUpdateCounter();
    int64_t nLastWalletUpdate = GetTime();
    while (true) {
        MilliSleep(500);

        if (nLastSeen != CWalletDB::GetUpdateCounter()) {
            nLastSeen = CWalletDB::GetUpdateCounter();
            nLastWalletUpdate = GetTime();
        }

        if (nLastFlushed != CWalletDB::GetUpdateCounter() && GetTime() - nLastWalletUpdate >= 2) {
            bool fFlushedAny = false;

            std::vector<std::string> vWalletFiles;
            {
                std::vector<std::shared_ptr<CWallet>> vWallets = g_wallet_manager.GetWallets();
                for (const auto& w : vWallets) {
                    if (w && w->fFileBacked && !w->strWalletFile.empty()) {
                        vWalletFiles.push_back(w->strWalletFile);
                    }
                }
                if (vWalletFiles.empty() && pwalletMain && pwalletMain->fFileBacked && !pwalletMain->strWalletFile.empty()) {
                    vWalletFiles.push_back(pwalletMain->strWalletFile);
                }
            }

            {
                TRY_LOCK(bitdb.cs_db, lockDb);
                if (lockDb) {
                    int nRefCount = 0;
                    for (const auto& kv : bitdb.mapFileUseCount) {
                        nRefCount += kv.second;
                    }
                    if (nRefCount == 0) {
                        boost::this_thread::interruption_point();
                        for (const std::string& strFile : vWalletFiles) {
                            auto mi = bitdb.mapFileUseCount.find(strFile);
                            if (mi != bitdb.mapFileUseCount.end()) {
                                LogPrint(BCLog::DB, "Flushing %s\n", strFile);
                                nLastFlushed = CWalletDB::GetUpdateCounter();
                                int64_t nStart = GetTimeMillis();
                                bitdb.CloseDb(strFile);
                                bitdb.CheckpointLSN(strFile);
                                bitdb.mapFileUseCount.erase(mi);
                                LogPrint(BCLog::DB, "Flushed %s %dms\n", strFile, GetTimeMillis() - nStart);
                                fFlushedAny = true;
                            }
                        }
                    }
                }
            }

            {
                TRY_LOCK(g_sqlitedb.cs_db, lockSqlite);
                if (lockSqlite) {
                    int nRefCount = 0;
                    for (const auto& kv : g_sqlitedb.mapFileUseCount) {
                        nRefCount += kv.second;
                    }
                    if (nRefCount == 0) {
                        boost::this_thread::interruption_point();
                        for (const std::string& strFile : vWalletFiles) {
                            auto mi = g_sqlitedb.mapFileUseCount.find(strFile);
                            if (mi != g_sqlitedb.mapFileUseCount.end()) {
                                LogPrint(BCLog::DB, "Flushing SQLite %s\n", strFile);
                                nLastFlushed = CWalletDB::GetUpdateCounter();
                                int64_t nStart = GetTimeMillis();
                                g_sqlitedb.CloseDb(strFile);
                                LogPrint(BCLog::DB, "Flushed SQLite %s %dms\n", strFile, GetTimeMillis() - nStart);
                                fFlushedAny = true;
                            }
                        }
                    }
                }
            }

            if (!fFlushedAny && nLastFlushed != CWalletDB::GetUpdateCounter()) {
                // Keep update counter tracking quiet when all wallets are currently idle/closed
                nLastFlushed = CWalletDB::GetUpdateCounter();
            }
        }
    }
}

void NotifyBacked(const CWallet& wallet, bool fSuccess, std::string strMessage)
{
    LogPrintf("%s\n", strMessage);
    wallet.NotifyWalletBacked(fSuccess, strMessage);
}

bool BackupWallet(const CWallet& wallet, const fs::path& strDest, bool fEnableCustom)
{
    fs::path pathCustom;
    fs::path pathWithFile;
    if (!wallet.fFileBacked) {
        return false;
    } else if(fEnableCustom) {
        pathWithFile = GetArg("-backuppath", "");
        if(!pathWithFile.empty()) {
            if(!pathWithFile.has_extension()) {
                pathCustom = pathWithFile;
                pathWithFile /= wallet.GetUniqueWalletBackupName();
            } else {
                pathCustom = pathWithFile.parent_path();
            }
            try {
                fs::create_directories(pathCustom);
            } catch (const fs::filesystem_error& e) {
                NotifyBacked(wallet, false, strprintf("%s\n", e.what()));
                pathCustom = "";
            }
        }
    }

    const std::string baseWalletFilename = fs::path(wallet.strWalletFile).filename().string();
    const bool fIsSQLite = g_sqlitedb.IsSQLiteWallet(wallet.strWalletFile);

    const int64_t nStartWaitMs = GetTimeMillis();
    while (!ShutdownRequested() && (GetTimeMillis() - nStartWaitMs) < 10000) {
        if (fIsSQLite) {
            {
                LOCK(g_sqlitedb.cs_db);
                if (!g_sqlitedb.mapFileUseCount.count(wallet.strWalletFile) || g_sqlitedb.mapFileUseCount[wallet.strWalletFile] == 0) {
                    fs::path pathDest(strDest);
                    if (is_directory(pathDest)) {
                        if (!exists(pathDest)) create_directory(pathDest);
                        pathDest /= baseWalletFilename;
                    }
                    std::string strErr;
                    bool defaultPath = g_sqlitedb.Backup(wallet.strWalletFile, pathDest, strErr);
                    NotifyBacked(wallet, defaultPath,
                                 defaultPath ? strprintf("copied %s to %s\n", wallet.strWalletFile, pathDest.string()) : strErr);

                    if (defaultPath && !pathCustom.empty()) {
                        int nThreshold = GetArg("-custombackupthreshold", DEFAULT_CUSTOMBACKUPTHRESHOLD);
                        if (nThreshold > 0) {
                            typedef std::multimap<std::time_t, fs::path> folder_set_t;
                            folder_set_t folderSet;
                            fs::directory_iterator end_iter;
                            pathCustom.make_preferred();

                            for (fs::directory_iterator dir_iter(pathCustom); dir_iter != end_iter; ++dir_iter) {
                                if (fs::is_regular_file(dir_iter->status())) {
                                    if (dir_iter->path().stem().string() == baseWalletFilename) {
                                        folderSet.insert(folder_set_t::value_type(fs::last_write_time(dir_iter->path()), *dir_iter));
                                    }
                                }
                            }

                            for (auto entry : folderSet) {
                                if (entry.second == pathWithFile) {
                                    pathWithFile += "(1)";
                                }
                            }

                            if (static_cast<int>(folderSet.size()) >= nThreshold) {
                                std::time_t oldestBackup = 0;
                                for (auto entry : folderSet) {
                                    if (oldestBackup == 0 || entry.first < oldestBackup) {
                                        oldestBackup = entry.first;
                                    }
                                }
                                try {
                                    auto entry = folderSet.find(oldestBackup);
                                    if (entry != folderSet.end()) {
                                        fs::remove(entry->second);
                                        LogPrintf("Old backup deleted: %s\n", (*entry).second);
                                    }
                                } catch (const fs::filesystem_error& error) {
                                    std::string strMessage = strprintf("Failed to delete backup %s\n", error.what());
                                    NotifyBacked(wallet, false, strMessage);
                                }
                            }
                        }
                        std::string customErr;
                        bool fCustomOk = g_sqlitedb.Backup(wallet.strWalletFile, pathWithFile, customErr);
                        NotifyBacked(wallet, fCustomOk,
                                     fCustomOk ? strprintf("copied %s to %s\n", wallet.strWalletFile, pathWithFile.string()) : customErr);
                    }

                    return defaultPath;
                }
            }
            MilliSleep(100);
            continue;
        }

        {
            LOCK(bitdb.cs_db);
            if (!bitdb.mapFileUseCount.count(wallet.strWalletFile) || bitdb.mapFileUseCount[wallet.strWalletFile] == 0) {
                // Flush log data to the dat file
                bitdb.CloseDb(wallet.strWalletFile);
                bitdb.CheckpointLSN(wallet.strWalletFile);
                bitdb.mapFileUseCount.erase(wallet.strWalletFile);

                // Copy wallet file
                fs::path pathDest(strDest);
                fs::path pathSrc = ResolveWalletDBPath(wallet.strWalletFile);
                if (is_directory(pathDest)) {
                    if(!exists(pathDest)) create_directory(pathDest);
                    pathDest /= baseWalletFilename;
                }
                bool defaultPath = AttemptBackupWallet(wallet, pathSrc.string(), pathDest.string());

                if(defaultPath && !pathCustom.empty()) {
                    int nThreshold = GetArg("-custombackupthreshold", DEFAULT_CUSTOMBACKUPTHRESHOLD);
                    if (nThreshold > 0) {

                        typedef std::multimap<std::time_t, fs::path> folder_set_t;
                        folder_set_t folderSet;
                        fs::directory_iterator end_iter;

                        pathCustom.make_preferred();
                        // Build map of backup files for current(!) wallet sorted by last write time

                        fs::path currentFile;
                        for (fs::directory_iterator dir_iter(pathCustom); dir_iter != end_iter; ++dir_iter) {
                            // Only check regular files
                            if (fs::is_regular_file(dir_iter->status())) {
                                currentFile = dir_iter->path().filename();
                                // Only add the backups for the current wallet, e.g. wallet.dat.*
                                if (dir_iter->path().stem().string() == baseWalletFilename) {
                                    folderSet.insert(folder_set_t::value_type(fs::last_write_time(dir_iter->path()), *dir_iter));
                                }
                            }
                        }

                        int counter = 0; //TODO: add seconds to avoid naming conflicts
                        for (auto entry : folderSet) {
                            counter++;
                            if(entry.second == pathWithFile) {
                                pathWithFile += "(1)";
                            }
                        }

                        if (counter >= nThreshold) {
                            std::time_t oldestBackup = 0;
                            for(auto entry : folderSet) {
                                if(oldestBackup == 0 || entry.first < oldestBackup) {
                                    oldestBackup = entry.first;
                                }
                            }

                            try {
                                auto entry = folderSet.find(oldestBackup);
                                if (entry != folderSet.end()) {
                                    fs::remove(entry->second);
                                    LogPrintf("Old backup deleted: %s\n", (*entry).second);
                                }
                            } catch (const fs::filesystem_error& error) {
                                std::string strMessage = strprintf("Failed to delete backup %s\n", error.what());
                                NotifyBacked(wallet, false, strMessage);
                            }
                        }
                    }
                    AttemptBackupWallet(wallet, pathSrc.string(), pathWithFile.string());
                }

                return defaultPath;
            }
        }
        MilliSleep(100);
    }
    NotifyBacked(wallet, false, strprintf("Timed out waiting to lock %s for backup\n", wallet.strWalletFile));
    return false;
}

bool AttemptBackupWallet(const CWallet& wallet, const fs::path& pathSrc, const fs::path& pathDest)
{
    bool retStatus = false;
    std::string strMessage;
    try {
        if (fs::is_symlink(pathDest)) {
            LogPrintf("cannot backup wallet to symlink %s\n", pathDest.string());
            NotifyBacked(wallet, false, strprintf("refused symlink destination %s\n", pathDest.string()));
            return false;
        }
        if (fs::exists(pathDest) && fs::equivalent(pathSrc, pathDest)) {
            LogPrintf("cannot backup to wallet source file %s\n", pathDest.string());
            return false;
        }
#ifndef WIN32
        const int srcFd = ::open(pathSrc.string().c_str(), O_RDONLY | O_NOFOLLOW);
        if (srcFd < 0) {
            strMessage = strprintf("cannot open wallet source %s: %s\n", pathSrc.string(), std::strerror(errno));
            LogPrintf("%s : %s\n", __func__, strMessage);
            NotifyBacked(wallet, false, strMessage);
            return false;
        }
        struct FdCloser {
            int fd;
            ~FdCloser() { if (fd >= 0) ::close(fd); }
        } srcGuard{srcFd};

        struct stat stSrc{};
        if (::fstat(srcFd, &stSrc) != 0 || !S_ISREG(stSrc.st_mode)) {
            strMessage = strprintf("wallet source is not a regular file %s\n", pathSrc.string());
            LogPrintf("%s : %s\n", __func__, strMessage);
            NotifyBacked(wallet, false, strMessage);
            return false;
        }

        const std::string destStr = pathDest.string();
        const int dstFd = ::open(destStr.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, S_IRUSR | S_IWUSR);
        if (dstFd < 0) {
            strMessage = strprintf("cannot create backup file %s: %s\n", destStr, std::strerror(errno));
            LogPrintf("%s : %s\n", __func__, strMessage);
            NotifyBacked(wallet, false, strMessage);
            return false;
        }
        bool fCleanupDest = true;
        FdCloser dstGuard{dstFd};
        if (::fchmod(dstFd, S_IRUSR | S_IWUSR) != 0) {
            strMessage = strprintf("failed to set 0600 permissions on %s: %s\n", destStr, std::strerror(errno));
            LogPrintf("%s : %s\n", __func__, strMessage);
            dstGuard.fd = -1;
            ::close(dstFd);
            if (fCleanupDest) ::unlink(destStr.c_str());
            NotifyBacked(wallet, false, strMessage);
            return false;
        }

        unsigned char buf[65536];
        struct BufCleanseGuard {
            unsigned char* p;
            size_t n;
            ~BufCleanseGuard() { memory_cleanse(p, n); }
        } bufCleanseGuard{buf, sizeof(buf)};
        bool fCopyOk = true;
        while (true) {
            const ssize_t nRead = ::read(srcFd, buf, sizeof(buf));
            if (nRead == 0) {
                break;
            }
            if (nRead < 0) {
                if (errno == EINTR) continue;
                strMessage = strprintf("read failed from %s: %s\n", pathSrc.string(), std::strerror(errno));
                fCopyOk = false;
                break;
            }
            ssize_t nOff = 0;
            while (nOff < nRead) {
                const ssize_t nWritten = ::write(dstFd, buf + nOff, static_cast<size_t>(nRead - nOff));
                if (nWritten < 0) {
                    if (errno == EINTR) continue;
                    strMessage = strprintf("write failed to %s: %s\n", destStr, std::strerror(errno));
                    fCopyOk = false;
                    break;
                }
                nOff += nWritten;
            }
            if (!fCopyOk) break;
        }
        if (fCopyOk && ::fsync(dstFd) != 0) {
            strMessage = strprintf("fsync failed on %s: %s\n", destStr, std::strerror(errno));
            fCopyOk = false;
        }
        dstGuard.fd = -1;
        if (::close(dstFd) != 0 && fCopyOk) {
            strMessage = strprintf("close failed on %s: %s\n", destStr, std::strerror(errno));
            fCopyOk = false;
        }
        if (!fCopyOk) {
            if (fCleanupDest) ::unlink(destStr.c_str());
            LogPrintf("%s : %s\n", __func__, strMessage);
            NotifyBacked(wallet, false, strMessage);
            return false;
        }
        fCleanupDest = false;
#else
        if (fs::exists(pathDest)) {
            strMessage = strprintf("refusing to overwrite existing backup destination %s\n", pathDest.string());
            LogPrintf("%s : %s\n", __func__, strMessage);
            NotifyBacked(wallet, false, strMessage);
            return false;
        }
#if BOOST_VERSION >= 107400
        fs::copy_file(pathSrc.c_str(), pathDest, fs::copy_options::none);
#elif BOOST_VERSION >= 105800 /* BOOST_LIB_VERSION 1_58 */
        fs::copy_file(pathSrc.c_str(), pathDest, fs::copy_option::fail_if_exists);
#else
        std::ifstream src(pathSrc.c_str(),  std::ios::binary | std::ios::in);
        std::ofstream dst(pathDest.c_str(), std::ios::binary | std::ios::out | std::ios::trunc);
        dst << src.rdbuf();
        dst.flush();
        src.close();
        dst.close();
#endif
#endif
        strMessage = strprintf("copied %s to %s\n", wallet.strWalletFile, pathDest.string());
        LogPrintf("%s : %s\n", __func__, strMessage);
        retStatus = true;
    } catch (const fs::filesystem_error& e) {
        retStatus = false;
        strMessage = strprintf("%s\n", e.what());
        LogPrintf("%s : %s\n", __func__, strMessage);
    }
    NotifyBacked(wallet, retStatus, strMessage);
    return retStatus;
}

//
// Try to (very carefully!) recover wallet file if there is a problem.
//
bool CWalletDB::Recover(CDBEnv& dbenv, std::string filename, bool fOnlyKeys)
{
    // Recovery procedure:
    // move wallet file to wallet.timestamp.bak
    // Call Salvage with fAggressive=true to
    // get as much data as possible.
    // Rewrite salvaged data to fresh wallet file.
    // Set -rescan so any missing transactions will be
    // found.
    int64_t now = GetTime();
    std::string newFilename = strprintf("wallet.%d.bak", now);

    int result = dbenv.dbenv->dbrename(NULL, filename.c_str(), NULL,
                                       newFilename.c_str(), DB_AUTO_COMMIT);
    if (result == 0)
        LogPrintf("Renamed %s to %s\n", filename, newFilename);
    else {
        LogPrintf("Failed to rename %s to %s\n", filename, newFilename);
        return false;
    }

    std::vector<CDBEnv::KeyValPair> salvagedData;
    struct SalvageCleanseGuard {
        std::vector<CDBEnv::KeyValPair>& rows;
        ~SalvageCleanseGuard()
        {
            for (CDBEnv::KeyValPair& row : rows) {
                if (!row.first.empty()) {
                    memory_cleanse(row.first.data(), row.first.size());
                }
                if (!row.second.empty()) {
                    memory_cleanse(row.second.data(), row.second.size());
                }
            }
        }
    } salvageGuard{salvagedData};
    bool allOK = dbenv.Salvage(newFilename, true, salvagedData);
    if (salvagedData.empty()) {
        LogPrintf("Salvage(aggressive) found no records in %s.\n", newFilename);
        return false;
    }
    LogPrintf("Salvage(aggressive) found %u records\n", salvagedData.size());

    bool fSuccess = allOK;
    boost::scoped_ptr<Db> pdbCopy(new Db(dbenv.dbenv, 0));
    int ret = pdbCopy->open(NULL,               // Txn pointer
        filename.c_str(),   // Filename
        "main",             // Logical db name
        DB_BTREE,           // Database type
        DB_CREATE,          // Flags
        0);
    if (ret > 0) {
        LogPrintf("Cannot create database file %s\n", filename);
        return false;
    }
    CWallet dummyWallet;
    CWalletScanState wss;

    DbTxn* ptxn = dbenv.TxnBegin();
    if (!ptxn) {
        LogPrintf("CWalletDB::Recover: TxnBegin failed for %s\n", filename);
        pdbCopy->close(0);
        return false;
    }
    for (CDBEnv::KeyValPair& row : salvagedData) {
        if (fOnlyKeys) {
            CDataStream ssKey(row.first, SER_DISK, CLIENT_VERSION);
            CDataStream ssValue(row.second, SER_DISK, CLIENT_VERSION);
            std::string strType, strErr;
            bool fReadOK = ReadKeyValue(&dummyWallet, ssKey, ssValue,
                wss, strType, strErr);
            if (!IsKeyType(strType))
                continue;
            if (!fReadOK) {
                LogPrintf("WARNING: CWalletDB::Recover skipping %s: %s\n", strType, strErr);
                continue;
            }
        }
        Dbt datKey(row.first.empty() ? nullptr : &row.first[0], row.first.size());
        Dbt datValue(row.second.empty() ? nullptr : &row.second[0], row.second.size());
        int ret2 = pdbCopy->put(ptxn, &datKey, &datValue, DB_NOOVERWRITE);
        if (ret2 > 0)
            fSuccess = false;
    }
    if (ptxn->commit(0) != 0) {
        fSuccess = false;
    }
    pdbCopy->close(0);

    return fSuccess;
}

bool CWalletDB::Recover(CDBEnv& dbenv, std::string filename)
{
    return CWalletDB::Recover(dbenv, filename, false);
}

bool CWalletDB::WriteDestData(const std::string& address, const std::string& key, const std::string& value)
{
    nWalletDBUpdateCounter++;
    return Write(std::make_pair(std::string("destdata"), std::make_pair(address, key)), value);
}

bool CWalletDB::EraseDestData(const std::string& address, const std::string& key)
{
    nWalletDBUpdateCounter++;
    return Erase(std::make_pair(std::string("destdata"), std::make_pair(address, key)));
}

bool CWalletDB::WriteMasternodeMeta(const COutPoint& outpoint, const CMasternodeWalletRecord& record)
{
    nWalletDBUpdateCounter++;
    return Write(std::make_pair(std::string("mnmeta"), outpoint), record);
}

bool CWalletDB::EraseMasternodeMeta(const COutPoint& outpoint)
{
    nWalletDBUpdateCounter++;
    return Erase(std::make_pair(std::string("mnmeta"), outpoint));
}

bool CWalletDB::WriteSilentPaymentMeta(const SilentPaymentWalletMeta& meta)
{
    nWalletDBUpdateCounter++;
    return Write(std::string("spmeta"), meta);
}

bool CWalletDB::WriteSilentPaymentLabel(uint32_t labelIndex, const std::string& labelName)
{
    nWalletDBUpdateCounter++;
    return Write(std::make_pair(std::string("splabel"), labelIndex), labelName);
}

bool CWalletDB::WriteSilentPaymentOutputKey(const CXOnlyPubKey& outputXOnly, const CKeyID& keyID)
{
    nWalletDBUpdateCounter++;
    return Write(std::make_pair(std::string("spkey"), outputXOnly), keyID);
}

void CWalletDB::IncrementUpdateCounter()
{
    nWalletDBUpdateCounter++;
}

unsigned int CWalletDB::GetUpdateCounter()
{
    return nWalletDBUpdateCounter;
}
