// Copyright (c) 2010 Satoshi Nakamoto
// Copyright (c) 2009-2014 The Bitcoin developers
// Copyright (c) 2014-2015 The Dash developers
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "amount.h"
#include "base58.h"
#include "core_io.h"
#include "init.h"
#include "keystore.h"
#include "main.h"
#include "net.h"
#include "policy/packages.h"
#include "policy/policy.h"
#include "primitives/transaction.h"
#include "psbt.h"
#include "rpc/server.h"
#include "script/script.h"
#include "script/mescal.h"
#include "script/script_error.h"
#include "script/sign.h"
#include "script/standard.h"
#include "support/cleanse.h"
#include "uint256.h"
#include "crypto/sha256.h"
#include "streams.h"
#include "utilmoneystr.h"
#ifdef ENABLE_WALLET
#include "wallet/wallet.h"
#include "wallet/walletmanager.h"
#endif

#include <stdint.h>

#include <boost/assign/list_of.hpp>

#include <univalue.h>


void ScriptPubKeyToJSON(const CScript& scriptPubKey, UniValue& out, bool fIncludeHex)
{
    txnouttype type;
    std::vector<CTxDestination> addresses;
    int nRequired;

    out.push_back(Pair("asm", ScriptToAsmStr(scriptPubKey)));
    if (fIncludeHex)
        out.push_back(Pair("hex", HexStr(scriptPubKey.begin(), scriptPubKey.end())));

    if (!ExtractDestinations(scriptPubKey, type, addresses, nRequired)) {
        out.push_back(Pair("type", GetTxnOutputType(type)));
        return;
    }

    out.push_back(Pair("reqSigs", nRequired));
    out.push_back(Pair("type", GetTxnOutputType(type)));

    UniValue a(UniValue::VARR);
    for (const CTxDestination& addr : addresses)
        a.push_back(EncodeDestination(addr));
    out.push_back(Pair("addresses", a));
}

void TxToJSON(const CTransaction& tx, const uint256 hashBlock, UniValue& entry)
{
    // Call into TxToUniv() in bitcoin-common to decode the transaction hex.
    //
    // Blockchain contextual information (confirmations and blocktime) is not
    // available to code in bitcoin-common, so we query them here and push the
    // data into the returned UniValue.
    TxToUniv(tx, uint256(), entry);

    if (!hashBlock.IsNull()) {
        entry.push_back(Pair("blockhash", hashBlock.GetHex()));
        BlockMap::iterator mi = mapBlockIndex.find(hashBlock);
        if (mi != mapBlockIndex.end() && (*mi).second) {
            CBlockIndex* pindex = (*mi).second;
            if (chainActive.Contains(pindex)) {
                entry.push_back(Pair("confirmations", 1 + chainActive.Height() - pindex->nHeight));
                entry.push_back(Pair("time", pindex->GetBlockTime()));
                entry.push_back(Pair("blocktime", pindex->GetBlockTime()));
            }
            else
                entry.push_back(Pair("confirmations", 0));
        }
    }
}

UniValue getrawtransaction(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 3)
        throw std::runtime_error(
            "getrawtransaction \"txid\" ( verbose \"blockhash\" )\n"

            "\nNOTE: By default this function only works sometimes. This is when the tx is in the mempool\n"
            "or there is an unspent output in the utxo for this transaction. To make it always work,\n"
            "you need to maintain a transaction index, using the -txindex command line option.\n"

            "\nReturn the raw transaction data.\n"
            "\nIf verbose is 'true', returns an Object with information about 'txid'.\n"
            "If verbose is 'false' or omitted, returns a string that is serialized, hex-encoded data for 'txid'.\n"

            "\nArguments:\n"
            "1. \"txid\"      (string, required) The transaction id\n"
            "2. verbose     (bool, optional, default=false) If false, return a string, otherwise return a json object\n"
            "3. \"blockhash\" (string, optional) The block in which to look for the transaction\n"

            "\nResult (if verbose is not set or set to false):\n"
            "\"data\"      (string) The serialized, hex-encoded data for 'txid'\n"

            "\nResult (if verbose is set to true):\n"
            "{\n"
            "  \"in_active_chain\": b, (bool) Whether specified block is in the active chain or not (only present with explicit \"blockhash\" argument)\n"
            "  \"hex\" : \"data\",       (string) The serialized, hex-encoded data for 'txid'\n"
            "  \"txid\" : \"id\",        (string) The transaction id (same as provided)\n"
            "  \"size\" : n,             (numeric) The serialized transaction size\n"
            "  \"version\" : n,          (numeric) The version\n"
            "  \"locktime\" : ttt,       (numeric) The lock time\n"
            "  \"vin\" : [               (array of json objects)\n"
            "     {\n"
            "       \"txid\": \"id\",    (string) The transaction id\n"
            "       \"vout\": n,         (numeric) \n"
            "       \"scriptSig\": {     (json object) The script\n"
            "         \"asm\": \"asm\",  (string) asm\n"
            "         \"hex\": \"hex\"   (string) hex\n"
            "       },\n"
            "       \"sequence\": n      (numeric) The script sequence number\n"
            "     }\n"
            "     ,...\n"
            "  ],\n"
            "  \"vout\" : [              (array of json objects)\n"
            "     {\n"
            "       \"value\" : x.xxx,            (numeric) The value in KRISTA\n"
            "       \"n\" : n,                    (numeric) index\n"
            "       \"scriptPubKey\" : {          (json object)\n"
            "         \"asm\" : \"asm\",          (string) the asm\n"
            "         \"hex\" : \"hex\",          (string) the hex\n"
            "         \"reqSigs\" : n,            (numeric) The required sigs\n"
            "         \"type\" : \"pubkeyhash\",  (string) The type, eg 'pubkeyhash'\n"
            "         \"addresses\" : [           (json array of string)\n"
            "           \"KRISTAaddress\"        (string) KRISTA address\n"
            "           ,...\n"
            "         ]\n"
            "       }\n"
            "     }\n"
            "     ,...\n"
            "  ],\n"
            "  \"blockhash\" : \"hash\",   (string) the block hash\n"
            "  \"confirmations\" : n,      (numeric) The confirmations\n"
            "  \"time\" : ttt,             (numeric) The transaction time in seconds since epoch (Jan 1 1970 GMT)\n"
            "  \"blocktime\" : ttt         (numeric) The block time in seconds since epoch (Jan 1 1970 GMT)\n"
            "}\n"

            "\nExamples:\n"
            + HelpExampleCli("getrawtransaction", "\"mytxid\"")
            + HelpExampleCli("getrawtransaction", "\"mytxid\" true")
            + HelpExampleRpc("getrawtransaction", "\"mytxid\", true")
            + HelpExampleCli("getrawtransaction", "\"mytxid\" false \"myblockhash\"")
            + HelpExampleCli("getrawtransaction", "\"mytxid\" true \"myblockhash\"")
        );

    LOCK(cs_main);

    bool in_active_chain = true;
    uint256 hash = ParseHashV(request.params[0], "parameter 1");
    CBlockIndex* blockindex = nullptr;

    bool fVerbose = false;
    if (!request.params[1].isNull()) {
        fVerbose = request.params[1].isNum() ? (request.params[1].get_int() != 0) : request.params[1].get_bool();
    }

    if (!request.params[2].isNull()) {
        uint256 blockhash = ParseHashV(request.params[2], "parameter 3");
        BlockMap::iterator it = mapBlockIndex.find(blockhash);
        if (it == mapBlockIndex.end()) {
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Block hash not found");
        }
        blockindex = it->second;
        in_active_chain = chainActive.Contains(blockindex);
    }

    CTransaction tx;
    uint256 hash_block;
    if (!GetTransaction(hash, tx, hash_block, true, blockindex)) {
        std::string errmsg;
        if (blockindex) {
            if (!(blockindex->nStatus & BLOCK_HAVE_DATA)) {
                throw JSONRPCError(RPC_MISC_ERROR, "Block not available");
            }
            errmsg = "No such transaction found in the provided block";
        } else {
            errmsg = fTxIndex
              ? "No such mempool or blockchain transaction"
              : "No such mempool transaction. Use -txindex to enable blockchain transaction queries";
        }
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, errmsg + ". Use gettransaction for wallet transactions.");
    }

    if (!fVerbose) {
        return EncodeHexTx(tx);
    }

    UniValue result(UniValue::VOBJ);
    if (blockindex) result.push_back(Pair("in_active_chain", in_active_chain));
    TxToJSON(tx, hash_block, result);
    return result;
}

UniValue createrawtransaction(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 2 || request.params.size() > 3)
        throw std::runtime_error(
            "createrawtransaction [{\"txid\":\"id\",\"vout\":n},...] {\"address\":amount,...} ( locktime )\n"
            "\nCreate a transaction spending the given inputs and sending to the given addresses.\n"
            "Returns hex-encoded raw transaction.\n"
            "Note that the transaction's inputs are not signed, and\n"
            "it is not stored in the wallet or transmitted to the network.\n"

            "\nArguments:\n"
            "1. \"transactions\"        (string, required) A json array of json objects\n"
            "     [\n"
            "       {\n"
            "         \"txid\":\"id\",  (string, required) The transaction id\n"
            "         \"vout\":n,       (numeric, required) The output number\n"
            "         \"sequence\":n    (numeric, optional) The sequence number\n"
            "       }\n"
            "       ,...\n"
            "     ]\n"
            "2. \"addresses\"           (string, required) a json object with addresses as keys and amounts as values\n"
            "    {\n"
            "      \"address\": x.xxx   (numeric, required) The key is the KRISTA address, the value is the KRISTA amount\n"
            "      ,...\n"
            "    }\n"
            "3. locktime                (numeric, optional, default=0) Raw locktime. Non-0 value also locktime-activates inputs\n"

            "\nResult:\n"
            "\"transaction\"            (string) hex string of the transaction\n"

            "\nExamples\n" +
            HelpExampleCli("createrawtransaction", "\"[{\\\"txid\\\":\\\"myid\\\",\\\"vout\\\":0}]\" \"{\\\"address\\\":0.01}\"") + HelpExampleRpc("createrawtransaction", "\"[{\\\"txid\\\":\\\"myid\\\",\\\"vout\\\":0}]\", \"{\\\"address\\\":0.01}\""));

    LOCK(cs_main);
    RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VARR)(UniValue::VOBJ)(UniValue::VNUM));
    if (request.params[0].isNull() || request.params[1].isNull())
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid parameter, arguments 1 and 2 must be non-null");

    UniValue inputs = request.params[0].get_array();
    UniValue sendTo = request.params[1].get_obj();

    CMutableTransaction rawTx;

    if (request.params.size() > 2 && !request.params[2].isNull()) {
        int64_t nLockTime = request.params[2].get_int64();
        if (nLockTime < 0 || nLockTime > std::numeric_limits<uint32_t>::max())
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid parameter, locktime out of range");
        rawTx.nLockTime = nLockTime;
    }

    for (unsigned int idx = 0; idx < inputs.size(); idx++) {
        const UniValue& input = inputs[idx];
        const UniValue& o = input.get_obj();

        uint256 txid = ParseHashO(o, "txid");

        const UniValue& vout_v = find_value(o, "vout");
        if (!vout_v.isNum())
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid parameter, missing vout key");
        int nOutput = vout_v.get_int();
        if (nOutput < 0)
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid parameter, vout must be positive");

        uint32_t nSequence = (rawTx.nLockTime ? std::numeric_limits<uint32_t>::max() - 1 : std::numeric_limits<uint32_t>::max());

        // set the sequence number if passed in the parameters object
        const UniValue& sequenceObj = find_value(o, "sequence");
        if (sequenceObj.isNum()) {
            int64_t seqNr64 = sequenceObj.get_int64();
            if (seqNr64 < 0 || seqNr64 > std::numeric_limits<uint32_t>::max())
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid parameter, sequence number is out of range");
            else
                nSequence = (uint32_t)seqNr64;
        }

        CTxIn in(COutPoint(txid, nOutput), CScript(), nSequence);

        rawTx.vin.push_back(in);
    }

    std::set<CTxDestination> setAddress;
    std::vector<std::string> addrList = sendTo.getKeys();
    for (const std::string& name_ : addrList) {
        CTxDestination address = DecodeDestination(name_);
        if (!IsValidDestination(address))
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, std::string("Invalid KRISTA address: ")+name_);

        if (setAddress.count(address))
            throw JSONRPCError(RPC_INVALID_PARAMETER, std::string("Invalid parameter, duplicated address: ")+name_);
        setAddress.insert(address);

        CScript scriptPubKey = GetScriptForDestination(address);
        CAmount nAmount = AmountFromValue(sendTo[name_]);

        CTxOut out(nAmount, scriptPubKey);
        rawTx.vout.push_back(out);
    }

    return EncodeHexTx(rawTx);
}

UniValue decoderawtransaction(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "decoderawtransaction \"hexstring\" ( iswitness )\n"
            "\nReturn a JSON object representing the serialized, hex-encoded transaction.\n"

            "\nArguments:\n"
            "1. \"hexstring\" (string, required) The transaction hex string\n"
            "2. iswitness     (boolean, optional) Whether the transaction hex is a serialized witness transaction.\n"
            "                 If iswitness is not present, heuristic tests will be used in decoding.\n"

            "\nResult:\n"
            "{\n"
            "  \"txid\" : \"id\",        (string) The transaction id\n"
            "  \"hash\" : \"id\",        (string) The transaction hash (differs from txid for witness transactions)\n"
            "  \"size\" : n,             (numeric) The transaction size\n"
            "  \"vsize\" : n,            (numeric) The virtual transaction size (differs from size for witness transactions)\n"
            "  \"weight\" : n,           (numeric) The transaction's weight (between vsize*4 - 3 and vsize*4)\n"
            "  \"version\" : n,          (numeric) The version\n"
            "  \"locktime\" : ttt,       (numeric) The lock time\n"
            "  \"vin\" : [               (array of json objects)\n"
            "     {\n"
            "       \"txid\": \"id\",    (string) The transaction id\n"
            "       \"vout\": n,         (numeric) The output number\n"
            "       \"scriptSig\": {     (json object) The script\n"
            "         \"asm\": \"asm\",  (string) asm\n"
            "         \"hex\": \"hex\"   (string) hex\n"
            "       },\n"
            "       \"txinwitness\": [\"hex\", ...] (array of string) hex-encoded witness data (if any)\n"
            "       \"sequence\": n     (numeric) The script sequence number\n"
            "     }\n"
            "     ,...\n"
            "  ],\n"
            "  \"vout\" : [             (array of json objects)\n"
            "     {\n"
            "       \"value\" : x.xxx,            (numeric) The value in KRISTA\n"
            "       \"n\" : n,                    (numeric) index\n"
            "       \"scriptPubKey\" : {          (json object)\n"
            "         \"asm\" : \"asm\",          (string) the asm\n"
            "         \"hex\" : \"hex\",          (string) the hex\n"
            "         \"reqSigs\" : n,            (numeric) The required sigs\n"
            "         \"type\" : \"pubkeyhash\",  (string) The type, eg 'pubkeyhash'\n"
            "         \"addresses\" : [           (json array of string)\n"
            "           \"12tvKAXCxZjSmdNbao16dKXC8tRWfcF5oc\"   (string) KRISTA address\n"
            "           ,...\n"
            "         ]\n"
            "       }\n"
            "     }\n"
            "     ,...\n"
            "  ],\n"
            "}\n"

            "\nExamples:\n" +
            HelpExampleCli("decoderawtransaction", "\"hexstring\"") + HelpExampleRpc("decoderawtransaction", "\"hexstring\""));

    LOCK(cs_main);
    RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VSTR)(UniValue::VBOOL), true);

    CTransaction tx;
    const std::string& hexTx = request.params[0].get_str();
    if (request.params.size() > 1 && !request.params[1].isNull()) {
        const bool isWitness = request.params[1].get_bool();
        if (isWitness) {
            if (!DecodeHexTx(tx, hexTx, false)) {
                throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "TX decode failed");
            }
        } else {
            if (!IsHex(hexTx)) {
                throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "TX decode failed");
            }
            const std::vector<unsigned char> txData(ParseHex(hexTx));
            CDataStream ssData(txData, SER_NETWORK, PROTOCOL_VERSION | SERIALIZE_TRANSACTION_NO_WITNESS);
            try {
                ssData >> tx;
                if (!ssData.empty()) {
                    throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "TX decode failed");
                }
            } catch (const std::exception&) {
                throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "TX decode failed");
            }
        }
    } else if (!DecodeHexTx(tx, hexTx, true)) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "TX decode failed");
    }

    UniValue result(UniValue::VOBJ);
    TxToJSON(tx, UINT256_ZERO, result);

    return result;
}

UniValue decodescript(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "decodescript \"hex\"\n"
            "\nDecode a hex-encoded script.\n"

            "\nArguments:\n"
            "1. \"hex\"     (string) the hex encoded script\n"

            "\nResult:\n"
            "{\n"
            "  \"asm\":\"asm\",   (string) Script public key\n"
            "  \"hex\":\"hex\",   (string) hex encoded public key\n"
            "  \"type\":\"type\", (string) The output type\n"
            "  \"reqSigs\": n,    (numeric) The required signatures\n"
            "  \"addresses\": [   (json array of string)\n"
            "     \"address\"     (string) KRISTA address\n"
            "     ,...\n"
            "  ],\n"
            "  \"p2sh\",\"address\" (string) address of P2SH script wrapping this redeem script (not returned if the script is already a P2SH).\n"
            "  \"segwit\": {        (json object) Result of a witness script public key wrapping this redeem script (not returned if the script is a P2SH or witness).\n"
            "    \"asm\":\"asm\",   (string) String representation of the script public key\n"
            "    \"hex\":\"hex\",   (string) Hex string of the script public key\n"
            "    \"type\":\"type\", (string) The type of the script public key\n"
            "    \"reqSigs\": n,    (numeric) The required signatures\n"
            "    \"addresses\": [   (json array of string)\n"
            "      \"address\"      (string) KRISTA address\n"
            "      ,...\n"
            "    ],\n"
            "    \"p2sh-segwit\":\"address\" (string) address of the P2SH script wrapping this witness redeem script\n"
            "  }\n"
            "}\n"

            "\nExamples:\n" +
            HelpExampleCli("decodescript", "\"hexstring\"") + HelpExampleRpc("decodescript", "\"hexstring\""));

    LOCK(cs_main);
    RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VSTR));

    UniValue r(UniValue::VOBJ);
    CScript script;
    if (request.params[0].get_str().size() > 0) {
        std::vector<unsigned char> scriptData(ParseHexV(request.params[0], "argument"));
        script = CScript(scriptData.begin(), scriptData.end());
    } else {
        // Empty scripts are valid
    }
    ScriptPubKeyToJSON(script, r, false);

    if (!script.IsPayToScriptHash()) {
        r.push_back(Pair("p2sh", EncodeDestination(CScriptID(script))));
        int witVer = 0;
        std::vector<unsigned char> witProg;
        if (!script.IsWitnessProgram(witVer, witProg)) {
            CScript witnessScript = GetScriptForWitness(script);
            UniValue segwit(UniValue::VOBJ);
            ScriptPubKeyToJSON(witnessScript, segwit, true);
            segwit.push_back(Pair("p2sh-segwit", EncodeDestination(CScriptID(witnessScript))));
            r.push_back(Pair("segwit", segwit));
        }
    }
    return r;
}

UniValue compilemescal(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "compilemescal \"json\"\n"
            "\nCompile a MESCAL JSON contract to script hex.\n"
            "Supports optional root field \"target\": \"legacy\" (default, OP_CHECKMULTISIG) or \"tapscript\" (BIP-342 OP_CHECKSIGADD + x-only pubkeys).\n"
            "\nArguments:\n"
            "1. \"json\"     (string, required) the MESCAL JSON contract string\n"
            "\nResult:\n"
            "\"hex\"          (string) hex encoded scriptPubKey\n"
        );

    RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VSTR));

    std::string jsonStr = request.params[0].get_str();
    std::string errorStr;
    CScript script = CMescal::Compile(jsonStr, errorStr);
    if (!errorStr.empty()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "MESCAL Compilation failed: " + errorStr);
    }

    return HexStr(script.begin(), script.end());
}

UniValue decompilemescal(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "decompilemescal \"hex\"\n"
            "\nDecompile a hex-encoded script back to MESCAL JSON.\n"
            "\nArguments:\n"
            "1. \"hex\"      (string, required) the hex encoded scriptPubKey\n"
            "\nResult:\n"
            "\"json\"         (object) MESCAL JSON representation\n"
        );

    RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VSTR));

    std::string hexStr = request.params[0].get_str();
    if (!IsHex(hexStr)) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid hex string");
    }

    std::vector<unsigned char> scriptData = ParseHex(hexStr);
    CScript script(scriptData.begin(), scriptData.end());

    std::string errorStr;
    UniValue result = CMescal::Decompile(script, errorStr);
    if (!errorStr.empty()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "MESCAL Decompilation failed: " + errorStr);
    }

    return result;
}

UniValue compilemescaltotaproot(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 2)
        throw std::runtime_error(
            "compilemescaltotaproot \"json\" \"internal_pubkey\"\n"
            "\nCompile a MESCAL JSON contract to a Non-SegWit Taproot script-path structure (BIP-341/342).\n"
            "Multi-signature roles compile to BIP-342 OP_CHECKSIG / OP_CHECKSIGADD chains, supporting both 32-byte x-only Schnorr and 33/65-byte ECDSA pubkeys.\n"
            "\nArguments:\n"
            "1. \"json\"             (string, required) the MESCAL JSON contract string\n"
            "2. \"internal_pubkey\"   (string, required) 32-byte hex-encoded internal public key (x-only)\n"
            "\nResult:\n"
            "{\n"
            "  \"address\" : \"address\",       (string) P2TR address\n"
            "  \"scriptPubKey\" : \"hex\",      (string) output scriptPubKey hex\n"
            "  \"leafScript\" : \"hex\",        (string) leaf script hex\n"
            "  \"controlBlock\" : \"hex\"       (string) witness control block hex\n"
            "}\n"
        );

    RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VSTR)(UniValue::VSTR));

    std::string jsonStr = request.params[0].get_str();
    std::string internalPubKeyHex = request.params[1].get_str();

    if (!IsHex(internalPubKeyHex) || internalPubKeyHex.size() != 64) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "internal_pubkey must be 32-byte hex");
    }

    std::vector<unsigned char> internalPubKeyBytes = ParseHex(internalPubKeyHex);
    CXOnlyPubKey P(internalPubKeyBytes.data(), 32);
    if (!P.IsFullyValid()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "invalid internal_pubkey");
    }

    std::string errorStr;
    CScript script = CMescal::Compile(jsonStr, errorStr, MescalCompileTarget::TAPSCRIPT);
    if (!errorStr.empty()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "MESCAL Compilation failed: " + errorStr);
    }
    if (script.empty() || script.size() > MAX_SCRIPT_ELEMENT_SIZE) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Compiled MESCAL script size must be 1..520 bytes for Taproot witness spendability");
    }
    CScript::const_iterator pc = script.begin();
    opcodetype opcode;
    while (pc < script.end()) {
        if (!script.GetOp(pc, opcode)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Compiled MESCAL script contains malformed opcodes");
        }
        if (opcode == OP_CHECKMULTISIG || opcode == OP_CHECKMULTISIGVERIFY) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "OP_CHECKMULTISIG is disabled in Tapscript (BIP342); use legacy P2SH or Tapscript CHECKSIG/CHECKSIGADD patterns");
        }
    }

    uint8_t leaf_version = 0xc0;

    unsigned char tag_hash[32];
    CSHA256 shaTapLeaf;
    shaTapLeaf.Write((const unsigned char*)"TapLeaf", 7);
    shaTapLeaf.Finalize(tag_hash);

    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << leaf_version;
    ss << script;

    CSHA256 sha;
    sha.Write(tag_hash, 32);
    sha.Write(tag_hash, 32);
    if (ss.size() > 0) {
        sha.Write((const unsigned char*)&ss[0], ss.size());
    }
    unsigned char leaf_hash_bytes[32];
    sha.Finalize(leaf_hash_bytes);
    uint256 leaf_hash(std::vector<unsigned char>(leaf_hash_bytes, leaf_hash_bytes + 32));

    bool parity = false;
    CPubKey Q = P.CreateTapTweak(&leaf_hash, &parity);
    if (!Q.IsValid()) {
        throw JSONRPCError(RPC_INTERNAL_ERROR, "Failed to tweak Taproot output public key");
    }

    CXOnlyPubKey Q_xonly(Q);
    if (!Q_xonly.IsFullyValid()) {
        throw JSONRPCError(RPC_INTERNAL_ERROR, "Tweaked Taproot output public key is invalid");
    }
    WitnessV1Taproot dest(Q_xonly);

    CScript scriptPubKey = GetScriptForDestination(dest);

    std::vector<unsigned char> control_block(33);
    control_block[0] = leaf_version | (parity ? 1 : 0);
    memcpy(&control_block[1], P.begin(), 32);

    UniValue r(UniValue::VOBJ);
    r.push_back(Pair("address", EncodeDestination(dest)));
    r.push_back(Pair("scriptPubKey", HexStr(scriptPubKey)));
    r.push_back(Pair("leafScript", HexStr(script)));
    r.push_back(Pair("controlBlock", HexStr(control_block)));

    return r;
}

/** Pushes a JSON object for script verification or signing errors to vErrorsRet. */
static void TxInErrorToJSON(const CTxIn& txin, UniValue& vErrorsRet, const std::string& strMessage)
{
    UniValue entry(UniValue::VOBJ);
    entry.push_back(Pair("txid", txin.prevout.hash.ToString()));
    entry.push_back(Pair("vout", (uint64_t)txin.prevout.n));
    UniValue witness(UniValue::VARR);
    for (unsigned int i = 0; i < txin.scriptWitness.stack.size(); i++) {
        witness.push_back(HexStr(txin.scriptWitness.stack[i].begin(), txin.scriptWitness.stack[i].end()));
    }
    entry.push_back(Pair("witness", witness));
    entry.push_back(Pair("scriptSig", HexStr(txin.scriptSig.begin(), txin.scriptSig.end())));
    entry.push_back(Pair("sequence", (uint64_t)txin.nSequence));
    entry.push_back(Pair("error", strMessage));
    vErrorsRet.push_back(entry);
}

UniValue fundrawtransaction(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "fundrawtransaction \"hexstring\" ( options )\n"
            "\nAdd inputs to a transaction until it has enough in value to meet its out value.\n"
            "This will not modify existing inputs, and will add one change output to the outputs.\n"
            "Note that inputs which were signed may need to be resigned after completion since in/outputs have been added.\n"
            "The inputs added will not be signed, use signrawtransaction for that.\n"
            "Note that all existing inputs must have their previous output transaction be in the wallet.\n"
            "Note that all inputs selected must be of standard form and P2SH scripts must be "
            "in the wallet using importaddress or addmultisigaddress (to calculate fees).\n"
            "You can see whether this is the case by checking the \"solvable\" field in the listunspent output.\n"
            "Only pay-to-pubkey, multisig, and P2SH versions thereof are currently supported for watch-only\n"

            "\nArguments:\n"
            "1. \"hexstring\"    (string, required) The hex string of the raw transaction\n"
            "2. options          (object, optional)\n"
            "   {\n"
            "     \"changeAddress\"     (string, optional, default pool address) The KRISTA address to receive the change\n"
            "     \"changePosition\"    (numeric, optional, default random) The index of the change output\n"
            "     \"change_type\"       (string, optional, default=\"legacy\") The output type to use. Options are \"legacy\", \"p2sh-segwit\", \"bech32\", and \"bech32m\".\n"
            "     \"includeWatching\"   (boolean, optional, default false) Also select inputs which are watch only\n"
            "     \"lockUnspents\"      (boolean, optional, default false) Lock selected unspent outputs\n"
            "     \"feeRate\"           (numeric, optional, default 0=estimate) Set a specific feerate (KRISTA per KB)\n"
            "   }\n"
            "\nResult:\n"
            "{\n"
            "  \"hex\":       \"value\", (string)  The resulting raw transaction (hex-encoded string)\n"
            "  \"fee\":       n,         (numeric) The fee added to the transaction\n"
            "  \"changepos\": n          (numeric) The position of the added change output, or -1\n"
            "}\n"
            "\"hex\"             \n"
            "\nExamples:\n"
            "\nCreate a transaction with no inputs\n"
            + HelpExampleCli("createrawtransaction", "\"[]\" \"{\\\"myaddress\\\":0.01}\"") +
            "\nAdd sufficient unsigned inputs to meet the output value\n"
            + HelpExampleCli("fundrawtransaction", "\"rawtransactionhex\"") +
            "\nSign the transaction\n"
            + HelpExampleCli("signrawtransaction", "\"fundedtransactionhex\"") +
            "\nSend the transaction\n"
            + HelpExampleCli("sendrawtransaction", "\"signedtransactionhex\"")
            );

    std::shared_ptr<CWallet> pwallet = g_wallet_manager.GetPrimaryWallet();
    if (!pwallet)
        throw std::runtime_error("wallet not initialized");

    RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VSTR));

    CTxDestination changeAddress = CNoDestination();
    int changePosition = -1;
    std::string changeType;
    bool includeWatching = false;
    bool lockUnspents = false;
    CFeeRate feeRate = CFeeRate(0);
    bool overrideEstimatedFeerate = false;

    if (request.params.size() > 1) {
        RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VSTR)(UniValue::VOBJ));
        UniValue options = request.params[1];
        RPCTypeCheckObj(options, boost::assign::map_list_of("changeAddress", UniValue::VSTR)("changePosition", UniValue::VNUM)("change_type", UniValue::VSTR)("includeWatching", UniValue::VBOOL)("lockUnspents", UniValue::VBOOL)("feeRate", UniValue::VNUM), true, true);

        if (options.exists("changeAddress")) {
            changeAddress = DecodeDestination(options["changeAddress"].get_str());

            if (!IsValidDestination(changeAddress))
                throw JSONRPCError(RPC_INVALID_PARAMETER, "changeAddress must be a valid KRISTA address");
        }

        if (options.exists("changePosition"))
            changePosition = options["changePosition"].get_int();

        if (options.exists("change_type")) {
            changeType = options["change_type"].get_str();
            if (changeType != "legacy" && changeType != "p2sh-segwit" && changeType != "bech32" && changeType != "bech32m") {
                throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Unknown change type '%s'", changeType));
            }
        }

        if (options.exists("includeWatching"))
            includeWatching = options["includeWatching"].get_bool();

        if (options.exists("lockUnspents"))
            lockUnspents = options["lockUnspents"].get_bool();

        if (options.exists("feeRate")) {
            feeRate = CFeeRate(AmountFromValue(options["feeRate"]));
            overrideEstimatedFeerate = true;
        }
    }

    // parse hex string from parameter
    CTransaction origTx;
    if (!DecodeHexTx(origTx, request.params[0].get_str(), true))
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "TX decode failed");

    if (origTx.vout.size() == 0)
        throw JSONRPCError(RPC_INVALID_PARAMETER, "TX must have at least one output");

    if (changePosition != -1 && (changePosition < 0 || (unsigned int) changePosition > origTx.vout.size()))
        throw JSONRPCError(RPC_INVALID_PARAMETER, "changePosition out of bounds");

    CMutableTransaction tx(origTx);
    CAmount nFeeOut;
    std::string strFailReason;
    if(!pwallet->FundTransaction(tx, nFeeOut, overrideEstimatedFeerate, feeRate, changePosition, strFailReason, includeWatching, lockUnspents, changeAddress, changeType))
        throw JSONRPCError(RPC_INTERNAL_ERROR, strFailReason);

    UniValue result(UniValue::VOBJ);
    result.push_back(Pair("hex", EncodeHexTx(tx)));
    result.push_back(Pair("changepos", changePosition));
    result.push_back(Pair("fee", ValueFromAmount(nFeeOut)));

    return result;
}

class CMergedKeyStore final : public CKeyStore
{
private:
    const CKeyStore& first;
    const CKeyStore& second;

public:
    CMergedKeyStore(const CKeyStore& firstIn, const CKeyStore& secondIn) : first(firstIn), second(secondIn) {}
    bool AddKeyPubKey(const CKey&, const CPubKey&) override { return false; }
    bool AddCScript(const CScript&) override { return false; }
    bool AddWitnessScript(const CScript&) override { return false; }
    bool AddWatchOnly(const CScript&) override { return false; }
    bool RemoveWatchOnly(const CScript&) override { return false; }
    bool HaveKey(const CKeyID& address) const override { return first.HaveKey(address) || second.HaveKey(address); }
    bool GetKey(const CKeyID& address, CKey& keyOut) const override { return first.GetKey(address, keyOut) || second.GetKey(address, keyOut); }
    void GetKeys(std::set<CKeyID>& setAddress) const override {
        first.GetKeys(setAddress);
        std::set<CKeyID> extra;
        second.GetKeys(extra);
        setAddress.insert(extra.begin(), extra.end());
    }
    bool GetPubKey(const CKeyID& address, CPubKey& vchPubKeyOut) const override { return first.GetPubKey(address, vchPubKeyOut) || second.GetPubKey(address, vchPubKeyOut); }
    bool HaveCScript(const CScriptID& hash) const override { return first.HaveCScript(hash) || second.HaveCScript(hash); }
    bool GetCScript(const CScriptID& hash, CScript& redeemScriptOut) const override { return first.GetCScript(hash, redeemScriptOut) || second.GetCScript(hash, redeemScriptOut); }
    bool GetWitnessScript(const uint256& hash, CScript& witnessScriptOut) const override { return first.GetWitnessScript(hash, witnessScriptOut) || second.GetWitnessScript(hash, witnessScriptOut); }
    bool HaveWatchOnly(const CScript& dest) const override { return first.HaveWatchOnly(dest) || second.HaveWatchOnly(dest); }
    bool HaveWatchOnly() const override { return first.HaveWatchOnly() || second.HaveWatchOnly(); }
    bool GetTaprootSpendInfo(const CXOnlyPubKey& outputKey, TaprootSpendInfo& infoOut) const override {
        return first.GetTaprootSpendInfo(outputKey, infoOut) || second.GetTaprootSpendInfo(outputKey, infoOut);
    }
};

UniValue signrawtransaction(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 4)
        throw std::runtime_error(
            "signrawtransaction \"hexstring\" ( [{\"txid\":\"id\",\"vout\":n,\"scriptPubKey\":\"hex\",\"redeemScript\":\"hex\"},...] [\"privatekey1\",...] sighashtype )\n"
            "\nSign inputs for raw transaction (serialized, hex-encoded).\n"
            "The second optional argument (may be null) is an array of previous transaction outputs that\n"
            "this transaction depends on but may not yet be in the block chain.\n"
            "The third optional argument (may be null) is an array of base58-encoded private\n"
            "keys that, if given, will be the only keys used to sign the transaction.\n"
#ifdef ENABLE_WALLET
            + HelpRequiringPassphrase() + "\n"
#endif

            "\nArguments:\n"
            "1. \"hexstring\"     (string, required) The transaction hex string\n"
            "2. \"prevtxs\"       (string, optional) An json array of previous dependent transaction outputs\n"
            "     [               (json array of json objects, or 'null' if none provided)\n"
            "       {\n"
            "         \"txid\":\"id\",             (string, required) The transaction id\n"
            "         \"vout\":n,                  (numeric, required) The output number\n"
            "         \"scriptPubKey\": \"hex\",   (string, required) script key\n"
            "         \"redeemScript\": \"hex\"    (string, required for P2SH) redeem script\n"
            "         \"amount\": value            (numeric, required) The amount spent\n"
            "       }\n"
            "       ,...\n"
            "    ]\n"
            "3. \"privatekeys\"     (string, optional) A json array of base58-encoded private keys for signing\n"
            "    [                  (json array of strings, or 'null' if none provided)\n"
            "      \"privatekey\"   (string) private key in base58-encoding\n"
            "      ,...\n"
            "    ]\n"
            "4. \"sighashtype\"     (string, optional, default=ALL) The signature hash type. Must be one of\n"
            "       \"ALL\"\n"
            "       \"NONE\"\n"
            "       \"SINGLE\"\n"
            "       \"ALL|ANYONECANPAY\"\n"
            "       \"NONE|ANYONECANPAY\"\n"
            "       \"SINGLE|ANYONECANPAY\"\n"

            "\nResult:\n"
            "{\n"
            "  \"hex\" : \"value\",           (string) The hex-encoded raw transaction with signature(s)\n"
            "  \"complete\" : true|false,   (boolean) If the transaction has a complete set of signatures\n"
            "  \"errors\" : [                 (json array of objects) Script verification errors (if there are any)\n"
            "    {\n"
            "      \"txid\" : \"hash\",           (string) The hash of the referenced, previous transaction\n"
            "      \"vout\" : n,                (numeric) The index of the output to spent and used as input\n"
            "      \"scriptSig\" : \"hex\",       (string) The hex-encoded signature script\n"
            "      \"sequence\" : n,            (numeric) Script sequence number\n"
            "      \"error\" : \"text\"           (string) Verification or signing error related to the input\n"
            "    }\n"
            "    ,...\n"
            "  ]\n"
            "}\n"

            "\nExamples:\n" +
            HelpExampleCli("signrawtransaction", "\"myhex\"") + HelpExampleRpc("signrawtransaction", "\"myhex\""));

#ifdef ENABLE_WALLET
    std::shared_ptr<CWallet> pwallet = g_wallet_manager.GetPrimaryWallet();
    LOCK2(cs_main, pwallet ? &pwallet->cs_wallet : NULL);
#else
    LOCK(cs_main);
#endif
    RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VSTR)(UniValue::VARR)(UniValue::VARR)(UniValue::VSTR), true);

    std::vector<unsigned char> txData(ParseHexV(request.params[0], "argument 1"));
    CDataStream ssData(txData, SER_NETWORK, PROTOCOL_VERSION);
    std::vector<CMutableTransaction> txVariants;
    while (!ssData.empty()) {
        try {
            CMutableTransaction tx;
            ssData >> tx;
            txVariants.push_back(tx);
        } catch (const std::exception&) {
            throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "TX decode failed");
        }
    }

    if (txVariants.empty())
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "Missing transaction");

    // mergedTx will end up with all the signatures; it
    // starts as a clone of the rawtx:
    CMutableTransaction mergedTx(txVariants[0]);
    for (const CMutableTransaction& txv : txVariants) {
        if (txv.vin.size() != mergedTx.vin.size()) {
            throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "Transaction variants have differing input counts");
        }
    }

    // Fetch previous transactions (inputs):
    std::map<COutPoint, std::pair<CScript, CAmount>> mapPrevOut; // todo: check why do we have this for regtest..
    if (Params().IsRegTestNet()) {
        for (const CTxIn &txbase : mergedTx.vin)
        {
            CTransaction tempTx;
            uint256 hashBlock;
            if (GetTransaction(txbase.prevout.hash, tempTx, hashBlock, true) && txbase.prevout.n < tempTx.vout.size()) {
                // Copy results into mapPrevOut:
                mapPrevOut[txbase.prevout] = std::make_pair(tempTx.vout[txbase.prevout.n].scriptPubKey, tempTx.vout[txbase.prevout.n].nValue);
            }
        }
    }
    CCoinsView viewDummy;
    CCoinsViewCache view(&viewDummy);
    {
        LOCK2(cs_main, mempool.cs);
        if (!pcoinsTip) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "Coins view not available");
        }
        CCoinsViewCache& viewChain = *pcoinsTip;
        CCoinsViewMemPool viewMempool(&viewChain, mempool);
        view.SetBackend(viewMempool); // temporarily switch cache backend to db+mempool view

        for (const CTxIn& txin : mergedTx.vin) {
            view.AccessCoin(txin.prevout); // Load entries from viewChain into view; can fail.
        }

        view.SetBackend(viewDummy); // switch back to avoid locking mempool for too long
    }

    bool fGivenKeys = false;
    CBasicKeyStore tempKeystore;
    if (request.params.size() > 2 && !request.params[2].isNull()) {
        fGivenKeys = true;
        UniValue keys = request.params[2].get_array();
        for (unsigned int idx = 0; idx < keys.size(); idx++) {
            UniValue k = keys[idx];
            std::string strKey = k.get_str();
            CKey key = DecodeSecret(strKey);
            if (!strKey.empty()) {
                memory_cleanse(&strKey[0], strKey.size());
            }
            if (!key.IsValid())
                throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid private key");
            tempKeystore.AddKey(key);
        }
    }
#ifdef ENABLE_WALLET
    else if (pwallet && (pwallet->IsLocked() || pwallet->fWalletUnlockStaking))
        throw JSONRPCError(RPC_WALLET_UNLOCK_NEEDED, "Error: Please enter the wallet passphrase with walletpassphrase first.");
#endif

    // Add previous txouts given in the RPC call:
    if (request.params.size() > 1 && !request.params[1].isNull()) {
        UniValue prevTxs = request.params[1].get_array();
        for (unsigned int idx = 0; idx < prevTxs.size(); idx++) {
            const UniValue& p = prevTxs[idx];
            if (!p.isObject())
                throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "expected object with {\"txid'\",\"vout\",\"scriptPubKey\"}");

            UniValue prevOut = p.get_obj();

            RPCTypeCheckObj(prevOut, boost::assign::map_list_of("txid", UniValue::VSTR)("vout", UniValue::VNUM)("scriptPubKey", UniValue::VSTR));
            RPCTypeCheckObj(prevOut, boost::assign::map_list_of("redeemScript", UniValue::VSTR)("witnessScript", UniValue::VSTR)("amount", UniValue::VNUM), true, false);

            uint256 txid = ParseHashO(prevOut, "txid");

            int nOut = find_value(prevOut, "vout").get_int();
            if (nOut < 0)
                throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "vout must be positive");

            COutPoint out(txid, nOut);
            std::vector<unsigned char> pkData(ParseHexO(prevOut, "scriptPubKey"));
            CScript scriptPubKey(pkData.begin(), pkData.end());

            CScript redeemScript;
            if (scriptPubKey.IsPayToScriptHash()) {
                UniValue v = find_value(prevOut, "redeemScript");
                if (!v.isNull()) {
                    std::vector<unsigned char> rsData(ParseHexV(v, "redeemScript"));
                    redeemScript = CScript(rsData.begin(), rsData.end());
                    tempKeystore.AddCScript(redeemScript);
                }
            }
            if (prevOut.exists("witnessScript")) {
                UniValue v = find_value(prevOut, "witnessScript");
                if (!v.isNull()) {
                    std::vector<unsigned char> wsData(ParseHexV(v, "witnessScript"));
                    CScript witnessScript(wsData.begin(), wsData.end());
                    tempKeystore.AddWitnessScript(witnessScript);
                }
            }

            {
                const Coin& coin = view.AccessCoin(out);
                if (!coin.IsSpent()) {
                    if (coin.out.scriptPubKey != scriptPubKey) {
                        std::string err("Previous output scriptPubKey mismatch:\n");
                        err = err + ScriptToAsmStr(coin.out.scriptPubKey) + "\nvs:\n"+
                            ScriptToAsmStr(scriptPubKey);
                        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, err);
                    }
                    if (prevOut.exists("amount") && !find_value(prevOut, "amount").isNull()) {
                        const CAmount amountParam = AmountFromValue(find_value(prevOut, "amount"));
                        if (amountParam != coin.out.nValue) {
                            throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "Previous output value mismatch");
                        }
                    }
                } else {
                    Coin newcoin;
                    newcoin.out.scriptPubKey = scriptPubKey;
                    newcoin.nHeight = 1;
                    if (prevOut.exists("amount") && !find_value(prevOut, "amount").isNull()) {
                        newcoin.out.nValue = AmountFromValue(find_value(prevOut, "amount"));
                    } else {
                        int witVer = 0;
                        std::vector<unsigned char> witProg;
                        if (scriptPubKey.IsWitnessProgram(witVer, witProg) ||
                            (scriptPubKey.IsPayToScriptHash() && redeemScript.IsWitnessProgram(witVer, witProg))) {
                            throw JSONRPCError(RPC_INVALID_PARAMETER, "Missing amount");
                        }
                        newcoin.out.nValue = 0;
                    }
                    view.AddCoin(out, std::move(newcoin), true);
                }
            }
        }
    }

#ifdef ENABLE_WALLET
    std::unique_ptr<CMergedKeyStore> mergedKeystore;
    const CKeyStore* pKeystore = &tempKeystore;
    if (!fGivenKeys && pwallet) {
        mergedKeystore.reset(new CMergedKeyStore(tempKeystore, *pwallet));
        pKeystore = mergedKeystore.get();
    }
    const CKeyStore& keystore = *pKeystore;
#else
    const CKeyStore& keystore = tempKeystore;
#endif

    int nHashType = SIGHASH_ALL;
    if (request.params.size() > 3 && !request.params[3].isNull()) {
        static std::map<std::string, int> mapSigHashValues =
            boost::assign::map_list_of
            (std::string("DEFAULT"), int(0))
            (std::string("ALL"), int(SIGHASH_ALL))
            (std::string("ALL|ANYONECANPAY"), int(SIGHASH_ALL|SIGHASH_ANYONECANPAY))
            (std::string("NONE"), int(SIGHASH_NONE))
            (std::string("NONE|ANYONECANPAY"), int(SIGHASH_NONE|SIGHASH_ANYONECANPAY))
            (std::string("SINGLE"), int(SIGHASH_SINGLE))
            (std::string("SINGLE|ANYONECANPAY"), int(SIGHASH_SINGLE|SIGHASH_ANYONECANPAY))
            ;
        std::string strHashType = request.params[3].get_str();
        if (mapSigHashValues.count(strHashType))
            nHashType = mapSigHashValues[strHashType];
        else
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid sighash param");
    }

    bool fHashSingle = ((nHashType & ~SIGHASH_ANYONECANPAY) == SIGHASH_SINGLE);

    // Script verification errors
    UniValue vErrors(UniValue::VARR);

    // Use CTransaction for the constant parts of the
    // transaction to avoid rehashing.
    const CTransaction txConst(mergedTx);
    PrecomputedTransactionData precomTxData(txConst);
    std::vector<CTxOut> spentOutputs(txConst.vin.size());
    bool fHaveAllUtxos = !txConst.vin.empty();
    for (size_t j = 0; j < txConst.vin.size(); ++j) {
        const COutPoint& prevout = txConst.vin[j].prevout;
        const Coin& coin = view.AccessCoin(prevout);
        if (Params().IsRegTestNet() && mapPrevOut.count(prevout) != 0) {
            spentOutputs[j] = CTxOut(mapPrevOut[prevout].second, mapPrevOut[prevout].first);
        } else if (!coin.IsSpent()) {
            spentOutputs[j] = coin.out;
        } else {
            fHaveAllUtxos = false;
            break;
        }
    }
    std::vector<CTxOut> spentOutputsCopy;
    if (fHaveAllUtxos) {
        spentOutputsCopy = spentOutputs;
        precomTxData.Init(txConst, std::move(spentOutputs));
    }

    // Sign what we can:
    bool fAnyScriptSigModified = false;
    for (unsigned int i = 0; i < mergedTx.vin.size(); i++) {
        CTxIn& txin = mergedTx.vin[i];
        const Coin& coin = view.AccessCoin(txin.prevout);
        if (Params().IsRegTestNet()) {
            if (mapPrevOut.count(txin.prevout) == 0 && coin.IsSpent())
            {
                TxInErrorToJSON(txin, vErrors, "Input not found");
                continue;
            }
        } else {
            if (coin.IsSpent()) {
                TxInErrorToJSON(txin, vErrors, "Input not found or already spent");
                continue;
            }
        }

        const CScript& prevPubKey = (Params().IsRegTestNet() && mapPrevOut.count(txin.prevout) != 0 ? mapPrevOut[txin.prevout].first : coin.out.scriptPubKey);
        const CAmount& amount = (Params().IsRegTestNet() && mapPrevOut.count(txin.prevout) != 0 ? mapPrevOut[txin.prevout].second : coin.out.nValue);

        txin.scriptSig.clear();
        txin.scriptWitness.SetNull();

        SignatureData sigdata;
        if (fHaveAllUtxos) {
            const TransactionSignatureChecker checker(&txConst, i, amount, precomTxData);
            if (!fHashSingle || (i < mergedTx.vout.size())) {
                const TransactionSignatureCreator creator(&keystore, &txConst, i, amount, precomTxData, nHashType);
                ProduceSignature(creator, prevPubKey, sigdata);
            }
            for (const CMutableTransaction& txv : txVariants) {
                if (i < txv.vin.size()) {
                    sigdata = CombineSignatures(prevPubKey, checker, sigdata, DataFromTransaction(txv, i));
                }
            }
            UpdateTransaction(mergedTx, i, sigdata);
            if (mergedTx.vin[i].scriptSig != txConst.vin[i].scriptSig) {
                fAnyScriptSigModified = true;
            }
            ScriptError serror = SCRIPT_ERR_OK;
            if (!VerifyScript(txin.scriptSig, prevPubKey, &txin.scriptWitness, STANDARD_SCRIPT_VERIFY_FLAGS, checker, &serror)) {
                TxInErrorToJSON(txin, vErrors, ScriptErrorString(serror));
            }
        } else {
            const TransactionSignatureChecker checker(&txConst, i, amount);
            if (!fHashSingle || (i < mergedTx.vout.size())) {
                const TransactionSignatureCreator creator(&keystore, &txConst, i, amount, nHashType);
                ProduceSignature(creator, prevPubKey, sigdata);
            }
            for (const CMutableTransaction& txv : txVariants) {
                if (i < txv.vin.size()) {
                    sigdata = CombineSignatures(prevPubKey, checker, sigdata, DataFromTransaction(txv, i));
                }
            }
            UpdateTransaction(mergedTx, i, sigdata);
            if (mergedTx.vin[i].scriptSig != txConst.vin[i].scriptSig) {
                fAnyScriptSigModified = true;
            }
            ScriptError serror = SCRIPT_ERR_OK;
            if (!VerifyScript(txin.scriptSig, prevPubKey, &txin.scriptWitness, STANDARD_SCRIPT_VERIFY_FLAGS, checker, &serror)) {
                TxInErrorToJSON(txin, vErrors, ScriptErrorString(serror));
            }
        }
    }
    if (vErrors.empty() && fAnyScriptSigModified && fHaveAllUtxos) {
        const CTransaction txFinalConst(mergedTx);
        PrecomputedTransactionData finalPrecom(txFinalConst);
        finalPrecom.Init(txFinalConst, std::move(spentOutputsCopy));
        for (unsigned int i = 0; i < mergedTx.vin.size(); i++) {
            const CTxIn& txin = mergedTx.vin[i];
            const Coin& coin = view.AccessCoin(txin.prevout);
            const CScript& prevPubKey = (Params().IsRegTestNet() && mapPrevOut.count(txin.prevout) != 0 ? mapPrevOut[txin.prevout].first : coin.out.scriptPubKey);
            const CAmount& amount = (Params().IsRegTestNet() && mapPrevOut.count(txin.prevout) != 0 ? mapPrevOut[txin.prevout].second : coin.out.nValue);
            const TransactionSignatureChecker finalChecker(&txFinalConst, i, amount, finalPrecom);
            ScriptError serror = SCRIPT_ERR_OK;
            if (!VerifyScript(txin.scriptSig, prevPubKey, &txin.scriptWitness, STANDARD_SCRIPT_VERIFY_FLAGS, finalChecker, &serror)) {
                TxInErrorToJSON(txin, vErrors, ScriptErrorString(serror));
            }
        }
    }
    bool fComplete = vErrors.empty();

    UniValue result(UniValue::VOBJ);
    result.push_back(Pair("hex", EncodeHexTx(mergedTx)));
    result.push_back(Pair("complete", fComplete));
    if (!vErrors.empty()) {
        result.push_back(Pair("errors", vErrors));
    }

    return result;
}

UniValue sendrawtransaction(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 3)
        throw std::runtime_error(
            "sendrawtransaction \"hexstring\" ( allowhighfees )\n"
            "\nSubmits raw transaction (serialized, hex-encoded) to local node and network.\n"
            "\nAlso see createrawtransaction and signrawtransaction calls.\n"

            "\nArguments:\n"
            "1. \"hexstring\"    (string, required) The hex string of the raw transaction)\n"
            "2. allowhighfees    (boolean, optional, default=false) Allow high fees\n"

            "\nResult:\n"
            "\"hex\"             (string) The transaction hash in hex\n"

            "\nExamples:\n"
            "\nCreate a transaction\n" +
            HelpExampleCli("createrawtransaction", "\"[{\\\"txid\\\" : \\\"mytxid\\\",\\\"vout\\\":0}]\" \"{\\\"myaddress\\\":0.01}\"") +
            "Sign the transaction, and get back the hex\n" + HelpExampleCli("signrawtransaction", "\"myhex\"") +
            "\nSend the transaction (signed hex)\n" + HelpExampleCli("sendrawtransaction", "\"signedhex\"") +
            "\nAs a json rpc call\n" + HelpExampleRpc("sendrawtransaction", "\"signedhex\""));

    RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VSTR)(UniValue::VBOOL));

    // parse hex string from parameter
    CTransaction tx;
    if (!DecodeHexTx(tx, request.params[0].get_str()))
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "TX decode failed");
    uint256 hashTx = tx.GetHash();

    bool fOverrideFees = false;
    if (request.params.size() > 1)
        fOverrideFees = request.params[1].get_bool();

    AssertLockNotHeld(cs_main);
    {
        LOCK(cs_main);
        if (!pcoinsTip) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "Coins view not available");
        }
        CCoinsViewCache& view = *pcoinsTip;
        bool fHaveChain = false;
        for (size_t o = 0; !fHaveChain && o < tx.vout.size(); o++) {
            const Coin& existingCoin = view.AccessCoin(COutPoint(hashTx, o));
            fHaveChain = !existingCoin.IsSpent();
        }
        bool fHaveMempool = mempool.exists(hashTx);
        if (!fHaveMempool && !fHaveChain) {
            // push to local node and sync with wallets
            CValidationState state;
            bool fMissingInputs;
            if (!AcceptToMemoryPool(mempool, state, tx, false, &fMissingInputs, false, !fOverrideFees)) {
                if (state.IsInvalid()) {
                    throw JSONRPCError(RPC_TRANSACTION_REJECTED, strprintf("%i: %s", state.GetRejectCode(), state.GetRejectReason()));
                } else {
                    if (fMissingInputs) {
                        throw JSONRPCError(RPC_TRANSACTION_ERROR, "Missing inputs");
                    }
                    throw JSONRPCError(RPC_TRANSACTION_ERROR, state.GetRejectReason());
                }
            }
        } else if (fHaveChain) {
            throw JSONRPCError(RPC_TRANSACTION_ALREADY_IN_CHAIN, "transaction already in block chain");
        }
    }
    if(!g_connman)
        throw JSONRPCError(RPC_CLIENT_P2P_DISABLED, "Error: Peer-to-peer functionality missing or disabled");

    const uint256& wtxid = tx.GetWitnessHash();
    g_connman->ForEachNode([&hashTx, &wtxid](CNode* pnode)
    {
        pnode->PushTxInventory(hashTx, wtxid);
    });
    return hashTx.GetHex();
}

static UniValue TapBip32PathsToJSON(const std::map<CXOnlyPubKey, std::pair<std::set<uint256>, KeyOriginInfo>>& pathsMap)
{
    UniValue paths(UniValue::VARR);
    for (const auto& kv : pathsMap) {
        UniValue p(UniValue::VOBJ);
        p.pushKV("pubkey", HexStr(kv.first.begin(), kv.first.end()));
        p.pushKV("master_fingerprint", HexStr(kv.second.second.fingerprint, kv.second.second.fingerprint + 4));
        p.pushKV("path", kv.second.second.pathToString());
        UniValue hashes(UniValue::VARR);
        for (const uint256& lh : kv.second.first) {
            hashes.push_back(HexStr(lh.begin(), lh.end()));
        }
        p.pushKV("leaf_hashes", hashes);
        paths.push_back(p);
    }
    return paths;
}

static UniValue MuSig2ParticipantsToJSON(const std::map<CPubKey, std::vector<CPubKey>>& partMap)
{
    UniValue arr(UniValue::VARR);
    for (const auto& kv : partMap) {
        UniValue obj(UniValue::VOBJ);
        obj.pushKV("aggregate_pubkey", HexStr(kv.first));
        UniValue parts(UniValue::VARR);
        for (const CPubKey& pk : kv.second) {
            parts.push_back(HexStr(pk));
        }
        obj.pushKV("participant_pubkeys", parts);
        arr.push_back(obj);
    }
    return arr;
}

static UniValue MuSig2SessionItemsToJSON(const std::map<MuSig2SessionKey, std::vector<unsigned char>>& itemsMap, const char* valField)
{
    UniValue arr(UniValue::VARR);
    for (const auto& kv : itemsMap) {
        UniValue obj(UniValue::VOBJ);
        obj.pushKV("participant_pubkey", HexStr(kv.first.participant_pubkey));
        obj.pushKV("aggregate_pubkey", HexStr(kv.first.agg_pubkey));
        if (kv.first.has_leaf_hash) {
            obj.pushKV("leaf_hash", HexStr(kv.first.leaf_hash.begin(), kv.first.leaf_hash.end()));
        }
        obj.pushKV(valField, HexStr(kv.second));
        arr.push_back(obj);
    }
    return arr;
}

UniValue decodepsbt(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "decodepsbt \"psbt\"\n"
            "\nReturn a JSON object representing the serialized, base64-encoded partially signed KristaTech transaction.\n"
            "\nArguments:\n"
            "1. \"psbt\"            (string, required) The PSBT base64 string\n");

    RPCTypeCheck(request.params, {UniValue::VSTR});
    PartiallySignedTransaction psbt;
    std::string error;
    if (!DecodeBase64PSBT(psbt, request.params[0].get_str(), error)) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, error);
    }
    if (psbt.inputs.size() > 4096 || psbt.outputs.size() > 4096) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "PSBT input/output count exceeds maximum (4096)");
    }

    UniValue result(UniValue::VOBJ);
    UniValue tx_univ(UniValue::VOBJ);
    TxToUniv(psbt.tx, UINT256_ZERO, tx_univ);
    result.pushKV("tx", tx_univ);

    const Consensus::Params& consensus = Params().GetConsensus();
    UniValue inputs(UniValue::VARR);
    CAmount total_in = 0;
    bool have_all_utxos = true;
    bool fee_overflow = false;
    for (size_t i = 0; i < psbt.inputs.size(); ++i) {
        const PSBTInput& in = psbt.inputs[i];
        UniValue in_obj(UniValue::VOBJ);
        if (in.has_non_witness_utxo) {
            UniValue non_wit(UniValue::VOBJ);
            TxToUniv(in.non_witness_utxo, UINT256_ZERO, non_wit);
            in_obj.pushKV("non_witness_utxo", non_wit);
        }
        if (in.HasWitnessUtxo()) {
            UniValue wit(UniValue::VOBJ);
            wit.pushKV("amount", ValueFromAmount(in.witness_utxo.nValue));
            UniValue spk(UniValue::VOBJ);
            ScriptPubKeyToJSON(in.witness_utxo.scriptPubKey, spk, true);
            wit.pushKV("scriptPubKey", spk);
            in_obj.pushKV("witness_utxo", wit);
        }
        CTxOut utxo;
        if (psbt.GetInputUTXO(utxo, static_cast<int>(i))) {
            if (!consensus.MoneyRange(utxo.nValue) || total_in > consensus.nMaxMoneyOut - utxo.nValue) {
                fee_overflow = true;
            } else {
                total_in += utxo.nValue;
            }
        } else {
            have_all_utxos = false;
        }
        if (!in.partial_sigs.empty()) {
            UniValue sigs(UniValue::VOBJ);
            for (const auto& kv : in.partial_sigs) {
                sigs.pushKV(HexStr(kv.second.first), HexStr(kv.second.second));
            }
            in_obj.pushKV("partial_signatures", sigs);
        }
        if (in.HasSighashType()) {
            std::string strSighash;
            switch (in.sighash_type) {
            case 0: strSighash = "DEFAULT"; break;
            case SIGHASH_ALL: strSighash = "ALL"; break;
            case SIGHASH_NONE: strSighash = "NONE"; break;
            case SIGHASH_SINGLE: strSighash = "SINGLE"; break;
            case SIGHASH_ALL | SIGHASH_ANYONECANPAY: strSighash = "ALL|ANYONECANPAY"; break;
            case SIGHASH_NONE | SIGHASH_ANYONECANPAY: strSighash = "NONE|ANYONECANPAY"; break;
            case SIGHASH_SINGLE | SIGHASH_ANYONECANPAY: strSighash = "SINGLE|ANYONECANPAY"; break;
            default: strSighash = strprintf("UNKNOWN(0x%x)", static_cast<uint32_t>(in.sighash_type)); break;
            }
            in_obj.pushKV("sighash", strSighash);
        }
        if (!in.redeem_script.empty()) {
            UniValue rs(UniValue::VOBJ);
            ScriptPubKeyToJSON(in.redeem_script, rs, false);
            in_obj.pushKV("redeem_script", rs);
        }
        if (!in.witness_script.empty()) {
            UniValue ws(UniValue::VOBJ);
            ScriptPubKeyToJSON(in.witness_script, ws, false);
            in_obj.pushKV("witness_script", ws);
        }
        if (!in.hd_keypaths.empty()) {
            UniValue paths(UniValue::VARR);
            for (const auto& kv : in.hd_keypaths) {
                UniValue p(UniValue::VOBJ);
                p.pushKV("pubkey", HexStr(kv.second.first));
                p.pushKV("master_fingerprint", HexStr(kv.second.second.fingerprint, kv.second.second.fingerprint + 4));
                p.pushKV("path", kv.second.second.pathToString());
                paths.push_back(p);
            }
            in_obj.pushKV("bip32_derivs", paths);
        }
        if (!in.final_script_sig.empty()) {
            UniValue fs(UniValue::VOBJ);
            fs.pushKV("asm", ScriptToAsmStr(in.final_script_sig));
            fs.pushKV("hex", HexStr(in.final_script_sig));
            in_obj.pushKV("final_scriptSig", fs);
        }
        if (!in.final_script_witness.IsNull()) {
            UniValue fsw(UniValue::VARR);
            for (const auto& item : in.final_script_witness.stack) {
                fsw.push_back(HexStr(item.begin(), item.end()));
            }
            in_obj.pushKV("final_scriptwitness", fsw);
        }
        if (!in.tap_key_sig.empty()) {
            in_obj.pushKV("taproot_key_path_sig", HexStr(in.tap_key_sig));
        }
        if (!in.m_tap_script_sigs.empty()) {
            UniValue ssigs(UniValue::VARR);
            for (const auto& kv : in.m_tap_script_sigs) {
                UniValue sobj(UniValue::VOBJ);
                sobj.pushKV("pubkey", HexStr(kv.first.first.begin(), kv.first.first.end()));
                sobj.pushKV("leaf_hash", HexStr(kv.first.second.begin(), kv.first.second.end()));
                sobj.pushKV("sig", HexStr(kv.second));
                ssigs.push_back(sobj);
            }
            in_obj.pushKV("taproot_script_path_sigs", ssigs);
        }
        if (!in.m_tap_leaf_scripts.empty()) {
            UniValue tscripts(UniValue::VARR);
            for (const auto& kv : in.m_tap_leaf_scripts) {
                UniValue lobj(UniValue::VOBJ);
                UniValue cbs(UniValue::VARR);
                cbs.push_back(HexStr(kv.first));
                lobj.pushKV("control_blocks", cbs);
                lobj.pushKV("script", HexStr(kv.second.first.begin(), kv.second.first.end()));
                lobj.pushKV("asm", ScriptToAsmStr(kv.second.first));
                lobj.pushKV("leaf_ver", static_cast<int>(kv.second.second));
                tscripts.push_back(lobj);
            }
            in_obj.pushKV("taproot_scripts", tscripts);
        }
        if (!in.m_tap_bip32_paths.empty()) {
            in_obj.pushKV("taproot_bip32_derivs", TapBip32PathsToJSON(in.m_tap_bip32_paths));
        }
        if (!in.tap_internal_key.IsNull()) {
            in_obj.pushKV("taproot_internal_key", HexStr(in.tap_internal_key.begin(), in.tap_internal_key.end()));
        }
        if (!in.m_tap_merkle_root.IsNull()) {
            in_obj.pushKV("taproot_merkle_root", HexStr(in.m_tap_merkle_root.begin(), in.m_tap_merkle_root.end()));
        }
        if (!in.m_musig2_participants.empty()) {
            in_obj.pushKV("musig2_participant_pubkeys", MuSig2ParticipantsToJSON(in.m_musig2_participants));
        }
        if (!in.m_musig2_pubnonces.empty()) {
            in_obj.pushKV("musig2_pubnonces", MuSig2SessionItemsToJSON(in.m_musig2_pubnonces, "pubnonce"));
        }
        if (!in.m_musig2_partial_sigs.empty()) {
            in_obj.pushKV("musig2_partial_sigs", MuSig2SessionItemsToJSON(in.m_musig2_partial_sigs, "partial_sig"));
        }
        inputs.push_back(in_obj);
    }
    result.pushKV("inputs", inputs);

    UniValue outputs(UniValue::VARR);
    CAmount total_out = 0;
    for (size_t i = 0; i < psbt.outputs.size(); ++i) {
        const CAmount outVal = psbt.tx.vout[i].nValue;
        if (!consensus.MoneyRange(outVal) || total_out > consensus.nMaxMoneyOut - outVal) {
            fee_overflow = true;
        } else {
            total_out += outVal;
        }
        const PSBTOutput& out = psbt.outputs[i];
        UniValue out_obj(UniValue::VOBJ);
        if (!out.redeem_script.empty()) {
            UniValue rs(UniValue::VOBJ);
            ScriptPubKeyToJSON(out.redeem_script, rs, false);
            out_obj.pushKV("redeem_script", rs);
        }
        if (!out.witness_script.empty()) {
            UniValue ws(UniValue::VOBJ);
            ScriptPubKeyToJSON(out.witness_script, ws, false);
            out_obj.pushKV("witness_script", ws);
        }
        if (!out.hd_keypaths.empty()) {
            UniValue paths(UniValue::VARR);
            for (const auto& kv : out.hd_keypaths) {
                UniValue p(UniValue::VOBJ);
                p.pushKV("pubkey", HexStr(kv.second.first));
                p.pushKV("master_fingerprint", HexStr(kv.second.second.fingerprint, kv.second.second.fingerprint + 4));
                p.pushKV("path", kv.second.second.pathToString());
                paths.push_back(p);
            }
            out_obj.pushKV("bip32_derivs", paths);
        }
        if (!out.tap_internal_key.IsNull()) {
            out_obj.pushKV("taproot_internal_key", HexStr(out.tap_internal_key.begin(), out.tap_internal_key.end()));
        }
        if (!out.m_tap_tree.empty()) {
            UniValue tree(UniValue::VARR);
            for (const TapTreeLeaf& leaf : out.m_tap_tree) {
                UniValue lobj(UniValue::VOBJ);
                lobj.pushKV("depth", static_cast<int>(leaf.depth));
                lobj.pushKV("leaf_ver", static_cast<int>(leaf.leaf_version));
                lobj.pushKV("script", HexStr(leaf.script.begin(), leaf.script.end()));
                lobj.pushKV("asm", ScriptToAsmStr(leaf.script));
                tree.push_back(lobj);
            }
            out_obj.pushKV("taproot_tree", tree);
        }
        if (!out.m_tap_bip32_paths.empty()) {
            out_obj.pushKV("taproot_bip32_derivs", TapBip32PathsToJSON(out.m_tap_bip32_paths));
        }
        if (!out.m_musig2_participants.empty()) {
            out_obj.pushKV("musig2_participant_pubkeys", MuSig2ParticipantsToJSON(out.m_musig2_participants));
        }
        outputs.push_back(out_obj);
    }
    result.pushKV("outputs", outputs);
    if (have_all_utxos && !fee_overflow && consensus.MoneyRange(total_in) && consensus.MoneyRange(total_out) && total_in >= total_out) {
        result.pushKV("fee", ValueFromAmount(total_in - total_out));
    }
    return result;
}

UniValue createpsbt(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 2 || request.params.size() > 3)
        throw std::runtime_error(
            "createpsbt [{\"txid\":\"id\",\"vout\":n},...] [{\"address\":amount},...] ( locktime )\n"
            "\nCreates a transaction in the Partially Signed Transaction format (BIP174).\n");

    JSONRPCRequest subReq = request;
    UniValue rawHexVal = createrawtransaction(subReq);
    CTransaction txDec;
    if (!DecodeHexTx(txDec, rawHexVal.get_str(), true)) {
        throw JSONRPCError(RPC_INTERNAL_ERROR, "Failed to decode created raw transaction");
    }
    CMutableTransaction mtx(txDec);
    PartiallySignedTransaction psbt(mtx);
    return EncodeBase64PSBT(psbt);
}

UniValue converttopsbt(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "converttopsbt \"hexstring\" ( permitsigdata )\n"
            "\nConverts a network serialized transaction to a PSBT.\n");

    RPCTypeCheck(request.params, {UniValue::VSTR, UniValue::VBOOL}, true);
    CTransaction txDec;
    if (!DecodeHexTx(txDec, request.params[0].get_str(), true)) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "TX decode failed");
    }
    CMutableTransaction mtx(txDec);
    bool permitsig = (request.params.size() > 1 && !request.params[1].isNull() && request.params[1].get_bool());
    for (CTxIn& txin : mtx.vin) {
        if (!txin.scriptSig.empty() || !txin.scriptWitness.IsNull()) {
            if (!permitsig) {
                throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "Inputs must not have scriptSigs or witness data");
            }
            txin.scriptSig.clear();
            txin.scriptWitness.SetNull();
        }
    }
    PartiallySignedTransaction psbt(mtx);
    return EncodeBase64PSBT(psbt);
}

UniValue combinepsbt(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "combinepsbt [\"psbt\",...]\n"
            "\nCombine multiple partially signed KristaTech transactions into one transaction.\n");

    RPCTypeCheck(request.params, {UniValue::VARR});
    const UniValue txs = request.params[0].get_array();
    if (txs.empty()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Parameter 'txs' cannot be empty");
    }
    if (txs.size() > 64) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Too many PSBTs to combine (max 64)");
    }
    PartiallySignedTransaction merged;
    for (unsigned int i = 0; i < txs.size(); ++i) {
        if (!txs[i].isStr()) {
            throw JSONRPCError(RPC_TYPE_ERROR, "PSBT array elements must be base64 strings");
        }
        PartiallySignedTransaction psbt;
        std::string error;
        if (!DecodeBase64PSBT(psbt, txs[i].get_str(), error)) {
            throw JSONRPCError(RPC_DESERIALIZATION_ERROR, error);
        }
        if (psbt.inputs.size() > 4096 || psbt.outputs.size() > 4096) {
            throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "PSBT input/output count exceeds maximum (4096)");
        }
        if (i == 0) {
            merged = psbt;
        } else if (!merged.Merge(psbt)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "PSBTs not compatible or conflicting input fields");
        }
    }
    if (!merged.IsSane()) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "Combined PSBT is not sane (conflicting UTXO types)");
    }
    return EncodeBase64PSBT(merged);
}

UniValue finalizepsbt(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "finalizepsbt \"psbt\" ( extract )\n"
            "\nFinalize the inputs of a PSBT. If complete, returns the extracted hex transaction.\n");

    RPCTypeCheck(request.params, {UniValue::VSTR, UniValue::VBOOL}, true);
    PartiallySignedTransaction psbt;
    std::string error;
    if (!DecodeBase64PSBT(psbt, request.params[0].get_str(), error)) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, error);
    }
    if (psbt.inputs.size() > 4096 || psbt.outputs.size() > 4096) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "PSBT input/output count exceeds maximum (4096)");
    }
    bool extract = (request.params.size() > 1 && !request.params[1].isNull()) ? request.params[1].get_bool() : true;
    CMutableTransaction mtx;
    const bool complete = FinalizePSBT(psbt);
    UniValue result(UniValue::VOBJ);
    if (complete && extract) {
        mtx = psbt.tx;
        for (size_t i = 0; i < mtx.vin.size(); ++i) {
            mtx.vin[i].scriptSig = psbt.inputs[i].final_script_sig;
            mtx.vin[i].scriptWitness = psbt.inputs[i].final_script_witness;
        }
        result.pushKV("hex", EncodeHexTx(mtx));
    } else {
        result.pushKV("psbt", EncodeBase64PSBT(psbt));
    }
    result.pushKV("complete", complete);
    return result;
}

UniValue utxoupdatepsbt(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "utxoupdatepsbt \"psbt\"\n"
            "\nUpdates all inputs in a PSBT with UTXO data from the UTXO set.\n");

    RPCTypeCheck(request.params, {UniValue::VSTR});
    PartiallySignedTransaction psbt;
    std::string error;
    if (!DecodeBase64PSBT(psbt, request.params[0].get_str(), error)) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, error);
    }
    if (psbt.inputs.size() > 4096 || psbt.outputs.size() > 4096) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "PSBT input/output count exceeds maximum (4096)");
    }
    LOCK2(cs_main, mempool.cs);
    if (!pcoinsTip) {
        throw JSONRPCError(RPC_INTERNAL_ERROR, "UTXO set not available");
    }
    CCoinsViewMemPool viewMempool(pcoinsTip, mempool);
    CCoinsViewCache view(&viewMempool);
    for (size_t i = 0; i < psbt.inputs.size(); ++i) {
        const Coin& coin = view.AccessCoin(psbt.tx.vin[i].prevout);
        if (psbt.inputs[i].has_non_witness_utxo || psbt.inputs[i].HasWitnessUtxo()) {
            CTxOut existingOut;
            if (!psbt.GetInputUTXO(existingOut, static_cast<int>(i))) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("PSBT input %u contains malformed UTXO metadata", static_cast<unsigned>(i)));
            }
            if (!coin.IsSpent() && (existingOut.nValue != coin.out.nValue || existingOut.scriptPubKey != coin.out.scriptPubKey)) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("PSBT input %u UTXO does not match on-chain/mempool output", static_cast<unsigned>(i)));
            }
            continue;
        }
        if (!coin.IsSpent()) {
            const CScript& spk = coin.out.scriptPubKey;
            int witVer = 0;
            std::vector<unsigned char> witProg;
            const bool isWit = spk.IsWitnessProgram(witVer, witProg);
            const bool isTaproot = isWit && witVer == 1 && witProg.size() == 32;
            if (isTaproot) {
                psbt.inputs[i].witness_utxo = coin.out;
                psbt.inputs[i].has_witness_utxo = true;
            } else {
                CTransaction txPrev;
                uint256 hashBlock;
                if (GetTransaction(psbt.tx.vin[i].prevout.hash, txPrev, hashBlock, true) &&
                    txPrev.GetHash() == psbt.tx.vin[i].prevout.hash &&
                    psbt.tx.vin[i].prevout.n < txPrev.vout.size()) {
                    psbt.inputs[i].non_witness_utxo = txPrev;
                    psbt.inputs[i].has_non_witness_utxo = true;
                } else if (isWit) {
                    psbt.inputs[i].witness_utxo = coin.out;
                    psbt.inputs[i].has_witness_utxo = true;
                }
            }
        }
    }
    return EncodeBase64PSBT(psbt);
}

UniValue analyzepsbt(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "analyzepsbt \"psbt\"\n"
            "\nAnalyzes and provides information about the current status of a PSBT and its inputs.\n");

    RPCTypeCheck(request.params, {UniValue::VSTR});
    PartiallySignedTransaction psbt;
    std::string error;
    if (!DecodeBase64PSBT(psbt, request.params[0].get_str(), error)) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, error);
    }
    if (psbt.inputs.size() > 4096 || psbt.outputs.size() > 4096) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "PSBT input/output count exceeds maximum (4096)");
    }

    UniValue result(UniValue::VOBJ);
    UniValue inputs_arr(UniValue::VARR);
    bool all_have_utxo = true;
    bool all_final = true;
    for (size_t i = 0; i < psbt.inputs.size(); ++i) {
        UniValue in_obj(UniValue::VOBJ);
        CTxOut utxo;
        const bool has_utxo = psbt.GetInputUTXO(utxo, static_cast<int>(i));
        const bool is_final = !psbt.inputs[i].final_script_sig.empty() || !psbt.inputs[i].final_script_witness.IsNull();
        in_obj.pushKV("has_utxo", has_utxo);
        in_obj.pushKV("is_final", is_final);
        if (!has_utxo) {
            all_have_utxo = false;
            in_obj.pushKV("next", "updater");
        } else if (!is_final) {
            all_final = false;
            const bool hasSig = !psbt.inputs[i].partial_sigs.empty() ||
                                !psbt.inputs[i].tap_key_sig.empty() ||
                                !psbt.inputs[i].m_tap_script_sigs.empty() ||
                                !psbt.inputs[i].m_musig2_partial_sigs.empty();
            in_obj.pushKV("next", hasSig ? "finalizer" : "signer");
        }
        inputs_arr.push_back(in_obj);
    }
    result.pushKV("inputs", inputs_arr);
    if (!all_have_utxo) {
        result.pushKV("next", "updater");
    } else if (!all_final) {
        result.pushKV("next", "signer");
    } else {
        result.pushKV("next", "extractor");
    }
    return result;
}

UniValue testmempoolaccept(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "testmempoolaccept [\"rawtx\",...] ( maxfeerate )\n"
            "\nReturns result of mempool acceptance tests indicating if raw transaction(s) (serialized, hex-encoded) would be accepted by mempool.\n"
            "\nDoes not add transactions to the mempool.\n"

            "\nArguments:\n"
            "1. rawtxs          (array, required) An array of hex strings of raw transactions.\n"
            "2. maxfeerate      (numeric, optional, default=0.10) Reject transactions whose fee rate is higher than this value (in " + CURRENCY_UNIT + "/kB). Set to 0 to accept any fee rate.\n"

            "\nResult:\n"
            "[                   (array) The result of the mempool acceptance test for each raw transaction in the input array.\n"
            "  {\n"
            "    \"txid\"           (string) The transaction hash in hex\n"
            "    \"wtxid\"          (string) The transaction witness hash in hex\n"
            "    \"allowed\"        (boolean) Whether the transaction would be accepted to the mempool\n"
            "    \"vsize\"          (numeric, optional) Virtual transaction size as defined in BIP 141 (present if allowed)\n"
            "    \"fees\": {        (object, optional) Transaction fees (present if allowed)\n"
            "      \"base\"         (numeric) Transaction fee in " + CURRENCY_UNIT + "\n"
            "    },\n"
            "    \"reject-reason\"  (string, optional) Rejection reason (present if not allowed)\n"
            "  }\n"
            "]\n"

            "\nExamples:\n"
            + HelpExampleCli("testmempoolaccept", "\"[\\\"signedhex\\\"]\"")
            + HelpExampleRpc("testmempoolaccept", "[\"signedhex\"]"));

    RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VARR)(UniValue::VNUM), true);
    const UniValue& rawtxs = request.params[0].get_array();
    if (rawtxs.empty()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "rawtxs must be a non-empty array");
    }

    CAmount maxFeeRateAmount = COIN / 10; // default 0.10 KRISTA/kB
    if (request.params.size() > 1 && !request.params[1].isNull()) {
        maxFeeRateAmount = AmountFromValue(request.params[1]);
        if (maxFeeRateAmount < 0) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "maxfeerate cannot be negative");
        }
    }
    const CFeeRate maxFeeRate(maxFeeRateAmount);

    std::vector<CTransaction> txs;
    txs.reserve(rawtxs.size());
    for (unsigned int i = 0; i < rawtxs.size(); ++i) {
        if (!rawtxs[i].isStr()) {
            throw JSONRPCError(RPC_TYPE_ERROR, "Expected hex string in rawtxs array");
        }
        CTransaction tx;
        if (!DecodeHexTx(tx, rawtxs[i].get_str())) {
            throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "TX decode failed");
        }
        txs.push_back(std::move(tx));
    }

    UniValue results(UniValue::VARR);
    LOCK(cs_main);
    if (!pcoinsTip) {
        throw JSONRPCError(RPC_INTERNAL_ERROR, "Coins view not available");
    }

    for (const CTransaction& tx : txs) {
        UniValue entry(UniValue::VOBJ);
        entry.pushKV("txid", tx.GetHash().GetHex());
        entry.pushKV("wtxid", tx.GetWitnessHash().GetHex());

        CValidationState state;
        bool fMissingInputs = false;
        CAmount nFees = 0;
        unsigned int nVSize = 0;
        bool fAllowed = TestMempoolAccept(mempool, state, tx, &fMissingInputs, &nFees, &nVSize);
        std::string rejectReason;
        if (!fAllowed) {
            if (fMissingInputs && !state.IsInvalid()) {
                rejectReason = "missing-inputs";
            } else {
                rejectReason = state.GetRejectReason();
                if (rejectReason.empty()) {
                    rejectReason = "rejected";
                }
            }
        } else if (maxFeeRate.GetFeePerK() > 0 && nFees > maxFeeRate.GetFee(nVSize)) {
            fAllowed = false;
            rejectReason = "max-fee-exceeded";
        }

        entry.pushKV("allowed", fAllowed);
        if (fAllowed) {
            entry.pushKV("vsize", static_cast<int64_t>(nVSize));
            UniValue feesObj(UniValue::VOBJ);
            feesObj.pushKV("base", ValueFromAmount(nFees));
            entry.pushKV("fees", feesObj);
        } else {
            entry.pushKV("reject-reason", rejectReason);
        }
        results.push_back(entry);
    }

    return results;
}

UniValue submitpackage(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "submitpackage [\"rawtx\",...] ( maxfeerate )\n"
            "\nSubmit a package of raw transactions (serialized, hex-encoded) to local node and network (BIP-331 / 1P1C / TRUC / P2A).\n"
            "\nArguments:\n"
            "1. package         (array, required) An array of hex strings of raw transactions (topologically sorted parents-before-children).\n"
            "2. maxfeerate      (numeric, optional, default=0.10) Reject packages/transactions whose fee rate is higher than this value (in " + CURRENCY_UNIT + "/kB). Set to 0 to disable cap.\n"
            "\nResult:\n"
            "{\n"
            "  \"package_msg\": \"str\",            (string) Package validation status (\"success\" or error reason)\n"
            "  \"tx-results\": {\n"
            "    \"wtxid\": {\n"
            "      \"txid\": \"hex\",               (string) Transaction id\n"
            "      \"vsize\": n,                  (numeric, optional) Virtual transaction size\n"
            "      \"fees\": {                    (object, optional)\n"
            "        \"base\": n.nnnnnnnn,        (numeric) Base fee in " + CURRENCY_UNIT + "\n"
            "        \"effective-feerate\": n,    (numeric) Effective package/tx feerate in " + CURRENCY_UNIT + "/kB\n"
            "        \"effective-includes\": []   (array) wtxids sharing this effective feerate\n"
            "      },\n"
            "      \"error\": \"str\"               (string, optional) Rejection reason\n"
            "    }\n"
            "  },\n"
            "  \"replaced-transactions\": [\"txid\", ...] (array) Evicted conflicting txids\n"
            "}\n"
            "\nExamples:\n"
            + HelpExampleCli("submitpackage", "\"[\\\"parenthex\\\",\\\"childhex\\\"]\"")
            + HelpExampleRpc("submitpackage", "[\"parenthex\",\"childhex\"]"));

    RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VARR)(UniValue::VNUM), true);
    const UniValue& rawtxs = request.params[0].get_array();
    if (rawtxs.empty()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "package must be a non-empty array");
    }

    CAmount maxFeeRateAmount = COIN / 10; // default 0.10 KRISTA/kB
    if (request.params.size() > 1 && !request.params[1].isNull()) {
        maxFeeRateAmount = AmountFromValue(request.params[1]);
        if (maxFeeRateAmount < 0) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "maxfeerate cannot be negative");
        }
    }
    const CFeeRate maxFeeRate(maxFeeRateAmount);

    std::vector<CTransaction> txns;
    txns.reserve(rawtxs.size());
    for (unsigned int i = 0; i < rawtxs.size(); ++i) {
        if (!rawtxs[i].isStr()) {
            throw JSONRPCError(RPC_TYPE_ERROR, "Expected hex string in package array");
        }
        CTransaction tx;
        if (!DecodeHexTx(tx, rawtxs[i].get_str())) {
            throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "TX decode failed");
        }
        txns.push_back(std::move(tx));
    }

    PackageMempoolAcceptResult pkgRes;
    std::vector<CTransaction> vAccepted;
    {
        LOCK(cs_main);
        if (!pcoinsTip) {
            throw JSONRPCError(RPC_INTERNAL_ERROR, "Coins view not available");
        }
        AcceptPackage(mempool, txns, pkgRes, false, maxFeeRate, &vAccepted);
    }

    if (g_connman) {
        for (const CTransaction& acceptedTx : vAccepted) {
            const uint256& txid = acceptedTx.GetHash();
            const uint256& wtxid = acceptedTx.GetWitnessHash();
            g_connman->ForEachNode([&txid, &wtxid](CNode* pnode) {
                pnode->PushTxInventory(txid, wtxid);
            });
        }
    }

    UniValue txResultsObj(UniValue::VOBJ);
    for (const PackageTxResult& r : pkgRes.txResults) {
        UniValue entry(UniValue::VOBJ);
        entry.pushKV("txid", r.txid.GetHex());
        if (r.accepted) {
            entry.pushKV("vsize", static_cast<int64_t>(r.vsize));
            UniValue feesObj(UniValue::VOBJ);
            feesObj.pushKV("base", ValueFromAmount(r.baseFee));
            feesObj.pushKV("effective-feerate", ValueFromAmount(r.effectiveFeeRate.GetFeePerK()));
            UniValue includesArr(UniValue::VARR);
            if (!r.effectiveIncludes.empty()) {
                for (const uint256& wid : r.effectiveIncludes) {
                    includesArr.push_back(wid.GetHex());
                }
            } else {
                includesArr.push_back(r.wtxid.GetHex());
            }
            feesObj.pushKV("effective-includes", includesArr);
            entry.pushKV("fees", feesObj);
        } else {
            entry.pushKV("error", r.rejectReason);
        }
        txResultsObj.pushKV(r.wtxid.GetHex(), entry);
    }

    UniValue replacedArr(UniValue::VARR);
    for (const uint256& repTxid : pkgRes.replacedTxids) {
        replacedArr.push_back(repTxid.GetHex());
    }

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("package_msg", pkgRes.packageMsg);
    ret.pushKV("tx-results", txResultsObj);
    ret.pushKV("replaced-transactions", replacedArr);
    return ret;
}
