// Copyright (c) 2009-2013 The Bitcoin developers
// Copyright (c) 2017-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "crypter.h"

#include "crypto/aes.h"
#include "crypto/common.h"
#include "crypto/hmac_sha256.h"
#include "crypto/sha512.h"
#include "script/script.h"
#include "script/standard.h"
#include "support/cleanse.h"
#include "util.h"
#include "init.h"
#include "uint256.h"

#include <cstring>

#include "wallet/wallet.h"

int CCrypter::BytesToKeySHA512AES(const std::vector<unsigned char>& chSalt, const SecureString& strKeyData, unsigned int count, unsigned char *key,unsigned char *iv) const
{
    // This mimics the behavior of openssl's EVP_BytesToKey with an aes256cbc
    // cipher and sha512 message digest. Because sha512's output size (64b) is
    // greater than the aes256 block size (16b) + aes256 key size (32b),
    // there's no need to process more than once (D_0).

    if(!count || !key || !iv)
        return 0;

    unsigned char buf[CSHA512::OUTPUT_SIZE];
    CSHA512 di;

    di.Write((const unsigned char*)strKeyData.c_str(), strKeyData.size());
    if(chSalt.size())
        di.Write(chSalt.data(), chSalt.size());
    di.Finalize(buf);

    for(unsigned int i = 0; i < count - 1; ++i)
        di.Reset().Write(buf, sizeof(buf)).Finalize(buf);

    memcpy(key, buf, WALLET_CRYPTO_KEY_SIZE);
    memcpy(iv, buf + WALLET_CRYPTO_KEY_SIZE, WALLET_CRYPTO_IV_SIZE);
    memory_cleanse(buf, sizeof(buf));
    return WALLET_CRYPTO_KEY_SIZE;
}

bool CCrypter::SetKeyFromPassphrase(const SecureString& strKeyData, const std::vector<unsigned char>& chSalt, const unsigned int nRounds, const unsigned int nDerivationMethod)
{
    static constexpr unsigned int MAX_DERIVE_ITERATIONS = 50000000;
    if (nRounds < 1 || nRounds > MAX_DERIVE_ITERATIONS || chSalt.size() != WALLET_CRYPTO_SALT_SIZE)
        return false;

    int i = 0;
    if (nDerivationMethod == 0)
        i = BytesToKeySHA512AES(chSalt, strKeyData, nRounds, vchKey.data(), vchIV.data());

    if (i != (int)WALLET_CRYPTO_KEY_SIZE) {
        memory_cleanse(vchKey.data(), vchKey.size());
        memory_cleanse(vchIV.data(), vchIV.size());
        return false;
    }

    fKeySet = true;
    return true;
}

bool CCrypter::SetKey(const CKeyingMaterial& chNewKey, const std::vector<unsigned char>& chNewIV)
{
    if (chNewKey.size() != WALLET_CRYPTO_KEY_SIZE || chNewIV.size() != WALLET_CRYPTO_IV_SIZE)
        return false;

    memcpy(vchKey.data(), chNewKey.data(), chNewKey.size());
    memcpy(vchIV.data(), chNewIV.data(), chNewIV.size());

    fKeySet = true;
    return true;
}

bool CCrypter::Encrypt(const CKeyingMaterial& vchPlaintext, std::vector<unsigned char>& vchCiphertext) const
{
    if (!fKeySet)
        return false;

    // max ciphertext len for a n bytes of plaintext is
    // n + AES_BLOCKSIZE bytes
    vchCiphertext.resize(vchPlaintext.size() + AES_BLOCKSIZE);

    AES256CBCEncrypt enc(vchKey.data(), vchIV.data(), true);
    size_t nLen = enc.Encrypt(vchPlaintext.empty() ? nullptr : vchPlaintext.data(), vchPlaintext.size(), vchCiphertext.data());
    if(nLen < vchPlaintext.size())
        return false;
    vchCiphertext.resize(nLen);
    return true;
}

bool CCrypter::Decrypt(const std::vector<unsigned char>& vchCiphertext, CKeyingMaterial& vchPlaintext) const
{
    if (!fKeySet || vchCiphertext.empty())
        return false;

    // plaintext will always be equal to or lesser than length of ciphertext
    size_t nLen = vchCiphertext.size();
    vchPlaintext.resize(nLen);
    AES256CBCDecrypt dec(vchKey.data(), vchIV.data(), true);
    nLen = dec.Decrypt(vchCiphertext.data(), vchCiphertext.size(), vchPlaintext.data());
    if(nLen == 0)
        return false;
    vchPlaintext.resize(nLen);
    return true;
}

bool EncryptSecret(const CKeyingMaterial& vMasterKey, const CKeyingMaterial& vchPlaintext, const uint256& nIV, std::vector<unsigned char>& vchCiphertext)
{
    CCrypter cKeyCrypter;
    std::vector<unsigned char> chIV(WALLET_CRYPTO_IV_SIZE);
    memcpy(&chIV[0], &nIV, WALLET_CRYPTO_IV_SIZE);
    if (!cKeyCrypter.SetKey(vMasterKey, chIV))
        return false;
    return cKeyCrypter.Encrypt(*((const CKeyingMaterial*)&vchPlaintext), vchCiphertext);
}

bool DecryptSecret(const CKeyingMaterial& vMasterKey, const std::vector<unsigned char>& vchCiphertext, const uint256& nIV, CKeyingMaterial& vchPlaintext)
{
    CCrypter cKeyCrypter;
    std::vector<unsigned char> chIV(WALLET_CRYPTO_IV_SIZE);
    memcpy(&chIV[0], &nIV, WALLET_CRYPTO_IV_SIZE);
    if (!cKeyCrypter.SetKey(vMasterKey, chIV))
        return false;
    return cKeyCrypter.Decrypt(vchCiphertext, *((CKeyingMaterial*)&vchPlaintext));
}

namespace {

static constexpr unsigned char WALLET_AUTH_MAGIC[4] = {'K', 'T', 'A', '1'};
static constexpr size_t WALLET_AUTH_TAG_SIZE = 32;

bool DeriveAuthenticatedSecretSubkeys(const CKeyingMaterial& vMasterKey,
                                      const std::string& strDomain,
                                      CKeyingMaterial& encKeyOut,
                                      CKeyingMaterial& macKeyOut)
{
    if (vMasterKey.size() != WALLET_CRYPTO_KEY_SIZE) {
        return false;
    }
    encKeyOut.resize(WALLET_CRYPTO_KEY_SIZE);
    macKeyOut.resize(WALLET_CRYPTO_KEY_SIZE);

    const std::string encLabel = "krista-wallet-enc-v1:" + strDomain;
    CHMAC_SHA256(vMasterKey.data(), vMasterKey.size())
        .Write(reinterpret_cast<const unsigned char*>(encLabel.data()), encLabel.size())
        .Finalize(encKeyOut.data());

    const std::string macLabel = "krista-wallet-mac-v1:" + strDomain;
    CHMAC_SHA256(vMasterKey.data(), vMasterKey.size())
        .Write(reinterpret_cast<const unsigned char*>(macLabel.data()), macLabel.size())
        .Finalize(macKeyOut.data());
    return true;
}

void ComputeAuthenticatedSecretTag(const CKeyingMaterial& macKey,
                                 const std::string& strDomain,
                                 const uint256& nIV,
                                 const unsigned char* rawCipher,
                                 size_t rawLen,
                                 unsigned char tagOut[WALLET_AUTH_TAG_SIZE])
{
    unsigned char domainLenLe[4];
    WriteLE32(domainLenLe, static_cast<uint32_t>(strDomain.size()));
    CHMAC_SHA256 mac(macKey.data(), macKey.size());
    mac.Write(WALLET_AUTH_MAGIC, sizeof(WALLET_AUTH_MAGIC));
    mac.Write(domainLenLe, sizeof(domainLenLe));
    if (!strDomain.empty()) {
        mac.Write(reinterpret_cast<const unsigned char*>(strDomain.data()), strDomain.size());
    }
    mac.Write(nIV.begin(), 32);
    if (rawLen > 0 && rawCipher != nullptr) {
        mac.Write(rawCipher, rawLen);
    }
    mac.Finalize(tagOut);
}

} // namespace

bool EncryptAuthenticatedSecret(const CKeyingMaterial& vMasterKey,
                                const CKeyingMaterial& vchPlaintext,
                                const uint256& nIV,
                                const std::string& strDomain,
                                std::vector<unsigned char>& vchCiphertext)
{
    CKeyingMaterial encKey;
    CKeyingMaterial macKey;
    if (!DeriveAuthenticatedSecretSubkeys(vMasterKey, strDomain, encKey, macKey)) {
        return false;
    }

    std::vector<unsigned char> rawCipher;
    const bool fEncOk = EncryptSecret(encKey, vchPlaintext, nIV, rawCipher);
    memory_cleanse(encKey.data(), encKey.size());
    if (!fEncOk || rawCipher.empty() || (rawCipher.size() % AES_BLOCKSIZE) != 0) {
        memory_cleanse(macKey.data(), macKey.size());
        return false;
    }

    unsigned char tag[WALLET_AUTH_TAG_SIZE];
    ComputeAuthenticatedSecretTag(macKey, strDomain, nIV, rawCipher.data(), rawCipher.size(), tag);
    memory_cleanse(macKey.data(), macKey.size());

    vchCiphertext.clear();
    vchCiphertext.reserve(sizeof(WALLET_AUTH_MAGIC) + rawCipher.size() + sizeof(tag));
    vchCiphertext.insert(vchCiphertext.end(), WALLET_AUTH_MAGIC, WALLET_AUTH_MAGIC + sizeof(WALLET_AUTH_MAGIC));
    vchCiphertext.insert(vchCiphertext.end(), rawCipher.begin(), rawCipher.end());
    vchCiphertext.insert(vchCiphertext.end(), tag, tag + sizeof(tag));
    memory_cleanse(tag, sizeof(tag));
    return true;
}

bool DecryptAuthenticatedSecret(const CKeyingMaterial& vMasterKey,
                                const std::vector<unsigned char>& vchCiphertext,
                                const uint256& nIV,
                                const std::string& strDomain,
                                CKeyingMaterial& vchPlaintext,
                                bool* pfWasLegacyOut)
{
    if (vchCiphertext.size() >= sizeof(WALLET_AUTH_MAGIC) + AES_BLOCKSIZE + WALLET_AUTH_TAG_SIZE &&
        std::memcmp(vchCiphertext.data(), WALLET_AUTH_MAGIC, sizeof(WALLET_AUTH_MAGIC)) == 0) {
        if (pfWasLegacyOut) {
            *pfWasLegacyOut = false;
        }
        const size_t rawLen = vchCiphertext.size() - sizeof(WALLET_AUTH_MAGIC) - WALLET_AUTH_TAG_SIZE;
        if (rawLen == 0 || (rawLen % AES_BLOCKSIZE) != 0) {
            return false;
        }

        CKeyingMaterial encKey;
        CKeyingMaterial macKey;
        if (!DeriveAuthenticatedSecretSubkeys(vMasterKey, strDomain, encKey, macKey)) {
            return false;
        }

        const unsigned char* rawCipher = vchCiphertext.data() + sizeof(WALLET_AUTH_MAGIC);
        const unsigned char* tag = rawCipher + rawLen;
        unsigned char expectedTag[WALLET_AUTH_TAG_SIZE];
        ComputeAuthenticatedSecretTag(macKey, strDomain, nIV, rawCipher, rawLen, expectedTag);
        memory_cleanse(macKey.data(), macKey.size());

        uint8_t diff = 0;
        for (size_t i = 0; i < WALLET_AUTH_TAG_SIZE; ++i) {
            diff |= static_cast<uint8_t>(expectedTag[i] ^ tag[i]);
        }
        memory_cleanse(expectedTag, sizeof(expectedTag));
        if (diff != 0) {
            memory_cleanse(encKey.data(), encKey.size());
            return false;
        }

        std::vector<unsigned char> rawVec(rawCipher, rawCipher + rawLen);
        const bool fDecOk = DecryptSecret(encKey, rawVec, nIV, vchPlaintext);
        memory_cleanse(encKey.data(), encKey.size());
        return fDecOk;
    }

    if (vchCiphertext.empty() || (vchCiphertext.size() % AES_BLOCKSIZE) != 0) {
        return false;
    }
    if (pfWasLegacyOut) {
        *pfWasLegacyOut = true;
    }
    return DecryptSecret(vMasterKey, vchCiphertext, nIV, vchPlaintext);
}

bool CCryptoKeyStore::SetCrypted()
{
    LOCK(cs_KeyStore);
    if (fUseCrypto)
        return true;
    if (!mapKeys.empty())
        return false;
    fUseCrypto = true;
    return true;
}

bool CCryptoKeyStore::AddKeyPubKey(const CKey& key, const CPubKey& pubkey)
{
    {
        LOCK(cs_KeyStore);
        if (!IsCrypted())
            return CBasicKeyStore::AddKeyPubKey(key, pubkey);

        if (IsLocked())
            return false;

        std::vector<unsigned char> vchCryptedSecret;
        CKeyingMaterial vchSecret(key.begin(), key.end());
        if (!EncryptSecret(vMasterKey, vchSecret, pubkey.GetHash(), vchCryptedSecret))
            return false;

        if (!AddCryptedKey(pubkey, vchCryptedSecret))
            return false;
    }
    return true;
}


bool CCryptoKeyStore::AddCryptedKey(const CPubKey& vchPubKey, const std::vector<unsigned char>& vchCryptedSecret)
{
    {
        LOCK(cs_KeyStore);
        if (!SetCrypted())
            return false;

        mapCryptedKeys[vchPubKey.GetID()] = make_pair(vchPubKey, vchCryptedSecret);
        RegisterKeyPathTaprootLocked(vchPubKey);
    }
    return true;
}

bool CCryptoKeyStore::GetKey(const CKeyID& address, CKey& keyOut) const
{
    {
        LOCK(cs_KeyStore);
        if (!IsCrypted())
            return CBasicKeyStore::GetKey(address, keyOut);

        CryptedKeyMap::const_iterator mi = mapCryptedKeys.find(address);
        if (mi != mapCryptedKeys.end()) {
            const CPubKey& vchPubKey = (*mi).second.first;
            const std::vector<unsigned char>& vchCryptedSecret = (*mi).second.second;
            CKeyingMaterial vchSecret;
            if (!DecryptSecret(vMasterKey, vchCryptedSecret, vchPubKey.GetHash(), vchSecret))
                return false;
            if (vchSecret.size() != 32)
                return false;
            CKey candidate;
            candidate.Set(vchSecret.begin(), vchSecret.end(), vchPubKey.IsCompressed());
            if (!candidate.IsValid() || candidate.GetPubKey() != vchPubKey)
                return false;
            keyOut = candidate;
            return true;
        }
    }
    return false;
}

bool CCryptoKeyStore::GetPubKey(const CKeyID& address, CPubKey& vchPubKeyOut) const
{
    {
        LOCK(cs_KeyStore);
        if (!IsCrypted())
            return CBasicKeyStore::GetPubKey(address, vchPubKeyOut);

        CryptedKeyMap::const_iterator mi = mapCryptedKeys.find(address);
        if (mi != mapCryptedKeys.end()) {
            vchPubKeyOut = (*mi).second.first;
            return true;
        }

        // Check for watch-only pubkeys
        return CBasicKeyStore::GetPubKey(address, vchPubKeyOut);
    }
    return false;
}

bool CCryptoKeyStore::EncryptKeys(CKeyingMaterial& vMasterKeyIn)
{
    {
        LOCK(cs_KeyStore);
        if (!mapCryptedKeys.empty() || IsCrypted())
            return false;

        fUseCrypto = true;
        for (KeyMap::value_type& mKey : mapKeys) {
            const CKey& key = mKey.second;
            CPubKey vchPubKey = key.GetPubKey();
            CKeyingMaterial vchSecret(key.begin(), key.end());
            std::vector<unsigned char> vchCryptedSecret;
            if (!EncryptSecret(vMasterKeyIn, vchSecret, vchPubKey.GetHash(), vchCryptedSecret))
                return false;
            if (!AddCryptedKey(vchPubKey, vchCryptedSecret))
                return false;
        }
        mapKeys.clear();
    }
    return true;
}
