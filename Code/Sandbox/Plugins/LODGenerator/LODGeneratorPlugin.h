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
