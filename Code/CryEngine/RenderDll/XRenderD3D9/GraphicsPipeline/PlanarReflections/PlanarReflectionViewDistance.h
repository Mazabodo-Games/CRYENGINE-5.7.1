// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

// Code Modification - Planar Reflection Independent Distance: SRenderingPassInfo derives the
// recursive zoom factor from the global e_RecursionViewDistRatio inside the shared CryCommon
// header and exposes no setter. Swapping the global only for the duration of the recursive
// pass creation gives each planar family its own ratio without editing that header, which
// every module includes. The swap is main-thread only and restored before RenderWorld runs.
namespace PlanarReflections
{
class CScopedRecursionViewDistRatio
{
public:
	explicit CScopedRecursionViewDistRatio(const float familyRatio)
	{
		// Zero keeps the global ratio, which is the original behavior.
		if (familyRatio <= 0.0f || !gEnv || !gEnv->pConsole)
			return;

		m_pCVar = gEnv->pConsole->GetCVar("e_RecursionViewDistRatio");
		if (!m_pCVar)
			return;

		m_previousRatio = m_pCVar->GetFVal();
		m_pCVar->Set(max(familyRatio, 0.001f));
	}

	~CScopedRecursionViewDistRatio()
	{
		if (m_pCVar)
			m_pCVar->Set(m_previousRatio);
	}

private:
	ICVar* m_pCVar = nullptr;
	float  m_previousRatio = 0.0f;
};

// Far plane for a reflected camera. Zero keeps the world max view distance; a positive value
// can only shorten it, so the reflection never draws farther than the main view.
inline float GetReflectionFarPlane(const float familyMaxViewDistance, const float worldMaxViewDistance)
{
	if (familyMaxViewDistance <= 0.0f)
		return worldMaxViewDistance;

	return clamp_tpl(familyMaxViewDistance, 1.0f, max(worldMaxViewDistance, 1.0f));
}
}
// End of Code Modification - Planar Reflection Independent Distance
