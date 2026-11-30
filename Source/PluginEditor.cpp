#include "PluginEditor.h"

RackPluginEditor::RackPluginEditor (RackPluginProcessor& p)
    : juce::AudioProcessorEditor (&p),
      rackProcessor (p),
      irSlotA (0, p.getIRSection()),
      irSlotB (1, p.getIRSection())
{
    setLookAndFeel (&rackLookAndFeel);

    irPanel.setText ("Impulse Response Loader");
    vstPanel.setText ("Plugin Chain  -  VST3 Host");
    addAndMakeVisible (irPanel);
    addAndMakeVisible (vstPanel);

    addAndMakeVisible (irSlotA);
    addAndMakeVisible (irSlotB);

    for (int i = 0; i < VSTHostSection::numSlots; ++i)
    {
        pluginSlots[(size_t) i] = std::make_unique<PluginSlotComponent> (i, p.getVSTHost());
        slotContainer.addAndMakeVisible (*pluginSlots[(size_t) i]);
    }

    slotViewport.setViewedComponent (&slotContainer, false);
    slotViewport.setScrollBarsShown (true, false);   // vertical only, shown when needed
    addAndMakeVisible (slotViewport);

    setSize (800, 700);
}

RackPluginEditor::~RackPluginEditor()
{
    // Destroy slot components (and their plugin editor windows) before the LookAndFeel.
    slotViewport.setViewedComponent (nullptr, false);
    for (auto& s : pluginSlots)
        s.reset();

    setLookAndFeel (nullptr);
}

//==============================================================================
void RackPluginEditor::paint (juce::Graphics& g)
{
    const auto bounds = getLocalBounds();

    // Dark vertical gradient
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff232323), 0.0f, 0.0f,
                                             juce::Colour (0xff121212), 0.0f, (float) getHeight(), false));
    g.fillAll();

    // Subtle horizontal rack-line texture
    for (int y = 0; y < getHeight(); y += 3)
    {
        g.setColour (y % 6 == 0 ? juce::Colours::white.withAlpha (0.015f)
                                : juce::Colours::black.withAlpha (0.04f));
        g.drawHorizontalLine (y, 0.0f, (float) getWidth());
    }

    // Header faceplate
    auto header = headerArea.toFloat();
    g.setGradientFill (juce::ColourGradient (juce::Colour (0xff2c2c2c), 0.0f, header.getY(),
                                             juce::Colour (0xff1c1c1c), 0.0f, header.getBottom(), false));
    g.fillRoundedRectangle (header, 3.0f);
    g.setColour (RackColours::border);
    g.drawRoundedRectangle (header.reduced (0.5f), 3.0f, 1.0f);
    RackLookAndFeel::drawRackScrews (g, headerArea);

    auto titleFont = RackLookAndFeel::getMonoFont (30.0f, juce::Font::bold);
    titleFont.setExtraKerningFactor (0.25f);
    g.setFont (titleFont);
    g.setColour (RackColours::accent);
    g.drawText ("RACK PLUGIN", headerArea.reduced (28, 0).withTrimmedBottom (14),
                juce::Justification::centredLeft, false);

    auto subFont = RackLookAndFeel::getMonoFont (11.0f);
    subFont.setExtraKerningFactor (0.2f);
    g.setFont (subFont);
    g.setColour (RackColours::text.withAlpha (0.7f));
    g.drawText ("DUAL IR LOADER  /  5-SLOT VST HOST", headerArea.reduced (30, 0).withTrimmedTop (34),
                juce::Justification::centredLeft, false);

    // Power LED in the header
    const auto led = juce::Rectangle<float> (12.0f, 12.0f).withCentre ({ header.getRight() - 40.0f, header.getCentreY() });
    g.setColour (RackColours::ledOn.withAlpha (0.25f));
    g.fillEllipse (led.expanded (3.0f));
    g.setColour (RackColours::ledOn);
    g.fillEllipse (led);
    g.setFont (RackLookAndFeel::getMonoFont (10.0f));
    g.setColour (RackColours::text.withAlpha (0.6f));
    g.drawText ("PWR", led.withWidth (40.0f).translated (-50.0f, 0.0f).toNearestInt(),
                juce::Justification::centredRight, false);

    juce::ignoreUnused (bounds);
}

void RackPluginEditor::resized()
{
    auto area = getLocalBounds().reduced (10);

    headerArea = area.removeFromTop (64);
    area.removeFromTop (8);

    // IR panel with two slots side-by-side
    auto irArea = area.removeFromTop (232);
    irPanel.setBounds (irArea);
    auto irInner = irArea.reduced (14, 10);
    irInner.removeFromTop (RackLookAndFeel::panelTitleHeight);
    const int half = (irInner.getWidth() - 10) / 2;
    irSlotA.setBounds (irInner.removeFromLeft (half));
    irInner.removeFromLeft (10);
    irSlotB.setBounds (irInner);

    area.removeFromTop (8);

    // VST chain panel with a viewport holding the five slots
    vstPanel.setBounds (area);
    auto vstInner = area.reduced (14, 10);
    vstInner.removeFromTop (RackLookAndFeel::panelTitleHeight);
    slotViewport.setBounds (vstInner);

    const int contentH = VSTHostSection::numSlots * (slotHeight + slotGap) - slotGap;
    const int scrollW  = contentH > vstInner.getHeight() ? slotViewport.getScrollBarThickness() : 0;
    slotContainer.setSize (vstInner.getWidth() - scrollW, contentH);

    for (int i = 0; i < VSTHostSection::numSlots; ++i)
        pluginSlots[(size_t) i]->setBounds (0, i * (slotHeight + slotGap), slotContainer.getWidth(), slotHeight);
}
