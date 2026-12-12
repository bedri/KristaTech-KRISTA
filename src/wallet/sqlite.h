// Copyright (c) 2020-2026 The Bitcoin Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_WALLET_SQLITE_H
#define BITCOIN_WALLET_SQLITE_H

#include "fs.h"
#include "streams.h"
#include "sync.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>
#include <vector>

struct sqlite3;
struct sqlite3_stmt;

/** Application ID written into SQLite database header ("KRST" = 0x4b525354). */
static constexpr uint32_t KRISTATECH_SQLITE_APPLICATION_ID = 0x4b525354;
static constexpr int32_t KRISTATECH_SQLITE_USER_VERSION = 1;

/** On-disk wallet database format detected from file magic header. */
enum class WalletDBFormat {
    UNKNOWN = 0,
    BDB,
    SQLITE,
};

/** Requested wallet storage backend selection. */
enum class WalletDBBackend {
    AUTO = 0,
    BDB,
    SQLITE,
};

/** Return human-readable format string ("sqlite", "bdb", or "unknown"). */
const char* WalletDBFormatToString(WalletDBFormat format);

/** Resolve wallet filename (relative to GetDataDir() or absolute path). */
fs::path ResolveWalletDBPath(const std::string& strFile);

/** Detect whether a regular file on disk is SQLite3, BerkeleyDB, or unknown. */
WalletDBFormat DetectWalletDBFormat(const fs::path& path);
bool IsSQLiteWalletFile(const fs::path& path);
bool IsBDBWalletFile(const fs::path& path);

/**
 * Atomically create a 0600 backup/copy of srcPath at dstPath, refusing symlinks
 * and existing targets, cleansing copy buffers, and fsyncing file + parent dir.
 */
bool CopyFileSecure0600(const fs::path& srcPath, const fs::path& dstPath, std::string& errOut);

/** fsync the parent directory of path (best-effort POSIX durability helper). */
bool SyncParentDirectory(const fs::path& path);

class SQLiteDatabase;

/** Cursor over SQLite `main(key BLOB UNIQUE NOT NULL, value BLOB NOT NULL)` table. */
class SQLiteCursor
{
private:
    SQLiteDatabase* m_db_owner;
    sqlite3* m_db;
    sqlite3_stmt* m_stmt;
    bool m_initialized;
    bool m_closed;

public:
    SQLiteCursor(SQLiteDatabase* owner, sqlite3* db);
    ~SQLiteCursor();

    SQLiteCursor(const SQLiteCursor&) = delete;
    SQLiteCursor& operator=(const SQLiteCursor&) = delete;

    int ReadAt(CDataStream& ssKey, CDataStream& ssValue, unsigned int fFlags);
    void Close();
};

/** Thread-safe wrapper around a single SQLite3 wallet connection. */
class SQLiteDatabase
{
private:
    mutable RecursiveMutex m_cs;
    sqlite3* m_db{nullptr};
    sqlite3_stmt* m_read_stmt{nullptr};
    sqlite3_stmt* m_insert_stmt{nullptr};
    sqlite3_stmt* m_overwrite_stmt{nullptr};
    sqlite3_stmt* m_delete_stmt{nullptr};
    sqlite3_stmt* m_exists_stmt{nullptr};

    std::string m_file;
    bool m_readonly{false};
    bool m_mock{false};
    bool m_in_txn{false};

    bool ExecutePragma(const char* sql);
    bool PrepareStatements();
    void FinalizeStatements();

    friend class SQLiteCursor;

public:
    SQLiteDatabase() = default;
    ~SQLiteDatabase();

    SQLiteDatabase(const SQLiteDatabase&) = delete;
    SQLiteDatabase& operator=(const SQLiteDatabase&) = delete;

    bool Open(const std::string& strFile, bool fCreate, bool fReadOnly, bool fMock, std::string& errOut);
    void Close();
    bool IsOpen() const;
    bool IsReadOnly() const { return m_readonly; }
    bool IsMock() const { return m_mock; }
    bool InTxn() const;

    bool ReadRaw(const unsigned char* key, size_t keyLen, std::vector<unsigned char>& valOut);
    bool WriteRaw(const unsigned char* key, size_t keyLen, const unsigned char* val, size_t valLen, bool fOverwrite);
    bool EraseRaw(const unsigned char* key, size_t keyLen);
    bool ExistsRaw(const unsigned char* key, size_t keyLen);

    bool TxnBegin();
    bool TxnCommit();
    bool TxnAbort();

    std::unique_ptr<SQLiteCursor> CreateCursor();
    bool IntegrityCheck(std::string& detailsOut);
    bool BackupTo(const fs::path& destPath, std::string& errOut);
    bool ReadAllOrdered(std::vector<std::pair<std::vector<unsigned char>, std::vector<unsigned char>>>& entriesOut, std::string& errOut);

    sqlite3* RawHandle() const { return m_db; }
};

/** Global SQLite wallet environment mirroring CDBEnv lifecycle & refcounting. */
class SQLiteEnv
{
private:
    bool fMockDb{false};
    std::map<std::string, WalletDBBackend> mapBackendRegistry;

public:
    mutable RecursiveMutex cs_db;
    std::map<std::string, int> mapFileUseCount;
    std::map<std::string, SQLiteDatabase*> mapDb;

    SQLiteEnv() = default;
    ~SQLiteEnv();

    void MakeMock();
    bool IsMock() const;
    void Reset();

    void RegisterBackend(const std::string& strFile, WalletDBBackend backend);
    WalletDBBackend GetRegisteredBackend(const std::string& strFile) const;
    void ClearBackendRegistration(const std::string& strFile);

    /** Decide whether strFile should be opened with SQLite or BDB. */
    bool ShouldUseSQLite(const std::string& strFile, WalletDBBackend requested, bool fCreate) const;
    bool IsSQLiteWallet(const std::string& strFile) const;

    bool OpenDb(const std::string& strFile, bool fCreate, bool fReadOnly, SQLiteDatabase*& dbOut, std::string& errOut);
    void ReleaseDb(const std::string& strFile);
    void CloseDb(const std::string& strFile);
    bool RemoveDb(const std::string& strFile);
    void Flush(bool fShutdown);

    bool Verify(const std::string& strFile, std::string& errOut);
    bool Backup(const std::string& strFile, const fs::path& pathDest, std::string& errOut);
    bool Rewrite(const std::string& strFile, const char* pszSkip = nullptr);
};

extern SQLiteEnv g_sqlitedb;

#endif // BITCOIN_WALLET_SQLITE_H
