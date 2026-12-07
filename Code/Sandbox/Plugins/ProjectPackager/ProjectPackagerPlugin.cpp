// Copyright 2001-2018 Crytek GmbH / Crytek Group. All rights reserved.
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
