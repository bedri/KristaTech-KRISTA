// Copyright (c) 2020-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#ifndef BITCOIN_TEST_FUZZ_FUZZ_H
#define BITCOIN_TEST_FUZZ_FUZZ_H

#include <cstdint>
#include <functional>
#include <map>
#include <string>
#include <utility>
#include <vector>

using FuzzBufferType = const std::vector<uint8_t>&;
using FuzzTargetFn = std::function<void(FuzzBufferType)>;
using FuzzInitFn = std::function<void()>;

struct FuzzTargetEntry {
    FuzzTargetFn run;
    FuzzInitFn init;
};

inline std::map<std::string, FuzzTargetEntry>& GetFuzzTargets()
{
    static std::map<std::string, FuzzTargetEntry> g_targets;
    return g_targets;
}

inline void RegisterFuzzTarget(const std::string& name, FuzzTargetFn fn, FuzzInitFn init_fn = nullptr)
{
    GetFuzzTargets()[name] = FuzzTargetEntry{std::move(fn), std::move(init_fn)};
}

#define FUZZ_TARGET_CONCAT_INNER(a, b) a##b
#define FUZZ_TARGET_CONCAT(a, b) FUZZ_TARGET_CONCAT_INNER(a, b)

#define FUZZ_TARGET(name) FUZZ_TARGET_INIT(name, nullptr)

#define FUZZ_TARGET_INIT(name, init_fun)                                         \
    void name##_fuzz_target(FuzzBufferType buffer);                              \
    struct FUZZ_TARGET_CONCAT(FuzzReg_, name) {                                  \
        FUZZ_TARGET_CONCAT(FuzzReg_, name)() {                                   \
            RegisterFuzzTarget(#name, name##_fuzz_target, init_fun);             \
        }                                                                        \
    };                                                                           \
    static const FUZZ_TARGET_CONCAT(FuzzReg_, name) FUZZ_TARGET_CONCAT(g_reg_, name); \
    void name##_fuzz_target(FuzzBufferType buffer)

#endif // BITCOIN_TEST_FUZZ_FUZZ_H
