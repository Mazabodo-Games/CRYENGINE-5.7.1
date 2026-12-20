// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Source Cleanup: Move or delete consumed sources without ever losing one.
// Order matters everywhere: copy and verify first, record the intention in the manifest, then rename.
#include "StdAfx.h"
#include "SourceCleanup.h"

#include <QtUtil.h>

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QUuid>

#include <algorithm>
#include <utility>

namespace TextureToolkit
{
namespace
{
const char* const kManifestName = "manifest.json";
const char* const kLastName = "last.txt";

QString HashFile(const QString& path)
{
	QFile file(path);
	QCryptographicHash hash(QCryptographicHash::Sha256);
	if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file))
		return QString();
	return QString::fromLatin1(hash.result().toHex());
}

QString NormalizedPath(const QString& path)
{
	return QDir::cleanPath(QFileInfo(QDir::fromNativeSeparators(path)).absoluteFilePath());
}

bool IsSamePath(const QString& first, const QString& second)
{
	return NormalizedPath(first).compare(NormalizedPath(second), Qt::CaseInsensitive) == 0;
}

QString ShortId()
{
	return QUuid::createUuid().toString().mid(1, 8);
}

//! A name in the folder that is free, or that already holds exactly this content.
QString FindMoveTarget(const QDir& folder, const QFileInfo& source, const QString& hash, bool& alreadyThere)
{
	alreadyThere = false;
	for (int index = 0; index < 1000; ++index)
	{
		const QString name = index == 0
		                     ? source.fileName()
		                     : QStringLiteral("%1 (%2).%3").arg(source.completeBaseName()).arg(index).arg(source.suffix());
		const QString target = folder.filePath(name);
		if (!QFileInfo::exists(target))
			return target;
		if (HashFile(target) == hash)
		{
			alreadyThere = true;
			return target;
		}
	}
	return QString();
}

//! Copies through a temporary name so that an interrupted restore never leaves a partial file.
bool CopyOver(const QString& source, const QString& target, const QString& hash, QString& error)
{
	if (!QDir().mkpath(QFileInfo(target).absolutePath()))
	{
		error = QStringLiteral("Cannot create the folder of %1.").arg(target);
		return false;
	}
	QFile input(source);
	QSaveFile output(target);
	if (!input.open(QIODevice::ReadOnly) || !output.open(QIODevice::WriteOnly))
	{
		error = QStringLiteral("Cannot copy %1 to %2.").arg(source, target);
		return false;
	}
	QByteArray buffer(1024 * 1024, Qt::Uninitialized);
	qint64 bytes = 0;
	while ((bytes = input.read(buffer.data(), buffer.size())) > 0)
	{
		if (output.write(buffer.constData(), bytes) != bytes)
			break;
	}
	if (bytes != 0 || !output.commit() || HashFile(target) != hash)
	{
		error = QStringLiteral("Cannot copy %1 to %2.").arg(source, target);
		return false;
	}
	return true;
}
} // namespace

QString GetBackupRoot()
{
	return QDir(QtUtil::GetAppDataFolder()).filePath("TextureRecovery/TextureToolkit");
}

CCleanupOperation::CCleanupOperation(const QString& allowedRoot)
	: m_allowedRoot(allowedRoot)
{
}

void CCleanupOperation::AllowRoot(const QString& root)
{
	if (!root.isEmpty() && !m_extraRoots.contains(root, Qt::CaseInsensitive))
		m_extraRoots << root;
}

const CCleanupOperation::SEntry* CCleanupOperation::FindEntry(const QString& original) const
{
	for (const SEntry& entry : m_entries)
	{
		if (IsSamePath(entry.original, original))
			return &entry;
	}
	return nullptr;
}

bool CCleanupOperation::IsAllowed(const QString& path, QString& error) const
{
	const QFileInfo info(path);
	if (!info.isFile())
	{
		error = QStringLiteral("%1 is not a file on disk.").arg(path);
		return false;
	}
	if (info.isSymLink())
	{
		error = QStringLiteral("%1 is a link and is never moved or replaced.").arg(path);
		return false;
	}
	if (!info.isWritable())
	{
		error = QStringLiteral("%1 is read-only.").arg(path);
		return false;
	}
	// Canonical paths, so that a linked folder cannot lead outside the allowed tree.
	const QString file = info.canonicalFilePath();
	QStringList roots = m_extraRoots;
	roots << m_allowedRoot;
	for (const QString& root : roots)
	{
		QString canonical = QFileInfo(root).canonicalFilePath();
		if (canonical.isEmpty())
			continue;
		if (!canonical.endsWith('/'))
			canonical += '/';
		if (file.startsWith(canonical, Qt::CaseInsensitive))
			return true;
	}
	error = QStringLiteral("%1 is outside %2.").arg(path, m_allowedRoot);
	return false;
}

bool CCleanupOperation::SaveManifest(QString& error) const
{
	QJsonArray entries;
	for (const SEntry& entry : m_entries)
	{
		QJsonObject object;
		object["original"] = entry.original;
		object["backup"] = entry.backup;
		object["movedTo"] = entry.movedTo;
		object["sha256"] = entry.hash;
		object["removed"] = entry.removed;
		object["createdCopy"] = entry.createdCopy;
		object["replacedSha256"] = entry.replacedHash;
		entries.append(object);
	}
	QJsonObject root;
	root["entries"] = entries;
	const QByteArray json = QJsonDocument(root).toJson();

	QSaveFile manifest(QDir(m_folder).filePath(kManifestName));
	if (!manifest.open(QIODevice::WriteOnly) || manifest.write(json) != json.size() || !manifest.commit())
	{
		error = QStringLiteral("Cannot write the backup manifest in %1.").arg(m_folder);
		return false;
	}
	return true;
}

bool CCleanupOperation::Backup(const QString& path, QString& error)
{
	error.clear();
	if (const SEntry* pEntry = FindEntry(path))
	{
		if (HashFile(pEntry->backup) == pEntry->hash)
			return true;
		error = QStringLiteral("The backup of %1 changed on disk.").arg(path);
		return false;
	}
	if (!IsAllowed(path, error))
		return false;

	if (m_folder.isEmpty())
	{
		const QString name = QDateTime::currentDateTime().toString("yyyyMMdd-HHmmss-zzz") + '-' + ShortId();
		m_folder = QDir(GetBackupRoot()).filePath(name);
	}
	// A backup inside the tree being cleaned would be scanned, compiled or packaged with it.
	const QString allowed = NormalizedPath(m_allowedRoot) + '/';
	if (NormalizedPath(m_folder).startsWith(allowed, Qt::CaseInsensitive))
	{
		error = QStringLiteral("The backup folder is inside %1.").arg(m_allowedRoot);
		return false;
	}

	SEntry entry;
	entry.original = NormalizedPath(path);
	const QString files = QDir(m_folder).filePath("files");
	// Short names keep deep source paths from exceeding the system path limit.
	entry.backup = QDir(files).filePath(QString::number(m_entries.size()) + '_' + QFileInfo(path).fileName());
	entry.hash = HashFile(entry.original);
	if (entry.hash.isEmpty() || !QDir().mkpath(files) || !QFile::copy(entry.original, entry.backup) || HashFile(entry.backup) != entry.hash)
	{
		error = QStringLiteral("Could not make a verified backup of %1.").arg(path);
		return false;
	}
	m_entries.push_back(entry);
	// Named as the last operation right away: a job that dies halfway must still be restorable.
	return SaveManifest(error) && (m_entries.size() > 1 || SaveAsLast(error));
}

bool CCleanupOperation::Apply(const QStringList& paths, ESourcePolicy policy, QStringList& done, QString& error)
{
	error.clear();
	if (policy == ESourcePolicy::Keep || paths.isEmpty())
		return true;

	// Everything is checked before the first file is touched.
	std::vector<SEntry*> selected;
	for (const QString& path : paths)
	{
		SEntry* pEntry = nullptr;
		for (SEntry& entry : m_entries)
		{
			if (IsSamePath(entry.original, path))
				pEntry = &entry;
		}
		if (!pEntry)
		{
			error = QStringLiteral("%1 was not backed up.").arg(path);
			return false;
		}
		if (pEntry->removed || std::find(selected.begin(), selected.end(), pEntry) != selected.end())
			continue;
		if (!IsAllowed(pEntry->original, error))
			return false;
		if (HashFile(pEntry->original) != pEntry->hash || HashFile(pEntry->backup) != pEntry->hash)
		{
			error = QStringLiteral("%1 changed since it was backed up.").arg(path);
			return false;
		}
		selected.push_back(pEntry);
	}

	std::vector<std::pair<QString, QString>> renamed; // original, new name
	QStringList stagedFiles;
	QStringList stagingFolders;
	const QString stagingName = ".texturetoolkit-removal-" + ShortId();
	bool failed = false;

	for (SEntry* pEntry : selected)
	{
		const QFileInfo source(pEntry->original);
		bool alreadyThere = false;
		QString target;
		if (policy == ESourcePolicy::MoveToSourceFolder)
		{
			const QDir folder(source.dir().filePath(kSourceFolderName));
			if (!folder.mkpath("."))
			{
				error = QStringLiteral("Cannot create %1.").arg(folder.path());
				failed = true;
				break;
			}
			target = FindMoveTarget(folder, source, pEntry->hash, alreadyThere);
			pEntry->movedTo = target;
			pEntry->createdCopy = !alreadyThere;
		}
		// Deletions, and sources whose identical copy is already stored, are staged first so they can be undone.
		if (policy == ESourcePolicy::Delete || alreadyThere)
		{
			const QDir staging(source.dir().filePath(stagingName));
			if (!staging.mkpath("."))
			{
				error = QStringLiteral("Cannot create %1.").arg(staging.path());
				failed = true;
				break;
			}
			if (!stagingFolders.contains(staging.path()))
				stagingFolders << staging.path();
			target = staging.filePath(source.fileName());
			stagedFiles << target;
		}
		if (target.isEmpty() || !SaveManifest(error) || !QFile::rename(pEntry->original, target))
		{
			if (error.isEmpty())
				error = QStringLiteral("Cannot move %1. It may be open in another program.").arg(pEntry->original);
			failed = true;
			break;
		}
		renamed.emplace_back(pEntry->original, target);
	}

	if (failed)
	{
		bool restored = true;
		for (auto it = renamed.rbegin(); it != renamed.rend(); ++it)
			restored = QFile::rename(it->second, it->first) && restored;
		for (SEntry* pEntry : selected)
		{
			if (QFileInfo::exists(pEntry->original))
			{
				pEntry->movedTo.clear();
				pEntry->createdCopy = false;
			}
		}
		if (!restored)
			error += QStringLiteral(" Some files could not be moved back; verified copies are in %1.").arg(m_folder);
		for (const QString& folder : stagingFolders)
			QDir().rmdir(folder); // Only succeeds when empty, so nothing is lost.
		QString manifestError;
		SaveManifest(manifestError);
		return false;
	}

	for (const QString& file : stagedFiles)
	{
		if (!QFile::remove(file))
			error = QStringLiteral("%1 could not be deleted and was left in place.").arg(file);
	}
	for (const QString& folder : stagingFolders)
		QDir().rmdir(folder);
	for (SEntry* pEntry : selected)
	{
		pEntry->removed = true;
		done << pEntry->original;
	}
	QString manifestError;
	if (!SaveManifest(manifestError))
		error = manifestError;
	return true;
}

void CCleanupOperation::RecordReplacement(const QString& path)
{
	for (SEntry& entry : m_entries)
	{
		if (IsSamePath(entry.original, path))
			entry.replacedHash = HashFile(entry.original);
	}
	QString error;
	SaveManifest(error);
}

bool CCleanupOperation::ExpectReplacement(const QString& original, const QString& stagedFile, QString& error)
{
	error.clear();
	for (SEntry& entry : m_entries)
	{
		if (!IsSamePath(entry.original, original))
			continue;
		entry.replacedHash = HashFile(stagedFile);
		return SaveManifest(error);
	}
	error = QStringLiteral("%1 was not backed up.").arg(original);
	return false;
}

QString CCleanupOperation::GetSecuredCopy(const QString& original) const
{
	const SEntry* pEntry = FindEntry(original);
	if (!pEntry)
		return QString();
	return !pEntry->movedTo.isEmpty() && QFileInfo(pEntry->movedTo).isFile() ? pEntry->movedTo : pEntry->backup;
}

bool CCleanupOperation::Revert(const QString& original, QString& error)
{
	error.clear();
	for (SEntry& entry : m_entries)
	{
		if (!IsSamePath(entry.original, original))
			continue;
		if (HashFile(entry.original) != entry.hash && !CopyOver(entry.backup, entry.original, entry.hash, error))
			return false;
		if (entry.createdCopy && HashFile(entry.movedTo) == entry.hash)
			QFile::remove(entry.movedTo);
		entry.movedTo.clear();
		entry.createdCopy = false;
		entry.removed = false;
		entry.replacedHash.clear();
		return SaveManifest(error);
	}
	error = QStringLiteral("%1 was not backed up.").arg(original);
	return false;
}

bool CCleanupOperation::Commit(QString& error)
{
	error.clear();
	// An operation that touched nothing must not replace the record of the previous one.
	if (m_entries.empty())
		return true;
	return SaveManifest(error) && SaveAsLast(error);
}

bool CCleanupOperation::SaveAsLast(QString& error) const
{
	const QByteArray name = QFileInfo(m_folder).fileName().toUtf8();
	QSaveFile last(QDir(GetBackupRoot()).filePath(kLastName));
	if (!last.open(QIODevice::WriteOnly) || last.write(name) != name.size() || !last.commit())
	{
		error = QStringLiteral("Cannot record the last operation in %1.").arg(GetBackupRoot());
		return false;
	}
	return true;
}

namespace
{
bool ReadLastManifest(QString& folder, QJsonArray& entries, QString& error)
{
	error.clear();
	const QDir root(GetBackupRoot());
	QFile last(root.filePath(kLastName));
	if (!last.open(QIODevice::ReadOnly))
	{
		error = QStringLiteral("There is no conversion to restore.");
		return false;
	}
	folder = root.filePath(QString::fromUtf8(last.readAll()).trimmed());
	QFile manifest(QDir(folder).filePath(kManifestName));
	if (!manifest.open(QIODevice::ReadOnly))
	{
		error = QStringLiteral("The manifest of the last conversion is missing in %1.").arg(folder);
		return false;
	}
	entries = QJsonDocument::fromJson(manifest.readAll()).object().value("entries").toArray();
	if (entries.isEmpty())
	{
		error = QStringLiteral("The manifest of the last conversion is damaged: %1.").arg(folder);
		return false;
	}
	return true;
}
} // namespace

bool DescribeLastOperation(QString& when, QStringList& files, QString& error)
{
	QString folder;
	QJsonArray entries;
	if (!ReadLastManifest(folder, entries, error))
		return false;
	// The folder name starts with the time stamp of the operation.
	const QDateTime time = QDateTime::fromString(QFileInfo(folder).fileName().left(15), "yyyyMMdd-HHmmss");
	when = time.toString("yyyy-MM-dd HH:mm:ss");
	files.clear();
	for (const QJsonValue& value : entries)
		files << QDir::toNativeSeparators(value.toObject().value("original").toString());
	return true;
}

bool RestoreLastOperation(QStringList& restored, QString& error)
{
	QString folder;
	QJsonArray entries;
	if (!ReadLastManifest(folder, entries, error))
		return false;

	QStringList problems;
	for (const QJsonValue& value : entries)
	{
		const QJsonObject object = value.toObject();
		const QString original = object.value("original").toString();
		const QString backup = object.value("backup").toString();
		const QString movedTo = object.value("movedTo").toString();
		const QString hash = object.value("sha256").toString();
		const QString replaced = object.value("replacedSha256").toString();
		const bool createdCopy = object.value("createdCopy").toBool();
		if (original.isEmpty() || hash.isEmpty())
			continue;

		if (QFileInfo::exists(original))
		{
			const QString current = HashFile(original);
			if (current != hash && (replaced.isEmpty() || current != replaced))
			{
				problems << QStringLiteral("%1 holds different content and was not overwritten (original at %2).").arg(original, backup);
				continue;
			}
			if (current == hash)
				continue; // Never left its place, or already restored.
		}

		const QString source = HashFile(backup) == hash ? backup : movedTo;
		QString copyError;
		if (HashFile(source) != hash || !CopyOver(source, original, hash, copyError))
		{
			problems << (copyError.isEmpty() ? QStringLiteral("No intact copy of %1 was found.").arg(original) : copyError);
			continue;
		}
		if (createdCopy && !movedTo.isEmpty() && HashFile(movedTo) == hash)
			QFile::remove(movedTo);
		restored << original;
	}

	error = problems.join('\n');
	return problems.isEmpty();
}
}
// End of Code Modification - Texture Toolkit Source Cleanup
