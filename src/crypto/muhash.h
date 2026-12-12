// Copyright (c) 2017-2024 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_CRYPTO_MUHASH_H
#define KRISTATECH_CRYPTO_MUHASH_H

#include "coins.h"
#include "primitives/transaction.h"
#include "script/script.h"
#include "serialize.h"
#include "uint256.h"

#include <cstddef>
#include <cstdint>
#include <vector>

/**
 * Element modulo 2^3072 - 1103717 used internally by MuHash3072.
 */
class Num3072
{
public:
    static constexpr size_t LIMBS = 48;
    static constexpr size_t BYTE_SIZE = 384;
    static constexpr uint64_t MAX_PRIME_DIFF = 1103717ULL;

    uint64_t limbs[LIMBS];

    Num3072() { SetToOne(); }
    explicit Num3072(const unsigned char (&data)[BYTE_SIZE]);

    void SetToOne();
    bool IsOverflow() const;
    void FullReduce();

    void Multiply(const Num3072& a);
    void Divide(const Num3072& a);
    Num3072 GetInverse() const;

    void ToBytes(unsigned char (&out)[BYTE_SIZE]) const;
};

/**
 * Rolling order-independent set hash modulo 2^3072 - 1103717 (no OpenSSL).
 * Supports O(1) element insertion and removal, set multiplication/division, and
 * final SHA-256 reduction.
 */
class MuHash3072
{
private:
    Num3072 m_numerator;
    Num3072 m_denominator;

    static Num3072 ToNum3072(const unsigned char* in, size_t size);

public:
    MuHash3072() noexcept = default;
    explicit MuHash3072(const unsigned char* in, size_t size) noexcept;

    MuHash3072& Insert(const unsigned char* in, size_t size) noexcept;
    MuHash3072& Insert(const std::vector<unsigned char>& in) noexcept;

    MuHash3072& Remove(const unsigned char* in, size_t size) noexcept;
    MuHash3072& Remove(const std::vector<unsigned char>& in) noexcept;

    MuHash3072& operator*=(const MuHash3072& mul) noexcept;
    MuHash3072& operator/=(const MuHash3072& div) noexcept;

    void Finalize(uint256& out) noexcept;
    uint256 GetHash() const noexcept;

    ADD_SERIALIZE_METHODS;

    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action)
    {
        unsigned char numBytes[Num3072::BYTE_SIZE];
        unsigned char denBytes[Num3072::BYTE_SIZE];
        if (!ser_action.ForRead()) {
            m_numerator.ToBytes(numBytes);
            m_denominator.ToBytes(denBytes);
        }
        READWRITE(FLATDATA(numBytes));
        READWRITE(FLATDATA(denBytes));
        if (ser_action.ForRead()) {
            m_numerator = Num3072(numBytes);
            m_denominator = Num3072(denBytes);
        }
    }
};

/** Canonical UTXO bogo-size estimate used across UTXO stats and CoinStatsIndex. */
uint64_t GetCoinBogoSize(const CScript& scriptPubKey);

/** Insert or remove a single serialized UTXO entry into/from a MuHash3072 accumulator. */
void ApplyCoinToMuHash(MuHash3072& muhash, const COutPoint& outpoint, const Coin& coin, bool fInsert);

#endif // KRISTATECH_CRYPTO_MUHASH_H
