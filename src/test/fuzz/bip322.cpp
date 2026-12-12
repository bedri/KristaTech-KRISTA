// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "test/fuzz/fuzz.h"

#include "base58.h"
#include "key.h"
#include "pubkey.h"
#include "script/standard.h"
#include "util/bip322.h"

#include <array>
#include <cstring>
#include <string>
#include <vector>

FUZZ_TARGET(bip322)
{
    if (buffer.size() < 2) {
        return;
    }

    static bool initialized = false;
    static std::array<CScript, 4> targetScripts;
    if (!initialized) {
        std::vector<unsigned char> secBytes(32, 0x33);
        CKey k;
        k.Set(secBytes.begin(), secBytes.end(), true);
        const CPubKey pk = k.GetPubKey();
        targetScripts[0] = GetScriptForDestination(pk.GetID());
        targetScripts[1] = GetScriptForDestination(WitnessV0KeyHash(pk.GetID()));
        targetScripts[2] = GetScriptForDestination(CScriptID(targetScripts[1]));
        const CXOnlyPubKey trOut(CXOnlyPubKey(pk).CreateTapTweak(nullptr, nullptr));
        targetScripts[3] = GetScriptForDestination(WitnessV1Taproot(trOut));
        initialized = true;
    }

    const size_t split = buffer.size() / 2;
    const std::string msg(reinterpret_cast<const char*>(buffer.data()), split);
    const std::string sigB64(reinterpret_cast<const char*>(buffer.data() + split), buffer.size() - split);

    (void)BIP322MessageHash(msg);

    const CScript& spk = targetScripts[buffer[0] & 0x03U];
    (void)BuildBIP322ToSpend(spk, msg);
    std::string err;
    (void)VerifyMessageBIP322(spk, sigB64, msg, &err);
}
