#include "Core/Log.h"

#include "Core/Assert.h"
#include "Core/Containers/WideString.h"
#include "Core/Platform/FileSystem.h"
#include "Core/Platform/PlatformDebug.h"

#include <share.h>

#include <atomic>
#include <cstdio>
#include <mutex>

namespace
{
std::atomic<PLogLevel> MinLevel = PLogLevel::Info;
std::mutex WriteMutex;

// Stays open until the process ends. Guarded by WriteMutex.
std::FILE* LogFile = nullptr;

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

PResult<void> PLog::OpenFile(const PPath& Path)
{
    bool bAlreadyOpen = false;
    {
        const std::scoped_lock Lock(WriteMutex);
        bAlreadyOpen = LogFile != nullptr;
    }
    // Outside the lock, because a failed assertion logs.
    PE_ASSERT(!bAlreadyOpen);

    // Creates the file and its directories, and reports the reason when that fails.
    const PResult<void> Created = PFileSystem::WriteBytes(Path, nullptr, 0);
    if (!Created.IsOk())
    {
        return Created;
    }

    std::FILE* File = _wfsopen(PWideString(Path.ToString()).CStr(), L"ab", _SH_DENYWR);
    if (!File)
    {
        return PError{PString::Format("Failed to open {}", Path)};
    }

    const std::scoped_lock Lock(WriteMutex);
    LogFile = File;
    return {};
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
        if (LogFile)
        {
            // Fatal ends the process without flushing, so every line is flushed here.
            std::fwrite(Line.CStr(), 1, Line.Length(), LogFile);
            std::fflush(LogFile);
        }
    }

    if (Level == PLogLevel::Fatal)
    {
        if (PPlatformDebug::IsDebuggerAttached())
        {
            PE_DEBUG_BREAK();
        }
        // A normal exit would let the D3D12 debug layer bury this message under its live object report.
        PPlatformDebug::Terminate(1);
    }
}
