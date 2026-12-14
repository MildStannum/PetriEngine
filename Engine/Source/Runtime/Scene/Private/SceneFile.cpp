#include "Scene/SceneFile.h"

#include "Asset/AssetRegistry.h"
#include "Core/Assert.h"
#include "Core/Containers/String.h"
#include "Core/Math/Transform.h"
#include "Core/Misc/Guid.h"
#include "Core/Misc/Name.h"
#include "Core/Platform/FileSystem.h"
#include "Scene/ComponentRegistry.h"
#include "Scene/MeshComponent.h"
#include "Scene/Scene.h"
#include "Scene/SceneLog.h"

#include <cmath>
#include <limits>
#include <utility>

namespace
{
constexpr const char* FormatType = "Scene";

// 0 if the type is not an array of numbers.
int32 GetFloatCount(PFieldType Type)
{
    switch (Type)
    {
        case PFieldType::Vector2:
            return 2;
        case PFieldType::Vector3:
            return 3;
        case PFieldType::Vector4:
        case PFieldType::Quaternion:
        case PFieldType::Color:
            return 4;
        default:
            return 0;
    }
}

// Null if the GUID is not valid.
PJsonValue WriteAsset(const PAssetRegistry& Registry, const PGuid& Guid)
{
    if (!Guid.IsValid())
    {
        return PJsonValue();
    }
    return Registry.MakeReference(Guid).ToJson();
}

PJsonValue WriteField(const PAssetRegistry& Registry, PFieldType Type, const void* Value)
{
    switch (Type)
    {
        case PFieldType::Bool:
            return *static_cast<const bool*>(Value);
        case PFieldType::Int32:
            return *static_cast<const int32*>(Value);
        case PFieldType::Float:
            return *static_cast<const float*>(Value);
        case PFieldType::String:
            return PStringView(*static_cast<const PString*>(Value));
        case PFieldType::Asset:
            return WriteAsset(Registry, *static_cast<const PGuid*>(Value));
        case PFieldType::MaterialOverrides:
        {
            PJsonValue Json = PJsonValue::MakeArray();
            for (const PMaterialOverride& Override : *static_cast<const PArray<PMaterialOverride>*>(Value))
            {
                PJsonValue Item = PJsonValue::MakeObject();
                Item.Set("Slot", PStringView(Override.Slot));
                Item.Set("Material", WriteAsset(Registry, Override.Material));
                Json.Add(std::move(Item));
            }
            return Json;
        }
        default:
        {
            PJsonValue Json = PJsonValue::MakeArray();
            for (int32 Index = 0; Index < GetFloatCount(Type); ++Index)
            {
                Json.Add(static_cast<const float*>(Value)[Index]);
            }
            return Json;
        }
    }
}

bool ReadFloat(const PJsonValue& Json, float& OutValue)
{
    const float Value = static_cast<float>(Json.GetNumber());
    if (!Json.IsNumber() || !std::isfinite(Value))
    {
        return false;
    }
    OutValue = Value;
    return true;
}

bool ReadAsset(const PAssetRegistry& Registry, const PJsonValue& Json, PGuid& OutGuid)
{
    if (Json.IsNull())
    {
        OutGuid = PGuid();
        return true;
    }
    const PResult<PAssetReference> Read = PAssetReference::FromJson(Json);
    if (!Read.IsOk())
    {
        return false;
    }
    const PAssetReference& Reference = Read.GetValue();
    const PAssetInfo* Info = Registry.Resolve(Reference);
    if (!Info)
    {
        PE_LOG(
            LogScene,
            Warning,
            "No asset has the GUID {} or the path \"{}\". Keeping the GUID",
            Reference.Guid.ToString(),
            Reference.Path);
    }
    OutGuid = Info ? Info->Guid : Reference.Guid;
    return true;
}

bool ReadMaterialOverrides(const PAssetRegistry& Registry, const PJsonValue& Json, PArray<PMaterialOverride>& OutValue)
{
    if (!Json.IsArray())
    {
        return false;
    }
    PArray<PMaterialOverride> Overrides;
    for (int32 Index = 0; Index < Json.Num(); ++Index)
    {
        const PJsonValue& Item = Json[Index];
        PMaterialOverride& Override = Overrides.Emplace();
        if (!Item["Slot"].IsString() || !ReadAsset(Registry, Item["Material"], Override.Material))
        {
            return false;
        }
        Override.Slot = Item["Slot"].GetString();
    }
    OutValue = std::move(Overrides);
    return true;
}

// Returns false and leaves the value as it is if the JSON does not fit the type.
bool ReadField(const PAssetRegistry& Registry, const PJsonValue& Json, PFieldType Type, void* Value)
{
    switch (Type)
    {
        case PFieldType::Bool:
            if (!Json.IsBool())
            {
                return false;
            }
            *static_cast<bool*>(Value) = Json.GetBool();
            return true;
        case PFieldType::Int32:
        {
            const double Number = Json.GetNumber();
            if (!Json.IsNumber() || std::trunc(Number) != Number || Number < std::numeric_limits<int32>::min() ||
                Number > std::numeric_limits<int32>::max())
            {
                return false;
            }
            *static_cast<int32*>(Value) = static_cast<int32>(Number);
            return true;
        }
        case PFieldType::Float:
            return ReadFloat(Json, *static_cast<float*>(Value));
        case PFieldType::String:
            if (!Json.IsString())
            {
                return false;
            }
            *static_cast<PString*>(Value) = Json.GetString();
            return true;
        case PFieldType::Asset:
            return ReadAsset(Registry, Json, *static_cast<PGuid*>(Value));
        case PFieldType::MaterialOverrides:
            return ReadMaterialOverrides(Registry, Json, *static_cast<PArray<PMaterialOverride>*>(Value));
        default:
        {
            float Numbers[4] = {};
            const int32 Count = GetFloatCount(Type);
            if (!Json.IsArray() || Json.Num() != Count)
            {
                return false;
            }
            for (int32 Index = 0; Index < Count; ++Index)
            {
                if (!ReadFloat(Json[Index], Numbers[Index]))
                {
                    return false;
                }
            }
            for (int32 Index = 0; Index < Count; ++Index)
            {
                static_cast<float*>(Value)[Index] = Numbers[Index];
            }
            return true;
        }
    }
}

PJsonValue WriteComponents(const PScene& Scene, const PAssetRegistry& Registry, PEntityHandle Entity)
{
    PJsonValue Json = PJsonValue::MakeObject();
    for (int32 TypeIndex = 0; TypeIndex < PComponentRegistry::Num(); ++TypeIndex)
    {
        const auto* Component = static_cast<const uint8*>(Scene.FindComponent(Entity, TypeIndex));
        if (!Component)
        {
            continue;
        }
        PJsonValue Fields = PJsonValue::MakeObject();
        for (const PComponentField& Field : PComponentRegistry::GetFields(TypeIndex))
        {
            Fields.Set(Field.Name.ToString(), WriteField(Registry, Field.Type, Component + Field.Offset));
        }
        Json.Set(PComponentRegistry::GetName(TypeIndex).ToString(), std::move(Fields));
    }
    return Json;
}

// All but the name.
void WriteValues(const PScene& Scene, const PAssetRegistry& Registry, PEntityHandle Entity, PJsonValue& Json)
{
    const PTransform& Transform = Scene.GetTransform(Entity);
    Json.Set("Translation", WriteField(Registry, PFieldType::Vector3, &Transform.Translation));
    Json.Set("Rotation", WriteField(Registry, PFieldType::Quaternion, &Transform.Rotation));
    Json.Set("Scale", WriteField(Registry, PFieldType::Vector3, &Transform.Scale));
    Json.Set("Components", WriteComponents(Scene, Registry, Entity));
}

// With its descendants. Parent is an index into Entities.
void WriteTree(
    const PScene& Scene,
    const PAssetRegistry& Registry,
    PEntityHandle Entity,
    int32 Parent,
    bool bWithTransient,
    PJsonValue& Entities)
{
    if (!bWithTransient && Scene.IsTransient(Entity))
    {
        return;
    }
    PJsonValue Json = PJsonValue::MakeObject();
    Json.Set("Name", PStringView(Scene.GetName(Entity)));
    Json.Set("Parent", Parent);
    if (Scene.IsMarkedTransient(Entity))
    {
        Json.Set("Transient", true);
    }
    WriteValues(Scene, Registry, Entity, Json);

    const int32 EntityIndex = Entities.Num();
    Entities.Add(std::move(Json));
    for (const PEntityHandle Child : Scene.GetChildren(Entity))
    {
        WriteTree(Scene, Registry, Child, EntityIndex, bWithTransient, Entities);
    }
}

const PComponentField* FindField(int32 TypeIndex, PStringView Name)
{
    for (const PComponentField& Field : PComponentRegistry::GetFields(TypeIndex))
    {
        if (Field.Name.ToString() == Name)
        {
            return &Field;
        }
    }
    return nullptr;
}

// Keeps the components that are not in the JSON.
void ReadComponents(PScene& Scene, const PAssetRegistry& Registry, const PJsonValue& Json, PEntityHandle Entity)
{
    const PString& EntityName = Scene.GetName(Entity);
    if (!Json.IsObject())
    {
        if (!Json.IsNull())
        {
            PE_LOG(LogScene, Warning, "{}: Skipped \"Components\", which must be an object", EntityName);
        }
        return;
    }
    for (const PJsonMember& Component : Json.GetMembers())
    {
        const int32 TypeIndex = PComponentRegistry::FindTypeIndex(PName(PStringView(Component.Key)));
        if (TypeIndex == IndexNone || !Component.Value.IsObject())
        {
            PE_LOG(
                LogScene,
                Warning,
                "{}: Skipped the component {}, which {}",
                EntityName,
                Component.Key,
                TypeIndex == IndexNone ? "is not registered" : "must be an object");
            continue;
        }

        void* Existing = Scene.FindComponent(Entity, TypeIndex);
        auto* Data = static_cast<uint8*>(Existing ? Existing : Scene.AddComponent(Entity, TypeIndex));
        for (const PJsonMember& Member : Component.Value.GetMembers())
        {
            const PComponentField* Field = FindField(TypeIndex, Member.Key);
            if (!Field || !ReadField(Registry, Member.Value, Field->Type, Data + Field->Offset))
            {
                PE_LOG(
                    LogScene,
                    Warning,
                    "{}: Skipped the field {}.{}, which {}",
                    EntityName,
                    Component.Key,
                    Member.Key,
                    Field ? "has a value of another type" : "is not registered");
            }
        }
    }
}

PTransform ReadTransform(const PAssetRegistry& Registry, const PJsonValue& Json, const PString& EntityName)
{
    PTransform Transform;
    const auto Read = [&Registry, &Json, &EntityName](const char* Key, PFieldType Type, void* Value)
    {
        if (Json.Contains(Key) && !ReadField(Registry, Json[Key], Type, Value))
        {
            PE_LOG(LogScene, Warning, "{}: Skipped \"{}\", which has a value of another type", EntityName, Key);
        }
    };
    Read("Translation", PFieldType::Vector3, &Transform.Translation);
    Read("Rotation", PFieldType::Quaternion, &Transform.Rotation);
    Read("Scale", PFieldType::Vector3, &Transform.Scale);
    return Transform;
}

PResult<void> CheckStructure(const PJsonValue& Json)
{
    if (!(Json["Type"].GetString() == FormatType))
    {
        return PError{PString::Format("\"Type\" must be \"{}\"", FormatType)};
    }
    const double Version = Json["Version"].GetNumber();
    if (Version < 1 || Version > PSceneFile::Version)
    {
        return PError{PString::Format("\"Version\" must be 1 to {}", PSceneFile::Version)};
    }
    const PJsonValue& Entities = Json["Entities"];
    if (!Entities.IsArray())
    {
        return PError{"\"Entities\" must be an array"};
    }
    for (int32 Index = 0; Index < Entities.Num(); ++Index)
    {
        const PJsonValue& Parent = Entities[Index]["Parent"];
        const double Number = Parent.GetNumber();
        if (!Parent.IsNumber() || std::trunc(Number) != Number || Number < IndexNone || Number >= Index)
        {
            return PError{
                PString::Format("Entity {}: \"Parent\" must be the index of an entity before it, or -1", Index)};
        }
    }
    return {};
}
}

PJsonValue PSceneFile::Write(
    const PScene& Scene, const PAssetRegistry& Registry, const PArray<PEntityHandle>& Roots, bool bWithTransient)
{
    PJsonValue Entities = PJsonValue::MakeArray();
    for (const PEntityHandle Root : Roots)
    {
        WriteTree(Scene, Registry, Root, IndexNone, bWithTransient, Entities);
    }

    PJsonValue Json = PJsonValue::MakeObject();
    Json.Set("Type", FormatType);
    Json.Set("Version", Version);
    Json.Set("Entities", std::move(Entities));
    return Json;
}

PResult<PArray<PEntityHandle>>
PSceneFile::Read(PScene& Scene, const PAssetRegistry& Registry, const PJsonValue& Json, PEntityHandle Parent)
{
    PE_ASSERT(!Parent.IsValid() || Scene.IsAlive(Parent));
    const PResult<void> Checked = CheckStructure(Json);
    if (!Checked.IsOk())
    {
        return PError{Checked.GetError()};
    }

    const PJsonValue& Entries = Json["Entities"];
    PArray<PEntityHandle> Entities;
    PArray<PEntityHandle> Roots;
    for (int32 Index = 0; Index < Entries.Num(); ++Index)
    {
        const PJsonValue& Entry = Entries[Index];
        const int32 ParentIndex = static_cast<int32>(Entry["Parent"].GetInt());
        const PString Name = Entry["Name"].GetString();
        const PEntityHandle Entity = Scene.CreateEntity(
            Name, ParentIndex == IndexNone ? Parent : Entities[ParentIndex]);
        Scene.SetTransient(Entity, Entry["Transient"].GetBool());
        Scene.SetTransform(Entity, ReadTransform(Registry, Entry, Name));
        ReadComponents(Scene, Registry, Entry["Components"], Entity);
        Entities.Add(Entity);
        if (ParentIndex == IndexNone)
        {
            Roots.Add(Entity);
        }
    }
    return Roots;
}

PJsonValue PSceneFile::WriteEntity(const PScene& Scene, const PAssetRegistry& Registry, PEntityHandle Entity)
{
    PJsonValue Json = PJsonValue::MakeObject();
    Json.Set("Name", PStringView(Scene.GetName(Entity)));
    WriteValues(Scene, Registry, Entity, Json);
    return Json;
}

void PSceneFile::ApplyEntity(
    PScene& Scene, const PAssetRegistry& Registry, PEntityHandle Entity, const PJsonValue& Json)
{
    const PString Name = Json["Name"].GetString();
    Scene.SetName(Entity, Name);
    Scene.SetTransform(Entity, ReadTransform(Registry, Json, Name));
    const PJsonValue& Components = Json["Components"];
    for (int32 TypeIndex = 0; TypeIndex < PComponentRegistry::Num(); ++TypeIndex)
    {
        if (Scene.FindComponent(Entity, TypeIndex) &&
            !Components.Contains(PComponentRegistry::GetName(TypeIndex).ToString()))
        {
            Scene.RemoveComponent(Entity, TypeIndex);
        }
    }
    ReadComponents(Scene, Registry, Components, Entity);
}

PResult<void> PSceneFile::Save(
    const PScene& Scene, const PAssetRegistry& Registry, const PArray<PEntityHandle>& Roots, const PPath& File)
{
    const PString Text = PJson::Write(Write(Scene, Registry, Roots));
    return PFileSystem::WriteBytesAtomic(File, Text.CStr(), static_cast<uint64>(Text.Length()));
}

PResult<PArray<PEntityHandle>>
PSceneFile::Load(PScene& Scene, const PAssetRegistry& Registry, const PPath& File, PEntityHandle Parent)
{
    const PResult<PJsonValue> Json = PJson::Load(File);
    if (!Json.IsOk())
    {
        // This message has the path.
        return PError{Json.GetError()};
    }
    PResult<PArray<PEntityHandle>> Roots = Read(Scene, Registry, Json.GetValue(), Parent);
    if (!Roots.IsOk())
    {
        return PError{PString::Format("{}: {}", File, Roots.GetError())};
    }
    return Roots;
}
