#include "Asset/EngineAssets.h"

#include "Asset/AssetManager.h"
#include "Asset/AssetRegistry.h"
#include "Core/Assert.h"

void PEngineAssets::Create(PAssetManager& AssetManager)
{
    PAssetInfo Info;
    Info.Guid = DefaultMaterial;
    Info.Type = PMaterialData::TypeName;
    Info.Name = "Default";
    Info.VirtualPath = "/Engine/Materials/Default";

    PMaterialData Data;
    Data.Surface = "/Engine/Shaders/Surfaces/Standard.hlsl";
    Data.Values = {{"BaseColor", {0.5, 0.5, 0.5, 1.0}}};
    PE_VERIFY(AssetManager.CreateMaterial(Info, Data).IsValid());
}
