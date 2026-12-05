#include "StdAfx.h"

#if CRY_PLATFORM_WINDOWS && (CRY_RENDERER_DIRECT3D == 110 || CRY_RENDERER_DIRECT3D == 120)
// Code Modification - Probe GI DX12: Compile the shared kernels against the renderer's device interface.
// Keep the portable implementation in one explicit non-unity translation unit.
#include "../ProbeGI/ProbeGI.cpp"
#include "../ProbeGI/DX11/ProbeGIDX11.cpp"
#include "../SplitRadianceCascades/SRCRenderer.cpp" // Code Modification - Split Radiance Cascades Hook: Compiled with the Probe GI module so no CMake regeneration is needed.
// End of Code Modification - Probe GI DX12
#endif
