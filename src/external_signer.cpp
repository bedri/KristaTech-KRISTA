// Copyright (c) 2020-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "external_signer.h"

#include "chainparams.h"
#include "support/cleanse.h"
#include "tinyformat.h"
#include "utilstrencodings.h"

#include <algorithm>
#include <cctype>
#include <cerrno>
#include <chrono>
#include <cstring>

#ifndef WIN32
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#ifdef __linux__
#include <sys/syscall.h>
#endif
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

#ifndef WIN32
struct SigPipeBlockGuard {
    sigset_t pipeSet;
    sigset_t oldMask;
    bool active{false};
    bool wasMasked{false};

    SigPipeBlockGuard()
    {
        sigemptyset(&pipeSet);
        sigaddset(&pipeSet, SIGPIPE);
        if (::pthread_sigmask(SIG_BLOCK, &pipeSet, &oldMask) == 0) {
            active = true;
            wasMasked = (sigismember(&oldMask, SIGPIPE) == 1);
        }
    }

    ~SigPipeBlockGuard()
    {
        if (!active) return;
        if (!wasMasked) {
            struct timespec zeroTs{};
            while (::sigtimedwait(&pipeSet, nullptr, &zeroTs) < 0 && errno == EINTR) {}
        }
        ::pthread_sigmask(SIG_SETMASK, &oldMask, nullptr);
    }
};
#endif

bool RunCommandParseJSON(const std::string& command,
                         const std::vector<std::string>& extraArgs,
                         UniValue& jsonOut,
                         std::string& errorOut,
                         const std::string* stdinData = nullptr)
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

    // Pre-build execvp argv and FD upper bound before fork() so child stays strictly async-signal-safe.
    std::vector<char*> cargv;
    cargv.reserve(argv.size() + 1);
    for (std::string& s : argv) {
        cargv.push_back(&s[0]);
    }
    cargv.push_back(nullptr);

    long closeLimit = ::sysconf(_SC_OPEN_MAX);
    if (closeLimit < 0 || closeLimit > 65536) {
        closeLimit = 65536;
    }

    auto makeCloexecPipe = [](int p[2]) -> bool {
#ifdef __linux__
        if (::pipe2(p, O_CLOEXEC) == 0) {
            return true;
        }
#endif
        if (::pipe(p) != 0) {
            return false;
        }
        ::fcntl(p[0], F_SETFD, FD_CLOEXEC);
        ::fcntl(p[1], F_SETFD, FD_CLOEXEC);
        return true;
    };

    int inPipe[2] = {-1, -1};
    int outPipe[2] = {-1, -1};
    int errPipe[2] = {-1, -1};
    if (stdinData != nullptr && !makeCloexecPipe(inPipe)) {
        errorOut = "Failed creating stdin pipe for external signer";
        return false;
    }
    if (!makeCloexecPipe(outPipe)) {
        if (inPipe[0] >= 0) ::close(inPipe[0]);
        if (inPipe[1] >= 0) ::close(inPipe[1]);
        errorOut = "Failed creating stdout pipe for external signer";
        return false;
    }
    if (!makeCloexecPipe(errPipe)) {
        if (inPipe[0] >= 0) ::close(inPipe[0]);
        if (inPipe[1] >= 0) ::close(inPipe[1]);
        ::close(outPipe[0]);
        ::close(outPipe[1]);
        errorOut = "Failed creating stderr pipe for external signer";
        return false;
    }

    const pid_t pid = ::fork();
    if (pid < 0) {
        if (inPipe[0] >= 0) ::close(inPipe[0]);
        if (inPipe[1] >= 0) ::close(inPipe[1]);
        ::close(outPipe[0]);
        ::close(outPipe[1]);
        ::close(errPipe[0]);
        ::close(errPipe[1]);
        errorOut = "Failed spawning external signer process";
        return false;
    }

    if (pid == 0) {
        auto moveAbove2 = [](int& fd) {
            if (fd >= 0 && fd < 3) {
                const int moved = ::fcntl(fd, F_DUPFD_CLOEXEC, 3);
                if (moved < 0) ::_exit(127);
                fd = moved;
            }
        };
        int childIn = (stdinData != nullptr) ? inPipe[0] : ::open("/dev/null", O_RDONLY | O_CLOEXEC);
        if (stdinData != nullptr && childIn < 0) ::_exit(127);
        moveAbove2(childIn);
        moveAbove2(outPipe[1]);
        moveAbove2(errPipe[1]);
        if (childIn >= 0) {
            if (::dup2(childIn, STDIN_FILENO) < 0) ::_exit(127);
        }
        if (::dup2(outPipe[1], STDOUT_FILENO) < 0) ::_exit(127);
        if (::dup2(errPipe[1], STDERR_FILENO) < 0) ::_exit(127);
#if defined(__linux__) && defined(SYS_close_range)
        if (::syscall(SYS_close_range, 3U, ~0U, 0U) != 0)
#endif
        {
            for (long fd = 3; fd < closeLimit; ++fd) {
                ::close(static_cast<int>(fd));
            }
        }
        ::execvp(cargv[0], cargv.data());
        ::_exit(127);
    }

    if (inPipe[0] >= 0) ::close(inPipe[0]);
    ::close(outPipe[1]);
    ::close(errPipe[1]);

    bool inOpen = false;
    size_t stdinOffset = 0;
    if (stdinData != nullptr) {
        if (stdinData->empty()) {
            ::close(inPipe[1]);
            inPipe[1] = -1;
        } else {
            ::fcntl(inPipe[1], F_SETFL, O_NONBLOCK);
            inOpen = true;
        }
    }
    ::fcntl(outPipe[0], F_SETFL, O_NONBLOCK);
    ::fcntl(errPipe[0], F_SETFL, O_NONBLOCK);

    std::string stdoutBuf;
    std::string stderrBuf;
    bool outOpen = true;
    bool errOpen = true;
    bool timedOut = false;
    bool truncated = false;
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(SIGNER_TIMEOUT_MS);

    {
        SigPipeBlockGuard sigPipeGuard;
        while (outOpen || errOpen || inOpen) {
            struct pollfd fds[3];
            nfds_t nfds = 0;
            if (inOpen) {
                fds[nfds].fd = inPipe[1];
                fds[nfds].events = POLLOUT;
                fds[nfds].revents = 0;
                ++nfds;
            }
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
            const auto now = std::chrono::steady_clock::now();
            if (now >= deadline) {
                timedOut = true;
                break;
            }
            const int64_t remainingMs = std::chrono::duration_cast<std::chrono::milliseconds>(deadline - now).count();
            const int sliceMs = static_cast<int>(std::min<int64_t>(500, std::max<int64_t>(1, remainingMs)));
            const int pr = ::poll(fds, nfds, sliceMs);
            if (pr < 0) {
                if (errno == EINTR) continue;
                break;
            }
            if (pr == 0) {
                continue;
            }

            char buf[4096];
            for (nfds_t i = 0; i < nfds; ++i) {
                if (inOpen && fds[i].fd == inPipe[1]) {
                    if (fds[i].revents & (POLLERR | POLLHUP | POLLNVAL)) {
                        ::close(inPipe[1]);
                        inPipe[1] = -1;
                        inOpen = false;
                    } else if (fds[i].revents & POLLOUT) {
                        while (stdinOffset < stdinData->size()) {
                            const ssize_t w = ::write(inPipe[1], stdinData->data() + stdinOffset, stdinData->size() - stdinOffset);
                            if (w > 0) {
                                stdinOffset += static_cast<size_t>(w);
                            } else if (w < 0 && errno == EINTR) {
                                continue;
                            } else if (w < 0 && (errno == EAGAIN || errno == EWOULDBLOCK)) {
                                break;
                            } else {
                                ::close(inPipe[1]);
                                inPipe[1] = -1;
                                inOpen = false;
                                break;
                            }
                        }
                        if (inOpen && stdinOffset >= stdinData->size()) {
                            ::close(inPipe[1]);
                            inPipe[1] = -1;
                            inOpen = false;
                        }
                    }
                    continue;
                }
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
    }

    if (inPipe[1] >= 0) {
        ::close(inPipe[1]);
        inPipe[1] = -1;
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
    std::string psbtBase64 = EncodeBase64PSBT(psbt);
    std::string stdinPayload = psbtBase64 + "\n";
    if (!psbtBase64.empty()) {
        memory_cleanse(&psbtBase64[0], psbtBase64.size());
    }
    struct StdinPayloadCleanse {
        std::string& payload;
        ~StdinPayloadCleanse()
        {
            if (!payload.empty()) {
                memory_cleanse(&payload[0], payload.size());
            }
        }
    } payloadGuard{stdinPayload};
    UniValue res;
    if (!RunCommandParseJSON(
            m_command,
            {"--fingerprint", m_fingerprint, "--chain", m_chain, "--stdin", "signtx"},
            res,
            error,
            &stdinPayload)) {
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
