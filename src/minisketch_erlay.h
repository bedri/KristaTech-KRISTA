// Copyright (c) 2018-2024 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_MINISKETCH_ERLAY_H
#define KRISTATECH_MINISKETCH_ERLAY_H

#include <cstddef>
#include <cstdint>
#include <vector>

namespace erlay {

/** Irreducible polynomial x^32 + x^7 + x^3 + x^2 + 1 over GF(2), matching BIP-330/minisketch. */
static constexpr uint32_t ERLAY_GF32_MODULUS = 0x0000008dU;

/** Upper bound on sketch capacity accepted on the P2P wire (1 KiB max sketch payload). */
static constexpr size_t MAX_ERLAY_SKETCH_CAPACITY = 256;

uint32_t GF32Mul(uint32_t a, uint32_t b);
uint32_t GF32Sqr(uint32_t a);
uint32_t GF32Inv(uint32_t a);
uint32_t GF32Trace(uint32_t a);

/** Solve y^2 + y = c in GF(2^32). Returns false if Trace(c) != 0. */
bool GF32SolveQuadratic(uint32_t c, uint32_t& y0, uint32_t& y1);

/**
 * Pure GF(2^32) PinSketch BCH set-reconciliation sketch (no OpenSSL / external libs).
 * Encodes odd syndromes S_1, S_3, ..., S_{2*capacity - 1} in 4 * capacity bytes.
 */
class PinSketch32
{
private:
    std::vector<uint32_t> m_syndromes;

public:
    PinSketch32() = default;
    explicit PinSketch32(size_t capacity);

    size_t Capacity() const { return m_syndromes.size(); }
    bool IsValid() const { return !m_syndromes.empty() && m_syndromes.size() <= MAX_ERLAY_SKETCH_CAPACITY; }
    const std::vector<uint32_t>& Syndromes() const { return m_syndromes; }

    void Reset(size_t capacity);
    void Add(uint32_t elem);
    bool Merge(const PinSketch32& other);

    std::vector<unsigned char> Serialize() const;
    bool Deserialize(const unsigned char* data, size_t len);

    /**
     * Recover set difference from merged sketch.
     * Verifies decoded elements re-encode cleanly to identical syndromes.
     */
    bool Decode(std::vector<uint32_t>& outElements) const;
};

} // namespace erlay

#endif // KRISTATECH_MINISKETCH_ERLAY_H
