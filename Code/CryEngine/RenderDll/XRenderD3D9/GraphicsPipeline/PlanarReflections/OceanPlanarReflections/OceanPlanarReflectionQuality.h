// Copyright 2001-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include <CryCore/Platform/platform.h>

namespace OceanPlanarReflections
{
// Code Modification - Water Reflections: Ocean captures and material-plane mirrors share this traversal
// policy and the individual ocean CVars; the quality presets that split them were removed.
uint32 BuildRenderPassFlags(int reflectionQuality);
// End of Code Modification - Water Reflections
}
