#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "DuckCurve.h"
#include "RtSafety.h"
#include <array>
#include <atomic>
#include <cmath>

/**
    DuckerEngine

    The DSP heart of the ducker, deliberately kept free of any host / plugin
    plumbing so it can be unit-tested or reused on its own. Audio thread only,
    apart from prepare(), reset() and setCurve() (message thread) and the
    published getters (any thread).

    Model: a drawn curve (DuckCurve) gives the gain over one Rate division,
    from g = 1 (unity) down to g = 0 (all of Depth):

        gain in dB = -(1 - g) * Depth

    A playhead runs through the curve once per division:

        Sync   -> on the host's beat: every division plays the curve from its
                  start. With the transport playing it follows the host's
                  position; stopped, it keeps time on its own at the host's
                  tempo.
        Key    -> on the sidechain key: each time the key rises over Threshold
                  (with a little hysteresis, so a key hovering at the
                  threshold doesn't chatter) the curve starts again, waits at
                  its lowest point while the key stays loud, then plays out
                  and stays at its end until the next hit.
        DUCK   -> the manual key: all of Depth, for as long as it is down, in
                  either mode (a radio desk's talkover).

    Shift moves the curve later (or earlier) through the division; Smooth
    rounds off any step in it, so a hard GATE doesn't click.
*/
class DuckerEngine
{
public:
    /** What starts the curve. */
    enum class Source { Key, Sync };

    DuckerEngine() { setCurve (DuckCurve::defaultPoints()); }

    /** Sizes the per-sample steps for the sample rate. Call before process(),
        off the audio thread. Nothing is allocated, so the engine is ready the
        moment this returns. */
    void prepare (double sampleRate, int numChannels)
    {
        sr       = sampleRate > 0.0 ? sampleRate : 44100.0;
        channels = juce::jmax (1, numChannels);

        // The key detector: an instant peak follower with a short decay.
        detectorDecay = (float) std::exp (-1.0 / (kDetectorReleaseMs * 0.001 * sr));
        depthStep     = (float) (kDepthSmoothDb * 1000.0 / (kDepthSmoothMs * sr));
        updateSmoothing();
        reset();
    }

    /** Back to rest: the curve at its end, no key, the beat clock at zero. */
    void reset()
    {
        detector   = 0.0f;
        keyOpen    = false;
        keyPhase   = kKeyIdle;
        depthNow   = depthDb;
        beat       = 0.0;
        curveNow   = curveEnd();
        phaseNow   = 1.0f;
        cachedDb   = 0.0f;
        cachedGain = 1.0f;

        duckPublished.store (1.0f - curveNow, std::memory_order_relaxed);
        curvePublished.store (curveNow, std::memory_order_relaxed);
        phasePublished.store (1.0f, std::memory_order_relaxed);
        gainPublished.store (-(1.0f - curveNow) * depthNow, std::memory_order_relaxed);
        keyPublished.store (kFloorDb, std::memory_order_relaxed);
        inputPublished.store (kFloorDb, std::memory_order_relaxed);
        keyOpenPublished.store (false, std::memory_order_relaxed);
    }

    //==============================================================================
    // Settings. Each one is noexcept, clamps to its range and ignores a value
    // that isn't a finite number: one NaN reaching the gain would leave the
    // output silent until the next prepare().

    void setSource (Source s) noexcept { source = s; }

    /** The manual DUCK key. */
    void setManualDuck (bool held) noexcept { manual = held; }

    /** The key level, in dBFS, above which Key mode starts the curve. */
    void setThreshold (float db) noexcept
    {
        if (std::isfinite (db))
            thresholdDb = juce::jlimit (kFloorDb, 0.0f, db);
    }

    /** How far the signal goes down at the curve's bottom, in dB (0 to 60). */
    void setDepth (float db) noexcept
    {
        if (std::isfinite (db))
            depthDb = juce::jlimit (0.0f, kMaxDepthDb, db);
    }

    /** How long the gain takes to follow a step in the curve, in ms (0 to 50). */
    void setSmooth (float ms) noexcept
    {
        if (std::isfinite (ms) && ! juce::exactlyEqual (juce::jlimit (0.0f, kMaxSmoothMs, ms), smoothMs))
        {
            smoothMs = juce::jlimit (0.0f, kMaxSmoothMs, ms);
            updateSmoothing();
        }
    }

    /** How far the curve moves through the division, -0.5 (half earlier) to +0.5 (half later). */
    void setShift (float fraction) noexcept
    {
        if (std::isfinite (fraction))
            shift = juce::jlimit (-0.5f, 0.5f, fraction);
    }

    /** The curve's length: one division, in quarter notes (1 = a quarter note, 0.25 = a sixteenth). */
    void setRate (double quarters) noexcept
    {
        if (std::isfinite (quarters))
            rateQuarters = juce::jlimit (1.0 / 64.0, 16.0, quarters);
    }

    /** The host's transport for the block about to be processed: its tempo,
        whether it is playing, and where the block starts in quarter notes. */
    void setTransport (double bpm, bool playing, double ppqAtBlockStart) noexcept
    {
        if (std::isfinite (bpm) && bpm > 0.0)
            tempo = juce::jlimit (10.0, 999.0, bpm);

        hostPlaying = playing && std::isfinite (ppqAtBlockStart);
        if (hostPlaying)
            hostPpq = ppqAtBlockStart;
    }

    /** The curve, sampled into the engine's table. Message thread: the audio
        thread reads the table as it is written, so a block may hear a mix of
        the old curve and the new one (which Smooth hides). */
    void setCurve (const DuckCurve::Points& points) noexcept
    {
        for (size_t i = 0; i < kTableSize; ++i)
        {
            const float v = DuckCurve::valueAt (points, (float) i / (float) (kTableSize - 1));
            table[i].store (std::isfinite (v) ? juce::jlimit (0.0f, 1.0f, v) : 1.0f, std::memory_order_relaxed);
        }
        const float lowest = DuckCurve::lowestX (points);
        holdAt.store (std::isfinite (lowest) ? juce::jlimit (0.0f, 1.0f, lowest) : 0.0f, std::memory_order_relaxed);
    }

    //==============================================================================
    // Live state for the face, published once per block. Lock-free and safe to
    // read from any thread.

    /** How far down the curve has the signal, 0 (at unity) to 1 (all of Depth). */
    float getDuck() const noexcept { return duckPublished.load (std::memory_order_relaxed); }

    /** Where the playhead is in the curve, 0 to 1 (Shift included): the bead's x. */
    float getPhase() const noexcept { return phasePublished.load (std::memory_order_relaxed); }

    /** The curve's height where the playhead is, smoothed, 0 to 1: the bead's y. */
    float getCurveValue() const noexcept { return curvePublished.load (std::memory_order_relaxed); }

    /** The gain change being applied now, in dB (0 or below). */
    float getGainDb() const noexcept { return gainPublished.load (std::memory_order_relaxed); }

    /** The key's level, in dBFS (kFloorDb when there is none). */
    float getKeyDb() const noexcept { return keyPublished.load (std::memory_order_relaxed); }

    /** The input's peak level over the last block, before the duck, in dBFS
        (kFloorDb when quieter). */
    float getInputDb() const noexcept { return inputPublished.load (std::memory_order_relaxed); }

    /** Whether the key is above the threshold. */
    bool isKeyOpen() const noexcept { return keyOpenPublished.load (std::memory_order_relaxed); }

    /** The quietest level the detector reports, in dBFS. */
    static constexpr float kFloorDb = -60.0f;

    /** The most Depth there is, in dB. */
    static constexpr float kMaxDepthDb = 60.0f;

    /** The most Smooth there is, in ms. */
    static constexpr float kMaxSmoothMs = 50.0f;

    //==============================================================================
    /** Ducks `buffer` in place, keyed by `key` (the sidechain: nullptr, or no
        channels, is a silent key). One output sample per input sample, with no
        latency.

        Runs on the audio thread, so it must never allocate, lock or syscall.
        DUCKER_RT_NONBLOCKING marks it [[clang::nonblocking]] under the RTSan
        build, which enforces exactly that (no-op everywhere else). */
    void process (juce::AudioBuffer<float>& buffer, const juce::AudioBuffer<float>* key) noexcept DUCKER_RT_NONBLOCKING
    {
        const int numCh      = juce::jmin (buffer.getNumChannels(), channels);
        const int numSamples = buffer.getNumSamples();
        const int keyCh      = key != nullptr ? juce::jmin (key->getNumChannels(), kMaxKeyChannels) : 0;
        const bool keyed     = keyCh > 0 && key->getNumSamples() >= numSamples;

        // The input's level for the face, read before anything is ducked.
        float inputPeak = 0.0f;
        for (int ch = 0; ch < numCh; ++ch)
            inputPeak = juce::jmax (inputPeak, buffer.getMagnitude (ch, 0, numSamples));
        inputDbNow = inputPeak > kFloorGain ? juce::Decibels::gainToDecibels (inputPeak, kFloorDb) : kFloorDb;

        if (hostPlaying)
            beat = hostPpq;   // follow the host's position while it plays

        const double divisionsPerSample = tempo / (60.0 * sr * rateQuarters);
        const float  hold = holdAt.load (std::memory_order_relaxed);

        for (int s = 0; s < numSamples; ++s)
        {
            // 1) The key's level, and whether it is over the threshold.
            float peak = 0.0f;
            if (keyed)
                for (int ch = 0; ch < keyCh; ++ch)
                    peak = juce::jmax (peak, std::abs (key->getSample (ch, s)));
            const bool wasOpen = keyOpen;
            detectKey (peak);

            // 2) Where the playhead is in the curve, and the curve there.
            float target = 1.0f;
            if (source == Source::Sync)
            {
                const double division = beat / rateQuarters;
                const float  into     = (float) (division - std::floor (division));
                phaseNow = wrap01 (into - shift);
                target   = curveAt (phaseNow);
            }
            else
            {
                if (keyOpen && ! wasOpen)
                    keyPhase = 0.0f;                           // a new hit starts the curve again
                const float into = keyPhase - shift;
                const bool  inCurve = into >= 0.0f && into < 1.0f;
                phaseNow = inCurve ? into : 1.0f;
                target   = inCurve ? curveAt (into) : curveEnd();

                // On through the curve; while the key stays loud, wait at its lowest point.
                const float next = juce::jmin (kKeyIdle, keyPhase + (float) divisionsPerSample);
                const float wait = hold + shift;
                keyPhase = keyOpen && keyPhase <= wait ? juce::jmin (next, wait) : next;
            }
            beat += divisionsPerSample * rateQuarters;

            if (manual)
                target = 0.0f;

            // 3) Smooth, then the gain. Depth glides to a new setting rather than stepping.
            curveNow += smoothCoeff * (target - curveNow);
            if (std::abs (curveNow - target) < 1.0e-6f)
                curveNow = target;
            depthNow += juce::jlimit (-depthStep, depthStep, depthDb - depthNow);

            // 4) Apply it. At unity the samples are left exactly as they came in.
            const float gain = gainFor (-(1.0f - curveNow) * depthNow);
            if (gain < 1.0f)
                for (int ch = 0; ch < numCh; ++ch)
                    buffer.setSample (ch, s, buffer.getSample (ch, s) * gain);
        }

        publish();
    }

private:
    static constexpr size_t kTableSize = 257;   // the curve sampled at 256 steps
    static constexpr float  kKeyIdle   = 2.0f;  // KEY's playhead parked past the curve, Shift and all

    /** The curve at `x`, 0 to 1, from the table. */
    float curveAt (float x) const noexcept
    {
        const float pos = juce::jlimit (0.0f, 1.0f, x) * (float) (kTableSize - 1);
        const auto  i   = juce::jmin ((size_t) pos, kTableSize - 2);
        const float f   = pos - (float) i;
        const float a   = table[i].load (std::memory_order_relaxed);
        const float b   = table[i + 1].load (std::memory_order_relaxed);
        return a + f * (b - a);
    }

    float curveEnd() const noexcept { return table[kTableSize - 1].load (std::memory_order_relaxed); }

    static float wrap01 (float x) noexcept { return x - std::floor (x); }

    void updateSmoothing() noexcept
    {
        smoothCoeff = smoothMs <= 0.0f ? 1.0f : (float) (1.0 - std::exp (-1.0 / (smoothMs * 0.001 * sr)));
    }

    void detectKey (float peak) noexcept
    {
        detector = peak > detector ? peak : detector * detectorDecay;

        const float db = detector > kFloorGain ? juce::Decibels::gainToDecibels (detector, kFloorDb) : kFloorDb;
        if (keyOpen)
            keyOpen = db > thresholdDb - kHysteresisDb;
        else
            keyOpen = db > thresholdDb && detector > kFloorGain;
        keyDbNow = db;
    }

    /** The linear gain for a change of `db` (0 or below). The exp() is paid
        only when the gain has moved, so a steady duck costs nothing. */
    float gainFor (float db) noexcept
    {
        if (db >= 0.0f)
            return 1.0f;
        if (! juce::exactlyEqual (db, cachedDb))
        {
            cachedDb   = db;
            cachedGain = std::exp (db * kDbToNeper);
        }
        return cachedGain;
    }

    void publish() noexcept
    {
        duckPublished.store (1.0f - curveNow, std::memory_order_relaxed);
        curvePublished.store (curveNow, std::memory_order_relaxed);
        phasePublished.store (phaseNow, std::memory_order_relaxed);
        gainPublished.store (-(1.0f - curveNow) * depthNow, std::memory_order_relaxed);
        keyPublished.store (keyDbNow, std::memory_order_relaxed);
        inputPublished.store (inputDbNow, std::memory_order_relaxed);
        keyOpenPublished.store (keyOpen, std::memory_order_relaxed);
    }

    static constexpr int    kMaxKeyChannels    = 8;        // the most sidechain channels read
    static constexpr double kDetectorReleaseMs = 30.0;     // how fast the key's level falls once it stops
    static constexpr float  kHysteresisDb      = 3.0f;     // how far under the threshold the key must fall to let go
    static constexpr float  kFloorGain         = 0.001f;   // -60 dBFS: quieter than this is no key at all
    static constexpr double kDepthSmoothMs     = 50.0;     // a change of Depth glides...
    static constexpr double kDepthSmoothDb     = 60.0;     // ...at this many dB per kDepthSmoothMs
    static constexpr float  kDbToNeper         = 0.1151292546f;   // ln(10) / 20: dB to exp()'s argument

    double sr       = 44100.0;
    int    channels = 2;

    // Settings
    Source source       = Source::Sync;
    bool   manual       = false;
    float  thresholdDb  = -30.0f;
    float  depthDb      = 12.0f;
    float  smoothMs     = 2.0f;
    float  shift        = 0.0f;
    double rateQuarters = 1.0;
    double tempo        = 120.0;
    bool   hostPlaying  = false;
    double hostPpq      = 0.0;

    // The curve, sampled, and where KEY waits while the key is loud. Written
    // on the message thread, read on the audio thread.
    std::array<std::atomic<float>, kTableSize> table {};
    std::atomic<float> holdAt { 0.0f };

    // Derived
    float smoothCoeff   = 1.0f;
    float depthStep     = 0.0f;
    float detectorDecay = 0.0f;

    // State
    float  detector   = 0.0f;
    float  keyDbNow   = kFloorDb;
    float  inputDbNow = kFloorDb;
    bool   keyOpen    = false;
    float  keyPhase   = kKeyIdle;
    float  depthNow   = 12.0f;
    double beat       = 0.0;
    float  curveNow   = 1.0f;
    float  phaseNow   = 1.0f;

    // The last gain computed, and the change it was computed for.
    float cachedDb   = 0.0f;
    float cachedGain = 1.0f;

    // UI-facing snapshots, published once per block. Atomic so the editor's
    // message-thread timer can read them while the audio thread writes.
    std::atomic<float> duckPublished    { 0.0f };
    std::atomic<float> curvePublished   { 1.0f };
    std::atomic<float> phasePublished   { 1.0f };
    std::atomic<float> gainPublished    { 0.0f };
    std::atomic<float> keyPublished     { kFloorDb };
    std::atomic<float> inputPublished   { kFloorDb };
    std::atomic<bool>  keyOpenPublished { false };
};
