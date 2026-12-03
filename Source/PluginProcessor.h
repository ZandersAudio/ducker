#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "DuckerEngine.h"
#include "Zanders/ZandersPresetManager.h"
#include <array>

/**
    DuckerAudioProcessor

    Thin host wrapper around DuckerEngine. Owns the parameter tree (APVTS) and
    feeds the engine each block, with the sidechain bus as its key and the
    host's transport for Sync; the real DSP lives in DuckerEngine.h. Its
    presets (Zanders::PresetManager) are .ducker files holding the sound; the
    DUCK key is the performance and stays out of them.
*/class DuckerAudioProcessor : public juce::AudioProcessor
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
    float getGainDb() const noexcept     { return engine.getGainDb(); }
    float getKeyDb() const noexcept      { return engine.getKeyDb(); }
    bool  isKeyOpen() const noexcept     { return engine.isKeyOpen(); }
    float getPulsePhase() const noexcept { return engine.getPulsePhase(); }
    float getInputDb() const noexcept    { return engine.getInputDb(); }

    /** Which face the editor shows: The Press, or Possessed. It isn't a
        parameter and no preset holds it: it rides on the plug-in's state, so
        it comes back with the project. Message thread only. */
    enum class Face { press, possessed };
    Face getFace() const;
    void setFace (Face);

    /** The host's tempo as last seen, for the face. */
    float getTempo() const noexcept { return tempoPublished.load (std::memory_order_relaxed); }

    /** Sync's divisions, in the order of the Rate parameter's choices. */
    static constexpr std::array<double, 5> rateQuarters { 4.0, 2.0, 1.0, 0.5, 0.25 };

private:
    static juce::AudioProcessorValueTreeState::ParameterLayout createParameterLayout();

    juce::AudioProcessorValueTreeState apvts;
    Zanders::PresetManager presets { apvts, presetConfig() };

    DuckerEngine engine;

    std::atomic<float>* duckParam      = nullptr;
    std::atomic<float>* sourceParam    = nullptr;
    std::atomic<float>* thresholdParam = nullptr;
    std::atomic<float>* depthParam     = nullptr;
    std::atomic<float>* attackParam    = nullptr;
    std::atomic<float>* holdParam      = nullptr;
    std::atomic<float>* releaseParam   = nullptr;
    std::atomic<float>* rateParam      = nullptr;

    std::atomic<float> tempoPublished { 120.0f };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DuckerAudioProcessor)
};
