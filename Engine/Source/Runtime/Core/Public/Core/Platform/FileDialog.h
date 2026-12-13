#pragma once

#include "Core/Containers/String.h"
#include "Core/Containers/StringView.h"
#include "Core/Misc/Path.h"

struct PFileFilter
{
    // For display, such as "Scene".
    PString Name;

    // With the dot.
    PString Extension;
};

// The file dialogs of the system. They return when the user is done, so the frame loop stops until then.
// The path is empty if the user cancelled. Call them on the thread of the window.
class PFileDialog
{
public:
    // Directory is where the dialog starts.
    static PPath Open(PStringView Title, const PFileFilter& Filter, const PPath& Directory);

    // Asks before it returns a file that exists. Adds the extension to a name without one.
    static PPath Save(PStringView Title, const PFileFilter& Filter, const PPath& Directory, PStringView DefaultName);
};
