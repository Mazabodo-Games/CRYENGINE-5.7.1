// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Bridge Export Tool Plugin: Sandbox plugin that owns the DCC link server for the plugin lifetime.
#pragma once

#include <IPlugin.h>

class CBridgeExportToolPlugin final : public IPlugin
{
public:
	CBridgeExportToolPlugin();
	~CBridgeExportToolPlugin();

	virtual int32       GetPluginVersion() override { return SANDBOX_PLUGIN_SYSTEM_VERSION; }
	virtual const char* GetPluginName() override    { return "Bridge Export Tool"; }
	virtual const char* GetPluginDescription() override
	{
		return "Receives meshes and materials from Blender and 3ds Max over a named pipe and shared memory, without FBX";
	}
};
// End of Code Modification - Bridge Export Tool Plugin
