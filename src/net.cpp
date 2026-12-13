// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2015 The Bitcoin developers
// Copyright (c) 2014-2015 The Dash developers
// Copyright (c) 2015-2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT/X11 software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#if defined(HAVE_CONFIG_H)
#include "config/kristatech-config.h"
#endif

#include "net.h"

#include "addrman.h"
#include "chainparams.h"
#include "clientversion.h"
#include "crypto/common.h"
#include "crypto/sha256.h"
#include "guiinterface.h"
#include "hash.h"
#include "main.h"
#include "miner.h"
#include "netmessagemaker.h"
#include "primitives/transaction.h"
#include "netbase.h"
#include "scheduler.h"

#ifdef WIN32
#include <string.h>
#else
#include <fcntl.h>
#endif

#ifdef USE_UPNP
#include <miniupnpc/miniupnpc.h>
#include <miniupnpc/miniwget.h>
#include <miniupnpc/upnpcommands.h>
#include <miniupnpc/upnperrors.h>
#endif

#include <math.h>
#include <random>
#include <algorithm>
#include <unordered_map>
#include <boost/bind/bind.hpp>

// Dump addresses to peers.dat and banlist.dat every 15 minutes (900s)
#define DUMP_ADDRESSES_INTERVAL 900

// Query the DNS seeds at every 10 minutes (600s)
#define DNS_SEEDS_INTERVAL 600

#define MAX_MASTERNODES_SEEDED_AT_ONCE 10

// We add a random period time (0 to 1 seconds) to feeler connections to prevent synchronization.
#define FEELER_SLEEP_WINDOW 1

#if !defined(HAVE_MSG_NOSIGNAL) && !defined(MSG_NOSIGNAL)
#define MSG_NOSIGNAL 0
#endif

// Fix for ancient MinGW versions, that don't have defined these in ws2tcpip.h.
// Todo: Can be removed when our pull-tester is upgraded to a modern MinGW version.
#ifdef WIN32
#ifndef PROTECTION_LEVEL_UNRESTRICTED
#define PROTECTION_LEVEL_UNRESTRICTED 10
#endif
#ifndef IPV6_PROTECTION_LEVEL
#define IPV6_PROTECTION_LEVEL 23
#endif
#endif

const static std::string NET_MESSAGE_COMMAND_OTHER = "*other*";

static const uint64_t RANDOMIZER_ID_NETGROUP = 0x6c0edd8036ef4036ULL; // SHA256("netgroup")[0:8]
static const uint64_t RANDOMIZER_ID_LOCALHOSTNONCE = 0xd93e69e2bbfa5735ULL; // SHA256("localhostnonce")[0:8]
//
// Global state variables
//
bool fDiscover = true;
bool fListen = true;
CService sHostIp;
RecursiveMutex cs_mapLocalHost;
std::map<CNetAddr, LocalServiceInfo> mapLocalHost;
static bool vfLimited[NET_MAX] = {};
static CNode* pnodeLocalHost = NULL;
std::string strSubVersion;

std::map<CInv, CDataStream> mapRelay;
std::deque<std::pair<int64_t, CInv> > vRelayExpiration;
RecursiveMutex cs_mapRelay;
limitedmap<CInv, int64_t> mapAlreadyAskedFor(MAX_INV_SZ);

// Signals for message handling
static CNodeSignals g_signals;
CNodeSignals& GetNodeSignals() { return g_signals; }

void CConnman::AddOneShot(const std::string& strDest)
{
    LOCK(cs_vOneShots);
    vOneShots.push_back(strDest);
}

unsigned short GetListenPort()
{
    return (unsigned short)(GetArg("-port", Params().GetDefaultPort()));
}

// find 'best' local address for a particular peer
bool GetLocal(CService& addr, const CNetAddr* paddrPeer)
{
    if (!fListen)
        return false;

    int nBestScore = -1;
    int nBestReachability = -1;
    {
        LOCK(cs_mapLocalHost);
        for (std::map<CNetAddr, LocalServiceInfo>::iterator it = mapLocalHost.begin(); it != mapLocalHost.end(); it++) {
            int nScore = (*it).second.nScore;
            int nReachability = (*it).first.GetReachabilityFrom(paddrPeer);
            if (nReachability > nBestReachability || (nReachability == nBestReachability && nScore > nBestScore)) {
                addr = CService((*it).first, (*it).second.nPort);
                nBestReachability = nReachability;
                nBestScore = nScore;
            }
        }
    }
    return nBestScore >= 0;
}

//! Convert the pnSeeds6 array into usable address objects.
static std::vector<CAddress> convertSeed6(const std::vector<SeedSpec6>& vSeedsIn)
{
    // It'll only connect to one or two seed nodes because once it connects,
    // it'll get a pile of addresses with newer timestamps.
    // Seed nodes are given a random 'last seen time' of between one and two
    // weeks ago.
    const int64_t nOneWeek = 7 * 24 * 60 * 60;
    std::vector<CAddress> vSeedsOut;
    vSeedsOut.reserve(vSeedsIn.size());
    for (std::vector<SeedSpec6>::const_iterator i(vSeedsIn.begin()); i != vSeedsIn.end(); ++i) {
        struct in6_addr ip;
        memcpy(&ip, i->addr, sizeof(ip));
        CAddress addr(CService(ip, i->port), NODE_NETWORK);
        addr.nTime = GetTime() - GetRand(nOneWeek) - nOneWeek;
        vSeedsOut.push_back(addr);
    }
    return vSeedsOut;
}

// get best local address for a particular peer as a CAddress
// Otherwise, return the unroutable 0.0.0.0 but filled in with
// the normal parameters, since the IP may be changed to a useful
// one by discovery.
CAddress GetLocalAddress(const CNetAddr* paddrPeer, ServiceFlags nLocalServices)
{
    CAddress ret(CService(CNetAddr(), GetListenPort()), NODE_NONE);
    CService addr;
    if (GetLocal(addr, paddrPeer)) {
        ret = CAddress(addr, nLocalServices);
    }
    ret.nTime = GetAdjustedTime();
    return ret;
}

bool RecvLine(SOCKET hSocket, std::string& strLine)
{
    strLine = "";
    while (true) {
        char c;
        int nBytes = recv(hSocket, &c, 1, 0);
        if (nBytes > 0) {
            if (c == '\n')
                continue;
            if (c == '\r')
                return true;
            strLine += c;
            if (strLine.size() >= 9000)
                return true;
        } else if (nBytes <= 0) {
            boost::this_thread::interruption_point();
            if (nBytes < 0) {
                int nErr = WSAGetLastError();
                if (nErr == WSAEMSGSIZE)
                    continue;
                if (nErr == WSAEWOULDBLOCK || nErr == WSAEINTR || nErr == WSAEINPROGRESS) {
                    MilliSleep(10);
                    continue;
                }
            }
            if (!strLine.empty())
                return true;
            if (nBytes == 0) {
                // socket closed
                LogPrint(BCLog::NET, "socket closed\n");
                return false;
            } else {
                // socket error
                int nErr = WSAGetLastError();
                LogPrint(BCLog::NET, "recv failed: %s\n", NetworkErrorString(nErr));
                return false;
            }
        }
    }
}

int GetnScore(const CService& addr)
{
    LOCK(cs_mapLocalHost);
    if (mapLocalHost.count(addr) == LOCAL_NONE)
        return 0;
    return mapLocalHost[addr].nScore;
}

// Is our peer's addrLocal potentially useful as an external IP source?
bool IsPeerAddrLocalGood(CNode* pnode)
{
    CService addrLocal = pnode->GetAddrLocal();
    return fDiscover && pnode->addr.IsRoutable() && addrLocal.IsRoutable() &&
           !IsLimited(addrLocal.GetNetwork());
}

// pushes our own address to a peer
void AdvertiseLocal(CNode* pnode)
{
    if (fListen && pnode->fSuccessfullyConnected) {
        CAddress addrLocal = GetLocalAddress(&pnode->addr, pnode->GetLocalServices());
        // If discovery is enabled, sometimes give our peer the address it
        // tells us that it sees us as in case it has a better idea of our
        // address than we do.
        if (IsPeerAddrLocalGood(pnode) && (!addrLocal.IsRoutable() ||
                                              GetRand((GetnScore(addrLocal) > LOCAL_MANUAL) ? 8 : 2) == 0)) {
            addrLocal.SetIP(pnode->GetAddrLocal());
        }
        if (addrLocal.IsRoutable()) {
            LogPrintf("%s: advertising address %s\n", __func__, addrLocal.ToString());
            FastRandomContext insecure_rand;
            pnode->PushAddress(addrLocal, insecure_rand);
        }
    }
}

// learn a new local address
bool AddLocal(const CService& addr, int nScore)
{
    if (!addr.IsRoutable())
        return false;

    if (!fDiscover && nScore < LOCAL_MANUAL)
        return false;

    if (IsLimited(addr))
        return false;

    LogPrintf("AddLocal(%s,%i)\n", addr.ToString(), nScore);

    {
        LOCK(cs_mapLocalHost);
        bool fAlready = mapLocalHost.count(addr) > 0;
        LocalServiceInfo& info = mapLocalHost[addr];
        if (!fAlready || nScore >= info.nScore) {
            info.nScore = nScore + (fAlready ? 1 : 0);
            info.nPort = addr.GetPort();
        }
    }

    return true;
}

bool AddLocal(const CNetAddr& addr, int nScore)
{
    return AddLocal(CService(addr, GetListenPort()), nScore);
}

bool RemoveLocal(const CService& addr)
{
    LOCK(cs_mapLocalHost);
    LogPrintf("RemoveLocal(%s)\n", addr.ToString());
    mapLocalHost.erase(addr);
    return true;
}

/** Make a particular network entirely off-limits (no automatic connects to it) */
void SetLimited(enum Network net, bool fLimited)
{
    if (net == NET_UNROUTABLE)
        return;
    LOCK(cs_mapLocalHost);
    vfLimited[net] = fLimited;
}

bool IsLimited(enum Network net)
{
    LOCK(cs_mapLocalHost);
    return vfLimited[net];
}

bool IsLimited(const CNetAddr& addr)
{
    return IsLimited(addr.GetNetwork());
}

/** vote for a local address */
bool SeenLocal(const CService& addr)
{
    {
        LOCK(cs_mapLocalHost);
        if (mapLocalHost.count(addr) == 0)
            return false;
        mapLocalHost[addr].nScore++;
    }
    return true;
}


/** check whether a given address is potentially local */
bool IsLocal(const CService& addr)
{
    LOCK(cs_mapLocalHost);
    return mapLocalHost.count(addr) > 0;
}

/** check whether a given network is one we can probably connect to */
bool IsReachable(enum Network net)
{
    LOCK(cs_mapLocalHost);
    return !vfLimited[net];
}

/** check whether a given address is in a network we can probably connect to */
bool IsReachable(const CNetAddr& addr)
{
    enum Network net = addr.GetNetwork();
    return IsReachable(net);
}


CNode* CConnman::FindNode(const CNetAddr& ip)
{
    LOCK(cs_vNodes);
    for (CNode* pnode : vNodes)
        if ((CNetAddr)pnode->addr == ip)
            return (pnode);
    return NULL;
}

CNode* CConnman::FindNode(const CSubNet& subNet)
{
    LOCK(cs_vNodes);
    for (CNode* pnode : vNodes)
    if (subNet.Match((CNetAddr)pnode->addr))
        return (pnode);
    return NULL;
}

CNode* CConnman::FindNode(const std::string& addrName)
{
    LOCK(cs_vNodes);
    for (CNode* pnode : vNodes) {
        if (pnode->GetAddrName() == addrName) {
            return (pnode);
        }
    }
    return NULL;
}

CNode* CConnman::FindNode(const CService& addr)
{
    LOCK(cs_vNodes);
    const bool isRegTestNet = Params().IsRegTestNet();
    for (CNode* pnode : vNodes) {
        if (isRegTestNet) {
            //if using regtest, just check the IP
            if ((CNetAddr)pnode->addr == (CNetAddr)addr)
                return (pnode);
        } else {
            if (pnode->addr == addr)
                return (pnode);
        }
    }
    return NULL;
}

bool CConnman::CheckIncomingNonce(uint64_t nonce)
{
    LOCK(cs_vNodes);
    for(CNode* pnode : vNodes) {
        if (!pnode->fSuccessfullyConnected && !pnode->fInbound && pnode->GetLocalNonce() == nonce)
            return false;
    }
    return true;
}

CNode* CConnman::ConnectNode(CAddress addrConnect, const char* pszDest, bool fCountFailure)
{
    if (pszDest == NULL) {
        if (IsLocal(addrConnect)) {
            LogPrintf("%s: cannot connect to local node\n", __func__);
            return nullptr;
        }

        // Look for an existing connection
        CNode* pnode = FindNode((CService)addrConnect);
        if (pnode) {
            LogPrintf("Failed to open new connection, already connected\n");
            return nullptr;
        }
    }

    /// debug print
    LogPrint(BCLog::NET, "trying connection %s lastseen=%.1fhrs\n",
        pszDest ? pszDest : addrConnect.ToString(),
        pszDest ? 0.0 : (double)(GetAdjustedTime() - addrConnect.nTime) / 3600.0);

    // Connect
    SOCKET hSocket = INVALID_SOCKET;

    bool proxyConnectionFailed = false;
    if (pszDest ? ConnectSocketByName(addrConnect, hSocket, pszDest, Params().GetDefaultPort(), nConnectTimeout, &proxyConnectionFailed, sHostIp) :
                  ConnectSocket(addrConnect, hSocket, nConnectTimeout, &proxyConnectionFailed, sHostIp)) {
        if (!IsSelectableSocket(hSocket)) {
            LogPrintf("Cannot create connection: non-selectable socket created (fd >= FD_SETSIZE ?)\n");
            CloseSocket(hSocket);
            return NULL;
        }

        addrman.Attempt(addrConnect, fCountFailure);

        // Add node
        NodeId id = GetNewNodeId();
        uint64_t nonce = GetDeterministicRandomizer(RANDOMIZER_ID_LOCALHOSTNONCE).Write(id).Finalize();
        CNode* pnode = new CNode(id, nLocalServices, GetBestHeight(), hSocket, addrConnect, CalculateKeyedNetGroup(addrConnect), nonce, pszDest ? pszDest : "", false);
        pnode->nServicesExpected = ServiceFlags(addrConnect.nServices & nRelevantServices);
        if (GetBoolArg("-v2transport", true) && (addrConnect.nServices & NODE_P2P_V2)) {
            std::unique_ptr<BIP324Cipher> cipher(new BIP324Cipher());
            if (cipher->GenerateKey(&Params().MessageStart())) {
                LOCK(pnode->cs_vSend);
                pnode->fV2Transport = true;
                pnode->v2Cipher = std::move(cipher);
                const auto& pub = pnode->v2Cipher->GetOurPubKey();
                pnode->vSendMsg.push_back(std::vector<unsigned char>(pub.begin(), pub.end()));
                pnode->nSendSize += pub.size();
            }
        }
        pnode->AddRef();

        return pnode;
    } else if (!proxyConnectionFailed) {
        // If connecting to the node failed, and failure is not caused by a problem connecting to
        // the proxy, mark this as an attempt.
        addrman.Attempt(addrConnect, fCountFailure);
    }

    return NULL;
}

void CConnman::DumpBanlist()
{
    SweepBanned(); // clean unused entries (if bantime has expired)

    if (!BannedSetIsDirty())
        return;

    int64_t nStart = GetTimeMillis();

    CBanDB bandb;
    banmap_t banmap;
    SetBannedSetDirty(false);
    GetBanned(banmap);
    if (!bandb.Write(banmap))
        SetBannedSetDirty(true);

    LogPrint(BCLog::NET, "Flushed %d banned node ips/subnets to banlist.dat  %dms\n",
        banmap.size(), GetTimeMillis() - nStart);
}

void CNode::CloseSocketDisconnect()
{
    fDisconnect = true;
    LOCK(cs_hSocket);
    if (hSocket != INVALID_SOCKET) {
        LogPrint(BCLog::NET, "disconnecting peer=%d\n", id);
        CloseSocket(hSocket);
    }
}

bool CNode::DisconnectOldProtocol(int nVersionIn, int nVersionRequired, std::string strLastCommand)
{
    if (nVersionIn < nVersionRequired) {
        LogPrintf("%s : peer=%d using obsolete version %i; disconnecting\n", strLastCommand, id, nVersionIn);
        if (g_connman) {
            g_connman->PushMessage(this, CNetMsgMaker(INIT_PROTO_VERSION).Make(NetMsgType::REJECT, strLastCommand, REJECT_OBSOLETE, strprintf("Version must be %d or greater", ActiveProtocol())));
        }
        fDisconnect = true;
        return true;
    }

    return false;
}

void CConnman::ClearBanned()
{
    {
        LOCK(cs_setBanned);
        setBanned.clear();
        setBannedIsDirty = true;
    }
    DumpBanlist(); // store banlist to Disk
    if(clientInterface)
        clientInterface->BannedListChanged();
}

bool CConnman::IsBanned(CNetAddr ip)
{
    bool fResult = false;
    {
        LOCK(cs_setBanned);
        for (banmap_t::iterator it = setBanned.begin(); it != setBanned.end(); it++)
        {
            CSubNet subNet = (*it).first;
            CBanEntry banEntry = (*it).second;

            if(subNet.Match(ip) && GetTime() < banEntry.nBanUntil)
                fResult = true;
        }
    }
    return fResult;
}

bool CConnman::IsBanned(CSubNet subnet)
{
    bool fResult = false;
    {
        LOCK(cs_setBanned);
        banmap_t::iterator i = setBanned.find(subnet);
        if (i != setBanned.end()) {
            CBanEntry banEntry = (*i).second;
            if (GetTime() < banEntry.nBanUntil)
                fResult = true;
        }
    }
    return fResult;
}

void CConnman::Ban(const CNetAddr& addr, const BanReason &banReason, int64_t bantimeoffset, bool sinceUnixEpoch)
{
    CSubNet subNet(addr);
    Ban(subNet, banReason, bantimeoffset, sinceUnixEpoch);
}

void CConnman::Ban(const CSubNet& subNet, const BanReason &banReason, int64_t bantimeoffset, bool sinceUnixEpoch)
{
    CBanEntry banEntry(GetTime());
    banEntry.banReason = banReason;
    if (bantimeoffset <= 0)
    {
        bantimeoffset = GetArg("-bantime", DEFAULT_MISBEHAVING_BANTIME); // Default 24-hour ban
        sinceUnixEpoch = false;
    }
    banEntry.nBanUntil = (sinceUnixEpoch ? 0 : GetTime() )+bantimeoffset;

    {
        LOCK(cs_setBanned);
        if (setBanned[subNet].nBanUntil < banEntry.nBanUntil) {
            setBanned[subNet] = banEntry;
            setBannedIsDirty = true;
        }
        else
            return;
    }
    if(clientInterface)
        clientInterface->BannedListChanged();
    {
        LOCK(cs_vNodes);
        for (CNode* pnode : vNodes) {
            if (subNet.Match((CNetAddr)pnode->addr))
                pnode->fDisconnect = true;
        }
    }
    if(banReason == BanReasonManuallyAdded)
        DumpBanlist(); //store banlist to disk immediately if user requested ban
}

bool CConnman::Unban(const CNetAddr &addr)
{
    CSubNet subNet(addr);
    return Unban(subNet);
}

bool CConnman::Unban(const CSubNet &subNet)
{
    {
        LOCK(cs_setBanned);
        if (!setBanned.erase(subNet))
            return false;
        setBannedIsDirty = true;
    }
    if(clientInterface)
        clientInterface->BannedListChanged();
    DumpBanlist(); //store banlist to disk immediately
    return true;
}

void CConnman::GetBanned(banmap_t &banMap)
{
    LOCK(cs_setBanned);
    banMap = setBanned; //create a thread safe copy
}

void CConnman::SetBanned(const banmap_t &banMap)
{
    LOCK(cs_setBanned);
    setBanned = banMap;
    setBannedIsDirty = true;
}

void CConnman::SweepBanned()
{
    int64_t now = GetTime();

    bool notifyUI = false;
    {
        LOCK(cs_setBanned);
        banmap_t::iterator it = setBanned.begin();
        while(it != setBanned.end())
        {
            CSubNet subNet = (*it).first;
            CBanEntry banEntry = (*it).second;
            if(now > banEntry.nBanUntil)
            {
                setBanned.erase(it++);
                setBannedIsDirty = true;
                notifyUI = true;
                LogPrint(BCLog::NET, "%s: Removed banned node ip/subnet from banlist.dat: %s\n", __func__, subNet.ToString());
            }
            else
                ++it;
        }
    }
    // update UI
    if(notifyUI) {
        uiInterface.BannedListChanged();
    }
}

bool CConnman::BannedSetIsDirty()
{
    LOCK(cs_setBanned);
    return setBannedIsDirty;
}

void CConnman::SetBannedSetDirty(bool dirty)
{
    LOCK(cs_setBanned); //reuse setBanned lock for the isDirty flag
    setBannedIsDirty = dirty;
}


bool CConnman::IsWhitelistedRange(const CNetAddr& addr)
{
    LOCK(cs_vWhitelistedRange);
    for (const CSubNet& subnet : vWhitelistedRange) {
        if (subnet.Match(addr))
            return true;
    }
    return false;
}

void CConnman::AddWhitelistedRange(const CSubNet& subnet)
{
    LOCK(cs_vWhitelistedRange);
    vWhitelistedRange.push_back(subnet);
}


std::string CNode::GetAddrName() const {
    LOCK(cs_addrName);
    return addrName;
}

void CNode::MaybeSetAddrName(const std::string& addrNameIn) {
    LOCK(cs_addrName);
    if (addrName.empty()) {
        addrName = addrNameIn;
    }
}

CService CNode::GetAddrLocal() const {
    LOCK(cs_addrLocal);
    return addrLocal;
}

void CNode::SetAddrLocal(const CService& addrLocalIn) {
    LOCK(cs_addrLocal);
    if (addrLocal.IsValid()) {
        error("Addr local already set for node: %i. Refusing to change from %s to %s", id, addrLocal.ToString(), addrLocalIn.ToString());
    } else {
        addrLocal = addrLocalIn;
    }
}

#undef X
#define X(name) stats.name = name
void CNode::copyStats(CNodeStats& stats)
{
    stats.nodeid = this->GetId();
    X(nServices);
    X(nLastSend);
    X(nLastRecv);
    X(nTimeConnected);
    X(nTimeOffset);
    stats.addrName = GetAddrName();
    X(nVersion);
    {
        LOCK(cs_SubVer);
        X(cleanSubVer);
    }
    X(fInbound);
    X(nStartingHeight);
    {
        LOCK(cs_vSend);
        X(mapSendBytesPerMsgCmd);
        X(nSendBytes);
    }
    {
        LOCK(cs_vRecv);
        X(mapRecvBytesPerMsgCmd);
        X(nRecvBytes);
    }
    X(fWhitelisted);
    X(fRelayTxes);
    X(m_conn_type);
    stats.m_mapped_as = 0;
    stats.m_wants_addrv2 = m_wants_addrv2.load();
    stats.m_wtxid_relay = m_wtxid_relay.load();
    stats.m_txreconciliation = m_txreconciliation.load();

    // It is common for nodes with good ping times to suddenly become lagged,
    // due to a new block arriving or other large transfer.
    // Merely reporting pingtime might fool the caller into thinking the node was still responsive,
    // since pingtime does not update until the ping is complete, which might take a while.
    // So, if a ping is taking an unusually long time in flight,
    // the caller can immediately detect that this is happening.
    int64_t nPingUsecWait = 0;
    if ((0 != nPingNonceSent) && (0 != nPingUsecStart)) {
        nPingUsecWait = GetTimeMicros() - nPingUsecStart;
    }

    // Raw ping time is in microseconds, but show it to user as whole seconds (KristaTech users should be well used to small numbers with many decimal places by now :)
    stats.dPingTime = (((double)nPingUsecTime) / 1e6);
    stats.dPingWait = (((double)nPingUsecWait) / 1e6);

    // Leave string empty if addrLocal invalid (not filled in yet)
    CService addrLocalUnlocked = GetAddrLocal();
    stats.addrLocal = addrLocalUnlocked.IsValid() ? addrLocalUnlocked.ToString() : "";
}
#undef X

bool CNode::SendV2PacketLocked(const std::string& command, const std::vector<unsigned char>& data)
{
    if (!v2Cipher || !v2Cipher->IsInitialized()) return false;
    if (data.size() > MAX_PROTOCOL_MESSAGE_LENGTH || data.size() > 0xFFFFFFU - (1 + CMessageHeader::COMMAND_SIZE)) {
        LogPrint(BCLog::NET, "Oversized v2 message %s (%u bytes) peer=%d\n", SanitizeString(command), static_cast<unsigned int>(data.size()), id);
        return false;
    }
    std::vector<uint8_t> contents(1 + CMessageHeader::COMMAND_SIZE + data.size(), 0);
    contents[0] = 0; // long-form 12-byte command name
    std::memcpy(contents.data() + 1, command.data(), std::min<size_t>(command.size(), CMessageHeader::COMMAND_SIZE));
    if (!data.empty()) {
        std::memcpy(contents.data() + 1 + CMessageHeader::COMMAND_SIZE, data.data(), data.size());
    }
    std::vector<uint8_t> encrypted;
    if (!v2Cipher->Encrypt(contents, {}, false, encrypted)) {
        return false;
    }
    nSendSize += encrypted.size();
    mapSendBytesPerMsgCmd[command] += encrypted.size();
    vSendMsg.push_back(std::move(encrypted));
    return true;
}

size_t CNode::QueueCompleteRecvMessages(size_t receiveFloodSize)
{
    size_t nSizeAdded = 0;
    LOCK(cs_vRecv);
    auto it(vRecvMsg.begin());
    for (; it != vRecvMsg.end(); ++it) {
        if (!it->complete())
            break;
        nSizeAdded += it->vRecv.size() + CMessageHeader::HEADER_SIZE;
    }
    {
        LOCK(cs_vProcessMsg);
        vProcessMsg.splice(vProcessMsg.end(), vRecvMsg, vRecvMsg.begin(), it);
        nProcessQueueSize += nSizeAdded;
        fPauseRecv = nProcessQueueSize > receiveFloodSize;
    }
    return nSizeAdded;
}

bool CNode::ReceiveMsgBytes(const char* pch, unsigned int nBytes, bool& complete)
{
    complete = false;
    int64_t nTimeMicros = GetTimeMicros();
    LOCK(cs_vRecv);
    nLastRecv = nTimeMicros / 1000000;
    nRecvBytes += nBytes;

    static constexpr size_t MAX_PRE_HANDSHAKE_MSG_BYTES = 64 * 1024;
    const bool fPreHandshake = !fSuccessfullyConnected.load();

    // BIP324 v2 auto-detect / handshake / decryption path
    std::vector<char> fallbackV1;
    if (fV2AutoDetect || fV2Transport) {
        static constexpr size_t BIP324_HANDSHAKE_OVERHEAD =
            BIP324Cipher::EXPANSION + BIP324Cipher::ELLSWIFT_PUBKEY_LEN + 4095U + BIP324Cipher::GARBAGE_TERMINATOR_LEN;
        const size_t nV2Cap = fPreHandshake
            ? (MAX_PRE_HANDSHAKE_MSG_BYTES + BIP324_HANDSHAKE_OVERHEAD)
            : (static_cast<size_t>(MAX_PROTOCOL_MESSAGE_LENGTH) + BIP324Cipher::EXPANSION + 65536U);
        if (nBytes > nV2Cap || v2RecvBuf.size() > nV2Cap - nBytes) {
            LogPrint(BCLog::NET, "BIP324 receive buffer overflow peer=%d, disconnecting\n", id);
            return false;
        }
        v2RecvBuf.insert(v2RecvBuf.end(), reinterpret_cast<const uint8_t*>(pch), reinterpret_cast<const uint8_t*>(pch) + nBytes);
        nBytes = 0;

        if (fV2AutoDetect) {
            if (v2RecvBuf.size() < MESSAGE_START_SIZE) {
                return true;
            }
            if (std::memcmp(v2RecvBuf.data(), Params().MessageStart(), MESSAGE_START_SIZE) == 0) {
                // Legacy v1 plaintext peer detected: switch atomically under cs_vSend
                fallbackV1.assign(reinterpret_cast<const char*>(v2RecvBuf.data()), reinterpret_cast<const char*>(v2RecvBuf.data()) + v2RecvBuf.size());
                v2RecvBuf.clear();
                v2RecvBuf.shrink_to_fit();
                {
                    LOCK(cs_vSend);
                    fV2AutoDetect = false;
                    fV2Transport = false;
                    for (auto& pending : v2PendingSend) {
                        std::vector<unsigned char> serializedHeader;
                        uint256 hash = Hash(pending.second.data(), pending.second.data() + pending.second.size());
                        CMessageHeader hdr(Params().MessageStart(), pending.first.c_str(), pending.second.size());
                        std::memcpy(hdr.pchChecksum, hash.begin(), CMessageHeader::CHECKSUM_SIZE);
                        CVectorWriter{SER_NETWORK, INIT_PROTO_VERSION, serializedHeader, 0, hdr};
                        const size_t nTot = serializedHeader.size() + pending.second.size();
                        nSendSize += nTot;
                        mapSendBytesPerMsgCmd[pending.first] += nTot;
                        vSendMsg.push_back(std::move(serializedHeader));
                        if (!pending.second.empty()) vSendMsg.push_back(std::move(pending.second));
                    }
                    v2PendingSend.clear();
                    nV2PendingSendBytes = 0;
                }
                pch = fallbackV1.data();
                nBytes = static_cast<unsigned int>(fallbackV1.size());
            } else {
                LOCK(cs_vSend);
                fV2AutoDetect = false;
                fV2Transport = true;
                v2RecvState = V2RecvState::KEY_EXCHANGE;
                v2Cipher.reset(new BIP324Cipher());
                if (!v2Cipher->GenerateKey(&Params().MessageStart())) {
                    return false;
                }
            }
        }

        if (fV2Transport && v2RecvState == V2RecvState::KEY_EXCHANGE) {
            if (v2RecvBuf.size() < BIP324Cipher::ELLSWIFT_PUBKEY_LEN) {
                return true;
            }
            if (!v2Cipher->Initialize(v2RecvBuf.data(), !fInbound, Params().MessageStart())) {
                return false;
            }
            v2RecvBuf.erase(v2RecvBuf.begin(), v2RecvBuf.begin() + BIP324Cipher::ELLSWIFT_PUBKEY_LEN);
            {
                LOCK(cs_vSend);
                if (fInbound) {
                    const auto& pub = v2Cipher->GetOurPubKey();
                    vSendMsg.push_back(std::vector<unsigned char>(pub.begin(), pub.end()));
                    nSendSize += pub.size();
                }
                const auto& sendTerm = v2Cipher->GetSendGarbageTerminator();
                vSendMsg.push_back(std::vector<unsigned char>(sendTerm.begin(), sendTerm.end()));
                nSendSize += sendTerm.size();
                // Send BIP324 transport version packet (empty payload, empty aad since we sent 0 garbage bytes)
                std::vector<uint8_t> verPkt;
                if (!v2Cipher->Encrypt({}, {}, false, verPkt)) {
                    return false;
                }
                vSendMsg.push_back(std::move(verPkt));
                nSendSize += BIP324Cipher::EXPANSION;
                fV2HandshakeComplete = true;
                for (const auto& pending : v2PendingSend) {
                    if (!SendV2PacketLocked(pending.first, pending.second)) {
                        return false;
                    }
                }
                v2PendingSend.clear();
                nV2PendingSendBytes = 0;
            }
            v2RecvState = V2RecvState::GARBAGE_AND_TERMINATOR;
            fV2NeedsGarbageAAD = true;
            v2DecoyPackets = 0;
        }

        if (fV2Transport && v2RecvState == V2RecvState::GARBAGE_AND_TERMINATOR) {
            static constexpr size_t MAX_GARBAGE_LEN = 4095;
            const auto& recvTerm = v2Cipher->GetRecvGarbageTerminator();
            bool found = false;
            size_t termPos = 0;
            if (v2RecvBuf.size() >= recvTerm.size()) {
                const size_t scanLimit = std::min(v2RecvBuf.size() - recvTerm.size(), MAX_GARBAGE_LEN);
                for (size_t pos = 0; pos <= scanLimit; ++pos) {
                    if (std::memcmp(v2RecvBuf.data() + pos, recvTerm.data(), recvTerm.size()) == 0) {
                        found = true;
                        termPos = pos;
                        break;
                    }
                }
            }
            if (!found) {
                if (v2RecvBuf.size() > MAX_GARBAGE_LEN + recvTerm.size()) {
                    LogPrint(BCLog::NET, "BIP324 garbage terminator missing peer=%d\n", id);
                    return false;
                }
                return true;
            }
            v2RecvGarbage.assign(v2RecvBuf.begin(), v2RecvBuf.begin() + termPos);
            v2RecvBuf.erase(v2RecvBuf.begin(), v2RecvBuf.begin() + termPos + recvTerm.size());
            v2DecoyPackets = 0;
            v2ConsecutiveDecoys = 0;
            v2DecoyWindowStart = 0;
            v2DecoyWindowPackets = 0;
            v2DecoyWindowBytes = 0;
            v2RecvState = V2RecvState::VERSION_PACKET;
        }

        if (fV2Transport && (v2RecvState == V2RecvState::VERSION_PACKET || v2RecvState == V2RecvState::APPLICATION)) {
            size_t offset = 0;
            while (offset < v2RecvBuf.size()) {
                if (!v2HaveLen) {
                    if (v2RecvBuf.size() - offset < BIP324Cipher::LENGTH_LEN) break;
                    v2ExpectedLen = v2Cipher->DecryptLength(v2RecvBuf.data() + offset);
                    if (v2RecvState == V2RecvState::VERSION_PACKET && v2ExpectedLen > 65536) {
                        LogPrint(BCLog::NET, "Oversized v2 version packet from peer=%i, disconnecting\n", GetId());
                        return false;
                    }
                    if (!fSuccessfullyConnected.load() && v2ExpectedLen > MAX_PRE_HANDSHAKE_MSG_BYTES) {
                        LogPrint(BCLog::NET, "Oversized pre-handshake v2 message from peer=%i, disconnecting\n", GetId());
                        return false;
                    }
                    if (v2ExpectedLen > MAX_PROTOCOL_MESSAGE_LENGTH + 1 + CMessageHeader::COMMAND_SIZE) {
                        LogPrint(BCLog::NET, "Oversized v2 message from peer=%i, disconnecting", GetId());
                        return false;
                    }
                    offset += BIP324Cipher::LENGTH_LEN;
                    v2HaveLen = true;
                }
                const size_t bodyLen = BIP324Cipher::HEADER_LEN + v2ExpectedLen + FSChaCha20Poly1305::EXPANSION;
                if (v2RecvBuf.size() - offset < bodyLen) break;

                bool ignore = false;
                std::vector<uint8_t> contents;
                const std::vector<uint8_t>& aad = fV2NeedsGarbageAAD ? v2RecvGarbage : std::vector<uint8_t>();
                if (!v2Cipher->Decrypt(v2RecvBuf.data() + offset, bodyLen, aad, ignore, contents)) {
                    LogPrint(BCLog::NET, "BIP324 AEAD decryption failed peer=%d\n", id);
                    return false;
                }
                if (fV2NeedsGarbageAAD) {
                    fV2NeedsGarbageAAD = false;
                    v2RecvGarbage.clear();
                    v2RecvGarbage.shrink_to_fit();
                }
                offset += bodyLen;
                v2HaveLen = false;

                if (ignore) {
                    if (v2RecvState == V2RecvState::VERSION_PACKET && ++v2DecoyPackets > 64) {
                        LogPrint(BCLog::NET, "Too many BIP324 decoy packets during handshake peer=%d\n", id);
                        fDisconnect = true;
                        return false;
                    }
                    if (v2RecvState == V2RecvState::APPLICATION) {
                        if (++v2ConsecutiveDecoys > 64) {
                            LogPrint(BCLog::NET, "Too many consecutive BIP324 decoy packets peer=%d\n", id);
                            fDisconnect = true;
                            return false;
                        }
                        const int64_t now = GetTime();
                        if (v2DecoyWindowStart == 0 || now - v2DecoyWindowStart >= 60) {
                            v2DecoyWindowStart = now;
                            v2DecoyWindowPackets = 0;
                            v2DecoyWindowBytes = 0;
                        }
                        v2DecoyWindowPackets++;
                        v2DecoyWindowBytes += bodyLen + BIP324Cipher::LENGTH_LEN;
                        if (v2DecoyWindowPackets > 256 || v2DecoyWindowBytes > (4U * 1024U * 1024U)) {
                            LogPrint(BCLog::NET, "Exceeded BIP324 decoy rate budget peer=%d\n", id);
                            fDisconnect = true;
                            return false;
                        }
                    }
                    auto itOther = mapRecvBytesPerMsgCmd.find(NET_MESSAGE_COMMAND_OTHER);
                    if (itOther != mapRecvBytesPerMsgCmd.end()) itOther->second += bodyLen + BIP324Cipher::LENGTH_LEN;
                    continue;
                }

                if (v2RecvState == V2RecvState::VERSION_PACKET) {
                    v2DecoyPackets = 0;
                    v2ConsecutiveDecoys = 0;
                    v2DecoyWindowStart = 0;
                    v2DecoyWindowPackets = 0;
                    v2DecoyWindowBytes = 0;
                    v2RecvState = V2RecvState::APPLICATION;
                    LogPrint(BCLog::NET, "BIP324 v2 encrypted session established with peer=%d\n", id);
                    continue;
                }
                v2ConsecutiveDecoys = 0;

                if (contents.empty()) {
                    return false;
                }

                char cmdBuf[CMessageHeader::COMMAND_SIZE + 1] = {};
                size_t payloadOffset = 0;
                if (contents[0] == 0) {
                    if (contents.size() < 1 + CMessageHeader::COMMAND_SIZE) {
                        return false;
                    }
                    bool seenNul = false;
                    for (size_t k = 0; k < CMessageHeader::COMMAND_SIZE; ++k) {
                        const uint8_t ch = contents[1 + k];
                        if (ch == 0) {
                            seenNul = true;
                        } else if (seenNul || ch < 0x20 || ch > 0x7e) {
                            return false;
                        }
                        cmdBuf[k] = static_cast<char>(ch);
                    }
                    payloadOffset = 1 + CMessageHeader::COMMAND_SIZE;
                } else {
                    static const char* kShortIds[33] = {
                        nullptr, "addr", "block", "blocktxn", "cmpctblock", "feefilter", "filteradd",
                        "filterclear", "filterload", "getblocks", "getblocktxn", "getdata", "getheaders",
                        "headers", "inv", "mempool", "merkleblock", "notfound", "ping", "pong",
                        "sendcmpct", "tx", "getaddr", "sendheaders", "verack", "version",
                        nullptr, nullptr, nullptr, nullptr, nullptr, nullptr, nullptr
                    };
                    const uint8_t sid = contents[0];
                    if (sid > 32 || !kShortIds[sid]) {
                        return false;
                    }
                    std::strncpy(cmdBuf, kShortIds[sid], CMessageHeader::COMMAND_SIZE);
                    payloadOffset = 1;
                }

                const size_t payloadLen = contents.size() - payloadOffset;
                vRecvMsg.emplace_back(Params().MessageStart(), SER_NETWORK, INIT_PROTO_VERSION);
                CNetMessage& msg = vRecvMsg.back();
                msg.hdr = CMessageHeader(Params().MessageStart(), cmdBuf, static_cast<unsigned int>(payloadLen));
                msg.in_data = true;
                msg.nHdrPos = CMessageHeader::HEADER_SIZE;
                msg.nDataPos = static_cast<unsigned int>(payloadLen);
                msg.fValidatedChecksum = true;
                if (payloadLen > 0) {
                    msg.vRecv.write(reinterpret_cast<const char*>(contents.data() + payloadOffset), payloadLen);
                }
                mapMsgCmdSize::iterator i = mapRecvBytesPerMsgCmd.find(msg.hdr.GetCommand());
                if (i == mapRecvBytesPerMsgCmd.end())
                    i = mapRecvBytesPerMsgCmd.find(NET_MESSAGE_COMMAND_OTHER);
                assert(i != mapRecvBytesPerMsgCmd.end());
                i->second += bodyLen + BIP324Cipher::LENGTH_LEN;
                msg.nTime = nTimeMicros;
                complete = true;
            }
            if (offset > 0) {
                v2RecvBuf.erase(v2RecvBuf.begin(), v2RecvBuf.begin() + offset);
            }
            if (v2RecvBuf.empty() && v2RecvBuf.capacity() > 65536) {
                v2RecvBuf.shrink_to_fit();
            }
            return true;
        }
    }

    while (nBytes > 0) {
        // get current incomplete message, or create a new one
        if (vRecvMsg.empty() ||
            vRecvMsg.back().complete())
            vRecvMsg.push_back(CNetMessage(Params().MessageStart(), SER_NETWORK, INIT_PROTO_VERSION));

        CNetMessage& msg = vRecvMsg.back();

        // absorb network data
        int handled;
        if (!msg.in_data)
            handled = msg.readHeader(pch, nBytes);
        else
            handled = msg.readData(pch, nBytes);

        if (handled < 0)
            return false;

        if (msg.in_data && !fSuccessfullyConnected.load() && msg.hdr.nMessageSize > MAX_PRE_HANDSHAKE_MSG_BYTES) {
            LogPrint(BCLog::NET, "Oversized pre-handshake v1 message from peer=%i, disconnecting\n", GetId());
            return false;
        }
        if (msg.in_data && msg.hdr.nMessageSize > MAX_PROTOCOL_MESSAGE_LENGTH) {
            LogPrint(BCLog::NET, "Oversized message from peer=%i, disconnecting", GetId());
            return false;
        }

        pch += handled;
        nBytes -= handled;

        if (msg.complete()) {

            // Store received bytes per message command
            // to prevent a memory DOS, only allow valid commands
            mapMsgCmdSize::iterator i = mapRecvBytesPerMsgCmd.find(msg.hdr.GetCommand());
            if (i == mapRecvBytesPerMsgCmd.end())
                i = mapRecvBytesPerMsgCmd.find(NET_MESSAGE_COMMAND_OTHER);
            assert(i != mapRecvBytesPerMsgCmd.end());
            i->second += msg.hdr.nMessageSize + CMessageHeader::HEADER_SIZE;

            msg.nTime = nTimeMicros;
            complete = true;
        }
    }

    return true;
}

void CNode::SetSendVersion(int nVersionIn)
{
    // Send version may only be changed in the version message, and
    // only one version message is allowed per session. We can therefore
    // treat this value as const and even atomic as long as it's only used
    // once a version message has been successfully processed. Any attempt to
    // set this twice is an error.
    if (nSendVersion != 0) {
        error("Send version already set for node: %i. Refusing to change from %i to %i", id, nSendVersion, nVersionIn);
    } else {
        nSendVersion = nVersionIn;
    }
}

int CNode::GetSendVersion() const
{
    // The send version should always be explicitly set to
    // INIT_PROTO_VERSION rather than using this value until SetSendVersion
    // has been called.
    if (nSendVersion == 0) {
        error("Requesting unset send version for node: %i. Using %i", id, INIT_PROTO_VERSION);
        return INIT_PROTO_VERSION;
    }
    return nSendVersion;
}

int CNetMessage::readHeader(const char* pch, unsigned int nBytes)
{
    // copy data to temporary parsing buffer
    unsigned int nRemaining = 24 - nHdrPos;
    unsigned int nCopy = std::min(nRemaining, nBytes);

    memcpy(&hdrbuf[nHdrPos], pch, nCopy);
    nHdrPos += nCopy;

    // if header incomplete, exit
    if (nHdrPos < 24)
        return nCopy;

    // deserialize to CMessageHeader
    try {
        hdrbuf >> hdr;
    } catch (const std::exception&) {
        return -1;
    }

    // reject messages larger than MAX_SIZE
    if (hdr.nMessageSize > MAX_SIZE)
        return -1;

    // switch state to reading message data
    in_data = true;

    return nCopy;
}

int CNetMessage::readData(const char* pch, unsigned int nBytes)
{
    unsigned int nRemaining = hdr.nMessageSize - nDataPos;
    unsigned int nCopy = std::min(nRemaining, nBytes);

    if (vRecv.size() < nDataPos + nCopy) {
        // Allocate up to 256 KiB ahead, but never more than the total message size.
        vRecv.resize(std::min(hdr.nMessageSize, nDataPos + nCopy + 256 * 1024));
    }

    memcpy(&vRecv[nDataPos], pch, nCopy);
    nDataPos += nCopy;

    return nCopy;
}


// requires LOCK(cs_vSend)
size_t CConnman::SocketSendData(CNode* pnode)
{
    auto it = pnode->vSendMsg.begin();
    size_t nSentSize = 0;

    while (it != pnode->vSendMsg.end()) {
        const auto& data = *it;
        assert(data.size() > pnode->nSendOffset);
        int nBytes = 0;
        {
            LOCK(pnode->cs_hSocket);
            if (pnode->hSocket == INVALID_SOCKET)
                break;
            nBytes = send(pnode->hSocket, reinterpret_cast<const char*>(data.data()) + pnode->nSendOffset, data.size() - pnode->nSendOffset, MSG_NOSIGNAL | MSG_DONTWAIT);
        }
        if (nBytes > 0) {
            pnode->nLastSend = GetTime();
            pnode->nSendBytes += nBytes;
            pnode->nSendOffset += nBytes;
            nSentSize += nBytes;
            if (pnode->nSendOffset == data.size()) {
                pnode->nSendOffset = 0;
                pnode->nSendSize -= data.size();
                pnode->fPauseSend = (pnode->nSendSize + pnode->nV2PendingSendBytes) > nSendBufferMaxSize;
                it++;
            } else {
                // could not send full message; stop sending more
                break;
            }
        } else {
            if (nBytes < 0) {
                // error
                int nErr = WSAGetLastError();
                if (nErr != WSAEWOULDBLOCK && nErr != WSAEMSGSIZE && nErr != WSAEINTR && nErr != WSAEINPROGRESS) {
                    LogPrintf("socket send error %s\n", NetworkErrorString(nErr));
                    pnode->CloseSocketDisconnect();
                }
            }
            // couldn't send anything at all
            break;
        }
    }

    if (it == pnode->vSendMsg.end()) {
        assert(pnode->nSendOffset == 0);
        assert(pnode->nSendSize == 0);
    }
    pnode->vSendMsg.erase(pnode->vSendMsg.begin(), it);
    return nSentSize;
}

void CheckOffsetDisconnectedPeers(const CNetAddr& ip)
{
    int nConnections = 0;
    if (g_connman) {
        g_connman->ForEachNode([&nConnections](CNode* pnode) {
            if (pnode->fSuccessfullyConnected)
                nConnections++;
            if (nConnections == ENOUGH_CONNECTIONS)
                return;
        });
    }

    // Not enough connections. Insert peer.
    static std::set<CNetAddr> setOffsetDisconnectedPeers;
    setOffsetDisconnectedPeers.insert(ip);
    if (setOffsetDisconnectedPeers.size() >= MAX_TIMEOFFSET_DISCONNECTIONS) {
        // clear the set
        setOffsetDisconnectedPeers.clear();
        // Trigger the warning
        std::string strWarn1 = _("Peers are being disconnected due time differences.");
        std::string strWarn2 = _("Please check that your computer's date and time are correct! If your clock is wrong KristaTech will not work properly.");

        LogPrintf("*** Warning: %s %s\n", strWarn1, strWarn2);

        // static int64_t nLastGUINotif = 0;
        // int64_t now = GetTime();
        // if (nLastGUINotif + 40 < now) { // Notify the GUI if needed.
        //     nLastGUINotif = now;
        //     uiInterface.ThreadSafeMessageBox(strprintf("%s\n\n%s", strWarn1, strWarn2), _("Warning"), CClientUIInterface::MSG_ERROR);
        // }
    }
}

struct NodeEvictionCandidate
{
    NodeId id;
    int64_t nTimeConnected;
    int64_t nMinPingUsecTime;
    CAddress addr;
    uint64_t nKeyedNetGroup;
};

static bool ReverseCompareNodeMinPingTime(const NodeEvictionCandidate &a, const NodeEvictionCandidate &b)
{
    return a.nMinPingUsecTime > b.nMinPingUsecTime;
}

static bool ReverseCompareNodeTimeConnected(const NodeEvictionCandidate &a, const NodeEvictionCandidate &b)
{
    return a.nTimeConnected > b.nTimeConnected;
}

static bool CompareNetGroupKeyed(const NodeEvictionCandidate &a, const NodeEvictionCandidate &b) {
    return a.nKeyedNetGroup < b.nKeyedNetGroup;
};

/** Try to find a connection to evict when the node is full.
 *  Extreme care must be taken to avoid opening the node to attacker
 *   triggered network partitioning.
 *  The strategy used here is to protect a small number of peers
 *   for each of several distinct characteristics which are difficult
 *   to forge.  In order to partition a node the attacker must be
 *   simultaneously better at all of them than honest peers.
 */
bool CConnman::AttemptToEvictConnection(bool fPreferNewConnection)
{
    std::vector<NodeEvictionCandidate> vEvictionCandidates;
    {
        LOCK(cs_vNodes);

        for (CNode *node : vNodes) {
            if (node->fWhitelisted)
                continue;
            if (!node->fInbound)
                continue;
            if (node->fDisconnect)
                continue;
            NodeEvictionCandidate candidate = {node->id, node->nTimeConnected, node->nMinPingUsecTime, node->addr, node->nKeyedNetGroup};
            vEvictionCandidates.push_back(candidate);
        }
    }

    if (vEvictionCandidates.empty()) return false;

    // Protect connections with certain characteristics

    // Deterministically select 4 peers to protect by netgroup.
    // An attacker cannot predict which netgroups will be protected
    std::sort(vEvictionCandidates.begin(), vEvictionCandidates.end(), CompareNetGroupKeyed);
    vEvictionCandidates.erase(vEvictionCandidates.end() - std::min(4, static_cast<int>(vEvictionCandidates.size())), vEvictionCandidates.end());

    if (vEvictionCandidates.empty()) return false;

    // Protect the 8 nodes with the lowest minimum ping time.
    // An attacker cannot manipulate this metric without physically moving nodes closer to the target.
    std::sort(vEvictionCandidates.begin(), vEvictionCandidates.end(), ReverseCompareNodeMinPingTime);
    vEvictionCandidates.erase(vEvictionCandidates.end() - std::min(8, static_cast<int>(vEvictionCandidates.size())), vEvictionCandidates.end());

    if (vEvictionCandidates.empty()) return false;

    // Protect the half of the remaining nodes which have been connected the longest.
    // This replicates the non-eviction implicit behavior, and precludes attacks that start later.
    std::sort(vEvictionCandidates.begin(), vEvictionCandidates.end(), ReverseCompareNodeTimeConnected);
    vEvictionCandidates.erase(vEvictionCandidates.end() - static_cast<int>(vEvictionCandidates.size() / 2), vEvictionCandidates.end());

    if (vEvictionCandidates.empty()) return false;

    // Identify the network group with the most connections and youngest member.
    // (vEvictionCandidates is already sorted by reverse connect time)
    uint64_t naMostConnections;
    unsigned int nMostConnections = 0;
    int64_t nMostConnectionsTime = 0;
    std::map<uint64_t, std::vector<NodeEvictionCandidate> > mapAddrCounts;
    for (const NodeEvictionCandidate& node : vEvictionCandidates) {
        mapAddrCounts[node.nKeyedNetGroup].push_back(node);
        int64_t grouptime = mapAddrCounts[node.nKeyedNetGroup][0].nTimeConnected;
        size_t groupsize = mapAddrCounts[node.nKeyedNetGroup].size();
        if (groupsize > nMostConnections || (groupsize == nMostConnections && grouptime > nMostConnectionsTime)) {
            nMostConnections = groupsize;
            nMostConnectionsTime = grouptime;
            naMostConnections = node.nKeyedNetGroup;
        }
    }

    // Reduce to the network group with the most connections
    vEvictionCandidates = std::move(mapAddrCounts[naMostConnections]);

    // Do not disconnect peers if there is only 1 connection from their network group
    if (vEvictionCandidates.size() <= 1)
        // unless we prefer the new connection (for whitelisted peers)
        if (!fPreferNewConnection)
            return false;

    // Disconnect from the network group with the most connections
    NodeId evicted = vEvictionCandidates.front().id;
    LOCK(cs_vNodes);
    for(std::vector<CNode*>::const_iterator it(vNodes.begin()); it != vNodes.end(); ++it) {
        if ((*it)->GetId() == evicted) {
            (*it)->fDisconnect = true;
            return true;
        }
    }
    return false;
}

void CConnman::AcceptConnection(const ListenSocket& hListenSocket) {
    struct sockaddr_storage sockaddr;
    socklen_t len = sizeof(sockaddr);
    SOCKET hSocket = accept(hListenSocket.socket, (struct sockaddr*)&sockaddr, &len);
    CAddress addr;
    int nInbound = 0;
    int nMaxInbound = nMaxConnections - (nMaxOutbound + nMaxBlockRelay + nMaxFeeler);
    if (nMaxInbound <= 0) {
        if (hSocket != INVALID_SOCKET) {
            CloseSocket(hSocket);
        }
        return;
    }

    if (hSocket != INVALID_SOCKET)
        if (!addr.SetSockAddr((const struct sockaddr*)&sockaddr))
            LogPrintf("Warning: Unknown socket family\n");

    bool whitelisted = hListenSocket.whitelisted || IsWhitelistedRange(addr);
    {
        LOCK(cs_vNodes);
        for (CNode* pnode : vNodes)
            if (pnode->fInbound && !pnode->fDisconnect)
                nInbound++;
    }

    if (hSocket == INVALID_SOCKET) {
        int nErr = WSAGetLastError();
        if (nErr != WSAEWOULDBLOCK)
            LogPrintf("socket error accept failed: %s\n", NetworkErrorString(nErr));
        return;
    }

    if (!IsSelectableSocket(hSocket)) {
        LogPrintf("connection from %s dropped: non-selectable socket\n", addr.ToString());
        CloseSocket(hSocket);
        return;
    }

    if (IsBanned(addr) && !whitelisted) {
        LogPrintf("connection from %s dropped (banned)\n", addr.ToString());
        CloseSocket(hSocket);
        return;
    }

    if (nInbound >= nMaxInbound) {
        if (!AttemptToEvictConnection(whitelisted)) {
            // No connection to evict, disconnect the new connection
            LogPrint(BCLog::NET, "failed to find an eviction candidate - connection dropped (full)\n");
            CloseSocket(hSocket);
            return;
        }
        LogPrint(BCLog::NET, "1 connection evicted\n");
    }

    SetSocketKeepAlive(hSocket);

    NodeId id = GetNewNodeId();
    uint64_t nonce = GetDeterministicRandomizer(RANDOMIZER_ID_LOCALHOSTNONCE).Write(id).Finalize();

    CNode* pnode = new CNode(id, nLocalServices, GetBestHeight(), hSocket, addr, CalculateKeyedNetGroup(addr), nonce, "", true);
    if (GetBoolArg("-v2transport", true)) {
        pnode->fV2AutoDetect = true;
    }
    pnode->AddRef();
    pnode->fWhitelisted = whitelisted;
    GetNodeSignals().InitializeNode(pnode, *this);

    LogPrint(BCLog::NET, "connection from %s accepted\n", addr.ToString());

    {
        LOCK(cs_vNodes);
        vNodes.push_back(pnode);
    }
}

void CConnman::ThreadSocketHandler()
{
    unsigned int nPrevNodeCount = 0;
    while (!interruptNet) {
        //
        // Disconnect nodes
        //
        {
            LOCK(cs_vNodes);
            // Disconnect unused nodes
            std::vector<CNode*> vNodesCopy = vNodes;
            for (CNode* pnode : vNodesCopy) {
                if (pnode->fDisconnect) {
                    // remove from vNodes
                    vNodes.erase(remove(vNodes.begin(), vNodes.end(), pnode), vNodes.end());

                    // release outbound grant (if any)
                    pnode->grantOutbound.Release();

                    // close socket and cleanup
                    pnode->CloseSocketDisconnect();

                    // hold in disconnected pool until all refs are released
                    if (pnode->fNetworkNode || pnode->fInbound)
                        pnode->Release();
                    vNodesDisconnected.push_back(pnode);
                }
            }
        }
        {
            // Delete disconnected nodes
            std::list<CNode*> vNodesDisconnectedCopy = vNodesDisconnected;
            for (CNode* pnode : vNodesDisconnectedCopy) {
                // wait until threads are done using it
                if (pnode->GetRefCount() <= 0) {
                    bool fDelete = false;
                    {
                        TRY_LOCK(pnode->cs_vSend, lockSend);
                        if (lockSend) {
                                TRY_LOCK(pnode->cs_inventory, lockInv);
                                if (lockInv)
                                    fDelete = true;
                        }
                    }
                    if (fDelete) {
                        vNodesDisconnected.remove(pnode);
                        DeleteNode(pnode);
                    }
                }
            }
        }
        size_t vNodesSize;
        {
            LOCK(cs_vNodes);
            vNodesSize = vNodes.size();
        }
        if(vNodesSize != nPrevNodeCount) {
            nPrevNodeCount = vNodesSize;
            if(clientInterface)
                clientInterface->NotifyNumConnectionsChanged(nPrevNodeCount);
        }

        //
        // Find which sockets have data to receive
        //
        std::vector<CNode*> vNodesCopy;
        struct NodesRefGuard {
            CConnman& connman;
            std::vector<CNode*>& nodes;
            NodesRefGuard(CConnman& connmanIn, std::vector<CNode*>& nodesIn) : connman(connmanIn), nodes(nodesIn) {}
            ~NodesRefGuard() {
                if (!nodes.empty()) {
                    LOCK(connman.cs_vNodes);
                    for (CNode* pnode : nodes)
                        pnode->Release();
                }
            }
        } nodesGuard(*this, vNodesCopy);

#ifdef USE_POLL
        std::vector<pollfd> pfds;
        std::vector<int> vListenPollIdx(vhListenSocket.size(), -1);
        std::vector<int> vNodePollIdx;
        int nPoll = 0;
        {
            LOCK(cs_vNodes);
            pfds.reserve(vhListenSocket.size() + vNodes.size());
            for (size_t i = 0; i < vhListenSocket.size(); ++i) {
                const ListenSocket& hListenSocket = vhListenSocket[i];
                if (hListenSocket.socket != INVALID_SOCKET) {
                    pollfd pfd;
                    pfd.fd = static_cast<int>(hListenSocket.socket);
                    pfd.events = POLLIN;
                    pfd.revents = 0;
                    vListenPollIdx[i] = static_cast<int>(pfds.size());
                    pfds.push_back(pfd);
                }
            }
            vNodesCopy = vNodes;
            vNodePollIdx.assign(vNodesCopy.size(), -1);
            for (size_t i = 0; i < vNodesCopy.size(); ++i) {
                CNode* pnode = vNodesCopy[i];
                pnode->AddRef();

                // Implement the following logic:
                // * If there is data to send, select() for sending data. As this only
                //   happens when optimistic write failed, we choose to first drain the
                //   write buffer in this case before receiving more. This avoids
                //   needlessly queueing received data, if the remote peer is not themselves
                //   receiving data. This means properly utilizing TCP flow control signalling.
                // * Otherwise, if there is space left in the receive buffer, select() for
                //   receiving data.
                // * Hand off all complete messages to the processor, to be handled without
                //   blocking here.

                bool select_recv = !pnode->fPauseRecv;
                bool select_send;
                {
                    LOCK(pnode->cs_vSend);
                    select_send = !pnode->vSendMsg.empty();
                }

                LOCK(pnode->cs_hSocket);
                if (pnode->hSocket == INVALID_SOCKET)
                    continue;

                pollfd pfd;
                pfd.fd = static_cast<int>(pnode->hSocket);
                pfd.events = static_cast<short>(select_send ? POLLOUT : (select_recv ? POLLIN : 0));
                pfd.revents = 0;
                vNodePollIdx[i] = static_cast<int>(pfds.size());
                pfds.push_back(pfd);
            }
        }

        if (pfds.empty()) {
            if (!interruptNet.sleep_for(std::chrono::milliseconds(50)))
                return;
        } else {
            nPoll = poll(pfds.data(), static_cast<nfds_t>(pfds.size()), 50);
            if (interruptNet)
                return;

            if (nPoll == SOCKET_ERROR) {
                int nErr = WSAGetLastError();
                if (nErr != WSAEINTR) {
                    LogPrintf("socket poll error %s\n", NetworkErrorString(nErr));
                }
                if (!interruptNet.sleep_for(std::chrono::milliseconds(50)))
                    return;
            }
        }

        //
        // Accept new connections (and drop errored listen sockets to prevent 100% CPU poll spins)
        //
        if (nPoll > 0) {
            for (size_t i = 0; i < vhListenSocket.size(); ++i) {
                ListenSocket& hListenSocket = vhListenSocket[i];
                const int pIdx = vListenPollIdx[i];
                if (hListenSocket.socket != INVALID_SOCKET && pIdx >= 0) {
                    const short rev = pfds[pIdx].revents;
                    if (rev & (POLLERR | POLLHUP | POLLNVAL)) {
                        LogPrintf("listen socket error (revents=0x%x), closing listener\n", static_cast<unsigned int>(rev));
                        CloseSocket(hListenSocket.socket);
                        hListenSocket.socket = INVALID_SOCKET;
                        continue;
                    }
                    if (rev & POLLIN) {
                        AcceptConnection(hListenSocket);
                    }
                }
            }
        }
#else
        struct timeval timeout;
        timeout.tv_sec = 0;
        timeout.tv_usec = 50000; // frequency to poll pnode->vSend

        fd_set fdsetRecv;
        fd_set fdsetSend;
        fd_set fdsetError;
        FD_ZERO(&fdsetRecv);
        FD_ZERO(&fdsetSend);
        FD_ZERO(&fdsetError);
        SOCKET hSocketMax = 0;
        bool have_fds = false;

        for (const ListenSocket& hListenSocket : vhListenSocket) {
            if (hListenSocket.socket != INVALID_SOCKET) {
                FD_SET(hListenSocket.socket, &fdsetRecv);
                hSocketMax = std::max(hSocketMax, hListenSocket.socket);
                have_fds = true;
            }
        }

        {
            LOCK(cs_vNodes);
            for (CNode* pnode : vNodes) {
                // Implement the following logic:
                // * If there is data to send, select() for sending data. As this only
                //   happens when optimistic write failed, we choose to first drain the
                //   write buffer in this case before receiving more. This avoids
                //   needlessly queueing received data, if the remote peer is not themselves
                //   receiving data. This means properly utilizing TCP flow control signalling.
                // * Otherwise, if there is space left in the receive buffer, select() for
                //   receiving data.
                // * Hand off all complete messages to the processor, to be handled without
                //   blocking here.

                bool select_recv = !pnode->fPauseRecv;
                bool select_send;
                {
                    LOCK(pnode->cs_vSend);
                    select_send = !pnode->vSendMsg.empty();
                }

                LOCK(pnode->cs_hSocket);
                if (pnode->hSocket == INVALID_SOCKET)
                    continue;

                FD_SET(pnode->hSocket, &fdsetError);
                hSocketMax = std::max(hSocketMax, pnode->hSocket);
                have_fds = true;

                if (select_send) {
                    FD_SET(pnode->hSocket, &fdsetSend);
                    continue;
                }
                if (select_recv) {
                    FD_SET(pnode->hSocket, &fdsetRecv);
                }
            }
        }

        int nSelect = select(have_fds ? hSocketMax + 1 : 0,
                             &fdsetRecv, &fdsetSend, &fdsetError, &timeout);
        if (interruptNet)
            return;

        if (nSelect == SOCKET_ERROR) {
            if (have_fds) {
                int nErr = WSAGetLastError();
                LogPrintf("socket select error %s\n", NetworkErrorString(nErr));
                for (unsigned int i = 0; i <= hSocketMax; i++)
                    FD_SET(i, &fdsetRecv);
            }
            FD_ZERO(&fdsetSend);
            FD_ZERO(&fdsetError);
            if (!interruptNet.sleep_for(std::chrono::milliseconds(timeout.tv_usec/1000)))
                return;
        }

        //
        // Accept new connections
        //
        for (const ListenSocket& hListenSocket : vhListenSocket) {
            if (hListenSocket.socket != INVALID_SOCKET && FD_ISSET(hListenSocket.socket, &fdsetRecv)) {
                AcceptConnection(hListenSocket);
            }
        }
        {
            LOCK(cs_vNodes);
            vNodesCopy = vNodes;
            for (CNode* pnode : vNodesCopy)
                pnode->AddRef();
        }
#endif

        //
        // Service each socket
        //
        for (size_t nodeIdx = 0; nodeIdx < vNodesCopy.size(); ++nodeIdx) {
            CNode* pnode = vNodesCopy[nodeIdx];
            if (interruptNet)
                return;

            //
            // Receive
            //
            bool recvSet = false;
            bool sendSet = false;
            bool errorSet = false;
            {
                LOCK(pnode->cs_hSocket);
                if (pnode->hSocket == INVALID_SOCKET)
                    continue;
#ifdef USE_POLL
                const int pIdx = (nPoll > 0 && nodeIdx < vNodePollIdx.size()) ? vNodePollIdx[nodeIdx] : -1;
                const short rev = (pIdx >= 0) ? pfds[pIdx].revents : 0;
                recvSet = (rev & POLLIN) != 0;
                sendSet = (rev & POLLOUT) != 0;
                errorSet = (rev & (POLLERR | POLLHUP | POLLNVAL)) != 0;
#else
                recvSet = FD_ISSET(pnode->hSocket, &fdsetRecv);
                sendSet = FD_ISSET(pnode->hSocket, &fdsetSend);
                errorSet = FD_ISSET(pnode->hSocket, &fdsetError);
#endif
            }
            if (recvSet || errorSet) {
                {
                    {
                        // typical socket buffer is 8K-64K
                        char pchBuf[0x10000];
                        int nBytes = 0;
                        {
                            LOCK(pnode->cs_hSocket);
                            if (pnode->hSocket == INVALID_SOCKET)
                                continue;
                            nBytes = recv(pnode->hSocket, pchBuf, sizeof(pchBuf), MSG_DONTWAIT);
                        }
                        if (nBytes > 0) {
                            bool notify = false;
                            if (!pnode->ReceiveMsgBytes(pchBuf, nBytes, notify))
                                pnode->CloseSocketDisconnect();
                            RecordBytesRecv(nBytes);
                            if (notify) {
                                pnode->QueueCompleteRecvMessages(nReceiveFloodSize);
                                WakeMessageHandler();
                            }
                        } else if (nBytes == 0) {
                            // socket closed gracefully
                            if (!pnode->fDisconnect)
                                LogPrint(BCLog::NET, "socket closed\n");
                            pnode->CloseSocketDisconnect();
                        } else if (nBytes < 0) {
                            // error
                            int nErr = WSAGetLastError();
                            if (nErr != WSAEWOULDBLOCK && nErr != WSAEMSGSIZE && nErr != WSAEINTR && nErr != WSAEINPROGRESS) {
                                if (!pnode->fDisconnect)
                                    LogPrintf("socket recv error %s\n", NetworkErrorString(nErr));
                                pnode->CloseSocketDisconnect();
                            }
                        }
                    }
                }
            }

            //
            // Send
            //
            if (sendSet) {
                LOCK(pnode->cs_vSend);
                size_t nBytes = SocketSendData(pnode);
                if (nBytes)
                    RecordBytesSent(nBytes);
            }

            //
            // Inactivity checking
            //
            int64_t nTime = GetTime();
            if (nTime - pnode->nTimeConnected > 60) {
                if (pnode->nVersion == 0) {
                    LogPrint(BCLog::NET, "socket no version handshake in first 60 seconds from %d\n", pnode->id);
                    pnode->fDisconnect = true;
                } else if (pnode->nLastRecv == 0 || pnode->nLastSend == 0) {
                    LogPrint(BCLog::NET, "socket no message in first 60 seconds, %d %d from %d\n", pnode->nLastRecv != 0, pnode->nLastSend != 0, pnode->id);
                    pnode->fDisconnect = true;
                } else if (nTime - pnode->nLastSend > TIMEOUT_INTERVAL) {
                    LogPrintf("socket sending timeout: %is\n", nTime - pnode->nLastSend);
                    pnode->fDisconnect = true;
                } else if (nTime - pnode->nLastRecv > (pnode->nVersion > BIP0031_VERSION ? TIMEOUT_INTERVAL : 90 * 60)) {
                    LogPrintf("socket receive timeout: %is\n", nTime - pnode->nLastRecv);
                    pnode->fDisconnect = true;
                } else if (pnode->nPingNonceSent && pnode->nPingUsecStart + TIMEOUT_INTERVAL * 1000000 < GetTimeMicros()) {
                    LogPrintf("ping timeout: %fs\n", 0.000001 * (GetTimeMicros() - pnode->nPingUsecStart));
                    pnode->fDisconnect = true;
                } else {
                    size_t nPendingSend = 0;
                    {
                        LOCK(pnode->cs_vSend);
                        nPendingSend = pnode->nSendSize;
                    }
                    std::string strStallReason;
                    if (IsPeerPingOrSendStalled(nTime, GetTimeMicros(), pnode->nLastSend, pnode->nLastRecv,
                                                pnode->nPingNonceSent, pnode->nPingUsecStart, nPendingSend, &strStallReason)) {
                        LogPrintf("%s peer=%d\n", strStallReason, pnode->id);
                        pnode->fDisconnect = true;
                    }
                }
            }
        }
    }
}

void CConnman::WakeMessageHandler()
{
    {
        std::lock_guard<std::mutex> lock(mutexMsgProc);
        fMsgProcWake = true;
    }
    condMsgProc.notify_one();
}


#ifdef USE_UPNP
void ThreadMapPort()
{
    std::string port = strprintf("%u", GetListenPort());
    const char* multicastif = 0;
    const char* minissdpdpath = 0;
    struct UPNPDev* devlist = 0;
    char lanaddr[64];

#ifndef UPNPDISCOVER_SUCCESS
    /* miniupnpc 1.5 */
    devlist = upnpDiscover(2000, multicastif, minissdpdpath, 0);
#elif MINIUPNPC_API_VERSION < 14
    /* miniupnpc 1.6 */
    int error = 0;
    devlist = upnpDiscover(2000, multicastif, minissdpdpath, 0, 0, &error);
#else
    /* miniupnpc 1.9.20150730 */
    int error = 0;
    devlist = upnpDiscover(2000, multicastif, minissdpdpath, 0, 0, 2, &error);
#endif

    struct UPNPUrls urls;
    struct IGDdatas data;
    int r;

#if MINIUPNPC_API_VERSION >= 18
    char wanaddr[64];
    r = UPNP_GetValidIGD(devlist, &urls, &data, lanaddr, sizeof(lanaddr), wanaddr, sizeof(wanaddr));
#else
    r = UPNP_GetValidIGD(devlist, &urls, &data, lanaddr, sizeof(lanaddr));
#endif
    if (r == 1) {
        if (fDiscover) {
            char externalIPAddress[40];
            r = UPNP_GetExternalIPAddress(urls.controlURL, data.first.servicetype, externalIPAddress);
            if (r != UPNPCOMMAND_SUCCESS)
                LogPrintf("UPnP: GetExternalIPAddress() returned %d\n", r);
            else {
                if (externalIPAddress[0]) {
                    CNetAddr resolved;
                    if (LookupHost(externalIPAddress, resolved, false)) {
                        LogPrintf("UPnP: ExternalIPAddress = %s\n", resolved.ToString().c_str());
                        AddLocal(resolved, LOCAL_UPNP);
                    }
                } else
                    LogPrintf("UPnP: GetExternalIPAddress failed.\n");
            }
        }

        std::string strDesc = "KristaTech " + FormatFullVersion();

        try {
            while (true) {
#ifndef UPNPDISCOVER_SUCCESS
                /* miniupnpc 1.5 */
                r = UPNP_AddPortMapping(urls.controlURL, data.first.servicetype,
                    port.c_str(), port.c_str(), lanaddr, strDesc.c_str(), "TCP", 0);
#else
                /* miniupnpc 1.6 */
                r = UPNP_AddPortMapping(urls.controlURL, data.first.servicetype,
                    port.c_str(), port.c_str(), lanaddr, strDesc.c_str(), "TCP", 0, "0");
#endif

                if (r != UPNPCOMMAND_SUCCESS)
                    LogPrintf("AddPortMapping(%s, %s, %s) failed with code %d (%s)\n",
                        port, port, lanaddr, r, strupnperror(r));
                else
                    LogPrintf("UPnP Port Mapping successful.\n");
                ;

                MilliSleep(20 * 60 * 1000); // Refresh every 20 minutes
            }
        } catch (const boost::thread_interrupted&) {
            r = UPNP_DeletePortMapping(urls.controlURL, data.first.servicetype, port.c_str(), "TCP", 0);
            LogPrintf("UPNP_DeletePortMapping() returned : %d\n", r);
            freeUPNPDevlist(devlist);
            devlist = 0;
            FreeUPNPUrls(&urls);
            throw;
        }
    } else {
        LogPrintf("No valid UPnP IGDs found\n");
        freeUPNPDevlist(devlist);
        devlist = 0;
        if (r != 0)
            FreeUPNPUrls(&urls);
    }
}

void MapPort(bool fUseUPnP)
{
    static boost::thread* upnp_thread = NULL;

    if (fUseUPnP) {
        if (upnp_thread) {
            upnp_thread->interrupt();
            upnp_thread->join();
            delete upnp_thread;
        }
        upnp_thread = new boost::thread(boost::bind(&TraceThread<void (*)()>, "upnp", &ThreadMapPort));
    } else if (upnp_thread) {
        upnp_thread->interrupt();
        upnp_thread->join();
        delete upnp_thread;
        upnp_thread = NULL;
    }
}

#else
void MapPort(bool)
{
    // Intentionally left blank.
}
#endif

static std::string GetDNSHost(const CDNSSeedData& data, ServiceFlags* requiredServiceBits)
{
    //use default host for non-filter-capable seeds or if we use the default service bits (NODE_NETWORK)
    if (!data.supportsServiceBitsFiltering || *requiredServiceBits == NODE_NETWORK) {
        *requiredServiceBits = NODE_NETWORK;
        return data.host;
    }

    return strprintf("x%x.%s", *requiredServiceBits, data.host);
}


void CConnman::ThreadDNSAddressSeed()
{
    // goal: only query DNS seeds if address need is acute
    if ((addrman.size() > 0) &&
        (!GetBoolArg("-forcednsseed", DEFAULT_FORCEDNSSEED))) {
        if (!interruptNet.sleep_for(std::chrono::seconds(11)))
            return;

        LOCK(cs_vNodes);
        if (vNodes.size() >= 2) {
            LogPrintf("P2P peers available. Skipped DNS seeding.\n");
            return;
        }
    }
    
    std::vector<CDNSSeedData> vPeers(Params().DNSSeeds());

    LogPrintf("Loading addresses from DNS seeds (could take a while)\n");

    int found = 0;

    for (const CDNSSeedData& seed : vPeers) {
        if(stopping) return;
        if (HaveNameProxy()) {
            AddOneShot(seed.host);
        } else {
            std::vector<CNetAddr> vIPs;
            std::vector<CAddress> vAdd;
            ServiceFlags requiredServiceBits = nRelevantServices;
            if (LookupHost(GetDNSHost(seed, &requiredServiceBits).c_str(), vIPs, 0, true)) {
                for (CNetAddr& ip : vIPs) {
                    if(stopping) return;
                    int nOneDay = 24 * 3600;
                    CAddress addr = CAddress(CService(ip, Params().GetDefaultPort()), requiredServiceBits);
                    addr.nTime = GetTime() - 3 * nOneDay - GetRand(4 * nOneDay); // use a random age between 3 and 7 days old
                    vAdd.push_back(addr);
                    found++;
                }
            }
            // TODO: The seed name resolve may fail, yielding an IP of [::], which results in
            // addrman assigning the same source to results from different seeds.
            // This should switch to a hard-coded stable dummy IP for each seed name, so that the
            // resolve is not required at all.
            if (!vIPs.empty()) {
                CService seedSource;
                if(stopping) return;
                Lookup(seed.name.c_str(), seedSource, 0, true);
                addrman.Add(vAdd, seedSource);
            }
        }
    }

    LogPrintf("%d addresses found from DNS seeds\n", found);
}

void CConnman::DumpAddresses()
{
    int64_t nStart = GetTimeMillis();

    CAddrDB adb;
    adb.Write(addrman);

    LogPrint(BCLog::NET, "Flushed %d addresses to peers.dat  %dms\n",
        addrman.size(), GetTimeMillis() - nStart);
}

void CConnman::DumpData()
{
    DumpAddresses();
    DumpBanlist();
}

void CConnman::ProcessOneShot()
{
    std::string strDest;
    {
        LOCK(cs_vOneShots);
        if (vOneShots.empty())
            return;
        strDest = vOneShots.front();
        vOneShots.pop_front();
    }
    CAddress addr;
    CSemaphoreGrant grant(*semOutbound, true);
    if (grant) {
        if (!OpenNetworkConnection(addr, false, &grant, strDest.c_str(), true))
            AddOneShot(strDest);
    }
}

void CConnman::ThreadOpenConnections()
{
    // Connect to specific addresses
    if (mapArgs.count("-connect") && mapMultiArgs["-connect"].size() > 0) {
        for (int64_t nLoop = 0;; nLoop++) {
            ProcessOneShot();
            for (std::string strAddr : mapMultiArgs["-connect"]) {
                CAddress addr(CService(), NODE_NONE);
                OpenNetworkConnection(addr, false, NULL, strAddr.c_str());
                for (int i = 0; i < 10 && i < nLoop; i++) {
                    if (!interruptNet.sleep_for(std::chrono::milliseconds(500)))
                        return;
                }
            }
            if (!interruptNet.sleep_for(std::chrono::milliseconds(500)))
                return;
        }
    }

    // Initiate network connections
    int64_t nStart = GetTime();

    // Minimum time before next feeler connection (in microseconds).
    int64_t nNextFeeler = PoissonNextSend(nStart * 1000 * 1000, FEELER_INTERVAL);
    int nNoCandidateStreak = 0;
    size_t nLastAddrManSize = 0;
    int nLastOutbound = -1;
    while (!interruptNet) {
        ProcessOneShot();

        const int64_t nSleepMs = (nNoCandidateStreak <= 0)
            ? 500
            : std::min<int64_t>(5000, 500LL << std::min(nNoCandidateStreak, 4));
        if (!interruptNet.sleep_for(std::chrono::milliseconds(nSleepMs)))
            return;

        CSemaphoreGrant grant(*semOutbound);
        if (interruptNet)
            return;

        // Add seed nodes if DNS seeds are all down (an infrastructure attack?).
        if (addrman.size() == 0 && (GetTime() - nStart > 60)) {
            static bool done = false;
            if (!done) {
                LogPrintf("Adding fixed seed nodes as DNS doesn't seem to be available.\n");
                CNetAddr local;
                LookupHost("127.0.0.1", local, false);
                addrman.Add(convertSeed6(Params().FixedSeeds()), local);
                done = true;
            }
        }

        //
        // Choose an address to connect to based on most recently seen
        //
        CAddress addrConnect;

        // Only connect out to one peer per network group (/16 for IPv4, or ASN via ASMap).
        // Do this here so we don't have to critsect vNodes inside mapAddresses critsect.
        int nOutboundFullRelay = 0;
        int nOutboundBlockRelay = 0;
        std::set<std::vector<unsigned char> > setConnected;
        {
            LOCK(cs_vNodes);
            for (CNode* pnode : vNodes) {
                if (!pnode->fInbound) {
                    if (pnode->IsFullOutboundConn()) {
                        nOutboundFullRelay++;
                    } else if (pnode->IsBlockOnlyConn()) {
                        nOutboundBlockRelay++;
                    }
                    if (!pnode->IsManualConn()) {
                        setConnected.insert(pnode->addr.GetGroup(addrman.GetAsmap()));
                    }
                }
            }
        }
        const int nOutbound = nOutboundFullRelay + nOutboundBlockRelay;

        const size_t nCurAddrManSize = addrman.size();
        if (nCurAddrManSize != nLastAddrManSize || nOutbound != nLastOutbound) {
            nNoCandidateStreak = 0;
            nLastAddrManSize = nCurAddrManSize;
            nLastOutbound = nOutbound;
        }

        // Prioritize reconnecting persisted block-relay-only anchor peers on startup
        if (nOutboundBlockRelay < nMaxBlockRelay && !m_anchors.empty()) {
            const CAddress anchor = m_anchors.back();
            m_anchors.pop_back();
            if (anchor.IsValid() && !IsLocal(anchor) && !IsLimited(anchor) &&
                !setConnected.count(anchor.GetGroup(addrman.GetAsmap()))) {
                LogPrint(BCLog::NET, "Trying anchor block-relay-only connection to %s\n", anchor.ToString());
                OpenNetworkConnection(anchor, false, &grant, nullptr, false, false, ConnectionType::BLOCK_RELAY);
            }
            continue;
        }

        ConnectionType conn_type = ConnectionType::OUTBOUND_FULL_RELAY;
        bool fFeeler = false;
        if (nOutboundFullRelay < nMaxOutbound) {
            conn_type = ConnectionType::OUTBOUND_FULL_RELAY;
        } else if (nOutboundBlockRelay < nMaxBlockRelay) {
            conn_type = ConnectionType::BLOCK_RELAY;
        } else {
            nNoCandidateStreak = 0;
            int64_t nTime = GetTimeMicros(); // The current time right now (in microseconds).
            if (nTime > nNextFeeler) {
                nNextFeeler = PoissonNextSend(nTime, FEELER_INTERVAL);
                fFeeler = true;
                conn_type = ConnectionType::FEELER;
            } else {
                continue;
            }
        }

        addrman.ResolveCollisions();

        int64_t nANow = GetAdjustedTime();
        int nTries = 0;
        const std::vector<bool>& asmap = addrman.GetAsmap();
        while (!interruptNet) {
            CAddrInfo addr = addrman.SelectTriedCollision();

            // SelectTriedCollision returns an invalid address if it is empty.
            if (!fFeeler || !addr.IsValid()) {
                addr = addrman.Select(fFeeler);
            }

            // if we selected an invalid address, restart
            if (!addr.IsValid() || setConnected.count(addr.GetGroup(asmap)) || IsLocal(addr))
                break;

            // If we didn't find an appropriate destination after trying 100 addresses fetched from addrman,
            // stop this loop, and let the outer loop run again (which sleeps, adds seed nodes, recalculates
            // already-connected network ranges, ...) before trying new addrman addresses.
            nTries++;
            if (nTries > 100)
                break;

            if (IsLimited(addr))
                continue;

            // Only connect to peers serving full chain history during IBD, or NODE_NETWORK_LIMITED peers once synced.
            if (!(addr.nServices & REQUIRED_SERVICES) &&
                (IsInitialBlockDownload() || !(addr.nServices & NODE_NETWORK_LIMITED)))
                continue;

            // only consider very recently tried nodes after 30 failed attempts
            if (nANow - addr.nLastTry < 600 && nTries < 30)
                continue;

            // do not allow non-default ports, unless after 50 invalid addresses selected already
            if (addr.GetPort() != Params().GetDefaultPort() && nTries < 50)
                continue;

            addrConnect = addr;
            break;
        }

        if (addrConnect.IsValid()) {
            nNoCandidateStreak = 0;
            if (fFeeler) {
                // Add small amount of random noise before connection to avoid synchronization.
                int randsleep = GetRandInt(FEELER_SLEEP_WINDOW * 1000);
                if (!interruptNet.sleep_for(std::chrono::milliseconds(randsleep)))
                    return;
                LogPrint(BCLog::NET, "Making feeler connection to %s\n", addrConnect.ToString());
            }

            OpenNetworkConnection(addrConnect, (int)setConnected.size() >= std::min(nMaxConnections - 1, 2), &grant, nullptr, false, fFeeler, conn_type);
        } else if (!fFeeler) {
            if (nNoCandidateStreak < 4) {
                ++nNoCandidateStreak;
            }
        }
    }
}

std::vector<AddedNodeInfo> CConnman::GetAddedNodeInfo()
{
    std::vector<AddedNodeInfo> ret;

    std::list<std::string> lAddresses(0);
    {
        LOCK(cs_vAddedNodes);
        ret.reserve(vAddedNodes.size());
        for (std::string& strAddNode : vAddedNodes)
            lAddresses.push_back(strAddNode);
    }


    // Build a map of all already connected addresses (by IP:port and by name) to inbound/outbound and resolved CService
    std::map<CService, bool> mapConnected;
    std::map<std::string, std::pair<bool, CService> > mapConnectedByName;
    {
        LOCK(cs_vNodes);
        for (const CNode* pnode : vNodes) {
            if (pnode->addr.IsValid()) {
                mapConnected[pnode->addr] = pnode->fInbound;
            }
            std::string addrName = pnode->GetAddrName();
            if (!addrName.empty()) {
                mapConnectedByName[std::move(addrName)] = std::make_pair(pnode->fInbound, static_cast<const CService&>(pnode->addr));
            }
        }
    }

    for (std::string& strAddNode : lAddresses) {
        CService service(LookupNumeric(strAddNode.c_str(), Params().GetDefaultPort()));
        if (service.IsValid()) {
            // strAddNode is an IP:port
            auto it = mapConnected.find(service);
            if (it != mapConnected.end()) {
                ret.push_back(AddedNodeInfo{strAddNode, service, true, it->second});
            } else {
                ret.push_back(AddedNodeInfo{strAddNode, CService(), false, false});
            }
        } else {
            // strAddNode is a name
            auto it = mapConnectedByName.find(strAddNode);
            if (it != mapConnectedByName.end()) {
                ret.push_back(AddedNodeInfo{strAddNode, it->second.second, true, it->second.first});
            } else {
                ret.push_back(AddedNodeInfo{strAddNode, CService(), false, false});
            }
        }
    }

    return ret;
}

void CConnman::ThreadOpenAddedConnections()
{
    {
        LOCK(cs_vAddedNodes);
        vAddedNodes = mapMultiArgs["-addnode"];
    }

    for (unsigned int i = 0; true; i++) {
        std::vector<AddedNodeInfo> vInfo = GetAddedNodeInfo();
        for (const AddedNodeInfo& info : vInfo) {
            if (!info.fConnected) {
                CSemaphoreGrant grant(*semOutbound);
                // If strAddedNode is an IP/port, decode it immediately, so
                // OpenNetworkConnection can detect existing connections to that IP/port.
                CService service(LookupNumeric(info.strAddedNode.c_str(), Params().GetDefaultPort()));
                OpenNetworkConnection(CAddress(service, NODE_NONE), false, &grant, info.strAddedNode.c_str(), false, false, ConnectionType::MANUAL);
                if (!interruptNet.sleep_for(std::chrono::milliseconds(500)))
                    return;
            }
        }
        if (!interruptNet.sleep_for(std::chrono::minutes(2)))
            return;
    }
}

// if successful, this moves the passed grant to the constructed node
bool CConnman::OpenNetworkConnection(const CAddress& addrConnect, bool fCountFailure, CSemaphoreGrant* grantOutbound, const char* pszDest, bool fOneShot, bool fFeeler, ConnectionType conn_type)
{
    //
    // Initiate outbound network connection
    //
    if (interruptNet) {
        return false;
    }
    if (!pszDest) {
        if (IsLocal(addrConnect) ||
            FindNode((CNetAddr)addrConnect) || IsBanned(addrConnect) ||
            FindNode(addrConnect.ToStringIPPort()))
            return false;
    } else if (FindNode(pszDest))
        return false;

    CNode* pnode = ConnectNode(addrConnect, pszDest, fCountFailure);

    if (!pnode)
        return false;
    if (grantOutbound)
        grantOutbound->MoveTo(pnode->grantOutbound);
    pnode->fNetworkNode = true;
    if (fFeeler || conn_type == ConnectionType::FEELER) {
        pnode->fFeeler = true;
        conn_type = ConnectionType::FEELER;
    }
    if (fOneShot) {
        pnode->fOneShot = true;
        if (conn_type == ConnectionType::OUTBOUND_FULL_RELAY) {
            conn_type = ConnectionType::MANUAL;
        }
    }
    pnode->m_conn_type = conn_type;

    GetNodeSignals().InitializeNode(pnode, *this);
    {
        LOCK(cs_vNodes);
        vNodes.push_back(pnode);
    }

    return true;
}

void CConnman::ThreadMessageHandler()
{
    while (!flagInterruptMsgProc) {
        std::vector<CNode*> vNodesCopy;
        {
            LOCK(cs_vNodes);
            vNodesCopy = vNodes;
            for (CNode* pnode : vNodesCopy) {
                pnode->AddRef();
            }
        }

        bool fMoreWork = false;

        for (CNode* pnode : vNodesCopy) {
            if (pnode->fDisconnect)
                continue;

            // Receive messages
            bool fMoreNodeWork = GetNodeSignals().ProcessMessages(pnode, *this, flagInterruptMsgProc);
            fMoreWork |= (fMoreNodeWork && !pnode->fPauseSend);
            if (flagInterruptMsgProc)
                return;

            // Send messages
            {
                LOCK(pnode->cs_sendProcessing);
                GetNodeSignals().SendMessages(pnode, *this, flagInterruptMsgProc);
            }
            if (flagInterruptMsgProc)
                return;
        }


        {
            LOCK(cs_vNodes);
            for (CNode* pnode : vNodesCopy)
                pnode->Release();
        }

        std::unique_lock<std::mutex> lock(mutexMsgProc);
        if (!fMoreWork) {
            condMsgProc.wait_until(lock, std::chrono::steady_clock::now() + std::chrono::milliseconds(100), [this] { return fMsgProcWake; });
        }
        fMsgProcWake = false;
    }
}

bool CConnman::BindListenPort(const CService& addrBind, std::string& strError, bool fWhitelisted)
{
    strError = "";
    int nOne = 1;

    // Create socket for listening for incoming connections
    struct sockaddr_storage sockaddr;
    socklen_t len = sizeof(sockaddr);
    if (!addrBind.GetSockAddr((struct sockaddr*)&sockaddr, &len)) {
        strError = strprintf("Error: Bind address family for %s not supported", addrBind.ToString());
        LogPrintf("%s\n", strError);
        return false;
    }

    SOCKET hListenSocket = socket(((struct sockaddr*)&sockaddr)->sa_family, SOCK_STREAM, IPPROTO_TCP);
    if (hListenSocket == INVALID_SOCKET) {
        strError = strprintf("Error: Couldn't open socket for incoming connections (socket returned error %s)", NetworkErrorString(WSAGetLastError()));
        LogPrintf("%s\n", strError);
        return false;
    }
    if (!IsSelectableSocket(hListenSocket)) {
        strError = "Error: Couldn't create a listenable socket for incoming connections";
        LogPrintf("%s\n", strError);
        return false;
    }


#ifndef WIN32
#ifdef SO_NOSIGPIPE
    // Different way of disabling SIGPIPE on BSD
    setsockopt(hListenSocket, SOL_SOCKET, SO_NOSIGPIPE, (void*)&nOne, sizeof(int));
#endif
    // Allow binding if the port is still in TIME_WAIT state after
    // the program was closed and restarted. Not an issue on windows!
    setsockopt(hListenSocket, SOL_SOCKET, SO_REUSEADDR, (void*)&nOne, sizeof(int));
#endif

    // Set to non-blocking, incoming connections will also inherit this
    if (!SetSocketNonBlocking(hListenSocket, true)) {
        strError = strprintf("BindListenPort: Setting listening socket to non-blocking failed, error %s\n", NetworkErrorString(WSAGetLastError()));
        LogPrintf("%s\n", strError);
        return false;
    }

    // some systems don't have IPV6_V6ONLY but are always v6only; others do have the option
    // and enable it by default or not. Try to enable it, if possible.
    if (addrBind.IsIPv6()) {
#ifdef IPV6_V6ONLY
#ifdef WIN32
        setsockopt(hListenSocket, IPPROTO_IPV6, IPV6_V6ONLY, (const char*)&nOne, sizeof(int));
#else
        setsockopt(hListenSocket, IPPROTO_IPV6, IPV6_V6ONLY, (void*)&nOne, sizeof(int));
#endif
#endif
#ifdef WIN32
        int nProtLevel = PROTECTION_LEVEL_UNRESTRICTED;
        setsockopt(hListenSocket, IPPROTO_IPV6, IPV6_PROTECTION_LEVEL, (const char*)&nProtLevel, sizeof(int));
#endif
    }

    if (::bind(hListenSocket, (struct sockaddr*)&sockaddr, len) == SOCKET_ERROR) {
        int nErr = WSAGetLastError();
        if (nErr == WSAEADDRINUSE)
            strError = strprintf(_("Unable to bind to %s on this computer. KristaTech is probably already running."), addrBind.ToString());
        else
            strError = strprintf(_("Unable to bind to %s on this computer (bind returned error %s)"), addrBind.ToString(), NetworkErrorString(nErr));
        LogPrintf("%s\n", strError);
        CloseSocket(hListenSocket);
        return false;
    }
    LogPrintf("Bound to %s\n", addrBind.ToString());

    // Listen for incoming connections
    if (listen(hListenSocket, SOMAXCONN) == SOCKET_ERROR) {
        strError = strprintf(_("Error: Listening for incoming connections failed (listen returned error %s)"), NetworkErrorString(WSAGetLastError()));
        LogPrintf("%s\n", strError);
        CloseSocket(hListenSocket);
        return false;
    }

    vhListenSocket.push_back(ListenSocket(hListenSocket, fWhitelisted));

    if (addrBind.IsRoutable() && fDiscover && !fWhitelisted)
        AddLocal(addrBind, LOCAL_BIND);

    return true;
}

void Discover(boost::thread_group& threadGroup)
{
    if (!fDiscover)
        return;

#ifdef WIN32
    // Get local host IP
    char pszHostName[256] = "";
    if (gethostname(pszHostName, sizeof(pszHostName)) != SOCKET_ERROR) {
        std::vector<CNetAddr> vaddr;
        if (LookupHost(pszHostName, vaddr, 0, true)) {
            for (const CNetAddr& addr : vaddr) {
                if (AddLocal(addr, LOCAL_IF))
                    LogPrintf("%s: %s - %s\n", __func__, pszHostName, addr.ToString());
            }
        }
    }
#else
    // Get local host ip
    struct ifaddrs* myaddrs;
    if (getifaddrs(&myaddrs) == 0) {
        for (struct ifaddrs* ifa = myaddrs; ifa != NULL; ifa = ifa->ifa_next) {
            if (ifa->ifa_addr == NULL) continue;
            if ((ifa->ifa_flags & IFF_UP) == 0) continue;
            if (strcmp(ifa->ifa_name, "lo") == 0) continue;
            if (strcmp(ifa->ifa_name, "lo0") == 0) continue;
            if (ifa->ifa_addr->sa_family == AF_INET) {
                struct sockaddr_in* s4 = (struct sockaddr_in*)(ifa->ifa_addr);
                CNetAddr addr(s4->sin_addr);
                if (AddLocal(addr, LOCAL_IF))
                    LogPrintf("%s: IPv4 %s: %s\n", __func__, ifa->ifa_name, addr.ToString());
            } else if (ifa->ifa_addr->sa_family == AF_INET6) {
                struct sockaddr_in6* s6 = (struct sockaddr_in6*)(ifa->ifa_addr);
                CNetAddr addr(s6->sin6_addr);
                if (AddLocal(addr, LOCAL_IF))
                    LogPrintf("%s: IPv6 %s: %s\n", __func__, ifa->ifa_name, addr.ToString());
            }
        }
        freeifaddrs(myaddrs);
    }
#endif
}

CConnman::CConnman(uint64_t nSeed0In, uint64_t nSeed1In) : nSeed0(nSeed0In), nSeed1(nSeed1In)
{
    setBannedIsDirty = false;
    fAddressesInitialized = false;
    nLastNodeId = 0;
    nSendBufferMaxSize = 0;
    nReceiveFloodSize = 0;
    semOutbound = NULL;
    nMaxConnections = 0;
    nMaxOutbound = 0;
    nMaxBlockRelay = 0;
    nMaxFeeler = 0;
    nBestHeight = 0;
    clientInterface = NULL;
    flagInterruptMsgProc = false;
}

NodeId CConnman::GetNewNodeId()
{
    return nLastNodeId.fetch_add(1, std::memory_order_relaxed);
}

bool CConnman::Start(CScheduler& scheduler, std::string& strNodeError, Options connOptions)
{
    nTotalBytesRecv = 0;
    nTotalBytesSent = 0;

    nRelevantServices = connOptions.nRelevantServices;
    nLocalServices = connOptions.nLocalServices;
    nMaxConnections = connOptions.nMaxConnections;
    nMaxOutbound = std::min(connOptions.nMaxOutbound, nMaxConnections);
    nMaxBlockRelay = std::min(connOptions.nMaxBlockRelay, std::max(0, nMaxConnections - nMaxOutbound));
    nMaxFeeler = connOptions.nMaxFeeler;

    nSendBufferMaxSize = connOptions.nSendBufferMaxSize;
    nReceiveFloodSize = connOptions.nReceiveFloodSize;

    SetBestHeight(connOptions.nBestHeight);

    addrman.SetAsmap(std::move(connOptions.m_asmap));

    clientInterface = connOptions.uiInterface;
    if (clientInterface)
        clientInterface->InitMessage(_("Loading addresses..."));
    // Load addresses from peers.dat
    int64_t nStart = GetTimeMillis();
    {
        CAddrDB adb;
        if (adb.Read(addrman))
            LogPrintf("Loaded %i addresses from peers.dat  %dms\n", addrman.size(), GetTimeMillis() - nStart);
        else {
            addrman.Clear(); // Addrman can be in an inconsistent state after failure, reset it
            LogPrintf("Invalid or missing peers.dat; recreating\n");
            DumpAddresses();
        }
    }
    if (clientInterface)
        clientInterface->InitMessage(_("Loading banlist..."));
    // Load addresses from banlist.dat
    nStart = GetTimeMillis();
    CBanDB bandb;
    banmap_t banmap;
    if (bandb.Read(banmap)) {
        SetBanned(banmap); // thread save setter
        SetBannedSetDirty(false); // no need to write down, just read data
        SweepBanned(); // sweep out unused entries

        LogPrint(BCLog::NET, "Loaded %d banned node ips/subnets from banlist.dat  %dms\n",
            banmap.size(), GetTimeMillis() - nStart);
    } else {
        LogPrintf("Invalid or missing banlist.dat; recreating\n");
        SetBannedSetDirty(true); // force write
        DumpBanlist();
    }

    // Initialize random numbers. Even when rand() is only usable for trivial use-cases most nodes should have a different
    // seed after all the file-IO done at this point. Should be good enough even when nodes are started via scripts.
    srand(time(NULL));

    fAddressesInitialized = true;

    if (semOutbound == NULL) {
        // initialize semaphore
        semOutbound = new CSemaphore(std::min((nMaxOutbound + nMaxBlockRelay + nMaxFeeler), nMaxConnections));
    }

    if (pnodeLocalHost == nullptr) {
        CNetAddr local;
        LookupHost("127.0.0.1", local, false);

        NodeId id = GetNewNodeId();
        uint64_t nonce = GetDeterministicRandomizer(RANDOMIZER_ID_LOCALHOSTNONCE).Write(id).Finalize();

        pnodeLocalHost = new CNode(id, nLocalServices, GetBestHeight(), INVALID_SOCKET, CAddress(CService(local, 0), nLocalServices), 0, nonce);
        GetNodeSignals().InitializeNode(pnodeLocalHost, *this);
    }

    //
    // Start threads
    //
    InterruptSocks5(false);
    interruptNet.reset();
    flagInterruptMsgProc = false;

    {
        std::unique_lock<std::mutex> lock(mutexMsgProc);
        fMsgProcWake = false;
    }

    // Send and receive from sockets, accept connections
    threadSocketHandler = std::thread(&TraceThread<std::function<void()> >, "net", std::function<void()>(std::bind(&CConnman::ThreadSocketHandler, this)));

    if (!GetBoolArg("-dnsseed", true))
        LogPrintf("DNS seeding disabled\n");
    else
        threadDNSAddressSeed = std::thread(&TraceThread<std::function<void()> >, "dnsseed", std::function<void()>(std::bind(&CConnman::ThreadDNSAddressSeed, this)));

    // Initiate outbound connections from -addnode
    threadOpenAddedConnections = std::thread(&TraceThread<std::function<void()> >, "addcon", std::function<void()>(std::bind(&CConnman::ThreadOpenAddedConnections, this)));

    // Initiate outbound connections unless connect=0
    if (!mapArgs.count("-connect") || mapMultiArgs["-connect"].size() != 1 || mapMultiArgs["-connect"][0] != "0") {
        if (!mapArgs.count("-connect")) {
            m_anchors = ReadAnchors(GetDataDir() / "anchors.dat");
            if (!m_anchors.empty()) {
                LogPrintf("Loaded %u anchor connection(s) from anchors.dat\n", static_cast<unsigned int>(m_anchors.size()));
            }
        }
        threadOpenConnections = std::thread(&TraceThread<std::function<void()> >, "opencon", std::function<void()>(std::bind(&CConnman::ThreadOpenConnections, this)));
    }

    // Process messages
    threadMessageHandler = std::thread(&TraceThread<std::function<void()> >, "msghand", std::function<void()>(std::bind(&CConnman::ThreadMessageHandler, this)));

    // Dump network addresses
    scheduler.scheduleEvery(boost::bind(&CConnman::DumpData, this), DUMP_ADDRESSES_INTERVAL);

    // Query DNS seeds
    scheduler.scheduleEvery(boost::bind(&CConnman::ThreadDNSAddressSeed, this), DNS_SEEDS_INTERVAL);

    return true;
}

class CNetCleanup
{
public:
    CNetCleanup() {}

    ~CNetCleanup()
    {
#ifdef WIN32
        // Shutdown Windows Sockets
        WSACleanup();
#endif
    }
}
instance_of_cnetcleanup;

void CExplicitNetCleanup::callCleanup()
{
    // Explicit call to destructor of CNetCleanup because it's not implicitly called
    // when the wallet is restarted from within the wallet itself.
    CNetCleanup* tmp = new CNetCleanup();
    delete tmp; // Stroustrup's gonna kill me for that
}

void CConnman::Interrupt()
{
    {
        std::lock_guard<std::mutex> lock(mutexMsgProc);
        flagInterruptMsgProc = true;
    }
    condMsgProc.notify_all();

    interruptNet();
    InterruptSocks5(true);

    if (semOutbound)
        for (int i=0; i<(nMaxOutbound + nMaxBlockRelay + nMaxFeeler); i++)
            semOutbound->post();
}

std::vector<CAddress> CConnman::GetCurrentBlockRelayOnlyConns() const
{
    std::vector<CAddress> anchors;
    LOCK(cs_vNodes);
    for (const CNode* pnode : vNodes) {
        if (pnode->IsBlockOnlyConn() && pnode->fSuccessfullyConnected && !pnode->fDisconnect) {
            anchors.push_back(pnode->addr);
        }
    }
    return anchors;
}

void CConnman::Stop()
{
    stopping = true;

    if (threadMessageHandler.joinable())
        threadMessageHandler.join();
    if (threadOpenConnections.joinable())
        threadOpenConnections.join();
    if (threadOpenAddedConnections.joinable())
        threadOpenAddedConnections.join();
    if (threadDNSAddressSeed.joinable())
        threadDNSAddressSeed.join();
    if (threadSocketHandler.joinable())
        threadSocketHandler.join();

    if (fAddressesInitialized)
    {
        if (!mapArgs.count("-connect")) {
            DumpAnchors(GetDataDir() / "anchors.dat", GetCurrentBlockRelayOnlyConns());
        }
        DumpData();
        fAddressesInitialized = false;
    }

    // Close sockets
    for(CNode* pnode : vNodes)
        pnode->CloseSocketDisconnect();
    for(ListenSocket& hListenSocket : vhListenSocket)
        if (hListenSocket.socket != INVALID_SOCKET)
            if (!CloseSocket(hListenSocket.socket))
                LogPrintf("CloseSocket(hListenSocket) failed with error %s\n", NetworkErrorString(WSAGetLastError()));

    // clean up some globals (to help leak detection)
    for(CNode* pnode : vNodes) {
        DeleteNode(pnode);
    }
    for(CNode* pnode : vNodesDisconnected) {
        DeleteNode(pnode);
    }
    vNodes.clear();
    vNodesDisconnected.clear();
    vhListenSocket.clear();
    delete semOutbound;
    semOutbound = NULL;
    if(pnodeLocalHost)
        DeleteNode(pnodeLocalHost);
    pnodeLocalHost = NULL;
}

void CConnman::DeleteNode(CNode* pnode)
{
    assert(pnode);
    bool fUpdateConnectionTime = false;
    GetNodeSignals().FinalizeNode(pnode->GetId(), fUpdateConnectionTime);
    if(fUpdateConnectionTime)
        addrman.Connected(pnode->addr);
    delete pnode;
}

CConnman::~CConnman()
{
    Interrupt();
    Stop();
}

size_t CConnman::GetAddressCount() const
{
    return addrman.size();
}

void CConnman::SetServices(const CService &addr, ServiceFlags nServices)
{
    addrman.SetServices(addr, nServices);
}

void CConnman::MarkAddressGood(const CAddress& addr)
{
    addrman.Good(addr);
}

void CConnman::AddNewAddress(const CAddress& addr, const CAddress& addrFrom, int64_t nTimePenalty)
{
    addrman.Add(addr, addrFrom, nTimePenalty);
}

void CConnman::AddNewAddresses(const std::vector<CAddress>& vAddr, const CAddress& addrFrom, int64_t nTimePenalty)
{
    addrman.Add(vAddr, addrFrom, nTimePenalty);
}

std::vector<CAddress> CConnman::GetAddresses()
{
    return addrman.GetAddr();
}

bool CConnman::AddNode(const std::string& strNode)
{
    LOCK(cs_vAddedNodes);
    for(std::vector<std::string>::const_iterator it = vAddedNodes.begin(); it != vAddedNodes.end(); ++it) {
        if (strNode == *it)
            return false;
    }

    vAddedNodes.push_back(strNode);
    return true;
}

bool CConnman::RemoveAddedNode(const std::string& strNode)
{
    LOCK(cs_vAddedNodes);
    for(std::vector<std::string>::iterator it = vAddedNodes.begin(); it != vAddedNodes.end(); ++it) {
        if (strNode == *it) {
            vAddedNodes.erase(it);
            return true;
        }
    }
    return false;
}

size_t CConnman::GetNodeCount(NumConnections flags)
{
    LOCK(cs_vNodes);
    if (flags == CConnman::CONNECTIONS_ALL) // Shortcut if we want total
        return vNodes.size();

    int nNum = 0;
    for(std::vector<CNode*>::const_iterator it = vNodes.begin(); it != vNodes.end(); ++it)
        if (flags & ((*it)->fInbound ? CONNECTIONS_IN : CONNECTIONS_OUT))
            nNum++;

    return nNum;
}

void CConnman::GetNodeStats(std::vector<CNodeStats>& vstats)
{
    vstats.clear();
    std::vector<CNetAddr> vAddrs;
    {
        LOCK(cs_vNodes);
        vstats.reserve(vNodes.size());
        vAddrs.reserve(vNodes.size());
        for (std::vector<CNode*>::iterator it = vNodes.begin(); it != vNodes.end(); ++it) {
            CNode* pnode = *it;
            vstats.emplace_back();
            pnode->copyStats(vstats.back());
            vAddrs.push_back(pnode->addr);
        }
    }
    for (size_t i = 0; i < vstats.size(); ++i) {
        vstats[i].m_mapped_as = addrman.GetMappedAS(vAddrs[i]);
    }
}

bool CConnman::DisconnectNode(const std::string& strNode)
{
    LOCK(cs_vNodes);
    if (CNode* pnode = FindNode(strNode)) {
        pnode->fDisconnect = true;
        return true;
    }
    return false;
}

bool CConnman::DisconnectNode(NodeId id)
{
    LOCK(cs_vNodes);
    for(CNode* pnode : vNodes) {
        if (id == pnode->id) {
            pnode->fDisconnect = true;
            return true;
        }
    }
    return false;
}

void CConnman::RelayInv(CInv& inv)
{
    LOCK(cs_vNodes);
    for (CNode* pnode : vNodes){
        if (pnode->IsBlockOnlyConn() && (inv.type & MSG_TYPE_MASK) != MSG_BLOCK) continue;
        if((pnode->nServices == NODE_BLOOM_WITHOUT_MN) && inv.IsMasterNodeType())continue;
        if (pnode->nVersion >= ActiveProtocol())
            pnode->PushInventory(inv);
    }
}

void CConnman::RecordBytesRecv(uint64_t bytes)
{
    LOCK(cs_totalBytesRecv);
    nTotalBytesRecv += bytes;
}

void CConnman::RecordBytesSent(uint64_t bytes)
{
    LOCK(cs_totalBytesSent);
    nTotalBytesSent += bytes;
}

uint64_t CConnman::GetTotalBytesRecv()
{
    LOCK(cs_totalBytesRecv);
    return nTotalBytesRecv;
}

uint64_t CConnman::GetTotalBytesSent()
{
    LOCK(cs_totalBytesSent);
    return nTotalBytesSent;
}

ServiceFlags CConnman::GetLocalServices() const
{
    return nLocalServices;
}

void CConnman::SetBestHeight(int height)
{
    nBestHeight.store(height, std::memory_order_release);
}

int CConnman::GetBestHeight() const
{
    return nBestHeight.load(std::memory_order_acquire);
}

unsigned int CConnman::GetReceiveFloodSize() const { return nReceiveFloodSize; }
unsigned int CConnman::GetSendBufferSize() const{ return nSendBufferMaxSize; }

CNode::CNode(NodeId idIn, ServiceFlags nLocalServicesIn, int nMyStartingHeightIn, SOCKET hSocketIn, const CAddress& addrIn, uint64_t nKeyedNetGroupIn, uint64_t nLocalHostNonceIn, const std::string& addrNameIn, bool fInboundIn) :
    nTimeConnected(GetTime()),
    addr(addrIn),
    fInbound(fInboundIn),
    id(idIn),
    nKeyedNetGroup(nKeyedNetGroupIn),
    addrKnown(5000, 0.001),
    filterInventoryKnown(50000, 0.000001),
    nLocalHostNonce(nLocalHostNonceIn),
    nLocalServices(nLocalServicesIn),
    nMyStartingHeight(nMyStartingHeightIn),
    nSendVersion(0)
{
    nServices = NODE_NONE;
    fSupportsCompactBlocks = false;
    fHighBandwidthCompactBlocks = false;
    fSentCmpct = false;
    nCmpctBlockVersion = 0;
    fSentInitialAdamSolSync = false;
    nLastMempoolReq = 0;
    v2ConsecutiveDecoys = 0;
    v2DecoyWindowStart = 0;
    v2DecoyWindowPackets = 0;
    v2DecoyWindowBytes = 0;
    nAddrTokenBucket = 1.0;
    nLastAddrTokenUpdate = GetTime();
    minFeeFilter = 0;
    nNextSendFeefilter = 0;
    nServicesExpected = NODE_NONE;
    hSocket = hSocketIn;
    nRecvVersion = INIT_PROTO_VERSION;
    nLastSend = 0;
    nLastRecv = 0;
    nSendBytes = 0;
    nRecvBytes = 0;
    nTimeOffset = 0;
    addrName = addrNameIn == "" ? addr.ToStringIPPort() : addrNameIn;
    nVersion = 0;
    strSubVer = "";
    fWhitelisted = false;
    fOneShot = false;
    fClient = false; // set by version message
    fFeeler = false;
    fNetworkNode = false;
    m_conn_type = fInboundIn ? ConnectionType::INBOUND : ConnectionType::OUTBOUND_FULL_RELAY;
    fSuccessfullyConnected = false;
    fDisconnect = false;
    nRefCount = 0;
    nSendSize = 0;
    nSendOffset = 0;
    hashContinue = UINT256_ZERO;
    nStartingHeight = -1;
    filterInventoryKnown.reset();
    fGetAddr = false;
    nNextLocalAddrSend = 0;
    nNextAddrSend = 0;
    nNextInvSend = 0;
    fRelayTxes = false;
    pfilter = new CBloomFilter();
    nPingNonceSent = 0;
    nPingUsecStart = 0;
    nPingUsecTime = 0;
    fPingQueued = false;
    nMinPingUsecTime = std::numeric_limits<int64_t>::max();
    fPauseRecv = false;
    fPauseSend = false;
    nProcessQueueSize = 0;

    for (const std::string &msg : getAllNetMessageTypes())
        mapRecvBytesPerMsgCmd[msg] = 0;
    mapRecvBytesPerMsgCmd[NET_MESSAGE_COMMAND_OTHER] = 0;

    if (fLogIPs)
        LogPrint(BCLog::NET, "Added connection to %s peer=%d\n", addrName, id);
    else
        LogPrint(BCLog::NET, "Added connection peer=%d\n", id);
}

CNode::~CNode()
{
    CloseSocket(hSocket);

    if (pfilter)
        delete pfilter;
}

void CNode::AskFor(const CInv& inv)
{
    if (mapAskFor.size() > MAPASKFOR_MAX_SZ)
        return;
    // We're using mapAskFor as a priority queue,
    // the key is the earliest time the request can be sent
    int64_t nRequestTime;
    limitedmap<CInv, int64_t>::const_iterator it = mapAlreadyAskedFor.find(inv);
    if (it != mapAlreadyAskedFor.end())
        nRequestTime = it->second;
    else
        nRequestTime = 0;
    LogPrint(BCLog::NET, "askfor %s  %d (%s) peer=%d\n", inv.ToString(), nRequestTime, DateTimeStrFormat("%H:%M:%S", nRequestTime / 1000000), id);

    // Make sure not to reuse time indexes to keep things in the same order
    int64_t nNow = GetTimeMicros() - 1000000;
    static int64_t nLastTime;
    ++nLastTime;
    nNow = std::max(nNow, nLastTime);
    nLastTime = nNow;

    // Each retry is 2 minutes after the last
    nRequestTime = std::max(nRequestTime + 2 * 60 * 1000000, nNow);
    if (it != mapAlreadyAskedFor.end())
        mapAlreadyAskedFor.update(it, nRequestTime);
    else
        mapAlreadyAskedFor.insert(std::make_pair(inv, nRequestTime));
    mapAskFor.insert(std::make_pair(nRequestTime, inv));
}

bool CConnman::NodeFullyConnected(const CNode* pnode)
{
    return pnode && pnode->fSuccessfullyConnected && !pnode->fDisconnect;
}

void CConnman::PushMessage(CNode* pnode, CSerializedNetMsg&& msg)
{
    size_t nMessageSize = msg.data.size();
    if (nMessageSize > MAX_PROTOCOL_MESSAGE_LENGTH) {
        LogPrintf("CConnman::PushMessage : oversized message %s (%u bytes) dropped peer=%d\n",
                  SanitizeString(msg.command.c_str()), static_cast<unsigned int>(nMessageSize), pnode ? pnode->id : -1);
        return;
    }
    size_t nTotalSize = nMessageSize + CMessageHeader::HEADER_SIZE;
    LogPrint(BCLog::NET, "sending %s (%d bytes) peer=%d\n",  SanitizeString(msg.command.c_str()), nMessageSize, pnode->id);

    size_t nBytesSent = 0;
    {
        LOCK(pnode->cs_vSend);
        bool optimisticSend(pnode->vSendMsg.empty());

        if (pnode->fV2Transport || pnode->fV2AutoDetect) {
            if (pnode->fV2HandshakeComplete) {
                if (!pnode->SendV2PacketLocked(msg.command, msg.data)) {
                    pnode->fDisconnect = true;
                    return;
                }
            } else {
                static constexpr size_t MAX_V2_PENDING_SEND_BYTES = 256 * 1024;
                if (pnode->v2PendingSend.size() >= 256 ||
                    nMessageSize > MAX_V2_PENDING_SEND_BYTES ||
                    pnode->nV2PendingSendBytes > MAX_V2_PENDING_SEND_BYTES - nMessageSize) {
                    LogPrint(BCLog::NET, "BIP324 pending send queue limit reached peer=%d, disconnecting\n", pnode->id);
                    pnode->fDisconnect = true;
                    return;
                }
                pnode->nV2PendingSendBytes += nMessageSize;
                pnode->v2PendingSend.emplace_back(msg.command, std::move(msg.data));
            }
            if ((pnode->nSendSize + pnode->nV2PendingSendBytes) > nSendBufferMaxSize)
                pnode->fPauseSend = true;
            if (optimisticSend && !pnode->vSendMsg.empty())
                nBytesSent = SocketSendData(pnode);
        } else {
            std::vector<unsigned char> serializedHeader;
            serializedHeader.reserve(CMessageHeader::HEADER_SIZE);
            uint256 hash = Hash(msg.data.data(), msg.data.data() + nMessageSize);
            CMessageHeader hdr(Params().MessageStart(), msg.command.c_str(), nMessageSize);
            memcpy(hdr.pchChecksum, hash.begin(), CMessageHeader::CHECKSUM_SIZE);
            CVectorWriter{SER_NETWORK, INIT_PROTO_VERSION, serializedHeader, 0, hdr};

            //log total amount of bytes per command
            pnode->mapSendBytesPerMsgCmd[msg.command] += nTotalSize;
            pnode->nSendSize += nTotalSize;

            if (pnode->nSendSize > nSendBufferMaxSize)
                pnode->fPauseSend = true;
            pnode->vSendMsg.push_back(std::move(serializedHeader));
            if (nMessageSize)
                pnode->vSendMsg.push_back(std::move(msg.data));

            // If write queue empty, attempt "optimistic write"
            if (optimisticSend == true)
                nBytesSent = SocketSendData(pnode);
        }
    }
    if (nBytesSent)
        RecordBytesSent(nBytesSent);
}

bool CConnman::ForNode(NodeId id, std::function<bool(CNode* pnode)> func)
{
    CNode* found = nullptr;
    LOCK(cs_vNodes);
    for (auto&& pnode : vNodes) {
        if(pnode->id == id) {
            found = pnode;
            break;
        }
    }
    return found != nullptr && NodeFullyConnected(found) && func(found);
}

// valid, reachable and routable address (except for RegTest)
bool validateMasternodeIP(const std::string& addrStr)
{
    CNetAddr resolved;
    if (LookupHost(addrStr.c_str(), resolved, false)) {
        return ((IsReachable(resolved) && resolved.IsRoutable()) ||
                (Params().IsRegTestNet() && resolved.IsValid()));
    }
    return false;
}

int64_t PoissonNextSend(int64_t nNow, int average_interval_seconds) {
    return nNow + (int64_t)(log1p(GetRand(1ULL << 48) * -0.0000000000000035527136788 /* -1/2^48 */) * average_interval_seconds * -1000000.0 + 0.5);
}

bool IsPeerPingOrSendStalled(int64_t nTime, int64_t nNowUsec, int64_t nLastSend, int64_t nLastRecv,
                             uint64_t nPingNonceSent, int64_t nPingUsecStart, size_t nSendSize,
                             std::string* pReasonOut)
{
    const int64_t nRecvSilentSecs = nTime - nLastRecv;
    if (nPingNonceSent != 0 && nPingUsecStart > 0 &&
        nPingUsecStart + static_cast<int64_t>(PING_TIMEOUT_INTERVAL) * 1000000 < nNowUsec &&
        nRecvSilentSecs >= PING_TIMEOUT_INTERVAL) {
        if (pReasonOut) {
            *pReasonOut = strprintf("ping timeout (silent peer %is): %fs", nRecvSilentSecs,
                                    0.000001 * (nNowUsec - nPingUsecStart));
        }
        return true;
    }
    if (nSendSize > 0 && (nTime - nLastSend) > PING_TIMEOUT_INTERVAL &&
        nRecvSilentSecs >= PING_TIMEOUT_INTERVAL) {
        if (pReasonOut) {
            *pReasonOut = strprintf("socket send/recv stall (send=%is recv=%is queued=%u)",
                                    nTime - nLastSend, nRecvSilentSecs, static_cast<unsigned int>(nSendSize));
        }
        return true;
    }
    return false;
}

CSipHasher CConnman::GetDeterministicRandomizer(uint64_t id)
{
    return CSipHasher(nSeed0, nSeed1).Write(id);
}

uint64_t CConnman::CalculateKeyedNetGroup(const CAddress& ad)
{
    std::vector<unsigned char> vchNetGroup(ad.GetGroup(addrman.GetAsmap()));

    return GetDeterministicRandomizer(RANDOMIZER_ID_NETGROUP).Write(vchNetGroup.data(), vchNetGroup.size()).Finalize();
}

std::string ConnectionTypeAsString(ConnectionType conn_type)
{
    switch (conn_type) {
    case ConnectionType::INBOUND:
        return "inbound";
    case ConnectionType::OUTBOUND_FULL_RELAY:
        return "outbound-full-relay";
    case ConnectionType::MANUAL:
        return "manual";
    case ConnectionType::FEELER:
        return "feeler";
    case ConnectionType::BLOCK_RELAY:
        return "block-relay-only";
    }
    return "unknown";
}

