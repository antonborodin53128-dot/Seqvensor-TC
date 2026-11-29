#include "LiveKey.h"

#include <algorithm>
#include <cmath>

LiveKeyAnalyzer::LiveKeyAnalyzer() : juce::Thread ("First Bar live key")
{
    ring.assign ((size_t) (48000.0 * 40.0), 0.0f);
    startThread (juce::Thread::Priority::low);
}

LiveKeyAnalyzer::~LiveKeyAnalyzer()
{
    stopThread (4000);
}

void LiveKeyAnalyzer::prepare (double deviceRate)
{
    if (deviceRate <= 0.0)
        return;
    // the thread only reads the ring while the rate is the one it was sized for
    if (std::abs (deviceRate - rate.load()) > 0.5 || ring.empty())
    {
        const int l = chanL.exchange (-1);   // pause the writer while the buffer is replaced
        std::vector<float> fresh ((size_t) (deviceRate * 40.0), 0.0f);
        {
            const juce::ScopedLock sl (stateLock);
            ring.swap (fresh);
            rate.store (deviceRate);
            written.store (0);
            lastSignal.store (-1);
            resetAt = 0;
            ++sourceRevision;
            state.bpm = state.bpmConfidence = 0.0;
        }
        chanL.store (l);
    }
}

void LiveKeyAnalyzer::setChannels (int left, int right)
{
    {
        const juce::ScopedLock sl (stateLock);
        chanR.store (left >= 0 ? right : -1);
        chanL.store (left);
        lastSignal.store (-1);
        resetAt = written.load();
        ++sourceRevision;
        const auto stamp = state.bpmStamp;
        state = State();
        state.bpmStamp = stamp;
        state.active = left >= 0;
    }
    notify();
}

void LiveKeyAnalyzer::setWanted (bool key, bool tempo)
{
    {
        const juce::ScopedLock sl (stateLock);
        wantKey.store (key);
        if (wantTempo.exchange (tempo) != tempo)
            state.bpm = state.bpmConfidence = 0.0;
    }
    notify();
}

void LiveKeyAnalyzer::reset()
{
    {
        const juce::ScopedLock sl (stateLock);
        resetAt = written.load();
        ++sourceRevision;
        state.bpm = state.bpmConfidence = 0.0;
    }
    notify();
}

void LiveKeyAnalyzer::push (const float* const* inputs, int numInputs, int numSamples)
{
    const int l = chanL.load();
    if (l < 0 || l >= numInputs || inputs[l] == nullptr || ring.empty())
        return;
    const int r = chanR.load();
    const float* a = inputs[l];
    const float* b = (r >= 0 && r < numInputs && inputs[r] != nullptr) ? inputs[r] : nullptr;

    const long long cap = (long long) ring.size();
    long long w = written.load (std::memory_order_relaxed);
    float peak = 0.0f;
    for (int i = 0; i < numSamples; ++i)
    {
        const float v = b != nullptr ? 0.5f * (a[i] + b[i]) : a[i];
        ring[(size_t) ((w + i) % cap)] = v;
        peak = std::max (peak, std::abs (v));
    }
    written.store (w + numSamples, std::memory_order_release);
    if (peak > 0.002f)   // about -54 dB: above the noise floor of an open input
        lastSignal.store (w + numSamples, std::memory_order_relaxed);
}

double LiveKeyAnalyzer::silenceSeconds() const
{
    const long long last = lastSignal.load (std::memory_order_relaxed);
    if (last < 0)
        return 1.0e9;
    return (double) (written.load (std::memory_order_relaxed) - last) / juce::jmax (1.0, rate.load());
}

LiveKeyAnalyzer::State LiveKeyAnalyzer::getState() const
{
    const juce::ScopedLock sl (stateLock);
    State s = state;
    s.active = chanL.load() >= 0;
    return s;
}

void LiveKeyAnalyzer::run()
{
    constexpr int keyIntervalMs = 4000;
    constexpr float minimumLevel = 0.0015f;
    std::vector<float> chunk;
    double nextKey = 0.0, nextTempo = 0.0;
    while (! threadShouldExit())
    {
        wait (wantTempo.load() ? liveTempoIntervalMs : keyIntervalMs);
        if (threadShouldExit())
            break;

        const auto now = juce::Time::getMillisecondCounterHiRes();
        double sr;
        long long revision, w, from;
        bool analyseKey, analyseBpm;
        size_t tempoSamples;
        {
            const juce::ScopedLock sl (stateLock);
            if (chanL.load() < 0)
                continue;

            revision = sourceRevision;
            sr = rate.load();
            w = written.load (std::memory_order_acquire);
            const auto cap = (long long) ring.size();
            const auto available = w - std::max (resetAt, w - cap + (long long) sr);
            if (available <= 0)
                continue;
            if (revision != seenRevision)
            {
                seenRevision = revision;
                analysedTo = resetAt;
                std::fill (std::begin (acc), std::end (acc), 0.0f);
                accSeconds = 0.0;
                shown = KeyGuess();
                pendTonic = -1;
                pendCount = 0;
                nextKey = nextTempo = 0.0;
            }

            analyseKey = wantKey.load() && now >= nextKey && (double) available >= sr * 6.0;
            analyseBpm = wantTempo.load() && now >= nextTempo && (double) available >= sr * liveTempoMinimumSeconds;
            if (! analyseKey && ! analyseBpm)
                continue;

            tempoSamples = analyseBpm ? (size_t) std::min (available, (long long) (sr * liveTempoWindowSeconds)) : 0;
            const auto count = analyseKey ? std::min (available, (long long) (sr * 30.0)) : (long long) tempoSamples;
            from = w - count;
            chunk.resize ((size_t) count);
            const auto first = from % cap;
            const auto beforeWrap = std::min (count, cap - first);
            std::copy_n (ring.data() + first, beforeWrap, chunk.data());
            std::copy_n (ring.data(), count - beforeWrap, chunk.data() + beforeWrap);
        }

        auto rms = [] (const float* samples, size_t count)
        {
            double energy = 0.0;
            for (size_t i = 0; i < count; ++i)
                energy += (double) samples[i] * samples[i];
            return (float) std::sqrt (energy / (double) count);
        };

        if (analyseBpm)
        {
            nextTempo = now + liveTempoIntervalMs;
            const auto* samples = chunk.data() + chunk.size() - tempoSamples;
            const auto level = rms (samples, tempoSamples);
            const auto tempo = level >= minimumLevel ? detectLiveTempo (samples, tempoSamples, sr) : TempoResult();
            const juce::ScopedLock sl (stateLock);
            if (sourceRevision == revision && wantTempo.load())
            {
                if (! analyseKey && ! wantKey.load())
                    state.level = level;
                if (tempo.confidence >= tempoMinConfidence)
                {
                    state.bpm = tempo.bpm;
                    state.bpmConfidence = tempo.confidence;
                    ++state.bpmStamp;
                }
            }
        }

        if (! analyseKey)
            continue;

        nextKey = now + keyIntervalMs;
        analysedTo = std::max (analysedTo, from);
        State s;
        s.active = true;
        s.level = rms (chunk.data(), chunk.size());

        // The key is judged from the whole song, not from the last half minute: only the audio that is new since the
        // last run goes through the network, and its notes are added to the song's histogram (the oldest part fades
        // with a half-life of three minutes, so a real key change still gets through).
        {
            const long long newCount = w - analysedTo;
            if ((double) newCount >= sr * 3.0)
            {
                std::vector<float> fresh (chunk.end() - (long) newCount, chunk.end());
                const KeyHist h = computeKeyHist (fresh, sr);
                const double secs = (double) newCount / sr;
                analysedTo = w;
                if (h.valid)
                {
                    const float keep = (float) std::pow (0.5, secs / 180.0);
                    for (int i = 0; i < 12; ++i)
                        acc[i] = acc[i] * keep + h.v[i];
                    accSeconds += secs;
                }
            }

            if (accSeconds >= 8.0)
            {
                const KeyGuess cand = guessKey (acc);
                if (cand.tonic >= 0 && cand.corr >= 0.4)
                {
                    if (shown.tonic < 0)
                    {
                        shown = cand;
                    }
                    else if (cand.tonic == shown.tonic && cand.minor == shown.minor)
                    {
                        shown = cand;
                        pendCount = 0;
                    }
                    else
                    {
                        // another key: it must fit clearly better than the one on screen, twice in a row (in the first
                        // half minute a smaller lead is enough, so that an early wrong guess is corrected quickly)
                        const double gap = cand.corr - keyScore (acc, shown.tonic, shown.minor);
                        if (gap >= (accSeconds < 30.0 ? 0.02 : 0.04))
                        {
                            if (cand.tonic == pendTonic && cand.minor == pendMinor)
                                ++pendCount;
                            else
                            {
                                pendTonic = cand.tonic;
                                pendMinor = cand.minor;
                                pendCount = 1;
                            }
                            if (pendCount >= 2)
                            {
                                shown = cand;
                                pendCount = 0;
                            }
                        }
                        else
                            pendCount = 0;
                    }
                }
            }
            s.key = shown;
            s.valid = shown.tonic >= 0;
            s.seconds = accSeconds;
        }

        const juce::ScopedLock sl (stateLock);
        if (sourceRevision != revision || ! wantKey.load())
            continue;
        state.level = s.level;
        if (s.valid || ! state.valid || s.level < minimumLevel)
        {
            state.key = s.key;
            state.valid = s.valid;
            state.seconds = s.seconds;
        }
    }
}
