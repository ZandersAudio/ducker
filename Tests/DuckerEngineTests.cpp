/*
    Tests for DuckerEngine, the ducker's DSP, and DuckCurve, the shape it plays.

    Headless and framework-free: a check() that prints pass or FAIL and counts,
    and an int main() that returns non-zero when anything failed, so CTest
    picks it up from the exit code. Only juce_audio_basics and
    juce_data_structures (for the curve's tree) are linked.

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
constexpr int quarterAt120 = 24000;   // samples in a quarter note at 120 BPM

float dbToGain (float db) { return std::pow (10.0f, db / 20.0f); }
float gainToDb (float g)  { return 20.0f * std::log10 (juce::jmax (1.0e-9f, g)); }

bool approx (float a, float b, float tolerance = 1.0e-3f) { return std::abs (a - b) <= tolerance; }

int samples (double ms) { return (int) std::lround (ms * 0.001 * sr); }

/** What the gain should be, in dB, where the curve is at `g` with `depth` dB of Depth. */
float expectedDb (float g, float depth = 12.0f) { return -(1.0f - g) * depth; }

/** Runs `n` samples of a constant 1.0 through the engine, keyed by a constant
    `keyLevel` (0 = silent key; negative = no sidechain at all), in blocks of
    `block`. With `ppq` set, the host is playing and the block starts there,
    at 120 BPM. Returns the gain the engine applied to every sample. */
std::vector<float> runGain (DuckerEngine& engine, int n, float keyLevel, int block = 256, double* ppq = nullptr)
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
        if (ppq != nullptr)
        {
            engine.setTransport (120.0, true, *ppq);
            *ppq += (double) len / (double) quarterAt120;
        }
        engine.process (buffer, keyLevel < 0.0f ? nullptr : &key);
        for (int s = 0; s < len; ++s)
            out.push_back (buffer.getSample (0, s));
    }
    return out;
}

/** The engine at 48 kHz with the plug-in's default settings, in Key mode,
    without Smooth so the gain is the curve's to the sample. */
void setUp (DuckerEngine& engine, DuckerEngine::Source source = DuckerEngine::Source::Key)
{
    engine.prepare (sr, 2);
    engine.setSource (source);
    engine.setThreshold (-30.0f);
    engine.setDepth (12.0f);
    engine.setSmooth (0.0f);
    engine.setShift (0.0f);
    engine.setRate (1.0);
    engine.setCurve (DuckCurve::defaultPoints());
}

// ---------------------------------------------------------------------------
// The curve: through its points, never past them, and kept legal.
// ---------------------------------------------------------------------------
void testCurveShape()
{
    std::printf ("The curve:\n");
    bool throughPoints = true;
    bool noOvershoot   = true;
    for (const auto& shape : DuckCurve::shapes())
    {
        const auto& p = shape.points;
        for (const auto& q : p)
            throughPoints = throughPoints && approx (DuckCurve::valueAt (p, q.x), q.y, 1.0e-4f);

        for (size_t k = 0; k + 1 < p.size(); ++k)
            for (int i = 0; i <= 50; ++i)
            {
                const float x = p[k].x + (p[k + 1].x - p[k].x) * (float) i / 50.0f;
                const float y = DuckCurve::valueAt (p, x);
                noOvershoot = noOvershoot && y >= juce::jmin (p[k].y, p[k + 1].y) - 1.0e-4f
                                          && y <= juce::jmax (p[k].y, p[k + 1].y) + 1.0e-4f;
            }
    }
    check (throughPoints, "every shape passes through each of its points");
    check (noOvershoot, "and never goes past them between (a monotone cubic)");

    const auto messy = DuckCurve::sanitised ({ { 0.7f, 0.2f }, { 0.1f, 1.4f }, { std::numeric_limits<float>::quiet_NaN(), 0.5f },
                                               { 0.5f, 0.3f }, { 0.505f, 0.6f }, { 0.9f, -1.0f } });
    check (messy.size() == 4 && approx (messy.front().x, 0.0f) && approx (messy.front().y, 1.0f)
             && approx (messy[1].x, 0.5f) && approx (messy[2].x, 0.7f) && approx (messy.back().x, 1.0f) && approx (messy.back().y, 0.0f),
           "made legal: in order, clamped, the ends at 0 and 1, crowded and broken points dropped");

    DuckCurve::Points many;
    for (int i = 0; i < 40; ++i)
        many.push_back ({ (float) i / 39.0f, 0.5f });
    check (DuckCurve::sanitised (many).size() == DuckCurve::kMaxPoints, "no more than 16 points");
    check (DuckCurve::sanitised ({ { 0.5f, 0.5f } }) == DuckCurve::defaultPoints(), "fewer than two is the default curve");

    const auto pump = DuckCurve::shapes()[0].points;
    check (DuckCurve::fromTree (DuckCurve::toTree (pump)) == pump && DuckCurve::matchingShape (pump) == 0,
           "a curve comes back from its tree as it went in, and is known as its shape");
    check (DuckCurve::fromTree (juce::ValueTree ("SOMETHING")) == DuckCurve::defaultPoints()
             && DuckCurve::matchingShape ({ { 0.0f, 0.3f }, { 1.0f, 0.3f } }) == -1,
           "anything else is the default; a curve of the user's own is no shape");
    check (approx (DuckCurve::lowestX (DuckCurve::shapes()[5].points), 0.38f), "OFFBEAT is lowest at its first dip");
}

// ---------------------------------------------------------------------------
// At rest the output is the input, sample for sample, with no latency.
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
    check (same, "with no key, KEY leaves the output equal to the input, sample for sample");

    juce::AudioBuffer<float> impulse (1, 64);
    impulse.clear();
    impulse.setSample (0, 0, 1.0f);
    engine.process (impulse, nullptr);
    check (juce::exactlyEqual (impulse.getSample (0, 0), 1.0f) && impulse.getMagnitude (1, 63) == 0.0f,
           "an impulse comes out on the sample it went in on (zero latency)");
    check (engine.getDuck() == 0.0f && engine.getGainDb() == 0.0f && approx (engine.getPhase(), 1.0f),
           "and the face reads at rest, the playhead parked at the curve's end");
}

// ---------------------------------------------------------------------------
// Sync: the gain follows the curve through each division of the host's beat.
// ---------------------------------------------------------------------------
void testSyncFollowsCurve()
{
    std::printf ("Sync, following the host:\n");
    DuckerEngine engine;
    setUp (engine, DuckerEngine::Source::Sync);
    double ppq = 0.0;
    const auto gain = runGain (engine, 2 * quarterAt120, 0.0f, 256, &ppq);

    const auto& pump = DuckCurve::defaultPoints();
    float worst = 0.0f;
    for (int n = 0; n < 2 * quarterAt120; n += 997)
    {
        const float x = (float) (n % quarterAt120) / (float) quarterAt120;
        worst = juce::jmax (worst, std::abs (gainToDb (gain[(size_t) n]) - expectedDb (DuckCurve::valueAt (pump, x))));
    }
    check (worst < 0.15f, "every sample is the curve's gain at that point in the quarter note (worst "
                              + std::to_string (worst) + " dB off)");
    check (approx (gainToDb (gain[0]), -12.0f, 0.01f) && approx (gainToDb (gain[(size_t) quarterAt120]), -12.0f, 0.01f),
           "all of Depth on each beat, where PUMP starts");
    check (gainToDb (gain[(size_t) quarterAt120 - 1]) > -0.05f, "and back to unity at the end of each");

    // A transport that jumps is followed: the block starts where the host says.
    ppq = 0.5;
    const auto jumped = runGain (engine, 1, 0.0f, 256, &ppq);
    check (approx (gainToDb (jumped[0]), expectedDb (DuckCurve::valueAt (pump, 0.5f)), 0.15f), "a jump in the host's position is followed");
}

void testSyncFreeRuns()
{
    std::printf ("Sync with the transport stopped:\n");
    DuckerEngine engine;
    setUp (engine, DuckerEngine::Source::Sync);
    engine.setRate (0.5);                                         // eighths
    engine.setTransport (150.0, false, 0.0);                      // an eighth at 150 BPM = 9600 samples
    const auto gain = runGain (engine, 3 * 9600, 0.0f);
    check (approx (gainToDb (gain[0]), -12.0f, 0.01f) && approx (gainToDb (gain[9600]), -12.0f, 0.01f)
             && approx (gainToDb (gain[19200]), -12.0f, 0.01f),
           "keeps time on its own at the host's tempo: a duck every 9600 samples");
    check (gainToDb (gain[9599]) > -0.05f, "and up again before each");
}

void testShift()
{
    std::printf ("Shift:\n");
    DuckerEngine engine;
    setUp (engine, DuckerEngine::Source::Sync);
    engine.setShift (0.25f);
    double ppq = 0.0;
    const auto gain = runGain (engine, quarterAt120, 0.0f, 256, &ppq);
    check (approx (gainToDb (gain[(size_t) quarterAt120 / 4]), -12.0f, 0.01f), "+25 % puts the bottom of the curve a sixteenth late");
    check (approx (gainToDb (gain[0]), expectedDb (DuckCurve::valueAt (DuckCurve::defaultPoints(), 0.75f)), 0.15f),
           "and the beat itself hears the curve's last quarter");
}

// ---------------------------------------------------------------------------
// Key: each hit starts the curve, which waits at its lowest point while the
// key stays loud, then plays out and rests at its end.
// ---------------------------------------------------------------------------
void testKeyStartsCurve()
{
    std::printf ("A hit on the key:\n");
    DuckerEngine engine;
    setUp (engine);
    engine.setRate (0.25);                                        // a sixteenth at 120 BPM: 6000 samples

    const auto hit = runGain (engine, samples (1.0), 0.5f);       // 1 ms at -6 dBFS
    check (approx (gainToDb (hit.front()), -12.0f, 0.01f), "the curve starts on the sample the key goes over the threshold");
    check (engine.isKeyOpen() && engine.getKeyDb() > -6.5f && engine.getKeyDb() < -5.5f, "the key reads open, at its level");

    const auto after = runGain (engine, samples (400.0), 0.0f);
    bool rising = true;
    for (size_t i = 1; i < after.size(); ++i)
        rising = rising && after[i] >= after[i - 1] - 1.0e-6f;
    check (rising, "then PUMP plays out, the gain only coming up");
    check (juce::exactlyEqual (after.back(), 1.0f) && engine.getDuck() == 0.0f && approx (engine.getPhase(), 1.0f),
           "and rests at the curve's end, exactly unity");

    const auto again = runGain (engine, samples (1.0), 0.5f);
    check (approx (gainToDb (again.front()), -12.0f, 0.01f), "the next hit starts it again");
}

void testKeyHoldsAtLowest()
{
    std::printf ("A key that stays loud:\n");
    DuckerEngine engine;
    setUp (engine);
    engine.setRate (0.25);                                        // the curve would be over in 125 ms
    const auto held = runGain (engine, samples (400.0), 0.5f);
    check (approx (gainToDb (held.back()), -12.0f, 0.01f), "waits at the bottom of the curve for as long as the key is loud");

    // OFFBEAT is lowest in its middle: a held key waits there, not at the start.
    engine.setCurve (DuckCurve::shapes()[5].points);
    runGain (engine, samples (300.0), 0.0f);
    const auto offbeat = runGain (engine, samples (400.0), 0.5f);
    check (approx (gainToDb (offbeat.front()), 0.0f, 0.01f) && approx (gainToDb (offbeat.back()), expectedDb (0.04f), 0.05f),
           "OFFBEAT starts at unity and waits at its dip");
}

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

void testHysteresis()
{
    std::printf ("A key at the threshold:\n");
    DuckerEngine engine;
    setUp (engine);
    engine.setRate (0.25);
    runGain (engine, samples (20.0), dbToGain (-29.0f));          // just over: opens
    check (engine.isKeyOpen(), "opens just over the threshold");
    runGain (engine, samples (100.0), dbToGain (-31.0f));         // just under, within the hysteresis
    check (engine.isKeyOpen() && engine.getDuck() > 0.999f, "and stays open, the curve held down, 1 dB under it");
    runGain (engine, samples (400.0), dbToGain (-36.0f));         // well under
    check (! engine.isKeyOpen() && engine.getDuck() == 0.0f, "but lets go 6 dB under it, and the curve plays out");
}

// ---------------------------------------------------------------------------
// Smooth rounds off a step; with none, the step is taken in one sample.
// ---------------------------------------------------------------------------
void testSmooth()
{
    std::printf ("Smooth:\n");
    auto biggestStep = [] (float smoothMs)
    {
        DuckerEngine engine;
        setUp (engine, DuckerEngine::Source::Sync);
        engine.setSmooth (smoothMs);
        double ppq = 0.0;
        const auto gain = runGain (engine, quarterAt120 + samples (40.0), 0.0f, 256, &ppq);   // over the next beat's drop
        float biggest = 0.0f;
        for (size_t i = (size_t) quarterAt120 - 10; i < gain.size(); ++i)
            biggest = juce::jmax (biggest, std::abs (gainToDb (gain[i]) - gainToDb (gain[i - 1])));
        return std::make_pair (biggest, gainToDb (gain.back()));
    };
    const auto [hard, hardEnd] = biggestStep (0.0f);
    const auto [soft, softEnd] = biggestStep (5.0f);
    check (hard > 11.0f, "with none, the drop on the beat is one step (" + std::to_string (hard) + " dB)");
    check (soft < 0.3f, "with 5 ms, no sample-to-sample step bigger than 0.3 dB (got " + std::to_string (soft) + ")");
    check (softEnd < hardEnd + 0.6f, "and it still gets down with the curve");
}

void testCurveChange()
{
    std::printf ("A new curve:\n");
    DuckerEngine engine;
    setUp (engine, DuckerEngine::Source::Sync);
    runGain (engine, 1000, 0.0f);
    engine.setCurve ({ { 0.0f, 0.5f }, { 1.0f, 0.5f } });
    const auto gain = runGain (engine, 2000, 0.0f);
    check (approx (gainToDb (gain.front()), -6.0f, 0.01f) && approx (gainToDb (gain.back()), -6.0f, 0.01f),
           "takes over from the next sample: a flat line halfway down is half of Depth");

    const float nan = std::numeric_limits<float>::quiet_NaN();
    engine.setCurve ({ { 0.0f, nan }, { 1.0f, nan } });
    const auto broken = runGain (engine, 256, 0.0f);
    check (juce::exactlyEqual (broken.back(), 1.0f), "a curve that isn't numbers is unity, not silence");
}

// ---------------------------------------------------------------------------
// The DUCK key: all of Depth, in either mode.
// ---------------------------------------------------------------------------
void testManualDuck()
{
    std::printf ("The DUCK key:\n");
    DuckerEngine engine;
    setUp (engine);
    engine.setManualDuck (true);
    runGain (engine, samples (5.0), 0.0f);
    check (approx (engine.getGainDb(), -12.0f, 0.01f), "held, it ducks with no key at all");
    engine.setManualDuck (false);
    const auto gain = runGain (engine, samples (5.0), 0.0f);
    check (juce::exactlyEqual (gain.back(), 1.0f), "let go, it comes straight back");

    engine.setSource (DuckerEngine::Source::Sync);
    engine.setManualDuck (true);
    runGain (engine, samples (300.0), 0.0f);
    check (approx (engine.getGainDb(), -12.0f, 0.01f), "and it holds all of Depth in Sync too");
}

void testDepthGlides()
{
    std::printf ("Depth turned while ducked:\n");
    DuckerEngine engine;
    setUp (engine);
    engine.setManualDuck (true);
    runGain (engine, samples (20.0), 0.0f);
    engine.setDepth (48.0f);
    const auto gain = runGain (engine, samples (100.0), 0.0f);

    float biggestStepDb = 0.0f;
    for (size_t i = 1; i < gain.size(); ++i)
        biggestStepDb = juce::jmax (biggestStepDb, std::abs (gainToDb (gain[i]) - gainToDb (gain[i - 1])));
    check (biggestStepDb < 0.05f, "no sample-to-sample step bigger than 0.05 dB (got " + std::to_string (biggestStepDb) + ")");
    check (approx (gainToDb (gain.back()), -48.0f, 0.1f), "and it gets to the new depth");
}

// ---------------------------------------------------------------------------
// Through many hits with extreme settings the output stays finite and
// bounded, and repeated ducks don't build anything up.
// ---------------------------------------------------------------------------
void testBoundedAndRepeatable()
{
    std::printf ("Bounded and repeatable:\n");
    DuckerEngine engine;
    setUp (engine);
    engine.setDepth (60.0f);
    engine.setRate (0.25);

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

void testNonFiniteSettingsIgnored()
{
    std::printf ("Settings that aren't numbers:\n");
    DuckerEngine engine;
    setUp (engine);
    const float nan = std::numeric_limits<float>::quiet_NaN();
    const float inf = std::numeric_limits<float>::infinity();
    engine.setThreshold (nan);
    engine.setDepth (inf);
    engine.setSmooth (nan);
    engine.setShift (inf);
    engine.setRate (std::numeric_limits<double>::quiet_NaN());
    engine.setTransport (nan, true, std::numeric_limits<double>::quiet_NaN());

    const auto gain = runGain (engine, samples (200.0), 0.5f);
    bool finite = true;
    for (float g : gain)
        finite = finite && std::isfinite (g);
    check (finite && approx (gainToDb (gain.back()), -12.0f, 0.01f), "the engine keeps its last good settings and works as before");
}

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

/** The face's reading of the input: its peak over the block, before the duck. */
void testInputLevel()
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
}

int main()
{
    testCurveShape();
    testUnityPassthrough();
    testSyncFollowsCurve();
    testSyncFreeRuns();
    testShift();
    testKeyStartsCurve();
    testKeyHoldsAtLowest();
    testQuietKeyDoesNothing();
    testHysteresis();
    testSmooth();
    testCurveChange();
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
