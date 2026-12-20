// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
#include "StdAfx.h"
#include "GlobalShaderCacheBuilderPlugin.h"
#include "GlobalShaderCacheBuilderWindow.h"

#include <QtViewPane.h>
#include <CryCore/Platform/platform_impl.inl>

// Code Modification - Global Shader Cache Builder: Keep the cache workflow with the other maintenance utilities under Tools > Advanced.
REGISTER_VIEWPANE_FACTORY_AND_MENU(CGlobalShaderCacheBuilderWindow, "Shader Cache Builder", "Tools", false, "Advanced")
REGISTER_PLUGIN(CGlobalShaderCacheBuilderPlugin);
// End of Code Modification - Global Shader Cache Builder
