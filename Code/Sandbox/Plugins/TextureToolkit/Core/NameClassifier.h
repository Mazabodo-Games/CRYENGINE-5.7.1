// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Name Rules: Decide the map type from a file name and group files into sets.
#pragma once

#include "TextureTypes.h"

namespace TextureToolkit
{
//! Splits a name on _ - . space, letter case changes and letter/digit boundaries where it keeps
//! resolution ("2k", "4096") and UDIM tokens whole. Tokens are lower case.
std::vector<std::string> TokenizeName(const std::string& stem);

//! Lower case with every separator removed.
std::string NormalizeToken(const std::string& text);

//! Classifies one stem. The longest alias ending the name wins. One letter aliases are reported
//! as matched; GroupTextureSets rejects them when no other file shares the base.
SClassifiedName ClassifyName(const std::string& stem, const SAliasTable& table);

struct SSourceFile
{
	std::string path;      //!< UTF-8, absolute.
	std::string folder;    //!< UTF-8 folder of the file.
	std::string extension; //!< Lower case without dot.
	long long   modified = 0;
	SClassifiedName name;
};

//! Maps that belong to one asset. Shared maps (normal, packed...) may be referenced by several sets
//! through the fuzzy base search, which cuts the last _Segment of the base until a map is found.
struct STextureSet
{
	std::string                     folder;
	std::string                     base;
	std::string                     key;
	std::map<EMapType, SSourceFile> maps;      //!< One file per map type.
	std::vector<std::string>        warnings;
};

//! Fills SSourceFile::name for every file and builds the sets. Files left Unknown are returned in unmatched.
std::vector<STextureSet> GroupTextureSets(std::vector<SSourceFile> files, const SAliasTable& table, std::vector<SSourceFile>& unmatched);

const char* GetMapTypeName(EMapType type);
EMapType    FindMapType(const std::string& name);
}
// End of Code Modification - Texture Toolkit Name Rules
