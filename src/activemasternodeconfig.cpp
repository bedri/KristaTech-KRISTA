// Copyright (c) 2014-2015 The Dash developers
// Copyright (c) 2015-2019 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "activemasternodeconfig.h"
#include "fs.h"
#include "guiinterface.h"
#include "netbase.h"
#include "support/cleanse.h"
#include "util.h"
#include <algorithm>
#include <base58.h>
#include <cerrno>
#include <cstdio>
#include <cstring>
#ifndef WIN32
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

CActiveMasternodeConfig activeMasternodeConfig;

void CActiveMasternodeConfig::clear()
{
    for (CActiveMasternodeEntry& e : vEntries) {
        if (!e.strMasterNodePrivKey.empty()) {
            memory_cleanse(&e.strMasterNodePrivKey[0], e.strMasterNodePrivKey.size());
        }
        if (!e.strMasterNodeBLSPrivKey.empty()) {
            memory_cleanse(&e.strMasterNodeBLSPrivKey[0], e.strMasterNodeBLSPrivKey.size());
        }
    }
    vEntries.clear();
}

CActiveMasternodeConfig::CActiveMasternodeEntry& CActiveMasternodeConfig::add(const std::string& strAlias, const std::string& strMasterNodePrivKey, const std::string& strMasterNodeBLSPrivKey)
{
    vEntries.emplace_back(strAlias, strMasterNodePrivKey, strMasterNodeBLSPrivKey);
    return vEntries.back();
}

void CActiveMasternodeConfig::remove(const std::string& strAlias)
{
    int pos = -1;
    for (int i = 0; i < ((int)vEntries.size()); ++i) {
        if (vEntries[i].strAlias == strAlias) {
            pos = i;
            break;
        }
    }
    if (pos != -1) {
        if (!vEntries[pos].strMasterNodePrivKey.empty()) {
            memory_cleanse(&vEntries[pos].strMasterNodePrivKey[0], vEntries[pos].strMasterNodePrivKey.size());
        }
        if (!vEntries[pos].strMasterNodeBLSPrivKey.empty()) {
            memory_cleanse(&vEntries[pos].strMasterNodeBLSPrivKey[0], vEntries[pos].strMasterNodeBLSPrivKey.size());
        }
        vEntries.erase(vEntries.begin() + pos);
    }
}

bool CActiveMasternodeConfig::read(std::string& strErr)
{
    int linenumber = 1;
    fs::path pathActiveMasternodeConfigFile = GetActiveMasternodeConfigFile();

    auto writeTemplateFile = [&]() {
#ifndef WIN32
        const int fd = ::open(pathActiveMasternodeConfigFile.string().c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, S_IRUSR | S_IWUSR);
        FILE* configFile = nullptr;
        if (fd >= 0) {
            (void)::fchmod(fd, S_IRUSR | S_IWUSR);
            configFile = ::fdopen(fd, "w");
            if (!configFile) ::close(fd);
        }
#else
        FILE* configFile = fsbridge::fopen(pathActiveMasternodeConfigFile, "a");
#endif
        if (configFile != NULL) {
            std::string strHeader = "# Activemasternode config file\n"
                                    "# Format: alias activemasternodeprivkey [bls_privkey_hex]\n"
                                    "#\n"
                                    "# Example: mn1 93HaYBVUCYjEMeeH1Y4sBGLALQZE1Yc1K64xiqgX37tGBDQL8Xg 0000000000000000000000000000000000000000000000000000000000000001\n"
                                    "#\n";
            fwrite(strHeader.c_str(), std::strlen(strHeader.c_str()), 1, configFile);
            fclose(configFile);
        }
    };

#ifndef WIN32
    const int cfgFd = ::open(pathActiveMasternodeConfigFile.string().c_str(), O_RDONLY | O_NOFOLLOW);
    if (cfgFd < 0) {
        if (errno == ENOENT) {
            writeTemplateFile();
            return true; // Nothing to read, so just return
        }
        strErr = _("Could not open activemasternode.conf");
        return false;
    }
    struct stat st{};
    if (::fstat(cfgFd, &st) != 0 || !S_ISREG(st.st_mode)) {
        ::close(cfgFd);
        strErr = _("activemasternode.conf is not a regular file");
        return false;
    }
    if ((st.st_mode & 0077) != 0) {
        LogPrintf("WARNING: %s has overly permissive permissions (0%o); recommend chmod 600\n",
                  pathActiveMasternodeConfigFile.string(), static_cast<unsigned int>(st.st_mode & 0777));
    }
    FILE* cfgFp = ::fdopen(cfgFd, "r");
    if (!cfgFp) {
        ::close(cfgFd);
        strErr = _("Could not open activemasternode.conf");
        return false;
    }
    std::setvbuf(cfgFp, nullptr, _IONBF, 0);
    struct FileCloser {
        FILE* fp;
        ~FileCloser() { if (fp) std::fclose(fp); }
    } cfgGuard{cfgFp};
    auto nextCfgLine = [&](std::string& lineOut) -> bool {
        lineOut.clear();
        int ch = EOF;
        while ((ch = std::fgetc(cfgFp)) != EOF) {
            if (ch == '\n') {
                if (!lineOut.empty() && lineOut.back() == '\r') {
                    lineOut.pop_back();
                }
                return true;
            }
            lineOut.push_back(static_cast<char>(ch));
        }
        if (!lineOut.empty() && lineOut.back() == '\r') {
            lineOut.pop_back();
        }
        return !lineOut.empty();
    };
#else
    fs::ifstream streamConfig(pathActiveMasternodeConfigFile);
    if (!streamConfig.good()) {
        writeTemplateFile();
        return true; // Nothing to read, so just return
    }
    auto nextCfgLine = [&](std::string& lineOut) -> bool {
        return static_cast<bool>(std::getline(streamConfig, lineOut));
    };
#endif

    for (std::string line; nextCfgLine(line); linenumber++) {
        struct CleanseStr {
            static void clean(std::string& s) { if (!s.empty()) memory_cleanse(&s[0], s.size()); }
        };
        std::string comment, strAlias, strMasterNodePrivKey, strMasterNodeBLSPrivKey;
        struct LoopCleanseGuard {
            std::string& l;
            std::string& c;
            std::string& a;
            std::string& k;
            std::string& bk;
            ~LoopCleanseGuard() {
                CleanseStr::clean(l);
                CleanseStr::clean(c);
                CleanseStr::clean(a);
                CleanseStr::clean(k);
                CleanseStr::clean(bk);
            }
        } loopGuard{line, comment, strAlias, strMasterNodePrivKey, strMasterNodeBLSPrivKey};

        const size_t hashPos = line.find('#');
        if (hashPos != std::string::npos) {
            memory_cleanse(&line[hashPos], line.size() - hashPos);
            line.resize(hashPos);
        }

        if (line.empty()) continue;

        auto nextTokenSlice = [&](size_t& cur, std::string& tokOut) -> bool {
            while (cur < line.size() && std::isspace(static_cast<unsigned char>(line[cur]))) {
                ++cur;
            }
            if (cur >= line.size()) {
                return false;
            }
            const size_t start = cur;
            while (cur < line.size() && !std::isspace(static_cast<unsigned char>(line[cur]))) {
                ++cur;
            }
            tokOut.assign(line, start, cur - start);
            return true;
        };

        size_t pos = 0;
        if (!nextTokenSlice(pos, comment)) continue;
        if (comment[0] == '#') continue;

        pos = 0;
        if (!nextTokenSlice(pos, strAlias) || !nextTokenSlice(pos, strMasterNodePrivKey)) {
            strErr = _("Could not parse activemasternode.conf") + "\n" +
                     strprintf(_("Line: %d"), linenumber);
            return false;
        }

        if (strAlias.empty()) {
            strErr = _("alias cannot be empty in activemasternode.conf");
            return false;
        }

        nextTokenSlice(pos, strMasterNodeBLSPrivKey);
        add(strAlias, strMasterNodePrivKey, strMasterNodeBLSPrivKey);
    }

    return true;
}
