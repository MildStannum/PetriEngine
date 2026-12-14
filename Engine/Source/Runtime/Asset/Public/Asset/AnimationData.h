#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Name.h"
#include "Core/Result.h"

// What a track moves, or an ancestor of it.
struct PAnimationNode
{
    PString Name;

    // Index into PAnimationData::Nodes, smaller than the index of this node. -1 for a root of the source.
    int32 Parent = -1;
};

enum class PAnimationProperty : uint8
{
    Translation,
    Rotation,
    Scale,
};

enum class PAnimationInterpolation : uint8
{
    Step,
    Linear,
    CubicSpline,
};

// One property of one node.
struct PAnimationTrack
{
    // Index into PAnimationData::Nodes.
    int32 Node = 0;
    PAnimationProperty Property = PAnimationProperty::Translation;
    PAnimationInterpolation Interpolation = PAnimationInterpolation::Linear;

    // The seconds of the keys, each later than the one before. Has at least one.
    PArray<float> Times;

    // GetValueSize() floats for each key. Those of CubicSpline are the tangent that comes in, the value and the tangent
    // that goes out.
    PArray<float> Values;

    // 4 for a rotation, and 3 for the others.
    int32 GetComponentCount() const;
    int32 GetValueSize() const;
};

// A clip that moves nodes. The values are relative to the parent, in the units and axes of the engine.
struct PAnimationData
{
    static constexpr uint32 FormatVersion = 1;
    static constexpr const char* CacheExtension = ".panim";
    inline static const PName TypeName = "Animation";

    // Parents come before their children.
    PArray<PAnimationNode> Nodes;

    // At most one for a property of a node.
    PArray<PAnimationTrack> Tracks;

    // The time of the last key, in seconds. The first one is at 0.
    float Duration = 0.0f;

    // The file of the cache: the header of cache files, then the members.
    PArray<uint8> Serialize() const;

    // Does not look at the checksum. PAssetImportManager::ReadCache() does.
    static PResult<PAnimationData> Deserialize(const PArray<uint8>& FileBytes);
};
