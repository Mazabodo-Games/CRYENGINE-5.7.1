// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - LOD Generator Material Bake: Rasterize atlas UVs and transfer LOD0 diffuse/geometry normals to one editor-authored material.
#include "StdAfx.h"
#include "MaterialBakeBackend.h"
// Code Modification - LOD Generator Shared BVH: Shared projection tree and background-task helpers.
#include "LODGeneratorBvh.h"
#include "LODGeneratorTasks.h"
// End of Code Modification - LOD Generator Shared BVH

#include <Cry3DEngine/I3DEngine.h>
#include <Cry3DEngine/IIndexedMesh.h>
#include <Cry3DEngine/IMaterial.h>
#include <Cry3DEngine/IStatObj.h>
#include <CryCore/ToolsHelpers/ResourceCompilerHelper.h>
#include <CryCore/ToolsHelpers/ResourceCompilerHelper.inl>
#include <CryCore/ToolsHelpers/SettingsManagerHelpers.inl>
#include <CryCore/ToolsHelpers/EngineSettingsManager.inl>
#include <CryRenderer/IShader.h>

// Code Modification - LOD Generator: Resolve project asset paths via EditorCommon.
#include <PathUtils.h>
#include <IEditor.h>
#include <Material/Material.h>
#include <Material/MaterialManager.h>
#include <Util/Image.h>
#include <Util/ImageTIF.h>
#include <Util/ImageUtil.h>

#include <QDir>
#include <QFileInfo>
#include <QImage>

#include <algorithm>
// Code Modification - LOD Generator Parallel Bake: Band counters and progress callbacks.
#include <atomic>
#include <functional>
// End of Code Modification - LOD Generator Parallel Bake
#include <limits>
#include <memory>
#include <vector>

namespace
{
struct SSourceMaterial
{
	ColorF color = ColorF(1.0f);
	ColorF specularColor = ColorF(0.0f);
	float opacity = 1.0f;
	float alphaTest = 0.0f;
	float smoothness = 0.0f;
	float normalStrength = 1.0f;
	bool diffuseHasTransparency = false;
	QImage diffuse;
	QImage normal;
	QImage specular;
	QImage smoothnessMap;
};

struct SSourceTriangle
{
	Vec3 position[3];
	Vec3 normal[3];
	Vec3 tangent[3];
	Vec3 bitangent[3];
	float tangentSign[3];
	Vec2 uv[3];
	int materialId = 0;
	Vec3 faceNormal;
	Vec3 boundsMin;
	Vec3 boundsMax;
	Vec3 centroid;
};

// Code Modification - LOD Generator Shared BVH: The private BVH copy now lives in LODGeneratorBvh.h,
// shared with normal transfer. SkipEqualDistance keeps this backend's original pruning test.
using LODGeneratorBvh::MinComponents;
using LODGeneratorBvh::MaxComponents;
using SClosestPoint = LODGeneratorBvh::SClosestHit;
using CSourceBvh = LODGeneratorBvh::TTriangleBvh<SSourceTriangle>;
// End of Code Modification - LOD Generator Shared BVH

int FindSubsetMaterial(const CMesh& mesh, int indexOffset)
{
	for (const SMeshSubset& subset : mesh.m_subsets)
	{
		if (indexOffset >= subset.nFirstIndexId && indexOffset < subset.nFirstIndexId + subset.nNumIndices)
		{
			return subset.nMatID;
		}
	}
	return 0;
}

IMaterial* ResolveSubMaterial(IMaterial* pMaterial, int materialId)
{
	if (!pMaterial || pMaterial->GetSubMtlCount() <= 0)
	{
		return pMaterial;
	}
	IMaterial* pSubMaterial = materialId >= 0 && materialId < pMaterial->GetSubMtlCount()
		? pMaterial->GetSubMtl(materialId)
		: nullptr;
	return pSubMaterial ? pSubMaterial : pMaterial;
}

// Code Modification - LOD Generator Background Tasks: Take the texture name instead of the shader
// resource so the material query stays on the main thread while the file decoding runs on the worker.
QImage LoadMaterialTexture(const string& textureName)
{
	if (textureName.empty())
	{
		return QImage();
	}
	// End of Code Modification - LOD Generator Background Tasks

	// Code Modification - LOD Generator Source Texture Fidelity: Prefer the original
	// authoring TIFF when it accompanies a compiled DDS. The TIFF contains conventional
	// RGB tangent-space channels and avoids decoding BC5's runtime storage swizzle and
	// compression loss back into data that will immediately be baked and compressed again.
	string sourcePath = textureName; // Code Modification - LOD Generator Background Tasks: name passed in by the caller.
	const string sourceTifGamePath = PathUtil::ReplaceExtension(sourcePath, "tif");
	QString sourceTifPath = QString::fromUtf8(sourceTifGamePath.c_str());
	if (QFileInfo(sourceTifPath).isRelative())
	{
		sourceTifPath = QDir(QString::fromUtf8(PathUtil::GetGameProjectAssetsPath())).filePath(sourceTifPath);
	}
	if (QFileInfo::exists(sourceTifPath))
	{
		sourcePath = QDir::toNativeSeparators(sourceTifPath).toUtf8().constData();
	}
	// End of Code Modification - LOD Generator Source Texture Fidelity
	// Code Modification - LOD Generator Compiled Texture Fallback: Materials name the authoring TIFF, but shipped
	// or archived projects often contain only the compiled DDS. Without this fallback the decoder fails and the
	// bake silently degrades to the flat material colour.
	else
	{
		const string compiledGamePath = PathUtil::ReplaceExtension(textureName, "dds");
		QString compiledPath = QString::fromUtf8(compiledGamePath.c_str());
		if (QFileInfo(compiledPath).isRelative())
		{
			compiledPath = QDir(QString::fromUtf8(PathUtil::GetGameProjectAssetsPath())).filePath(compiledPath);
		}
		if (QFileInfo::exists(compiledPath))
		{
			sourcePath = compiledGamePath;
		}
	}
	// End of Code Modification - LOD Generator Compiled Texture Fallback

	CImageEx image;
	bool qualityLoss = false;
	// Code Modification - LOD Generator Compiled Texture Fallback: The generic DDS loader keeps only the
	// editor preview mip range; a bake source needs every streamed mip.
	const bool isCompiledTexture = stricmp(PathUtil::GetExt(sourcePath.c_str()), "dds") == 0;
	const bool loaded = isCompiledTexture
		? CImageUtil::LoadFullResolutionDds(sourcePath.c_str(), image)
		: CImageUtil::LoadImage(sourcePath, image, &qualityLoss);
	// End of Code Modification - LOD Generator Compiled Texture Fallback
	if (!loaded || !image.IsValid())
	{
		return QImage();
	}

	// Code Modification - LOD Generator Source Texture Channels: CImageEx stores
	// decoded texture bytes in the engine's RGBA convention, while QImage ARGB32 on
	// little-endian Windows interprets the same memory as BGRA. Convert explicitly so
	// albedo red/blue channels and normal-map vectors retain their authored meaning.
	image.SwapRedAndBlue();
	// End of Code Modification - LOD Generator Source Texture Channels
	return image.ToQImage().convertToFormat(QImage::Format_RGBA8888);
}

bool HasVisibleTransparency(const QImage& image)
{
	if (image.isNull() || !image.hasAlphaChannel())
	{
		return false;
	}

	for (int y = 0; y < image.height(); ++y)
	{
		const uint8* pRow = image.constScanLine(y);
		for (int x = 0; x < image.width(); ++x)
		{
			if (pRow[x * 4 + 3] < 255)
			{
				return true;
			}
		}
	}
	return false;
}

// Code Modification - LOD Generator Background Tasks: Shader resources are renderer objects and are read
// on the main thread; the texture files they name are decoded afterwards on the calling worker thread.
struct SSourceMaterialTextures
{
	string diffuse;
	string normal;
	string specular;
	string smoothness;
};

string GetTextureName(const SShaderItem& shaderItem, EEfResTextures slot)
{
	const SEfResTexture* pTexture = shaderItem.m_pShaderResources->GetTexture(slot);
	return pTexture ? pTexture->m_Name : string();
}

bool LoadMaterialData(IMaterial* pRootMaterial, int materialCount, std::vector<SSourceMaterial>& materials)
{
	materials.resize(max(1, materialCount));
	std::vector<SSourceMaterialTextures> textureNames(materials.size());
	LODGeneratorTasks::RunOnMainThread([&]()
	{
		for (int materialId = 0; materialId < static_cast<int>(materials.size()); ++materialId)
		{
			IMaterial* pMaterial = ResolveSubMaterial(pRootMaterial, materialId);
			if (!pMaterial)
			{
				continue;
			}

			const SShaderItem& shaderItem = pMaterial->GetShaderItem();
			if (!shaderItem.m_pShaderResources)
			{
				continue;
			}
			materials[materialId].color = shaderItem.m_pShaderResources->GetColorValue(EFTT_DIFFUSE);
			materials[materialId].specularColor = shaderItem.m_pShaderResources->GetColorValue(EFTT_SPECULAR);
			materials[materialId].opacity = shaderItem.m_pShaderResources->GetStrengthValue(EFTT_OPACITY);
			materials[materialId].alphaTest = shaderItem.m_pShaderResources->GetAlphaRef();
			materials[materialId].smoothness = shaderItem.m_pShaderResources->GetStrengthValue(EFTT_SMOOTHNESS);
			materials[materialId].normalStrength = max(0.0f, shaderItem.m_pShaderResources->GetStrengthValue(EFTT_NORMALS));
			textureNames[materialId].diffuse = GetTextureName(shaderItem, EFTT_DIFFUSE);
			textureNames[materialId].normal = GetTextureName(shaderItem, EFTT_NORMALS);
			textureNames[materialId].specular = GetTextureName(shaderItem, EFTT_SPECULAR);
			textureNames[materialId].smoothness = GetTextureName(shaderItem, EFTT_SMOOTHNESS);
		}
	});

	for (int materialId = 0; materialId < static_cast<int>(materials.size()); ++materialId)
	{
		if (LODGeneratorTasks::IsCancelRequested())
		{
			return false;
		}
		materials[materialId].diffuse = LoadMaterialTexture(textureNames[materialId].diffuse);
		// Code Modification - LOD Generator Semantic Alpha: RGBA decoding alone does
		// not mean the authored albedo uses opacity. Preserve alpha only when at least
		// one source texel is non-opaque, avoiding larger alpha-capable LOD textures for
		// ordinary opaque materials while retaining genuine cutout content.
		materials[materialId].diffuseHasTransparency = HasVisibleTransparency(materials[materialId].diffuse);
		// End of Code Modification - LOD Generator Semantic Alpha
		materials[materialId].normal = LoadMaterialTexture(textureNames[materialId].normal);
		materials[materialId].specular = LoadMaterialTexture(textureNames[materialId].specular);
		materials[materialId].smoothnessMap = LoadMaterialTexture(textureNames[materialId].smoothness);
	}
	return true;
}
// End of Code Modification - LOD Generator Background Tasks

float SrgbToLinear(float value)
{
	value = clamp_tpl(value, 0.0f, 1.0f);
	return value <= 0.04045f
		? value / 12.92f
		: powf((value + 0.055f) / 1.055f, 2.4f);
}

float LinearToSrgb(float value)
{
	value = clamp_tpl(value, 0.0f, 1.0f);
	return value <= 0.0031308f
		? value * 12.92f
		: 1.055f * powf(value, 1.0f / 2.4f) - 0.055f;
}

QColor SampleTexture(const QImage& image, const Vec2& uv)
{
	if (image.isNull())
	{
		return QColor(255, 255, 255, 255);
	}

	// Code Modification - LOD Generator Texture Filtering: Match runtime bilinear
	// sampling instead of snapping every bake lookup to one source texel.
	const float wrappedU = uv.x - floorf(uv.x);
	const float wrappedV = uv.y - floorf(uv.y);
	const float sourceX = wrappedU * image.width() - 0.5f;
	const float sourceY = wrappedV * image.height() - 0.5f;
	const int x0 = static_cast<int>(floorf(sourceX));
	const int y0 = static_cast<int>(floorf(sourceY));
	const int x1 = x0 + 1;
	const int y1 = y0 + 1;
	const float fractionX = sourceX - floorf(sourceX);
	const float fractionY = sourceY - floorf(sourceY);
	auto wrapCoordinate = [](int coordinate, int size) -> int
	{
		const int wrapped = coordinate % size;
		return wrapped < 0 ? wrapped + size : wrapped;
	};
	const QColor topLeft = image.pixelColor(wrapCoordinate(x0, image.width()), wrapCoordinate(y0, image.height()));
	const QColor topRight = image.pixelColor(wrapCoordinate(x1, image.width()), wrapCoordinate(y0, image.height()));
	const QColor bottomLeft = image.pixelColor(wrapCoordinate(x0, image.width()), wrapCoordinate(y1, image.height()));
	const QColor bottomRight = image.pixelColor(wrapCoordinate(x1, image.width()), wrapCoordinate(y1, image.height()));
	auto bilinear = [fractionX, fractionY](float topLeftValue, float topRightValue, float bottomLeftValue, float bottomRightValue) -> float
	{
		const float top = topLeftValue * (1.0f - fractionX) + topRightValue * fractionX;
		const float bottom = bottomLeftValue * (1.0f - fractionX) + bottomRightValue * fractionX;
		return top * (1.0f - fractionY) + bottom * fractionY;
	};
	return QColor::fromRgbF(
		bilinear(topLeft.redF(), topRight.redF(), bottomLeft.redF(), bottomRight.redF()),
		bilinear(topLeft.greenF(), topRight.greenF(), bottomLeft.greenF(), bottomRight.greenF()),
		bilinear(topLeft.blueF(), topRight.blueF(), bottomLeft.blueF(), bottomRight.blueF()),
		bilinear(topLeft.alphaF(), topRight.alphaF(), bottomLeft.alphaF(), bottomRight.alphaF()));
	// End of Code Modification - LOD Generator Texture Filtering
}

Vec3 SampleSourceNormal(
	const SSourceMaterial& material,
	const SSourceTriangle& source,
	const Vec3& barycentric,
	const Vec2& sourceUv,
	const Vec3& fallbackNormal)
{
	Vec3 tangent = source.tangent[0] * barycentric.x
		+ source.tangent[1] * barycentric.y
		+ source.tangent[2] * barycentric.z;
	Vec3 bitangent = source.bitangent[0] * barycentric.x
		+ source.bitangent[1] * barycentric.y
		+ source.bitangent[2] * barycentric.z;
	const float tangentSign = source.tangentSign[0] * barycentric.x
		+ source.tangentSign[1] * barycentric.y
		+ source.tangentSign[2] * barycentric.z;
	const Vec3 normal = tangent.Cross(bitangent) * (tangentSign < 0.0f ? -1.0f : 1.0f);
	if (material.normal.isNull() || material.normalStrength <= 0.0f)
	{
		return normal.GetNormalizedSafe(fallbackNormal);
	}

	// Code Modification - LOD Generator Source Normal Transfer: Convert the source
	// tangent-space map through the same interpolated TBN convention used by Illum.
	// CImageUtil exposes both authoring TIFFs and decompressed BC5 data as conventional
	// RGB image channels. The renderer's .yx lookup is a runtime storage detail handled
	// by the Resource Compiler and must not be applied to these authoring-space pixels.
	// Do not normalize the interpolated basis vectors independently: Illum interpolates
	// T/B, reconstructs N from their cross product, and normalizes only the final result.
	const QColor encoded = SampleTexture(material.normal, sourceUv);
	Vec3 tangentNormal(
		(encoded.redF() * 2.0f - 1.0f) * material.normalStrength,
		(encoded.greenF() * 2.0f - 1.0f) * material.normalStrength,
		0.0f);
	tangentNormal.z = sqrtf(max(0.0f, 1.0f - tangentNormal.x * tangentNormal.x - tangentNormal.y * tangentNormal.y));
	tangentNormal.NormalizeSafe(Vec3(0.0f, 0.0f, 1.0f));
	return (tangent * tangentNormal.x + bitangent * tangentNormal.y + normal * tangentNormal.z)
		.GetNormalizedSafe(normal.GetNormalizedSafe(fallbackNormal));
	// End of Code Modification - LOD Generator Source Normal Transfer
}

Vec3 ConvertObjectNormalToTangentSpace(
	const Vec3& objectNormal,
	const Vec3& tangent,
	const Vec3& bitangent,
	float tangentSign)
{
	// Code Modification - LOD Generator Exact TBN Transfer: Illum's interpolated
	// tangent frame is generally neither unit length nor orthogonal. Dot products only
	// invert an orthonormal frame, so solve the full basis here to make the baked map
	// reconstruct the requested LOD0 direction through the target LOD's actual frame.
	const Vec3 basisNormal = tangent.Cross(bitangent) * (tangentSign < 0.0f ? -1.0f : 1.0f);
	const float determinant = tangent.Dot(bitangent.Cross(basisNormal));
	if (fabs_tpl(determinant) <= 1e-12f)
	{
		return Vec3(0.0f, 0.0f, 1.0f);
	}

	Vec3 tangentNormal(
		objectNormal.Dot(bitangent.Cross(basisNormal)) / determinant,
		objectNormal.Dot(basisNormal.Cross(tangent)) / determinant,
		objectNormal.Dot(tangent.Cross(bitangent)) / determinant);
	// A conventional DDN/DDNA can encode only the forward tangent hemisphere because
	// the shader reconstructs positive Z. Same-facing projection should naturally meet
	// this condition; clamping protects thin or heavily collapsed geometry gracefully.
	tangentNormal.z = max(0.0f, tangentNormal.z);
	return tangentNormal.GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f));
	// End of Code Modification - LOD Generator Exact TBN Transfer
}

ColorB SampleMaterial(const SSourceMaterial& material, const Vec2& uv)
{
	// The renderer samples albedo textures as sRGB, converts them to linear space, and
	// multiplies them by the material's linear Diffuse color. Reproducing that order
	// prevents the consolidated texture from changing the source material's appearance.
	ColorF color(
		clamp_tpl(material.color.r, 0.0f, 1.0f),
		clamp_tpl(material.color.g, 0.0f, 1.0f),
		clamp_tpl(material.color.b, 0.0f, 1.0f),
		clamp_tpl(material.opacity, 0.0f, 1.0f));
	if (!material.diffuse.isNull())
	{
		const QColor textureColor = SampleTexture(material.diffuse, uv);
		color.r *= SrgbToLinear(textureColor.redF());
		color.g *= SrgbToLinear(textureColor.greenF());
		color.b *= SrgbToLinear(textureColor.blueF());
		color.a *= textureColor.alphaF();
	}
	return ColorB(
		static_cast<uint8>(LinearToSrgb(color.r) * 255.0f + 0.5f),
		static_cast<uint8>(LinearToSrgb(color.g) * 255.0f + 0.5f),
		static_cast<uint8>(LinearToSrgb(color.b) * 255.0f + 0.5f),
		static_cast<uint8>(clamp_tpl(color.a, 0.0f, 1.0f) * 255.0f + 0.5f));
}

ColorB SampleSpecular(const SSourceMaterial& material, const Vec2& uv)
{
	// Code Modification - LOD Generator Specular Fidelity: Material specular colors are
	// already stored in linear space, while Reflectance source TIFFs use sRGB authoring
	// values and RC converts them to linear at compile time. Perform the multiplication
	// in linear space and encode the result back to sRGB exactly once; writing the linear
	// material value directly made RC decode it a second time, darkening textureless
	// materials such as an authored 127 gray specular color.
	ColorF color(
		clamp_tpl(material.specularColor.r, 0.0f, 1.0f),
		clamp_tpl(material.specularColor.g, 0.0f, 1.0f),
		clamp_tpl(material.specularColor.b, 0.0f, 1.0f),
		1.0f);
	if (!material.specular.isNull())
	{
		const QColor textureColor = SampleTexture(material.specular, uv);
		color.r *= SrgbToLinear(textureColor.redF());
		color.g *= SrgbToLinear(textureColor.greenF());
		color.b *= SrgbToLinear(textureColor.blueF());
	}
	return ColorB(
		static_cast<uint8>(LinearToSrgb(color.r) * 255.0f + 0.5f),
		static_cast<uint8>(LinearToSrgb(color.g) * 255.0f + 0.5f),
		static_cast<uint8>(LinearToSrgb(color.b) * 255.0f + 0.5f),
		255);
	// End of Code Modification - LOD Generator Specular Fidelity
}

uint8 SampleSmoothness(const SSourceMaterial& material, const Vec2& uv)
{
	float smoothness = clamp_tpl(material.smoothness, 0.0f, 1.0f);
	if (!material.smoothnessMap.isNull())
	{
		smoothness *= SampleTexture(material.smoothnessMap, uv).alphaF();
	}
	else if (!material.normal.isNull())
	{
		// DDNA stores the source material smoothness in the normal map alpha channel.
		smoothness *= SampleTexture(material.normal, uv).alphaF();
	}
	return static_cast<uint8>(smoothness * 255.0f + 0.5f);
}

void SetPixel(std::vector<uint8>& image, int pixel, const ColorB& color)
{
	image[pixel * 4 + 0] = color.r;
	image[pixel * 4 + 1] = color.g;
	image[pixel * 4 + 2] = color.b;
	image[pixel * 4 + 3] = color.a;
}

// Code Modification - LOD Generator Infinite Atlas Dilation: Find the exact
// nearest rasterized texel in linear time so every unused atlas texel receives
// safe mip content without changing any texel that belongs to a UV island.
void DistanceTransform1D(
	const std::vector<int>& input,
	int count,
	std::vector<int>& distance,
	std::vector<int>& closestSite,
	std::vector<int>& sites,
	std::vector<float>& boundaries)
{
	const int infiniteDistance = std::numeric_limits<int>::max() / 4;
	int siteCount = 0;
	for (int index = 0; index < count; ++index)
	{
		if (input[index] >= infiniteDistance)
		{
			continue;
		}

		float intersection = -std::numeric_limits<float>::max();
		while (siteCount > 0)
		{
			const int previousSite = sites[siteCount - 1];
			intersection =
				static_cast<float>((input[index] + index * index) - (input[previousSite] + previousSite * previousSite))
				/ static_cast<float>(2 * (index - previousSite));
			if (intersection > boundaries[siteCount - 1])
			{
				break;
			}
			--siteCount;
		}

		sites[siteCount] = index;
		boundaries[siteCount] = siteCount == 0 ? -std::numeric_limits<float>::max() : intersection;
		++siteCount;
		boundaries[siteCount] = std::numeric_limits<float>::max();
	}

	if (siteCount == 0)
	{
		std::fill(distance.begin(), distance.begin() + count, infiniteDistance);
		std::fill(closestSite.begin(), closestSite.begin() + count, -1);
		return;
	}

	int activeSite = 0;
	for (int index = 0; index < count; ++index)
	{
		while (activeSite + 1 < siteCount && boundaries[activeSite + 1] < static_cast<float>(index))
		{
			++activeSite;
		}
		const int source = sites[activeSite];
		const int delta = index - source;
		distance[index] = input[source] + delta * delta;
		closestSite[index] = source;
	}
}

void DilateToAtlasBounds(
	std::vector<uint8>& diffuse,
	std::vector<uint8>& normal,
	std::vector<uint8>& specular,
	const std::vector<uint8>& mask,
	int width,
	int height)
{
	const int infiniteDistance = std::numeric_limits<int>::max() / 4;
	const int maximumDimension = max(width, height);
	std::vector<int> input(maximumDimension, infiniteDistance);
	std::vector<int> distance(maximumDimension, infiniteDistance);
	std::vector<int> closestSite(maximumDimension, -1);
	std::vector<int> sites(maximumDimension, -1);
	std::vector<float> boundaries(maximumDimension + 1, 0.0f);
	std::vector<int> horizontalSourceX(static_cast<size_t>(width) * height, -1);

	// The horizontal pass records the nearest valid source in each scanline.
	for (int y = 0; y < height; ++y)
	{
		for (int x = 0; x < width; ++x)
		{
			input[x] = mask[y * width + x] ? 0 : infiniteDistance;
		}
		DistanceTransform1D(input, width, distance, closestSite, sites, boundaries);
		for (int x = 0; x < width; ++x)
		{
			horizontalSourceX[y * width + x] = closestSite[x];
		}
	}

	// The vertical pass completes an exact Euclidean nearest-source lookup. All
	// maps share the same coverage, so one lookup fills albedo, DDNA/gloss, and
	// specular consistently and avoids colored fringes between map types.
	for (int x = 0; x < width; ++x)
	{
		for (int y = 0; y < height; ++y)
		{
			const int sourceX = horizontalSourceX[y * width + x];
			if (sourceX < 0)
			{
				input[y] = infiniteDistance;
			}
			else
			{
				const int deltaX = x - sourceX;
				input[y] = deltaX * deltaX;
			}
		}
		DistanceTransform1D(input, height, distance, closestSite, sites, boundaries);

		for (int y = 0; y < height; ++y)
		{
			const int targetPixel = y * width + x;
			if (mask[targetPixel] || closestSite[y] < 0)
			{
				continue;
			}

			const int sourceY = closestSite[y];
			const int sourceX = horizontalSourceX[sourceY * width + x];
			const int sourcePixel = sourceY * width + sourceX;
			memcpy(&diffuse[targetPixel * 4], &diffuse[sourcePixel * 4], 4);
			memcpy(&normal[targetPixel * 4], &normal[sourcePixel * 4], 4);
			memcpy(&specular[targetPixel * 4], &specular[sourcePixel * 4], 4);
		}
	}
}
// End of Code Modification - LOD Generator Infinite Atlas Dilation

bool AppendSourceTriangles(
	CMesh& mesh,
	const Matrix34& transform,
	std::vector<SSourceTriangle>& triangles,
	int& maximumMaterialId)
{
	if (!mesh.m_pPositions || !mesh.m_pIndices)
	{
		return false;
	}

	const Matrix33 normalTransform = Matrix33(transform).GetInverted().GetTransposed();
	for (int index = 0; index + 2 < mesh.GetIndexCount(); index += 3)
	{
		SSourceTriangle triangle;
		triangle.materialId = FindSubsetMaterial(mesh, index);
		maximumMaterialId = max(maximumMaterialId, triangle.materialId);
		const Vec3 facePosition0 = transform.TransformPoint(mesh.m_pPositions[mesh.m_pIndices[index + 0]]);
		const Vec3 facePosition1 = transform.TransformPoint(mesh.m_pPositions[mesh.m_pIndices[index + 1]]);
		const Vec3 facePosition2 = transform.TransformPoint(mesh.m_pPositions[mesh.m_pIndices[index + 2]]);
		const Vec3 faceNormal = (facePosition1 - facePosition0)
			.Cross(facePosition2 - facePosition0)
			.GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f));
		triangle.faceNormal = faceNormal;
		const bool hasSourceTangents = mesh.m_pTangents && mesh.GetTangentCount() == mesh.GetVertexCount();
		for (int corner = 0; corner < 3; ++corner)
		{
			const vtx_idx vertex = mesh.m_pIndices[index + corner];
			triangle.position[corner] = transform.TransformPoint(mesh.m_pPositions[vertex]);
			triangle.normal[corner] = mesh.m_pNorms
				? normalTransform.TransformVector(mesh.m_pNorms[vertex].GetN()).GetNormalizedSafe(faceNormal)
				: faceNormal;
			Vec3 sourceTangent(1.0f, 0.0f, 0.0f);
			Vec3 sourceBitangent(0.0f, 1.0f, 0.0f);
			float sourceTangentSign = 1.0f;
			if (hasSourceTangents)
			{
				Vec4 packedTangent;
				Vec4 packedBitangent;
				mesh.m_pTangents[vertex].GetTB(packedTangent, packedBitangent);
				sourceTangent = Vec3(packedTangent.x, packedTangent.y, packedTangent.z);
				sourceBitangent = Vec3(packedBitangent.x, packedBitangent.y, packedBitangent.z);
				sourceTangentSign = packedTangent.w;
			}
			triangle.tangent[corner] = transform.TransformVector(sourceTangent)
				.GetNormalizedSafe(Vec3(1.0f, 0.0f, 0.0f));
			triangle.bitangent[corner] = transform.TransformVector(sourceBitangent)
				.GetNormalizedSafe(Vec3(0.0f, 1.0f, 0.0f));
			triangle.tangentSign[corner] = sourceTangentSign < 0.0f ? -1.0f : 1.0f;
			triangle.uv[corner] = mesh.m_pTexCoord && vertex < mesh.GetTexCoordCount()
				? mesh.m_pTexCoord[vertex].GetUV()
				: Vec2(ZERO);
		}
		if (!hasSourceTangents)
		{
			// Code Modification - LOD Generator Source Tangent Fallback: Older CGFs may
			// expose UVs without a tangent stream, so derive a valid per-face basis.
			const Vec3 edge1 = triangle.position[1] - triangle.position[0];
			const Vec3 edge2 = triangle.position[2] - triangle.position[0];
			const Vec2 uvEdge1 = triangle.uv[1] - triangle.uv[0];
			const Vec2 uvEdge2 = triangle.uv[2] - triangle.uv[0];
			const float determinant = uvEdge1.x * uvEdge2.y - uvEdge1.y * uvEdge2.x;
			Vec3 faceTangent = fabs_tpl(determinant) > 1e-12f
				? (edge1 * uvEdge2.y - edge2 * uvEdge1.y) / determinant
				: Vec3(1.0f, 0.0f, 0.0f);
			Vec3 faceBitangent = fabs_tpl(determinant) > 1e-12f
				? (edge2 * uvEdge1.x - edge1 * uvEdge2.x) / determinant
				: Vec3(0.0f, 1.0f, 0.0f);
			faceTangent.NormalizeSafe(Vec3(1.0f, 0.0f, 0.0f));
			faceBitangent.NormalizeSafe(Vec3(0.0f, 1.0f, 0.0f));
			const float faceTangentSign = faceTangent.Cross(faceBitangent).Dot(faceNormal) < 0.0f ? -1.0f : 1.0f;
			for (int corner = 0; corner < 3; ++corner)
			{
				triangle.tangent[corner] = faceTangent;
				triangle.bitangent[corner] = faceBitangent;
				triangle.tangentSign[corner] = faceTangentSign;
			}
			// End of Code Modification - LOD Generator Source Tangent Fallback
		}
		triangle.boundsMin = MinComponents(triangle.position[0], MinComponents(triangle.position[1], triangle.position[2]));
		triangle.boundsMax = MaxComponents(triangle.position[0], MaxComponents(triangle.position[1], triangle.position[2]));
		triangle.centroid = (triangle.position[0] + triangle.position[1] + triangle.position[2]) / 3.0f;
		triangles.push_back(triangle);
	}
	return true;
}

bool BuildSourceTriangles(IStatObj* pReference, std::vector<SSourceTriangle>& triangles, int& maximumMaterialId)
{
	maximumMaterialId = 0;
	IIndexedMesh* pRootIndexedMesh = pReference->GetIndexedMesh(true);
	CMesh* pRootMesh = pRootIndexedMesh ? pRootIndexedMesh->GetMesh() : nullptr;
	if (pRootMesh)
	{
		AppendSourceTriangles(*pRootMesh, Matrix34(IDENTITY), triangles, maximumMaterialId);
	}

	for (int subObjectIndex = 0; subObjectIndex < pReference->GetSubObjectCount(); ++subObjectIndex)
	{
		IStatObj::SSubObject* pSubObject = pReference->GetSubObject(subObjectIndex);
		if (!pSubObject || pSubObject->bHidden || pSubObject->nType != STATIC_SUB_OBJECT_MESH || !pSubObject->pStatObj)
		{
			continue;
		}

		IIndexedMesh* pIndexedMesh = pSubObject->pStatObj->GetIndexedMesh(true);
		CMesh* pMesh = pIndexedMesh ? pIndexedMesh->GetMesh() : nullptr;
		if (pMesh)
		{
			AppendSourceTriangles(*pMesh, pSubObject->tm, triangles, maximumMaterialId);
		}
	}
	return !triangles.empty();
}

// Code Modification - LOD Generator Parallel Bake: Rasterize the atlas in horizontal bands on every core.
// Each band walks all target triangles in their original index order but writes only its own rows, so
// the texel that a later triangle overwrites in the serial loop is overwritten in the same order here
// and the baked images stay bit-identical to the single-threaded result.
struct SRasterTriangle
{
	Vec2  uv[3];
	Vec3  position[3];
	Vec3  vertexNormal[3];
	Vec3  vertexTangent[3];
	Vec3  vertexBitangent[3];
	float vertexTangentSign[3];
	float area;
	int   minimumX;
	int   maximumX;
	int   minimumY;
	int   maximumY;
	Vec3  faceTangent;
	Vec3  faceBitangent;
	Vec3  faceNormal;
	float faceTangentSign;
};

struct SRasterBandResult
{
	int   coveredPixelCount = 0;
	bool  diffuseHasTransparency = false;
	float alphaTest = 0.0f;
};

bool Rasterize(
	const CMesh& target,
	const std::vector<SSourceTriangle>& sourceTriangles,
	const std::vector<SSourceMaterial>& materials,
	int targetMaterialId,
	int resolution,
	std::vector<uint8>& diffuse,
	std::vector<uint8>& normal,
	std::vector<uint8>& specular,
	bool& diffuseHasTransparency,
	float& alphaTest,
	const std::function<void(float)>& reportProgress,
	float projectionDistance) // Code Modification - LOD Generator Billboard LOD: ray projection when above zero.
{
	if (!target.m_pPositions || !target.m_pNorms || !target.m_pTexCoord || !target.m_pIndices)
	{
		return false;
	}

	diffuse.assign(static_cast<size_t>(resolution) * resolution * 4, 0);
	normal.assign(static_cast<size_t>(resolution) * resolution * 4, 0);
	specular.assign(static_cast<size_t>(resolution) * resolution * 4, 0);
	std::vector<uint8> mask(static_cast<size_t>(resolution) * resolution, 0);
	CSourceBvh bvh(sourceTriangles, LODGeneratorBvh::EPruning::SkipEqualDistance);
	diffuseHasTransparency = false;
	alphaTest = 0.0f;

	// Triangle setup is computed once, with exactly the arithmetic of the former per-triangle loop.
	const bool hasTargetTangents = target.m_pTangents && target.GetTangentCount() == target.GetVertexCount();
	std::vector<SRasterTriangle> rasterTriangles;
	rasterTriangles.reserve(target.GetIndexCount() / 3);
	for (int index = 0; index + 2 < target.GetIndexCount(); index += 3)
	{
		if (FindSubsetMaterial(target, index) != targetMaterialId)
		{
			continue;
		}
		vtx_idx vertex[3] =
		{
			target.m_pIndices[index + 0],
			target.m_pIndices[index + 1],
			target.m_pIndices[index + 2]
		};
		SRasterTriangle triangle;
		for (int corner = 0; corner < 3; ++corner)
		{
			triangle.uv[corner] = target.m_pTexCoord[vertex[corner]].GetUV() * static_cast<float>(resolution);
			triangle.position[corner] = target.m_pPositions[vertex[corner]];
			triangle.vertexNormal[corner] = target.m_pNorms[vertex[corner]].GetN();
			triangle.vertexTangent[corner] = Vec3(1.0f, 0.0f, 0.0f);
			triangle.vertexBitangent[corner] = Vec3(0.0f, 1.0f, 0.0f);
			triangle.vertexTangentSign[corner] = 1.0f;
			if (hasTargetTangents)
			{
				Vec4 packedTangent;
				Vec4 packedBitangent;
				target.m_pTangents[vertex[corner]].GetTB(packedTangent, packedBitangent);
				triangle.vertexTangent[corner] = Vec3(packedTangent.x, packedTangent.y, packedTangent.z);
				triangle.vertexBitangent[corner] = Vec3(packedBitangent.x, packedBitangent.y, packedBitangent.z);
				triangle.vertexTangentSign[corner] = packedTangent.w;
			}
		}

		const Vec2* uv = triangle.uv;
		triangle.area = (uv[1].x - uv[0].x) * (uv[2].y - uv[0].y) - (uv[1].y - uv[0].y) * (uv[2].x - uv[0].x);
		if (fabs_tpl(triangle.area) < 1e-8f)
		{
			continue;
		}

		triangle.minimumX = clamp_tpl(static_cast<int>(floorf(min(uv[0].x, min(uv[1].x, uv[2].x)))), 0, resolution - 1);
		triangle.maximumX = clamp_tpl(static_cast<int>(ceilf(max(uv[0].x, max(uv[1].x, uv[2].x)))), 0, resolution - 1);
		triangle.minimumY = clamp_tpl(static_cast<int>(floorf(min(uv[0].y, min(uv[1].y, uv[2].y)))), 0, resolution - 1);
		triangle.maximumY = clamp_tpl(static_cast<int>(ceilf(max(uv[0].y, max(uv[1].y, uv[2].y)))), 0, resolution - 1);

		const Vec3 edge1 = triangle.position[1] - triangle.position[0];
		const Vec3 edge2 = triangle.position[2] - triangle.position[0];
		const Vec2 uvEdge1 = uv[1] - uv[0];
		const Vec2 uvEdge2 = uv[2] - uv[0];
		const float tangentDeterminant = uvEdge1.x * uvEdge2.y - uvEdge1.y * uvEdge2.x;
		triangle.faceTangent = fabs_tpl(tangentDeterminant) > 1e-8f
			? (edge1 * uvEdge2.y - edge2 * uvEdge1.y) / tangentDeterminant
			: Vec3(1.0f, 0.0f, 0.0f);
		triangle.faceBitangent = fabs_tpl(tangentDeterminant) > 1e-8f
			? (edge2 * uvEdge1.x - edge1 * uvEdge2.x) / tangentDeterminant
			: Vec3(0.0f, 1.0f, 0.0f);
		triangle.faceTangent.NormalizeSafe(Vec3(1.0f, 0.0f, 0.0f));
		triangle.faceBitangent.NormalizeSafe(Vec3(0.0f, 1.0f, 0.0f));
		triangle.faceNormal = edge1.Cross(edge2).GetNormalizedSafe(Vec3(0.0f, 0.0f, 1.0f));
		triangle.faceTangentSign = triangle.faceTangent.Cross(triangle.faceBitangent).Dot(triangle.faceNormal) < 0.0f ? -1.0f : 1.0f;
		rasterTriangles.push_back(triangle);
	}

	const int bandHeight = 16;
	const int bandCount = (resolution + bandHeight - 1) / bandHeight;
	std::vector<SRasterBandResult> bandResults(bandCount);
	std::atomic<int> completedBands(0);
	LODGeneratorTasks::ParallelFor(bandCount, [&](int band)
	{
		const int bandMinimumY = band * bandHeight;
		const int bandMaximumY = min(resolution - 1, bandMinimumY + bandHeight - 1);
		SRasterBandResult& bandResult = bandResults[band];
		for (const SRasterTriangle& triangle : rasterTriangles)
		{
			const int minimumY = max(triangle.minimumY, bandMinimumY);
			const int maximumY = min(triangle.maximumY, bandMaximumY);
			if (minimumY > maximumY)
			{
				continue;
			}
			const Vec2* uv = triangle.uv;
			const Vec3* position = triangle.position;
			const Vec3* vertexNormal = triangle.vertexNormal;
			const Vec3* vertexTangent = triangle.vertexTangent;
			const Vec3* vertexBitangent = triangle.vertexBitangent;
			const float* vertexTangentSign = triangle.vertexTangentSign;
			const float area = triangle.area;
			for (int y = minimumY; y <= maximumY; ++y)
			{
				for (int x = triangle.minimumX; x <= triangle.maximumX; ++x)
				{
					const Vec2 point(static_cast<float>(x) + 0.5f, static_cast<float>(y) + 0.5f);
					const float w0 = ((uv[1].x - point.x) * (uv[2].y - point.y) - (uv[1].y - point.y) * (uv[2].x - point.x)) / area;
					const float w1 = ((uv[2].x - point.x) * (uv[0].y - point.y) - (uv[2].y - point.y) * (uv[0].x - point.x)) / area;
					const float w2 = 1.0f - w0 - w1;
					if (w0 < -0.0001f || w1 < -0.0001f || w2 < -0.0001f)
					{
						continue;
					}

					const Vec3 targetPosition = position[0] * w0 + position[1] * w1 + position[2] * w2;
					const Vec3 fallbackNormal = (vertexNormal[0] * w0 + vertexNormal[1] * w1 + vertexNormal[2] * w2)
						.GetNormalizedSafe(triangle.faceNormal);
					Vec3 targetTangent = hasTargetTangents
						? vertexTangent[0] * w0 + vertexTangent[1] * w1 + vertexTangent[2] * w2
						: triangle.faceTangent;
					Vec3 targetBitangent = hasTargetTangents
						? vertexBitangent[0] * w0 + vertexBitangent[1] * w1 + vertexBitangent[2] * w2
						: triangle.faceBitangent;
					const float interpolatedSign = hasTargetTangents
						? vertexTangentSign[0] * w0 + vertexTangentSign[1] * w1 + vertexTangentSign[2] * w2
						: triangle.faceTangentSign;
					// Code Modification - LOD Generator Target Tangent Basis: Reproduce the
					// exact T x B normal reconstruction used by the Illum shader.
					const Vec3 targetNormal = (targetTangent.Cross(targetBitangent) * (interpolatedSign < 0.0f ? -1.0f : 1.0f))
						.GetNormalizedSafe(fallbackNormal);
					// End of Code Modification - LOD Generator Target Tangent Basis

					// Code Modification - LOD Generator Billboard LOD: A billboard texel shows what is seen along its
					// plane normal, not the nearest surface, so cast an orthographic ray from in front of the model.
					// A miss leaves the texel uncovered; it becomes transparent after dilation.
					SClosestPoint closest;
					if (projectionDistance > 0.0f)
					{
						const LODGeneratorBvh::SRayHit hit = bvh.Raycast(
							targetPosition + triangle.faceNormal * projectionDistance,
							-triangle.faceNormal,
							projectionDistance * 2.0f);
						closest.triangle = hit.triangle;
						closest.barycentric = hit.barycentric;
					}
					else
					{
						closest = bvh.FindClosest(targetPosition, &targetNormal);
					}
					// End of Code Modification - LOD Generator Billboard LOD
					if (closest.triangle < 0)
					{
						continue;
					}
					const SSourceTriangle& source = sourceTriangles[closest.triangle];
					const Vec2 sourceUv = source.uv[0] * closest.barycentric.x
						+ source.uv[1] * closest.barycentric.y
						+ source.uv[2] * closest.barycentric.z;
					const int pixel = y * resolution + x;
					const int materialId = clamp_tpl(source.materialId, 0, static_cast<int>(materials.size()) - 1);
					const SSourceMaterial& sourceMaterial = materials[materialId];
					if (sourceMaterial.diffuseHasTransparency)
					{
						bandResult.diffuseHasTransparency = true;
						bandResult.alphaTest = max(bandResult.alphaTest, sourceMaterial.alphaTest);
					}
					const Vec3 sourceNormal = SampleSourceNormal(
						sourceMaterial,
						source,
						closest.barycentric,
						sourceUv,
						targetNormal);
					const Vec3 bakedTangentNormal = ConvertObjectNormalToTangentSpace(
						sourceNormal,
						targetTangent,
						targetBitangent,
						interpolatedSign);
					SetPixel(diffuse, pixel, SampleMaterial(sourceMaterial, sourceUv));
					// Code Modification - LOD Generator Billboard LOD: Albedo alpha is only opacity when the source
					// material alpha-tests. Otherwise it carries other data (the fridge back panel stores ~0.2 there),
					// and the billboard's own 0.5 cutout would turn a solid panel into a hole.
					if (projectionDistance > 0.0f && sourceMaterial.alphaTest <= 0.0f)
					{
						diffuse[static_cast<size_t>(pixel) * 4 + 3] = 255;
					}
					// End of Code Modification - LOD Generator Billboard LOD
					SetPixel(specular, pixel, SampleSpecular(sourceMaterial, sourceUv));
					// Code Modification - LOD Generator DDNA Authoring Convention: Write
					// conventional tangent-space RGB (R=X, G=Y, B=Z). The Resource Compiler
					// owns the conversion into CryEngine's signed BC5 runtime layout; applying
					// the shader's .yx storage convention here would swizzle the normal twice.
					SetPixel(normal, pixel, ColorB(
						static_cast<uint8>(clamp_tpl(bakedTangentNormal.x * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f),
						static_cast<uint8>(clamp_tpl(bakedTangentNormal.y * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f),
						static_cast<uint8>(clamp_tpl(bakedTangentNormal.z * 0.5f + 0.5f, 0.0f, 1.0f) * 255.0f),
						SampleSmoothness(sourceMaterial, sourceUv)));
					// End of Code Modification - LOD Generator DDNA Authoring Convention
					if (!mask[pixel])
					{
						++bandResult.coveredPixelCount;
						mask[pixel] = 1;
					}
				}
			}
		}
		if (reportProgress)
		{
			reportProgress(static_cast<float>(++completedBands) / static_cast<float>(bandCount));
		}
	});

	if (LODGeneratorTasks::IsCancelRequested())
	{
		return false;
	}

	// Coverage, transparency and the cutout threshold are order-independent reductions.
	int coveredPixelCount = 0;
	for (const SRasterBandResult& bandResult : bandResults)
	{
		coveredPixelCount += bandResult.coveredPixelCount;
		diffuseHasTransparency = diffuseHasTransparency || bandResult.diffuseHasTransparency;
		alphaTest = max(alphaTest, bandResult.alphaTest);
	}

	DilateToAtlasBounds(diffuse, normal, specular, mask, resolution, resolution);
	// Code Modification - LOD Generator Billboard LOD: Dilation spreads colour into the gaps so mips do not
	// darken the silhouette, but the cutout itself must stay where LOD0 was not hit.
	if (projectionDistance > 0.0f)
	{
		// Rays slip through seams and sub-pixel gaps of LOD0 (door gaps, mesh cracks) and would punch holes in the
		// cutout. An uncovered texel stays opaque when covered texels close it from both sides within two texels;
		// the atlas padding between planes is wider than that, so separate planes never merge.
		const int closeRadius = 2;
		auto isCovered = [&](int x, int y)
		{
			return x >= 0 && y >= 0 && x < resolution && y < resolution && mask[static_cast<size_t>(y) * resolution + x] != 0;
		};
		auto closedBetween = [&](int x, int y, int stepX, int stepY)
		{
			bool before = false, after = false;
			for (int distance = 1; distance <= closeRadius; ++distance)
			{
				before = before || isCovered(x - stepX * distance, y - stepY * distance);
				after = after || isCovered(x + stepX * distance, y + stepY * distance);
			}
			return before && after;
		};
		for (int y = 0; y < resolution; ++y)
		{
			for (int x = 0; x < resolution; ++x)
			{
				const size_t pixel = static_cast<size_t>(y) * resolution + x;
				if (!mask[pixel] && !closedBetween(x, y, 1, 0) && !closedBetween(x, y, 0, 1))
				{
					diffuse[pixel * 4 + 3] = 0;
				}
			}
		}
		diffuseHasTransparency = true;
		alphaTest = max(alphaTest, 0.5f);
	}
	// End of Code Modification - LOD Generator Billboard LOD
	return coveredPixelCount > 0;
}
// End of Code Modification - LOD Generator Parallel Bake

struct SBakedTextureSet
{
	// Code Modification - LOD Generator Billboard LOD: Shader flags and public parameters of plane LODs.
	string extraStringGenMask;
	string publicParams;
	// End of Code Modification - LOD Generator Billboard LOD
	string diffuseGamePath;
	string normalGamePath;
	string specularGamePath;
	bool diffuseHasTransparency = false;
	float alphaTest = 0.0f;
};

XmlNodeRef CreateBakedSubMaterial(const char* name, const SBakedTextureSet& textureSet)
{
	XmlNodeRef material = gEnv->pSystem->CreateXmlNode("Material");
	if (name && name[0])
	{
		material->setAttr("Name", name);
	}
	material->setAttr("MtlFlags", 524288);
	material->setAttr("Shader", "Illum");
	material->setAttr("GenMask", "40000001");
	// Code Modification - LOD Generator Billboard LOD: Plane LODs may add shader flags; the engine rebuilds
	// GenMask from StringGenMask when it loads the material.
	material->setAttr("StringGenMask", textureSet.extraStringGenMask.empty() ? string("%NORMAL_MAP%") : "%NORMAL_MAP" + textureSet.extraStringGenMask);
	// End of Code Modification - LOD Generator Billboard LOD
	material->setAttr("SurfaceType", "");
	material->setAttr("Diffuse", "1,1,1");
	material->setAttr("Specular", "1,1,1");
	material->setAttr("Opacity", "1");
	material->setAttr("Shininess", "255");
	if (textureSet.diffuseHasTransparency)
	{
		// Code Modification - LOD Generator Alpha-Test Fidelity: The consolidated
		// material must use the same cutout threshold as its authored LOD0 content;
		// otherwise a correctly baked alpha channel still renders with different edges.
		material->setAttr("AlphaTest", textureSet.alphaTest);
		// End of Code Modification - LOD Generator Alpha-Test Fidelity
	}

	XmlNodeRef textures = material->newChild("Textures");
	XmlNodeRef diffuse = textures->newChild("Texture");
	diffuse->setAttr("Map", "Diffuse");
	diffuse->setAttr("File", textureSet.diffuseGamePath);
	XmlNodeRef normal = textures->newChild("Texture");
	normal->setAttr("Map", "Bumpmap");
	normal->setAttr("File", textureSet.normalGamePath);
	XmlNodeRef specular = textures->newChild("Texture");
	specular->setAttr("Map", "Specular");
	specular->setAttr("File", textureSet.specularGamePath);
	// Code Modification - LOD Generator Billboard LOD: Per-asset shader parameters (impostor frame layout).
	if (!textureSet.publicParams.empty())
	{
		XmlNodeRef publicParams = material->newChild("PublicParams");
		size_t start = 0;
		while (start < textureSet.publicParams.length())
		{
			size_t end = textureSet.publicParams.find(';', start);
			end = end == string::npos ? textureSet.publicParams.length() : end;
			const string entry = textureSet.publicParams.substr(start, end - start);
			const size_t equals = entry.find('=');
			if (equals != string::npos)
			{
				publicParams->setAttr(entry.substr(0, equals).c_str(), entry.substr(equals + 1).c_str());
			}
			start = end + 1;
		}
	}
	// End of Code Modification - LOD Generator Billboard LOD
	return material;
}

bool SaveMaterial(const string& materialPath, const std::vector<SBakedTextureSet>& textureSets)
{
	if (textureSets.empty())
	{
		return false;
	}
	if (textureSets.size() == 1)
	{
		return CreateBakedSubMaterial(nullptr, textureSets[0])->saveToFile(materialPath.c_str());
	}

	// Code Modification - LOD Generator Material Budgets: A multi-material LOD owns
	// one submaterial and texture set per atlas, preserving the requested draw-call
	// budget without placing generated LODs inside the source CGF.
	XmlNodeRef rootMaterial = gEnv->pSystem->CreateXmlNode("Material");
	rootMaterial->setAttr("MtlFlags", 524544);
	XmlNodeRef subMaterials = rootMaterial->newChild("SubMaterials");
	for (int materialIndex = 0; materialIndex < static_cast<int>(textureSets.size()); ++materialIndex)
	{
		const string materialName = string().Format("LOD_Baked_%d", materialIndex + 1);
		subMaterials->addChild(CreateBakedSubMaterial(materialName.c_str(), textureSets[materialIndex]));
	}
	return rootMaterial->saveToFile(materialPath.c_str());
	// End of Code Modification - LOD Generator Material Budgets
}

bool CompileTexture(const string& sourcePath)
{
	// Loading a material before its DDS exists caches a missing texture and makes a valid atlas
	// appear unrelated to its UVs until the editor refreshes the resource.
	// Code Modification - LOD Generator Exact Output Resolution: Disable RC reduction only
	// for atlases compiled by this tool so their DDS dimensions match the authored TIFF.
	return CResourceCompilerHelper::CallResourceCompiler(
		sourcePath.c_str(),
		"/reduce=0 /autooptimize=0",
		nullptr,
		false,
		CResourceCompilerHelper::eRcExePath_editor,
		true,
		true) == CResourceCompilerHelper::eRcCallResult_success;
	// End of Code Modification - LOD Generator Exact Output Resolution
}

bool SaveColorTexture(
	const string& path,
	const std::vector<uint8>& rgbaPixels,
	int resolution,
	bool preserveAlpha,
	const char* preset)
{
	if (preserveAlpha)
	{
		return CImageTIF().SaveRAW(
			path, rgbaPixels.data(), resolution, resolution, 1, 4, false, preset);
	}

	// Code Modification - LOD Generator Opaque Albedo Output: Save three tightly
	// packed channels when LOD0 has no transparent albedo texels. An opaque fourth
	// channel would make RC select a larger alpha-capable format for no visual benefit.
	const size_t pixelCount = static_cast<size_t>(resolution) * resolution;
	std::vector<uint8> rgbPixels(pixelCount * 3);
	for (size_t pixel = 0; pixel < pixelCount; ++pixel)
	{
		rgbPixels[pixel * 3 + 0] = rgbaPixels[pixel * 4 + 0];
		rgbPixels[pixel * 3 + 1] = rgbaPixels[pixel * 4 + 1];
		rgbPixels[pixel * 3 + 2] = rgbaPixels[pixel * 4 + 2];
	}
	return CImageTIF().SaveRAW(
		path, rgbPixels.data(), resolution, resolution, 1, 3, false, preset);
	// End of Code Modification - LOD Generator Opaque Albedo Output
}
}

bool CMaterialBakeBackend::Generate(
	IStatObj* pReference,
	IStatObj* pTarget,
	const SMaterialBakeSettings& settings,
	SMaterialBakeResult& result) const
{
	result = SMaterialBakeResult();
	// Code Modification - LOD Generator Background Tasks: Engine mesh and material access happens on the
	// main thread; triangle projection, texture decoding and RC compilation run on the calling worker.
	CMesh* pTargetMesh = nullptr;
	std::vector<SSourceTriangle> sourceTriangles;
	int maximumMaterialId = 0;
	bool hasSourceTriangles = false;
	IMaterial* pReferenceMaterial = nullptr;
	LODGeneratorTasks::RunOnMainThread([&]()
	{
		IIndexedMesh* pTargetIndexedMesh = pTarget ? pTarget->GetIndexedMesh(false) : nullptr;
		pTargetMesh = pTargetIndexedMesh ? pTargetIndexedMesh->GetMesh() : nullptr;
		if (pReference && pTargetMesh)
		{
			hasSourceTriangles = BuildSourceTriangles(pReference, sourceTriangles, maximumMaterialId);
			pReferenceMaterial = pReference->GetMaterial();
		}
	});
	if (!pReference || !pTargetMesh)
	{
		result.errorMessage = "Material baking requires an accessible LOD0 and a directly indexed target mesh.";
		return false;
	}

	if (!hasSourceTriangles)
	{
		result.errorMessage = "LOD0 does not contain triangles that can be baked.";
		return false;
	}

	std::vector<SSourceMaterial> materials;
	if (!LoadMaterialData(pReferenceMaterial, maximumMaterialId + 1, materials))
	{
		result.errorMessage = "Cancelled.";
		return false;
	}
	// End of Code Modification - LOD Generator Background Tasks
	const int resolution = clamp_tpl(settings.resolution, 64, 4096);
	const string textureDirectory = PathUtil::ToUnixPath(settings.textureOutputDirectory);
	const string textureBase = textureDirectory + "/" + settings.sourceBaseName + "_lod" + string().Format("%d", settings.lod);
	QDir().mkpath(QString::fromUtf8(textureDirectory.c_str()));

	int targetMaterialCount = 1;
	for (const SMeshSubset& subset : pTargetMesh->m_subsets)
	{
		targetMaterialCount = max(targetMaterialCount, subset.nMatID + 1);
	}
	const int outputMaterialCount = clamp_tpl(settings.materialCount, 1, targetMaterialCount);
	std::vector<SBakedTextureSet> textureSets;
	textureSets.reserve(outputMaterialCount);

	// Code Modification - LOD Generator Material Budgets: Rasterize every atlas
	// independently because each output material owns the full zero-to-one UV domain.
	// Combining these domains into one image would overlap unrelated material groups.
	for (int materialIndex = 0; materialIndex < outputMaterialCount; ++materialIndex)
	{
		std::vector<uint8> diffusePixels;
		std::vector<uint8> normalPixels;
		std::vector<uint8> specularPixels;
		bool diffuseHasTransparency = false;
		float alphaTest = 0.0f;
		if (!Rasterize(
			*pTargetMesh,
			sourceTriangles,
			materials,
			materialIndex,
			resolution,
			diffusePixels,
			normalPixels,
			specularPixels,
			diffuseHasTransparency,
			alphaTest,
			// Code Modification - LOD Generator Parallel Bake: Progress across every atlas of this LOD.
			[materialIndex, outputMaterialCount](float fraction)
			{
				LODGeneratorTasks::SetStepProgress((static_cast<float>(materialIndex) + fraction) / static_cast<float>(outputMaterialCount));
			},
			settings.projectionDistance)) // Code Modification - LOD Generator Billboard LOD: ray projection for plane LODs.
			// End of Code Modification - LOD Generator Parallel Bake
		{
			// Code Modification - LOD Generator Cancel: Report a requested stop distinctly from a failure.
			if (LODGeneratorTasks::IsCancelRequested())
			{
				result.errorMessage = "Cancelled.";
				return false;
			}
			// End of Code Modification - LOD Generator Cancel
			result.errorMessage = string().Format(
				"Material atlas %d of LOD%d could not be rasterized.",
				materialIndex + 1,
				settings.lod);
			return false;
		}

		const string materialSuffix = outputMaterialCount > 1
			? string().Format("_mat%d", materialIndex + 1)
			: "";
		const string diffusePath = textureBase + materialSuffix + "_albedo.tif";
		const string normalPath = textureBase + materialSuffix + "_ddna.tif";
		const string specularPath = textureBase + materialSuffix + "_spec.tif";
		CImageTIF imageWriter;
		// Code Modification - LOD Generator Background Tasks: The TIFF writer goes through the renderer and
		// may prompt for read-only files, so it runs on the main thread.
		bool texturesSaved = false;
		LODGeneratorTasks::RunOnMainThread([&]()
		{
		// End of Code Modification - LOD Generator Background Tasks
		// Code Modification - LOD Generator Exact Output Resolution: Persist the
		// no-reduce policy in each atlas so its TIFF and DDS dimensions remain equal
		// even when the asset monitor recompiles it after the synchronous tool pass.
		texturesSaved = !(!SaveColorTexture(
			diffusePath,
			diffusePixels,
			resolution,
			diffuseHasTransparency,
			diffuseHasTransparency
				? "AlbedoWithGenericAlpha /reduce=0 /autooptimize=0"
				: "Albedo /reduce=0 /autooptimize=0")
			|| !imageWriter.SaveRAW(
				normalPath,
				normalPixels.data(),
				resolution,
				resolution,
				1,
				4,
				false,
				"NormalsWithSmoothness /reduce=0 /autooptimize=0")
			|| !SaveColorTexture(
				specularPath,
				specularPixels,
				resolution,
				false,
				"Reflectance /reduce=0 /autooptimize=0"));
		// Code Modification - LOD Generator Background Tasks: Close the main-thread TIFF save.
		});
		if (!texturesSaved)
		// End of Code Modification - LOD Generator Background Tasks
		{
			result.errorMessage = string().Format(
				"Failed to save material atlas %d of LOD%d.",
				materialIndex + 1,
				settings.lod);
			return false;
		}
		// End of Code Modification - LOD Generator Exact Output Resolution
		// Code Modification - LOD Generator Cancel: Stop before the slow RC pass when a cancel arrived.
		if (LODGeneratorTasks::IsCancelRequested())
		{
			result.errorMessage = "Cancelled.";
			return false;
		}
		// End of Code Modification - LOD Generator Cancel
		if (!CompileTexture(diffusePath) || !CompileTexture(normalPath) || !CompileTexture(specularPath))
		{
			result.errorMessage = "The baked textures were saved, but synchronous DDS compilation failed.";
			return false;
		}

		SBakedTextureSet textureSet;
		textureSet.diffuseGamePath = PathUtil::ToUnixPath(PathUtil::AbsolutePathToGamePath(diffusePath));
		textureSet.normalGamePath = PathUtil::ToUnixPath(PathUtil::AbsolutePathToGamePath(normalPath));
		textureSet.specularGamePath = PathUtil::ToUnixPath(PathUtil::AbsolutePathToGamePath(specularPath));
		textureSet.diffuseHasTransparency = diffuseHasTransparency;
		textureSet.alphaTest = alphaTest;
		textureSet.extraStringGenMask = settings.extraStringGenMask; // Code Modification - LOD Generator Billboard LOD: impostor flag.
		textureSet.publicParams = settings.publicParams;             // Code Modification - LOD Generator Billboard LOD: impostor layout.
		textureSets.push_back(textureSet);
		if (materialIndex == 0)
		{
			result.diffuseTexturePath = diffusePath;
			result.normalTexturePath = normalPath;
			result.specularTexturePath = specularPath;
		}
	}
	// End of Code Modification - LOD Generator Material Budgets

	const string materialPath = PathUtil::ToUnixPath(settings.sourceDirectory) + "/"
		+ settings.sourceBaseName + "_lod" + string().Format("%d", settings.lod) + "_baked.mtl";
	// Code Modification - LOD Generator Background Tasks: XML nodes, the editor material manager and the
	// target object's render mesh belong to the main thread.
	bool succeeded = false;
	LODGeneratorTasks::RunOnMainThread([&]()
	{
	if (!SaveMaterial(materialPath, textureSets))
	{
		result.errorMessage = "Failed to save the baked material hierarchy.";
		return;
	}

	const string materialGamePath = PathUtil::RemoveExtension(PathUtil::AbsolutePathToGamePath(materialPath));
	CMaterial* pEditorMaterial = GetIEditor()->GetMaterialManager()->LoadMaterial(materialGamePath, true);
	if (pEditorMaterial)
	{
		// Output names are intentionally stable, so every bake must refresh the cached material.
		pEditorMaterial->Reload();
	}
	IMaterial* pBakedMaterial = pEditorMaterial
		? pEditorMaterial->GetMatInfo()
		: gEnv->p3DEngine->GetMaterialManager()->LoadMaterial(materialGamePath, true, false);
	if (!pBakedMaterial)
	{
		result.errorMessage = "The consolidated material was saved but could not be loaded.";
		return;
	}

	pTarget->SetMaterial(pBakedMaterial);
	pTarget->Invalidate(false);
	result.pStatObj = pTarget;
	result.materialPath = materialPath;
	succeeded = true;
	});
	return succeeded;
	// End of Code Modification - LOD Generator Background Tasks
}
// End of Code Modification - LOD Generator Material Bake
