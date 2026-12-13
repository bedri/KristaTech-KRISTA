// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "test/fuzz/fuzz.h"
#include "test/fuzz/FuzzedDataProvider.h"

#include "bloom.h"
#include "merkleblock.h"
#include "primitives/transaction.h"
#include "streams.h"
#include "version.h"

#include <exception>
#include <vector>

FUZZ_TARGET(torcontrol_and_bloom)
{
    FuzzedDataProvider fdp(buffer.data(), buffer.size());

    // 1. CBloomFilter deserialize, constraints check, insert, contains, reset/clear
    try {
        CDataStream ds(reinterpret_cast<const char*>(buffer.data()),
                       reinterpret_cast<const char*>(buffer.data() + buffer.size()),
                       SER_NETWORK, PROTOCOL_VERSION);
        CBloomFilter bf;
        ds >> bf;
        bf.UpdateEmptyFull();
        if (bf.IsWithinSizeConstraints()) {
            const std::vector<unsigned char> key = fdp.ConsumeBytes<unsigned char>(32);
            bf.insert(key);
            (void)bf.contains(key);
            (void)bf.MatchesAll();
            bf.reset(fdp.ConsumeIntegral<unsigned int>());
            bf.clear();
        }
    } catch (const std::exception&) {
    }

    // 2. CRollingBloomFilter operations
    {
        CRollingBloomFilter rbf(16, 0.01);
        for (int i = 0; i < 4 && fdp.remaining_bytes() > 0; ++i) {
            const std::vector<unsigned char> item = fdp.ConsumeBytes<unsigned char>(32);
            rbf.insert(item);
            (void)rbf.contains(item);
        }
        rbf.reset();
    }

    // 3. CMerkleBlock & CPartialMerkleTree deserialization + ExtractMatches
    try {
        CDataStream ds(reinterpret_cast<const char*>(buffer.data()),
                       reinterpret_cast<const char*>(buffer.data() + buffer.size()),
                       SER_NETWORK, PROTOCOL_VERSION);
        CMerkleBlock mb;
        ds >> mb;
        std::vector<uint256> matches;
        (void)mb.txn.ExtractMatches(matches);
    } catch (const std::exception&) {
    }
}
