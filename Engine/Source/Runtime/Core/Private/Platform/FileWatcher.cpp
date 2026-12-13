#include "Core/Platform/FileWatcher.h"

#include "Core/Containers/WideString.h"
#include "Core/Platform/FileSystem.h"

#include <Windows.h>

// The system writes to it until the request ends, so it must not move.
struct PFileWatcher::PState
{
    alignas(DWORD) uint8 Buffer[BufferSize] = {};
    HANDLE Directory = INVALID_HANDLE_VALUE;
    OVERLAPPED Overlapped = {};
    bool bRequested = false;

    PState() = default;
    PState(const PState&) = delete;
    PState& operator=(const PState&) = delete;

    ~PState()
    {
        if (bRequested)
        {
            CancelIoEx(Directory, &Overlapped);
            DWORD Size = 0;
            GetOverlappedResult(Directory, &Overlapped, &Size, TRUE);
        }
        if (Directory != INVALID_HANDLE_VALUE)
        {
            CloseHandle(Directory);
        }
    }
};

PFileWatcher::PFileWatcher(const PPath& InDirectory) : Directory(InDirectory), State(PUniquePtr<PState>::Make())
{
    State->Directory = CreateFileW(
        PWideString(Directory.ToString()).CStr(),
        FILE_LIST_DIRECTORY,
        FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr,
        OPEN_EXISTING,
        FILE_FLAG_BACKUP_SEMANTICS | FILE_FLAG_OVERLAPPED,
        nullptr);
    if (State->Directory == INVALID_HANDLE_VALUE || !Request())
    {
        State.Reset();
    }
}

PFileWatcher::~PFileWatcher() = default;

bool PFileWatcher::IsOpen() const
{
    return State.IsValid();
}

bool PFileWatcher::Poll(PArray<PPath>& OutChanged)
{
    bool bComplete = true;
    while (State && HasOverlappedIoCompleted(&State->Overlapped))
    {
        DWORD Size = 0;
        const bool bSucceeded = GetOverlappedResult(State->Directory, &State->Overlapped, &Size, FALSE);
        State->bRequested = false;

        // An empty result means that the changes did not fit in the buffer.
        if (bSucceeded && Size > 0)
        {
            ReadChanges(Size, OutChanged);
        }
        else
        {
            bComplete = false;
        }

        // The system keeps the changes made between two requests.
        if (!Request())
        {
            State.Reset();
            bComplete = false;
        }
    }
    return bComplete;
}

bool PFileWatcher::Request()
{
    State->Overlapped = {};
    State->bRequested = ReadDirectoryChangesW(
        State->Directory,
        State->Buffer,
        BufferSize,
        TRUE,
        FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_DIR_NAME | FILE_NOTIFY_CHANGE_LAST_WRITE,
        nullptr,
        &State->Overlapped,
        nullptr);
    return State->bRequested;
}

void PFileWatcher::ReadChanges(uint32 Size, PArray<PPath>& OutChanged) const
{
    uint32 Offset = 0;
    while (Offset < Size)
    {
        const auto* Change = reinterpret_cast<const FILE_NOTIFY_INFORMATION*>(State->Buffer + Offset);
        const int32 Length = static_cast<int32>(Change->FileNameLength / sizeof(wchar_t));
        const PPath Path = Directory / PPath(PWideString::ToUtf8(Change->FileName, Length));

        // The files in it are reported by themselves.
        const bool bContentsChanged = Change->Action == FILE_ACTION_MODIFIED && PFileSystem::IsDirectory(Path);
        if (!bContentsChanged && !OutChanged.Contains(Path))
        {
            OutChanged.Add(Path);
        }
        if (Change->NextEntryOffset == 0)
        {
            break;
        }
        Offset += Change->NextEntryOffset;
    }
}
