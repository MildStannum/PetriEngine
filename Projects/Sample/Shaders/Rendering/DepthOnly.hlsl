#include "MeshPass.hlsl"

PMeshVertexOutput VertexMain(PMeshVertex Vertex)
{
    return TransformMeshVertex(Vertex);
}

// Only for masked materials.
void PixelMain(PMeshPixelInput Input)
{
    GetMeshSurface(Input);
}
