// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Source Decode: One DDS decoder for the asset browser conversion and the texture tool plugin.
#pragma once

#include "SandboxAPI.h"

#include <CryCore/BaseTypes.h>

#include <QString>

#include <vector>

namespace TextureSourceDecode
{
//! Editable form of the top mip of a compiled texture.
struct SDecodedTexture
{
	std::vector<uint8> pixels;           //!< Interleaved RGB or RGBA, 8 bits per channel.
	int                width = 0;
	int                height = 0;
	int                channels = 0;     //!< 3 or 4.
	const char*        preset = "";      //!< Resource compiler preset chosen from the DDS flags and the file name suffix.
	bool               isNormalMap = false;
	bool               isDisplacement = false;
};

//! Decodes a DDS with its split mips and attached alpha. diskPath is UTF-8; its base name selects the preset.
//! Returns an empty string on success, otherwise the message to show to the user. Main thread.
SANDBOX_API QString DecodeDds(const char* diskPath, SDecodedTexture& texture);
}
// End of Code Modification - Texture Toolkit Source Decode
