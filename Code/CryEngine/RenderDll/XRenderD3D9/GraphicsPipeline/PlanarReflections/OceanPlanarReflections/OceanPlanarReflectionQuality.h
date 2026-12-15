// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

#include <CryCore/Platform/platform.h>

namespace OceanPlanarReflections
{
// Code Modification - Water Reflections: Ocean captures and material-plane mirrors share this traversal
// policy and the individual ocean CVars; the quality presets that split them were removed.
uint32 BuildRenderPassFlags(int reflectionQuality);
// End of Code Modification - Water Reflections
}
