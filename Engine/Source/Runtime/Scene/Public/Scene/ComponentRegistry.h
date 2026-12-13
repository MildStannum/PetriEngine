#pragma once

#include "Core/Assert.h"
#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Math/LinearColor.h"
#include "Core/Math/Quaternion.h"
#include "Core/Math/Vector.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Misc/Guid.h"
#include "Core/Misc/Name.h"
#include "Scene/ComponentStorage.h"
#include "Scene/MeshComponent.h"

#include <limits>
#include <memory>
#include <type_traits>

enum class PFieldType : uint8
{
    Bool,
    Int32,
    Float,
    Vector2,
    Vector3,
    Vector4,
    Quaternion,
    Color,
    String,
    // A PGuid of an asset.
    Asset,
    // A PArray<PMaterialOverride>.
    MaterialOverrides,
};

// How an editor shows a field of numbers. Scene files and the values that code sets do not depend on it.
struct PFieldDisplay
{
    // For what is typed or dragged in the editor, in the unit that is shown. Infinite if there is no limit.
    float Min = -std::numeric_limits<float>::infinity();
    float Max = std::numeric_limits<float>::infinity();

    // After the number, such as "cm".
    PString Unit;

    // The field is in radians, and shown in degrees.
    bool bAngle = false;
};

struct PComponentField
{
    PName Name;
    PFieldType Type = PFieldType::Bool;

    // Of PFieldType::Asset, such as "Mesh".
    PName AssetType;

    // In the component, in bytes.
    int32 Offset = 0;
    PFieldDisplay Display;
};

// Names the members of a component that scene files keep. Returned by PComponentRegistry::Register().
template <typename T>
class PComponentTypeBuilder
{
public:
    explicit PComponentTypeBuilder(int32 InTypeIndex) : TypeIndex(InTypeIndex)
    {
    }

    // The name goes to scene files. Using a name twice in a component is an error.
    template <typename MemberType>
    PComponentTypeBuilder& Field(PName Name, MemberType T::* Member, const PFieldDisplay& Display = PFieldDisplay())
    {
        return Add({Name, GetFieldType<MemberType>(), PName(), GetOffset(Member), Display});
    }

    PComponentTypeBuilder& AssetField(PName Name, PGuid T::* Member, PName AssetType)
    {
        return Add({Name, PFieldType::Asset, AssetType, GetOffset(Member), PFieldDisplay()});
    }

private:
    template <typename MemberType>
    static consteval PFieldType GetFieldType()
    {
        if constexpr (std::is_same_v<MemberType, bool>)
        {
            return PFieldType::Bool;
        }
        else if constexpr (std::is_same_v<MemberType, int32>)
        {
            return PFieldType::Int32;
        }
        else if constexpr (std::is_same_v<MemberType, float>)
        {
            return PFieldType::Float;
        }
        else if constexpr (std::is_same_v<MemberType, PVector2>)
        {
            return PFieldType::Vector2;
        }
        else if constexpr (std::is_same_v<MemberType, PVector3>)
        {
            return PFieldType::Vector3;
        }
        else if constexpr (std::is_same_v<MemberType, PVector4>)
        {
            return PFieldType::Vector4;
        }
        else if constexpr (std::is_same_v<MemberType, PQuaternion>)
        {
            return PFieldType::Quaternion;
        }
        else if constexpr (std::is_same_v<MemberType, PLinearColor>)
        {
            return PFieldType::Color;
        }
        else if constexpr (std::is_same_v<MemberType, PArray<PMaterialOverride>>)
        {
            return PFieldType::MaterialOverrides;
        }
        else
        {
            static_assert(
                std::is_same_v<MemberType, PString>, "Not a type of PFieldType. Use AssetField() for a PGuid");
            return PFieldType::String;
        }
    }

    template <typename MemberType>
    static int32 GetOffset(MemberType T::* Member)
    {
        const T Component = T();
        const auto* Start = reinterpret_cast<const uint8*>(std::addressof(Component));
        return static_cast<int32>(reinterpret_cast<const uint8*>(std::addressof(Component.*Member)) - Start);
    }

    PComponentTypeBuilder& Add(const PComponentField& Field);

    int32 TypeIndex;
};

// The component types of the program. Register a type before a scene uses it.
// Not thread-safe. Register from the thread that runs the frame, at startup.
class PComponentRegistry
{
public:
    // T is a struct of data that can be default-constructed and copied.
    // The name goes to scene files. Registering a type or a name twice is an error.
    template <typename T>
    static PComponentTypeBuilder<T> Register(PName Name)
    {
        static_assert(std::is_default_constructible_v<T> && std::is_copy_constructible_v<T>);
        PE_ASSERT(!IsRegistered<T>());
        TypeIndex<T> = Add(Name, &MakeStorageOf<T>);
        return PComponentTypeBuilder<T>(TypeIndex<T>);
    }

    template <typename T>
    static bool IsRegistered()
    {
        return TypeIndex<T> != IndexNone;
    }

    // Type indices are 0 to Num() - 1, in the order of registration.
    static int32 Num();
    static PName GetName(int32 InTypeIndex);

    // In the order they were added. Scene files keep this order. Valid until a type or a field is registered.
    static const PArray<PComponentField>& GetFields(int32 InTypeIndex);

    // -1 if no type has the name.
    static int32 FindTypeIndex(PName Name);

private:
    friend class PScene;
    template <typename T>
    friend class PComponentTypeBuilder;

    using PMakeStorageFunction = PUniquePtr<PComponentStorageBase> (*)();

    template <typename T>
    static PUniquePtr<PComponentStorageBase> MakeStorageOf()
    {
        return PUniquePtr<PComponentStorage<T>>::Make();
    }

    template <typename T>
    static int32 GetTypeIndex()
    {
        PE_ASSERT(IsRegistered<T>());
        return TypeIndex<T>;
    }

    static int32 Add(PName Name, PMakeStorageFunction MakeStorage);
    static void AddField(int32 InTypeIndex, const PComponentField& Field);
    static PUniquePtr<PComponentStorageBase> MakeStorage(int32 InTypeIndex);

    template <typename T>
    inline static int32 TypeIndex = IndexNone;
};

template <typename T>
PComponentTypeBuilder<T>& PComponentTypeBuilder<T>::Add(const PComponentField& Field)
{
    PComponentRegistry::AddField(TypeIndex, Field);
    return *this;
}
