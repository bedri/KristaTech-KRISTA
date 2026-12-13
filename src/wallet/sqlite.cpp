// Copyright (c) 2020-2026 The Bitcoin Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "wallet/sqlite.h"

#include "compat/endian.h"
#include "clientversion.h"
#include "crypto/common.h"
#include "init.h"
#include "support/cleanse.h"
#include "util.h"
#include "utiltime.h"
#include "wallet/db.h"

#include <db_cxx.h>
#include <sqlite3.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <memory>
#ifndef WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

SQLiteEnv g_sqlitedb;

namespace {

const char SQLITE_MAGIC_HEADER[16] = {'S','Q','L','i','t','e',' ','f','o','r','m','a','t',' ','3','\0'};
constexpr uint32_t BDB_MAGIC_BTREE = 0x00053162;
constexpr uint32_t BDB_MAGIC_HASH  = 0x00061561;
constexpr uint32_t BDB_MAGIC_QUEUE = 0x00042253;
constexpr uint32_t BDB_MAGIC_LOG   = 0x00040988;

bool IsKnownBDBMagic(uint32_t magic)
{
    return magic == BDB_MAGIC_BTREE || magic == BDB_MAGIC_HASH ||
           magic == BDB_MAGIC_QUEUE || magic == BDB_MAGIC_LOG;
}

void CleanseBuffer(std::vector<unsigned char>& buf)
{
    if (!buf.empty()) {
        memory_cleanse(buf.data(), buf.size());
    }
}

struct VectorCleanseGuard {
    std::vector<unsigned char>& v;
    ~VectorCleanseGuard() { CleanseBuffer(v); }
};

struct PairListCleanseGuard {
    std::vector<std::pair<std::vector<unsigned char>, std::vector<unsigned char>>>& entries;
    ~PairListCleanseGuard()
    {
        for (auto& kv : entries) {
            CleanseBuffer(kv.first);
            CleanseBuffer(kv.second);
        }
    }
};

struct StmtResetGuard {
    sqlite3_stmt* stmt;
    explicit StmtResetGuard(sqlite3_stmt* s) : stmt(s) {}
    ~StmtResetGuard()
    {
        if (stmt) {
            sqlite3_clear_bindings(stmt);
            sqlite3_reset(stmt);
        }
    }
};

#ifndef WIN32
bool FsyncFilePath(const fs::path& path, std::string& errOut)
{
    const int fd = ::open(path.string().c_str(), O_RDONLY | O_NOFOLLOW);
    if (fd < 0) {
        errOut = strprintf("open for fsync failed on %s: %s", path.string(), std::strerror(errno));
        return false;
    }
    const int rc = ::fsync(fd);
    const int savedErrno = errno;
    ::close(fd);
    if (rc != 0) {
        errOut = strprintf("fsync failed on %s: %s", path.string(), std::strerror(savedErrno));
        return false;
    }
    return true;
}
#endif

} // namespace

const char* WalletDBFormatToString(WalletDBFormat format)
{
    switch (format) {
    case WalletDBFormat::SQLITE:
        return "sqlite";
    case WalletDBFormat::BDB:
        return "bdb";
    case WalletDBFormat::UNKNOWN:
    default:
        return "unknown";
    }
}

fs::path ResolveWalletDBPath(const std::string& strFile)
{
    if (strFile.empty()) {
        return fs::path();
    }
    fs::path p(strFile);
    if (p.is_absolute()) {
        return p;
    }
    return GetDataDir() / p;
}

bool SyncParentDirectory(const fs::path& path)
{
#ifndef WIN32
    fs::path dir = path.parent_path();
    if (dir.empty()) {
        dir = ".";
    }
    const int dirFd = ::open(dir.string().c_str(), O_RDONLY | O_DIRECTORY);
    if (dirFd < 0) {
        return false;
    }
    const int rc = ::fsync(dirFd);
    ::close(dirFd);
    return rc == 0;
#else
    (void)path;
    return true;
#endif
}

bool CopyFileSecure0600(const fs::path& srcPath, const fs::path& dstPath, std::string& errOut)
{
    try {
        if (fs::is_symlink(srcPath)) {
            errOut = strprintf("Refusing to copy symlink source %s", srcPath.string());
            return false;
        }
        if (fs::is_symlink(dstPath)) {
            errOut = strprintf("Refusing to write to symlink destination %s", dstPath.string());
            return false;
        }
        if (fs::exists(dstPath)) {
            errOut = strprintf("Destination file already exists: %s", dstPath.string());
            return false;
        }
#ifndef WIN32
        const int srcFd = ::open(srcPath.string().c_str(), O_RDONLY | O_NOFOLLOW);
        if (srcFd < 0) {
            errOut = strprintf("Cannot open source %s: %s", srcPath.string(), std::strerror(errno));
            return false;
        }
        struct FdGuard {
            int fd;
            ~FdGuard() { if (fd >= 0) ::close(fd); }
        } srcGuard{srcFd};

        struct stat stSrc{};
        if (::fstat(srcFd, &stSrc) != 0 || !S_ISREG(stSrc.st_mode)) {
            errOut = strprintf("Source is not a regular file: %s", srcPath.string());
            return false;
        }

        const std::string dstStr = dstPath.string();
        const int dstFd = ::open(dstStr.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, S_IRUSR | S_IWUSR);
        if (dstFd < 0) {
            errOut = strprintf("Cannot create destination %s: %s", dstStr, std::strerror(errno));
            return false;
        }
        FdGuard dstGuard{dstFd};
        if (::fchmod(dstFd, S_IRUSR | S_IWUSR) != 0) {
            errOut = strprintf("Failed to set 0600 permissions on %s: %s", dstStr, std::strerror(errno));
            dstGuard.fd = -1;
            ::close(dstFd);
            ::unlink(dstStr.c_str());
            return false;
        }

        unsigned char buf[65536];
        struct BufGuard {
            unsigned char* p;
            size_t n;
            ~BufGuard() { memory_cleanse(p, n); }
        } bufGuard{buf, sizeof(buf)};

        while (true) {
            const ssize_t nRead = ::read(srcFd, buf, sizeof(buf));
            if (nRead == 0) {
                break;
            }
            if (nRead < 0) {
                if (errno == EINTR) continue;
                errOut = strprintf("Read failed on %s: %s", srcPath.string(), std::strerror(errno));
                dstGuard.fd = -1;
                ::close(dstFd);
                ::unlink(dstStr.c_str());
                return false;
            }
            ssize_t nOff = 0;
            while (nOff < nRead) {
                const ssize_t nWritten = ::write(dstFd, buf + nOff, static_cast<size_t>(nRead - nOff));
                if (nWritten < 0) {
                    if (errno == EINTR) continue;
                    errOut = strprintf("Write failed on %s: %s", dstStr, std::strerror(errno));
                    dstGuard.fd = -1;
                    ::close(dstFd);
                    ::unlink(dstStr.c_str());
                    return false;
                }
                nOff += nWritten;
            }
        }
        if (::fsync(dstFd) != 0) {
            errOut = strprintf("fsync failed on %s: %s", dstStr, std::strerror(errno));
            dstGuard.fd = -1;
            ::close(dstFd);
            ::unlink(dstStr.c_str());
            return false;
        }
        dstGuard.fd = -1;
        if (::close(dstFd) != 0) {
            errOut = strprintf("close failed on %s: %s", dstStr, std::strerror(errno));
            ::unlink(dstStr.c_str());
            return false;
        }
        SyncParentDirectory(dstPath);
        return true;
#else
        fs::copy_file(srcPath, dstPath, fs::copy_options::none);
        return true;
#endif
    } catch (const std::exception& e) {
        errOut = e.what();
        return false;
    }
}

WalletDBFormat DetectWalletDBFormat(const fs::path& path)
{
    if (path.empty() || fs::is_symlink(path) || !fs::exists(path) || !fs::is_regular_file(path)) {
        return WalletDBFormat::UNKNOWN;
    }

    unsigned char header[16] = {0};
    struct HeaderCleanse {
        unsigned char* p;
        size_t n;
        ~HeaderCleanse() { memory_cleanse(p, n); }
    } headerGuard{header, sizeof(header)};

    size_t nRead = 0;
#ifndef WIN32
    const int fd = ::open(path.string().c_str(), O_RDONLY | O_NOFOLLOW);
    if (fd < 0) {
        return WalletDBFormat::UNKNOWN;
    }
    while (nRead < sizeof(header)) {
        const ssize_t rc = ::read(fd, header + nRead, sizeof(header) - nRead);
        if (rc == 0) break;
        if (rc < 0) {
            if (errno == EINTR) continue;
            ::close(fd);
            return WalletDBFormat::UNKNOWN;
        }
        nRead += static_cast<size_t>(rc);
    }
    ::close(fd);
#else
    FILE* f = fsbridge::fopen(path, "rb");
    if (!f) {
        return WalletDBFormat::UNKNOWN;
    }
    nRead = std::fread(header, 1, sizeof(header), f);
    std::fclose(f);
#endif

    if (nRead < sizeof(header)) {
        return WalletDBFormat::UNKNOWN;
    }

    if (std::memcmp(header, SQLITE_MAGIC_HEADER, sizeof(SQLITE_MAGIC_HEADER)) == 0) {
        return WalletDBFormat::SQLITE;
    }

    const uint32_t magicLE = ReadLE32(header + 12);
    const uint32_t magicBE = ReadBE32(header + 12);
    if (IsKnownBDBMagic(magicLE) || IsKnownBDBMagic(magicBE)) {
        return WalletDBFormat::BDB;
    }

    return WalletDBFormat::UNKNOWN;
}

bool IsSQLiteWalletFile(const fs::path& path)
{
    return DetectWalletDBFormat(path) == WalletDBFormat::SQLITE;
}

bool IsBDBWalletFile(const fs::path& path)
{
    return DetectWalletDBFormat(path) == WalletDBFormat::BDB;
}

//
// SQLiteCursor
//

SQLiteCursor::SQLiteCursor(SQLiteDatabase* owner, sqlite3* db)
    : m_db_owner(owner), m_db(db), m_stmt(nullptr), m_initialized(false), m_closed(false)
{
}

SQLiteCursor::~SQLiteCursor()
{
    Close();
}

void SQLiteCursor::Close()
{
    if (m_closed) {
        return;
    }
    if (m_db_owner) {
        LOCK(m_db_owner->m_cs);
        if (m_stmt) {
            sqlite3_clear_bindings(m_stmt);
            sqlite3_finalize(m_stmt);
            m_stmt = nullptr;
        }
    } else if (m_stmt) {
        sqlite3_clear_bindings(m_stmt);
        sqlite3_finalize(m_stmt);
        m_stmt = nullptr;
    }
    m_initialized = false;
    m_closed = true;
}

int SQLiteCursor::ReadAt(CDataStream& ssKey, CDataStream& ssValue, unsigned int fFlags)
{
    if (m_closed || !m_db_owner || !m_db) {
        return DB_NOTFOUND;
    }

    LOCK(m_db_owner->m_cs);
    if (!m_db_owner->m_db) {
        return DB_NOTFOUND;
    }

    const bool fSeek = (fFlags == DB_FIRST || fFlags == DB_SET || fFlags == DB_SET_RANGE ||
                        fFlags == DB_GET_BOTH || fFlags == DB_GET_BOTH_RANGE);

    if (fSeek || !m_initialized) {
        if (m_stmt) {
            sqlite3_clear_bindings(m_stmt);
            sqlite3_finalize(m_stmt);
            m_stmt = nullptr;
        }

        const char* sql = nullptr;
        if (fFlags == DB_SET) {
            sql = "SELECT key, value FROM main WHERE key = ?";
        } else if (fFlags == DB_SET_RANGE || fFlags == DB_GET_BOTH_RANGE) {
            sql = "SELECT key, value FROM main WHERE key >= ? ORDER BY key ASC";
        } else if (fFlags == DB_GET_BOTH) {
            sql = "SELECT key, value FROM main WHERE key = ? AND value = ?";
        } else {
            sql = "SELECT key, value FROM main ORDER BY key ASC";
        }

        int rc = sqlite3_prepare_v2(m_db, sql, -1, &m_stmt, nullptr);
        if (rc != SQLITE_OK || !m_stmt) {
            return -1;
        }

        if (fFlags == DB_SET || fFlags == DB_SET_RANGE || fFlags == DB_GET_BOTH || fFlags == DB_GET_BOTH_RANGE) {
            const void* kPtr = ssKey.empty() ? static_cast<const void*>("") : static_cast<const void*>(&ssKey[0]);
            rc = sqlite3_bind_blob(m_stmt, 1, kPtr, static_cast<int>(ssKey.size()), SQLITE_TRANSIENT);
            if (rc != SQLITE_OK) {
                sqlite3_finalize(m_stmt);
                m_stmt = nullptr;
                return -1;
            }
        }
        if (fFlags == DB_GET_BOTH) {
            const void* vPtr = ssValue.empty() ? static_cast<const void*>("") : static_cast<const void*>(&ssValue[0]);
            rc = sqlite3_bind_blob(m_stmt, 2, vPtr, static_cast<int>(ssValue.size()), SQLITE_TRANSIENT);
            if (rc != SQLITE_OK) {
                sqlite3_finalize(m_stmt);
                m_stmt = nullptr;
                return -1;
            }
        }
        m_initialized = true;
    }

    if (!m_stmt) {
        return DB_NOTFOUND;
    }

    const int rc = sqlite3_step(m_stmt);
    if (rc == SQLITE_DONE) {
        sqlite3_clear_bindings(m_stmt);
        sqlite3_finalize(m_stmt);
        m_stmt = nullptr;
        return DB_NOTFOUND;
    }
    if (rc != SQLITE_ROW) {
        sqlite3_clear_bindings(m_stmt);
        sqlite3_finalize(m_stmt);
        m_stmt = nullptr;
        return -1;
    }

    const int kBytes = sqlite3_column_bytes(m_stmt, 0);
    const char* kData = static_cast<const char*>(sqlite3_column_blob(m_stmt, 0));
    const int vBytes = sqlite3_column_bytes(m_stmt, 1);
    const char* vData = static_cast<const char*>(sqlite3_column_blob(m_stmt, 1));

    ssKey.SetType(SER_DISK);
    ssKey.clear();
    if (kBytes > 0 && kData != nullptr) {
        ssKey.write(kData, kBytes);
    }

    ssValue.SetType(SER_DISK);
    ssValue.clear();
    if (vBytes > 0 && vData != nullptr) {
        ssValue.write(vData, vBytes);
    }

    return 0;
}

//
// SQLiteDatabase
//

SQLiteDatabase::~SQLiteDatabase()
{
    Close();
}

bool SQLiteDatabase::ExecutePragma(const char* sql)
{
    AssertLockHeld(m_cs);
    char* errMsg = nullptr;
    const int rc = sqlite3_exec(m_db, sql, nullptr, nullptr, &errMsg);
    if (rc != SQLITE_OK) {
        LogPrintf("SQLiteDatabase::ExecutePragma(%s) error: %s\n", sql, errMsg ? errMsg : sqlite3_errmsg(m_db));
        if (errMsg) sqlite3_free(errMsg);
        return false;
    }
    return true;
}

bool SQLiteDatabase::PrepareStatements()
{
    AssertLockHeld(m_cs);
    if (sqlite3_prepare_v2(m_db, "SELECT value FROM main WHERE key = ?", -1, &m_read_stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    if (sqlite3_prepare_v2(m_db, "SELECT 1 FROM main WHERE key = ?", -1, &m_exists_stmt, nullptr) != SQLITE_OK) {
        return false;
    }
    if (!m_readonly) {
        if (sqlite3_prepare_v2(m_db, "INSERT INTO main(key, value) VALUES(?, ?)", -1, &m_insert_stmt, nullptr) != SQLITE_OK) {
            return false;
        }
        if (sqlite3_prepare_v2(m_db, "INSERT OR REPLACE INTO main(key, value) VALUES(?, ?)", -1, &m_overwrite_stmt, nullptr) != SQLITE_OK) {
            return false;
        }
        if (sqlite3_prepare_v2(m_db, "DELETE FROM main WHERE key = ?", -1, &m_delete_stmt, nullptr) != SQLITE_OK) {
            return false;
        }
    }
    return true;
}

void SQLiteDatabase::FinalizeStatements()
{
    AssertLockHeld(m_cs);
    auto fin = [](sqlite3_stmt*& stmt) {
        if (stmt) {
            sqlite3_clear_bindings(stmt);
            sqlite3_finalize(stmt);
            stmt = nullptr;
        }
    };
    fin(m_read_stmt);
    fin(m_insert_stmt);
    fin(m_overwrite_stmt);
    fin(m_delete_stmt);
    fin(m_exists_stmt);
}

bool SQLiteDatabase::Open(const std::string& strFile, bool fCreate, bool fReadOnly, bool fMock, std::string& errOut)
{
    LOCK(m_cs);
    if (m_db) {
        return true;
    }

    m_file = strFile;
    m_readonly = fReadOnly;
    m_mock = fMock;
    m_in_txn = false;

    int flags = SQLITE_OPEN_FULLMUTEX;
    std::string uri = ":memory:";
    bool fExisted = false;

    if (!fMock) {
        fs::path absPath = ResolveWalletDBPath(strFile);
        if (absPath.empty()) {
            errOut = "Empty wallet database path";
            return false;
        }
        if (fs::is_symlink(absPath)) {
            errOut = strprintf("Refusing symlink wallet database: %s", absPath.string());
            return false;
        }
        if (fCreate && !fReadOnly) {
            fs::path parent = absPath.parent_path();
            if (!parent.empty() && !fs::exists(parent)) {
                boost::system::error_code ec;
                if ((!fs::create_directories(parent, ec) && ec) || !fs::exists(parent)) {
                    errOut = strprintf("Unable to create wallet directory %s", parent.string());
                    return false;
                }
            }
        }
        fExisted = fs::exists(absPath) && fs::file_size(absPath) > 0;
        if (!fCreate && !fs::exists(absPath)) {
            errOut = strprintf("Wallet database does not exist: %s", absPath.string());
            return false;
        }
        if (fReadOnly) {
            flags |= SQLITE_OPEN_READONLY;
        } else {
            flags |= SQLITE_OPEN_READWRITE;
            if (fCreate) {
                flags |= SQLITE_OPEN_CREATE;
            }
        }
        uri = absPath.string();
    } else {
        flags |= SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE;
    }

    const int rcOpen = sqlite3_open_v2(uri.c_str(), &m_db, flags, nullptr);
    if (rcOpen != SQLITE_OK || !m_db) {
        errOut = strprintf("SQLite open failed (%d): %s", rcOpen, m_db ? sqlite3_errmsg(m_db) : "out of memory");
        if (m_db) {
            sqlite3_close(m_db);
            m_db = nullptr;
        }
        return false;
    }

#ifndef WIN32
    if (!fMock && !fExisted && !fReadOnly) {
        ::chmod(uri.c_str(), S_IRUSR | S_IWUSR);
    }
#endif

    sqlite3_busy_timeout(m_db, 5000);

    if (!ExecutePragma("PRAGMA locking_mode = EXCLUSIVE;") ||
        !ExecutePragma("PRAGMA synchronous = FULL;")) {
        errOut = "Failed to set SQLite locking/synchronous pragmas";
        Close();
        return false;
    }

    if (!fReadOnly) {
        if (!ExecutePragma("PRAGMA journal_mode = DELETE;") ||
            !ExecutePragma("PRAGMA secure_delete = ON;")) {
            errOut = "Failed to set SQLite journal/secure_delete pragmas";
            Close();
            return false;
        }
    }

    // Check whether the main table exists
    bool hasMainTable = false;
    {
        sqlite3_stmt* tblStmt = nullptr;
        if (sqlite3_prepare_v2(m_db, "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='main'", -1, &tblStmt, nullptr) == SQLITE_OK && tblStmt) {
            if (sqlite3_step(tblStmt) == SQLITE_ROW) {
                hasMainTable = sqlite3_column_int(tblStmt, 0) > 0;
            }
            sqlite3_finalize(tblStmt);
        }
    }

    if (!hasMainTable) {
        if (fReadOnly || !fCreate) {
            errOut = "Wallet SQLite file is missing 'main' table";
            Close();
            return false;
        }
        char* errMsg = nullptr;
        if (sqlite3_exec(m_db, "CREATE TABLE IF NOT EXISTS main(key BLOB UNIQUE NOT NULL, value BLOB NOT NULL);", nullptr, nullptr, &errMsg) != SQLITE_OK) {
            errOut = errMsg ? errMsg : "Failed to create SQLite main table";
            if (errMsg) sqlite3_free(errMsg);
            Close();
            return false;
        }
    }

    // Verify or initialize application_id
    uint32_t appId = 0;
    {
        sqlite3_stmt* idStmt = nullptr;
        if (sqlite3_prepare_v2(m_db, "PRAGMA application_id;", -1, &idStmt, nullptr) == SQLITE_OK && idStmt) {
            if (sqlite3_step(idStmt) == SQLITE_ROW) {
                appId = static_cast<uint32_t>(sqlite3_column_int64(idStmt, 0));
            }
            sqlite3_finalize(idStmt);
        }
    }

    if (appId == 0 && !fReadOnly) {
        const std::string setAppIdSql = strprintf("PRAGMA application_id = %u;", KRISTATECH_SQLITE_APPLICATION_ID);
        const std::string setUserVerSql = strprintf("PRAGMA user_version = %d;", KRISTATECH_SQLITE_USER_VERSION);
        if (!ExecutePragma(setAppIdSql.c_str()) || !ExecutePragma(setUserVerSql.c_str())) {
            errOut = "Failed to initialize SQLite application_id/user_version";
            Close();
            return false;
        }
    } else if (appId != 0 && appId != KRISTATECH_SQLITE_APPLICATION_ID) {
        errOut = strprintf("Unexpected SQLite application_id 0x%08x (expected 0x%08x)", appId, KRISTATECH_SQLITE_APPLICATION_ID);
        Close();
        return false;
    }

    if (!PrepareStatements()) {
        errOut = strprintf("Failed to prepare SQLite statements: %s", sqlite3_errmsg(m_db));
        Close();
        return false;
    }

    return true;
}

void SQLiteDatabase::Close()
{
    LOCK(m_cs);
    if (!m_db) {
        return;
    }
    if (m_in_txn) {
        sqlite3_exec(m_db, "ROLLBACK TRANSACTION;", nullptr, nullptr, nullptr);
        m_in_txn = false;
    }
    FinalizeStatements();
    const int rc = sqlite3_close(m_db);
    if (rc != SQLITE_OK) {
        LogPrintf("SQLiteDatabase::Close(%s) returned %d: %s\n", m_file, rc, sqlite3_errmsg(m_db));
    }
    m_db = nullptr;
}

bool SQLiteDatabase::IsOpen() const
{
    LOCK(m_cs);
    return m_db != nullptr;
}

bool SQLiteDatabase::InTxn() const
{
    LOCK(m_cs);
    return m_in_txn;
}

bool SQLiteDatabase::ReadRaw(const unsigned char* key, size_t keyLen, std::vector<unsigned char>& valOut)
{
    LOCK(m_cs);
    if (!m_db || !m_read_stmt) {
        return false;
    }
    StmtResetGuard guard(m_read_stmt);
    const void* kPtr = keyLen > 0 ? static_cast<const void*>(key) : static_cast<const void*>("");
    if (sqlite3_bind_blob(m_read_stmt, 1, kPtr, static_cast<int>(keyLen), SQLITE_TRANSIENT) != SQLITE_OK) {
        return false;
    }
    const int rc = sqlite3_step(m_read_stmt);
    if (rc != SQLITE_ROW) {
        return false;
    }
    const int nBytes = sqlite3_column_bytes(m_read_stmt, 0);
    const unsigned char* pData = static_cast<const unsigned char*>(sqlite3_column_blob(m_read_stmt, 0));
    valOut.clear();
    if (nBytes > 0 && pData != nullptr) {
        valOut.assign(pData, pData + nBytes);
    }
    return true;
}

bool SQLiteDatabase::WriteRaw(const unsigned char* key, size_t keyLen, const unsigned char* val, size_t valLen, bool fOverwrite)
{
    LOCK(m_cs);
    if (!m_db || m_readonly) {
        return false;
    }
    sqlite3_stmt* stmt = fOverwrite ? m_overwrite_stmt : m_insert_stmt;
    if (!stmt) {
        return false;
    }
    StmtResetGuard guard(stmt);
    const void* kPtr = keyLen > 0 ? static_cast<const void*>(key) : static_cast<const void*>("");
    const void* vPtr = valLen > 0 ? static_cast<const void*>(val) : static_cast<const void*>("");
    if (sqlite3_bind_blob(stmt, 1, kPtr, static_cast<int>(keyLen), SQLITE_TRANSIENT) != SQLITE_OK ||
        sqlite3_bind_blob(stmt, 2, vPtr, static_cast<int>(valLen), SQLITE_TRANSIENT) != SQLITE_OK) {
        return false;
    }
    const int rc = sqlite3_step(stmt);
    return rc == SQLITE_DONE;
}

bool SQLiteDatabase::EraseRaw(const unsigned char* key, size_t keyLen)
{
    LOCK(m_cs);
    if (!m_db || m_readonly || !m_delete_stmt) {
        return false;
    }
    StmtResetGuard guard(m_delete_stmt);
    const void* kPtr = keyLen > 0 ? static_cast<const void*>(key) : static_cast<const void*>("");
    if (sqlite3_bind_blob(m_delete_stmt, 1, kPtr, static_cast<int>(keyLen), SQLITE_TRANSIENT) != SQLITE_OK) {
        return false;
    }
    const int rc = sqlite3_step(m_delete_stmt);
    return rc == SQLITE_DONE;
}

bool SQLiteDatabase::ExistsRaw(const unsigned char* key, size_t keyLen)
{
    LOCK(m_cs);
    if (!m_db || !m_exists_stmt) {
        return false;
    }
    StmtResetGuard guard(m_exists_stmt);
    const void* kPtr = keyLen > 0 ? static_cast<const void*>(key) : static_cast<const void*>("");
    if (sqlite3_bind_blob(m_exists_stmt, 1, kPtr, static_cast<int>(keyLen), SQLITE_TRANSIENT) != SQLITE_OK) {
        return false;
    }
    return sqlite3_step(m_exists_stmt) == SQLITE_ROW;
}

bool SQLiteDatabase::TxnBegin()
{
    LOCK(m_cs);
    if (!m_db || m_readonly || m_in_txn) {
        return false;
    }
    char* errMsg = nullptr;
    const int rc = sqlite3_exec(m_db, "BEGIN IMMEDIATE TRANSACTION;", nullptr, nullptr, &errMsg);
    if (rc != SQLITE_OK) {
        LogPrintf("SQLiteDatabase::TxnBegin(%s) failed: %s\n", m_file, errMsg ? errMsg : sqlite3_errmsg(m_db));
        if (errMsg) sqlite3_free(errMsg);
        return false;
    }
    m_in_txn = true;
    return true;
}

bool SQLiteDatabase::TxnCommit()
{
    LOCK(m_cs);
    if (!m_db || !m_in_txn) {
        return false;
    }
    char* errMsg = nullptr;
    const int rc = sqlite3_exec(m_db, "COMMIT TRANSACTION;", nullptr, nullptr, &errMsg);
    if (rc != SQLITE_OK) {
        LogPrintf("SQLiteDatabase::TxnCommit(%s) failed: %s\n", m_file, errMsg ? errMsg : sqlite3_errmsg(m_db));
        if (errMsg) {
            sqlite3_free(errMsg);
            errMsg = nullptr;
        }
        if (sqlite3_get_autocommit(m_db) == 0) {
            const int rbRc = sqlite3_exec(m_db, "ROLLBACK TRANSACTION;", nullptr, nullptr, &errMsg);
            if (rbRc != SQLITE_OK) {
                LogPrintf("SQLiteDatabase::TxnCommit(%s) rollback failed: %s\n", m_file, errMsg ? errMsg : sqlite3_errmsg(m_db));
            }
            if (errMsg) sqlite3_free(errMsg);
        }
        m_in_txn = (sqlite3_get_autocommit(m_db) == 0);
        return false;
    }
    m_in_txn = (sqlite3_get_autocommit(m_db) == 0);
    return true;
}

bool SQLiteDatabase::TxnAbort()
{
    LOCK(m_cs);
    if (!m_db || !m_in_txn) {
        return false;
    }
    char* errMsg = nullptr;
    const int rc = sqlite3_exec(m_db, "ROLLBACK TRANSACTION;", nullptr, nullptr, &errMsg);
    m_in_txn = (sqlite3_get_autocommit(m_db) == 0);
    if (rc != SQLITE_OK) {
        LogPrintf("SQLiteDatabase::TxnAbort(%s) failed: %s\n", m_file, errMsg ? errMsg : sqlite3_errmsg(m_db));
        if (errMsg) sqlite3_free(errMsg);
        return false;
    }
    return true;
}

std::unique_ptr<SQLiteCursor> SQLiteDatabase::CreateCursor()
{
    LOCK(m_cs);
    if (!m_db) {
        return nullptr;
    }
    return std::unique_ptr<SQLiteCursor>(new SQLiteCursor(this, m_db));
}

bool SQLiteDatabase::IntegrityCheck(std::string& detailsOut)
{
    LOCK(m_cs);
    if (!m_db) {
        detailsOut = "database not open";
        return false;
    }
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "PRAGMA integrity_check;", -1, &stmt, nullptr) != SQLITE_OK || !stmt) {
        detailsOut = sqlite3_errmsg(m_db);
        return false;
    }
    std::vector<std::string> rows;
    while (true) {
        const int rc = sqlite3_step(stmt);
        if (rc == SQLITE_DONE) break;
        if (rc != SQLITE_ROW) {
            detailsOut = sqlite3_errmsg(m_db);
            sqlite3_finalize(stmt);
            return false;
        }
        const unsigned char* txt = sqlite3_column_text(stmt, 0);
        rows.emplace_back(txt ? reinterpret_cast<const char*>(txt) : "");
    }
    sqlite3_finalize(stmt);

    if (rows.size() == 1 && rows[0] == "ok") {
        detailsOut = "ok";
        return true;
    }
    detailsOut.clear();
    for (size_t i = 0; i < rows.size(); ++i) {
        if (i > 0) detailsOut += "; ";
        detailsOut += rows[i];
    }
    if (detailsOut.empty()) {
        detailsOut = "empty integrity_check result";
    }
    return false;
}

bool SQLiteDatabase::ReadAllOrdered(std::vector<std::pair<std::vector<unsigned char>, std::vector<unsigned char>>>& entriesOut, std::string& errOut)
{
    LOCK(m_cs);
    entriesOut.clear();
    if (!m_db) {
        errOut = "database not open";
        return false;
    }
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(m_db, "SELECT key, value FROM main ORDER BY key ASC;", -1, &stmt, nullptr) != SQLITE_OK || !stmt) {
        errOut = sqlite3_errmsg(m_db);
        return false;
    }
    while (true) {
        const int rc = sqlite3_step(stmt);
        if (rc == SQLITE_DONE) break;
        if (rc != SQLITE_ROW) {
            errOut = sqlite3_errmsg(m_db);
            sqlite3_finalize(stmt);
            return false;
        }
        const int kLen = sqlite3_column_bytes(stmt, 0);
        const unsigned char* kPtr = static_cast<const unsigned char*>(sqlite3_column_blob(stmt, 0));
        const int vLen = sqlite3_column_bytes(stmt, 1);
        const unsigned char* vPtr = static_cast<const unsigned char*>(sqlite3_column_blob(stmt, 1));

        std::vector<unsigned char> kVec;
        if (kLen > 0 && kPtr != nullptr) kVec.assign(kPtr, kPtr + kLen);
        std::vector<unsigned char> vVec;
        if (vLen > 0 && vPtr != nullptr) vVec.assign(vPtr, vPtr + vLen);
        entriesOut.emplace_back(std::move(kVec), std::move(vVec));
    }
    sqlite3_finalize(stmt);
    return true;
}

bool SQLiteDatabase::BackupTo(const fs::path& destPath, std::string& errOut)
{
    LOCK(m_cs);
    if (!m_db) {
        errOut = "Source SQLite database is not open";
        return false;
    }
    if (fs::is_symlink(destPath)) {
        errOut = strprintf("Refusing symlink backup destination %s", destPath.string());
        return false;
    }
    if (fs::exists(destPath)) {
        errOut = strprintf("Backup destination already exists: %s", destPath.string());
        return false;
    }

#ifndef WIN32
    const std::string dstStr = destPath.string();
    const int fd = ::open(dstStr.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, S_IRUSR | S_IWUSR);
    if (fd < 0) {
        errOut = strprintf("Cannot create backup file %s: %s", dstStr, std::strerror(errno));
        return false;
    }
    ::fchmod(fd, S_IRUSR | S_IWUSR);
    ::close(fd);
#endif

    sqlite3* dstDb = nullptr;
    const int rcOpen = sqlite3_open_v2(destPath.string().c_str(), &dstDb,
                                       SQLITE_OPEN_READWRITE | SQLITE_OPEN_FULLMUTEX, nullptr);
    if (rcOpen != SQLITE_OK || !dstDb) {
        errOut = strprintf("Cannot open backup destination %s: %s", destPath.string(),
                           dstDb ? sqlite3_errmsg(dstDb) : "out of memory");
        if (dstDb) sqlite3_close(dstDb);
        boost::system::error_code ec;
        fs::remove(destPath, ec);
        return false;
    }

    sqlite3_backup* pBackup = sqlite3_backup_init(dstDb, "main", m_db, "main");
    if (!pBackup) {
        errOut = strprintf("sqlite3_backup_init failed: %s", sqlite3_errmsg(dstDb));
        sqlite3_close(dstDb);
        boost::system::error_code ec;
        fs::remove(destPath, ec);
        return false;
    }

    const int rcStep = sqlite3_backup_step(pBackup, -1);
    const int rcFin = sqlite3_backup_finish(pBackup);
    sqlite3_close(dstDb);

    if (rcStep != SQLITE_DONE || rcFin != SQLITE_OK) {
        errOut = strprintf("SQLite backup failed (step=%d, finish=%d)", rcStep, rcFin);
        boost::system::error_code ec;
        fs::remove(destPath, ec);
        return false;
    }

#ifndef WIN32
    if (!FsyncFilePath(destPath, errOut)) {
        boost::system::error_code ec;
        fs::remove(destPath, ec);
        return false;
    }
    SyncParentDirectory(destPath);
#endif
    return true;
}

//
// SQLiteEnv
//

SQLiteEnv::~SQLiteEnv()
{
    Flush(true);
}

void SQLiteEnv::MakeMock()
{
    LOCK(cs_db);
    fMockDb = true;
}

bool SQLiteEnv::IsMock() const
{
    LOCK(cs_db);
    return fMockDb;
}

void SQLiteEnv::Reset()
{
    LOCK(cs_db);
    for (auto& kv : mapDb) {
        if (kv.second) {
            kv.second->Close();
            delete kv.second;
        }
    }
    mapDb.clear();
    mapFileUseCount.clear();
    mapBackendRegistry.clear();
    fMockDb = false;
}

void SQLiteEnv::RegisterBackend(const std::string& strFile, WalletDBBackend backend)
{
    LOCK(cs_db);
    mapBackendRegistry[strFile] = backend;
}

WalletDBBackend SQLiteEnv::GetRegisteredBackend(const std::string& strFile) const
{
    LOCK(cs_db);
    auto it = mapBackendRegistry.find(strFile);
    return it != mapBackendRegistry.end() ? it->second : WalletDBBackend::AUTO;
}

void SQLiteEnv::ClearBackendRegistration(const std::string& strFile)
{
    LOCK(cs_db);
    mapBackendRegistry.erase(strFile);
}

bool SQLiteEnv::ShouldUseSQLite(const std::string& strFile, WalletDBBackend requested, bool fCreate) const
{
    if (requested == WalletDBBackend::SQLITE) {
        return true;
    }
    if (requested == WalletDBBackend::BDB) {
        return false;
    }

    // Check BDB env before locking g_sqlitedb.cs_db to keep lock ordering cleanly separated.
    bool fInBdb = false;
    bool fBdbMock = false;
    {
        LOCK(bitdb.cs_db);
        fBdbMock = bitdb.IsMock();
        fInBdb = (bitdb.mapDb.count(strFile) > 0);
    }

    {
        LOCK(cs_db);
        if (mapDb.count(strFile) > 0) {
            return true;
        }
        auto it = mapBackendRegistry.find(strFile);
        if (it != mapBackendRegistry.end()) {
            if (it->second == WalletDBBackend::SQLITE) return true;
            if (it->second == WalletDBBackend::BDB) return false;
        }
        if (fInBdb) {
            return false;
        }
        // Preserve existing mock BDB wallet tests unless caller explicitly registered SQLITE or SQLite mock.
        if (fBdbMock && !fMockDb) {
            return false;
        }
        if (fMockDb && !fBdbMock) {
            return true;
        }
    }

    const fs::path absPath = ResolveWalletDBPath(strFile);
    if (!absPath.empty() && fs::exists(absPath) && fs::file_size(absPath) > 0) {
        const WalletDBFormat fmt = DetectWalletDBFormat(absPath);
        if (fmt == WalletDBFormat::SQLITE) {
            return true;
        }
        if (fmt == WalletDBFormat::BDB) {
            return false;
        }
    }

    if (fCreate) {
        return !GetBoolArg("-legacywallet", false);
    }
    return false;
}

bool SQLiteEnv::IsSQLiteWallet(const std::string& strFile) const
{
    {
        LOCK(cs_db);
        if (mapDb.count(strFile) > 0) {
            return true;
        }
        auto it = mapBackendRegistry.find(strFile);
        if (it != mapBackendRegistry.end()) {
            return it->second == WalletDBBackend::SQLITE;
        }
    }
    const fs::path absPath = ResolveWalletDBPath(strFile);
    return !absPath.empty() && IsSQLiteWalletFile(absPath);
}

bool SQLiteEnv::OpenDb(const std::string& strFile, bool fCreate, bool fReadOnly, SQLiteDatabase*& dbOut, std::string& errOut)
{
    LOCK(cs_db);
    dbOut = nullptr;
    auto it = mapDb.find(strFile);
    if (it != mapDb.end() && it->second != nullptr) {
        if (!fReadOnly && it->second->IsReadOnly()) {
            // Re-open read-write only when no active handles hold it read-only
            if (mapFileUseCount[strFile] == 0) {
                it->second->Close();
                delete it->second;
                mapDb.erase(it);
            } else {
                errOut = strprintf("SQLite database %s is currently open read-only (refcount=%d)",
                                   strFile, mapFileUseCount[strFile]);
                return false;
            }
        } else {
            ++mapFileUseCount[strFile];
            dbOut = it->second;
            return true;
        }
    }

    const bool fUseMock = fMockDb && !fs::path(strFile).is_absolute() &&
                          !fs::exists(ResolveWalletDBPath(strFile));
    std::unique_ptr<SQLiteDatabase> pNew(new SQLiteDatabase());
    if (!pNew->Open(strFile, fCreate, fReadOnly, fUseMock, errOut)) {
        return false;
    }

    dbOut = pNew.release();
    mapDb[strFile] = dbOut;
    ++mapFileUseCount[strFile];
    return true;
}

void SQLiteEnv::ReleaseDb(const std::string& strFile)
{
    LOCK(cs_db);
    auto it = mapFileUseCount.find(strFile);
    if (it != mapFileUseCount.end() && it->second > 0) {
        --it->second;
    }
}

void SQLiteEnv::CloseDb(const std::string& strFile)
{
    LOCK(cs_db);
    auto itUse = mapFileUseCount.find(strFile);
    if (itUse != mapFileUseCount.end() && itUse->second > 0) {
        LogPrintf("SQLiteEnv::CloseDb: refusing to close busy database %s (refcount=%d)\n",
                  strFile, itUse->second);
        return;
    }
    auto it = mapDb.find(strFile);
    if (it != mapDb.end()) {
        if (it->second) {
            it->second->Close();
            delete it->second;
        }
        mapDb.erase(it);
    }
    if (itUse != mapFileUseCount.end() && itUse->second == 0) {
        mapFileUseCount.erase(itUse);
    }
}

bool SQLiteEnv::RemoveDb(const std::string& strFile)
{
    LOCK(cs_db);
    CloseDb(strFile);
    mapFileUseCount.erase(strFile);
    const fs::path absPath = ResolveWalletDBPath(strFile);
    if (!absPath.empty() && fs::exists(absPath) && !fs::is_symlink(absPath)) {
        boost::system::error_code ec;
        return fs::remove(absPath, ec);
    }
    return true;
}

void SQLiteEnv::Flush(bool fShutdown)
{
    LOCK(cs_db);
    std::vector<std::string> toClose;
    for (const auto& kv : mapFileUseCount) {
        if (kv.second == 0) {
            toClose.push_back(kv.first);
        }
    }
    for (const std::string& strFile : toClose) {
        CloseDb(strFile);
    }
    if (fShutdown) {
        for (auto it = mapDb.begin(); it != mapDb.end();) {
            if (it->second) {
                it->second->Close();
                delete it->second;
            }
            it = mapDb.erase(it);
        }
        mapFileUseCount.clear();
    }
}

bool SQLiteEnv::Verify(const std::string& strFile, std::string& errOut)
{
    LOCK(cs_db);
    auto it = mapDb.find(strFile);
    if (it != mapDb.end() && it->second != nullptr) {
        return it->second->IntegrityCheck(errOut);
    }

    const fs::path absPath = ResolveWalletDBPath(strFile);
    if (!fs::exists(absPath)) {
        errOut = strprintf("Wallet file does not exist: %s", absPath.string());
        return false;
    }
    if (!IsSQLiteWalletFile(absPath)) {
        errOut = strprintf("File is not a valid SQLite wallet database: %s", absPath.string());
        return false;
    }

    SQLiteDatabase db;
    if (!db.Open(strFile, false, true, false, errOut)) {
        return false;
    }
    if (!db.IntegrityCheck(errOut)) {
        return false;
    }
    db.Close();
    return true;
}

bool SQLiteEnv::Backup(const std::string& strFile, const fs::path& pathDest, std::string& errOut)
{
    LOCK(cs_db);
    auto itUse = mapFileUseCount.find(strFile);
    if (itUse != mapFileUseCount.end() && itUse->second > 0) {
        errOut = strprintf("Database %s is busy (refcount=%d)", strFile, itUse->second);
        return false;
    }

    auto it = mapDb.find(strFile);
    if (it != mapDb.end() && it->second != nullptr && it->second->IsMock()) {
        return it->second->BackupTo(pathDest, errOut);
    }

    if (it != mapDb.end()) {
        CloseDb(strFile);
    }

    const fs::path absSrc = ResolveWalletDBPath(strFile);
    return CopyFileSecure0600(absSrc, pathDest, errOut);
}

bool SQLiteEnv::Rewrite(const std::string& strFile, const char* pszSkip)
{
    const int64_t nStartWaitMs = GetTimeMillis();
    const size_t skipLen = pszSkip ? std::strlen(pszSkip) : 0;

    while (!ShutdownRequested() && (GetTimeMillis() - nStartWaitMs) < 10000) {
        {
            LOCK(cs_db);
            if (!mapFileUseCount.count(strFile) || mapFileUseCount[strFile] == 0) {
                auto itOpen = mapDb.find(strFile);
                if (itOpen != mapDb.end() && itOpen->second != nullptr && itOpen->second->IsMock()) {
                    // In-memory SQLite rewrite: erase skipped prefix records inside a transaction & VACUUM
                    SQLiteDatabase* pMockDb = itOpen->second;
                    std::vector<std::pair<std::vector<unsigned char>, std::vector<unsigned char>>> entries;
                    PairListCleanseGuard cleanseGuard{entries};
                    std::string err;
                    if (!pMockDb->ReadAllOrdered(entries, err)) {
                        return false;
                    }
                    if (!pMockDb->TxnBegin()) {
                        return false;
                    }
                    bool ok = true;
                    if (pszSkip && skipLen > 0) {
                        for (const auto& kv : entries) {
                            if (kv.first.size() >= skipLen &&
                                std::memcmp(kv.first.data(), pszSkip, skipLen) == 0) {
                                if (!pMockDb->EraseRaw(kv.first.data(), kv.first.size())) {
                                    ok = false;
                                    break;
                                }
                            }
                        }
                    }
                    if (!ok || !pMockDb->TxnCommit()) {
                        pMockDb->TxnAbort();
                        return false;
                    }
                    char* errMsg = nullptr;
                    sqlite3_exec(pMockDb->RawHandle(), "VACUUM;", nullptr, nullptr, &errMsg);
                    if (errMsg) sqlite3_free(errMsg);
                    return true;
                }

                // Close active on-disk handle so file is quiescent
                CloseDb(strFile);

                const fs::path absPath = ResolveWalletDBPath(strFile);
                if (absPath.empty() || fs::is_symlink(absPath) || !fs::exists(absPath)) {
                    return false;
                }

                fs::path tmpPath = absPath;
                tmpPath += strprintf(".%lld.rewrite.tmp", static_cast<long long>(GetTimeMillis()));
                if (fs::is_symlink(tmpPath) || fs::exists(tmpPath)) {
                    return false;
                }

                std::vector<std::pair<std::vector<unsigned char>, std::vector<unsigned char>>> entries;
                PairListCleanseGuard cleanseGuard{entries};
                std::string err;

                {
                    SQLiteDatabase srcDb;
                    if (!srcDb.Open(absPath.string(), false, true, false, err)) {
                        LogPrintf("SQLiteEnv::Rewrite: failed opening source %s: %s\n", absPath.string(), err);
                        return false;
                    }
                    if (!srcDb.ReadAllOrdered(entries, err)) {
                        LogPrintf("SQLiteEnv::Rewrite: failed reading %s: %s\n", absPath.string(), err);
                        return false;
                    }
                    srcDb.Close();
                }

                bool fSuccess = false;
                {
                    SQLiteDatabase dstDb;
                    if (dstDb.Open(tmpPath.string(), true, false, false, err) && dstDb.TxnBegin()) {
                        bool fWriteOk = true;
                        for (const auto& kv : entries) {
                            if (pszSkip && skipLen > 0 && kv.first.size() >= skipLen &&
                                std::memcmp(kv.first.data(), pszSkip, skipLen) == 0) {
                                continue;
                            }
                            if (kv.first.size() == 8 && std::memcmp(kv.first.data(), "\x07version", 8) == 0) {
                                CDataStream ssVer(SER_DISK, CLIENT_VERSION);
                                ssVer << CLIENT_VERSION;
                                if (!dstDb.WriteRaw(kv.first.data(), kv.first.size(),
                                                    reinterpret_cast<const unsigned char*>(&ssVer[0]), ssVer.size(), false)) {
                                    fWriteOk = false;
                                    break;
                                }
                                continue;
                            }
                            if (!dstDb.WriteRaw(kv.first.data(), kv.first.size(),
                                                kv.second.data(), kv.second.size(), false)) {
                                fWriteOk = false;
                                break;
                            }
                        }
                        if (fWriteOk && dstDb.TxnCommit() && dstDb.IntegrityCheck(err)) {
                            fSuccess = true;
                        } else {
                            dstDb.TxnAbort();
                        }
                        dstDb.Close();
                    }
                }

#ifndef WIN32
                if (fSuccess) {
                    fSuccess = FsyncFilePath(tmpPath, err);
                }
                if (fSuccess) {
                    if (::rename(tmpPath.string().c_str(), absPath.string().c_str()) != 0) {
                        LogPrintf("SQLiteEnv::Rewrite: rename %s -> %s failed: %s\n",
                                  tmpPath.string(), absPath.string(), std::strerror(errno));
                        fSuccess = false;
                    } else {
                        SyncParentDirectory(absPath);
                    }
                }
#else
                if (fSuccess) {
                    boost::system::error_code ec;
                    fs::rename(tmpPath, absPath, ec);
                    if (ec) {
                        fSuccess = false;
                    }
                }
#endif
                if (!fSuccess) {
                    boost::system::error_code ec;
                    fs::remove(tmpPath, ec);
                }
                return fSuccess;
            }
        }
        MilliSleep(100);
    }

    LogPrintf("SQLiteEnv::Rewrite: Timed out waiting for %s handles to close\n", strFile);
    return false;
}
