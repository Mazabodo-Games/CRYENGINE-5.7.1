// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Name Rules: Decide the map type from a file name and group files into sets.
#include "NameClassifier.h"

#include <algorithm>
#include <set>

namespace TextureToolkit
{
namespace
{
// "ambient_occlusion_roughness_metallic" is four tokens; a little slack for longer user entries.
const size_t kMaxAliasTokens = 6;
const size_t kMaxMarkerTokens = 3;

struct SToken
{
	std::string text;  // Lower case.
	size_t      begin;
	size_t      end;
};

enum class ECharClass
{
	Separator,
	Lower,
	Upper,
	Digit
};

ECharClass GetCharClass(char c)
{
	const unsigned char u = static_cast<unsigned char>(c);
	// UTF-8 multi byte sequences must never be cut, so they behave like lower case letters.
	if (u >= 0x80 || (u >= 'a' && u <= 'z'))
		return ECharClass::Lower;
	if (u >= 'A' && u <= 'Z')
		return ECharClass::Upper;
	if (u >= '0' && u <= '9')
		return ECharClass::Digit;
	return ECharClass::Separator;
}

bool IsLetterClass(ECharClass c)
{
	return c == ECharClass::Lower || c == ECharClass::Upper;
}

std::string ToLower(const std::string& text)
{
	std::string result = text;
	for (char& c : result)
	{
		if (c >= 'A' && c <= 'Z')
			c = static_cast<char>(c - 'A' + 'a');
	}
	return result;
}

// End of a token that starts with digits and must stay whole ("4k", "16bit", "2048x2048"), 0 otherwise.
size_t GetNumericSuffixEnd(const std::string& stem, size_t digitsEnd)
{
	const size_t size = stem.size();
	const std::string rest = ToLower(stem.substr(digitsEnd, 3));
	if (rest == "bit")
		return digitsEnd + 3;
	if (!rest.empty() && rest[0] == 'k' && (digitsEnd + 1 >= size || GetCharClass(stem[digitsEnd + 1]) != ECharClass::Lower))
		return digitsEnd + 1;
	if (!rest.empty() && rest[0] == 'x' && digitsEnd + 1 < size && GetCharClass(stem[digitsEnd + 1]) == ECharClass::Digit)
	{
		size_t end = digitsEnd + 1;
		while (end < size && GetCharClass(stem[end]) == ECharClass::Digit)
			++end;
		return end;
	}
	return 0;
}

std::vector<SToken> Tokenize(const std::string& stem)
{
	std::vector<SToken> tokens;
	const size_t size = stem.size();
	size_t i = 0;
	while (i < size)
	{
		const ECharClass first = GetCharClass(stem[i]);
		if (first == ECharClass::Separator)
		{
			++i;
			continue;
		}

		size_t end = i + 1;
		if (first == ECharClass::Digit)
		{
			while (end < size && GetCharClass(stem[end]) == ECharClass::Digit)
				++end;
			const size_t suffixEnd = GetNumericSuffixEnd(stem, end);
			if (suffixEnd != 0)
				end = suffixEnd;
		}
		else
		{
			while (end < size)
			{
				const ECharClass current = GetCharClass(stem[end]);
				const ECharClass previous = GetCharClass(stem[end - 1]);
				if (!IsLetterClass(current))
					break;
				// "baseColor" splits before "Color".
				if (current == ECharClass::Upper && previous == ECharClass::Lower)
					break;
				// "ORMMap" splits before "Map".
				if (current == ECharClass::Upper && previous == ECharClass::Upper && end + 1 < size && GetCharClass(stem[end + 1]) == ECharClass::Lower)
					break;
				++end;
			}
		}

		tokens.push_back({ ToLower(stem.substr(i, end - i)), i, end });
		i = end;
	}
	return tokens;
}

bool Contains(const std::vector<std::string>& list, const std::string& value)
{
	return std::find(list.begin(), list.end(), value) != list.end();
}

std::string JoinTokens(const std::vector<SToken>& tokens, size_t first, size_t last)
{
	std::string joined;
	for (size_t i = first; i < last; ++i)
		joined += tokens[i].text;
	return joined;
}

int GetResolutionValue(const std::string& token)
{
	static const struct { const char* name; int value; } kResolutions[] =
	{
		{ "1k", 1024 }, { "2k", 2048 }, { "4k", 4096 }, { "8k", 8192 }, { "16k", 16384 },
		{ "512", 512 }, { "1024", 1024 }, { "2048", 2048 }, { "4096", 4096 }, { "8192", 8192 }
	};
	for (const auto& resolution : kResolutions)
	{
		if (token == resolution.name)
			return resolution.value;
	}
	// "2048x2048"
	const size_t x = token.find('x');
	if (x != std::string::npos && x >= 3 && token.size() > x + 3 && token.find_first_not_of("0123456789x") == std::string::npos)
		return GetResolutionValue(token.substr(0, x));
	return 0;
}

// 1024 is also inside the tile range but is far more often a resolution, so it is excluded.
bool IsUdimTile(const std::string& token)
{
	return token.size() == 4 && token.find_first_not_of("0123456789") == std::string::npos
	       && token >= "1001" && token <= "1099" && GetResolutionValue(token) == 0;
}

// Number of tokens ending at 'end' that form a marker, 0 when none. Normal map markers set the flags.
size_t MatchMarker(const std::vector<SToken>& tokens, size_t end, const SAliasTable& table, bool& openGl, bool& directX)
{
	for (size_t length = (std::min)(kMaxMarkerTokens, end); length > 0; --length)
	{
		const std::string joined = JoinTokens(tokens, end - length, end);
		if (Contains(table.openGlNormalMarkers, joined))
		{
			openGl = true;
			return length;
		}
		if (Contains(table.directXNormalMarkers, joined))
		{
			directX = true;
			return length;
		}
		if (Contains(table.ignoredMarkers, joined))
			return length;
	}
	return GetResolutionValue(tokens[end - 1].text) != 0 ? 1 : 0;
}

// Trailing tokens that tell variants of one asset apart ("01", "VAR2", "v3") are collected for the base.
// A level of detail ("LOD0") and the bit depth written against the type ("NRM16") are not part of it.
// Returns the number of tokens taken, 0 when the name does not end in such a number.
size_t MatchVariant(const std::string& stem, const std::vector<SToken>& tokens, size_t end, std::string& variant, int& lod)
{
	const SToken& number = tokens[end - 1];
	if (number.text.size() > 3 || number.text.find_first_not_of("0123456789") != std::string::npos)
		return 0;

	const std::string prefix = end >= 2 ? tokens[end - 2].text : std::string();
	if (prefix == "lod")
	{
		lod = std::stoi(number.text);
		return 2;
	}
	size_t first = end - 1;
	if (prefix == "var" || prefix == "v")
		first = end - 2;
	else if (number.text == "16" && number.begin > 0 && IsLetterClass(GetCharClass(stem[number.begin - 1])))
		return 1;
	variant = "_" + stem.substr(tokens[first].begin, number.end - tokens[first].begin) + variant;
	return end - first;
}

std::string MakeKey(const std::string& base)
{
	std::string key = ToLower(base);
	for (char& c : key)
	{
		if (c == '-' || c == '.' || c == ' ')
			c = '_';
	}
	return key;
}

bool EndsWithAny(const std::string& text, const std::vector<std::string>& endings)
{
	for (const std::string& ending : endings)
	{
		if (text.size() > ending.size() && text.compare(text.size() - ending.size(), ending.size(), ending) == 0)
			return true;
	}
	return false;
}

SClassifiedName MakeUnknown(const std::string& stem)
{
	SClassifiedName name;
	name.stem = stem;
	name.base = stem;
	name.key = MakeKey(stem);
	return name;
}

// Every alias ending the name, longest first. Several entries mean a compound is ambiguous
// ("rusty_metal_roughness"), which only the neighbouring files can settle.
std::vector<SClassifiedName> FindCandidates(const std::string& stem, const SAliasTable& table)
{
	std::vector<SClassifiedName> candidates;
	const std::vector<SToken> tokens = Tokenize(stem);

	bool openGl = false;
	bool directX = false;
	std::string tile;
	std::string variant;
	int lod = 0;
	std::vector<std::pair<const SAlias*, size_t>> matches;

	size_t end = tokens.size();
	while (end > 0)
	{
		// Aliases are tried before markers so that a name ending in a marker word can still be an alias.
		for (size_t length = (std::min)(kMaxAliasTokens, end); length > 0; --length)
		{
			const std::string joined = JoinTokens(tokens, end - length, end);
			for (const SAlias& alias : table.aliases)
			{
				if (alias.token == joined)
				{
					matches.emplace_back(&alias, end - length);
					break;
				}
			}
		}
		if (!matches.empty())
			break;

		const size_t marker = MatchMarker(tokens, end, table, openGl, directX);
		if (marker != 0)
		{
			end -= marker;
		}
		else if (tile.empty() && IsUdimTile(tokens[end - 1].text))
		{
			const size_t begin = tokens[end - 1].begin;
			const bool hasSeparator = begin > 0 && GetCharClass(stem[begin - 1]) == ECharClass::Separator;
			tile = std::string(1, hasSeparator ? stem[begin - 1] : '_') + tokens[end - 1].text;
			--end;
		}
		else
		{
			const size_t taken = MatchVariant(stem, tokens, end, variant, lod);
			if (taken == 0)
				break;
			end -= taken;
		}
	}

	for (const auto& match : matches)
	{
		const SAlias& alias = *match.first;
		bool matchOpenGl = openGl;
		bool matchDirectX = directX;

		size_t kept = match.second;
		while (kept > 0)
		{
			const size_t marker = MatchMarker(tokens, kept, table, matchOpenGl, matchDirectX);
			if (marker == 0)
				break;
			kept -= marker;
		}

		SClassifiedName name;
		name.stem = stem;
		// A name that is only a type keeps an empty base: the folder names the asset.
		name.base = kept > 0 ? stem.substr(0, tokens[kept - 1].end) + variant : std::string();
		name.lod = lod;
		if (!tile.empty())
			name.base += name.base.empty() ? tile.substr(1) : tile;
		name.key = MakeKey(name.base);
		name.matchedAlias = alias.token;
		name.type = alias.type;
		name.layout = alias.layout;
		name.standardOutput = alias.standardOutput;
		// Single word forms such as "normalgl" carry the marker inside the alias itself.
		name.openGlNormal = matchOpenGl || (alias.type == EMapType::Normal && EndsWithAny(alias.token, table.openGlNormalMarkers));
		name.directXNormal = matchDirectX || (alias.type == EMapType::Normal && EndsWithAny(alias.token, table.directXNormalMarkers));
		candidates.push_back(name);
	}
	return candidates;
}

std::string GetStem(const std::string& path)
{
	const size_t slash = path.find_last_of("/\\");
	std::string name = slash == std::string::npos ? path : path.substr(slash + 1);
	const size_t dot = name.find_last_of('.');
	if (dot != std::string::npos && dot > 0)
		name.resize(dot);
	return name;
}

std::string MakeFolderKey(const std::string& folder)
{
	std::string key = ToLower(folder);
	std::replace(key.begin(), key.end(), '\\', '/');
	while (!key.empty() && key.back() == '/')
		key.pop_back();
	return key;
}

std::string GetFolderName(std::string folder)
{
	while (!folder.empty() && (folder.back() == '/' || folder.back() == '\\'))
		folder.pop_back();
	const size_t slash = folder.find_last_of("/\\");
	return slash == std::string::npos ? folder : folder.substr(slash + 1);
}

int GetStemResolution(const std::string& stem)
{
	int resolution = 0;
	for (const SToken& token : Tokenize(stem))
		resolution = (std::max)(resolution, GetResolutionValue(token.text));
	return resolution;
}

// Which of two files of the same type represents the set.
bool IsBetterSource(const SSourceFile& a, const SSourceFile& b)
{
	// An engine ready name beside a plain source is normally the result of an earlier conversion;
	// feeding it back would apply metallic and occlusion twice.
	if (a.name.standardOutput != b.name.standardOutput)
		return !a.name.standardOutput;
	if (a.name.lod != b.name.lod)
		return a.name.lod < b.name.lod;
	if (a.name.type == EMapType::Normal)
	{
		const auto rank = [](const SClassifiedName& name) { return name.directXNormal ? 2 : (name.openGlNormal ? 0 : 1); };
		if (rank(a.name) != rank(b.name))
			return rank(a.name) > rank(b.name);
	}
	// Same reason as above when both names look engine ready: the written file is always a TIFF.
	const bool aTiff = a.extension == "tif" || a.extension == "tiff";
	const bool bTiff = b.extension == "tif" || b.extension == "tiff";
	if (a.name.standardOutput && aTiff != bTiff)
		return !aTiff;
	if (a.modified != b.modified)
		return a.modified > b.modified;
	const int aResolution = GetStemResolution(a.name.stem);
	const int bResolution = GetStemResolution(b.name.stem);
	if (aResolution != bResolution)
		return aResolution > bResolution;
	if (a.name.stem.size() != b.name.stem.size())
		return a.name.stem.size() > b.name.stem.size();
	return a.path > b.path;
}

bool LayoutProvides(const SChannelLayout& layout, EMapType type)
{
	return std::find(layout.channel, layout.channel + 4, type) != layout.channel + 4;
}

// Whether the set already has the information a map of this type would bring.
bool HasInformation(const STextureSet& set, EMapType type)
{
	// Gloss and roughness describe the same property, so either one fills the place.
	const bool isSmoothness = type == EMapType::Glossiness || type == EMapType::Roughness;
	if (set.maps.count(type) != 0)
		return true;
	if (isSmoothness && (set.maps.count(EMapType::Glossiness) != 0 || set.maps.count(EMapType::Roughness) != 0))
		return true;

	const auto packed = set.maps.find(EMapType::Packed);
	if (packed == set.maps.end())
		return false;
	const SChannelLayout& layout = packed->second.name.layout;
	if (isSmoothness)
		return LayoutProvides(layout, EMapType::Glossiness) || LayoutProvides(layout, EMapType::Roughness);
	return LayoutProvides(layout, type);
}

// A packed image wins over separate maps of the data it holds, as the packing workflow expects.
void DropMapsCoveredByPacked(STextureSet& set)
{
	const auto packed = set.maps.find(EMapType::Packed);
	if (packed == set.maps.end())
		return;
	const SChannelLayout layout = packed->second.name.layout;
	const std::string packedStem = packed->second.name.stem;

	const bool smoothness = LayoutProvides(layout, EMapType::Glossiness) || LayoutProvides(layout, EMapType::Roughness);
	const EMapType types[] = { EMapType::AmbientOcclusion, EMapType::Roughness, EMapType::Glossiness,
		                         EMapType::Metallic, EMapType::Opacity, EMapType::Height };
	for (const EMapType type : types)
	{
		const bool isSmoothness = type == EMapType::Roughness || type == EMapType::Glossiness;
		if (!(isSmoothness ? smoothness : LayoutProvides(layout, type)))
			continue;
		const auto separate = set.maps.find(type);
		if (separate != set.maps.end())
		{
			set.warnings.push_back("'" + separate->second.name.stem + "' ignored: the packed map '" + packedStem + "' provides it.");
			set.maps.erase(separate);
		}
	}
}

bool HasAlbedo(const STextureSet& set)
{
	if (set.maps.count(EMapType::Albedo) != 0)
		return true;
	const auto packed = set.maps.find(EMapType::Packed);
	return packed != set.maps.end() && LayoutProvides(packed->second.name.layout, EMapType::Albedo);
}

// Keys obtained by cutting the last _Segment again and again, nearest first. A tile number is kept.
std::vector<std::string> GetSharedKeys(std::string key)
{
	std::string tile;
	if (key.size() > 5 && key[key.size() - 5] == '_' && IsUdimTile(key.substr(key.size() - 4)))
	{
		tile = key.substr(key.size() - 5);
		key.resize(key.size() - 5);
	}

	std::vector<std::string> keys;
	for (size_t underscore = key.find_last_of('_'); underscore != std::string::npos && underscore > 0; underscore = key.find_last_of('_'))
	{
		key.resize(underscore);
		// A bare asset prefix names no asset.
		if (key != "t" && key != "tx" && key != "m")
			keys.push_back(key + tile);
	}
	return keys;
}

const char* const kMapTypeNames[] =
{
	"Unknown", "Albedo", "Specular", "Glossiness", "Roughness", "Metallic", "Normal", "Height", "Bump",
	"AmbientOcclusion", "Opacity", "Emissive", "SubSurface", "Translucency", "Detail", "Packed"
};
static_assert(sizeof(kMapTypeNames) / sizeof(kMapTypeNames[0]) == static_cast<size_t>(EMapType::Count), "One name per map type.");
} // namespace

std::vector<std::string> TokenizeName(const std::string& stem)
{
	std::vector<std::string> result;
	for (const SToken& token : Tokenize(stem))
		result.push_back(token.text);
	return result;
}

std::string NormalizeToken(const std::string& text)
{
	std::string result;
	for (const char c : text)
	{
		if (GetCharClass(c) != ECharClass::Separator)
			result += c;
	}
	return ToLower(result);
}

SClassifiedName ClassifyName(const std::string& stem, const SAliasTable& table)
{
	const std::vector<SClassifiedName> candidates = FindCandidates(stem, table);
	return candidates.empty() ? MakeUnknown(stem) : candidates.front();
}

std::vector<STextureSet> GroupTextureSets(std::vector<SSourceFile> files, const SAliasTable& table, std::vector<SSourceFile>& unmatched)
{
	// A fixed order makes the result independent of how the folder was enumerated.
	std::sort(files.begin(), files.end(), [](const SSourceFile& a, const SSourceFile& b) { return a.path < b.path; });

	std::vector<std::vector<SClassifiedName>> candidates;
	std::vector<std::string> folderKeys;
	std::map<std::pair<std::string, std::string>, std::vector<size_t>> primaryKeys;
	for (size_t i = 0; i < files.size(); ++i)
	{
		candidates.push_back(FindCandidates(GetStem(files[i].path), table));
		folderKeys.push_back(MakeFolderKey(files[i].folder));
		if (!candidates[i].empty())
			primaryKeys[std::make_pair(folderKeys[i], candidates[i].front().key)].push_back(i);
	}

	// Whether another file of the same folder uses this base.
	const auto hasCompanion = [&](size_t file, const std::string& key)
	{
		const auto found = primaryKeys.find(std::make_pair(folderKeys[file], key));
		if (found == primaryKeys.end())
			return false;
		return std::any_of(found->second.begin(), found->second.end(), [file](size_t other) { return other != file; });
	};

	std::map<std::pair<std::string, std::string>, STextureSet> sets;
	for (size_t i = 0; i < files.size(); ++i)
	{
		SSourceFile& file = files[i];
		const std::string stem = GetStem(file.path);
		file.name = MakeUnknown(stem);

		if (!candidates[i].empty())
		{
			size_t chosen = 0;
			bool companion = hasCompanion(i, candidates[i][0].key);
			for (size_t c = 1; !companion && c < candidates[i].size(); ++c)
			{
				if (hasCompanion(i, candidates[i][c].key))
				{
					chosen = c;
					companion = true;
				}
			}

			const SClassifiedName& name = candidates[i][chosen];
			// One letter suffixes are too weak alone, and a name that other files use as their base
			// ("painted_metal" beside "painted_metal_normal") is the asset name, not a suffix.
			if (companion || (name.matchedAlias.size() > 1 && !hasCompanion(i, MakeKey(stem))))
				file.name = name;
		}

		if (file.name.type == EMapType::Unknown)
		{
			unmatched.push_back(file);
			continue;
		}

		// "albedo.png" and friends: the folder names the asset.
		const std::string base = file.name.base.empty() ? GetFolderName(file.folder) : file.name.base;
		const std::string key = file.name.base.empty() ? MakeKey(base) : file.name.key;

		STextureSet& set = sets[std::make_pair(folderKeys[i], key)];
		if (set.maps.empty())
		{
			set.folder = file.folder;
			set.base = base;
			set.key = key;
		}

		const auto existing = set.maps.find(file.name.type);
		if (existing == set.maps.end())
		{
			set.maps.emplace(file.name.type, file);
		}
		else
		{
			const bool replace = IsBetterSource(file, existing->second);
			const std::string winner = replace ? file.path : existing->second.path;
			const std::string loser = replace ? existing->second.path : file.path;
			set.warnings.push_back(std::string("Two ") + GetMapTypeName(file.name.type) + " files: using '" + winner + "', ignoring '" + loser + "'.");
			if (replace)
				existing->second = file;
		}
		const auto albedo = set.maps.find(EMapType::Albedo);
		if (albedo != set.maps.end() && !albedo->second.name.base.empty())
			set.base = albedo->second.name.base;
	}

	for (auto& entry : sets)
		DropMapsCoveredByPacked(entry.second);

	// "_a" means opacity beside a colour map. A set without one, and whose maps no colour variant shares,
	// uses that file as its colour map.
	for (auto& entry : sets)
	{
		STextureSet& set = entry.second;
		const auto opacity = set.maps.find(EMapType::Opacity);
		if (HasAlbedo(set) || opacity == set.maps.end() || opacity->second.name.matchedAlias != "a")
			continue;
		const bool sharedByVariants = std::any_of(sets.begin(), sets.end(), [&entry](const std::pair<const std::pair<std::string, std::string>, STextureSet>& other)
		{
			if (other.first.first != entry.first.first || !HasAlbedo(other.second))
				return false;
			const std::vector<std::string> keys = GetSharedKeys(other.second.key);
			return std::find(keys.begin(), keys.end(), entry.second.key) != keys.end();
		});
		if (sharedByVariants)
			continue;
		SSourceFile colour = opacity->second;
		colour.name.type = EMapType::Albedo;
		set.maps.erase(opacity);
		set.maps.emplace(EMapType::Albedo, colour);
	}

	// Colour variants borrow the maps of a shorter base. Maps are copied, never moved, and a set's own map is kept.
	std::set<std::string> borrowed;
	for (auto& entry : sets)
	{
		STextureSet& set = entry.second;
		if (!HasAlbedo(set))
			continue;

		for (const std::string& key : GetSharedKeys(set.key))
		{
			const auto donor = sets.find(std::make_pair(entry.first.first, key));
			if (donor == sets.end())
				continue;

			// The packed map goes first so that it also decides which separate maps are still wanted.
			std::vector<EMapType> types = { EMapType::Packed };
			for (const auto& map : donor->second.maps)
			{
				if (map.first != EMapType::Packed && map.first != EMapType::Albedo)
					types.push_back(map.first);
			}
			for (const EMapType type : types)
			{
				const auto map = donor->second.maps.find(type);
				if (map == donor->second.maps.end())
					continue;
				const bool present = type == EMapType::Packed
				                     ? set.maps.count(type) != 0 || LayoutProvides(map->second.name.layout, EMapType::Albedo)
				                     : HasInformation(set, type);
				if (present)
					continue;
				set.maps.emplace(type, map->second);
				borrowed.insert(map->second.path);
			}
		}
		DropMapsCoveredByPacked(set);
	}

	std::vector<STextureSet> result;
	for (auto& entry : sets)
	{
		STextureSet& set = entry.second;
		if (!HasAlbedo(set))
		{
			// What a variant already borrowed is not converted a second time on its own.
			for (auto map = set.maps.begin(); map != set.maps.end(); )
			{
				if (borrowed.count(map->second.path) != 0)
					map = set.maps.erase(map);
				else
					++map;
			}
		}

		const auto specular = set.maps.find(EMapType::Specular);
		if (specular != set.maps.end() && specular->second.name.standardOutput && HasInformation(set, EMapType::Metallic))
		{
			set.warnings.push_back("'" + specular->second.name.stem + "' ignored: the specular map is rebuilt from the metallic map.");
			set.maps.erase(specular);
		}

		if (!set.maps.empty())
			result.push_back(std::move(set));
	}
	return result;
}

const char* GetMapTypeName(EMapType type)
{
	const int index = static_cast<int>(type);
	return index >= 0 && index < static_cast<int>(EMapType::Count) ? kMapTypeNames[index] : kMapTypeNames[0];
}

EMapType FindMapType(const std::string& name)
{
	const std::string wanted = NormalizeToken(name);
	for (int i = 0; i < static_cast<int>(EMapType::Count); ++i)
	{
		if (NormalizeToken(kMapTypeNames[i]) == wanted)
			return static_cast<EMapType>(i);
	}
	return EMapType::Unknown;
}
}
// End of Code Modification - Texture Toolkit Name Rules
