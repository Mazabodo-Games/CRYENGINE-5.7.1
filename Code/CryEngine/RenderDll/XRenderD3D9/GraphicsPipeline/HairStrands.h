// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Strand Hair Stage: Whole file is new.
// Draws hair as individual strands with smooth edges and order-independent transparency, so it does not need MSAA,
// TAA or an upscaler to look soft:
//  - a compute pass rasterizes every strand segment as a thin ribbon. Each covered pixel gets an opacity from its
//    distance to the strand centre line (1 - d / half width); strands thinner than r_HairStrands_MinPixelWidth are drawn
//    that wide with the opacity lowered by the same ratio, so a thin strand keeps its coverage instead of flickering;
//    the radius tapers and the opacity fades to 0 at every tip. The fragments go into a per-pixel linked list.
//  - a fullscreen pass sorts the nearest r_HairStrands_KBuffer fragments of each pixel exactly (k-buffer), merges the
//    rest into one averaged layer and blends the result over the HDR target, then writes the hair depth where it is mostly opaque.
// Coverage by distance to the centre line follows vkhr (CaffeineViking, MIT); the linked list and merged tail follow
// AMD TressFX 4.1 (MIT); the coverage-conserving minimum width follows Frostbitten hair (Scthe, MIT).
// Kajiya-Kay shading uses the parameters and defaults of Hair.cfx, with the tangent taken from the curve.
// Shadows (r_HairStrands_Shadows): the strands sample the sun cascades, and a deep opacity map of the hair seen from the
// sun (front depth + hair density in 4 depth layers) shadows the hair itself and, through the sun shadow mask, the scene.
// A second map seen from above gives the ambient occlusion inside the hair (r_HairStrands_AO).
// Simulation (r_HairStrands_Simulation, HairStrandsSimulate.cfx): the guide strands are simulated on the GPU in world
// space and every strand is moved with its guide into a per-instance buffer, which the passes above then draw.
// r_HairStrands 0 skips the stage: no buffers, no dispatch, no draw.
#pragma once

#include "Common/GraphicsPipelineStage.h"
#include "Common/FullscreenPass.h"
#include "Common/ComputeRenderPass.h"
#include "../../Common/TypedConstantBuffer.h"
#include "HairStrandsScene.h"

class CHairStrandsStage : public CGraphicsPipelineStage
{
public:
	static const EGraphicsPipelineStage StageID = eStage_HairStrands;

	CHairStrandsStage(CGraphicsPipeline& graphicsPipeline);
	virtual ~CHairStrandsStage();

	bool IsStageActive(EShaderRenderingFlags flags) const final
	{
		return CRendererCVars::CV_r_HairStrands > 0;
	}

	void Init() final;
	void OnCVarsChanged(const CCVarUpdateRecorder& cvarUpdater) final;

	//! After the sun shadow mask and before tiled shading: builds the hair opacity maps and adds the hair shadow to the
	//! sun shadow mask, so the scene is shadowed by the hair.
	void ExecuteShadows();

	//! After the opaque scene, sky, fog and clouds; before water fog volumes and transparents.
	void Execute();

	// Code Modification - Strand Hair Shader Release: Public so the renderer can free the stage's buffers on shutdown, while
	// render views still keep the pipeline alive. The shaders are system shaders, which ignore Release(): the renderer
	// takes them with GetShaders before Destroy and force-releases them with its own system shaders.
	void Destroy();
	void GetShaders(std::vector<CShader*>& shaders) const;
	// End of Code Modification - Strand Hair Shader Release

private:
	struct SRasterConstants
	{
		Vec4 worldRow[3];     // Object to world
		Vec4 cameraPos;       // xyz, w = far plane (m)
		Vec4 cameraRight;     // xyz, w = 1 / tan(half horizontal FOV)
		Vec4 cameraUp;        // xyz, w = 1 / tan(half vertical FOV)
		Vec4 cameraForward;   // xyz, w = near plane (m)
		Vec4 screen;          // x = width, y = height, z = fragment capacity, w = segment count
		Vec4 coverage;        // x = minimum width (px), y = 1 for the square-root edge, z = 1 to fade the tips, w = dispatch width (threads)
		Vec4 scalpCentre;     // xyz world position the shading normal points away from
		Vec4 sunDirection;    // xyz towards the sun
		Vec4 sunColor;
		Vec4 skyColor;
		Vec4 hairParams;      // x = smoothness, y = reflectance, z = secondary width, w = secondary shift
		Vec4 secondaryColor;  // rgb, w = diffuse wrap
		// Opacity maps: [0] seen from the sun, [1] seen from above. Texel = (dot(axisX, p), dot(axisY, p)), depth in m.
		Vec4 opacityAxisX[2];
		Vec4 opacityAxisY[2];
		Vec4 opacityAxisZ[2];
		Vec4 opacityParams;   // x = resolution, y = texels per m, z = 1 sun shadows, w = 1 ambient occlusion
		Vec4 shadingParams;   // x = shading model, y = debug view, z = sun cascade mask, w = unused
		Vec4 cascadeTexGen[16]; // Rows of the 4 world -> shadow texture matrices (row-major, as the forward shadows)
		Vec4 cascadeDepthBias;
		Vec4 cascadeInvFar;
		// Code Modification - Strand Hair Local Lighting: x = 1 environment probes, y = 1 local lights, z = light tiles
		// per row (8 x 8 px tiles of the tiled shading). w = density scale of the opacity maps, which are built from a
		// share of the drawn strands (Strand Hair Performance).
		Vec4 lightingParams;
		// End of Code Modification - Strand Hair Local Lighting
		// Code Modification - Strand Hair Strand Motion: The previous frame's points (bound as t15) to world, the previous
		// view projection (rows, world -> clip) and x = 1 to store the screen motion of every fragment.
		Vec4 previousWorldRow[3];
		Vec4 previousViewProj[4];
		Vec4 motionParams;
		// End of Code Modification - Strand Hair Strand Motion
		// Code Modification - Strand Hair Soft Sun Shadows: The soft sun shadows of r_ShadowsSunMode 1 and 2 on the hair.
		// Per cascade: shadow-map UV of penumbra radius per unit of stored depth gap (0 = the original 2x2 filter), and the
		// UV radius of the blocker search. softShadow, for the hair shadow on the scene: x = 1 soft, y = opacity-map texels
		// of penumbra radius per metre between the hair and the receiver, z = smallest radius, w = search radius (texels).
		Vec4 cascadePenumbra;
		Vec4 cascadeSearch;
		Vec4 softShadow;
		// End of Code Modification - Strand Hair Soft Sun Shadows
		Vec4 shadeQuality; // Code Modification - Strand Hair Shading Quality: x = tap stride of the soft sun filter (1 all taps, 2 half)
		Vec4 screenRect;   // Code Modification - Strand Hair Screen Rect: pixels the hair may cover, left, top, right, bottom (exclusive)
		// Code Modification - Strand Hair Tiled Raster: tiled = tiles per row, record capacity, bin capacity, k;
		// tiledRect = first tile of the hair rectangle (x, y), tiles across and down it.
		Vec4 tiled;
		Vec4 tiledRect;
		// End of Code Modification - Strand Hair Tiled Raster
		// Code Modification - Strand Hair Opaque Cull: cullParams x = 1 to drop the fragments behind last frame's opaque
		// hair, y = stamp of last frame's resolve, z = margin (m); cullRect = last frame's hair rectangle (px).
		Vec4 cullParams;
		Vec4 cullRect;
		// End of Code Modification - Strand Hair Opaque Cull
	};

	struct SGpuAsset
	{
		std::shared_ptr<const HairStrands::SAsset> pAsset; // Kept alive so its address stays a unique key
		CGpuBuffer points;
		CGpuBuffer shades;
		CGpuBuffer segments;
		CGpuBuffer guides;      // Created on the first simulated frame
		CGpuBuffer pointGuides;
		CGpuBuffer pointBlends; // Code Modification - Strand Hair Flowing Physics: Per point, three guides and the position along them
		uint32     segmentCount = 0;
		int        lastUsedFrame = 0;
	};

	struct SSimulationConstants
	{
		Vec4 worldRow[3];
		Vec4 params;       // x = time step (s), y = velocity kept per step, z = 1 to restart from the rest shape, w = guide count
		Vec4 stiffness;    // x = global shape at the root, y = global shape at the tip, z = local shape, w = grid friction
		Vec4 wind;         // xyz m/s, w = drag (1/s)
		Vec4 gravity;      // xyz m/s^2, w = collision margin (m)
		Vec4 grid;         // xyz grid origin (m), w = cell size (m)
		Vec4 counts;       // x = point count, y = guide point count, z = capsule count, w = dispatch width (threads)
		Vec4 flowing;      // Code Modification - Strand Hair Flowing Physics: x = sub-steps, y = velocity kept per second, z = shaped share of the strand, w = velocity correction
		Vec4 capsuleA[HairStrands::kMaxCapsules]; // xyz, w = radius (m)
		Vec4 capsuleB[HairStrands::kMaxCapsules];
		Vec4 drawn; // Code Modification - Strand Hair Simulation Draw Counts: x = segments drawn this frame
	};

	// Code Modification - Strand Hair Simulation Single Dispatch: The constants of up to kSimulationBatchSlots grooms, as the
	// first 26 rows of each groom's SSimulationConstants, then the first thread of each slot and the totals.
	// Three slots: their 15 buffers stay within the engine limit of 16 buffers per dispatch.
	enum { kSimulationBatchSlots = 3, kSimulationBatchRows = 26 };
	struct SSimulationBatchConstants
	{
		Vec4 data[kSimulationBatchSlots * kSimulationBatchRows];
		Vec4 first;  // First thread of each slot
		Vec4 counts; // x = threads in all slots, y = dispatch width (threads)
	};
	struct SSimulationBatch
	{
		std::unique_ptr<CComputeRenderPass>                  pPass;
		CTypedConstantBuffer<SSimulationBatchConstants, 256> constants;
	};
	// End of Code Modification - Strand Hair Simulation Single Dispatch

	//! Simulation state of one hair instance, kept from frame to frame.
	struct SSimulation
	{
		const HairStrands::SAsset*                      pAsset = nullptr; // State built for this asset
		CGpuBuffer                                      positions;        // Guide points, world space, this step
		CGpuBuffer                                      previous;         // Guide points, previous step
		CGpuBuffer                                      grid;             // Velocity grid: xyz sum (1/1000 m/s), count
		// Code Modification - Strand Hair Motion History: Two buffers used in turn: the one written last frame is the
		// previous position of every point for the motion vectors, so the points are never copied.
		CGpuBuffer                                      deformed[2];      // Every point, world space, drawn instead of the asset
		int                                             deformedCurrent = 0;
		int                                             deformedFrame[2] = { -10, -10 };
		uint32                                          deformedSegments[2] = { 0, 0 }; // Segments followed into it (all: ~0)
		// End of Code Modification - Strand Hair Motion History
		CTypedConstantBuffer<SSimulationConstants, 256> constants;
		std::unique_ptr<CComputeRenderPass>             passGridClear;
		std::unique_ptr<CComputeRenderPass>             passGridSplat;
		std::unique_ptr<CComputeRenderPass>             passSimulate;
		std::unique_ptr<CComputeRenderPass>             passFollow;
		bool                                            bInitialized = false;
		float                                           skippedTime = 0.0f; // Code Modification - Strand Hair Far Simulation: time of the frames not simulated
		int                                             lastFrame = 0;
	};

	// Code Modification - Strand Hair Simulation Single Dispatch: A groom of a batch and its inputs.
	struct SBatchItem
	{
		SSimulation* pSimulation;
		CGpuBuffer*  pRestPoints;
		CGpuBuffer*  pGuides;
		CGpuBuffer*  pGrid;
	};
	void SimulateBatched(size_t count, const std::function<bool(size_t)>& isReady, const std::function<SBatchItem(size_t)>& getItem, std::vector<uint8>& simulated);
	// End of Code Modification - Strand Hair Simulation Single Dispatch

	enum EOpacityPass
	{
		eOpacityPass_SunDepth,
		eOpacityPass_SunDensity,
		eOpacityPass_SkyDepth,
		eOpacityPass_SkyDensity,
		eOpacityPass_Count
	};

	struct SInstancePass
	{
		std::unique_ptr<CComputeRenderPass>         pPass;
		std::unique_ptr<CComputeRenderPass>         pBinPass; // Code Modification - Strand Hair Tiled Raster
		std::unique_ptr<CComputeRenderPass>         pOpacityPasses[eOpacityPass_Count];
		CTypedConstantBuffer<SRasterConstants, 256> constants;
		SGpuAsset*                                  pGpu = nullptr; // This frame's asset, null to skip the instance
		CGpuBuffer*                                 pDrawPoints = nullptr; // Simulated world-space points, or the asset's
		bool                                        bWorldSpace = false;   // pDrawPoints are already in world space
		uint32                                      drawSegmentCount = 0;  // Segments of the strands drawn at this tier and LOD
		float                                       widthScale = 1.0f;     // Strand width scale that keeps the coverage
		float                                       screenPixels = 1e9f;   // Code Modification - Strand Hair Far Simulation: hair height on screen (px at 1440p at most), with the LOD
		// Code Modification - Strand Hair Performance: The opacity maps are built from fewer strands than are drawn.
		uint32                                      opacitySegmentCount = 0;
		float                                       opacityDensityScale = 1.0f; // Code Modification - Strand Hair Simulation Draw Counts
		// End of Code Modification - Strand Hair Performance
		CGpuBuffer*                                 pPreviousPoints = nullptr; // Code Modification - Strand Hair Strand Motion
		CGpuBuffer*                                 pHistoryPoints = nullptr;  // Code Modification - Strand Hair Motion History: last frame's world points, if valid
		// Code Modification - Strand Hair Opaque Cull: Last frame's world points even when they cover fewer strands than
		// are drawn now (the motion history then has none), and how many drawn segments they cover.
		CGpuBuffer*                                 pCullHistoryPoints = nullptr;
		uint32                                      cullHistorySegments = 0;
		// End of Code Modification - Strand Hair Opaque Cull
		// Code Modification - Strand Hair Hardware Raster: Per segment record (projected and shaded) and the draw that expands it.
		std::unique_ptr<CComputeRenderPass>         pHwPreparePass;
		CGpuBuffer                                  hwRecords;
		uint32                                      hwRecordCapacity = 0;
		CRenderPrimitive                            hwPrimitive;
		// End of Code Modification - Strand Hair Hardware Raster
	};

	// Code Modification - Strand Hair Skin Binding: Skin-bound hair: the points moved with the skin under their roots,
	// in world space, every frame before the simulation (which then follows them) and the drawing.
	struct SSkinConstants
	{
		Vec4 worldRow[3]; // Character to world
		Vec4 counts;      // x = point count, y = joint count, z = unused, w = dispatch width (threads)
	};

	struct SSkin
	{
		std::shared_ptr<const std::vector<HairStrands::SGpuSkinBinding>> pBindingsSource; // What the bindings were made from
		CGpuBuffer                                    bindings; // Per point
		CGpuBuffer                                    palette;  // Per joint: dual quaternion (2 x float4)
		// Code Modification - Strand Hair Motion History: Two buffers used in turn, as the simulation's.
		CGpuBuffer                                    skinned[2]; // Per point, world space
		int                                           skinnedCurrent = 0;
		int                                           skinnedFrame[2] = { -10, -10 };
		// End of Code Modification - Strand Hair Motion History
		uint32                                        paletteCapacity = 0;
		CTypedConstantBuffer<SSkinConstants, 256>     constants;
		std::unique_ptr<CComputeRenderPass>           pass;
		int                                           lastFrame = 0;
		int                                           loggedState = -1; // Skinning state last reported in the log (-1 = none)
	};
	// End of Code Modification - Strand Hair Skin Binding

	bool PrepareListBuffers(uint32 width, uint32 height);
	SGpuAsset* GetGpuAsset(const std::shared_ptr<const HairStrands::SAsset>& pAsset);
	bool RunCompute(CComputeRenderPass& pass);
	bool PrepareFrame();
	void UpdateDrawCounts(uint32 width, uint32 height); // Code Modification - Strand Hair Simulation Draw Counts
	bool GetHairScreenRect(uint32 width, uint32 height, D3DRectangle& rect) const; // Code Modification - Strand Hair Screen Rect
	void UpdateInstanceConstants(uint32 width, uint32 height);
	bool PrepareOpacityBuffers();
	void BuildOpacityMaps();
	void ApplySceneShadow();
	void Simulate();
	bool PrepareSimulation(SSimulation& simulation, SGpuAsset& gpu);
	// Code Modification - Strand Hair Skin Binding
	void SkinInstances();
	// End of Code Modification - Strand Hair Skin Binding
	// Code Modification - Strand Hair Strand Motion: Keeps the points drawn this frame for the next frame's motion.
	void StoreMotionHistory();
	// End of Code Modification - Strand Hair Strand Motion
	// Code Modification - Strand Hair Local Lighting: The tiled shading built its light lists this frame.
	bool HasTiledLights();
	// End of Code Modification - Strand Hair Local Lighting
	// Code Modification - Strand Hair Skinned Bounds
	AABB GetInstanceBounds(const HairStrands::SInstanceSnapshot& instance) const;
	// End of Code Modification - Strand Hair Skinned Bounds
	// Code Modification - Strand Hair Tiled Raster
	bool UseTiledRaster() const;
	bool PrepareResolveTargets(uint32 width, uint32 height, bool bTiled);
	bool RasterTiled(uint32 width, uint32 height, CTexture* pLinearDepth, bool bOpacityMaps, bool bTiledLights);
	// End of Code Modification - Strand Hair Tiled Raster
	// Code Modification - Strand Hair Hardware Raster
	bool UseHardwareRaster() const;
	bool RasterHardware(uint32 width, uint32 height, CTexture* pLinearDepth, bool bOpacityMaps, bool bTiledLights);
	// End of Code Modification - Strand Hair Hardware Raster
	// Code Modification - Strand Hair Opaque Cull
	bool UseOpaqueCull() const;
	bool HasCullDepth(uint32 width, uint32 height) const;
	// End of Code Modification - Strand Hair Opaque Cull

private:
	CShader*                                    m_pRasterShader = nullptr;
	CShader*                                    m_pResolveShader = nullptr;
	CShader*                                    m_pSimulateShader = nullptr;
	std::map<uint32, std::unique_ptr<SSimulation>> m_simulations; // By instance id
	// Code Modification - Strand Hair Simulation Single Dispatch: One batch per 4 grooms simulated this frame; the dummy
	// buffers fill the output slots of a batch that has fewer grooms.
	std::vector<std::unique_ptr<SSimulationBatch>> m_simulationBatches;
	CGpuBuffer                                  m_batchDummyPositions;
	CGpuBuffer                                  m_batchDummyPrevious;
	// End of Code Modification - Strand Hair Simulation Single Dispatch
	std::unique_ptr<CComputeRenderPass>         m_pPassClear;
	CTypedConstantBuffer<Vec4, 256>             m_clearConstants;
	// Code Modification - Strand Hair Screen Rect: This frame's hair rectangle (whole screen when m_bHairRect is false).
	D3DRectangle                                m_hairRect;
	bool                                        m_bHairRect = false;
	// End of Code Modification - Strand Hair Screen Rect
	std::vector<std::unique_ptr<SInstancePass>> m_instancePasses;
	CFullscreenPass                             m_passResolve;
	CFullscreenPass                             m_passDepth;      // Hair depth into the linear depth where it is mostly opaque
	CFullscreenPass                             m_passSceneShadow; // Hair shadow into the sun shadow mask

	std::unique_ptr<CComputeRenderPass>         m_pPassOpacityClear;
	CTypedConstantBuffer<Vec4, 256>             m_opacityClearConstants;
	CGpuBuffer                                  m_opacityFront;   // Per texel of both maps: nearest hair depth (float bits), 0xFFFFFFFF = none
	CGpuBuffer                                  m_opacityLayers;  // Per texel of both maps: hair density in 4 depth layers (1/1024)
	CGpuBuffer                                  m_opacityUnused;  // One texel bound in place of the maps when they are off
	int                                         m_preparedFrame = -1; // Frame whose instances and constants are ready
	int                                         m_opacityFrame = -1;  // Frame whose opacity maps are built
	bool                                        m_bInstancesReady = false;
	CTexture*                                   m_pCascades[4] = {};

	CGpuBuffer                                  m_listHeads;   // First fragment of every pixel, 0xFFFFFFFF = none
	CGpuBuffer                                  m_listCounter; // Fragments allocated this frame
	CGpuBuffer                                  m_listNodes;   // uint4: color.rg (half), color.b + opacity (half), depth (float), next
	CPrimitiveRenderPass                        m_passHwRaster; // Code Modification - Strand Hair Hardware Raster
	uint32                                      m_listWidth = 0;
	uint32                                      m_listHeight = 0;
	uint32                                      m_listCapacity = 0;
	// Code Modification - Strand Hair List Reset: A new heads buffer may hold old memory, so it is cleared whole once.
	bool                                        m_bClearAllHeads = false;
	// End of Code Modification - Strand Hair List Reset

	std::map<const HairStrands::SAsset*, std::unique_ptr<SGpuAsset>> m_gpuAssets;
	std::vector<HairStrands::SInstanceSnapshot> m_instances;

	// Code Modification - Strand Hair Skin Binding
	std::map<uint32, std::unique_ptr<SSkin>>    m_skins; // By instance id
	// End of Code Modification - Strand Hair Skin Binding
	// Code Modification - Strand Hair Performance: The resolve also stores the hair depth (view m) where the hair is more
	// than half opaque, 0 elsewhere, so the depth pass reads one texel instead of walking the fragment list again.
	CTexture*                                   m_pHairDepth = nullptr;
	// End of Code Modification - Strand Hair Performance
	// Code Modification - Strand Hair Strand Motion: By instance id, the pose and, for simulated or skinned hair, the world
	// points of the previous frame; with the motion texture the resolve writes for the depth and velocity pass.
	struct SMotionHistory
	{
		Matrix34   world = Matrix34(IDENTITY);
		CGpuBuffer points;                // World-space points drawn last frame (simulated or skinned hair)
		uint32     pointCount = 0;
		bool       bPointsValid = false;
		bool       bWorldValid = false;
		int        lastFrame = 0;
	};
	std::map<uint32, std::unique_ptr<SMotionHistory>> m_motionHistory;
	CTexture*                                   m_pHairMotion = nullptr;
	// Code Modification - Strand Hair Opaque Cull: What next frame's raster needs to trust the cull depth the resolve
	// wrote (second channel of m_pHairDepth): the stamp, frame, size and hair rectangle.
	uint32                                      m_cullStamp = 0;
	int                                         m_cullFrame = -100;
	uint32                                      m_cullWidth = 0;
	uint32                                      m_cullHeight = 0;
	D3DRectangle                                m_cullRect = {};
	// End of Code Modification - Strand Hair Opaque Cull
	bool                                        m_bMotion = false; // This frame stores the strand motion
	// End of Code Modification - Strand Hair Strand Motion
	// Code Modification - Strand Hair Tiled Raster: Projected segment records, their tile bins and the per-tile counts, and
	// the hair color and fog depth the tile pass writes for the composite pass.
	std::unique_ptr<CComputeRenderPass>         m_pPassTiledClear;
	std::unique_ptr<CComputeRenderPass>         m_pPassTiledOffset;
	std::unique_ptr<CComputeRenderPass>         m_pPassTiledScatter;
	std::unique_ptr<CComputeRenderPass>         m_pPassTiles;
	CFullscreenPass                             m_passComposite;
	CGpuBuffer                                  m_tiledRecords;   // 3 x uint4 per record
	CGpuBuffer                                  m_tiledCounters;  // Records, bin entries
	CGpuBuffer                                  m_tileData;       // Per tile: count, first entry, entries written
	CGpuBuffer                                  m_tileBins;       // Record index per bin entry
	uint32                                      m_tiledRecordCapacity = 0;
	uint32                                      m_tiledBufferRecords = 0; // Record capacity the buffers were made for
	uint32                                      m_tileCount = 0;          // Tiles the tile data was made for
	uint32                                      m_tiledSegments = 0;      // Segments drawn this frame by every instance
	CTexture*                                   m_pHairColor = nullptr;
	CTexture*                                   m_pHairFogDepth = nullptr;
	// End of Code Modification - Strand Hair Tiled Raster
	// Code Modification - Strand Hair Skinned Bounds: The skeleton joints each skin binding set uses (kept with the set).
	struct SSkinJointSet
	{
		std::shared_ptr<const std::vector<HairStrands::SGpuSkinBinding>> pBindings;
		std::vector<uint16>                                              joints;
	};
	mutable std::map<const void*, SSkinJointSet> m_skinJointSets; // Filled lazily by the const bounds queries
	// End of Code Modification - Strand Hair Skinned Bounds
};
// End of Code Modification - Strand Hair Stage
