// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - LOD Generator Billboard LOD: Plane-based geometry for the last LOD of a chain.
// The planes are ordinary indexed geometry with one packed UV atlas, so the result is baked by the
// material backend (ray projection along each plane normal) and exported as a plain _lodN.cgf: the
// runtime needs no engine change.
#pragma once

#include <CryCore/smartptr.h>
#include <CryString/CryString.h>

struct IStatObj;

enum class EBillboardMode
{
	Cloud = 1,  //!< Outward planes fitted to the visible surface on each side of the model.
	Planes = 2, //!< One to three vertical planes crossing at the centre, each with a front and back face.
	Impostor = 3 //!< One camera-facing quad; the Illum %IMPOSTOR vertex shader picks a baked view per frame.
};

enum class EImpostorCoverage
{
	Horizontal = 0, //!< Views around the vertical axis only; the quad turns about Z (trees, poles, props on the ground).
	Hemisphere = 1, //!< Views from the side and from above (hemi-octahedral grid).
	Sphere = 2      //!< Views from every direction (octahedral grid).
};

struct SBillboardSettings
{
	EBillboardMode mode = EBillboardMode::Cloud;
	int            planeCount = 6;     //!< Cloud: number of outward directions (3-18).
	float          fidelity = 1.0f;    //!< Cloud: 0 places planes through the centre, 1 on the median visible surface.
	int            crossPlanes = 1;    //!< Planes mode: 1 single plane, 2 or 3 planes in a star.
	int            resolution = 1024;  //!< Square atlas size used to lay out the plane rectangles.
	int            padding = 8;        //!< Texels between rectangles.
	int            bands = 1;          //!< 1, 2, 4, 8 or 16 horizontal strips trimmed to the silhouette (less alpha-tested overdraw).
	int            impostorColumns = 4;  //!< Impostor: frames per atlas row (hemisphere and sphere use a square grid).
	int            impostorRows = 4;     //!< Impostor: frame rows (horizontal coverage only).
	EImpostorCoverage impostorCoverage = EImpostorCoverage::Horizontal;
};

struct SBillboardResult
{
	_smart_ptr<IStatObj> pStatObj;
	//! Impostor only: the quads, one per frame, that the material bake projects LOD0 onto. pStatObj is the
	//! single runtime quad, which takes the baked material afterwards.
	_smart_ptr<IStatObj> pBakeProxy;
	string extraStringGenMask;        //!< Shader flags the baked material needs ("%IMPOSTOR").
	string publicParams;              //!< Material public parameters, "Name=value;Name=value".
	int    planeCount = 0;
	float  atlasCoverage = 0.0f;       //!< Fraction of the atlas covered by plane rectangles.
	float  projectionDistance = 0.0f;  //!< Ray start offset that clears the whole model for the bake.
	string errorMessage;
};

class CBillboardBackend
{
public:
	bool Generate(IStatObj* pLod0, const SBillboardSettings& settings, SBillboardResult& result) const;
};
// End of Code Modification - LOD Generator Billboard LOD
