// Copyright (c) 2020-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "minisketch_erlay.h"
#include "test/fuzz/FuzzedDataProvider.h"
#include "test/fuzz/fuzz.h"
#include "txreconciliation.h"
#include "uint256.h"

#include <cstdint>
#include <vector>

FUZZ_TARGET(erlay_reconciliation)
{
    FuzzedDataProvider fdp(buffer.data(), buffer.size());

    // 1. Fuzz GF(2^32) field arithmetic and Artin-Schreier quadratic solver
    const uint32_t a = fdp.ConsumeIntegral<uint32_t>();
    const uint32_t b = fdp.ConsumeIntegral<uint32_t>();
    const uint32_t c = fdp.ConsumeIntegral<uint32_t>();
    const uint32_t prod = erlay::GF32Mul(a, b);
    const uint32_t inv = erlay::GF32Inv(a);
    (void)prod;
    (void)inv;
    uint32_t y0 = 0, y1 = 0;
    (void)erlay::GF32SolveQuadratic(c, y0, y1);

    // 2. Fuzz PinSketch32 Deserialize + Decode on untrusted wire bytes
    const size_t sketchLen = fdp.ConsumeIntegralInRange<size_t>(0, erlay::MAX_ERLAY_SKETCH_CAPACITY * 4 + 8);
    const std::vector<unsigned char> wireSketch = fdp.ConsumeBytes<unsigned char>(sketchLen);
    erlay::PinSketch32 untrustedSketch;
    if (untrustedSketch.Deserialize(wireSketch.data(), wireSketch.size())) {
        std::vector<uint32_t> decoded;
        (void)untrustedSketch.Decode(decoded);
        (void)untrustedSketch.Serialize();
    }

    // 3. Fuzz PinSketch32 set insert/merge/decode round-trip at bounded capacity
    const size_t cap = fdp.ConsumeIntegralInRange<size_t>(1, 32);
    erlay::PinSketch32 skA(cap);
    erlay::PinSketch32 skB(cap);
    const size_t nA = fdp.ConsumeIntegralInRange<size_t>(0, 24);
    const size_t nB = fdp.ConsumeIntegralInRange<size_t>(0, 24);
    for (size_t i = 0; i < nA; ++i) {
        skA.Add(fdp.ConsumeIntegral<uint32_t>());
    }
    for (size_t i = 0; i < nB; ++i) {
        skB.Add(fdp.ConsumeIntegral<uint32_t>());
    }
    if (skA.Merge(skB)) {
        std::vector<uint32_t> decoded;
        (void)skA.Decode(decoded);
    }

    // 4. Fuzz BIP-330 salt derivation and TxReconciliationTracker state transitions
    const uint64_t salt1 = fdp.ConsumeIntegral<uint64_t>();
    const uint64_t salt2 = fdp.ConsumeIntegral<uint64_t>();
    uint64_t k0 = 0, k1 = 0;
    erlay::ComputeReconSaltKeys(salt1, salt2, k0, k1);

    erlay::TxReconciliationTracker tracker;
    const bool inbound = fdp.ConsumeBool();
    const NodeId peerId = 42;
    tracker.PreRegisterPeerWithSalt(peerId, salt1);
    if (tracker.RegisterPeer(peerId, inbound, fdp.ConsumeIntegralInRange<uint32_t>(0, 2), salt2)) {
        const size_t nTxs = fdp.ConsumeIntegralInRange<size_t>(0, 16);
        for (size_t i = 0; i < nTxs; ++i) {
            std::vector<unsigned char> h = fdp.ConsumeBytes<unsigned char>(32);
            if (h.size() == 32) {
                const uint256 wtxid(h);
                (void)erlay::ComputeShortTxId(k0, k1, wtxid);
                (void)tracker.AddTxToReconcile(peerId, wtxid);
            }
        }
        uint16_t setSize = 0, qCoeff = 0;
        if (inbound) {
            std::vector<unsigned char> skOut;
            std::vector<uint256> fb;
            const erlay::ReconResult r = tracker.RespondToReqRecon(
                peerId,
                fdp.ConsumeIntegral<uint16_t>(),
                fdp.ConsumeIntegral<uint16_t>(),
                skOut,
                fb);
            if (r == erlay::ReconResult::OK) {
                if (fdp.ConsumeBool()) {
                    (void)tracker.RespondToReqSketchExt(peerId, skOut, fb);
                }
                std::vector<uint32_t> asks;
                const size_t nAsks = fdp.ConsumeIntegralInRange<size_t>(0, 8);
                for (size_t i = 0; i < nAsks; ++i) {
                    asks.push_back(fdp.ConsumeIntegral<uint32_t>());
                }
                std::vector<uint256> toAnn;
                (void)tracker.ProcessReconcilDiff(peerId, fdp.ConsumeBool(), asks, toAnn);
            }
        } else if (tracker.BeginReconciliationNow(peerId, setSize, qCoeff)) {
            std::vector<uint256> missRemote, fb;
            std::vector<uint32_t> asks;
            const erlay::ReconResult r = tracker.ProcessSketch(
                peerId, fdp.ConsumeRemainingBytes<unsigned char>(), missRemote, asks, fb);
            if (r == erlay::ReconResult::NEED_EXTENSION) {
                (void)tracker.ProcessSketch(peerId, {}, missRemote, asks, fb);
            }
        }
        tracker.ForgetPeer(peerId);
    }
}
