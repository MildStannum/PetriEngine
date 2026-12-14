#include "Rendering/Ibl.h"

#include "Asset/AssetManager.h"
#include "Asset/AssetRegistry.h"
#include "Asset/TextureData.h"
#include "Core/Math/Math.h"
#include "Launch/Engine.h"
#include "Launch/FrameNames.h"
#include "RenderCore/RenderGraph.h"
#include "Rendering/SamplePassConstants.h"
#include "RHI/CommandList.h"
#include "RHI/Device.h"

#include <imgui.h>

#include <cmath>

namespace
{
const PName EnvironmentName = "IblEnvironment";
const PName IrradianceName = "IblIrradiance";
const PName PrefilteredName = "IblPrefiltered";

constexpr const char* PanoramaDirectory = "/Project/Content/Environments/";
constexpr const char* DefaultPanorama = "photo_studio_loft_hall_4k.hdr:Texture/photo_studio_loft_hall_4k";

constexpr int32 EnvironmentSize = 512;
constexpr int32 EnvironmentMipCount = 10;
constexpr int32 IrradianceSize = 32;
constexpr int32 PrefilteredSize = 256;

// Down to 4 x 4. The roughness goes from 0 to 1 over them.
constexpr int32 PrefilteredMipCount = 7;

constexpr int32 FaceCount = 6;

// Matches numthreads in the shaders.
constexpr int32 GroupSize = 8;

// Matches PDrawConstants in the shaders that bake. Only Prefilter.hlsl reads the roughness.
struct PBakeConstants
{
    uint32 SourceIndex;
    uint32 TargetIndex;
    float Roughness = 0.0f;
};

// Matches PDrawConstants in Sky.hlsl.
struct PSkyConstants
{
    uint32 EnvironmentIndex;
    float Intensity;
    PVector2 Rotation;
};

PShaderHandle LoadShader(PEngine& Engine, const char* Name, const char* EntryPoint, PShaderStage Stage)
{
    PShaderDesc Desc;
    Desc.VirtualPath = PString::Format("/Project/Shaders/Rendering/Ibl/{}.hlsl", Name);
    Desc.EntryPoint = EntryPoint;
    Desc.Stage = Stage;
    return Engine.GetShaderLibrary().Load(Desc);
}

PTextureHandle CreateCube(PDevice& Device, PName Name, int32 Size, int32 MipCount)
{
    PTextureDesc Desc;
    Desc.Width = Size;
    Desc.Height = Size;
    Desc.MipCount = MipCount;
    Desc.Format = PPixelFormat::R16G16B16A16Float;
    Desc.Usage = PTextureUsage::ShaderResource | PTextureUsage::UnorderedAccess;
    Desc.bCube = true;
    return Device.CreateTexture(Desc, Name.ToString());
}

void DispatchFaces(PRenderGraphContext& Context, const PBakeConstants& Constants, int32 Size)
{
    const int32 GroupCount = (Size + GroupSize - 1) / GroupSize;
    PCommandList& List = Context.GetCommandList();
    List.SetDrawConstants(Constants);
    List.Dispatch(GroupCount, GroupCount, FaceCount);
}
}

void PIbl::Initialize(PEngine& Engine)
{
    const char* Names[] = {"EnvironmentCube", "EnvironmentMip", "Irradiance", "Prefilter"};
    for (int32 Index = 0; Index < BakePassCount; ++Index)
    {
        BakeShaders[Index] = LoadShader(Engine, Names[Index], "ComputeMain", PShaderStage::Compute);
    }
    SkyShader = LoadShader(Engine, "Sky", "PixelMain", PShaderStage::Pixel);
    PanoramaPath = PString::Format("{}{}", PanoramaDirectory, DefaultPanorama);
}

void PIbl::Shutdown(PEngine& Engine)
{
    for (const PTextureHandle Cube : {Environment, IrradianceCube, PrefilteredCube})
    {
        if (Cube.IsValid())
        {
            Engine.GetDevice().DestroyTexture(Cube);
        }
    }
}

void PIbl::ShowUi(PEngine& Engine)
{
    const PAssetRegistry& Registry = Engine.GetAssetRegistry();
    const PAssetInfo* Selected = Registry.FindByPath(PanoramaPath);
    ImGui::Checkbox("IBL", &bEnabled);
    ImGui::BeginDisabled(!bEnabled);
    if (ImGui::BeginCombo("Panorama", Selected ? Selected->Name.CStr() : "Not found"))
    {
        for (const PAssetInfo& Info : Registry.GetAssets(PTextureData::TypeName))
        {
            if (PStringView(Info.VirtualPath).StartsWith(PanoramaDirectory) &&
                ImGui::Selectable(Info.Name.CStr(), Info.VirtualPath == PanoramaPath))
            {
                PanoramaPath = Info.VirtualPath;
            }
        }
        ImGui::EndCombo();
    }
    if (!Selected)
    {
        ImGui::TextUnformatted("Put .hdr files into Content/Environments.");
    }
    constexpr ImGuiSliderFlags IntensityFlags = ImGuiSliderFlags_AlwaysClamp | ImGuiSliderFlags_Logarithmic;
    ImGui::SliderFloat("Intensity", &Intensity, 100.0f, 100000.0f, "%.0f nit", IntensityFlags);
    ImGui::SliderFloat("Rotation", &Angle, -180.0f, 180.0f, "%.0f deg", ImGuiSliderFlags_AlwaysClamp);
    ImGui::EndDisabled();
}

bool PIbl::HasPanorama(PEngine& Engine) const
{
    return Engine.GetAssetRegistry().FindByPath(PanoramaPath) != nullptr;
}

void PIbl::Update(PEngine& Engine)
{
    Panorama = PTextureHandle();
    if (!bEnabled)
    {
        return;
    }

    // Each frame, because the asset can be imported or replaced at any time.
    if (const PAssetInfo* Info = Engine.GetAssetRegistry().FindByPath(PanoramaPath))
    {
        PAssetManager& Assets = Engine.GetAssetManager();
        const PTextureAssetHandle Asset = Assets.LoadTexture(Info->Guid);
        if (Asset.IsValid())
        {
            Panorama = Assets.GetTexture(Asset).Texture;
            if (LoadedPanorama != Info->Guid)
            {
                Assets.UnloadTexture(LoadedPanorama);
                LoadedPanorama = Info->Guid;
            }
        }
    }
}

void PIbl::AddBakePasses(PEngine& Engine, PRenderGraph& Graph)
{
    if (!Panorama.IsValid())
    {
        return;
    }

    bool bReady = true;
    uint32 Version = 0;
    for (const PShaderHandle Handle : BakeShaders)
    {
        const PShader& Shader = Engine.GetShaderLibrary().GetShader(Handle);
        bReady &= Shader.HasBytecode();
        Version += Shader.GetVersion();
    }
    if (!bReady)
    {
        return;
    }

    if (!Environment.IsValid())
    {
        CreateCubes(Engine);
    }
    Graph.ImportTexture(EnvironmentName, Environment);
    Graph.ImportTexture(IrradianceName, IrradianceCube);
    Graph.ImportTexture(PrefilteredName, PrefilteredCube);
    if (IsBaked() && BakedPanorama == Panorama && BakedVersion == Version)
    {
        return;
    }
    if (!Engine.GetDevice().FindTexture(Panorama))
    {
        // Unloaded since Update().
        return;
    }

    BakedPassCount = 0;
    BakedPanorama = Panorama;
    BakedVersion = Version;
    AddBakePass(
        Graph,
        EnvironmentCube,
        PName(),
        EnvironmentName,
        [this, &Engine](PRenderGraphContext& Context)
        {
            PBakeConstants Constants;
            Constants.SourceIndex = Engine.GetDevice().GetTexture(Panorama).GetShaderResourceIndex();
            Constants.TargetIndex = Context.GetWriteIndex(EnvironmentName);
            DispatchFaces(Context, Constants, EnvironmentSize);
        });
    AddBakePass(
        Graph,
        EnvironmentMips,
        EnvironmentName,
        EnvironmentName,
        [this](PRenderGraphContext& Context)
        {
            for (int32 Mip = 1; Mip < EnvironmentMipCount; ++Mip)
            {
                PBakeConstants Constants;
                Constants.SourceIndex = Context.GetWriteIndex(EnvironmentName, Mip - 1);
                Constants.TargetIndex = Context.GetWriteIndex(EnvironmentName, Mip);
                DispatchFaces(Context, Constants, EnvironmentSize >> Mip);
                Context.GetCommandList().UnorderedAccessBarrier(Environment);
            }
        });
    AddBakePass(
        Graph,
        Irradiance,
        EnvironmentName,
        IrradianceName,
        [](PRenderGraphContext& Context)
        {
            PBakeConstants Constants;
            Constants.SourceIndex = Context.GetIndex(EnvironmentName);
            Constants.TargetIndex = Context.GetWriteIndex(IrradianceName);
            DispatchFaces(Context, Constants, IrradianceSize);
        });
    AddBakePass(
        Graph,
        Prefilter,
        EnvironmentName,
        PrefilteredName,
        [](PRenderGraphContext& Context)
        {
            for (int32 Mip = 0; Mip < PrefilteredMipCount; ++Mip)
            {
                PBakeConstants Constants;
                Constants.SourceIndex = Context.GetIndex(EnvironmentName);
                Constants.TargetIndex = Context.GetWriteIndex(PrefilteredName, Mip);
                Constants.Roughness = static_cast<float>(Mip) / (PrefilteredMipCount - 1);
                DispatchFaces(Context, Constants, PrefilteredSize >> Mip);
            }
        });
}

bool PIbl::AddSkyPass(PEngine& Engine, PRenderGraph& Graph)
{
    const bool bHasShader = Engine.GetShaderLibrary().GetShader(SkyShader).HasBytecode();
    if (!Graph.HasTexture(EnvironmentName) || !bHasCubes || !bHasShader)
    {
        return false;
    }
    Graph.AddFullscreenPass("Sky", SkyShader)
        .Read(EnvironmentName)
        .Write(PSceneResource::SceneColor)
        .Execute(
            [this](PRenderGraphContext& Context)
            {
                const PSkyConstants Constants = {Context.GetIndex(EnvironmentName), Intensity, GetRotation()};
                Context.GetCommandList().SetDrawConstants(Constants);
            });
    return true;
}

void PIbl::DeclareRead(PRenderGraphPass& Pass)
{
    Pass.ReadOptional(IrradianceName).ReadOptional(PrefilteredName);
}

void PIbl::SetConstants(const PRenderGraphContext& Context, PSamplePassConstants& Constants) const
{
    if (!Context.HasContent(IrradianceName) || !bHasCubes)
    {
        return;
    }
    Constants.IblIrradianceIndex = Context.GetIndex(IrradianceName);
    Constants.IblPrefilteredIndex = Context.GetIndex(PrefilteredName);
    Constants.IblIntensity = Intensity;
    Constants.IblLastMip = static_cast<float>(PrefilteredMipCount - 1);
    Constants.IblRotation = GetRotation();
}

void PIbl::CreateCubes(PEngine& Engine)
{
    PDevice& Device = Engine.GetDevice();
    Environment = CreateCube(Device, EnvironmentName, EnvironmentSize, EnvironmentMipCount);
    IrradianceCube = CreateCube(Device, IrradianceName, IrradianceSize, 1);
    PrefilteredCube = CreateCube(Device, PrefilteredName, PrefilteredSize, PrefilteredMipCount);
}

void PIbl::AddBakePass(
    PRenderGraph& Graph, PBakePass BakePass, PName Source, PName Target, PFunction<void(PRenderGraphContext&)> Function)
{
    const char* Names[] = {"IblEnvironmentCube", "IblEnvironmentMips", "IblIrradiance", "IblPrefilter"};
    PRenderGraphPass& Pass = Graph.AddComputePass(Names[BakePass], BakeShaders[BakePass]);
    if (Source == Target)
    {
        Pass.ReadWrite(Target);
    }
    else
    {
        Pass.Write(Target);
        if (Source != PName())
        {
            Pass.Read(Source);
        }
    }
    Pass.Execute(
        [this, BakePass, Function](PRenderGraphContext& Context)
        {
            Function(Context);
            if (BakedPassCount == BakePass)
            {
                ++BakedPassCount;
                bHasCubes |= IsBaked();
            }
        });
}

bool PIbl::IsBaked() const
{
    return BakedPassCount == BakePassCount;
}

PVector2 PIbl::GetRotation() const
{
    const float Radians = PMath::DegreesToRadians(Angle);
    return {std::cos(Radians), std::sin(Radians)};
}
