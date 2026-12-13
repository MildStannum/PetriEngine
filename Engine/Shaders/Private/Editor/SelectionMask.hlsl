#include "MeshPass.hlsl"

PMeshVertexOutput VertexMain(PMeshVertex Vertex)
{
    return TransformMeshVertex(Vertex);
}

float PixelMain(PMeshPixelInput Input) : SV_Target
{
    GetMeshSurface(Input);
    return 1.0;
}
