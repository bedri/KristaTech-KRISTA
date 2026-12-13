// Copyright (c) 2010 Satoshi Nakamoto
// Copyright (c) 2009-2014 The Bitcoin developers
// Copyright (c) 2014-2015 The Dash developers
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "base58.h"
#include "clientversion.h"
#include "external_signer.h"
#include "httpserver.h"
#include "init.h"
#include "main.h"
#include "masternode-sync.h"
#include "net.h"
#include "netbase.h"
#include "policy/policy.h"
#include "rpc/server.h"
#include "script/descriptor.h"
#include "script/ismine.h"
#include "script/standard.h"
#include "silentpayments.h"
#include "timedata.h"
#include "util.h"
#include "util/bip322.h"
#ifdef ENABLE_WALLET
#include "wallet/wallet.h"
#include "wallet/walletdb.h"
#include "wallet/walletmanager.h"
#endif

#include <limits>
#include <stdint.h>

#include <boost/assign/list_of.hpp>

#include <univalue.h>


/**
 * @note Do not add or change anything in the information returned by this
 * method. `getinfo` exists for backwards-compatibility only. It combines
 * information from wildly different sources in the program, which is a mess,
 * and is thus planned to be deprecated eventually.
 *
 * Based on the source of the information, new information should be added to:
 * - `getblockchaininfo`,
 * - `getnetworkinfo` or
 * - `getwalletinfo`
 *
 * Or alternatively, create a specific query method for the information.
 **/
UniValue getinfo(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "getinfo\n"
            "\nReturns an object containing various state info.\n"

            "\nResult:\n"
            "{\n"
            "  \"version\": xxxxx,             (numeric) the server version\n"
            "  \"protocolversion\": xxxxx,     (numeric) the protocol version\n"
            "  \"walletversion\": xxxxx,       (numeric) the wallet version\n"
            "  \"balance\": xxxxxxx,           (numeric) the total KRISTA balance of the wallet\n"
            "  \"staking status\": true|false, (boolean) if the wallet is staking or not\n"
            "  \"blocks\": xxxxxx,             (numeric) the current number of blocks processed in the server\n"
            "  \"timeoffset\": xxxxx,          (numeric) the time offset\n"
            "  \"connections\": xxxxx,         (numeric) the number of connections\n"
            "  \"proxy\": \"host:port\",       (string, optional) the proxy used by the server\n"
            "  \"difficulty\": xxxxxx,         (numeric) the current difficulty\n"
            "  \"testnet\": true|false,        (boolean) if the server is using testnet or not\n"
            "  \"moneysupply\" : \"supply\"    (numeric) The money supply when this block was added to the blockchain\n"
            "  \"keypoololdest\": xxxxxx,      (numeric) the timestamp (seconds since GMT epoch) of the oldest pre-generated key in the key pool\n"
            "  \"keypoolsize\": xxxx,          (numeric) how many new keys are pre-generated\n"
            "  \"unlocked_until\": ttt,        (numeric) the timestamp in seconds since epoch (midnight Jan 1 1970 GMT) that the wallet is unlocked for transfers, or 0 if the wallet is locked\n"
            "  \"paytxfee\": x.xxxx,           (numeric) the transaction fee set in KRISTA/kb\n"
            "  \"relayfee\": x.xxxx,           (numeric) minimum relay fee for non-free transactions in KRISTA/kb\n"
            "  \"errors\": \"...\"             (string) any error messages\n"
            "}\n"

            "\nExamples:\n" +
            HelpExampleCli("getinfo", "") + HelpExampleRpc("getinfo", ""));

#ifdef ENABLE_WALLET
    std::shared_ptr<CWallet> pwallet = g_wallet_manager.GetPrimaryWallet();
    LOCK2(cs_main, pwallet ? &pwallet->cs_wallet : NULL);
#else
    LOCK(cs_main);
#endif

    std::string services;
    if (g_connman) {
        for (int i = 0; i < 64; i++) {
            uint64_t check = uint64_t{1} << i;
            if (g_connman->GetLocalServices() & check) {
                switch (check) {
                    case NODE_NETWORK:
                        services+= "NETWORK/";
                        break;
                    case NODE_WITNESS:
                        services+= "WITNESS/";
                        break;
                    case NODE_BLOOM:
                    case NODE_BLOOM_WITHOUT_MN:
                        services+= "BLOOM/";
                        break;
                    case NODE_COMPACT_FILTERS:
                        services+= "COMPACT_FILTERS/";
                        break;
                    case NODE_NETWORK_LIMITED:
                        services+= "NETWORK_LIMITED/";
                        break;
                    case NODE_P2P_V2:
                        services+= "P2P_V2/";
                        break;
                    default:
                        services+= "UNKNOWN/";
                }
            }
        }
    }

    proxyType proxy;
    GetProxy(NET_IPV4, proxy);

    UniValue obj(UniValue::VOBJ);
    obj.push_back(Pair("version", CLIENT_VERSION));
    obj.push_back(Pair("protocolversion", PROTOCOL_VERSION));
    obj.push_back(Pair("services", services));
#ifdef ENABLE_WALLET
    if (pwallet) {
        obj.push_back(Pair("walletversion", pwallet->GetVersion()));
        obj.push_back(Pair("balance", ValueFromAmount(pwallet->GetAvailableBalance())));
        obj.push_back(Pair("staking status", (pwallet->pStakerStatus && pwallet->pStakerStatus->IsActive() ?
                                                "Staking Active" :
                                                "Staking Not Active")));
    }
#endif
    obj.push_back(Pair("blocks", (int)chainActive.Height()));
    obj.push_back(Pair("timeoffset", GetTimeOffset()));
    if(g_connman)
        obj.push_back(Pair("connections", (int)g_connman->GetNodeCount(CConnman::CONNECTIONS_ALL)));
    obj.push_back(Pair("proxy", (proxy.IsValid() ? proxy.proxy.ToStringIPPort() : std::string())));
    obj.push_back(Pair("difficulty", (double)GetDifficulty()));
    obj.push_back(Pair("testnet", Params().NetworkID() == CBaseChainParams::TESTNET));

    // During inital block verification chainActive.Tip() might be not yet initialized
    if (chainActive.Tip() == NULL) {
        obj.push_back(Pair("status", "Blockchain information not yet available"));
        return obj;
    }

    obj.push_back(Pair("moneysupply",ValueFromAmount(nMoneySupply)));

#ifdef ENABLE_WALLET
    if (pwallet) {
        obj.push_back(Pair("keypoololdest", pwallet->GetOldestKeyPoolTime()));
        size_t kpExternalSize = pwallet->KeypoolCountExternalKeys();
        obj.push_back(Pair("keypoolsize", (int64_t)kpExternalSize));
    }
    if (pwallet && pwallet->IsCrypted())
        obj.push_back(Pair("unlocked_until", pwallet->m_nWalletUnlockTime > 0 ? pwallet->m_nWalletUnlockTime : nWalletUnlockTime));
    obj.push_back(Pair("paytxfee", ValueFromAmount(payTxFee.GetFeePerK())));
#endif
    obj.push_back(Pair("relayfee", ValueFromAmount(::minRelayTxFee.GetFeePerK())));
    obj.push_back(Pair("errors", GetWarnings("statusbar")));
    return obj;
}

UniValue mnsync(const JSONRPCRequest& request)
{
    std::string strMode;
    if (request.params.size() == 1)
        strMode = request.params[0].get_str();

    if (request.fHelp || request.params.size() != 1 || (strMode != "status" && strMode != "reset" && strMode != "next")) {
        throw std::runtime_error(
            "mnsync \"status|reset|next\"\n"
            "\nReturns the sync status, resets sync, or advances to the next sync asset.\n"

            "\nArguments:\n"
            "1. \"mode\"    (string, required) either 'status', 'reset', or 'next'\n"

            "\nResult ('status' mode):\n"
            "{\n"
            "  \"IsBlockchainSynced\": true|false,    (boolean) 'true' if blockchain is synced\n"
            "  \"lastFailure\": xxxx,           (numeric) Timestamp of last failed sync\n"
            "  \"nCountFailures\": n,           (numeric) Number of failed syncs (total)\n"
            "  \"RequestedMasternodeAssets\": n, (numeric) Status code of last sync phase\n"
            "  \"RequestedMasternodeAttempt\": n, (numeric) Status code of last sync attempt\n"
            "}\n"

            "\nResult ('reset' or 'next' mode):\n"
            "\"status\"     (string) 'success'\n"

            "\nExamples:\n" +
            HelpExampleCli("mnsync", "\"status\"") + HelpExampleRpc("mnsync", "\"status\""));
    }

    if (strMode == "status") {
        UniValue obj(UniValue::VOBJ);

        obj.push_back(Pair("IsBlockchainSynced", masternodeSync.IsBlockchainSynced()));
        obj.push_back(Pair("lastFailure", masternodeSync.lastFailure));
        obj.push_back(Pair("nCountFailures", masternodeSync.nCountFailures));
        obj.push_back(Pair("RequestedMasternodeAssets", masternodeSync.RequestedMasternodeAssets));
        obj.push_back(Pair("RequestedMasternodeAttempt", masternodeSync.RequestedMasternodeAttempt));

        return obj;
    }

    if (strMode == "reset") {
        masternodeSync.Reset();
        return "success";
    }

    if (strMode == "next") {
        masternodeSync.GetNextAsset();
        return "success";
    }
    return "failure";
}

class DescribeAddressVisitor : public boost::static_visitor<UniValue>
{
private:
    isminetype mine;
    CWallet* pwallet;

public:
    explicit DescribeAddressVisitor(isminetype mineIn, CWallet* pwalletIn = nullptr) : mine(mineIn), pwallet(pwalletIn) {}

    UniValue operator()(const CNoDestination &dest) const { return UniValue(UniValue::VOBJ); }

    UniValue operator()(const CKeyID &keyID) const {
        UniValue obj(UniValue::VOBJ);
        obj.push_back(Pair("isscript", false));
        obj.push_back(Pair("iswitness", false));
#ifdef ENABLE_WALLET
        std::shared_ptr<CWallet> heldWallet = pwallet ? std::shared_ptr<CWallet>() : g_wallet_manager.GetPrimaryWallet();
        CWallet* pw = pwallet ? pwallet : heldWallet.get();
        CPubKey vchPubKey;
        if (bool(mine & ISMINE_ALL) && pw && pw->GetPubKey(keyID, vchPubKey)) {
            obj.push_back(Pair("pubkey", HexStr(vchPubKey)));
            obj.push_back(Pair("iscompressed", vchPubKey.IsCompressed()));
            if (vchPubKey.IsCompressed()) {
                vchPubKey.Decompress();
                obj.push_back(Pair("pubkey", HexStr(vchPubKey)));
            }
        }
#endif
        return obj;
    }

    UniValue operator()(const CScriptID &scriptID) const {
        UniValue obj(UniValue::VOBJ);
        obj.push_back(Pair("isscript", true));
        obj.push_back(Pair("iswitness", false));
#ifdef ENABLE_WALLET
        std::shared_ptr<CWallet> heldWallet = pwallet ? std::shared_ptr<CWallet>() : g_wallet_manager.GetPrimaryWallet();
        CWallet* pw = pwallet ? pwallet : heldWallet.get();
        CScript subscript;
        if (pw && pw->GetCScript(scriptID, subscript)) {
            std::vector<CTxDestination> addresses;
            txnouttype whichType;
            int nRequired;
            ExtractDestinations(subscript, whichType, addresses, nRequired);
            obj.push_back(Pair("script", GetTxnOutputType(whichType)));
            obj.push_back(Pair("hex", HexStr(subscript.begin(), subscript.end())));
            UniValue a(UniValue::VARR);
            for (const CTxDestination& addr : addresses)
                a.push_back(EncodeDestination(addr));
            obj.push_back(Pair("addresses", a));
            if (whichType == TX_MULTISIG)
                obj.push_back(Pair("sigsrequired", nRequired));
            if ((whichType == TX_WITNESS_V0_KEYHASH || whichType == TX_WITNESS_V0_SCRIPTHASH) && addresses.size() == 1) {
                UniValue embedded = boost::apply_visitor(*this, addresses[0]);
                embedded.pushKV("address", EncodeDestination(addresses[0]));
                embedded.pushKV("scriptPubKey", HexStr(subscript.begin(), subscript.end()));
                obj.pushKV("embedded", embedded);
            }
        }
#endif
        return obj;
    }

    UniValue operator()(const WitnessV0KeyHash &id) const {
        UniValue obj(UniValue::VOBJ);
        obj.push_back(Pair("isscript", false));
        obj.push_back(Pair("iswitness", true));
        obj.push_back(Pair("witness_version", 0));
        obj.push_back(Pair("witness_program", HexStr(id.begin(), id.end())));
#ifdef ENABLE_WALLET
        std::shared_ptr<CWallet> heldWallet = pwallet ? std::shared_ptr<CWallet>() : g_wallet_manager.GetPrimaryWallet();
        CWallet* pw = pwallet ? pwallet : heldWallet.get();
        CPubKey vchPubKey;
        if (bool(mine & ISMINE_ALL) && pw && pw->GetPubKey(CKeyID(id), vchPubKey)) {
            obj.push_back(Pair("pubkey", HexStr(vchPubKey)));
            obj.push_back(Pair("iscompressed", vchPubKey.IsCompressed()));
        }
#endif
        return obj;
    }

    UniValue operator()(const WitnessV0ScriptHash &id) const {
        UniValue obj(UniValue::VOBJ);
        obj.push_back(Pair("isscript", true));
        obj.push_back(Pair("iswitness", true));
        obj.push_back(Pair("witness_version", 0));
        obj.push_back(Pair("witness_program", HexStr(id.begin(), id.end())));
#ifdef ENABLE_WALLET
        std::shared_ptr<CWallet> heldWallet = pwallet ? std::shared_ptr<CWallet>() : g_wallet_manager.GetPrimaryWallet();
        CWallet* pw = pwallet ? pwallet : heldWallet.get();
        CScript subscript;
        if (pw && pw->GetWitnessScript(uint256(id), subscript)) {
            std::vector<CTxDestination> addresses;
            txnouttype whichType;
            int nRequired;
            ExtractDestinations(subscript, whichType, addresses, nRequired);
            obj.push_back(Pair("script", GetTxnOutputType(whichType)));
            obj.push_back(Pair("hex", HexStr(subscript.begin(), subscript.end())));
            UniValue a(UniValue::VARR);
            for (const CTxDestination& addr : addresses)
                a.push_back(EncodeDestination(addr));
            obj.push_back(Pair("addresses", a));
            if (whichType == TX_MULTISIG)
                obj.push_back(Pair("sigsrequired", nRequired));
        }
#endif
        return obj;
    }

    UniValue operator()(const WitnessV1Taproot &taproot) const {
        UniValue obj(UniValue::VOBJ);
        obj.push_back(Pair("isscript", false));
        obj.push_back(Pair("iswitness", true));
        obj.push_back(Pair("witness_version", 1));
        obj.push_back(Pair("witness_program", HexStr(taproot.begin(), taproot.end())));
        obj.push_back(Pair("pubkey", HexStr(taproot.begin(), taproot.end())));
        return obj;
    }

    UniValue operator()(const WitnessUnknown &id) const {
        UniValue obj(UniValue::VOBJ);
        obj.push_back(Pair("isscript", false));
        obj.push_back(Pair("iswitness", true));
        obj.push_back(Pair("witness_version", (int)id.version));
        obj.push_back(Pair("witness_program", HexStr(id.program, id.program + id.length)));
        return obj;
    }
};

UniValue DescribeAddress(const CTxDestination& dest, unsigned int mine, CWallet* pwalletIn)
{
    return boost::apply_visitor(DescribeAddressVisitor(static_cast<isminetype>(mine), pwalletIn), dest);
}

class DescribePaymentAddressVisitor : public boost::static_visitor<UniValue>
{
public:
    explicit DescribePaymentAddressVisitor() {}
    
    UniValue operator()(const CTxDestination &dest) const {
        UniValue ret(UniValue::VOBJ);
        std::string currentAddress = EncodeDestination(dest);
        ret.push_back(Pair("address", currentAddress));
        CScript scriptPubKey = GetScriptForDestination(dest);
        ret.push_back(Pair("scriptPubKey", HexStr(scriptPubKey.begin(), scriptPubKey.end())));

        isminetype mine = ISMINE_NO;
#ifdef ENABLE_WALLET
        std::shared_ptr<CWallet> pwallet = g_wallet_manager.GetPrimaryWallet();
        mine = pwallet ? IsMine(*pwallet, dest) : ISMINE_NO;
        ret.push_back(Pair("ismine", bool(mine & (ISMINE_SPENDABLE_ALL))));
        ret.push_back(Pair("iswatchonly", bool(mine & ISMINE_WATCH_ONLY)));
        UniValue detail = boost::apply_visitor(DescribeAddressVisitor(mine, pwallet.get()), dest);
#else
        UniValue detail = boost::apply_visitor(DescribeAddressVisitor(mine), dest);
#endif
        ret.pushKVs(detail);
#ifdef ENABLE_WALLET
        if (pwallet && pwallet->mapAddressBook.count(dest))
            ret.push_back(Pair("account", pwallet->mapAddressBook[dest].name));
#endif
        return ret;
    }

private:
};

UniValue validateaddress(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "validateaddress \"KRISTAaddress\"\n"
            "\nReturn information about the given KRISTA address.\n"

            "\nArguments:\n"
            "1. \"KRISTAaddress\"     (string, required) The KRISTA address to validate\n"

            "\nResult:\n"
            "{\n"
            "  \"isvalid\" : true|false,         (boolean) If the address is valid or not. If not, this is the only property returned.\n"
            "  \"type\" : \"xxxx\",              (string) \"standard\"\n"
            "  \"address\" : \"KRISTA address\",    (string) The KRISTA address validated\n"
            "  \"scriptPubKey\" : \"hex\",       (string) The hex encoded scriptPubKey generated by the address -only if is standard address-\n"
            "  \"ismine\" : true|false,          (boolean) If the address is yours or not\n"
            "  \"iswatchonly\" : true|false,     (boolean) If the address is watchonly -only if standard address-\n"
            "  \"isscript\" : true|false,        (boolean) If the key is a script -only if standard address-\n"
            "  \"hex\" : \"hex\",                (string, optional) The redeemscript for the P2SH address -only if standard address-\n"
            "  \"pubkey\" : \"publickey hex\",    (string) The hex value of the raw public key -only if standard address-\n"
            "  \"iscompressed\" : true|false,    (boolean) If the address is compressed -only if standard address-\n"
            "  (\"pubkey\" : \"decompressed publickey hex\",    (string) The hex value of the decompressed raw public key -only if standard address)-\n"
            "  \"account\" : \"account\"         (string) DEPRECATED. The account associated with the address, \"\" is the default account\n"
            "}\n"

            "\nExamples:\n" +
            HelpExampleCli("validateaddress", "\"1PSSGeFHDnKNxiEyFrD1wcEaHr9hrQDDWc\""));

#ifdef ENABLE_WALLET
    std::shared_ptr<CWallet> pwallet = g_wallet_manager.GetPrimaryWallet();
    LOCK2(cs_main, pwallet ? &pwallet->cs_wallet : nullptr);
#else
    LOCK(cs_main);
#endif

    std::string currentAddress = request.params[0].get_str();
    CTxDestination dest = DecodeDestination(currentAddress);
    bool isValid = IsValidDestination(dest);

    UniValue ret(UniValue::VOBJ);
    ret.push_back(Pair("isvalid", isValid));
    if (isValid) {
        ret.push_back(Pair("address", currentAddress));
        CScript scriptPubKey = GetScriptForDestination(dest);
        ret.push_back(Pair("scriptPubKey", HexStr(scriptPubKey.begin(), scriptPubKey.end())));

        isminetype mine = ISMINE_NO;
#ifdef ENABLE_WALLET
        mine = pwallet ? IsMine(*pwallet, dest) : ISMINE_NO;
        ret.push_back(Pair("ismine", bool(mine & (ISMINE_SPENDABLE_ALL))));
        ret.push_back(Pair("iswatchonly", bool(mine & ISMINE_WATCH_ONLY)));
        UniValue detail = boost::apply_visitor(DescribeAddressVisitor(mine, pwallet.get()), dest);
#else
        UniValue detail = boost::apply_visitor(DescribeAddressVisitor(mine), dest);
#endif
        ret.pushKVs(detail);
#ifdef ENABLE_WALLET
        if (pwallet && pwallet->mapAddressBook.count(dest))
            ret.push_back(Pair("account", pwallet->mapAddressBook[dest].name));
#endif
    }
    return ret;
}

/**
 * Used by addmultisigaddress / createmultisig:
 */
CScript _createmultisig_redeemScript(const UniValue& params, bool fSegWit)
{
    int nRequired = params[0].get_int();
    const UniValue& keys = params[1].get_array();

    // Gather public keys
    if (nRequired < 1)
        throw std::runtime_error("a multisignature address must require at least one key to redeem");
    if ((int)keys.size() < nRequired)
        throw std::runtime_error(
            strprintf("not enough keys supplied "
                      "(got %u keys, but need at least %d to redeem)",
                keys.size(), nRequired));
    if (keys.size() > 16)
        throw std::runtime_error("Number of addresses involved in the multisignature address creation > 16\nReduce the number");
#ifdef ENABLE_WALLET
    std::shared_ptr<CWallet> pwallet = g_wallet_manager.GetPrimaryWallet();
    LOCK(pwallet ? &pwallet->cs_wallet : nullptr);
#endif
    std::vector<CPubKey> pubkeys;
    pubkeys.resize(keys.size());
    for (unsigned int i = 0; i < keys.size(); i++) {
        const std::string& ks = keys[i].get_str();
#ifdef ENABLE_WALLET
        // Case 1: KRISTA address and we have full public key:
        CTxDestination dest = DecodeDestination(ks);
        if (pwallet && IsValidDestination(dest)) {
            CKeyID keyID;
            if (const CKeyID* k = boost::get<CKeyID>(&dest)) {
                keyID = *k;
            } else if (const WitnessV0KeyHash* wk = boost::get<WitnessV0KeyHash>(&dest)) {
                keyID = CKeyID(*wk);
            } else {
                throw std::runtime_error(
                        strprintf("%s does not refer to a key", ks));
            }
            CPubKey vchPubKey;
            if (!pwallet->GetPubKey(keyID, vchPubKey))
                throw std::runtime_error(
                    strprintf("no full public key for address %s", ks));
            if (!vchPubKey.IsFullyValid())
                throw std::runtime_error(" Invalid public key: " + ks);
            if (fSegWit && !vchPubKey.IsCompressed())
                throw std::runtime_error("SegWit multisig requires compressed public keys: " + ks);
            pubkeys[i] = vchPubKey;
        }

        // Case 2: hex public key
        else
#endif
            if (IsHex(ks)) {
            CPubKey vchPubKey(ParseHex(ks));
            if (!vchPubKey.IsFullyValid())
                throw std::runtime_error(" Invalid public key: " + ks);
            if (fSegWit && !vchPubKey.IsCompressed())
                throw std::runtime_error("SegWit multisig requires compressed public keys: " + ks);
            pubkeys[i] = vchPubKey;
        } else {
            throw std::runtime_error(" Invalid public key: " + ks);
        }
    }
    CScript result = GetScriptForMultisig(nRequired, pubkeys);

    const size_t maxSize = fSegWit ? MAX_STANDARD_P2WSH_SCRIPT_SIZE : MAX_SCRIPT_ELEMENT_SIZE;
    if (result.size() > maxSize)
        throw std::runtime_error(
            strprintf("redeemScript exceeds size limit: %d > %d", result.size(), maxSize));

    return result;
}

UniValue createmultisig(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 2 || request.params.size() > 3)
        throw std::runtime_error(
            "createmultisig nrequired [\"key\",...] ( \"address_type\" )\n"
            "\nCreates a multi-signature address with n signature of m keys required.\n"
            "It returns a json object with the address and redeemScript.\n"

            "\nArguments:\n"
            "1. nrequired      (numeric, required) The number of required signatures out of the n keys or addresses.\n"
            "2. \"keys\"       (string, required) A json array of keys which are KRISTA addresses or hex-encoded public keys\n"
            "     [\n"
            "       \"key\"    (string) KRISTA address or hex-encoded public key\n"
            "       ,...\n"
            "     ]\n"
            "3. \"address_type\" (string, optional, default=\"legacy\") The address type to use. Options are \"legacy\", \"p2sh-segwit\", and \"bech32\".\n"

            "\nResult:\n"
            "{\n"
            "  \"address\":\"multisigaddress\",  (string) The value of the new multisig address.\n"
            "  \"redeemScript\":\"script\"       (string) The string value of the hex-encoded redemption script.\n"
            "}\n"

            "\nExamples:\n"
            "\nCreate a multisig address from 2 addresses\n" +
            HelpExampleCli("createmultisig", "2 \"[\\\"16sSauSf5pF2UkUwvKGq4qjNRzBZYqgEL5\\\",\\\"171sgjn4YtPu27adkKGrdDwzRTxnRkBfKV\\\"]\"") +
            "\nAs a json rpc call\n" +
            HelpExampleRpc("createmultisig", "2, \"[\\\"16sSauSf5pF2UkUwvKGq4qjNRzBZYqgEL5\\\",\\\"171sgjn4YtPu27adkKGrdDwzRTxnRkBfKV\\\"]\""));

    std::string addressType = "legacy";
    if (request.params.size() > 2 && !request.params[2].isNull()) {
        addressType = request.params[2].get_str();
    }
    if (addressType != "legacy" && addressType != "p2sh-segwit" && addressType != "bech32") {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Unknown address type '%s'", addressType));
    }

    const bool fSegWit = (addressType != "legacy");
    CScript inner = _createmultisig_redeemScript(request.params, fSegWit);
    CTxDestination dest;
    if (addressType == "legacy") {
        dest = CScriptID(inner);
    } else if (addressType == "p2sh-segwit") {
        dest = CScriptID(GetScriptForDestination(WitnessV0ScriptHash(inner)));
    } else {
        dest = WitnessV0ScriptHash(inner);
    }

    UniValue result(UniValue::VOBJ);
    result.push_back(Pair("address", EncodeDestination(dest)));
    result.push_back(Pair("redeemScript", HexStr(inner.begin(), inner.end())));

    return result;
}

UniValue decodesilentpaymentaddress(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "decodesilentpaymentaddress \"sp_address\"\n"
            "\nDecode and validate a BIP-352 Silent Payment Bech32m address.\n"
            "\nArguments:\n"
            "1. \"sp_address\"  (string, required) The BIP-352 Silent Payment address (e.g. ktsp1q...)\n"
            "\nResult:\n"
            "{\n"
            "  \"isvalid\": true|false,\n"
            "  \"hrp\": \"ktsp\",\n"
            "  \"network_match\": true|false,\n"
            "  \"version\": 0,\n"
            "  \"scan_pubkey\": \"hex\",\n"
            "  \"spend_pubkey\": \"hex\"\n"
            "}\n"
            "\nExamples:\n" +
            HelpExampleCli("decodesilentpaymentaddress", "\"ktsp1qq...\"") +
            HelpExampleRpc("decodesilentpaymentaddress", "\"ktsp1qq...\""));

    const std::string addrStr = request.params[0].get_str();
    silentpayments::SilentPaymentAddress spAddr;
    std::string err, hrp;
    UniValue ret(UniValue::VOBJ);
    if (!silentpayments::DecodeSilentPaymentAddress(addrStr, "", spAddr, err, &hrp)) {
        ret.pushKV("isvalid", false);
        ret.pushKV("error", err);
        return ret;
    }

    ret.pushKV("isvalid", true);
    ret.pushKV("hrp", hrp);
    ret.pushKV("network_match", hrp == Params().SilentPaymentHRP());
    ret.pushKV("version", static_cast<int>(spAddr.version));
    ret.pushKV("scan_pubkey", HexStr(spAddr.scanPubKey));
    ret.pushKV("spend_pubkey", HexStr(spAddr.spendPubKey));
    return ret;
}

UniValue verifymessage(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 3)
        throw std::runtime_error(
            "verifymessage \"KRISTAaddress\" \"signature\" \"message\"\n"
            "\nVerify a signed message (supports Legacy P2PKH and BIP-322 simple/full proofs)\n"

            "\nArguments:\n"
            "1. \"KRISTAaddress\"  (string, required) The KRISTA address to use for the signature.\n"
            "2. \"signature\"       (string, required) The signature provided by the signer in base 64 encoding (see signmessage).\n"
            "3. \"message\"         (string, required) The message that was signed.\n"

            "\nResult:\n"
            "true|false   (boolean) If the signature is verified or not.\n"

            "\nExamples:\n"
            "\nUnlock the wallet for 30 seconds\n" +
            HelpExampleCli("walletpassphrase", "\"mypassphrase\" 30") +
            "\nCreate the signature\n" +
            HelpExampleCli("signmessage", "\"1D1ZrZNe3JUo7ZycKEYQQiQAWd9y54F4XZ\" \"my message\"") +
            "\nVerify the signature\n" +
            HelpExampleCli("verifymessage", "\"1D1ZrZNe3JUo7ZycKEYQQiQAWd9y54F4XZ\" \"signature\" \"my message\"") +
            "\nAs json rpc\n" +
            HelpExampleRpc("verifymessage", "\"1D1ZrZNe3JUo7ZycKEYQQiQAWd9y54F4XZ\", \"signature\", \"my message\""));

    LOCK(cs_main);

    std::string strAddress = request.params[0].get_str();
    std::string strSign = request.params[1].get_str();
    std::string strMessage = request.params[2].get_str();

    CTxDestination destination = DecodeDestination(strAddress);
    if (!IsValidDestination(destination))
        throw JSONRPCError(RPC_TYPE_ERROR, "Invalid address");

    if (strSign.find('\0') != std::string::npos)
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Malformed base64 encoding");

    bool fInvalid = false;
    std::vector<unsigned char> vchSig = DecodeBase64(strSign.c_str(), &fInvalid);

    if (fInvalid)
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Malformed base64 encoding");

    const CKeyID* keyID = boost::get<CKeyID>(&destination);
    if (keyID && vchSig.size() == 65) {
        CHashWriter ss(SER_GETHASH, 0);
        ss << strMessageMagic;
        ss << strMessage;

        CPubKey pubkey;
        if (pubkey.RecoverCompact(ss.GetHash(), vchSig) && pubkey.GetID() == *keyID) {
            return true;
        }
    }

    const CScript scriptPubKey = GetScriptForDestination(destination);
    return VerifyMessageBIP322(scriptPubKey, strSign, strMessage);
}

UniValue createmusig2bip322(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 3 || request.params.size() > 4)
        throw std::runtime_error(
            "createmusig2bip322 \"prepare|finalize\" \"taproot_address\" \"message\" ( \"signature_hex\" )\n"
            "\nPrepare or finalize a BIP-322 simple signature proof for a MuSig2 Taproot (bech32m) address.\n"
            "\nArguments:\n"
            "1. \"mode\"             (string, required) 'prepare' or 'finalize'\n"
            "2. \"taproot_address\"  (string, required) Target P2TR (bech32m) address\n"
            "3. \"message\"          (string, required) Message to sign/prove\n"
            "4. \"signature_hex\"    (string, required for finalize) 64-byte aggregate BIP-340 Schnorr signature hex\n"
            "\nResult (prepare):\n"
            "{\n"
            "  \"address\" : \"...\",\n"
            "  \"scriptPubKey\" : \"...\",\n"
            "  \"message_hash\" : \"...\",\n"
            "  \"to_spend_txid\" : \"...\",\n"
            "  \"sighash\" : \"...\",\n"
            "  \"sighash_uint256\" : \"...\"\n"
            "}\n"
            "\nResult (finalize):\n"
            "{\n"
            "  \"address\" : \"...\",\n"
            "  \"signature\" : \"base64\",\n"
            "  \"verified\" : true\n"
            "}\n");

    const std::string mode = request.params[0].get_str();
    const std::string addrStr = request.params[1].get_str();
    const std::string message = request.params[2].get_str();

    CTxDestination dest = DecodeDestination(addrStr);
    if (!IsValidDestination(dest)) {
        throw JSONRPCError(RPC_TYPE_ERROR, "Invalid address");
    }
    const WitnessV1Taproot* taproot = boost::get<WitnessV1Taproot>(&dest);
    if (!taproot) {
        throw JSONRPCError(RPC_TYPE_ERROR, "Address must be a P2TR (bech32m) Taproot address");
    }

    const CScript scriptPubKey = GetScriptForDestination(dest);

    if (mode == "prepare") {
        if (request.params.size() != 3) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "'prepare' expects exactly 3 parameters");
        }
        uint256 toSpendTxid;
        uint256 sighash;
        std::string err;
        if (!CreateMuSig2BIP322Sighash(scriptPubKey, message, toSpendTxid, sighash, err)) {
            throw JSONRPCError(RPC_MISC_ERROR, err.empty() ? "Failed to prepare BIP-322 MuSig2 sighash" : err);
        }
        const uint256 msgHash = BIP322MessageHash(message);

        UniValue res(UniValue::VOBJ);
        res.pushKV("address", EncodeDestination(dest));
        res.pushKV("scriptPubKey", HexStr(scriptPubKey.begin(), scriptPubKey.end()));
        res.pushKV("message_hash", HexStr(msgHash.begin(), msgHash.end()));
        res.pushKV("to_spend_txid", toSpendTxid.GetHex());
        res.pushKV("sighash", HexStr(sighash.begin(), sighash.end()));
        res.pushKV("sighash_uint256", sighash.GetHex());
        return res;
    }

    if (mode == "finalize") {
        if (request.params.size() != 4) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "'finalize' expects exactly 4 parameters");
        }
        const std::string sigHex = request.params[3].get_str();
        if (!IsHex(sigHex)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "signature_hex must be valid hex");
        }
        const std::vector<unsigned char> sigBytes = ParseHex(sigHex);
        if (sigBytes.size() != 64) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "signature_hex must be exactly 64 bytes (128 hex chars)");
        }
        std::string sigBase64;
        std::string err;
        if (!FinalizeMuSig2BIP322(scriptPubKey, message, sigBytes, sigBase64, err)) {
            throw JSONRPCError(RPC_VERIFY_ERROR, err.empty() ? "BIP-322 finalization/verification failed" : err);
        }
        UniValue res(UniValue::VOBJ);
        res.pushKV("address", EncodeDestination(dest));
        res.pushKV("signature", sigBase64);
        res.pushKV("verified", true);
        return res;
    }

    throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid mode; expected 'prepare' or 'finalize'");
}

UniValue getdescriptorinfo(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "getdescriptorinfo \"descriptor\"\n"
            "\nAnalyses a descriptor.\n"
            "\nArguments:\n"
            "1. descriptor    (string, required) The descriptor.\n"
            "\nResult:\n"
            "{\n"
            "  \"descriptor\" : \"desc\",         (string) The descriptor in canonical form, without private keys\n"
            "  \"checksum\" : \"checksum\",       (string) The checksum for the input descriptor\n"
            "  \"isrange\" : true|false,          (boolean) Whether the descriptor is ranged\n"
            "  \"issolvable\" : true|false,       (boolean) Whether the descriptor is solvable\n"
            "  \"hasprivatekeys\" : true|false    (boolean) Whether the input descriptor contained at least one private key\n"
            "}\n");

    RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VSTR));
    const std::string descStr = request.params[0].get_str();

    std::string stripped;
    std::string csumErr;
    if (!CheckDescriptorChecksum(descStr, stripped, csumErr, false)) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, csumErr);
    }
    const std::string inputChecksum = DescriptorChecksum(stripped);
    if (inputChecksum.empty()) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid character in descriptor");
    }

    std::vector<std::unique_ptr<Descriptor>> parsed;
    std::string parseErr;
    if (!ParseDescriptors(descStr, parsed, parseErr, false) || parsed.empty()) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, parseErr.empty() ? "Invalid descriptor" : parseErr);
    }

    bool isRange = false;
    bool isSolvable = true;
    bool hasPrivateKeys = false;
    for (const auto& d : parsed) {
        if (d->IsRange()) isRange = true;
        if (!d->IsSolvable()) isSolvable = false;
        if (d->HasPrivateKeys()) hasPrivateKeys = true;
    }

    // Reconstruct canonical public descriptor (keeping multipath tuple if multi-branch)
    std::string canonicalDesc;
    if (parsed.size() == 1) {
        canonicalDesc = parsed[0]->ToString();
    } else if (!hasPrivateKeys) {
        // Check if input itself used multipath; preserve checksummed normalized form
        canonicalDesc = AddDescriptorChecksum(stripped);
    } else {
        std::string mpErr;
        if (!GetCanonicalPublicMultipathDescriptor(parsed, canonicalDesc, mpErr)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, mpErr);
        }
    }

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("descriptor", canonicalDesc);
    ret.pushKV("checksum", inputChecksum);
    ret.pushKV("isrange", isRange);
    ret.pushKV("issolvable", isSolvable);
    ret.pushKV("hasprivatekeys", hasPrivateKeys);
    return ret;
}

UniValue deriveaddresses(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "deriveaddresses \"descriptor\" ( range )\n"
            "\nDerives one or more addresses corresponding to an output descriptor.\n"
            "\nArguments:\n"
            "1. descriptor    (string, required) The descriptor.\n"
            "2. range         (numeric or array, optional) Derivation index range (n -> [0, n], or [begin, end]).\n"
            "\nResult:\n"
            "[ \"address\", ... ]\n");

    RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VSTR), true);
    const std::string descStr = request.params[0].get_str();

    std::vector<std::unique_ptr<Descriptor>> parsed;
    std::string parseErr;
    if (!ParseDescriptors(descStr, parsed, parseErr, false) || parsed.empty()) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, parseErr);
    }

    bool anyRange = false;
    for (const auto& d : parsed) {
        if (d->IsRange()) anyRange = true;
    }

    int64_t rangeBegin = 0;
    int64_t rangeEnd = 0;
    const bool hasRangeArg = (request.params.size() > 1 && !request.params[1].isNull());
    if (anyRange) {
        if (!hasRangeArg) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Range must be specified for a ranged descriptor");
        }
        const UniValue& rv = request.params[1];
        if (rv.isNum()) {
            rangeEnd = rv.get_int64();
            if (rangeEnd < 0 || rangeEnd > 10000) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Range end out of bounds [0, 10000]");
            }
        } else if (rv.isArray() && rv.size() == 2 && rv[0].isNum() && rv[1].isNum()) {
            rangeBegin = rv[0].get_int64();
            rangeEnd = rv[1].get_int64();
            if (rangeBegin < 0 || rangeEnd < rangeBegin ||
                rangeEnd > static_cast<int64_t>(std::numeric_limits<int32_t>::max()) ||
                (rangeEnd - rangeBegin) > 10000) {
                throw JSONRPCError(RPC_INVALID_PARAMETER, "Range should be greater or equal than 0, <= INT32_MAX, and span <= 10000");
            }
        } else {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Range must be integer or [begin, end] array");
        }
    } else if (hasRangeArg) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Range should not be specified for an un-ranged descriptor");
    }

    UniValue addresses(UniValue::VARR);
    for (const auto& d : parsed) {
        for (int64_t pos = rangeBegin; pos <= rangeEnd; ++pos) {
            FlatSigningProvider provider;
            std::vector<CScript> scripts;
            std::string expErr;
            if (!d->Expand(static_cast<int>(pos), nullptr, scripts, provider, expErr)) {
                throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, expErr);
            }
            for (const CScript& spk : scripts) {
                CTxDestination dest;
                if (!ExtractDestination(spk, dest)) {
                    throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Descriptor does not have a corresponding address");
                }
                const std::string addr = EncodeDestination(dest);
                if (addr.empty()) {
                    throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Cannot encode destination address");
                }
                addresses.push_back(addr);
            }
        }
    }
    return addresses;
}

UniValue enumeratesigners(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "enumeratesigners\n"
            "\nReturns a list of external signers from -signer.\n"
            "\nResult:\n"
            "{\n"
            "  \"signers\": [\n"
            "    {\n"
            "      \"fingerprint\": \"hex\",\n"
            "      \"name\": \"str\"\n"
            "    }, ...\n"
            "  ]\n"
            "}\n");

    const std::string signerCmd = GetArg("-signer", "");
    if (signerCmd.empty()) {
        throw JSONRPCError(RPC_MISC_ERROR, "Error: restart kristatechd with -signer=<cmd>");
    }

    std::vector<ExternalSigner> signers;
    std::string err;
    if (!ExternalSigner::Enumerate(signerCmd, signers, ExternalSigner::NetworkChainName(), err)) {
        throw JSONRPCError(RPC_MISC_ERROR, err.empty() ? "External signer enumeration failed" : err);
    }

    UniValue arr(UniValue::VARR);
    for (const ExternalSigner& s : signers) {
        UniValue entry(UniValue::VOBJ);
        entry.pushKV("fingerprint", s.m_fingerprint);
        entry.pushKV("name", s.m_name);
        arr.push_back(entry);
    }

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("signers", arr);
    return ret;
}

UniValue setmocktime(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "setmocktime timestamp\n"
            "\nSet the local time to given timestamp (-regtest only)\n"

            "\nArguments:\n"
            "1. timestamp  (integer, required) Unix seconds-since-epoch timestamp\n"
            "   Pass 0 to go back to using the system time.");

    if (!Params().IsRegTestNet())
        throw std::runtime_error("setmocktime for regression testing (-regtest mode) only");

    LOCK(cs_main);

    RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VNUM));
    SetMockTime(request.params[0].get_int64());

    uint64_t t = GetTime();
    if(g_connman) {
        g_connman->ForEachNode([t](CNode* pnode) {
            pnode->nLastSend = pnode->nLastRecv = t;
        });
    }

    return NullUniValue;
}

void EnableOrDisableLogCategories(UniValue cats, bool enable) {
    cats = cats.get_array();
    for (unsigned int i = 0; i < cats.size(); ++i) {
        std::string cat = cats[i].get_str();

        bool success;
        if (enable) {
            success = g_logger->EnableCategory(cat);
        } else {
            success = g_logger->DisableCategory(cat);
        }

        if (!success)
            throw JSONRPCError(RPC_INVALID_PARAMETER, "unknown logging category " + cat);
    }
}

UniValue logging(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 2) {
        throw std::runtime_error(
            "logging [include,...] <exclude>\n"
            "Gets and sets the logging configuration.\n"
            "When called without an argument, returns the list of categories that are currently being debug logged.\n"
            "When called with arguments, adds or removes categories from debug logging.\n"
            "The valid logging categories are: " + ListLogCategories() + "\n"
            "libevent logging is configured on startup and cannot be modified by this RPC during runtime."
            "Arguments:\n"
            "1. \"include\" (array of strings) add debug logging for these categories.\n"
            "2. \"exclude\" (array of strings) remove debug logging for these categories.\n"
            "\nResult: <categories>  (string): a list of the logging categories that are active.\n"
            "\nExamples:\n"
            + HelpExampleCli("logging", "\"[\\\"all\\\"]\" \"[\\\"http\\\"]\"")
            + HelpExampleRpc("logging", "[\"all\"], \"[libevent]\"")
        );
    }

    uint32_t original_log_categories = g_logger->GetCategoryMask();
    if (request.params.size() > 0 && request.params[0].isArray()) {
        EnableOrDisableLogCategories(request.params[0], true);
    }

    if (request.params.size() > 1 && request.params[1].isArray()) {
        EnableOrDisableLogCategories(request.params[1], false);
    }
    uint32_t updated_log_categories = g_logger->GetCategoryMask();
    uint32_t changed_log_categories = original_log_categories ^ updated_log_categories;

    // Update libevent logging if BCLog::LIBEVENT has changed.
    // If the library version doesn't allow it, UpdateHTTPServerLogging() returns false,
    // in which case we should clear the BCLog::LIBEVENT flag.
    // Throw an error if the user has explicitly asked to change only the libevent
    // flag and it failed.
    if (changed_log_categories & BCLog::LIBEVENT) {
        if (!UpdateHTTPServerLogging(g_logger->WillLogCategory(BCLog::LIBEVENT))) {
            g_logger->DisableCategory(BCLog::LIBEVENT);
            if (changed_log_categories == BCLog::LIBEVENT) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "libevent logging cannot be updated when using libevent before v2.1.1.");
            }
        }
    }

    UniValue result(UniValue::VOBJ);
    std::vector<CLogCategoryActive> vLogCatActive = ListActiveLogCategories();
    for (const auto& logCatActive : vLogCatActive) {
        result.pushKV(logCatActive.category, logCatActive.active);
    }

    return result;
}

#ifdef ENABLE_WALLET
UniValue getstakingstatus(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "getstakingstatus\n"
            "\nReturns an object containing various staking information.\n"

            "\nResult:\n"
            "{\n"
            "  \"staking_status\": true|false,      (boolean) whether the wallet is staking or not\n"
            "  \"staking_enabled\": true|false,     (boolean) whether staking is enabled/disabled in kristatech.conf\n"
            "  \"haveconnections\": true|false,     (boolean) whether network connections are present\n"
            "  \"mnsync\": true|false,              (boolean) whether the required masternode sync state is complete\n"
            "  \"walletunlocked\": true|false,      (boolean) whether the wallet is unlocked\n"
            "  \"stakeablecoins\": n                (numeric) number of stakeable UTXOs\n"
            "  \"stakingbalance\": d                (numeric) KRISTA value of the stakeable coins (minus reserve balance, if any)\n"
            "  \"stakesplitthreshold\": d           (numeric) value of the current threshold for stake split\n"
            "  \"lastattempt_age\": n               (numeric) seconds since last stake attempt\n"
            "  \"lastattempt_depth\": n             (numeric) depth of the block on top of which the last stake attempt was made\n"
            "  \"lastattempt_hash\": xxx            (hex string) hash of the block on top of which the last stake attempt was made\n"
            "  \"lastattempt_coins\": n             (numeric) number of stakeable coins available during last stake attempt\n"
            "  \"lastattempt_tries\": n             (numeric) number of stakeable coins checked during last stake attempt\n"
            "}\n"

            "\nExamples:\n" +
            HelpExampleCli("getstakingstatus", "") + HelpExampleRpc("getstakingstatus", ""));


    std::shared_ptr<CWallet> pwallet = g_wallet_manager.GetPrimaryWallet();
    if (!pwallet)
        throw JSONRPCError(RPC_IN_WARMUP, "Try again after active chain is loaded");
    {
        LOCK2(cs_main, &pwallet->cs_wallet);
        UniValue obj(UniValue::VOBJ);
        CStakerStatus* ss = pwallet->pStakerStatus;
        obj.push_back(Pair("staking_status", ss ? ss->IsActive() : false));
        obj.push_back(Pair("staking_enabled", GetBoolArg("-staking", DEFAULT_STAKING)));
        obj.push_back(Pair("haveconnections", (g_connman && g_connman->GetNodeCount(CConnman::CONNECTIONS_ALL) > 0)));
        obj.push_back(Pair("mnsync", !masternodeSync.NotCompleted()));
        obj.push_back(Pair("walletunlocked", !pwallet->IsLocked()));
        std::vector<COutput> vCoins;
        pwallet->StakeableCoins(&vCoins);
        obj.push_back(Pair("stakeablecoins", (int)vCoins.size()));
        obj.push_back(Pair("stakingbalance", ValueFromAmount(pwallet->GetStakingBalance())));
        obj.push_back(Pair("stakesplitthreshold", ValueFromAmount(pwallet->nStakeSplitThreshold)));
        if (ss) {
            obj.push_back(Pair("lastattempt_age", (int)(GetTime() - ss->GetLastTime())));
            obj.push_back(Pair("lastattempt_depth", (chainActive.Height() - ss->GetLastHeight())));
            obj.push_back(Pair("lastattempt_hash", ss->GetLastHash().GetHex()));
            obj.push_back(Pair("lastattempt_coins", ss->GetLastCoins()));
            obj.push_back(Pair("lastattempt_tries", ss->GetLastTries()));
        }
        return obj;
    }


}
#endif // ENABLE_WALLET
