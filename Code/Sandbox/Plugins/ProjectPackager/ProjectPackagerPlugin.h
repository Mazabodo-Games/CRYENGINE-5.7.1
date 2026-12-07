// Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.
// ProjectPackager Sandbox Plugin
//
// Prepares assets, creates PAKs, and deploys a redistributable game from Sandbox.

#pragma once

#include <IPlugin.h>

class CProjectPackagerPlugin : public IPlugin
{
public:
	CProjectPackagerPlugin();
	virtual ~CProjectPackagerPlugin();

	// IPlugin interface
	virtual int32       GetPluginVersion() override   { return 1; }
	virtual const char* GetPluginName() override       { return "Project Packager"; }
	virtual const char* GetPluginDescription() override { return "Packs, encrypts, and deploys a CryEngine project for release"; }
};
