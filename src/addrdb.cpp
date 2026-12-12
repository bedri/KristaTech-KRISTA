// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2015 The Bitcoin Core developers
// Copyright (c) 2020 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "addrdb.h"

#include "addrman.h"
#include "chainparams.h"
#include "clientversion.h"
#include "fs.h"
#include "hash.h"
#include "random.h"
#include "streams.h"
#include "tinyformat.h"
#include "util.h"

CBanDB::CBanDB()
{
    pathBanlist = GetDataDir() / "banlist.dat";
}

bool CBanDB::Write(const banmap_t& banSet)
{
    // Generate random temporary filename
    unsigned short randv = 0;
    GetRandBytes((unsigned char*)&randv, sizeof(randv));
    std::string tmpfn = strprintf("banlist.dat.%04x", randv);

    // serialize banlist, checksum data up to that point, then append csum
    CDataStream ssBanlist(SER_DISK, CLIENT_VERSION);
    ssBanlist << FLATDATA(Params().MessageStart());
    ssBanlist << banSet;
    uint256 hash = Hash(ssBanlist.begin(), ssBanlist.end());
    ssBanlist << hash;

    // open temp output file, and associate with CAutoFile
    fs::path pathTmp = GetDataDir() / tmpfn;
    FILE *file = fsbridge::fopen(pathTmp, "wb");
    CAutoFile fileout(file, SER_DISK, CLIENT_VERSION);
    if (fileout.IsNull())
        return error("%s: Failed to open file %s", __func__, pathTmp.string());

    // Write and commit header, data
    try {
        fileout << ssBanlist;
    }
    catch (const std::exception& e) {
        return error("%s: Serialize or I/O error - %s", __func__, e.what());
    }
    FileCommit(fileout.Get());
    fileout.fclose();

    // replace existing banlist.dat, if any, with new banlist.dat.XXXX
    if (!RenameOver(pathTmp, pathBanlist))
        return error("%s: Rename-into-place failed", __func__);

    return true;
}

bool CBanDB::Read(banmap_t& banSet)
{
    // open input file, and associate with CAutoFile
    FILE *file = fsbridge::fopen(pathBanlist, "rb");
    CAutoFile filein(file, SER_DISK, CLIENT_VERSION);
    if (filein.IsNull())
        return error("%s: Failed to open file %s", __func__, pathBanlist.string());

    // use file size to size memory buffer
    uint64_t fileSize = fs::file_size(pathBanlist);
    uint64_t dataSize = 0;
    // Don't try to resize to a negative number if file is small
    if (fileSize >= sizeof(uint256))
        dataSize = fileSize - sizeof(uint256);
    std::vector<unsigned char> vchData;
    vchData.resize(dataSize);
    uint256 hashIn;

    // read data and checksum from file
    try {
        filein.read((char *)&vchData[0], dataSize);
        filein >> hashIn;
    }
    catch (const std::exception& e) {
        return error("%s: Deserialize or I/O error - %s", __func__, e.what());
    }
    filein.fclose();

    CDataStream ssBanlist(vchData, SER_DISK, CLIENT_VERSION);

    // verify stored checksum matches input data
    uint256 hashTmp = Hash(ssBanlist.begin(), ssBanlist.end());
    if (hashIn != hashTmp)
        return error("%s: Checksum mismatch, data corrupted", __func__);

    unsigned char pchMsgTmp[4];
    try {
        // de-serialize file header (network specific magic number) and ..
        ssBanlist >> FLATDATA(pchMsgTmp);

        // ... verify the network matches ours
        if (memcmp(pchMsgTmp, Params().MessageStart(), sizeof(pchMsgTmp)))
            return error("%s: Invalid network magic number", __func__);

        // de-serialize address data into one CAddrMan object
        ssBanlist >> banSet;
    }
    catch (const std::exception& e) {
        return error("%s: Deserialize or I/O error - %s", __func__, e.what());
    }

    return true;
}

CAddrDB::CAddrDB()
{
    pathAddr = GetDataDir() / "peers.dat";
}

bool CAddrDB::Write(const CAddrMan& addr)
{
    // Generate random temporary filename
    unsigned short randv = 0;
    GetRandBytes((unsigned char*)&randv, sizeof(randv));
    std::string tmpfn = strprintf("peers.dat.%04x", randv);

    // serialize addresses, checksum data up to that point, then append csum
    CDataStream ssPeers(SER_DISK, CLIENT_VERSION);
    ssPeers << FLATDATA(Params().MessageStart());
    ssPeers << addr;
    uint256 hash = Hash(ssPeers.begin(), ssPeers.end());
    ssPeers << hash;

    // open output file, and associate with CAutoFile
    fs::path _pathAddr = GetDataDir() / tmpfn;
    FILE* file = fsbridge::fopen(_pathAddr, "wb");
    CAutoFile fileout(file, SER_DISK, CLIENT_VERSION);
    if (fileout.IsNull())
        return error("%s : Failed to open file %s", __func__, _pathAddr.string());

    // Write and commit header, data
    try {
        fileout << ssPeers;
    } catch (const std::exception& e) {
        return error("%s : Serialize or I/O error - %s", __func__, e.what());
    }
    FileCommit(fileout.Get());
    fileout.fclose();

    // replace existing peers.dat, if any, with new peers.dat.XXXX
    if (!RenameOver(_pathAddr, pathAddr))
        return error("%s: Rename-into-place failed", __func__);


    return true;
}

bool CAddrDB::Read(CAddrMan& addr)
{
    // open input file, and associate with CAutoFile
    FILE* file = fsbridge::fopen(pathAddr, "rb");
    CAutoFile filein(file, SER_DISK, CLIENT_VERSION);
    if (filein.IsNull())
        return error("%s : Failed to open file %s", __func__, pathAddr.string());

    // use file size to size memory buffer
    uint64_t fileSize = fs::file_size(pathAddr);
    uint64_t dataSize = fileSize - sizeof(uint256);
    // Don't try to resize to a negative number if file is small
    if (fileSize >= sizeof(uint256))
        dataSize = fileSize - sizeof(uint256);
    std::vector<unsigned char> vchData;
    vchData.resize(dataSize);
    uint256 hashIn;

    // read data and checksum from file
    try {
        filein.read((char*)&vchData[0], dataSize);
        filein >> hashIn;
    } catch (const std::exception& e) {
        return error("%s : Deserialize or I/O error - %s", __func__, e.what());
    }
    filein.fclose();

    CDataStream ssPeers(vchData, SER_DISK, CLIENT_VERSION);

    // verify stored checksum matches input data
    uint256 hashTmp = Hash(ssPeers.begin(), ssPeers.end());
    if (hashIn != hashTmp)
        return error("%s : Checksum mismatch, data corrupted", __func__);

    return Read(addr, ssPeers);
}

bool CAddrDB::Read(CAddrMan& addr, CDataStream& ssPeers)
{
    unsigned char pchMsgTmp[4];
    try {
        // de-serialize file header (network specific magic number) and ..
        ssPeers >> FLATDATA(pchMsgTmp);

        // ... verify the network matches ours
        if (memcmp(pchMsgTmp, Params().MessageStart(), sizeof(pchMsgTmp)))
            return error("%s : Invalid network magic number", __func__);

        // de-serialize address data into one CAddrMan object
        ssPeers >> addr;
    } catch (const std::exception& e) {
        // de-serialization has failed, ensure addrman is left in a clean state
        addr.Clear();
        return error("%s : Deserialize or I/O error - %s", __func__, e.what());
    }

    return true;
}

bool DumpAnchors(const fs::path& anchors_file_path, const std::vector<CAddress>& anchors)
{
    static constexpr size_t MAX_ANCHORS = 2;
    std::vector<CAddress> capped = anchors;
    if (capped.size() > MAX_ANCHORS) {
        capped.resize(MAX_ANCHORS);
    }

    unsigned short randv = 0;
    GetRandBytes((unsigned char*)&randv, sizeof(randv));
    const fs::path pathTmp(anchors_file_path.string() + strprintf(".%04x", randv));

    CDataStream ssAnchors(SER_DISK, CLIENT_VERSION | ADDRV2_FORMAT);
    ssAnchors << FLATDATA(Params().MessageStart());
    ssAnchors << capped;
    const uint256 hash = Hash(ssAnchors.begin(), ssAnchors.end());
    ssAnchors << hash;

    FILE* file = fsbridge::fopen(pathTmp, "wb");
    CAutoFile fileout(file, SER_DISK, CLIENT_VERSION);
    if (fileout.IsNull()) {
        return error("%s: Failed to open file %s", __func__, pathTmp.string());
    }

    try {
        fileout << ssAnchors;
    } catch (const std::exception& e) {
        return error("%s: Serialize or I/O error - %s", __func__, e.what());
    }
    FileCommit(fileout.Get());
    fileout.fclose();

    if (!RenameOver(pathTmp, anchors_file_path)) {
        return error("%s: Rename-into-place failed", __func__);
    }

    LogPrint(BCLog::NET, "Dumped %u anchor(s) to %s\n", static_cast<unsigned int>(capped.size()), anchors_file_path.string());
    return true;
}

std::vector<CAddress> ReadAnchors(const fs::path& anchors_file_path)
{
    static constexpr size_t MAX_ANCHORS = 2;
    std::vector<CAddress> anchors;

    if (!fs::exists(anchors_file_path)) {
        return anchors;
    }

    FILE* file = fsbridge::fopen(anchors_file_path, "rb");
    CAutoFile filein(file, SER_DISK, CLIENT_VERSION);
    if (!filein.IsNull()) {
        try {
            const uint64_t fileSize = fs::file_size(anchors_file_path);
            if (fileSize >= sizeof(uint256) && fileSize <= 1024 * 1024) {
                const uint64_t dataSize = fileSize - sizeof(uint256);
                std::vector<unsigned char> vchData(dataSize);
                if (dataSize > 0) {
                    filein.read(reinterpret_cast<char*>(vchData.data()), dataSize);
                }
                uint256 hashIn;
                filein >> hashIn;
                filein.fclose();

                CDataStream ssAnchors(vchData, SER_DISK, CLIENT_VERSION | ADDRV2_FORMAT);
                const uint256 hashTmp = Hash(ssAnchors.begin(), ssAnchors.end());
                if (hashIn == hashTmp) {
                    unsigned char pchMsgTmp[4];
                    ssAnchors >> FLATDATA(pchMsgTmp);
                    if (memcmp(pchMsgTmp, Params().MessageStart(), sizeof(pchMsgTmp)) == 0) {
                        CDataStream ssLegacy(ssAnchors.begin(), ssAnchors.end(), SER_DISK, CLIENT_VERSION);
                        try {
                            ssAnchors >> anchors;
                        } catch (const std::exception&) {
                            anchors.clear();
                            ssLegacy >> anchors;
                        }
                        if (anchors.size() > MAX_ANCHORS) {
                            anchors.resize(MAX_ANCHORS);
                        }
                    } else {
                        error("%s: Invalid network magic number in %s", __func__, anchors_file_path.string());
                    }
                } else {
                    error("%s: Checksum mismatch in %s", __func__, anchors_file_path.string());
                }
            }
        } catch (const std::exception& e) {
            error("%s: Deserialize or I/O error - %s", __func__, e.what());
            anchors.clear();
        }
        filein.fclose();
    }

    // Delete file after attempting to read so stale anchors aren't reused across crashes
    boost::system::error_code ec;
    fs::remove(anchors_file_path, ec);

    return anchors;
}