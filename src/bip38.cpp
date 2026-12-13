// Copyright (c) 2017-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "bip38.h"
#include "base58.h"
#include "hash.h"
#include "key.h"
#include "pubkey.h"
#include "script/standard.h"
#include "support/cleanse.h"
#include "util.h"
#include "utilstrencodings.h"
#include "random.h"

#include "crypto/aes.h"
#include <secp256k1.h>
#include <string>


/** 39 bytes - 78 characters
 * 1) Prefix - 2 bytes - 4 chars - strKey[0..3]
 * 2) Flagbyte - 1 byte - 2 chars - strKey[4..5]
 * 3) addresshash - 4 bytes - 8 chars - strKey[6..13]
 * 4) Owner Entropy - 8 bytes - 16 chars - strKey[14..29]
 * 5) Encrypted Part 1 - 8 bytes - 16 chars - strKey[30..45]
 * 6) Encrypted Part 2 - 16 bytes - 32 chars - strKey[46..77]
 */

namespace {
struct Bip38StringCleanse {
    std::string& s;
    ~Bip38StringCleanse()
    {
        if (!s.empty()) {
            memory_cleanse(&s[0], s.size());
        }
    }
};
} // namespace

void DecryptAES(const uint256& encryptedIn, const uint256& decryptionKey, uint256& output)
{
    AES256Decrypt dec(decryptionKey.begin());
    dec.Decrypt(output.begin(), encryptedIn.begin());
}

void ComputePreFactor(const std::string& strPassphrase, const std::string& strSalt, uint256& prefactor)
{
    //passfactor is the scrypt hash of passphrase and ownersalt (NOTE this needs to handle alt cases too in the future)
    uint64_t s = uint256S(ReverseEndianString(strSalt)).GetCheapHash();
    scrypt_hash(strPassphrase.data(), strPassphrase.size(), BEGIN(s), strSalt.size() / 2, BEGIN(prefactor), 16384, 8, 8, 32);
    memory_cleanse(&s, sizeof(s));
}

void ComputePassfactor(const std::string& ownersalt, const uint256& prefactor, uint256& passfactor)
{
    //concat prefactor and ownersalt
    std::string tempHex = HexStr(prefactor) + ownersalt;
    Bip38StringCleanse tempHexGuard{tempHex};
    uint512 temp(ReverseEndianString(tempHex));
    Hash(temp.begin(), 40, passfactor.begin()); //40 bytes is the length of prefactor + salt
    Hash(passfactor.begin(), 32, passfactor.begin());
    memory_cleanse(temp.begin(), temp.size());
}

bool ComputePasspoint(const uint256& passfactor, CPubKey& passpoint)
{
    size_t clen = 65;
    secp256k1_context *ctx = secp256k1_context_create(SECP256K1_CONTEXT_SIGN);
    assert(ctx != nullptr);
    {
        // Pass in a random blinding seed to the secp256k1 context.
        std::vector<unsigned char, secure_allocator<unsigned char>> vseed(32);
        GetRandBytes(vseed.data(), 32);
        bool ret = secp256k1_context_randomize(ctx, vseed.data());
        assert(ret);
    }
    secp256k1_pubkey pubkey;

    //passpoint is the ec_mult of passfactor on secp256k1
    if (!secp256k1_ec_pubkey_create(ctx, &pubkey, passfactor.begin())) {
        secp256k1_context_destroy(ctx);
        return false;
    }

    secp256k1_ec_pubkey_serialize(ctx, (unsigned char*)passpoint.begin(), &clen, &pubkey, SECP256K1_EC_COMPRESSED);
    secp256k1_context_destroy(ctx);

    if (passpoint.size() != clen)
        return false;

    if (!passpoint.IsValid())
        return false;

    return true;
}

void ComputeSeedBPass(const CPubKey& passpoint, const std::string& strAddressHash, const std::string& strOwnerSalt, uint512& seedBPass)
{
    // Derive decryption key for seedb using scrypt with passpoint, addresshash, and ownerentropy
    std::string salt = ReverseEndianString(strAddressHash + strOwnerSalt);
    Bip38StringCleanse saltGuard{salt};
    uint256 s2(uint256S(salt));
    scrypt_hash(BEGIN(passpoint), HexStr(passpoint).size() / 2, BEGIN(s2), salt.size() / 2, BEGIN(seedBPass), 1024, 1, 1, 64);
    memory_cleanse(s2.begin(), s2.size());
}

void ComputeFactorB(const uint256& seedB, uint256& factorB)
{
    //factorB - a double sha256 hash of seedb
    Hash(const_cast<unsigned char*>(seedB.begin()), 24, factorB.begin()); //seedB is only 24 bytes
    Hash(factorB.begin(), 32, factorB.begin());
}

std::string AddressToBip38Hash(const std::string& address)
{
    uint256 addrCheck;
    Hash((void*)address.data(), address.size(), addrCheck.begin());
    Hash(addrCheck.begin(), 32, addrCheck.begin());

    return HexStr(addrCheck).substr(0, 8);
}

std::string BIP38_Encrypt(const std::string& strAddress, const std::string& strPassphrase, const uint256& privKey, bool fCompressed)
{
    std::string strAddressHash = AddressToBip38Hash(strAddress);

    uint512 hashed;
    uint64_t salt = uint256S(ReverseEndianString(strAddressHash)).GetCheapHash();
    scrypt_hash(strPassphrase.data(), strPassphrase.size(), BEGIN(salt), strAddressHash.size() / 2, BEGIN(hashed), 16384, 8, 8, 64);
    memory_cleanse(&salt, sizeof(salt));

    std::string hashedStr = hashed.ToString();
    Bip38StringCleanse hashedStrGuard{hashedStr};
    uint256 derivedHalf1(hashedStr.substr(64, 64));
    uint256 derivedHalf2(hashedStr.substr(0, 64));

    //block1 = (pointb[1...16] xor derivedhalf1[0...15])
    uint256 block1 = uint256((privKey << 128) ^ (derivedHalf1 << 128)) >> 128;

    //encrypt part 1
    uint512 encrypted1;
    AES256Encrypt enc(derivedHalf2.begin());
    enc.Encrypt(encrypted1.begin(), block1.begin());

    //block2 = (pointb[17...32] xor derivedhalf1[16...31]
    uint256 p2 = privKey >> 128;
    uint256 dh12 = derivedHalf1 >> 128;
    uint256 block2 = uint256(p2 ^ dh12);

    //encrypt part 2
    uint512 encrypted2;
    enc.Encrypt(encrypted2.begin(), block2.begin());

    memory_cleanse(hashed.begin(), hashed.size());
    memory_cleanse(derivedHalf1.begin(), 32);
    memory_cleanse(derivedHalf2.begin(), 32);
    memory_cleanse(block1.begin(), 32);
    memory_cleanse(block2.begin(), 32);
    memory_cleanse(p2.begin(), 32);
    memory_cleanse(dh12.begin(), 32);

    std::string strPrefix = "0142";
    strPrefix += (fCompressed ? "E0" : "C0");

    uint512 encryptedKey(ReverseEndianString(strPrefix + strAddressHash));

    //add encrypted1 to the end of encryptedKey
    encryptedKey = encryptedKey | (encrypted1 << 56);

    //add encrypted2 to the end of encryptedKey
    encryptedKey = encryptedKey | (encrypted2 << (56 + 128));

    //Base58 checksum is the 4 bytes of dSHA256 hash of the encrypted key
    uint256 hashChecksum = Hash(encryptedKey.begin(), encryptedKey.begin() + 39);
    uint512 b58Checksum(hashChecksum.ToString().substr(64 - 8, 8));

    // append the encrypted key with checksum (currently occupies 312 bits)
    encryptedKey = encryptedKey | (b58Checksum << 312);

    //43 bytes is the total size that we are encoding
    return EncodeBase58(encryptedKey.begin(), encryptedKey.begin() + 43);
}

bool BIP38_Decrypt(const std::string& strPassphrase, const std::string& strEncryptedKey, uint256& privKey, bool& fCompressed)
{
    privKey.SetNull();

    std::vector<unsigned char> vchDecoded;
    struct DecodedCleanse {
        std::vector<unsigned char>& v;
        ~DecodedCleanse()
        {
            if (!v.empty()) {
                memory_cleanse(v.data(), v.size());
            }
        }
    } decodedGuard{vchDecoded};

    if (!DecodeBase58Check(strEncryptedKey, vchDecoded) || vchDecoded.size() != 39) {
        return false;
    }

    // Invalid prefix byte or type byte
    const uint8_t prefixByte = vchDecoded[0];
    const uint8_t typeByte = vchDecoded[1];
    const uint8_t flagByte = vchDecoded[2];
    if (prefixByte != 0x01 || (typeByte != 0x42 && typeByte != 0x43)) {
        return false;
    }
    if (typeByte == 0x42 && (flagByte & 0xDF) != 0xC0) {
        return false;
    }

    std::string strKey = HexStr(vchDecoded);
    Bip38StringCleanse strKeyGuard{strKey};
    std::string strAddressHash = strKey.substr(6, 8);
    std::string ownersalt = strKey.substr(14, 16);
    uint256 encryptedPart1(ReverseEndianString(strKey.substr(30, 16)));
    uint256 encryptedPart2(ReverseEndianString(strKey.substr(46, 32)));

    fCompressed = (flagByte & 0x20) != 0;

    if (typeByte == 0x42) {
        uint512 hashed;
        encryptedPart1 = uint256(ReverseEndianString(strKey.substr(14, 32)));
        uint64_t salt = uint256S(ReverseEndianString(strAddressHash)).GetCheapHash();
        scrypt_hash(strPassphrase.data(), strPassphrase.size(), BEGIN(salt), strAddressHash.size() / 2, BEGIN(hashed), 16384, 8, 8, 64);
        memory_cleanse(&salt, sizeof(salt));

        std::string hashedStr = hashed.ToString();
        Bip38StringCleanse hashedStrGuard{hashedStr};
        uint256 derivedHalf1(uint256S(hashedStr.substr(64, 64)));
        uint256 derivedHalf2(uint256S(hashedStr.substr(0, 64)));

        uint256 decryptedPart1;
        DecryptAES(encryptedPart1, derivedHalf2, decryptedPart1);

        uint256 decryptedPart2;
        DecryptAES(encryptedPart2, derivedHalf2, decryptedPart2);

        //combine decrypted parts into 64 bytes
        uint256 temp1 = decryptedPart2 << 128;
        temp1 = temp1 | decryptedPart1;

        //xor the decryption with the derived half 1 for the final key
        privKey = temp1 ^ derivedHalf1;

        memory_cleanse(hashed.begin(), hashed.size());
        memory_cleanse(derivedHalf1.begin(), 32);
        memory_cleanse(derivedHalf2.begin(), 32);
        memory_cleanse(decryptedPart1.begin(), 32);
        memory_cleanse(decryptedPart2.begin(), 32);
        memory_cleanse(temp1.begin(), 32);
    } else {
        bool fLotSequence = (flagByte & 0x04) != 0;

        std::string prefactorSalt = ownersalt;
        if (fLotSequence)
            prefactorSalt = ownersalt.substr(0, 8);

        uint256 prefactor;
        ComputePreFactor(strPassphrase, prefactorSalt, prefactor);

        uint256 passfactor;
        if (fLotSequence)
            ComputePassfactor(ownersalt, prefactor, passfactor);
        else
            passfactor = prefactor;

        CPubKey passpoint;
        if (!ComputePasspoint(passfactor, passpoint)) {
            memory_cleanse(prefactor.begin(), 32);
            memory_cleanse(passfactor.begin(), 32);
            return false;
        }

        uint512 seedBPass;
        ComputeSeedBPass(passpoint, strAddressHash, ownersalt, seedBPass);

        std::string seedBPassStr = seedBPass.ToString();
        Bip38StringCleanse seedBPassStrGuard{seedBPassStr};
        //get derived halfs, being mindful for endian switch
        uint256 derivedHalf1(uint256S(seedBPassStr.substr(64, 64)));
        uint256 derivedHalf2(uint256S(seedBPassStr.substr(0, 64)));

        /** Decrypt encryptedpart2 using AES256Decrypt to yield the last 8 bytes of seedb and the last 8 bytes of encryptedpart1. **/
        uint256 decryptedPart2;
        DecryptAES(encryptedPart2, derivedHalf2, decryptedPart2);

        //xor decryptedPart2 and 2nd half of derived half 1
        uint256 x0 = derivedHalf1 >> 128; //drop off the first half (note: endian)
        uint256 x1 = decryptedPart2 ^ x0;
        uint256 seedbPart2 = x1 >> 64;

        /** Decrypt encryptedpart1 to yield the remainder of seedb. **/
        uint256 decryptedPart1;
        uint256 x2 = x1 & uint256("0xffffffffffffffff"); // set x2 to seedbPart1 (still encrypted)
        x2 = x2 << 64;                                   //make room to add encryptedPart1 to the front
        x2 = encryptedPart1 | x2;                        //combine with encryptedPart1
        DecryptAES(x2, derivedHalf2, decryptedPart1);

        //decrypted part 1: seedb[0..15] xor derivedhalf1[0..15]
        uint256 x3 = derivedHalf1 & uint256("0xffffffffffffffffffffffffffffffff");
        uint256 seedbPart1 = decryptedPart1 ^ x3;
        uint256 seedB = seedbPart1 | (seedbPart2 << 128);

        uint256 factorB;
        ComputeFactorB(seedB, factorB);

        //multiply passfactor by factorb mod N to yield the priv key
        secp256k1_context *ctx = secp256k1_context_create(SECP256K1_CONTEXT_SIGN);
        assert(ctx != nullptr);
        {
            // Pass in a random blinding seed to the secp256k1 context.
            std::vector<unsigned char, secure_allocator<unsigned char>> vseed(32);
            GetRandBytes(vseed.data(), 32);
            bool ret = secp256k1_context_randomize(ctx, vseed.data());
            assert(ret);
        }
        privKey = factorB;
        const bool fMulOk = secp256k1_ec_seckey_tweak_mul(ctx, privKey.begin(), passfactor.begin());
        secp256k1_context_destroy(ctx);

        memory_cleanse(prefactor.begin(), 32);
        memory_cleanse(passfactor.begin(), 32);
        memory_cleanse(seedBPass.begin(), seedBPass.size());
        memory_cleanse(derivedHalf1.begin(), 32);
        memory_cleanse(derivedHalf2.begin(), 32);
        memory_cleanse(decryptedPart1.begin(), 32);
        memory_cleanse(decryptedPart2.begin(), 32);
        memory_cleanse(x0.begin(), 32);
        memory_cleanse(x1.begin(), 32);
        memory_cleanse(x2.begin(), 32);
        memory_cleanse(x3.begin(), 32);
        memory_cleanse(seedbPart1.begin(), 32);
        memory_cleanse(seedbPart2.begin(), 32);
        memory_cleanse(seedB.begin(), 32);
        memory_cleanse(factorB.begin(), 32);

        if (!fMulOk) {
            memory_cleanse(privKey.begin(), 32);
            privKey.SetNull();
            memory_cleanse(vchDecoded.data(), vchDecoded.size());
            return false;
        }
    }

    // Shared scalar & BIP38 addresshash verification for both 0x42 and 0x43
    CKey k;
    k.Set(privKey.begin(), privKey.end(), fCompressed);
    if (!k.IsValid()) {
        memory_cleanse(privKey.begin(), 32);
        privKey.SetNull();
        memory_cleanse(vchDecoded.data(), vchDecoded.size());
        return false;
    }
    const CPubKey pubkey = k.GetPubKey();
    if (!pubkey.IsValid()) {
        memory_cleanse(privKey.begin(), 32);
        privKey.SetNull();
        memory_cleanse(vchDecoded.data(), vchDecoded.size());
        return false;
    }
    const CKeyID keyId = pubkey.GetID();
    bool fAddressHashMatch = (strAddressHash == AddressToBip38Hash(EncodeDestination(keyId)));
    if (!fAddressHashMatch && fCompressed) {
        const WitnessV0KeyHash wk(keyId);
        const CScript p2wpkh = GetScriptForDestination(wk);
        fAddressHashMatch =
            (strAddressHash == AddressToBip38Hash(EncodeDestination(wk))) ||
            (strAddressHash == AddressToBip38Hash(EncodeDestination(CScriptID(p2wpkh))));
    }
    memory_cleanse(vchDecoded.data(), vchDecoded.size());
    if (!fAddressHashMatch) {
        memory_cleanse(privKey.begin(), 32);
        privKey.SetNull();
        return false;
    }

    return true;
}
