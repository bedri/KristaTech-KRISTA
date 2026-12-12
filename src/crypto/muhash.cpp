// Copyright (c) 2017-2024 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "crypto/muhash.h"

#include "crypto/chacha20.h"
#include "crypto/common.h"
#include "crypto/sha256.h"
#include "streams.h"
#include "version.h"

#include <cstring>
#include <limits>

namespace {

inline void Mul64(uint64_t a, uint64_t b, uint64_t& lo, uint64_t& hi)
{
#ifdef __SIZEOF_INT128__
    const unsigned __int128 prod = static_cast<unsigned __int128>(a) * static_cast<unsigned __int128>(b);
    lo = static_cast<uint64_t>(prod);
    hi = static_cast<uint64_t>(prod >> 64);
#else
    const uint64_t a_lo = static_cast<uint32_t>(a);
    const uint64_t a_hi = a >> 32;
    const uint64_t b_lo = static_cast<uint32_t>(b);
    const uint64_t b_hi = b >> 32;

    const uint64_t p00 = a_lo * b_lo;
    const uint64_t p01 = a_lo * b_hi;
    const uint64_t p10 = a_hi * b_lo;
    const uint64_t p11 = a_hi * b_hi;

    const uint64_t middle = p01 + static_cast<uint32_t>(p10) + (p00 >> 32);
    lo = (p00 & 0xffffffffULL) | (middle << 32);
    hi = p11 + (p10 >> 32) + (middle >> 32);
#endif
}

inline void MulAdd3(uint64_t a, uint64_t b, uint64_t& c0, uint64_t& c1, uint64_t& c2)
{
    uint64_t tl = 0;
    uint64_t th = 0;
    Mul64(a, b, tl, th);
    c0 += tl;
    th += (c0 < tl) ? 1ULL : 0ULL;
    c1 += th;
    c2 += (c1 < th) ? 1ULL : 0ULL;
}

inline void Add64To3(uint64_t v, uint64_t& c0, uint64_t& c1, uint64_t& c2)
{
    c0 += v;
    const uint64_t carry0 = (c0 < v) ? 1ULL : 0ULL;
    c1 += carry0;
    c2 += (c1 < carry0) ? 1ULL : 0ULL;
}

inline uint64_t Extract3(uint64_t& c0, uint64_t& c1, uint64_t& c2)
{
    const uint64_t ret = c0;
    c0 = c1;
    c1 = c2;
    c2 = 0;
    return ret;
}

inline void SquareN(Num3072& x, int n)
{
    for (int i = 0; i < n; ++i) {
        x.Multiply(x);
    }
}

} // namespace

Num3072::Num3072(const unsigned char (&data)[BYTE_SIZE])
{
    for (size_t i = 0; i < LIMBS; ++i) {
        limbs[i] = ReadLE64(data + i * 8);
    }
    if (IsOverflow()) {
        FullReduce();
    }
}

void Num3072::SetToOne()
{
    limbs[0] = 1;
    for (size_t i = 1; i < LIMBS; ++i) {
        limbs[i] = 0;
    }
}

bool Num3072::IsOverflow() const
{
    if (limbs[0] <= std::numeric_limits<uint64_t>::max() - MAX_PRIME_DIFF) {
        return false;
    }
    for (size_t i = 1; i < LIMBS; ++i) {
        if (limbs[i] != std::numeric_limits<uint64_t>::max()) {
            return false;
        }
    }
    return true;
}

void Num3072::FullReduce()
{
    uint64_t c0 = MAX_PRIME_DIFF;
    uint64_t c1 = 0;
    for (size_t i = 0; i < LIMBS; ++i) {
        c0 += limbs[i];
        c1 = (c0 < limbs[i]) ? 1ULL : 0ULL;
        limbs[i] = c0;
        c0 = c1;
    }
}

void Num3072::Multiply(const Num3072& a)
{
    uint64_t prod[LIMBS * 2];
    uint64_t c0 = 0;
    uint64_t c1 = 0;
    uint64_t c2 = 0;

    for (size_t j = 0; j < LIMBS; ++j) {
        for (size_t i = 0; i <= j; ++i) {
            MulAdd3(limbs[i], a.limbs[j - i], c0, c1, c2);
        }
        prod[j] = Extract3(c0, c1, c2);
    }
    for (size_t j = LIMBS; j < LIMBS * 2 - 1; ++j) {
        for (size_t i = j - LIMBS + 1; i < LIMBS; ++i) {
            MulAdd3(limbs[i], a.limbs[j - i], c0, c1, c2);
        }
        prod[j] = Extract3(c0, c1, c2);
    }
    prod[LIMBS * 2 - 1] = c0;

    // Reduce mod 2^3072 - MAX_PRIME_DIFF: 2^3072 === MAX_PRIME_DIFF (mod p)
    c0 = 0;
    c1 = 0;
    c2 = 0;
    for (size_t i = 0; i < LIMBS; ++i) {
        Add64To3(prod[i], c0, c1, c2);
        MulAdd3(prod[i + LIMBS], MAX_PRIME_DIFF, c0, c1, c2);
        limbs[i] = Extract3(c0, c1, c2);
    }

    // Fold carry c0 * 2^3072 (note c0 < 2^22, so c0 * MAX_PRIME_DIFF < 2^43 fits cleanly in uint64_t)
    uint64_t carry = c0 * MAX_PRIME_DIFF;
    for (size_t i = 0; i < LIMBS && carry != 0; ++i) {
        limbs[i] += carry;
        carry = (limbs[i] < carry) ? 1ULL : 0ULL;
    }
    // If limb 47 wrapped around once (at most carry == 1), fold 1 * MAX_PRIME_DIFF
    if (carry != 0) {
        uint64_t top = carry * MAX_PRIME_DIFF;
        for (size_t i = 0; i < LIMBS && top != 0; ++i) {
            limbs[i] += top;
            top = (limbs[i] < top) ? 1ULL : 0ULL;
        }
    }

    if (IsOverflow()) {
        FullReduce();
    }
}

Num3072 Num3072::GetInverse() const
{
    // Compute a^(p - 2) mod p, where p - 2 = (2^3051 - 1) * 2^21 + (2^21 - 1103719).
    const Num3072& x1 = *this;

    Num3072 x2 = x1;
    x2.Multiply(x2);
    x2.Multiply(x1);

    Num3072 x3 = x2;
    x3.Multiply(x3);
    x3.Multiply(x1);

    Num3072 x6 = x3;
    SquareN(x6, 3);
    x6.Multiply(x3);

    Num3072 x12 = x6;
    SquareN(x12, 6);
    x12.Multiply(x6);

    Num3072 x24 = x12;
    SquareN(x24, 12);
    x24.Multiply(x12);

    Num3072 x48 = x24;
    SquareN(x48, 24);
    x48.Multiply(x24);

    Num3072 x96 = x48;
    SquareN(x96, 48);
    x96.Multiply(x48);

    Num3072 x192 = x96;
    SquareN(x192, 96);
    x192.Multiply(x96);

    Num3072 x384 = x192;
    SquareN(x384, 192);
    x384.Multiply(x192);

    Num3072 x768 = x384;
    SquareN(x768, 384);
    x768.Multiply(x384);

    Num3072 x1536 = x768;
    SquareN(x1536, 768);
    x1536.Multiply(x768);

    // Combine 1536 + 768 + 384 + 192 + 96 + 48 + 24 + 3 = 3051 ones
    Num3072 acc = x1536;
    SquareN(acc, 768);
    acc.Multiply(x768);
    SquareN(acc, 384);
    acc.Multiply(x384);
    SquareN(acc, 192);
    acc.Multiply(x192);
    SquareN(acc, 96);
    acc.Multiply(x96);
    SquareN(acc, 48);
    acc.Multiply(x48);
    SquareN(acc, 24);
    acc.Multiply(x24);
    SquareN(acc, 3);
    acc.Multiply(x3);

    // Append low 21 bits: (2^21 - 1103719) = 0xF2899
    static constexpr uint32_t LOW21 = (1U << 21) - 1103719U;
    for (int bit = 20; bit >= 0; --bit) {
        acc.Multiply(acc);
        if ((LOW21 >> bit) & 1U) {
            acc.Multiply(x1);
        }
    }

    return acc;
}

void Num3072::Divide(const Num3072& a)
{
    if (IsOverflow()) {
        FullReduce();
    }
    Num3072 inv = a.GetInverse();
    Multiply(inv);
}

void Num3072::ToBytes(unsigned char (&out)[BYTE_SIZE]) const
{
    Num3072 tmp = *this;
    if (tmp.IsOverflow()) {
        tmp.FullReduce();
    }
    for (size_t i = 0; i < LIMBS; ++i) {
        WriteLE64(out + i * 8, tmp.limbs[i]);
    }
}

Num3072 MuHash3072::ToNum3072(const unsigned char* in, size_t size)
{
    static constexpr unsigned char emptyByte = 0;
    const unsigned char* ptr = (size == 0 && !in) ? &emptyByte : in;
    unsigned char key[CSHA256::OUTPUT_SIZE];
    CSHA256().Write(ptr, size).Finalize(key);
    unsigned char buf[Num3072::BYTE_SIZE];
    ChaCha20(key, sizeof(key)).Output(buf, sizeof(buf));
    return Num3072(buf);
}

MuHash3072::MuHash3072(const unsigned char* in, size_t size) noexcept
{
    m_numerator = ToNum3072(in, size);
}

MuHash3072& MuHash3072::Insert(const unsigned char* in, size_t size) noexcept
{
    m_numerator.Multiply(ToNum3072(in, size));
    return *this;
}

MuHash3072& MuHash3072::Insert(const std::vector<unsigned char>& in) noexcept
{
    return Insert(in.data(), in.size());
}

MuHash3072& MuHash3072::Remove(const unsigned char* in, size_t size) noexcept
{
    m_denominator.Multiply(ToNum3072(in, size));
    return *this;
}

MuHash3072& MuHash3072::Remove(const std::vector<unsigned char>& in) noexcept
{
    return Remove(in.data(), in.size());
}

MuHash3072& MuHash3072::operator*=(const MuHash3072& mul) noexcept
{
    m_numerator.Multiply(mul.m_numerator);
    m_denominator.Multiply(mul.m_denominator);
    return *this;
}

MuHash3072& MuHash3072::operator/=(const MuHash3072& div) noexcept
{
    m_numerator.Multiply(div.m_denominator);
    m_denominator.Multiply(div.m_numerator);
    return *this;
}

void MuHash3072::Finalize(uint256& out) noexcept
{
    m_numerator.Divide(m_denominator);
    m_denominator.SetToOne();
    unsigned char data[Num3072::BYTE_SIZE];
    m_numerator.ToBytes(data);
    CSHA256().Write(data, sizeof(data)).Finalize(out.begin());
}

uint256 MuHash3072::GetHash() const noexcept
{
    MuHash3072 copy = *this;
    uint256 out;
    copy.Finalize(out);
    return out;
}

uint64_t GetCoinBogoSize(const CScript& scriptPubKey)
{
    return 50ULL + static_cast<uint64_t>(scriptPubKey.size());
}

void ApplyCoinToMuHash(MuHash3072& muhash, const COutPoint& outpoint, const Coin& coin, bool fInsert)
{
    CDataStream ss(SER_DISK, CLIENT_VERSION);
    ss << outpoint;
    const uint32_t code = static_cast<uint32_t>(coin.nHeight * 4 + (coin.fCoinBase ? 2 : 0) + (coin.fCoinStake ? 1 : 0));
    ss << code;
    ss << coin.out;
    if (fInsert) {
        muhash.Insert(reinterpret_cast<const unsigned char*>(&ss[0]), ss.size());
    } else {
        muhash.Remove(reinterpret_cast<const unsigned char*>(&ss[0]), ss.size());
    }
}
