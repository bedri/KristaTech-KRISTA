// Copyright (c) 2020-2026 The Bitcoin Core & KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "minisketch_erlay.h"
#include "test/test_kristatech.h"
#include "txreconciliation.h"
#include "uint256.h"
#include "utilstrencodings.h"

#include <boost/test/unit_test.hpp>

#include <algorithm>
#include <set>
#include <vector>

namespace {

uint32_t DeterministicElem(uint32_t i)
{
    uint32_t x = (i + 1U) * 0x9e3779b9U;
    x ^= x >> 16;
    x *= 0x85ebca6bU;
    x ^= x >> 13;
    return (x == 0) ? (i + 1U) : x;
}

uint256 DeterministicWtxid(uint32_t seed)
{
    uint256 h;
    for (size_t i = 0; i < 8; ++i) {
        const uint32_t v = DeterministicElem(seed * 8U + static_cast<uint32_t>(i));
        std::memcpy(h.begin() + i * 4, &v, 4);
    }
    return h;
}

} // namespace

BOOST_FIXTURE_TEST_SUITE(erlay_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(gf32_field_and_quadratic_solver)
{
    BOOST_CHECK_EQUAL(erlay::GF32Inv(0), 0U);
    BOOST_CHECK_EQUAL(erlay::GF32Inv(1), 1U);

    const uint32_t samples[] = {
        0x00000001U, 0x00000002U, 0x0000008dU, 0x12345678U,
        0x80000001U, 0xdeadbeefU, 0xcafebabeU, 0xffffffffU
    };

    for (size_t i = 0; i < sizeof(samples) / sizeof(samples[0]); ++i) {
        const uint32_t a = samples[i];
        const uint32_t b = samples[(i + 1) % 8];
        const uint32_t c = samples[(i + 3) % 8];

        BOOST_CHECK_EQUAL(erlay::GF32Mul(a, 0U), 0U);
        BOOST_CHECK_EQUAL(erlay::GF32Mul(a, 1U), a);
        BOOST_CHECK_EQUAL(erlay::GF32Mul(a, b), erlay::GF32Mul(b, a));
        BOOST_CHECK_EQUAL(
            erlay::GF32Mul(erlay::GF32Mul(a, b), c),
            erlay::GF32Mul(a, erlay::GF32Mul(b, c)));
        BOOST_CHECK_EQUAL(
            erlay::GF32Mul(a, b ^ c),
            erlay::GF32Mul(a, b) ^ erlay::GF32Mul(a, c));
        BOOST_CHECK_EQUAL(erlay::GF32Mul(a, erlay::GF32Inv(a)), 1U);
        BOOST_CHECK_EQUAL(erlay::GF32Sqr(a), erlay::GF32Mul(a, a));

        const uint32_t trA = erlay::GF32Trace(a);
        const uint32_t trB = erlay::GF32Trace(b);
        BOOST_CHECK(trA == 0U || trA == 1U);
        BOOST_CHECK_EQUAL(erlay::GF32Trace(a ^ b), trA ^ trB);

        const uint32_t quadRhs = erlay::GF32Sqr(a) ^ a;
        BOOST_CHECK_EQUAL(erlay::GF32Trace(quadRhs), 0U);

        uint32_t y0 = 0, y1 = 0;
        BOOST_REQUIRE(erlay::GF32SolveQuadratic(quadRhs, y0, y1));
        BOOST_CHECK_EQUAL(y1, y0 ^ 1U);
        BOOST_CHECK_EQUAL(erlay::GF32Sqr(y0) ^ y0, quadRhs);
        BOOST_CHECK_EQUAL(erlay::GF32Sqr(y1) ^ y1, quadRhs);
        BOOST_CHECK(y0 == a || y1 == a);
    }

    // Elements with Trace == 1 have no roots for y^2 + y = c in GF(2^32)
    uint32_t traceOne = 0;
    for (int k = 0; k < 32; ++k) {
        const uint32_t basis = 1U << k;
        if (erlay::GF32Trace(basis) == 1U) {
            traceOne = basis;
            break;
        }
    }
    BOOST_REQUIRE(traceOne != 0);
    uint32_t dummy0 = 0, dummy1 = 0;
    BOOST_CHECK(!erlay::GF32SolveQuadratic(traceOne, dummy0, dummy1));
}

BOOST_AUTO_TEST_CASE(pinsketch32_encode_merge_decode_exact)
{
    // Empty sketch decodes cleanly
    erlay::PinSketch32 emptySk(8);
    BOOST_CHECK(emptySk.IsValid());
    BOOST_CHECK_EQUAL(emptySk.Capacity(), 8U);
    std::vector<uint32_t> emptyOut;
    BOOST_REQUIRE(emptySk.Decode(emptyOut));
    BOOST_CHECK(emptyOut.empty());

    // Self-cancellation property
    erlay::PinSketch32 cancelSk(6);
    const uint32_t elemCancel = 0x11223344U;
    cancelSk.Add(elemCancel);
    cancelSk.Add(0); // ignored
    cancelSk.Add(elemCancel);
    std::vector<uint32_t> cancelOut;
    BOOST_REQUIRE(cancelSk.Decode(cancelOut));
    BOOST_CHECK(cancelOut.empty());

    // Exact set reconciliation across 1, 2, 3, 5, 16, and 48 symmetric differences
    const size_t diffCases[][2] = {
        {1, 0}, {1, 1}, {2, 1}, {3, 2}, {9, 7}, {25, 23}
    };
    for (const auto& dc : diffCases) {
        const size_t nUniqueA = dc[0];
        const size_t nUniqueB = dc[1];
        const size_t totalDiff = nUniqueA + nUniqueB;

        erlay::PinSketch32 skA(totalDiff);
        erlay::PinSketch32 skB(totalDiff);
        erlay::PinSketch32 skA_rev(totalDiff);

        std::vector<uint32_t> shared;
        for (uint32_t i = 0; i < 60; ++i) {
            const uint32_t e = DeterministicElem(1000U + i);
            shared.push_back(e);
            skA.Add(e);
            skB.Add(e);
        }
        for (size_t i = shared.size(); i-- > 0;) {
            skA_rev.Add(shared[i]);
        }

        std::vector<uint32_t> expected;
        for (size_t i = 0; i < nUniqueA; ++i) {
            const uint32_t e = DeterministicElem(2000U + static_cast<uint32_t>(i));
            skA.Add(e);
            skA_rev.Add(e);
            expected.push_back(e);
        }
        for (size_t i = 0; i < nUniqueB; ++i) {
            const uint32_t e = DeterministicElem(3000U + static_cast<uint32_t>(i));
            skB.Add(e);
            expected.push_back(e);
        }
        std::sort(expected.begin(), expected.end());

        // Order independence
        BOOST_CHECK(skA.Syndromes() == skA_rev.Syndromes());

        // Serialize / Deserialize round-trip (4 * capacity bytes)
        const std::vector<unsigned char> rawB = skB.Serialize();
        BOOST_CHECK_EQUAL(rawB.size(), totalDiff * 4);
        erlay::PinSketch32 skB_deser;
        BOOST_REQUIRE(skB_deser.Deserialize(rawB.data(), rawB.size()));

        erlay::PinSketch32 merged = skA;
        BOOST_REQUIRE(merged.Merge(skB_deser));

        std::vector<uint32_t> decoded;
        BOOST_REQUIRE(merged.Decode(decoded));
        BOOST_CHECK(decoded == expected);
    }

    // Over-capacity sketch (diff = capacity + 1) must fail cleanly without false positives
    const size_t overCap = 6;
    erlay::PinSketch32 skOverA(overCap);
    erlay::PinSketch32 skOverB(overCap);
    for (uint32_t i = 0; i < 7; ++i) {
        skOverA.Add(DeterministicElem(5000U + i));
    }
    BOOST_REQUIRE(skOverA.Merge(skOverB));
    std::vector<uint32_t> overOut;
    BOOST_CHECK(!skOverA.Decode(overOut));
    BOOST_CHECK(overOut.empty());

    // Deserialization bounds
    erlay::PinSketch32 badSk;
    const unsigned char threeBytes[3] = {1, 2, 3};
    BOOST_CHECK(!badSk.Deserialize(nullptr, 0));
    BOOST_CHECK(!badSk.Deserialize(threeBytes, 3));
    std::vector<unsigned char> oversized((erlay::MAX_ERLAY_SKETCH_CAPACITY + 1) * 4, 0);
    BOOST_CHECK(!badSk.Deserialize(oversized.data(), oversized.size()));
}

BOOST_AUTO_TEST_CASE(bip330_salt_and_shortid_determinism)
{
    const uint64_t saltA = 0x1122334455667788ULL;
    const uint64_t saltB = 0xfedcba9876543210ULL;

    uint64_t k0AB = 0, k1AB = 0, k0BA = 0, k1BA = 0;
    erlay::ComputeReconSaltKeys(saltA, saltB, k0AB, k1AB);
    erlay::ComputeReconSaltKeys(saltB, saltA, k0BA, k1BA);
    BOOST_CHECK_EQUAL(k0AB, k0BA);
    BOOST_CHECK_EQUAL(k1AB, k1BA);

    uint64_t k0Diff = 0, k1Diff = 0;
    erlay::ComputeReconSaltKeys(saltA, saltB ^ 1ULL, k0Diff, k1Diff);
    BOOST_CHECK(k0AB != k0Diff || k1AB != k1Diff);

    const uint256 wtx = DeterministicWtxid(77);
    const uint32_t sid1 = erlay::ComputeShortTxId(k0AB, k1AB, wtx);
    const uint32_t sid2 = erlay::ComputeShortTxId(k0BA, k1BA, wtx);
    BOOST_CHECK_EQUAL(sid1, sid2);
    BOOST_CHECK(sid1 != erlay::ComputeShortTxId(k0Diff, k1Diff, wtx));
}

BOOST_AUTO_TEST_CASE(erlay_full_protocol_rounds)
{
    const uint64_t saltInit = 0x0102030405060708ULL;
    const uint64_t saltResp = 0xa1a2a3a4a5a6a7a8ULL;
    const NodeId peerOnInit = 1;
    const NodeId peerOnResp = 2;

    erlay::TxReconciliationTracker initTr;
    erlay::TxReconciliationTracker respTr;

    BOOST_CHECK_EQUAL(initTr.PreRegisterPeerWithSalt(peerOnInit, saltInit), saltInit);
    BOOST_CHECK_EQUAL(respTr.PreRegisterPeerWithSalt(peerOnResp, saltResp), saltResp);

    // Invalid registrations rejected
    BOOST_CHECK(!initTr.RegisterPeer(999, false, erlay::TXRECON_VERSION, saltResp));
    BOOST_CHECK(!initTr.RegisterPeer(peerOnInit, false, 0, saltResp));

    // Initiator sees responder as outbound (!is_peer_inbound = true)
    BOOST_REQUIRE(initTr.RegisterPeer(peerOnInit, /*is_peer_inbound=*/false, erlay::TXRECON_VERSION, saltResp));
    // Responder sees initiator as inbound (is_peer_inbound = true)
    BOOST_REQUIRE(respTr.RegisterPeer(peerOnResp, /*is_peer_inbound=*/true, erlay::TXRECON_VERSION, saltInit));
    // Duplicate registration rejected
    BOOST_CHECK(!initTr.RegisterPeer(peerOnInit, false, erlay::TXRECON_VERSION, saltResp));
    BOOST_CHECK(initTr.IsPeerRegistered(peerOnInit));
    BOOST_CHECK(respTr.IsPeerRegistered(peerOnResp));

    // (a) Normal round: 40 shared, 2 initiator-only, 1 responder-only
    // With q=0x0800 (6.25%), cap = |41 - 42| + ceil(0.0625 * 83) = 7 >= 3 -> decodes on first attempt.
    std::vector<uint256> sharedWtxids;
    for (uint32_t i = 0; i < 40; ++i) {
        const uint256 w = DeterministicWtxid(100 + i);
        sharedWtxids.push_back(w);
        BOOST_REQUIRE(initTr.AddTxToReconcile(peerOnInit, w));
        BOOST_REQUIRE(respTr.AddTxToReconcile(peerOnResp, w));
    }
    std::set<uint256> initOnly = {DeterministicWtxid(200), DeterministicWtxid(201)};
    std::set<uint256> respOnly = {DeterministicWtxid(300)};
    for (const uint256& w : initOnly) {
        BOOST_REQUIRE(initTr.AddTxToReconcile(peerOnInit, w));
    }
    for (const uint256& w : respOnly) {
        BOOST_REQUIRE(respTr.AddTxToReconcile(peerOnResp, w));
    }

    uint16_t setSize = 0, qCoeff = 0;
    const int64_t t0 = 1000000000LL;
    BOOST_REQUIRE(initTr.MaybeBeginReconciliation(peerOnInit, t0, setSize, qCoeff));
    BOOST_CHECK_EQUAL(setSize, 42);
    // Cadence guard blocks immediate second initiation
    uint16_t dummySize = 0, dummyQ = 0;
    BOOST_CHECK(!initTr.MaybeBeginReconciliation(peerOnInit, t0 + 1000, dummySize, dummyQ));

    std::vector<unsigned char> sketchBytes;
    std::vector<uint256> fb;
    BOOST_REQUIRE(respTr.RespondToReqRecon(peerOnResp, setSize, qCoeff, sketchBytes, fb, t0) == erlay::ReconResult::OK);
    BOOST_CHECK(fb.empty());

    std::vector<uint256> missingForRemote;
    std::vector<uint32_t> askShortIds;
    BOOST_REQUIRE(initTr.ProcessSketch(peerOnInit, sketchBytes, missingForRemote, askShortIds, fb) == erlay::ReconResult::OK);
    BOOST_CHECK(fb.empty());
    BOOST_CHECK_EQUAL(initTr.GetReconSetSize(peerOnInit), 0U);

    std::set<uint256> gotMissingForRemote(missingForRemote.begin(), missingForRemote.end());
    BOOST_CHECK(gotMissingForRemote == initOnly);
    BOOST_CHECK_EQUAL(askShortIds.size(), respOnly.size());

    std::vector<uint256> toAnnounce;
    BOOST_REQUIRE(respTr.ProcessReconcilDiff(peerOnResp, true, askShortIds, toAnnounce) == erlay::ReconResult::OK);
    std::set<uint256> gotAnnounced(toAnnounce.begin(), toAnnounce.end());
    BOOST_CHECK(gotAnnounced == respOnly);
    BOOST_CHECK_EQUAL(respTr.GetReconSetSize(peerOnResp), 0U);

    // (b) Sketch extension (reqsketchext) recovery
    // Queue 4 shared + 4 init-only (total 8) vs 4 shared + 8 resp-only (total 12); total diff = 12.
    // With q=0 override, initial cap = |12 - 8| = 4 (< 12) -> NEED_EXTENSION -> extended cap = 8?
    // Wait: let |12 - 6| = 6 (< 10 diff) -> initial cap 6 -> RespondToReqSketchExt doubles to 12 >= 10!
    for (uint32_t i = 0; i < 2; ++i) {
        const uint256 w = DeterministicWtxid(400 + i);
        BOOST_REQUIRE(initTr.AddTxToReconcile(peerOnInit, w));
        BOOST_REQUIRE(respTr.AddTxToReconcile(peerOnResp, w));
    }
    std::set<uint256> extInitOnly;
    for (uint32_t i = 0; i < 4; ++i) {
        const uint256 w = DeterministicWtxid(500 + i);
        extInitOnly.insert(w);
        BOOST_REQUIRE(initTr.AddTxToReconcile(peerOnInit, w));
    }
    std::set<uint256> extRespOnly;
    for (uint32_t i = 0; i < 6; ++i) {
        const uint256 w = DeterministicWtxid(600 + i);
        extRespOnly.insert(w);
        BOOST_REQUIRE(respTr.AddTxToReconcile(peerOnResp, w));
    }
    // Wait: local on resp = 2 + 6 = 8, remote on init = 2 + 4 = 6, diff = |8 - 6| = 2 -> ext = 4 (<10)
    // Make resp have 10 items (2 shared + 8 resp-only = 10) vs init 4 (2 shared + 2 init-only = 4) -> diff = 6, total diff = 10 -> extended cap = 12 >= 10!
    for (uint32_t i = 2; i < 4; ++i) {
        initTr.RemoveTxFromReconcile(peerOnInit, DeterministicWtxid(500 + i));
        extInitOnly.erase(DeterministicWtxid(500 + i));
    }
    for (uint32_t i = 6; i < 8; ++i) {
        const uint256 w = DeterministicWtxid(600 + i);
        extRespOnly.insert(w);
        BOOST_REQUIRE(respTr.AddTxToReconcile(peerOnResp, w));
    }

    BOOST_REQUIRE(initTr.BeginReconciliationNow(peerOnInit, setSize, qCoeff, /*q_override=*/0));
    BOOST_CHECK_EQUAL(setSize, 4);
    BOOST_REQUIRE(respTr.RespondToReqRecon(peerOnResp, setSize, qCoeff, sketchBytes, fb, t0 + 3000000LL) == erlay::ReconResult::OK);
    BOOST_CHECK_EQUAL(sketchBytes.size(), 6U * 4U);

    BOOST_REQUIRE(initTr.ProcessSketch(peerOnInit, sketchBytes, missingForRemote, askShortIds, fb) == erlay::ReconResult::NEED_EXTENSION);
    // Security check: extension round must reject stale/shrunk or >2x oversized sketches
    BOOST_CHECK(initTr.ProcessSketch(peerOnInit, sketchBytes, missingForRemote, askShortIds, fb) == erlay::ReconResult::PROTOCOL_ERROR);
    std::vector<unsigned char> tooLargeExt((6U * 2U + 1U) * 4U, 0);
    BOOST_CHECK(initTr.ProcessSketch(peerOnInit, tooLargeExt, missingForRemote, askShortIds, fb) == erlay::ReconResult::PROTOCOL_ERROR);

    BOOST_REQUIRE(respTr.RespondToReqSketchExt(peerOnResp, sketchBytes, fb) == erlay::ReconResult::OK);
    BOOST_CHECK_EQUAL(sketchBytes.size(), 12U * 4U);

    BOOST_REQUIRE(initTr.ProcessSketch(peerOnInit, sketchBytes, missingForRemote, askShortIds, fb) == erlay::ReconResult::OK);
    BOOST_CHECK(std::set<uint256>(missingForRemote.begin(), missingForRemote.end()) == extInitOnly);
    BOOST_CHECK_EQUAL(askShortIds.size(), extRespOnly.size());
    // Deduplicate ask_shortids in ProcessReconcilDiff
    std::vector<uint32_t> dupAsks = askShortIds;
    dupAsks.insert(dupAsks.end(), askShortIds.begin(), askShortIds.end());
    BOOST_REQUIRE(respTr.ProcessReconcilDiff(peerOnResp, true, dupAsks, toAnnounce) == erlay::ReconResult::OK);
    BOOST_CHECK_EQUAL(toAnnounce.size(), extRespOnly.size());
    BOOST_CHECK(std::set<uint256>(toAnnounce.begin(), toAnnounce.end()) == extRespOnly);

    // (c) Flood fallback when remote has 0 items, local has 0 items (zero amplification), or diff exceeds cap
    // Empty local set returns FLOOD_FALLBACK with empty sketch & empty fallback vector
    BOOST_CHECK(respTr.RespondToReqRecon(peerOnResp, /*remote_set_size=*/256, erlay::ERLAY_DEFAULT_Q, sketchBytes, fb, t0 + 6000000LL) == erlay::ReconResult::FLOOD_FALLBACK);
    BOOST_CHECK(sketchBytes.empty());
    BOOST_CHECK(fb.empty());

    // Cooldown rate-limit blocks immediate rapid inbound polling
    const uint256 fbTx1 = DeterministicWtxid(700);
    const uint256 fbTx2 = DeterministicWtxid(701);
    BOOST_REQUIRE(initTr.AddTxToReconcile(peerOnInit, fbTx1));
    BOOST_REQUIRE(respTr.AddTxToReconcile(peerOnResp, fbTx2));
    BOOST_CHECK(respTr.RespondToReqRecon(peerOnResp, /*remote_set_size=*/1, erlay::ERLAY_DEFAULT_Q, sketchBytes, fb, t0 + 6100000LL) == erlay::ReconResult::RATE_LIMITED);
    BOOST_CHECK(sketchBytes.empty());
    BOOST_CHECK(fb.empty());

    BOOST_CHECK(respTr.RespondToReqRecon(peerOnResp, /*remote_set_size=*/0, erlay::ERLAY_DEFAULT_Q, sketchBytes, fb, t0 + 9000000LL) == erlay::ReconResult::FLOOD_FALLBACK);
    BOOST_CHECK_EQUAL(fb.size(), 1U);
    BOOST_CHECK(fb[0] == fbTx2);
    BOOST_CHECK_EQUAL(respTr.GetReconSetSize(peerOnResp), 0U);
    initTr.RemoveTxFromReconcile(peerOnInit, fbTx1);

    // (d) Protocol violations & queue cap
    std::vector<uint256> dummyFb;
    std::vector<unsigned char> dummySk;
    BOOST_CHECK(initTr.RespondToReqRecon(peerOnInit, 1, erlay::ERLAY_DEFAULT_Q, dummySk, dummyFb, t0 + 12000000LL) == erlay::ReconResult::PROTOCOL_ERROR);
    BOOST_CHECK(respTr.RespondToReqRecon(peerOnResp, 1, erlay::ERLAY_MAX_Q + 1, dummySk, dummyFb, t0 + 12000000LL) == erlay::ReconResult::PROTOCOL_ERROR);
    std::vector<uint256> dummyAnn;
    std::vector<uint32_t> oversizedAsks(erlay::MAX_ERLAY_RECON_SET_SIZE + 1, 1);
    BOOST_CHECK(respTr.ProcessReconcilDiff(peerOnResp, true, oversizedAsks, dummyAnn) == erlay::ReconResult::PROTOCOL_ERROR);

    for (size_t i = 0; i < erlay::MAX_ERLAY_RECON_SET_SIZE; ++i) {
        BOOST_REQUIRE(initTr.AddTxToReconcile(peerOnInit, DeterministicWtxid(10000U + static_cast<uint32_t>(i))));
    }
    BOOST_CHECK(!initTr.AddTxToReconcile(peerOnInit, DeterministicWtxid(999999U)));

    initTr.ForgetPeer(peerOnInit);
    respTr.ForgetPeer(peerOnResp);
    BOOST_CHECK(!initTr.IsPeerRegistered(peerOnInit));
    BOOST_CHECK(!respTr.IsPeerRegistered(peerOnResp));
}

BOOST_AUTO_TEST_CASE(erlay_trickle_delay_prevents_early_disclosure)
{
    erlay::TxReconciliationTracker initTr;
    erlay::TxReconciliationTracker respTr;
    const NodeId peerOnInit = 201;
    const NodeId peerOnResp = 202;

    const uint64_t saltInit = initTr.PreRegisterPeer(peerOnInit);
    const uint64_t saltResp = respTr.PreRegisterPeer(peerOnResp);
    BOOST_REQUIRE(initTr.RegisterPeer(peerOnInit, /*is_peer_inbound=*/false, 1, saltResp));
    BOOST_REQUIRE(respTr.RegisterPeer(peerOnResp, /*is_peer_inbound=*/true, 1, saltInit));

    const int64_t t0 = 2000000000000LL;
    const uint256 trickledTx = DeterministicWtxid(901);
    const int64_t tEligible = t0 + 5000000LL;
    BOOST_REQUIRE(initTr.AddTxToReconcile(peerOnInit, trickledTx, tEligible));
    BOOST_REQUIRE(respTr.AddTxToReconcile(peerOnResp, trickledTx, tEligible));

    // Before trickle timer expires, outbound initiator must not advertise and inbound responder must not leak
    uint16_t setSize = 0;
    uint16_t q = 0;
    BOOST_CHECK(!initTr.MaybeBeginReconciliation(peerOnInit, t0 + 2000000LL, setSize, q));

    std::vector<unsigned char> sketchBytes;
    std::vector<uint256> fb;
    BOOST_CHECK(respTr.RespondToReqRecon(peerOnResp, /*remote_set_size=*/1, erlay::ERLAY_DEFAULT_Q, sketchBytes, fb, t0 + 2000000LL) == erlay::ReconResult::FLOOD_FALLBACK);
    BOOST_CHECK(sketchBytes.empty());
    BOOST_CHECK(fb.empty());
    BOOST_CHECK_EQUAL(respTr.GetReconSetSize(peerOnResp), 1U);

    // Once eligible_time_us and inbound cooldown elapse, both sides reconcile normally
    BOOST_REQUIRE(initTr.MaybeBeginReconciliation(peerOnInit, tEligible, setSize, q));
    BOOST_CHECK_EQUAL(setSize, 1U);
    BOOST_REQUIRE(respTr.RespondToReqRecon(peerOnResp, setSize, q, sketchBytes, fb, tEligible) == erlay::ReconResult::OK);

    std::vector<uint256> missingForRemote;
    std::vector<uint32_t> askShortIds;
    BOOST_REQUIRE(initTr.ProcessSketch(peerOnInit, sketchBytes, missingForRemote, askShortIds, fb) == erlay::ReconResult::OK);
    BOOST_CHECK(missingForRemote.empty());
    BOOST_CHECK(askShortIds.empty());

    std::vector<uint256> toAnnounce;
    BOOST_REQUIRE(respTr.ProcessReconcilDiff(peerOnResp, true, askShortIds, toAnnounce) == erlay::ReconResult::OK);
    BOOST_CHECK_EQUAL(initTr.GetReconSetSize(peerOnInit), 0U);
    BOOST_CHECK_EQUAL(respTr.GetReconSetSize(peerOnResp), 0U);
}

BOOST_AUTO_TEST_SUITE_END()
