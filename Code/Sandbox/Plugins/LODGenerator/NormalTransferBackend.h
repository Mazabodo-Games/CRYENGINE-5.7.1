// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - LOD Generator Normal Transfer: Project LOD0 vertex normals onto generated geometry before tangent-space baking.
#pragma once

#include <CryString/CryString.h>

struct IStatObj;

struct SNormalTransferResult
{
	int transferredVertices = 0;
	string errorMessage;
};

class CNormalTransferBackend
{
public:
	bool Transfer(IStatObj* pReferenceLod0, IStatObj* pTargetLod, SNormalTransferResult& result) const;
};
// End of Code Modification - LOD Generator Normal Transfer
