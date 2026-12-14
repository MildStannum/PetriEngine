#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Math/Transform.h"
#include "Core/Misc/Name.h"
#include "Core/Result.h"

struct PModelNode
{
    PString Name;

    // Index into PModelData::Nodes, smaller than the index of this node. -1 for a root.
    int32 Parent = -1;

    // Relative to the parent, in the units and axes of the engine.
    PTransform Transform;

    // The name of a mesh asset of the same source. Empty if the node has no mesh.
    PString Mesh;

    // The name of the skeleton asset of the same source that moves the mesh. Empty if none does.
    PString Skeleton;

    // Whether the mesh has morph targets.
    bool bMorph = false;
};

// The node tree of a source file, such as the default scene of a glTF. Bones are not in it, but in the skeletons.
struct PModelData
{
    static constexpr uint32 FormatVersion = 4;
    static constexpr const char* CacheExtension = ".pmodel";
    inline static const PName TypeName = "Model";

    // Parents come before their children.
    PArray<PModelNode> Nodes;

    // The names of the animation assets of the same source, in the order of the source.
    PArray<PString> Animations;

    // The file of the cache: the header of cache files, then the members.
    PArray<uint8> Serialize() const;

    // Does not look at the checksum. PAssetImportManager::ReadCache() does.
    static PResult<PModelData> Deserialize(const PArray<uint8>& FileBytes);
};
