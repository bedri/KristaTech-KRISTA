// Copyright (c) 2020-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "test/fuzz/fuzz.h"

#include "chainparams.h"
#include "chainparamsbase.h"
#include "fs.h"
#include "key.h"
#include "random.h"
#include "util.h"
#include "utilstrencodings.h"

#include <chrono>
#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace {

class FuzzEnvironmentGuard
{
public:
    FuzzEnvironmentGuard()
    {
        SetupEnvironment();
        SelectParams(CBaseChainParams::REGTEST);
        ECC_Start();
        m_verify_handle.reset(new ECCVerifyHandle());
        RandomInit();
    }

    ~FuzzEnvironmentGuard()
    {
        m_verify_handle.reset();
        ECC_Stop();
    }

private:
    std::unique_ptr<ECCVerifyHandle> m_verify_handle;
};

FuzzEnvironmentGuard& EnsureFuzzEnv()
{
    static FuzzEnvironmentGuard env;
    return env;
}

bool LoadFileBytes(const fs::path& p, std::vector<uint8_t>& out)
{
    std::ifstream in(p.string(), std::ios::binary | std::ios::ate);
    if (!in.is_open()) return false;
    const std::streamsize sz = in.tellg();
    if (sz < 0 || sz > 4 * 1024 * 1024) return false;
    in.seekg(0, std::ios::beg);
    out.resize(static_cast<size_t>(sz));
    if (sz > 0) {
        in.read(reinterpret_cast<char*>(out.data()), sz);
    }
    return static_cast<bool>(in);
}

void PrintUsage(const char* argv0)
{
    std::cout << "Usage: " << argv0 << " [--list] [--target=<name|all>] [--runs=<n>] [--seed=<u64>] [corpus_file_or_dir ...]\n";
}

std::vector<std::vector<uint8_t>> BuildEdgeCaseSeeds()
{
    std::vector<std::vector<uint8_t>> seeds;
    seeds.emplace_back(); // empty
    seeds.push_back({0x00});
    seeds.push_back({0xff});
    seeds.push_back({0x01, 0x00, 0x00, 0x00});
    seeds.push_back(std::vector<uint8_t>(32, 0x00));
    seeds.push_back(std::vector<uint8_t>(32, 0xff));
    seeds.push_back(std::vector<uint8_t>(64, 0xaa));
    seeds.push_back({'p', 's', 'b', 't', 0xff, 0x01, 0x00, 0x00});
    return seeds;
}

} // namespace

#ifdef USE_LIBFUZZER

static FuzzTargetFn g_active_target;

extern "C" int LLVMFuzzerInitialize(int* argc, char*** argv)
{
    (void)argc;
    (void)argv;
    EnsureFuzzEnv();
    const char* env_target = std::getenv("FUZZ");
    if (!env_target || !GetFuzzTargets().count(env_target)) {
        std::cerr << "Specify valid FUZZ=<target> env var. Available targets:\n";
        for (const auto& kv : GetFuzzTargets()) {
            std::cerr << "  " << kv.first << "\n";
        }
        std::abort();
    }
    const auto& entry = GetFuzzTargets().at(env_target);
    if (entry.init) entry.init();
    g_active_target = entry.run;
    return 0;
}

extern "C" int LLVMFuzzerTestOneInput(const uint8_t* data, size_t size)
{
    std::vector<uint8_t> buf(data, data + size);
    g_active_target(buf);
    return 0;
}

#else

int main(int argc, char* argv[])
{
    EnsureFuzzEnv();

    bool list_only = false;
    std::string target_name = "all";
    size_t num_runs = 1000;
    uint64_t seed = 0x4b52495354413031ULL;
    std::vector<std::string> corpus_paths;

    for (int i = 1; i < argc; ++i) {
        const std::string arg = argv[i];
        if (arg == "--list") {
            list_only = true;
        } else if (arg == "--help" || arg == "-h") {
            PrintUsage(argv[0]);
            return 0;
        } else if (arg.rfind("--target=", 0) == 0) {
            target_name = arg.substr(9);
        } else if (arg.rfind("--runs=", 0) == 0) {
            int64_t parsed = 0;
            if (!ParseInt64(arg.substr(7), &parsed) || parsed < 0) {
                std::cerr << "Invalid --runs value\n";
                return 1;
            }
            num_runs = static_cast<size_t>(parsed);
        } else if (arg.rfind("--seed=", 0) == 0) {
            try {
                seed = std::stoull(arg.substr(7));
            } catch (...) {
                std::cerr << "Invalid --seed value\n";
                return 1;
            }
        } else if (!arg.empty() && arg[0] != '-') {
            corpus_paths.push_back(arg);
        } else {
            std::cerr << "Unknown option: " << arg << "\n";
            PrintUsage(argv[0]);
            return 1;
        }
    }

    const auto& targets = GetFuzzTargets();
    if (list_only) {
        for (const auto& kv : targets) {
            std::cout << kv.first << "\n";
        }
        return 0;
    }

    std::vector<std::string> selected;
    if (target_name == "all") {
        for (const auto& kv : targets) {
            selected.push_back(kv.first);
        }
    } else {
        if (!targets.count(target_name)) {
            std::cerr << "Unknown fuzz target: " << target_name << "\n";
            return 1;
        }
        selected.push_back(target_name);
    }

    std::vector<std::vector<uint8_t>> corpus;
    for (const std::string& cp : corpus_paths) {
        const fs::path p(cp);
        if (!fs::exists(p)) {
            std::cerr << "Missing corpus path: " << cp << "\n";
            return 1;
        }
        if (fs::is_directory(p)) {
            for (fs::directory_iterator it(p); it != fs::directory_iterator(); ++it) {
                if (fs::is_regular_file(it->status())) {
                    std::vector<uint8_t> bytes;
                    if (LoadFileBytes(it->path(), bytes)) {
                        corpus.push_back(std::move(bytes));
                    }
                }
            }
        } else {
            std::vector<uint8_t> bytes;
            if (LoadFileBytes(p, bytes)) {
                corpus.push_back(std::move(bytes));
            }
        }
    }

    const auto edge_seeds = BuildEdgeCaseSeeds();

    for (const std::string& name : selected) {
        const auto& entry = targets.at(name);
        if (entry.init) {
            entry.init();
        }
        const auto t_start = std::chrono::steady_clock::now();
        size_t executed = 0;

        for (const auto& c : corpus) {
            entry.run(c);
            ++executed;
        }
        for (const auto& s : edge_seeds) {
            if (num_runs > 0) {
                entry.run(s);
                ++executed;
            }
        }

        std::mt19937_64 prng(seed ^ std::hash<std::string>{}(name));
        std::vector<uint8_t> buf;
        for (size_t r = 0; r < num_runs; ++r) {
            const size_t len_bucket = r % 4;
            size_t len = 0;
            if (len_bucket == 0) len = prng() % 33;
            else if (len_bucket == 1) len = prng() % 257;
            else if (len_bucket == 2) len = prng() % 1025;
            else len = prng() % 4097;

            buf.resize(len);
            for (size_t i = 0; i < len; ) {
                uint64_t w = prng();
                for (int b = 0; b < 8 && i < len; ++b, ++i) {
                    buf[i] = static_cast<uint8_t>(w & 0xff);
                    w >>= 8;
                }
            }
            entry.run(buf);
            ++executed;
        }

        const auto elapsed_ms = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - t_start).count();
        std::cout << "[fuzz] " << name << ": " << executed << " runs OK (" << elapsed_ms << " ms)\n";
    }

    return 0;
}

#endif // USE_LIBFUZZER
