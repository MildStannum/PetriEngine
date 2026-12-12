#ifndef PE_BINDINGS_HLSL
#define PE_BINDINGS_HLSL

// Matches the global root signature of the RHI.
#define PE_REGISTER_DRAW_CONSTANTS b0
#define PE_REGISTER_FRAME_CONSTANTS b1
#define PE_REGISTER_VIEW_CONSTANTS b2

SamplerState PointClampSampler : register(s0);
SamplerState PointWrapSampler : register(s1);
SamplerState LinearClampSampler : register(s2);
SamplerState LinearWrapSampler : register(s3);
SamplerState AnisotropicWrapSampler : register(s4);

#endif
