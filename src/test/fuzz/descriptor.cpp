// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "test/fuzz/fuzz.h"

#include "keystore.h"
#include "script/descriptor.h"

#include <memory>
#include <string>
#include <vector>

FUZZ_TARGET(descriptor)
{
    if (buffer.size() > 1024) {
        return;
    }
    const std::string input(reinterpret_cast<const char*>(buffer.data()), buffer.size());

    (void)DescriptorChecksum(input);

    std::string stripped;
    std::string err;
    (void)CheckDescriptorChecksum(input, stripped, err, false);
    (void)CheckDescriptorChecksum(input, stripped, err, true);

    std::vector<std::unique_ptr<Descriptor>> parsed;
    if (ParseDescriptors(input, parsed, err, false)) {
        CBasicKeyStore emptyStore;
        for (const auto& d : parsed) {
            if (!d) continue;
            const std::string canon = d->ToString();
            std::string privOut;
            (void)d->ToPrivateString(emptyStore, privOut);

            std::vector<std::unique_ptr<Descriptor>> reparsed;
            std::string reErr;
            (void)ParseDescriptors(canon, reparsed, reErr, true);

            const int maxPos = d->IsRange() ? 2 : 0;
            for (int pos = 0; pos <= maxPos; ++pos) {
                FlatSigningProvider prov;
                std::vector<CScript> scripts;
                std::string expErr;
                if (d->Expand(pos, nullptr, scripts, prov, expErr)) {
                    for (const CScript& spk : scripts) {
                        (void)InferDescriptor(spk, emptyStore);
                    }
                }
            }
        }
    }
}
