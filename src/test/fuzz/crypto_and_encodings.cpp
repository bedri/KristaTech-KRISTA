// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "test/fuzz/FuzzedDataProvider.h"
#include "test/fuzz/fuzz.h"

#include "base58.h"
#include "bech32.h"
#include "crypter.h"
#include "random.h"
#include "utilstrencodings.h"

#include <string>
#include <vector>

FUZZ_TARGET(crypto_and_encodings)
{
    FuzzedDataProvider fdp(buffer.data(), buffer.size());
    const std::string text = fdp.ConsumeBytesAsString(fdp.ConsumeIntegralInRange<size_t>(0, 256));
    const std::vector<unsigned char> raw(text.begin(), text.end());

    // Base64 / Base64Secure / Base32 / Base58Check / Bech32(m)
    const std::string b64 = EncodeBase64(raw.data(), raw.size());
    bool invalid64 = false;
    (void)DecodeBase64(b64.c_str(), &invalid64);
    (void)DecodeBase64(text.c_str(), &invalid64);

    SecureString secIn(text.begin(), text.end());
    (void)EncodeBase64Secure(secIn);

    const std::string b32 = EncodeBase32(raw.data(), raw.size());
    bool invalid32 = false;
    (void)DecodeBase32(b32.c_str(), &invalid32);
    (void)DecodeBase32(text.c_str(), &invalid32);

    const std::string b58 = EncodeBase58Check(raw);
    std::vector<unsigned char> v58;
    (void)DecodeBase58Check(b58, v58);
    (void)DecodeBase58Check(text, v58);

    const auto decBech = bech32::Decode(text);
    if (decBech.encoding != bech32::Encoding::INVALID) {
        (void)bech32::Encode(decBech.hrp, decBech.data, decBech.encoding);
    }

    // AES-256-CBC wallet crypter (bounded rounds for high throughput)
    if (fdp.remaining_bytes() >= WALLET_CRYPTO_SALT_SIZE + 1) {
        const std::vector<unsigned char> salt = fdp.ConsumeBytes<unsigned char>(WALLET_CRYPTO_SALT_SIZE);
        const uint32_t rounds = fdp.ConsumeIntegralInRange<uint32_t>(1, 4);
        const std::vector<unsigned char> payload = fdp.ConsumeRemainingBytes<unsigned char>();

        CCrypter crypt;
        if (crypt.SetKeyFromPassphrase(secIn, salt, rounds, 0)) {
            const CKeyingMaterial plain(payload.begin(), payload.end());
            std::vector<unsigned char> cipher;
            if (crypt.Encrypt(plain, cipher)) {
                CKeyingMaterial recovered;
                (void)crypt.Decrypt(cipher, recovered);
            }
            CKeyingMaterial arbitraryDec;
            (void)crypt.Decrypt(payload, arbitraryDec);
        }
    }
}
