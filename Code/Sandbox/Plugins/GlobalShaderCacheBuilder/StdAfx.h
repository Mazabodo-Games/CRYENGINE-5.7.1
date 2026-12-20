// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.
#pragma once

#include <CryCore/Project/CryModuleDefs.h>
#include <CryCore/Platform/platform.h>

#define CRY_USE_MFC
#include <CryCore/Platform/CryAtlMfc.h>

#include <EditorCommon.h>
#include <SandboxAPI.h>
#include <IPlugin.h>
#include <IEditor.h>

// Full Project Shader Cook creates runtime render entities and precaches their materials and particles.
#include <CryRenderer/IRenderer.h>
#include <Cry3DEngine/I3DEngine.h>
#include <Cry3DEngine/IMaterial.h>
#include <CryParticleSystem/IParticles.h>
#include <Material/Material.h>
