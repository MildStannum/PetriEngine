#ifndef PE_FULLSCREEN_HLSL
#define PE_FULLSCREEN_HLSL

struct PFullscreenVertexOutput
{
    float4 Position : SV_Position;

    // (0, 0) is the top left of the target.
    float2 TexCoord : TEXCOORD;
};

// One triangle that covers the whole target. Draw three vertices.
PFullscreenVertexOutput FullscreenVertexMain(uint VertexId : SV_VertexID)
{
    PFullscreenVertexOutput Output;
    Output.TexCoord = float2((VertexId << 1) & 2, VertexId & 2);
    Output.Position = float4(Output.TexCoord * float2(2.0, -2.0) + float2(-1.0, 1.0), 0.0, 1.0);
    return Output;
}

#endif
