// Copyright (c) 2017-2026 The Bitcoin Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_WALLET_WALLETMANAGER_H
#define BITCOIN_WALLET_WALLETMANAGER_H

#include "allocators.h"
#include "fs.h"
#include "sync.h"
#include "wallet/sqlite.h"

#include <memory>
#include <set>
#include <string>
#include <vector>

class CWallet;
class UniValue;

/**
 * Thread-safe manager owning loaded wallets and handling path validation,
 * multi-wallet lifecycle (create/load/unload/list), and lossless BDB->SQLite migration.
 */
class WalletManager
{
private:
    mutable RecursiveMutex cs_wallets;
    mutable RecursiveMutex cs_migrate;
    std::vector<std::shared_ptr<CWallet>> m_wallets;
    std::set<std::string> m_migrating_dbkeys;

    void RefreshPrimaryPointerLocked();

public:
    WalletManager() = default;
    ~WalletManager() = default;

    /** Return base directory for multi-wallets (-walletdir if set, else GetDataDir()). */
    static fs::path GetWalletDir(std::string* errOut = nullptr);

    /** Reject traversal ('..', '.'), symlinks, colons, backslashes, NULs, and oversized names. */
    static bool ValidateWalletName(const std::string& name, std::string& errOut);

    /** Decode percent-encoded /wallet/<name> URI component; rejects NUL bytes and bad escapes. */
    static bool PercentDecodeURI(const std::string& encoded, std::string& decodedOut);

    /** Check whether path contains any symlink component up to stopAt ancestor. */
    static bool HasSymlinkInSubpath(const fs::path& path, const fs::path& stopAt, std::string& errOut);

    /** Resolve wallet name for creation inside wallet dir (relative to GetDataDir() when inside it). */
    static bool ResolveWalletPathForCreate(const std::string& name, fs::path& absPathOut, std::string& dbKeyOut, std::string& errOut);

    /** Resolve existing wallet name or path for load/migrate. */
    static bool ResolveWalletPathForLoad(const std::string& name, fs::path& absPathOut, std::string& dbKeyOut, std::string& errOut);

    void AddWallet(const std::shared_ptr<CWallet>& wallet);
    bool RemoveWallet(const std::shared_ptr<CWallet>& wallet);
    std::shared_ptr<CWallet> GetWallet(const std::string& name) const;
    std::shared_ptr<CWallet> GetWalletByPtr(const CWallet* ptr) const;
    std::shared_ptr<CWallet> GetPrimaryWallet() const;
    std::vector<std::shared_ptr<CWallet>> GetWallets() const;
    bool HasWallet(const std::string& name) const;
    bool HasPointer(const CWallet* ptr) const;
    bool IsWalletMigrating(const std::string& dbKey) const;
    size_t GetWalletCount() const;

    std::vector<std::string> ListWallets() const;
    bool ListWalletDir(std::vector<std::string>& walletsOut, std::string& errOut) const;

    void FlushAll(bool fShutdown);
    void UnloadAllWallets();

    std::shared_ptr<CWallet> CreateWallet(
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
        int& rpcErrCodeOut);

    std::shared_ptr<CWallet> LoadWallet(
        const std::string& name,
        std::string& warningOut,
        std::string& errOut,
        int& rpcErrCodeOut);

    bool UnloadWallet(
        const std::string& name,
        std::string& warningOut,
        std::string& errOut,
        int& rpcErrCodeOut);

    bool MigrateWallet(
        const std::string& name,
        const SecureString& passphrase,
        UniValue& resultOut,
        std::string& errOut,
        int& rpcErrCodeOut);
};

extern WalletManager g_wallet_manager;

#endif // BITCOIN_WALLET_WALLETMANAGER_H
