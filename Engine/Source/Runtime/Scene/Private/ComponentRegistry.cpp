#include "Scene/ComponentRegistry.h"

#include "Core/Containers/Array.h"

namespace
{
struct PComponentType
{
    PName Name;
    PUniquePtr<PComponentStorageBase> (*MakeStorage)() = nullptr;
    PArray<PComponentField> Fields;
};

PArray<PComponentType>& GetTypes()
{
    static PArray<PComponentType> Types;
    return Types;
}
}

int32 PComponentRegistry::Num()
{
    return GetTypes().Num();
}

PName PComponentRegistry::GetName(int32 InTypeIndex)
{
    return GetTypes()[InTypeIndex].Name;
}

const PArray<PComponentField>& PComponentRegistry::GetFields(int32 InTypeIndex)
{
    return GetTypes()[InTypeIndex].Fields;
}

int32 PComponentRegistry::FindTypeIndex(PName Name)
{
    const PArray<PComponentType>& Types = GetTypes();
    for (int32 Index = 0; Index < Types.Num(); ++Index)
    {
        if (Types[Index].Name == Name)
        {
            return Index;
        }
    }
    return IndexNone;
}

int32 PComponentRegistry::Add(PName Name, PMakeStorageFunction MakeStorage)
{
    PE_ASSERT(!Name.IsNone());
    PE_ASSERT(FindTypeIndex(Name) == IndexNone);
    return GetTypes().Add({Name, MakeStorage, {}});
}

void PComponentRegistry::AddField(int32 InTypeIndex, const PComponentField& Field)
{
    PE_ASSERT(!Field.Name.IsNone());
    PArray<PComponentField>& Fields = GetTypes()[InTypeIndex].Fields;
    for (const PComponentField& Other : Fields)
    {
        PE_ASSERT(Other.Name != Field.Name);
    }
    Fields.Add(Field);
}

PUniquePtr<PComponentStorageBase> PComponentRegistry::MakeStorage(int32 InTypeIndex)
{
    return GetTypes()[InTypeIndex].MakeStorage();
}
