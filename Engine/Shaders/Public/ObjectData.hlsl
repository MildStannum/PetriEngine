#ifndef PE_OBJECT_DATA_HLSL
#define PE_OBJECT_DATA_HLSL

// Matches PObjectData in ObjectData.h.
struct PObjectData
{
    float4x4 ObjectToWorld;

    // For normals. Normalize the result.
    float4x4 NormalToWorld;
};

// The engine gives both indices in the draw constants.
PObjectData LoadObjectData(uint ObjectBufferIndex, uint ObjectIndex)
{
    StructuredBuffer<PObjectData> Objects = ResourceDescriptorHeap[ObjectBufferIndex];
    return Objects[ObjectIndex];
}

#endif
