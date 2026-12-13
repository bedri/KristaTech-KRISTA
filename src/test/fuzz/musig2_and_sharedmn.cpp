// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "test/fuzz/fuzz.h"
#include "test/fuzz/FuzzedDataProvider.h"

#include "chainparams.h"
#include "crypto/musig2.h"
#include "evo/sharedmn.h"
#include "evo/sharedmnoffer.h"
#include "script/standard.h"
#include "streams.h"
#include "version.h"

#include <algorithm>
#include <cstring>
#include <exception>
#include <string>
#include <vector>

FUZZ_TARGET(musig2_and_sharedmn)
{
    FuzzedDataProvider fdp(buffer.data(), buffer.size());

    // 1. Deserialize and validate SharedMN P2P offer / package
    {
        const std::string offerPkg = fdp.ConsumeRandomLengthString(512);
        sharedmn::CSharedMNOffer pkgOffer;
        std::string pkgErr;
        (void)sharedmn::DecodeOfferPackage(offerPkg, pkgOffer, pkgErr);
    }
    try {
        const size_t rawLen = std::min<size_t>(buffer.size(), sharedmn::MAX_OFFER_SERIALIZED_SIZE * 2);
        CDataStream ds(reinterpret_cast<const char*>(buffer.data()),
                       reinterpret_cast<const char*>(buffer.data() + rawLen),
                       SER_NETWORK, PROTOCOL_VERSION);
        sharedmn::CSharedMNOffer offer;
        ds >> offer;
        std::string err;
        (void)sharedmn::CheckOfferContextFree(offer, 1796000000LL, err);
        (void)offer.VerifySignature();
        (void)offer.GetSerializedSize();
    } catch (const std::exception&) {
    }

    // 2. Fuzz BIP-327 MuSig2 aggregation, tweak, nonce aggregation, and partial sig verification
    {
        const uint8_t nKeys = fdp.ConsumeIntegralInRange<uint8_t>(0, 4);
        std::vector<CPubKey> pubkeys;
        std::vector<musig2::PubNonce> nonces;
        for (uint8_t i = 0; i < nKeys; ++i) {
            std::vector<unsigned char> pkBytes = fdp.ConsumeBytes<unsigned char>(33);
            if (pkBytes.size() == 33) {
                pubkeys.emplace_back(pkBytes.begin(), pkBytes.end());
            }
            musig2::PubNonce pn{};
            std::vector<unsigned char> pnBytes = fdp.ConsumeBytes<unsigned char>(musig2::PUBNONCE_SIZE);
            if (pnBytes.size() == musig2::PUBNONCE_SIZE) {
                std::copy(pnBytes.begin(), pnBytes.end(), pn.begin());
                nonces.push_back(pn);
            }
        }
        CXOnlyPubKey aggXOnly;
        musig2::KeyAggCache cache;
        if (musig2::KeyAgg(pubkeys, aggXOnly, cache, fdp.ConsumeBool())) {
            CXOnlyPubKey tapOut;
            bool parity = false;
            std::vector<unsigned char> mrBytes = fdp.ConsumeBytes<unsigned char>(32);
            uint256 merkleRoot;
            const uint256* pMerkle = nullptr;
            if (mrBytes.size() == 32) {
                std::memcpy(merkleRoot.begin(), mrBytes.data(), 32);
                pMerkle = &merkleRoot;
            }
            (void)musig2::ApplyTapTweak(cache, pMerkle, tapOut, &parity);

            musig2::AggNonce aggNonce;
            if (musig2::NonceAgg(nonces, aggNonce)) {
                uint256 msg;
                std::vector<unsigned char> msgBytes = fdp.ConsumeBytes<unsigned char>(32);
                if (msgBytes.size() == 32) {
                    std::memcpy(msg.begin(), msgBytes.data(), 32);
                }
                musig2::Session session;
                if (musig2::SessionInit(aggNonce, msg, cache, session) && !pubkeys.empty() && !nonces.empty()) {
                    musig2::PartialSig psig{};
                    std::vector<unsigned char> psBytes = fdp.ConsumeBytes<unsigned char>(musig2::PARTIAL_SIG_SIZE);
                    if (psBytes.size() == musig2::PARTIAL_SIG_SIZE) {
                        std::copy(psBytes.begin(), psBytes.end(), psig.begin());
                        (void)musig2::PartialSigVerify(psig, nonces[0], pubkeys[0], cache, session);
                    }
                }
            }
        }
    }

    // 3. Fuzz SharedMN CSV lock validation & vault derivation
    {
        std::string err;
        const uint32_t csvLock = fdp.ConsumeIntegral<uint32_t>();
        (void)sharedmn::ValidateCsvLock(csvLock, err);

        const uint8_t nParts = fdp.ConsumeIntegralInRange<uint8_t>(0, 4);
        std::vector<sharedmn::SharedMNParticipant> participants;
        for (uint8_t i = 0; i < nParts; ++i) {
            sharedmn::SharedMNParticipant p;
            std::vector<unsigned char> pkBytes = fdp.ConsumeBytes<unsigned char>(33);
            if (pkBytes.size() == 33) {
                p.controlPubKey = CPubKey(pkBytes.begin(), pkBytes.end());
                if (p.controlPubKey.IsCompressed()) {
                    p.xOnlyPubKey = CXOnlyPubKey(p.controlPubKey.begin() + 1, 32);
                }
            }
            p.nShareBps = fdp.ConsumeIntegral<uint16_t>();
            p.payoutScript = GetScriptForDestination(p.controlPubKey.GetID());
            p.refundScript = p.payoutScript;
            participants.push_back(p);
        }
        sharedmn::SharedMNVault vault;
        const sharedmn::VaultMode mode = fdp.ConsumeBool() ? sharedmn::VaultMode::TRUSTLESS : sharedmn::VaultMode::CONSORTIUM;
        const uint16_t adminThreshold = fdp.ConsumeIntegral<uint16_t>();
        const CAmount collateral = fdp.ConsumeIntegralInRange<CAmount>(0, Params().GetConsensus().nMaxMoneyOut);
        const CAmount refundFee = fdp.ConsumeIntegralInRange<CAmount>(0, sharedmn::MAX_CTV_REFUND_FEE * 2);
        (void)sharedmn::DeriveSharedMNVault(mode, csvLock, adminThreshold, collateral, refundFee, participants, vault, err);
    }
}
