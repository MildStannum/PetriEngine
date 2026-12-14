#include "Asset/SkeletonData.h"

#include "AssetCacheFile.h"
#include "Core/Assert.h"

#include <utility>

namespace
{
constexpr const char* FileType = "PSKL";
}

void PSkeletonData::GetReferencePose(PArray<PTransform>& OutLocals) const
{
    OutLocals.SetNum(Bones.Num());
    for (int32 Index = 0; Index < Bones.Num(); ++Index)
    {
        OutLocals[Index] = Bones[Index].Reference;
    }
}

void PSkeletonData::MakeSkinMatrices(const PArray<PTransform>& Locals, PArray<PMatrix>& OutMatrices) const
{
    PE_ASSERT(Locals.Num() == Bones.Num());
    OutMatrices.SetNum(Bones.Num());

    // First from each bone to the space of the roots.
    for (int32 Index = 0; Index < Bones.Num(); ++Index)
    {
        const int32 Parent = Bones[Index].Parent;
        const PMatrix Local = Locals[Index].ToMatrix();
        OutMatrices[Index] = Parent >= 0 ? Local * OutMatrices[Parent] : Local;
    }
    for (int32 Index = 0; Index < Bones.Num(); ++Index)
    {
        OutMatrices[Index] = Bones[Index].InverseBind * OutMatrices[Index];
    }
}

PArray<uint8> PSkeletonData::Serialize() const
{
    PBinaryWriter Writer = PAssetCacheFile::Begin(FileType, FormatVersion);
    Writer.WriteValue(static_cast<uint32>(Bones.Num()));
    for (const PSkeletonBone& Bone : Bones)
    {
        Writer.WriteText(Bone.Name);
        Writer.WriteValue(Bone.Parent);
        Writer.WriteValue(Bone.Reference);
        Writer.WriteValue(Bone.InverseBind);
    }
    return PAssetCacheFile::Finish(std::move(Writer));
}

PResult<PSkeletonData> PSkeletonData::Deserialize(const PArray<uint8>& FileBytes)
{
    if (!PAssetCacheFile::HasType(FileBytes, FileType, FormatVersion))
    {
        return PError{"Not a skeleton file of this version"};
    }
    PBinaryReader Reader = PAssetCacheFile::ReadBody(FileBytes);
    uint32 Count = 0;
    bool bRead = Reader.ReadValue(Count);
    PSkeletonData Skeleton;
    for (uint32 Index = 0; bRead && Index < Count; ++Index)
    {
        PSkeletonBone Bone;
        bRead = Reader.ReadText(Bone.Name) && Reader.ReadValue(Bone.Parent) && Reader.ReadValue(Bone.Reference) &&
                Reader.ReadValue(Bone.InverseBind) && Bone.Parent >= -1 && Bone.Parent < static_cast<int32>(Index);
        Skeleton.Bones.Add(std::move(Bone));
    }
    if (!bRead)
    {
        return PError{"The skeleton file is damaged"};
    }
    return Skeleton;
}
