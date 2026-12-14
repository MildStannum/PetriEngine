#include "Animation/AnimationSystem.h"

#include "Animation/AnimationLog.h"
#include "Asset/AnimationData.h"
#include "Asset/AssetManager.h"
#include "Asset/SkeletonData.h"
#include "Core/Math/Math.h"
#include "Core/Math/Quaternion.h"
#include "Core/Math/Transform.h"
#include "Core/Math/Vector.h"
#include "Scene/AnimationComponent.h"
#include "Scene/MorphComponent.h"
#include "Scene/Scene.h"
#include "Scene/SkeletonComponent.h"

#include <algorithm>
#include <cmath>
#include <utility>

namespace
{
float Advance(const PAnimationComponent& Component, float Duration, float DeltaSeconds)
{
    if (Duration <= 0.0f)
    {
        return 0.0f;
    }
    const float Time = Component.Time + DeltaSeconds * Component.Speed;
    if (!Component.bLoop)
    {
        return PMath::Clamp(Time, 0.0f, Duration);
    }
    const float Remainder = std::fmod(Time, Duration);
    const float Wrapped = Remainder < 0.0f ? Remainder + Duration : Remainder;

    // Rounding can give Duration for a small negative remainder.
    return Wrapped < Duration ? Wrapped : 0.0f;
}

// Writes GetComponentCount() floats. Before the first key and after the last one, the value is the one of that key.
void Evaluate(const PAnimationTrack& Track, float Time, float* OutValue)
{
    const int32 ComponentCount = Track.GetComponentCount();
    const int32 ValueSize = Track.GetValueSize();
    const bool bCubic = Track.Interpolation == PAnimationInterpolation::CubicSpline;

    // After the tangent that comes in.
    const float* Values = Track.Values.GetData() + (bCubic ? ComponentCount : 0);
    const int32 Next = static_cast<int32>(
        std::upper_bound(Track.Times.Begin(), Track.Times.End(), Time) - Track.Times.Begin());
    const int32 Key = PMath::Max(Next - 1, 0);
    const float* From = Values + Key * ValueSize;
    if (Next == 0 || Next == Track.Times.Num() || Track.Interpolation == PAnimationInterpolation::Step)
    {
        std::copy_n(From, ComponentCount, OutValue);
        return;
    }

    const float* To = From + ValueSize;
    const float Interval = Track.Times[Next] - Track.Times[Key];
    const float Alpha = (Time - Track.Times[Key]) / Interval;
    if (bCubic)
    {
        // The tangents are for a second, and the curve is from 0 to 1.
        const float Alpha2 = Alpha * Alpha;
        const float Alpha3 = Alpha2 * Alpha;
        const float FromWeight = 2.0f * Alpha3 - 3.0f * Alpha2 + 1.0f;
        const float OutTangentWeight = (Alpha3 - 2.0f * Alpha2 + Alpha) * Interval;
        const float ToWeight = 3.0f * Alpha2 - 2.0f * Alpha3;
        const float InTangentWeight = (Alpha3 - Alpha2) * Interval;
        for (int32 Index = 0; Index < ComponentCount; ++Index)
        {
            OutValue[Index] = From[Index] * FromWeight + From[Index + ComponentCount] * OutTangentWeight +
                              To[Index] * ToWeight + To[Index - ComponentCount] * InTangentWeight;
        }
    }
    else if (Track.Property == PAnimationProperty::Rotation)
    {
        const PQuaternion Rotation = PQuaternion::Slerp(
            {From[0], From[1], From[2], From[3]}, {To[0], To[1], To[2], To[3]}, Alpha);
        OutValue[0] = Rotation.X;
        OutValue[1] = Rotation.Y;
        OutValue[2] = Rotation.Z;
        OutValue[3] = Rotation.W;
    }
    else
    {
        for (int32 Index = 0; Index < ComponentCount; ++Index)
        {
            OutValue[Index] = PMath::Lerp(From[Index], To[Index], Alpha);
        }
    }
}

PEntityHandle FindChild(const PScene& Scene, PEntityHandle Parent, const PString& Name)
{
    for (const PEntityHandle Child : Scene.GetChildren(Parent))
    {
        if (Scene.GetName(Child) == Name)
        {
            return Child;
        }
    }
    return {};
}

// The first entity below Parent that has this name and morph targets.
PEntityHandle FindMorphBelow(const PScene& Scene, PEntityHandle Parent, const PString& Name)
{
    for (const PEntityHandle Child : Scene.GetChildren(Parent))
    {
        const bool bFound = Scene.GetName(Child) == Name && Scene.FindComponent<PMorphComponent>(Child);
        const PEntityHandle Found = bFound ? Child : FindMorphBelow(Scene, Child, Name);
        if (Found.IsValid())
        {
            return Found;
        }
    }
    return {};
}

// The entity below Owner whose morph targets the node has. Target is the one at its path, or invalid.
PEntityHandle FindMorph(const PScene& Scene, PEntityHandle Owner, PEntityHandle Target, const PString& Name)
{
    // A mesh that bones move is below the node above the bones, which can be another path.
    const bool bHere = Target.IsValid() && Scene.FindComponent<PMorphComponent>(Target);
    return bHere ? Target : FindMorphBelow(Scene, Owner, Name);
}

// The bone of each node of the clip, or nothing if none has one. Targets has the entities of the nodes, Owner is the
// one above them, and SkeletonParent is the one above the entity of the skeleton.
PArray<int32> FindBones(
    const PAnimationData& Data,
    const PSkeletonData& Skeleton,
    const PArray<PEntityHandle>& Targets,
    PEntityHandle Owner,
    PEntityHandle SkeletonParent)
{
    PArray<int32> Found;
    bool bFound = false;
    for (int32 NodeIndex = 0; NodeIndex < Data.Nodes.Num(); ++NodeIndex)
    {
        const PAnimationNode& Node = Data.Nodes[NodeIndex];
        const PEntityHandle ParentEntity = Node.Parent >= 0 ? Targets[Node.Parent] : Owner;
        const bool bRoot = ParentEntity == SkeletonParent;
        const int32 Parent = bRoot ? -1 : (Node.Parent >= 0 ? Found[Node.Parent] : IndexNone);
        int32 Bone = IndexNone;
        if (!Targets[NodeIndex].IsValid() && (bRoot || Parent != IndexNone))
        {
            for (int32 Index = 0; Index < Skeleton.Bones.Num() && Bone == IndexNone; ++Index)
            {
                const PSkeletonBone& Candidate = Skeleton.Bones[Index];
                if (Candidate.Parent == Parent && Candidate.Name == Node.Name)
                {
                    Bone = Index;
                }
            }
        }
        bFound |= Bone != IndexNone;
        Found.Add(Bone);
    }
    return bFound ? Found : PArray<int32>();
}

void ApplyValue(PAnimationProperty Property, const float* Value, PTransform& Transform)
{
    switch (Property)
    {
        case PAnimationProperty::Translation:
            Transform.Translation = {Value[0], Value[1], Value[2]};
            break;
        case PAnimationProperty::Rotation:
            Transform.Rotation = PQuaternion{Value[0], Value[1], Value[2], Value[3]}.GetNormalized();
            break;
        case PAnimationProperty::Scale:
            Transform.Scale = {Value[0], Value[1], Value[2]};
            break;
        case PAnimationProperty::MorphWeights:
            PE_ASSERT(false);
            break;
    }
}
}

void PAnimationSystem::Update(PScene& Scene, PAssetManager& Assets, float DeltaSeconds)
{
    Stats = PAnimationStats();
    Scene.ForEachComponent<PAnimationComponent>(
        [this, &Scene, &Assets, DeltaSeconds](PEntityHandle Entity, PAnimationComponent& Component)
        {
            UpdatePlayer(Scene, Assets, Entity, Component, DeltaSeconds);
        });

    // The rest are of components that are gone.
    Bindings.SetNum(Stats.PlayerCount);
}

void PAnimationSystem::Reset()
{
    Bindings.Clear();
    Stats = PAnimationStats();
}

const PAnimationStats& PAnimationSystem::GetStats() const
{
    return Stats;
}

void PAnimationSystem::UpdatePlayer(
    PScene& Scene, PAssetManager& Assets, PEntityHandle Entity, PAnimationComponent& Component, float DeltaSeconds)
{
    if (!Component.Clip.IsValid())
    {
        return;
    }
    const PAnimationAssetHandle Handle = Assets.LoadAnimation(Component.Clip);
    if (!Handle.IsValid())
    {
        return;
    }
    const PAnimationAsset& Asset = Assets.GetAnimation(Handle);

    // Advance() would take the end of a loop to its start.
    if (Component.bPlaying && DeltaSeconds != 0.0f)
    {
        Component.Time = Advance(Component, Asset.Data.Duration, DeltaSeconds);
    }

    SkeletonsFound.Clear();
    FindSkeletons(Scene, Assets, Entity);
    PBinding& Binding = FindOrAddBinding(Entity);
    if (!IsBound(Binding, Scene, Asset.Guid, Asset.Revision))
    {
        Binding.Clip = Asset.Guid;
        Binding.Revision = Asset.Revision;
        Binding.bPosed = false;
        Bind(Binding, Scene, Assets, Asset.Data);
    }
    if (!Binding.bPosed || Binding.PoseTime != Component.Time)
    {
        Pose(Binding, Scene, Assets, Asset.Data, Component.Time);
        Binding.PoseTime = Component.Time;
        Binding.bPosed = true;
    }
    ++Stats.PlayerCount;
    Stats.TrackCount += Asset.Data.Tracks.Num();
    Stats.MissingNodeCount += Binding.MissingCount;
}

PAnimationSystem::PBinding& PAnimationSystem::FindOrAddBinding(PEntityHandle Owner)
{
    const int32 Index = Stats.PlayerCount;
    for (int32 Other = Index; Other < Bindings.Num(); ++Other)
    {
        if (Bindings[Other].Owner == Owner)
        {
            if (Other != Index)
            {
                std::swap(Bindings[Other], Bindings[Index]);
            }
            return Bindings[Index];
        }
    }
    PBinding Binding;
    Binding.Owner = Owner;
    Bindings.Add(std::move(Binding));
    if (Index != Bindings.Num() - 1)
    {
        std::swap(Bindings[Index], Bindings.Last());
    }
    return Bindings[Index];
}

void PAnimationSystem::FindSkeletons(const PScene& Scene, PAssetManager& Assets, PEntityHandle Parent)
{
    for (const PEntityHandle Child : Scene.GetChildren(Parent))
    {
        const PSkeletonComponent* Component = Scene.FindComponent<PSkeletonComponent>(Child);
        const PSkeletonAssetHandle Skeleton = Component && Component->Skeleton.IsValid()
                                                  ? Assets.LoadSkeleton(Component->Skeleton)
                                                  : PSkeletonAssetHandle();
        if (Skeleton.IsValid())
        {
            PSkeletonBinding& Found = SkeletonsFound.Emplace();
            Found.Entity = Child;
            Found.Skeleton = Skeleton;
            Found.Revision = Assets.GetSkeleton(Skeleton).Revision;
        }
        FindSkeletons(Scene, Assets, Child);
    }
}

bool PAnimationSystem::IsBound(const PBinding& Binding, const PScene& Scene, const PGuid& Clip, uint32 Revision) const
{
    if (Binding.Clip != Clip || Binding.Revision != Revision || Binding.Skeletons.Num() != SkeletonsFound.Num())
    {
        return false;
    }
    for (int32 Index = 0; Index < SkeletonsFound.Num(); ++Index)
    {
        const PSkeletonBinding& Bound = Binding.Skeletons[Index];
        const PSkeletonBinding& Found = SkeletonsFound[Index];

        // A component that was added again has no pose.
        const PSkeletonComponent* Component = Scene.FindComponent<PSkeletonComponent>(Found.Entity);
        if (Bound.Entity != Found.Entity || Bound.Skeleton != Found.Skeleton || Bound.Revision != Found.Revision ||
            (!Bound.Bones.IsEmpty() && Component->SkinMatrices.Num() != Bound.Locals.Num()))
        {
            return false;
        }
    }
    for (const PEntityHandle Target : Binding.Targets)
    {
        if (Target.IsValid() && !Scene.IsAlive(Target))
        {
            return false;
        }
    }
    for (const PEntityHandle Target : Binding.MorphTargets)
    {
        if (!Target.IsValid())
        {
            continue;
        }

        // A component that was added again has no weights.
        const PMorphComponent* Component = Scene.IsAlive(Target) ? Scene.FindComponent<PMorphComponent>(Target)
                                                                 : nullptr;
        if (!Component || Component->Weights.IsEmpty())
        {
            return false;
        }
    }
    return true;
}

void PAnimationSystem::Bind(
    PBinding& Binding, const PScene& Scene, const PAssetManager& Assets, const PAnimationData& Data) const
{
    const auto IsRootBone = [this, &Scene, &Assets](PEntityHandle Parent, const PString& Name)
    {
        for (const PSkeletonBinding& Skeleton : SkeletonsFound)
        {
            if (Scene.GetParent(Skeleton.Entity) != Parent)
            {
                continue;
            }
            for (const PSkeletonBone& Bone : Assets.GetSkeleton(Skeleton.Skeleton).Data.Bones)
            {
                if (Bone.Parent < 0 && Bone.Name == Name)
                {
                    return true;
                }
            }
        }
        return false;
    };
    Binding.Targets.Clear();
    Binding.MorphTargets.Clear();
    Binding.MissingCount = 0;
    const PString* FirstMissing = nullptr;
    PArray<uint8> Found;
    for (const PAnimationNode& Node : Data.Nodes)
    {
        const PEntityHandle Parent = Node.Parent >= 0 ? Binding.Targets[Node.Parent] : Binding.Owner;

        // An entity next to the bones can have the name of one.
        const bool bEntity = Parent.IsValid() && !IsRootBone(Parent, Node.Name);
        Binding.Targets.Add(bEntity ? FindChild(Scene, Parent, Node.Name) : PEntityHandle());
    }
    Binding.Skeletons = SkeletonsFound;
    for (PSkeletonBinding& Skeleton : Binding.Skeletons)
    {
        Skeleton.Bones = FindBones(
            Data,
            Assets.GetSkeleton(Skeleton.Skeleton).Data,
            Binding.Targets,
            Binding.Owner,
            Scene.GetParent(Skeleton.Entity));
    }
    for (int32 Node = 0; Node < Data.Nodes.Num(); ++Node)
    {
        bool bFound = Binding.Targets[Node].IsValid();
        for (const PSkeletonBinding& Skeleton : Binding.Skeletons)
        {
            bFound |= !Skeleton.Bones.IsEmpty() && Skeleton.Bones[Node] != IndexNone;
        }
        Found.Add(bFound);
    }
    for (const PAnimationTrack& Track : Data.Tracks)
    {
        PEntityHandle Target;
        if (Track.Property == PAnimationProperty::MorphWeights)
        {
            Target = FindMorph(Scene, Binding.Owner, Binding.Targets[Track.Node], Data.Nodes[Track.Node].Name);
            Found[Track.Node] = Target.IsValid();
        }
        Binding.MorphTargets.Add(Target);
    }
    for (int32 Node = 0; Node < Found.Num(); ++Node)
    {
        if (!Found[Node])
        {
            ++Binding.MissingCount;
            FirstMissing = FirstMissing ? FirstMissing : &Data.Nodes[Node].Name;
        }
    }
    if (FirstMissing)
    {
        PE_LOG(
            LogAnimation,
            Warning,
            "{}: {} of the {} nodes of its clip have no entity, bone or morph targets below it. The first one is {}",
            Scene.GetName(Binding.Owner),
            Binding.MissingCount,
            Data.Nodes.Num(),
            *FirstMissing);
    }
}

void PAnimationSystem::Pose(
    PBinding& Binding, PScene& Scene, const PAssetManager& Assets, const PAnimationData& Data, float Time)
{
    for (PSkeletonBinding& Skeleton : Binding.Skeletons)
    {
        if (!Skeleton.Bones.IsEmpty())
        {
            Assets.GetSkeleton(Skeleton.Skeleton).Data.GetReferencePose(Skeleton.Locals);
        }
    }
    for (int32 Index = 0; Index < Data.Tracks.Num(); ++Index)
    {
        const PAnimationTrack& Track = Data.Tracks[Index];
        if (Track.Property == PAnimationProperty::MorphWeights)
        {
            if (Binding.MorphTargets[Index].IsValid())
            {
                PArray<float>& Weights = Scene.FindComponent<PMorphComponent>(Binding.MorphTargets[Index])->Weights;
                Weights.SetNum(Track.WeightCount);
                Evaluate(Track, Time, Weights.GetData());
            }
            continue;
        }
        float Value[4] = {};
        Evaluate(Track, Time, Value);
        const PEntityHandle Target = Binding.Targets[Track.Node];
        if (Target.IsValid())
        {
            PTransform Transform = Scene.GetTransform(Target);
            ApplyValue(Track.Property, Value, Transform);
            Scene.SetTransform(Target, Transform);
        }
        for (PSkeletonBinding& Skeleton : Binding.Skeletons)
        {
            const int32 Bone = !Skeleton.Bones.IsEmpty() ? Skeleton.Bones[Track.Node] : IndexNone;
            if (Bone != IndexNone)
            {
                ApplyValue(Track.Property, Value, Skeleton.Locals[Bone]);
            }
        }
    }
    for (const PSkeletonBinding& Skeleton : Binding.Skeletons)
    {
        if (Skeleton.Bones.IsEmpty())
        {
            continue;
        }
        PSkeletonComponent* Component = Scene.FindComponent<PSkeletonComponent>(Skeleton.Entity);
        Assets.GetSkeleton(Skeleton.Skeleton).Data.MakeSkinMatrices(Skeleton.Locals, Component->SkinMatrices);
    }
}
