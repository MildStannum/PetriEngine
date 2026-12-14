#include "Animation/AnimationSystem.h"

#include "Animation/AnimationLog.h"
#include "Asset/AnimationData.h"
#include "Asset/AssetManager.h"
#include "Core/Math/Math.h"
#include "Core/Math/Quaternion.h"
#include "Core/Math/Transform.h"
#include "Core/Math/Vector.h"
#include "Scene/AnimationComponent.h"
#include "Scene/Scene.h"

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
    if (Component.bPlaying)
    {
        Component.Time = Advance(Component, Asset.Data.Duration, DeltaSeconds);
    }

    PBinding& Binding = FindOrAddBinding(Entity);
    if (!IsBound(Binding, Scene, Asset.Guid, Asset.Revision))
    {
        Binding.Clip = Asset.Guid;
        Binding.Revision = Asset.Revision;
        Binding.bPosed = false;
        Bind(Binding, Scene, Asset.Data);
    }
    if (!Binding.bPosed || Binding.PoseTime != Component.Time)
    {
        Pose(Binding, Scene, Asset.Data, Component.Time);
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

bool PAnimationSystem::IsBound(const PBinding& Binding, const PScene& Scene, const PGuid& Clip, uint32 Revision)
{
    if (Binding.Clip != Clip || Binding.Revision != Revision)
    {
        return false;
    }
    for (const PEntityHandle Target : Binding.Targets)
    {
        if (Target.IsValid() && !Scene.IsAlive(Target))
        {
            return false;
        }
    }
    return true;
}

void PAnimationSystem::Bind(PBinding& Binding, const PScene& Scene, const PAnimationData& Data)
{
    Binding.Targets.Clear();
    Binding.MissingCount = 0;
    const PString* FirstMissing = nullptr;
    for (const PAnimationNode& Node : Data.Nodes)
    {
        const PEntityHandle Parent = Node.Parent >= 0 ? Binding.Targets[Node.Parent] : Binding.Owner;
        const PEntityHandle Target = Parent.IsValid() ? FindChild(Scene, Parent, Node.Name) : PEntityHandle();
        Binding.Targets.Add(Target);
        if (!Target.IsValid())
        {
            ++Binding.MissingCount;
            FirstMissing = FirstMissing ? FirstMissing : &Node.Name;
        }
    }
    if (FirstMissing)
    {
        PE_LOG(
            LogAnimation,
            Warning,
            "{}: {} of the {} nodes of its clip have no entity below it. The first one is {}",
            Scene.GetName(Binding.Owner),
            Binding.MissingCount,
            Data.Nodes.Num(),
            *FirstMissing);
    }
}

void PAnimationSystem::Pose(const PBinding& Binding, PScene& Scene, const PAnimationData& Data, float Time)
{
    for (const PAnimationTrack& Track : Data.Tracks)
    {
        const PEntityHandle Target = Binding.Targets[Track.Node];
        if (!Target.IsValid())
        {
            continue;
        }
        float Value[4] = {};
        Evaluate(Track, Time, Value);
        PTransform Transform = Scene.GetTransform(Target);
        switch (Track.Property)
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
        }
        Scene.SetTransform(Target, Transform);
    }
}
