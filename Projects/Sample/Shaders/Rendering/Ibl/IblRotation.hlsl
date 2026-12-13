#ifndef IBL_ROTATION_HLSL
#define IBL_ROTATION_HLSL

// From the world to the cubes of PIbl. Rotation is the cosine and the sine of the angle that the environment is turned
// around the Z axis of the world.
float3 RotateToEnvironment(float3 Direction, float2 Rotation)
{
    const float X = Direction.x * Rotation.x + Direction.y * Rotation.y;
    const float Y = Direction.y * Rotation.x - Direction.x * Rotation.y;
    return float3(X, Y, Direction.z);
}

#endif
