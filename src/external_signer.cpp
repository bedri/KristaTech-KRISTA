// Copyright (c) 2020-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "external_signer.h"

#include "chainparams.h"
#include "tinyformat.h"
#include "utilstrencodings.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <cstring>

#ifndef WIN32
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#endif

namespace {

static constexpr int SIGNER_TIMEOUT_MS = 30000;
static constexpr size_t MAX_SIGNER_OUTPUT_BYTES = 4 * 1024 * 1024;

bool IsValidFingerprintHex(const std::string& fp, std::string& lowerOut)
{
    if (fp.size() != 8 || !IsHex(fp)) {
        return false;
    }
    lowerOut = fp;
    for (char& ch : lowerOut) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return true;
}

bool IsForbiddenUnquotedChar(char ch)
{
    switch (ch) {
    case ';':
    case '|':
    case '&':
    case '`':
    case '$':
    case '>':
    case '<':
    case '(':
    case ')':
        return true;
    default:
        return false;
    }
}

bool RunCommandParseJSON(const std::string& command,
                         const std::vector<std::string>& extraArgs,
                         UniValue& jsonOut,
                         std::string& errorOut)
{
    jsonOut.clear();
    errorOut.clear();

    std::vector<std::string> baseArgv;
    if (!ExternalSigner::ParseCommandArgv(command, baseArgv, errorOut)) {
        return false;
    }

#ifdef WIN32
    errorOut = "External signer subprocess execution is not supported on Windows builds";
    return false;
#else
    std::vector<std::string> argv = std::move(baseArgv);
    argv.insert(argv.end(), extraArgs.begin(), extraArgs.end());

    int outPipe[2] = {-1, -1};
    int errPipe[2] = {-1, -1};
    if (::pipe(outPipe) != 0) {
        errorOut = "Failed creating stdout pipe for external signer";
        return false;
    }
    if (::pipe(errPipe) != 0) {
        ::close(outPipe[0]);
        ::close(outPipe[1]);
        errorOut = "Failed creating stderr pipe for external signer";
        return false;
    }

    const pid_t pid = ::fork();
    if (pid < 0) {
        ::close(outPipe[0]);
        ::close(outPipe[1]);
        ::close(errPipe[0]);
        ::close(errPipe[1]);
        errorOut = "Failed spawning external signer process";
        return false;
    }

    if (pid == 0) {
        const int devNull = ::open("/dev/null", O_RDONLY);
        if (devNull >= 0) {
            ::dup2(devNull, STDIN_FILENO);
            if (devNull > STDERR_FILENO) ::close(devNull);
        }
        ::dup2(outPipe[1], STDOUT_FILENO);
        ::dup2(errPipe[1], STDERR_FILENO);
        ::close(outPipe[0]);
        ::close(outPipe[1]);
        ::close(errPipe[0]);
        ::close(errPipe[1]);

        std::vector<char*> cargv;
        cargv.reserve(argv.size() + 1);
        for (const std::string& s : argv) {
            cargv.push_back(const_cast<char*>(s.c_str()));
        }
        cargv.push_back(nullptr);
        ::execvp(cargv[0], cargv.data());
        ::_exit(127);
    }

    ::close(outPipe[1]);
    ::close(errPipe[1]);

    ::fcntl(outPipe[0], F_SETFL, O_NONBLOCK);
    ::fcntl(errPipe[0], F_SETFL, O_NONBLOCK);

    std::string stdoutBuf;
    std::string stderrBuf;
    bool outOpen = true;
    bool errOpen = true;
    bool timedOut = false;
    bool truncated = false;
    int elapsedMs = 0;

    while (outOpen || errOpen) {
        struct pollfd fds[2];
        nfds_t nfds = 0;
        if (outOpen) {
            fds[nfds].fd = outPipe[0];
            fds[nfds].events = POLLIN;
            fds[nfds].revents = 0;
            ++nfds;
        }
        if (errOpen) {
            fds[nfds].fd = errPipe[0];
            fds[nfds].events = POLLIN;
            fds[nfds].revents = 0;
            ++nfds;
        }
        const int sliceMs = std::min(500, SIGNER_TIMEOUT_MS - elapsedMs);
        if (sliceMs <= 0) {
            timedOut = true;
            break;
        }
        const int pr = ::poll(fds, nfds, sliceMs);
        if (pr < 0) {
            if (errno == EINTR) continue;
            break;
        }
        if (pr == 0) {
            elapsedMs += sliceMs;
            continue;
        }

        char buf[4096];
        for (nfds_t i = 0; i < nfds; ++i) {
            if (fds[i].revents & (POLLIN | POLLHUP | POLLERR)) {
                const bool isOut = (fds[i].fd == outPipe[0]);
                while (true) {
                    const ssize_t n = ::read(fds[i].fd, buf, sizeof(buf));
                    if (n > 0) {
                        std::string& dst = isOut ? stdoutBuf : stderrBuf;
                        if (dst.size() + static_cast<size_t>(n) > MAX_SIGNER_OUTPUT_BYTES) {
                            truncated = true;
                            break;
                        }
                        dst.append(buf, static_cast<size_t>(n));
                    } else if (n == 0) {
                        if (isOut) outOpen = false;
                        else errOpen = false;
                        break;
                    } else {
                        if (errno == EAGAIN || errno == EWOULDBLOCK) break;
                        if (isOut) outOpen = false;
                        else errOpen = false;
                        break;
                    }
                }
                if (truncated) break;
            }
        }
        if (truncated) break;
    }

    ::close(outPipe[0]);
    ::close(errPipe[0]);

    int status = 0;
    if (timedOut || truncated) {
        ::kill(pid, SIGKILL);
        ::waitpid(pid, &status, 0);
        errorOut = timedOut ? "External signer command timed out" : "External signer output exceeded size limit";
        return false;
    }

    while (::waitpid(pid, &status, 0) < 0) {
        if (errno != EINTR) {
            errorOut = "waitpid failed waiting for external signer";
            return false;
        }
    }

    const bool exitedZero = WIFEXITED(status) && WEXITSTATUS(status) == 0;
    if (!jsonOut.read(stdoutBuf)) {
        if (!exitedZero) {
            errorOut = stderrBuf.empty() ? strprintf("External signer exited with code %d", WIFEXITED(status) ? WEXITSTATUS(status) : -1) : stderrBuf;
        } else {
            errorOut = "Unable to parse JSON response from external signer";
        }
        return false;
    }

    if (jsonOut.isObject() && jsonOut.exists("error") && jsonOut["error"].isStr()) {
        errorOut = jsonOut["error"].get_str();
        return false;
    }
    if (!exitedZero) {
        errorOut = !stderrBuf.empty() ? stderrBuf : strprintf("External signer exited with status %d", WIFEXITED(status) ? WEXITSTATUS(status) : -1);
        return false;
    }
    return true;
#endif
}

} // namespace

ExternalSigner::ExternalSigner(std::string command, std::string fingerprint, std::string name, std::string chain)
    : m_command(std::move(command)), m_fingerprint(std::move(fingerprint)), m_name(std::move(name)), m_chain(std::move(chain))
{
}

std::string ExternalSigner::NetworkChainName()
{
    if (Params().IsRegTestNet()) return "regtest";
    if (Params().NetworkIDString() == "main") return "main";
    return "test";
}

bool ExternalSigner::ParseCommandArgv(const std::string& command,
                                      std::vector<std::string>& argvOut,
                                      std::string& error)
{
    argvOut.clear();
    error.clear();
    if (command.empty()) {
        error = "External signer command (-signer) is empty";
        return false;
    }

    std::string current;
    bool inSingle = false;
    bool inDouble = false;
    bool hasToken = false;

    for (size_t i = 0; i < command.size(); ++i) {
        const unsigned char uch = static_cast<unsigned char>(command[i]);
        const char ch = command[i];
        if (uch < 0x20 && ch != '\t') {
            error = "External signer command contains invalid control character";
            return false;
        }
        if (inSingle) {
            if (ch == '\'') inSingle = false;
            else current.push_back(ch);
            continue;
        }
        if (inDouble) {
            if (ch == '"') inDouble = false;
            else if (ch == '$' || ch == '`') {
                error = "External signer command contains disallowed shell expansion character";
                return false;
            } else {
                current.push_back(ch);
            }
            continue;
        }
        if (ch == '\'') {
            inSingle = true;
            hasToken = true;
        } else if (ch == '"') {
            inDouble = true;
            hasToken = true;
        } else if (ch == ' ' || ch == '\t') {
            if (hasToken) {
                argvOut.push_back(std::move(current));
                current.clear();
                hasToken = false;
            }
        } else if (IsForbiddenUnquotedChar(ch)) {
            error = "External signer command contains forbidden shell metacharacters";
            return false;
        } else {
            current.push_back(ch);
            hasToken = true;
        }
    }

    if (inSingle || inDouble) {
        error = "Unclosed quote in -signer command";
        return false;
    }
    if (hasToken) {
        argvOut.push_back(std::move(current));
    }
    if (argvOut.empty()) {
        error = "External signer command contains no executable";
        return false;
    }
    return true;
}

bool ExternalSigner::Enumerate(const std::string& command,
                               std::vector<ExternalSigner>& signers,
                               const std::string& chain,
                               std::string& error)
{
    signers.clear();
    UniValue res;
    if (!RunCommandParseJSON(command, {"--chain", chain, "enumerate"}, res, error)) {
        return false;
    }
    if (!res.isArray()) {
        error = "External signer enumerate response is not a JSON array";
        return false;
    }
    for (size_t i = 0; i < res.size(); ++i) {
        const UniValue& item = res[i];
        if (!item.isObject()) continue;
        if (item.exists("error") && item["error"].isStr()) {
            error = item["error"].get_str();
            return false;
        }
        if (!item.exists("fingerprint") || !item["fingerprint"].isStr()) {
            continue;
        }
        std::string normFp;
        if (!IsValidFingerprintHex(item["fingerprint"].get_str(), normFp)) {
            error = "External signer returned invalid fingerprint hex";
            return false;
        }
        std::string name;
        if (item.exists("model") && item["model"].isStr()) {
            name = item["model"].get_str();
        } else if (item.exists("type") && item["type"].isStr()) {
            name = item["type"].get_str();
        }
        if (item.exists("label") && item["label"].isStr() && !item["label"].get_str().empty()) {
            if (!name.empty()) name += " (" + item["label"].get_str() + ")";
            else name = item["label"].get_str();
        }
        signers.emplace_back(command, normFp, name, chain);
    }
    return true;
}

bool ExternalSigner::GetDescriptors(int account, UniValue& result, std::string& error) const
{
    return RunCommandParseJSON(
        m_command,
        {"--fingerprint", m_fingerprint, "--chain", m_chain, "getdescriptors", "--account", std::to_string(account)},
        result,
        error);
}

bool ExternalSigner::DisplayAddress(const std::string& descriptor, UniValue& result, std::string& error) const
{
    return RunCommandParseJSON(
        m_command,
        {"--fingerprint", m_fingerprint, "--chain", m_chain, "displayaddress", "--desc", descriptor},
        result,
        error);
}

bool ExternalSigner::SignTransaction(PartiallySignedTransaction& psbt, std::string& error) const
{
    const std::string psbtBase64 = EncodeBase64PSBT(psbt);
    UniValue res;
    if (!RunCommandParseJSON(
            m_command,
            {"--fingerprint", m_fingerprint, "--chain", m_chain, "signtx", psbtBase64},
            res,
            error)) {
        return false;
    }
    if (!res.isObject() || !res.exists("psbt") || !res["psbt"].isStr()) {
        error = "External signer signtx response missing 'psbt' string";
        return false;
    }

    PartiallySignedTransaction signedPsbt;
    std::string decodeErr;
    if (!DecodeBase64PSBT(signedPsbt, res["psbt"].get_str(), decodeErr)) {
        error = "External signer returned invalid PSBT: " + decodeErr;
        return false;
    }
    if (signedPsbt.tx.GetHash() != psbt.tx.GetHash() ||
        signedPsbt.inputs.size() != psbt.inputs.size() ||
        signedPsbt.outputs.size() != psbt.outputs.size()) {
        error = "External signer mutated PSBT transaction topology or hash";
        return false;
    }
    if (!psbt.Merge(signedPsbt)) {
        error = "Failed merging PSBT returned by external signer";
        return false;
    }
    return true;
}
