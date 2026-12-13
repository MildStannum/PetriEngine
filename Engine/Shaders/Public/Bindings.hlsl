#ifndef PE_BINDINGS_HLSL
#define PE_BINDINGS_HLSL

// Matches the global root signature of the RHI.
#define PE_REGISTER_DRAW_CONSTANTS b0
#define PE_REGISTER_FRAME_CONSTANTS b1
#define PE_REGISTER_VIEW_CONSTANTS b2

// What PRenderGraphContext::SetPassConstants() sets. A pass that does not call the function sees the values of an
// earlier pass, so all passes that draw with a shading model that reads them must call it. A shader declares them with
// its own struct:
//
//     ConstantBuffer<PExampleConstants> Example : register(PE_REGISTER_PASS_CONSTANTS);
#define PE_REGISTER_PASS_CONSTANTS b3

SamplerState PointClampSampler : register(s0);
SamplerState PointWrapSampler : register(s1);
SamplerState LinearClampSampler : register(s2);
SamplerState LinearWrapSampler : register(s3);
SamplerState AnisotropicWrapSampler : register(s4);

// For SampleCmpLevelZero() on depth that is reverse-Z. 1 where the given depth is at least the one in the texture, so
// that nothing is closer to the light.
SamplerComparisonState ShadowSampler : register(s5);

#endif
