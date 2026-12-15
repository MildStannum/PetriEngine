#include "Benchmark.h"
#include "Core/Containers/String.h"
#include "Core/Containers/WideString.h"
#include "Core/Misc/Path.h"
#include "Editor/EditorApplication.h"
#include "Launch/Engine.h"
#include "SampleApplication.h"

// -game: without the editor.
// -benchmark <scene>: measures a scene of PBenchmark and exits, with or without the editor.
// -output <file>: where the benchmark goes.
// -importfirst: imports the sources before the window opens, as the benchmark does.
int wmain(int ArgumentCount, wchar_t** Arguments) // NOLINT(readability-identifier-naming)
{
    bool bGame = false;
    bool bImportFirst = false;
    PString BenchmarkName;
    PPath OutputFile;
    for (int Index = 1; Index < ArgumentCount; ++Index)
    {
        const PString Argument = PWideString::ToUtf8(Arguments[Index]);
        const PString Next = Index + 1 < ArgumentCount ? PWideString::ToUtf8(Arguments[Index + 1]) : PString();
        if (Argument == "-game")
        {
            bGame = true;
        }
        else if (Argument == "-importfirst")
        {
            bImportFirst = true;
        }
        else if (Argument == "-benchmark")
        {
            BenchmarkName = Next.IsEmpty() ? PString("(none)") : Next;
            ++Index;
        }
        else if (Argument == "-output")
        {
            OutputFile = PPath(Next);
            ++Index;
        }
    }

    PEngineDesc Desc;
    Desc.ProjectDir = PE_PROJECT_DIR;
    Desc.WindowTitle = "Petri 샘플";
    Desc.bBenchmark = !BenchmarkName.IsEmpty();
    Desc.bImportBeforeStart = Desc.bBenchmark || bImportFirst;
    PEngine Engine(Desc);

    PSampleApplication Application(PBenchmark(BenchmarkName, OutputFile));
    if (bGame)
    {
        return Engine.Run(Application);
    }
    PEditorApplication Editor(Application);
    return Engine.Run(Editor);
}
