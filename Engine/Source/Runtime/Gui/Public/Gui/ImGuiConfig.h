#pragma once

// ImGui includes this file through IMGUI_USER_CONFIG, which ImGui.props defines.
#include "Core/Assert.h"

// NOLINTNEXTLINE(readability-identifier-naming)
#define IM_ASSERT(Expression) PE_ASSERT(Expression)
