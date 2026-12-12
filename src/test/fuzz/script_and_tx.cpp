// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "test/fuzz/fuzz.h"

#include "base58.h"
#include "consensus/tx_verify.h"
#include "consensus/validation.h"
#include "primitives/transaction.h"
#include "script/standard.h"
#include "streams.h"
#include "version.h"

#include <exception>

FUZZ_TARGET(script_and_tx)
{
    for (int ser_flags : {0, SERIALIZE_TRANSACTION_NO_WITNESS}) {
        try {
            CDataStream ds(reinterpret_cast<const char*>(buffer.data()),
                           reinterpret_cast<const char*>(buffer.data() + buffer.size()),
                           SER_NETWORK, PROTOCOL_VERSION | ser_flags);
            CTransaction tx;
            ds >> tx;
            (void)tx.GetHash();
            (void)tx.GetWitnessHash();
            (void)GetTransactionWeight(tx);
            CValidationState state;
            (void)CheckTransaction(tx, state);
            for (const CTxOut& txout : tx.vout) {
                CTxDestination dest;
                if (ExtractDestination(txout.scriptPubKey, dest)) {
                    const std::string encoded = EncodeDestination(dest);
                    (void)DecodeDestination(encoded);
                }
            }
        } catch (const std::exception&) {
        }
    }
}
