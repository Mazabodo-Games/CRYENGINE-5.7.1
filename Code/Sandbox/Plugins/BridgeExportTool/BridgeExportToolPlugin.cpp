// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Bridge Export Tool Plugin: Register the plugin and keep the pipe server alive while the editor runs.
#include "StdAfx.h"
#include "BridgeExportToolPlugin.h"
#include "BridgeServer.h"
#include "BridgeImporter.h"

#include <QTimer>

#include <CryCore/Platform/platform_impl.inl>

REGISTER_PLUGIN(CBridgeExportToolPlugin);

CBridgeExportToolPlugin::CBridgeExportToolPlugin()
{
	// The server starts with the editor so a DCC can connect as soon as Sandbox is up; requests that need a level
	// are answered with an error until a level is open.
	CBridgeServer::Get().Start();
	// Code Modification - Bridge Export Tool Offline Compile: Textures of models exported while Sandbox was closed. Delayed
	// so the Texture Toolkit and the Python commands it uses are registered first.
	QTimer::singleShot(5000, []() { CBridgeImporter::RunPendingTextureJobs(); });
	// End of Code Modification - Bridge Export Tool Offline Compile
	// Code Modification - Bridge Export Tool LODs: LODs of models exported while Sandbox was closed, after the texture jobs
	// above are queued (the LOD runner waits for them: the bakes read the converted textures).
	QTimer::singleShot(6000, []() { CBridgeImporter::RunPendingLodJobs(); });
	// End of Code Modification - Bridge Export Tool LODs
}

CBridgeExportToolPlugin::~CBridgeExportToolPlugin()
{
	CBridgeServer::Get().Stop();
}
// End of Code Modification - Bridge Export Tool Plugin
