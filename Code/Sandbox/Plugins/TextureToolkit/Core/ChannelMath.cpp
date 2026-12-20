// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Channel Math: Build the engine texture layout from the source maps.
#include "ChannelMath.h"

#include <algorithm>
#include <cmath>

namespace TextureToolkit
{
namespace
{
const int kMax16 = 65535;
// Deviation from unit length that marks a normal as broken. Smaller errors are left alone so that
// good maps keep their exact values.
const float kNormalLengthTolerance = 0.1f;

uint8_t To8(uint16_t value)
{
	return static_cast<uint8_t>((value + 128u) / 257u);
}

uint16_t From8(int value)
{
	return static_cast<uint16_t>(value * 257);
}

// Samples of an 8 bit image must stay multiples of 257 or the written file would not read back equal.
uint16_t Quantize(double value, int bits)
{
	const double clamped = (std::min)((std::max)(value, 0.0), double(kMax16));
	if (bits <= 8)
		return From8(static_cast<int>(clamped / 257.0 + 0.5));
	return static_cast<uint16_t>(clamped + 0.5);
}

SImage MakeImage(int width, int height, int channels, int bits)
{
	SImage image;
	image.width = width;
	image.height = height;
	image.channels = channels;
	image.sourceBits = bits > 8 ? 16 : 8;
	image.data.assign(static_cast<size_t>(width) * height * channels, 0);
	return image;
}

size_t GetPixelCount(const SImage& image)
{
	return static_cast<size_t>(image.width) * image.height;
}

float SrgbToLinear(float v)
{
	return v <= 0.04045f ? v / 12.92f : std::pow((v + 0.055f) / 1.055f, 2.4f);
}

float LinearToSrgb(float v)
{
	return v <= 0.0031308f ? v * 12.92f : 1.055f * std::pow(v, 1.0f / 2.4f) - 0.055f;
}

int ToByte(float v)
{
	return (std::min)((std::max)(static_cast<int>(v * 255.0f + 0.5f), 0), 255);
}

// Colour of a pixel; single channel and gray+alpha images repeat the first channel.
uint16_t GetColor(const SImage& image, size_t pixel, int channel)
{
	return image.data[pixel * image.channels + (image.channels >= 3 ? channel : 0)];
}

bool HasAlpha(const SImage& image)
{
	return image.channels == 2 || image.channels == 4;
}

// Transparency stored inside the colour map, in effect only without a separate opacity map.
bool HasInlineAlpha(const SSetImages& images)
{
	const SImage& albedo = *images.pAlbedo;
	return images.pOpacity == nullptr && HasAlpha(albedo) && !IsChannelOpaque(albedo, albedo.channels - 1);
}

float CubicWeight(float x)
{
	x = std::fabs(x);
	if (x < 1.0f)
		return (1.5f * x - 2.5f) * x * x + 1.0f;
	if (x < 2.0f)
		return ((-0.5f * x + 2.5f) * x - 4.0f) * x + 2.0f;
	return 0.0f;
}

struct SFilterTap
{
	int                first;
	std::vector<float> weights;
};

// The kernel widens when shrinking so that detail is averaged instead of skipped.
std::vector<SFilterTap> BuildFilter(int sourceSize, int targetSize)
{
	const float scale = static_cast<float>(sourceSize) / targetSize;
	const float width = (std::max)(scale, 1.0f);

	std::vector<SFilterTap> taps(targetSize);
	for (int i = 0; i < targetSize; ++i)
	{
		const float center = (i + 0.5f) * scale - 0.5f;
		const int first = static_cast<int>(std::floor(center - 2.0f * width)) + 1;
		const int last = static_cast<int>(std::ceil(center + 2.0f * width)) - 1;

		SFilterTap& tap = taps[i];
		tap.first = first;
		float sum = 0.0f;
		for (int s = first; s <= last; ++s)
		{
			const float weight = CubicWeight((s - center) / width);
			tap.weights.push_back(weight);
			sum += weight;
		}
		for (float& weight : tap.weights)
			weight /= sum;
	}
	return taps;
}

// A map brought to the size of its target; the storage keeps the resized copy alive.
const SImage* Fit(const SImage* pMap, int width, int height, SImage& storage)
{
	if (pMap == nullptr || (pMap->width == width && pMap->height == height))
		return pMap;
	storage = ResizeImage(*pMap, width, height);
	return &storage;
}

SImage CopyColor(const SImage& source, int bits)
{
	SImage result = MakeImage(source.width, source.height, 3, bits);
	for (size_t i = 0; i < GetPixelCount(source); ++i)
	{
		for (int c = 0; c < 3; ++c)
			result.data[i * 3 + c] = Quantize(GetColor(source, i, c), result.sourceBits);
	}
	return result;
}

SImage BuildAlbedo(const SSetImages& images, const SConvertOptions& options)
{
	const SImage& albedo = *images.pAlbedo;
	const int width = albedo.width;
	const int height = albedo.height;

	// A supplied specular map already describes the metals, so the colour map is not darkened again.
	const bool useMetallic = options.convertMetalRough && images.pSpecular == nullptr;
	SImage metallicStorage, occlusionStorage, opacityStorage;
	const SImage* pMetallic = Fit(useMetallic ? images.pMetallic : nullptr, width, height, metallicStorage);
	const SImage* pOcclusion = Fit(options.multiplyOcclusion ? images.pOcclusion : nullptr, width, height, occlusionStorage);
	const SImage* pOpacity = Fit(images.pOpacity, width, height, opacityStorage);

	// Inline transparency is composited over black and kept as the opacity.
	const bool inlineAlpha = HasInlineAlpha(images);
	const bool writeAlpha = options.opacityInAlbedoAlpha && (inlineAlpha || (pOpacity != nullptr && !IsChannelOpaque(*pOpacity, 0)));

	SImage result = MakeImage(width, height, writeAlpha ? 4 : 3, 8);
	for (size_t i = 0; i < GetPixelCount(albedo); ++i)
	{
		const int alpha = inlineAlpha ? To8(albedo.data[i * albedo.channels + albedo.channels - 1]) : 255;
		const int metallic = pMetallic ? To8(pMetallic->data[i * pMetallic->channels]) : 0;
		const int occlusion = pOcclusion ? To8(pOcclusion->data[i * pOcclusion->channels]) : 255;

		for (int c = 0; c < 3; ++c)
		{
			int value = To8(GetColor(albedo, i, c));
			value = (value * alpha + 127) / 255;
			if (!options.linearPhysical)
			{
				value = (value * (255 - metallic) + 127) / 255;
				value = (value * occlusion + 127) / 255;
			}
			else if (metallic != 0 || occlusion != 255)
			{
				const float linear = SrgbToLinear(value / 255.0f) * (1.0f - metallic / 255.0f) * (occlusion / 255.0f);
				value = ToByte(LinearToSrgb(linear));
			}
			result.data[i * result.channels + c] = From8(value);
		}
		if (writeAlpha)
			result.data[i * 4 + 3] = From8(inlineAlpha ? alpha : To8(pOpacity->data[i * pOpacity->channels]));
	}
	return result;
}

SImage BuildSpecular(const SSetImages& images, const SConvertOptions& options)
{
	const SImage& albedo = *images.pAlbedo;
	SImage metallicStorage;
	const SImage* pMetallic = Fit(images.pMetallic, albedo.width, albedo.height, metallicStorage);

	const float dielectric = (std::min)((std::max)(options.dielectricSpecular, 0.0f), 255.0f);
	const float dielectricLinear = SrgbToLinear(dielectric / 255.0f);
	const bool inlineAlpha = HasInlineAlpha(images);

	SImage result = MakeImage(albedo.width, albedo.height, 3, 8);
	for (size_t i = 0; i < GetPixelCount(albedo); ++i)
	{
		const int alpha = inlineAlpha ? To8(albedo.data[i * albedo.channels + albedo.channels - 1]) : 255;
		const int metallic = pMetallic ? To8(pMetallic->data[i * pMetallic->channels]) : 0;
		for (int c = 0; c < 3; ++c)
		{
			const int base = (To8(GetColor(albedo, i, c)) * alpha + 127) / 255;
			int value;
			if (!options.linearPhysical)
			{
				value = static_cast<int>((base * metallic + dielectric * (255 - metallic)) / 255.0f + 0.5f);
			}
			else
			{
				const float t = metallic / 255.0f;
				value = ToByte(LinearToSrgb(dielectricLinear + (SrgbToLinear(base / 255.0f) - dielectricLinear) * t));
			}
			result.data[i * 3 + c] = From8(value);
		}
	}
	return result;
}

void ProcessNormal(const SImage& normal, bool flipGreen, SImage& target)
{
	const bool hasBlue = normal.channels >= 3;
	for (size_t i = 0; i < GetPixelCount(normal); ++i)
	{
		uint16_t rgb[3];
		rgb[0] = normal.data[i * normal.channels];
		rgb[1] = normal.data[i * normal.channels + 1];
		rgb[2] = hasBlue ? normal.data[i * normal.channels + 2] : 0;

		float x = rgb[0] * 2.0f / kMax16 - 1.0f;
		float y = rgb[1] * 2.0f / kMax16 - 1.0f;
		float z = rgb[2] * 2.0f / kMax16 - 1.0f;
		const float length = std::sqrt(x * x + y * y + z * z);
		if (z <= 0.0f || std::fabs(length - 1.0f) > kNormalLengthTolerance)
		{
			// Two channel and clamped maps lose Z; it follows from X and Y.
			if (z <= 0.0f)
				z = std::sqrt((std::max)(1.0f - x * x - y * y, 0.0f));
			const float scale = 1.0f / (std::max)(std::sqrt(x * x + y * y + z * z), 1.0e-6f);
			const float xyz[3] = { x * scale, y * scale, z * scale };
			for (int c = 0; c < 3; ++c)
				rgb[c] = Quantize((xyz[c] + 1.0f) * 0.5 * kMax16, target.sourceBits);
		}
		if (flipGreen)
			rgb[1] = static_cast<uint16_t>(kMax16 - rgb[1]);

		for (int c = 0; c < 3; ++c)
			target.data[i * target.channels + c] = Quantize(rgb[c], target.sourceBits);
	}
}

// Code Modification - Texture Toolkit Normal From Height: Many libraries ship a height map without a normal map; the
// engine needs a normal map for the surface relief, so one is derived from the height slopes.
// Sobel slopes with wrapped borders, because these textures tile and clamped borders would leave a seam.
// The result uses the engine green direction (same as the DirectX convention): green grows toward the image bottom.
void BuildNormalFromHeight(const SImage& height, float strength, SImage& target)
{
	const int w = height.width;
	const int h = height.height;
	const auto sample = [&height, w, h](int x, int y)
	{
		x = (x % w + w) % w;
		y = (y % h + h) % h;
		return height.data[(static_cast<size_t>(y) * w + x) * height.channels] / static_cast<float>(kMax16);
	};
	for (int y = 0; y < h; ++y)
	{
		for (int x = 0; x < w; ++x)
		{
			const float dx = (sample(x + 1, y - 1) + 2.0f * sample(x + 1, y) + sample(x + 1, y + 1)
			                  - sample(x - 1, y - 1) - 2.0f * sample(x - 1, y) - sample(x - 1, y + 1)) * 0.125f;
			const float dy = (sample(x - 1, y + 1) + 2.0f * sample(x, y + 1) + sample(x + 1, y + 1)
			                  - sample(x - 1, y - 1) - 2.0f * sample(x, y - 1) - sample(x + 1, y - 1)) * 0.125f;
			// Slopes are per pixel; scaling by the size keeps the relief the same when the map is resized.
			const float scale = strength * (std::max)(w, h) / 256.0f;
			const float nx = -dx * scale;
			const float ny = -dy * scale;
			const float inverseLength = 1.0f / std::sqrt(nx * nx + ny * ny + 1.0f);
			const float xyz[3] = { nx * inverseLength, ny * inverseLength, inverseLength };
			const size_t pixel = static_cast<size_t>(y) * w + x;
			for (int c = 0; c < 3; ++c)
				target.data[pixel * target.channels + c] = Quantize((xyz[c] + 1.0f) * 0.5 * kMax16, target.sourceBits);
		}
	}
}
// End of Code Modification - Texture Toolkit Normal From Height

// Gloss as a single channel from whichever smoothness source exists.
SImage BuildGloss(const SSetImages& images, const SConvertOptions& options)
{
	// Roughness wins when both exist, matching the packing workflow.
	const SImage* pSource = images.pRoughness ? images.pRoughness : images.pGlossiness;
	if (pSource == nullptr)
		return SImage();

	SImage gloss = MakeImage(pSource->width, pSource->height, 1, pSource->sourceBits);
	for (size_t i = 0; i < GetPixelCount(*pSource); ++i)
	{
		uint16_t value = pSource->data[i * pSource->channels];
		if (pSource == images.pRoughness)
		{
			if (options.roughnessIsSrgb)
				value = Quantize(SrgbToLinear(static_cast<float>(value) / kMax16) * double(kMax16), 16);
			value = static_cast<uint16_t>(kMax16 - value);
		}
		gloss.data[i] = value;
	}
	return gloss;
}

void Validate(const SImage*& pImage, const char* name, std::vector<std::string>& warnings)
{
	if (pImage != nullptr && !pImage->IsValid())
	{
		warnings.push_back(std::string("The ") + name + " image is empty and was ignored.");
		pImage = nullptr;
	}
}

bool SameSize(const SImage* pMap, const SImage* pTarget)
{
	return pMap == nullptr || pTarget == nullptr || (pMap->width == pTarget->width && pMap->height == pTarget->height);
}
} // namespace

SImage ResizeImage(const SImage& source, int width, int height)
{
	if (!source.IsValid() || width <= 0 || height <= 0)
		return SImage();
	if (source.width == width && source.height == height)
		return source;

	const int channels = source.channels;
	const std::vector<SFilterTap> horizontal = BuildFilter(source.width, width);
	const std::vector<SFilterTap> vertical = BuildFilter(source.height, height);

	std::vector<float> rows(static_cast<size_t>(width) * source.height * channels);
	for (int y = 0; y < source.height; ++y)
	{
		for (int x = 0; x < width; ++x)
		{
			const SFilterTap& tap = horizontal[x];
			for (int c = 0; c < channels; ++c)
			{
				float sum = 0.0f;
				for (size_t w = 0; w < tap.weights.size(); ++w)
				{
					const int sx = (std::min)((std::max)(tap.first + static_cast<int>(w), 0), source.width - 1);
					sum += tap.weights[w] * source.data[(static_cast<size_t>(y) * source.width + sx) * channels + c];
				}
				rows[(static_cast<size_t>(y) * width + x) * channels + c] = sum;
			}
		}
	}

	SImage result = MakeImage(width, height, channels, source.sourceBits);
	for (int y = 0; y < height; ++y)
	{
		const SFilterTap& tap = vertical[y];
		for (int x = 0; x < width; ++x)
		{
			for (int c = 0; c < channels; ++c)
			{
				float sum = 0.0f;
				for (size_t w = 0; w < tap.weights.size(); ++w)
				{
					const int sy = (std::min)((std::max)(tap.first + static_cast<int>(w), 0), source.height - 1);
					sum += tap.weights[w] * rows[(static_cast<size_t>(sy) * width + x) * channels + c];
				}
				result.data[(static_cast<size_t>(y) * width + x) * channels + c] = Quantize(sum, result.sourceBits);
			}
		}
	}
	return result;
}

SImage ExtractChannel(const SImage& source, int channel)
{
	if (!source.IsValid() || channel < 0 || channel >= source.channels)
		return SImage();

	SImage result = MakeImage(source.width, source.height, 1, source.sourceBits);
	for (size_t i = 0; i < GetPixelCount(source); ++i)
		result.data[i] = source.data[i * source.channels + channel];
	return result;
}

bool IsChannelOpaque(const SImage& source, int channel)
{
	if (!source.IsValid() || channel < 0 || channel >= source.channels)
		return false;
	for (size_t i = 0; i < GetPixelCount(source); ++i)
	{
		if (source.data[i * source.channels + channel] != kMax16)
			return false;
	}
	return true;
}

SImage ToGray(const SImage& source)
{
	return ExtractChannel(source, 0);
}

std::vector<SBuiltImage> BuildOutputs(const SSetImages& input, const SConvertOptions& options, std::vector<std::string>& warnings)
{
	SSetImages images = input;
	Validate(images.pAlbedo, "albedo", warnings);
	Validate(images.pSpecular, "specular", warnings);
	Validate(images.pGlossiness, "glossiness", warnings);
	Validate(images.pRoughness, "roughness", warnings);
	Validate(images.pMetallic, "metallic", warnings);
	Validate(images.pOcclusion, "ambient occlusion", warnings);
	Validate(images.pOpacity, "opacity", warnings);
	Validate(images.pNormal, "normal", warnings);
	Validate(images.pHeight, "height", warnings);
	Validate(images.pBump, "bump", warnings);
	Validate(images.pEmissive, "emissive", warnings);
	Validate(images.pSubSurface, "subsurface", warnings);
	Validate(images.pTranslucency, "translucency", warnings);

	if (images.pNormal != nullptr && images.pNormal->channels < 2)
	{
		warnings.push_back("The normal map has a single channel and was ignored.");
		images.pNormal = nullptr;
	}
	if (images.pRoughness != nullptr && images.pGlossiness != nullptr)
		warnings.push_back("Both roughness and glossiness exist: roughness is used.");
	if (images.pSpecular != nullptr && images.pMetallic != nullptr)
		warnings.push_back("Both specular and metallic exist: the specular map is used and metallic is ignored.");

	const SImage* pSmoothness = images.pRoughness ? images.pRoughness : images.pGlossiness;
	if (!SameSize(images.pMetallic, images.pAlbedo) || !SameSize(images.pOcclusion, images.pAlbedo)
	    || !SameSize(images.pOpacity, images.pAlbedo) || !SameSize(pSmoothness, images.pNormal))
	{
		// Refusing the whole set keeps its sources in place; a partial result would still consume them.
		if (!options.resizeMismatched)
		{
			warnings.push_back("Map sizes differ and resizing is disabled: the set was not converted.");
			return std::vector<SBuiltImage>();
		}
		warnings.push_back("Map sizes differ: maps were resized to the colour or normal map.");
	}

	std::vector<SBuiltImage> outputs;
	const auto add = [&outputs](const char* suffix, const char* preset, EMapType type, SImage&& image)
	{
		SBuiltImage output;
		output.suffix = suffix;
		output.preset = preset;
		output.type = type;
		output.image = std::move(image);
		outputs.push_back(std::move(output));
	};

	const bool engineNames = options.naming == ENaming::Engine;
	if (images.pAlbedo != nullptr)
	{
		SImage albedo = BuildAlbedo(images, options);
		const char* preset = albedo.channels == 4 ? "AlbedoWithGenericAlpha" : "Albedo";
		add(engineNames ? "_diff" : "_Albedo", preset, EMapType::Albedo, std::move(albedo));
	}

	const char* specularSuffix = engineNames ? "_spec" : "_Spec";
	if (images.pSpecular != nullptr)
		add(specularSuffix, "Reflectance", EMapType::Specular, CopyColor(*images.pSpecular, 8));
	else if (images.pAlbedo != nullptr && options.convertMetalRough)
		add(specularSuffix, "Reflectance", EMapType::Specular, BuildSpecular(images, options));

	SImage gloss = BuildGloss(images, options);
	// Code Modification - Texture Toolkit Normal From Height: A bump map already becomes a normal map in the compiler.
	const SImage* pReliefHeight = options.normalFromHeight && images.pNormal == nullptr && images.pBump == nullptr ? images.pHeight : nullptr;
	if (images.pNormal != nullptr || gloss.IsValid() || pReliefHeight != nullptr)
	// End of Code Modification - Texture Toolkit Normal From Height
	{
		const SImage* pNormal = images.pNormal;
		// Code Modification - Texture Toolkit Normal From Height: The derived normal map takes the height map size.
		const SImage* pSize = pNormal ? pNormal : pReliefHeight;
		const int width = pSize ? pSize->width : gloss.width;
		const int height = pSize ? pSize->height : gloss.height;
		const int bits = pSize ? pSize->sourceBits : gloss.sourceBits;
		// End of Code Modification - Texture Toolkit Normal From Height

		// A normal map that already carries gloss in alpha keeps it when no other source exists.
		if (!gloss.IsValid() && pNormal != nullptr && pNormal->channels == 4 && !IsChannelOpaque(*pNormal, 3))
			gloss = ExtractChannel(*pNormal, 3);

		const bool withoutAlpha = !gloss.IsValid() && options.normalWithoutGlossAsDdn;
		SImage normal = MakeImage(width, height, withoutAlpha ? 3 : 4, bits);
		if (pNormal != nullptr)
		{
			const bool flipGreen = options.greenFlip == EGreenFlip::On || (options.greenFlip == EGreenFlip::FromName && images.normalNeedsFlip);
			ProcessNormal(*pNormal, flipGreen, normal);
		}
		// Code Modification - Texture Toolkit Normal From Height
		else if (pReliefHeight != nullptr)
		{
			warnings.push_back("No normal map: the normal map was generated from the height map.");
			BuildNormalFromHeight(*pReliefHeight, options.normalFromHeightStrength, normal);
		}
		// End of Code Modification - Texture Toolkit Normal From Height
		else
		{
			warnings.push_back("Gloss without a normal map: a flat normal map was generated.");
			const uint16_t flat[3] = { From8(128), From8(128), From8(255) };
			for (size_t i = 0; i < GetPixelCount(normal); ++i)
			{
				for (int c = 0; c < 3; ++c)
					normal.data[i * 4 + c] = flat[c];
			}
		}

		if (!withoutAlpha)
		{
			SImage glossStorage;
			const SImage* pGloss = Fit(gloss.IsValid() ? &gloss : nullptr, width, height, glossStorage);
			const uint16_t fallback = Quantize(options.defaultGloss * 257.0, normal.sourceBits);
			for (size_t i = 0; i < GetPixelCount(normal); ++i)
				normal.data[i * 4 + 3] = pGloss ? Quantize(pGloss->data[i], normal.sourceBits) : fallback;
		}

		add(withoutAlpha ? "_ddn" : "_ddna", withoutAlpha ? "Normals" : "NormalsWithSmoothness", EMapType::Normal, std::move(normal));
	}

	if (images.pBump != nullptr)
	{
		if (images.pNormal == nullptr)
			add("_bump", "NormalsFromDisplacement", EMapType::Bump, CopyColor(ToGray(*images.pBump), images.pBump->sourceBits));
		else
			warnings.push_back("The bump map was ignored because a normal map exists.");
	}

	if (images.pHeight != nullptr)
	{
		// The displacement preset reads alpha; the colour copy only makes the file readable when edited.
		const SImage& source = *images.pHeight;
		SImage displacement = MakeImage(source.width, source.height, 4, source.sourceBits);
		for (size_t i = 0; i < GetPixelCount(source); ++i)
		{
			const uint16_t value = Quantize(source.data[i * source.channels], displacement.sourceBits);
			for (int c = 0; c < 4; ++c)
				displacement.data[i * 4 + c] = value;
		}
		add("_displ", "Displacement", EMapType::Height, std::move(displacement));
	}

	if (images.pEmissive != nullptr)
		add("_em", "Albedo", EMapType::Emissive, CopyColor(*images.pEmissive, 8));
	// The compiler maps both of these suffixes to its single channel preset.
	if (images.pSubSurface != nullptr)
		add("_sss", "Opacity", EMapType::SubSurface, CopyColor(*images.pSubSurface, 8));
	if (images.pTranslucency != nullptr)
		add("_trans", "Opacity", EMapType::Translucency, CopyColor(*images.pTranslucency, 8));

	return outputs;
}
}
// End of Code Modification - Texture Toolkit Channel Math
