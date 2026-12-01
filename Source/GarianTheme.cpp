#include "GarianTheme.h"
#include "GarianAssets.h"

namespace Garian
{
    namespace
    {
        juce::Typeface::Ptr load (const char* data, int size)
        {
            return juce::Typeface::createSystemTypefaceFor (data, (size_t) size);
        }

        const juce::Typeface::Ptr& michroma()   { static auto t = load (GarianAssets::MichromaRegular_ttf, GarianAssets::MichromaRegular_ttfSize); return t; }
        const juce::Typeface::Ptr& plexMedium() { static auto t = load (GarianAssets::IBMPlexMonoMedium_ttf, GarianAssets::IBMPlexMonoMedium_ttfSize); return t; }
        const juce::Typeface::Ptr& plexRegular(){ static auto t = load (GarianAssets::IBMPlexMonoRegular_ttf, GarianAssets::IBMPlexMonoRegular_ttfSize); return t; }
        const juce::Typeface::Ptr& dmSerif()    { static auto t = load (GarianAssets::DMSerifDisplayRegular_ttf, GarianAssets::DMSerifDisplayRegular_ttfSize); return t; }

        juce::Font make (const juce::Typeface::Ptr& t, float h, const char* fallback)
        {
            if (t != nullptr)
                return juce::Font (juce::FontOptions (t).withHeight (h));
            return juce::Font (juce::FontOptions (fallback, h, juce::Font::plain));
        }
    }

    juce::Font wordmark (float h) { return make (michroma(),   h, "Arial"); }
    juce::Font label (float h)    { return make (plexMedium(),  h, juce::Font::getDefaultMonospacedFontName().toRawUTF8()); }
    juce::Font value (float h)    { return make (plexRegular(), h, juce::Font::getDefaultMonospacedFontName().toRawUTF8()); }
    juce::Font serif (float h)    { return make (dmSerif(),     h, "Georgia"); }

    float trackedWidth (const juce::String& text, const juce::Font& f, float tracking)
    {
        // Kerning adds space after every glyph; the trailing one is not part of the visual width.
        return juce::GlyphArrangement::getStringWidth (f.withExtraKerningFactor (tracking), text)
               - tracking * f.getHeight();
    }

    void drawTracked (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, const juce::Font& f,
                      float tracking, juce::Justification just)
    {
        const auto tf = f.withExtraKerningFactor (tracking);
        g.setFont (tf);
        // Centred text: widen the box by the trailing gap so the ink is optically centred.
        if (just.testFlags (juce::Justification::horizontallyCentred))
            area = area.withTrimmedRight (-tracking * f.getHeight());
        g.drawText (text, area, just, false);
    }

    const juce::Image& logo()
    {
        // 600 dpi PNG of the lockup (vector-extracted from the brand guide). JUCE's SVG parser
        // mis-fills the "DIGITAL AUDIO" glyph outlines, so the raster is used, pre-reduced by
        // successive halving to ~2x the on-screen size for clean, alias-free edges.
        static const juce::Image img = []
        {
            auto im = juce::ImageFileFormat::loadFrom (GarianAssets::garian_horizontal_dark_png,
                                                       (size_t) GarianAssets::garian_horizontal_dark_pngSize);
            if (! im.isValid())
                return im;
            im = im.convertedToFormat (juce::Image::ARGB);
            while (im.getHeight() >= 2 * 96)
                im = im.rescaled (im.getWidth() / 2, im.getHeight() / 2, juce::Graphics::highResamplingQuality);
            return im;
        }();
        return img;
    }

    void drawTick (juce::Graphics& g, juce::Point<float> c, float angle, float r1, float r2, float thickness, juce::Colour colour)
    {
        juce::Path p;
        p.startNewSubPath (c.getPointOnCircumference (r1, angle));
        p.lineTo (c.getPointOnCircumference (r2, angle));
        g.setColour (colour);
        g.strokePath (p, juce::PathStrokeType (thickness, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    void drawKnob (juce::Graphics& g, juce::Rectangle<float> bounds, float pos, float a0, float a1,
                   bool accent, bool withTicks, bool hover)
    {
        const auto c = bounds.getCentre();
        const float R = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
        // With the tick ring the body takes ~70 % of the radius (guide: ticks r+3 .. r+8 outside the body).
        const float r = withTicks ? R * 0.70f : R - 1.0f;
        const auto disc = [c] (float rad) { return juce::Rectangle<float> (rad * 2.0f, rad * 2.0f).withCentre (c); };

        if (withTicks)
        {
            const float t1 = r + juce::jmax (2.5f, R * 0.08f), t2 = R - 1.0f;
            for (int i = 0; i < 11; ++i)
            {
                const bool end = i == 0 || i == 10;
                drawTick (g, c, a0 + (a1 - a0) * (float) i / 10.0f, end ? t1 - 1.5f : t1, t2,
                          juce::jmax (1.25f, R * 0.045f));
            }
        }

        // Black outer edge, near-black body with a soft top-left highlight
        g.setColour (juce::Colour (0xff050404));
        g.fillEllipse (disc (r));
        const float br = r - juce::jmax (1.5f, r * 0.06f);
        juce::ColourGradient body (juce::Colour (0xff3a3634), c.x - br * 0.45f, c.y - br * 0.55f,
                                   Colours::knobBody, c.x + br * 0.6f, c.y + br * 0.8f, true);
        g.setGradientFill (body);
        g.fillEllipse (disc (br));

        // Grey outer ring just inside the edge, faint inner ring at ~68 %
        g.setColour (juce::Colour (0xff6a605a));
        g.drawEllipse (disc (br - 0.6f), juce::jmax (0.8f, r * 0.03f));
        g.setColour (juce::Colour (0xff2f2a28));
        g.drawEllipse (disc (br * 0.70f), juce::jmax (0.7f, r * 0.025f));

        if (hover)
        {
            g.setColour (juce::Colours::white.withAlpha (0.05f));
            g.fillEllipse (disc (br));
        }

        // Pointer: Tape Cream, or Valve Glow on the single "character" control
        const float angle = a0 + pos * (a1 - a0);
        drawTick (g, c, angle, br * 0.42f, br * 0.88f, juce::jmax (2.0f, r * 0.10f),
                  accent ? Colours::valveGlow : Colours::tapeCream);
    }

    void drawLamp (juce::Graphics& g, juce::Rectangle<float> area, bool lit)
    {
        const auto lens = area.reduced (1.0f);
        g.setColour (juce::Colour (0xff0a0909));
        g.fillEllipse (lens);
        g.setColour (lit ? Colours::valveGlow : juce::Colour (0xff2b2523));
        g.fillEllipse (lens.reduced (1.5f));
        g.setColour (Colours::control);
        g.drawEllipse (lens, 0.8f);
    }
}

//==============================================================================
GarianLookAndFeel::GarianLookAndFeel()
{
    using namespace Garian::Colours;
    setColour (juce::ResizableWindow::backgroundColourId, studioBlack);
    setColour (juce::Label::textColourId, tapeCream);
    setColour (juce::TextButton::buttonColourId, well);
    setColour (juce::TextButton::buttonOnColourId, juce::Colour (0xff2a2422));
    setColour (juce::TextButton::textColourOffId, tapeCream);
    setColour (juce::TextButton::textColourOnId, tapeCream);
    setColour (juce::Slider::textBoxTextColourId, tapeCream);
    setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    setColour (juce::Slider::textBoxHighlightColourId, patina.withAlpha (0.4f));
    setColour (juce::TextEditor::backgroundColourId, well);
    setColour (juce::TextEditor::textColourId, tapeCream);
    setColour (juce::TextEditor::highlightColourId, patina.withAlpha (0.4f));
    setColour (juce::TextEditor::focusedOutlineColourId, control);
    setColour (juce::CaretComponent::caretColourId, tapeCream);
    setColour (juce::BubbleComponent::backgroundColourId, titleBar);
    setColour (juce::BubbleComponent::outlineColourId, control);
    setColour (juce::TooltipWindow::backgroundColourId, titleBar);
    setColour (juce::TooltipWindow::textColourId, tapeCream);
    setColour (juce::TooltipWindow::outlineColourId, control);
    setColour (juce::PopupMenu::backgroundColourId, titleBar);
    setColour (juce::PopupMenu::textColourId, tapeCream);
    setColour (juce::PopupMenu::highlightedBackgroundColourId, charcoal);
    setColour (juce::PopupMenu::highlightedTextColourId, tapeCream);
}

void GarianLookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int w, int h, float pos,
                                          float a0, float a1, juce::Slider& s)
{
    Garian::drawKnob (g, juce::Rectangle<int> (x, y, w, h).toFloat(), pos, a0, a1,
                      (bool) s.getProperties()["garianAccent"], ! (bool) s.getProperties()["garianNoTicks"],
                      s.isMouseOverOrDragging() && s.isEnabled());
}

void GarianLookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& b, const juce::Colour&,
                                              bool highlighted, bool down)
{
    using namespace Garian::Colours;
    const auto r = b.getLocalBounds().toFloat().reduced (0.5f);
    const bool on = b.getToggleState();
    g.setColour (down ? juce::Colour (0xff2e2826) : on ? juce::Colour (0xff27211f) : well);
    g.fillRect (r);
    g.setColour (on ? patina : highlighted ? juce::Colour (0xff5a514c) : control);
    g.drawRect (r, 1.0f);
}

void GarianLookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& b, bool, bool)
{
    using namespace Garian::Colours;
    const auto f = getTextButtonFont (b, b.getHeight());
    g.setColour ((b.getToggleState() || ! b.getClickingTogglesState() ? tapeCream : patina)
                     .withMultipliedAlpha (b.isEnabled() ? 1.0f : 0.5f));
    Garian::drawTracked (g, b.getButtonText().toUpperCase(), b.getLocalBounds().toFloat(), f, 0.14f,
                         juce::Justification::centred);
}

void GarianLookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& b, bool highlighted, bool down)
{
    // Flat vertical slide switch: Tape Cream thumb up = ON, down = OFF.
    using namespace Garian::Colours;
    const auto area = b.getLocalBounds().toFloat();
    const auto track = juce::Rectangle<float> (14.0f, juce::jmin (28.0f, area.getHeight() - 2.0f)).withCentre (area.getCentre());
    g.setColour (well);
    g.fillRoundedRectangle (track, 3.0f);
    g.setColour (highlighted || down ? juce::Colour (0xff5a514c) : control);
    g.drawRoundedRectangle (track, 3.0f, 1.0f);

    const auto thumb = juce::Rectangle<float> (track.getWidth() - 4.0f, track.getHeight() * 0.5f - 2.0f);
    const auto t = b.getToggleState() ? thumb.withPosition (track.getX() + 2.0f, track.getY() + 2.0f)
                                      : thumb.withPosition (track.getX() + 2.0f, track.getCentreY());
    g.setColour (tapeCream);
    g.fillRoundedRectangle (t, 2.0f);
    g.setColour (patina);
    g.drawHorizontalLine ((int) t.getCentreY(), t.getX() + 2.0f, t.getRight() - 2.0f);
}

void GarianLookAndFeel::drawGroupComponentOutline (juce::Graphics& g, int width, int height, const juce::String& text,
                                                   const juce::Justification&, juce::GroupComponent&)
{
    using namespace Garian::Colours;
    const auto r = juce::Rectangle<float> ((float) width, (float) height).reduced (0.5f);
    g.setColour (panel.withAlpha (0.55f));
    g.fillRect (r);
    g.setColour (border);
    g.drawRect (r, 1.0f);

    const auto strip = r.withHeight ((float) panelTitleHeight);
    g.setColour (divider.withAlpha (0.7f));
    g.drawHorizontalLine ((int) strip.getBottom(), r.getX() + 10.0f, r.getRight() - 10.0f);
    g.setColour (patina);
    Garian::drawTracked (g, text.toUpperCase(), strip.withTrimmedLeft (12.0f), Garian::label (10.5f), 0.22f,
                         juce::Justification::centredLeft);
}

void GarianLookAndFeel::drawLabel (juce::Graphics& g, juce::Label& l)
{
    g.fillAll (l.findColour (juce::Label::backgroundColourId));
    if (! l.isBeingEdited())
    {
        const auto f = getLabelFont (l);
        const float tracking = (float) (double) l.getProperties().getWithDefault ("garianTracking", 0.0);
        g.setColour (l.findColour (juce::Label::textColourId).withMultipliedAlpha (l.isEnabled() ? 1.0f : 0.5f));
        const auto area = l.getBorderSize().subtractedFrom (l.getLocalBounds()).toFloat();
        if (tracking > 0.0f)
            Garian::drawTracked (g, l.getText(), area, f, tracking, l.getJustificationType());
        else
        {
            g.setFont (f);
            g.drawFittedText (l.getText(), area.toNearestInt(), l.getJustificationType(),
                              juce::jmax (1, (int) ((float) area.getHeight() / f.getHeight())),
                              l.getMinimumHorizontalScale());
        }
    }
    g.setColour (l.findColour (juce::Label::outlineColourId));
    g.drawRect (l.getLocalBounds());
}

juce::Font GarianLookAndFeel::getLabelFont (juce::Label& l)
{
    if (dynamic_cast<juce::Slider*> (l.getParentComponent()) != nullptr)   // slider value boxes
        return Garian::value (12.5f);
    return l.getFont();
}

juce::Font GarianLookAndFeel::getTextButtonFont (juce::TextButton&, int h)
{
    return Garian::label (juce::jlimit (10.0f, 12.5f, (float) h * 0.46f));
}

juce::Font GarianLookAndFeel::getSliderPopupFont (juce::Slider&) { return Garian::value (12.5f); }
int GarianLookAndFeel::getSliderPopupPlacement (juce::Slider&)   { return juce::BubbleComponent::above; }
juce::Font GarianLookAndFeel::getPopupMenuFont()                 { return Garian::value (14.0f); }
