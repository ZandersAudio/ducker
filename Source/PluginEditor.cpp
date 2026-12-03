#include "PluginEditor.h"
#include <array>
#include <cmath>

namespace
{
    namespace Draw  = Zanders::Draw;
    namespace Fonts = Zanders::Fonts;

    /** Gain reduction at which the bead glows all the way. */
    constexpr float fullGlowDb = 48.0f;

    /** The quietest level the window draws: anything under it is an empty column. */
    constexpr float waveFloorDb = -48.0f;

    // The window's plot, in its own 1x units: a dB gutter on the left, beat numbers under it.
    constexpr float plotLeft  = 46.0f;
    constexpr float plotTop   = 14.0f;
    constexpr float plotRight = 14.0f;   // CurveView::designWidth - plotLeft - plot width
    constexpr float plotBelow = 26.0f;

    /** Level -> "-12.0 dB". */
    juce::String formatDb (float db)
    {
        if (std::abs (db) < 0.05f) return "0.0 dB";
        return juce::String (db, 1) + " dB";
    }

    /** A number as the scale writes it: "12", or "30.5". */
    juce::String scaleNumber (float v)
    {
        const float tenths = std::round (v * 10.0f) / 10.0f;
        return juce::exactlyEqual (tenths, std::round (tenths)) ? juce::String (juce::roundToInt (tenths))
                                                                : juce::String (tenths, 1);
    }

    /** A signal LED's brightness for how strongly its signal is working
        (Zanders LEDStrip): 0 when off, else 0.2 + 1.6 x intensity, capped at 1. */
    float ledLevel (bool on, float intensity)
    {
        return on ? juce::jmin (1.0f, 0.2f + 1.6f * juce::jlimit (0.0f, 1.0f, intensity)) : 0.0f;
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

    /** A level in dBFS as a column's height in the window, 0..1. */
    float waveLevel (float db)
    {
        return db <= waveFloorDb ? 0.0f : juce::jmap (juce::jmin (0.0f, db), waveFloorDb, 0.0f, 0.0f, 1.0f);
    }
}

// ===========================================================================
// Knobs and keys
// ===========================================================================
void DuckerLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float position,
                                          float startAngle, float endAngle, juce::Slider&)
{
    const auto& t = Zanders::theme();
    const float s = getUiScale();
    const auto bounds = juce::Rectangle (x, y, width, height).toFloat();
    const float size  = juce::jmin (bounds.getWidth(), bounds.getHeight());
    const auto  centre = bounds.getCentre();

    // The engraved ring: eleven ticks, the ends and the middle long.
    for (int i = 0; i <= 10; ++i)
    {
        const float a   = startAngle + (endAngle - startAngle) * (float) i / 10.0f;
        const float len = (i % 5 == 0 ? 6.0f : 3.0f) * s;
        juce::Path tick;
        tick.addRectangle (-0.75f * s, -size * 0.5f, 1.5f * s, len);
        g.setColour (t.ink);
        g.fillPath (tick, juce::AffineTransform::rotation (a).translated (centre));
    }

    // The knob: its skirt three quarters of the footprint (a small knob's
    // skirt is 0.84 of the size it is given).
    const float angle = startAngle + (endAngle - startAngle) * juce::jlimit (0.0f, 1.0f, position);
    drawKnob (g, centre, size * 0.75f / 0.84f, angle, false);
}

void DuckButton::paintButton (juce::Graphics& g, bool shouldDrawHighlighted, bool shouldDrawDown)
{
    const auto& t = Zanders::theme();
    const auto  b = getLocalBounds().toFloat();
    const float s = b.getHeight() / 24.0f;
    const bool  on = getToggleState();
    const bool  latched = on || shouldDrawDown;   // the key stays in while it holds the duck

    const auto key = b.reduced (0.5f * s, 0.0f).withHeight (22.0f * s);
    Draw::key (g, key, latched, t, s);
    if (shouldDrawHighlighted && ! latched)
    {
        g.setColour (juce::Colours::white.withAlpha (0.05f));
        g.fillRoundedRectangle (key, 3.0f * s);
    }

    const auto  font = Fonts::legend (11.0f * s, true, 0.3f);
    const juce::String text = "DUCK";
    const float lampW = 8.0f * s;
    const float gap   = 6.0f * s;
    const float tw    = Fonts::width (font, text);
    const float left  = key.getCentreX() - (lampW + gap + tw) * 0.5f;
    Draw::keyLamp (g, { left, key.getCentreY() - 1.5f * s, lampW, 3.0f * s }, on, t, s);
    g.setFont (font);
    g.setColour (isEnabled() ? t.keyLegend : t.keyLegend.withMultipliedAlpha (0.45f));
    g.drawText (text, juce::Rectangle (left + lampW + gap, key.getY(), tw + 2.0f * s, key.getHeight()),
                juce::Justification::centredLeft, false);
}

// ===========================================================================
// SegmentTray
// ===========================================================================
SegmentTray::SegmentTray (const juce::String& name, juce::StringArray choices, const juce::String& tip)
    : labels (std::move (choices))
{
    setName (name);
    setTitle (name);
    setTooltip (tip);
}

void SegmentTray::setSelected (int index)
{
    const int clamped = index >= 0 && index < labels.size() ? index : -1;
    if (clamped != selected)
    {
        selected = clamped;
        repaint();
    }
}

juce::Rectangle<float> SegmentTray::segment (int index) const
{
    const float k     = (float) getHeight() / 22.0f;
    const auto  inner = getLocalBounds().toFloat().reduced (3.0f * k);   // a 1 px edge and 2 px of padding
    const float gap   = 2.0f * k;
    const int   n     = juce::jmax (1, labels.size());
    const float w     = (inner.getWidth() - gap * (float) (n - 1)) / (float) n;
    return { inner.getX() + (float) index * (w + gap), inner.getY(), w, inner.getHeight() };
}

int SegmentTray::segmentAt (juce::Point<float> p) const
{
    for (int i = 0; i < labels.size(); ++i)
        if (segment (i).expanded (1.0f).contains (p))
            return i;
    return -1;
}

void SegmentTray::paint (juce::Graphics& g)
{
    const auto& t = Zanders::theme();
    const float k = (float) getHeight() / 22.0f;
    Draw::recess (g, getLocalBounds().toFloat().withTrimmedBottom (Draw::hairline (k)), 3.0f * k, t.window, t, k);

    for (int i = 0; i < labels.size(); ++i)
    {
        const auto r = segment (i);
        const bool on = i == selected;
        if (on)
        {
            g.setColour (juce::Colours::black.withAlpha (0.6f));
            g.fillRoundedRectangle (r.translated (0.0f, k), 2.0f * k);
            g.setGradientFill (juce::ColourGradient::vertical (t.keyTop, r.getY(), t.keyBottom, r.getBottom()));
            g.fillRoundedRectangle (r, 2.0f * k);
            g.setColour (juce::Colours::white.withAlpha (0.18f));
            g.fillRect (r.reduced (2.0f * k, 0.0f).withHeight (Draw::hairline (k)));
        }

        juce::Colour colour = t.switchIdle;
        if (on)
            colour = t.ledAmber;
        else if (i == hovered)
            colour = t.keyLegend;

        if (drawIcon != nullptr)
            drawIcon (g, i, r, colour);
        else
        {
            g.setFont (Fonts::legend (11.0f * k, true, 0.08f));
            g.setColour (colour);
            g.drawText (labels[i], r, juce::Justification::centred, false);
        }
    }
}

void SegmentTray::mouseMove (const juce::MouseEvent& e)
{
    if (const int now = segmentAt (e.position); now != hovered)
    {
        hovered = now;
        repaint();
    }
}

void SegmentTray::mouseExit (const juce::MouseEvent&)
{
    hovered = -1;
    repaint();
}

void SegmentTray::mouseDown (const juce::MouseEvent& e)
{
    if (const int index = segmentAt (e.position); index >= 0 && onPick != nullptr)
        onPick (index);
}

// ===========================================================================
// CurveView
// ===========================================================================
CurveView::CurveView (DuckerAudioProcessor& p) : processorRef (p)
{
    setTitle ("Duck curve");
    setTooltip ("The duck curve over one Rate division: drag a point to move it, double-click to add one "
                "or to take one away, or choose one and nudge it with the arrow keys.");
    setWantsKeyboardFocus (true);
    refreshCurve();
}

juce::Rectangle<float> CurveView::plot() const
{
    const float k = s();
    return { plotLeft * k, plotTop * k,
             (designWidth - plotLeft - plotRight) * k, (designHeight - plotTop - plotBelow) * k };
}

juce::Point<float> CurveView::toScreen (DuckCurve::Point p) const
{
    const auto r = plot();
    return { r.getX() + p.x * r.getWidth(), r.getY() + (1.0f - p.y) * r.getHeight() };
}

DuckCurve::Point CurveView::toCurve (juce::Point<float> at) const
{
    const auto r = plot();
    return { juce::jlimit (0.0f, 1.0f, (at.x - r.getX()) / r.getWidth()),
             juce::jlimit (0.0f, 1.0f, 1.0f - (at.y - r.getY()) / r.getHeight()) };
}

int CurveView::handleAt (juce::Point<float> at) const
{
    int   nearest  = -1;
    float distance = 12.0f * s();   // a 24 px target round each point
    for (size_t i = 0; i < points.size(); ++i)
        if (const float d = at.getDistanceFrom (toScreen (points[i])); d <= distance)
        {
            distance = d;
            nearest  = (int) i;
        }
    return nearest;
}

void CurveView::movePoint (size_t index, DuckCurve::Point to)
{
    if (index >= points.size())
        return;
    auto& p = points[index];
    p.y = juce::jlimit (0.0f, 1.0f, to.y);
    if (index > 0 && index + 1 < points.size())   // the ends stay at the division's start and end
        p.x = juce::jlimit (points[index - 1].x + DuckCurve::kMinGap, points[index + 1].x - DuckCurve::kMinGap, to.x);
}

void CurveView::commit (DuckerAudioProcessor::CurveChange change)
{
    processorRef.setCurve (points, change);
    points       = processorRef.getCurve();
    curveVersion = processorRef.getCurveVersion();
    repaint();
}

void CurveView::refreshCurve()
{
    if (dragging >= 0 || processorRef.getCurveVersion() == curveVersion)
        return;
    points       = processorRef.getCurve();
    curveVersion = processorRef.getCurveVersion();
    if (chosen >= (int) points.size())
        chosen = -1;
    repaint();
}

void CurveView::tick (float phase, float curveValue, float gainDb, float inputDb, float depthDb)
{
    phaseNow = juce::jlimit (0.0f, 1.0f, phase);
    curveNow = juce::jlimit (0.0f, 1.0f, curveValue);
    depthNow = depthDb;
    glow     = juce::jmin (1.0f, std::pow (std::abs (gainDb) / fullGlowDb, 1.25f));

    // The playhead writes the sound into each column it has passed since the
    // last frame: what went in, and what came out, on the window's own scale
    // (the top unity, the bottom all of Depth), so the green follows the curve.
    const float in  = waveLevel (inputDb);
    const float out = depthDb > 0.05f ? in * curveNow : in;
    const int column = juce::jmin (waveColumns - 1, (int) (phaseNow * (float) waveColumns));
    const int ahead  = lastColumn < 0 ? 0 : (column - lastColumn + waveColumns) % waveColumns;
    const int from   = ahead == 0 || ahead > waveColumns * 3 / 4 ? column : (lastColumn + 1) % waveColumns;
    for (int c = from;; c = (c + 1) % waveColumns)
    {
        waveIn[(size_t) c]  = in;
        waveOut[(size_t) c] = out;
        if (c == column)
            break;
    }
    lastColumn = column;
    repaint();
}

void CurveView::paint (juce::Graphics& g)
{
    const auto& t = Zanders::theme();
    const float k = s();
    const auto  bounds = getLocalBounds().toFloat();
    Draw::recess (g, bounds, 4.0f * k, t.meterWindow, t, k, { true, false });

    juce::Graphics::ScopedSaveState state (g);
    {
        juce::Path clip;
        clip.addRoundedRectangle (bounds, 4.0f * k);
        g.reduceClipRegion (clip);
    }

    const auto r = plot();
    drawScale (g, t);
    drawWave (g, t, r);
    drawCurve (g, t, r);
    drawHandles (g, t);
}

void CurveView::drawScale (juce::Graphics& g, const Zanders::Theme& t) const
{
    const float k = s();
    const auto  r = plot();

    // The grid: quarters of the division across, quarters of Depth down; the middle lines stronger.
    for (int i = 1; i < 4; ++i)
    {
        const bool middle = i == 2;
        const float x = r.getX() + r.getWidth() * (float) i * 0.25f;
        const float y = r.getY() + r.getHeight() * (float) i * 0.25f;
        g.setColour (juce::Colours::white.withAlpha (middle ? 0.1f : 0.05f));
        g.fillRect (juce::Rectangle (x, r.getY(), Draw::hairline (k), r.getHeight()));
        g.setColour (juce::Colours::white.withAlpha (middle ? 0.07f : 0.035f));
        g.fillRect (juce::Rectangle (r.getX(), y, r.getWidth(), Draw::hairline (k)));
    }

    g.setFont (Fonts::readout (8.5f * k));
    g.setColour (t.switchIdle);
    const juce::String minus = juce::CharPointer_UTF8 ("\xe2\x88\x92");
    const std::array<std::pair<juce::String, float>, 3> db {{
        { "0 dB", 0.0f }, { minus + scaleNumber (depthNow * 0.5f), 0.5f }, { minus + scaleNumber (depthNow), 1.0f }
    }};
    for (const auto& [text, down] : db)
        g.drawText (text, juce::Rectangle (0.0f, r.getY() + r.getHeight() * down - 5.0f * k, 34.0f * k, 10.0f * k),
                    juce::Justification::centredRight, false);

    for (int beat = 1; beat <= 4; ++beat)
        g.drawText (juce::String (beat),
                    juce::Rectangle (r.getX() + r.getWidth() * (float) (beat - 1) * 0.25f + 3.0f * k, r.getBottom() + 8.0f * k,
                                     20.0f * k, 10.0f * k),
                    juce::Justification::centredLeft, false);
}

void CurveView::drawWave (juce::Graphics& g, const Zanders::Theme& t, juce::Rectangle<float> r) const
{
    const float k   = s();
    const float gap = k;
    const float w   = (r.getWidth() - gap * (float) (waveColumns - 1)) / (float) waveColumns;
    const float tallest = r.getHeight() * 0.9f;

    for (int c = 0; c < waveColumns; ++c)
    {
        const float x   = r.getX() + (float) c * (w + gap);
        const float in  = waveIn[(size_t) c] * tallest;
        const float out = waveOut[(size_t) c] * tallest;
        if (in > 0.0f)
        {
            g.setColour (juce::Colours::white.withAlpha (0.075f));
            g.fillRoundedRectangle (juce::Rectangle (x, r.getCentreY() - in * 0.5f, w, in), k);
        }
        if (out > 0.0f)
        {
            // Older columns fade: how far the playhead has gone since it wrote this one.
            const float x01 = ((float) c + 0.5f) / (float) waveColumns;
            const float age = phaseNow - x01 - std::floor (phaseNow - x01);
            g.setColour (t.meterLow.withAlpha (0.95f - 0.6f * age));
            g.fillRoundedRectangle (juce::Rectangle (x, r.getCentreY() - out * 0.5f, w, out), k);
        }
    }
}

void CurveView::drawCurve (juce::Graphics& g, const Zanders::Theme& t, juce::Rectangle<float> r) const
{
    const float k = s();
    constexpr int steps = 160;

    juce::Path edge;
    for (int i = 0; i <= steps; ++i)
    {
        const float x = (float) i / (float) steps;
        const auto  p = toScreen ({ x, DuckCurve::valueAt (points, x) });
        if (i == 0)
            edge.startNewSubPath (p);
        else
            edge.lineTo (p);
    }

    // The veil over what the curve takes away: everything above it.
    juce::Path veil (edge);
    const float overhang = 20.0f * k;
    veil.lineTo (r.getRight() + overhang, toScreen ({ 1.0f, points.back().y }).y);
    veil.lineTo (r.getRight() + overhang, r.getY() - overhang);
    veil.lineTo (r.getX() - overhang, r.getY() - overhang);
    veil.lineTo (r.getX() - overhang, toScreen ({ 0.0f, points.front().y }).y);
    veil.closeSubPath();
    g.setColour (juce::Colours::black.withAlpha (0.32f));
    g.fillPath (veil);

    const juce::PathStrokeType::JointStyle joint = juce::PathStrokeType::curved;
    g.setColour (t.ledAmber.withAlpha (0.25f));
    g.strokePath (edge, juce::PathStrokeType (6.0f * k, joint, juce::PathStrokeType::rounded));
    g.setColour (t.ledAmber);
    g.strokePath (edge, juce::PathStrokeType (2.0f * k, joint, juce::PathStrokeType::rounded));

    // The playhead, and the bead where the gain is now: it glows as hard as it ducks.
    const float x = r.getX() + phaseNow * r.getWidth();
    g.setColour (juce::Colours::white.withAlpha (0.22f));
    g.fillRect (juce::Rectangle (x, r.getY(), Draw::hairline (k), r.getHeight()));

    const auto bead = juce::Rectangle (8.0f * k, 8.0f * k).withCentre (toScreen ({ phaseNow, curveNow }));
    juce::Path shape;
    shape.addEllipse (bead.expanded ((1.0f + 3.0f * glow) * k));
    juce::DropShadow (t.ledAmber, juce::jmax (1, juce::roundToInt ((4.0f + 14.0f * glow) * k)), {}).drawForPath (g, shape);
    g.setColour (juce::Colours::white);
    g.fillEllipse (bead);
}

void CurveView::drawHandles (juce::Graphics& g, const Zanders::Theme& t) const
{
    const float k = s();
    for (size_t i = 0; i < points.size(); ++i)
    {
        const auto c   = toScreen (points[i]);
        const bool hot = (int) i == hovered || (int) i == dragging;
        const auto ring = juce::Rectangle (11.0f * k, 11.0f * k).withCentre (c);

        g.setColour (juce::Colours::black.withAlpha (0.6f));
        g.fillEllipse (ring.expanded (k));
        g.setColour (t.ledAmber);
        g.fillEllipse (ring);
        if (! hot)
        {
            g.setColour (t.meterWindow);
            g.fillEllipse (ring.reduced (2.0f * k));
        }
        if ((int) i == chosen && hasKeyboardFocus (false))
        {
            g.setColour (t.ledAmber);
            g.drawEllipse (ring.expanded (3.0f * k), 2.0f * k);
        }
    }
}

void CurveView::mouseMove (const juce::MouseEvent& e)
{
    if (const int now = handleAt (e.position); now != hovered)
    {
        hovered = now;
        setMouseCursor (now >= 0 ? juce::MouseCursor::DraggingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void CurveView::mouseExit (const juce::MouseEvent&)
{
    if (dragging < 0 && hovered >= 0)
    {
        hovered = -1;
        repaint();
    }
}

void CurveView::mouseDown (const juce::MouseEvent& e)
{
    chosen   = handleAt (e.position);
    dragging = chosen;
    repaint();
}

void CurveView::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging < 0)
        return;
    movePoint ((size_t) dragging, toCurve (e.position));
    commit (DuckerAudioProcessor::CurveChange::fromState);   // the host hears once, at the end of the drag
}

void CurveView::mouseUp (const juce::MouseEvent&)
{
    if (dragging < 0)
        return;
    dragging = -1;
    commit (DuckerAudioProcessor::CurveChange::fromEditor);
}

void CurveView::mouseDoubleClick (const juce::MouseEvent& e)
{
    const int at = handleAt (e.position);
    if (at > 0 && at + 1 < (int) points.size() && points.size() > DuckCurve::kMinPoints)
    {
        points.erase (points.begin() + at);   // an inner point goes; the ends stay
        chosen = -1;
        hovered = -1;
        commit (DuckerAudioProcessor::CurveChange::fromEditor);
        return;
    }
    if (at >= 0 || points.size() >= DuckCurve::kMaxPoints || ! plot().expanded (4.0f * s()).contains (e.position))
        return;

    const auto p = toCurve (e.position);
    const auto after = std::find_if (points.begin(), points.end(), [&p] (const DuckCurve::Point& q) { return q.x > p.x; });
    if (after == points.begin() || after == points.end()
        || p.x - std::prev (after)->x < DuckCurve::kMinGap || after->x - p.x < DuckCurve::kMinGap)
        return;
    chosen = (int) std::distance (points.begin(), points.insert (after, p));
    commit (DuckerAudioProcessor::CurveChange::fromEditor);
}

bool CurveView::keyPressed (const juce::KeyPress& key)
{
    if (chosen < 0 || chosen >= (int) points.size())
        return false;

    const float step = key.getModifiers().isShiftDown() ? 0.002f : 0.01f;
    DuckCurve::Point to = points[(size_t) chosen];
    const int code = key.getKeyCode();
    if (code == juce::KeyPress::upKey)         to.y += step;
    else if (code == juce::KeyPress::downKey)  to.y -= step;
    else if (code == juce::KeyPress::leftKey)  to.x -= step;
    else if (code == juce::KeyPress::rightKey) to.x += step;
    else if ((code == juce::KeyPress::deleteKey || code == juce::KeyPress::backspaceKey)
             && chosen > 0 && chosen + 1 < (int) points.size())
    {
        points.erase (points.begin() + chosen);
        chosen = -1;
        commit (DuckerAudioProcessor::CurveChange::fromEditor);
        return true;
    }
    else
        return false;

    movePoint ((size_t) chosen, to);
    commit (DuckerAudioProcessor::CurveChange::fromEditor);
    return true;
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

    auto setupKnob = [this] (juce::Slider& sl, const juce::String& tip, double home)
    {
        sl.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
        sl.setRotaryParameters (juce::MathConstants<float>::pi * 1.25f, juce::MathConstants<float>::pi * 2.75f, true);
        sl.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
        sl.setDoubleClickReturnValue (true, home);
        sl.setTooltip (tip);
        sl.onValueChange = [this] { repaint(); };
        addAndMakeVisible (sl);
    };
    setupKnob (depthKnob,  "Depth: how far down the bottom of the curve takes the signal.", 12.0);
    setupKnob (smoothKnob, "Smooth: rounds off any step in the curve, so a hard edge doesn't click.", 2.0);
    setupKnob (shiftKnob,  "Shift: moves the curve later (right) or earlier (left) through the division.", 0.0);

    thresholdSlider.setSliderStyle (juce::Slider::LinearHorizontal);
    thresholdSlider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    thresholdSlider.setDoubleClickReturnValue (true, -30.0);
    thresholdSlider.setTooltip ("Threshold: how loud the key must get to start the curve (KEY).");
    thresholdSlider.onValueChange = [this] { repaint (layout.thresholdValue.getSmallestIntegerContainer()); };

    for (auto* c : std::initializer_list<juce::Component*> { &themeSwitch, &presetWindow, &curveView, &shapeTray,
                                                             &rateTray, &sourceTray, &duckButton, &thresholdSlider })
        addAndMakeVisible (c);

    // SHAPE loads a curve; it lights the key whose curve is drawn now, if any.
    shapeTray.drawIcon = [] (juce::Graphics& g, int index, juce::Rectangle<float> area, juce::Colour colour)
    {
        const float k   = area.getHeight() / 16.0f;
        const auto  box = juce::Rectangle (24.0f * k, 11.0f * k).withCentre (area.getCentre());
        const auto& pts = DuckCurve::shapes()[(size_t) index].points;
        juce::Path icon;
        for (int i = 0; i <= 24; ++i)
        {
            const juce::Point at (box.getX() + box.getWidth() * (1.0f + (float) i) / 26.0f,
                                  box.getY() + box.getHeight() * (1.0f + 9.0f * (1.0f - DuckCurve::valueAt (pts, (float) i / 24.0f))) / 11.0f);
            if (i == 0) icon.startNewSubPath (at); else icon.lineTo (at);
        }
        if (colour == Zanders::theme().ledAmber)
        {
            g.setColour (colour.withAlpha (0.3f));
            g.strokePath (icon, juce::PathStrokeType (4.0f * k, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        g.setColour (colour);
        g.strokePath (icon, juce::PathStrokeType (1.6f * k, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    };
    shapeTray.onPick = [this] (int index)
    {
        processorRef.setCurve (DuckCurve::shapes()[(size_t) index].points);
        curveView.refreshCurve();
        shapeTray.setSelected (index);
    };

    auto& apvts = processorRef.getApvts();
    rateAttachment = std::make_unique<juce::ParameterAttachment> (
        *apvts.getParameter ("rate"), [this] (float v) { rateTray.setSelected (juce::roundToInt (v)); });
    rateTray.onPick = [this] (int index) { rateAttachment->setValueAsCompleteGesture ((float) index); };

    sourceAttachment = std::make_unique<juce::ParameterAttachment> (*apvts.getParameter ("source"), [this] (float v)
    {
        sourceTray.setSelected (juce::roundToInt (v));
        thresholdSlider.setAlpha (isSync() ? 0.45f : 1.0f);   // Threshold sits back while the beat drives it
        repaint();
    });
    sourceTray.onPick = [this] (int index) { sourceAttachment->setValueAsCompleteGesture ((float) index); };

    rateAttachment->sendInitialUpdate();
    sourceAttachment->sendInitialUpdate();

    duckAttachment      = std::make_unique<APVTS::ButtonAttachment> (apvts, "duck",      duckButton);
    thresholdAttachment = std::make_unique<APVTS::SliderAttachment> (apvts, "threshold", thresholdSlider);
    depthAttachment     = std::make_unique<APVTS::SliderAttachment> (apvts, "depth",     depthKnob);
    smoothAttachment    = std::make_unique<APVTS::SliderAttachment> (apvts, "smooth",    smoothKnob);
    shiftAttachment     = std::make_unique<APVTS::SliderAttachment> (apvts, "shift",     shiftKnob);

    setResizable (true, false);
    setResizeLimits ((int) designWidth, (int) designHeight, (int) (designWidth * 2.0f), (int) (designHeight * 2.0f));
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio ((double) designWidth / (double) designHeight);

    setSize ((int) designWidth, (int) designHeight);
    timerCallback();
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

    if (const int version = processorRef.getCurveVersion(); version != curveVersion)
    {
        curveVersion = version;
        curveView.refreshCurve();
        shapeTray.setSelected (DuckCurve::matchingShape (processorRef.getCurve()));
    }

    duckNow    = juce::jlimit (0.0f, 1.0f, processorRef.getDuck());
    gainDbNow  = processorRef.getGainDb();
    keyDbNow   = processorRef.getKeyDb();
    keyOpenNow = processorRef.isKeyOpen();
    phaseNow   = processorRef.getPhase();
    tempoNow   = processorRef.getTempo();

    curveView.tick (phaseNow, processorRef.getCurveValue(), gainDbNow, processorRef.getInputDb(),
                    (float) depthKnob.getValue());

    // Only the parts that move: the lamps and the key's meter.
    const auto& L = layout;
    repaint (L.ledRow.expanded (6.0f * L.s, 4.0f * L.s).getSmallestIntegerContainer());
    repaint (L.keyMeter.expanded (4.0f * L.s).getSmallestIntegerContainer());
}

DuckerAudioProcessorEditor::Layout
DuckerAudioProcessorEditor::computeLayout (float widthPx) const
{
    Layout L;
    const float s = widthPx / designWidth;
    L.s = s;
    auto S = [s] (float v) { return v * s; };

    const float x0 = S (24.0f);              // 24 px padding on every side
    const float cw = widthPx - 2.0f * x0;    // 552 at 1x
    float y = S (24.0f);

    // The header: wordmark, preset window, theme switch.
    L.header      = { x0, y, cw, S (22.0f) };
    L.themeSwitch = { x0 + cw - S (41.0f), y + S (3.0f), S (41.0f), S (16.0f) };
    {
        const float wordmarkW = Fonts::width (Fonts::legend (S (19.0f), true, 0.04f), "ZANDERS Ducker");
        const float left      = x0 + wordmarkW + S (20.0f);
        L.presetWindow = { left, y + S (1.0f), L.themeSwitch.getX() - S (14.0f) - left, S (20.0f) };
    }
    y += S (22.0f) + S (14.0f);

    L.ledRow = { x0, y, cw, S (14.0f) };
    y += S (14.0f) + S (8.0f);

    L.window = { x0, y, cw, S (CurveView::designHeight) };
    y = L.window.getBottom() + S (20.0f);

    // The strip: the selectors and Threshold, then Depth, then Smooth and Shift.
    const float stripH = S (126.0f);
    L.stripTop    = y;
    L.stripBottom = y + stripH;
    L.separatorX  = { x0 + S (290.0f), x0 + S (402.0f) };

    const float labelW = S (70.0f);
    const float ctrlX  = x0 + labelW + S (10.0f);
    const float ctrlW  = S (290.0f - 20.0f) - labelW - S (10.0f);   // 190
    const std::array<float, 4> rowY {{ y, y + S (32.0f), y + S (64.0f), y + S (96.0f) }};
    for (size_t i = 0; i < 3; ++i)
        L.rowLabel[i] = { x0, rowY[i], labelW, S (22.0f) };
    L.rowLabel[3] = { x0, rowY[3], labelW, S (30.0f) };

    L.shapeTray  = { ctrlX, rowY[0], ctrlW, S (22.0f) };
    L.rateTray   = { ctrlX, rowY[1], ctrlW, S (22.0f) };
    L.sourceTray = { ctrlX, rowY[2], S (96.0f), S (22.0f) };
    L.duckKey    = { ctrlX + S (106.0f), rowY[2], ctrlW - S (106.0f), S (24.0f) };

    const float meterColW = ctrlW - S (46.0f) - S (10.0f);   // 134
    L.thresholdFader = { ctrlX, rowY[3] + S (11.0f), meterColW, S (20.0f) };
    const auto travel = faderTravel (L.thresholdFader);
    L.keyMeter       = { travel.getX(), rowY[3] + S (2.0f), travel.getWidth(), S (4.0f) };
    L.thresholdValue = { ctrlX + meterColW + S (10.0f), L.thresholdFader.getY(), S (46.0f), S (20.0f) };

    // Depth in the middle column; Smooth and Shift side by side in the last.
    auto placeKnob = [&] (size_t i, float centreX, float size)
    {
        const float top = y + (stripH - (S (14.0f + 4.0f + 4.0f + 14.0f) + size)) * 0.5f;
        L.knobLabel[i] = juce::Rectangle (S (80.0f), S (14.0f)).withCentre ({ centreX, top + S (7.0f) });
        L.knob[i]      = juce::Rectangle (size, size).withCentre ({ centreX, top + S (18.0f) + size * 0.5f });
        L.knobValue[i] = juce::Rectangle (S (80.0f), S (14.0f)).withCentre ({ centreX, L.knob[i].getBottom() + S (11.0f) });
    };
    placeKnob (0, L.separatorX[0] + S (20.0f + 36.0f), S (72.0f));
    const float lastLeft = L.separatorX[1] + S (20.0f);
    const float lastW    = x0 + cw - lastLeft;
    placeKnob (1, lastLeft + lastW * 0.25f, S (50.0f));
    placeKnob (2, lastLeft + lastW * 0.75f, S (50.0f));

    return L;
}

void DuckerAudioProcessorEditor::resized()
{
    layout = computeLayout ((float) getWidth());
    lnf.setUiScale (layout.s);

    themeSwitch.setBounds     (layout.themeSwitch.toNearestInt());
    presetWindow.setBounds    (layout.presetWindow.toNearestInt());
    curveView.setBounds       (layout.window.toNearestInt());
    shapeTray.setBounds       (layout.shapeTray.toNearestInt());
    rateTray.setBounds        (layout.rateTray.toNearestInt());
    sourceTray.setBounds      (layout.sourceTray.toNearestInt());
    duckButton.setBounds      (layout.duckKey.toNearestInt());
    thresholdSlider.setBounds (layout.thresholdFader.toNearestInt());
    const auto travel = faderTravel (thresholdSlider.getBounds().toFloat());
    layout.keyMeter = layout.keyMeter.withX (travel.getX()).withWidth (travel.getWidth());

    depthKnob.setBounds  (layout.knob[0].toNearestInt());
    smoothKnob.setBounds (layout.knob[1].toNearestInt());
    shiftKnob.setBounds  (layout.knob[2].toNearestInt());
}

void DuckerAudioProcessorEditor::paint (juce::Graphics& g)
{
    const auto& t = Zanders::theme();
    plateCache.draw (g, getLocalBounds(), t, layout.s);
    drawHeader (g, t);
    drawLedRow (g, t);
    drawStrip (g, t);
    drawKeyMeter (g, t);
}

void DuckerAudioProcessorEditor::drawHeader (juce::Graphics& g, const Zanders::Theme& t) const
{
    const auto& L = layout;
    const float s = L.s;
    const auto font = Fonts::legend (19.0f * s, true, 0.04f);
    g.setFont (font);
    const juce::String house = "ZANDERS ";
    Draw::engravedText (g, house, L.header, juce::Justification::centredLeft, t.inkStrong, t, s);
    Draw::engravedText (g, "Ducker", L.header.withTrimmedLeft (Fonts::width (font, house)),
                        juce::Justification::centredLeft, t.brandRed, t, s);
}

void DuckerAudioProcessorEditor::drawLedRow (juce::Graphics& g, const Zanders::Theme& t) const
{
    const auto& L = layout;
    const float s = L.s;
    const auto& r = L.ledRow;
    const bool sync = isSync();
    const float threshold = (float) thresholdSlider.getValue();
    const float flash = 1.0f - juce::jlimit (0.0f, 1.0f, phaseNow * 3.0f);   // a blink at the top of each division

    struct Item { const char* name; juce::Colour colour; float level; juce::String value; float valueW; };
    const std::array<Item, 3> items {{
        { "KEY", t.ledGreen, ledLevel (! sync && keyOpenNow, (keyDbNow - threshold) / 24.0f), {},                         0.0f },
        { "DCK", t.ledRed,   ledLevel (duckNow > 0.001f, duckNow),                            formatDb (gainDbNow),       50.0f },
        { "BPM", t.ledBlue,  ledLevel (sync, flash) * flash,                                  juce::String (tempoNow, 1), 40.0f }
    }};

    const auto nameFont = Fonts::legend (12.0f * s, true, 0.08f);
    float x = r.getX();
    for (const auto& item : items)
    {
        Draw::led (g, { x + 5.0f * s, r.getCentreY() }, 10.0f * s, item.colour, item.level, t, s);
        x += 16.0f * s;
        const float nameW = Fonts::width (nameFont, item.name);
        g.setFont (nameFont);
        Draw::engravedText (g, item.name, { x, r.getY(), nameW + 2.0f * s, r.getHeight() },
                            juce::Justification::centredLeft, t.ink, t, s);
        x += nameW;
        if (item.value.isNotEmpty())
        {
            x += 6.0f * s;
            g.setFont (Fonts::readout (10.0f * s));
            Draw::engravedText (g, item.value, { x, r.getY(), item.valueW * s, r.getHeight() },
                                juce::Justification::centredLeft, t.inkMuted, t, s);
            x += item.valueW * s;
        }
        x += 16.0f * s;
    }
}

void DuckerAudioProcessorEditor::drawStrip (juce::Graphics& g, const Zanders::Theme& t) const
{
    const auto& L = layout;
    const float s = L.s;
    const bool sync = isSync();
    const auto legend  = Fonts::legend (11.0f * s, true, 0.16f);
    const auto readout = Fonts::readout (10.0f * s);

    const std::array<const char*, 4> rows {{ "SHAPE", "RATE", "SOURCE", "THRESHOLD" }};
    g.setFont (legend);
    for (size_t i = 0; i < rows.size(); ++i)
        Draw::engravedText (g, rows[i], L.rowLabel[i], juce::Justification::centredLeft,
                            i == 3 && sync ? t.inkMuted : t.ink, t, s);

    g.setFont (readout);
    Draw::engravedText (g, formatDb ((float) thresholdSlider.getValue()), L.thresholdValue,
                        juce::Justification::centredRight, t.inkMuted, t, s);

    // The columns' dividers: a groove with the plate's bevel beside it.
    for (const float x : L.separatorX)
        Draw::engravedLineV (g, x, L.stripTop, L.stripBottom, t, s);

    const double shift = shiftKnob.getValue();
    const std::array<const char*, 3> names {{ "DEPTH", "SMOOTH", "SHIFT" }};
    const std::array<juce::String, 3> values {{
        juce::String (depthKnob.getValue(), 1) + " dB",
        juce::String (smoothKnob.getValue(), 1) + " ms",
        (shift > 0.5 ? "+" : "") + juce::String (juce::roundToInt (shift)) + " %"
    }};
    for (size_t i = 0; i < names.size(); ++i)
    {
        g.setFont (legend);
        Draw::engravedText (g, names[i], L.knobLabel[i], juce::Justification::centred, t.ink, t, s);
        g.setFont (readout);
        Draw::engravedText (g, values[i], L.knobValue[i], juce::Justification::centred, t.inkMuted, t, s);
    }
}

void DuckerAudioProcessorEditor::drawKeyMeter (juce::Graphics& g, const Zanders::Theme& t) const
{
    const auto& L = layout;
    const float s = L.s;
    Draw::recess (g, L.keyMeter.expanded (2.0f * s, 1.0f * s), 2.0f * s, t.meterWindow, t, s, { true, false });

    constexpr int N = 24;
    const float gap   = 1.5f * s;
    const auto  inner = L.keyMeter;
    const float segW  = (inner.getWidth() - gap * (float) (N - 1)) / (float) N;
    const float level = juce::jmap (juce::jlimit (DuckerEngine::kFloorDb, 0.0f, keyDbNow), DuckerEngine::kFloorDb, 0.0f, 0.0f, 1.0f);
    const bool  dim   = isSync();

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
