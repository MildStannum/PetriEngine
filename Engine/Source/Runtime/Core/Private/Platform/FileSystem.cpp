#include "Core/Platform/FileSystem.h"

#include "Platform/SystemMessage.h"

#include <Windows.h>

#include <algorithm>
#include <filesystem>
#include <system_error>

namespace
{
// ReadFile and WriteFile take 32-bit sizes.
constexpr uint64 MaxTransferSize = 1u << 30;

class PFileHandle
{
public:
    explicit PFileHandle(HANDLE InHandle) : Handle(InHandle)
    {
    }

    ~PFileHandle()
    {
        if (IsValid())
        {
            CloseHandle(Handle);
        }
    }

    PFileHandle(const PFileHandle&) = delete;
    PFileHandle& operator=(const PFileHandle&) = delete;

    bool IsValid() const
    {
        return Handle != INVALID_HANDLE_VALUE;
    }

    HANDLE Get() const
    {
        return Handle;
    }

private:
    HANDLE Handle;
};

PError MakeError(const char* Action, const PPath& Path, uint32 Code)
{
    return PError{PString::Format("Failed to {} {}: {}", Action, Path, PSystemMessage::Get(Code))};
}
}

PResult<PArray<uint8>> PFileSystem::ReadBytes(const PPath& Path)
{
    const DWORD ShareMode = FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE;
    const PFileHandle File(CreateFileW(
        Path.Storage.c_str(), GENERIC_READ, ShareMode, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr));
    LARGE_INTEGER Size = {};
    if (!File.IsValid() || !GetFileSizeEx(File.Get(), &Size))
    {
        return MakeError("read", Path, GetLastError());
    }
    // PArray counts with int32.
    if (Size.QuadPart > INT32_MAX)
    {
        return MakeError("read", Path, ERROR_FILE_TOO_LARGE);
    }

    PArray<uint8> Bytes;
    Bytes.SetNumUninitialized(static_cast<int32>(Size.QuadPart));
    DWORD ReadSize = 0;
    if (!ReadFile(File.Get(), Bytes.GetData(), static_cast<DWORD>(Bytes.Num()), &ReadSize, nullptr))
    {
        return MakeError("read", Path, GetLastError());
    }
    // The file may have been truncated since its size was read.
    Bytes.SetNum(static_cast<int32>(ReadSize));
    return Bytes;
}

PResult<PString> PFileSystem::ReadText(const PPath& Path)
{
    const PResult<PArray<uint8>> Bytes = ReadBytes(Path);
    if (!Bytes.IsOk())
    {
        return PError{Bytes.GetError()};
    }

    const char* Text = reinterpret_cast<const char*>(Bytes.GetValue().GetData());
    int32 Length = Bytes.GetValue().Num();
    if (Length >= 3 && PStringView(Text, 3) == "\xEF\xBB\xBF")
    {
        Text += 3;
        Length -= 3;
    }
    return PString(PStringView(Text, Length));
}

PResult<void> PFileSystem::WriteBytes(const PPath& Path, const void* Data, uint64 Size)
{
    const PPath Parent = Path.GetParent();
    if (!Parent.IsEmpty())
    {
        const PResult<void> Created = CreateDirectories(Parent);
        if (!Created.IsOk())
        {
            return Created;
        }
    }

    const PFileHandle File(CreateFileW(
        Path.Storage.c_str(), GENERIC_WRITE, FILE_SHARE_READ, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr));
    if (!File.IsValid())
    {
        return MakeError("write", Path, GetLastError());
    }

    const uint8* Bytes = static_cast<const uint8*>(Data);
    while (Size > 0)
    {
        DWORD WrittenSize = 0;
        if (!WriteFile(File.Get(), Bytes, static_cast<DWORD>(std::min(Size, MaxTransferSize)), &WrittenSize, nullptr))
        {
            return MakeError("write", Path, GetLastError());
        }
        Bytes += WrittenSize;
        Size -= WrittenSize;
    }
    return {};
}

PResult<void> PFileSystem::WriteText(const PPath& Path, PStringView Text)
{
    return WriteBytes(Path, Text.GetData(), Text.Length());
}

PResult<void> PFileSystem::WriteBytesAtomic(const PPath& Path, const void* Data, uint64 Size, bool bReplace)
{
    const PPath TemporaryPath(Path.ToString() + ".tmp");
    const PResult<void> Written = WriteBytes(TemporaryPath, Data, Size);
    if (!Written.IsOk())
    {
        return Written;
    }
    const DWORD Flags = bReplace ? MOVEFILE_REPLACE_EXISTING : 0;
    if (!MoveFileExW(TemporaryPath.Storage.c_str(), Path.Storage.c_str(), Flags))
    {
        const DWORD Code = GetLastError();
        Remove(TemporaryPath);
        return MakeError("write", Path, Code);
    }
    return {};
}

bool PFileSystem::Exists(const PPath& Path)
{
    std::error_code Error;
    return std::filesystem::exists(Path.Storage, Error);
}

bool PFileSystem::IsDirectory(const PPath& Path)
{
    std::error_code Error;
    return std::filesystem::is_directory(Path.Storage, Error);
}

PResult<PFileInfo> PFileSystem::GetFileInfo(const PPath& Path)
{
    WIN32_FILE_ATTRIBUTE_DATA Attributes = {};
    if (!GetFileAttributesExW(Path.Storage.c_str(), GetFileExInfoStandard, &Attributes))
    {
        return MakeError("read", Path, GetLastError());
    }

    PFileInfo Info;
    Info.Size = (static_cast<uint64>(Attributes.nFileSizeHigh) << 32) | Attributes.nFileSizeLow;
    const FILETIME& Time = Attributes.ftLastWriteTime;
    Info.ModifiedTime = static_cast<int64>((static_cast<uint64>(Time.dwHighDateTime) << 32) | Time.dwLowDateTime);
    return Info;
}

PPath PFileSystem::GetPathOnDisk(const PPath& Path)
{
    // Wildcards are no valid paths, so they do not get to FindFirstFileW().
    WIN32_FIND_DATAW Data = {};
    const HANDLE Handle = Exists(Path) ? FindFirstFileW(Path.Storage.c_str(), &Data) : INVALID_HANDLE_VALUE;
    if (Handle == INVALID_HANDLE_VALUE)
    {
        return Path;
    }
    FindClose(Handle);
    return PPath::FromNative(Path.Storage.parent_path() / Data.cFileName);
}

PArray<PDirectoryEntry> PFileSystem::FindEntries(const PPath& Directory)
{
    PArray<PDirectoryEntry> Entries;
    std::error_code Error;
    std::filesystem::recursive_directory_iterator Iterator(
        Directory.Storage, std::filesystem::directory_options::skip_permission_denied, Error);
    while (!Error && Iterator != std::filesystem::recursive_directory_iterator())
    {
        std::error_code EntryError;
        const bool bDirectory = Iterator->is_directory(EntryError);
        if (bDirectory || Iterator->is_regular_file(EntryError))
        {
            Entries.Add({PPath::FromNative(Iterator->path()), bDirectory});
        }
        Iterator.increment(Error);
    }
    Entries.Sort(
        [](const PDirectoryEntry& A, const PDirectoryEntry& B)
        {
            return A.Path.Storage.native() < B.Path.Storage.native();
        });
    return Entries;
}

PArray<PPath> PFileSystem::FindFiles(const PPath& Directory, PStringView Extension)
{
    PArray<PPath> Files;
    for (const PDirectoryEntry& Entry : FindEntries(Directory))
    {
        if (!Entry.bDirectory && PStringView(Entry.Path.GetExtension()).EqualsIgnoreCase(Extension))
        {
            Files.Add(Entry.Path);
        }
    }
    return Files;
}

PResult<void> PFileSystem::CreateDirectories(const PPath& Path)
{
    std::error_code Error;
    std::filesystem::create_directories(Path.Storage, Error);
    if (Error)
    {
        return MakeError("create directory", Path, Error.value());
    }
    return {};
}

PResult<void> PFileSystem::Copy(const PPath& From, const PPath& To)
{
    if (!CopyFileW(From.Storage.c_str(), To.Storage.c_str(), TRUE))
    {
        return MakeError("copy", From, GetLastError());
    }
    return {};
}

PResult<void> PFileSystem::Remove(const PPath& Path)
{
    std::error_code Error;
    std::filesystem::remove(Path.Storage, Error);
    if (Error)
    {
        return MakeError("remove", Path, Error.value());
    }
    return {};
}
