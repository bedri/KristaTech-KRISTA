// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2015 The Bitcoin Core developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifdef HAVE_CONFIG_H
#include "config/kristatech-config.h"
#endif

#include "netaddress.h"
#include "crypto/sha3.h"
#include "hash.h"
#include "util/asmap.h"
#include "utilstrencodings.h"
#include "tinyformat.h"

#include <algorithm>
#include <cctype>
#include <cstring>
#include <tuple>

static const unsigned char pchIPv4[12] = { 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xff, 0xff };
static const unsigned char pchOnionCat[] = {0xFD,0x87,0xD8,0x7E,0xEB,0x43};

void CNetAddr::Init()
{
    m_net = NET_IPV6;
    m_addr.assign(ADDR_IPV6_SIZE, 0);
    scopeId = 0;
}

void CNetAddr::SetIP(const CNetAddr& ipIn)
{
    m_net = ipIn.m_net;
    m_addr = ipIn.m_addr;
}

void CNetAddr::SetLegacyIPv6(const unsigned char* ipv6)
{
    scopeId = 0;
    if (memcmp(ipv6, pchIPv4, sizeof(pchIPv4)) == 0) {
        m_net = NET_IPV4;
        m_addr.assign(ipv6 + 12, ipv6 + 16);
    } else if (memcmp(ipv6, pchOnionCat, sizeof(pchOnionCat)) == 0) {
        m_net = NET_TOR;
        m_addr.assign(ipv6 + 6, ipv6 + 16);
    } else {
        m_net = NET_IPV6;
        m_addr.assign(ipv6, ipv6 + 16);
    }
}

void CNetAddr::SetRaw(Network network, const uint8_t *ip_in)
{
    scopeId = 0;
    switch(network)
    {
        case NET_IPV4:
            m_net = NET_IPV4;
            m_addr.assign(ip_in, ip_in + ADDR_IPV4_SIZE);
            break;
        case NET_IPV6:
            m_net = NET_IPV6;
            m_addr.assign(ip_in, ip_in + ADDR_IPV6_SIZE);
            break;
        case NET_TOR:
            m_net = NET_TOR;
            m_addr.assign(ip_in, ip_in + ADDR_TORV3_SIZE);
            break;
        case NET_I2P:
            m_net = NET_I2P;
            m_addr.assign(ip_in, ip_in + ADDR_I2P_SIZE);
            break;
        case NET_CJDNS:
            m_net = NET_CJDNS;
            m_addr.assign(ip_in, ip_in + ADDR_CJDNS_SIZE);
            break;
        default:
            assert(!"invalid network");
    }
}

bool CNetAddr::SetSpecial(const std::string &strName)
{
    std::string lower = strName;
    std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return std::tolower(c); });

    if (lower.size() > 6 && lower.substr(lower.size() - 6, 6) == ".onion") {
        const std::string body = lower.substr(0, lower.size() - 6);
        if (body.size() == 16) {
            bool invalid = false;
            std::vector<unsigned char> vchAddr = DecodeBase32(body.c_str(), &invalid);
            if (invalid || vchAddr.size() != ADDR_TORV2_SIZE)
                return false;
            m_net = NET_TOR;
            m_addr = std::move(vchAddr);
            scopeId = 0;
            return true;
        }
        if (body.size() == 56) {
            bool invalid = false;
            std::vector<unsigned char> vchAddr = DecodeBase32(body.c_str(), &invalid);
            if (invalid || vchAddr.size() != ADDR_TORV3_SIZE + 3 || vchAddr[34] != 0x03)
                return false;
            unsigned char checksum[SHA3_256::OUTPUT_SIZE];
            static const unsigned char prefix[15] = {
                '.', 'o', 'n', 'i', 'o', 'n', ' ', 'c', 'h', 'e', 'c', 'k', 's', 'u', 'm'
            };
            const unsigned char version = 0x03;
            SHA3_256()
                .Write(prefix, sizeof(prefix))
                .Write(vchAddr.data(), ADDR_TORV3_SIZE)
                .Write(&version, 1)
                .Finalize(checksum);
            if (checksum[0] != vchAddr[32] || checksum[1] != vchAddr[33])
                return false;
            m_net = NET_TOR;
            m_addr.assign(vchAddr.begin(), vchAddr.begin() + ADDR_TORV3_SIZE);
            scopeId = 0;
            return true;
        }
        return false;
    }

    if (lower.size() > 8 && lower.substr(lower.size() - 8, 8) == ".b32.i2p") {
        const std::string body = lower.substr(0, lower.size() - 8);
        if (body.size() != 52)
            return false;
        bool invalid = false;
        std::vector<unsigned char> vchAddr = DecodeBase32((body + "====").c_str(), &invalid);
        if (invalid || vchAddr.size() != ADDR_I2P_SIZE)
            return false;
        m_net = NET_I2P;
        m_addr = std::move(vchAddr);
        scopeId = 0;
        return true;
    }

    return false;
}

void CNetAddr::GetAddrV1Bytes(unsigned char ip16[16]) const
{
    memset(ip16, 0, 16);
    if (IsIPv4()) {
        memcpy(ip16, pchIPv4, sizeof(pchIPv4));
        memcpy(ip16 + 12, m_addr.data(), ADDR_IPV4_SIZE);
    } else if (IsIPv6()) {
        memcpy(ip16, m_addr.data(), ADDR_IPV6_SIZE);
    } else if (IsTorV2()) {
        memcpy(ip16, pchOnionCat, sizeof(pchOnionCat));
        memcpy(ip16 + 6, m_addr.data(), ADDR_TORV2_SIZE);
    }
}

uint8_t CNetAddr::GetBIP155NetworkId() const
{
    switch (m_net) {
    case NET_IPV4:
        return BIP155_NET_IPV4;
    case NET_IPV6:
        return BIP155_NET_IPV6;
    case NET_TOR:
        return (m_addr.size() == ADDR_TORV3_SIZE) ? BIP155_NET_TORV3 : BIP155_NET_TORV2;
    case NET_I2P:
        return BIP155_NET_I2P;
    case NET_CJDNS:
        return BIP155_NET_CJDNS;
    default:
        return BIP155_NET_IPV6;
    }
}

bool CNetAddr::SetBIP155Address(uint8_t net_id, const std::vector<uint8_t>& addr_bytes)
{
    scopeId = 0;
    switch (net_id) {
    case BIP155_NET_IPV4:
        if (addr_bytes.size() != ADDR_IPV4_SIZE) return false;
        m_net = NET_IPV4;
        m_addr = addr_bytes;
        return true;
    case BIP155_NET_IPV6:
        if (addr_bytes.size() != ADDR_IPV6_SIZE) return false;
        // BIP-155 specifies IPv4-mapped IPv6 and OnionCat inside IPv6 are invalid
        if (memcmp(addr_bytes.data(), pchIPv4, sizeof(pchIPv4)) == 0 ||
            memcmp(addr_bytes.data(), pchOnionCat, sizeof(pchOnionCat)) == 0) {
            Init();
            return true;
        }
        m_net = NET_IPV6;
        m_addr = addr_bytes;
        return true;
    case BIP155_NET_TORV2:
        if (addr_bytes.size() != ADDR_TORV2_SIZE) return false;
        m_net = NET_TOR;
        m_addr = addr_bytes;
        return true;
    case BIP155_NET_TORV3:
        if (addr_bytes.size() != ADDR_TORV3_SIZE) return false;
        m_net = NET_TOR;
        m_addr = addr_bytes;
        return true;
    case BIP155_NET_I2P:
        if (addr_bytes.size() != ADDR_I2P_SIZE) return false;
        m_net = NET_I2P;
        m_addr = addr_bytes;
        return true;
    case BIP155_NET_CJDNS:
        if (addr_bytes.size() != ADDR_CJDNS_SIZE) return false;
        if (addr_bytes[0] != 0xFC) {
            Init();
            return true;
        }
        m_net = NET_CJDNS;
        m_addr = addr_bytes;
        return true;
    default:
        // Unknown BIP-155 network IDs must be ignored without dropping the peer
        Init();
        return true;
    }
}

CNetAddr::CNetAddr()
{
    Init();
}

CNetAddr::CNetAddr(const struct in_addr& ipv4Addr)
{
    SetRaw(NET_IPV4, (const uint8_t*)&ipv4Addr);
}

CNetAddr::CNetAddr(const struct in6_addr& ipv6Addr, const uint32_t scope)
{
    SetLegacyIPv6((const uint8_t*)&ipv6Addr);
    scopeId = scope;
}

unsigned int CNetAddr::GetByte(int n) const
{
    if (n < 0 || n >= 16) {
        return 0;
    }
    if (IsIPv4()) {
        if (n < 4) return m_addr[3 - n];
        if (n == 4 || n == 5) return 0xff;
        return 0;
    }
    if ((IsIPv6() || IsCJDNS()) && m_addr.size() == ADDR_IPV6_SIZE) {
        return m_addr[15 - n];
    }
    if (IsTorV2()) {
        if (n < 10) return m_addr[9 - n];
        return pchOnionCat[15 - n];
    }
    return 0;
}

bool CNetAddr::IsIPv4() const
{
    return (m_net == NET_IPV4 && m_addr.size() == ADDR_IPV4_SIZE);
}

bool CNetAddr::IsIPv6() const
{
    return (m_net == NET_IPV6 && m_addr.size() == ADDR_IPV6_SIZE);
}

bool CNetAddr::IsRFC1918() const
{
    return IsIPv4() && (
        GetByte(3) == 10 ||
        (GetByte(3) == 192 && GetByte(2) == 168) ||
        (GetByte(3) == 172 && (GetByte(2) >= 16 && GetByte(2) <= 31)));
}

bool CNetAddr::IsRFC2544() const
{
    return IsIPv4() && GetByte(3) == 198 && (GetByte(2) == 18 || GetByte(2) == 19);
}

bool CNetAddr::IsRFC3927() const
{
    return IsIPv4() && (GetByte(3) == 169 && GetByte(2) == 254);
}

bool CNetAddr::IsRFC6598() const
{
    return IsIPv4() && GetByte(3) == 100 && GetByte(2) >= 64 && GetByte(2) <= 127;
}

bool CNetAddr::IsRFC5737() const
{
    return IsIPv4() && ((GetByte(3) == 192 && GetByte(2) == 0 && GetByte(1) == 2) ||
        (GetByte(3) == 198 && GetByte(2) == 51 && GetByte(1) == 100) ||
        (GetByte(3) == 203 && GetByte(2) == 0 && GetByte(1) == 113));
}

bool CNetAddr::IsRFC3849() const
{
    return IsIPv6() && GetByte(15) == 0x20 && GetByte(14) == 0x01 && GetByte(13) == 0x0D && GetByte(12) == 0xB8;
}

bool CNetAddr::IsRFC3964() const
{
    return IsIPv6() && (GetByte(15) == 0x20 && GetByte(14) == 0x02);
}

bool CNetAddr::IsRFC6052() const
{
    static const unsigned char pchRFC6052[] = {0,0x64,0xFF,0x9B,0,0,0,0,0,0,0,0};
    return IsIPv6() && (memcmp(m_addr.data(), pchRFC6052, sizeof(pchRFC6052)) == 0);
}

bool CNetAddr::IsRFC4380() const
{
    return IsIPv6() && (GetByte(15) == 0x20 && GetByte(14) == 0x01 && GetByte(13) == 0 && GetByte(12) == 0);
}

bool CNetAddr::IsRFC4862() const
{
    static const unsigned char pchRFC4862[] = {0xFE,0x80,0,0,0,0,0,0};
    return IsIPv6() && (memcmp(m_addr.data(), pchRFC4862, sizeof(pchRFC4862)) == 0);
}

bool CNetAddr::IsRFC4193() const
{
    return IsIPv6() && ((GetByte(15) & 0xFE) == 0xFC);
}

bool CNetAddr::IsRFC6145() const
{
    static const unsigned char pchRFC6145[] = {0,0,0,0,0,0,0,0,0xFF,0xFF,0,0};
    return IsIPv6() && (memcmp(m_addr.data(), pchRFC6145, sizeof(pchRFC6145)) == 0);
}

bool CNetAddr::IsRFC4843() const
{
    return IsIPv6() && (GetByte(15) == 0x20 && GetByte(14) == 0x01 && GetByte(13) == 0x00 && (GetByte(12) & 0xF0) == 0x10);
}

bool CNetAddr::IsTor() const
{
    return (m_net == NET_TOR && (m_addr.size() == ADDR_TORV2_SIZE || m_addr.size() == ADDR_TORV3_SIZE));
}

bool CNetAddr::IsTorV2() const
{
    return (m_net == NET_TOR && m_addr.size() == ADDR_TORV2_SIZE);
}

bool CNetAddr::IsTorV3() const
{
    return (m_net == NET_TOR && m_addr.size() == ADDR_TORV3_SIZE);
}

bool CNetAddr::IsI2P() const
{
    return (m_net == NET_I2P && m_addr.size() == ADDR_I2P_SIZE);
}

bool CNetAddr::IsCJDNS() const
{
    return (m_net == NET_CJDNS && m_addr.size() == ADDR_CJDNS_SIZE && !m_addr.empty() && m_addr[0] == 0xFC);
}

bool CNetAddr::IsAddrV1Compatible() const
{
    return IsIPv4() || IsIPv6() || IsTorV2();
}

bool CNetAddr::IsLocal() const
{
    // IPv4 loopback
    if (IsIPv4() && (GetByte(3) == 127 || GetByte(3) == 0))
        return true;

    // IPv6 loopback (::1/128)
    static const unsigned char pchLocal[16] = {0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,1};
    if (IsIPv6() && memcmp(m_addr.data(), pchLocal, 16) == 0)
        return true;

    return false;
}

bool CNetAddr::IsMulticast() const
{
    return (IsIPv4() && (GetByte(3) & 0xF0) == 0xE0)
        || (IsIPv6() && GetByte(15) == 0xFF);
}

bool CNetAddr::IsValid() const
{
    if (IsIPv4()) {
        // INADDR_NONE
        uint32_t ipNone = INADDR_NONE;
        if (memcmp(m_addr.data(), &ipNone, 4) == 0)
            return false;

        // 0
        ipNone = 0;
        if (memcmp(m_addr.data(), &ipNone, 4) == 0)
            return false;

        return true;
    }

    if (IsIPv6()) {
        // Cleanup 3-byte shifted legacy v4 addresses
        if (memcmp(m_addr.data(), pchIPv4 + 3, sizeof(pchIPv4) - 3) == 0)
            return false;

        // unspecified IPv6 address (::/128)
        unsigned char ipNone6[16] = {};
        if (memcmp(m_addr.data(), ipNone6, 16) == 0)
            return false;

        // documentation IPv6 address
        if (IsRFC3849())
            return false;

        return true;
    }

    if (IsTor()) {
        return true;
    }

    if (IsI2P()) {
        return true;
    }

    if (IsCJDNS()) {
        return true;
    }

    return false;
}

bool CNetAddr::IsRoutable() const
{
    return IsValid() && !(IsRFC1918() || IsRFC2544() || IsRFC3927() || IsRFC4862() || IsRFC6598() || IsRFC5737() || (IsRFC4193() && !IsTor() && !IsCJDNS()) || IsRFC4843() || IsLocal());
}

enum Network CNetAddr::GetNetwork() const
{
    if (!IsRoutable())
        return NET_UNROUTABLE;

    return m_net;
}

std::string CNetAddr::ToStringIP() const
{
    if (IsTorV2()) {
        return EncodeBase32(m_addr.data(), ADDR_TORV2_SIZE) + ".onion";
    }
    if (IsTorV3()) {
        static const unsigned char prefix[15] = {
            '.', 'o', 'n', 'i', 'o', 'n', ' ', 'c', 'h', 'e', 'c', 'k', 's', 'u', 'm'
        };
        const unsigned char version = 0x03;
        unsigned char checksum[SHA3_256::OUTPUT_SIZE];
        SHA3_256()
            .Write(prefix, sizeof(prefix))
            .Write(m_addr.data(), ADDR_TORV3_SIZE)
            .Write(&version, 1)
            .Finalize(checksum);
        unsigned char payload[ADDR_TORV3_SIZE + 3];
        memcpy(payload, m_addr.data(), ADDR_TORV3_SIZE);
        payload[32] = checksum[0];
        payload[33] = checksum[1];
        payload[34] = version;
        return EncodeBase32(payload, sizeof(payload), false) + ".onion";
    }
    if (IsI2P()) {
        return EncodeBase32(m_addr.data(), ADDR_I2P_SIZE, false) + ".b32.i2p";
    }
    CService serv(*this, 0);
    struct sockaddr_storage sockaddr;
    socklen_t socklen = sizeof(sockaddr);
    if (serv.GetSockAddr((struct sockaddr*)&sockaddr, &socklen)) {
        char name[1025] = "";
        if (!getnameinfo((const struct sockaddr*)&sockaddr, socklen, name, sizeof(name), NULL, 0, NI_NUMERICHOST))
            return std::string(name);
    }
    if (IsIPv4()) {
        return strprintf("%u.%u.%u.%u", GetByte(3), GetByte(2), GetByte(1), GetByte(0));
    }
    return strprintf("%x:%x:%x:%x:%x:%x:%x:%x",
                     GetByte(15) << 8 | GetByte(14), GetByte(13) << 8 | GetByte(12),
                     GetByte(11) << 8 | GetByte(10), GetByte(9) << 8 | GetByte(8),
                     GetByte(7) << 8 | GetByte(6), GetByte(5) << 8 | GetByte(4),
                     GetByte(3) << 8 | GetByte(2), GetByte(1) << 8 | GetByte(0));
}

std::string CNetAddr::ToString() const
{
    return ToStringIP();
}

bool operator==(const CNetAddr& a, const CNetAddr& b)
{
    return (a.m_net == b.m_net && a.m_addr == b.m_addr);
}

bool operator!=(const CNetAddr& a, const CNetAddr& b)
{
    return !(a == b);
}

bool operator<(const CNetAddr& a, const CNetAddr& b)
{
    return std::tie(a.m_net, a.m_addr) < std::tie(b.m_net, b.m_addr);
}

bool CNetAddr::GetInAddr(struct in_addr* pipv4Addr) const
{
    if (!IsIPv4())
        return false;
    memcpy(pipv4Addr, m_addr.data(), ADDR_IPV4_SIZE);
    return true;
}

bool CNetAddr::GetIn6Addr(struct in6_addr* pipv6Addr) const
{
    if ((!IsIPv6() && !IsCJDNS()) || m_addr.size() != ADDR_IPV6_SIZE)
        return false;
    memcpy(pipv6Addr, m_addr.data(), ADDR_IPV6_SIZE);
    return true;
}

uint32_t CNetAddr::GetMappedAS(const std::vector<bool>& asmap) const
{
    if (asmap.empty() || !IsValid() || IsLocal() || !IsRoutable() || (!IsIPv4() && !IsIPv6())) {
        return 0;
    }

    std::vector<bool> ip_bits(128, false);
    if (IsIPv4() || IsRFC6145() || IsRFC6052() || IsRFC3964() || IsRFC4380()) {
        // Use canonical IPv4-mapped IPv6 prefix ::ffff:a.b.c.d (bits 80..95 = 1)
        for (size_t i = 80; i < 96; ++i) {
            ip_bits[i] = true;
        }
        unsigned char ipv4[4];
        if (IsIPv4()) {
            memcpy(ipv4, m_addr.data(), 4);
        } else if (IsRFC3964()) {
            memcpy(ipv4, m_addr.data() + 2, 4);
        } else if (IsRFC4380()) {
            for (size_t i = 0; i < 4; ++i) {
                ipv4[i] = m_addr[12 + i] ^ 0xFF;
            }
        } else {
            memcpy(ipv4, m_addr.data() + 12, 4);
        }
        for (size_t i = 0; i < 4; ++i) {
            for (size_t b = 0; b < 8; ++b) {
                ip_bits[96 + i * 8 + b] = ((ipv4[i] >> (7 - b)) & 1) != 0;
            }
        }
    } else {
        for (size_t i = 0; i < 16; ++i) {
            for (size_t b = 0; b < 8; ++b) {
                ip_bits[i * 8 + b] = ((m_addr[i] >> (7 - b)) & 1) != 0;
            }
        }
    }

    return Interpret(asmap, ip_bits);
}

// get canonical identifier of an address' group
// no two connections will be attempted to addresses with the same group
std::vector<unsigned char> CNetAddr::GetGroup() const
{
    return GetGroup(std::vector<bool>{});
}

std::vector<unsigned char> CNetAddr::GetGroup(const std::vector<bool>& asmap) const
{
    std::vector<unsigned char> vchRet;
    uint32_t mapped_as = GetMappedAS(asmap);
    if (mapped_as != 0) {
        // Use a shared NET_IPV6 prefix byte so IPv4 & IPv6 space within the same ASN
        // collide into the same group for eclipse defense.
        vchRet.push_back(NET_IPV6);
        vchRet.push_back(static_cast<unsigned char>((mapped_as >> 24) & 0xFF));
        vchRet.push_back(static_cast<unsigned char>((mapped_as >> 16) & 0xFF));
        vchRet.push_back(static_cast<unsigned char>((mapped_as >> 8) & 0xFF));
        vchRet.push_back(static_cast<unsigned char>(mapped_as & 0xFF));
        return vchRet;
    }

    int nClass = NET_IPV6;
    int nStartByte = 0;
    int nBits = 16;

    // all local addresses belong to the same group
    if (IsLocal())
    {
        nClass = 255;
        nBits = 0;
    }

    // all unroutable addresses belong to the same group
    if (!IsRoutable())
    {
        nClass = NET_UNROUTABLE;
        nBits = 0;
    }
    // for IPv4 addresses, '1' + the 16 higher-order bits of the IP
    // includes mapped IPv4, SIIT translated IPv4, and the well-known prefix
    else if (IsIPv4() || IsRFC6145() || IsRFC6052())
    {
        nClass = NET_IPV4;
        nStartByte = 12;
    }
    // for 6to4 tunnelled addresses, use the encapsulated IPv4 address
    else if (IsRFC3964())
    {
        nClass = NET_IPV4;
        nStartByte = 2;
    }
    // for Teredo-tunnelled IPv6 addresses, use the encapsulated IPv4 address
    else if (IsRFC4380())
    {
        vchRet.push_back(NET_IPV4);
        vchRet.push_back(GetByte(3) ^ 0xFF);
        vchRet.push_back(GetByte(2) ^ 0xFF);
        return vchRet;
    }
    else if (IsTorV2())
    {
        nClass = NET_TOR;
        nStartByte = 6;
        nBits = 4;
    }
    else if (IsTorV3())
    {
        vchRet.push_back(NET_TOR);
        vchRet.push_back(m_addr[0] | 0x0F);
        return vchRet;
    }
    else if (IsI2P())
    {
        vchRet.push_back(NET_I2P);
        vchRet.push_back(m_addr[0] | 0x0F);
        return vchRet;
    }
    else if (IsCJDNS())
    {
        vchRet.push_back(NET_CJDNS);
        vchRet.push_back(m_addr[0]);
        vchRet.push_back(m_addr[1]);
        return vchRet;
    }
    // for he.net, use /36 groups
    else if (GetByte(15) == 0x20 && GetByte(14) == 0x01 && GetByte(13) == 0x04 && GetByte(12) == 0x70)
        nBits = 36;
    // for the rest of the IPv6 network, use /32 groups
    else
        nBits = 32;

    vchRet.push_back(nClass);
    while (nBits >= 8)
    {
        vchRet.push_back(GetByte(15 - nStartByte));
        nStartByte++;
        nBits -= 8;
    }
    if (nBits > 0)
        vchRet.push_back(GetByte(15 - nStartByte) | ((1 << (8 - nBits)) - 1));

    return vchRet;
}

uint64_t CNetAddr::GetHash() const
{
    CHashWriter hasher(SER_GETHASH, 0);
    hasher << static_cast<uint8_t>(m_net);
    hasher << m_addr;
    uint256 hash = hasher.GetHash();
    uint64_t nRet;
    memcpy(&nRet, &hash, sizeof(nRet));
    return nRet;
}

// private extensions to enum Network, only returned by GetExtNetwork,
// and only used in GetReachabilityFrom
static const int NET_UNKNOWN = NET_MAX + 0;
static const int NET_TEREDO  = NET_MAX + 1;
int static GetExtNetwork(const CNetAddr *addr)
{
    if (addr == NULL)
        return NET_UNKNOWN;
    if (addr->IsRFC4380())
        return NET_TEREDO;
    return addr->GetNetwork();
}

/** Calculates a metric for how reachable (*this) is from a given partner */
int CNetAddr::GetReachabilityFrom(const CNetAddr *paddrPartner) const
{
    enum Reachability {
        REACH_UNREACHABLE,
        REACH_DEFAULT,
        REACH_TEREDO,
        REACH_IPV6_WEAK,
        REACH_IPV4,
        REACH_IPV6_STRONG,
        REACH_PRIVATE
    };

    if (!IsRoutable())
        return REACH_UNREACHABLE;

    int ourNet = GetExtNetwork(this);
    int theirNet = GetExtNetwork(paddrPartner);
    bool fTunnel = IsRFC3964() || IsRFC6052() || IsRFC6145();

    switch(theirNet) {
    case NET_IPV4:
        switch(ourNet) {
        default:       return REACH_DEFAULT;
        case NET_IPV4: return REACH_IPV4;
        }
    case NET_IPV6:
        switch(ourNet) {
        default:         return REACH_DEFAULT;
        case NET_TEREDO: return REACH_TEREDO;
        case NET_IPV4:   return REACH_IPV4;
        case NET_IPV6:   return fTunnel ? REACH_IPV6_WEAK : REACH_IPV6_STRONG; // only prefer giving our IPv6 address if it's not tunnelled
        }
    case NET_TOR:
        switch(ourNet) {
        default:         return REACH_DEFAULT;
        case NET_IPV4:   return REACH_IPV4; // Tor users can connect to IPv4 as well
        case NET_TOR:    return REACH_PRIVATE;
        }
    case NET_I2P:
        switch(ourNet) {
        default:         return REACH_DEFAULT;
        case NET_I2P:    return REACH_PRIVATE;
        }
    case NET_CJDNS:
        switch(ourNet) {
        default:         return REACH_DEFAULT;
        case NET_CJDNS:  return REACH_PRIVATE;
        }
    case NET_TEREDO:
        switch(ourNet) {
        default:          return REACH_DEFAULT;
        case NET_TEREDO:  return REACH_TEREDO;
        case NET_IPV6:    return REACH_IPV6_WEAK;
        case NET_IPV4:    return REACH_IPV4;
        }
    case NET_UNKNOWN:
    case NET_UNROUTABLE:
    default:
        switch(ourNet) {
        default:          return REACH_DEFAULT;
        case NET_TEREDO:  return REACH_TEREDO;
        case NET_IPV6:    return REACH_IPV6_WEAK;
        case NET_IPV4:    return REACH_IPV4;
        case NET_TOR:     return REACH_PRIVATE; // either from Tor, or don't care about our address
        case NET_I2P:     return REACH_PRIVATE;
        case NET_CJDNS:   return REACH_PRIVATE;
        }
    }
}

void CService::Init()
{
    port = 0;
}

CService::CService()
{
    Init();
}

CService::CService(const CNetAddr& cip, unsigned short portIn) : CNetAddr(cip), port(portIn)
{
}

CService::CService(const struct in_addr& ipv4Addr, unsigned short portIn) : CNetAddr(ipv4Addr), port(portIn)
{
}

CService::CService(const struct in6_addr& ipv6Addr, unsigned short portIn) : CNetAddr(ipv6Addr), port(portIn)
{
}

CService::CService(const struct sockaddr_in& addr) : CNetAddr(addr.sin_addr), port(ntohs(addr.sin_port))
{
    assert(addr.sin_family == AF_INET);
}

CService::CService(const struct sockaddr_in6 &addr) : CNetAddr(addr.sin6_addr, addr.sin6_scope_id), port(ntohs(addr.sin6_port))
{
   assert(addr.sin6_family == AF_INET6);
}

bool CService::SetSockAddr(const struct sockaddr *paddr)
{
    switch (paddr->sa_family) {
    case AF_INET:
        *this = CService(*(const struct sockaddr_in*)paddr);
        return true;
    case AF_INET6:
        *this = CService(*(const struct sockaddr_in6*)paddr);
        return true;
    default:
        return false;
    }
}

unsigned short CService::GetPort() const
{
    return port;
}

bool operator==(const CService& a, const CService& b)
{
    return (CNetAddr)a == (CNetAddr)b && a.port == b.port;
}

bool operator!=(const CService& a, const CService& b)
{
    return (CNetAddr)a != (CNetAddr)b || a.port != b.port;
}

bool operator<(const CService& a, const CService& b)
{
    return (CNetAddr)a < (CNetAddr)b || ((CNetAddr)a == (CNetAddr)b && a.port < b.port);
}

bool CService::GetSockAddr(struct sockaddr* paddr, socklen_t *addrlen) const
{
    if (IsIPv4()) {
        if (*addrlen < (socklen_t)sizeof(struct sockaddr_in))
            return false;
        *addrlen = sizeof(struct sockaddr_in);
        struct sockaddr_in *paddrin = (struct sockaddr_in*)paddr;
        memset(paddrin, 0, *addrlen);
        if (!GetInAddr(&paddrin->sin_addr))
            return false;
        paddrin->sin_family = AF_INET;
        paddrin->sin_port = htons(port);
        return true;
    }
    if (IsIPv6() || IsCJDNS()) {
        if (*addrlen < (socklen_t)sizeof(struct sockaddr_in6))
            return false;
        *addrlen = sizeof(struct sockaddr_in6);
        struct sockaddr_in6 *paddrin6 = (struct sockaddr_in6*)paddr;
        memset(paddrin6, 0, *addrlen);
        if (!GetIn6Addr(&paddrin6->sin6_addr))
            return false;
        paddrin6->sin6_scope_id = scopeId;
        paddrin6->sin6_family = AF_INET6;
        paddrin6->sin6_port = htons(port);
        return true;
    }
    return false;
}

std::vector<unsigned char> CService::GetKey() const
{
    if (IsAddrV1Compatible()) {
        std::vector<unsigned char> vKey(18);
        GetAddrV1Bytes(vKey.data());
        vKey[16] = port / 0x100;
        vKey[17] = port & 0x0FF;
        return vKey;
    }
    std::vector<unsigned char> vKey;
    vKey.reserve(1 + m_addr.size() + 2);
    vKey.push_back(static_cast<unsigned char>(m_net));
    vKey.insert(vKey.end(), m_addr.begin(), m_addr.end());
    vKey.push_back(port / 0x100);
    vKey.push_back(port & 0x0FF);
    return vKey;
}

std::string CService::ToStringPort() const
{
    return strprintf("%u", port);
}

std::string CService::ToStringIPPort() const
{
    if (IsIPv4() || IsTor() || IsI2P()) {
        return ToStringIP() + ":" + ToStringPort();
    } else {
        return "[" + ToStringIP() + "]:" + ToStringPort();
    }
}

std::string CService::ToString() const
{
    return ToStringIPPort();
}

void CService::SetPort(unsigned short portIn)
{
    port = portIn;
}

CSubNet::CSubNet():
    valid(false)
{
    memset(netmask, 0, sizeof(netmask));
}

CSubNet::CSubNet(const CNetAddr &addr, int32_t mask)
{
    memset(netmask, 255, sizeof(netmask));
    if (!addr.IsIPv4() && !addr.IsIPv6()) {
        valid = false;
        memset(netmask, 0, sizeof(netmask));
        return;
    }

    valid = true;
    network = addr;

    // IPv4 addresses use netmask[12..15], keeping [0..11] = 0xff for backward compat
    const int astartofs = network.IsIPv4() ? 12 : 0;
    int32_t n = mask;
    if (n >= 0 && n <= (128 - astartofs * 8)) {
        n += astartofs * 8;
        for (; n < 128; ++n)
            netmask[n >> 3] &= ~(1 << (7 - (n & 7)));
    } else {
        valid = false;
    }

    for (size_t x = 0; x < network.m_addr.size(); ++x)
        network.m_addr[x] &= netmask[astartofs + x];
}

CSubNet::CSubNet(const CNetAddr &addr, const CNetAddr &mask)
{
    memset(netmask, 255, sizeof(netmask));
    if (!((addr.IsIPv4() && mask.IsIPv4()) || (addr.IsIPv6() && mask.IsIPv6()))) {
        valid = false;
        memset(netmask, 0, sizeof(netmask));
        return;
    }

    valid = true;
    network = addr;

    const int astartofs = network.IsIPv4() ? 12 : 0;
    for (size_t x = 0; x < mask.m_addr.size(); ++x) {
        netmask[astartofs + x] = mask.m_addr[x];
        network.m_addr[x] &= netmask[astartofs + x];
    }
}

CSubNet::CSubNet(const CNetAddr &addr):
    valid(addr.IsValid())
{
    memset(netmask, 255, sizeof(netmask));
    network = addr;
}

bool CSubNet::Match(const CNetAddr &addr) const
{
    if (!valid || !addr.IsValid())
        return false;

    // Special case: ::/0 matches all valid IPv4 and IPv6 addresses
    if (network.IsIPv6() && addr.IsIPv4()) {
        for (int x = 0; x < 16; ++x) {
            if (netmask[x] != 0) return false;
        }
        return true;
    }

    if (network.m_net != addr.m_net || network.m_addr.size() != addr.m_addr.size())
        return false;

    if (network.IsIPv4()) {
        for (size_t x = 0; x < ADDR_IPV4_SIZE; ++x)
            if ((addr.m_addr[x] & netmask[12 + x]) != network.m_addr[x])
                return false;
        return true;
    }

    if (network.IsIPv6()) {
        for (size_t x = 0; x < ADDR_IPV6_SIZE; ++x)
            if ((addr.m_addr[x] & netmask[x]) != network.m_addr[x])
                return false;
        return true;
    }

    return addr.m_addr == network.m_addr;
}

static inline int NetmaskBits(uint8_t x)
{
    switch(x) {
    case 0x00: return 0; break;
    case 0x80: return 1; break;
    case 0xc0: return 2; break;
    case 0xe0: return 3; break;
    case 0xf0: return 4; break;
    case 0xf8: return 5; break;
    case 0xfc: return 6; break;
    case 0xfe: return 7; break;
    case 0xff: return 8; break;
    default: return -1; break;
    }
}

std::string CSubNet::ToString() const
{
    if (!network.IsIPv4() && !network.IsIPv6()) {
        return network.ToString();
    }

    /* Parse binary 1{n}0{N-n} to see if mask can be represented as /n */
    int cidr = 0;
    bool valid_cidr = true;
    int n = network.IsIPv4() ? 12 : 0;
    for (; n < 16 && netmask[n] == 0xff; ++n)
        cidr += 8;
    if (n < 16) {
        int bits = NetmaskBits(netmask[n]);
        if (bits < 0)
            valid_cidr = false;
        else
            cidr += bits;
        ++n;
    }
    for (; n < 16 && valid_cidr; ++n)
        if (netmask[n] != 0x00)
            valid_cidr = false;

    /* Format output */
    std::string strNetmask;
    if (valid_cidr) {
        strNetmask = strprintf("%u", cidr);
    } else {
        if (network.IsIPv4())
            strNetmask = strprintf("%u.%u.%u.%u", netmask[12], netmask[13], netmask[14], netmask[15]);
        else
            strNetmask = strprintf("%x:%x:%x:%x:%x:%x:%x:%x",
                             netmask[0] << 8 | netmask[1], netmask[2] << 8 | netmask[3],
                             netmask[4] << 8 | netmask[5], netmask[6] << 8 | netmask[7],
                             netmask[8] << 8 | netmask[9], netmask[10] << 8 | netmask[11],
                             netmask[12] << 8 | netmask[13], netmask[14] << 8 | netmask[15]);
    }

    return network.ToString() + "/" + strNetmask;
}

bool CSubNet::IsValid() const
{
    return valid;
}

bool operator==(const CSubNet& a, const CSubNet& b)
{
    return a.valid == b.valid && a.network == b.network && !memcmp(a.netmask, b.netmask, 16);
}

bool operator!=(const CSubNet& a, const CSubNet& b)
{
    return !(a==b);
}

bool operator<(const CSubNet& a, const CSubNet& b)
{
    return (a.network < b.network || (a.network == b.network && memcmp(a.netmask, b.netmask, 16) < 0));
}
