// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
#pragma once

#include <IPlugin.h>

// Code Modification - Global Shader Cache Builder: A dedicated plugin keeps the optional editor workflow independent from renderer startup.
class CGlobalShaderCacheBuilderPlugin final : public IPlugin
{
public:
	virtual int32 GetPluginVersion() override { return 1; }
	virtual const char* GetPluginName() override { return "Shader Cache Builder"; }
	virtual const char* GetPluginDescription() override
	{
		return "Discovers project shader permutations and promotes a validated reusable D3D11 engine cache";
	}
};
// End of Code Modification - Global Shader Cache Builder
