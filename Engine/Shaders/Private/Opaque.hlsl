#include "MeshPass.hlsl"

PMeshVertexOutput VertexMain(PMeshVertex Vertex)
{
    return TransformMeshVertex(Vertex);
}

// For the opaque and the translucent pass.
float4 PixelMain(PMeshPixelInput Input) : SV_Target
{
    const PMeshSurface Mesh = GetMeshSurface(Input);

#if defined(PE_TRANSLUCENT)
    const float Alpha = saturate(Mesh.Surface.Opacity);
#else
    const float Alpha = 1.0;
#endif

    // The largest half, because infinity would spread in passes that blur the color.
    return float4(clamp(Shade(Mesh.Surface, Mesh.ShadingInput) * View.Exposure, 0.0, 65504.0), Alpha);
}
