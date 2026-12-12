// Copyright (c) 2018-2024 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_BLOCKFILTER_H
#define KRISTATECH_BLOCKFILTER_H

#include "coins.h"
#include "primitives/block.h"
#include "serialize.h"
#include "uint256.h"
#include "undo.h"

#include <cstdint>
#include <ios>
#include <set>
#include <string>
#include <unordered_set>
#include <vector>

static constexpr uint8_t BASIC_FILTER_P = 19;
static constexpr uint32_t BASIC_FILTER_M = 784931;
static constexpr uint8_t MAX_GOLOMB_RICE_P = 32;
static constexpr size_t MAX_CFILTER_SERIALIZED_SIZE = MAX_BLOCK_SERIALIZED_SIZE;

/** Supported BIP-157/158 compact block filter types. */
enum class BlockFilterType : uint8_t {
    BASIC = 0,
    INVALID = 255,
};

/** Returns the human-readable name of a filter type, or empty string if invalid. */
const std::string& BlockFilterTypeName(BlockFilterType filter_type);

/** Find a filter type by its human-readable name. */
bool BlockFilterTypeByName(const std::string& name, BlockFilterType& filter_type);

/** Get the set of all known valid filter types. */
const std::set<BlockFilterType>& AllBlockFilterTypes();

/** Get a comma-separated list of all known filter type names. */
const std::string& ListBlockFilterTypes();

/**
 * This implements a Golomb-coded set as defined in BIP 158. It is a
 * compact, probabilistic data structure for testing set membership.
 */
class GCSFilter
{
public:
    typedef std::vector<unsigned char> Element;

    struct ElementHasher {
        size_t operator()(const Element& vec) const noexcept;
    };

    typedef std::unordered_set<Element, ElementHasher> ElementSet;

    struct Params {
        uint64_t m_siphash_k0;
        uint64_t m_siphash_k1;
        uint8_t m_P;
        uint32_t m_M;

        Params(uint64_t siphash_k0 = 0, uint64_t siphash_k1 = 0, uint8_t P = 0, uint32_t M = 1)
            : m_siphash_k0(siphash_k0), m_siphash_k1(siphash_k1), m_P(P), m_M(M)
        {
        }
    };

private:
    Params m_params;
    uint32_t m_n{0};  //!< Number of elements in the filter
    uint64_t m_F{0};  //!< Range of element hashes, F = N * M
    std::vector<unsigned char> m_encoded;

    /** Hash a data element to an integer in the range [0, F). */
    uint64_t HashToRange(const Element& element) const;

    std::vector<uint64_t> BuildHashedSet(const ElementSet& elements) const;

    /** Helper method used to implement Match and MatchAny. */
    bool MatchInternal(const uint64_t* sorted_hashes, size_t size) const;

public:
    /** Constructs an empty filter. */
    explicit GCSFilter(const Params& params = Params());

    /** Reconstructs an already-created filter from an encoding. */
    GCSFilter(const Params& params, std::vector<unsigned char> encoded_filter, bool skip_decode_check = false);

    /** Builds a new filter from the params and set of elements. */
    GCSFilter(const Params& params, const ElementSet& elements);

    uint32_t GetN() const { return m_n; }
    const Params& GetParams() const { return m_params; }
    const std::vector<unsigned char>& GetEncoded() const { return m_encoded; }

    /**
     * Checks if the element may be in the set. False positives are possible
     * with probability 1/M.
     */
    bool Match(const Element& element) const;

    /**
     * Checks if any of the given elements may be in the set. False positives
     * are possible with probability 1/M per element checked. This is more
     * efficient than checking Match on multiple elements separately.
     */
    bool MatchAny(const ElementSet& elements) const;
};

/**
 * Complete BIP-158 block filter associating a block hash and filter type with a GCS filter.
 */
class BlockFilter
{
private:
    BlockFilterType m_filter_type{BlockFilterType::INVALID};
    uint256 m_block_hash;
    GCSFilter m_filter;

    bool BuildBasicFilter(const CBlock& block, const CBlockUndo& block_undo);

public:
    BlockFilter() = default;

    //! Reconstruct a BlockFilter from parts.
    BlockFilter(BlockFilterType filter_type, const uint256& block_hash,
                std::vector<unsigned char> filter, bool skip_decode_check = false);

    //! Construct a new BlockFilter of the specified type from a block and its undo data.
    BlockFilter(BlockFilterType filter_type, const CBlock& block, const CBlockUndo& block_undo);

    BlockFilterType GetFilterType() const { return m_filter_type; }
    const uint256& GetBlockHash() const { return m_block_hash; }
    const GCSFilter& GetFilter() const { return m_filter; }
    const std::vector<unsigned char>& GetEncodedFilter() const { return m_filter.GetEncoded(); }

    //! Compute the double-SHA256 hash of the encoded filter bytes.
    uint256 GetHash() const;

    //! Compute the BIP-157 filter header chaining onto prev_header:
    //! dSHA256(filter_hash || prev_header).
    uint256 ComputeHeader(const uint256& prev_header) const;

    template <typename Stream>
    void Serialize(Stream& s) const
    {
        s << static_cast<uint8_t>(m_filter_type)
          << m_block_hash
          << m_filter.GetEncoded();
    }

    template <typename Stream>
    void Unserialize(Stream& s)
    {
        uint8_t type_val{static_cast<uint8_t>(BlockFilterType::INVALID)};
        uint256 block_hash;
        s >> type_val >> block_hash;

        uint64_t encoded_size = ReadCompactSize(s);
        if (encoded_size > MAX_CFILTER_SERIALIZED_SIZE) {
            throw std::ios_base::failure("BlockFilter encoded size exceeds limit");
        }
        std::vector<unsigned char> encoded_filter(encoded_size);
        if (encoded_size > 0) {
            s.read(reinterpret_cast<char*>(encoded_filter.data()), encoded_size);
        }

        const BlockFilterType filter_type = static_cast<BlockFilterType>(type_val);
        if (filter_type != BlockFilterType::BASIC) {
            throw std::ios_base::failure("Unsupported block filter type");
        }

        *this = BlockFilter(filter_type, block_hash, std::move(encoded_filter), /*skip_decode_check=*/false);
    }
};

#endif // KRISTATECH_BLOCKFILTER_H
