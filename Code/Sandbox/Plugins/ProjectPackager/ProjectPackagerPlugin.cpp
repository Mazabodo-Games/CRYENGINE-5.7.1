// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
// ProjectPackager Sandbox Plugin — Plugin Registration

#include "StdAfx.h"
#include "ProjectPackagerPlugin.h"
#include "ProjectPackagerWindow.h"

#include <QtViewPane.h>
#include <CryCore/Platform/platform_impl.inl>

// Register the view pane into the Sandbox Tools menu (alphabetical ordering, near Vegetation Editor)
REGISTER_VIEWPANE_FACTORY(CProjectPackagerWindow, "Project Packager", "Tools", false)

REGISTER_PLUGIN(CProjectPackagerPlugin);

CProjectPackagerPlugin::CProjectPackagerPlugin()
{
}

CProjectPackagerPlugin::~CProjectPackagerPlugin()
{
}
