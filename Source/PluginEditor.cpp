#include "PluginEditor.h"
#if ! IMPULSERACK_LITE
 #include "PluginLibraryMenu.h"
#endif

#if IMPULSERACK_LITE
namespace lite { constexpr int width = 800, height = 10 + 64 + 8 + 262 + 8 + EqPanel::preferredHeight + 10; }
#endif

ImpulseRackEditor::ImpulseRackEditor (ImpulseRackProcessor& p)
    : juce::AudioProcessorEditor (&p),
      rackProcessor (p),
      irSlotA (0, p.getIRSection()),
      irSlotB (1, p.getIRSection())
     #if IMPULSERACK_LITE
      , eqPanel (p.getAPVTS())
     #endif
{
    setLookAndFeel (&rackLookAndFeel);

    irPanel.setText ("Impulse Response Loader");
    addAndMakeVisible (irPanel);

    addAndMakeVisible (irSlotA);
    addAndMakeVisible (irSlotB);

   #if ! IMPULSERACK_LITE
    vstPanel.setText ("Plugin Chain  -  VST3 Host");
    addAndMakeVisible (vstPanel);

    // Plugin library toolbar: choose which folder(s) get scanned (never the whole system).
    libraryButton.setTooltip ("Choose VST3 folders, rescan, clear the plugin list");
    libraryButton.onClick = [this] { PluginLibraryMenu::show (rackProcessor.getVSTHost(), libraryButton); };
    selectFolderButton.setTooltip ("Pick your VST3 plug-in folder; only that folder is scanned");
    selectFolderButton.onClick = [this] { rackProcessor.getVSTHost().chooseScanFolder (false); };
    libraryStatus.setJustificationType (juce::Justification::centredLeft);
    libraryStatus.setFont (RackLookAndFeel::getMonoFont (12.0f));
    libraryStatus.setColour (juce::Label::backgroundColourId, juce::Colour (0xff111111));
    libraryStatus.setColour (juce::Label::outlineColourId, RackColours::border);
    libraryStatus.setMinimumHorizontalScale (0.6f);
    addAndMakeVisible (libraryButton);
    addAndMakeVisible (selectFolderButton);
    addAndMakeVisible (scanLed);
    addAndMakeVisible (libraryStatus);
    p.getVSTHost().addListener (this);
   #endif

    // BLEND knob: 0 = only IR A, 1 = only IR B (equal-power crossfade in IRSection)
    auto& ir = p.getIRSection();
    blendSlider.setRange (0.0, 1.0, 0.01);
    blendSlider.setDoubleClickReturnValue (true, 0.5);
    blendSlider.textFromValueFunction = [] (double v)
    {
        const int b = juce::roundToInt (v * 100.0);
        return "A" + juce::String (100 - b) + " / B" + juce::String (b);
    };
    blendSlider.valueFromTextFunction = [] (const juce::String& t)
    {
        // Accept a plain number (0..1, or 0..100 if > 1) or "A.. / B.." text.
        const auto bPart = t.fromLastOccurrenceOf ("B", false, true);
        const double v = (bPart.isNotEmpty() ? bPart : t).retainCharacters ("0123456789.").getDoubleValue();
        return juce::jlimit (0.0, 1.0, v > 1.0 ? v / 100.0 : v);
    };
    blendSlider.setValue (ir.getBlend(), juce::dontSendNotification);
    blendSlider.onValueChange = [this] { rackProcessor.getIRSection().setBlend ((float) blendSlider.getValue()); };
    blendSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 80, 16);   // after the formatters so the text uses them
    addAndMakeVisible (blendSlider);

    blendLabel.setText ("BLEND", juce::dontSendNotification);
    blendALabel.setText ("A", juce::dontSendNotification);
    blendBLabel.setText ("B", juce::dontSendNotification);
    for (auto* l : { &blendLabel, &blendALabel, &blendBLabel })
    {
        l->setJustificationType (juce::Justification::centred);
        l->setColour (juce::Label::textColourId, RackColours::accent);
        addAndMakeVisible (*l);
    }

   #if ! IMPULSERACK_LITE
    alignButton.setClickingTogglesState (true);
    alignButton.onClick = [this]
    {
        rackProcessor.getIRSection().setAlignEnabled (alignButton.getToggleState());
        refreshAlign();
    };
    addAndMakeVisible (alignButton);
    addAndMakeVisible (alignLed);
   #endif

    for (auto* l : { &alignStatus1, &alignStatus2 })
    {
        l->setJustificationType (juce::Justification::centred);
        l->setMinimumHorizontalScale (0.6f);
        addAndMakeVisible (*l);
    }

    ir.addChangeListener (this);
    refreshAlign();

   #if IMPULSERACK_LITE
    addAndMakeVisible (eqPanel);
    setSize (lite::width, lite::height);
   #else
    for (int i = 0; i < VSTHostSection::numSlots; ++i)
    {
        pluginSlots[(size_t) i] = std::make_unique<PluginSlotComponent> (i, p.getVSTHost());
        slotContainer.addAndMakeVisible (*pluginSlots[(size_t) i]);
    }

    slotViewport.setViewedComponent (&slotContainer, false);
    slotViewport.setScrollBarsShown (true, false);   // vertical only, shown when needed
    addAndMakeVisible (slotViewport);

    updateLibraryStatus();
    setSize (800, 770);
   #endif
}

ImpulseRackEditor::~ImpulseRackEditor()
{
    rackProcessor.getIRSection().removeChangeListener (this);
   #if ! IMPULSERACK_LITE
    rackProcessor.getVSTHost().removeListener (this);

    // Destroy slot components (and their plugin editor windows) before the LookAndFeel.
    slotViewport.setViewedComponent (nullptr, false);
    for (auto& s : pluginSlots)
        s.reset();
   #endif

    setLookAndFeel (nullptr);
}

//==============================================================================
#if ! IMPULSERACK_LITE
void ImpulseRackEditor::updateLibraryStatus()
{
    auto& host = rackProcessor.getVSTHost();
    const bool scanning = host.isScanning();

    libraryStatus.setText (PluginLibraryMenu::getSummary (host), juce::dontSendNotification);
    libraryStatus.setTooltip (host.getScanFolders().joinIntoString ("\n"));
    libraryStatus.setColour (juce::Label::textColourId, scanning ? RackColours::ledOn : RackColours::text);
    scanLed.setOn (scanning);
    selectFolderButton.setEnabled (! scanning);
}
#endif

//==============================================================================
void ImpulseRackEditor::changeListenerCallback (juce::ChangeBroadcaster*)
{
    blendSlider.setValue (rackProcessor.getIRSection().getBlend(), juce::dontSendNotification);
    refreshAlign();
}

void ImpulseRackEditor::refreshAlign()
{
    auto& ir = rackProcessor.getIRSection();
   #if ! IMPULSERACK_LITE
    const bool on = ir.isAlignEnabled();
    alignButton.setToggleState (on, juce::dontSendNotification);
    alignLed.setOn (on);
   #endif

    // Split e.g. "ALIGNED: B +0.42 ms, POLARITY FLIPPED" over two short lines.
    const auto status = ir.getAlignStatus();
    juce::String line1 = status, line2;
    if (status.contains (", "))
    {
        line1 = status.upToFirstOccurrenceOf (", ", false, false);
        line2 = status.fromFirstOccurrenceOf (", ", false, false);
    }
    else if (status.length() > 20 && status.contains (": "))
    {
        line1 = status.upToFirstOccurrenceOf (": ", true, false);
        line2 = status.fromFirstOccurrenceOf (": ", false, false);
    }

    const auto colour = status.startsWith ("ALIGNED") ? RackColours::ledOn : RackColours::text.withAlpha (0.7f);
    for (auto* l : { &alignStatus1, &alignStatus2 })
        l->setColour (juce::Label::textColourId, colour);

    alignStatus1.setText (line1.trim(), juce::dontSendNotification);
    alignStatus2.setText (line2.trim(), juce::dontSendNotification);
    alignStatus1.setTooltip (status);
}

//==============================================================================
void ImpulseRackEditor::paint (juce::Graphics& g)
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
    {
        // Two-tone "IMPULSERACK" wordmark: IMPULSE in accent, RACK in panel text colour.
       #if IMPULSERACK_LITE
        const juce::String part1 ("IMPULSE"), part2 ("RACK LITE");
       #else
        const juce::String part1 ("IMPULSE"), part2 ("RACK");
       #endif
        auto titleArea = headerArea.reduced (28, 0).withTrimmedBottom (14);
        const int w1 = juce::roundToInt (juce::GlyphArrangement::getStringWidth (titleFont, part1));

        g.setColour (RackColours::accent);
        g.drawText (part1, titleArea, juce::Justification::centredLeft, false);
        g.setColour (RackColours::text);
        g.drawText (part2, titleArea.withTrimmedLeft (w1), juce::Justification::centredLeft, false);
    }

    auto subFont = RackLookAndFeel::getMonoFont (11.0f);
    subFont.setExtraKerningFactor (0.2f);
    g.setFont (subFont);
    g.setColour (RackColours::text.withAlpha (0.7f));
   #if IMPULSERACK_LITE
    const char* subtitle = "DUAL IR LOADER  /  PHASE ALIGN  /  CONSOLE EQ";
   #else
    const char* subtitle = "DUAL IR LOADER  /  5-SLOT VST HOST";
   #endif
    g.drawText (subtitle, headerArea.reduced (30, 0).withTrimmedTop (34),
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

void ImpulseRackEditor::resized()
{
    auto area = getLocalBounds().reduced (10);

    headerArea = area.removeFromTop (64);
    area.removeFromTop (8);

    // IR panel with two slots side-by-side
    auto irArea = area.removeFromTop (262);
    irPanel.setBounds (irArea);
    auto irInner = irArea.reduced (14, 10);
    irInner.removeFromTop (RackLookAndFeel::panelTitleHeight);
    constexpr int blendW = 130, gap = 8;
    const int half = (irInner.getWidth() - blendW - 2 * gap) / 2;
    irSlotA.setBounds (irInner.removeFromLeft (half));
    irSlotB.setBounds (irInner.removeFromRight (half));
    irInner.reduce (gap, 0);

    // Centre column: "BLEND" title, knob, and A / B end labels under the knob's ends
    auto blendArea = irInner.reduced (0, 6);
    blendLabel.setBounds (blendArea.removeFromTop (18));

    // Bottom of the column: ALIGN [LED] toggle (full build only), then the two status lines
    alignStatus2.setBounds (blendArea.removeFromBottom (14));
    alignStatus1.setBounds (blendArea.removeFromBottom (14));
    blendArea.removeFromBottom (2);
   #if IMPULSERACK_LITE
    // No ALIGN switch: split its 28 px evenly above and below the BLEND knob so the knob
    // keeps its size and the column stays balanced.
    blendArea.removeFromTop (14);
    blendArea.removeFromBottom (14);
   #else
    auto alignRow = blendArea.removeFromBottom (22).withSizeKeepingCentre (14 + 6 + 72, 22);
    alignLed.setBounds (alignRow.removeFromLeft (14).withSizeKeepingCentre (14, 14));
    alignRow.removeFromLeft (6);
    alignButton.setBounds (alignRow);
   #endif
    blendArea.removeFromBottom (6);

    auto ends = blendArea.removeFromBottom (16);
    blendALabel.setBounds (ends.removeFromLeft (24));
    blendBLabel.setBounds (ends.removeFromRight (24));
    blendSlider.setBounds (blendArea);

   #if IMPULSERACK_LITE
    area.removeFromTop (8);
    eqPanel.setBounds (area.removeFromTop (EqPanel::preferredHeight));
   #else
    area.removeFromTop (8);

    // VST chain panel with a viewport holding the five slots
    vstPanel.setBounds (area);
    auto vstInner = area.reduced (14, 10);
    vstInner.removeFromTop (RackLookAndFeel::panelTitleHeight);

    auto toolbar = vstInner.removeFromTop (24);
    vstInner.removeFromTop (6);
    libraryButton.setBounds (toolbar.removeFromLeft (130));
    toolbar.removeFromLeft (6);
    selectFolderButton.setBounds (toolbar.removeFromLeft (160));
    toolbar.removeFromLeft (10);
    scanLed.setBounds (toolbar.removeFromLeft (14).withSizeKeepingCentre (14, 14));
    toolbar.removeFromLeft (6);
    libraryStatus.setBounds (toolbar);

    slotViewport.setBounds (vstInner);

    const int contentH = VSTHostSection::numSlots * (slotHeight + slotGap) - slotGap;
    const int scrollW  = contentH > vstInner.getHeight() ? slotViewport.getScrollBarThickness() : 0;
    slotContainer.setSize (vstInner.getWidth() - scrollW, contentH);

    for (int i = 0; i < VSTHostSection::numSlots; ++i)
        pluginSlots[(size_t) i]->setBounds (0, i * (slotHeight + slotGap), slotContainer.getWidth(), slotHeight);
   #endif
}
