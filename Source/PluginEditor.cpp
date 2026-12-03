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

    /** The rack behind the plate, seen only when the plate shakes. */
    const juce::Colour rackColour { 0xff050506 };

    /** Gain reduction at which the faces move all the way. */
    constexpr float fullHitDb = 48.0f;

    /** Timer ticks per column of The Press's bed: at 60 Hz, 16 columns show the last 0.8 s. */
    constexpr int ticksPerBedColumn = 3;

    // The window, in its own 1x units (308 wide).
    constexpr float windowH = 256.0f;

    // The Press, in window units: the ram's travel and the bed under it.
    constexpr float ramTopAtRest = 12.0f;
    constexpr float ramH         = 50.0f;
    constexpr float ramX         = 24.0f;
    constexpr float ramW         = 260.0f;
    constexpr float bedBase      = windowH - 8.0f;
    constexpr float bedTallest   = 140.0f;
    constexpr float ramTravel    = bedBase - 2.0f - ramH - ramTopAtRest;   // all the way down: the bed flattened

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

    /** Level -> "-12.0 dB". */
    juce::String formatDb (float db)
    {
        if (std::abs (db) < 0.05f) return "0.0 dB";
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

    /** A spot of LED light with its glow: The Press's sparks, Possessed's pen. */
    void glowDot (juce::Graphics& g, juce::Point<float> centre, float diameter, juce::Colour colour, float alpha)
    {
        g.setColour (colour.withAlpha (0.3f * alpha));
        g.fillEllipse (juce::Rectangle (diameter * 2.6f, diameter * 2.6f).withCentre (centre));
        g.setColour (colour.withAlpha (alpha));
        g.fillEllipse (juce::Rectangle (diameter, diameter).withCentre (centre));
    }
}

// ===========================================================================
// Keys
// ===========================================================================
void DuckButton::paintButton (juce::Graphics& g, bool shouldDrawHighlighted, bool shouldDrawDown)
{
    const auto& t = Zanders::theme();
    const auto  b = getLocalBounds().toFloat();
    const float s = b.getHeight() / 20.0f;
    const bool  on = getToggleState();
    const bool  latched = on || shouldDrawDown;   // the key stays in while it holds the duck

    const auto key = b.reduced (0.5f * s, 0.0f).withHeight (18.0f * s);
    Draw::key (g, key, latched, t, s);
    if (shouldDrawHighlighted && ! latched)
    {
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.fillRoundedRectangle (key, 3.0f * s);
    }

    drawKeyFace (g, key, { on ? "DUCKING" : "DUCK", Fonts::legend (11.0f * s, false, 0.3f),
                           { 8.0f * s, 3.0f * s }, on, isEnabled() }, t, s);
}

void KeyPair::paintButton (juce::Graphics& g, bool shouldDrawHighlighted, bool)
{
    const auto& t = Zanders::theme();
    const auto  b = getLocalBounds().toFloat();
    const float s = b.getHeight() / 20.0f;   // 18 px keys plus room for their shadow
    const bool  right = getToggleState();

    const float gap = 8.0f * s;
    const float w   = (b.getWidth() - gap) * 0.5f;
    const std::array<juce::Rectangle<float>, 2> keys {{
        { b.getX(),           b.getY(), w, 18.0f * s },
        { b.getX() + w + gap, b.getY(), w, 18.0f * s }
    }};

    for (size_t i = 0; i < 2; ++i)
    {
        const bool active = (i == 1) == right;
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
    addAndMakeVisible (plate);

    auto setupFader = [this] (juce::Slider& sl, const juce::String& tip)
    {
        sl.setSliderStyle (juce::Slider::LinearHorizontal);
        sl.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        sl.setTooltip (tip);
        plate.addAndMakeVisible (sl);
    };
    auto setupKnob = [this] (juce::Slider& sl, const juce::String& tip)
    {
        sl.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        sl.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        sl.setTooltip (tip);
        plate.addAndMakeVisible (sl);
    };

    setupFader (depthSlider,     "Depth: how far the signal goes down. The harder it ducks, the harder the face is hit.");
    setupFader (thresholdSlider, "Threshold: how loud the key must be to duck the signal (KEY).");
    setupFader (rateSlider,      "Rate: how often the beat ducks the signal, from a whole note to a sixteenth (SYNC).");
    setupKnob  (attackKnob,      "Attack: how fast the signal goes down.");
    setupKnob  (holdKnob,        "Hold: how long it stays down after the key or the beat has gone.");
    setupKnob  (releaseKnob,     "Release: how long it takes to come back up.");

    plate.addAndMakeVisible (themeSwitch);
    plate.addAndMakeVisible (presetWindow);
    plate.addAndMakeVisible (faceToggle);
    plate.addAndMakeVisible (sourceToggle);
    plate.addAndMakeVisible (duckButton);

    // The face isn't a parameter: it rides on the plug-in's state.
    faceToggle.setToggleState (processorRef.getFace() == DuckerAudioProcessor::Face::possessed, juce::dontSendNotification);
    faceToggle.onClick = [this]
    {
        processorRef.setFace (faceToggle.getToggleState() ? DuckerAudioProcessor::Face::possessed
                                                          : DuckerAudioProcessor::Face::press);
        plate.repaint();
    };

    auto& apvts = processorRef.getApvts();
    duckAttachment      = std::make_unique<APVTS::ButtonAttachment> (apvts, "duck",      duckButton);
    sourceAttachment    = std::make_unique<APVTS::ButtonAttachment> (apvts, "source",    sourceToggle);
    depthAttachment     = std::make_unique<APVTS::SliderAttachment> (apvts, "depth",     depthSlider);
    thresholdAttachment = std::make_unique<APVTS::SliderAttachment> (apvts, "threshold", thresholdSlider);
    rateAttachment      = std::make_unique<APVTS::SliderAttachment> (apvts, "rate",      rateSlider);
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
    plate.repaint();
}

void DuckerAudioProcessorEditor::timerCallback()
{
    presetWindow.refresh();   // a preset may have come in from the host or another editor

    // The face comes back with a restored project.
    const bool possessed = processorRef.getFace() == DuckerAudioProcessor::Face::possessed;
    if (possessed != faceToggle.getToggleState())
    {
        faceToggle.setToggleState (possessed, juce::dontSendNotification);
        plate.repaint();
    }

    duckNow    = juce::jlimit (0.0f, 1.0f, processorRef.getDuck());
    gainDbNow  = processorRef.getGainDb();
    keyDbNow   = processorRef.getKeyDb();
    keyOpenNow = processorRef.isKeyOpen();
    pulseNow   = processorRef.getPulsePhase();
    tempoNow   = processorRef.getTempo();

    // How hard it is ducking, and the hit each new duck gives the plate: kicked
    // by how far it has just gone down, then ringing away.
    intensity = juce::jmin (1.0f, std::pow (std::abs (gainDbNow) / fullHitDb, 1.25f));
    energy    = juce::jmin (1.5f, energy * 0.88f + juce::jmax (0.0f, intensity - lastIntensity) * 1.8f);
    if (energy < 0.002f)
        energy = 0.0f;
    lastIntensity = intensity;
    for (auto& j : jitter)
        j = random.nextFloat() * 2.0f - 1.0f;

    // The Press's bed: the newest column holds the loudest input since it started.
    const float level = juce::jmap (juce::jlimit (DuckerEngine::kFloorDb, 0.0f, processorRef.getInputDb()),
                                    DuckerEngine::kFloorDb, 0.0f, 0.0f, 1.0f);
    const size_t newest = (bedHead + bedColumns - 1) % bedColumns;
    bed[newest] = juce::jmax (bed[newest], level);
    if (++bedTick >= ticksPerBedColumn)
    {
        bedTick = 0;
        bed[bedHead] = level;
        bedHead = (bedHead + 1) % bedColumns;
    }

    // Possessed's trace: a scribble as wide as the duck is hard, a hair of
    // tremor at rest.
    quakeTime += 1.0f / 60.0f;
    quake[quakeHead] = juce::jlimit (-1.0f, 1.0f, (intensity * 0.9f + energy * 0.5f) * (random.nextFloat() * 2.0f - 1.0f)
                                                    + 0.04f * std::sin (quakeTime * 40.0f));
    quakeHead = (quakeHead + 1) % quakeColumns;

    // The fader that the source isn't using sits back.
    const bool sync = isSync();
    thresholdSlider.setAlpha (sync ? 0.45f : 1.0f);
    rateSlider.setAlpha (sync ? 1.0f : 0.45f);

    const bool wasShaking = shaking;
    applyShake();
    if (shaking || wasShaking)
    {
        plate.repaint();
        return;
    }

    // At rest, only the parts that move: the window, the LEDs, the read-outs.
    const auto& L = layout;
    const float pad = 6.0f * L.s;
    plate.repaint (L.window.expanded (pad).getSmallestIntegerContainer());
    plate.repaint (L.ledRow.expanded (pad, 0.0f).getSmallestIntegerContainer());
    plate.repaint (L.depthLabel.getSmallestIntegerContainer());
    plate.repaint (L.thresholdLabel.getUnion (L.rateLabel).getSmallestIntegerContainer());
    plate.repaint (L.keyMeter.expanded (4.0f * L.s).getSmallestIntegerContainer());
    plate.repaint (L.knobValue[0].getUnion (L.knobValue[2]).getSmallestIntegerContainer());
}

void DuckerAudioProcessorEditor::applyShake()
{
    const float a      = shakeAmount();
    const bool  active = a > 0.003f;
    const bool  possessed = isPossessed();
    const float s = layout.s;

    if (active || shaking)
    {
        juce::AffineTransform plateMove;
        if (active)
        {
            const float px  = (possessed ? 9.0f : 7.0f) * s;
            const float deg = possessed ? 2.2f : 1.2f;
            plateMove = juce::AffineTransform::rotation (juce::degreesToRadians (jitter[2] * a * deg),
                                                         (float) getWidth() * 0.5f, (float) getHeight() * 0.5f)
                            .translated (jitter[0] * a * px, jitter[1] * a * px);
        }
        plate.setTransform (plateMove);

        // Possessed: the knobs twitch and the keys rattle in their holes.
        auto twitch = [&] (juce::Component& c, size_t i, float degrees, float px)
        {
            juce::AffineTransform move;
            if (possessed && active)
            {
                const auto centre = c.getBounds().toFloat().getCentre();
                move = juce::AffineTransform::rotation (juce::degreesToRadians (jitter[i % 12] * a * degrees), centre.x, centre.y)
                           .translated (jitter[(i + 5) % 12] * a * px * s, jitter[(i + 7) % 12] * a * px * s);
            }
            c.setTransform (move);
        };
        twitch (attackKnob,   3, 40.0f, 3.0f);
        twitch (holdKnob,     4, 40.0f, 3.0f);
        twitch (releaseKnob,  5, 40.0f, 3.0f);
        twitch (sourceToggle, 6,  0.0f, 2.5f);
        twitch (duckButton,   8,  0.0f, 2.5f);
        twitch (faceToggle,   9,  0.0f, 2.0f);
        twitch (presetWindow, 10, 0.0f, 2.0f);
    }
    shaking = active;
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

    // The LEDs, and the face keys at the right (2 x 48 + space-8).
    L.faceKeys = { x0 + cw - S (104.0f), y, S (104.0f), S (20.0f) };
    L.ledRow   = { x0, y, cw - S (108.0f), S (18.0f) };
    y += S (18.0f) + S (6.0f);

    // The window, where the face does its work.
    L.window = { x0, y, cw, S (windowH) };
    y = L.window.getBottom() + S (20.0f);

    // Depth: the main fader.
    L.depthLabel = { x0, y, cw, S (14.0f) };
    L.depthFader = { x0, y + S (20.0f), cw, S (20.0f) };
    y = L.depthFader.getBottom() + S (20.0f);

    // Threshold and Rate side by side, space-22 apart; over the Threshold
    // fader, the key's level on the fader's own scale.
    {
        const float colW = (cw - S (22.0f)) * 0.5f;
        L.thresholdLabel = { x0, y, colW, S (14.0f) };
        L.thresholdFader = { x0, y + S (24.0f), colW, S (20.0f) };
        const auto travel = faderTravel (L.thresholdFader);
        L.keyMeter       = { travel.getX(), y + S (17.0f), travel.getWidth(), S (6.0f) };
        L.rateLabel      = { x0 + colW + S (22.0f), y, colW, S (14.0f) };
        L.rateFader      = { x0 + colW + S (22.0f), y + S (24.0f), colW, S (20.0f) };
    }
    y += S (44.0f) + S (20.0f);

    // Source: legend, its two keys (2 x 58 + space-8), then the DUCK key filling the rest.
    L.sourceLabel = { x0, y, S (60.0f), S (18.0f) };
    L.sourceKeys  = { x0 + S (64.0f), y, S (124.0f), S (20.0f) };
    L.duckKey     = { x0 + S (196.0f), y, cw - S (196.0f), S (20.0f) };
    y += S (20.0f) + S (20.0f);

    // Engraved divider, then three knobs, space-22 apart: legend above, value below.
    L.dividerY = y;
    y += S (2.0f) + S (20.0f);
    const float colW  = (cw - 2.0f * S (22.0f)) / 3.0f;
    const float knobD = S (60.0f);
    for (size_t i = 0; i < 3; ++i)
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

    plate.setTransform ({});
    plate.setBounds (getLocalBounds());
    themeSwitch.setBounds     (layout.themeSwitch.toNearestInt());
    presetWindow.setBounds    (layout.presetWindow.toNearestInt());
    faceToggle.setBounds      (layout.faceKeys.toNearestInt());
    depthSlider.setBounds     (layout.depthFader.toNearestInt());
    thresholdSlider.setBounds (layout.thresholdFader.toNearestInt());
    rateSlider.setBounds      (layout.rateFader.toNearestInt());
    sourceToggle.setBounds    (layout.sourceKeys.toNearestInt());
    duckButton.setBounds      (layout.duckKey.toNearestInt());
    // Line the key meter up with the fader's travel as JUCE actually lays it
    // out at this size (its thumb inset is whole pixels, capped at 12).
    const auto travel = faderTravel (thresholdSlider.getBounds().toFloat());
    layout.keyMeter = layout.keyMeter.withX (travel.getX()).withWidth (travel.getWidth());

    attackKnob.setBounds      (layout.knob[0].toNearestInt());
    holdKnob.setBounds        (layout.knob[1].toNearestInt());
    releaseKnob.setBounds     (layout.knob[2].toNearestInt());
    shaking = true;   // put every part back where it belongs on the next tick
}

// --- Paint -----------------------------------------------------------------
void DuckerAudioProcessorEditor::paint (juce::Graphics& g)
{
    // The rack the plate is screwed to: only seen when the plate shakes.
    g.fillAll (rackColour);
}

void DuckerAudioProcessorEditor::paintPlate (juce::Graphics& g)
{
    const auto& t = Zanders::theme();
    const auto& L = layout;

    plateCache.draw (g, plate.getLocalBounds(), t, L.s);
    if (isPossessed())
        drawLooseScrews (g, t);

    drawHeader (g, t);
    drawLedRow (g, t);
    if (isPossessed())
        drawQuake (g, t);
    else
        drawPress (g, t);
    drawLabels (g, t);
    drawKeyMeter (g, t);
    Draw::engravedLineH (g, L.window.getX(), L.window.getRight(), L.dividerY, t, L.s);
}

void DuckerAudioProcessorEditor::drawHeader (juce::Graphics& g, const Zanders::Theme& t) const
{
    // Wordmark: ZANDERS in ink-strong, then the plug-in's name in brand-red.
    const auto& L = layout;
    const float s = L.s;
    const auto font = Fonts::legend (17.0f * s, true, 0.04f);
    g.setFont (font);
    const juce::String house = "ZANDERS ";
    const float houseW = Fonts::width (font, house);
    Draw::engravedText (g, house, L.header, juce::Justification::centredLeft, t.inkStrong, t, s);

    const juce::String name = "Ducker";
    const float a = isPossessed() ? shakeAmount() : 0.0f;
    if (a < 0.003f)
    {
        Draw::engravedText (g, name, L.header.withTrimmedLeft (houseW), juce::Justification::centredLeft, t.brandRed, t, s);
        return;
    }

    // Possessed: the name shakes loose, letter by letter.
    for (int i = 0; i < name.length(); ++i)
    {
        const auto letter = name.substring (i, i + 1);
        const float x = L.header.getX() + houseW + Fonts::width (font, name.substring (0, i));
        const float w = Fonts::width (font, letter);
        const auto  r = juce::Rectangle (x, L.header.getY(), w + 4.0f * s, L.header.getHeight());
        const auto  j = [this, i] (int k) { return jitter[(size_t) ((i + k) % 12)]; };

        juce::Graphics::ScopedSaveState state (g);
        g.addTransform (juce::AffineTransform::rotation (juce::degreesToRadians (j (4) * a * 14.0f), x + w * 0.5f, r.getCentreY())
                            .translated (j (2) * a * 2.0f * s, j (7) * a * 3.0f * s));
        Draw::engravedText (g, letter, r, juce::Justification::centredLeft, t.brandRed, t, s);
    }
}

void DuckerAudioProcessorEditor::drawLooseScrews (juce::Graphics& g, const Zanders::Theme& t) const
{
    // Over the plate's own screws: spinning, and backing out towards you.
    const float a = shakeAmount();
    if (a < 0.003f)
        return;

    const float s  = layout.s;
    const auto  r  = plate.getLocalBounds().toFloat();
    const float in = 12.0f * s;
    const std::array<juce::Point<float>, 4> centres {{
        { r.getX() + in, r.getY() + in }, { r.getRight() - in, r.getY() + in },
        { r.getX() + in, r.getBottom() - in }, { r.getRight() - in, r.getBottom() - in }
    }};
    const std::array<float, 4> angles {{ 0.35f, 1.95f, 1.10f, -0.5f }};

    for (size_t i = 0; i < 4; ++i)
    {
        const float d = 10.0f * s * (1.0f + juce::jmin (0.6f, 0.5f * a));
        g.setColour (juce::Colours::black.withAlpha (juce::jmin (0.5f, 0.15f + 0.3f * a)));
        g.fillEllipse (juce::Rectangle (d + a * 4.0f * s, d + a * 4.0f * s).withCentre (centres[i].translated (0.0f, (1.0f + 5.0f * a) * s)));
        Draw::screw (g, centres[i], d, angles[i] + jitter[i] * a * 3.8f, t, s);
    }
}

void DuckerAudioProcessorEditor::drawLedRow (juce::Graphics& g, const Zanders::Theme& t) const
{
    const auto& L = layout;
    const float s = L.s;
    const auto& r = L.ledRow;
    const bool sync = isSync();
    const float threshold = (float) thresholdSlider.getValue();
    // The beat's lamp flashes on each division and fades over its first third.
    const float flash = 1.0f - juce::jlimit (0.0f, 1.0f, pulseNow * 3.0f);

    struct Item { const char* name; juce::Colour colour; float level; float x; juce::String value; };
    const std::array<Item, 3> items {{
        { "KEY", t.ledGreen, ledLevel (! sync && keyOpenNow, (keyDbNow - threshold) / 24.0f), 0.0f,   {} },
        { "DCK", t.ledRed,   ledLevel (duckNow > 0.001f, duckNow),                            46.0f,  formatDb (gainDbNow) },
        { "BPM", t.ledBlue,  ledLevel (sync, flash) * flash,                                  134.0f, juce::String (tempoNow, 1) }
    }};

    for (const auto& item : items)
    {
        const float x = r.getX() + item.x * s;
        Draw::led (g, { x + 5.0f * s, r.getCentreY() }, 10.0f * s, item.colour, item.level, t, s);
        g.setFont (Fonts::legend (12.0f * s, true, 0.08f));
        Draw::engravedText (g, item.name, { x + 16.0f * s, r.getY(), 24.0f * s, r.getHeight() },
                            juce::Justification::centredLeft, t.ink, t, s);
        if (item.value.isNotEmpty())
        {
            g.setFont (Fonts::readout (9.0f * s));
            Draw::engravedText (g, item.value, { x + 41.0f * s, r.getY(), 50.0f * s, r.getHeight() },
                                juce::Justification::centredLeft, t.inkMuted, t, s);
        }
    }
}

void DuckerAudioProcessorEditor::drawPress (juce::Graphics& g, const Zanders::Theme& t) const
{
    const auto& L = layout;
    const float s = L.s;
    const auto  w = L.window;
    auto at = [&w, s] (float x, float y, float width, float height)
    {
        return juce::Rectangle (w.getX() + x * s, w.getY() + y * s, width * s, height * s);
    };

    Draw::recess (g, w, 4.0f * s, t.meterWindow, t, s, { true, false });
    juce::Graphics::ScopedSaveState state (g);
    {
        juce::Path clip;
        clip.addRoundedRectangle (w, 4.0f * s);
        g.reduceClipRegion (clip);
    }

    // The ram's guides.
    Draw::recess (g, at (10.0f, -4.0f, 6.0f, windowH + 8.0f), 3.0f * s, t.groove, t, s, { false, false });
    Draw::recess (g, at (292.0f, -4.0f, 6.0f, windowH + 8.0f), 3.0f * s, t.groove, t, s, { false, false });

    // Where the ram is: parked at rest, on the bed at a full hit, bouncing off it.
    const float top    = juce::jmax (4.0f, ramTopAtRest + intensity * ramTravel - energy * std::abs (jitter[3]) * 10.0f);
    const float bottom = top + ramH;
    const float room   = juce::jmax (3.0f, bedBase - bottom - 2.0f);

    // The bed: the input's level, flattened red wherever the ram has come down on it.
    {
        constexpr float bedX = 30.0f, bedW = 248.0f, gap = 3.0f;
        const float colW = (bedW - gap * (float) (bedColumns - 1)) / (float) bedColumns;
        for (int i = 0; i < bedColumns; ++i)
        {
            const float h  = bed[(bedHead + (size_t) i) % bedColumns] * bedTallest;
            const bool  crushed = h > room;
            const float hh = juce::jmin (h, room);
            const float x  = bedX + (float) i * (colW + gap);
            if (crushed)
            {
                g.setColour (t.ledRed.withAlpha (0.25f));
                g.fillRect (at (x - 1.5f, bedBase - hh - 1.5f, colW + 3.0f, hh + 3.0f));
            }
            for (float k = 0.0f; k * 5.0f < hh; k += 1.0f)
            {
                const float segTop = bedBase - k * 5.0f - 3.0f;
                g.setColour (crushed ? t.ledRed : meterColour (k * 5.0f / bedTallest, true, t));
                g.fillRect (at (x, segTop, colW, 3.0f));
            }
        }
    }

    // The rod and the ram.
    {
        const auto rod = at (141.0f, -4.0f, 26.0f, top + 8.0f);
        juce::ColourGradient metal (t.capRim, rod.getX(), 0.0f, t.capRim, rod.getRight(), 0.0f, false);
        metal.addColour (0.38, t.capSilverHi);
        metal.addColour (0.72, t.capSilverLo);
        g.setGradientFill (metal);
        g.fillRect (rod);
    }
    {
        const float dx  = jitter[5] * energy * 3.0f;
        const auto  ram = at (ramX + dx, top, ramW, ramH);
        const float rad = 3.0f * s;
        juce::Path shape;
        shape.addRoundedRectangle (ram, rad);
        juce::DropShadow (juce::Colours::black.withAlpha (0.65f), juce::jmax (1, juce::roundToInt (16.0f * s)),
                          { 0, juce::roundToInt (10.0f * s) }).drawForPath (g, shape);
        g.setGradientFill (juce::ColourGradient::vertical (t.keyTop, ram.getY(), t.keyBottom, ram.getBottom()));
        g.fillPath (shape);

        {
            // Hazard stripes, cut into its face.
            juce::Graphics::ScopedSaveState inner (g);
            g.reduceClipRegion (shape);
            juce::Path stripes;
            for (float x = -ramH; x < ramW + ramH; x += 18.0f)
            {
                const auto a = at (ramX + dx + x, top + ramH, 0, 0).getPosition();
                stripes.startNewSubPath (a);
                stripes.lineTo (a.translated (9.0f * s, 0.0f));
                stripes.lineTo (a.translated ((9.0f + ramH) * s, -ramH * s));
                stripes.lineTo (a.translated (ramH * s, -ramH * s));
                stripes.closeSubPath();
            }
            g.setColour (juce::Colours::black.withAlpha (0.5f));
            g.fillPath (stripes);

            // The steel die it strikes with.
            const auto die = at (ramX + dx, bottom - 9.0f, ramW, 9.0f);
            juce::ColourGradient steel = juce::ColourGradient::vertical (t.capSilverHi, die.getY(), t.capRim, die.getBottom());
            steel.addColour (0.7, t.capSilverLo);
            g.setGradientFill (steel);
            g.fillRect (die);
        }

        g.setColour (juce::Colours::white.withAlpha (0.18f));
        g.fillRect (ram.reduced (rad, 0.0f).withHeight (Draw::hairline (s)).translated (0.0f, Draw::hairline (s)));
        g.setColour (t.keyEdge);
        g.drawRoundedRectangle (ram.reduced (Draw::hairline (s) * 0.5f), rad, Draw::hairline (s));

        // Its nameplate.
        const auto badge = at (ramX + dx + ramW * 0.5f - 30.0f, top + 12.0f, 60.0f, 18.0f);
        Draw::recess (g, badge, 2.0f * s, t.keyBottom, t, s, { false, false });
        g.setFont (Fonts::legend (11.0f * s, true, 0.2f));
        g.setColour (t.keyLegend);
        g.drawText ("DCK", badge, juce::Justification::centred, false);
    }

    // Sparks off its corners, only when it hits hard.
    if (energy > 0.06f)
    {
        const float alpha = juce::jlimit (0.0f, 1.0f, energy * 1.4f - 0.08f);
        for (size_t i = 0; i < 10; ++i)
        {
            const bool  right = (i % 2) == 1;
            const float x = (right ? ramX + ramW : ramX) + (right ? 1.0f : -1.0f) * std::abs (jitter[i]) * (6.0f + 34.0f * energy);
            const float y = bottom - 3.0f - std::abs (jitter[(i + 4) % 12]) * 46.0f * energy;
            glowDot (g, at (x, y, 0, 0).getPosition(), 4.0f * s, i % 3 == 0 ? t.ledRed : t.ledAmber, alpha);
        }
    }
}

void DuckerAudioProcessorEditor::drawQuake (juce::Graphics& g, const Zanders::Theme& t) const
{
    const auto& L = layout;
    const float s = L.s;
    Draw::recess (g, L.window, 4.0f * s, t.meterWindow, t, s, { true, false });

    // A dot-matrix seismograph: round LEDs, the trace drawn as a line of them
    // from each reading to the next, newest at the right.
    const auto  inner = L.window.reduced (9.0f * s);
    const float step  = inner.getWidth() / (float) quakeColumns;
    const float dot   = step - 2.0f * s;
    int rows = (int) std::floor ((inner.getHeight() + 2.0f * s) / step);
    if (rows % 2 == 0)
        --rows;
    const float y0  = inner.getY() + (inner.getHeight() - ((float) rows * step - 2.0f * s)) * 0.5f;
    const float mid = (float) (rows - 1) * 0.5f;

    std::array<int, quakeColumns> trace {};
    for (size_t c = 0; c < (size_t) quakeColumns; ++c)
    {
        const float v = quake[(quakeHead + c) % quakeColumns];
        trace[c] = juce::jlimit (0, rows - 1, juce::roundToInt ((1.0f - (v + 1.0f) * 0.5f) * (float) (rows - 1)));
    }

    for (int r = 0; r < rows; ++r)
    {
        const float u = std::abs ((float) r - mid) / mid;            // 0 at the centre line, 1 at the edges
        const float band = u < 0.4f ? 0.3f : (u < 0.75f ? 0.7f : 0.95f);
        for (int c = 0; c < quakeColumns; ++c)
        {
            const int a = trace[(size_t) c];
            const int b = c > 0 ? trace[(size_t) (c - 1)] : a;
            const bool on = r >= juce::jmin (a, b) && r <= juce::jmax (a, b);
            const auto centre = juce::Point (inner.getX() + ((float) c + 0.5f) * step - s, y0 + (float) r * step + dot * 0.5f);
            if (on)
            {
                const float alpha = 0.45f + 0.55f * (float) c / (float) (quakeColumns - 1);
                if (c == quakeColumns - 1)
                    glowDot (g, centre, dot, meterColour (band, true, t), 1.0f);
                g.setColour (meterColour (band, true, t).withAlpha (alpha));
            }
            else
                g.setColour (meterColour (band, false, t));
            g.fillEllipse (juce::Rectangle (dot, dot).withCentre (centre));
        }
    }
}

void DuckerAudioProcessorEditor::drawKeyMeter (juce::Graphics& g, const Zanders::Theme& t) const
{
    // The key's level on the Threshold fader's own scale, -60 to 0 dBFS: the
    // segments past the fader's cap are the ones that duck.
    const auto& L = layout;
    const float s = L.s;
    Draw::recess (g, L.keyMeter.expanded (2.0f * s, 1.5f * s), 2.0f * s, t.meterWindow, t, s, { true, false });

    constexpr int N = 24;
    const float gap  = 1.5f * s;
    const auto  inner = L.keyMeter;
    const float segW = (inner.getWidth() - gap * (float) (N - 1)) / (float) N;
    const float level = juce::jmap (juce::jlimit (DuckerEngine::kFloorDb, 0.0f, keyDbNow), DuckerEngine::kFloorDb, 0.0f, 0.0f, 1.0f);
    const bool  dim = isSync();

    for (int i = 0; i < N; ++i)
    {
        const float u  = ((float) i + 0.5f) / (float) N;
        const bool  on = u <= level && keyDbNow > DuckerEngine::kFloorDb;
        auto c = meterColour (u, on, t);
        if (dim && on)
            c = c.withMultipliedAlpha (0.5f);
        g.setColour (c);
        g.fillRect (juce::Rectangle (inner.getX() + (float) i * (segW + gap), inner.getY(), segW, inner.getHeight()));
    }
}

void DuckerAudioProcessorEditor::drawLabels (juce::Graphics& g, const Zanders::Theme& t) const
{
    const auto& L = layout;
    const float s = L.s;
    const bool sync = isSync();
    const auto legend  = Fonts::legend (11.0f * s, true, 0.16f);
    const auto readout = Fonts::readout (10.0f * s);

    auto row = [&] (juce::Rectangle<float> r, const char* name, const juce::String& value, bool lit)
    {
        g.setFont (legend);
        Draw::engravedText (g, name, r, juce::Justification::centredLeft, lit ? t.ink : t.inkMuted, t, s);
        g.setFont (readout);
        Draw::engravedText (g, value, r, juce::Justification::centredRight, t.inkMuted, t, s);
    };

    const std::array<const char*, 5> rates {{ "1/1", "1/2", "1/4", "1/8", "1/16" }};
    const auto rate = (size_t) juce::jlimit (0, (int) rates.size() - 1, juce::roundToInt (rateSlider.getValue()));
    row (L.depthLabel,     "DEPTH",     juce::String (depthSlider.getValue(), 1) + " dB", true);
    row (L.thresholdLabel, "THRESHOLD", formatDb ((float) thresholdSlider.getValue()), ! sync);
    row (L.rateLabel,      "RATE",      rates[rate], sync);

    g.setFont (legend);
    Draw::engravedText (g, "SOURCE", L.sourceLabel, juce::Justification::centredLeft, t.ink, t, s);

    const std::array<const char*, 3> names {{ "ATTACK", "HOLD", "RELEASE" }};
    const std::array<juce::String, 3> values {{
        formatMs (attackKnob.getValue()), formatMs (holdKnob.getValue()), formatMs (releaseKnob.getValue())
    }};
    for (size_t i = 0; i < 3; ++i)
    {
        g.setFont (legend);
        Draw::engravedText (g, names[i], L.knobLabel[i], juce::Justification::centred, t.ink, t, s);
        g.setFont (readout);
        Draw::engravedText (g, values[i], L.knobValue[i], juce::Justification::centred, t.inkMuted, t, s);
    }
}
