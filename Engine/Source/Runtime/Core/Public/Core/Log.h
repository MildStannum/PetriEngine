#pragma once

#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Result.h"

class PPath;

enum class PLogLevel : uint8
{
    Verbose,
    Info,
    Warning,
    Error,
    Fatal,
};

struct PLogCategory
{
    const char* Name;
};

inline constexpr PLogCategory LogCore{"LogCore"};

// Thread-safe.
class PLog
{
public:
    static void SetMinLevel(PLogLevel Level);
    static bool IsEnabled(PLogLevel Level);

    // Also writes the lines that follow to a new file, replacing an existing one. Call it at most once.
    static PResult<void> OpenFile(const PPath& Path);

    // Fatal terminates the process after writing.
    static void Write(const PLogCategory& Category, PLogLevel Level, PStringView Text);
};

// Arguments are evaluated only when the level is enabled.
#define PE_LOG(Category, Level, Text, ...)                                                             \
    do                                                                                                 \
    {                                                                                                  \
        if (PLog::IsEnabled(PLogLevel::Level))                                                         \
        {                                                                                              \
            PLog::Write(Category, PLogLevel::Level, PString::Format(Text __VA_OPT__(, ) __VA_ARGS__)); \
        }                                                                                              \
    } while (false)
