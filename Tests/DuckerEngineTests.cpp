/*
    Tests for DuckerEngine, the ducker's DSP.

    Headless and framework-free: a check() that prints pass or FAIL and counts,
    and an int main() that returns non-zero when anything failed, so CTest
    picks it up from the exit code. Only juce_audio_basics is linked.

    The gain is measured by sending a constant 1.0 through the engine: each
    output sample is then exactly the gain applied to it.
*/

#include "DuckerEngine.h"
#include <juce_audio_basics/juce_audio_basics.h>

#include <cmath>
#include <cstdio>
#include <limits>
#include <string>
#include <vector>

namespace
{
int failures = 0;

void check (bool condition, const std::string& what)
{
    std::printf ("  [%s] %s\n", condition ? "pass" : "FAIL", what.c_str());
    if (! condition)
        ++failures;
}

constexpr double sr = 48000.0;

float dbToGain (float db) { return std::pow (10.0f, db / 20.0f); }
float gainToDb (float g)  { return 20.0f * std::log10 (juce::jmax (1.0e-9f, g)); }

bool approx (float a, float b, float tolerance = 1.0e-3f) { return std::abs (a - b) <= tolerance; }

int samples (double ms) { return (int) std::lround (ms * 0.001 * sr); }

/** Runs `n` samples of a constant 1.0 through the engine, keyed by a constant
    `keyLevel` (0 = silent key; negative = no sidechain at all), in blocks of
    `block`. Returns the gain the engine applied to every sample. */
std::vector<float> runGain (DuckerEngine& engine, int n, float keyLevel, int block = 256)
{
    std::vector<float> out;
    out.reserve ((size_t) n);
    juce::AudioBuffer<float> buffer (2, block);
    juce::AudioBuffer<float> key (2, block);

    for (int done = 0; done < n; done += block)
    {
        const int len = juce::jmin (block, n - done);
        buffer.setSize (2, len, false, false, true);
        key.setSize (2, len, false, false, true);
        for (int ch = 0; ch < 2; ++ch)
        {
            juce::FloatVectorOperations::fill (buffer.getWritePointer (ch), 1.0f, len);
            juce::FloatVectorOperations::fill (key.getWritePointer (ch), juce::jmax (0.0f, keyLevel), len);
        }
        engine.process (buffer, keyLevel < 0.0f ? nullptr : &key);
        for (int s = 0; s < len; ++s)
            out.push_back (buffer.getSample (0, s));
    }
    return out;
}

/** The engine at 48 kHz with the plug-in's default settings. */
void setUp (DuckerEngine& engine)
{
    engine.prepare (sr, 2);
    engine.setThreshold (-30.0f);
    engine.setDepth (12.0f);
    engine.setTimes (5.0f, 50.0f, 250.0f);
}

// ---------------------------------------------------------------------------
// 1. At rest the output is the input, sample for sample, with no latency.
// ---------------------------------------------------------------------------
void testUnityPassthrough()
{
    std::printf ("Unity passthrough at rest:\n");
    DuckerEngine engine;
    setUp (engine);

    juce::AudioBuffer<float> buffer (2, 4096);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            buffer.setSample (ch, i, (float) std::sin (0.03 * i + ch) * 0.8f);
    const juce::AudioBuffer<float> dry (buffer);

    juce::AudioBuffer<float> quietKey (2, 4096);
    quietKey.clear();
    engine.process (buffer, &quietKey);

    bool same = true;
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            same = same && juce::exactlyEqual (buffer.getSample (ch, i), dry.getSample (ch, i));
    check (same, "a silent key leaves the output equal to the input, sample for sample");

    // An impulse arrives on the same sample it went in on.
    juce::AudioBuffer<float> impulse (1, 64);
    impulse.clear();
    impulse.setSample (0, 0, 1.0f);
    engine.process (impulse, nullptr);
    check (juce::exactlyEqual (impulse.getSample (0, 0), 1.0f) && impulse.getMagnitude (1, 63) == 0.0f,
           "an impulse comes out on the sample it went in on (zero latency)");
}

// ---------------------------------------------------------------------------
// 2. A key over the threshold ducks the signal by Depth, and no further.
// ---------------------------------------------------------------------------
void testKeyDucksByDepth()
{
    std::printf ("A key over the threshold:\n");
    DuckerEngine engine;
    setUp (engine);
    const auto gain = runGain (engine, samples (200.0), dbToGain (-12.0f));   // key at -12 dBFS
    const float settled = gainToDb (gain.back());
    check (settled < -11.9f && settled > -12.1f, "settles at -12 dB, the Depth (got " + std::to_string (settled) + " dB)");

    float lowest = 1.0f;
    for (float g : gain)
        lowest = juce::jmin (lowest, g);
    check (gainToDb (lowest) > -12.1f, "and never goes past it");
    check (engine.getGainDb() < -11.9f && engine.getGainDb() > -12.1f && engine.getDuck() > 0.999f,
           "the published gain and envelope follow it");
    check (engine.isKeyOpen() && engine.getKeyDb() > -12.5f && engine.getKeyDb() < -11.5f,
           "the key reads open, at its level");
}

// ---------------------------------------------------------------------------
// 3. A key under the threshold, or no sidechain at all, doesn't duck.
// ---------------------------------------------------------------------------
void testQuietKeyDoesNothing()
{
    std::printf ("A key under the threshold:\n");
    DuckerEngine engine;
    setUp (engine);
    auto gain = runGain (engine, samples (300.0), dbToGain (-40.0f));
    bool unity = true;
    for (float g : gain)
        unity = unity && juce::exactlyEqual (g, 1.0f);
    check (unity, "a key at -40 dBFS under a -30 dB threshold changes nothing");
    check (! engine.isKeyOpen() && engine.getDuck() == 0.0f, "and the key reads closed");

    DuckerEngine bare;
    setUp (bare);
    gain = runGain (bare, samples (300.0), -1.0f);
    unity = true;
    for (float g : gain)
        unity = unity && juce::exactlyEqual (g, 1.0f);
    check (unity && bare.getKeyDb() <= DuckerEngine::kFloorDb, "no sidechain is a silent key");
}

// ---------------------------------------------------------------------------
// 4. Attack: the gain goes down in a straight line in dB over the Attack time.
// ---------------------------------------------------------------------------
void testAttackTime()
{
    std::printf ("Attack:\n");
    DuckerEngine engine;
    setUp (engine);
    engine.setTimes (20.0f, 50.0f, 250.0f);
    const auto gain = runGain (engine, samples (40.0), 0.5f);

    const float half = gainToDb (gain[(size_t) samples (10.0)]);
    check (half < -5.5f && half > -6.5f, "half way through a 20 ms attack it is down 6 dB (got " + std::to_string (half) + ")");
    const float full = gainToDb (gain[(size_t) samples (20.5)]);
    check (full < -11.9f && full > -12.1f, "and all 12 dB down once the attack is over");

    bool falling = true;
    for (size_t i = 1; i < gain.size(); ++i)
        falling = falling && gain[i] <= gain[i - 1];
    check (falling, "it only ever goes down while the key holds");
}

// ---------------------------------------------------------------------------
// 5. Hold keeps it down after the key stops; then Release brings it back to
//    exactly unity.
// ---------------------------------------------------------------------------
void testHoldThenRelease()
{
    std::printf ("Hold and release:\n");
    DuckerEngine engine;
    setUp (engine);
    engine.setTimes (1.0f, 100.0f, 200.0f);
    runGain (engine, samples (50.0), 0.5f);                      // fully ducked

    // The key stops. Its detector takes a moment to fall under the threshold
    // (and the hysteresis), then Hold starts.
    const auto gain = runGain (engine, samples (600.0), 0.0f);
    check (gainToDb (gain[(size_t) samples (80.0)]) < -11.9f, "still all the way down 80 ms after the key has gone (Hold 100 ms)");

    // The detector lets go about 90 ms in (a 30 ms decay from -6 dBFS to
    // 3 dB under the threshold); then 100 ms of hold. By 300 ms the 200 ms
    // release is part way.
    const float mid = gainToDb (gain[(size_t) samples (300.0)]);
    check (mid > -11.0f && mid < -1.0f, "part way back up during the release (got " + std::to_string (mid) + " dB)");

    bool rising = true;
    for (size_t i = (size_t) samples (100.0); i < gain.size(); ++i)
        rising = rising && gain[i] >= gain[i - 1];
    check (rising, "it only ever comes back up once released");

    check (juce::exactlyEqual (gain.back(), 1.0f) && engine.getDuck() == 0.0f, "and ends exactly at unity");
}

// ---------------------------------------------------------------------------
// 6. Hysteresis: a key hovering just over and under the threshold doesn't
//    make the gain chatter.
// ---------------------------------------------------------------------------
void testHysteresis()
{
    std::printf ("A key at the threshold:\n");
    DuckerEngine engine;
    setUp (engine);
    engine.setTimes (0.1f, 0.0f, 0.1f);
    runGain (engine, samples (20.0), dbToGain (-29.0f));          // just over: opens
    check (engine.isKeyOpen(), "opens just over the threshold");
    runGain (engine, samples (100.0), dbToGain (-31.0f));         // just under, within the hysteresis
    check (engine.isKeyOpen() && engine.getDuck() > 0.999f, "and stays open 1 dB under it");
    runGain (engine, samples (200.0), dbToGain (-36.0f));         // well under
    check (! engine.isKeyOpen() && engine.getDuck() == 0.0f, "but lets go 6 dB under it");
}

// ---------------------------------------------------------------------------
// 7. Sync: one duck on every division of the host's beat, falling on the
//    beat and back up before the next.
// ---------------------------------------------------------------------------
void testSyncPulses()
{
    std::printf ("Sync to the host's beat:\n");
    DuckerEngine engine;
    setUp (engine);
    engine.setSource (DuckerEngine::Source::Sync);
    engine.setTimes (1.0f, 0.0f, 100.0f);
    engine.setRate (1.0);                                         // quarter notes

    // 120 BPM: a quarter note is 24000 samples at 48 kHz. Play 2 s from bar 1,
    // telling the engine the transport's position at each block as a host does.
    const int block = 512;
    const int total = 96000;
    std::vector<float> gain;
    double ppq = 0.0;
    juce::AudioBuffer<float> buffer (2, block);
    for (int done = 0; done < total; done += block)
    {
        engine.setTransport (120.0, true, ppq);
        for (int ch = 0; ch < 2; ++ch)
            juce::FloatVectorOperations::fill (buffer.getWritePointer (ch), 1.0f, block);
        engine.process (buffer, nullptr);
        for (int s = 0; s < block; ++s)
            gain.push_back (buffer.getSample (0, s));
        ppq += block * 120.0 / 60.0 / sr;
    }

    int ducks = 0;
    bool onTheBeat = true;
    bool backUp = true;
    for (int beat = 0; beat < 4; ++beat)
    {
        const int at = beat * 24000;
        // The pulse lasts the 1 ms attack, then the 100 ms release begins.
        const bool down = gainToDb (gain[(size_t) (at + samples (1.0))]) < -11.5f;
        ducks += down ? 1 : 0;
        onTheBeat = onTheBeat && down && (beat == 0 || juce::exactlyEqual (gain[(size_t) (at - 2)], 1.0f));
        backUp = backUp && juce::exactlyEqual (gain[(size_t) (at + 23000)], 1.0f);
    }
    check (ducks == 4, "four ducks in four beats, the first on the transport's start (" + std::to_string (ducks) + ")");
    check (onTheBeat, "each one falls on its beat, not before");
    check (backUp, "and is back at unity before the next");

    // Only one duck per beat: count the falls from unity.
    int falls = 0;
    for (size_t i = 1; i < gain.size(); ++i)
        falls += (juce::exactlyEqual (gain[i - 1], 1.0f) && gain[i] < 1.0f) ? 1 : 0;
    check (falls == 4, "exactly one per beat (" + std::to_string (falls) + ")");
}

// ---------------------------------------------------------------------------
// 8. Sync with the transport stopped keeps time on its own at the host's tempo.
// ---------------------------------------------------------------------------
void testSyncFreeRuns()
{
    std::printf ("Sync with the transport stopped:\n");
    DuckerEngine engine;
    setUp (engine);
    engine.setSource (DuckerEngine::Source::Sync);
    engine.setTimes (1.0f, 0.0f, 50.0f);
    engine.setRate (0.5);                                         // eighths
    engine.setTransport (150.0, false, 0.0);                      // an eighth at 150 BPM = 9600 samples

    const auto gain = runGain (engine, 48000, 0.0f);
    int falls = 0;
    for (size_t i = 1; i < gain.size(); ++i)
        falls += (juce::exactlyEqual (gain[i - 1], 1.0f) && gain[i] < 1.0f) ? 1 : 0;
    check (falls >= 4 && falls <= 5, "about five eighths in a second at 150 BPM (" + std::to_string (falls) + ")");
}

// ---------------------------------------------------------------------------
// 9. The DUCK key ducks by hand in either mode, and lets go.
// ---------------------------------------------------------------------------
void testManualDuck()
{
    std::printf ("The DUCK key:\n");
    DuckerEngine engine;
    setUp (engine);
    engine.setTimes (1.0f, 0.0f, 20.0f);
    engine.setManualDuck (true);
    runGain (engine, samples (20.0), 0.0f);
    check (engine.getGainDb() < -11.9f, "held, it ducks with no key at all");
    engine.setManualDuck (false);
    const auto gain = runGain (engine, samples (40.0), 0.0f);
    check (juce::exactlyEqual (gain.back(), 1.0f), "released, it comes back to unity");

    engine.setSource (DuckerEngine::Source::Sync);
    engine.setManualDuck (true);
    runGain (engine, samples (20.0), 0.0f);
    check (engine.getGainDb() < -11.9f, "and it works in Sync too");
}

// ---------------------------------------------------------------------------
// 10. Turning Depth while ducked glides; it doesn't step.
// ---------------------------------------------------------------------------
void testDepthGlides()
{
    std::printf ("Depth turned while ducked:\n");
    DuckerEngine engine;
    setUp (engine);
    engine.setTimes (1.0f, 0.0f, 250.0f);
    runGain (engine, samples (20.0), 0.5f);
    engine.setDepth (48.0f);
    const auto gain = runGain (engine, samples (100.0), 0.5f);

    float biggestStepDb = 0.0f;
    for (size_t i = 1; i < gain.size(); ++i)
        biggestStepDb = juce::jmax (biggestStepDb, std::abs (gainToDb (gain[i]) - gainToDb (gain[i - 1])));
    check (biggestStepDb < 0.05f, "no sample-to-sample step bigger than 0.05 dB (got " + std::to_string (biggestStepDb) + ")");
    const float settled = gainToDb (gain.back());
    check (settled < -47.9f && settled > -48.1f, "and it gets to the new depth");
}

// ---------------------------------------------------------------------------
// 11. Through a whole cycle with extreme settings the output stays finite and
//     bounded, and repeated ducks don't build anything up.
// ---------------------------------------------------------------------------
void testBoundedAndRepeatable()
{
    std::printf ("Bounded and repeatable:\n");
    DuckerEngine engine;
    setUp (engine);
    engine.setDepth (60.0f);
    engine.setTimes (0.1f, 0.0f, 5.0f);

    bool finite = true;
    bool bounded = true;
    std::vector<float> first;
    for (int cycle = 0; cycle < 20; ++cycle)
    {
        auto on  = runGain (engine, samples (10.0), 1.0f, 33);
        auto off = runGain (engine, samples (300.0), 0.0f, 33);
        on.insert (on.end(), off.begin(), off.end());
        for (float g : on)
        {
            finite = finite && std::isfinite (g);
            bounded = bounded && g >= 0.0f && g <= 1.0f;
        }
        if (cycle == 1)              // the first cycle still has Depth gliding from 12 dB to 60
            first = on;
        else if (cycle == 19)
        {
            bool same = first.size() == on.size();
            for (size_t i = 0; same && i < on.size(); ++i)
                same = std::abs (first[i] - on[i]) < 1.0e-6f;
            check (same, "the twentieth duck is the same as the second");
        }
    }
    check (finite && bounded, "every gain is finite and between 0 and 1");
    check (juce::exactlyEqual (runGain (engine, 64, 0.0f).back(), 1.0f), "and it ends back at unity");
}

// ---------------------------------------------------------------------------
// 12. A setting that isn't a number is ignored.
// ---------------------------------------------------------------------------
void testNonFiniteSettingsIgnored()
{
    std::printf ("Settings that aren't numbers:\n");
    DuckerEngine engine;
    setUp (engine);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    engine.setThreshold (nan);
    engine.setDepth (inf);
    engine.setTimes (nan, inf, nan);
    engine.setRate (std::numeric_limits<double>::quiet_NaN());
    engine.setTransport (nan, true, std::numeric_limits<double>::quiet_NaN());

    const auto gain = runGain (engine, samples (200.0), 0.5f);
    bool finite = true;
    for (float g : gain)
        finite = finite && std::isfinite (g);
    const float settled = gainToDb (gain.back());
    check (finite && settled < -11.9f && settled > -12.1f, "the engine keeps its last good settings and works as before");
}

// ---------------------------------------------------------------------------
// 13. reset() goes back to rest.
// ---------------------------------------------------------------------------
void testReset()
{
    std::printf ("Reset:\n");
    DuckerEngine engine;
    setUp (engine);
    runGain (engine, samples (50.0), 0.5f);
    engine.reset();
    check (engine.getDuck() == 0.0f && engine.getGainDb() == 0.0f && ! engine.isKeyOpen(), "the published state is back at rest");
    const auto gain = runGain (engine, 256, 0.0f);
    check (juce::exactlyEqual (gain.front(), 1.0f) && juce::exactlyEqual (gain.back(), 1.0f), "and so is the sound");
}
}

/** The face's reading of the input: its peak over the block, before the duck. */
static void testInputLevel()
{
    std::printf ("Input level for the face:\n");
    DuckerEngine engine;
    setUp (engine);
    check (approx (engine.getInputDb(), DuckerEngine::kFloorDb), "silent before anything has played");

    juce::AudioBuffer<float> buffer (2, 256);
    buffer.clear();
    buffer.setSample (1, 100, -0.5f);   // one sample, on the right, at -6 dBFS
    engine.process (buffer, nullptr);
    check (approx (engine.getInputDb(), -6.02f, 0.05f), "a block's peak on either channel, in dBFS");

    engine.setManualDuck (true);
    juce::AudioBuffer<float> loud (2, 256);
    for (int i = 0; i < 40; ++i)
    {
        for (int ch = 0; ch < 2; ++ch)
            juce::FloatVectorOperations::fill (loud.getWritePointer (ch), 1.0f, 256);
        engine.process (loud, nullptr);   // ducks it in place
    }
    check (engine.getGainDb() < -11.0f && approx (engine.getInputDb(), 0.0f, 0.01f), "read before the duck, not after");

    buffer.clear();
    engine.process (buffer, nullptr);
    check (approx (engine.getInputDb(), DuckerEngine::kFloorDb), "and back to the floor in silence");
}

int main()
{
    testUnityPassthrough();
    testKeyDucksByDepth();
    testQuietKeyDoesNothing();
    testAttackTime();
    testHoldThenRelease();
    testHysteresis();
    testSyncPulses();
    testSyncFreeRuns();
    testManualDuck();
    testDepthGlides();
    testBoundedAndRepeatable();
    testNonFiniteSettingsIgnored();
    testReset();
    testInputLevel();

    std::printf ("\n%s (%d failure%s)\n",
                 failures == 0 ? "ALL PASSED" : "FAILED",
                 failures, failures == 1 ? "" : "s");
    return failures == 0 ? 0 : 1;
}
