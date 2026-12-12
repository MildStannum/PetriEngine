#include "Launch/Engine.h"
#include "SampleApplication.h"

int main()
{
    PEngineDesc Desc;
    Desc.ProjectDir = PE_PROJECT_DIR;
    Desc.WindowTitle = "Petri 샘플";
    PEngine Engine(Desc);

    PSampleApplication Application;
    return Engine.Run(Application);
}
