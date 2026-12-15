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
#include "Asset/SkeletonData.h"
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

// Only right for matrices without a shear.
fastgltf::TRS Decompose(fastgltf::math::nmat4x4 Matrix)
{
    // fastgltf ignores that a matrix can mirror, so the mirror is taken out first and goes to the scale.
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

fastgltf::TRS GetLocalTransform(const fastgltf::Node& Node)
{
    const fastgltf::TRS* Transform = std::get_if<fastgltf::TRS>(&Node.transform);
    return Transform ? *Transform : Decompose(std::get<fastgltf::math::nmat4x4>(Node.transform));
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

struct PSceneNode
{
    // Index of the node in the glTF.
    size_t Source = 0;

    // Index into PSceneTree::Nodes, smaller than the index of this node. -1 for a root.
    int32 Parent = -1;
    PString Name;
};

// The nodes of the default scene, or of the first scene if there is no default.
struct PSceneTree
{
    PArray<PSceneNode> Nodes;

    // For each node of the glTF, the index into Nodes or IndexNone.
    PArray<int32> Indices;

    int32 Find(size_t Source) const
    {
        return Source < static_cast<size_t>(Indices.Num()) ? Indices[static_cast<int32>(Source)] : IndexNone;
    }
};

PResult<PSceneTree> MakeSceneTree(const fastgltf::Asset& Asset)
{
    PSceneTree Tree;
    AppendCopies<int32>(Tree.Indices, static_cast<int32>(Asset.nodes.size()), IndexNone);
    if (Asset.scenes.empty())
    {
        return Tree;
    }
    const size_t SceneIndex = Asset.defaultScene.value_or(0);
    if (SceneIndex >= Asset.scenes.size())
    {
        return PError{PString::Format("The default scene {} is out of {} scenes", SceneIndex, Asset.scenes.size())};
    }

    const auto AddNodes = [&Asset, &Tree](const auto& Indices, int32 Parent)
    {
        for (const size_t Index : Indices)
        {
            const fastgltf::Node& Source = Asset.nodes[Index];
            const PString Name = Source.name.empty() ? PString::Format("Node_{}", Index) : PString(ToView(Source.name));
            Tree.Indices[static_cast<int32>(Index)] = Tree.Nodes.Num();
            Tree.Nodes.Add({Index, Parent, Name});
        }
    };

    AddNodes(Asset.scenes[SceneIndex].nodeIndices, -1);
    for (int32 Index = 0; Index < Tree.Nodes.Num(); ++Index)
    {
        // Also ends loops.
        if (static_cast<size_t>(Tree.Nodes.Num()) > Asset.nodes.size())
        {
            return PError{"A node has more than one parent"};
        }
        const size_t Source = Tree.Nodes[Index].Source;
        const auto& Children = Asset.nodes[Source].children;
        for (const size_t Child : Children)
        {
            if (Child >= Asset.nodes.size())
            {
                return PError{PString::Format("Node {}: The child {} does not exist", Source, Child)};
            }
        }
        AddNodes(Children, Index);
    }
    return Tree;
}

// Numbers the picked nodes and the nodes above them, up to the one below End, in the order of the tree. Gives the
// others IndexNone.
PArray<int32> NumberWithAncestors(const PSceneTree& Tree, const PArray<int32>& Picked, int32 End = -1)
{
    PArray<int32> Numbers;
    AppendCopies<int32>(Numbers, Tree.Nodes.Num(), IndexNone);
    for (const int32 First : Picked)
    {
        for (int32 Node = First; Node != End && Numbers[Node] == IndexNone; Node = Tree.Nodes[Node].Parent)
        {
            Numbers[Node] = 0;
        }
    }
    int32 Count = 0;
    for (int32& Number : Numbers)
    {
        if (Number != IndexNone)
        {
            Number = Count++;
        }
    }
    return Numbers;
}

// The same turn and scale as for the vertices, on both sides. Also from column vectors to row vectors.
PMatrix ToEngineMatrix(const fastgltf::math::fmat4x4& Source)
{
    const auto GetDirection = [&Source](size_t Column)
    {
        return ToEngineAxes(Source.col(Column)[0], Source.col(Column)[1], Source.col(Column)[2]);
    };
    const PVector3 Rows[] = {GetDirection(2), -GetDirection(0), GetDirection(1), GetDirection(3) * CentimetersPerMeter};
    PMatrix Matrix;
    for (int32 Row = 0; Row < 4; ++Row)
    {
        Matrix.M[Row][0] = Rows[Row].X;
        Matrix.M[Row][1] = Rows[Row].Y;
        Matrix.M[Row][2] = Rows[Row].Z;
    }
    return Matrix;
}

struct PGltfSkin
{
    // The name of the asset.
    PString Name;

    // The nodes of the tree. Empty if the skin cannot be used.
    PArray<int32> Joints;

    // Empty, or one for each joint.
    PArray<PMatrix> InverseBinds;

    // The node of the tree whose space the bones and the vertices of the mesh are in. It is above all joints, and not a
    // bone. -1 for the space of the model.
    int32 Parent = -1;
    PSkeletonData Skeleton;

    // The bone of each joint.
    PArray<uint16> JointBones;
    PArray<PMatrix> ReferenceSkinMatrices;
};

// Without Parent and what is after it.
PGltfSkin
ReadSkin(const fastgltf::Asset& Asset, const fastgltf::Skin& Source, const PSceneTree& Tree, const PString& LogName)
{
    PGltfSkin Skin;
    PArray<int32> Joints;
    for (const size_t Joint : Source.joints)
    {
        const int32 Node = Tree.Find(Joint);
        if (Node == IndexNone)
        {
            PE_LOG(LogAsset, Warning, "{}: Skipped, because the joint {} is not in the scene", LogName, Joint);
            return Skin;
        }
        Joints.Add(Node);
    }
    if (Source.inverseBindMatrices.has_value())
    {
        const fastgltf::Accessor& Accessor = Asset.accessors[*Source.inverseBindMatrices];
        if (Accessor.type != fastgltf::AccessorType::Mat4 || Accessor.count < Source.joints.size())
        {
            PE_LOG(LogAsset, Warning, "{}: Skipped, because it has no matrix for each joint", LogName);
            return Skin;
        }
        AppendValues<fastgltf::math::fmat4x4>(Asset, Accessor, Skin.InverseBinds, ToEngineMatrix);
    }
    Skin.Joints = std::move(Joints);
    return Skin;
}

// For each node of the tree, whether it is a bone of any skin.
PArray<uint8> FindBones(const PSceneTree& Tree, const PArray<PGltfSkin>& Skins)
{
    PArray<uint8> Bones;
    Bones.SetNum(Tree.Nodes.Num());
    for (const PGltfSkin& Skin : Skins)
    {
        const PArray<int32> Numbers = NumberWithAncestors(Tree, Skin.Joints, Skin.Parent);
        for (int32 Index = 0; Index < Numbers.Num(); ++Index)
        {
            Bones[Index] |= Numbers[Index] != IndexNone ? 1 : 0;
        }
    }
    return Bones;
}

// The closest node that is above all nodes, or one of them. -1 if there is none.
int32 FindCommonAncestor(const PSceneTree& Tree, const PArray<int32>& Nodes)
{
    int32 Common = Nodes[0];
    for (int32 Node : Nodes)
    {
        // The index of a node is larger than the ones of the nodes above it.
        while (Node != Common)
        {
            int32& Lower = Node > Common ? Node : Common;
            Lower = Tree.Nodes[Lower].Parent;
        }
    }
    return Common;
}

void FindSkeletonParents(const fastgltf::Asset& Asset, const PSceneTree& Tree, PArray<PGltfSkin>& Skins)
{
    for (PGltfSkin& Skin : Skins)
    {
        if (!Skin.Joints.IsEmpty())
        {
            const int32 Common = FindCommonAncestor(Tree, Skin.Joints);
            Skin.Parent = Skin.Joints.Contains(Common) ? Tree.Nodes[Common].Parent : Common;
        }
    }

    // The node must keep its place in the model. The bones of another skin and the nodes of skinned meshes do not, and
    // neither do the nodes below them. A parent that moves up gives its skin more bones.
    bool bChanged = true;
    while (bChanged)
    {
        bChanged = false;
        const PArray<uint8> Bones = FindBones(Tree, Skins);
        for (PGltfSkin& Skin : Skins)
        {
            for (int32 Node = Skin.Parent; Node >= 0; Node = Tree.Nodes[Node].Parent)
            {
                const fastgltf::Node& Source = Asset.nodes[Tree.Nodes[Node].Source];
                if (Bones[Node] || (Source.meshIndex.has_value() && Source.skinIndex.has_value()))
                {
                    Skin.Parent = Tree.Nodes[Node].Parent;
                    bChanged = true;
                }
            }
        }
    }
}

void MakeSkeleton(const fastgltf::Asset& Asset, const PSceneTree& Tree, PGltfSkin& Skin)
{
    const PArray<int32> Numbers = NumberWithAncestors(Tree, Skin.Joints, Skin.Parent);
    for (int32 Index = 0; Index < Tree.Nodes.Num(); ++Index)
    {
        if (Numbers[Index] != IndexNone)
        {
            const PSceneNode& Node = Tree.Nodes[Index];
            PSkeletonBone Bone;
            Bone.Name = Node.Name;
            Bone.Parent = Node.Parent != Skin.Parent ? Numbers[Node.Parent] : -1;
            Bone.Reference = ToEngineTransform(GetLocalTransform(Asset.nodes[Node.Source]));
            Skin.Skeleton.Bones.Add(std::move(Bone));
        }
    }
    for (int32 Joint = 0; Joint < Skin.Joints.Num(); ++Joint)
    {
        const int32 Bone = Numbers[Skin.Joints[Joint]];
        Skin.JointBones.Add(static_cast<uint16>(Bone));
        if (!Skin.InverseBinds.IsEmpty())
        {
            Skin.Skeleton.Bones[Bone].InverseBind = Skin.InverseBinds[Joint];
        }
    }

    PArray<PTransform> Locals;
    Skin.Skeleton.GetReferencePose(Locals);
    Skin.Skeleton.MakeSkinMatrices(Locals, Skin.ReferenceSkinMatrices);
}

// For each mesh, the names that Blender writes for its morph targets. Empty if it has none.
PArray<PArray<PString>> FindMorphTargetNames(const fastgltf::Asset& Asset, const PArray<uint8>& Bytes)
{
    PArray<PArray<PString>> Names;
    Names.SetNum(static_cast<int32>(Asset.meshes.size()));
    const bool bMorph = std::any_of(
        Asset.meshes.begin(),
        Asset.meshes.end(),
        [](const fastgltf::Mesh& Mesh)
        {
            return !Mesh.primitives.empty() && !Mesh.primitives[0].targets.empty();
        });
    if (!bMorph)
    {
        return Names;
    }

    // fastgltf does not keep the extras.
    const PResult<PJsonValue> Json = PJson::Parse(GetJsonText(Bytes));
    for (int32 Mesh = 0; Json.IsOk() && Mesh < Names.Num(); ++Mesh)
    {
        const PJsonValue& Source = Json.GetValue()["meshes"][Mesh]["extras"]["targetNames"];
        for (int32 Index = 0; Source.IsArray() && Index < Source.Num(); ++Index)
        {
            Names[Mesh].Add(Source[Index].GetString());
        }
    }
    return Names;
}

class PMeshBuilder
{
public:
    // InSkin is nullptr for a mesh without one.
    PMeshBuilder(
        const fastgltf::Asset& InAsset,
        const fastgltf::Mesh& InSource,
        const PGltfSkin* InSkin,
        const PArray<PString>& InTargetNames,
        const PString& InLogName)
        : Asset(InAsset),
          Source(InSource),
          Skin(InSkin),
          TargetNames(InTargetNames),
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
        AddMorphTargets();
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
        if (bHasMoreBones)
        {
            PE_LOG(LogAsset, Warning, "{}: Uses only the first four bones of each vertex", LogName);
        }
        ComputeBounds();
        return std::move(Mesh);
    }

private:
    bool IsUsable(const fastgltf::Primitive& Primitive) const
    {
        return Primitive.type == fastgltf::PrimitiveType::Triangles && FindAttribute(Asset, Primitive, "POSITION");
    }

    // Without the deltas.
    void AddMorphTargets()
    {
        const fastgltf::Primitive* First = nullptr;
        for (const fastgltf::Primitive& Primitive : Source.primitives)
        {
            if (!IsUsable(Primitive))
            {
                continue;
            }
            First = First ? First : &Primitive;
            if (Primitive.targets.size() != First->targets.size())
            {
                PE_LOG(
                    LogAsset,
                    Warning,
                    "{}: Skipped the morph targets, because the primitives have different numbers of them",
                    LogName);
                return;
            }
        }
        if (!First || First->targets.empty())
        {
            return;
        }
        for (size_t Index = 0; Index < First->targets.size(); ++Index)
        {
            const int32 Target = static_cast<int32>(Index);
            const bool bNamed = Target < TargetNames.Num() && !TargetNames[Target].IsEmpty();
            Mesh.MorphTargets.Emplace().Name = bNamed ? TargetNames[Target] : PString::Format("Target_{}", Target);
            bool bNormals = false;
            for (const fastgltf::Primitive& Primitive : Source.primitives)
            {
                bNormals |= IsUsable(Primitive) &&
                            Primitive.findTargetAttribute(Index, "NORMAL") != Primitive.targets[Index].end();
            }
            bHasTargetNormals.Add(bNormals);
        }
        if (Source.weights.size() == First->targets.size())
        {
            for (const float Weight : Source.weights)
            {
                Mesh.DefaultMorphWeights.Add(Weight);
            }
        }
        else if (!Source.weights.empty())
        {
            PE_LOG(
                LogAsset,
                Warning,
                "{}: Skipped the default weights, because there are {} for {} morph targets",
                LogName,
                Source.weights.size(),
                First->targets.size());
        }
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
        const PResult<void> MorphAdded = AddMorphDeltas(Primitive, Positions.count);
        if (!MorphAdded.IsOk())
        {
            return MorphAdded;
        }
        if (Skin)
        {
            const PResult<void> SkinAdded = AddSkinVertices(Primitive);
            if (!SkinAdded.IsOk())
            {
                return SkinAdded;
            }
        }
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

    PResult<void> AddMorphDeltas(const fastgltf::Primitive& Primitive, size_t VertexCount)
    {
        for (int32 Index = 0; Index < Mesh.MorphTargets.Num(); ++Index)
        {
            PMeshMorphTarget& Target = Mesh.MorphTargets[Index];
            const PResult<void> Positions = AddDeltas(
                Primitive, Index, "POSITION", VertexCount, CentimetersPerMeter, Target.PositionDeltas);
            if (!Positions.IsOk())
            {
                return Positions;
            }
            if (bHasTargetNormals[Index])
            {
                const PResult<void> Normals = AddDeltas(
                    Primitive, Index, "NORMAL", VertexCount, 1.0f, Target.NormalDeltas);
                if (!Normals.IsOk())
                {
                    return Normals;
                }
            }
        }
        return {};
    }

    // Adds zeros if the target does not have the attribute.
    PResult<void> AddDeltas(
        const fastgltf::Primitive& Primitive,
        int32 Target,
        std::string_view Name,
        size_t VertexCount,
        float Scale,
        PArray<PVector3>& OutDeltas) const
    {
        const size_t TargetIndex = static_cast<size_t>(Target);
        const auto Found = Primitive.findTargetAttribute(TargetIndex, Name);
        if (Found == Primitive.targets[TargetIndex].end())
        {
            AppendCopies(OutDeltas, static_cast<int32>(VertexCount), PVector3());
            return {};
        }

        // fastgltf::validate() does not look at the targets.
        if (Found->accessorIndex >= Asset.accessors.size() ||
            Asset.accessors[Found->accessorIndex].type != fastgltf::AccessorType::Vec3 ||
            Asset.accessors[Found->accessorIndex].count != VertexCount)
        {
            return PError{
                PString::Format("{} of the morph target {} is not a vector for each vertex", ToView(Name), Target)};
        }
        AppendValues<fastgltf::math::fvec3>(
            Asset,
            Asset.accessors[Found->accessorIndex],
            OutDeltas,
            [Scale](const fastgltf::math::fvec3& Value)
            {
                return ToEngineAxes(Value.x(), Value.y(), Value.z()) * Scale;
            });
        return {};
    }

    // fastgltf::validate() refuses a mesh with a skin that has no joints or weights.
    PResult<void> AddSkinVertices(const fastgltf::Primitive& Primitive)
    {
        using namespace fastgltf::math;

        const int32 FirstVertex = Mesh.SkinVertices.Num();
        AppendValues<u16vec4>(
            Asset,
            *FindAttribute(Asset, Primitive, "JOINTS_0"),
            Mesh.SkinVertices,
            [](const u16vec4& Value)
            {
                return PMeshSkinVertex{{Value.x(), Value.y(), Value.z(), Value.w()}, {}};
            });
        PArray<PVector4> Weights;
        AppendValues<fvec4>(
            Asset,
            *FindAttribute(Asset, Primitive, "WEIGHTS_0"),
            Weights,
            [](const fvec4& Value)
            {
                return PVector4{Value.x(), Value.y(), Value.z(), Value.w()};
            });
        bHasMoreBones |= FindAttribute(Asset, Primitive, "JOINTS_1") != nullptr;

        for (int32 Index = 0; Index < Weights.Num(); ++Index)
        {
            PMeshSkinVertex& Vertex = Mesh.SkinVertices[FirstVertex + Index];
            const PVector4& Weight4 = Weights[Index];
            const float Values[] = {Weight4.X, Weight4.Y, Weight4.Z, Weight4.W};
            float Sum = 0.0f;
            for (const float Value : Values)
            {
                Sum += std::max(0.0f, Value);
            }
            for (int32 Slot = 0; Slot < 4; ++Slot)
            {
                // The joint of a weight of zero can be anything.
                const bool bUsed = Values[Slot] > 0.0f;
                const int32 Joint = bUsed ? Vertex.Bones[Slot] : 0;
                if (Joint >= Skin->JointBones.Num())
                {
                    return PError{PString::Format("The joint {} is out of {}", Joint, Skin->JointBones.Num())};
                }
                Vertex.Bones[Slot] = Skin->JointBones[Joint];
                Vertex.Weights[Slot] = bUsed ? Values[Slot] / Sum : 0.0f;
            }
            if (Sum <= 0.0f)
            {
                Vertex.Weights[0] = 1.0f;
            }
        }
        return {};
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
        Mesh.BoundsMin = GetReferencePosition(0);
        Mesh.BoundsMax = Mesh.BoundsMin;
        for (int32 Vertex = 0; Vertex < Mesh.Positions.Num(); ++Vertex)
        {
            const PVector3 Position = GetReferencePosition(Vertex);
            Mesh.BoundsMin.X = std::min(Mesh.BoundsMin.X, Position.X);
            Mesh.BoundsMin.Y = std::min(Mesh.BoundsMin.Y, Position.Y);
            Mesh.BoundsMin.Z = std::min(Mesh.BoundsMin.Z, Position.Z);
            Mesh.BoundsMax.X = std::max(Mesh.BoundsMax.X, Position.X);
            Mesh.BoundsMax.Y = std::max(Mesh.BoundsMax.Y, Position.Y);
            Mesh.BoundsMax.Z = std::max(Mesh.BoundsMax.Z, Position.Z);
        }
    }

    PVector3 GetReferencePosition(int32 Vertex) const
    {
        const PVector3& Position = Mesh.Positions[Vertex];
        if (!Skin)
        {
            return Position;
        }
        const PMeshSkinVertex& SkinVertex = Mesh.SkinVertices[Vertex];
        PVector3 Sum;
        for (int32 Slot = 0; Slot < 4; ++Slot)
        {
            const PMatrix& Matrix = Skin->ReferenceSkinMatrices[SkinVertex.Bones[Slot]];
            Sum += Matrix.TransformPosition(Position) * SkinVertex.Weights[Slot];
        }
        return Sum;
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
    const PGltfSkin* Skin = nullptr;
    const PArray<PString>& TargetNames;
    const PString& LogName;
    PMeshData Mesh;

    // One for each morph target.
    PArray<uint8> bHasTargetNormals;
    bool bHasTangents = false;
    bool bHasTexCoords = false;
    bool bHasColors = false;
    bool bComputedNormals = false;
    bool bHasMoreBones = false;
};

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

// Adds the assets to Result. Returns one for each skin.
PArray<PGltfSkin>
AddSkeletons(const fastgltf::Asset& Asset, const PSceneTree& Tree, const PPath& SourceFile, PImportResult& Result)
{
    const PArray<PString> Names = MakeNames(Asset.skins, "Skeleton");
    PArray<PGltfSkin> Skins;
    for (int32 Index = 0; Index < Names.Num(); ++Index)
    {
        const PString LogName = PString::Format("{}, skin {}", SourceFile, Names[Index]);
        Skins.Add(ReadSkin(Asset, Asset.skins[static_cast<size_t>(Index)], Tree, LogName));
        Skins.Last().Name = Names[Index];
    }
    FindSkeletonParents(Asset, Tree, Skins);
    for (PGltfSkin& Skin : Skins)
    {
        if (Skin.Joints.IsEmpty())
        {
            continue;
        }
        MakeSkeleton(Asset, Tree, Skin);
        PImportedAsset Imported;
        Imported.Type = PSkeletonData::TypeName;
        Imported.Name = Skin.Name;
        Imported.CacheExtension = PSkeletonData::CacheExtension;
        Imported.Bytes = Skin.Skeleton.Serialize();
        Result.Assets.Add(std::move(Imported));
    }
    return Skins;
}

// The skin of each mesh, or IndexNone. It is the one of the first node that has the mesh and a skin.
PArray<int32> FindMeshSkins(
    const fastgltf::Asset& Asset,
    const PSceneTree& Tree,
    const PArray<PGltfSkin>& Skins,
    const PArray<PString>& MeshNames,
    const PPath& SourceFile)
{
    PArray<int32> MeshSkins;
    AppendCopies<int32>(MeshSkins, MeshNames.Num(), IndexNone);
    for (const PSceneNode& Node : Tree.Nodes)
    {
        const fastgltf::Node& Source = Asset.nodes[Node.Source];
        if (!Source.meshIndex.has_value() || !Source.skinIndex.has_value())
        {
            continue;
        }
        const int32 Skin = static_cast<int32>(*Source.skinIndex);
        if (Skins[Skin].Joints.IsEmpty())
        {
            continue;
        }
        const int32 Mesh = static_cast<int32>(*Source.meshIndex);
        if (MeshSkins[Mesh] == IndexNone)
        {
            MeshSkins[Mesh] = Skin;
        }
        else if (MeshSkins[Mesh] != Skin)
        {
            PE_LOG(
                LogAsset,
                Warning,
                "{}, node {}: Uses the skeleton {}, because an earlier node has the mesh {} with it",
                SourceFile,
                Node.Name,
                Skins[MeshSkins[Mesh]].Name,
                MeshNames[Mesh]);
        }
    }
    return MeshSkins;
}

// The transform of the node in the space of Parent, which is a node above it or -1.
PTransform GetTransformBelow(const fastgltf::Asset& Asset, const PSceneTree& Tree, int32 Index, int32 Parent)
{
    if (Tree.Nodes[Index].Parent == Parent)
    {
        return ToEngineTransform(GetLocalTransform(Asset.nodes[Tree.Nodes[Index].Source]));
    }
    fastgltf::math::nmat4x4 Matrix;
    for (int32 Node = Index; Node != Parent; Node = Tree.Nodes[Node].Parent)
    {
        Matrix = fastgltf::getLocalTransformMatrix(Asset.nodes[Tree.Nodes[Node].Source]) * Matrix;
    }
    return ToEngineTransform(Decompose(Matrix));
}

// The skin of each node of the tree whose mesh only its bones move, or IndexNone. The glTF ignores the transforms of
// these nodes.
PArray<int32> FindNodeSkins(
    const fastgltf::Asset& Asset, const PSceneTree& Tree, const PArray<int32>& MeshSkins, const PArray<uint8>& Bones)
{
    PArray<int32> NodeSkins;
    for (int32 Index = 0; Index < Tree.Nodes.Num(); ++Index)
    {
        const fastgltf::Node& Source = Asset.nodes[Tree.Nodes[Index].Source];
        const bool bSkinned = !Bones[Index] && Source.meshIndex.has_value() && Source.skinIndex.has_value();
        NodeSkins.Add(bSkinned ? MeshSkins[static_cast<int32>(*Source.meshIndex)] : IndexNone);
    }
    return NodeSkins;
}

// For each node of the tree, how many morph targets its mesh in the model has.
PArray<int32> FindNodeMorphCounts(
    const fastgltf::Asset& Asset, const PSceneTree& Tree, const PArray<int32>& MorphCounts, const PArray<uint8>& Bones)
{
    PArray<int32> NodeMorphCounts;
    for (int32 Index = 0; Index < Tree.Nodes.Num(); ++Index)
    {
        const fastgltf::Node& Source = Asset.nodes[Tree.Nodes[Index].Source];
        const bool bMesh = !Bones[Index] && Source.meshIndex.has_value();
        NodeMorphCounts.Add(bMesh ? MorphCounts[static_cast<int32>(*Source.meshIndex)] : 0);
    }
    return NodeMorphCounts;
}

// The nodes that are not bones. Bones is from FindBones(), and NodeSkins from FindNodeSkins().
PModelData MakeModel(
    const fastgltf::Asset& Asset,
    const PSceneTree& Tree,
    const PArray<PGltfSkin>& Skins,
    const PArray<uint8>& Bones,
    const PArray<int32>& NodeSkins,
    const PArray<int32>& NodeMorphCounts,
    const PArray<PString>& MeshNames,
    const PPath& SourceFile)
{
    // The nodes of the tree that are the parents in the model.
    PArray<int32> Parents;
    int32 LooseCount = 0;
    const PString* FirstLoose = nullptr;
    for (int32 Index = 0; Index < Tree.Nodes.Num(); ++Index)
    {
        const PSceneNode& Node = Tree.Nodes[Index];
        int32 Parent = Node.Parent;
        while (Parent >= 0 && Bones[Parent])
        {
            Parent = Tree.Nodes[Parent].Parent;
        }
        Parents.Add(NodeSkins[Index] != IndexNone ? Skins[NodeSkins[Index]].Parent : Parent);

        const auto& Mesh = Asset.nodes[Node.Source].meshIndex;
        if (Bones[Index] && Mesh.has_value())
        {
            PE_LOG(
                LogAsset,
                Warning,
                "{}, node {}: Skipped the mesh {}, because the node is a bone",
                SourceFile,
                Node.Name,
                MeshNames[static_cast<int32>(*Mesh)]);
        }
        if (!Bones[Index] && NodeSkins[Index] == IndexNone && Parent != Node.Parent)
        {
            ++LooseCount;
            FirstLoose = FirstLoose ? FirstLoose : &Node.Name;
        }
    }
    if (FirstLoose)
    {
        PE_LOG(
            LogAsset,
            Warning,
            "{}: {} nodes below bones stay where the reference pose has them, and do not follow the bones. The first "
            "one is {}",
            SourceFile,
            LooseCount,
            *FirstLoose);
    }

    PModelData Model;
    PArray<int32> NewIndices;
    AppendCopies<int32>(NewIndices, Tree.Nodes.Num(), IndexNone);

    // More than once, because the new parent of a skinned mesh can come after it.
    bool bAdded = true;
    while (bAdded)
    {
        bAdded = false;
        for (int32 Index = 0; Index < Tree.Nodes.Num(); ++Index)
        {
            const int32 Parent = Parents[Index];
            if (Bones[Index] || NewIndices[Index] != IndexNone || (Parent >= 0 && NewIndices[Parent] == IndexNone))
            {
                continue;
            }
            const auto& Mesh = Asset.nodes[Tree.Nodes[Index].Source].meshIndex;
            PModelNode Node;
            Node.Name = Tree.Nodes[Index].Name;
            Node.Parent = Parent >= 0 ? NewIndices[Parent] : -1;
            Node.Mesh = Mesh.has_value() ? MeshNames[static_cast<int32>(*Mesh)] : PString();
            Node.bMorph = NodeMorphCounts[Index] > 0;
            if (NodeSkins[Index] != IndexNone)
            {
                Node.Skeleton = Skins[NodeSkins[Index]].Name;
            }
            else
            {
                Node.Transform = GetTransformBelow(Asset, Tree, Index, Parent);
            }
            NewIndices[Index] = Model.Nodes.Num();
            Model.Nodes.Add(std::move(Node));
            bAdded = true;
        }
    }
    return Model;
}

// Makes the clip of one animation, which can move the nodes of the scene and the morph targets of their meshes.
class PAnimationBuilder
{
public:
    PAnimationBuilder(
        const fastgltf::Asset& InAsset,
        const PSceneTree& InTree,
        const PArray<int32>& InNodeSkins,
        const PArray<int32>& InNodeMorphCounts,
        PString InLogName)
        : Asset(InAsset),
          Tree(InTree),
          NodeSkins(InNodeSkins),
          NodeMorphCounts(InNodeMorphCounts),
          LogName(std::move(InLogName))
    {
    }

    // Call it once. The clip has no tracks if the animation moves nothing.
    PResult<PAnimationData> Build(const fastgltf::Animation& Animation)
    {
        int32 LostCount = 0;
        int32 RepeatedCount = 0;
        int32 UselessCount = 0;
        for (const fastgltf::AnimationChannel& Channel : Animation.channels)
        {
            PAnimationTrack Track;
            if (!FindProperty(Channel.path, Track.Property))
            {
                continue;
            }
            Track.Node = Channel.nodeIndex.has_value() ? Tree.Find(*Channel.nodeIndex) : IndexNone;
            if (Track.Node == IndexNone)
            {
                ++LostCount;
                continue;
            }
            if (Track.Property == PAnimationProperty::MorphWeights)
            {
                Track.WeightCount = NodeMorphCounts[Track.Node];
                if (Track.WeightCount == 0)
                {
                    ++UselessCount;
                    continue;
                }
            }
            else if (NodeSkins[Track.Node] != IndexNone)
            {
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
        if (UselessCount > 0)
        {
            PE_LOG(
                LogAsset,
                Warning,
                "{}: Skipped {} channels with weights for nodes without morph targets",
                LogName,
                UselessCount);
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
            case fastgltf::AnimationPath::Weights:
                OutProperty = PAnimationProperty::MorphWeights;
                return true;
            default:
                return false;
        }
    }

    static fastgltf::AccessorType GetValueType(PAnimationProperty Property)
    {
        switch (Property)
        {
            case PAnimationProperty::Rotation:
                return fastgltf::AccessorType::Vec4;
            case PAnimationProperty::MorphWeights:
                return fastgltf::AccessorType::Scalar;
            default:
                return fastgltf::AccessorType::Vec3;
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
        if (Input.type != fastgltf::AccessorType::Scalar || Input.componentType != fastgltf::ComponentType::Float ||
            Output.type != GetValueType(Track.Property))
        {
            return PError{PString::Format("The keys of the sampler {} have the wrong type", SamplerIndex)};
        }
        Track.Interpolation = GetInterpolation(Sampler.interpolation);
        size_t ValuesPerKey = Track.Interpolation == PAnimationInterpolation::CubicSpline ? 3 : 1;
        if (Track.Property == PAnimationProperty::MorphWeights)
        {
            ValuesPerKey *= static_cast<size_t>(Track.WeightCount);
        }
        if (Output.count != Input.count * ValuesPerKey || Output.count > static_cast<size_t>(INT32_MAX / 4))
        {
            return PError{
                PString::Format("The sampler {} has {} values for {} keys", SamplerIndex, Output.count, Input.count)};
        }

        ReadFloats(Input, Track.Times);
        for (int32 Key = 0; Key < Track.Times.Num(); ++Key)
        {
            if (!std::isfinite(Track.Times[Key]) || (Key > 0 && Track.Times[Key] <= Track.Times[Key - 1]))
            {
                return PError{PString::Format("The times of the sampler {} do not go up", SamplerIndex)};
            }
        }
        switch (Track.Property)
        {
            case PAnimationProperty::Rotation:
                ReadRotations(Output, Track);
                break;
            case PAnimationProperty::MorphWeights:
                ReadFloats(Output, Track.Values);
                break;
            default:
                ReadVectors(Output, Track);
                break;
        }
        return {};
    }

    void ReadFloats(const fastgltf::Accessor& Accessor, PArray<float>& OutValues) const
    {
        AppendValues<float>(
            Asset,
            Accessor,
            OutValues,
            [](float Value)
            {
                return Value;
            });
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

    // Takes the nodes of the tracks and their ancestors from the tree, and makes the tracks refer to them.
    void AddNodes()
    {
        PArray<int32> Moved;
        for (const PAnimationTrack& Track : Clip.Tracks)
        {
            Moved.Add(Track.Node);
        }
        const PArray<int32> Numbers = NumberWithAncestors(Tree, Moved);
        for (int32 Index = 0; Index < Tree.Nodes.Num(); ++Index)
        {
            if (Numbers[Index] != IndexNone)
            {
                const PSceneNode& Node = Tree.Nodes[Index];
                Clip.Nodes.Add({Node.Name, Node.Parent >= 0 ? Numbers[Node.Parent] : -1});
            }
        }
        for (PAnimationTrack& Track : Clip.Tracks)
        {
            Track.Node = Numbers[Track.Node];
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
    const PSceneTree& Tree;
    const PArray<int32>& NodeSkins;
    const PArray<int32>& NodeMorphCounts;
    PString LogName;

    // The tracks refer to the nodes of the tree until AddNodes().
    PAnimationData Clip;
};

// Adds the assets to Result, and their names to the model. Returns how many there are.
PResult<int32> AddAnimations(
    const fastgltf::Asset& Asset,
    const std::vector<fastgltf::Animation>& Animations,
    const PPath& SourceFile,
    const PSceneTree& Tree,
    const PArray<int32>& NodeSkins,
    const PArray<int32>& NodeMorphCounts,
    PModelData& Model,
    PImportResult& Result)
{
    const PArray<PString> Names = MakeNames(Animations, "Animation");
    for (int32 Index = 0; Index < Names.Num(); ++Index)
    {
        const PString LogName = PString::Format("{}, animation {}", SourceFile, Names[Index]);
        PAnimationBuilder Builder(Asset, Tree, NodeSkins, NodeMorphCounts, LogName);
        const PResult<PAnimationData> Clip = Builder.Build(Animations[static_cast<size_t>(Index)]);
        if (!Clip.IsOk())
        {
            return PError{Clip.GetError()};
        }
        if (Clip.GetValue().Tracks.IsEmpty())
        {
            PE_LOG(LogAsset, Warning, "{}: Skipped, because it moves nothing", LogName);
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
    // Six bits for each format.
    constexpr uint32 Formats = (PSkeletonData::FormatVersion << 18) | (PAnimationData::FormatVersion << 12) |
                               (PModelData::FormatVersion << 6) | PMeshData::FormatVersion;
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

PResult<PImportResult>
PGltfImporter::Import(const PPath& SourceFile, const PJsonValue& Settings, const std::atomic<bool>&) const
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
        fastgltf::Category::Scenes | fastgltf::Category::Meshes | fastgltf::Category::Skins |
            fastgltf::Category::Animations);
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
    const PResult<PSceneTree> MadeTree = MakeSceneTree(Asset);
    if (!MadeTree.IsOk())
    {
        return PError{MadeTree.GetError()};
    }
    const PSceneTree& Tree = MadeTree.GetValue();
    const PArray<PString> Names = MakeNames(Asset.meshes, "Mesh");
    const PArray<PGltfSkin> Skins = AddSkeletons(Asset, Tree, SourceFile, Result);
    const PArray<int32> MeshSkins = FindMeshSkins(Asset, Tree, Skins, Names, SourceFile);
    const PArray<PArray<PString>> TargetNames = FindMorphTargetNames(Asset, Bytes.GetValue());

    // Of the meshes.
    PArray<int32> MorphCounts;
    for (int32 Index = 0; Index < Names.Num(); ++Index)
    {
        const PString LogName = PString::Format("{}, mesh {}", SourceFile, Names[Index]);
        const PGltfSkin* Skin = MeshSkins[Index] != IndexNone ? &Skins[MeshSkins[Index]] : nullptr;
        const fastgltf::Mesh& Source = Asset.meshes[static_cast<size_t>(Index)];
        PResult<PMeshData> Mesh = PMeshBuilder(Asset, Source, Skin, TargetNames[Index], LogName).Build();
        if (!Mesh.IsOk())
        {
            return PError{Mesh.GetError()};
        }
        MorphCounts.Add(Mesh.GetValue().MorphTargets.Num());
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

    const PArray<uint8> Bones = FindBones(Tree, Skins);
    const PArray<int32> NodeSkins = FindNodeSkins(Asset, Tree, MeshSkins, Bones);
    const PArray<int32> NodeMorphCounts = FindNodeMorphCounts(Asset, Tree, MorphCounts, Bones);
    PModelData Model = MakeModel(Asset, Tree, Skins, Bones, NodeSkins, NodeMorphCounts, Names, SourceFile);
    const PResult<int32> AnimationCount = AddAnimations(
        Asset, Animations, SourceFile, Tree, NodeSkins, NodeMorphCounts, Model, Result);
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
