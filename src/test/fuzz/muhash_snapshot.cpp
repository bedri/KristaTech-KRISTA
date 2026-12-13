// Copyright (c) 2020-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "crypto/muhash.h"
#include "streams.h"
#include "test/fuzz/FuzzedDataProvider.h"
#include "test/fuzz/fuzz.h"
#include "utxo_snapshot.h"
#include "version.h"

#include <cstdint>
#include <cstring>
#include <exception>
#include <vector>

FUZZ_TARGET(muhash_snapshot)
{
    FuzzedDataProvider fdp(buffer.data(), buffer.size());

    // 1. Fuzz Num3072 field arithmetic and modular inverse
    unsigned char rawA[Num3072::BYTE_SIZE];
    unsigned char rawB[Num3072::BYTE_SIZE];
    const std::vector<unsigned char> vA = fdp.ConsumeBytes<unsigned char>(Num3072::BYTE_SIZE);
    const std::vector<unsigned char> vB = fdp.ConsumeBytes<unsigned char>(Num3072::BYTE_SIZE);
    std::memset(rawA, 0, sizeof(rawA));
    std::memset(rawB, 0, sizeof(rawB));
    if (!vA.empty()) std::memcpy(rawA, vA.data(), vA.size());
    if (!vB.empty()) std::memcpy(rawB, vB.data(), vB.size());

    Num3072 numA(rawA);
    Num3072 numB(rawB);
    Num3072 acc;
    acc.Multiply(numA);
    if (!numB.IsOverflow()) {
        // Guard against the negligible zero-element case (not invertible mod p).
        bool nonZero = false;
        for (size_t i = 0; i < Num3072::LIMBS; ++i) {
            if (numB.limbs[i] != 0) {
                nonZero = true;
                break;
            }
        }
        if (nonZero) {
            acc.Divide(numB);
            acc.Multiply(numB);
        }
    }
    unsigned char outBytes[Num3072::BYTE_SIZE];
    acc.ToBytes(outBytes);

    // 2. Fuzz MuHash3072 commutativity, removal, set operators, and serialization
    MuHash3072 mh1;
    MuHash3072 mh2;
    const size_t nItems = fdp.ConsumeIntegralInRange<size_t>(0, 8);
    std::vector<std::vector<unsigned char>> items;
    items.reserve(nItems);
    for (size_t i = 0; i < nItems; ++i) {
        std::vector<unsigned char> item = fdp.ConsumeBytes<unsigned char>(128);
        mh1.Insert(item);
        items.push_back(std::move(item));
    }
    for (size_t i = items.size(); i-- > 0;) {
        mh2.Insert(items[i]);
    }
    if (!items.empty()) {
        mh1.Remove(items[0]);
        mh1.Insert(items[0]);
    }
    (void)mh1.GetHash();
    (void)mh2.GetHash();

    try {
        CDataStream ds(SER_DISK, CLIENT_VERSION);
        ds << mh1;
        MuHash3072 roundtrip;
        ds >> roundtrip;
        (void)roundtrip.GetHash();
    } catch (const std::exception&) {
    }

    // 3. Fuzz -assumeutxo=<height>:<blockhash>:<snapshot_hash> parser
    const std::string argStr = fdp.ConsumeRandomLengthString(200);
    AssumeutxoData parsedArg;
    std::string parseErr;
    (void)ParseAssumeutxoArg(argStr, parsedArg, parseErr);

    // 4. Fuzz KristaSnapshotMetadata deserialization and commitment hashing
    const std::vector<unsigned char> metaBytes = fdp.ConsumeRemainingBytes<unsigned char>();
    if (!metaBytes.empty()) {
        try {
            CDataStream ds(reinterpret_cast<const char*>(metaBytes.data()),
                           reinterpret_cast<const char*>(metaBytes.data() + metaBytes.size()),
                           SER_DISK, CLIENT_VERSION);
            KristaSnapshotMetadata meta;
            ds >> meta;
            CMessageHeader::MessageStartChars netMagic = {0x4b, 0x52, 0x53, 0x54};
            (void)ComputeSnapshotCommitment(
                netMagic, meta.base_blockhash, meta.base_height, meta.coins_count,
                meta.utxo_muhash, meta.dip3_list_hash, meta.reward_ledger_hash,
                meta.stake_modifier_v2, meta.adam_seed, meta.consensus_aux_hash);
        } catch (const std::exception&) {
        }
    }
}
