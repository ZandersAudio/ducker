// nanobench micro-benchmark of the real audio callback.
//
// Times processBlock at 48k/512 and emits a github-action-benchmark
// "customSmallerIsBetter" JSON consumed by .github/workflows/perf.yml, which
// tracks the trend and comments on regressions. Built only when
// DUCKER_BUILD_BENCH=ON.
//
// Measured in three tiers so the dashboard can attribute a change to the state
// it affects:
//   processBlock            - keyed and held down: every sample scaled.
//   processBlock (running)  - a silent key: at rest, the samples left alone.
//   processBlock (sync)     - sixteenths at 120 BPM with short ramps, so the
//                             envelope is moving (and exp() paid) much of the time.
#define ANKERL_NANOBENCH_IMPLEMENT
#include <nanobench.h>
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include <cmath>
#include <cstdio>

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI init;
    const double sr = 48000.0;
    const int    bs = 512;

    DuckerAudioProcessor proc;
    proc.prepareToPlay (sr, bs);
    // Main in/out (2) and the sidechain key (2).
    juce::AudioBuffer<float> buffer (proc.getTotalNumInputChannels(), bs);

    const double inc = 2.0 * juce::MathConstants<double>::pi * 220.0 / sr;
    auto fill = [&] (float keyLevel)
    {
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        {
            auto* d = buffer.getWritePointer (ch);
            const float level = ch >= 2 ? keyLevel : 0.5f;
            double p = 0.0;
            for (int s = 0; s < bs; ++s) { d[s] = level * (float) std::sin (p); p += inc; }
        }
    };

    auto& apvts = proc.getApvts();
    auto set = [&apvts] (const char* id, float value)
    {
        if (auto* prm = apvts.getParameter (id))
            prm->setValueNotifyingHost (prm->convertTo0to1 (value));
    };

    // Drive `blocks` blocks of audio to settle the engine into a target state.
    auto pump = [&] (int blocks, float keyLevel)
    {
        for (int i = 0; i < blocks; ++i)
        {
            fill (keyLevel);
            juce::MidiBuffer m;
            proc.processBlock (buffer, m);
        }
    };
    // The timed region is ONLY processBlock: the input is filled once before
    // each run (below), not inside the loop, so we measure the DSP and not sine
    // generation. The in-place buffer is kept live via doNotOptimizeAway so the
    // call isn't elided.
    juce::MidiBuffer emptyMidi;
    auto timedBlock = [&]
    {
        proc.processBlock (buffer, emptyMidi);
        ankerl::nanobench::doNotOptimizeAway (buffer.getReadPointer (0)[0]);
    };

    ankerl::nanobench::Bench bench;
    bench.title ("DSP @48k/512").unit ("block").warmup (100).minEpochIterations (2000);

    // --- Tier 1: keyed and held down (the key never leaves the buffer) ------
    set ("source", 0.0f);                       // KEY (a fresh Ducker starts on SYNC)
    pump (8, 0.8f);
    fill (0.8f);
    bench.run ("processBlock", timedBlock);

    // --- Tier 2: at rest, a silent key ---------------------------------------
    pump (64, 0.0f);                            // let the key go and the curve play out
    fill (0.0f);
    bench.run ("processBlock (running)", timedBlock);

    // --- Tier 3: synced sixteenths, the curve moving every sample -----------
    set ("source", 1.0f);
    set ("rate", 4.0f);                         // 1/16
    set ("smooth", 2.0f);
    proc.setCurve (DuckCurve::shapes()[0].points);   // PUMP
    pump (8, 0.0f);
    fill (0.0f);
    bench.run ("processBlock (sync)", timedBlock);

    // GOTCHA: the Measure enum is nested in Result, not the namespace.
    using ankerl::nanobench::Result;
    const auto& results   = bench.results();
    const double ns       = results[0].median (Result::Measure::elapsed) * 1.0e9;   // keyed (headline)
    const double nsRun    = results[1].median (Result::Measure::elapsed) * 1.0e9;
    const double nsSync   = results[2].median (Result::Measure::elapsed) * 1.0e9;
    const double budgetNs = (double) bs / sr * 1.0e9;     // 10.67 ms @48k/512
    const double loadPct  = ns / budgetNs * 100.0;

    // github-action-benchmark "customSmallerIsBetter" schema. The first three
    // names are what the comparison script and the trend graph read.
    juce::String json;
    json << "[\n"
         << "  { \"name\": \"processBlock\",           \"unit\": \"ns/block\", \"value\": " << juce::String (ns, 3)      << " },\n"
         << "  { \"name\": \"DSP load @48k/512\",      \"unit\": \"%\",        \"value\": " << juce::String (loadPct, 3) << " },\n"
         << "  { \"name\": \"processBlock (running)\", \"unit\": \"ns/block\", \"value\": " << juce::String (nsRun, 3)   << " },\n"
         << "  { \"name\": \"processBlock (sync)\",    \"unit\": \"ns/block\", \"value\": " << juce::String (nsSync, 3)  << " }\n"
         << "]\n";
    const juce::String out = (argc > 1) ? juce::String (argv[1]) : juce::String ("bench_result.json");
    juce::File::getCurrentWorkingDirectory().getChildFile (out).replaceWithText (json);

    std::printf ("processBlock: keyed=%.0f ns (%.2f%% RT load) | at rest=%.0f ns | sync=%.0f ns\n",
                 ns, loadPct, nsRun, nsSync);
    return 0;
}
