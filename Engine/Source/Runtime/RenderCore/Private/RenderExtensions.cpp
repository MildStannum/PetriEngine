#include "RenderCore/RenderExtensions.h"

#include "Core/Assert.h"
#include "RenderCore/RenderCoreLog.h"

#include <utility>

void PRenderExtensions::AddHook(PName Hook, PRenderGraphFunction Function, int32 Order)
{
    PE_ASSERT(!Hook.IsNone() && Function);
    PE_ASSERT(RunningCount == 0);

    const auto RunsLater = [Order](const PExtension& Other)
    {
        return Other.Order > Order || (Other.Order == Order && Other.bFromFile);
    };
    int32 Index = Hooks.Num();
    while (Index > 0 && RunsLater(Hooks[Index - 1]))
    {
        --Index;
    }
    Hooks.Insert(Index, {Hook, std::move(Function), Order});
}

void PRenderExtensions::SetFileHooks(const PArray<PFileHook>& FileHooks)
{
    PE_ASSERT(RunningCount == 0);
    for (int32 Index = Hooks.Num() - 1; Index >= 0; --Index)
    {
        if (Hooks[Index].bFromFile)
        {
            Hooks.RemoveAt(Index);
        }
    }
    for (const PFileHook& FileHook : FileHooks)
    {
        int32 Index = Hooks.Num();
        while (Index > 0 && Hooks[Index - 1].Order > FileHook.Order)
        {
            --Index;
        }
        Hooks.Insert(Index, {FileHook.Hook, FileHook.Function, FileHook.Order, true});
    }
}

void PRenderExtensions::AddPassAfter(PName Pass, PRenderGraphFunction Function)
{
    PE_ASSERT(!Pass.IsNone() && Function);
    PE_ASSERT(RunningCount == 0);
    PassesAfter.Add({Pass, std::move(Function)});
}

void PRenderExtensions::ReplacePass(PName Pass, PRenderGraphFunction Function)
{
    PE_ASSERT(!Pass.IsNone() && Function);
    PE_ASSERT(RunningCount == 0);
    for (PExtension& Replacement : Replacements)
    {
        if (Replacement.Name == Pass)
        {
            PE_LOG(LogRenderGraph, Warning, "Pass '{}' is replaced more than once. Only the last one is used", Pass);
            Replacement.Function = std::move(Function);
            return;
        }
    }
    Replacements.Add({Pass, std::move(Function)});
}
