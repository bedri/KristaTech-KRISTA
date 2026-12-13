// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2014 The Bitcoin developers
// Copyright (c) 2017-2019 The PIVX developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "amount.h"

#include "tinyformat.h"

#include <limits>

const std::string CURRENCY_UNIT = "KRISTA";

CFeeRate::CFeeRate(const CAmount& nFeePaid, size_t nSize)
{
    if (nSize > 0)
        nSatoshisPerK = nFeePaid * 1000 / nSize;
    else
        nSatoshisPerK = 0;
}

CAmount CFeeRate::GetFee(size_t nSize) const
{
    const __int128 raw = (static_cast<__int128>(nSatoshisPerK) * static_cast<__int128>(nSize)) / 1000;
    CAmount nFee = 0;
    if (raw > static_cast<__int128>(std::numeric_limits<CAmount>::max())) {
        nFee = std::numeric_limits<CAmount>::max();
    } else if (raw < static_cast<__int128>(std::numeric_limits<CAmount>::min())) {
        nFee = std::numeric_limits<CAmount>::min();
    } else {
        nFee = static_cast<CAmount>(raw);
    }

    if (nFee == 0 && nSatoshisPerK > 0)
        nFee = nSatoshisPerK;

    return nFee;
}

std::string CFeeRate::ToString() const
{
    return strprintf("%d.%08d %s/kB", nSatoshisPerK / COIN, nSatoshisPerK % COIN, CURRENCY_UNIT);
}
