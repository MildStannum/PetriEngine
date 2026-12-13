#ifndef PE_SHADING_MODEL_HLSL
#define PE_SHADING_MODEL_HLSL

#include "Surface.hlsl"

// A shading model file includes this file and defines
//
//     float3 Shade(PSurfaceData Surface, PShadingInput Input)
//
// It returns the radiance to the camera in nit, with the emission. The pass multiplies it by the exposure. Lights.hlsl
// has the lights, Brdf.hlsl has reflection functions, and DefaultShading.hlsl has the parts of the default shading
// model. The file shares one shader with a surface file, so other global names of the two must differ. Register it with
// PRenderer::RegisterShadingModel().

struct PShadingInput
{
    float3 WorldPosition;

    // In world space, normalized. The normal to shade with.
    float3 Normal;

    // In world space, normalized. The one of the vertices, without the normal map.
    float3 GeometricNormal;

    // In world space, normalized. The normal of the coat.
    float3 CoatNormal;

    // In world space, normalized. To the camera.
    float3 ViewDirection;

    // SV_Position.xy.
    float2 PixelPosition;
};

#endif
