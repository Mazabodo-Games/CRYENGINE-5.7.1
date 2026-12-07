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
