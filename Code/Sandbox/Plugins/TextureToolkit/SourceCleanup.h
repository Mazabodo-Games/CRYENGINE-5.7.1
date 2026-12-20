// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Source Cleanup: Move or delete consumed sources without ever losing one.
#pragma once

#include "Core/TextureTypes.h"

#include <QString>
#include <QStringList>

#include <vector>

namespace TextureToolkit
{
//! Backup root outside any project: <AppData>/TextureRecovery/TextureToolkit.
QString GetBackupRoot();

//! Makes one operation: SHA-256 verified backup of every file, then MoveToSourceFolder or Delete
//! with a staged removal that rolls back on failure. Files that are read-only, symbolic links or
//! outside allowedRoot are refused. overwritten lists existing outputs to back up before they are replaced.
class CCleanupOperation
{
public:
	explicit CCleanupOperation(const QString& allowedRoot);

	//! Secures a copy before anything is changed. False refuses the file.
	bool Backup(const QString& path, QString& error);
	//! Applies the policy to files already backed up.
	bool Apply(const QStringList& paths, ESourcePolicy policy, QStringList& done, QString& error);
	//! Writes the manifest that RestoreLastOperation reads.
	bool Commit(QString& error);

	//! Also accepts files below this folder (existing outputs in a destination outside the source tree).
	void AllowRoot(const QString& root);
	//! Remembers what was written over a backed up file, so restoring may replace exactly that content.
	void RecordReplacement(const QString& path);
	//! Same, ahead of the rename, from the staged file that is about to take the place of the original.
	bool ExpectReplacement(const QString& original, const QString& stagedFile, QString& error);
	//! Where the untouched content of a backed up file can still be read; empty when it was never secured.
	QString GetSecuredCopy(const QString& original) const;
	//! Puts one file back after a later step of the same operation failed.
	bool Revert(const QString& original, QString& error);

private:
	struct SEntry
	{
		QString original;
		QString backup;
		QString movedTo;
		QString hash;
		bool    removed = false;
		bool    createdCopy = false; //!< movedTo was made by this operation, not found there already.
		QString replacedHash;
	};

	const SEntry* FindEntry(const QString& original) const;
	bool          IsAllowed(const QString& path, QString& error) const;
	bool          SaveManifest(QString& error) const;
	bool          SaveAsLast(QString& error) const;

	QString              m_allowedRoot;
	QStringList          m_extraRoots;
	QString              m_folder;
	std::vector<SEntry>  m_entries;
};

//! Date and files of the operation RestoreLastOperation would undo, so the user can tell which one it is.
bool DescribeLastOperation(QString& when, QStringList& files, QString& error);

//! Puts back every file of the last committed operation. Existing different files are not overwritten.
bool RestoreLastOperation(QStringList& restored, QString& error);
}
// End of Code Modification - Texture Toolkit Source Cleanup
