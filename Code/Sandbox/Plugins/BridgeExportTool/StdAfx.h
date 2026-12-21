// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Bridge Export Tool Precompiled Header: Share the editor headers across the Bridge Export Tool plugin and the
// mesh compiler sources it builds (the compiler expects the engine core headers through "StdAfx.h").
#pragma once

#include <CryCore/Project/CryModuleDefs.h>
#include <CryCore/Platform/platform.h>

#define CRY_USE_MFC
#include <CryCore/Platform/CryAtlMfc.h>

class CPakFile;
struct SCollisionClass;

#include <CryPhysics/physinterface.h>
#include <CryMath/Cry_Camera.h>
#include <Cry3DEngine/I3DEngine.h>
#include <Cry3DEngine/IIndexedMesh.h>
#include <Cry3DEngine/IStatObj.h>
#include <EditorCommon.h>
#include <IPlugin.h>
#include <IObjectManager.h>
#include <Objects/BaseObject.h>
#include <Objects/SelectionGroup.h>
// End of Code Modification - Bridge Export Tool Precompiled Header
