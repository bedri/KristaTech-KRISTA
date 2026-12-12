// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "test/fuzz/fuzz.h"

#include "consensus/consensus.h"
#include "consensus/merkle.h"
#include "consensus/validation.h"
#include "main.h"
#include "primitives/block.h"
#include "streams.h"
#include "version.h"

#include <exception>

FUZZ_TARGET(block_header_adam)
{
    // Guard against huge allocations on fuzzed blocks
    if (buffer.size() > MAX_BLOCK_SERIALIZED_SIZE) {
        return;
    }

    try {
        CDataStream ds(reinterpret_cast<const char*>(buffer.data()),
                       reinterpret_cast<const char*>(buffer.data() + buffer.size()),
                       SER_NETWORK, PROTOCOL_VERSION);
        CBlockHeader hdr;
        ds >> hdr;
        (void)hdr.GetHash();
        (void)hdr.IsNull();
        CValidationState state;
        CheckBlockHeader(hdr, state, /*fCheckPOW=*/false);
    } catch (const std::exception&) {
    }

    try {
        CDataStream ds(reinterpret_cast<const char*>(buffer.data()),
                       reinterpret_cast<const char*>(buffer.data() + buffer.size()),
                       SER_NETWORK, PROTOCOL_VERSION);
        CBlock block;
        ds >> block;
        (void)block.GetHash();
        (void)block.IsProofOfStake();
        bool mutated = false;
        (void)BlockMerkleRoot(block, &mutated);
        CValidationState state;
        CheckBlock(block, state, /*fCheckPOW=*/false, /*fCheckMerkleRoot=*/true, /*fCheckSig=*/false, nullptr);
    } catch (const std::exception&) {
    }
}
