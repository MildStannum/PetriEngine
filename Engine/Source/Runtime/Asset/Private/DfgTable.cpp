#include "DfgTable.h"

#include "Core/Math/Math.h"

#include <cstring>

namespace
{
constexpr int32 SampleCount = 256;

struct PSample
{
    // Uniform from 0 to 1.
    float U = 0.0f;
    float Cosine = 0.0f;
    float Sine = 0.0f;
};

struct PDfg
{
    float Scale = 0.0f;
    float Bias = 0.0f;
};

// The Hammersley set. The angles only cover half a turn, because the other half is the same.
void MakeSamples(PSample (&OutSamples)[SampleCount])
{
    for (int32 Index = 0; Index < SampleCount; ++Index)
    {
        float Reversed = 0.0f;
        float Digit = 0.5f;
        for (int32 Bits = Index; Bits > 0; Bits >>= 1)
        {
            Reversed += static_cast<float>(Bits & 1) * Digit;
            Digit *= 0.5f;
        }
        constexpr float Count = static_cast<float>(SampleCount);
        const float Angle = PMath::Pi * (Reversed + 0.5f / Count);
        OutSamples[Index] = {(static_cast<float>(Index) + 0.5f) / Count, PMath::Cos(Angle), PMath::Sin(Angle)};
    }
}

// The split of Karis, "Real Shading in Unreal Engine 4", 2013, with the height-correlated Smith term.
// Samples the normals that are visible from the view direction, which is in the XZ plane (Dupuy and Benyoub,
// "Sampling Visible GGX Normals with Spherical Caps", 2023). Then a sample only weighs G2 / G1.
PDfg Integrate(const PSample (&Samples)[SampleCount], float Alpha, float ViewZ)
{
    const float ViewX = PMath::Sqrt(1.0f - ViewZ * ViewZ);
    const float StretchedLength = PMath::Sqrt(Alpha * Alpha * ViewX * ViewX + ViewZ * ViewZ);
    const float StretchedX = Alpha * ViewX / StretchedLength;
    const float StretchedZ = ViewZ / StretchedLength;

    // 1 + Lambda of Smith is (1 + Term) / 2.
    const float SquaredAlpha = Alpha * Alpha;
    const float ViewTerm = PMath::Sqrt(SquaredAlpha + (1.0f - SquaredAlpha) * ViewZ * ViewZ) / ViewZ;
    PDfg Result;
    for (const PSample& Sample : Samples)
    {
        const float CapZ = (1.0f - Sample.U) * (1.0f + StretchedZ) - StretchedZ;
        const float CapRadius = PMath::Sqrt(PMath::Max(1.0f - CapZ * CapZ, 0.0f));
        const float HalfX = Alpha * (CapRadius * Sample.Cosine + StretchedX);
        const float HalfY = Alpha * CapRadius * Sample.Sine;
        const float HalfZ = CapZ + StretchedZ;
        const float InverseLength = 1.0f / PMath::Sqrt(HalfX * HalfX + HalfY * HalfY + HalfZ * HalfZ);
        const float VoH = PMath::Clamp((ViewX * HalfX + ViewZ * HalfZ) * InverseLength, 0.0f, 1.0f);
        const float LightZ = 2.0f * VoH * HalfZ * InverseLength - ViewZ;
        if (LightZ <= 0.0f)
        {
            continue;
        }
        const float LightTerm = PMath::Sqrt(SquaredAlpha + (1.0f - SquaredAlpha) * LightZ * LightZ) / LightZ;
        const float Weight = (1.0f + ViewTerm) / (ViewTerm + LightTerm);
        const float Grazing = 1.0f - VoH;
        const float Fresnel = Grazing * Grazing * Grazing * Grazing * Grazing;
        Result.Scale += Weight * (1.0f - Fresnel);
        Result.Bias += Weight * Fresnel;
    }
    Result.Scale /= static_cast<float>(SampleCount);
    Result.Bias /= static_cast<float>(SampleCount);
    return Result;
}

uint16 ToUnorm(float Value)
{
    return static_cast<uint16>(PMath::Clamp(Value, 0.0f, 1.0f) * 65535.0f + 0.5f);
}
}

PTextureData PDfgTable::Make()
{
    PTextureData Data;
    Data.Width = Width;
    Data.Height = Height;
    Data.Format = PPixelFormat::R16G16Unorm;
    Data.Content = PTextureContent::Data;
    constexpr int32 PixelSize = 2 * sizeof(uint16);
    Data.Bytes.SetNum(Width * Height * PixelSize);
    Data.Mips.Add({Width, Height, Width * PixelSize, 0, static_cast<uint64>(Data.Bytes.Num())});

    PSample Samples[SampleCount];
    MakeSamples(Samples);
    uint8* Pixel = Data.Bytes.GetData();
    for (int32 Y = 0; Y < Height; ++Y)
    {
        const float Roughness = (static_cast<float>(Y) + 0.5f) / static_cast<float>(Height);
        for (int32 X = 0; X < Width; ++X)
        {
            const float ViewZ = (static_cast<float>(X) + 0.5f) / static_cast<float>(Width);
            const PDfg Dfg = Integrate(Samples, Roughness * Roughness, ViewZ);
            const uint16 Channels[] = {ToUnorm(Dfg.Scale), ToUnorm(Dfg.Bias)};
            std::memcpy(Pixel, Channels, PixelSize);
            Pixel += PixelSize;
        }
    }
    return Data;
}
