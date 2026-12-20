// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - LOD Generator: Sandbox plugin identity kept separate from the authoring window.
#pragma once

#include <IPlugin.h>

class CLODGeneratorPlugin final : public IPlugin
{
public:
	virtual int32 GetPluginVersion() override { return SANDBOX_PLUGIN_SYSTEM_VERSION; }
	virtual const char* GetPluginName() override { return "LOD Generator"; }
	virtual const char* GetPluginDescription() override
	{
		return "Editor-only static mesh LOD generation and material baking tool";
	}
};
// End of Code Modification - LOD Generator
