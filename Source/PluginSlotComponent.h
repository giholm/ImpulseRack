#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include "VSTHostSection.h"
#include "RackLookAndFeel.h"

//==============================================================================
/**
    UI for one VST slot: name label, LOAD (popup of scanned plugins + rescan),
    BYPASS with LED, EDIT (floating editor window) and remove.
    The floating editor is always closed before the hosted instance is replaced
    or destroyed (via VSTHostSection::Listener::slotAboutToChange).
*/
class PluginSlotComponent : public juce::Component,
                            private VSTHostSection::Listener
{
public:
    PluginSlotComponent (int slotIndex, VSTHostSection& host);
    ~PluginSlotComponent() override;

    void resized() override;

private:
    /** Floating window hosting a plugin's editor. */
    class EditorWindow : public juce::DocumentWindow
    {
    public:
        EditorWindow (const juce::String& title, juce::AudioProcessorEditor* editor, std::function<void()> onCloseFn);
        void closeButtonPressed() override;

    private:
        std::function<void()> onClose;
    };

    void slotAboutToChange (int changedSlot) override;
    void slotChanged (int changedSlot) override;
    void scanStateChanged (bool isScanning) override;
    void libraryChanged() override;

    void showLoadMenu();
    void openEditor();
    void closeEditor();
    void refresh();

    const int slot;
    VSTHostSection& vstHost;

    juce::GroupComponent group;
    juce::Label nameLabel, infoLabel;
    juce::TextButton loadButton   { "LOAD" };
    juce::TextButton bypassButton { "BYPASS" };
    juce::TextButton editButton   { "EDIT" };
    juce::TextButton removeButton;
    RackLed led;

    std::unique_ptr<EditorWindow> editorWindow;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PluginSlotComponent)
};
