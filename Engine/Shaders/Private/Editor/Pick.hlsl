#include "MeshPass.hlsl"

PMeshVertexOutput VertexMain(PMeshVertex Vertex)
{
    return TransformMeshVertex(Vertex);
}

// 0 is no object.
uint PixelMain(PMeshPixelInput Input) : SV_Target
{
    GetMeshSurface(Input);
    return ObjectIndex + 1;
}
