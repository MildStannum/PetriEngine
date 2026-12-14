#pragma once

#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Math/Vector.h"
#include "Core/Misc/Guid.h"
#include "Core/Misc/Name.h"
#include "Core/Templates/Function.h"
#include "RenderCore/ShaderLibrary.h"
#include "RHI/Texture.h"

class PEngine;
class PRenderGraph;
class PRenderGraphContext;
class PRenderGraphPass;
struct PSamplePassConstants;

// Image-based lighting: turns a panorama into a cube, bakes what the diffuse and the specular lobes see of it into two
// more cubes, and draws it as the sky. The panoramas are the textures in Content/Environments.
class PIbl
{
public:
    void Initialize(PEngine& Engine);
    void Shutdown(PEngine& Engine);
    void ShowUi(PEngine& Engine);

    // Loads the panorama, and unloads the one before it.
    void Update(PEngine& Engine);

    // Adds the passes that bake, only in the frames that need them.
    void AddBakePasses(PEngine& Engine, PRenderGraph& Graph);

    // Returns false and adds nothing if there is no sky to draw.
    bool AddSkyPass(PEngine& Engine, PRenderGraph& Graph);

    // For the passes that draw with the shading models of the project.
    static void DeclareRead(PRenderGraphPass& Pass);
    void SetConstants(const PRenderGraphContext& Context, PSamplePassConstants& Constants) const;

    bool HasPanorama(PEngine& Engine) const;

    bool IsEnabled() const
    {
        return bEnabled;
    }

    void SetEnabled(bool bInEnabled)
    {
        bEnabled = bInEnabled;
    }

private:
    // The passes that bake, in their order.
    enum PBakePass : int32
    {
        EnvironmentCube,
        EnvironmentMips,
        Irradiance,
        Prefilter,
        BakePassCount,
    };

    void CreateCubes(PEngine& Engine);

    // Calls Function in a pass, and counts the pass if all passes before it ran too. Source can be empty.
    void AddBakePass(
        PRenderGraph& Graph,
        PBakePass BakePass,
        PName Source,
        PName Target,
        PFunction<void(PRenderGraphContext&)> Function);
    bool IsBaked() const;

    // The cosine and the sine of Angle.
    PVector2 GetRotation() const;

    PShaderHandle BakeShaders[BakePassCount];
    PShaderHandle SkyShader;

    // Live from the first bake to Shutdown().
    PTextureHandle Environment;
    PTextureHandle IrradianceCube;
    PTextureHandle PrefilteredCube;

    // Of this frame. Invalid if the feature is off or the panorama is not loaded.
    PTextureHandle Panorama;

    // The panorama that Update() loaded last.
    PGuid LoadedPanorama;

    // What the cubes were baked from.
    PTextureHandle BakedPanorama;
    uint32 BakedVersion = 0;

    // The graph can skip a pass, so this counts the ones that ran.
    int32 BakedPassCount = 0;

    // All passes ran at least once. Stays true while the cubes are baked again.
    bool bHasCubes = false;

    // The virtual path of the texture.
    PString PanoramaPath;
    bool bEnabled = true;

    // What a value of 1 in the panorama is, in nit.
    float Intensity = 10000.0f;

    // How far the environment is turned around the Z axis, in degrees.
    float Angle = 0.0f;
};
