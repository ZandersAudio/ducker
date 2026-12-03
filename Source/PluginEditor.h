#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include "PluginProcessor.h"
#include "Zanders/ZandersLookAndFeel.h"
#include "Zanders/ZandersThemeSwitch.h"
#include "Zanders/ZandersPresetWindow.h"

/**
    The DUCK key: a full-width black push key that latches down while the
    signal is held ducked by hand, with an amber lamp (a radio desk's
    talkover). A real juce::Button so a ButtonAttachment keeps it in sync with
    the automatable `duck` parameter both ways. Draws at whatever size it is
    given (designed 308 x 28 px).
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
    The Source switch: two black keys, KEY and SYNC, the active one latched
    with its lamp lit. It fronts the `source` choice parameter: toggle-on ==
    Sync (choice index 1), toggle-off == Key (index 0); a ButtonAttachment maps
    the bool toggle to the parameter's 0/1 values.
*/
class SourceToggle : public juce::Button
{
public:
    SourceToggle() : juce::Button ("Source")
    {
        setClickingTogglesState (true);
        juce::Button::setTooltip ("What ducks the signal: the sidechain key, or the host's beat.");
    }

    void paintButton (juce::Graphics&, bool shouldDrawHighlighted, bool shouldDrawDown) override;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SourceToggle)
};

/**
    Ducker in the Zanders rack look (Zanders Plugins Designs): a brushed
    faceplate with the preset window in its header, an LED gain-reduction
    meter that scrolls the last second and a half of ducking, an LED strip for
    key / duck / beat, the DUCK key, the Source keys, the key's level meter
    over the Threshold fader, the Rate fader, and four knobs for the
    envelope. Light, dark or Auto, shared with every Zanders plug-in. A 60 Hz
    timer polls the engine and moves the meters.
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
    static constexpr float designHeight = 570.0f;

    /** How many columns of history the gain-reduction meter shows. */
    static constexpr int historyColumns = 46;

private:
    using APVTS = juce::AudioProcessorValueTreeState;

    // Every part's rectangle for one frame, in pixels.
    struct Layout
    {
        float s = 1.0f;
        juce::Rectangle<float> header;
        juce::Rectangle<float> presetWindow;
        juce::Rectangle<float> themeSwitch;
        juce::Rectangle<float> historyLabel;
        juce::Rectangle<float> history;
        juce::Rectangle<float> strip;
        juce::Rectangle<float> duckKey;
        juce::Rectangle<float> sourceLabel;
        juce::Rectangle<float> sourceKeys;
        juce::Rectangle<float> thresholdLabel;
        juce::Rectangle<float> keyMeter;
        juce::Rectangle<float> thresholdFader;
        juce::Rectangle<float> rateLabel;
        juce::Rectangle<float> rateFader;
        float dividerY = 0.0f;
        std::array<juce::Rectangle<float>, 4> knobLabel;
        std::array<juce::Rectangle<float>, 4> knob;
        std::array<juce::Rectangle<float>, 4> knobValue;
    };

    Layout computeLayout (float widthPx) const;

    void timerCallback() override;
    void themeChanged() override;

    bool isSync() const noexcept { return sourceToggle.getToggleState(); }

    // Paint helpers: they only read member state and draw.
    void drawHeader     (juce::Graphics&, const Zanders::Theme&) const;
    void drawHistory    (juce::Graphics&, const Zanders::Theme&) const;
    void drawLedStrip   (juce::Graphics&, const Zanders::Theme&) const;
    void drawKeyMeter   (juce::Graphics&, const Zanders::Theme&) const;
    void drawRowLabels  (juce::Graphics&, const Zanders::Theme&) const;
    void drawKnobLabels (juce::Graphics&, const Zanders::Theme&) const;

    DuckerAudioProcessor& processorRef;

    Zanders::LookAndFeel  lnf;
    Zanders::Draw::PlateCache plate;
    juce::TooltipWindow   tooltips { this, 700 };
    Layout                layout;

    Zanders::ThemeSwitch  themeSwitch;
    Zanders::PresetWindow presetWindow { processorRef.getPresets(), designWidth };
    DuckButton   duckButton;
    SourceToggle sourceToggle;
    juce::Slider thresholdSlider;
    juce::Slider rateSlider;
    juce::Slider depthKnob;
    juce::Slider attackKnob;
    juce::Slider holdKnob;
    juce::Slider releaseKnob;

    std::unique_ptr<APVTS::ButtonAttachment> duckAttachment;
    std::unique_ptr<APVTS::ButtonAttachment> sourceAttachment;
    std::unique_ptr<APVTS::SliderAttachment> thresholdAttachment;
    std::unique_ptr<APVTS::SliderAttachment> rateAttachment;
    std::unique_ptr<APVTS::SliderAttachment> depthAttachment;
    std::unique_ptr<APVTS::SliderAttachment> attackAttachment;
    std::unique_ptr<APVTS::SliderAttachment> holdAttachment;
    std::unique_ptr<APVTS::SliderAttachment> releaseAttachment;

    // Meter state: the duck envelope over the last historyColumns steps
    // (oldest first from historyHead), and the readings shown now.
    std::array<float, historyColumns> history {};
    size_t historyHead = 0;
    int    tick        = 0;
    float  duckNow     = 0.0f;
    float  gainDbNow   = 0.0f;
    float  keyDbNow    = -60.0f;
    bool   keyOpenNow  = false;
    float  pulseNow    = 0.0f;
    float  tempoNow    = 120.0f;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DuckerAudioProcessorEditor)
};
