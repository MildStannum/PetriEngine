#include "Gui/Gui.h"

#include "Core/Misc/Paths.h"
#include "Core/Platform/FileSystem.h"
#include "Core/Platform/Window.h"
#include "Gui/GuiLog.h"
#include "RHI/CommandList.h"
#include "RHI/CommandQueue.h"
#include "RHI/Device.h"

#include <backends/imgui_impl_dx12.h>
#include <backends/imgui_impl_win32.h>
#include <d3d12.h>
#include <imgui.h>
#include <Windows.h>

// After imgui.h, which it needs.
#include <ImGuizmo.h>

#include <imm.h>

#include <utility>

// The backend header leaves this declaration to its users.
// NOLINTNEXTLINE(readability-identifier-naming)
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

namespace
{
bool OnWindowMessage(void*, void* NativeHandle, uint32 Message, uint64 WParam, int64 LParam)
{
    return ImGui_ImplWin32_WndProcHandler(static_cast<HWND>(NativeHandle), Message, WParam, LParam) != 0;
}

decltype(ImGuiPlatformIO::Platform_SetImeDataFn) DefaultSetImeData = nullptr;

// Turns the IME on only while a text field is active. Otherwise it would compose text from the keys that move a camera.
// ImGui calls it when the data changes, which includes the position of the text cursor.
void SetImeData(ImGuiContext* Context, ImGuiViewport* Viewport, ImGuiPlatformImeData* Data)
{
    const HWND Handle = static_cast<HWND>(Viewport->PlatformHandleRaw);
    const HIMC ImeContext = ImmGetContext(Handle);
    if (ImeContext && !Data->WantVisible)
    {
        // Or the unfinished text would continue in the next text field.
        ImmNotifyIME(ImeContext, NI_COMPOSITIONSTR, CPS_CANCEL, 0);
    }
    if (ImeContext)
    {
        ImmReleaseContext(Handle, ImeContext);
    }
    const bool bEnabled = ImeContext != nullptr;
    if (bEnabled != Data->WantVisible)
    {
        ImmAssociateContextEx(Handle, nullptr, Data->WantVisible ? IACE_DEFAULT : 0);
    }
    DefaultSetImeData(Context, Viewport, Data);
}

void AllocateDescriptor(
    ImGui_ImplDX12_InitInfo* Info, D3D12_CPU_DESCRIPTOR_HANDLE* CpuHandle, D3D12_GPU_DESCRIPTOR_HANDLE* GpuHandle)
{
    PDevice& Device = *static_cast<PDevice*>(Info->UserData);
    const uint32 Index = Device.AllocateResourceDescriptor();
    *CpuHandle = Device.GetResourceDescriptorCpuHandle(Index);
    *GpuHandle = Device.GetResourceDescriptorGpuHandle(Index);
}

// The backend calls it only after the frames in flight stopped using the texture.
void FreeDescriptor(ImGui_ImplDX12_InitInfo* Info, D3D12_CPU_DESCRIPTOR_HANDLE CpuHandle, D3D12_GPU_DESCRIPTOR_HANDLE)
{
    PDevice& Device = *static_cast<PDevice*>(Info->UserData);
    const SIZE_T Offset = CpuHandle.ptr - Device.GetResourceDescriptorCpuHandle(0).ptr;
    const uint32 Stride = Device.GetNative()->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    Device.FreeResourceDescriptor(static_cast<uint32>(Offset / Stride));
}
}

PGui::PGui(PWindow& InWindow, PDevice& InDevice) : Window(InWindow), Device(InDevice)
{
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();

    const PPath SavedDir = PPaths::GetSavedDir();
    const PResult<void> Created = PFileSystem::CreateDirectories(SavedDir);
    if (!Created.IsOk())
    {
        PE_LOG(LogGui, Warning, "The layout will not be saved: {}", Created.GetError());
    }
    SetLayoutFile("ImGui.ini");

    ImGuiIO& Io = ImGui::GetIO();
    Io.ConfigFlags |= ImGuiConfigFlags_DockingEnable | ImGuiConfigFlags_NavEnableKeyboard;

    ImGuiPlatformIO& PlatformIo = ImGui::GetPlatformIO();
    DefaultSetImeData = PlatformIo.Platform_SetImeDataFn;
    PlatformIo.Platform_SetImeDataFn = &SetImeData;

    // ImGui does not call it before the first text field is active.
    ImmAssociateContextEx(static_cast<HWND>(Window.GetNativeHandle()), nullptr, 0);

    ApplyDpiScale();
    LoadFonts();

    PE_VERIFY(ImGui_ImplWin32_Init(Window.GetNativeHandle()));

    ImGui_ImplDX12_InitInfo Info;
    Info.Device = Device.GetNative();
    Info.CommandQueue = Device.GetGraphicsQueue().GetNative();
    Info.NumFramesInFlight = PDevice::FrameCount;
    Info.RTVFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
    Info.DSVFormat = DXGI_FORMAT_UNKNOWN;
    Info.UserData = &Device;
    Info.SrvDescriptorHeap = Device.GetResourceDescriptorHeap();
    Info.SrvDescriptorAllocFn = &AllocateDescriptor;
    Info.SrvDescriptorFreeFn = &FreeDescriptor;
    PE_VERIFY(ImGui_ImplDX12_Init(&Info));

    Window.SetMessageHook(&OnWindowMessage, nullptr);
}

PGui::~PGui()
{
    Window.SetMessageHook(nullptr, nullptr);
    Device.GetGraphicsQueue().WaitIdle();
    ImGui_ImplDX12_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();
}

void PGui::SetLayoutFile(PStringView FileName)
{
    PE_ASSERT(ImGui::GetFrameCount() == 0);
    LayoutFile = (PPaths::GetSavedDir() / PPath(FileName)).ToString();
    ImGui::GetIO().IniFilename = LayoutFile.CStr();
}

void PGui::DisableLayoutFile()
{
    PE_ASSERT(ImGui::GetFrameCount() == 0);
    ImGui::GetIO().IniFilename = nullptr;
}

void PGui::BeginFrame()
{
    if (DpiScale != Window.GetDpiScale())
    {
        ApplyDpiScale();
    }
    ImGui_ImplDX12_NewFrame();
    ImGui_ImplWin32_NewFrame();
    ImGui::NewFrame();
    ImGuizmo::BeginFrame();
}

void PGui::Render(PCommandList& CommandList, PTextureHandle Target)
{
    ImGui::Render();
    CommandList.SetRawRenderTarget(Target);
    ImGui_ImplDX12_RenderDrawData(ImGui::GetDrawData(), CommandList.GetNative());
    CommandList.ResetBindings();
}

bool PGui::WantsMouse() const
{
    return ImGui::GetIO().WantCaptureMouse;
}

bool PGui::WantsKeyboard() const
{
    return ImGui::GetIO().WantCaptureKeyboard;
}

void PGui::SetInputEnabled(bool bEnabled)
{
    constexpr ImGuiConfigFlags NoInput = ImGuiConfigFlags_NoMouse | ImGuiConfigFlags_NoKeyboard;
    ImGuiIO& Io = ImGui::GetIO();
    if (bEnabled)
    {
        Io.ConfigFlags &= ~NoInput;
    }
    else
    {
        Io.ConfigFlags |= NoInput;
        ImGui::SetWindowFocus(nullptr);
    }
}

uint64 PGui::GetTextureId(PTextureHandle Texture) const
{
    return Device.GetResourceDescriptorGpuHandle(Device.GetTexture(Texture).GetShaderResourceIndex()).ptr;
}

void PGui::LoadFonts()
{
    const PPath FontDir = PPaths::GetEngineDir() / "Engine/Content/Fonts";
    if (!AddFont(FontDir / "Inter-Regular.ttf", false))
    {
        ImGui::GetIO().Fonts->AddFontDefault();
    }
    AddFont(FontDir / "NotoSansKR-Regular.otf", true, KoreanFontScale);
}

bool PGui::AddFont(const PPath& Path, bool bMerge, float Scale)
{
    PResult<PArray<uint8>> File = PFileSystem::ReadBytes(Path);
    if (!File.IsOk())
    {
        PE_LOG(LogGui, Warning, "Failed to load a font: {}", File.GetError());
        return false;
    }
    FontFiles.Add(std::move(File.GetValue()));
    PArray<uint8>& Data = FontFiles.Last();

    ImFontConfig Config;
    Config.FontDataOwnedByAtlas = false;
    Config.MergeMode = bMerge;
    Config.ExtraSizeScale = Scale;
    if (!ImGui::GetIO().Fonts->AddFontFromMemoryTTF(Data.GetData(), Data.Num(), 0.0f, &Config))
    {
        PE_LOG(LogGui, Warning, "Not a valid font: {}", Path);
        return false;
    }
    return true;
}

void PGui::ApplyDpiScale()
{
    DpiScale = Window.GetDpiScale();

    // Start from the default style, because scaling a scaled style would accumulate.
    ImGuiStyle Style;
    Style.FontSizeBase = FontSize;
    Style.FontScaleDpi = DpiScale;
    Style.ScaleAllSizes(DpiScale);
    ImGui::GetStyle() = Style;
}
