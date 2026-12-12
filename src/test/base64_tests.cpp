// Copyright (c) 2011-2013 The Bitcoin Core developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "utilstrencodings.h"
#include "test/test_kristatech.h"

#include <boost/test/unit_test.hpp>

BOOST_FIXTURE_TEST_SUITE(base64_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(base64_testvectors)
{
    static const std::string vstrIn[]  = {"","f","fo","foo","foob","fooba","foobar"};
    static const std::string vstrOut[] = {"","Zg==","Zm8=","Zm9v","Zm9vYg==","Zm9vYmE=","Zm9vYmFy"};
    for (unsigned int i=0; i<sizeof(vstrIn)/sizeof(vstrIn[0]); i++)
    {
        std::string strEnc = EncodeBase64(vstrIn[i]);
        BOOST_CHECK(strEnc == vstrOut[i]);
        std::string strDec = DecodeBase64(strEnc);
        BOOST_CHECK(strDec == vstrIn[i]);

        SecureString secIn(vstrIn[i].begin(), vstrIn[i].end());
        SecureString secEnc = EncodeBase64Secure(secIn);
        BOOST_CHECK(std::string(secEnc.begin(), secEnc.end()) == vstrOut[i]);
    }

    // Binary bytes round-trip comparison between EncodeBase64 and EncodeBase64Secure
    const unsigned char rawBytes[] = {0x00, 0x01, 0x7f, 0x80, 0xfe, 0xff};
    SecureString secBin(reinterpret_cast<const char*>(rawBytes), sizeof(rawBytes));
    SecureString secBinEnc = EncodeBase64Secure(secBin);
    BOOST_CHECK(std::string(secBinEnc.begin(), secBinEnc.end()) == EncodeBase64(rawBytes, sizeof(rawBytes)));
}

BOOST_AUTO_TEST_SUITE_END()
