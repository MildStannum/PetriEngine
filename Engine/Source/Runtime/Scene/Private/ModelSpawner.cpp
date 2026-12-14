#include "Scene/ModelSpawner.h"

#include "Asset/AnimationData.h"
#include "Asset/AssetImportManager.h"
#include "Asset/AssetLog.h"
#include "Asset/AssetRegistry.h"
#include "Asset/MeshData.h"
#include "Asset/ModelData.h"
#include "Asset/SkeletonData.h"
#include "Core/Containers/Array.h"
#include "Core/Misc/Guid.h"
#include "Core/Result.h"
#include "Scene/AnimationComponent.h"
#include "Scene/MeshComponent.h"
#include "Scene/MorphComponent.h"
#include "Scene/Scene.h"
#include "Scene/SkeletonComponent.h"

PEntityHandle PModelSpawner::Spawn(
    PScene& Scene,
    const PAssetRegistry& Registry,
    const PAssetImportManager& ImportManager,
    const PGuid& Model,
    PEntityHandle Parent)
{
    const PAssetInfo* Info = Registry.Find(Model);
    if (!Info)
    {
        PE_LOG(LogAsset, Error, "Failed to spawn a model: No asset has the GUID {}", Model.ToString());
        return {};
    }
    if (Info->Type != PModelData::TypeName)
    {
        PE_LOG(
            LogAsset,
            Error,
            "Failed to spawn {}: Its type is {}, not {}",
            Info->VirtualPath,
            Info->Type,
            PModelData::TypeName);
        return {};
    }

    const PResult<PArray<uint8>> Bytes = ImportManager.ReadCache(*Info);
    if (!Bytes.IsOk())
    {
        PE_LOG(LogAsset, Error, "Failed to spawn {}: {}", Info->VirtualPath, Bytes.GetError());
        return {};
    }
    const PResult<PModelData> Data = PModelData::Deserialize(Bytes.GetValue());
    if (!Data.IsOk())
    {
        PE_LOG(LogAsset, Error, "Failed to spawn {}: {}", Info->VirtualPath, Data.GetError());
        return {};
    }

    const PEntityHandle Root = Scene.CreateEntity(Info->Name, Parent);
    PArray<PEntityHandle> Entities;
    for (const PModelNode& Node : Data.GetValue().Nodes)
    {
        const PEntityHandle Entity = Scene.CreateEntity(Node.Name, Node.Parent >= 0 ? Entities[Node.Parent] : Root);
        Entities.Add(Entity);
        Scene.SetTransform(Entity, Node.Transform);
        if (Node.Mesh.IsEmpty())
        {
            continue;
        }

        const PString MeshPath = PAssetRegistry::MakeVirtualPath(Info->SourcePath, PMeshData::TypeName, Node.Mesh);
        if (const PAssetInfo* Mesh = Registry.FindByPath(MeshPath))
        {
            Scene.AddComponent<PMeshComponent>(Entity, {Mesh->Guid});
        }
        else
        {
            PE_LOG(
                LogAsset,
                Warning,
                "{}: The node {} has no mesh, because {} does not exist",
                Info->VirtualPath,
                Node.Name,
                MeshPath);
        }

        if (Node.bMorph)
        {
            Scene.AddComponent<PMorphComponent>(Entity, {});
        }
        if (Node.Skeleton.IsEmpty())
        {
            continue;
        }
        const PString SkeletonPath = PAssetRegistry::MakeVirtualPath(
            Info->SourcePath, PSkeletonData::TypeName, Node.Skeleton);
        if (const PAssetInfo* Skeleton = Registry.FindByPath(SkeletonPath))
        {
            Scene.AddComponent<PSkeletonComponent>(Entity, {Skeleton->Guid, {}});
        }
        else
        {
            PE_LOG(
                LogAsset,
                Warning,
                "{}: The node {} has no skeleton, because {} does not exist",
                Info->VirtualPath,
                Node.Name,
                SkeletonPath);
        }
    }

    const PArray<PString>& Animations = Data.GetValue().Animations;
    if (!Animations.IsEmpty())
    {
        const PString ClipPath = PAssetRegistry::MakeVirtualPath(
            Info->SourcePath, PAnimationData::TypeName, Animations[0]);
        if (const PAssetInfo* Clip = Registry.FindByPath(ClipPath))
        {
            Scene.AddComponent<PAnimationComponent>(Root, {Clip->Guid});
        }
        else
        {
            PE_LOG(LogAsset, Warning, "{}: Has no animation, because {} does not exist", Info->VirtualPath, ClipPath);
        }
    }
    return Root;
}
