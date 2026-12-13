#ifndef GBUFFER_DATA_HLSL
#define GBUFFER_DATA_HLSL

// What PGBuffer draws. Both textures have the size of the view.
//
// GBufferNormal: the world normal in red and green, see DecodeNormal(), and the roughness in blue.
// Velocity: how far the pixel moved since the last frame, in texture coordinates and without the jitter. Read it only
// where HasVelocity() is true.

// Folds the sphere into a square as an octahedron, from 0 to 1.
// Cigolle et al. 2014, "A Survey of Efficient Representations for Independent Unit Vectors".
float2 EncodeNormal(float3 Normal)
{
    const float3 Folded = Normal / (abs(Normal.x) + abs(Normal.y) + abs(Normal.z));
    const float2 Signs = select(Folded.xy >= 0.0, 1.0, -1.0);
    const float2 Square = Folded.z >= 0.0 ? Folded.xy : (1.0 - abs(Folded.yx)) * Signs;
    return Square * 0.5 + 0.5;
}

float3 DecodeNormal(float2 Encoded)
{
    const float2 Square = Encoded * 2.0 - 1.0;
    float3 Normal = float3(Square, 1.0 - abs(Square.x) - abs(Square.y));
    if (Normal.z < 0.0)
    {
        Normal.xy = (1.0 - abs(Square.yx)) * select(Square >= 0.0, 1.0, -1.0);
    }
    return normalize(Normal);
}

// False where nothing was drawn. PGBuffer clears the texture to the largest value of its format.
bool HasVelocity(float2 Velocity)
{
    return Velocity.x < 65504.0;
}

// From positions in clip space. Jitter is View.Jitter, which is in Clip but not in PrevClip.
float2 MakeVelocity(float2 ClipXY, float ClipW, float2 PrevClipXY, float PrevClipW, float2 Jitter)
{
    return (ClipXY / ClipW - Jitter - PrevClipXY / PrevClipW) * float2(0.5, -0.5);
}

#endif
