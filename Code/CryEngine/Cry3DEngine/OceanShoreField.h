// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Ocean Shore Waves: Shoreline distance field for the Simulated ocean mode.
// Waves only look like they roll onto a beach when their crests follow the coastline, so the
// ocean needs to know, for every point of the water surface, how far the shore is and in which
// direction it lies. This file builds that information from the terrain heightmap in a window
// that follows the camera, and hands it to the ocean shader as a small float texture.
#pragma once

#include "Cry3DEngineBase.h"

//! Level settings of the Simulated ocean mode (OceanAnimation/Mode and the OceanShoreWaves group).
//! Defaults describe a moderate beach swell; Mode 0 keeps the original ocean untouched.
struct SOceanShoreWaveSettings
{
	int   mode = 0;              //!< 0 = original ocean, 1 = simulated shoreline waves.
	float height = 1.2f;         //!< Wave height in meters before shoaling.
	float wavelength = 16.0f;    //!< Distance between consecutive crests in meters.
	float speed = 5.0f;          //!< Speed of the crests towards the shore in meters per second.
	float range = 70.0f;         //!< Distance from the shoreline in meters where the waves start to form.
	float breaking = 1.0f;       //!< How far the crest leans forward (curls) before it collapses.
	float foam = 1.0f;           //!< Strength of the breaking and swash foam.
	float variation = 0.6f;      //!< Random height spread between consecutive waves and along the coast.
	float runup = 3.0f;          //!< Distance in meters that the swash climbs past the shoreline.
	float smoothing = 8.0f;      //!< Blur radius in meters applied to the distance so wave fronts straighten offshore.

	bool IsSimulated() const { return mode == 1; }
};

//! Camera-centred shoreline field.
//! Texel layout (RGBA32F): x = signed distance to the shoreline in meters (positive over water,
//! smoothed), y = water depth in meters (water level - terrain height, unsmoothed),
//! zw = horizontal vector pointing towards the shore whose length is the confidence of the
//! direction (it shrinks where the coast is ambiguous, e.g. halfway between two islands).
class COceanShoreField : public Cry3DEngineBase
{
public:
	COceanShoreField() = default;
	~COceanShoreField();

	//! Rebuilds the field when the camera leaves the window centre, the water level or the
	//! settings change, or (in the editor) the terrain was edited. Returns true when a field
	//! texture is ready for rendering.
	bool  Update(const Vec3& cameraPosition, float waterLevel, const SOceanShoreWaveSettings& settings);
	void  Release();

	int   GetTextureId() const   { return m_valid ? m_textureId : 0; }
	// Code Modification - Ocean Shore Wave Coverage: The tessellated ocean grid of Water.cfx (GetGridVertexPos) spans
	// +-GetTessellationRadius() around the camera, snapped down to 100 m; past it the vertices jump to the horizon. Waves keep full
	// strength up to kCoverageFadeWidth meters before GetCoverageRadius() and vanish there, inside the grid, so the
	// long skirt triangles to the horizon never carry a displaced vertex.
	// Code Modification - Ocean Tessellation Radius: The grid half size comes from e_WaterOceanTessellationRadius, so the
	// waves end where the tessellated grid ends.
	static constexpr float kOriginalTessellationRadius = 500.0f;
	static float GetTessellationRadius();
	static float GetCoverageRadius() { return GetTessellationRadius(); }
	// End of Code Modification - Ocean Tessellation Radius
	static constexpr float kCoverageFadeWidth = 100.0f;
	//! True while e_WaterOceanShoreFieldCoverage asks for the whole tessellated patch.
	static bool IsPatchCoverageEnabled();
	// End of Code Modification - Ocean Shore Wave Coverage

	// Code Modification - Ocean Plunging Breaker Controls: The level settings with the console overrides applied, and
	// whether the plunging breaker is drawn with them.
	static SOceanShoreWaveSettings GetEffectiveSettings(const SOceanShoreWaveSettings& level);
	static bool IsBreakerActive(const SOceanShoreWaveSettings& effective);
	// End of Code Modification - Ocean Plunging Breaker Controls

	//! xy = world position of the window's minimum corner, z = 1 / window size in meters, w = 1 when valid.
	Vec4  GetFieldParams() const { return Vec4(m_origin.x, m_origin.y, m_windowSize > 0.0f ? 1.0f / m_windowSize : 0.0f, m_valid ? 1.0f : 0.0f); }

	// Code Modification - Ocean Local Simulation: The local simulation feeds the same waves through its border, so it
	// reads the field on the CPU with the bilinear filter the shader uses. False outside the window or when invalid.
	bool  Sample(const Vec2& worldXY, Vec4& texel) const;
	// End of Code Modification - Ocean Local Simulation

	void  DebugDraw(float waterLevel) const;
	void  GetMemoryUsage(ICrySizer* pSizer) const;

private:
	void  Build(float waterLevel, const SOceanShoreWaveSettings& settings);
	void  Upload();
	uint32 ComputeTerrainSignature(const Vec2& origin, float windowSize) const;

	static void DistanceTransform1D(const double* pSource, double* pDestination, int count, int* pParabolaIndices, double* pBoundaries);
	void        DistanceTransform2D(std::vector<double>& field) const;
	void        BoxBlur(std::vector<float>& values, int radius) const;

private:
	std::vector<Vec4> m_texels;

	Vec2   m_origin = Vec2(0.0f, 0.0f);
	float  m_windowSize = 0.0f;
	float  m_texelSize = 0.0f;
	int    m_resolution = 0;
	int    m_textureId = 0;
	int    m_textureResolution = 0;
	float  m_waterLevel = 0.0f;
	float  m_smoothing = 0.0f;
	uint32 m_terrainSignature = 0;
	float  m_lastSignatureCheckTime = -1.0f;
	bool   m_valid = false;
};
// End of Code Modification - Ocean Shore Waves
