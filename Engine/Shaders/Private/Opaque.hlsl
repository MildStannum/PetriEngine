// All the engine headers that surface and shading model files can use come before these files.
#include "Bindings.hlsl"
#include "Brdf.hlsl"
#include "Lights.hlsl"
#include "MeshVertex.hlsl"
#include "ObjectData.hlsl"
#include "ShadingModel.hlsl"
#include "TangentSpace.hlsl"
#include "ViewConstants.hlsl"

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
};

struct PVertexOutput
{
    float4 Position : SV_Position;
    float3 WorldPosition : POSITION;
    float3 WorldNormal : NORMAL;
    float4 WorldTangent : TANGENT;
    float2 TexCoord : TEXCOORD0;
    float4 Color : COLOR0;
};

PVertexOutput VertexMain(PMeshVertex Vertex)
{
    const PObjectData Object = LoadObjectData(ObjectBufferIndex, ObjectIndex);
    const float4 WorldPosition = mul(float4(Vertex.Position, 1.0), Object.ObjectToWorld);

    // A file can have a normal of zero.
    const float3 WorldNormal = mul(Vertex.Normal, (float3x3)Object.NormalToWorld);

    PVertexOutput Output;
    Output.Position = mul(WorldPosition, View.WorldToClip);
    Output.WorldPosition = WorldPosition.xyz;
    Output.WorldNormal = WorldNormal / max(length(WorldNormal), 1e-8);
    Output.WorldTangent = TransformTangent(Vertex.Tangent, Object.ObjectToWorld);
    Output.TexCoord = Vertex.TexCoord;
    Output.Color = Vertex.Color;
    return Output;
}

// The renderer defines both files for each pixel shader, PE_ALPHA_MASK for masked materials, PE_TRANSLUCENT for
// translucent ones and PE_TWO_SIDED for two-sided ones.
#if defined(PE_SURFACE_FILE)

#include PE_SURFACE_FILE
#include PE_SHADING_MODEL_FILE

#if defined(PE_TWO_SIDED)
float4 PixelMain(PVertexOutput Input, bool bFrontFace : SV_IsFrontFace) : SV_Target
{
    const float Facing = bFrontFace != (bMirrored != 0) ? 1.0 : -1.0;
#else
float4 PixelMain(PVertexOutput Input) : SV_Target
{
    const float Facing = 1.0;
#endif

    PSurfaceInput SurfaceInput;
    SurfaceInput.TexCoord = Input.TexCoord;
    SurfaceInput.Color = Input.Color;
    SurfaceInput.WorldPosition = Input.WorldPosition;
    SurfaceInput.WorldNormal = normalize(Input.WorldNormal) * Facing;
    const PSurfaceData Surface = EvaluateSurface(SurfaceInput);

#if defined(PE_REFLECT_PARAMETERS)
    // The parameters belong to the surface, so they must not depend on what the shading model reads.
    const float3 BaseColors = Surface.DiffuseColor + Surface.F0 + Surface.Normal + Surface.Emissive;
    const float3 LayerColors = Surface.CoatColor + Surface.CoatNormal + Surface.FuzzColor;
    const float BaseScalars = Surface.Opacity + Surface.Roughness + Surface.Occlusion;
    const float LayerScalars = Surface.Coat + Surface.CoatRoughness + Surface.FuzzRoughness;
    return float4(BaseColors + LayerColors, BaseScalars + LayerScalars) + Surface.CustomData0 + Surface.CustomData1;
#else
#if defined(PE_ALPHA_MASK)
    clip(Surface.Opacity - AlphaCutoff);
#endif

    PShadingInput ShadingInput;
    ShadingInput.WorldPosition = Input.WorldPosition;
    ShadingInput.Normal = TangentToWorld(Surface.Normal, Input.WorldNormal, Input.WorldTangent) * Facing;
    ShadingInput.CoatNormal = TangentToWorld(Surface.CoatNormal, Input.WorldNormal, Input.WorldTangent) * Facing;
    ShadingInput.ViewDirection = normalize(View.CameraPosition - Input.WorldPosition);
    ShadingInput.PixelPosition = Input.Position.xy;

#if defined(PE_TRANSLUCENT)
    const float Alpha = saturate(Surface.Opacity);
#else
    const float Alpha = 1.0;
#endif

    // The largest half, because infinity would spread in passes that blur the color.
    return float4(clamp(Shade(Surface, ShadingInput) * View.Exposure, 0.0, 65504.0), Alpha);
#endif
}

#endif
