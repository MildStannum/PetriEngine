#ifndef PE_MESH_PASS_HLSL
#define PE_MESH_PASS_HLSL

// All the engine headers that surface and shading model files can use come before these files.
#include "Bindings.hlsl"
#include "Brdf.hlsl"
#include "Lights.hlsl"
#include "MeshVertex.hlsl"
#include "ObjectData.hlsl"
#include "ShadingModel.hlsl"
#include "TangentSpace.hlsl"
#include "ViewConstants.hlsl"

// A pass shader file draws the meshes of the scene in a pass. It includes this file first, and defines
//
//     PMeshVertexOutput VertexMain(PMeshVertex Vertex)
//     {
//         return TransformMeshVertex(Vertex);
//     }
//
// and PixelMain, which takes PMeshPixelInput, calls GetMeshSurface() and returns what the targets of the pass get.
// Register it with PRenderer::RegisterMeshPass(). The engine compiles PixelMain again for each surface file, so global
// names must differ from the ones in surface and shading model files. The parameters belong to the surface, so a pass
// takes its values from PassConstants.

cbuffer PDrawConstants : register(PE_REGISTER_DRAW_CONSTANTS)
{
    uint ObjectBufferIndex;
    uint ObjectIndex;

    // Of the material.
    uint ParameterIndex;

    // Only read with PE_ALPHA_MASK.
    float AlphaCutoff;

    // Only read with PE_TWO_SIDED. Whether the scale of the object turns the winding around.
    uint bMirrored;

    // PMeshDrawArgs::PassConstants.
    uint3 PassConstants;
};

struct PMeshVertexOutput
{
    // Passes can compare depth for equality, so all vertex shaders must compute the same bits.
    precise float4 Position : SV_Position;
    float3 WorldPosition : POSITION;
    float3 WorldNormal : NORMAL;
    float4 WorldTangent : TANGENT;
    float2 TexCoord : TEXCOORD0;
    float4 Color : COLOR0;
};

struct PMeshPixelInput : PMeshVertexOutput
{
#if defined(PE_TWO_SIDED)
    bool bFrontFace : SV_IsFrontFace;
#endif
};

struct PMeshSurface
{
    PSurfaceData Surface;

    // For Shade().
    PShadingInput ShadingInput;
};

PMeshVertexOutput TransformMeshVertex(PMeshVertex Vertex)
{
    const PObjectData Object = LoadObjectData(ObjectBufferIndex, ObjectIndex);
    const float4 WorldPosition = mul(float4(Vertex.Position, 1.0), Object.ObjectToWorld);

    // A file can have a normal of zero.
    const float3 WorldNormal = mul(Vertex.Normal, (float3x3)Object.NormalToWorld);

    PMeshVertexOutput Output;
    Output.Position = mul(WorldPosition, View.WorldToClip);
    Output.WorldPosition = WorldPosition.xyz;
    Output.WorldNormal = WorldNormal / max(length(WorldNormal), 1e-8);
    Output.WorldTangent = TransformTangent(Vertex.Tangent, Object.ObjectToWorld);
    Output.TexCoord = Vertex.TexCoord;
    Output.Color = Vertex.Color;
    return Output;
}

// The renderer defines the surface file for each pixel shader, PE_ALPHA_MASK for masked materials, PE_TRANSLUCENT for
// translucent ones and PE_TWO_SIDED for two-sided ones. The shading model file is only there if the pass asks for it.
#if defined(PE_SURFACE_FILE)

#include PE_SURFACE_FILE
#if defined(PE_SHADING_MODEL_FILE)
#include PE_SHADING_MODEL_FILE
#endif

#else

// A vertex shader has no surface, but PixelMain in the same file must compile.
PSurfaceData EvaluateSurface(PSurfaceInput Input)
{
    return MakeDefaultSurface();
}

float3 Shade(PSurfaceData Surface, PShadingInput Input)
{
    return 0.0;
}

#endif

// Discards the pixel where a masked material has a hole. The normals face the side that is seen.
PMeshSurface GetMeshSurface(PMeshPixelInput Input)
{
#if defined(PE_TWO_SIDED)
    const float Facing = Input.bFrontFace != (bMirrored != 0) ? 1.0 : -1.0;
#else
    const float Facing = 1.0;
#endif

    PSurfaceInput SurfaceInput;
    SurfaceInput.TexCoord = Input.TexCoord;
    SurfaceInput.Color = Input.Color;
    SurfaceInput.WorldPosition = Input.WorldPosition;
    SurfaceInput.WorldNormal = normalize(Input.WorldNormal) * Facing;
    const PSurfaceData Surface = EvaluateSurface(SurfaceInput);

#if defined(PE_REFLECT_PARAMETERS)
    // The parameters belong to the surface, so they must not depend on what the pass reads.
    const float3 BaseColors = Surface.DiffuseColor + Surface.F0 + Surface.Normal + Surface.Emissive;
    const float3 LayerColors = Surface.CoatColor + Surface.CoatNormal + Surface.FuzzColor;
    const float BaseScalars = Surface.Opacity + Surface.Roughness + Surface.Occlusion;
    const float LayerScalars = Surface.Coat + Surface.CoatRoughness + Surface.FuzzRoughness;
    clip(float4(BaseColors + LayerColors, BaseScalars + LayerScalars) + Surface.CustomData0 + Surface.CustomData1);
#endif
#if defined(PE_ALPHA_MASK)
    clip(Surface.Opacity - AlphaCutoff);
#endif

    PMeshSurface Output;
    Output.Surface = Surface;
    Output.ShadingInput.WorldPosition = Input.WorldPosition;
    Output.ShadingInput.Normal = TangentToWorld(Surface.Normal, Input.WorldNormal, Input.WorldTangent) * Facing;
    Output.ShadingInput.GeometricNormal = SurfaceInput.WorldNormal;
    Output.ShadingInput.CoatNormal = TangentToWorld(Surface.CoatNormal, Input.WorldNormal, Input.WorldTangent) * Facing;
    Output.ShadingInput.ViewDirection = normalize(View.CameraPosition - Input.WorldPosition);
    Output.ShadingInput.PixelPosition = Input.Position.xy;
    return Output;
}

#endif
