#pragma once

#include "Core/Math/Math.h"

struct PVector2
{
    float X = 0.0f;
    float Y = 0.0f;

    static const PVector2 Zero;
    static const PVector2 One;

    PVector2& operator+=(const PVector2& Other)
    {
        X += Other.X;
        Y += Other.Y;
        return *this;
    }

    PVector2& operator+=(float Value)
    {
        X += Value;
        Y += Value;
        return *this;
    }

    PVector2& operator-=(const PVector2& Other)
    {
        X -= Other.X;
        Y -= Other.Y;
        return *this;
    }

    PVector2& operator-=(float Value)
    {
        X -= Value;
        Y -= Value;
        return *this;
    }

    PVector2& operator*=(const PVector2& Other)
    {
        X *= Other.X;
        Y *= Other.Y;
        return *this;
    }

    PVector2& operator*=(float Value)
    {
        X *= Value;
        Y *= Value;
        return *this;
    }

    PVector2& operator/=(const PVector2& Other)
    {
        X /= Other.X;
        Y /= Other.Y;
        return *this;
    }

    PVector2& operator/=(float Value)
    {
        X /= Value;
        Y /= Value;
        return *this;
    }

    friend PVector2 operator+(PVector2 A, const PVector2& B)
    {
        return A += B;
    }

    friend PVector2 operator+(PVector2 A, float B)
    {
        return A += B;
    }

    friend PVector2 operator-(PVector2 A, const PVector2& B)
    {
        return A -= B;
    }

    friend PVector2 operator-(PVector2 A, float B)
    {
        return A -= B;
    }

    friend PVector2 operator*(PVector2 A, const PVector2& B)
    {
        return A *= B;
    }

    friend PVector2 operator*(PVector2 A, float B)
    {
        return A *= B;
    }

    friend PVector2 operator/(PVector2 A, const PVector2& B)
    {
        return A /= B;
    }

    friend PVector2 operator/(PVector2 A, float B)
    {
        return A /= B;
    }

    PVector2 operator-() const
    {
        return {-X, -Y};
    }

    static float Dot(const PVector2& A, const PVector2& B)
    {
        return A.X * B.X + A.Y * B.Y;
    }

    float GetLength() const
    {
        return PMath::Sqrt(GetLengthSquared());
    }

    float GetLengthSquared() const
    {
        return Dot(*this, *this);
    }

    // Zero if the vector is shorter than PMath::Tolerance.
    PVector2 GetNormalized() const
    {
        const float Length = GetLength();
        return Length < PMath::Tolerance ? PVector2() : *this / Length;
    }

    static bool IsNearlyEqual(const PVector2& A, const PVector2& B, float Tolerance = PMath::Tolerance)
    {
        return PMath::IsNearlyEqual(A.X, B.X, Tolerance) && PMath::IsNearlyEqual(A.Y, B.Y, Tolerance);
    }

    friend bool operator==(const PVector2&, const PVector2&) = default;
};

static_assert(sizeof(PVector2) == 8);

inline constexpr PVector2 PVector2::Zero = {0.0f, 0.0f};
inline constexpr PVector2 PVector2::One = {1.0f, 1.0f};

struct PVector3
{
    float X = 0.0f;
    float Y = 0.0f;
    float Z = 0.0f;

    static const PVector3 Zero;
    static const PVector3 One;

    // The axes of the engine: X is forward, Y is right, Z is up.
    static const PVector3 Forward;
    static const PVector3 Right;
    static const PVector3 Up;

    PVector3& operator+=(const PVector3& Other)
    {
        X += Other.X;
        Y += Other.Y;
        Z += Other.Z;
        return *this;
    }

    PVector3& operator+=(float Value)
    {
        X += Value;
        Y += Value;
        Z += Value;
        return *this;
    }

    PVector3& operator-=(const PVector3& Other)
    {
        X -= Other.X;
        Y -= Other.Y;
        Z -= Other.Z;
        return *this;
    }

    PVector3& operator-=(float Value)
    {
        X -= Value;
        Y -= Value;
        Z -= Value;
        return *this;
    }

    PVector3& operator*=(const PVector3& Other)
    {
        X *= Other.X;
        Y *= Other.Y;
        Z *= Other.Z;
        return *this;
    }

    PVector3& operator*=(float Value)
    {
        X *= Value;
        Y *= Value;
        Z *= Value;
        return *this;
    }

    PVector3& operator/=(const PVector3& Other)
    {
        X /= Other.X;
        Y /= Other.Y;
        Z /= Other.Z;
        return *this;
    }

    PVector3& operator/=(float Value)
    {
        X /= Value;
        Y /= Value;
        Z /= Value;
        return *this;
    }

    friend PVector3 operator+(PVector3 A, const PVector3& B)
    {
        return A += B;
    }

    friend PVector3 operator+(PVector3 A, float B)
    {
        return A += B;
    }

    friend PVector3 operator-(PVector3 A, const PVector3& B)
    {
        return A -= B;
    }

    friend PVector3 operator-(PVector3 A, float B)
    {
        return A -= B;
    }

    friend PVector3 operator*(PVector3 A, const PVector3& B)
    {
        return A *= B;
    }

    friend PVector3 operator*(PVector3 A, float B)
    {
        return A *= B;
    }

    friend PVector3 operator/(PVector3 A, const PVector3& B)
    {
        return A /= B;
    }

    friend PVector3 operator/(PVector3 A, float B)
    {
        return A /= B;
    }

    PVector3 operator-() const
    {
        return {-X, -Y, -Z};
    }

    static float Dot(const PVector3& A, const PVector3& B)
    {
        return A.X * B.X + A.Y * B.Y + A.Z * B.Z;
    }

    static PVector3 Cross(const PVector3& A, const PVector3& B)
    {
        return {A.Y * B.Z - A.Z * B.Y, A.Z * B.X - A.X * B.Z, A.X * B.Y - A.Y * B.X};
    }

    float GetLength() const
    {
        return PMath::Sqrt(GetLengthSquared());
    }

    float GetLengthSquared() const
    {
        return Dot(*this, *this);
    }

    // Zero if the vector is shorter than PMath::Tolerance.
    PVector3 GetNormalized() const
    {
        const float Length = GetLength();
        return Length < PMath::Tolerance ? PVector3() : *this / Length;
    }

    static bool IsNearlyEqual(const PVector3& A, const PVector3& B, float Tolerance = PMath::Tolerance)
    {
        return PMath::IsNearlyEqual(A.X, B.X, Tolerance) && PMath::IsNearlyEqual(A.Y, B.Y, Tolerance) &&
               PMath::IsNearlyEqual(A.Z, B.Z, Tolerance);
    }

    friend bool operator==(const PVector3&, const PVector3&) = default;
};

static_assert(sizeof(PVector3) == 12);

inline constexpr PVector3 PVector3::Zero = {0.0f, 0.0f, 0.0f};
inline constexpr PVector3 PVector3::One = {1.0f, 1.0f, 1.0f};
inline constexpr PVector3 PVector3::Forward = {1.0f, 0.0f, 0.0f};
inline constexpr PVector3 PVector3::Right = {0.0f, 1.0f, 0.0f};
inline constexpr PVector3 PVector3::Up = {0.0f, 0.0f, 1.0f};

struct PVector4
{
    float X = 0.0f;
    float Y = 0.0f;
    float Z = 0.0f;
    float W = 0.0f;

    static const PVector4 Zero;
    static const PVector4 One;

    PVector4& operator+=(const PVector4& Other)
    {
        X += Other.X;
        Y += Other.Y;
        Z += Other.Z;
        W += Other.W;
        return *this;
    }

    PVector4& operator+=(float Value)
    {
        X += Value;
        Y += Value;
        Z += Value;
        W += Value;
        return *this;
    }

    PVector4& operator-=(const PVector4& Other)
    {
        X -= Other.X;
        Y -= Other.Y;
        Z -= Other.Z;
        W -= Other.W;
        return *this;
    }

    PVector4& operator-=(float Value)
    {
        X -= Value;
        Y -= Value;
        Z -= Value;
        W -= Value;
        return *this;
    }

    PVector4& operator*=(const PVector4& Other)
    {
        X *= Other.X;
        Y *= Other.Y;
        Z *= Other.Z;
        W *= Other.W;
        return *this;
    }

    PVector4& operator*=(float Value)
    {
        X *= Value;
        Y *= Value;
        Z *= Value;
        W *= Value;
        return *this;
    }

    PVector4& operator/=(const PVector4& Other)
    {
        X /= Other.X;
        Y /= Other.Y;
        Z /= Other.Z;
        W /= Other.W;
        return *this;
    }

    PVector4& operator/=(float Value)
    {
        X /= Value;
        Y /= Value;
        Z /= Value;
        W /= Value;
        return *this;
    }

    friend PVector4 operator+(PVector4 A, const PVector4& B)
    {
        return A += B;
    }

    friend PVector4 operator+(PVector4 A, float B)
    {
        return A += B;
    }

    friend PVector4 operator-(PVector4 A, const PVector4& B)
    {
        return A -= B;
    }

    friend PVector4 operator-(PVector4 A, float B)
    {
        return A -= B;
    }

    friend PVector4 operator*(PVector4 A, const PVector4& B)
    {
        return A *= B;
    }

    friend PVector4 operator*(PVector4 A, float B)
    {
        return A *= B;
    }

    friend PVector4 operator/(PVector4 A, const PVector4& B)
    {
        return A /= B;
    }

    friend PVector4 operator/(PVector4 A, float B)
    {
        return A /= B;
    }

    PVector4 operator-() const
    {
        return {-X, -Y, -Z, -W};
    }

    static float Dot(const PVector4& A, const PVector4& B)
    {
        return A.X * B.X + A.Y * B.Y + A.Z * B.Z + A.W * B.W;
    }

    float GetLength() const
    {
        return PMath::Sqrt(GetLengthSquared());
    }

    float GetLengthSquared() const
    {
        return Dot(*this, *this);
    }

    // Zero if the vector is shorter than PMath::Tolerance.
    PVector4 GetNormalized() const
    {
        const float Length = GetLength();
        return Length < PMath::Tolerance ? PVector4() : *this / Length;
    }

    static bool IsNearlyEqual(const PVector4& A, const PVector4& B, float Tolerance = PMath::Tolerance)
    {
        return PMath::IsNearlyEqual(A.X, B.X, Tolerance) && PMath::IsNearlyEqual(A.Y, B.Y, Tolerance) &&
               PMath::IsNearlyEqual(A.Z, B.Z, Tolerance) && PMath::IsNearlyEqual(A.W, B.W, Tolerance);
    }

    friend bool operator==(const PVector4&, const PVector4&) = default;
};

static_assert(sizeof(PVector4) == 16);

inline constexpr PVector4 PVector4::Zero = {0.0f, 0.0f, 0.0f, 0.0f};
inline constexpr PVector4 PVector4::One = {1.0f, 1.0f, 1.0f, 1.0f};
