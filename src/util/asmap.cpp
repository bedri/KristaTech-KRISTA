// Copyright (c) 2019-2022 The Bitcoin Core developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "util/asmap.h"

#include "crypto/common.h"
#include "logging.h"

#include <cassert>
#include <cstdio>
#include <utility>
#include <vector>

namespace {

constexpr uint32_t INVALID = 0xFFFFFFFFU;
constexpr size_t MAX_ASMAP_FILE_SIZE = 16 * 1024 * 1024;

uint32_t DecodeBits(std::vector<bool>::const_iterator& bitpos,
                    const std::vector<bool>::const_iterator& endpos,
                    uint8_t minval,
                    const std::vector<uint8_t>& bit_sizes)
{
    uint32_t val = minval;
    bool bit;
    for (std::vector<uint8_t>::const_iterator bit_sizes_it = bit_sizes.begin();
         bit_sizes_it != bit_sizes.end(); ++bit_sizes_it) {
        if (bit_sizes_it + 1 != bit_sizes.end()) {
            if (bitpos == endpos) break;
            bit = *bitpos;
            ++bitpos;
        } else {
            bit = 0;
        }
        if (bit) {
            val += (1U << *bit_sizes_it);
        } else {
            for (int b = 0; b < *bit_sizes_it; ++b) {
                if (bitpos == endpos) return INVALID; // Reached EOF in mantissa
                bit = *bitpos;
                ++bitpos;
                val += static_cast<uint32_t>(bit) << (*bit_sizes_it - 1 - b);
            }
            return val;
        }
    }
    return INVALID; // Reached EOF in exponent
}

enum class Instruction : uint32_t {
    RETURN = 0,
    JUMP = 1,
    MATCH = 2,
    DEFAULT = 3,
    ILL = 4,
};

const std::vector<uint8_t> TYPE_BIT_SIZES{0, 0, 1};
Instruction DecodeType(std::vector<bool>::const_iterator& bitpos, const std::vector<bool>::const_iterator& endpos)
{
    uint32_t res = DecodeBits(bitpos, endpos, 0, TYPE_BIT_SIZES);
    if (res > 3) return Instruction::ILL;
    return Instruction(res);
}

const std::vector<uint8_t> ASN_BIT_SIZES{15, 16, 17, 18, 19, 20, 21, 22, 23, 24};
uint32_t DecodeASN(std::vector<bool>::const_iterator& bitpos, const std::vector<bool>::const_iterator& endpos)
{
    return DecodeBits(bitpos, endpos, 1, ASN_BIT_SIZES);
}

const std::vector<uint8_t> MATCH_BIT_SIZES{1, 2, 3, 4, 5, 6, 7, 8};
uint32_t DecodeMatch(std::vector<bool>::const_iterator& bitpos, const std::vector<bool>::const_iterator& endpos)
{
    return DecodeBits(bitpos, endpos, 2, MATCH_BIT_SIZES);
}

const std::vector<uint8_t> JUMP_BIT_SIZES{5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, 28, 29, 30};
uint32_t DecodeJump(std::vector<bool>::const_iterator& bitpos, const std::vector<bool>::const_iterator& endpos)
{
    return DecodeBits(bitpos, endpos, 17, JUMP_BIT_SIZES);
}

} // namespace

uint32_t Interpret(const std::vector<bool>& asmap, const std::vector<bool>& ip)
{
    std::vector<bool>::const_iterator pos = asmap.begin();
    const std::vector<bool>::const_iterator endpos = asmap.end();
    uint8_t bits = static_cast<uint8_t>(ip.size());
    uint32_t default_asn = 0;
    uint32_t jump, match, matchlen;
    Instruction opcode;

    while (pos != endpos) {
        opcode = DecodeType(pos, endpos);
        if (opcode == Instruction::RETURN) {
            uint32_t asn = DecodeASN(pos, endpos);
            if (asn == INVALID) break;
            return asn;
        } else if (opcode == Instruction::JUMP) {
            jump = DecodeJump(pos, endpos);
            if (jump == INVALID) break;
            if (bits == 0) break;
            if (static_cast<int64_t>(jump) >= endpos - pos) break;
            if (ip[ip.size() - bits]) {
                pos += jump;
            }
            --bits;
        } else if (opcode == Instruction::MATCH) {
            match = DecodeMatch(pos, endpos);
            if (match == INVALID) break;
            matchlen = CountBits(match) - 1;
            if (bits < matchlen) break;
            for (uint32_t bit = 0; bit < matchlen; ++bit) {
                if (ip[ip.size() - bits] != (((match >> (matchlen - 1 - bit)) & 1) != 0)) {
                    return default_asn;
                }
                --bits;
            }
        } else if (opcode == Instruction::DEFAULT) {
            default_asn = DecodeASN(pos, endpos);
            if (default_asn == INVALID) break;
        } else {
            break;
        }
    }
    return 0;
}

bool SanityCheckASMap(const std::vector<bool>& asmap, int bits)
{
    if (asmap.empty() || bits < 0 || bits > 255) {
        return false;
    }
    const std::vector<bool>::const_iterator begin = asmap.begin(), endpos = asmap.end();
    std::vector<bool>::const_iterator pos = begin;
    std::vector<std::pair<uint32_t, int>> jumps;
    jumps.reserve(bits);
    Instruction prevopcode = Instruction::JUMP;
    bool had_incomplete_match = false;

    while (pos != endpos) {
        uint32_t offset = static_cast<uint32_t>(pos - begin);
        if (!jumps.empty() && offset >= jumps.back().first) return false; // Past left-branch boundary
        Instruction opcode = DecodeType(pos, endpos);
        if (opcode == Instruction::RETURN) {
            if (prevopcode == Instruction::DEFAULT) return false; // Redundant default before return
            uint32_t asn = DecodeASN(pos, endpos);
            if (asn == INVALID) return false;
            if (jumps.empty()) {
                if (endpos - pos > 7) return false; // Excessive trailing bytes
                while (pos != endpos) {
                    if (*pos) return false; // Non-zero padding bits
                    ++pos;
                }
                return true;
            } else {
                offset = static_cast<uint32_t>(pos - begin);
                if (offset != jumps.back().first) return false; // Left branch did not terminate at jump target
                bits = jumps.back().second;
                jumps.pop_back();
                prevopcode = Instruction::JUMP;
            }
        } else if (opcode == Instruction::JUMP) {
            uint32_t jump = DecodeJump(pos, endpos);
            if (jump == INVALID) return false;
            if (bits == 0) return false;
            if (static_cast<int64_t>(jump) >= endpos - pos) return false;
            offset = static_cast<uint32_t>(pos - begin);
            if (!jumps.empty() && jump + offset >= jumps.back().first) return false; // Jump crosses outer branch
            --bits;
            jumps.emplace_back(jump + offset, bits);
            prevopcode = Instruction::JUMP;
        } else if (opcode == Instruction::MATCH) {
            uint32_t match = DecodeMatch(pos, endpos);
            if (match == INVALID) return false;
            int matchlen = CountBits(match) - 1;
            if (prevopcode != Instruction::MATCH) had_incomplete_match = false;
            if (matchlen < 8 && had_incomplete_match) return false; // Disallow unreachable partial match chain
            had_incomplete_match = (matchlen < 8);
            if (bits < matchlen) return false;
            bits -= matchlen;
            prevopcode = Instruction::MATCH;
        } else if (opcode == Instruction::DEFAULT) {
            if (prevopcode == Instruction::DEFAULT) return false;
            uint32_t asn = DecodeASN(pos, endpos);
            if (asn == INVALID) return false;
            prevopcode = Instruction::DEFAULT;
        } else {
            return false;
        }
    }
    return false; // Ended without completing root branch
}

std::vector<bool> DecodeAsmap(fs::path path)
{
    std::vector<bool> bits;
    FILE* filestr = fsbridge::fopen(path, "rb");
    if (filestr == nullptr) {
        LogPrintf("Failed to open asmap file from disk\n");
        return bits;
    }
    if (fseek(filestr, 0, SEEK_END) != 0) {
        fclose(filestr);
        return bits;
    }
    long raw_len = ftell(filestr);
    if (raw_len <= 0 || static_cast<size_t>(raw_len) > MAX_ASMAP_FILE_SIZE) {
        fclose(filestr);
        LogPrintf("Invalid size for asmap file %s\n", path.string());
        return bits;
    }
    if (fseek(filestr, 0, SEEK_SET) != 0) {
        fclose(filestr);
        return bits;
    }
    std::vector<unsigned char> buf(static_cast<size_t>(raw_len));
    size_t nread = fread(buf.data(), 1, buf.size(), filestr);
    fclose(filestr);
    if (nread != buf.size()) {
        LogPrintf("Failed to read complete asmap file %s\n", path.string());
        return bits;
    }
    bits.reserve(buf.size() * 8);
    for (unsigned char ch : buf) {
        for (int bit = 0; bit < 8; ++bit) {
            bits.push_back((ch >> bit) & 1);
        }
    }
    if (!SanityCheckASMap(bits, 128)) {
        LogPrintf("Sanity check of asmap file %s failed\n", path.string());
        return {};
    }
    return bits;
}
