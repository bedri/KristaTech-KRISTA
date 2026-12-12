// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "test/fuzz/FuzzedDataProvider.h"
#include "test/fuzz/fuzz.h"

#include "primitives/transaction.h"
#include "script/interpreter.h"
#include "script/mescal.h"
#include "script/script.h"

#include <algorithm>
#include <exception>
#include <string>
#include <vector>

FUZZ_TARGET(mescal)
{
    FuzzedDataProvider fdp(buffer.data(), buffer.size());

    // 1. JSON AST -> MESCAL compiler / decompiler roundtrip
    const size_t jsonLen = fdp.ConsumeIntegralInRange<size_t>(0, 1024);
    const std::string jsonStr = fdp.ConsumeBytesAsString(jsonLen);
    {
        std::string compileErr;
        const MescalCompileTarget target = fdp.ConsumeBool() ? MescalCompileTarget::TAPSCRIPT : MescalCompileTarget::LEGACY;
        const CScript compiled = CMescal::Compile(jsonStr, compileErr, target);
        if (!compiled.empty()) {
            std::string decompErr;
            (void)CMescal::Decompile(compiled, decompErr);
        }
    }

    // 2. Arbitrary scriptSig / scriptPubKey / witness execution + decompilation
    const size_t sigLen = fdp.ConsumeIntegralInRange<size_t>(0, 512);
    const size_t spkLen = fdp.ConsumeIntegralInRange<size_t>(0, 512);
    const std::vector<unsigned char> vSig = fdp.ConsumeBytes<unsigned char>(sigLen);
    const std::vector<unsigned char> vSpk = fdp.ConsumeBytes<unsigned char>(spkLen);
    const CScript scriptSig(vSig.begin(), vSig.end());
    const CScript scriptPubKey(vSpk.begin(), vSpk.end());

    {
        std::string decompErr;
        (void)CMescal::Decompile(scriptPubKey, decompErr);
    }

    CScriptWitness witness;
    const size_t stackCount = fdp.ConsumeIntegralInRange<size_t>(0, 8);
    for (size_t i = 0; i < stackCount && fdp.remaining_bytes() > 0; ++i) {
        const size_t itemLen = fdp.ConsumeIntegralInRange<size_t>(0, 128);
        witness.stack.push_back(fdp.ConsumeBytes<unsigned char>(itemLen));
    }

    const unsigned int flags = SCRIPT_VERIFY_P2SH |
                               SCRIPT_VERIFY_DERSIG |
                               SCRIPT_VERIFY_LOW_S |
                               SCRIPT_VERIFY_NULLDUMMY |
                               SCRIPT_VERIFY_MINIMALDATA |
                               SCRIPT_VERIFY_CLEANSTACK |
                               SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY |
                               SCRIPT_VERIFY_CHECKSEQUENCEVERIFY |
                               SCRIPT_VERIFY_WITNESS |
                               SCRIPT_VERIFY_MINIMALIF |
                               SCRIPT_VERIFY_NULLFAIL |
                               SCRIPT_VERIFY_TAPROOT |
                               SCRIPT_VERIFY_TAPROOT_BIP341 |
                               SCRIPT_VERIFY_CHECKTEMPLATEVERIFY;

    ScriptError serror = SCRIPT_ERR_OK;
    BaseSignatureChecker dummyChecker;
    (void)VerifyScript(scriptSig, scriptPubKey, &witness, flags, dummyChecker, &serror);
}
