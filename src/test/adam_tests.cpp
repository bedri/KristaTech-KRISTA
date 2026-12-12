// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "adam.h"
#include "evo/deterministicmns.h"
#include "evo/rewardledger.h"
#include "arith_uint256.h"
#include "blocksignature.h"
#include "base58.h"
#include "chainparams.h"
#include "coins.h"
#include "consensus/merkle.h"
#include "consensus/tx_verify.h"
#include "consensus/upgrades.h"
#include "consensus/validation.h"
#include "crypto/bls.h"
#include "kernel.h"
#include "keystore.h"
#include "llmq.h"
#include "llmq_messages.h"
#include "main.h"
#include "masternode-payments.h"
#include "miner.h"
#include "net.h"
#include "net_processing.h"
#include "netmessagemaker.h"
#include "primitives/block.h"
#include "wallet/wallet.h"
#include "script/script.h"
#include "script/sign.h"
#include "script/standard.h"
#include "streams.h"
#include "test/test_kristatech.h"
#include "txmempool.h"
#include "uint256.h"
#include "validation_adam.h"

#include <boost/test/unit_test.hpp>
#include <atomic>
#include <set>
#include <thread>

namespace {
uint32_t SolveZeroCoinPoWForTest(const CPubKey& pk, const uint256& challengeHash, const uint256& target, const CBLSPubKey& blsPubKey)
{
    const unsigned int nWorkers = std::max(1U, std::min(16U, std::thread::hardware_concurrency()));
    if (nWorkers == 1) {
        for (uint32_t n = 0;; ++n) {
            if (ComputeZeroCoinRegistrationHash(n, challengeHash, pk, blsPubKey) <= target) {
                return n;
            }
        }
    }
    std::atomic<bool> found{false};
    std::atomic<uint32_t> bestNonce{0};
    std::vector<std::thread> workers;
    workers.reserve(nWorkers);
    for (unsigned int w = 0; w < nWorkers; ++w) {
        workers.emplace_back([&, w]() {
            for (uint32_t n = w; !found.load(std::memory_order_relaxed); n += nWorkers) {
                if (ComputeZeroCoinRegistrationHash(n, challengeHash, pk, blsPubKey) <= target) {
                    bestNonce.store(n, std::memory_order_relaxed);
                    found.store(true, std::memory_order_relaxed);
                    break;
                }
            }
        });
    }
    for (auto& t : workers) {
        t.join();
    }
    return bestNonce.load();
}
CBLSPubKey DeriveTestBlsPubKey(const CKey& key)
{
    return CBLSPubKey(DeriveBLSFromCKey(key));
}
CScript PrependTestV4Bls(const CKey& key, const CScript& innerScript)
{
    CBLSSecretKey blsSk = DeriveBLSFromCKey(key);
    CBLSPubKey blsPk(blsSk);
    CBLSSignature blsPoP;
    BOOST_REQUIRE(blsPoP.SignPoP(blsSk));
    CScript out;
    out << std::vector<unsigned char>(blsPk.begin(), blsPk.end())
        << std::vector<unsigned char>(blsPoP.begin(), blsPoP.end())
        << OP_2DROP;
    out.insert(out.end(), innerScript.begin(), innerScript.end());
    return out;
}
CScript BuildTestCoinLockScript(const CKey& key, int64_t lockHeight, bool fWithV4Bls = true)
{
    const CPubKey pk = key.GetPubKey();
    CScript inner = CScript() << std::vector<unsigned char>(pk.begin(), pk.end())
                              << OP_DROP
                              << CScriptNum(lockHeight) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                              << OP_DUP << OP_HASH160 << ToByteVector(pk.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
    return fWithV4Bls ? PrependTestV4Bls(key, inner) : inner;
}
CScript BuildTestPoWLockScript(const CKey& key, const uint256& chHash, uint32_t nNonce, int64_t lockHeight, bool fWithV4Bls = true)
{
    const CPubKey pk = key.GetPubKey();
    std::vector<unsigned char> vchNonce = {
        static_cast<unsigned char>(nNonce & 0xff),
        static_cast<unsigned char>((nNonce >> 8) & 0xff),
        static_cast<unsigned char>((nNonce >> 16) & 0xff),
        static_cast<unsigned char>((nNonce >> 24) & 0xff)
    };
    CScript inner = CScript() << vchNonce
                              << std::vector<unsigned char>(chHash.begin(), chHash.end())
                              << std::vector<unsigned char>(pk.begin(), pk.end())
                              << OP_DROP << OP_DROP << OP_DROP
                              << CScriptNum(lockHeight) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                              << OP_DUP << OP_HASH160 << ToByteVector(pk.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
    return fWithV4Bls ? PrependTestV4Bls(key, inner) : inner;
}
void SignZeroCoinTxForTest(CMutableTransaction& mtx, const CKey& key)
{
    if (mtx.vin.empty() || mtx.vout.empty()) {
        return;
    }
    std::vector<unsigned char> nonce;
    uint256 challengeHash;
    CPubKey pubkey;
    int64_t lockTime = 0;
    CKeyID pubkeyHash;
    CBLSPubKey blsPk;
    CBLSSignature blsPoP;
    if (!MatchPoWLockRegistration(mtx.vout[0].scriptPubKey, nonce, challengeHash, pubkey, lockTime, pubkeyHash, &blsPk, &blsPoP)) {
        return;
    }
    const uint256 sighash = ComputeZeroCoinOwnerAuthHash(pubkey, blsPk, challengeHash, lockTime);
    std::vector<unsigned char> vchSig;
    if (key.Sign(sighash, vchSig)) {
        mtx.vin[0].scriptSig = CScript() << vchSig;
    }
}
struct ScopedChainParams {
    CBaseChainParams::Network prevNetwork;
    explicit ScopedChainParams(CBaseChainParams::Network network) : prevNetwork(Params().NetworkID()) {
        SelectParams(network);
    }
    ~ScopedChainParams() {
        SelectParams(prevNetwork);
    }
};
} // namespace

BOOST_FIXTURE_TEST_SUITE(adam_tests, TestingSetup)

BOOST_AUTO_TEST_CASE(adam_pow_limits_test)
{
    // Test GetZeroCoinPoWLimit (HashX11KVS + KTIP-0016 Free Entry: 15/12/8 zero bits)
    uint256 mainZeroLimit = GetZeroCoinPoWLimit("main");
    uint256 testZeroLimit = GetZeroCoinPoWLimit("test");
    uint256 regtestZeroLimit = GetZeroCoinPoWLimit("regtest");
    BOOST_CHECK_EQUAL(mainZeroLimit.GetHex(), uint256S("0001ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff").GetHex());
    BOOST_CHECK_EQUAL(testZeroLimit.GetHex(), uint256S("000fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff").GetHex());
    BOOST_CHECK_EQUAL(regtestZeroLimit.GetHex(), uint256S("00ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff").GetHex());

    // Domain commitment & determinism: KRZC/SYBILV4 Zero-Coin hash commits to nonce, pubkey, and BLS pubkey
    {
        CKey domKey;
        domKey.MakeNewKey(true);
        CKey otherKey;
        otherKey.MakeNewKey(true);
        const CBLSPubKey domBls = DeriveTestBlsPubKey(domKey);
        const CBLSPubKey otherBls = DeriveTestBlsPubKey(otherKey);
        const uint256 domChal = uint256S("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
        const uint256 h0 = ComputeZeroCoinRegistrationHash(42, domChal, domKey.GetPubKey(), domBls);
        BOOST_CHECK(h0 == ComputeZeroCoinRegistrationHash(42, domChal, domKey.GetPubKey(), domBls));
        BOOST_CHECK(h0 != ComputeZeroCoinRegistrationHash(43, domChal, domKey.GetPubKey(), domBls));
        BOOST_CHECK(h0 != ComputeZeroCoinRegistrationHash(42, domChal, domKey.GetPubKey(), otherBls));
    }
}

BOOST_AUTO_TEST_CASE(adam_pow_registration_script_matching_test)
{
    // Construct a valid PoW Registration script
    uint32_t nonce = 12345;
    uint256 challengeHash = uint256S("11223344556677889900aabbccddeeff11223344556677889900aabbccddeeff");
    CKey key;
    key.MakeNewKey(true);
    CPubKey pubkey = key.GetPubKey();
    int64_t locktime = 5000;

    CDataStream ssNonce(SER_NETWORK, PROTOCOL_VERSION);
    ssNonce << nonce;

    CScript scriptPubKey = CScript() << std::vector<unsigned char>(ssNonce.begin(), ssNonce.end())
                                     << std::vector<unsigned char>(challengeHash.begin(), challengeHash.end())
                                     << std::vector<unsigned char>(pubkey.begin(), pubkey.end())
                                     << OP_DROP << OP_DROP << OP_DROP
                                     << CScriptNum(locktime) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                     << OP_DUP << OP_HASH160 << ToByteVector(pubkey.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;

    std::vector<unsigned char> nonceOut;
    uint256 challengeOut;
    CPubKey pubkeyOut;
    int64_t lockTimeOut = 0;
    CKeyID pubkeyHashOut;

    bool matchResult = MatchPoWLockRegistration(scriptPubKey, nonceOut, challengeOut, pubkeyOut, lockTimeOut, pubkeyHashOut);
    BOOST_CHECK(matchResult);
    BOOST_CHECK(pubkeyOut == pubkey);
    BOOST_CHECK_EQUAL(lockTimeOut, locktime);
    BOOST_CHECK(challengeOut == challengeHash);
    BOOST_CHECK(pubkeyHashOut == pubkey.GetID());

    // Must not match Coin-Lock registration
    BOOST_CHECK(!MatchCoinLockRegistration(scriptPubKey, pubkeyOut, lockTimeOut, pubkeyHashOut));

    // Verify Solver recognizes PoW-Lock registration script as TX_ADAM_POWLOCK
    txnouttype whichType;
    std::vector< std::vector<unsigned char> > vSolutions;
    BOOST_CHECK(Solver(scriptPubKey, whichType, vSolutions));
    BOOST_CHECK_EQUAL(whichType, TX_ADAM_POWLOCK);
}

BOOST_AUTO_TEST_CASE(adam_coin_lock_registration_script_matching_test)
{
    CKey key;
    key.MakeNewKey(true);
    CPubKey pubkey = key.GetPubKey();
    int64_t locktime = 12000;

    CScript coinLockScript = CScript() << std::vector<unsigned char>(pubkey.begin(), pubkey.end())
                                       << OP_DROP
                                       << CScriptNum(locktime) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                       << OP_DUP << OP_HASH160 << ToByteVector(pubkey.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;

    CPubKey pubkeyOut;
    int64_t lockTimeOut = 0;
    CKeyID pubkeyHashOut;

    BOOST_CHECK(MatchCoinLockRegistration(coinLockScript, pubkeyOut, lockTimeOut, pubkeyHashOut));
    BOOST_CHECK(pubkeyOut == pubkey);
    BOOST_CHECK_EQUAL(lockTimeOut, locktime);
    BOOST_CHECK(pubkeyHashOut == pubkey.GetID());

    // Must not match PoW-Lock registration
    std::vector<unsigned char> nonceOut;
    uint256 challengeOut;
    BOOST_CHECK(!MatchPoWLockRegistration(coinLockScript, nonceOut, challengeOut, pubkeyOut, lockTimeOut, pubkeyHashOut));

    // Verify Solver recognizes Coin-Lock registration script as TX_ADAM_COINLOCK
    txnouttype whichType;
    std::vector< std::vector<unsigned char> > vSolutions;
    BOOST_CHECK(Solver(coinLockScript, whichType, vSolutions));
    BOOST_CHECK_EQUAL(whichType, TX_ADAM_COINLOCK);

    // Negative tests: standard P2PKH and malformed scripts must not match
    CScript p2pkhScript = GetScriptForDestination(pubkey.GetID());
    BOOST_CHECK(!MatchCoinLockRegistration(p2pkhScript, pubkeyOut, lockTimeOut, pubkeyHashOut));
    BOOST_CHECK(!MatchPoWLockRegistration(p2pkhScript, nonceOut, challengeOut, pubkeyOut, lockTimeOut, pubkeyHashOut));

    // Malformed Coin-Lock script with invalid 20-byte push instead of 33/65-byte pubkey
    CScript invalidPubKeyScript = CScript() << ToByteVector(pubkey.GetID())
                                            << OP_DROP
                                            << CScriptNum(locktime) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                            << OP_DUP << OP_HASH160 << ToByteVector(pubkey.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;
    BOOST_CHECK(!MatchCoinLockRegistration(invalidPubKeyScript, pubkeyOut, lockTimeOut, pubkeyHashOut));
}

BOOST_AUTO_TEST_CASE(adam_zero_coin_pow_tx_validation_test)
{
    // Construct a Zero-Coin PoW Registration Transaction with Sentinel Prevout
    uint32_t nonce = 67890;
    uint256 challengeHash = uint256S("aabbccddeeff11223344556677889900aabbccddeeff11223344556677889900");
    CKey key;
    key.MakeNewKey(true);
    CPubKey pubkey = key.GetPubKey();
    int64_t locktime = 6000;

    CDataStream ssNonce(SER_NETWORK, PROTOCOL_VERSION);
    ssNonce << nonce;

    CScript scriptPubKey = CScript() << std::vector<unsigned char>(ssNonce.begin(), ssNonce.end())
                                     << std::vector<unsigned char>(challengeHash.begin(), challengeHash.end())
                                     << std::vector<unsigned char>(pubkey.begin(), pubkey.end())
                                     << OP_DROP << OP_DROP << OP_DROP
                                     << CScriptNum(locktime) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                     << OP_DUP << OP_HASH160 << ToByteVector(pubkey.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;

    CMutableTransaction mtx;
    mtx.nVersion = 1;
    mtx.nLockTime = 0;

    // Sentinel input (zero-coin registration input with non-null dummy outpoint 0000...0001:0)
    CTxIn txin;
    txin.prevout = COutPoint(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);
    mtx.vin.push_back(txin);

    // Output with 0 value
    CTxOut txout(0, scriptPubKey);
    mtx.vout.push_back(txout);

    CTransaction tx(mtx);
    CValidationState state;

    // CheckTransaction and IsZeroCoinPoWTransaction must accept Zero-Coin PoW Registration transaction
    bool checkRes = CheckTransaction(tx, state);
    BOOST_CHECK_MESSAGE(checkRes, "CheckTransaction should accept Zero-Coin PoW Registration transaction");
    BOOST_CHECK_MESSAGE(IsZeroCoinPoWTransaction(tx), "IsZeroCoinPoWTransaction must return true for 0x01:0 sentinel outpoint");

    // Multi-output Zero-Coin PoW transaction must be rejected
    CMutableTransaction mtxMulti(mtx);
    mtxMulti.vout.push_back(txout);
    CTransaction txMulti(mtxMulti);
    CValidationState stateMulti;
    BOOST_CHECK(!IsZeroCoinPoWTransaction(txMulti));
    BOOST_CHECK(!CheckTransaction(txMulti, stateMulti));
}

BOOST_AUTO_TEST_CASE(adam_deterministic_keys_test)
{
    std::set<CPubKey> pubkeys;
    for (int i = 0; i < 15; ++i) {
        CKey key = GetAdamDeterministicKey(i);
        BOOST_CHECK(key.IsValid());
        BOOST_CHECK(key.IsCompressed());

        CPubKey pubkey = GetAdamDeterministicPubKey(i);
        BOOST_CHECK(pubkey.IsValid());
        BOOST_CHECK(pubkey.IsCompressed());
        BOOST_CHECK(key.GetPubKey() == pubkey);

        pubkeys.insert(pubkey);
    }
    // All 15 deterministic bootstrap keys must be distinct
    BOOST_CHECK_EQUAL(pubkeys.size(), 15U);
}

BOOST_AUTO_TEST_CASE(adam_node_selection_test)
{
    ScopedChainParams regtestParams(CBaseChainParams::REGTEST);

    uint256 seed1 = uint256S("0123456789abcdef0123456789abcdef0123456789abcdef0123456789abcdef");
    std::vector<CPubKey> miners1;
    CPubKey coordinator1;

    BOOST_CHECK(SelectAdamNodes(seed1, Params().GetConsensus(), miners1, coordinator1));
    BOOST_CHECK_EQUAL(miners1.size(), 10U);
    BOOST_CHECK(coordinator1.IsValid());

    std::set<CPubKey> uniqueMiners(miners1.begin(), miners1.end());
    BOOST_CHECK_EQUAL(uniqueMiners.size(), 10U);
    // Coordinator must be distinct from the 10 elected miners
    BOOST_CHECK_EQUAL(uniqueMiners.count(coordinator1), 0U);

    // Determinism check: identical seed must elect identical miners in identical order and identical coordinator
    std::vector<CPubKey> miners1Repeat;
    CPubKey coordinator1Repeat;
    BOOST_CHECK(SelectAdamNodes(seed1, Params().GetConsensus(), miners1Repeat, coordinator1Repeat));
    BOOST_CHECK(miners1 == miners1Repeat);
    BOOST_CHECK(coordinator1 == coordinator1Repeat);

    // Different seed must produce a different election ordering
    uint256 seed2 = uint256S("fedcba9876543210fedcba9876543210fedcba9876543210fedcba9876543210");
    std::vector<CPubKey> miners2;
    CPubKey coordinator2;
    BOOST_CHECK(SelectAdamNodes(seed2, Params().GetConsensus(), miners2, coordinator2));
    BOOST_CHECK_EQUAL(miners2.size(), 10U);
    BOOST_CHECK(miners1 != miners2 || coordinator1 != coordinator2);
}

BOOST_AUTO_TEST_CASE(adam_puzzle_algorithms_and_3permutation_test)
{
    const std::vector<std::string> expectedNames = {
        "blake", "bmw", "groestl", "jh", "keccak", "skein",
        "luffa", "cubehash", "shavite", "simd", "echo", "X11KVS",
        "DoubleSHA256", "hamsi", "fugue", "shabal", "whirlpool", "haval"
    };

    std::string sampleInput = "KRISTA_ADAM_PUZZLE_TEST_VECTOR_2026";
    std::set<uint256> distinctHashes;

    for (int algo = 0; algo < 18; ++algo) {
        BOOST_CHECK_EQUAL(GetAdamPuzzleAlgoName(algo), expectedNames[algo]);
        uint256 h1 = CalculateAdamPuzzleHash(algo,
            reinterpret_cast<const unsigned char*>(sampleInput.data()),
            reinterpret_cast<const unsigned char*>(sampleInput.data() + sampleInput.size()));
        uint256 h2 = CalculateAdamPuzzleHash(algo,
            reinterpret_cast<const unsigned char*>(sampleInput.data()),
            reinterpret_cast<const unsigned char*>(sampleInput.data() + sampleInput.size()));
        BOOST_CHECK(!h1.IsNull());
        BOOST_CHECK(h1 == h2);
        distinctHashes.insert(h1);
    }
    // All 18 algorithms must produce distinct hashes for the same input
    BOOST_CHECK_EQUAL(distinctHashes.size(), 18U);
    BOOST_CHECK_EQUAL(GetAdamPuzzleAlgoName(99), "DoubleSHA256");

    // Verify 3-Permutation algorithm selection (algo1 != algo2 != algo3 in 0..17)
    uint256 hashPrevBlock = uint256S("000000112233445566778899aabbccddeeff00112233445566778899aabbccdd");
    for (int i = 0; i < 15; ++i) {
        CPubKey minerKey = GetAdamDeterministicPubKey(i);
        int algo1 = -1, algo2 = -1, algo3 = -1;
        GetAdam3PermutationAlgos(hashPrevBlock, minerKey, algo1, algo2, algo3);
        BOOST_CHECK(algo1 >= 0 && algo1 < 18);
        BOOST_CHECK(algo2 >= 0 && algo2 < 18);
        BOOST_CHECK(algo3 >= 0 && algo3 < 18);
        BOOST_CHECK_NE(algo1, algo2);
        BOOST_CHECK_NE(algo1, algo3);
        BOOST_CHECK_NE(algo2, algo3);

        // Determinism check
        int r1 = -1, r2 = -1, r3 = -1;
        GetAdam3PermutationAlgos(hashPrevBlock, minerKey, r1, r2, r3);
        BOOST_CHECK_EQUAL(algo1, r1);
        BOOST_CHECK_EQUAL(algo2, r2);
        BOOST_CHECK_EQUAL(algo3, r3);
    }
}

BOOST_AUTO_TEST_CASE(adam_vrf_and_coordinator_sig_test)
{
    CKey coordKey = GetAdamDeterministicKey(0);
    CPubKey coordPubKey = coordKey.GetPubKey();
    CBLSSecretKey blsKey = DeriveBLSFromCKey(coordKey);

    CKey otherKey = GetAdamDeterministicKey(1);
    CPubKey otherPubKey = otherKey.GetPubKey();

    uint256 prevSeed = uint256S("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    uint256 wrongSeed = uint256S("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb");

    std::vector<unsigned char> vchProof;
    BOOST_CHECK(SignBLSWithECDSAFallback(prevSeed, coordKey, blsKey, vchProof, GetBLSDomainTag(BLSDomain::ADAM_VRF)));
    BOOST_CHECK(!vchProof.empty());

    // Valid VRF proof
    BOOST_CHECK(VerifyAdamVRFProof(prevSeed, vchProof, coordPubKey));
    // Wrong seed or wrong coordinator key or empty proof must fail
    BOOST_CHECK(!VerifyAdamVRFProof(wrongSeed, vchProof, coordPubKey));
    BOOST_CHECK(!VerifyAdamVRFProof(prevSeed, vchProof, otherPubKey));
    BOOST_CHECK(!VerifyAdamVRFProof(prevSeed, std::vector<unsigned char>(), coordPubKey));

    // Coordinator block header signature test
    CBlockHeader header;
    header.nVersion = 12;
    header.hashPrevBlock = prevSeed;
    header.hashMerkleRoot = uint256S("cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc");
    header.nTime = 1780000000;
    header.nBits = 0x207fffff;
    header.nNonce = 42;
    header.vAdamVRFProof = vchProof;

    BOOST_CHECK(SignBLSWithECDSAFallback(header.GetHash(), coordKey, blsKey, header.vAdamCoordinatorSig, GetBLSDomainTag(BLSDomain::ADAM_COORD)));
    BOOST_CHECK(VerifyAdamCoordinatorSig(header, coordPubKey));
    BOOST_CHECK(!VerifyAdamCoordinatorSig(header, otherPubKey));

    // Tampering with header invalidates coordinator signature
    header.nNonce = 43;
    BOOST_CHECK(!VerifyAdamCoordinatorSig(header, coordPubKey));
}

BOOST_AUTO_TEST_CASE(adam_verify_solution_v11_and_v12_test)
{
    ScopedChainParams regtestParams(CBaseChainParams::REGTEST);

    uint256 hashPrevBlock = uint256S("1111111111111111111111111111111111111111111111111111111111111111");
    uint256 hashAdamSeed = uint256S("2222222222222222222222222222222222222222222222222222222222222222");

    std::vector<CPubKey> vMiners;
    CPubKey coordinator;
    BOOST_REQUIRE(SelectAdamNodes(hashAdamSeed, Params().GetConsensus(), vMiners, coordinator));
    BOOST_REQUIRE_GE(vMiners.size(), 1U);

    CPubKey electedMinerPubKey = vMiners[0];
    CKey electedMinerKey;
    for (int i = 0; i < 15; ++i) {
        CKey k = GetAdamDeterministicKey(i);
        if (k.GetPubKey() == electedMinerPubKey) {
            electedMinerKey = k;
            break;
        }
    }
    BOOST_REQUIRE(electedMinerKey.IsValid());
    CBLSSecretKey blsMinerKey = DeriveBLSFromCKey(electedMinerKey);

    uint32_t nNonce = 777;
    CDataStream ssInput(SER_GETHASH, 0);
    ssInput << hashAdamSeed;
    ssInput << electedMinerPubKey;
    ssInput << nNonce;

    // Version 12 (3-Permutation mode)
    int algo1 = -1, algo2 = -1, algo3 = -1;
    GetAdam3PermutationAlgos(hashPrevBlock, electedMinerPubKey, algo1, algo2, algo3);
    int i_factor = 1; // minerIdx == 0 -> i_factor = 1
    uint256 hash3 = CalculateAdamPuzzleHash(algo3,
        reinterpret_cast<const unsigned char*>(&ssInput[0]),
        reinterpret_cast<const unsigned char*>(&ssInput[0]) + ssInput.size());
    uint256 multiplied1 = ArithToUint256(UintToArith256(hash3) * i_factor);
    uint256 hash2 = CalculateAdamPuzzleHash(algo2, multiplied1.begin(), multiplied1.begin() + 32);
    uint256 multiplied2 = ArithToUint256(UintToArith256(hash2) * i_factor);
    uint256 puzzleHashV12 = CalculateAdamPuzzleHash(algo1, multiplied2.begin(), multiplied2.begin() + 32);

    std::vector<unsigned char> vchSigV12;
    BOOST_CHECK(SignBLSWithECDSAFallback(puzzleHashV12, electedMinerKey, blsMinerKey, vchSigV12, GetBLSDomainTag(BLSDomain::ADAM_SOL)));

    CDataStream ssSolV12(SER_NETWORK, PROTOCOL_VERSION);
    ssSolV12 << nNonce << vchSigV12;
    std::vector<unsigned char> vchSolutionV12(ssSolV12.begin(), ssSolV12.end());

    BOOST_CHECK(VerifyAdamSolution(hashPrevBlock, hashAdamSeed, electedMinerPubKey, vchSolutionV12, 0x207fffff, 12, 500));

    // Negative checks: single-algo solution must not pass V12 verification, and non-elected miner key must fail V12
    uint256 singleAlgoHash = CalculateAdamPuzzleHash(12,
        reinterpret_cast<const unsigned char*>(&ssInput[0]),
        reinterpret_cast<const unsigned char*>(&ssInput[0]) + ssInput.size());
    std::vector<unsigned char> vchSigSingle;
    BOOST_CHECK(SignBLSWithECDSAFallback(singleAlgoHash, electedMinerKey, blsMinerKey, vchSigSingle, GetBLSDomainTag(BLSDomain::ADAM_SOL)));
    CDataStream ssSolSingle(SER_NETWORK, PROTOCOL_VERSION);
    ssSolSingle << nNonce << vchSigSingle;
    std::vector<unsigned char> vchSolutionSingle(ssSolSingle.begin(), ssSolSingle.end());

    BOOST_CHECK(!VerifyAdamSolution(hashPrevBlock, hashAdamSeed, electedMinerPubKey, vchSolutionSingle, 0x207fffff, 12, 500));
    BOOST_CHECK(!VerifyAdamSolution(hashPrevBlock, hashAdamSeed, coordinator, vchSolutionV12, 0x207fffff, 12, 500));
    BOOST_CHECK(!VerifyAdamSolution(hashPrevBlock, hashAdamSeed, electedMinerPubKey, std::vector<unsigned char>(), 0x207fffff, 12, 500));
}

BOOST_AUTO_TEST_CASE(adam_v12_pre_modeld_early_rotation_rejected_k2_test)
{
    ScopedChainParams regtestParams(CBaseChainParams::REGTEST);

    // Insert a temporary parent block index at height 50 (< Regtest UPGRADE_MODELD = 450, or ensure !IsModelDActive)
    uint256 parentHash = uint256S("7777777777777777777777777777777777777777777777777777777777777777");
    CBlockIndex* pindexParent = new CBlockIndex();
    pindexParent->phashBlock = nullptr;
    pindexParent->nHeight = 50;
    pindexParent->nTime = 1780000000;
    pindexParent->nBits = 0x207fffff;

    {
        LOCK(cs_main);
        auto res = mapBlockIndex.insert(std::make_pair(parentHash, pindexParent));
        pindexParent->phashBlock = &(res.first->first);
    }
    struct CleanupParentIndex {
        uint256 h;
        CBlockIndex* p;
        ~CleanupParentIndex() {
            LOCK(cs_main);
            mapBlockIndex.erase(h);
            delete p;
        }
    } cleanup{parentHash, pindexParent};

    // C-2: Pre-ModelD nVersion=12 header and block MUST be rejected at height 51 (< UPGRADE_MODELD = 200)
    {
        CBlock blkPre;
        blkPre.nVersion = 12;
        blkPre.hashPrevBlock = parentHash;
        blkPre.nTime = pindexParent->nTime + 30;
        blkPre.nBits = 0x207fffff;
        CMutableTransaction cbPre;
        cbPre.vin.resize(1);
        cbPre.vin[0].prevout.SetNull();
        cbPre.vin[0].scriptSig = CScript() << 51 << OP_0;
        cbPre.vout.resize(1);
        cbPre.vout[0].nValue = 50 * COIN;
        cbPre.vout[0].scriptPubKey = CScript() << OP_TRUE;
        blkPre.vtx.push_back(cbPre);
        blkPre.hashMerkleRoot = BlockMerkleRoot(blkPre);

        CValidationState stHdrPre;
        BOOST_CHECK(!ContextualCheckBlockHeader(blkPre, stHdrPre, pindexParent, false));
        BOOST_CHECK_EQUAL(stHdrPre.GetRejectReason(), "bad-version");

        CValidationState stBlkPre;
        BOOST_CHECK(!CheckBlock(blkPre, stBlkPre, false, false, false));
        BOOST_CHECK_EQUAL(stBlkPre.GetRejectReason(), "bad-version");
    }

    // Advance parent height to 199 so nHeight=200 has UPGRADE_MODELD active and !IsAdamActive(199) gives seed=parentHash
    pindexParent->nHeight = 199;
    const int nHeight = pindexParent->nHeight + 1;
    BOOST_REQUIRE(IsModelDActive(nHeight));

    const uint256 adamSeed = GetAdamSeed(pindexParent);
    std::vector<CPubKey> vExpectedMiners;
    CPubKey expectedCoordinator;
    BOOST_REQUIRE(SelectAdamNodes(adamSeed, Params().GetConsensus(), vExpectedMiners, expectedCoordinator, nHeight));
    BOOST_REQUIRE_GE(vExpectedMiners.size(), 2U);

    auto findDetKey = [](const CPubKey& pk) -> CKey {
        for (int i = 0; i < 20; ++i) {
            CKey k = GetAdamDeterministicKey(i);
            if (k.GetPubKey() == pk) return k;
        }
        return CKey();
    };

    const uint256 regPowLimit = Params().GetConsensus().powLimit;
    auto makeV12Sol = [&](size_t idx, const CPubKey& minerPk) -> std::vector<unsigned char> {
        CKey k = findDetKey(minerPk);
        BOOST_REQUIRE(k.IsValid());
        CBLSSecretKey bls = DeriveBLSFromCKey(k);
        int a1 = -1, a2 = -1, a3 = -1;
        GetAdam3PermutationAlgos(parentHash, minerPk, a1, a2, a3);
        int factor = (int)idx + 1;
        uint32_t nonce = 1;
        uint256 pHash;
        for (;; ++nonce) {
            CDataStream ssIn(SER_GETHASH, 0);
            ssIn << adamSeed << minerPk << nonce;
            uint256 h3 = CalculateAdamPuzzleHash(a3,
                reinterpret_cast<const unsigned char*>(&ssIn[0]),
                reinterpret_cast<const unsigned char*>(&ssIn[0]) + ssIn.size());
            uint256 m1 = ArithToUint256(UintToArith256(h3) * factor);
            uint256 h2 = CalculateAdamPuzzleHash(a2, m1.begin(), m1.begin() + 32);
            uint256 m2 = ArithToUint256(UintToArith256(h2) * factor);
            pHash = CalculateAdamPuzzleHash(a1, m2.begin(), m2.begin() + 32);
            if (UintToArith256(pHash) <= UintToArith256(regPowLimit)) {
                break;
            }
        }
        std::vector<unsigned char> sig;
        BOOST_REQUIRE(SignBLSWithECDSAFallback(pHash, k, bls, sig, GetBLSDomainTag(BLSDomain::ADAM_SOL)));
        CDataStream ssSol(SER_NETWORK, PROTOCOL_VERSION);
        ssSol << nonce << sig;
        return std::vector<unsigned char>(ssSol.begin(), ssSol.end());
    };

    CBlock baseBlock;
    baseBlock.nVersion = 12;
    baseBlock.hashPrevBlock = parentHash;
    baseBlock.nBits = 0x207fffff;
    baseBlock.nNonce = 0;
    baseBlock.vAdamMiners = vExpectedMiners;
    std::map<CPubKey, std::vector<unsigned char>> mapSols;
    for (size_t i = 0; i < vExpectedMiners.size(); ++i) {
        auto sol = makeV12Sol(i, vExpectedMiners[i]);
        baseBlock.vAdamSolutions.push_back(sol);
        mapSols[vExpectedMiners[i]] = sol;
    }

    CMutableTransaction cb;
    cb.vin.resize(1);
    cb.vin[0].prevout.SetNull();
    cb.vin[0].scriptSig = CScript() << nHeight << OP_0;
    cb.vout.resize(1);
    cb.vout[0].nValue = 50 * COIN;
    cb.vout[0].scriptPubKey = CScript() << OP_TRUE;
    baseBlock.vtx.push_back(cb);
    baseBlock.hashMerkleRoot = BlockMerkleRoot(baseBlock);

    // 1) At t = +30s (< 45s), primary coordinator MUST succeed, whereas committee member front-running MUST fail!
    {
        CBlock blkPrimary = baseBlock;
        blkPrimary.nTime = pindexParent->nTime + 30;
        CKey coordKey = findDetKey(expectedCoordinator);
        BOOST_REQUIRE(coordKey.IsValid());
        CBLSSecretKey coordBls = DeriveBLSFromCKey(coordKey);
        BOOST_REQUIRE(SignBLSWithECDSAFallback(adamSeed, coordKey, coordBls, blkPrimary.vAdamVRFProof, GetBLSDomainTag(BLSDomain::ADAM_VRF)));
        BOOST_REQUIRE(SignBLSWithECDSAFallback(blkPrimary.GetHash(), coordKey, coordBls, blkPrimary.vAdamCoordinatorSig, GetBLSDomainTag(BLSDomain::ADAM_COORD)));
        CValidationState st;
        BOOST_CHECK(CheckBlock(blkPrimary, st, false, true, true));
    }
    {
        CBlock blkFrontRun = baseBlock;
        blkFrontRun.nTime = pindexParent->nTime + 30;
        CPubKey rogueSigner = (vExpectedMiners[0] != expectedCoordinator) ? vExpectedMiners[0] : vExpectedMiners[1];
        CKey rogueKey = findDetKey(rogueSigner);
        BOOST_REQUIRE(rogueKey.IsValid());
        CBLSSecretKey rogueBls = DeriveBLSFromCKey(rogueKey);
        BOOST_REQUIRE(SignBLSWithECDSAFallback(adamSeed, rogueKey, rogueBls, blkFrontRun.vAdamVRFProof, GetBLSDomainTag(BLSDomain::ADAM_VRF)));
        BOOST_REQUIRE(SignBLSWithECDSAFallback(blkFrontRun.GetHash(), rogueKey, rogueBls, blkFrontRun.vAdamCoordinatorSig, GetBLSDomainTag(BLSDomain::ADAM_COORD)));
        CValidationState st;
        BOOST_CHECK(!CheckBlock(blkFrontRun, st, false, true, true));
    }

    // 2) At t = +45s (>= ADAM_FALLBACK_COORDINATOR_TIMEOUT_SECS), PoBLS XOR-ranked fallback coordinator MUST succeed!
    {
        CBlock blkFallback = baseBlock;
        blkFallback.nTime = pindexParent->nTime + 45;
        CPubKey activeFallback, prevFallback;
        int rotIdx = 0;
        const std::vector<CPubKey> vFbCands = GetAdamFallbackCoordinatorCandidates(
            nHeight, expectedCoordinator, vExpectedMiners, pindexParent);
        const std::map<CPubKey, std::vector<unsigned char>> emptySolutions;
        BOOST_REQUIRE(GetAdamFallbackCoordinatorForSlot(adamSeed, nHeight, 45, vFbCands, emptySolutions, activeFallback, prevFallback, rotIdx, pindexParent));
        CKey fbKey = findDetKey(activeFallback);
        BOOST_REQUIRE(fbKey.IsValid());
        CBLSSecretKey fbBls = DeriveBLSFromCKey(fbKey);
        BOOST_REQUIRE(SignBLSWithECDSAFallback(adamSeed, fbKey, fbBls, blkFallback.vAdamVRFProof, GetBLSDomainTag(BLSDomain::ADAM_VRF)));
        BOOST_REQUIRE(SignBLSWithECDSAFallback(blkFallback.GetHash(), fbKey, fbBls, blkFallback.vAdamCoordinatorSig, GetBLSDomainTag(BLSDomain::ADAM_COORD)));
        CValidationState st;
        BOOST_CHECK(CheckBlock(blkFallback, st, false, true, true));
    }
}

BOOST_AUTO_TEST_CASE(adam_zerocoin_mempool_check_no_abort_k3_test)
{
    ScopedChainParams regParams(CBaseChainParams::REGTEST);

    CTxMemPool testPool(CFeeRate(1000));
    testPool.setSanityCheck(1.0);

    CKey key;
    key.MakeNewKey(true);
    CPubKey pubkey = key.GetPubKey();
    CBLSPubKey blsPk = DeriveTestBlsPubKey(key);
    uint256 challengeHash = uint256S("1234567890abcdef1234567890abcdef1234567890abcdef1234567890abcdef");
    uint256 zeroCoinTarget = GetZeroCoinPoWLimit(Params().NetworkIDString());
    uint32_t nonce = SolveZeroCoinPoWForTest(pubkey, challengeHash, zeroCoinTarget, blsPk);
    CScript regScript = BuildTestPoWLockScript(key, challengeHash, nonce, 3500);

    CMutableTransaction mtx;
    mtx.nVersion = 1;
    mtx.vin.push_back(CTxIn(COutPoint(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0)));
    mtx.vout.push_back(CTxOut(0, regScript));
    SignZeroCoinTxForTest(mtx, key);
    CTransaction tx(mtx);
    BOOST_REQUIRE(IsZeroCoinPoWTransaction(tx));

    CTxMemPoolEntry entry(tx, 0, 1780000000, 0.0, 100, true, 0, false, 1);
    BOOST_CHECK(testPool.addUnchecked(tx.GetHash(), entry));

    uint256 tipHash = uint256S("5555555555555555555555555555555555555555555555555555555555555555");
    CBlockIndex chalIndex;
    chalIndex.nHeight = 99;
    chalIndex.phashBlock = &challengeHash;
    CBlockIndex tipIndex;
    tipIndex.nHeight = 100;
    tipIndex.pprev = &chalIndex;
    tipIndex.phashBlock = &tipHash;
    tipIndex.BuildSkip();
    {
        LOCK(cs_main);
        mapBlockIndex[challengeHash] = &chalIndex;
        mapBlockIndex[tipHash] = &tipIndex;
    }

    CCoinsView coinsDummy;
    CCoinsViewCache coinsView(&coinsDummy);
    coinsView.SetBestBlock(tipHash);
    BOOST_CHECK(!coinsView.HaveCoin(tx.vin[0].prevout));

    // Must not trigger SIGABRT on sentinel input 0x01:0 across HaveCoin, CheckInputs, and UpdateCoins
    testPool.check(&coinsView);

    {
        LOCK(cs_main);
        mapBlockIndex.erase(tipHash);
        mapBlockIndex.erase(challengeHash);
    }
}

BOOST_AUTO_TEST_CASE(adam_cooperative_pos_cosigning_roundtrip_k4_test)
{
    CKey stakerKey, coordKey, attackerKey;
    stakerKey.MakeNewKey(true);
    coordKey.MakeNewKey(true);
    attackerKey.MakeNewKey(true);
    CPubKey stakerPubKey = stakerKey.GetPubKey();
    CPubKey coordPubKey = coordKey.GetPubKey();

    CBasicKeyStore stakerKeystore;
    stakerKeystore.AddKey(stakerKey);
    CBasicKeyStore coordKeystore;
    coordKeystore.AddKey(coordKey);
    CBasicKeyStore attackerKeystore;
    attackerKeystore.AddKey(attackerKey);

    // Construct a P2PKH coinstake draft PoS block
    CBlock draft;
    draft.nVersion = 12;
    draft.hashPrevBlock = uint256S("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
    draft.nTime = 1780000030;
    draft.nBits = 0x207fffff;
    draft.nNonce = 0;

    CMutableTransaction txCoinbase;
    txCoinbase.vin.push_back(CTxIn(COutPoint(), CScript() << 250 << OP_0));
    txCoinbase.vout.push_back(CTxOut());

    CMutableTransaction txCoinStake;
    std::vector<unsigned char> dummyInputSig(71, 0x30);
    CScript p2pkhScriptSig = CScript() << dummyInputSig << ToByteVector(stakerPubKey);
    txCoinStake.vin.push_back(CTxIn(uint256S("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb"), 0, p2pkhScriptSig));
    txCoinStake.vout.push_back(CTxOut(0, CScript())); // Empty vout[0] PoS marker
    txCoinStake.vout.push_back(CTxOut(100 * COIN, GetScriptForDestination(stakerPubKey.GetID())));

    draft.vtx.push_back(txCoinbase);
    draft.vtx.push_back(txCoinStake);
    draft.hashMerkleRoot = BlockMerkleRoot(draft);
    BOOST_REQUIRE(draft.IsProofOfStake());

    // 1. Staker signs request authorization
    const uint256 reqHash = ComputePoSCoordRequestHash(draft, coordPubKey);
    std::vector<unsigned char> authSig;
    BOOST_CHECK(!SignPoSCoordRequest(draft, reqHash, coordKeystore, authSig));
    BOOST_CHECK(!SignPoSCoordRequest(draft, reqHash, attackerKeystore, authSig));
    BOOST_REQUIRE(SignPoSCoordRequest(draft, reqHash, stakerKeystore, authSig));
    BOOST_CHECK(VerifyPoSCoordRequestAuth(draft, reqHash, authSig, true));
    BOOST_CHECK(!VerifyPoSCoordRequestAuth(draft, reqHash, authSig, false)); // P2PKH disabled check

    // 2. Coordinator slot guard allows idempotent retry of reqHash and rejects competing reqHash2 on Mainnet
    {
        ScopedChainParams mainParams(CBaseChainParams::MAIN);
        uint256 slotParent = uint256S("efefefefefefefefefefefefefefefefefefefefefefefefefefefefefefefef");
        uint256 reqHash2 = uint256S("dededededededededededededededededededededededededededededededede");
        BOOST_CHECK(AcquireCoordinatorProposalSlot(slotParent, coordPubKey, reqHash, true));
        BOOST_CHECK(AcquireCoordinatorProposalSlot(slotParent, coordPubKey, reqHash, true));  // Idempotent retry allowed
        BOOST_CHECK(!AcquireCoordinatorProposalSlot(slotParent, coordPubKey, reqHash2, true)); // Competing block blocked
    }

    // 3. Coordinator signs VRF proof first, then header signature; Staker attaches and signs final vchBlockSig
    const uint256 adamSeed = uint256S("9999999999999999999999999999999999999999999999999999999999999999");
    CBLSSecretKey coordBls = DeriveBLSFromCKey(coordKey);
    CBlock coordSigned = draft;
    BOOST_REQUIRE(SignBLSWithECDSAFallback(adamSeed, coordKey, coordBls, coordSigned.vAdamVRFProof, GetBLSDomainTag(BLSDomain::ADAM_VRF)));
    BOOST_REQUIRE(SignBLSWithECDSAFallback(coordSigned.GetHash(), coordKey, coordBls, coordSigned.vAdamCoordinatorSig, GetBLSDomainTag(BLSDomain::ADAM_COORD)));

    // Request hash must remain identical even after VRF/Coordinator signatures are attached
    BOOST_CHECK_EQUAL(reqHash.GetHex(), ComputePoSCoordRequestHash(coordSigned, coordPubKey).GetHex());

    CBlock finalBlock = draft;
    finalBlock.vAdamVRFProof = coordSigned.vAdamVRFProof;
    finalBlock.vAdamCoordinatorSig = coordSigned.vAdamCoordinatorSig;
    BOOST_CHECK(VerifyAdamVRFProof(adamSeed, finalBlock.vAdamVRFProof, coordPubKey));
    BOOST_CHECK(VerifyAdamCoordinatorSig(finalBlock, coordPubKey));

    BOOST_REQUIRE(SignBlock(finalBlock, stakerKeystore));
    BOOST_CHECK(VerifyAdamCoordinatorSig(finalBlock, coordPubKey));
    BOOST_CHECK(CheckBlockSignature(finalBlock, true));

    // 4. Verify RecordSeenPoSCoordReq stores clean draft header + seed so forged vAdamCoordinatorSig cannot poison cache
    {
        LOCK(cs_pos_coord_sigs);
        mapSeenPoSCoordReqs.erase(reqHash);
    }
    BOOST_CHECK(RecordSeenPoSCoordReq(reqHash, coordPubKey, draft, adamSeed));
    BOOST_CHECK(!RecordSeenPoSCoordReq(reqHash, coordPubKey, draft, adamSeed)); // Duplicate ignored

    CSeenPoSCoordReqEntry trackedReq;
    {
        LOCK(cs_pos_coord_sigs);
        auto itReq = mapSeenPoSCoordReqs.find(reqHash);
        BOOST_REQUIRE(itReq != mapSeenPoSCoordReqs.end());
        trackedReq = itReq->second;
        mapSeenPoSCoordReqs.erase(itReq);
    }
    BOOST_CHECK(trackedReq.targetCoordinator == coordPubKey);
    BOOST_CHECK_EQUAL(trackedReq.adamSeed.GetHex(), adamSeed.GetHex());

    CBlockHeader reconstructed = trackedReq.draftHeader;
    reconstructed.vAdamVRFProof = coordSigned.vAdamVRFProof;
    reconstructed.vAdamCoordinatorSig = coordSigned.vAdamCoordinatorSig;
    BOOST_CHECK(VerifyAdamCoordinatorSig(reconstructed, trackedReq.targetCoordinator));

    // Forged coordinator signature signed over a different hash (even with same BLS pubkey!) must fail header verification
    std::vector<unsigned char> forgedCoordSig;
    BOOST_REQUIRE(SignBLSWithECDSAFallback(uint256S("abababababababababababababababababababababababababababababababab"),
                                           coordKey, coordBls, forgedCoordSig, GetBLSDomainTag(BLSDomain::ADAM_COORD)));
    reconstructed.vAdamCoordinatorSig = forgedCoordSig;
    BOOST_CHECK(!VerifyAdamCoordinatorSig(reconstructed, trackedReq.targetCoordinator));

    // 5. Verify shared CMinerRegistrationSlotGuard mutual exclusion
    {
        CMinerRegistrationSlotGuard slot1;
        BOOST_CHECK(slot1.fAcquired);
        {
            CMinerRegistrationSlotGuard slot2;
            BOOST_CHECK(!slot2.fAcquired);
        }
        BOOST_CHECK(!TryAcquireMinerRegistrationSlot());
    }
    {
        CMinerRegistrationSlotGuard slot3;
        BOOST_CHECK(slot3.fAcquired);
    }

    // 6. Verify TestBlockValidity gracefully rejects stale pindexPrev / pcoinsTip mismatch instead of hitting ConnectBlock assert
    {
        LOCK(cs_main);
        CBlockIndex staleIndex;
        uint256 staleHash = uint256S("deadbeefdeadbeefdeadbeefdeadbeefdeadbeefdeadbeefdeadbeefdeadbeef");
        staleIndex.phashBlock = &staleHash;
        staleIndex.nHeight = 0;
        CValidationState staleState;
        BOOST_CHECK(!TestBlockValidity(staleState, finalBlock, &staleIndex, false, false));
    }
}

BOOST_AUTO_TEST_CASE(rev44_hardening_llmq_regcache_zerocoin_and_ping_test)
{
    // 1. Dynamic Active-MN-Scaled LLMQ Quorum Sizing (Section 2: 5 -> 9 -> 11 -> 15) & BFT Thresholds
    {
        ScopedChainParams mainParams(CBaseChainParams::MAIN);
        BOOST_CHECK_EQUAL(llmq::GetTargetQuorumSize(0, 120), 5); // Block 0 stays 5
        BOOST_CHECK_EQUAL(llmq::GetTargetQuorumSize(1, 0), 5);
        BOOST_CHECK_EQUAL(llmq::GetTargetQuorumSize(1, 8), 5);
        BOOST_CHECK_EQUAL(llmq::GetTargetQuorumSize(1, 24), 5);
        BOOST_CHECK_EQUAL(llmq::GetTargetQuorumSize(1, 25), 9);
        BOOST_CHECK_EQUAL(llmq::GetTargetQuorumSize(1, 49), 9);
        BOOST_CHECK_EQUAL(llmq::GetTargetQuorumSize(1, 50), 11);
        BOOST_CHECK_EQUAL(llmq::GetTargetQuorumSize(1, 99), 11);
        BOOST_CHECK_EQUAL(llmq::GetTargetQuorumSize(1, 100), 15);
        BOOST_CHECK_EQUAL(llmq::GetTargetQuorumSize(1, 250), 15);

        const uint256 blockHash = uint256S("1234567890abcdef1234567890abcdef1234567890abcdef1234567890abcdef");
        const int sizes[4] = {5, 9, 11, 15};
        for (int qSize : sizes) {
            llmq::CQuorum quorum;
            quorum.nHeight = 2500;
            quorum.quorumHash = uint256S("fedcba0987654321fedcba0987654321fedcba0987654321fedcba0987654321");
            std::vector<CKey> mnKeys(qSize);
            std::vector<CBLSSecretKey> blsKeys(qSize);
            for (int i = 0; i < qSize; ++i) {
                mnKeys[i].MakeNewKey(true);
                blsKeys[i] = DeriveBLSFromCKey(mnKeys[i]);
                COutPoint out(uint256S("0101010101010101010101010101010101010101010101010101010101010101"), (uint32_t)i);
                quorum.members.emplace_back(out, mnKeys[i].GetPubKey());
            }
            const int threshold = (int)llmq::GetQuorumThreshold(qSize);
            std::vector<std::pair<COutPoint, std::vector<unsigned char>>> vShares;
            for (int i = 0; i < threshold - 1; ++i) {
                std::vector<unsigned char> vchSig;
                BOOST_REQUIRE(SignBLSWithECDSAFallback(blockHash, mnKeys[i], blsKeys[i], vchSig, GetBLSDomainTag(BLSDomain::LLMQ_BLOCK)));
                vShares.emplace_back(quorum.members[i].collateralOutpoint, vchSig);
            }
            llmq::CQuorumSignature qsigFail;
            BOOST_CHECK(!llmq::BuildCompactQuorumSignature(blockHash, quorum, vShares, qsigFail)); // threshold - 1 must fail

            std::vector<unsigned char> vchThreshSig;
            BOOST_REQUIRE(SignBLSWithECDSAFallback(blockHash, mnKeys[threshold - 1], blsKeys[threshold - 1], vchThreshSig, GetBLSDomainTag(BLSDomain::LLMQ_BLOCK)));
            vShares.emplace_back(quorum.members[threshold - 1].collateralOutpoint, vchThreshSig);
            llmq::CQuorumSignature qsig;
            BOOST_REQUIRE(llmq::BuildCompactQuorumSignature(blockHash, quorum, vShares, qsig)); // exact V4 threshold (4/5, 7/9, 8/11, 11/15) must pass!
            BOOST_CHECK_EQUAL(qsig.nFormat, llmq::CQuorumSignature::FORMAT_HYBRID_BOOTSTRAP_BLS);

            // Also verify 0x02 compact O(1) 99-byte mode when members have on-chain PoP-verified blsPubKey
            llmq::CQuorum popQuorum = quorum;
            llmq::CQuorumSignature qCompact;
            qCompact.nFormat = llmq::CQuorumSignature::FORMAT_COMPACT_AGG_BLS;
            std::vector<CBLSSignature> vAgg;
            for (int i = 0; i < qSize; ++i) {
                popQuorum.members[i].blsPubKey = CBLSPubKey(blsKeys[i]);
                if (i < threshold) {
                    CBLSSignature s;
                    BOOST_REQUIRE(s.Sign(blsKeys[i], blockHash, GetBLSDomainTag(BLSDomain::LLMQ_BLOCK)));
                    vAgg.push_back(s);
                    qCompact.nSignerMask |= static_cast<uint16_t>(1u << i);
                }
            }
            qCompact.nAggMask = qCompact.nSignerMask;
            qCompact.aggSig = CBLSSignature::Aggregate(vAgg);
            CDataStream ssC(SER_NETWORK, PROTOCOL_VERSION);
            ssC << qCompact;
            BOOST_CHECK_EQUAL(ssC.size(), 99U);
            BOOST_CHECK(qCompact.Verify(blockHash, popQuorum));
        }
    }

    // 2. CAdamBlockRegStateCache LevelDB Serialization Roundtrip (Section 3)
    {
        CKey k1, k2;
        k1.MakeNewKey(true);
        k2.MakeNewKey(true);

        CAdamBlockRegStateCache cacheIn;
        cacheIn.hashBestBlock = uint256S("1111111111111111111111111111111111111111111111111111111111111111");
        cacheIn.cachedGenesisHash = uint256S("0000050d4a94e97a9491c2ddde1251ff040772fee943e653fe583d5737e4d5e3");
        cacheIn.vBootstrapBlockKeys.push_back(std::make_pair(cacheIn.hashBestBlock, k1.GetPubKey()));

        CCachedBlockRegEntry regEntry;
        regEntry.isCoinLock = false;
        regEntry.outpoint = COutPoint(uint256S("2222222222222222222222222222222222222222222222222222222222222222"), 0);
        regEntry.nValue = 10 * COIN;
        regEntry.pubkey = k2.GetPubKey();
        regEntry.lockTime = 3500;
        regEntry.challenge = cacheIn.cachedGenesisHash;
        cacheIn.vRecentBlockRegs.push_back(std::make_pair(cacheIn.hashBestBlock, std::vector<CCachedBlockRegEntry>{regEntry}));

        CDataStream ss(SER_DISK, CLIENT_VERSION);
        ss << cacheIn;

        CAdamBlockRegStateCache cacheOut;
        ss >> cacheOut;
        BOOST_CHECK_EQUAL(cacheOut.hashBestBlock.GetHex(), cacheIn.hashBestBlock.GetHex());
        BOOST_CHECK_EQUAL(cacheOut.cachedGenesisHash.GetHex(), cacheIn.cachedGenesisHash.GetHex());
        BOOST_REQUIRE_EQUAL(cacheOut.vBootstrapBlockKeys.size(), 1U);
        BOOST_CHECK_EQUAL(cacheOut.vBootstrapBlockKeys[0].first.GetHex(), cacheIn.hashBestBlock.GetHex());
        BOOST_CHECK(cacheOut.vBootstrapBlockKeys[0].second == k1.GetPubKey());
        BOOST_CHECK_EQUAL(cacheOut.vRecentBlockRegs.size(), 1U);
        BOOST_REQUIRE_EQUAL(cacheOut.vRecentBlockRegs[0].second.size(), 1U);
        BOOST_CHECK_EQUAL(cacheOut.vRecentBlockRegs[0].second[0].nValue, 10 * COIN);
        BOOST_CHECK_EQUAL(cacheOut.vRecentBlockRegs[0].second[0].lockTime, 3500);
        BOOST_CHECK(cacheOut.vRecentBlockRegs[0].second[0].pubkey == k2.GetPubKey());
    }

    // 3. Fair Zero-Coin PoW (< 13 Funded Validators, No Alphabetical Truncation), LevelDB Reg Cache Roundtrip + LOCKTIME_THRESHOLD Guard (Sections 3, 4 & 6)
    {
        ScopedChainParams testParams(CBaseChainParams::TESTNET);
        LOCK(cs_main);
        CCoinsView dummyView;
        CCoinsViewCache testCoins(&dummyView);

        const int nOrigHeight = chainActive.Height();
        CBlockIndex* pOrigTip = chainActive.Tip();
        std::unique_ptr<CBlockIndex> tempGenesis;
        uint256 tempGenesisHash;
        if (!pOrigTip) {
            tempGenesisHash = Params().GenesisBlock().GetHash();
            tempGenesis.reset(new CBlockIndex(Params().GenesisBlock()));
            tempGenesis->nHeight = 0;
            tempGenesis->pprev = nullptr;
            auto gIns = mapBlockIndex.insert(std::make_pair(tempGenesisHash, tempGenesis.get()));
            tempGenesis->phashBlock = &(gIns.first->first);
            tempGenesis->BuildSkip();
            chainActive.SetTip(tempGenesis.get());
        }
        CBlockIndex* pBaseTip = chainActive.Tip();
        BOOST_REQUIRE(pBaseTip != nullptr);

        std::vector<uint256> vAddedHashes(31);
        std::vector<CBlockIndex*> vAddedIndices(31, nullptr);
        CBlockIndex* pPrev = pBaseTip;

        std::vector<CKey> vZeroCoinKeys(16);
        for (int i = 0; i < 16; ++i) {
            vZeroCoinKeys[i].MakeNewKey(true);
        }
        CKey badUnixLockKey;
        badUnixLockKey.MakeNewKey(true);

        static const COutPoint zeroCoinSentinel(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);
        const uint256 zeroCoinTarget = GetZeroCoinPoWLimit(Params().NetworkIDString());

        auto makePoWRegScript = [&](const CKey& k, const uint256& chHash, int64_t lockHeight) -> CScript {
            const CBLSPubKey blsPk = DeriveTestBlsPubKey(k);
            uint32_t nNonce = SolveZeroCoinPoWForTest(k.GetPubKey(), chHash, zeroCoinTarget, blsPk);
            return BuildTestPoWLockScript(k, chHash, nNonce, lockHeight);
        };

        for (int i = 0; i < 18; ++i) {
            const int h = pBaseTip->nHeight + 1 + i;
            const uint256 freshChallenge = pPrev->GetBlockHash();
            CBlock blk;
            blk.nVersion = 12;
            blk.hashPrevBlock = freshChallenge;
            blk.nTime = pPrev->nTime + 30;
            blk.nNonce = (uint32_t)(i + 1);
            CMutableTransaction cb;
            cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
            cb.vout.push_back(CTxOut(0, CScript()));
            blk.vtx.push_back(cb);

            if (i < 16) {
                CMutableTransaction ztx;
                ztx.vin.push_back(CTxIn(zeroCoinSentinel));
                ztx.vout.push_back(CTxOut(0, makePoWRegScript(vZeroCoinKeys[i], freshChallenge, h + 260)));
                SignZeroCoinTxForTest(ztx, vZeroCoinKeys[i]);
                blk.vtx.push_back(ztx);
            } else if (i == 16) {
                // Attempt LOCKTIME_THRESHOLD Unix timestamp bypass (500,000,100)
                CMutableTransaction badTx;
                badTx.vin.push_back(CTxIn(zeroCoinSentinel));
                badTx.vout.push_back(CTxOut(0, makePoWRegScript(badUnixLockKey, freshChallenge, LOCKTIME_THRESHOLD + 100)));
                SignZeroCoinTxForTest(badTx, badUnixLockKey);
                blk.vtx.push_back(badTx);
            }
            blk.hashMerkleRoot = BlockMerkleRoot(blk);
            vAddedHashes[i] = blk.GetHash();

            CBlockIndex* pIdx = new CBlockIndex(blk);
            pIdx->nHeight = h;
            pIdx->pprev = pPrev;
            auto ins = mapBlockIndex.insert(std::make_pair(vAddedHashes[i], pIdx));
            pIdx->phashBlock = &(ins.first->first);
            pIdx->BuildSkip();
            vAddedIndices[i] = pIdx;
            chainActive.SetTip(pIdx);

            RegisterBlockAdamActivity(blk, h, &testCoins);
            pPrev = pIdx;
        }

        // Flush to LevelDB and reload via InitializeAdamMinerRegCache(false) to verify cold-start persistence without disk blocks!
        BOOST_CHECK(FlushAdamMinerRegCacheToDisk(chainActive.Tip()->GetBlockHash()));
        InitializeAdamMinerRegCache(false);

        const int nEvalHeight = chainActive.Height();
        // Funded count is 0 (< 13), so ALL 16 Zero-Coin PoW miners (> 13, up to MAX_ZEROCOIN_BOOTSTRAP_MINERS_V2 = 16)
        // must be admitted without alphabetical truncation at 13, while badUnixLockKey (>= LOCKTIME_THRESHOLD) MUST be rejected!
        size_t nExplicit = 0, nFunded = 0;
        std::vector<CPubKey> poolWith16Zero = GetAdamMinerPool(nEvalHeight, &testCoins, nullptr, nullptr, &nExplicit, &nFunded);
        BOOST_CHECK_EQUAL(nFunded, 0U);
        for (int i = 0; i < 16; ++i) {
            BOOST_CHECK(std::find(poolWith16Zero.begin(), poolWith16Zero.end(), vZeroCoinKeys[i].GetPubKey()) != poolWith16Zero.end());
        }
        BOOST_CHECK(std::find(poolWith16Zero.begin(), poolWith16Zero.end(), badUnixLockKey.GetPubKey()) == poolWith16Zero.end());

        // Now add 13 funded Coin-Lock validators (250 KRISTA each, 1 per block) and verify Zero-Coin PoW keys are cleanly phased out!
        std::vector<CKey> vFundedKeys(13);
        for (int i = 0; i < 13; ++i) {
            const int hCl = pPrev->nHeight + 1;
            CBlock fundedBlk;
            fundedBlk.nVersion = 12;
            fundedBlk.hashPrevBlock = pPrev->GetBlockHash();
            fundedBlk.nTime = pPrev->nTime + 30;
            fundedBlk.nNonce = (uint32_t)(19 + i);
            CMutableTransaction cb2;
            cb2.vin.push_back(CTxIn(COutPoint(), CScript() << hCl << OP_0));
            cb2.vout.push_back(CTxOut(0, CScript()));
            fundedBlk.vtx.push_back(cb2);

            vFundedKeys[i].MakeNewKey(true);
            CScript clScript = BuildTestCoinLockScript(vFundedKeys[i], hCl + 2900);
            CMutableTransaction ftx;
            ftx.vin.push_back(CTxIn(COutPoint(uint256S("4400000000000000000000000000000000000000000000000000000000000000"), (uint32_t)i)));
            ftx.vout.push_back(CTxOut(MINER_REGISTRATION_LOCK_AMOUNT, clScript));
            CTransaction ftxConst(ftx);
            fundedBlk.vtx.push_back(ftxConst);
            testCoins.AddCoin(COutPoint(ftxConst.GetHash(), 0), Coin(ftxConst.vout[0], hCl, false, false), true);

            fundedBlk.hashMerkleRoot = BlockMerkleRoot(fundedBlk);
            vAddedHashes[18 + i] = fundedBlk.GetHash();
            CBlockIndex* pIdxCl = new CBlockIndex(fundedBlk);
            pIdxCl->nHeight = hCl;
            pIdxCl->pprev = pPrev;
            auto insCl = mapBlockIndex.insert(std::make_pair(vAddedHashes[18 + i], pIdxCl));
            pIdxCl->phashBlock = &(insCl.first->first);
            pIdxCl->BuildSkip();
            vAddedIndices[18 + i] = pIdxCl;
            chainActive.SetTip(pIdxCl);

            RegisterBlockAdamActivity(fundedBlk, hCl, &testCoins);
            pPrev = pIdxCl;
        }

        size_t nFundedAfter = 0;
        std::vector<CPubKey> poolAfterFunded = GetAdamMinerPool(pPrev->nHeight, &testCoins, nullptr, nullptr, nullptr, &nFundedAfter);
        BOOST_CHECK_EQUAL(nFundedAfter, 13U);
        for (int i = 0; i < 13; ++i) {
            BOOST_CHECK(std::find(poolAfterFunded.begin(), poolAfterFunded.end(), vFundedKeys[i].GetPubKey()) != poolAfterFunded.end());
        }
        // Free Entry Zero-Coin keys remain admitted unconditionally up to maxZeroCoinCap (240)
        // even when 13+ Coin-Lock miners are active (competing for the 4 Free Entry seats).
        for (int i = 0; i < 16; ++i) {
            BOOST_CHECK(std::find(poolAfterFunded.begin(), poolAfterFunded.end(), vZeroCoinKeys[i].GetPubKey()) != poolAfterFunded.end());
        }

        // Restore chainActive and mapBlockIndex cleanly
        chainActive.SetTip(pOrigTip);
        for (int i = 0; i < 31; ++i) {
            mapBlockIndex.erase(vAddedHashes[i]);
            delete vAddedIndices[i];
        }
        if (tempGenesis) {
            mapBlockIndex.erase(tempGenesisHash);
        }
        (void)nOrigHeight;
        InitializeAdamMinerRegCache(true);
    }
}

BOOST_AUTO_TEST_CASE(rev45_hardening_v2_zerocoin_sybil_defense_test)
{
    static const COutPoint zeroCoinSentinel(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);

    auto makeRegScriptWithNonce = [](const CKey& k, const uint256& chHash, uint32_t nNonce, int64_t lockHeight) -> CScript {
        return BuildTestPoWLockScript(k, chHash, nNonce, lockHeight);
    };

    // 1. CheckInputs & ExtractBlockMinerRegEntries: HashX11KVS accepted; legacy SHA256d and uncompressed pubkeys rejected under UPGRADE_HARDENING_V2
    {
        ScopedChainParams regParams(CBaseChainParams::REGTEST);
        CCoinsView dummyView;
        CCoinsViewCache coinsView(&dummyView);
        const uint256 tipHash = uint256S("6600000000000000000000000000000000000000000000000000000000000066");
        const uint256 chHash = uint256S("0102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f20");
        CBlockIndex chalIndex;
        chalIndex.nHeight = 8;
        chalIndex.phashBlock = &chHash;
        CBlockIndex tipIndex;
        tipIndex.nHeight = 9; // nSpendHeight = 10 (>= 1 permanent Adaptive PoW)
        tipIndex.pprev = &chalIndex;
        tipIndex.phashBlock = &tipHash;
        tipIndex.BuildSkip();
        {
            LOCK(cs_main);
            mapBlockIndex[chHash] = &chalIndex;
            mapBlockIndex[tipHash] = &tipIndex;
        }
        coinsView.SetBestBlock(tipHash);
        const uint256 targetV2 = GetZeroCoinPoWLimit(Params().NetworkIDString());

        // (a) Valid compressed key + HashX11KVS nonce (bound to V4 BLS) passes CheckInputs at nSpendHeight = 10
        CKey validKey;
        validKey.MakeNewKey(true);
        const CPubKey validPk = validKey.GetPubKey();
        const CBLSPubKey validBlsPk = DeriveTestBlsPubKey(validKey);
        const uint32_t validNonce = SolveZeroCoinPoWForTest(validPk, chHash, targetV2, validBlsPk);
        CMutableTransaction validMtx;
        validMtx.vin.push_back(CTxIn(zeroCoinSentinel));
        validMtx.vout.push_back(CTxOut(0, makeRegScriptWithNonce(validKey, chHash, validNonce, 300)));
        SignZeroCoinTxForTest(validMtx, validKey);
        CTransaction validTx(validMtx);
        PrecomputedTransactionData precomValid(validTx);
        CValidationState stValid;
        {
            LOCK(cs_main);
            BOOST_CHECK(CheckInputs(validTx, stValid, coinsView, false, 0, false, precomValid));
        }

        // (b) Legacy SHA256d-only nonce (where V4 HashX11KVS > targetV2) MUST be rejected
        uint32_t shaOnlyNonce = 0;
        for (;; ++shaOnlyNonce) {
            CHashWriter ssLeg(SER_GETHASH, 0);
            ssLeg << shaOnlyNonce << chHash << validPk;
            if (ssLeg.GetHash() <= targetV2 &&
                ComputeZeroCoinRegistrationHash(shaOnlyNonce, chHash, validPk, validBlsPk) > targetV2) {
                break;
            }
        }
        CMutableTransaction legacyShaMtx;
        legacyShaMtx.vin.push_back(CTxIn(zeroCoinSentinel));
        legacyShaMtx.vout.push_back(CTxOut(0, makeRegScriptWithNonce(validKey, chHash, shaOnlyNonce, 300)));
        SignZeroCoinTxForTest(legacyShaMtx, validKey);
        CTransaction legacyShaTx(legacyShaMtx);
        PrecomputedTransactionData precomLegacy(legacyShaTx);
        CValidationState stLegacy;
        {
            LOCK(cs_main);
            BOOST_CHECK(!CheckInputs(legacyShaTx, stLegacy, coinsView, false, 0, false, precomLegacy));
        }
        BOOST_CHECK_EQUAL(stLegacy.GetRejectReason(), "bad-txns-zerocoin-pow-invalid");

        // (c) Uncompressed pubkey MUST be rejected both by IsZeroCoinPoWTransaction / CheckTransaction ("bad-txns-prevout-null") and CheckInputs
        CKey uncompKey;
        uncompKey.MakeNewKey(false);
        const CPubKey uncompPk = uncompKey.GetPubKey();
        BOOST_REQUIRE(!uncompPk.IsCompressed());
        CMutableTransaction uncompMtx;
        uncompMtx.vin.push_back(CTxIn(zeroCoinSentinel));
        uncompMtx.vout.push_back(CTxOut(0, makeRegScriptWithNonce(uncompKey, chHash, 0, 300)));
        CTransaction uncompTx(uncompMtx);
        BOOST_CHECK(!IsZeroCoinPoWTransaction(uncompTx));
        CValidationState stUncompTx;
        BOOST_CHECK(!CheckTransaction(uncompTx, stUncompTx));
        BOOST_CHECK_EQUAL(stUncompTx.GetRejectReason(), "bad-txns-prevout-null");
        PrecomputedTransactionData precomUncomp(uncompTx);
        CValidationState stUncomp;
        {
            LOCK(cs_main);
            BOOST_CHECK(!CheckInputs(uncompTx, stUncomp, coinsView, false, 0, false, precomUncomp));
            mapBlockIndex.erase(tipHash);
            mapBlockIndex.erase(chHash);
        }
    }

    // 2. 10-Block Challenge Freshness, 240-Block Lease TTL, 16-Key Cap, Bootstrap Preservation & Strict Economic Election Priority (Rule 1 & Rule 2)
    {
        ScopedChainParams testParams(CBaseChainParams::TESTNET);
        LOCK(cs_main);
        CCoinsView dummyView;
        CCoinsViewCache testCoins(&dummyView);

        CBlockIndex* pOrigTip = chainActive.Tip();
        std::unique_ptr<CBlockIndex> tempGenesis;
        uint256 tempGenesisHash;
        if (!pOrigTip) {
            tempGenesisHash = Params().GenesisBlock().GetHash();
            tempGenesis.reset(new CBlockIndex(Params().GenesisBlock()));
            tempGenesis->nHeight = 0;
            tempGenesis->pprev = nullptr;
            auto gIns = mapBlockIndex.insert(std::make_pair(tempGenesisHash, tempGenesis.get()));
            tempGenesis->phashBlock = &(gIns.first->first);
            tempGenesis->BuildSkip();
            chainActive.SetTip(tempGenesis.get());
        }
        CBlockIndex* pBaseTip = chainActive.Tip();
        BOOST_REQUIRE(pBaseTip != nullptr);
        const int baseH = pBaseTip->nHeight;

        const uint256 targetTestV2 = GetZeroCoinPoWLimit(Params().NetworkIDString());
        std::vector<uint256> vHashes;
        std::vector<CBlockIndex*> vIndices;
        CBlockIndex* pPrev = pBaseTip;

        auto appendTestBlock = [&](const std::vector<CTransaction>& extraTxs, const CPubKey* pCoinbaseDest = nullptr) -> CBlockIndex* {
            const int h = pPrev->nHeight + 1;
            CBlock blk;
            blk.nVersion = 12;
            blk.hashPrevBlock = pPrev->GetBlockHash();
            blk.nTime = pPrev->nTime + 30;
            blk.nNonce = (uint32_t)h;
            CMutableTransaction cb;
            cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
            if (pCoinbaseDest && pCoinbaseDest->IsValid()) {
                cb.vout.push_back(CTxOut(50 * COIN, CScript() << ToByteVector(*pCoinbaseDest) << OP_CHECKSIG));
            } else {
                cb.vout.push_back(CTxOut(0, CScript()));
            }
            blk.vtx.push_back(cb);
            for (const auto& tx : extraTxs) {
                blk.vtx.push_back(tx);
            }
            blk.hashMerkleRoot = BlockMerkleRoot(blk);
            uint256 bh = blk.GetHash();
            vHashes.push_back(bh);
            CBlockIndex* pIdx = new CBlockIndex(blk);
            pIdx->nHeight = h;
            pIdx->pprev = pPrev;
            auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx));
            pIdx->phashBlock = &(ins.first->first);
            pIdx->BuildSkip();
            vIndices.push_back(pIdx);
            chainActive.SetTip(pIdx);
            RegisterBlockAdamActivity(blk, h, &testCoins);
            pPrev = pIdx;
            return pIdx;
        };

        // Mine 2 real Bootstrap coinbase blocks (Blocks baseH+1, baseH+2) + 10 empty blocks up to baseH+12
        CKey bootKey1, bootKey2;
        bootKey1.MakeNewKey(true);
        bootKey2.MakeNewKey(true);
        const CPubKey bootPk1 = bootKey1.GetPubKey();
        const CPubKey bootPk2 = bootKey2.GetPubKey();
        appendTestBlock({}, &bootPk1);
        appendTestBlock({}, &bootPk2);
        // Directly populate cachedBootstrapKeys via RegisterBlockAdamActivity already run above!
        for (int i = 0; i < 10; ++i) {
            appendTestBlock({});
        }
        BOOST_REQUIRE_EQUAL(pPrev->nHeight, baseH + 12);

        // (2a) Test 10-block challenge window at height h = baseH + 13:
        //      - freshKey10 references block at (h - 10) = baseH + 3 -> MUST BE ACCEPTED
        //      - staleKey11 references block at (h - 11) = baseH + 2 -> MUST BE REJECTED
        CKey freshKey10, staleKey11;
        freshKey10.MakeNewKey(true);
        staleKey11.MakeNewKey(true);
        const int hRegChallengeTest = pPrev->nHeight + 1;
        const uint256 hashAge10 = chainActive[hRegChallengeTest - 10]->GetBlockHash();
        const uint256 hashAge11 = chainActive[hRegChallengeTest - 11]->GetBlockHash();

        const CBLSPubKey freshBls10 = DeriveTestBlsPubKey(freshKey10);
        const CBLSPubKey staleBls11 = DeriveTestBlsPubKey(staleKey11);
        CMutableTransaction txFresh10, txStale11;
        txFresh10.vin.push_back(CTxIn(zeroCoinSentinel));
        txFresh10.vout.push_back(CTxOut(0, makeRegScriptWithNonce(
            freshKey10, hashAge10,
            SolveZeroCoinPoWForTest(freshKey10.GetPubKey(), hashAge10, targetTestV2, freshBls10),
            hRegChallengeTest + 2900))); // intentionally huge lockTime to also verify 240-block effective TTL cap!
        SignZeroCoinTxForTest(txFresh10, freshKey10);

        txStale11.vin.push_back(CTxIn(zeroCoinSentinel));
        txStale11.vout.push_back(CTxOut(0, makeRegScriptWithNonce(
            staleKey11, hashAge11,
            SolveZeroCoinPoWForTest(staleKey11.GetPubKey(), hashAge11, targetTestV2, staleBls11),
            hRegChallengeTest + 2900)));
        SignZeroCoinTxForTest(txStale11, staleKey11);

        appendTestBlock({CTransaction(txFresh10), CTransaction(txStale11)});
        {
            std::vector<CPubKey> poolAt13 = GetAdamMinerPool(hRegChallengeTest, &testCoins);
            BOOST_CHECK(std::find(poolAt13.begin(), poolAt13.end(), freshKey10.GetPubKey()) != poolAt13.end());
            BOOST_CHECK(std::find(poolAt13.begin(), poolAt13.end(), staleKey11.GetPubKey()) == poolAt13.end());
        }

        // (2b) Verify Testnet TTL transitions cleanly at UPGRADE_MODELD (200): 240 blocks Pre-Model D -> 50 blocks Model D (while Mainnet stays 240).
        while (pPrev->nHeight < 198) {
            appendTestBlock({});
        }
        BOOST_CHECK_EQUAL(GetZeroCoinRegPeriod(198), ADAM_ZEROCOIN_POW_REG_PERIOD_V2);
        {
            std::vector<CPubKey> poolPreModelD = GetAdamMinerPool(198, &testCoins);
            BOOST_CHECK(std::find(poolPreModelD.begin(), poolPreModelD.end(), freshKey10.GetPubKey()) != poolPreModelD.end());
        }
        while (pPrev->nHeight < 200) {
            appendTestBlock({});
        }
        BOOST_REQUIRE_EQUAL(pPrev->nHeight, 200);
        BOOST_CHECK_EQUAL(GetZeroCoinRegPeriod(200), 50);
        {
            std::vector<CPubKey> poolAtModelD = GetAdamMinerPool(200, &testCoins);
            BOOST_CHECK(std::find(poolAtModelD.begin(), poolAtModelD.end(), freshKey10.GetPubKey()) == poolAtModelD.end());

            ScopedChainParams mainTtlCheck(CBaseChainParams::MAIN);
            BOOST_CHECK_EQUAL(GetZeroCoinRegPeriod(200), ADAM_ZEROCOIN_POW_REG_PERIOD_V2);
        }

        // Verify exact 50-block effective TTL cap under active Model D on Testnet
        CKey freshModelDKey;
        freshModelDKey.MakeNewKey(true);
        const int hModelDReg = pPrev->nHeight + 1; // 201
        const uint256 chModelDReg = pPrev->GetBlockHash();
        const CBLSPubKey freshModelDBls = DeriveTestBlsPubKey(freshModelDKey);
        CMutableTransaction txModelDReg;
        txModelDReg.vin.push_back(CTxIn(zeroCoinSentinel));
        txModelDReg.vout.push_back(CTxOut(0, makeRegScriptWithNonce(
            freshModelDKey, chModelDReg,
            SolveZeroCoinPoWForTest(freshModelDKey.GetPubKey(), chModelDReg, targetTestV2, freshModelDBls),
            hModelDReg + 2900)));
        SignZeroCoinTxForTest(txModelDReg, freshModelDKey);
        appendTestBlock({CTransaction(txModelDReg)});
        while (pPrev->nHeight < hModelDReg + 49) {
            appendTestBlock({});
        }
        {
            std::vector<CPubKey> poolAt49 = GetAdamMinerPool(hModelDReg + 49, &testCoins);
            BOOST_CHECK(std::find(poolAt49.begin(), poolAt49.end(), freshModelDKey.GetPubKey()) != poolAt49.end());
        }
        appendTestBlock({});
        BOOST_REQUIRE_EQUAL(pPrev->nHeight, hModelDReg + 50);
        {
            std::vector<CPubKey> poolAt50 = GetAdamMinerPool(hModelDReg + 50, &testCoins);
            BOOST_CHECK(std::find(poolAt50.begin(), poolAt50.end(), freshModelDKey.GetPubKey()) == poolAt50.end());
        }

        // (2c) Submit 20 distinct Zero-Coin Sybil keys across 20 consecutive blocks -> under UPGRADE_FAIRNESS,
        //      cap is MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS (240), so all 20 distinct Zero-Coin miners stay active
        //      AND real Bootstrap keys (bootPk1, bootPk2) MUST NOT be starved!
        std::vector<CKey> sybilKeys(20);
        std::set<CPubKey> sybilPubKeySet;
        for (int i = 0; i < 20; ++i) {
            sybilKeys[i].MakeNewKey(true);
            sybilPubKeySet.insert(sybilKeys[i].GetPubKey());
            const int hNext = pPrev->nHeight + 1;
            const uint256 ch = pPrev->GetBlockHash();
            const CBLSPubKey sybilBls = DeriveTestBlsPubKey(sybilKeys[i]);
            CMutableTransaction ztx;
            ztx.vin.push_back(CTxIn(zeroCoinSentinel));
            ztx.vout.push_back(CTxOut(0, makeRegScriptWithNonce(
                sybilKeys[i], ch,
                SolveZeroCoinPoWForTest(sybilKeys[i].GetPubKey(), ch, targetTestV2, sybilBls),
                hNext + 260)));
            SignZeroCoinTxForTest(ztx, sybilKeys[i]);
            appendTestBlock({CTransaction(ztx)});
        }

        {
            std::set<CPubKey> setBootOut;
            std::vector<CPubKey> poolCapCheck = GetAdamMinerPool(pPrev->nHeight, &testCoins, nullptr, nullptr, nullptr, nullptr, &setBootOut);
            size_t activeSybilCount = 0;
            for (const CPubKey& pk : poolCapCheck) {
                if (sybilPubKeySet.count(pk)) activeSybilCount++;
            }
            BOOST_CHECK_EQUAL(activeSybilCount, 20U);
            BOOST_CHECK_LE(activeSybilCount, MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS);
            if (baseH == 0) {
                BOOST_CHECK(setBootOut.count(bootPk1) > 0);
                BOOST_CHECK(setBootOut.count(bootPk2) > 0);
            }
        }

        // (2d) Rule 2 Sybil Defense: Register 8 Coin-Lock (250 KRISTA) miners (1 per block) AND verify 10 KRISTA PoW-Lock is rejected!
        //      (0 Masternodes so Coin-Locks fill all 6 Coin-Lock quota seats, leaving at most 4 seats to Free Entry Sybils;
        //       with 10 active MNs added, MNs never enter vElected and Coin-Lock still gets all 6 seats.)
        std::vector<CKey> coinLockVec(8);
        std::set<CPubKey> coinLockSet;
        std::vector<CTransaction> coinLockTxs;
        const uint256 targetZeroTest = GetZeroCoinPoWLimit(Params().NetworkIDString());
        for (int idx = 0; idx < 8; ++idx) {
            const int hCl = pPrev->nHeight + 1;
            const uint256 chCl = pPrev->GetBlockHash();
            coinLockVec[idx].MakeNewKey(true);
            const CPubKey pk = coinLockVec[idx].GetPubKey();
            coinLockSet.insert(pk);
            if (idx == 0) {
                const CBLSPubKey blsDep = DeriveTestBlsPubKey(coinLockVec[idx]);
                const uint32_t nonceDep = SolveZeroCoinPoWForTest(pk, chCl, targetZeroTest, blsDep);
                CMutableTransaction depTx;
                depTx.vin.push_back(CTxIn(COutPoint(uint256S("5500000000000000000000000000000000000000000000000000000000000000"), 999)));
                depTx.vout.push_back(CTxOut(10 * COIN, makeRegScriptWithNonce(coinLockVec[idx], chCl, nonceDep, hCl + 2900)));
                CValidationState depState;
                BOOST_CHECK(!CheckTransaction(depTx, depState));
                BOOST_CHECK_EQUAL(depState.GetRejectReason(), "bad-txns-powlock-deprecated");
            }
            CMutableTransaction ftx;
            ftx.vin.push_back(CTxIn(COutPoint(uint256S("5500000000000000000000000000000000000000000000000000000000000000"), (uint32_t)idx)));
            ftx.vout.push_back(CTxOut(MINER_REGISTRATION_LOCK_AMOUNT, BuildTestCoinLockScript(coinLockVec[idx], hCl + 2900)));
            CTransaction ftxConst(ftx);
            coinLockTxs.push_back(ftxConst);
            testCoins.AddCoin(COutPoint(ftxConst.GetHash(), 0), Coin(ftxConst.vout[0], hCl, false, false), true);
            pcoinsTip->AddCoin(COutPoint(ftxConst.GetHash(), 0), Coin(ftxConst.vout[0], hCl, false, false), true);
            appendTestBlock({ftxConst});
        }

        {
            std::set<CPubKey> mnSet, clSet, bootSet;
            size_t nExplicit = 0, nFunded = 0;
            std::vector<CPubKey> globalPool = GetAdamMinerPool(pPrev->nHeight, pcoinsTip, &mnSet, &clSet, &nExplicit, &nFunded, &bootSet);
            BOOST_REQUIRE_EQUAL(nFunded, 8U);
            BOOST_REQUIRE_EQUAL(clSet.size(), 8U);
            BOOST_REQUIRE_GE(globalPool.size(), 24U); // 8 Coin-Lock + Bootstrap + 16 Sybils

            int nSybilCoordinators = 0;
            int nFundedCoordinators = 0;
            for (int round = 0; round < 50; ++round) {
                CHashWriter ssSeed(SER_GETHASH, 0);
                ssSeed << uint256S("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa") << round;
                const uint256 seed = ssSeed.GetHash();

                std::vector<CPubKey> vElected, vStandby;
                CPubKey coord;
                BOOST_REQUIRE(SelectAdamNodes(seed, Params().GetConsensus(), vElected, coord, pPrev->nHeight + 1, nullptr, &vStandby));
                BOOST_CHECK_EQUAL(vElected.size(), (size_t)Params().GetConsensus().GetAdamMinersCount(pPrev->nHeight + 1));
                if (coinLockSet.count(coord)) {
                    nFundedCoordinators++;
                }
                if (sybilPubKeySet.count(coord)) {
                    nSybilCoordinators++;
                }

                // Under 0-MN cold-start, 1 Coin-Lock is coordinator leaving 7 Coin-Locks for 5 dedicated Coin-Lock seats!
                int nCoinLockInCommittee = 0;
                for (const CPubKey& pk : vElected) {
                    if (coinLockSet.count(pk)) nCoinLockInCommittee++;
                }
                BOOST_CHECK_GE(nCoinLockInCommittee, 5);
            }
            BOOST_CHECK_EQUAL(nFundedCoordinators, 50);
            BOOST_CHECK_EQUAL(nSybilCoordinators, 0);

            // (2e) Rule 1 Sybil Defense: Test ElectDualTrackValidators with 6 Coin-Locks + 16 Zero-Coin Sybils ->
            //      5 Coin-Locks win all dedicated Coin-Lock seats and Sybils NEVER displace any Coin-Lock quota seat!
            std::set<CPubKey> r1CLs;
            std::vector<CPubKey> r1Pool;
            std::vector<CKey> tmpKeys(6);
            for (int i = 0; i < 6; ++i) {
                tmpKeys[i].MakeNewKey(true);
                CPubKey pk = tmpKeys[i].GetPubKey();
                r1Pool.push_back(pk);
                r1CLs.insert(pk);
            }
            for (int i = 4; i < 20; ++i) {
                r1Pool.push_back(sybilKeys[i].GetPubKey());
            }
            for (int round = 0; round < 50; ++round) {
                CHashWriter ssSeed(SER_GETHASH, 0);
                ssSeed << uint256S("bbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbbb") << round;
                const uint256 seed = ssSeed.GetHash();
                std::vector<CPubKey> vElectedR1, vStandbyR1;
                ElectDualTrackValidators(seed, r1Pool, r1CLs, CPubKey(), Consensus::Params::ADAM_MODELD_MINERS_COUNT, vElectedR1, &vStandbyR1);
                BOOST_REQUIRE_EQUAL(vElectedR1.size(), 10U);
                int clCount = 0, sybilCount = 0;
                for (const CPubKey& pk : vElectedR1) {
                    if (r1CLs.count(pk)) ++clCount;
                    else if (sybilPubKeySet.count(pk)) ++sybilCount;
                }
                BOOST_CHECK_EQUAL(clCount, 5);
                BOOST_CHECK_EQUAL(sybilCount, 5);
                BOOST_CHECK_EQUAL(vStandbyR1.size(), 12U);
            }

            for (const auto& ftxConst : coinLockTxs) {
                pcoinsTip->SpendCoin(COutPoint(ftxConst.GetHash(), 0));
            }
        }

        // Cleanup temporary blocks and restore chainActive cleanly
        chainActive.SetTip(pOrigTip);
        for (size_t i = 0; i < vHashes.size(); ++i) {
            mapBlockIndex.erase(vHashes[i]);
            delete vIndices[i];
        }
        if (tempGenesis) {
            mapBlockIndex.erase(tempGenesisHash);
        }
        InitializeAdamMinerRegCache(true);
    }
}

BOOST_AUTO_TEST_CASE(adam_fairness_overflow_and_weighted_coordinator_test)
{
    // 1. Strict 2-seat Coin-Lock quota isolation & Open PoW spillover priority (Active MN -> Open PoW -> Coin-Lock last-resort fallback)
    {
        ScopedChainParams regParams(CBaseChainParams::REGTEST);
        std::set<CPubKey> mnSet, clSet, fpSet, bootSet, sybilSet;
        std::vector<CPubKey> pool;
        std::vector<CKey> keys(42);
        for (size_t i = 0; i < keys.size(); ++i) {
            keys[i].MakeNewKey(true);
            const CPubKey pk = keys[i].GetPubKey();
            pool.push_back(pk);
            if (i < 9) mnSet.insert(pk);
            else if (i < 29) clSet.insert(pk);      // 20 Coin-Locks (250 KRISTA)
            else if (i < 34) fpSet.insert(pk);      // 5 Funded PoW-Locks (10 KRISTA)
            else sybilSet.insert(pk);               // 8 Zero-Coin Sybils (0 KRISTA)
        }
        const CPubKey coord = *mnSet.begin(); // 8 MNs remain for Sub-track 1A

        for (int round = 0; round < 400; ++round) {
            CHashWriter ssSeed(SER_GETHASH, 0);
            ssSeed << uint256S("cccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccccc") << round;
            const uint256 seed = ssSeed.GetHash();

            std::vector<CPubKey> vElected, vStandby;
            ElectDualTrackValidators(seed, pool, clSet, CPubKey(), Consensus::Params::ADAM_MODELD_MINERS_COUNT,
                                     vElected, &vStandby);
            BOOST_REQUIRE_EQUAL(vElected.size(), 10U);

            std::set<CPubKey> electedUnique(vElected.begin(), vElected.end());
            BOOST_CHECK_EQUAL(electedUnique.size(), 10U);

            std::set<CPubKey> standbyUnique;
            for (const CPubKey& spk : vStandby) {
                BOOST_CHECK(!electedUnique.count(spk));
                BOOST_CHECK(standbyUnique.insert(spk).second);
            }
            BOOST_CHECK_EQUAL(electedUnique.size() + standbyUnique.size(), pool.size());

            int nClSeats = 0, nFreeSeats = 0;
            for (const CPubKey& pk : vElected) {
                if (clSet.count(pk)) nClSeats++;
                else nFreeSeats++;
            }
            BOOST_CHECK_EQUAL(nClSeats, 5);
            BOOST_CHECK_EQUAL(nFreeSeats, 5);
        }

        // Spillover Check: 8 Coin-Locks + 2 Free Entry -> 8 Coin-Locks + 2 Free Entry (fills all 10 seats without leaving any empty!)
        std::set<CPubKey> clSet2, freeSet2;
        std::vector<CPubKey> pool2;
        std::vector<CKey> keys2(10);
        for (size_t i = 0; i < keys2.size(); ++i) {
            keys2[i].MakeNewKey(true);
            const CPubKey pk = keys2[i].GetPubKey();
            pool2.push_back(pk);
            if (i < 8) clSet2.insert(pk);
            else freeSet2.insert(pk);
        }
        std::vector<CPubKey> vElected2, vStandby2;
        ElectDualTrackValidators(uint256S("abababababababababababababababababababababababababababababababab"),
                                 pool2, clSet2, CPubKey(), Consensus::Params::ADAM_MODELD_MINERS_COUNT,
                                 vElected2, &vStandby2);
        BOOST_REQUIRE_EQUAL(vElected2.size(), 10U);
        int nCl2 = 0, nFree2 = 0;
        for (const CPubKey& pk : vElected2) {
            if (clSet2.count(pk)) nCl2++;
            else if (freeSet2.count(pk)) nFree2++;
        }
        BOOST_CHECK_EQUAL(nCl2, 8);
        BOOST_CHECK_EQUAL(nFree2, 2);

        // 1b. KTIP-0016 Model D 10-seat Miner Quota Test (5 Coin-Lock + 5 Free Entry)
        {
            std::set<CPubKey> mdClSet, mdZeroSet;
            std::vector<CPubKey> mdPool;
            std::vector<CKey> mdKeys(33);
            for (size_t i = 0; i < mdKeys.size(); ++i) {
                mdKeys[i].MakeNewKey(true);
                const CPubKey pk = mdKeys[i].GetPubKey();
                mdPool.push_back(pk);
                if (i < 12) mdClSet.insert(pk);     // 12 Coin-Locks (250 KRISTA)
                else mdZeroSet.insert(pk);          // 21 Zero-Coin Free Entry (0 KRISTA)
            }
            std::vector<CPubKey> vElectedMD, vStandbyMD;
            ElectDualTrackValidators(uint256S("deadbeefdeadbeefdeadbeefdeadbeefdeadbeefdeadbeefdeadbeefdeadbeef"),
                                     mdPool, mdClSet, CPubKey(), Consensus::Params::ADAM_MODELD_MINERS_COUNT,
                                     vElectedMD, &vStandbyMD,
                                     Consensus::Params::ADAM_MODELD_COIN_LOCK_TRACK_QUOTA,
                                     Consensus::Params::ADAM_MODELD_FREE_TRACK_QUOTA);
            BOOST_REQUIRE_EQUAL(vElectedMD.size(), 10U);
            int cCl = 0, cZero = 0;
            for (const CPubKey& pk : vElectedMD) {
                if (mdClSet.count(pk)) ++cCl;
                else if (mdZeroSet.count(pk)) ++cZero;
            }
            BOOST_CHECK_EQUAL(cCl, 5);
            BOOST_CHECK_EQUAL(cZero, 5);
        }
    }

    // 2. Quota-capped stake-weighted VRF Coordinator election (all MNs = 4200, top-1 Coin-Lock = 250, top-3 PoW-Lock = 10)
    {
        ScopedChainParams testParams(CBaseChainParams::TESTNET);
        LOCK(cs_main);
        std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
        deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));
        CCoinsView dummyView;
        CCoinsViewCache testCoins(&dummyView);

        CBlockIndex* pOrigTip = chainActive.Tip();
        std::unique_ptr<CBlockIndex> tempGenesis;
        uint256 tempGenesisHash;
        if (!pOrigTip) {
            tempGenesisHash = Params().GenesisBlock().GetHash();
            tempGenesis.reset(new CBlockIndex(Params().GenesisBlock()));
            tempGenesis->nHeight = 0;
            tempGenesis->pprev = nullptr;
            auto gIns = mapBlockIndex.insert(std::make_pair(tempGenesisHash, tempGenesis.get()));
            tempGenesis->phashBlock = &(gIns.first->first);
            tempGenesis->BuildSkip();
            chainActive.SetTip(tempGenesis.get());
        }
        CBlockIndex* pPrev = chainActive.Tip();
        BOOST_REQUIRE(pPrev != nullptr);

        std::vector<uint256> vHashes;
        std::vector<CBlockIndex*> vIndices;
        std::vector<COutPoint> vAddedCoins;

        auto makeCoinLockScript = [](const CKey& k, int64_t lockHeight) -> CScript {
            return BuildTestCoinLockScript(k, lockHeight);
        };
        auto makePoWLockScript = [](const CKey& k, const uint256& chHash, uint32_t nNonce, int64_t lockHeight) -> CScript {
            return BuildTestPoWLockScript(k, chHash, nNonce, lockHeight);
        };
        auto appendTestBlock = [&](const std::vector<CTransaction>& extraTxs) -> CBlockIndex* {
            const int h = pPrev->nHeight + 1;
            CBlock blk;
            blk.nVersion = 12;
            blk.hashPrevBlock = pPrev->GetBlockHash();
            blk.nTime = pPrev->nTime + 30;
            blk.nNonce = (uint32_t)h;
            CMutableTransaction cb;
            cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
            cb.vout.push_back(CTxOut(0, CScript()));
            blk.vtx.push_back(cb);
            for (const auto& tx : extraTxs) blk.vtx.push_back(tx);
            blk.hashMerkleRoot = BlockMerkleRoot(blk);
            uint256 bh = blk.GetHash();
            vHashes.push_back(bh);
            CBlockIndex* pIdx = new CBlockIndex(blk);
            pIdx->nHeight = h;
            pIdx->pprev = pPrev;
            auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx));
            pIdx->phashBlock = &(ins.first->first);
            pIdx->BuildSkip();
            vIndices.push_back(pIdx);
            chainActive.SetTip(pIdx);
            CValidationState stDip3;
            BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, pIdx, stDip3, testCoins, false));
            RegisterBlockAdamActivity(blk, h, &testCoins);
            pPrev = pIdx;
            return pIdx;
        };

        while (pPrev->nHeight < 204) {
            appendTestBlock({});
        }

        // Register 7 Active DIP3 Masternodes at height 205 (collateral height 185 -> >= 15 confs, age < 100 matching Coin-Lock/PoW-Lock setup)
        std::set<CPubKey> mnKeysSet, clKeysSet, fpKeysSet;
        std::vector<CPubKey> vMnPubKeys;
        std::vector<COutPoint> vMnColOuts;
        std::vector<CTransaction> vProRegTxs;
        for (int i = 0; i < 7; ++i) {
            CKey k;
            k.MakeNewKey(true);
            const CPubKey pk = k.GetPubKey();
            const CScript spk = GetScriptForDestination(pk.GetID());
            mnKeysSet.insert(pk);
            vMnPubKeys.push_back(pk);

            COutPoint colOut(uint256S("7100000000000000000000000000000000000000000000000000000000000000"), (uint32_t)i);
            COutPoint feeOut(uint256S("7150000000000000000000000000000000000000000000000000000000000000"), (uint32_t)i);
            testCoins.AddCoin(colOut, Coin(CTxOut(4200 * COIN, spk), 185, false, false), true);
            testCoins.AddCoin(feeOut, Coin(CTxOut(1 * COIN, spk), 185, false, false), true);
            pcoinsTip->AddCoin(colOut, Coin(CTxOut(4200 * COIN, spk), 185, false, false), true);
            pcoinsTip->AddCoin(feeOut, Coin(CTxOut(1 * COIN, spk), 185, false, false), true);
            vAddedCoins.push_back(colOut);
            vAddedCoins.push_back(feeOut);
            vMnColOuts.push_back(colOut);

            CBLSSecretKey opSk;
            opSk.MakeNewKey();
            CMutableTransaction mtx;
            mtx.vin.push_back(CTxIn(feeOut));
            dip3::CProRegTx ptx;
            ptx.nVersion = 2;
            ptx.collateralOutpoint = colOut;
            ptx.addr = LookupNumeric("198.51.100.50", 27900 + i);
            ptx.pubKeyOwner = pk;
            ptx.blsPubKeyOperator = CBLSPubKey(opSk);
            BOOST_REQUIRE(ptx.blsPoP.SignPoP(opSk));
            ptx.keyIDVoting = pk.GetID();
            ptx.nOperatorReward = 0;
            ptx.scriptPayout = spk;
            ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtx));
            BOOST_REQUIRE(k.Sign(ptx.GetSignHash(), ptx.vchSig));
            mtx.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx)));
            vProRegTxs.push_back(CTransaction(mtx));
        }
        appendTestBlock(vProRegTxs);

        for (int i = 0; i < 16; ++i) {
            const int hCl = pPrev->nHeight + 1;
            CKey k;
            k.MakeNewKey(true);
            const CPubKey pk = k.GetPubKey();
            clKeysSet.insert(pk);
            CMutableTransaction mtx;
            mtx.vin.push_back(CTxIn(COutPoint(uint256S("7200000000000000000000000000000000000000000000000000000000000000"), (uint32_t)i)));
            mtx.vout.push_back(CTxOut(MINER_REGISTRATION_LOCK_AMOUNT, makeCoinLockScript(k, hCl + 2900)));
            CTransaction ctx(mtx);
            COutPoint outp(ctx.GetHash(), 0);
            testCoins.AddCoin(outp, Coin(ctx.vout[0], hCl, false, false), true);
            pcoinsTip->AddCoin(outp, Coin(ctx.vout[0], hCl, false, false), true);
            vAddedCoins.push_back(outp);
            appendTestBlock({ctx});
        }

        // Verify 10 KRISTA PoW-Lock outputs (legacy SHA256D and HashX11KVS alike) are deprecated and excluded
        CPubKey deprecatedPoWLockKey;
        const uint256 targetZeroTest = GetZeroCoinPoWLimit(Params().NetworkIDString());
        {
            const int hLegacy = pPrev->nHeight + 1;
            const uint256 chLegacy = pPrev->GetBlockHash();
            CKey kLeg;
            kLeg.MakeNewKey(true);
            deprecatedPoWLockKey = kLeg.GetPubKey();
            const CBLSPubKey blsLeg = DeriveTestBlsPubKey(kLeg);
            const uint32_t nonceDep = SolveZeroCoinPoWForTest(deprecatedPoWLockKey, chLegacy, targetZeroTest, blsLeg);
            CMutableTransaction mtxLeg;
            mtxLeg.vin.push_back(CTxIn(COutPoint(uint256S("7250000000000000000000000000000000000000000000000000000000000000"), 0)));
            mtxLeg.vout.push_back(CTxOut(10 * COIN, makePoWLockScript(kLeg, chLegacy, nonceDep, hLegacy + 2900)));
            CValidationState stDep;
            BOOST_CHECK(!CheckTransaction(mtxLeg, stDep));
            BOOST_CHECK_EQUAL(stDep.GetRejectReason(), "bad-txns-powlock-deprecated");
        }

        // Register 6 Free Entry Zero-Coin PoW (0 KRISTA) miners via HashX11KVS
        std::set<CPubKey> zcKeysSet;
        static const COutPoint zcSentinelCoordTest(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);
        for (int j = 0; j < 6; ++j) {
            const int hZc = pPrev->nHeight + 1;
            const uint256 chZc = pPrev->GetBlockHash();
            CKey k;
            k.MakeNewKey(true);
            const CPubKey pk = k.GetPubKey();
            zcKeysSet.insert(pk);
            const CBLSPubKey blsZc = DeriveTestBlsPubKey(k);
            const uint32_t nonceZc = SolveZeroCoinPoWForTest(pk, chZc, targetZeroTest, blsZc);
            CMutableTransaction mtx;
            mtx.vin.push_back(CTxIn(zcSentinelCoordTest));
            mtx.vout.push_back(CTxOut(0, makePoWLockScript(k, chZc, nonceZc, hZc + 260)));
            SignZeroCoinTxForTest(mtx, k);
            CTransaction ctx(mtx);
            appendTestBlock({ctx});
        }

        {
            std::set<CPubKey> checkMnSet, checkClSet;
            std::vector<CPubKey> checkPool = GetAdamMinerPool(pPrev->nHeight, &testCoins, &checkMnSet, &checkClSet);
            BOOST_CHECK(std::find(checkPool.begin(), checkPool.end(), deprecatedPoWLockKey) == checkPool.end());
            BOOST_CHECK_EQUAL(checkMnSet.size(), 7U);
            BOOST_CHECK_EQUAL(checkClSet.size(), 16U);
            for (const CPubKey& zpk : zcKeysSet) {
                BOOST_CHECK(std::find(checkPool.begin(), checkPool.end(), zpk) != checkPool.end());
            }
        }

        // (2a) Role Separation (KTIP-0016): When >=1 Active MNs exist alongside 16 Coin-Locks + 6 Free Entry:
        //      - 100% of Coordinators (500/500) are Active Masternodes
        //      - 0 Active Masternodes appear in vElected (6 Coin-Lock + 4 Free Entry only)
        int nMnCoord = 0, nClCoord = 0, nZcCoord = 0, nOtherCoord = 0, nMnInCommittee = 0;
        for (int round = 0; round < 500; ++round) {
            CHashWriter ssSeed(SER_GETHASH, 0);
            ssSeed << uint256S("dddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddddd") << round;
            std::vector<CPubKey> vElected;
            CPubKey coord;
            BOOST_REQUIRE(SelectAdamNodes(ssSeed.GetHash(), Params().GetConsensus(), vElected, coord, pPrev->nHeight + 1, &testCoins));
            BOOST_CHECK_EQUAL(vElected.size(), 10U);
            for (const CPubKey& pk : vElected) {
                if (mnKeysSet.count(pk)) ++nMnInCommittee;
            }
            if (mnKeysSet.count(coord)) nMnCoord++;
            else if (clKeysSet.count(coord)) nClCoord++;
            else if (zcKeysSet.count(coord)) nZcCoord++;
            else nOtherCoord++;
        }
        BOOST_CHECK_EQUAL(nMnInCommittee, 0);
        BOOST_CHECK_EQUAL(nOtherCoord, 0);
        BOOST_CHECK_EQUAL(nClCoord, 0);
        BOOST_CHECK_EQUAL(nZcCoord, 0);
        BOOST_CHECK_EQUAL(nMnCoord, 500);

        // (2b) Single-MN Coordinator Ownership: Spend 6 MNs leaving only vMnPubKeys[0] ->
        //      vMnPubKeys[0] wins 100% (200/200) of Coordinator draws at both h=235 and ModelD h>=200.
        {
            CMutableTransaction spendMns;
            for (int i = 1; i < 7; ++i) {
                spendMns.vin.push_back(CTxIn(vMnColOuts[i]));
                if (testCoins.HaveCoin(vMnColOuts[i])) testCoins.SpendCoin(vMnColOuts[i]);
                if (pcoinsTip->HaveCoin(vMnColOuts[i])) pcoinsTip->SpendCoin(vMnColOuts[i]);
            }
            spendMns.vout.push_back(CTxOut(COIN, GetScriptForDestination(vMnPubKeys[1].GetID())));
            appendTestBlock({CTransaction(spendMns)});
        }
        BumpAdamStateGen();

        int nSingleMnCoord = 0, nSplitPoolCoord = 0;
        for (int round = 0; round < 200; ++round) {
            CHashWriter ssSeed(SER_GETHASH, 0);
            ssSeed << uint256S("eeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeeee") << round;
            std::vector<CPubKey> vElected;
            CPubKey coord;
            BOOST_REQUIRE(SelectAdamNodes(ssSeed.GetHash(), Params().GetConsensus(), vElected, coord, pPrev->nHeight + 1, &testCoins));
            if (coord == vMnPubKeys[0]) nSingleMnCoord++;
            else nSplitPoolCoord++;
        }
        BOOST_CHECK_EQUAL(nSingleMnCoord, 200);
        BOOST_CHECK_EQUAL(nSplitPoolCoord, 0);

        {
            int nSingleMnCoordModelD = 0, nSplitPoolCoordModelD = 0;
            const int hModelDCord = std::max(pPrev->nHeight + 1, Params().GetConsensus().vUpgrades[Consensus::UPGRADE_MODELD].nActivationHeight);
            for (int round = 0; round < 200; ++round) {
                CHashWriter ssSeed(SER_GETHASH, 0);
                ssSeed << uint256S("ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff") << round;
                std::vector<CPubKey> vElected;
                CPubKey coord;
                BOOST_REQUIRE(SelectAdamNodes(ssSeed.GetHash(), Params().GetConsensus(), vElected, coord, hModelDCord, &testCoins));
                if (coord == vMnPubKeys[0]) nSingleMnCoordModelD++;
                else nSplitPoolCoordModelD++;
            }
            BOOST_CHECK_EQUAL(nSingleMnCoordModelD, 200);
            BOOST_CHECK_EQUAL(nSplitPoolCoordModelD, 0);
        }

        // (2c) Cold-Start Fallback Coordinator when 0 Active MNs exist:
        //      Spend the last MN's collateral -> 100% (200/200) of cold-start Coordinator draws prefer Coin-Lock over Zero-Coin!
        {
            CMutableTransaction spendLastMn;
            spendLastMn.vin.push_back(CTxIn(vMnColOuts[0]));
            if (testCoins.HaveCoin(vMnColOuts[0])) testCoins.SpendCoin(vMnColOuts[0]);
            if (pcoinsTip->HaveCoin(vMnColOuts[0])) pcoinsTip->SpendCoin(vMnColOuts[0]);
            spendLastMn.vout.push_back(CTxOut(COIN, GetScriptForDestination(vMnPubKeys[0].GetID())));
            appendTestBlock({CTransaction(spendLastMn)});
        }
        BumpAdamStateGen();

        int nPreMnClCoord = 0, nPreMnOther = 0;
        for (int round = 0; round < 200; ++round) {
            CHashWriter ssSeed(SER_GETHASH, 0);
            ssSeed << uint256S("abababababababababababababababababababababababababababababababab") << round;
            std::vector<CPubKey> vElected;
            CPubKey coord;
            BOOST_REQUIRE(SelectAdamNodes(ssSeed.GetHash(), Params().GetConsensus(), vElected, coord, pPrev->nHeight + 1, &testCoins));
            if (clKeysSet.count(coord)) nPreMnClCoord++;
            else nPreMnOther++;
        }
        BOOST_CHECK_EQUAL(nPreMnClCoord, 200);
        BOOST_CHECK_EQUAL(nPreMnOther, 0);

        // Cleanup all temporary state
        BumpAdamStateGen();
        for (const COutPoint& outp : vAddedCoins) {
            if (pcoinsTip->HaveCoin(outp)) pcoinsTip->SpendCoin(outp);
        }
        chainActive.SetTip(pOrigTip);
        for (size_t i = 0; i < vHashes.size(); ++i) {
            mapBlockIndex.erase(vHashes[i]);
            delete vIndices[i];
        }
        if (tempGenesis) {
            mapBlockIndex.erase(tempGenesisHash);
        }
        deterministicMNManager = std::move(origMgr);
        InitializeAdamMinerRegCache(true);
    }
}

BOOST_AUTO_TEST_CASE(adam_create_new_block_pow_lock_cap_and_depth_test)
{
    ScopedChainParams regParams(CBaseChainParams::REGTEST);
    CBlockIndex* pOrigTip = nullptr;
    uint256 origBestBlock;
    bool fStateSaved = false;
    std::unique_ptr<CBlockIndex> tempGenesis;
    uint256 tempGenesisHash;
    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIndices;
    std::vector<COutPoint> vAddedCoins;
    std::unique_ptr<rewardledger::CRewardLedgerManager> origRewardMgr = std::move(rewardLedgerManager);

    struct PowLockCleanup {
        CBlockIndex*& origTip;
        uint256& origBest;
        bool& stateSaved;
        std::unique_ptr<CBlockIndex>& tempGen;
        uint256& tempGenHash;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& idxs;
        std::vector<COutPoint>& coins;
        std::unique_ptr<rewardledger::CRewardLedgerManager>& origRM;
        ~PowLockCleanup() {
            LOCK2(cs_main, mempool.cs);
            mempool.clear();
            {
                LOCK(cs_adam_solutions);
                mapAdamSolutionsCache.clear();
            }
            for (const COutPoint& outp : coins) {
                if (pcoinsTip->HaveCoin(outp)) {
                    pcoinsTip->SpendCoin(outp);
                }
            }
            if (stateSaved) {
                pcoinsTip->SetBestBlock(origBest);
                chainActive.SetTip(origTip);
            }
            for (size_t i = 0; i < hashes.size(); ++i) {
                mapBlockIndex.erase(hashes[i]);
                delete idxs[i];
            }
            if (tempGen) {
                mapBlockIndex.erase(tempGenHash);
            }
            rewardLedgerManager = std::move(origRM);
            InitializeAdamMinerRegCache(true);
        }
    } cleanup{pOrigTip, origBestBlock, fStateSaved, tempGenesis, tempGenesisHash, vHashes, vIndices, vAddedCoins, origRewardMgr};

    rewardLedgerManager.reset(new rewardledger::CRewardLedgerManager(1 << 20, true, true));

    auto makePoWLockScript = [](const CKey& k, const uint256& chHash, uint32_t nNonce, int64_t lockHeight) -> CScript {
        return BuildTestPoWLockScript(k, chHash, nNonce, lockHeight);
    };

    auto makeCoinLockScript = [](const CKey& k, int64_t lockHeight) -> CScript {
        return BuildTestCoinLockScript(k, lockHeight);
    };
    CBlockIndex* pPrev = nullptr;
    auto appendRegBlock = [&](int64_t nBlockTime) -> CBlockIndex* {
        const int h = pPrev->nHeight + 1;
        CBlock blk;
        blk.nVersion = 7;
        blk.hashPrevBlock = pPrev->GetBlockHash();
        blk.nTime = static_cast<uint32_t>(nBlockTime);
        blk.nBits = Params().GenesisBlock().nBits;
        blk.nNonce = static_cast<uint32_t>(h);
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cb.vout.push_back(CTxOut(0, CScript() << OP_TRUE));
        blk.vtx.push_back(cb);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        const uint256 bh = blk.GetHash();
        vHashes.push_back(bh);
        CBlockIndex* pIdx = new CBlockIndex(blk);
        pIdx->nHeight = h;
        pIdx->pprev = pPrev;
        pIdx->nBits = blk.nBits;
        auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx));
        pIdx->phashBlock = &(ins.first->first);
        pIdx->BuildSkip();
        vIndices.push_back(pIdx);
        chainActive.SetTip(pIdx);
        if (rewardLedgerManager && rewardledger::IsRewardLedgerActive(h)) {
            rewardledger::CRewardLedgerDiff rDiff;
            const uint256 prevLedgerHash = rewardledger::IsRewardLedgerActive(h - 1) ? pPrev->GetBlockHash() : uint256();
            BOOST_REQUIRE(rewardLedgerManager->PrepareBlock(bh, prevLedgerHash, h, {}, rewardledger::CRewardFlushSelection(), rDiff));
            BOOST_REQUIRE(rewardLedgerManager->CommitBlock(rDiff, false));
        }
        pPrev = pIdx;
        return pIdx;
    };

    CKey minerKey;
    minerKey.MakeNewKey(true);
    const CScript minerScript = GetScriptForDestination(minerKey.GetPubKey().GetID());
    CBasicKeyStore keystore;
    TestMemPoolEntryHelper entry;
    std::set<uint256> maturePoWTxids, matureCoinLockTxids;
    uint256 immaturePoWTxid, immatureCoinLockTxid;

    {
        LOCK2(cs_main, mempool.cs);
        mempool.clear();
        pOrigTip = chainActive.Tip();
        origBestBlock = pcoinsTip->GetBestBlock();
        fStateSaved = true;
        if (!pOrigTip) {
            tempGenesisHash = Params().GenesisBlock().GetHash();
            tempGenesis.reset(new CBlockIndex(Params().GenesisBlock()));
            tempGenesis->nHeight = 0;
            tempGenesis->pprev = nullptr;
            tempGenesis->nBits = Params().GenesisBlock().nBits;
            auto gIns = mapBlockIndex.insert(std::make_pair(tempGenesisHash, tempGenesis.get()));
            tempGenesis->phashBlock = &(gIns.first->first);
            tempGenesis->BuildSkip();
            chainActive.SetTip(tempGenesis.get());
        }
        pPrev = chainActive.Tip();
        BOOST_REQUIRE(pPrev != nullptr);

        const int64_t nowSlot = (GetAdjustedTime() / 15) * 15;
        while (pPrev->nHeight < 199) {
            const int nextH = pPrev->nHeight + 1;
            const int64_t targetTime = nowSlot - static_cast<int64_t>(205 - nextH) * 15;
            appendRegBlock(std::max<int64_t>(pPrev->GetBlockTime() + 15, targetTime));
        }
        pcoinsTip->SetBestBlock(pPrev->GetBlockHash());

        const uint256 chHash = pPrev->GetBlockHash();
        const uint256 zcTarget = GetZeroCoinPoWLimit(Params().NetworkIDString());

        // Verify deprecated 10 KRISTA PoW-Lock fails AcceptToMemoryPool with bad-txns-powlock-deprecated
        {
            CKey fundKey, regKey;
            fundKey.MakeNewKey(true);
            regKey.MakeNewKey(true);
            keystore.AddKey(fundKey);
            const CScript fundScript = GetScriptForDestination(fundKey.GetPubKey().GetID());
            const COutPoint depOut(uint256S("8100000000000000000000000000000000000000000000000000000000000099"), 0);
            pcoinsTip->AddCoin(depOut, Coin(CTxOut(15 * COIN, fundScript), 2, false, false), true);
            vAddedCoins.push_back(depOut);

            const CBLSPubKey regBlsPk = DeriveTestBlsPubKey(regKey);
            const uint32_t nonce = SolveZeroCoinPoWForTest(regKey.GetPubKey(), chHash, zcTarget, regBlsPk);
            CMutableTransaction depMtx;
            depMtx.vin.push_back(CTxIn(depOut));
            depMtx.vout.push_back(CTxOut(10 * COIN, makePoWLockScript(regKey, chHash, nonce, pPrev->nHeight + 200)));
            depMtx.vout.push_back(CTxOut(5 * COIN - 10000, fundScript));
            BOOST_REQUIRE(SignSignature(keystore, fundScript, depMtx, 0, 15 * COIN, SIGHASH_ALL));
            CValidationState depState;
            BOOST_CHECK(!AcceptToMemoryPool(mempool, depState, depMtx, false, nullptr, false, true));
            BOOST_CHECK_EQUAL(depState.GetRejectReason(), "bad-txns-powlock-deprecated");
        }

        // Add 2 mature (>= 100 confirmations) + 1 immature (< 100 confirmations) 250 KRISTA Coin-Lock txs
        for (int i = 0; i < 3; ++i) {
            CKey fundKey, regKey;
            fundKey.MakeNewKey(true);
            regKey.MakeNewKey(true);
            keystore.AddKey(fundKey);

            const CScript fundScript = GetScriptForDestination(fundKey.GetPubKey().GetID());
            const COutPoint prevOut(uint256S("8150000000000000000000000000000000000000000000000000000000000000"), static_cast<uint32_t>(i));
            const int coinHeight = (i < 2) ? 2 : (pPrev->nHeight - 80); // >= 100 confs vs 81 confs (< 100)
            pcoinsTip->AddCoin(prevOut, Coin(CTxOut(260 * COIN, fundScript), coinHeight, false, false), true);
            vAddedCoins.push_back(prevOut);

            CMutableTransaction mtx;
            mtx.vin.push_back(CTxIn(prevOut));
            mtx.vout.push_back(CTxOut(MINER_REGISTRATION_LOCK_AMOUNT, makeCoinLockScript(regKey, pPrev->nHeight + 200)));
            mtx.vout.push_back(CTxOut(10 * COIN - 10000, fundScript));
            BOOST_REQUIRE(SignSignature(keystore, fundScript, mtx, 0, 260 * COIN, SIGHASH_ALL));

            CTransaction ctx(mtx);
            if (i < 2) {
                matureCoinLockTxids.insert(ctx.GetHash());
            } else {
                immatureCoinLockTxid = ctx.GetHash();
            }
            mempool.addUnchecked(ctx.GetHash(), entry.Fee(10000).Time(GetTime()).Priority(1e8).Height(pPrev->nHeight).FromTx(mtx, &mempool));
        }
        BOOST_CHECK_EQUAL(mempool.size(), 3U);
    }

    // Block 1: must include strictly 1 mature Coin-Lock tx, deferring immature input!
    std::unique_ptr<CBlockTemplate> pbt1(CreateNewBlock(minerScript, nullptr, false));
    BOOST_REQUIRE(pbt1 != nullptr);

    std::set<uint256> confirmedMatureCoinLockTxids;
    int nCoinLockInBlock1 = 0;
    for (size_t idx = 1; idx < pbt1->block.vtx.size(); ++idx) {
        const uint256 txid = pbt1->block.vtx[idx].GetHash();
        BOOST_CHECK(txid != immatureCoinLockTxid);
        if (matureCoinLockTxids.count(txid)) {
            nCoinLockInBlock1++;
            confirmedMatureCoinLockTxids.insert(txid);
        }
    }
    BOOST_CHECK_EQUAL(nCoinLockInBlock1, ADAM_MAX_COIN_LOCK_TX_PER_BLOCK);

    // Confirm Block 1's 1 Coin-Lock tx, leaving 1 mature + 1 immature in mempool
    {
        LOCK2(cs_main, mempool.cs);
        std::list<CTransaction> removed;
        for (size_t idx = 1; idx < pbt1->block.vtx.size(); ++idx) {
            const CTransaction& confirmedTx = pbt1->block.vtx[idx];
            for (const CTxIn& txin : confirmedTx.vin) {
                pcoinsTip->SpendCoin(txin.prevout);
            }
            mempool.remove(confirmedTx, removed, true);
        }
        appendRegBlock(pPrev->GetBlockTime() + 15);
        pcoinsTip->SetBestBlock(pPrev->GetBlockHash());
        BOOST_CHECK_EQUAL(mempool.size(), 2U);
    }

    // Block 2: must include the remaining 1 mature Coin-Lock tx while still deferring the immature tx!
    std::unique_ptr<CBlockTemplate> pbt2(CreateNewBlock(minerScript, nullptr, false));
    BOOST_REQUIRE(pbt2 != nullptr);

    int nCoinLockInBlock2 = 0;
    for (size_t idx = 1; idx < pbt2->block.vtx.size(); ++idx) {
        const uint256 txid = pbt2->block.vtx[idx].GetHash();
        BOOST_CHECK(txid != immatureCoinLockTxid);
        if (matureCoinLockTxids.count(txid)) {
            nCoinLockInBlock2++;
            confirmedMatureCoinLockTxids.insert(txid);
        }
    }
    BOOST_CHECK_EQUAL(nCoinLockInBlock2, 1);
    BOOST_CHECK_EQUAL(confirmedMatureCoinLockTxids.size(), 2U);

    // Mixed Zero-Coin PoW + 2 Coin-Lock txs in mempool:
    // Block includes strictly 1 Zero-Coin Free Entry + 1 Coin-Lock!
    {
        LOCK2(cs_main, mempool.cs);
        mempool.clear();
        appendRegBlock(pPrev->GetBlockTime() + 15);
        pcoinsTip->SetBestBlock(pPrev->GetBlockHash());

        const uint256 chHash = pPrev->GetBlockHash();
        const uint256 zcTarget = GetZeroCoinPoWLimit(Params().NetworkIDString());

        CKey zcKey;
        zcKey.MakeNewKey(true);
        const CBLSPubKey zcBlsPk = DeriveTestBlsPubKey(zcKey);
        const uint32_t zcNonce = SolveZeroCoinPoWForTest(zcKey.GetPubKey(), chHash, zcTarget, zcBlsPk);
        CMutableTransaction zcMtx;
        zcMtx.vin.push_back(CTxIn(COutPoint(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0), CScript() << OP_0));
        zcMtx.vout.push_back(CTxOut(0, makePoWLockScript(zcKey, chHash, zcNonce, pPrev->nHeight + 50)));
        SignZeroCoinTxForTest(zcMtx, zcKey);
        CTransaction zcCtx(zcMtx);
        BOOST_REQUIRE(IsZeroCoinPoWTransaction(zcCtx));
        mempool.addUnchecked(zcCtx.GetHash(), entry.Fee(0).Time(GetTime()).Priority(1e9).Height(pPrev->nHeight).FromTx(zcMtx, &mempool));

        for (int i = 0; i < 2; ++i) {
            CKey fundKey, regKey;
            fundKey.MakeNewKey(true);
            regKey.MakeNewKey(true);
            keystore.AddKey(fundKey);
            const CScript fundScript = GetScriptForDestination(fundKey.GetPubKey().GetID());
            const COutPoint prevOut(uint256S("8250000000000000000000000000000000000000000000000000000000000000"), static_cast<uint32_t>(i));
            pcoinsTip->AddCoin(prevOut, Coin(CTxOut(260 * COIN, fundScript), 2, false, false), true);
            vAddedCoins.push_back(prevOut);

            CMutableTransaction mtx;
            mtx.vin.push_back(CTxIn(prevOut));
            mtx.vout.push_back(CTxOut(MINER_REGISTRATION_LOCK_AMOUNT, makeCoinLockScript(regKey, pPrev->nHeight + 200)));
            mtx.vout.push_back(CTxOut(10 * COIN - 10000, fundScript));
            BOOST_REQUIRE(SignSignature(keystore, fundScript, mtx, 0, 260 * COIN, SIGHASH_ALL));
            CTransaction ctx(mtx);
            mempool.addUnchecked(ctx.GetHash(), entry.Fee(10000).Time(GetTime()).Priority(1e8).Height(pPrev->nHeight).FromTx(mtx, &mempool));
        }
        BOOST_CHECK_EQUAL(mempool.size(), 3U);
    }

    std::unique_ptr<CBlockTemplate> pbt3(CreateNewBlock(minerScript, nullptr, false));
    BOOST_REQUIRE(pbt3 != nullptr);
    int nZeroCoinInBlock3 = 0, nCoinLockInBlock3 = 0;
    for (size_t idx = 1; idx < pbt3->block.vtx.size(); ++idx) {
        const CTransaction& btx = pbt3->block.vtx[idx];
        const bool isZc = IsZeroCoinPoWTransaction(btx);
        if (isZc) nZeroCoinInBlock3++;
        for (const CTxOut& txout : btx.vout) {
            CPubKey regPubKey;
            int64_t nRegLockTime = 0;
            CKeyID regKeyId;
            if (MatchCoinLockRegistration(txout.scriptPubKey, regPubKey, nRegLockTime, regKeyId)) {
                nCoinLockInBlock3++;
                break;
            }
        }
    }
    BOOST_CHECK_EQUAL(nZeroCoinInBlock3, 1);
    BOOST_CHECK_EQUAL(nCoinLockInBlock3, ADAM_MAX_COIN_LOCK_TX_PER_BLOCK);
}

BOOST_AUTO_TEST_CASE(adam_fairness_17algo_and_compressed_pubkey_test)
{
    // 1. Uniform 17 single-pass algorithm sampling (excludes asymmetric algo 11 = X11KVS)
    CKey sampleKey;
    sampleKey.MakeNewKey(true);
    CPubKey samplePk = sampleKey.GetPubKey();
    for (int i = 0; i < 10000; ++i) {
        CHashWriter ss(SER_GETHASH, 0);
        ss << uint256S("1234567890abcdef1234567890abcdef1234567890abcdef1234567890abcdef") << i;
        int a1 = -1, a2 = -1, a3 = -1;
        GetAdam3PermutationAlgos(ss.GetHash(), samplePk, a1, a2, a3);
        BOOST_CHECK_NE(a1, 11);
        BOOST_CHECK_NE(a2, 11);
        BOOST_CHECK_NE(a3, 11);
        BOOST_CHECK(a1 >= 0 && a1 <= 17);
        BOOST_CHECK(a2 >= 0 && a2 <= 17);
        BOOST_CHECK(a3 >= 0 && a3 <= 17);
        BOOST_CHECK(a1 != a2 && a2 != a3 && a1 != a3);
    }

    // 2. VerifyAdamSolution rejects uncompressed 65B pubkeys under UPGRADE_FAIRNESS, accepts 33B compressed pubkeys
    const CBaseChainParams::Network prevNet = Params().NetworkID();
    struct RestoreNet {
        CBaseChainParams::Network net;
        ~RestoreNet() { SelectParams(net); }
    } restoreNet{prevNet};
    SelectParams(CBaseChainParams::REGTEST);

    auto buildSignedV12Sol = [](const CKey& k, const uint256& prevHash, const uint256& seed) -> std::vector<unsigned char> {
        const CPubKey pk = k.GetPubKey();
        CBLSSecretKey blsSk = DeriveBLSFromCKey(k);
        const uint32_t nNonce = 42;
        unsigned char inputBuf[104];
        const unsigned int keyLen = pk.size();
        memcpy(inputBuf, seed.begin(), 32);
        inputBuf[32] = static_cast<unsigned char>(keyLen);
        memcpy(inputBuf + 33, pk.begin(), keyLen);
        WriteLE32(inputBuf + 33 + keyLen, nNonce);
        const size_t inputLen = 37 + keyLen;

        int a1 = -1, a2 = -1, a3 = -1;
        GetAdam3PermutationAlgos(prevHash, pk, a1, a2, a3);
        uint256 h3 = CalculateAdamPuzzleHash(a3, inputBuf, inputBuf + inputLen);
        uint256 h2 = CalculateAdamPuzzleHash(a2, h3.begin(), h3.begin() + 32);
        uint256 pHash = CalculateAdamPuzzleHash(a1, h2.begin(), h2.begin() + 32);

        std::vector<unsigned char> vchSig;
        BOOST_REQUIRE(SignBLSWithECDSAFallback(pHash, k, blsSk, vchSig, GetBLSDomainTag(BLSDomain::ADAM_SOL)));
        CDataStream ssSol(SER_NETWORK, PROTOCOL_VERSION);
        ssSol << nNonce << vchSig;
        return std::vector<unsigned char>(ssSol.begin(), ssSol.end());
    };

    const uint256 prevHash = uint256S("0101010101010101010101010101010101010101010101010101010101010101");
    const uint256 adamSeed = uint256S("0202020202020202020202020202020202020202020202020202020202020202");

    CKey uncompKey;
    uncompKey.MakeNewKey(false);
    BOOST_REQUIRE_EQUAL(uncompKey.GetPubKey().size(), 65U);
    std::vector<unsigned char> solUncomp = buildSignedV12Sol(uncompKey, prevHash, adamSeed);
    BOOST_CHECK(!VerifyAdamSolution(prevHash, adamSeed, uncompKey.GetPubKey(), solUncomp, 0x207fffff, 12, 500, 0));

    CKey compKey;
    compKey.MakeNewKey(true);
    BOOST_REQUIRE_EQUAL(compKey.GetPubKey().size(), 33U);
    std::vector<unsigned char> solComp = buildSignedV12Sol(compKey, prevHash, adamSeed);
    BOOST_CHECK(VerifyAdamSolution(prevHash, adamSeed, compKey.GetPubKey(), solComp, 0x207fffff, 12, 500, 0));
}

BOOST_AUTO_TEST_CASE(model_d_pre_quorum_header_check_test)
{
    ScopedChainParams mainParams(CBaseChainParams::MAIN);
    const Consensus::Params& consensus = Params().GetConsensus();
    const uint256 prevHash = uint256S("00000123456789abcdef0123456789abcdef0123456789abcdef0123456789ab");

    CBlockIndex prevIdx;
    prevIdx.pprev = nullptr;
    prevIdx.nHeight = 4999;
    prevIdx.nVersion = 12;
    prevIdx.phashBlock = &prevHash;
    prevIdx.nBits = consensus.powLimit.GetCompact();
    const int64_t nowSlot = (GetAdjustedTime() / consensus.nTimeSlotLength) * consensus.nTimeSlotLength;
    prevIdx.nTime = static_cast<unsigned int>(nowSlot - 30);

    CBlockHeader hdr;
    hdr.nVersion = 12;
    hdr.hashPrevBlock = prevHash;
    hdr.nTime = prevIdx.nTime + 30;
    hdr.nBits = GetNextWorkRequired(&prevIdx, &hdr);
    hdr.nNonce = 0;

    auto makeCanonicalSol = [&](const CKey& k, const CBLSSecretKey& bls) -> std::vector<unsigned char> {
        std::vector<unsigned char> sig;
        BOOST_REQUIRE(SignBLSWithECDSAFallback(prevHash, k, bls, sig, GetBLSDomainTag(BLSDomain::ADAM_SOL)));
        CDataStream ssSol(SER_NETWORK, PROTOCOL_VERSION);
        ssSol << static_cast<uint32_t>(0) << sig;
        return std::vector<unsigned char>(ssSol.begin(), ssSol.end());
    };

    CKey coordKey;
    coordKey.MakeNewKey(true);
    CBLSSecretKey coordBls = DeriveBLSFromCKey(coordKey);
    hdr.vAdamMiners.push_back(coordKey.GetPubKey());
    hdr.vAdamSolutions.push_back(makeCanonicalSol(coordKey, coordBls));
    for (int i = 1; i < 5; ++i) {
        CKey k;
        k.MakeNewKey(true);
        CBLSSecretKey bls = DeriveBLSFromCKey(k);
        hdr.vAdamMiners.push_back(k.GetPubKey());
        hdr.vAdamSolutions.push_back(makeCanonicalSol(k, bls));
    }

    BOOST_REQUIRE(SignBLSWithECDSAFallback(prevHash, coordKey, coordBls, hdr.vAdamVRFProof, GetBLSDomainTag(BLSDomain::ADAM_VRF)));
    BOOST_REQUIRE(SignBLSWithECDSAFallback(hdr.GetHash(), coordKey, coordBls, hdr.vAdamCoordinatorSig, GetBLSDomainTag(BLSDomain::ADAM_COORD)));

    // 1. Empty vQuorumSig must fail with missing-quorum-sig when fCheckQuorumSig=true
    CValidationState st1;
    BOOST_CHECK(!ContextualCheckBlockHeader(hdr, st1, &prevIdx, true));
    BOOST_CHECK_EQUAL(st1.GetRejectReason(), "missing-quorum-sig");

    // 2. Empty vQuorumSig must pass pre-quorum validation when fCheckQuorumSig=false
    CValidationState st2;
    BOOST_CHECK(ContextualCheckBlockHeader(hdr, st2, &prevIdx, false));

    // 3. Oversized vQuorumSig must fail even when fCheckQuorumSig=false
    hdr.vQuorumSig.assign(4097, 0x33);
    CValidationState st3;
    BOOST_CHECK(!ContextualCheckBlockHeader(hdr, st3, &prevIdx, false));

    // 4. Malformed vQuorumSig must fail with bad-quorum-sig-format even when fCheckQuorumSig=false
    hdr.vQuorumSig = {0x01, 0x02};
    CValidationState st4;
    BOOST_CHECK(!ContextualCheckBlockHeader(hdr, st4, &prevIdx, false));
    BOOST_CHECK_EQUAL(st4.GetRejectReason(), "bad-quorum-sig-format");

    // 5. Well-formed 99-byte compact 0x02 vQuorumSig must pass header syntax check with fCheckQuorumSig=true
    llmq::CQuorumSignature qsig;
    qsig.nFormat = llmq::CQuorumSignature::FORMAT_COMPACT_AGG_BLS;
    qsig.nSignerMask = 0x000Fu;
    qsig.nAggMask = 0x000Fu;
    BOOST_REQUIRE(qsig.aggSig.Sign(coordBls, hdr.GetHash(), GetBLSDomainTag(BLSDomain::LLMQ_BLOCK)));
    CDataStream ssQ(SER_NETWORK, PROTOCOL_VERSION);
    ssQ << qsig;
    BOOST_CHECK_EQUAL(ssQ.size(), 99U);
    hdr.vQuorumSig.assign(ssQ.begin(), ssQ.end());
    CValidationState st5;
    BOOST_CHECK(ContextualCheckBlockHeader(hdr, st5, &prevIdx, true));

    // 6. Malformed raw-byte ADAM solution (non-canonical encoding) must fail with bad-adam-header-solution
    {
        CBlockHeader hdrBadSol = hdr;
        hdrBadSol.vAdamSolutions[0].assign(64, 0x01);
        BOOST_REQUIRE(SignBLSWithECDSAFallback(hdrBadSol.GetHash(), coordKey, coordBls, hdrBadSol.vAdamCoordinatorSig, GetBLSDomainTag(BLSDomain::ADAM_COORD)));
        CValidationState stBadSol;
        BOOST_CHECK(!ContextualCheckBlockHeader(hdrBadSol, stBadSol, &prevIdx, false));
        BOOST_CHECK_EQUAL(stBadSol.GetRejectReason(), "bad-adam-header-solution");
    }

    {
        LOCK(cs_recent_vrf_proofs);
        mapRecentVRFProofs.erase(hdr.GetHash());
    }
}

BOOST_AUTO_TEST_CASE(adam_phase2_coord_llmq_cache_regression_test)
{
    const CBaseChainParams::Network prevNet = Params().NetworkID();
    CBlockIndex* const pOrigTip = chainActive.Tip();
    const bool origPingInit = g_fAdamStateInitialized;
    std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIndices;
    std::vector<COutPoint> vCoins;
    struct Cleanup {
        CBaseChainParams::Network net;
        CBlockIndex* tip;
        bool pingInit;
        std::unique_ptr<dip3::CDeterministicMNManager>& origM;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& idxs;
        std::vector<COutPoint>& coins;
        ~Cleanup() {
            BumpAdamStateGen();
            for (const COutPoint& o : coins) {
                pcoinsTip->SpendCoin(o);
            }
            chainActive.SetTip(tip);
            for (size_t i = 0; i < idxs.size(); ++i) {
                mapBlockIndex.erase(hashes[i]);
                delete idxs[i];
            }
            llmq::ClearQuorumCache();
            g_fAdamStateInitialized = pingInit;
            deterministicMNManager = std::move(origM);
            InitializeAdamMinerRegCache(true);
            boost::system::error_code ec;
            fs::remove(GetBlockPosFilename(CDiskBlockPos(97, 0), "blk"), ec);
            SelectParams(net);
        }
    } cleanup{prevNet, pOrigTip, origPingInit, origMgr, vHashes, vIndices, vCoins};

    // 1. H-3: GetAdamFallbackCoordinatorForSlot ignores local mapSolutions under V3, whereas pre-V3 depends on mapSolutions
    {
        SelectParams(CBaseChainParams::REGTEST);
        const uint256 fbSeed = uint256S("5555555555555555555555555555555555555555555555555555555555555555");
        std::vector<CPubKey> vMiners;
        for (int i = 0; i < 5; ++i) {
            vMiners.push_back(GetAdamDeterministicKey(i).GetPubKey());
        }
        std::vector<CPubKey> vRanked = RankValidatorsByPoBLSDistance(fbSeed, 500, vMiners, {});
        BOOST_REQUIRE_EQUAL(vRanked.size(), 5U);
        const CPubKey topRanked = vRanked[0];
        const CPubKey otherMiner = vRanked[vRanked.size() - 1];

        std::map<CPubKey, std::vector<unsigned char>> mapOnlyOther;
        {
            CKey otherKey;
            for (int i = 0; i < 5; ++i) {
                if (GetAdamDeterministicKey(i).GetPubKey() == otherMiner) {
                    otherKey = GetAdamDeterministicKey(i);
                    break;
                }
            }
            BOOST_REQUIRE(otherKey.IsValid());
            CBLSSecretKey otherBls = DeriveBLSFromCKey(otherKey);
            std::vector<unsigned char> vchTicketSig;
            BOOST_REQUIRE(SignBLSWithECDSAFallback(fbSeed, otherKey, otherBls, vchTicketSig, GetBLSDomainTag(BLSDomain::ADAM_SOL)));
            CDataStream ssSol(SER_NETWORK, PROTOCOL_VERSION);
            ssSol << (uint32_t)1 << vchTicketSig;
            mapOnlyOther[otherMiner] = std::vector<unsigned char>(ssSol.begin(), ssSol.end());
        }
        std::map<CPubKey, std::vector<unsigned char>> mapEmpty;

        CPubKey fb1, prevFb1, fb2, prevFb2;
        int rot1 = -1, rot2 = -1;
        BOOST_REQUIRE(GetAdamFallbackCoordinatorForSlot(fbSeed, 500, 45, vMiners, mapOnlyOther, fb1, prevFb1, rot1));
        BOOST_REQUIRE(GetAdamFallbackCoordinatorForSlot(fbSeed, 500, 45, vMiners, mapEmpty, fb2, prevFb2, rot2));
        BOOST_CHECK(fb1 == fb2);
        BOOST_CHECK(fb1 == topRanked);
    }

    // 2. C-2 & M-2: Testnet DIP3 + V3 pre-seed snapshot (seedHeight - 1), proTxHash sort, and SelectAdamNodes fOpenEntry cache isolation
    SelectParams(CBaseChainParams::TESTNET);
    g_fAdamStateInitialized = true;
    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));

    BOOST_REQUIRE(pOrigTip != nullptr);
    CBlockIndex* pPrev = pOrigTip;
    unsigned int nextDiskPos97 = 0;
    auto pushBlock = [&](const std::vector<CTransaction>& txs) -> CBlockIndex* {
        const int h = pPrev->nHeight + 1;
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pPrev->GetBlockHash();
        blk.nTime = pPrev->nTime + 30;
        blk.nNonce = (uint32_t)h;
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cb.vout.push_back(CTxOut(0, CScript()));
        blk.vtx.push_back(cb);
        for (const auto& t : txs) blk.vtx.push_back(t);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        vHashes.push_back(blk.GetHash());
        {
            LOCK(cs_recent_vrf_proofs);
            mapRecentVRFProofs[vHashes.back()] = blk.vAdamVRFProof;
        }
        CBlockIndex* pIdx = new CBlockIndex(blk);
        pIdx->nHeight = h;
        pIdx->pprev = pPrev;
        if (!txs.empty()) {
            CDiskBlockPos pos(97, nextDiskPos97);
            BOOST_REQUIRE(WriteBlockToDisk(blk, pos));
            nextDiskPos97 = pos.nPos + ::GetSerializeSize(blk, SER_DISK, CLIENT_VERSION);
            pIdx->nFile = pos.nFile;
            pIdx->nDataPos = pos.nPos;
            pIdx->nStatus |= BLOCK_HAVE_DATA;
        }
        auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx));
        pIdx->phashBlock = &(ins.first->first);
        pIdx->BuildSkip();
        vIndices.push_back(pIdx);
        chainActive.SetTip(pIdx);
        CValidationState st;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, pIdx, st, *pcoinsTip, false));
        pPrev = pIdx;
        return pIdx;
    };

    while (pPrev->nHeight < 999) {
        pushBlock({});
    }
    auto makeProReg = [&](int idx, CKey& ownerOut, COutPoint& colOut) -> CTransaction {
        ownerOut = GetAdamDeterministicKey(idx);
        const CPubKey pk = ownerOut.GetPubKey();
        const CScript spk = GetScriptForDestination(pk.GetID());
        colOut = COutPoint(uint256S("b100000000000000000000000000000000000000000000000000000000000000"), (uint32_t)idx);
        COutPoint feeOut(uint256S("b200000000000000000000000000000000000000000000000000000000000000"), (uint32_t)idx);
        pcoinsTip->AddCoin(colOut, Coin(CTxOut(4200 * COIN, spk), 10, false, false), true);
        pcoinsTip->AddCoin(feeOut, Coin(CTxOut(1 * COIN, spk), 10, false, false), true);
        vCoins.push_back(colOut);
        vCoins.push_back(feeOut);

        CBLSSecretKey opSk;
        opSk.MakeNewKey();
        CMutableTransaction mtx;
        mtx.vin.push_back(CTxIn(feeOut));
        dip3::CProRegTx ptx;
        ptx.nVersion = 2;
        ptx.collateralOutpoint = colOut;
        ptx.addr = LookupNumeric("198.51.100.60", 27900 + idx);
        ptx.pubKeyOwner = pk;
        ptx.blsPubKeyOperator = CBLSPubKey(opSk);
        BOOST_REQUIRE(ptx.blsPoP.SignPoP(opSk));
        ptx.keyIDVoting = pk.GetID();
        ptx.nOperatorReward = 0;
        ptx.scriptPayout = spk;
        ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtx));
        BOOST_REQUIRE(ownerOut.Sign(ptx.GetSignHash(), ptx.vchSig));
        mtx.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx)));
        return CTransaction(mtx);
    };

    // Register 5 MNs at height 1000 (strictly before epoch 1010's snapshot height = 1008)
    std::vector<CTransaction> preSnapTxs;
    std::set<CPubKey> setPreSnapPks;
    for (int i = 0; i < 5; ++i) {
        CKey owner;
        COutPoint col;
        preSnapTxs.push_back(makeProReg(i, owner, col));
        setPreSnapPks.insert(owner.GetPubKey());
    }
    pushBlock(preSnapTxs); // height 1000

    // KTIP-0016: register 5 non-MN Free Entry miners (heights 1001..1005) mined to Mainnet target so SelectAdamNodes on MAIN succeeds at 1015
    {
        static const COutPoint zcSentinel(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);
        const uint256 mainZeroTarget = GetZeroCoinPoWLimit("main");
        for (int m = 0; m < 5; ++m) {
            CKey mk;
            mk.MakeNewKey(true);
            const CPubKey pk = mk.GetPubKey();
            const uint256 ch = pPrev->GetBlockHash();
            const int hNext = pPrev->nHeight + 1;
            const CBLSPubKey blsPk = DeriveTestBlsPubKey(mk);
            const uint32_t nonce = SolveZeroCoinPoWForTest(pk, ch, mainZeroTarget, blsPk);
            CMutableTransaction ztx;
            ztx.vin.push_back(CTxIn(zcSentinel));
            ztx.vout.push_back(CTxOut(0, BuildTestPoWLockScript(mk, ch, nonce, hNext + 260)));
            SignZeroCoinTxForTest(ztx, mk);
            pushBlock({CTransaction(ztx)});
        }
    }

    while (pPrev->nHeight < 1008) {
        pushBlock({});
    }
    // Register a 6th MN at height 1009 (= seedHeight for epoch 1010, AFTER snapHeight 1008!)
    CKey lateOwner;
    COutPoint lateCol;
    pushBlock({makeProReg(5, lateOwner, lateCol)}); // height 1009
    InitializeAdamMinerRegCache(true);

    while (pPrev->nHeight < 1014) {
        pushBlock({});
    }

    // Epoch 1010..1019 (Testnet fRotationActive=true -> quorumEpochInterval=10, seedHeight=1009, snapHeight=1008):
    // Late MN registered at 1009 MUST NOT enter quorum at 1015
    llmq::CQuorum q1015 = llmq::GetActiveQuorum(1015, pPrev, pcoinsTip);
    BOOST_REQUIRE_EQUAL(q1015.members.size(), 5U);
    for (const auto& m : q1015.members) {
        BOOST_CHECK(setPreSnapPks.count(m.pubKeyMasternode) > 0);
        BOOST_CHECK(m.pubKeyMasternode != lateOwner.GetPubKey());
    }

    std::set<CPubKey> mnPoolPks;
    std::vector<CPubKey> fullPool = GetAdamMinerPool(1014, pcoinsTip, &mnPoolPks);
    BOOST_CHECK(mnPoolPks.count(lateOwner.GetPubKey()) > 0);

    // Verify SelectAdamNodes selects 10 non-MN miners cleanly
    {
        const uint256 sameSeed = GetAdamSeed(pPrev);
        SelectParams(CBaseChainParams::MAIN);
        std::vector<CPubKey> vMainMiners;
        CPubKey cMainCoord;
        BOOST_CHECK(SelectAdamNodes(sameSeed, Params().GetConsensus(), vMainMiners, cMainCoord, 1015, pcoinsTip));
        BOOST_CHECK(!vMainMiners.empty());
    }
}

BOOST_AUTO_TEST_CASE(adam_collect_cached_solutions_sync_test)
{
    struct CacheGuard {
        std::map<uint256, std::map<CPubKey, std::vector<unsigned char>>> saved;
        CacheGuard() {
            LOCK(cs_adam_solutions);
            saved.swap(mapAdamSolutionsCache);
        }
        ~CacheGuard() {
            LOCK(cs_adam_solutions);
            mapAdamSolutionsCache.swap(saved);
        }
    } guard;

    const uint256 tipHash = uint256S("00000000000000000000000000000000000000000000000000000000deadbeef");
    const uint256 unknownTipHash = uint256S("00000000000000000000000000000000000000000000000000000000cafebabe");

    BOOST_CHECK(CollectCachedAdamSolutionsForTip(uint256()).empty());
    BOOST_CHECK(CollectCachedAdamSolutionsForTip(unknownTipHash).empty());

    std::set<CPubKey> expectedValidKeys;
    {
        LOCK(cs_adam_solutions);
        auto& tipMap = mapAdamSolutionsCache[tipHash];

        // Invalid key, empty solution, and oversized (>512) solution must be filtered out
        tipMap[CPubKey()] = std::vector<unsigned char>(32, 0x11);

        CKey emptySolKey;
        emptySolKey.MakeNewKey(true);
        tipMap[emptySolKey.GetPubKey()] = std::vector<unsigned char>();

        CKey oversizedSolKey;
        oversizedSolKey.MakeNewKey(true);
        tipMap[oversizedSolKey.GetPubKey()] = std::vector<unsigned char>(513, 0x22);

        for (int i = 0; i < 40; ++i) {
            CKey k;
            k.MakeNewKey(true);
            CPubKey pk = k.GetPubKey();
            BOOST_REQUIRE(pk.IsValid());
            expectedValidKeys.insert(pk);
            tipMap[pk] = std::vector<unsigned char>(32, static_cast<unsigned char>(0x30 + (i % 16)));
        }
    }

    BOOST_CHECK(CollectCachedAdamSolutionsForTip(tipHash, 0).empty());
    BOOST_CHECK(CollectCachedAdamSolutionsForTip(unknownTipHash).empty());

    BOOST_CHECK_EQUAL(MAX_ADAMSOL_SYNC_PER_PEER, 32U);
    const std::vector<CAdamSolutionMsg> vDefault = CollectCachedAdamSolutionsForTip(tipHash);
    BOOST_CHECK_EQUAL(vDefault.size(), MAX_ADAMSOL_SYNC_PER_PEER);
    std::set<CPubKey> seenKeys;
    for (const auto& msg : vDefault) {
        BOOST_CHECK(msg.hashPrevBlock == tipHash);
        BOOST_CHECK(msg.minerKey.IsValid());
        BOOST_CHECK(expectedValidKeys.count(msg.minerKey) == 1U);
        BOOST_CHECK(!msg.vchSolution.empty() && msg.vchSolution.size() <= 512U);
        seenKeys.insert(msg.minerKey);
    }
    BOOST_CHECK_EQUAL(seenKeys.size(), MAX_ADAMSOL_SYNC_PER_PEER);

    const std::vector<CAdamSolutionMsg> vCapped = CollectCachedAdamSolutionsForTip(tipHash, 5);
    BOOST_CHECK_EQUAL(vCapped.size(), 5U);

    const std::vector<CAdamSolutionMsg> vAllValid = CollectCachedAdamSolutionsForTip(tipHash, 64);
    BOOST_CHECK_EQUAL(vAllValid.size(), 40U);
}

BOOST_AUTO_TEST_CASE(hardening_v4_bls_reg_fork_maturity_and_cltv_test)
{
    ScopedChainParams regParams(CBaseChainParams::REGTEST);
    LOCK(cs_main);
    CCoinsView dummyView;
    CCoinsViewCache testCoins(&dummyView);
    CBlockIndex* pOrigTip = chainActive.Tip();
    std::unique_ptr<CBlockIndex> tempGenesis;
    uint256 tempGenesisHash;
    if (!pOrigTip) {
        tempGenesisHash = Params().GenesisBlock().GetHash();
        tempGenesis.reset(new CBlockIndex(Params().GenesisBlock()));
        tempGenesis->nHeight = 0;
        tempGenesis->pprev = nullptr;
        auto gIns = mapBlockIndex.insert(std::make_pair(tempGenesisHash, tempGenesis.get()));
        tempGenesis->phashBlock = &(gIns.first->first);
        tempGenesis->BuildSkip();
        chainActive.SetTip(tempGenesis.get());
    }
    CBlockIndex* pPrev = chainActive.Tip();
    BOOST_REQUIRE(pPrev != nullptr);
    const int baseH = pPrev->nHeight;

    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIndices;
    std::vector<COutPoint> vAddedCoins;
    auto appendTestBlock = [&](const std::vector<CTransaction>& extraTxs) -> CBlockIndex* {
        const int h = pPrev->nHeight + 1;
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pPrev->GetBlockHash();
        blk.nTime = pPrev->nTime + 30;
        blk.nNonce = (uint32_t)h;
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cb.vout.push_back(CTxOut(0, CScript()));
        blk.vtx.push_back(cb);
        for (const auto& tx : extraTxs) blk.vtx.push_back(tx);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        uint256 bh = blk.GetHash();
        vHashes.push_back(bh);
        CBlockIndex* pIdx = new CBlockIndex(blk);
        pIdx->nHeight = h;
        pIdx->pprev = pPrev;
        auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx));
        pIdx->phashBlock = &(ins.first->first);
        pIdx->BuildSkip();
        CDiskBlockPos pos;
        WriteBlockToDisk(blk, pos);
        pIdx->nFile = pos.nFile;
        pIdx->nDataPos = pos.nPos;
        pIdx->nStatus |= BLOCK_HAVE_DATA;
        vIndices.push_back(pIdx);
        chainActive.SetTip(pIdx);
        testCoins.SetBestBlock(bh);
        RegisterBlockAdamActivity(blk, h, &testCoins);
        pPrev = pIdx;
        return pIdx;
    };

    // 1. C-5b: V4 BLS+PoP validation (valid, missing, bad PoP, duplicate BLS) & puzzle binding
    {
        CKey kA, kB;
        kA.MakeNewKey(true);
        kB.MakeNewKey(true);
        CBLSSecretKey blsA = DeriveBLSFromCKey(kA);
        CBLSSecretKey blsB = DeriveBLSFromCKey(kB);
        CBLSPubKey pkBlsA(blsA), pkBlsB(blsB);
        CBLSSignature popA, popWrong;
        BOOST_REQUIRE(popA.SignPoP(blsA));
        BOOST_REQUIRE(popWrong.SignPoP(blsB));

        std::string err;
        BOOST_CHECK(CheckRegistrationBlsBinding(kA.GetPubKey(), pkBlsA, popA, baseH + 1, pPrev, &testCoins, true, err));
        BOOST_CHECK(!CheckRegistrationBlsBinding(kA.GetPubKey(), CBLSPubKey(), CBLSSignature(), baseH + 1, pPrev, &testCoins, true, err));
        BOOST_CHECK_EQUAL(err, "bad-txns-minerreg-missing-bls");
        BOOST_CHECK(!CheckRegistrationBlsBinding(kA.GetPubKey(), pkBlsA, popWrong, baseH + 1, pPrev, &testCoins, true, err));
        BOOST_CHECK_EQUAL(err, "bad-txns-minerreg-bls-pop");

        // PoW registration puzzle hash commits to BLS public key under Zero-Coin KRZC/SYBILV4
        const uint256 ch = pPrev->GetBlockHash();
        const uint256 targetMiner = GetZeroCoinPoWLimit(Params().NetworkIDString());
        const uint32_t nonceBound = SolveZeroCoinPoWForTest(kA.GetPubKey(), ch, targetMiner, pkBlsA);
        BOOST_CHECK(ComputeZeroCoinRegistrationHash(nonceBound, ch, kA.GetPubKey(), pkBlsA) <= targetMiner);
        BOOST_CHECK(ComputeZeroCoinRegistrationHash(nonceBound, ch, kA.GetPubKey(), pkBlsB) !=
                    ComputeZeroCoinRegistrationHash(nonceBound, ch, kA.GetPubKey(), pkBlsA));
    }

    // 2. H-6: Fork-safe pinned BLS lookup + UnpinBLSPubKeysAtHeight
    {
        CKey ecdsaA, ecdsaB;
        ecdsaA.MakeNewKey(true);
        ecdsaB.MakeNewKey(true);
        CBLSSecretKey blsSk;
        blsSk.MakeNewKey();
        CBLSPubKey blsPk(blsSk);

        CBlockIndex* pActiveIdx = appendTestBlock({});
        const uint256 activeHash = pActiveIdx->GetBlockHash();

        CBlockIndex sideIdx;
        sideIdx.nHeight = pActiveIdx->nHeight;
        uint256 sideHash = uint256S("0x7777777777777777777777777777777777777777777777777777777777777777");
        sideIdx.phashBlock = &sideHash;

        // Pin on disconnected fork block first: active-chain predicate ignores fork-only pin
        BOOST_REQUIRE(PinBLSPubKey(ecdsaA.GetPubKey(), blsPk, sideIdx.nHeight, sideHash));
        const PinActivePredicate activePred = MakeActiveChainPinPredicate(pPrev);
        BOOST_CHECK(!IsBLSPubKeyPinnedToOther(ecdsaB.GetPubKey(), blsPk, activePred));
        UnpinBLSPubKeysAtHeight(sideIdx.nHeight, sideHash);

        // Pin on active chain block: another ECDSA owner is blocked; same ECDSA owner is allowed; unpin cleans up
        BOOST_REQUIRE(PinBLSPubKey(ecdsaA.GetPubKey(), blsPk, pActiveIdx->nHeight, activeHash, activePred));
        BOOST_CHECK(!IsBLSPubKeyPinnedToOther(ecdsaA.GetPubKey(), blsPk, activePred));
        BOOST_CHECK(IsBLSPubKeyPinnedToOther(ecdsaB.GetPubKey(), blsPk, activePred));
        UnpinBLSPubKeysAtHeight(pActiveIdx->nHeight, activeHash);
        BOOST_CHECK(!IsBLSPubKeyPinnedToOther(ecdsaB.GetPubKey(), blsPk, activePred));
    }

    // 3. H-5: Historical CLTV time-travel in GetAdamMinerPool when testCoins tip is strictly ahead and spent the coin
    {
        while (pPrev->nHeight < 200) {
            appendTestBlock({});
        }
        CKey clKey;
        clKey.MakeNewKey(true);
        CMutableTransaction mtxCl;
        mtxCl.vin.push_back(CTxIn(COutPoint(uint256S("9900000000000000000000000000000000000000000000000000000000000000"), 1)));
        const int hReg = pPrev->nHeight + 1;
        mtxCl.vout.push_back(CTxOut(MINER_REGISTRATION_LOCK_AMOUNT, BuildTestCoinLockScript(clKey, hReg + 2900)));
        CTransaction txCl(mtxCl);
        COutPoint outCl(txCl.GetHash(), 0);
        testCoins.AddCoin(outCl, Coin(txCl.vout[0], hReg, false, false), true);
        vAddedCoins.push_back(outCl);
        appendTestBlock({txCl});
        const int hPast = pPrev->nHeight;

        appendTestBlock({});
        testCoins.SpendCoin(outCl); // Spend after hPast while tip advances ahead of hPast

        std::set<CPubKey> pastClKeys;
        GetAdamMinerPool(hPast, &testCoins, nullptr, &pastClKeys);
        BOOST_CHECK(pastClKeys.count(clKey.GetPubKey()) == 1U);
    }

    // 4. C-5a & M-5: VRF key maturity (ADAM_VRF_KEY_MATURITY = 100) + Open-Entry activation check
    {
        for (const COutPoint& outp : vAddedCoins) {
            if (testCoins.HaveCoin(outp)) testCoins.SpendCoin(outp);
        }
        vAddedCoins.clear();
        for (const uint256& h : vHashes) {
            mapBlockIndex.erase(h);
        }
        vHashes.clear();
        for (CBlockIndex* pIdx : vIndices) {
            delete pIdx;
        }
        vIndices.clear();
        chainActive.SetTip(pOrigTip);
        if (tempGenesis) {
            mapBlockIndex.erase(tempGenesisHash);
            tempGenesis.reset();
        }
        BumpAdamStateGen();

        ScopedChainParams mainVrfParams(CBaseChainParams::MAIN);
        CCoinsView dummyViewMain;
        CCoinsViewCache testCoinsMain(&dummyViewMain);
        std::unique_ptr<CBlockIndex> mainGenesis(new CBlockIndex(Params().GenesisBlock()));
        mainGenesis->nHeight = 0;
        mainGenesis->pprev = nullptr;
        uint256 mainGenHash = Params().GenesisBlock().GetHash();
        auto mainIns = mapBlockIndex.insert(std::make_pair(mainGenHash, mainGenesis.get()));
        mainGenesis->phashBlock = &(mainIns.first->first);
        mainGenesis->BuildSkip();
        chainActive.SetTip(mainGenesis.get());
        pPrev = mainGenesis.get();
        InitializeAdamMinerRegCache(true);

        auto appendMainBlock = [&](const std::vector<CTransaction>& extraTxs) -> CBlockIndex* {
            const int h = pPrev->nHeight + 1;
            CBlock blk;
            blk.nVersion = 12;
            blk.hashPrevBlock = pPrev->GetBlockHash();
            blk.nTime = pPrev->nTime + 30;
            blk.nNonce = (uint32_t)h;
            CMutableTransaction cb;
            cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
            cb.vout.push_back(CTxOut(0, CScript()));
            blk.vtx.push_back(cb);
            for (const auto& tx : extraTxs) blk.vtx.push_back(tx);
            blk.hashMerkleRoot = BlockMerkleRoot(blk);
            uint256 bh = blk.GetHash();
            vHashes.push_back(bh);
            CBlockIndex* pIdx = new CBlockIndex(blk);
            pIdx->nHeight = h;
            pIdx->pprev = pPrev;
            auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx));
            pIdx->phashBlock = &(ins.first->first);
            pIdx->BuildSkip();
            CDiskBlockPos pos;
            WriteBlockToDisk(blk, pos);
            pIdx->nFile = pos.nFile;
            pIdx->nDataPos = pos.nPos;
            pIdx->nStatus |= BLOCK_HAVE_DATA;
            vIndices.push_back(pIdx);
            chainActive.SetTip(pIdx);
            testCoinsMain.SetBestBlock(bh);
            RegisterBlockAdamActivity(blk, h, &testCoinsMain);
            pPrev = pIdx;
            return pIdx;
        };

        std::vector<CKey> matKeys(5);
        for (int i = 0; i < 5; ++i) {
            matKeys[i].MakeNewKey(true);
        }
        CKey newKey1, newKey2;
        newKey1.MakeNewKey(true);
        newKey2.MakeNewKey(true);

        // Register each of the 5 Coin-Lock miners in its own block (ADAM_MAX_COIN_LOCK_TX_PER_BLOCK = 1)
        for (int i = 0; i < 5; ++i) {
            const int hMat = pPrev->nHeight + 1;
            CMutableTransaction mtxMat;
            mtxMat.vin.push_back(CTxIn(COutPoint(uint256S("9911000000000000000000000000000000000000000000000000000000000000"), (uint32_t)(i + 1))));
            mtxMat.vout.push_back(CTxOut(MINER_REGISTRATION_LOCK_AMOUNT, BuildTestCoinLockScript(matKeys[i], hMat + 2900)));
            CTransaction txMat(mtxMat);
            COutPoint outMat(txMat.GetHash(), 0);
            testCoinsMain.AddCoin(outMat, Coin(txMat.vout[0], hMat, false, false), true);
            vAddedCoins.push_back(outMat);
            appendMainBlock({txMat});
        }

        // Advance to 202 on Mainnet (UPGRADE_MODELD=200, nRegPeriod=2880, matKeys age >= 100)
        while (pPrev->nHeight < 202) {
            appendMainBlock({});
        }
        for (int idx = 0; idx < 2; ++idx) {
            CKey& nk = (idx == 0) ? newKey1 : newKey2;
            const int hNew = pPrev->nHeight + 1;
            CMutableTransaction mtxNew;
            mtxNew.vin.push_back(CTxIn(COutPoint(uint256S("9922000000000000000000000000000000000000000000000000000000000000"), (uint32_t)idx)));
            mtxNew.vout.push_back(CTxOut(MINER_REGISTRATION_LOCK_AMOUNT, BuildTestCoinLockScript(nk, hNew + 2900)));
            CTransaction txNew(mtxNew);
            COutPoint outNew(txNew.GetHash(), 0);
            testCoinsMain.AddCoin(outNew, Coin(txNew.vout[0], hNew, false, false), true);
            vAddedCoins.push_back(outNew);
            appendMainBlock({txNew});
        }
        const int evalH = pPrev->nHeight + 1;
        std::set<CPubKey> maturedSet;
        GetAdamMinerPool(pPrev->nHeight, &testCoinsMain, nullptr, nullptr, nullptr, nullptr, nullptr, &maturedSet);
        BOOST_CHECK_EQUAL(maturedSet.size(), 5U);
        for (int i = 0; i < 5; ++i) {
            BOOST_CHECK(maturedSet.count(matKeys[i].GetPubKey()) == 1U);
        }
        BOOST_CHECK(maturedSet.count(newKey1.GetPubKey()) == 0U);
        BOOST_CHECK(maturedSet.count(newKey2.GetPubKey()) == 0U);

        for (int round = 0; round < 30; ++round) {
            CHashWriter ssSeed(SER_GETHASH, 0);
            ssSeed << uint256S("1212121212121212121212121212121212121212121212121212121212121212") << round;
            std::vector<CPubKey> vElected;
            CPubKey coord;
            BOOST_REQUIRE(SelectAdamNodes(ssSeed.GetHash(), Params().GetConsensus(), vElected, coord, evalH, &testCoinsMain));
            BOOST_CHECK(maturedSet.count(coord) == 1U);
            BOOST_CHECK(coord != newKey1.GetPubKey());
            BOOST_CHECK(coord != newKey2.GetPubKey());
        }

        const Consensus::Params& mainParams = Params(CBaseChainParams::MAIN).GetConsensus();
        BOOST_CHECK_EQUAL(mainParams.nAdamThresholdModelD, 5);

        for (const COutPoint& outp : vAddedCoins) {
            if (testCoinsMain.HaveCoin(outp)) testCoinsMain.SpendCoin(outp);
        }
        vAddedCoins.clear();
        for (const uint256& h : vHashes) {
            mapBlockIndex.erase(h);
        }
        vHashes.clear();
        for (CBlockIndex* pIdx : vIndices) {
            delete pIdx;
        }
        vIndices.clear();
        chainActive.SetTip(nullptr);
        if (mainIns.second) {
            mapBlockIndex.erase(mainGenHash);
        }
        BumpAdamStateGen();
        InitializeAdamMinerRegCache(true);
    }

    for (const COutPoint& outp : vAddedCoins) {
        if (testCoins.HaveCoin(outp)) testCoins.SpendCoin(outp);
    }
    for (const uint256& h : vHashes) {
        mapBlockIndex.erase(h);
    }
    for (CBlockIndex* pIdx : vIndices) {
        delete pIdx;
    }
    chainActive.SetTip(pOrigTip);
    if (tempGenesis) {
        mapBlockIndex.erase(tempGenesisHash);
    }
    BumpAdamStateGen();
    InitializeAdamMinerRegCache(true);
}

BOOST_AUTO_TEST_CASE(remote_coordinator_proposal_guard_release_and_lease_ttl)
{
    ScopedChainParams mainParams(CBaseChainParams::MAIN);
    CKey kCoord;
    kCoord.MakeNewKey(true);
    const CPubKey coordPk = kCoord.GetPubKey();
    const uint256 parentHash = uint256S("0101010101010101010101010101010101010101010101010101010101010101");
    const uint256 req1 = uint256S("1111111111111111111111111111111111111111111111111111111111111111");
    const uint256 req2 = uint256S("2222222222222222222222222222222222222222222222222222222222222222");
    const uint256 req3 = uint256S("3333333333333333333333333333333333333333333333333333333333333333");

    // 1. Failing path (destructor runs without MarkProduced) must immediately release in-flight slot
    {
        RemoteCoordinatorProposalGuard failGuard;
        BOOST_REQUIRE(failGuard.Acquire(parentHash, coordPk, req1));
        BOOST_CHECK(!AcquireCoordinatorProposalSlot(parentHash, coordPk, req2, false));
    }
    BOOST_CHECK(AcquireCoordinatorProposalSlot(parentHash, coordPk, req2, false));

    // 2. Producing path commits 30s produced lease: competing request blocked, same reqId idempotent,
    //    and competing request allowed once 30s lease TTL elapses.
    {
        RemoteCoordinatorProposalGuard prodGuard;
        BOOST_REQUIRE(prodGuard.Acquire(parentHash, coordPk, req2));
        prodGuard.MarkProduced();
    }
    BOOST_CHECK(AcquireCoordinatorProposalSlot(parentHash, coordPk, req2, false));
    BOOST_CHECK(!AcquireCoordinatorProposalSlot(parentHash, coordPk, req3, false));

    AgeCoordinatorProposalSlotsForTest(31);
    BOOST_CHECK(AcquireCoordinatorProposalSlot(parentHash, coordPk, req3, false));
}

BOOST_AUTO_TEST_CASE(proposeblock_r35_1_omission_veto_5s_test)
{
    const CBaseChainParams::Network prevNet = Params().NetworkID();
    CBlockIndex* const pOrigTip = chainActive.Tip();
    BOOST_REQUIRE(pOrigTip != nullptr);
    const uint256 origBestCoins = pcoinsTip->GetBestBlock();
    const bool hadBlsArg = mapArgs.count("-masternodeblsprivkey") > 0;
    const std::string prevBlsArg = hadBlsArg ? mapArgs["-masternodeblsprivkey"] : "";
    const bool origPingInit = g_fAdamStateInitialized;
    std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
    std::unique_ptr<rewardledger::CRewardLedgerManager> origRewardMgr = std::move(rewardLedgerManager);

    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIndices;
    std::vector<COutPoint> vCoins;
    std::vector<uint256> vPropBlocks;
    uint256 testPrevHash;
    struct R35Cleanup {
        CBaseChainParams::Network net;
        CBlockIndex* tip;
        uint256 bestCoins;
        bool hadArg;
        std::string prevArg;
        bool pingInit;
        std::unique_ptr<dip3::CDeterministicMNManager>& origM;
        std::unique_ptr<rewardledger::CRewardLedgerManager>& origRM;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& idxs;
        std::vector<COutPoint>& coins;
        std::vector<uint256>& propBlocks;
        uint256& prevHashRef;
        ~R35Cleanup() {
            if (hadArg) {
                mapArgs["-masternodeblsprivkey"] = prevArg;
            } else {
                mapArgs.erase("-masternodeblsprivkey");
            }
            {
                LOCK(cs_adam_solutions);
                if (!prevHashRef.IsNull()) {
                    mapAdamSolutionsCache.erase(prevHashRef);
                    mapAdamSolutionFirstSeen.erase(prevHashRef);
                }
            }
            {
                LOCK(cs_quorum_sigs);
                for (const uint256& bh : propBlocks) {
                    mapQuorumBlockSigs.erase(bh);
                    mapQuorumSigFirstSeen.erase(bh);
                }
                if (!prevHashRef.IsNull()) {
                    mapQuorumBlockSigs.erase(prevHashRef);
                    mapQuorumSigFirstSeen.erase(prevHashRef);
                }
            }
            for (const COutPoint& o : coins) {
                if (pcoinsTip->HaveCoin(o)) pcoinsTip->SpendCoin(o);
            }
            pcoinsTip->SetBestBlock(bestCoins);
            chainActive.SetTip(tip);
            {
                LOCK(cs_adam_seeds);
                LOCK(cs_recent_vrf_proofs);
                for (const uint256& h : hashes) {
                    mapAdamSeeds.erase(h);
                    mapRecentVRFProofs.erase(h);
                }
            }
            for (size_t i = 0; i < idxs.size(); ++i) {
                mapBlockIndex.erase(hashes[i]);
                delete idxs[i];
            }
            llmq::ClearQuorumCache();
            BumpAdamStateGen();
            g_fAdamStateInitialized = pingInit;
            deterministicMNManager = std::move(origM);
            rewardLedgerManager = std::move(origRM);
            InitializeAdamMinerRegCache(true);
            SelectParams(net);
        }
    } cleanup{prevNet, pOrigTip, origBestCoins, hadBlsArg, prevBlsArg, origPingInit, origMgr, origRewardMgr, vHashes, vIndices, vCoins, vPropBlocks, testPrevHash};

    SelectParams(CBaseChainParams::REGTEST);
    g_fAdamStateInitialized = true;
    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));
    rewardLedgerManager.reset(new rewardledger::CRewardLedgerManager(1 << 20, true, true));

    CBlockIndex* pPrev = pOrigTip;
    const int64_t baseTime = GetTime() - 2500;
    auto pushRegBlock = [&](const std::vector<CTransaction>& txs) -> CBlockIndex* {
        const int h = pPrev->nHeight + 1;
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pPrev->GetBlockHash();
        blk.nTime = static_cast<unsigned int>(baseTime + h * 2);
        blk.nBits = 0x207fffff;
        blk.nNonce = static_cast<uint32_t>(h);
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cb.vout.push_back(CTxOut(0, CScript()));
        blk.vtx.push_back(cb);
        for (const auto& t : txs) blk.vtx.push_back(t);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        vHashes.push_back(blk.GetHash());
        {
            LOCK(cs_recent_vrf_proofs);
            mapRecentVRFProofs[vHashes.back()] = blk.vAdamVRFProof;
        }
        CBlockIndex* pIdx = new CBlockIndex(blk);
        pIdx->nHeight = h;
        pIdx->pprev = pPrev;
        auto ins = mapBlockIndex.emplace(vHashes.back(), pIdx);
        pIdx->phashBlock = &(ins.first->first);
        pIdx->BuildSkip();
        vIndices.push_back(pIdx);
        chainActive.SetTip(pIdx);
        CValidationState st;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, pIdx, st, *pcoinsTip, false));
        if (rewardLedgerManager && rewardledger::IsRewardLedgerActive(h)) {
            rewardledger::CRewardLedgerDiff rDiff;
            const uint256 prevLedgerHash = rewardledger::IsRewardLedgerActive(h - 1) ? pPrev->GetBlockHash() : uint256();
            BOOST_REQUIRE(rewardLedgerManager->PrepareBlock(vHashes.back(), prevLedgerHash, h, {}, rewardledger::CRewardFlushSelection(), rDiff));
            BOOST_REQUIRE(rewardLedgerManager->CommitBlock(rDiff, false));
        }
        pPrev = pIdx;
        return pIdx;
    };

    while (pPrev->nHeight < 797) {
        pushRegBlock({});
    }

    std::map<CPubKey, CBLSSecretKey> mapOpSks;
    std::map<CPubKey, CKey> mapMinerEcKeys;
    std::map<CPubKey, CBLSSecretKey> mapMinerBlsKeys;
    std::vector<CTransaction> regTxs;
    for (int i = 0; i < 10; ++i) {
        CKey owner = GetAdamDeterministicKey(i);
        const CPubKey pk = owner.GetPubKey();
        const CScript spk = GetScriptForDestination(pk.GetID());
        COutPoint colOut(uint256S("d100000000000000000000000000000000000000000000000000000000000000"), static_cast<uint32_t>(i));
        COutPoint feeOut(uint256S("d200000000000000000000000000000000000000000000000000000000000000"), static_cast<uint32_t>(i));
        pcoinsTip->AddCoin(colOut, Coin(CTxOut(4200 * COIN, spk), 10, false, false), true);
        pcoinsTip->AddCoin(feeOut, Coin(CTxOut(1 * COIN, spk), 10, false, false), true);
        vCoins.push_back(colOut);
        vCoins.push_back(feeOut);

        CBLSSecretKey opSk;
        opSk.MakeNewKey();
        mapOpSks[pk] = opSk;

        CMutableTransaction mtx;
        mtx.vin.push_back(CTxIn(feeOut));
        dip3::CProRegTx ptx;
        ptx.nVersion = 2;
        ptx.collateralOutpoint = colOut;
        ptx.addr = LookupNumeric("198.51.100.70", 27900 + i);
        ptx.pubKeyOwner = pk;
        ptx.blsPubKeyOperator = CBLSPubKey(opSk);
        BOOST_REQUIRE(ptx.blsPoP.SignPoP(opSk));
        ptx.keyIDVoting = pk.GetID();
        ptx.nOperatorReward = 0;
        ptx.scriptPayout = spk;
        ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtx));
        BOOST_REQUIRE(owner.Sign(ptx.GetSignHash(), ptx.vchSig));
        mtx.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx)));
        regTxs.push_back(CTransaction(mtx));
    }
    for (int i = 10; i < 20; ++i) {
        CKey minerKey = GetAdamDeterministicKey(i);
        const CPubKey pk = minerKey.GetPubKey();
        mapMinerEcKeys[pk] = minerKey;
        mapMinerBlsKeys[pk] = DeriveBLSFromCKey(minerKey);
    }
    pushRegBlock(regTxs); // height 798 (<= snapHeight 798 for epoch 800)
    while (pPrev->nHeight < 805) {
        pushRegBlock({});
    }
    pcoinsTip->SetBestBlock(pPrev->GetBlockHash());
    InitializeAdamMinerRegCache(true);

    testPrevHash = pPrev->GetBlockHash();
    const int nH = pPrev->nHeight + 1; // 806
    const uint256 adamSeed = GetAdamSeed(pPrev);
    BOOST_REQUIRE(!adamSeed.IsNull());

    llmq::CQuorum quorum = llmq::GetActiveQuorum(nH, pPrev, pcoinsTip);
    BOOST_REQUIRE_GE(quorum.members.size(), 2U);
    const CBLSSecretKey& localQuorumOpSk = mapOpSks.at(quorum.members[0].pubKeyMasternode);
    mapArgs["-masternodeblsprivkey"] = HexStr(localQuorumOpSk.begin(), localQuorumOpSk.end());

    // Populate valid lag-1 LLMQ shares for testPrevHash (height 805) so FillBlockPayee attaches a valid KTLQ receipt at height 806.
    const llmq::CQuorum quorumPrev = llmq::GetActiveQuorum(pPrev->nHeight, pPrev->pprev, nullptr);
    const size_t nPrevThreshold = llmq::GetQuorumThreshold(quorumPrev.members.size());
    BOOST_REQUIRE_GT(quorumPrev.members.size(), nPrevThreshold);
    {
        LOCK(cs_quorum_sigs);
        for (size_t i = 0; i < nPrevThreshold; ++i) {
            std::vector<unsigned char> vchPrevSig;
            BOOST_REQUIRE(SignBLSOperatorOnly(testPrevHash, mapOpSks.at(quorumPrev.members[i].pubKeyMasternode), vchPrevSig, GetBLSDomainTag(BLSDomain::LLMQ_BLOCK)));
            mapQuorumBlockSigs[testPrevHash][quorumPrev.members[i].collateralOutpoint] = vchPrevSig;
            mapQuorumSigFirstSeen[testPrevHash][quorumPrev.members[i].collateralOutpoint] = GetTime() - 10;
        }
    }

    std::vector<CPubKey> vExpectedMiners;
    std::vector<CPubKey> vStandbyMiners;
    CPubKey expectedCoordinator;
    BOOST_REQUIRE(SelectAdamNodes(adamSeed, Params().GetConsensus(), vExpectedMiners, expectedCoordinator, nH, pcoinsTip, &vStandbyMiners));
    BOOST_REQUIRE_GE(vExpectedMiners.size(), 2U);
    const CBLSSecretKey& coordOpSk = mapOpSks.at(expectedCoordinator);

    auto buildValidSol = [&](const uint256& solPrevHash, const uint256& solSeed, int solHeight, int idx, const CPubKey& minerPk) -> std::vector<unsigned char> {
        arith_uint256 bnTarget;
        bnTarget.SetCompact(0x207fffff);
        unsigned char inputBuf[104];
        const unsigned int keyLen = minerPk.size();
        std::memcpy(inputBuf, solSeed.begin(), 32);
        inputBuf[32] = static_cast<unsigned char>(keyLen);
        std::memcpy(inputBuf + 33, minerPk.begin(), keyLen);
        const size_t inputLen = 37 + keyLen;

        int algo1 = -1, algo2 = -1, algo3 = -1;
        GetAdam3PermutationAlgos(solPrevHash, minerPk, algo1, algo2, algo3);
        const int i_factor = idx + 1;

        for (uint32_t solNonce = 0; solNonce < 256; ++solNonce) {
            WriteLE32(inputBuf + 33 + keyLen, solNonce);
            uint256 hash3 = CalculateAdamPuzzleHash(algo3, inputBuf, inputBuf + inputLen);
            uint256 m1 = ArithToUint256(UintToArith256(hash3) * i_factor);
            uint256 hash2 = CalculateAdamPuzzleHash(algo2, m1.begin(), m1.begin() + 32);
            uint256 m2 = ArithToUint256(UintToArith256(hash2) * i_factor);
            uint256 puzzleHash = CalculateAdamPuzzleHash(algo1, m2.begin(), m2.begin() + 32);
            if (UintToArith256(puzzleHash) <= bnTarget) {
                std::vector<unsigned char> vchSig;
                if (mapOpSks.count(minerPk)) {
                    BOOST_REQUIRE(SignBLSOperatorOnly(puzzleHash, mapOpSks.at(minerPk), vchSig, GetBLSDomainTag(BLSDomain::ADAM_SOL)));
                } else {
                    BOOST_REQUIRE(SignBLSWithECDSAFallback(puzzleHash, mapMinerEcKeys.at(minerPk), mapMinerBlsKeys.at(minerPk), vchSig, GetBLSDomainTag(BLSDomain::ADAM_SOL)));
                }
                CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
                ss << solNonce << vchSig;
                std::vector<unsigned char> sol(ss.begin(), ss.end());
                BOOST_REQUIRE(VerifyAdamSolution(solPrevHash, solSeed, minerPk, sol, 0x207fffff, 12, solHeight, idx, pcoinsTip));
                return sol;
            }
        }
        BOOST_FAIL("Failed to find valid test ADAM puzzle solution within 256 nonces");
        return {};
    };

    const std::vector<unsigned char> omittedPrimarySol = buildValidSol(testPrevHash, adamSeed, nH, 0, vExpectedMiners[0]);
    std::vector<std::vector<unsigned char>> blockSols(vExpectedMiners.size());
    std::vector<CPubKey> solvedMiners;
    for (size_t i = 1; i < vExpectedMiners.size(); ++i) {
        blockSols[i] = buildValidSol(testPrevHash, adamSeed, nH, static_cast<int>(i), vExpectedMiners[i]);
        solvedMiners.push_back(vExpectedMiners[i]);
    }

    auto makeOmittedProposal = [&](uint32_t nNonce) -> CBlock {
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = testPrevHash;
        blk.nTime = pPrev->GetBlockTime() + 15;
        blk.nBits = GetNextWorkRequired(pPrev, &blk);
        blk.nNonce = nNonce;
        blk.vAdamMiners = vExpectedMiners;
        blk.vAdamSolutions = blockSols; // Slot 0 omitted!

        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << nH << OP_0));
        cb.vout.push_back(CTxOut(0, GetScriptForDestination(expectedCoordinator.GetID())));
        FillBlockPayee(cb, pPrev, false, &solvedMiners, &expectedCoordinator);
        blk.vtx.push_back(CTransaction(cb));
        blk.hashMerkleRoot = BlockMerkleRoot(blk);

        BOOST_REQUIRE(SignBLSOperatorOnly(adamSeed, coordOpSk, blk.vAdamVRFProof, GetBLSDomainTag(BLSDomain::ADAM_VRF)));
        BOOST_REQUIRE(SignBLSOperatorOnly(blk.GetHash(), coordOpSk, blk.vAdamCoordinatorSig, GetBLSDomainTag(BLSDomain::ADAM_COORD)));
        vPropBlocks.push_back(blk.GetHash());
        return blk;
    };

    auto pushMsgToNode = [&](CNode& node, const std::string& cmd, const std::string& payload) {
        CMessageHeader hdr(Params().MessageStart(), cmd.c_str(), static_cast<unsigned int>(payload.size()));
        uint256 h = Hash(payload.begin(), payload.end());
        std::memcpy(hdr.pchChecksum, h.begin(), CMessageHeader::CHECKSUM_SIZE);
        CDataStream wire(SER_NETWORK, PROTOCOL_VERSION);
        wire << hdr;
        wire.write(payload.data(), payload.size());
        const std::string wireStr = wire.str();
        bool complete = false;
        BOOST_REQUIRE(node.ReceiveMsgBytes(wireStr.data(), static_cast<unsigned int>(wireStr.size()), complete));
        BOOST_REQUIRE(complete);
        node.QueueCompleteRecvMessages(connman->GetReceiveFloodSize());
        std::atomic<bool> interruptDummy(false);
        while (GetNodeSignals().ProcessMessages(&node, *connman, interruptDummy)) {}
    };

    CService dummySvc;
    Lookup("198.51.100.77:27999", dummySvc, 27999, false);
    CAddress peerAddr(dummySvc, NODE_NETWORK);
    CNode dummyNode(9101, NODE_NETWORK, 0, INVALID_SOCKET, peerAddr, 0, 0, "", true);
    dummyNode.fV2AutoDetect = false;
    dummyNode.fV2Transport = false;
    dummyNode.fWhitelisted = true;
    dummyNode.SetSendVersion(PROTOCOL_VERSION);
    GetNodeSignals().InitializeNode(&dummyNode, *connman);
    dummyNode.nVersion = PROTOCOL_VERSION;
    dummyNode.SetRecvVersion(PROTOCOL_VERSION);
    dummyNode.fSuccessfullyConnected = true;

    // Case A: Local valid primary solution seen >= 5s ago -> PROPOSEBLOCK accepted & seen, but local quorum signing VETOED
    {
        LOCK(cs_adam_solutions);
        mapAdamSolutionsCache[testPrevHash][vExpectedMiners[0]] = omittedPrimarySol;
        mapAdamSolutionFirstSeen[testPrevHash][vExpectedMiners[0]] = GetTime() - 6;
    }

    const CBlock blkVetoed = makeOmittedProposal(1001);
    const uint256 hashVetoed = blkVetoed.GetHash();
    {
        CBlockProposeMsg propMsg;
        propMsg.block = blkVetoed;
        CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
        ss << propMsg;
        pushMsgToNode(dummyNode, NetMsgType::PROPOSEBLOCK, ss.str());
    }
    CNodeStateStats stats;
    BOOST_REQUIRE(GetNodeStateStats(dummyNode.GetId(), stats));
    BOOST_CHECK_EQUAL(stats.nMisbehavior, 0);
    {
        LOCK(cs_quorum_sigs);
        BOOST_CHECK_EQUAL(mapQuorumBlockSigs.count(hashVetoed), 0U);
    }

    // Confirm blkVetoed entered setSeenProposedBlocks by submitting another quorum member's valid share for it
    {
        CQuorumSigShareMsg shareMsg;
        shareMsg.blockHash = hashVetoed;
        shareMsg.collateralOutpoint = quorum.members[1].collateralOutpoint;
        const CBLSSecretKey& member1OpSk = mapOpSks.at(quorum.members[1].pubKeyMasternode);
        BOOST_REQUIRE(SignBLSOperatorOnly(hashVetoed, member1OpSk, shareMsg.vchSig, GetBLSDomainTag(BLSDomain::LLMQ_BLOCK)));
        CDataStream ssShare(SER_NETWORK, PROTOCOL_VERSION);
        ssShare << shareMsg;
        pushMsgToNode(dummyNode, NetMsgType::QUORUMSIGSHARE, ssShare.str());

        LOCK(cs_quorum_sigs);
        BOOST_REQUIRE(mapQuorumBlockSigs.count(hashVetoed) > 0U);
        BOOST_CHECK_EQUAL(mapQuorumBlockSigs[hashVetoed].count(quorum.members[0].collateralOutpoint), 0U);
        BOOST_CHECK_EQUAL(mapQuorumBlockSigs[hashVetoed].count(quorum.members[1].collateralOutpoint), 1U);
    }

    // Case B: Local valid primary solution seen < 5s ago -> grace window allows quorum signing
    {
        LOCK(cs_adam_solutions);
        mapAdamSolutionFirstSeen[testPrevHash][vExpectedMiners[0]] = GetTime() - 1;
    }
    const CBlock blkAllowed = makeOmittedProposal(1002);
    const uint256 hashAllowed = blkAllowed.GetHash();
    {
        CBlockProposeMsg propMsg;
        propMsg.block = blkAllowed;
        CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
        ss << propMsg;
        pushMsgToNode(dummyNode, NetMsgType::PROPOSEBLOCK, ss.str());
    }
    {
        LOCK(cs_quorum_sigs);
        BOOST_REQUIRE(mapQuorumBlockSigs.count(hashAllowed) > 0U);
        BOOST_CHECK_EQUAL(mapQuorumBlockSigs[hashAllowed].count(quorum.members[0].collateralOutpoint), 1U);
    }

    // Helper for building a full-ADAM proposal (no missing primary ADAM solutions) with an explicit KTLQ receipt
    auto makeFullAdamPartialKtlqProposal = [&](CBlockIndex* pParent, int nHeight, const uint256& seed,
                                               const std::vector<CPubKey>& vMiners,
                                               const std::vector<std::vector<unsigned char>>& fullSols,
                                               const llmq::CQuorumSignature& ktlqSig,
                                               uint32_t nNonce, int64_t nTimeOffset, const CPubKey& coordPk) -> CBlock {
        std::vector<CPubKey> solved = vMiners;
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pParent->GetBlockHash();
        blk.nTime = pParent->GetBlockTime() + nTimeOffset;
        blk.nBits = GetNextWorkRequired(pParent, &blk);
        blk.nNonce = nNonce;
        blk.vAdamMiners = vMiners;
        blk.vAdamSolutions = fullSols;

        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << nHeight << OP_0));
        cb.vout.push_back(CTxOut(0, GetScriptForDestination(coordPk.GetID())));
        FillBlockPayee(cb, pParent, false, &solved, &coordPk, &ktlqSig);
        blk.vtx.push_back(CTransaction(cb));
        blk.hashMerkleRoot = BlockMerkleRoot(blk);

        const CBLSSecretKey& sk = mapOpSks.at(coordPk);
        BOOST_REQUIRE(SignBLSOperatorOnly(seed, sk, blk.vAdamVRFProof, GetBLSDomainTag(BLSDomain::ADAM_VRF)));
        BOOST_REQUIRE(SignBLSOperatorOnly(blk.GetHash(), sk, blk.vAdamCoordinatorSig, GetBLSDomainTag(BLSDomain::ADAM_COORD)));
        vPropBlocks.push_back(blk.GetHash());
        return blk;
    };

    // Case C1..C3: Fresh parent height 806 (prevHashC1) so Case B's slot-0 lock on testPrevHash does not conflict
    CBlockIndex* pPrevC1 = pushRegBlock({});
    const uint256 prevHashC1 = pPrevC1->GetBlockHash();
    pcoinsTip->SetBestBlock(prevHashC1);
    vPropBlocks.push_back(prevHashC1);
    const int nHC1 = pPrevC1->nHeight + 1;
    const uint256 adamSeedC1 = GetAdamSeed(pPrevC1);
    const llmq::CQuorum quorumC1 = llmq::GetActiveQuorum(nHC1, pPrevC1, pcoinsTip);
    const llmq::CQuorum quorumPrevC1 = llmq::GetActiveQuorum(pPrevC1->nHeight, pPrevC1->pprev, nullptr);
    const size_t nPrevThresholdC1 = llmq::GetQuorumThreshold(quorumPrevC1.members.size());
    BOOST_REQUIRE_GT(quorumPrevC1.members.size(), nPrevThresholdC1);
    mapArgs["-masternodeblsprivkey"] = HexStr(mapOpSks.at(quorumC1.members[0].pubKeyMasternode).begin(),
                                              mapOpSks.at(quorumC1.members[0].pubKeyMasternode).end());

    std::vector<std::pair<COutPoint, std::vector<unsigned char>>> vPartialPrevC1;
    {
        LOCK(cs_quorum_sigs);
        for (size_t i = 0; i < nPrevThresholdC1; ++i) {
            std::vector<unsigned char> vchSig;
            BOOST_REQUIRE(SignBLSOperatorOnly(prevHashC1, mapOpSks.at(quorumPrevC1.members[i].pubKeyMasternode), vchSig, GetBLSDomainTag(BLSDomain::LLMQ_BLOCK)));
            mapQuorumBlockSigs[prevHashC1][quorumPrevC1.members[i].collateralOutpoint] = vchSig;
            mapQuorumSigFirstSeen[prevHashC1][quorumPrevC1.members[i].collateralOutpoint] = GetTime() - 10;
            vPartialPrevC1.emplace_back(quorumPrevC1.members[i].collateralOutpoint, vchSig);
        }
    }
    llmq::CQuorumSignature partialKtlqC1;
    BOOST_REQUIRE(llmq::BuildCompactQuorumSignature(prevHashC1, quorumPrevC1, vPartialPrevC1, partialKtlqC1, pPrevC1->pprev, BLSDomain::LLMQ_BLOCK, pPrevC1->nHeight));

    std::vector<CPubKey> vExpectedMinersC1, vStandbyMinersC1;
    CPubKey expectedCoordinatorC1;
    BOOST_REQUIRE(SelectAdamNodes(adamSeedC1, Params().GetConsensus(), vExpectedMinersC1, expectedCoordinatorC1, nHC1, pcoinsTip, &vStandbyMinersC1));
    std::vector<std::vector<unsigned char>> fullAdamSolsC1(vExpectedMinersC1.size());
    for (size_t i = 0; i < vExpectedMinersC1.size(); ++i) {
        fullAdamSolsC1[i] = buildValidSol(prevHashC1, adamSeedC1, nHC1, static_cast<int>(i), vExpectedMinersC1[i]);
    }

    // C1: Submit a late valid share from member[nPrevThresholdC1] for connected tip prevHashC1 -> accepted cleanly (0 DoS, no finalize)
    const llmq::CQuorumMember& latePrevMember = quorumPrevC1.members[nPrevThresholdC1];
    {
        CQuorumSigShareMsg lateShareMsg;
        lateShareMsg.blockHash = prevHashC1;
        lateShareMsg.collateralOutpoint = latePrevMember.collateralOutpoint;
        BOOST_REQUIRE(SignBLSOperatorOnly(prevHashC1, mapOpSks.at(latePrevMember.pubKeyMasternode), lateShareMsg.vchSig, GetBLSDomainTag(BLSDomain::LLMQ_BLOCK)));
        CDataStream ssLate(SER_NETWORK, PROTOCOL_VERSION);
        ssLate << lateShareMsg;
        pushMsgToNode(dummyNode, NetMsgType::QUORUMSIGSHARE, ssLate.str());

        BOOST_REQUIRE(GetNodeStateStats(dummyNode.GetId(), stats));
        BOOST_CHECK_EQUAL(stats.nMisbehavior, 0);
        LOCK(cs_quorum_sigs);
        BOOST_REQUIRE(mapQuorumBlockSigs.count(prevHashC1) > 0U);
        BOOST_CHECK_EQUAL(mapQuorumBlockSigs[prevHashC1].count(latePrevMember.collateralOutpoint), 1U);
        BOOST_CHECK_GT(mapQuorumSigFirstSeen[prevHashC1].count(latePrevMember.collateralOutpoint), 0U);
    }

    // C3 (run before C2 so C2's signature does not lock prevHashC1): Late tip share seen >= 5s ago (< 90s gap) -> VETOED
    {
        LOCK(cs_quorum_sigs);
        mapQuorumSigFirstSeen[prevHashC1][latePrevMember.collateralOutpoint] = GetTime() - 6;
    }
    const CBlock blkKtlqVetoed = makeFullAdamPartialKtlqProposal(pPrevC1, nHC1, adamSeedC1, vExpectedMinersC1, fullAdamSolsC1, partialKtlqC1, 1003, 15, expectedCoordinatorC1);
    {
        CBlockProposeMsg propMsg;
        propMsg.block = blkKtlqVetoed;
        CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
        ss << propMsg;
        pushMsgToNode(dummyNode, NetMsgType::PROPOSEBLOCK, ss.str());
        LOCK(cs_quorum_sigs);
        BOOST_CHECK_EQUAL(mapQuorumBlockSigs.count(blkKtlqVetoed.GetHash()), 0U);
    }

    // C2: Late tip share seen < 5s ago -> proposal omitting latePrevMember is ALLOWED & signed
    {
        LOCK(cs_quorum_sigs);
        mapQuorumSigFirstSeen[prevHashC1][latePrevMember.collateralOutpoint] = GetTime() - 1;
    }
    const CBlock blkKtlqGraceOk = makeFullAdamPartialKtlqProposal(pPrevC1, nHC1, adamSeedC1, vExpectedMinersC1, fullAdamSolsC1, partialKtlqC1, 1004, 15, expectedCoordinatorC1);
    {
        CBlockProposeMsg propMsg;
        propMsg.block = blkKtlqGraceOk;
        CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
        ss << propMsg;
        pushMsgToNode(dummyNode, NetMsgType::PROPOSEBLOCK, ss.str());
        LOCK(cs_quorum_sigs);
        BOOST_REQUIRE(mapQuorumBlockSigs.count(blkKtlqGraceOk.GetHash()) > 0U);
        BOOST_CHECK_EQUAL(mapQuorumBlockSigs[blkKtlqGraceOk.GetHash()].count(quorumC1.members[0].collateralOutpoint), 1U);
    }

    // C4: Fresh parent height 807 (prevHashC4); after >= 90s block gap, stall recovery bypasses KTLQ omission veto even when omitted share is >= 5s old
    CBlockIndex* pPrevC4 = pushRegBlock({});
    const uint256 prevHashC4 = pPrevC4->GetBlockHash();
    pcoinsTip->SetBestBlock(prevHashC4);
    vPropBlocks.push_back(prevHashC4);
    const int nHC4 = pPrevC4->nHeight + 1;
    const uint256 adamSeedC4 = GetAdamSeed(pPrevC4);
    const llmq::CQuorum quorumC4 = llmq::GetActiveQuorum(nHC4, pPrevC4, pcoinsTip);
    const llmq::CQuorum quorumPrevC4 = llmq::GetActiveQuorum(pPrevC4->nHeight, pPrevC4->pprev, nullptr);
    const size_t nPrevThresholdC4 = llmq::GetQuorumThreshold(quorumPrevC4.members.size());
    BOOST_REQUIRE_GT(quorumPrevC4.members.size(), nPrevThresholdC4);
    mapArgs["-masternodeblsprivkey"] = HexStr(mapOpSks.at(quorumC4.members[0].pubKeyMasternode).begin(),
                                              mapOpSks.at(quorumC4.members[0].pubKeyMasternode).end());

    std::vector<std::pair<COutPoint, std::vector<unsigned char>>> vPartialPrevC4;
    {
        LOCK(cs_quorum_sigs);
        for (size_t i = 0; i <= nPrevThresholdC4; ++i) {
            std::vector<unsigned char> vchSig;
            BOOST_REQUIRE(SignBLSOperatorOnly(prevHashC4, mapOpSks.at(quorumPrevC4.members[i].pubKeyMasternode), vchSig, GetBLSDomainTag(BLSDomain::LLMQ_BLOCK)));
            mapQuorumBlockSigs[prevHashC4][quorumPrevC4.members[i].collateralOutpoint] = vchSig;
            mapQuorumSigFirstSeen[prevHashC4][quorumPrevC4.members[i].collateralOutpoint] = (i == nPrevThresholdC4) ? (GetTime() - 6) : (GetTime() - 10);
            if (i < nPrevThresholdC4) {
                vPartialPrevC4.emplace_back(quorumPrevC4.members[i].collateralOutpoint, vchSig);
            }
        }
    }
    llmq::CQuorumSignature partialKtlqC4;
    BOOST_REQUIRE(llmq::BuildCompactQuorumSignature(prevHashC4, quorumPrevC4, vPartialPrevC4, partialKtlqC4, pPrevC4->pprev, BLSDomain::LLMQ_BLOCK, pPrevC4->nHeight));

    std::vector<CPubKey> vExpectedMinersC4, vStandbyMinersC4;
    CPubKey expectedCoordinatorC4;
    BOOST_REQUIRE(SelectAdamNodes(adamSeedC4, Params().GetConsensus(), vExpectedMinersC4, expectedCoordinatorC4, nHC4, pcoinsTip, &vStandbyMinersC4));
    std::vector<std::vector<unsigned char>> fullAdamSolsC4(vExpectedMinersC4.size());
    for (size_t i = 0; i < vExpectedMinersC4.size(); ++i) {
        fullAdamSolsC4[i] = buildValidSol(prevHashC4, adamSeedC4, nHC4, static_cast<int>(i), vExpectedMinersC4[i]);
    }
    {
        const std::map<CPubKey, std::vector<unsigned char>> emptySols;
        const std::vector<CPubKey> vFbCandsC4 = GetAdamFallbackCoordinatorCandidates(
            nHC4, expectedCoordinatorC4, vExpectedMinersC4, pPrevC4, pcoinsTip);
        CPubKey activeFb, prevFb;
        int rotIdx = 0;
        BOOST_REQUIRE(GetAdamFallbackCoordinatorForSlot(adamSeedC4, nHC4, 90, vFbCandsC4, emptySols, activeFb, prevFb, rotIdx, pPrevC4));
        const CBlock blkStallBypass = makeFullAdamPartialKtlqProposal(pPrevC4, nHC4, adamSeedC4, vExpectedMinersC4, fullAdamSolsC4, partialKtlqC4, 1005, 90, activeFb);
        CBlockProposeMsg propMsg;
        propMsg.block = blkStallBypass;
        CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
        ss << propMsg;
        pushMsgToNode(dummyNode, NetMsgType::PROPOSEBLOCK, ss.str());
        LOCK(cs_quorum_sigs);
        BOOST_REQUIRE(mapQuorumBlockSigs.count(blkStallBypass.GetHash()) > 0U);
        BOOST_CHECK_EQUAL(mapQuorumBlockSigs[blkStallBypass.GetHash()].count(quorumC4.members[0].collateralOutpoint), 1U);
    }

    bool fUpdate = false;
    GetNodeSignals().FinalizeNode(dummyNode.GetId(), fUpdate);
}

BOOST_AUTO_TEST_CASE(mainnet_unified_200_boundary_transition_test)
{
    ScopedChainParams mainParams(CBaseChainParams::MAIN);
    const Consensus::Params& consensus = Params().GetConsensus();

    // 1. Verify consolidated 3-enum upgrade schedule, Mainnet #200 boundary, and KTIP-0016 simplified constants
    BOOST_CHECK_EQUAL(static_cast<uint32_t>(Consensus::MAX_NETWORK_UPGRADES), 3U);
    BOOST_CHECK_EQUAL(consensus.vUpgrades[Consensus::BASE_NETWORK].nActivationHeight,
                      (int)Consensus::NetworkUpgrade::ALWAYS_ACTIVE);
    BOOST_CHECK_EQUAL(consensus.vUpgrades[Consensus::UPGRADE_MODELD].nActivationHeight, 200);
    BOOST_CHECK(!IsUtxoHygieneActive(0));
    BOOST_CHECK(IsUtxoHygieneActive(1));
    BOOST_CHECK(!rewardledger::IsRewardLedgerActive(0));
    BOOST_CHECK(rewardledger::IsRewardLedgerActive(1));
    BOOST_CHECK_EQUAL(GetZeroCoinChallengeWindow(0), 10);
    BOOST_CHECK_EQUAL(GetZeroCoinChallengeWindow(1), 20);
    BOOST_CHECK_EQUAL(consensus.nTreasuryPayoutInterval, 240);
    BOOST_CHECK_EQUAL(consensus.nTreasuryGovernanceStartHeight, 200);
    BOOST_CHECK_EQUAL(consensus.nAdamQuorumEnforcementHeight, 200);
    BOOST_CHECK_EQUAL(consensus.nAdamBootstrapLimit, 2500);
    BOOST_CHECK_EQUAL(consensus.nAdamThresholdModelD, 5);
    BOOST_CHECK_EQUAL(CurrentEpoch(1, consensus), (int)Consensus::BASE_NETWORK);
    BOOST_CHECK(NextEpoch(199, consensus) == Optional<int>(Consensus::UPGRADE_MODELD));
    BOOST_CHECK(NextActivationHeight(199, consensus) == Optional<int>(200));
    BOOST_CHECK_EQUAL(CurrentEpoch(200, consensus), (int)Consensus::UPGRADE_MODELD);
    BOOST_CHECK(NextEpoch(200, consensus) == nullopt);
    BOOST_CHECK(NextActivationHeight(200, consensus) == nullopt);
    BOOST_CHECK_EQUAL(CurrentEpoch(201, consensus), (int)Consensus::UPGRADE_MODELD);
    BOOST_CHECK(NextEpoch(201, consensus) == nullopt);
    BOOST_CHECK(NextActivationHeight(201, consensus) == nullopt);

    BOOST_CHECK(!consensus.HasStakeMinAgeOrDepth(199, 5000, 99, 5000 - 3599));
    BOOST_CHECK(consensus.HasStakeMinAgeOrDepth(199, 5000, 99, 5000 - 3600));
    BOOST_CHECK(!consensus.HasStakeMinAgeOrDepth(200, 100000, 1, 0));
    BOOST_CHECK(!consensus.HasStakeMinAgeOrDepth(600, 100000, 1, 0));
    BOOST_CHECK(consensus.HasStakeMinAgeOrDepth(601, 100000, 1, 100000));

    // 2. Isolate global chain / DIP3 / ping / miner-reg state for a consecutive 0..202 Mainnet run with 0 MNs
    CBlockIndex* const pOrigTip = chainActive.Tip();
    BOOST_REQUIRE(pOrigTip != nullptr);
    BOOST_REQUIRE_EQUAL(pOrigTip->nHeight, 0);
    BOOST_REQUIRE(pOrigTip->GetBlockHash() == Params().GenesisBlock().GetHash());

    std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
    std::unique_ptr<rewardledger::CRewardLedgerManager> origRewardMgr = std::move(rewardLedgerManager);
    const bool fOrigPingInit = g_fAdamStateInitialized;
    std::vector<uint256> vCreatedHashes;
    std::vector<CBlockIndex*> vCreatedIndices;

    struct Cleanup {
        CBlockIndex* origTip;
        std::unique_ptr<dip3::CDeterministicMNManager> origM;
        std::unique_ptr<rewardledger::CRewardLedgerManager> origR;
        bool origPingInit;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& indices;
        ~Cleanup() {
            g_fAdamStateInitialized = origPingInit;
            for (const uint256& h : hashes) {
                mapBlockIndex.erase(h);
                LOCK(cs_recent_vrf_proofs);
                mapRecentVRFProofs.erase(h);
            }
            chainActive.SetTip(origTip);
            for (CBlockIndex* p : indices) delete p;
            rewardLedgerManager = std::move(origR);
            deterministicMNManager = std::move(origM);
            InitializeAdamMinerRegCache(true);
            llmq::ClearQuorumCache();
            boost::system::error_code ec;
            fs::remove(GetBlockPosFilename(CDiskBlockPos(99, 0), "blk"), ec);
        }
    } cleanup{pOrigTip, std::move(origMgr), std::move(origRewardMgr), fOrigPingInit, vCreatedHashes, vCreatedIndices};

    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));
    rewardLedgerManager.reset(new rewardledger::CRewardLedgerManager(1 << 20, true, true));
    InitializeAdamMinerRegCache(true);
    llmq::ClearQuorumCache();
    g_fAdamStateInitialized = true;

    std::vector<CKey> vBootKeys(8);
    std::map<CPubKey, CKey> mapBootKeys;
    for (int i = 0; i < 8; ++i) {
        vBootKeys[i] = GetAdamDeterministicKey(i);
        mapBootKeys[vBootKeys[i].GetPubKey()] = vBootKeys[i];
    }
    auto findBootKey = [&](const CPubKey& pk) -> CKey {
        auto it = mapBootKeys.find(pk);
        return (it != mapBootKeys.end()) ? it->second : CKey();
    };

    const int64_t baseTime = ((GetTime() / 15) * 15) - 210 * 30;
    // Within ~105 min of a freshly mined Genesis, baseTime precedes Genesis.nTime;
    // blocks 1..197 are synthetic history (DGW reads height >= 1) and
    // ContextualCheckBlockHeader is only invoked at heights 198..202.
    BOOST_REQUIRE_GT(baseTime, 0);
    BOOST_REQUIRE_LE(baseTime + 202 * 30, GetTime());
    CBlockIndex* pPrev = pOrigTip;
    unsigned int nextDiskPos = 0;

    auto connectSyntheticBlock = [&](const CBlock& blk, int h) -> CBlockIndex* {
        const uint256 blkHash = blk.GetHash();
        vCreatedHashes.push_back(blkHash);
        {
            LOCK(cs_recent_vrf_proofs);
            mapRecentVRFProofs[blkHash] = blk.vAdamVRFProof;
        }
        CBlockIndex* pIdx = new CBlockIndex(blk);
        pIdx->nHeight = h;
        pIdx->pprev = pPrev;
        auto ins = mapBlockIndex.insert(std::make_pair(blkHash, pIdx));
        pIdx->phashBlock = &(ins.first->first);
        pIdx->BuildSkip();
        CDiskBlockPos pos(99, nextDiskPos);
        BOOST_REQUIRE(WriteBlockToDisk(blk, pos));
        nextDiskPos = pos.nPos + ::GetSerializeSize(blk, SER_DISK, CLIENT_VERSION);
        pIdx->nFile = pos.nFile;
        pIdx->nDataPos = pos.nPos;
        pIdx->nStatus |= BLOCK_HAVE_DATA;
        vCreatedIndices.push_back(pIdx);
        chainActive.SetTip(pIdx);
        CValidationState stDip3;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, pIdx, stDip3, *pcoinsTip, false));
        if (rewardledger::IsRewardLedgerActive(h) && rewardLedgerManager) {
            CModelDBlockAccounting acct;
            std::string strLedgerErr;
            BOOST_REQUIRE_MESSAGE(
                ComputeBlockRewardLedgerAccounting(blk, h, pPrev, pcoinsTip, acct, rewardLedgerManager.get(), true, &strLedgerErr),
                strLedgerErr);
            rewardledger::CRewardLedgerDiff diff;
            const uint256 prevLedgerHash = (pPrev && pPrev->phashBlock && rewardledger::IsRewardLedgerActive(h - 1))
                ? pPrev->GetBlockHash()
                : uint256();
            BOOST_REQUIRE_MESSAGE(
                rewardLedgerManager->PrepareBlock(blkHash, prevLedgerHash, h, acct.vCreditedPayments, acct.flushes, diff, &strLedgerErr),
                strLedgerErr);
            BOOST_REQUIRE(rewardLedgerManager->CommitBlock(diff, false, false));
        }
        RegisterBlockAdamActivity(blk, h, pcoinsTip, false);
        pPrev = pIdx;
        return pIdx;
    };

    // 3. Build blocks 1..199 with 8 P2PK bootstrap coinbase miners and 0 Masternodes
    for (int h = 1; h <= 199; ++h) {
        CBlock blk;
        blk.nVersion = 7;
        blk.hashPrevBlock = pPrev->GetBlockHash();
        blk.nTime = static_cast<unsigned int>(baseTime + h * 30);
        blk.nBits = GetNextWorkRequired(pPrev, &blk);
        blk.nNonce = static_cast<uint32_t>(h);

        const CPubKey& minerPk = vBootKeys[(h - 1) % 8].GetPubKey();
        CMutableTransaction cb;
        cb.vin.resize(1);
        cb.vin[0].scriptSig = CScript() << h << OP_0;
        cb.vout.resize(1);
        cb.vout[0].scriptPubKey = CScript() << ToByteVector(minerPk) << OP_CHECKSIG;
        cb.vout[0].nValue = 0;
        FillBlockPayee(cb, pPrev, false);

        blk.vtx.push_back(cb);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);

        if (h == 198 || h == 199) {
            BOOST_CHECK(!IsModelDActive(h));
            BOOST_CHECK(!consensus.NetworkUpgradeActive(h, Consensus::UPGRADE_MODELD));
            CValidationState stPre;
            BOOST_CHECK_MESSAGE(ContextualCheckBlockHeader(blk, stPre, pPrev, true), stPre.GetRejectReason());
            BOOST_CHECK(IsBlockPayeeValid(blk, h, pcoinsTip));
        }

        connectSyntheticBlock(blk, h);
    }

    BOOST_REQUIRE_EQUAL(pPrev->nHeight, 199);
    BOOST_CHECK(deterministicMNManager->GetListAtChainTip().GetValidMNs().empty());
    std::set<CPubKey> bootSet;
    const std::vector<CPubKey> pool199 = GetAdamMinerPool(199, pcoinsTip, nullptr, nullptr, nullptr, nullptr, &bootSet);
    BOOST_REQUIRE_GE(bootSet.size(), 8U);
    BOOST_REQUIRE_GE(pool199.size(), 8U);

    // Multithreaded helper to solve a valid v12 ADAM PoW solution for minerIdx on Mainnet
    auto solveV12AdamPoW = [&](const uint256& hashAdamSeed, const uint256& hashPrevBlock, unsigned int nBits, size_t minerIdx, const CKey& minerKey) -> std::vector<unsigned char> {
        const CPubKey minerPk = minerKey.GetPubKey();
        int algo1 = 0, algo2 = 0, algo3 = 0;
        GetAdam3PermutationAlgos(hashPrevBlock, minerPk, algo1, algo2, algo3);

        arith_uint256 scaledTarget;
        scaledTarget.SetCompact(nBits);
        scaledTarget = scaledTarget << consensus.nAdamDifficultyShiftV2;
        const arith_uint256 powLim = UintToArith256(consensus.powLimit);
        if (scaledTarget > powLim) {
            scaledTarget = powLim;
        }

        std::vector<unsigned char> baseInput(70, 0);
        std::memcpy(baseInput.data(), hashAdamSeed.begin(), 32);
        baseInput[32] = 33;
        std::memcpy(baseInput.data() + 33, minerPk.begin(), 33);

        const unsigned int nWorkers = std::max(1U, std::min(16U, std::thread::hardware_concurrency()));
        std::atomic<bool> found{false};
        std::atomic<uint32_t> bestNonce{0};
        uint256 bestPuzzleHash;
        std::mutex hashMtx;

        auto workerFn = [&](unsigned int offset, unsigned int step) {
            std::vector<unsigned char> buf = baseInput;
            for (uint32_t n = offset; !found.load(std::memory_order_relaxed); n += step) {
                WriteLE32(buf.data() + 66, n);
                uint256 h3 = CalculateAdamPuzzleHash(algo3, buf.data(), buf.data() + 70);
                uint256 m1 = ArithToUint256(UintToArith256(h3) * (minerIdx + 1));
                uint256 h2 = CalculateAdamPuzzleHash(algo2, m1.begin(), m1.begin() + 32);
                uint256 m2 = ArithToUint256(UintToArith256(h2) * (minerIdx + 1));
                uint256 pHash = CalculateAdamPuzzleHash(algo1, m2.begin(), m2.begin() + 32);
                if (UintToArith256(pHash) <= scaledTarget) {
                    if (!found.exchange(true)) {
                        std::lock_guard<std::mutex> lk(hashMtx);
                        bestNonce.store(n, std::memory_order_relaxed);
                        bestPuzzleHash = pHash;
                    }
                    break;
                }
            }
        };

        if (nWorkers == 1) {
            workerFn(0, 1);
        } else {
            std::vector<std::thread> threads;
            threads.reserve(nWorkers);
            for (unsigned int w = 0; w < nWorkers; ++w) {
                threads.emplace_back(workerFn, w, nWorkers);
            }
            for (auto& t : threads) {
                t.join();
            }
        }
        BOOST_REQUIRE(found.load());

        CBLSSecretKey blsSk = DeriveBLSFromCKey(minerKey);
        std::vector<unsigned char> vchSig;
        BOOST_REQUIRE(SignBLSWithECDSAFallback(bestPuzzleHash, minerKey, blsSk, vchSig, GetBLSDomainTag(BLSDomain::ADAM_SOL)));
        CDataStream ssSol(SER_NETWORK, PROTOCOL_VERSION);
        ssSol << bestNonce.load() << vchSig;
        return std::vector<unsigned char>(ssSol.begin(), ssSol.end());
    };

    const CScript treasuryScript = GetScriptForDestination(DecodeDestination(Params().DeveloperFundAddress()));
    const CScript burnScript = BuildProtocolBurnScript();
    std::map<int, std::vector<CPubKey>> mapBlockLlmqSigners;

    // 4. Exercise unified #200 -> #201 -> #202 Mainnet transition with 0 Masternodes
    for (int h = 200; h <= 202; ++h) {
        BOOST_CHECK(IsModelDActive(h));
        BOOST_CHECK(IsAdamActive(h, consensus));
        BOOST_CHECK(consensus.NetworkUpgradeActive(h, Consensus::UPGRADE_MODELD));
        BOOST_CHECK_EQUAL(consensus.GetAdamThreshold(h, 0), 5);

        const uint256 adamSeed = GetAdamSeed(pPrev);
        BOOST_REQUIRE(!adamSeed.IsNull());

        std::vector<CPubKey> vExpectedMiners;
        CPubKey expectedCoordinator;
        BOOST_REQUIRE(SelectAdamNodes(adamSeed, consensus, vExpectedMiners, expectedCoordinator, h, pcoinsTip));
        BOOST_REQUIRE_GE(vExpectedMiners.size(), 5U);
        CKey coordKey = findBootKey(expectedCoordinator);
        BOOST_REQUIRE(coordKey.IsValid());
        CBLSSecretKey coordBls = DeriveBLSFromCKey(coordKey);

        const llmq::CQuorum quorum = llmq::GetActiveQuorum(h, pPrev, pcoinsTip);
        BOOST_REQUIRE_EQUAL(quorum.members.size(), 5U);
        BOOST_CHECK_EQUAL(quorum.nHeight, h); // fRotationActive == true at Mainnet #200+
        const size_t qThreshold = llmq::GetQuorumThreshold(quorum.members.size());
        BOOST_REQUIRE_EQUAL(qThreshold, 4U);

        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pPrev->GetBlockHash();
        blk.nTime = static_cast<unsigned int>(baseTime + h * 30);
        blk.nBits = GetNextWorkRequired(pPrev, &blk);
        blk.nNonce = static_cast<uint32_t>(h);
        blk.vAdamMiners = vExpectedMiners;
        blk.vAdamSolutions.resize(vExpectedMiners.size());

        std::vector<CPubKey> vValidMiners;
        for (size_t i = 0; i < 5; ++i) {
            CKey mk = findBootKey(vExpectedMiners[i]);
            BOOST_REQUIRE(mk.IsValid());
            blk.vAdamSolutions[i] = solveV12AdamPoW(adamSeed, blk.hashPrevBlock, blk.nBits, i, mk);
            BOOST_REQUIRE(VerifyAdamSolution(blk.hashPrevBlock, adamSeed, vExpectedMiners[i], blk.vAdamSolutions[i], blk.nBits, blk.nVersion, h, static_cast<int>(i), pcoinsTip));
            vValidMiners.push_back(vExpectedMiners[i]);
        }

        CMutableTransaction cb;
        cb.vin.resize(1);
        cb.vin[0].scriptSig = CScript() << h << OP_0;
        cb.vout.resize(1);
        cb.vout[0].scriptPubKey = GetScriptForDestination(expectedCoordinator.GetID());
        cb.vout[0].nValue = 0;
        FillBlockPayee(cb, pPrev, false, &vValidMiners, &expectedCoordinator);
        blk.vtx.push_back(cb);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);

        BOOST_REQUIRE(SignBLSWithECDSAFallback(adamSeed, coordKey, coordBls, blk.vAdamVRFProof, GetBLSDomainTag(BLSDomain::ADAM_VRF)));
        BOOST_REQUIRE(SignBLSWithECDSAFallback(blk.GetHash(), coordKey, coordBls, blk.vAdamCoordinatorSig, GetBLSDomainTag(BLSDomain::ADAM_COORD)));

        if (h == 200) {
            // Negative boundary assertions at unified #200 gate
            {
                CBlockHeader hdrV7 = blk;
                hdrV7.nVersion = 7;
                CValidationState stV7;
                BOOST_CHECK(!ContextualCheckBlockHeader(hdrV7, stV7, pPrev, true));
                BOOST_CHECK_EQUAL(stV7.GetRejectReason(), "bad-version");
            }
            {
                CBlockHeader hdrV11 = blk;
                hdrV11.nVersion = 11;
                CValidationState stV11;
                BOOST_CHECK(!ContextualCheckBlockHeader(hdrV11, stV11, pPrev, true));
                BOOST_CHECK_EQUAL(stV11.GetRejectReason(), "bad-version");
            }
            {
                CBlockHeader hdrBadTime = blk;
                hdrBadTime.nTime += 1; // violates 15s V2 slot alignment
                CValidationState stTime;
                BOOST_CHECK(!ContextualCheckBlockHeader(hdrBadTime, stTime, pPrev, true));
            }
        } else if (h == 201) {
            // Strict ContextualCheckBlockHeader missing-quorum-sig starts at > nAdamQuorumEnforcementHeight (201+)
            CValidationState stNoQ;
            BOOST_CHECK(!ContextualCheckBlockHeader(blk, stNoQ, pPrev, true));
            BOOST_CHECK_EQUAL(stNoQ.GetRejectReason(), "missing-quorum-sig");
        }

        const uint256 curBlkHash = blk.GetHash();
        std::vector<std::pair<COutPoint, std::vector<unsigned char>>> vBootShares;
        std::vector<CPubKey> signedMembers;
        for (size_t i = 0; i < qThreshold; ++i) {
            CKey memKey = findBootKey(quorum.members[i].pubKeyMasternode);
            BOOST_REQUIRE(memKey.IsValid());
            CBLSSecretKey memBls = DeriveBLSFromCKey(memKey);
            std::vector<unsigned char> memSig;
            BOOST_REQUIRE(SignBLSWithECDSAFallback(curBlkHash, memKey, memBls, memSig, GetBLSDomainTag(BLSDomain::LLMQ_BLOCK)));
            vBootShares.emplace_back(quorum.members[i].collateralOutpoint, std::move(memSig));
            signedMembers.push_back(quorum.members[i].pubKeyMasternode);
            if (i + 1 == qThreshold - 1) {
                llmq::CQuorumSignature qsigBelow;
                BOOST_CHECK(!llmq::BuildCompactQuorumSignature(curBlkHash, quorum, vBootShares, qsigBelow, pPrev, BLSDomain::LLMQ_BLOCK, h)); // 3-of-5 fails
            }
        }
        llmq::CQuorumSignature qsig;
        BOOST_REQUIRE(llmq::BuildCompactQuorumSignature(curBlkHash, quorum, vBootShares, qsig, pPrev, BLSDomain::LLMQ_BLOCK, h)); // 4-of-5 passes
        BOOST_CHECK_EQUAL(qsig.nFormat, llmq::CQuorumSignature::FORMAT_HYBRID_BOOTSTRAP_BLS);
        BOOST_CHECK_EQUAL(qsig.nAggMask, 0u);
        BOOST_REQUIRE(qsig.Verify(curBlkHash, quorum, pPrev, BLSDomain::LLMQ_BLOCK, h));
        mapBlockLlmqSigners[h] = signedMembers;
        {
            CDataStream ssQ(SER_NETWORK, PROTOCOL_VERSION);
            ssQ << qsig;
            blk.vQuorumSig.assign(ssQ.begin(), ssQ.end());
        }

        CValidationState stOk;
        BOOST_CHECK_MESSAGE(ContextualCheckBlockHeader(blk, stOk, pPrev, true), stOk.GetRejectReason());
        BOOST_CHECK(VerifyAdamVRFProof(adamSeed, blk.vAdamVRFProof, expectedCoordinator, h, pPrev));
        BOOST_CHECK(VerifyAdamCoordinatorSig(blk, expectedCoordinator, nullptr, h, pPrev));
        BOOST_CHECK(IsBlockPayeeValid(blk, h, pcoinsTip));

        if (h == 200) {
            // #199 had no LLMQ sigs -> unclaimed LLMQ split is split 50/50 between Burn (immediate OP_RETURN) and Treasury (rewarddb)
            bool hasDirectTreasury = false, hasBurn = false;
            size_t burnIdx = 0;
            for (size_t idx = 0; idx < blk.vtx[0].vout.size(); ++idx) {
                if (blk.vtx[0].vout[idx].scriptPubKey == treasuryScript && blk.vtx[0].vout[idx].nValue > 0) {
                    hasDirectTreasury = true;
                }
                if (blk.vtx[0].vout[idx].scriptPubKey == burnScript && blk.vtx[0].vout[idx].nValue > 0) {
                    hasBurn = true;
                    burnIdx = idx;
                }
            }
            BOOST_CHECK(!hasDirectTreasury);
            BOOST_CHECK(hasBurn);

            CModelDBlockAccounting acct200;
            BOOST_REQUIRE(ComputeBlockRewardLedgerAccounting(blk, h, pPrev, pcoinsTip, acct200, rewardLedgerManager.get(), true));
            CAmount creditedTreasury200 = 0;
            for (const auto& cr : acct200.vCreditedPayments) {
                if (cr.first == treasuryScript) creditedTreasury200 += cr.second;
            }
            BOOST_CHECK_GT(creditedTreasury200, 0);

            // Tampering burn payout by 1 satoshi must be rejected
            CBlock tampered = blk;
            CMutableTransaction tamperedCb(tampered.vtx[0]);
            tamperedCb.vout[burnIdx].nValue -= 1;
            tampered.vtx[0] = tamperedCb;
            BOOST_CHECK(!IsBlockPayeeValid(tampered, h, pcoinsTip));
        } else {
            // #201 and #202 credit all 4 LLMQ signers from the previous block (1-block lag) into rewarddb
            CModelDBlockAccounting acctH;
            BOOST_REQUIRE(ComputeBlockRewardLedgerAccounting(blk, h, pPrev, pcoinsTip, acctH, rewardLedgerManager.get(), true));
            for (const CPubKey& prevSigner : mapBlockLlmqSigners[h - 1]) {
                const CScript signerScript = GetScriptForDestination(prevSigner.GetID());
                CAmount creditedAmt = 0;
                for (const auto& cr : acctH.vCreditedPayments) {
                    if (cr.first == signerScript) {
                        creditedAmt += cr.second;
                    }
                }
                BOOST_CHECK_MESSAGE(creditedAmt > 0, "Expected 1-block-lag LLMQ signer ledger credit");
            }
        }

        connectSyntheticBlock(blk, h);

        if (h > 200) {
            for (const CPubKey& prevSigner : mapBlockLlmqSigners[h - 1]) {
                rewardledger::CAccruedRewardEntry signerEntry;
                BOOST_CHECK_MESSAGE(
                    rewardLedgerManager->GetEntry(GetScriptForDestination(prevSigner.GetID()), signerEntry) && signerEntry.nBalance > 0,
                    "Expected committed 1-block-lag LLMQ signer balance in rewarddb");
            }
        }
    }
}

BOOST_AUTO_TEST_CASE(adaptive_pow_curve_and_consensus_test)
{
    // 1. Exact step boundaries for Zero-Coin (fZeroCoin parameter ignored under KTIP-0016 single curve)
    BOOST_CHECK_EQUAL(GetAdaptivePoWExtraBits(0, true), 0);
    BOOST_CHECK_EQUAL(GetAdaptivePoWExtraBits(14, true), 0);
    BOOST_CHECK_EQUAL(GetAdaptivePoWExtraBits(15, true), 1);
    BOOST_CHECK_EQUAL(GetAdaptivePoWExtraBits(34, true), 1);
    BOOST_CHECK_EQUAL(GetAdaptivePoWExtraBits(35, true), 2);
    BOOST_CHECK_EQUAL(GetAdaptivePoWExtraBits(69, true), 2);
    BOOST_CHECK_EQUAL(GetAdaptivePoWExtraBits(70, true), 3);
    BOOST_CHECK_EQUAL(GetAdaptivePoWExtraBits(109, true), 3);
    BOOST_CHECK_EQUAL(GetAdaptivePoWExtraBits(110, true), 4);
    BOOST_CHECK_EQUAL(GetAdaptivePoWExtraBits(150, true), 4);
    BOOST_CHECK_EQUAL(GetAdaptivePoWExtraBits(1000, true), 4);

    BOOST_CHECK_EQUAL(GetAdaptivePoWExtraBits(0, false), 0);
    BOOST_CHECK_EQUAL(GetAdaptivePoWExtraBits(20, false), 1);
    BOOST_CHECK_EQUAL(GetAdaptivePoWExtraBits(40, false), 2);
    BOOST_CHECK_EQUAL(GetAdaptivePoWExtraBits(80, false), 3);
    BOOST_CHECK_EQUAL(GetAdaptivePoWExtraBits(160, false), 4);
    BOOST_CHECK_EQUAL(GetAdaptivePoWExtraBits(1000, false), 4);

    // 2. Leading zero bits and arithmetic shift verification across networks
    BOOST_CHECK_EQUAL(GetBasePoWLeadingZeroBits("main", true), 15);
    BOOST_CHECK_EQUAL(GetBasePoWLeadingZeroBits("main", false), 15);
    BOOST_CHECK_EQUAL(GetBasePoWLeadingZeroBits("test", true), 12);
    BOOST_CHECK_EQUAL(GetBasePoWLeadingZeroBits("test", false), 12);
    BOOST_CHECK_EQUAL(GetBasePoWLeadingZeroBits("regtest", true), 8);
    BOOST_CHECK_EQUAL(GetBasePoWLeadingZeroBits("regtest", false), 8);

    BOOST_CHECK(ComputeAdaptivePoWTarget("main", 0, true) == GetZeroCoinPoWLimit("main"));
    BOOST_CHECK_EQUAL(ComputeAdaptivePoWTarget("main", 20, true).GetHex(),
                      uint256S("0000ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff").GetHex());
    BOOST_CHECK_EQUAL(ComputeAdaptivePoWTarget("main", 160, true).GetHex(),
                      uint256S("00001fffffffffffffffffffffffffffffffffffffffffffffffffffffffffff").GetHex());
    BOOST_CHECK_EQUAL(ComputeAdaptivePoWTarget("regtest", 20, true).GetHex(),
                      uint256S("007fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff").GetHex());
    BOOST_CHECK_EQUAL(ComputeAdaptivePoWTarget("regtest", 40, true).GetHex(),
                      uint256S("003fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff").GetHex());

    // 3. Challenge window, Model D track economy math, and early-MN M < 25 LLMQ ramp-in
    //    (v2.3.1.0: 5 Coin-Lock + 5 Free Entry seats, Free Cap 150, steady 3.50% = 0.55335 KRISTA/seat)
    {
        ScopedChainParams mainCheck(CBaseChainParams::MAIN);
        BOOST_CHECK_EQUAL(MAX_ZEROCOIN_BOOTSTRAP_MINERS_FAIRNESS, 150U);
        BOOST_CHECK_EQUAL(GetZeroCoinChallengeWindow(0), 10);
        BOOST_CHECK_EQUAL(GetZeroCoinChallengeWindow(1), 20);
        BOOST_CHECK_EQUAL(GetModelDValidatorSeatPayout(200), 55335000);
        const CAdamTrackEstimate floorEst = EstimateAdamTrackEconomy(150, 5, 200, 30);
        BOOST_CHECK_EQUAL(floorEst.nSeatPayout, 55335000);
        BOOST_CHECK_CLOSE(floorEst.dSelectionProb * 100.0, 500.0 / 150.0, 1e-6);
        BOOST_CHECK_EQUAL(floorEst.nEstDailyReward, (CAmount)55335000 * 96);

        // Verify ComputeModelDNetSplits conservation (80% MN+LLMQ+ADAM) across M = 0, 1, 5, 10, 24, 25, 100
        const CAmount nNet = 1581000000LL;
        const size_t vTestMNs[] = {0, 1, 5, 10, 24, 25, 100};
        for (size_t m : vTestMNs) {
            CAmount nMn = 0, nLlmq = 0, nPart = 0;
            ComputeModelDNetSplits(nNet, m, nMn, nLlmq, nPart);
            BOOST_CHECK_EQUAL(nMn, 158100000LL);
            BOOST_CHECK_EQUAL(nMn + nLlmq + nPart, (nNet * 10 / 100) + (nNet * 35 / 100) + (nNet * 35 / 100));
            if (m >= 25) {
                BOOST_CHECK_EQUAL(nLlmq, 553350000LL);
                BOOST_CHECK_EQUAL(nPart, 553350000LL);
            } else {
                const size_t eff = std::max<size_t>(1, m);
                const CAmount expLlmq = (553350000LL * static_cast<CAmount>(eff)) / 25LL;
                BOOST_CHECK_EQUAL(nLlmq, expLlmq);
                BOOST_CHECK_EQUAL(nPart, 553350000LL + (553350000LL - expLlmq));
            }
        }
    }

    // 4. Parallel registration solver (nThreads = 2) meets 10-bit Regtest target
    {
        CKey solveKey;
        solveKey.MakeNewKey(true);
        const CBLSPubKey solveBls = DeriveTestBlsPubKey(solveKey);
        const uint256 ch = uint256S("abababababababababababababababababababababababababababababababab");
        const uint256 target10 = ComputeAdaptivePoWTarget("regtest", 40, true);
        unsigned char prefix76[76];
        BuildZeroCoinRegistrationHeaderPrefix(ch, solveKey.GetPubKey(), prefix76, solveBls);
        uint32_t solvedNonce = 0;
        uint256 solvedHash;
        BOOST_REQUIRE(SolveMinerRegistrationPoW(prefix76, target10, 2, solvedNonce, solvedHash, std::function<bool()>()));
        BOOST_CHECK(solvedHash <= target10);
        BOOST_CHECK(ComputeZeroCoinRegistrationHash(solvedNonce, ch, solveKey.GetPubKey(), solveBls) == solvedHash);
    }

    // 5. Consensus CheckInputs enforcement with Adaptive Registration PoW active from Block 1 (Regtest height 800+)
    SelectParams(CBaseChainParams::REGTEST);
    BOOST_CHECK_EQUAL(GetZeroCoinChallengeWindow(0), 10);
    BOOST_CHECK_EQUAL(GetZeroCoinChallengeWindow(1), 20);

    CBlockIndex* pOrigTip = chainActive.Tip();
    std::unique_ptr<CBlockIndex> tempGenesis;
    uint256 tempGenesisHash;
    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIndices;
    CCoinsView dummyView;
    CCoinsViewCache testCoins(&dummyView);

    if (!pOrigTip) {
        tempGenesisHash = Params().GenesisBlock().GetHash();
        tempGenesis.reset(new CBlockIndex(Params().GenesisBlock()));
        tempGenesis->nHeight = 0;
        tempGenesis->pprev = nullptr;
        auto insG = mapBlockIndex.insert(std::make_pair(tempGenesisHash, tempGenesis.get()));
        tempGenesis->phashBlock = &(insG.first->first);
        tempGenesis->BuildSkip();
        chainActive.SetTip(tempGenesis.get());
    }
    CBlockIndex* pPrev = chainActive.Tip();
    BOOST_REQUIRE(pPrev != nullptr);
    testCoins.SetBestBlock(pPrev->GetBlockHash());
    BumpAdamStateGen();
    InitializeAdamMinerRegCache(true);

    auto appendRegtestBlock = [&](const std::vector<CTransaction>& extraTxs) -> CBlockIndex* {
        const int h = pPrev->nHeight + 1;
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pPrev->GetBlockHash();
        blk.nTime = pPrev->nTime + 30;
        blk.nNonce = (uint32_t)h;
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cb.vout.push_back(CTxOut(0, CScript()));
        blk.vtx.push_back(cb);
        for (const auto& tx : extraTxs) blk.vtx.push_back(tx);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        uint256 bh = blk.GetHash();
        vHashes.push_back(bh);
        CBlockIndex* pIdx = new CBlockIndex(blk);
        pIdx->nHeight = h;
        pIdx->pprev = pPrev;
        auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx));
        pIdx->phashBlock = &(ins.first->first);
        pIdx->BuildSkip();
        CDiskBlockPos pos;
        WriteBlockToDisk(blk, pos);
        pIdx->nFile = pos.nFile;
        pIdx->nDataPos = pos.nPos;
        pIdx->nStatus |= BLOCK_HAVE_DATA;
        vIndices.push_back(pIdx);
        chainActive.SetTip(pIdx);
        testCoins.SetBestBlock(bh);
        RegisterBlockAdamActivity(blk, h, &testCoins);
        pPrev = pIdx;
        return pIdx;
    };

    while (pPrev->nHeight < 778) {
        appendRegtestBlock({});
    }
    static const COutPoint zeroCoinSentinel(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);
    const uint256 baseRegZeroTarget = GetZeroCoinPoWLimit("regtest");
    std::vector<CKey> poolZeroKeys(20);
    for (int i = 0; i < 20; ++i) {
        poolZeroKeys[i].MakeNewKey(true);
        const int hNext = pPrev->nHeight + 1;
        const uint256 ch = pPrev->GetBlockHash();
        const CBLSPubKey zBls = DeriveTestBlsPubKey(poolZeroKeys[i]);
        const uint32_t zNonce = SolveZeroCoinPoWForTest(poolZeroKeys[i].GetPubKey(), ch, baseRegZeroTarget, zBls);
        CMutableTransaction ztx;
        ztx.vin.push_back(CTxIn(zeroCoinSentinel));
        ztx.vout.push_back(CTxOut(0, BuildTestPoWLockScript(poolZeroKeys[i], ch, zNonce, hNext + 260)));
        SignZeroCoinTxForTest(ztx, poolZeroKeys[i]);
        appendRegtestBlock({CTransaction(ztx)});
    }
    // Block height is now 798; append block 799 cleanly so chainActive.Height() == 799 (nSpendHeight == 800)
    while (pPrev->nHeight < 799) {
        appendRegtestBlock({});
    }
    BOOST_REQUIRE_EQUAL(pPrev->nHeight, 799);

    size_t nZeroActive799 = 0;
    GetAdamMinerPool(799, &testCoins, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, &nZeroActive799);
    BOOST_REQUIRE_EQUAL(nZeroActive799, 20U);

    int extraBitsOut = 0;
    size_t activeCountOut = 0;
    const uint256 adaptiveZeroTarget800 = GetAdaptiveZeroCoinPoWLimit(800, pPrev, &testCoins, &extraBitsOut, &activeCountOut);
    BOOST_CHECK_EQUAL(extraBitsOut, 1);
    BOOST_CHECK_EQUAL(activeCountOut, 20U);
    BOOST_CHECK(adaptiveZeroTarget800 < baseRegZeroTarget);

    CKey probeKey;
    probeKey.MakeNewKey(true);
    const CBLSPubKey probeBls = DeriveTestBlsPubKey(probeKey);
    const uint256 ch799 = pPrev->GetBlockHash();
    uint32_t weakNonce = 0;
    bool foundWeak = false;
    for (uint32_t n = 0; n < 1000000; ++n) {
        const uint256 h = ComputeZeroCoinRegistrationHash(n, ch799, probeKey.GetPubKey(), probeBls);
        if (h <= baseRegZeroTarget && h > adaptiveZeroTarget800) {
            weakNonce = n;
            foundWeak = true;
            break;
        }
    }
    BOOST_REQUIRE(foundWeak);

    // 5a. Baseline-only nonce (8-bit > 9-bit adaptive) MUST fail CheckInputs at nSpendHeight == 800
    {
        CMutableTransaction mtxWeak;
        mtxWeak.vin.push_back(CTxIn(zeroCoinSentinel));
        mtxWeak.vout.push_back(CTxOut(0, BuildTestPoWLockScript(probeKey, ch799, weakNonce, 800 + 260)));
        SignZeroCoinTxForTest(mtxWeak, probeKey);
        CTransaction txWeak(mtxWeak);
        PrecomputedTransactionData preWeak(txWeak);
        CValidationState stWeak;
        BOOST_CHECK(!CheckInputs(txWeak, stWeak, testCoins, true, MANDATORY_SCRIPT_VERIFY_FLAGS, false, preWeak));
        BOOST_CHECK_EQUAL(stWeak.GetRejectReason(), "bad-txns-zerocoin-pow-invalid");
    }

    // 5b. Stale challenge > 20 blocks (height 779 at nSpendHeight == 800 -> lag 21) MUST fail
    {
        CBlockIndex* pIdx779 = chainActive[779];
        BOOST_REQUIRE(pIdx779 != nullptr);
        const uint256 ch779 = pIdx779->GetBlockHash();
        const uint256 adaptive779 = GetAdaptiveZeroCoinPoWLimit(800, pIdx779, &testCoins);
        const uint32_t staleNonce = SolveZeroCoinPoWForTest(probeKey.GetPubKey(), ch779, adaptive779, probeBls);
        CMutableTransaction mtxStale;
        mtxStale.vin.push_back(CTxIn(zeroCoinSentinel));
        mtxStale.vout.push_back(CTxOut(0, BuildTestPoWLockScript(probeKey, ch779, staleNonce, 800 + 260)));
        SignZeroCoinTxForTest(mtxStale, probeKey);
        CTransaction txStale(mtxStale);
        PrecomputedTransactionData preStale(txStale);
        CValidationState stStale;
        BOOST_CHECK(!CheckInputs(txStale, stStale, testCoins, true, MANDATORY_SCRIPT_VERIFY_FLAGS, false, preStale));
        BOOST_CHECK_EQUAL(stStale.GetRejectReason(), "bad-txns-zerocoin-stale-challenge");
    }

    // 5c. Challenge within new 20-block window (height 780 at nSpendHeight == 800 -> lag 20) + 9-bit PoW MUST PASS!
    {
        CBlockIndex* pIdx780 = chainActive[780];
        BOOST_REQUIRE(pIdx780 != nullptr);
        const uint256 ch780 = pIdx780->GetBlockHash();
        const uint256 adaptive780 = GetAdaptiveZeroCoinPoWLimit(800, pIdx780, &testCoins);
        const uint32_t validNonce = SolveZeroCoinPoWForTest(probeKey.GetPubKey(), ch780, adaptive780, probeBls);
        CMutableTransaction mtxOk;
        mtxOk.vin.push_back(CTxIn(zeroCoinSentinel));
        mtxOk.vout.push_back(CTxOut(0, BuildTestPoWLockScript(probeKey, ch780, validNonce, 800 + 260)));
        SignZeroCoinTxForTest(mtxOk, probeKey);
        CTransaction txOk(mtxOk);
        PrecomputedTransactionData preOk(txOk);
        CValidationState stOk;
        BOOST_CHECK_MESSAGE(CheckInputs(txOk, stOk, testCoins, true, MANDATORY_SCRIPT_VERIFY_FLAGS, false, preOk), stOk.GetRejectReason());
    }

    for (const uint256& h : vHashes) {
        mapBlockIndex.erase(h);
    }
    for (CBlockIndex* pIdx : vIndices) {
        delete pIdx;
    }
    chainActive.SetTip(pOrigTip);
    if (tempGenesis) {
        mapBlockIndex.erase(tempGenesisHash);
    }
    BumpAdamStateGen();
    InitializeAdamMinerRegCache(true);
}

BOOST_AUTO_TEST_CASE(bootstrap_cache_reorg_determinism_test)
{
    ScopedChainParams mainParams(CBaseChainParams::MAIN);
    LOCK(cs_main);

    CBlockIndex* const pOrigTip = chainActive.Tip();
    BOOST_REQUIRE(pOrigTip != nullptr);
    BOOST_REQUIRE_EQUAL(pOrigTip->nHeight, 0);

    std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
    const bool fOrigPingInit = g_fAdamStateInitialized;
    std::vector<uint256> vCreatedHashes;
    std::vector<CBlockIndex*> vCreatedIndices;

    struct Cleanup {
        CBlockIndex* origTip;
        std::unique_ptr<dip3::CDeterministicMNManager> origM;
        bool origPingInit;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& indices;
        ~Cleanup() {
            g_fAdamStateInitialized = origPingInit;
            for (const uint256& h : hashes) {
                mapBlockIndex.erase(h);
            }
            chainActive.SetTip(origTip);
            for (CBlockIndex* p : indices) delete p;
            deterministicMNManager = std::move(origM);
            BumpAdamStateGen();
            InitializeAdamMinerRegCache(true);
            llmq::ClearQuorumCache();
        }
    } cleanup{pOrigTip, std::move(origMgr), fOrigPingInit, vCreatedHashes, vCreatedIndices};

    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));
    BumpAdamStateGen();
    InitializeAdamMinerRegCache(true);
    llmq::ClearQuorumCache();
    g_fAdamStateInitialized = true;

    CCoinsView dummyView;
    CCoinsViewCache testCoins(&dummyView);
    testCoins.SetBestBlock(pOrigTip->GetBlockHash());

    // Generate 19 distinct compressed keys; sortedPks[0] will go ONLY in an orphaned block at height 10
    // so if orphan poisoning occurred, it would always sort first and displace canonical key sortedPks[17].
    std::vector<CPubKey> sortedPks;
    sortedPks.reserve(19);
    for (int i = 0; i < 19; ++i) {
        CKey k;
        k.MakeNewKey(true);
        sortedPks.push_back(k.GetPubKey());
    }
    std::sort(sortedPks.begin(), sortedPks.end());
    const CPubKey orphanPk = sortedPks[0];

    auto appendP2PKBlock = [&](CBlockIndex* pPrevIdx, int h, const CPubKey& pk, uint32_t extraNonce) -> CBlockIndex* {
        CBlock blk;
        blk.nVersion = 7;
        blk.hashPrevBlock = pPrevIdx->GetBlockHash();
        blk.nTime = pPrevIdx->nTime + 30;
        blk.nNonce = extraNonce;
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cb.vout.push_back(CTxOut(0, CScript() << ToByteVector(pk) << OP_CHECKSIG));
        blk.vtx.push_back(cb);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);

        const uint256 bh = blk.GetHash();
        vCreatedHashes.push_back(bh);
        CBlockIndex* pIdx = new CBlockIndex(blk);
        pIdx->nHeight = h;
        pIdx->pprev = pPrevIdx;
        auto ins = mapBlockIndex.insert(std::make_pair(bh, pIdx));
        pIdx->phashBlock = &(ins.first->first);
        pIdx->BuildSkip();
        vCreatedIndices.push_back(pIdx);
        chainActive.SetTip(pIdx);
        testCoins.SetBestBlock(bh);
        RegisterBlockAdamActivity(blk, h, &testCoins);
        return pIdx;
    };

    CBlockIndex* pPrev = pOrigTip;
    for (int h = 1; h <= 9; ++h) {
        pPrev = appendP2PKBlock(pPrev, h, sortedPks[h], static_cast<uint32_t>(h));
    }
    CBlockIndex* pIdx9 = pPrev;

    // Connect competing orphan block at height 10 with lexicographically smallest pubkey, then reorg away
    appendP2PKBlock(pIdx9, 10, orphanPk, 9999U);

    // Reorg to canonical branch from block 9 -> blocks 10..18
    pPrev = pIdx9;
    CBlockIndex* pCanon18 = nullptr;
    for (int h = 10; h <= 18; ++h) {
        pPrev = appendP2PKBlock(pPrev, h, sortedPks[h], static_cast<uint32_t>(h));
        if (h == 18) pCanon18 = pPrev;
    }
    BOOST_REQUIRE(pCanon18 != nullptr);
    BumpAdamStateGen();

    auto verifyCanonicalPools = [&]() {
        std::set<CPubKey> bootSet18;
        GetAdamMinerPool(18, &testCoins, nullptr, nullptr, nullptr, nullptr, &bootSet18);
        BOOST_CHECK(!bootSet18.count(orphanPk));
        const size_t expectedMax18 = (size_t)(Params().GetConsensus().GetAdamMinersCount(19) + 2);
        BOOST_REQUIRE_EQUAL(expectedMax18, 12U);
        BOOST_CHECK_EQUAL(bootSet18.size(), 12U);
        for (int i = 1; i <= 12; ++i) {
            BOOST_CHECK(bootSet18.count(sortedPks[i]));
        }

        // Historical height lookback at height 5 must include ONLY blocks 1..5 (not 6..18 or orphanPk)
        std::set<CPubKey> bootSet5;
        GetAdamMinerPool(5, &testCoins, nullptr, nullptr, nullptr, nullptr, &bootSet5);
        BOOST_CHECK(!bootSet5.count(orphanPk));
        BOOST_CHECK_EQUAL(bootSet5.size(), 5U);
        for (int i = 1; i <= 5; ++i) {
            BOOST_CHECK(bootSet5.count(sortedPks[i]));
        }
        for (int i = 6; i <= 18; ++i) {
            BOOST_CHECK(!bootSet5.count(sortedPks[i]));
        }
    };

    // Check immediately in memory after reorg
    verifyCanonicalPools();

    // Flush to LevelDB ("adamregcache_v5"), wipe in-memory caches via InitializeAdamMinerRegCache(false), and verify again!
    BOOST_CHECK(FlushAdamMinerRegCacheToDisk(pCanon18->GetBlockHash()));
    InitializeAdamMinerRegCache(false);
    verifyCanonicalPools();
}

BOOST_AUTO_TEST_CASE(adam_pool_snapshot_and_select_lru_test)
{
    ScopedChainParams testParams(CBaseChainParams::TESTNET);
    LOCK(cs_main);

    CBlockIndex* const pOrigTip = chainActive.Tip();
    BOOST_REQUIRE(pOrigTip != nullptr);
    const uint256 origBestBlock = pcoinsTip->GetBestBlock();

    std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
    const bool fOrigPingInit = g_fAdamStateInitialized;
    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIndices;
    std::vector<COutPoint> vAddedCoins;

    struct Cleanup {
        CBlockIndex* origTip;
        uint256 origBest;
        std::unique_ptr<dip3::CDeterministicMNManager> origM;
        bool origPingInit;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& indices;
        std::vector<COutPoint>& coins;
        ~Cleanup() {
            g_fAdamStateInitialized = origPingInit;
            BumpAdamStateGen();
            for (const COutPoint& outp : coins) {
                if (pcoinsTip->HaveCoin(outp)) pcoinsTip->SpendCoin(outp);
            }
            pcoinsTip->SetBestBlock(origBest);
            for (const uint256& h : hashes) {
                mapBlockIndex.erase(h);
            }
            chainActive.SetTip(origTip);
            for (CBlockIndex* p : indices) delete p;
            deterministicMNManager = std::move(origM);
            InitializeAdamMinerRegCache(true);
            llmq::ClearQuorumCache();
        }
    } cleanup{pOrigTip, origBestBlock, std::move(origMgr), fOrigPingInit, vHashes, vIndices, vAddedCoins};

    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));
    BumpAdamStateGen();
    InitializeAdamMinerRegCache(true);
    llmq::ClearQuorumCache();
    g_fAdamStateInitialized = true;

    CBlockIndex* pPrev = pOrigTip;
    auto appendBlock = [&](const std::vector<CTransaction>& extraTxs) -> CBlockIndex* {
        const int h = pPrev->nHeight + 1;
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pPrev->GetBlockHash();
        blk.nTime = pPrev->nTime + 30;
        blk.nNonce = static_cast<uint32_t>(h);
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cb.vout.push_back(CTxOut(0, CScript()));
        blk.vtx.push_back(cb);
        for (const auto& tx : extraTxs) blk.vtx.push_back(tx);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        const uint256 bh = blk.GetHash();
        vHashes.push_back(bh);
        CBlockIndex* pIdx = new CBlockIndex(blk);
        pIdx->nHeight = h;
        pIdx->pprev = pPrev;
        auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx));
        pIdx->phashBlock = &(ins.first->first);
        pIdx->BuildSkip();
        vIndices.push_back(pIdx);
        chainActive.SetTip(pIdx);
        pcoinsTip->SetBestBlock(bh);
        CValidationState stDip3;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, pIdx, stDip3, *pcoinsTip, false));
        RegisterBlockAdamActivity(blk, h, pcoinsTip);
        pPrev = pIdx;
        return pIdx;
    };

    while (pPrev->nHeight < 204) {
        appendBlock({});
    }

    // Register 5 Active DIP3 Masternodes at height 205
    std::set<CPubKey> mnKeysSet;
    std::vector<CTransaction> vProRegTxs;
    for (int i = 0; i < 5; ++i) {
        CKey k;
        k.MakeNewKey(true);
        const CPubKey pk = k.GetPubKey();
        const CScript spk = GetScriptForDestination(pk.GetID());
        mnKeysSet.insert(pk);

        COutPoint colOut(uint256S("8100000000000000000000000000000000000000000000000000000000000000"), static_cast<uint32_t>(i));
        COutPoint feeOut(uint256S("8150000000000000000000000000000000000000000000000000000000000000"), static_cast<uint32_t>(i));
        pcoinsTip->AddCoin(colOut, Coin(CTxOut(4200 * COIN, spk), 185, false, false), true);
        pcoinsTip->AddCoin(feeOut, Coin(CTxOut(1 * COIN, spk), 185, false, false), true);
        vAddedCoins.push_back(colOut);
        vAddedCoins.push_back(feeOut);

        CBLSSecretKey opSk;
        opSk.MakeNewKey();
        CMutableTransaction mtx;
        mtx.vin.push_back(CTxIn(feeOut));
        dip3::CProRegTx ptx;
        ptx.nVersion = 2;
        ptx.collateralOutpoint = colOut;
        ptx.addr = LookupNumeric("198.51.100.60", 27900 + i);
        ptx.pubKeyOwner = pk;
        ptx.blsPubKeyOperator = CBLSPubKey(opSk);
        BOOST_REQUIRE(ptx.blsPoP.SignPoP(opSk));
        ptx.keyIDVoting = pk.GetID();
        ptx.nOperatorReward = 0;
        ptx.scriptPayout = spk;
        ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtx));
        BOOST_REQUIRE(k.Sign(ptx.GetSignHash(), ptx.vchSig));
        mtx.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx)));
        vProRegTxs.push_back(CTransaction(mtx));
    }
    appendBlock(vProRegTxs);

    // Register 12 Coin-Lock miners with distinct V4 BLS keys
    std::map<CPubKey, CBLSPubKey> expectedNonMnBls;
    for (int i = 0; i < 12; ++i) {
        const int hCl = pPrev->nHeight + 1;
        CKey k;
        k.MakeNewKey(true);
        const CPubKey pk = k.GetPubKey();
        expectedNonMnBls[pk] = DeriveTestBlsPubKey(k);
        CMutableTransaction mtx;
        mtx.vin.push_back(CTxIn(COutPoint(uint256S("8200000000000000000000000000000000000000000000000000000000000000"), static_cast<uint32_t>(i))));
        mtx.vout.push_back(CTxOut(MINER_REGISTRATION_LOCK_AMOUNT, BuildTestCoinLockScript(k, hCl + 2900)));
        CTransaction ctx(mtx);
        COutPoint outp(ctx.GetHash(), 0);
        pcoinsTip->AddCoin(outp, Coin(ctx.vout[0], hCl, false, false), true);
        vAddedCoins.push_back(outp);
        appendBlock({ctx});
    }

    // Register 6 Free Entry Zero-Coin PoW miners with distinct V4 BLS keys
    const uint256 targetZeroTest = GetZeroCoinPoWLimit(Params().NetworkIDString());
    static const COutPoint zcSentinelCoordSnapTest(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);
    for (int j = 0; j < 6; ++j) {
        const int hZc = pPrev->nHeight + 1;
        const uint256 chZc = pPrev->GetBlockHash();
        CKey k;
        k.MakeNewKey(true);
        const CPubKey pk = k.GetPubKey();
        const CBLSPubKey blsZc = DeriveTestBlsPubKey(k);
        expectedNonMnBls[pk] = blsZc;
        const uint32_t nonceZc = SolveZeroCoinPoWForTest(pk, chZc, targetZeroTest, blsZc);
        CMutableTransaction mtx;
        mtx.vin.push_back(CTxIn(zcSentinelCoordSnapTest));
        mtx.vout.push_back(CTxOut(0, BuildTestPoWLockScript(k, chZc, nonceZc, hZc + 260)));
        SignZeroCoinTxForTest(mtx, k);
        appendBlock({CTransaction(mtx)});
    }

    const int tipHeight = pPrev->nHeight;
    BOOST_REQUIRE(deterministicMNManager->HasListForBlock(pPrev->GetBlockHash()));

    // 1. Consecutive GetAdamMinerPoolSnapshot calls at active cacheable tip must hit snapshot LRU (pointer identity)
    CAdamMinerPoolSnapshotCPtr snap1 = GetAdamMinerPoolSnapshot(tipHeight, nullptr);
    CAdamMinerPoolSnapshotCPtr snap2 = GetAdamMinerPoolSnapshot(tipHeight, pcoinsTip);
    BOOST_REQUIRE(snap1 != nullptr);
    BOOST_REQUIRE(snap2 != nullptr);
    BOOST_CHECK(snap1.get() == snap2.get());
    BOOST_CHECK_EQUAL(snap1->nHeight, tipHeight);
    BOOST_CHECK(snap1->blockHash == pPrev->GetBlockHash());

    // 2. Legacy GetAdamMinerPool wrapper outputs must match immutable snapshot fields identically
    std::set<CPubKey> mnSet, clSet, bootSet, maturedSet;
    size_t nExplicit = 0, nFunded = 0, nZero = 0;
    std::map<CPubKey, CBLSPubKey> blsMap;
    std::vector<CPubKey> vPool = GetAdamMinerPool(tipHeight, pcoinsTip, &mnSet, &clSet, &nExplicit, &nFunded, &bootSet, &maturedSet, &blsMap, &nZero);
    BOOST_CHECK(vPool == snap1->vPool);
    BOOST_CHECK(mnSet == snap1->setMasternodeKeys);
    BOOST_CHECK(clSet == snap1->setCoinLockKeys);
    BOOST_CHECK(bootSet == snap1->setBootstrapKeys);
    BOOST_CHECK(maturedSet == snap1->setMaturedKeys);
    BOOST_CHECK(blsMap == snap1->mapPoolBlsKeys);
    BOOST_CHECK_EQUAL(nExplicit, snap1->nExplicitValidatorCount);
    BOOST_CHECK_EQUAL(nFunded, snap1->nFundedValidatorCount);
    BOOST_CHECK_EQUAL(nZero, snap1->nZeroCoinCount);
    BOOST_CHECK_EQUAL(mnSet.size(), 5U);
    BOOST_CHECK_EQUAL(clSet.size(), 12U);
    BOOST_CHECK_EQUAL(nZero, 6U);

    // 3. mapBlsToOwner must provide exact O(log N) reverse lookup for every pool BLS key
    BOOST_REQUIRE(!snap1->mapPoolBlsKeys.empty());
    for (const auto& kv : snap1->mapPoolBlsKeys) {
        if (kv.second.IsValid()) {
            auto itRev = snap1->mapBlsToOwner.find(kv.second);
            BOOST_REQUIRE(itRev != snap1->mapBlsToOwner.end());
            BOOST_CHECK(itRev->second == kv.first);
        }
    }
    for (const auto& kv : expectedNonMnBls) {
        auto itRev = snap1->mapBlsToOwner.find(kv.second);
        BOOST_REQUIRE(itRev != snap1->mapBlsToOwner.end());
        BOOST_CHECK(itRev->second == kv.first);
    }

    // 4. SelectAdamNodes LRU hit and BumpAdamStateGen() cache invalidation + rebuild equivalence
    const uint256 seed = GetAdamSeed(pPrev);
    std::vector<CPubKey> vMiners1, vStandby1;
    CPubKey coord1;
    BOOST_REQUIRE(SelectAdamNodes(seed, Params().GetConsensus(), vMiners1, coord1, tipHeight + 1, pcoinsTip, &vStandby1));
    BOOST_CHECK(!vMiners1.empty());
    BOOST_CHECK(coord1.IsValid());

    std::vector<CPubKey> vMiners2, vStandby2;
    CPubKey coord2;
    BOOST_REQUIRE(SelectAdamNodes(seed, Params().GetConsensus(), vMiners2, coord2, tipHeight + 1, pcoinsTip, &vStandby2));
    BOOST_CHECK(vMiners2 == vMiners1);
    BOOST_CHECK(coord2 == coord1);
    BOOST_CHECK(vStandby2 == vStandby1);

    // State generation bump must allocate a fresh snapshot and recompute identical committee
    BumpAdamStateGen();
    CAdamMinerPoolSnapshotCPtr snap3 = GetAdamMinerPoolSnapshot(tipHeight, pcoinsTip);
    BOOST_REQUIRE(snap3 != nullptr);
    BOOST_CHECK(snap3.get() != snap1.get());
    BOOST_CHECK(snap3->nStateGen != snap1->nStateGen);
    BOOST_CHECK(snap3->vPool == snap1->vPool);

    std::vector<CPubKey> vMiners3, vStandby3;
    CPubKey coord3;
    BOOST_REQUIRE(SelectAdamNodes(seed, Params().GetConsensus(), vMiners3, coord3, tipHeight + 1, pcoinsTip, &vStandby3));
    BOOST_CHECK(vMiners3 == vMiners1);
    BOOST_CHECK(coord3 == coord1);
    BOOST_CHECK(vStandby3 == vStandby1);
}

BOOST_AUTO_TEST_CASE(adam_header_rejects_duplicate_miners_and_extra_solutions)
{
    uint256 parentHash = uint256S("8888888888888888888888888888888888888888888888888888888888888888");
    CBlockIndex* pindexParent = new CBlockIndex();
    pindexParent->phashBlock = nullptr;
    pindexParent->nHeight = 200;
    pindexParent->nTime = 1780000000;
    pindexParent->nBits = 0x207fffff;

    {
        LOCK(cs_main);
        auto res = mapBlockIndex.insert(std::make_pair(parentHash, pindexParent));
        pindexParent->phashBlock = &(res.first->first);
    }
    struct CleanupParentIndex {
        uint256 h;
        CBlockIndex* p;
        ~CleanupParentIndex() {
            LOCK(cs_main);
            mapBlockIndex.erase(h);
            delete p;
        }
    } cleanup{parentHash, pindexParent};

    const int nHeight = pindexParent->nHeight + 1;
    BOOST_REQUIRE(!Params().IsRegTestNet());
    BOOST_REQUIRE(IsAdamActive(nHeight, Params().GetConsensus()));

    CBlockHeader baseHdr;
    baseHdr.nVersion = 12;
    baseHdr.hashPrevBlock = parentHash;
    baseHdr.nTime = pindexParent->nTime + 30;
    baseHdr.nBits = 0x207fffff;
    baseHdr.nNonce = 0;

    const int nMiners = std::max(10, Params().GetConsensus().GetAdamThreshold(nHeight));
    for (int i = 0; i < nMiners; ++i) {
        baseHdr.vAdamMiners.push_back(GetAdamDeterministicKey(i).GetPubKey());
        baseHdr.vAdamSolutions.emplace_back();
    }
    baseHdr.vAdamVRFProof = {0x01};
    baseHdr.vAdamCoordinatorSig = {0x01};

    // 1. Duplicate pubkey in vAdamMiners must fail with bad-adam-header-duplicate-miner
    {
        CBlockHeader dupHdr = baseHdr;
        dupHdr.vAdamMiners[1] = dupHdr.vAdamMiners[0];
        CValidationState stDup;
        BOOST_CHECK(!ContextualCheckAdamBlockHeader(dupHdr, stDup, pindexParent, false));
        BOOST_CHECK_EQUAL(stDup.GetRejectReason(), "bad-adam-header-duplicate-miner");
    }

    // 2. Extra trailing entries in vAdamSolutions (size != vAdamMiners.size()) must fail with bad-adam-header
    {
        CBlockHeader extraHdr = baseHdr;
        extraHdr.vAdamSolutions.emplace_back(std::vector<unsigned char>{0xaa});
        CValidationState stExtra;
        BOOST_CHECK(!ContextualCheckAdamBlockHeader(extraHdr, stExtra, pindexParent, false));
        BOOST_CHECK_EQUAL(stExtra.GetRejectReason(), "bad-adam-header");
    }
}

BOOST_AUTO_TEST_CASE(s4_coinbase_coinstake_reg_and_solution_trailing_bytes_test)
{
    // Y-2: Reject Coin-Lock / PoW-Lock miner registration outputs in coinbase and coinstake transactions
    {
        CKey cbClKey, cbPowKey, csClKey, csPowKey, normalClKey;
        cbClKey.MakeNewKey(true);
        cbPowKey.MakeNewKey(true);
        csClKey.MakeNewKey(true);
        csPowKey.MakeNewKey(true);
        normalClKey.MakeNewKey(true);

        const uint256 ch = GetRandHash();
        const uint256 zeroTarget = GetZeroCoinPoWLimit("regtest");
        const uint32_t cbNonce = SolveZeroCoinPoWForTest(cbPowKey.GetPubKey(), ch, zeroTarget, DeriveTestBlsPubKey(cbPowKey));
        const uint32_t csNonce = SolveZeroCoinPoWForTest(csPowKey.GetPubKey(), ch, zeroTarget, DeriveTestBlsPubKey(csPowKey));

        const CScript cbClScript = BuildTestCoinLockScript(cbClKey, 3100);
        const CScript cbPowScript = BuildTestPoWLockScript(cbPowKey, ch, cbNonce, 470);
        const CScript csClScript = BuildTestCoinLockScript(csClKey, 3100);
        const CScript csPowScript = BuildTestPoWLockScript(csPowKey, ch, csNonce, 470);
        const CScript normalClScript = BuildTestCoinLockScript(normalClKey, 3100);

        // 1. Coinbase containing Coin-Lock -> rejected by CheckTransaction & CheckBlock
        CMutableTransaction mtxCbCl;
        mtxCbCl.vin.emplace_back(COutPoint(), CScript() << 210 << OP_0);
        mtxCbCl.vout.emplace_back(MINER_REGISTRATION_LOCK_AMOUNT, cbClScript);
        const CTransaction txCbCl(mtxCbCl);
        BOOST_REQUIRE(txCbCl.IsCoinBase());
        {
            CValidationState st;
            BOOST_CHECK(!CheckTransaction(txCbCl, st));
            BOOST_CHECK_EQUAL(st.GetRejectReason(), "bad-txns-minerreg-invalid-tx-type");

            CBlock blk;
            blk.nVersion = 12;
            blk.hashPrevBlock = GetRandHash();
            blk.nTime = 1780000100;
            blk.nBits = 0x207fffff;
            blk.vtx.push_back(txCbCl);
            blk.hashMerkleRoot = BlockMerkleRoot(blk);
            CValidationState stBlk;
            BOOST_CHECK(!CheckBlock(blk, stBlk, false, true, false));
            BOOST_CHECK_EQUAL(stBlk.GetRejectReason(), "bad-txns-minerreg-invalid-tx-type");
        }

        // 2. Coinbase containing PoW-Lock -> rejected by CheckTransaction
        CMutableTransaction mtxCbPow;
        mtxCbPow.vin.emplace_back(COutPoint(), CScript() << 210 << OP_0);
        mtxCbPow.vout.emplace_back(0, cbPowScript);
        const CTransaction txCbPow(mtxCbPow);
        BOOST_REQUIRE(txCbPow.IsCoinBase());
        {
            CValidationState st;
            BOOST_CHECK(!CheckTransaction(txCbPow, st));
            BOOST_CHECK_EQUAL(st.GetRejectReason(), "bad-txns-minerreg-invalid-tx-type");
        }

        // 3. Coinstake containing Coin-Lock -> rejected by CheckTransaction & CheckBlock
        CMutableTransaction mtxCsCl;
        mtxCsCl.vin.emplace_back(COutPoint(GetRandHash(), 0));
        mtxCsCl.vout.emplace_back(0, CScript());
        mtxCsCl.vout.emplace_back(MINER_REGISTRATION_LOCK_AMOUNT, csClScript);
        const CTransaction txCsCl(mtxCsCl);
        BOOST_REQUIRE(txCsCl.IsCoinStake());
        {
            CValidationState st;
            BOOST_CHECK(!CheckTransaction(txCsCl, st));
            BOOST_CHECK_EQUAL(st.GetRejectReason(), "bad-txns-minerreg-invalid-tx-type");

            CMutableTransaction emptyCb;
            emptyCb.vin.emplace_back(COutPoint(), CScript() << 210 << OP_0);
            emptyCb.vout.emplace_back(0, CScript());
            CBlock blkPos;
            blkPos.nVersion = 12;
            blkPos.hashPrevBlock = GetRandHash();
            blkPos.nTime = 1780000130;
            blkPos.nBits = 0x207fffff;
            blkPos.vtx.push_back(CTransaction(emptyCb));
            blkPos.vtx.push_back(txCsCl);
            blkPos.hashMerkleRoot = BlockMerkleRoot(blkPos);
            BOOST_REQUIRE(blkPos.IsProofOfStake());
            CValidationState stBlk;
            BOOST_CHECK(!CheckBlock(blkPos, stBlk, false, true, false));
            BOOST_CHECK_EQUAL(stBlk.GetRejectReason(), "bad-txns-minerreg-invalid-tx-type");
        }

        // 4. Coinstake containing PoW-Lock -> rejected by CheckTransaction
        CMutableTransaction mtxCsPow;
        mtxCsPow.vin.emplace_back(COutPoint(GetRandHash(), 0));
        mtxCsPow.vout.emplace_back(0, CScript());
        mtxCsPow.vout.emplace_back(0, csPowScript);
        const CTransaction txCsPow(mtxCsPow);
        BOOST_REQUIRE(txCsPow.IsCoinStake());
        {
            CValidationState st;
            BOOST_CHECK(!CheckTransaction(txCsPow, st));
            BOOST_CHECK_EQUAL(st.GetRejectReason(), "bad-txns-minerreg-invalid-tx-type");
        }

        // 5. ExtractBlockMinerRegEntries / RegisterBlockAdamActivity ignores coinbase & coinstake regs,
        //    while accepting normal non-coinbase/non-coinstake Coin-Lock registrations
        ScopedChainParams testParams(CBaseChainParams::TESTNET);
        LOCK(cs_main);
        CBlockIndex* const pOrigTip = chainActive.Tip();
        BOOST_REQUIRE(pOrigTip != nullptr);
        const uint256 origBestBlock = pcoinsTip->GetBestBlock();
        std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
        const bool fOrigPingInit = g_fAdamStateInitialized;
        std::vector<uint256> vHashes;
        std::vector<CBlockIndex*> vIndices;
        std::vector<COutPoint> vAddedCoins;

        struct RegTestCleanup {
            CBlockIndex* origTip;
            uint256 origBest;
            std::unique_ptr<dip3::CDeterministicMNManager> origM;
            bool origPingInit;
            std::vector<uint256>& hashes;
            std::vector<CBlockIndex*>& indices;
            std::vector<COutPoint>& coins;
            ~RegTestCleanup() {
                g_fAdamStateInitialized = origPingInit;
                BumpAdamStateGen();
                for (const COutPoint& outp : coins) {
                    if (pcoinsTip->HaveCoin(outp)) pcoinsTip->SpendCoin(outp);
                }
                pcoinsTip->SetBestBlock(origBest);
                for (const uint256& h : hashes) {
                    mapBlockIndex.erase(h);
                }
                chainActive.SetTip(origTip);
                for (CBlockIndex* p : indices) delete p;
                deterministicMNManager = std::move(origM);
                InitializeAdamMinerRegCache(true);
            }
        } regCleanup{pOrigTip, origBestBlock, std::move(origMgr), fOrigPingInit, vHashes, vIndices, vAddedCoins};

        deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));
        BumpAdamStateGen();
        InitializeAdamMinerRegCache(true);
        g_fAdamStateInitialized = true;

        CBlockIndex* pPrev = pOrigTip;
        auto pushSynthBlock = [&](const std::vector<CTransaction>& vtxIn) -> CBlockIndex* {
            const int h = pPrev->nHeight + 1;
            CBlock blk;
            blk.nVersion = 12;
            blk.hashPrevBlock = pPrev->GetBlockHash();
            blk.nTime = pPrev->nTime + 30;
            blk.nNonce = static_cast<uint32_t>(h);
            blk.vtx = vtxIn;
            blk.hashMerkleRoot = BlockMerkleRoot(blk);
            const uint256 bh = blk.GetHash();
            vHashes.push_back(bh);
            CBlockIndex* pIdx = new CBlockIndex(blk);
            pIdx->nHeight = h;
            pIdx->pprev = pPrev;
            auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx));
            pIdx->phashBlock = &(ins.first->first);
            pIdx->BuildSkip();
            vIndices.push_back(pIdx);
            chainActive.SetTip(pIdx);
            pcoinsTip->SetBestBlock(bh);
            CValidationState stDip3;
            BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, pIdx, stDip3, *pcoinsTip, false));
            RegisterBlockAdamActivity(blk, h, pcoinsTip);
            pPrev = pIdx;
            return pIdx;
        };

        while (pPrev->nHeight < 205) {
            CMutableTransaction cb;
            cb.vin.emplace_back(COutPoint(), CScript() << (pPrev->nHeight + 1) << OP_0);
            cb.vout.emplace_back(0, CScript());
            pushSynthBlock({CTransaction(cb)});
        }

        // Normal Coin-Lock tx (should be extracted and appear in pool)
        CMutableTransaction mtxNormalCl;
        mtxNormalCl.vin.emplace_back(COutPoint(GetRandHash(), 0));
        mtxNormalCl.vout.emplace_back(MINER_REGISTRATION_LOCK_AMOUNT, normalClScript);
        const CTransaction txNormalCl(mtxNormalCl);
        BOOST_REQUIRE(!txNormalCl.IsCoinBase() && !txNormalCl.IsCoinStake());

        const int hRegTest = pPrev->nHeight + 1;
        const COutPoint outCbCl(txCbCl.GetHash(), 0);
        const COutPoint outCsCl(txCsCl.GetHash(), 1);
        const COutPoint outNormalCl(txNormalCl.GetHash(), 0);
        pcoinsTip->AddCoin(outCbCl, Coin(txCbCl.vout[0], hRegTest, true, false), true);
        pcoinsTip->AddCoin(outCsCl, Coin(txCsCl.vout[1], hRegTest, false, true), true);
        pcoinsTip->AddCoin(outNormalCl, Coin(txNormalCl.vout[0], hRegTest, false, false), true);
        vAddedCoins.push_back(outCbCl);
        vAddedCoins.push_back(outCsCl);
        vAddedCoins.push_back(outNormalCl);

        pushSynthBlock({txCbCl, txCsCl, txNormalCl});

        std::set<CPubKey> clSet;
        std::vector<CPubKey> vPool = GetAdamMinerPool(hRegTest, pcoinsTip, nullptr, &clSet);
        BOOST_CHECK(!clSet.count(cbClKey.GetPubKey()));
        BOOST_CHECK(!clSet.count(csClKey.GetPubKey()));
        BOOST_CHECK(std::find(vPool.begin(), vPool.end(), cbClKey.GetPubKey()) == vPool.end());
        BOOST_CHECK(std::find(vPool.begin(), vPool.end(), csClKey.GetPubKey()) == vPool.end());
        BOOST_CHECK_EQUAL(clSet.count(normalClKey.GetPubKey()), 1U);
    }

    // Düşük #1: VerifyAdamSolution must reject valid solutions with trailing garbage bytes
    {
        ScopedChainParams regtestParams(CBaseChainParams::REGTEST);

        uint256 hashPrevBlock = uint256S("3333333333333333333333333333333333333333333333333333333333333333");
        uint256 hashAdamSeed = uint256S("4444444444444444444444444444444444444444444444444444444444444444");

        std::vector<CPubKey> vMiners;
        CPubKey coordinator;
        BOOST_REQUIRE(SelectAdamNodes(hashAdamSeed, Params().GetConsensus(), vMiners, coordinator));
        BOOST_REQUIRE_GE(vMiners.size(), 1U);

        CPubKey electedMinerPubKey = vMiners[0];
        CKey electedMinerKey;
        for (int i = 0; i < 15; ++i) {
            CKey k = GetAdamDeterministicKey(i);
            if (k.GetPubKey() == electedMinerPubKey) {
                electedMinerKey = k;
                break;
            }
        }
        BOOST_REQUIRE(electedMinerKey.IsValid());
        CBLSSecretKey blsMinerKey = DeriveBLSFromCKey(electedMinerKey);

        uint32_t nNonce = 888;
        CDataStream ssInput(SER_GETHASH, 0);
        ssInput << hashAdamSeed << electedMinerPubKey << nNonce;

        int algo1 = -1, algo2 = -1, algo3 = -1;
        GetAdam3PermutationAlgos(hashPrevBlock, electedMinerPubKey, algo1, algo2, algo3);
        uint256 hash3 = CalculateAdamPuzzleHash(algo3,
            reinterpret_cast<const unsigned char*>(&ssInput[0]),
            reinterpret_cast<const unsigned char*>(&ssInput[0]) + ssInput.size());
        uint256 hash2 = CalculateAdamPuzzleHash(algo2, hash3.begin(), hash3.begin() + 32);
        uint256 puzzleHash = CalculateAdamPuzzleHash(algo1, hash2.begin(), hash2.begin() + 32);

        std::vector<unsigned char> vchSig;
        BOOST_REQUIRE(SignBLSWithECDSAFallback(puzzleHash, electedMinerKey, blsMinerKey, vchSig, GetBLSDomainTag(BLSDomain::ADAM_SOL)));

        CDataStream ssSol(SER_NETWORK, PROTOCOL_VERSION);
        ssSol << nNonce << vchSig;
        std::vector<unsigned char> vchSolution(ssSol.begin(), ssSol.end());

        BOOST_CHECK(HasExactAdamSolutionEncoding(vchSolution));
        BOOST_CHECK(VerifyAdamSolution(hashPrevBlock, hashAdamSeed, electedMinerPubKey, vchSolution, 0x207fffff, 12, 500));

        std::vector<unsigned char> vchTrailing = vchSolution;
        vchTrailing.push_back(0x00);
        BOOST_CHECK(!HasExactAdamSolutionEncoding(vchTrailing));
        BOOST_CHECK(!VerifyAdamSolution(hashPrevBlock, hashAdamSeed, electedMinerPubKey, vchTrailing, 0x207fffff, 12, 500));
    }
}

BOOST_AUTO_TEST_CASE(adam_header_only_reg_cache_no_poison_test)
{
    ScopedChainParams regtestParams(CBaseChainParams::REGTEST);
    LOCK(cs_main);

    CBlockIndex* const pOrigTip = chainActive.Tip();
    BOOST_REQUIRE(pOrigTip != nullptr);
    const uint256 origBestBlock = pcoinsTip->GetBestBlock();
    std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
    const bool fOrigInit = g_fAdamStateInitialized;
    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIndices;

    struct Cleanup {
        CBlockIndex* origTip;
        uint256 origBest;
        std::unique_ptr<dip3::CDeterministicMNManager> origM;
        bool origInit;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& indices;
        ~Cleanup() {
            g_fAdamStateInitialized = origInit;
            BumpAdamStateGen();
            pcoinsTip->SetBestBlock(origBest);
            for (const uint256& h : hashes) {
                mapBlockIndex.erase(h);
            }
            chainActive.SetTip(origTip);
            for (CBlockIndex* p : indices) delete p;
            deterministicMNManager = std::move(origM);
            InitializeAdamMinerRegCache(true);
            llmq::ClearQuorumCache();
        }
    } cleanup{pOrigTip, origBestBlock, std::move(origMgr), fOrigInit, vHashes, vIndices};

    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));
    BumpAdamStateGen();
    InitializeAdamMinerRegCache(true);
    llmq::ClearQuorumCache();
    g_fAdamStateInitialized = true;

    CBlockIndex* pPrev = pOrigTip;
    auto pushConnectedBlock = [&](const std::vector<CTransaction>& extraTxs) -> CBlockIndex* {
        const int h = pPrev->nHeight + 1;
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pPrev->GetBlockHash();
        blk.nTime = pPrev->nTime + 30;
        blk.nNonce = static_cast<uint32_t>(h);
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cb.vout.push_back(CTxOut(0, CScript()));
        blk.vtx.push_back(CTransaction(cb));
        for (const auto& tx : extraTxs) blk.vtx.push_back(tx);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        const uint256 bh = blk.GetHash();
        vHashes.push_back(bh);
        CBlockIndex* pIdx = new CBlockIndex(blk);
        pIdx->nHeight = h;
        pIdx->pprev = pPrev;
        auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx));
        pIdx->phashBlock = &(ins.first->first);
        pIdx->BuildSkip();
        CDiskBlockPos pos;
        WriteBlockToDisk(blk, pos);
        pIdx->nFile = pos.nFile;
        pIdx->nDataPos = pos.nPos;
        pIdx->nStatus |= BLOCK_HAVE_DATA | BLOCK_VALID_TRANSACTIONS;
        vIndices.push_back(pIdx);
        chainActive.SetTip(pIdx);
        pcoinsTip->SetBestBlock(bh);
        CValidationState stDip3;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, pIdx, stDip3, *pcoinsTip, false));
        RegisterBlockAdamActivity(blk, h, pcoinsTip);
        pPrev = pIdx;
        return pIdx;
    };

    while (pPrev->nHeight < 204) {
        pushConnectedBlock({});
    }
    BOOST_REQUIRE_EQUAL(pPrev->nHeight, 204);

    // Prepare block 205 containing a valid Zero-Coin PoW registration
    const int hTarget = 205;
    CKey zeroKey;
    zeroKey.MakeNewKey(true);
    const CPubKey zeroPubKey = zeroKey.GetPubKey();
    const CBLSPubKey zeroBls = DeriveTestBlsPubKey(zeroKey);
    const uint256 ch204 = pPrev->GetBlockHash();
    const uint32_t zNonce = SolveZeroCoinPoWForTest(zeroPubKey, ch204, GetZeroCoinPoWLimit("regtest"), zeroBls);

    static const COutPoint zeroCoinSentinel(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);
    CMutableTransaction mtxZero;
    mtxZero.vin.push_back(CTxIn(zeroCoinSentinel));
    mtxZero.vout.push_back(CTxOut(0, BuildTestPoWLockScript(zeroKey, ch204, zNonce, hTarget + GetZeroCoinRegPeriod(hTarget) + 50)));
    SignZeroCoinTxForTest(mtxZero, zeroKey);

    CBlock blk205;
    blk205.nVersion = 12;
    blk205.hashPrevBlock = ch204;
    blk205.nTime = pPrev->nTime + 30;
    blk205.nNonce = static_cast<uint32_t>(hTarget);
    CMutableTransaction cb205;
    cb205.vin.push_back(CTxIn(COutPoint(), CScript() << hTarget << OP_0));
    cb205.vout.push_back(CTxOut(0, CScript()));
    blk205.vtx.push_back(CTransaction(cb205));
    blk205.vtx.push_back(CTransaction(mtxZero));
    blk205.hashMerkleRoot = BlockMerkleRoot(blk205);
    const uint256 bh205 = blk205.GetHash();

    // 1. Insert header-only CBlockIndex (no BLOCK_HAVE_DATA, not yet connected) and query snapshot.
    // This MUST NOT poison mapBlockRegCache or mapMinerPoolSnapshotCache.
    vHashes.push_back(bh205);
    CBlockIndex* pIdx205 = new CBlockIndex(blk205);
    pIdx205->nHeight = hTarget;
    pIdx205->pprev = pPrev;
    auto ins205 = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx205));
    pIdx205->phashBlock = &(ins205.first->first);
    pIdx205->BuildSkip();
    pIdx205->nStatus |= BLOCK_VALID_TREE;
    vIndices.push_back(pIdx205);

    CAdamMinerPoolSnapshotCPtr snapHeaderOnly = GetAdamMinerPoolSnapshot(hTarget, pcoinsTip, pIdx205);
    BOOST_REQUIRE(snapHeaderOnly != nullptr);
    BOOST_CHECK(std::find(snapHeaderOnly->vPool.begin(), snapHeaderOnly->vPool.end(), zeroPubKey) == snapHeaderOnly->vPool.end());

    // Even if pIdx205 temporarily sits on chainActive without BLOCK_HAVE_DATA, snapshot cache must not lock in an incomplete scan.
    chainActive.SetTip(pIdx205);
    pcoinsTip->SetBestBlock(bh205);
    CValidationState stDip3HeaderOnly;
    BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk205, pIdx205, stDip3HeaderOnly, *pcoinsTip, false));
    CAdamMinerPoolSnapshotCPtr snapHeaderActive = GetAdamMinerPoolSnapshot(hTarget, pcoinsTip, pIdx205);
    BOOST_REQUIRE(snapHeaderActive != nullptr);
    BOOST_CHECK(std::find(snapHeaderActive->vPool.begin(), snapHeaderActive->vPool.end(), zeroPubKey) == snapHeaderActive->vPool.end());

    // 2. Now connect block 205 with disk data and RegisterBlockAdamActivity -> miner must appear immediately.
    CDiskBlockPos pos205;
    WriteBlockToDisk(blk205, pos205);
    pIdx205->nFile = pos205.nFile;
    pIdx205->nDataPos = pos205.nPos;
    pIdx205->nStatus |= BLOCK_HAVE_DATA | BLOCK_VALID_TRANSACTIONS;
    RegisterBlockAdamActivity(blk205, hTarget, pcoinsTip);

    std::vector<CPubKey> poolConnected = GetAdamMinerPool(hTarget, pcoinsTip);
    BOOST_CHECK(std::find(poolConnected.begin(), poolConnected.end(), zeroPubKey) != poolConnected.end());

    CAdamMinerPoolSnapshotCPtr snapConnected = GetAdamMinerPoolSnapshot(hTarget, pcoinsTip, pIdx205);
    BOOST_REQUIRE(snapConnected != nullptr);
    BOOST_CHECK(std::find(snapConnected->vPool.begin(), snapConnected->vPool.end(), zeroPubKey) != snapConnected->vPool.end());
    BOOST_CHECK_EQUAL(snapConnected->nZeroCoinCount, 1U);

    // 3. Flush to LevelDB ("adamregcache_v5") and reload -> Zero-Coin miner must remain present.
    BOOST_CHECK(FlushAdamMinerRegCacheToDisk(bh205));
    InitializeAdamMinerRegCache(false);
    std::vector<CPubKey> poolReloaded = GetAdamMinerPool(hTarget, pcoinsTip);
    BOOST_CHECK(std::find(poolReloaded.begin(), poolReloaded.end(), zeroPubKey) != poolReloaded.end());
}

BOOST_AUTO_TEST_CASE(security_audit_h1_h2_m11_regression_test)
{
    ScopedChainParams regParams(CBaseChainParams::REGTEST);
    static const COutPoint zeroCoinSentinel(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);

    CKey kOwner, kOther;
    kOwner.MakeNewKey(true);
    kOther.MakeNewKey(true);
    const CPubKey pkOwner = kOwner.GetPubKey();
    const CPubKey pkOther = kOther.GetPubKey();
    const CBLSSecretKey blsOwner = DeriveBLSFromCKey(kOwner);
    const CBLSPubKey blsPkOwner(blsOwner);
    CBLSSignature blsPopOwner;
    BOOST_REQUIRE(blsPopOwner.SignPoP(blsOwner));

    const uint256 chHash = uint256S("abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789");
    const int64_t lockHeight = 500;
    const CScript zcScript = BuildTestPoWLockScript(kOwner, chHash, 42, lockHeight, /*fWithV4Bls=*/true);

    // H-1 & H-2: VerifyZeroCoinInputAuth rejects non-null witness, multi-push/oversized scriptSig, missing sig, and wrong key
    {
        CMutableTransaction mtx;
        mtx.vin.emplace_back(zeroCoinSentinel);
        mtx.vout.emplace_back(0, zcScript);
        std::string reason;

        BOOST_CHECK(!VerifyZeroCoinInputAuth(CTransaction(mtx), pkOwner, blsPkOwner, chHash, lockHeight, true, reason));
        BOOST_CHECK_EQUAL(reason, "bad-txns-zerocoin-missing-owner-sig");

        SignZeroCoinTxForTest(mtx, kOther);
        BOOST_CHECK(!VerifyZeroCoinInputAuth(CTransaction(mtx), pkOwner, blsPkOwner, chHash, lockHeight, true, reason));
        BOOST_CHECK_EQUAL(reason, "bad-txns-zerocoin-owner-sig");

        SignZeroCoinTxForTest(mtx, kOwner);
        CMutableTransaction mtxMultiPush = mtx;
        mtxMultiPush.vin[0].scriptSig << OP_TRUE;
        BOOST_CHECK(!VerifyZeroCoinInputAuth(CTransaction(mtxMultiPush), pkOwner, blsPkOwner, chHash, lockHeight, true, reason));
        BOOST_CHECK_EQUAL(reason, "bad-txns-zerocoin-owner-sig");

        CMutableTransaction mtxWit = mtx;
        mtxWit.vin[0].scriptWitness.stack.push_back(std::vector<unsigned char>(32, 0x11));
        BOOST_CHECK(!VerifyZeroCoinInputAuth(CTransaction(mtxWit), pkOwner, blsPkOwner, chHash, lockHeight, true, reason));
        BOOST_CHECK_EQUAL(reason, "bad-txns-zerocoin-witness");

        BOOST_CHECK(VerifyZeroCoinInputAuth(CTransaction(mtx), pkOwner, blsPkOwner, chHash, lockHeight, true, reason));
    }

    // H-2: Pinning prevents another miner pubkey from reusing an already-bound BLS key
    {
        const uint256 h300 = uint256S("0000000000000000000000000000000000000000000000000000000000000300");
        const PinActivePredicate pinPred = [&h300](int nPinH, const uint256& pinHash) {
            return nPinH == 300 && pinHash == h300;
        };
        BOOST_REQUIRE(PinBLSPubKey(pkOwner, blsPkOwner, 300, h300, pinPred));
        BOOST_CHECK(!IsBLSPubKeyPinnedToOther(pkOwner, blsPkOwner, pinPred));
        BOOST_CHECK(IsBLSPubKeyPinnedToOther(pkOther, blsPkOwner, pinPred));
        UnpinBLSPubKeysAtHeight(300, h300);
        BOOST_CHECK(!IsBLSPubKeyPinnedToOther(pkOther, blsPkOwner, pinPred));
    }

    // H-2: Funded Coin-Lock validator also holding a Zero-Coin reg is excluded from zeroCoinKeysOrdered quota
    {
        LOCK(cs_main);
        CBlockIndex* const pOrigTip = chainActive.Tip();
        BOOST_REQUIRE(pOrigTip != nullptr);
        const uint256 origBestBlock = pcoinsTip->GetBestBlock();
        std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
        const bool fOrigInit = g_fAdamStateInitialized;
        std::vector<uint256> vHashes;
        std::vector<CBlockIndex*> vIndices;
        struct Cleanup {
            CBlockIndex* origTip;
            uint256 origBest;
            std::unique_ptr<dip3::CDeterministicMNManager> origM;
            bool origInit;
            std::vector<uint256>& hashes;
            std::vector<CBlockIndex*>& indices;
            ~Cleanup() {
                g_fAdamStateInitialized = origInit;
                BumpAdamStateGen();
                pcoinsTip->SetBestBlock(origBest);
                for (const uint256& h : hashes) mapBlockIndex.erase(h);
                chainActive.SetTip(origTip);
                for (CBlockIndex* p : indices) delete p;
                deterministicMNManager = std::move(origM);
                InitializeAdamMinerRegCache(true);
                llmq::ClearQuorumCache();
            }
        } cleanup{pOrigTip, origBestBlock, std::move(origMgr), fOrigInit, vHashes, vIndices};

        deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));
        BumpAdamStateGen();
        InitializeAdamMinerRegCache(true);
        llmq::ClearQuorumCache();
        g_fAdamStateInitialized = true;

        CCoinsViewCache localCoins(pcoinsTip);
        CBlockIndex* pPrev = pOrigTip;
        auto pushBlock = [&](const std::vector<CTransaction>& extraTxs) -> CBlockIndex* {
            const int h = pPrev->nHeight + 1;
            CBlock blk;
            blk.nVersion = 12;
            blk.hashPrevBlock = pPrev->GetBlockHash();
            blk.nTime = pPrev->nTime + 30;
            blk.nNonce = static_cast<uint32_t>(h);
            CMutableTransaction cb;
            cb.vin.emplace_back(COutPoint(), CScript() << h << OP_0);
            cb.vout.emplace_back(0, CScript());
            blk.vtx.push_back(CTransaction(cb));
            for (const auto& tx : extraTxs) blk.vtx.push_back(tx);
            blk.hashMerkleRoot = BlockMerkleRoot(blk);
            vHashes.push_back(blk.GetHash());
            CBlockIndex* idx = new CBlockIndex(blk);
            idx->nHeight = h;
            idx->pprev = pPrev;
            auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), idx));
            idx->phashBlock = &(ins.first->first);
            idx->BuildSkip();
            idx->nStatus |= BLOCK_HAVE_DATA | BLOCK_VALID_TRANSACTIONS | BLOCK_VALID_TREE;
            vIndices.push_back(idx);
            chainActive.SetTip(idx);
            localCoins.SetBestBlock(vHashes.back());
            CValidationState stDip3;
            BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, idx, stDip3, localCoins, false));
            RegisterBlockAdamActivity(blk, h, &localCoins);
            pPrev = idx;
            return idx;
        };

        CKey kFunded, kFree;
        kFunded.MakeNewKey(true);
        kFree.MakeNewKey(true);
        const CPubKey pkFunded = kFunded.GetPubKey();
        const CPubKey pkFree = kFree.GetPubKey();
        const CBLSPubKey blsFunded = DeriveTestBlsPubKey(kFunded);
        const CBLSPubKey blsFree = DeriveTestBlsPubKey(kFree);

        CMutableTransaction mtxCl;
        mtxCl.vin.emplace_back(COutPoint(uint256S("aa"), 0));
        mtxCl.vout.emplace_back(MINER_REGISTRATION_LOCK_AMOUNT, BuildTestCoinLockScript(kFunded, pOrigTip->nHeight + 4000));
        const CTransaction txCl(mtxCl);
        CBlockIndex* idxCl = pushBlock({txCl});
        localCoins.AddCoin(COutPoint(txCl.GetHash(), 0), Coin(txCl.vout[0], idxCl->nHeight, false, false), false);

        for (int i = 0; i < ADAM_COIN_LOCK_MIN_INPUT_DEPTH + 1; ++i) {
            pushBlock({});
        }

        const uint256 zcTarget = GetZeroCoinPoWLimit(Params().NetworkIDString());
        const uint256 ch1 = pPrev->GetBlockHash();
        const uint32_t nonceFunded = SolveZeroCoinPoWForTest(pkFunded, ch1, zcTarget, blsFunded);
        CMutableTransaction mtxZcFunded;
        mtxZcFunded.vin.emplace_back(zeroCoinSentinel);
        mtxZcFunded.vout.emplace_back(0, BuildTestPoWLockScript(kFunded, ch1, nonceFunded, pPrev->nHeight + 250));
        SignZeroCoinTxForTest(mtxZcFunded, kFunded);
        pushBlock({CTransaction(mtxZcFunded)});

        const uint256 ch2 = pPrev->GetBlockHash();
        const uint32_t nonceFree = SolveZeroCoinPoWForTest(pkFree, ch2, zcTarget, blsFree);
        CMutableTransaction mtxZcFree;
        mtxZcFree.vin.emplace_back(zeroCoinSentinel);
        mtxZcFree.vout.emplace_back(0, BuildTestPoWLockScript(kFree, ch2, nonceFree, pPrev->nHeight + 250));
        SignZeroCoinTxForTest(mtxZcFree, kFree);
        CBlockIndex* idxTip = pushBlock({CTransaction(mtxZcFree)});

        std::set<CPubKey> coinLockKeysOut;
        size_t nZeroCount = 0;
        const std::vector<CPubKey> pool = GetAdamMinerPool(
            idxTip->nHeight, &localCoins, nullptr, &coinLockKeysOut,
            nullptr, nullptr, nullptr, nullptr, nullptr, &nZeroCount, idxTip);
        BOOST_CHECK_EQUAL(coinLockKeysOut.count(pkFunded), 1U);
        BOOST_CHECK_EQUAL(nZeroCount, 1U);
        BOOST_CHECK(std::find(pool.begin(), pool.end(), pkFree) != pool.end());
    }

    // M-11: DecodeMinimalNonNegativeLockTime rejects non-minimal pushes and accepts canonical OP_0 / OP_1 / OP_16
    {
        const std::vector<unsigned char> chVec(chHash.begin(), chHash.end());
        const std::vector<unsigned char> nonce4(4, 0x05);
        const CKeyID pkId = pkOwner.GetID();
        CPubKey outPk;
        int64_t outLock = -1;
        CKeyID outId;
        std::vector<unsigned char> outNonce;
        uint256 outCh;

        for (int64_t canonicalLock : {int64_t(0), int64_t(1), int64_t(16)}) {
            const CScript clScript = CScript() << ToByteVector(pkOwner) << OP_DROP
                                               << canonicalLock << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                               << OP_DUP << OP_HASH160 << ToByteVector(pkId) << OP_EQUALVERIFY << OP_CHECKSIG;
            BOOST_CHECK(MatchCoinLockRegistration(clScript, outPk, outLock, outId));
            BOOST_CHECK_EQUAL(outLock, canonicalLock);

            const CScript powScript = CScript() << nonce4 << chVec << ToByteVector(pkOwner)
                                                << OP_DROP << OP_DROP << OP_DROP
                                                << canonicalLock << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                                << OP_DUP << OP_HASH160 << ToByteVector(pkId) << OP_EQUALVERIFY << OP_CHECKSIG;
            BOOST_CHECK(MatchPoWLockRegistration(powScript, outNonce, outCh, outPk, outLock, outId));
            BOOST_CHECK_EQUAL(outLock, canonicalLock);

            const CScript polScript = CScript() << canonicalLock << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                                << OP_DUP << OP_HASH160 << ToByteVector(pkId) << OP_EQUALVERIFY << OP_CHECKSIG;
            BOOST_CHECK(MatchPoLTimelockScript(polScript, outLock, outId));
            BOOST_CHECK_EQUAL(outLock, canonicalLock);
        }

        const CScript nonMinCl = CScript() << ToByteVector(pkOwner) << OP_DROP
                                           << CScriptNum(1) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                           << OP_DUP << OP_HASH160 << ToByteVector(pkId) << OP_EQUALVERIFY << OP_CHECKSIG;
        BOOST_CHECK(!MatchCoinLockRegistration(nonMinCl, outPk, outLock, outId));

        const CScript negPoW = CScript() << nonce4 << chVec << ToByteVector(pkOwner)
                                         << OP_DROP << OP_DROP << OP_DROP
                                         << CScriptNum(-1) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                         << OP_DUP << OP_HASH160 << ToByteVector(pkId) << OP_EQUALVERIFY << OP_CHECKSIG;
        BOOST_CHECK(!MatchPoWLockRegistration(negPoW, outNonce, outCh, outPk, outLock, outId));

        const std::vector<unsigned char> paddedOne = {0x01, 0x00};
        const CScript paddedPol = CScript() << paddedOne << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                                            << OP_DUP << OP_HASH160 << ToByteVector(pkId) << OP_EQUALVERIFY << OP_CHECKSIG;
        BOOST_CHECK(!MatchPoLTimelockScript(paddedPol, outLock, outId));
    }
}

BOOST_AUTO_TEST_CASE(pos_best_kernel_score_and_coord_auction_test)
{
    // 1. IsBetterPoSKernelScore exact 320-bit comparison, ordering, overflow safety & tie-breakers
    {
        COutPoint outA(uint256S("0101010101010101010101010101010101010101010101010101010101010101"), 0);
        COutPoint outB(uint256S("0202020202020202020202020202020202020202020202020202020202020202"), 0);
        COutPoint outC(uint256S("0303030303030303030303030303030303030303030303030303030303030303"), 0);

        // 1a. Earlier nTime strictly beats later nTime even with huge hash & tiny weight
        CPoSKernelScore earlyWeak{1780000015, ~UINT256_ZERO, 1 * COIN, outB};
        CPoSKernelScore lateStrong{1780000030, uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 1000000 * COIN, outA};
        BOOST_CHECK(IsBetterPoSKernelScore(earlyWeak, lateStrong));
        BOOST_CHECK(!IsBetterPoSKernelScore(lateStrong, earlyWeak));

        // 1b. Same nTime: exact 320-bit cross-multiplication with near-max uint256 x 200M KRISTA (no overflow)
        const uint256 hugeHashA = uint256S("fffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff0");
        const uint256 hugeHashB = uint256S("ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff");
        const CAmount bigWeightA = 199999999 * COIN;
        const CAmount bigWeightB = 200000000 * COIN;
        // hugeHashA / bigWeightA > hugeHashB / bigWeightB? Check exact values:
        // (2^256 - 16) * 200M vs (2^256 - 1) * (200M - 1) -> LHS has +2^256 - 16*200M + (200M - 1) > RHS,
        // so B has strictly smaller normalized score!
        CPoSKernelScore ovfA{1780000030, hugeHashA, bigWeightA, outA};
        CPoSKernelScore ovfB{1780000030, hugeHashB, bigWeightB, outB};
        BOOST_CHECK(IsBetterPoSKernelScore(ovfB, ovfA));
        BOOST_CHECK(!IsBetterPoSKernelScore(ovfA, ovfB));

        // 1c. Irreflexive, asymmetric, transitive tie-breaking when H/w ratios are identical
        CPoSKernelScore eqA{1780000030, uint256S("000000000000000000000000000000000000000000000000000000000000000a"), 1 * COIN, outC};
        CPoSKernelScore eqB{1780000030, uint256S("0000000000000000000000000000000000000000000000000000000000000014"), 2 * COIN, outB};
        CPoSKernelScore eqC{1780000030, uint256S("000000000000000000000000000000000000000000000000000000000000001e"), 3 * COIN, outA};
        BOOST_CHECK(!IsBetterPoSKernelScore(eqA, eqA));
        BOOST_CHECK(IsBetterPoSKernelScore(eqA, eqB));
        BOOST_CHECK(IsBetterPoSKernelScore(eqB, eqC));
        BOOST_CHECK(IsBetterPoSKernelScore(eqA, eqC));

        // 1d. Invalid weight handling
        CPoSKernelScore invalidZero{1780000030, uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0, outA};
        BOOST_CHECK(IsBetterPoSKernelScore(earlyWeak, invalidZero));
        BOOST_CHECK(!IsBetterPoSKernelScore(invalidZero, earlyWeak));
        BOOST_CHECK(!IsBetterPoSKernelScore(invalidZero, invalidZero));
    }

    // 2. Monte Carlo fairness test (10,000 rounds): verify proportional win shares & split invariance
    {
        uint64_t rng = 0x9e3779b97f4a7c15ULL;
        auto nextU256 = [&]() -> uint256 {
            uint256 h;
            for (int w = 0; w < 4; ++w) {
                uint64_t z = (rng += 0x9e3779b97f4a7c15ULL);
                z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ULL;
                z = (z ^ (z >> 27)) * 0x94d049bb133111ebULL;
                z ^= (z >> 31);
                std::memcpy(h.begin() + w * 8, &z, 8);
            }
            return h;
        };

        // Group weights: A=1x (1/25=4%), B=4x (4/25=16%), C=10x single (10/25=40%), D=10x1x split (10/25=40%)
        // Sample uniform 256-bit hashes filtered by realistic PoS unit target (p_unit = 1/500 = 0.2%) matching CheckStakeKernelTarget
        constexpr int N_WINS = 10000;
        int wins[4] = {0, 0, 0, 0};
        const uint64_t mults[13] = {1, 4, 10, 1, 1, 1, 1, 1, 1, 1, 1, 1, 1};
        const CAmount weights[13] = {
            1 * COIN,   // idx 0 -> Group A
            4 * COIN,   // idx 1 -> Group B
            10 * COIN,  // idx 2 -> Group C (single consolidated UTXO)
            1 * COIN, 1 * COIN, 1 * COIN, 1 * COIN, 1 * COIN,
            1 * COIN, 1 * COIN, 1 * COIN, 1 * COIN, 1 * COIN // idx 3..12 -> Group D (10 split UTXOs)
        };
        const arith_uint256 unitTarget = UintToArith256(~UINT256_ZERO) / 500;
        std::vector<COutPoint> prevouts;
        prevouts.reserve(13);
        for (int i = 0; i < 13; ++i) {
            prevouts.emplace_back(uint256S("0100000000000000000000000000000000000000000000000000000000000000"), static_cast<uint32_t>(i));
        }

        int nWonBlocks = 0;
        while (nWonBlocks < N_WINS) {
            CPoSKernelScore bestScore;
            int bestIdx = -1;
            for (int i = 0; i < 13; ++i) {
                const uint256 h = nextU256();
                if (UintToArith256(h) < unitTarget * mults[i]) {
                    CPoSKernelScore cand{1780000030, h, weights[i], prevouts[i]};
                    if (bestIdx < 0 || IsBetterPoSKernelScore(cand, bestScore)) {
                        bestScore = cand;
                        bestIdx = i;
                    }
                }
            }
            if (bestIdx >= 0) {
                const int group = (bestIdx == 0) ? 0 : ((bestIdx == 1) ? 1 : ((bestIdx == 2) ? 2 : 3));
                ++wins[group];
                ++nWonBlocks;
            }
        }

        const double fracA = static_cast<double>(wins[0]) / N_WINS; // expected ~0.04
        const double fracB = static_cast<double>(wins[1]) / N_WINS; // expected ~0.16
        const double fracC = static_cast<double>(wins[2]) / N_WINS; // expected ~0.40
        const double fracD = static_cast<double>(wins[3]) / N_WINS; // expected ~0.40
        BOOST_CHECK_SMALL(fracA - 0.04, 0.025);
        BOOST_CHECK_SMALL(fracB - 0.16, 0.025);
        BOOST_CHECK_SMALL(fracC - 0.40, 0.025);
        BOOST_CHECK_SMALL(fracD - 0.40, 0.025);
        BOOST_CHECK_SMALL(fracC - fracD, 0.025);
    }

    // 3. Kernel helper equivalence + Unified Coordinator PoS Auction end-to-end tests
    ScopedChainParams regParams(CBaseChainParams::REGTEST);
    CBlockIndex* const pOrigTip = WITH_LOCK(cs_main, return chainActive.Tip());
    BOOST_REQUIRE(pOrigTip != nullptr);
    const uint256 origBestBlock = WITH_LOCK(cs_main, return pcoinsTip->GetBestBlock());
    std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
    std::unique_ptr<rewardledger::CRewardLedgerManager> origRewardMgr = std::move(rewardLedgerManager);
    const bool fOrigPingInit = g_fAdamStateInitialized;
    std::vector<uint256> vCreatedHashes;
    std::vector<CBlockIndex*> vCreatedIndices;
    std::vector<COutPoint> vAddedCoins;

    struct AuctionTestCleanup {
        CBlockIndex* origTip;
        uint256 origBest;
        std::unique_ptr<dip3::CDeterministicMNManager> origM;
        std::unique_ptr<rewardledger::CRewardLedgerManager> origR;
        bool origPingInit;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& indices;
        std::vector<COutPoint>& coins;
        ~AuctionTestCleanup() {
            SetPoSCoordAuctionWindowOverrideForTest(-1);
            ResetPoSCoordAuctionForTest();
            {
                LOCK(cs_pos_coord_sigs);
                mapPoSCoordSigs.clear();
                mapSeenPoSCoordReqs.clear();
            }
            {
                LOCK(cs_main);
                g_fAdamStateInitialized = origPingInit;
                BumpAdamStateGen();
                for (const COutPoint& outp : coins) {
                    if (pcoinsTip->HaveCoin(outp)) pcoinsTip->SpendCoin(outp);
                }
                pcoinsTip->SetBestBlock(origBest);
                for (const uint256& h : hashes) {
                    mapBlockIndex.erase(h);
                    LOCK(cs_recent_vrf_proofs);
                    mapRecentVRFProofs.erase(h);
                }
                chainActive.SetTip(origTip);
                for (CBlockIndex* p : indices) delete p;
                rewardLedgerManager = std::move(origR);
                deterministicMNManager = std::move(origM);
                InitializeAdamMinerRegCache(true);
                llmq::ClearQuorumCache();
                boost::system::error_code ec;
                fs::remove(GetBlockPosFilename(CDiskBlockPos(99, 0), "blk"), ec);
            }
        }
    } auctionCleanup{pOrigTip, origBestBlock, std::move(origMgr), std::move(origRewardMgr), fOrigPingInit, vCreatedHashes, vCreatedIndices, vAddedCoins};

    SetPoSCoordAuctionWindowOverrideForTest(500);
    ResetPoSCoordAuctionForTest();
    BOOST_CHECK_EQUAL(GetPoSCoordAuctionWindowMs(), 500);

    std::vector<CKey> vBootKeys(20);
    std::map<CPubKey, CKey> mapBootKeys;
    for (int i = 0; i < 20; ++i) {
        vBootKeys[i] = GetAdamDeterministicKey(i);
        mapBootKeys[vBootKeys[i].GetPubKey()] = vBootKeys[i];
    }
    auto findBootKey = [&](const CPubKey& pk) -> CKey {
        auto it = mapBootKeys.find(pk);
        return (it != mapBootKeys.end()) ? it->second : CKey();
    };

    const int64_t nowMsAligned = ((GetTimeMillis() / 15000) * 15000);
    const int64_t nowSec = nowMsAligned / 1000;
    const int64_t baseTime = nowSec - 210 * 30;
    // 0x1d1fffff * (100 KRISTA / 100 sat) < 2^255.6: ~74.5% pass rate per coin without 256-bit wraparound
    const unsigned int nEasypoSBits = 0x1d1fffff;

    CBlockIndex* pIdx200 = nullptr;
    llmq::CQuorumSignature qsig200;
    CKey stakerKeyA, stakerKeyB, stakerKeyC;
    stakerKeyA.MakeNewKey(true);
    stakerKeyB.MakeNewKey(true);
    stakerKeyC.MakeNewKey(true);
    CBasicKeyStore stakerStore;
    stakerStore.AddKey(stakerKeyA);
    stakerStore.AddKey(stakerKeyB);
    stakerStore.AddKey(stakerKeyC);

    struct DraftBundle {
        CBlock block;
        CPoSKernelScore score;
        uint256 reqHash;
    };
    std::vector<DraftBundle> vSortedDrafts;
    std::vector<DraftBundle> vFutureDrafts;
    CPubKey expectedCoord201;
    CKey coordKey201;
    CBLSSecretKey coordBls201;
    uint256 adamSeed201;

    {
        LOCK(cs_main);
        deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));
        rewardLedgerManager.reset(new rewardledger::CRewardLedgerManager(1 << 20, true, true));
        InitializeAdamMinerRegCache(true);
        llmq::ClearQuorumCache();
        g_fAdamStateInitialized = true;

        CBlockIndex* pPrev = pOrigTip;
        unsigned int nextDiskPos = 0;
        const Consensus::Params& consensus = Params().GetConsensus();

        auto connectSynth = [&](const CBlock& blk, int h) -> CBlockIndex* {
            const uint256 blkHash = blk.GetHash();
            vCreatedHashes.push_back(blkHash);
            {
                LOCK(cs_recent_vrf_proofs);
                mapRecentVRFProofs[blkHash] = blk.vAdamVRFProof;
            }
            CBlockIndex* pIdx = new CBlockIndex(blk);
            pIdx->nHeight = h;
            pIdx->pprev = pPrev;
            auto ins = mapBlockIndex.insert(std::make_pair(blkHash, pIdx));
            pIdx->phashBlock = &(ins.first->first);
            pIdx->BuildSkip();
            pIdx->SetNewStakeModifier(blkHash);
            CDiskBlockPos pos(99, nextDiskPos);
            BOOST_REQUIRE(WriteBlockToDisk(blk, pos));
            nextDiskPos = pos.nPos + ::GetSerializeSize(blk, SER_DISK, CLIENT_VERSION);
            pIdx->nFile = pos.nFile;
            pIdx->nDataPos = pos.nPos;
            pIdx->nStatus |= BLOCK_HAVE_DATA;
            vCreatedIndices.push_back(pIdx);
            chainActive.SetTip(pIdx);
            CValidationState stDip3;
            BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, pIdx, stDip3, *pcoinsTip, false));
            if (rewardledger::IsRewardLedgerActive(h) && rewardLedgerManager) {
                CModelDBlockAccounting acct;
                std::string strLedgerErr;
                BOOST_REQUIRE_MESSAGE(
                    ComputeBlockRewardLedgerAccounting(blk, h, pPrev, pcoinsTip, acct, rewardLedgerManager.get(), true, &strLedgerErr),
                    strLedgerErr);
                rewardledger::CRewardLedgerDiff diff;
                const uint256 prevLedgerHash = (pPrev && pPrev->phashBlock && rewardledger::IsRewardLedgerActive(h - 1))
                    ? pPrev->GetBlockHash()
                    : uint256();
                BOOST_REQUIRE_MESSAGE(
                    rewardLedgerManager->PrepareBlock(blkHash, prevLedgerHash, h, acct.vCreditedPayments, acct.flushes, diff, &strLedgerErr),
                    strLedgerErr);
                BOOST_REQUIRE(rewardLedgerManager->CommitBlock(diff, false, false));
            }
            RegisterBlockAdamActivity(blk, h, pcoinsTip, false);
            pcoinsTip->SetBestBlock(blkHash);
            pPrev = pIdx;
            return pIdx;
        };

        auto solveRegtestAdam = [&](const uint256& seed, const uint256& prevHash, size_t minerIdx, const CKey& minerKey) -> std::vector<unsigned char> {
            const CPubKey minerPk = minerKey.GetPubKey();
            int algo1 = 0, algo2 = 0, algo3 = 0;
            GetAdam3PermutationAlgos(prevHash, minerPk, algo1, algo2, algo3);

            std::vector<unsigned char> buf(70, 0);
            std::memcpy(buf.data(), seed.begin(), 32);
            buf[32] = 33;
            std::memcpy(buf.data() + 33, minerPk.begin(), 33);
            const uint32_t bestNonce = 0;
            WriteLE32(buf.data() + 66, bestNonce);

            uint256 h3 = CalculateAdamPuzzleHash(algo3, buf.data(), buf.data() + 70);
            uint256 m1 = ArithToUint256(UintToArith256(h3) * (minerIdx + 1));
            uint256 h2 = CalculateAdamPuzzleHash(algo2, m1.begin(), m1.begin() + 32);
            uint256 m2 = ArithToUint256(UintToArith256(h2) * (minerIdx + 1));
            uint256 bestPuzzleHash = CalculateAdamPuzzleHash(algo1, m2.begin(), m2.begin() + 32);

            CBLSSecretKey blsSk = DeriveBLSFromCKey(minerKey);
            std::vector<unsigned char> vchSig;
            BOOST_REQUIRE(SignBLSWithECDSAFallback(bestPuzzleHash, minerKey, blsSk, vchSig, GetBLSDomainTag(BLSDomain::ADAM_SOL)));
            CDataStream ssSol(SER_NETWORK, PROTOCOL_VERSION);
            ssSol << bestNonce << vchSig;
            return std::vector<unsigned char>(ssSol.begin(), ssSol.end());
        };

        for (int h = 1; h <= 199; ++h) {
            CBlock blk;
            blk.nVersion = 7;
            blk.hashPrevBlock = pPrev->GetBlockHash();
            blk.nTime = static_cast<unsigned int>(baseTime + h * 30);
            blk.nBits = nEasypoSBits;
            blk.nNonce = static_cast<uint32_t>(h);
            const CPubKey& minerPk = vBootKeys[(h - 1) % 8].GetPubKey();
            CMutableTransaction cb;
            cb.vin.resize(1);
            cb.vin[0].scriptSig = CScript() << h << OP_0;
            cb.vout.resize(1);
            cb.vout[0].scriptPubKey = CScript() << ToByteVector(minerPk) << OP_CHECKSIG;
            cb.vout[0].nValue = 0;
            FillBlockPayee(cb, pPrev, false);
            blk.vtx.push_back(cb);
            blk.hashMerkleRoot = BlockMerkleRoot(blk);
            connectSynth(blk, h);
        }

        // Height 200 (UPGRADE_MODELD activation block with LLMQ sig for #201 receipt)
        {
            const uint256 seed200 = GetAdamSeed(pPrev);
            std::vector<CPubKey> vExp200;
            CPubKey coord200;
            BOOST_REQUIRE(SelectAdamNodes(seed200, consensus, vExp200, coord200, 200, pcoinsTip));
            CKey ck200 = findBootKey(coord200);
            CBLSSecretKey bls200 = DeriveBLSFromCKey(ck200);
            const llmq::CQuorum q200 = llmq::GetActiveQuorum(200, pPrev, pcoinsTip);
            const size_t qThresh200 = llmq::GetQuorumThreshold(q200.members.size());

            CBlock blk200;
            blk200.nVersion = 12;
            blk200.hashPrevBlock = pPrev->GetBlockHash();
            blk200.nTime = static_cast<unsigned int>(baseTime + 200 * 30);
            blk200.nBits = nEasypoSBits;
            blk200.nNonce = 200;
            blk200.vAdamMiners = vExp200;
            blk200.vAdamSolutions.resize(vExp200.size());
            std::vector<CPubKey> vValid200;
            for (size_t i = 0; i < 5; ++i) {
                CKey mk = findBootKey(vExp200[i]);
                blk200.vAdamSolutions[i] = solveRegtestAdam(seed200, blk200.hashPrevBlock, i, mk);
                vValid200.push_back(vExp200[i]);
            }
            CMutableTransaction cb200;
            cb200.vin.resize(1);
            cb200.vin[0].scriptSig = CScript() << 200 << OP_0;
            cb200.vout.resize(1);
            cb200.vout[0].scriptPubKey = GetScriptForDestination(coord200.GetID());
            cb200.vout[0].nValue = 0;
            FillBlockPayee(cb200, pPrev, false, &vValid200, &coord200);
            blk200.vtx.push_back(cb200);
            blk200.hashMerkleRoot = BlockMerkleRoot(blk200);
            BOOST_REQUIRE(SignBLSWithECDSAFallback(seed200, ck200, bls200, blk200.vAdamVRFProof, GetBLSDomainTag(BLSDomain::ADAM_VRF)));
            BOOST_REQUIRE(SignBLSWithECDSAFallback(blk200.GetHash(), ck200, bls200, blk200.vAdamCoordinatorSig, GetBLSDomainTag(BLSDomain::ADAM_COORD)));

            const uint256 h200 = blk200.GetHash();
            std::vector<std::pair<COutPoint, std::vector<unsigned char>>> vShares200;
            for (size_t i = 0; i < qThresh200; ++i) {
                CKey mk = findBootKey(q200.members[i].pubKeyMasternode);
                CBLSSecretKey mb = DeriveBLSFromCKey(mk);
                std::vector<unsigned char> msig;
                BOOST_REQUIRE(SignBLSWithECDSAFallback(h200, mk, mb, msig, GetBLSDomainTag(BLSDomain::LLMQ_BLOCK)));
                vShares200.emplace_back(q200.members[i].collateralOutpoint, std::move(msig));
            }
            BOOST_REQUIRE(llmq::BuildCompactQuorumSignature(h200, q200, vShares200, qsig200, pPrev, BLSDomain::LLMQ_BLOCK, 200));
            CDataStream ssQ(SER_NETWORK, PROTOCOL_VERSION);
            ssQ << qsig200;
            blk200.vQuorumSig.assign(ssQ.begin(), ssQ.end());

            pIdx200 = connectSynth(blk200, 200);
        }
        BOOST_REQUIRE(pIdx200 != nullptr);

        // Prepare height #201 shared ADAM state & 3 spendable P2PKH UTXOs
        adamSeed201 = GetAdamSeed(pIdx200);
        std::vector<CPubKey> vExp201;
        BOOST_REQUIRE(SelectAdamNodes(adamSeed201, consensus, vExp201, expectedCoord201, 201, pcoinsTip));
        coordKey201 = findBootKey(expectedCoord201);
        BOOST_REQUIRE(coordKey201.IsValid());
        coordBls201 = DeriveBLSFromCKey(coordKey201);

        std::vector<std::vector<unsigned char>> vSols201(vExp201.size());
        std::vector<CPubKey> vSolved201;
        for (size_t i = 0; i < 5; ++i) {
            CKey mk = findBootKey(vExp201[i]);
            vSols201[i] = solveRegtestAdam(adamSeed201, pIdx200->GetBlockHash(), i, mk);
            vSolved201.push_back(vExp201[i]);
        }

        const CKey keys[4] = {stakerKeyA, stakerKeyB, stakerKeyC, stakerKeyA};
        const CAmount amts[4] = {100 * COIN, 100 * COIN, 100 * COIN, 100 * COIN};
        const uint32_t targetTimes[4] = {
            static_cast<uint32_t>(nowSec),
            static_cast<uint32_t>(nowSec),
            static_cast<uint32_t>(nowSec),
            static_cast<uint32_t>(nowSec + 1)
        };
        std::vector<COutPoint> vStakeOuts;
        for (int i = 0; i < 4; ++i) {
            const CScript spk = GetScriptForDestination(keys[i].GetPubKey().GetID());
            const uint256 modV2 = ComputeStakeModifierV2ForKernel(pIdx200);
            const uint32_t testTime = targetTimes[i];
            COutPoint op;
            bool foundPassingCoin = false;
            for (int attempt = 0; attempt < 128; ++attempt) {
                op = COutPoint(GetRandHash(), 0);
                pcoinsTip->AddCoin(op, Coin(CTxOut(amts[i], spk), 10, false, false), true);
                std::unique_ptr<CStakeInput> sIn(new CPivStake());
                BOOST_REQUIRE(sIn->InitFromTxIn(CTxIn(op), pIdx200, pcoinsTip));
                CStakeKernel sk(pIdx200, sIn.get(), nEasypoSBits, testTime, pcoinsTip);
                const uint256 fastHash = ComputeStakeKernelHash(
                    modV2,
                    static_cast<int>(sIn->GetIndexFrom()->nTime),
                    op,
                    static_cast<int>(testTime));
                BOOST_CHECK_EQUAL(fastHash.GetHex(), sk.GetHash().GetHex());
                BOOST_CHECK_EQUAL(sk.GetStakeValue(), amts[i]);
                const bool fastPass = CheckStakeKernelTarget(fastHash, nEasypoSBits, sk.GetStakeValue(), 201);
                BOOST_CHECK_EQUAL(fastPass, sk.CheckKernelHash(true));
                if (fastPass) {
                    foundPassingCoin = true;
                    break;
                }
                pcoinsTip->SpendCoin(op);
            }
            BOOST_REQUIRE(foundPassingCoin);
            vAddedCoins.push_back(op);
            vStakeOuts.push_back(op);
        }

        auto buildValidPoSDraft = [&](int idx, uint32_t nBlkTime) -> DraftBundle {
            const CScript spk = GetScriptForDestination(keys[idx].GetPubKey().GetID());
            CMutableTransaction cb;
            cb.vin.emplace_back(COutPoint(), CScript() << 201 << OP_0);
            cb.vout.emplace_back(0, CScript());

            CMutableTransaction cs;
            cs.vin.emplace_back(vStakeOuts[idx]);
            cs.vout.emplace_back(0, CScript());
            cs.vout.emplace_back(amts[idx] + CMasternode::GetBlockValue(201), spk);
            FillBlockPayee(cs, pIdx200, true, &vSolved201, &expectedCoord201, &qsig200);
            BOOST_REQUIRE(SignSignature(stakerStore, spk, cs, 0, amts[idx], SIGHASH_ALL));

            CBlock blk;
            blk.nVersion = 12;
            blk.hashPrevBlock = pIdx200->GetBlockHash();
            blk.nTime = nBlkTime;
            blk.nBits = nEasypoSBits;
            blk.nNonce = 0;
            blk.vAdamMiners = vExp201;
            blk.vAdamSolutions = vSols201;
            blk.vtx.push_back(CTransaction(cb));
            blk.vtx.push_back(CTransaction(cs));
            blk.hashMerkleRoot = BlockMerkleRoot(blk);

            DraftBundle out;
            out.block = blk;
            out.reqHash = ComputePoSCoordRequestHash(blk, expectedCoord201);
            BOOST_REQUIRE(ComputeBlockPoSKernelScore(blk, pIdx200, pcoinsTip, out.score));
            return out;
        };

        for (int i = 0; i < 3; ++i) {
            vSortedDrafts.push_back(buildValidPoSDraft(i, static_cast<uint32_t>(nowSec)));
        }
        std::sort(vSortedDrafts.begin(), vSortedDrafts.end(),
            [](const DraftBundle& a, const DraftBundle& b) {
                return IsBetterPoSKernelScore(a.score, b.score);
            });
        // Assert deterministic strict ordering across our 3 distinct drafts
        BOOST_REQUIRE(IsBetterPoSKernelScore(vSortedDrafts[0].score, vSortedDrafts[1].score));
        BOOST_REQUIRE(IsBetterPoSKernelScore(vSortedDrafts[1].score, vSortedDrafts[2].score));

        vFutureDrafts.push_back(buildValidPoSDraft(3, static_cast<uint32_t>(nowSec + 1)));
    } // Releases cs_main cleanly!

    const DraftBundle& strong = vSortedDrafts[0];
    const DraftBundle& mid    = vSortedDrafts[1];
    const DraftBundle& weak   = vSortedDrafts[2];

    // 3a. Remote-vs-Remote: weak arrives first, strong second, mid third; only strong wins after deadline
    {
        ResetPoSCoordAuctionForTest();
        {
            LOCK(cs_pos_coord_sigs);
            mapPoSCoordSigs.clear();
        }
        BOOST_CHECK(SubmitPoSCoordAuctionCandidate(weak.block, weak.reqHash, expectedCoord201, adamSeed201, 201, coordKey201, coordBls201, false, weak.score, false, nowMsAligned));
        BOOST_CHECK(SubmitPoSCoordAuctionCandidate(strong.block, strong.reqHash, expectedCoord201, adamSeed201, 201, coordKey201, coordBls201, false, strong.score, false, nowMsAligned + 100));
        BOOST_CHECK(SubmitPoSCoordAuctionCandidate(mid.block, mid.reqHash, expectedCoord201, adamSeed201, 201, coordKey201, coordBls201, false, mid.score, false, nowMsAligned + 200));

        // Before 500ms deadline: nothing signed yet
        BOOST_CHECK_EQUAL(FlushExpiredPoSCoordAuctions(nowMsAligned + 400), 0U);
        BOOST_CHECK(HasOpenPoSCoordAuction(pIdx200->GetBlockHash(), expectedCoord201));
        {
            LOCK(cs_pos_coord_sigs);
            BOOST_CHECK(mapPoSCoordSigs.empty());
        }

        // After deadline: ONLY strong is signed and cached
        BOOST_CHECK_EQUAL(FlushExpiredPoSCoordAuctions(nowMsAligned + 600), 1U);
        BOOST_CHECK(!HasOpenPoSCoordAuction(pIdx200->GetBlockHash(), expectedCoord201));
        {
            LOCK(cs_pos_coord_sigs);
            BOOST_CHECK_EQUAL(mapPoSCoordSigs.size(), 1U);
            auto itWin = mapPoSCoordSigs.find(strong.reqHash);
            BOOST_REQUIRE(itWin != mapPoSCoordSigs.end());
            BOOST_CHECK(mapPoSCoordSigs.count(weak.reqHash) == 0);
            BOOST_CHECK(mapPoSCoordSigs.count(mid.reqHash) == 0);
            CBlock signedCheck = strong.block;
            signedCheck.vAdamVRFProof = itWin->second.vAdamVRFProof;
            signedCheck.vAdamCoordinatorSig = itWin->second.vAdamCoordinatorSig;
            BOOST_CHECK(VerifyAdamVRFProof(adamSeed201, signedCheck.vAdamVRFProof, expectedCoord201));
            BOOST_CHECK(VerifyAdamCoordinatorSig(signedCheck, expectedCoord201));
        }

        // Anti-equivocation: late arrival after finalization must be rejected
        BOOST_CHECK(!SubmitPoSCoordAuctionCandidate(mid.block, mid.reqHash, expectedCoord201, adamSeed201, 201, coordKey201, coordBls201, false, mid.score, false, nowMsAligned + 700));
    }

    // 3b. Local-vs-Remote (Remote Wins): local weak yields to stronger remote candidate
    {
        ResetPoSCoordAuctionForTest();
        {
            LOCK(cs_pos_coord_sigs);
            mapPoSCoordSigs.clear();
        }
        BOOST_CHECK(SubmitPoSCoordAuctionCandidate(weak.block, weak.reqHash, expectedCoord201, adamSeed201, 201, coordKey201, coordBls201, false, weak.score, true, nowMsAligned));
        BOOST_CHECK(HasLocalCandidateInPoSCoordAuction(pIdx200->GetBlockHash(), expectedCoord201));
        BOOST_CHECK(SubmitPoSCoordAuctionCandidate(strong.block, strong.reqHash, expectedCoord201, adamSeed201, 201, coordKey201, coordBls201, false, strong.score, false, nowMsAligned + 100));

        BOOST_CHECK_EQUAL(FlushExpiredPoSCoordAuctions(nowMsAligned + 600), 1U);
        std::vector<unsigned char> localVrf, localCoordSig;
        BOOST_CHECK(!WaitForLocalPoSCoordAuctionResult(pIdx200->GetBlockHash(), expectedCoord201, weak.reqHash, pIdx200, localVrf, localCoordSig));
        BOOST_CHECK(localVrf.empty() && localCoordSig.empty());
        {
            LOCK(cs_pos_coord_sigs);
            BOOST_CHECK(mapPoSCoordSigs.count(strong.reqHash) == 1U);
            BOOST_CHECK(mapPoSCoordSigs.count(weak.reqHash) == 0U);
        }
    }

    // 3c. Local-vs-Remote (Local Wins) + threaded wakeup verification
    {
        ResetPoSCoordAuctionForTest();
        {
            LOCK(cs_pos_coord_sigs);
            mapPoSCoordSigs.clear();
        }
        BOOST_CHECK(SubmitPoSCoordAuctionCandidate(strong.block, strong.reqHash, expectedCoord201, adamSeed201, 201, coordKey201, coordBls201, false, strong.score, true, nowMsAligned));
        BOOST_CHECK(SubmitPoSCoordAuctionCandidate(weak.block, weak.reqHash, expectedCoord201, adamSeed201, 201, coordKey201, coordBls201, false, weak.score, false, nowMsAligned + 100));

        std::thread flusher([&]() {
            MilliSleep(30);
            BOOST_CHECK_EQUAL(FlushExpiredPoSCoordAuctions(nowMsAligned + 600), 1U);
        });
        std::vector<unsigned char> localVrf, localCoordSig;
        BOOST_CHECK(WaitForLocalPoSCoordAuctionResult(pIdx200->GetBlockHash(), expectedCoord201, strong.reqHash, pIdx200, localVrf, localCoordSig));
        flusher.join();

        CBlock localWinBlock = strong.block;
        localWinBlock.vAdamVRFProof = localVrf;
        localWinBlock.vAdamCoordinatorSig = localCoordSig;
        BOOST_CHECK(VerifyAdamVRFProof(adamSeed201, localWinBlock.vAdamVRFProof, expectedCoord201));
        BOOST_CHECK(VerifyAdamCoordinatorSig(localWinBlock, expectedCoord201));
        {
            LOCK(cs_pos_coord_sigs);
            BOOST_CHECK(mapPoSCoordSigs.count(weak.reqHash) == 0U);
        }
    }

    // 3d. Fast-clock anchor: block nTime +1s ahead does NOT close before nSlotStartMs + windowMs
    {
        ResetPoSCoordAuctionForTest();
        {
            LOCK(cs_pos_coord_sigs);
            mapPoSCoordSigs.clear();
        }
        const DraftBundle& fut = vFutureDrafts[0];
        // nTime is nowSec + 1 -> slotStart = nowMsAligned + 1000 -> deadline = nowMsAligned + 1500
        BOOST_CHECK(SubmitPoSCoordAuctionCandidate(fut.block, fut.reqHash, expectedCoord201, adamSeed201, 201, coordKey201, coordBls201, false, fut.score, false, nowMsAligned));
        BOOST_CHECK_EQUAL(FlushExpiredPoSCoordAuctions(nowMsAligned + 600), 0U);
        BOOST_CHECK_EQUAL(FlushExpiredPoSCoordAuctions(nowMsAligned + 1400), 0U);
        BOOST_CHECK(HasOpenPoSCoordAuction(pIdx200->GetBlockHash(), expectedCoord201));
        BOOST_CHECK_EQUAL(FlushExpiredPoSCoordAuctions(nowMsAligned + 1600), 1U);
        BOOST_CHECK(!HasOpenPoSCoordAuction(pIdx200->GetBlockHash(), expectedCoord201));
        {
            LOCK(cs_pos_coord_sigs);
            BOOST_CHECK_EQUAL(mapPoSCoordSigs.count(fut.reqHash), 1U);
        }
    }
}

BOOST_AUTO_TEST_CASE(adam_relaxed_pool_floor_liveness_recovery_test)
{
    ScopedChainParams mainParams(CBaseChainParams::MAIN);
    LOCK(cs_main);

    CBlockIndex* const pOrigTip = chainActive.Tip();
    BOOST_REQUIRE(pOrigTip != nullptr);
    const uint256 origBestBlock = pcoinsTip->GetBestBlock();

    std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
    const bool fOrigPingInit = g_fAdamStateInitialized;
    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIndices;
    std::vector<COutPoint> vAddedCoins;

    struct Cleanup {
        CBlockIndex* origTip;
        uint256 origBest;
        std::unique_ptr<dip3::CDeterministicMNManager> origM;
        bool origPingInit;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& indices;
        std::vector<COutPoint>& coins;
        ~Cleanup() {
            g_fAdamStateInitialized = origPingInit;
            BumpAdamStateGen();
            for (const COutPoint& outp : coins) {
                if (pcoinsTip->HaveCoin(outp)) pcoinsTip->SpendCoin(outp);
            }
            pcoinsTip->SetBestBlock(origBest);
            for (const uint256& h : hashes) {
                mapBlockIndex.erase(h);
            }
            chainActive.SetTip(origTip);
            for (CBlockIndex* p : indices) delete p;
            deterministicMNManager = std::move(origM);
            InitializeAdamMinerRegCache(true);
            llmq::ClearQuorumCache();
        }
    } cleanup{pOrigTip, origBestBlock, std::move(origMgr), fOrigPingInit, vHashes, vIndices, vAddedCoins};

    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));
    BumpAdamStateGen();
    InitializeAdamMinerRegCache(true);
    llmq::ClearQuorumCache();
    g_fAdamStateInitialized = true;

    CBlockIndex* pPrev = pOrigTip;
    auto appendBlock = [&](const std::vector<CTransaction>& extraTxs) -> CBlockIndex* {
        const int h = pPrev->nHeight + 1;
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pPrev->GetBlockHash();
        blk.nTime = pPrev->nTime + 30;
        blk.nNonce = static_cast<uint32_t>(h);
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << h << OP_0));
        cb.vout.push_back(CTxOut(0, CScript()));
        blk.vtx.push_back(cb);
        for (const auto& tx : extraTxs) blk.vtx.push_back(tx);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        const uint256 bh = blk.GetHash();
        vHashes.push_back(bh);
        CBlockIndex* pIdx = new CBlockIndex(blk);
        pIdx->nHeight = h;
        pIdx->pprev = pPrev;
        auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), pIdx));
        pIdx->phashBlock = &(ins.first->first);
        pIdx->BuildSkip();
        vIndices.push_back(pIdx);
        chainActive.SetTip(pIdx);
        pcoinsTip->SetBestBlock(bh);
        CValidationState stDip3;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, pIdx, stDip3, *pcoinsTip, false));
        RegisterBlockAdamActivity(blk, h, pcoinsTip);
        pPrev = pIdx;
        return pIdx;
    };

    while (pPrev->nHeight < 204) {
        appendBlock({});
    }

    // Register 5 active DIP3 Masternodes at height 205 (coordinators only; excluded from miner committee).
    std::set<CPubKey> mnKeysSet;
    std::vector<CTransaction> vProRegTxs;
    for (int i = 0; i < 5; ++i) {
        CKey k;
        k.MakeNewKey(true);
        const CPubKey pk = k.GetPubKey();
        const CScript spk = GetScriptForDestination(pk.GetID());
        mnKeysSet.insert(pk);

        COutPoint colOut(uint256S("9100000000000000000000000000000000000000000000000000000000000000"), static_cast<uint32_t>(i));
        COutPoint feeOut(uint256S("9150000000000000000000000000000000000000000000000000000000000000"), static_cast<uint32_t>(i));
        pcoinsTip->AddCoin(colOut, Coin(CTxOut(4200 * COIN, spk), 185, false, false), true);
        pcoinsTip->AddCoin(feeOut, Coin(CTxOut(1 * COIN, spk), 185, false, false), true);
        vAddedCoins.push_back(colOut);
        vAddedCoins.push_back(feeOut);

        CBLSSecretKey opSk;
        opSk.MakeNewKey();
        CMutableTransaction mtx;
        mtx.vin.push_back(CTxIn(feeOut));
        dip3::CProRegTx ptx;
        ptx.nVersion = 2;
        ptx.collateralOutpoint = colOut;
        ptx.addr = LookupNumeric("198.51.100.61", 27900 + i);
        ptx.pubKeyOwner = pk;
        ptx.blsPubKeyOperator = CBLSPubKey(opSk);
        BOOST_REQUIRE(ptx.blsPoP.SignPoP(opSk));
        ptx.keyIDVoting = pk.GetID();
        ptx.nOperatorReward = 0;
        ptx.scriptPayout = spk;
        ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtx));
        BOOST_REQUIRE(k.Sign(ptx.GetSignHash(), ptx.vchSig));
        mtx.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx)));
        vProRegTxs.push_back(CTransaction(mtx));
    }
    appendBlock(vProRegTxs);

    auto addCoinLockMiner = [&](int idx) -> CPubKey {
        const int hCl = pPrev->nHeight + 1;
        CKey k;
        k.MakeNewKey(true);
        const CPubKey pk = k.GetPubKey();
        CMutableTransaction mtx;
        mtx.vin.push_back(CTxIn(COutPoint(uint256S("9200000000000000000000000000000000000000000000000000000000000000"), static_cast<uint32_t>(idx))));
        mtx.vout.push_back(CTxOut(MINER_REGISTRATION_LOCK_AMOUNT, BuildTestCoinLockScript(k, hCl + 2900)));
        CTransaction ctx(mtx);
        COutPoint outp(ctx.GetHash(), 0);
        pcoinsTip->AddCoin(outp, Coin(ctx.vout[0], hCl, false, false), true);
        vAddedCoins.push_back(outp);
        appendBlock({ctx});
        return pk;
    };

    const Consensus::Params& consensus = Params().GetConsensus();
    BOOST_REQUIRE_EQUAL(consensus.nAdamThresholdModelD, 5);
    BOOST_REQUIRE_EQUAL(Consensus::Params::ADAM_MODELD_MIN_RELAXED_THRESHOLD, 3);
    BOOST_REQUIRE_EQUAL(consensus.nAdamEmergencyLivenessHeight, 12165);

    // 0. With 0 non-MN miners and 5 active MNs: pre-12165 fails, >=12165 succeeds with MN coordinator.
    {
        std::vector<CPubKey> vSelected0;
        CPubKey coord0;
        BOOST_CHECK(!SelectAdamNodes(GetAdamSeed(pPrev), consensus, vSelected0, coord0, pPrev->nHeight + 1, pcoinsTip));
        BOOST_CHECK(SelectAdamNodes(GetAdamSeed(pPrev), consensus, vSelected0, coord0, consensus.nAdamEmergencyLivenessHeight, pcoinsTip));
        BOOST_CHECK(vSelected0.empty());
        BOOST_CHECK(mnKeysSet.count(coord0) > 0);
    }

    // 1. With only 2 non-MN miners: pre-12165 (< relaxed floor 3) fails, >=12165 emergency liveness succeeds.
    addCoinLockMiner(0);
    addCoinLockMiner(1);
    {
        std::vector<CPubKey> vSelected;
        CPubKey coord;
        BOOST_CHECK(!SelectAdamNodes(GetAdamSeed(pPrev), consensus, vSelected, coord, pPrev->nHeight + 1, pcoinsTip));

        std::vector<CPubKey> vSelected12165;
        CPubKey coord12165;
        BOOST_REQUIRE(SelectAdamNodes(GetAdamSeed(pPrev), consensus, vSelected12165, coord12165, consensus.nAdamEmergencyLivenessHeight, pcoinsTip));
        BOOST_CHECK_EQUAL(vSelected12165.size(), 2U);
        BOOST_CHECK(mnKeysSet.count(coord12165) > 0);
    }

    // 2. With 4 non-MN miners (>= relaxed floor 3, < base threshold 5), SelectAdamNodes and pool cache must succeed.
    addCoinLockMiner(2);
    addCoinLockMiner(3);
    CAdamMinerPoolSnapshotCPtr snapA = GetAdamMinerPoolSnapshot(pPrev->nHeight, pcoinsTip);
    CAdamMinerPoolSnapshotCPtr snapB = GetAdamMinerPoolSnapshot(pPrev->nHeight, pcoinsTip);
    BOOST_REQUIRE(snapA != nullptr);
    BOOST_CHECK(snapA.get() == snapB.get());

    std::vector<CPubKey> vElected4;
    CPubKey coord4;
    BOOST_REQUIRE(SelectAdamNodes(GetAdamSeed(pPrev), consensus, vElected4, coord4, pPrev->nHeight + 1, pcoinsTip));
    BOOST_CHECK_EQUAL(vElected4.size(), 4U);
    BOOST_CHECK(mnKeysSet.count(coord4) > 0);
    std::set<CPubKey> electedSet(vElected4.begin(), vElected4.end());
    BOOST_CHECK_EQUAL(electedSet.size(), 4U);
    BOOST_CHECK_EQUAL(electedSet.count(coord4), 0U);

    // 3. Header validation enforces 5 miners before timeout, then relaxes to 3 after timeout.
    const int nHdrHeight = pPrev->nHeight + 1;
    CBlockHeader hdr4;
    hdr4.nVersion = 12;
    hdr4.hashPrevBlock = pPrev->GetBlockHash();
    hdr4.nBits = 0x207fffff;
    hdr4.nNonce = 0;
    hdr4.vAdamMiners = vElected4;
    hdr4.vAdamSolutions.assign(4, {});
    hdr4.vAdamVRFProof = {0x01};
    hdr4.vAdamCoordinatorSig = {0x01};

    {
        CBlockHeader normalHdr = hdr4;
        normalHdr.nTime = pPrev->nTime + 30;
        CValidationState stNormal;
        BOOST_CHECK(!ContextualCheckAdamBlockHeader(normalHdr, stNormal, pPrev, false));
        BOOST_CHECK_EQUAL(stNormal.GetRejectReason(), "bad-adam-header");
    }
    {
        CBlockHeader relaxedHdr = hdr4;
        relaxedHdr.nTime = pPrev->nTime + Consensus::Params::ADAM_THRESHOLD_RELAXATION_TIMEOUT_SECS + Consensus::Params::ADAM_THRESHOLD_RELAXATION_SLOT_SECS;
        BOOST_REQUIRE_LE(consensus.GetAdamEffectiveThreshold(nHdrHeight, relaxedHdr.nTime - pPrev->nTime), 4);
        CValidationState stRelax;
        BOOST_CHECK(!ContextualCheckAdamBlockHeader(relaxedHdr, stRelax, pPrev, false));
        BOOST_CHECK_NE(stRelax.GetRejectReason(), "bad-adam-header");
        BOOST_CHECK_EQUAL(stRelax.GetRejectReason(), "bad-adam-header-sig");
    }
}

BOOST_AUTO_TEST_CASE(adam_emergency_liveness_12165_test)
{
    BOOST_CHECK_EQUAL(Params(CBaseChainParams::MAIN).GetConsensus().nAdamEmergencyLivenessHeight, 12165);
    BOOST_CHECK_EQUAL(Params(CBaseChainParams::TESTNET).GetConsensus().nAdamEmergencyLivenessHeight, 1);
    BOOST_CHECK_EQUAL(Params(CBaseChainParams::REGTEST).GetConsensus().nAdamEmergencyLivenessHeight, 1);

    const Consensus::Params& mainConsensus = Params(CBaseChainParams::MAIN).GetConsensus();

    // Pre-12165 schedule stops relaxing at 3
    BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(12164, 0), 5);
    BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(12164, 119), 5);
    BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(12164, 120), 4);
    BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(12164, 180), 3);
    BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(12164, 300), 3);
    BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(12164, 360), 3);
    BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(12164, 420), 3);
    BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(12164, 600), 3);

    // Post-12165 schedule adds 60s emergency liveness relaxation down to 0
    BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(12165, 0), 5);
    BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(12165, 119), 5);
    BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(12165, 120), 4);
    BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(12165, 179), 4);
    BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(12165, 180), 3);
    BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(12165, 299), 3);
    BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(12165, 300), 2);
    BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(12165, 359), 2);
    BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(12165, 360), 1);
    BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(12165, 419), 1);
    BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(12165, 420), 0);
    BOOST_CHECK_EQUAL(mainConsensus.GetAdamEffectiveThreshold(12165, 1000), 0);

    ScopedChainParams mainParams(CBaseChainParams::MAIN);
    uint256 h12163 = uint256S("0000000000000000000000000000000000000000000000000000000000012163");
    uint256 h12164 = uint256S("0000000000000000000000000000000000000000000000000000000000012164");
    CBlockIndex idx12163;
    idx12163.nHeight = 12163;
    idx12163.nTime = 1796919495;
    idx12163.phashBlock = &h12163;

    CBlockIndex idx12164;
    idx12164.nHeight = 12164;
    idx12164.nTime = 1796919675;
    idx12164.pprev = &idx12163;
    idx12164.phashBlock = &h12164;

    CBlockHeader hdr2;
    hdr2.nVersion = 12;
    hdr2.nBits = 0x207fffff;
    hdr2.nNonce = 0;
    hdr2.vAdamMiners = {GetAdamDeterministicKey(0).GetPubKey(), GetAdamDeterministicKey(1).GetPubKey()};
    hdr2.vAdamSolutions.assign(2, {});
    hdr2.vAdamVRFProof = {0x01};
    hdr2.vAdamCoordinatorSig = {0x01};

    // Height 12164 (< 12165) must reject 2 miners even after 420s
    {
        CBlockHeader preHdr = hdr2;
        preHdr.hashPrevBlock = h12163;
        preHdr.nTime = idx12163.nTime + 420;
        CValidationState stPre;
        BOOST_CHECK(!ContextualCheckAdamBlockHeader(preHdr, stPre, &idx12163, false));
        BOOST_CHECK_EQUAL(stPre.GetRejectReason(), "bad-adam-header");
    }

    // Height 12165: 2 miners rejected at 180s (threshold 3), accepted past size gate at 300s (threshold 2)
    {
        CBlockHeader hEarly = hdr2;
        hEarly.hashPrevBlock = h12164;
        hEarly.nTime = idx12164.nTime + 180;
        CValidationState stEarly;
        BOOST_CHECK(!ContextualCheckAdamBlockHeader(hEarly, stEarly, &idx12164, false));
        BOOST_CHECK_EQUAL(stEarly.GetRejectReason(), "bad-adam-header");

        CBlockHeader hRecover = hdr2;
        hRecover.hashPrevBlock = h12164;
        hRecover.nTime = idx12164.nTime + 300;
        CValidationState stRecover;
        BOOST_CHECK(!ContextualCheckAdamBlockHeader(hRecover, stRecover, &idx12164, false));
        BOOST_CHECK_NE(stRecover.GetRejectReason(), "bad-adam-header");
        BOOST_CHECK_EQUAL(stRecover.GetRejectReason(), "bad-adam-header-sig");
    }

    // Height 12165: 0 miners rejected at 360s (threshold 1), accepted past size gate at 420s (threshold 0)
    {
        CBlockHeader hdr0;
        hdr0.nVersion = 12;
        hdr0.hashPrevBlock = h12164;
        hdr0.nBits = 0x207fffff;
        hdr0.nNonce = 0;
        hdr0.vAdamVRFProof = {0x01};
        hdr0.vAdamCoordinatorSig = {0x01};

        hdr0.nTime = idx12164.nTime + 360;
        CValidationState stZeroEarly;
        BOOST_CHECK(!ContextualCheckAdamBlockHeader(hdr0, stZeroEarly, &idx12164, false));
        BOOST_CHECK_EQUAL(stZeroEarly.GetRejectReason(), "bad-adam-header");

        hdr0.nTime = idx12164.nTime + 420;
        CValidationState stZeroRecover;
        BOOST_CHECK(!ContextualCheckAdamBlockHeader(hdr0, stZeroRecover, &idx12164, false));
        BOOST_CHECK_NE(stZeroRecover.GetRejectReason(), "bad-adam-header");
        BOOST_CHECK_EQUAL(stZeroRecover.GetRejectReason(), "bad-adam-header-sig");
    }
}

BOOST_AUTO_TEST_CASE(dalga1_adam_seed_lru_and_resolve_coin_authoritative)
{
    // #7: CacheAdamSeedLocked evicts LRU entries at 8192 instead of wiping the whole cache
    {
        LOCK(cs_adam_seeds);
        const auto savedSeeds = mapAdamSeeds;
        const auto savedRev = mapSeedToBlockHash;
        mapAdamSeeds.clear();
        mapSeedToBlockHash.clear();

        std::vector<uint256> vHashes;
        vHashes.reserve(8200);
        for (int i = 0; i < 8200; ++i) {
            const uint256 bh = ArithToUint256(arith_uint256(i + 1));
            const uint256 seed = ArithToUint256(arith_uint256(1000000 + i));
            vHashes.push_back(bh);
            CacheAdamSeedLocked(bh, seed);
        }
        BOOST_CHECK_EQUAL(mapAdamSeeds.size(), 8192U);
        // Oldest 8 evicted, newest 8192 retained
        BOOST_CHECK_EQUAL(mapAdamSeeds.count(vHashes[0]), 0U);
        BOOST_CHECK_EQUAL(mapAdamSeeds.count(vHashes[7]), 0U);
        BOOST_CHECK_EQUAL(mapAdamSeeds.count(vHashes[8]), 1U);
        BOOST_CHECK_EQUAL(mapAdamSeeds.count(vHashes[8199]), 1U);

        mapAdamSeeds = savedSeeds;
        mapSeedToBlockHash = savedRev;
    }

    // #4: ResolveCoinOnBranch must return false immediately when authoritative pView reports coin spent
    {
        CCoinsView dummy;
        CCoinsViewCache view(&dummy);
        const uint256 hPrev = InsecureRand256();
        view.SetBestBlock(hPrev);

        CBlockIndex idxPrev;
        idxPrev.phashBlock = &hPrev;
        idxPrev.nHeight = 100;

        CKey key;
        key.MakeNewKey(true);
        const COutPoint out(InsecureRand256(), 0);
        const CScript spk = GetScriptForDestination(key.GetPubKey().GetID());
        view.AddCoin(out, Coin(CTxOut(50 * COIN, spk), 50, false, false), false);

        CTxOut resolvedOut;
        int nOutHeight = 0;
        BOOST_CHECK(ResolveCoinOnBranch(out, resolvedOut, nOutHeight, nullptr, &idxPrev, &view));
        BOOST_CHECK_EQUAL(nOutHeight, 50);

        view.SpendCoin(out);
        BOOST_CHECK(!ResolveCoinOnBranch(out, resolvedOut, nOutHeight, nullptr, &idxPrev, &view));
    }
}

BOOST_AUTO_TEST_CASE(pos_coord_auction_no_premature_eviction_on_failed_guard)
{
    ResetPoSCoordAuctionForTest();
    SetPoSCoordAuctionWindowOverrideForTest(500);
    struct AuctionCleanup {
        ~AuctionCleanup()
        {
            SetPoSCoordAuctionWindowOverrideForTest(-1);
            ResetPoSCoordAuctionForTest();
        }
    } cleanup;

    CKey kCoord;
    kCoord.MakeNewKey(true);
    const CPubKey coordPk = kCoord.GetPubKey();
    CBLSSecretKey blsSk;
    blsSk.MakeNewKey();

    CKey kStaker;
    kStaker.MakeNewKey(true);
    const CScript stakerSpk = GetScriptForDestination(kStaker.GetPubKey().GetID());

    auto makeDraft = [&](const uint256& parentHash, uint32_t nTime) -> CBlock {
        CMutableTransaction cb;
        cb.vin.emplace_back(COutPoint(), CScript() << 201 << OP_0);
        cb.vout.emplace_back(0, CScript());

        CMutableTransaction cs;
        cs.vin.emplace_back(COutPoint(InsecureRand256(), 0));
        cs.vout.emplace_back(0, CScript());
        cs.vout.emplace_back(100 * COIN, stakerSpk);

        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = parentHash;
        blk.nTime = nTime;
        blk.nBits = 0x207fffff;
        blk.vtx.push_back(CTransaction(cb));
        blk.vtx.push_back(CTransaction(cs));
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        return blk;
    };

    const int64_t baseMs = (GetTime() + 10) * 1000LL;
    std::vector<uint256> openParents;
    // Fill mapOpenPoSCoordAuctions to MAX_OPEN_POS_COORD_AUCTIONS (16)
    for (int i = 0; i < 16; ++i) {
        const uint256 pHash = InsecureRand256();
        openParents.push_back(pHash);
        const CBlock blk = makeDraft(pHash, static_cast<uint32_t>(baseMs / 1000LL));
        const uint256 reqH = InsecureRand256();
        CPoSKernelScore score{static_cast<int64_t>(blk.nTime), ArithToUint256(1000 + i), 100 * COIN, blk.vtx[1].vin[0].prevout};
        BOOST_REQUIRE(SubmitPoSCoordAuctionCandidate(
            blk, reqH, coordPk, InsecureRand256(), 201, kCoord, blsSk, false, score, true, baseMs + i));
    }
    BOOST_REQUIRE(HasOpenPoSCoordAuction(openParents[0], coordPk));

    // Pre-commit a separate (parentBlocked, coordPk) slot via RemoteCoordinatorProposalGuard
    const uint256 parentBlocked = InsecureRand256();
    {
        RemoteCoordinatorProposalGuard committedGuard;
        BOOST_REQUIRE(committedGuard.Acquire(parentBlocked, coordPk, InsecureRand256()));
        committedGuard.MarkProduced();
    }

    // Submitting a candidate for the already-committed slot must return false WITHOUT evicting live open slots
    const CBlock blkBlocked = makeDraft(parentBlocked, static_cast<uint32_t>(baseMs / 1000LL));
    CPoSKernelScore scoreBlocked{static_cast<int64_t>(blkBlocked.nTime), ArithToUint256(500), 100 * COIN, blkBlocked.vtx[1].vin[0].prevout};
    BOOST_CHECK(!SubmitPoSCoordAuctionCandidate(
        blkBlocked, InsecureRand256(), coordPk, InsecureRand256(), 201, kCoord, blsSk, false, scoreBlocked, false, baseMs + 50));
    BOOST_CHECK(HasOpenPoSCoordAuction(openParents[0], coordPk));
    BOOST_CHECK(HasLocalCandidateInPoSCoordAuction(openParents[0], coordPk));
}

BOOST_AUTO_TEST_CASE(dalga3_pose_banned_mn_owner_excluded_from_miner_committee_test)
{
    BOOST_CHECK_EQUAL(Params(CBaseChainParams::MAIN).GetConsensus().nAdamQuorumResilienceHeight, 16600);
    BOOST_CHECK_EQUAL(Params(CBaseChainParams::TESTNET).GetConsensus().nAdamQuorumResilienceHeight, 1);
    BOOST_CHECK_EQUAL(Params(CBaseChainParams::REGTEST).GetConsensus().nAdamQuorumResilienceHeight, 1);

    ScopedChainParams chainScope(CBaseChainParams::MAIN);
    LOCK(cs_main);

    std::unique_ptr<dip3::CDeterministicMNManager> origDip3 = std::move(deterministicMNManager);
    CBlockIndex* const pOrigTip = chainActive.Tip();
    BOOST_REQUIRE(pOrigTip != nullptr);
    const uint256 origCoinsBest = pcoinsTip->GetBestBlock();

    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIndices;
    std::vector<COutPoint> vAddedCoins;
    std::map<uint256, uint256> savedSeeds;
    std::map<uint256, uint256> savedSeedRev;
    {
        LOCK(cs_adam_seeds);
        savedSeeds = mapAdamSeeds;
        savedSeedRev = mapSeedToBlockHash;
    }

    struct Cleanup {
        CBlockIndex* origTip;
        uint256 origCoins;
        std::unique_ptr<dip3::CDeterministicMNManager>& curDip3;
        std::unique_ptr<dip3::CDeterministicMNManager> savedDip3;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& idxs;
        std::vector<COutPoint>& coins;
        std::map<uint256, uint256>& seeds;
        std::map<uint256, uint256>& seedRev;
        ~Cleanup()
        {
            BumpAdamStateGen();
            for (const COutPoint& o : coins) {
                if (pcoinsTip->HaveCoin(o)) pcoinsTip->SpendCoin(o);
            }
            pcoinsTip->SetBestBlock(origCoins);
            chainActive.SetTip(origTip);
            for (size_t i = 0; i < idxs.size(); ++i) {
                mapBlockIndex.erase(hashes[i]);
                delete idxs[i];
            }
            {
                LOCK(cs_adam_seeds);
                mapAdamSeeds = seeds;
                mapSeedToBlockHash = seedRev;
            }
            curDip3 = std::move(savedDip3);
            InitializeAdamMinerRegCache(true);
        }
    } cleanup{pOrigTip, origCoinsBest, deterministicMNManager, std::move(origDip3), vHashes, vIndices, vAddedCoins, savedSeeds, savedSeedRev};

    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));
    InitializeAdamMinerRegCache(true);

    // Keys: active MN, PoSe-banned MN, revoked MN, and 3 non-MN Coin-Lock miners
    CKey kActive, kBanned, kRevoked;
    kActive.MakeNewKey(true);
    kBanned.MakeNewKey(true);
    kRevoked.MakeNewKey(true);
    const CPubKey pkActive = kActive.GetPubKey();
    const CPubKey pkBanned = kBanned.GetPubKey();
    const CPubKey pkRevoked = kRevoked.GetPubKey();

    std::vector<CKey> minerKeys(3);
    std::set<CPubKey> validMinerPks;
    for (int i = 0; i < 3; ++i) {
        minerKeys[i].MakeNewKey(true);
        validMinerPks.insert(minerKeys[i].GetPubKey());
    }

    auto makeMn = [](int idx, const CPubKey& ownerPk, int banHeight, uint16_t revReason) -> dip3::CDeterministicMN {
        CBLSSecretKey opSk;
        opSk.MakeNewKey();
        dip3::CDeterministicMN dmn;
        CHashWriter hwPro(SER_GETHASH, 0);
        hwPro << std::string("dalga3-adam-mn") << idx;
        dmn.proTxHash = hwPro.GetHash();
        dmn.internalId = static_cast<uint64_t>(idx + 1);
        dmn.collateralOutpoint = COutPoint(uint256S("aa00000000000000000000000000000000000000000000000000000000000001"), static_cast<uint32_t>(idx));
        dmn.state.nRegisteredHeight = 16000;
        dmn.state.nOperatorKeyHeight = 16000;
        dmn.state.nPoSeBanHeight = banHeight;
        dmn.state.nRevocationReason = revReason;
        dmn.state.pubKeyOwner = ownerPk;
        dmn.state.blsPubKeyOperator = CBLSPubKey(opSk);
        dmn.state.keyIDVoting = ownerPk.GetID();
        dmn.state.scriptPayout = GetScriptForDestination(ownerPk.GetID());
        return dmn;
    };

    dip3::CDeterministicMNList mnListBase;
    mnListBase.nHeight = 16598;
    mnListBase.AddMN(makeMn(0, pkActive, -1, 0));
    mnListBase.AddMN(makeMn(1, pkBanned, 16590, 0)); // PoSe-banned
    mnListBase.AddMN(makeMn(2, pkRevoked, -1, 1));   // Revoked

    // Build synthetic chain headers 1..16599 and inject miner registrations into 16593..16597
    static const COutPoint zcSentinel(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);
    const uint256 mainZeroTarget = GetZeroCoinPoWLimit("main");

    CBlockIndex* pPrev = pOrigTip;
    for (int h = pOrigTip->nHeight + 1; h <= 16599; ++h) {
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pPrev->GetBlockHash();
        blk.nTime = static_cast<uint32_t>(1800000000U + h * 30U);
        blk.nBits = 0x207fffff;
        blk.nNonce = static_cast<uint32_t>(h);
        CMutableTransaction cb;
        cb.vin.emplace_back(COutPoint(), CScript() << h << OP_0);
        cb.vout.emplace_back(0, CScript());
        blk.vtx.push_back(cb);

        if (h >= 16591 && h <= 16593) {
            // 3 legitimate Coin-Lock non-MN miners (1 Coin-Lock tx per block per ADAM_MAX_COIN_LOCK_TX_PER_BLOCK; Mainnet nRegPeriod = 2880)
            const int m = h - 16591;
            CMutableTransaction mtx;
            mtx.vin.emplace_back(COutPoint(uint256S("bb00000000000000000000000000000000000000000000000000000000000001"), static_cast<uint32_t>(m)));
            mtx.vout.emplace_back(MINER_REGISTRATION_LOCK_AMOUNT, BuildTestCoinLockScript(minerKeys[m], h + 3000));
            CTransaction tx(mtx);
            COutPoint outp(tx.GetHash(), 0);
            pcoinsTip->AddCoin(outp, Coin(tx.vout[0], h, false, false), true);
            vAddedCoins.push_back(outp);
            blk.vtx.push_back(tx);
        } else if (h == 16594) {
            // Banned MN owner submits Coin-Lock registration trying to re-enter ADAM miner committee
            CMutableTransaction mtxBanCl;
            mtxBanCl.vin.emplace_back(COutPoint(uint256S("bc00000000000000000000000000000000000000000000000000000000000001"), 0));
            mtxBanCl.vout.emplace_back(MINER_REGISTRATION_LOCK_AMOUNT, BuildTestCoinLockScript(kBanned, h + 3000));
            CTransaction txBanCl(mtxBanCl);
            COutPoint outBanCl(txBanCl.GetHash(), 0);
            pcoinsTip->AddCoin(outBanCl, Coin(txBanCl.vout[0], h, false, false), true);
            vAddedCoins.push_back(outBanCl);
            blk.vtx.push_back(txBanCl);
        } else if (h == 16595) {
            // Revoked MN owner submits Free-Entry Zero-Coin registration trying to re-enter ADAM miner committee
            const uint256 chHash = pPrev->GetBlockHash();
            const CBLSPubKey blsRev = DeriveTestBlsPubKey(kRevoked);
            const uint32_t nonceRev = SolveZeroCoinPoWForTest(pkRevoked, chHash, mainZeroTarget, blsRev);
            CMutableTransaction ztx;
            ztx.vin.emplace_back(zcSentinel);
            ztx.vout.emplace_back(0, BuildTestPoWLockScript(kRevoked, chHash, nonceRev, h + 260));
            SignZeroCoinTxForTest(ztx, kRevoked);
            blk.vtx.push_back(CTransaction(ztx));
        }

        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        const uint256 bh = blk.GetHash();
        vHashes.push_back(bh);
        CBlockIndex* pIdx = new CBlockIndex(blk);
        pIdx->nHeight = h;
        pIdx->pprev = pPrev;
        auto ins = mapBlockIndex.emplace(bh, pIdx);
        pIdx->phashBlock = &(ins.first->first);
        pIdx->BuildSkip();
        vIndices.push_back(pIdx);
        chainActive.SetTip(pIdx);

        if (h >= 16591 && h <= 16595) {
            pcoinsTip->SetBestBlock(bh);
            RegisterBlockAdamActivity(blk, h, pcoinsTip);
        }
        pPrev = pIdx;
    }

    // Commit DIP3 MN list at both pre-activation tip (16598 -> next height 16599) and post-activation tip (16599 -> next height 16600)
    CBlockIndex* pIdx16598 = chainActive[16598];
    CBlockIndex* pIdx16599 = chainActive[16599];
    mnListBase.nHeight = 16598;
    mnListBase.blockHash = pIdx16598->GetBlockHash();
    BOOST_REQUIRE(deterministicMNManager->CommitBlockList(pIdx16598->GetBlockHash(), mnListBase, uint256()));
    mnListBase.nHeight = 16599;
    mnListBase.blockHash = pIdx16599->GetBlockHash();
    BOOST_REQUIRE(deterministicMNManager->CommitBlockList(pIdx16599->GetBlockHash(), mnListBase, uint256()));

    // 1. Pre-activation boundary (pindexTip = 16598, next height = 16599 < 16600):
    // Banned & revoked MN owners are NOT yet filtered by #19 (preserves historical consensus).
    pcoinsTip->SetBestBlock(pIdx16598->GetBlockHash());
    BumpAdamStateGen();
    CAdamMinerPoolSnapshotCPtr snapPre = GetAdamMinerPoolSnapshot(16598, pcoinsTip, pIdx16598);
    BOOST_REQUIRE(snapPre != nullptr);
    BOOST_CHECK(snapPre->setMasternodeKeys.count(pkActive) == 1);
    BOOST_CHECK(snapPre->setMasternodeKeys.count(pkBanned) == 0);
    BOOST_CHECK(snapPre->setMasternodeKeys.count(pkRevoked) == 0);
    BOOST_CHECK(std::find(snapPre->vPool.begin(), snapPre->vPool.end(), pkBanned) != snapPre->vPool.end());
    BOOST_CHECK(snapPre->setCoinLockKeys.count(pkBanned) == 1);
    BOOST_CHECK(std::find(snapPre->vPool.begin(), snapPre->vPool.end(), pkRevoked) != snapPre->vPool.end());

    // 2. Post-activation boundary (pindexTip = 16599, next height = 16600 >= 16600):
    // Both PoSe-banned and revoked MN owners are strictly excluded from vPool, coinLock, and committee election.
    pcoinsTip->SetBestBlock(pIdx16599->GetBlockHash());
    BumpAdamStateGen();
    CAdamMinerPoolSnapshotCPtr snapPost = GetAdamMinerPoolSnapshot(16599, pcoinsTip, pIdx16599);
    BOOST_REQUIRE(snapPost != nullptr);
    BOOST_CHECK(snapPost->setMasternodeKeys.count(pkActive) == 1);
    BOOST_CHECK(snapPost->setMasternodeKeys.count(pkBanned) == 0);
    BOOST_CHECK(snapPost->setMasternodeKeys.count(pkRevoked) == 0);
    BOOST_CHECK(std::find(snapPost->vPool.begin(), snapPost->vPool.end(), pkBanned) == snapPost->vPool.end());
    BOOST_CHECK(snapPost->setCoinLockKeys.count(pkBanned) == 0);
    BOOST_CHECK(std::find(snapPost->vPool.begin(), snapPost->vPool.end(), pkRevoked) == snapPost->vPool.end());
    for (const auto& mp : validMinerPks) {
        BOOST_CHECK(std::find(snapPost->vPool.begin(), snapPost->vPool.end(), mp) != snapPost->vPool.end());
        BOOST_CHECK(snapPost->setCoinLockKeys.count(mp) == 1);
    }

    // Verify SelectAdamNodes at height 16600 elects pkActive as coordinator and excludes pkBanned/pkRevoked from committee
    const uint256 seed16599 = uint256S("ccc1659900000000000000000000000000000000000000000000000000000003");
    {
        LOCK(cs_adam_seeds);
        CacheAdamSeedLocked(pIdx16599->GetBlockHash(), seed16599);
    }
    std::vector<CPubKey> vSelected;
    std::vector<CPubKey> vStandby;
    CPubKey coord;
    BOOST_REQUIRE(SelectAdamNodes(seed16599, Params().GetConsensus(), vSelected, coord, 16600, pcoinsTip, &vStandby, pIdx16599));
    BOOST_CHECK(coord == pkActive);
    BOOST_CHECK_EQUAL(vSelected.size(), 3U);
    BOOST_CHECK(std::find(vSelected.begin(), vSelected.end(), pkBanned) == vSelected.end());
    BOOST_CHECK(std::find(vSelected.begin(), vSelected.end(), pkRevoked) == vSelected.end());
    BOOST_CHECK(std::find(vStandby.begin(), vStandby.end(), pkBanned) == vStandby.end());
    BOOST_CHECK(std::find(vStandby.begin(), vStandby.end(), pkRevoked) == vStandby.end());
    for (const auto& spk : vSelected) {
        BOOST_CHECK(validMinerPks.count(spk) == 1);
    }
}

BOOST_AUTO_TEST_SUITE_END()
