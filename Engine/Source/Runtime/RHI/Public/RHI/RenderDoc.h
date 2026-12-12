#pragma once

class PPath;

// Takes frame captures with RenderDoc, if its library is in the process.
class PRenderDoc
{
public:
    // Call it before the device is created. Loads the library when bLoad is true and RenderDoc is installed.
    // A process started from RenderDoc already has it. CaptureDir is where capture files go.
    static void Initialize(bool bLoad, const PPath& CaptureDir);

    // True if the library is in the process.
    static bool IsAvailable();

    // True if RenderDoc is installed on this computer.
    static bool IsInstalled();

    // Captures the next frame, then shows it in RenderDoc. Needs IsAvailable().
    static void CaptureFrame();

    // Call it once per frame after PSwapChain::Present().
    static void Tick();
};
