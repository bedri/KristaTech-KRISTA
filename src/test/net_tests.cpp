// Copyright (c) 2012-2016 The Bitcoin Core developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "adam.h"
#include "addrdb.h"
#include "addrman.h"
#include "chainparams.h"
#include "crypto/bls.h"
#include "hash.h"
#include "keystore.h"
#include "llmq_messages.h"
#include "main.h"
#include "net.h"
#include "net_processing.h"
#include "netbase.h"
#include "netmessagemaker.h"
#include "policy/packages.h"
#include "policy/policy.h"
#include "protocol.h"
#include "script/sign.h"
#include "serialize.h"
#include "streams.h"
#include "txmempool.h"
#include "txorphanage.h"
#include "version.h"

#include "test/test_kristatech.h"

#include <algorithm>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

#include <boost/test/unit_test.hpp>

class CAddrManSerializationMock : public CAddrMan
{
public:
    virtual void Serialize(CDataStream::CBaseDataStream& s) const = 0;

    //! Ensure that bucket placement is always the same for testing purposes.
    void MakeDeterministic()
    {
        nKey.SetNull();
        SeedInsecureRand(true);
    }
};

class CAddrManUncorrupted : public CAddrManSerializationMock
{
public:
    void Serialize(CDataStream::CBaseDataStream& s) const
    {
        CAddrMan::Serialize(s);
    }
};

class CAddrManCorrupted : public CAddrManSerializationMock
{
public:
    void Serialize(CDataStream::CBaseDataStream& s) const
    {
        // Produces corrupt output that claims addrman has 20 addrs when it only has one addr.
        unsigned char nVersion = 1;
        s << nVersion;
        s << ((unsigned char)32);
        s << nKey;
        s << 10; // nNew
        s << 10; // nTried

        int nUBuckets = ADDRMAN_NEW_BUCKET_COUNT ^ (1 << 30);
        s << nUBuckets;

        CService serv;
        Lookup("252.1.1.1", serv, 7777, false);
        CAddress addr = CAddress(serv, NODE_NONE);
        CNetAddr resolved;
        LookupHost("252.2.2.2", resolved, false);
        CAddrInfo info = CAddrInfo(addr, resolved);
        s << info;
    }
};

CDataStream AddrmanToStream(CAddrManSerializationMock& addrman)
{
    CDataStream ssPeersIn(SER_DISK, CLIENT_VERSION);
    ssPeersIn << FLATDATA(Params().MessageStart());
    ssPeersIn << addrman;
    std::string str = ssPeersIn.str();
    std::vector<unsigned char> vchData(str.begin(), str.end());
    return CDataStream(vchData, SER_DISK, CLIENT_VERSION);
}

BOOST_FIXTURE_TEST_SUITE(net_tests, BasicTestingSetup)

BOOST_AUTO_TEST_CASE(caddrdb_read)
{
    CAddrManUncorrupted addrmanUncorrupted;
    addrmanUncorrupted.MakeDeterministic();

    CService addr1, addr2, addr3;
    Lookup("250.7.1.1", addr1, 8333, false);
    Lookup("250.7.2.2", addr2, 9999, false);
    Lookup("250.7.3.3", addr3, 9999, false);

    // Add three addresses to new table.
    CService source;
    Lookup("252.5.1.1", source, 8333, false);
    addrmanUncorrupted.Add(CAddress(addr1, NODE_NONE), source);
    addrmanUncorrupted.Add(CAddress(addr2, NODE_NONE), source);
    addrmanUncorrupted.Add(CAddress(addr3, NODE_NONE), source);

    // Test that the de-serialization does not throw an exception.
    CDataStream ssPeers1 = AddrmanToStream(addrmanUncorrupted);
    bool exceptionThrown = false;
    CAddrMan addrman1;

    BOOST_CHECK(addrman1.size() == 0);
    try {
        unsigned char pchMsgTmp[4];
        ssPeers1 >> FLATDATA(pchMsgTmp);
        ssPeers1 >> addrman1;
    } catch (const std::exception& e) {
        exceptionThrown = true;
    }

    BOOST_CHECK(addrman1.size() == 3);
    BOOST_CHECK(exceptionThrown == false);

    // Test that CAddrDB::Read creates an addrman with the correct number of addrs.
    CDataStream ssPeers2 = AddrmanToStream(addrmanUncorrupted);

    CAddrMan addrman2;
    CAddrDB adb;
    BOOST_CHECK(addrman2.size() == 0);
    adb.Read(addrman2, ssPeers2);
    BOOST_CHECK(addrman2.size() == 3);
}


BOOST_AUTO_TEST_CASE(caddrdb_read_corrupted)
{
    CAddrManCorrupted addrmanCorrupted;
    addrmanCorrupted.MakeDeterministic();

    // Test that the de-serialization of corrupted addrman throws an exception.
    CDataStream ssPeers1 = AddrmanToStream(addrmanCorrupted);
    bool exceptionThrown = false;
    CAddrMan addrman1;
    BOOST_CHECK(addrman1.size() == 0);
    try {
        unsigned char pchMsgTmp[4];
        ssPeers1 >> FLATDATA(pchMsgTmp);
        ssPeers1 >> addrman1;
    } catch (const std::exception& e) {
        exceptionThrown = true;
    }
    // Even through de-serialization failed addrman is not left in a clean state.
    BOOST_CHECK(addrman1.size() == 1);
    BOOST_CHECK(exceptionThrown);

    // Test that CAddrDB::Read leaves addrman in a clean state if de-serialization fails.
    CDataStream ssPeers2 = AddrmanToStream(addrmanCorrupted);

    CAddrMan addrman2;
    CAddrDB adb;
    BOOST_CHECK(addrman2.size() == 0);
    adb.Read(addrman2, ssPeers2);
    BOOST_CHECK(addrman2.size() == 0);
}

BOOST_AUTO_TEST_CASE(cnode_simple_test)
{
    SOCKET hSocket = INVALID_SOCKET;
    NodeId id = 0;
    int height = 0;

    in_addr ipv4Addr;
    ipv4Addr.s_addr = 0xa0b0c001;

    CAddress addr = CAddress(CService(ipv4Addr, 7777), NODE_NETWORK);
    std::string pszDest = "";
    bool fInboundIn = false;

    // Test that fFeeler is false by default.
    CNode* pnode1 = new CNode(id++, NODE_NETWORK, height, hSocket, addr, 0, 0, pszDest, fInboundIn);
    BOOST_CHECK(pnode1->fInbound == false);
    BOOST_CHECK(pnode1->fFeeler == false);

    fInboundIn = true;
    CNode* pnode2 = new CNode(id++, NODE_NETWORK, height, hSocket, addr, 1, 1, pszDest, fInboundIn);
    BOOST_CHECK(pnode2->fInbound == true);
    BOOST_CHECK(pnode2->fFeeler == false);
}

BOOST_AUTO_TEST_CASE(c1_h9_m9_net_hardening_regression)
{
    // H-9: Default receive buffer must accommodate >5 MB messages (16 MB default)
    BOOST_CHECK_GE(DEFAULT_MAXRECEIVEBUFFER, 16000U);

    // M-9: CInv::IsMasterNodeType must exclude MSG_CMPCT_BLOCK while matching masternode types
    BOOST_CHECK(!CInv(MSG_CMPCT_BLOCK, uint256()).IsMasterNodeType());
    BOOST_CHECK(!CInv(MSG_TX, uint256()).IsMasterNodeType());
    BOOST_CHECK(!CInv(MSG_BLOCK, uint256()).IsMasterNodeType());
    BOOST_CHECK(CInv(MSG_DSTX, uint256()).IsMasterNodeType());
    BOOST_CHECK(!CInv(MSG_SHMN_OFFER, uint256()).IsMasterNodeType());
    BOOST_CHECK(CInv(MSG_SHMN_OFFER, uint256()).IsKnownType());
    BOOST_CHECK_EQUAL(std::string(CInv(MSG_SHMN_OFFER, uint256()).GetCommand()), std::string(NetMsgType::SHMNOFFER));
    BOOST_CHECK_EQUAL(CInv(NetMsgType::SHMNOFFER, uint256()).type, static_cast<int>(MSG_SHMN_OFFER));
    BOOST_CHECK(!CInv(MSG_SHMN_JOIN, uint256()).IsMasterNodeType());
    BOOST_CHECK(CInv(MSG_SHMN_JOIN, uint256()).IsKnownType());
    BOOST_CHECK_EQUAL(std::string(CInv(MSG_SHMN_JOIN, uint256()).GetCommand()), std::string(NetMsgType::SHMNJOIN));
    BOOST_CHECK_EQUAL(CInv(NetMsgType::SHMNJOIN, uint256()).type, static_cast<int>(MSG_SHMN_JOIN));
    BOOST_CHECK(!CInv(MSG_SHMN_OFFER_CANCEL, uint256()).IsMasterNodeType());
    BOOST_CHECK(CInv(MSG_SHMN_OFFER_CANCEL, uint256()).IsKnownType());
    BOOST_CHECK_EQUAL(std::string(CInv(MSG_SHMN_OFFER_CANCEL, uint256()).GetCommand()), std::string(NetMsgType::SHMNOFFERCANCEL));
    BOOST_CHECK_EQUAL(CInv(NetMsgType::SHMNOFFERCANCEL, uint256()).type, static_cast<int>(MSG_SHMN_OFFER_CANCEL));
    const std::vector<std::string>& allMsgs = getAllNetMessageTypes();
    BOOST_CHECK(std::find(allMsgs.begin(), allMsgs.end(), std::string(NetMsgType::SHMNOFFER)) != allMsgs.end());
    BOOST_CHECK(std::find(allMsgs.begin(), allMsgs.end(), std::string(NetMsgType::SHMNJOIN)) != allMsgs.end());
    BOOST_CHECK(std::find(allMsgs.begin(), allMsgs.end(), std::string(NetMsgType::SHMNOFFERCANCEL)) != allMsgs.end());
    BOOST_CHECK(!CInv(6, uint256()).IsKnownType());
    BOOST_CHECK(!CInv(6, uint256()).IsMasterNodeType());

    // M-9 & H-9: 12-byte non-NUL command header and chunked 6 MB v1 message over CNode::ReceiveMsgBytes
    std::vector<unsigned char> payload(6 * 1024 * 1024, 0x42);
    CMessageHeader hdr(Params().MessageStart(), "twelvebytes!", static_cast<unsigned int>(payload.size()));
    BOOST_CHECK(std::memchr(hdr.pchCommand, '\0', CMessageHeader::COMMAND_SIZE) == nullptr);
    BOOST_CHECK_EQUAL(hdr.GetCommand(), "twelvebytes!");
    BOOST_CHECK(hdr.IsValid(Params().MessageStart()));

    uint256 hPayload = Hash(payload.begin(), payload.end());
    std::memcpy(hdr.pchChecksum, hPayload.begin(), CMessageHeader::CHECKSUM_SIZE);

    CDataStream wire(SER_NETWORK, PROTOCOL_VERSION);
    wire << hdr;
    wire.write(reinterpret_cast<const char*>(payload.data()), payload.size());
    const std::string wireBytes = wire.str();

    CAddress addr(LookupNumeric("127.0.0.1", 27999), NODE_NETWORK);
    {
        std::unique_ptr<CNode> pnodePre(new CNode(998, NODE_NETWORK, 0, INVALID_SOCKET, addr, 0, 0, "", true));
        pnodePre->fV2AutoDetect = false;
        pnodePre->fV2Transport = false;
        bool completePre = false;
        const unsigned int nPreChunk = static_cast<unsigned int>(std::min<size_t>(65536, wireBytes.size()));
        BOOST_CHECK(!pnodePre->ReceiveMsgBytes(wireBytes.data(), nPreChunk, completePre));
    }

    std::unique_ptr<CNode> pnode(new CNode(999, NODE_NETWORK, 0, INVALID_SOCKET, addr, 0, 0, "", true));
    pnode->fV2AutoDetect = false;
    pnode->fV2Transport = false;
    pnode->fSuccessfullyConnected = true;

    bool complete = false;
    const size_t chunkSz = 65536;
    for (size_t off = 0; off < wireBytes.size(); off += chunkSz) {
        const unsigned int nChunk = static_cast<unsigned int>(std::min(chunkSz, wireBytes.size() - off));
        BOOST_REQUIRE(pnode->ReceiveMsgBytes(wireBytes.data() + off, nChunk, complete));
        if (off + nChunk < wireBytes.size()) {
            BOOST_CHECK(!complete);
        }
    }
    BOOST_CHECK(complete);
    BOOST_CHECK(!pnode->fPauseRecv);
    BOOST_CHECK_GE(pnode->GetTotalRecvSize(), payload.size());
}

BOOST_AUTO_TEST_CASE(poll_selectable_socket_and_loopback_connect)
{
#ifdef USE_POLL
    // Verify poll() removes the legacy 1024 FD_SETSIZE ceiling
    BOOST_CHECK(IsSelectableSocket(static_cast<SOCKET>(FD_SETSIZE + 512)));
#endif

    SOCKET listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    BOOST_REQUIRE(listenSock != INVALID_SOCKET);
    struct SockGuard {
        SOCKET& s;
        explicit SockGuard(SOCKET& sock) : s(sock) {}
        ~SockGuard() {
            if (s != INVALID_SOCKET) CloseSocket(s);
        }
    };
    SOCKET clientSock = INVALID_SOCKET;
    SOCKET acceptedSock = INVALID_SOCKET;
    SockGuard gListen(listenSock), gClient(clientSock), gAccepted(acceptedSock);

    struct sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0; // ephemeral port
    BOOST_REQUIRE_EQUAL(bind(listenSock, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)), 0);
    BOOST_REQUIRE_EQUAL(listen(listenSock, 4), 0);

    socklen_t addrLen = sizeof(addr);
    BOOST_REQUIRE_EQUAL(getsockname(listenSock, reinterpret_cast<struct sockaddr*>(&addr), &addrLen), 0);
    const uint16_t port = ntohs(addr.sin_port);
    BOOST_REQUIRE_GT(port, 0);

    const CService dest(LookupNumeric("127.0.0.1", port));
    BOOST_REQUIRE(ConnectSocket(dest, clientSock, 2000));
    BOOST_REQUIRE(clientSock != INVALID_SOCKET);

    acceptedSock = accept(listenSock, nullptr, nullptr);
    BOOST_REQUIRE(acceptedSock != INVALID_SOCKET);

#ifdef USE_POLL
    pollfd pfdOut;
    pfdOut.fd = static_cast<int>(clientSock);
    pfdOut.events = POLLOUT;
    pfdOut.revents = 0;
    BOOST_CHECK_GT(poll(&pfdOut, 1, 1000), 0);
    BOOST_CHECK((pfdOut.revents & POLLOUT) != 0);
#endif

    const char msg[] = "krista_poll";
    BOOST_CHECK_EQUAL(send(clientSock, msg, sizeof(msg), 0), static_cast<ssize_t>(sizeof(msg)));
#ifdef USE_POLL
    pollfd pfdIn;
    pfdIn.fd = static_cast<int>(acceptedSock);
    pfdIn.events = POLLIN;
    pfdIn.revents = 0;
    BOOST_CHECK_GT(poll(&pfdIn, 1, 1000), 0);
    BOOST_CHECK((pfdIn.revents & POLLIN) != 0);
#endif
    char buf[32] = {};
    BOOST_CHECK_EQUAL(recv(acceptedSock, buf, sizeof(buf), 0), static_cast<ssize_t>(sizeof(msg)));
    BOOST_CHECK_EQUAL(std::memcmp(buf, msg, sizeof(msg)), 0);
}

BOOST_AUTO_TEST_CASE(p2p_limited_vector_and_bls_point_validation)
{
    auto expand512To513 = [](const std::vector<unsigned char>& serialized) {
        std::vector<unsigned char> needle = {0xfd, 0x00, 0x02};
        needle.insert(needle.end(), 512, 0xA5);
        auto it = std::search(serialized.begin(), serialized.end(), needle.begin(), needle.end());
        BOOST_REQUIRE(it != serialized.end());
        std::vector<unsigned char> mutated(serialized.begin(), it);
        mutated.push_back(0xfd);
        mutated.push_back(0x01);
        mutated.push_back(0x02);
        mutated.insert(mutated.end(), 513, 0xA5);
        mutated.insert(mutated.end(), it + needle.size(), serialized.end());
        return mutated;
    };

    // 1. CAdamSolutionMsg::vchSolution is bounded to 512 bytes on deserialization
    {
        CAdamSolutionMsg msg512;
        msg512.vchSolution.assign(512, 0xA5);
        CDataStream ss512(SER_NETWORK, PROTOCOL_VERSION);
        ss512 << msg512;
        const std::vector<unsigned char> raw512(ss512.begin(), ss512.end());

        CDataStream dsDecode512(raw512, SER_NETWORK, PROTOCOL_VERSION);
        CAdamSolutionMsg out512;
        dsDecode512 >> out512;
        BOOST_CHECK_EQUAL(out512.vchSolution.size(), 512U);

        const std::vector<unsigned char> raw513 = expand512To513(raw512);
        CDataStream dsDecode513(raw513, SER_NETWORK, PROTOCOL_VERSION);
        CAdamSolutionMsg out513;
        BOOST_CHECK_THROW(dsDecode513 >> out513, std::ios_base::failure);
    }

    // 2. CQuorumSigShareMsg::vchSig is bounded to 512 bytes on deserialization
    {
        CQuorumSigShareMsg msg512;
        msg512.vchSig.assign(512, 0xA5);
        CDataStream ss512(SER_NETWORK, PROTOCOL_VERSION);
        ss512 << msg512;
        const std::vector<unsigned char> raw512(ss512.begin(), ss512.end());

        CDataStream dsDecode512(raw512, SER_NETWORK, PROTOCOL_VERSION);
        CQuorumSigShareMsg out512;
        dsDecode512 >> out512;
        BOOST_CHECK_EQUAL(out512.vchSig.size(), 512U);

        const std::vector<unsigned char> raw513 = expand512To513(raw512);
        CDataStream dsDecode513(raw513, SER_NETWORK, PROTOCOL_VERSION);
        CQuorumSigShareMsg out513;
        BOOST_CHECK_THROW(dsDecode513 >> out513, std::ios_base::failure);
    }

    // 3. HasExactBLSSignedDataEncoding rejects default/all-zero pubkey & signature points and trailing bytes
    {
        CBLSSignedData zeroSignedData;
        CDataStream dsZero(SER_NETWORK, PROTOCOL_VERSION);
        dsZero << zeroSignedData;
        const std::vector<unsigned char> vchZero(dsZero.begin(), dsZero.end());
        BOOST_CHECK_EQUAL(vchZero.size(), 48U + 96U + 1U);
        BOOST_CHECK(!HasExactBLSSignedDataEncoding(vchZero));

        CBLSSecretKey blsSk;
        blsSk.MakeNewKey();
        BOOST_REQUIRE(blsSk.IsValid());
        std::vector<unsigned char> vchValid;
        BOOST_REQUIRE(SignBLSOperatorOnly(GetRandHash(), blsSk, vchValid));
        BOOST_CHECK(HasExactBLSSignedDataEncoding(vchValid));

        std::vector<unsigned char> vchTrailing = vchValid;
        vchTrailing.push_back(0x00);
        BOOST_CHECK(!HasExactBLSSignedDataEncoding(vchTrailing));
    }
}

BOOST_AUTO_TEST_CASE(half_open_socket_keepalive_and_stall_timeout)
{
    BOOST_CHECK_EQUAL(PING_INTERVAL, 60);
    BOOST_CHECK_EQUAL(PING_TIMEOUT_INTERVAL, 60);
    BOOST_CHECK_EQUAL(TIMEOUT_INTERVAL, 20 * 60);

    const int64_t now = 1796370000;
    const int64_t nowUsec = now * 1000000;
    std::string reason;

    // 1. Healthy peer with recent traffic & active ping: never stalled
    BOOST_CHECK(!IsPeerPingOrSendStalled(now, nowUsec, now - 5, now - 5, 12345ULL, (now - 10) * 1000000, 128, &reason));

    // 2. IBD protection: ping unanswered > 60s while blocks/bytes still arriving (lastrecv 2s ago) -> NOT stalled
    BOOST_CHECK(!IsPeerPingOrSendStalled(now, nowUsec, now - 10, now - 2, 12345ULL, (now - 90) * 1000000, 0, &reason));

    // 3. Idle peer with empty send queue and no pending ping -> NOT stalled until TIMEOUT_INTERVAL
    BOOST_CHECK(!IsPeerPingOrSendStalled(now, nowUsec, now - 120, now - 120, 0ULL, (now - 30) * 1000000, 0, &reason));

    // 4. Active outbound upload (queued bytes, send 1s ago) -> NOT stalled
    BOOST_CHECK(!IsPeerPingOrSendStalled(now, nowUsec, now - 1, now - 90, 0ULL, 0, 4096, &reason));

    // 5. Silent peer with unanswered ping > 60s and no recv for >= 60s -> stalled
    reason.clear();
    BOOST_CHECK(IsPeerPingOrSendStalled(now, nowUsec, now - 30, now - 60, 12345ULL, (now - 61) * 1000000, 0, &reason));
    BOOST_CHECK(reason.find("ping timeout (silent peer") != std::string::npos);

    // 6. Send/recv stall: queued bytes + send > 60s ago + recv >= 60s ago -> stalled even without ping nonce
    reason.clear();
    BOOST_CHECK(IsPeerPingOrSendStalled(now, nowUsec, now - 61, now - 60, 0ULL, 0, 4096, &reason));
    BOOST_CHECK(reason.find("socket send/recv stall") != std::string::npos);

    // 7. OS-level TCP keepalive / user timeout applied by ConnectSocket -> SetSocketKeepAlive
    SOCKET listenSock = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    BOOST_REQUIRE(listenSock != INVALID_SOCKET);
    SOCKET clientSock = INVALID_SOCKET;
    SOCKET acceptedSock = INVALID_SOCKET;
    struct SockPairGuard {
        SOCKET& l;
        SOCKET& c;
        SOCKET& a;
        ~SockPairGuard() {
            if (l != INVALID_SOCKET) CloseSocket(l);
            if (c != INVALID_SOCKET) CloseSocket(c);
            if (a != INVALID_SOCKET) CloseSocket(a);
        }
    } guard{listenSock, clientSock, acceptedSock};

    struct sockaddr_in addr;
    std::memset(&addr, 0, sizeof(addr));
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    addr.sin_port = 0;
    BOOST_REQUIRE_EQUAL(bind(listenSock, reinterpret_cast<struct sockaddr*>(&addr), sizeof(addr)), 0);
    BOOST_REQUIRE_EQUAL(listen(listenSock, 4), 0);
    socklen_t addrLen = sizeof(addr);
    BOOST_REQUIRE_EQUAL(getsockname(listenSock, reinterpret_cast<struct sockaddr*>(&addr), &addrLen), 0);

    const CService dest(LookupNumeric("127.0.0.1", ntohs(addr.sin_port)));
    BOOST_REQUIRE(ConnectSocket(dest, clientSock, 2000));
    BOOST_REQUIRE(clientSock != INVALID_SOCKET);
    acceptedSock = accept(listenSock, nullptr, nullptr);
    BOOST_REQUIRE(acceptedSock != INVALID_SOCKET);

    int optVal = 0;
    socklen_t optLen = sizeof(optVal);
    BOOST_REQUIRE_EQUAL(getsockopt(clientSock, SOL_SOCKET, SO_KEEPALIVE, reinterpret_cast<char*>(&optVal), &optLen), 0);
    BOOST_CHECK_NE(optVal, 0);

    BOOST_CHECK(SetSocketKeepAlive(acceptedSock));
    optVal = 0;
    optLen = sizeof(optVal);
    BOOST_REQUIRE_EQUAL(getsockopt(acceptedSock, SOL_SOCKET, SO_KEEPALIVE, reinterpret_cast<char*>(&optVal), &optLen), 0);
    BOOST_CHECK_NE(optVal, 0);

#ifndef WIN32
#ifdef TCP_USER_TIMEOUT
    unsigned int userTimeout = 0;
    socklen_t utLen = sizeof(userTimeout);
    BOOST_REQUIRE_EQUAL(getsockopt(clientSock, IPPROTO_TCP, TCP_USER_TIMEOUT, &userTimeout, &utLen), 0);
    BOOST_CHECK_EQUAL(userTimeout, 60000U);
#endif
#endif
}

BOOST_FIXTURE_TEST_CASE(anchors_dat_roundtrip_cap_and_unlink, TestingSetup)
{
    const fs::path anchorsPath = GetDataDir() / "anchors_test.dat";

    CService s1, s2, s3;
    BOOST_REQUIRE(Lookup("250.7.1.1", s1, 27999, false));
    BOOST_REQUIRE(Lookup("250.7.2.2", s2, 27999, false));
    BOOST_REQUIRE(Lookup("250.7.3.3", s3, 27999, false));

    std::vector<CAddress> input = {
        CAddress(s1, NODE_NETWORK),
        CAddress(s2, NODE_NETWORK),
        CAddress(s3, NODE_NETWORK),
    };
    BOOST_REQUIRE(DumpAnchors(anchorsPath, input));
    BOOST_CHECK(fs::exists(anchorsPath));

    // ReadAnchors must cap to MAX_BLOCK_RELAY_ONLY_CONNECTIONS (2) and delete anchors.dat
    const std::vector<CAddress> loaded = ReadAnchors(anchorsPath);
    BOOST_CHECK(!fs::exists(anchorsPath));
    BOOST_REQUIRE_EQUAL(loaded.size(), static_cast<size_t>(MAX_BLOCK_RELAY_ONLY_CONNECTIONS));
    BOOST_CHECK(loaded[0] == input[0]);
    BOOST_CHECK(loaded[1] == input[1]);

    // Missing file returns empty without error
    BOOST_CHECK(ReadAnchors(anchorsPath).empty());

    // Corrupted checksum file must return empty and still be removed from disk
    {
        FILE* f = fsbridge::fopen(anchorsPath, "wb");
        BOOST_REQUIRE(f != nullptr);
        const char bad[64] = {0};
        BOOST_REQUIRE_EQUAL(fwrite(bad, 1, sizeof(bad), f), sizeof(bad));
        fclose(f);
    }
    BOOST_CHECK(fs::exists(anchorsPath));
    BOOST_CHECK(ReadAnchors(anchorsPath).empty());
    BOOST_CHECK(!fs::exists(anchorsPath));
}

BOOST_FIXTURE_TEST_CASE(block_relay_only_protocol_isolation, TestingSetup)
{
    BOOST_CHECK_EQUAL(ConnectionTypeAsString(ConnectionType::INBOUND), "inbound");
    BOOST_CHECK_EQUAL(ConnectionTypeAsString(ConnectionType::OUTBOUND_FULL_RELAY), "outbound-full-relay");
    BOOST_CHECK_EQUAL(ConnectionTypeAsString(ConnectionType::MANUAL), "manual");
    BOOST_CHECK_EQUAL(ConnectionTypeAsString(ConnectionType::FEELER), "feeler");
    BOOST_CHECK_EQUAL(ConnectionTypeAsString(ConnectionType::BLOCK_RELAY), "block-relay-only");

    CService peerSvc;
    BOOST_REQUIRE(Lookup("250.8.1.1", peerSvc, 27999, false));
    const ServiceFlags peerServices = ServiceFlags(NODE_NETWORK | NODE_WITNESS);
    CAddress peerAddr(peerSvc, peerServices);

    CNode peer(101, peerServices, 0, INVALID_SOCKET, peerAddr, 0, 123456ULL, "", false);
    peer.m_conn_type = ConnectionType::BLOCK_RELAY;
    peer.fV2Transport = false;
    peer.fV2AutoDetect = false;
    peer.fRelayTxes = false;
    peer.SetSendVersion(PROTOCOL_VERSION);
    peer.nVersion = PROTOCOL_VERSION;
    BOOST_CHECK(peer.IsBlockOnlyConn());
    BOOST_CHECK(peer.IsOutboundOrBlockRelayConn());
    BOOST_CHECK(!peer.IsFullOutboundConn());

    GetNodeSignals().InitializeNode(&peer, *g_connman);
    peer.fSuccessfullyConnected = true;

    auto feedMsg = [&](CSerializedNetMsg&& msg) {
        CMessageHeader hdr(Params().MessageStart(), msg.command.c_str(), static_cast<unsigned int>(msg.data.size()));
        uint256 h = Hash(msg.data.begin(), msg.data.end());
        memcpy(hdr.pchChecksum, h.begin(), CMessageHeader::CHECKSUM_SIZE);
        CDataStream wire(SER_NETWORK, PROTOCOL_VERSION);
        wire << hdr;
        if (!msg.data.empty()) {
            wire.write(reinterpret_cast<const char*>(msg.data.data()), msg.data.size());
        }
        const std::string s = wire.str();
        bool complete = false;
        BOOST_REQUIRE(peer.ReceiveMsgBytes(s.data(), static_cast<unsigned int>(s.size()), complete));
        BOOST_REQUIRE(complete);
        peer.QueueCompleteRecvMessages(g_connman->GetReceiveFloodSize());
        std::atomic<bool> interruptDummy(false);
        while (GetNodeSignals().ProcessMessages(&peer, *g_connman, interruptDummy)) {}
    };

    CNetMsgMaker msgMaker(PROTOCOL_VERSION);
    // Sending ADDR, FEEFILTER, MEMPOOL, FILTERCLEAR must have no effect on a block-relay-only peer
    CService advertisedSvc;
    BOOST_REQUIRE(Lookup("250.9.9.9", advertisedSvc, 27999, false));
    CAddress advertisedAddr(advertisedSvc, NODE_NETWORK);
    advertisedAddr.nTime = GetAdjustedTime();
    std::vector<CAddress> vAddrs = {advertisedAddr};
    feedMsg(msgMaker.Make(NetMsgType::ADDR, vAddrs));
    BOOST_CHECK_EQUAL(g_connman->GetAddressCount(), 0U);

    feedMsg(msgMaker.Make(NetMsgType::FEEFILTER, CAmount{50000}));
    BOOST_CHECK_EQUAL(peer.minFeeFilter, 0);

    feedMsg(msgMaker.Make(NetMsgType::FILTERCLEAR));
    BOOST_CHECK(!peer.fRelayTxes);

    // Non-block INV must not queue askfor on block-relay-only peer
    std::vector<CInv> vInv = {CInv(MSG_TX, GetRandHash()), CInv(MSG_SHMN_OFFER, GetRandHash())};
    feedMsg(msgMaker.Make(NetMsgType::INV, vInv));
    BOOST_CHECK(peer.mapAskFor.empty());

    // CNodeStats must report connection_type=block-relay-only and relaytxes=false
    CNodeStats stats;
    peer.copyStats(stats);
    BOOST_CHECK(!stats.fRelayTxes);
    BOOST_CHECK(stats.m_conn_type == ConnectionType::BLOCK_RELAY);

    bool fUnusedUpdateTime = false;
    GetNodeSignals().FinalizeNode(peer.GetId(), fUnusedUpdateTime);
}

BOOST_FIXTURE_TEST_CASE(sendaddrv2_addrv2_negotiation_and_relay, TestingSetup)
{
    const bool wasTorLimited = IsLimited(NET_TOR);
    SetLimited(NET_TOR, false);

    auto makeTestPeer = [&](NodeId id) -> std::unique_ptr<CNode> {
        CService peerSvc;
        BOOST_REQUIRE(Lookup("250.8.2.1", peerSvc, 27999, false));
        const ServiceFlags peerServices = ServiceFlags(NODE_NETWORK | NODE_WITNESS);
        CAddress peerAddr(peerSvc, peerServices);
        std::unique_ptr<CNode> node(new CNode(id, peerServices, 0, INVALID_SOCKET, peerAddr, 0, 123456ULL + id, "", true));
        node->fV2Transport = false;
        node->fV2AutoDetect = false;
        node->SetSendVersion(PROTOCOL_VERSION);
        node->nVersion = PROTOCOL_VERSION;
        GetNodeSignals().InitializeNode(node.get(), *g_connman);
        return node;
    };

    auto feedMsg = [&](CNode& node, CSerializedNetMsg&& msg) {
        CMessageHeader hdr(Params().MessageStart(), msg.command.c_str(), static_cast<unsigned int>(msg.data.size()));
        uint256 h = Hash(msg.data.begin(), msg.data.end());
        memcpy(hdr.pchChecksum, h.begin(), CMessageHeader::CHECKSUM_SIZE);
        CDataStream wire(SER_NETWORK, PROTOCOL_VERSION);
        wire << hdr;
        if (!msg.data.empty()) {
            wire.write(reinterpret_cast<const char*>(msg.data.data()), msg.data.size());
        }
        const std::string s = wire.str();
        bool complete = false;
        BOOST_REQUIRE(node.ReceiveMsgBytes(s.data(), static_cast<unsigned int>(s.size()), complete));
        BOOST_REQUIRE(complete);
        node.QueueCompleteRecvMessages(g_connman->GetReceiveFloodSize());
        std::atomic<bool> interruptDummy(false);
        while (GetNodeSignals().ProcessMessages(&node, *g_connman, interruptDummy)) {}
    };

    auto peer = makeTestPeer(102);
    auto postVerackPeer = makeTestPeer(103);
    postVerackPeer->fSuccessfullyConnected = true;

    CNetMsgMaker msgMaker(PROTOCOL_VERSION);

    // 1. Pre-VERACK SENDADDRV2 enables ADDRv2 support
    feedMsg(*peer, msgMaker.Make(NetMsgType::SENDADDRV2));
    BOOST_CHECK(peer->m_wants_addrv2.load());
    CNodeStats stats;
    peer->copyStats(stats);
    BOOST_CHECK(stats.m_wants_addrv2);

    // 2. Post-VERACK SENDADDRV2 is ignored without disconnecting
    feedMsg(*postVerackPeer, msgMaker.Make(NetMsgType::SENDADDRV2));
    BOOST_CHECK(!postVerackPeer->m_wants_addrv2.load());
    BOOST_CHECK(!postVerackPeer->fDisconnect);

    // 3. ADDRV2 payload relays Tor v3 addresses into addrman and PushAddress filters legacy peers
    peer->fSuccessfullyConnected = true;
    CNetAddr torNet;
    BOOST_REQUIRE(torNet.SetSpecial("aebagbafaydqqcikbmga2dqpcaireeyuculbogazdinryhi6d4qcmeqd.onion"));
    CAddress torAddr(CService(torNet, 27999), NODE_NETWORK);
    torAddr.nTime = GetAdjustedTime();
    std::vector<CAddress> vAddrs = {torAddr};
    const size_t beforeAddrCount = g_connman->GetAddressCount();
    feedMsg(*peer, msgMaker.Make(ADDRV2_FORMAT, NetMsgType::ADDRV2, vAddrs));
    BOOST_CHECK(peer->addrKnown.contains(torAddr.GetKey()));
    BOOST_CHECK_GE(g_connman->GetAddressCount(), beforeAddrCount + 1U);

    // PushAddress must skip non-v1 addresses for legacy peers, and queue them for v2 peers
    const uint8_t otherTorPub[32] = {
        0x20, 0x1f, 0x1e, 0x1d, 0x1c, 0x1b, 0x1a, 0x19,
        0x18, 0x17, 0x16, 0x15, 0x14, 0x13, 0x12, 0x11,
        0x10, 0x0f, 0x0e, 0x0d, 0x0c, 0x0b, 0x0a, 0x09,
        0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01
    };
    CNetAddr otherTorNet;
    otherTorNet.SetRaw(NET_TOR, otherTorPub);
    CAddress otherTorAddr(CService(otherTorNet, 27999), NODE_NETWORK);
    otherTorAddr.nTime = GetAdjustedTime();

    FastRandomContext insecureRand;
    postVerackPeer->PushAddress(otherTorAddr, insecureRand);
    BOOST_CHECK(postVerackPeer->vAddrToSend.empty());

    peer->PushAddress(otherTorAddr, insecureRand);
    BOOST_CHECK_EQUAL(peer->vAddrToSend.size(), 1U);

    bool fUnusedUpdateTime = false;
    GetNodeSignals().FinalizeNode(peer->GetId(), fUnusedUpdateTime);
    GetNodeSignals().FinalizeNode(postVerackPeer->GetId(), fUnusedUpdateTime);
    SetLimited(NET_TOR, wasTorLimited);
}

BOOST_FIXTURE_TEST_CASE(wtxidrelay_negotiation_and_inv_getdata, TestingSetup)
{
    mempool.clear();

    auto makeTestPeer = [&](NodeId id) -> std::unique_ptr<CNode> {
        CService peerSvc;
        BOOST_REQUIRE(Lookup("250.8.3.1", peerSvc, 27999, false));
        const ServiceFlags peerServices = ServiceFlags(NODE_NETWORK | NODE_WITNESS);
        CAddress peerAddr(peerSvc, peerServices);
        std::unique_ptr<CNode> node(new CNode(id, peerServices, 0, INVALID_SOCKET, peerAddr, 0, 123456ULL + id, "", true));
        node->fV2Transport = false;
        node->fV2AutoDetect = false;
        node->SetSendVersion(PROTOCOL_VERSION);
        node->nVersion = PROTOCOL_VERSION;
        GetNodeSignals().InitializeNode(node.get(), *g_connman);
        return node;
    };

    auto feedMsg = [&](CNode& node, CSerializedNetMsg&& msg) {
        CMessageHeader hdr(Params().MessageStart(), msg.command.c_str(), static_cast<unsigned int>(msg.data.size()));
        uint256 h = Hash(msg.data.begin(), msg.data.end());
        memcpy(hdr.pchChecksum, h.begin(), CMessageHeader::CHECKSUM_SIZE);
        CDataStream wire(SER_NETWORK, PROTOCOL_VERSION);
        wire << hdr;
        if (!msg.data.empty()) {
            wire.write(reinterpret_cast<const char*>(msg.data.data()), msg.data.size());
        }
        const std::string s = wire.str();
        bool complete = false;
        BOOST_REQUIRE(node.ReceiveMsgBytes(s.data(), static_cast<unsigned int>(s.size()), complete));
        BOOST_REQUIRE(complete);
        node.QueueCompleteRecvMessages(g_connman->GetReceiveFloodSize());
        std::atomic<bool> interruptDummy(false);
        while (GetNodeSignals().ProcessMessages(&node, *g_connman, interruptDummy)) {}
    };

    auto peer = makeTestPeer(104);
    auto postVerackPeer = makeTestPeer(105);
    postVerackPeer->fSuccessfullyConnected = true;

    CNetMsgMaker msgMaker(PROTOCOL_VERSION);

    // 1. Pre-VERACK WTXIDRELAY sets m_wtxid_relay
    feedMsg(*peer, msgMaker.Make(NetMsgType::WTXIDRELAY));
    BOOST_CHECK(peer->m_wtxid_relay.load());
    CNodeStats stats;
    peer->copyStats(stats);
    BOOST_CHECK(stats.m_wtxid_relay);

    // 2. Post-VERACK WTXIDRELAY must disconnect per BIP-339
    feedMsg(*postVerackPeer, msgMaker.Make(NetMsgType::WTXIDRELAY));
    BOOST_CHECK(!postVerackPeer->m_wtxid_relay.load());
    BOOST_CHECK(postVerackPeer->fDisconnect);

    // 3. PushTxInventory selects MSG_WTX for negotiated peers and MSG_TX for legacy peers
    peer->fSuccessfullyConnected = true;
    CMutableTransaction mtx;
    mtx.vin.resize(1);
    mtx.vin[0].prevout = COutPoint(GetRandHash(), 0);
    mtx.vin[0].scriptWitness.stack.push_back(std::vector<unsigned char>{0x42});
    mtx.vout.resize(1);
    mtx.vout[0].nValue = 1 * COIN;
    mtx.vout[0].scriptPubKey = CScript() << OP_TRUE;
    const CTransaction tx(mtx);
    BOOST_REQUIRE(tx.GetHash() != tx.GetWitnessHash());

    peer->PushTxInventory(tx.GetHash(), tx.GetWitnessHash());
    postVerackPeer->PushTxInventory(tx.GetHash(), tx.GetWitnessHash());
    {
        LOCK(peer->cs_inventory);
        BOOST_REQUIRE_EQUAL(peer->vInventoryToSend.size(), 1U);
        BOOST_CHECK_EQUAL(peer->vInventoryToSend[0].type, MSG_WTX);
        BOOST_CHECK(peer->vInventoryToSend[0].hash == tx.GetWitnessHash());
    }
    {
        LOCK(postVerackPeer->cs_inventory);
        BOOST_REQUIRE_EQUAL(postVerackPeer->vInventoryToSend.size(), 1U);
        BOOST_CHECK_EQUAL(postVerackPeer->vInventoryToSend[0].type, MSG_TX);
        BOOST_CHECK(postVerackPeer->vInventoryToSend[0].hash == tx.GetHash());
    }

    // 4. MSG_WTX INV queues MSG_WTX in mapAskFor for negotiated peers and is ignored otherwise
    const uint256 randWtxid = GetRandHash();
    const std::vector<CInv> vWtxInv = {CInv(MSG_WTX, randWtxid)};
    feedMsg(*peer, msgMaker.Make(NetMsgType::INV, vWtxInv));
    bool foundWtxAsk = false;
    for (const auto& kv : peer->mapAskFor) {
        if (kv.second.type == MSG_WTX && kv.second.hash == randWtxid) {
            foundWtxAsk = true;
            break;
        }
    }
    BOOST_CHECK(foundWtxAsk);
    feedMsg(*postVerackPeer, msgMaker.Make(NetMsgType::INV, vWtxInv));
    BOOST_CHECK(postVerackPeer->mapAskFor.empty());

    // 5. mempool wtxid lookup & GETDATA(MSG_WTX) response
    BOOST_REQUIRE(mempool.addUnchecked(tx.GetHash(), CTxMemPoolEntry(tx, 10000, GetTime(), 0.0, 1, false, 0, false, 10000)));
    BOOST_CHECK(mempool.exists_wtxid(tx.GetWitnessHash()));
    CTransaction lookedUp;
    BOOST_REQUIRE(mempool.lookup_wtxid(tx.GetWitnessHash(), lookedUp));
    BOOST_CHECK(lookedUp.GetWitnessHash() == tx.GetWitnessHash());

    {
        LOCK(peer->cs_vSend);
        peer->vSendMsg.clear();
        peer->nSendSize = 0;
    }
    const std::vector<CInv> vGetData = {CInv(MSG_WTX, tx.GetWitnessHash())};
    feedMsg(*peer, msgMaker.Make(NetMsgType::GETDATA, vGetData));
    {
        LOCK(peer->cs_vSend);
        BOOST_CHECK(!peer->vSendMsg.empty());
    }

    mempool.clear();
    bool fUnusedUpdateTime = false;
    GetNodeSignals().FinalizeNode(peer->GetId(), fUnusedUpdateTime);
    GetNodeSignals().FinalizeNode(postVerackPeer->GetId(), fUnusedUpdateTime);
}

BOOST_FIXTURE_TEST_CASE(p2p_opportunistic_1p1c_package_relay, TestingSetup)
{
    mempool.clear();
    g_txorphanage.Clear();

    CService peerSvc;
    BOOST_REQUIRE(Lookup("250.8.3.2", peerSvc, 27999, false));
    const ServiceFlags peerServices = ServiceFlags(NODE_NETWORK | NODE_WITNESS);
    CAddress peerAddr(peerSvc, peerServices);
    std::unique_ptr<CNode> peer(new CNode(201, peerServices, 0, INVALID_SOCKET, peerAddr, 0, 777201ULL, "", true));
    peer->fV2Transport = false;
    peer->fV2AutoDetect = false;
    peer->SetSendVersion(PROTOCOL_VERSION);
    peer->nVersion = PROTOCOL_VERSION;
    GetNodeSignals().InitializeNode(peer.get(), *g_connman);

    auto feedMsg = [&](CNode& node, CSerializedNetMsg&& msg) {
        CMessageHeader hdr(Params().MessageStart(), msg.command.c_str(), static_cast<unsigned int>(msg.data.size()));
        uint256 h = Hash(msg.data.begin(), msg.data.end());
        memcpy(hdr.pchChecksum, h.begin(), CMessageHeader::CHECKSUM_SIZE);
        CDataStream wire(SER_NETWORK, PROTOCOL_VERSION);
        wire << hdr;
        if (!msg.data.empty()) {
            wire.write(reinterpret_cast<const char*>(msg.data.data()), msg.data.size());
        }
        const std::string s = wire.str();
        bool complete = false;
        BOOST_REQUIRE(node.ReceiveMsgBytes(s.data(), static_cast<unsigned int>(s.size()), complete));
        BOOST_REQUIRE(complete);
        node.QueueCompleteRecvMessages(g_connman->GetReceiveFloodSize());
        std::atomic<bool> interruptDummy(false);
        while (GetNodeSignals().ProcessMessages(&node, *g_connman, interruptDummy)) {}
    };

    CNetMsgMaker msgMaker(PROTOCOL_VERSION);
    feedMsg(*peer, msgMaker.Make(NetMsgType::WTXIDRELAY));
    peer->fSuccessfullyConnected = true;

    CKey key;
    key.MakeNewKey(true);
    CBasicKeyStore keystore;
    BOOST_REQUIRE(keystore.AddKey(key));
    const CScript spk = GetScriptForDestination(key.GetPubKey().GetID());

    const COutPoint outP(GetRandHash(), 0);
    const COutPoint outC(GetRandHash(), 0);
    {
        LOCK(cs_main);
        pcoinsTip->AddCoin(outP, Coin(CTxOut(50 * COIN, spk), 0, false, false), true);
        pcoinsTip->AddCoin(outC, Coin(CTxOut(10 * COIN, spk), 0, false, false), true);
    }

    // Build 0-fee TRUC parent with ephemeral P2A anchor, and paying child spending the anchor
    CMutableTransaction mtxP;
    mtxP.nVersion = 3;
    mtxP.vin.emplace_back(outP);
    mtxP.vout.emplace_back(50 * COIN, spk);
    mtxP.vout.emplace_back(0, GetPayToAnchorScript());
    BOOST_REQUIRE(SignSignature(keystore, spk, mtxP, 0, 50 * COIN, SIGHASH_ALL));
    const CTransaction txP(mtxP);

    CMutableTransaction mtxC;
    mtxC.nVersion = 3;
    mtxC.vin.emplace_back(COutPoint(txP.GetHash(), 1)); // P2A anchor
    mtxC.vin.emplace_back(outC);
    mtxC.vout.emplace_back(10 * COIN - 50000, spk);
    BOOST_REQUIRE(SignSignature(keystore, spk, mtxC, 1, 10 * COIN, SIGHASH_ALL));
    const CTransaction txC(mtxC);

    // 1. Send child first -> stored in orphanage & queues MSG_TX ask for missing parent P
    feedMsg(*peer, msgMaker.Make(NetMsgType::TX, txC));
    BOOST_CHECK(g_txorphanage.HaveTx(txC.GetWitnessHash()));
    BOOST_CHECK(!mempool.exists(txC.GetHash()));
    bool askedParent = false;
    for (const auto& kv : peer->mapAskFor) {
        if (kv.second.type == MSG_TX && kv.second.hash == txP.GetHash()) {
            askedParent = true;
            break;
        }
    }
    BOOST_CHECK(askedParent);

    // 2. Send 0-fee parent P -> opportunistic 1P1C accepts both {P, C} and clears orphan C
    feedMsg(*peer, msgMaker.Make(NetMsgType::TX, txP));
    BOOST_CHECK(mempool.exists(txP.GetHash()));
    BOOST_CHECK(mempool.exists(txC.GetHash()));
    BOOST_CHECK(!g_txorphanage.HaveTx(txC.GetWitnessHash()));
    BOOST_CHECK(!peer->fDisconnect);

    mempool.clear();
    g_txorphanage.Clear();
    {
        LOCK(cs_main);
        pcoinsTip->SpendCoin(outP);
        pcoinsTip->SpendCoin(outC);
    }
    bool fUnusedUpdateTime = false;
    GetNodeSignals().FinalizeNode(peer->GetId(), fUnusedUpdateTime);
}

BOOST_AUTO_TEST_SUITE_END()
