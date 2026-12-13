#include "Core/Platform/FileDialog.h"

#include "Core/Containers/WideString.h"
#include "Core/Log.h"
#include "Platform/SystemMessage.h"

#include <Windows.h>

#include <ShObjIdl.h>
#include <wrl/client.h>

#include <algorithm>
#include <string>

namespace
{
using Microsoft::WRL::ComPtr;

// The dialogs need COM on the thread.
class PComScope
{
public:
    PComScope() : bInitialized(SUCCEEDED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE)))
    {
    }

    ~PComScope()
    {
        if (bInitialized)
        {
            CoUninitialize();
        }
    }

    PComScope(const PComScope&) = delete;
    PComScope& operator=(const PComScope&) = delete;

private:
    bool bInitialized;
};

void SetDirectory(IFileDialog& Dialog, const PPath& Directory)
{
    // The shell does not take '/'.
    std::wstring Text = PWideString(Directory.ToString()).CStr();
    std::replace(Text.begin(), Text.end(), L'/', L'\\');
    ComPtr<IShellItem> Item;
    if (SUCCEEDED(SHCreateItemFromParsingName(Text.c_str(), nullptr, IID_PPV_ARGS(&Item))))
    {
        Dialog.SetFolder(Item.Get());
    }
}

HRESULT Show(IFileDialog& Dialog, PStringView Title, const PFileFilter& Filter, const PPath& Directory, PPath& OutFile)
{
    FILEOPENDIALOGOPTIONS Options = 0;
    Dialog.GetOptions(&Options);
    Dialog.SetOptions(Options | FOS_FORCEFILESYSTEM | FOS_NOCHANGEDIR);
    Dialog.SetTitle(PWideString(Title).CStr());
    const PWideString Name(Filter.Name);
    const PWideString Pattern("*" + Filter.Extension);
    const COMDLG_FILTERSPEC Spec = {Name.CStr(), Pattern.CStr()};
    Dialog.SetFileTypes(1, &Spec);

    // Without the dot.
    Dialog.SetDefaultExtension(PWideString(Filter.Extension).CStr() + 1);
    SetDirectory(Dialog, Directory);

    HRESULT Result = Dialog.Show(GetActiveWindow());
    ComPtr<IShellItem> Item;
    if (SUCCEEDED(Result))
    {
        Result = Dialog.GetResult(&Item);
    }
    PWSTR Path = nullptr;
    if (SUCCEEDED(Result))
    {
        Result = Item->GetDisplayName(SIGDN_FILESYSPATH, &Path);
    }
    if (SUCCEEDED(Result))
    {
        OutFile = PPath(PWideString::ToUtf8(Path));
        CoTaskMemFree(Path);
    }
    return Result;
}

PPath Run(
    const CLSID& Class,
    PStringView Title,
    const PFileFilter& Filter,
    const PPath& Directory,
    PStringView DefaultName = PStringView())
{
    const PComScope Com;
    PPath File;
    ComPtr<IFileDialog> Dialog;
    HRESULT Result = CoCreateInstance(Class, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&Dialog));
    if (SUCCEEDED(Result))
    {
        if (!DefaultName.IsEmpty())
        {
            Dialog->SetFileName(PWideString(DefaultName).CStr());
        }
        Result = Show(*Dialog.Get(), Title, Filter, Directory, File);
    }
    if (FAILED(Result) && Result != HRESULT_FROM_WIN32(ERROR_CANCELLED))
    {
        PE_LOG(LogCore, Error, "The file dialog failed: {}", PSystemMessage::Get(static_cast<uint32>(Result)));
    }
    return File;
}
}

PPath PFileDialog::Open(PStringView Title, const PFileFilter& Filter, const PPath& Directory)
{
    return Run(CLSID_FileOpenDialog, Title, Filter, Directory);
}

PPath PFileDialog::Save(PStringView Title, const PFileFilter& Filter, const PPath& Directory, PStringView DefaultName)
{
    return Run(CLSID_FileSaveDialog, Title, Filter, Directory, DefaultName);
}
