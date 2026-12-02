// Copyright (c) 2014 The Bitcoin developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#if defined(HAVE_CONFIG_H)
#include "config/kristatech-config.h"
#endif

#include "crypto/sha256.h"

#include "compat/cpuid.h"
#include "crypto/common.h"

#include <mutex>
#include <stdexcept>
#include <string.h>
#include <vector>

#if defined(ENABLE_SSE41) && (defined(__x86_64__) || defined(__amd64__) || defined(__i386__))
namespace sha256d64_sse41 {
void Transform_4way(unsigned char* out, const unsigned char* in);
}
#endif

#if defined(ENABLE_AVX2) && (defined(__x86_64__) || defined(__amd64__) || defined(__i386__))
namespace sha256d64_avx2 {
void Transform_8way(unsigned char* out, const unsigned char* in);
}
#endif

#if defined(ENABLE_SHANI) && (defined(__x86_64__) || defined(__amd64__) || defined(__i386__))
namespace sha256_shani {
void Transform(uint32_t* s, const unsigned char* chunk, size_t blocks);
}
namespace sha256d64_shani {
void Transform_2way(unsigned char* out, const unsigned char* in);
}
#endif

// Internal implementation code.
namespace
{
/// Internal SHA-256 implementation.
namespace sha256
{
uint32_t inline Ch(uint32_t x, uint32_t y, uint32_t z) { return z ^ (x & (y ^ z)); }
uint32_t inline Maj(uint32_t x, uint32_t y, uint32_t z) { return (x & y) | (z & (x | y)); }
uint32_t inline Sigma0(uint32_t x) { return (x >> 2 | x << 30) ^ (x >> 13 | x << 19) ^ (x >> 22 | x << 10); }
uint32_t inline Sigma1(uint32_t x) { return (x >> 6 | x << 26) ^ (x >> 11 | x << 21) ^ (x >> 25 | x << 7); }
uint32_t inline sigma0(uint32_t x) { return (x >> 7 | x << 25) ^ (x >> 18 | x << 14) ^ (x >> 3); }
uint32_t inline sigma1(uint32_t x) { return (x >> 17 | x << 15) ^ (x >> 19 | x << 13) ^ (x >> 10); }

/** One round of SHA-256. */
void inline Round(uint32_t a, uint32_t b, uint32_t c, uint32_t& d, uint32_t e, uint32_t f, uint32_t g, uint32_t& h, uint32_t k, uint32_t w)
{
    uint32_t t1 = h + Sigma1(e) + Ch(e, f, g) + k + w;
    uint32_t t2 = Sigma0(a) + Maj(a, b, c);
    d += t1;
    h = t1 + t2;
}

/** Initialize SHA-256 state. */
void inline Initialize(uint32_t* s)
{
    s[0] = 0x6a09e667ul;
    s[1] = 0xbb67ae85ul;
    s[2] = 0x3c6ef372ul;
    s[3] = 0xa54ff53aul;
    s[4] = 0x510e527ful;
    s[5] = 0x9b05688cul;
    s[6] = 0x1f83d9abul;
    s[7] = 0x5be0cd19ul;
}

/** Perform a number of SHA-256 transformations, processing 64-byte chunks. */
void Transform(uint32_t* s, const unsigned char* chunk, size_t blocks)
{
    while (blocks--) {
        uint32_t a = s[0], b = s[1], c = s[2], d = s[3], e = s[4], f = s[5], g = s[6], h = s[7];
        uint32_t w0, w1, w2, w3, w4, w5, w6, w7, w8, w9, w10, w11, w12, w13, w14, w15;

    Round(a, b, c, d, e, f, g, h, 0x428a2f98, w0 = ReadBE32(chunk + 0));
    Round(h, a, b, c, d, e, f, g, 0x71374491, w1 = ReadBE32(chunk + 4));
    Round(g, h, a, b, c, d, e, f, 0xb5c0fbcf, w2 = ReadBE32(chunk + 8));
    Round(f, g, h, a, b, c, d, e, 0xe9b5dba5, w3 = ReadBE32(chunk + 12));
    Round(e, f, g, h, a, b, c, d, 0x3956c25b, w4 = ReadBE32(chunk + 16));
    Round(d, e, f, g, h, a, b, c, 0x59f111f1, w5 = ReadBE32(chunk + 20));
    Round(c, d, e, f, g, h, a, b, 0x923f82a4, w6 = ReadBE32(chunk + 24));
    Round(b, c, d, e, f, g, h, a, 0xab1c5ed5, w7 = ReadBE32(chunk + 28));
    Round(a, b, c, d, e, f, g, h, 0xd807aa98, w8 = ReadBE32(chunk + 32));
    Round(h, a, b, c, d, e, f, g, 0x12835b01, w9 = ReadBE32(chunk + 36));
    Round(g, h, a, b, c, d, e, f, 0x243185be, w10 = ReadBE32(chunk + 40));
    Round(f, g, h, a, b, c, d, e, 0x550c7dc3, w11 = ReadBE32(chunk + 44));
    Round(e, f, g, h, a, b, c, d, 0x72be5d74, w12 = ReadBE32(chunk + 48));
    Round(d, e, f, g, h, a, b, c, 0x80deb1fe, w13 = ReadBE32(chunk + 52));
    Round(c, d, e, f, g, h, a, b, 0x9bdc06a7, w14 = ReadBE32(chunk + 56));
    Round(b, c, d, e, f, g, h, a, 0xc19bf174, w15 = ReadBE32(chunk + 60));

    Round(a, b, c, d, e, f, g, h, 0xe49b69c1, w0 += sigma1(w14) + w9 + sigma0(w1));
    Round(h, a, b, c, d, e, f, g, 0xefbe4786, w1 += sigma1(w15) + w10 + sigma0(w2));
    Round(g, h, a, b, c, d, e, f, 0x0fc19dc6, w2 += sigma1(w0) + w11 + sigma0(w3));
    Round(f, g, h, a, b, c, d, e, 0x240ca1cc, w3 += sigma1(w1) + w12 + sigma0(w4));
    Round(e, f, g, h, a, b, c, d, 0x2de92c6f, w4 += sigma1(w2) + w13 + sigma0(w5));
    Round(d, e, f, g, h, a, b, c, 0x4a7484aa, w5 += sigma1(w3) + w14 + sigma0(w6));
    Round(c, d, e, f, g, h, a, b, 0x5cb0a9dc, w6 += sigma1(w4) + w15 + sigma0(w7));
    Round(b, c, d, e, f, g, h, a, 0x76f988da, w7 += sigma1(w5) + w0 + sigma0(w8));
    Round(a, b, c, d, e, f, g, h, 0x983e5152, w8 += sigma1(w6) + w1 + sigma0(w9));
    Round(h, a, b, c, d, e, f, g, 0xa831c66d, w9 += sigma1(w7) + w2 + sigma0(w10));
    Round(g, h, a, b, c, d, e, f, 0xb00327c8, w10 += sigma1(w8) + w3 + sigma0(w11));
    Round(f, g, h, a, b, c, d, e, 0xbf597fc7, w11 += sigma1(w9) + w4 + sigma0(w12));
    Round(e, f, g, h, a, b, c, d, 0xc6e00bf3, w12 += sigma1(w10) + w5 + sigma0(w13));
    Round(d, e, f, g, h, a, b, c, 0xd5a79147, w13 += sigma1(w11) + w6 + sigma0(w14));
    Round(c, d, e, f, g, h, a, b, 0x06ca6351, w14 += sigma1(w12) + w7 + sigma0(w15));
    Round(b, c, d, e, f, g, h, a, 0x14292967, w15 += sigma1(w13) + w8 + sigma0(w0));

    Round(a, b, c, d, e, f, g, h, 0x27b70a85, w0 += sigma1(w14) + w9 + sigma0(w1));
    Round(h, a, b, c, d, e, f, g, 0x2e1b2138, w1 += sigma1(w15) + w10 + sigma0(w2));
    Round(g, h, a, b, c, d, e, f, 0x4d2c6dfc, w2 += sigma1(w0) + w11 + sigma0(w3));
    Round(f, g, h, a, b, c, d, e, 0x53380d13, w3 += sigma1(w1) + w12 + sigma0(w4));
    Round(e, f, g, h, a, b, c, d, 0x650a7354, w4 += sigma1(w2) + w13 + sigma0(w5));
    Round(d, e, f, g, h, a, b, c, 0x766a0abb, w5 += sigma1(w3) + w14 + sigma0(w6));
    Round(c, d, e, f, g, h, a, b, 0x81c2c92e, w6 += sigma1(w4) + w15 + sigma0(w7));
    Round(b, c, d, e, f, g, h, a, 0x92722c85, w7 += sigma1(w5) + w0 + sigma0(w8));
    Round(a, b, c, d, e, f, g, h, 0xa2bfe8a1, w8 += sigma1(w6) + w1 + sigma0(w9));
    Round(h, a, b, c, d, e, f, g, 0xa81a664b, w9 += sigma1(w7) + w2 + sigma0(w10));
    Round(g, h, a, b, c, d, e, f, 0xc24b8b70, w10 += sigma1(w8) + w3 + sigma0(w11));
    Round(f, g, h, a, b, c, d, e, 0xc76c51a3, w11 += sigma1(w9) + w4 + sigma0(w12));
    Round(e, f, g, h, a, b, c, d, 0xd192e819, w12 += sigma1(w10) + w5 + sigma0(w13));
    Round(d, e, f, g, h, a, b, c, 0xd6990624, w13 += sigma1(w11) + w6 + sigma0(w14));
    Round(c, d, e, f, g, h, a, b, 0xf40e3585, w14 += sigma1(w12) + w7 + sigma0(w15));
    Round(b, c, d, e, f, g, h, a, 0x106aa070, w15 += sigma1(w13) + w8 + sigma0(w0));

    Round(a, b, c, d, e, f, g, h, 0x19a4c116, w0 += sigma1(w14) + w9 + sigma0(w1));
    Round(h, a, b, c, d, e, f, g, 0x1e376c08, w1 += sigma1(w15) + w10 + sigma0(w2));
    Round(g, h, a, b, c, d, e, f, 0x2748774c, w2 += sigma1(w0) + w11 + sigma0(w3));
    Round(f, g, h, a, b, c, d, e, 0x34b0bcb5, w3 += sigma1(w1) + w12 + sigma0(w4));
    Round(e, f, g, h, a, b, c, d, 0x391c0cb3, w4 += sigma1(w2) + w13 + sigma0(w5));
    Round(d, e, f, g, h, a, b, c, 0x4ed8aa4a, w5 += sigma1(w3) + w14 + sigma0(w6));
    Round(c, d, e, f, g, h, a, b, 0x5b9cca4f, w6 += sigma1(w4) + w15 + sigma0(w7));
    Round(b, c, d, e, f, g, h, a, 0x682e6ff3, w7 += sigma1(w5) + w0 + sigma0(w8));
    Round(a, b, c, d, e, f, g, h, 0x748f82ee, w8 += sigma1(w6) + w1 + sigma0(w9));
    Round(h, a, b, c, d, e, f, g, 0x78a5636f, w9 += sigma1(w7) + w2 + sigma0(w10));
    Round(g, h, a, b, c, d, e, f, 0x84c87814, w10 += sigma1(w8) + w3 + sigma0(w11));
    Round(f, g, h, a, b, c, d, e, 0x8cc70208, w11 += sigma1(w9) + w4 + sigma0(w12));
    Round(e, f, g, h, a, b, c, d, 0x90befffa, w12 += sigma1(w10) + w5 + sigma0(w13));
    Round(d, e, f, g, h, a, b, c, 0xa4506ceb, w13 += sigma1(w11) + w6 + sigma0(w14));
    Round(c, d, e, f, g, h, a, b, 0xbef9a3f7, w14 + sigma1(w12) + w7 + sigma0(w15));
    Round(b, c, d, e, f, g, h, a, 0xc67178f2, w15 + sigma1(w13) + w8 + sigma0(w0));

    s[0] += a;
    s[1] += b;
    s[2] += c;
    s[3] += d;
    s[4] += e;
    s[5] += f;
    s[6] += g;
    s[7] += h;
    chunk += 64;
    }
}

} // namespace sha256

namespace sha256d64 {

static void Transform(unsigned char* out, const unsigned char* in, size_t blocks)
{
    static const unsigned char pad1[64] = {
        0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
        0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x02, 0x00
    };
    while (blocks > 0) {
        uint32_t s[8];
        sha256::Initialize(s);
        sha256::Transform(s, in, 1);
        sha256::Transform(s, pad1, 1);

        unsigned char block2[64] = {};
        for (int i = 0; i < 8; ++i) {
            WriteBE32(block2 + i * 4, s[i]);
        }
        block2[32] = 0x80;
        block2[62] = 0x01;
        block2[63] = 0x00;

        sha256::Initialize(s);
        sha256::Transform(s, block2, 1);
        for (int i = 0; i < 8; ++i) {
            WriteBE32(out + i * 4, s[i]);
        }
        in += 64;
        out += 32;
        --blocks;
    }
}

} // namespace sha256d64

void (*Transform)(uint32_t* s, const unsigned char* chunk, size_t blocks) = sha256::Transform;
void (*TransformD64)(unsigned char* out, const unsigned char* in, size_t blocks) = sha256d64::Transform;

#if defined(ENABLE_SHANI) && (defined(__x86_64__) || defined(__amd64__) || defined(__i386__))
static void TransformD64_2way(unsigned char* out, const unsigned char* in, size_t blocks)
{
    while (blocks >= 2) {
        sha256d64_shani::Transform_2way(out, in);
        out += 64;
        in += 128;
        blocks -= 2;
    }
    if (blocks == 1) {
        uint32_t s[8];
        static const unsigned char pad1[64] = {
            0x80, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0,
            0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x02, 0x00
        };
        sha256::Initialize(s);
        sha256_shani::Transform(s, in, 1);
        sha256_shani::Transform(s, pad1, 1);
        unsigned char block2[64] = {};
        for (int i = 0; i < 8; ++i) {
            WriteBE32(block2 + i * 4, s[i]);
        }
        block2[32] = 0x80;
        block2[62] = 0x01;
        block2[63] = 0x00;
        sha256::Initialize(s);
        sha256_shani::Transform(s, block2, 1);
        for (int i = 0; i < 8; ++i) {
            WriteBE32(out + i * 4, s[i]);
        }
    }
}
#endif

#if defined(ENABLE_SSE41) && (defined(__x86_64__) || defined(__amd64__) || defined(__i386__))
static void TransformD64_4way(unsigned char* out, const unsigned char* in, size_t blocks)
{
    while (blocks >= 4) {
        sha256d64_sse41::Transform_4way(out, in);
        out += 128;
        in += 256;
        blocks -= 4;
    }
    if (blocks > 0) {
        sha256d64::Transform(out, in, blocks);
    }
}
#endif

#if defined(ENABLE_AVX2) && (defined(__x86_64__) || defined(__amd64__) || defined(__i386__))
static void TransformD64_8way(unsigned char* out, const unsigned char* in, size_t blocks)
{
    while (blocks >= 8) {
        sha256d64_avx2::Transform_8way(out, in);
        out += 256;
        in += 512;
        blocks -= 8;
    }
#if defined(ENABLE_SSE41)
    if (blocks >= 4) {
        sha256d64_sse41::Transform_4way(out, in);
        out += 128;
        in += 256;
        blocks -= 4;
    }
#endif
    if (blocks > 0) {
        sha256d64::Transform(out, in, blocks);
    }
}
#endif

static bool SelfTest()
{
    // Verify multi-block SHA256 against scalar reference
    static const size_t kMsgLen = 200;
    unsigned char msg[kMsgLen];
    for (size_t i = 0; i < kMsgLen; ++i) {
        msg[i] = static_cast<unsigned char>((i * 73 + 19) & 0xFF);
    }
    unsigned char refSingle[32] = {};
    {
        uint32_t s[8];
        sha256::Initialize(s);
        sha256::Transform(s, msg, 3);
        unsigned char rem[64] = {};
        memcpy(rem, msg + 192, 8);
        rem[8] = 0x80;
        WriteBE64(rem + 56, static_cast<uint64_t>(kMsgLen) * 8);
        sha256::Transform(s, rem, 1);
        for (int i = 0; i < 8; ++i) {
            WriteBE32(refSingle + i * 4, s[i]);
        }
    }
    unsigned char gotSingle[32] = {};
    CSHA256().Write(msg, kMsgLen).Finalize(gotSingle);
    if (memcmp(gotSingle, refSingle, 32) != 0) {
        return false;
    }

    // Verify 1..9 block SHA256D64 out-of-place and in-place against scalar reference
    static const size_t kMaxBlocks = 9;
    std::vector<unsigned char> in(kMaxBlocks * 64);
    for (size_t i = 0; i < in.size(); ++i) {
        in[i] = static_cast<unsigned char>((i * 131 + 7) & 0xFF);
    }
    std::vector<unsigned char> refOut(kMaxBlocks * 32);
    sha256d64::Transform(refOut.data(), in.data(), kMaxBlocks);

    for (size_t b = 1; b <= kMaxBlocks; ++b) {
        std::vector<unsigned char> gotOut(b * 32, 0);
        TransformD64(gotOut.data(), in.data(), b);
        if (memcmp(gotOut.data(), refOut.data(), b * 32) != 0) {
            return false;
        }
        std::vector<unsigned char> inPlace(in.begin(), in.begin() + b * 64);
        TransformD64(inPlace.data(), inPlace.data(), b);
        if (memcmp(inPlace.data(), refOut.data(), b * 32) != 0) {
            return false;
        }
    }
    return true;
}

} // namespace

std::string SHA256AutoDetect()
{
    static std::once_flag g_sha256_init_once;
    static std::string g_sha256_impl = "standard";

    std::call_once(g_sha256_init_once, []() {
        std::string ret = "standard";
        bool have_sse41 = false;
        bool have_avx2 = false;
        bool have_shani = false;

#if (defined(__x86_64__) || defined(__amd64__) || defined(__i386__)) && (defined(__GNUC__) || defined(__clang__))
        uint32_t eax = 0, ebx = 0, ecx = 0, edx = 0;
        GetCPUID(0, 0, eax, ebx, ecx, edx);
        const uint32_t maxLeaf = eax;
        if (maxLeaf >= 1) {
            GetCPUID(1, 0, eax, ebx, ecx, edx);
            const bool have_ssse3 = (ecx & (1u << 9)) != 0;
            have_sse41 = have_ssse3 && ((ecx & (1u << 19)) != 0);
            const bool have_avx = (ecx & (1u << 28)) != 0;
            const bool have_osxsave = (ecx & (1u << 27)) != 0;
            bool os_avx = false;
            if (have_osxsave && have_avx) {
                uint32_t xcr0_eax = 0, xcr0_edx = 0;
                __asm__ __volatile__("xgetbv" : "=a"(xcr0_eax), "=d"(xcr0_edx) : "c"(0));
                os_avx = (xcr0_eax & 6u) == 6u;
            }
            if (maxLeaf >= 7) {
                GetCPUID(7, 0, eax, ebx, ecx, edx);
                have_avx2 = os_avx && ((ebx & (1u << 5)) != 0);
                have_shani = have_sse41 && ((ebx & (1u << 29)) != 0);
            }
        }
#endif

#if defined(ENABLE_SHANI) && (defined(__x86_64__) || defined(__amd64__) || defined(__i386__))
        if (have_shani) {
            Transform = sha256_shani::Transform;
            TransformD64 = TransformD64_2way;
            ret = "shani(1way,2way)";
        } else
#endif
#if defined(ENABLE_AVX2) && (defined(__x86_64__) || defined(__amd64__) || defined(__i386__))
        if (have_avx2 && have_sse41) {
            Transform = sha256::Transform;
            TransformD64 = TransformD64_8way;
            ret = "avx2(1way,8way)";
        } else
#endif
#if defined(ENABLE_SSE41) && (defined(__x86_64__) || defined(__amd64__) || defined(__i386__))
        if (have_sse41) {
            Transform = sha256::Transform;
            TransformD64 = TransformD64_4way;
            ret = "sse41(1way,4way)";
        } else
#endif
        {
            (void)have_sse41;
            (void)have_avx2;
            (void)have_shani;
            Transform = sha256::Transform;
            TransformD64 = sha256d64::Transform;
            ret = "standard";
        }

        if (!SelfTest()) {
            Transform = sha256::Transform;
            TransformD64 = sha256d64::Transform;
            ret = "standard";
        }
        g_sha256_impl = ret;
    });

    return g_sha256_impl;
}

void SHA256D64(unsigned char* output, const unsigned char* input, size_t blocks)
{
    TransformD64(output, input, blocks);
}


////// SHA-256

CSHA256::CSHA256() : bytes(0)
{
    sha256::Initialize(s);
}

CSHA256& CSHA256::Write(const unsigned char* data, size_t len)
{
    const unsigned char* end = data + len;
    size_t bufsize = bytes % 64;
    if (bufsize && bufsize + len >= 64) {
        // Fill the buffer, and process it.
        memcpy(buf + bufsize, data, 64 - bufsize);
        bytes += 64 - bufsize;
        data += 64 - bufsize;
        Transform(s, buf, 1);
        bufsize = 0;
    }
    if (end >= data + 64) {
        size_t blocks = (end - data) / 64;
        Transform(s, data, blocks);
        bytes += blocks * 64;
        data += blocks * 64;
    }
    if (end > data) {
        // Fill the buffer with what remains.
        memcpy(buf + bufsize, data, end - data);
        bytes += end - data;
    }
    return *this;
}

void CSHA256::Finalize(unsigned char hash[OUTPUT_SIZE])
{
    static const unsigned char pad[64] = {0x80};
    unsigned char sizedesc[8];
    WriteBE64(sizedesc, bytes << 3);
    Write(pad, 1 + ((119 - (bytes % 64)) % 64));
    Write(sizedesc, 8);
    FinalizeNoPadding(hash, false);
}

void CSHA256::FinalizeNoPadding(unsigned char hash[OUTPUT_SIZE], bool enforce_compression)
{
    if (enforce_compression && bytes != 64) {
        throw std::length_error("SHA256Compress should be invoked with a 512-bit block");
    }

    WriteBE32(hash, s[0]);
    WriteBE32(hash + 4, s[1]);
    WriteBE32(hash + 8, s[2]);
    WriteBE32(hash + 12, s[3]);
    WriteBE32(hash + 16, s[4]);
    WriteBE32(hash + 20, s[5]);
    WriteBE32(hash + 24, s[6]);
    WriteBE32(hash + 28, s[7]);
}

CSHA256& CSHA256::Reset()
{
    bytes = 0;
    sha256::Initialize(s);
    return *this;
}
