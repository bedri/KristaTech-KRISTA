// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "test/fuzz/fuzz.h"
#include "test/fuzz/FuzzedDataProvider.h"

#include "httpserver.h"
#include "netbase.h"

#include <univalue.h>

#include <string>
#include <vector>

FUZZ_TARGET(univalue_and_http)
{
    // Exact non-NUL-terminated slice triggers any out-of-bounds lexer reads cleanly under ASan/bounds checks
    std::vector<char> exactJson(buffer.begin(), buffer.end());
    UniValue v;
    if (v.read(exactJson.data(), exactJson.size())) {
        (void)v.write();
    }

    FuzzedDataProvider fdp(buffer.data(), buffer.size());
    while (fdp.remaining_bytes() > 0) {
        const std::string subJson = fdp.ConsumeRandomLengthString(128);
        UniValue vSub;
        if (vSub.read(subJson.data(), subJson.size())) {
            (void)vSub.write(2);
        }

        const std::string host = fdp.ConsumeRandomLengthString(300);
        (void)IsAllowedHTTPRequestHost(host);
        (void)IsAllowedRPCOriginHost(host);
    }
}
