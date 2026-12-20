// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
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
