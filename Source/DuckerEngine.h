#pragma once

#include <juce_audio_basics/juce_audio_basics.h>
#include "RtSafety.h"
#include <atomic>
#include <cmath>
#include <limits>

/**
    DuckerEngine

    The DSP heart of the ducker, deliberately kept free of any host / plugin
    plumbing so it can be unit-tested or reused on its own. Audio thread only,
    apart from prepare() and reset() (message thread, before playback) and the
    published getters (any thread).

    Model: one duck envelope `duck` in [0, 1] turns the signal down by
    `duck * depth` decibels:

        duck == 0  -> unity, and the samples pass through untouched
        duck == 1  -> the full Depth of reduction

    The envelope rises over Attack while the duck is held, stays down for
    Hold once nothing holds it any more, then comes back up over Release. It
    moves in a straight line in decibels, so the gain glides like a fader
    rather than stepping.

    What holds the duck down:

        Key    -> the sidechain key, while its level is above Threshold (with
                  a little hysteresis, so a key hovering at the threshold
                  doesn't chatter).
        Sync   -> a pulse on every Rate division of the host's beat, as long
                  as Attack: the duck falls on the beat, holds and recovers.
                  With the transport playing it follows the host's position;
                  stopped, it keeps time on its own at the host's tempo.
        DUCK   -> the manual key, held for as long as it is down, in either
                  mode (a radio desk's talkover).
*/
class DuckerEngine
{
public:
    /** What triggers the duck. */
    enum class Source { Key, Sync };

    DuckerEngine() = default;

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
        updateSteps();
        reset();
    }

    /** Back to rest: no duck, no key, the beat clock at zero. */
    void reset()
    {
        duck        = 0.0f;
        detector    = 0.0f;
        keyOpen     = false;
        holdLeft    = 0;
        pulseLeft   = 0;
        depthNow    = depthDb;
        beat        = 0.0;
        lastSlot    = std::numeric_limits<long long>::min();
        wasPlaying  = false;
        cachedDuck  = 0.0f;
        cachedDepth = depthNow;
        cachedGain  = 1.0f;

        duckPublished.store (0.0f, std::memory_order_relaxed);
        gainPublished.store (0.0f, std::memory_order_relaxed);
        keyPublished.store (kFloorDb, std::memory_order_relaxed);
        inputPublished.store (kFloorDb, std::memory_order_relaxed);
        keyOpenPublished.store (false, std::memory_order_relaxed);
        pulsePublished.store (0.0f, std::memory_order_relaxed);
    }

    //==============================================================================
    // Settings. Each one is noexcept, clamps to its range and ignores a value
    // that isn't a finite number: one NaN reaching the envelope would leave the
    // output silent until the next prepare().

    void setSource (Source s) noexcept { source = s; }

    /** The manual DUCK key. */
    void setManualDuck (bool held) noexcept { manual = held; }

    /** The key level, in dBFS, above which Key mode ducks. */
    void setThreshold (float db) noexcept
    {
        if (std::isfinite (db))
            thresholdDb = juce::jlimit (kFloorDb, 0.0f, db);
    }

    /** How far the signal goes down, in dB (0 to 60; positive means down). */
    void setDepth (float db) noexcept
    {
        if (std::isfinite (db))
            depthDb = juce::jlimit (0.0f, kMaxDepthDb, db);
    }

    /** Attack, Hold and Release, in milliseconds. */
    void setTimes (float attack, float hold, float release) noexcept
    {
        bool changed = false;
        if (std::isfinite (attack))  { attackMs  = juce::jlimit (kMinRampMs, 5000.0f, attack);  changed = true; }
        if (std::isfinite (hold))    { holdMs    = juce::jlimit (0.0f, 5000.0f, hold);          changed = true; }
        if (std::isfinite (release)) { releaseMs = juce::jlimit (kMinRampMs, 10000.0f, release); changed = true; }
        if (changed)
            updateSteps();
    }

    /** Sync mode's division, in quarter notes (1 = a quarter note, 0.25 = a sixteenth). */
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

    //==============================================================================
    // Live state for the face, published once per block. Lock-free and safe to
    // read from any thread.

    /** The duck envelope, 0 (at rest) to 1 (all the way down). */
    float getDuck() const noexcept { return duckPublished.load (std::memory_order_relaxed); }

    /** The gain change being applied now, in dB (0 or below). */
    float getGainDb() const noexcept { return gainPublished.load (std::memory_order_relaxed); }

    /** The key's level, in dBFS (kFloorDb when there is none). */
    float getKeyDb() const noexcept { return keyPublished.load (std::memory_order_relaxed); }

    /** The input's peak level over the last block, before the duck, in dBFS
        (kFloorDb when quieter). */
    float getInputDb() const noexcept { return inputPublished.load (std::memory_order_relaxed); }

    /** Whether the key is above the threshold. */
    bool isKeyOpen() const noexcept { return keyOpenPublished.load (std::memory_order_relaxed); }

    /** How far through the current Sync division the beat is, 0 to 1. */
    float getPulsePhase() const noexcept { return pulsePublished.load (std::memory_order_relaxed); }

    /** The quietest level the detector reports, in dBFS. */
    static constexpr float kFloorDb = -60.0f;

    /** The most Depth there is, in dB. */
    static constexpr float kMaxDepthDb = 60.0f;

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

        startBlockClock();
        const double beatsPerSample = tempo / (60.0 * sr);

        for (int s = 0; s < numSamples; ++s)
        {
            // 1) The key's level, and whether it is over the threshold.
            float peak = 0.0f;
            if (keyed)
                for (int ch = 0; ch < keyCh; ++ch)
                    peak = juce::jmax (peak, std::abs (key->getSample (ch, s)));
            detectKey (peak);

            // 2) Sync's pulse on each division of the beat.
            advanceBeat (beatsPerSample);

            // 3) What holds the duck down, then the envelope.
            advanceEnvelope();

            // 4) Apply it. At rest the samples are left exactly as they came in.
            const float gain = currentGain();
            if (gain < 1.0f)
                for (int ch = 0; ch < numCh; ++ch)
                    buffer.setSample (ch, s, buffer.getSample (ch, s) * gain);
        }

        publish();
    }

private:
    /** Recomputes the envelope's per-sample steps after a time changes. */
    void updateSteps() noexcept
    {
        attackStep   = (float) (1000.0 / (attackMs  * sr));
        releaseStep  = (float) (1000.0 / (releaseMs * sr));
        holdSamples  = (long long) std::llround (holdMs   * 0.001 * sr);
        pulseSamples = juce::jmax (1LL, (long long) std::llround (attackMs * 0.001 * sr));
    }

    /** At the start of a block: follow the host's position while it plays. */
    void startBlockClock() noexcept
    {
        if (hostPlaying)
        {
            // A transport that has just started on a division's line fires
            // that division's pulse rather than skipping it. (A host that
            // rounds its position a hair either side of a line can fire a
            // second pulse a sample or two after the first; it merges into
            // the duck already under way.)
            if (! wasPlaying)
                lastSlot = slotOf (hostPpq) - (isOnLine (hostPpq) ? 1 : 0);
            beat = hostPpq;
        }
        wasPlaying = hostPlaying;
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

    void advanceBeat (double beatsPerSample) noexcept
    {
        if (const long long slot = slotOf (beat); slot != lastSlot)
        {
            if (lastSlot != std::numeric_limits<long long>::min())
                pulseLeft = pulseSamples;
            lastSlot = slot;
        }
        beat += beatsPerSample;
    }

    void advanceEnvelope() noexcept
    {
        bool held = manual;
        if (source == Source::Key)
            held = held || keyOpen;
        else
            held = held || pulseLeft > 0;

        if (pulseLeft > 0)
            --pulseLeft;

        if (held)
            holdLeft = holdSamples;
        else if (holdLeft > 0)
        {
            --holdLeft;
            held = true;   // still holding, after the trigger has gone
        }

        if (held)
            duck = juce::jmin (1.0f, duck + attackStep);
        else
            duck = juce::jmax (0.0f, duck - releaseStep);

        // Depth glides to a new setting rather than stepping the gain.
        depthNow += juce::jlimit (-depthStep, depthStep, depthDb - depthNow);
    }

    /** The gain for the envelope as it is now. The exp() is paid only when
        the envelope or the depth has moved, so a steady duck costs nothing. */
    float currentGain() noexcept
    {
        if (duck <= 0.0f)
            return 1.0f;

        if (! juce::exactlyEqual (duck, cachedDuck) || ! juce::exactlyEqual (depthNow, cachedDepth))
        {
            cachedDuck  = duck;
            cachedDepth = depthNow;
            cachedGain  = std::exp (-duck * depthNow * kDbToNeper);
        }
        return cachedGain;
    }

    long long slotOf (double quarters) const noexcept
    {
        return (long long) std::floor (quarters / rateQuarters);
    }

    bool isOnLine (double quarters) const noexcept
    {
        const double into = quarters - (double) slotOf (quarters) * rateQuarters;
        return into * 60.0 * sr / tempo < 1.0;   // less than a sample past it
    }

    void publish() noexcept
    {
        duckPublished.store (duck, std::memory_order_relaxed);
        gainPublished.store (-duck * depthNow, std::memory_order_relaxed);
        keyPublished.store (keyDbNow, std::memory_order_relaxed);
        inputPublished.store (inputDbNow, std::memory_order_relaxed);
        keyOpenPublished.store (keyOpen, std::memory_order_relaxed);
        const double into = beat / rateQuarters - std::floor (beat / rateQuarters);
        pulsePublished.store ((float) into, std::memory_order_relaxed);
    }

    static constexpr int    kMaxKeyChannels    = 8;        // the most sidechain channels read
    static constexpr double kDetectorReleaseMs = 30.0;     // how fast the key's level falls once it stops
    static constexpr float  kHysteresisDb      = 3.0f;     // how far under the threshold the key must fall to let go
    static constexpr float  kFloorGain         = 0.001f;   // -60 dBFS: quieter than this is no key at all
    static constexpr float  kMinRampMs         = 0.1f;     // the shortest attack or release
    static constexpr double kDepthSmoothMs     = 50.0;     // a change of Depth glides...
    static constexpr double kDepthSmoothDb     = 60.0;     // ...at this many dB per kDepthSmoothMs
    static constexpr float  kDbToNeper         = 0.1151292546f;   // ln(10) / 20: dB to exp()'s argument

    double sr       = 44100.0;
    int    channels = 2;

    // Settings
    Source source       = Source::Key;
    bool   manual       = false;
    float  thresholdDb  = -30.0f;
    float  depthDb      = 12.0f;
    float  attackMs     = 5.0f;
    float  holdMs       = 50.0f;
    float  releaseMs    = 250.0f;
    double rateQuarters = 1.0;
    double tempo        = 120.0;
    bool   hostPlaying  = false;
    double hostPpq      = 0.0;

    // Derived steps
    float     attackStep    = 0.0f;
    float     releaseStep   = 0.0f;
    float     depthStep     = 0.0f;
    float     detectorDecay = 0.0f;
    long long holdSamples   = 0;
    long long pulseSamples  = 1;

    // State
    float     duck       = 0.0f;
    float     detector   = 0.0f;
    float     keyDbNow   = kFloorDb;
    float     inputDbNow = kFloorDb;
    bool      keyOpen    = false;
    long long holdLeft   = 0;
    long long pulseLeft  = 0;
    float     depthNow   = 12.0f;
    double    beat       = 0.0;
    long long lastSlot   = std::numeric_limits<long long>::min();
    bool      wasPlaying = false;

    // The last gain computed, and what it was computed for.
    float cachedDuck  = 0.0f;
    float cachedDepth = 12.0f;
    float cachedGain  = 1.0f;

    // UI-facing snapshots, published once per block. Atomic so the editor's
    // message-thread timer can read them while the audio thread writes.
    std::atomic<float> duckPublished    { 0.0f };
    std::atomic<float> gainPublished    { 0.0f };
    std::atomic<float> keyPublished     { kFloorDb };
    std::atomic<float> inputPublished   { kFloorDb };
    std::atomic<bool>  keyOpenPublished { false };
    std::atomic<float> pulsePublished   { 0.0f };
};
