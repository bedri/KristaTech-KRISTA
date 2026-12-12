// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "test/fuzz/fuzz.h"

#include "adam.h"
#include "blockencodings.h"
#include "chainparams.h"
#include "evo/sharedmnoffer.h"
#include "llmq_messages.h"
#include "net.h"
#include "netaddress.h"
#include "protocol.h"
#include "streams.h"
#include "version.h"

#include <algorithm>
#include <exception>

FUZZ_TARGET(p2p_messages)
{
    CDataStream ds(reinterpret_cast<const char*>(buffer.data()),
                   reinterpret_cast<const char*>(buffer.data() + buffer.size()),
                   SER_NETWORK, PROTOCOL_VERSION);

    // 1. V1 NetMessage framing + header checksum path
    try {
        CNetMessage msg(Params().MessageStart(), SER_NETWORK, PROTOCOL_VERSION);
        const char* p = reinterpret_cast<const char*>(buffer.data());
        unsigned int rem = static_cast<unsigned int>(buffer.size());
        if (rem > 0) {
            int consumed = msg.readHeader(p, rem);
            if (consumed > 0 && static_cast<unsigned int>(consumed) <= rem) {
                p += consumed;
                rem -= static_cast<unsigned int>(consumed);
                if (msg.hdr.IsValid(Params().MessageStart()) && rem > 0) {
                    msg.readData(p, std::min<unsigned int>(rem, MAX_PROTOCOL_MESSAGE_LENGTH));
                }
            }
        }
    } catch (const std::exception&) {
    }

    // 2. Typed P2P payload deserialization
    auto tryDeserialize = [&](auto&& obj) {
        try {
            CDataStream s(ds);
            s >> obj;
        } catch (const std::exception&) {
        }
    };

    tryDeserialize(CMessageHeader(Params().MessageStart()));
    tryDeserialize(CAddress());
    tryDeserialize(CInv());
    tryDeserialize(CBlockLocator());
    tryDeserialize(CBlockHeaderAndShortTxIDs());
    tryDeserialize(BlockTransactionsRequest());
    tryDeserialize(BlockTransactions());
    tryDeserialize(CAdamSolutionMsg());
    tryDeserialize(sharedmn::CSharedMNOffer());
    tryDeserialize(CBlockProposeMsg());
    tryDeserialize(CQuorumSigShareMsg());
    tryDeserialize(CPoSCoordSignRequestMsg());
    tryDeserialize(CPoSCoordSignResponseMsg());

    // 3. BIP-155 ADDRv2 address list deserialization and special address parsing
    try {
        CDataStream ssAddrV2(reinterpret_cast<const char*>(buffer.data()),
                             reinterpret_cast<const char*>(buffer.data() + buffer.size()),
                             SER_NETWORK, PROTOCOL_VERSION | ADDRV2_FORMAT);
        std::vector<CAddress> vAddrV2;
        ssAddrV2 >> vAddrV2;
    } catch (const std::exception&) {
    }
    try {
        CNetAddr special;
        (void)special.SetSpecial(std::string(reinterpret_cast<const char*>(buffer.data()),
                                             std::min<size_t>(buffer.size(), 128)));
    } catch (const std::exception&) {
    }
}
