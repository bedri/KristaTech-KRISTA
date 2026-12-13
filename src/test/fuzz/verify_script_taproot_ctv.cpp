// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "test/fuzz/fuzz.h"
#include "test/fuzz/FuzzedDataProvider.h"

#include "chainparams.h"
#include "coins.h"
#include "policy/policy.h"
#include "primitives/transaction.h"
#include "script/interpreter.h"
#include "script/script.h"
#include "streams.h"
#include "version.h"

#include <algorithm>
#include <exception>
#include <vector>

FUZZ_TARGET(verify_script_taproot_ctv)
{
    if (buffer.size() < 8) {
        return;
    }

    FuzzedDataProvider fdp(buffer.data(), buffer.size());
    const unsigned int flagsMask =
        STANDARD_SCRIPT_VERIFY_FLAGS |
        SCRIPT_VERIFY_TAPROOT |
        SCRIPT_VERIFY_TAPROOT_BIP341 |
        SCRIPT_VERIFY_CHECKTEMPLATEVERIFY |
        SCRIPT_VERIFY_SIGPUSHONLY |
        SCRIPT_VERIFY_NULLDUMMY;
    const unsigned int flags = fdp.ConsumeIntegral<unsigned int>() & flagsMask;

    const std::vector<unsigned char> txBytes = fdp.ConsumeRemainingBytes<unsigned char>();
    try {
        CDataStream ds(reinterpret_cast<const char*>(txBytes.data()),
                       reinterpret_cast<const char*>(txBytes.data() + txBytes.size()),
                       SER_NETWORK, PROTOCOL_VERSION);
        CTransaction tx;
        ds >> tx;
        if (tx.vin.empty() || tx.vin.size() > 4 || tx.vout.size() > 8) {
            return;
        }

        std::vector<CTxOut> prevouts;
        prevouts.reserve(tx.vin.size());
        for (size_t i = 0; i < tx.vin.size(); ++i) {
            if (tx.vin[i].scriptSig.size() > MAX_SCRIPT_SIZE ||
                tx.vin[i].scriptWitness.stack.size() > 32) {
                return;
            }
            size_t witnessBytes = 0;
            for (const auto& item : tx.vin[i].scriptWitness.stack) {
                witnessBytes += item.size();
            }
            if (witnessBytes > MAX_SCRIPT_SIZE) {
                return;
            }

            CTxOut prev;
            if (!ds.empty()) {
                ds >> prev;
            }
            if (prev.scriptPubKey.size() > MAX_SCRIPT_SIZE) {
                return;
            }
            if (!Params().GetConsensus().MoneyRange(prev.nValue)) {
                prev.nValue = 0;
            }
            prevouts.push_back(std::move(prev));
        }

        PrecomputedTransactionData precom(tx);
        precom.Init(tx, std::vector<CTxOut>(prevouts));
        for (size_t i = 0; i < tx.vin.size(); ++i) {
            ScriptError serror = SCRIPT_ERR_OK;
            (void)VerifyScript(tx.vin[i].scriptSig,
                               prevouts[i].scriptPubKey,
                               &tx.vin[i].scriptWitness,
                               flags,
                               TransactionSignatureChecker(&tx, static_cast<unsigned int>(i), prevouts[i].nValue, precom),
                               &serror);
        }
    } catch (const std::exception&) {
    }
}
