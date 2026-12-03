// RealtimeSanitizer driver for the audio-thread DSP.
//
// Runs ~4 s of processBlock callbacks through DuckerEngine::process (marked
// [[clang::nonblocking]] via DUCKER_RT_NONBLOCKING). Under clang's
// -fsanitize=realtime, any malloc / lock / syscall reached from that annotated
// path aborts with a diagnostic and fails the build. Built only when
// DUCKER_RT_SANITIZE=ON (needs clang >= 20); see .github/workflows/quality.yml.
#include <juce_audio_utils/juce_audio_utils.h>
#include "PluginProcessor.h"
#include <cmath>
#include <cstdio>

int main()
{
    juce::ScopedJuceInitialiser_GUI init;

    DuckerAudioProcessor proc;
    const double sr = 48000.0;
    const int    bs = 512;
    proc.prepareToPlay (sr, bs);

    // Main in/out (2) and the sidechain key (2), as the host hands them over.
    juce::AudioBuffer<float> buffer (proc.getTotalNumInputChannels(), bs);
    juce::MidiBuffer midi;                       // unused by this FX; processBlock takes one
    auto& apvts = proc.getApvts();
    auto* duck   = apvts.getParameter ("duck");
    auto* source = apvts.getParameter ("source");

    const int    blocks = (int) (sr / bs) * 4;   // ~4 s of callbacks
    const double inc    = 2.0 * juce::MathConstants<double>::pi * 220.0 / sr;
    double phase = 0.0;

    for (int b = 0; b < blocks; ++b)
    {
        // A sine on the main bus, and on the key a burst every eighth block,
        // so the envelope attacks, holds and releases over and over.
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
        {
            auto* d = buffer.getWritePointer (ch);
            const bool keyChannel = ch >= 2;
            const float level = keyChannel ? (b % 8 == 0 ? 0.8f : 0.0f) : 0.5f;
            double p = phase;
            for (int s = 0; s < bs; ++s) { d[s] = level * (float) std::sin (p); p += inc; }
        }
        phase += inc * bs;

        // The first half keyed by the sidechain, the second synced to the beat
        // (free-running, as there is no host), with the DUCK key pressed in
        // each quarter's last stretch. (These setters are off the annotated
        // path, so they aren't part of the gate.)
        const int quarter = blocks / 4;
        if (source != nullptr)
            source->setValueNotifyingHost (b < blocks / 2 ? 0.0f : 1.0f);
        if (duck != nullptr)
            duck->setValueNotifyingHost (b % quarter > quarter * 3 / 4 ? 1.0f : 0.0f);

        proc.processBlock (buffer, midi);        // -> engine.process(), the annotated DSP
    }

    std::printf ("PASS: %d processBlock calls, no RT-safety violations\n", blocks);
    return 0;
}
