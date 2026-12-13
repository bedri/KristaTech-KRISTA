// Copyright (c) 2010 Satoshi Nakamoto
// Copyright (c) 2009-2014 The Bitcoin developers
// Copyright (c) 2014-2015 The Dash developers
// Copyright (c) 2015-2019 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "rpc/protocol.h"

#include "random.h"
#include "support/cleanse.h"
#include "tinyformat.h"
#include "util.h"
#include "utilstrencodings.h"
#include "utiltime.h"
#include "version.h"

#include <cstring>
#include <stdint.h>
#include <fstream>
#ifndef WIN32
#include <cerrno>
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif


/**
 * JSON-RPC protocol.  KRISTATECH speaks version 1.0 for maximum compatibility,
 * but uses JSON-RPC 1.1/2.0 standards for parts of the 1.0 standard that were
 * unspecified (HTTP errors and contents of 'error').
 *
 * 1.0 spec: http://json-rpc.org/wiki/specification
 * 1.2 spec: http://jsonrpc.org/historical/json-rpc-over-http.html
 * http://www.codeproject.com/KB/recipes/JSON_Spirit.aspx
 */

UniValue JSONRPCRequestObj(const std::string& strMethod, const UniValue& params, const UniValue& id)
{
    UniValue request(UniValue::VOBJ);
    request.push_back(Pair("method", strMethod));
    request.push_back(Pair("params", params));
    request.push_back(Pair("id", id));
    return request;
}

UniValue JSONRPCReplyObj(const UniValue& result, const UniValue& error, const UniValue& id)
{
    UniValue reply(UniValue::VOBJ);
    if (!error.isNull())
        reply.push_back(Pair("result", NullUniValue));
    else
        reply.push_back(Pair("result", result));
    reply.push_back(Pair("error", error));
    reply.push_back(Pair("id", id));
    return reply;
}

std::string JSONRPCReply(const UniValue& result, const UniValue& error, const UniValue& id)
{
    UniValue reply = JSONRPCReplyObj(result, error, id);
    return reply.write() + "\n";
}

UniValue JSONRPCError(int code, const std::string& message)
{
    UniValue error(UniValue::VOBJ);
    error.push_back(Pair("code", code));
    error.push_back(Pair("message", message));
    return error;
}

/** Username used when cookie authentication is in use (arbitrary, only for
 * recognizability in debugging/logging purposes)
 */
static const std::string COOKIEAUTH_USER = "__cookie__";
/** Default name for auth cookie file */
static const std::string COOKIEAUTH_FILE = ".cookie";

fs::path GetAuthCookieFile()
{
    fs::path path(GetArg("-rpccookiefile", COOKIEAUTH_FILE));
    return AbsPathForConfigVal(path);
}

bool GenerateAuthCookie(std::string *cookie_out)
{
    unsigned char rand_pwd[32];
    GetStrongRandBytes(rand_pwd, sizeof(rand_pwd));
    std::string cookie = COOKIEAUTH_USER + ":" + EncodeBase64(&rand_pwd[0], sizeof(rand_pwd));
    struct AuthCookieCleanseGuard {
        unsigned char* randBuf;
        size_t randLen;
        std::string& cookieStr;
        ~AuthCookieCleanseGuard()
        {
            if (randBuf && randLen > 0) memory_cleanse(randBuf, randLen);
            if (!cookieStr.empty()) memory_cleanse(&cookieStr[0], cookieStr.size());
        }
    } cleanseGuard{rand_pwd, sizeof(rand_pwd), cookie};

    fs::path filepath = GetAuthCookieFile();
#ifndef WIN32
    boost::system::error_code symEc;
    const fs::file_status symSt = fs::symlink_status(filepath, symEc);
    if (!symEc && fs::is_symlink(symSt)) {
        LogPrintf("Refusing to overwrite symlink RPC authentication cookie %s\n", filepath.string());
        return false;
    }

    unsigned char tmp_rand[8];
    GetStrongRandBytes(tmp_rand, sizeof(tmp_rand));
    const std::string tmpPath = filepath.string() + ".tmp." + HexStr(tmp_rand, tmp_rand + sizeof(tmp_rand));
    memory_cleanse(tmp_rand, sizeof(tmp_rand));

    const int fd = ::open(tmpPath.c_str(), O_WRONLY | O_CREAT | O_EXCL | O_NOFOLLOW, S_IRUSR | S_IWUSR);
    if (fd < 0) {
        LogPrintf("Unable to create temporary cookie authentication file %s (%s)\n", tmpPath, std::strerror(errno));
        return false;
    }
    if (::fchmod(fd, S_IRUSR | S_IWUSR) != 0) {
        LogPrintf("Unable to set 0600 permissions on temporary cookie file %s (%s)\n", tmpPath, std::strerror(errno));
        ::close(fd);
        ::unlink(tmpPath.c_str());
        return false;
    }
    size_t totalWritten = 0;
    while (totalWritten < cookie.size()) {
        const ssize_t n = ::write(fd, cookie.data() + totalWritten, cookie.size() - totalWritten);
        if (n < 0) {
            if (errno == EINTR) continue;
            LogPrintf("Failed writing RPC authentication cookie %s (%s)\n", tmpPath, std::strerror(errno));
            ::close(fd);
            ::unlink(tmpPath.c_str());
            return false;
        }
        totalWritten += static_cast<size_t>(n);
    }
    (void)::fsync(fd);
    if (::close(fd) != 0) {
        ::unlink(tmpPath.c_str());
        return false;
    }
    if (::rename(tmpPath.c_str(), filepath.string().c_str()) != 0) {
        LogPrintf("Unable to move RPC authentication cookie into place %s (%s)\n", filepath.string(), std::strerror(errno));
        ::unlink(tmpPath.c_str());
        return false;
    }
#else
    std::ofstream file;
    file.open(filepath.string().c_str());
    if (!file.is_open()) {
        LogPrintf("Unable to open cookie authentication file %s for writing\n", filepath.string());
        return false;
    }
    file << cookie;
    file.close();
#endif
    LogPrintf("Generated RPC authentication cookie %s\n", filepath.string());

    if (cookie_out)
        *cookie_out = cookie;
    return true;
}

bool GetAuthCookie(std::string *cookie_out)
{
    std::ifstream file;
    std::string cookie;
    struct AuthReadCleanseGuard {
        std::string& s;
        ~AuthReadCleanseGuard()
        {
            if (!s.empty()) memory_cleanse(&s[0], s.size());
        }
    } cleanseGuard{cookie};
    fs::path filepath = GetAuthCookieFile();
    file.open(filepath.string().c_str());
    if (!file.is_open())
        return false;
    std::getline(file, cookie);
    file.close();

    if (cookie_out)
        *cookie_out = cookie;
    return true;
}

void DeleteAuthCookie()
{
    try {
        fs::remove(GetAuthCookieFile());
    } catch (const fs::filesystem_error& e) {
        LogPrintf("%s: Unable to remove random auth cookie file: %s\n", __func__, e.what());
    }
}
