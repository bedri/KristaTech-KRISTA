// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2014 The Bitcoin developers
// Copyright (c) 2017-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "interpreter.h"

#include "primitives/transaction.h"
#include "crypto/ripemd160.h"
#include "crypto/sha1.h"
#include "crypto/sha256.h"
#include "pubkey.h"
#include "script/script.h"
#include "streams.h"
#include "uint256.h"

#include <cstring>
#include <limits>


typedef std::vector<unsigned char> valtype;

namespace {

inline bool set_success(ScriptError* ret)
{
    if (ret)
        *ret = SCRIPT_ERR_OK;
    return true;
}

inline bool set_error(ScriptError* ret, const ScriptError serror)
{
    if (ret)
        *ret = serror;
    return false;
}

class ConditionStack {
private:
    static constexpr uint32_t NO_FALSE = std::numeric_limits<uint32_t>::max();
    uint32_t m_stack_size = 0;
    uint32_t m_first_false_pos = NO_FALSE;

public:
    bool empty() const { return m_stack_size == 0; }
    bool all_true() const { return m_first_false_pos == NO_FALSE; }
    void push_back(bool f) {
        if (m_first_false_pos == NO_FALSE && !f) {
            m_first_false_pos = m_stack_size;
        }
        ++m_stack_size;
    }
    void pop_back() {
        --m_stack_size;
        if (m_first_false_pos == m_stack_size) {
            m_first_false_pos = NO_FALSE;
        }
    }
    void toggle_top() {
        if (m_first_false_pos == NO_FALSE) {
            m_first_false_pos = m_stack_size - 1;
        } else if (m_first_false_pos == m_stack_size - 1) {
            m_first_false_pos = NO_FALSE;
        }
    }
};

} // anon namespace

bool CastToBool(const valtype& vch)
{
    for (unsigned int i = 0; i < vch.size(); i++)
    {
        if (vch[i] != 0)
        {
            // Can be negative zero
            if (i == vch.size()-1 && vch[i] == 0x80)
                return false;
            return true;
        }
    }
    return false;
}

/**
 * Script is a stack machine (like Forth) that evaluates a predicate
 * returning a bool indicating valid or not.  There are no loops.
 */
#define stacktop(i)  (stack.at(stack.size()+(i)))
#define altstacktop(i)  (altstack.at(altstack.size()+(i)))
static inline void popstack(std::vector<valtype>& stack)
{
    if (stack.empty())
        throw std::runtime_error("popstack() : stack empty");
    stack.pop_back();
}

bool static IsCompressedOrUncompressedPubKey(const valtype &vchPubKey) {
    if (vchPubKey.size() < CPubKey::COMPRESSED_PUBLIC_KEY_SIZE) {
        //  Non-canonical public key: too short
        return false;
    }
    if (vchPubKey[0] == 0x04) {
        if (vchPubKey.size() != CPubKey::PUBLIC_KEY_SIZE) {
            //  Non-canonical public key: invalid length for uncompressed key
            return false;
        }
    } else if (vchPubKey[0] == 0x02 || vchPubKey[0] == 0x03) {
        if (vchPubKey.size() != CPubKey::COMPRESSED_PUBLIC_KEY_SIZE) {
            //  Non-canonical public key: invalid length for compressed key
            return false;
        }
    } else {
        //  Non-canonical public key: neither compressed nor uncompressed
        return false;
    }
    return true;
}

bool static IsCompressedPubKey(const valtype &vchPubKey) {
    if (vchPubKey.size() != CPubKey::COMPRESSED_PUBLIC_KEY_SIZE) {
        return false;
    }
    if (vchPubKey[0] != 0x02 && vchPubKey[0] != 0x03) {
        return false;
    }
    return true;
}

/**
 * A canonical signature exists of: <30> <total len> <02> <len R> <R> <02> <len S> <S> <hashtype>
 * Where R and S are not negative (their first byte has its highest bit not set), and not
 * excessively padded (do not start with a 0 byte, unless an otherwise negative number follows,
 * in which case a single 0 byte is necessary and even required).
 *
 * See https://bitcointalk.org/index.php?topic=8392.msg127623#msg127623
 *
 * This function is consensus-critical since BIP66.
 */
bool static IsValidSignatureEncoding(const std::vector<unsigned char> &sig) {
    // Format: 0x30 [total-length] 0x02 [R-length] [R] 0x02 [S-length] [S] [sighash]
    // * total-length: 1-byte length descriptor of everything that follows,
    //   excluding the sighash byte.
    // * R-length: 1-byte length descriptor of the R value that follows.
    // * R: arbitrary-length big-endian encoded R value. It must use the shortest
    //   possible encoding for a positive integers (which means no null bytes at
    //   the start, except a single one when the next byte has its highest bit set).
    // * S-length: 1-byte length descriptor of the S value that follows.
    // * S: arbitrary-length big-endian encoded S value. The same rules apply.
    // * sighash: 1-byte value indicating what data is hashed (not part of the DER
    //   signature)

    // Minimum and maximum size constraints.
    if (sig.size() < 9) return false;
    if (sig.size() > 73) return false;

    // A signature is of type 0x30 (compound).
    if (sig[0] != 0x30) return false;

    // Make sure the length covers the entire signature.
    if (sig[1] != sig.size() - 3) return false;

    // Extract the length of the R element.
    unsigned int lenR = sig[3];

    // Make sure the length of the S element is still inside the signature.
    if (5 + lenR >= sig.size()) return false;

    // Extract the length of the S element.
    unsigned int lenS = sig[5 + lenR];

    // Verify that the length of the signature matches the sum of the length
    // of the elements.
    if ((size_t)(lenR + lenS + 7) != sig.size()) return false;

    // Check whether the R element is an integer.
    if (sig[2] != 0x02) return false;

    // Zero-length integers are not allowed for R.
    if (lenR == 0) return false;

    // Negative numbers are not allowed for R.
    if (sig[4] & 0x80) return false;

    // Null bytes at the start of R are not allowed, unless R would
    // otherwise be interpreted as a negative number.
    if (lenR > 1 && (sig[4] == 0x00) && !(sig[5] & 0x80)) return false;

    // Check whether the S element is an integer.
    if (sig[lenR + 4] != 0x02) return false;

    // Zero-length integers are not allowed for S.
    if (lenS == 0) return false;

    // Negative numbers are not allowed for S.
    if (sig[lenR + 6] & 0x80) return false;

    // Null bytes at the start of S are not allowed, unless S would otherwise be
    // interpreted as a negative number.
    if (lenS > 1 && (sig[lenR + 6] == 0x00) && !(sig[lenR + 7] & 0x80)) return false;

    return true;
}

bool static IsLowDERSignature(const valtype &vchSig, ScriptError* serror) {
    if (!IsValidSignatureEncoding(vchSig)) {
        return set_error(serror, SCRIPT_ERR_SIG_DER);
    }
    // https://bitcoin.stackexchange.com/a/12556:
    //     Also note that inside transaction signatures, an extra hashtype byte
    //     follows the actual signature data.
    std::vector<unsigned char> vchSigCopy(vchSig.begin(), vchSig.begin() + vchSig.size() - 1);
    // If the S value is above the order of the curve divided by two, its
    // complement modulo the order could have been used instead, which is
    // one byte shorter when encoded correctly.
    if (!CPubKey::CheckLowS(vchSigCopy))
        return set_error(serror, SCRIPT_ERR_SIG_HIGH_S);

    return true;
}

bool static IsDefinedHashtypeSignature(const valtype &vchSig) {
    if (vchSig.size() == 0) {
        return false;
    }
    unsigned char nHashType = vchSig[vchSig.size() - 1] & (~(SIGHASH_ANYONECANPAY));
    if (nHashType < SIGHASH_ALL || nHashType > SIGHASH_SINGLE)
        return false;

    return true;
}

bool CheckSignatureEncoding(const std::vector<unsigned char> &vchSig, unsigned int flags, ScriptError* serror) {
    // Empty signature. Not strictly DER encoded, but allowed to provide a
    // compact way to provide an invalid signature for use with CHECK(MULTI)SIG
    if (vchSig.size() == 0) {
        return true;
    }
    if ((flags & (SCRIPT_VERIFY_DERSIG | SCRIPT_VERIFY_LOW_S | SCRIPT_VERIFY_STRICTENC)) != 0 && !IsValidSignatureEncoding(vchSig)) {
        return set_error(serror, SCRIPT_ERR_SIG_DER);
    } else if ((flags & SCRIPT_VERIFY_LOW_S) != 0 && !IsLowDERSignature(vchSig, serror)) {
        // serror is set
        return false;
    } else if ((flags & SCRIPT_VERIFY_STRICTENC) != 0 && !IsDefinedHashtypeSignature(vchSig)) {
        return set_error(serror, SCRIPT_ERR_SIG_HASHTYPE);
    }
    return true;
}

bool static CheckPubKeyEncoding(const valtype &vchPubKey, unsigned int flags, SigVersion sigversion, ScriptError* serror) {
    if ((flags & SCRIPT_VERIFY_STRICTENC) != 0 && !IsCompressedOrUncompressedPubKey(vchPubKey)) {
        return set_error(serror, SCRIPT_ERR_PUBKEYTYPE);
    }
    if ((flags & SCRIPT_VERIFY_WITNESS_PUBKEYTYPE) != 0 && sigversion == SIGVERSION_WITNESS_V0 && !IsCompressedPubKey(vchPubKey)) {
        return set_error(serror, SCRIPT_ERR_WITNESS_PUBKEYTYPE);
    }
    return true;
}

static bool CheckSchnorrSigFormat(const valtype& vchSig, ScriptError* serror)
{
    if (vchSig.size() != 64 && vchSig.size() != 65) {
        return set_error(serror, SCRIPT_ERR_SCHNORR_SIG_SIZE);
    }
    if (vchSig.size() == 65) {
        const uint8_t hashType = vchSig.back();
        const uint8_t baseType = hashType & (~SIGHASH_ANYONECANPAY);
        if (hashType == SIGHASH_DEFAULT ||
            (hashType & ~(0x03 | SIGHASH_ANYONECANPAY)) != 0 ||
            (baseType != SIGHASH_ALL && baseType != SIGHASH_NONE && baseType != SIGHASH_SINGLE)) {
            return set_error(serror, SCRIPT_ERR_SCHNORR_SIG_HASHTYPE);
        }
    }
    return true;
}

static bool EvalChecksigTapscript(const BaseSignatureChecker& checker, const valtype& vchSig, const valtype& vchPubKey, const CScript& scriptCode, unsigned int flags, int64_t& nValidationWeightBudget, bool& fSuccess, ScriptError* serror)
{
    if (vchPubKey.empty()) {
        return set_error(serror, SCRIPT_ERR_TAPSCRIPT_EMPTY_PUBKEY);
    }
    const bool sigNonZero = !vchSig.empty();
    if (sigNonZero && nValidationWeightBudget >= 0) {
        nValidationWeightBudget -= 50;
        if (nValidationWeightBudget < 0) {
            return set_error(serror, SCRIPT_ERR_TAPSCRIPT_VALIDATION_WEIGHT);
        }
    }
    if (vchPubKey.size() == 32) {
        if (sigNonZero) {
            if (!CheckSchnorrSigFormat(vchSig, serror)) {
                return false;
            }
            if (!checker.CheckSig(vchSig, vchPubKey, scriptCode, SIGVERSION_TAPSCRIPT, flags)) {
                return set_error(serror, SCRIPT_ERR_SCHNORR_SIG);
            }
        }
        fSuccess = sigNonZero;
        return true;
    }
    if (vchPubKey.size() == 33 || vchPubKey.size() == 65) {
        // KristaTech MESCAL Tapscript ECDSA extension
        if (!CheckSignatureEncoding(vchSig, flags, serror) || !CheckPubKeyEncoding(vchPubKey, flags, SIGVERSION_TAPSCRIPT, serror)) {
            return false;
        }
        if (sigNonZero && !IsDefinedHashtypeSignature(vchSig)) {
            return set_error(serror, SCRIPT_ERR_SIG_HASHTYPE);
        }
        fSuccess = checker.CheckSig(vchSig, vchPubKey, scriptCode, SIGVERSION_TAPSCRIPT, flags);
        if (sigNonZero && !fSuccess) {
            return set_error(serror, SCRIPT_ERR_SIG_NULLFAIL);
        }
        return true;
    }
    if (flags & SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_PUBKEYTYPE) {
        return set_error(serror, SCRIPT_ERR_DISCOURAGE_UPGRADABLE_PUBKEYTYPE);
    }
    fSuccess = sigNonZero;
    return true;
}

bool static CheckMinimalPush(const valtype& data, opcodetype opcode) {
    if (data.size() == 0) {
        // Could have used OP_0.
        return opcode == OP_0;
    } else if (data.size() == 1 && data[0] >= 1 && data[0] <= 16) {
        // Could have used OP_1 .. OP_16.
        return opcode == OP_1 + (data[0] - 1);
    } else if (data.size() == 1 && data[0] == 0x81) {
        // Could have used OP_1NEGATE.
        return opcode == OP_1NEGATE;
    } else if (data.size() <= 75) {
        // Could have used a direct push (opcode indicating number of bytes pushed + those bytes).
        return opcode == data.size();
    } else if (data.size() <= 255) {
        // Could have used OP_PUSHDATA.
        return opcode == OP_PUSHDATA1;
    } else if (data.size() <= 65535) {
        // Could have used OP_PUSHDATA2.
        return opcode == OP_PUSHDATA2;
    }
    return true;
}

bool EvalScript(std::vector<std::vector<unsigned char> >& stack, const CScript& script, unsigned int flags, const BaseSignatureChecker& checker, SigVersion sigversion, ScriptError* serror, int64_t nValidationWeightBudget)
{
    static const CScriptNum bnZero(0);
    static const CScriptNum bnOne(1);
    static const CScriptNum bnFalse(0);
    static const CScriptNum bnTrue(1);
    static const valtype vchFalse(0);
    static const valtype vchZero(0);
    static const valtype vchTrue(1, 1);

    CScript::const_iterator pc = script.begin();
    CScript::const_iterator pend = script.end();
    CScript::const_iterator pbegincodehash = script.begin();
    opcodetype opcode;
    valtype vchPushValue;
    ConditionStack vfExec;
    std::vector<valtype> altstack;
    set_error(serror, SCRIPT_ERR_UNKNOWN_ERROR);
    if (sigversion != SIGVERSION_TAPSCRIPT && script.size() > MAX_SCRIPT_SIZE)
        return set_error(serror, SCRIPT_ERR_SCRIPT_SIZE);
    int nOpCount = 0;
    uint32_t opcode_pos = 0;
    bool fRequireMinimal = (flags & SCRIPT_VERIFY_MINIMALDATA) != 0;

    try
    {
        while (pc < pend)
        {
            bool fExec = vfExec.all_true();

            //
            // Read instruction
            //
            if (!script.GetOp(pc, opcode, vchPushValue))
                return set_error(serror, SCRIPT_ERR_BAD_OPCODE);
            if (vchPushValue.size() > MAX_SCRIPT_ELEMENT_SIZE)
                return set_error(serror, SCRIPT_ERR_PUSH_SIZE);

            // Note how OP_RESERVED does not count towards the opcode limit (and Tapscript has no 201 opcode cap).
            if (sigversion != SIGVERSION_TAPSCRIPT && opcode > OP_16 && ++nOpCount > MAX_OPS_PER_SCRIPT)
                return set_error(serror, SCRIPT_ERR_OP_COUNT);

            if (opcode == OP_CAT ||
                opcode == OP_SUBSTR ||
                opcode == OP_LEFT ||
                opcode == OP_RIGHT ||
                opcode == OP_INVERT ||
                opcode == OP_AND ||
                opcode == OP_OR ||
                opcode == OP_XOR ||
                opcode == OP_2MUL ||
                opcode == OP_2DIV ||
                opcode == OP_MUL ||
                opcode == OP_DIV ||
                opcode == OP_MOD ||
                opcode == OP_LSHIFT ||
                opcode == OP_RSHIFT ||
                opcode == OP_MLOAD ||
                opcode == OP_MSTORE ||
                opcode == OP_SLOAD ||
                opcode == OP_SSTORE ||
                opcode == OP_PUBLISH ||
                opcode == OP_RUN ||
                opcode == OP_UPDATE_STATUS)
                return set_error(serror, SCRIPT_ERR_DISABLED_OPCODE); // Disabled opcodes.

            if (fExec && 0 <= opcode && opcode <= OP_PUSHDATA4) {
                if (fRequireMinimal && !CheckMinimalPush(vchPushValue, opcode)) {
                    return set_error(serror, SCRIPT_ERR_MINIMALDATA);
                }
                stack.push_back(vchPushValue);
            } else if (fExec || (OP_IF <= opcode && opcode <= OP_ENDIF))
            switch (opcode)
            {
                //
                // Push value
                //
                case OP_1NEGATE:
                case OP_1:
                case OP_2:
                case OP_3:
                case OP_4:
                case OP_5:
                case OP_6:
                case OP_7:
                case OP_8:
                case OP_9:
                case OP_10:
                case OP_11:
                case OP_12:
                case OP_13:
                case OP_14:
                case OP_15:
                case OP_16:
                {
                    // ( -- value)
                    CScriptNum bn((int)opcode - (int)(OP_1 - 1));
                    stack.push_back(bn.getvch());
                    // The result of these opcodes should always be the minimal way to push the data
                    // they push, so no need for a CheckMinimalPush here.
                }
                break;


                //
                // Control
                //
                case OP_NOP:
                    break;

                case OP_CHECKLOCKTIMEVERIFY:
                {
                    if (!(flags & SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY)) {
                        // not enabled; treat as a NOP2
                        if (flags & SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS) {
                            return set_error(serror, SCRIPT_ERR_DISCOURAGE_UPGRADABLE_NOPS);
                        }
                        break;
                    }

                    if (stack.size() < 1)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);

                    // CLTV will only be verified if it is a supermajority.
                    // Otherwise it will be ignored and transaction will be treated as normal.

                    // Note that elsewhere numeric opcodes are limited to
                    // operands in the range -2**31+1 to 2**31-1, however it is
                    // legal for opcodes to produce results exceeding that
                    // range. This limitation is implemented by CScriptNum's
                    // default 4-byte limit.
                    //
                    // If we kept to that limit we'd have a year 2038 problem,
                    // even though the nLockTime field in transactions
                    // themselves is uint32 which only becomes meaningless
                    // after the year 2106.
                    //
                    // Thus as a special case we tell CScriptNum to accept up
                    // to 5-byte bignums, which are good until 2**39-1, well
                    // beyond the 2**32-1 limit of the nLockTime field itself.
                    const CScriptNum nLockTime(stacktop(-1), fRequireMinimal, 5);

                    // In the rare event that the argument may be < 0 due to
                    // some arithmetic being done first, you can always use
                    // 0 MAX CHECKLOCKTIMEVERIFY.
                    if (nLockTime < 0)
                        return set_error(serror, SCRIPT_ERR_NEGATIVE_LOCKTIME);

                    // Actually compare the specified lock time with the transaction.
                    if (!checker.CheckLockTime(nLockTime))
                        return set_error(serror, SCRIPT_ERR_UNSATISFIED_LOCKTIME);

                    break;
                }

                case OP_CHECKSEQUENCEVERIFY:
                {
                    if (!(flags & SCRIPT_VERIFY_CHECKSEQUENCEVERIFY)) {
                        if (flags & SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS) {
                            return set_error(serror, SCRIPT_ERR_DISCOURAGE_UPGRADABLE_NOPS);
                        }
                        break;
                    }

                    if (stack.size() < 1)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);

                    // nSequence, like nLockTime, is a 32-bit unsigned integer
                    // field. See the comment in CHECKLOCKTIMEVERIFY regarding
                    // 5-byte numeric operands.
                    const CScriptNum nSequence(stacktop(-1), fRequireMinimal, 5);

                    // In the rare event that the argument may be < 0 due to
                    // some arithmetic being done first, you can always use
                    // 0 MAX CHECKSEQUENCEVERIFY.
                    if (nSequence < 0)
                        return set_error(serror, SCRIPT_ERR_NEGATIVE_LOCKTIME);

                    // To provide for future soft-fork extensibility, if the
                    // operand has the disabled lock-time flag set,
                    // CHECKSEQUENCEVERIFY behaves as a NOP.
                    if ((nSequence & CTxIn::SEQUENCE_LOCKTIME_DISABLE_FLAG) != 0)
                        break;

                    // Compare the specified sequence number with the input.
                    if (!checker.CheckSequence(nSequence))
                        return set_error(serror, SCRIPT_ERR_UNSATISFIED_LOCKTIME);

                    break;
                }

                case OP_CHECKTEMPLATEVERIFY:
                {
                    if (!(flags & SCRIPT_VERIFY_CHECKTEMPLATEVERIFY)) {
                        if (flags & SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS) {
                            return set_error(serror, SCRIPT_ERR_DISCOURAGE_UPGRADABLE_NOPS);
                        }
                        break;
                    }

                    if (stack.size() < 1) {
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    }

                    const valtype& vchHash = stacktop(-1);
                    if (vchHash.size() != 32) {
                        if (flags & SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS) {
                            return set_error(serror, SCRIPT_ERR_DISCOURAGE_UPGRADABLE_NOPS);
                        }
                        break;
                    }

                    if (!checker.CheckTemplateVerifyHash(vchHash)) {
                        return set_error(serror, SCRIPT_ERR_TEMPLATE_MISMATCH);
                    }

                    break;
                }

                case OP_NOP1: case OP_NOP5: case OP_NOP6: 
                case OP_NOP7: case OP_NOP8: case OP_NOP9: case OP_NOP10:
                {
                    if (flags & SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS)
                        return set_error(serror, SCRIPT_ERR_DISCOURAGE_UPGRADABLE_NOPS);
                }
                break;

                case OP_IF:
                case OP_NOTIF:
                {
                    // <expression> if [statements] [else [statements]] endif
                    bool fValue = false;
                    if (fExec)
                    {
                        if (stack.size() < 1)
                            return set_error(serror, SCRIPT_ERR_UNBALANCED_CONDITIONAL);
                        valtype& vch = stacktop(-1);
                        if (sigversion == SIGVERSION_TAPSCRIPT) {
                            if (vch.size() > 1 || (vch.size() == 1 && vch[0] != 1)) {
                                return set_error(serror, SCRIPT_ERR_TAPSCRIPT_MINIMALIF);
                            }
                        } else if (sigversion == SIGVERSION_WITNESS_V0 && (flags & SCRIPT_VERIFY_MINIMALIF)) {
                            if (vch.size() > 1 || (vch.size() == 1 && vch[0] != 1)) {
                                return set_error(serror, SCRIPT_ERR_MINIMALIF);
                            }
                        }
                        fValue = CastToBool(vch);
                        if (opcode == OP_NOTIF)
                            fValue = !fValue;
                        popstack(stack);
                    }
                    vfExec.push_back(fValue);
                }
                break;

                case OP_ELSE:
                {
                    if (vfExec.empty())
                        return set_error(serror, SCRIPT_ERR_UNBALANCED_CONDITIONAL);
                    vfExec.toggle_top();
                }
                break;

                case OP_ENDIF:
                {
                    if (vfExec.empty())
                        return set_error(serror, SCRIPT_ERR_UNBALANCED_CONDITIONAL);
                    vfExec.pop_back();
                }
                break;

                case OP_VERIFY:
                {
                    // (true -- ) or
                    // (false -- false) and return
                    if (stack.size() < 1)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    bool fValue = CastToBool(stacktop(-1));
                    if (fValue)
                        popstack(stack);
                    else
                        return set_error(serror, SCRIPT_ERR_VERIFY);
                }
                break;

                case OP_RETURN:
                {
                    return set_error(serror, SCRIPT_ERR_OP_RETURN);
                }
                break;


                //
                // Stack ops
                //
                case OP_TOALTSTACK:
                {
                    if (stack.size() < 1)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    altstack.push_back(stacktop(-1));
                    popstack(stack);
                }
                break;

                case OP_FROMALTSTACK:
                {
                    if (altstack.size() < 1)
                        return set_error(serror, SCRIPT_ERR_INVALID_ALTSTACK_OPERATION);
                    stack.push_back(altstacktop(-1));
                    popstack(altstack);
                }
                break;

                case OP_2DROP:
                {
                    // (x1 x2 -- )
                    if (stack.size() < 2)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    popstack(stack);
                    popstack(stack);
                }
                break;

                case OP_2DUP:
                {
                    // (x1 x2 -- x1 x2 x1 x2)
                    if (stack.size() < 2)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    valtype vch1 = stacktop(-2);
                    valtype vch2 = stacktop(-1);
                    stack.push_back(vch1);
                    stack.push_back(vch2);
                }
                break;

                case OP_3DUP:
                {
                    // (x1 x2 x3 -- x1 x2 x3 x1 x2 x3)
                    if (stack.size() < 3)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    valtype vch1 = stacktop(-3);
                    valtype vch2 = stacktop(-2);
                    valtype vch3 = stacktop(-1);
                    stack.push_back(vch1);
                    stack.push_back(vch2);
                    stack.push_back(vch3);
                }
                break;

                case OP_2OVER:
                {
                    // (x1 x2 x3 x4 -- x1 x2 x3 x4 x1 x2)
                    if (stack.size() < 4)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    valtype vch1 = stacktop(-4);
                    valtype vch2 = stacktop(-3);
                    stack.push_back(vch1);
                    stack.push_back(vch2);
                }
                break;

                case OP_2ROT:
                {
                    // (x1 x2 x3 x4 x5 x6 -- x3 x4 x5 x6 x1 x2)
                    if (stack.size() < 6)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    valtype vch1 = stacktop(-6);
                    valtype vch2 = stacktop(-5);
                    stack.erase(stack.end()-6, stack.end()-4);
                    stack.push_back(vch1);
                    stack.push_back(vch2);
                }
                break;

                case OP_2SWAP:
                {
                    // (x1 x2 x3 x4 -- x3 x4 x1 x2)
                    if (stack.size() < 4)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    swap(stacktop(-4), stacktop(-2));
                    swap(stacktop(-3), stacktop(-1));
                }
                break;

                case OP_IFDUP:
                {
                    // (x - 0 | x x)
                    if (stack.size() < 1)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    valtype vch = stacktop(-1);
                    if (CastToBool(vch))
                        stack.push_back(vch);
                }
                break;

                case OP_DEPTH:
                {
                    // -- stacksize
                    CScriptNum bn(stack.size());
                    stack.push_back(bn.getvch());
                }
                break;

                case OP_DROP:
                {
                    // (x -- )
                    if (stack.size() < 1)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    popstack(stack);
                }
                break;

                case OP_DUP:
                {
                    // (x -- x x)
                    if (stack.size() < 1)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    valtype vch = stacktop(-1);
                    stack.push_back(vch);
                }
                break;

                case OP_NIP:
                {
                    // (x1 x2 -- x2)
                    if (stack.size() < 2)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    stack.erase(stack.end() - 2);
                }
                break;

                case OP_OVER:
                {
                    // (x1 x2 -- x1 x2 x1)
                    if (stack.size() < 2)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    valtype vch = stacktop(-2);
                    stack.push_back(vch);
                }
                break;

                case OP_PICK:
                case OP_ROLL:
                {
                    // (xn ... x2 x1 x0 n - xn ... x2 x1 x0 xn)
                    // (xn ... x2 x1 x0 n - ... x2 x1 x0 xn)
                    if (stack.size() < 2)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    int n = CScriptNum(stacktop(-1), fRequireMinimal).getint();
                    popstack(stack);
                    if (n < 0 || n >= (int)stack.size())
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    valtype vch = stacktop(-n-1);
                    if (opcode == OP_ROLL)
                        stack.erase(stack.end()-n-1);
                    stack.push_back(vch);
                }
                break;

                case OP_ROT:
                {
                    // (x1 x2 x3 -- x2 x3 x1)
                    //  x2 x1 x3  after first swap
                    //  x2 x3 x1  after second swap
                    if (stack.size() < 3)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    swap(stacktop(-3), stacktop(-2));
                    swap(stacktop(-2), stacktop(-1));
                }
                break;

                case OP_SWAP:
                {
                    // (x1 x2 -- x2 x1)
                    if (stack.size() < 2)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    swap(stacktop(-2), stacktop(-1));
                }
                break;

                case OP_TUCK:
                {
                    // (x1 x2 -- x2 x1 x2)
                    if (stack.size() < 2)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    valtype vch = stacktop(-1);
                    stack.insert(stack.end()-2, vch);
                }
                break;


                case OP_SIZE:
                {
                    // (in -- in size)
                    if (stack.size() < 1)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    CScriptNum bn(stacktop(-1).size());
                    stack.push_back(bn.getvch());
                }
                break;


                //
                // Bitwise logic
                //
                case OP_EQUAL:
                case OP_EQUALVERIFY:
                //case OP_NOTEQUAL: // use OP_NUMNOTEQUAL
                {
                    // (x1 x2 - bool)
                    if (stack.size() < 2)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    valtype& vch1 = stacktop(-2);
                    valtype& vch2 = stacktop(-1);
                    bool fEqual = (vch1 == vch2);
                    // OP_NOTEQUAL is disabled because it would be too easy to say
                    // something like n != 1 and have some wiseguy pass in 1 with extra
                    // zero bytes after it (numerically, 0x01 == 0x0001 == 0x000001)
                    //if (opcode == OP_NOTEQUAL)
                    //    fEqual = !fEqual;
                    popstack(stack);
                    popstack(stack);
                    stack.push_back(fEqual ? vchTrue : vchFalse);
                    if (opcode == OP_EQUALVERIFY)
                    {
                        if (fEqual)
                            popstack(stack);
                        else
                            return set_error(serror, SCRIPT_ERR_EQUALVERIFY);
                    }
                }
                break;


                //
                // Numeric
                //
                case OP_1ADD:
                case OP_1SUB:
                case OP_NEGATE:
                case OP_ABS:
                case OP_NOT:
                case OP_0NOTEQUAL:
                {
                    // (in -- out)
                    if (stack.size() < 1)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    CScriptNum bn(stacktop(-1), fRequireMinimal);
                    switch (opcode)
                    {
                    case OP_1ADD:       bn += bnOne; break;
                    case OP_1SUB:       bn -= bnOne; break;
                    case OP_NEGATE:     bn = -bn; break;
                    case OP_ABS:        if (bn < bnZero) bn = -bn; break;
                    case OP_NOT:        bn = (bn == bnZero); break;
                    case OP_0NOTEQUAL:  bn = (bn != bnZero); break;
                    default:            assert(!"invalid opcode"); break;
                    }
                    popstack(stack);
                    stack.push_back(bn.getvch());
                }
                break;

                case OP_ADD:
                case OP_SUB:
                case OP_BOOLAND:
                case OP_BOOLOR:
                case OP_NUMEQUAL:
                case OP_NUMEQUALVERIFY:
                case OP_NUMNOTEQUAL:
                case OP_LESSTHAN:
                case OP_GREATERTHAN:
                case OP_LESSTHANOREQUAL:
                case OP_GREATERTHANOREQUAL:
                case OP_MIN:
                case OP_MAX:
                {
                    // (x1 x2 -- out)
                    if (stack.size() < 2)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    CScriptNum bn1(stacktop(-2), fRequireMinimal);
                    CScriptNum bn2(stacktop(-1), fRequireMinimal);
                    CScriptNum bn(0);
                    switch (opcode)
                    {
                    case OP_ADD:
                        bn = bn1 + bn2;
                        break;

                    case OP_SUB:
                        bn = bn1 - bn2;
                        break;

                    case OP_BOOLAND:             bn = (bn1 != bnZero && bn2 != bnZero); break;
                    case OP_BOOLOR:              bn = (bn1 != bnZero || bn2 != bnZero); break;
                    case OP_NUMEQUAL:            bn = (bn1 == bn2); break;
                    case OP_NUMEQUALVERIFY:      bn = (bn1 == bn2); break;
                    case OP_NUMNOTEQUAL:         bn = (bn1 != bn2); break;
                    case OP_LESSTHAN:            bn = (bn1 < bn2); break;
                    case OP_GREATERTHAN:         bn = (bn1 > bn2); break;
                    case OP_LESSTHANOREQUAL:     bn = (bn1 <= bn2); break;
                    case OP_GREATERTHANOREQUAL:  bn = (bn1 >= bn2); break;
                    case OP_MIN:                 bn = (bn1 < bn2 ? bn1 : bn2); break;
                    case OP_MAX:                 bn = (bn1 > bn2 ? bn1 : bn2); break;
                    default:                     assert(!"invalid opcode"); break;
                    }
                    popstack(stack);
                    popstack(stack);
                    stack.push_back(bn.getvch());

                    if (opcode == OP_NUMEQUALVERIFY)
                    {
                        if (CastToBool(stacktop(-1)))
                            popstack(stack);
                        else
                            return set_error(serror, SCRIPT_ERR_NUMEQUALVERIFY);
                    }
                }
                break;

                case OP_WITHIN:
                {
                    // (x min max -- out)
                    if (stack.size() < 3)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    CScriptNum bn1(stacktop(-3), fRequireMinimal);
                    CScriptNum bn2(stacktop(-2), fRequireMinimal);
                    CScriptNum bn3(stacktop(-1), fRequireMinimal);
                    bool fValue = (bn2 <= bn1 && bn1 < bn3);
                    popstack(stack);
                    popstack(stack);
                    popstack(stack);
                    stack.push_back(fValue ? vchTrue : vchFalse);
                }
                break;


                //
                // Crypto
                //
                case OP_RIPEMD160:
                case OP_SHA1:
                case OP_SHA256:
                case OP_HASH160:
                case OP_HASH256:
                {
                    // (in -- hash)
                    if (stack.size() < 1)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    valtype& vch = stacktop(-1);
                    valtype vchHash((opcode == OP_RIPEMD160 || opcode == OP_SHA1 || opcode == OP_HASH160) ? 20 : 32);
                    if (opcode == OP_RIPEMD160)
                        CRIPEMD160().Write(vch.data(), vch.size()).Finalize(vchHash.data());
                    else if (opcode == OP_SHA1)
                        CSHA1().Write(vch.data(), vch.size()).Finalize(vchHash.data());
                    else if (opcode == OP_SHA256)
                        CSHA256().Write(vch.data(), vch.size()).Finalize(vchHash.data());
                    else if (opcode == OP_HASH160)
                        CHash160().Write(vch.data(), vch.size()).Finalize(vchHash.data());
                    else if (opcode == OP_HASH256)
                        CHash256().Write(vch.data(), vch.size()).Finalize(vchHash.data());
                    popstack(stack);
                    stack.push_back(vchHash);
                }
                break;

                case OP_CODESEPARATOR:
                {
                    if (sigversion == SIGVERSION_BASE && (flags & SCRIPT_VERIFY_CONST_SCRIPTCODE)) {
                        return set_error(serror, SCRIPT_ERR_OP_CODESEPARATOR);
                    }
                    // Hash starts after the code separator
                    pbegincodehash = pc;
                    if (sigversion == SIGVERSION_TAPSCRIPT) {
                        checker.SetCodesepPos(opcode_pos);
                    }
                }
                break;

                case OP_CHECKSIG:
                case OP_CHECKSIGVERIFY:
                {
                    // (sig pubkey -- bool)
                    if (stack.size() < 2)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);

                    valtype& vchSig    = stacktop(-2);
                    valtype& vchPubKey = stacktop(-1);

                    bool fSuccess = false;
                    if (sigversion == SIGVERSION_TAPSCRIPT) {
                        static const CScript emptyScriptCode;
                        if (!EvalChecksigTapscript(checker, vchSig, vchPubKey, emptyScriptCode, flags, nValidationWeightBudget, fSuccess, serror)) {
                            return false;
                        }
                    } else {
                        // Subset of script starting at the most recent codeseparator
                        CScript scriptCode(pbegincodehash, pend);

                        // Drop the signature, since there's no way for a signature to sign itself
                        if (sigversion == SIGVERSION_BASE) {
                            int nFound = scriptCode.FindAndDelete(CScript(vchSig));
                            if (nFound > 0 && (flags & SCRIPT_VERIFY_CONST_SCRIPTCODE)) {
                                return set_error(serror, SCRIPT_ERR_SIG_FINDANDDELETE);
                            }
                        }

                        if (!CheckSignatureEncoding(vchSig, flags, serror) || !CheckPubKeyEncoding(vchPubKey, flags, sigversion, serror)) {
                            //serror is set
                            return false;
                        }
                        fSuccess = checker.CheckSig(vchSig, vchPubKey, scriptCode, sigversion, flags);
                        if (!fSuccess && (flags & SCRIPT_VERIFY_NULLFAIL) && !vchSig.empty()) {
                            return set_error(serror, SCRIPT_ERR_SIG_NULLFAIL);
                        }
                    }

                    popstack(stack);
                    popstack(stack);
                    stack.push_back(fSuccess ? vchTrue : vchFalse);
                    if (opcode == OP_CHECKSIGVERIFY)
                    {
                        if (fSuccess)
                            popstack(stack);
                        else
                            return set_error(serror, SCRIPT_ERR_CHECKSIGVERIFY);
                    }
                }
                break;

                case OP_CHECKSIGADD:
                {
                    if (sigversion != SIGVERSION_TAPSCRIPT)
                        return set_error(serror, SCRIPT_ERR_BAD_OPCODE);
                    if (stack.size() < 3)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);

                    valtype& vchSig    = stacktop(-3);
                    CScriptNum nNum(stacktop(-2), fRequireMinimal);
                    valtype& vchPubKey = stacktop(-1);

                    static const CScript emptyScriptCode;
                    bool fSuccess = false;
                    if (!EvalChecksigTapscript(checker, vchSig, vchPubKey, emptyScriptCode, flags, nValidationWeightBudget, fSuccess, serror)) {
                        return false;
                    }

                    nNum += fSuccess ? bnOne : bnZero;

                    popstack(stack);
                    popstack(stack);
                    popstack(stack);
                    stack.push_back(nNum.getvch());
                }
                break;

                case OP_CHECKMULTISIG:
                case OP_CHECKMULTISIGVERIFY:
                {
                    if (sigversion == SIGVERSION_TAPSCRIPT)
                        return set_error(serror, SCRIPT_ERR_TAPSCRIPT_CHECKMULTISIG);
                    // ([sig ...] num_of_signatures [pubkey ...] num_of_pubkeys -- bool)

                    int i = 1;
                    if ((int)stack.size() < i)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);

                    int nKeysCount = CScriptNum(stacktop(-i), fRequireMinimal).getint();
                    if (nKeysCount < 0 || nKeysCount > MAX_PUBKEYS_PER_MULTISIG)
                        return set_error(serror, SCRIPT_ERR_PUBKEY_COUNT);
                    nOpCount += nKeysCount;
                    if (nOpCount > MAX_OPS_PER_SCRIPT)
                        return set_error(serror, SCRIPT_ERR_OP_COUNT);
                    int ikey = ++i;
                    // ikey2 is the position of last non-signature item in the stack. Top stack item = 1.
                    // With SCRIPT_VERIFY_NULLFAIL, this is used for cleanup if operation fails.
                    int ikey2 = nKeysCount + 2;
                    i += nKeysCount;
                    if ((int)stack.size() < i)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);

                    int nSigsCount = CScriptNum(stacktop(-i), fRequireMinimal).getint();
                    if (nSigsCount < 0 || nSigsCount > nKeysCount)
                        return set_error(serror, SCRIPT_ERR_SIG_COUNT);
                    int isig = ++i;
                    i += nSigsCount;
                    if ((int)stack.size() < i)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);

                    // Subset of script starting at the most recent codeseparator
                    CScript scriptCode(pbegincodehash, pend);

                    // Drop the signatures, since there's no way for a signature to sign itself
                    for (int k = 0; k < nSigsCount; k++)
                    {
                        valtype& vchSig = stacktop(-isig-k);
                        if (sigversion == SIGVERSION_BASE) {
                            int nFound = scriptCode.FindAndDelete(CScript(vchSig));
                            if (nFound > 0 && (flags & SCRIPT_VERIFY_CONST_SCRIPTCODE)) {
                                return set_error(serror, SCRIPT_ERR_SIG_FINDANDDELETE);
                            }
                        }
                    }

                    bool fSuccess = true;
                    while (fSuccess && nSigsCount > 0)
                    {
                        valtype& vchSig    = stacktop(-isig);
                        valtype& vchPubKey = stacktop(-ikey);

                        // Note how this makes the exact order of pubkey/signature evaluation
                        // distinguishable by CHECKMULTISIG NOT if the STRICTENC flag is set.
                        // See the script_(in)valid tests for details.
                        if (!CheckSignatureEncoding(vchSig, flags, serror) || !CheckPubKeyEncoding(vchPubKey, flags, sigversion, serror)) {
                            // serror is set
                            return false;
                        }

                        // Check signature
                        bool fOk = checker.CheckSig(vchSig, vchPubKey, scriptCode, sigversion);

                        if (fOk) {
                            isig++;
                            nSigsCount--;
                        }
                        ikey++;
                        nKeysCount--;

                        // If there are more signatures left than keys left,
                        // then too many signatures have failed. Exit early,
                        // without checking any further signatures.
                        if (nSigsCount > nKeysCount)
                            fSuccess = false;
                    }

                    // Clean up stack of actual arguments
                    while (i-- > 1) {
                        // If the operation failed, we require that all signatures must be empty vector
                        if (!fSuccess && (flags & SCRIPT_VERIFY_NULLFAIL) && !ikey2 && stacktop(-1).size())
                            return set_error(serror, SCRIPT_ERR_SIG_NULLFAIL);
                        if (ikey2 > 0)
                            ikey2--;
                        popstack(stack);
                    }

                    // A bug causes CHECKMULTISIG to consume one extra argument
                    // whose contents were not checked in any way.
                    //
                    // Unfortunately this is a potential source of mutability,
                    // so optionally verify it is exactly equal to zero prior
                    // to removing it from the stack.
                    if (stack.size() < 1)
                        return set_error(serror, SCRIPT_ERR_INVALID_STACK_OPERATION);
                    if ((flags & SCRIPT_VERIFY_NULLDUMMY) && stacktop(-1).size())
                        return set_error(serror, SCRIPT_ERR_SIG_NULLDUMMY);
                    popstack(stack);

                    stack.push_back(fSuccess ? vchTrue : vchFalse);

                    if (opcode == OP_CHECKMULTISIGVERIFY)
                    {
                        if (fSuccess)
                            popstack(stack);
                        else
                            return set_error(serror, SCRIPT_ERR_CHECKMULTISIGVERIFY);
                    }
                }
                break;

                default:
                    return set_error(serror, SCRIPT_ERR_BAD_OPCODE);
            }

            // Size limits
            if (stack.size() + altstack.size() > 1000)
                return set_error(serror, SCRIPT_ERR_STACK_SIZE);

            ++opcode_pos;
        }
    }
    catch (...)
    {
        return set_error(serror, SCRIPT_ERR_UNKNOWN_ERROR);
    }

    if (!vfExec.empty())
        return set_error(serror, SCRIPT_ERR_UNBALANCED_CONDITIONAL);

    return set_success(serror);
}

uint256 ComputeTaggedHash(const std::string& strTag, const unsigned char* pData, size_t nSize)
{
    unsigned char tag_hash[32];
    CSHA256 shaTag;
    if (!strTag.empty()) {
        shaTag.Write((const unsigned char*)strTag.data(), strTag.size());
    }
    shaTag.Finalize(tag_hash);

    CSHA256 sha;
    sha.Write(tag_hash, 32);
    sha.Write(tag_hash, 32);
    if (nSize > 0 && pData != nullptr) {
        sha.Write(pData, nSize);
    }
    unsigned char result_bytes[32];
    sha.Finalize(result_bytes);
    return uint256(std::vector<unsigned char>(result_bytes, result_bytes + 32));
}

uint256 ComputeTapLeafHash(uint8_t leaf_version, const CScript& script)
{
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << leaf_version;
    ss << script;
    const unsigned char* ptr = ss.empty() ? nullptr : reinterpret_cast<const unsigned char*>(&ss[0]);
    return ComputeTaggedHash("TapLeaf", ptr, ss.size());
}

uint256 ComputeTapBranchHash(const uint256& left, const uint256& right)
{
    unsigned char buf[64];
    if (std::memcmp(left.begin(), right.begin(), 32) < 0) {
        std::memcpy(buf, left.begin(), 32);
        std::memcpy(buf + 32, right.begin(), 32);
    } else {
        std::memcpy(buf, right.begin(), 32);
        std::memcpy(buf + 32, left.begin(), 32);
    }
    return ComputeTaggedHash("TapBranch", buf, sizeof(buf));
}

uint256 DeriveTaprootMerkleRoot(const std::vector<unsigned char>& control_block, const uint256& leaf_hash)
{
    uint256 current_hash = leaf_hash;
    if (control_block.size() < 33) {
        return current_hash;
    }
    size_t path_len = (control_block.size() - 33) / 32;
    for (size_t i = 0; i < path_len; ++i) {
        std::vector<unsigned char> sibling_bytes(&control_block[33 + 32 * i], &control_block[33 + 32 * (i + 1)]);
        uint256 sibling(sibling_bytes);
        current_hash = ComputeTapBranchHash(current_hash, sibling);
    }
    return current_hash;
}

namespace {

/**
 * Wrapper that serializes like CTransaction, but with the modifications
 *  required for the signature hash done in-place
 */
class CTransactionSignatureSerializer {
private:
    const CTransaction &txTo;  //! reference to the spending transaction (the one being serialized)
    const CScript &scriptCode; //! output script being consumed
    const unsigned int nIn;    //! input index of txTo being signed
    const bool fAnyoneCanPay;  //! whether the hashtype has the SIGHASH_ANYONECANPAY flag set
    const bool fHashSingle;    //! whether the hashtype is SIGHASH_SINGLE
    const bool fHashNone;      //! whether the hashtype is SIGHASH_NONE

public:
    CTransactionSignatureSerializer(const CTransaction &txToIn, const CScript &scriptCodeIn, unsigned int nInIn, int nHashTypeIn) :
        txTo(txToIn), scriptCode(scriptCodeIn), nIn(nInIn),
        fAnyoneCanPay(!!(nHashTypeIn & SIGHASH_ANYONECANPAY)),
        fHashSingle((nHashTypeIn & 0x1f) == SIGHASH_SINGLE),
        fHashNone((nHashTypeIn & 0x1f) == SIGHASH_NONE) {}

    /** Serialize the passed scriptCode, skipping OP_CODESEPARATORs */
    template<typename S>
    void SerializeScriptCode(S &s) const {
        CScript::const_iterator it = scriptCode.begin();
        CScript::const_iterator itBegin = it;
        opcodetype opcode;
        unsigned int nCodeSeparators = 0;
        while (scriptCode.GetOp(it, opcode)) {
            if (opcode == OP_CODESEPARATOR)
                nCodeSeparators++;
        }
        ::WriteCompactSize(s, scriptCode.size() - nCodeSeparators);
        it = itBegin;
        while (scriptCode.GetOp(it, opcode)) {
            if (opcode == OP_CODESEPARATOR) {
                s.write((char*)&itBegin[0], it-itBegin-1);
                itBegin = it;
            }
        }
        if (itBegin != scriptCode.end())
            s.write((char*)&itBegin[0], it-itBegin);
    }

    /** Serialize an input of txTo */
    template<typename S>
    void SerializeInput(S &s, unsigned int nInput) const {
        // In case of SIGHASH_ANYONECANPAY, only the input being signed is serialized
        if (fAnyoneCanPay)
            nInput = nIn;
        // Serialize the prevout
        ::Serialize(s, txTo.vin[nInput].prevout);
        // Serialize the script
        if (nInput != nIn)
            // Blank out other inputs' signatures
            ::Serialize(s, CScriptBase());
        else
            SerializeScriptCode(s);
        // Serialize the nSequence
        if (nInput != nIn && (fHashSingle || fHashNone))
            // let the others update at will
            ::Serialize(s, (int)0);
        else
            ::Serialize(s, txTo.vin[nInput].nSequence);
    }

    /** Serialize an output of txTo */
    template<typename S>
    void SerializeOutput(S &s, unsigned int nOutput) const {
        if (fHashSingle && nOutput != nIn)
            // Do not lock-in the txout payee at other indices as txin
            ::Serialize(s, CTxOut());
        else
            ::Serialize(s, txTo.vout[nOutput]);
    }

    /** Serialize txTo */
    template<typename S>
    void Serialize(S &s) const {
        // Serialize nVersion
        ::Serialize(s, txTo.nVersion);
        // Serialize vin
        unsigned int nInputs = fAnyoneCanPay ? 1 : txTo.vin.size();
        ::WriteCompactSize(s, nInputs);
        for (unsigned int nInput = 0; nInput < nInputs; nInput++)
            SerializeInput(s, nInput);
        // Serialize vout
        unsigned int nOutputs = fHashNone ? 0 : (fHashSingle ? nIn+1 : txTo.vout.size());
        ::WriteCompactSize(s, nOutputs);
        for (unsigned int nOutput = 0; nOutput < nOutputs; nOutput++)
            SerializeOutput(s, nOutput);
        // Serialize nLockTime
        ::Serialize(s, txTo.nLockTime);
    }
};

static void WriteLE32(unsigned char* ptr, uint32_t val) {
    ptr[0] = val & 0xff;
    ptr[1] = (val >> 8) & 0xff;
    ptr[2] = (val >> 16) & 0xff;
    ptr[3] = (val >> 24) & 0xff;
}

static void WriteLE64(unsigned char* ptr, uint64_t val) {
    ptr[0] = val & 0xff;
    ptr[1] = (val >> 8) & 0xff;
    ptr[2] = (val >> 16) & 0xff;
    ptr[3] = (val >> 24) & 0xff;
    ptr[4] = (val >> 32) & 0xff;
    ptr[5] = (val >> 40) & 0xff;
    ptr[6] = (val >> 48) & 0xff;
    ptr[7] = (val >> 56) & 0xff;
}

static uint256 GetPrevoutsSHA256(const CTransaction& tx) {
    CSHA256 ss;
    for (const auto& vin : tx.vin) {
        ss.Write(vin.prevout.hash.begin(), 32);
        unsigned char n[4];
        WriteLE32(n, vin.prevout.n);
        ss.Write(n, 4);
    }
    unsigned char h_bytes[32];
    ss.Finalize(h_bytes);
    return uint256(std::vector<unsigned char>(h_bytes, h_bytes + 32));
}

static uint256 GetSequencesSHA256(const CTransaction& tx) {
    CSHA256 ss;
    for (const auto& vin : tx.vin) {
        unsigned char n[4];
        WriteLE32(n, vin.nSequence);
        ss.Write(n, 4);
    }
    unsigned char h_bytes[32];
    ss.Finalize(h_bytes);
    return uint256(std::vector<unsigned char>(h_bytes, h_bytes + 32));
}

static uint256 GetScriptSigsSHA256(const CTransaction& tx, bool& fHasNonEmptyOut) {
    fHasNonEmptyOut = false;
    for (const auto& vin : tx.vin) {
        if (!vin.scriptSig.empty()) {
            fHasNonEmptyOut = true;
            break;
        }
    }
    if (!fHasNonEmptyOut) {
        return uint256();
    }
    CSHA256 ss;
    for (const auto& vin : tx.vin) {
        CDataStream stream(SER_NETWORK, PROTOCOL_VERSION);
        stream << static_cast<const CScriptBase&>(vin.scriptSig);
        if (stream.size() > 0) {
            ss.Write((const unsigned char*)&stream[0], stream.size());
        }
    }
    unsigned char h_bytes[32];
    ss.Finalize(h_bytes);
    return uint256(std::vector<unsigned char>(h_bytes, h_bytes + 32));
}

static uint256 GetOutputsSHA256(const CTransaction& tx) {
    CSHA256 ss;
    for (const auto& vout : tx.vout) {
        unsigned char amt[8];
        WriteLE64(amt, vout.nValue);
        ss.Write(amt, 8);
        CDataStream stream(SER_NETWORK, PROTOCOL_VERSION);
        stream << static_cast<const CScriptBase&>(vout.scriptPubKey);
        if (stream.size() > 0) {
            ss.Write((const unsigned char*)&stream[0], stream.size());
        }
    }
    unsigned char h_bytes[32];
    ss.Finalize(h_bytes);
    return uint256(std::vector<unsigned char>(h_bytes, h_bytes + 32));
}

static uint256 GetSpentAmountsSHA256(const std::vector<CTxOut>& spent) {
    CSHA256 ss;
    for (const auto& txout : spent) {
        unsigned char amt[8];
        WriteLE64(amt, txout.nValue);
        ss.Write(amt, 8);
    }
    unsigned char h_bytes[32];
    ss.Finalize(h_bytes);
    return uint256(std::vector<unsigned char>(h_bytes, h_bytes + 32));
}

static uint256 GetSpentScriptsSHA256(const std::vector<CTxOut>& spent) {
    CSHA256 ss;
    for (const auto& txout : spent) {
        CDataStream stream(SER_NETWORK, PROTOCOL_VERSION);
        stream << static_cast<const CScriptBase&>(txout.scriptPubKey);
        if (stream.size() > 0) {
            ss.Write((const unsigned char*)&stream[0], stream.size());
        }
    }
    unsigned char h_bytes[32];
    ss.Finalize(h_bytes);
    return uint256(std::vector<unsigned char>(h_bytes, h_bytes + 32));
}

uint256 GetPrevoutHash(const CTransaction& txTo) {
    CHashWriter ss(SER_GETHASH, 0);
    for (unsigned int n = 0; n < txTo.vin.size(); n++) {
        ss << txTo.vin[n].prevout;
    }
    return ss.GetHash();
}

uint256 GetSequenceHash(const CTransaction& txTo) {
    CHashWriter ss(SER_GETHASH, 0);
    for (unsigned int n = 0; n < txTo.vin.size(); n++) {
        ss << txTo.vin[n].nSequence;
    }
    return ss.GetHash();
}

uint256 GetOutputsHash(const CTransaction& txTo) {
    CHashWriter ss(SER_GETHASH, 0);
    for (unsigned int n = 0; n < txTo.vout.size(); n++) {
        ss << txTo.vout[n];
    }
    return ss.GetHash();
}

static bool SignatureHashTaproot(const CTransaction& txTo, unsigned int nIn, int nHashType, SigVersion sigversion, const PrecomputedTransactionData* cache, uint256& hashOut, const uint256* tapleaf_hash = nullptr, uint32_t codesep_pos = 0xffffffff, const uint256* annex_hash = nullptr)
{
    if (nIn >= txTo.vin.size()) {
        return false;
    }

    if (nHashType != SIGHASH_DEFAULT) {
        const int baseType = nHashType & (~SIGHASH_ANYONECANPAY);
        if ((nHashType & ~(0x03 | SIGHASH_ANYONECANPAY)) != 0 ||
            (baseType != SIGHASH_ALL && baseType != SIGHASH_NONE && baseType != SIGHASH_SINGLE)) {
            return false;
        }
    }
    const uint8_t sighash_type = static_cast<uint8_t>(nHashType);

    unsigned char tag_hash[32];
    CSHA256 shaTapSighash;
    shaTapSighash.Write((const unsigned char*)"TapSighash", 10);
    shaTapSighash.Finalize(tag_hash);

    CSHA256 sha;
    sha.Write(tag_hash, 32);
    sha.Write(tag_hash, 32);

    uint8_t epoch = 0;
    sha.Write(&epoch, 1);

    sha.Write(&sighash_type, 1);

    unsigned char buf[4];
    WriteLE32(buf, txTo.nVersion);
    sha.Write(buf, 4);

    WriteLE32(buf, txTo.nLockTime);
    sha.Write(buf, 4);

    const bool anyone_can_pay = (sighash_type & SIGHASH_ANYONECANPAY) != 0;
    const uint8_t output_type = (sighash_type == SIGHASH_DEFAULT)
        ? SIGHASH_ALL
        : (sighash_type & 0x1f);

    if (!anyone_can_pay) {
        uint256 sha_prevouts = cache ? cache->hashPrevoutsSingle : GetPrevoutsSHA256(txTo);
        sha.Write(sha_prevouts.begin(), 32);

        uint256 sha_spent_amounts;
        if (cache && cache->m_spent_outputs_ready && cache->spentOutputs.size() == txTo.vin.size()) {
            sha_spent_amounts = cache->hashSpentAmounts;
        } else {
            return false;
        }
        sha.Write(sha_spent_amounts.begin(), 32);

        uint256 sha_spent_scripts;
        if (cache && cache->m_spent_outputs_ready && cache->spentOutputs.size() == txTo.vin.size()) {
            sha_spent_scripts = cache->hashSpentScripts;
        } else {
            return false;
        }
        sha.Write(sha_spent_scripts.begin(), 32);

        uint256 sha_sequences = cache ? cache->hashSequenceSingle : GetSequencesSHA256(txTo);
        sha.Write(sha_sequences.begin(), 32);
    }

    if (output_type != SIGHASH_NONE && output_type != SIGHASH_SINGLE) {
        uint256 sha_outputs = cache ? cache->hashOutputsSingle : GetOutputsSHA256(txTo);
        sha.Write(sha_outputs.begin(), 32);
    }

    uint8_t spend_type = (sigversion == SIGVERSION_TAPSCRIPT ? 2 : 0) | (annex_hash != nullptr ? 1 : 0);
    sha.Write(&spend_type, 1);

    if (anyone_can_pay) {
        const auto& prevout = txTo.vin[nIn].prevout;
        sha.Write(prevout.hash.begin(), 32);
        WriteLE32(buf, prevout.n);
        sha.Write(buf, 4);

        if (cache && cache->m_spent_outputs_ready && nIn < cache->spentOutputs.size()) {
            const auto& txout = cache->spentOutputs[nIn];
            unsigned char amt[8];
            WriteLE64(amt, txout.nValue);
            sha.Write(amt, 8);

            CDataStream stream(SER_NETWORK, PROTOCOL_VERSION);
            stream << static_cast<const CScriptBase&>(txout.scriptPubKey);
            if (stream.size() > 0) {
                sha.Write((const unsigned char*)&stream[0], stream.size());
            }
        } else {
            return false;
        }

        WriteLE32(buf, txTo.vin[nIn].nSequence);
        sha.Write(buf, 4);
    } else {
        WriteLE32(buf, nIn);
        sha.Write(buf, 4);
    }

    if (annex_hash != nullptr) {
        sha.Write(annex_hash->begin(), 32);
    }

    if (output_type == SIGHASH_SINGLE) {
        if (nIn < txTo.vout.size()) {
            CSHA256 ss_out;
            CDataStream stream(SER_NETWORK, PROTOCOL_VERSION);
            stream << txTo.vout[nIn];
            if (stream.size() > 0) {
                ss_out.Write((const unsigned char*)&stream[0], stream.size());
            }
            unsigned char h_out_bytes[32];
            ss_out.Finalize(h_out_bytes);
            uint256 h_out(std::vector<unsigned char>(h_out_bytes, h_out_bytes + 32));
            sha.Write(h_out.begin(), 32);
        } else {
            return false;
        }
    }

    if (sigversion == SIGVERSION_TAPSCRIPT) {
        if (tapleaf_hash != nullptr) {
            sha.Write(tapleaf_hash->begin(), 32);
        } else {
            return false;
        }
        uint8_t key_version = 0;
        sha.Write(&key_version, 1);

        WriteLE32(buf, codesep_pos);
        sha.Write(buf, 4);
    }

    unsigned char result_bytes[32];
    sha.Finalize(result_bytes);
    hashOut = uint256(std::vector<unsigned char>(result_bytes, result_bytes + 32));
    return true;
}

} // anon namespace

PrecomputedTransactionData::PrecomputedTransactionData(const CTransaction& txTo)
{
    hashPrevouts = GetPrevoutHash(txTo);
    hashSequence = GetSequenceHash(txTo);
    hashOutputs = GetOutputsHash(txTo);
    hashPrevoutsSingle = GetPrevoutsSHA256(txTo);
    hashSequenceSingle = GetSequencesSHA256(txTo);
    hashOutputsSingle = GetOutputsSHA256(txTo);
    hashScriptSigsSingle = GetScriptSigsSHA256(txTo, m_has_scriptsigs);
}

void PrecomputedTransactionData::Init(const CTransaction& tx, std::vector<CTxOut>&& spent_outputs)
{
    m_spent_outputs_ready = true;
    spentOutputs = std::move(spent_outputs);
    hashSpentAmounts = GetSpentAmountsSHA256(spentOutputs);
    hashSpentScripts = GetSpentScriptsSHA256(spentOutputs);
}

uint256 SignatureHash(const CScript& scriptCode, const CTransaction& txTo, unsigned int nIn, int nHashType, const CAmount& amount, SigVersion sigversion, const PrecomputedTransactionData* cache)
{
    if (nIn >= txTo.vin.size()) {
        //  nIn out of range
        return UINT256_ONE;
    }

    if (sigversion == SIGVERSION_WITNESS_V0) {

        uint256 hashPrevouts;
        uint256 hashSequence;
        uint256 hashOutputs;

        if (!(nHashType & SIGHASH_ANYONECANPAY)) {
            hashPrevouts = cache ? cache->hashPrevouts : GetPrevoutHash(txTo);
        }

        if (!(nHashType & SIGHASH_ANYONECANPAY) && (nHashType & 0x1f) != SIGHASH_SINGLE && (nHashType & 0x1f) != SIGHASH_NONE) {
            hashSequence = cache ? cache->hashSequence : GetSequenceHash(txTo);
        }

        if ((nHashType & 0x1f) != SIGHASH_SINGLE && (nHashType & 0x1f) != SIGHASH_NONE) {
            hashOutputs = cache ? cache->hashOutputs : GetOutputsHash(txTo);
        } else if ((nHashType & 0x1f) == SIGHASH_SINGLE && nIn < txTo.vout.size()) {
            CHashWriter ss(SER_GETHASH, 0);
            ss << txTo.vout[nIn];
            hashOutputs = ss.GetHash();
        }

        CHashWriter ss(SER_GETHASH, 0);
        // Version
        ss << txTo.nVersion;
        // Input prevouts/nSequence (none/all, depending on flags)
        ss << hashPrevouts;
        ss << hashSequence;
        // The input being signed (replacing the scriptSig with scriptCode + amount)
        // The prevout may already be contained in hashPrevout, and the nSequence
        // may already be contained in hashSequence.
        ss << txTo.vin[nIn].prevout;
        ss << static_cast<const CScriptBase&>(scriptCode);
        ss << amount;
        ss << txTo.vin[nIn].nSequence;
        // Outputs (none/one/all, depending on flags)
        ss << hashOutputs;
        // Locktime
        ss << txTo.nLockTime;
        // Sighash type
        ss << nHashType;

        return ss.GetHash();
    }

    // Check for invalid use of SIGHASH_SINGLE
    if ((nHashType & 0x1f) == SIGHASH_SINGLE) {
        if (nIn >= txTo.vout.size()) {
            //  nOut out of range
            return UINT256_ONE;
        }
    }

    // Wrapper to serialize only the necessary parts of the transaction being signed
    CTransactionSignatureSerializer txTmp(txTo, scriptCode, nIn, nHashType);

    // Serialize and hash
    CHashWriter ss(SER_GETHASH, 0);
    ss << txTmp << nHashType;
    return ss.GetHash();
}

bool ComputeTaprootSighash(const CTransaction& txTo, unsigned int nIn, int nHashType, SigVersion sigversion, const PrecomputedTransactionData& cache, uint256& hashOut, const uint256* tapleaf_hash, uint32_t codesep_pos, const uint256* annex_hash)
{
    return SignatureHashTaproot(txTo, nIn, nHashType, sigversion, &cache, hashOut, tapleaf_hash, codesep_pos, annex_hash);
}

uint256 DefaultCheckTemplateVerifyHash(const CTransaction& txTo, unsigned int nIn, const PrecomputedTransactionData* cache)
{
    CSHA256 sha;
    unsigned char buf4[4];

    ::WriteLE32(buf4, static_cast<uint32_t>(txTo.nVersion));
    sha.Write(buf4, 4);

    ::WriteLE32(buf4, txTo.nLockTime);
    sha.Write(buf4, 4);

    bool fHasScriptSigs = false;
    uint256 shaScriptSigs;
    if (cache) {
        fHasScriptSigs = cache->m_has_scriptsigs;
        shaScriptSigs = cache->hashScriptSigsSingle;
    } else {
        shaScriptSigs = GetScriptSigsSHA256(txTo, fHasScriptSigs);
    }
    if (fHasScriptSigs) {
        sha.Write(shaScriptSigs.begin(), 32);
    }

    ::WriteLE32(buf4, static_cast<uint32_t>(txTo.vin.size()));
    sha.Write(buf4, 4);

    const uint256 shaSequences = cache ? cache->hashSequenceSingle : GetSequencesSHA256(txTo);
    sha.Write(shaSequences.begin(), 32);

    ::WriteLE32(buf4, static_cast<uint32_t>(txTo.vout.size()));
    sha.Write(buf4, 4);

    const uint256 shaOutputs = cache ? cache->hashOutputsSingle : GetOutputsSHA256(txTo);
    sha.Write(shaOutputs.begin(), 32);

    ::WriteLE32(buf4, nIn);
    sha.Write(buf4, 4);

    unsigned char result[32];
    sha.Finalize(result);
    return uint256(std::vector<unsigned char>(result, result + 32));
}

bool TransactionSignatureChecker::VerifySignature(const std::vector<unsigned char>& vchSig, const CPubKey& pubkey, const uint256& sighash) const
{
    return pubkey.Verify(sighash, vchSig);
}

bool TransactionSignatureChecker::VerifySchnorrSignature(const std::vector<unsigned char>& vchSig, const CXOnlyPubKey& pubkey, const uint256& sighash) const
{
    return pubkey.VerifySchnorr(sighash, vchSig);
}

bool TapscriptSignatureChecker::VerifySignature(const std::vector<unsigned char>& vchSig, const CPubKey& pubkey, const uint256& sighash) const
{
    if (parentChecker != nullptr) {
        return parentChecker->VerifySignature(vchSig, pubkey, sighash);
    }
    return TransactionSignatureChecker::VerifySignature(vchSig, pubkey, sighash);
}

bool TapscriptSignatureChecker::VerifySchnorrSignature(const std::vector<unsigned char>& vchSig, const CXOnlyPubKey& pubkey, const uint256& sighash) const
{
    if (parentChecker != nullptr) {
        return parentChecker->VerifySchnorrSignature(vchSig, pubkey, sighash);
    }
    return TransactionSignatureChecker::VerifySchnorrSignature(vchSig, pubkey, sighash);
}

bool TransactionSignatureChecker::CheckSig(const std::vector<unsigned char>& vchSigIn, const std::vector<unsigned char>& vchPubKey, const CScript& scriptCode, SigVersion sigversion) const
{
    return CheckSig(vchSigIn, vchPubKey, scriptCode, sigversion, SCRIPT_VERIFY_NONE);
}

bool TransactionSignatureChecker::CheckSig(const std::vector<unsigned char>& vchSigIn, const std::vector<unsigned char>& vchPubKey, const CScript& scriptCode, SigVersion sigversion, unsigned int flags) const
{
    if (sigversion == SIGVERSION_TAPSCRIPT && (vchPubKey.size() == 33 || vchPubKey.size() == 65)) {
        CPubKey pubkey(vchPubKey);
        if (!pubkey.IsValid() || vchSigIn.empty() || !IsDefinedHashtypeSignature(vchSigIn)) {
            return false;
        }
        if (!precomTxData || !precomTxData->m_spent_outputs_ready) {
            return false;
        }
        std::vector<unsigned char> vchSig(vchSigIn);
        const int nHashType = vchSig.back();
        vchSig.pop_back();
        uint256 sighash;
        if (!SignatureHashTaproot(*txTo, nIn, nHashType, SIGVERSION_TAPSCRIPT, precomTxData, sighash, GetTapleafHash(), GetCodesepPos(), GetAnnexHash())) {
            return false;
        }
        return VerifySignature(vchSig, pubkey, sighash);
    }

    if (sigversion == SIGVERSION_TAPROOT || sigversion == SIGVERSION_TAPSCRIPT) {
        if (vchSigIn.empty() || vchPubKey.size() != 32) {
            return false;
        }
        if (!precomTxData || !precomTxData->m_spent_outputs_ready) {
            return false;
        }
        int nHashType = 0; // SIGHASH_DEFAULT
        std::vector<unsigned char> vchSig(vchSigIn);
        if (vchSig.size() == 65) {
            nHashType = vchSig.back();
            vchSig.pop_back();
            if (nHashType == 0) {
                return false;
            }
            const int baseType = nHashType & (~SIGHASH_ANYONECANPAY);
            if ((nHashType & ~(0x03 | SIGHASH_ANYONECANPAY)) != 0 ||
                (baseType != SIGHASH_ALL && baseType != SIGHASH_NONE && baseType != SIGHASH_SINGLE)) {
                return false;
            }
        } else if (vchSig.size() != 64) {
            return false;
        }

        const uint256* tapleaf_hash = GetTapleafHash();
        uint32_t codesep_pos = GetCodesepPos();
        const uint256* annex_hash = GetAnnexHash();

        uint256 sighash;
        if (!SignatureHashTaproot(*txTo, nIn, nHashType, sigversion, precomTxData, sighash, tapleaf_hash, codesep_pos, annex_hash)) {
            return false;
        }

        CXOnlyPubKey pubkey(vchPubKey.data(), 32);
        return VerifySchnorrSignature(vchSig, pubkey, sighash);
    }

    CPubKey pubkey(vchPubKey);
    if (!pubkey.IsValid())
        return false;

    // Hash type is one byte tacked on to the end of the signature
    std::vector<unsigned char> vchSig(vchSigIn);
    if (vchSig.empty())
        return false;
    int nHashType = vchSig.back();
    vchSig.pop_back();

    uint256 sighash = SignatureHash(scriptCode, *txTo, nIn, nHashType, amount, sigversion, this->precomTxData);

    if (!VerifySignature(vchSig, pubkey, sighash))
        return false;

    return true;
}

bool TransactionSignatureChecker::CheckLockTime(const CScriptNum& nLockTime) const
{
    // There are two times of nLockTime: lock-by-blockheight
    // and lock-by-blocktime, distinguished by whether
    // nLockTime < LOCKTIME_THRESHOLD.
    //
    // We want to compare apples to apples, so fail the script
    // unless the type of nLockTime being tested is the same as
    // the nLockTime in the transaction.
    if (!(
        (txTo->nLockTime <  LOCKTIME_THRESHOLD && nLockTime <  LOCKTIME_THRESHOLD) ||
        (txTo->nLockTime >= LOCKTIME_THRESHOLD && nLockTime >= LOCKTIME_THRESHOLD)
    ))
        return false;

    // Now that we know we're comparing apples-to-apples, the
    // comparison is a simple numeric one.
    if (nLockTime > (int64_t)txTo->nLockTime)
        return false;

    // Finally the nLockTime feature can be disabled and thus
    // CHECKLOCKTIMEVERIFY bypassed if every txin has been
    // finalized by setting nSequence to maxint. The
    // transaction would be allowed into the blockchain, making
    // the opcode ineffective.
    //
    // Testing if this vin is not final is sufficient to
    // prevent this condition. Alternatively we could test all
    // inputs, but testing just this input minimizes the data
    // required to prove correct CHECKLOCKTIMEVERIFY execution.
    if (txTo->vin[nIn].IsFinal())
        return false;

    return true;
}


bool TransactionSignatureChecker::CheckSequence(const CScriptNum& nSequence) const
{
    // Relative lock times are supported by comparing the passed
    // in operand to the sequence number of the input.
    const int64_t txToSequence = (int64_t)txTo->vin[nIn].nSequence;

    // Fail if the transaction's version number is not set high
    // enough to trigger BIP 68 rules.
    if (static_cast<uint32_t>(txTo->nVersion) < 2)
        return false;

    // Sequence numbers with their most significant bit set are not
    // consensus constrained. Testing that the transaction's sequence
    // number do not have this bit set prevents using this property
    // to get around a CHECKSEQUENCEVERIFY check.
    if (txToSequence & CTxIn::SEQUENCE_LOCKTIME_DISABLE_FLAG)
        return false;

    // Mask off any bits that do not have consensus-enforced meaning
    // before doing the integer comparisons
    const uint32_t nLockTimeMask = CTxIn::SEQUENCE_LOCKTIME_TYPE_FLAG | CTxIn::SEQUENCE_LOCKTIME_MASK;
    const int64_t txToSequenceMasked = txToSequence & nLockTimeMask;
    const CScriptNum nSequenceMasked = nSequence & nLockTimeMask;

    // There are two kinds of nSequence: lock-by-blockheight
    // and lock-by-blocktime, distinguished by whether
    // nSequenceMasked < CTxIn::SEQUENCE_LOCKTIME_TYPE_FLAG.
    //
    // We want to compare apples to apples, so fail the script
    // unless the type of nSequenceMasked being tested is the same as
    // the nSequenceMasked in the transaction.
    if (!(
        (txToSequenceMasked <  CTxIn::SEQUENCE_LOCKTIME_TYPE_FLAG && nSequenceMasked <  CTxIn::SEQUENCE_LOCKTIME_TYPE_FLAG) ||
        (txToSequenceMasked >= CTxIn::SEQUENCE_LOCKTIME_TYPE_FLAG && nSequenceMasked >= CTxIn::SEQUENCE_LOCKTIME_TYPE_FLAG)
    )) {
        return false;
    }

    // Now that we know we're comparing apples-to-apples, the
    // comparison is a simple numeric one.
    if (nSequenceMasked > txToSequenceMasked)
        return false;

    return true;
}

bool TransactionSignatureChecker::CheckTemplateVerifyHash(const std::vector<unsigned char>& hash) const
{
    if (!txTo || nIn >= txTo->vin.size() || hash.size() != 32) {
        return false;
    }
    const uint256 expected = DefaultCheckTemplateVerifyHash(*txTo, nIn, precomTxData);
    return std::memcmp(hash.data(), expected.begin(), 32) == 0;
}

static bool IsSuccessOp(opcodetype opcode)
{
    return opcode == 80 || opcode == 98 ||
           (opcode >= 126 && opcode <= 129) ||
           (opcode >= 131 && opcode <= 134) ||
           (opcode >= 137 && opcode <= 138) ||
           (opcode >= 141 && opcode <= 142) ||
           (opcode >= 149 && opcode <= 153) ||
           (opcode >= 187 && opcode <= 254);
}

static bool ExecuteWitnessScript(const std::vector<valtype>& stack_in, const CScript& exec_script, unsigned int flags, SigVersion sigversion, const BaseSignatureChecker& checker, ScriptError* serror, int64_t nValidationWeightBudget = -1)
{
    if (sigversion == SIGVERSION_TAPSCRIPT) {
        if (stack_in.size() > 1000) {
            return set_error(serror, SCRIPT_ERR_STACK_SIZE);
        }
        std::vector<valtype> stack(stack_in);
        for (const auto& elem : stack) {
            if (elem.size() > MAX_SCRIPT_ELEMENT_SIZE) {
                return set_error(serror, SCRIPT_ERR_PUSH_SIZE);
            }
        }
        if (!EvalScript(stack, exec_script, flags, checker, SIGVERSION_TAPSCRIPT, serror, nValidationWeightBudget)) {
            return false;
        }
        if (stack.size() != 1) {
            return set_error(serror, stack.empty() ? SCRIPT_ERR_EVAL_FALSE : SCRIPT_ERR_CLEANSTACK);
        }
        if (!CastToBool(stack.back())) {
            return set_error(serror, SCRIPT_ERR_EVAL_FALSE);
        }
        return set_success(serror);
    }

    // SIGVERSION_WITNESS_V0
    if (exec_script.size() > MAX_SCRIPT_SIZE) {
        return set_error(serror, SCRIPT_ERR_SCRIPT_SIZE);
    }
    if (stack_in.size() > 1000) {
        return set_error(serror, SCRIPT_ERR_STACK_SIZE);
    }
    std::vector<valtype> stack(stack_in);
    for (const auto& elem : stack) {
        if (elem.size() > MAX_SCRIPT_ELEMENT_SIZE) {
            return set_error(serror, SCRIPT_ERR_PUSH_SIZE);
        }
    }
    if (!EvalScript(stack, exec_script, flags, checker, SIGVERSION_WITNESS_V0, serror)) {
        return false;
    }
    if (stack.size() != 1) {
        return set_error(serror, stack.empty() ? SCRIPT_ERR_EVAL_FALSE : SCRIPT_ERR_CLEANSTACK);
    }
    if (!CastToBool(stack.back())) {
        return set_error(serror, SCRIPT_ERR_EVAL_FALSE);
    }
    return set_success(serror);
}

static bool VerifyWitnessProgram(const CScriptWitness& witness, int witversion, const std::vector<unsigned char>& program, unsigned int flags, const BaseSignatureChecker& checker, ScriptError* serror, bool is_p2sh)
{
    CScript scriptPubKey;

    if (witversion == 0) {
        if (program.size() == 32) {
            if (witness.stack.empty()) {
                return set_error(serror, SCRIPT_ERR_WITNESS_PROGRAM_WITNESS_EMPTY);
            }
            std::vector<valtype> stack(witness.stack.begin(), witness.stack.end() - 1);
            scriptPubKey = CScript(witness.stack.back().begin(), witness.stack.back().end());
            uint256 hashScriptPubKey;
            CSHA256().Write(scriptPubKey.data(), scriptPubKey.size()).Finalize(hashScriptPubKey.begin());
            if (memcmp(hashScriptPubKey.begin(), program.data(), 32) != 0) {
                return set_error(serror, SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);
            }
            return ExecuteWitnessScript(stack, scriptPubKey, flags, SIGVERSION_WITNESS_V0, checker, serror);
        } else if (program.size() == 20) {
            if (witness.stack.size() != 2) {
                return set_error(serror, SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);
            }
            scriptPubKey << OP_DUP << OP_HASH160 << program << OP_EQUALVERIFY << OP_CHECKSIG;
            return ExecuteWitnessScript(witness.stack, scriptPubKey, flags, SIGVERSION_WITNESS_V0, checker, serror);
        } else {
            return set_error(serror, SCRIPT_ERR_WITNESS_PROGRAM_WRONG_LENGTH);
        }
    } else if (witversion == 1 && program.size() == 32 && !is_p2sh && (flags & SCRIPT_VERIFY_TAPROOT)) {
        std::vector<valtype> stack = witness.stack;
        if (stack.empty()) {
            return set_error(serror, SCRIPT_ERR_WITNESS_PROGRAM_WITNESS_EMPTY);
        }

        bool have_annex = false;
        uint256 annex_hash;
        if (stack.size() >= 2 && !stack.back().empty() && stack.back()[0] == 0x50) {
            valtype annex = std::move(stack.back());
            stack.pop_back();
            have_annex = true;
            CDataStream ssAnnex(SER_NETWORK, PROTOCOL_VERSION);
            ssAnnex << annex;
            CSHA256 shaAnnex;
            if (!ssAnnex.empty()) {
                shaAnnex.Write((const unsigned char*)&ssAnnex[0], ssAnnex.size());
            }
            shaAnnex.Finalize(annex_hash.begin());
        }

        if (stack.size() == 1) {
            // Key-path spend (BIP 341)
            const valtype& sig = stack[0];
            if (!CheckSchnorrSigFormat(sig, serror)) {
                return false;
            }
            bool ok = false;
            if (have_annex) {
                const CTransaction* tx = checker.GetTx();
                const PrecomputedTransactionData* precom = checker.GetPrecomputedData();
                if (tx == nullptr || precom == nullptr) {
                    return set_error(serror, SCRIPT_ERR_UNKNOWN_ERROR);
                }
                TapscriptSignatureChecker keypath_checker(
                    tx, checker.GetIn(), checker.GetAmount(), *precom,
                    uint256(), 0xffffffff,
                    dynamic_cast<const TransactionSignatureChecker*>(&checker),
                    &annex_hash);
                ok = keypath_checker.CheckSig(sig, program, CScript(), SIGVERSION_TAPROOT, flags);
            } else {
                ok = checker.CheckSig(sig, program, CScript(), SIGVERSION_TAPROOT, flags);
            }
            if (!ok) {
                return set_error(serror, SCRIPT_ERR_SCHNORR_SIG);
            }
            return set_success(serror);
        }

        // Script-path spend (BIP 341 / BIP 342)
        valtype control_block = std::move(stack.back());
        stack.pop_back();
        valtype leaf_script_bytes = std::move(stack.back());
        stack.pop_back();

        static constexpr size_t TAPROOT_CONTROL_BASE_SIZE = 33;
        static constexpr size_t TAPROOT_CONTROL_NODE_SIZE = 32;
        static constexpr size_t TAPROOT_CONTROL_MAX_NODE_COUNT = 128;
        static constexpr size_t TAPROOT_CONTROL_MAX_SIZE = TAPROOT_CONTROL_BASE_SIZE + TAPROOT_CONTROL_NODE_SIZE * TAPROOT_CONTROL_MAX_NODE_COUNT;
        if (control_block.size() < TAPROOT_CONTROL_BASE_SIZE ||
            control_block.size() > TAPROOT_CONTROL_MAX_SIZE ||
            (control_block.size() - TAPROOT_CONTROL_BASE_SIZE) % TAPROOT_CONTROL_NODE_SIZE != 0) {
            return set_error(serror, SCRIPT_ERR_TAPROOT_WRONG_CONTROL_SIZE);
        }

        const uint8_t leaf_version = control_block[0] & 0xfe;
        CXOnlyPubKey P(&control_block[1], 32);
        CScript leaf_script(leaf_script_bytes.begin(), leaf_script_bytes.end());
        const uint256 leaf_hash = ComputeTapLeafHash(leaf_version, leaf_script);
        const uint256 merkle_root = DeriveTaprootMerkleRoot(control_block, leaf_hash);
        const bool parity = (control_block[0] & 1) != 0;
        CXOnlyPubKey Q(program.data(), 32);
        if (!Q.CheckTapTweak(P, merkle_root, parity)) {
            return set_error(serror, SCRIPT_ERR_WITNESS_PROGRAM_MISMATCH);
        }

        if (leaf_version != 0xc0) {
            if (flags & SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_TAPROOT_VERSION) {
                return set_error(serror, SCRIPT_ERR_DISCOURAGE_UPGRADABLE_TAPROOT_VERSION);
            }
            return set_success(serror);
        }

        // BIP 342 OP_SUCCESSx pre-scan
        CScript::const_iterator pc = leaf_script.begin();
        opcodetype opcode;
        while (pc < leaf_script.end() && leaf_script.GetOp(pc, opcode)) {
            if (IsSuccessOp(opcode)) {
                if (flags & SCRIPT_VERIFY_DISCOURAGE_OP_SUCCESS) {
                    return set_error(serror, SCRIPT_ERR_DISCOURAGE_OP_SUCCESS);
                }
                return set_success(serror);
            }
        }

        const CTransaction* tx = checker.GetTx();
        const PrecomputedTransactionData* precom = checker.GetPrecomputedData();
        if (tx == nullptr || precom == nullptr) {
            return set_error(serror, SCRIPT_ERR_UNKNOWN_ERROR);
        }

        TapscriptSignatureChecker tapscript_checker(
            tx, checker.GetIn(), checker.GetAmount(), *precom,
            leaf_hash, 0xffffffff,
            dynamic_cast<const TransactionSignatureChecker*>(&checker),
            have_annex ? &annex_hash : nullptr);
        const int64_t nValidationWeightBudget = 50 + static_cast<int64_t>(::GetSerializeSize(witness.stack, SER_NETWORK, PROTOCOL_VERSION));
        return ExecuteWitnessScript(stack, leaf_script, flags, SIGVERSION_TAPSCRIPT, tapscript_checker, serror, nValidationWeightBudget);
    } else {
        const bool is_p2a = (!is_p2sh && witversion == 1 && program.size() == 2 && program[0] == 0x4e && program[1] == 0x73);
        if (!is_p2a && (flags & SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_WITNESS_PROGRAM)) {
            return set_error(serror, SCRIPT_ERR_DISCOURAGE_UPGRADABLE_WITNESS_PROGRAM);
        }
        return set_success(serror);
    }
}

bool VerifyScript(const CScript& scriptSig, const CScript& scriptPubKey, const CScriptWitness* witness, unsigned int flags, const BaseSignatureChecker& checker, ScriptError* serror)
{
    set_error(serror, SCRIPT_ERR_UNKNOWN_ERROR);

    static const CScriptWitness emptyWitness;
    if (witness == nullptr) {
        witness = &emptyWitness;
    }
    bool hadWitness = false;

    if ((flags & SCRIPT_VERIFY_SIGPUSHONLY) != 0 && !scriptSig.IsPushOnly()) {
        return set_error(serror, SCRIPT_ERR_SIG_PUSHONLY);
    }

    // Native witness program check (BIP 141 / BIP 341)
    int witnessversion;
    std::vector<unsigned char> witnessprogram;
    if ((flags & SCRIPT_VERIFY_WITNESS) && scriptPubKey.IsWitnessProgram(witnessversion, witnessprogram)) {
        hadWitness = true;
        if (scriptSig.size() != 0) {
            // The scriptSig must be _exactly_ CScript(), otherwise we reintroduce malleability.
            return set_error(serror, SCRIPT_ERR_WITNESS_MALLEATED);
        }
        if (!VerifyWitnessProgram(*witness, witnessversion, witnessprogram, flags, checker, serror, /*is_p2sh=*/false)) {
            return false;
        }
        return set_success(serror);
    }

    std::vector<std::vector<unsigned char> > stack, stackCopy;
    if (!EvalScript(stack, scriptSig, flags, checker, SIGVERSION_BASE, serror))
        // serror is set
        return false;
    if (flags & SCRIPT_VERIFY_P2SH)
        stackCopy = stack;
    if (!EvalScript(stack, scriptPubKey, flags, checker, SIGVERSION_BASE, serror))
        // serror is set
        return false;
    if (stack.empty())
        return set_error(serror, SCRIPT_ERR_EVAL_FALSE);

    if (CastToBool(stack.back()) == false)
        return set_error(serror, SCRIPT_ERR_EVAL_FALSE);

    // Additional validation for spend-to-script-hash transactions:
    if ((flags & SCRIPT_VERIFY_P2SH) && scriptPubKey.IsPayToScriptHash())
    {
        // scriptSig must be literals-only or validation fails
        if (!scriptSig.IsPushOnly())
            return set_error(serror, SCRIPT_ERR_SIG_PUSHONLY);

        // stackCopy cannot be empty here, because if it was the
        // P2SH  HASH <> EQUAL  scriptPubKey would be evaluated with
        // an empty stack and the EvalScript above would return false.
        assert(!stackCopy.empty());

        const valtype& pubKeySerialized = stackCopy.back();
        CScript pubKey2(pubKeySerialized.begin(), pubKeySerialized.end());
        popstack(stackCopy);

        if ((flags & SCRIPT_VERIFY_WITNESS) && pubKey2.IsWitnessProgram(witnessversion, witnessprogram)) {
            hadWitness = true;
            if (scriptSig != (CScript() << std::vector<unsigned char>(pubKey2.begin(), pubKey2.end()))) {
                return set_error(serror, SCRIPT_ERR_WITNESS_MALLEATED_P2SH);
            }
            if (!VerifyWitnessProgram(*witness, witnessversion, witnessprogram, flags, checker, serror, /*is_p2sh=*/true)) {
                return false;
            }
            return set_success(serror);
        }

        if (!EvalScript(stackCopy, pubKey2, flags, checker, SIGVERSION_BASE, serror))
            // serror is set
            return false;
        if (stackCopy.empty())
            return set_error(serror, SCRIPT_ERR_EVAL_FALSE);
        if ((flags & SCRIPT_VERIFY_CLEANSTACK) && stackCopy.size() != 1)
            return set_error(serror, SCRIPT_ERR_CLEANSTACK);
        if (!CastToBool(stackCopy.back()))
            return set_error(serror, SCRIPT_ERR_EVAL_FALSE);
    }

    if ((flags & SCRIPT_VERIFY_CLEANSTACK) && !scriptPubKey.IsPayToScriptHash() && stack.size() != 1)
        return set_error(serror, SCRIPT_ERR_CLEANSTACK);

    if (flags & SCRIPT_VERIFY_WITNESS) {
        // BIP 141 requires P2SH whenever WITNESS is enabled, and forbids non-empty witness on non-witness spends
        assert((flags & SCRIPT_VERIFY_P2SH) != 0);
        if (!hadWitness && !witness->IsNull()) {
            return set_error(serror, SCRIPT_ERR_WITNESS_UNEXPECTED);
        }
    }

    return set_success(serror);
}

static size_t WitnessSigOps(int witversion, const std::vector<unsigned char>& witprogram, const CScriptWitness& witness)
{
    if (witversion == 0) {
        if (witprogram.size() == 20)
            return 1;

        if (witprogram.size() == 32 && witness.stack.size() > 0) {
            CScript subscript(witness.stack.back().begin(), witness.stack.back().end());
            return subscript.GetSigOpCount(true);
        }
    }

    // Future / Taproot v1 witness programs count 0 block sigops (Tapscript uses validation weight budget).
    return 0;
}

size_t CountWitnessSigOps(const CScript& scriptSig, const CScript& scriptPubKey, const CScriptWitness* witness, unsigned int flags)
{
    static const CScriptWitness witnessEmpty;

    if ((flags & SCRIPT_VERIFY_WITNESS) == 0) {
        return 0;
    }
    assert((flags & SCRIPT_VERIFY_P2SH) != 0);

    int witnessversion;
    std::vector<unsigned char> witnessprogram;
    if (scriptPubKey.IsWitnessProgram(witnessversion, witnessprogram)) {
        return WitnessSigOps(witnessversion, witnessprogram, witness ? *witness : witnessEmpty);
    }

    if (scriptPubKey.IsPayToScriptHash() && scriptSig.IsPushOnly()) {
        CScript::const_iterator pc = scriptSig.begin();
        std::vector<unsigned char> data;
        while (pc < scriptSig.end()) {
            opcodetype opcode;
            scriptSig.GetOp(pc, opcode, data);
        }
        CScript subscript(data.begin(), data.end());
        if (subscript.IsWitnessProgram(witnessversion, witnessprogram)) {
            return WitnessSigOps(witnessversion, witnessprogram, witness ? *witness : witnessEmpty);
        }
    }

    return 0;
}
