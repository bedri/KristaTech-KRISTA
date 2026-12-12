// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "test/fuzz/fuzz.h"

#include "crypto/bls.h"
#include "evo/deterministicmns.h"
#include "hash.h"
#include "streams.h"
#include "version.h"

#include <exception>

FUZZ_TARGET(dip3_protx)
{
    auto tryDeser = [&](auto&& obj) {
        try {
            CDataStream ds(reinterpret_cast<const char*>(buffer.data()),
                           reinterpret_cast<const char*>(buffer.data() + buffer.size()),
                           SER_NETWORK, PROTOCOL_VERSION);
            ds >> obj;
            (void)obj.GetSignHash();
            (void)obj.ToString();
        } catch (const std::exception&) {
        }
    };

    tryDeser(dip3::CProRegTx());
    tryDeser(dip3::CProUpServTx());
    tryDeser(dip3::CProUpRegTx());
    tryDeser(dip3::CProUpRevTx());

    if (buffer.size() >= 48) {
        CBLSPubKey pk;
        if (pk.SetBuf(buffer.data(), 48) && buffer.size() >= 144) {
            CBLSSignature sig;
            if (sig.SetBuf(buffer.data() + 48, 96)) {
                const uint256 msgHash = Hash(buffer.begin(), buffer.end());
                (void)sig.Verify(pk, msgHash);
                (void)sig.VerifyPoP(pk);
            }
        }
    }

    // Exercise CBLSSignedData parsing
    try {
        CDataStream ds(reinterpret_cast<const char*>(buffer.data()),
                       reinterpret_cast<const char*>(buffer.data() + buffer.size()),
                       SER_NETWORK, PROTOCOL_VERSION);
        CBLSSignedData signedData;
        ds >> signedData;
    } catch (const std::exception&) {
    }
}
