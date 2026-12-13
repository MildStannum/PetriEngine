#ifndef PE_VIEW_CONSTANTS_HLSL
#define PE_VIEW_CONSTANTS_HLSL

#include "Bindings.hlsl"

// Matches PViewConstants in ViewConstants.h. The engine binds it for every pass.
struct PViewConstants
{
    // View space is X right, Y up, Z forward. All matrices are identity without a camera.
    float4x4 WorldToView;

    // Depth is 1 at the near plane. With the perspective of a camera, it is NearPlane / Z of view space.
    float4x4 ViewToClip;
    float4x4 WorldToClip;
    float4x4 ClipToWorld;
    float3 CameraPosition;
    float NearPlane;

    // In pixels.
    float2 ViewSize;
    float2 InverseViewSize;

    // Multiply lighting by it before it goes to SceneColor. 1 without a camera.
    float Exposure;
    float3 Padding;
};

ConstantBuffer<PViewConstants> View : register(PE_REGISTER_VIEW_CONSTANTS);

#endif
