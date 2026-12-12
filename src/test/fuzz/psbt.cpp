// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "test/fuzz/fuzz.h"

#include "psbt.h"
#include "streams.h"
#include "version.h"

#include <exception>
#include <string>

FUZZ_TARGET(psbt)
{
    // 1. Raw binary PSBT deserialization + sanity/finalization checks
    try {
        CDataStream ds(reinterpret_cast<const char*>(buffer.data()),
                       reinterpret_cast<const char*>(buffer.data() + buffer.size()),
                       SER_NETWORK, PROTOCOL_VERSION);
        PartiallySignedTransaction psbt;
        ds >> psbt;
        (void)psbt.IsNull();
        (void)psbt.IsSane();
        if (psbt.IsSane()) {
            const std::string encoded = EncodeBase64PSBT(psbt);
            PartiallySignedTransaction roundtrip;
            std::string err;
            (void)DecodeBase64PSBT(roundtrip, encoded, err);
            PartiallySignedTransaction merged(psbt);
            (void)merged.Merge(psbt);
        }
        (void)FinalizePSBT(psbt);
        CMutableTransaction extracted;
        (void)FinalizeAndExtractPSBT(psbt, extracted);
    } catch (const std::exception&) {
    }

    // 2. Base64 string path
    try {
        const std::string b64(reinterpret_cast<const char*>(buffer.data()), buffer.size());
        PartiallySignedTransaction psbt;
        std::string err;
        (void)DecodeBase64PSBT(psbt, b64, err);
    } catch (const std::exception&) {
    }
}
