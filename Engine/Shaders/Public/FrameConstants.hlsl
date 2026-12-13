#ifndef PE_FRAME_CONSTANTS_HLSL
#define PE_FRAME_CONSTANTS_HLSL

#include "Bindings.hlsl"

// Matches PFrameConstants in FrameConstants.h. The engine binds it for every pass.
struct PFrameConstants
{
    // Radiance in nit, the sum of the ambient lights.
    float3 AmbientColor;

    // StructuredBuffer<PLightData>. Read it with GetLight() in Lights.hlsl.
    uint LightBuffer;
    uint LightCount;

    // The directional lights come first in the buffer.
    uint DirectionalLightCount;

    // Texture2D<float2>. Read it with GetSpecularEnergy() in Brdf.hlsl.
    uint DfgTable;
    float Padding;
};

ConstantBuffer<PFrameConstants> Frame : register(PE_REGISTER_FRAME_CONSTANTS);

#endif
