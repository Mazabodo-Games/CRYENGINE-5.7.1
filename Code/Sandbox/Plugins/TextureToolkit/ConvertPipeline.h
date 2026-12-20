// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Conversion: Scan a folder, plan the sets and write the engine textures.
#pragma once

#include "Core/NameClassifier.h"

#include <QJsonObject>
#include <QString>
#include <QStringList>

#include <vector>

namespace TextureToolkit
{
enum class ESetStatus
{
	Planned = 0,
	Converted,
	Skipped,
	Failed
};

struct SPlannedOutput
{
	QString  path;
	QString  preset;
	EMapType type = EMapType::Unknown;
	bool     exists = false;
};

struct SSetPlan
{
	STextureSet                 set;
	std::vector<SPlannedOutput> outputs;
	QStringList                 sources;  //!< Files this set consumes.
	QStringList                 warnings;
	QString                     error;
	ESetStatus                  status = ESetStatus::Planned;
	bool                        keepSources = false; //!< An output was left alone, so no file of the set may move.
	bool                        nothingToDo = false; //!< Skipped because everything already exists as intended.
};

struct SConvertReport
{
	QString               sourceFolder;
	QString               destinationFolder;
	bool                  dryRun = true;
	bool                  cancelled = false;
	std::vector<SSetPlan> sets;
	QStringList           unmatched;
	QStringList           movedSources;
	QString               error;

	int Count(ESetStatus status) const;
};

//! Reads names only; writes nothing. An empty destination means beside each source.
SConvertReport PlanFolder(const QString& sourceFolder, const QString& destinationFolder, const SConvertOptions& options);

//! Converts the planned sets on the calling thread (use Tasks::RunInBackground from the UI),
//! then applies the source policy to the files of the sets that succeeded and are not shared with a failed one.
void ExecutePlan(SConvertReport& report, const SConvertOptions& options);

QJsonObject ReportToJson(const SConvertReport& report);
bool        WriteReportCsv(const SConvertReport& report, const QString& path, QString& error);
}
// End of Code Modification - Texture Toolkit Conversion
