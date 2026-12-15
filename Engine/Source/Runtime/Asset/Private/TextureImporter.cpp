#include "Asset/TextureImporter.h"

#include "Asset/TextureData.h"
#include "Core/Platform/FileSystem.h"
#include "TextureCompiler.h"

#include <utility>

namespace
{
constexpr const char* UsageKey = "Usage";
constexpr const char* CompressKey = "Compress";
constexpr const char* FlipGreenKey = "FlipGreen";
constexpr const char* HdrExtension = ".hdr";
constexpr const char* TgaExtension = ".tga";

struct PContentInfo
{
    PTextureContent Content;
    const char* Name;
};

constexpr PContentInfo ContentInfos[] = {
    {PTextureContent::Color, "Color"},
    {PTextureContent::Data, "Data"},
    {PTextureContent::NormalMap, "NormalMap"},
    {PTextureContent::Hdr, "Hdr"},
};

bool HasExtension(const PPath& File, const char* Extension)
{
    return PStringView(File.GetExtension()).EqualsIgnoreCase(Extension);
}

PImageFileType GetFileType(const PPath& File)
{
    if (HasExtension(File, HdrExtension))
    {
        return PImageFileType::Hdr;
    }
    return HasExtension(File, TgaExtension) ? PImageFileType::Tga : PImageFileType::Wic;
}

// Returns nullptr if the name is unknown.
const PContentInfo* FindContentInfo(PStringView Name)
{
    for (const PContentInfo& Info : ContentInfos)
    {
        if (Name == Info.Name)
        {
            return &Info;
        }
    }
    return nullptr;
}
}

PTextureImporter::PTextureImporter(PJobQueue& InJobQueue) : JobQueue(InJobQueue)
{
}

PName PTextureImporter::GetName() const
{
    return "Texture";
}

int32 PTextureImporter::GetVersion() const
{
    return (Version << 16) | static_cast<int32>((PTextureCompiler::Version << 8) | PTextureData::FormatVersion);
}

PArray<PString> PTextureImporter::GetExtensions() const
{
    return {".png", ".jpg", ".jpeg", TgaExtension, HdrExtension};
}

PName PTextureImporter::GetSingleAssetType() const
{
    return PTextureData::TypeName;
}

PJsonValue PTextureImporter::MakeDefaultSettings(const PPath& SourceFile) const
{
    PJsonValue Settings = PJsonValue::MakeObject();
    const bool bHdr = HasExtension(SourceFile, HdrExtension);
    Settings.Set(UsageKey, bHdr ? "Hdr" : "Color");
    Settings.Set(CompressKey, !bHdr);
    Settings.Set(FlipGreenKey, false);
    return Settings;
}

PResult<PImportResult>
PTextureImporter::Import(const PPath& SourceFile, const PJsonValue& Settings, const std::atomic<bool>& bStop) const
{
    const PContentInfo* Info = FindContentInfo(Settings[UsageKey].GetString());
    if (!Info)
    {
        return PError{PString::Format("\"{}\" must be Color, Data, NormalMap or Hdr", UsageKey)};
    }
    for (const char* Key : {CompressKey, FlipGreenKey})
    {
        if (!Settings[Key].IsBool())
        {
            return PError{PString::Format("\"{}\" must be true or false", Key)};
        }
    }
    if (HasExtension(SourceFile, HdrExtension) != (Info->Content == PTextureContent::Hdr))
    {
        return PError{PString::Format("The usage {} does not fit this type of file", Info->Name)};
    }

    const PResult<PArray<uint8>> Bytes = PFileSystem::ReadBytes(SourceFile);
    if (!Bytes.IsOk())
    {
        return PError{Bytes.GetError()};
    }
    const PResult<PTextureData> Texture = PTextureCompiler::Compile(
        Bytes.GetValue().GetData(),
        static_cast<uint64>(Bytes.GetValue().Num()),
        GetFileType(SourceFile),
        Info->Content,
        Settings[CompressKey].GetBool(),
        Info->Content == PTextureContent::NormalMap && Settings[FlipGreenKey].GetBool(),
        SourceFile.ToString(),
        JobQueue,
        bStop);
    if (!Texture.IsOk())
    {
        return PError{Texture.GetError()};
    }

    const PTextureData& Data = Texture.GetValue();
    PImportedAsset Asset;
    Asset.Type = PTextureData::TypeName;
    Asset.Name = SourceFile.GetStem();
    Asset.CacheExtension = PTextureData::CacheExtension;
    Asset.Bytes = Data.Serialize();

    PImportResult Imported;
    Imported.Summary = PString::Format("{}x{} {}", Data.Width, Data.Height, PPixelFormatInfo::Get(Data.Format).Name);
    Imported.Assets.Add(std::move(Asset));
    return Imported;
}

PJsonValue PTextureImporter::MakeUsageSettings(PTextureContent Content)
{
    PJsonValue Settings = PJsonValue::MakeObject();
    for (const PContentInfo& Info : ContentInfos)
    {
        if (Info.Content == Content)
        {
            Settings.Set(UsageKey, Info.Name);
        }
    }
    return Settings;
}
