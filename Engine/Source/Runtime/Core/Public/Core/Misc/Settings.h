#pragma once

#include "Core/Containers/String.h"

// Per-user settings in PPaths::GetSettingsFile(), read on first use. Call it on the main thread only.
// A key is "Module.Name", such as "Launch.bVSync".
class PSettings
{
public:
    // These return Default when the key is missing or has another type.
    static bool GetBool(PStringView Key, bool bDefault);
    static double GetNumber(PStringView Key, double Default);
    static PString GetString(PStringView Key, PStringView Default);

    // These write the file when the value changes.
    static void SetBool(PStringView Key, bool bValue);
    static void SetNumber(PStringView Key, double Value);
    static void SetString(PStringView Key, PStringView Value);
};
