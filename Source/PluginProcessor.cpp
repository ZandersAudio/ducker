#include "PluginProcessor.h"
#include "PluginEditor.h"

namespace ParamID
{
    static constexpr const char* duck      = "duck";
    static constexpr const char* source    = "source";
    static constexpr const char* threshold = "threshold";
    static constexpr const char* depth     = "depth";
    static constexpr const char* smooth    = "smooth";
    static constexpr const char* shift     = "shift";
    static constexpr const char* rate      = "rate";
}

DuckerAudioProcessor::DuckerAudioProcessor()
    : juce::AudioProcessor (BusesProperties()
          .withInput  ("Input",     juce::AudioChannelSet::stereo(), true)
          .withOutput ("Output",    juce::AudioChannelSet::stereo(), true)
          .withInput  ("Sidechain", juce::AudioChannelSet::stereo(), true)),
      apvts (*this, nullptr, "PARAMETERS", createParameterLayout())
{
    duckParam      = apvts.getRawParameterValue (ParamID::duck);
    sourceParam    = apvts.getRawParameterValue (ParamID::source);
    thresholdParam = apvts.getRawParameterValue (ParamID::threshold);
    depthParam     = apvts.getRawParameterValue (ParamID::depth);
    smoothParam    = apvts.getRawParameterValue (ParamID::smooth);
    shiftParam     = apvts.getRawParameterValue (ParamID::shift);
    rateParam      = apvts.getRawParameterValue (ParamID::rate);
}

juce::AudioProcessorValueTreeState::ParameterLayout
DuckerAudioProcessor::createParameterLayout()
{
    using namespace juce;
    AudioProcessorValueTreeState::ParameterLayout layout;

    // The manual DUCK key: ducks for as long as it is down, in either mode.
    layout.add (std::make_unique<AudioParameterBool> (
        ParameterID { ParamID::duck, 1 }, "Duck", false));

    // What starts the curve. Index 0 = Key (the sidechain), 1 = Sync (the host's
    // beat). Sync is the default, so a fresh Ducker pumps with no routing at all.
    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { ParamID::source, 1 }, "Source",
        StringArray { "Key", "Sync" }, 1));

    const auto dB = AudioParameterFloatAttributes().withLabel ("dB");
    const auto ms = AudioParameterFloatAttributes().withLabel ("ms");

    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamID::threshold, 1 }, "Threshold",
        NormalisableRange<float> (DuckerEngine::kFloorDb, 0.0f, 0.1f), -30.0f, dB));

    // Depth skewed toward the first 15 dB, where most ducking lives.
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamID::depth, 1 }, "Depth",
        NormalisableRange<float> (0.0f, DuckerEngine::kMaxDepthDb, 0.1f, 0.5f), 12.0f, dB));

    // The curve's length, one division of the beat, in the order of rateQuarters.
    layout.add (std::make_unique<AudioParameterChoice> (
        ParameterID { ParamID::rate, 1 }, "Rate",
        StringArray { "1/1", "1/2", "1/4", "1/8", "1/16" }, 2));

    // Smooth skewed toward the short end, where a step stops clicking.
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamID::smooth, 1 }, "Smooth",
        NormalisableRange<float> (0.0f, DuckerEngine::kMaxSmoothMs, 0.1f, 0.5f), 2.0f, ms));

    // How far the curve moves through the division: later to the right.
    layout.add (std::make_unique<AudioParameterFloat> (
        ParameterID { ParamID::shift, 1 }, "Shift",
        NormalisableRange<float> (-50.0f, 50.0f, 1.0f), 0.0f,
        AudioParameterFloatAttributes().withLabel ("%")));

    return layout;
}

void DuckerAudioProcessor::prepareToPlay (double sampleRate, int /*samplesPerBlock*/)
{
    engine.prepare (sampleRate, getMainBusNumOutputChannels());

    // The gain is applied to the sample it is computed for: no lookahead, so
    // no latency, and at rest the output is the input.
    setLatencySamples (0);
}

bool DuckerAudioProcessor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto& mainOut = layouts.getMainOutputChannelSet();

    if (mainOut != juce::AudioChannelSet::mono()
        && mainOut != juce::AudioChannelSet::stereo())
        return false;

    // Input must match output (in == out for an effect).
    if (layouts.getMainInputChannelSet() != mainOut)
        return false;

    // The key may be mono (Pro Tools' only sidechain), stereo, or not there at all.
    if (layouts.inputBuses.size() > 1)
    {
        const auto& key = layouts.getChannelSet (true, 1);
        return key.isDisabled()
            || key == juce::AudioChannelSet::mono()
            || key == juce::AudioChannelSet::stereo();
    }
    return true;
}

void DuckerAudioProcessor::processBlock (juce::AudioBuffer<float>& buffer,
                                         juce::MidiBuffer&)
{
    juce::ScopedNoDenormals noDenormals;

    auto main = getBusBuffer (buffer, true, 0);

    // Clear any output channels that don't have matching input.
    for (int ch = getMainBusNumInputChannels(); ch < getMainBusNumOutputChannels(); ++ch)
        main.clear (ch, 0, main.getNumSamples());

    // The sidechain, when the host has it switched on.
    juce::AudioBuffer<float> key;
    const juce::AudioBuffer<float>* keyPtr = nullptr;
    if (getBusCount (true) > 1)
        if (auto* bus = getBus (true, 1); bus != nullptr && bus->isEnabled() && bus->getNumberOfChannels() > 0)
        {
            key = getBusBuffer (buffer, true, 1);
            keyPtr = &key;
        }

    // The host's transport, for Sync.
    double bpm = 120.0;
    bool   playing = false;
    double ppq = 0.0;
    if (auto* head = getPlayHead())
        if (const auto pos = head->getPosition())
        {
            if (const auto b = pos->getBpm())
                bpm = *b;
            if (const auto q = pos->getPpqPosition())
            {
                ppq = *q;
                playing = pos->getIsPlaying();
            }
        }
    tempoPublished.store ((float) bpm, std::memory_order_relaxed);

    const auto rateIndex = (size_t) juce::jlimit (0, (int) rateQuarters.size() - 1, (int) rateParam->load());

    engine.setManualDuck (duckParam->load() >= 0.5f);
    engine.setSource (sourceParam->load() >= 0.5f ? DuckerEngine::Source::Sync
                                                  : DuckerEngine::Source::Key);
    engine.setThreshold (thresholdParam->load());
    engine.setDepth (depthParam->load());
    engine.setSmooth (smoothParam->load());
    engine.setShift (shiftParam->load() * 0.01f);
    engine.setRate (rateQuarters[rateIndex]);
    engine.setTransport (bpm, playing, ppq);

    engine.process (main, keyPtr);
}

// --- Presets -----------------------------------------------------------------
// Each factory preset lists only what differs from the defaults (Source Sync,
// Threshold -30 dB, Depth 12 dB, Rate 1/4, Smooth 2 ms, Shift 0 %), and the
// curve it draws: one of the SHAPE keys' (DuckCurve::shapes()). Source is the
// choice's index: 0 = Key, 1 = Sync. Rate's index runs 0 = 1/1 to 4 = 1/16.

Zanders::PresetManager::Config DuckerAudioProcessor::presetConfig()
{
    Zanders::PresetManager::Config config;
    config.pluginName    = "Ducker";
    config.fileExtension = ".ducker";
    config.presetTag     = "DUCKER_PRESET";
    config.leftOut       = { ParamID::duck };   // the DUCK key is the performance, not the sound
    config.extra.tag     = DuckCurve::curveTag();

    constexpr float key    = 0.0f;
    constexpr float half   = 1.0f;
    constexpr float eighth = 3.0f;
    const auto shape = [] (size_t i) { return DuckCurve::toTree (DuckCurve::shapes()[i].points); };
    enum : size_t { pump, snap, gate, ramp, swell, offbeat };
    config.factory = {
        // Music under a voice: a gentle dip that waits for the sentence to end before swelling back.
        { "Voice Over",      { { ParamID::source, key },  { ParamID::threshold, -36.0f }, { ParamID::depth, 9.0f },
                               { ParamID::rate, half },   { ParamID::smooth, 12.0f } },                          shape (swell) },
        // Bass keyed from the kick: out of the way on every hit, snapped straight back.
        { "Kick Duck",       { { ParamID::source, key },  { ParamID::threshold, -20.0f }, { ParamID::depth, 18.0f },
                               { ParamID::smooth, 1.0f } },                                                       shape (snap) },
        // The pumping pad on every quarter note, no sidechain needed.
        { "Sync Pump",       { { ParamID::depth, 30.0f } },                                                       shape (pump) },
        // A hard eighth-note chop: the sound cut out and snapped back.
        { "Eighth Chop",     { { ParamID::rate, eighth }, { ParamID::depth, 48.0f }, { ParamID::smooth, 1.0f } }, shape (gate) },
        // A slow swell back up over every half note.
        { "Half-Time Swell", { { ParamID::rate, half },   { ParamID::depth, 18.0f }, { ParamID::smooth, 4.0f } }, shape (swell) },
        // The beat pushed back: down between the quarter notes, up on them.
        { "Offbeat",         { { ParamID::depth, 24.0f } },                                                       shape (offbeat) },
        // Barely there: just enough room for the key to come through.
        { "Gentle Duck",     { { ParamID::source, key },  { ParamID::depth, 4.0f }, { ParamID::smooth, 6.0f } },  shape (pump) },
    };
    return config;
}

Zanders::PresetManager::Config DuckerAudioProcessor::presetConfigWithCurve()
{
    auto config = presetConfig();
    config.extra.capture = [this] { return DuckCurve::toTree (getCurve()); };
    config.extra.apply   = [this] (const juce::ValueTree& tree)
    {
        setCurve (DuckCurve::fromTree (tree), CurveChange::fromState);   // none: the default curve
    };
    return config;
}

DuckCurve::Points DuckerAudioProcessor::getCurve() const
{
    const juce::ScopedLock lock (curveLock);
    return curve;
}

void DuckerAudioProcessor::setCurve (const DuckCurve::Points& points, CurveChange change)
{
    const auto legal = DuckCurve::sanitised (points);
    {
        const juce::ScopedLock lock (curveLock);
        curve = legal;
    }
    engine.setCurve (legal);
    curveVersion.fetch_add (1, std::memory_order_relaxed);

    if (change == CurveChange::fromEditor)
        updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

juce::AudioProcessorEditor* DuckerAudioProcessor::createEditor()
{
    return new DuckerAudioProcessorEditor (*this); // NOSONAR: JUCE takes ownership of the raw pointer it asks for
}

void DuckerAudioProcessor::getStateInformation (juce::MemoryBlock& destData)
{
    // The parameters with the preset's name, taken together: a host may call
    // this on any thread, while a preset loads on the message thread.
    if (auto xml = presets.copyState().createXml())
        copyXmlToBinary (*xml, destData);
}

void DuckerAudioProcessor::setStateInformation (const void* data, int sizeInBytes) // NOSONAR: JUCE's signature
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
        if (xml->hasTagName (apvts.state.getType()))
            presets.replaceState (juce::ValueTree::fromXml (*xml));
}

// This creates new instances of the plugin.
juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new DuckerAudioProcessor(); // NOSONAR: the JUCE plug-in entry point returns an owning raw pointer
}
