// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Bridge Export Tool Import: Builds engine assets from the meshes and materials a DCC sends and
// places them in the open level. Runs only on the editor thread.
#pragma once

#include <QJsonObject>
#include <QJsonArray> // Bridge Export Tool LODs
#include <vector>

namespace CBridgeImporter
{
//! Handles a "send_props" request: one static asset (.cgf + .mtl) per object, then optional placement in front of
//! the camera inside a single undo step. Texture conversion is queued right after, so the model shows first.
QJsonObject ImportProps(const QJsonObject& request, const std::vector<uint8>& blob);

//! Same request read from a debug package written by a DCC (JSON header line + binary blob). Used by tests that run
//! without a DCC; returns the reply as JSON text.
QString     ImportPackage(const QString& packagePath);

// Code Modification - Bridge Export Tool Offline Compile: Models exported while no Sandbox was open have their .cgf and
// .mtl written by the Resource Compiler; their textures are converted and linked here, with the Texture Toolkit, the
// next time Sandbox opens that project. Jobs of other projects are left for their own Sandbox.
void        RunPendingTextureJobs();
// End of Code Modification - Bridge Export Tool Offline Compile

// Code Modification - Bridge Export Tool LODs: LOD files (<name>_lod1..5.cgf) are built after the reply, one job at a
// time on the editor thread, after any pending texture conversion (the bakes read the converted textures).
//! Queues a LOD job for an absolute .cgf path; lodsJson is options["lods"]. jobFile: pending file removed on success;
//! cgfMtime: seconds since epoch the pending job was written for (0 = no staleness check). Returns the job id, or -1
//! with error set when the request is invalid.
int         QueueLodJob(const QString& cgfPath, const QByteArray& lodsJson, const QString& origin, QString& error,
                        QJsonArray* pWarnings = nullptr, const QString& jobFile = QString(), qint64 cgfMtime = 0);
//! Starts the deferred runner; it returns at once when a job is running or texture jobs come first.
void        RunLodJobs();
//! %LOCALAPPDATA%/BridgeExportTool/pending/*.lodjob.json written by the DCC for models exported with no Sandbox open.
void        RunPendingLodJobs();
//! "add_lods": {cgf (game or absolute path), lods}. Returns the reply as JSON text.
QString     AddLods(const QString& cgf, const QByteArray& lodsJson);
//! Queue, running job and the results of the last jobs, as JSON. Safe to call from the pipe thread.
QString     GetLodStatusJson();
// End of Code Modification - Bridge Export Tool LODs
}
// End of Code Modification - Bridge Export Tool Import
