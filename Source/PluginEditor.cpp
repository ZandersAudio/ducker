#include "PluginEditor.h"
#include <array>
#include <cmath>

namespace
{
    namespace Draw  = Zanders::Draw;
    namespace Fonts = Zanders::Fonts;

    /** Pro Tools won't make a plug-in window narrower than its own header (about
        453 pt), so a narrower editor sits between grey bands. As an AAX the
        editor therefore opens, and stays, at least this wide; everywhere else
        the design size is the least it goes. */
    constexpr float proToolsLeastWidth = 456.0f;

    /** Timer ticks per column of the gain-reduction history: at 60 Hz, two
        ticks a column shows the last 1.5 s across 46 columns. */
    constexpr int ticksPerColumn = 2;

    /** The key meter's span, in dBFS, the same as the Threshold fader's. */
    constexpr float meterFloorDb = DuckerEngine::kFloorDb;

    float leastScale (juce::AudioProcessor::WrapperType wrapper, float designWidth)
    {
        return wrapper == juce::AudioProcessor::wrapperType_AAX ? proToolsLeastWidth / designWidth : 1.0f;
    }

    /** Time value -> "N.N ms" (under 10 ms), "NNN ms", or "N.NN s" (from 1000 ms). */
    juce::String formatMs (double ms)
    {
        if (ms >= 1000.0) return juce::String (ms / 1000.0, 2) + " s";
        if (ms < 10.0)    return juce::String (ms, 1) + " ms";
        return juce::String (juce::roundToInt (ms)) + " ms";
    }

    /** Level -> "-12.0 dB". A key level at the meter's floor reads as "-INF". */
    juce::String formatDb (float db, bool floorIsSilence = false)
    {
        if (floorIsSilence && db <= meterFloorDb + 0.05f) return "-INF";
        if (std::abs (db) < 0.05f)      return "0.0 dB";
        return juce::String (db, 1) + " dB";
    }

    /** A signal LED's brightness for how strongly its signal is working
        (Zanders LEDStrip): 0 when off, else 0.2 + 1.6 x intensity, capped at 1. */
    float ledLevel (bool on, float intensity)
    {
        return on ? juce::jmin (1.0f, 0.2f + 1.6f * juce::jlimit (0.0f, 1.0f, intensity)) : 0.0f;
    }

    /** What a key shows: its legend, and the lamp in front of it. */
    struct KeyFace
    {
        juce::String       text;
        juce::Font         font;
        juce::Point<float> lampSize;
        bool               lampOn  = false;
        bool               enabled = true;
    };

    /** A key's legend with its lamp in front, centred on the key. */
    void drawKeyFace (juce::Graphics& g, juce::Rectangle<float> key, const KeyFace& face, const Zanders::Theme& t, float s)
    {
        const float gap  = 6.0f * s;
        const float tw   = Fonts::width (face.font, face.text);
        const float left = key.getCentreX() - (face.lampSize.x + gap + tw) * 0.5f;
        const float cy   = key.getCentreY();

        Draw::keyLamp (g, { left, cy - face.lampSize.y * 0.5f, face.lampSize.x, face.lampSize.y }, face.lampOn, t, s);

        g.setFont (face.font);
        g.setColour (face.enabled ? t.keyLegend : t.keyLegend.withMultipliedAlpha (0.45f));
        g.drawText (face.text, juce::Rectangle (left + face.lampSize.x + gap, key.getY(), tw + 2.0f * s, key.getHeight()),
                    juce::Justification::centredLeft, false);
    }

    /** A meter segment's colour by its position: green, then amber, then red; dim when unlit. */
    juce::Colour meterColour (float u, bool on, const Zanders::Theme& t)
    {
        if (u < 0.6f)  return on ? t.meterLow : t.meterLowOff;
        if (u < 0.85f) return on ? t.meterMid : t.meterMidOff;
        return on ? t.meterHigh : t.meterHighOff;
    }

    /** Where JUCE puts a horizontal slider's travel inside its bounds: inset
        by the thumb radius LookAndFeel_V4 gives it (half the height, at most 12 px). */
    juce::Rectangle<float> faderTravel (juce::Rectangle<float> fader)
    {
        const auto indent = (float) juce::jmin (12, (int) (std::round (fader.getHeight()) * 0.5f));
        return fader.reduced (indent, 0.0f);
    }
}

// ===========================================================================
// Keys
// ===========================================================================
void DuckButton::paintButton (juce::Graphics& g, bool shouldDrawHighlighted, bool shouldDrawDown)
{
    const auto& t = Zanders::theme();
    const auto  b = getLocalBounds().toFloat();
    const float s = b.getHeight() / 28.0f;
    const bool  on = getToggleState();
    const bool  latched = on || shouldDrawDown;   // the key stays in while it holds the duck

    const auto key = b.reduced (0.5f * s, 0.0f).withTrimmedBottom (2.0f * s);
    Draw::key (g, key, latched, t, s);
    if (shouldDrawHighlighted && ! latched)
    {
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.fillRoundedRectangle (key, 3.0f * s);
    }

    drawKeyFace (g, key, { on ? "DUCKING" : "DUCK", Fonts::legend (13.0f * s, false, 0.16f),
                           { 10.0f * s, 3.0f * s }, on, isEnabled() }, t, s);
}

void SourceToggle::paintButton (juce::Graphics& g, bool shouldDrawHighlighted, bool)
{
    const auto& t = Zanders::theme();
    const auto  b = getLocalBounds().toFloat();
    const float s = b.getHeight() / 20.0f;   // 18 px keys plus room for their shadow
    const bool  sync = getToggleState();      // true == Sync

    const float gap = 8.0f * s;
    const float w   = (b.getWidth() - gap) * 0.5f;
    const std::array<juce::Rectangle<float>, 2> keys {{
        { b.getX(),           b.getY(), w, 18.0f * s },
        { b.getX() + w + gap, b.getY(), w, 18.0f * s }
    }};
    const std::array<const char*, 2> names {{ "KEY", "SYNC" }};

    for (size_t i = 0; i < 2; ++i)
    {
        const bool active = (i == 1) == sync;
        Draw::key (g, keys[i], active, t, s);
        if (shouldDrawHighlighted && ! active)
        {
            g.setColour (juce::Colours::white.withAlpha (0.05f));
            g.fillRoundedRectangle (keys[i], 3.0f * s);
        }
        drawKeyFace (g, keys[i], { names[i], Fonts::legend (11.0f * s, false, 0.14f),
                                   { 8.0f * s, 3.0f * s }, active, isEnabled() }, t, s);
    }
}

// ===========================================================================
// Editor
// ===========================================================================
DuckerAudioProcessorEditor::DuckerAudioProcessorEditor (DuckerAudioProcessor& p)
    : juce::AudioProcessorEditor (&p), processorRef (p)
{
    // Another Zanders plug-in may have changed the theme since this one last looked.
    Zanders::ThemeManager::get().reloadSavedMode();
    Zanders::ThemeManager::get().addListener (this);
    setLookAndFeel (&lnf);

    auto setupFader = [this] (juce::Slider& sl, const juce::String& tip)
    {
        sl.setSliderStyle (juce::Slider::LinearHorizontal);
        sl.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        sl.setTooltip (tip);
        addAndMakeVisible (sl);
    };
    auto setupKnob = [this] (juce::Slider& sl, const juce::String& tip)
    {
        sl.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        sl.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        sl.setTooltip (tip);
        addAndMakeVisible (sl);
    };

    setupFader (thresholdSlider, "Threshold: how loud the key must be to duck the signal (KEY).");
    setupFader (rateSlider,      "Rate: how often the beat ducks the signal, from a whole note to a sixteenth (SYNC).");
    setupKnob  (depthKnob,       "Depth: how far the signal goes down.");
    setupKnob  (attackKnob,      "Attack: how fast the signal goes down.");
    setupKnob  (holdKnob,        "Hold: how long it stays down after the key or the beat has gone.");
    setupKnob  (releaseKnob,     "Release: how long it takes to come back up.");

    addAndMakeVisible (themeSwitch);
    addAndMakeVisible (presetWindow);
    addAndMakeVisible (duckButton);
    addAndMakeVisible (sourceToggle);

    auto& apvts = processorRef.getApvts();
    duckAttachment      = std::make_unique<APVTS::ButtonAttachment> (apvts, "duck",      duckButton);
    sourceAttachment    = std::make_unique<APVTS::ButtonAttachment> (apvts, "source",    sourceToggle);
    thresholdAttachment = std::make_unique<APVTS::SliderAttachment> (apvts, "threshold", thresholdSlider);
    rateAttachment      = std::make_unique<APVTS::SliderAttachment> (apvts, "rate",      rateSlider);
    depthAttachment     = std::make_unique<APVTS::SliderAttachment> (apvts, "depth",     depthKnob);
    attackAttachment    = std::make_unique<APVTS::SliderAttachment> (apvts, "attack",    attackKnob);
    holdAttachment      = std::make_unique<APVTS::SliderAttachment> (apvts, "hold",      holdKnob);
    releaseAttachment   = std::make_unique<APVTS::SliderAttachment> (apvts, "release",   releaseKnob);

    setResizable (true, false);
    const float least = leastScale (p.wrapperType, designWidth);
    const int leastWidth  = juce::roundToInt (designWidth  * least);
    const int leastHeight = juce::roundToInt (designHeight * least);
    setResizeLimits (leastWidth, leastHeight,
                     (int) (designWidth * 2.0f), (int) (designHeight * 2.0f));
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio ((double) designWidth / (double) designHeight);

    setSize (leastWidth, leastHeight);
    startTimerHz (60);
}

DuckerAudioProcessorEditor::~DuckerAudioProcessorEditor()
{
    stopTimer();
    if (auto* manager = Zanders::ThemeManager::getInstanceWithoutCreating())
        manager->removeListener (this);
    setLookAndFeel (nullptr);
}

void DuckerAudioProcessorEditor::themeChanged()
{
    sendLookAndFeelChange();
    repaint();
}

void DuckerAudioProcessorEditor::timerCallback()
{
    presetWindow.refresh();   // a preset may have come in from the host or another editor

    duckNow    = juce::jlimit (0.0f, 1.0f, processorRef.getDuck());
    gainDbNow  = processorRef.getGainDb();
    keyDbNow   = processorRef.getKeyDb();
    keyOpenNow = processorRef.isKeyOpen();
    pulseNow   = processorRef.getPulsePhase();
    tempoNow   = processorRef.getTempo();

    // The newest column holds the deepest duck seen since it was started, so
    // a short duck between two ticks still shows.
    const size_t newest = (historyHead + historyColumns - 1) % historyColumns;
    history[newest] = juce::jmax (history[newest], duckNow);
    if (++tick >= ticksPerColumn)
    {
        tick = 0;
        history[historyHead] = duckNow;
        historyHead = (historyHead + 1) % historyColumns;
    }

    // The fader that the source isn't using sits back.
    const bool sync = isSync();
    thresholdSlider.setAlpha (sync ? 0.45f : 1.0f);
    rateSlider.setAlpha (sync ? 1.0f : 0.45f);

    // Only the parts that move: the meters, the LEDs and the read-outs (the
    // faders and knobs repaint themselves).
    const auto& L = layout;
    const float pad = 4.0f * L.s;
    repaint (L.historyLabel.getUnion (L.history).expanded (pad).getSmallestIntegerContainer());
    repaint (L.strip.expanded (pad, 0.0f).getSmallestIntegerContainer());
    repaint (L.thresholdLabel.getUnion (L.keyMeter).expanded (pad).getSmallestIntegerContainer());
    repaint (L.rateLabel.getSmallestIntegerContainer());
    repaint (L.knobValue[0].getUnion (L.knobValue[3]).getSmallestIntegerContainer());
}

// --- Layout ----------------------------------------------------------------
DuckerAudioProcessorEditor::Layout
DuckerAudioProcessorEditor::computeLayout (float widthPx) const
{
    Layout L;
    const float s = widthPx / designWidth;
    L.s = s;
    auto S = [s] (float v) { return v * s; };

    const float x0 = S (26.0f);              // space-26 padding on every side
    const float cw = widthPx - 2.0f * x0;    // 308 at 1x
    float y = S (26.0f);

    // Header (20): wordmark, the preset window filling the gap (18 tall),
    // the theme switch at the right, space-8 apart.
    L.header      = { x0, y, cw, S (20.0f) };
    L.themeSwitch = { x0 + cw - S (41.0f), y + S (2.0f), S (41.0f), S (16.0f) };
    {
        const float wordmarkW = Fonts::width (Fonts::legend (S (17.0f), true, 0.04f), "ZANDERS Ducker");
        const float left      = x0 + wordmarkW + S (10.0f);
        L.presetWindow = { left, y + S (1.0f), L.themeSwitch.getX() - S (8.0f) - left, S (18.0f) };
    }
    y += S (20.0f) + S (14.0f);

    // Gain-reduction history: label row, then the LED window (76).
    L.historyLabel = { x0, y, cw, S (14.0f) };
    L.history      = { x0, y + S (20.0f), cw, S (76.0f) };
    y = L.history.getBottom() + S (16.0f);

    // LED strip (40).
    L.strip = { x0, y, cw, S (40.0f) };
    y += S (40.0f) + S (16.0f);

    // DUCK key (28, including its shadow).
    L.duckKey = { x0, y, cw, S (28.0f) };
    y += S (28.0f) + S (8.0f);

    // Source row: legend left, two keys right (2 x 70 + space-8).
    {
        const float keysW = S (148.0f);
        L.sourceKeys  = { x0 + cw - keysW, y, keysW, S (20.0f) };
        L.sourceLabel = { x0, y, cw - keysW - S (8.0f), S (18.0f) };
    }
    y += S (18.0f) + S (18.0f);

    // Threshold: label row, the key's level meter, and the fader under it,
    // the meter's span lined up with the fader's travel.
    L.thresholdLabel = { x0, y, cw, S (14.0f) };
    L.thresholdFader = { x0, y + S (32.0f), cw, S (20.0f) };
    {
        const auto travel = faderTravel (L.thresholdFader);
        L.keyMeter = { travel.getX(), y + S (20.0f), travel.getWidth(), S (10.0f) };
    }
    y = L.thresholdFader.getBottom() + S (18.0f);

    // Rate: label row and its fader.
    L.rateLabel = { x0, y, cw, S (14.0f) };
    L.rateFader = { x0, y + S (20.0f), cw, S (20.0f) };
    y = L.rateFader.getBottom() + S (20.0f);

    // Engraved divider, then four knobs side by side, space-22 apart:
    // legend above, value below.
    L.dividerY = y;
    y += S (2.0f) + S (20.0f);
    const float colW  = (cw - 3.0f * S (22.0f)) / 4.0f;
    const float knobD = S (60.0f);
    for (size_t i = 0; i < 4; ++i)
    {
        const float x = x0 + (float) i * (colW + S (22.0f));
        L.knobLabel[i] = { x, y, colW, S (14.0f) };
        L.knob[i]      = juce::Rectangle (knobD, knobD).withCentre ({ x + colW * 0.5f, y + S (16.0f) + knobD * 0.5f });
        L.knobValue[i] = { x - S (6.0f), L.knob[i].getBottom() + S (2.0f), colW + S (12.0f), S (12.0f) };
    }

    return L;
}

void DuckerAudioProcessorEditor::resized()
{
    layout = computeLayout ((float) getWidth());
    lnf.setUiScale (layout.s);

    themeSwitch.setBounds     (layout.themeSwitch.toNearestInt());
    presetWindow.setBounds    (layout.presetWindow.toNearestInt());
    duckButton.setBounds      (layout.duckKey.toNearestInt());
    sourceToggle.setBounds    (layout.sourceKeys.toNearestInt());
    thresholdSlider.setBounds (layout.thresholdFader.toNearestInt());
    rateSlider.setBounds      (layout.rateFader.toNearestInt());
    depthKnob.setBounds       (layout.knob[0].toNearestInt());
    attackKnob.setBounds      (layout.knob[1].toNearestInt());
    holdKnob.setBounds        (layout.knob[2].toNearestInt());
    releaseKnob.setBounds     (layout.knob[3].toNearestInt());

    // Line the key meter up with the fader's travel as JUCE actually lays it
    // out at this size (its thumb inset is whole pixels, capped at 12).
    const auto travel = faderTravel (thresholdSlider.getBounds().toFloat());
    layout.keyMeter = layout.keyMeter.withX (travel.getX()).withWidth (travel.getWidth());
}

// --- Paint -----------------------------------------------------------------
void DuckerAudioProcessorEditor::drawHeader (juce::Graphics& g, const Zanders::Theme& t) const
{
    // Wordmark: ZANDERS in ink-strong, then the plug-in's name in brand-red.
    const auto& L = layout;
    const auto font = Fonts::legend (17.0f * L.s, true, 0.04f);
    g.setFont (font);
    const juce::String house = "ZANDERS ";
    const float houseW = Fonts::width (font, house);
    Draw::engravedText (g, house, L.header, juce::Justification::centredLeft, t.inkStrong, t, L.s);
    Draw::engravedText (g, "Ducker", L.header.withTrimmedLeft (houseW),
                        juce::Justification::centredLeft, t.brandRed, t, L.s);
}

void DuckerAudioProcessorEditor::drawHistory (juce::Graphics& g, const Zanders::Theme& t) const
{
    const auto& L = layout;
    const float s = L.s;

    g.setFont (Fonts::legend (11.0f * s, true, 0.16f));
    Draw::engravedText (g, "GAIN", L.historyLabel, juce::Justification::centredLeft, t.ink, t, s);
    g.setFont (Fonts::readout (10.0f * s));
    Draw::engravedText (g, formatDb (gainDbNow), L.historyLabel, juce::Justification::centredRight, t.inkMuted, t, s);

    Draw::recess (g, L.history, 4.0f * s, t.meterWindow, t, s, { true, false });

    // A column for each moment, oldest on the left: its segments hang from
    // the top as far as the signal was ducked, the full height being Depth.
    const auto inner = L.history.withTrimmedLeft (8.0f * s).withTrimmedRight (8.0f * s)
                                .withTrimmedTop (7.0f * s).withTrimmedBottom (6.0f * s);
    const float gap  = 2.0f * s;
    const float colW = (inner.getWidth() - gap * (float) (historyColumns - 1)) / (float) historyColumns;
    const float seg  = 3.0f * s;
    const float step = 5.0f * s;
    const auto  rows = (int) std::floor ((inner.getHeight() + (step - seg)) / step);

    for (int i = 0; i < historyColumns; ++i)
    {
        const float duck = history[(historyHead + (size_t) i) % historyColumns];
        const auto  lit  = (int) std::ceil (duck * (float) rows - 0.25f);
        const float x    = inner.getX() + (float) i * (colW + gap);

        for (int k = 0; k < rows; ++k)
        {
            const float u  = (float) k / (float) juce::jmax (1, rows - 1);
            const bool  on = k < lit;
            const float top = inner.getY() + (float) k * step;
            g.setColour (meterColour (u, on, t));
            g.fillRect (juce::Rectangle (x, top, colW, seg));
        }
    }
}

void DuckerAudioProcessorEditor::drawLedStrip (juce::Graphics& g, const Zanders::Theme& t) const
{
    const auto& L = layout;
    const float s = L.s;
    const auto& r = L.strip;

    Draw::engravedLineH (g, r.getX(), r.getRight(), r.getY(), t, s);
    Draw::engravedLineH (g, r.getX(), r.getRight(), r.getBottom() - 2.0f * Draw::hairline (s), t, s);

    const bool sync = isSync();
    const float threshold = (float) thresholdSlider.getValue();
    // The beat's lamp flashes on each division and fades over its first third.
    const float flash = 1.0f - juce::jlimit (0.0f, 1.0f, pulseNow * 3.0f);

    struct Cell { const char* name; juce::Colour colour; float level; juce::String value; };
    const std::array<Cell, 3> cells {{
        { "KEY", t.ledGreen, ledLevel (! sync && keyOpenNow, (keyDbNow - threshold) / 24.0f), formatDb (keyDbNow, true) },
        { "DCK", t.ledRed,   ledLevel (duckNow > 0.001f, duckNow),                            formatDb (gainDbNow) },
        { "BPM", t.ledBlue,  ledLevel (sync, flash) * flash,                                  juce::String (tempoNow, 1) }
    }};

    const float cellW = r.getWidth() / (float) cells.size();
    for (size_t i = 0; i < cells.size(); ++i)
    {
        const auto cell = juce::Rectangle (r.getX() + cellW * (float) i, r.getY(), cellW, r.getHeight());
        if (i > 0)
            Draw::engravedLineV (g, cell.getX(), r.getY() + 2.0f * s, r.getBottom() - 2.0f * s, t, s);

        const float ledX = cell.getX() + 8.0f * s + 5.0f * s;
        Draw::led (g, { ledX, cell.getCentreY() }, 10.0f * s, cells[i].colour, cells[i].level, t, s);

        const float textX = ledX + 5.0f * s + 8.0f * s;
        const auto  text  = juce::Rectangle (textX, cell.getCentreY() - 12.5f * s, cell.getRight() - textX - 4.0f * s, 25.0f * s);
        g.setFont (Fonts::legend (12.0f * s, true, 0.08f));
        Draw::engravedText (g, cells[i].name, text.withHeight (12.0f * s), juce::Justification::centredLeft, t.ink, t, s);
        g.setFont (Fonts::readout (9.0f * s));
        Draw::engravedText (g, cells[i].value, text.withTrimmedTop (13.0f * s), juce::Justification::centredLeft, t.inkMuted, t, s);
    }
}

void DuckerAudioProcessorEditor::drawKeyMeter (juce::Graphics& g, const Zanders::Theme& t) const
{
    // The key's level on the Threshold fader's own scale, -60 to 0 dBFS: the
    // segments past the fader's cap are the ones that duck.
    const auto& L = layout;
    const float s = L.s;
    const auto  window = L.keyMeter.expanded (3.0f * s, 2.0f * s);
    Draw::recess (g, window, 2.0f * s, t.meterWindow, t, s, { true, false });

    constexpr int N = 40;
    const float gap  = 1.5f * s;
    const auto  inner = L.keyMeter;
    const float segW = (inner.getWidth() - gap * (float) (N - 1)) / (float) N;
    const float level = juce::jmap (juce::jlimit (meterFloorDb, 0.0f, keyDbNow), meterFloorDb, 0.0f, 0.0f, 1.0f);
    const bool  dim = isSync();

    for (int i = 0; i < N; ++i)
    {
        const float u  = ((float) i + 0.5f) / (float) N;
        const bool  on = u <= level && keyDbNow > meterFloorDb;
        auto c = meterColour (u, on, t);
        if (dim && on)
            c = c.withMultipliedAlpha (0.5f);
        g.setColour (c);
        g.fillRect (juce::Rectangle (inner.getX() + (float) i * (segW + gap), inner.getY(), segW, inner.getHeight()));
    }
}

void DuckerAudioProcessorEditor::drawRowLabels (juce::Graphics& g, const Zanders::Theme& t) const
{
    const auto& L = layout;
    const float s = L.s;
    const bool sync = isSync();

    g.setFont (Fonts::legend (11.0f * s, true, 0.16f));
    Draw::engravedText (g, "SOURCE", L.sourceLabel, juce::Justification::centredLeft, t.ink, t, s);
    Draw::engravedText (g, "THRESHOLD", L.thresholdLabel, juce::Justification::centredLeft, sync ? t.inkMuted : t.ink, t, s);
    Draw::engravedText (g, "RATE", L.rateLabel, juce::Justification::centredLeft, sync ? t.ink : t.inkMuted, t, s);

    g.setFont (Fonts::readout (10.0f * s));
    Draw::engravedText (g, formatDb ((float) thresholdSlider.getValue()), L.thresholdLabel,
                        juce::Justification::centredRight, t.inkMuted, t, s);
    const std::array<const char*, 5> rates {{ "1/1", "1/2", "1/4", "1/8", "1/16" }};
    const auto rate = (size_t) juce::jlimit (0, (int) rates.size() - 1, juce::roundToInt (rateSlider.getValue()));
    Draw::engravedText (g, rates[rate], L.rateLabel,
                        juce::Justification::centredRight, t.inkMuted, t, s);
}

void DuckerAudioProcessorEditor::drawKnobLabels (juce::Graphics& g, const Zanders::Theme& t) const
{
    const auto& L = layout;
    const float s = L.s;
    const std::array<const char*, 4> names {{ "DEPTH", "ATTACK", "HOLD", "RELEASE" }};
    const std::array<juce::String, 4> values {{
        juce::String (depthKnob.getValue(), 1) + " dB",
        formatMs (attackKnob.getValue()),
        formatMs (holdKnob.getValue()),
        formatMs (releaseKnob.getValue())
    }};

    for (size_t i = 0; i < 4; ++i)
    {
        g.setFont (Fonts::legend (11.0f * s, true, 0.16f));
        Draw::engravedText (g, names[i], L.knobLabel[i], juce::Justification::centred, t.ink, t, s);
        g.setFont (Fonts::readout (10.0f * s));
        Draw::engravedText (g, values[i], L.knobValue[i], juce::Justification::centred, t.inkMuted, t, s);
    }
}

void DuckerAudioProcessorEditor::paint (juce::Graphics& g)
{
    const auto& t = Zanders::theme();
    const auto& L = layout;

    // The plate's rounded corners show its edge colour, not the host behind.
    g.fillAll (t.plateEdge);
    plate.draw (g, getLocalBounds(), t, L.s);

    drawHeader (g, t);
    drawHistory (g, t);
    drawLedStrip (g, t);
    drawRowLabels (g, t);
    drawKeyMeter (g, t);
    Draw::engravedLineH (g, L.strip.getX(), L.strip.getRight(), L.dividerY, t, L.s);
    drawKnobLabels (g, t);
}
