// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "adam.h"
#include "adam/adam_internal.h"
#include "base58.h"
#include "chain.h"
#include "coins.h"
#include "consensus/merkle.h"
#include "consensus/validation.h"
#include "crypto/bls.h"
#include "crypto/musig2.h"
#include "evo/deterministicmns.h"
#include "hash.h"
#include "key.h"
#include "keystore.h"
#include "main.h"
#include "masternode.h"
#include "masternode-payments.h"
#include "netbase.h"
#include "policy/fees.h"
#include "primitives/block.h"
#include "primitives/transaction.h"
#include "script/interpreter.h"
#include "script/sign.h"
#include "script/standard.h"
#include "streams.h"
#include "txmempool.h"
#include "test/test_kristatech.h"

#ifdef ENABLE_WALLET
#include "activemasternodeconfig.h"
#include "base58.h"
#include "util.h"
#include "wallet/test/wallet_test_fixture.h"
#include "wallet/wallet.h"
#include <fstream>
#ifndef WIN32
#include <sys/stat.h>
#endif
#endif

#include <boost/test/unit_test.hpp>
#include <deque>

BOOST_FIXTURE_TEST_SUITE(dip3_tests, BasicTestingSetup)

static CTransaction BuildProRegTransaction(const COutPoint& collateralOut,
                                           const CService& addr,
                                           const CKey& ownerKey,
                                           const CBLSSecretKey& opSk,
                                           const CScript& scriptPayout,
                                           const COutPoint& feeInputOut)
{
    CMutableTransaction mtx;
    mtx.vin.push_back(CTxIn(feeInputOut));

    dip3::CProRegTx ptx;
    ptx.nVersion = 2;
    ptx.collateralOutpoint = collateralOut;
    ptx.addr = addr;
    ptx.pubKeyOwner = ownerKey.GetPubKey();
    ptx.blsPubKeyOperator = CBLSPubKey(opSk);
    BOOST_REQUIRE(ptx.blsPoP.SignPoP(opSk));
    ptx.keyIDVoting = ownerKey.GetPubKey().GetID();
    ptx.nOperatorReward = 500; // 5%
    ptx.scriptPayout = scriptPayout;
    ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtx));
    BOOST_REQUIRE(ownerKey.Sign(ptx.GetSignHash(), ptx.vchSig));

    mtx.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx)));
    return CTransaction(mtx);
}

BOOST_AUTO_TEST_CASE(dip3_proreg_rule8_multi_mn_same_ip)
{
    dip3::CDeterministicMNManager mgr(1 << 20, /*fMemory=*/true, /*fWipe=*/true);

    CCoinsView coinsDummy;
    CCoinsViewCache view(&coinsDummy);

    CKey owner1, owner2, owner3;
    owner1.MakeNewKey(true);
    owner2.MakeNewKey(true);
    owner3.MakeNewKey(true);

    CBLSSecretKey opSk1, opSk2;
    opSk1.MakeNewKey();
    opSk2.MakeNewKey();

    CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(20);
    COutPoint col1(GetRandHash(), 0);
    COutPoint col2(GetRandHash(), 0);
    COutPoint colImmature(GetRandHash(), 0);
    COutPoint fee1(GetRandHash(), 1);
    COutPoint fee2(GetRandHash(), 1);
    COutPoint fee3(GetRandHash(), 1);

    view.AddCoin(col1, Coin(CTxOut(colAmt, GetScriptForDestination(owner1.GetPubKey().GetID())), 1, false, false), false);
    view.AddCoin(col2, Coin(CTxOut(colAmt, GetScriptForDestination(owner2.GetPubKey().GetID())), 1, false, false), false);
    view.AddCoin(colImmature, Coin(CTxOut(colAmt, GetScriptForDestination(owner3.GetPubKey().GetID())), 15, false, false), false);
    view.AddCoin(fee1, Coin(CTxOut(1 * COIN, GetScriptForDestination(owner1.GetPubKey().GetID())), 1, false, false), false);
    view.AddCoin(fee2, Coin(CTxOut(1 * COIN, GetScriptForDestination(owner2.GetPubKey().GetID())), 1, false, false), false);
    view.AddCoin(fee3, Coin(CTxOut(1 * COIN, GetScriptForDestination(owner3.GetPubKey().GetID())), 1, false, false), false);

    CBlockIndex idxPrev;
    idxPrev.nHeight = 19;
    uint256 prevHash = GetRandHash();
    idxPrev.phashBlock = &prevHash;

    CValidationState stSeedPrev;
    BOOST_REQUIRE(mgr.ProcessBlock(CBlock(), &idxPrev, stSeedPrev, view, false));

    // 1. Register two MNs sharing the same IP (Rule 8)
    CService addr1 = LookupNumeric("192.168.10.50", 27999);
    CService addr2 = LookupNumeric("192.168.10.50", 28000);
    CTransaction tx1 = BuildProRegTransaction(col1, addr1, owner1, opSk1, GetScriptForDestination(owner1.GetPubKey().GetID()), fee1);
    CTransaction tx2 = BuildProRegTransaction(col2, addr2, owner2, opSk2, GetScriptForDestination(owner2.GetPubKey().GetID()), fee2);

    CBlock block1;
    block1.vtx.push_back(tx1);
    block1.vtx.push_back(tx2);

    CBlockIndex idx1;
    idx1.nHeight = 20;
    idx1.pprev = &idxPrev;
    uint256 b1Hash = GetRandHash();
    idx1.phashBlock = &b1Hash;

    CValidationState state;
    BOOST_CHECK(mgr.ProcessBlock(block1, &idx1, state, view, false));
    dip3::CDeterministicMNList list1 = mgr.GetListForBlock(&idx1);
    BOOST_CHECK_EQUAL(list1.GetAllMNsCount(), 2U);
    BOOST_CHECK_EQUAL(list1.GetValidMNsCount(), 2U);

    // 2. Reject immature collateral (<15 confs)
    CBLSSecretKey opSk3;
    opSk3.MakeNewKey();
    CTransaction txImmature = BuildProRegTransaction(colImmature, LookupNumeric("192.168.10.50", 28001), owner3, opSk3, GetScriptForDestination(owner3.GetPubKey().GetID()), fee3);
    CValidationState stateImm;
    BOOST_CHECK(!mgr.CheckSpecialTx(txImmature, &idx1, stateImm, view));
    BOOST_CHECK_EQUAL(stateImm.GetRejectReason(), "bad-protx-collateral-confs");

    // 3. Reject duplicate operator BLS key
    CTransaction txDupOp = BuildProRegTransaction(colImmature, LookupNumeric("192.168.10.50", 28002), owner3, opSk1, GetScriptForDestination(owner3.GetPubKey().GetID()), fee3);
    // Make colImmature mature by advancing idx1.nHeight
    CBlockIndex idxFuture;
    idxFuture.nHeight = 50;
    idxFuture.pprev = &idx1;
    uint256 bFutureHash = GetRandHash();
    idxFuture.phashBlock = &bFutureHash;
    CValidationState stateDup;
    BOOST_CHECK(!mgr.CheckSpecialTx(txDupOp, &idxFuture, stateDup, view, &list1));
    BOOST_CHECK_EQUAL(stateDup.GetRejectReason(), "bad-protx-dup-operator");
}

BOOST_AUTO_TEST_CASE(dip3_upserv_upreg_uprev_and_reorg_undo)
{
    dip3::CDeterministicMNManager mgr(1 << 20, /*fMemory=*/true, /*fWipe=*/true);

    CCoinsView coinsDummy;
    CCoinsViewCache view(&coinsDummy);

    CKey owner;
    owner.MakeNewKey(true);
    CBLSSecretKey opSk1, opSk2;
    opSk1.MakeNewKey();
    opSk2.MakeNewKey();

    CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(20);
    COutPoint col(GetRandHash(), 0);
    COutPoint fee1(GetRandHash(), 1);
    COutPoint fee2(GetRandHash(), 1);
    COutPoint fee3(GetRandHash(), 1);
    COutPoint fee4(GetRandHash(), 1);

    view.AddCoin(col, Coin(CTxOut(colAmt, GetScriptForDestination(owner.GetPubKey().GetID())), 1, false, false), false);
    view.AddCoin(fee1, Coin(CTxOut(1 * COIN, GetScriptForDestination(owner.GetPubKey().GetID())), 1, false, false), false);
    view.AddCoin(fee2, Coin(CTxOut(1 * COIN, GetScriptForDestination(owner.GetPubKey().GetID())), 1, false, false), false);
    view.AddCoin(fee3, Coin(CTxOut(1 * COIN, GetScriptForDestination(owner.GetPubKey().GetID())), 1, false, false), false);
    view.AddCoin(fee4, Coin(CTxOut(1 * COIN, GetScriptForDestination(owner.GetPubKey().GetID())), 1, false, false), false);

    CBlockIndex idxPrev;
    idxPrev.nHeight = 19;
    uint256 prevHash = GetRandHash();
    idxPrev.phashBlock = &prevHash;

    CValidationState stSeedPrev;
    BOOST_REQUIRE(mgr.ProcessBlock(CBlock(), &idxPrev, stSeedPrev, view, false));

    // Block 1: ProRegTx
    CTransaction txReg = BuildProRegTransaction(col, LookupNumeric("10.0.0.1", 27999), owner, opSk1, GetScriptForDestination(owner.GetPubKey().GetID()), fee1);
    CBlock block1;
    block1.vtx.push_back(txReg);
    CBlockIndex idx1;
    idx1.nHeight = 20;
    idx1.pprev = &idxPrev;
    uint256 b1Hash = GetRandHash();
    idx1.phashBlock = &b1Hash;

    CValidationState state;
    BOOST_REQUIRE(mgr.ProcessBlock(block1, &idx1, state, view, false));
    dip3::CDeterministicMNList list1 = mgr.GetListForBlock(&idx1);
    BOOST_REQUIRE_EQUAL(list1.GetValidMNsCount(), 1U);

    // Block 2: ProUpRevTx (operator revokes)
    CMutableTransaction mtxRev;
    mtxRev.vin.push_back(CTxIn(fee2));
    dip3::CProUpRevTx revTx;
    revTx.nVersion = 1;
    revTx.proTxHash = txReg.GetHash();
    revTx.nReason = 1;
    revTx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxRev));
    BOOST_REQUIRE(revTx.blsSig.Sign(opSk1, revTx.GetSignHash(), GetBLSDomainTag(BLSDomain::PROTX_UPREV)));
    mtxRev.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPREV, revTx)));

    CBlock block2;
    block2.vtx.push_back(CTransaction(mtxRev));
    CBlockIndex idx2;
    idx2.nHeight = 21;
    idx2.pprev = &idx1;
    uint256 b2Hash = GetRandHash();
    idx2.phashBlock = &b2Hash;

    BOOST_REQUIRE(mgr.ProcessBlock(block2, &idx2, state, view, false));
    dip3::CDeterministicMNList list2 = mgr.GetListForBlock(&idx2);
    BOOST_CHECK_EQUAL(list2.GetAllMNsCount(), 1U);
    BOOST_CHECK_EQUAL(list2.GetValidMNsCount(), 0U);
    BOOST_CHECK(list2.GetMN(txReg.GetHash())->state.IsRevoked());

    // Block 3: ProUpRegTx (owner assigns new operator opSk2)
    CMutableTransaction mtxUpReg;
    mtxUpReg.vin.push_back(CTxIn(fee3));
    dip3::CProUpRegTx upRegTx;
    upRegTx.nVersion = 2;
    upRegTx.proTxHash = txReg.GetHash();
    upRegTx.blsPubKeyOperator = CBLSPubKey(opSk2);
    BOOST_REQUIRE(upRegTx.blsPoP.SignPoP(opSk2));
    upRegTx.keyIDVoting = owner.GetPubKey().GetID();
    upRegTx.scriptPayout = GetScriptForDestination(owner.GetPubKey().GetID());
    upRegTx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxUpReg));
    BOOST_REQUIRE(owner.Sign(upRegTx.GetSignHash(), upRegTx.vchSig));
    mtxUpReg.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPREG, upRegTx)));

    CBlock block3;
    block3.vtx.push_back(CTransaction(mtxUpReg));
    CBlockIndex idx3;
    idx3.nHeight = 22;
    idx3.pprev = &idx2;
    uint256 b3Hash = GetRandHash();
    idx3.phashBlock = &b3Hash;

    {
        CValidationState stCooldown;
        BOOST_CHECK(!mgr.ProcessBlock(block3, &idx3, stCooldown, view, false));
        BOOST_CHECK_EQUAL(stCooldown.GetRejectReason(), "bad-proupreg-cooldown");
    }
    CBlock emptyGap;
    CBlockIndex idxGap;
    idxGap.nHeight = 119;
    idxGap.pprev = &idx2;
    uint256 bGapHash = GetRandHash();
    idxGap.phashBlock = &bGapHash;
    BOOST_REQUIRE(mgr.ProcessBlock(emptyGap, &idxGap, state, view, false));

    idx3.nHeight = 120;
    idx3.pprev = &idxGap;
    BOOST_REQUIRE(mgr.ProcessBlock(block3, &idx3, state, view, false));
    dip3::CDeterministicMNList list3 = mgr.GetListForBlock(&idx3);
    BOOST_CHECK_EQUAL(list3.GetValidMNsCount(), 1U);

    // Block 4: Spend collateral -> MN removed
    CMutableTransaction mtxSpend;
    mtxSpend.vin.push_back(CTxIn(col));
    mtxSpend.vout.push_back(CTxOut(colAmt - 1000, GetScriptForDestination(owner.GetPubKey().GetID())));

    CBlock block4;
    block4.vtx.push_back(CTransaction(mtxSpend));
    CBlockIndex idx4;
    idx4.nHeight = 121;
    idx4.pprev = &idx3;
    uint256 b4Hash = GetRandHash();
    idx4.phashBlock = &b4Hash;

    BOOST_REQUIRE(mgr.ProcessBlock(block4, &idx4, state, view, false));
    BOOST_CHECK_EQUAL(mgr.GetListForBlock(&idx4).GetAllMNsCount(), 0U);

    // Reorg UndoBlock(block4) restores list3 cleanly
    BOOST_REQUIRE(mgr.UndoBlock(block4, &idx4));
    BOOST_CHECK_EQUAL(mgr.GetListAtChainTip().GetValidMNsCount(), 1U);
    BOOST_CHECK_EQUAL(mgr.GetListForBlock(&idx3).GetValidMNsCount(), 1U);
}

BOOST_AUTO_TEST_CASE(dip3_v2_collateral_ownership_and_spend)
{
    dip3::CDeterministicMNManager mgr(1 << 20, /*fMemory=*/true, /*fWipe=*/true);

    CCoinsView coinsDummy;
    CCoinsViewCache view(&coinsDummy);

    CKey victimOwner, attackerOwner, feeKey;
    victimOwner.MakeNewKey(true);
    attackerOwner.MakeNewKey(true);
    feeKey.MakeNewKey(true);

    CBLSSecretKey opSk1, opSk2;
    opSk1.MakeNewKey();
    opSk2.MakeNewKey();

    CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(5005);
    COutPoint colVictim(GetRandHash(), 0);
    COutPoint fee1(GetRandHash(), 1);
    COutPoint fee2(GetRandHash(), 1);

    view.AddCoin(colVictim, Coin(CTxOut(colAmt, GetScriptForDestination(victimOwner.GetPubKey().GetID())), 4950, false, false), false);
    view.AddCoin(fee1, Coin(CTxOut(colAmt + 1 * COIN, GetScriptForDestination(feeKey.GetPubKey().GetID())), 4950, false, false), false);
    view.AddCoin(fee2, Coin(CTxOut(1 * COIN, GetScriptForDestination(feeKey.GetPubKey().GetID())), 4950, false, false), false);

    CBlockIndex idxPrev;
    idxPrev.nHeight = 5004;
    uint256 prevHash = GetRandHash();
    idxPrev.phashBlock = &prevHash;

    CValidationState stSeedPrev;
    BOOST_REQUIRE(mgr.ProcessBlock(CBlock(), &idxPrev, stSeedPrev, view, false));

    // 1. Hijack attempt on existing UTXO belonging to victimOwner, signed by attackerOwner
    CTransaction txHijack = BuildProRegTransaction(
        colVictim, LookupNumeric("198.51.100.10", 27999),
        attackerOwner, opSk1, GetScriptForDestination(attackerOwner.GetPubKey().GetID()), fee1);
    CValidationState stateHijack;
    BOOST_CHECK(!mgr.CheckSpecialTx(txHijack, &idxPrev, stateHijack, view));
    BOOST_CHECK_EQUAL(stateHijack.GetRejectReason(), "bad-protx-collateral-owner");

    // 2. Under UPGRADE_HARDENING_V2 (Block 1+), null-hash in-tx collateral ProRegTx is rejected so 15-conf collateral rule cannot be bypassed
    {
        CMutableTransaction mtxInTx;
        mtxInTx.vin.push_back(CTxIn(fee1));
        mtxInTx.vout.push_back(CTxOut(colAmt, GetScriptForDestination(attackerOwner.GetPubKey().GetID())));

        dip3::CProRegTx ptx;
        ptx.nVersion = 2;
        ptx.collateralOutpoint = COutPoint(uint256(), 0);
        ptx.addr = LookupNumeric("198.51.100.10", 27999);
        ptx.pubKeyOwner = attackerOwner.GetPubKey();
        ptx.blsPubKeyOperator = CBLSPubKey(opSk1);
        BOOST_REQUIRE(ptx.blsPoP.SignPoP(opSk1));
        ptx.keyIDVoting = attackerOwner.GetPubKey().GetID();
        ptx.nOperatorReward = 0;
        ptx.scriptPayout = GetScriptForDestination(attackerOwner.GetPubKey().GetID());
        ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxInTx));
        BOOST_REQUIRE(attackerOwner.Sign(ptx.GetSignHash(), ptx.vchSig));
        mtxInTx.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx)));

        CValidationState stateInTx;
        BOOST_CHECK(!mgr.CheckSpecialTx(CTransaction(mtxInTx), &idxPrev, stateInTx, view));
        BOOST_CHECK_EQUAL(stateInTx.GetRejectReason(), "bad-protx-collateral-null");
    }

    // 3. Same-block confirmed collateral registration + spend in same block -> rejected with bad-protx-collateral-spent-in-block
    {
        COutPoint colSame(GetRandHash(), 0);
        view.AddCoin(colSame, Coin(CTxOut(colAmt, GetScriptForDestination(attackerOwner.GetPubKey().GetID())), 4950, false, false), false);
        CTransaction txReg = BuildProRegTransaction(
            colSame, LookupNumeric("198.51.100.10", 27999),
            attackerOwner, opSk2, GetScriptForDestination(attackerOwner.GetPubKey().GetID()), fee2);

        CMutableTransaction mtxSpend;
        mtxSpend.vin.push_back(CTxIn(colSame));
        mtxSpend.vout.push_back(CTxOut(colAmt - 1000, GetScriptForDestination(attackerOwner.GetPubKey().GetID())));

        CBlock blockSameSpend;
        blockSameSpend.vtx.push_back(txReg);
        blockSameSpend.vtx.push_back(CTransaction(mtxSpend));

        CBlockIndex idxSame;
        idxSame.nHeight = 5005;
        idxSame.pprev = &idxPrev;
        uint256 hSame = GetRandHash();
        idxSame.phashBlock = &hSame;

        CValidationState stateSame;
        BOOST_CHECK(!mgr.ProcessBlock(blockSameSpend, &idxSame, stateSame, view, true));
        BOOST_CHECK_EQUAL(stateSame.GetRejectReason(), "bad-protx-collateral-spent-in-block");
    }
}

BOOST_AUTO_TEST_CASE(dip3_v2_bls_validation_and_operator_only_signing)
{
    // 1. Serialization validation rejects all-zero SK and invalid curve G1/G2 points
    {
        std::vector<unsigned char> zeroSk(32, 0x00);
        CDataStream ssSk(zeroSk, SER_NETWORK, PROTOCOL_VERSION);
        CBLSSecretKey sk;
        ssSk >> sk;
        BOOST_CHECK(!sk.IsValid());

        std::vector<unsigned char> badPkBytes(48, 0xFF);
        CDataStream ssPk(badPkBytes, SER_NETWORK, PROTOCOL_VERSION);
        CBLSPubKey pk;
        ssPk >> pk;
        BOOST_CHECK(!pk.IsValid());

        std::vector<unsigned char> badSigBytes(96, 0xEE);
        CDataStream ssSig(badSigBytes, SER_NETWORK, PROTOCOL_VERSION);
        CBLSSignature sig;
        ssSig >> sig;
        BOOST_CHECK(!sig.IsValid());
    }

    // 2. Pure Hot-Node BLS operator signing succeeds without Cold owner ECDSA signature
    {
        CBLSSecretKey opSk, wrongSk;
        opSk.MakeNewKey();
        wrongSk.MakeNewKey();
        CBLSPubKey opPk(opSk), wrongPk(wrongSk);

        const std::string sMsg = "ktdip3-v2-operator-sign";
        const std::string sWrong = "ktdip3-v2-wrong-hash";
        uint256 msgHash = Hash(sMsg.begin(), sMsg.end());
        uint256 wrongHash = Hash(sWrong.begin(), sWrong.end());
        std::vector<unsigned char> vchSig;
        BOOST_REQUIRE(SignBLSOperatorOnly(msgHash, opSk, vchSig));

        CBLSPubKey extractedPk;
        CBLSSignature extractedSig;
        BOOST_CHECK(VerifyDip3OperatorBLS(msgHash, opPk, vchSig, &extractedPk, &extractedSig));
        BOOST_CHECK(extractedPk == opPk);
        BOOST_CHECK(extractedSig.IsValid());

        CBLSPubKey selfContainedPk;
        BOOST_CHECK(VerifySelfContainedBLSSignedData(msgHash, vchSig, selfContainedPk));
        BOOST_CHECK(selfContainedPk == opPk);

        BOOST_CHECK(!VerifyDip3OperatorBLS(msgHash, wrongPk, vchSig));
        BOOST_CHECK(!VerifyDip3OperatorBLS(wrongHash, opPk, vchSig));
    }

    // 3. CheckProUpServTx validates scriptOperatorPayout at DIP3 v2 and preserves update
    {
        dip3::CDeterministicMNManager mgr(1 << 20, /*fMemory=*/true, /*fWipe=*/true);
        CCoinsView coinsDummy;
        CCoinsViewCache view(&coinsDummy);

        CKey owner, opPayKey;
        owner.MakeNewKey(true);
        opPayKey.MakeNewKey(true);
        CBLSSecretKey opSk;
        opSk.MakeNewKey();

        CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(5005);
        COutPoint col(GetRandHash(), 0);
        COutPoint fee1(GetRandHash(), 1);
        COutPoint fee2(GetRandHash(), 1);
        view.AddCoin(col, Coin(CTxOut(colAmt, GetScriptForDestination(owner.GetPubKey().GetID())), 4950, false, false), false);
        view.AddCoin(fee1, Coin(CTxOut(1 * COIN, GetScriptForDestination(owner.GetPubKey().GetID())), 4950, false, false), false);
        view.AddCoin(fee2, Coin(CTxOut(1 * COIN, GetScriptForDestination(owner.GetPubKey().GetID())), 4950, false, false), false);

        CBlockIndex idxPrev;
        idxPrev.nHeight = 5004;
        uint256 prevHash = GetRandHash();
        idxPrev.phashBlock = &prevHash;

        CValidationState stSeedPrev;
        BOOST_REQUIRE(mgr.ProcessBlock(CBlock(), &idxPrev, stSeedPrev, view, false));

        CTransaction txReg = BuildProRegTransaction(
            col, LookupNumeric("198.51.100.20", 27999),
            owner, opSk, GetScriptForDestination(owner.GetPubKey().GetID()), fee1);
        CBlock blk1;
        blk1.vtx.push_back(txReg);
        CBlockIndex idx1;
        idx1.nHeight = 5005;
        idx1.pprev = &idxPrev;
        uint256 h1 = GetRandHash();
        idx1.phashBlock = &h1;

        CValidationState st1;
        BOOST_REQUIRE(mgr.ProcessBlock(blk1, &idx1, st1, view, false));

        // Unspendable OP_RETURN operator payout rejected
        CMutableTransaction mtxBadServ;
        mtxBadServ.vin.push_back(CTxIn(fee2));
        dip3::CProUpServTx badServ;
        badServ.nVersion = 1;
        badServ.proTxHash = txReg.GetHash();
        badServ.addr = LookupNumeric("198.51.100.21", 27999);
        badServ.scriptOperatorPayout = CScript() << OP_RETURN << std::vector<unsigned char>{1, 2, 3};
        badServ.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxBadServ));
        BOOST_REQUIRE(badServ.blsSig.Sign(opSk, badServ.GetSignHash(), GetBLSDomainTag(BLSDomain::PROTX_UPSERV)));
        mtxBadServ.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPSERV, badServ)));

        CValidationState stBad;
        BOOST_CHECK(!mgr.CheckSpecialTx(CTransaction(mtxBadServ), &idx1, stBad, view));
        BOOST_CHECK_EQUAL(stBad.GetRejectReason(), "bad-proupserv-operator-payout");

        // Valid P2PKH operator payout accepted and stored
        CMutableTransaction mtxGoodServ;
        mtxGoodServ.vin.push_back(CTxIn(fee2));
        dip3::CProUpServTx goodServ;
        goodServ.nVersion = 1;
        goodServ.proTxHash = txReg.GetHash();
        goodServ.addr = LookupNumeric("198.51.100.21", 27999);
        goodServ.scriptOperatorPayout = GetScriptForDestination(opPayKey.GetPubKey().GetID());
        goodServ.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxGoodServ));
        BOOST_REQUIRE(goodServ.blsSig.Sign(opSk, goodServ.GetSignHash(), GetBLSDomainTag(BLSDomain::PROTX_UPSERV)));
        mtxGoodServ.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPSERV, goodServ)));

        CBlock blk2;
        blk2.vtx.push_back(CTransaction(mtxGoodServ));
        CBlockIndex idx2;
        idx2.nHeight = 5006;
        idx2.pprev = &idx1;
        uint256 h2 = GetRandHash();
        idx2.phashBlock = &h2;

        CValidationState stGood;
        BOOST_REQUIRE(mgr.ProcessBlock(blk2, &idx2, stGood, view, false));
        const dip3::CDeterministicMN* updated = mgr.GetListForBlock(&idx2).GetMN(txReg.GetHash());
        BOOST_REQUIRE(updated != nullptr);
        BOOST_CHECK(updated->state.scriptOperatorPayout == goodServ.scriptOperatorPayout);
    }
}

BOOST_AUTO_TEST_CASE(dip3_process_block_null_phashblock_just_check)
{
    dip3::CDeterministicMNManager mgr(1 << 20, /*fMemory=*/true, /*fWipe=*/true);

    CCoinsView coinsDummy;
    CCoinsViewCache view(&coinsDummy);

    CKey owner;
    owner.MakeNewKey(true);
    CBLSSecretKey opSk;
    opSk.MakeNewKey();

    CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(20);
    COutPoint col(GetRandHash(), 0);
    COutPoint fee1(GetRandHash(), 1);
    view.AddCoin(col, Coin(CTxOut(colAmt, GetScriptForDestination(owner.GetPubKey().GetID())), 1, false, false), false);
    view.AddCoin(fee1, Coin(CTxOut(1 * COIN, GetScriptForDestination(owner.GetPubKey().GetID())), 1, false, false), false);

    CBlockIndex idxRoot;
    idxRoot.nHeight = 19;
    uint256 rootHash = GetRandHash();
    idxRoot.phashBlock = &rootHash;

    CValidationState stSeedRoot;
    BOOST_REQUIRE(mgr.ProcessBlock(CBlock(), &idxRoot, stSeedRoot, view, false));

    // Commit one valid MN at idxPrev (height 20)
    CTransaction txReg = BuildProRegTransaction(col, LookupNumeric("10.0.0.1", 27999), owner, opSk, GetScriptForDestination(owner.GetPubKey().GetID()), fee1);
    CBlock blkPrev;
    blkPrev.vtx.push_back(txReg);
    CBlockIndex idxPrev;
    idxPrev.nHeight = 20;
    idxPrev.pprev = &idxRoot;
    uint256 prevHash = blkPrev.GetHash();
    idxPrev.phashBlock = &prevHash;

    CValidationState stPrev;
    BOOST_REQUIRE(mgr.ProcessBlock(blkPrev, &idxPrev, stPrev, view, /*fJustCheck=*/false));
    BOOST_REQUIRE_EQUAL(mgr.GetListAtChainTip().GetValidMNsCount(), 1U);

    // Dummy candidate CBlockIndex matching TestBlockValidity: phashBlock == nullptr
    CBlock blkCandidate;
    CBlockIndex idxDummy(blkCandidate);
    idxDummy.pprev = &idxPrev;
    idxDummy.nHeight = 21;
    BOOST_REQUIRE(idxDummy.phashBlock == nullptr);

    BOOST_CHECK_EQUAL(mgr.GetListForBlock(&idxDummy).GetAllMNsCount(), 0U);

    CValidationState stCheck;
    BOOST_CHECK(mgr.ProcessBlock(blkCandidate, &idxDummy, stCheck, view, /*fJustCheck=*/true));
    BOOST_CHECK(stCheck.IsValid());
    BOOST_CHECK(mgr.GetListAtChainTip().blockHash == prevHash);
    BOOST_CHECK_EQUAL(mgr.GetListAtChainTip().GetValidMNsCount(), 1U);
}

BOOST_AUTO_TEST_CASE(dip3_activation_heights_parity)
{
    for (const CBaseChainParams::Network net : {CBaseChainParams::MAIN, CBaseChainParams::TESTNET, CBaseChainParams::REGTEST}) {
        SelectParams(net);
        const Consensus::Params& consensus = Params().GetConsensus();
        BOOST_CHECK(consensus.NetworkUpgradeActive(1, Consensus::BASE_NETWORK));
        BOOST_CHECK_EQUAL(consensus.vUpgrades[Consensus::UPGRADE_MODELD].nActivationHeight, 200);
        BOOST_CHECK(!IsModelDActive(199));
        BOOST_CHECK(IsModelDActive(200));
        CBlockIndex idx199;
        idx199.nHeight = 199;
        BOOST_CHECK(!IsLlmqReceiptRequired(200, &idx199));
    }
    SelectParams(CBaseChainParams::MAIN);
}

BOOST_AUTO_TEST_CASE(dip3_faz3_canonical_payout_and_pose_lifecycle)
{
    dip3::CDeterministicMNManager mgr(1 << 20, /*fMemory=*/true, /*fWipe=*/true);
    CCoinsView coinsDummy;
    CCoinsViewCache view(&coinsDummy);

    CKey owner;
    owner.MakeNewKey(true);
    CBLSSecretKey opSk1, opSk2;
    opSk1.MakeNewKey();
    opSk2.MakeNewKey();

    CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(200);
    COutPoint col(GetRandHash(), 0);
    COutPoint fee1(GetRandHash(), 1);
    COutPoint fee2(GetRandHash(), 1);
    COutPoint fee3(GetRandHash(), 1);
    view.AddCoin(col, Coin(CTxOut(colAmt, GetScriptForDestination(owner.GetPubKey().GetID())), 100, false, false), false);
    view.AddCoin(fee1, Coin(CTxOut(1 * COIN, GetScriptForDestination(owner.GetPubKey().GetID())), 100, false, false), false);
    view.AddCoin(fee2, Coin(CTxOut(1 * COIN, GetScriptForDestination(owner.GetPubKey().GetID())), 100, false, false), false);
    view.AddCoin(fee3, Coin(CTxOut(1 * COIN, GetScriptForDestination(owner.GetPubKey().GetID())), 100, false, false), false);

    CBlockIndex idxPrev;
    idxPrev.nHeight = 199;
    uint256 prevHash = GetRandHash();
    idxPrev.phashBlock = &prevHash;

    CValidationState stSeedPrev;
    BOOST_REQUIRE(mgr.ProcessBlock(CBlock(), &idxPrev, stSeedPrev, view, false));

    // Non-canonical payout script (P2PK instead of canonical P2PKH/P2SH/P2TR) rejected in ProRegTx
    CScript nonCanonicalP2PK = CScript() << ToByteVector(owner.GetPubKey()) << OP_CHECKSIG;
    CTransaction txBadReg = BuildProRegTransaction(col, LookupNumeric("10.0.0.1", 27999), owner, opSk1, nonCanonicalP2PK, fee1);
    CValidationState stBadReg;
    BOOST_CHECK(!mgr.CheckSpecialTx(txBadReg, &idxPrev, stBadReg, view));
    BOOST_CHECK_EQUAL(stBadReg.GetRejectReason(), "bad-protx-payout-script");

    // Register with canonical P2PKH script
    CTransaction txReg = BuildProRegTransaction(col, LookupNumeric("10.0.0.1", 27999), owner, opSk1, GetScriptForDestination(owner.GetPubKey().GetID()), fee1);
    CBlock blkReg;
    blkReg.vtx.push_back(txReg);
    CBlockIndex idxReg;
    idxReg.nHeight = 200;
    idxReg.pprev = &idxPrev;
    uint256 hReg = GetRandHash();
    idxReg.phashBlock = &hReg;
    CValidationState stReg;
    BOOST_REQUIRE(mgr.ProcessBlock(blkReg, &idxReg, stReg, view, false));

    // Non-canonical operator payout rejected in ProUpServTx
    CMutableTransaction mtxBadServ;
    mtxBadServ.vin.push_back(CTxIn(fee2));
    dip3::CProUpServTx badServ;
    badServ.nVersion = 1;
    badServ.proTxHash = txReg.GetHash();
    badServ.addr = LookupNumeric("10.0.0.2", 27999);
    badServ.scriptOperatorPayout = nonCanonicalP2PK;
    badServ.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxBadServ));
    BOOST_REQUIRE(badServ.blsSig.Sign(opSk1, badServ.GetSignHash(), GetBLSDomainTag(BLSDomain::PROTX_UPSERV)));
    mtxBadServ.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPSERV, badServ)));
    CValidationState stBadServ;
    BOOST_CHECK(!mgr.CheckSpecialTx(CTransaction(mtxBadServ), &idxReg, stBadServ, view));
    BOOST_CHECK_EQUAL(stBadServ.GetRejectReason(), "bad-proupserv-operator-payout");

    // Non-canonical payout script rejected in ProUpRegTx
    CMutableTransaction mtxBadUpReg;
    mtxBadUpReg.vin.push_back(CTxIn(fee2));
    dip3::CProUpRegTx badUpReg;
    badUpReg.nVersion = 2;
    badUpReg.proTxHash = txReg.GetHash();
    badUpReg.blsPubKeyOperator = CBLSPubKey(opSk2);
    BOOST_REQUIRE(badUpReg.blsPoP.SignPoP(opSk2));
    badUpReg.keyIDVoting = owner.GetPubKey().GetID();
    badUpReg.scriptPayout = nonCanonicalP2PK;
    badUpReg.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxBadUpReg));
    BOOST_REQUIRE(owner.Sign(badUpReg.GetSignHash(), badUpReg.vchSig));
    mtxBadUpReg.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPREG, badUpReg)));
    CValidationState stBadUpReg;
    BOOST_CHECK(!mgr.CheckSpecialTx(CTransaction(mtxBadUpReg), &idxReg, stBadUpReg, view));
    BOOST_CHECK_EQUAL(stBadUpReg.GetRejectReason(), "bad-proupreg-payout-script");

    // KTIP-0016 PoSe lifecycle: 19 missed primary Coordinator blocks -> 95 penalty; 1 valid Coordinator-signed block -> 90;
    // 2 missed blocks -> 100 (PoSeBanned) -> ProUpServTx revival after cooldown
    const CBaseChainParams::Network prevNet = Params().NetworkID();
    CBlockIndex* const pOrigTip = chainActive.Tip();
    std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, /*fMemory=*/true, /*fWipe=*/true));
    dip3::CDeterministicMNManager& poseMgr = *deterministicMNManager;
    std::deque<uint256> vHashes;
    std::vector<CBlockIndex*> vIdxs;
    struct PoseCleanup {
        CBaseChainParams::Network net;
        CBlockIndex* origTip;
        std::unique_ptr<dip3::CDeterministicMNManager>& origM;
        std::deque<uint256>& hashes;
        std::vector<CBlockIndex*>& idxs;
        ~PoseCleanup() {
            BumpAdamStateGen();
            {
                LOCK(cs_recent_vrf_proofs);
                for (const uint256& h : hashes) {
                    mapBlockIndex.erase(h);
                    mapRecentVRFProofs.erase(h);
                }
            }
            chainActive.SetTip(origTip);
            for (CBlockIndex* p : idxs) delete p;
            deterministicMNManager = std::move(origM);
            SelectParams(net);
        }
    } poseCleanup{prevNet, pOrigTip, origMgr, vHashes, vIdxs};

    SelectParams(CBaseChainParams::REGTEST);

    auto makeDisklessIdx = [&](const CBlock& blk, CBlockIndex* pParent, int h) -> CBlockIndex* {
        vHashes.push_back(blk.GetHash());
        {
            LOCK(cs_recent_vrf_proofs);
            mapRecentVRFProofs[vHashes.back()] = blk.vAdamVRFProof;
        }
        CBlockIndex* idx = new CBlockIndex(blk);
        idx->nHeight = h;
        idx->pprev = pParent;
        auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), idx));
        idx->phashBlock = &(ins.first->first);
        idx->BuildSkip();
        vIdxs.push_back(idx);
        chainActive.SetTip(idx);
        view.SetBestBlock(vHashes.back());
        return idx;
    };

    // Seed parent block 199 and register sole MN owner at height 200 inside poseMgr
    CBlock blk199;
    blk199.nVersion = 12;
    blk199.nTime = 1795864000;
    blk199.nNonce = 199;
    CBlockIndex* pPosePrev = makeDisklessIdx(blk199, pOrigTip, 199);
    {
        CValidationState st;
        BOOST_REQUIRE(poseMgr.ProcessBlock(blk199, pPosePrev, st, view, false));
    }

    CBlock blk200;
    blk200.nVersion = 12;
    blk200.hashPrevBlock = pPosePrev->GetBlockHash();
    blk200.nTime = pPosePrev->nTime + 30;
    blk200.nNonce = 200;
    blk200.vtx.push_back(txReg);
    blk200.hashMerkleRoot = BlockMerkleRoot(blk200);
    CBlockIndex* pCursor = makeDisklessIdx(blk200, pPosePrev, 200);
    {
        CValidationState st;
        BOOST_REQUIRE(poseMgr.ProcessBlock(blk200, pCursor, st, view, false));
    }

    CBLSSecretKey wrongCoordSk;
    wrongCoordSk.MakeNewKey();
    auto pushPoseBlock = [&](bool signedByPrimaryCoord) {
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pCursor->GetBlockHash();
        blk.nTime = pCursor->nTime + 45;
        blk.nNonce = static_cast<uint32_t>(pCursor->nHeight + 1);
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << (pCursor->nHeight + 1) << OP_0));
        cb.vout.push_back(CTxOut(0, CScript()));
        blk.vtx.push_back(cb);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        const CBLSSecretKey& signerSk = signedByPrimaryCoord ? opSk1 : wrongCoordSk;
        BOOST_REQUIRE(SignBLSOperatorOnly(blk.GetHash(), signerSk, blk.vAdamCoordinatorSig, GetBLSDomainTag(BLSDomain::ADAM_COORD)));
        CBlockIndex* idx = makeDisklessIdx(blk, pCursor, pCursor->nHeight + 1);
        CValidationState st;
        BOOST_REQUIRE(poseMgr.ProcessBlock(blk, idx, st, view, false));
        pCursor = idx;
    };

    for (int i = 0; i < 19; ++i) {
        pushPoseBlock(false);
    }
    const dip3::CDeterministicMN* mnAt95 = poseMgr.GetListForBlock(pCursor).GetMN(txReg.GetHash());
    BOOST_REQUIRE(mnAt95 != nullptr);
    BOOST_CHECK_EQUAL(mnAt95->state.nPoSePenalty, 95);
    BOOST_CHECK(!mnAt95->state.IsBanned());

    pushPoseBlock(true); // Valid primary Coordinator signature decays penalty by 5 -> 90
    const dip3::CDeterministicMN* mnAt90 = poseMgr.GetListForBlock(pCursor).GetMN(txReg.GetHash());
    BOOST_REQUIRE(mnAt90 != nullptr);
    BOOST_CHECK_EQUAL(mnAt90->state.nPoSePenalty, 90);

    pushPoseBlock(false);
    pushPoseBlock(false); // Penalty reaches 100 -> PoSeBanned!
    const dip3::CDeterministicMN* mnBanned = poseMgr.GetListForBlock(pCursor).GetMN(txReg.GetHash());
    BOOST_REQUIRE(mnBanned != nullptr);
    BOOST_CHECK_EQUAL(mnBanned->state.nPoSePenalty, 100);
    BOOST_CHECK(mnBanned->state.IsBanned());
    BOOST_CHECK_EQUAL(poseMgr.GetListForBlock(pCursor).GetValidMNsCount(), 0U);

    // Early revive inside M-4 PoSe cooldown must fail; after advancing cooldown blocks it succeeds
    {
        CMutableTransaction mtxTooSoon;
        mtxTooSoon.vin.push_back(CTxIn(fee3));
        dip3::CProUpServTx tooSoonTx;
        tooSoonTx.nVersion = 1;
        tooSoonTx.proTxHash = txReg.GetHash();
        tooSoonTx.addr = LookupNumeric("10.0.0.1", 27999);
        tooSoonTx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxTooSoon));
        BOOST_REQUIRE(tooSoonTx.blsSig.Sign(opSk1, tooSoonTx.GetSignHash(), GetBLSDomainTag(BLSDomain::PROTX_UPSERV)));
        mtxTooSoon.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPSERV, tooSoonTx)));
        CValidationState stTooSoon;
        BOOST_CHECK(!poseMgr.CheckSpecialTx(CTransaction(mtxTooSoon), pCursor, stTooSoon, view));
        BOOST_CHECK_EQUAL(stTooSoon.GetRejectReason(), "bad-protx-pose-cooldown");
    }

    const int nCooldown = Params().GetConsensus().nPoseReviveCooldownBlocks;
    for (int i = 1; i < nCooldown; ++i) {
        CBlock blkEmpty;
        blkEmpty.nVersion = 12;
        blkEmpty.hashPrevBlock = pCursor->GetBlockHash();
        blkEmpty.nTime = pCursor->nTime + 30;
        blkEmpty.nNonce = static_cast<uint32_t>(pCursor->nHeight + 1);
        CBlockIndex* idx = makeDisklessIdx(blkEmpty, pCursor, pCursor->nHeight + 1);
        CValidationState st;
        BOOST_REQUIRE(poseMgr.ProcessBlock(blkEmpty, idx, st, view, false));
        pCursor = idx;
    }

    // Revive via ProUpServTx after cooldown expires
    CMutableTransaction mtxRevive;
    mtxRevive.vin.push_back(CTxIn(fee3));
    dip3::CProUpServTx reviveTx;
    reviveTx.nVersion = 1;
    reviveTx.proTxHash = txReg.GetHash();
    reviveTx.addr = LookupNumeric("10.0.0.1", 27999);
    reviveTx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxRevive));
    BOOST_REQUIRE(reviveTx.blsSig.Sign(opSk1, reviveTx.GetSignHash(), GetBLSDomainTag(BLSDomain::PROTX_UPSERV)));
    mtxRevive.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPSERV, reviveTx)));
    CBlock blkRevive;
    blkRevive.nVersion = 12;
    blkRevive.hashPrevBlock = pCursor->GetBlockHash();
    blkRevive.nTime = pCursor->nTime + 30;
    blkRevive.nNonce = static_cast<uint32_t>(pCursor->nHeight + 1);
    blkRevive.vtx.push_back(CTransaction(mtxRevive));
    blkRevive.hashMerkleRoot = BlockMerkleRoot(blkRevive);
    CBlockIndex* idxRevive = makeDisklessIdx(blkRevive, pCursor, pCursor->nHeight + 1);
    CValidationState stRevive;
    BOOST_REQUIRE(poseMgr.ProcessBlock(blkRevive, idxRevive, stRevive, view, false));

    const dip3::CDeterministicMN* mnRevived = poseMgr.GetListForBlock(idxRevive).GetMN(txReg.GetHash());
    BOOST_REQUIRE(mnRevived != nullptr);
    BOOST_CHECK(!mnRevived->state.IsBanned());
    BOOST_CHECK_EQUAL(mnRevived->state.nPoSePenalty, 0);
    BOOST_CHECK_EQUAL(poseMgr.GetListForBlock(idxRevive).GetValidMNsCount(), 1U);
}

#ifdef ENABLE_WALLET
BOOST_FIXTURE_TEST_CASE(wallet_mnmeta_persistence_encryption_and_migration, WalletTestingSetup)
{
    BOOST_REQUIRE(pwalletMain != nullptr);

    // 1. Store operator ECDSA+BLS keypair + mnmeta draft and verify persistence across reload
    CKey opKey1;
    opKey1.MakeNewKey(false);
    CBLSSecretKey opBls1 = DeriveBLSFromCKey(opKey1);
    BOOST_REQUIRE(opBls1.IsValid());

    CMasternodeWalletRecord rec;
    rec.collateralOutpoint = COutPoint(GetRandHash(), 0);
    rec.strAlias = "mn_alpha";
    rec.strService = "127.0.0.1:27999";
    rec.nOperatorRewardBps = 500;
    rec.strPayoutAddress = EncodeDestination(opKey1.GetPubKey().GetID());
    BOOST_REQUIRE(pwalletMain->StoreMasternodeOperatorKeyPair(opKey1, rec.operatorKeyID, rec.strOperatorBlsPubKey));
    BOOST_REQUIRE(!rec.operatorKeyID.IsNull());
    BOOST_REQUIRE(pwalletMain->AddOrUpdateMasternodeMeta(rec));

    BOOST_CHECK(pwalletMain->HasMasternodeAlias("mn_alpha"));
    BOOST_CHECK(pwalletMain->HasMasternodeOperatorKey(rec.collateralOutpoint));

    std::string aliasErr;
    BOOST_CHECK(!pwalletMain->SetMasternodeAlias(rec.collateralOutpoint, "bad alias", aliasErr));
    BOOST_CHECK(!pwalletMain->SetMasternodeAlias(rec.collateralOutpoint, "", aliasErr));
    BOOST_REQUIRE(pwalletMain->SetMasternodeAlias(rec.collateralOutpoint, "mn_beta", aliasErr));
    BOOST_CHECK(!pwalletMain->HasMasternodeAlias("mn_alpha"));
    BOOST_CHECK(pwalletMain->HasMasternodeAlias("mn_beta"));

    {
        CWallet reloaded(pwalletMain->strWalletFile);
        LOCK(reloaded.cs_wallet);
        BOOST_REQUIRE_EQUAL(CWalletDB(reloaded.strWalletFile).LoadWallet(&reloaded), DB_LOAD_OK);
        CMasternodeWalletRecord loadedRec;
        BOOST_REQUIRE(reloaded.GetMasternodeMeta(rec.collateralOutpoint, loadedRec));
        BOOST_CHECK_EQUAL(loadedRec.strAlias, "mn_beta");
        BOOST_CHECK_EQUAL(loadedRec.strService, "127.0.0.1:27999");
        BOOST_CHECK_EQUAL(loadedRec.strOperatorBlsPubKey, rec.strOperatorBlsPubKey);
        BOOST_CHECK(loadedRec.operatorKeyID == rec.operatorKeyID);
        BOOST_CHECK_EQUAL(loadedRec.nOperatorRewardBps, 500U);
        BOOST_CHECK(reloaded.HasMasternodeOperatorKey(rec.collateralOutpoint));

        CKey fetchedKey;
        CBLSSecretKey fetchedBls;
        BOOST_REQUIRE(reloaded.GetMasternodeOperatorKeys(rec.collateralOutpoint, fetchedKey, fetchedBls));
        BOOST_CHECK(fetchedKey == opKey1);
        BOOST_CHECK(std::memcmp(fetchedBls.begin(), opBls1.begin(), 32) == 0);
        fetchedBls.Reset();
    }

    // 2. EncryptWallet -> metadata accessible while locked, operator secrets strictly gated behind Unlock()
    BOOST_REQUIRE(pwalletMain->EncryptWallet(SecureString("MnMetaPass#2026")));
    BOOST_CHECK(pwalletMain->IsCrypted());
    BOOST_CHECK(pwalletMain->IsLocked());
    BOOST_CHECK(pwalletMain->HasMasternodeOperatorKey(rec.collateralOutpoint));
    {
        CKey lockedKey;
        CBLSSecretKey lockedBls;
        BOOST_CHECK(!pwalletMain->GetMasternodeOperatorKeys(rec.collateralOutpoint, lockedKey, lockedBls));
    }

    {
        CWallet reloadedEnc(pwalletMain->strWalletFile);
        LOCK(reloadedEnc.cs_wallet);
        BOOST_REQUIRE_EQUAL(CWalletDB(reloadedEnc.strWalletFile).LoadWallet(&reloadedEnc), DB_LOAD_OK);
        BOOST_CHECK(reloadedEnc.IsCrypted());
        BOOST_CHECK(reloadedEnc.IsLocked());

        CMasternodeWalletRecord loadedRec;
        BOOST_REQUIRE(reloadedEnc.GetMasternodeMetaByAlias("mn_beta", loadedRec));
        BOOST_CHECK(loadedRec.collateralOutpoint == rec.collateralOutpoint);

        CKey fetchedKey;
        CBLSSecretKey fetchedBls;
        BOOST_CHECK(!reloadedEnc.GetMasternodeOperatorKeys(rec.collateralOutpoint, fetchedKey, fetchedBls));
        BOOST_REQUIRE(reloadedEnc.Unlock(SecureString("MnMetaPass#2026")));
        BOOST_REQUIRE(reloadedEnc.GetMasternodeOperatorKeys(rec.collateralOutpoint, fetchedKey, fetchedBls));
        BOOST_CHECK(fetchedKey == opKey1);
        BOOST_CHECK(std::memcmp(fetchedBls.begin(), opBls1.begin(), 32) == 0);
        fetchedBls.Reset();
    }

    // 3. Two-phase legacy masternode.conf migration: locked (deferred secret import) -> unlocked (.migrated 0600)
    CKey legKey;
    legKey.MakeNewKey(false);
    CBLSSecretKey legBls = DeriveBLSFromCKey(legKey);
    CBLSPubKey legBlsPub(legBls);
    const std::string legWif = EncodeSecret(legKey);
    const uint256 legColTx = GetRandHash();
    const COutPoint legColOut(legColTx, 1);

    const fs::path legacyConfPath = pathTemp / "masternode.conf";
    {
        std::ofstream ofs(legacyConfPath.string(), std::ios::out | std::ios::trunc);
        BOOST_REQUIRE(ofs.good());
        ofs << "# legacy masternode.conf test fixture\n\n"
            << "mn_legacy 127.0.0.2:27999 " << legWif << " " << legColTx.ToString() << " 1\n";
        ofs.close();
    }

    // Phase A: Wallet locked -> metadata imported without private keys; legacy masternode.conf preserved (0600)
    BOOST_REQUIRE(pwalletMain->IsLocked());
    BOOST_REQUIRE(MigrateLegacyMasternodeConfToWallet(pwalletMain, legacyConfPath));
    BOOST_CHECK(fs::exists(legacyConfPath));
    BOOST_CHECK(!fs::exists(legacyConfPath.string() + ".migrated"));
#ifndef WIN32
    {
        struct stat st{};
        BOOST_REQUIRE_EQUAL(stat(legacyConfPath.string().c_str(), &st), 0);
        BOOST_CHECK_EQUAL(st.st_mode & 0777, static_cast<mode_t>(0600));
    }
#endif
    {
        CMasternodeWalletRecord legRec;
        BOOST_REQUIRE(pwalletMain->GetMasternodeMetaByAlias("mn_legacy", legRec));
        BOOST_CHECK(legRec.collateralOutpoint == legColOut);
        BOOST_CHECK_EQUAL(legRec.strService, "127.0.0.2:27999");
        BOOST_CHECK_EQUAL(legRec.strOperatorBlsPubKey, HexStr(legBlsPub.begin(), legBlsPub.end()));
        BOOST_CHECK(legRec.operatorKeyID.IsNull());
        BOOST_CHECK(!pwalletMain->HasMasternodeOperatorKey(legColOut));
    }

    // Phase B: Wallet unlocked -> keys encrypted/imported into wallet.dat & legacy file renamed to .migrated (0600)
    BOOST_REQUIRE(pwalletMain->Unlock(SecureString("MnMetaPass#2026")));
    BOOST_REQUIRE(MigrateLegacyMasternodeConfToWallet(pwalletMain, legacyConfPath));
    BOOST_CHECK(!fs::exists(legacyConfPath));
    const fs::path migratedConfPath(legacyConfPath.string() + ".migrated");
    BOOST_CHECK(fs::exists(migratedConfPath));
#ifndef WIN32
    {
        struct stat st{};
        BOOST_REQUIRE_EQUAL(stat(migratedConfPath.string().c_str(), &st), 0);
        BOOST_CHECK_EQUAL(st.st_mode & 0777, static_cast<mode_t>(0600));
    }
#endif
    {
        CMasternodeWalletRecord legRec;
        BOOST_REQUIRE(pwalletMain->GetMasternodeMetaByAlias("mn_legacy", legRec));
        BOOST_CHECK(!legRec.operatorKeyID.IsNull());
        BOOST_CHECK(pwalletMain->HasMasternodeOperatorKey(legColOut));
        CKey fetchedLegKey;
        CBLSSecretKey fetchedLegBls;
        BOOST_REQUIRE(pwalletMain->GetMasternodeOperatorKeys(legColOut, fetchedLegKey, fetchedLegBls));
        BOOST_CHECK(fetchedLegKey == legKey);
        BOOST_CHECK(std::memcmp(fetchedLegBls.begin(), legBls.begin(), 32) == 0);
        fetchedLegBls.Reset();
    }

    // 4. RemoveMasternodeMeta persistence across reload
    BOOST_REQUIRE(pwalletMain->RemoveMasternodeMeta(legColOut));
    BOOST_CHECK(!pwalletMain->HasMasternodeAlias("mn_legacy"));
    {
        CWallet reloadedAfterDelete(pwalletMain->strWalletFile);
        LOCK(reloadedAfterDelete.cs_wallet);
        BOOST_REQUIRE_EQUAL(CWalletDB(reloadedAfterDelete.strWalletFile).LoadWallet(&reloadedAfterDelete), DB_LOAD_OK);
        CMasternodeWalletRecord missingRec;
        BOOST_CHECK(!reloadedAfterDelete.GetMasternodeMeta(legColOut, missingRec));
        BOOST_CHECK(reloadedAfterDelete.GetMasternodeMeta(rec.collateralOutpoint, missingRec));
    }
}

BOOST_FIXTURE_TEST_CASE(wallet_mnmeta_prune_stale_on_zap, WalletTestingSetup)
{
    BOOST_REQUIRE(pwalletMain != nullptr);

    CKey opKeyLive;
    opKeyLive.MakeNewKey(false);
    CKey opKeyStale;
    opKeyStale.MakeNewKey(false);

    CMutableTransaction mtxLive;
    mtxLive.vin.emplace_back(COutPoint(GetRandHash(), 0));
    mtxLive.vout.emplace_back(4200 * COIN, GetScriptForDestination(opKeyLive.GetPubKey().GetID()));
    CWalletTx wtxLive(pwalletMain, CTransaction(mtxLive));
    BOOST_REQUIRE(pwalletMain->AddToWallet(wtxLive));

    CMasternodeWalletRecord recLive;
    recLive.collateralOutpoint = COutPoint(wtxLive.GetHash(), 0);
    recLive.strAlias = "mn_live";
    recLive.strService = "127.0.0.1:27999";
    BOOST_REQUIRE(pwalletMain->StoreMasternodeOperatorKeyPair(opKeyLive, recLive.operatorKeyID, recLive.strOperatorBlsPubKey));
    BOOST_REQUIRE(pwalletMain->AddOrUpdateMasternodeMeta(recLive));

    CMasternodeWalletRecord recStale;
    recStale.collateralOutpoint = COutPoint(GetRandHash(), 0);
    recStale.strAlias = "mn_stale";
    recStale.strService = "127.0.0.2:27999";
    BOOST_REQUIRE(pwalletMain->StoreMasternodeOperatorKeyPair(opKeyStale, recStale.operatorKeyID, recStale.strOperatorBlsPubKey));
    BOOST_REQUIRE(pwalletMain->AddOrUpdateMasternodeMeta(recStale));

    BOOST_CHECK_EQUAL(pwalletMain->PruneStaleMasternodeMeta(/*fDropAll=*/false), static_cast<size_t>(1));
    BOOST_CHECK(pwalletMain->HasMasternodeAlias("mn_live"));
    BOOST_CHECK(!pwalletMain->HasMasternodeAlias("mn_stale"));
    BOOST_CHECK(pwalletMain->HaveKey(recStale.operatorKeyID));

    {
        CWallet reloadedAfterSelective(pwalletMain->strWalletFile);
        LOCK(reloadedAfterSelective.cs_wallet);
        BOOST_REQUIRE_EQUAL(CWalletDB(reloadedAfterSelective.strWalletFile).LoadWallet(&reloadedAfterSelective), DB_LOAD_OK);
        CMasternodeWalletRecord tmpRec;
        BOOST_CHECK(reloadedAfterSelective.GetMasternodeMeta(recLive.collateralOutpoint, tmpRec));
        BOOST_CHECK(!reloadedAfterSelective.GetMasternodeMeta(recStale.collateralOutpoint, tmpRec));
        BOOST_CHECK(reloadedAfterSelective.HaveKey(recStale.operatorKeyID));
    }

    BOOST_CHECK_EQUAL(pwalletMain->PruneStaleMasternodeMeta(/*fDropAll=*/true), static_cast<size_t>(1));
    BOOST_CHECK(!pwalletMain->HasMasternodeAlias("mn_live"));
    BOOST_CHECK(pwalletMain->HaveKey(recLive.operatorKeyID));

    {
        CWallet reloadedAfterDropAll(pwalletMain->strWalletFile);
        LOCK(reloadedAfterDropAll.cs_wallet);
        BOOST_REQUIRE_EQUAL(CWalletDB(reloadedAfterDropAll.strWalletFile).LoadWallet(&reloadedAfterDropAll), DB_LOAD_OK);
        CMasternodeWalletRecord tmpRec;
        BOOST_CHECK(!reloadedAfterDropAll.GetMasternodeMeta(recLive.collateralOutpoint, tmpRec));
        BOOST_CHECK(reloadedAfterDropAll.HaveKey(recLive.operatorKeyID));
    }
}

BOOST_FIXTURE_TEST_CASE(dip3_wallet_revive_and_protx_fee_padding, WalletTestingSetup)
{
    BOOST_REQUIRE(pwalletMain != nullptr);

    CBlockIndex* pOrigTip = nullptr;
    {
        LOCK(cs_main);
        pOrigTip = chainActive.Tip();
    }
    BOOST_REQUIRE(pOrigTip != nullptr);

    std::vector<uint256> vHashes;
    std::vector<CBlockIndex*> vIdxs;
    std::vector<COutPoint> vCoinsAdded;
    std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
    const CFeeRate origPayTxFee = payTxFee;
    const bool origSendFree = fSendFreeTransactions;

    struct ReviveTestCleanup {
        CBlockIndex* origTip;
        std::unique_ptr<dip3::CDeterministicMNManager> origMgr;
        CFeeRate origFee;
        bool origSendFree;
        std::vector<uint256>& hashes;
        std::vector<CBlockIndex*>& idxs;
        std::vector<COutPoint>& coins;
        ~ReviveTestCleanup()
        {
            LOCK(cs_main);
            mempool.clear();
            deterministicMNManager = std::move(origMgr);
            chainActive.SetTip(origTip);
            if (origTip && origTip->phashBlock && pcoinsTip) {
                pcoinsTip->SetBestBlock(origTip->GetBlockHash());
            }
            {
                LOCK(cs_recent_vrf_proofs);
                for (const uint256& h : hashes) {
                    mapBlockIndex.erase(h);
                    mapRecentVRFProofs.erase(h);
                }
            }
            if (pcoinsTip) {
                for (const COutPoint& out : coins) {
                    pcoinsTip->SpendCoin(out);
                }
            }
            for (CBlockIndex* p : idxs) {
                delete p;
            }
            payTxFee = origFee;
            fSendFreeTransactions = origSendFree;
        }
    } cleanup{pOrigTip, std::move(origMgr), origPayTxFee, origSendFree, vHashes, vIdxs, vCoinsAdded};

    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, /*fMemory=*/true, /*fWipe=*/true));
    payTxFee = CFeeRate(0);
    fSendFreeTransactions = false;

    auto makeDisklessIdx = [&](const CBlock& blk, CBlockIndex* pParent, int h) -> CBlockIndex* {
        LOCK(cs_main);
        vHashes.push_back(blk.GetHash());
        {
            LOCK(cs_recent_vrf_proofs);
            mapRecentVRFProofs[vHashes.back()] = blk.vAdamVRFProof;
        }
        CBlockIndex* idx = new CBlockIndex(blk);
        idx->nHeight = h;
        idx->pprev = pParent;
        auto ins = mapBlockIndex.insert(std::make_pair(vHashes.back(), idx));
        idx->phashBlock = &(ins.first->first);
        idx->BuildSkip();
        vIdxs.push_back(idx);
        chainActive.SetTip(idx);
        pcoinsTip->SetBestBlock(vHashes.back());
        return idx;
    };

    CKey ownerKey;
    ownerKey.MakeNewKey(true);
    CKey walletKey;
    walletKey.MakeNewKey(true);
    CBLSSecretKey opSk, wrongOpSk;
    opSk.MakeNewKey();
    wrongOpSk.MakeNewKey();

    {
        LOCK(pwalletMain->cs_wallet);
        BOOST_REQUIRE(pwalletMain->AddKeyPubKey(walletKey, walletKey.GetPubKey()));
    }

    const int startH = pOrigTip->nHeight + 1;
    COutPoint colOut(GetRandHash(), 0);
    COutPoint feeRegOut(GetRandHash(), 1);
    {
        LOCK(cs_main);
        CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(startH + 20);
        pcoinsTip->AddCoin(colOut, Coin(CTxOut(colAmt, GetScriptForDestination(ownerKey.GetPubKey().GetID())), startH, false, false), true);
        pcoinsTip->AddCoin(feeRegOut, Coin(CTxOut(1 * COIN, GetScriptForDestination(ownerKey.GetPubKey().GetID())), startH, false, false), true);
        vCoinsAdded.push_back(colOut);
        vCoinsAdded.push_back(feeRegOut);
    }

    CBlockIndex* pCursor = pOrigTip;
    for (int h = startH; h < startH + 19; ++h) {
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pCursor->GetBlockHash();
        blk.nTime = pCursor->nTime + 30;
        blk.nNonce = static_cast<uint32_t>(h);
        CBlockIndex* idx = makeDisklessIdx(blk, pCursor, h);
        CValidationState st;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, idx, st, *pcoinsTip, false));
        pCursor = idx;
    }

    const CService addr = LookupNumeric("198.51.100.10", 27999);
    const CScript spkPayout = GetScriptForDestination(ownerKey.GetPubKey().GetID());
    const CTransaction txReg = BuildProRegTransaction(colOut, addr, ownerKey, opSk, spkPayout, feeRegOut);
    const uint256 proTxHash = txReg.GetHash();
    {
        CBlock blkReg;
        blkReg.nVersion = 12;
        blkReg.hashPrevBlock = pCursor->GetBlockHash();
        blkReg.nTime = pCursor->nTime + 30;
        blkReg.nNonce = static_cast<uint32_t>(pCursor->nHeight + 1);
        blkReg.vtx.push_back(txReg);
        blkReg.hashMerkleRoot = BlockMerkleRoot(blkReg);
        CBlockIndex* idxReg = makeDisklessIdx(blkReg, pCursor, pCursor->nHeight + 1);
        CValidationState st;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blkReg, idxReg, st, *pcoinsTip, false));
        pCursor = idxReg;
    }

    auto pushEmptyBlock = [&](const CBLSSecretKey& signerSk) {
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pCursor->GetBlockHash();
        blk.nTime = pCursor->nTime + 30;
        blk.nNonce = static_cast<uint32_t>(pCursor->nHeight + 1);
        CMutableTransaction cb;
        cb.vin.push_back(CTxIn(COutPoint(), CScript() << (pCursor->nHeight + 1) << OP_0));
        cb.vout.push_back(CTxOut(0, CScript()));
        blk.vtx.push_back(cb);
        blk.hashMerkleRoot = BlockMerkleRoot(blk);
        BOOST_REQUIRE(SignBLSOperatorOnly(blk.GetHash(), signerSk, blk.vAdamCoordinatorSig, GetBLSDomainTag(BLSDomain::ADAM_COORD)));
        CBlockIndex* idx = makeDisklessIdx(blk, pCursor, pCursor->nHeight + 1);
        CValidationState st;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, idx, st, *pcoinsTip, false));
        pCursor = idx;
    };

    // Mark MN PoSeBanned at current height (20 * 5 = 100 penalty)
    {
        dip3::CDeterministicMNList banList = deterministicMNManager->GetListAtChainTip();
        for (int i = 0; i < 20; ++i) {
            deterministicMNManager->ApplyPoSePunishment(banList, proTxHash, 5, pCursor->nHeight);
        }
        BOOST_REQUIRE(deterministicMNManager->CommitBlockList(pCursor->GetBlockHash(), banList, uint256()));
    }
    const dip3::CDeterministicMN* bannedMn = deterministicMNManager->GetListAtChainTip().GetMN(proTxHash);
    BOOST_REQUIRE(bannedMn != nullptr);
    BOOST_REQUIRE(bannedMn->state.IsBanned());

    // Add low-priority confirmed funding UTXO (0.1 KRISTA) so AllowFree stays strictly false
    CMutableTransaction mtxFee;
    mtxFee.vin.push_back(CTxIn(COutPoint(GetRandHash(), 0)));
    mtxFee.vout.push_back(CTxOut(10 * CENT, GetScriptForDestination(walletKey.GetPubKey().GetID())));
    CWalletTx wtxFee(pwalletMain, CTransaction(mtxFee));
    wtxFee.hashBlock = pCursor->pprev->GetBlockHash();
    wtxFee.nIndex = 0;
    {
        LOCK2(cs_main, pwalletMain->cs_wallet);
        BOOST_REQUIRE(pwalletMain->LoadToWallet(wtxFee));
        COutPoint feeWalletOut(wtxFee.GetHash(), 0);
        pcoinsTip->AddCoin(feeWalletOut, Coin(mtxFee.vout[0], pCursor->pprev->nHeight, false, false), true);
        vCoinsAdded.push_back(feeWalletOut);
    }

    // 1. Inside cooldown -> rejected with clear cooldown message
    std::string txHashOut, errOut;
    BOOST_CHECK(!UpdateDip3ServiceFromWallet(proTxHash, addr, opSk, txHashOut, errOut));
    BOOST_CHECK(errOut.find("cooldown") != std::string::npos);

    // Advance past nPoseReviveCooldownBlocks
    const int nCooldown = Params().GetConsensus().nPoseReviveCooldownBlocks;
    for (int i = 0; i < nCooldown; ++i) {
        pushEmptyBlock(wrongOpSk);
    }

    // 2. Wrong operator BLS secret key -> rejected cleanly
    BOOST_CHECK(!UpdateDip3ServiceFromWallet(proTxHash, addr, wrongOpSk, txHashOut, errOut));
    BOOST_CHECK(errOut.find("does not match") != std::string::npos);

    // 3. Valid operator BLS key with payTxFee == 0 -> succeeds and satisfies minRelayTxFee
    const CService newAddr = LookupNumeric("198.51.100.20", 27999);
    BOOST_REQUIRE_MESSAGE(UpdateDip3ServiceFromWallet(proTxHash, newAddr, opSk, txHashOut, errOut), errOut);
    const uint256 reviveTxId = uint256S(txHashOut);
    BOOST_REQUIRE(!reviveTxId.IsNull());
    {
        LOCK(mempool.cs);
        auto it = mempool.mapTx.find(reviveTxId);
        BOOST_REQUIRE(it != mempool.mapTx.end());
        BOOST_CHECK_GE(it->GetFee(), ::minRelayTxFee.GetFee(it->GetTxSize()));
    }

    // 4. Duplicate revive while already pending in mempool -> rejected cleanly
    std::string txHashOut2, errOut2;
    BOOST_CHECK(!UpdateDip3ServiceFromWallet(proTxHash, newAddr, opSk, txHashOut2, errOut2));
    BOOST_CHECK(errOut2.find("pending in the mempool") != std::string::npos);
}
#endif // ENABLE_WALLET

BOOST_AUTO_TEST_CASE(dip3_fail_closed_missing_parent_evodb)
{
    // H-7: Missing DIP3 parent state in evodb must fail closed with an error rather than synthesizing an empty list
    dip3::CDeterministicMNManager mgr(1 << 20, /*fMemory=*/true, /*fWipe=*/true);
    CCoinsView coinsDummy;
    CCoinsViewCache view(&coinsDummy);

    CBlockIndex idxMissingParent;
    idxMissingParent.nHeight = 1; // DIP3 always active from genesis/block 1, but never stored in mgr
    uint256 missingParentHash = GetRandHash();
    idxMissingParent.phashBlock = &missingParentHash;
    BOOST_CHECK(!mgr.HasListForBlock(missingParentHash));
    BOOST_CHECK(!mgr.SetTipBlockHash(missingParentHash));

    CBlockIndex idxChild;
    idxChild.nHeight = 2;
    idxChild.pprev = &idxMissingParent;
    uint256 childHash = GetRandHash();
    idxChild.phashBlock = &childHash;

    CValidationState stateCommit;
    BOOST_CHECK(!mgr.ProcessBlock(CBlock(), &idxChild, stateCommit, view, /*fJustCheck=*/false));
    BOOST_CHECK(stateCommit.IsError());
    BOOST_CHECK(!stateCommit.IsInvalid());

    CValidationState stateJustCheck;
    BOOST_CHECK(!mgr.ProcessBlock(CBlock(), &idxChild, stateJustCheck, view, /*fJustCheck=*/true));
    BOOST_CHECK(stateJustCheck.IsError());
    BOOST_CHECK(!stateJustCheck.IsInvalid());
}

BOOST_AUTO_TEST_CASE(dip3_mempool_protx_secondary_index_lifecycle)
{
    // H-12: Verify CTxMemPool secondary ProTx indices stay consistent across add, remove, and clear
    CTxMemPool pool(CFeeRate(0));
    TestMemPoolEntryHelper entry;

    CKey owner;
    owner.MakeNewKey(true);
    CBLSSecretKey opSk;
    opSk.MakeNewKey();
    const COutPoint col(GetRandHash(), 0);
    const COutPoint fee1(GetRandHash(), 1);
    const COutPoint fee2(GetRandHash(), 1);
    const CScript payout = GetScriptForDestination(owner.GetPubKey().GetID());

    const CTransaction txReg = BuildProRegTransaction(
        col, LookupNumeric("198.51.100.30", 27999), owner, opSk, payout, fee1);
    CMutableTransaction mtxReg(txReg);

    CMutableTransaction mtxServ;
    mtxServ.vin.push_back(CTxIn(fee2));
    dip3::CProUpServTx servTx;
    servTx.nVersion = 1;
    servTx.proTxHash = txReg.GetHash();
    servTx.addr = LookupNumeric("198.51.100.31", 27999);
    servTx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxServ));
    BOOST_REQUIRE(servTx.blsSig.Sign(opSk, servTx.GetSignHash(), GetBLSDomainTag(BLSDomain::PROTX_UPSERV)));
    mtxServ.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPSERV, servTx)));
    const CTransaction txServ(mtxServ);

    BOOST_REQUIRE(pool.addUnchecked(txReg.GetHash(), entry.Fee(10000).FromTx(mtxReg)));
    BOOST_REQUIRE(pool.addUnchecked(txServ.GetHash(), entry.Fee(10000).FromTx(mtxServ)));

    const CPubKey ownerPk = owner.GetPubKey();
    const std::vector<unsigned char> ownerBytes(ownerPk.begin(), ownerPk.end());
    const CBLSPubKey opPk(opSk);
    const std::vector<unsigned char> opBytes(opPk.begin(), opPk.end());

    BOOST_CHECK_EQUAL(pool.setProTxIds.size(), 2U);
    BOOST_CHECK_EQUAL(pool.setProTxIds.count(txReg.GetHash()), 1U);
    BOOST_CHECK_EQUAL(pool.setProTxIds.count(txServ.GetHash()), 1U);
    BOOST_CHECK_EQUAL(pool.mapProRegByCollateral.at(col).count(txReg.GetHash()), 1U);
    BOOST_CHECK_EQUAL(pool.mapProRegByOwner.at(ownerBytes).count(txReg.GetHash()), 1U);
    BOOST_CHECK_EQUAL(pool.mapProByOperator.at(opBytes).count(txReg.GetHash()), 1U);
    BOOST_CHECK_EQUAL(pool.mapProUpByTarget.at(txReg.GetHash()).count(txServ.GetHash()), 1U);

    std::list<CTransaction> removed;
    pool.remove(txServ, removed, true);
    BOOST_CHECK_EQUAL(removed.size(), 1U);
    BOOST_CHECK_EQUAL(pool.setProTxIds.size(), 1U);
    BOOST_CHECK_EQUAL(pool.setProTxIds.count(txServ.GetHash()), 0U);
    BOOST_CHECK_EQUAL(pool.mapProUpByTarget.count(txReg.GetHash()), 0U);
    BOOST_CHECK_EQUAL(pool.mapProRegByCollateral.count(col), 1U);

    pool.clear();
    BOOST_CHECK(pool.setProTxIds.empty());
    BOOST_CHECK(pool.mapProTxMetaByTxid.empty());
    BOOST_CHECK(pool.mapProRegByCollateral.empty());
    BOOST_CHECK(pool.mapProRegByOwner.empty());
    BOOST_CHECK(pool.mapProByOperator.empty());
    BOOST_CHECK(pool.mapProUpByTarget.empty());
}

BOOST_FIXTURE_TEST_CASE(dip3_mempool_protx_eviction_requires_valid_tx, TestingSetup)
{
    // H-12: An invalid collateral-spending transaction must NOT evict a valid pending ProRegTx;
    // only after CheckInputs (STANDARD + MANDATORY) passes may conflicting ProTx entries be evicted.
    LOCK(cs_main);

    std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
    CBlockIndex* origTip = chainActive.Tip();
    std::vector<std::pair<uint256, CBlockIndex*>> addedBlocks;
    std::vector<COutPoint> addedCoins;

    struct CleanupGuard {
        std::unique_ptr<dip3::CDeterministicMNManager>& origMgr;
        CBlockIndex*& origTip;
        std::vector<std::pair<uint256, CBlockIndex*>>& addedBlocks;
        std::vector<COutPoint>& addedCoins;
        ~CleanupGuard() {
            mempool.clear();
            for (const COutPoint& out : addedCoins) {
                if (pcoinsTip) pcoinsTip->SpendCoin(out);
            }
            chainActive.SetTip(origTip);
            for (const auto& kv : addedBlocks) {
                mapBlockIndex.erase(kv.first);
                delete kv.second;
            }
            deterministicMNManager = std::move(origMgr);
        }
    } cleanup{origMgr, origTip, addedBlocks, addedCoins};

    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, /*fMemory=*/true, /*fWipe=*/true));
    BOOST_REQUIRE(origTip != nullptr);

    CBlockIndex* pCursor = origTip;
    for (int h = origTip->nHeight + 1; h <= 25; ++h) {
        CBlock blk;
        blk.nVersion = 12;
        blk.hashPrevBlock = pCursor->GetBlockHash();
        blk.nTime = pCursor->nTime + 30;
        uint256 bHash = GetRandHash();
        auto* pIdx = new CBlockIndex();
        pIdx->nHeight = h;
        pIdx->pprev = pCursor;
        pIdx->nTime = blk.nTime;
        pIdx->BuildSkip();
        auto ins = mapBlockIndex.emplace(bHash, pIdx);
        pIdx->phashBlock = &(ins.first->first);
        addedBlocks.emplace_back(bHash, pIdx);
        chainActive.SetTip(pIdx);
        CValidationState st;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk, pIdx, st, *pcoinsTip, false));
        pCursor = pIdx;
    }

    CKey ownerKey, wrongKey;
    ownerKey.MakeNewKey(true);
    wrongKey.MakeNewKey(true);
    CBasicKeyStore ownerStore, wrongStore;
    BOOST_REQUIRE(ownerStore.AddKey(ownerKey));
    BOOST_REQUIRE(wrongStore.AddKey(wrongKey));

    CBLSSecretKey opSk;
    opSk.MakeNewKey();

    const CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(26);
    const CScript ownerSpk = GetScriptForDestination(ownerKey.GetPubKey().GetID());
    const COutPoint colOut(GetRandHash(), 0);
    const COutPoint feeOut(GetRandHash(), 1);
    pcoinsTip->AddCoin(colOut, Coin(CTxOut(colAmt, ownerSpk), 1, false, false), false);
    pcoinsTip->AddCoin(feeOut, Coin(CTxOut(1 * COIN, ownerSpk), 1, false, false), false);
    addedCoins.push_back(colOut);
    addedCoins.push_back(feeOut);

    // 1. Accept valid ProRegTx referencing colOut into mempool
    CMutableTransaction mtxReg;
    mtxReg.vin.push_back(CTxIn(feeOut));
    mtxReg.vout.push_back(CTxOut(1 * COIN - 20000, ownerSpk));
    dip3::CProRegTx ptx;
    ptx.nVersion = 2;
    ptx.collateralOutpoint = colOut;
    ptx.addr = LookupNumeric("198.51.100.40", 27999);
    ptx.pubKeyOwner = ownerKey.GetPubKey();
    ptx.blsPubKeyOperator = CBLSPubKey(opSk);
    BOOST_REQUIRE(ptx.blsPoP.SignPoP(opSk));
    ptx.keyIDVoting = ownerKey.GetPubKey().GetID();
    ptx.nOperatorReward = 500;
    ptx.scriptPayout = ownerSpk;
    ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxReg));
    BOOST_REQUIRE(ownerKey.Sign(ptx.GetSignHash(), ptx.vchSig));
    mtxReg.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx)));
    BOOST_REQUIRE(SignSignature(ownerStore, ownerSpk, mtxReg, 0, 1 * COIN, SIGHASH_ALL));

    CValidationState stReg;
    bool missing = false;
    BOOST_REQUIRE(AcceptToMemoryPool(mempool, stReg, CTransaction(mtxReg), false, &missing, true, false, true));
    const uint256 regHash = mtxReg.GetHash();
    BOOST_REQUIRE(mempool.exists(regHash));
    BOOST_REQUIRE_EQUAL(mempool.mapProRegByCollateral.count(colOut), 1U);

    // 2. Submit an INVALID transaction attempting to spend colOut (bad signature)
    CMutableTransaction mtxBadSpend;
    mtxBadSpend.vin.push_back(CTxIn(colOut));
    mtxBadSpend.vout.push_back(CTxOut(colAmt - 20000, ownerSpk));
    // Push wrong-key signature that passes PUSHONLY/SigArgsExpected but fails CheckInputs
    BOOST_REQUIRE(SignSignature(wrongStore, GetScriptForDestination(wrongKey.GetPubKey().GetID()), mtxBadSpend, 0, colAmt, SIGHASH_ALL));

    CValidationState stBad;
    missing = false;
    BOOST_CHECK(!AcceptToMemoryPool(mempool, stBad, CTransaction(mtxBadSpend), false, &missing, true, false, true));
    BOOST_CHECK(mempool.exists(regHash));
    BOOST_CHECK_EQUAL(mempool.mapProRegByCollateral.count(colOut), 1U);

    // 3. Submit a VALID transaction spending colOut -> must be accepted and evict pending ProRegTx
    CMutableTransaction mtxGoodSpend;
    mtxGoodSpend.vin.push_back(CTxIn(colOut));
    mtxGoodSpend.vout.push_back(CTxOut(colAmt - 20000, ownerSpk));
    BOOST_REQUIRE(SignSignature(ownerStore, ownerSpk, mtxGoodSpend, 0, colAmt, SIGHASH_ALL));

    CValidationState stGood;
    missing = false;
    BOOST_CHECK(AcceptToMemoryPool(mempool, stGood, CTransaction(mtxGoodSpend), false, &missing, true, false, true));
    BOOST_CHECK(!mempool.exists(regHash));
    BOOST_CHECK(mempool.exists(mtxGoodSpend.GetHash()));
    BOOST_CHECK_EQUAL(mempool.mapProRegByCollateral.count(colOut), 0U);
}

BOOST_AUTO_TEST_CASE(dip3_phase2_hardening_regression_test)
{
    // 1. M-6: All 10 non-legacy BLS domain tags under V3 must be non-empty and pairwise distinct, and cross-domain verification must fail
    const BLSDomain v3Domains[10] = {
        BLSDomain::ADAM_VRF,
        BLSDomain::ADAM_COORD,
        BLSDomain::ADAM_SOL,
        BLSDomain::LLMQ_BLOCK,
        BLSDomain::LLMQ_TREASURY,
        BLSDomain::POS_BLOCK,
        BLSDomain::POS_COORD_REQ,
        BLSDomain::PROTX_UPSERV,
        BLSDomain::PROTX_UPREV,
        BLSDomain::PROTX_POP
    };
    std::set<std::string> setTags;
    for (BLSDomain d : v3Domains) {
        const std::string& tag = GetBLSDomainTag(d);
        BOOST_CHECK(!tag.empty());
        BOOST_CHECK(setTags.insert(tag).second);
    }
    BOOST_CHECK_EQUAL(setTags.size(), 10U);
    BOOST_CHECK_NE(GetBLSDomainTag(BLSDomain::ADAM_VRF), BLS_DST);

    CBLSSecretKey blsSk1, blsSk2;
    blsSk1.MakeNewKey();
    blsSk2.MakeNewKey();
    const uint256 mHash = GetRandHash();
    CBLSSignature sigVrf;
    BOOST_REQUIRE(sigVrf.Sign(blsSk1, mHash, GetBLSDomainTag(BLSDomain::ADAM_VRF)));
    BOOST_CHECK(sigVrf.Verify(CBLSPubKey(blsSk1), mHash, GetBLSDomainTag(BLSDomain::ADAM_VRF)));
    BOOST_CHECK(!sigVrf.Verify(CBLSPubKey(blsSk1), mHash, GetBLSDomainTag(BLSDomain::ADAM_COORD)));
    BOOST_CHECK(!sigVrf.Verify(CBLSPubKey(blsSk1), mHash, GetBLSDomainTag(BLSDomain::POS_BLOCK)));

    // M-6: Fail-closed CBLSPubKey::Aggregate and CBLSSignature::Aggregate
    BOOST_CHECK(!CBLSPubKey::Aggregate({}).IsValid());
    BOOST_CHECK(!CBLSSignature::Aggregate({}).IsValid());
    BOOST_CHECK(!CBLSPubKey::Aggregate({CBLSPubKey(blsSk1), CBLSPubKey()}).IsValid());
    BOOST_CHECK(!CBLSSignature::Aggregate({sigVrf, CBLSSignature()}).IsValid());

    // 2. H-8a: VerifyStrictDER accepts canonical low-S DER and rejects non-canonical DER; DIP3 requires empty ecdsaSig under V3
    {
        CKey ownerKey;
        ownerKey.MakeNewKey(true);
        std::vector<unsigned char> canonDer;
        BOOST_REQUIRE(ownerKey.Sign(mHash, canonDer));
        BOOST_CHECK(ownerKey.GetPubKey().VerifyStrictDER(mHash, canonDer));

        std::vector<unsigned char> trailingGarbage = canonDer;
        trailingGarbage.push_back(0x00);
        BOOST_CHECK(!ownerKey.GetPubKey().VerifyStrictDER(mHash, trailingGarbage));

        // Corrupt R length/padding: insert extra 0x00 in R so BIP66 non-minimal zero padding fails strict DER
        if (canonDer.size() > 6 && canonDer[0] == 0x30 && canonDer[2] == 0x02 && canonDer[4] != 0x00) {
            std::vector<unsigned char> paddedDer = canonDer;
            paddedDer[1] += 1;
            paddedDer[3] += 1;
            paddedDer.insert(paddedDer.begin() + 4, 0x00);
            BOOST_CHECK(!ownerKey.GetPubKey().VerifyStrictDER(mHash, paddedDer));
        }

        std::vector<unsigned char> nonEmptyEcdsaWrapper;
        BOOST_REQUIRE(SignBLSWithECDSAFallback(mHash, ownerKey, blsSk1, nonEmptyEcdsaWrapper, GetBLSDomainTag(BLSDomain::ADAM_COORD)));
        BOOST_CHECK(!VerifyDip3OperatorBLS(mHash, CBLSPubKey(blsSk1), nonEmptyEcdsaWrapper, nullptr, nullptr, GetBLSDomainTag(BLSDomain::ADAM_COORD)));

        std::vector<unsigned char> emptyEcdsaWrapper;
        BOOST_REQUIRE(SignBLSOperatorOnly(mHash, blsSk1, emptyEcdsaWrapper, GetBLSDomainTag(BLSDomain::ADAM_COORD)));
        BOOST_CHECK(VerifyDip3OperatorBLS(mHash, CBLSPubKey(blsSk1), emptyEcdsaWrapper, nullptr, nullptr, GetBLSDomainTag(BLSDomain::ADAM_COORD)));
    }

    // 3. H-5b, M-4, M-5: ProRegTx/ProUpRegTx v2 PoP (<act vs >=act), scriptOperatorPayout clear/guard, compressed pubKeyOwner, forbidden ProTx containers, and banned DIP3 fail-closed
    const CBaseChainParams::Network prevNet = Params().NetworkID();
    std::unique_ptr<dip3::CDeterministicMNManager> origMgr = std::move(deterministicMNManager);
    struct ScopedRestore {
        CBaseChainParams::Network net;
        std::unique_ptr<dip3::CDeterministicMNManager>& orig;
        ~ScopedRestore() {
            deterministicMNManager = std::move(orig);
            SelectParams(net);
        }
    } restoreGuard{prevNet, origMgr};

    SelectParams(CBaseChainParams::REGTEST);
    deterministicMNManager.reset(new dip3::CDeterministicMNManager(1 << 20, true, true));

    CCoinsView coinsDummy;
    CCoinsViewCache view(&coinsDummy);
    CKey ownerComp, ownerZero, ownerUncomp, opPayKey;
    ownerComp.MakeNewKey(true);
    ownerZero.MakeNewKey(true);
    ownerUncomp.MakeNewKey(false);
    opPayKey.MakeNewKey(true);
    CBLSSecretKey opSk1, opSk2;
    opSk1.MakeNewKey();
    opSk2.MakeNewKey();

    const CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(20);
    const COutPoint colOut(GetRandHash(), 0);
    const COutPoint col2Out(GetRandHash(), 0);
    const COutPoint fee1(GetRandHash(), 1);
    const COutPoint fee2(GetRandHash(), 1);
    const COutPoint fee3(GetRandHash(), 1);
    const CScript ownerSpk = GetScriptForDestination(ownerComp.GetPubKey().GetID());
    const CScript ownerZeroSpk = GetScriptForDestination(ownerZero.GetPubKey().GetID());
    view.AddCoin(colOut, Coin(CTxOut(colAmt, ownerSpk), 1, false, false), false);
    view.AddCoin(col2Out, Coin(CTxOut(colAmt, ownerZeroSpk), 1, false, false), false);
    view.AddCoin(fee1, Coin(CTxOut(1 * COIN, ownerSpk), 1, false, false), false);
    view.AddCoin(fee2, Coin(CTxOut(1 * COIN, ownerZeroSpk), 1, false, false), false);
    view.AddCoin(fee3, Coin(CTxOut(1 * COIN, ownerSpk), 1, false, false), false);

    CBlockIndex idxPrev;
    idxPrev.nHeight = 19;
    uint256 prevHash = GetRandHash();
    idxPrev.phashBlock = &prevHash;
    CValidationState stSeed;
    BOOST_REQUIRE(deterministicMNManager->ProcessBlock(CBlock(), &idxPrev, stSeed, view, false));

    // H-5b: v1 rejected under V3; v2 with wrong blsPoP rejected; v2 with uncompressed owner rejected (M-5)
    {
        CMutableTransaction mtxV1;
        mtxV1.vin.push_back(CTxIn(fee1));
        dip3::CProRegTx ptxV1;
        ptxV1.nVersion = 1;
        ptxV1.collateralOutpoint = colOut;
        ptxV1.addr = LookupNumeric("198.51.100.50", 27999);
        ptxV1.pubKeyOwner = ownerComp.GetPubKey();
        ptxV1.blsPubKeyOperator = CBLSPubKey(opSk1);
        ptxV1.keyIDVoting = ownerComp.GetPubKey().GetID();
        ptxV1.nOperatorReward = 500;
        ptxV1.scriptPayout = ownerSpk;
        ptxV1.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxV1));
        BOOST_REQUIRE(ownerComp.Sign(ptxV1.GetSignHash(), ptxV1.vchSig));
        mtxV1.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptxV1)));
        CValidationState stV1;
        BOOST_CHECK(!deterministicMNManager->CheckSpecialTx(CTransaction(mtxV1), &idxPrev, stV1, view));
        BOOST_CHECK_EQUAL(stV1.GetRejectReason(), "bad-protx-version");
    }
    {
        CMutableTransaction mtxBadPop;
        mtxBadPop.vin.push_back(CTxIn(fee1));
        dip3::CProRegTx ptxBad;
        ptxBad.nVersion = 2;
        ptxBad.collateralOutpoint = colOut;
        ptxBad.addr = LookupNumeric("198.51.100.50", 27999);
        ptxBad.pubKeyOwner = ownerComp.GetPubKey();
        ptxBad.blsPubKeyOperator = CBLSPubKey(opSk1);
        BOOST_REQUIRE(ptxBad.blsPoP.SignPoP(opSk2)); // wrong operator key
        ptxBad.keyIDVoting = ownerComp.GetPubKey().GetID();
        ptxBad.nOperatorReward = 500;
        ptxBad.scriptPayout = ownerSpk;
        ptxBad.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxBadPop));
        BOOST_REQUIRE(ownerComp.Sign(ptxBad.GetSignHash(), ptxBad.vchSig));
        mtxBadPop.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptxBad)));
        CValidationState stBad;
        BOOST_CHECK(!deterministicMNManager->CheckSpecialTx(CTransaction(mtxBadPop), &idxPrev, stBad, view));
        BOOST_CHECK_EQUAL(stBad.GetRejectReason(), "bad-protx-bls-pop");
    }
    {
        const COutPoint feeUncomp(GetRandHash(), 1);
        view.AddCoin(feeUncomp, Coin(CTxOut(1 * COIN, GetScriptForDestination(ownerUncomp.GetPubKey().GetID())), 1, false, false), false);
        CMutableTransaction mtxUncomp;
        mtxUncomp.vin.push_back(CTxIn(feeUncomp));
        dip3::CProRegTx ptxUncomp;
        ptxUncomp.nVersion = 2;
        ptxUncomp.collateralOutpoint = col2Out;
        ptxUncomp.addr = LookupNumeric("198.51.100.51", 27999);
        ptxUncomp.pubKeyOwner = ownerUncomp.GetPubKey();
        BOOST_REQUIRE_EQUAL(ptxUncomp.pubKeyOwner.size(), 65U);
        ptxUncomp.blsPubKeyOperator = CBLSPubKey(opSk2);
        BOOST_REQUIRE(ptxUncomp.blsPoP.SignPoP(opSk2));
        ptxUncomp.keyIDVoting = ownerUncomp.GetPubKey().GetID();
        ptxUncomp.nOperatorReward = 0;
        ptxUncomp.scriptPayout = GetScriptForDestination(ownerUncomp.GetPubKey().GetID());
        ptxUncomp.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxUncomp));
        BOOST_REQUIRE(ownerUncomp.Sign(ptxUncomp.GetSignHash(), ptxUncomp.vchSig));
        mtxUncomp.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptxUncomp)));
        CValidationState stUncomp;
        BOOST_CHECK(!deterministicMNManager->CheckSpecialTx(CTransaction(mtxUncomp), &idxPrev, stUncomp, view));
    }

    // Register valid v2 MN with nOperatorReward=0 (tests M-5 ProUpServTx scriptOperatorPayout guard), then register 2nd MN with reward=500 (tests UpReg/UpRev clear + M-4 fail-closed)
    CTransaction txRegZero = [&]() {
        CMutableTransaction mtx;
        mtx.vin.push_back(CTxIn(fee2));
        dip3::CProRegTx ptx;
        ptx.nVersion = 2;
        ptx.collateralOutpoint = col2Out;
        ptx.addr = LookupNumeric("198.51.100.52", 27999);
        ptx.pubKeyOwner = ownerZero.GetPubKey();
        ptx.blsPubKeyOperator = CBLSPubKey(opSk2);
        BOOST_REQUIRE(ptx.blsPoP.SignPoP(opSk2));
        ptx.keyIDVoting = ownerZero.GetPubKey().GetID();
        ptx.nOperatorReward = 0;
        ptx.scriptPayout = ownerZeroSpk;
        ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtx));
        BOOST_REQUIRE(ownerZero.Sign(ptx.GetSignHash(), ptx.vchSig));
        mtx.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx)));
        return CTransaction(mtx);
    }();
    CTransaction txReg1 = BuildProRegTransaction(colOut, LookupNumeric("198.51.100.53", 27999), ownerComp, opSk1, ownerSpk, fee1);

    // M-5: Coinbase / Coinstake / ZeroCoinPoW carrying KTDIP3 OP_RETURN rejected
    {
        CMutableTransaction cbPro(txReg1);
        cbPro.vin.resize(1);
        cbPro.vin[0].prevout.SetNull();
        CValidationState stCb;
        BOOST_CHECK(!deterministicMNManager->CheckSpecialTx(CTransaction(cbPro), &idxPrev, stCb, view));
        BOOST_CHECK_EQUAL(stCb.GetRejectReason(), "bad-protx-invalid-tx-type");

        CMutableTransaction csPro(txReg1);
        csPro.vout.insert(csPro.vout.begin(), CTxOut(0, CScript()));
        BOOST_REQUIRE(CTransaction(csPro).IsCoinStake());
        CValidationState stCs;
        BOOST_CHECK(!deterministicMNManager->CheckSpecialTx(CTransaction(csPro), &idxPrev, stCs, view));
        BOOST_CHECK_EQUAL(stCs.GetRejectReason(), "bad-protx-invalid-tx-type");

        // Sentinel 0x01:0 input tx carrying KTDIP3 (not a valid single-output ZeroCoinPoW tx) cannot bypass input checks
        CMutableTransaction zcPro(txReg1);
        zcPro.vin.resize(1);
        zcPro.vin[0].prevout = COutPoint(uint256S("0000000000000000000000000000000000000000000000000000000000000001"), 0);
        BOOST_CHECK(!IsZeroCoinPoWTransaction(CTransaction(zcPro)));
        BOOST_CHECK(!view.HaveInputs(CTransaction(zcPro)));
    }

    CBlock blk1;
    blk1.vtx.push_back(txRegZero);
    blk1.vtx.push_back(txReg1);
    CBlockIndex idx1;
    idx1.nHeight = 20;
    idx1.pprev = &idxPrev;
    uint256 h1 = GetRandHash();
    idx1.phashBlock = &h1;
    CValidationState st1;
    BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blk1, &idx1, st1, view, false));

    // M-5: ProUpServTx setting non-empty scriptOperatorPayout when nOperatorReward == 0 is rejected
    {
        CMutableTransaction mtxServZero;
        mtxServZero.vin.push_back(CTxIn(fee3));
        dip3::CProUpServTx serv;
        serv.nVersion = 1;
        serv.proTxHash = txRegZero.GetHash();
        serv.addr = LookupNumeric("198.51.100.52", 28000);
        serv.scriptOperatorPayout = GetScriptForDestination(opPayKey.GetPubKey().GetID());
        serv.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxServZero));
        BOOST_REQUIRE(serv.blsSig.Sign(opSk2, serv.GetSignHash(), GetBLSDomainTag(BLSDomain::PROTX_UPSERV)));
        mtxServZero.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPSERV, serv)));
        CValidationState stServZero;
        BOOST_CHECK(!deterministicMNManager->CheckSpecialTx(CTransaction(mtxServZero), &idx1, stServZero, view));
        BOOST_CHECK_EQUAL(stServZero.GetRejectReason(), "bad-protx-op-payout-not-allowed");
    }

    // Set scriptOperatorPayout on txReg1 (nOperatorReward=500), then confirm ProUpRegTx clears it AND v1/bad-PoP UpReg are rejected
    {
        CMutableTransaction mtxServ1;
        mtxServ1.vin.push_back(CTxIn(fee3));
        dip3::CProUpServTx serv1;
        serv1.nVersion = 1;
        serv1.proTxHash = txReg1.GetHash();
        serv1.addr = LookupNumeric("198.51.100.53", 28000);
        serv1.scriptOperatorPayout = GetScriptForDestination(opPayKey.GetPubKey().GetID());
        serv1.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxServ1));
        BOOST_REQUIRE(serv1.blsSig.Sign(opSk1, serv1.GetSignHash(), GetBLSDomainTag(BLSDomain::PROTX_UPSERV)));
        mtxServ1.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPSERV, serv1)));
        CBlock blkServ;
        blkServ.vtx.push_back(CTransaction(mtxServ1));
        CBlockIndex idx2;
        idx2.nHeight = 21;
        idx2.pprev = &idx1;
        uint256 h2 = GetRandHash();
        idx2.phashBlock = &h2;
        CValidationState st2;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blkServ, &idx2, st2, view, false));
        BOOST_REQUIRE(!deterministicMNManager->GetListForBlock(&idx2).GetMN(txReg1.GetHash())->state.scriptOperatorPayout.empty());

        // ProUpRegTx v1 rejected under V3
        CMutableTransaction mtxUpV1;
        mtxUpV1.vin.push_back(CTxIn(fee3));
        dip3::CProUpRegTx upV1;
        upV1.nVersion = 1;
        upV1.proTxHash = txReg1.GetHash();
        upV1.blsPubKeyOperator = CBLSPubKey(opSk2);
        upV1.keyIDVoting = ownerComp.GetPubKey().GetID();
        upV1.scriptPayout = ownerSpk;
        upV1.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxUpV1));
        BOOST_REQUIRE(ownerComp.Sign(upV1.GetSignHash(), upV1.vchSig));
        mtxUpV1.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPREG, upV1)));
        CValidationState stUpV1;
        BOOST_CHECK(!deterministicMNManager->CheckSpecialTx(CTransaction(mtxUpV1), &idx2, stUpV1, view));
        BOOST_CHECK_EQUAL(stUpV1.GetRejectReason(), "bad-proupreg-version");

        // ProUpRegTx v2 with valid blsPoP accepted & clears scriptOperatorPayout (M-5)
        CBLSSecretKey opSk3;
        opSk3.MakeNewKey();
        CMutableTransaction mtxUpV2;
        mtxUpV2.vin.push_back(CTxIn(fee3));
        dip3::CProUpRegTx upV2;
        upV2.nVersion = 2;
        upV2.proTxHash = txReg1.GetHash();
        upV2.blsPubKeyOperator = CBLSPubKey(opSk3);
        BOOST_REQUIRE(upV2.blsPoP.SignPoP(opSk3));
        upV2.keyIDVoting = ownerComp.GetPubKey().GetID();
        upV2.scriptPayout = ownerSpk;
        upV2.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxUpV2));
        BOOST_REQUIRE(ownerComp.Sign(upV2.GetSignHash(), upV2.vchSig));
        mtxUpV2.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPREG, upV2)));
        CBlock blkUp;
        blkUp.vtx.push_back(CTransaction(mtxUpV2));
        CBlockIndex idx3;
        idx3.nHeight = 22;
        idx3.pprev = &idx2;
        uint256 h3 = GetRandHash();
        idx3.phashBlock = &h3;
        {
            CValidationState stCooldown;
            BOOST_CHECK(!deterministicMNManager->ProcessBlock(blkUp, &idx3, stCooldown, view, false));
            BOOST_CHECK_EQUAL(stCooldown.GetRejectReason(), "bad-proupreg-cooldown");
        }
        CBlock emptyGap;
        CBlockIndex idxGap;
        idxGap.nHeight = 119;
        idxGap.pprev = &idx2;
        uint256 hGap = GetRandHash();
        idxGap.phashBlock = &hGap;
        CValidationState stGap;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(emptyGap, &idxGap, stGap, view, false));

        idx3.nHeight = 120;
        idx3.pprev = &idxGap;
        CValidationState st3;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blkUp, &idx3, st3, view, false));
        BOOST_CHECK(deterministicMNManager->GetListForBlock(&idx3).GetMN(txReg1.GetHash())->state.scriptOperatorPayout.empty());

        // Set scriptOperatorPayout again, then revoke via ProUpRevTx and verify M-5 clear + M-4 fail-closed in VerifyAdamOrDip3Signature
        CMutableTransaction mtxServ2;
        mtxServ2.vin.push_back(CTxIn(fee3));
        dip3::CProUpServTx serv2;
        serv2.nVersion = 1;
        serv2.proTxHash = txReg1.GetHash();
        serv2.addr = LookupNumeric("198.51.100.53", 28001);
        serv2.scriptOperatorPayout = GetScriptForDestination(opPayKey.GetPubKey().GetID());
        serv2.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxServ2));
        BOOST_REQUIRE(serv2.blsSig.Sign(opSk3, serv2.GetSignHash(), GetBLSDomainTag(BLSDomain::PROTX_UPSERV)));
        mtxServ2.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPSERV, serv2)));
        CBlock blkServ2;
        blkServ2.vtx.push_back(CTransaction(mtxServ2));
        CBlockIndex idx4;
        idx4.nHeight = 121;
        idx4.pprev = &idx3;
        uint256 h4 = GetRandHash();
        idx4.phashBlock = &h4;
        CValidationState st4;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blkServ2, &idx4, st4, view, false));

        CMutableTransaction mtxRev;
        mtxRev.vin.push_back(CTxIn(fee3));
        dip3::CProUpRevTx revTx;
        revTx.nVersion = 1;
        revTx.proTxHash = txReg1.GetHash();
        revTx.nReason = 1;
        revTx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxRev));
        BOOST_REQUIRE(revTx.blsSig.Sign(opSk3, revTx.GetSignHash(), GetBLSDomainTag(BLSDomain::PROTX_UPREV)));
        mtxRev.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPREV, revTx)));
        CBlock blkRev;
        blkRev.vtx.push_back(CTransaction(mtxRev));
        CBlockIndex idx5;
        idx5.nHeight = 122;
        idx5.pprev = &idx4;
        uint256 h5 = GetRandHash();
        idx5.phashBlock = &h5;
        CValidationState st5;
        BOOST_REQUIRE(deterministicMNManager->ProcessBlock(blkRev, &idx5, st5, view, false));
        BOOST_CHECK(deterministicMNManager->GetListForBlock(&idx5).GetMN(txReg1.GetHash())->state.IsRevoked());
        BOOST_CHECK(deterministicMNManager->GetListForBlock(&idx5).GetMN(txReg1.GetHash())->state.scriptOperatorPayout.empty());

        // M-4: Even with a valid owner/ephemeral fallback signature, a revoked DIP3 MN MUST fail VerifyAdamOrDip3Signature under V3
        std::vector<unsigned char> revokedFallbackSig;
        BOOST_REQUIRE(SignBLSWithECDSAFallback(mHash, ownerComp, opSk3, revokedFallbackSig, GetBLSDomainTag(BLSDomain::ADAM_COORD)));
        BOOST_CHECK(!VerifyAdamOrDip3Signature(mHash, ownerComp.GetPubKey(), revokedFallbackSig, 123, &idx5, nullptr, nullptr, BLSDomain::ADAM_COORD));
    }
}

BOOST_AUTO_TEST_CASE(bls_verify_cache_isolation_and_pinning)
{
    struct PinCleanup {
        ~PinCleanup() { ClearPinnedBLSPubKeys(); }
    } cleanup;
    ClearPinnedBLSPubKeys();

    CBLSSecretKey sk1, sk2;
    sk1.MakeNewKey();
    sk2.MakeNewKey();
    const CBLSPubKey pk1(sk1);
    const CBLSPubKey pk2(sk2);
    BOOST_REQUIRE(pk1.IsValid() && pk2.IsValid() && pk1 != pk2);

    const uint256 msg = GetRandHash();
    const uint256 badMsg = GetRandHash();
    const std::string dstCoord = GetBLSDomainTag(BLSDomain::ADAM_COORD);
    const std::string dstSol = GetBLSDomainTag(BLSDomain::ADAM_SOL);

    CBLSSignature sig;
    BOOST_REQUIRE(sig.Sign(sk1, msg, dstCoord));
    BOOST_CHECK(sig.Verify(pk1, msg, dstCoord));
    // Repeat call hits CBLSVerifyCache and must still succeed
    BOOST_CHECK(sig.Verify(pk1, msg, dstCoord));

    // Cache isolation: mismatched hash, DST, pubkey, or signature must fail
    BOOST_CHECK(!sig.Verify(pk1, badMsg, dstCoord));
    BOOST_CHECK(!sig.Verify(pk1, msg, dstSol));
    BOOST_CHECK(!sig.Verify(pk2, msg, dstCoord));

    CBLSSignature otherSig;
    BOOST_REQUIRE(otherSig.Sign(sk1, badMsg, dstCoord));
    BOOST_CHECK(!otherSig.Verify(pk1, msg, dstCoord));

    // PoP verify cache & mismatch rejection
    CBLSSignature pop1, pop2;
    BOOST_REQUIRE(pop1.SignPoP(sk1));
    BOOST_REQUIRE(pop2.SignPoP(sk2));
    BOOST_CHECK(pop1.VerifyPoP(pk1));
    BOOST_CHECK(pop1.VerifyPoP(pk1));
    BOOST_CHECK(!pop1.VerifyPoP(pk2));
    BOOST_CHECK(!pop2.VerifyPoP(pk1));

    // ECDSA fallback auth caching MUST NEVER bypass stateful BLS key pinning
    CKey ecdsaKey;
    ecdsaKey.MakeNewKey(true);
    std::vector<unsigned char> vchFallbackSig;
    BOOST_REQUIRE(SignBLSWithECDSAFallback(msg, ecdsaKey, sk1, vchFallbackSig, dstCoord));
    BOOST_CHECK(VerifyBLSWithECDSAFallback(msg, ecdsaKey.GetPubKey(), vchFallbackSig, dstCoord));
    BOOST_CHECK(VerifyBLSWithECDSAFallback(msg, ecdsaKey.GetPubKey(), vchFallbackSig, dstCoord));

    BOOST_REQUIRE(PinBLSPubKey(ecdsaKey.GetPubKey(), pk2, 100));
    BOOST_CHECK(!VerifyBLSWithECDSAFallback(msg, ecdsaKey.GetPubKey(), vchFallbackSig, dstCoord));
}

BOOST_AUTO_TEST_CASE(dip3_lru_and_ptr_zero_copy)
{
    dip3::CDeterministicMNManager mgr(1 << 20, /*fMemory=*/true, /*fWipe=*/true);

    dip3::CDeterministicMNListCPtr nullList = mgr.GetListForBlockPtr(nullptr);
    BOOST_REQUIRE(nullList != nullptr);
    BOOST_CHECK_EQUAL(nullList->GetAllMNsCount(), 0U);

    CCoinsView coinsDummy;
    CCoinsViewCache view(&coinsDummy);

    CKey owner;
    owner.MakeNewKey(true);
    CBLSSecretKey opSk;
    opSk.MakeNewKey();

    CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(20);
    COutPoint col(GetRandHash(), 0);
    COutPoint fee(GetRandHash(), 1);
    view.AddCoin(col, Coin(CTxOut(colAmt, GetScriptForDestination(owner.GetPubKey().GetID())), 1, false, false), false);
    view.AddCoin(fee, Coin(CTxOut(1 * COIN, GetScriptForDestination(owner.GetPubKey().GetID())), 1, false, false), false);

    CBlockIndex idxPrev;
    idxPrev.nHeight = 19;
    uint256 prevHash = GetRandHash();
    idxPrev.phashBlock = &prevHash;
    CValidationState stPrev;
    BOOST_REQUIRE(mgr.ProcessBlock(CBlock(), &idxPrev, stPrev, view, false));

    CTransaction txReg = BuildProRegTransaction(col, LookupNumeric("10.0.0.10", 27999), owner, opSk, GetScriptForDestination(owner.GetPubKey().GetID()), fee);
    CBlock blk1;
    blk1.vtx.push_back(txReg);
    CBlockIndex idx1;
    idx1.nHeight = 20;
    idx1.pprev = &idxPrev;
    uint256 h1 = GetRandHash();
    idx1.phashBlock = &h1;
    CValidationState st1;
    BOOST_REQUIRE(mgr.ProcessBlock(blk1, &idx1, st1, view, false));

    // Zero-copy shared_ptr cache hit: consecutive calls return the exact same object pointer
    dip3::CDeterministicMNListCPtr p1a = mgr.GetListForBlockPtr(&idx1);
    dip3::CDeterministicMNListCPtr p1b = mgr.GetListForBlockPtr(&idx1);
    BOOST_REQUIRE(p1a != nullptr);
    BOOST_CHECK_EQUAL(p1a.get(), p1b.get());
    BOOST_CHECK_EQUAL(p1a->GetValidMNsCount(), 1U);
    BOOST_CHECK_EQUAL(p1a.get(), mgr.GetListAtChainTipPtr().get());

    // Push > 64 blocks to evict idx1 from the in-memory LRU cache, then verify DB reload + re-cache
    const size_t nChainLen = 70;
    std::vector<uint256> vHashes(nChainLen);
    std::vector<CBlockIndex> vIndices(nChainLen);
    for (size_t i = 0; i < nChainLen; ++i) {
        vHashes[i] = GetRandHash();
        vIndices[i].nHeight = 21 + static_cast<int>(i);
        vIndices[i].pprev = (i == 0) ? &idx1 : &vIndices[i - 1];
        vIndices[i].phashBlock = &vHashes[i];
        CValidationState st;
        BOOST_REQUIRE(mgr.ProcessBlock(CBlock(), &vIndices[i], st, view, false));
    }

    dip3::CDeterministicMNListCPtr pTipLatest = mgr.GetListForBlockPtr(&vIndices.back());
    BOOST_REQUIRE(pTipLatest != nullptr);
    BOOST_CHECK_EQUAL(pTipLatest->GetValidMNsCount(), 1U);
    BOOST_CHECK_EQUAL(pTipLatest.get(), mgr.GetListAtChainTipPtr().get());

    dip3::CDeterministicMNListCPtr pReload1 = mgr.GetListForBlockPtr(&idx1);
    dip3::CDeterministicMNListCPtr pReload2 = mgr.GetListForBlockPtr(&idx1);
    BOOST_REQUIRE(pReload1 != nullptr);
    BOOST_CHECK_EQUAL(pReload1.get(), pReload2.get());
    BOOST_CHECK_EQUAL(pReload1->GetValidMNsCount(), 1U);
    BOOST_CHECK(pReload1->GetMN(txReg.GetHash()) != nullptr);
}

BOOST_AUTO_TEST_CASE(dip3_evodb_diff_storage_and_snapshot_reload)
{
    dip3::CDeterministicMNManager mgr(1 << 20, /*fMemory=*/true, /*fWipe=*/true);

    CCoinsView coinsDummy;
    CCoinsViewCache view(&coinsDummy);

    CKey owner1, owner2, opPayKey;
    owner1.MakeNewKey(true);
    owner2.MakeNewKey(true);
    opPayKey.MakeNewKey(true);

    CBLSSecretKey opSk1, opSk1New, opSk2;
    opSk1.MakeNewKey();
    opSk1New.MakeNewKey();
    opSk2.MakeNewKey();

    const CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(20);
    const COutPoint col1(GetRandHash(), 0);
    const COutPoint col2(GetRandHash(), 0);
    const COutPoint fee1(GetRandHash(), 1);
    const COutPoint fee2(GetRandHash(), 1);
    const COutPoint fee3(GetRandHash(), 1);
    const COutPoint fee4(GetRandHash(), 1);
    const COutPoint fee5(GetRandHash(), 1);
    const CScript spk1 = GetScriptForDestination(owner1.GetPubKey().GetID());
    const CScript spk2 = GetScriptForDestination(owner2.GetPubKey().GetID());
    const CScript spkOpPay = GetScriptForDestination(opPayKey.GetPubKey().GetID());

    view.AddCoin(col1, Coin(CTxOut(colAmt, spk1), 1, false, false), false);
    view.AddCoin(col2, Coin(CTxOut(colAmt, spk2), 1, false, false), false);
    for (const COutPoint* f : {&fee1, &fee2, &fee3, &fee4, &fee5}) {
        view.AddCoin(*f, Coin(CTxOut(1 * COIN, spk1), 1, false, false), false);
    }

    // Seed blocks 19..245 (spanning snapshots at 64, 128, 192 and evicting earlier blocks from 64-entry LRU)
    const int nStartH = 19;
    const int nEndH = 245;
    std::vector<uint256> vHashes(nEndH + 1);
    std::vector<CBlockIndex> vIndices(nEndH + 1);

    auto initIndex = [&](int h) {
        vHashes[h] = GetRandHash();
        vIndices[h].nHeight = h;
        vIndices[h].pprev = (h > nStartH) ? &vIndices[h - 1] : nullptr;
        vIndices[h].phashBlock = &vHashes[h];
    };

    const CTransaction txReg1 = BuildProRegTransaction(col1, LookupNumeric("198.51.100.10", 27999), owner1, opSk1, spk1, fee1);
    const CTransaction txReg2 = BuildProRegTransaction(col2, LookupNumeric("198.51.100.11", 27999), owner2, opSk2, spk2, fee2);

    // Build ProUpServ for MN1
    CMutableTransaction mtxUpServ;
    mtxUpServ.vin.push_back(CTxIn(fee3));
    dip3::CProUpServTx upServ;
    upServ.nVersion = 1;
    upServ.proTxHash = txReg1.GetHash();
    upServ.addr = LookupNumeric("198.51.100.12", 27999);
    upServ.scriptOperatorPayout = spkOpPay;
    upServ.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxUpServ));
    BOOST_REQUIRE(upServ.blsSig.Sign(opSk1, upServ.GetSignHash(), GetBLSDomainTag(BLSDomain::PROTX_UPSERV)));
    mtxUpServ.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPSERV, upServ)));
    const CTransaction txUpServ(mtxUpServ);

    // Build ProUpRev for MN1
    CMutableTransaction mtxUpRev;
    mtxUpRev.vin.push_back(CTxIn(fee4));
    dip3::CProUpRevTx upRev;
    upRev.nVersion = 1;
    upRev.proTxHash = txReg1.GetHash();
    upRev.nReason = 2;
    upRev.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxUpRev));
    BOOST_REQUIRE(upRev.blsSig.Sign(opSk1, upRev.GetSignHash(), GetBLSDomainTag(BLSDomain::PROTX_UPREV)));
    mtxUpRev.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPREV, upRev)));
    const CTransaction txUpRev(mtxUpRev);

    // Build ProUpReg for MN1 (applied at h=168 > 100 blocks after h=20)
    CMutableTransaction mtxUpReg;
    mtxUpReg.vin.push_back(CTxIn(fee5));
    dip3::CProUpRegTx upReg;
    upReg.nVersion = 2;
    upReg.proTxHash = txReg1.GetHash();
    upReg.blsPubKeyOperator = CBLSPubKey(opSk1New);
    BOOST_REQUIRE(upReg.blsPoP.SignPoP(opSk1New));
    upReg.keyIDVoting = owner1.GetPubKey().GetID();
    upReg.scriptPayout = spkOpPay;
    upReg.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxUpReg));
    BOOST_REQUIRE(owner1.Sign(upReg.GetSignHash(), upReg.vchSig));
    mtxUpReg.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPREG, upReg)));
    const CTransaction txUpReg(mtxUpReg);

    // Collateral spend for MN2 at h=175
    CMutableTransaction mtxSpend2;
    mtxSpend2.vin.push_back(CTxIn(col2));
    mtxSpend2.vout.push_back(CTxOut(colAmt - 1000, spk2));
    const CTransaction txSpend2(mtxSpend2);

    for (int h = nStartH; h <= nEndH; ++h) {
        initIndex(h);
        CBlock blk;
        if (h == 20) blk.vtx.push_back(txReg1);
        else if (h == 65) blk.vtx.push_back(txReg2);
        else if (h == 66) blk.vtx.push_back(txUpServ);
        else if (h == 67) blk.vtx.push_back(txUpRev);
        else if (h == 168) blk.vtx.push_back(txUpReg);
        else if (h == 175) blk.vtx.push_back(txSpend2);

        CValidationState st;
        BOOST_REQUIRE(mgr.ProcessBlock(blk, &vIndices[h], st, view, false));

        if (h == nStartH || (h % dip3::CDeterministicMNManager::SNAPSHOT_INTERVAL) == 0) {
            BOOST_CHECK(mgr.HasSnapshotForBlock(vHashes[h]));
            BOOST_CHECK(!mgr.HasDiffForBlock(vHashes[h]));
        } else {
            BOOST_CHECK(!mgr.HasSnapshotForBlock(vHashes[h]));
            BOOST_CHECK(mgr.HasDiffForBlock(vHashes[h]));
        }
    }

    // Earlier blocks (65, 67, 168, 175) are now evicted from the 64-entry RAM LRU -> verify cold DB diff reconstruction!
    {
        dip3::CDeterministicMNListCPtr l65 = mgr.GetListForBlockPtr(&vIndices[65]);
        BOOST_REQUIRE(l65 != nullptr);
        BOOST_CHECK_EQUAL(l65->GetAllMNsCount(), 2U);
        BOOST_CHECK_EQUAL(l65->GetValidMNsCount(), 2U);
        BOOST_CHECK(l65->GetMNByCollateral(col2) != nullptr);

        dip3::CDeterministicMNListCPtr l67 = mgr.GetListForBlockPtr(&vIndices[67]);
        BOOST_REQUIRE(l67 != nullptr);
        const dip3::CDeterministicMN* mn1At67 = l67->GetMN(txReg1.GetHash());
        BOOST_REQUIRE(mn1At67 != nullptr);
        BOOST_CHECK(mn1At67->state.IsRevoked());
        BOOST_CHECK_EQUAL(mn1At67->state.nRevocationReason, 2U);
        BOOST_CHECK_EQUAL(mn1At67->state.nOperatorKeyHeight, 20);
        BOOST_CHECK(mn1At67->state.addr == upServ.addr);

        dip3::CDeterministicMNListCPtr l168 = mgr.GetListForBlockPtr(&vIndices[168]);
        BOOST_REQUIRE(l168 != nullptr);
        const dip3::CDeterministicMN* mn1At168 = l168->GetMN(txReg1.GetHash());
        BOOST_REQUIRE(mn1At168 != nullptr);
        BOOST_CHECK(!mn1At168->state.IsRevoked());
        BOOST_CHECK(mn1At168->state.blsPubKeyOperator == CBLSPubKey(opSk1New));
        BOOST_CHECK_EQUAL(mn1At168->state.nOperatorKeyHeight, 168);
        BOOST_CHECK(l168->GetMNByOperator(CBLSPubKey(opSk1New)) == mn1At168);
        BOOST_CHECK(mn1At168->state.scriptPayout == spkOpPay);

        dip3::CDeterministicMNListCPtr l175 = mgr.GetListForBlockPtr(&vIndices[175]);
        BOOST_REQUIRE(l175 != nullptr);
        BOOST_CHECK_EQUAL(l175->GetAllMNsCount(), 1U);
        BOOST_CHECK(l175->GetMNByCollateral(col2) == nullptr);
        BOOST_CHECK_EQUAL(l175->nTotalRegisteredCount, 2U);
    }

    // Test CommitBlockList with PoSe mutation at diff height 246 + cold reload + UndoBlock
    {
        const uint256 h246 = GetRandHash();
        CBlockIndex idx246;
        idx246.nHeight = 246;
        idx246.pprev = &vIndices[245];
        idx246.phashBlock = &h246;

        dip3::CDeterministicMNList tipMut = *mgr.GetListAtChainTipPtr();
        tipMut.prevBlockHash = vHashes[245];
        tipMut.blockHash = h246;
        tipMut.nHeight = 246;
        mgr.ApplyPoSePunishment(tipMut, txReg1.GetHash(), 25, 246);
        BOOST_REQUIRE(mgr.CommitBlockList(h246, tipMut, uint256()));
        BOOST_CHECK(mgr.HasDiffForBlock(h246));
        BOOST_CHECK(!mgr.HasSnapshotForBlock(h246));

        // Force LRU eviction of h246 by reading 65 historical heights
        for (int h = 128; h < 194; ++h) {
            BOOST_REQUIRE(mgr.GetListForBlockPtr(&vIndices[h]) != nullptr);
        }
        dip3::CDeterministicMNListCPtr l246 = mgr.GetListForBlockPtr(&idx246);
        BOOST_REQUIRE(l246 != nullptr);
        BOOST_REQUIRE(l246->GetMN(txReg1.GetHash()) != nullptr);
        BOOST_CHECK_EQUAL(l246->GetMN(txReg1.GetHash())->state.nPoSePenalty, 25);

        BOOST_REQUIRE(mgr.UndoBlock(CBlock(), &idx246));
        BOOST_CHECK(mgr.HasListForBlock(h246));
        BOOST_CHECK(mgr.GetTipBlockHash() == vHashes[245]);
        BOOST_CHECK_EQUAL(mgr.GetListAtChainTipPtr()->GetMN(txReg1.GetHash())->state.nPoSePenalty, 0);
        BOOST_REQUIRE(mgr.PruneLists({h246}));
        BOOST_CHECK(!mgr.HasListForBlock(h246));
    }

    // Epoch-aligned PruneLists preserves snapshot 64 and reconstructs diff 67 from snapshot 64
    std::vector<uint256> vPrune;
    for (int h = nStartH; h < 64; ++h) {
        vPrune.push_back(vHashes[h]);
    }
    BOOST_REQUIRE(mgr.PruneLists(vPrune));
    BOOST_CHECK(!mgr.HasListForBlock(vHashes[20]));
    BOOST_CHECK(mgr.HasSnapshotForBlock(vHashes[64]));
    dip3::CDeterministicMNListCPtr l67PostPrune = mgr.GetListForBlockPtr(&vIndices[67]);
    BOOST_REQUIRE(l67PostPrune != nullptr);
    BOOST_CHECK_EQUAL(l67PostPrune->GetMN(txReg1.GetHash())->state.nOperatorKeyHeight, 20);
}

BOOST_AUTO_TEST_CASE(dip3_diff_replay_same_block_operator_transfer)
{
    dip3::CDeterministicMNManager mgr(1 << 20, /*fMemory=*/true, /*fWipe=*/true);
    CCoinsView coinsDummy;
    CCoinsViewCache view(&coinsDummy);

    CKey ownerA, ownerB, ownerC;
    ownerA.MakeNewKey(true);
    ownerB.MakeNewKey(true);
    ownerC.MakeNewKey(true);

    CBLSSecretKey opSkA, opSkB, opSk3;
    opSkA.MakeNewKey();
    opSkB.MakeNewKey();
    opSk3.MakeNewKey();

    const CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(20);
    const COutPoint colA(GetRandHash(), 0);
    const COutPoint colB(GetRandHash(), 0);
    const COutPoint colC(GetRandHash(), 0);
    const COutPoint feeA1(GetRandHash(), 1);
    const COutPoint feeB1(GetRandHash(), 1);
    const COutPoint feeUp1(GetRandHash(), 1);
    const COutPoint feeUp2(GetRandHash(), 1);
    const COutPoint feeRev(GetRandHash(), 1);
    const COutPoint feeC1(GetRandHash(), 1);

    const CScript spkA = GetScriptForDestination(ownerA.GetPubKey().GetID());
    const CScript spkB = GetScriptForDestination(ownerB.GetPubKey().GetID());
    const CScript spkC = GetScriptForDestination(ownerC.GetPubKey().GetID());

    view.AddCoin(colA, Coin(CTxOut(colAmt, spkA), 1, false, false), false);
    view.AddCoin(colB, Coin(CTxOut(colAmt, spkB), 1, false, false), false);
    view.AddCoin(colC, Coin(CTxOut(colAmt, spkC), 1, false, false), false);
    view.AddCoin(feeA1, Coin(CTxOut(1 * COIN, spkA), 1, false, false), false);
    view.AddCoin(feeB1, Coin(CTxOut(1 * COIN, spkB), 1, false, false), false);
    view.AddCoin(feeUp1, Coin(CTxOut(1 * COIN, spkA), 1, false, false), false);
    view.AddCoin(feeUp2, Coin(CTxOut(1 * COIN, spkB), 1, false, false), false);
    view.AddCoin(feeRev, Coin(CTxOut(1 * COIN, spkA), 1, false, false), false);
    view.AddCoin(feeC1, Coin(CTxOut(1 * COIN, spkC), 1, false, false), false);

    const int nStartH = 19;
    const int nEndH = 205;
    std::vector<uint256> vHashes(nEndH + 1);
    std::vector<CBlockIndex> vIndices(nEndH + 1);
    for (int h = nStartH; h <= nEndH; ++h) {
        vHashes[h] = GetRandHash();
        vIndices[h].nHeight = h;
        vIndices[h].pprev = (h > nStartH) ? &vIndices[h - 1] : nullptr;
        vIndices[h].phashBlock = &vHashes[h];
    }

    const CTransaction txRegA = BuildProRegTransaction(colA, LookupNumeric("198.51.100.60", 27999), ownerA, opSkA, spkA, feeA1);
    const CTransaction txRegB = BuildProRegTransaction(colB, LookupNumeric("198.51.100.61", 27999), ownerB, opSkB, spkB, feeB1);
    const uint256 hashA = txRegA.GetHash();
    const uint256 hashB = txRegB.GetHash();
    BOOST_REQUIRE(hashA != hashB);

    const bool aIsLarger = (hashB < hashA);
    const uint256 largerHash = aIsLarger ? hashA : hashB;
    const uint256 smallerHash = aIsLarger ? hashB : hashA;
    const CKey& largerOwner = aIsLarger ? ownerA : ownerB;
    const CKey& smallerOwner = aIsLarger ? ownerB : ownerA;
    const CScript& largerSpk = aIsLarger ? spkA : spkB;
    const CScript& smallerSpk = aIsLarger ? spkB : spkA;
    const CBLSSecretKey& opSkLarger = aIsLarger ? opSkA : opSkB;

    // Scenario B (h = 131, non-snapshot diff): largerHash rotates opSkLarger -> opSk3,
    // and in the SAME block smallerHash rotates to opSkLarger (proTxHash ordering triggers inverse UpdateMN order on replay).
    CMutableTransaction mtxUpLarger;
    mtxUpLarger.vin.push_back(CTxIn(feeUp1));
    dip3::CProUpRegTx upLarger;
    upLarger.nVersion = 2;
    upLarger.proTxHash = largerHash;
    upLarger.blsPubKeyOperator = CBLSPubKey(opSk3);
    BOOST_REQUIRE(upLarger.blsPoP.SignPoP(opSk3));
    upLarger.keyIDVoting = largerOwner.GetPubKey().GetID();
    upLarger.scriptPayout = largerSpk;
    upLarger.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxUpLarger));
    BOOST_REQUIRE(largerOwner.Sign(upLarger.GetSignHash(), upLarger.vchSig));
    mtxUpLarger.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPREG, upLarger)));
    const CTransaction txUpLarger(mtxUpLarger);

    CMutableTransaction mtxUpSmaller;
    mtxUpSmaller.vin.push_back(CTxIn(feeUp2));
    dip3::CProUpRegTx upSmaller;
    upSmaller.nVersion = 2;
    upSmaller.proTxHash = smallerHash;
    upSmaller.blsPubKeyOperator = CBLSPubKey(opSkLarger);
    BOOST_REQUIRE(upSmaller.blsPoP.SignPoP(opSkLarger));
    upSmaller.keyIDVoting = smallerOwner.GetPubKey().GetID();
    upSmaller.scriptPayout = smallerSpk;
    upSmaller.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxUpSmaller));
    BOOST_REQUIRE(smallerOwner.Sign(upSmaller.GetSignHash(), upSmaller.vchSig));
    mtxUpSmaller.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPREG, upSmaller)));
    const CTransaction txUpSmaller(mtxUpSmaller);

    // Scenario A (h = 133, non-snapshot diff): largerHash revokes opSk3,
    // and in the SAME block a brand new MN C registers with opSk3 (addedMNs applied before updatedMNs on replay).
    CMutableTransaction mtxRevLarger;
    mtxRevLarger.vin.push_back(CTxIn(feeRev));
    dip3::CProUpRevTx revLarger;
    revLarger.nVersion = 1;
    revLarger.proTxHash = largerHash;
    revLarger.nReason = 1;
    revLarger.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxRevLarger));
    BOOST_REQUIRE(revLarger.blsSig.Sign(opSk3, revLarger.GetSignHash(), GetBLSDomainTag(BLSDomain::PROTX_UPREV)));
    mtxRevLarger.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPREV, revLarger)));
    const CTransaction txRevLarger(mtxRevLarger);

    const CTransaction txRegC = BuildProRegTransaction(colC, LookupNumeric("198.51.100.62", 27999), ownerC, opSk3, spkC, feeC1);

    for (int h = nStartH; h <= nEndH; ++h) {
        CBlock blk;
        if (h == 20) {
            blk.vtx.push_back(txRegA);
            blk.vtx.push_back(txRegB);
        } else if (h == 131) {
            blk.vtx.push_back(txUpLarger);
            blk.vtx.push_back(txUpSmaller);
        } else if (h == 133) {
            blk.vtx.push_back(txRevLarger);
            blk.vtx.push_back(txRegC);
        }
        CValidationState st;
        BOOST_REQUIRE(mgr.ProcessBlock(blk, &vIndices[h], st, view, false));
    }

    BOOST_REQUIRE(mgr.HasDiffForBlock(vHashes[131]));
    BOOST_REQUIRE(mgr.HasDiffForBlock(vHashes[133]));

    // Force LRU eviction of blocks 131 and 133 so subsequent lookups replay diffs from disk
    for (int h = 64; h <= 130; ++h) {
        BOOST_REQUIRE(mgr.GetListForBlockPtr(&vIndices[h]) != nullptr);
    }

    dip3::CDeterministicMNListCPtr l131 = mgr.GetListForBlockPtr(&vIndices[131]);
    BOOST_REQUIRE(l131 != nullptr);
    BOOST_CHECK(l131->HasOperator(CBLSPubKey(opSkLarger)));
    BOOST_REQUIRE(l131->GetMNByOperator(CBLSPubKey(opSkLarger)) != nullptr);
    BOOST_CHECK(l131->GetMNByOperator(CBLSPubKey(opSkLarger))->proTxHash == smallerHash);
    BOOST_CHECK(l131->HasOperator(CBLSPubKey(opSk3)));
    BOOST_REQUIRE(l131->GetMNByOperator(CBLSPubKey(opSk3)) != nullptr);
    BOOST_CHECK(l131->GetMNByOperator(CBLSPubKey(opSk3))->proTxHash == largerHash);

    dip3::CDeterministicMNListCPtr l133 = mgr.GetListForBlockPtr(&vIndices[133]);
    BOOST_REQUIRE(l133 != nullptr);
    BOOST_CHECK(l133->HasOperator(CBLSPubKey(opSk3)));
    BOOST_REQUIRE(l133->GetMNByOperator(CBLSPubKey(opSk3)) != nullptr);
    BOOST_CHECK(l133->GetMNByOperator(CBLSPubKey(opSk3))->proTxHash == txRegC.GetHash());
    BOOST_REQUIRE(l133->GetMN(largerHash) != nullptr);
    BOOST_CHECK(l133->GetMN(largerHash)->state.IsRevoked());
}

BOOST_AUTO_TEST_CASE(dip3_checkspecialtx_missing_evodb_fail_closed)
{
    dip3::CDeterministicMNManager mgr(1 << 20, /*fMemory=*/true, /*fWipe=*/true);
    CCoinsView coinsDummy;
    CCoinsViewCache view(&coinsDummy);

    CKey owner;
    owner.MakeNewKey(true);
    CBLSSecretKey opSk;
    opSk.MakeNewKey();

    const CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(65);
    const COutPoint col(GetRandHash(), 0);
    const COutPoint fee(GetRandHash(), 1);
    const CScript spk = GetScriptForDestination(owner.GetPubKey().GetID());
    view.AddCoin(col, Coin(CTxOut(colAmt, spk), 1, false, false), false);
    view.AddCoin(fee, Coin(CTxOut(1 * COIN, spk), 1, false, false), false);

    // 1. CheckSpecialTx on a ProTx with an unknown nHeight > 0 pindexPrev MUST fail closed (state.IsError())
    const CTransaction txReg = BuildProRegTransaction(col, LookupNumeric("198.51.100.70", 27999), owner, opSk, spk, fee);
    uint256 missingHash = GetRandHash();
    CBlockIndex idxMissing;
    idxMissing.nHeight = 50;
    idxMissing.phashBlock = &missingHash;

    CValidationState stMissing;
    BOOST_CHECK(!mgr.CheckSpecialTx(txReg, &idxMissing, stMissing, view));
    BOOST_CHECK(stMissing.IsError());

    // Normal non-ProTx transaction still returns true
    CMutableTransaction mtxPlain;
    mtxPlain.vin.push_back(CTxIn(fee));
    mtxPlain.vout.push_back(CTxOut(COIN / 2, spk));
    CValidationState stPlain;
    BOOST_CHECK(mgr.CheckSpecialTx(CTransaction(mtxPlain), &idxMissing, stPlain, view));

    // 2. CommitBlockList with a non-epoch pruneHash equal to an 'L' snapshot must NOT delete the 'L' snapshot
    uint256 h64 = GetRandHash();
    uint256 h65 = GetRandHash();
    CBlockIndex idx64, idx65;
    idx64.nHeight = 64;
    idx64.phashBlock = &h64;
    idx65.nHeight = 65;
    idx65.pprev = &idx64;
    idx65.phashBlock = &h65;

    dip3::CDeterministicMNList snap64;
    snap64.blockHash = h64;
    snap64.nHeight = 64;
    BOOST_REQUIRE(mgr.CommitBlockList(h64, snap64, uint256()));
    BOOST_REQUIRE(mgr.HasSnapshotForBlock(h64));

    dip3::CDeterministicMNList list65 = snap64;
    list65.prevBlockHash = h64;
    list65.blockHash = h65;
    list65.nHeight = 65;
    BOOST_REQUIRE(mgr.CommitBlockList(h65, list65, h64));

    BOOST_CHECK(mgr.HasSnapshotForBlock(h64));
    BOOST_CHECK(mgr.HasListForBlock(h64));
    BOOST_CHECK(mgr.HasListForBlock(h65));
}

BOOST_AUTO_TEST_CASE(s4_protx_trailing_opcode_and_nonpush_rejected_test)
{
    dip3::CDeterministicMNManager mgr(1 << 20, /*fMemory=*/true, /*fWipe=*/true);
    CCoinsView coinsDummy;
    CCoinsViewCache view(&coinsDummy);

    CKey owner;
    owner.MakeNewKey(true);
    CBLSSecretKey opSk;
    opSk.MakeNewKey();
    const CScript spk = GetScriptForDestination(owner.GetPubKey().GetID());
    const CTransaction txValid = BuildProRegTransaction(
        COutPoint(GetRandHash(), 0), LookupNumeric("198.51.100.75", 27999), owner, opSk, spk, COutPoint(GetRandHash(), 1));

    // 1. Canonical single-push ProTx script succeeds extraction
    {
        std::vector<unsigned char> vchPayload;
        bool fMalformed = true;
        BOOST_CHECK_EQUAL(dip3::ExtractProTxPayload(txValid, vchPayload, fMalformed), dip3::PROTX_REG);
        BOOST_CHECK(!fMalformed);
        BOOST_CHECK(!vchPayload.empty());
    }

    // 2. Trailing push after ProTx payload -> ExtractProTxPayload marks malformed and CheckSpecialTx rejects
    {
        CMutableTransaction mtxTrailPush(txValid);
        mtxTrailPush.vout[0].scriptPubKey << std::vector<unsigned char>{0x01};
        const CTransaction txTrailPush(mtxTrailPush);
        BOOST_CHECK(!dip3::IsProTxPayloadScript(txTrailPush.vout[0].scriptPubKey));

        std::vector<unsigned char> vchPayload;
        bool fMalformed = false;
        BOOST_CHECK_EQUAL(dip3::ExtractProTxPayload(txTrailPush, vchPayload, fMalformed), dip3::PROTX_NONE);
        BOOST_CHECK(fMalformed);

        CBlockIndex idxZero;
        idxZero.nHeight = 0;
        CValidationState st;
        BOOST_CHECK(!mgr.CheckSpecialTx(txTrailPush, &idxZero, st, view));
        BOOST_CHECK_EQUAL(st.GetRejectReason(), "bad-protx-malformed");
    }

    // 3. Trailing opcode (OP_NOP) after ProTx payload -> ExtractProTxPayload marks malformed
    {
        CMutableTransaction mtxTrailOp(txValid);
        mtxTrailOp.vout[0].scriptPubKey << OP_NOP;
        const CTransaction txTrailOp(mtxTrailOp);
        BOOST_CHECK(!dip3::IsProTxPayloadScript(txTrailOp.vout[0].scriptPubKey));

        std::vector<unsigned char> vchPayload;
        bool fMalformed = false;
        BOOST_CHECK_EQUAL(dip3::ExtractProTxPayload(txTrailOp, vchPayload, fMalformed), dip3::PROTX_NONE);
        BOOST_CHECK(fMalformed);

        CBlockIndex idxZero;
        idxZero.nHeight = 0;
        CValidationState st;
        BOOST_CHECK(!mgr.CheckSpecialTx(txTrailOp, &idxZero, st, view));
        BOOST_CHECK_EQUAL(st.GetRejectReason(), "bad-protx-malformed");
    }

    // 4. Non-ProTx OP_RETURN with non-push opcode (OP_RETURN OP_NOP) is ignored cleanly without malformed error
    {
        CMutableTransaction mtxNonPush;
        mtxNonPush.vin.emplace_back(COutPoint(GetRandHash(), 2));
        mtxNonPush.vout.emplace_back(0, CScript() << OP_RETURN << OP_NOP);
        const CTransaction txNonPush(mtxNonPush);

        std::vector<unsigned char> vchPayload;
        bool fMalformed = true;
        BOOST_CHECK_EQUAL(dip3::ExtractProTxPayload(txNonPush, vchPayload, fMalformed), dip3::PROTX_NONE);
        BOOST_CHECK(!fMalformed);
    }
}

namespace {

CPubKey MakeCanonicalTaprootOwnerKey(const CXOnlyPubKey& q)
{
    std::vector<unsigned char> raw(33);
    raw[0] = 0x02;
    std::memcpy(raw.data() + 1, q.begin(), 32);
    CPubKey pk(raw);
    BOOST_REQUIRE(pk.IsCompressed());
    BOOST_REQUIRE(pk.IsFullyValid());
    return pk;
}

struct SortedMuSigParticipant {
    CKey key;
    CPubKey pk;
    CXOnlyPubKey xonly;
};

std::vector<SortedMuSigParticipant> BuildSortedMuSigParticipants(size_t nCount)
{
    std::vector<SortedMuSigParticipant> parts(nCount);
    for (size_t i = 0; i < nCount; ++i) {
        parts[i].key.MakeNewKey(true);
        parts[i].pk = parts[i].key.GetPubKey();
        parts[i].xonly = CXOnlyPubKey(parts[i].pk);
    }
    std::sort(parts.begin(), parts.end(), [](const SortedMuSigParticipant& a, const SortedMuSigParticipant& b) {
        return a.pk < b.pk;
    });
    return parts;
}

std::vector<unsigned char> SignMuSig2TapTweakMessage(const std::vector<SortedMuSigParticipant>& parts,
                                                     const uint256& msgHash,
                                                     const uint256* pMerkleRoot,
                                                     CXOnlyPubKey& internalXOnlyOut,
                                                     CXOnlyPubKey& tweakedQOut,
                                                     bool& parityOut)
{
    std::vector<CPubKey> pubkeys;
    pubkeys.reserve(parts.size());
    for (const auto& p : parts) {
        pubkeys.push_back(p.pk);
    }
    musig2::KeyAggCache cache;
    BOOST_REQUIRE(musig2::KeyAgg(pubkeys, internalXOnlyOut, cache, /*fSort=*/false));
    BOOST_REQUIRE(musig2::ApplyTapTweak(cache, pMerkleRoot, tweakedQOut, &parityOut));

    std::vector<musig2::SecNonce> secNonces(parts.size());
    std::vector<musig2::PubNonce> pubNonces(parts.size());
    for (size_t i = 0; i < parts.size(); ++i) {
        BOOST_REQUIRE(musig2::NonceGen(&parts[i].key, parts[i].pk, secNonces[i], pubNonces[i], &msgHash, &cache));
    }
    musig2::AggNonce aggNonce;
    BOOST_REQUIRE(musig2::NonceAgg(pubNonces, aggNonce));
    musig2::Session session;
    BOOST_REQUIRE(musig2::SessionInit(aggNonce, msgHash, cache, session));

    std::vector<musig2::PartialSig> partialSigs(parts.size());
    for (size_t i = 0; i < parts.size(); ++i) {
        BOOST_REQUIRE(musig2::PartialSign(secNonces[i], parts[i].key, cache, session, partialSigs[i]));
        BOOST_REQUIRE(!secNonces[i].IsAvailable());
        BOOST_REQUIRE(musig2::PartialSigVerify(partialSigs[i], pubNonces[i], parts[i].pk, cache, session));
    }
    std::vector<unsigned char> sig64;
    BOOST_REQUIRE(musig2::PartialSigAgg(session, partialSigs, sig64));
    BOOST_REQUIRE_EQUAL(sig64.size(), 64U);
    return sig64;
}

std::vector<unsigned char> MakeTwoLeafControlBlock(const CXOnlyPubKey& internalKey,
                                                   bool parity,
                                                   const uint256& siblingHash)
{
    std::vector<unsigned char> cb;
    cb.reserve(65);
    cb.push_back(static_cast<unsigned char>(0xc0 | (parity ? 1 : 0)));
    cb.insert(cb.end(), internalKey.begin(), internalKey.end());
    cb.insert(cb.end(), siblingHash.begin(), siblingHash.end());
    return cb;
}

CTransaction WrapProRegV3(const dip3::CProRegTx& ptxIn, const COutPoint& feeOut)
{
    CMutableTransaction mtx;
    mtx.vin.push_back(CTxIn(feeOut));
    dip3::CProRegTx ptx = ptxIn;
    ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtx));
    mtx.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx)));
    return CTransaction(mtx);
}

} // namespace

BOOST_AUTO_TEST_CASE(proreg_v3_taproot_keypath_musig2_and_proupreg_ktprotx)
{
    ECCVerifyHandle verifyHandle;
    dip3::CDeterministicMNManager mgr(1 << 20, /*fMemory=*/true, /*fWipe=*/true);
    CCoinsView coinsDummy;
    CCoinsViewCache view(&coinsDummy);

    const std::vector<SortedMuSigParticipant> coOwners = BuildSortedMuSigParticipants(3);
    std::vector<CXOnlyPubKey> xOnlyCoOwners;
    for (const auto& p : coOwners) {
        xOnlyCoOwners.push_back(p.xonly);
    }

    // Build 2-leaf Tapscript tree:
    // Leaf 0: CSV + OP_CTV unilateral refund leaf
    // Leaf 1: 2-of-3 KTPROTX operational admin leaf
    const CScript leaf0 = CScript() << static_cast<int64_t>(2880) << OP_CHECKSEQUENCEVERIFY << OP_DROP
                                    << ToByteVector(GetRandHash()) << OP_CHECKTEMPLATEVERIFY;
    const CScript leaf1 = dip3::BuildKtProTxAdminLeafScript(2, xOnlyCoOwners);
    BOOST_REQUIRE(!leaf1.empty());
    const uint256 hLeaf0 = ComputeTapLeafHash(0xc0, leaf0);
    const uint256 hLeaf1 = ComputeTapLeafHash(0xc0, leaf1);
    const uint256 merkleRoot = ComputeTapBranchHash(hLeaf0, hLeaf1);

    // Derive internal aggregate pubkey + tweaked Taproot output key Q
    std::vector<CPubKey> aggInputPks = {coOwners[0].pk, coOwners[1].pk, coOwners[2].pk};
    CXOnlyPubKey internalXOnly;
    musig2::KeyAggCache keyAggCache;
    BOOST_REQUIRE(musig2::KeyAgg(aggInputPks, internalXOnly, keyAggCache, /*fSort=*/false));
    CXOnlyPubKey tweakedQ;
    bool parity = false;
    BOOST_REQUIRE(musig2::ApplyTapTweak(keyAggCache, &merkleRoot, tweakedQ, &parity));

    const CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(20);
    const COutPoint colOut(GetRandHash(), 0);
    const COutPoint feeReg(GetRandHash(), 1);
    const CScript tapCollateralSpk = GetScriptForDestination(WitnessV1Taproot(tweakedQ));
    view.AddCoin(colOut, Coin(CTxOut(colAmt, tapCollateralSpk), 1, false, false), false);
    view.AddCoin(feeReg, Coin(CTxOut(1 * COIN, tapCollateralSpk), 1, false, false), false);

    // Seed pre-registration block idxPrev at height 19
    CBlockIndex idxPrev;
    idxPrev.nHeight = 19;
    uint256 prevHash = GetRandHash();
    idxPrev.phashBlock = &prevHash;
    CValidationState stSeed;
    BOOST_REQUIRE(mgr.ProcessBlock(CBlock(), &idxPrev, stSeed, view, false));

    // Co-owner payout scripts across P2PKH, WitnessV0KeyHash, and WitnessV1Taproot
    const CScript spkPay0 = GetScriptForDestination(coOwners[0].pk.GetID());
    const CScript spkPay1 = GetScriptForDestination(WitnessV0KeyHash(coOwners[1].pk.GetID()));
    const CScript spkPay2 = GetScriptForDestination(WitnessV1Taproot(coOwners[2].xonly));

    CBLSSecretKey opSk1, opSk2;
    opSk1.MakeNewKey();
    opSk2.MakeNewKey();

    CMutableTransaction mtxReg;
    mtxReg.vin.push_back(CTxIn(feeReg));
    dip3::CProRegTx regPtx;
    regPtx.nVersion = 3;
    regPtx.collateralOutpoint = colOut;
    regPtx.addr = LookupNumeric("198.51.100.40", 27999);
    regPtx.pubKeyOwner = MakeCanonicalTaprootOwnerKey(tweakedQ);
    regPtx.blsPubKeyOperator = CBLSPubKey(opSk1);
    BOOST_REQUIRE(regPtx.blsPoP.SignPoP(opSk1));
    regPtx.keyIDVoting = coOwners[0].pk.GetID();
    regPtx.nOperatorReward = 500;
    regPtx.vPayees = {
        dip3::CMasternodePayeeShare(spkPay0, 5000),
        dip3::CMasternodePayeeShare(spkPay1, 3000),
        dip3::CMasternodePayeeShare(spkPay2, 2000),
    };
    regPtx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxReg));
    regPtx.nAuthMode = dip3::PROTX_AUTH_TAPROOT_KEYPATH;

    const uint256 regKeyPathHash = dip3::ComputeProTxKeyPathSigHash(regPtx.GetSignHash());
    CXOnlyPubKey signedInternal, signedQ;
    bool signedParity = false;
    regPtx.vchSig = SignMuSig2TapTweakMessage(coOwners, regKeyPathHash, &merkleRoot, signedInternal, signedQ, signedParity);
    BOOST_REQUIRE(signedInternal == internalXOnly);
    BOOST_REQUIRE(signedQ == tweakedQ);
    BOOST_REQUIRE_EQUAL(signedParity, parity);

    const CScript regPayloadSpk = dip3::BuildProTxScript(dip3::PROTX_REG, regPtx);
    BOOST_CHECK(dip3::IsProTxPayloadScript(regPayloadSpk));
    mtxReg.vout.push_back(CTxOut(0, regPayloadSpk));
    const CTransaction txReg(mtxReg);
    const uint256 proTxHash = txReg.GetHash();

    CBlock blkReg;
    blkReg.vtx.push_back(txReg);
    CBlockIndex idxReg;
    idxReg.nHeight = 20;
    idxReg.pprev = &idxPrev;
    uint256 regHash = GetRandHash();
    idxReg.phashBlock = &regHash;

    CValidationState stReg;
    BOOST_REQUIRE_MESSAGE(mgr.ProcessBlock(blkReg, &idxReg, stReg, view, false), stReg.GetRejectReason());
    const dip3::CDeterministicMNList listReg = mgr.GetListForBlock(&idxReg);
    const dip3::CDeterministicMN* dmnReg = listReg.GetMN(proTxHash);
    BOOST_REQUIRE(dmnReg != nullptr);
    BOOST_CHECK(dmnReg->state.fTaprootCollateral);
    BOOST_CHECK(dmnReg->state.IsSharedOrTaproot());
    BOOST_REQUIRE_EQUAL(dmnReg->state.vPayees.size(), 3U);
    BOOST_CHECK_EQUAL(dmnReg->state.vPayees[0].nShareBps, 5000);
    BOOST_CHECK_EQUAL(dmnReg->state.vPayees[1].nShareBps, 3000);
    BOOST_CHECK_EQUAL(dmnReg->state.vPayees[2].nShareBps, 2000);
    BOOST_CHECK(dmnReg->state.scriptPayout == spkPay0);

    // Evodb list & diff serialization round-trips must preserve fTaprootCollateral & vPayees
    {
        CDataStream ssList(SER_DISK, CLIENT_VERSION);
        ssList << listReg;
        dip3::CDeterministicMNList decodedList;
        ssList >> decodedList;
        const dip3::CDeterministicMN* dmnDecoded = decodedList.GetMN(proTxHash);
        BOOST_REQUIRE(dmnDecoded != nullptr);
        BOOST_CHECK(dmnDecoded->state.fTaprootCollateral);
        BOOST_CHECK(dmnDecoded->state.vPayees == dmnReg->state.vPayees);

        // Legacy list missing trailing mapSharedMeta catches EOF cleanly and clears shared meta
        CDataStream ssLegacy(SER_DISK, CLIENT_VERSION);
        dip3::CDeterministicMNList listEmptyPrev;
        ssLegacy << listReg.blockHash << listReg.nHeight << listReg.nTotalRegisteredCount << listReg.mapMNs;
        std::map<uint256, int> mapOpHeights;
        mapOpHeights.emplace(proTxHash, 20);
        ssLegacy << mapOpHeights;
        dip3::CDeterministicMNList decodedLegacy;
        ssLegacy >> decodedLegacy;
        const dip3::CDeterministicMN* dmnLegacy = decodedLegacy.GetMN(proTxHash);
        BOOST_REQUIRE(dmnLegacy != nullptr);
        BOOST_CHECK(!dmnLegacy->state.fTaprootCollateral);
        BOOST_CHECK(dmnLegacy->state.vPayees.empty());
        BOOST_CHECK_EQUAL(dmnLegacy->state.nOperatorKeyHeight, 20);

        // Diff round-trip (BuildListDiff / ApplyDiffToList) preserves mapSharedMeta
        dip3::CDeterministicMNListDiff diff;
        diff.baseBlockHash = listEmptyPrev.blockHash;
        diff.blockHash = listReg.blockHash;
        diff.nHeight = listReg.nHeight;
        diff.nTotalRegisteredCount = listReg.nTotalRegisteredCount;
        diff.addedMNs.push_back(*dmnReg);
        diff.mapOpKeyHeights.emplace(proTxHash, 20);
        dip3::CDeterministicMNSharedMeta meta;
        meta.nCollateralType = 1;
        meta.vPayees = dmnReg->state.vPayees;
        diff.mapSharedMeta.emplace(proTxHash, meta);
        CDataStream ssDiff(SER_DISK, CLIENT_VERSION);
        ssDiff << diff;
        dip3::CDeterministicMNListDiff decodedDiff;
        ssDiff >> decodedDiff;
        BOOST_CHECK_EQUAL(decodedDiff.mapSharedMeta.size(), 1U);
        BOOST_CHECK(decodedDiff.mapSharedMeta[proTxHash].vPayees == dmnReg->state.vPayees);
    }

    // Advance height past ProUpReg cooldown and set scriptOperatorPayout via ProUpServ
    const int nCooldown = std::max(1, Params().GetConsensus().nProUpRegCooldownBlocks);
    CBlockIndex idxServ;
    idxServ.nHeight = 21;
    idxServ.pprev = &idxReg;
    uint256 servHash = GetRandHash();
    idxServ.phashBlock = &servHash;
    {
        CMutableTransaction mtxServ;
        mtxServ.vin.push_back(CTxIn(COutPoint(GetRandHash(), 1)));
        dip3::CProUpServTx pServ;
        pServ.nVersion = 1;
        pServ.proTxHash = proTxHash;
        pServ.addr = LookupNumeric("198.51.100.41", 27999);
        pServ.scriptOperatorPayout = GetScriptForDestination(coOwners[1].pk.GetID());
        pServ.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxServ));
        BOOST_REQUIRE(pServ.blsSig.Sign(opSk1, pServ.GetSignHash(), GetBLSDomainTag(BLSDomain::PROTX_UPSERV)));
        mtxServ.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPSERV, pServ)));
        CBlock blkServ;
        blkServ.vtx.push_back(CTransaction(mtxServ));
        CValidationState stServ;
        BOOST_REQUIRE_MESSAGE(mgr.ProcessBlock(blkServ, &idxServ, stServ, view, false), stServ.GetRejectReason());
    }

    CBlockIndex idxPreUp;
    idxPreUp.nHeight = std::max(21, 20 + nCooldown - 1);
    idxPreUp.pprev = &idxServ;
    uint256 preUpHash = GetRandHash();
    idxPreUp.phashBlock = &preUpHash;
    CValidationState stPreUp;
    BOOST_REQUIRE(mgr.ProcessBlock(CBlock(), &idxPreUp, stPreUp, view, false));

    // 1. CProUpRegTx v2 downgrade attempt targeting v3 shared MN MUST be rejected with bad-proupreg-version
    {
        CMutableTransaction mtxBadV2;
        mtxBadV2.vin.push_back(CTxIn(COutPoint(GetRandHash(), 1)));
        dip3::CProUpRegTx upV2;
        upV2.nVersion = 2;
        upV2.proTxHash = proTxHash;
        upV2.blsPubKeyOperator = CBLSPubKey(opSk2);
        BOOST_REQUIRE(upV2.blsPoP.SignPoP(opSk2));
        upV2.keyIDVoting = coOwners[1].pk.GetID();
        upV2.scriptPayout = spkPay2;
        upV2.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxBadV2));
        BOOST_REQUIRE(coOwners[0].key.Sign(upV2.GetSignHash(), upV2.vchSig));
        mtxBadV2.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPREG, upV2)));

        CValidationState stBadV2;
        BOOST_CHECK(!mgr.CheckSpecialTx(CTransaction(mtxBadV2), &idxPreUp, stBadV2, view));
        BOOST_CHECK_EQUAL(stBadV2.GetRejectReason(), "bad-proupreg-version");
    }

    // 2. CProUpRegTx v3 authorized via 2-of-3 KTPROTX Tapscript leaf rotates operator cleanly
    // while keeping vPayees & fTaprootCollateral strictly immutable
    CMutableTransaction mtxUpV3;
    mtxUpV3.vin.push_back(CTxIn(COutPoint(GetRandHash(), 1)));
    dip3::CProUpRegTx upV3;
    upV3.nVersion = 3;
    upV3.proTxHash = proTxHash;
    upV3.blsPubKeyOperator = CBLSPubKey(opSk2);
    BOOST_REQUIRE(upV3.blsPoP.SignPoP(opSk2));
    upV3.keyIDVoting = coOwners[2].pk.GetID();
    upV3.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxUpV3));
    upV3.nAuthMode = dip3::PROTX_AUTH_TAPROOT_SCRIPT;
    upV3.tapscriptAuth.leafScript.assign(leaf1.begin(), leaf1.end());
    upV3.tapscriptAuth.controlBlock = MakeTwoLeafControlBlock(internalXOnly, parity, hLeaf0);
    const uint256 upTapMsgHash = dip3::ComputeProTxTapscriptSigHash(hLeaf1, upV3.GetSignHash());
    std::vector<unsigned char> sig0, sig2;
    BOOST_REQUIRE(coOwners[0].key.SignSchnorr(upTapMsgHash, sig0));
    BOOST_REQUIRE(coOwners[2].key.SignSchnorr(upTapMsgHash, sig2));
    upV3.tapscriptAuth.vchSigs = {sig0, {}, sig2};
    mtxUpV3.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPREG, upV3)));
    const CTransaction txUpV3(mtxUpV3);

    CBlock blkUp;
    blkUp.vtx.push_back(txUpV3);
    CBlockIndex idxUp;
    idxUp.nHeight = idxPreUp.nHeight + 1;
    idxUp.pprev = &idxPreUp;
    uint256 upHash = GetRandHash();
    idxUp.phashBlock = &upHash;

    CValidationState stUp;
    BOOST_REQUIRE_MESSAGE(mgr.ProcessBlock(blkUp, &idxUp, stUp, view, false), stUp.GetRejectReason());
    const dip3::CDeterministicMNList listUp = mgr.GetListForBlock(&idxUp);
    const dip3::CDeterministicMN* dmnUp = listUp.GetMN(proTxHash);
    BOOST_REQUIRE(dmnUp != nullptr);
    BOOST_CHECK(dmnUp->state.blsPubKeyOperator == CBLSPubKey(opSk2));
    BOOST_CHECK(dmnUp->state.keyIDVoting == coOwners[2].pk.GetID());
    BOOST_CHECK(dmnUp->state.scriptOperatorPayout.empty());
    BOOST_CHECK(dmnUp->state.fTaprootCollateral);
    BOOST_CHECK(dmnUp->state.vPayees == dmnReg->state.vPayees);
    BOOST_CHECK(dmnUp->state.scriptPayout == spkPay0);

    // 3. UndoBlock rolls back operator rotation while preserving vPayees & fTaprootCollateral
    BOOST_REQUIRE(mgr.UndoBlock(blkUp, &idxUp));
    const dip3::CDeterministicMNList listUndone = mgr.GetListForBlock(&idxPreUp);
    const dip3::CDeterministicMN* dmnUndone = listUndone.GetMN(proTxHash);
    BOOST_REQUIRE(dmnUndone != nullptr);
    BOOST_CHECK(dmnUndone->state.blsPubKeyOperator == CBLSPubKey(opSk1));
    BOOST_CHECK(dmnUndone->state.fTaprootCollateral);
    BOOST_CHECK(dmnUndone->state.vPayees == dmnReg->state.vPayees);
}

BOOST_AUTO_TEST_CASE(proreg_v3_validation_bounds_consortium_and_p2pkh_multi_payee)
{
    ECCVerifyHandle verifyHandle;
    dip3::CDeterministicMNManager mgr(1 << 20, /*fMemory=*/true, /*fWipe=*/true);
    CCoinsView coinsDummy;
    CCoinsViewCache view(&coinsDummy);

    CBlockIndex idxPrev;
    idxPrev.nHeight = 19;
    uint256 prevHash = GetRandHash();
    idxPrev.phashBlock = &prevHash;
    CValidationState stSeed;
    BOOST_REQUIRE(mgr.ProcessBlock(CBlock(), &idxPrev, stSeed, view, false));

    const CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(20);
    std::vector<SortedMuSigParticipant> coOwners = BuildSortedMuSigParticipants(3);
    std::vector<CXOnlyPubKey> xOnly3 = {coOwners[0].xonly, coOwners[1].xonly, coOwners[2].xonly};

    // Single-key Taproot collateral (for negative validation checks)
    CKey tapKey;
    tapKey.MakeNewKey(true);
    const CXOnlyPubKey tapInternal(tapKey.GetPubKey());
    bool tapParity = false;
    const CPubKey tapTweakedFull = tapInternal.CreateTapTweak(nullptr, &tapParity);
    const CXOnlyPubKey tapQ(tapTweakedFull);
    const COutPoint colTap(GetRandHash(), 0);
    const CScript spkColTap = GetScriptForDestination(WitnessV1Taproot(tapQ));
    view.AddCoin(colTap, Coin(CTxOut(colAmt, spkColTap), 1, false, false), false);

    // P2PKH collateral
    CKey p2pkhKey;
    p2pkhKey.MakeNewKey(true);
    const COutPoint colP2pkh(GetRandHash(), 0);
    const CScript spkColP2pkh = GetScriptForDestination(p2pkhKey.GetPubKey().GetID());
    view.AddCoin(colP2pkh, Coin(CTxOut(colAmt, spkColP2pkh), 1, false, false), false);

    // Extra keys for payees
    CKey kExtra[5];
    CScript paySpk[5];
    for (int i = 0; i < 5; ++i) {
        kExtra[i].MakeNewKey(true);
        paySpk[i] = GetScriptForDestination(kExtra[i].GetPubKey().GetID());
    }

    auto makeSignedTapBase = [&]() {
        CBLSSecretKey opSk;
        opSk.MakeNewKey();
        dip3::CProRegTx ptx;
        ptx.nVersion = 3;
        ptx.collateralOutpoint = colTap;
        ptx.addr = LookupNumeric("198.51.100.50", 27999);
        ptx.pubKeyOwner = MakeCanonicalTaprootOwnerKey(tapQ);
        ptx.blsPubKeyOperator = CBLSPubKey(opSk);
        BOOST_REQUIRE(ptx.blsPoP.SignPoP(opSk));
        ptx.keyIDVoting = p2pkhKey.GetPubKey().GetID();
        ptx.nOperatorReward = 0;
        ptx.nAuthMode = dip3::PROTX_AUTH_TAPROOT_KEYPATH;
        ptx.vPayees = {dip3::CMasternodePayeeShare(paySpk[0], 5000), dip3::CMasternodePayeeShare(paySpk[1], 5000)};
        return ptx;
    };

    auto checkReject = [&](const CTransaction& tx, const std::string& expectedErr) {
        CValidationState st;
        BOOST_CHECK(!mgr.CheckSpecialTx(tx, &idxPrev, st, view));
        BOOST_CHECK_EQUAL(st.GetRejectReason(), expectedErr);
    };

    // 1. vPayees count bounds (0 and 6)
    {
        auto ptx = makeSignedTapBase();
        ptx.vPayees.clear();
        checkReject(WrapProRegV3(ptx, COutPoint(GetRandHash(), 1)), "bad-protx-payees-count");

        CKey k6;
        k6.MakeNewKey(true);
        ptx.vPayees.clear();
        for (int i = 0; i < 5; ++i) ptx.vPayees.emplace_back(paySpk[i], 2000);
        ptx.vPayees.emplace_back(GetScriptForDestination(k6.GetPubKey().GetID()), 2000);
        checkReject(WrapProRegV3(ptx, COutPoint(GetRandHash(), 1)), "bad-protx-payees-count");
    }

    // 2. Min share (1999 bps), non-10000 sum (9999 / 10001), duplicate script
    {
        auto ptx = makeSignedTapBase();
        ptx.vPayees = {dip3::CMasternodePayeeShare(paySpk[0], 1999), dip3::CMasternodePayeeShare(paySpk[1], 8001)};
        checkReject(WrapProRegV3(ptx, COutPoint(GetRandHash(), 1)), "bad-protx-payee-share");

        ptx.vPayees = {dip3::CMasternodePayeeShare(paySpk[0], 5000), dip3::CMasternodePayeeShare(paySpk[1], 4999)};
        checkReject(WrapProRegV3(ptx, COutPoint(GetRandHash(), 1)), "bad-protx-payee-sum");

        ptx.vPayees = {dip3::CMasternodePayeeShare(paySpk[0], 5000), dip3::CMasternodePayeeShare(paySpk[0], 5000)};
        checkReject(WrapProRegV3(ptx, COutPoint(GetRandHash(), 1)), "bad-protx-dup-payee");
    }

    // 3. Invalid / non-canonical / burn payee scripts
    {
        auto ptx = makeSignedTapBase();
        ptx.vPayees = {dip3::CMasternodePayeeShare(CScript() << OP_RETURN << std::vector<unsigned char>{1, 2, 3}, 5000),
                       dip3::CMasternodePayeeShare(paySpk[1], 5000)};
        checkReject(WrapProRegV3(ptx, COutPoint(GetRandHash(), 1)), "bad-protx-payee-script");

        ptx.vPayees[0].scriptPubKey = CScript() << ToByteVector(kExtra[0].GetPubKey()) << OP_CHECKSIG; // bare P2PK
        checkReject(WrapProRegV3(ptx, COutPoint(GetRandHash(), 1)), "bad-protx-payee-script");

        if (!Params().GetConsensus().mBurnAddresses.empty()) {
            const CScript burnSpk = GetScriptForDestination(DecodeDestination(Params().GetConsensus().mBurnAddresses.begin()->first));
            ptx.vPayees[0].scriptPubKey = burnSpk;
            checkReject(WrapProRegV3(ptx, COutPoint(GetRandHash(), 1)), "bad-protx-payee-script");
        }
    }

    // 4. Canonical 0x02 || Q Taproot owner key check & auth mode mismatch checks
    {
        auto ptx = makeSignedTapBase();
        std::vector<unsigned char> oddOwner(33);
        oddOwner[0] = 0x03;
        std::memcpy(oddOwner.data() + 1, tapQ.begin(), 32);
        ptx.pubKeyOwner = CPubKey(oddOwner);
        checkReject(WrapProRegV3(ptx, COutPoint(GetRandHash(), 1)), "bad-protx-owner-key");

        ptx = makeSignedTapBase();
        ptx.nAuthMode = dip3::PROTX_AUTH_ECDSA_P2PKH;
        checkReject(WrapProRegV3(ptx, COutPoint(GetRandHash(), 1)), "bad-protx-auth-mode");

        ptx.nAuthMode = 9;
        checkReject(WrapProRegV3(ptx, COutPoint(GetRandHash(), 1)), "bad-protx-auth-mode");

        ptx = makeSignedTapBase();
        ptx.collateralOutpoint = colP2pkh;
        ptx.pubKeyOwner = p2pkhKey.GetPubKey();
        ptx.nAuthMode = dip3::PROTX_AUTH_TAPROOT_KEYPATH;
        checkReject(WrapProRegV3(ptx, COutPoint(GetRandHash(), 1)), "bad-protx-auth-mode");
    }

    // 5. Consortium OP_CHECKSIGADD leaf + KTPROTX M<N vs M==N + CSV leaf + NULLFAIL + control block
    {
        const CScript csvLeaf = CScript() << static_cast<int64_t>(2880) << OP_CHECKSEQUENCEVERIFY << OP_DROP
                                          << ToByteVector(GetRandHash()) << OP_CHECKTEMPLATEVERIFY;
        const CScript consortiumLeaf = dip3::BuildTapscriptMultisigLeafScript(2, xOnly3, /*fExactMatch=*/true);
        const CScript admin2of3Leaf = dip3::BuildKtProTxAdminLeafScript(2, xOnly3);
        const CScript admin3of3Leaf = dip3::BuildKtProTxAdminLeafScript(3, xOnly3);

        const uint256 hCsv = ComputeTapLeafHash(0xc0, csvLeaf);
        const uint256 hCons = ComputeTapLeafHash(0xc0, consortiumLeaf);
        const uint256 hAdm23 = ComputeTapLeafHash(0xc0, admin2of3Leaf);
        const uint256 hAdm33 = ComputeTapLeafHash(0xc0, admin3of3Leaf);

        // Two-leaf tree {csvLeaf, consortiumLeaf}
        const uint256 rootCons = ComputeTapBranchHash(hCsv, hCons);
        std::vector<CPubKey> aggPks = {coOwners[0].pk, coOwners[1].pk, coOwners[2].pk};
        CXOnlyPubKey intKey, consQ;
        musig2::KeyAggCache cacheCons;
        BOOST_REQUIRE(musig2::KeyAgg(aggPks, intKey, cacheCons, /*fSort=*/false));
        bool consParity = false;
        BOOST_REQUIRE(musig2::ApplyTapTweak(cacheCons, &rootCons, consQ, &consParity));

        const COutPoint colCons(GetRandHash(), 0);
        view.AddCoin(colCons, Coin(CTxOut(colAmt, GetScriptForDestination(WitnessV1Taproot(consQ))), 1, false, false), false);

        auto buildConsTx = [&](const CScript& leaf, const uint256& hLeaf, const uint256& sibling,
                               bool leafParity, const std::vector<size_t>& signers,
                               bool corruptOneEmpty = false, uint8_t leafVerByte = 0xc0) {
            CMutableTransaction mtx;
            mtx.vin.push_back(CTxIn(COutPoint(GetRandHash(), 1)));
            CBLSSecretKey opSk;
            opSk.MakeNewKey();
            dip3::CProRegTx ptx;
            ptx.nVersion = 3;
            ptx.collateralOutpoint = colCons;
            ptx.addr = LookupNumeric("198.51.100.51", 27999);
            ptx.pubKeyOwner = MakeCanonicalTaprootOwnerKey(consQ);
            ptx.blsPubKeyOperator = CBLSPubKey(opSk);
            BOOST_REQUIRE(ptx.blsPoP.SignPoP(opSk));
            ptx.keyIDVoting = coOwners[0].pk.GetID();
            ptx.vPayees = {dip3::CMasternodePayeeShare(paySpk[0], 5000), dip3::CMasternodePayeeShare(paySpk[1], 5000)};
            ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtx));
            ptx.nAuthMode = dip3::PROTX_AUTH_TAPROOT_SCRIPT;
            ptx.tapscriptAuth.leafScript.assign(leaf.begin(), leaf.end());
            ptx.tapscriptAuth.controlBlock = MakeTwoLeafControlBlock(intKey, leafParity, sibling);
            ptx.tapscriptAuth.controlBlock[0] = static_cast<unsigned char>(leafVerByte | (leafParity ? 1 : 0));
            const uint256 msgHash = dip3::ComputeProTxTapscriptSigHash(hLeaf, ptx.GetSignHash());
            ptx.tapscriptAuth.vchSigs.assign(3, {});
            for (size_t idx : signers) {
                BOOST_REQUIRE(coOwners[idx].key.SignSchnorr(msgHash, ptx.tapscriptAuth.vchSigs[idx]));
            }
            if (corruptOneEmpty) {
                for (size_t idx = 0; idx < 3; ++idx) {
                    if (ptx.tapscriptAuth.vchSigs[idx].empty()) {
                        ptx.tapscriptAuth.vchSigs[idx].assign(64, 0xab);
                        break;
                    }
                }
            }
            mtx.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx)));
            return CTransaction(mtx);
        };

        // Wrong leaf version byte 0xc2 -> bad-protx-tapscript-tweak
        checkReject(buildConsTx(consortiumLeaf, hCons, hCsv, consParity, {0, 1}, false, 0xc2), "bad-protx-tapscript-tweak");
        // CSV leaf fails template parser -> bad-protx-tapscript-template
        checkReject(buildConsTx(csvLeaf, hCsv, hCons, consParity, {0, 1}), "bad-protx-tapscript-template");
        // NULLFAIL: non-empty invalid signature -> bad-protx-tapscript-sig
        checkReject(buildConsTx(consortiumLeaf, hCons, hCsv, consParity, {0, 1}, true), "bad-protx-tapscript-sig");
        // Insufficient sigs (1 of 2) -> bad-protx-tapscript-sig
        checkReject(buildConsTx(consortiumLeaf, hCons, hCsv, consParity, {0}), "bad-protx-tapscript-sig");
        // Too many sigs (3 of 2 under OP_NUMEQUAL) -> bad-protx-tapscript-sig
        checkReject(buildConsTx(consortiumLeaf, hCons, hCsv, consParity, {0, 1, 2}), "bad-protx-tapscript-sig");

        // Exact 2-of-3 consortium signature SUCCEEDS
        CValidationState stOkCons;
        BOOST_CHECK_MESSAGE(mgr.CheckSpecialTx(buildConsTx(consortiumLeaf, hCons, hCsv, consParity, {0, 2}), &idxPrev, stOkCons, view),
                            stOkCons.GetRejectReason());

        // Two-leaf tree {admin2of3Leaf, admin3of3Leaf}
        const uint256 rootAdm = ComputeTapBranchHash(hAdm23, hAdm33);
        musig2::KeyAggCache cacheAdm;
        CXOnlyPubKey intAdm, admQ;
        BOOST_REQUIRE(musig2::KeyAgg(aggPks, intAdm, cacheAdm, /*fSort=*/false));
        bool admParity = false;
        BOOST_REQUIRE(musig2::ApplyTapTweak(cacheAdm, &rootAdm, admQ, &admParity));
        const COutPoint colAdm(GetRandHash(), 0);
        view.AddCoin(colAdm, Coin(CTxOut(colAmt, GetScriptForDestination(WitnessV1Taproot(admQ))), 1, false, false), false);

        auto buildAdmTx = [&](const CScript& leaf, const uint256& hLeaf, const uint256& sibling, const std::vector<size_t>& signers) {
            CMutableTransaction mtx;
            mtx.vin.push_back(CTxIn(COutPoint(GetRandHash(), 1)));
            CBLSSecretKey opSk;
            opSk.MakeNewKey();
            dip3::CProRegTx ptx;
            ptx.nVersion = 3;
            ptx.collateralOutpoint = colAdm;
            ptx.addr = LookupNumeric("198.51.100.52", 27999);
            ptx.pubKeyOwner = MakeCanonicalTaprootOwnerKey(admQ);
            ptx.blsPubKeyOperator = CBLSPubKey(opSk);
            BOOST_REQUIRE(ptx.blsPoP.SignPoP(opSk));
            ptx.keyIDVoting = coOwners[0].pk.GetID();
            ptx.vPayees = {dip3::CMasternodePayeeShare(paySpk[0], 5000), dip3::CMasternodePayeeShare(paySpk[1], 5000)};
            ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtx));
            ptx.nAuthMode = dip3::PROTX_AUTH_TAPROOT_SCRIPT;
            ptx.tapscriptAuth.leafScript.assign(leaf.begin(), leaf.end());
            ptx.tapscriptAuth.controlBlock = MakeTwoLeafControlBlock(intAdm, admParity, sibling);
            const uint256 msgHash = dip3::ComputeProTxTapscriptSigHash(hLeaf, ptx.GetSignHash());
            ptx.tapscriptAuth.vchSigs.assign(3, {});
            for (size_t idx : signers) {
                BOOST_REQUIRE(coOwners[idx].key.SignSchnorr(msgHash, ptx.tapscriptAuth.vchSigs[idx]));
            }
            mtx.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx)));
            return CTransaction(mtx);
        };

        // KTPROTX M < N (2-of-3) rejected on ProRegTx v3 -> bad-protx-tapscript-template
        checkReject(buildAdmTx(admin2of3Leaf, hAdm23, hAdm33, {0, 1}), "bad-protx-tapscript-template");
        // KTPROTX M == N (3-of-3) accepted on ProRegTx v3
        CValidationState stOkAdm;
        BOOST_CHECK_MESSAGE(mgr.CheckSpecialTx(buildAdmTx(admin3of3Leaf, hAdm33, hAdm23, {0, 1, 2}), &idxPrev, stOkAdm, view),
                            stOkAdm.GetRejectReason());
    }

    // 6. P2PKH collateral v3 multi-payee succeeds; CProUpRegTx v3 on v2 single-owner MN rejected
    {
        CMutableTransaction mtxP2pkh;
        mtxP2pkh.vin.push_back(CTxIn(COutPoint(GetRandHash(), 1)));
        CBLSSecretKey opSkP2pkh;
        opSkP2pkh.MakeNewKey();
        dip3::CProRegTx ptx;
        ptx.nVersion = 3;
        ptx.collateralOutpoint = colP2pkh;
        ptx.addr = LookupNumeric("198.51.100.53", 27999);
        ptx.pubKeyOwner = p2pkhKey.GetPubKey();
        ptx.blsPubKeyOperator = CBLSPubKey(opSkP2pkh);
        BOOST_REQUIRE(ptx.blsPoP.SignPoP(opSkP2pkh));
        ptx.keyIDVoting = p2pkhKey.GetPubKey().GetID();
        ptx.vPayees = {dip3::CMasternodePayeeShare(paySpk[0], 6000), dip3::CMasternodePayeeShare(paySpk[1], 4000)};
        ptx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxP2pkh));
        ptx.nAuthMode = dip3::PROTX_AUTH_ECDSA_P2PKH;
        BOOST_REQUIRE(p2pkhKey.Sign(ptx.GetSignHash(), ptx.vchSig));
        mtxP2pkh.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_REG, ptx)));
        CValidationState stP2pkh;
        BOOST_CHECK_MESSAGE(mgr.CheckSpecialTx(CTransaction(mtxP2pkh), &idxPrev, stP2pkh, view), stP2pkh.GetRejectReason());

        // Register a legacy v2 MN on colTap->no (on a fresh P2PKH collateral) and ensure v3 ProUpRegTx fails
        CKey v2Owner;
        v2Owner.MakeNewKey(true);
        const COutPoint colV2(GetRandHash(), 0);
        view.AddCoin(colV2, Coin(CTxOut(colAmt, GetScriptForDestination(v2Owner.GetPubKey().GetID())), 1, false, false), false);
        CBLSSecretKey opSkV2, opSkV2New;
        opSkV2.MakeNewKey();
        opSkV2New.MakeNewKey();
        const CTransaction txV2Reg = BuildProRegTransaction(
            colV2, LookupNumeric("198.51.100.54", 27999), v2Owner, opSkV2, paySpk[2], COutPoint(GetRandHash(), 1));
        CBlock blkV2;
        blkV2.vtx.push_back(txV2Reg);
        CBlockIndex idxV2;
        idxV2.nHeight = 20;
        idxV2.pprev = &idxPrev;
        uint256 hV2 = GetRandHash();
        idxV2.phashBlock = &hV2;
        CValidationState stV2;
        BOOST_REQUIRE(mgr.ProcessBlock(blkV2, &idxV2, stV2, view, false));

        CMutableTransaction mtxBadUpV3;
        mtxBadUpV3.vin.push_back(CTxIn(COutPoint(GetRandHash(), 1)));
        dip3::CProUpRegTx upV3;
        upV3.nVersion = 3;
        upV3.proTxHash = txV2Reg.GetHash();
        upV3.blsPubKeyOperator = CBLSPubKey(opSkV2New);
        BOOST_REQUIRE(upV3.blsPoP.SignPoP(opSkV2New));
        upV3.keyIDVoting = v2Owner.GetPubKey().GetID();
        upV3.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxBadUpV3));
        upV3.nAuthMode = dip3::PROTX_AUTH_ECDSA_P2PKH;
        BOOST_REQUIRE(v2Owner.Sign(upV3.GetSignHash(), upV3.vchSig));
        mtxBadUpV3.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPREG, upV3)));
        CValidationState stUpV3;
        BOOST_CHECK(!mgr.CheckSpecialTx(CTransaction(mtxBadUpV3), &idxV2, stUpV3, view));
        BOOST_CHECK_EQUAL(stUpV3.GetRejectReason(), "bad-proupreg-version");
    }

    // 7. IsProTxPayloadScript accepts <= 2048B and rejects > 2048B
    {
        std::vector<unsigned char> okPayload(2000, 0x42);
        std::memcpy(okPayload.data(), dip3::PROTX_MAGIC, sizeof(dip3::PROTX_MAGIC));
        okPayload[sizeof(dip3::PROTX_MAGIC)] = dip3::PROTX_REG;
        const CScript okScript = CScript() << OP_RETURN << okPayload;
        BOOST_CHECK_LE(okScript.size(), dip3::MAX_PROTX_PAYLOAD_SCRIPT_SIZE);
        BOOST_CHECK(dip3::IsProTxPayloadScript(okScript));

        std::vector<unsigned char> tooBigPayload(2050, 0x42);
        std::memcpy(tooBigPayload.data(), dip3::PROTX_MAGIC, sizeof(dip3::PROTX_MAGIC));
        tooBigPayload[sizeof(dip3::PROTX_MAGIC)] = dip3::PROTX_REG;
        const CScript bigScript = CScript() << OP_RETURN << tooBigPayload;
        BOOST_CHECK_GT(bigScript.size(), dip3::MAX_PROTX_PAYLOAD_SCRIPT_SIZE);
        BOOST_CHECK(!dip3::IsProTxPayloadScript(bigScript));
    }
}

BOOST_AUTO_TEST_CASE(dip3_self_collateral_spend_rejected_in_checkspecialtx)
{
    dip3::CDeterministicMNManager mgr(1 << 20, /*fMemory=*/true, /*fWipe=*/true);
    CCoinsView coinsDummy;
    CCoinsViewCache view(&coinsDummy);

    CKey ownerKey;
    ownerKey.MakeNewKey(true);
    CBLSSecretKey opSk, opSkNew;
    opSk.MakeNewKey();
    opSkNew.MakeNewKey();

    const CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(20);
    const COutPoint colBad(GetRandHash(), 0);
    const COutPoint colGood(GetRandHash(), 0);
    const COutPoint feeIn(GetRandHash(), 1);
    const CScript ownerSpk = GetScriptForDestination(ownerKey.GetPubKey().GetID());
    view.AddCoin(colBad, Coin(CTxOut(colAmt, ownerSpk), 1, false, false), false);
    view.AddCoin(colGood, Coin(CTxOut(colAmt, ownerSpk), 1, false, false), false);
    view.AddCoin(feeIn, Coin(CTxOut(1 * COIN, ownerSpk), 1, false, false), false);

    CBlockIndex idxPrev;
    idxPrev.nHeight = 19;
    uint256 prevHash = GetRandHash();
    idxPrev.phashBlock = &prevHash;
    CValidationState stSeed;
    BOOST_REQUIRE(mgr.ProcessBlock(CBlock(), &idxPrev, stSeed, view, false));

    // 1. ProRegTx spending its own collateral in vin -> bad-protx-collateral-spent-in-tx
    {
        CTransaction txSelfSpend = BuildProRegTransaction(
            colBad, LookupNumeric("198.51.100.40", 27999),
            ownerKey, opSk, ownerSpk, colBad);
        CValidationState st;
        BOOST_CHECK(!mgr.CheckSpecialTx(txSelfSpend, &idxPrev, st, view));
        BOOST_CHECK_EQUAL(st.GetRejectReason(), "bad-protx-collateral-spent-in-tx");
    }

    // 2. Register valid MN with colGood, then reject ProUpServ / ProUpReg / ProUpRev spending colGood
    CTransaction txGood = BuildProRegTransaction(
        colGood, LookupNumeric("198.51.100.41", 27999),
        ownerKey, opSk, ownerSpk, feeIn);
    CBlock blk;
    blk.vtx.push_back(txGood);
    CBlockIndex idxReg;
    idxReg.nHeight = 20;
    idxReg.pprev = &idxPrev;
    uint256 hReg = GetRandHash();
    idxReg.phashBlock = &hReg;
    CValidationState stReg;
    BOOST_REQUIRE(mgr.ProcessBlock(blk, &idxReg, stReg, view, false));
    const uint256 proTxHash = txGood.GetHash();

    {
        CMutableTransaction mtxServ;
        mtxServ.vin.push_back(CTxIn(colGood));
        dip3::CProUpServTx upServ;
        upServ.nVersion = 1;
        upServ.proTxHash = proTxHash;
        upServ.addr = LookupNumeric("198.51.100.42", 27999);
        upServ.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxServ));
        BOOST_REQUIRE(upServ.blsSig.Sign(opSk, upServ.GetSignHash(), GetBLSDomainTag(BLSDomain::PROTX_UPSERV)));
        mtxServ.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPSERV, upServ)));
        CValidationState st;
        BOOST_CHECK(!mgr.CheckSpecialTx(CTransaction(mtxServ), &idxReg, st, view));
        BOOST_CHECK_EQUAL(st.GetRejectReason(), "bad-protx-collateral-spent-in-tx");
    }

    {
        CMutableTransaction mtxUpReg;
        mtxUpReg.vin.push_back(CTxIn(colGood));
        dip3::CProUpRegTx upReg;
        upReg.nVersion = 2;
        upReg.proTxHash = proTxHash;
        upReg.blsPubKeyOperator = CBLSPubKey(opSkNew);
        BOOST_REQUIRE(upReg.blsPoP.SignPoP(opSkNew));
        upReg.keyIDVoting = ownerKey.GetPubKey().GetID();
        upReg.scriptPayout = ownerSpk;
        upReg.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxUpReg));
        BOOST_REQUIRE(ownerKey.Sign(upReg.GetSignHash(), upReg.vchSig));
        mtxUpReg.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPREG, upReg)));
        CValidationState st;
        BOOST_CHECK(!mgr.CheckSpecialTx(CTransaction(mtxUpReg), &idxReg, st, view));
        BOOST_CHECK_EQUAL(st.GetRejectReason(), "bad-protx-collateral-spent-in-tx");
    }

    {
        CMutableTransaction mtxUpRev;
        mtxUpRev.vin.push_back(CTxIn(colGood));
        dip3::CProUpRevTx upRev;
        upRev.nVersion = 1;
        upRev.proTxHash = proTxHash;
        upRev.nReason = 1;
        upRev.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxUpRev));
        BOOST_REQUIRE(upRev.blsSig.Sign(opSk, upRev.GetSignHash(), GetBLSDomainTag(BLSDomain::PROTX_UPREV)));
        mtxUpRev.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPREV, upRev)));
        CValidationState st;
        BOOST_CHECK(!mgr.CheckSpecialTx(CTransaction(mtxUpRev), &idxReg, st, view));
        BOOST_CHECK_EQUAL(st.GetRejectReason(), "bad-protx-collateral-spent-in-tx");
    }
}

#ifdef ENABLE_WALLET
BOOST_AUTO_TEST_CASE(activemasternode_conf_inline_comment_parsing)
{
    const fs::path confPath = GetDataDir() / "test_activemn_inline_comments.conf";
    const bool hadArg = mapArgs.count("-activemnconf") > 0;
    const std::string prevArg = hadArg ? mapArgs["-activemnconf"] : "";
    struct ConfCleanup {
        const fs::path& p;
        bool had;
        const std::string& prev;
        ~ConfCleanup()
        {
            if (had) {
                mapArgs["-activemnconf"] = prev;
            } else {
                mapArgs.erase("-activemnconf");
            }
            boost::system::error_code ec;
            fs::remove(p, ec);
        }
    } cleanup{confPath, hadArg, prevArg};

    fs::create_directories(confPath.parent_path());
    {
        std::ofstream ofs(confPath.string().c_str(), std::ios::out | std::ios::trunc);
        BOOST_REQUIRE(ofs.good());
        ofs << "   # indented full-line comment\n"
            << "mn1 dummyEcdsaWif1 # trailing comment without bls key\n"
            << "mn2 dummyEcdsaWif2 deadbeefblskey2 # trailing comment with bls key\n"
            << "mn3 dummyEcdsaWif3#no_space_inline_comment\n";
    }
#ifndef WIN32
    BOOST_REQUIRE_EQUAL(::chmod(confPath.string().c_str(), 0600), 0);
#endif
    mapArgs["-activemnconf"] = confPath.string();

    CActiveMasternodeConfig cfg;
    std::string strErr;
    BOOST_REQUIRE_MESSAGE(cfg.read(strErr), strErr);

    const auto& entries = cfg.getEntries();
    BOOST_REQUIRE_EQUAL(entries.size(), 3U);

    BOOST_CHECK_EQUAL(entries[0].strAlias, "mn1");
    BOOST_CHECK_EQUAL(entries[0].strMasterNodePrivKey, "dummyEcdsaWif1");
    BOOST_CHECK(entries[0].strMasterNodeBLSPrivKey.empty());

    BOOST_CHECK_EQUAL(entries[1].strAlias, "mn2");
    BOOST_CHECK_EQUAL(entries[1].strMasterNodePrivKey, "dummyEcdsaWif2");
    BOOST_CHECK_EQUAL(entries[1].strMasterNodeBLSPrivKey, "deadbeefblskey2");

    BOOST_CHECK_EQUAL(entries[2].strAlias, "mn3");
    BOOST_CHECK_EQUAL(entries[2].strMasterNodePrivKey, "dummyEcdsaWif3");
    BOOST_CHECK(entries[2].strMasterNodeBLSPrivKey.empty());
}
#endif

BOOST_AUTO_TEST_CASE(proupreg_respects_passed_coins_view_cache)
{
    dip3::CDeterministicMNManager mgr(1 << 20, /*fMemory=*/true, /*fWipe=*/true);

    CCoinsView coinsDummyWith, coinsDummyWithout;
    CCoinsViewCache viewWithCoin(&coinsDummyWith);
    CCoinsViewCache viewWithoutCoin(&coinsDummyWithout);

    CKey owner, minerKey;
    owner.MakeNewKey(true);
    minerKey.MakeNewKey(true);

    CBLSSecretKey opSk1, minerBlsSk;
    opSk1.MakeNewKey();
    minerBlsSk.MakeNewKey();
    const CBLSPubKey minerBlsPk(minerBlsSk);
    CBLSSignature minerBlsPoP;
    BOOST_REQUIRE(minerBlsPoP.SignPoP(minerBlsSk));

    const CAmount colAmt = CMasternode::GetMasternodeNodeCollateral(20);
    const COutPoint col(GetRandHash(), 0);
    const COutPoint fee1(GetRandHash(), 1);
    const COutPoint fee2(GetRandHash(), 1);
    const CScript ownerPayout = GetScriptForDestination(owner.GetPubKey().GetID());

    for (CCoinsViewCache* pv : {&viewWithCoin, &viewWithoutCoin}) {
        pv->AddCoin(col, Coin(CTxOut(colAmt, ownerPayout), 1, false, false), false);
        pv->AddCoin(fee1, Coin(CTxOut(1 * COIN, ownerPayout), 1, false, false), false);
        pv->AddCoin(fee2, Coin(CTxOut(1 * COIN, ownerPayout), 1, false, false), false);
    }

    CBlockIndex idxPrev0;
    idxPrev0.nHeight = 19;
    uint256 h0 = GetRandHash();
    idxPrev0.phashBlock = &h0;
    CValidationState st0;
    BOOST_REQUIRE(mgr.ProcessBlock(CBlock(), &idxPrev0, st0, viewWithCoin, false));

    const CTransaction txReg = BuildProRegTransaction(
        col, LookupNumeric("10.10.0.1", 27999), owner, opSk1, ownerPayout, fee1);
    CBlock block1;
    block1.vtx.push_back(txReg);
    CBlockIndex idx1;
    idx1.nHeight = 20;
    idx1.pprev = &idxPrev0;
    uint256 h1 = GetRandHash();
    idx1.phashBlock = &h1;
    CValidationState st1;
    BOOST_REQUIRE(mgr.ProcessBlock(block1, &idx1, st1, viewWithCoin, false));

    // Coin-Lock miner registration at height 500 with distinct minerKey + minerBlsPk
    const CPubKey minerPk = minerKey.GetPubKey();
    const int64_t lockHeight = 500 + 3000;
    CScript scriptCoinLock;
    scriptCoinLock << std::vector<unsigned char>(minerBlsPk.begin(), minerBlsPk.end())
                   << std::vector<unsigned char>(minerBlsPoP.begin(), minerBlsPoP.end())
                   << OP_2DROP
                   << std::vector<unsigned char>(minerPk.begin(), minerPk.end())
                   << OP_DROP
                   << CScriptNum(lockHeight) << OP_CHECKLOCKTIMEVERIFY << OP_DROP
                   << OP_DUP << OP_HASH160 << ToByteVector(minerPk.GetID()) << OP_EQUALVERIFY << OP_CHECKSIG;

    CMutableTransaction mtxLock;
    mtxLock.vin.push_back(CTxIn(GetRandHash(), 0));
    mtxLock.vout.emplace_back(MINER_REGISTRATION_LOCK_AMOUNT, scriptCoinLock);
    const CTransaction txLock(mtxLock);

    CBlock regBlock;
    regBlock.vtx.push_back(txLock);
    uint256 regBlockHash = regBlock.GetHash();

    CBlockIndex idxPrev;
    idxPrev.nHeight = 500;
    idxPrev.pprev = &idx1;
    idxPrev.phashBlock = &regBlockHash;
    CValidationState stPrev;
    BOOST_REQUIRE(mgr.ProcessBlock(CBlock(), &idxPrev, stPrev, viewWithCoin, false));
    AdamInternal::CacheConnectedBlockMinerRegs(regBlock, idxPrev.nHeight);

    const COutPoint coinLockOut(txLock.GetHash(), 0);
    viewWithCoin.AddCoin(coinLockOut, Coin(txLock.vout[0], idxPrev.nHeight, false, false), false);

    CMutableTransaction mtxUpReg;
    mtxUpReg.vin.push_back(CTxIn(fee2));
    dip3::CProUpRegTx upRegTx;
    upRegTx.nVersion = 2;
    upRegTx.proTxHash = txReg.GetHash();
    upRegTx.blsPubKeyOperator = minerBlsPk;
    BOOST_REQUIRE(upRegTx.blsPoP.SignPoP(minerBlsSk));
    upRegTx.keyIDVoting = owner.GetPubKey().GetID();
    upRegTx.scriptPayout = ownerPayout;
    upRegTx.inputsHash = dip3::CalcProTxInputsHash(CTransaction(mtxUpReg));
    BOOST_REQUIRE(owner.Sign(upRegTx.GetSignHash(), upRegTx.vchSig));
    mtxUpReg.vout.push_back(CTxOut(0, dip3::BuildProTxScript(dip3::PROTX_UPREG, upRegTx)));
    const CTransaction txUpReg(mtxUpReg);

    // Present in passed viewWithCoin -> duplicate BLS operator key rejected
    CValidationState stDup;
    BOOST_CHECK(!mgr.CheckSpecialTx(txUpReg, &idxPrev, stDup, viewWithCoin));
    BOOST_CHECK_EQUAL(stDup.GetRejectReason(), "bad-proupreg-dup-operator");

    // Absent in passed viewWithoutCoin -> rotation succeeds cleanly
    CValidationState stOk;
    BOOST_CHECK_MESSAGE(mgr.CheckSpecialTx(txUpReg, &idxPrev, stOk, viewWithoutCoin), stOk.GetRejectReason());

    BumpAdamStateGen();
}

BOOST_AUTO_TEST_SUITE_END()
