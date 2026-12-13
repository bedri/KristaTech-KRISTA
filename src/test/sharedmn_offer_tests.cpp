// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "coins.h"
#include "evo/deterministicmns.h"
#include "evo/sharedmnoffer.h"
#include "key.h"
#include "masternode.h"
#include "script/standard.h"
#include "streams.h"
#include "test/test_kristatech.h"
#include "version.h"

#include <boost/test/unit_test.hpp>

using namespace sharedmn;

namespace {

constexpr int TIP_HEIGHT = 1000;
constexpr int64_t NOW = 1800000000;

struct OfferFixture : public BasicTestingSetup {
    CCoinsView dummy;
    CCoinsViewCache view{&dummy};

    COutPoint AddFunds(const CKey& key, CAmount amount, int height = TIP_HEIGHT - 100, bool fWitness = false)
    {
        const COutPoint out(GetRandHash(), 0);
        const CKeyID id = key.GetPubKey().GetID();
        const CScript spk = fWitness ? GetScriptForDestination(WitnessV0KeyHash(id)) : GetScriptForDestination(id);
        view.AddCoin(out, Coin(CTxOut(amount, spk), height, false, false), false);
        return out;
    }

    CSharedMNOffer MakeOffer(const CKey& key, const COutPoint& funds, int64_t created = NOW,
                             std::vector<uint16_t> shares = {4000, 3000, 3000}, uint8_t openSlots = 2)
    {
        CSharedMNOffer offer;
        offer.nNetworkMagic = GetActiveNetworkMagic();
        offer.coordinatorPubKey = key.GetPubKey();
        offer.nCsvLock = DEFAULT_OFFER_CSV_LOCK;
        offer.nAdminThreshold = 2;
        offer.nCollateral = CMasternode::GetMasternodeNodeCollateral(TIP_HEIGHT + 1);
        offer.nRefundFeeSat = dip3::DEFAULT_CTV_REFUND_FEE;
        offer.nOpenSlots = openSlots;
        offer.vSlotShareBps = std::move(shares);
        offer.nCreatedTime = created;
        offer.nExpiresAt = created + 3600;
        offer.fundsOutpoint = funds;
        offer.strContact = "bitcointalk: coordinator";
        BOOST_REQUIRE(offer.Sign(key));
        return offer;
    }

    static CKey NewKey()
    {
        CKey k;
        k.MakeNewKey(true);
        return k;
    }
};

} // namespace

BOOST_FIXTURE_TEST_SUITE(sharedmn_offer_tests, OfferFixture)

BOOST_AUTO_TEST_CASE(offer_serialization_package_and_signature)
{
    const CKey key = NewKey();
    const CSharedMNOffer offer = MakeOffer(key, AddFunds(key, 2000 * COIN));
    BOOST_CHECK(offer.GetSerializedSize() <= MAX_OFFER_SERIALIZED_SIZE);
    BOOST_CHECK_EQUAL(offer.GetCoordinatorShareAmount(), 1680 * COIN);

    // Binary round-trip keeps the ID and signature valid
    CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
    ss << offer;
    CSharedMNOffer rt;
    ss >> rt;
    BOOST_CHECK(ss.empty());
    BOOST_CHECK(rt.GetId() == offer.GetId());
    BOOST_CHECK(rt.VerifySignature());

    // Package round-trip (with whitespace / line breaks from copy-paste) and tamper detection
    const std::string pkg = EncodeOfferPackage(offer);
    BOOST_CHECK(pkg.rfind(OFFER_PACKAGE_PREFIX, 0) == 0);
    CSharedMNOffer decoded;
    std::string err;
    std::string wrapped = pkg;
    wrapped.insert(20, "\n  ");
    BOOST_REQUIRE_MESSAGE(DecodeOfferPackage(wrapped, decoded, err), err);
    BOOST_CHECK(decoded.GetId() == offer.GetId());

    std::string tampered = pkg;
    tampered[std::string(OFFER_PACKAGE_PREFIX).size() + 5] ^= 0x01;
    BOOST_CHECK(!DecodeOfferPackage(tampered, decoded, err));
    BOOST_CHECK(!DecodeOfferPackage("KTSM1:abc:00000000", decoded, err));
    BOOST_CHECK(!DecodeOfferPackage(std::string(OFFER_PACKAGE_PREFIX) + "!!!!:00000000", decoded, err));

    // Any field change invalidates the signature; a signature by another key is rejected
    CSharedMNOffer changed = offer;
    changed.nOpenSlots = 1;
    BOOST_CHECK(!changed.VerifySignature());
    const CKey other = NewKey();
    CSharedMNOffer wrongSigner = offer;
    BOOST_CHECK(!wrongSigner.Sign(other)); // key does not match coordinatorPubKey
    std::vector<unsigned char> foreignSig;
    BOOST_REQUIRE(other.Sign(offer.GetSignHash(), foreignSig));
    wrongSigner.vchSig = foreignSig;
    BOOST_CHECK(!wrongSigner.VerifySignature());
}

BOOST_AUTO_TEST_CASE(offer_context_free_rules)
{
    const CKey key = NewKey();
    const COutPoint funds = AddFunds(key, 2000 * COIN);
    std::string err;
    BOOST_CHECK_MESSAGE(CheckOfferContextFree(MakeOffer(key, funds), NOW, err), err);

    // Shares must be >= 2000 bps each and sum to 10000; 2..5 slots; open slots 1..n-1
    BOOST_CHECK(!CheckOfferContextFree(MakeOffer(key, funds, NOW, {8500, 1500}, 1), NOW, err));
    BOOST_CHECK(!CheckOfferContextFree(MakeOffer(key, funds, NOW, {5000, 4000}, 1), NOW, err));
    BOOST_CHECK(!CheckOfferContextFree(MakeOffer(key, funds, NOW, {10000}, 1), NOW, err));
    BOOST_CHECK(!CheckOfferContextFree(MakeOffer(key, funds, NOW, {5000, 5000}, 2), NOW, err));
    BOOST_CHECK(CheckOfferContextFree(MakeOffer(key, funds, NOW, {2000, 2000, 2000, 2000, 2000}, 4), NOW, err));

    // Expiry: must be in the future and at most 24h after creation; creation not in the future
    BOOST_CHECK(!CheckOfferContextFree(MakeOffer(key, funds, NOW - 7200), NOW, err));
    BOOST_CHECK(!CheckOfferContextFree(MakeOffer(key, funds, NOW + MAX_OFFER_CLOCK_SKEW_SECS + 60), NOW, err));
    {
        CSharedMNOffer longLived = MakeOffer(key, funds);
        longLived.nExpiresAt = longLived.nCreatedTime + MAX_OFFER_LIFETIME_SECS + 1;
        BOOST_REQUIRE(longLived.Sign(key));
        BOOST_CHECK(!CheckOfferContextFree(longLived, NOW, err));
    }

    // Contact must be printable ASCII and short; csv/admin_m/fee/network rules
    {
        CSharedMNOffer o = MakeOffer(key, funds);
        o.strContact = "line1\nline2";
        BOOST_REQUIRE(o.Sign(key));
        BOOST_CHECK(!CheckOfferContextFree(o, NOW, err));
    }
    {
        CSharedMNOffer o = MakeOffer(key, funds);
        o.nCsvLock = 0;
        BOOST_REQUIRE(o.Sign(key));
        BOOST_CHECK(!CheckOfferContextFree(o, NOW, err));
    }
    {
        CSharedMNOffer o = MakeOffer(key, funds);
        o.nAdminThreshold = 4;
        BOOST_REQUIRE(o.Sign(key));
        BOOST_CHECK(!CheckOfferContextFree(o, NOW, err));
    }
    {
        CSharedMNOffer o = MakeOffer(key, funds);
        o.nNetworkMagic ^= 0x01;
        BOOST_REQUIRE(o.Sign(key));
        BOOST_CHECK(!CheckOfferContextFree(o, NOW, err));
    }
    {
        CKey uncompressed;
        uncompressed.MakeNewKey(false);
        CSharedMNOffer o = MakeOffer(key, funds);
        o.coordinatorPubKey = uncompressed.GetPubKey();
        BOOST_CHECK(!o.Sign(uncompressed)); // uncompressed coordinator keys can never produce a valid offer
        BOOST_CHECK(!CheckOfferContextFree(o, NOW, err));
    }

    // Oversized contact cannot even be deserialized
    {
        CSharedMNOffer o = MakeOffer(key, funds);
        o.strContact = std::string(MAX_OFFER_CONTACT_LEN + 1, 'a');
        BOOST_REQUIRE(o.Sign(key));
        CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
        ss << o;
        CSharedMNOffer rt;
        BOOST_CHECK_THROW(ss >> rt, std::ios_base::failure);
    }
}

BOOST_AUTO_TEST_CASE(offer_proof_of_funds_rules)
{
    const CKey key = NewKey();
    std::string err;
    BOOST_CHECK_MESSAGE(CheckOfferContextual(MakeOffer(key, AddFunds(key, 1680 * COIN)), view, TIP_HEIGHT, err), err);
    BOOST_CHECK_MESSAGE(CheckOfferContextual(MakeOffer(key, AddFunds(key, 1680 * COIN, TIP_HEIGHT - 100, true)), view, TIP_HEIGHT, err), err);

    // Smaller than coordinator share, too few confirmations, missing, spent, owned by another key, wrong collateral
    BOOST_CHECK(!CheckOfferContextual(MakeOffer(key, AddFunds(key, 1680 * COIN - 1)), view, TIP_HEIGHT, err));
    BOOST_CHECK(!CheckOfferContextual(MakeOffer(key, AddFunds(key, 2000 * COIN, TIP_HEIGHT - OFFER_MIN_FUNDS_CONFS + 2)), view, TIP_HEIGHT, err));
    BOOST_CHECK(CheckOfferContextual(MakeOffer(key, AddFunds(key, 2000 * COIN, TIP_HEIGHT - OFFER_MIN_FUNDS_CONFS + 1)), view, TIP_HEIGHT, err));
    BOOST_CHECK(!CheckOfferContextual(MakeOffer(key, COutPoint(GetRandHash(), 0)), view, TIP_HEIGHT, err));
    const COutPoint spent = AddFunds(key, 2000 * COIN);
    view.SpendCoin(spent);
    BOOST_CHECK(!CheckOfferContextual(MakeOffer(key, spent), view, TIP_HEIGHT, err));
    const CKey other = NewKey();
    BOOST_CHECK(!CheckOfferContextual(MakeOffer(key, AddFunds(other, 2000 * COIN)), view, TIP_HEIGHT, err));
    {
        CSharedMNOffer o = MakeOffer(key, AddFunds(key, 2000 * COIN));
        o.nCollateral += COIN;
        BOOST_REQUIRE(o.Sign(key));
        BOOST_CHECK(!CheckOfferContextual(o, view, TIP_HEIGHT, err));
    }
}

BOOST_AUTO_TEST_CASE(offer_manager_limits_replacement_and_cleanup)
{
    CSharedMNOfferManager mgr;
    std::string err;
    const CKey key = NewKey();
    const COutPoint funds = AddFunds(key, 2000 * COIN);

    const CSharedMNOffer first = MakeOffer(key, funds, NOW - 60);
    BOOST_CHECK(mgr.AddOffer(first, OfferSource::P2P, view, TIP_HEIGHT, NOW, err) == OfferAddResult::ADDED);
    BOOST_CHECK(mgr.AddOffer(first, OfferSource::P2P, view, TIP_HEIGHT, NOW, err) == OfferAddResult::DUPLICATE);
    BOOST_CHECK(mgr.HaveOffer(first.GetId()));

    // Older offer from the same coordinator is stale; newer one replaces (e.g. fewer open slots)
    const CSharedMNOffer older = MakeOffer(key, funds, NOW - 120);
    BOOST_CHECK(mgr.AddOffer(older, OfferSource::P2P, view, TIP_HEIGHT, NOW, err) == OfferAddResult::STALE);
    const CSharedMNOffer newer = MakeOffer(key, funds, NOW, {4000, 3000, 3000}, 1);
    BOOST_CHECK(mgr.AddOffer(newer, OfferSource::LOCAL, view, TIP_HEIGHT, NOW, err) == OfferAddResult::REPLACED);
    BOOST_CHECK(!mgr.HaveOffer(first.GetId()));
    BOOST_CHECK_EQUAL(mgr.Size(), 1U);

    // A different key reusing the same funds outpoint cannot prove ownership
    const CKey thief = NewKey();
    BOOST_CHECK(mgr.AddOffer(MakeOffer(thief, funds, NOW), OfferSource::P2P, view, TIP_HEIGHT, NOW, err) == OfferAddResult::INVALID);

    // Invalid signatures are rejected as INVALID (peer penalty path)
    CSharedMNOffer forged = MakeOffer(NewKey(), funds, NOW);
    forged.nOpenSlots = 1;
    BOOST_CHECK(mgr.AddOffer(forged, OfferSource::P2P, view, TIP_HEIGHT, NOW, err) == OfferAddResult::INVALID);

    // Pool cap: fill to MAX_OFFERS_IN_POOL with distinct coordinators, next valid offer is dropped without penalty
    while (mgr.Size() < MAX_OFFERS_IN_POOL) {
        const CKey k = NewKey();
        BOOST_REQUIRE(mgr.AddOffer(MakeOffer(k, AddFunds(k, 2000 * COIN)), OfferSource::P2P, view, TIP_HEIGHT, NOW, err) == OfferAddResult::ADDED);
    }
    const CKey late = NewKey();
    BOOST_CHECK(mgr.AddOffer(MakeOffer(late, AddFunds(late, 2000 * COIN)), OfferSource::P2P, view, TIP_HEIGHT, NOW, err) == OfferAddResult::POOL_FULL);

    // Cleanup: spending the proof-of-funds UTXO (e.g. by funding the vault) removes the offer; expiry clears the rest
    view.SpendCoin(funds);
    BOOST_CHECK_EQUAL(mgr.RemoveStale(view, TIP_HEIGHT, NOW), 1U);
    BOOST_CHECK(!mgr.HaveOffer(newer.GetId()));
    BOOST_CHECK_EQUAL(mgr.Size(), MAX_OFFERS_IN_POOL - 1);
    BOOST_CHECK_EQUAL(mgr.RemoveStale(view, TIP_HEIGHT, NOW + 3601), MAX_OFFERS_IN_POOL - 1);
    BOOST_CHECK_EQUAL(mgr.Size(), 0U);
}

BOOST_AUTO_TEST_CASE(offer_transient_vs_invalid_classification)
{
    CSharedMNOfferManager mgr;
    std::string err;
    const CKey key = NewKey();
    const COutPoint funds = AddFunds(key, 2000 * COIN);

    // Transient failures must classify as TRANSIENT so peers are not DoS-banned on clock/tip/UTXO races
    BOOST_CHECK(mgr.AddOffer(MakeOffer(key, funds, NOW - 7200), OfferSource::P2P, view, TIP_HEIGHT, NOW, err) == OfferAddResult::TRANSIENT);
    BOOST_CHECK(mgr.AddOffer(MakeOffer(key, funds, NOW + MAX_OFFER_CLOCK_SKEW_SECS + 60), OfferSource::P2P, view, TIP_HEIGHT, NOW, err) == OfferAddResult::TRANSIENT);
    BOOST_CHECK(mgr.AddOffer(MakeOffer(key, COutPoint(GetRandHash(), 0)), OfferSource::P2P, view, TIP_HEIGHT, NOW, err) == OfferAddResult::TRANSIENT);
    BOOST_CHECK(mgr.AddOffer(MakeOffer(key, AddFunds(key, 2000 * COIN, TIP_HEIGHT - OFFER_MIN_FUNDS_CONFS + 2)), OfferSource::P2P, view, TIP_HEIGHT, NOW, err) == OfferAddResult::TRANSIENT);

    const COutPoint spent = AddFunds(key, 2000 * COIN);
    view.SpendCoin(spent);
    BOOST_CHECK(mgr.AddOffer(MakeOffer(key, spent), OfferSource::P2P, view, TIP_HEIGHT, NOW, err) == OfferAddResult::TRANSIENT);

    // Permanent structural/ownership/amount failures must still classify as INVALID
    const CKey thief = NewKey();
    BOOST_CHECK(mgr.AddOffer(MakeOffer(thief, funds, NOW), OfferSource::P2P, view, TIP_HEIGHT, NOW, err) == OfferAddResult::INVALID);
    BOOST_CHECK(mgr.AddOffer(MakeOffer(key, AddFunds(key, 1680 * COIN - 1)), OfferSource::P2P, view, TIP_HEIGHT, NOW, err) == OfferAddResult::INVALID);
    {
        CSharedMNOffer badCol = MakeOffer(key, funds, NOW);
        badCol.nCollateral += COIN;
        BOOST_REQUIRE(badCol.Sign(key));
        BOOST_CHECK(mgr.AddOffer(badCol, OfferSource::P2P, view, TIP_HEIGHT, NOW, err) == OfferAddResult::INVALID);
    }
    {
        CSharedMNOffer forged = MakeOffer(NewKey(), funds, NOW);
        forged.nOpenSlots = 1;
        BOOST_CHECK(mgr.AddOffer(forged, OfferSource::P2P, view, TIP_HEIGHT, NOW, err) == OfferAddResult::INVALID);
    }
}

BOOST_AUTO_TEST_CASE(offer_p2p_replacement_cooldown_and_prechecked_flag)
{
    CSharedMNOfferManager mgr;
    std::string err;
    const CKey key = NewKey();
    const COutPoint funds = AddFunds(key, 2000 * COIN);

    const CSharedMNOffer initial = MakeOffer(key, funds, NOW - OFFER_MIN_P2P_REPLACE_INTERVAL_SECS);
    BOOST_REQUIRE(mgr.AddOffer(initial, OfferSource::P2P, view, TIP_HEIGHT, NOW, err, /*fAlreadyCheckedContextFree=*/true) == OfferAddResult::ADDED);

    // P2P replacement within < OFFER_MIN_P2P_REPLACE_INTERVAL_SECS must be rejected as TRANSIENT
    const CSharedMNOffer tooSoon = MakeOffer(key, funds, NOW - OFFER_MIN_P2P_REPLACE_INTERVAL_SECS + 60, {4000, 3000, 3000}, 1);
    BOOST_CHECK(mgr.AddOffer(tooSoon, OfferSource::P2P, view, TIP_HEIGHT, NOW, err, /*fAlreadyCheckedContextFree=*/true) == OfferAddResult::TRANSIENT);
    BOOST_CHECK(mgr.HaveOffer(initial.GetId()));
    BOOST_CHECK(!mgr.HaveOffer(tooSoon.GetId()));

    // P2P replacement once cooldown elapses succeeds cleanly with fAlreadyCheckedContextFree=true
    const CSharedMNOffer allowed = MakeOffer(key, funds, NOW, {4000, 3000, 3000}, 1);
    BOOST_CHECK(mgr.AddOffer(allowed, OfferSource::P2P, view, TIP_HEIGHT, NOW, err, /*fAlreadyCheckedContextFree=*/true) == OfferAddResult::REPLACED);
    BOOST_CHECK(!mgr.HaveOffer(initial.GetId()));
    BOOST_CHECK(mgr.HaveOffer(allowed.GetId()));

    // Local wallet updates are exempt from the P2P replacement cooldown
    const CSharedMNOffer localUpdate = MakeOffer(key, funds, NOW + 10, {3000, 3500, 3500}, 2);
    BOOST_CHECK(mgr.AddOffer(localUpdate, OfferSource::LOCAL, view, TIP_HEIGHT, NOW + 10, err) == OfferAddResult::REPLACED);
}

BOOST_AUTO_TEST_SUITE_END()
