// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

#pragma once

// Code Modification - Engine Project List: Shared by the GameLauncher and Sandbox so both compute the same identity.
// Every engine copy keeps its own list of remembered projects. The identity comes from the engine root folder (the
// folder that holds cryengine.cryengine), so two copies built from the same source with the same version number,
// a renamed folder or the same folder name on another drive never share or overwrite each other's list.

#include <cstdint>
#include <cstdio>
#include <string>

// Normalized form of the engine root: forward slashes, ASCII lower case (Windows paths are case-insensitive)
// and no trailing slash, so "E:\CRYENGINE-5.7.1\" and "e:/cryengine-5.7.1" give the same identity.
inline std::string NormalizeEngineRootForProjectList(const char* szUtf8EngineRoot)
{
	std::string normalized = szUtf8EngineRoot != nullptr ? szUtf8EngineRoot : "";
	for (char& c : normalized)
	{
		if (c == '\\')
			c = '/';
		else if (c >= 'A' && c <= 'Z')
			c = static_cast<char>(c - 'A' + 'a');
	}
	while (normalized.size() > 1 && normalized.back() == '/')
		normalized.pop_back();
	return normalized;
}

// 32-bit FNV-1a of the normalized UTF-8 root, written as 8 lower-case hex digits. A short stable hash keeps the
// registry key and folder names valid and free of the path characters that are not allowed there.
inline std::string GetEngineProjectListId(const char* szUtf8EngineRoot)
{
	const std::string normalized = NormalizeEngineRootForProjectList(szUtf8EngineRoot);
	uint32_t hash = 2166136261u;
	for (const char c : normalized)
	{
		hash ^= static_cast<uint8_t>(c);
		hash *= 16777619u;
	}

	char szId[9] = {};
	snprintf(szId, sizeof(szId), "%08x", hash);
	return szId;
}
// End of Code Modification - Engine Project List
