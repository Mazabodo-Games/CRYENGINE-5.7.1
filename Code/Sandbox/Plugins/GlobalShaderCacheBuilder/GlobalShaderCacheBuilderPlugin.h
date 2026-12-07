// Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.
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
