// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTA_MINER_AUTOREG_H
#define KRISTA_MINER_AUTOREG_H

#include "pubkey.h"

#ifdef ENABLE_WALLET
class CWallet;

void AutoRegisterMiner(CWallet* pwallet, const CPubKey& pubkey);
#endif // ENABLE_WALLET

bool TryAcquireMinerRegistrationSlot();
void ReleaseMinerRegistrationSlot();

inline bool ComparePubKeys(const CPubKey& pk1, const CPubKey& pk2)
{
    if (pk1 == pk2) return true;
    if (!pk1.IsValid() || !pk2.IsValid()) return false;
    return CXOnlyPubKey(pk1) == CXOnlyPubKey(pk2);
}

#endif // KRISTA_MINER_AUTOREG_H
