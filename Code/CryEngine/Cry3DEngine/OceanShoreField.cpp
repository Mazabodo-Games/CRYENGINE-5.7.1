// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Ocean Shore Waves: Whole file is new, see OceanShoreField.h for the purpose.
#include "StdAfx.h"
#include "OceanShoreField.h"
#include "terrain.h"

namespace
{
// Distances are squared texel counts during the transform; this stands for "no feature in reach"
// and stays finite so the parabola intersections never compute infinity minus infinity.
const double kNoFeature = 1.0e12;

// Re-centre once the camera has moved this fraction of the window away from its centre, so the
// waves near the camera are always well inside the field and rebuilds stay rare.
const float kRecentreFraction = 0.25f;

// Editor only: how often the terrain under the window is checked for edits.
const float kTerrainCheckInterval = 1.0f;
}

COceanShoreField::~COceanShoreField()
{
	Release();
}

void COceanShoreField::Release()
{
	if (m_textureId > 0 && GetRenderer())
	{
		GetRenderer()->RemoveTexture(m_textureId);
	}
	m_textureId = 0;
	m_textureResolution = 0;
	m_valid = false;
	stl::free_container(m_texels);
}

// Code Modification - Ocean Shore Wave Coverage
bool COceanShoreField::IsPatchCoverageEnabled()
{
	return GetCVars()->e_WaterOceanShoreFieldCoverage == 1;
}
// End of Code Modification - Ocean Shore Wave Coverage

// Code Modification - Ocean Tessellation Radius: Whole function is new. Values up to 500 keep the original grid; the
// upper limit keeps the grid cell count and the shore field texels reasonable.
float COceanShoreField::GetTessellationRadius()
{
	const float radius = GetCVars()->e_WaterOceanTessellationRadius;
	return radius > kOriginalTessellationRadius ? min(radius, 4000.0f) : kOriginalTessellationRadius;
}
// End of Code Modification - Ocean Tessellation Radius

// Code Modification - Ocean Plunging Breaker Controls: Both functions are new. The overrides use the same limits as the
// level settings; the breaker needs hardware tessellation, without which its folded sheet has no vertices to show.
SOceanShoreWaveSettings COceanShoreField::GetEffectiveSettings(const SOceanShoreWaveSettings& level)
{
	SOceanShoreWaveSettings shore = level;
	auto apply = [](float& value, float override, float minValue, float maxValue)
	{
		if (override >= 0.0f)
			value = clamp_tpl(override, minValue, maxValue);
	};
	apply(shore.height, GetCVars()->e_WaterOceanShoreWaveHeight, 0.0f, 8.0f);
	apply(shore.wavelength, GetCVars()->e_WaterOceanShoreWaveLength, 2.0f, 100.0f);
	apply(shore.speed, GetCVars()->e_WaterOceanShoreWaveSpeed, 0.0f, 30.0f);
	apply(shore.variation, GetCVars()->e_WaterOceanShoreWaveVariation, 0.0f, 1.0f);
	apply(shore.foam, GetCVars()->e_WaterOceanShoreWaveFoam, 0.0f, 4.0f);
	return shore;
}

bool COceanShoreField::IsBreakerActive(const SOceanShoreWaveSettings& effective)
{
	const int shoreWaves = GetCVars()->e_WaterOceanShoreWaves;
	if (GetCVars()->e_WaterOceanShoreBreaker <= 0 || effective.height <= 0.0f)
		return false;
	if (shoreWaves != 2 && !(shoreWaves == 1 && effective.IsSimulated()))
		return false;
	bool bTessellationHW = false;
	GetRenderer()->EF_Query(EFQ_WaterTessellation, bTessellationHW);
	return bTessellationHW;
}
// End of Code Modification - Ocean Plunging Breaker Controls

bool COceanShoreField::Update(const Vec3& cameraPosition, float waterLevel, const SOceanShoreWaveSettings& settings)
{
	// Multiples of four keep the snapped window texel-aligned for every snap step below.
	// Code Modification - Ocean Shore Wave Coverage: Mode 1 derives the resolution from the area to cover instead.
	int resolution = (clamp_tpl(GetCVars()->e_WaterOceanShoreFieldResolution, 64, 1024) + 3) & ~3;
	float texelSize = clamp_tpl(GetCVars()->e_WaterOceanShoreFieldTexelSize, 0.5f, 8.0f);
	float recentreFraction = kRecentreFraction;
	if (IsPatchCoverageEnabled())
	{
		// Waves are at full strength inside 7/16 of the window from its centre (the shader fades the outer 1/16) and
		// the camera may drift recentreFraction of the window from the centre before a rebuild. An eighth keeps the
		// rebuilds rare (every 200 m of travel) while the guaranteed radius around the camera, 5/16 of the window,
		// reaches the coverage radius (a 1600 m window for the original 500 m grid). The texel size stays, so the coast keeps its detail; only
		// when the window would need more than 1024 texels do the texels grow.
		recentreFraction = 0.125f;
		const float coveredWindow = GetCoverageRadius() * 16.0f / 5.0f; // Code Modification - Ocean Tessellation Radius
		const int coveredResolution = int(ceilf(coveredWindow / texelSize));
		// Multiples of eight keep the eighth-of-a-window snap below on whole texels.
		resolution = (min(coveredResolution, 1024) + 7) & ~7;
		texelSize = max(texelSize, coveredWindow / float(resolution));
	}
	const float windowSize = resolution * texelSize;
	// End of Code Modification - Ocean Shore Wave Coverage

	// Snap the window centre to eighths of the window: whole texels, so re-centring moves the
	// sampling grid by an integer number of texels and the waves do not visibly jump.
	const float snap = windowSize * 0.125f;
	const Vec2 snappedCentre(floorf(cameraPosition.x / snap + 0.5f) * snap, floorf(cameraPosition.y / snap + 0.5f) * snap);
	const Vec2 desiredOrigin = snappedCentre - Vec2(windowSize * 0.5f, windowSize * 0.5f);

	bool rebuild = !m_valid
	               || resolution != m_resolution
	               || texelSize != m_texelSize
	               || fabsf(waterLevel - m_waterLevel) > 0.01f
	               || settings.smoothing != m_smoothing;

	if (!rebuild)
	{
		const Vec2 currentCentre = m_origin + Vec2(m_windowSize * 0.5f, m_windowSize * 0.5f);
		const float offset = max(fabsf(cameraPosition.x - currentCentre.x), fabsf(cameraPosition.y - currentCentre.y));
		rebuild = offset > m_windowSize * recentreFraction; // Code Modification - Ocean Shore Wave Coverage
	}

	// Terrain is only edited in the editor; a coarse height signature catches sculpting without
	// rebuilding the whole field every frame.
	if (!rebuild && gEnv->IsEditor() && gEnv->pTimer)
	{
		const float now = gEnv->pTimer->GetAsyncCurTime();
		if (now - m_lastSignatureCheckTime > kTerrainCheckInterval)
		{
			m_lastSignatureCheckTime = now;
			rebuild = ComputeTerrainSignature(m_origin, m_windowSize) != m_terrainSignature;
		}
	}

	if (rebuild)
	{
		m_resolution = resolution;
		m_texelSize = texelSize;
		m_windowSize = windowSize;
		m_origin = desiredOrigin;
		m_waterLevel = waterLevel;
		m_smoothing = settings.smoothing;

		// Code Modification - Ocean Shore Wave Coverage: The rebuild is a CPU hitch that grows with the texel count, so
		// its cost is logged to compare the window sizes.
		const CTimeValue buildStart = gEnv->pTimer ? gEnv->pTimer->GetAsyncTime() : CTimeValue();
		Build(waterLevel, settings);
		Upload();
		m_terrainSignature = ComputeTerrainSignature(m_origin, m_windowSize);
		if (gEnv->pTimer)
		{
			CryLog("Ocean shore field rebuilt: %d x %d texels of %.2f m (%.0f m window) in %.1f ms", m_resolution, m_resolution,
			           m_texelSize, m_windowSize, (gEnv->pTimer->GetAsyncTime() - buildStart).GetMilliSeconds());
		}
		// End of Code Modification - Ocean Shore Wave Coverage
	}

	return m_valid && m_textureId > 0;
}

uint32 COceanShoreField::ComputeTerrainSignature(const Vec2& origin, float windowSize) const
{
	const CTerrain* pTerrain = GetTerrain();
	if (!pTerrain)
		return 0;

	// FNV-1a over centimetre-quantised heights of a 64 x 64 lattice.
	const int samples = 64;
	const float step = windowSize / samples;
	uint32 hash = 2166136261u;
	for (int y = 0; y < samples; ++y)
	{
		for (int x = 0; x < samples; ++x)
		{
			const float height = pTerrain->GetZApr(origin.x + (x + 0.5f) * step, origin.y + (y + 0.5f) * step);
			const int32 quantised = int32(height * 100.0f);
			hash = (hash ^ uint32(quantised)) * 16777619u;
		}
	}
	return hash;
}

// Exact 1D squared Euclidean distance transform (lower envelope of parabolas, linear time).
void COceanShoreField::DistanceTransform1D(const double* pSource, double* pDestination, int count, int* pParabolaIndices, double* pBoundaries)
{
	int k = 0;
	pParabolaIndices[0] = 0;
	pBoundaries[0] = -kNoFeature;
	pBoundaries[1] = kNoFeature;

	for (int q = 1; q < count; ++q)
	{
		double s;
		for (;; )
		{
			const int v = pParabolaIndices[k];
			s = ((pSource[q] + double(q) * q) - (pSource[v] + double(v) * v)) / (2.0 * (q - v));
			if (s > pBoundaries[k] || k == 0)
				break;
			--k;
		}
		if (s <= pBoundaries[k] && k == 0)
		{
			// The new parabola dominates the whole envelope.
			pParabolaIndices[0] = q;
			pBoundaries[0] = -kNoFeature;
			pBoundaries[1] = kNoFeature;
			continue;
		}
		++k;
		pParabolaIndices[k] = q;
		pBoundaries[k] = s;
		pBoundaries[k + 1] = kNoFeature;
	}

	k = 0;
	for (int q = 0; q < count; ++q)
	{
		while (pBoundaries[k + 1] < q)
			++k;
		const int v = pParabolaIndices[k];
		pDestination[q] = double(q - v) * (q - v) + pSource[v];
	}
}

void COceanShoreField::DistanceTransform2D(std::vector<double>& field) const
{
	const int n = m_resolution;
	std::vector<double> source(n), destination(n), boundaries(n + 1);
	std::vector<int> parabolas(n);

	// Columns first, then rows: the squared distance is separable.
	for (int x = 0; x < n; ++x)
	{
		for (int y = 0; y < n; ++y)
			source[y] = field[y * n + x];
		DistanceTransform1D(source.data(), destination.data(), n, parabolas.data(), boundaries.data());
		for (int y = 0; y < n; ++y)
			field[y * n + x] = destination[y];
	}
	for (int y = 0; y < n; ++y)
	{
		double* pRow = &field[y * n];
		std::copy(pRow, pRow + n, source.begin());
		DistanceTransform1D(source.data(), pRow, n, parabolas.data(), boundaries.data());
	}
}

// Separable running-sum box blur with clamped edges. Two passes approximate a Gaussian, which is
// enough to round the corners of the distance isolines offshore.
void COceanShoreField::BoxBlur(std::vector<float>& values, int radius) const
{
	if (radius <= 0)
		return;

	const int n = m_resolution;
	const float invWidth = 1.0f / float(2 * radius + 1);
	std::vector<float> line(n), result(n);

	for (int pass = 0; pass < 2; ++pass)
	{
		for (int axis = 0; axis < 2; ++axis)
		{
			for (int lineIndex = 0; lineIndex < n; ++lineIndex)
			{
				for (int i = 0; i < n; ++i)
					line[i] = axis == 0 ? values[lineIndex * n + i] : values[i * n + lineIndex];

				float sum = 0.0f;
				for (int i = -radius; i <= radius; ++i)
					sum += line[clamp_tpl(i, 0, n - 1)];
				for (int i = 0; i < n; ++i)
				{
					result[i] = sum * invWidth;
					sum += line[min(i + radius + 1, n - 1)] - line[max(i - radius, 0)];
				}

				for (int i = 0; i < n; ++i)
				{
					if (axis == 0)
						values[lineIndex * n + i] = result[i];
					else
						values[i * n + lineIndex] = result[i];
				}
			}
		}
	}
}

void COceanShoreField::Build(float waterLevel, const SOceanShoreWaveSettings& settings)
{
	FUNCTION_PROFILER_3DENGINE;

	const int n = m_resolution;
	const int texelCount = n * n;
	const CTerrain* pTerrain = GetTerrain();

	std::vector<float> depth(texelCount);
	for (int y = 0; y < n; ++y)
	{
		for (int x = 0; x < n; ++x)
		{
			const float worldX = m_origin.x + (x + 0.5f) * m_texelSize;
			const float worldY = m_origin.y + (y + 0.5f) * m_texelSize;
			const float terrainHeight = pTerrain ? pTerrain->GetZApr(worldX, worldY) : float(TERRAIN_BOTTOM_LEVEL);
			depth[y * n + x] = waterLevel - terrainHeight;
		}
	}

	// Distance from every water texel to the nearest land texel, and from every land texel to the
	// nearest water texel. Their difference is the signed distance to the shoreline.
	std::vector<double> toLand(texelCount), toWater(texelCount);
	bool hasLand = false;
	bool hasWater = false;
	for (int i = 0; i < texelCount; ++i)
	{
		const bool isLand = depth[i] <= 0.0f;
		hasLand |= isLand;
		hasWater |= !isLand;
		toLand[i] = isLand ? 0.0 : kNoFeature;
		toWater[i] = isLand ? kNoFeature : 0.0;
	}

	const float farDistance = m_windowSize;
	std::vector<float> signedDistance(texelCount, hasLand ? 0.0f : farDistance);
	if (hasLand && hasWater)
	{
		DistanceTransform2D(toLand);
		DistanceTransform2D(toWater);
		for (int i = 0; i < texelCount; ++i)
		{
			// Texel centres are one texel apart across the shoreline, which itself lies about
			// halfway between them: remove that half texel so the zero crossing is centred.
			const bool isLand = depth[i] <= 0.0f;
			const float texels = isLand ? -(float(sqrt(toWater[i])) - 0.5f) : (float(sqrt(toLand[i])) - 0.5f);
			signedDistance[i] = clamp_tpl(texels * m_texelSize, -farDistance, farDistance);
		}
	}
	else if (hasLand)
	{
		std::fill(signedDistance.begin(), signedDistance.end(), -farDistance);
	}

	BoxBlur(signedDistance, int(settings.smoothing / m_texelSize + 0.5f));

	m_texels.resize(texelCount);
	const float invTwoTexels = 0.5f / m_texelSize;
	for (int y = 0; y < n; ++y)
	{
		for (int x = 0; x < n; ++x)
		{
			const int i = y * n + x;
			const float left = signedDistance[y * n + max(x - 1, 0)];
			const float right = signedDistance[y * n + min(x + 1, n - 1)];
			const float down = signedDistance[max(y - 1, 0) * n + x];
			const float up = signedDistance[min(y + 1, n - 1) * n + x];

			// The distance grows away from the shore, so its negated gradient points at the shore.
			// Its length stays near 1 along a clear coast and drops where two coasts compete.
			Vec2 towardsShore(-(right - left) * invTwoTexels, -(up - down) * invTwoTexels);
			const float length = towardsShore.GetLength();
			if (length > 1.0f)
				towardsShore /= length;

			m_texels[i] = Vec4(signedDistance[i], depth[i], towardsShore.x, towardsShore.y);
		}
	}

	m_valid = hasWater;
}

void COceanShoreField::Upload()
{
	IRenderer* pRenderer = GetRenderer();
	if (!pRenderer || m_texels.empty())
	{
		m_valid = false;
		return;
	}

	if (m_textureId > 0 && m_textureResolution != m_resolution)
	{
		pRenderer->RemoveTexture(m_textureId);
		m_textureId = 0;
	}

	unsigned char* pData = reinterpret_cast<unsigned char*>(m_texels.data());
	if (m_textureId > 0)
	{
		pRenderer->UploadToVideoMemory(pData, m_resolution, m_resolution, eTF_R32G32B32A32F, eTF_R32G32B32A32F, 0, false, FILTER_BILINEAR, m_textureId);
	}
	else
	{
		m_textureId = pRenderer->UploadToVideoMemory(pData, m_resolution, m_resolution, eTF_R32G32B32A32F, eTF_R32G32B32A32F, 0, false, FILTER_BILINEAR);
		m_textureResolution = m_resolution;
	}

	m_valid = m_valid && m_textureId > 0;
}

// Code Modification - Ocean Local Simulation: Whole function is new.
bool COceanShoreField::Sample(const Vec2& worldXY, Vec4& texel) const
{
	if (!m_valid || m_texels.empty() || m_resolution <= 0)
		return false;

	// Texel centres sit at half texels, like the clamped bilinear sampler of the shader.
	const float fx = (worldXY.x - m_origin.x) / m_texelSize - 0.5f;
	const float fy = (worldXY.y - m_origin.y) / m_texelSize - 0.5f;
	if (fx < -0.5f || fy < -0.5f || fx > m_resolution - 0.5f || fy > m_resolution - 0.5f)
		return false;

	const int x0 = clamp_tpl(int(floorf(fx)), 0, m_resolution - 1);
	const int y0 = clamp_tpl(int(floorf(fy)), 0, m_resolution - 1);
	const int x1 = min(x0 + 1, m_resolution - 1);
	const int y1 = min(y0 + 1, m_resolution - 1);
	const float tx = clamp_tpl(fx - floorf(fx), 0.0f, 1.0f);
	const float ty = clamp_tpl(fy - floorf(fy), 0.0f, 1.0f);
	const Vec4 bottom = m_texels[y0 * m_resolution + x0] * (1.0f - tx) + m_texels[y0 * m_resolution + x1] * tx;
	const Vec4 top = m_texels[y1 * m_resolution + x0] * (1.0f - tx) + m_texels[y1 * m_resolution + x1] * tx;
	texel = bottom * (1.0f - ty) + top * ty;
	return true;
}
// End of Code Modification - Ocean Local Simulation

void COceanShoreField::DebugDraw(float waterLevel) const
{
	if (!m_valid || m_texels.empty())
		return;

	IRenderAuxGeom* pAux = GetRenderer()->GetIRenderAuxGeom();
	if (!pAux)
		return;

	const float z = waterLevel + 0.25f;
	const Vec3 corners[4] =
	{
		Vec3(m_origin.x,                m_origin.y,                z),
		Vec3(m_origin.x + m_windowSize, m_origin.y,                z),
		Vec3(m_origin.x + m_windowSize, m_origin.y + m_windowSize, z),
		Vec3(m_origin.x,                m_origin.y + m_windowSize, z)
	};
	pAux->DrawPolyline(corners, 4, true, RGBA8(0xff, 0xff, 0x00, 0xff), 2.0f);

	// One arrow every 8 texels over water within 150 m of the coast: green = confident
	// direction, red = ambiguous direction where waves are faded out.
	const int step = 8;
	for (int y = step / 2; y < m_resolution; y += step)
	{
		for (int x = step / 2; x < m_resolution; x += step)
		{
			const Vec4& texel = m_texels[y * m_resolution + x];
			if (texel.y <= 0.0f || texel.x > 150.0f)
				continue;

			const Vec3 start(m_origin.x + (x + 0.5f) * m_texelSize, m_origin.y + (y + 0.5f) * m_texelSize, z);
			const Vec2 direction(texel.z, texel.w);
			const float confidence = direction.GetLength();
			const ColorB color(uint8(255 * (1.0f - confidence)), uint8(255 * confidence), 0, 255);
			const Vec3 end = start + Vec3(direction.x, direction.y, 0.0f) * (m_texelSize * step * 0.6f);
			pAux->DrawLine(start, color, end, color, 2.0f);
		}
	}
}

void COceanShoreField::GetMemoryUsage(ICrySizer* pSizer) const
{
	pSizer->AddObject(this, sizeof(*this));
	pSizer->AddContainer(m_texels);
}
// End of Code Modification - Ocean Shore Waves
