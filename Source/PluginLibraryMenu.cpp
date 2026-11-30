#include "PluginLibraryMenu.h"

namespace PluginLibraryMenu
{

void addItems (juce::PopupMenu& menu, const VSTHostSection& host)
{
    const bool scanning = host.isScanning();
    const auto folders  = host.getScanFolders();

    menu.addSectionHeader ("VST3 FOLDERS");

    if (folders.isEmpty())
        menu.addItem (lastId, "(no folder selected - nothing will be scanned)", false);
    else
        for (int i = 0; i < folders.size() && i < 20; ++i)
            menu.addItem (lastId - 1 - i, folders[i], false);

    menu.addSeparator();
    menu.addItem (selectFolderId, "Select VST3 folder...", ! scanning);
    menu.addItem (addFolderId,    "Add another VST3 folder...", ! scanning && ! folders.isEmpty());
    menu.addItem (rescanId, scanning ? juce::String ("Scanning...")
                                     : juce::String (folders.isEmpty() ? "Rescan (select a folder first)..."
                                                                       : "Rescan VST3 folders"),
                  ! scanning);

    if (VSTHostSection::canScanAudioUnits())
        menu.addItem (scanAUId, "Scan Audio Units (system-wide, optional)", ! scanning);

    menu.addSeparator();
    menu.addItem (clearFoldersId, "Clear VST3 folders", ! scanning && ! folders.isEmpty());
    menu.addItem (clearListId,    "Clear plugin list and skipped plugins", ! scanning);

    if (const int skipped = host.getNumBlacklisted(); skipped > 0)
        menu.addItem (lastId - 30, juce::String (skipped) + " plugin(s) skipped (crashed or failed during scan)", false);
}

bool handleResult (int result, VSTHostSection& host)
{
    if (result < firstId || result > lastId)
        return false;

    switch (result)
    {
        case selectFolderId: host.chooseScanFolder (false); break;
        case addFolderId:    host.chooseScanFolder (true);  break;
        case scanAUId:       host.scanAudioUnits();         break;
        case clearFoldersId: host.clearScanFolders();       break;
        case clearListId:    host.clearPluginList();        break;
        case rescanId:
            // No folder yet: ask for one instead of scanning anything else.
            if (host.getScanFolders().isEmpty())
                host.chooseScanFolder (false);
            else
                host.scanVST3Folders();
            break;
        default: break;
    }

    return true;
}

void show (VSTHostSection& host, juce::Component& target)
{
    juce::PopupMenu menu;
    menu.setLookAndFeel (&target.getLookAndFeel());
    menu.addSectionHeader ("PLUGIN LIBRARY");
    addItems (menu, host);

    VSTHostSection* hostPtr = &host;
    juce::Component::SafePointer<juce::Component> safeTarget (&target);

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target),
                        [hostPtr, safeTarget] (int result)
    {
        // The host lives in the processor, which outlives the editor holding the target.
        if (safeTarget != nullptr && result != 0)
            handleResult (result, *hostPtr);
    });
}

juce::String getSummary (const VSTHostSection& host)
{
    if (host.isScanning())
        return host.getScanStatus();

    const auto folders = host.getScanFolders();
    if (folders.isEmpty())
        return "NO VST3 FOLDER SELECTED";

    auto text = "VST3: " + folders[0];
    if (folders.size() > 1)
        text << " (+" << (folders.size() - 1) << ")";

    text << "  |  " << host.getKnownPlugins().getNumTypes() << " PLUGINS";
    return text;
}

} // namespace PluginLibraryMenu
