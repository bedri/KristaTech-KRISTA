// Copyright (c) 2016 The Bitcoin Core developers
// Copyright (c) 2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "wallet/test/wallet_test_fixture.h"

#include "rpc/server.h"
#include "wallet/db.h"
#include "wallet/sqlite.h"
#include "wallet/wallet.h"
#include "wallet/walletmanager.h"
#include "wallet/rpcwallet.h"

void clean()
{
    const bool fManaged = (pwalletMain != nullptr && g_wallet_manager.HasPointer(pwalletMain));
    CWallet* pUnmanaged = fManaged ? nullptr : pwalletMain;
    g_wallet_manager.UnloadAllWallets();
    delete pUnmanaged;
    pwalletMain = nullptr;

    bitdb.Flush(true);
    bitdb.Reset();
    g_sqlitedb.Flush(true);
    g_sqlitedb.Reset();
}

WalletTestingSetup::WalletTestingSetup(): TestingSetup()
{
    //initZKSNARKS(); // init zk-snarks lib

    clean(); // todo: research why we have an initialized bitdb here.
    bitdb.MakeMock();
    walletRegisterRPCCommands();

    bool fFirstRun;
    pwalletMain = new CWallet("test_wallet.dat");
    pwalletMain->LoadWallet(fFirstRun);
    RegisterValidationInterface(pwalletMain);
}

WalletTestingSetup::~WalletTestingSetup()
{
    if (pwalletMain && !g_wallet_manager.HasPointer(pwalletMain)) {
        UnregisterValidationInterface(pwalletMain);
    }
    clean();
}
