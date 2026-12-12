// Copyright (c) 2020-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef KRISTATECH_EXTERNAL_SIGNER_H
#define KRISTATECH_EXTERNAL_SIGNER_H

#include "psbt.h"

#include <univalue.h>

#include <string>
#include <vector>

/**
 * Interface for shell-free communication with HWI-compatible external hardware signers (-signer=<cmd>).
 */
class ExternalSigner
{
public:
    std::string m_command;
    std::string m_fingerprint;
    std::string m_name;
    std::string m_chain;

    ExternalSigner() = default;
    ExternalSigner(std::string command, std::string fingerprint, std::string name, std::string chain);

    /** Return canonical chain selector string ("main", "test", or "regtest") for HWI. */
    static std::string NetworkChainName();

    /** Validate and split a -signer command line without invoking a shell. */
    static bool ParseCommandArgv(const std::string& command,
                                 std::vector<std::string>& argvOut,
                                 std::string& error);

    /** Enumerate connected external signers via `<cmd> --chain <chain> enumerate`. */
    static bool Enumerate(const std::string& command,
                          std::vector<ExternalSigner>& signers,
                          const std::string& chain,
                          std::string& error);

    /** Query descriptors via `<cmd> --fingerprint <fp> --chain <chain> getdescriptors --account <n>`. */
    bool GetDescriptors(int account, UniValue& result, std::string& error) const;

    /** Request on-device address confirmation via `<cmd> --fingerprint <fp> --chain <chain> displayaddress --desc <d>`. */
    bool DisplayAddress(const std::string& descriptor, UniValue& result, std::string& error) const;

    /** Sign PSBT via `<cmd> --fingerprint <fp> --chain <chain> signtx <psbt>`, verifying tx immutability. */
    bool SignTransaction(PartiallySignedTransaction& psbt, std::string& error) const;
};

#endif // KRISTATECH_EXTERNAL_SIGNER_H
