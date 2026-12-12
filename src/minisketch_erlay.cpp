// Copyright (c) 2018-2024 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "minisketch_erlay.h"

#include "crypto/common.h"

#include <algorithm>
#include <utility>

namespace erlay {

uint32_t GF32Mul(uint32_t a, uint32_t b)
{
    uint32_t res = 0;
    while (b != 0) {
        if (b & 1U) {
            res ^= a;
        }
        const bool hi = (a & 0x80000000U) != 0;
        a <<= 1;
        if (hi) {
            a ^= ERLAY_GF32_MODULUS;
        }
        b >>= 1;
    }
    return res;
}

uint32_t GF32Sqr(uint32_t a)
{
    return GF32Mul(a, a);
}

uint32_t GF32Inv(uint32_t a)
{
    if (a == 0) {
        return 0;
    }
    // a^(2^32 - 2) = product_{i=1}^{31} a^(2^i)
    uint32_t acc = 1;
    uint32_t cur = a;
    for (int i = 1; i <= 31; ++i) {
        cur = GF32Sqr(cur);
        acc = GF32Mul(acc, cur);
    }
    return acc;
}

uint32_t GF32Trace(uint32_t a)
{
    uint32_t tr = a;
    uint32_t cur = a;
    for (int i = 1; i < 32; ++i) {
        cur = GF32Sqr(cur);
        tr ^= cur;
    }
    return tr;
}

namespace {

uint32_t FindTraceOneElement()
{
    // A field basis element x^k = (1 << k) is guaranteed to have Trace == 1.
    for (int k = 0; k < 32; ++k) {
        const uint32_t basis = 1U << k;
        if (GF32Trace(basis) == 1U) {
            return basis;
        }
    }
    return 0;
}

} // namespace

bool GF32SolveQuadratic(uint32_t c, uint32_t& y0, uint32_t& y1)
{
    if (GF32Trace(c) != 0U) {
        return false;
    }
    static const uint32_t delta = FindTraceOneElement();
    if (delta == 0) {
        return false;
    }

    uint32_t acc = 0;
    uint32_t dPow = GF32Sqr(delta);
    uint32_t cSum = c;
    uint32_t cPow = c;
    for (int i = 1; i <= 31; ++i) {
        acc ^= GF32Mul(dPow, cSum);
        dPow = GF32Sqr(dPow);
        cPow = GF32Sqr(cPow);
        cSum ^= cPow;
    }
    y0 = acc;
    y1 = acc ^ 1U;
    return true;
}

namespace {

using Poly = std::vector<uint32_t>;

void PolyTrim(Poly& p)
{
    while (!p.empty() && p.back() == 0) {
        p.pop_back();
    }
}

Poly PolyAdd(const Poly& a, const Poly& b)
{
    Poly res(std::max(a.size(), b.size()), 0);
    for (size_t i = 0; i < a.size(); ++i) {
        res[i] ^= a[i];
    }
    for (size_t i = 0; i < b.size(); ++i) {
        res[i] ^= b[i];
    }
    PolyTrim(res);
    return res;
}

void PolyModAssign(Poly& a, const Poly& mod)
{
    PolyTrim(a);
    if (mod.empty()) {
        return;
    }
    const size_t modDeg = mod.size() - 1;
    const uint32_t modLeadInv = GF32Inv(mod.back());
    while (a.size() >= mod.size() && !a.empty()) {
        const size_t shift = a.size() - 1 - modDeg;
        const uint32_t factor = (mod.back() == 1U) ? a.back() : GF32Mul(a.back(), modLeadInv);
        for (size_t i = 0; i <= modDeg; ++i) {
            a[i + shift] ^= GF32Mul(factor, mod[i]);
        }
        PolyTrim(a);
    }
}

Poly PolyMulMod(const Poly& a, const Poly& b, const Poly& mod)
{
    if (a.empty() || b.empty()) {
        return {};
    }
    Poly prod(a.size() + b.size() - 1, 0);
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i] == 0) continue;
        for (size_t j = 0; j < b.size(); ++j) {
            if (b[j] == 0) continue;
            prod[i + j] ^= GF32Mul(a[i], b[j]);
        }
    }
    PolyModAssign(prod, mod);
    return prod;
}

Poly PolySqrMod(const Poly& a, const Poly& mod)
{
    if (a.empty()) {
        return {};
    }
    // Characteristic 2: (sum a_i x^i)^2 = sum a_i^2 x^(2i)
    Poly sq(a.size() * 2 - 1, 0);
    for (size_t i = 0; i < a.size(); ++i) {
        if (a[i] != 0) {
            sq[i * 2] = GF32Sqr(a[i]);
        }
    }
    PolyModAssign(sq, mod);
    return sq;
}

Poly PolyDivExact(Poly a, const Poly& b)
{
    PolyTrim(a);
    if (b.empty() || a.size() < b.size()) {
        return {};
    }
    const size_t bDeg = b.size() - 1;
    const uint32_t bLeadInv = GF32Inv(b.back());
    Poly q(a.size() - bDeg, 0);
    while (a.size() >= b.size() && !a.empty()) {
        const size_t shift = a.size() - 1 - bDeg;
        const uint32_t factor = (b.back() == 1U) ? a.back() : GF32Mul(a.back(), bLeadInv);
        q[shift] ^= factor;
        for (size_t i = 0; i <= bDeg; ++i) {
            a[i + shift] ^= GF32Mul(factor, b[i]);
        }
        PolyTrim(a);
    }
    PolyTrim(q);
    return q;
}

void PolyMakeMonic(Poly& p)
{
    PolyTrim(p);
    if (p.empty() || p.back() == 1U) {
        return;
    }
    const uint32_t inv = GF32Inv(p.back());
    for (uint32_t& c : p) {
        c = GF32Mul(c, inv);
    }
}

Poly PolyGCD(Poly a, Poly b)
{
    PolyTrim(a);
    PolyTrim(b);
    while (!b.empty()) {
        PolyModAssign(a, b);
        std::swap(a, b);
    }
    PolyMakeMonic(a);
    return a;
}

bool HasOnlyDistinctGF32Roots(const Poly& p)
{
    // p divides (x^(2^32) - x) iff x^(2^32) == x (mod p).
    Poly cur = {0U, 1U}; // x
    PolyModAssign(cur, p);
    for (int i = 0; i < 32; ++i) {
        cur = PolySqrMod(cur, p);
    }
    Poly expectedX = {0U, 1U};
    PolyModAssign(expectedX, p);
    return cur == expectedX;
}

bool FactorMonicSquareFree(const Poly& p, std::vector<uint32_t>& roots)
{
    if (p.size() <= 1) {
        return true;
    }
    if (p.size() == 2) {
        // x + p[0] = 0 -> root = p[0]
        if (p[0] == 0) {
            return false;
        }
        roots.push_back(p[0]);
        return true;
    }
    if (p.size() == 3) {
        // x^2 + b*x + d = 0
        const uint32_t d = p[0];
        const uint32_t b = p[1];
        if (b == 0 || d == 0) {
            return false;
        }
        const uint32_t c = GF32Mul(d, GF32Inv(GF32Sqr(b)));
        uint32_t y0 = 0, y1 = 0;
        if (!GF32SolveQuadratic(c, y0, y1)) {
            return false;
        }
        const uint32_t r0 = GF32Mul(b, y0);
        const uint32_t r1 = GF32Mul(b, y1);
        if (r0 == 0 || r1 == 0 || r0 == r1) {
            return false;
        }
        roots.push_back(r0);
        roots.push_back(r1);
        return true;
    }

    const size_t deg = p.size() - 1;
    // Deterministic Cantor-Zassenhaus trace split over GF(2^32)
    for (uint32_t attempt = 0; attempt < 64; ++attempt) {
        uint32_t seed = (attempt + 1U) * 0x9e3779b9U ^ p[0] ^ static_cast<uint32_t>(deg);
        seed ^= seed >> 16;
        seed *= 0x85ebca6bU;
        seed ^= seed >> 13;
        const uint32_t r = (seed == 0) ? (attempt + 1U) : seed;

        Poly cur = {0U, r}; // r * x
        PolyModAssign(cur, p);
        Poly sum = cur;
        for (int i = 1; i < 32; ++i) {
            cur = PolySqrMod(cur, p);
            sum = PolyAdd(sum, cur);
        }

        if (sum.empty()) {
            continue;
        }
        Poly g = PolyGCD(p, sum);
        if (g.size() <= 1 || g.size() >= p.size()) {
            continue;
        }
        Poly q = PolyDivExact(p, g);
        return FactorMonicSquareFree(g, roots) && FactorMonicSquareFree(q, roots);
    }

    return false;
}

} // namespace

PinSketch32::PinSketch32(size_t capacity)
{
    Reset(capacity);
}

void PinSketch32::Reset(size_t capacity)
{
    if (capacity == 0 || capacity > MAX_ERLAY_SKETCH_CAPACITY) {
        m_syndromes.clear();
        return;
    }
    m_syndromes.assign(capacity, 0);
}

void PinSketch32::Add(uint32_t elem)
{
    if (elem == 0 || m_syndromes.empty()) {
        return;
    }
    const uint32_t sq = GF32Sqr(elem);
    uint32_t odd = elem;
    for (size_t i = 0; i < m_syndromes.size(); ++i) {
        m_syndromes[i] ^= odd;
        odd = GF32Mul(odd, sq);
    }
}

bool PinSketch32::Merge(const PinSketch32& other)
{
    if (!IsValid() || m_syndromes.size() != other.m_syndromes.size()) {
        return false;
    }
    for (size_t i = 0; i < m_syndromes.size(); ++i) {
        m_syndromes[i] ^= other.m_syndromes[i];
    }
    return true;
}

std::vector<unsigned char> PinSketch32::Serialize() const
{
    std::vector<unsigned char> out(m_syndromes.size() * 4);
    for (size_t i = 0; i < m_syndromes.size(); ++i) {
        WriteLE32(out.data() + i * 4, m_syndromes[i]);
    }
    return out;
}

bool PinSketch32::Deserialize(const unsigned char* data, size_t len)
{
    if (!data || len == 0 || (len % 4) != 0) {
        return false;
    }
    const size_t cap = len / 4;
    if (cap > MAX_ERLAY_SKETCH_CAPACITY) {
        return false;
    }
    m_syndromes.resize(cap);
    for (size_t i = 0; i < cap; ++i) {
        m_syndromes[i] = ReadLE32(data + i * 4);
    }
    return true;
}

bool PinSketch32::Decode(std::vector<uint32_t>& outElements) const
{
    outElements.clear();
    if (!IsValid()) {
        return false;
    }

    const size_t c = m_syndromes.size();
    bool allZero = true;
    for (uint32_t s : m_syndromes) {
        if (s != 0) {
            allZero = false;
            break;
        }
    }
    if (allZero) {
        return true;
    }

    // Reconstruct full 2c syndromes S_1..S_{2c} from odd syndromes via S_{2k} = S_k^2.
    std::vector<uint32_t> S(c * 2, 0);
    for (size_t k = 0; k < c; ++k) {
        S[k * 2] = m_syndromes[k];
    }
    for (size_t k = 0; k < c; ++k) {
        S[k * 2 + 1] = GF32Sqr(S[k]);
    }

    // Berlekamp-Massey over GF(2^32)
    Poly C(1, 1);
    Poly B(1, 1);
    size_t L = 0;
    size_t m = 1;
    uint32_t b = 1;
    for (size_t n = 0; n < S.size(); ++n) {
        uint32_t d = S[n];
        for (size_t i = 1; i <= L && i < C.size(); ++i) {
            d ^= GF32Mul(C[i], S[n - i]);
        }
        if (d == 0) {
            ++m;
        } else {
            Poly T = C;
            const uint32_t coef = GF32Mul(d, GF32Inv(b));
            if (C.size() < B.size() + m) {
                C.resize(B.size() + m, 0);
            }
            for (size_t i = 0; i < B.size(); ++i) {
                C[i + m] ^= GF32Mul(coef, B[i]);
            }
            if (2 * L <= n) {
                L = n + 1 - L;
                B = std::move(T);
                b = d;
                m = 1;
            } else {
                ++m;
            }
        }
    }

    PolyTrim(C);
    if (L == 0 || L > c || C.size() != L + 1) {
        return false;
    }

    // Reverse Lambda(x) -> monic P(x) = sum C[L - i] x^i whose roots are the missing elements.
    Poly P(L + 1, 0);
    for (size_t i = 0; i <= L; ++i) {
        P[i] = C[L - i];
    }
    if (P[0] == 0 || P[L] != 1U) {
        return false;
    }

    if (!HasOnlyDistinctGF32Roots(P)) {
        return false;
    }

    std::vector<uint32_t> roots;
    roots.reserve(L);
    if (!FactorMonicSquareFree(P, roots) || roots.size() != L) {
        return false;
    }

    std::sort(roots.begin(), roots.end());
    if (roots.front() == 0 || std::adjacent_find(roots.begin(), roots.end()) != roots.end()) {
        return false;
    }

    // Mandatory soundness check: re-encoded sketch must match syndromes identically.
    PinSketch32 check(c);
    for (uint32_t e : roots) {
        check.Add(e);
    }
    if (check.Syndromes() != m_syndromes) {
        return false;
    }

    outElements = std::move(roots);
    return true;
}

} // namespace erlay
