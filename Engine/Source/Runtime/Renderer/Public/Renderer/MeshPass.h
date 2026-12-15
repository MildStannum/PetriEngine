#pragma once

#include "Core/Containers/Array.h"
#include "Core/Containers/Handle.h"
#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/EnumFlags.h"
#include "Core/Math/Matrix.h"
#include "Core/Math/Vector.h"
#include "Core/Misc/Name.h"
#include "RHI/Pipeline.h"
#include "Scene/Entity.h"

// Blend modes of materials.
enum class PMeshPassMaterials : uint8
{
    None = 0,
    Opaque = 1 << 0,
    Masked = 1 << 1,
    Translucent = 1 << 2,
};

PE_ENUM_FLAGS(PMeshPassMaterials);

enum class PMeshPassPixelShader : uint8
{
    // Every material gets its pixel shader.
    Always,

    // Only masked materials. The others are drawn without a pixel shader, so the pass must have no color target.
    MaskedOnly,
};

// How a pass draws the meshes of the scene.
struct PMeshPassDesc
{
    PName Name;

    // The virtual path of the pass shader, which defines VertexMain and PixelMain. See MeshPass.hlsl.
    PString ShaderPath;

    // Which materials the pass draws.
    PMeshPassMaterials Materials = PMeshPassMaterials::Opaque | PMeshPassMaterials::Masked;
    PMeshPassPixelShader PixelShader = PMeshPassPixelShader::Always;

    // The pass shader calls Shade(), so it is compiled with the shading model of each material.
    bool bShadingModel = false;

    // See PGraphicsPipelineDesc.
    bool bDepthTest = true;
    bool bDepthWrite = true;
    PCompareFunction DepthCompare = PCompareFunction::GreaterEqual;
    int32 DepthBias = 0;
    float SlopeScaledDepthBias = 0.0f;
    bool bDepthClip = true;
    PBlendDesc Blend;
};

// From PRenderer::RegisterMeshPass().
using PMeshPassHandle = PHandle<PMeshPassDesc>;

struct PMeshDrawArgs
{
    // What the constants of the engine leave of PDevice::DrawConstantCount.
    static constexpr int32 PassConstantCount = 3;

    PMeshPassHandle Pass;

    // Only these entities are drawn, without their descendants. All if it is empty.
    PArray<PEntityHandle> Entities;

    // The objects whose bounds have their center the farthest from ViewOrigin come first.
    bool bSortBackToFront = false;
    PVector3 ViewOrigin;

    // If bCull, the objects outside the view of CullWorldToClip are not drawn. Give the matrix that the pass draws
    // with.
    bool bCull = false;
    PMatrix CullWorldToClip;

    // PassConstants in MeshPass.hlsl.
    uint32 PassConstants[PassConstantCount] = {};
};
