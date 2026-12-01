#include "RackLookAndFeel.h"
#if IMPULSERACK_LITE
 #include "GarianTheme.h"
#endif

//==============================================================================
RackLookAndFeel::RackLookAndFeel()
{
    using namespace RackColours;

    // Windows / backgrounds
    setColour (juce::ResizableWindow::backgroundColourId, background);
    setColour (juce::DocumentWindow::backgroundColourId,  background);

    // Labels
    setColour (juce::Label::textColourId,       text);
    setColour (juce::Label::backgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Label::outlineColourId,    juce::Colours::transparentBlack);

    // Buttons
    setColour (juce::TextButton::buttonColourId,   juce::Colour (0xff2e2e2e));
    setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff4a3410));
    setColour (juce::TextButton::textColourOffId,  text);
    setColour (juce::TextButton::textColourOnId,   ledOn);

    // Sliders
    setColour (juce::Slider::rotarySliderFillColourId,    accent);
    setColour (juce::Slider::rotarySliderOutlineColourId, border);
    setColour (juce::Slider::thumbColourId,               accent);
    setColour (juce::Slider::textBoxTextColourId,         text);
    setColour (juce::Slider::textBoxBackgroundColourId,   juce::Colour (0xff111111));
    setColour (juce::Slider::textBoxOutlineColourId,      border);
    setColour (juce::Slider::textBoxHighlightColourId,    accent.withAlpha (0.4f));

    // Group panels
    setColour (juce::GroupComponent::outlineColourId, border);
    setColour (juce::GroupComponent::textColourId,    accent);

    // Popup menus
    setColour (juce::PopupMenu::backgroundColourId,            panel);
    setColour (juce::PopupMenu::textColourId,                  text);
    setColour (juce::PopupMenu::headerTextColourId,            accent);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, accent.withAlpha (0.35f));
    setColour (juce::PopupMenu::highlightedTextColourId,       juce::Colours::white);

    // Combo boxes
    setColour (juce::ComboBox::backgroundColourId, juce::Colour (0xff141414));
    setColour (juce::ComboBox::textColourId,       text);
    setColour (juce::ComboBox::outlineColourId,    border);
    setColour (juce::ComboBox::arrowColourId,      accent);

    // Scrollbars (used by the Viewport around the VST slots)
    setColour (juce::ScrollBar::thumbColourId,      border.brighter (0.3f));
    setColour (juce::ScrollBar::trackColourId,      background);

    // Text editors (slider text boxes while editing)
    setColour (juce::TextEditor::backgroundColourId,     juce::Colour (0xff111111));
    setColour (juce::TextEditor::textColourId,           text);
    setColour (juce::TextEditor::highlightColourId,      accent.withAlpha (0.4f));
    setColour (juce::TextEditor::outlineColourId,        border);
    setColour (juce::TextEditor::focusedOutlineColourId, accent);
    setColour (juce::CaretComponent::caretColourId,      accent);
}

//==============================================================================
juce::Font RackLookAndFeel::getMonoFont (float height, int styleFlags)
{
    // Look up "Courier New" once; fall back to the platform's default monospace face.
    static const juce::String faceName = []
    {
        if (juce::Font::findAllTypefaceNames().contains ("Courier New"))
            return juce::String ("Courier New");

        return juce::Font::getDefaultMonospacedFontName();
    }();

    return juce::Font (juce::FontOptions (faceName, height, styleFlags));
}

juce::Font RackLookAndFeel::getLabelFont (juce::Label& label)
{
    return getMonoFont (juce::jlimit (10.0f, 16.0f, (float) label.getHeight() * 0.7f));
}

juce::Font RackLookAndFeel::getTextButtonFont (juce::TextButton&, int buttonHeight)
{
    return getMonoFont (juce::jlimit (10.0f, 15.0f, (float) buttonHeight * 0.5f), juce::Font::bold);
}

juce::Font RackLookAndFeel::getPopupMenuFont()
{
    return getMonoFont (14.0f);
}

juce::Font RackLookAndFeel::getComboBoxFont (juce::ComboBox& box)
{
    return getMonoFont (juce::jlimit (10.0f, 15.0f, (float) box.getHeight() * 0.6f));
}

//==============================================================================
void RackLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                        float sliderPos, float rotaryStartAngle,
                                        float rotaryEndAngle, juce::Slider& slider)
{
    using namespace RackColours;

    const auto bounds  = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (4.0f);
    const auto radius  = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre  = bounds.getCentre();
    const auto toAngle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);
    const auto lineW   = juce::jmax (2.0f, juce::jmin (6.0f, radius * 0.16f));
    const auto arcR    = radius - lineW * 0.5f;

    // 1) Filled arc background (the full travel of the knob)
    juce::Path backgroundArc;
    backgroundArc.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f,
                                 rotaryStartAngle, rotaryEndAngle, true);
    g.setColour (border.darker (0.3f));
    g.strokePath (backgroundArc, juce::PathStrokeType (lineW, juce::PathStrokeType::curved,
                                                       juce::PathStrokeType::rounded));

    // 2) Value arc in amber
    if (slider.isEnabled() && sliderPos > 0.0f)
    {
        juce::Path valueArc;
        valueArc.addCentredArc (centre.x, centre.y, arcR, arcR, 0.0f,
                                rotaryStartAngle, toAngle, true);
        g.setColour (accent.withAlpha (0.85f));
        g.strokePath (valueArc, juce::PathStrokeType (lineW, juce::PathStrokeType::curved,
                                                      juce::PathStrokeType::rounded));
    }

    // 3) Brushed-metal cap
    const auto capR    = arcR - lineW * 1.3f;
    const auto capArea = juce::Rectangle<float> (capR * 2.0f, capR * 2.0f).withCentre (centre);

    // drop shadow
    g.setColour (juce::Colours::black.withAlpha (0.55f));
    g.fillEllipse (capArea.translated (1.5f, 2.0f));

    juce::ColourGradient metal (juce::Colour (0xffdcdcdc), capArea.getX(), capArea.getY(),
                                juce::Colour (0xff5e5e5e), capArea.getRight(), capArea.getBottom(), false);
    metal.addColour (0.5, juce::Colour (0xffa6a6a6));
    g.setGradientFill (metal);
    g.fillEllipse (capArea);

    // concentric "brushed" rings
    for (float r = capR * 0.15f; r < capR; r += 1.6f)
    {
        const bool light = ((int) (r * 0.625f) % 2) == 0;
        g.setColour (light ? juce::Colours::white.withAlpha (0.05f)
                           : juce::Colours::black.withAlpha (0.05f));
        g.drawEllipse (juce::Rectangle<float> (r * 2.0f, r * 2.0f).withCentre (centre), 0.8f);
    }

    // rim
    g.setColour (juce::Colours::black.withAlpha (0.7f));
    g.drawEllipse (capArea, 1.2f);

    // 4) Amber indicator line
    const auto p1 = centre.getPointOnCircumference (capR * 0.25f, toAngle);
    const auto p2 = centre.getPointOnCircumference (capR * 0.92f, toAngle);
    g.setColour (slider.isEnabled() ? accent : accent.withSaturation (0.0f));
    g.drawLine (juce::Line<float> (p1, p2), 2.6f);
}

//==============================================================================
void RackLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button,
                                            const juce::Colour& backgroundColour,
                                            bool isHighlighted, bool isDown)
{
    auto b = button.getLocalBounds().toFloat().reduced (0.5f);

    auto base = backgroundColour;
    if (isDown)             base = base.darker (0.25f);
    else if (isHighlighted) base = base.brighter (0.08f);

    if (! button.isEnabled())
        base = base.withMultipliedAlpha (0.5f);

    // body
    g.setGradientFill (juce::ColourGradient (base.brighter (0.12f), 0.0f, b.getY(),
                                             base.darker (0.18f),   0.0f, b.getBottom(), false));
    g.fillRoundedRectangle (b, 2.0f);

    // bevel: highlight on top-left, shadow on bottom-right (inverted when pressed)
    const auto light = juce::Colours::white.withAlpha (0.16f);
    const auto dark  = juce::Colours::black.withAlpha (0.60f);
    const auto tl    = isDown ? dark : light;
    const auto br    = isDown ? light : dark;

    g.setColour (tl);
    g.drawLine (b.getX() + 1.5f, b.getY() + 1.0f, b.getRight() - 1.5f, b.getY() + 1.0f, 1.0f);  // top
    g.drawLine (b.getX() + 1.0f, b.getY() + 1.5f, b.getX() + 1.0f, b.getBottom() - 1.5f, 1.0f); // left

    g.setColour (br);
    g.drawLine (b.getX() + 1.5f, b.getBottom() - 1.0f, b.getRight() - 1.5f, b.getBottom() - 1.0f, 1.0f); // bottom
    g.drawLine (b.getRight() - 1.0f, b.getY() + 1.5f, b.getRight() - 1.0f, b.getBottom() - 1.5f, 1.0f);  // right

    // outer edge
    g.setColour (juce::Colours::black.withAlpha (0.8f));
    g.drawRoundedRectangle (b, 2.0f, 1.0f);

    // a lit toggle gets a faint amber glow line along the bottom
    if (button.getToggleState())
    {
        g.setColour (RackColours::ledOn.withAlpha (0.45f));
        g.fillRect (b.reduced (4.0f, 0.0f).removeFromBottom (2.0f).translated (0.0f, -2.0f));
    }
}

//==============================================================================
void RackLookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool,
                                    int, int, int, int, juce::ComboBox& box)
{
    const auto b = juce::Rectangle<int> (0, 0, width, height).toFloat().reduced (0.5f);

    g.setColour (box.findColour (juce::ComboBox::backgroundColourId));
    g.fillRoundedRectangle (b, 2.0f);

    // inset bevel
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawLine (b.getX() + 1.0f, b.getY() + 1.0f, b.getRight() - 1.0f, b.getY() + 1.0f, 1.0f);
    g.setColour (box.findColour (juce::ComboBox::outlineColourId));
    g.drawRoundedRectangle (b, 2.0f, 1.0f);

    // arrow
    const auto arrowZone = juce::Rectangle<float> ((float) width - 20.0f, 0.0f, 14.0f, (float) height);
    juce::Path arrow;
    arrow.addTriangle (arrowZone.getCentreX() - 4.0f, arrowZone.getCentreY() - 2.0f,
                       arrowZone.getCentreX() + 4.0f, arrowZone.getCentreY() - 2.0f,
                       arrowZone.getCentreX(),        arrowZone.getCentreY() + 3.0f);
    g.setColour (box.findColour (juce::ComboBox::arrowColourId).withAlpha (box.isEnabled() ? 0.9f : 0.3f));
    g.fillPath (arrow);
}

//==============================================================================
void RackLookAndFeel::drawGroupComponentOutline (juce::Graphics& g, int width, int height,
                                                 const juce::String& text,
                                                 const juce::Justification&,
                                                 juce::GroupComponent& group)
{
    using namespace RackColours;

    const auto bounds = juce::Rectangle<float> (0.0f, 0.0f, (float) width, (float) height).reduced (0.5f);

    // Panel body with a subtle vertical gradient
    g.setGradientFill (juce::ColourGradient (panel.brighter (0.06f), 0.0f, bounds.getY(),
                                             panel.darker (0.12f),   0.0f, bounds.getBottom(), false));
    g.fillRoundedRectangle (bounds, 3.0f);

    // Horizontal "brushed" texture
    for (int yy = 2; yy < height - 2; yy += 2)
    {
        g.setColour ((yy / 2) % 2 == 0 ? juce::Colours::white.withAlpha (0.012f)
                                       : juce::Colours::black.withAlpha (0.025f));
        g.drawHorizontalLine (yy, 2.0f, (float) width - 2.0f);
    }

    // Title strip
    auto strip = bounds.reduced (1.0f).removeFromTop ((float) panelTitleHeight);
    g.setColour (juce::Colours::black.withAlpha (0.35f));
    g.fillRect (strip);
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.drawHorizontalLine ((int) strip.getBottom(), strip.getX(), strip.getRight());
    g.setColour (juce::Colours::white.withAlpha (0.05f));
    g.drawHorizontalLine ((int) strip.getBottom() + 1, strip.getX(), strip.getRight());

    // Title text: uppercase, letter-spaced, amber
    auto titleFont = getMonoFont (13.0f, juce::Font::bold);
    titleFont.setExtraKerningFactor (0.18f);
    g.setFont (titleFont);
    g.setColour (group.findColour (juce::GroupComponent::textColourId)
                      .withMultipliedAlpha (group.isEnabled() ? 1.0f : 0.5f));
    g.drawText (text.toUpperCase(), strip.reduced (22.0f, 0.0f).toNearestInt(),
                juce::Justification::centredLeft, true);

    // Outer border: dark line + inner highlight for a machined edge
    g.setColour (group.findColour (juce::GroupComponent::outlineColourId));
    g.drawRoundedRectangle (bounds, 3.0f, 1.0f);
    g.setColour (juce::Colours::white.withAlpha (0.04f));
    g.drawRoundedRectangle (bounds.reduced (1.0f), 3.0f, 1.0f);

    // Rack screws in all four corners
    drawRackScrews (g, group.getLocalBounds());
}

//==============================================================================
void RackLookAndFeel::drawScrew (juce::Graphics& g, float cx, float cy, float radius)
{
    const auto area = juce::Rectangle<float> (radius * 2.0f, radius * 2.0f).withCentre ({ cx, cy });

    // recess shadow
    g.setColour (juce::Colours::black.withAlpha (0.6f));
    g.fillEllipse (area.expanded (1.0f).translated (0.5f, 0.8f));

    // screw head
    juce::ColourGradient grad (juce::Colour (0xffbdbdbd), area.getX(), area.getY(),
                               juce::Colour (0xff4a4a4a), area.getRight(), area.getBottom(), false);
    g.setGradientFill (grad);
    g.fillEllipse (area);

    g.setColour (juce::Colours::black.withAlpha (0.8f));
    g.drawEllipse (area, 0.8f);

    // Phillips cross, slightly rotated so the screws look "real"
    const float s = radius * 0.6f;
    juce::Path cross;
    cross.addLineSegment ({ cx - s, cy - s * 0.35f, cx + s, cy + s * 0.35f }, 1.2f);
    cross.addLineSegment ({ cx - s * 0.35f, cy + s, cx + s * 0.35f, cy - s }, 1.2f);
    g.setColour (juce::Colour (0xff1e1e1e));
    g.fillPath (cross);
}

void RackLookAndFeel::drawRackScrews (juce::Graphics& g, juce::Rectangle<int> bounds)
{
    const auto b      = bounds.toFloat();
    const float r     = 4.0f;
    const float inset = 10.0f;

    drawScrew (g, b.getX() + inset,     b.getY() + inset,      r);
    drawScrew (g, b.getRight() - inset, b.getY() + inset,      r);
    drawScrew (g, b.getX() + inset,     b.getBottom() - inset, r);
    drawScrew (g, b.getRight() - inset, b.getBottom() - inset, r);
}

//==============================================================================
void RackLed::paint (juce::Graphics& g)
{
   #if IMPULSERACK_LITE
    const auto size = (float) juce::jmin (getWidth(), getHeight());
    Garian::drawLamp (g, juce::Rectangle<float> (size, size).withCentre (getLocalBounds().toFloat().getCentre())
                                                            .reduced (1.0f), on);
   #else
    using namespace RackColours;

    const auto size = (float) juce::jmin (getWidth(), getHeight());
    const auto area = juce::Rectangle<float> (size, size).withCentre (getLocalBounds().toFloat().getCentre())
                                                         .reduced (1.0f);

    // bezel
    g.setColour (juce::Colours::black);
    g.fillEllipse (area);

    const auto lens = area.reduced (1.5f);

    if (on)
    {
        // soft glow around the lens
        g.setColour (ledOn.withAlpha (0.25f));
        g.fillEllipse (lens.expanded (1.5f));

        juce::ColourGradient grad (ledOn.brighter (0.8f), lens.getCentreX(), lens.getCentreY() - lens.getHeight() * 0.2f,
                                   ledOn.darker (0.3f),   lens.getCentreX(), lens.getBottom(), true);
        g.setGradientFill (grad);
    }
    else
    {
        juce::ColourGradient grad (ledOff.brighter (0.4f), lens.getCentreX(), lens.getCentreY() - lens.getHeight() * 0.2f,
                                   ledOff.darker (0.4f),   lens.getCentreX(), lens.getBottom(), true);
        g.setGradientFill (grad);
    }

    g.fillEllipse (lens);

    // specular highlight
    g.setColour (juce::Colours::white.withAlpha (on ? 0.55f : 0.15f));
    g.fillEllipse (lens.getX() + lens.getWidth() * 0.25f, lens.getY() + lens.getHeight() * 0.15f,
                   lens.getWidth() * 0.3f, lens.getHeight() * 0.25f);
   #endif
}
