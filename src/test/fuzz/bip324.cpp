// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "test/fuzz/FuzzedDataProvider.h"
#include "test/fuzz/fuzz.h"

#include "bip324.h"
#include "chainparams.h"

#include <vector>

FUZZ_TARGET(bip324)
{
    FuzzedDataProvider fdp(buffer.data(), buffer.size());
    if (fdp.remaining_bytes() < BIP324Cipher::ELLSWIFT_PUBKEY_LEN) {
        return;
    }

    const std::vector<uint8_t> their_pub = fdp.ConsumeBytes<uint8_t>(BIP324Cipher::ELLSWIFT_PUBKEY_LEN);
    const bool initiator = fdp.ConsumeBool();
    const bool ignore_flag = fdp.ConsumeBool();
    const std::vector<uint8_t> aad = fdp.ConsumeBytes<uint8_t>(fdp.ConsumeIntegralInRange<size_t>(0, 64));
    const std::vector<uint8_t> payload = fdp.ConsumeBytes<uint8_t>(fdp.ConsumeIntegralInRange<size_t>(0, 512));

    BIP324Cipher cipher;
    if (!cipher.GenerateKey(&Params().MessageStart())) {
        return;
    }
    if (!cipher.Initialize(their_pub.data(), initiator, Params().MessageStart())) {
        return;
    }

    // Exercise encrypt + malformed decrypt paths
    std::vector<uint8_t> encrypted;
    if (cipher.Encrypt(payload, aad, ignore_flag, encrypted) && encrypted.size() >= BIP324Cipher::LENGTH_LEN) {
        (void)cipher.DecryptLength(encrypted.data());
        bool dec_ignore = false;
        std::vector<uint8_t> dec_contents;
        (void)cipher.Decrypt(encrypted.data() + BIP324Cipher::LENGTH_LEN,
                             encrypted.size() - BIP324Cipher::LENGTH_LEN,
                             aad, dec_ignore, dec_contents);
    }

    // Arbitrary ciphertext decrypt attempt
    const std::vector<uint8_t> raw_pkt = fdp.ConsumeRemainingBytes<uint8_t>();
    if (raw_pkt.size() >= BIP324Cipher::LENGTH_LEN) {
        (void)cipher.DecryptLength(raw_pkt.data());
        bool dec_ignore = false;
        std::vector<uint8_t> dec_contents;
        (void)cipher.Decrypt(raw_pkt.data() + BIP324Cipher::LENGTH_LEN,
                             raw_pkt.size() - BIP324Cipher::LENGTH_LEN,
                             aad, dec_ignore, dec_contents);
    }
}
