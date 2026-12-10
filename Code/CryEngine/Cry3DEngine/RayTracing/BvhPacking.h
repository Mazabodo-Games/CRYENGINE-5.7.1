// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - SVOGI Triangle Reflections Attribute Packing: Store the UV and normal in eight bytes per triangle
// corner so triangle hit shading can reconstruct both attributes with less memory and bandwidth.
// Keep this engine-independent encoding in sync with SvoBvhUnpackUV and SvoBvhDecodeNormal in CommonSVOBvh.cfi.
// Both reflection backends use these attributes when shading a hit from the packed scene.

#pragma once

#include <cstdint>
#include <cstring>
#include <cmath>

namespace SvoBvh
{
// IEEE 754 half precision bits from a float, rounded to nearest. Values beyond the half range clamp to its largest
// finite number instead of becoming infinite, because an infinite texture coordinate would poison the interpolation.
inline uint32_t FloatToHalfBits(float value)
{
	if (!(value == value))
		value = 0.0f;
	if (value > 65504.0f)
		value = 65504.0f;
	if (value < -65504.0f)
		value = -65504.0f;

	uint32_t bits;
	memcpy(&bits, &value, sizeof(bits));

	const uint32_t sign = (bits >> 16) & 0x8000u;
	const int32_t exponent = int32_t((bits >> 23) & 0xFFu) - 127 + 15;
	const uint32_t mantissa = bits & 0x7FFFFFu;

	if (exponent <= 0)
	{
		// Too small for a normalised half: denormal, or zero.
		if (exponent < -10)
			return sign;
		const uint32_t shifted = (mantissa | 0x800000u) >> uint32_t(1 - exponent);
		return sign | ((shifted + 0x1000u) >> 13);
	}

	// The rounding may carry out of the mantissa into the exponent, which is the correct result; hence '+', not '|'.
	return sign + (uint32_t(exponent) << 10) + ((mantissa + 0x1000u) >> 13);
}

// Texture coordinate relative to the triangle's integer base, two halves in one word (u low, v high).
inline uint32_t PackUV(float u, float v)
{
	return FloatToHalfBits(u) | (FloatToHalfBits(v) << 16);
}

// Integer texture coordinate base of a triangle, two signed 16 bit values (u low, v high).
inline uint32_t PackUVBase(int u, int v)
{
	u = u < -32767 ? -32767 : (u > 32767 ? 32767 : u);
	v = v < -32767 ? -32767 : (v > 32767 ? 32767 : v);
	return (uint32_t(u) & 0xFFFFu) | ((uint32_t(v) & 0xFFFFu) << 16);
}

// Unit vector as an octahedral mapping in two signed 16 bit values (x low, y high).
inline uint32_t PackUnitVectorOct(float x, float y, float z)
{
	const float lengthSq = x * x + y * y + z * z;
	if (!(lengthSq > 1e-20f))
	{
		x = 0.0f;
		y = 0.0f;
		z = 1.0f;
	}

	const float invL1 = 1.0f / (std::fabs(x) + std::fabs(y) + std::fabs(z));
	float ox = x * invL1;
	float oy = y * invL1;
	if (z < 0.0f)
	{
		// Fold the lower hemisphere over the diagonals of the square.
		const float foldedX = (1.0f - std::fabs(oy)) * (ox >= 0.0f ? 1.0f : -1.0f);
		const float foldedY = (1.0f - std::fabs(ox)) * (oy >= 0.0f ? 1.0f : -1.0f);
		ox = foldedX;
		oy = foldedY;
	}

	int px = int(std::floor(ox * 32767.0f + 0.5f));
	int py = int(std::floor(oy * 32767.0f + 0.5f));
	px = px < -32767 ? -32767 : (px > 32767 ? 32767 : px);
	py = py < -32767 ? -32767 : (py > 32767 ? 32767 : py);
	return (uint32_t(px) & 0xFFFFu) | ((uint32_t(py) & 0xFFFFu) << 16);
}
}
// End of Code Modification - SVOGI Triangle Reflections Attribute Packing
