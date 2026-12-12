// Copyright (c) 2020-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "crypto/sha3.h"
#include "crypto/common.h"

#include <algorithm>
#include <cstring>

namespace {

inline uint64_t rotl64(uint64_t x, unsigned int n)
{
    return (x << n) | (x >> (64 - n));
}

} // namespace

void KeccakF(uint64_t (&st)[25])
{
    static constexpr uint64_t RC[24] = {
        0x0000000000000001ULL, 0x0000000000008082ULL, 0x800000000000808aULL, 0x8000000080008000ULL,
        0x000000000000808bULL, 0x0000000080000001ULL, 0x8000000080008081ULL, 0x8000000000008009ULL,
        0x000000000000008aULL, 0x0000000000000088ULL, 0x0000000080008009ULL, 0x000000008000000aULL,
        0x000000008000808bULL, 0x800000000000008bULL, 0x8000000000008089ULL, 0x8000000000008003ULL,
        0x8000000000008002ULL, 0x8000000000000080ULL, 0x000000000000800aULL, 0x800000008000000aULL,
        0x8000000080008081ULL, 0x8000000000008080ULL, 0x0000000080000001ULL, 0x8000000080008008ULL,
    };

    static constexpr unsigned int RHO_ROT[24] = {
        1, 3, 6, 10, 15, 21, 28, 36, 45, 55, 2, 14,
        27, 41, 56, 8, 25, 43, 62, 18, 39, 61, 20, 44
    };

    static constexpr unsigned int PILN[24] = {
        10, 7, 11, 17, 18, 3, 5, 16, 8, 21, 24, 4,
        15, 23, 19, 13, 12, 2, 20, 14, 22, 9, 6, 1
    };

    for (int r = 0; r < 24; ++r) {
        // Theta
        uint64_t bc[5];
        for (int i = 0; i < 5; ++i) {
            bc[i] = st[i] ^ st[i + 5] ^ st[i + 10] ^ st[i + 15] ^ st[i + 20];
        }
        for (int i = 0; i < 5; ++i) {
            const uint64_t t = bc[(i + 4) % 5] ^ rotl64(bc[(i + 1) % 5], 1);
            for (int j = 0; j < 25; j += 5) {
                st[j + i] ^= t;
            }
        }

        // Rho + Pi
        uint64_t t = st[1];
        for (int i = 0; i < 24; ++i) {
            const unsigned int j = PILN[i];
            bc[0] = st[j];
            st[j] = rotl64(t, RHO_ROT[i]);
            t = bc[0];
        }

        // Chi
        for (int j = 0; j < 25; j += 5) {
            for (int i = 0; i < 5; ++i) {
                bc[i] = st[j + i];
            }
            for (int i = 0; i < 5; ++i) {
                st[j + i] ^= (~bc[(i + 1) % 5]) & bc[(i + 2) % 5];
            }
        }

        // Iota
        st[0] ^= RC[r];
    }
}

SHA3_256::SHA3_256()
{
    Reset();
}

SHA3_256& SHA3_256::Reset()
{
    std::memset(m_state, 0, sizeof(m_state));
    std::memset(m_buffer, 0, sizeof(m_buffer));
    m_pos = 0;
    return *this;
}

SHA3_256& SHA3_256::Write(const unsigned char* data, size_t len)
{
    while (len > 0) {
        const size_t take = std::min(len, RATE_BYTES - m_pos);
        std::memcpy(m_buffer + m_pos, data, take);
        m_pos += take;
        data += take;
        len -= take;
        if (m_pos == RATE_BYTES) {
            for (size_t i = 0; i < RATE_BYTES / 8; ++i) {
                m_state[i] ^= ReadLE64(m_buffer + i * 8);
            }
            KeccakF(m_state);
            m_pos = 0;
        }
    }
    return *this;
}

void SHA3_256::Finalize(unsigned char hash[OUTPUT_SIZE])
{
    std::memset(m_buffer + m_pos, 0, RATE_BYTES - m_pos);
    m_buffer[m_pos] ^= 0x06;
    m_buffer[RATE_BYTES - 1] ^= 0x80;
    for (size_t i = 0; i < RATE_BYTES / 8; ++i) {
        m_state[i] ^= ReadLE64(m_buffer + i * 8);
    }
    KeccakF(m_state);
    for (size_t i = 0; i < OUTPUT_SIZE / 8; ++i) {
        WriteLE64(hash + i * 8, m_state[i]);
    }
}
