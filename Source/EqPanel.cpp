#include "EqPanel.h"
#include "RackLookAndFeel.h"

namespace
{
    namespace NeveColours
    {
        const juce::Colour plateTop    { 0xff7a8996 };
        const juce::Colour plateBottom { 0xff5f6d7a };
        const juce::Colour headerStrip { 0xff4a5662 };
        const juce::Colour engraving   { 0xfff4f4f0 };
        const juce::Colour maroon      { 0xff8e2026 };
        const juce::Colour knobGrey    { 0xff9a9ea2 };
        const juce::Colour lampRed     { 0xffff3b2f };
        const juce::Colour lampAmber   { 0xffffa21f };
    }

    constexpr float startAngle = juce::MathConstants<float>::pi * 1.25f;   // -135 deg (7 o'clock)
    constexpr float endAngle   = juce::MathConstants<float>::pi * 2.75f;   // +135 deg (5 o'clock)

    juce::Font panelFont (float height, bool bold = true)
    {
        return juce::Font (juce::FontOptions (height, bold ? juce::Font::bold : juce::Font::plain));
    }

    /** White "engraved" legend: dark offset shadow under bright paint fill. */
    void engrave (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, float height,
                  juce::Justification just = juce::Justification::centred, bool bold = true)
    {
        g.setFont (panelFont (height, bold));
        g.setColour (juce::Colours::black.withAlpha (0.45f));
        g.drawText (text, r.translated (0.0f, 1.0f), just, false);
        g.setColour (NeveColours::engraving);
        g.drawText (text, r, just, false);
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
}

//==============================================================================
NeveEqLookAndFeel::NeveEqLookAndFeel()
{
    setColour (juce::BubbleComponent::backgroundColourId, juce::Colour (0xf0202428));
    setColour (juce::BubbleComponent::outlineColourId, juce::Colour (0xff9aa6b0));
    setColour (juce::TooltipWindow::textColourId, NeveColours::engraving);
}

juce::Font NeveEqLookAndFeel::getSliderPopupFont (juce::Slider&) { return panelFont (12.0f); }
int NeveEqLookAndFeel::getSliderPopupPlacement (juce::Slider&)   { return juce::BubbleComponent::above; }

void NeveEqLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height, float sliderPos,
                                          float rotaryStart, float rotaryEnd, juce::Slider& slider)
{
    const bool red = slider.getProperties()["neveColour"].toString() == "red";
    const auto base = red ? NeveColours::maroon : NeveColours::knobGrey;

    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat();
    const float r = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f - 1.5f;
    const auto c = bounds.getCentre();
    const auto disc = [c] (float radius) { return juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre (c); };

    // Drop shadow on the faceplate
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillEllipse (disc (r).translated (1.2f, 2.0f));

    // Skirt: darker shade of the cap colour, lit from the top-left
    const auto skirt = base.darker (red ? 0.55f : 0.45f);
    g.setGradientFill (juce::ColourGradient (skirt.brighter (0.35f), c.x - r, c.y - r,
                                             skirt.darker (0.5f), c.x + r, c.y + r, false));
    g.fillEllipse (disc (r));

    // Fluted rim of the skirt
    g.setColour (juce::Colours::black.withAlpha (0.28f));
    for (int i = 0; i < 36; ++i)
    {
        const float a = juce::MathConstants<float>::twoPi * (float) i / 36.0f;
        g.drawLine ({ c.getPointOnCircumference (r * 0.80f, a), c.getPointOnCircumference (r * 0.98f, a) }, 1.0f);
    }
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.drawEllipse (disc (r), 1.0f);

    // Domed cap
    const float capR = r * 0.66f;
    g.setColour (juce::Colours::black.withAlpha (0.4f));
    g.fillEllipse (disc (capR).translated (0.0f, 1.2f));
    juce::ColourGradient cap (base.brighter (0.55f), c.x - capR * 0.45f, c.y - capR * 0.55f,
                              base.darker (0.45f), c.x + capR * 0.7f, c.y + capR * 0.9f, true);
    g.setGradientFill (cap);
    g.fillEllipse (disc (capR));
    g.setColour (juce::Colours::white.withAlpha (0.18f));
    g.fillEllipse (juce::Rectangle<float> (capR * 0.9f, capR * 0.55f).withCentre ({ c.x - capR * 0.18f, c.y - capR * 0.45f }));
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawEllipse (disc (capR), 0.8f);

    // White pointer line across cap and skirt
    const float angle = rotaryStart + sliderPos * (rotaryEnd - rotaryStart);
    const juce::Line<float> pointer (c.getPointOnCircumference (r * 0.22f, angle), c.getPointOnCircumference (r * 0.97f, angle));
    g.setColour (juce::Colours::black.withAlpha (0.5f));
    g.drawLine (pointer, 3.2f);
    g.setColour (NeveColours::engraving);
    g.drawLine (pointer, 2.0f);

    if (slider.isMouseOverOrDragging() && slider.isEnabled())
    {
        g.setColour (juce::Colours::white.withAlpha (0.08f));
        g.fillEllipse (disc (r));
    }
}

void NeveEqLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool highlighted, bool down)
{
    const auto b = button.getLocalBounds().toFloat();
    const auto c = b.getCentre();
    const bool on = button.getToggleState();

    // Hex nut / washer
    const float washer = juce::jmin (b.getWidth(), b.getHeight()) * 0.36f;
    juce::Path nut;
    nut.addPolygon (c, 6, washer, juce::MathConstants<float>::pi / 6.0f);
    g.setColour (juce::Colours::black.withAlpha (0.4f));
    g.fillPath (nut, juce::AffineTransform::translation (0.8f, 1.4f));
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xffeef1f3), c.x - washer, c.y - washer,
                                             juce::Colour (0xff6c7278), c.x + washer, c.y + washer, false));
    g.fillPath (nut);
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.strokePath (nut, juce::PathStrokeType (0.8f));
    g.setColour (juce::Colour (0xff1e2124));
    g.fillEllipse (juce::Rectangle<float> (washer * 0.9f, washer * 0.9f).withCentre (c));

    // Chrome bat-handle lever: up when ON, down when OFF
    const float dir = on ? -1.0f : 1.0f;
    const float len = b.getHeight() * 0.40f;
    const juce::Point<float> tip (c.x, c.y + dir * len);

    juce::Path lever;
    lever.startNewSubPath (c.x - 2.6f, c.y);
    lever.lineTo (tip.x - 1.8f, tip.y);
    lever.lineTo (tip.x + 1.8f, tip.y);
    lever.lineTo (c.x + 2.6f, c.y);
    lever.closeSubPath();
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillPath (lever, juce::AffineTransform::translation (1.2f, 1.2f));
    juce::ColourGradient chrome (juce::Colour (0xff6a7076), c.x - 3.0f, 0.0f,
                                 juce::Colour (0xff5a6066), c.x + 3.0f, 0.0f, false);
    chrome.addColour (0.35, juce::Colour (0xfff4f6f8));
    g.setGradientFill (chrome);
    g.fillPath (lever);
    g.setColour (juce::Colours::white.withAlpha (0.75f));
    g.drawLine (c.x - 0.6f, c.y, tip.x - 0.4f, tip.y, 1.0f);

    // Ball end
    const auto ball = juce::Rectangle<float> (8.0f, 8.0f).withCentre (tip);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillEllipse (ball.translated (0.8f, 1.2f));
    g.setGradientFill (juce::ColourGradient (juce::Colours::white, ball.getX() + 2.0f, ball.getY() + 2.0f,
                                             juce::Colour (0xff60666c), ball.getRight(), ball.getBottom(), true));
    g.fillEllipse (ball);

    if (highlighted || down)
    {
        g.setColour (juce::Colours::white.withAlpha (down ? 0.18f : 0.10f));
        g.fillEllipse (ball.expanded (3.0f));
    }
}

//==============================================================================
EqPanel::EqPanel (juce::AudioProcessorValueTreeState& state)
    : apvts (state)
{
    using IDs = EqSection::IDs;

    for (int b = 0; b < EqSection::numBands; ++b)
    {
        setupKnob (freq[b], IDs::freq (b), false, true);
        setupKnob (gain[b], IDs::gain (b), true, false);
        freqLabels[b] = EqSection::stepLabels (IDs::freq (b));
        setupToggle (bandOut[b], IDs::bypass (b), "OUT", "IN");
    }

    setupToggle (bandShape[0], IDs::lfShelf, "SHELF", "BELL");
    setupToggle (bandShape[1], IDs::lmfHiQ,  "HI-Q",  "NORM");
    setupToggle (bandShape[2], IDs::hmfHiQ,  "HI-Q",  "NORM");
    setupToggle (bandShape[3], IDs::hfShelf, "SHELF", "BELL");

    setupKnob (hpf, IDs::hpf, false, true);
    setupKnob (lpf, IDs::lpf, false, true);
    hpfLabels = EqSection::stepLabels (IDs::hpf);
    lpfLabels = EqSection::stepLabels (IDs::lpf);

    setupKnob (trim,  IDs::trim,  false, false);
    setupKnob (drive, IDs::drive, true,  false);
    setupToggle (analog, IDs::analog, "ON", "OFF");
    setupToggle (eqOut, IDs::bypassAll, "OUT", "IN");

    apvts.addParameterListener (IDs::bypassAll, this);
    apvts.addParameterListener (IDs::analog, this);
}

EqPanel::~EqPanel()
{
    apvts.removeParameterListener (EqSection::IDs::bypassAll, this);
    apvts.removeParameterListener (EqSection::IDs::analog, this);
    cancelPendingUpdate();

    // Attachments must go before their components; then detach the LookAndFeel.
    sliderAttachments.clear();
    for (auto* t : { &analog, &eqOut })
        t->attachment.reset();
    for (int b = 0; b < EqSection::numBands; ++b)
    {
        bandOut[b].attachment.reset();
        bandShape[b].attachment.reset();
    }
    for (auto* c : getChildren())
        c->setLookAndFeel (nullptr);
}

void EqPanel::setupKnob (juce::Slider& s, const juce::String& paramID, bool red, bool stepped)
{
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    s.setRotaryParameters (startAngle, endAngle, true);
    s.setLookAndFeel (&neveLookAndFeel);
    s.getProperties().set ("neveColour", red ? "red" : "grey");
    s.setPopupDisplayEnabled (true, false, this);
    s.setMouseDragSensitivity (stepped ? 160 : 250);
    s.setVelocityBasedMode (false);
    addAndMakeVisible (s);

    // The attachment sets range/interval from the parameter: choice parameters get
    // integer steps (detented selector), floats get their 0.1 dB step.
    sliderAttachments.push_back (std::make_unique<SliderAttachment> (apvts, paramID, s));

    if (auto* p = apvts.getParameter (paramID))
        s.setDoubleClickReturnValue (true, (double) p->convertFrom0to1 (p->getDefaultValue()));
}

void EqPanel::setupToggle (Toggle& t, const juce::String& paramID, const juce::String& onText, const juce::String& offText)
{
    t.onLabel = onText;
    t.offLabel = offText;
    t.button.setLookAndFeel (&neveLookAndFeel);
    if (auto* p = apvts.getParameter (paramID))
        t.button.setTitle (p->getName (64));   // accessibility / host-facing name
    addAndMakeVisible (t.button);
    t.attachment = std::make_unique<ButtonAttachment> (apvts, paramID, t.button);
}

//==============================================================================
void EqPanel::resized()
{
    const float W = (float) getWidth(), H = (float) getHeight();
    plate = getLocalBounds().toFloat();
    header = plate.withHeight (26.0f);

    constexpr float filterW = 110.0f, outW = 190.0f;
    const float bandW = (W - filterW - outW) / (float) EqSection::numBands;
    const float outX = W - outW;
    constexpr float captionY = 29.0f, captionH = 13.0f;

    dividers.clear();
    dividers.push_back (filterW);
    for (int b = 1; b < EqSection::numBands; ++b)
        dividers.push_back (filterW + bandW * (float) b);
    dividers.push_back (outX);

    // HPF / LPF column
    const float fx = filterW * 0.5f;
    hpfCaption = { 0.0f, captionY, filterW, captionH };
    placeKnob (hpf, fx, 84.0f, 17.0f);
    lpfCaption = { 0.0f, 140.0f, filterW, captionH };
    placeKnob (lpf, fx, 192.0f, 17.0f);

    // Band columns: frequency selector, gain knob, shape + IN/OUT toggles
    for (int b = 0; b < EqSection::numBands; ++b)
    {
        const float x = filterW + bandW * (float) b, cx = x + bandW * 0.5f;
        bandCaption[b] = { x, captionY, bandW, captionH };
        placeKnob (freq[b], cx, 82.0f, 19.0f);
        placeKnob (gain[b], cx, 150.0f, 24.0f);
        placeToggle (bandShape[b].button, cx - 28.0f, 214.0f);
        placeToggle (bandOut[b].button,   cx + 28.0f, 214.0f);
    }

    // Output section: TRIM / DRIVE knobs, EQ IN/OUT and ANALOG toggles with lamps
    const float lx = outX + outW * 0.25f, rx = outX + outW * 0.75f;
    trimCaption  = { outX, captionY, outW * 0.5f, captionH };
    driveCaption = { outX + outW * 0.5f, captionY, outW * 0.5f, captionH };
    placeKnob (trim,  lx, 84.0f, 22.0f);
    placeKnob (drive, rx, 84.0f, 22.0f);

    eqCaption     = { outX, 138.0f, outW * 0.5f, captionH };
    analogCaption = { outX + outW * 0.5f, 138.0f, outW * 0.5f, captionH };
    placeToggle (eqOut.button,  lx, 188.0f);
    placeToggle (analog.button, rx, 188.0f);
    eqLamp     = { lx + 26.0f, 188.0f };
    analogLamp = { rx + 26.0f, 188.0f };

    juce::ignoreUnused (H);
}

//==============================================================================
void EqPanel::paintStepLabels (juce::Graphics& g, const juce::Slider& s, const juce::StringArray& labels) const
{
    const auto c = s.getBounds().toFloat().getCentre();
    const float r = (float) s.getWidth() * 0.5f;
    const int n = labels.size();

    for (int i = 0; i < n; ++i)
    {
        const float a = angleFor (i, n);
        g.setColour (NeveColours::engraving);
        g.fillEllipse (juce::Rectangle<float> (2.4f, 2.4f).withCentre (c.getPointOnCircumference (r + 3.5f, a)));
        const auto p = c.getPointOnCircumference (r + 13.0f + 3.0f * std::abs (std::sin (a)), a);   // wider text at the sides
        engrave (g, labels[i], juce::Rectangle<float> (30.0f, 10.0f).withCentre (p), 8.5f);
    }
}

void EqPanel::paintScale (juce::Graphics& g, const juce::Slider& s, const juce::StringArray& labels) const
{
    const auto c = s.getBounds().toFloat().getCentre();
    const float r = (float) s.getWidth() * 0.5f;
    const int n = labels.size();
    constexpr int minorPerMajor = 2;
    const int ticks = (n - 1) * minorPerMajor + 1;

    for (int i = 0; i < ticks; ++i)
    {
        const float a = angleFor (i, ticks);
        const bool major = i % minorPerMajor == 0;
        g.setColour (NeveColours::engraving.withAlpha (major ? 1.0f : 0.7f));
        g.drawLine ({ c.getPointOnCircumference (r + 2.0f, a), c.getPointOnCircumference (r + (major ? 6.0f : 4.0f), a) },
                    major ? 1.3f : 0.9f);
    }

    for (int i = 0; i < n; ++i)
    {
        const float a = angleFor (i, n);
        const auto p = c.getPointOnCircumference (r + 13.0f + 4.0f * std::abs (std::sin (a)), a);
        engrave (g, labels[i], juce::Rectangle<float> (26.0f, 10.0f).withCentre (p), 8.5f);
    }
}

void EqPanel::paintToggleLabels (juce::Graphics& g, const Toggle& t) const
{
    const auto b = t.button.getBounds().toFloat();
    engrave (g, t.onLabel,  juce::Rectangle<float> (54.0f, 11.0f).withCentre ({ b.getCentreX(), b.getY() - 5.0f }), 8.5f);
    engrave (g, t.offLabel, juce::Rectangle<float> (54.0f, 11.0f).withCentre ({ b.getCentreX(), b.getBottom() + 5.0f }), 8.5f);
}

void EqPanel::paintLamp (juce::Graphics& g, juce::Point<float> c, juce::Colour colour, bool lit) const
{
    const auto lens = juce::Rectangle<float> (10.0f, 10.0f).withCentre (c);
    g.setColour (juce::Colour (0xff1c1f22));
    g.fillEllipse (lens.expanded (2.5f));
    g.setColour (juce::Colours::white.withAlpha (0.25f));
    g.drawEllipse (lens.expanded (2.5f), 0.8f);

    if (lit)
    {
        g.setColour (colour.withAlpha (0.3f));
        g.fillEllipse (lens.expanded (5.0f));
    }
    const auto body = lit ? colour : colour.darker (2.2f);
    g.setGradientFill (juce::ColourGradient (body.brighter (lit ? 0.6f : 0.2f), c.x - 2.0f, c.y - 3.0f,
                                             body.darker (0.4f), c.x + 3.0f, c.y + 4.0f, true));
    g.fillEllipse (lens);
    g.setColour (juce::Colours::white.withAlpha (lit ? 0.6f : 0.2f));
    g.fillEllipse (juce::Rectangle<float> (3.0f, 2.2f).withCentre ({ c.x - 1.6f, c.y - 2.2f }));
}

void EqPanel::paint (juce::Graphics& g)
{
    // Blue-grey faceplate
    g.setGradientFill (juce::ColourGradient (NeveColours::plateTop, 0.0f, plate.getY(),
                                             NeveColours::plateBottom, 0.0f, plate.getBottom(), false));
    g.fillRoundedRectangle (plate, 3.0f);

    // Fine brushed texture
    for (float y = plate.getY() + 2.0f; y < plate.getBottom() - 2.0f; y += 2.0f)
    {
        g.setColour (((int) y / 2) % 2 == 0 ? juce::Colours::white.withAlpha (0.018f) : juce::Colours::black.withAlpha (0.02f));
        g.drawHorizontalLine ((int) y, plate.getX() + 2.0f, plate.getRight() - 2.0f);
    }

    // Header strip
    g.setColour (NeveColours::headerStrip);
    g.fillRoundedRectangle (header.reduced (1.0f), 3.0f);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.drawHorizontalLine ((int) header.getBottom(), plate.getX() + 1.0f, plate.getRight() - 1.0f);
    g.setColour (juce::Colours::white.withAlpha (0.12f));
    g.drawHorizontalLine ((int) header.getBottom() + 1, plate.getX() + 1.0f, plate.getRight() - 1.0f);

    engrave (g, "EQ", header.withTrimmedLeft (26.0f).withWidth (40.0f), 17.0f, juce::Justification::centredLeft);
    engrave (g, "4-BAND CONSOLE EQUALISER", header.withTrimmedLeft (62.0f).withWidth (300.0f), 9.5f,
             juce::Justification::centredLeft);
    engrave (g, "CLASS-A STYLE  /  1081 VOICING", header.withTrimmedRight (26.0f), 9.5f,
             juce::Justification::centredRight);

    // Panel border and screws
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawRoundedRectangle (plate.reduced (0.5f), 3.0f, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (0.15f));
    g.drawRoundedRectangle (plate.reduced (1.5f), 3.0f, 1.0f);
    RackLookAndFeel::drawScrew (g, plate.getX() + 12.0f,     header.getCentreY(),   5.0f);
    RackLookAndFeel::drawScrew (g, plate.getRight() - 12.0f, header.getCentreY(),   5.0f);
    RackLookAndFeel::drawScrew (g, plate.getX() + 12.0f,     plate.getBottom() - 12.0f, 5.0f);
    RackLookAndFeel::drawScrew (g, plate.getRight() - 12.0f, plate.getBottom() - 12.0f, 5.0f);

    // Engraved column dividers
    for (auto x : dividers)
    {
        g.setColour (juce::Colours::black.withAlpha (0.30f));
        g.drawVerticalLine ((int) x, header.getBottom() + 6.0f, plate.getBottom() - 8.0f);
        g.setColour (juce::Colours::white.withAlpha (0.14f));
        g.drawVerticalLine ((int) x + 1, header.getBottom() + 6.0f, plate.getBottom() - 8.0f);
    }

    // Captions
    engrave (g, "HPF  Hz", hpfCaption, 10.0f);
    engrave (g, "LPF  Hz", lpfCaption, 10.0f);
    for (int b = 0; b < EqSection::numBands; ++b)
        engrave (g, juce::String (EqSection::bandName (b)) + (b == 0 || b == 1 ? "  Hz" : "  kHz"), bandCaption[b], 10.0f);
    engrave (g, "TRIM  dB",  trimCaption,  10.0f);
    engrave (g, "DRIVE  dB", driveCaption, 10.0f);
    engrave (g, "EQ",        eqCaption,    10.0f);
    engrave (g, "ANALOG",    analogCaption, 10.0f);

    // Stepped selector legends and continuous scales
    paintStepLabels (g, hpf, hpfLabels);
    paintStepLabels (g, lpf, lpfLabels);
    static const juce::StringArray gainScale { "-18", "-12", "-6", "0", "+6", "+12", "+18" };
    static const juce::StringArray trimScale { "-24", "-12", "0", "+12", "+24" };
    static const juce::StringArray driveScale { "0", "6", "12", "18", "24" };
    for (int b = 0; b < EqSection::numBands; ++b)
    {
        // HMF/HF selectors are in kHz (caption), so drop the "k" suffix on their legends.
        auto labels = freqLabels[b];
        if (b >= 2)
            for (auto& l : labels)
                l = l.upToFirstOccurrenceOf ("k", false, false);
        paintStepLabels (g, freq[b], labels);
        paintScale (g, gain[b], gainScale);
        paintToggleLabels (g, bandShape[b]);
        paintToggleLabels (g, bandOut[b]);
    }
    paintScale (g, trim, trimScale);
    paintScale (g, drive, driveScale);
    paintToggleLabels (g, eqOut);
    paintToggleLabels (g, analog);

    const auto isOn = [this] (const juce::String& id)
    {
        auto* v = apvts.getRawParameterValue (id);
        return v != nullptr && v->load() > 0.5f;
    };
    paintLamp (g, eqLamp, NeveColours::lampRed, ! isOn (EqSection::IDs::bypassAll));
    paintLamp (g, analogLamp, NeveColours::lampAmber, isOn (EqSection::IDs::analog));
}
