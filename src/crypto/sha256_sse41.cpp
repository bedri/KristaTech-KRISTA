// Copyright (c) 2018-2021 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#if defined(HAVE_CONFIG_H)
#include "config/kristatech-config.h"
#endif

#include <stdint.h>

#if defined(ENABLE_SSE41) && (defined(__x86_64__) || defined(__amd64__) || defined(__i386__))

#include <smmintrin.h>

namespace {

static inline __m128i Add4(__m128i a, __m128i b, __m128i c, __m128i d)
{
    return _mm_add_epi32(_mm_add_epi32(a, b), _mm_add_epi32(c, d));
}

static inline __m128i Ch(__m128i x, __m128i y, __m128i z)
{
    return _mm_xor_si128(z, _mm_and_si128(x, _mm_xor_si128(y, z)));
}

static inline __m128i Maj(__m128i x, __m128i y, __m128i z)
{
    return _mm_or_si128(_mm_and_si128(x, y), _mm_and_si128(z, _mm_or_si128(x, y)));
}

static inline __m128i RotR(__m128i x, int n)
{
    return _mm_or_si128(_mm_srli_epi32(x, n), _mm_slli_epi32(x, 32 - n));
}

static inline __m128i Sigma0(__m128i x)
{
    return _mm_xor_si128(RotR(x, 2), _mm_xor_si128(RotR(x, 13), RotR(x, 22)));
}

static inline __m128i Sigma1(__m128i x)
{
    return _mm_xor_si128(RotR(x, 6), _mm_xor_si128(RotR(x, 11), RotR(x, 25)));
}

static inline __m128i sigma0(__m128i x)
{
    return _mm_xor_si128(RotR(x, 7), _mm_xor_si128(RotR(x, 18), _mm_srli_epi32(x, 3)));
}

static inline __m128i sigma1(__m128i x)
{
    return _mm_xor_si128(RotR(x, 17), _mm_xor_si128(RotR(x, 19), _mm_srli_epi32(x, 10)));
}

static inline void Round4(__m128i a, __m128i b, __m128i c, __m128i& d,
                          __m128i e, __m128i f, __m128i g, __m128i& h,
                          uint32_t k, __m128i w)
{
    const __m128i t1 = Add4(h, Sigma1(e), Ch(e, f, g), _mm_add_epi32(_mm_set1_epi32(static_cast<int>(k)), w));
    const __m128i t2 = _mm_add_epi32(Sigma0(a), Maj(a, b, c));
    d = _mm_add_epi32(d, t1);
    h = _mm_add_epi32(t1, t2);
}

static inline void Transpose4x4(const __m128i& r0, const __m128i& r1, const __m128i& r2, const __m128i& r3,
                                __m128i& c0, __m128i& c1, __m128i& c2, __m128i& c3)
{
    const __m128i t0 = _mm_unpacklo_epi32(r0, r1);
    const __m128i t1 = _mm_unpacklo_epi32(r2, r3);
    const __m128i t2 = _mm_unpackhi_epi32(r0, r1);
    const __m128i t3 = _mm_unpackhi_epi32(r2, r3);
    c0 = _mm_unpacklo_epi64(t0, t1);
    c1 = _mm_unpackhi_epi64(t0, t1);
    c2 = _mm_unpacklo_epi64(t2, t3);
    c3 = _mm_unpackhi_epi64(t2, t3);
}

static void Transform4(__m128i* s, __m128i* w)
{
    static const uint32_t K[64] = {
        0x428a2f98u, 0x71374491u, 0xb5c0fbcfull, 0xe9b5dba5u, 0x3956c25bu, 0x59f111f1u, 0x923f82a4u, 0xab1c5ed5u,
        0xd807aa98u, 0x12835b01u, 0x243185beu, 0x550c7dc3u, 0x72be5d74u, 0x80deb1feu, 0x9bdc06a7u, 0xc19bf174u,
        0xe49b69c1u, 0xefbe4786u, 0x0fc19dc6u, 0x240ca1ccu, 0x2de92c6fu, 0x4a7484aau, 0x5cb0a9dcu, 0x76f988dau,
        0x983e5152u, 0xa831c66du, 0xb00327c8u, 0xbf597fc7u, 0xc6e00bf3u, 0xd5a79147u, 0x06ca6351u, 0x14292967u,
        0x27b70a85u, 0x2e1b2138u, 0x4d2c6dfcu, 0x53380d13u, 0x650a7354u, 0x766a0abbu, 0x81c2c92eu, 0x92722c85u,
        0xa2bfe8a1u, 0xa81a664bu, 0xc24b8b70u, 0xc76c51a3u, 0xd192e819u, 0xd6990624u, 0xf40e3585u, 0x106aa070u,
        0x19a4c116u, 0x1e376c08u, 0x2748774cu, 0x34b0bcb5u, 0x391c0cb3u, 0x4ed8aa4au, 0x5b9cca4fu, 0x682e6ff3u,
        0x748f82eeu, 0x78a5636fu, 0x84c87814u, 0x8cc70208u, 0x90befffau, 0xa4506cebu, 0xbef9a3f7u, 0xc67178f2u,
    };

    __m128i a = s[0], b = s[1], c = s[2], d = s[3], e = s[4], f = s[5], g = s[6], h = s[7];
    for (int i = 0; i < 64; i += 8) {
        if (i >= 16) {
            for (int j = 0; j < 8; ++j) {
                const int idx = (i + j) & 15;
                w[idx] = Add4(w[idx], sigma1(w[(idx + 14) & 15]), w[(idx + 9) & 15], sigma0(w[(idx + 1) & 15]));
            }
        }
        Round4(a, b, c, d, e, f, g, h, K[i + 0], w[(i + 0) & 15]);
        Round4(h, a, b, c, d, e, f, g, K[i + 1], w[(i + 1) & 15]);
        Round4(g, h, a, b, c, d, e, f, K[i + 2], w[(i + 2) & 15]);
        Round4(f, g, h, a, b, c, d, e, K[i + 3], w[(i + 3) & 15]);
        Round4(e, f, g, h, a, b, c, d, K[i + 4], w[(i + 4) & 15]);
        Round4(d, e, f, g, h, a, b, c, K[i + 5], w[(i + 5) & 15]);
        Round4(c, d, e, f, g, h, a, b, K[i + 6], w[(i + 6) & 15]);
        Round4(b, c, d, e, f, g, h, a, K[i + 7], w[(i + 7) & 15]);
    }
    s[0] = _mm_add_epi32(s[0], a);
    s[1] = _mm_add_epi32(s[1], b);
    s[2] = _mm_add_epi32(s[2], c);
    s[3] = _mm_add_epi32(s[3], d);
    s[4] = _mm_add_epi32(s[4], e);
    s[5] = _mm_add_epi32(s[5], f);
    s[6] = _mm_add_epi32(s[6], g);
    s[7] = _mm_add_epi32(s[7], h);
}

static inline void InitState4(__m128i* s)
{
    s[0] = _mm_set1_epi32(static_cast<int>(0x6a09e667u));
    s[1] = _mm_set1_epi32(static_cast<int>(0xbb67ae85u));
    s[2] = _mm_set1_epi32(static_cast<int>(0x3c6ef372u));
    s[3] = _mm_set1_epi32(static_cast<int>(0xa54ff53au));
    s[4] = _mm_set1_epi32(static_cast<int>(0x510e527fu));
    s[5] = _mm_set1_epi32(static_cast<int>(0x9b05688cu));
    s[6] = _mm_set1_epi32(static_cast<int>(0x1f83d9abu));
    s[7] = _mm_set1_epi32(static_cast<int>(0x5be0cd19u));
}

} // namespace

namespace sha256d64_sse41 {

void Transform_4way(unsigned char* out, const unsigned char* in)
{
    const __m128i bswap = _mm_set_epi8(12, 13, 14, 15, 8, 9, 10, 11, 4, 5, 6, 7, 0, 1, 2, 3);
    __m128i s[8];
    __m128i w[16];

    InitState4(s);

    // Load 4x 64-byte inputs transposed into w[0..15]
    for (int grp = 0; grp < 4; ++grp) {
        const int baseOff = grp * 16;
        const __m128i r0 = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(in + 0 * 64 + baseOff)), bswap);
        const __m128i r1 = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(in + 1 * 64 + baseOff)), bswap);
        const __m128i r2 = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(in + 2 * 64 + baseOff)), bswap);
        const __m128i r3 = _mm_shuffle_epi8(_mm_loadu_si128(reinterpret_cast<const __m128i*>(in + 3 * 64 + baseOff)), bswap);
        Transpose4x4(r0, r1, r2, r3, w[grp * 4 + 0], w[grp * 4 + 1], w[grp * 4 + 2], w[grp * 4 + 3]);
    }

    // Pass 1, chunk 0
    Transform4(s, w);

    // Pass 1, chunk 1: padding for 512-bit message
    w[0] = _mm_set1_epi32(static_cast<int>(0x80000000u));
    const __m128i zero = _mm_setzero_si128();
    for (int i = 1; i < 15; ++i) {
        w[i] = zero;
    }
    w[15] = _mm_set1_epi32(512);
    Transform4(s, w);

    // Pass 2: 256-bit intermediate digest + padding
    for (int i = 0; i < 8; ++i) {
        w[i] = s[i];
    }
    w[8] = _mm_set1_epi32(static_cast<int>(0x80000000u));
    for (int i = 9; i < 15; ++i) {
        w[i] = zero;
    }
    w[15] = _mm_set1_epi32(256);
    InitState4(s);
    Transform4(s, w);

    // Transpose and store 4x 32-byte digests
    __m128i d0, d1, d2, d3, d4, d5, d6, d7;
    Transpose4x4(s[0], s[1], s[2], s[3], d0, d1, d2, d3);
    Transpose4x4(s[4], s[5], s[6], s[7], d4, d5, d6, d7);

    _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 0 * 32 + 0), _mm_shuffle_epi8(d0, bswap));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 0 * 32 + 16), _mm_shuffle_epi8(d4, bswap));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 1 * 32 + 0), _mm_shuffle_epi8(d1, bswap));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 1 * 32 + 16), _mm_shuffle_epi8(d5, bswap));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 2 * 32 + 0), _mm_shuffle_epi8(d2, bswap));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 2 * 32 + 16), _mm_shuffle_epi8(d6, bswap));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 3 * 32 + 0), _mm_shuffle_epi8(d3, bswap));
    _mm_storeu_si128(reinterpret_cast<__m128i*>(out + 3 * 32 + 16), _mm_shuffle_epi8(d7, bswap));
}

} // namespace sha256d64_sse41

#endif // defined(ENABLE_SSE41) && x86
