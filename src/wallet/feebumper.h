// Copyright (c) 2017-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_WALLET_FEEBUMPER_H
#define BITCOIN_WALLET_FEEBUMPER_H

#include "amount.h"
#include "policy/fees.h"
#include "primitives/transaction.h"
#include "uint256.h"

#include <string>
#include <vector>

class CWallet;

namespace feebumper {

enum class Result {
    OK,
    INVALID_ADDRESS_OR_KEY,
    INVALID_REQUEST,
    INVALID_PARAMETER,
    WALLET_ERROR,
    MISC_ERROR,
};

struct BumpFeeOptions {
    int confTarget{0};
    CFeeRate feeRate{0};
    bool replaceable{true};
    bool estimateConservative{true};
};

//! Check preconditions and build an unsigned replacement transaction with a higher fee.
Result CreateRateBumpTransaction(CWallet& wallet,
                                 const uint256& txid,
                                 const BumpFeeOptions& options,
                                 std::vector<std::string>& errors,
                                 CAmount& oldFee,
                                 CAmount& newFee,
                                 CMutableTransaction& mtx);

//! Sign all inputs of the replacement transaction using wallet keys.
bool SignTransaction(CWallet& wallet, CMutableTransaction& mtx);

//! Commit the signed replacement transaction to wallet & mempool and link replacement metadata.
Result CommitTransaction(CWallet& wallet,
                         const uint256& txid,
                         CMutableTransaction&& mtx,
                         std::vector<std::string>& errors,
                         uint256& bumpedTxid);

} // namespace feebumper

#endif // BITCOIN_WALLET_FEEBUMPER_H
