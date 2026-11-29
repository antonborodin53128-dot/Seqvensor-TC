#pragma once

#include <algorithm>
#include <atomic>
#include <cmath>

namespace tcdynamics
{
    inline float levelDb (float magnitude)
    {
        return 20.0f * std::log10 (std::max (1.0e-6f, magnitude));
    }

    inline float gainForDb (float db) { return std::exp (0.11512925465f * db); }

    inline float smoothing (double rate, double timeMs)
    {
        return (float) std::exp (-1000.0 / (rate * timeMs));
    }

    inline float gateReduction (float level, float threshold, float range, float ratio, float knee = 0.0f)
    {
        const float below = std::max (0.0f, threshold - level);
        const float distance = below < knee ? below * below / (2.0f * knee) : below - knee * 0.5f;
        return std::max (range, -distance * (ratio - 1.0f));
    }

    struct Gate
    {
        void reset (float range) { *this = {}; gain = gainForDb (range); }

        void configure (double rate, float threshold, float range, float ratio, float knee,
                        double attackMs, double holdMs, double releaseMs)
        {
            thresholdDb = threshold;
            rangeDb = range;
            expansion = ratio;
            kneeDb = knee;
            attack = smoothing (rate, attackMs);
            release = smoothing (rate, releaseMs);
            detectorRelease = smoothing (rate, 12.0);
            holdLength = (int) (rate * holdMs * 0.001);
        }

        void process (float level)
        {
            detector = std::max (level, detector * detectorRelease);
            const float db = levelDb (detector);
            if (db >= thresholdDb)
            {
                open = true;
                holdRemaining = holdLength;
            }
            else if (holdRemaining > 0)
                --holdRemaining;
            else if (db < thresholdDb - std::min (3.0f, kneeDb * 0.5f))
                open = false;
            // Once hold has expired, soften around the threshold even if hysteresis keeps the gate open.
            const float depth = holdRemaining > 0 ? 0.0f : gateReduction (db, thresholdDb, rangeDb, expansion, kneeDb);
            const float target = gainForDb (depth);
            const float coefficient = target > gain ? attack : release;
            gain = target + coefficient * (gain - target);
        }

        float gain = 1.0f, detector = 0.0f;
        bool open = false;

    private:
        float thresholdDb = -45.0f, rangeDb = -100.0f, expansion = 10.0f, kneeDb = 6.0f;
        float attack = 0.0f, release = 0.0f, detectorRelease = 0.0f;
        int holdLength = 0, holdRemaining = 0;
    };

    inline void accumulatePeak (std::atomic<float>& meter, float peak)
    {
        float previous = meter.load (std::memory_order_relaxed);
        while (peak > previous && ! meter.compare_exchange_weak (previous, peak, std::memory_order_relaxed)) {}
    }

    struct Compressor
    {
        struct Settings
        {
            float threshold, ratio, mix, makeup;
            double attackMs, releaseMs;
            bool autoRelease, limit;
        };

        void configure (double rate, Settings settings)
        {
            p = settings;
            detector = smoothing (rate, 3.0);
            attack = smoothing (rate, p.attackMs);
            release = smoothing (rate, p.releaseMs);
            fastRelease = smoothing (rate, std::max (5.0, p.releaseMs * 0.5));
            slowRelease = smoothing (rate, p.releaseMs * 3.0);
            activityTime = smoothing (rate, 120.0);
            limiterRelease = smoothing (rate, 50.0);
            slope = 1.0f / p.ratio - 1.0f;
        }

        void process (float& left, float& right)
        {
            const float peak = std::max (std::abs (left), std::abs (right));
            power = peak * peak + detector * (power - peak * peak);
            const float over = 10.0f * std::log10 (std::max (power, 1.0e-12f)) - p.threshold;

            constexpr float halfKnee = 3.0f;
            float target = 0.0f;
            if (over > halfKnee)
                target = slope * over;
            else if (over > -halfKnee)
            {
                const float x = over + halfKnee;
                target = slope * x * x / (4.0f * halfKnee);
            }

            const float drive = std::clamp (-target / 8.0f, 0.0f, 1.0f);
            activity = drive + activityTime * (activity - drive);
            const float recovery = p.autoRelease ? fastRelease + activity * (slowRelease - fastRelease) : release;
            const float coefficient = target < reductionDb ? attack : recovery;
            reductionDb = target + coefficient * (reductionDb - target);

            const float gain = p.makeup * (1.0f + p.mix * (gainForDb (reductionDb) - 1.0f));
            left *= gain;
            right *= gain;
            if (p.limit)
            {
                const float outputPeak = std::max (std::abs (left), std::abs (right));
                const float needed = outputPeak > 1.0f ? 1.0f / outputPeak : 1.0f;
                ceilingGain = needed < ceilingGain ? needed : needed + limiterRelease * (ceilingGain - needed);
                left *= ceilingGain;
                right *= ceilingGain;
            }
            else
                ceilingGain = 1.0f;
        }

        float gainReductionDb() const { return reductionDb + levelDb (ceilingGain); }

    private:
        Settings p { -18.0f, 4.0f, 1.0f, 1.0f, 10.0, 120.0, true, false };
        float power = 0.0f, activity = 0.0f, reductionDb = 0.0f, ceilingGain = 1.0f;
        float detector = 0.0f, attack = 0.0f, release = 0.0f, fastRelease = 0.0f, slowRelease = 0.0f;
        float activityTime = 0.0f, limiterRelease = 0.0f, slope = 0.0f;
    };
}
