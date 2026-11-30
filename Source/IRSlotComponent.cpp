#include "IRSlotComponent.h"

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

    // Mix knob (0..100 %)
    mixSlider.setRange (0.0, 100.0, 0.1);
    mixSlider.setTextValueSuffix (" %");
    mixSlider.setDoubleClickReturnValue (true, 100.0);
    mixSlider.setTextBoxStyle (juce::Slider::TextBoxBelow, false, 70, 16);
    mixSlider.onValueChange = [this] { irSection.setMix (slot, (float) mixSlider.getValue() / 100.0f); };
    addAndMakeVisible (mixSlider);

    for (auto* l : { &gainLabel, &mixLabel })
    {
        l->setJustificationType (juce::Justification::centred);
        l->setColour (juce::Label::textColourId, RackColours::accent);
        addAndMakeVisible (*l);
    }
    gainLabel.setText ("GAIN", juce::dontSendNotification);
    mixLabel.setText ("MIX", juce::dontSendNotification);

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
    mixSlider.setValue (irSection.getMix (slot) * 100.0, juce::dontSendNotification);

    const bool bypassed = irSection.isBypassed (slot);
    bypassButton.setToggleState (bypassed, juce::dontSendNotification);
    led.setOn (! bypassed && irSection.hasIR (slot));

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

    const auto flags = juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles;

    juce::Component::SafePointer<IRSlotComponent> safeThis (this);
    fileChooser->launchAsync (flags, [safeThis] (const juce::FileChooser& fc)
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
    loadButton.setBounds (topRow.removeFromLeft (90));
    bypassButton.setBounds (topRow.removeFromRight (80));
    topRow.removeFromRight (6);
    led.setBounds (topRow.removeFromRight (14).withSizeKeepingCentre (14, 14));

    area.removeFromTop (6);
    fileLabel.setBounds (area.removeFromTop (22));
    area.removeFromTop (4);

    auto knobs = area;
    auto left  = knobs.removeFromLeft (knobs.getWidth() / 2);
    auto right = knobs;

    gainLabel.setBounds (left.removeFromTop (16));
    gainSlider.setBounds (left);
    mixLabel.setBounds (right.removeFromTop (16));
    mixSlider.setBounds (right);
}
