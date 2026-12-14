#pragma once

#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Path.h"

class PEngine;

// The "File" menu with its shortcuts and questions, and the title of the window.
class PSceneFileMenu
{
public:
    void Initialize(PEngine& Engine);

    // In the main menu bar. Update() does what was chosen.
    void DrawMenu(const PEngine& Engine);

    // Only "Exit" works during play.
    void Update(PEngine& Engine);

    // Like the menu, but without the file dialog.
    void Open(const PPath& File);

    // Returns true if a value is being typed, which is not in the scene yet. Typing ends in the next frame, and then
    // the program asks to close again.
    bool FinishTyping(PEngine& Engine) const;

    // False if it has to ask about changes first. The program ends later if the answer allows it.
    bool CanClose(PEngine& Engine);

private:
    enum class PCommand : uint8
    {
        None,
        New,
        Open,
        OpenFile,
        Save,
        SaveAs,
        Exit,
    };

    void HandleShortcuts();

    // Asks first if the command would lose changes.
    void Request(PEngine& Engine, PCommand NewCommand);

    // Returns false if the user cancelled or it failed.
    bool Execute(PEngine& Engine, PCommand Accepted);
    bool OpenFile(PEngine& Engine, const PPath& File);
    bool SaveFile(PEngine& Engine, const PPath& File);

    void DrawQuestion(PEngine& Engine);
    void DrawError();
    void UpdateTitle(PEngine& Engine);

    PString ProjectTitle;

    // From the menu or a shortcut.
    PCommand Command = PCommand::None;

    // For PCommand::OpenFile.
    PPath OpenedFile;

    // Waits for the answer to the question.
    PCommand Pending = PCommand::None;
    bool bOpenQuestion = false;
    bool bExitAccepted = false;

    // Empty if no error is shown.
    PString ErrorText;
    bool bOpenError = false;
};
