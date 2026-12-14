#include "RHI/RenderDoc.h"

#include "Core/Assert.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/WideString.h"
#include "Core/Misc/Path.h"
#include "Core/Misc/Paths.h"
#include "Core/Platform/FileSystem.h"
#include "RHI/RHILog.h"

#include <renderdoc_app.h>
#include <Windows.h>

namespace
{
// The first version with ShowReplayUI().
using PRenderDocApi = RENDERDOC_API_1_5_0;
constexpr RENDERDOC_Version ApiVersion = eRENDERDOC_API_Version_1_5_0;

PRenderDocApi* Api = nullptr;
bool bInstalled = false;

// The number of captures when CaptureFrame() was called.
uint32 OldCaptureCount = 0;
bool bCapturing = false;

// Empty if RenderDoc is not installed.
PPath FindLibrary()
{
    wchar_t Program[MAX_PATH] = {};
    DWORD Size = sizeof(Program);
    const LSTATUS Result = RegGetValueW(
        HKEY_LOCAL_MACHINE,
        L"SOFTWARE\\Classes\\RenderDoc.RDCCapture.1\\DefaultIcon",
        nullptr,
        RRF_RT_REG_SZ,
        nullptr,
        Program,
        &Size);
    if (Result != ERROR_SUCCESS)
    {
        return PPath();
    }

    const PPath Library = PPath(PWideString::ToUtf8(Program)).GetParent() / "renderdoc.dll";
    return PFileSystem::Exists(Library) ? Library : PPath();
}

void ShowLastCapture()
{
    // A connected window lists the capture by itself.
    if (Api->IsTargetControlConnected())
    {
        // Windows keeps the window of another process in the background without this.
        AllowSetForegroundWindow(ASFW_ANY);
        Api->ShowReplayUI();
        return;
    }

    const uint32 Index = Api->GetNumCaptures() - 1;
    uint32 Length = 0;
    if (!Api->GetCapture(Index, nullptr, &Length, nullptr))
    {
        PE_LOG(LogRHI, Warning, "RenderDoc: the capture file is missing");
        return;
    }
    PArray<char> File;
    File.SetNum(static_cast<int32>(Length) + 1);
    Api->GetCapture(Index, File.GetData(), &Length, nullptr);

    const PString CommandLine = PString::Format("\"{}\"", PStringView(File.GetData()));
    if (!Api->LaunchReplayUI(1, CommandLine.CStr()))
    {
        PE_LOG(LogRHI, Warning, "RenderDoc: failed to open {}", CommandLine);
    }
}
}

void PRenderDoc::Initialize(bool bLoad, const PPath& CaptureDir)
{
    PE_ASSERT(!Api);
    const PPath Library = FindLibrary();
    bInstalled = !Library.IsEmpty();

    HMODULE Module = GetModuleHandleW(L"renderdoc.dll");
    if (!Module)
    {
        if (!bLoad)
        {
            return;
        }
        if (!bInstalled)
        {
            PE_LOG(LogRHI, Warning, "RenderDoc: not installed");
            return;
        }
        Module = LoadLibraryW(PWideString(Library.ToString()).CStr());
        if (!Module)
        {
            PE_LOG(LogRHI, Warning, "RenderDoc: failed to load {} (error {})", Library, GetLastError());
            return;
        }
    }

    const auto GetApi = reinterpret_cast<pRENDERDOC_GetAPI>(GetProcAddress(Module, "RENDERDOC_GetAPI"));
    void* Functions = nullptr;
    if (!GetApi || !GetApi(ApiVersion, &Functions))
    {
        PE_LOG(LogRHI, Warning, "RenderDoc: the library does not support API 1.5.0");
        return;
    }
    Api = static_cast<PRenderDocApi*>(Functions);

    const PPath FileTemplate = CaptureDir / PPath(PPaths::GetProjectName());
    Api->SetCaptureFilePathTemplate(FileTemplate.ToString().CStr());
    Api->MaskOverlayBits(eRENDERDOC_Overlay_None, eRENDERDOC_Overlay_None);

    // Without its other default, F12, which would take a second capture with Alt+F12.
    RENDERDOC_InputButton CaptureKey = eRENDERDOC_Key_PrtScrn;
    Api->SetCaptureKeys(&CaptureKey, 1);

    int32 Major = 0;
    int32 Minor = 0;
    int32 Patch = 0;
    Api->GetAPIVersion(&Major, &Minor, &Patch);
    PE_LOG(LogRHI, Info, "RenderDoc: on (API {}.{}.{})", Major, Minor, Patch);
}

bool PRenderDoc::IsAvailable()
{
    return Api != nullptr;
}

bool PRenderDoc::IsInstalled()
{
    return bInstalled;
}

void PRenderDoc::CaptureFrame()
{
    PE_ASSERT(IsAvailable());
    OldCaptureCount = Api->GetNumCaptures();
    bCapturing = true;
    Api->TriggerCapture();
}

void PRenderDoc::Tick()
{
    if (bCapturing && Api->GetNumCaptures() > OldCaptureCount)
    {
        bCapturing = false;
        ShowLastCapture();
    }
}
