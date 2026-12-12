// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2014 The Bitcoin developers
// Copyright (c) 2017-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "script/standard.h"

#include "crypto/sha256.h"
#include "pubkey.h"
#include "script/script.h"
#include "script/mescal.h"
#include <univalue.h>
#include "util.h"
#include "utilstrencodings.h"

typedef std::vector<unsigned char> valtype;

unsigned nMaxDatacarrierBytes = MAX_OP_RETURN_RELAY;

CScriptID::CScriptID(const CScript& in) : uint160(Hash160(in.begin(), in.end())) {}

WitnessV0ScriptHash::WitnessV0ScriptHash(const CScript& in)
{
    CSHA256().Write(in.data(), in.size()).Finalize(begin());
}

const char* GetTxnOutputType(txnouttype t)
{
    switch (t)
    {
    case TX_NONSTANDARD: return "nonstandard";
    case TX_PUBKEY: return "pubkey";
    case TX_PUBKEYHASH: return "pubkeyhash";
    case TX_SCRIPTHASH: return "scripthash";
    case TX_MULTISIG: return "multisig";
    case TX_NULL_DATA: return "nulldata";
    case TX_WITNESS_V0_SCRIPTHASH: return "witness_v0_scripthash";
    case TX_WITNESS_V0_KEYHASH: return "witness_v0_keyhash";
    case TX_WITNESS_V1_TAPROOT: return "witness_v1_taproot";
    case TX_WITNESS_V1_ANCHOR: return "anchor";
    case TX_WITNESS_UNKNOWN: return "witness_unknown";
    case TX_CONTRACT_PUBLISH: return "contractpublish";
    case TX_CONTRACT_RUN: return "contractrun";
    case TX_CONTRACT_STATUS: return "contractstatus";
    case TX_MESCAL_CONTRACT: return "mescalcontract";
    case TX_ADAM_COINLOCK: return "adam_coinlock";
    case TX_ADAM_POWLOCK: return "adam_powlock";
    case TX_CLTV_TIMELOCK: return "cltv_timelock";
    }
    return NULL;
}

static bool MatchPayToPubkey(const CScript& script, valtype& pubkey)
{
    if (script.size() == CPubKey::PUBLIC_KEY_SIZE + 2 && script[0] == CPubKey::PUBLIC_KEY_SIZE && script.back() == OP_CHECKSIG) {
        pubkey = valtype(script.begin() + 1, script.begin() + CPubKey::PUBLIC_KEY_SIZE + 1);
        return CPubKey::ValidSize(pubkey);
    }
    if (script.size() == CPubKey::COMPRESSED_PUBLIC_KEY_SIZE + 2 && script[0] == CPubKey::COMPRESSED_PUBLIC_KEY_SIZE && script.back() == OP_CHECKSIG) {
        pubkey = valtype(script.begin() + 1, script.begin() + CPubKey::COMPRESSED_PUBLIC_KEY_SIZE + 1);
        return CPubKey::ValidSize(pubkey);
    }
    return false;
}

static bool MatchPayToPubkeyHash(const CScript& script, valtype& pubkeyhash)
{
    if (script.size() == 25 && script[0] == OP_DUP && script[1] == OP_HASH160 && script[2] == 20 && script[23] == OP_EQUALVERIFY && script[24] == OP_CHECKSIG) {
        pubkeyhash = valtype(script.begin () + 3, script.begin() + 23);
        return true;
    }
    return false;
}

/** Test for "small positive integer" script opcodes - OP_1 through OP_16. */
static constexpr bool IsSmallInteger(opcodetype opcode)
{
    return opcode >= OP_1 && opcode <= OP_16;
}

static bool MatchMultisig(const CScript& script, unsigned int& required, std::vector<valtype>& pubkeys)
{
    opcodetype opcode;
    valtype data;
    CScript::const_iterator it = script.begin();
    if (script.size() < 1 || script.back() != OP_CHECKMULTISIG) return false;

    if (!script.GetOp(it, opcode, data) || !IsSmallInteger(opcode)) return false;
    required = CScript::DecodeOP_N(opcode);
    while (script.GetOp(it, opcode, data) && CPubKey::ValidSize(data)) {
        pubkeys.emplace_back(std::move(data));
    }
    if (!IsSmallInteger(opcode)) return false;
    unsigned int keys = CScript::DecodeOP_N(opcode);
    if (pubkeys.size() != keys || keys < required) return false;
    return (it + 1 == script.end());
}

static bool MatchContractPublish(const CScript& script) {
    if (script.size() < 2 || script.back() != OP_PUBLISH) return false;
    CScript::const_iterator pc = script.begin();
    CScript::const_iterator end_minus_one = script.end() - 1;
    while (pc < end_minus_one) {
        opcodetype opcode;
        std::vector<unsigned char> vch;
        if (!script.GetOp(pc, opcode, vch)) return false;
        if (opcode > OP_16) return false;
    }
    return true;
}

static bool MatchContractRun(const CScript& script) {
    if (script.size() < 2 || script.back() != OP_RUN) return false;
    CScript::const_iterator pc = script.begin();
    CScript::const_iterator end_minus_one = script.end() - 1;
    while (pc < end_minus_one) {
        opcodetype opcode;
        std::vector<unsigned char> vch;
        if (!script.GetOp(pc, opcode, vch)) return false;
        if (opcode > OP_16) return false;
    }
    return true;
}

static bool MatchContractStatus(const CScript& script) {
    if (script.size() < 2 || script.back() != OP_UPDATE_STATUS) return false;
    CScript::const_iterator pc = script.begin();
    CScript::const_iterator end_minus_one = script.end() - 1;
    while (pc < end_minus_one) {
        opcodetype opcode;
        std::vector<unsigned char> vch;
        if (!script.GetOp(pc, opcode, vch)) return false;
        if (opcode > OP_16) return false;
    }
    return true;
}

static bool ConsumeOptionalV4BlsPrefix(const CScript& script, CScript::const_iterator& pc, CBLSPubKey* pBlsPubKeyOut, CBLSSignature* pBlsPoPOut) {
    if (pBlsPubKeyOut) pBlsPubKeyOut->Reset();
    if (pBlsPoPOut) pBlsPoPOut->Reset();

    const CScript::const_iterator savedPc = pc;
    opcodetype op1, op2, op3;
    std::vector<unsigned char> vchBlsPk, vchBlsPoP;
    if (script.GetOp(pc, op1, vchBlsPk) && op1 == 48 && vchBlsPk.size() == 48 &&
        script.GetOp(pc, op2, vchBlsPoP) && op2 == OP_PUSHDATA1 && vchBlsPoP.size() == 96 &&
        script.GetOp(pc, op3) && op3 == OP_2DROP) {
        CBLSPubKey blsPk;
        CBLSSignature blsPoP;
        if (!blsPk.SetBuf(vchBlsPk.data(), vchBlsPk.size()) || !blsPk.IsValid()) {
            return false;
        }
        if (!blsPoP.SetBuf(vchBlsPoP.data(), vchBlsPoP.size()) || !blsPoP.IsValid()) {
            return false;
        }
        if (pBlsPubKeyOut) *pBlsPubKeyOut = blsPk;
        if (pBlsPoPOut) *pBlsPoPOut = blsPoP;
        return true;
    }

    pc = savedPc;
    return true;
}

static bool DecodeMinimalNonNegativeLockTime(const CScript& script, CScript::const_iterator& pc, int64_t& lockTimeOut)
{
    opcodetype op;
    std::vector<unsigned char> vchLockTime;
    if (!script.GetOp(pc, op, vchLockTime)) return false;
    if (op == OP_0) {
        lockTimeOut = 0;
        return true;
    }
    if (op >= OP_1 && op <= OP_16) {
        lockTimeOut = CScript::DecodeOP_N(op);
        return true;
    }
    if (op >= 1 && op <= 5 && vchLockTime.size() == static_cast<size_t>(op)) {
        if (vchLockTime.size() == 1 && (vchLockTime[0] == 0 || (vchLockTime[0] >= 1 && vchLockTime[0] <= 16))) {
            return false;
        }
        try {
            lockTimeOut = CScriptNum(vchLockTime, true, 5).getint64();
        } catch (...) {
            return false;
        }
        return lockTimeOut >= 0;
    }
    return false;
}

bool MatchCoinLockRegistration(const CScript& script, CPubKey& pubkeyOut, int64_t& lockTimeOut, CKeyID& pubkeyHashOut, CBLSPubKey* pBlsPubKeyOut, CBLSSignature* pBlsPoPOut) {
    if (pBlsPubKeyOut) pBlsPubKeyOut->Reset();
    if (pBlsPoPOut) pBlsPoPOut->Reset();
    if (script.size() < 60) return false;
    CScript::const_iterator pc = script.begin();
    if (!ConsumeOptionalV4BlsPrefix(script, pc, pBlsPubKeyOut, pBlsPoPOut)) return false;
    opcodetype op;
    std::vector<unsigned char> vchPubKey;
    std::vector<unsigned char> vchHash;

    // 1. <pubkey> (33-byte compressed push)
    if (!script.GetOp(pc, op, vchPubKey) || op != 33 || vchPubKey.size() != 33) return false;
    // 2. OP_DROP
    if (!script.GetOp(pc, op) || op != OP_DROP) return false;
    // 3. <locktime> (minimal non-negative integer)
    if (!DecodeMinimalNonNegativeLockTime(script, pc, lockTimeOut)) return false;
    // 4. OP_CHECKLOCKTIMEVERIFY
    if (!script.GetOp(pc, op) || op != OP_CHECKLOCKTIMEVERIFY) return false;
    // 5. OP_DROP
    if (!script.GetOp(pc, op) || op != OP_DROP) return false;
    // 6. OP_DUP
    if (!script.GetOp(pc, op) || op != OP_DUP) return false;
    // 7. OP_HASH160
    if (!script.GetOp(pc, op) || op != OP_HASH160) return false;
    // 8. <pubkeyhash> (20-byte push)
    if (!script.GetOp(pc, op, vchHash) || op != 20 || vchHash.size() != 20) return false;
    // 9. OP_EQUALVERIFY
    if (!script.GetOp(pc, op) || op != OP_EQUALVERIFY) return false;
    // 10. OP_CHECKSIG
    if (!script.GetOp(pc, op) || op != OP_CHECKSIG) return false;
    // Ensure we reached the end of the script
    if (pc != script.end()) return false;

    pubkeyOut = CPubKey(vchPubKey);
    if (!pubkeyOut.IsValid()) return false;

    pubkeyHashOut = CKeyID(uint160(vchHash));
    return true;
}

bool MatchPoWLockRegistration(const CScript& script, std::vector<unsigned char>& nonceOut, uint256& challengeOut, CPubKey& pubkeyOut, int64_t& lockTimeOut, CKeyID& pubkeyHashOut, CBLSPubKey* pBlsPubKeyOut, CBLSSignature* pBlsPoPOut) {
    if (pBlsPubKeyOut) pBlsPubKeyOut->Reset();
    if (pBlsPoPOut) pBlsPoPOut->Reset();
    if (script.size() < 95) return false;
    CScript::const_iterator pc = script.begin();
    if (!ConsumeOptionalV4BlsPrefix(script, pc, pBlsPubKeyOut, pBlsPoPOut)) return false;
    opcodetype op;
    std::vector<unsigned char> vchNonce;
    std::vector<unsigned char> vchChallenge;
    std::vector<unsigned char> vchPubKey;
    std::vector<unsigned char> vchHash;

    // 1. <nonce> (canonical minimal push, non-empty <= 8 bytes)
    if (!script.GetOp(pc, op, vchNonce) || vchNonce.empty() || vchNonce.size() > 8 || op != static_cast<opcodetype>(vchNonce.size())) return false;
    // 2. <challenge> (32-byte push)
    if (!script.GetOp(pc, op, vchChallenge) || op != 32 || vchChallenge.size() != 32) return false;
    // 3. <pubkey> (33-byte push)
    if (!script.GetOp(pc, op, vchPubKey) || op != 33 || vchPubKey.size() != 33) return false;
    // 4. OP_DROP
    if (!script.GetOp(pc, op) || op != OP_DROP) return false;
    // 5. OP_DROP
    if (!script.GetOp(pc, op) || op != OP_DROP) return false;
    // 6. OP_DROP
    if (!script.GetOp(pc, op) || op != OP_DROP) return false;
    // 7. <locktime> (minimal non-negative integer)
    if (!DecodeMinimalNonNegativeLockTime(script, pc, lockTimeOut)) return false;
    // 8. OP_CHECKLOCKTIMEVERIFY
    if (!script.GetOp(pc, op) || op != OP_CHECKLOCKTIMEVERIFY) return false;
    // 9. OP_DROP
    if (!script.GetOp(pc, op) || op != OP_DROP) return false;
    // 10. OP_DUP
    if (!script.GetOp(pc, op) || op != OP_DUP) return false;
    // 11. OP_HASH160
    if (!script.GetOp(pc, op) || op != OP_HASH160) return false;
    // 12. <pubkeyhash> (20-byte push)
    if (!script.GetOp(pc, op, vchHash) || op != 20 || vchHash.size() != 20) return false;
    // 13. OP_EQUALVERIFY
    if (!script.GetOp(pc, op) || op != OP_EQUALVERIFY) return false;
    // 14. OP_CHECKSIG
    if (!script.GetOp(pc, op) || op != OP_CHECKSIG) return false;
    // Ensure end of script
    if (pc != script.end()) return false;

    nonceOut = vchNonce;
    challengeOut = uint256(vchChallenge);
    pubkeyOut = CPubKey(vchPubKey);
    if (!pubkeyOut.IsValid()) return false;

    pubkeyHashOut = CKeyID(uint160(vchHash));
    return true;
}

bool MatchPoLTimelockScript(const CScript& script, int64_t& lockTimeOut, CKeyID& pubkeyHashOut) {
    lockTimeOut = 0;
    pubkeyHashOut = CKeyID();
    if (script.size() < 28 || script.size() > 35) return false;
    CScript::const_iterator pc = script.begin();
    opcodetype op;
    std::vector<unsigned char> vchHash;

    // 1. <lockTime>
    if (!DecodeMinimalNonNegativeLockTime(script, pc, lockTimeOut)) return false;
    // 2. OP_CHECKLOCKTIMEVERIFY
    if (!script.GetOp(pc, op) || op != OP_CHECKLOCKTIMEVERIFY) return false;
    // 3. OP_DROP
    if (!script.GetOp(pc, op) || op != OP_DROP) return false;
    // 4. OP_DUP
    if (!script.GetOp(pc, op) || op != OP_DUP) return false;
    // 5. OP_HASH160
    if (!script.GetOp(pc, op) || op != OP_HASH160) return false;
    // 6. <pubkeyhash>
    if (!script.GetOp(pc, op, vchHash) || op != 20 || vchHash.size() != 20) return false;
    // 7. OP_EQUALVERIFY
    if (!script.GetOp(pc, op) || op != OP_EQUALVERIFY) return false;
    // 8. OP_CHECKSIG
    if (!script.GetOp(pc, op) || op != OP_CHECKSIG) return false;
    if (pc != script.end()) return false;

    pubkeyHashOut = CKeyID(uint160(vchHash));
    return true;
}

/**
 * Return public keys or hashes from scriptPubKey, for 'standard' transaction types.
 */
static bool IsPlausibleMescalScript(const CScript& script)
{
    if (script.size() > MAX_STANDARD_BARE_MESCAL_SIZE) {
        return false;
    }
    CScript::const_iterator pc = script.begin();
    opcodetype op = OP_INVALIDOPCODE;
    int nOpCount = 0;
    int ifDepth = 0;
    bool fHasStructuralOp = false;
    while (pc < script.end()) {
        if (!script.GetOp(pc, op)) {
            return false;
        }
        if (op <= OP_PUSHDATA4 || op == OP_1NEGATE || (op >= OP_1 && op <= OP_16)) {
            continue;
        }
        if (++nOpCount > MAX_OPS_PER_SCRIPT) {
            return false;
        }
        switch (op) {
        case OP_IF:
            if (++ifDepth > 32) {
                return false;
            }
            fHasStructuralOp = true;
            break;
        case OP_ELSE:
            if (ifDepth == 0) {
                return false;
            }
            break;
        case OP_ENDIF:
            if (--ifDepth < 0) {
                return false;
            }
            break;
        case OP_CHECKSIG:
        case OP_CHECKSIGVERIFY:
        case OP_CHECKSIGADD:
        case OP_CHECKMULTISIG:
        case OP_CHECKLOCKTIMEVERIFY:
        case OP_HASH160:
        case OP_EQUAL:
        case OP_EQUALVERIFY:
        case OP_NUMEQUAL:
        case OP_ADD:
        case OP_SUB:
        case OP_BOOLAND:
        case OP_BOOLOR:
        case OP_GREATERTHAN:
            fHasStructuralOp = true;
            break;
        case OP_DROP:
        case OP_DUP:
            break;
        default:
            return false;
        }
    }
    return fHasStructuralOp && ifDepth == 0;
}

bool Solver(const CScript& scriptPubKey, txnouttype& typeRet, std::vector<std::vector<unsigned char> >& vSolutionsRet)
{
    vSolutionsRet.clear();

    // Shortcut for pay-to-script-hash, which are more constrained than the other types:
    // it is always OP_HASH160 20 [20 byte hash] OP_EQUAL
    if (scriptPubKey.IsPayToScriptHash())
    {
        typeRet = TX_SCRIPTHASH;
        std::vector<unsigned char> hashBytes(scriptPubKey.begin()+2, scriptPubKey.begin()+22);
        vSolutionsRet.push_back(hashBytes);
        return true;
    }

    // Witness programs (P2WPKH, P2WSH, P2TR, future witness versions)
    int witnessversion;
    std::vector<unsigned char> witnessprogram;
    if (scriptPubKey.IsWitnessProgram(witnessversion, witnessprogram)) {
        if (witnessversion == 0 && witnessprogram.size() == WITNESS_V0_KEYHASH_SIZE) {
            typeRet = TX_WITNESS_V0_KEYHASH;
            vSolutionsRet.push_back(std::move(witnessprogram));
            return true;
        }
        if (witnessversion == 0 && witnessprogram.size() == WITNESS_V0_SCRIPTHASH_SIZE) {
            typeRet = TX_WITNESS_V0_SCRIPTHASH;
            vSolutionsRet.push_back(std::move(witnessprogram));
            return true;
        }
        if (witnessversion == 1 && witnessprogram.size() == WITNESS_V1_TAPROOT_SIZE) {
            typeRet = TX_WITNESS_V1_TAPROOT;
            vSolutionsRet.push_back(std::move(witnessprogram));
            return true;
        }
        if (witnessversion == 1 && witnessprogram.size() == 2 && witnessprogram[0] == 0x4e && witnessprogram[1] == 0x73) {
            typeRet = TX_WITNESS_V1_ANCHOR;
            vSolutionsRet.clear();
            return true;
        }
        if (witnessversion != 0) {
            typeRet = TX_WITNESS_UNKNOWN;
            vSolutionsRet.push_back(std::vector<unsigned char>{(unsigned char)witnessversion});
            vSolutionsRet.push_back(std::move(witnessprogram));
            return true;
        }
        return false;
    }

    // Provably prunable, data-carrying output
    //
    // So long as script passes the IsUnspendable() test and all but the first
    // byte passes the IsPushOnly() test we don't care what exactly is in the
    // script.
    if (scriptPubKey.size() >= 1 && scriptPubKey[0] == OP_RETURN && scriptPubKey.IsPushOnly(scriptPubKey.begin()+1)) {
        typeRet = TX_NULL_DATA;
        return true;
    }

    std::vector<unsigned char> data;
    if (MatchPayToPubkey(scriptPubKey, data)) {
        typeRet = TX_PUBKEY;
        vSolutionsRet.push_back(std::move(data));
        return true;
    }

    if (MatchPayToPubkeyHash(scriptPubKey, data)) {
        typeRet = TX_PUBKEYHASH;
        vSolutionsRet.push_back(std::move(data));
        return true;
    }

    unsigned int required;
    std::vector<std::vector<unsigned char>> keys;
    if (MatchMultisig(scriptPubKey, required, keys)) {
        typeRet = TX_MULTISIG;
        vSolutionsRet.push_back({static_cast<unsigned char>(required)}); // safe as required is in range 1..16
        vSolutionsRet.insert(vSolutionsRet.end(), keys.begin(), keys.end());
        vSolutionsRet.push_back({static_cast<unsigned char>(keys.size())}); // safe as size is in range 1..16
        return true;
    }

    if (MatchContractPublish(scriptPubKey) ||
        MatchContractRun(scriptPubKey) ||
        MatchContractStatus(scriptPubKey)) {
        // SEC-10: Legacy DECENOMY/SWMP stateful contract opcodes are disabled;
        // classify them as non-standard so they cannot enter the mempool.
        typeRet = TX_NONSTANDARD;
        return false;
    }

    CPubKey pubkey;
    int64_t lockTime = 0;
    CKeyID pubkeyHash;
    if (MatchCoinLockRegistration(scriptPubKey, pubkey, lockTime, pubkeyHash)) {
        typeRet = TX_ADAM_COINLOCK;
        vSolutionsRet.push_back(ToByteVector(pubkeyHash));
        vSolutionsRet.push_back(std::vector<unsigned char>(pubkey.begin(), pubkey.end()));
        return true;
    }

    std::vector<unsigned char> nonce;
    uint256 challenge;
    if (MatchPoWLockRegistration(scriptPubKey, nonce, challenge, pubkey, lockTime, pubkeyHash)) {
        typeRet = TX_ADAM_POWLOCK;
        vSolutionsRet.push_back(ToByteVector(pubkeyHash));
        vSolutionsRet.push_back(std::vector<unsigned char>(pubkey.begin(), pubkey.end()));
        return true;
    }

    if (MatchPoLTimelockScript(scriptPubKey, lockTime, pubkeyHash)) {
        typeRet = TX_CLTV_TIMELOCK;
        vSolutionsRet.push_back(ToByteVector(pubkeyHash));
        return true;
    }

    if (!scriptPubKey.IsPushOnly() && scriptPubKey.size() <= MAX_STANDARD_BARE_MESCAL_SIZE && IsPlausibleMescalScript(scriptPubKey)) {
        std::string mescalErr;
        UniValue decompiled = CMescal::Decompile(scriptPubKey, mescalErr);
        const bool fTapscriptTarget = !decompiled.isNull() && decompiled.exists("target") &&
                                      decompiled["target"].isStr() && decompiled["target"].get_str() == "tapscript";
        if (!fTapscriptTarget && mescalErr.empty() && !decompiled.isNull() &&
            decompiled.exists("actions") && decompiled["actions"].size() > 0) {
            typeRet = TX_MESCAL_CONTRACT;
            return true;
        }
    }

    vSolutionsRet.clear();
    typeRet = TX_NONSTANDARD;
    return false;
}

int ScriptSigArgsExpected(txnouttype t, const std::vector<std::vector<unsigned char> >& vSolutions)
{
    switch (t)
    {
    case TX_NONSTANDARD:
    case TX_NULL_DATA:
    case TX_CONTRACT_PUBLISH:
    case TX_CONTRACT_RUN:
    case TX_CONTRACT_STATUS:
    case TX_MESCAL_CONTRACT:
        return -1;
    case TX_PUBKEY:
        return 1;
    case TX_PUBKEYHASH:
    case TX_ADAM_COINLOCK:
    case TX_ADAM_POWLOCK:
    case TX_CLTV_TIMELOCK:
        return 2;
    case TX_MULTISIG:
        if (vSolutions.size() < 1 || vSolutions[0].size() < 1)
            return -1;
        return vSolutions[0][0] + 1;
    case TX_SCRIPTHASH:
        return 1; // doesn't include args needed by the script
    case TX_WITNESS_V0_KEYHASH:
    case TX_WITNESS_V0_SCRIPTHASH:
    case TX_WITNESS_V1_TAPROOT:
    case TX_WITNESS_V1_ANCHOR:
    case TX_WITNESS_UNKNOWN:
        return 0;
    }
    return -1;
}

bool ExtractDestination(const CScript& scriptPubKey, CTxDestination& addressRet)
{
    std::vector<valtype> vSolutions;
    txnouttype whichType;
    if (!Solver(scriptPubKey, whichType, vSolutions))
        return false;

    if (whichType == TX_PUBKEY) {
        CPubKey pubKey(vSolutions[0]);
        if (!pubKey.IsValid())
            return false;

        addressRet = pubKey.GetID();
        return true;

    } else if (whichType == TX_PUBKEYHASH || whichType == TX_ADAM_COINLOCK || whichType == TX_ADAM_POWLOCK || whichType == TX_CLTV_TIMELOCK) {
        addressRet = CKeyID(uint160(vSolutions[0]));
        return true;

    } else if (whichType == TX_SCRIPTHASH) {
        addressRet = CScriptID(uint160(vSolutions[0]));
        return true;

    } else if (whichType == TX_WITNESS_V0_KEYHASH) {
        addressRet = WitnessV0KeyHash(uint160(vSolutions[0]));
        return true;

    } else if (whichType == TX_WITNESS_V0_SCRIPTHASH) {
        addressRet = WitnessV0ScriptHash(uint256(vSolutions[0]));
        return true;

    } else if (whichType == TX_WITNESS_V1_TAPROOT) {
        addressRet = WitnessV1Taproot(CXOnlyPubKey(vSolutions[0].data(), vSolutions[0].size()));
        return true;

    } else if (whichType == TX_WITNESS_UNKNOWN) {
        WitnessUnknown unk;
        unk.version = vSolutions[0][0];
        std::copy(vSolutions[1].begin(), vSolutions[1].end(), unk.program);
        unk.length = vSolutions[1].size();
        addressRet = unk;
        return true;
    }
    // Multisig txns have more than one address...
    return false;
}

bool ExtractDestinations(const CScript& scriptPubKey, txnouttype& typeRet, std::vector<CTxDestination>& addressRet, int& nRequiredRet)
{
    addressRet.clear();
    typeRet = TX_NONSTANDARD;
    std::vector<valtype> vSolutions;
    if (!Solver(scriptPubKey, typeRet, vSolutions))
        return false;
    if (typeRet == TX_NULL_DATA || typeRet == TX_WITNESS_V1_ANCHOR || typeRet == TX_MESCAL_CONTRACT ||
        typeRet == TX_CONTRACT_PUBLISH || typeRet == TX_CONTRACT_RUN || typeRet == TX_CONTRACT_STATUS) {
        // Data / contract scripts do not map to spendable destinations
        return false;
    }

    if (typeRet == TX_MULTISIG)
    {
        nRequiredRet = vSolutions.front()[0];
        for (unsigned int i = 1; i < vSolutions.size()-1; i++)
        {
            CPubKey pubKey(vSolutions[i]);
            if (!pubKey.IsValid())
                continue;

            CTxDestination address = pubKey.GetID();
            addressRet.push_back(address);
        }

        if (addressRet.empty())
            return false;

    } else
    {
        nRequiredRet = 1;
        CTxDestination address;
        if (!ExtractDestination(scriptPubKey, address))
           return false;
        addressRet.push_back(address);
    }

    return true;
}

namespace
{
class CScriptVisitor : public boost::static_visitor<bool>
{
private:
    CScript *script;
public:
    CScriptVisitor(CScript *scriptin) { script = scriptin; }

    bool operator()(const CNoDestination &dest) const {
        script->clear();
        return false;
    }

    bool operator()(const CKeyID &keyID) const {
        script->clear();
        *script << OP_DUP << OP_HASH160 << ToByteVector(keyID) << OP_EQUALVERIFY << OP_CHECKSIG;
        return true;
    }

    bool operator()(const CScriptID &scriptID) const {
        script->clear();
        *script << OP_HASH160 << ToByteVector(scriptID) << OP_EQUAL;
        return true;
    }

    bool operator()(const WitnessV0KeyHash &id) const {
        script->clear();
        *script << OP_0 << ToByteVector(id);
        return true;
    }

    bool operator()(const WitnessV0ScriptHash &id) const {
        script->clear();
        *script << OP_0 << ToByteVector(id);
        return true;
    }

    bool operator()(const WitnessV1Taproot &dest) const {
        script->clear();
        *script << OP_1 << ToByteVector(dest);
        return true;
    }

    bool operator()(const WitnessUnknown &id) const {
        script->clear();
        *script << CScript::EncodeOP_N(id.version) << std::vector<unsigned char>(id.program, id.program + id.length);
        return true;
    }
};
}

CScript GetScriptForDestination(const CTxDestination& dest)
{
    CScript script;

    boost::apply_visitor(CScriptVisitor(&script), dest);
    return script;
}

CScript GetScriptForRawPubKey(const CPubKey& pubKey)
{
    return CScript() << std::vector<unsigned char>(pubKey.begin(), pubKey.end()) << OP_CHECKSIG;
}

CScript GetScriptForMultisig(int nRequired, const std::vector<CPubKey>& keys)
{
    CScript script;

    script << CScript::EncodeOP_N(nRequired);
    for (const CPubKey& key : keys)
        script << ToByteVector(key);
    script << CScript::EncodeOP_N(keys.size()) << OP_CHECKMULTISIG;
    return script;
}

CScript GetScriptForWitness(const CScript& redeemscript)
{
    CScript ret;

    txnouttype typ;
    std::vector<std::vector<unsigned char> > vSolutions;
    if (Solver(redeemscript, typ, vSolutions)) {
        if (typ == TX_PUBKEY) {
            CPubKey pubkey(vSolutions[0]);
            if (pubkey.IsCompressed()) {
                CKeyID h160 = pubkey.GetID();
                ret << OP_0 << ToByteVector(h160);
                return ret;
            }
        } else if (typ == TX_PUBKEYHASH) {
            ret << OP_0 << vSolutions[0];
            return ret;
        }
    }
    uint256 hash;
    CSHA256().Write(redeemscript.data(), redeemscript.size()).Finalize(hash.begin());
    ret << OP_0 << ToByteVector(hash);
    return ret;
}

bool IsValidDestination(const CTxDestination& dest) {
    return dest.which() != 0;
}
