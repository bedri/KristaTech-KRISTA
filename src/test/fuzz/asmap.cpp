// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "test/fuzz/FuzzedDataProvider.h"
#include "test/fuzz/fuzz.h"

#include "netaddress.h"
#include "util/asmap.h"

#include <cstdint>
#include <vector>

FUZZ_TARGET(asmap)
{
    FuzzedDataProvider fdp(buffer.data(), buffer.size());
    if (fdp.remaining_bytes() < 16) {
        return;
    }

    const std::vector<uint8_t> rawIp = fdp.ConsumeBytes<uint8_t>(16);
    const Network netType = fdp.ConsumeBool() ? NET_IPV6 : NET_IPV4;

    CNetAddr addr;
    if (netType == NET_IPV4) {
        addr.SetRaw(NET_IPV4, rawIp.data() + 12);
    } else {
        addr.SetRaw(NET_IPV6, rawIp.data());
    }

    const std::vector<uint8_t> mapBytes = fdp.ConsumeRemainingBytes<uint8_t>();
    std::vector<bool> asmap;
    asmap.reserve(mapBytes.size() * 8);
    for (uint8_t byte : mapBytes) {
        for (int b = 0; b < 8; ++b) {
            asmap.push_back(((byte >> b) & 1U) != 0);
        }
    }

    std::vector<bool> ipBits(128, false);
    for (size_t i = 0; i < 16; ++i) {
        for (int b = 0; b < 8; ++b) {
            ipBits[i * 8 + b] = ((rawIp[i] >> (7 - b)) & 1U) != 0;
        }
    }

    const bool sane = SanityCheckASMap(asmap, 128);
    (void)Interpret(asmap, ipBits);
    if (sane) {
        (void)addr.GetMappedAS(asmap);
        (void)addr.GetGroup(asmap);
    } else {
        (void)addr.GetGroup();
    }
}
