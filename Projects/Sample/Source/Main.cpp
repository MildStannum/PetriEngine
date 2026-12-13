#include "Core/Containers/String.h"
#include "Editor/EditorApplication.h"
#include "Launch/Engine.h"
#include "SampleApplication.h"

int main(int ArgumentCount, char** Arguments)
{
    // Without the editor.
    bool bGame = false;
    for (int Index = 1; Index < ArgumentCount; ++Index)
    {
        bGame |= PStringView(Arguments[Index]) == "-game";
    }

    PEngineDesc Desc;
    Desc.ProjectDir = PE_PROJECT_DIR;
    Desc.WindowTitle = "Petri 샘플";
    PEngine Engine(Desc);

    PSampleApplication Application;
    if (bGame)
    {
        return Engine.Run(Application);
    }
    PEditorApplication Editor(Application);
    return Engine.Run(Editor);
}
