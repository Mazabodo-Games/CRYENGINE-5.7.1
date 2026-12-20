// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Source Decode: Moved out of the "Convert to TIFF" recovery so both paths decode identically.
#include <StdAfx.h>
#include "TextureSourceDecode.h"

#include <Util/Image.h>
#include <Util/ImageUtil.h>
#include <CryRenderer/IImage.h>
#include <CryRenderer/IRenderer.h>
#include <QFileInfo>
#include <QObject>

namespace TextureSourceDecode
{

QString DecodeDds(const char* diskPath, SDecodedTexture& texture)
{
	const _smart_ptr<IImageFile> info = GetIEditor()->GetRenderer()->EF_LoadImage(diskPath, FIM_SUPPRESS_DOWNSCALING);
	if (!info || info->mfGet_NumSides() != 1 || info->mfGet_depth() != 1)
		return QObject::tr("Only supported 2D DDS textures can be recovered.");
	switch (info->mfGetFormat())
	{
	case eTF_R8G8B8A8:
	case eTF_BC1:
	case eTF_BC2:
	case eTF_BC3:
	case eTF_BC4U:
	case eTF_BC5U:
	case eTF_BC5S:
	case eTF_BC7:
		break;
	default:
		return QObject::tr("This DDS pixel format requires a dedicated recovery path.");
	}

	CImageEx image;
	if (!CImageUtil::LoadFullResolutionDds(diskPath, image) || !image.IsValid())
		return QObject::tr("The DDS could not be decoded.");

	const QString base = QFileInfo(QString::fromUtf8(diskPath)).completeBaseName();
	const auto suffix = [&base](const char* value) { return base.endsWith(QLatin1String(value), Qt::CaseInsensitive); };
	const bool normal = (info->mfGet_Flags() & FIM_NORMALMAP) || suffix("_ddn") || suffix("_ddna");
	const bool bc5 = info->mfGetFormat() == eTF_BC5U || info->mfGetFormat() == eTF_BC5S;
	const bool displacement = suffix("_displ");
	const bool alpha = displacement || image.HasAlphaChannel() || (info->mfGet_Flags() & FIM_HAS_ATTACHED_ALPHA);
	const char* preset = "Albedo";
	if (normal)
		preset = alpha ? "NormalsWithSmoothness" : "Normals";
	else if (displacement)
		preset = "Displacement";
	else if (suffix("_spec"))
		preset = alpha ? "ReflectanceWithSmoothness_Legacy" : "Reflectance";
	else if (alpha)
		preset = "AlbedoWithGenericAlpha";

	const int channels = alpha ? 4 : 3;
	const size_t count = static_cast<size_t>(image.GetWidth()) * image.GetHeight();
	const auto* input = reinterpret_cast<const uint8*>(image.GetData());
	std::vector<uint8> pixels(count * channels);
	for (size_t i = 0; i < count; ++i)
	{
		const auto* src = input + i * 4;
		auto* dst = pixels.data() + i * channels;
		std::copy_n(src, channels, dst);
		if (normal && bc5)
		{
			const float x = src[0] * (2.0f / 255.0f) - 1.0f;
			const float y = src[1] * (2.0f / 255.0f) - 1.0f;
			dst[2] = static_cast<uint8>(clamp_tpl(sqrtf(max(0.0f, 1.0f - x*x - y*y)) * 127.5f + 127.5f, 0.0f, 255.0f));
		}
		if (displacement)
			dst[3] = src[0];
	}

	texture.pixels = std::move(pixels);
	texture.width = image.GetWidth();
	texture.height = image.GetHeight();
	texture.channels = channels;
	texture.preset = preset;
	texture.isNormalMap = normal;
	texture.isDisplacement = displacement;
	return {};
}

} // namespace TextureSourceDecode
// End of Code Modification - Texture Toolkit Source Decode
