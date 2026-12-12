#include "Core/Log.h"

#include "Core/Platform/PlatformDebug.h"

#include <atomic>
#include <cstdlib>
#include <mutex>

namespace
{
std::atomic<PLogLevel> MinLevel = PLogLevel::Info;
std::mutex WriteMutex;

// Info is the default level, so it has no prefix.
const char* GetLevelPrefix(PLogLevel Level)
{
    switch (Level)
    {
        case PLogLevel::Verbose:
            return "Verbose: ";
        case PLogLevel::Info:
            return "";
        case PLogLevel::Warning:
            return "Warning: ";
        case PLogLevel::Error:
            return "Error: ";
        case PLogLevel::Fatal:
            return "Fatal: ";
    }
    return "";
}
}

void PLog::SetMinLevel(PLogLevel Level)
{
    MinLevel = Level;
}

bool PLog::IsEnabled(PLogLevel Level)
{
    return Level >= MinLevel;
}

void PLog::Write(const PLogCategory& Category, PLogLevel Level, PStringView Text)
{
    if (!IsEnabled(Level))
    {
        return;
    }

    const PString Line = PString::Format("{}: {}{}\n", Category.Name, GetLevelPrefix(Level), Text);
    {
        const std::scoped_lock Lock(WriteMutex);
        PPlatformDebug::Output(Line);
    }

    if (Level == PLogLevel::Fatal)
    {
        std::abort();
    }
}
