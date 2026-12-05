// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2018 The Bitcoin developers
// Copyright (c) 2018-2019 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_SCRIPT_INTERPRETER_H
#define BITCOIN_SCRIPT_INTERPRETER_H

#include "script_error.h"
#include "primitives/transaction.h"

#include <vector>
#include <stdint.h>
#include <string>

class CPubKey;
class CScript;
class CTransaction;
class uint256;

/** Signature hash types/flags */
enum
{
    SIGHASH_DEFAULT = 0,
    SIGHASH_ALL = 1,
    SIGHASH_NONE = 2,
    SIGHASH_SINGLE = 3,
    SIGHASH_ANYONECANPAY = 0x80,
};

/** Script verification flags */
enum
{
    SCRIPT_VERIFY_NONE      = 0,

    // Evaluate P2SH subscripts (softfork safe, BIP16).
    SCRIPT_VERIFY_P2SH      = (1U << 0),

    // Passing a non-strict-DER signature or one with undefined hashtype to a checksig operation causes script failure.
    // Evaluating a pubkey that is not (0x04 + 64 bytes) or (0x02 or 0x03 + 32 bytes) by checksig causes script failure.
    // (softfork safe, but not used or intended as a consensus rule).
    SCRIPT_VERIFY_STRICTENC = (1U << 1),

    // Passing a non-strict-DER signature to a checksig operation causes script failure (softfork safe, BIP62 rule 1)
    SCRIPT_VERIFY_DERSIG    = (1U << 2),

    // Passing a non-strict-DER signature or one with S > order/2 to a checksig operation causes script failure
    // (softfork safe, BIP62 rule 5).
    SCRIPT_VERIFY_LOW_S     = (1U << 3),

    // verify dummy stack item consumed by CHECKMULTISIG is of zero-length (softfork safe, BIP62 rule 7).
    SCRIPT_VERIFY_NULLDUMMY = (1U << 4),

    // Using a non-push operator in the scriptSig causes script failure (softfork safe, BIP62 rule 2).
    SCRIPT_VERIFY_SIGPUSHONLY = (1U << 5),

    // Require minimal encodings for all push operations (OP_0... OP_16, OP_1NEGATE where possible, direct
    // pushes up to 75 bytes, OP_PUSHDATA up to 255 bytes, OP_PUSHDATA2 for anything larger). Evaluating
    // any other push causes the script to fail (BIP62 rule 3).
    // In addition, whenever a stack element is interpreted as a number, it must be of minimal length (BIP62 rule 4).
    // (softfork safe)
    SCRIPT_VERIFY_MINIMALDATA = (1U << 6),

    // Discourage use of NOPs reserved for upgrades (NOP1-10)
    //
    // Provided so that nodes can avoid accepting or mining transactions
    // containing executed NOP's whose meaning may change after a soft-fork,
    // thus rendering the script invalid; with this flag set executing
    // discouraged NOPs fails the script. This verification flag will never be
    // a mandatory flag applied to scripts in a block. NOPs that are not
    // executed, e.g.  within an unexecuted IF ENDIF block, are *not* rejected.
    SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_NOPS  = (1U << 7),

    // Require that only a single stack element remains after evaluation. This changes the success criterion from
    // "At least one stack element must remain, and when interpreted as a boolean, it must be true" to
    // "Exactly one stack element must remain, and when interpreted as a boolean, it must be true".
    // (softfork safe, BIP62 rule 6)
    // Note: CLEANSTACK should never be used without P2SH.
    SCRIPT_VERIFY_CLEANSTACK = (1U << 8),

    // Verify CHECKLOCKTIMEVERIFY
    //
    // See BIP65 for details.
    SCRIPT_VERIFY_CHECKLOCKTIMEVERIFY = (1U << 9),

    // support CHECKSEQUENCEVERIFY opcode
    //
    // See BIP112 for details
    SCRIPT_VERIFY_CHECKSEQUENCEVERIFY = (1U << 10),

    // Support segregated witness
    SCRIPT_VERIFY_WITNESS = (1U << 11),

    // Making v1-v16 witness program non-standard
    SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_WITNESS_PROGRAM = (1U << 12),

    // Segwit script only: Require the argument of OP_IF/NOTIF to be exactly 0x01 or empty vector
    SCRIPT_VERIFY_MINIMALIF = (1U << 13),

    // Signature(s) must be empty vector if an CHECK(MULTI)SIG operation failed
    //
    SCRIPT_VERIFY_NULLFAIL = (1U << 14),

    // Taproot/Schnorr signature verification rules (BIP 340-342)
    SCRIPT_VERIFY_TAPROOT = (1U << 15),

    // Strict BIP 341 Taproot sighash rules (raw hash_type, conditional input_index, fail-closed errors)
    SCRIPT_VERIFY_TAPROOT_BIP341 = (1U << 16),

    // Public keys in SegWit scripts must be compressed
    SCRIPT_VERIFY_WITNESS_PUBKEYTYPE = (1U << 17),

    // Reject OP_CODESEPARATOR in non-witness scripts and FindAndDelete matches
    SCRIPT_VERIFY_CONST_SCRIPTCODE = (1U << 18),

    // Making unknown Taproot leaf versions non-standard
    SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_TAPROOT_VERSION = (1U << 19),

    // Making OP_SUCCESSx non-standard
    SCRIPT_VERIFY_DISCOURAGE_OP_SUCCESS = (1U << 20),

    // Making unknown Tapscript public key types non-standard
    SCRIPT_VERIFY_DISCOURAGE_UPGRADABLE_PUBKEYTYPE = (1U << 21),

    // Verify CHECKTEMPLATEVERIFY (BIP-119 / KTIP-0013)
    SCRIPT_VERIFY_CHECKTEMPLATEVERIFY = (1U << 22)
};

bool CheckSignatureEncoding(const std::vector<unsigned char> &vchSig, unsigned int flags, ScriptError* serror);

struct PrecomputedTransactionData
{
    uint256 hashPrevouts, hashSequence, hashOutputs;
    // Taproot single SHA256 hashes
    uint256 hashPrevoutsSingle, hashSequenceSingle, hashOutputsSingle;
    bool m_has_scriptsigs{false};
    uint256 hashScriptSigsSingle;
    uint256 hashSpentAmounts, hashSpentScripts;
    bool m_spent_outputs_ready = false;
    std::vector<CTxOut> spentOutputs;

    PrecomputedTransactionData(const CTransaction& tx);
    void Init(const CTransaction& tx, std::vector<CTxOut>&& spent_outputs);
};

enum SigVersion
{
    SIGVERSION_BASE = 0,
    SIGVERSION_WITNESS_V0 = 1,
    SIGVERSION_TAPROOT = 2,
    SIGVERSION_TAPSCRIPT = 3,
};

uint256 SignatureHash(const CScript &scriptCode, const CTransaction& txTo, unsigned int nIn, int nHashType, const CAmount& amount, SigVersion sigversion, const PrecomputedTransactionData* cache = nullptr);
bool ComputeTaprootSighash(const CTransaction& txTo, unsigned int nIn, int nHashType, SigVersion sigversion, const PrecomputedTransactionData& cache, uint256& hashOut, const uint256* tapleaf_hash = nullptr, uint32_t codesep_pos = 0xffffffff, const uint256* annex_hash = nullptr);
uint256 DefaultCheckTemplateVerifyHash(const CTransaction& txTo, unsigned int nIn, const PrecomputedTransactionData* cache = nullptr);

class TapscriptSignatureChecker;

class BaseSignatureChecker
{
public:
    virtual bool CheckSig(const std::vector<unsigned char>& scriptSig, const std::vector<unsigned char>& vchPubKey, const CScript& scriptCode, SigVersion sigversion) const
    {
        return false;
    }

    virtual bool CheckSig(const std::vector<unsigned char>& scriptSig, const std::vector<unsigned char>& vchPubKey, const CScript& scriptCode, SigVersion sigversion, unsigned int flags) const
    {
        (void)flags;
        return CheckSig(scriptSig, vchPubKey, scriptCode, sigversion);
    }

    virtual bool CheckLockTime(const CScriptNum& nLockTime) const
    {
         return false;
    }

    virtual bool CheckSequence(const CScriptNum& nSequence) const
    {
         return false;
    }

    virtual bool CheckTemplateVerifyHash(const std::vector<unsigned char>& hash) const
    {
        return false;
    }

    virtual const CTransaction* GetTx() const { return nullptr; }
    virtual unsigned int GetIn() const { return 0; }
    virtual CAmount GetAmount() const { return 0; }
    virtual const PrecomputedTransactionData* GetPrecomputedData() const { return nullptr; }
    virtual const uint256* GetTapleafHash() const { return nullptr; }
    virtual const uint256* GetAnnexHash() const { return nullptr; }
    virtual uint32_t GetCodesepPos() const { return 0xffffffff; }
    virtual void SetCodesepPos(uint32_t) const {}

    virtual ~BaseSignatureChecker() {}
};

class TransactionSignatureChecker : public BaseSignatureChecker
{
private:
    const CTransaction* txTo;
    unsigned int nIn;
    const CAmount amount;
    const PrecomputedTransactionData* precomTxData;

protected:
    friend class TapscriptSignatureChecker;
    virtual bool VerifySignature(const std::vector<unsigned char>& vchSig, const CPubKey& vchPubKey, const uint256& sighash) const;
    virtual bool VerifySchnorrSignature(const std::vector<unsigned char>& vchSig, const CXOnlyPubKey& pubkey, const uint256& sighash) const;

public:
    TransactionSignatureChecker(const CTransaction* txToIn, unsigned int nInIn, const CAmount& amountIn) : txTo(txToIn), nIn(nInIn), amount(amountIn), precomTxData(nullptr) {}
    TransactionSignatureChecker(const CTransaction* txToIn, unsigned int nInIn, const CAmount& amountIn, const PrecomputedTransactionData& cachedHashesIn) : txTo(txToIn), nIn(nInIn), amount(amountIn), precomTxData(&cachedHashesIn) {}

    const CTransaction* GetTx() const override { return txTo; }
    unsigned int GetIn() const override { return nIn; }
    CAmount GetAmount() const override { return amount; }
    const PrecomputedTransactionData* GetPrecomputedData() const override { return precomTxData; }

    bool CheckSig(const std::vector<unsigned char>& scriptSig, const std::vector<unsigned char>& vchPubKey, const CScript& scriptCode, SigVersion sigversion) const override;
    bool CheckSig(const std::vector<unsigned char>& scriptSig, const std::vector<unsigned char>& vchPubKey, const CScript& scriptCode, SigVersion sigversion, unsigned int flags) const override;
    bool CheckLockTime(const CScriptNum& nLockTime) const override;
    bool CheckSequence(const CScriptNum& nSequence) const override;
    bool CheckTemplateVerifyHash(const std::vector<unsigned char>& hash) const override;
};

class MutableTransactionSignatureChecker : public TransactionSignatureChecker
{
private:
    const CTransaction txTo;

public:
    MutableTransactionSignatureChecker(const CMutableTransaction* txToIn, unsigned int nInIn, const CAmount& amount) : TransactionSignatureChecker(&txTo, nInIn, amount), txTo(*txToIn) {}
};

class TapscriptSignatureChecker : public TransactionSignatureChecker
{
private:
    uint256 tapleaf_hash;
    mutable uint32_t codesep_pos;
    bool have_annex{false};
    uint256 annex_hash;
    const TransactionSignatureChecker* parentChecker;
protected:
    bool VerifySignature(const std::vector<unsigned char>& vchSig, const CPubKey& vchPubKey, const uint256& sighash) const override;
    bool VerifySchnorrSignature(const std::vector<unsigned char>& vchSig, const CXOnlyPubKey& pubkey, const uint256& sighash) const override;
public:
    TapscriptSignatureChecker(const CTransaction* txToIn, unsigned int nInIn, const CAmount& amountIn, const PrecomputedTransactionData& cachedHashesIn, const uint256& tapleaf_hash_in, uint32_t codesep_pos_in, const TransactionSignatureChecker* parentCheckerIn = nullptr, const uint256* annex_hash_in = nullptr)
        : TransactionSignatureChecker(txToIn, nInIn, amountIn, cachedHashesIn), tapleaf_hash(tapleaf_hash_in), codesep_pos(codesep_pos_in), parentChecker(parentCheckerIn) {
        if (annex_hash_in != nullptr) {
            have_annex = true;
            annex_hash = *annex_hash_in;
        }
    }

    const uint256* GetTapleafHash() const override { return &tapleaf_hash; }
    const uint256* GetAnnexHash() const override { return have_annex ? &annex_hash : nullptr; }
    uint32_t GetCodesepPos() const override { return codesep_pos; }
    void SetCodesepPos(uint32_t pos) const override { codesep_pos = pos; }
};

bool EvalScript(std::vector<std::vector<unsigned char> >& stack, const CScript& script, unsigned int flags, const BaseSignatureChecker& checker, SigVersion sigversion, ScriptError* error = NULL, int64_t nValidationWeightBudget = -1);
bool VerifyScript(const CScript& scriptSig, const CScript& scriptPubKey, const CScriptWitness* witness, unsigned int flags, const BaseSignatureChecker& checker, ScriptError* serror = NULL);

size_t CountWitnessSigOps(const CScript& scriptSig, const CScript& scriptPubKey, const CScriptWitness* witness, unsigned int flags);

/** Compute BIP-340 tagged hash: SHA256(SHA256(tag) || SHA256(tag) || data). */
uint256 ComputeTaggedHash(const std::string& strTag, const unsigned char* pData, size_t nSize);
/** Compute BIP-341 TapLeaf hash for a leaf script and version. */
uint256 ComputeTapLeafHash(uint8_t leaf_version, const CScript& script);
/** Compute BIP-341 TapBranch hash from two child hashes sorted lexicographically. */
uint256 ComputeTapBranchHash(const uint256& left, const uint256& right);
/** Derive BIP-341 Merkle root from a tapscript leaf hash and control block proof path. */
uint256 DeriveTaprootMerkleRoot(const std::vector<unsigned char>& control_block, const uint256& leaf_hash);

#endif // BITCOIN_SCRIPT_INTERPRETER_H
