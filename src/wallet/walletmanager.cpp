// Copyright (c) 2017-2026 The Bitcoin Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "wallet/walletmanager.h"

#include "crypto/common.h"
#include "crypto/sha256.h"
#include "external_signer.h"
#include "init.h"
#include "main.h"
#include "rpc/protocol.h"
#include "rpc/server.h"
#include "support/cleanse.h"
#include "util.h"
#include "utilstrencodings.h"
#include "utiltime.h"
#include "validationinterface.h"
#include "wallet/db.h"
#include "wallet/wallet.h"
#include "wallet/walletdb.h"

#include <db_cxx.h>
#include <univalue.h>

#include <algorithm>
#include <cerrno>
#include <cstring>
#include <set>
#ifndef WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

WalletManager g_wallet_manager;

namespace {

int HexDigitValue(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

std::string MakeDbKeyForDataDir(const fs::path& absPath)
{
    const fs::path dataDir = GetDataDir();
    fs::path lexAbs = absPath.lexically_normal();
    fs::path lexData = dataDir.lexically_normal();

    auto itAbs = lexAbs.begin();
    auto itData = lexData.begin();
    while (itAbs != lexAbs.end() && itData != lexData.end() && *itAbs == *itData) {
        ++itAbs;
        ++itData;
    }
    if (itData == lexData.end() && itAbs != lexAbs.end()) {
        fs::path rel;
        for (; itAbs != lexAbs.end(); ++itAbs) {
            rel /= *itAbs;
        }
        return rel.generic_string();
    }
    return absPath.string();
}

using RawKV = std::pair<std::vector<unsigned char>, std::vector<unsigned char>>;

struct RawKVListCleanseGuard {
    std::vector<RawKV>& rows;
    ~RawKVListCleanseGuard()
    {
        for (auto& kv : rows) {
            if (!kv.first.empty()) memory_cleanse(kv.first.data(), kv.first.size());
            if (!kv.second.empty()) memory_cleanse(kv.second.data(), kv.second.size());
        }
    }
};

uint256 ComputeRecordsDigest(const std::vector<RawKV>& sortedRows)
{
    CSHA256 hasher;
    unsigned char lenBuf[4];
    for (const auto& kv : sortedRows) {
        WriteLE32(lenBuf, static_cast<uint32_t>(kv.first.size()));
        hasher.Write(lenBuf, 4);
        if (!kv.first.empty()) {
            hasher.Write(kv.first.data(), kv.first.size());
        }
        WriteLE32(lenBuf, static_cast<uint32_t>(kv.second.size()));
        hasher.Write(lenBuf, 4);
        if (!kv.second.empty()) {
            hasher.Write(kv.second.data(), kv.second.size());
        }
    }
    memory_cleanse(lenBuf, sizeof(lenBuf));
    uint256 out;
    hasher.Finalize(out.begin());
    return out;
}

bool ReadAllBDBRecordsStandalone(const fs::path& bdbPath, std::vector<RawKV>& rowsOut, std::string& errOut)
{
    rowsOut.clear();
    Db bdb(nullptr, DB_CXX_NO_EXCEPTIONS);
    int rc = bdb.open(nullptr, bdbPath.string().c_str(), "main", DB_BTREE, DB_RDONLY, 0);
    if (rc != 0) {
        errOut = strprintf("Failed opening BDB backup %s: %s", bdbPath.string(), DbEnv::strerror(rc));
        return false;
    }

    Dbc* pcur = nullptr;
    rc = bdb.cursor(nullptr, &pcur, 0);
    if (rc != 0 || !pcur) {
        bdb.close(0);
        errOut = strprintf("Failed opening BDB cursor on %s: %s", bdbPath.string(), DbEnv::strerror(rc));
        return false;
    }

    while (true) {
        Dbt datKey;
        Dbt datValue;
        datKey.set_flags(DB_DBT_MALLOC);
        datValue.set_flags(DB_DBT_MALLOC);

        int getRc = pcur->get(&datKey, &datValue, DB_NEXT);
        if (getRc == DB_NOTFOUND) {
            break;
        }
        if (getRc != 0) {
            if (datKey.get_data()) {
                memory_cleanse(datKey.get_data(), datKey.get_size());
                free(datKey.get_data());
            }
            if (datValue.get_data()) {
                memory_cleanse(datValue.get_data(), datValue.get_size());
                free(datValue.get_data());
            }
            pcur->close();
            bdb.close(0);
            errOut = strprintf("BDB cursor read error (%d): %s", getRc, DbEnv::strerror(getRc));
            return false;
        }

        std::vector<unsigned char> kVec;
        std::vector<unsigned char> vVec;
        if (datKey.get_data() && datKey.get_size() > 0) {
            const unsigned char* kp = static_cast<const unsigned char*>(datKey.get_data());
            kVec.assign(kp, kp + datKey.get_size());
        }
        if (datValue.get_data() && datValue.get_size() > 0) {
            const unsigned char* vp = static_cast<const unsigned char*>(datValue.get_data());
            vVec.assign(vp, vp + datValue.get_size());
        }

        if (datKey.get_data()) {
            memory_cleanse(datKey.get_data(), datKey.get_size());
            free(datKey.get_data());
        }
        if (datValue.get_data()) {
            memory_cleanse(datValue.get_data(), datValue.get_size());
            free(datValue.get_data());
        }

        rowsOut.emplace_back(std::move(kVec), std::move(vVec));
    }

    pcur->close();
    bdb.close(0);

    std::sort(rowsOut.begin(), rowsOut.end(), [](const RawKV& a, const RawKV& b) {
        return a.first < b.first;
    });
    for (size_t i = 1; i < rowsOut.size(); ++i) {
        if (rowsOut[i].first == rowsOut[i - 1].first) {
            errOut = "Duplicate key encountered in BDB database";
            return false;
        }
    }
    return true;
}

bool FsyncFile(const fs::path& p, std::string& errOut)
{
#ifndef WIN32
    const int fd = ::open(p.string().c_str(), O_RDONLY | O_NOFOLLOW);
    if (fd < 0) {
        errOut = strprintf("Cannot open %s for fsync: %s", p.string(), std::strerror(errno));
        return false;
    }
    const int rc = ::fsync(fd);
    const int saved = errno;
    ::close(fd);
    if (rc != 0) {
        errOut = strprintf("fsync failed on %s: %s", p.string(), std::strerror(saved));
        return false;
    }
#else
    (void)p;
    (void)errOut;
#endif
    return true;
}

} // namespace

fs::path WalletManager::GetWalletDir(std::string* errOut)
{
    if (mapArgs.count("-walletdir")) {
        const std::string raw = GetArg("-walletdir", "");
        if (raw.empty()) {
            if (errOut) *errOut = "Empty -walletdir argument";
            return fs::path();
        }
        fs::path p(raw);
        if (fs::is_symlink(p)) {
            if (errOut) *errOut = strprintf("Wallet directory cannot be a symlink: %s", raw);
            return fs::path();
        }
        if (!fs::exists(p) || !fs::is_directory(p)) {
            if (errOut) *errOut = strprintf("Specified -walletdir %s does not exist or is not a directory", raw);
            return fs::path();
        }
        return p.lexically_normal();
    }
    return GetDataDir().lexically_normal();
}

bool WalletManager::ValidateWalletName(const std::string& name, std::string& errOut)
{
    if (name.empty()) {
        return true;
    }
    if (name.size() > 128) {
        errOut = "Wallet name exceeds maximum length (128)";
        return false;
    }
    if (name.front() == '/' || name.back() == '/') {
        errOut = "Wallet name cannot begin or end with '/'";
        return false;
    }
    for (unsigned char c : name) {
        if (c < 0x20 || c == 0x7f || c == '\\' || c == ':' || c == '*' ||
            c == '?' || c == '"' || c == '<' || c == '>' || c == '|') {
            errOut = "Wallet name contains invalid characters";
            return false;
        }
    }

    size_t pos = 0;
    while (pos <= name.size()) {
        size_t next = name.find('/', pos);
        std::string seg = (next == std::string::npos) ? name.substr(pos) : name.substr(pos, next - pos);
        if (seg.empty() || seg == "." || seg == ".." || seg == "database" || seg == "backups") {
            errOut = strprintf("Invalid wallet path component '%s'", seg);
            return false;
        }
        if (next == std::string::npos) {
            break;
        }
        pos = next + 1;
    }
    return true;
}

bool WalletManager::PercentDecodeURI(const std::string& encoded, std::string& decodedOut)
{
    decodedOut.clear();
    decodedOut.reserve(encoded.size());
    for (size_t i = 0; i < encoded.size(); ++i) {
        if (encoded[i] == '%') {
            if (i + 2 >= encoded.size()) {
                return false;
            }
            const int hi = HexDigitValue(encoded[i + 1]);
            const int lo = HexDigitValue(encoded[i + 2]);
            if (hi < 0 || lo < 0) {
                return false;
            }
            const unsigned char byte = static_cast<unsigned char>((hi << 4) | lo);
            if (byte == 0) {
                return false;
            }
            decodedOut.push_back(static_cast<char>(byte));
            i += 2;
        } else {
            if (encoded[i] == '\0') {
                return false;
            }
            decodedOut.push_back(encoded[i]);
        }
    }
    return true;
}

bool WalletManager::HasSymlinkInSubpath(const fs::path& path, const fs::path& stopAt, std::string& errOut)
{
    fs::path cur = path.lexically_normal();
    fs::path stop = stopAt.lexically_normal();
    while (!cur.empty()) {
        boost::system::error_code ec;
        const fs::file_status st = fs::symlink_status(cur, ec);
        if (!ec && fs::is_symlink(st)) {
            errOut = strprintf("Refusing symlink component %s", cur.string());
            return true;
        }
        if (cur == stop || cur == cur.root_path()) {
            break;
        }
        cur = cur.parent_path();
    }
    return false;
}

bool WalletManager::ResolveWalletPathForCreate(const std::string& name, fs::path& absPathOut, std::string& dbKeyOut, std::string& errOut)
{
    if (!ValidateWalletName(name, errOut)) {
        return false;
    }
    fs::path baseDir = GetWalletDir(&errOut);
    if (baseDir.empty()) {
        return false;
    }
    if (fs::is_symlink(baseDir)) {
        errOut = strprintf("Refusing symlink wallet directory %s", baseDir.string());
        return false;
    }

    fs::path walletTarget;
    if (name.empty()) {
        walletTarget = baseDir / DEFAULT_WALLET_DAT;
    } else if (mapArgs.count("-walletdir")) {
        walletTarget = baseDir / name / DEFAULT_WALLET_DAT;
    } else {
        walletTarget = baseDir / "wallets" / name / DEFAULT_WALLET_DAT;
    }
    walletTarget = walletTarget.lexically_normal();

    if (HasSymlinkInSubpath(walletTarget, baseDir, errOut)) {
        return false;
    }

    absPathOut = walletTarget;
    dbKeyOut = MakeDbKeyForDataDir(absPathOut);
    return true;
}

bool WalletManager::ResolveWalletPathForLoad(const std::string& name, fs::path& absPathOut, std::string& dbKeyOut, std::string& errOut)
{
    if (!ValidateWalletName(name, errOut)) {
        return false;
    }
    fs::path baseDir = GetWalletDir(&errOut);
    if (baseDir.empty()) {
        return false;
    }

    std::vector<fs::path> candidates;
    if (name.empty()) {
        candidates.push_back(baseDir / DEFAULT_WALLET_DAT);
    } else if (mapArgs.count("-walletdir")) {
        candidates.push_back(baseDir / name / DEFAULT_WALLET_DAT);
        candidates.push_back(baseDir / name);
    } else {
        candidates.push_back(baseDir / "wallets" / name / DEFAULT_WALLET_DAT);
        candidates.push_back(baseDir / "wallets" / name);
        candidates.push_back(baseDir / name);
        candidates.push_back(baseDir / name / DEFAULT_WALLET_DAT);
    }

    for (const fs::path& rawCand : candidates) {
        fs::path cand = rawCand.lexically_normal();
        if (HasSymlinkInSubpath(cand, baseDir, errOut)) {
            return false;
        }
        if (fs::exists(cand) && fs::is_regular_file(cand)) {
            absPathOut = cand;
            dbKeyOut = MakeDbKeyForDataDir(absPathOut);
            return true;
        }
    }

    errOut = strprintf("Wallet file not found for '%s'", name);
    return false;
}

void WalletManager::RefreshPrimaryPointerLocked()
{
    AssertLockHeld(cs_wallets);
    if (m_wallets.empty()) {
        pwalletMain = nullptr;
        return;
    }
    for (const auto& w : m_wallets) {
        if (w.get() == pwalletMain) {
            return;
        }
    }
    pwalletMain = m_wallets.front().get();
}

void WalletManager::AddWallet(const std::shared_ptr<CWallet>& wallet)
{
    if (!wallet) return;
    LOCK(cs_wallets);
    for (const auto& existing : m_wallets) {
        if (existing.get() == wallet.get() || existing->GetName() == wallet->GetName()) {
            return;
        }
    }
    m_wallets.push_back(wallet);
    if (!pwalletMain) {
        pwalletMain = wallet.get();
    }
}

bool WalletManager::RemoveWallet(const std::shared_ptr<CWallet>& wallet)
{
    if (!wallet) return false;
    LOCK(cs_wallets);
    for (auto it = m_wallets.begin(); it != m_wallets.end(); ++it) {
        if (it->get() == wallet.get()) {
            m_wallets.erase(it);
            RefreshPrimaryPointerLocked();
            return true;
        }
    }
    return false;
}

std::shared_ptr<CWallet> WalletManager::GetWallet(const std::string& name) const
{
    LOCK(cs_wallets);
    for (const auto& w : m_wallets) {
        if (w && w->GetName() == name) {
            return w;
        }
    }
    return nullptr;
}

std::shared_ptr<CWallet> WalletManager::GetWalletByPtr(const CWallet* ptr) const
{
    if (!ptr) return nullptr;
    LOCK(cs_wallets);
    for (const auto& w : m_wallets) {
        if (w.get() == ptr) {
            return w;
        }
    }
    return nullptr;
}

std::shared_ptr<CWallet> WalletManager::GetPrimaryWallet() const
{
    LOCK(cs_wallets);
    if (pwalletMain) {
        for (const auto& w : m_wallets) {
            if (w && w.get() == pwalletMain) {
                return w;
            }
        }
        // Fallback for unit-test harnesses referencing raw pwalletMain outside WalletManager
        return std::shared_ptr<CWallet>(std::shared_ptr<CWallet>(), pwalletMain);
    }
    if (!m_wallets.empty()) {
        return m_wallets.front();
    }
    return nullptr;
}

std::vector<std::shared_ptr<CWallet>> WalletManager::GetWallets() const
{
    LOCK(cs_wallets);
    return m_wallets;
}

bool WalletManager::HasWallet(const std::string& name) const
{
    return GetWallet(name) != nullptr;
}

bool WalletManager::HasPointer(const CWallet* ptr) const
{
    return GetWalletByPtr(ptr) != nullptr;
}

bool WalletManager::IsWalletMigrating(const std::string& dbKey) const
{
    LOCK(cs_wallets);
    return m_migrating_dbkeys.count(dbKey) > 0;
}

size_t WalletManager::GetWalletCount() const
{
    LOCK(cs_wallets);
    return m_wallets.size();
}

std::vector<std::string> WalletManager::ListWallets() const
{
    LOCK(cs_wallets);
    std::vector<std::string> names;
    names.reserve(m_wallets.size());
    for (const auto& w : m_wallets) {
        if (w) {
            names.push_back(w->GetName());
        }
    }
    return names;
}

bool WalletManager::ListWalletDir(std::vector<std::string>& walletsOut, std::string& errOut) const
{
    walletsOut.clear();
    fs::path baseDir = GetWalletDir(&errOut);
    if (baseDir.empty()) {
        return false;
    }

    std::set<std::string> found;
    auto scanRoot = [&](const fs::path& root, const std::string& prefix) {
        if (!fs::exists(root) || !fs::is_directory(root) || fs::is_symlink(root)) {
            return;
        }
        boost::system::error_code ec;
        for (fs::directory_iterator it(root, ec); !ec && it != fs::directory_iterator(); ++it) {
            const fs::path& p = it->path();
            if (fs::is_symlink(p)) continue;
            const std::string fname = p.filename().string();
            if (fname == "database" || fname == "backups" || fname == "blocks" ||
                fname == "chainstate" || fname == "evodb" || fname == "rewarddb" || fname == "scripts") {
                continue;
            }
            if (fs::is_directory(p)) {
                fs::path subWallet = p / DEFAULT_WALLET_DAT;
                if (!fs::is_symlink(subWallet) && fs::is_regular_file(subWallet) &&
                    DetectWalletDBFormat(subWallet) != WalletDBFormat::UNKNOWN) {
                    found.insert(prefix.empty() ? fname : (prefix + "/" + fname));
                }
            } else if (fs::is_regular_file(p)) {
                if (fname == DEFAULT_WALLET_DAT && prefix.empty()) {
                    if (DetectWalletDBFormat(p) != WalletDBFormat::UNKNOWN) {
                        found.insert("");
                    }
                } else if (DetectWalletDBFormat(p) != WalletDBFormat::UNKNOWN) {
                    found.insert(prefix.empty() ? fname : (prefix + "/" + fname));
                }
            }
        }
    };

    if (mapArgs.count("-walletdir")) {
        scanRoot(baseDir, "");
    } else {
        scanRoot(baseDir, "");
        fs::path walletsSubdir = baseDir / "wallets";
        if (fs::exists(walletsSubdir) && fs::is_directory(walletsSubdir) && !fs::is_symlink(walletsSubdir)) {
            scanRoot(walletsSubdir, "");
        }
    }

    walletsOut.assign(found.begin(), found.end());
    return true;
}

void WalletManager::FlushAll(bool fShutdown)
{
    bitdb.Flush(fShutdown);
    g_sqlitedb.Flush(fShutdown);
}

void WalletManager::UnloadAllWallets()
{
    std::vector<std::shared_ptr<CWallet>> toUnload;
    {
        LOCK(cs_wallets);
        toUnload.swap(m_wallets);
        pwalletMain = nullptr;
    }
    for (auto& w : toUnload) {
        if (w) {
            RPCCancelLater("lockwallet:" + w->GetName());
            UnregisterValidationInterface(w.get());
        }
    }
    RPCCancelLater("lockwallet");
    toUnload.clear();
    FlushAll(true);
}

std::shared_ptr<CWallet> WalletManager::CreateWallet(
    const std::string& name,
    bool disablePrivateKeys,
    bool blank,
    const SecureString& passphrase,
    bool avoidReuse,
    bool descriptors,
    bool externalSigner,
    WalletDBBackend backend,
    std::string& warningOut,
    std::string& errOut,
    int& rpcErrCodeOut)
{
    warningOut.clear();
    errOut.clear();
    rpcErrCodeOut = RPC_WALLET_ERROR;

    if (externalSigner) {
        if (!disablePrivateKeys || !descriptors) {
            rpcErrCodeOut = RPC_INVALID_PARAMETER;
            errOut = "External signer wallets require disable_private_keys=true and descriptors=true";
            return nullptr;
        }
        if (!passphrase.empty()) {
            rpcErrCodeOut = RPC_INVALID_PARAMETER;
            errOut = "Passphrase provided for an external signer wallet";
            return nullptr;
        }
    }
    if (disablePrivateKeys && !passphrase.empty()) {
        rpcErrCodeOut = RPC_INVALID_PARAMETER;
        errOut = "Passphrase provided for a watch-only wallet with private keys disabled";
        return nullptr;
    }
    if (HasWallet(name)) {
        rpcErrCodeOut = RPC_WALLET_ALREADY_LOADED;
        errOut = strprintf("Wallet '%s' is already loaded", name);
        return nullptr;
    }

    fs::path absPath;
    std::string dbKey;
    if (!ResolveWalletPathForCreate(name, absPath, dbKey, errOut)) {
        rpcErrCodeOut = RPC_INVALID_PARAMETER;
        return nullptr;
    }
    if (fs::exists(absPath)) {
        rpcErrCodeOut = RPC_WALLET_ERROR;
        errOut = strprintf("Wallet '%s' already exists at %s", name, absPath.string());
        return nullptr;
    }

    UniValue extDescObj;
    if (externalSigner && !blank) {
        const std::string signerCmd = GetArg("-signer", "");
        if (signerCmd.empty()) {
            errOut = "External signer command (-signer) is required when creating a non-blank external signer wallet";
            return nullptr;
        }
        std::vector<ExternalSigner> signers;
        std::string signerErr;
        if (!ExternalSigner::Enumerate(signerCmd, signers, ExternalSigner::NetworkChainName(), signerErr) || signers.size() != 1) {
            errOut = signerErr.empty()
                ? strprintf("Expected 1 connected external signer, found %u", static_cast<unsigned>(signers.size()))
                : signerErr;
            return nullptr;
        }
        if (!signers[0].GetDescriptors(0, extDescObj, signerErr) || !extDescObj.isObject()) {
            errOut = signerErr.empty() ? "External signer returned invalid descriptors" : signerErr;
            return nullptr;
        }
    }

    fs::path parentDir = absPath.parent_path();
    const bool fCreatedParent = !parentDir.empty() && !fs::exists(parentDir);
    if (fCreatedParent) {
        boost::system::error_code ec;
        if ((!fs::create_directories(parentDir, ec) && ec) || !fs::exists(parentDir)) {
            errOut = strprintf("Unable to create wallet directory %s", parentDir.string());
            return nullptr;
        }
#ifndef WIN32
        ::chmod(parentDir.string().c_str(), S_IRWXU);
#endif
    }

    const WalletDBBackend effectiveBackend = (backend == WalletDBBackend::AUTO) ? WalletDBBackend::SQLITE : backend;
    g_sqlitedb.RegisterBackend(dbKey, effectiveBackend);

    std::shared_ptr<CWallet> pwallet = std::make_shared<CWallet>(dbKey);
    pwallet->SetName(name);

    auto cleanupFailedCreate = [&]() {
        pwallet.reset();
        if (effectiveBackend == WalletDBBackend::BDB) {
            LOCK(bitdb.cs_db);
            bitdb.CloseDb(dbKey);
            bitdb.CheckpointLSN(dbKey);
            bitdb.mapFileUseCount.erase(dbKey);
        } else {
            LOCK(g_sqlitedb.cs_db);
            g_sqlitedb.CloseDb(dbKey);
        }
        g_sqlitedb.ClearBackendRegistration(dbKey);
        boost::system::error_code ec;
        fs::remove(absPath, ec);
        if (fCreatedParent) fs::remove(parentDir, ec);
    };

    bool fFirstRun = true;
    DBErrors nLoadRet = pwallet->LoadWallet(fFirstRun);
    if (nLoadRet != DB_LOAD_OK) {
        cleanupFailedCreate();
        errOut = strprintf("Failed to initialize wallet database %s", absPath.string());
        return nullptr;
    }

    bool setupOk = true;
    {
        LOCK2(cs_main, pwallet->cs_wallet);
        pwallet->SetMinVersion(FEATURE_PRE_SPLIT_KEYPOOL);

        uint64_t walletFlags = WALLET_FLAG_KEY_ORIGIN_METADATA;
        if (disablePrivateKeys) walletFlags |= WALLET_FLAG_DISABLE_PRIVATE_KEYS;
        if (blank) walletFlags |= WALLET_FLAG_BLANK_WALLET;
        if (avoidReuse) walletFlags |= WALLET_FLAG_AVOID_REUSE;
        if (descriptors) walletFlags |= WALLET_FLAG_DESCRIPTORS;
        if (externalSigner) walletFlags |= WALLET_FLAG_EXTERNAL_SIGNER;
        pwallet->SetWalletFlag(walletFlags);

        if (!disablePrivateKeys && !blank) {
            if (descriptors) {
                if (!pwallet->SetupSPKM(false) || (passphrase.empty() && !pwallet->SetupDefaultDescriptors())) {
                    errOut = "Unable to generate initial descriptor wallet seed and default descriptors";
                    setupOk = false;
                }
            } else {
                if (!pwallet->SetupSPKM(true) || !pwallet->TopUpKeyPool()) {
                    errOut = "Unable to generate initial HD seed and keypool";
                    setupOk = false;
                }
            }
        }
        if (setupOk && externalSigner && !blank) {
            const uint64_t now = static_cast<uint64_t>(GetTime());
            auto importSide = [&](const char* field, bool isInternal) -> bool {
                if (!extDescObj.exists(field) || !extDescObj[field].isArray()) return true;
                const UniValue& arr = extDescObj[field];
                for (size_t i = 0; i < arr.size(); ++i) {
                    if (!arr[i].isStr()) continue;
                    std::vector<std::string> warnings;
                    std::string impErr;
                    if (!pwallet->ImportDescriptorRecord(arr[i].get_str(), /*active=*/true, 0, 19, 0, now, isInternal, "", warnings, impErr)) {
                        errOut = strprintf("Failed importing external signer %s descriptor: %s", field, impErr);
                        return false;
                    }
                }
                return true;
            };
            if (!importSide("receive", false) || !importSide("internal", true)) {
                setupOk = false;
            }
        }
        if (setupOk) {
            pwallet->SetBestChain(chainActive.GetLocator());
        }
    }
    if (!setupOk) {
        cleanupFailedCreate();
        return nullptr;
    }

    if (!passphrase.empty()) {
        if (!pwallet->EncryptWallet(passphrase)) {
            errOut = "Failed to encrypt newly created wallet";
            cleanupFailedCreate();
            return nullptr;
        }
    }

    RegisterValidationInterface(pwallet.get());
    AddWallet(pwallet);
    CWalletDB::IncrementUpdateCounter();
    return pwallet;
}

std::shared_ptr<CWallet> WalletManager::LoadWallet(
    const std::string& name,
    std::string& warningOut,
    std::string& errOut,
    int& rpcErrCodeOut)
{
    warningOut.clear();
    errOut.clear();
    rpcErrCodeOut = RPC_WALLET_ERROR;

    if (HasWallet(name)) {
        rpcErrCodeOut = RPC_WALLET_ALREADY_LOADED;
        errOut = strprintf("Wallet '%s' is already loaded", name);
        return nullptr;
    }

    fs::path absPath;
    std::string dbKey;
    std::string pathErr;
    if (!ValidateWalletName(name, pathErr)) {
        rpcErrCodeOut = RPC_INVALID_PARAMETER;
        errOut = pathErr;
        return nullptr;
    }
    if (!ResolveWalletPathForLoad(name, absPath, dbKey, errOut)) {
        rpcErrCodeOut = RPC_WALLET_NOT_FOUND;
        return nullptr;
    }

    // Also guard against loading the same file twice via different alias
    {
        LOCK(cs_wallets);
        for (const auto& existing : m_wallets) {
            if (existing && ResolveWalletDBPath(existing->strWalletFile) == absPath) {
                rpcErrCodeOut = RPC_WALLET_ALREADY_LOADED;
                errOut = strprintf("Wallet file %s is already loaded as '%s'", absPath.string(), existing->GetName());
                return nullptr;
            }
        }
    }

    const WalletDBFormat fmt = DetectWalletDBFormat(absPath);
    if (fmt == WalletDBFormat::SQLITE) {
        g_sqlitedb.RegisterBackend(dbKey, WalletDBBackend::SQLITE);
        std::string verifyErr;
        if (!g_sqlitedb.Verify(dbKey, verifyErr)) {
            errOut = strprintf("SQLite wallet verification failed for %s: %s", name, verifyErr);
            return nullptr;
        }
    } else if (fmt == WalletDBFormat::BDB) {
        g_sqlitedb.RegisterBackend(dbKey, WalletDBBackend::BDB);
        if (!bitdb.Open(GetDataDir())) {
            errOut = "Failed opening BerkeleyDB environment";
            return nullptr;
        }
        CDBEnv::VerifyResult r = bitdb.Verify(dbKey, CWalletDB::Recover);
        if (r == CDBEnv::RECOVER_OK) {
            warningOut = strprintf("Warning: wallet file '%s' was corrupt and salvaged cleanly.", name);
        } else if (r == CDBEnv::RECOVER_FAIL) {
            errOut = strprintf("Wallet '%s' corrupt; salvage failed", name);
            return nullptr;
        }
    } else {
        errOut = strprintf("Wallet '%s' has unknown or corrupt file format", name);
        return nullptr;
    }

    CWallet* pRaw = CWallet::CreateWalletFromFile(dbKey);
    if (!pRaw) {
        errOut = strprintf("Wallet '%s' failed to load", name);
        return nullptr;
    }
    pRaw->SetName(name);
    std::shared_ptr<CWallet> pwallet(pRaw);
    AddWallet(pwallet);
    if (GetBoolArg("-mnconflock", true)) {
        pwallet->LockMasternodeCollaterals();
    }
    return pwallet;
}

bool WalletManager::UnloadWallet(
    const std::string& name,
    std::string& warningOut,
    std::string& errOut,
    int& rpcErrCodeOut)
{
    warningOut.clear();
    errOut.clear();
    rpcErrCodeOut = RPC_WALLET_ERROR;

    std::shared_ptr<CWallet> pwallet = GetWallet(name);
    if (!pwallet) {
        rpcErrCodeOut = RPC_WALLET_NOT_FOUND;
        errOut = strprintf("Requested wallet '%s' does not exist or is not loaded", name);
        return false;
    }

    const std::string dbKey = pwallet->strWalletFile;
    if (IsWalletMigrating(dbKey)) {
        rpcErrCodeOut = RPC_WALLET_ERROR;
        errOut = strprintf("Wallet '%s' is currently being migrated and cannot be unloaded", name);
        return false;
    }
    const bool fWasSQLite = g_sqlitedb.IsSQLiteWallet(dbKey);
    const bool fWasPrimary = (pwallet.get() == pwalletMain);

    UnregisterValidationInterface(pwallet.get());
    RemoveWallet(pwallet);

    // Wait up to 10s for any concurrent RPC or background thread holding shared_ptr<CWallet>
    const int64_t nWaitPtrStartMs = GetTimeMillis();
    while (!ShutdownRequested() && pwallet.use_count() > 1 && (GetTimeMillis() - nWaitPtrStartMs) < 10000) {
        MilliSleep(50);
    }
    if (pwallet.use_count() > 1) {
        AddWallet(pwallet);
        RegisterValidationInterface(pwallet.get());
        rpcErrCodeOut = RPC_WALLET_ERROR;
        errOut = strprintf("Wallet '%s' is currently busy and cannot be unloaded", name);
        return false;
    }

    RPCCancelLater("lockwallet:" + name);
    if (fWasPrimary) {
        RPCCancelLater("lockwallet");
    }

    // Hold wallet lock briefly to ensure no concurrent operations before releasing DB handle
    {
        LOCK(pwallet->cs_wallet);
    }
    pwallet.reset();

    bool fClosed = false;
    const int64_t nWaitDbStartMs = GetTimeMillis();
    while (!fClosed) {
        if (fWasSQLite) {
            LOCK(g_sqlitedb.cs_db);
            auto itUse = g_sqlitedb.mapFileUseCount.find(dbKey);
            if (itUse == g_sqlitedb.mapFileUseCount.end() || itUse->second == 0) {
                g_sqlitedb.CloseDb(dbKey);
                fClosed = true;
                break;
            }
        } else {
            LOCK(bitdb.cs_db);
            auto itUse = bitdb.mapFileUseCount.find(dbKey);
            if (itUse == bitdb.mapFileUseCount.end() || itUse->second == 0) {
                bitdb.CloseDb(dbKey);
                bitdb.CheckpointLSN(dbKey);
                bitdb.mapFileUseCount.erase(dbKey);
                fClosed = true;
                break;
            }
        }
        if (ShutdownRequested() || (GetTimeMillis() - nWaitDbStartMs) >= 10000) {
            break;
        }
        MilliSleep(50);
    }

    if (!fClosed) {
        errOut = strprintf("Timed out waiting for database handles on '%s' to close", name);
        return false;
    }

    return true;
}

bool WalletManager::MigrateWallet(
    const std::string& name,
    const SecureString& passphrase,
    UniValue& resultOut,
    std::string& errOut,
    int& rpcErrCodeOut)
{
    errOut.clear();
    rpcErrCodeOut = RPC_WALLET_ERROR;
    resultOut = UniValue(UniValue::VOBJ);

    LOCK(cs_migrate);

    // 1. Locate target wallet (loaded or unloaded)
    std::shared_ptr<CWallet> pLoadedShared;
    CWallet* pLoaded = nullptr;
    std::string resolvedName = name;
    std::string dbKey;
    fs::path absPath;

    if (!name.empty()) {
        std::string valErr;
        if (!ValidateWalletName(name, valErr)) {
            rpcErrCodeOut = RPC_INVALID_PARAMETER;
            errOut = valErr;
            return false;
        }
        pLoadedShared = GetWallet(name);
        if (!pLoadedShared) {
            std::shared_ptr<CWallet> pPrimary = GetPrimaryWallet();
            if (pPrimary && pPrimary->GetName() == name) {
                pLoadedShared = pPrimary;
            }
        }
        pLoaded = pLoadedShared.get();
    } else {
        std::vector<std::shared_ptr<CWallet>> loaded = GetWallets();
        if (loaded.size() > 1) {
            rpcErrCodeOut = RPC_WALLET_NOT_SPECIFIED;
            errOut = "Multiple wallets are loaded; specify a wallet_name or use /wallet/<name>";
            return false;
        }
        if (loaded.size() == 1) {
            pLoadedShared = loaded[0];
        } else {
            pLoadedShared = GetPrimaryWallet();
        }
        pLoaded = pLoadedShared.get();
        if (!pLoaded) {
            rpcErrCodeOut = RPC_WALLET_NOT_FOUND;
            errOut = "No wallet loaded in the system";
            return false;
        }
        resolvedName = pLoaded->GetName();
    }

    if (pLoaded) {
        dbKey = pLoaded->strWalletFile;
        absPath = ResolveWalletDBPath(dbKey);
    } else {
        if (!ResolveWalletPathForLoad(resolvedName, absPath, dbKey, errOut)) {
            rpcErrCodeOut = RPC_WALLET_NOT_FOUND;
            return false;
        }
    }

    if (absPath.empty() || fs::is_symlink(absPath) || !fs::exists(absPath) || !fs::is_regular_file(absPath)) {
        rpcErrCodeOut = RPC_WALLET_NOT_FOUND;
        errOut = strprintf("Wallet file is missing or not a regular file: %s", absPath.string());
        return false;
    }

    const WalletDBFormat fmt = DetectWalletDBFormat(absPath);
    if (fmt == WalletDBFormat::SQLITE) {
        errOut = strprintf("Wallet '%s' is already in SQLite3 format", resolvedName);
        return false;
    }
    if (fmt != WalletDBFormat::BDB) {
        errOut = strprintf("Wallet '%s' format '%s' is not a valid BerkeleyDB wallet",
                           resolvedName, WalletDBFormatToString(fmt));
        return false;
    }

    {
        LOCK(cs_wallets);
        if (!m_migrating_dbkeys.insert(dbKey).second) {
            errOut = "Wallet migration is already in progress for this wallet";
            return false;
        }
    }

    // Declare migratingGuard before relockGuard so reverse destruction re-locks before restoring validation/RPC access
    struct MigratingGuard {
        WalletManager* mgr{nullptr};
        std::string dbKey;
        CWallet* w{nullptr};
        bool active{false};
        bool restoreValidation{false};
        ~MigratingGuard() {
            if (restoreValidation && w) {
                RegisterValidationInterface(w);
            }
            if (active && mgr) {
                LOCK(mgr->cs_wallets);
                mgr->m_migrating_dbkeys.erase(dbKey);
            }
        }
    } migratingGuard{this, dbKey, nullptr, true, false};

    // 2. Snapshot pre-migration state & validate passphrase BEFORE touching disk
    bool preWasCrypted = false;
    bool preWasLocked = false;
    bool unlockedForMigration = false;
    CAmount preBalance = 0;
    size_t preTxCount = 0;
    std::set<CKeyID> preKeyIDs;
    size_t preBlsKeyCount = 0;
    size_t preCryptedBlsKeyCount = 0;
    size_t preMnMetaCount = 0;
    size_t preAddressBookCount = 0;

    struct RelockGuard {
        CWallet* w{nullptr};
        bool active{false};
        ~RelockGuard() {
            if (active && w) {
                LOCK(w->cs_wallet);
                w->Lock();
            }
        }
    } relockGuard;

    if (pLoaded) {
        LOCK2(cs_main, pLoaded->cs_wallet);
        preWasCrypted = pLoaded->IsCrypted();
        preWasLocked = pLoaded->IsLocked();

        if (preWasCrypted) {
            if (!passphrase.empty()) {
                if (!pLoaded->Unlock(passphrase, false)) {
                    rpcErrCodeOut = RPC_WALLET_PASSPHRASE_INCORRECT;
                    errOut = "The wallet passphrase entered was incorrect";
                    return false;
                }
                unlockedForMigration = true;
                if (preWasLocked) {
                    relockGuard.w = pLoaded;
                    relockGuard.active = true;
                }
            } else if (pLoaded->IsLocked() || pLoaded->fWalletUnlockStaking) {
                rpcErrCodeOut = RPC_WALLET_UNLOCK_NEEDED;
                errOut = "Error: Wallet is locked. Provide passphrase to migratewallet or unlock with walletpassphrase first";
                return false;
            }
        }

        preBalance = pLoaded->GetAvailableBalance();
        preTxCount = pLoaded->mapWallet.size();
        pLoaded->GetKeys(preKeyIDs);
        preCryptedBlsKeyCount = pLoaded->mapCryptedBLSKeys.size();
        preBlsKeyCount = preWasCrypted ? preCryptedBlsKeyCount : pLoaded->mapBLSKeys.size();
        preMnMetaCount = pLoaded->mapMasternodeMeta.size();
        preAddressBookCount = pLoaded->mapAddressBook.size();
    }
    (void)unlockedForMigration;

    // Detach ValidationInterface callbacks while BDB is closed/swapped, preserving pwalletMain & m_wallets
    if (pLoaded) {
        UnregisterValidationInterface(pLoaded);
        migratingGuard.w = pLoaded;
        migratingGuard.restoreValidation = true;
    } else if (!bitdb.IsMock() && !bitdb.IsInitialized()) {
        // Ensure BerkeleyDB WAL recovery replays pending logs before checkpointing an unloaded wallet
        (void)bitdb.Open(GetDataDir());
    }

    fs::path backupPath;
    uint256 preDigest;
    size_t migratedCount = 0;

    {
        // Hold pLoaded->cs_wallet across BDB flush, copy, SQLite conversion, and swap, then release before Step 8 LOCK2(cs_main, ...)
        DebugLock<decltype(pLoaded->cs_wallet)> walletMigrationLock(
            pLoaded ? &pLoaded->cs_wallet : nullptr, "pLoaded->cs_wallet", __FILE__, __LINE__);

        // 3. Flush and close BDB handles cleanly (wait up to 10s for zero active handles)
        bool fBdbQuiescent = false;
        const int64_t nStartWaitMs = GetTimeMillis();
        while (!ShutdownRequested() && (GetTimeMillis() - nStartWaitMs) < 10000) {
            {
                LOCK(bitdb.cs_db);
                if (!bitdb.mapFileUseCount.count(dbKey) || bitdb.mapFileUseCount[dbKey] == 0) {
                    bitdb.CloseDb(dbKey);
                    bitdb.CheckpointLSN(dbKey);
                    bitdb.mapFileUseCount.erase(dbKey);
                    fBdbQuiescent = true;
                    break;
                }
            }
            MilliSleep(100);
        }
        if (!fBdbQuiescent) {
            errOut = "Timed out waiting for BerkeleyDB handles to close cleanly before migration";
            return false;
        }

        // 4. Create 0600 timestamped .legacy.bak before mutating anything
        const int64_t ts = GetTime();
        backupPath = absPath;
        backupPath += strprintf(".%lld.legacy.bak", static_cast<long long>(ts));
        if (fs::exists(backupPath)) {
            backupPath += strprintf(".%lld", static_cast<long long>(GetTimeMillis()));
        }
        if (!CopyFileSecure0600(absPath, backupPath, errOut)) {
            return false;
        }

        // 5. Read all (key, value) records from BDB backup and compute deterministic SHA-256
        std::vector<RawKV> bdbRows;
        RawKVListCleanseGuard bdbCleanseGuard{bdbRows};
        if (!ReadAllBDBRecordsStandalone(backupPath, bdbRows, errOut)) {
            return false;
        }
        preDigest = ComputeRecordsDigest(bdbRows);
        migratedCount = bdbRows.size();

        // 6. Write all records into temp SQLite3 database in a single ACID transaction
        fs::path tmpPath = absPath;
        tmpPath += strprintf(".%lld.sqlite.tmp", static_cast<long long>(GetTimeMillis()));
        if (fs::is_symlink(tmpPath) || fs::exists(tmpPath)) {
            errOut = strprintf("Temporary migration path already exists or is a symlink: %s", tmpPath.string());
            return false;
        }

        {
            SQLiteDatabase tmpDb;
            if (!tmpDb.Open(tmpPath.string(), true, false, false, errOut)) {
                boost::system::error_code ec;
                fs::remove(tmpPath, ec);
                return false;
            }
            if (!tmpDb.TxnBegin()) {
                tmpDb.Close();
                boost::system::error_code ec;
                fs::remove(tmpPath, ec);
                errOut = "Failed starting SQLite migration transaction";
                return false;
            }
            for (const auto& kv : bdbRows) {
                if (!tmpDb.WriteRaw(kv.first.data(), kv.first.size(),
                                    kv.second.data(), kv.second.size(), false)) {
                    tmpDb.TxnAbort();
                    tmpDb.Close();
                    boost::system::error_code ec;
                    fs::remove(tmpPath, ec);
                    errOut = "Failed writing record into SQLite database during migration";
                    return false;
                }
            }
            if (!tmpDb.TxnCommit()) {
                tmpDb.TxnAbort();
                tmpDb.Close();
                boost::system::error_code ec;
                fs::remove(tmpPath, ec);
                errOut = "Failed committing SQLite migration transaction";
                return false;
            }

            std::string integrityDetails;
            if (!tmpDb.IntegrityCheck(integrityDetails)) {
                tmpDb.Close();
                boost::system::error_code ec;
                fs::remove(tmpPath, ec);
                errOut = strprintf("SQLite integrity_check failed: %s", integrityDetails);
                return false;
            }

            // Byte-for-byte SHA-256 readback verification from SQLite temp DB
            std::vector<RawKV> sqliteRows;
            RawKVListCleanseGuard sqliteCleanseGuard{sqliteRows};
            if (!tmpDb.ReadAllOrdered(sqliteRows, errOut)) {
                tmpDb.Close();
                boost::system::error_code ec;
                fs::remove(tmpPath, ec);
                return false;
            }
            const uint256 postDigest = ComputeRecordsDigest(sqliteRows);
            if (sqliteRows.size() != bdbRows.size() || postDigest != preDigest) {
                tmpDb.Close();
                boost::system::error_code ec;
                fs::remove(tmpPath, ec);
                errOut = strprintf("Post-migration digest mismatch (bdb_count=%u sqlite_count=%u)",
                                   static_cast<unsigned int>(bdbRows.size()),
                                   static_cast<unsigned int>(sqliteRows.size()));
                return false;
            }
            tmpDb.Close();
        }

        if (!FsyncFile(tmpPath, errOut)) {
            boost::system::error_code ec;
            fs::remove(tmpPath, ec);
            return false;
        }

        // 7. Atomically swap SQLite file into active wallet path & switch backend registry
#ifndef WIN32
        if (::rename(tmpPath.string().c_str(), absPath.string().c_str()) != 0) {
            errOut = strprintf("Atomic rename %s -> %s failed: %s",
                               tmpPath.string(), absPath.string(), std::strerror(errno));
            boost::system::error_code ec;
            fs::remove(tmpPath, ec);
            return false;
        }
        SyncParentDirectory(absPath);
#else
        try {
            fs::rename(tmpPath, absPath);
        } catch (const std::exception& e) {
            errOut = e.what();
            boost::system::error_code ec;
            fs::remove(tmpPath, ec);
            return false;
        }
#endif

        g_sqlitedb.RegisterBackend(dbKey, WalletDBBackend::SQLITE);
    }

    // 8. Post-swap verification load into a clean CWallet instance (with automatic rollback on failure)
    auto rollbackFromBackup = [&](const std::string& reason) {
        DebugLock<decltype(pLoaded->cs_wallet)> loadedRollbackLock(
            pLoaded ? &pLoaded->cs_wallet : nullptr, "pLoaded->cs_wallet", __FILE__, __LINE__);
        {
            LOCK(g_sqlitedb.cs_db);
            g_sqlitedb.CloseDb(dbKey);
            g_sqlitedb.RegisterBackend(dbKey, WalletDBBackend::BDB);
        }
        fs::path restoreTmp = absPath;
        restoreTmp += strprintf(".%lld.restore.tmp", static_cast<long long>(GetTimeMillis()));
        std::string restoreErr;
        if (CopyFileSecure0600(backupPath, restoreTmp, restoreErr)) {
#ifndef WIN32
            if (::rename(restoreTmp.string().c_str(), absPath.string().c_str()) == 0) {
                SyncParentDirectory(absPath);
            } else {
                boost::system::error_code ec;
                fs::remove(restoreTmp, ec);
            }
#else
            boost::system::error_code ec;
            fs::rename(restoreTmp, absPath, ec);
#endif
        }
        errOut = reason;
    };

    CAmount postBalance = 0;
    size_t postTxCount = 0;
    size_t postKeysVerified = 0;
    size_t postBlsVerified = 0;
    size_t postMnMetaCount = 0;

    {
        CWallet verifyWallet(dbKey);
        DBErrors loadErr = CWalletDB(dbKey, "r+").LoadWallet(&verifyWallet);
        if (loadErr != DB_LOAD_OK) {
            rollbackFromBackup(strprintf("Post-migration CWalletDB::LoadWallet failed with error %d", static_cast<int>(loadErr)));
            return false;
        }
        if (verifyWallet.GetDBFormatName() != "sqlite") {
            rollbackFromBackup("Post-migration database format verification failed");
            return false;
        }

        LOCK2(cs_main, verifyWallet.cs_wallet);
        postBalance = verifyWallet.GetAvailableBalance();
        postTxCount = verifyWallet.mapWallet.size();
        postMnMetaCount = verifyWallet.mapMasternodeMeta.size();

        std::set<CKeyID> postKeyIDs;
        verifyWallet.GetKeys(postKeyIDs);
        postKeysVerified = postKeyIDs.size();

        if (pLoaded) {
            if (verifyWallet.IsCrypted() != preWasCrypted) {
                rollbackFromBackup("Post-migration encryption state mismatch");
                return false;
            }
            if (postTxCount != preTxCount ||
                postBalance != preBalance ||
                postMnMetaCount != preMnMetaCount ||
                verifyWallet.mapAddressBook.size() != preAddressBookCount ||
                postKeyIDs != preKeyIDs) {
                rollbackFromBackup("Post-migration wallet balance/tx/keys/mnmeta/addressbook mismatch");
                return false;
            }
        }

        if (verifyWallet.IsCrypted()) {
            postBlsVerified = verifyWallet.mapCryptedBLSKeys.size();
            if (pLoaded && postBlsVerified != preBlsKeyCount) {
                rollbackFromBackup("Post-migration encrypted BLS key count mismatch");
                return false;
            }
            if (!passphrase.empty()) {
                if (!verifyWallet.Unlock(passphrase, false)) {
                    rollbackFromBackup("Post-migration passphrase verification failed on SQLite wallet");
                    return false;
                }
                for (const CKeyID& kid : postKeyIDs) {
                    CKey ecOut;
                    if (!verifyWallet.GetKey(kid, ecOut) || !ecOut.IsValid()) {
                        rollbackFromBackup("Post-migration ECDSA key decryption check failed");
                        return false;
                    }
                    ecOut = CKey();
                }
                for (const auto& kv : verifyWallet.mapCryptedBLSKeys) {
                    CBLSSecretKey blsOut;
                    if (!verifyWallet.GetBLSKey(kv.first, blsOut) || !blsOut.IsValid()) {
                        rollbackFromBackup("Post-migration BLS key decryption check failed");
                        return false;
                    }
                    blsOut.Reset();
                }
            }
        } else {
            postBlsVerified = verifyWallet.mapBLSKeys.size();
            if (pLoaded && postBlsVerified != preBlsKeyCount) {
                rollbackFromBackup("Post-migration plaintext BLS key count mismatch");
                return false;
            }
        }

        // Flush verify handle cleanly so refcount returns to zero before resuming loaded wallet
        g_sqlitedb.Flush(false);
    }

    CWalletDB::IncrementUpdateCounter();

    resultOut.pushKV("wallet_name", resolvedName);
    resultOut.pushKV("backup_path", backupPath.string());
    resultOut.pushKV("format", "sqlite");
    resultOut.pushKV("records_migrated", static_cast<uint64_t>(migratedCount));
    resultOut.pushKV("sha256_verified", true);
    resultOut.pushKV("records_sha256", preDigest.GetHex());
    resultOut.pushKV("integrity_check", "ok");
    resultOut.pushKV("balance", ValueFromAmount(postBalance));
    resultOut.pushKV("txcount", static_cast<uint64_t>(postTxCount));
    resultOut.pushKV("keys_verified", static_cast<uint64_t>(postKeysVerified));
    resultOut.pushKV("bls_keys_verified", static_cast<uint64_t>(postBlsVerified));
    resultOut.pushKV("mnmeta_verified", static_cast<uint64_t>(postMnMetaCount));
    return true;
}
