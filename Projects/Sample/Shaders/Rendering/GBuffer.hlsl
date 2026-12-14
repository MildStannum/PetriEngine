#include "/Project/Shaders/Rendering/GBufferData.hlsl"
#include "MeshPass.hlsl"

// Without z. The members of the engine come last, because the pixel shader can add one after them.
struct PGBufferVertexOutput
{
    float3 Clip : CLIP0;
    float3 PrevClip : CLIP1;
    PMeshVertexOutput Mesh;
};

struct PGBufferPixelInput
{
    float3 Clip : CLIP0;
    float3 PrevClip : CLIP1;
    PMeshPixelInput Mesh;
};

struct PGBufferOutput
{
    float4 Normal : SV_Target0;
    float2 Velocity : SV_Target1;
};

PGBufferVertexOutput VertexMain(PMeshVertex Vertex)
{
    const PObjectData Object = LoadObjectData(ObjectBufferIndex, ObjectIndex);
    const float4 PrevWorldPosition = mul(float4(Vertex.PrevPosition, 1.0), Object.PrevObjectToWorld);

    PGBufferVertexOutput Output;
    Output.Mesh = TransformMeshVertex(Vertex);
    Output.Clip = Output.Mesh.Position.xyw;
    Output.PrevClip = mul(PrevWorldPosition, View.PrevWorldToClip).xyw;
    return Output;
}

PGBufferOutput PixelMain(PGBufferPixelInput Input)
{
    const PMeshSurface Mesh = GetMeshSurface(Input.Mesh);
    const float3 Clip = Input.Clip;
    const float3 PrevClip = Input.PrevClip;

    PGBufferOutput Output;
    Output.Normal = float4(EncodeNormal(Mesh.ShadingInput.Normal), Mesh.Surface.Roughness, 0.0);
    Output.Velocity = MakeVelocity(Clip.xy, Clip.z, PrevClip.xy, PrevClip.z, View.Jitter);
    return Output;
}
