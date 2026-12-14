// fastgltf does not compile cleanly with /W4. It comes first, because C4244 is reported in a standard header, which
// sets its own warning level.
#pragma warning(push, 0)
#pragma warning(disable : 4244)
#include <fastgltf/core.hpp>
#include <fastgltf/tools.hpp>
#pragma warning(pop)

#include "Asset/GltfImporter.h"

#include "Asset/AnimationData.h"
#include "Asset/AssetLog.h"
#include "Asset/MeshData.h"
#include "Asset/ModelData.h"
#include "Asset/TextureData.h"
#include "Asset/TextureImporter.h"
#include "Core/Containers/Map.h"
#include "Core/Math/Matrix.h"
#include "Core/Platform/FileSystem.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>
#include <initializer_list>
#include <span>
#include <utility>
#include <variant>
#include <vector>

namespace
{
constexpr float CentimetersPerMeter = 100.0f;
constexpr const char* MaterialsKey = PGeneratedMaterial::SettingsKey;

// The images of the texture extensions cannot be read and the transforms are not applied, but the rest of such a file
// can be read.
constexpr fastgltf::Extensions SupportedExtensions = fastgltf::Extensions::KHR_mesh_quantization |
                                                     fastgltf::Extensions::KHR_materials_clearcoat |
                                                     fastgltf::Extensions::KHR_materials_emissive_strength |
                                                     fastgltf::Extensions::KHR_materials_pbrSpecularGlossiness |
                                                     fastgltf::Extensions::KHR_materials_sheen |
                                                     fastgltf::Extensions::KHR_texture_basisu |
                                                     fastgltf::Extensions::KHR_texture_transform |
                                                     fastgltf::Extensions::EXT_texture_webp;
constexpr const char* SupportedExtensionNames[] = {
    "KHR_mesh_quantization",
    "KHR_materials_clearcoat",
    "KHR_materials_emissive_strength",
    "KHR_materials_pbrSpecularGlossiness",
    "KHR_materials_sheen",
    "KHR_texture_basisu",
    "KHR_texture_transform",
    "EXT_texture_webp",
};

PStringView ToView(std::string_view Text)
{
    return PStringView(Text.data(), static_cast<int32>(Text.size()));
}

// glTF has +Z forward, +Y up and -X right. The engine has +X forward, +Z up and +Y right. This is a mirror.
PVector3 ToEngineAxes(float X, float Y, float Z)
{
    return {Z, -X, Y};
}

// The JSON of a .gltf or a .glb.
PStringView GetJsonText(const PArray<uint8>& Bytes)
{
    constexpr int32 LengthOffset = 12;
    constexpr int32 JsonOffset = 20;
    const char* Text = reinterpret_cast<const char*>(Bytes.GetData());
    if (Bytes.Num() < JsonOffset || !PStringView(Text, Bytes.Num()).StartsWith("glTF"))
    {
        return PStringView(Text, Bytes.Num());
    }
    uint32 Length = 0;
    std::memcpy(&Length, Bytes.GetData() + LengthOffset, sizeof(Length));
    return PStringView(Text + JsonOffset, static_cast<int32>(std::min<int64>(Length, Bytes.Num() - JsonOffset)));
}

// fastgltf does not tell which extensions are missing.
PString GetUnsupportedExtensions(const PArray<uint8>& Bytes)
{
    PString Names;
    const PResult<PJsonValue> Json = PJson::Parse(GetJsonText(Bytes));
    if (!Json.IsOk())
    {
        return Names;
    }
    const PJsonValue& Required = Json.GetValue()["extensionsRequired"];
    for (int32 Index = 0; Required.IsArray() && Index < Required.Num(); ++Index)
    {
        const PString Name = Required[Index].GetString();
        bool bSupported = false;
        for (const char* Supported : SupportedExtensionNames)
        {
            bSupported |= Name == Supported;
        }
        if (!bSupported)
        {
            Names += Names.IsEmpty() ? "" : ", ";
            Names += Name;
        }
    }
    return Names;
}

PPath GetLocalFile(const PPath& SourceFile, const fastgltf::URIView& Uri)
{
    // fspath() throws if the text is not UTF-8.
    const std::string RelativePath = fastgltf::decodePercents(Uri.path());
    return (SourceFile.GetParent() / PPath(ToView(RelativePath))).GetNormalized();
}

// The bytes of the .bin files. The asset points into them.
struct PExternalBuffers
{
    PArray<PArray<uint8>> Bytes;
    PArray<PImportDependency> Files;
};

// The LoadExternalBuffers option of fastgltf would drop the paths of the files.
PResult<void> LoadExternalBuffers(const PPath& SourceFile, fastgltf::Asset& Asset, PExternalBuffers& OutBuffers)
{
    for (fastgltf::Buffer& Buffer : Asset.buffers)
    {
        const fastgltf::sources::URI* Source = std::get_if<fastgltf::sources::URI>(&Buffer.data);
        if (!Source)
        {
            continue;
        }
        if (!Source->uri->isLocalPath())
        {
            return PError{PString::Format("A buffer is not a local file: {}", ToView(Source->uri->string()))};
        }
        const PPath File = GetLocalFile(SourceFile, *Source->uri);
        const PResult<PFileInfo> Info = PFileSystem::GetFileInfo(File);
        if (!Info.IsOk())
        {
            return PError{Info.GetError()};
        }
        PResult<PArray<uint8>> Read = PFileSystem::ReadBytes(File);
        if (!Read.IsOk())
        {
            return PError{Read.GetError()};
        }
        const PArray<uint8>& Bytes = OutBuffers.Bytes.Emplace(std::move(Read.GetValue()));
        const size_t Size = static_cast<size_t>(Bytes.Num());
        if (Size < Buffer.byteLength)
        {
            return PError{PString::Format("{} has {} bytes instead of {}", File, Size, Buffer.byteLength)};
        }
        OutBuffers.Files.Add({File, Info.GetValue()});
        const std::span<const std::byte> View(reinterpret_cast<const std::byte*>(Bytes.GetData()), Size);
        Buffer.data = fastgltf::sources::ByteView{View};
    }
    return {};
}

template <typename SourceType, typename T, typename ConvertType>
void AppendValues(
    const fastgltf::Asset& Asset, const fastgltf::Accessor& Accessor, PArray<T>& OutItems, ConvertType Convert)
{
    const int32 First = OutItems.Num();
    OutItems.SetNum(First + static_cast<int32>(Accessor.count));
    T* Next = OutItems.GetData() + First;
    fastgltf::iterateAccessor<SourceType>(
        Asset,
        Accessor,
        [&Next, &Convert](const SourceType& Value)
        {
            *Next++ = Convert(Value);
        });
}

template <typename T>
void AppendCopies(PArray<T>& OutItems, int32 Count, const T& Value)
{
    for (int32 Index = 0; Index < Count; ++Index)
    {
        OutItems.Add(Value);
    }
}

const fastgltf::Accessor*
FindAttribute(const fastgltf::Asset& Asset, const fastgltf::Primitive& Primitive, std::string_view Name)
{
    const auto Found = Primitive.findAttribute(Name);
    return Found != Primitive.attributes.end() ? &Asset.accessors[Found->accessorIndex] : nullptr;
}

// The slot of the primitives with the material.
PString GetMaterialName(const fastgltf::Asset& Asset, size_t Index)
{
    const auto& Name = Asset.materials[Index].name;
    return Name.empty() ? PString::Format("Material_{}", Index) : PString(ToView(Name));
}

class PMeshBuilder
{
public:
    PMeshBuilder(const fastgltf::Asset& InAsset, const fastgltf::Mesh& InSource, const PString& InLogName)
        : Asset(InAsset),
          Source(InSource),
          LogName(InLogName)
    {
    }

    // A mesh without triangles has no sections.
    PResult<PMeshData> Build()
    {
        for (const fastgltf::Primitive& Primitive : Source.primitives)
        {
            if (IsUsable(Primitive))
            {
                const bool bTexCoords = FindAttribute(Asset, Primitive, "TEXCOORD_0") != nullptr;
                bHasTangents |= bTexCoords || FindAttribute(Asset, Primitive, "TANGENT") != nullptr;
                bHasTexCoords |= bTexCoords;
                bHasColors |= FindAttribute(Asset, Primitive, "COLOR_0") != nullptr;
            }
        }
        for (size_t Index = 0; Index < Source.primitives.size(); ++Index)
        {
            const fastgltf::Primitive& Primitive = Source.primitives[Index];
            if (!IsUsable(Primitive))
            {
                PE_LOG(LogAsset, Warning, "{}: Skipped primitive {}, which is not a triangle list", LogName, Index);
                continue;
            }
            const PResult<void> Added = AddPrimitive(Primitive);
            if (!Added.IsOk())
            {
                return PError{PString::Format("{}, primitive {}: {}", LogName, Index, Added.GetError())};
            }
        }
        if (bComputedNormals)
        {
            PE_LOG(LogAsset, Warning, "{}: Computed smooth normals, because the source has none", LogName);
        }
        ComputeBounds();
        return std::move(Mesh);
    }

private:
    bool IsUsable(const fastgltf::Primitive& Primitive) const
    {
        return Primitive.type == fastgltf::PrimitiveType::Triangles && FindAttribute(Asset, Primitive, "POSITION");
    }

    PResult<void> AddPrimitive(const fastgltf::Primitive& Primitive)
    {
        const fastgltf::Accessor& Positions = *FindAttribute(Asset, Primitive, "POSITION");
        const int32 FirstVertex = Mesh.Positions.Num();
        if (Positions.count > static_cast<size_t>(INT32_MAX - FirstVertex))
        {
            return PError{"Too many vertices"};
        }
        for (const fastgltf::Attribute& Attribute : Primitive.attributes)
        {
            if (Asset.accessors[Attribute.accessorIndex].count != Positions.count)
            {
                return PError{PString::Format("{} and POSITION have different counts", ToView(Attribute.name))};
            }
        }

        const int32 FirstIndex = Mesh.Indices.Num();
        const PResult<void> Added = AddIndices(Primitive, static_cast<uint32>(Positions.count));
        if (!Added.IsOk())
        {
            return Added;
        }
        AddVertices(Primitive, Positions);
        if (!FindAttribute(Asset, Primitive, "NORMAL"))
        {
            ComputeNormals(FirstVertex, FirstIndex);
        }
        if (!FindAttribute(Asset, Primitive, "TANGENT") && FindAttribute(Asset, Primitive, "TEXCOORD_0"))
        {
            Mesh.ComputeTangents(FirstVertex, FirstIndex);
        }

        PMeshSection Section;
        Section.MaterialSlot = GetSlotName(Primitive);
        Section.FirstIndex = static_cast<uint32>(FirstIndex);
        Section.IndexCount = static_cast<uint32>(Mesh.Indices.Num() - FirstIndex);
        Mesh.Sections.Add(std::move(Section));
        return {};
    }

    // Call it before the vertices of the primitive are added.
    PResult<void> AddIndices(const fastgltf::Primitive& Primitive, uint32 VertexCount)
    {
        const fastgltf::Accessor* Accessor = nullptr;
        if (Primitive.indicesAccessor.has_value())
        {
            Accessor = &Asset.accessors[*Primitive.indicesAccessor];
            if (Accessor->type != fastgltf::AccessorType::Scalar)
            {
                return PError{"The indices are not scalars"};
            }
        }

        const int32 FirstIndex = Mesh.Indices.Num();
        const size_t Count = Accessor ? Accessor->count : VertexCount;
        if (Count % 3 != 0 || Count > static_cast<size_t>(INT32_MAX - FirstIndex))
        {
            return PError{PString::Format("{} indices cannot make triangles", Count)};
        }
        if (Accessor)
        {
            AppendValues<uint32>(
                Asset,
                *Accessor,
                Mesh.Indices,
                [](uint32 Index)
                {
                    return Index;
                });
        }
        else
        {
            for (uint32 Index = 0; Index < VertexCount; ++Index)
            {
                Mesh.Indices.Add(Index);
            }
        }

        const uint32 FirstVertex = static_cast<uint32>(Mesh.Positions.Num());
        for (int32 Index = FirstIndex; Index < Mesh.Indices.Num(); ++Index)
        {
            if (Mesh.Indices[Index] >= VertexCount)
            {
                return PError{PString::Format("The index {} is out of {} vertices", Mesh.Indices[Index], VertexCount)};
            }
            Mesh.Indices[Index] += FirstVertex;
        }

        // The mirror turned the triangles around.
        for (int32 Index = FirstIndex; Index < Mesh.Indices.Num(); Index += 3)
        {
            std::swap(Mesh.Indices[Index + 1], Mesh.Indices[Index + 2]);
        }
        return {};
    }

    void AddVertices(const fastgltf::Primitive& Primitive, const fastgltf::Accessor& Positions)
    {
        using namespace fastgltf::math;

        const int32 Count = static_cast<int32>(Positions.count);
        AppendValues<fvec3>(
            Asset,
            Positions,
            Mesh.Positions,
            [](const fvec3& Value)
            {
                return ToEngineAxes(Value.x(), Value.y(), Value.z()) * CentimetersPerMeter;
            });

        if (const fastgltf::Accessor* Normals = FindAttribute(Asset, Primitive, "NORMAL"))
        {
            AppendValues<fvec3>(
                Asset,
                *Normals,
                Mesh.Normals,
                [](const fvec3& Value)
                {
                    return ToEngineAxes(Value.x(), Value.y(), Value.z());
                });
        }

        if (const fastgltf::Accessor* Tangents = FindAttribute(Asset, Primitive, "TANGENT"))
        {
            AppendValues<fvec4>(
                Asset,
                *Tangents,
                Mesh.Tangents,
                [](const fvec4& Value)
                {
                    // The mirror flips the cross product that makes the bitangent.
                    const PVector3 Direction = ToEngineAxes(Value.x(), Value.y(), Value.z());
                    return PVector4{Direction.X, Direction.Y, Direction.Z, -Value.w()};
                });
        }
        else if (bHasTangents)
        {
            AppendCopies(Mesh.Tangents, Count, PVector4{1.0f, 0.0f, 0.0f, 1.0f});
        }

        if (const fastgltf::Accessor* TexCoords = FindAttribute(Asset, Primitive, "TEXCOORD_0"))
        {
            AppendValues<fvec2>(
                Asset,
                *TexCoords,
                Mesh.TexCoords,
                [](const fvec2& Value)
                {
                    return PVector2{Value.x(), Value.y()};
                });
        }
        else if (bHasTexCoords)
        {
            AppendCopies(Mesh.TexCoords, Count, PVector2());
        }

        const fastgltf::Accessor* Colors = FindAttribute(Asset, Primitive, "COLOR_0");
        if (Colors && Colors->type == fastgltf::AccessorType::Vec3)
        {
            AppendValues<fvec3>(
                Asset,
                *Colors,
                Mesh.Colors,
                [](const fvec3& Value)
                {
                    return PLinearColor{Value.x(), Value.y(), Value.z(), 1.0f};
                });
        }
        else if (Colors)
        {
            AppendValues<fvec4>(
                Asset,
                *Colors,
                Mesh.Colors,
                [](const fvec4& Value)
                {
                    return PLinearColor{Value.x(), Value.y(), Value.z(), Value.w()};
                });
        }
        else if (bHasColors)
        {
            AppendCopies(Mesh.Colors, Count, PLinearColor{1.0f, 1.0f, 1.0f, 1.0f});
        }
    }

    // For the vertices and triangles from these to the end.
    void ComputeNormals(int32 FirstVertex, int32 FirstIndex)
    {
        bComputedNormals = true;
        Mesh.Normals.SetNum(Mesh.Positions.Num());
        for (int32 Index = FirstIndex; Index < Mesh.Indices.Num(); Index += 3)
        {
            const uint32* Triangle = &Mesh.Indices[Index];
            const PVector3& Origin = Mesh.Positions[static_cast<int32>(Triangle[0])];
            const PVector3 EdgeA = Mesh.Positions[static_cast<int32>(Triangle[1])] - Origin;
            const PVector3 EdgeB = Mesh.Positions[static_cast<int32>(Triangle[2])] - Origin;

            // Its length is twice the area.
            const PVector3 Normal = PVector3::Cross(EdgeA, EdgeB);
            for (int32 Corner = 0; Corner < 3; ++Corner)
            {
                Mesh.Normals[static_cast<int32>(Triangle[Corner])] += Normal;
            }
        }
        for (int32 Vertex = FirstVertex; Vertex < Mesh.Normals.Num(); ++Vertex)
        {
            // GetNormalized() gives zero for tiny triangles.
            PVector3& Normal = Mesh.Normals[Vertex];
            const float Length = Normal.GetLength();
            Normal = Length > 0.0f ? Normal / Length : PVector3::Up;
        }
    }

    void ComputeBounds()
    {
        if (Mesh.Positions.IsEmpty())
        {
            return;
        }
        Mesh.BoundsMin = Mesh.Positions[0];
        Mesh.BoundsMax = Mesh.Positions[0];
        for (const PVector3& Position : Mesh.Positions)
        {
            Mesh.BoundsMin.X = std::min(Mesh.BoundsMin.X, Position.X);
            Mesh.BoundsMin.Y = std::min(Mesh.BoundsMin.Y, Position.Y);
            Mesh.BoundsMin.Z = std::min(Mesh.BoundsMin.Z, Position.Z);
            Mesh.BoundsMax.X = std::max(Mesh.BoundsMax.X, Position.X);
            Mesh.BoundsMax.Y = std::max(Mesh.BoundsMax.Y, Position.Y);
            Mesh.BoundsMax.Z = std::max(Mesh.BoundsMax.Z, Position.Z);
        }
    }

    PString GetSlotName(const fastgltf::Primitive& Primitive) const
    {
        if (!Primitive.materialIndex.has_value())
        {
            return "Default";
        }
        return GetMaterialName(Asset, *Primitive.materialIndex);
    }

    const fastgltf::Asset& Asset;
    const fastgltf::Mesh& Source;
    const PString& LogName;
    PMeshData Mesh;
    bool bHasTangents = false;
    bool bHasTexCoords = false;
    bool bHasColors = false;
    bool bComputedNormals = false;
};

// Each name appears once.
template <typename T>
PArray<PString> MakeNames(const T& Items, const char* DefaultName)
{
    PArray<PString> Names;
    PMap<PString, int32> Used;
    for (size_t Index = 0; Index < Items.size(); ++Index)
    {
        const auto& SourceName = Items[Index].name;
        PString Name = SourceName.empty() ? PString::Format("{}_{}", DefaultName, Index) : PString(ToView(SourceName));
        while (Used.Contains(Name))
        {
            Name += PString::Format("_{}", Index);
        }
        Used.Add(Name, static_cast<int32>(Index));
        Names.Add(std::move(Name));
    }
    return Names;
}

// IndexNone if there is no texture. An image that needs an extension only counts if the texture has no other.
template <typename InfoType>
int32 GetImageIndex(const fastgltf::Asset& Asset, const InfoType& Info)
{
    // fastgltf checks the index of the texture only for the slots that are not from an extension.
    if (!Info.has_value() || Info->textureIndex >= Asset.textures.size())
    {
        return IndexNone;
    }
    const fastgltf::Texture& Texture = Asset.textures[Info->textureIndex];
    for (const auto& ImageIndex : {Texture.imageIndex, Texture.webpImageIndex, Texture.basisuImageIndex})
    {
        if (ImageIndex.has_value() && *ImageIndex < Asset.images.size())
        {
            return static_cast<int32>(*ImageIndex);
        }
    }
    return IndexNone;
}

bool HasCoat(const fastgltf::Material& Material)
{
    return Material.clearcoat && Material.clearcoat->clearcoatFactor > 0.0f;
}

bool HasFuzz(const fastgltf::Material& Material)
{
    if (!Material.sheen)
    {
        return false;
    }
    const auto& Color = Material.sheen->sheenColorFactor;
    return Color.x() > 0.0f || Color.y() > 0.0f || Color.z() > 0.0f;
}

// Settings for the texture importer from the slots of the materials that use each image. Null for an unused image.
PArray<PJsonValue>
MakeImageSettings(const fastgltf::Asset& Asset, const PPath& SourceFile, const PArray<PString>& ImageNames)
{
    struct PUsage
    {
        PTextureContent Content = PTextureContent::Color;
        bool bUsed = false;
        bool bConflict = false;
    };
    PArray<PUsage> Usages;
    Usages.SetNum(ImageNames.Num());
    const auto AddUsage = [&Asset, &Usages](const auto& Info, PTextureContent Content)
    {
        const int32 ImageIndex = GetImageIndex(Asset, Info);
        if (ImageIndex == IndexNone)
        {
            return;
        }
        PUsage& Usage = Usages[ImageIndex];
        if (!Usage.bUsed)
        {
            Usage.Content = Content;
            Usage.bUsed = true;
        }
        Usage.bConflict |= Usage.Content != Content;
    };
    for (const fastgltf::Material& Material : Asset.materials)
    {
        // Only the textures that PMaterialBuilder copies.
        if (Material.specularGlossiness)
        {
            AddUsage(Material.specularGlossiness->diffuseTexture, PTextureContent::Color);
            AddUsage(Material.specularGlossiness->specularGlossinessTexture, PTextureContent::Color);
        }
        else
        {
            AddUsage(Material.pbrData.baseColorTexture, PTextureContent::Color);
            AddUsage(Material.pbrData.metallicRoughnessTexture, PTextureContent::Data);
        }
        AddUsage(Material.normalTexture, PTextureContent::NormalMap);
        AddUsage(Material.occlusionTexture, PTextureContent::Data);
        AddUsage(Material.emissiveTexture, PTextureContent::Color);
        if (!Material.specularGlossiness && HasCoat(Material))
        {
            AddUsage(Material.clearcoat->clearcoatTexture, PTextureContent::Data);
            AddUsage(Material.clearcoat->clearcoatRoughnessTexture, PTextureContent::Data);
            AddUsage(Material.clearcoat->clearcoatNormalTexture, PTextureContent::NormalMap);
        }
        if (!Material.specularGlossiness && HasFuzz(Material))
        {
            // The roughness is in alpha, which is linear, and often in the image of the color.
            AddUsage(Material.sheen->sheenColorTexture, PTextureContent::Color);
            AddUsage(Material.sheen->sheenRoughnessTexture, PTextureContent::Color);
        }
    }

    PArray<PJsonValue> Settings;
    for (int32 Index = 0; Index < Usages.Num(); ++Index)
    {
        if (Usages[Index].bConflict)
        {
            PE_LOG(
                LogAsset,
                Warning,
                "{}, image {}: Materials use it for different things. Using the first one",
                SourceFile,
                ImageNames[Index]);
        }
        Settings.Add(Usages[Index].bUsed ? PTextureImporter::MakeUsageSettings(Usages[Index].Content) : PJsonValue());
    }
    return Settings;
}

// Empty if the data is not in the file or was not loaded.
std::span<const std::byte> GetBytes(const fastgltf::DataSource& Source)
{
    if (const auto* Array = std::get_if<fastgltf::sources::Array>(&Source))
    {
        return {Array->bytes.data(), Array->bytes.size()};
    }
    if (const auto* Vector = std::get_if<fastgltf::sources::Vector>(&Source))
    {
        return Vector->bytes;
    }
    const auto* View = std::get_if<fastgltf::sources::ByteView>(&Source);
    return View ? View->bytes : std::span<const std::byte>();
}

// Empty if the buffer has fewer bytes than it declares, which fastgltf does not check.
std::span<const std::byte> GetImageBytes(const fastgltf::Asset& Asset, const fastgltf::Image& Image)
{
    const auto* Source = std::get_if<fastgltf::sources::BufferView>(&Image.data);
    if (!Source)
    {
        return GetBytes(Image.data);
    }
    const fastgltf::BufferView& View = Asset.bufferViews[Source->bufferViewIndex];
    const std::span<const std::byte> Bytes = GetBytes(Asset.buffers[View.bufferIndex].data);
    if (View.byteOffset > Bytes.size() || View.byteLength > Bytes.size() - View.byteOffset)
    {
        return {};
    }
    return Bytes.subspan(View.byteOffset, View.byteLength);
}

// Empty if it is not a PNG or a JPEG.
const char* GetImageExtension(std::span<const std::byte> Bytes)
{
    constexpr uint8 Png[] = {0x89, 'P', 'N', 'G'};
    constexpr uint8 Jpeg[] = {0xFF, 0xD8, 0xFF};
    if (Bytes.size() > sizeof(Png) && std::memcmp(Bytes.data(), Png, sizeof(Png)) == 0)
    {
        return ".png";
    }
    return Bytes.size() > sizeof(Jpeg) && std::memcmp(Bytes.data(), Jpeg, sizeof(Jpeg)) == 0 ? ".jpg" : "";
}

// Blender names an image after its file, with the extension.
PString MakeFileName(PStringView ImageName)
{
    for (const char* Extension : {".png", ".jpg", ".jpeg", ".tga", ".bmp", ".tif", ".tiff", ".webp", ".exr", ".hdr"})
    {
        const int32 Length = ImageName.Length() - PStringView(Extension).Length();
        if (Length > 0 && ImageName.RightChop(Length).EqualsIgnoreCase(Extension))
        {
            ImageName = PStringView(ImageName.GetData(), Length);
            break;
        }
    }

    PString Name;
    for (const char& Character : ImageName)
    {
        const bool bInvalid = static_cast<uint8>(Character) < ' ' || std::strchr("<>:\"/\\|?*", Character);
        Name.Append(bInvalid ? PStringView("_") : PStringView(&Character, 1));
    }
    return Name;
}

// Where the importer finds an image. Neither is set for an image that cannot be read.
struct PImageSource
{
    // Into PImportResult::ExtractedFiles.
    int32 ExtractedFile = IndexNone;
    PPath File;
};

// Extracts the images inside the file. Skips the types that cannot be read, with a warning.
// Returns one source for each image.
PArray<PImageSource> AddImages(const fastgltf::Asset& Asset, const PPath& SourceFile, PImportResult& Result)
{
    const PArray<PString> Names = MakeNames(Asset.images, "Image");
    PArray<PJsonValue> Settings = MakeImageSettings(Asset, SourceFile, Names);
    PArray<PImageSource> Sources;
    for (int32 Index = 0; Index < Names.Num(); ++Index)
    {
        PImageSource& ImageSource = Sources.Emplace();
        const fastgltf::Image& Image = Asset.images[static_cast<size_t>(Index)];
        if (const auto* Source = std::get_if<fastgltf::sources::URI>(&Image.data))
        {
            if (!Source->uri->isLocalPath())
            {
                PE_LOG(
                    LogAsset,
                    Warning,
                    "{}, image {}: Skipped, because {} is not a relative path",
                    SourceFile,
                    Names[Index],
                    ToView(Source->uri->string()));
                continue;
            }

            // The .pmeta and the references get the name.
            ImageSource.File = PFileSystem::GetPathOnDisk(GetLocalFile(SourceFile, *Source->uri));
            if (!Settings[Index].IsNull())
            {
                Result.Suggestions.Add({ImageSource.File, std::move(Settings[Index])});
            }
            continue;
        }
        const std::span<const std::byte> Bytes = GetImageBytes(Asset, Image);
        PExtractedFile File;
        File.Extension = GetImageExtension(Bytes);
        if (File.Extension.IsEmpty())
        {
            PE_LOG(
                LogAsset,
                Warning,
                "{}, image {}: Skipped, because it is not a PNG or a JPEG",
                SourceFile,
                Names[Index]);
            continue;
        }
        File.BaseName = SourceFile.GetStem() + "_" + MakeFileName(Names[Index]);
        File.Bytes.SetNum(static_cast<int32>(Bytes.size()));
        std::memcpy(File.Bytes.GetData(), Bytes.data(), Bytes.size());
        File.SuggestedSettings = std::move(Settings[Index]);
        ImageSource.ExtractedFile = Result.ExtractedFiles.Add(std::move(File));
    }
    return Sources;
}

// The names of the files of the materials, without the extension. Each name appears once, whatever its case.
PArray<PString> MakeMaterialFileNames(const fastgltf::Asset& Asset, const PPath& SourceFile)
{
    PArray<PString> Names;
    const auto IsTaken = [&Names](const PString& Name)
    {
        for (const PString& Other : Names)
        {
            if (PStringView(Name).EqualsIgnoreCase(Other))
            {
                return true;
            }
        }
        return false;
    };
    for (size_t Index = 0; Index < Asset.materials.size(); ++Index)
    {
        PString Name = SourceFile.GetStem() + "_" + MakeFileName(GetMaterialName(Asset, Index));
        while (IsTaken(Name))
        {
            Name += PString::Format("_{}", Index);
        }
        Names.Add(std::move(Name));
    }
    return Names;
}

// Copies one material of a glTF to the surface of the engine that has its values.
class PMaterialBuilder
{
public:
    PMaterialBuilder(const fastgltf::Asset& InAsset, const PArray<PImageSource>& InImages, const PString& InLogName)
        : Asset(InAsset),
          Images(InImages),
          LogName(InLogName)
    {
    }

    PGeneratedMaterial Build(const fastgltf::Material& Source)
    {
        AddParameters(Source);
        AddBlendMode(Source);
        Material.Data.bTwoSided = Source.doubleSided;
        if (bTransformed)
        {
            PE_LOG(LogAsset, Warning, "{}: The transforms of its textures are not applied", LogName);
        }
        return std::move(Material);
    }

private:
    void AddParameters(const fastgltf::Material& Source)
    {
        const bool bCoat = HasCoat(Source);
        const bool bFuzz = HasFuzz(Source);
        if (Source.specularGlossiness)
        {
            Material.Data.Surface = "/Engine/Shaders/Surfaces/SpecularGlossiness.hlsl";
            AddSpecularGlossiness(*Source.specularGlossiness);
            AddCommon(Source);
            if (bCoat || bFuzz)
            {
                PE_LOG(
                    LogAsset,
                    Warning,
                    "{}: Its clear coat or sheen is not used, because it is a specular-glossiness material",
                    LogName);
            }
            return;
        }

        const bool bLayers = bCoat || bFuzz;
        Material.Data.Surface = bLayers ? "/Engine/Shaders/Surfaces/StandardCoatFuzz.hlsl"
                                        : "/Engine/Shaders/Surfaces/Standard.hlsl";
        AddMetallicRoughness(Source.pbrData);
        AddCommon(Source);
        if (bCoat)
        {
            AddCoat(*Source.clearcoat);
        }
        if (bFuzz)
        {
            AddFuzz(*Source.sheen);
        }
    }

    void AddMetallicRoughness(const fastgltf::PBRData& Source)
    {
        const auto& BaseColor = Source.baseColorFactor;
        AddValue("BaseColor", {BaseColor.x(), BaseColor.y(), BaseColor.z(), BaseColor.w()});
        AddValue("Metallic", {Source.metallicFactor});
        AddValue("Roughness", {Source.roughnessFactor});
        AddTexture("BaseColorTexture", Source.baseColorTexture);
        AddTexture("MetallicRoughnessTexture", Source.metallicRoughnessTexture);
    }

    void AddSpecularGlossiness(const fastgltf::MaterialSpecularGlossiness& Source)
    {
        const auto& Diffuse = Source.diffuseFactor;
        const auto& Specular = Source.specularFactor;
        AddValue("Diffuse", {Diffuse.x(), Diffuse.y(), Diffuse.z(), Diffuse.w()});
        AddValue("Specular", {Specular.x(), Specular.y(), Specular.z()});
        AddValue("Glossiness", {Source.glossinessFactor});
        AddTexture("DiffuseTexture", Source.diffuseTexture);
        AddTexture("SpecularGlossinessTexture", Source.specularGlossinessTexture);
    }

    void AddCoat(const fastgltf::MaterialClearcoat& Source)
    {
        const auto& Normal = Source.clearcoatNormalTexture;
        AddValue("Coat", {Source.clearcoatFactor});
        AddValue("CoatRoughness", {Source.clearcoatRoughnessFactor});
        AddValue("CoatNormalScale", {Normal.has_value() ? Normal->scale : 1.0f});
        AddTexture("CoatTexture", Source.clearcoatTexture);
        AddTexture("CoatRoughnessTexture", Source.clearcoatRoughnessTexture);
        AddTexture("CoatNormalTexture", Normal);
    }

    void AddFuzz(const fastgltf::MaterialSheen& Source)
    {
        const auto& Color = Source.sheenColorFactor;
        AddValue("FuzzColor", {Color.x(), Color.y(), Color.z()});
        AddValue("FuzzRoughness", {Source.sheenRoughnessFactor});
        AddTexture("FuzzColorTexture", Source.sheenColorTexture);
        AddTexture("FuzzRoughnessTexture", Source.sheenRoughnessTexture);
    }

    // What every surface of the engine has.
    void AddCommon(const fastgltf::Material& Source)
    {
        AddValue("NormalScale", {Source.normalTexture.has_value() ? Source.normalTexture->scale : 1.0f});
        AddValue("OcclusionStrength", {Source.occlusionTexture.has_value() ? Source.occlusionTexture->strength : 1.0f});
        const float Strength = Source.emissiveStrength;
        const auto& Emissive = Source.emissiveFactor;
        AddValue("Emissive", {Emissive.x() * Strength, Emissive.y() * Strength, Emissive.z() * Strength});
        AddTexture("NormalTexture", Source.normalTexture);
        AddTexture("OcclusionTexture", Source.occlusionTexture);
        AddTexture("EmissiveTexture", Source.emissiveTexture);
    }

    void AddBlendMode(const fastgltf::Material& Source)
    {
        if (Source.alphaMode == fastgltf::AlphaMode::Mask)
        {
            Material.Data.BlendMode = PBlendMode::Masked;
            Material.Data.AlphaCutoff = Source.alphaCutoff;
        }
        else if (Source.alphaMode == fastgltf::AlphaMode::Blend)
        {
            Material.Data.BlendMode = PBlendMode::Translucent;
        }
    }

    void AddValue(const char* Name, std::initializer_list<float> Components)
    {
        PMaterialValue Value;
        Value.Name = Name;
        for (const float Component : Components)
        {
            // The shortest decimal, because people read the file.
            Value.Components.Add(PJsonValue(Component).GetNumber());
        }
        Material.Data.Values.Add(std::move(Value));
    }

    // Leaves out an image that cannot be read.
    template <typename InfoType>
    void AddTexture(const char* Name, const InfoType& Info)
    {
        const int32 ImageIndex = GetImageIndex(Asset, Info);
        if (ImageIndex == IndexNone)
        {
            return;
        }
        const PImageSource& Image = Images[ImageIndex];
        if (Image.ExtractedFile == IndexNone && Image.File.IsEmpty())
        {
            return;
        }
        size_t TexCoordIndex = Info->texCoordIndex;
        if (Info->transform)
        {
            const fastgltf::TextureTransform& Transform = *Info->transform;
            TexCoordIndex = Transform.texCoordIndex.value_or(TexCoordIndex);
            bTransformed |= Transform.rotation != 0.0f || Transform.uvOffset != fastgltf::math::nvec2(0.0f) ||
                            Transform.uvScale != fastgltf::math::nvec2(1.0f);
        }
        if (TexCoordIndex != 0)
        {
            PE_LOG(
                LogAsset,
                Warning,
                "{}: {} uses TEXCOORD_{}, but meshes only have TEXCOORD_0",
                LogName,
                Name,
                TexCoordIndex);
        }
        Material.Textures.Add({Name, Image.ExtractedFile, Image.File});
    }

    const fastgltf::Asset& Asset;
    const PArray<PImageSource>& Images;
    const PString& LogName;
    PGeneratedMaterial Material;
    bool bTransformed = false;
};

// Generates the materials of the slots that have none.
void AddMaterials(
    const fastgltf::Asset& Asset,
    const PPath& SourceFile,
    const PMap<PString, PAssetReference>& Assigned,
    const PArray<PImageSource>& Images,
    PImportResult& Result)
{
    const PArray<PString> FileNames = MakeMaterialFileNames(Asset, SourceFile);
    PArray<PString> Slots;
    for (int32 Index = 0; Index < FileNames.Num(); ++Index)
    {
        const PString Slot = GetMaterialName(Asset, static_cast<size_t>(Index));
        if (Assigned.Contains(Slot))
        {
            continue;
        }
        const PString LogName = PString::Format("{}, material {}", SourceFile, Slot);
        if (Slots.Contains(Slot))
        {
            PE_LOG(LogAsset, Warning, "{}: Skipped, because another material has the name", LogName);
            continue;
        }
        Slots.Add(Slot);
        PMaterialBuilder Builder(Asset, Images, LogName);
        PGeneratedMaterial Material = Builder.Build(Asset.materials[static_cast<size_t>(Index)]);
        Material.Slot = Slot;
        Material.BaseName = FileNames[Index];
        Result.Materials.Add(std::move(Material));
    }
}

fastgltf::TRS GetLocalTransform(const fastgltf::Node& Node)
{
    if (const fastgltf::TRS* Transform = std::get_if<fastgltf::TRS>(&Node.transform))
    {
        return *Transform;
    }

    // fastgltf ignores that a matrix can mirror, so the mirror is taken out first and goes to the scale.
    fastgltf::math::nmat4x4 Matrix = std::get<fastgltf::math::nmat4x4>(Node.transform);
    const float Sign = fastgltf::math::determinant(Matrix) < 0.0f ? -1.0f : 1.0f;
    Matrix.col(0) *= Sign;
    fastgltf::TRS Transform;
    fastgltf::math::decomposeTransformMatrix(Matrix, Transform.scale, Transform.rotation, Transform.translation);

    // fastgltf finds the wrong axis for some turns of 180 degrees. It leaves the rotation out if a scale is zero.
    if (Transform.scale.x() > 0.0f && Transform.scale.y() > 0.0f && Transform.scale.z() > 0.0f)
    {
        PMatrix Axes;
        for (int32 Row = 0; Row < 3; ++Row)
        {
            for (int32 Column = 0; Column < 3; ++Column)
            {
                Axes.M[Row][Column] = Matrix.col(Row)[Column] / Transform.scale[Row];
            }
        }
        const PQuaternion Rotation = Axes.GetRotation();
        Transform.rotation = fastgltf::math::fquat(Rotation.X, Rotation.Y, Rotation.Z, Rotation.W);
    }
    Transform.scale.x() *= Sign;
    return Transform;
}

PVector3 ToEngineTranslation(float X, float Y, float Z)
{
    return ToEngineAxes(X, Y, Z) * CentimetersPerMeter;
}

PQuaternion ToEngineRotation(float X, float Y, float Z, float W)
{
    // The axis changes like a direction. The angle changes its sign, because the mirror turns rotations around.
    const PVector3 Axis = -ToEngineAxes(X, Y, Z);
    return {Axis.X, Axis.Y, Axis.Z, W};
}

PVector3 ToEngineScale(float X, float Y, float Z)
{
    return {Z, X, Y};
}

PTransform ToEngineTransform(const fastgltf::TRS& Source)
{
    const auto& Translation = Source.translation;
    const auto& Rotation = Source.rotation;
    const auto& Scale = Source.scale;
    PTransform Transform;
    Transform.Translation = ToEngineTranslation(Translation.x(), Translation.y(), Translation.z());
    Transform.Rotation = ToEngineRotation(Rotation.x(), Rotation.y(), Rotation.z(), Rotation.w()).GetNormalized();
    Transform.Scale = ToEngineScale(Scale.x(), Scale.y(), Scale.z());
    return Transform;
}

// The nodes of the default scene, or of the first scene if there is no default. The asset must have a scene.
// OutSources gets the node of the glTF for each node of the model.
PResult<PModelData>
MakeModel(const fastgltf::Asset& Asset, const PArray<PString>& MeshNames, PArray<size_t>& OutSources)
{
    const size_t SceneIndex = Asset.defaultScene.value_or(0);
    if (SceneIndex >= Asset.scenes.size())
    {
        return PError{PString::Format("The default scene {} is out of {} scenes", SceneIndex, Asset.scenes.size())};
    }

    PModelData Model;
    const auto AddNodes = [&Asset, &MeshNames, &Model, &OutSources](const auto& Indices, int32 Parent)
    {
        for (const size_t Index : Indices)
        {
            const fastgltf::Node& Source = Asset.nodes[Index];
            PModelNode Node;
            Node.Name = Source.name.empty() ? PString::Format("Node_{}", Index) : PString(ToView(Source.name));
            Node.Parent = Parent;
            Node.Transform = ToEngineTransform(GetLocalTransform(Source));
            if (Source.meshIndex.has_value())
            {
                Node.Mesh = MeshNames[static_cast<int32>(*Source.meshIndex)];
            }
            Model.Nodes.Add(std::move(Node));
            OutSources.Add(Index);
        }
    };

    AddNodes(Asset.scenes[SceneIndex].nodeIndices, -1);
    for (int32 Index = 0; Index < OutSources.Num(); ++Index)
    {
        // Also ends loops.
        if (static_cast<size_t>(OutSources.Num()) > Asset.nodes.size())
        {
            return PError{"A node has more than one parent"};
        }
        const auto& Children = Asset.nodes[OutSources[Index]].children;
        for (const size_t Child : Children)
        {
            if (Child >= Asset.nodes.size())
            {
                return PError{PString::Format("Node {}: The child {} does not exist", OutSources[Index], Child)};
            }
        }
        AddNodes(Children, Index);
    }
    return Model;
}

// Makes the clip of one animation, which can move the nodes of the model.
class PAnimationBuilder
{
public:
    PAnimationBuilder(
        const fastgltf::Asset& InAsset, const PModelData& InModel, const PArray<size_t>& InSources, PString InLogName)
        : Asset(InAsset),
          Model(InModel),
          Sources(InSources),
          LogName(std::move(InLogName))
    {
    }

    // Call it once. The clip has no tracks if the animation moves nothing.
    PResult<PAnimationData> Build(const fastgltf::Animation& Animation)
    {
        int32 LostCount = 0;
        int32 RepeatedCount = 0;
        for (const fastgltf::AnimationChannel& Channel : Animation.channels)
        {
            PAnimationTrack Track;
            if (!FindProperty(Channel.path, Track.Property))
            {
                continue;
            }
            Track.Node = Channel.nodeIndex.has_value() ? Sources.IndexOf(*Channel.nodeIndex) : IndexNone;
            if (Track.Node == IndexNone)
            {
                ++LostCount;
                continue;
            }
            if (HasTrack(Track.Node, Track.Property))
            {
                ++RepeatedCount;
                continue;
            }
            const PResult<void> Read = ReadKeys(Animation, Channel.samplerIndex, Track);
            if (!Read.IsOk())
            {
                return PError{PString::Format("{}: {}", LogName, Read.GetError())};
            }
            Clip.Tracks.Add(std::move(Track));
        }
        if (LostCount > 0)
        {
            PE_LOG(LogAsset, Warning, "{}: Skipped {} channels without a node of the scene", LogName, LostCount);
        }
        if (RepeatedCount > 0)
        {
            PE_LOG(LogAsset, Warning, "{}: Skipped {} channels that repeat another one", LogName, RepeatedCount);
        }
        if (!Clip.Tracks.IsEmpty())
        {
            AddNodes();
            MoveToStart();
        }
        return std::move(Clip);
    }

private:
    static bool FindProperty(fastgltf::AnimationPath Path, PAnimationProperty& OutProperty)
    {
        switch (Path)
        {
            case fastgltf::AnimationPath::Translation:
                OutProperty = PAnimationProperty::Translation;
                return true;
            case fastgltf::AnimationPath::Rotation:
                OutProperty = PAnimationProperty::Rotation;
                return true;
            case fastgltf::AnimationPath::Scale:
                OutProperty = PAnimationProperty::Scale;
                return true;
            default:
                return false;
        }
    }

    static PAnimationInterpolation GetInterpolation(fastgltf::AnimationInterpolation Interpolation)
    {
        switch (Interpolation)
        {
            case fastgltf::AnimationInterpolation::Step:
                return PAnimationInterpolation::Step;
            case fastgltf::AnimationInterpolation::CubicSpline:
                return PAnimationInterpolation::CubicSpline;
            default:
                return PAnimationInterpolation::Linear;
        }
    }

    bool HasTrack(int32 Node, PAnimationProperty Property) const
    {
        for (const PAnimationTrack& Track : Clip.Tracks)
        {
            if (Track.Node == Node && Track.Property == Property)
            {
                return true;
            }
        }
        return false;
    }

    PResult<void> ReadKeys(const fastgltf::Animation& Animation, size_t SamplerIndex, PAnimationTrack& Track) const
    {
        if (SamplerIndex >= Animation.samplers.size())
        {
            return PError{PString::Format("The sampler {} does not exist", SamplerIndex)};
        }
        const fastgltf::AnimationSampler& Sampler = Animation.samplers[SamplerIndex];
        if (Sampler.inputAccessor >= Asset.accessors.size() || Sampler.outputAccessor >= Asset.accessors.size())
        {
            return PError{PString::Format("An accessor of the sampler {} does not exist", SamplerIndex)};
        }
        const fastgltf::Accessor& Input = Asset.accessors[Sampler.inputAccessor];
        const fastgltf::Accessor& Output = Asset.accessors[Sampler.outputAccessor];
        const bool bRotation = Track.Property == PAnimationProperty::Rotation;
        if (Input.type != fastgltf::AccessorType::Scalar || Input.componentType != fastgltf::ComponentType::Float ||
            Output.type != (bRotation ? fastgltf::AccessorType::Vec4 : fastgltf::AccessorType::Vec3))
        {
            return PError{PString::Format("The keys of the sampler {} have the wrong type", SamplerIndex)};
        }
        Track.Interpolation = GetInterpolation(Sampler.interpolation);
        const size_t ValuesPerKey = Track.Interpolation == PAnimationInterpolation::CubicSpline ? 3 : 1;
        if (Output.count != Input.count * ValuesPerKey || Output.count > static_cast<size_t>(INT32_MAX / 4))
        {
            return PError{
                PString::Format("The sampler {} has {} values for {} keys", SamplerIndex, Output.count, Input.count)};
        }

        AppendValues<float>(
            Asset,
            Input,
            Track.Times,
            [](float Time)
            {
                return Time;
            });
        for (int32 Key = 0; Key < Track.Times.Num(); ++Key)
        {
            if (!std::isfinite(Track.Times[Key]) || (Key > 0 && Track.Times[Key] <= Track.Times[Key - 1]))
            {
                return PError{PString::Format("The times of the sampler {} do not go up", SamplerIndex)};
            }
        }
        if (bRotation)
        {
            ReadRotations(Output, Track);
        }
        else
        {
            ReadVectors(Output, Track);
        }
        return {};
    }

    void ReadVectors(const fastgltf::Accessor& Accessor, PAnimationTrack& Track) const
    {
        const auto ToEngine = Track.Property == PAnimationProperty::Scale ? ToEngineScale : ToEngineTranslation;
        PArray<PVector3> Values;
        AppendValues<fastgltf::math::fvec3>(
            Asset,
            Accessor,
            Values,
            [ToEngine](const fastgltf::math::fvec3& Value)
            {
                return ToEngine(Value.x(), Value.y(), Value.z());
            });
        CopyValues(Values, Track);
    }

    void ReadRotations(const fastgltf::Accessor& Accessor, PAnimationTrack& Track) const
    {
        PArray<PQuaternion> Values;
        AppendValues<fastgltf::math::fvec4>(
            Asset,
            Accessor,
            Values,
            [](const fastgltf::math::fvec4& Value)
            {
                return ToEngineRotation(Value.x(), Value.y(), Value.z(), Value.w());
            });

        // The tangents are not rotations.
        const bool bTangents = Track.Interpolation == PAnimationInterpolation::CubicSpline;
        for (int32 Index = bTangents ? 1 : 0; Index < Values.Num(); Index += bTangents ? 3 : 1)
        {
            PQuaternion& Value = Values[Index];
            Value = Value.GetNormalized();
            if (bTangents || Index == 0)
            {
                continue;
            }

            // Both signs are the same rotation. This one is on the short way from the last key.
            const PQuaternion& Last = Values[Index - 1];
            if (Last.X * Value.X + Last.Y * Value.Y + Last.Z * Value.Z + Last.W * Value.W < 0.0f)
            {
                Value = {-Value.X, -Value.Y, -Value.Z, -Value.W};
            }
        }
        CopyValues(Values, Track);
    }

    template <typename T>
    static void CopyValues(const PArray<T>& Values, PAnimationTrack& Track)
    {
        Track.Values.SetNum(Values.Num() * static_cast<int32>(sizeof(T) / sizeof(float)));
        std::memcpy(Track.Values.GetData(), Values.GetData(), static_cast<size_t>(Values.Num()) * sizeof(T));
    }

    // Takes the nodes of the tracks and their ancestors from the model, and makes the tracks refer to them.
    void AddNodes()
    {
        PArray<int32> NewIndices;
        AppendCopies<int32>(NewIndices, Model.Nodes.Num(), IndexNone);
        for (const PAnimationTrack& Track : Clip.Tracks)
        {
            for (int32 Node = Track.Node; Node >= 0; Node = Model.Nodes[Node].Parent)
            {
                NewIndices[Node] = 0;
            }
        }
        for (int32 Index = 0; Index < Model.Nodes.Num(); ++Index)
        {
            if (NewIndices[Index] != IndexNone)
            {
                const PModelNode& Node = Model.Nodes[Index];
                NewIndices[Index] = Clip.Nodes.Num();
                Clip.Nodes.Add({Node.Name, Node.Parent >= 0 ? NewIndices[Node.Parent] : -1});
            }
        }
        for (PAnimationTrack& Track : Clip.Tracks)
        {
            Track.Node = NewIndices[Track.Node];
        }
    }

    // Exporters often start at a later frame, which would be a pause in each loop.
    void MoveToStart()
    {
        float First = Clip.Tracks[0].Times[0];
        for (const PAnimationTrack& Track : Clip.Tracks)
        {
            First = PMath::Min(First, Track.Times[0]);
        }
        for (PAnimationTrack& Track : Clip.Tracks)
        {
            for (float& Time : Track.Times)
            {
                Time -= First;
            }
            Clip.Duration = PMath::Max(Clip.Duration, Track.Times.Last());
        }
    }

    const fastgltf::Asset& Asset;
    const PModelData& Model;

    // The node of the glTF for each node of the model.
    const PArray<size_t>& Sources;
    PString LogName;

    // The tracks refer to the nodes of the model until AddNodes().
    PAnimationData Clip;
};

// Adds the assets to Result, and their names to the model. Returns how many there are.
PResult<int32> AddAnimations(
    const fastgltf::Asset& Asset,
    const std::vector<fastgltf::Animation>& Animations,
    const PPath& SourceFile,
    const PArray<size_t>& Sources,
    PModelData& Model,
    PImportResult& Result)
{
    const PArray<PString> Names = MakeNames(Animations, "Animation");
    for (int32 Index = 0; Index < Names.Num(); ++Index)
    {
        const PString LogName = PString::Format("{}, animation {}", SourceFile, Names[Index]);
        PAnimationBuilder Builder(Asset, Model, Sources, LogName);
        const PResult<PAnimationData> Clip = Builder.Build(Animations[static_cast<size_t>(Index)]);
        if (!Clip.IsOk())
        {
            return PError{Clip.GetError()};
        }
        if (Clip.GetValue().Tracks.IsEmpty())
        {
            PE_LOG(LogAsset, Warning, "{}: Skipped, because it moves no nodes", LogName);
            continue;
        }
        Model.Animations.Add(Names[Index]);
        PImportedAsset Imported;
        Imported.Type = PAnimationData::TypeName;
        Imported.Name = Names[Index];
        Imported.CacheExtension = PAnimationData::CacheExtension;
        Imported.Bytes = Clip.GetValue().Serialize();
        Result.Assets.Add(std::move(Imported));
    }
    return Model.Animations.Num();
}

// The default material for each slot that has one.
PResult<PMap<PString, PAssetReference>> ReadMaterials(const PJsonValue& Json)
{
    if (!Json.IsObject())
    {
        return PError{PString::Format("\"{}\" must be an object", MaterialsKey)};
    }
    PMap<PString, PAssetReference> Materials;
    for (const PJsonMember& Member : Json.GetMembers())
    {
        const PResult<PAssetReference> Material = PAssetReference::FromJson(Member.Value);
        if (!Material.IsOk())
        {
            return PError{
                PString::Format("\"{}\": \"Guid\" of \"{}\" must be the GUID of a material", MaterialsKey, Member.Key)};
        }
        Materials.Add(Member.Key, Material.GetValue());
    }
    return Materials;
}
}

PName PGltfImporter::GetName() const
{
    return "Gltf";
}

int32 PGltfImporter::GetVersion() const
{
    constexpr uint32 Formats = (PAnimationData::FormatVersion << 16) | (PModelData::FormatVersion << 8) |
                               PMeshData::FormatVersion;
    return (Version << 24) | static_cast<int32>(Formats);
}

PArray<PString> PGltfImporter::GetExtensions() const
{
    return {".glb", ".gltf"};
}

PJsonValue PGltfImporter::MakeDefaultSettings(const PPath&) const
{
    PJsonValue Settings = PJsonValue::MakeObject();
    Settings.Set(MaterialsKey, PJsonValue::MakeObject());
    return Settings;
}

bool PGltfImporter::AffectsOtherSources() const
{
    return true;
}

PResult<PImportResult> PGltfImporter::Import(const PPath& SourceFile, const PJsonValue& Settings) const
{
    const PResult<PMap<PString, PAssetReference>> Materials = ReadMaterials(Settings[MaterialsKey]);
    if (!Materials.IsOk())
    {
        return PError{Materials.GetError()};
    }
    const PResult<PArray<uint8>> Bytes = PFileSystem::ReadBytes(SourceFile);
    if (!Bytes.IsOk())
    {
        return PError{Bytes.GetError()};
    }
    if (Bytes.GetValue().IsEmpty())
    {
        return PError{"The file is empty"};
    }

    const std::byte* Data = reinterpret_cast<const std::byte*>(Bytes.GetValue().GetData());
    auto Getter = fastgltf::GltfDataBuffer::FromBytes(Data, static_cast<size_t>(Bytes.GetValue().Num()));
    if (Getter.error() != fastgltf::Error::None)
    {
        return PError{PString(ToView(fastgltf::getErrorMessage(Getter.error())))};
    }

    // Scenes also load what they need, such as nodes, meshes and accessors.
    fastgltf::Parser Parser(SupportedExtensions);
    auto Loaded = Parser.loadGltf(
        Getter.get(),
        std::filesystem::path(),
        fastgltf::Options::None,
        fastgltf::Category::Scenes | fastgltf::Category::Meshes | fastgltf::Category::Animations);
    const fastgltf::Error LoadError = Loaded.error();
    if (LoadError == fastgltf::Error::MissingExtensions || LoadError == fastgltf::Error::UnknownRequiredExtension)
    {
        const PString Names = GetUnsupportedExtensions(Bytes.GetValue());
        return PError{PString::Format("It requires extensions that are not supported: {}", Names)};
    }
    if (LoadError != fastgltf::Error::None)
    {
        return PError{PString(ToView(fastgltf::getErrorMessage(LoadError)))};
    }

    fastgltf::Asset& Asset = Loaded.get();
    PExternalBuffers Buffers;
    const PResult<void> BuffersLoaded = LoadExternalBuffers(SourceFile, Asset, Buffers);
    if (!BuffersLoaded.IsOk())
    {
        return PError{BuffersLoaded.GetError()};
    }

    // fastgltf would refuse the file for channels that can be skipped. PAnimationBuilder checks what it reads.
    const std::vector<fastgltf::Animation> Animations = std::exchange(Asset.animations, {});

    // Needs the buffers, to check that the accessors are inside them.
    const fastgltf::Error ValidateError = fastgltf::validate(Asset);
    if (ValidateError != fastgltf::Error::None)
    {
        return PError{PString(ToView(fastgltf::getErrorMessage(ValidateError)))};
    }

    PImportResult Result;
    Result.Dependencies = std::move(Buffers.Files);
    const PArray<PString> Names = MakeNames(Asset.meshes, "Mesh");
    for (int32 Index = 0; Index < Names.Num(); ++Index)
    {
        const PString LogName = PString::Format("{}, mesh {}", SourceFile, Names[Index]);
        PResult<PMeshData> Mesh = PMeshBuilder(Asset, Asset.meshes[static_cast<size_t>(Index)], LogName).Build();
        if (!Mesh.IsOk())
        {
            return PError{Mesh.GetError()};
        }
        if (Mesh.GetValue().Sections.IsEmpty())
        {
            PE_LOG(LogAsset, Warning, "{}: Skipped, because it has no triangles", LogName);
            continue;
        }
        for (PMeshSection& Section : Mesh.GetValue().Sections)
        {
            if (const PAssetReference* Material = Materials.GetValue().Find(Section.MaterialSlot))
            {
                Section.Material = *Material;
            }
        }

        PImportedAsset Imported;
        Imported.Type = PMeshData::TypeName;
        Imported.Name = Names[Index];
        Imported.CacheExtension = PMeshData::CacheExtension;
        Imported.Bytes = Mesh.GetValue().Serialize();
        Result.Assets.Add(std::move(Imported));
    }

    PModelData Model;
    PArray<size_t> Sources;
    if (!Asset.scenes.empty())
    {
        PResult<PModelData> Made = MakeModel(Asset, Names, Sources);
        if (!Made.IsOk())
        {
            return PError{Made.GetError()};
        }
        Model = std::move(Made.GetValue());
    }
    const PResult<int32> AnimationCount = AddAnimations(Asset, Animations, SourceFile, Sources, Model, Result);
    if (!AnimationCount.IsOk())
    {
        return PError{AnimationCount.GetError()};
    }
    if (!Asset.scenes.empty())
    {
        PImportedAsset Imported;
        Imported.Type = PModelData::TypeName;
        Imported.Name = SourceFile.GetStem();
        Imported.CacheExtension = PModelData::CacheExtension;
        Imported.Bytes = Model.Serialize();
        Result.Assets.Add(std::move(Imported));
    }

    const PArray<PImageSource> Images = AddImages(Asset, SourceFile, Result);
    AddMaterials(Asset, SourceFile, Materials.GetValue(), Images, Result);
    Result.Summary = PString::Format("{} assets, {} animations", Result.Assets.Num(), AnimationCount.GetValue());
    return Result;
}
