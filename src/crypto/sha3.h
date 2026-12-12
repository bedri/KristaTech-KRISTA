// Copyright (c) 2020-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_CRYPTO_SHA3_H
#define BITCOIN_CRYPTO_SHA3_H

#include <cstddef>
#include <cstdint>

//! FIPS 202 Keccak-f[1600] permutation.
void KeccakF(uint64_t (&st)[25]);

/** A hasher class for SHA3-256 (FIPS 202). */
class SHA3_256
{
private:
    uint64_t m_state[25];
    unsigned char m_buffer[136];
    size_t m_pos{0};

    static constexpr size_t RATE_BYTES = 136;

public:
    static constexpr size_t OUTPUT_SIZE = 32;

    SHA3_256();
    SHA3_256& Write(const unsigned char* data, size_t len);
    void Finalize(unsigned char hash[OUTPUT_SIZE]);
    SHA3_256& Reset();
};

#endif // BITCOIN_CRYPTO_SHA3_H
