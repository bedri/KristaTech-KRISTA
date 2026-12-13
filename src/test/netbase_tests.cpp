// Copyright (c) 2012-2015 The Bitcoin Core developers
// Copyright (c) 2014-2015 The Dash Core developers
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "addrdb.h"
#include "addrman.h"
#include "chainparams.h"
#include "fs.h"
#include "net.h"    // validateMasternodeIP
#include "netbase.h"
#include "protocol.h"
#include "streams.h"
#include "util.h"
#include "version.h"
#include "test/test_kristatech.h"

#include <cstring>
#include <string>

#include <boost/assign/list_of.hpp>
#include <boost/test/unit_test.hpp>


BOOST_FIXTURE_TEST_SUITE(netbase_tests, BasicTestingSetup)

static CNetAddr ResolveIP(const char* ip)
{
    CNetAddr addr;
    LookupHost(ip, addr, false);
    return addr;
}

static CSubNet ResolveSubNet(const char* subnet)
{
    CSubNet ret;
    LookupSubNet(subnet, ret);
    return ret;
}

BOOST_AUTO_TEST_CASE(netbase_networks)
{
    BOOST_CHECK(ResolveIP("127.0.0.1").GetNetwork()                              == NET_UNROUTABLE);
    BOOST_CHECK(ResolveIP("::1").GetNetwork()                                    == NET_UNROUTABLE);
    BOOST_CHECK(ResolveIP("8.8.8.8").GetNetwork()                                == NET_IPV4);
    BOOST_CHECK(ResolveIP("2001::8888").GetNetwork()                             == NET_IPV6);
    BOOST_CHECK(ResolveIP("FD87:D87E:EB43:edb1:8e4:3588:e546:35ca").GetNetwork() == NET_TOR);
}

BOOST_AUTO_TEST_CASE(netbase_properties)
{
    BOOST_CHECK(ResolveIP("127.0.0.1").IsIPv4());
    BOOST_CHECK(ResolveIP("::FFFF:192.168.1.1").IsIPv4());
    BOOST_CHECK(ResolveIP("::1").IsIPv6());
    BOOST_CHECK(ResolveIP("10.0.0.1").IsRFC1918());
    BOOST_CHECK(ResolveIP("192.168.1.1").IsRFC1918());
    BOOST_CHECK(ResolveIP("172.31.255.255").IsRFC1918());
    BOOST_CHECK(ResolveIP("2001:0DB8::").IsRFC3849());
    BOOST_CHECK(ResolveIP("169.254.1.1").IsRFC3927());
    BOOST_CHECK(ResolveIP("2002::1").IsRFC3964());
    BOOST_CHECK(ResolveIP("FC00::").IsRFC4193());
    BOOST_CHECK(ResolveIP("2001::2").IsRFC4380());
    BOOST_CHECK(ResolveIP("2001:10::").IsRFC4843());
    BOOST_CHECK(ResolveIP("FE80::").IsRFC4862());
    BOOST_CHECK(ResolveIP("64:FF9B::").IsRFC6052());
    BOOST_CHECK(ResolveIP("FD87:D87E:EB43:edb1:8e4:3588:e546:35ca").IsTor());
    BOOST_CHECK(ResolveIP("127.0.0.1").IsLocal());
    BOOST_CHECK(ResolveIP("::1").IsLocal());
    BOOST_CHECK(ResolveIP("8.8.8.8").IsRoutable());
    BOOST_CHECK(ResolveIP("2001::1").IsRoutable());
    BOOST_CHECK(ResolveIP("127.0.0.1").IsValid());
}

bool static TestSplitHost(std::string test, std::string host, int port)
{
    std::string hostOut;
    int portOut = -1;
    SplitHostPort(test, portOut, hostOut);
    return hostOut == host && port == portOut;
}

BOOST_AUTO_TEST_CASE(netbase_splithost)
{
    BOOST_CHECK(TestSplitHost("www.bitcoin.org", "www.bitcoin.org", -1));
    BOOST_CHECK(TestSplitHost("[www.bitcoin.org]", "www.bitcoin.org", -1));
    BOOST_CHECK(TestSplitHost("www.bitcoin.org:80", "www.bitcoin.org", 80));
    BOOST_CHECK(TestSplitHost("[www.bitcoin.org]:80", "www.bitcoin.org", 80));
    BOOST_CHECK(TestSplitHost("127.0.0.1", "127.0.0.1", -1));
    BOOST_CHECK(TestSplitHost("127.0.0.1:27999", "127.0.0.1", __PORT_MAINNET__));
    BOOST_CHECK(TestSplitHost("[127.0.0.1]", "127.0.0.1", -1));
    BOOST_CHECK(TestSplitHost("[127.0.0.1]:27999", "127.0.0.1", __PORT_MAINNET__));
    BOOST_CHECK(TestSplitHost("::ffff:127.0.0.1", "::ffff:127.0.0.1", -1));
    BOOST_CHECK(TestSplitHost("[::ffff:127.0.0.1]:27999", "::ffff:127.0.0.1", __PORT_MAINNET__));
    BOOST_CHECK(TestSplitHost("[::]:27999", "::", __PORT_MAINNET__));
    BOOST_CHECK(TestSplitHost("::27999", "::27999", -1));
    BOOST_CHECK(TestSplitHost(":27999", "", __PORT_MAINNET__));
    BOOST_CHECK(TestSplitHost("[]:27999", "", __PORT_MAINNET__));
    BOOST_CHECK(TestSplitHost("", "", -1));
}

bool static TestParse(std::string src, std::string canon)
{
    CService addr(LookupNumeric(src.c_str(), 65535));
    return canon == addr.ToString();
}

BOOST_AUTO_TEST_CASE(netbase_lookupnumeric)
{
    BOOST_CHECK(TestParse("127.0.0.1", "127.0.0.1:65535"));
    BOOST_CHECK(TestParse("127.0.0.1:27999", "127.0.0.1:27999"));
    BOOST_CHECK(TestParse("::ffff:127.0.0.1", "127.0.0.1:65535"));
    BOOST_CHECK(TestParse("::", "[::]:65535"));
    BOOST_CHECK(TestParse("[::]:27999", "[::]:27999"));
    BOOST_CHECK(TestParse("[127.0.0.1]", "127.0.0.1:65535"));
    BOOST_CHECK(TestParse(":::", "[::]:0"));
}

BOOST_AUTO_TEST_CASE(onioncat_test)
{
    // values from https://web.archive.org/web/20121122003543/http://www.cypherpunk.at/onioncat/wiki/OnionCat
    CNetAddr addr1(ResolveIP("5wyqrzbvrdsumnok.onion"));
    CNetAddr addr2(ResolveIP("FD87:D87E:EB43:edb1:8e4:3588:e546:35ca"));
    BOOST_CHECK(addr1 == addr2);
    BOOST_CHECK(addr1.IsTor());
    BOOST_CHECK(addr1.ToStringIP() == "5wyqrzbvrdsumnok.onion");
    BOOST_CHECK(addr1.IsRoutable());
}

BOOST_AUTO_TEST_CASE(subnet_test)
{

    BOOST_CHECK(ResolveSubNet("1.2.3.0/24") == ResolveSubNet("1.2.3.0/255.255.255.0"));
    BOOST_CHECK(ResolveSubNet("1.2.3.0/24") != ResolveSubNet("1.2.4.0/255.255.255.0"));
    BOOST_CHECK(ResolveSubNet("1.2.3.0/24").Match(ResolveIP("1.2.3.4")));
    BOOST_CHECK(!ResolveSubNet("1.2.2.0/24").Match(ResolveIP("1.2.3.4")));
    BOOST_CHECK(ResolveSubNet("1.2.3.4").Match(ResolveIP("1.2.3.4")));
    BOOST_CHECK(ResolveSubNet("1.2.3.4/32").Match(ResolveIP("1.2.3.4")));
    BOOST_CHECK(!ResolveSubNet("1.2.3.4").Match(ResolveIP("5.6.7.8")));
    BOOST_CHECK(!ResolveSubNet("1.2.3.4/32").Match(ResolveIP("5.6.7.8")));
    BOOST_CHECK(ResolveSubNet("::ffff:127.0.0.1").Match(ResolveIP("127.0.0.1")));
    BOOST_CHECK(ResolveSubNet("1:2:3:4:5:6:7:8").Match(ResolveIP("1:2:3:4:5:6:7:8")));
    BOOST_CHECK(!ResolveSubNet("1:2:3:4:5:6:7:8").Match(ResolveIP("1:2:3:4:5:6:7:9")));
    BOOST_CHECK(ResolveSubNet("1:2:3:4:5:6:7:0/112").Match(ResolveIP("1:2:3:4:5:6:7:1234")));
    BOOST_CHECK(ResolveSubNet("192.168.0.1/24").Match(ResolveIP("192.168.0.2")));
    BOOST_CHECK(ResolveSubNet("192.168.0.20/29").Match(ResolveIP("192.168.0.18")));
    BOOST_CHECK(ResolveSubNet("1.2.2.1/24").Match(ResolveIP("1.2.2.4")));
    BOOST_CHECK(ResolveSubNet("1.2.2.110/31").Match(ResolveIP("1.2.2.111")));
    BOOST_CHECK(ResolveSubNet("1.2.2.20/26").Match(ResolveIP("1.2.2.63")));
    // All-Matching IPv6 Matches arbitrary IPv4 and IPv6
    BOOST_CHECK(ResolveSubNet("::/0").Match(ResolveIP("1:2:3:4:5:6:7:1234")));
    BOOST_CHECK(ResolveSubNet("::/0").Match(ResolveIP("1.2.3.4")));
    // All-Matching IPv4 does not Match IPv6
    BOOST_CHECK(!ResolveSubNet("0.0.0.0/0").Match(ResolveIP("1:2:3:4:5:6:7:1234")));
    // Invalid subnets Match nothing (not even invalid addresses)
    BOOST_CHECK(!CSubNet().Match(ResolveIP("1.2.3.4")));
    BOOST_CHECK(!ResolveSubNet("").Match(ResolveIP("4.5.6.7")));
    BOOST_CHECK(!ResolveSubNet("bloop").Match(ResolveIP("0.0.0.0")));
    BOOST_CHECK(!ResolveSubNet("bloop").Match(ResolveIP("hab")));
    // Check valid/invalid
    BOOST_CHECK(ResolveSubNet("1.2.3.0/0").IsValid());
    BOOST_CHECK(!ResolveSubNet("1.2.3.0/-1").IsValid());
    BOOST_CHECK(ResolveSubNet("1.2.3.0/32").IsValid());
    BOOST_CHECK(!ResolveSubNet("1.2.3.0/33").IsValid());
    BOOST_CHECK(ResolveSubNet("1:2:3:4:5:6:7:8/0").IsValid());
    BOOST_CHECK(ResolveSubNet("1:2:3:4:5:6:7:8/33").IsValid());
    BOOST_CHECK(!ResolveSubNet("1:2:3:4:5:6:7:8/-1").IsValid());
    BOOST_CHECK(ResolveSubNet("1:2:3:4:5:6:7:8/128").IsValid());
    BOOST_CHECK(!ResolveSubNet("1:2:3:4:5:6:7:8/129").IsValid());
    BOOST_CHECK(!ResolveSubNet("fuzzy").IsValid());

    //CNetAddr constructor test
    BOOST_CHECK(CSubNet(ResolveIP("127.0.0.1")).IsValid());
    BOOST_CHECK(CSubNet(ResolveIP("127.0.0.1")).Match(ResolveIP("127.0.0.1")));
    BOOST_CHECK(!CSubNet(ResolveIP("127.0.0.1")).Match(ResolveIP("127.0.0.2")));
    BOOST_CHECK(CSubNet(ResolveIP("127.0.0.1")).ToString() == "127.0.0.1/32");

    CSubNet subnet = CSubNet(ResolveIP("1.2.3.4"), 32);
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.3.4/32");
    subnet = CSubNet(ResolveIP("1.2.3.4"), 8);
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.0.0.0/8");
    subnet = CSubNet(ResolveIP("1.2.3.4"), 0);
    BOOST_CHECK_EQUAL(subnet.ToString(), "0.0.0.0/0");

    subnet = CSubNet(ResolveIP("1.2.3.4"), ResolveIP("255.255.255.255"));
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.3.4/32");
    subnet = CSubNet(ResolveIP("1.2.3.4"), ResolveIP("255.0.0.0"));
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.0.0.0/8");
    subnet = CSubNet(ResolveIP("1.2.3.4"), ResolveIP("0.0.0.0"));
    BOOST_CHECK_EQUAL(subnet.ToString(), "0.0.0.0/0");

    BOOST_CHECK(CSubNet(ResolveIP("1:2:3:4:5:6:7:8")).IsValid());
    BOOST_CHECK(CSubNet(ResolveIP("1:2:3:4:5:6:7:8")).Match(ResolveIP("1:2:3:4:5:6:7:8")));
    BOOST_CHECK(!CSubNet(ResolveIP("1:2:3:4:5:6:7:8")).Match(ResolveIP("1:2:3:4:5:6:7:9")));
    BOOST_CHECK(CSubNet(ResolveIP("1:2:3:4:5:6:7:8")).ToString() == "1:2:3:4:5:6:7:8/128");

    subnet = ResolveSubNet("1.2.3.4/255.255.255.255");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.3.4/32");
    subnet = ResolveSubNet("1.2.3.4/255.255.255.254");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.3.4/31");
    subnet = ResolveSubNet("1.2.3.4/255.255.255.252");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.3.4/30");
    subnet = ResolveSubNet("1.2.3.4/255.255.255.248");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.3.0/29");
    subnet = ResolveSubNet("1.2.3.4/255.255.255.240");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.3.0/28");
    subnet = ResolveSubNet("1.2.3.4/255.255.255.224");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.3.0/27");
    subnet = ResolveSubNet("1.2.3.4/255.255.255.192");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.3.0/26");
    subnet = ResolveSubNet("1.2.3.4/255.255.255.128");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.3.0/25");
    subnet = ResolveSubNet("1.2.3.4/255.255.255.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.3.0/24");
    subnet = ResolveSubNet("1.2.3.4/255.255.254.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.2.0/23");
    subnet = ResolveSubNet("1.2.3.4/255.255.252.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.0.0/22");
    subnet = ResolveSubNet("1.2.3.4/255.255.248.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.0.0/21");
    subnet = ResolveSubNet("1.2.3.4/255.255.240.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.0.0/20");
    subnet = ResolveSubNet("1.2.3.4/255.255.224.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.0.0/19");
    subnet = ResolveSubNet("1.2.3.4/255.255.192.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.0.0/18");
    subnet = ResolveSubNet("1.2.3.4/255.255.128.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.0.0/17");
    subnet = ResolveSubNet("1.2.3.4/255.255.0.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.0.0/16");
    subnet = ResolveSubNet("1.2.3.4/255.254.0.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.0.0/15");
    subnet = ResolveSubNet("1.2.3.4/255.252.0.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.0.0.0/14");
    subnet = ResolveSubNet("1.2.3.4/255.248.0.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.0.0.0/13");
    subnet = ResolveSubNet("1.2.3.4/255.240.0.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.0.0.0/12");
    subnet = ResolveSubNet("1.2.3.4/255.224.0.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.0.0.0/11");
    subnet = ResolveSubNet("1.2.3.4/255.192.0.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.0.0.0/10");
    subnet = ResolveSubNet("1.2.3.4/255.128.0.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.0.0.0/9");
    subnet = ResolveSubNet("1.2.3.4/255.0.0.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.0.0.0/8");
    subnet = ResolveSubNet("1.2.3.4/254.0.0.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "0.0.0.0/7");
    subnet = ResolveSubNet("1.2.3.4/252.0.0.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "0.0.0.0/6");
    subnet = ResolveSubNet("1.2.3.4/248.0.0.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "0.0.0.0/5");
    subnet = ResolveSubNet("1.2.3.4/240.0.0.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "0.0.0.0/4");
    subnet = ResolveSubNet("1.2.3.4/224.0.0.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "0.0.0.0/3");
    subnet = ResolveSubNet("1.2.3.4/192.0.0.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "0.0.0.0/2");
    subnet = ResolveSubNet("1.2.3.4/128.0.0.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "0.0.0.0/1");
    subnet = ResolveSubNet("1.2.3.4/0.0.0.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "0.0.0.0/0");

    subnet = ResolveSubNet("1:2:3:4:5:6:7:8/ffff:ffff:ffff:ffff:ffff:ffff:ffff:ffff");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1:2:3:4:5:6:7:8/128");
    subnet = ResolveSubNet("1:2:3:4:5:6:7:8/ffff:0000:0000:0000:0000:0000:0000:0000");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1::/16");
    subnet = ResolveSubNet("1:2:3:4:5:6:7:8/0000:0000:0000:0000:0000:0000:0000:0000");
    BOOST_CHECK_EQUAL(subnet.ToString(), "::/0");
    subnet = ResolveSubNet("1.2.3.4/255.255.232.0");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1.2.0.0/255.255.232.0");
    subnet = ResolveSubNet("1:2:3:4:5:6:7:8/ffff:ffff:ffff:fffe:ffff:ffff:ffff:ff0f");
    BOOST_CHECK_EQUAL(subnet.ToString(), "1:2:3:4:5:6:7:8/ffff:ffff:ffff:fffe:ffff:ffff:ffff:ff0f");
}

BOOST_AUTO_TEST_CASE(validate_test)
{
    std::list<std::string> validIPv4 = {"11.12.13.14", "50.168.168.150", "72.31.250.250"};
    std::list<std::string> validIPv6 = {"1111:2222:3333:4444:5555:6666::8888", "2001:0002:6c::430", "2002:cb0a:3cdd:1::1"};
    std::list<std::string> validTor = {"5wyqrzbvrdsumnok.onion", "FD87:D87E:EB43:edb1:8e4:3588:e546:35ca"};

    for (const std::string& ipStr : validIPv4)
        BOOST_CHECK_MESSAGE(validateMasternodeIP(ipStr), ipStr);
    for (const std::string& ipStr : validIPv6)
        BOOST_CHECK_MESSAGE(validateMasternodeIP(ipStr), ipStr);
    for (const std::string& ipStr : validTor)
        BOOST_CHECK_MESSAGE(validateMasternodeIP(ipStr), ipStr);

    std::list<std::string> invalidIPv4 = {"11.12.13.14.15", "11.12.13.330", "30.168.1.255.1", "255.255.255.255", "10.0.0.1", "172.16.0.1", "192.168.1.1"};
    std::list<std::string> invalidIPv6 = {"1111:2222:3333:4444:5555:6666:7777:8888:9999", "2002:cb0a:3cdd::1::1", "1111:2222:3333:::5555:6666:7777:8888"};
    std::list<std::string> invalidTor = {"5wyqrzbvrdsumnok.noonion"};

    for (const std::string& ipStr : invalidIPv4)
        BOOST_CHECK_MESSAGE(!validateMasternodeIP(ipStr), ipStr);
    for (const std::string& ipStr : invalidIPv6)
        BOOST_CHECK_MESSAGE(!validateMasternodeIP(ipStr), ipStr);
    for (const std::string& ipStr : invalidTor)
        BOOST_CHECK_MESSAGE(!validateMasternodeIP(ipStr), ipStr);

    BOOST_CHECK(!ResolveIP("10.0.0.1").IsRoutable());
    BOOST_CHECK(!ResolveIP("172.16.0.1").IsRoutable());
    BOOST_CHECK(!ResolveIP("192.168.1.1").IsRoutable());
    BOOST_CHECK(ResolveIP("172.15.0.1").IsRoutable());
}

BOOST_AUTO_TEST_CASE(netbase_getgroup)
{
    BOOST_CHECK(ResolveIP("127.0.0.1").GetGroup() == boost::assign::list_of(0)); // Local -> !Routable()
    BOOST_CHECK(ResolveIP("257.0.0.1").GetGroup() == boost::assign::list_of(0)); // !Valid -> !Routable()
    BOOST_CHECK(ResolveIP("10.0.0.1").GetGroup() == boost::assign::list_of(0)); // RFC1918 -> !Routable()
    BOOST_CHECK(ResolveIP("169.254.1.1").GetGroup() == boost::assign::list_of(0)); // RFC3927 -> !Routable()
    BOOST_CHECK(ResolveIP("1.2.3.4").GetGroup() == boost::assign::list_of((unsigned char)NET_IPV4)(1)(2)); // IPv4
    BOOST_CHECK(ResolveIP("::FFFF:0:102:304").GetGroup() == boost::assign::list_of((unsigned char)NET_IPV4)(1)(2)); // RFC6145
    BOOST_CHECK(ResolveIP("64:FF9B::102:304").GetGroup() == boost::assign::list_of((unsigned char)NET_IPV4)(1)(2)); // RFC6052
    BOOST_CHECK(ResolveIP("2002:102:304:9999:9999:9999:9999:9999").GetGroup() == boost::assign::list_of((unsigned char)NET_IPV4)(1)(2)); // RFC3964
    BOOST_CHECK(ResolveIP("2001:0:9999:9999:9999:9999:FEFD:FCFB").GetGroup() == boost::assign::list_of((unsigned char)NET_IPV4)(1)(2)); // RFC4380
    BOOST_CHECK(ResolveIP("FD87:D87E:EB43:edb1:8e4:3588:e546:35ca").GetGroup() == boost::assign::list_of((unsigned char)NET_TOR)(239)); // Tor
    BOOST_CHECK(ResolveIP("2001:470:abcd:9999:9999:9999:9999:9999").GetGroup() == boost::assign::list_of((unsigned char)NET_IPV6)(32)(1)(4)(112)(175)); //he.net
    BOOST_CHECK(ResolveIP("2001:2001:9999:9999:9999:9999:9999:9999").GetGroup() == boost::assign::list_of((unsigned char)NET_IPV6)(32)(1)(32)(1)); //IPv6
}

BOOST_AUTO_TEST_CASE(bip155_addrv2_and_overlay_networks)
{
    // 1. Tor v3 (56-char base32 + .onion with SHA3-256 checksum)
    const std::string onionV3 = "aebagbafaydqqcikbmga2dqpcaireeyuculbogazdinryhi6d4qcmeqd.onion";
    CNetAddr torV3;
    BOOST_CHECK(torV3.SetSpecial(onionV3));
    BOOST_CHECK(torV3.IsValid());
    BOOST_CHECK(torV3.IsRoutable());
    BOOST_CHECK(torV3.IsTor());
    BOOST_CHECK(torV3.IsTorV3());
    BOOST_CHECK(!torV3.IsTorV2());
    BOOST_CHECK(!torV3.IsAddrV1Compatible());
    BOOST_CHECK_EQUAL(torV3.ToStringIP(), onionV3);
    BOOST_CHECK(torV3.GetGroup() == boost::assign::list_of((unsigned char)NET_TOR)(0x0F));

    CNetAddr badTor;
    BOOST_CHECK(!badTor.SetSpecial("aebagbafaydqqcikbmga2dqpcaireeyuculbogazdinryhi6d4qcmeqe.onion"));
    BOOST_CHECK(!badTor.SetSpecial("notvalidtor.onion"));

    // Also verify SetRaw(NET_TOR, 32-byte key) matches SetSpecial
    const uint8_t torPub[32] = {
        0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08,
        0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10,
        0x11, 0x12, 0x13, 0x14, 0x15, 0x16, 0x17, 0x18,
        0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x20
    };
    CNetAddr torRaw;
    torRaw.SetRaw(NET_TOR, torPub);
    BOOST_CHECK(torRaw == torV3);

    // 2. I2P (52-char base32 + .b32.i2p)
    const std::string i2pHost = "vkvkvkvkvkvkvkvkvkvkvkvkvkvkvkvkvkvkvkvkvkvkvkvkvkva.b32.i2p";
    CNetAddr i2p;
    BOOST_CHECK(i2p.SetSpecial(i2pHost));
    BOOST_CHECK(i2p.IsValid());
    BOOST_CHECK(i2p.IsI2P());
    BOOST_CHECK(!i2p.IsAddrV1Compatible());
    BOOST_CHECK_EQUAL(i2p.ToStringIP(), i2pHost);
    BOOST_CHECK(i2p.GetGroup() == boost::assign::list_of((unsigned char)NET_I2P)(0xAF));
    BOOST_CHECK(!badTor.SetSpecial("tooshort.b32.i2p"));

    // 3. CJDNS (fc00::/8)
    const uint8_t cjdnsRaw[16] = {0xFC, 0x01, 0x02, 0x03, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01};
    CNetAddr cjdns;
    cjdns.SetRaw(NET_CJDNS, cjdnsRaw);
    BOOST_CHECK(cjdns.IsValid());
    BOOST_CHECK(cjdns.IsCJDNS());
    BOOST_CHECK(!cjdns.IsAddrV1Compatible());
    BOOST_CHECK(cjdns.GetGroup() == boost::assign::list_of((unsigned char)NET_CJDNS)(0xFC)(0x01));

    // 4. Default ADDRv1 serialization invariance (18 bytes for CService)
    CService ipv4Svc(ResolveIP("1.2.3.4"), 27999);
    CDataStream ssV1(SER_NETWORK, PROTOCOL_VERSION);
    ssV1 << ipv4Svc;
    BOOST_CHECK_EQUAL(ssV1.size(), 18U);

    // 5. ADDRV2_FORMAT CAddress roundtrip across Tor v3, I2P, CJDNS, IPv4
    for (const CNetAddr& net : {torV3, i2p, cjdns, ResolveIP("1.2.3.4")}) {
        CAddress addrIn(CService(net, 27999), NODE_NETWORK);
        addrIn.nTime = 1700000000;
        CDataStream ss(SER_NETWORK, PROTOCOL_VERSION | ADDRV2_FORMAT);
        ss << addrIn;
        CAddress addrOut;
        ss >> addrOut;
        BOOST_CHECK(addrOut == addrIn);
        BOOST_CHECK_EQUAL(addrOut.GetPort(), 27999);
        BOOST_CHECK_EQUAL(addrOut.nServices, NODE_NETWORK);
        BOOST_CHECK_EQUAL(addrOut.nTime, 1700000000U);
        BOOST_CHECK(addrOut.GetKey() == addrIn.GetKey());
    }

    // 6. Unknown BIP-155 network ID (<= 512 bytes) is ignored without throwing
    {
        CDataStream ss(SER_NETWORK, PROTOCOL_VERSION | ADDRV2_FORMAT);
        ss << uint8_t(0x7F);
        WriteCompactSize(ss, 16);
        std::vector<uint8_t> payload(16, 0x42);
        ss.write(reinterpret_cast<const char*>(payload.data()), payload.size());
        CNetAddr parsed;
        parsed.SetRaw(NET_CJDNS, cjdnsRaw);
        ss >> parsed;
        BOOST_CHECK(!parsed.IsValid());
    }

    // 7. Oversized BIP-155 payload (> 512 bytes) and wrong known-network length must throw
    {
        CDataStream ssOver(SER_NETWORK, PROTOCOL_VERSION | ADDRV2_FORMAT);
        ssOver << uint8_t(0x7F);
        WriteCompactSize(ssOver, 513);
        std::vector<uint8_t> payload(513, 0x11);
        ssOver.write(reinterpret_cast<const char*>(payload.data()), payload.size());
        CNetAddr parsed;
        BOOST_CHECK_THROW(ssOver >> parsed, std::ios_base::failure);
    }
    {
        CDataStream ssWrongLen(SER_NETWORK, PROTOCOL_VERSION | ADDRV2_FORMAT);
        ssWrongLen << uint8_t(BIP155_NET_TORV3);
        WriteCompactSize(ssWrongLen, 31);
        std::vector<uint8_t> payload(31, 0x22);
        ssWrongLen.write(reinterpret_cast<const char*>(payload.data()), payload.size());
        CNetAddr parsed;
        BOOST_CHECK_THROW(ssWrongLen >> parsed, std::ios_base::failure);
    }

    // 8. IPv4-mapped IPv6 under BIP155_NET_IPV6 must be ignored (!IsValid)
    {
        CDataStream ssMapped(SER_NETWORK, PROTOCOL_VERSION | ADDRV2_FORMAT);
        ssMapped << uint8_t(BIP155_NET_IPV6);
        WriteCompactSize(ssMapped, 16);
        const uint8_t v4mapped[16] = {0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0xFF, 0xFF, 1, 2, 3, 4};
        ssMapped.write(reinterpret_cast<const char*>(v4mapped), 16);
        CNetAddr parsed;
        ssMapped >> parsed;
        BOOST_CHECK(!parsed.IsValid());
    }
}

BOOST_AUTO_TEST_CASE(bandb_addrv2_legacy_fallback_and_truncated_files)
{
    struct DatadirGuard {
        fs::path tempDir;
        bool hadDatadir{false};
        std::string prevDatadir;
        DatadirGuard()
        {
            hadDatadir = mapArgs.count("-datadir") > 0;
            if (hadDatadir) {
                prevDatadir = mapArgs["-datadir"];
            }
            tempDir = GetTempPath() / strprintf("test_bandb_%lu_%u", (unsigned long)GetTime(), (unsigned)InsecureRandRange(100000));
            fs::create_directories(tempDir);
            mapArgs["-datadir"] = tempDir.string();
            ClearDatadirCache();
        }
        ~DatadirGuard()
        {
            if (hadDatadir) {
                mapArgs["-datadir"] = prevDatadir;
            } else {
                mapArgs.erase("-datadir");
            }
            ClearDatadirCache();
            boost::system::error_code ec;
            fs::remove_all(tempDir, ec);
        }
    } guard;

    const fs::path banPath = GetDataDir() / "banlist.dat";
    const fs::path peersPath = GetDataDir() / "peers.dat";

    // 1. Tor v3, I2P, CJDNS, IPv4, and IPv6 bans must survive CBanDB Write/Read roundtrip
    banmap_t toSave;
    CNetAddr torV3, i2pAddr, cjdnsAddr;
    BOOST_REQUIRE(torV3.SetSpecial("aebagbafaydqqcikbmga2dqpcaireeyuculbogazdinryhi6d4qcmeqd.onion"));
    const uint8_t i2pRaw[32] = {
        0x11, 0x22, 0x33, 0x44, 0x55, 0x66, 0x77, 0x88,
        0x99, 0xaa, 0xbb, 0xcc, 0xdd, 0xee, 0xff, 0x01,
        0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09,
        0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x12
    };
    i2pAddr.SetRaw(NET_I2P, i2pRaw);
    BOOST_REQUIRE(i2pAddr.IsValid());
    const uint8_t cjdnsRaw[16] = {0xfc, 0x12, 0x34, 0x56, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0x01};
    cjdnsAddr.SetRaw(NET_CJDNS, cjdnsRaw);
    BOOST_REQUIRE(cjdnsAddr.IsValid());

    CBanEntry entry(1700000000);
    entry.nBanUntil = 1700086400;
    entry.banReason = BanReasonNodeMisbehaving;

    toSave.emplace(CSubNet(torV3), entry);
    toSave.emplace(CSubNet(i2pAddr), entry);
    toSave.emplace(CSubNet(cjdnsAddr), entry);
    toSave.emplace(ResolveSubNet("8.8.8.0/24"), entry);
    toSave.emplace(ResolveSubNet("2001:db8::/32"), entry);

    {
        CBanDB db;
        BOOST_REQUIRE(db.Write(toSave));
    }
    {
        CBanDB db;
        banmap_t loaded;
        BOOST_REQUIRE(db.Read(loaded));
        BOOST_CHECK_EQUAL(loaded.size(), toSave.size());
        BOOST_CHECK(loaded.count(CSubNet(torV3)) == 1);
        BOOST_CHECK(loaded.count(CSubNet(i2pAddr)) == 1);
        BOOST_CHECK(loaded.count(CSubNet(cjdnsAddr)) == 1);
        BOOST_CHECK(loaded.count(ResolveSubNet("8.8.8.0/24")) == 1);
        BOOST_CHECK(loaded.count(ResolveSubNet("2001:db8::/32")) == 1);
    }

    // 2. Legacy v1 banlist.dat (without BNV2 magic / ADDRV2_FORMAT) must still load
    {
        banmap_t legacyBans;
        legacyBans.emplace(ResolveSubNet("8.8.4.4"), entry);
        legacyBans.emplace(ResolveSubNet("2001:db8:1::/48"), entry);
        CDataStream ssLegacy(SER_DISK, CLIENT_VERSION);
        ssLegacy << FLATDATA(Params().MessageStart());
        ssLegacy << legacyBans;
        const uint256 csum = Hash(ssLegacy.begin(), ssLegacy.end());
        ssLegacy << csum;

        FILE* f = fsbridge::fopen(banPath, "wb");
        BOOST_REQUIRE(f != nullptr);
        const std::string bytes = ssLegacy.str();
        BOOST_REQUIRE_EQUAL(fwrite(bytes.data(), 1, bytes.size(), f), bytes.size());
        fclose(f);

        CBanDB db;
        banmap_t loadedLegacy;
        BOOST_REQUIRE(db.Read(loadedLegacy));
        BOOST_CHECK_EQUAL(loadedLegacy.size(), 2U);
        BOOST_CHECK(loadedLegacy.count(ResolveSubNet("8.8.4.4")) == 1);
        BOOST_CHECK(loadedLegacy.count(ResolveSubNet("2001:db8:1::/48")) == 1);
    }

    // 3. Truncated (< 32-byte) peers.dat and banlist.dat must return false cleanly without std::bad_alloc
    for (size_t truncLen : {size_t(0), size_t(1), size_t(15), size_t(31)}) {
        const std::vector<unsigned char> junk(truncLen, 0xAB);
        {
            FILE* f = fsbridge::fopen(peersPath, "wb");
            BOOST_REQUIRE(f != nullptr);
            if (truncLen > 0) {
                BOOST_REQUIRE_EQUAL(fwrite(junk.data(), 1, truncLen, f), truncLen);
            }
            fclose(f);
            CAddrDB addrDb;
            CAddrMan am;
            BOOST_CHECK(!addrDb.Read(am));
            BOOST_CHECK_EQUAL(am.size(), 0U);
        }
        {
            FILE* f = fsbridge::fopen(banPath, "wb");
            BOOST_REQUIRE(f != nullptr);
            if (truncLen > 0) {
                BOOST_REQUIRE_EQUAL(fwrite(junk.data(), 1, truncLen, f), truncLen);
            }
            fclose(f);
            CBanDB banDb;
            banmap_t loaded;
            BOOST_CHECK(!banDb.Read(loaded));
            BOOST_CHECK(loaded.empty());
        }
    }

    fs::remove(banPath);
    fs::remove(peersPath);
}

BOOST_AUTO_TEST_SUITE_END()
