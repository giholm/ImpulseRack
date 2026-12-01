#include "CompPanel.h"

namespace
{
    using namespace Garian::Colours;

    constexpr float startAngle = juce::MathConstants<float>::pi * 1.25f;
    constexpr float endAngle   = juce::MathConstants<float>::pi * 2.75f;

    constexpr int   meterHz     = 30;
    constexpr float vuMin       = -20.0f, vuMax = 3.0f;
    constexpr float vuRefDbfs   = -18.0f;   // OUTPUT mode: 0 VU = -18 dBFS RMS
    constexpr float vuTau       = 0.065f;   // one-pole: ~99 % of a step in ~300 ms (VU integration time)

    const juce::Colour faceLight { 0xffeae2d3 }, faceWarm { 0xffdccca8 }, faceEdge { 0xffc8b48c };
    const juce::Colour ink { 0xff1d1a18 }, redZone { 0xff9e1f2b };

    void legend (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, float height,
                 juce::Colour colour = patina, juce::Justification just = juce::Justification::centred,
                 float tracking = 0.0f, bool caps = false)
    {
        g.setColour (colour);
        Garian::drawTracked (g, text, r, caps ? Garian::label (height) : Garian::value (height), tracking, just);
    }

    float angleFor (int index, int count)
    {
        return count > 1 ? startAngle + (endAngle - startAngle) * (float) index / (float) (count - 1) : startAngle;
    }

    void placeKnob (juce::Slider& s, float cx, float cy, float radius)
    {
        s.setBounds (juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre ({ cx, cy }).toNearestInt());
    }

    void placeToggle (juce::ToggleButton& b, float cx, float cy)
    {
        b.setBounds (juce::Rectangle<float> (24.0f, 34.0f).withCentre ({ cx, cy }).toNearestInt());
    }

    /** VU scale position 0..1 for a VU dB reading (voltage-linear, like a real VU movement: 0 VU at ~69 %). */
    float vuPosition (float vuDb)
    {
        const float lo = std::pow (10.0f, vuMin / 20.0f), hi = std::pow (10.0f, vuMax / 20.0f);
        return (std::pow (10.0f, vuDb / 20.0f) - lo) / (hi - lo);
    }
}

//==============================================================================
void CompPanel::VuMeter::setReading (float vuDb, bool gainReductionMode)
{
    if (std::abs (vuDb - reading) < 0.005f && gainReductionMode == grMode)
        return;
    reading = vuDb;
    grMode = gainReductionMode;
    repaint();
}

void CompPanel::VuMeter::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds().toFloat();

    // Dark bezel and the cream face (the panel's only warm, light surface)
    g.setColour (well);
    g.fillRoundedRectangle (bounds, 5.0f);
    g.setColour (border);
    g.drawRoundedRectangle (bounds.reduced (0.5f), 5.0f, 1.0f);

    const auto face = bounds.reduced (5.0f);
    juce::ColourGradient grad (faceLight, face.getCentreX(), face.getY() + face.getHeight() * 0.45f,
                               faceEdge, face.getX() - face.getWidth() * 0.08f, face.getBottom(), true);
    grad.addColour (0.55, faceWarm);
    g.setGradientFill (grad);
    g.fillRoundedRectangle (face, 3.0f);

    juce::Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (face.toNearestInt());

    const juce::Point<float> pivot { face.getCentreX(), face.getBottom() - 13.0f };
    const float R = face.getHeight() * 0.74f;
    constexpr float sweep = juce::MathConstants<float>::pi * (58.0f / 180.0f);
    const auto angleOf = [sweep] (float vuDb) { return -sweep + 2.0f * sweep * vuPosition (vuDb); };

    // Scale arc: thin ink line, red zone (0 ... +3 VU) drawn heavier just inside it
    juce::Path arc;
    arc.addCentredArc (pivot.x, pivot.y, R, R, 0.0f, angleOf (vuMin), angleOf (vuMax), true);
    g.setColour (ink.withAlpha (0.85f));
    g.strokePath (arc, juce::PathStrokeType (1.0f));

    juce::Path red;
    red.addCentredArc (pivot.x, pivot.y, R - 2.5f, R - 2.5f, 0.0f, angleOf (0.0f), angleOf (vuMax), true);
    g.setColour (redZone);
    g.strokePath (red, juce::PathStrokeType (4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::butt));

    struct Mark { float db; const char* text; bool major; };
    static const Mark marks[] = { { -20.0f, "20", true }, { -10.0f, "10", true }, { -7.0f, "7", true }, { -5.0f, "5", true },
                                  { -3.0f, "3", true }, { -2.0f, "2", false }, { -1.0f, "1", false }, { 0.0f, "0", true },
                                  { 1.0f, "1", false }, { 2.0f, "2", false }, { 3.0f, "3", true } };
    for (const auto& m : marks)
    {
        const float a = angleOf (m.db);
        const auto col = m.db > 0.0f ? redZone : ink;
        const auto p1 = pivot.getPointOnCircumference (R, a);
        const auto p2 = pivot.getPointOnCircumference (R + (m.major ? 7.0f : 4.5f), a);
        g.setColour (col);
        g.drawLine ({ p1, p2 }, m.major ? 1.3f : 1.0f);
        const auto tp = pivot.getPointOnCircumference (R + 14.0f, a);
        g.setColour (col.withAlpha (0.9f));
        g.setFont (Garian::value (9.0f));
        g.drawText (m.text, juce::Rectangle<float> (20.0f, 10.0f).withCentre (tp), juce::Justification::centred, false);
    }

    // Mode legend above the pivot
    legend (g, juce::String (juce::CharPointer_UTF8 (grMode ? "VU \xc2\xb7 GAIN REDUCTION" : "VU \xc2\xb7 OUTPUT")),
            juce::Rectangle<float> (face.getWidth(), 11.0f).withCentre ({ pivot.x, pivot.y - 20.0f }), 8.5f,
            ink.withAlpha (0.8f), juce::Justification::centred, 0.2f, true);

    // Needle (with the movement's mechanical stops just outside the scale) and hub
    const float a = juce::jlimit (angleOf (vuMin) - 0.05f, angleOf (vuMax) + 0.05f, angleOf (reading));
    const auto tip = pivot.getPointOnCircumference (R + 9.0f, a);
    g.setColour (juce::Colours::black.withAlpha (0.12f));
    g.drawLine ({ pivot.translated (1.5f, 1.5f), tip.translated (1.5f, 1.5f) }, 1.6f);
    g.setColour (ink);
    g.drawLine ({ pivot, tip }, 1.6f);
    g.fillEllipse (juce::Rectangle<float> (11.0f, 11.0f).withCentre (pivot));

    // Faint glass sheen
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.10f), face.getX(), face.getY(),
                                             juce::Colours::transparentWhite, face.getX(), face.getCentreY(), false));
    g.fillRoundedRectangle (face.withHeight (face.getHeight() * 0.5f), 3.0f);
}

//==============================================================================
CompPanel::CompPanel (juce::AudioProcessorValueTreeState& state, CompSection& comp)
    : apvts (state), section (comp)
{
    using IDs = CompSection::IDs;

    setupKnob (gain, IDs::gain);
    setupKnob (peak, IDs::peak);
    setupToggle (meterSwitch, IDs::meterMode, "OUT", "GR");
    setupToggle (compOut, IDs::bypass, "OUT", "IN");
    addAndMakeVisible (vu);

    apvts.addParameterListener (IDs::bypass, this);
    apvts.addParameterListener (IDs::meterMode, this);

    // Open on the current level (no needle sweep from the stop when the editor opens).
    vu.setReading (meterTarget(), ! outputMode());
    startTimerHz (meterHz);
}

CompPanel::~CompPanel()
{
    stopTimer();
    apvts.removeParameterListener (CompSection::IDs::bypass, this);
    apvts.removeParameterListener (CompSection::IDs::meterMode, this);
    cancelPendingUpdate();

    sliderAttachments.clear();
    meterSwitch.attachment.reset();
    compOut.attachment.reset();
    for (auto* c : getChildren())
        c->setLookAndFeel (nullptr);
}

void CompPanel::setupKnob (juce::Slider& s, const juce::String& paramID)
{
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    s.setRotaryParameters (startAngle, endAngle, true);
    s.setLookAndFeel (&lookAndFeel);
    s.getProperties().set ("garianAccent", false);   // DRIVE keeps the single red "character" pointer
    s.getProperties().set ("garianNoTicks", true);   // the scale is painted by the panel
    s.setPopupDisplayEnabled (true, false, this);
    s.setMouseDragSensitivity (280);
    s.setVelocityBasedMode (false);
    s.onValueChange = [this] { repaint(); };         // value readouts under the knobs
    addAndMakeVisible (s);

    sliderAttachments.push_back (std::make_unique<SliderAttachment> (apvts, paramID, s));
    if (auto* p = apvts.getParameter (paramID))
        s.setDoubleClickReturnValue (true, (double) p->convertFrom0to1 (p->getDefaultValue()));
}

void CompPanel::setupToggle (Toggle& t, const juce::String& paramID, const juce::String& onText, const juce::String& offText)
{
    t.onLabel = onText;
    t.offLabel = offText;
    t.button.setLookAndFeel (&lookAndFeel);
    if (auto* p = apvts.getParameter (paramID))
        t.button.setTitle (p->getName (64));
    t.button.onStateChange = [this] { repaint(); };
    addAndMakeVisible (t.button);
    t.attachment = std::make_unique<ButtonAttachment> (apvts, paramID, t.button);
}

//==============================================================================
bool CompPanel::outputMode() const
{
    auto* v = apvts.getRawParameterValue (CompSection::IDs::meterMode);
    return v != nullptr && v->load() >= 0.5f;
}

float CompPanel::meterTarget()
{
    const float gr = section.takeGainReductionDb();
    const float ms = section.takeOutputMeanSquare();
    if (! outputMode())
        return -gr;   // LA-3A style: needle rests at 0 VU and falls with gain reduction
    const float dbfs = ms > 1.0e-12f ? 10.0f * std::log10 (ms) : -120.0f;
    return juce::jmax (vuMin - 6.0f, dbfs - vuRefDbfs);
}

void CompPanel::timerCallback()
{
    const float target = meterTarget();
    const float coef = 1.0f - std::exp (-1.0f / ((float) meterHz * vuTau));
    const float cur = juce::jlimit (vuMin - 6.0f, vuMax + 3.0f, vu.getReading());
    vu.setReading (cur + (target - cur) * coef, ! outputMode());
}

//==============================================================================
void CompPanel::resized()
{
    const float W = (float) getWidth();
    plate = getLocalBounds().toFloat();
    header = plate.withHeight (26.0f);

    constexpr float knobW = 190.0f, switchW = 82.0f, captionY = 29.0f, captionH = 13.0f, knobY = 104.0f;
    const float vuX = knobW + switchW, vuW = W - 2.0f * (knobW + switchW);
    const float rightX = W - knobW;

    dividers = { knobW, rightX };

    gainCaption = { 0.0f, captionY, knobW, captionH };
    peakCaption = { rightX, captionY, knobW, captionH };
    placeKnob (gain, knobW * 0.5f, knobY, 30.0f);
    placeKnob (peak, rightX + knobW * 0.5f, knobY, 30.0f);
    gainValue = juce::Rectangle<float> (knobW, 13.0f).withCentre ({ knobW * 0.5f, 170.0f });
    peakValue = juce::Rectangle<float> (knobW, 13.0f).withCentre ({ rightX + knobW * 0.5f, 170.0f });

    // VU meter in the centre, its switches either side (meter mode left, comp IN/OUT right)
    vu.setBounds (juce::Rectangle<float> (vuX + 8.0f, 38.0f, vuW - 16.0f, plate.getHeight() - 50.0f).toNearestInt());

    const float mx = knobW + switchW * 0.5f, bx = rightX - switchW * 0.5f;
    meterCaption = juce::Rectangle<float> (switchW, captionH).withCentre ({ mx, 64.0f });
    compCaption  = juce::Rectangle<float> (switchW, captionH).withCentre ({ bx, 64.0f });
    placeToggle (meterSwitch.button, mx, 118.0f);
    placeToggle (compOut.button, bx, 118.0f);
    compLamp = { bx, 164.0f };
}

void CompPanel::paintScale (juce::Graphics& g, const juce::Slider& s, const juce::StringArray& labels) const
{
    const auto c = s.getBounds().toFloat().getCentre();
    const float r = (float) s.getWidth() * 0.5f;
    const int n = labels.size();
    constexpr int minorPerMajor = 2;
    const int ticks = (n - 1) * minorPerMajor + 1;

    for (int i = 0; i < ticks; ++i)
    {
        const bool major = i % minorPerMajor == 0;
        Garian::drawTick (g, c, angleFor (i, ticks), r + 3.0f, r + (major ? 8.5f : 6.0f), major ? 1.3f : 1.0f,
                          major ? patina : patina.withAlpha (0.6f));
    }
    for (int i = 0; i < n; ++i)
    {
        const float a = angleFor (i, n);
        const auto p = c.getPointOnCircumference (r + 16.0f + 4.0f * std::abs (std::sin (a)), a);
        legend (g, labels[i], juce::Rectangle<float> (28.0f, 10.0f).withCentre (p), 9.0f);
    }
}

void CompPanel::paintToggleLabels (juce::Graphics& g, const Toggle& t) const
{
    const auto b = t.button.getBounds().toFloat();
    const bool on = t.button.getToggleState();
    legend (g, t.onLabel,  juce::Rectangle<float> (60.0f, 11.0f).withCentre ({ b.getCentreX(), b.getY() - 5.0f }), 9.5f,
            on ? tapeCream : patina, juce::Justification::centred, 0.14f, true);
    legend (g, t.offLabel, juce::Rectangle<float> (60.0f, 11.0f).withCentre ({ b.getCentreX(), b.getBottom() + 5.0f }), 9.5f,
            on ? patina : tapeCream, juce::Justification::centred, 0.14f, true);
}

void CompPanel::paint (juce::Graphics& g)
{
    g.setColour (panel.withAlpha (0.55f));
    g.fillRect (plate);
    g.setColour (border);
    g.drawRect (plate.reduced (0.5f), 1.0f);

    g.setColour (divider.withAlpha (0.7f));
    g.drawHorizontalLine ((int) header.getBottom(), plate.getX() + 10.0f, plate.getRight() - 10.0f);
    legend (g, "OPTO COMPRESSOR", header.withTrimmedLeft (12.0f), 10.5f, patina, juce::Justification::centredLeft, 0.22f, true);
    legend (g, juce::String (juce::CharPointer_UTF8 ("T4 OPTICAL CELL  \xc2\xb7  PROGRAM-DEPENDENT  \xc2\xb7  LA-3A VOICING")),
            header.withTrimmedRight (12.0f), 9.5f, patina.withAlpha (0.7f), juce::Justification::centredRight, 0.18f, true);

    g.setColour (divider);
    for (auto x : dividers)
        g.drawVerticalLine ((int) x, header.getBottom() + 8.0f, plate.getBottom() - 10.0f);

    const auto caption = [&g] (const juce::String& t, juce::Rectangle<float> r)
    {
        legend (g, t, r, 10.0f, patina, juce::Justification::centred, 0.18f, true);
    };
    caption ("GAIN  dB", gainCaption);
    caption ("PEAK REDUCTION", peakCaption);
    caption ("METER", meterCaption);
    caption ("COMP", compCaption);

    static const juce::StringArray gainScale { "-12", "-6", "0", "+6", "+12", "+18", "+24" };
    static const juce::StringArray peakScale { "0", "2", "4", "6", "8", "10" };
    paintScale (g, gain, gainScale);
    paintScale (g, peak, peakScale);

    // Values in Tape Cream under the knobs
    const auto gv = std::abs (gain.getValue()) < 0.05 ? 0.0 : gain.getValue();
    legend (g, (gv >= 0.05 ? "+" : "") + juce::String (gv, 1) + " dB", gainValue, 10.5f, tapeCream);
    legend (g, juce::String (peak.getValue(), 1), peakValue, 10.5f, tapeCream);

    paintToggleLabels (g, meterSwitch);
    paintToggleLabels (g, compOut);

    // COMP IN lamp: the red "active" indicator of this module
    auto* v = apvts.getRawParameterValue (CompSection::IDs::bypass);
    const bool compIn = v == nullptr || v->load() < 0.5f;
    Garian::drawLamp (g, juce::Rectangle<float> (11.0f, 11.0f).withCentre (compLamp), compIn);
}
