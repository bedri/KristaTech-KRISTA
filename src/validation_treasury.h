// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTA_VALIDATION_TREASURY_H
#define KRISTA_VALIDATION_TREASURY_H

#include "script/script.h"

#include <vector>

class CBlock;
class CBlockIndex;
class CCoinsViewCache;
class CTransaction;
class CValidationState;

bool IsMinimalDevFundPush(const std::vector<unsigned char>& data, opcodetype opcode);
bool ParseStrictDevFundScriptSig(const CScript& scriptSig, std::vector<std::vector<unsigned char>>& vPushesOut);
bool VerifyDeveloperFundInput(const CTransaction& tx,
                              unsigned int nIn,
                              const CScript& prevScriptPubKey,
                              int nSpendHeight,
                              const CBlockIndex* pindexPrev,
                              const CCoinsViewCache& view,
                              CValidationState& state,
                              CScript* pScriptPubKeyOverride = nullptr,
                              CScript* pScriptSigOverride = nullptr);
bool CheckBlockBurnAddressSpends(const CBlock& block, int nHeight, CValidationState& state);

#endif // KRISTA_VALIDATION_TREASURY_H
