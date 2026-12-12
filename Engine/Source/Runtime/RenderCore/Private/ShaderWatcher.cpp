#include "RenderCore/ShaderWatcher.h"

#include "Core/Misc/Paths.h"
#include "Core/Platform/PlatformTime.h"
#include "RenderCore/RenderCoreLog.h"
#include "RenderCore/ShaderLibrary.h"

PShaderWatcher::PShaderWatcher(PShaderLibrary& InLibrary) : Library(InLibrary)
{
    Watch(PPaths::GetEngineShaderDir());
    Watch(PPaths::GetProjectShaderDir());
}

void PShaderWatcher::Tick()
{
    CollectChanges();
    if (ChangedFiles.IsEmpty() && !bAllChanged)
    {
        return;
    }
    if (PPlatformTime::GetSeconds() - LastChangeSeconds < SettleSeconds)
    {
        return;
    }

    if (bAllChanged)
    {
        PE_LOG(LogShader, Info, "Too many files changed to tell which");
        Library.RecompileAll();
    }
    else
    {
        for (const PString& File : ChangedFiles)
        {
            PE_LOG(LogShader, Info, "File changed: {}", File);
        }
        Library.RecompileChanged(ChangedFiles);
    }
    PE_LOG(
        LogShader,
        Info,
        "Reloaded {:.0f} ms after the first change",
        (PPlatformTime::GetSeconds() - FirstChangeSeconds) * 1000.0);
    ChangedFiles.Clear();
    bAllChanged = false;
}

void PShaderWatcher::Watch(const PPath& Directory)
{
    PUniquePtr<PFileWatcher> Watcher = PUniquePtr<PFileWatcher>::Make(Directory);
    if (!Watcher->IsOpen())
    {
        PE_LOG(LogShader, Info, "Not watching {}, it cannot be opened", Directory);
        return;
    }
    Watchers.Add(std::move(Watcher));
}

void PShaderWatcher::CollectChanges()
{
    const bool bWasWaiting = !ChangedFiles.IsEmpty() || bAllChanged;
    bool bChanged = false;
    for (const PUniquePtr<PFileWatcher>& Watcher : Watchers)
    {
        PArray<PPath> Paths;
        if (!Watcher->Poll(Paths))
        {
            bAllChanged = true;
            bChanged = true;
        }
        for (const PPath& Path : Paths)
        {
            const PResult<PString> File = PPaths::ToVirtualPath(Path);
            if (!File.IsOk() || !PStringView(Path.GetExtension()).EqualsIgnoreCase(".hlsl"))
            {
                continue;
            }
            bChanged = true;
            if (!ChangedFiles.Contains(File.GetValue()))
            {
                ChangedFiles.Add(File.GetValue());
            }
        }
    }

    if (bChanged)
    {
        LastChangeSeconds = PPlatformTime::GetSeconds();
        if (!bWasWaiting)
        {
            FirstChangeSeconds = LastChangeSeconds;
        }
    }
}
