// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Bridge Export Tool Offline Compile: Resource Compiler converter for ".bridgeexport" packages, so
// Blender and 3ds Max can export without an open Sandbox. It writes the same .cgf (parts and "$physics_proxy" collision
// parts), .mtl and texture copies as the Sandbox plugin, from the same shared code (Sandbox/Plugins/_Shared).
#pragma once

#include "SingleThreadedConverter.h"
// Code Modification - Bridge Export Tool Characters: The parsed request header type of ProcessCharacter.
#include "../../../Sandbox/Plugins/_Shared/BridgeCompile/BridgeJson.h"
// End of Code Modification - Bridge Export Tool Characters

class CBridgeExportCompiler : public CSingleThreadedCompiler
{
public:
	// IConverter
	virtual const char* GetExt(int index) const override { return index == 0 ? "bridgeexport" : nullptr; }

	// ICompiler
	virtual void BeginProcessing(const IConfig* pConfig) override {}
	virtual void EndProcessing() override {}
	virtual bool Process() override;

	// Code Modification - Bridge Export Tool Characters: cmd "send_character" writes .chr/.skin/.cdf. Characters always
	// compile here, because the skinning compiler and the uncompiled-chunk saver exist only in the Resource Compiler.
private:
	bool ProcessCharacter(const BridgeJson::SValue& header, const uint8* pBlob, size_t blobSize, const string& packagePath,
	                      const string& resultPath, double startMilliseconds);
	// End of Code Modification - Bridge Export Tool Characters
};
// End of Code Modification - Bridge Export Tool Offline Compile
