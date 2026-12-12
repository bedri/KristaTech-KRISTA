// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "key.h"
#include "primitives/transaction.h"
#include "silentpayments.h"
#include "test/fuzz/FuzzedDataProvider.h"
#include "test/fuzz/fuzz.h"

#include <array>
#include <cstdint>
#include <cstring>
#include <map>
#include <string>
#include <vector>

FUZZ_TARGET(silentpayments)
{
    FuzzedDataProvider fdp(buffer.data(), buffer.size());

    // 1. Fuzz Bech32m Silent Payment address decoding
    const std::string addrCandidate = fdp.ConsumeRandomLengthString(256);
    silentpayments::SilentPaymentAddress decoded;
    std::string err, matchedHrp;
    if (silentpayments::DecodeSilentPaymentAddress(addrCandidate, "", decoded, err, &matchedHrp)) {
        (void)silentpayments::EncodeSilentPaymentAddress(decoded, matchedHrp);
    }

    // 2. Fuzz key/label math & tx construction with bounded inputs/outputs
    std::vector<unsigned char> scanRaw = fdp.ConsumeBytes<unsigned char>(32);
    std::vector<unsigned char> spendRaw = fdp.ConsumeBytes<unsigned char>(32);
    if (scanRaw.size() != 32 || spendRaw.size() != 32) {
        return;
    }

    CKey scanKey, spendKey;
    scanKey.Set(scanRaw.begin(), scanRaw.end(), true);
    spendKey.Set(spendRaw.begin(), spendRaw.end(), true);
    if (!scanKey.IsValid() || !spendKey.IsValid()) {
        return;
    }

    const CPubKey scanPub = scanKey.GetPubKey();
    const CPubKey spendPub = spendKey.GetPubKey();

    std::map<CPubKey, silentpayments::SilentPaymentLabelEntry> labelMap;
    const size_t nLabels = fdp.ConsumeIntegralInRange<size_t>(0, 4);
    for (size_t i = 0; i < nLabels; ++i) {
        CPubKey lblPub, lblSpend;
        std::array<unsigned char, 32> tweak{};
        if (silentpayments::ComputeSilentPaymentLabel(
                scanKey, spendPub, fdp.ConsumeIntegral<uint32_t>(), lblPub, tweak, lblSpend)) {
            labelMap[lblPub] = {static_cast<uint32_t>(i), tweak};
        }
    }

    // 3. Fuzz ExtractEligibleInputPubKeySum & ScanTransactionForSilentPayments
    CMutableTransaction mtx;
    std::vector<CTxOut> prevouts;
    const size_t nIns = fdp.ConsumeIntegralInRange<size_t>(0, 8);
    for (size_t i = 0; i < nIns; ++i) {
        std::vector<unsigned char> hBytes = fdp.ConsumeBytes<unsigned char>(32);
        uint256 prevHash;
        if (hBytes.size() == 32) {
            std::memcpy(prevHash.begin(), hBytes.data(), 32);
        }
        CTxIn txin(COutPoint(prevHash, fdp.ConsumeIntegral<uint32_t>()));
        const size_t scriptSigLen = fdp.ConsumeIntegralInRange<size_t>(0, 80);
        const std::vector<unsigned char> ssBytes = fdp.ConsumeBytes<unsigned char>(scriptSigLen);
        txin.scriptSig = CScript(ssBytes.begin(), ssBytes.end());
        const size_t witCount = fdp.ConsumeIntegralInRange<size_t>(0, 4);
        for (size_t w = 0; w < witCount; ++w) {
            const size_t itemLen = fdp.ConsumeIntegralInRange<size_t>(0, 64);
            txin.scriptWitness.stack.push_back(fdp.ConsumeBytes<unsigned char>(itemLen));
        }
        mtx.vin.push_back(std::move(txin));

        const size_t spkLen = fdp.ConsumeIntegralInRange<size_t>(0, 40);
        const std::vector<unsigned char> spkBytes = fdp.ConsumeBytes<unsigned char>(spkLen);
        prevouts.emplace_back(fdp.ConsumeIntegralInRange<CAmount>(0, 100 * COIN), CScript(spkBytes.begin(), spkBytes.end()));
    }

    const size_t nOuts = fdp.ConsumeIntegralInRange<size_t>(0, 8);
    for (size_t i = 0; i < nOuts; ++i) {
        const size_t spkLen = fdp.ConsumeIntegralInRange<size_t>(0, 40);
        const std::vector<unsigned char> spkBytes = fdp.ConsumeBytes<unsigned char>(spkLen);
        mtx.vout.emplace_back(fdp.ConsumeIntegralInRange<CAmount>(0, 100 * COIN), CScript(spkBytes.begin(), spkBytes.end()));
    }

    const CTransaction tx(mtx);
    CPubKey sumPub;
    (void)silentpayments::ExtractEligibleInputPubKeySum(tx, prevouts, sumPub);

    std::vector<silentpayments::SilentPaymentDetectedOutput> detected;
    (void)silentpayments::ScanTransactionForSilentPayments(
        tx, prevouts, scanKey, spendPub, fdp.ConsumeBool() ? &spendKey : nullptr, labelMap, detected);

    // 4. Fuzz CreateSilentPaymentOutputs if inputs valid
    if (!mtx.vin.empty()) {
        std::array<unsigned char, 32> senderScalar{};
        std::memcpy(senderScalar.data(), scanKey.begin(), 32);
        std::vector<silentpayments::SilentPaymentDerivedOutput> created;
        std::string spErr;
        (void)silentpayments::CreateSilentPaymentOutputs(
            mtx.vin,
            {senderScalar},
            {{silentpayments::SilentPaymentAddress{0, scanPub, spendPub}, 1 * COIN}},
            created,
            spErr);
    }
}
