#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include "PluginProcessor.h"
#include "Zanders/ZandersLookAndFeel.h"
#include "Zanders/ZandersThemeSwitch.h"
#include "Zanders/ZandersPresetWindow.h"

/**
    The DUCK key: a black push key that latches down while the signal is held
    ducked by hand, with an amber lamp (a radio desk's talkover). A real
    juce::Button so a ButtonAttachment keeps it in sync with the automatable
    `duck` parameter both ways. Draws at whatever size it is given (designed
    112 x 20 px: an 18 px key and its shadow).
*/
class DuckButton : public juce::Button
{
public:
    DuckButton() : juce::Button ("Duck")
    {
        setClickingTogglesState (true);
        juce::Button::setTooltip ("Ducks the signal by hand for as long as it is down, whatever the source.");
    }

    void paintButton (juce::Graphics&, bool shouldDrawHighlighted, bool shouldDrawDown) override;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DuckButton)
};

/**
    A pair of black keys, the active one latched with its lamp lit: toggle-off
    is the left key, toggle-on the right. The Source switch (KEY / SYNC) fronts
    the `source` choice parameter through a ButtonAttachment; the Face switch
    (PRESS / QUAKE) picks the editor's face. Designed 2 keys x 18 px tall plus
    room for their shadow (20).
*/
class KeyPair : public juce::Button
{
public:
    KeyPair (const juce::String& name, const char* leftName, const char* rightName, const juce::String& tip)
        : juce::Button (name), names {{ leftName, rightName }}
    {
        setClickingTogglesState (true);
        juce::Button::setTooltip (tip);
    }

    void paintButton (juce::Graphics&, bool shouldDrawHighlighted, bool shouldDrawDown) override;

private:
    std::array<const char*, 2> names;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (KeyPair)
};

/**
    Ducker in the Zanders rack look (Zanders Plugins Designs), with two faces
    that move as hard as it ducks: a gentle duck barely stirs them, a deep one
    hits the whole plate.

      - The Press: a hydraulic ram that comes down on a bed of LED columns, the
        input's level over the last moment, and crushes them red. How far it
        comes down is the gain reduction; on a hard hit it bounces, throws
        sparks and shakes the plate.
      - Possessed: an LED seismograph that scribbles as wide as the duck is
        deep, while the faceplate itself shakes, its screws spin and back out,
        the knobs twitch and the keys rattle.

    Under the window: Depth, Threshold (with the key's level over it) and Rate
    faders, the Source keys, the DUCK key, and knobs for Attack, Hold and
    Release. Light, dark or Auto, shared with every Zanders plug-in. A 60 Hz
    timer polls the engine and moves everything.
*/
class DuckerAudioProcessorEditor : public juce::AudioProcessorEditor,
                                   private juce::Timer,
                                   private Zanders::ThemeManager::Listener
{
public:
    explicit DuckerAudioProcessorEditor (DuckerAudioProcessor&);
    ~DuckerAudioProcessorEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;

    // The face at 1x. It scales from 1x to 2x as one picture.
    static constexpr float designWidth  = 360.0f;
    static constexpr float designHeight = 664.0f;

    /** The Press's bed: one column per slice of the input's recent level. */
    static constexpr int bedColumns = 16;

    /** Possessed's seismograph: columns of trace, newest on the right. */
    static constexpr int quakeColumns = 36;

private:
    using APVTS = juce::AudioProcessorValueTreeState;

    /** The faceplate and everything on it: one component, so it can be shaken
        as a whole over the dark rack behind it. */
    struct Plate : public juce::Component
    {
        explicit Plate (DuckerAudioProcessorEditor& e) : editor (e) { setInterceptsMouseClicks (false, true); }
        void paint (juce::Graphics& g) override { editor.paintPlate (g); }
        DuckerAudioProcessorEditor& editor;
    };

    // Every part's rectangle for one frame, in pixels.
    struct Layout
    {
        float s = 1.0f;
        juce::Rectangle<float> header;
        juce::Rectangle<float> presetWindow;
        juce::Rectangle<float> themeSwitch;
        juce::Rectangle<float> ledRow;
        juce::Rectangle<float> faceKeys;
        juce::Rectangle<float> window;
        juce::Rectangle<float> depthLabel;
        juce::Rectangle<float> depthFader;
        juce::Rectangle<float> thresholdLabel;
        juce::Rectangle<float> keyMeter;
        juce::Rectangle<float> thresholdFader;
        juce::Rectangle<float> rateLabel;
        juce::Rectangle<float> rateFader;
        juce::Rectangle<float> sourceLabel;
        juce::Rectangle<float> sourceKeys;
        juce::Rectangle<float> duckKey;
        float dividerY = 0.0f;
        std::array<juce::Rectangle<float>, 3> knobLabel;
        std::array<juce::Rectangle<float>, 3> knob;
        std::array<juce::Rectangle<float>, 3> knobValue;
    };

    Layout computeLayout (float widthPx) const;

    void timerCallback() override;
    void themeChanged() override;

    bool isSync() const noexcept      { return sourceToggle.getToggleState(); }
    bool isPossessed() const noexcept { return faceToggle.getToggleState(); }

    /** How hard the plate is being hit now: impact energy plus a rumble while it is held down deep. */
    float shakeAmount() const noexcept { return energy + 0.22f * intensity; }

    /** Moves the plate, and on Possessed the knobs and keys, for this frame. */
    void applyShake();

    // Paint helpers: they only read member state and draw.
    void paintPlate     (juce::Graphics&);
    void drawHeader     (juce::Graphics&, const Zanders::Theme&) const;
    void drawLooseScrews(juce::Graphics&, const Zanders::Theme&) const;
    void drawLedRow     (juce::Graphics&, const Zanders::Theme&) const;
    void drawPress      (juce::Graphics&, const Zanders::Theme&) const;
    void drawQuake      (juce::Graphics&, const Zanders::Theme&) const;
    void drawKeyMeter   (juce::Graphics&, const Zanders::Theme&) const;
    void drawLabels     (juce::Graphics&, const Zanders::Theme&) const;

    DuckerAudioProcessor& processorRef;

    Zanders::LookAndFeel  lnf;
    Zanders::Draw::PlateCache plateCache;
    juce::TooltipWindow   tooltips { this, 700 };
    Layout                layout;
    Plate                 plate { *this };

    Zanders::ThemeSwitch  themeSwitch;
    Zanders::PresetWindow presetWindow { processorRef.getPresets(), designWidth };
    KeyPair      faceToggle   { "Face", "PRESS", "QUAKE",
                                "The face: The Press, a ram that comes down as hard as it ducks, or Possessed (QUAKE), "
                                "where the whole plate shakes." };
    KeyPair      sourceToggle { "Source", "KEY", "SYNC", "What ducks the signal: the sidechain key, or the host's beat." };
    DuckButton   duckButton;
    juce::Slider depthSlider;
    juce::Slider thresholdSlider;
    juce::Slider rateSlider;
    juce::Slider attackKnob;
    juce::Slider holdKnob;
    juce::Slider releaseKnob;

    std::unique_ptr<APVTS::ButtonAttachment> duckAttachment;
    std::unique_ptr<APVTS::ButtonAttachment> sourceAttachment;
    std::unique_ptr<APVTS::SliderAttachment> depthAttachment;
    std::unique_ptr<APVTS::SliderAttachment> thresholdAttachment;
    std::unique_ptr<APVTS::SliderAttachment> rateAttachment;
    std::unique_ptr<APVTS::SliderAttachment> attackAttachment;
    std::unique_ptr<APVTS::SliderAttachment> holdAttachment;
    std::unique_ptr<APVTS::SliderAttachment> releaseAttachment;

    // Readings from the engine, as of the last tick.
    float duckNow    = 0.0f;
    float gainDbNow  = 0.0f;
    float keyDbNow   = -60.0f;
    bool  keyOpenNow = false;
    float pulseNow   = 0.0f;
    float tempoNow   = 120.0f;

    // Motion: how hard it is ducking (0..1, 48 dB being all the way), the
    // impact energy that each new duck kicks up and that then rings down, and
    // this frame's random jitters.
    float intensity     = 0.0f;
    float lastIntensity = 0.0f;
    float energy        = 0.0f;
    std::array<float, 12> jitter {};
    juce::Random random;
    bool shaking = false;

    // The Press's bed: the input's level, oldest first from bedHead, in 0..1.
    std::array<float, bedColumns> bed {};
    size_t bedHead = 0;
    int    bedTick = 0;

    // Possessed's trace, -1..1, oldest first from quakeHead.
    std::array<float, quakeColumns> quake {};
    size_t quakeHead = 0;
    float  quakeTime = 0.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DuckerAudioProcessorEditor)
};
