// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit DDS Export: Turn compiled textures, also from packages, into editable TIFFs.
#pragma once

#include "SourceCleanup.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <set>

namespace TextureToolkit
{
struct SDdsExportOptions
{
	QString outputFolder;           //!< Empty: beside the DDS (not allowed for files inside a package).
	bool    splitChannels = false;  //!< _ddna to _normal + _gloss, _displ to _height.
	bool    overwrite = false;
};

struct SDdsExportResult
{
	QString     source;
	QStringList written;
	QString     error;
};

//! Never changes the DDS or its metadata. Main thread.
SDdsExportResult ExportDds(const QString& ddsPath, const SDdsExportOptions& options);

//! Several exports as one operation: replaced files are backed up so that Restore Last brings them all back,
//! and two textures of the batch can never be written to the same file.
class CDdsExportBatch
{
public:
	CDdsExportBatch();
	SDdsExportResult Export(const QString& ddsPath, const SDdsExportOptions& options);
	bool             Commit(QString& error);

private:
	CCleanupOperation m_operation;
	std::set<QString> m_targets; //!< Case folded paths written so far.
};

QJsonObject DdsExportToJson(const SDdsExportResult& result);
}
// End of Code Modification - Texture Toolkit DDS Export
