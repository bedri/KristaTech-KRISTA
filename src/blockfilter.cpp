// Copyright (c) 2018-2024 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "blockfilter.h"

#include "hash.h"
#include "script/script.h"
#include "streams.h"

#include <algorithm>
#include <cassert>
#include <limits>
#include <map>
#include <stdexcept>

namespace {

const std::map<BlockFilterType, std::string> g_filter_types = {
    {BlockFilterType::BASIC, "basic"},
};

class BitStreamWriter
{
private:
    std::vector<unsigned char>& m_buf;
    uint8_t m_buffer{0};
    int m_offset{0}; //!< Number of valid bits currently stored in m_buffer (MSB-first)

public:
    explicit BitStreamWriter(std::vector<unsigned char>& buf) : m_buf(buf) {}
    ~BitStreamWriter() { Flush(); }

    void Write(uint64_t data, int nbits)
    {
        assert(nbits >= 0 && nbits <= 64);
        while (nbits > 0) {
            const int n = std::min(nbits, 8 - m_offset);
            const uint64_t mask = (n == 64) ? ~uint64_t{0} : ((uint64_t{1} << n) - 1);
            const uint64_t top = (data >> (nbits - n)) & mask;
            m_buffer |= static_cast<uint8_t>(top << (8 - m_offset - n));
            m_offset += n;
            nbits -= n;

            if (m_offset == 8) {
                m_buf.push_back(m_buffer);
                m_buffer = 0;
                m_offset = 0;
            }
        }
    }

    void Flush()
    {
        if (m_offset > 0) {
            m_buf.push_back(m_buffer);
            m_buffer = 0;
            m_offset = 0;
        }
    }
};

class BitStreamReader
{
private:
    const unsigned char* m_ptr;
    const unsigned char* m_end;
    uint8_t m_buffer{0};
    int m_offset{8}; //!< Bit offset in current byte [0..8]; 8 forces reading next byte

public:
    BitStreamReader(const unsigned char* data, size_t size)
        : m_ptr(data), m_end(data + size)
    {
    }

    uint64_t Read(int nbits)
    {
        assert(nbits >= 0 && nbits <= 64);
        uint64_t data = 0;
        while (nbits > 0) {
            if (m_offset == 8) {
                if (m_ptr == m_end) {
                    throw std::ios_base::failure("BitStreamReader: unexpected end of stream");
                }
                m_buffer = *m_ptr++;
                m_offset = 0;
            }
            const int n = std::min(nbits, 8 - m_offset);
            const uint8_t chunk = (m_buffer >> (8 - m_offset - n)) & ((1U << n) - 1);
            data = (data << n) | chunk;
            m_offset += n;
            nbits -= n;
        }
        return data;
    }

    bool Empty() const
    {
        return m_ptr == m_end && m_offset == 8;
    }

    size_t RemainingBits() const
    {
        return static_cast<size_t>(m_end - m_ptr) * 8 + static_cast<size_t>(8 - m_offset);
    }

    bool TrailingPaddingIsZero() const
    {
        if (m_ptr != m_end) return false;
        if (m_offset == 8) return true;
        const uint8_t mask = static_cast<uint8_t>((1U << (8 - m_offset)) - 1);
        return (m_buffer & mask) == 0;
    }
};

inline uint64_t FastRange64(uint64_t x, uint64_t n)
{
#ifdef __SIZEOF_INT128__
    return static_cast<uint64_t>((static_cast<unsigned __int128>(x) * static_cast<unsigned __int128>(n)) >> 64);
#else
    const uint64_t x_lo = static_cast<uint32_t>(x);
    const uint64_t x_hi = x >> 32;
    const uint64_t n_lo = static_cast<uint32_t>(n);
    const uint64_t n_hi = n >> 32;

    const uint64_t p0 = x_lo * n_lo;
    const uint64_t p1 = x_lo * n_hi;
    const uint64_t p2 = x_hi * n_lo;
    const uint64_t p3 = x_hi * n_hi;

    const uint64_t mid = (p0 >> 32) + static_cast<uint32_t>(p1) + static_cast<uint32_t>(p2);
    return p3 + (p1 >> 32) + (p2 >> 32) + (mid >> 32);
#endif
}

inline void GolombRiceEncode(BitStreamWriter& bitwriter, uint8_t P, uint64_t x)
{
    uint64_t q = x >> P;
    while (q > 0) {
        const int nbits = q <= 64 ? static_cast<int>(q) : 64;
        bitwriter.Write(~uint64_t{0}, nbits);
        q -= static_cast<uint64_t>(nbits);
    }
    bitwriter.Write(0, 1);
    if (P > 0) {
        bitwriter.Write(x, P);
    }
}

inline uint64_t GolombRiceDecode(BitStreamReader& bitreader, uint8_t P)
{
    uint64_t q = 0;
    while (bitreader.Read(1) == 1) {
        ++q;
        if (q > (std::numeric_limits<uint64_t>::max() >> P)) {
            throw std::ios_base::failure("GolombRiceDecode: quotient overflow");
        }
    }
    const uint64_t r = (P > 0) ? bitreader.Read(P) : 0;
    return (q << P) | r;
}

GCSFilter::Params MakeFilterParams(BlockFilterType filter_type, const uint256& block_hash)
{
    if (filter_type != BlockFilterType::BASIC) {
        throw std::invalid_argument("Unsupported block filter type");
    }
    return GCSFilter::Params(block_hash.GetUint64(0), block_hash.GetUint64(1),
                             BASIC_FILTER_P, BASIC_FILTER_M);
}

GCSFilter::ElementSet BasicFilterElements(const CBlock& block, const CBlockUndo& block_undo)
{
    GCSFilter::ElementSet elements;

    for (const CTransaction& tx : block.vtx) {
        for (const CTxOut& txout : tx.vout) {
            if (txout.scriptPubKey.empty() || txout.scriptPubKey[0] == OP_RETURN) {
                continue;
            }
            elements.emplace(txout.scriptPubKey.begin(), txout.scriptPubKey.end());
        }
    }

    for (const CTxUndo& tx_undo : block_undo.vtxundo) {
        for (const Coin& prevout : tx_undo.vprevout) {
            if (prevout.out.scriptPubKey.empty()) {
                continue;
            }
            elements.emplace(prevout.out.scriptPubKey.begin(), prevout.out.scriptPubKey.end());
        }
    }

    return elements;
}

} // namespace

const std::string& BlockFilterTypeName(BlockFilterType filter_type)
{
    static const std::string empty;
    auto it = g_filter_types.find(filter_type);
    return it != g_filter_types.end() ? it->second : empty;
}

bool BlockFilterTypeByName(const std::string& name, BlockFilterType& filter_type)
{
    for (const auto& entry : g_filter_types) {
        if (entry.second == name) {
            filter_type = entry.first;
            return true;
        }
    }
    return false;
}

const std::set<BlockFilterType>& AllBlockFilterTypes()
{
    static const std::set<BlockFilterType> types = [] {
        std::set<BlockFilterType> result;
        for (const auto& entry : g_filter_types) {
            result.insert(entry.first);
        }
        return result;
    }();
    return types;
}

const std::string& ListBlockFilterTypes()
{
    static const std::string types_list = [] {
        std::string result;
        for (const auto& entry : g_filter_types) {
            if (!result.empty()) result += ", ";
            result += entry.second;
        }
        return result;
    }();
    return types_list;
}

size_t GCSFilter::ElementHasher::operator()(const Element& vec) const noexcept
{
    // 64-bit FNV-1a hash used solely for in-memory deduplication buckets.
    uint64_t h = 14695981039346656037ULL;
    for (unsigned char b : vec) {
        h ^= b;
        h *= 1099511628211ULL;
    }
    return static_cast<size_t>(h);
}

GCSFilter::GCSFilter(const Params& params)
    : m_params(params), m_n(0), m_F(0)
{
    if (m_params.m_P > MAX_GOLOMB_RICE_P) {
        throw std::invalid_argument("GCSFilter P parameter out of range");
    }
    if (m_params.m_M == 0) {
        throw std::invalid_argument("GCSFilter M parameter cannot be zero");
    }
    m_encoded = {0}; // CompactSize(0)
}

GCSFilter::GCSFilter(const Params& params, std::vector<unsigned char> encoded_filter, bool skip_decode_check)
    : m_params(params), m_encoded(std::move(encoded_filter))
{
    if (m_params.m_P > MAX_GOLOMB_RICE_P) {
        throw std::ios_base::failure("GCSFilter P parameter out of range");
    }
    if (m_params.m_M == 0) {
        throw std::ios_base::failure("GCSFilter M parameter cannot be zero");
    }
    if (m_encoded.size() > MAX_CFILTER_SERIALIZED_SIZE) {
        throw std::ios_base::failure("GCSFilter encoded size exceeds limit");
    }

    CDataStream stream(reinterpret_cast<const char*>(m_encoded.data()),
                       reinterpret_cast<const char*>(m_encoded.data() + m_encoded.size()),
                       SER_NETWORK, PROTOCOL_VERSION);
    const uint64_t n = ReadCompactSize(stream);
    if (n > std::numeric_limits<uint32_t>::max()) {
        throw std::ios_base::failure("GCSFilter N exceeds uint32_t max");
    }
    if (n > std::numeric_limits<uint64_t>::max() / m_params.m_M) {
        throw std::ios_base::failure("GCSFilter F range overflow");
    }

    const size_t remaining_bytes = stream.size();
    const uint64_t min_bits = n * (static_cast<uint64_t>(m_params.m_P) + 1ULL);
    if (min_bits > static_cast<uint64_t>(remaining_bytes) * 8ULL) {
        throw std::ios_base::failure("GCSFilter N too large for encoded byte length");
    }

    m_n = static_cast<uint32_t>(n);
    m_F = n * static_cast<uint64_t>(m_params.m_M);

    if (!skip_decode_check) {
        const unsigned char* bitstream_ptr = m_encoded.data() + (m_encoded.size() - remaining_bytes);
        BitStreamReader bitreader(bitstream_ptr, remaining_bytes);
        uint64_t value = 0;
        for (uint32_t i = 0; i < m_n; ++i) {
            const uint64_t delta = GolombRiceDecode(bitreader, m_params.m_P);
            if (delta >= m_F - value) {
                throw std::ios_base::failure("GCSFilter element exceeds domain [0, F)");
            }
            value += delta;
        }
        if (bitreader.RemainingBits() >= 8) {
            throw std::ios_base::failure("GCSFilter has excess trailing bytes");
        }
        if (!bitreader.TrailingPaddingIsZero()) {
            throw std::ios_base::failure("GCSFilter has non-zero padding bits");
        }
    }
}

GCSFilter::GCSFilter(const Params& params, const ElementSet& elements)
    : m_params(params)
{
    if (m_params.m_P > MAX_GOLOMB_RICE_P) {
        throw std::invalid_argument("GCSFilter P parameter out of range");
    }
    if (m_params.m_M == 0) {
        throw std::invalid_argument("GCSFilter M parameter cannot be zero");
    }

    const size_t element_count = elements.size();
    if (element_count > std::numeric_limits<uint32_t>::max() ||
        element_count > std::numeric_limits<uint64_t>::max() / m_params.m_M) {
        throw std::overflow_error("GCSFilter element count overflows uint32_t or range F");
    }

    m_n = static_cast<uint32_t>(element_count);
    m_F = static_cast<uint64_t>(m_n) * static_cast<uint64_t>(m_params.m_M);

    CDataStream size_stream(SER_NETWORK, PROTOCOL_VERSION);
    WriteCompactSize(size_stream, m_n);
    m_encoded.reserve(size_stream.size());
    for (unsigned char b : size_stream) {
        m_encoded.push_back(b);
    }

    if (m_n == 0) {
        return;
    }

    const std::vector<uint64_t> hashed_set = BuildHashedSet(elements);
    BitStreamWriter bitwriter(m_encoded);
    uint64_t last_value = 0;
    for (uint64_t value : hashed_set) {
        const uint64_t delta = value - last_value;
        GolombRiceEncode(bitwriter, m_params.m_P, delta);
        last_value = value;
    }
    bitwriter.Flush();
}

uint64_t GCSFilter::HashToRange(const Element& element) const
{
    const uint64_t hash = CSipHasher(m_params.m_siphash_k0, m_params.m_siphash_k1)
                              .Write(element.data(), element.size())
                              .Finalize();
    return FastRange64(hash, m_F);
}

std::vector<uint64_t> GCSFilter::BuildHashedSet(const ElementSet& elements) const
{
    std::vector<uint64_t> hashed_elements;
    hashed_elements.reserve(elements.size());
    for (const Element& element : elements) {
        hashed_elements.push_back(HashToRange(element));
    }
    std::sort(hashed_elements.begin(), hashed_elements.end());
    return hashed_elements;
}

bool GCSFilter::MatchInternal(const uint64_t* sorted_hashes, size_t size) const
{
    if (size == 0 || m_n == 0) {
        return false;
    }

    const size_t n_header_len = GetSizeOfCompactSize(m_n);
    if (n_header_len > m_encoded.size()) {
        return false;
    }

    BitStreamReader bitreader(m_encoded.data() + n_header_len, m_encoded.size() - n_header_len);
    uint64_t value = 0;
    size_t hashes_index = 0;

    try {
        for (uint32_t i = 0; i < m_n; ++i) {
            const uint64_t delta = GolombRiceDecode(bitreader, m_params.m_P);
            if (delta >= m_F - value) {
                return false;
            }
            value += delta;

            while (true) {
                if (hashes_index == size) {
                    return false;
                }
                if (sorted_hashes[hashes_index] == value) {
                    return true;
                }
                if (sorted_hashes[hashes_index] > value) {
                    break;
                }
                ++hashes_index;
            }
        }
    } catch (const std::ios_base::failure&) {
        return false;
    }

    return false;
}

bool GCSFilter::Match(const Element& element) const
{
    const uint64_t query = HashToRange(element);
    return MatchInternal(&query, 1);
}

bool GCSFilter::MatchAny(const ElementSet& elements) const
{
    if (elements.empty() || m_n == 0) {
        return false;
    }
    const std::vector<uint64_t> queries = BuildHashedSet(elements);
    return MatchInternal(queries.data(), queries.size());
}

BlockFilter::BlockFilter(BlockFilterType filter_type, const uint256& block_hash,
                         std::vector<unsigned char> filter, bool skip_decode_check)
    : m_filter_type(filter_type),
      m_block_hash(block_hash),
      m_filter(MakeFilterParams(filter_type, block_hash), std::move(filter), skip_decode_check)
{
}

BlockFilter::BlockFilter(BlockFilterType filter_type, const CBlock& block, const CBlockUndo& block_undo)
    : m_filter_type(filter_type),
      m_block_hash(block.GetHash())
{
    if (!BuildBasicFilter(block, block_undo)) {
        throw std::invalid_argument("Unsupported block filter type");
    }
}

bool BlockFilter::BuildBasicFilter(const CBlock& block, const CBlockUndo& block_undo)
{
    if (m_filter_type != BlockFilterType::BASIC) {
        return false;
    }
    m_filter = GCSFilter(MakeFilterParams(m_filter_type, m_block_hash),
                         BasicFilterElements(block, block_undo));
    return true;
}

uint256 BlockFilter::GetHash() const
{
    const std::vector<unsigned char>& data = GetEncodedFilter();
    return Hash(data.begin(), data.end());
}

uint256 BlockFilter::ComputeHeader(const uint256& prev_header) const
{
    const uint256 filter_hash = GetHash();
    return Hash(filter_hash.begin(), filter_hash.end(), prev_header.begin(), prev_header.end());
}
