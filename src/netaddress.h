// Copyright (c) 2009-2015 The Bitcoin Core developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_NETADDRESS_H
#define BITCOIN_NETADDRESS_H

#if defined(HAVE_CONFIG_H)
#include "config/kristatech-config.h"
#endif

#include "compat.h"
#include "serialize.h"

#include <stdint.h>
#include <string>
#include <vector>

/** Serialization version bit enabling BIP-155 ADDRv2 encoding. */
static const int ADDRV2_FORMAT = 0x20000000;

enum Network {
    NET_UNROUTABLE = 0,
    NET_IPV4,
    NET_IPV6,
    NET_TOR,
    NET_I2P,
    NET_CJDNS,

    NET_MAX,
};

enum BIP155Network : uint8_t {
    BIP155_NET_IPV4 = 1,
    BIP155_NET_IPV6 = 2,
    BIP155_NET_TORV2 = 3,
    BIP155_NET_TORV3 = 4,
    BIP155_NET_I2P = 5,
    BIP155_NET_CJDNS = 6,
};

static constexpr size_t ADDR_IPV4_SIZE = 4;
static constexpr size_t ADDR_IPV6_SIZE = 16;
static constexpr size_t ADDR_TORV2_SIZE = 10;
static constexpr size_t ADDR_TORV3_SIZE = 32;
static constexpr size_t ADDR_I2P_SIZE = 32;
static constexpr size_t ADDR_CJDNS_SIZE = 16;
static constexpr size_t ADDRV2_MAX_ADDR_SIZE = 512;

/** Network address (IPv4, IPv6, Tor v2/v3, I2P, or CJDNS) */
class CNetAddr
{
protected:
    Network m_net{NET_IPV6};
    std::vector<uint8_t> m_addr; // in network byte order
    uint32_t scopeId{0};         // for scoped/link-local ipv6 addresses

    void GetAddrV1Bytes(unsigned char ip16[16]) const;
    uint8_t GetBIP155NetworkId() const;
    bool SetBIP155Address(uint8_t net_id, const std::vector<uint8_t>& addr_bytes);

public:
    CNetAddr();
    CNetAddr(const struct in_addr& ipv4Addr);
    void Init();
    void SetIP(const CNetAddr& ip);

    /** Set address from a legacy 16-byte v1 IPv6/IPv4-mapped/OnionCat representation. */
    void SetLegacyIPv6(const unsigned char* ipv6);

    /**
         * Set raw address bytes for NET_IPV4 (4 B), NET_IPV6 (16 B),
         * NET_TOR (32 B Tor v3), NET_I2P (32 B), or NET_CJDNS (16 B).
         */
    void SetRaw(Network network, const uint8_t* data);

    bool SetSpecial(const std::string& strName); // for Tor v2/v3 and I2P addresses
    bool IsIPv4() const;                         // IPv4 address (4 bytes)
    bool IsIPv6() const;                         // IPv6 address (16 bytes, not Tor/I2P/CJDNS)
    bool IsRFC1918() const;                      // IPv4 private networks (10.0.0.0/8, 192.168.0.0/16, 172.16.0.0/12)
    bool IsRFC2544() const;                      // IPv4 inter-network communcations (192.18.0.0/15)
    bool IsRFC6598() const;                      // IPv4 ISP-level NAT (100.64.0.0/10)
    bool IsRFC5737() const;                      // IPv4 documentation addresses (192.0.2.0/24, 198.51.100.0/24, 203.0.113.0/24)
    bool IsRFC3849() const;                      // IPv6 documentation address (2001:0DB8::/32)
    bool IsRFC3927() const;                      // IPv4 autoconfig (169.254.0.0/16)
    bool IsRFC3964() const;                      // IPv6 6to4 tunnelling (2002::/16)
    bool IsRFC4193() const;                      // IPv6 unique local (FC00::/7)
    bool IsRFC4380() const;                      // IPv6 Teredo tunnelling (2001::/32)
    bool IsRFC4843() const;                      // IPv6 ORCHID (2001:10::/28)
    bool IsRFC4862() const;                      // IPv6 autoconfig (FE80::/64)
    bool IsRFC6052() const;                      // IPv6 well-known prefix (64:FF9B::/96)
    bool IsRFC6145() const;                      // IPv6 IPv4-translated address (::FFFF:0:0:0/96)
    bool IsTor() const;
    bool IsTorV2() const;
    bool IsTorV3() const;
    bool IsI2P() const;
    bool IsCJDNS() const;
    bool IsAddrV1Compatible() const;
    bool IsLocal() const;
    bool IsRoutable() const;
    bool IsValid() const;
    bool IsMulticast() const;
    enum Network GetNetwork() const;
    std::string ToString() const;
    std::string ToStringIP() const;
    unsigned int GetByte(int n) const;
    uint64_t GetHash() const;
    bool GetInAddr(struct in_addr* pipv4Addr) const;
    std::vector<unsigned char> GetGroup() const;
    std::vector<unsigned char> GetGroup(const std::vector<bool>& asmap) const;
    uint32_t GetMappedAS(const std::vector<bool>& asmap) const;
    int GetReachabilityFrom(const CNetAddr* paddrPartner = NULL) const;

    CNetAddr(const struct in6_addr& pipv6Addr, const uint32_t scope = 0);
    bool GetIn6Addr(struct in6_addr* pipv6Addr) const;

    friend bool operator==(const CNetAddr& a, const CNetAddr& b);
    friend bool operator!=(const CNetAddr& a, const CNetAddr& b);
    friend bool operator<(const CNetAddr& a, const CNetAddr& b);

    template <typename Stream>
    void Serialize(Stream& s) const
    {
        if (s.GetVersion() & ADDRV2_FORMAT) {
            const uint8_t net_id = GetBIP155NetworkId();
            s << net_id;
            WriteCompactSize(s, m_addr.size());
            if (!m_addr.empty()) {
                s.write(reinterpret_cast<const char*>(m_addr.data()), m_addr.size());
            }
        } else {
            unsigned char ip16[16];
            GetAddrV1Bytes(ip16);
            s.write(reinterpret_cast<const char*>(ip16), sizeof(ip16));
        }
    }

    template <typename Stream>
    void Unserialize(Stream& s)
    {
        if (s.GetVersion() & ADDRV2_FORMAT) {
            uint8_t net_id = 0;
            s >> net_id;
            const uint64_t addr_len = ReadCompactSize(s);
            if (addr_len > ADDRV2_MAX_ADDR_SIZE) {
                throw std::ios_base::failure("Address too long: " + std::to_string(addr_len) + " > " + std::to_string(ADDRV2_MAX_ADDR_SIZE));
            }
            std::vector<uint8_t> addr_bytes(addr_len);
            if (addr_len > 0) {
                s.read(reinterpret_cast<char*>(addr_bytes.data()), addr_len);
            }
            if (!SetBIP155Address(net_id, addr_bytes)) {
                throw std::ios_base::failure("Invalid BIP155 address length for network id " + std::to_string(net_id));
            }
        } else {
            unsigned char ip16[16];
            s.read(reinterpret_cast<char*>(ip16), sizeof(ip16));
            SetLegacyIPv6(ip16);
        }
    }

    friend class CSubNet;
};

class CSubNet
{
protected:
    /// Network (base) address
    CNetAddr network;
    /// Netmask, in network byte order
    uint8_t netmask[16];
    /// Is this value valid? (only used to signal parse errors)
    bool valid;

public:
    CSubNet();
    CSubNet(const CNetAddr& addr, int32_t mask);
    CSubNet(const CNetAddr& addr, const CNetAddr& mask);

    //constructor for single ip subnet (<ipv4>/32 or <ipv6>/128)
    explicit CSubNet(const CNetAddr& addr);

    bool Match(const CNetAddr& addr) const;

    std::string ToString() const;
    bool IsValid() const;

    friend bool operator==(const CSubNet& a, const CSubNet& b);
    friend bool operator!=(const CSubNet& a, const CSubNet& b);
    friend bool operator<(const CSubNet& a, const CSubNet& b);

    ADD_SERIALIZE_METHODS;

    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action)
    {
        READWRITE(network);
        READWRITE(FLATDATA(netmask));
        READWRITE(FLATDATA(valid));
    }
};

/** A combination of a network address (CNetAddr) and a (TCP) port */
class CService : public CNetAddr
{
protected:
    unsigned short port; // host order

public:
    CService();
    CService(const CNetAddr& ip, unsigned short port);
    CService(const struct in_addr& ipv4Addr, unsigned short port);
    CService(const struct sockaddr_in& addr);
    void Init();
    void SetPort(unsigned short portIn);
    unsigned short GetPort() const;
    bool GetSockAddr(struct sockaddr* paddr, socklen_t* addrlen) const;
    bool SetSockAddr(const struct sockaddr* paddr);
    friend bool operator==(const CService& a, const CService& b);
    friend bool operator!=(const CService& a, const CService& b);
    friend bool operator<(const CService& a, const CService& b);
    std::vector<unsigned char> GetKey() const;
    std::string ToString() const;
    std::string ToStringPort() const;
    std::string ToStringIPPort() const;

    CService(const struct in6_addr& ipv6Addr, unsigned short port);
    CService(const struct sockaddr_in6& addr);

    ADD_SERIALIZE_METHODS;

    template <typename Stream, typename Operation>
    inline void SerializationOp(Stream& s, Operation ser_action)
    {
        READWRITE(*(CNetAddr*)this);
        unsigned short portN = htons(port);
        READWRITE(FLATDATA(portN));
        if (ser_action.ForRead())
            port = ntohs(portN);
    }
};

#endif // BITCOIN_NETADDRESS_H
