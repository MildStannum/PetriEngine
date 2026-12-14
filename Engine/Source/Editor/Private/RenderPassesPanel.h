#pragma once

class PEngine;

// Shows the passes of the frame.
class PRenderPassesPanel
{
public:
    static constexpr const char* Title = "Render Passes";

    // bOpen becomes false when the window is closed.
    static void Draw(PEngine& Engine, bool& bOpen);
};
