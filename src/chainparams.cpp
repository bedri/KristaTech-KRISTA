// Copyright (c) 2010 Satoshi Nakamoto
// Copyright (c) 2009-2015 The Bitcoin developers
// Copyright (c) 2014-2015 The Dash developers
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "chainparams.h"

#include "chainparamsseeds.h"
#include "consensus/merkle.h"
#include <assert.h>
#include "util.h"
#include "utilstrencodings.h"

#include <boost/assign/list_of.hpp>

#define DISABLED 0x7FFFFFFE;

static CBlock CreateGenesisBlock(const char* pszTimestamp, const CScript& genesisOutputScript, uint32_t nTime, uint32_t nNonce, uint32_t nBits, int32_t nVersion, const CAmount& genesisReward)
{
    CMutableTransaction txNew;
    txNew.nVersion = 1;
    txNew.vin.resize(1);
    txNew.vout.resize(1);
    txNew.vin[0].scriptSig = CScript() << 486604799 << CScriptNum(4) << std::vector<unsigned char>((const unsigned char*)pszTimestamp, (const unsigned char*)pszTimestamp + strlen(pszTimestamp));
    txNew.vout[0].nValue = genesisReward;
    txNew.vout[0].scriptPubKey = genesisOutputScript;

    CBlock genesis;
    genesis.vtx.push_back(txNew);
    genesis.hashPrevBlock.SetNull();
    genesis.nVersion = nVersion;
    genesis.nTime    = nTime;
    genesis.nBits    = nBits;
    genesis.nNonce   = nNonce;
    genesis.hashMerkleRoot = BlockMerkleRoot(genesis);
    return genesis;
}

/**
 * Build the genesis block. Note that the output of the genesis coinbase cannot
 * be spent as it did not originally exist in the database.
 *
 * CBlock(hash=00000ffd590b14, ver=1, hashPrevBlock=00000000000000, hashMerkleRoot=e0028e, nTime=1390095618, nBits=1e0ffff0, nNonce=28917698, vtx=1)
 *   CTransaction(hash=e0028e, ver=1, vin.size=1, vout.size=1, nLockTime=0)
 *     CTxIn(COutPoint(000000, -1), coinbase 04ffff001d01044c5957697265642030392f4a616e2f3230313420546865204772616e64204578706572696d656e7420476f6573204c6976653a204f76657273746f636b2e636f6d204973204e6f7720416363657074696e6720426974636f696e73)
 *     CTxOut(nValue=50.00000000, scriptPubKey=0xA9037BAC7050C479B121CF)
 *   vMerkleTree: e0028e
 */
static CBlock CreateGenesisBlock(uint32_t nTime, uint32_t nNonce, uint32_t nBits, int32_t nVersion, const CAmount& genesisReward)
{
    const char* pszTimestamp = "FT 29/Nov/2026 EU weighs rollover of pandemic-era debt to secure budget deal - Kristal is the purest form of Technology";
    const CScript genesisOutputScript = CScript() << ParseHex("041a7324dee807dbd60b9b799c5fed7f25e49acc5cdedaced7ac87078f95d5366d92fba674e86a3586d29e6aab68ac4c0a543126b7dd1e3bcd7715a0ac5130054d") << OP_CHECKSIG;
    return CreateGenesisBlock(pszTimestamp, genesisOutputScript, nTime, nNonce, nBits, nVersion, genesisReward);
}

// Legacy Testnet / Regtest Genesis helper (preserves historical testnet/regtest genesis hash)
static CBlock CreateTestGenesisBlock(uint32_t nTime, uint32_t nNonce, uint32_t nBits, int32_t nVersion, const CAmount& genesisReward)
{
    const char* pszTimestamp = "2026/06/04 Kristal is the purest form of Technology - Iran Hopes Hammer Oil, Stocks Brace for PCE - youtu.be/4FlXp09qxzk";
    const CScript genesisOutputScript = CScript() << ParseHex("041a7324dee807dbd60b9b799c5fed7f25e49acc5cdedaced7ac87078f95d5366d92fba674e86a3586d29e6aab68ac4c0a543126b7dd1e3bcd7715a0ac5130054d") << OP_CHECKSIG;
    return CreateGenesisBlock(pszTimestamp, genesisOutputScript, nTime, nNonce, nBits, nVersion, genesisReward);
}

/**
 * Main network
 */
/**
 * What makes a good checkpoint block?
 * + Is surrounded by blocks with reasonable timestamps
 *   (no blocks before with a timestamp after, none after with
 *    timestamp before)
 * + Contains no strange transactions
 */
static Checkpoints::MapCheckpoints mapCheckpoints =
    boost::assign::map_list_of
    (0, uint256("0x00000d7b4d97465272fa0873f3dd993ff58078430b1a2e944474c5c18565b86a"))
;

static const Checkpoints::CCheckpointData data = {
    &mapCheckpoints,
    1795950515, // * UNIX timestamp of genesis block (#0)
    0,          // * total number of transactions between genesis and last checkpoint
                //   (the tx=... number in the UpdateTip debug.log lines)
    2000        // * estimated number of transactions per day after checkpoint
};

static Checkpoints::MapCheckpoints mapCheckpointsTestnet =
    boost::assign::map_list_of
    (0, uint256S("0x0"));

static const Checkpoints::CCheckpointData dataTestnet = {
    &mapCheckpointsTestnet,
    1740710,
    0,
    250};

static Checkpoints::MapCheckpoints mapCheckpointsRegtest =
    boost::assign::map_list_of(0, uint256S("0x0"));

static const Checkpoints::CCheckpointData dataRegtest = {
    &mapCheckpointsRegtest,
    1454124731,
    0,
    100};

class CMainParams : public CChainParams
{
public:
    CMainParams()
    {
        networkID = CBaseChainParams::MAIN;
        strNetworkID = "main";

        genesis = CreateGenesisBlock(1795950515, 388983, 0x1e0ffff0, 1, 0 * COIN);
        consensus.hashGenesisBlock = genesis.GetHash();
        assert(consensus.hashGenesisBlock == uint256S("0x00000d7b4d97465272fa0873f3dd993ff58078430b1a2e944474c5c18565b86a"));
        assert(genesis.hashMerkleRoot == uint256S("0x353f48a54a3bc01a9a9136366a1c83c06daaef2ab5382bd4861417fac6e08d0e"));

        consensus.powLimit   = ~UINT256_ZERO >> 20;   
        consensus.posLimit   = ~UINT256_ZERO >> 20;
        consensus.nCoinbaseMaturity = 100;
        consensus.nFutureTimeDriftPoW = 7200;
        consensus.nFutureTimeDriftPoS = 180;
        consensus.nMaxMoneyOut = 210000000 * COIN;
        consensus.nPoolMaxTransactions = 3;
        consensus.nStakeMinAge = 60 * 60; // 1h
        consensus.nStakeMinDepth = 100;
        consensus.nStakeMinDepthV2 = 600;
        consensus.nTargetTimespan = 30 * 60;
        consensus.nTargetSpacing = 30;
        consensus.nTimeSlotLength = 15;

        // ADAM consensus parameters
        consensus.nAdamThresholdModelD = 8;
        assert(consensus.nAdamThresholdModelD <= Consensus::Params::ADAM_MODELD_MAX_CONSENSUS_THRESHOLD);
        assert(Consensus::Params::ADAM_MODELD_MASTERNODE_TRACK_QUOTA >= consensus.nAdamThresholdModelD);
        assert(Consensus::Params::ADAM_MODELD_MIN_RELAXED_THRESHOLD > Consensus::Params::ADAM_MODELD_COIN_LOCK_TRACK_QUOTA + Consensus::Params::ADAM_MODELD_OPEN_POW_TRACK_QUOTA);
        consensus.nAdamDifficultyShiftV2 = 6;
        consensus.nAdamBootstrapLimit = 2500;
        consensus.nAdamThresholdBootstrapLimit = 50000;
        consensus.nAdamQuorumEnforcementHeight = 200;
        consensus.nAdamDualTrackHeight = 200;

        // KTDIP3 parameters
        consensus.nPoseReviveCooldownBlocks = 120;
        consensus.nProUpRegCooldownBlocks = 100;

        // developer treasury key
        consensus.strTreasuryPubKey = "022fde6139ab4727f5a3d60a716ad63c57a417e169ceec2c98cba5498df5e8340f";

        // burn addresses
        consensus.mBurnAddresses = {
            { "KTburnCYcDjF1GsXa5k3tc3eZrVVbqefyWr", 0 },
            { "KTburnUHdmKMVx4z8BcnZYZCWYKxRgfZp95", 0 }
        };

        consensus.nTreasuryGovernanceStartHeight = 200;
        consensus.nTreasuryPayoutInterval = 240;
        consensus.nRewardFlushNumerator = 21;
        consensus.nRewardFlushDenominator = 85;
        consensus.nRewardFlushFloor = COIN / 100;
        consensus.nRewardInactivityFlushBlocks = 2880;
        consensus.nRewardMinInactivityFlush = 10000;
        consensus.nRewardDustPruneBlocks = 259200;
        consensus.nRewardMaxFlushesPerBlock = 16;
        consensus.nAdamCoordWeightV2Height = 1;
        consensus.nAdamOpenEntryHeight = 1;
        consensus.nLlmqWitnessIsolationHeight = 1;
        strDeveloperFundAddress = "KTeRC2Kj8hXcuzRohxPp2LtYFRJm2BceRoP";

        // Network upgrades
        consensus.vUpgrades[Consensus::BASE_NETWORK].nActivationHeight                   = Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_HARDENING_V1].nActivationHeight           = 1;
        consensus.vUpgrades[Consensus::UPGRADE_HARDENING_V2].nActivationHeight           = 1;
        consensus.vUpgrades[Consensus::UPGRADE_TESTDUMMY].nActivationHeight              = Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;
        consensus.vUpgrades[Consensus::UPGRADE_POS].nActivationHeight                    = 200;
        consensus.vUpgrades[Consensus::UPGRADE_BIP65].nActivationHeight                  = 200;
        consensus.vUpgrades[Consensus::UPGRADE_TIME_PROTOCOL_V2].nActivationHeight       = 200;
        consensus.vUpgrades[Consensus::UPGRADE_P2PKH_BLOCK_SIGNATURES].nActivationHeight = 200;
        consensus.vUpgrades[Consensus::UPGRADE_STAKE_MIN_DEPTH_V2].nActivationHeight     = 200;
        consensus.vUpgrades[Consensus::UPGRADE_ADAM].nActivationHeight                   = 200;
        consensus.vUpgrades[Consensus::UPGRADE_ADAM_V2].nActivationHeight                = 200;
        consensus.vUpgrades[Consensus::UPGRADE_POMBL].nActivationHeight                  = 200;
        consensus.vUpgrades[Consensus::UPGRADE_MODELD].nActivationHeight                 = 200;
        consensus.vUpgrades[Consensus::UPGRADE_DIP3].nActivationHeight                   = 1;
        consensus.vUpgrades[Consensus::UPGRADE_FAIRNESS].nActivationHeight               = 1;
        consensus.vUpgrades[Consensus::UPGRADE_HARDENING_V3].nActivationHeight           = 1;
        consensus.vUpgrades[Consensus::UPGRADE_HARDENING_V4].nActivationHeight           = 1;
        consensus.vUpgrades[Consensus::UPGRADE_SEGWIT].nActivationHeight                 = 1;
        consensus.vUpgrades[Consensus::UPGRADE_LLMQ_RECEIPT].nActivationHeight           = 201;
        consensus.vUpgrades[Consensus::UPGRADE_UTXO_HYGIENE].nActivationHeight           = 1;
        consensus.vUpgrades[Consensus::UPGRADE_ADAPTIVE_POW].nActivationHeight           = 1;
        consensus.vUpgrades[Consensus::UPGRADE_REWARD_LEDGER].nActivationHeight          = 1;

        /**
         * The message start string is designed to be unlikely to occur in normal data.
         * The characters are rarely used upper ASCII, not valid as UTF-8, and produce
         * a large 4-byte int at any alignment.
         */
        pchMessageStart[0] = 0x12; // 18
        pchMessageStart[1] = 0x51; // 81
        pchMessageStart[2] = 0x13; // 19
        pchMessageStart[3] = 0x17; // 23
        nDefaultPort = __PORT_MAINNET__;

        vSeeds.push_back(CDNSSeedData("seeder", "seeder.kristalteknoloji.com"));
	    vSeeds.push_back(CDNSSeedData("seed1", "seed1.kristalteknoloji.com"));
        vSeeds.push_back(CDNSSeedData("seed2", "seed2.kristalteknoloji.com"));
        vSeeds.push_back(CDNSSeedData("seed3", "seed3.kristalteknoloji.com"));
        vSeeds.push_back(CDNSSeedData("seed4", "seed4.kristalteknoloji.com"));

        base58Prefixes[PUBKEY_ADDRESS] = boost::assign::list_of(10)(100).convert_to_container<std::vector<unsigned char> >();
        base58Prefixes[SCRIPT_ADDRESS] = std::vector<unsigned char>(1, 16); // 7
        base58Prefixes[SECRET_KEY] = std::vector<unsigned char>(1, 43);  // J
        base58Prefixes[EXT_PUBLIC_KEY] = boost::assign::list_of(0x02)(0x2D)(0x25)(0x73).convert_to_container<std::vector<unsigned char> >();
        base58Prefixes[EXT_SECRET_KEY] = boost::assign::list_of(0x02)(0x21)(0x31)(0x2B).convert_to_container<std::vector<unsigned char> >();
        // BIP44 coin type is from https://github.com/satoshilabs/slips/blob/master/slip-0044.md
        base58Prefixes[EXT_COIN_TYPE] = boost::assign::list_of(0x80)(0x00)(0x1d)(0xfc).convert_to_container<std::vector<unsigned char> >();

        vFixedSeeds = std::vector<SeedSpec6>(pnSeed6_main, pnSeed6_main + ARRAYLEN(pnSeed6_main));
        //convertSeed6(vFixedSeeds, pnSeed6_main, ARRAYLEN(pnSeed6_main)); // added
    }

    const Checkpoints::CCheckpointData& Checkpoints() const
    {
        return data;
    }

};
static CMainParams mainParams;

/**
 * Testnet (v1)
 */
class CTestNetParams : public CMainParams
{
public:
    CTestNetParams()
    {
        networkID = CBaseChainParams::TESTNET;
        strNetworkID = "test";

        genesis = CreateTestGenesisBlock(1780589293, 1703305, 0x1e0ffff0, 1, 250 * COIN);
        consensus.hashGenesisBlock = genesis.GetHash();
        assert(consensus.hashGenesisBlock == uint256S("0x00000e861e53873b7022fd0b9acabb804bd9eb14b8efe9ab20fe94ff3d24ca90"));
        assert(genesis.hashMerkleRoot == uint256S("0x1f5ca3714711aa29fad7bcec1ec1419bcf55bbed53b306d5ed08e9efab8c8d23"));

        consensus.powLimit   = ~UINT256_ZERO >> 20;   // kristatech starting difficulty is 1 / 2^20
        consensus.posLimit   = ~UINT256_ZERO >> 20;
        consensus.nCoinbaseMaturity = 15;
        consensus.nFutureTimeDriftPoW = 7200;
        consensus.nFutureTimeDriftPoS = 180;
        consensus.nMaxMoneyOut = 43199500 * COIN;
        consensus.nPoolMaxTransactions = 2;
        consensus.nStakeMinAge = 0;
        consensus.nStakeMinDepth = 30;
        consensus.nStakeMinDepthV2 = 30;
        consensus.nTargetTimespan = 30 * 60;
        consensus.nTargetSpacing = 30;
        consensus.nTimeSlotLength = 15;

        // ADAM consensus parameters
        consensus.nAdamThresholdModelD = 3;
        assert(consensus.nAdamThresholdModelD <= Consensus::Params::ADAM_MODELD_MAX_CONSENSUS_THRESHOLD);
        assert(Consensus::Params::ADAM_MODELD_MASTERNODE_TRACK_QUOTA >= consensus.nAdamThresholdModelD);
        assert(Consensus::Params::ADAM_MODELD_MIN_RELAXED_THRESHOLD > Consensus::Params::ADAM_MODELD_COIN_LOCK_TRACK_QUOTA + Consensus::Params::ADAM_MODELD_OPEN_POW_TRACK_QUOTA);
        consensus.nAdamDifficultyShiftV2 = 6;
        consensus.nAdamBootstrapLimit = 100000;
        consensus.nAdamThresholdBootstrapLimit = 100000;
        consensus.nAdamQuorumEnforcementHeight = 0;
        consensus.nAdamDualTrackHeight = 200;

        // KTDIP3 parameters
        consensus.nPoseReviveCooldownBlocks = 12;
        consensus.nProUpRegCooldownBlocks = 100;

        // burn addresses
        consensus.mBurnAddresses = {
            { "ktBurn42LtQP2pJ2fS5X2kpRx4Sd86kNgx4", 0 },
            { "ktBurnKmNRzVXVVVDXxFhhKytkH5x2yqsCG", 0 }
        };

        // developer treasury key
        consensus.strTreasuryPubKey = "03b4394f924c8bdbea7379fbcde9bf1b5a32d0f04631312b18c4ba3889a89b6a0d";

        consensus.nTreasuryGovernanceStartHeight = 200;
        consensus.nTreasuryPayoutInterval = 20;
        consensus.nRewardFlushNumerator = 1;
        consensus.nRewardFlushDenominator = 10;
        consensus.nRewardFlushFloor = COIN / 100;
        consensus.nRewardInactivityFlushBlocks = 60;
        consensus.nRewardMinInactivityFlush = 10000;
        consensus.nRewardDustPruneBlocks = 1000;
        consensus.nRewardMaxFlushesPerBlock = 16;
        consensus.nAdamCoordWeightV2Height = 1;
        consensus.nAdamOpenEntryHeight = 1;
        consensus.nLlmqWitnessIsolationHeight = 1;
        strDeveloperFundAddress = "ktEooARF3HdV8w59LUc5jaHrS7GBL7974Uy";

        // Network upgrades
        consensus.vUpgrades[Consensus::BASE_NETWORK].nActivationHeight                      = Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_HARDENING_V1].nActivationHeight              = 1;
        consensus.vUpgrades[Consensus::UPGRADE_HARDENING_V2].nActivationHeight              = 1;
        consensus.vUpgrades[Consensus::UPGRADE_TESTDUMMY].nActivationHeight                 = Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;
        consensus.vUpgrades[Consensus::UPGRADE_POS].nActivationHeight                       = 200;
        consensus.vUpgrades[Consensus::UPGRADE_BIP65].nActivationHeight                     = 200;
        consensus.vUpgrades[Consensus::UPGRADE_TIME_PROTOCOL_V2].nActivationHeight          = 200;
        consensus.vUpgrades[Consensus::UPGRADE_P2PKH_BLOCK_SIGNATURES].nActivationHeight    = 200;
        consensus.vUpgrades[Consensus::UPGRADE_STAKE_MIN_DEPTH_V2].nActivationHeight        = 200;
        consensus.vUpgrades[Consensus::UPGRADE_ADAM].nActivationHeight                      = 200;
        consensus.vUpgrades[Consensus::UPGRADE_ADAM_V2].nActivationHeight                   = 200;
        consensus.vUpgrades[Consensus::UPGRADE_POMBL].nActivationHeight                     = 200;
        consensus.vUpgrades[Consensus::UPGRADE_MODELD].nActivationHeight                    = 200;
        consensus.vUpgrades[Consensus::UPGRADE_DIP3].nActivationHeight                      = 1;
        consensus.vUpgrades[Consensus::UPGRADE_FAIRNESS].nActivationHeight                  = 1;
        consensus.vUpgrades[Consensus::UPGRADE_HARDENING_V3].nActivationHeight              = 1;
        consensus.vUpgrades[Consensus::UPGRADE_HARDENING_V4].nActivationHeight              = 1;
        consensus.vUpgrades[Consensus::UPGRADE_SEGWIT].nActivationHeight                    = 1;
        consensus.vUpgrades[Consensus::UPGRADE_LLMQ_RECEIPT].nActivationHeight              = 201;
        consensus.vUpgrades[Consensus::UPGRADE_UTXO_HYGIENE].nActivationHeight              = 1;
        consensus.vUpgrades[Consensus::UPGRADE_ADAPTIVE_POW].nActivationHeight              = 1;
        consensus.vUpgrades[Consensus::UPGRADE_REWARD_LEDGER].nActivationHeight             = 1;

        /**
         * The message start string is designed to be unlikely to occur in normal data.
         * The characters are rarely used upper ASCII, not valid as UTF-8, and produce
         * a large 4-byte int at any alignment.
         */

        pchMessageStart[0] = 0x45;
        pchMessageStart[1] = 0x76;
        pchMessageStart[2] = 0x65;
        pchMessageStart[3] = 0xba;
        nDefaultPort = __PORT_TESTNET__;

        vFixedSeeds.clear();
        vSeeds.clear();
        // DNS seeds cleared to prevent connection to external networks
        vSeeds.push_back(CDNSSeedData("seeder", "seeder.kristalteknoloji.com"));
	    vSeeds.push_back(CDNSSeedData("seed1", "seed1.kristalteknoloji.com"));
        vSeeds.push_back(CDNSSeedData("seed2", "seed2.kristalteknoloji.com"));
        vSeeds.push_back(CDNSSeedData("seed3", "seed3.kristalteknoloji.com"));
        vSeeds.push_back(CDNSSeedData("seed4", "seed4.kristalteknoloji.com"));

        base58Prefixes[PUBKEY_ADDRESS] = boost::assign::list_of(24)(181).convert_to_container<std::vector<unsigned char> >();
        base58Prefixes[SCRIPT_ADDRESS] = std::vector<unsigned char>(1, 19);  // Testnet kristatech script addresses start with '8' or '9'
        base58Prefixes[SECRET_KEY] = std::vector<unsigned char>(1, 239);     // Testnet private keys start with '9' or 'c' (Bitcoin defaults)
        // Testnet kristatech BIP32 pubkeys start with 'DRKV'
        base58Prefixes[EXT_PUBLIC_KEY] = boost::assign::list_of(0x3a)(0x80)(0x61)(0xa0).convert_to_container<std::vector<unsigned char> >();
        // Testnet kristatech BIP32 prvkeys start with 'DRKP'
        base58Prefixes[EXT_SECRET_KEY] = boost::assign::list_of(0x3a)(0x80)(0x58)(0x37).convert_to_container<std::vector<unsigned char> >();
        // Testnet kristatech BIP44 coin type is '1' (All coin's testnet default)
        base58Prefixes[EXT_COIN_TYPE] = boost::assign::list_of(0x80)(0x00)(0x00)(0x01).convert_to_container<std::vector<unsigned char> >();

        vFixedSeeds = std::vector<SeedSpec6>(pnSeed6_test, pnSeed6_test + ARRAYLEN(pnSeed6_test));
    }

    const Checkpoints::CCheckpointData& Checkpoints() const
    {
        return dataTestnet;
    }
};
static CTestNetParams testNetParams;

/**
 * Regression test
 */
class CRegTestParams : public CTestNetParams
{
public:
    CRegTestParams()
    {
        networkID = CBaseChainParams::REGTEST;
        strNetworkID = "regtest";

        genesis = CreateTestGenesisBlock(1780589293, 1703305, 0x1e0ffff0, 1, 250 * COIN);
        consensus.hashGenesisBlock = genesis.GetHash();
        assert(consensus.hashGenesisBlock == uint256S("0x00000e861e53873b7022fd0b9acabb804bd9eb14b8efe9ab20fe94ff3d24ca90"));
        assert(genesis.hashMerkleRoot == uint256S("0x1f5ca3714711aa29fad7bcec1ec1419bcf55bbed53b306d5ed08e9efab8c8d23"));

        consensus.powLimit   = ~UINT256_ZERO >> 20;   // kristatech starting difficulty is 1 / 2^12
        consensus.posLimit   = ~UINT256_ZERO >> 20;
        consensus.nCoinbaseMaturity = 10;
        consensus.nFutureTimeDriftPoW = 7200;
        consensus.nFutureTimeDriftPoS = 180;
        consensus.nMaxMoneyOut = 43199500 * COIN;
        consensus.nPoolMaxTransactions = 2;
        consensus.nStakeMinAge = 0;
        consensus.nStakeMinDepth = 2;
        consensus.nStakeMinDepthV2 = 2;
        consensus.nTargetTimespan = 30 * 60;
        consensus.nTargetSpacing = 10;
        consensus.nTimeSlotLength = 15;

        // ADAM consensus parameters
        consensus.nAdamThresholdModelD = 8;
        assert(consensus.nAdamThresholdModelD <= Consensus::Params::ADAM_MODELD_MAX_CONSENSUS_THRESHOLD);
        assert(Consensus::Params::ADAM_MODELD_MASTERNODE_TRACK_QUOTA >= consensus.nAdamThresholdModelD);
        assert(Consensus::Params::ADAM_MODELD_MIN_RELAXED_THRESHOLD > Consensus::Params::ADAM_MODELD_COIN_LOCK_TRACK_QUOTA + Consensus::Params::ADAM_MODELD_OPEN_POW_TRACK_QUOTA);
        consensus.nAdamDifficultyShiftV2 = 6;
        consensus.nAdamBootstrapLimit = 1000;
        consensus.nAdamThresholdBootstrapLimit = 1000;
        consensus.nAdamQuorumEnforcementHeight = 0;
        consensus.nAdamDualTrackHeight = 1;

        // KTDIP3 parameters
        consensus.nPoseReviveCooldownBlocks = 12;
        consensus.nProUpRegCooldownBlocks = 100;

        // burn addresses
        consensus.mBurnAddresses = {
            { "ktBurn42LtQP2pJ2fS5X2kpRx4Sd86kNgx4", 0 },
            { "ktBurnKmNRzVXVVVDXxFhhKytkH5x2yqsCG", 0 }
        };

        /* Developer Treasury Key for RegTest:
        WIF private key: 932HEevBSujW2ud7RfB1YF91AFygbBRQj3de3LyaCRqNzKKgWXi
        private key hex: bd4960dcbd9e7f2223f24e7164ecb6f1fe96fc3a416f5d3a830ba5720c84b8ca
        Address: yCvUVd72w7xpimf981m114FSFbmAmne7j9
        */
        consensus.strTreasuryPubKey = "043969b1b0e6f327de37f297a015d37e2235eaaeeb3933deecd8162c075cee0207b13537618bde640879606001a8136091c62ec272dd0133424a178704e6e75bb7";

        consensus.nTreasuryGovernanceStartHeight = 100;
        consensus.nTreasuryPayoutInterval = 10;
        consensus.nRewardFlushNumerator = 1;
        consensus.nRewardFlushDenominator = 10;
        consensus.nRewardFlushFloor = COIN / 100;
        consensus.nRewardInactivityFlushBlocks = 20;
        consensus.nRewardMinInactivityFlush = 10000;
        consensus.nRewardDustPruneBlocks = 200;
        consensus.nRewardMaxFlushesPerBlock = 16;
        consensus.nAdamCoordWeightV2Height = 1;
        consensus.nAdamOpenEntryHeight = 1;
        consensus.nLlmqWitnessIsolationHeight = 1;
        strDeveloperFundAddress = "kt5KNitasi4bEHbQQCrpy6445nJD7uSVNux";

        // Network upgrades
        consensus.vUpgrades[Consensus::BASE_NETWORK].nActivationHeight =
                Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_HARDENING_V1].nActivationHeight = 1;
        consensus.vUpgrades[Consensus::UPGRADE_HARDENING_V2].nActivationHeight = 1;
        consensus.vUpgrades[Consensus::UPGRADE_TESTDUMMY].nActivationHeight =
                Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;
        consensus.vUpgrades[Consensus::UPGRADE_POS].nActivationHeight           = 251;
        consensus.vUpgrades[Consensus::UPGRADE_BIP65].nActivationHeight         =
                Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_TIME_PROTOCOL_V2].nActivationHeight          =
                Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_P2PKH_BLOCK_SIGNATURES].nActivationHeight       = 200;
        consensus.vUpgrades[Consensus::UPGRADE_STAKE_MIN_DEPTH_V2].nActivationHeight        =
                Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;
        consensus.vUpgrades[Consensus::UPGRADE_ADAM].nActivationHeight                      = 200;
        consensus.vUpgrades[Consensus::UPGRADE_ADAM_V2].nActivationHeight                   = 200;
        consensus.vUpgrades[Consensus::UPGRADE_POMBL].nActivationHeight                     = 200;
        consensus.vUpgrades[Consensus::UPGRADE_MODELD].nActivationHeight                    = 200;
        consensus.vUpgrades[Consensus::UPGRADE_DIP3].nActivationHeight                      = 1;
        consensus.vUpgrades[Consensus::UPGRADE_FAIRNESS].nActivationHeight                  = 1;
        consensus.vUpgrades[Consensus::UPGRADE_HARDENING_V3].nActivationHeight              = 1;
        consensus.vUpgrades[Consensus::UPGRADE_HARDENING_V4].nActivationHeight              = 1;
        consensus.vUpgrades[Consensus::UPGRADE_SEGWIT].nActivationHeight                    = 1;
        consensus.vUpgrades[Consensus::UPGRADE_LLMQ_RECEIPT].nActivationHeight              = 201;
        consensus.vUpgrades[Consensus::UPGRADE_UTXO_HYGIENE].nActivationHeight              = 777;
        consensus.vUpgrades[Consensus::UPGRADE_ADAPTIVE_POW].nActivationHeight              = 800;
        consensus.vUpgrades[Consensus::UPGRADE_REWARD_LEDGER].nActivationHeight             = 850;

        /**
         * The message start string is designed to be unlikely to occur in normal data.
         * The characters are rarely used upper ASCII, not valid as UTF-8, and produce
         * a large 4-byte int at any alignment.
         */

        pchMessageStart[0] = 0xa1;
        pchMessageStart[1] = 0xcf;
        pchMessageStart[2] = 0x7e;
        pchMessageStart[3] = 0xac;
        nDefaultPort = __PORT_REGTEST__;

        vFixedSeeds.clear(); //! Testnet mode doesn't have any fixed seeds.
        vSeeds.clear();      //! Testnet mode doesn't have any DNS seeds.
    }

    const Checkpoints::CCheckpointData& Checkpoints() const
    {
        return dataRegtest;
    }

    void UpdateNetworkUpgradeParameters(Consensus::UpgradeIndex idx, int nActivationHeight)
    {
        assert(idx > Consensus::BASE_NETWORK && idx < Consensus::MAX_NETWORK_UPGRADES);
        consensus.vUpgrades[idx].nActivationHeight = nActivationHeight;
    }
};
static CRegTestParams regTestParams;

static CChainParams* pCurrentParams = 0;

const CChainParams& Params()
{
    assert(pCurrentParams);
    return *pCurrentParams;
}

CChainParams& Params(CBaseChainParams::Network network)
{
    switch (network) {
    case CBaseChainParams::MAIN:
        return mainParams;
    case CBaseChainParams::TESTNET:
        return testNetParams;
    case CBaseChainParams::REGTEST:
        return regTestParams;
    default:
        assert(false && "Unimplemented network");
        return mainParams;
    }
}

void SelectParams(CBaseChainParams::Network network)
{
    SelectBaseParams(network);
    pCurrentParams = &Params(network);
}

bool SelectParamsFromCommandLine()
{
    CBaseChainParams::Network network = NetworkIdFromCommandLine();
    if (network == CBaseChainParams::MAX_NETWORK_TYPES)
        return false;

    SelectParams(network);
    return true;
}

void UpdateNetworkUpgradeParameters(Consensus::UpgradeIndex idx, int nActivationHeight)
{
    regTestParams.UpdateNetworkUpgradeParameters(idx, nActivationHeight);
}
