#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include "VSTHostSection.h"

//==============================================================================
/**
    Shared "PLUGIN LIBRARY" menu: used by the button in the plugin-chain header and
    as a sub-menu of every slot's LOAD menu, so both offer identical actions.
    Item ids are in [firstId, lastId]; callers must keep their own ids outside it.
*/
namespace PluginLibraryMenu
{
    static constexpr int selectFolderId  = 1;
    static constexpr int addFolderId     = 2;
    static constexpr int rescanId        = 3;
    static constexpr int scanAUId        = 4;
    static constexpr int clearFoldersId  = 5;
    static constexpr int clearListId     = 6;
    static constexpr int firstId         = 1;
    static constexpr int lastId          = 49;

    /** Appends the library items (current folders, select/add/rescan/clear) to a menu. */
    void addItems (juce::PopupMenu& menu, const VSTHostSection& host);

    /** Performs the action for a result id. Returns true if the id belonged to this menu. */
    bool handleResult (int result, VSTHostSection& host);

    /** Shows the menu below the given component. */
    void show (VSTHostSection& host, juce::Component& target);

    /** One-line summary of the library for status labels. */
    juce::String getSummary (const VSTHostSection& host);
}
