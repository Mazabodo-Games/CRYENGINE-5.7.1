// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Channel Math: Build the engine texture layout from the source maps.
#pragma once

#include "TextureTypes.h"

#include <functional>

namespace TextureToolkit
{
//! Bicubic resize.
SImage ResizeImage(const SImage& source, int width, int height);

//! One channel of the image as a single channel image. A missing channel gives an empty image.
SImage ExtractChannel(const SImage& source, int channel);

//! True when every sample of the channel is the maximum (an opaque alpha).
bool IsChannelOpaque(const SImage& source, int channel);

//! Single channel maps stored as RGB: the red channel.
SImage ToGray(const SImage& source);

struct SSetImages
{
	const SImage* pAlbedo = nullptr;    //!< RGB or RGBA.
	const SImage* pSpecular = nullptr;
	const SImage* pGlossiness = nullptr; //!< Single channel.
	const SImage* pRoughness = nullptr;  //!< Single channel.
	const SImage* pMetallic = nullptr;   //!< Single channel.
	const SImage* pOcclusion = nullptr;  //!< Single channel.
	const SImage* pOpacity = nullptr;    //!< Single channel.
	const SImage* pNormal = nullptr;     //!< RGB.
	const SImage* pHeight = nullptr;     //!< Single channel.
	bool          normalNeedsFlip = false; //!< The file name marks the opposite green direction (used by EGreenFlip::FromName).
	const SImage* pBump = nullptr;         //!< Single channel, used only without a normal map.
	const SImage* pEmissive = nullptr;     //!< RGB.
	const SImage* pSubSurface = nullptr;
	const SImage* pTranslucency = nullptr;
};

struct SBuiltImage
{
	std::string suffix; //!< "_Albedo", "_Spec", "_ddna", "_displ"...
	std::string preset; //!< Resource compiler preset name.
	EMapType    type = EMapType::Unknown;
	SImage      image;
};

//! Produces every output a set allows. Nothing is written to disk here.
std::vector<SBuiltImage> BuildOutputs(const SSetImages& images, const SConvertOptions& options, std::vector<std::string>& warnings);
}
// End of Code Modification - Texture Toolkit Channel Math
