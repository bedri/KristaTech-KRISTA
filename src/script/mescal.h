#ifndef DSW_SCRIPT_MESCAL_H
#define DSW_SCRIPT_MESCAL_H

#include "script/script.h"
#include <string>
#include <univalue.h>

enum class MescalCompileTarget {
    LEGACY = 0,     // Standard P2SH / bare script (OP_CHECKMULTISIG)
    TAPSCRIPT = 1,  // BIP-342 Tapscript leaf (OP_CHECKSIG / OP_CHECKSIGADD + OP_NUMEQUAL)
};

class CMescal
{
public:
    static CScript Compile(const std::string& jsonStr, std::string& errorStr,
                           MescalCompileTarget target = MescalCompileTarget::LEGACY);
    static UniValue Decompile(const CScript& script, std::string& errorStr, int depth = 0);
};

#endif // DSW_SCRIPT_MESCAL_H
