// Copyright (c) 2014-2015 The Dash developers
// Copyright (c) 2015-2019 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef SRC_ACTIVEMASTERNODECONFIG_H_
#define SRC_ACTIVEMASTERNODECONFIG_H_

#include "support/cleanse.h"

#include <string>
#include <vector>

class CActiveMasternodeConfig;
extern CActiveMasternodeConfig activeMasternodeConfig;

class CActiveMasternodeConfig
{
public:
    class CActiveMasternodeEntry
    {
    public:
        std::string strAlias{""};
        std::string strMasterNodePrivKey{""};
        std::string strMasterNodeBLSPrivKey{""};

        CActiveMasternodeEntry(const std::string& strAliasIn, const std::string& strMasterNodePrivKeyIn, const std::string& strMasterNodeBLSPrivKeyIn = "")
            : strAlias(strAliasIn), strMasterNodePrivKey(strMasterNodePrivKeyIn), strMasterNodeBLSPrivKey(strMasterNodeBLSPrivKeyIn)
        {
        }
        CActiveMasternodeEntry(const CActiveMasternodeEntry&) = default;
        CActiveMasternodeEntry& operator=(const CActiveMasternodeEntry&) = default;
        CActiveMasternodeEntry(CActiveMasternodeEntry&&) = default;
        CActiveMasternodeEntry& operator=(CActiveMasternodeEntry&&) = default;
        ~CActiveMasternodeEntry()
        {
            if (!strMasterNodePrivKey.empty()) {
                memory_cleanse(&strMasterNodePrivKey[0], strMasterNodePrivKey.size());
            }
            if (!strMasterNodeBLSPrivKey.empty()) {
                memory_cleanse(&strMasterNodeBLSPrivKey[0], strMasterNodeBLSPrivKey.size());
            }
        }
    };

    void clear();
    bool read(std::string& strErr);
    CActiveMasternodeConfig::CActiveMasternodeEntry& add(const std::string& strAlias, const std::string& strMasterNodePrivKey, const std::string& strMasterNodeBLSPrivKey = "");
    void remove(const std::string& strAlias);

    std::vector<CActiveMasternodeEntry>& getEntries()
    {
        return vEntries;
    }
private:
    std::vector<CActiveMasternodeEntry> vEntries;
};

#endif /* SRC_ACTIVEMASTERNODECONFIG_H_ */
