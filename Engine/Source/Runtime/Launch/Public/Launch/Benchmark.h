#pragma once

#include "Core/Containers/String.h"
#include "Core/CoreTypes.h"
#include "Core/Misc/Json.h"
#include "Core/Misc/Path.h"

// See PEngine::StartBenchmark().
struct PBenchmarkDesc
{
    PString Name;

    // The measurement starts after both, and not while shaders compile.
    int32 WarmupFrames = 300;
    double WarmupSeconds = 2.0;
    int32 MeasuredFrames = 2000;

    // JSON. Its directory is made if it does not exist.
    PPath OutputFile;

    // Is in the file as it is, such as the settings of the project. An object.
    PJsonValue Details = PJsonValue::MakeObject();
};
