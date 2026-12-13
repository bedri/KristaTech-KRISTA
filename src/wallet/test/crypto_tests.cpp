// Copyright (c) 2014 The Bitcoin Core developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "base58.h"
#include "bip38.h"
#include "chainparams.h"
#include "crypter.h"
#include "crypto/aes.h"
#include "key.h"
#include "key_io.h"
#include "random.h"
#include "script/standard.h"
#include "test/test_kristatech.h"
#include "utilstrencodings.h"

#include <vector>

#include <boost/test/unit_test.hpp>

BOOST_FIXTURE_TEST_SUITE(wallet_crypto, BasicTestingSetup)

class TestCrypter
{
public:
static void TestPassphraseSingle(const std::vector<unsigned char>& vchSalt, const SecureString& passphrase, uint32_t rounds,
                 const std::vector<unsigned char>& correctKey = std::vector<unsigned char>(),
                 const std::vector<unsigned char>& correctIV = std::vector<unsigned char>())
{
    CCrypter crypt;
    BOOST_CHECK(crypt.SetKeyFromPassphrase(passphrase, vchSalt, rounds, 0));

    if (!correctKey.empty())
        BOOST_CHECK_MESSAGE(memcmp(crypt.vchKey.data(), correctKey.data(), WALLET_CRYPTO_KEY_SIZE) == 0,
            HexStr(crypt.vchKey) + std::string(" != ") + HexStr(correctKey.begin(), correctKey.end()));
    if (!correctIV.empty())
        BOOST_CHECK_MESSAGE(memcmp(crypt.vchIV.data(), correctIV.data(), WALLET_CRYPTO_IV_SIZE) == 0,
            HexStr(crypt.vchIV) + std::string(" != ") + HexStr(correctIV.begin(), correctIV.end()));

    // Verify deterministic derivation across calls
    CCrypter crypt2;
    BOOST_CHECK(crypt2.SetKeyFromPassphrase(passphrase, vchSalt, rounds, 0));
    BOOST_CHECK(crypt.vchKey == crypt2.vchKey);
    BOOST_CHECK(crypt.vchIV == crypt2.vchIV);
}

static void TestPassphrase(const std::vector<unsigned char>& vchSalt, const SecureString& passphrase, uint32_t rounds,
                 const std::vector<unsigned char>& correctKey = std::vector<unsigned char>(),
                 const std::vector<unsigned char>& correctIV = std::vector<unsigned char>())
{
    TestPassphraseSingle(vchSalt, passphrase, rounds, correctKey, correctIV);
    for (SecureString::const_iterator i(passphrase.begin()); i != passphrase.end(); ++i)
        TestPassphraseSingle(vchSalt, SecureString(i, passphrase.end()), rounds);
}

static void TestDecrypt(const CCrypter& crypt, const std::vector<unsigned char>& vchCiphertext,
                        const std::vector<unsigned char>& vchPlaintext = std::vector<unsigned char>())
{
    CKeyingMaterial vchDecrypted;
    bool result = crypt.Decrypt(vchCiphertext, vchDecrypted);
    if (!vchPlaintext.empty()) {
        BOOST_CHECK(result);
        BOOST_CHECK(CKeyingMaterial(vchPlaintext.begin(), vchPlaintext.end()) == vchDecrypted);
    } else {
        // Arbitrary inputs must never crash and decrypted output cannot exceed ciphertext length
        BOOST_CHECK(!result || vchDecrypted.size() <= vchCiphertext.size());
    }
}

static void TestEncryptSingle(const CCrypter& crypt, const CKeyingMaterial& vchPlaintext,
                       const std::vector<unsigned char>& vchCiphertextCorrect = std::vector<unsigned char>())
{
    std::vector<unsigned char> vchCiphertext1;
    std::vector<unsigned char> vchCiphertext2;
    BOOST_CHECK(crypt.Encrypt(vchPlaintext, vchCiphertext1));
    BOOST_CHECK(crypt.Encrypt(vchPlaintext, vchCiphertext2));
    BOOST_CHECK(vchCiphertext1 == vchCiphertext2);
    BOOST_CHECK_EQUAL(vchCiphertext1.size() % AES_BLOCKSIZE, 0U);
    BOOST_CHECK_EQUAL(vchCiphertext1.size(), ((vchPlaintext.size() / AES_BLOCKSIZE) + 1) * AES_BLOCKSIZE);

    if (!vchCiphertextCorrect.empty())
        BOOST_CHECK(vchCiphertext1 == vchCiphertextCorrect);

    const std::vector<unsigned char> vchPlaintext2(vchPlaintext.begin(), vchPlaintext.end());
    TestDecrypt(crypt, vchCiphertext1, vchPlaintext2);

    // Truncated or padded ciphertext must fail Decrypt cleanly
    if (vchCiphertext1.size() > 1) {
        std::vector<unsigned char> vchTruncated(vchCiphertext1.begin(), vchCiphertext1.end() - 1);
        CKeyingMaterial vchUnused;
        BOOST_CHECK(!crypt.Decrypt(vchTruncated, vchUnused));
    }
}

static void TestEncrypt(const CCrypter& crypt, const std::vector<unsigned char>& vchPlaintextIn,
                       const std::vector<unsigned char>& vchCiphertextCorrect = std::vector<unsigned char>())
{
    TestEncryptSingle(crypt, CKeyingMaterial(vchPlaintextIn.begin(), vchPlaintextIn.end()), vchCiphertextCorrect);
    for (std::vector<unsigned char>::const_iterator i(vchPlaintextIn.begin()); i != vchPlaintextIn.end(); ++i)
        TestEncryptSingle(crypt, CKeyingMaterial(i, vchPlaintextIn.end()));
}

};

BOOST_AUTO_TEST_CASE(passphrase) {
    // These are expensive.

    TestCrypter::TestPassphrase(ParseHex("0000deadbeef0000"), "test", 25000, \
                                ParseHex("fc7aba077ad5f4c3a0988d8daa4810d0d4a0e3bcb53af662998898f33df0556a"), \
                                ParseHex("cf2f2691526dd1aa220896fb8bf7c369"));

    std::string hash(GetRandHash().ToString());
    std::vector<unsigned char> vchSalt(8);
    GetRandBytes(&vchSalt[0], vchSalt.size());
    uint32_t rounds = GetRandInt(30000);
    if (rounds == 0)
        rounds = 1;
    if (rounds > 30000)
        rounds = 30000;
    TestCrypter::TestPassphrase(vchSalt, SecureString(hash.begin(), hash.end()), rounds);
}

BOOST_AUTO_TEST_CASE(encrypt) {
    std::vector<unsigned char> vchSalt = ParseHex("0000deadbeef0000");
    BOOST_CHECK(vchSalt.size() == WALLET_CRYPTO_SALT_SIZE);
    CCrypter crypt;
    crypt.SetKeyFromPassphrase("passphrase", vchSalt, 25000, 0);
    TestCrypter::TestEncrypt(crypt, ParseHex("22bcade09ac03ff6386914359cfe885cfeb5f77ff0d670f102f619687453b29d"));

    for (int i = 0; i != 100; i++)
    {
        uint256 hash(GetRandHash());
        TestCrypter::TestEncrypt(crypt, std::vector<unsigned char>(hash.begin(), hash.end()));
    }

}

BOOST_AUTO_TEST_CASE(decrypt) {
    std::vector<unsigned char> vchSalt = ParseHex("0000deadbeef0000");
    BOOST_CHECK(vchSalt.size() == WALLET_CRYPTO_SALT_SIZE);
    CCrypter crypt;
    crypt.SetKeyFromPassphrase("passphrase", vchSalt, 25000, 0);

    // Some corner cases the came up while testing
    TestCrypter::TestDecrypt(crypt,ParseHex("795643ce39d736088367822cdc50535ec6f103715e3e48f4f3b1a60a08ef59ca"));
    TestCrypter::TestDecrypt(crypt,ParseHex("de096f4a8f9bd97db012aa9d90d74de8cdea779c3ee8bc7633d8b5d6da703486"));
    TestCrypter::TestDecrypt(crypt,ParseHex("32d0a8974e3afd9c6c3ebf4d66aa4e6419f8c173de25947f98cf8b7ace49449c"));
    TestCrypter::TestDecrypt(crypt,ParseHex("e7c055cca2faa78cb9ac22c9357a90b4778ded9b2cc220a14cea49f931e596ea"));
    TestCrypter::TestDecrypt(crypt,ParseHex("b88efddd668a6801d19516d6830da4ae9811988ccbaf40df8fbb72f3f4d335fd"));
    TestCrypter::TestDecrypt(crypt,ParseHex("8cae76aa6a43694e961ebcb28c8ca8f8540b84153d72865e8561ddd93fa7bfa9"));

    for (int i = 0; i != 100; i++)
    {
        uint256 hash(GetRandHash());
        TestCrypter::TestDecrypt(crypt, std::vector<unsigned char>(hash.begin(), hash.end()));
    }
}

BOOST_AUTO_TEST_CASE(bip38_roundtrip) {
    SelectParams(CBaseChainParams::MAIN);
    for (bool fCompressed : {true, false}) {
        CKey key;
        key.MakeNewKey(fCompressed);
        const std::string addr = EncodeDestination(key.GetPubKey().GetID());
        const uint256 origPriv = key.GetPrivKey_256();

        const std::string encrypted = BIP38_Encrypt(addr, "krista-openssl3-passphrase", origPriv, fCompressed);
        BOOST_CHECK(!encrypted.empty());

        uint256 decPriv;
        bool decCompressed = !fCompressed;
        BOOST_CHECK(BIP38_Decrypt("krista-openssl3-passphrase", encrypted, decPriv, decCompressed));
        BOOST_CHECK_EQUAL(decCompressed, fCompressed);
        BOOST_CHECK(decPriv == origPriv);

        uint256 wrongPriv;
        wrongPriv.SetHex("aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaa");
        bool wrongCompressed = false;
        BOOST_CHECK(!BIP38_Decrypt("wrong-passphrase", encrypted, wrongPriv, wrongCompressed));
        BOOST_CHECK(wrongPriv.IsNull());

        std::string badChecksum = encrypted;
        badChecksum.back() = (badChecksum.back() == '1') ? '2' : '1';
        BOOST_CHECK(!BIP38_Decrypt("krista-openssl3-passphrase", badChecksum, wrongPriv, wrongCompressed));
        BOOST_CHECK(wrongPriv.IsNull());

        BOOST_CHECK(!BIP38_Decrypt("krista-openssl3-passphrase", encrypted.substr(0, encrypted.size() - 2), wrongPriv, wrongCompressed));
        BOOST_CHECK(!BIP38_Decrypt("krista-openssl3-passphrase", encrypted + "1", wrongPriv, wrongCompressed));
    }

    // Bech32 (P2WPKH) and P2SH-P2WPKH addresses encrypted with BIP38 must decrypt with valid passphrase
    CKey segwitKey;
    segwitKey.MakeNewKey(true);
    const WitnessV0KeyHash wk(segwitKey.GetPubKey().GetID());
    for (const std::string& segwitAddr : {
             EncodeDestination(wk),
             EncodeDestination(CScriptID(GetScriptForDestination(wk)))}) {
        const std::string enc = BIP38_Encrypt(segwitAddr, "segwit-bip38-pass", segwitKey.GetPrivKey_256(), true);
        uint256 decPriv;
        bool decComp = false;
        BOOST_CHECK(BIP38_Decrypt("segwit-bip38-pass", enc, decPriv, decComp));
        BOOST_CHECK(decComp);
        BOOST_CHECK(decPriv == segwitKey.GetPrivKey_256());

        uint256 badPriv;
        BOOST_CHECK(!BIP38_Decrypt("wrong-segwit-pass", enc, badPriv, decComp));
        BOOST_CHECK(badPriv.IsNull());
    }
}

namespace {
class TestCryptoKeyStore : public CCryptoKeyStore {
public:
    bool InitMasterKey(const CKeyingMaterial& mk) {
        LOCK(cs_KeyStore);
        if (!SetCrypted()) return false;
        vMasterKey = mk;
        return true;
    }
    bool CorruptCryptedKeyBlock(const CKeyID& id) {
        LOCK(cs_KeyStore);
        auto it = mapCryptedKeys.find(id);
        if (it == mapCryptedKeys.end() || it->second.second.empty()) return false;
        it->second.second[0] ^= 0x01;
        return true;
    }
};
} // namespace

BOOST_AUTO_TEST_CASE(authenticated_secret_mac_and_legacy_compat)
{
    CKeyingMaterial masterKey(WALLET_CRYPTO_KEY_SIZE);
    GetRandBytes(masterKey.data(), masterKey.size());
    CKeyingMaterial plain(32);
    GetRandBytes(plain.data(), plain.size());
    const uint256 iv = GetRandHash();

    std::vector<unsigned char> authCipher;
    BOOST_REQUIRE(EncryptAuthenticatedSecret(masterKey, plain, iv, "cblskey", authCipher));
    BOOST_REQUIRE_EQUAL(authCipher.size(), size_t(4 + 48 + 32));
    BOOST_CHECK(std::memcmp(authCipher.data(), "KTA1", 4) == 0);

    CKeyingMaterial recovered;
    bool wasLegacy = true;
    BOOST_REQUIRE(DecryptAuthenticatedSecret(masterKey, authCipher, iv, "cblskey", recovered, &wasLegacy));
    BOOST_CHECK(!wasLegacy);
    BOOST_CHECK(recovered == plain);

    // Wrong domain or IV must fail MAC
    BOOST_CHECK(!DecryptAuthenticatedSecret(masterKey, authCipher, iv, "cdesckey", recovered, &wasLegacy));
    BOOST_CHECK(!DecryptAuthenticatedSecret(masterKey, authCipher, GetRandHash(), "cblskey", recovered, &wasLegacy));

    // Bit flips in magic, first block, middle/padding block, and MAC tag must all fail
    for (const size_t idx : {size_t(0), size_t(4), size_t(40), authCipher.size() - 1}) {
        std::vector<unsigned char> tampered = authCipher;
        tampered[idx] ^= 0x01;
        BOOST_CHECK(!DecryptAuthenticatedSecret(masterKey, tampered, iv, "cblskey", recovered, &wasLegacy));
    }

    // Legacy raw AES-256-CBC ciphertexts remain readable and report fWasLegacy = true
    std::vector<unsigned char> legacyCipher;
    BOOST_REQUIRE(EncryptSecret(masterKey, plain, iv, legacyCipher));
    BOOST_REQUIRE_EQUAL(legacyCipher.size() % AES_BLOCKSIZE, 0U);
    BOOST_REQUIRE(DecryptAuthenticatedSecret(masterKey, legacyCipher, iv, "cblskey", recovered, &wasLegacy));
    BOOST_CHECK(wasLegacy);
    BOOST_CHECK(recovered == plain);

    // CCryptoKeyStore::GetKey must reject corrupted first-block ckey ciphertext (pubkey mismatch)
    TestCryptoKeyStore store;
    BOOST_REQUIRE(store.InitMasterKey(masterKey));
    CKey k;
    k.MakeNewKey(true);
    const CKeyID id = k.GetPubKey().GetID();
    BOOST_REQUIRE(store.AddKeyPubKey(k, k.GetPubKey()));
    CKey fetched;
    BOOST_CHECK(store.GetKey(id, fetched));
    BOOST_REQUIRE(store.CorruptCryptedKeyBlock(id));
    BOOST_CHECK(!store.GetKey(id, fetched));
}

BOOST_AUTO_TEST_CASE(crypter_bounds_and_empty_decrypt_guard)
{
    CCrypter crypter;
    const std::vector<unsigned char> salt(WALLET_CRYPTO_SALT_SIZE, 0x11);
    // Rounds above INT_MAX / MAX_DERIVE_ITERATIONS must be rejected cleanly
    BOOST_CHECK(!crypter.SetKeyFromPassphrase("pass", salt, 0x80000001u, 0));
    BOOST_CHECK(crypter.SetKeyFromPassphrase("pass", salt, 1, 0));

    // Empty ciphertext must fail Decrypt cleanly without out-of-bounds access
    CKeyingMaterial plainOut;
    BOOST_CHECK(!crypter.Decrypt({}, plainOut));
}

BOOST_AUTO_TEST_SUITE_END()
