#pragma once

#include "Core/Assert.h"
#include "Core/CoreTypes.h"
#include "Core/Memory/UniquePtr.h"
#include "Core/Misc/Name.h"
#include "Scene/ComponentStorage.h"

#include <type_traits>

// The component types of the program. Register a type before a scene uses it.
// Not thread-safe. Register from the thread that runs the frame, at startup.
class PComponentRegistry
{
public:
    // T is a struct of data that can be default-constructed and copied.
    // The name goes to scene files. Registering a type or a name twice is an error.
    template <typename T>
    static void Register(PName Name)
    {
        static_assert(std::is_default_constructible_v<T> && std::is_copy_constructible_v<T>);
        PE_ASSERT(!IsRegistered<T>());
        TypeIndex<T> = Add(Name, &MakeStorageOf<T>);
    }

    template <typename T>
    static bool IsRegistered()
    {
        return TypeIndex<T> != IndexNone;
    }

    // Type indices are 0 to Num() - 1, in the order of registration.
    static int32 Num();
    static PName GetName(int32 InTypeIndex);

    // -1 if no type has the name.
    static int32 FindTypeIndex(PName Name);

private:
    friend class PScene;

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
    static PUniquePtr<PComponentStorageBase> MakeStorage(int32 InTypeIndex);

    template <typename T>
    inline static int32 TypeIndex = IndexNone;
};
