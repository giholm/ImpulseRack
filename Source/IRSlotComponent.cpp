#include "IRSlotComponent.h"
#if IMPULSERACK_LITE
 #include "GarianTheme.h"
#endif

IRSlotComponent::IRSlotComponent (int slotIndex, IRSection& section)
    : slot (slotIndex), irSection (section)
{
    group.setText (slot == 0 ? "IR A" : "IR B");
    addAndMakeVisible (group);

    // Load button -> async FileChooser
    loadButton.onClick = [this] { openFileChooser(); };
    addAndMakeVisible (loadButton);

    // Bypass toggle (lit = bypassed); LED shows "active"
    bypassButton.setClickingTogglesState (true);
    bypassButton.onClick = [this]
    {
        irSection.setBypassed (slot, bypassButton.getToggleState());
        refreshFromSection();
    };
    addAndMakeVisible (bypassButton);
    addAndMakeVisible (led);

    // PHASE toggle (manual polarity invert). The LED shows the effective polarity:
    // it is also lit when ALIGN has auto-flipped this IR.
    phaseButton.setClickingTogglesState (true);
    phaseButton.setTooltip ("Invert the polarity of this IR");
    phaseButton.onClick = [this]
    {
        irSection.setPhaseFlipped (slot, phaseButton.getToggleState());
        refreshFromSection();
    };
    addAndMakeVisible (phaseButton);
    addAndMakeVisible (phaseLed);

    fileLabel.setJustificationType (juce::Justification::centredLeft);
    fileLabel.setColour (juce::Label::backgroundColourId, juce::Colour (0xff111111));
    fileLabel.setColour (juce::Label::outlineColourId, RackColours::border);
    addAndMakeVisible (fileLabel);

    // Gain knob (dB)
    gainSlider.setRange (IRSection::minGainDb, IRSection::maxGainDb, 0.1);
    gainSlider.setTextValueSuffix (" dB");
    gainSlider.setDoubleClickReturnValue (true, 0.0);
    gainSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 16);
    gainSlider.onValueChange = [this] { irSection.setGainDb (slot, (float) gainSlider.getValue()); };
    addAndMakeVisible (gainSlider);

    gainLabel.setJustificationType (juce::Justification::centred);
    gainLabel.setColour (juce::Label::textColourId, RackColours::accent);
    gainLabel.setText ("GAIN", juce::dontSendNotification);
    addAndMakeVisible (gainLabel);

   #if IMPULSERACK_LITE
    // GARIAN style: Plex Mono labels, Patina captions, Tape Cream values, dark wells.
    fileLabel.setFont (Garian::value (12.5f));
    fileLabel.setColour (juce::Label::backgroundColourId, Garian::Colours::well);
    fileLabel.setColour (juce::Label::outlineColourId, Garian::Colours::control);
    fileLabel.setColour (juce::Label::textColourId, Garian::Colours::tapeCream);
    fileLabel.setBorderSize ({ 1, 8, 1, 8 });
    gainLabel.setFont (Garian::label (10.5f));
    gainLabel.setColour (juce::Label::textColourId, Garian::Colours::patina);
    gainLabel.getProperties().set ("garianTracking", 0.22);
    gainSlider.setColour (juce::Slider::textBoxOutlineColourId, Garian::Colours::control);
    gainSlider.setColour (juce::Slider::textBoxBackgroundColourId, Garian::Colours::well);
   #endif

    irSection.addChangeListener (this);
    refreshFromSection();
}

IRSlotComponent::~IRSlotComponent()
{
    irSection.removeChangeListener (this);
}

void IRSlotComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refreshFromSection();
}

void IRSlotComponent::refreshFromSection()
{
    gainSlider.setValue (irSection.getGainDb (slot), juce::dontSendNotification);

    const bool bypassed = irSection.isBypassed (slot);
    bypassButton.setToggleState (bypassed, juce::dontSendNotification);
    led.setOn (! bypassed && irSection.hasIR (slot));

    phaseButton.setToggleState (irSection.isPhaseFlipped (slot), juce::dontSendNotification);
    phaseLed.setOn (irSection.isEffectivelyFlipped (slot));
    phaseButton.setTooltip (irSection.isAutoFlipped (slot)
                                ? "Invert the polarity of this IR (ALIGN has already flipped it; this flips it back)"
                                : "Invert the polarity of this IR");

    const auto file = irSection.getIRFile (slot);
    fileLabel.setText (irSection.hasIR (slot) ? file.getFileName() : juce::String ("-- NO IR LOADED --"),
                       juce::dontSendNotification);
    fileLabel.setTooltip (file.getFullPathName());
}

void IRSlotComponent::openFileChooser()
{
    auto startDir = irSection.getIRFile (slot).getParentDirectory();
    if (! startDir.isDirectory())
        startDir = juce::File::getSpecialLocation (juce::File::userDocumentsDirectory);

    fileChooser = std::make_unique<juce::FileChooser> ("Select an impulse response", startDir,
                                                       "*.wav;*.aif;*.aiff;*.flac");

    const auto chooserFlags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;

    juce::Component::SafePointer<IRSlotComponent> safeThis (this);
    fileChooser->launchAsync (chooserFlags, [safeThis] (const juce::FileChooser& fc)
    {
        if (safeThis == nullptr)
            return;

        const auto file = fc.getResult();
        if (file.existsAsFile())
            safeThis->irSection.loadIR (safeThis->slot, file);   // background load inside Convolution

        safeThis->refreshFromSection();
    });
}

void IRSlotComponent::resized()
{
    group.setBounds (getLocalBounds());

    auto area = getLocalBounds().reduced (12, 8);
    area.removeFromTop (RackLookAndFeel::panelTitleHeight + 2);

    auto topRow = area.removeFromTop (26);
    loadButton.setBounds (topRow.removeFromLeft (80));
    topRow.removeFromLeft (6);
    phaseButton.setBounds (topRow.removeFromLeft (72));
    topRow.removeFromLeft (4);
    phaseLed.setBounds (topRow.removeFromLeft (14).withSizeKeepingCentre (14, 14));
    bypassButton.setBounds (topRow.removeFromRight (72));
    topRow.removeFromRight (6);
    led.setBounds (topRow.removeFromRight (14).withSizeKeepingCentre (14, 14));

    area.removeFromTop (6);
    fileLabel.setBounds (area.removeFromTop (22));
    area.removeFromTop (4);

    gainLabel.setBounds (area.removeFromTop (16));
    gainSlider.setBounds (area);
}
