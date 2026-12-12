#pragma once

#include <cmath>

class PMath
{
public:
    static constexpr float Pi = 3.14159265358979f;

    // For IsNearlyEqual().
    static constexpr float Tolerance = 1.0e-4f;

    static float DegreesToRadians(float Degrees)
    {
        return Degrees * (Pi / 180.0f);
    }

    static float RadiansToDegrees(float Radians)
    {
        return Radians * (180.0f / Pi);
    }

    static float Sqrt(float Value)
    {
        return std::sqrt(Value);
    }

    static float Pow(float Base, float Exponent)
    {
        return std::pow(Base, Exponent);
    }

    static float Sin(float Radians)
    {
        return std::sin(Radians);
    }

    static float Cos(float Radians)
    {
        return std::cos(Radians);
    }

    static float Tan(float Radians)
    {
        return std::tan(Radians);
    }

    static float Abs(float Value)
    {
        return std::abs(Value);
    }

    template <typename T>
    static T Min(T A, T B)
    {
        return B < A ? B : A;
    }

    template <typename T>
    static T Max(T A, T B)
    {
        return A < B ? B : A;
    }

    template <typename T>
    static T Clamp(T Value, T MinValue, T MaxValue)
    {
        return Min(Max(Value, MinValue), MaxValue);
    }

    // Alpha 0 gives A, 1 gives B.
    template <typename T>
    static T Lerp(const T& A, const T& B, float Alpha)
    {
        return A * (1.0f - Alpha) + B * Alpha;
    }

    static bool IsNearlyEqual(float A, float B, float InTolerance = Tolerance)
    {
        return Abs(A - B) <= InTolerance;
    }
};
