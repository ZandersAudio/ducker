#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "DuckerEngine.h"
#include "Zanders/ZandersPresetManager.h"
#include <array>

/**
    DuckerAudioProcessor

    Thin host wrapper around DuckerEngine. Owns the parameter tree (APVTS) and
    feeds the engine each block, with the sidechain bus as its key and the
    host's transport for Sync; the real DSP lives in DuckerEngine.h. It keeps
    the drawn duck curve (DuckCurve.h) beside the parameters. Its presets
    (Zanders::PresetManager) are .ducker files holding the sound, curve and
    all; the DUCK key is the performance and stays out of them.
*/
class DuckerAudioProcessor : public juce::AudioProcessor
{
public:
    DuckerAudioProcessor();
    ~DuckerAudioProcessor() override = default;

    void prepareToPlay (double sampleRate, int samplesPerBlock) override;
    void releaseResources() override
    {
        // Nothing to free: the engine's buffers are reused until the next prepareToPlay.
    }
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    using juce::AudioProcessor::processBlock;   // keep the double-precision overload visible
    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; } // NOSONAR: JUCE's signature returns const String

    bool acceptsMidi() const override  { return false; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 0.0; }

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override
    {
        // Single program: there is nothing to switch to.
    }
    const juce::String getProgramName (int) override { return {}; } // NOSONAR: JUCE's signature returns const String
    void changeProgramName (int, const juce::String&) override
    {
        // Single, unnamed program: renaming is not supported.
    }

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override; // NOSONAR: JUCE's signature takes const void*

    /** The parameter tree, for the editor's attachments. */
    juce::AudioProcessorValueTreeState& getApvts() noexcept { return apvts; }

    /** The presets: the factory ones, the user's, and the one in use. */
    Zanders::PresetManager& getPresets() noexcept { return presets; }

    /** What Ducker's presets are: the file type, what they leave out, the factory set. */
    static Zanders::PresetManager::Config presetConfig();

    // Live engine state for the editor (read-only, thread-safe). Not parameters:
    // these are derived DSP state, polled by the editor's animation timer.
    float getDuck() const noexcept       { return engine.getDuck(); }
    float getPhase() const noexcept      { return engine.getPhase(); }
    float getCurveValue() const noexcept { return engine.getCurveValue(); }
    float getGainDb() const noexcept     { return engine.getGainDb(); }
    float getKeyDb() const noexcept      { return engine.getKeyDb(); }
    bool  isKeyOpen() const noexcept     { return engine.isKeyOpen(); }
    float getInputDb() const noexcept    { return engine.getInputDb(); }

    /** The drawn duck curve. It isn't a parameter (a host can't automate a
        list of points): presets and the project keep it beside the
        parameters. Safe from any thread. */
    DuckCurve::Points getCurve() const;

    /** Sets the curve (made legal first: see DuckCurve::sanitised()). From the
        editor, tells the host the project has changed. */
    enum class CurveChange { fromEditor, fromState };
    void setCurve (const DuckCurve::Points&, CurveChange = CurveChange::fromEditor);

    /** Counts up each time the curve changes, so the editor knows to redraw it. */
    int getCurveVersion() const noexcept { return curveVersion.load (std::memory_order_relaxed); }

    /** The host's tempo as last seen, for the face. */
    float getTempo() const noexcept { return tempoPublished.load (std::memory_order_relaxed); }

    /** Sync's divisions, in the order of the Rate parameter's choices. */
    static constexpr std::array<double, 5> rateQuarters { 4.0, 2.0, 1.0, 0.5, 0.25 };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    /** presetConfig() with the hooks that keep the curve in presets and the project. */
    Zanders::PresetManager::Config presetConfigWithCurve();

    // The curve, under a lock: a host may save the state on any thread.
    DuckCurve::Points        curve { DuckCurve::defaultPoints() };
    juce::CriticalSection    curveLock;
    std::atomic<int>         curveVersion { 0 };

    juce::AudioProcessorValueTreeState apvts;
    Zanders::PresetManager presets { apvts, presetConfigWithCurve() };

    DuckerEngine engine;

    std::atomic<float>* duckParam      = nullptr;
    std::atomic<float>* sourceParam    = nullptr;
    std::atomic<float>* thresholdParam = nullptr;
    std::atomic<float>* depthParam     = nullptr;
    std::atomic<float>* smoothParam    = nullptr;
    std::atomic<float>* shiftParam     = nullptr;
    std::atomic<float>* rateParam      = nullptr;

    std::atomic<float> tempoPublished { 120.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DuckerAudioProcessor)
};
