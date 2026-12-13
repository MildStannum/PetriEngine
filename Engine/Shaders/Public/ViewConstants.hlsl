#ifndef PE_VIEW_CONSTANTS_HLSL
#define PE_VIEW_CONSTANTS_HLSL

#include "Bindings.hlsl"

// Matches PViewConstants in ViewConstants.h. The engine binds it for every pass.
//
// How far a point of an object moved on the screen since the last frame, without the jitter:
//
//     Clip = mul(float4(WorldPosition, 1.0), View.WorldToClip)
//     PrevClip = mul(float4(PrevWorldPosition, 1.0), View.PrevWorldToClip)
//     Velocity = (Clip.xy / Clip.w - View.Jitter) - PrevClip.xy / PrevClip.w
//
// PrevWorldPosition comes from PObjectData::PrevObjectToWorld.
struct PViewConstants
{
    // View space is X right, Y up, Z forward. All matrices are identity without a camera.
    float4x4 WorldToView;

    // Depth is 1 at the near plane. With the perspective of a camera, it is NearPlane / Z of view space.
    float4x4 ViewToClip;
    float4x4 WorldToClip;
    float4x4 ClipToWorld;

    // WorldToClip of the last frame, without its jitter. The one of this frame if there was no camera.
    float4x4 PrevWorldToClip;
    float3 CameraPosition;
    float NearPlane;

    // In pixels.
    float2 ViewSize;
    float2 InverseViewSize;

    // See PEngine::SetViewJitter(). What the jitter adds to Clip.xy / Clip.w. ViewToClip, WorldToClip and ClipToWorld
    // have it.
    float2 Jitter;
    float2 PrevJitter;

    // Multiply lighting by it before it goes to SceneColor. 1 without a camera.
    float Exposure;
    float3 Padding;
};

ConstantBuffer<PViewConstants> View : register(PE_REGISTER_VIEW_CONSTANTS);

#endif
