// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Core Types: Shared vocabulary of the editor-only texture conversion tool.
// Core headers use only the standard library so the naming and channel rules can be tested outside the editor.
#pragma once

#include <cstdint>
#include <map>
#include <string>
#include <vector>

namespace TextureToolkit
{
enum class EMapType
{
	Unknown = 0,
	Albedo,
	Specular,
	Glossiness,
	Roughness,
	Metallic,
	Normal,
	Height,
	Bump,
	AmbientOcclusion,
	Opacity,
	Emissive,
	SubSurface,
	Translucency,
	Detail,
	Packed, //!< Several maps packed into the channels of one image, see SChannelLayout.
	Count
};

//! What each of R, G, B, A of a packed image holds. EMapType::Unknown means the channel is unused.
struct SChannelLayout
{
	EMapType channel[4] = { EMapType::Unknown, EMapType::Unknown, EMapType::Unknown, EMapType::Unknown };
};

struct SAlias
{
	EMapType       type = EMapType::Unknown;
	std::string    token;                 //!< Lower case, separators removed ("base_color" is stored as "basecolor").
	SChannelLayout layout;                //!< Only for EMapType::Packed.
	bool           standardOutput = false; //!< The suffix already is an engine-ready name (_ddna, _displ...).
};

struct SAliasTable
{
	std::vector<SAlias>      aliases;
	std::vector<std::string> openGlNormalMarkers; //!< Name tokens that say the normal map uses the opposite green direction.
	std::vector<std::string> directXNormalMarkers;
	std::vector<std::string> ignoredMarkers;      //!< Tokens dropped from the base name (bit depth, "png", ...).
};

//! Result of classifying one file name.
struct SClassifiedName
{
	std::string    stem;                 //!< File name without extension, original case.
	std::string    base;                 //!< Stem without the type suffix and markers, original case, plus the UDIM tile.
	std::string    key;                  //!< Lower case grouping key of the base.
	std::string    matchedAlias;         //!< Alias token that matched, empty when unknown.
	EMapType       type = EMapType::Unknown;
	SChannelLayout layout;
	bool           standardOutput = false;
	bool           openGlNormal = false;
	bool           directXNormal = false;
	int            lod = 0; //!< Level of detail number in the name; the lowest one represents the map.
};

//! Image held as interleaved 16 bit samples; 8 bit sources are expanded with v * 257 so they round-trip exactly.
struct SImage
{
	int                   width = 0;
	int                   height = 0;
	int                   channels = 0;   //!< 1 to 4.
	int                   sourceBits = 8; //!< 8 or 16, decides the depth of the written file.
	std::vector<uint16_t> data;

	bool IsValid() const { return width > 0 && height > 0 && channels > 0 && data.size() == static_cast<size_t>(width) * height * channels; }
};

enum class ENaming
{
	Library = 0, //!< <base>_Albedo, <base>_Spec, <base>_ddna, <base>_displ
	Engine       //!< <base>_diff, <base>_spec, <base>_ddna, <base>_displ
};

enum class EGreenFlip
{
	Off = 0,
	On,
	FromName //!< Flip only when the file name carries an OpenGL marker.
};

enum class EExistingOutput
{
	Skip = 0,
	Overwrite,
	Rename
};

enum class ESourcePolicy
{
	Keep = 0,
	MoveToSourceFolder, //!< Into <folder>/_SourceTextures (default).
	Delete              //!< Only after a verified backup.
};

struct SConvertOptions
{
	ENaming         naming = ENaming::Library;
	bool            recursive = true;
	bool            convertMetalRough = true;
	bool            linearPhysical = false;           //!< Off: 8 bit sRGB multiply/lerp. On: same formulas in linear light.
	float           dielectricSpecular = 40.0f;       //!< sRGB 0..255, used where metallic is 0.
	bool            multiplyOcclusion = true;
	bool            opacityInAlbedoAlpha = true;
	EGreenFlip      greenFlip = EGreenFlip::Off;
	bool            roughnessIsSrgb = false;
	bool            resizeMismatched = true;
	float           defaultGloss = 128.0f;            //!< 0..255, used when neither gloss nor roughness exist.
	bool            normalWithoutGlossAsDdn = false;  //!< Off: write _ddna with defaultGloss.
	// Code Modification - Texture Toolkit Normal From Height: Sets that ship only a height map still get a normal map.
	bool            normalFromHeight = true;          //!< Build _ddna from the height map when the set has no normal or bump map.
	float           normalFromHeightStrength = 4.0f;  //!< Slope multiplier; higher gives deeper relief.
	// End of Code Modification - Texture Toolkit Normal From Height
	EExistingOutput existing = EExistingOutput::Skip;
	ESourcePolicy   sourcePolicy = ESourcePolicy::MoveToSourceFolder;
	bool            testWithResourceCompiler = true;
};

//! Folder that receives consumed sources; scans never enter it.
static const char* const kSourceFolderName = "_SourceTextures";
}
// End of Code Modification - Texture Toolkit Core Types
