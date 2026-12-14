#include "Asset/AnimationData.h"

#include "AssetCacheFile.h"

#include <utility>

namespace
{
constexpr const char* FileType = "PANM";

bool ReadTrack(PBinaryReader& Reader, int32 NodeCount, PAnimationTrack& OutTrack)
{
    return Reader.ReadValue(OutTrack.Node) && Reader.ReadValue(OutTrack.Property) &&
           Reader.ReadValue(OutTrack.Interpolation) && Reader.ReadValue(OutTrack.WeightCount) &&
           Reader.ReadArray(OutTrack.Times) && Reader.ReadArray(OutTrack.Values) && OutTrack.Node >= 0 &&
           OutTrack.Node < NodeCount && OutTrack.Property <= PAnimationProperty::MorphWeights &&
           (OutTrack.WeightCount > 0) == (OutTrack.Property == PAnimationProperty::MorphWeights) &&
           OutTrack.Interpolation <= PAnimationInterpolation::CubicSpline && !OutTrack.Times.IsEmpty() &&
           OutTrack.Values.Num() == OutTrack.Times.Num() * OutTrack.GetValueSize();
}
}

int32 PAnimationTrack::GetComponentCount() const
{
    switch (Property)
    {
        case PAnimationProperty::Rotation:
            return 4;
        case PAnimationProperty::MorphWeights:
            return WeightCount;
        default:
            return 3;
    }
}

int32 PAnimationTrack::GetValueSize() const
{
    return Interpolation == PAnimationInterpolation::CubicSpline ? GetComponentCount() * 3 : GetComponentCount();
}

PArray<uint8> PAnimationData::Serialize() const
{
    PBinaryWriter Writer = PAssetCacheFile::Begin(FileType, FormatVersion);
    Writer.WriteValue(Duration);
    Writer.WriteValue(static_cast<uint32>(Nodes.Num()));
    for (const PAnimationNode& Node : Nodes)
    {
        Writer.WriteText(Node.Name);
        Writer.WriteValue(Node.Parent);
    }
    Writer.WriteValue(static_cast<uint32>(Tracks.Num()));
    for (const PAnimationTrack& Track : Tracks)
    {
        Writer.WriteValue(Track.Node);
        Writer.WriteValue(Track.Property);
        Writer.WriteValue(Track.Interpolation);
        Writer.WriteValue(Track.WeightCount);
        Writer.WriteArray(Track.Times);
        Writer.WriteArray(Track.Values);
    }
    return PAssetCacheFile::Finish(std::move(Writer));
}

PResult<PAnimationData> PAnimationData::Deserialize(const PArray<uint8>& FileBytes)
{
    if (!PAssetCacheFile::HasType(FileBytes, FileType, FormatVersion))
    {
        return PError{"Not an animation file of this version"};
    }
    PBinaryReader Reader = PAssetCacheFile::ReadBody(FileBytes);
    PAnimationData Animation;
    uint32 NodeCount = 0;
    bool bRead = Reader.ReadValue(Animation.Duration) && Reader.ReadValue(NodeCount);
    for (uint32 Index = 0; bRead && Index < NodeCount; ++Index)
    {
        PAnimationNode Node;
        bRead = Reader.ReadText(Node.Name) && Reader.ReadValue(Node.Parent) && Node.Parent >= -1 &&
                Node.Parent < static_cast<int32>(Index);
        Animation.Nodes.Add(std::move(Node));
    }
    uint32 TrackCount = 0;
    bRead = bRead && Reader.ReadValue(TrackCount);
    for (uint32 Index = 0; bRead && Index < TrackCount; ++Index)
    {
        PAnimationTrack Track;
        bRead = ReadTrack(Reader, Animation.Nodes.Num(), Track);
        Animation.Tracks.Add(std::move(Track));
    }
    if (!bRead)
    {
        return PError{"The animation file is damaged"};
    }
    return Animation;
}
