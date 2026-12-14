#pragma once

#include "Core/Containers/Array.h"

// The shape of the mesh of the same entity, if it has morph targets.
struct PMorphComponent
{
    // One for each morph target. Not in scene files. PAnimationSystem or the project writes it.
    // The weights are PMeshAsset::DefaultMorphWeights if there is not one for each target.
    PArray<float> Weights;
};
