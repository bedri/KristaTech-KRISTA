// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2014 The Bitcoin developers
// Copyright (c) 2019-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_DB_H
#define BITCOIN_DB_H

#include "clientversion.h"
#include "fs.h"
#include "serialize.h"
#include "streams.h"
#include "sync.h"
#include "version.h"
#include "wallet/sqlite.h"

#include <map>
#include <memory>
#include <string>
#include <vector>

#include <db_cxx.h>

class CDiskBlockIndex;
class COutPoint;

struct CBlockLocator;

static const unsigned int DEFAULT_WALLET_DBLOGSIZE = 100;
static const bool DEFAULT_WALLET_PRIVDB = true;

class CDBEnv
{
private:
    bool fDbEnvInit;
    bool fMockDb;
    // Don't change into fs::path, as that can result in
    // shutdown problems/crashes caused by a static initialized internal pointer.
    std::string strPath;

    void EnvShutdown();

public:
    mutable RecursiveMutex cs_db;
    DbEnv *dbenv;
    std::map<std::string, int> mapFileUseCount;
    std::map<std::string, Db*> mapDb;

    CDBEnv();
    ~CDBEnv();
    void Reset();

    void MakeMock();
    bool IsMock() { return fMockDb; }
    bool IsInitialized() const
    {
        LOCK(cs_db);
        return fDbEnvInit;
    }

    /**
     * Verify that database file strFile is OK. If it is not,
     * call the callback to try to recover.
     * This must be called BEFORE strFile is opened.
     * Returns true if strFile is OK.
     */
    enum VerifyResult { VERIFY_OK,
        RECOVER_OK,
        RECOVER_FAIL };
    VerifyResult Verify(std::string strFile, bool (*recoverFunc)(CDBEnv& dbenv, std::string strFile));
    /**
     * Salvage data from a file that Verify says is bad.
     * fAggressive sets the DB_AGGRESSIVE flag (see berkeley DB->verify() method documentation).
     * Appends binary key/value pairs to vResult, returns true if successful.
     * NOTE: reads the entire database into memory, so cannot be used
     * for huge databases.
     */
    typedef std::pair<std::vector<unsigned char>, std::vector<unsigned char> > KeyValPair;
    bool Salvage(std::string strFile, bool fAggressive, std::vector<KeyValPair>& vResult);

    bool Open(const fs::path& path);
    void Close();
    void Flush(bool fShutdown);
    void CheckpointLSN(const std::string& strFile);

    void CloseDb(const std::string& strFile);
    bool RemoveDb(const std::string& strFile);

    DbTxn* TxnBegin(int flags = DB_TXN_WRITE_NOSYNC)
    {
        DbTxn* ptxn = NULL;
        int ret = dbenv->txn_begin(NULL, &ptxn, flags);
        if (!ptxn || ret != 0)
            return NULL;
        return ptxn;
    }
};

extern CDBEnv bitdb;


/** Unified database cursor wrapping either BerkeleyDB Dbc* or SQLiteCursor. */
class CDBCursor
{
public:
    Dbc* pBdbCursor{nullptr};
    std::unique_ptr<SQLiteCursor> pSqliteCursor;

    explicit CDBCursor(Dbc* bdbCursor) : pBdbCursor(bdbCursor) {}
    explicit CDBCursor(std::unique_ptr<SQLiteCursor> sqliteCursor) : pSqliteCursor(std::move(sqliteCursor)) {}
    ~CDBCursor() { close(); }

    CDBCursor(const CDBCursor&) = delete;
    CDBCursor& operator=(const CDBCursor&) = delete;

    void close()
    {
        if (pBdbCursor) {
            pBdbCursor->close();
            pBdbCursor = nullptr;
        }
        if (pSqliteCursor) {
            pSqliteCursor->Close();
            pSqliteCursor.reset();
        }
    }
};

/** RAII class that provides access to a BerkeleyDB or SQLite3 wallet database */
class CDB
{
protected:
    Db* pdb;
    SQLiteDatabase* psqlite;
    std::string strFile;
    DbTxn* activeTxn;
    bool fUsingSQLite;
    bool fSqliteInTxn;
    bool fReadOnly;
    bool fFlushOnClose;

    explicit CDB(const std::string& strFilename, const char* pszMode = "r+", bool fFlushOnCloseIn = true, WalletDBBackend backend = WalletDBBackend::AUTO);
    ~CDB() { Close(); }

public:
    void Flush();
    void Close();
    bool IsUsingSQLite() const { return fUsingSQLite; }

private:
    CDB(const CDB&);
    void operator=(const CDB&);

protected:
    template <typename K, typename T>
    bool Read(const K& key, T& value)
    {
        if (fUsingSQLite) {
            if (!psqlite)
                return false;

            CDataStream ssKey(SER_DISK, CLIENT_VERSION);
            ssKey.reserve(1000);
            ssKey << key;
            std::vector<unsigned char> valBuf;
            bool ok = psqlite->ReadRaw(ssKey.empty() ? nullptr : reinterpret_cast<const unsigned char*>(&ssKey[0]), ssKey.size(), valBuf);
            if (!ssKey.empty()) {
                memory_cleanse(&ssKey[0], ssKey.size());
            }
            bool success = false;
            if (ok) {
                try {
                    CDataStream ssValue(valBuf.empty() ? nullptr : reinterpret_cast<const char*>(&valBuf[0]),
                                          valBuf.empty() ? nullptr : reinterpret_cast<const char*>(&valBuf[0] + valBuf.size()),
                                          SER_DISK, CLIENT_VERSION);
                    ssValue >> value;
                    success = true;
                } catch (const std::exception&) {
                }
            }
            if (!valBuf.empty()) {
                memory_cleanse(&valBuf[0], valBuf.size());
            }
            return ok && success;
        }

        if (!pdb)
            return false;

        // Key
        CDataStream ssKey(SER_DISK, CLIENT_VERSION);
        ssKey.reserve(1000);
        ssKey << key;
        Dbt datKey(&ssKey[0], ssKey.size());

        // Read
        Dbt datValue;
        datValue.set_flags(DB_DBT_MALLOC);
        int ret = pdb->get(activeTxn, &datKey, &datValue, 0);
        memory_cleanse(datKey.get_data(), datKey.get_size());
        bool success = false;
        if (datValue.get_data() != NULL) {
            // Unserialize value
            try {
                CDataStream ssValue((char*)datValue.get_data(), (char*)datValue.get_data() + datValue.get_size(), SER_DISK, CLIENT_VERSION);
                ssValue >> value;
                success = true;
            } catch (const std::exception&) {
                // In this case success remains 'false'
            }

            // Clear and free memory
            memory_cleanse(datValue.get_data(), datValue.get_size());
            free(datValue.get_data());
        }
        return ret == 0 && success;
    }

    template <typename K, typename T>
    bool Write(const K& key, const T& value, bool fOverwrite = true)
    {
        if (fUsingSQLite) {
            if (!psqlite)
                return false;
            if (fReadOnly)
                assert(!"Write called on database in read-only mode");

            CDataStream ssKey(SER_DISK, CLIENT_VERSION);
            ssKey.reserve(1000);
            ssKey << key;
            CDataStream ssValue(SER_DISK, CLIENT_VERSION);
            ssValue.reserve(10000);
            ssValue << value;

            const bool ok = psqlite->WriteRaw(
                ssKey.empty() ? nullptr : reinterpret_cast<const unsigned char*>(&ssKey[0]), ssKey.size(),
                ssValue.empty() ? nullptr : reinterpret_cast<const unsigned char*>(&ssValue[0]), ssValue.size(),
                fOverwrite);
            if (!ssKey.empty()) memory_cleanse(&ssKey[0], ssKey.size());
            if (!ssValue.empty()) memory_cleanse(&ssValue[0], ssValue.size());
            return ok;
        }

        if (!pdb)
            return false;
        if (fReadOnly)
            assert(!"Write called on database in read-only mode");

        // Key
        CDataStream ssKey(SER_DISK, CLIENT_VERSION);
        ssKey.reserve(1000);
        ssKey << key;
        Dbt datKey(&ssKey[0], ssKey.size());

        // Value
        CDataStream ssValue(SER_DISK, CLIENT_VERSION);
        ssValue.reserve(10000);
        ssValue << value;
        Dbt datValue(&ssValue[0], ssValue.size());

        // Write
        int ret = pdb->put(activeTxn, &datKey, &datValue, (fOverwrite ? 0 : DB_NOOVERWRITE));

        // Clear memory in case it was a private key
        memory_cleanse(datKey.get_data(), datKey.get_size());
        memory_cleanse(datValue.get_data(), datValue.get_size());
        return (ret == 0);
    }

    template <typename K>
    bool Erase(const K& key)
    {
        if (fUsingSQLite) {
            if (!psqlite)
                return false;
            if (fReadOnly)
                assert(!"Erase called on database in read-only mode");

            CDataStream ssKey(SER_DISK, CLIENT_VERSION);
            ssKey.reserve(1000);
            ssKey << key;
            const bool ok = psqlite->EraseRaw(ssKey.empty() ? nullptr : reinterpret_cast<const unsigned char*>(&ssKey[0]), ssKey.size());
            if (!ssKey.empty()) memory_cleanse(&ssKey[0], ssKey.size());
            return ok;
        }

        if (!pdb)
            return false;
        if (fReadOnly)
            assert(!"Erase called on database in read-only mode");

        // Key
        CDataStream ssKey(SER_DISK, CLIENT_VERSION);
        ssKey.reserve(1000);
        ssKey << key;
        Dbt datKey(&ssKey[0], ssKey.size());

        // Erase
        int ret = pdb->del(activeTxn, &datKey, 0);

        // Clear memory
        memory_cleanse(datKey.get_data(), datKey.get_size());
        return (ret == 0 || ret == DB_NOTFOUND);
    }

    template <typename K>
    bool Exists(const K& key)
    {
        if (fUsingSQLite) {
            if (!psqlite)
                return false;

            CDataStream ssKey(SER_DISK, CLIENT_VERSION);
            ssKey.reserve(1000);
            ssKey << key;
            const bool ok = psqlite->ExistsRaw(ssKey.empty() ? nullptr : reinterpret_cast<const unsigned char*>(&ssKey[0]), ssKey.size());
            if (!ssKey.empty()) memory_cleanse(&ssKey[0], ssKey.size());
            return ok;
        }

        if (!pdb)
            return false;

        // Key
        CDataStream ssKey(SER_DISK, CLIENT_VERSION);
        ssKey.reserve(1000);
        ssKey << key;
        Dbt datKey(&ssKey[0], ssKey.size());

        // Exists
        int ret = pdb->exists(activeTxn, &datKey, 0);

        // Clear memory
        memory_cleanse(datKey.get_data(), datKey.get_size());
        return (ret == 0);
    }

    std::unique_ptr<CDBCursor> GetCursor()
    {
        if (fUsingSQLite) {
            if (!psqlite)
                return nullptr;
            std::unique_ptr<SQLiteCursor> pSqlCursor = psqlite->CreateCursor();
            if (!pSqlCursor)
                return nullptr;
            return std::unique_ptr<CDBCursor>(new CDBCursor(std::move(pSqlCursor)));
        }

        if (!pdb)
            return nullptr;
        Dbc* pcursor = NULL;
        int ret = pdb->cursor(NULL, &pcursor, 0);
        if (ret != 0 || !pcursor)
            return nullptr;
        return std::unique_ptr<CDBCursor>(new CDBCursor(pcursor));
    }

    int ReadAtCursor(CDBCursor* pcursor, CDataStream& ssKey, CDataStream& ssValue, unsigned int fFlags = DB_NEXT)
    {
        if (!pcursor)
            return DB_NOTFOUND;
        if (fUsingSQLite) {
            if (!pcursor->pSqliteCursor)
                return DB_NOTFOUND;
            return pcursor->pSqliteCursor->ReadAt(ssKey, ssValue, fFlags);
        }
        if (!pcursor->pBdbCursor)
            return DB_NOTFOUND;

        // Read at cursor
        Dbt datKey;
        if (fFlags == DB_SET || fFlags == DB_SET_RANGE || fFlags == DB_GET_BOTH || fFlags == DB_GET_BOTH_RANGE) {
            datKey.set_data(ssKey.empty() ? nullptr : &ssKey[0]);
            datKey.set_size(ssKey.size());
        }
        Dbt datValue;
        if (fFlags == DB_GET_BOTH || fFlags == DB_GET_BOTH_RANGE) {
            datValue.set_data(ssValue.empty() ? nullptr : &ssValue[0]);
            datValue.set_size(ssValue.size());
        }
        datKey.set_flags(DB_DBT_MALLOC);
        datValue.set_flags(DB_DBT_MALLOC);
        int ret = pcursor->pBdbCursor->get(&datKey, &datValue, fFlags);
        if (ret != 0)
            return ret;
        else if (datKey.get_data() == NULL || datValue.get_data() == NULL)
            return 99999;

        // Convert to streams
        ssKey.SetType(SER_DISK);
        ssKey.clear();
        ssKey.write((char*)datKey.get_data(), datKey.get_size());
        ssValue.SetType(SER_DISK);
        ssValue.clear();
        ssValue.write((char*)datValue.get_data(), datValue.get_size());

        // Clear and free memory
        memory_cleanse(datKey.get_data(), datKey.get_size());
        memory_cleanse(datValue.get_data(), datValue.get_size());
        free(datKey.get_data());
        free(datValue.get_data());
        return 0;
    }

public:
    bool TxnBegin()
    {
        if (fUsingSQLite) {
            if (!psqlite || fSqliteInTxn)
                return false;
            if (!psqlite->TxnBegin())
                return false;
            fSqliteInTxn = true;
            return true;
        }

        if (!pdb || activeTxn)
            return false;
        DbTxn* ptxn = bitdb.TxnBegin();
        if (!ptxn)
            return false;
        activeTxn = ptxn;
        return true;
    }

    bool TxnCommit()
    {
        if (fUsingSQLite) {
            if (!psqlite || !fSqliteInTxn)
                return false;
            const bool ok = psqlite->TxnCommit();
            fSqliteInTxn = false;
            return ok;
        }

        if (!pdb || !activeTxn)
            return false;
        int ret = activeTxn->commit(0);
        activeTxn = NULL;
        return (ret == 0);
    }

    bool TxnAbort()
    {
        if (fUsingSQLite) {
            if (!psqlite || !fSqliteInTxn)
                return false;
            const bool ok = psqlite->TxnAbort();
            fSqliteInTxn = false;
            return ok;
        }

        if (!pdb || !activeTxn)
            return false;
        int ret = activeTxn->abort();
        activeTxn = NULL;
        return (ret == 0);
    }

    bool ReadVersion(int& nVersion)
    {
        nVersion = 0;
        return Read(std::string("version"), nVersion);
    }

    bool WriteVersion(int nVersion)
    {
        return Write(std::string("version"), nVersion);
    }

    bool static Rewrite(const std::string& strFile, const char* pszSkip = NULL);
};

#endif // BITCOIN_DB_H
