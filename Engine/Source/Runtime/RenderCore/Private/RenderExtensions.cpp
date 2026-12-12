#include "RenderCore/RenderExtensions.h"

#include "Core/Assert.h"
#include "RenderCore/RenderCoreLog.h"

#include <utility>

void PRenderExtensions::AddHook(PName Hook, PRenderGraphFunction Function, int32 Order)
{
    PE_ASSERT(!Hook.IsNone() && Function);
    PE_ASSERT(RunningCount == 0);

    int32 Index = Hooks.Num();
    while (Index > 0 && Hooks[Index - 1].Order > Order)
    {
        --Index;
    }
    Hooks.Insert(Index, {Hook, std::move(Function), Order});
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
