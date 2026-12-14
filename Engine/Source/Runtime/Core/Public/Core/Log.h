#pragma once

#include "Core/Containers/Array.h"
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

// One PLog::Write().
struct PLogMessage
{
    // Counts up from 0.
    uint64 Number = 0;

    // Since the program started.
    double Seconds = 0.0;
    const char* Category = "";
    PLogLevel Level = PLogLevel::Info;

    // Can have more than one line.
    PString Text;
};

// Thread-safe.
class PLog
{
public:
    static constexpr int32 HistoryCount = 4096;

    static void SetMinLevel(PLogLevel Level);
    static bool IsEnabled(PLogLevel Level);

    // Also writes the lines that follow to a new file, replacing an existing one. Call it at most once.
    static PResult<void> OpenFile(const PPath& Path);

    // Fatal terminates the process after writing.
    static void Write(const PLogCategory& Category, PLogLevel Level, PStringView Text);

    // Adds the messages from FirstNumber on, the oldest first. Only the last HistoryCount are kept.
    static void GetHistory(uint64 FirstNumber, PArray<PLogMessage>& OutMessages);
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
