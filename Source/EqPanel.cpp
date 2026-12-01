#include "EqPanel.h"

namespace
{
    using namespace Garian::Colours;

    constexpr float startAngle = juce::MathConstants<float>::pi * 1.25f;   // -135 deg (7 o'clock)
    constexpr float endAngle   = juce::MathConstants<float>::pi * 2.75f;   // +135 deg (5 o'clock)

    /** Panel legend in IBM Plex Mono, Patina by default (guide: labels Patina, values Tape Cream). */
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
}

//==============================================================================
EqPanel::EqPanel (juce::AudioProcessorValueTreeState& state)
    : apvts (state)
{
    using IDs = EqSection::IDs;

    for (int b = 0; b < EqSection::numBands; ++b)
    {
        setupKnob (freq[b], IDs::freq (b), false, true);
        setupKnob (gain[b], IDs::gain (b), false, false);
        freqLabels[b] = EqSection::stepLabels (IDs::freq (b));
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
    setupToggle (eqOut, IDs::bypassAll, "OUT", "IN");

    apvts.addParameterListener (IDs::bypassAll, this);
}

EqPanel::~EqPanel()
{
    apvts.removeParameterListener (EqSection::IDs::bypassAll, this);
    cancelPendingUpdate();

    // Attachments must go before their components; then detach the LookAndFeel.
    sliderAttachments.clear();
    eqOut.attachment.reset();
    for (int b = 0; b < EqSection::numBands; ++b)
    {
        bandShape[b].attachment.reset();
    }
    for (auto* c : getChildren())
        c->setLookAndFeel (nullptr);
}

void EqPanel::setupKnob (juce::Slider& s, const juce::String& paramID, bool accent, bool stepped)
{
    s.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    s.setTextBoxStyle (juce::Slider::NoTextBox, true, 0, 0);
    s.setRotaryParameters (startAngle, endAngle, true);
    s.setLookAndFeel (&eqLookAndFeel);
    s.getProperties().set ("garianAccent", accent);     // Valve Glow pointer: DRIVE only
    s.getProperties().set ("garianNoTicks", true);      // scale / step legends are painted by the panel
    s.setPopupDisplayEnabled (true, false, this);
    s.setMouseDragSensitivity (stepped ? 160 : 250);
    s.setVelocityBasedMode (false);
    if (stepped)
        s.onValueChange = [this] { repaint(); };   // the selected step legend is highlighted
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
    t.button.setLookAndFeel (&eqLookAndFeel);
    if (auto* p = apvts.getParameter (paramID))
        t.button.setTitle (p->getName (64));   // accessibility / host-facing name
    t.button.onStateChange = [this] { repaint(); };   // active ON/OFF legend is highlighted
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
        placeToggle (bandShape[b].button, cx, 214.0f);
    }

    // Output section: TRIM / DRIVE knobs, EQ IN/OUT and ANALOG toggles with lamps
    const float lx = outX + outW * 0.25f, rx = outX + outW * 0.75f;
    trimCaption  = { outX, captionY, outW * 0.5f, captionH };
    driveCaption = { outX + outW * 0.5f, captionY, outW * 0.5f, captionH };
    placeKnob (trim,  lx, 84.0f, 22.0f);
    placeKnob (drive, rx, 84.0f, 22.0f);

    // Master EQ IN/OUT, centred under TRIM / DRIVE, with its red lamp beside it
    const float mx = outX + outW * 0.5f;
    eqCaption = { outX, 138.0f, outW, captionH };
    placeToggle (eqOut.button, mx, 188.0f);
    eqLamp = { mx + 26.0f, 188.0f };

    juce::ignoreUnused (H);
}

//==============================================================================
void EqPanel::paintStepLabels (juce::Graphics& g, const juce::Slider& s, const juce::StringArray& labels) const
{
    const auto c = s.getBounds().toFloat().getCentre();
    const float r = (float) s.getWidth() * 0.5f;
    const int n = labels.size();
    const int selected = juce::roundToInt (s.getValue() - s.getMinimum());

    for (int i = 0; i < n; ++i)
    {
        const float a = angleFor (i, n);
        const bool sel = i == selected;
        Garian::drawTick (g, c, a, r + 3.0f, r + 6.5f, 1.25f, sel ? tapeCream : patina);
        const auto p = c.getPointOnCircumference (r + 14.0f + 3.0f * std::abs (std::sin (a)), a);   // wider text at the sides
        legend (g, labels[i], juce::Rectangle<float> (32.0f, 10.0f).withCentre (p), 9.0f, sel ? tapeCream : patina);
    }
}

void EqPanel::paintScale (juce::Graphics& g, const juce::Slider& s, const juce::StringArray& labels) const
{
    const auto c = s.getBounds().toFloat().getCentre();
    const float r = (float) s.getWidth() * 0.5f;
    const int n = labels.size();
    constexpr int minorPerMajor = 2;
    const int ticks = (n - 1) * minorPerMajor + 1;

    // G-Dial tick ring: Patina, round caps, longer ticks at the majors
    for (int i = 0; i < ticks; ++i)
    {
        const bool major = i % minorPerMajor == 0;
        Garian::drawTick (g, c, angleFor (i, ticks), r + 3.0f, r + (major ? 8.0f : 5.5f), major ? 1.25f : 1.0f,
                          major ? patina : patina.withAlpha (0.6f));
    }

    for (int i = 0; i < n; ++i)
    {
        const float a = angleFor (i, n);
        const auto p = c.getPointOnCircumference (r + 15.0f + 4.0f * std::abs (std::sin (a)), a);
        legend (g, labels[i], juce::Rectangle<float> (28.0f, 10.0f).withCentre (p), 9.0f);
    }
}

void EqPanel::paintToggleLabels (juce::Graphics& g, const Toggle& t) const
{
    const auto b = t.button.getBounds().toFloat();
    const bool on = t.button.getToggleState();
    legend (g, t.onLabel,  juce::Rectangle<float> (56.0f, 11.0f).withCentre ({ b.getCentreX(), b.getY() - 5.0f }), 9.5f,
            on ? tapeCream : patina, juce::Justification::centred, 0.14f, true);
    legend (g, t.offLabel, juce::Rectangle<float> (56.0f, 11.0f).withCentre ({ b.getCentreX(), b.getBottom() + 5.0f }), 9.5f,
            on ? patina : tapeCream, juce::Justification::centred, 0.14f, true);
}

void EqPanel::paint (juce::Graphics& g)
{
    // Dark faceplate with a hairline border (no bevels, no screws: GARIAN flat style)
    g.setColour (panel.withAlpha (0.55f));
    g.fillRect (plate);
    g.setColour (border);
    g.drawRect (plate.reduced (0.5f), 1.0f);

    // Title strip
    g.setColour (divider.withAlpha (0.7f));
    g.drawHorizontalLine ((int) header.getBottom(), plate.getX() + 10.0f, plate.getRight() - 10.0f);
    legend (g, "CONSOLE EQ", header.withTrimmedLeft (12.0f), 10.5f, patina, juce::Justification::centredLeft, 0.22f, true);
    legend (g, juce::String (juce::CharPointer_UTF8 ("4-BAND  \xc2\xb7  CLASS-A STYLE  \xc2\xb7  1081 VOICING")), header.withTrimmedRight (12.0f), 9.5f,
            patina.withAlpha (0.7f), juce::Justification::centredRight, 0.18f, true);

    // Column dividers
    g.setColour (divider);
    for (auto x : dividers)
        g.drawVerticalLine ((int) x, header.getBottom() + 8.0f, plate.getBottom() - 10.0f);

    // Captions: name in Patina caps
    const auto caption = [&g] (const juce::String& t, juce::Rectangle<float> r)
    {
        legend (g, t, r, 10.0f, patina, juce::Justification::centred, 0.18f, true);
    };
    caption ("HPF  Hz", hpfCaption);
    caption ("LPF  Hz", lpfCaption);
    for (int b = 0; b < EqSection::numBands; ++b)
        caption (juce::String (EqSection::bandName (b)) + (b == 0 || b == 1 ? "  Hz" : "  kHz"), bandCaption[b]);
    caption ("TRIM  dB",  trimCaption);
    caption ("DRIVE  dB", driveCaption);
    caption ("EQ",        eqCaption);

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
    }
    paintScale (g, trim, trimScale);
    paintScale (g, drive, driveScale);
    paintToggleLabels (g, eqOut);

    // EQ IN lamp: the one red "active" indicator in this panel
    auto* v = apvts.getRawParameterValue (EqSection::IDs::bypassAll);
    const bool eqIn = v == nullptr || v->load() < 0.5f;
    Garian::drawLamp (g, juce::Rectangle<float> (11.0f, 11.0f).withCentre (eqLamp), eqIn);
}
