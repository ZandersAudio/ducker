#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <array>
#include <functional>
#include "PluginProcessor.h"
#include "Zanders/ZandersLookAndFeel.h"
#include "Zanders/ZandersThemeSwitch.h"
#include "Zanders/ZandersPresetWindow.h"

/**
    The Zanders look, with Ducker's knobs: an engraved ring of ticks round a
    knurled knob, no numbers (Zanders Plugins Designs, the small dial).
*/
class DuckerLookAndFeel : public Zanders::LookAndFeel
{
public:
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height, float position,
                           float startAngle, float endAngle, juce::Slider&) override;
};

/**
    The DUCK key: a black push key that latches down while the signal is held
    ducked by hand, with an amber lamp (a radio desk's talkover). A real
    juce::Button so a ButtonAttachment keeps it in sync with the automatable
    `duck` parameter both ways. Draws at whatever size it is given (designed
    84 x 24 px: a 22 px key and its shadow).
*/
class DuckButton : public juce::Button
{
public:
    DuckButton() : juce::Button ("Duck")
    {
        setClickingTogglesState (true);
        juce::Button::setTooltip ("DUCK: all of Depth by hand, for as long as it is down, whatever the source.");
    }

    void paintButton (juce::Graphics&, bool shouldDrawHighlighted, bool shouldDrawDown) override;

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DuckButton)
};

/**
    A row of choices in a recessed tray: the one chosen is a raised key with
    an amber legend. Each choice is a word or, given drawIcon, a little
    picture. None may be chosen (-1). Designed 22 px tall.
*/
class SegmentTray : public juce::Component,
                    public juce::SettableTooltipClient
{
public:
    SegmentTray (const juce::String& name, juce::StringArray labels, const juce::String& tip);

    /** Draws choice `index` into `area` in `colour`, instead of its word. */
    std::function<void (juce::Graphics&, int index, juce::Rectangle<float> area, juce::Colour colour)> drawIcon;

    /** Called when a choice is clicked. */
    std::function<void (int index)> onPick;

    void setSelected (int index);
    int  getSelected() const noexcept { return selected; }
    int  getNumChoices() const noexcept { return labels.size(); }

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;

private:
    juce::Rectangle<float> segment (int index) const;
    int segmentAt (juce::Point<float>) const;

    juce::StringArray labels;
    int selected = -1;
    int hovered  = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SegmentTray)
};

/**
    The window: the duck curve over one Rate division, drawn and edited in
    place. Its points are handles to drag; a double-click on the window adds
    one, a double-click on a handle (or Delete with it chosen) takes it away,
    and the arrow keys nudge the chosen one. Behind the curve, the playhead
    writes the sound into the window as it passes (the input faintly, what
    comes out in green), and a bead rides the curve where the gain is now.
*/
class CurveView : public juce::Component,
                  public juce::SettableTooltipClient
{
public:
    explicit CurveView (DuckerAudioProcessor&);

    /** The window at 1x. */
    static constexpr float designWidth  = 552.0f;
    static constexpr float designHeight = 230.0f;

    /** Columns of sound across the window. */
    static constexpr int waveColumns = 124;

    /** Takes this frame's readings from the engine. Message thread, 60 times a second. */
    void tick (float phase, float curveValue, float gainDb, float inputDb, float depthDb);

    /** Picks up a curve changed elsewhere (a preset, the host, a SHAPE key). */
    void refreshCurve();

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;
    void focusLost (FocusChangeType) override { repaint(); }

private:
    float s() const noexcept { return (float) getWidth() / designWidth; }
    juce::Rectangle<float> plot() const;
    juce::Point<float> toScreen (DuckCurve::Point) const;
    DuckCurve::Point   toCurve (juce::Point<float>) const;
    int  handleAt (juce::Point<float>) const;
    void movePoint (size_t index, DuckCurve::Point to);
    void commit (DuckerAudioProcessor::CurveChange);

    void drawScale  (juce::Graphics&, const Zanders::Theme&) const;
    void drawWave   (juce::Graphics&, const Zanders::Theme&, juce::Rectangle<float>) const;
    void drawCurve  (juce::Graphics&, const Zanders::Theme&, juce::Rectangle<float>) const;
    void drawHandles(juce::Graphics&, const Zanders::Theme&) const;

    DuckerAudioProcessor& processorRef;
    DuckCurve::Points points;
    int  curveVersion = -1;
    int  dragging = -1;
    int  hovered  = -1;
    int  chosen   = -1;

    // Readings as of the last tick.
    float phaseNow = 1.0f;
    float curveNow = 1.0f;
    float glow     = 0.0f;   // how hard it is ducking, 0..1: lights the bead
    float depthNow = 12.0f;

    // The sound the playhead has written, 0..1 per column, and where it last wrote.
    std::array<float, waveColumns> waveIn {};
    std::array<float, waveColumns> waveOut {};
    int lastColumn = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (CurveView)
};

/**
    Ducker in the Zanders rack look (Zanders Plugins Designs), landscape: the
    curve window across the face, with the controls in one strip under it.

      - Header: the wordmark, the preset window and the theme switch, with the
        KEY, DCK and BPM lamps under them.
      - The window (CurveView): the duck's shape, edited by hand.
      - Under it: the SHAPE keys (six curves to start from), RATE (the curve's
        length), SOURCE (KEY or SYNC) with the DUCK key, Threshold with the
        key's level over it, then the Depth knob, and Smooth and Shift.

    Nothing on the plate moves but the lamps, the meter and what is in the
    window. Light, dark or Auto, shared with every Zanders plug-in. A 60 Hz
    timer polls the engine.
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
    static constexpr float designWidth  = 600.0f;
    static constexpr float designHeight = 500.0f;

private:
    using APVTS = juce::AudioProcessorValueTreeState;

    // Every part's rectangle for one frame, in pixels.
    struct Layout
    {
        float s = 1.0f;
        juce::Rectangle<float> header;
        juce::Rectangle<float> presetWindow;
        juce::Rectangle<float> themeSwitch;
        juce::Rectangle<float> ledRow;
        juce::Rectangle<float> window;
        std::array<juce::Rectangle<float>, 4> rowLabel;   // SHAPE, RATE, SOURCE, THRESHOLD
        juce::Rectangle<float> shapeTray;
        juce::Rectangle<float> rateTray;
        juce::Rectangle<float> sourceTray;
        juce::Rectangle<float> duckKey;
        juce::Rectangle<float> keyMeter;
        juce::Rectangle<float> thresholdFader;
        juce::Rectangle<float> thresholdValue;
        std::array<float, 2> separatorX {};
        float stripTop = 0.0f;
        float stripBottom = 0.0f;
        std::array<juce::Rectangle<float>, 3> knobLabel;   // DEPTH, SMOOTH, SHIFT
        std::array<juce::Rectangle<float>, 3> knob;
        std::array<juce::Rectangle<float>, 3> knobValue;
    };

    Layout computeLayout (float widthPx) const;

    void timerCallback() override;
    void themeChanged() override;

    bool isSync() const noexcept { return sourceTray.getSelected() == 1; }

    // Paint helpers: they only read member state and draw.
    void drawHeader   (juce::Graphics&, const Zanders::Theme&) const;
    void drawLedRow   (juce::Graphics&, const Zanders::Theme&) const;
    void drawStrip    (juce::Graphics&, const Zanders::Theme&) const;
    void drawKeyMeter (juce::Graphics&, const Zanders::Theme&) const;

    DuckerAudioProcessor& processorRef;

    DuckerLookAndFeel     lnf;
    Zanders::Draw::PlateCache plateCache;
    juce::TooltipWindow   tooltips { this, 700 };
    Layout                layout;

    Zanders::ThemeSwitch  themeSwitch;
    Zanders::PresetWindow presetWindow { processorRef.getPresets(), designWidth };
    CurveView    curveView { processorRef };
    SegmentTray  shapeTray  { "Shape", { "PUMP", "SNAP", "GATE", "RAMP", "SWELL", "OFFBEAT" },
                              "Shape: start from one of six curves, then drag its points in the window." };
    SegmentTray  rateTray   { "Rate", { "1/1", "1/2", "1/4", "1/8", "1/16" },
                              "Rate: the curve's length, one division of the beat, from a whole note to a sixteenth." };
    SegmentTray  sourceTray { "Source", { "KEY", "SYNC" },
                              "What starts the curve: the sidechain key going over Threshold (KEY), "
                              "or every division of the host's beat (SYNC)." };
    DuckButton   duckButton;
    juce::Slider thresholdSlider;
    juce::Slider depthKnob;
    juce::Slider smoothKnob;
    juce::Slider shiftKnob;

    std::unique_ptr<juce::ParameterAttachment> rateAttachment;
    std::unique_ptr<juce::ParameterAttachment> sourceAttachment;
    std::unique_ptr<APVTS::ButtonAttachment>   duckAttachment;
    std::unique_ptr<APVTS::SliderAttachment>   thresholdAttachment;
    std::unique_ptr<APVTS::SliderAttachment>   depthAttachment;
    std::unique_ptr<APVTS::SliderAttachment>   smoothAttachment;
    std::unique_ptr<APVTS::SliderAttachment>   shiftAttachment;

    // Readings from the engine, as of the last tick.
    float duckNow    = 0.0f;
    float gainDbNow  = 0.0f;
    float keyDbNow   = -60.0f;
    bool  keyOpenNow = false;
    float phaseNow   = 1.0f;
    float tempoNow   = 120.0f;
    int   curveVersion = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DuckerAudioProcessorEditor)
};
