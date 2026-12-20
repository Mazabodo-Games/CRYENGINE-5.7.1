// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
// ProjectPackager — Native C++ Pak (ZIP) Creator Implementation
//
// Uses minizip (Code/SDKs/zlib-1.2.11/contrib/minizip/) for ZIP creation.

#include "StdAfx.h"
#include "PakCreator.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QTemporaryDir>
#include <QVector>
#include <stdexcept>

// ---- minizip includes (SDK headers included directly) ----
#pragma warning(push)
#pragma warning(disable: 4244 4100)
#include "../../../SDKs/zlib-1.2.11/contrib/minizip/zip.h"
#include "../../../SDKs/zlib-1.2.11/contrib/minizip/iowin32.h"
#pragma warning(pop)

// zlib header for Z_DEFLATED / Z_BEST_COMPRESSION etc.
#include "../../../SDKs/zlib-1.2.11/zlib.h"

// -------------------------------------------------------------------------
// Max size per split-pak part
// -------------------------------------------------------------------------
static const qint64 k_maxPartSize = 1900LL * 1024 * 1024;

// -------------------------------------------------------------------------
// Internal read-buffer size for streaming files into the zip
// -------------------------------------------------------------------------
static const int k_readBufSize = 64 * 1024; // 64 KB

// =========================================================================
// CollectFilesFromDir
// =========================================================================
SFileMap CPakCreator::CollectFilesFromDir(const QString& rootDir)
{
	SFileMap result;
	if (rootDir.isEmpty() || !QDir(rootDir).exists())
		return result;

	QDirIterator it(rootDir, QDir::Files | QDir::NoDotAndDotDot, QDirIterator::Subdirectories);
	while (it.hasNext())
	{
		it.next();
		QString absPath = it.filePath();
		QString rel = absPath.mid(rootDir.length());
		// Remove leading separator
		while (!rel.isEmpty() && (rel[0] == '/' || rel[0] == '\\'))
			rel = rel.mid(1);
		rel.replace('\\', '/');
		result.insert(rel.toLower(), absPath);
	}
	return result;
}

// =========================================================================
// WildcardMatch
// * matches any sequence of characters (including /)
// ? matches any single character
// =========================================================================
bool CPakCreator::WildcardMatch(const QString& text, const QString& pattern)
{
	int t = 0, p = 0;
	int starT = -1, starP = -1;
	const int tLen = text.length();
	const int pLen = pattern.length();

	while (t < tLen)
	{
		if (p < pLen && (pattern[p] == '?' || pattern[p] == text[t]))
		{
			t++; p++;
		}
		else if (p < pLen && pattern[p] == '*')
		{
			starP = p++;
			starT = t;
		}
		else if (starP >= 0)
		{
			p = starP + 1;
			t = ++starT;
		}
		else
		{
			return false;
		}
	}
	while (p < pLen && pattern[p] == '*')
		p++;
	return p == pLen;
}

// =========================================================================
// MatchesGlobPattern
// =========================================================================
bool CPakCreator::MatchesGlobPattern(const QString& path, const QString& patternIn)
{
	QString p = path;
	p.replace('\\', '/');
	p = p.toLower();
	p = p.remove(QRegExp("^/+"));

	QString pattern = patternIn;
	pattern.replace('\\', '/');
	pattern = pattern.toLower();
	pattern = pattern.remove(QRegExp("^/+"));

	// Special case: *.ext.* — matches split DDS files like texture.dds.0
	if (pattern.startsWith("*.") && pattern.endsWith(".*"))
	{
		QString mid = pattern.mid(1, pattern.length() - 2); // e.g. ".dds."
		QString fileName = p.contains('/') ? p.mid(p.lastIndexOf('/') + 1) : p;
		return fileName.contains(mid);
	}

	// Pattern without '/' → match against filename only
	if (!pattern.contains('/'))
	{
		QString fileName = p.contains('/') ? p.mid(p.lastIndexOf('/') + 1) : p;
		return WildcardMatch(fileName, pattern);
	}

	// Pattern with '/' → match against full relative path
	return WildcardMatch(p, pattern);
}

// =========================================================================
// MatchesAnyPattern
// =========================================================================
bool CPakCreator::MatchesAnyPattern(const QString& relativePath, const QStringList& patterns)
{
	for (const QString& pat : patterns)
	{
		if (MatchesGlobPattern(relativePath, pat.trimmed()))
			return true;
	}
	return false;
}

// =========================================================================
// CreatePakFile
// Opens a ZIP archive at outputPakPath, filters files from sources using
// include/exclude patterns, and writes them. Returns file count.
// Empty archives are skipped.
// =========================================================================
// Code Modification - Project Packager: Write classic ZIP PAKs through Qt so Unicode destinations and write failures are handled.
int CPakCreator::CreatePakFile(
	const QString& outputPakPath, const SFileMap& sources, const QStringList& includePatterns,
	const QStringList& excludePatterns, ECompression compression, const QAtomicInt* pCancelFlag)
{
	SFileMap selected;
	qint64 totalBytes = 0;
	for (auto it = sources.cbegin(); it != sources.cend(); ++it)
	{
		if (!MatchesAnyPattern(it.key(), includePatterns) || MatchesAnyPattern(it.key(), excludePatterns))
			continue;
		selected.insert(it.key(), it.value());
		totalBytes += QFileInfo(it.value()).size();
	}
	if (selected.isEmpty())
		return 0;
	if (totalBytes > k_maxPartSize || selected.size() > 60000)
		throw std::runtime_error(QString("PAK requires splitting: %1").arg(outputPakPath).toStdString());

	if (!QDir().mkpath(QFileInfo(outputPakPath).absolutePath()))
		throw std::runtime_error("Could not create the PAK output directory.");
	QTemporaryDir temporary(QFileInfo(outputPakPath).absolutePath() + "/.pak-XXXXXX");
	if (!temporary.isValid())
		throw std::runtime_error("Could not create a temporary PAK file.");
	const QString temporaryPath = QDir::toNativeSeparators(temporary.filePath("data.pak"));

	zlib_filefunc64_def fileFunctions;
	fill_win32_filefunc64W(&fileFunctions);
	zipFile zip = zipOpen2_64(temporaryPath.utf16(), APPEND_STATUS_CREATE, nullptr, &fileFunctions);
	if (!zip)
		throw std::runtime_error("Could not open the PAK for writing.");

	const bool compress = compression == ECompression::Optimal;
	const auto check = [&](bool condition, const QString& path)
	{
		if (!condition)
			throw std::runtime_error(QString("Could not write PAK entry or file: %1").arg(path).toStdString());
		if (pCancelFlag && pCancelFlag->loadAcquire())
			throw std::runtime_error("Cancelled by user.");
	};
	try
	{
		QByteArray buffer(k_readBufSize, 0);
		for (auto it = selected.cbegin(); it != selected.cend(); ++it)
		{
			QFile input(it.value());
			check(input.open(QIODevice::ReadOnly), input.fileName());
			const QByteArray name = it.key().toUtf8();
			zip_fileinfo info = {};
			info.tmz_date.tm_year = 1980;
			info.tmz_date.tm_mday = 1;
			check(zipOpenNewFileInZip64(zip, name.constData(), &info, nullptr, 0, nullptr, 0, nullptr,
				compress ? Z_DEFLATED : 0, compress ? Z_BEST_COMPRESSION : 0, 0) == ZIP_OK, input.fileName());
			for (;;)
			{
				const qint64 count = input.read(buffer.data(), buffer.size());
				check(count >= 0, input.fileName());
				if (count == 0)
					break;
				check(zipWriteInFileInZip(zip, buffer.constData(), static_cast<unsigned>(count)) == ZIP_OK, input.fileName());
			}
			check(zipCloseFileInZip(zip) == ZIP_OK, input.fileName());
		}
	}
	catch (...)
	{
		zipClose(zip, nullptr);
		throw;
	}
	check(zipClose(zip, nullptr) == ZIP_OK, outputPakPath);
	// Windows provides a same-directory atomic replacement even when the destination already exists.
	const QString nativeOutput = QDir::toNativeSeparators(outputPakPath);
	check(MoveFileExW(reinterpret_cast<LPCWSTR>(temporaryPath.utf16()),
		reinterpret_cast<LPCWSTR>(nativeOutput.utf16()), MOVEFILE_REPLACE_EXISTING) != FALSE, outputPakPath);
	return selected.size();
}
// End of Code Modification - Project Packager

// =========================================================================
// CreateSplitPaks
// - Single part (no size overflow) → "BaseName.pak"
// - Multiple parts               → "BaseName-part0.pak", "BaseName-part1.pak" …
// Max size per part: k_maxPartSize (1.9 GB)
// =========================================================================
void CPakCreator::CreateSplitPaks(
	const QString&    outputDir,
	const QString&    pakBaseName,
	const SFileMap&   sourceFiles,
	const QStringList& includePatterns,
	const QStringList& excludePatterns,
	ECompression      compression,
	const QAtomicInt* pCancelFlag,
	std::function<void(const QString&)> logFn,
	std::function<void(int, const QString&)> progressFn,
	float             baseProgress,
	float             maxProgress)
{
	// Collect eligible files with their sizes
	struct EligibleFile
	{
		QString rel;
		QString absPath;
		qint64  size;
	};
	QVector<EligibleFile> eligible;
	eligible.reserve(sourceFiles.size());

	for (auto it = sourceFiles.cbegin(); it != sourceFiles.cend(); ++it)
	{
		const QString& rel  = it.key();
		const QString& path = it.value();
		if (!MatchesAnyPattern(rel, includePatterns)) continue;
		if (MatchesAnyPattern(rel, excludePatterns))  continue;
		if (!QFile::exists(path))                     continue;
		qint64 sz = QFileInfo(path).size();
		if (sz > k_maxPartSize)
			throw std::runtime_error(QString("File exceeds a single CryPak part: %1").arg(path).toStdString());
		eligible.push_back({ rel, path, sz });
	}

	if (eligible.isEmpty())
	{
		if (logFn) logFn(QString("[Packing] %1: no files found, skipping.").arg(pakBaseName));
		return;
	}

	int partIndex        = 0;
	qint64 partSize      = 0;
	int totalFiles       = eligible.size();
	int processed        = 0;
	SFileMap currentPart;

	auto flushPart = [&](bool isLast)
	{
		// Naming: single part → "Name.pak", multi-part → "Name-partN.pak"
		QString partName;
		if (isLast && partIndex == 0)
			partName = QString("%1.pak").arg(pakBaseName);
		else
			partName = QString("%1-part%2.pak").arg(pakBaseName).arg(partIndex);

		QString fullPakPath = outputDir + "/" + partName;
		int cnt = CreatePakFile(fullPakPath, currentPart,
		                        QStringList{ "*" }, QStringList{},
		                        compression, pCancelFlag);

		if (logFn)
			logFn(QString("[Packing] %1 — %2 files (%3 MB)")
			      .arg(partName).arg(cnt).arg(partSize / (1024 * 1024)));

		if (progressFn)
		{
			int pct = (int)(baseProgress + ((float)processed / totalFiles) * maxProgress);
			progressFn(pct, QString("Packed: %1").arg(partName));
		}

		partIndex++;
		partSize = 0;
		currentPart.clear();
	};

	for (const EligibleFile& f : eligible)
	{
		if (pCancelFlag && pCancelFlag->load() != 0)
			break;

		// Flush current part if adding this file would exceed the limit
		if ((partSize + f.size > k_maxPartSize || currentPart.size() >= 60000) && !currentPart.isEmpty())
			flushPart(false);

		currentPart.insert(f.rel, f.absPath);
		partSize += f.size;
		processed++;
	}

	// Flush the last (or only) part
	if (!currentPart.isEmpty())
		flushPart(true);
}

// =========================================================================
// SafeGetFiles — helper (not used externally, kept for potential reuse)
// =========================================================================
void CPakCreator::SafeGetFiles(const QString& rootPath, const QString& pattern, QStringList& outFiles)
{
	QDir dir(rootPath);
	if (!dir.exists()) return;
	const QStringList entries = dir.entryList(QStringList{ pattern }, QDir::Files);
	for (const QString& e : entries)
		outFiles.append(dir.absoluteFilePath(e));
	const QStringList subDirs = dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot);
	for (const QString& sub : subDirs)
		SafeGetFiles(dir.absoluteFilePath(sub), pattern, outFiles);
}
