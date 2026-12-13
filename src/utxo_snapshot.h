// Copyright (c) 2009-2024 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_UTXO_SNAPSHOT_H
#define KRISTATECH_UTXO_SNAPSHOT_H

#include "fs.h"
#include "protocol.h"
#include "serialize.h"
#include "uint256.h"

#include <cstdint>
#include <string>

static constexpr unsigned char KRISTA_SNAPSHOT_MAGIC[5] = {'k', 't', 'u', 'x', 'o'};
static constexpr uint16_t KRISTA_SNAPSHOT_VERSION = 2;
static constexpr uint64_t MAX_SNAPSHOT_COINS = 100000000ULL;
static constexpr uint64_t MAX_SNAPSHOT_REWARD_ENTRIES = 10000000ULL;
static constexpr uint64_t MAX_SNAPSHOT_AUX_SEEDS = 16ULL;
static constexpr uint64_t MAX_SNAPSHOT_AUX_DIP3_LISTS = 8ULL;
static constexpr uint64_t MAX_SNAPSHOT_BLS_PINS = 200000ULL;
static constexpr uint64_t MAX_SNAPSHOT_REG_BLOCKS = 4096ULL;
static constexpr uint64_t MAX_SNAPSHOT_BOOTSTRAP_KEYS = 2048ULL;

/**
 * Trusted AssumeUTXO commitment entry registered via -assumeutxo=<height>:<blockhash>:<snapshot_hash>
 * or RegisterTrustedAssumeutxo().
 */
struct AssumeutxoData {
    int height{0};
    uint256 blockhash;
    uint256 snapshot_hash;
    uint64_t nChainTx{0};
};

/**
 * Fixed-size (279-byte) binary metadata header committing jointly to KristaTech's
 * UTXO set (MuHash3072), DIP3 Deterministic Masternode List, KTIP-0015 Reward Ledger,
 * PoS StakeModifierV2, ADAM seed, and epoch/registration consensus auxiliary state.
 */
struct KristaSnapshotMetadata {
    unsigned char magic[5]{'k', 't', 'u', 'x', 'o'};
    uint16_t version{KRISTA_SNAPSHOT_VERSION};
    unsigned char network_magic[4]{0, 0, 0, 0};
    uint256 base_blockhash;
    int32_t base_height{0};
    uint64_t coins_count{0};
    uint256 utxo_muhash;
    uint256 dip3_list_hash;
    uint256 reward_ledger_hash;
    uint256 stake_modifier_v2;
    uint256 adam_seed;
    uint256 consensus_aux_hash;
    uint256 snapshot_hash;

    ADD_SERIALIZE_METHODS;

    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action)
    {
        READWRITE(FLATDATA(magic));
        READWRITE(version);
        READWRITE(FLATDATA(network_magic));
        READWRITE(base_blockhash);
        READWRITE(base_height);
        READWRITE(coins_count);
        READWRITE(utxo_muhash);
        READWRITE(dip3_list_hash);
        READWRITE(reward_ledger_hash);
        READWRITE(stake_modifier_v2);
        READWRITE(adam_seed);
        READWRITE(consensus_aux_hash);
        READWRITE(snapshot_hash);
    }
};

/** Compute the tagged SHA-256 consensus commitment hash over all snapshot v2 components. */
uint256 ComputeSnapshotCommitment(
    const CMessageHeader::MessageStartChars& networkMagic,
    const uint256& baseBlockHash,
    int32_t baseHeight,
    uint64_t coinsCount,
    const uint256& utxoMuhash,
    const uint256& dip3ListHash,
    const uint256& rewardLedgerHash,
    const uint256& stakeModifierV2,
    const uint256& adamSeed,
    const uint256& consensusAuxHash);

/** Register a trusted AssumeUTXO commitment for the current runtime session. */
void RegisterTrustedAssumeutxo(const AssumeutxoData& data);

/** Clear all runtime-registered trusted AssumeUTXO commitments. */
void ClearTrustedAssumeutxo();

/** Look up a trusted AssumeUTXO commitment matching height and blockhash. */
bool LookupTrustedAssumeutxo(int height, const uint256& blockhash, AssumeutxoData& out);

/** Parse -assumeutxo=<height>:<blockhash>:<snapshot_hash> argument syntax. */
bool ParseAssumeutxoArg(const std::string& arg, AssumeutxoData& out, std::string& errOut);

/** Atomically dump active UTXO + DIP3 + RewardDB state to a snapshot file (never overwrites). */
bool DumpKristaSnapshot(const fs::path& path, KristaSnapshotMetadata& metaOut, std::string& errOut);

/** Read-only streaming cryptographic audit of a snapshot file + trusted commitment lookup. */
bool VerifyKristaSnapshot(const fs::path& path, KristaSnapshotMetadata& metaOut, bool& fTrustedOut, std::string& errOut);

/**
 * Verify and atomically load a trusted AssumeUTXO snapshot into chainstate, evodb, and rewarddb.
 * Fails unconditionally if cryptographic verification fails or commitment is not trusted.
 */
bool LoadKristaSnapshot(const fs::path& path, KristaSnapshotMetadata& metaOut, std::string& errOut);

#endif // KRISTATECH_UTXO_SNAPSHOT_H
