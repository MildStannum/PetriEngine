#ifndef PE_OBJECT_DATA_HLSL
#define PE_OBJECT_DATA_HLSL

// Matches PObjectData in ObjectData.h.
struct PObjectData
{
    float4x4 ObjectToWorld;

    // For normals. Normalize the result.
    float4x4 NormalToWorld;

    // ObjectToWorld of the last frame. The one of this frame if the object was not drawn then.
    float4x4 PrevObjectToWorld;
};

// The engine gives both indices in the draw constants.
PObjectData LoadObjectData(uint ObjectBufferIndex, uint ObjectIndex)
{
    StructuredBuffer<PObjectData> Objects = ResourceDescriptorHeap[ObjectBufferIndex];
    return Objects[ObjectIndex];
}

#endif
