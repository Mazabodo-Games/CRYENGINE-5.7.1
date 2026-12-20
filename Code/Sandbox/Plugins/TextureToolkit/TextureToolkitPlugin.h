// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Plugin: Sandbox plugin identity kept separate from the tool window.
#pragma once

#include <IPlugin.h>

class CTextureToolkitPlugin final : public IPlugin
{
public:
	virtual int32       GetPluginVersion() override { return SANDBOX_PLUGIN_SYSTEM_VERSION; }
	virtual const char* GetPluginName() override    { return "Texture Toolkit"; }
	virtual const char* GetPluginDescription() override
	{
		return "Editor-only texture conversion, material linking and compiled texture export";
	}
};
// End of Code Modification - Texture Toolkit Plugin
