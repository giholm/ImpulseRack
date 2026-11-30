#include "PluginSlotComponent.h"
#include "PluginLibraryMenu.h"
#include <map>

//==============================================================================
PluginSlotComponent::EditorWindow::EditorWindow (const juce::String& title,
                                                 juce::AudioProcessorEditor* editor,
                                                 std::function<void()> onCloseFn)
    : juce::DocumentWindow (title, RackColours::background,
                            juce::DocumentWindow::closeButton | juce::DocumentWindow::minimiseButton, true),
      onClose (std::move (onCloseFn))
{
    setUsingNativeTitleBar (true);
    setContentOwned (editor, true);          // window owns (and later deletes) the editor
    setResizable (editor->isResizable(), false);
    centreWithSize (getWidth(), getHeight());
    setVisible (true);
    toFront (true);
}

void PluginSlotComponent::EditorWindow::closeButtonPressed()
{
    if (onClose)
        onClose();
}

//==============================================================================
PluginSlotComponent::PluginSlotComponent (int slotIndex, VSTHostSection& host)
    : slot (slotIndex), vstHost (host)
{
    group.setText ("SLOT " + juce::String (slot + 1));
    addAndMakeVisible (group);

    nameLabel.setJustificationType (juce::Justification::centredLeft);
    nameLabel.setColour (juce::Label::backgroundColourId, juce::Colour (0xff111111));
    nameLabel.setColour (juce::Label::outlineColourId, RackColours::border);
    addAndMakeVisible (nameLabel);

    infoLabel.setJustificationType (juce::Justification::centredRight);
    infoLabel.setColour (juce::Label::textColourId, RackColours::accent.withAlpha (0.8f));
    infoLabel.setFont (RackLookAndFeel::getMonoFont (11.0f));
    addAndMakeVisible (infoLabel);

    loadButton.onClick = [this] { showLoadMenu(); };
    addAndMakeVisible (loadButton);

    bypassButton.setClickingTogglesState (true);
    bypassButton.onClick = [this]
    {
        vstHost.setBypassed (slot, bypassButton.getToggleState());
        refresh();
    };
    addAndMakeVisible (bypassButton);
    addAndMakeVisible (led);

    editButton.onClick = [this] { openEditor(); };
    addAndMakeVisible (editButton);

    removeButton.setButtonText (juce::String::fromUTF8 ("\xe2\x9c\x95"));   // ✕
    removeButton.setTooltip ("Remove plugin");
    removeButton.onClick = [this] { vstHost.unloadPlugin (slot); };
    addAndMakeVisible (removeButton);

    vstHost.addListener (this);
    refresh();
}

PluginSlotComponent::~PluginSlotComponent()
{
    vstHost.removeListener (this);
    closeEditor();   // the editor must die before the hosted instance does
}

//==============================================================================
void PluginSlotComponent::slotAboutToChange (int changedSlot)
{
    if (changedSlot == slot)
        closeEditor();
}

void PluginSlotComponent::slotChanged (int changedSlot)
{
    if (changedSlot == slot)
        refresh();
}

void PluginSlotComponent::scanStateChanged (bool)
{
    refresh();
}

void PluginSlotComponent::libraryChanged()
{
    refresh();
}

void PluginSlotComponent::refresh()
{
    auto* plugin = vstHost.getPlugin (slot);
    const bool bypassed = vstHost.isBypassed (slot);

    if (plugin != nullptr)
    {
        const auto desc = plugin->getPluginDescription();
        nameLabel.setText (desc.name.toUpperCase(), juce::dontSendNotification);
        infoLabel.setText (desc.pluginFormatName + " | " + desc.manufacturerName, juce::dontSendNotification);
    }
    else
    {
        nameLabel.setText (juce::String::fromUTF8 ("\xe2\x80\x94 EMPTY \xe2\x80\x94"), juce::dontSendNotification);
        infoLabel.setText ({}, juce::dontSendNotification);
    }

    if (vstHost.isScanning() && plugin == nullptr)
        infoLabel.setText ("SCANNING...", juce::dontSendNotification);

    bypassButton.setToggleState (bypassed, juce::dontSendNotification);
    led.setOn (plugin != nullptr && ! bypassed);
    editButton.setEnabled (plugin != nullptr);
    removeButton.setEnabled (plugin != nullptr);
}

//==============================================================================
void PluginSlotComponent::showLoadMenu()
{
    // static so the async lambda below can use them without capturing (MSVC C3493).
    // Library ids (1..49) come from PluginLibraryMenu; plugin ids start at 100.
    static constexpr int pluginBase = 100;

    const auto types = vstHost.getKnownPlugins().getTypes();

    juce::PopupMenu menu;
    menu.setLookAndFeel (&getLookAndFeel());
    menu.addSectionHeader ("SLOT " + juce::String (slot + 1));

    // Plugin library: quick access + the full library sub-menu.
    const bool scanning = vstHost.isScanning();
    menu.addItem (PluginLibraryMenu::selectFolderId, "Select VST3 folder...", ! scanning);

    juce::PopupMenu library;
    PluginLibraryMenu::addItems (library, vstHost);
    menu.addSubMenu ("Plugin library", library);
    menu.addSeparator();

    if (scanning)
        menu.addItem (pluginBase - 1, vstHost.getScanStatus(), false);

    if (types.isEmpty())
    {
        menu.addItem (pluginBase - 2, vstHost.getScanFolders().isEmpty()
                                          ? "(no plugins - select your VST3 folder first)"
                                          : "(no plugins found - rescan from Plugin library)", false);
    }
    else
    {
        // Group by manufacturer in sub-menus.
        std::map<juce::String, juce::PopupMenu> byVendor;
        for (int i = 0; i < types.size(); ++i)
        {
            const auto& d = types.getReference (i);
            const auto vendor = d.manufacturerName.isEmpty() ? juce::String ("Unknown") : d.manufacturerName;
            byVendor[vendor].addItem (pluginBase + i, d.name + "  [" + d.pluginFormatName + "]");
        }

        for (auto& [vendor, sub] : byVendor)
            menu.addSubMenu (vendor, sub);
    }

    juce::Component::SafePointer<PluginSlotComponent> safeThis (this);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&loadButton),
                        [safeThis, types] (int result)
    {
        if (safeThis == nullptr || result == 0)
            return;

        if (PluginLibraryMenu::handleResult (result, safeThis->vstHost))
            return;

        const int index = result - pluginBase;
        if (juce::isPositiveAndBelow (index, types.size()))
        {
            juce::String error;
            if (! safeThis->vstHost.loadPlugin (safeThis->slot, types.getReference (index), error))
                juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::WarningIcon,
                                                        "Could not load plugin",
                                                        types.getReference (index).name + "\n" + error);
        }
    });
}

//==============================================================================
void PluginSlotComponent::openEditor()
{
    auto* plugin = vstHost.getPlugin (slot);
    if (plugin == nullptr)
        return;

    if (editorWindow != nullptr)
    {
        editorWindow->toFront (true);
        return;
    }

    juce::AudioProcessorEditor* editor = plugin->hasEditor() ? plugin->createEditorAndMakeActive() : nullptr;
    if (editor == nullptr)
        editor = new juce::GenericAudioProcessorEditor (*plugin);

    juce::Component::SafePointer<PluginSlotComponent> safeThis (this);
    editorWindow = std::make_unique<EditorWindow> ("SLOT " + juce::String (slot + 1) + " - " + plugin->getName(),
                                                   editor,
                                                   [safeThis]
                                                   {
                                                       // Defer deletion out of the window's own callback.
                                                       juce::MessageManager::callAsync ([safeThis]
                                                       {
                                                           if (safeThis != nullptr)
                                                               safeThis->closeEditor();
                                                       });
                                                   });
}

void PluginSlotComponent::closeEditor()
{
    if (editorWindow != nullptr)
    {
        editorWindow->clearContentComponent();   // deletes the owned editor
        editorWindow.reset();
    }
}

//==============================================================================
void PluginSlotComponent::resized()
{
    group.setBounds (getLocalBounds());

    auto area = getLocalBounds().reduced (12, 6);
    area.removeFromTop (RackLookAndFeel::panelTitleHeight);
    auto row = area.withSizeKeepingCentre (area.getWidth() - 16, juce::jmin (28, area.getHeight()));

    led.setBounds (row.removeFromLeft (14).withSizeKeepingCentre (14, 14));
    row.removeFromLeft (6);
    bypassButton.setBounds (row.removeFromLeft (74));
    row.removeFromLeft (8);

    removeButton.setBounds (row.removeFromRight (30));
    row.removeFromRight (6);
    editButton.setBounds (row.removeFromRight (60));
    row.removeFromRight (6);
    loadButton.setBounds (row.removeFromRight (60));
    row.removeFromRight (8);

    infoLabel.setBounds (row.removeFromRight (juce::jmin (200, row.getWidth() / 3)));
    nameLabel.setBounds (row);
}
