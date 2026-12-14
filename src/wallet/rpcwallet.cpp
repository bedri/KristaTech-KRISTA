// Copyright (c) 2010 Satoshi Nakamoto
// Copyright (c) 2009-2014 The Bitcoin developers
// Copyright (c) 2014-2015 The Dash developers
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "addressbook.h"
#include "amount.h"
#include "base58.h"
#include "coincontrol.h"
#include "core_io.h"
#include "evo/rewardledger.h"
#include "external_signer.h"
#include "init.h"
#include "key_io.h"
#include "net.h"
#include "psbt.h"
#include "rpc/server.h"
#include "script/descriptor.h"
#include "timedata.h"
#include "util.h"
#include "util/bip322.h"
#include "utilmoneystr.h"
#include "wallet/feebumper.h"
#include "wallet/rpcwallet.h"
#include "wallet/wallet.h"
#include "wallet/walletdb.h"
#include "wallet/walletmanager.h"

#include <cmath>
#include <limits>
#include <stdint.h>

#include <boost/assign/list_of.hpp>
#include <boost/bind/bind.hpp>
#include <boost/thread/thread.hpp>

#include <univalue.h>
#include <iostream>


int64_t nWalletUnlockTime;
static RecursiveMutex cs_nWalletUnlockTime;

bool GetWalletNameFromJSONRPCRequest(const JSONRPCRequest& request, std::string& wallet_name)
{
    static const std::string WALLET_ENDPOINT_PREFIX = "/wallet/";
    if (request.URI.compare(0, WALLET_ENDPOINT_PREFIX.size(), WALLET_ENDPOINT_PREFIX) == 0) {
        const std::string encoded = request.URI.substr(WALLET_ENDPOINT_PREFIX.size());
        if (!WalletManager::PercentDecodeURI(encoded, wallet_name)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid percent encoding in wallet URI");
        }
        std::string err;
        if (!WalletManager::ValidateWalletName(wallet_name, err)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, err);
        }
        return true;
    }
    return false;
}

std::shared_ptr<CWallet> GetWalletForJSONRPCRequest(const JSONRPCRequest& request)
{
    std::shared_ptr<CWallet> pwallet;
    std::string wallet_name;
    if (GetWalletNameFromJSONRPCRequest(request, wallet_name)) {
        pwallet = g_wallet_manager.GetWallet(wallet_name);
        if (!pwallet && pwalletMain && g_wallet_manager.GetWalletCount() == 0 && pwalletMain->GetName() == wallet_name) {
            pwallet = std::shared_ptr<CWallet>(pwalletMain, [](CWallet*) {});
        }
        if (!pwallet) {
            throw JSONRPCError(RPC_WALLET_NOT_FOUND, "Requested wallet does not exist or is not loaded");
        }
    } else {
        std::vector<std::shared_ptr<CWallet>> wallets = g_wallet_manager.GetWallets();
        if (wallets.size() == 1) {
            pwallet = wallets[0];
        } else if (wallets.size() > 1) {
            throw JSONRPCError(RPC_WALLET_NOT_SPECIFIED,
                "Wallet file not specified (must request wallet RPC through /wallet/<filename> uri-path).");
        } else if (pwalletMain) {
            pwallet = std::shared_ptr<CWallet>(pwalletMain, [](CWallet*) {});
        } else {
            throw JSONRPCError(RPC_WALLET_NOT_FOUND, "No wallet loaded in the system");
        }
    }
    if (pwallet && g_wallet_manager.IsWalletMigrating(pwallet->strWalletFile)) {
        throw JSONRPCError(RPC_WALLET_ERROR, "Wallet migration is in progress; retry shortly");
    }
    return pwallet;
}

static std::string HelpRequiringPassphrase(const CWallet* pwallet)
{
    return pwallet && pwallet->IsCrypted() ? "\nRequires wallet passphrase to be set with walletpassphrase call." : "";
}

static std::string HelpRequiringPassphraseForRequest(const JSONRPCRequest& request)
{
    try {
        std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
        return HelpRequiringPassphrase(pwallet.get());
    } catch (...) {
        return HelpRequiringPassphrase(pwalletMain);
    }
}

std::string HelpRequiringPassphrase()
{
    return HelpRequiringPassphrase(pwalletMain);
}

static void EnsureWalletIsUnlocked(CWallet* pwallet, bool fAllowAnonOnly = false)
{
    if (!pwallet)
        throw JSONRPCError(RPC_WALLET_UNLOCK_NEEDED, "Error: No wallet loaded in the system");
    if (pwallet->IsLocked() || (!fAllowAnonOnly && pwallet->fWalletUnlockStaking))
        throw JSONRPCError(RPC_WALLET_UNLOCK_NEEDED, "Error: Please enter the wallet passphrase with walletpassphrase first.");
}

static void EnsurePrivateKeysEnabled(const CWallet* pwallet)
{
    if (pwallet && pwallet->IsPrivateKeysDisabled())
        throw JSONRPCError(RPC_WALLET_ERROR, "Error: Private keys are disabled for this wallet");
}

void EnsureWalletIsUnlocked(bool fAllowAnonOnly)
{
    EnsureWallet();
    EnsureWalletIsUnlocked(pwalletMain, fAllowAnonOnly);
}

void EnsureWallet()
{
    if (!pwalletMain)
        throw JSONRPCError(RPC_WALLET_UNLOCK_NEEDED, "Error: No wallet loaded in the system");
}

void WalletTxToJSON(const CWalletTx& wtx, UniValue& entry)
{
    int confirms = wtx.GetDepthInMainChain(false);
    entry.push_back(Pair("confirmations", confirms));
    entry.push_back(Pair("bcconfirmations", confirms));
    if (wtx.IsCoinBase() || wtx.IsCoinStake())
        entry.push_back(Pair("generated", true));
    if (confirms > 0) {
        entry.push_back(Pair("blockhash", wtx.hashBlock.GetHex()));
        entry.push_back(Pair("blockindex", wtx.nIndex));
        BlockMap::const_iterator mi = mapBlockIndex.find(wtx.hashBlock);
        if (mi != mapBlockIndex.end() && (*mi).second) {
            entry.push_back(Pair("blocktime", (*mi).second->GetBlockTime()));
        }
    } else {
        entry.push_back(Pair("trusted", wtx.IsTrusted()));
        if (confirms == 0) {
            entry.push_back(Pair("abandoned", wtx.isAbandoned()));
        }
    }
    uint256 hash = wtx.GetHash();
    entry.push_back(Pair("txid", hash.GetHex()));
    entry.push_back(Pair("wtxid", wtx.GetWitnessHash().GetHex()));
    UniValue conflicts(UniValue::VARR);
    for (const uint256& conflict : wtx.GetConflicts())
        conflicts.push_back(conflict.GetHex());
    entry.push_back(Pair("walletconflicts", conflicts));
    entry.push_back(Pair("time", wtx.GetTxTime()));
    entry.push_back(Pair("timereceived", (int64_t)wtx.nTimeReceived));
    for (const PAIRTYPE(std::string, std::string) & item : wtx.mapValue)
        entry.push_back(Pair(item.first, item.second));
}

std::string LabelFromValue(const UniValue& value)
{
    std::string label = value.get_str();
    if (label == "*")
        throw JSONRPCError(RPC_WALLET_INVALID_LABEL_NAME, "Invalid label name");
    return label;
}

CTxDestination GetNewAddressFromLabel(CWallet* const pwallet, const std::string purpose, const UniValue &params,
        const CChainParams::Base58Type addrType = CChainParams::PUBKEY_ADDRESS)
{
    LOCK2(cs_main, pwallet->cs_wallet);
    // Parse the label first so we don't generate a key if there's an error
    std::string label;
    if (!params.isNull() && params.size() > 0)
        label = LabelFromValue(params[0]);

    CTxDestination address;
    PairResult r = pwallet->getNewAddress(address, label, purpose, addrType);
    if(!r.result)
        throw JSONRPCError(RPC_WALLET_KEYPOOL_RAN_OUT, *r.status);
    return address;
}

/** Convert CAddressBookData to JSON record.  */
static UniValue AddressBookDataToJSON(const AddressBook::CAddressBookData& data, const bool verbose)
{
    UniValue ret(UniValue::VOBJ);
    if (verbose) {
        ret.pushKV("name", data.name);
    }
    ret.pushKV("purpose", data.purpose);
    return ret;
}

/** Checks if a CKey is in the given CWallet compressed or otherwise*/
bool HaveKey(const CWallet* wallet, const CKey& key)
{
    CKey key2;
    key2.Set(key.begin(), key.end(), !key.IsCompressed());
    return wallet->HaveKey(key.GetPubKey().GetID()) || wallet->HaveKey(key2.GetPubKey().GetID());
}

UniValue getaddressinfo(const JSONRPCRequest& request)
{
    const std::string example_address = "\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\"";

    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
                "getaddressinfo ( \"address\" )\n"
                "\nReturn information about the given KRISTA address.\n"
                "Some of the information will only be present if the address is in the active wallet.\n"
                "{Result:\n"
                "  \"address\" : \"address\",              (string) The bitcoin address validated.\n"
                "  \"scriptPubKey\" : \"hex\",             (string) The hex-encoded scriptPubKey generated by the address.\n"
                "  \"ismine\" : true|false,              (boolean) If the address is yours.\n"
                "  \"iswatchonly\" : true|false,         (boolean) If the address is watchonly.\n"
                "  \"desc\" : \"desc\",                    (string, optional) A descriptor for spending coins sent to this address (only when solvable).\n"
                "  \"isscript\" : true|false,            (boolean) If the key is a script.\n"
                "  \"script\" : \"type\"                   (string, optional) The output script type. Only if isscript is true and the redeemscript is known. Possible\n"
                "                                                         types: nonstandard, pubkey, pubkeyhash, scripthash, multisig, nulldata, witness_v0_keyhash,\n"
                "                                                         witness_v0_scripthash, witness_unknown.\n"
                "  \"hex\" : \"hex\",                      (string, optional) The redeemscript for the p2sh address.\n"
                "  \"pubkeys\"                           (array, optional) Array of pubkeys associated with the known redeemscript (only if script is multisig).\n"
                "    [\n"
                "      \"pubkey\" (string)\n"
                "      ,...\n"
                "    ]\n"
                "  \"sigsrequired\" : xxxxx              (numeric, optional) The number of signatures required to spend multisig output (only if script is multisig).\n"
                "  \"pubkey\" : \"publickeyhex\",          (string, optional) The hex value of the raw public key for single-key addresses (possibly embedded in P2SH or P2WSH).\n"
                "  \"embedded\" : {...},                 (object, optional) Information about the address embedded in P2SH or P2WSH, if relevant and known. Includes all\n"
                "                                                         getaddressinfo output fields for the embedded address, excluding metadata (timestamp, hdkeypath,\n"
                "                                                         hdseedid) and relation to the wallet (ismine, iswatchonly).\n"
                "  \"iscompressed\" : true|false,        (boolean, optional) If the pubkey is compressed.\n"
                "  \"label\" :  \"label\"                  (string) The label associated with the address, \"\" is the default label.\n"
                "  \"account\" : \"account\"                 (string) DEPRECATED. This field will be removed in v5.0. To see this deprecated field, start kristatechd with -deprecatedrpc=accounts. The account associated with the address, \"\" is the default account\n"
                "  \"timestamp\" : timestamp,            (number, optional) The creation time of the key, if available, expressed in the UNIX epoch time.\n"
                "  \"hdkeypath\" : \"keypath\"             (string, optional) The HD keypath, if the key is HD and available.\n"
                "  \"hdseedid\" : \"<hash160>\"            (string, optional) The Hash160 of the HD seed.\n"
                "  \"hdmasterfingerprint\" : \"<hash160>\" (string, optional) The fingerprint of the master key.\n"
                "  \"labels\"                            (json object) An array of labels associated with the address. Currently limited to one label but returned\n"
                "                                               as an array to keep the API stable if multiple labels are enabled in the future.\n"
                "    [\n"
                "      { (json object of label data)\n"
                "        \"name\" : \"labelname\" (string) The label.\n"
                "        \"purpose\" : \"purpose\" (string) The purpose of the associated address (send or receive).\n"
                "      }\n"
                "    ]\n"
                "}\n"

                "\nExamples:\n" +
                HelpExampleCli("getaddressinfo", example_address) + HelpExampleRpc("getaddressinfo", example_address)
                );

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK(pwallet->cs_wallet);

    UniValue ret(UniValue::VOBJ);

    CTxDestination dest = DecodeDestination(request.params[0].get_str());
    // Make sure the destination is valid
    if (!IsValidDestination(dest)) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid address");
    }

    std::string currentAddress = request.params[0].get_str();
    ret.pushKV("address", currentAddress);

    CScript scriptPubKey = GetScriptForDestination(dest);
    ret.pushKV("scriptPubKey", HexStr(scriptPubKey.begin(), scriptPubKey.end()));

    isminetype mine = IsMine(*pwallet, dest);
    ret.pushKV("ismine", bool(mine & ISMINE_SPENDABLE_ALL));
    ret.pushKV("iswatchonly", bool(mine & ISMINE_WATCH_ONLY));
    ret.pushKVs(DescribeAddress(dest, static_cast<unsigned int>(mine), pwallet.get()));

    if (!pwallet->mapKeyMetadata.empty() || !pwallet->mapDescriptors.empty()) {
        std::map<CKeyID, KeyOriginInfo> origins;
        for (const auto& kv : pwallet->mapKeyMetadata) {
            if (kv.second.HasKeyOrigin()) {
                origins[kv.first] = kv.second.key_origin;
            }
        }
        const std::string inferred = InferDescriptor(scriptPubKey, *pwallet, &origins);
        if (!inferred.empty()) {
            ret.pushKV("desc", inferred);
        }
    }

    // Return label field if existing. Currently only one label can be
    // associated with an address, so the label should be equivalent to the
    // value of the name key/value pair in the labels array below.
    if (pwallet->mapAddressBook.count(dest)) {
        ret.pushKV("label", pwallet->mapAddressBook[dest].name);
        if (IsDeprecatedRPCEnabled("accounts")) {
            ret.pushKV("account", pwallet->mapAddressBook[dest].name);
        }
    }

    // TODO: Backport IsChange.
    //ret.pushKV("ischange", pwallet->IsChange(scriptPubKey));

    ScriptPubKeyMan* spk_man = pwallet->GetScriptPubKeyMan();
    if (spk_man) {
        CKeyID keyID;
        if (const CKeyID* k = boost::get<CKeyID>(&dest)) {
            keyID = *k;
        } else if (const WitnessV0KeyHash* wk = boost::get<WitnessV0KeyHash>(&dest)) {
            keyID = CKeyID(*wk);
        } else if (const WitnessV1Taproot* tr = boost::get<WitnessV1Taproot>(&dest)) {
            TaprootSpendInfo tapInfo;
            if (pwallet->GetTaprootSpendInfo(*tr, tapInfo)) {
                keyID = tapInfo.internalKeyID;
            }
        } else if (const CScriptID* sid = boost::get<CScriptID>(&dest)) {
            CScript subscript;
            txnouttype whichType;
            std::vector<std::vector<unsigned char>> vSolutions;
            if (pwallet->GetCScript(*sid, subscript) && Solver(subscript, whichType, vSolutions) &&
                whichType == TX_WITNESS_V0_KEYHASH && vSolutions.size() == 1 && vSolutions[0].size() == 20) {
                keyID = CKeyID(uint160(vSolutions[0]));
            }
        }
        if (!keyID.IsNull()) {
            std::map<CKeyID, CKeyMetadata>::iterator it = pwallet->mapKeyMetadata.find(keyID);
            if(it != pwallet->mapKeyMetadata.end()) {
                const CKeyMetadata& meta = it->second;
                ret.pushKV("timestamp", meta.nCreateTime);
                const bool nonzeroFp = (meta.key_origin.fingerprint[0] | meta.key_origin.fingerprint[1] |
                                        meta.key_origin.fingerprint[2] | meta.key_origin.fingerprint[3]) != 0;
                if (meta.HasKeyOrigin() && (nonzeroFp || !meta.key_origin.path.empty())) {
                    ret.pushKV("hdkeypath", meta.key_origin.pathToString());
                    if (!meta.hd_seed_id.IsNull()) {
                        ret.pushKV("hdseedid", meta.hd_seed_id.GetHex());
                    }
                    ret.pushKV("hdmasterfingerprint", HexStr(meta.key_origin.fingerprint, meta.key_origin.fingerprint + 4));
                }
            }
        }
    }

    // Return a `labels` array containing the label associated with the address,
    // equivalent to the `label` field above. Currently only one label can be
    // associated with an address, but we return an array so the API remains
    // stable if we allow multiple labels to be associated with an address in
    // the future.
    //
    // DEPRECATED: The previous behavior of returning an array containing a JSON
    // object of `name` and `purpose` key/value pairs has been deprecated.
    UniValue labels(UniValue::VARR);
    std::map<CTxDestination, AddressBook::CAddressBookData>::iterator mi = pwallet->mapAddressBook.find(dest);
    if (mi != pwallet->mapAddressBook.end()) {
        labels.push_back(AddressBookDataToJSON(mi->second, true));
    }
    ret.pushKV("labels", std::move(labels));

    return ret;
}

UniValue getaddressesbylabel(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "getaddressesbylabel \"label\"\n"
            "\nReturns the list of addresses assigned the specified label.\n"

            "\nArguments:\n"
            "1. \"label\"  (string, required) The label.\n"

            "\nResult:\n"
            "{ (json object with addresses as keys)\n"
            "  \"address\": { (json object with information about address)\n"
            "    \"purpose\": \"string\" (string)  Purpose of address (\"send\" for sending address, \"receive\" for receiving address)\n"
            "  },...\n"
            "}\n"

            "\nExamples:\n"
            + HelpExampleCli("getaddressesbylabel", "\"tabby\"")
            + HelpExampleRpc("getaddressesbylabel", "\"tabby\"")
        );

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK(pwallet->cs_wallet);

    std::string label = LabelFromValue(request.params[0]);

    // Find all addresses that have the given label
    UniValue ret(UniValue::VOBJ);
    for (const std::pair<CTxDestination, AddressBook::CAddressBookData>& item : pwallet->mapAddressBook) {
        if (item.second.name == label) {
            ret.pushKV(EncodeDestination(item.first), AddressBookDataToJSON(item.second, false));
        }
    }

    if (ret.empty()) {
        throw JSONRPCError(RPC_WALLET_INVALID_LABEL_NAME, std::string("No addresses with label " + label));
    }

    return ret;
}

UniValue listlabels(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 1)
        throw std::runtime_error(
            "listlabels ( \"purpose\" )\n"
            "\nReturns the list of all labels, or labels that are assigned to addresses with a specific purpose.\n"

            "\nArguments:\n"
            "1. \"purpose\"    (string, optional) Address purpose to list labels for ('send','receive'). An empty string is the same as not providing this argument.\n"

            "\nResult:\n"
            "[               (json array of string)\n"
            "  \"label\",      (string) Label name\n"
            "  ...\n"
            "]\n"

            "\nExamples:\n"
            "\nList all labels\n"
            + HelpExampleCli("listlabels", "") +
            "\nList labels that have receiving addresses\n"
            + HelpExampleCli("listlabels", "receive") +
            "\nList labels that have sending addresses\n"
            + HelpExampleCli("listlabels", "send") +
            "\nAs json rpc call\n"
            + HelpExampleRpc("listlabels", "receive")
        );

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK(pwallet->cs_wallet);

    std::string purpose;
    if (!request.params[0].isNull()) {
        purpose = request.params[0].get_str();
    }

    // Add to a set to sort by label name, then insert into Univalue array
    std::set<std::string> label_set;
    for (const std::pair<CTxDestination, AddressBook::CAddressBookData>& entry : pwallet->mapAddressBook) {
        if (purpose.empty() || entry.second.purpose == purpose) {
            label_set.insert(entry.second.name);
        }
    }

    UniValue ret(UniValue::VARR);
    for (const std::string& name : label_set) {
        ret.push_back(name);
    }

    return ret;
}

CPubKey parseWIFKey(const std::string& strKey, CWallet* pwallet)
{
    CKey key = KeyIO::DecodeSecret(strKey);
    if (!key.IsValid()) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid private key");
    }

    if (HaveKey(pwallet, key)) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Already have this key (either as an HD seed or as a loose private key)");
    }
    return pwallet->GetScriptPubKeyMan()->DeriveNewSeed(key);
}

UniValue upgradewallet(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error("upgradewallet\n"
                                 "Bump the wallet features to the latest supported version. Non-HD wallets will be upgraded to HD wallet functionality. "
                                 "Marking all the previous keys as pre-split keys and managing them separately. Once the last key in the pre-split keypool gets marked as used (received balance), the wallet will automatically start using the HD generated keys.\n"
                                 "The upgraded HD wallet will have a new HD seed set so that new keys added to the keypool will be derived from this new seed.\n"
                                 "\nNote that you will need to MAKE A NEW BACKUP of your wallet after upgrade it.\n"
                                 + HelpExampleCli("upgradewallet", "") + HelpExampleRpc("upgradewallet", "")
        );

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    EnsurePrivateKeysEnabled(pwallet.get());
    EnsureWalletIsUnlocked(pwallet.get());

    LOCK2(cs_main, pwallet->cs_wallet);

    // Get version
    int prev_version = pwallet->GetVersion();

    WalletFeature features = FEATURE_PRE_SPLIT_KEYPOOL;

    // Upgrade wallet's version
    pwallet->SetMinVersion(features);
    pwallet->SetMaxVersion(features);

    // Upgrade to HD
    std::string upgradeError;
    if (!pwallet->Upgrade(upgradeError, prev_version)) {
        upgradeError = strprintf("Error: Cannot upgrade wallet, %s", upgradeError);
        throw JSONRPCError(RPC_WALLET_ERROR, upgradeError);
    }

    return NullUniValue;
}

UniValue sethdseed(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 2)
        throw std::runtime_error("sethdseed ( newkeypool \"seed\" )\n"
               "Set or generate a new HD wallet seed. Non-HD wallets will not be upgraded to being a HD wallet. Wallets that are already\n"
               "HD will have a new HD seed set so that new keys added to the keypool will be derived from this new seed.\n"
               "\nNote that you will need to MAKE A NEW BACKUP of your wallet after setting the HD wallet seed.\n\n"
               "\nArguments:\n"
               "1. newkeypool (boolean, optional, default true): Whether to flush old unused addresses, including change addresses, from the keypool and regenerate it.\n"
               "           If true, the next address from getnewaddress and change address from getrawchangeaddress will be from this new seed.\n"
               "           If false, addresses (including change addresses if the wallet already had HD Chain Split enabled) from the existing\n"
               "           keypool will be used until it has been depleted."
               "2. \"seed\" (string, optional, default random seed): The WIF private key to use as the new HD seed.\n"
               "           The seed value can be retrieved using the dumpwallet command. It is the private key marked hdseed=1"
               + HelpExampleCli("sethdseed", "")
               + HelpExampleCli("sethdseed", "false")
               + HelpExampleCli("sethdseed", "true \"wifkey\"")
               + HelpExampleRpc("sethdseed", "true, \"wifkey\"")
        );

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    EnsurePrivateKeysEnabled(pwallet.get());

    if (IsInitialBlockDownload()) {
        throw JSONRPCError(RPC_CLIENT_IN_INITIAL_DOWNLOAD, "Cannot set a new HD seed while still in Initial Block Download");
    }

    LOCK2(cs_main, pwallet->cs_wallet);

    // Do not do anything to non-HD wallets
    if (!pwallet->CanSupportFeature(FEATURE_PRE_SPLIT_KEYPOOL)) {
        throw JSONRPCError(RPC_WALLET_ERROR, "Cannot set a HD seed on a non-HD wallet. Start with -upgradewallet in order to upgrade a non-HD wallet to HD");
    }

    EnsureWalletIsUnlocked(pwallet.get(), false);

    RPCTypeCheck(request.params, {UniValue::VBOOL, UniValue::VSTR}, true);

    bool flush_key_pool = true;
    if (request.params.size() > 0 && !request.params[0].isNull()) {
        flush_key_pool = request.params[0].get_bool();
    }

    ScriptPubKeyMan* spk_man = pwallet->GetScriptPubKeyMan();
    CPubKey master_pub_key;
    if (request.params.size() <= 1 || request.params[1].isNull()) {
        master_pub_key = spk_man->GenerateNewSeed();
    } else {
        std::string strSeedWif = request.params[1].get_str();
        struct SeedCleanseGuard {
            std::string& s;
            ~SeedCleanseGuard() { if (!s.empty()) memory_cleanse(&s[0], s.size()); }
        } seedGuard{strSeedWif};
        master_pub_key = parseWIFKey(strSeedWif, pwallet.get());
    }

    spk_man->SetHDSeed(master_pub_key, true);
    if (flush_key_pool) spk_man->NewKeyPool();

    return NullUniValue;
}

UniValue getnewaddress(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 2)
        throw std::runtime_error(
            "getnewaddress ( \"label\" \"address_type\" )\n"
            "\nReturns a new KRISTA address for receiving payments.\n"
            "If 'label' is specified, it is added to the address book \n"
            "so payments received with the address will be associated with 'label'.\n"

            "\nArguments:\n"
            "1. \"label\"        (string, optional) The label name for the address to be linked to. if not provided, the default label \"\" is used. It can also be set to the empty string \"\" to represent the default label. The label does not need to exist, it will be created if there is no label by the given name.\n"
            "2. \"address_type\" (string, optional, default=\"legacy\") The address type to use. Options are \"legacy\", \"p2sh-segwit\", \"bech32\", and \"bech32m\".\n"

            "\nResult:\n"
            "\"KRISTAaddress\"    (string) The new KRISTA address\n"

            "\nExamples:\n" +
            HelpExampleCli("getnewaddress", "") + HelpExampleRpc("getnewaddress", ""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    if (!pwallet->IsWalletFlagSet(WALLET_FLAG_EXTERNAL_SIGNER)) {
        EnsurePrivateKeysEnabled(pwallet.get());
    }

    std::string addressType = GetArg("-addresstype", "legacy");
    if (request.params.size() > 1 && !request.params[1].isNull()) {
        addressType = request.params[1].get_str();
    }
    if (addressType != "legacy" && addressType != "p2sh-segwit" && addressType != "bech32" && addressType != "bech32m") {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Unknown address type '%s'", addressType));
    }

    LOCK2(cs_main, pwallet->cs_wallet);
    std::string label;
    if (request.params.size() > 0 && !request.params[0].isNull()) {
        label = LabelFromValue(request.params[0]);
    }

    if (pwallet->IsWalletFlagSet(WALLET_FLAG_DESCRIPTORS)) {
        CTxDestination descDest;
        std::string err;
        if (!pwallet->GetNewDescriptorDestination(addressType, /*internal=*/false, descDest, err, label)) {
            throw JSONRPCError(RPC_WALLET_KEYPOOL_RAN_OUT, err);
        }
        return EncodeDestination(descDest);
    }

    if (addressType == "legacy") {
        return EncodeDestination(GetNewAddressFromLabel(pwallet.get(), AddressBook::AddressBookPurpose::RECEIVE, request.params));
    }

    if (!pwallet->IsLocked()) {
        pwallet->TopUpKeyPool();
    }

    CPubKey newKey;
    bool derivedPurposeKey = false;
    if (addressType == "bech32" || addressType == "bech32m") {
        ScriptPubKeyMan* spk = pwallet->GetScriptPubKeyMan();
        if (spk && spk->IsHDEnabled() && !pwallet->IsLocked()) {
            CWalletDB batch(pwallet->strWalletFile);
            const uint32_t purpose = (addressType == "bech32m") ? 86U : 84U;
            derivedPurposeKey = spk->DerivePurposeNewKey(batch, purpose, HDChain::ChangeType::EXTERNAL, newKey);
        }
    }
    if (!derivedPurposeKey) {
        if (!pwallet->GetKeyFromPool(newKey, HDChain::ChangeType::EXTERNAL)) {
            throw JSONRPCError(RPC_WALLET_KEYPOOL_RAN_OUT, "Error: Keypool ran out, please call keypoolrefill first, or unlock the wallet.");
        }
    }
    if (!newKey.IsCompressed()) {
        throw JSONRPCError(RPC_WALLET_ERROR, "SegWit/Taproot addresses require compressed public keys");
    }

    const CKeyID keyID = newKey.GetID();
    if (!derivedPurposeKey) {
        pwallet->mapKeyMetadata[keyID].nCreateTime = GetTime();
        if (pwallet->fFileBacked) {
            CWalletDB(pwallet->strWalletFile).WriteKeyMetadata(newKey, pwallet->mapKeyMetadata[keyID]);
        }
    }

    CTxDestination dest;
    if (addressType == "bech32m") {
        const CXOnlyPubKey internal(newKey.begin() + 1, 32);
        const CPubKey tweaked = internal.CreateTapTweak(nullptr, nullptr);
        if (!tweaked.IsCompressed() || !tweaked.IsValid()) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Failed creating Taproot output key");
        }
        dest = WitnessV1Taproot(CXOnlyPubKey(tweaked.begin() + 1, 32));
    } else if (addressType == "bech32") {
        dest = WitnessV0KeyHash(keyID);
    } else {
        pwallet->LearnRelatedScripts(newKey);
        dest = CScriptID(GetScriptForDestination(WitnessV0KeyHash(keyID)));
    }
    if (!pwallet->SetAddressBook(dest, label, AddressBook::AddressBookPurpose::RECEIVE)) {
        throw std::runtime_error("getnewaddress: SetAddressBook failed");
    }
    return EncodeDestination(dest);
}

UniValue ListaddressesForPurpose(CWallet* pwallet, const std::string strPurpose)
{
    UniValue ret(UniValue::VARR);
    {
        LOCK(pwallet->cs_wallet);
        for (const auto& addr : pwallet->mapAddressBook) {
            if (addr.second.purpose != strPurpose) continue;
            UniValue entry(UniValue::VOBJ);
            entry.push_back(Pair("label", addr.second.name));
            entry.push_back(Pair("address", EncodeDestination(addr.first)));
            ret.push_back(entry);
        }
    }

    return ret;
}

CTxDestination GetLabelDestination(CWallet* const pwallet, const std::string& label, bool bForceNew = false)
{
    CTxDestination dest;
    if (!pwallet->GetLabelDestination(dest, label, bForceNew)) {
        throw JSONRPCError(RPC_WALLET_KEYPOOL_RAN_OUT, "Error: Keypool ran out, please call keypoolrefill first");
    }

    return dest;
}

UniValue getaccountaddress(const JSONRPCRequest& request)
{
    if (!IsDeprecatedRPCEnabled("accounts")) {
        if (request.fHelp) {
            throw std::runtime_error("getaccountaddress (Deprecated, will be removed in v5.0. To use this command, start kristatechd with -deprecatedrpc=accounts)");
        }
        throw JSONRPCError(RPC_METHOD_DEPRECATED, "getaccountaddress is deprecated and will be removed in v5.0. To use this command, start kristatechd with -deprecatedrpc=accounts.");
    }

    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "getaccountaddress \"account\"\n"
            "\nDEPRECATED. Returns the current Bitcoin address for receiving payments to this account.\n"

            "\nArguments:\n"
            "1. \"account\"       (string, required) The account for the address. It can also be set to the empty string \"\" to represent the default account. The account does not need to exist, it will be created and a new address created  if there is no account by the given name.\n"

            "\nResult:\n"
            "\"KRISTAaddress\"   (string) The account KRISTA address.\n"

            "\nExamples:\n" +
            HelpExampleCli("getaccountaddress", "") + HelpExampleCli("getaccountaddress", "\"\"") +
            HelpExampleCli("getaccountaddress", "\"myaccount\"") + HelpExampleRpc("getaccountaddress", "\"myaccount\""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    // Parse the account first so we don't generate a key if there's an error
    std::string account = LabelFromValue(request.params[0]);

    UniValue ret(UniValue::VSTR);

    ret = EncodeDestination(GetLabelDestination(pwallet.get(), account));
    return ret;
}


UniValue getrawchangeaddress(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 1)
        throw std::runtime_error(
            "getrawchangeaddress ( \"address_type\" )\n"
            "\nReturns a new KRISTA address, for receiving change.\n"
            "This is for use with raw transactions, NOT normal use.\n"

            "\nArguments:\n"
            "1. \"address_type\"  (string, optional, default=\"legacy\") The address type to use. Options are \"legacy\", \"p2sh-segwit\", \"bech32\", and \"bech32m\".\n"

            "\nResult:\n"
            "\"address\"    (string) The address\n"

            "\nExamples:\n" +
            HelpExampleCli("getrawchangeaddress", "") + HelpExampleRpc("getrawchangeaddress", ""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    if (!pwallet->IsWalletFlagSet(WALLET_FLAG_EXTERNAL_SIGNER)) {
        EnsurePrivateKeysEnabled(pwallet.get());
    }

    std::string addressType = GetArg("-changetype", GetArg("-addresstype", "legacy"));
    if (request.params.size() > 0 && !request.params[0].isNull()) {
        addressType = request.params[0].get_str();
    }
    if (addressType != "legacy" && addressType != "p2sh-segwit" && addressType != "bech32" && addressType != "bech32m") {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Unknown address type '%s'", addressType));
    }

    LOCK2(cs_main, pwallet->cs_wallet);

    if (pwallet->IsWalletFlagSet(WALLET_FLAG_DESCRIPTORS)) {
        CTxDestination descDest;
        std::string err;
        if (!pwallet->GetNewDescriptorDestination(addressType, /*internal=*/true, descDest, err)) {
            throw JSONRPCError(RPC_WALLET_KEYPOOL_RAN_OUT, err);
        }
        return EncodeDestination(descDest);
    }

    if (!pwallet->IsLocked())
        pwallet->TopUpKeyPool();

    CPubKey vchPubKey;
    bool derivedPurposeKey = false;
    if (addressType == "bech32" || addressType == "bech32m") {
        ScriptPubKeyMan* spk = pwallet->GetScriptPubKeyMan();
        if (spk && spk->IsHDEnabled() && !pwallet->IsLocked()) {
            CWalletDB batch(pwallet->strWalletFile);
            const uint32_t purpose = (addressType == "bech32m") ? 86U : 84U;
            derivedPurposeKey = spk->DerivePurposeNewKey(batch, purpose, HDChain::ChangeType::INTERNAL, vchPubKey);
        }
    }
    CReserveKey reservekey(pwallet.get());
    if (!derivedPurposeKey) {
        if (!reservekey.GetReservedKey(vchPubKey, true))
            throw JSONRPCError(RPC_WALLET_KEYPOOL_RAN_OUT, "Error: Keypool ran out, please call keypoolrefill first");
        if (addressType != "legacy" && !vchPubKey.IsCompressed()) {
            throw JSONRPCError(RPC_WALLET_ERROR, "SegWit/Taproot addresses require compressed public keys");
        }
        reservekey.KeepKey();
    } else if (!vchPubKey.IsCompressed()) {
        throw JSONRPCError(RPC_WALLET_ERROR, "SegWit/Taproot addresses require compressed public keys");
    }

    CKeyID keyID = vchPubKey.GetID();
    if (addressType == "bech32m") {
        const CXOnlyPubKey internal(vchPubKey.begin() + 1, 32);
        const CPubKey tweaked = internal.CreateTapTweak(nullptr, nullptr);
        if (!tweaked.IsCompressed() || !tweaked.IsValid()) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Failed creating Taproot output key");
        }
        return EncodeDestination(WitnessV1Taproot(CXOnlyPubKey(tweaked.begin() + 1, 32)));
    }
    if (addressType == "bech32") {
        return EncodeDestination(WitnessV0KeyHash(keyID));
    }
    if (addressType == "p2sh-segwit") {
        pwallet->LearnRelatedScripts(vchPubKey);
        return EncodeDestination(CScriptID(GetScriptForDestination(WitnessV0KeyHash(keyID))));
    }

    return EncodeDestination(keyID);
}

UniValue addwitnessaddress(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "addwitnessaddress \"address\"\n"
            "\nAdd a witness address for a script (with pubkey or redeemscript known).\n"
            "Returns the witness address (P2SH-SegWit).\n"

            "\nArguments:\n"
            "1. \"address\"       (string, required) A KRISTA P2PKH or P2SH address whose key or redeemScript is in the wallet.\n"

            "\nResult:\n"
            "\"witnessaddress\"   (string) The P2SH-SegWit KRISTA address.\n"

            "\nExamples:\n" +
            HelpExampleCli("addwitnessaddress", "\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\"") +
            HelpExampleRpc("addwitnessaddress", "\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    const CTxDestination dest = DecodeDestination(request.params[0].get_str());
    if (!IsValidDestination(dest)) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid KRISTA address");
    }

    CScript witprog;
    if (const CKeyID* keyID = boost::get<CKeyID>(&dest)) {
        CPubKey vchPubKey;
        if (!pwallet->GetPubKey(*keyID, vchPubKey)) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Public key not found in wallet");
        }
        if (!vchPubKey.IsCompressed()) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Witness address requires a compressed public key");
        }
        witprog = GetScriptForDestination(WitnessV0KeyHash(*keyID));
    } else if (const CScriptID* scriptID = boost::get<CScriptID>(&dest)) {
        CScript subscript;
        if (!pwallet->GetCScript(*scriptID, subscript)) {
            throw JSONRPCError(RPC_WALLET_ERROR, "No redeemScript known for P2SH address");
        }
        int witVer = 0;
        std::vector<unsigned char> witProg;
        if (subscript.IsWitnessProgram(witVer, witProg)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Address is already a witness script");
        }
        txnouttype whichType;
        std::vector<std::vector<unsigned char>> vSolutions;
        if (Solver(subscript, whichType, vSolutions)) {
            if (whichType == TX_PUBKEY && !CPubKey(vSolutions[0]).IsCompressed()) {
                throw JSONRPCError(RPC_WALLET_ERROR, "Witness address requires compressed public keys");
            }
            if (whichType == TX_MULTISIG) {
                for (size_t i = 1; i + 1 < vSolutions.size(); ++i) {
                    if (!CPubKey(vSolutions[i]).IsCompressed()) {
                        throw JSONRPCError(RPC_WALLET_ERROR, "Witness multisig requires compressed public keys");
                    }
                }
            }
        }
        if (!pwallet->AddWitnessScript(subscript)) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Failed to store witnessScript");
        }
        witprog = GetScriptForWitness(subscript);
    } else {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Address must be P2PKH or P2SH");
    }

    if (!pwallet->AddCScript(witprog)) {
        throw JSONRPCError(RPC_WALLET_ERROR, "Error adding witness program redeemScript to wallet");
    }

    std::string label;
    std::string purpose = AddressBook::AddressBookPurpose::RECEIVE;
    const auto itBook = pwallet->mapAddressBook.find(dest);
    if (itBook != pwallet->mapAddressBook.end()) {
        label = itBook->second.name;
        purpose = itBook->second.purpose;
    }
    const CScriptID witID(witprog);
    pwallet->SetAddressBook(witID, label, purpose);
    return EncodeDestination(witID);
}


UniValue setlabel(const JSONRPCRequest& request)
{
    if (!IsDeprecatedRPCEnabled("accounts") && request.strMethod == "setaccount") {
        if (request.fHelp) {
            throw std::runtime_error("setaccount (Deprecated, will be removed in v5.0. To use this command, start kristatechd with -deprecatedrpc=accounts)");
        }
        throw JSONRPCError(RPC_METHOD_DEPRECATED, "setaccount is deprecated and will be removed in v5.0. To use this command, start kristatechd with -deprecatedrpc=accounts.");
    }

    if (request.fHelp || request.params.size() != 2)
        throw std::runtime_error(
            "setlabel \"KRISTAaddress\" \"label\"\n"
            "\nSets the label associated with the given address.\n"

            "\nArguments:\n"
            "1. \"KRISTAaddress\"   (string, required) The KRISTA address to be associated with a label.\n"
            "2. \"label\"         (string, required) The label to assign to the address.\n"

            "\nExamples:\n" +
            HelpExampleCli("setlabel", "\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\" \"tabby\"") + HelpExampleRpc("setlabel", "\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\", \"tabby\""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    CTxDestination dest = DecodeDestination(request.params[0].get_str());
    if (!IsValidDestination(dest))
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid KRISTA address");

    auto itExisting = pwallet->mapAddressBook.find(dest);
    std::string old_label = (itExisting != pwallet->mapAddressBook.end()) ? itExisting->second.name : "";
    std::string label = LabelFromValue(request.params[1]);

    if (IsMine(*pwallet, dest)) {
        if (request.strMethod == "setaccount" && old_label != label && dest == GetLabelDestination(pwallet.get(), old_label)) {
            // for setaccount, call GetLabelDestination so a new receive address is created for the old account
            GetLabelDestination(pwallet.get(), old_label, true);
        }
    }

    std::string strPurpose = IsMine(*pwallet, dest)
        ? AddressBook::AddressBookPurpose::RECEIVE
        : AddressBook::AddressBookPurpose::SEND;
    if (itExisting != pwallet->mapAddressBook.end() &&
        !itExisting->second.purpose.empty() &&
        itExisting->second.purpose != "unknown") {
        strPurpose = itExisting->second.purpose;
    }
    pwallet->SetAddressBook(dest, label, strPurpose);

    // Detect when there are no addresses using this label.
    // If so, delete the account record for it. Labels, unlike addresses, can be deleted,
    // and if we wouldn't do this, the record would stick around forever.
    if (!old_label.empty() && old_label != label) {
        bool found_address = false;
        for (const std::pair<CTxDestination, AddressBook::CAddressBookData>& item : pwallet->mapAddressBook) {
            if (item.second.name == old_label) {
                found_address = true;
                break;
            }
        }
        if (!found_address) {
            pwallet->DeleteLabel(old_label);
        }
    }

    return NullUniValue;
}


UniValue getaccount(const JSONRPCRequest& request)
{
    if (!IsDeprecatedRPCEnabled("accounts")) {
        if (request.fHelp) {
            throw std::runtime_error("getaccount (Deprecated, will be removed in v5.0. To use this command, start kristatechd with -deprecatedrpc=accounts)");
        }
        throw JSONRPCError(RPC_METHOD_DEPRECATED, "getaccount is deprecated and will be removed in v5.0. To use this command, start kristatechd with -deprecatedrpc=accounts.");
    }

    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "getaccount \"KRISTAaddress\"\n"
            "\nDEPRECATED. Returns the account associated with the given address.\n"

            "\nArguments:\n"
            "1. \"KRISTAaddress\"  (string, required) The KRISTA address for account lookup.\n"

            "\nResult:\n"
            "\"accountname\"        (string) the account address\n"

            "\nExamples:\n" +
            HelpExampleCli("getaccount", "\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\"") + HelpExampleRpc("getaccount", "\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    CTxDestination address = DecodeDestination(request.params[0].get_str());
    if (!IsValidDestination(address))
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid KRISTA address");

    std::string strAccount;
    std::map<CTxDestination, AddressBook::CAddressBookData>::iterator mi = pwallet->mapAddressBook.find(address);
    if (mi != pwallet->mapAddressBook.end() && !(*mi).second.name.empty())
        strAccount = (*mi).second.name;
    return strAccount;
}


UniValue getaddressesbyaccount(const JSONRPCRequest& request)
{
    if (!IsDeprecatedRPCEnabled("accounts")) {
        if (request.fHelp) {
            throw std::runtime_error("getaddressesbyaccount (Deprecated, will be removed in v5.0. To use this command, start kristatechd with -deprecatedrpc=accounts)");
        }
        throw JSONRPCError(RPC_METHOD_DEPRECATED, "getaddressesbyaccount is deprecated and will be removed in v5.0. To use this command, start kristatechd with -deprecatedrpc=accounts.");
    }

    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "getaddressesbyaccount \"account\"\n"
            "\nDEPRECATED. Returns the list of addresses for the given account.\n"

            "\nArguments:\n"
            "1. \"account\"  (string, required) The account name.\n"

            "\nResult:\n"
            "[                     (json array of string)\n"
            "  \"KRISTAaddress\"  (string) a KRISTA address associated with the given account\n"
            "  ,...\n"
            "]\n"

            "\nExamples:\n" +
            HelpExampleCli("getaddressesbyaccount", "\"tabby\"") + HelpExampleRpc("getaddressesbyaccount", "\"tabby\""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    std::string strAccount = LabelFromValue(request.params[0]);

    // Find all addresses that have the given account
    UniValue ret(UniValue::VARR);
    for (const PAIRTYPE(CTxDestination, AddressBook::CAddressBookData) & item : pwallet->mapAddressBook) {
        const CTxDestination& address = item.first;
        const std::string& strName = item.second.name;
        if (strName == strAccount)
            ret.push_back(EncodeDestination(address));
    }
    return ret;
}

void SendMoney(CWallet* pwallet, const CTxDestination& address, CAmount nValue, CWalletTx& wtxNew)
{
    EnsurePrivateKeysEnabled(pwallet);

    // Check amount
    if (nValue <= 0)
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid amount");

    if (nValue > pwallet->GetAvailableBalance())
        throw JSONRPCError(RPC_WALLET_INSUFFICIENT_FUNDS, "Insufficient funds");

    if (!g_connman)
        throw JSONRPCError(RPC_CLIENT_P2P_DISABLED, "Error: Peer-to-peer functionality missing or disabled");

    std::string strError;
    if (pwallet->IsLocked()) {
        strError = "Error: Wallet locked, unable to create transaction!";
        LogPrintf("SendMoney() : %s", strError);
        throw JSONRPCError(RPC_WALLET_ERROR, strError);
    }

    // Parse KRISTA address
    CScript scriptPubKey = GetScriptForDestination(address);

    // Create and send the transaction
    CReserveKey reservekey(pwallet);
    CAmount nFeeRequired;
    if (!pwallet->CreateTransaction(scriptPubKey, nValue, wtxNew, reservekey, nFeeRequired, strError, nullptr, ALL_COINS, (CAmount)0)) {
        if (nValue + nFeeRequired > pwallet->GetAvailableBalance())
            strError = strprintf("Error: This transaction requires a transaction fee of at least %s because of its amount, complexity, or use of recently received funds!", FormatMoney(nFeeRequired));
        LogPrintf("SendMoney() : %s\n", strError);
        throw JSONRPCError(RPC_WALLET_ERROR, strError);
    }
    const CWallet::CommitResult&& res = pwallet->CommitTransaction(wtxNew, reservekey, g_connman.get());
    if (res.status != CWallet::CommitStatus::OK)
        throw JSONRPCError(RPC_WALLET_ERROR, res.ToString());
}

UniValue sendtoaddress(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 2 || request.params.size() > 4)
        throw std::runtime_error(
            "sendtoaddress \"KRISTAaddress\" amount ( \"comment\" \"comment-to\" )\n"
            "\nSend an amount to a given address. The amount is a real and is rounded to the nearest 0.00000001\n" +
            HelpRequiringPassphraseForRequest(request) + "\n"

            "\nArguments:\n"
            "1. \"KRISTAaddress\"  (string, required) The KRISTA address to send to.\n"
            "2. \"amount\"      (numeric, required) The amount in KRISTA to send. eg 0.1\n"
            "3. \"comment\"     (string, optional) A comment used to store what the transaction is for. \n"
            "                             This is not part of the transaction, just kept in your wallet.\n"
            "4. \"comment-to\"  (string, optional) A comment to store the name of the person or organization \n"
            "                             to which you're sending the transaction. This is not part of the \n"
            "                             transaction, just kept in your wallet.\n"

            "\nResult:\n"
            "\"transactionid\"  (string) The transaction id.\n"

            "\nExamples:\n" +
            HelpExampleCli("sendtoaddress", "\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\" 0.1") +
            HelpExampleCli("sendtoaddress", "\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\" 0.1 \"donation\" \"seans outpost\"") +
            HelpExampleRpc("sendtoaddress", "\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\", 0.1, \"donation\", \"seans outpost\""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    CTxDestination address = DecodeDestination(request.params[0].get_str());
    if (!IsValidDestination(address))
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid KRISTA address");

    // Amount
    CAmount nAmount = AmountFromValue(request.params[1]);

    // Wallet comments
    CWalletTx wtx;
    if (request.params.size() > 2 && !request.params[2].isNull() && !request.params[2].get_str().empty())
        wtx.mapValue["comment"] = request.params[2].get_str();
    if (request.params.size() > 3 && !request.params[3].isNull() && !request.params[3].get_str().empty())
        wtx.mapValue["to"] = request.params[3].get_str();

    EnsureWalletIsUnlocked(pwallet.get());

    SendMoney(pwallet.get(), address, nAmount, wtx);

    return wtx.GetHash().GetHex();
}

UniValue listaddressgroupings(const JSONRPCRequest& request)
{
    if (request.fHelp)
        throw std::runtime_error(
            "listaddressgroupings\n"
            "\nLists groups of addresses which have had their common ownership\n"
            "made public by common use as inputs or as the resulting change\n"
            "in past transactions\n"

            "\nResult:\n"
            "[\n"
            "  [\n"
            "    [\n"
            "      \"KRISTAaddress\",     (string) The KRISTA address\n"
            "      amount,                 (numeric) The amount in KRISTA\n"
            "      \"label\"             (string, optional) The label\n"
            "    ]\n"
            "    ,...\n"
            "  ]\n"
            "  ,...\n"
            "]\n"

            "\nExamples:\n" +
            HelpExampleCli("listaddressgroupings", "") + HelpExampleRpc("listaddressgroupings", ""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    UniValue jsonGroupings(UniValue::VARR);
    std::map<CTxDestination, CAmount> balances = pwallet->GetAddressBalances();
    for (std::set<CTxDestination> grouping : pwallet->GetAddressGroupings()) {
        UniValue jsonGrouping(UniValue::VARR);
        for (CTxDestination address : grouping) {
            UniValue addressInfo(UniValue::VARR);
            addressInfo.push_back(EncodeDestination(address));
            addressInfo.push_back(ValueFromAmount(balances[address]));
            {
                if (pwallet->mapAddressBook.find(address) != pwallet->mapAddressBook.end())
                    addressInfo.push_back(pwallet->mapAddressBook.find(address)->second.name);
            }
            jsonGrouping.push_back(addressInfo);
        }
        jsonGroupings.push_back(jsonGrouping);
    }
    return jsonGroupings;
}

UniValue signmessage(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 2 || request.params.size() > 3)
        throw std::runtime_error(
            "signmessage \"KRISTAaddress\" \"message\" ( \"mode\" )\n"
            "\nSign a message with the private key of an address (supports Legacy P2PKH and BIP-322 for SegWit/Taproot/P2SH)" +
            HelpRequiringPassphraseForRequest(request) + "\n"

            "\nArguments:\n"
            "1. \"KRISTAaddress\"  (string, required) The KRISTA address to use for the private key.\n"
            "2. \"message\"         (string, required) The message to create a signature of.\n"
            "3. \"mode\"            (string, optional, default=\"auto\") Signing format: 'auto' (legacy on P2PKH, bip322-simple on native SegWit/Taproot, bip322-full on P2SH), 'legacy', 'bip322-simple', or 'bip322-full'.\n"

            "\nResult:\n"
            "\"signature\"          (string) The signature of the message encoded in base 64\n"

            "\nExamples:\n"
            "\nUnlock the wallet for 30 seconds\n" +
            HelpExampleCli("walletpassphrase", "\"mypassphrase\" 30") +
            "\nCreate the signature\n" +
            HelpExampleCli("signmessage", "\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\" \"my message\"") +
            "\nVerify the signature\n" +
            HelpExampleCli("verifymessage", "\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\" \"signature\" \"my message\"") +
            "\nAs json rpc\n" +
            HelpExampleRpc("signmessage", "\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\", \"my message\""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    EnsurePrivateKeysEnabled(pwallet.get());

    LOCK2(cs_main, pwallet->cs_wallet);

    EnsureWalletIsUnlocked(pwallet.get());

    std::string strAddress = request.params[0].get_str();
    std::string strMessage = request.params[1].get_str();
    std::string strMode = "auto";
    if (request.params.size() >= 3 && !request.params[2].isNull()) {
        strMode = request.params[2].get_str();
    }

    if (strMode != "auto" && strMode != "legacy" && strMode != "bip322-simple" && strMode != "bip322-full") {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid mode; must be 'auto', 'legacy', 'bip322-simple', or 'bip322-full'");
    }

    CTxDestination dest = DecodeDestination(strAddress);
    if (!IsValidDestination(dest))
        throw JSONRPCError(RPC_TYPE_ERROR, "Invalid address");

    const CKeyID* keyID = boost::get<CKeyID>(&dest);
    const bool isNativeWitness =
        (boost::get<WitnessV0KeyHash>(&dest) != nullptr) ||
        (boost::get<WitnessV0ScriptHash>(&dest) != nullptr) ||
        (boost::get<WitnessV1Taproot>(&dest) != nullptr);
    const bool isScriptHash = (boost::get<CScriptID>(&dest) != nullptr);

    if (strMode == "legacy" || (strMode == "auto" && keyID != nullptr)) {
        if (!keyID)
            throw JSONRPCError(RPC_TYPE_ERROR, "Legacy message signing only supports P2PKH addresses");

        CKey key;
        if (!pwallet->GetKey(*keyID, key))
            throw JSONRPCError(RPC_WALLET_ERROR, "Private key not available");

        CHashWriter ss(SER_GETHASH, 0);
        ss << strMessageMagic;
        ss << strMessage;

        std::vector<unsigned char> vchSig;
        if (!key.SignCompact(ss.GetHash(), vchSig))
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Sign failed");

        return EncodeBase64(&vchSig[0], vchSig.size());
    }

    BIP322Mode bip322Mode = BIP322Mode::FULL;
    if (strMode == "bip322-simple") {
        if (!isNativeWitness)
            throw JSONRPCError(RPC_TYPE_ERROR, "bip322-simple mode requires a native SegWit or Taproot address");
        bip322Mode = BIP322Mode::SIMPLE;
    } else if (strMode == "auto") {
        if (isNativeWitness) {
            bip322Mode = BIP322Mode::SIMPLE;
        } else if (isScriptHash) {
            bip322Mode = BIP322Mode::FULL;
        } else {
            throw JSONRPCError(RPC_TYPE_ERROR, "Address does not support signing");
        }
    }

    const CScript scriptPubKey = GetScriptForDestination(dest);
    std::string sigOut;
    std::string errOut;
    if (!SignMessageBIP322(*pwallet, scriptPubKey, strMessage, bip322Mode, sigOut, errOut)) {
        throw JSONRPCError(RPC_WALLET_ERROR, errOut.empty() ? "BIP-322 signing failed" : errOut);
    }

    return sigOut;
}

UniValue getreceivedbyaddress(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "getreceivedbyaddress \"KRISTAaddress\" ( minconf )\n"
            "\nReturns the total amount received by the given KRISTAaddress in transactions with at least minconf confirmations.\n"

            "\nArguments:\n"
            "1. \"KRISTAaddress\"  (string, required) The KRISTA address for transactions.\n"
            "2. minconf             (numeric, optional, default=1) Only include transactions confirmed at least this many times.\n"

            "\nResult:\n"
            "amount   (numeric) The total amount in KRISTA received at this address.\n"

            "\nExamples:\n"
            "\nThe amount from transactions with at least 1 confirmation\n" +
            HelpExampleCli("getreceivedbyaddress", "\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\"") +
            "\nThe amount including unconfirmed transactions, zero confirmations\n" +
            HelpExampleCli("getreceivedbyaddress", "\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\" 0") +
            "\nThe amount with at least 6 confirmation, very safe\n" +
            HelpExampleCli("getreceivedbyaddress", "\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\" 6") +
            "\nAs a json rpc call\n" +
            HelpExampleRpc("getreceivedbyaddress", "\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\", 6"));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    // KRISTA address
    CTxDestination address = DecodeDestination(request.params[0].get_str());
    if (!IsValidDestination(address))
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid KRISTA address");
    CScript scriptPubKey = GetScriptForDestination(address);
    if (!IsMine(*pwallet, scriptPubKey))
        throw JSONRPCError(RPC_WALLET_ERROR, "Address not found in wallet");

    // Minimum confirmations
    int nMinDepth = 1;
    if (request.params.size() > 1)
        nMinDepth = request.params[1].get_int();

    // Tally
    CAmount nAmount = 0;
    for (std::map<uint256, CWalletTx>::iterator it = pwallet->mapWallet.begin(); it != pwallet->mapWallet.end(); ++it) {
        const CWalletTx& wtx = (*it).second;
        if (wtx.IsCoinBase() || !IsFinalTx(wtx))
            continue;

        for (const CTxOut& txout : wtx.vout)
            if (txout.scriptPubKey == scriptPubKey)
                if (wtx.GetDepthInMainChain() >= nMinDepth)
                    nAmount += txout.nValue;
    }

    return ValueFromAmount(nAmount);
}


UniValue getreceivedbylabel(const JSONRPCRequest& request)
{
    if (!IsDeprecatedRPCEnabled("accounts") && request.strMethod == "getreceivedbyaccount") {
        if (request.fHelp) {
            throw std::runtime_error("getreceivedbyaccount (Deprecated, will be removed in v5.0. To use this command, start kristatechd with -deprecatedrpc=accounts)");
        }
        throw JSONRPCError(RPC_METHOD_DEPRECATED, "getreceivedbyaccount is deprecated and will be removed in v5.0. To use this command, start kristatechd with -deprecatedrpc=accounts.");
    }

    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "getreceivedbylabel \"label\" ( minconf )\n"
            "\nReturns the total amount received by addresses with <label> in transactions with at least [minconf] confirmations.\n"

            "\nArguments:\n"
            "1. \"label\"      (string, required) The selected label, may be the default label using \"\".\n"
            "2. minconf          (numeric, optional, default=1) Only include transactions confirmed at least this many times.\n"

            "\nResult:\n"
            "amount              (numeric) The total amount in KRISTA received for this label.\n"

            "\nExamples:\n"
            "\nAmount received by the default label with at least 1 confirmation\n" +
            HelpExampleCli("getreceivedbylabel", "\"\"") +
            "\nAmount received at the tabby label including unconfirmed amounts with zero confirmations\n" +
            HelpExampleCli("getreceivedbylabel", "\"tabby\" 0") +
            "\nThe amount with at least 6 confirmation, very safe\n" +
            HelpExampleCli("getreceivedbylabel", "\"tabby\" 6") +
            "\nAs a json rpc call\n" +
            HelpExampleRpc("getreceivedbylabel", "\"tabby\", 6"));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    // Minimum confirmations
    int nMinDepth = 1;
    if (request.params.size() > 1)
        nMinDepth = request.params[1].get_int();

    // Get the set of pub keys assigned to label
    std::string label = LabelFromValue(request.params[0]);
    std::set<CTxDestination> setAddress = pwallet->GetLabelAddresses(label);

    // Tally
    CAmount nAmount = 0;
    for (std::map<uint256, CWalletTx>::iterator it = pwallet->mapWallet.begin(); it != pwallet->mapWallet.end(); ++it) {
        const CWalletTx& wtx = (*it).second;
        if (wtx.IsCoinBase() || !IsFinalTx(wtx))
            continue;

        for (const CTxOut& txout : wtx.vout) {
            CTxDestination address;
            if (ExtractDestination(txout.scriptPubKey, address) && IsMine(*pwallet, address) && setAddress.count(address))
                if (wtx.GetDepthInMainChain() >= nMinDepth)
                    nAmount += txout.nValue;
        }
    }

    return (double)nAmount / (double)COIN;
}

UniValue getbalance(const JSONRPCRequest& request)
{
    if (request.fHelp ||
        (request.params.size() > 4 && IsDeprecatedRPCEnabled("accounts")) ||
        (request.params.size() > 3 && !IsDeprecatedRPCEnabled("accounts")))
        throw std::runtime_error(
            "getbalance ( \"account\" minconf includeWatchonly )\n"
            "\nIf account is not specified, returns the server's total available balance.\n"
            "If account is specified (DEPRECATED), returns the balance in the account.\n"
            "Note that the account \"\" is not the same as leaving the parameter out.\n"
            "The server total may be different to the balance in the default \"\" account.\n"

            "\nArguments:\n"
            "1. \"account\"      (string, optional) DEPRECATED. This argument will be removed in v5.0.\n"
            "                    To use this deprecated argument, start kristatechd with -deprecatedrpc=accounts."
            "2. minconf          (numeric, optional, default=1) DEPRECATED. This argument will be removed in v5.0.\n"
            "                    To use this deprecated argument, start kristatechd with -deprecatedrpc=accounts. Only include transactions confirmed at least this many times.\n"
            "3. includeWatchonly (bool, optional, default=false) DEPRECATED. This argument will be removed in v5.0.\n"
            "                    To use this deprecated argument, start kristatechd with -deprecatedrpc=accounts. Also include balance in watchonly addresses (see 'importaddress')\n"
            
            "\nResult:\n"
            "amount              (numeric) The total amount in KRISTA received for this account.\n"

            "\nExamples:\n"
            "\nThe total amount in the wallet\n" +
            HelpExampleCli("getbalance", "") +
            "\nThe total amount in the wallet, with at least 5 confirmations\n" +
            HelpExampleCli("getbalance", "\"*\" 6") +
            "\nAs a json rpc call\n" +
            HelpExampleRpc("getbalance", "\"*\", 6"));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    if (IsDeprecatedRPCEnabled("accounts")) {
        if (request.params.size() == 0)
            return ValueFromAmount(pwallet->GetAvailableBalance());

        const std::string* account = request.params[0].get_str() != "*" ? &request.params[0].get_str() : nullptr;

        int nMinDepth = 1;
        if (request.params.size() > 1)
            nMinDepth = request.params[1].get_int();
        isminefilter filter = ISMINE_SPENDABLE;
        if (request.params.size() > 2 && request.params[2].get_bool())
            filter = filter | ISMINE_WATCH_ONLY;
        
        return ValueFromAmount(pwallet->GetLegacyBalance(filter, nMinDepth, account));
    }

    const int paramsSize = request.params.size();
    const int nMinDepth = (paramsSize > 0 ? request.params[0].get_int() : 0);
    isminefilter filter = ISMINE_SPENDABLE | (paramsSize > 1 && request.params[1].get_bool() ? ISMINE_WATCH_ONLY : ISMINE_NO);

    return ValueFromAmount(pwallet->GetAvailableBalance(filter, true, nMinDepth));
}

UniValue getunconfirmedbalance(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 0)
        throw std::runtime_error(
            "getunconfirmedbalance\n"
            "Returns the server's total unconfirmed balance\n");

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    return ValueFromAmount(pwallet->GetUnconfirmedBalance());
}


UniValue movecmd(const JSONRPCRequest& request)
{
    if (!IsDeprecatedRPCEnabled("accounts")) {
        if (request.fHelp) {
            throw std::runtime_error("move (Deprecated, will be removed in v5.0. To use this command, start kristatechd with -deprecatedrpc=accounts)");
        }
        throw JSONRPCError(RPC_METHOD_DEPRECATED, "move is deprecated and will be removed in v5.0. To use this command, start kristatechd with -deprecatedrpc=accounts.");
    }

    if (request.fHelp || request.params.size() < 3 || request.params.size() > 5)
        throw std::runtime_error(
            "move \"fromaccount\" \"toaccount\" amount ( minconf \"comment\" )\n"
            "\nDEPRECATED. Move a specified amount from one account in your wallet to another.\n"

            "\nArguments:\n"
            "1. \"fromaccount\"   (string, required) The name of the account to move funds from. May be the default account using \"\".\n"
            "2. \"toaccount\"     (string, required) The name of the account to move funds to. May be the default account using \"\".\n"
            "3. amount            (numeric, required) Quantity of KRISTA to move between accounts.\n"
            "4. minconf           (numeric, optional, default=1) Only use funds with at least this many confirmations.\n"
            "5. \"comment\"       (string, optional) An optional comment, stored in the wallet only.\n"

            "\nResult:\n"
            "true|false           (boolean) true if successful.\n"

            "\nExamples:\n"
            "\nMove 0.01 KRISTA from the default account to the account named tabby\n" +
            HelpExampleCli("move", "\"\" \"tabby\" 0.01") +
            "\nMove 0.01 KRISTA from timotei to akiko with a comment\n" +
            HelpExampleCli("move", "\"timotei\" \"akiko\" 0.01 1 \"happy birthday!\"") +
            "\nAs a json rpc call\n" +
            HelpExampleRpc("move", "\"timotei\", \"akiko\", 0.01, 1, \"happy birthday!\""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    std::string strFrom = LabelFromValue(request.params[0]);
    std::string strTo = LabelFromValue(request.params[1]);
    CAmount nAmount = AmountFromValue(request.params[2]);
    if (request.params.size() > 3)
        // unused parameter, used to be nMinDepth, keep type-checking it though
        (void)request.params[3].get_int();
    std::string strComment;
    if (request.params.size() > 4)
        strComment = request.params[4].get_str();

    CWalletDB walletdb(pwallet->strWalletFile);
    if (!walletdb.TxnBegin())
        throw JSONRPCError(RPC_DATABASE_ERROR, "database error");

    int64_t nNow = GetAdjustedTime();

    // Debit
    CAccountingEntry debit;
    debit.nOrderPos = pwallet->IncOrderPosNext(&walletdb);
    debit.strAccount = strFrom;
    debit.nCreditDebit = -nAmount;
    debit.nTime = nNow;
    debit.strOtherAccount = strTo;
    debit.strComment = strComment;
    pwallet->AddAccountingEntry(debit, walletdb);

    // Credit
    CAccountingEntry credit;
    credit.nOrderPos = pwallet->IncOrderPosNext(&walletdb);
    credit.strAccount = strTo;
    credit.nCreditDebit = nAmount;
    credit.nTime = nNow;
    credit.strOtherAccount = strFrom;
    credit.strComment = strComment;
    pwallet->AddAccountingEntry(credit, walletdb);

    if (!walletdb.TxnCommit())
        throw JSONRPCError(RPC_DATABASE_ERROR, "database error");

    return true;
}


UniValue sendfrom(const JSONRPCRequest& request)
{
    if (!IsDeprecatedRPCEnabled("accounts")) {
        if (request.fHelp) {
            throw std::runtime_error("sendfrom (Deprecated, will be removed in v5.0. To use this command, start kristatechd with -deprecatedrpc=accounts)");
        }
        throw JSONRPCError(RPC_METHOD_DEPRECATED, "sendfrom is deprecated and will be removed in v5.0. To use this command, start kristatechd with -deprecatedrpc=accounts.");
    }

    if (request.fHelp || request.params.size() < 3 || request.params.size() > 7)
        throw std::runtime_error(
            "sendfrom \"fromaccount\" \"toKRISTAaddress\" amount ( minconf \"comment\" \"comment-to\" )\n"
            "\nDEPRECATED (use sendtoaddress). Send an amount from an account to a KRISTA address.\n"
            "The amount is a real and is rounded to the nearest 0.00000001." +
            HelpRequiringPassphraseForRequest(request) + "\n"

            "\nArguments:\n"
            "1. \"fromaccount\"       (string, required) The name of the account to send funds from. May be the default account using \"\".\n"
            "2. \"toKRISTAaddress\"  (string, required) The KRISTA address to send funds to.\n"
            "3. amount                (numeric, required) The amount in KRISTA. (transaction fee is added on top).\n"
            "4. minconf               (numeric, optional, default=1) Only use funds with at least this many confirmations.\n"
            "5. \"comment\"           (string, optional) A comment used to store what the transaction is for. \n"
            "                                     This is not part of the transaction, just kept in your wallet.\n"
            "6. \"comment-to\"        (string, optional) An optional comment to store the name of the person or organization \n"
            "                                     to which you're sending the transaction. This is not part of the transaction, \n"
            "                                     it is just kept in your wallet.\n"
            
            "\nResult:\n"
            "\"transactionid\"        (string) The transaction id.\n"

            "\nExamples:\n"
            "\nSend 0.01 KRISTA from the default account to the address, must have at least 1 confirmation\n" +
            HelpExampleCli("sendfrom", "\"\" \"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\" 0.01") +
            "\nSend 0.01 from the tabby account to the given address, funds must have at least 6 confirmations\n" +
            HelpExampleCli("sendfrom", "\"tabby\" \"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\" 0.01 6 \"donation\" \"seans outpost\"") +
            "\nAs a json rpc call\n" +
            HelpExampleRpc("sendfrom", "\"tabby\", \"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\", 0.01, 6, \"donation\", \"seans outpost\""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    EnsurePrivateKeysEnabled(pwallet.get());

    LOCK2(cs_main, pwallet->cs_wallet);

    std::string strAccount = LabelFromValue(request.params[0]);
    CTxDestination address = DecodeDestination(request.params[1].get_str());
    if (!IsValidDestination(address))
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid KRISTA address");
    CAmount nAmount = AmountFromValue(request.params[2]);
    int nMinDepth = 1;
    if (request.params.size() > 3)
        nMinDepth = request.params[3].get_int();

    CWalletTx wtx;
    wtx.strFromAccount = strAccount;
    if (request.params.size() > 4 && !request.params[4].isNull() && !request.params[4].get_str().empty())
        wtx.mapValue["comment"] = request.params[4].get_str();
    if (request.params.size() > 5 && !request.params[5].isNull() && !request.params[5].get_str().empty())
        wtx.mapValue["to"] = request.params[5].get_str();

    isminefilter filter = ISMINE_SPENDABLE;
    
    EnsureWalletIsUnlocked(pwallet.get());

    // Check funds
    CAmount nBalance = pwallet->GetLegacyBalance(filter, nMinDepth, &strAccount);
    if (nAmount > nBalance)
        throw JSONRPCError(RPC_WALLET_INSUFFICIENT_FUNDS, "Account has insufficient funds");

    SendMoney(pwallet.get(), address, nAmount, wtx);

    return wtx.GetHash().GetHex();
}


UniValue sendmany(const JSONRPCRequest& request)
{
    std::string help_text;
    if (!IsDeprecatedRPCEnabled("accounts")) {
        help_text = "sendmany \"\" {\"address\":amount,...} ( minconf \"comment\" )\n"
            "\nSend multiple times. Amounts are double-precision floating point numbers.\n"
            "Note that the \"fromaccount\" argument has been removed in v4.2. To use this RPC with a \"fromaccount\" argument, restart\n"
            "kristatechd with -deprecatedrpc=accounts\n" +
            HelpRequiringPassphraseForRequest(request) + "\n"

            "\nArguments:\n"
            "1. \"dummy\"               (string, required) Must be set to \"\" for backwards compatibility.\n"
            "2. \"amounts\"             (string, required) A json object with addresses and amounts\n"
            "    {\n"
            "      \"address\":amount   (numeric) The KRISTA address is the key, the numeric amount in KRISTA is the value\n"
            "      ,...\n"
            "    }\n"
            "3. minconf                 (numeric, optional, default=1) Only use the balance confirmed at least this many times.\n"
            "4. \"comment\"             (string, optional) A comment\n"
            
            "\nResult:\n"
            "\"transactionid\"          (string) The transaction id for the send. Only 1 transaction is created regardless of \n"
            "                                    the number of addresses.\n"

            "\nExamples:\n"
            "\nSend two amounts to two different addresses:\n" +
            HelpExampleCli("sendmany", "\"\" \"{\\\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\\\":0.01,\\\"DAD3Y6ivr8nPQLT1NEPX84DxGCw9jz9Jvg\\\":0.02}\"") +
            "\nSend two amounts to two different addresses setting the confirmation and comment:\n" +
            HelpExampleCli("sendmany", "\"\" \"{\\\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\\\":0.01,\\\"DAD3Y6ivr8nPQLT1NEPX84DxGCw9jz9Jvg\\\":0.02}\" 6 \"testing\"") +
            "\nAs a json rpc call\n" +
            HelpExampleRpc("sendmany", "\"\", \"{\\\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\\\":0.01,\\\"DAD3Y6ivr8nPQLT1NEPX84DxGCw9jz9Jvg\\\":0.02}\", 6, \"testing\"");
    } else {
        help_text = "sendmany \"fromaccount\" {\"address\":amount,...} ( minconf \"comment\" )\n"
            "sendmany \"fromaccount\" {\"address\":amount,...} ( minconf \"comment\" )\n"
            "\nSend multiple times. Amounts are double-precision floating point numbers." +
            HelpRequiringPassphraseForRequest(request) + "\n"

            "\nArguments:\n"
            "1. \"fromaccount\"         (string, required) DEPRECATED. The account to send the funds from. Should be \"\" for the default account\n"
            "2. \"amounts\"             (string, required) A json object with addresses and amounts\n"
            "    {\n"
            "      \"address\":amount   (numeric) The KRISTA address is the key, the numeric amount in KRISTA is the value\n"
            "      ,...\n"
            "    }\n"
            "3. minconf                 (numeric, optional, default=1) Only use the balance confirmed at least this many times.\n"
            "4. \"comment\"             (string, optional) A comment\n"
            
            "\nResult:\n"
            "\"transactionid\"          (string) The transaction id for the send. Only 1 transaction is created regardless of \n"
            "                                    the number of addresses.\n"

            "\nExamples:\n"
            "\nSend two amounts to two different addresses:\n" +
            HelpExampleCli("sendmany", "\"\" \"{\\\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\\\":0.01,\\\"DAD3Y6ivr8nPQLT1NEPX84DxGCw9jz9Jvg\\\":0.02}\"") +
            "\nSend two amounts to two different addresses setting the confirmation and comment:\n" +
            HelpExampleCli("sendmany", "\"\" \"{\\\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\\\":0.01,\\\"DAD3Y6ivr8nPQLT1NEPX84DxGCw9jz9Jvg\\\":0.02}\" 6 \"testing\"") +
            "\nAs a json rpc call\n" +
            HelpExampleRpc("sendmany", "\"\", \"{\\\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\\\":0.01,\\\"DAD3Y6ivr8nPQLT1NEPX84DxGCw9jz9Jvg\\\":0.02}\", 6, \"testing\"");
    }

    if (request.fHelp || request.params.size() < 2 || request.params.size() > 5) throw std::runtime_error(help_text);

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    EnsurePrivateKeysEnabled(pwallet.get());

    LOCK2(cs_main, pwallet->cs_wallet);

    if (!g_connman)
        throw JSONRPCError(RPC_CLIENT_P2P_DISABLED, "Error: Peer-to-peer functionality missing or disabled");

    if (!IsDeprecatedRPCEnabled("accounts") && !request.params[0].get_str().empty()) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Dummy value must be set to \"\"");
    }
    std::string strAccount = LabelFromValue(request.params[0]);
    UniValue sendTo = request.params[1].get_obj();
    int nMinDepth = 1;
    if (request.params.size() > 2)
        nMinDepth = request.params[2].get_int();
    if (nMinDepth < 0)
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Negative minconf");

    CWalletTx wtx;
    wtx.strFromAccount = strAccount;
    if (request.params.size() > 3 && !request.params[3].isNull() && !request.params[3].get_str().empty())
        wtx.mapValue["comment"] = request.params[3].get_str();

    std::set<CTxDestination> setAddress;
    std::vector<CRecipient> vecSend;

    CAmount totalAmount = 0;
    std::vector<std::string> keys = sendTo.getKeys();
    for (const std::string& name_ : keys) {
        CTxDestination dest = DecodeDestination(name_);
        if (!IsValidDestination(dest))
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, std::string("Invalid KRISTA address: ")+name_);

        if (setAddress.count(dest))
            throw JSONRPCError(RPC_INVALID_PARAMETER, std::string("Invalid parameter, duplicated address: ")+name_);
        setAddress.insert(dest);

        CScript scriptPubKey = GetScriptForDestination(dest);
        CAmount nAmount = AmountFromValue(sendTo[name_]);
        totalAmount += nAmount;
        if (!Params().GetConsensus().MoneyRange(totalAmount))
            throw JSONRPCError(RPC_TYPE_ERROR, "Invalid amount");

        vecSend.push_back(CRecipient{scriptPubKey, nAmount, false});
    }

    isminefilter filter = ISMINE_SPENDABLE;
    
    EnsureWalletIsUnlocked(pwallet.get());

    // Check funds
    if (IsDeprecatedRPCEnabled("accounts") && totalAmount > pwallet->GetLegacyBalance(ISMINE_SPENDABLE, nMinDepth, &strAccount)) {
        throw JSONRPCError(RPC_WALLET_INSUFFICIENT_FUNDS, "Account has insufficient funds");
    } else if (!IsDeprecatedRPCEnabled("accounts") && totalAmount > pwallet->GetLegacyBalance(ISMINE_SPENDABLE, nMinDepth, nullptr)) {
        throw JSONRPCError(RPC_WALLET_INSUFFICIENT_FUNDS, "Wallet has insufficient funds");
    }

    // Send
    CReserveKey keyChange(pwallet.get());
    CAmount nFeeRequired = 0;
    std::string strFailReason;
    int nChangePosInOut = -1;
    bool fCreated = pwallet->CreateTransaction(vecSend, wtx, keyChange, nFeeRequired, nChangePosInOut, strFailReason);
    if (!fCreated)
        throw JSONRPCError(RPC_WALLET_INSUFFICIENT_FUNDS, strFailReason);
    const CWallet::CommitResult& res = pwallet->CommitTransaction(wtx, keyChange, g_connman.get());
    if (res.status != CWallet::CommitStatus::OK)
        throw JSONRPCError(RPC_WALLET_ERROR, res.ToString());

    return wtx.GetHash().GetHex();
}

// Defined in rpc/misc.cpp
extern CScript _createmultisig_redeemScript(const UniValue& params, bool fSegWit);

UniValue addmultisigaddress(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 2 || request.params.size() > 4)
        throw std::runtime_error(
            "addmultisigaddress nrequired [\"key\",...] ( \"label\" \"address_type\" )\n"
            "\nAdd a nrequired-to-sign multisignature address to the wallet.\n"
            "Each key is a KRISTA address or hex-encoded public key.\n"
            "If 'label' is specified, assign address to that label.\n"

            "\nArguments:\n"
            "1. nrequired        (numeric, required) The number of required signatures out of the n keys or addresses.\n"
            "2. \"keysobject\"   (string, required) A json array of KRISTA addresses or hex-encoded public keys\n"
            "     [\n"
            "       \"address\"  (string) KRISTA address or hex-encoded public key\n"
            "       ...,\n"
            "     ]\n"
            "3. \"label\"        (string, optional) A label to assign the addresses to.\n"
            "4. \"address_type\" (string, optional, default=\"legacy\") The address type to use. Options are \"legacy\", \"p2sh-segwit\", and \"bech32\".\n"

            "\nResult:\n"
            "\"KRISTAaddress\"  (string) A KRISTA address associated with the keys.\n"

            "\nExamples:\n"
            "\nAdd a multisig address from 2 addresses\n" +
            HelpExampleCli("addmultisigaddress", "2 \"[\\\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\\\",\\\"DAD3Y6ivr8nPQLT1NEPX84DxGCw9jz9Jvg\\\"]\"") +
            "\nAs json rpc call\n" +
            HelpExampleRpc("addmultisigaddress", "2, \"[\\\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\\\",\\\"DAD3Y6ivr8nPQLT1NEPX84DxGCw9jz9Jvg\\\"]\""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    std::string label;
    if (request.params.size() > 2 && !request.params[2].isNull())
        label = LabelFromValue(request.params[2]);

    std::string addressType = "legacy";
    if (request.params.size() > 3 && !request.params[3].isNull()) {
        addressType = request.params[3].get_str();
    }
    if (addressType != "legacy" && addressType != "p2sh-segwit" && addressType != "bech32") {
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Unknown address type '%s'", addressType));
    }

    const bool fSegWit = (addressType != "legacy");
    CScript inner = _createmultisig_redeemScript(request.params, fSegWit);
    CTxDestination dest;
    if (addressType == "legacy") {
        pwallet->AddCScript(inner);
        dest = CScriptID(inner);
    } else if (addressType == "p2sh-segwit") {
        pwallet->AddWitnessScript(inner);
        CScript witprog = GetScriptForDestination(WitnessV0ScriptHash(inner));
        pwallet->AddCScript(witprog);
        dest = CScriptID(witprog);
    } else {
        pwallet->AddWitnessScript(inner);
        dest = WitnessV0ScriptHash(inner);
    }

    pwallet->SetAddressBook(dest, label, AddressBook::AddressBookPurpose::SEND);
    return EncodeDestination(dest);
}


struct tallyitem {
    CAmount nAmount;
    int nConf;
    int nBCConf;
    std::vector<uint256> txids;
    bool fIsWatchonly;
    tallyitem()
    {
        nAmount = 0;
        nConf = std::numeric_limits<int>::max();
        nBCConf = std::numeric_limits<int>::max();
        fIsWatchonly = false;
    }
};

UniValue ListReceived(CWallet* const pwallet, const UniValue& params, bool by_label)
{
    // Minimum confirmations
    int nMinDepth = 1;
    if (params.size() > 0)
        nMinDepth = params[0].get_int();

    // Whether to include empty labels
    bool fIncludeEmpty = false;
    if (params.size() > 1)
        fIncludeEmpty = params[1].get_bool();

    isminefilter filter = ISMINE_SPENDABLE_ALL;
    if (params.size() > 2)
        if (params[2].get_bool())
            filter = filter | ISMINE_WATCH_ONLY;

    bool has_filtered_address = false;
    CTxDestination filtered_address = CNoDestination();
    if (!by_label && params.size() > 3) {
        CTxDestination dest = DecodeDestination(params[3].get_str());
        if (!IsValidDestination(dest)) {
            throw JSONRPCError(RPC_WALLET_ERROR, "address_filter parameter was invalid");
        }
        filtered_address = dest;
        has_filtered_address = true;
    }

    // Tally
    std::map<CTxDestination, tallyitem> mapTally;
    for (std::map<uint256, CWalletTx>::iterator it = pwallet->mapWallet.begin(); it != pwallet->mapWallet.end(); ++it) {
        const CWalletTx& wtx = (*it).second;

        if (wtx.IsCoinBase() || !IsFinalTx(wtx))
            continue;

        int nDepth = wtx.GetDepthInMainChain();
        int nBCDepth = wtx.GetDepthInMainChain(false);
        if (nDepth < nMinDepth)
            continue;

        for (const CTxOut& txout : wtx.vout) {
            CTxDestination address;
            if (!ExtractDestination(txout.scriptPubKey, address))
                continue;

            if (has_filtered_address && !(filtered_address == address)) {
                continue;
            }

            isminefilter mine = IsMine(*pwallet, address);
            if (!(mine & filter))
                continue;

            tallyitem& item = mapTally[address];
            item.nAmount += txout.nValue;
            item.nConf = std::min(item.nConf, nDepth);
            item.nBCConf = std::min(item.nBCConf, nBCDepth);
            item.txids.push_back(wtx.GetHash());
            if (mine & ISMINE_WATCH_ONLY)
                item.fIsWatchonly = true;
        }
    }

    // Reply
    UniValue ret(UniValue::VARR);
    std::map<std::string, tallyitem> label_tally;
    // Create mapAddressBook iterator
    // If we aren't filtering, go from begin() to end()
    auto start = pwallet->mapAddressBook.begin();
    auto end = pwallet->mapAddressBook.end();
    // If we are filtering, find() the applicable entry
    if (has_filtered_address) {
        start = pwallet->mapAddressBook.find(filtered_address);
        if (start != end) {
            end = std::next(start);
        }
    }

    for (auto item_it = start; item_it != end; ++item_it)
    {
        const CTxDestination& address = item_it->first;
        const std::string& label = item_it->second.name;
        auto it = mapTally.find(address);
        if (it == mapTally.end() && !fIncludeEmpty)
            continue;

        CAmount nAmount = 0;
        int nConf = std::numeric_limits<int>::max();
        int nBCConf = std::numeric_limits<int>::max();
        bool fIsWatchonly = false;
        if (it != mapTally.end()) {
            nAmount = (*it).second.nAmount;
            nConf = (*it).second.nConf;
            nBCConf = (*it).second.nBCConf;
            fIsWatchonly = (*it).second.fIsWatchonly;
        }

        if (by_label) {
            tallyitem& _item = label_tally[label];
            _item.nAmount += nAmount;
            _item.nConf = std::min(_item.nConf, nConf);
            _item.nBCConf = std::min(_item.nBCConf, nBCConf);
            _item.fIsWatchonly = fIsWatchonly;
        } else {
            UniValue obj(UniValue::VOBJ);
            if (fIsWatchonly)
                obj.push_back(Pair("involvesWatchonly", true));
            obj.push_back(Pair("address", EncodeDestination(address)));
            obj.push_back(Pair("account", label));
            obj.push_back(Pair("amount", ValueFromAmount(nAmount)));
            obj.push_back(Pair("confirmations", (nConf == std::numeric_limits<int>::max() ? 0 : nConf)));
            obj.push_back(Pair("bcconfirmations", (nBCConf == std::numeric_limits<int>::max() ? 0 : nBCConf)));
            obj.push_back(Pair("label", label));
            UniValue transactions(UniValue::VARR);
            if (it != mapTally.end()) {
                for (const uint256& item : (*it).second.txids) {
                    transactions.push_back(item.GetHex());
                }
            }
            obj.push_back(Pair("txids", transactions));
            ret.push_back(obj);
        }
    }

    if (by_label) {
        for (const auto& entry : label_tally) {
            CAmount nAmount = entry.second.nAmount;
            int nConf = entry.second.nConf;
            int nBCConf = entry.second.nBCConf;
            UniValue obj(UniValue::VOBJ);
            if (entry.second.fIsWatchonly)
                obj.push_back(Pair("involvesWatchonly", true));
            obj.push_back(Pair("account", entry.first));
            obj.push_back(Pair("amount", ValueFromAmount(nAmount)));
            obj.push_back(Pair("confirmations", (nConf == std::numeric_limits<int>::max() ? 0 : nConf)));
            obj.push_back(Pair("bcconfirmations", (nBCConf == std::numeric_limits<int>::max() ? 0 : nBCConf)));
            obj.push_back(Pair("label", entry.first));
            ret.push_back(obj);
        }
    }

    return ret;
}

UniValue listreceivedbyaddress(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 4)
        throw std::runtime_error(
            "listreceivedbyaddress ( minconf includeempty includeWatchonly addressFilter)\n"
            "\nList balances by receiving address.\n"

            "\nArguments:\n"
            "1. minconf       (numeric, optional, default=1) The minimum number of confirmations before payments are included.\n"
            "2. includeempty  (numeric, optional, default=false) Whether to include addresses that haven't received any payments.\n"
            "3. includeWatchonly (bool, optional, default=false) Whether to include watchonly addresses (see 'importaddress').\n"
            "4. addressFilter    (string, optional) If present, only return information on this address.\n"

            "\nResult:\n"
            "[\n"
            "  {\n"
            "    \"involvesWatchonly\" : \"true\",    (bool) Only returned if imported addresses were involved in transaction\n"
            "    \"address\" : \"receivingaddress\",  (string) The receiving address\n"
            "    \"account\" : \"accountname\",       (string) DEPRECATED. Backwards compatible alias for label.\n"
            "    \"amount\" : x.xxx,                  (numeric) The total amount in KRISTA received by the address\n"
            "    \"confirmations\" : n                (numeric) The number of confirmations of the most recent transaction included\n"
            "    \"bcconfirmations\" : n              (numeric) The number of blockchain confirmations of the most recent transaction included\n"
            "    \"label\" : \"label\",               (string) The label of the receiving address. The default label is \"\".\n"
            "  }\n"
            "  ,...\n"
            "]\n"

            "\nExamples:\n" +
            HelpExampleCli("listreceivedbyaddress", "") +
            HelpExampleCli("listreceivedbyaddress", "6 true") +
            HelpExampleRpc("listreceivedbyaddress", "6, true, true") +
            HelpExampleRpc("listreceivedbyaddress", "6, true, true, \"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    return ListReceived(pwallet.get(), request.params, false);
}

UniValue listreceivedbylabel(const JSONRPCRequest& request)
{
    if (!IsDeprecatedRPCEnabled("accounts") && request.strMethod == "listreceivedbyaccount") {
        if (request.fHelp) {
            throw std::runtime_error("listreceivedbyaccount (Deprecated, will be removed in v5.0. To use this command, start kristatechd with -deprecatedrpc=accounts)");
        }
        throw JSONRPCError(RPC_METHOD_DEPRECATED, "listreceivedbyaccount is deprecated and will be removed in v5.0. To use this command, start kristatechd with -deprecatedrpc=accounts.");
    }

    if (request.fHelp || request.params.size() > 3)
        throw std::runtime_error(
            "listreceivedbylabel ( minconf includeempty includeWatchonly)\n"
            "\nList received transactions by label.\n"

            "\nArguments:\n"
            "1. minconf      (numeric, optional, default=1) The minimum number of confirmations before payments are included.\n"
            "2. includeempty (boolean, optional, default=false) Whether to include labels that haven't received any payments.\n"
            "3. includeWatchonly (bool, optional, default=false) Whether to include watchonly addresses (see 'importaddress').\n"

            "\nResult:\n"
            "[\n"
            "  {\n"
            "    \"involvesWatchonly\" : \"true\",    (bool) Only returned if imported addresses were involved in transaction\n"
            "    \"account\" : \"accountname\",  (string) DEPRECATED. Backwards compatible alias for label.\n"
            "    \"amount\" : x.xxx,             (numeric) The total amount received by addresses with this label\n"
            "    \"confirmations\" : n           (numeric) The number of confirmations of the most recent transaction included\n"
            "    \"bcconfirmations\" : n         (numeric) The number of blockchain confirmations of the most recent transaction included\n"
            "    \"label\" : \"label\"           (string) The label of the receiving address. The default label is \"\".\n"
            "  }\n"
            "  ,...\n"
            "]\n"

            "\nExamples:\n" +
            HelpExampleCli("listreceivedbylabel", "") + HelpExampleCli("listreceivedbylabel", "6 true") + HelpExampleRpc("listreceivedbylabel", "6, true, true"));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    return ListReceived(pwallet.get(), request.params, true);
}

static void MaybePushAddress(UniValue & entry, const CTxDestination &dest)
{
    if (IsValidDestination(dest))
        entry.push_back(Pair("address", EncodeDestination(dest)));
}

void ListTransactions(CWallet* pwallet, const CWalletTx& wtx, const std::string& strAccount, int nMinDepth, bool fLong, UniValue& ret, const isminefilter& filter)
{
    CAmount nFee;
    std::string strSentAccount;
    std::list<COutputEntry> listReceived;
    std::list<COutputEntry> listSent;

    wtx.GetAmounts(listReceived, listSent, nFee, strSentAccount, filter);

    bool fAllAccounts = (strAccount == std::string("*"));
    bool involvesWatchonly = wtx.IsFromMe(ISMINE_WATCH_ONLY);

    // Sent
    if ((!listSent.empty() || nFee != 0) && (fAllAccounts || strAccount == strSentAccount)) {
        auto appendSendEntry = [&](const COutputEntry* s) {
            UniValue entry(UniValue::VOBJ);
            if (involvesWatchonly || (s && (::IsMine(*pwallet, s->destination) & ISMINE_WATCH_ONLY)))
                entry.push_back(Pair("involvesWatchonly", true));
            if (IsDeprecatedRPCEnabled("accounts")) entry.push_back(Pair("account", strSentAccount));
            if (s) MaybePushAddress(entry, s->destination);
            entry.push_back(Pair("category", "send"));
            entry.push_back(Pair("amount", ValueFromAmount(s ? -s->amount : 0)));
            if (s && pwallet->mapAddressBook.count(s->destination)) {
                entry.push_back(Pair("label", pwallet->mapAddressBook[s->destination].name));
            }
            if (s) entry.push_back(Pair("vout", s->vout));
            entry.push_back(Pair("fee", ValueFromAmount(-nFee)));
            if (fLong)
                WalletTxToJSON(wtx, entry);
            ret.push_back(entry);
        };

        if (listSent.empty()) {
            appendSendEntry(nullptr);
        } else {
            for (const COutputEntry& s : listSent) {
                appendSendEntry(&s);
            }
        }
    }

    // Received
    int depth = wtx.GetDepthInMainChain();
    if (listReceived.size() > 0 && depth >= nMinDepth) {
        for (const COutputEntry& r : listReceived) {
            std::string account;
            if (pwallet->mapAddressBook.count(r.destination))
                account = pwallet->mapAddressBook[r.destination].name;
            if (fAllAccounts || (account == strAccount)) {
                UniValue entry(UniValue::VOBJ);
                if (involvesWatchonly || (::IsMine(*pwallet, r.destination) & ISMINE_WATCH_ONLY))
                    entry.push_back(Pair("involvesWatchonly", true));
                if (IsDeprecatedRPCEnabled("accounts")) entry.push_back(Pair("account", account));
                MaybePushAddress(entry, r.destination);
                if (wtx.IsCoinBase()) {
                    if (depth < 1)
                        entry.push_back(Pair("category", "orphan"));
                    else if (wtx.GetBlocksToMaturity() > 0)
                        entry.push_back(Pair("category", "immature"));
                    else
                        entry.push_back(Pair("category", "generate"));
                } else {
                    entry.push_back(Pair("category", "receive"));
                }
                entry.push_back(Pair("amount", ValueFromAmount(r.amount)));
                if (pwallet->mapAddressBook.count(r.destination)) {
                    entry.push_back(Pair("label", account));
                }
                entry.push_back(Pair("vout", r.vout));
                if (fLong)
                    WalletTxToJSON(wtx, entry);
                ret.push_back(entry);
            }
        }
    }
}

void AcentryToJSON(const CAccountingEntry& acentry, const std::string& strAccount, UniValue& ret)
{
    bool fAllAccounts = (strAccount == std::string("*"));

    if (fAllAccounts || acentry.strAccount == strAccount) {
        UniValue entry(UniValue::VOBJ);
        entry.push_back(Pair("account", acentry.strAccount));
        entry.push_back(Pair("category", "move"));
        entry.push_back(Pair("time", acentry.nTime));
        entry.push_back(Pair("amount", ValueFromAmount(acentry.nCreditDebit)));
        if (IsDeprecatedRPCEnabled("accounts")) entry.push_back(Pair("otheraccount", acentry.strOtherAccount));
        entry.push_back(Pair("comment", acentry.strComment));
        ret.push_back(entry);
    }
}

UniValue listtransactions(const JSONRPCRequest& request)
{
    std::string help_text {};
    if (!IsDeprecatedRPCEnabled("accounts")) {
        help_text = "listtransactions ( \"dummy\" count from includeWatchonly )\n"
            "\nReturns up to 'count' most recent transactions skipping the first 'from' transactions for account 'account'.\n"

            "\nArguments:\n"
            "1. \"dummy\"    (string, optional) DEPRECATED. The account name. Should be \"*\".\n"
            "2. count          (numeric, optional, default=10) The number of transactions to return\n"
            "3. from           (numeric, optional, default=0) The number of transactions to skip\n"
            "4. includeWatchonly (bool, optional, default=false) Include transactions to watchonly addresses (see 'importaddress')\n"
            
            "\nResult:\n"
            "[\n"
            "  {\n"
            "    \"address\":\"KRISTAaddress\",    (string) The KRISTA address of the transaction. Not present for \n"
            "                                                move transactions (category = move).\n"
            "    \"category\":\"send|receive|move\", (string) The transaction category. 'move' is a local (off blockchain)\n"
            "                                                transaction between accounts, and not associated with an address,\n"
            "                                                transaction id or block. 'send' and 'receive' transactions are \n"
            "                                                associated with an address, transaction id and block details\n"
            "    \"amount\": x.xxx,          (numeric) The amount in KRISTA. This is negative for the 'send' category, and for the\n"
            "                                         'move' category for moves outbound. It is positive for the 'receive' category,\n"
            "                                         and for the 'move' category for inbound funds.\n"
            "    \"vout\" : n,               (numeric) the vout value\n"
            "    \"fee\": x.xxx,             (numeric) The amount of the fee in KRISTA. This is negative and only available for the \n"
            "                                         'send' category of transactions.\n"
            "    \"confirmations\": n,       (numeric) The number of confirmations for the transaction. Available for 'send' and \n"
            "                                         'receive' category of transactions.\n"
            "    \"bcconfirmations\": n,     (numeric) The number of blockchain confirmations for the transaction. Available for 'send'\n"
            "                                         'receive' category of transactions. Negative confirmations indicate the\n"
            "                                         transation conflicts with the block chain\n"
            "    \"trusted\": xxx            (bool) Whether we consider the outputs of this unconfirmed transaction safe to spend.\n"
            "                                          and 'receive' category of transactions.\n"
            "    \"blockhash\": \"hashvalue\", (string) The block hash containing the transaction. Available for 'send' and 'receive'\n"
            "                                          category of transactions.\n"
            "    \"blockindex\": n,          (numeric) The block index containing the transaction. Available for 'send' and 'receive'\n"
            "                                          category of transactions.\n"
            "    \"txid\": \"transactionid\", (string) The transaction id. Available for 'send' and 'receive' category of transactions.\n"
            "    \"time\": xxx,              (numeric) The transaction time in seconds since epoch (midnight Jan 1 1970 GMT).\n"
            "    \"timereceived\": xxx,      (numeric) The time received in seconds since epoch (midnight Jan 1 1970 GMT). Available \n"
            "                                          for 'send' and 'receive' category of transactions.\n"
            "    \"comment\": \"...\",       (string) If a comment is associated with the transaction.\n"
            "  }\n"
            "]\n"

            "\nExamples:\n"
            "\nList the most recent 10 transactions in the systems\n" +
            HelpExampleCli("listtransactions", "") +
            "\nList transactions 100 to 120\n" +
            HelpExampleCli("listtransactions", "\"*\" 20 100") +
            "\nAs a json rpc call\n" +
            HelpExampleRpc("listtransactions", "\"*\", 20, 100");
    } else {
        help_text = "listtransactions ( \"account\" count from includeWatchonly )\n"
            "\nReturns up to 'count' most recent transactions skipping the first 'from' transactions for account 'account'.\n"

            "\nArguments:\n"
            "1. \"account\"    (string, optional) DEPRECATED. The account name. Should be \"*\".\n"
            "2. count          (numeric, optional, default=10) The number of transactions to return\n"
            "3. from           (numeric, optional, default=0) The number of transactions to skip\n"
            "4. includeWatchonly (bool, optional, default=false) Include transactions to watchonly addresses (see 'importaddress')\n"
            
            "\nResult:\n"
            "[\n"
            "  {\n"
            "    \"account\":\"accountname\",       (string) DEPRECATED. The account name associated with the transaction. \n"
            "                                                It will be \"\" for the default account.\n"
            "    \"address\":\"KRISTAaddress\",    (string) The KRISTA address of the transaction. Not present for \n"
            "                                                move transactions (category = move).\n"
            "    \"category\":\"send|receive|move\", (string) The transaction category. 'move' is a local (off blockchain)\n"
            "                                                transaction between accounts, and not associated with an address,\n"
            "                                                transaction id or block. 'send' and 'receive' transactions are \n"
            "                                                associated with an address, transaction id and block details\n"
            "    \"amount\": x.xxx,          (numeric) The amount in KRISTA. This is negative for the 'send' category, and for the\n"
            "                                         'move' category for moves outbound. It is positive for the 'receive' category,\n"
            "                                         and for the 'move' category for inbound funds.\n"
            "    \"vout\" : n,               (numeric) the vout value\n"
            "    \"fee\": x.xxx,             (numeric) The amount of the fee in KRISTA. This is negative and only available for the \n"
            "                                         'send' category of transactions.\n"
            "    \"confirmations\": n,       (numeric) The number of confirmations for the transaction. Available for 'send' and \n"
            "                                         'receive' category of transactions.\n"
            "    \"bcconfirmations\": n,     (numeric) The number of blockchain confirmations for the transaction. Available for 'send'\n"
            "                                         'receive' category of transactions. Negative confirmations indicate the\n"
            "                                         transation conflicts with the block chain\n"
            "    \"trusted\": xxx            (bool) Whether we consider the outputs of this unconfirmed transaction safe to spend.\n"
            "                                          and 'receive' category of transactions.\n"
            "    \"blockhash\": \"hashvalue\", (string) The block hash containing the transaction. Available for 'send' and 'receive'\n"
            "                                          category of transactions.\n"
            "    \"blockindex\": n,          (numeric) The block index containing the transaction. Available for 'send' and 'receive'\n"
            "                                          category of transactions.\n"
            "    \"txid\": \"transactionid\", (string) The transaction id. Available for 'send' and 'receive' category of transactions.\n"
            "    \"time\": xxx,              (numeric) The transaction time in seconds since epoch (midnight Jan 1 1970 GMT).\n"
            "    \"timereceived\": xxx,      (numeric) The time received in seconds since epoch (midnight Jan 1 1970 GMT). Available \n"
            "                                          for 'send' and 'receive' category of transactions.\n"
            "    \"comment\": \"...\",       (string) If a comment is associated with the transaction.\n"
            "    \"otheraccount\": \"accountname\",  (string) For the 'move' category of transactions, the account the funds came \n"
            "                                          from (for receiving funds, positive amounts), or went to (for sending funds,\n"
            "                                          negative amounts).\n"
            "  }\n"
            "]\n"

            "\nExamples:\n"
            "\nList the most recent 10 transactions in the systems\n" +
            HelpExampleCli("listtransactions", "") +
            "\nList transactions 100 to 120\n" +
            HelpExampleCli("listtransactions", "\"*\" 20 100") +
            "\nAs a json rpc call\n" +
            HelpExampleRpc("listtransactions", "\"*\", 20, 100");
    }

    if (request.fHelp || request.params.size() > 6) throw std::runtime_error(help_text);

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    std::string strAccount = "*";
    if (!request.params[0].isNull()) {
        strAccount = request.params[0].get_str();
        if (!IsDeprecatedRPCEnabled("accounts") && strAccount != "*") {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Dummy value must be set to \"*\"");
        }
    }
    int nCount = 10;
    if (request.params.size() > 1)
        nCount = request.params[1].get_int();
    int nFrom = 0;
    if (request.params.size() > 2)
        nFrom = request.params[2].get_int();
    isminefilter filter = ISMINE_SPENDABLE;
    if ( request.params.size() > 3 && request.params[3].get_bool() )
            filter = filter | ISMINE_WATCH_ONLY;
    
    if (nCount < 0)
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Negative count");
    if (nFrom < 0)
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Negative from");

    UniValue ret(UniValue::VARR);

    const CWallet::TxItems & txOrdered = pwallet->wtxOrdered;

    // iterate backwards until we have nCount items to return:
    for (CWallet::TxItems::const_reverse_iterator it = txOrdered.rbegin(); it != txOrdered.rend(); ++it) {
        CWalletTx* const pwtx = (*it).second.first;
        if (pwtx != 0)
            ListTransactions(pwallet.get(), *pwtx, strAccount, 0, true, ret, filter);
        if (IsDeprecatedRPCEnabled("accounts")) {
            CAccountingEntry *const pacentry = (*it).second.second;
            if (pacentry != nullptr) AcentryToJSON(*pacentry, strAccount, ret);
        }

        const uint64_t nNeed = static_cast<uint64_t>(nCount) + static_cast<uint64_t>(nFrom);
        if (ret.size() >= nNeed) break;
    }
    // ret is newest to oldest

    const size_t from = std::min(static_cast<size_t>(nFrom), ret.size());
    const size_t count = std::min(static_cast<size_t>(nCount), ret.size() - from);

    std::vector<UniValue> arrTmp = ret.getValues();

    std::vector<UniValue>::iterator first = arrTmp.begin();
    std::advance(first, from);
    std::vector<UniValue>::iterator last = arrTmp.begin();
    std::advance(last, from + count);

    if (last != arrTmp.end()) arrTmp.erase(last, arrTmp.end());
    if (first != arrTmp.begin()) arrTmp.erase(arrTmp.begin(), first);

    std::reverse(arrTmp.begin(), arrTmp.end()); // Return oldest to newest

    ret.clear();
    ret.setArray();
    ret.push_backV(arrTmp);

    return ret;
}

UniValue listaccounts(const JSONRPCRequest& request)
{
    if (!IsDeprecatedRPCEnabled("accounts")) {
        if (request.fHelp) {
            throw std::runtime_error("listaccounts (Deprecated, will be removed in v5.0. To use this command, start kristatechd with -deprecatedrpc=accounts)");
        }
        throw JSONRPCError(RPC_METHOD_DEPRECATED, "listaccounts is deprecated and will be removed in v5.0. To use this command, start kristatechd with -deprecatedrpc=accounts.");
    }

    if (request.fHelp || request.params.size() > 2)
        throw std::runtime_error(
            "listaccounts ( minconf includeWatchonly)\n"
            "\nDEPRECATED. Returns Object that has account names as keys, account balances as values.\n"

            "\nArguments:\n"
            "1. minconf          (numeric, optional, default=1) Only include transactions with at least this many confirmations\n"
            "2. includeWatchonly (bool, optional, default=false) Include balances in watchonly addresses (see 'importaddress')\n"

            "\nResult:\n"
            "{                      (json object where keys are account names, and values are numeric balances\n"
            "  \"account\": x.xxx,  (numeric) The property name is the account name, and the value is the total balance for the account.\n"
            "  ...\n"
            "}\n"

            "\nExamples:\n"
            "\nList account balances where there at least 1 confirmation\n" +
            HelpExampleCli("listaccounts", "") +
            "\nList account balances including zero confirmation transactions\n" +
            HelpExampleCli("listaccounts", "0") +
            "\nList account balances for 6 or more confirmations\n" +
            HelpExampleCli("listaccounts", "6") +
            "\nAs json rpc call\n" +
            HelpExampleRpc("listaccounts", "6"));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    int nMinDepth = 1;
    if (request.params.size() > 0)
        nMinDepth = request.params[0].get_int();
    isminefilter includeWatchonly = ISMINE_SPENDABLE;
    if (request.params.size() > 1)
        if (request.params[1].get_bool())
            includeWatchonly = includeWatchonly | ISMINE_WATCH_ONLY;

    std::map<std::string, CAmount> mapAccountBalances;
    for (const PAIRTYPE(CTxDestination, AddressBook::CAddressBookData) & entry : pwallet->mapAddressBook) {
        if (IsMine(*pwallet, entry.first) & includeWatchonly) // This address belongs to me
            mapAccountBalances[entry.second.name] = 0;
    }

    for (std::map<uint256, CWalletTx>::iterator it = pwallet->mapWallet.begin(); it != pwallet->mapWallet.end(); ++it) {
        const CWalletTx& wtx = (*it).second;
        CAmount nFee;
        std::string strSentAccount;
        std::list<COutputEntry> listReceived;
        std::list<COutputEntry> listSent;
        bool fConflicted;
        int nDepth = wtx.GetDepthAndMempool(fConflicted);
        if (wtx.GetBlocksToMaturity() > 0 || nDepth < 0 || fConflicted)
            continue;
        wtx.GetAmounts(listReceived, listSent, nFee, strSentAccount, includeWatchonly);
        mapAccountBalances[strSentAccount] -= nFee;
        for (const COutputEntry& s : listSent)
            mapAccountBalances[strSentAccount] -= s.amount;
        if (nDepth >= nMinDepth) {
            for (const COutputEntry& r : listReceived)
                if (pwallet->mapAddressBook.count(r.destination))
                    mapAccountBalances[pwallet->mapAddressBook[r.destination].name] += r.amount;
                else
                    mapAccountBalances[""] += r.amount;
        }
    }

    const std::list<CAccountingEntry> & acentries = pwallet->laccentries;
    for (const CAccountingEntry& entry : acentries)
        mapAccountBalances[entry.strAccount] += entry.nCreditDebit;

    UniValue ret(UniValue::VOBJ);
    for (const PAIRTYPE(std::string, CAmount) & accountBalance : mapAccountBalances) {
        ret.push_back(Pair(accountBalance.first, ValueFromAmount(accountBalance.second)));
    }
    return ret;
}

UniValue listsinceblock(const JSONRPCRequest& request)
{
    if (request.fHelp)
        throw std::runtime_error(
            "listsinceblock ( \"blockhash\" target-confirmations includeWatchonly)\n"
            "\nGet all transactions in blocks since block [blockhash], or all transactions if omitted\n"

            "\nArguments:\n"
            "1. \"blockhash\"   (string, optional) The block hash to list transactions since\n"
            "2. target-confirmations:    (numeric, optional) The confirmations required, must be 1 or more\n"
            "3. includeWatchonly:        (bool, optional, default=false) Include transactions to watchonly addresses (see 'importaddress')"

            "\nResult:\n"
            "{\n"
            "  \"transactions\": [\n"
            "    \"account\":\"accountname\",       (string) DEPRECATED. This field will be removed in v5.0. To see this deprecated field, start kristatechd with -deprecatedrpc=accounts. The account name associated with the transaction. Will be \"\" for the default account.\n"
            "    \"address\":\"KRISTAaddress\",    (string) The KRISTA address of the transaction. Not present for move transactions (category = move).\n"
            "    \"category\":\"send|receive\",     (string) The transaction category. 'send' has negative amounts, 'receive' has positive amounts.\n"
            "    \"amount\": x.xxx,          (numeric) The amount in KRISTA. This is negative for the 'send' category, and for the 'move' category for moves \n"
            "                                          outbound. It is positive for the 'receive' category, and for the 'move' category for inbound funds.\n"
            "    \"vout\" : n,               (numeric) the vout value\n"
            "    \"fee\": x.xxx,             (numeric) The amount of the fee in KRISTA. This is negative and only available for the 'send' category of transactions.\n"
            "    \"confirmations\": n,       (numeric) The number of confirmations for the transaction. Available for 'send' and 'receive' category of transactions.\n"
            "    \"bcconfirmations\" : n,    (numeric) The number of blockchain confirmations for the transaction. Available for 'send' and 'receive' category of transactions.\n"
            "    \"blockhash\": \"hashvalue\",     (string) The block hash containing the transaction. Available for 'send' and 'receive' category of transactions.\n"
            "    \"blockindex\": n,          (numeric) The block index containing the transaction. Available for 'send' and 'receive' category of transactions.\n"
            "    \"blocktime\": xxx,         (numeric) The block time in seconds since epoch (1 Jan 1970 GMT).\n"
            "    \"txid\": \"transactionid\",  (string) The transaction id. Available for 'send' and 'receive' category of transactions.\n"
            "    \"time\": xxx,              (numeric) The transaction time in seconds since epoch (Jan 1 1970 GMT).\n"
            "    \"timereceived\": xxx,      (numeric) The time received in seconds since epoch (Jan 1 1970 GMT). Available for 'send' and 'receive' category of transactions.\n"
            "    \"comment\": \"...\",       (string) If a comment is associated with the transaction.\n"
            "    \"to\": \"...\",            (string) If a comment to is associated with the transaction.\n"
            "  ],\n"
            "  \"lastblock\": \"lastblockhash\"     (string) The hash of the last block\n"
            "}\n"

            "\nExamples:\n" +
            HelpExampleCli("listsinceblock", "") +
            HelpExampleCli("listsinceblock", "\"000000000000000bacf66f7497b7dc45ef753ee9a7d38571037cdb1a57f663ad\" 6") +
            HelpExampleRpc("listsinceblock", "\"000000000000000bacf66f7497b7dc45ef753ee9a7d38571037cdb1a57f663ad\", 6"));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    CBlockIndex* pindex = NULL;
    int target_confirms = 1;
    isminefilter filter = ISMINE_SPENDABLE_ALL;

    if (request.params.size() > 0) {
        uint256 blockId;

        blockId.SetHex(request.params[0].get_str());
        BlockMap::iterator it = mapBlockIndex.find(blockId);
        if (it != mapBlockIndex.end())
            pindex = it->second;
    }

    if (request.params.size() > 1) {
        target_confirms = request.params[1].get_int();

        if (target_confirms < 1)
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid parameter");
    }

    if (request.params.size() > 2)
        if (request.params[2].get_bool())
            filter = filter | ISMINE_WATCH_ONLY;

    int depth = pindex ? (1 + chainActive.Height() - pindex->nHeight) : -1;

    UniValue transactions(UniValue::VARR);

    for (std::map<uint256, CWalletTx>::iterator it = pwallet->mapWallet.begin(); it != pwallet->mapWallet.end(); it++) {
        CWalletTx tx = (*it).second;

        if (depth == -1 || tx.GetDepthInMainChain(false) < depth)
            ListTransactions(pwallet.get(), tx, "*", 0, true, transactions, filter);
    }

    CBlockIndex* pblockLast = chainActive[chainActive.Height() + 1 - target_confirms];
    uint256 lastblock = pblockLast ? pblockLast->GetBlockHash() : UINT256_ZERO;

    UniValue ret(UniValue::VOBJ);
    ret.push_back(Pair("transactions", transactions));
    ret.push_back(Pair("lastblock", lastblock.GetHex()));

    return ret;
}

UniValue gettransaction(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "gettransaction \"txid\" ( includeWatchonly )\n"
            "\nGet detailed information about in-wallet transaction <txid>\n"

            "\nArguments:\n"
            "1. \"txid\"    (string, required) The transaction id\n"
            "2. \"includeWatchonly\"    (bool, optional, default=false) Whether to include watchonly addresses in balance calculation and details[]\n"

            "\nResult:\n"
            "{\n"
            "  \"amount\" : x.xxx,        (numeric) The transaction amount in KRISTA\n"
            "  \"confirmations\" : n,     (numeric) The number of confirmations\n"
            "  \"bcconfirmations\" : n,   (numeric) The number of blockchain confirmations\n"
            "  \"blockhash\" : \"hash\",  (string) The block hash\n"
            "  \"blockindex\" : xx,       (numeric) The block index\n"
            "  \"blocktime\" : ttt,       (numeric) The time in seconds since epoch (1 Jan 1970 GMT)\n"
            "  \"txid\" : \"transactionid\",   (string) The transaction id.\n"
            "  \"time\" : ttt,            (numeric) The transaction time in seconds since epoch (1 Jan 1970 GMT)\n"
            "  \"timereceived\" : ttt,    (numeric) The time received in seconds since epoch (1 Jan 1970 GMT)\n"
            "  \"details\" : [\n"
            "    {\n"
            "      \"account\" : \"accountname\",  (string) DEPRECATED.This field will be removed in v5.0. To see this deprecated field, start kristatechd with -deprecatedrpc=accounts. The account name involved in the transaction, can be \"\" for the default account.\n"
            "      \"address\" : \"KRISTAaddress\",   (string) The KRISTA address involved in the transaction\n"
            "      \"category\" : \"send|receive\",    (string) The category, either 'send' or 'receive'\n"
            "      \"amount\" : x.xxx                  (numeric) The amount in KRISTA\n"
            "      \"vout\" : n,                       (numeric) the vout value\n"
            "    }\n"
            "    ,...\n"
            "  ],\n"
            "  \"hex\" : \"data\"         (string) Raw data for transaction\n"
            "}\n"

            "\nExamples:\n" +
            HelpExampleCli("gettransaction", "\"1075db55d416d3ca199f55b6084e2115b9345e16c5cf302fc80e9d5fbf5d48d\"") +
            HelpExampleCli("gettransaction", "\"1075db55d416d3ca199f55b6084e2115b9345e16c5cf302fc80e9d5fbf5d48d\" true") +
            HelpExampleRpc("gettransaction", "\"1075db55d416d3ca199f55b6084e2115b9345e16c5cf302fc80e9d5fbf5d48d\""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    uint256 hash;
    hash.SetHex(request.params[0].get_str());

    isminefilter filter = ISMINE_SPENDABLE_ALL;
    if (request.params.size() > 1)
        if (request.params[1].get_bool())
            filter = filter | ISMINE_WATCH_ONLY;

    UniValue entry(UniValue::VOBJ);
    if (!pwallet->mapWallet.count(hash))
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid or non-wallet transaction id");
    const CWalletTx& wtx = pwallet->mapWallet[hash];

    CAmount nCredit = wtx.GetCredit(filter);
    CAmount nDebit = wtx.GetDebit(filter);
    CAmount nNet = nCredit - nDebit;
    CAmount nFee = (wtx.IsFromMe(filter) ? wtx.GetValueOut() - nDebit : 0);

    entry.push_back(Pair("amount", ValueFromAmount(nNet - nFee)));
    if (wtx.IsFromMe(filter))
        entry.push_back(Pair("fee", ValueFromAmount(nFee)));

    WalletTxToJSON(wtx, entry);

    UniValue details(UniValue::VARR);
    ListTransactions(pwallet.get(), wtx, "*", 0, false, details, filter);
    entry.push_back(Pair("details", details));

    std::string strHex = EncodeHexTx(static_cast<CTransaction>(wtx));
    entry.push_back(Pair("hex", strHex));

    return entry;
}

UniValue abandontransaction(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "abandontransaction \"txid\"\n"
            "\nMark in-wallet transaction <txid> as abandoned\n"
            "This will mark this transaction and all its in-wallet descendants as abandoned which will allow\n"
            "for their inputs to be respent.  It can be used to replace \"stuck\" or evicted transactions.\n"
            "It only works on transactions which are not included in a block and are not currently in the mempool.\n"
            "It has no effect on transactions which are already conflicted or abandoned.\n"
            "\nArguments:\n"
            "1. \"txid\"    (string, required) The transaction id\n"
            "\nResult:\n"
            "\nExamples:\n"
            + HelpExampleCli("abandontransaction", "\"1075db55d416d3ca199f55b6084e2115b9345e16c5cf302fc80e9d5fbf5d48d\"")
            + HelpExampleRpc("abandontransaction", "\"1075db55d416d3ca199f55b6084e2115b9345e16c5cf302fc80e9d5fbf5d48d\"")
        );

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);
    EnsureWalletIsUnlocked(pwallet.get());

    uint256 hash;
    hash.SetHex(request.params[0].get_str());

    if (!pwallet->mapWallet.count(hash))
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid or non-wallet transaction id");
    if (!pwallet->AbandonTransaction(hash))
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Transaction not eligible for abandonment");

    return NullUniValue;
}


UniValue backupwallet(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "backupwallet \"destination\"\n"
            "\nSafely copies wallet file to destination, which can be a directory or a path with filename.\n"

            "\nArguments:\n"
            "1. \"destination\"   (string) The destination directory or file\n"

            "\nExamples:\n" +
            HelpExampleCli("backupwallet", "\"backup.dat\"") + HelpExampleRpc("backupwallet", "\"backup.dat\""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);

    std::string strDest = request.params[0].get_str();
    if (!BackupWallet(*pwallet, strDest))
        throw JSONRPCError(RPC_WALLET_ERROR, "Error: Wallet backup failed!");

    return NullUniValue;
}


UniValue keypoolrefill(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 1)
        throw std::runtime_error(
            "keypoolrefill ( newsize )\n"
            "\nFills the keypool." +
            HelpRequiringPassphraseForRequest(request) + "\n"

            "\nArguments\n"
            "1. newsize     (numeric, optional, default=100) The new keypool size\n"

            "\nExamples:\n" +
            HelpExampleCli("keypoolrefill", "") + HelpExampleRpc("keypoolrefill", ""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    EnsurePrivateKeysEnabled(pwallet.get());

    LOCK2(cs_main, pwallet->cs_wallet);

    // 0 is interpreted by TopUpKeyPool() as the default keypool size given by -keypool
    unsigned int kpSize = 0;
    if (request.params.size() > 0) {
        if (request.params[0].get_int() < 0)
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid parameter, expected valid size.");
        kpSize = (unsigned int)request.params[0].get_int();
    }

    EnsureWalletIsUnlocked(pwallet.get());
    pwallet->TopUpKeyPool(kpSize);

    if (pwallet->GetKeyPoolSize() < kpSize)
        throw JSONRPCError(RPC_WALLET_ERROR, "Error refreshing keypool.");

    return NullUniValue;
}


static void LockWallet(CWallet* pWallet)
{
    if (!pWallet) return;
    LOCK2(pWallet->cs_wallet, cs_nWalletUnlockTime);
    pWallet->m_nWalletUnlockTime = 0;
    if (pWallet == pwalletMain) {
        nWalletUnlockTime = 0;
    }
    pWallet->fWalletUnlockStaking = false;
    pWallet->Lock();
}

static void LockWalletByName(const std::string& walletName)
{
    std::shared_ptr<CWallet> pwallet = g_wallet_manager.GetWallet(walletName);
    if (pwallet) {
        LockWallet(pwallet.get());
    } else if (pwalletMain && g_wallet_manager.GetWalletCount() == 0 && pwalletMain->GetName() == walletName) {
        LockWallet(pwalletMain);
    }
}

UniValue walletpassphrase(const JSONRPCRequest& request)
{
    std::shared_ptr<CWallet> pwallet;
    try {
        pwallet = GetWalletForJSONRPCRequest(request);
    } catch (const UniValue&) {
        if (!request.fHelp) throw;
    }

    if ((!pwallet || pwallet->IsCrypted()) && (request.fHelp || request.params.size() < 2 || request.params.size() > 3))
        throw std::runtime_error(
            "walletpassphrase \"passphrase\" timeout ( stakingonly )\n"
            "\nStores the wallet decryption key in memory for 'timeout' seconds.\n"
            "This is needed prior to performing transactions related to private keys such as sending KRISTAs\n"

            "\nArguments:\n"
            "1. \"passphrase\"     (string, required) The wallet passphrase\n"
            "2. timeout            (numeric, required) The time to keep the decryption key in seconds.\n"
            "3. stakingonly        (boolean, optional, default=false) If is true sending functions are disabled."

            "\nNote:\n"
            "Issuing the walletpassphrase command while the wallet is already unlocked will set a new unlock\n"
            "time that overrides the old one. A timeout of \"0\" unlocks until the wallet is closed.\n"

            "\nExamples:\n"
            "\nUnlock the wallet for 60 seconds\n" +
            HelpExampleCli("walletpassphrase", "\"my pass phrase\" 60") +
            "\nUnlock the wallet for 60 seconds but allow staking only\n" +
            HelpExampleCli("walletpassphrase", "\"my pass phrase\" 60 true") +
            "\nLock the wallet again (before 60 seconds)\n" +
            HelpExampleCli("walletlock", "") +
            "\nAs json rpc call\n" +
            HelpExampleRpc("walletpassphrase", "\"my pass phrase\", 60"));

    LOCK2(cs_main, pwallet->cs_wallet);

    if (request.fHelp)
        return true;
    EnsurePrivateKeysEnabled(pwallet.get());
    if (!pwallet->IsCrypted())
        throw JSONRPCError(RPC_WALLET_WRONG_ENC_STATE, "Error: running with an unencrypted wallet, but walletpassphrase was called.");

    // Note that the walletpassphrase is stored in params[0] which is not mlock()ed
    SecureString strWalletPass;
    strWalletPass.reserve(100);
    // TODO: get rid of this .c_str() by implementing SecureString::operator=(std::string)
    // Alternately, find a way to make request.params[0] mlock()'d to begin with.
    const std::string& rawWalletPass = request.params[0].get_str();
    strWalletPass.assign(rawWalletPass.data(), rawWalletPass.size());

    bool stakingOnly = false;
    if (request.params.size() == 3)
        stakingOnly = request.params[2].get_bool();

    if (!pwallet->IsLocked() && pwallet->fWalletUnlockStaking && stakingOnly)
        throw JSONRPCError(RPC_WALLET_ALREADY_UNLOCKED, "Error: Wallet is already unlocked.");

    // Get the timeout
    int64_t nSleepTime = request.params[1].get_int64();
    // Timeout cannot be negative, otherwise it will relock immediately
    if (nSleepTime < 0) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Timeout cannot be negative.");
    }
    // Clamp timeout
    constexpr int64_t MAX_SLEEP_TIME = 100000000; // larger values trigger a macos/libevent bug?
    if (nSleepTime > MAX_SLEEP_TIME) {
        nSleepTime = MAX_SLEEP_TIME;
    }

    if (!pwallet->Unlock(strWalletPass, stakingOnly))
        throw JSONRPCError(RPC_WALLET_PASSPHRASE_INCORRECT, "Error: The wallet passphrase entered was incorrect.");

    pwallet->TopUpKeyPool();

    const std::string lockKey = "lockwallet:" + pwallet->GetName();
    {
        LOCK(cs_nWalletUnlockTime);
        if (nSleepTime > 0) {
            const int64_t unlockUntil = GetTime() + nSleepTime;
            pwallet->m_nWalletUnlockTime = unlockUntil;
            if (pwallet.get() == pwalletMain) {
                nWalletUnlockTime = unlockUntil;
            }
            RPCRunLater(lockKey, boost::bind(LockWalletByName, pwallet->GetName()), nSleepTime);
        } else {
            pwallet->m_nWalletUnlockTime = 0;
            if (pwallet.get() == pwalletMain) {
                nWalletUnlockTime = 0;
            }
            RPCCancelLater(lockKey);
        }
    }

    return NullUniValue;
}


UniValue walletpassphrasechange(const JSONRPCRequest& request)
{
    std::shared_ptr<CWallet> pwallet;
    try {
        pwallet = GetWalletForJSONRPCRequest(request);
    } catch (const UniValue&) {
        if (!request.fHelp) throw;
    }

    if ((!pwallet || pwallet->IsCrypted()) && (request.fHelp || request.params.size() != 2))
        throw std::runtime_error(
            "walletpassphrasechange \"oldpassphrase\" \"newpassphrase\"\n"
            "\nChanges the wallet passphrase from 'oldpassphrase' to 'newpassphrase'.\n"

            "\nArguments:\n"
            "1. \"oldpassphrase\"      (string) The current passphrase\n"
            "2. \"newpassphrase\"      (string) The new passphrase\n"

            "\nExamples:\n" +
            HelpExampleCli("walletpassphrasechange", "\"old one\" \"new one\"") + HelpExampleRpc("walletpassphrasechange", "\"old one\", \"new one\""));

    LOCK2(cs_main, pwallet->cs_wallet);

    if (request.fHelp)
        return true;
    EnsurePrivateKeysEnabled(pwallet.get());
    if (!pwallet->IsCrypted())
        throw JSONRPCError(RPC_WALLET_WRONG_ENC_STATE, "Error: running with an unencrypted wallet, but walletpassphrasechange was called.");

    // TODO: get rid of these .c_str() calls by implementing SecureString::operator=(std::string)
    // Alternately, find a way to make request.params[0] mlock()'d to begin with.
    SecureString strOldWalletPass;
    strOldWalletPass.reserve(100);
    const std::string& rawOldPass = request.params[0].get_str();
    strOldWalletPass.assign(rawOldPass.data(), rawOldPass.size());

    SecureString strNewWalletPass;
    strNewWalletPass.reserve(100);
    const std::string& rawNewPass = request.params[1].get_str();
    strNewWalletPass.assign(rawNewPass.data(), rawNewPass.size());

    if (strOldWalletPass.length() < 1 || strNewWalletPass.length() < 1)
        throw std::runtime_error(
            "walletpassphrasechange <oldpassphrase> <newpassphrase>\n"
            "Changes the wallet passphrase from <oldpassphrase> to <newpassphrase>.");

    if (!pwallet->ChangeWalletPassphrase(strOldWalletPass, strNewWalletPass))
        throw JSONRPCError(RPC_WALLET_PASSPHRASE_INCORRECT, "Error: The wallet passphrase entered was incorrect.");

    return NullUniValue;
}


UniValue walletlock(const JSONRPCRequest& request)
{
    std::shared_ptr<CWallet> pwallet;
    try {
        pwallet = GetWalletForJSONRPCRequest(request);
    } catch (const UniValue&) {
        if (!request.fHelp) throw;
    }

    if ((!pwallet || pwallet->IsCrypted()) && (request.fHelp || request.params.size() != 0))
        throw std::runtime_error(
            "walletlock\n"
            "\nRemoves the wallet encryption key from memory, locking the wallet.\n"
            "After calling this method, you will need to call walletpassphrase again\n"
            "before being able to call any methods which require the wallet to be unlocked.\n"

            "\nExamples:\n"
            "\nSet the passphrase for 2 minutes to perform a transaction\n" +
            HelpExampleCli("walletpassphrase", "\"my pass phrase\" 120") +
            "\nPerform a send (requires passphrase set)\n" +
            HelpExampleCli("sendtoaddress", "\"DMJRSsuU9zfyrvxVaAEFQqK4MxZg6vgeS6\" 1.0") +
            "\nClear the passphrase since we are done before 2 minutes is up\n" +
            HelpExampleCli("walletlock", "") +
            "\nAs json rpc call\n" +
            HelpExampleRpc("walletlock", ""));

    LOCK2(cs_main, pwallet->cs_wallet);

    if (request.fHelp)
        return true;
    EnsurePrivateKeysEnabled(pwallet.get());
    if (!pwallet->IsCrypted())
        throw JSONRPCError(RPC_WALLET_WRONG_ENC_STATE, "Error: running with an unencrypted wallet, but walletlock was called.");

    {
        LOCK(cs_nWalletUnlockTime);
        pwallet->Lock();
        pwallet->m_nWalletUnlockTime = 0;
        if (pwallet.get() == pwalletMain) {
            nWalletUnlockTime = 0;
        }
        RPCCancelLater("lockwallet:" + pwallet->GetName());
    }

    return NullUniValue;
}


UniValue encryptwallet(const JSONRPCRequest& request)
{
    std::shared_ptr<CWallet> pwallet;
    try {
        pwallet = GetWalletForJSONRPCRequest(request);
    } catch (const UniValue&) {
        if (!request.fHelp) throw;
    }

    if ((!pwallet || !pwallet->IsCrypted()) && (request.fHelp || request.params.size() != 1))
        throw std::runtime_error(
            "encryptwallet \"passphrase\"\n"
            "\nEncrypts the wallet with 'passphrase'. This is for first time encryption.\n"
            "After this, any calls that interact with private keys such as sending or signing \n"
            "will require the passphrase to be set prior the making these calls.\n"
            "Use the walletpassphrase call for this, and then walletlock call.\n"
            "If the wallet is already encrypted, use the walletpassphrasechange call.\n"
            "Note that this will shutdown the server for legacy BDB wallets.\n"

            "\nArguments:\n"
            "1. \"passphrase\"    (string) The pass phrase to encrypt the wallet with. It must be at least 1 character, but should be long.\n"

            "\nExamples:\n"
            "\nEncrypt you wallet\n" +
            HelpExampleCli("encryptwallet", "\"my pass phrase\"") +
            "\nNow set the passphrase to use the wallet, such as for signing or sending KRISTAs\n" +
            HelpExampleCli("walletpassphrase", "\"my pass phrase\"") +
            "\nNow we can so something like sign\n" +
            HelpExampleCli("signmessage", "\"KRISTAaddress\" \"test message\"") +
            "\nNow lock the wallet again by removing the passphrase\n" +
            HelpExampleCli("walletlock", "") +
            "\nAs a json rpc call\n" +
            HelpExampleRpc("encryptwallet", "\"my pass phrase\""));

    LOCK2(cs_main, pwallet->cs_wallet);

    if (request.fHelp)
        return true;
    EnsurePrivateKeysEnabled(pwallet.get());
    if (pwallet->IsCrypted())
        throw JSONRPCError(RPC_WALLET_WRONG_ENC_STATE, "Error: running with an encrypted wallet, but encryptwallet was called.");

    // TODO: get rid of this .c_str() by implementing SecureString::operator=(std::string)
    // Alternately, find a way to make request.params[0] mlock()'d to begin with.
    SecureString strWalletPass;
    strWalletPass.reserve(100);
    const std::string& rawWalletPass = request.params[0].get_str();
    strWalletPass.assign(rawWalletPass.data(), rawWalletPass.size());

    if (strWalletPass.length() < 1)
        throw std::runtime_error(
            "encryptwallet <passphrase>\n"
            "Encrypts the wallet with <passphrase>.");

    if (!pwallet->EncryptWallet(strWalletPass))
        throw JSONRPCError(RPC_WALLET_ENCRYPTION_FAILED, "Error: Failed to encrypt the wallet.");

    if (pwallet->GetDBFormatName() != "sqlite") {
        // BDB seems to have a bad habit of writing old data into
        // slack space in .dat files; that is bad if the old data is
        // unencrypted private keys. So:
        StartShutdown();
        return "wallet encrypted; kristatech server stopping, restart to run with encrypted wallet. The keypool has been flushed, you need to make a new backup.";
    }

    return "wallet encrypted; you need to make a new backup.";
}

UniValue listunspent(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 4)
        throw std::runtime_error(
                "listunspent ( minconf maxconf  [\"address\",...] watchonlyconfig )\n"
                "\nReturns array of unspent transaction outputs\n"
                "with between minconf and maxconf (inclusive) confirmations.\n"
                "Optionally filter to only include txouts paid to specified addresses.\n"
                "Results are an array of Objects, each of which has:\n"
                "{txid, vout, scriptPubKey, amount, confirmations, spendable}\n"

                "\nArguments:\n"
                "1. minconf          (numeric, optional, default=1) The minimum confirmations to filter\n"
                "2. maxconf          (numeric, optional, default=9999999) The maximum confirmations to filter\n"
                "3. \"addresses\"    (string) A json array of KRISTA addresses to filter\n"
                "    [\n"
                "      \"address\"   (string) KRISTA address\n"
                "      ,...\n"
                "    ]\n"
                "4. watchonlyconfig  (numeric, optional, default=1) 1 = list regular unspent transactions,  2 = list all unspent transactions (including watchonly)\n"

                "\nResult\n"
                "[                   (array of json object)\n"
                "  {\n"
                "    \"txid\" : \"txid\",        (string) the transaction id\n"
                "    \"vout\" : n,               (numeric) the vout value\n"
                "    \"address\" : \"address\",  (string) the KRISTA address\n"
                "    \"label\" : \"label\",      (string) The associated label, or \"\" for the default label\n"
                "    \"account\" : \"account\",  (string) DEPRECATED.This field will be removed in v5.0. To see this deprecated field, start kristatechd with -deprecatedrpc=accounts. Backwards compatible alias for label.\n"
                "    \"scriptPubKey\" : \"key\", (string) the script key\n"
                "    \"redeemScript\" : \"key\", (string) the redeemscript key\n"
                "    \"amount\" : x.xxx,         (numeric) the transaction amount in KRISTA\n"
                "    \"confirmations\" : n,      (numeric) The number of confirmations\n"
                "    \"spendable\" : true|false  (boolean) Whether we have the private keys to spend this output\n"
                "    \"solvable\" : xxx          (bool) Whether we know how to spend this output, ignoring the lack of keys\n"
                "  }\n"
                "  ,...\n"
                "]\n"

                "\nExamples\n" +
                HelpExampleCli("listunspent", "") + HelpExampleCli("listunspent", "6 9999999 \"[\\\"1PGFqEzfmQch1gKD3ra4k18PNj3tTUUSqg\\\",\\\"1LtvqCaApEdUGFkpKMM4MstjcaL4dKg8SP\\\"]\"") + HelpExampleRpc("listunspent", "6, 9999999 \"[\\\"1PGFqEzfmQch1gKD3ra4k18PNj3tTUUSqg\\\",\\\"1LtvqCaApEdUGFkpKMM4MstjcaL4dKg8SP\\\"]\""));

    RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VNUM)(UniValue::VNUM)(UniValue::VARR)(UniValue::VNUM));

    int nMinDepth = 1;
    if (request.params.size() > 0)
        nMinDepth = request.params[0].get_int();

    int nMaxDepth = 9999999;
    if (request.params.size() > 1)
        nMaxDepth = request.params[1].get_int();

    std::set<CTxDestination> destinations;
    if (request.params.size() > 2) {
        UniValue inputs = request.params[2].get_array();
        for (unsigned int inx = 0; inx < inputs.size(); inx++) {
            const UniValue& input = inputs[inx];
            CTxDestination dest = DecodeDestination(input.get_str());
            if (!IsValidDestination(dest))
                throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, std::string("Invalid KRISTA address: ") + input.get_str());
            if (destinations.count(dest))
                throw JSONRPCError(RPC_INVALID_PARAMETER, std::string("Invalid parameter, duplicated address: ") + input.get_str());
            destinations.insert(dest);
        }
    }

    // List watch only utxo
    int nWatchonlyConfig = 1;
    if(request.params.size() > 3) {
        nWatchonlyConfig = request.params[3].get_int();
        if (nWatchonlyConfig > 2 || nWatchonlyConfig < 1)
            nWatchonlyConfig = 1;
    }

    CCoinControl coinControl;
    coinControl.fAllowWatchOnly = nWatchonlyConfig == 2;

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);

    UniValue results(UniValue::VARR);
    std::vector<COutput> vecOutputs;
    LOCK2(cs_main, pwallet->cs_wallet);
    pwallet->AvailableCoins(&vecOutputs,
                            &coinControl,    // coin control
                            ALL_COINS,  // coin type
                            false      // only confirmed
                            );
    for (const COutput& out : vecOutputs) {
        if (out.nDepth < nMinDepth || out.nDepth > nMaxDepth)
            continue;

        if (destinations.size()) {
            CTxDestination address;
            if (!ExtractDestination(out.tx->vout[out.i].scriptPubKey, address))
                continue;

            if (!destinations.count(address))
                continue;
        }

        CAmount nValue = out.tx->vout[out.i].nValue;
        const CScript& pk = out.tx->vout[out.i].scriptPubKey;
        UniValue entry(UniValue::VOBJ);
        entry.push_back(Pair("txid", out.tx->GetHash().GetHex()));
        entry.push_back(Pair("vout", out.i));
        CTxDestination address;
        if (ExtractDestination(out.tx->vout[out.i].scriptPubKey, address)) {
            entry.push_back(Pair("address", EncodeDestination(address)));
            if (pwallet->mapAddressBook.count(address)) {
                entry.push_back(Pair("label", pwallet->mapAddressBook[address].name));
                if (IsDeprecatedRPCEnabled("accounts")) {
                    entry.push_back(Pair("account", pwallet->mapAddressBook[address].name));
                }
            }
        }
        entry.push_back(Pair("scriptPubKey", HexStr(pk.begin(), pk.end())));
        if (pk.IsPayToScriptHash()) {
            CTxDestination address;
            if (ExtractDestination(pk, address)) {
                const CScriptID& hash = boost::get<CScriptID>(address);
                CScript redeemScript;
                if (pwallet->GetCScript(hash, redeemScript)) {
                    entry.push_back(Pair("redeemScript", HexStr(redeemScript.begin(), redeemScript.end())));
                    txnouttype rsType;
                    std::vector<std::vector<unsigned char>> rsSol;
                    if (Solver(redeemScript, rsType, rsSol) && rsType == TX_WITNESS_V0_SCRIPTHASH && rsSol.size() == 1 && rsSol[0].size() == 32) {
                        CScript witnessScript;
                        if (pwallet->GetWitnessScript(uint256(rsSol[0]), witnessScript)) {
                            entry.push_back(Pair("witnessScript", HexStr(witnessScript.begin(), witnessScript.end())));
                        }
                    }
                }
            }
        } else {
            int witVer = 0;
            std::vector<unsigned char> witProg;
            if (pk.IsWitnessProgram(witVer, witProg) && witVer == 0 && witProg.size() == 32) {
                CScript witnessScript;
                if (pwallet->GetWitnessScript(uint256(witProg), witnessScript)) {
                    entry.push_back(Pair("witnessScript", HexStr(witnessScript.begin(), witnessScript.end())));
                }
            }
        }
        entry.push_back(Pair("amount", ValueFromAmount(nValue)));
        entry.push_back(Pair("confirmations", out.nDepth));
        entry.push_back(Pair("spendable", out.fSpendable));
        entry.push_back(Pair("solvable", out.fSolvable));
        results.push_back(entry);
    }

    return results;
}

UniValue lockunspent(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "lockunspent unlock [{\"txid\":\"txid\",\"vout\":n},...]\n"
            "\nUpdates list of temporarily unspendable outputs.\n"
            "Temporarily lock (unlock=false) or unlock (unlock=true) specified transaction outputs.\n"
            "A locked transaction output will not be chosen by automatic coin selection, when spending KRISTAs.\n"
            "Locks are stored in memory only. Nodes start with zero locked outputs, and the locked output list\n"
            "is always cleared (by virtue of process exit) when a node stops or fails.\n"
            "Also see the listunspent call\n"

            "\nArguments:\n"
            "1. unlock            (boolean, required) Whether to unlock (true) or lock (false) the specified transactions\n"
            "2. \"transactions\"  (string, required) A json array of objects. Each object the txid (string) vout (numeric)\n"
            "     [           (json array of json objects)\n"
            "       {\n"
            "         \"txid\":\"id\",    (string) The transaction id\n"
            "         \"vout\": n         (numeric) The output number\n"
            "       }\n"
            "       ,...\n"
            "     ]\n"

            "\nResult:\n"
            "true|false    (boolean) Whether the command was successful or not\n"

            "\nExamples:\n"
            "\nList the unspent transactions\n" +
            HelpExampleCli("listunspent", "") +
            "\nLock an unspent transaction\n" +
            HelpExampleCli("lockunspent", "false \"[{\\\"txid\\\":\\\"a08e6907dbbd3d809776dbfc5d82e371b764ed838b5655e72f463568df1aadf0\\\",\\\"vout\\\":1}]\"") +
            "\nList the locked transactions\n" +
            HelpExampleCli("listlockunspent", "") +
            "\nUnlock the transaction again\n" +
            HelpExampleCli("lockunspent", "true \"[{\\\"txid\\\":\\\"a08e6907dbbd3d809776dbfc5d82e371b764ed838b5655e72f463568df1aadf0\\\",\\\"vout\\\":1}]\"") +
            "\nAs a json rpc call\n" +
            HelpExampleRpc("lockunspent", "false, \"[{\\\"txid\\\":\\\"a08e6907dbbd3d809776dbfc5d82e371b764ed838b5655e72f463568df1aadf0\\\",\\\"vout\\\":1}]\""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    if (request.params.size() == 1)
        RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VBOOL));
    else
        RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VBOOL)(UniValue::VARR));

    bool fUnlock = request.params[0].get_bool();

    if (request.params.size() == 1) {
        if (fUnlock)
            pwallet->UnlockAllCoins();
        return true;
    }

    UniValue output_request = request.params[1].get_array();

    // Create and validate the COutPoints first.
    std::vector<COutPoint> outputs;
    outputs.reserve(output_request.size());

    for (unsigned int idx = 0; idx < output_request.size(); idx++) {
        const UniValue& output = output_request[idx];
        if (!output.isObject())
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid parameter, expected object");
        const UniValue& o = output.get_obj();

        RPCTypeCheckObj(o, boost::assign::map_list_of("txid", UniValue::VSTR)("vout", UniValue::VNUM));

        const std::string& txid = find_value(o, "txid").get_str();
        if (!IsHex(txid)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid parameter, expected hex txid");
        }

        const int nOutput = find_value(o, "vout").get_int();
        if (nOutput < 0) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid parameter, vout must be positive");
        }

        const COutPoint outpt(uint256S(txid), nOutput);

        const auto it = pwallet->mapWallet.find(outpt.hash);
        if (it == pwallet->mapWallet.end()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid parameter, unknown transaction");
        }

        const CWalletTx& wtx = it->second;

        if (outpt.n >= wtx.vout.size()) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid parameter, vout index out of bounds");
        }

        if (pwallet->IsSpent(outpt.hash, outpt.n)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid parameter, expected unspent output");
        }

        const bool is_locked = pwallet->IsLockedCoin(outpt.hash, outpt.n);

        if (fUnlock && !is_locked) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid parameter, expected locked output");
        }

        if (!fUnlock && is_locked) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid parameter, output already locked");
        }

        outputs.push_back(outpt);
    }

    // Atomically set (un)locked status for the outputs.
    for (const COutPoint& outpt : outputs) {
        if (fUnlock) pwallet->UnlockCoin(outpt);
        else pwallet->LockCoin(outpt);
    }

    return true;
}

UniValue listlockunspent(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 0)
        throw std::runtime_error(
            "listlockunspent\n"
            "\nReturns list of temporarily unspendable outputs.\n"
            "See the lockunspent call to lock and unlock transactions for spending.\n"

            "\nResult:\n"
            "[\n"
            "  {\n"
            "    \"txid\" : \"transactionid\",     (string) The transaction id locked\n"
            "    \"vout\" : n                      (numeric) The vout value\n"
            "  }\n"
            "  ,...\n"
            "]\n"

            "\nExamples:\n"
            "\nList the unspent transactions\n" +
            HelpExampleCli("listunspent", "") +
            "\nLock an unspent transaction\n" +
            HelpExampleCli("lockunspent", "false \"[{\\\"txid\\\":\\\"a08e6907dbbd3d809776dbfc5d82e371b764ed838b5655e72f463568df1aadf0\\\",\\\"vout\\\":1}]\"") +
            "\nList the locked transactions\n" +
            HelpExampleCli("listlockunspent", "") +
            "\nUnlock the transaction again\n" +
            HelpExampleCli("lockunspent", "true \"[{\\\"txid\\\":\\\"a08e6907dbbd3d809776dbfc5d82e371b764ed838b5655e72f463568df1aadf0\\\",\\\"vout\\\":1}]\"") +
            "\nAs a json rpc call\n" +
            HelpExampleRpc("listlockunspent", ""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    std::vector<COutPoint> vOutpts;
    pwallet->ListLockedCoins(vOutpts);

    UniValue ret(UniValue::VARR);

    for (COutPoint& outpt : vOutpts) {
        UniValue o(UniValue::VOBJ);

        o.push_back(Pair("txid", outpt.hash.GetHex()));
        o.push_back(Pair("vout", (int)outpt.n));
        ret.push_back(o);
    }

    return ret;
}

UniValue settxfee(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 1)
        throw std::runtime_error(
            "settxfee amount\n"
            "\nSet the transaction fee per kB.\n"

            "\nArguments:\n"
            "1. amount         (numeric, required) The transaction fee in KRISTA/kB rounded to the nearest 0.00000001\n"

            "\nResult\n"
            "true|false        (boolean) Returns true if successful\n"
            "\nExamples:\n" +
            HelpExampleCli("settxfee", "0.00001") + HelpExampleRpc("settxfee", "0.00001"));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    // Amount
    CAmount nAmount = 0;
    if (request.params[0].get_real() != 0.0)
        nAmount = AmountFromValue(request.params[0]); // rejects 0.0 amounts

    payTxFee = CFeeRate(nAmount, 1000);
    return true;
}

UniValue getwalletinfo(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "getwalletinfo\n"
            "Returns an object containing various wallet state info.\n"

            "\nResult:\n"
            "{\n"
            "  \"walletname\": xxxxx,                     (string) the wallet name\n"
            "  \"walletversion\": xxxxx,                  (numeric) the wallet version\n"
            "  \"format\": xxxxx,                         (string) the database format (sqlite or bdb)\n"
            "  \"balance\": xxxxxxx,                      (numeric) the total KRISTA balance of the wallet\n"
            "  \"unconfirmed_balance\": xxx,              (numeric) the total unconfirmed balance of the wallet in KRISTA\n"
            "  \"immature_balance\": xxxxxx,              (numeric) the total immature balance of the wallet in KRISTA\n"
            "  \"txcount\": xxxxxxx,                      (numeric) the total number of transactions in the wallet\n"
            "  \"keypoololdest\": xxxxxx,                 (numeric) the timestamp (seconds since GMT epoch) of the oldest pre-generated key in the key pool\n"
            "  \"keypoolsize\": xxxx,                     (numeric) how many new keys are pre-generated (only counts external keys)\n"
            "  \"keypoolsize_hd_internal\": xxxx,         (numeric) how many new keys are pre-generated for internal use (used for change outputs, only appears if the wallet is using this feature, otherwise external keys are used)\n"
            "  \"keypoolsize_hd_ecommerce\": xxxx,        (numeric) how many new keys are pre-generated for ecommerce use\n"
            "  \"unlocked_until\": ttt,                   (numeric) the timestamp in seconds since epoch (midnight Jan 1 1970 GMT) that the wallet is unlocked for transfers, or 0 if the wallet is locked\n"
            "  \"paytxfee\": x.xxxx,                      (numeric) the transaction fee configuration, set in KRISTA/kB\n"
            "  \"hdseedid\": \"<hash160>\",               (string, optional) the Hash160 of the HD seed (only present when HD is enabled)\n"
            "  \"private_keys_enabled\": true|false,      (boolean) false if private keys are disabled for this wallet\n"
            "  \"avoid_reuse\": true|false,               (boolean) whether this wallet tracks clean/dirty coins in terms of reuse\n"
            "  \"descriptors\": true|false,               (boolean) whether this wallet uses descriptors for scriptPubKey management\n"
            "  \"external_signer\": true|false            (boolean) whether this wallet is managed by an external signer\n"
            "}\n"

            "\nExamples:\n" +
            HelpExampleCli("getwalletinfo", "") + HelpExampleRpc("getwalletinfo", ""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);

    UniValue obj(UniValue::VOBJ);
    obj.push_back(Pair("walletname", pwallet->GetName()));
    obj.push_back(Pair("walletversion", pwallet->GetVersion()));
    obj.push_back(Pair("format", pwallet->GetDBFormatName()));
    obj.push_back(Pair("balance", ValueFromAmount(pwallet->GetAvailableBalance())));
    obj.push_back(Pair("unconfirmed_balance", ValueFromAmount(pwallet->GetUnconfirmedBalance())));
    obj.push_back(Pair("immature_balance",    ValueFromAmount(pwallet->GetImmatureBalance())));
    obj.push_back(Pair("locked_balance",      ValueFromAmount(pwallet->GetLockedCoins())));
    CAmount nAccruedRewards = 0;
    if (rewardLedgerManager) {
        rewardLedgerManager->ForEachEntry([&](const CScript& script, const rewardledger::CAccruedRewardEntry& entry) {
            if (IsMine(*pwallet, script) & ISMINE_SPENDABLE) {
                nAccruedRewards += entry.nBalance;
            }
        });
    }
    obj.push_back(Pair("accrued_rewards",     ValueFromAmount(nAccruedRewards)));
    obj.push_back(Pair("txcount", (int)pwallet->mapWallet.size()));
    obj.push_back(Pair("keypoololdest", pwallet->GetOldestKeyPoolTime()));

    size_t kpExternalSize = pwallet->KeypoolCountExternalKeys();
    obj.pushKV("keypoolsize", (int64_t)kpExternalSize);

    ScriptPubKeyMan* spk_man = pwallet->GetScriptPubKeyMan();
    if (spk_man) {
        const CKeyID& seed_id = spk_man->GetHDChain().GetID();
        if (!seed_id.IsNull()) {
            obj.pushKV("hdseedid", seed_id.GetHex());
        }
    }
    if (pwallet->IsHDEnabled()) {
        obj.pushKV("keypoolsize_hd_internal",   (int64_t)(pwallet->GetKeyPoolSize() - kpExternalSize));
        obj.pushKV("keypoolsize_hd_ecommerce",   (int64_t)(pwallet->GetECommerceKeyPoolSize()));
    }

    if (pwallet->IsCrypted()) {
        LOCK(cs_nWalletUnlockTime);
        obj.push_back(Pair("unlocked_until", pwallet->m_nWalletUnlockTime));
    }
    obj.push_back(Pair("paytxfee",      ValueFromAmount(payTxFee.GetFeePerK())));
    obj.pushKV("private_keys_enabled", !pwallet->IsPrivateKeysDisabled());
    obj.pushKV("avoid_reuse", pwallet->IsWalletFlagSet(WALLET_FLAG_AVOID_REUSE));
    obj.pushKV("descriptors", pwallet->IsWalletFlagSet(WALLET_FLAG_DESCRIPTORS));
    obj.pushKV("external_signer", pwallet->IsWalletFlagSet(WALLET_FLAG_EXTERNAL_SIGNER));
    return obj;
}

UniValue setstakesplitthreshold(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "setstakesplitthreshold value\n\n"
            "This will set the stake-split threshold value.\n"
            "Whenever a successful stake is found, the stake amount is split across as many outputs (each with a value\n"
            "higher than the threshold) as possible.\n"
            "E.g. If the coinstake input + the block stake reward is 2000, and the split threshold is 499, the corresponding\n"
            "coinstake transaction will have 4 outputs (of 500 KRISTA each)."
            + HelpRequiringPassphraseForRequest(request) + "\n"

            "\nArguments:\n"
            "1. value                   (numeric, required) Threshold value (in KRISTA).\n"
            "                                     Set to 0 to disable stake-splitting\n"
            "                                     If > 0, it must be >= " + FormatMoney(CWallet::minStakeSplitThreshold) + "\n"

            "\nResult:\n"
            "{\n"
            "  \"threshold\": n,        (numeric) Threshold value set\n"
            "  \"saved\": true|false    (boolean) 'true' if successfully saved to the wallet file\n"
            "}\n"

            "\nExamples:\n" +
            HelpExampleCli("setstakesplitthreshold", "500.12") + HelpExampleRpc("setstakesplitthreshold", "500.12"));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    CAmount nStakeSplitThreshold = AmountFromValue(request.params[0]);
    if (nStakeSplitThreshold > 0 && nStakeSplitThreshold < CWallet::minStakeSplitThreshold)
        throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf(_("The threshold value cannot be less than %s"),
                FormatMoney(CWallet::minStakeSplitThreshold)));

    LOCK(pwallet->cs_wallet);
    EnsureWalletIsUnlocked(pwallet.get());

    {
        bool fFileBacked = pwallet->fFileBacked;

        UniValue result(UniValue::VOBJ);
        pwallet->nStakeSplitThreshold = nStakeSplitThreshold;
        result.push_back(Pair("threshold", ValueFromAmount(pwallet->nStakeSplitThreshold)));
        if (fFileBacked) {
            CWalletDB walletdb(pwallet->strWalletFile);
            walletdb.WriteStakeSplitThreshold(nStakeSplitThreshold);
            result.push_back(Pair("saved", "true"));
        } else
            result.push_back(Pair("saved", "false"));

        return result;
    }
}

UniValue getstakesplitthreshold(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "getstakesplitthreshold\n"
            "Returns the threshold for stake splitting\n"

            "\nResult:\n"
            "n      (numeric) Threshold value\n"

            "\nExamples:\n" +
            HelpExampleCli("getstakesplitthreshold", "") + HelpExampleRpc("getstakesplitthreshold", ""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK(pwallet->cs_wallet);
    return ValueFromAmount(pwallet->nStakeSplitThreshold);
}

UniValue autocombinerewards(const JSONRPCRequest& request)
{
    bool fEnable;
    if (request.params.size() >= 1)
        fEnable = request.params[0].get_bool();

    if (request.fHelp || request.params.size() < 1 || (fEnable && request.params.size() != 2) || request.params.size() > 2)
        throw std::runtime_error(
            "autocombinerewards enable ( threshold )\n"
            "\nWallet will automatically monitor for any coins with value below the threshold amount, and combine them if they reside with the same KRISTA address\n"
            "When autocombinerewards runs it will create a transaction, and therefore will be subject to transaction fees.\n"

            "\nArguments:\n"
            "1. enable          (boolean, required) Enable auto combine (true) or disable (false)\n"
            "2. threshold       (numeric, optional) Threshold amount (default: 0)\n"

            "\nExamples:\n" +
            HelpExampleCli("autocombinerewards", "true 500") + HelpExampleRpc("autocombinerewards", "true 500"));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);
    EnsureWalletIsUnlocked(pwallet.get());

    CWalletDB walletdb(pwallet->strWalletFile);
    CAmount nThreshold = 0;

    if (fEnable) {
        nThreshold = request.params[1].get_int();
        if (nThreshold <= 0 || !Params().GetConsensus().MoneyRange(nThreshold * COIN))
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid threshold amount");
    }

    pwallet->fCombineDust = fEnable;
    pwallet->nAutoCombineThreshold = nThreshold;

    if (!walletdb.WriteAutoCombineSettings(fEnable, nThreshold))
        throw std::runtime_error("Changed settings in wallet but failed to save to database\n");

    return NullUniValue;
}


UniValue walletprocesspsbt(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 5)
        throw std::runtime_error(
            "walletprocesspsbt \"psbt\" ( sign \"sighashtype\" bip32derivs sign_inputs )\n"
            "\nUpdate a PSBT with input information from our wallet and then sign inputs that we can sign for.\n"
            "\nArguments:\n"
            "1. psbt           (string, required) The transaction base64 string\n"
            "2. sign           (boolean, optional, default=true) Also sign the transaction when updating\n"
            "3. sighashtype    (string, optional, default=ALL) The signature hash type to sign with if not specified by the PSBT\n"
            "4. bip32derivs    (boolean, optional, default=false) Reserved for compatibility (BIP32 derivation paths)\n"
            "5. sign_inputs    (json array, optional) Array of input indices or \"txid:vout\" strings restricting which inputs may be signed\n");

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);

    RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VSTR)(UniValue::VBOOL)(UniValue::VSTR)(UniValue::VBOOL)(UniValue::VARR), true);

    PartiallySignedTransaction psbt;
    std::string error;
    if (!DecodeBase64PSBT(psbt, request.params[0].get_str(), error)) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, error);
    }
    if (psbt.inputs.size() > 4096 || psbt.outputs.size() > 4096) {
        throw JSONRPCError(RPC_DESERIALIZATION_ERROR, "PSBT input/output count exceeds maximum (4096)");
    }

    bool sign = (request.params.size() > 1 && !request.params[1].isNull()) ? request.params[1].get_bool() : true;
    const bool explicitHashType = (request.params.size() > 2 && !request.params[2].isNull());
    int nHashType = SIGHASH_ALL;
    if (explicitHashType) {
        std::string strHashType = request.params[2].get_str();
        if (strHashType == "DEFAULT") nHashType = 0; // SIGHASH_DEFAULT (Taproot)
        else if (strHashType == "ALL") nHashType = SIGHASH_ALL;
        else if (strHashType == "NONE") nHashType = SIGHASH_NONE;
        else if (strHashType == "SINGLE") nHashType = SIGHASH_SINGLE;
        else if (strHashType == "ALL|ANYONECANPAY") nHashType = SIGHASH_ALL | SIGHASH_ANYONECANPAY;
        else if (strHashType == "NONE|ANYONECANPAY") nHashType = SIGHASH_NONE | SIGHASH_ANYONECANPAY;
        else if (strHashType == "SINGLE|ANYONECANPAY") nHashType = SIGHASH_SINGLE | SIGHASH_ANYONECANPAY;
        else throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid sighash param");
    }

    const bool hasSignInputsFilter = (request.params.size() > 4 && !request.params[4].isNull());
    std::set<size_t> allowedIndices;
    std::set<COutPoint> allowedOutpoints;
    if (hasSignInputsFilter) {
        const UniValue& arr = request.params[4];
        for (size_t idx = 0; idx < arr.size(); ++idx) {
            const UniValue& entry = arr[idx];
            if (entry.isNum()) {
                const int64_t inIdx = entry.get_int64();
                if (inIdx < 0 || static_cast<size_t>(inIdx) >= psbt.inputs.size()) {
                    throw JSONRPCError(RPC_INVALID_PARAMETER,
                                       strprintf("sign_inputs[%u] index %lld out of range",
                                                 static_cast<unsigned>(idx), static_cast<long long>(inIdx)));
                }
                allowedIndices.insert(static_cast<size_t>(inIdx));
            } else if (entry.isStr()) {
                const std::string s = entry.get_str();
                const size_t colon = s.rfind(':');
                if (colon == std::string::npos || colon != 64 || colon + 1 >= s.size()) {
                    throw JSONRPCError(RPC_INVALID_PARAMETER,
                                       strprintf("sign_inputs[%u] must be \"txid:vout\"", static_cast<unsigned>(idx)));
                }
                const std::string txidHex = s.substr(0, colon);
                const std::string voutStr = s.substr(colon + 1);
                int64_t vout64 = -1;
                if (!IsHex(txidHex) || !ParseInt64(voutStr, &vout64) ||
                    vout64 < 0 || vout64 > std::numeric_limits<uint32_t>::max()) {
                    throw JSONRPCError(RPC_INVALID_PARAMETER,
                                       strprintf("sign_inputs[%u] has invalid txid:vout", static_cast<unsigned>(idx)));
                }
                allowedOutpoints.emplace(uint256S(txidHex), static_cast<uint32_t>(vout64));
            } else {
                throw JSONRPCError(RPC_INVALID_PARAMETER,
                                   "sign_inputs elements must be non-negative input indices or \"txid:vout\" strings");
            }
        }
    }

    const bool fExternalSigner = pwallet->IsWalletFlagSet(WALLET_FLAG_EXTERNAL_SIGNER);
    const bool bip32derivs = (request.params.size() > 3 && !request.params[3].isNull()) ? request.params[3].get_bool() : false;
    const bool includeBip32Derivs = bip32derivs || fExternalSigner;

    if (sign && !fExternalSigner) {
        EnsurePrivateKeysEnabled(pwallet.get());
    }

    std::vector<bool> shouldSignVec(psbt.inputs.size(), false);
    std::vector<bool> wasFinalizedBefore(psbt.inputs.size(), false);
    PartiallySignedTransaction signerPsbt;
    std::set<std::string> walletFps;
    bool complete = true;

    {
        LOCK2(cs_main, pwallet->cs_wallet);
        if (sign && !fExternalSigner) {
            EnsureWalletIsUnlocked(pwallet.get());
        }

        // Pass 1: Populate & cross-verify UTXOs and scripts across ALL inputs first
        // so multi-input BIP-341 Taproot / SegWit v0 signing has complete spent-output metadata.
        for (size_t i = 0; i < psbt.inputs.size(); ++i) {
            const COutPoint& prevout = psbt.tx.vin[i].prevout;
            bool haveKnownOut = false;
            CTxOut knownOut;
            bool haveWalletTx = false;
            CTransaction walletTx;
            const auto it = pwallet->mapWallet.find(prevout.hash);
            if (it != pwallet->mapWallet.end() && prevout.n < it->second.vout.size()) {
                walletTx = it->second;
                knownOut = walletTx.vout[prevout.n];
                haveKnownOut = true;
                haveWalletTx = true;
            } else if (pcoinsTip) {
                LOCK(mempool.cs);
                CCoinsViewMemPool viewMemPool(pcoinsTip, mempool);
                CCoinsViewCache view(&viewMemPool);
                const Coin& coin = view.AccessCoin(prevout);
                if (!coin.IsSpent()) {
                    knownOut = coin.out;
                    haveKnownOut = true;
                }
            }

            if (psbt.inputs[i].has_non_witness_utxo || psbt.inputs[i].HasWitnessUtxo()) {
                CTxOut existingOut;
                if (!psbt.GetInputUTXO(existingOut, static_cast<int>(i))) {
                    throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("PSBT input %u contains malformed UTXO metadata", static_cast<unsigned>(i)));
                }
                if (haveKnownOut && (existingOut.nValue != knownOut.nValue || existingOut.scriptPubKey != knownOut.scriptPubKey)) {
                    throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("PSBT input %u UTXO does not match known wallet/chain output", static_cast<unsigned>(i)));
                }
            } else if (haveKnownOut) {
                const CScript& spk = knownOut.scriptPubKey;
                int witVer = 0;
                std::vector<unsigned char> witProg;
                const bool isWit = spk.IsWitnessProgram(witVer, witProg);
                const bool isTaproot = isWit && witVer == 1 && witProg.size() == 32;
                if (isTaproot) {
                    psbt.inputs[i].witness_utxo = knownOut;
                    psbt.inputs[i].has_witness_utxo = true;
                } else if (haveWalletTx) {
                    psbt.inputs[i].non_witness_utxo = walletTx;
                    psbt.inputs[i].has_non_witness_utxo = true;
                } else {
                    CTransaction txPrev;
                    uint256 hashBlock;
                    if (GetTransaction(prevout.hash, txPrev, hashBlock, true) &&
                        txPrev.GetHash() == prevout.hash &&
                        prevout.n < txPrev.vout.size()) {
                        psbt.inputs[i].non_witness_utxo = txPrev;
                        psbt.inputs[i].has_non_witness_utxo = true;
                    } else if (isWit) {
                        psbt.inputs[i].witness_utxo = knownOut;
                        psbt.inputs[i].has_witness_utxo = true;
                    }
                }
            }

            // Populate redeem_script / witness_script if known by the wallet
            CTxOut utxo;
            if (psbt.GetInputUTXO(utxo, static_cast<int>(i))) {
                txnouttype utxoType = TX_NONSTANDARD;
                std::vector<std::vector<unsigned char>> vSolutions;
                if (Solver(utxo.scriptPubKey, utxoType, vSolutions)) {
                    if (utxoType == TX_SCRIPTHASH && vSolutions.size() == 1 && psbt.inputs[i].redeem_script.empty()) {
                        CScript redeemScript;
                        if (pwallet->GetCScript(CScriptID(uint160(vSolutions[0])), redeemScript)) {
                            psbt.inputs[i].redeem_script = redeemScript;
                        }
                    }
                    if (psbt.inputs[i].witness_script.empty()) {
                        txnouttype innerType = utxoType;
                        std::vector<std::vector<unsigned char>> innerSol = vSolutions;
                        if (utxoType == TX_SCRIPTHASH && !psbt.inputs[i].redeem_script.empty()) {
                            Solver(psbt.inputs[i].redeem_script, innerType, innerSol);
                        }
                        if (innerType == TX_WITNESS_V0_SCRIPTHASH && innerSol.size() == 1 && innerSol[0].size() == 32) {
                            CScript witnessScript;
                            if (pwallet->GetWitnessScript(uint256(innerSol[0]), witnessScript)) {
                                psbt.inputs[i].witness_script = witnessScript;
                            }
                        }
                    }
                    if (includeBip32Derivs) {
                        auto addKeyPath = [&](const CPubKey& pk) {
                            if (!pk.IsValid()) return;
                            auto itMeta = pwallet->mapKeyMetadata.find(pk.GetID());
                            if (itMeta != pwallet->mapKeyMetadata.end() && itMeta->second.HasKeyOrigin()) {
                                psbt.inputs[i].hd_keypaths[pk.GetID()] = std::make_pair(pk, itMeta->second.key_origin);
                            }
                        };
                        txnouttype leafType = utxoType;
                        std::vector<std::vector<unsigned char>> leafSol = vSolutions;
                        if (!psbt.inputs[i].witness_script.empty()) {
                            Solver(psbt.inputs[i].witness_script, leafType, leafSol);
                        } else if (utxoType == TX_SCRIPTHASH && !psbt.inputs[i].redeem_script.empty()) {
                            Solver(psbt.inputs[i].redeem_script, leafType, leafSol);
                        }
                        if (leafType == TX_PUBKEY && leafSol.size() == 1) {
                            addKeyPath(CPubKey(leafSol[0]));
                        } else if ((leafType == TX_PUBKEYHASH || leafType == TX_WITNESS_V0_KEYHASH) && leafSol.size() == 1) {
                            CPubKey pk;
                            if (pwallet->GetPubKey(CKeyID(uint160(leafSol[0])), pk)) {
                                addKeyPath(pk);
                            }
                        } else if (leafType == TX_MULTISIG && leafSol.size() >= 3) {
                            for (size_t k = 1; k + 1 < leafSol.size(); ++k) {
                                addKeyPath(CPubKey(leafSol[k]));
                            }
                        } else if (utxoType == TX_WITNESS_V1_TAPROOT && vSolutions.size() == 1 && vSolutions[0].size() == 32) {
                            const CXOnlyPubKey qXOnly(vSolutions[0].data(), 32);
                            TaprootSpendInfo tapInfo;
                            if (pwallet->GetTaprootSpendInfo(qXOnly, tapInfo)) {
                                if (psbt.inputs[i].tap_internal_key.IsNull() && tapInfo.internalPubKey.IsValid()) {
                                    std::memcpy(psbt.inputs[i].tap_internal_key.begin(), tapInfo.internalPubKey.begin(), 32);
                                }
                                if (psbt.inputs[i].m_tap_merkle_root.IsNull() && tapInfo.hasMerkleRoot) {
                                    psbt.inputs[i].m_tap_merkle_root = tapInfo.merkleRoot;
                                }
                                if (!tapInfo.internalKeyID.IsNull() && tapInfo.internalPubKey.IsValid()) {
                                    auto itMeta = pwallet->mapKeyMetadata.find(tapInfo.internalKeyID);
                                    if (itMeta != pwallet->mapKeyMetadata.end() && itMeta->second.HasKeyOrigin()) {
                                        psbt.inputs[i].m_tap_bip32_paths[tapInfo.internalPubKey] =
                                            std::make_pair(std::set<uint256>{}, itMeta->second.key_origin);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }

        // Pass 2: Either sign locally under lock, or validate/prepare an isolated PSBT before dropping locks for external signer I/O.
        if (sign && fExternalSigner) {
            signerPsbt = psbt;
            for (size_t i = 0; i < psbt.inputs.size(); ++i) {
                const COutPoint& prevout = psbt.tx.vin[i].prevout;
                const bool shouldSignInput = !hasSignInputsFilter ||
                    allowedIndices.count(i) > 0 ||
                    allowedOutpoints.count(prevout) > 0;
                shouldSignVec[i] = shouldSignInput;
                wasFinalizedBefore[i] = !psbt.inputs[i].final_script_sig.empty() || !psbt.inputs[i].final_script_witness.IsNull();

                if (shouldSignInput && pwallet->IsLockedCoin(prevout.hash, prevout.n)) {
                    throw JSONRPCError(RPC_WALLET_ERROR,
                        strprintf("Refusing to sign locked UTXO %s:%u (unlock via lockunspent first if intentional)",
                                  prevout.hash.ToString(), prevout.n));
                }

                if (!shouldSignInput) {
                    signerPsbt.inputs[i].hd_keypaths.clear();
                    signerPsbt.inputs[i].m_tap_bip32_paths.clear();
                    signerPsbt.inputs[i].tap_internal_key.SetNull();
                    continue;
                }

                CTxOut utxo;
                bool fIsTaproot = false;
                if (psbt.GetInputUTXO(utxo, static_cast<int>(i))) {
                    int witVer = 0;
                    std::vector<unsigned char> witProg;
                    fIsTaproot = (utxo.scriptPubKey.IsWitnessProgram(witVer, witProg) && witVer == 1 && witProg.size() == 32);
                    if (!fIsTaproot && !psbt.inputs[i].has_non_witness_utxo) {
                        throw JSONRPCError(RPC_WALLET_ERROR,
                            strprintf("PSBT input %u requires non_witness_utxo for non-Taproot external signing",
                                      static_cast<unsigned>(i)));
                    }
                    if (explicitHashType && !fIsTaproot && nHashType == 0) {
                        throw JSONRPCError(RPC_INVALID_PARAMETER, "SIGHASH_DEFAULT is only valid for Taproot inputs");
                    }
                } else if (explicitHashType && nHashType == 0) {
                    throw JSONRPCError(RPC_INVALID_PARAMETER, "SIGHASH_DEFAULT requires a known Taproot input UTXO");
                }

                if (psbt.inputs[i].HasSighashType() && psbt.inputs[i].sighash_type != nHashType) {
                    throw JSONRPCError(RPC_WALLET_ERROR,
                        strprintf("PSBT input %u sighash_type conflicts with requested sighashtype",
                                  static_cast<unsigned>(i)));
                }
                if (explicitHashType) {
                    signerPsbt.inputs[i].sighash_type = nHashType;
                    signerPsbt.inputs[i].has_sighash_type = true;
                }
            }

            for (const auto& kv : pwallet->mapDescriptors) {
                std::string parseErr;
                auto parsed = ParseDescriptor(kv.second.descriptor, parseErr, false);
                if (!parsed) continue;
                for (const KeyOriginInfo& orig : parsed->GetOrigins()) {
                    walletFps.insert(HexStr(orig.fingerprint, orig.fingerprint + 4));
                }
            }
        } else {
            for (size_t i = 0; i < psbt.inputs.size(); ++i) {
                if (sign) {
                    const COutPoint& prevout = psbt.tx.vin[i].prevout;
                    const bool shouldSignInput = !hasSignInputsFilter ||
                        allowedIndices.count(i) > 0 ||
                        allowedOutpoints.count(prevout) > 0;
                    if (!shouldSignInput) {
                        if (psbt.inputs[i].final_script_sig.empty() && psbt.inputs[i].final_script_witness.IsNull()) {
                            complete = false;
                        }
                        continue;
                    }
                    if (pwallet->IsLockedCoin(prevout.hash, prevout.n)) {
                        throw JSONRPCError(RPC_WALLET_ERROR,
                            strprintf("Refusing to sign locked UTXO %s:%u (unlock via lockunspent first if intentional)",
                                      prevout.hash.ToString(), prevout.n));
                    }
                    if (!SignPSBTInput(*pwallet, psbt, i, nHashType)) {
                        complete = false;
                    }
                } else if (psbt.inputs[i].final_script_sig.empty() && psbt.inputs[i].final_script_witness.IsNull()) {
                    complete = false;
                }
            }
        }
    }

    if (sign && fExternalSigner) {
        const std::string signerCmd = GetArg("-signer", "");
        if (signerCmd.empty()) {
            throw JSONRPCError(RPC_WALLET_ERROR, "External signer command (-signer) is not configured");
        }
        std::vector<ExternalSigner> signers;
        std::string signerErr;
        if (!ExternalSigner::Enumerate(signerCmd, signers, ExternalSigner::NetworkChainName(), signerErr) || signers.empty()) {
            throw JSONRPCError(RPC_WALLET_ERROR, signerErr.empty() ? "No connected external signer found" : signerErr);
        }
        const ExternalSigner* chosen = nullptr;
        for (const ExternalSigner& s : signers) {
            if (walletFps.empty() || walletFps.count(s.m_fingerprint)) {
                chosen = &s;
                break;
            }
        }
        if (!chosen) {
            throw JSONRPCError(RPC_WALLET_ERROR, "Connected external signer fingerprint does not match wallet descriptors");
        }
        if (!chosen->SignTransaction(signerPsbt, signerErr)) {
            throw JSONRPCError(RPC_WALLET_ERROR, signerErr.empty() ? "External signer failed signing PSBT" : signerErr);
        }

        for (size_t i = 0; i < psbt.inputs.size(); ++i) {
            if (!shouldSignVec[i]) {
                const PSBTInput& orig = psbt.inputs[i];
                const PSBTInput& got = signerPsbt.inputs[i];
                if (got.partial_sigs != orig.partial_sigs ||
                    got.final_script_sig != orig.final_script_sig ||
                    got.final_script_witness.stack != orig.final_script_witness.stack ||
                    got.tap_key_sig != orig.tap_key_sig ||
                    got.m_tap_script_sigs != orig.m_tap_script_sigs ||
                    got.m_musig2_partial_sigs != orig.m_musig2_partial_sigs) {
                    throw JSONRPCError(RPC_WALLET_ERROR,
                        strprintf("External signer modified unselected PSBT input %u", static_cast<unsigned>(i)));
                }
                continue;
            }
            if (signerPsbt.inputs[i].HasSighashType() && signerPsbt.inputs[i].sighash_type != nHashType) {
                throw JSONRPCError(RPC_WALLET_ERROR,
                    strprintf("External signer returned conflicting sighash_type for input %u", static_cast<unsigned>(i)));
            }
            if (!psbt.inputs[i].Merge(signerPsbt.inputs[i], &psbt.tx.vin[i].prevout)) {
                throw JSONRPCError(RPC_WALLET_ERROR,
                    strprintf("Failed merging external signer data into PSBT input %u", static_cast<unsigned>(i)));
            }
            SignatureData sigdata;
            if (FinalizePSBTInput(psbt, i, sigdata)) {
                psbt.inputs[i].final_script_sig = sigdata.scriptSig;
                psbt.inputs[i].final_script_witness = sigdata.scriptWitness;
                psbt.inputs[i].partial_sigs.clear();
                psbt.inputs[i].redeem_script.clear();
                psbt.inputs[i].witness_script.clear();
                psbt.inputs[i].hd_keypaths.clear();
                psbt.inputs[i].sighash_type = 0;
                psbt.inputs[i].has_sighash_type = false;
                psbt.inputs[i].tap_key_sig.clear();
                psbt.inputs[i].tap_internal_key.SetNull();
                psbt.inputs[i].m_tap_script_sigs.clear();
                psbt.inputs[i].m_tap_leaf_scripts.clear();
                psbt.inputs[i].m_tap_bip32_paths.clear();
                psbt.inputs[i].m_tap_merkle_root.SetNull();
                psbt.inputs[i].m_musig2_participants.clear();
                psbt.inputs[i].m_musig2_pubnonces.clear();
                psbt.inputs[i].m_musig2_partial_sigs.clear();
            } else if (!wasFinalizedBefore[i] &&
                       (!psbt.inputs[i].final_script_sig.empty() || !psbt.inputs[i].final_script_witness.IsNull())) {
                throw JSONRPCError(RPC_WALLET_ERROR,
                    strprintf("External signer returned unverified final script/witness for input %u",
                              static_cast<unsigned>(i)));
            }
        }

        complete = true;
        for (size_t i = 0; i < psbt.inputs.size(); ++i) {
            if (psbt.inputs[i].final_script_sig.empty() && psbt.inputs[i].final_script_witness.IsNull()) {
                complete = false;
                break;
            }
        }
    }

    UniValue result(UniValue::VOBJ);
    result.pushKV("psbt", EncodeBase64PSBT(psbt));
    result.pushKV("complete", complete);
    return result;
}

UniValue getwalletaccruedrewards(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 1)
        throw std::runtime_error(
            "getwalletaccruedrewards ( includeWatchOnly )\n"
            "\nReturns all KTIP-0015 accrued reward ledger entries belonging to this wallet.\n"
            "\nArguments:\n"
            "1. includeWatchOnly    (boolean, optional, default=false) Include watch-only addresses\n"
            "\nExamples:\n" +
            HelpExampleCli("getwalletaccruedrewards", "") + HelpExampleRpc("getwalletaccruedrewards", ""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);

    bool fIncludeWatchOnly = false;
    if (request.params.size() > 0 && !request.params[0].isNull()) {
        fIncludeWatchOnly = request.params[0].get_bool();
    }

    LOCK2(cs_main, pwallet->cs_wallet);

    const int nTipH = chainActive.Height();
    const int nNextH = std::max(1, nTipH + 1);
    const CAmount nThresh = rewardledger::GetRewardFlushThreshold(nNextH);
    const isminefilter filter = fIncludeWatchOnly ? ISMINE_ALL : ISMINE_SPENDABLE;

    CAmount nTotalAccrued = 0;
    UniValue entriesArr(UniValue::VARR);
    if (rewardLedgerManager) {
        rewardLedgerManager->ForEachEntry([&](const CScript& script, const rewardledger::CAccruedRewardEntry& entry) {
            if (!(IsMine(*pwallet, script) & filter)) {
                return;
            }
            nTotalAccrued += entry.nBalance;
            UniValue item(UniValue::VOBJ);
            CTxDestination dest;
            if (ExtractDestination(script, dest)) {
                item.pushKV("address", EncodeDestination(dest));
            } else {
                item.pushKV("scriptPubKey", HexStr(script.begin(), script.end()));
            }
            item.pushKV("balance", ValueFromAmount(entry.nBalance));
            const double dProgress = (nThresh > 0)
                ? (100.0 * static_cast<double>(entry.nBalance) / static_cast<double>(nThresh))
                : 0.0;
            item.pushKV("progressPct", dProgress);
            item.pushKV("firstCreditHeight", entry.nFirstCreditHeight);
            item.pushKV("lastCreditHeight", entry.nLastCreditHeight);
            rewardledger::CRewardBreakdown bd;
            if (rewardLedgerManager && rewardLedgerManager->GetAccruedBreakdown(script, bd)) {
                UniValue bdObj(UniValue::VOBJ);
                bdObj.pushKV("passiveMn", ValueFromAmount(bd.nPassiveMn));
                bdObj.pushKV("llmq", ValueFromAmount(bd.nLlmq));
                bdObj.pushKV("adam", ValueFromAmount(bd.nAdam));
                bdObj.pushKV("coordPos", ValueFromAmount(bd.nCoordPos));
                bdObj.pushKV("treasury", ValueFromAmount(bd.nTreasury));
                item.pushKV("breakdown", bdObj);
            }
            entriesArr.push_back(item);
        });
    }

    UniValue obj(UniValue::VOBJ);
    obj.pushKV("totalAccrued", ValueFromAmount(nTotalAccrued));
    obj.pushKV("flushThreshold", ValueFromAmount(nThresh));
    obj.pushKV("entries", entriesArr);
    return obj;
}

static feebumper::BumpFeeOptions ParseBumpFeeOptions(const JSONRPCRequest& request)
{
    feebumper::BumpFeeOptions opts;
    if (request.params.size() <= 1 || request.params[1].isNull()) {
        return opts;
    }

    const UniValue& options = request.params[1];
    if (!options.isObject()) {
        throw JSONRPCError(RPC_TYPE_ERROR, "options must be a JSON object");
    }

    RPCTypeCheckObj(options,
                    boost::assign::map_list_of("conf_target", UniValue::VNUM)("confTarget", UniValue::VNUM)(
                        "fee_rate", UniValue::VNUM)("feeRate", UniValue::VNUM)(
                        "replaceable", UniValue::VBOOL)("estimate_mode", UniValue::VSTR),
                    true, true);

    const bool hasConfTarget = options.exists("conf_target") || options.exists("confTarget");
    const bool hasFeeRateSatVb = options.exists("fee_rate");
    const bool hasFeeRateCoinsKb = options.exists("feeRate");
    if (hasFeeRateSatVb && hasFeeRateCoinsKb) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Cannot specify both fee_rate and feeRate");
    }
    if (hasConfTarget && (hasFeeRateSatVb || hasFeeRateCoinsKb)) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Cannot specify both conf_target and fee_rate/feeRate");
    }

    if (hasConfTarget) {
        const UniValue& ctVal = options.exists("conf_target") ? options["conf_target"] : options["confTarget"];
        const int target = ctVal.get_int();
        const int maxTarget = static_cast<int>(LONG_BLOCK_PERIODS * LONG_SCALE);
        if (target < 1 || target > maxTarget) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Invalid conf_target, must be between 1 and %d", maxTarget));
        }
        opts.confTarget = target;
    }

    if (hasFeeRateSatVb) {
        const double satPerVb = options["fee_rate"].get_real();
        const auto& consensus = Params().GetConsensus();
        if (!std::isfinite(satPerVb) || satPerVb <= 0.0 ||
            (satPerVb * 1000.0) > static_cast<double>(consensus.nMaxMoneyOut)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid fee_rate (must be positive sat/vB within money range)");
        }
        const CAmount satPerKb = static_cast<CAmount>(std::llround(satPerVb * 1000.0));
        if (satPerKb <= 0 || !consensus.MoneyRange(satPerKb)) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "fee_rate must be at least 1 sat/kB and within money range");
        }
        opts.feeRate = CFeeRate(satPerKb);
    } else if (hasFeeRateCoinsKb) {
        const CAmount amtPerKb = AmountFromValue(options["feeRate"]);
        if (amtPerKb <= 0) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "feeRate must be positive");
        }
        opts.feeRate = CFeeRate(amtPerKb);
    }

    if (options.exists("replaceable")) {
        opts.replaceable = options["replaceable"].get_bool();
    }

    if (options.exists("estimate_mode")) {
        std::string mode = options["estimate_mode"].get_str();
        for (char& ch : mode) {
            if (ch >= 'a' && ch <= 'z') {
                ch = static_cast<char>(ch - 'a' + 'A');
            }
        }
        if (mode == "CONSERVATIVE" || mode == "UNSET") {
            opts.estimateConservative = true;
        } else if (mode == "ECONOMICAL") {
            opts.estimateConservative = false;
        } else {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid estimate_mode parameter, must be one of UNSET, ECONOMICAL, CONSERVATIVE");
        }
    }

    return opts;
}

static void ThrowBumpFeeError(feebumper::Result res, const std::vector<std::string>& errors)
{
    const std::string msg = errors.empty() ? "Fee bump failed" : errors.front();
    switch (res) {
        case feebumper::Result::INVALID_ADDRESS_OR_KEY:
            throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, msg);
        case feebumper::Result::INVALID_REQUEST:
            throw JSONRPCError(RPC_INVALID_REQUEST, msg);
        case feebumper::Result::INVALID_PARAMETER:
            throw JSONRPCError(RPC_INVALID_PARAMETER, msg);
        case feebumper::Result::WALLET_ERROR:
            throw JSONRPCError(RPC_WALLET_ERROR, msg);
        case feebumper::Result::MISC_ERROR:
        case feebumper::Result::OK:
        default:
            throw JSONRPCError(RPC_MISC_ERROR, msg);
    }
}

static void PopulateBumpPSBTMetadata(CWallet* pwallet, PartiallySignedTransaction& psbt)
{
    AssertLockHeld(cs_main);
    AssertLockHeld(pwallet->cs_wallet);
    for (size_t i = 0; i < psbt.tx.vin.size(); ++i) {
        const COutPoint& prevout = psbt.tx.vin[i].prevout;
        CTxOut knownOut;
        bool haveKnownOut = false;
        bool haveWalletTx = false;
        CWalletTx walletTx;
        auto it = pwallet->mapWallet.find(prevout.hash);
        if (it != pwallet->mapWallet.end() && prevout.n < it->second.vout.size()) {
            walletTx = it->second;
            knownOut = walletTx.vout[prevout.n];
            haveKnownOut = true;
            haveWalletTx = true;
        } else if (pcoinsTip) {
            LOCK(mempool.cs);
            CCoinsViewMemPool viewMemPool(pcoinsTip, mempool);
            CCoinsViewCache view(&viewMemPool);
            const Coin& coin = view.AccessCoin(prevout);
            if (!coin.IsSpent()) {
                knownOut = coin.out;
                haveKnownOut = true;
            }
        }
        if (haveKnownOut) {
            const CScript& spk = knownOut.scriptPubKey;
            int witVer = 0;
            std::vector<unsigned char> witProg;
            const bool isWit = spk.IsWitnessProgram(witVer, witProg);
            const bool isTaproot = isWit && witVer == 1 && witProg.size() == 32;
            if (isTaproot) {
                psbt.inputs[i].witness_utxo = knownOut;
                psbt.inputs[i].has_witness_utxo = true;
            } else if (haveWalletTx) {
                psbt.inputs[i].non_witness_utxo = walletTx;
                psbt.inputs[i].has_non_witness_utxo = true;
            } else {
                CTransaction txPrev;
                uint256 hashBlock;
                if (GetTransaction(prevout.hash, txPrev, hashBlock, true) &&
                    txPrev.GetHash() == prevout.hash &&
                    prevout.n < txPrev.vout.size()) {
                    psbt.inputs[i].non_witness_utxo = txPrev;
                    psbt.inputs[i].has_non_witness_utxo = true;
                } else if (isWit) {
                    psbt.inputs[i].witness_utxo = knownOut;
                    psbt.inputs[i].has_witness_utxo = true;
                }
            }
            txnouttype utxoType = TX_NONSTANDARD;
            std::vector<std::vector<unsigned char>> vSolutions;
            if (Solver(knownOut.scriptPubKey, utxoType, vSolutions)) {
                if (utxoType == TX_SCRIPTHASH && vSolutions.size() == 1) {
                    CScript redeemScript;
                    if (pwallet->GetCScript(CScriptID(uint160(vSolutions[0])), redeemScript)) {
                        psbt.inputs[i].redeem_script = redeemScript;
                    }
                }
                txnouttype innerType = utxoType;
                std::vector<std::vector<unsigned char>> innerSol = vSolutions;
                if (utxoType == TX_SCRIPTHASH && !psbt.inputs[i].redeem_script.empty()) {
                    Solver(psbt.inputs[i].redeem_script, innerType, innerSol);
                }
                if (innerType == TX_WITNESS_V0_SCRIPTHASH && innerSol.size() == 1 && innerSol[0].size() == 32) {
                    CScript witnessScript;
                    if (pwallet->GetWitnessScript(uint256(innerSol[0]), witnessScript)) {
                        psbt.inputs[i].witness_script = witnessScript;
                    }
                }
            }
        }
    }
}

UniValue bumpfee(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "bumpfee \"txid\" ( options )\n"
            "\nBumps the fee of an opt-in-RBF or mempool-replaceable transaction txid, replacing it in the mempool and broadcasting the replacement.\n"
            + HelpRequiringPassphraseForRequest(request) + "\n"
            "\nArguments:\n"
            "1. txid              (string, required) The txid to be bumped\n"
            "2. options           (object, optional) Options object:\n"
            "   {\n"
            "     \"conf_target\": n,          (numeric, optional) Confirmation target (in blocks)\n"
            "     \"fee_rate\": n,             (numeric, optional) Fee rate in sat/vB (1 sat/vB = 1000 sat/kB)\n"
            "     \"feeRate\": n,              (numeric, optional) Fee rate in " + CURRENCY_UNIT + "/kB\n"
            "     \"replaceable\": bool,       (boolean, optional, default=true) Whether the new tx signals BIP-125 RBF\n"
            "     \"estimate_mode\": \"str\"   (string, optional, default=\"UNSET\") UNSET, ECONOMICAL, or CONSERVATIVE\n"
            "   }\n"
            "\nResult:\n"
            "{\n"
            "  \"txid\": \"value\",              (string) The id of the new transaction\n"
            "  \"origfee\": x.xxx,             (numeric) Fee of the replaced transaction\n"
            "  \"fee\": x.xxx,                 (numeric) Fee of the new transaction\n"
            "  \"errors\": [ \"str\", ... ]    (array) Errors encountered during processing\n"
            "}\n");

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    EnsurePrivateKeysEnabled(pwallet.get());
    EnsureWalletIsUnlocked(pwallet.get());
    RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VSTR)(UniValue::VOBJ), true);
    const uint256 txid = ParseHashV(request.params[0], "txid");
    const feebumper::BumpFeeOptions opts = ParseBumpFeeOptions(request);

    std::vector<std::string> errors;
    CAmount oldFee = 0;
    CAmount newFee = 0;
    CMutableTransaction mtx;
    feebumper::Result res = feebumper::CreateRateBumpTransaction(*pwallet, txid, opts, errors, oldFee, newFee, mtx);
    if (res != feebumper::Result::OK) {
        ThrowBumpFeeError(res, errors);
    }

    if (!feebumper::SignTransaction(*pwallet, mtx)) {
        throw JSONRPCError(RPC_WALLET_ERROR, "Unable to sign bumped transaction");
    }

    uint256 bumpedTxid;
    res = feebumper::CommitTransaction(*pwallet, txid, std::move(mtx), errors, bumpedTxid);
    if (res != feebumper::Result::OK) {
        ThrowBumpFeeError(res, errors);
    }

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("txid", bumpedTxid.GetHex());
    ret.pushKV("origfee", ValueFromAmount(oldFee));
    ret.pushKV("fee", ValueFromAmount(newFee));
    UniValue errsArr(UniValue::VARR);
    for (const std::string& e : errors) {
        errsArr.push_back(e);
    }
    ret.pushKV("errors", errsArr);
    return ret;
}

UniValue psbtbumpfee(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 2)
        throw std::runtime_error(
            "psbtbumpfee \"txid\" ( options )\n"
            "\nBumps the fee of a replaceable wallet transaction and returns an unsigned PSBT for signing/broadcasting.\n"
            "\nArguments:\n"
            "1. txid              (string, required) The txid to be bumped\n"
            "2. options           (object, optional) Same options as bumpfee (conf_target, fee_rate, feeRate, replaceable, estimate_mode)\n"
            "\nResult:\n"
            "{\n"
            "  \"psbt\": \"value\",              (string) The base64-encoded unsigned PSBT of the new transaction\n"
            "  \"origfee\": x.xxx,             (numeric) Fee of the replaced transaction\n"
            "  \"fee\": x.xxx,                 (numeric) Fee of the new transaction\n"
            "  \"errors\": [ \"str\", ... ]    (array) Errors encountered during processing\n"
            "}\n");

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VSTR)(UniValue::VOBJ), true);
    const uint256 txid = ParseHashV(request.params[0], "txid");
    const feebumper::BumpFeeOptions opts = ParseBumpFeeOptions(request);

    std::vector<std::string> errors;
    CAmount oldFee = 0;
    CAmount newFee = 0;
    CMutableTransaction mtx;
    feebumper::Result res = feebumper::CreateRateBumpTransaction(*pwallet, txid, opts, errors, oldFee, newFee, mtx);
    if (res != feebumper::Result::OK) {
        ThrowBumpFeeError(res, errors);
    }

    PartiallySignedTransaction psbt(mtx);
    {
        LOCK2(cs_main, pwallet->cs_wallet);
        PopulateBumpPSBTMetadata(pwallet.get(), psbt);
    }

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("psbt", EncodeBase64PSBT(psbt));
    ret.pushKV("origfee", ValueFromAmount(oldFee));
    ret.pushKV("fee", ValueFromAmount(newFee));
    UniValue errsArr(UniValue::VARR);
    for (const std::string& e : errors) {
        errsArr.push_back(e);
    }
    ret.pushKV("errors", errsArr);
    return ret;
}

UniValue createwallet(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 1 || request.params.size() > 8)
        throw std::runtime_error(
            "createwallet \"wallet_name\" ( disable_private_keys blank \"passphrase\" avoid_reuse descriptors external_signer \"format\" )\n"
            "\nCreates and loads a new wallet.\n"
            "\nArguments:\n"
            "1. wallet_name            (string, required) The name for the new wallet.\n"
            "2. disable_private_keys   (boolean, optional, default=false) Disable the possibility of private keys (only watchonlys are possible in this wallet).\n"
            "3. blank                  (boolean, optional, default=false) Create a blank wallet without keys or HD seed.\n"
            "4. passphrase             (string, optional) Encrypt the wallet with this passphrase.\n"
            "5. avoid_reuse            (boolean, optional, default=false) Track address reuse.\n"
            "6. descriptors            (boolean, optional, default=false) Reserved for Faz 4.2 descriptor wallets.\n"
            "7. external_signer        (boolean, optional, default=false) Reserved for Faz 4.2 external signer wallets.\n"
            "8. format                 (string, optional, default=\"sqlite\") Wallet database format: \"sqlite\" or \"bdb\".\n"
            "\nResult:\n"
            "{\n"
            "  \"name\": \"<wallet_name>\", (string) The wallet name if created successfully.\n"
            "  \"warning\": \"<warning>\",  (string) Warning message if wallet was not loaded cleanly.\n"
            "  \"format\": \"<format>\"     (string) The wallet database backend (\"sqlite\" or \"bdb\").\n"
            "}\n"
            "\nExamples:\n" +
            HelpExampleCli("createwallet", "\"testwallet\"") + HelpExampleRpc("createwallet", "\"testwallet\""));

    RPCTypeCheck(request.params, {
        UniValue::VSTR, UniValue::VBOOL, UniValue::VBOOL, UniValue::VSTR,
        UniValue::VBOOL, UniValue::VBOOL, UniValue::VBOOL, UniValue::VSTR
    }, true);

    const std::string wallet_name = request.params[0].get_str();
    const bool disable_private_keys = (request.params.size() > 1 && !request.params[1].isNull()) ? request.params[1].get_bool() : false;
    const bool blank = (request.params.size() > 2 && !request.params[2].isNull()) ? request.params[2].get_bool() : false;

    SecureString passphrase;
    if (request.params.size() > 3 && !request.params[3].isNull()) {
        const std::string& rawPass = request.params[3].get_str();
        passphrase.assign(rawPass.data(), rawPass.size());
    }

    const bool avoid_reuse = (request.params.size() > 4 && !request.params[4].isNull()) ? request.params[4].get_bool() : false;
    const bool descriptors = (request.params.size() > 5 && !request.params[5].isNull()) ? request.params[5].get_bool() : false;
    const bool external_signer = (request.params.size() > 6 && !request.params[6].isNull()) ? request.params[6].get_bool() : false;

    WalletDBBackend backend = WalletDBBackend::SQLITE;
    if (request.params.size() > 7 && !request.params[7].isNull()) {
        const std::string fmt = request.params[7].get_str();
        if (fmt == "sqlite") {
            backend = WalletDBBackend::SQLITE;
        } else if (fmt == "bdb") {
            backend = WalletDBBackend::BDB;
        } else {
            throw JSONRPCError(RPC_INVALID_PARAMETER, strprintf("Unknown wallet format '%s' (expected 'sqlite' or 'bdb')", fmt));
        }
    }

    std::string warning;
    std::string err;
    int rpcErrCode = RPC_WALLET_ERROR;
    std::shared_ptr<CWallet> pwallet = g_wallet_manager.CreateWallet(
        wallet_name, disable_private_keys, blank, passphrase, avoid_reuse, descriptors, external_signer,
        backend, warning, err, rpcErrCode);
    passphrase.clear();

    if (!pwallet) {
        throw JSONRPCError(rpcErrCode, err);
    }

    UniValue obj(UniValue::VOBJ);
    obj.pushKV("name", pwallet->GetName());
    obj.pushKV("warning", warning);
    obj.pushKV("format", pwallet->GetDBFormatName());
    return obj;
}

UniValue loadwallet(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "loadwallet \"filename\"\n"
            "\nLoads a wallet from a wallet file or directory.\n"
            "\nArguments:\n"
            "1. filename    (string, required) The wallet directory or filename.\n"
            "\nResult:\n"
            "{\n"
            "  \"name\": \"<wallet_name>\", (string) The wallet name if loaded successfully.\n"
            "  \"warning\": \"<warning>\",  (string) Warning message if wallet was not loaded cleanly.\n"
            "  \"format\": \"<format>\"     (string) The wallet database backend (\"sqlite\" or \"bdb\").\n"
            "}\n"
            "\nExamples:\n" +
            HelpExampleCli("loadwallet", "\"testwallet\"") + HelpExampleRpc("loadwallet", "\"testwallet\""));

    RPCTypeCheck(request.params, {UniValue::VSTR});

    std::string warning;
    std::string err;
    int rpcErrCode = RPC_WALLET_ERROR;
    std::shared_ptr<CWallet> pwallet = g_wallet_manager.LoadWallet(request.params[0].get_str(), warning, err, rpcErrCode);
    if (!pwallet) {
        throw JSONRPCError(rpcErrCode, err);
    }

    UniValue obj(UniValue::VOBJ);
    obj.pushKV("name", pwallet->GetName());
    obj.pushKV("warning", warning);
    obj.pushKV("format", pwallet->GetDBFormatName());
    return obj;
}

UniValue unloadwallet(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 1)
        throw std::runtime_error(
            "unloadwallet ( \"wallet_name\" )\n"
            "\nUnloads the wallet referenced by the request endpoint otherwise unloads the wallet specified in the argument.\n"
            "\nArguments:\n"
            "1. wallet_name    (string, optional) The name of the wallet to unload.\n"
            "\nResult:\n"
            "{\n"
            "  \"warning\": \"<warning>\"    (string) Warning message if wallet was not unloaded cleanly.\n"
            "}\n"
            "\nExamples:\n" +
            HelpExampleCli("unloadwallet", "\"wallet_name\"") + HelpExampleRpc("unloadwallet", "\"wallet_name\""));

    RPCTypeCheck(request.params, {UniValue::VSTR}, true);

    std::string uri_name;
    const bool has_uri = GetWalletNameFromJSONRPCRequest(request, uri_name);
    const bool has_param = (request.params.size() > 0 && !request.params[0].isNull());
    if (has_uri && has_param) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Either the RPC endpoint wallet or the wallet name parameter must be provided, not both");
    }

    std::string wallet_name;
    if (has_param) {
        wallet_name = request.params[0].get_str();
    } else if (has_uri) {
        wallet_name = uri_name;
    } else {
        std::vector<std::shared_ptr<CWallet>> loaded = g_wallet_manager.GetWallets();
        if (loaded.size() > 1) {
            throw JSONRPCError(RPC_WALLET_NOT_SPECIFIED,
                "Wallet file not specified (must request wallet RPC through /wallet/<filename> uri-path or specify wallet_name).");
        }
        if (loaded.empty()) {
            throw JSONRPCError(RPC_WALLET_NOT_FOUND, "No wallet is loaded");
        }
        wallet_name = loaded[0]->GetName();
    }

    std::string warning;
    std::string err;
    int rpcErrCode = RPC_WALLET_ERROR;
    if (!g_wallet_manager.UnloadWallet(wallet_name, warning, err, rpcErrCode)) {
        throw JSONRPCError(rpcErrCode, err);
    }

    UniValue obj(UniValue::VOBJ);
    obj.pushKV("warning", warning);
    return obj;
}

UniValue listwallets(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "listwallets\n"
            "\nReturns a list of currently loaded wallets.\n"
            "\nResult:\n"
            "[                    (json array of strings)\n"
            "  \"walletname\"       (string) the wallet name\n"
            "  ,...\n"
            "]\n"
            "\nExamples:\n" +
            HelpExampleCli("listwallets", "") + HelpExampleRpc("listwallets", ""));

    UniValue obj(UniValue::VARR);
    for (const std::string& name : g_wallet_manager.ListWallets()) {
        obj.push_back(name);
    }
    return obj;
}

UniValue listwalletdir(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 0)
        throw std::runtime_error(
            "listwalletdir\n"
            "\nReturns a list of wallets in the wallet directory.\n"
            "\nResult:\n"
            "{\n"
            "  \"wallets\": [\n"
            "    {\n"
            "      \"name\": \"<name>\"    (string) The wallet name\n"
            "    }\n"
            "  ]\n"
            "}\n"
            "\nExamples:\n" +
            HelpExampleCli("listwalletdir", "") + HelpExampleRpc("listwalletdir", ""));

    std::vector<std::string> wallets;
    std::string err;
    if (!g_wallet_manager.ListWalletDir(wallets, err)) {
        throw JSONRPCError(RPC_WALLET_ERROR, err);
    }

    UniValue arr(UniValue::VARR);
    for (const std::string& name : wallets) {
        UniValue entry(UniValue::VOBJ);
        entry.pushKV("name", name);
        arr.push_back(entry);
    }

    UniValue obj(UniValue::VOBJ);
    obj.pushKV("wallets", arr);
    return obj;
}

UniValue migratewallet(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 2)
        throw std::runtime_error(
            "migratewallet ( \"wallet_name\" \"passphrase\" )\n"
            "\nMigrates a legacy BDB wallet to the SQLite3 backend safely and losslessly.\n"
            "\nArguments:\n"
            "1. wallet_name    (string, optional) Name of the wallet to migrate (defaults to endpoint wallet or single loaded wallet).\n"
            "2. passphrase     (string, optional) Passphrase if the wallet is encrypted.\n"
            "\nResult:\n"
            "{\n"
            "  \"wallet_name\": \"<name>\",\n"
            "  \"backup_path\": \"<path>\",\n"
            "  \"format\": \"sqlite\",\n"
            "  \"records_migrated\": n,\n"
            "  \"sha256_verified\": true,\n"
            "  \"records_sha256\": \"<hex>\",\n"
            "  \"integrity_check\": \"ok\",\n"
            "  \"balance\": x.xxx,\n"
            "  \"txcount\": n,\n"
            "  \"keys_verified\": n,\n"
            "  \"bls_keys_verified\": n,\n"
            "  \"mnmeta_verified\": n\n"
            "}\n"
            "\nExamples:\n" +
            HelpExampleCli("migratewallet", "") + HelpExampleRpc("migratewallet", "\"wallet.dat\""));

    RPCTypeCheck(request.params, {UniValue::VSTR, UniValue::VSTR}, true);

    std::string wallet_name;
    if (request.params.size() > 0 && !request.params[0].isNull()) {
        wallet_name = request.params[0].get_str();
    } else {
        GetWalletNameFromJSONRPCRequest(request, wallet_name);
    }

    SecureString passphrase;
    if (request.params.size() > 1 && !request.params[1].isNull()) {
        const std::string& rawPass = request.params[1].get_str();
        passphrase.assign(rawPass.data(), rawPass.size());
    }

    UniValue result;
    std::string err;
    int rpcErrCode = RPC_WALLET_ERROR;
    const bool ok = g_wallet_manager.MigrateWallet(wallet_name, passphrase, result, err, rpcErrCode);
    passphrase.clear();

    if (!ok) {
        throw JSONRPCError(rpcErrCode, err);
    }
    return result;
}

extern UniValue dumpprivkey(const JSONRPCRequest& request); // in rpcdump.cpp
extern UniValue importprivkey(const JSONRPCRequest& request);
extern UniValue importaddress(const JSONRPCRequest& request);
extern UniValue importpubkey(const JSONRPCRequest& request);
extern UniValue dumpwallet(const JSONRPCRequest& request);
extern UniValue importwallet(const JSONRPCRequest& request);

UniValue importdescriptors(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "importdescriptors \"requests\"\n"
            "\nImport descriptors into a descriptor wallet.\n"
            + HelpRequiringPassphraseForRequest(request) + "\n"
            "\nArguments:\n"
            "1. requests     (array, required) Data to be imported\n"
            "   [\n"
            "     {\n"
            "       \"desc\": \"str\",            (string, required) Descriptor to import\n"
            "       \"active\": bool,             (boolean, optional, default=false) Set descriptor to be used to generate new addresses\n"
            "       \"range\": n or [begin, end], (numeric or array, optional) If ranged descriptor, derivation index range (default=[0, 1000])\n"
            "       \"next_index\": n,            (numeric, optional) Starting index for address derivation\n"
            "       \"timestamp\": \"now\" or n,  (integer/string, optional) Creation time (UNIX epoch or \"now\")\n"
            "       \"internal\": bool,           (boolean, optional, default=false) True if matching change outputs\n"
            "       \"label\": \"str\"            (string, optional, default=\"\") Label for non-internal imported addresses\n"
            "     }, ...\n"
            "   ]\n"
            "\nResult:\n"
            "[\n"
            "  {\n"
            "    \"success\": true|false,\n"
            "    \"warnings\": [ \"str\", ... ],\n"
            "    \"error\": { \"code\": n, \"message\": \"str\" }\n"
            "  }, ...\n"
            "]\n");

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    if (!pwallet->IsWalletFlagSet(WALLET_FLAG_DESCRIPTORS)) {
        throw JSONRPCError(RPC_WALLET_ERROR, "importdescriptors is only available for descriptor wallets");
    }

    RPCTypeCheck(request.params, boost::assign::list_of(UniValue::VARR));
    const UniValue& requests = request.params[0];

    LOCK2(cs_main, pwallet->cs_wallet);
    UniValue response(UniValue::VARR);
    for (size_t i = 0; i < requests.size(); ++i) {
        UniValue res(UniValue::VOBJ);
        const UniValue& item = requests[i];
        if (!item.isObject() || !item.exists("desc") || !item["desc"].isStr()) {
            res.pushKV("success", false);
            UniValue err(UniValue::VOBJ);
            err.pushKV("code", static_cast<int>(RPC_INVALID_PARAMETER));
            err.pushKV("message", "Missing or invalid 'desc' string field");
            res.pushKV("error", err);
            response.push_back(res);
            continue;
        }

        const std::string descStr = item["desc"].get_str();
        const bool active = item.exists("active") ? item["active"].get_bool() : false;
        const bool internal = item.exists("internal") ? item["internal"].get_bool() : false;
        const std::string label = item.exists("label") ? item["label"].get_str() : "";
        int32_t rangeStart = 0;
        int32_t rangeEnd = 1000;
        bool badParams = false;
        std::string paramErr;
        if (item.exists("range") && !item["range"].isNull()) {
            const UniValue& rv = item["range"];
            if (rv.isNum()) {
                int64_t end64 = rv.get_int64();
                if (end64 < 0 || end64 > 10000) {
                    badParams = true;
                    paramErr = "range must be between 0 and 10000";
                } else {
                    rangeEnd = static_cast<int32_t>(end64);
                }
            } else if (rv.isArray() && rv.size() == 2 && rv[0].isNum() && rv[1].isNum()) {
                int64_t s64 = rv[0].get_int64();
                int64_t e64 = rv[1].get_int64();
                if (s64 < 0 || e64 < s64 || e64 > static_cast<int64_t>(std::numeric_limits<int32_t>::max()) || (e64 - s64) > 10000) {
                    badParams = true;
                    paramErr = "Invalid range [start, end]";
                } else {
                    rangeStart = static_cast<int32_t>(s64);
                    rangeEnd = static_cast<int32_t>(e64);
                }
            } else {
                badParams = true;
                paramErr = "range must be non-negative integer or [start, end] array";
            }
        }
        int32_t nextIndex = rangeStart;
        if (!badParams && item.exists("next_index") && !item["next_index"].isNull()) {
            if (!item["next_index"].isNum()) {
                badParams = true;
                paramErr = "next_index must be numeric";
            } else {
                int64_t ni64 = item["next_index"].get_int64();
                if (ni64 < rangeStart || ni64 > rangeEnd) {
                    badParams = true;
                    paramErr = "next_index out of range";
                } else {
                    nextIndex = static_cast<int32_t>(ni64);
                }
            }
        }
        uint64_t creationTime = static_cast<uint64_t>(GetTime());
        if (!badParams && item.exists("timestamp") && !item["timestamp"].isNull()) {
            if (item["timestamp"].isStr() && item["timestamp"].get_str() == "now") {
                creationTime = static_cast<uint64_t>(GetTime());
            } else if (item["timestamp"].isNum() && item["timestamp"].get_int64() >= 0) {
                creationTime = static_cast<uint64_t>(item["timestamp"].get_int64());
            } else {
                badParams = true;
                paramErr = "timestamp must be non-negative integer or \"now\"";
            }
        }
        if (internal && !label.empty()) {
            badParams = true;
            paramErr = "Internal descriptors should not have a label";
        }
        if (badParams) {
            res.pushKV("success", false);
            UniValue err(UniValue::VOBJ);
            err.pushKV("code", static_cast<int>(RPC_INVALID_PARAMETER));
            err.pushKV("message", paramErr);
            res.pushKV("error", err);
            response.push_back(res);
            continue;
        }

        std::vector<std::string> warnings;
        std::string errMsg;
        const bool ok = pwallet->ImportDescriptorRecord(
            descStr, active, rangeStart, rangeEnd, nextIndex, creationTime, internal, label, warnings, errMsg);
        res.pushKV("success", ok);
        if (!warnings.empty()) {
            UniValue warnArr(UniValue::VARR);
            for (const auto& w : warnings) warnArr.push_back(w);
            res.pushKV("warnings", warnArr);
        }
        if (!ok) {
            UniValue err(UniValue::VOBJ);
            err.pushKV("code", static_cast<int>(RPC_WALLET_ERROR));
            err.pushKV("message", errMsg);
            res.pushKV("error", err);
        }
        response.push_back(res);
    }
    return response;
}

UniValue listdescriptors(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 1)
        throw std::runtime_error(
            "listdescriptors ( private )\n"
            "\nList descriptors imported into a descriptor-enabled wallet.\n"
            + HelpRequiringPassphraseForRequest(request) + "\n"
            "\nArguments:\n"
            "1. private    (boolean, optional, default=false) Show private descriptors\n"
            "\nResult:\n"
            "{\n"
            "  \"wallet_name\": \"name\",\n"
            "  \"descriptors\": [\n"
            "    {\n"
            "      \"desc\": \"str\",\n"
            "      \"timestamp\": n,\n"
            "      \"active\": true|false,\n"
            "      \"internal\": true|false,\n"
            "      \"range\": [ start, end ],\n"
            "      \"next\": n\n"
            "    }, ...\n"
            "  ]\n"
            "}\n");

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    if (!pwallet->IsWalletFlagSet(WALLET_FLAG_DESCRIPTORS)) {
        throw JSONRPCError(RPC_WALLET_ERROR, "listdescriptors is only available for descriptor wallets");
    }

    const bool showPrivate = (request.params.size() > 0 && !request.params[0].isNull()) ? request.params[0].get_bool() : false;
    if (showPrivate) {
        EnsurePrivateKeysEnabled(pwallet.get());
        EnsureWalletIsUnlocked(pwallet.get());
    }

    LOCK(pwallet->cs_wallet);
    UniValue descriptorsArr(UniValue::VARR);
    for (const auto& kv : pwallet->mapDescriptors) {
        const WalletDescriptorRecord& rec = kv.second;
        UniValue entry(UniValue::VOBJ);
        std::string descStr = rec.descriptor;
        bool isRange = false;
        std::string err;
        auto parsed = ParseDescriptor(rec.descriptor, err, false);
        if (parsed) {
            isRange = parsed->IsRange();
            if (showPrivate) {
                std::vector<CExtKey> extKeys;
                (void)pwallet->GetDescriptorExtKeys(kv.first, extKeys);
                std::string privStr;
                if (parsed->ToPrivateString(*pwallet, privStr, extKeys.empty() ? nullptr : &extKeys)) {
                    descStr = privStr;
                }
            }
        }
        entry.pushKV("desc", descStr);
        entry.pushKV("timestamp", static_cast<int64_t>(rec.creation_time));
        entry.pushKV("active", rec.active);
        entry.pushKV("internal", rec.internal);
        if (isRange) {
            UniValue rng(UniValue::VARR);
            rng.push_back(static_cast<int64_t>(rec.range_start));
            rng.push_back(static_cast<int64_t>(rec.range_end));
            entry.pushKV("range", rng);
            entry.pushKV("next", static_cast<int64_t>(rec.next_index));
        }
        descriptorsArr.push_back(entry);
    }

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("wallet_name", pwallet->GetName());
    ret.pushKV("descriptors", descriptorsArr);
    return ret;
}

UniValue walletdisplayaddress(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() != 1)
        throw std::runtime_error(
            "walletdisplayaddress \"address\"\n"
            "\nDisplay address on an external signer for verification.\n"
            "\nArguments:\n"
            "1. address    (string, required) KRISTA address to display\n"
            "\nResult:\n"
            "{\n"
            "  \"address\": \"addr\"    (string) The address as confirmed by the signer\n"
            "}\n");

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    if (!pwallet->IsWalletFlagSet(WALLET_FLAG_EXTERNAL_SIGNER)) {
        throw JSONRPCError(RPC_WALLET_ERROR, "walletdisplayaddress is only enabled for external signer wallets");
    }
    const std::string signerCmd = GetArg("-signer", "");
    if (signerCmd.empty()) {
        throw JSONRPCError(RPC_WALLET_ERROR, "External signer command (-signer) is not configured");
    }

    const std::string addrStr = request.params[0].get_str();
    const CTxDestination dest = DecodeDestination(addrStr);
    if (!IsValidDestination(dest)) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, "Invalid KRISTA address");
    }
    const CScript targetScript = GetScriptForDestination(dest);

    std::string concreteDesc;
    std::string expectedFp;
    if (!pwallet->FindDescriptorForScript(targetScript, concreteDesc, expectedFp)) {
        throw JSONRPCError(RPC_WALLET_ERROR, "Address does not belong to any descriptor in this wallet");
    }

    std::vector<ExternalSigner> signers;
    std::string err;
    if (!ExternalSigner::Enumerate(signerCmd, signers, ExternalSigner::NetworkChainName(), err) || signers.empty()) {
        throw JSONRPCError(RPC_WALLET_ERROR, err.empty() ? "No connected external signer found" : err);
    }
    const ExternalSigner* chosen = nullptr;
    for (const ExternalSigner& s : signers) {
        if (expectedFp.empty() || s.m_fingerprint == expectedFp) {
            chosen = &s;
            break;
        }
    }
    if (!chosen) {
        throw JSONRPCError(RPC_WALLET_ERROR, "Connected external signer fingerprint does not match descriptor origin");
    }

    UniValue displayRes;
    if (!chosen->DisplayAddress(concreteDesc, displayRes, err)) {
        throw JSONRPCError(RPC_WALLET_ERROR, err.empty() ? "External signer failed displaying address" : err);
    }
    if (!displayRes.isObject() || !displayRes.exists("address") || !displayRes["address"].isStr()) {
        throw JSONRPCError(RPC_WALLET_ERROR, "External signer returned malformed displayaddress response");
    }
    const std::string returnedAddr = displayRes["address"].get_str();
    if (returnedAddr != addrStr) {
        throw JSONRPCError(RPC_WALLET_ERROR, strprintf("Address returned by signer (%s) does not match requested address (%s)", returnedAddr, addrStr));
    }

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("address", returnedAddr);
    return ret;
}

UniValue getsilentpaymentaddress(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 2)
        throw std::runtime_error(
            "getsilentpaymentaddress ( label_index \"label_name\" )\n"
            "\nReturn this wallet's static BIP-352 Silent Payment address, optionally derived for a label index.\n"
            "\nArguments:\n"
            "1. label_index     (numeric, optional) Optional label index (>=1 for labeled addresses; 0 is reserved for internal wallet change).\n"
            "2. \"label_name\"  (string, optional) Optional local label name associated with label_index.\n"
            "\nResult:\n"
            "{\n"
            "  \"address\": \"ktsp1q...\",\n"
            "  \"hrp\": \"ktsp\",\n"
            "  \"version\": 0,\n"
            "  \"scan_pubkey\": \"hex\",\n"
            "  \"spend_pubkey\": \"hex\",\n"
            "  \"labeled\": true|false\n"
            "}\n"
            "\nExamples:\n" +
            HelpExampleCli("getsilentpaymentaddress", "") +
            HelpExampleCli("getsilentpaymentaddress", "1 \"donations\""));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);
    EnsurePrivateKeysEnabled(pwallet.get());

    bool useLabel = false;
    uint32_t labelIndex = 0;
    std::string labelName;
    if (request.params.size() > 0 && !request.params[0].isNull()) {
        const int64_t idx64 = request.params[0].get_int64();
        if (idx64 < 1 || idx64 > 0xFFFFFFFFLL) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "label_index must be a uint32 >= 1 (0 is reserved for internal wallet change)");
        }
        useLabel = true;
        labelIndex = static_cast<uint32_t>(idx64);
    }
    if (request.params.size() > 1 && !request.params[1].isNull()) {
        labelName = request.params[1].get_str();
        if (!useLabel) {
            throw JSONRPCError(RPC_INVALID_PARAMETER, "label_index is required when providing label_name");
        }
    }

    if (!pwallet->IsSilentPaymentsEnabled() || useLabel) {
        EnsureWalletIsUnlocked(pwallet.get());
    }

    std::string addrStr, err;
    silentpayments::SilentPaymentAddress parsed;
    if (!pwallet->GetSilentPaymentAddress(useLabel, labelIndex, labelName, addrStr, parsed, err)) {
        throw JSONRPCError(RPC_WALLET_ERROR, err.empty() ? "Failed to get Silent Payment address" : err);
    }

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("address", addrStr);
    ret.pushKV("hrp", Params().SilentPaymentHRP());
    ret.pushKV("version", static_cast<int>(parsed.version));
    ret.pushKV("scan_pubkey", HexStr(parsed.scanPubKey));
    ret.pushKV("spend_pubkey", HexStr(parsed.spendPubKey));
    ret.pushKV("labeled", useLabel);
    if (useLabel) {
        ret.pushKV("label_index", static_cast<uint64_t>(labelIndex));
        auto itLbl = pwallet->mapSPLabels.find(labelIndex);
        ret.pushKV("label", itLbl != pwallet->mapSPLabels.end() ? itLbl->second : labelName);
    }
    return ret;
}

UniValue sendsilentpayment(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() < 2 || request.params.size() > 5)
        throw std::runtime_error(
            "sendsilentpayment \"sp_address\" amount ( \"comment\" \"comment_to\" subtractfeefromamount )\n"
            "\nDerive a fresh BIP-352 Taproot output for the Silent Payment recipient and send funds.\n" +
            HelpRequiringPassphraseForRequest(request) + "\n"
            "\nArguments:\n"
            "1. \"sp_address\"           (string, required) Recipient BIP-352 Silent Payment address.\n"
            "2. amount                   (numeric, required) Amount in KRISTA to send.\n"
            "3. \"comment\"              (string, optional) Local wallet comment.\n"
            "4. \"comment_to\"           (string, optional) Local recipient description.\n"
            "5. subtractfeefromamount    (boolean, optional, default=false) Deduct fee from the sent amount.\n"
            "\nResult:\n"
            "{\n"
            "  \"txid\": \"hex\",\n"
            "  \"output_address\": \"kt1p...\",\n"
            "  \"output_script\": \"hex\",\n"
            "  \"amount\": x.xxxxxxxx,\n"
            "  \"fee\": x.xxxxxxxx\n"
            "}\n"
            "\nExamples:\n" +
            HelpExampleCli("sendsilentpayment", "\"ktsp1q...\" 1.5"));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);
    EnsurePrivateKeysEnabled(pwallet.get());

    const std::string addrStr = request.params[0].get_str();
    silentpayments::SilentPaymentAddress recipientAddr;
    std::string decodeErr;
    if (!silentpayments::DecodeSilentPaymentAddress(addrStr, Params().SilentPaymentHRP(), recipientAddr, decodeErr)) {
        throw JSONRPCError(RPC_INVALID_ADDRESS_OR_KEY, decodeErr);
    }

    const CAmount nAmount = AmountFromValue(request.params[1]);
    if (nAmount <= 0) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, "Invalid amount");
    }

    std::string comment, commentTo;
    if (request.params.size() > 2 && !request.params[2].isNull()) {
        comment = request.params[2].get_str();
    }
    if (request.params.size() > 3 && !request.params[3].isNull()) {
        commentTo = request.params[3].get_str();
    }
    bool fSubtractFee = false;
    if (request.params.size() > 4 && !request.params[4].isNull()) {
        fSubtractFee = request.params[4].get_bool();
    }

    EnsureWalletIsUnlocked(pwallet.get());

    CWalletTx wtxNew;
    CScript derivedScript;
    CAmount nFee = 0;
    std::string err;
    if (!pwallet->SendSilentPayment(recipientAddr, nAmount, fSubtractFee, comment, commentTo,
                                    g_connman.get(), wtxNew, derivedScript, nFee, err)) {
        throw JSONRPCError(RPC_WALLET_ERROR, err.empty() ? "SendSilentPayment failed" : err);
    }

    CTxDestination outDest;
    std::string outAddr;
    if (ExtractDestination(derivedScript, outDest)) {
        outAddr = EncodeDestination(outDest);
    }
    CAmount sentOutAmount = fSubtractFee ? (nAmount - nFee) : nAmount;
    for (const CTxOut& txout : wtxNew.vout) {
        if (txout.scriptPubKey == derivedScript) {
            sentOutAmount = txout.nValue;
            break;
        }
    }

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("txid", wtxNew.GetHash().GetHex());
    ret.pushKV("output_address", outAddr);
    ret.pushKV("output_script", HexStr(derivedScript.begin(), derivedScript.end()));
    ret.pushKV("amount", ValueFromAmount(sentOutAmount));
    ret.pushKV("fee", ValueFromAmount(nFee));
    return ret;
}

UniValue scansilentpayments(const JSONRPCRequest& request)
{
    if (request.fHelp || request.params.size() > 2)
        throw std::runtime_error(
            "scansilentpayments ( start_height stop_height )\n"
            "\nScan historical blockchain blocks and undo data for incoming BIP-352 Silent Payments.\n" +
            HelpRequiringPassphraseForRequest(request) + "\n"
            "\nArguments:\n"
            "1. start_height  (numeric, optional) Starting block height (defaults to wallet SP birthday or 0).\n"
            "2. stop_height   (numeric, optional) Ending block height (defaults to current chain tip).\n"
            "\nResult:\n"
            "{\n"
            "  \"start_height\": n,\n"
            "  \"stop_height\": n,\n"
            "  \"blocks_scanned\": n,\n"
            "  \"blocks_skipped_pruned\": n,\n"
            "  \"txs_scanned\": n,\n"
            "  \"outputs_found\": n,\n"
            "  \"total_amount\": x.xxxxxxxx\n"
            "}\n"
            "\nExamples:\n" +
            HelpExampleCli("scansilentpayments", "") +
            HelpExampleCli("scansilentpayments", "1 500"));

    std::shared_ptr<CWallet> pwallet = GetWalletForJSONRPCRequest(request);
    LOCK2(cs_main, pwallet->cs_wallet);
    EnsurePrivateKeysEnabled(pwallet.get());
    EnsureWalletIsUnlocked(pwallet.get());

    const int tipHeight = chainActive.Height();
    int startHeight = pwallet->IsSilentPaymentsEnabled() ? pwallet->m_sp_meta.birthdayHeight : 0;
    int stopHeight = std::max(0, tipHeight);
    if (request.params.size() > 0 && !request.params[0].isNull()) {
        startHeight = request.params[0].get_int();
    }
    if (request.params.size() > 1 && !request.params[1].isNull()) {
        stopHeight = request.params[1].get_int();
    }

    CWallet::SilentPaymentScanResult res;
    std::string err;
    if (!pwallet->ScanBlockRangeForSilentPayments(startHeight, stopHeight, res, err)) {
        throw JSONRPCError(RPC_INVALID_PARAMETER, err.empty() ? "scansilentpayments failed" : err);
    }

    UniValue ret(UniValue::VOBJ);
    ret.pushKV("start_height", res.startHeight);
    ret.pushKV("stop_height", res.stopHeight);
    ret.pushKV("blocks_scanned", res.blocksScanned);
    ret.pushKV("blocks_skipped_pruned", res.blocksSkippedPruned);
    ret.pushKV("txs_scanned", res.txsScanned);
    ret.pushKV("outputs_found", res.outputsFound);
    ret.pushKV("total_amount", ValueFromAmount(res.totalAmount));
    return ret;
}

const CRPCCommand vWalletRPCCommands[] =
{       //  category              name                        actor (function)           okSafeMode
        //  --------------------- ------------------------    -----------------------    ----------
        //{ "rawtransactions",    "fundrawtransaction",       &fundrawtransaction,       false },
        {"wallet",              "autocombinerewards",       &autocombinerewards,       false },
        {"wallet",              "abandontransaction",       &abandontransaction,       false },
        { "wallet",             "addmultisigaddress",       &addmultisigaddress,       true  },
        { "wallet",             "addwitnessaddress",        &addwitnessaddress,        true  },
        { "wallet",             "backupwallet",             &backupwallet,             true  },
        { "wallet",             "createwallet",             &createwallet,             true  },
        { "wallet",             "dumpprivkey",              &dumpprivkey,              true  },
        { "wallet",             "dumpwallet",               &dumpwallet,               true  },
        { "wallet",             "encryptwallet",            &encryptwallet,            true  },
        { "wallet",             "getbalance",               &getbalance,               false },
        { "wallet",             "upgradewallet",            &upgradewallet,            true  },
        { "wallet",             "sethdseed",                &sethdseed,                true  },
        { "wallet",             "getnewaddress",            &getnewaddress,            true  },
        { "wallet",             "getrawchangeaddress",      &getrawchangeaddress,      true  },
        { "wallet",             "getreceivedbyaddress",     &getreceivedbyaddress,     false },
        { "wallet",             "gettransaction",           &gettransaction,           false },
        { "wallet",             "getstakesplitthreshold",   &getstakesplitthreshold,   false },
        { "wallet",             "getunconfirmedbalance",    &getunconfirmedbalance,    false },
        { "wallet",             "getwalletaccruedrewards",  &getwalletaccruedrewards,  false },
        { "wallet",             "getwalletinfo",            &getwalletinfo,            false },
        { "wallet",             "importprivkey",            &importprivkey,            true  },
        { "wallet",             "importwallet",             &importwallet,             true  },
        { "wallet",             "importaddress",            &importaddress,            true  },
        { "wallet",             "importpubkey",             &importpubkey,             true  },
        { "wallet",             "importdescriptors",        &importdescriptors,        true  },
        { "wallet",             "keypoolrefill",            &keypoolrefill,            true  },
        { "wallet",             "listdescriptors",          &listdescriptors,          true  },
        { "wallet",             "listaddressgroupings",     &listaddressgroupings,     false },
        { "wallet",             "listlockunspent",          &listlockunspent,          false },
        { "wallet",             "listreceivedbyaddress",    &listreceivedbyaddress,    false },
        { "wallet",             "listsinceblock",           &listsinceblock,           false },
        { "wallet",             "listtransactions",         &listtransactions,         false },
        { "wallet",             "listunspent",              &listunspent,              false },
        { "wallet",             "listwalletdir",            &listwalletdir,            true  },
        { "wallet",             "listwallets",              &listwallets,              true  },
        { "wallet",             "loadwallet",               &loadwallet,               true  },
        { "wallet",             "lockunspent",              &lockunspent,              true  },
        { "wallet",             "migratewallet",            &migratewallet,            true  },
        { "wallet",             "sendmany",                 &sendmany,                 false },
        { "wallet",             "sendtoaddress",            &sendtoaddress,            false },
        { "wallet",             "settxfee",                 &settxfee,                 true  },
        { "wallet",             "getsilentpaymentaddress",  &getsilentpaymentaddress,  true  },
        { "wallet",             "sendsilentpayment",        &sendsilentpayment,        false },
        { "wallet",             "scansilentpayments",       &scansilentpayments,       true  },
        { "wallet",             "setstakesplitthreshold",   &setstakesplitthreshold,   false },
        { "wallet",             "signmessage",              &signmessage,              true  },
        { "wallet",             "unloadwallet",             &unloadwallet,             true  },
        { "wallet",             "walletlock",               &walletlock,               true  },
        { "wallet",             "walletpassphrasechange",   &walletpassphrasechange,   true  },
        { "wallet",             "walletpassphrase",         &walletpassphrase,         true  },
        { "wallet",             "walletdisplayaddress",     &walletdisplayaddress,     true  },

        /** Account functions (deprecated) */
        { "wallet",             "getaccountaddress",        &getaccountaddress,        true  },
        { "wallet",             "getaccount",               &getaccount,               true  },
        { "wallet",             "getaddressesbyaccount",    &getaddressesbyaccount,    true  },
        { "wallet",             "getreceivedbyaccount",     &getreceivedbylabel,       false },
        { "wallet",             "listaccounts",             &listaccounts,             false },
        { "wallet",             "listreceivedbyaccount",    &listreceivedbylabel,      false },
        { "wallet",             "sendfrom",                 &sendfrom,                 false },
        { "wallet",             "setaccount",               &setlabel,                 true  },
        { "wallet",             "move",                     &movecmd,                  false },

        /** Label functions (to replace non-balance account functions) */
        { "wallet",             "getaddressesbylabel",      &getaddressesbylabel,      true  },
        { "wallet",             "getreceivedbylabel",       &getreceivedbylabel,       false },
        { "wallet",             "listlabels",               &listlabels,               false },
        { "wallet",             "listreceivedbylabel",      &listreceivedbylabel,      false },
        { "wallet",             "setlabel",                 &setlabel,                 true  },
        { "wallet",             "walletprocesspsbt",        &walletprocesspsbt,        false },
        { "wallet",             "bumpfee",                  &bumpfee,                  false },
        { "wallet",             "psbtbumpfee",              &psbtbumpfee,              false },

};

void walletRegisterRPCCommands()
{
    unsigned int vcidx;
    for (vcidx = 0; vcidx < ARRAYLEN(vWalletRPCCommands); vcidx++)
    {
        const CRPCCommand *pcmd;

        pcmd = &vWalletRPCCommands[vcidx];
        tableRPC.appendCommand(pcmd->name, pcmd);
    }
}
