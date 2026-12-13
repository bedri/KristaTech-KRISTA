// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "test/fuzz/fuzz.h"
#include "test/fuzz/FuzzedDataProvider.h"

#include "external_signer.h"
#include "netbase.h"
#include "rpc/server.h"

#include <univalue.h>

#include <exception>
#include <string>
#include <vector>

FUZZ_TARGET(external_signer_and_rpc)
{
    FuzzedDataProvider fdp(buffer.data(), buffer.size());

    // 1. ExternalSigner command argv parser
    {
        const std::string cmdStr = fdp.ConsumeRandomLengthString(256);
        std::vector<std::string> argvOut;
        std::string errOut;
        (void)ExternalSigner::ParseCommandArgv(cmdStr, argvOut, errOut);
    }

    // 2. SplitHostPort parsing
    {
        const std::string hp = fdp.ConsumeRandomLengthString(256);
        int portOut = 0;
        std::string hostOut;
        SplitHostPort(hp, portOut, hostOut);
    }

    // 3. JSONRPCRequest::parse over arbitrary UniValue inputs
    {
        const std::string jsonStr = fdp.ConsumeRemainingBytesAsString();
        UniValue val;
        if (val.read(jsonStr.data(), jsonStr.size()) && val.isObject()) {
            JSONRPCRequest req;
            try {
                req.parse(val);
            } catch (const UniValue&) {
            } catch (const std::exception&) {
            }
        }
    }
}
