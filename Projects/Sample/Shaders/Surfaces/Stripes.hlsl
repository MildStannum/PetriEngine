#include "Surface.hlsl"

PE_PARAMETERS_BEGIN(PStripesParameters)
    PE_PARAMETER_COLOR(float3, ColorA, (0.9, 0.9, 0.9))
    PE_PARAMETER_COLOR(float3, ColorB, (0.1, 0.1, 0.1))
    PE_PARAMETER_RANGE(float, Count, 4.0, 1.0, 32.0)

    // In stripes.
    PE_PARAMETER(float, Offset, 0.0)
PE_PARAMETERS_END(PStripesParameters, Parameters);

PSurfaceData EvaluateSurface(PSurfaceInput Input)
{
    const float Position = (Input.TexCoord.x + Input.TexCoord.y) * Parameters.Count + Parameters.Offset;

    PSurfaceData Surface = MakeDefaultSurface();
    Surface.BaseColor = frac(Position) < 0.5 ? Parameters.ColorA : Parameters.ColorB;
    return Surface;
}
