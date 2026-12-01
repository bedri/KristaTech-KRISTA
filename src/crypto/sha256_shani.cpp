// Copyright (c) 2017-2021 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#if defined(HAVE_CONFIG_H)
#include "config/kristatech-config.h"
#endif

#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#if defined(ENABLE_SHANI) && (defined(__x86_64__) || defined(__amd64__) || defined(__i386__))

#include <immintrin.h>

namespace {

static inline void QuadRound_SHANI(__m128i& s0, __m128i& s1, const __m128i& w, const __m128i& k)
{
    const __m128i msg = _mm_add_epi32(w, k);
    s1 = _mm_sha256rnds2_epu32(s1, s0, msg);
    s0 = _mm_sha256rnds2_epu32(s0, s1, _mm_shuffle_epi32(msg, 0x0E));
}

static inline void NextMsg(__m128i& m0, const __m128i& m1, const __m128i& m2, const __m128i& m3)
{
    m0 = _mm_sha256msg1_epu32(m0, m1);
    m0 = _mm_add_epi32(m0, _mm_alignr_epi8(m3, m2, 4));
    m0 = _mm_sha256msg2_epu32(m0, m3);
}

static const uint32_t SHA256_K_GROUPS[16][4] = {
    {0x428a2f98u, 0x71374491u, 0xb5c0fbcfull, 0xe9b5dba5u},
    {0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u},
    {0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u},
    {0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u},
    {0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu},
    {0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau},
    {0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u},
    {0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u},
    {0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u},
    {0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u},
    {0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u},
    {0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u},
    {0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u},
    {0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u},
    {0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u},
    {0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u},
};

static inline __m128i LoadK(int g)
{
    return _mm_setr_epi32(
        static_cast<int>(SHA256_K_GROUPS[g][0]),
        static_cast<int>(SHA256_K_GROUPS[g][1]),
        static_cast<int>(SHA256_K_GROUPS[g][2]),
        static_cast<int>(SHA256_K_GROUPS[g][3]));
}

static inline void InitSHANIState(__m128i& state0, __m128i& state1)
{
    // state0 = [a, b, e, f], state1 = [c, d, g, h]
    state0 = _mm_set_epi32(static_cast<int>(0x6a09e667u), static_cast<int>(0xbb67ae85u),
                           static_cast<int>(0x510e527fu), static_cast<int>(0x9b05688cu));
    state1 = _mm_set_epi32(static_cast<int>(0x3c6ef372u), static_cast<int>(0xa54ff53au),
                           static_cast<int>(0x1f83d9abu), static_cast<int>(0x5be0cd19u));
}

static inline void TransformOneBlockWords(__m128i& state0, __m128i& state1, __m128i msg0, __m128i msg1, __m128i msg2, __m128i msg3)
{
    const __m128i save0 = state0;
    const __m128i save1 = state1;

    QuadRound_SHANI(state0, state1, msg0, LoadK(0));
    QuadRound_SHANI(state0, state1, msg1, LoadK(1));
    NextMsg(msg0, msg1, msg2, msg3);
    QuadRound_SHANI(state0, state1, msg2, LoadK(2));
    NextMsg(msg1, msg2, msg3, msg0);
    QuadRound_SHANI(state0, state1, msg3, LoadK(3));
    NextMsg(msg2, msg3, msg0, msg1);

    QuadRound_SHANI(state0, state1, msg0, LoadK(4));
    NextMsg(msg3, msg0, msg1, msg2);
    QuadRound_SHANI(state0, state1, msg1, LoadK(5));
    NextMsg(msg0, msg1, msg2, msg3);
    QuadRound_SHANI(state0, state1, msg2, LoadK(6));
    NextMsg(msg1, msg2, msg3, msg0);
    QuadRound_SHANI(state0, state1, msg3, LoadK(7));
    NextMsg(msg2, msg3, msg0, msg1);

    QuadRound_SHANI(state0, state1, msg0, LoadK(8));
    NextMsg(msg3, msg0, msg1, msg2);
    QuadRound_SHANI(state0, state1, msg1, LoadK(9));
    NextMsg(msg0, msg1, msg2, msg3);
    QuadRound_SHANI(state0, state1, msg2, LoadK(10));
    NextMsg(msg1, msg2, msg3, msg0);
    QuadRound_SHANI(state0, state1, msg3, LoadK(11));
    NextMsg(msg2, msg3, msg0, msg1);

    QuadRound_SHANI(state0, state1, msg0, LoadK(12));
    NextMsg(msg3, msg0, msg1, msg2);
    QuadRound_SHANI(state0, state1, msg1, LoadK(13));
    QuadRound_SHANI(state0, state1, msg2, LoadK(14));
    QuadRound_SHANI(state0, state1, msg3, LoadK(15));

    state0 = _mm_add_epi32(state0, save0);
    state1 = _mm_add_epi32(state1, save1);
}

static inline void TransformTwoBlocksWords(
    __m128i& s0a, __m128i& s1a, __m128i a0, __m128i a1, __m128i a2, __m128i a3,
    __m128i& s0b, __m128i& s1b, __m128i b0, __m128i b1, __m128i b2, __m128i b3)
{
    const __m128i save0a = s0a;
    const __m128i save1a = s1a;
    const __m128i save0b = s0b;
    const __m128i save1b = s1b;

    QuadRound_SHANI(s0a, s1a, a0, LoadK(0));
    QuadRound_SHANI(s0b, s1b, b0, LoadK(0));

    QuadRound_SHANI(s0a, s1a, a1, LoadK(1));
    QuadRound_SHANI(s0b, s1b, b1, LoadK(1));
    NextMsg(a0, a1, a2, a3);
    NextMsg(b0, b1, b2, b3);

    QuadRound_SHANI(s0a, s1a, a2, LoadK(2));
    QuadRound_SHANI(s0b, s1b, b2, LoadK(2));
    NextMsg(a1, a2, a3, a0);
    NextMsg(b1, b2, b3, b0);

    QuadRound_SHANI(s0a, s1a, a3, LoadK(3));
    QuadRound_SHANI(s0b, s1b, b3, LoadK(3));
    NextMsg(a2, a3, a0, a1);
    NextMsg(b2, b3, b0, b1);

    for (int g = 4; g <= 12; g += 4) {
        QuadRound_SHANI(s0a, s1a, a0, LoadK(g + 0));
        QuadRound_SHANI(s0b, s1b, b0, LoadK(g + 0));
        NextMsg(a3, a0, a1, a2);
        NextMsg(b3, b0, b1, b2);

        QuadRound_SHANI(s0a, s1a, a1, LoadK(g + 1));
        QuadRound_SHANI(s0b, s1b, b1, LoadK(g + 1));
        if (g < 12) {
            NextMsg(a0, a1, a2, a3);
            NextMsg(b0, b1, b2, b3);
        }

        QuadRound_SHANI(s0a, s1a, a2, LoadK(g + 2));
        QuadRound_SHANI(s0b, s1b, b2, LoadK(g + 2));
        if (g < 12) {
            NextMsg(a1, a2, a3, a0);
            NextMsg(b1, b2, b3, b0);
        }

        QuadRound_SHANI(s0a, s1a, a3, LoadK(g + 3));
        QuadRound_SHANI(s0b, s1b, b3, LoadK(g + 3));
        if (g < 12) {
            NextMsg(a2, a3, a0, a1);
            NextMsg(b2, b3, b0, b1);
        }
    }

    s0a = _mm_add_epi32(s0a, save0a);
    s1a = _mm_add_epi32(s1a, save1a);
    s0b = _mm_add_epi32(s0b, save0b);
    s1b = _mm_add_epi32(s1b, save1b);
}

static inline void StateToDigestBE(const __m128i& state0, const __m128i& state1, unsigned char* out32)
{
    // Convert from state0=[a,b,e,f], state1=[c,d,g,h] to big-endian 32-byte digest
    const __m128i tmp = _mm_shuffle_epi32(state0, 0x1B);   // [f, e, b, a]
    const __m128i s1s = _mm_shuffle_epi32(state1, 0xB1);   // [d, c, h, g]
    const __m128i abcd = _mm_blend_epi16(tmp, s1s, 0xF0);  // [d, c, b, a]
    const __m128i efgh = _mm_alignr_epi8(s1s, tmp, 8);     // [h, g, f, e]
    const __m128i bswap = _mm_set_epi8(12, 13, 14, 15, 8, 9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3);
    _mm_storeu_si128(reinterpret_cast<__m128i*>(out32), _mm_shuffle_epi8(abcd, bswap));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(out32 + 16), _mm_shuffle_epi8(efgh, bswap));
}

static inline void StateToMessageWords(const __m128i& state0, const __m128i& state1, __m128i& msg0, __m128i& msg1)
{
    const __m128i tmp = _mm_shuffle_epi32(state0, 0x1B);
    const __m128i s1s = _mm_shuffle_epi32(state1, 0xB1);
    msg0 = _mm_blend_epi16(tmp, s1s, 0xF0); // [d, c, b, a]
    msg1 = _mm_alignr_epi8(s1s, tmp, 8);    // [h, g, f, e]
}

} // namespace

namespace sha256_shani {

void Transform(uint32_t* s, const unsigned char* chunk, size_t blocks)
{
    if (blocks == 0) {
        return;
    }

    const __m128i bswap = _mm_set_epi8(12, 13, 14, 15, 8, 9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3);

    __m128i tmp = _mm_loadu_si128(reinterpret_cast<const __m128i*>(s));     // [d, c, b, a]
    __m128i s1 = _mm_loadu_si128(reinterpret_cast<const __m128i*>(s + 4));  // [h, g, f, e]
    tmp = _mm_shuffle_epi32(tmp, 0xB1);                                     // [c, d, a, b]
    s1 = _mm_shuffle_epi32(s1, 0x1B);                                       // [e, f, g, h]
    __m128i state0 = _mm_alignr_epi8(tmp, s1, 8);                           // [a, b, e, f]
    __m128i state1 = _mm_blend_epi16(s1, tmp, 0xF0);                        // [c, d, g, h]

    while (blocks > 0) {
        const __m128i m0 = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(chunk + 0)), bswap);
        const __m128i m1 = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(chunk + 16)), bswap);
        const __m128i m2 = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(chunk + 32)), bswap);
        const __m128i m3 = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(chunk + 48)), bswap);
        TransformOneBlockWords(state0, state1, m0, m1, m2, m3);
        chunk += 64;
        --blocks;
    }

    tmp = _mm_shuffle_epi32(state0, 0x1B);
    s1 = _mm_shuffle_epi32(state1, 0xB1);
    _mm_storeu_si128(reinterpret_cast<__m128i*>(s), _mm_blend_epi16(tmp, s1, 0xF0));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(s + 4), _mm_alignr_epi8(s1, tmp, 8));
}

} // namespace sha256_shani

namespace sha256d64_shani {

void Transform_2way(unsigned char* out, const unsigned char* in)
{
    const __m128i bswap = _mm_set_epi8(12, 13, 14, 15, 8, 9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3);

    // Pass 1, chunk 0: 64-byte inputs for streams A and B
    __m128i s0a, s1a, s0b, s1b;
    InitSHANIState(s0a, s1a);
    InitSHANIState(s0b, s1b);

    const __m128i a0 = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(in + 0)), bswap);
    const __m128i a1 = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(in + 16)), bswap);
    const __m128i a2 = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(in + 32)), bswap);
    const __m128i a3 = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(in + 48)), bswap);

    const __m128i b0 = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(in + 64)), bswap);
    const __m128i b1 = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(in + 80)), bswap);
    const __m128i b2 = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(in + 96)), bswap);
    const __m128i b3 = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(in + 112)), bswap);

    TransformTwoBlocksWords(s0a, s1a, a0, a1, a2, a3, s0b, s1b, b0, b1, b2, b3);

    // Pass 1, chunk 1: SHA-256 padding for 512-bit input
    const __m128i pad0 = _mm_set_epi32(0, 0, 0, static_cast<int>(0x80000000u));
    const __m128i zero = _mm_setzero_si128();
    const __m128i pad3_512 = _mm_set_epi32(512, 0, 0, 0);
    TransformTwoBlocksWords(s0a, s1a, pad0, zero, zero, pad3_512, s0b, s1b, pad0, zero, zero, pad3_512);

    // Pass 2: 32-byte intermediate digest + padding for 256-bit input
    __m128i p2a0, p2a1, p2b0, p2b1;
    StateToMessageWords(s0a, s1a, p2a0, p2a1);
    StateToMessageWords(s0b, s1b, p2b0, p2b1);

    InitSHANIState(s0a, s1a);
    InitSHANIState(s0b, s1b);
    const __m128i pad3_256 = _mm_set_epi32(256, 0, 0, 0);
    TransformTwoBlocksWords(s0a, s1a, p2a0, p2a1, pad0, pad3_256, s0b, s1b, p2b0, p2b1, pad0, pad3_256);

    StateToDigestBE(s0a, s1a, out);
    StateToDigestBE(s0b, s1b, out + 32);
}

} // namespace sha256d64_shani

#endif // defined(ENABLE_SHANI) && x86
