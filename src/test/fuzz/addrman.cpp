// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "test/fuzz/FuzzedDataProvider.h"
#include "test/fuzz/fuzz.h"

#include "addrdb.h"
#include "addrman.h"
#include "clientversion.h"
#include "netaddress.h"
#include "protocol.h"
#include "streams.h"

#include <exception>
#include <vector>

FUZZ_TARGET(addrman)
{
    // 1. CAddrMan deserialization path
    try {
        CDataStream ds(reinterpret_cast<const char*>(buffer.data()),
                       reinterpret_cast<const char*>(buffer.data() + buffer.size()),
                       SER_DISK, CLIENT_VERSION);
        CAddrMan am;
        ds >> am;
        (void)am.size();
        (void)am.GetAddr();
        (void)am.Select();
    } catch (const std::exception&) {
    }

    // 2. banmap_t / anchor vector (ADDRv2) stream deserialization paths
    try {
        CDataStream ds(reinterpret_cast<const char*>(buffer.data()),
                       reinterpret_cast<const char*>(buffer.data() + buffer.size()),
                       SER_DISK, CLIENT_VERSION);
        banmap_t banmap;
        ds >> banmap;
    } catch (const std::exception&) {
    }
    try {
        CDataStream ds(reinterpret_cast<const char*>(buffer.data()),
                       reinterpret_cast<const char*>(buffer.data() + buffer.size()),
                       SER_DISK, CLIENT_VERSION | ADDRV2_FORMAT);
        std::vector<CAddress> anchors;
        ds >> anchors;
    } catch (const std::exception&) {
    }

    // 3. Programmatic Add / Good / Attempt / Select operations across IPv4 and overlay nets
    FuzzedDataProvider fdp(buffer.data(), buffer.size());
    CAddrMan am;
    for (int i = 0; i < 16 && fdp.remaining_bytes() >= 8; ++i) {
        const int netKind = fdp.ConsumeIntegralInRange<int>(0, 3);
        CNetAddr net;
        if (netKind == 1 && fdp.remaining_bytes() >= 34) {
            const std::vector<uint8_t> torBytes = fdp.ConsumeBytes<uint8_t>(32);
            net.SetRaw(NET_TOR, torBytes.data());
        } else if (netKind == 2 && fdp.remaining_bytes() >= 34) {
            const std::vector<uint8_t> i2pBytes = fdp.ConsumeBytes<uint8_t>(32);
            net.SetRaw(NET_I2P, i2pBytes.data());
        } else if (netKind == 3 && fdp.remaining_bytes() >= 18) {
            std::vector<uint8_t> cjdnsBytes = fdp.ConsumeBytes<uint8_t>(16);
            cjdnsBytes[0] = 0xFC;
            net.SetRaw(NET_CJDNS, cjdnsBytes.data());
        } else {
            const std::vector<uint8_t> ipBytes = fdp.ConsumeBytes<uint8_t>(4);
            net.SetRaw(NET_IPV4, ipBytes.data());
        }
        const uint16_t port = fdp.ConsumeIntegral<uint16_t>();
        CService svc(net, port);
        CAddress addr(svc, NODE_NETWORK);
        addr.nTime = fdp.ConsumeIntegral<unsigned int>();
        if (fdp.ConsumeBool()) {
            am.Add(addr, net);
        } else {
            am.Good(svc);
        }
        am.Attempt(svc, fdp.ConsumeBool());
    }
    am.ResolveCollisions();
    (void)am.SelectTriedCollision();
    (void)am.Select(fdp.ConsumeBool());
    try {
        CDataStream ssRoundtrip(SER_DISK, CLIENT_VERSION);
        ssRoundtrip << am;
        CAddrMan am2;
        ssRoundtrip >> am2;
    } catch (const std::exception&) {
    }
}
