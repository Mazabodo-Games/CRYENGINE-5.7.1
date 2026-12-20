// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
// ProjectPackager — Native C++ Pak (ZIP) Creator
//
// CryPak uses classic ZIP archives. Minizip writes these without ZIP64 extensions.

#pragma once

#include <QString>
#include <QStringList>
#include <QMap>
#include <QAtomicInt>
#include <functional>

// -------------------------------------------------------------------------
// SFileMap: relative path -> absolute disk path, case-insensitive keys
// -------------------------------------------------------------------------
using SFileMap = QMap<QString, QString>;

// -------------------------------------------------------------------------
// CPakCreator
// Stateless helper class. All methods are static and thread-safe (read-only
// access to shared data, writes only to output pak paths).
// -------------------------------------------------------------------------
class CPakCreator
{
public:
	// Compression is chosen per asset category.
	enum class ECompression
	{
		NoCompression,
		Optimal,
	};

	// Source and filters for an asset category.
	struct SPakJob
	{
		QString       outputPakPath;
		const SFileMap* pSources;
		QStringList   includePatterns;
		QStringList   excludePatterns;
		ECompression  compression;
		QString       label;
	};

	// Collect all files from a directory into a relative->absolute map.
	static SFileMap CollectFilesFromDir(const QString& rootDir);

	// Create a single .pak (ZIP) file from a filtered SFileMap.
	// Returns number of files actually written (0 means no matching files).
	static int CreatePakFile(
		const QString&   outputPakPath,
		const SFileMap&  sources,
		const QStringList& includePatterns,
		const QStringList& excludePatterns,
		ECompression     compression,
		const QAtomicInt* pCancelFlag = nullptr);

	// Create size-split paks (1.9 GB limit per part).
	// Produces "BaseName.pak" if single part, or "BaseName-part0.pak", etc.
	static void CreateSplitPaks(
		const QString&   outputDir,
		const QString&   pakBaseName,
		const SFileMap&  sourceFiles,
		const QStringList& includePatterns,
		const QStringList& excludePatterns,
		ECompression     compression,
		const QAtomicInt* pCancelFlag,
		std::function<void(const QString&)> logFn,
		std::function<void(int, const QString&)> progressFn,
		float baseProgress,
		float maxProgress);

	// CryPak paths and filters are case-insensitive.
	static bool MatchesAnyPattern(const QString& relativePath, const QStringList& patterns);
	static bool MatchesGlobPattern(const QString& path, const QString& pattern);
	static bool WildcardMatch(const QString& text, const QString& pattern);

private:
	CPakCreator() = delete; // static only

	// Internal helper: walk directory recursively (safe, ignores errors)
	static void SafeGetFiles(const QString& rootPath, const QString& pattern, QStringList& outFiles);
};
