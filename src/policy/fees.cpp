// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2015 The Bitcoin developers
// Copyright (c) 2020-2026 The DECENOMY Core Developers
// Copyright (c) 2026 The KristaTech Core Developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or http://www.opensource.org/licenses/mit-license.php.

#include "policy/fees.h"
#include "policy/policy.h"

#include "amount.h"
#include "primitives/transaction.h"
#include "streams.h"
#include "txmempool.h"
#include "util.h"

#include <cmath>

void TxConfirmStats::Initialize(std::vector<double>& defaultBuckets,
                                unsigned int maxPeriods, double _decay, unsigned int _scale)
{
    buckets.clear();
    bucketMap.clear();
    decay = _decay;
    scale = (_scale > 0) ? _scale : 1;
    for (unsigned int i = 0; i < defaultBuckets.size(); i++) {
        buckets.push_back(defaultBuckets[i]);
        bucketMap[defaultBuckets[i]] = i;
    }
    confAvg.assign(maxPeriods, std::vector<double>(buckets.size(), 0.0));
    curBlockConf.assign(maxPeriods, std::vector<int>(buckets.size(), 0));
    unconfTxs.assign(maxPeriods, std::vector<int>(buckets.size(), 0));

    oldUnconfTxs.assign(buckets.size(), 0);
    curBlockTxCt.assign(buckets.size(), 0);
    txCtAvg.assign(buckets.size(), 0.0);
    curBlockVal.assign(buckets.size(), 0.0);
    avg.assign(buckets.size(), 0.0);
}

// Zero out the data for the current block
void TxConfirmStats::ClearCurrent(unsigned int nBlockHeight)
{
    for (unsigned int j = 0; j < buckets.size(); j++) {
        if (nBlockHeight % scale == 0) {
            const unsigned int bin = (nBlockHeight / scale) % unconfTxs.size();
            oldUnconfTxs[j] += unconfTxs[bin][j];
            unconfTxs[bin][j] = 0;
        }
        for (unsigned int i = 0; i < curBlockConf.size(); i++)
            curBlockConf[i][j] = 0;
        curBlockTxCt[j] = 0;
        curBlockVal[j] = 0;
    }
}


void TxConfirmStats::Record(int blocksToConfirm, double val)
{
    // blocksToConfirm is 1-based
    if (blocksToConfirm < 1)
        return;
    const unsigned int periodsToConfirm = static_cast<unsigned int>((blocksToConfirm + static_cast<int>(scale) - 1) / static_cast<int>(scale));
    auto itBucket = bucketMap.lower_bound(val);
    unsigned int bucketindex = (itBucket != bucketMap.end()) ? itBucket->second : static_cast<unsigned int>(buckets.size() - 1);
    for (size_t i = periodsToConfirm; i <= curBlockConf.size(); i++) {
        curBlockConf[i - 1][bucketindex]++;
    }
    curBlockTxCt[bucketindex]++;
    curBlockVal[bucketindex] += val;
}

void TxConfirmStats::UpdateMovingAverages()
{
    for (unsigned int j = 0; j < buckets.size(); j++) {
        for (unsigned int i = 0; i < confAvg.size(); i++)
            confAvg[i][j] = confAvg[i][j] * decay + curBlockConf[i][j];
        avg[j] = avg[j] * decay + curBlockVal[j];
        txCtAvg[j] = txCtAvg[j] * decay + curBlockTxCt[j];
    }
}

// returns -1 on error conditions
double TxConfirmStats::EstimateMedianVal(int confTarget, double sufficientTxVal,
                                         double successBreakPoint, bool requireGreater,
                                         unsigned int nBlockHeight) const
{
    // Counters for a bucket (or range of buckets)
    double nConf = 0; // Number of tx's confirmed within the confTarget
    double totalNum = 0; // Total number of tx's that were ever confirmed
    int extraNum = 0;  // Number of tx's still in mempool for confTarget or longer

    int maxbucketindex = buckets.size() - 1;
    const unsigned int maxPeriods = static_cast<unsigned int>(confAvg.size());
    unsigned int targetPeriods = (confTarget <= 0) ? 1U : static_cast<unsigned int>((confTarget + static_cast<int>(scale) - 1) / static_cast<int>(scale));
    if (targetPeriods > maxPeriods) {
        targetPeriods = maxPeriods;
    }

    // requireGreater means we are looking for the lowest feerate such that all higher
    // values pass, so we start at maxbucketindex (highest feerate) and look at succesively
    // smaller buckets until we reach failure.  Otherwise, we are looking for the highest
    // feerate such that all lower values fail, and we go in the opposite direction.
    unsigned int startbucket = requireGreater ? maxbucketindex : 0;
    int step = requireGreater ? -1 : 1;

    // We'll combine buckets until we have enough samples.
    // The near and far variables will define the range we've combined
    // The best variables are the last range we saw which still had a high
    // enough confirmation rate to count as success.
    // The cur variables are the current range we're counting.
    unsigned int curNearBucket = startbucket;
    unsigned int bestNearBucket = startbucket;
    unsigned int curFarBucket = startbucket;
    unsigned int bestFarBucket = startbucket;

    bool foundAnswer = false;
    unsigned int bins = unconfTxs.size();
    const unsigned int curPeriodHeight = nBlockHeight / scale;

    // Start counting from highest(default) or lowest feerate transactions
    for (int bucket = startbucket; bucket >= 0 && bucket <= maxbucketindex; bucket += step) {
        curFarBucket = bucket;
        nConf += confAvg[targetPeriods - 1][bucket];
        totalNum += txCtAvg[bucket];
        for (unsigned int confct = targetPeriods; confct < maxPeriods; confct++)
            extraNum += unconfTxs[(curPeriodHeight + bins - (confct % bins)) % bins][bucket];
        extraNum += oldUnconfTxs[bucket];
        // If we have enough transaction data points in this range of buckets,
        // we can test for success
        // (Only count the confirmed data points, so that each confirmation count
        // will be looking at the same amount of data and same bucket breaks)
        if (totalNum >= sufficientTxVal / (1 - decay)) {
            double curPct = nConf / (totalNum + extraNum);

            // Check to see if we are no longer getting confirmed at the success rate
            if (requireGreater && curPct < successBreakPoint)
                break;
            if (!requireGreater && curPct > successBreakPoint)
                break;

            // Otherwise update the cumulative stats, and the bucket variables
            // and reset the counters
            else {
                foundAnswer = true;
                nConf = 0;
                totalNum = 0;
                extraNum = 0;
                bestNearBucket = curNearBucket;
                bestFarBucket = curFarBucket;
                curNearBucket = bucket + step;
            }
        }
    }

    double median = -1;
    double txSum = 0;

    // Calculate the "average" feerate of the best bucket range that met success conditions
    // Find the bucket with the median transaction and then report the average feerate from that bucket
    // This is a compromise between finding the median which we can't since we don't save all tx's
    // and reporting the average which is less accurate
    unsigned int minBucket = bestNearBucket < bestFarBucket ? bestNearBucket : bestFarBucket;
    unsigned int maxBucket = bestNearBucket > bestFarBucket ? bestNearBucket : bestFarBucket;
    for (unsigned int j = minBucket; j <= maxBucket; j++) {
        txSum += txCtAvg[j];
    }
    if (foundAnswer && txSum != 0) {
        txSum = txSum / 2;
        for (unsigned int j = minBucket; j <= maxBucket; j++) {
            if (txCtAvg[j] < txSum)
                txSum -= txCtAvg[j];
            else { // we're in the right bucket
                median = avg[j] / txCtAvg[j];
                break;
            }
        }
    }

    LogPrint(BCLog::ESTIMATEFEE, "%3d: For conf success %s %4.2f need feerate %s: %12.5g from buckets %8g - %8g  Cur Bucket stats %6.2f%%  %8.1f/(%.1f+%d mempool)\n",
             confTarget, requireGreater ? ">" : "<", successBreakPoint,
             requireGreater ? ">" : "<", median, buckets[minBucket], buckets[maxBucket],
             100 * nConf / (totalNum + extraNum), nConf, totalNum, extraNum);

    return median;
}

void TxConfirmStats::Write(CAutoFile& fileout) const
{
    fileout << decay;
    fileout << buckets;
    fileout << avg;
    fileout << txCtAvg;
    fileout << confAvg;
}

void TxConfirmStats::Read(CAutoFile& filein, unsigned int _scale)
{
    // Read data file into temporary variables and do some very basic sanity checking
    std::vector<double> fileBuckets;
    std::vector<double> fileAvg;
    std::vector<std::vector<double> > fileConfAvg;
    std::vector<double> fileTxCtAvg;
    double fileDecay;
    size_t maxConfirms;
    size_t numBuckets;

    filein >> fileDecay;
    if (!std::isfinite(fileDecay) || fileDecay <= 0.0 || fileDecay >= 1.0)
        throw std::runtime_error("Corrupt estimates file. Decay must be finite and between 0 and 1 (non-inclusive)");
    filein >> fileBuckets;
    numBuckets = fileBuckets.size();
    if (numBuckets <= 1 || numBuckets > 1000)
        throw std::runtime_error("Corrupt estimates file. Must have between 2 and 1000 feerate buckets");
    for (size_t i = 0; i < numBuckets; ++i) {
        if (!std::isfinite(fileBuckets[i]) || fileBuckets[i] < 0.0 || (i > 0 && fileBuckets[i] <= fileBuckets[i - 1])) {
            throw std::runtime_error("Corrupt estimates file. Feerate buckets must be finite, non-negative, and strictly increasing");
        }
    }
    filein >> fileAvg;
    if (fileAvg.size() != numBuckets)
        throw std::runtime_error("Corrupt estimates file. Mismatch in feerate average bucket count");
    for (double v : fileAvg) {
        if (!std::isfinite(v) || v < 0.0) {
            throw std::runtime_error("Corrupt estimates file. Invalid feerate average value");
        }
    }
    filein >> fileTxCtAvg;
    if (fileTxCtAvg.size() != numBuckets)
        throw std::runtime_error("Corrupt estimates file. Mismatch in tx count bucket count");
    for (double v : fileTxCtAvg) {
        if (!std::isfinite(v) || v < 0.0) {
            throw std::runtime_error("Corrupt estimates file. Invalid tx count average value");
        }
    }
    filein >> fileConfAvg;
    maxConfirms = fileConfAvg.size();
    if (maxConfirms <= 0 || maxConfirms > 6 * 24 * 7) // one week
        throw std::runtime_error("Corrupt estimates file.  Must maintain estimates for between 1 and 1008 (one week) confirms");
    for (unsigned int i = 0; i < maxConfirms; i++) {
        if (fileConfAvg[i].size() != numBuckets)
            throw std::runtime_error("Corrupt estimates file. Mismatch in feerate conf average bucket count");
        for (double v : fileConfAvg[i]) {
            if (!std::isfinite(v) || v < 0.0) {
                throw std::runtime_error("Corrupt estimates file. Invalid conf average value");
            }
        }
    }
    // Now that we've processed the entire feerate estimate data file and not
    // thrown any errors, we can copy it to our data structures
    scale = (_scale > 0) ? _scale : 1;
    decay = fileDecay;
    buckets = fileBuckets;
    avg = fileAvg;
    confAvg = fileConfAvg;
    txCtAvg = fileTxCtAvg;
    bucketMap.clear();

    // Resize the current block variables which aren't stored in the data file
    // to match the number of confirms and buckets
    curBlockConf.resize(maxConfirms);
    for (unsigned int i = 0; i < maxConfirms; i++) {
        curBlockConf[i].assign(buckets.size(), 0);
    }
    curBlockTxCt.assign(buckets.size(), 0);
    curBlockVal.assign(buckets.size(), 0.0);

    unconfTxs.resize(maxConfirms);
    for (unsigned int i = 0; i < maxConfirms; i++) {
        unconfTxs[i].assign(buckets.size(), 0);
    }
    oldUnconfTxs.assign(buckets.size(), 0);

    for (unsigned int i = 0; i < buckets.size(); i++)
        bucketMap[buckets[i]] = i;

    LogPrint(BCLog::ESTIMATEFEE, "Reading estimates: %u buckets counting confirms up to %u periods (scale %u)\n",
            numBuckets, maxConfirms, scale);
}

unsigned int TxConfirmStats::NewTx(unsigned int nBlockHeight, double val)
{
    auto itBucket = bucketMap.lower_bound(val);
    unsigned int bucketindex = (itBucket != bucketMap.end()) ? itBucket->second : static_cast<unsigned int>(buckets.size() - 1);
    unsigned int blockIndex = (nBlockHeight / scale) % unconfTxs.size();
    unconfTxs[blockIndex][bucketindex]++;
    return bucketindex;
}

void TxConfirmStats::removeTx(unsigned int entryHeight, unsigned int nBestSeenHeight, unsigned int bucketindex)
{
    if (unconfTxs.empty() || bucketindex >= oldUnconfTxs.size() || bucketindex >= unconfTxs[0].size()) {
        LogPrint(BCLog::ESTIMATEFEE, "Blockpolicy error, out-of-range bucketIndex=%u for removeTx\n", bucketindex);
        return;
    }
    int blocksAgo = static_cast<int>(nBestSeenHeight / scale) - static_cast<int>(entryHeight / scale);
    if (nBestSeenHeight == 0)  // the BlockPolicyEstimator hasn't seen any blocks yet
        blocksAgo = 0;
    if (blocksAgo < 0) {
        LogPrint(BCLog::ESTIMATEFEE, "Blockpolicy error, blocks ago is negative for mempool tx\n");
        return;  //This can't happen because we call this with our best seen height, no entries can have higher
    }

    if (blocksAgo >= (int)unconfTxs.size()) {
        if (oldUnconfTxs[bucketindex] > 0)
            oldUnconfTxs[bucketindex]--;
        else
            LogPrint(BCLog::ESTIMATEFEE, "Blockpolicy error, mempool tx removed from >%u periods,bucketIndex=%u already\n",
                     static_cast<unsigned int>(unconfTxs.size()), bucketindex);
    }
    else {
        unsigned int blockIndex = (entryHeight / scale) % unconfTxs.size();
        if (unconfTxs[blockIndex][bucketindex] > 0)
            unconfTxs[blockIndex][bucketindex]--;
        else
            LogPrint(BCLog::ESTIMATEFEE, "Blockpolicy error, mempool tx removed from blockIndex=%u,bucketIndex=%u already\n",
                     blockIndex, bucketindex);
    }
}

void CBlockPolicyEstimator::removeTx(uint256 hash)
{
    std::map<uint256, TxStatsInfo>::iterator pos = mapMemPoolTxs.find(hash);
    if (pos == mapMemPoolTxs.end()) {
        LogPrint(BCLog::ESTIMATEFEE, "Blockpolicy error mempool tx %s not found for removeTx\n",
                 hash.ToString().c_str());
        return;
    }
    unsigned int entryHeight = pos->second.blockHeight;
    unsigned int bucketIndex = pos->second.bucketIndex;

    shortStats.removeTx(entryHeight, nBestSeenHeight, bucketIndex);
    feeStats.removeTx(entryHeight, nBestSeenHeight, bucketIndex);
    longStats.removeTx(entryHeight, nBestSeenHeight, bucketIndex);
    mapMemPoolTxs.erase(hash);
}

CBlockPolicyEstimator::CBlockPolicyEstimator(const CFeeRate& _minRelayFee)
    : nBestSeenHeight(0)
{
    minTrackedFee = _minRelayFee < CFeeRate(MIN_FEERATE) ? CFeeRate(MIN_FEERATE) : _minRelayFee;
    std::vector<double> vfeelist;
    for (double bucketBoundary = minTrackedFee.GetFeePerK(); bucketBoundary <= MAX_FEERATE; bucketBoundary *= FEE_SPACING) {
        vfeelist.push_back(bucketBoundary);
    }
    vfeelist.push_back(INF_FEERATE);
    shortStats.Initialize(vfeelist, SHORT_BLOCK_PERIODS, SHORT_DECAY, SHORT_SCALE);
    feeStats.Initialize(vfeelist, MAX_BLOCK_CONFIRMS, DEFAULT_DECAY, 1);
    longStats.Initialize(vfeelist, LONG_BLOCK_PERIODS, LONG_DECAY, LONG_SCALE);
}

void CBlockPolicyEstimator::processTransaction(const CTxMemPoolEntry& entry, bool fCurrentEstimate)
{

    unsigned int txHeight = entry.GetHeight();
    uint256 hash = entry.GetTx().GetHash();
    if (mapMemPoolTxs.count(hash)) {
        LogPrint(BCLog::ESTIMATEFEE, "Blockpolicy error mempool tx %s already being tracked\n",
                 hash.ToString().c_str());
    return;
    }

    if (txHeight < nBestSeenHeight) {
        // Ignore side chains and re-orgs; assuming they are random they don't
        // affect the estimate.  We'll potentially double count transactions in 1-block reorgs.
        return;
    }

    // Only want to be updating estimates when our blockchain is synced,
    // otherwise we'll miscalculate how many blocks its taking to get included.
    if (!fCurrentEstimate)
        return;

    if (!entry.WasClearAtEntry()) {
        // This transaction depends on other transactions in the mempool to
        // be included in a block before it will be able to be included, so
        // we shouldn't include it in our calculations
        return;
    }

    // Feerates are stored and reported as KRISTA-per-kb:
    CFeeRate feeRate(entry.GetFee(), entry.GetTxSize());
    const double rate = static_cast<double>(feeRate.GetFeePerK());

    mapMemPoolTxs[hash].blockHeight = txHeight;
    const unsigned int bucketIndex = feeStats.NewTx(txHeight, rate);
    shortStats.NewTx(txHeight, rate);
    longStats.NewTx(txHeight, rate);
    mapMemPoolTxs[hash].bucketIndex = bucketIndex;
}

void CBlockPolicyEstimator::processBlockTx(unsigned int nBlockHeight, const CTxMemPoolEntry& entry)
{

    if (!entry.WasClearAtEntry()) {
        // This transaction depended on other transactions in the mempool to
        // be included in a block before it was able to be included, so
        // we shouldn't include it in our calculations
        return;
    }

    // How many blocks did it take for miners to include this transaction?
    // blocksToConfirm is 1-based, so a transaction included in the earliest
    // possible block has confirmation count of 1
    int blocksToConfirm = nBlockHeight - entry.GetHeight();
    if (blocksToConfirm <= 0) {
        // This can't happen because we don't process transactions from a block with a height
        // lower than our greatest seen height
        LogPrint(BCLog::ESTIMATEFEE, "Blockpolicy error Transaction had negative blocksToConfirm\n");
        return;
    }

    // Feerates are stored and reported as KRISTA-per-kb:
    CFeeRate feeRate(entry.GetFee(), entry.GetTxSize());
    const double rate = static_cast<double>(feeRate.GetFeePerK());

    shortStats.Record(blocksToConfirm, rate);
    feeStats.Record(blocksToConfirm, rate);
    longStats.Record(blocksToConfirm, rate);
}

void CBlockPolicyEstimator::processBlock(unsigned int nBlockHeight,
                                         std::vector<CTxMemPoolEntry>& entries, bool fCurrentEstimate)
{
    if (nBlockHeight <= nBestSeenHeight) {
        // Ignore side chains and re-orgs; assuming they are random
        // they don't affect the estimate.
        // And if an attacker can re-org the chain at will, then
        // you've got much bigger problems than "attacker can influence
        // transaction fees."
        return;
    }
    nBestSeenHeight = nBlockHeight;

    // Only want to be updating estimates when our blockchain is synced,
    // otherwise we'll miscalculate how many blocks its taking to get included.
    if (!fCurrentEstimate)
        return;

    // Clear the current block state
    shortStats.ClearCurrent(nBlockHeight);
    feeStats.ClearCurrent(nBlockHeight);
    longStats.ClearCurrent(nBlockHeight);

    // Repopulate the current block state
    for (unsigned int i = 0; i < entries.size(); i++)
        processBlockTx(nBlockHeight, entries[i]);

    // Update all exponential averages with the current block state
    shortStats.UpdateMovingAverages();
    feeStats.UpdateMovingAverages();
    longStats.UpdateMovingAverages();

    LogPrint(BCLog::ESTIMATEFEE, "Blockpolicy after updating estimates for %u confirmed entries, new mempool map size %u\n",
             entries.size(), mapMemPoolTxs.size());
}

CFeeRate CBlockPolicyEstimator::estimateFee(int confTarget)
{
    // Return failure if trying to analyze a target we're not tracking
    if (confTarget <= 0 || (unsigned int)confTarget > feeStats.GetMaxConfirms())
        return CFeeRate(0);

    double median = feeStats.EstimateMedianVal(confTarget, SUFFICIENT_FEETXS, MIN_SUCCESS_PCT, true, nBestSeenHeight);

    if (median < 0)
        return CFeeRate(0);

    return CFeeRate(median);
}

double CBlockPolicyEstimator::estimateCombinedFee(unsigned int confTarget, double sufficientTxs, double successBreakPoint, unsigned int nBlockHeight, FeeCalculation* feeCalc, bool longOnly) const
{
    double estimate = -1;
    if (!longOnly && confTarget <= shortStats.GetMaxConfirms()) {
        estimate = shortStats.EstimateMedianVal(confTarget, sufficientTxs, successBreakPoint, true, nBlockHeight);
        if (estimate < 0 && confTarget <= feeStats.GetMaxConfirms()) {
            estimate = feeStats.EstimateMedianVal(confTarget, SUFFICIENT_FEETXS, successBreakPoint, true, nBlockHeight);
        }
    } else if (!longOnly && confTarget <= feeStats.GetMaxConfirms()) {
        estimate = feeStats.EstimateMedianVal(confTarget, SUFFICIENT_FEETXS, successBreakPoint, true, nBlockHeight);
    }
    if (estimate < 0 && confTarget <= longStats.GetMaxConfirms()) {
        estimate = longStats.EstimateMedianVal(confTarget, SUFFICIENT_TXS_LONG, successBreakPoint, true, nBlockHeight);
    }
    if (feeCalc && estimate >= 0) {
        feeCalc->returnedTarget = static_cast<int>(confTarget);
        feeCalc->desiredSuccess = successBreakPoint;
    }
    return estimate;
}

CFeeRate CBlockPolicyEstimator::estimateSmartFee(int confTarget, int *answerFoundAtTarget, const CTxMemPool& pool)
{
    if (answerFoundAtTarget)
        *answerFoundAtTarget = confTarget;
    if (confTarget <= 0 || static_cast<unsigned int>(confTarget) > longStats.GetMaxConfirms())
        return CFeeRate(0);

    double median = -1;
    unsigned int target = static_cast<unsigned int>(confTarget);
    while (median < 0 && target <= feeStats.GetMaxConfirms()) {
        median = feeStats.EstimateMedianVal(target++, SUFFICIENT_FEETXS, MIN_SUCCESS_PCT, true, nBestSeenHeight);
    }
    if (median < 0) {
        if (target <= feeStats.GetMaxConfirms()) {
            target = feeStats.GetMaxConfirms() + 1;
        }
        while (median < 0 && target <= longStats.GetMaxConfirms()) {
            median = longStats.EstimateMedianVal(target, SUFFICIENT_TXS_LONG, MIN_SUCCESS_PCT, true, nBestSeenHeight);
            if (median >= 0) {
                ++target;
                break;
            }
            target += longStats.GetScale();
        }
    }

    if (answerFoundAtTarget)
        *answerFoundAtTarget = static_cast<int>(target) - 1;

    // If mempool is limiting txs , return at least the min feerate from the mempool
    CAmount minPoolFee = pool.GetMinFee(GetArg("-maxmempool", DEFAULT_MAX_MEMPOOL_SIZE) * 1000000).GetFeePerK();
    if (minPoolFee > 0 && minPoolFee > median)
        return CFeeRate(minPoolFee);

    if (median < 0)
        return CFeeRate(0);

    return CFeeRate(median);
}

CFeeRate CBlockPolicyEstimator::estimateSmartFee(int confTarget, FeeCalculation* feeCalc, bool conservative, const CTxMemPool& pool)
{
    const int maxTarget = static_cast<int>(longStats.GetMaxConfirms());
    const int clampedTarget = std::max(1, std::min(confTarget, maxTarget));
    if (feeCalc) {
        feeCalc->returnedTarget = clampedTarget;
        feeCalc->desiredSuccess = SUCCESS_PCT;
        feeCalc->conservative = conservative;
    }

    auto findHorizonEstimate = [&](int startTarget, double successPct, bool longOnly, int* foundTargetOut) -> double {
        double est = -1;
        int t = std::max(1, std::min(startTarget, maxTarget));
        while (est < 0 && t <= maxTarget) {
            const double suff = (!longOnly && static_cast<unsigned int>(t) <= shortStats.GetMaxConfirms())
                                    ? SUFFICIENT_TXS_SHORT
                                    : SUFFICIENT_FEETXS;
            FeeCalculation stepCalc;
            est = estimateCombinedFee(static_cast<unsigned int>(t), suff, successPct, nBestSeenHeight, &stepCalc, longOnly);
            if (est >= 0) {
                if (foundTargetOut) *foundTargetOut = stepCalc.returnedTarget;
                break;
            }
            if (t < static_cast<int>(feeStats.GetMaxConfirms())) {
                ++t;
            } else {
                t += static_cast<int>(longStats.GetScale());
            }
        }
        return est;
    };

    int returnedTarget = clampedTarget;
    double median = findHorizonEstimate(clampedTarget, SUCCESS_PCT, false, &returnedTarget);
    if (feeCalc) {
        feeCalc->returnedTarget = returnedTarget;
    }

    if (conservative) {
        int consTarget = 0;
        const int dblTarget = std::min(maxTarget, clampedTarget * 2);
        const double consLong = findHorizonEstimate(dblTarget, DOUBLE_SUCCESS_PCT, true, &consTarget);
        if (consLong > median) {
            median = consLong;
            if (feeCalc && consTarget > 0) {
                feeCalc->returnedTarget = consTarget;
                feeCalc->desiredSuccess = DOUBLE_SUCCESS_PCT;
            }
        }
        if (static_cast<unsigned int>(clampedTarget) <= shortStats.GetMaxConfirms()) {
            const double shortEst = shortStats.EstimateMedianVal(clampedTarget, SUFFICIENT_TXS_SHORT, SUCCESS_PCT, true, nBestSeenHeight);
            if (shortEst > median) {
                median = shortEst;
            }
        }
    }

    CAmount minPoolFee = pool.GetMinFee(GetArg("-maxmempool", DEFAULT_MAX_MEMPOOL_SIZE) * 1000000).GetFeePerK();
    if (minPoolFee > 0 && minPoolFee > median) {
        return CFeeRate(minPoolFee);
    }

    if (median < 0) {
        return CFeeRate(0);
    }

    return CFeeRate(median);
}

double CBlockPolicyEstimator::estimatePriority(int confTarget)
{
    return -1;
}

double CBlockPolicyEstimator::estimateSmartPriority(int confTarget, int *answerFoundAtTarget, const CTxMemPool& pool)
{
    if (answerFoundAtTarget)
        *answerFoundAtTarget = confTarget;

    // If mempool is limiting txs, no priority txs are allowed
    CAmount minPoolFee = pool.GetMinFee(GetArg("-maxmempool", DEFAULT_MAX_MEMPOOL_SIZE) * 1000000).GetFeePerK();
    if (minPoolFee > 0)
        return INF_PRIORITY;

    return -1;
}

static constexpr uint32_t FEE_ESTIMATES_V2_MARKER = 0x4B544632U; // "KTF2"

void CBlockPolicyEstimator::Write(CAutoFile& fileout)
{
    fileout << nBestSeenHeight;
    feeStats.Write(fileout);
    fileout << FEE_ESTIMATES_V2_MARKER;
    shortStats.Write(fileout);
    longStats.Write(fileout);
}

void CBlockPolicyEstimator::Read(CAutoFile& filein, int nFileVersion)
{
    int nFileBestSeenHeight = 0;
    filein >> nFileBestSeenHeight;

    TxConfirmStats tmpFee;
    tmpFee.Read(filein, 1);

    TxConfirmStats tmpShort;
    TxConfirmStats tmpLong;
    bool loadedV2 = false;
    bool sawMarker = false;
    try {
        uint32_t marker = 0;
        filein >> marker;
        sawMarker = true;
        if (marker != FEE_ESTIMATES_V2_MARKER) {
            throw std::runtime_error("Corrupt estimates file. Invalid horizon marker");
        }
        tmpShort.Read(filein, SHORT_SCALE);
        tmpLong.Read(filein, LONG_SCALE);
        loadedV2 = true;
    } catch (const std::ios_base::failure&) {
        if (sawMarker) {
            throw;
        }
        // Legacy v1 fee_estimates.dat files only serialize the medium horizon (feeStats).
    }

    if (loadedV2) {
        if (tmpShort.GetBuckets() != tmpFee.GetBuckets() || tmpLong.GetBuckets() != tmpFee.GetBuckets()) {
            throw std::runtime_error("Corrupt estimates file. Bucket mismatch across estimation horizons");
        }
    } else {
        std::vector<double> fallbackBuckets = tmpFee.GetBuckets();
        tmpShort.Initialize(fallbackBuckets, SHORT_BLOCK_PERIODS, SHORT_DECAY, SHORT_SCALE);
        tmpLong.Initialize(fallbackBuckets, LONG_BLOCK_PERIODS, LONG_DECAY, LONG_SCALE);
    }

    nBestSeenHeight = nFileBestSeenHeight;
    feeStats = std::move(tmpFee);
    shortStats = std::move(tmpShort);
    longStats = std::move(tmpLong);
}
