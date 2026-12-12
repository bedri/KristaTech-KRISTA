// Copyright (c) 2020-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "blockfilter.h"
#include "streams.h"
#include "test/fuzz/FuzzedDataProvider.h"
#include "test/fuzz/fuzz.h"

#include <cstdint>
#include <exception>
#include <vector>

FUZZ_TARGET(blockfilter)
{
    FuzzedDataProvider fdp(buffer.data(), buffer.size());

    const uint64_t k0 = fdp.ConsumeIntegral<uint64_t>();
    const uint64_t k1 = fdp.ConsumeIntegral<uint64_t>();
    const uint8_t P = fdp.ConsumeIntegralInRange<uint8_t>(0, 40);
    const uint32_t M = fdp.ConsumeIntegral<uint32_t>();
    const std::vector<unsigned char> encoded = fdp.ConsumeBytes<unsigned char>(4096);

    try {
        GCSFilter::Params params(k0, k1, P, M);
        GCSFilter decoded(params, encoded);
        (void)decoded.Match(std::vector<unsigned char>{0x01, 0x02});
        GCSFilter::ElementSet q = {{0xaa}, {0xbb, 0xcc}};
        (void)decoded.MatchAny(q);
    } catch (const std::exception&) {
    }

    // Build + round-trip from fuzzed element set
    if (P <= MAX_GOLOMB_RICE_P && M > 0) {
        try {
            GCSFilter::Params valid_params(k0, k1, P, M);
            GCSFilter::ElementSet elements;
            const size_t n_items = fdp.ConsumeIntegralInRange<size_t>(0, 32);
            for (size_t i = 0; i < n_items; ++i) {
                elements.insert(fdp.ConsumeBytes<unsigned char>(64));
            }
            GCSFilter built(valid_params, elements);
            GCSFilter reparsed(valid_params, built.GetEncoded());
            (void)reparsed.MatchAny(elements);
        } catch (const std::exception&) {
        }
    }

    // Full wire-format BlockFilter deserialization
    try {
        CDataStream ds(reinterpret_cast<const char*>(buffer.data()),
                       reinterpret_cast<const char*>(buffer.data() + buffer.size()),
                       SER_NETWORK, PROTOCOL_VERSION);
        BlockFilter bf;
        ds >> bf;
        (void)bf.GetHash();
        (void)bf.ComputeHeader(uint256());
    } catch (const std::exception&) {
    }
}
