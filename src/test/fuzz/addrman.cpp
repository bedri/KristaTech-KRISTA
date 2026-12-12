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

    // 2. banmap_t / anchor vector stream deserialization paths
    try {
        CDataStream ds(reinterpret_cast<const char*>(buffer.data()),
                       reinterpret_cast<const char*>(buffer.data() + buffer.size()),
                       SER_DISK, CLIENT_VERSION);
        banmap_t banmap;
        ds >> banmap;
    } catch (const std::exception&) {
    }

    // 3. Programmatic Add / Good / Attempt / Select operations
    FuzzedDataProvider fdp(buffer.data(), buffer.size());
    CAddrMan am;
    for (int i = 0; i < 16 && fdp.remaining_bytes() >= 8; ++i) {
        const std::vector<uint8_t> ipBytes = fdp.ConsumeBytes<uint8_t>(4);
        const uint16_t port = fdp.ConsumeIntegral<uint16_t>();
        CNetAddr net;
        net.SetRaw(NET_IPV4, ipBytes.data());
        CService svc(net, port);
        CAddress addr(svc, NODE_NETWORK);
        addr.nTime = fdp.ConsumeIntegral<int64_t>();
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
}
