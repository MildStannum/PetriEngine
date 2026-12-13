#include "Surface.hlsl"

// The metallic-roughness material of glTF. The textures have the channels of glTF.
PE_PARAMETERS_BEGIN(PStandardParameters)
#include "/Engine/Shaders/Private/StandardParameters.hlsl"
PE_PARAMETERS_END(PStandardParameters, Parameters);

#include "/Engine/Shaders/Private/StandardSurface.hlsl"

PSurfaceData EvaluateSurface(PSurfaceInput Input)
{
    return EvaluateStandardSurface(Input);
}
