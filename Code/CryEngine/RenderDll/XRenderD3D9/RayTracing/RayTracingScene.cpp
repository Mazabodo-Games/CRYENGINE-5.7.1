// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// GPU scene of the ray traced passes: upload of the reflected triangle set and its BVH, the material atlas, and the
// Direct3D 12 hardware acceleration structures. Shared by the RT reflections, RTAO and the water Ray Trace mode.
// Member functions of CSvoRenderer (declared in D3D_SVO.h), moved here unchanged from D3D_SVO.cpp.

// Code Modification - Ray Tracing File Layout: The GPU scene lived in D3D_SVO.cpp; it is a separate translation unit now so the ray tracing code has its own file.
#include "StdAfx.h"

#if defined(FEATURE_SVO_GI)

	#include <Cry3DEngine/I3DEngine.h>
	#include <Cry3DEngine/ITimeOfDay.h>
	#include <CrySystem/ICmdLine.h>
	#include "../D3DPostProcess.h"
	#include "../D3D_SVO.h"
	#include "BvhWideNodes.h" // Code Modification - BVH Wide Nodes
	#include "Common/RenderView.h"
	#include "../GraphicsPipeline/TiledLightVolumes.h"
	#include "../GraphicsPipeline/ShadowMap.h"
	#include "../GraphicsPipeline/VolumetricClouds.h"
	#include "../GraphicsPipeline/VolumetricFog.h"
	#include "../GraphicsPipeline/DLSS/StreamlineDLSS.h"
	#include "../GraphicsPipeline/PostAA.h"
	#include "SvoRendererInternal.h"
// End of Code Modification - Ray Tracing File Layout

// Code Modification - SVOGI Triangle Reflections GPU Scene: Brings the GPU copy of the reflected triangle set in line
// with the snapshots of the 3D engine. The mesh buffers are persistent and have spare room: a mesh that enters the set
// is copied into the free tail, and nothing already there is touched or sent again. Sending the whole set again every
// time one mesh arrives is what makes a moving camera stutter.
// Code Modification - DX12 BVH Mode Transitions: Release scene data before retiring reusable upload buffers.
void CSvoRenderer::ReleaseBvhGpuScene(bool retainUploadBuffers)
{
	SSvoBvhGpuScene& gpu = m_bvhGpu;
	// Code Modification - Independent Indirect Lighting: Detach the upload passes before retiring their buffers and atlas.
	if (m_pPasses)
	{
		m_pPasses->m_passBvhAppendNodes.Reset();
		m_pPasses->m_passBvhAppendTriangles.Reset();
		m_pPasses->m_passBvhAppendAttributes.Reset();
		m_pPasses->m_passBvhAtlasBlit.ResetPrimitive();
		m_pPasses->m_passBvhAtlasBlit.Reset();
		for (auto& pass : m_pPasses->m_passBvhAtlasMips.m_downsamplePasses)
		{
			pass.ResetPrimitive();
			pass.Reset();
		}
	}
	// End of Code Modification - Independent Indirect Lighting
	for (int i = 0; i < SSvoBvhGpuScene::eBuffer_Count; ++i)
	{
		if (retainUploadBuffers && (i < SSvoBvhGpuScene::eBuffer_BlasNodes || i > SSvoBvhGpuScene::eBuffer_Attributes))
			continue;
		gpu.buffers[i].Release();
		gpu.capacity[i] = 0;
	}
	if (!retainUploadBuffers)
	{
		for (int i = 0; i < CRY_ARRAY_COUNT(gpu.staging); ++i) // Code Modification - BVH GPU Local Scene Buffers
		{
			gpu.staging[i].Release();
			gpu.stagingCapacity[i] = 0;
		}
		// Code Modification - BVH Pose Upload Ring
		for (int kind = 0; kind < 3; ++kind)
			for (int slot = 0; slot < SSvoBvhGpuScene::kPoseStagingRing; ++slot)
			{
				gpu.poseStaging[kind][slot].Release();
				gpu.poseStagingCapacity[kind][slot] = 0;
			}
		// End of Code Modification - BVH Pose Upload Ring
	}
	for (SSvoBvhMaterialAtlas& atlas : gpu.atlases)
	{
		atlas.items.clear();
		atlas.sliceOfTexture.clear(); // Code Modification - BVH Material Slice Map: The map mirrors the cleared slices.
		atlas.pTexArray = nullptr;
	}
	gpu.pAtlasScratch = nullptr;
	gpu.atlasSize = 0;
	gpu.materials.clear();
	gpu.uploadedMaterials.clear();
	// Code Modification - BVH Hit Materials: An empty upload cache describes released GPU resources.
	gpu.uploadedHitMaps.clear();
	gpu.pInstances = nullptr;
	gpu.layoutGeneration = 0;
	gpu.numUploadedMeshes = 0;
	// Code Modification - SVOGI Deformable Reflections: Forget payloads held by the released GPU buffers.
	gpu.uploadedMeshData.clear();
	gpu.uploadedGeometryGeneration = 0;
	// End of Code Modification - SVOGI Deformable Reflections
	gpu.numTlasNodes = 0;
	gpu.bReady = false;
	// Code Modification - BVH Wide Nodes: Released buffers hold no wide copy.
	gpu.wideNodes = false;
	gpu.wideValid = false;
	gpu.wideBlasBase = 0;
	gpu.wideTlasStart = 0;
	gpu.wideTlasCount = 0;
	// End of Code Modification - BVH Wide Nodes
}
// End of Code Modification - DX12 BVH Mode Transitions

// Small data that changes often (instances, their tree, materials): rewritten in place, with room to grow.
// Code Modification - BVH Buffer Allocation Failure: Let the caller retry before publishing the scene.
bool CSvoRenderer::UploadBvhBuffer(SSvoBvhGpuScene::EBuffer id, const void* pData, uint32 count, uint32 stride)
{
	CGpuBuffer& buffer = m_bvhGpu.buffers[id];
	const uint32 needed = max(count, 1u);

#if (CRY_RENDERER_DIRECT3D >= 120)
	// Code Modification - BVH GPU Local Scene Buffers: A CPU writable buffer lives in system memory on DX12, so every
	// ray that reads an instance or a material crosses the bus. Keep these in video memory and copy changes into them.
	if (m_bvhGpu.localSceneBuffers)
	{
		const int stagingId = 3 + (id == SSvoBvhGpuScene::eBuffer_TlasNodes ? 0 : id == SSvoBvhGpuScene::eBuffer_Instances ? 1 :
		                           id == SSvoBvhGpuScene::eBuffer_Materials ? 2 : 3);
		if (!buffer.IsAvailable() || m_bvhGpu.capacity[id] < needed)
		{
			m_bvhGpu.capacity[id] = needed + needed / 2 + 16;
			buffer.Create(m_bvhGpu.capacity[id], stride, DXGI_FORMAT_UNKNOWN,
			              CDeviceObjectFactory::USAGE_STRUCTURED | CDeviceObjectFactory::BIND_SHADER_RESOURCE, nullptr);
		}
		// The append pass argument is only used by the shader copy of the DX11 build.
		return buffer.IsAvailable() && AppendBvhElements(m_pPasses->m_passBvhAppendNodes, "BvhAppendNodes", stagingId, id, pData, count, stride, 0);
	}
	// End of Code Modification - BVH GPU Local Scene Buffers
#endif

	if (!buffer.IsAvailable() || m_bvhGpu.capacity[id] < needed)
	{
		m_bvhGpu.capacity[id] = needed + needed / 2 + 16;
		buffer.Create(m_bvhGpu.capacity[id], stride, DXGI_FORMAT_UNKNOWN,
		              CDeviceObjectFactory::USAGE_CPU_WRITE | CDeviceObjectFactory::USAGE_STRUCTURED | CDeviceObjectFactory::BIND_SHADER_RESOURCE, nullptr);
	}
	if (!buffer.IsAvailable())
		return false;
	if (count)
		buffer.UpdateBufferContent(pData, count * stride);
	return true;
}
// End of Code Modification - BVH Buffer Allocation Failure

// Copies 'count' elements into a persistent mesh buffer starting at 'dstOffset': the data goes to a CPU writable
// staging buffer and a compute pass moves it into place on the GPU.
bool CSvoRenderer::AppendBvhElements(CSvoComputePass& rp, const char* szTechnique, int stagingId, SSvoBvhGpuScene::EBuffer dstId, const void* pData, uint32 count, uint32 stride, uint32 dstOffset)
{
	if (!count)
		return true;

	SSvoBvhGpuScene& gpu = m_bvhGpu;
	// Code Modification - BVH Geometry Upload: Do not publish a range that exceeds the destination allocation.
	if (!pData || !gpu.buffers[dstId].IsAvailable() || dstOffset > gpu.capacity[dstId] ||
	    count > gpu.capacity[dstId] - dstOffset)
		return false;
	// End of Code Modification - BVH Geometry Upload

	CGpuBuffer& staging = gpu.staging[stagingId];

	if (!staging.IsAvailable() || gpu.stagingCapacity[stagingId] < count)
	{
		gpu.stagingCapacity[stagingId] = count + count / 2 + 1024;
		staging.Create(gpu.stagingCapacity[stagingId], stride, DXGI_FORMAT_UNKNOWN,
		               CDeviceObjectFactory::USAGE_CPU_WRITE | CDeviceObjectFactory::USAGE_STRUCTURED | CDeviceObjectFactory::BIND_SHADER_RESOURCE, nullptr);
	}
	// Code Modification - BVH Buffer Allocation Failure: Do not record copies from a missing staging buffer.
	if (!staging.IsAvailable())
		return false;
	staging.UpdateBufferContent(pData, count * stride);

#if (CRY_RENDERER_DIRECT3D >= 120)
	// Code Modification - BVH Geometry Upload: A byte copy avoids the append dispatch that hangs on DX12.
	// Keep it in the graphics list so the ray pass sees the upload without a separate queue submission.
	auto* pList = GetDeviceObjectFactory().GetCoreCommandList().GetDX12CommandList();
	auto& source = DX12_EXTRACT_BUFFER(staging.GetDevBuffer()->GetBuffer())->GetDX12Resource();
	auto& destination = DX12_EXTRACT_BUFFER(gpu.buffers[dstId].GetDevBuffer()->GetBuffer())->GetDX12Resource();
	pList->TrackResourceUsage(source, D3D12_RESOURCE_STATE_COPY_SOURCE, CMDTYPE_WRITE, CMDTYPE_READ);
	pList->TrackResourceUsage(destination, D3D12_RESOURCE_STATE_COPY_DEST, CMDTYPE_ANY, CMDTYPE_WRITE);
	pList->PendingResourceBarriers();
	pList->GetD3D12CommandList()->CopyBufferRegion(destination.GetD3D12Resource(), uint64(dstOffset) * stride,
		source.GetD3D12Resource(), 0, uint64(count) * stride);
	pList->m_nCommands += CLCOUNT_COPY;
	return true;
	// End of Code Modification - BVH Geometry Upload
#else
	// 64 threads per group. One dispatch dimension holds at most 65535 groups, so a long copy wraps into rows.
	const uint32 groupsX = min((count + 63u) / 64u, 1024u);
	const uint32 rowSize = groupsX * 64u;
	const uint32 groupsY = (count + rowSize - 1u) / rowSize;

	// Code Modification - Independent Indirect Lighting: Restore reflection flags cleared when the upload pass is retired.
	rp.SetFlags(CComputeRenderPass::eFlags_ReflectConstantBuffersFromShader);
	rp.SetTechnique(m_pShader, szTechnique, 0);
	rp.SetBuffer(0, &staging);
	rp.SetOutputUAV(0, &gpu.buffers[dstId]);

	rp.BeginConstantUpdate();
	static CCryNameR paramName("SVO_BvhAppendParams");
	rp.SetConstant(paramName, Vec4(float(dstOffset), float(count), float(rowSize), 0.0f));

	rp.SetDispatchSize(groupsX, groupsY, 1);
	rp.PrepareResourcesForUse(GetDeviceObjectFactory().GetCoreCommandList());

	// A pass whose shader is still being compiled stays dirty and dispatches nothing. That happens right after a level
	// opens, which is exactly when the first meshes arrive. The caller has to know, or it would count as uploaded data
	// that never reached the buffer, and the rays would find an empty scene until something forced a new upload.
	if (rp.IsDirty())
		return false;

	SScopedComputeCommandList computeCommandList(false);
	rp.Execute(computeCommandList, EShaderStage_All);
	return true;
#endif
}

// Code Modification - BVH Batched Pose Uploads: Each changed mesh used to map the same staging buffer again, and mapping
// a buffer the open command list still reads replaces it. All ranges for one destination now share one write.
#if (CRY_RENDERER_DIRECT3D >= 120)
struct SBvhUploadRange
{
	const void* pData;
	uint32      count;
	uint32      dstOffset;
};

static bool UploadBvhRanges(SSvoBvhGpuScene& gpu, int stagingId, SSvoBvhGpuScene::EBuffer dstId, const std::vector<SBvhUploadRange>& ranges, uint32 stride)
{
	uint32 total = 0;
	for (const SBvhUploadRange& range : ranges)
	{
		if (!range.count)
			continue;
		if (!range.pData || !gpu.buffers[dstId].IsAvailable() || range.dstOffset > gpu.capacity[dstId] ||
		    range.count > gpu.capacity[dstId] - range.dstOffset)
			return false;
		total += range.count;
	}
	if (!total)
		return true;

	// Code Modification - BVH Pose Upload Ring: The buffer of this frame's slot, last used several frames ago.
	CGpuBuffer& staging = gpu.poseStaging[stagingId][gpu.poseStagingSlot];
	uint32& stagingCapacity = gpu.poseStagingCapacity[stagingId][gpu.poseStagingSlot];
	if (!staging.IsAvailable() || stagingCapacity < total)
	{
		stagingCapacity = total + total / 2 + 1024;
		staging.Create(stagingCapacity, stride, DXGI_FORMAT_UNKNOWN,
		               CDeviceObjectFactory::USAGE_CPU_WRITE | CDeviceObjectFactory::USAGE_STRUCTURED | CDeviceObjectFactory::BIND_SHADER_RESOURCE, nullptr);
	}
	// End of Code Modification - BVH Pose Upload Ring
	if (!staging.IsAvailable())
		return false;

	uint8* pMapped = static_cast<uint8*>(staging.Lock());
	if (pMapped)
	{
		size_t written = 0;
		for (const SBvhUploadRange& range : ranges)
		{
			if (!range.count)
				continue;
			memcpy(pMapped + written, range.pData, size_t(range.count) * stride);
			written += size_t(range.count) * stride;
		}
	}
	staging.Unlock(total * stride);
	if (!pMapped)
		return false;

	auto* pList = GetDeviceObjectFactory().GetCoreCommandList().GetDX12CommandList();
	auto& source = DX12_EXTRACT_BUFFER(staging.GetDevBuffer()->GetBuffer())->GetDX12Resource();
	auto& destination = DX12_EXTRACT_BUFFER(gpu.buffers[dstId].GetDevBuffer()->GetBuffer())->GetDX12Resource();
	pList->TrackResourceUsage(source, D3D12_RESOURCE_STATE_COPY_SOURCE, CMDTYPE_WRITE, CMDTYPE_READ);
	pList->TrackResourceUsage(destination, D3D12_RESOURCE_STATE_COPY_DEST, CMDTYPE_ANY, CMDTYPE_WRITE);
	pList->PendingResourceBarriers();
	uint64 sourceOffset = 0;
	for (const SBvhUploadRange& range : ranges)
	{
		if (!range.count)
			continue;
		pList->GetD3D12CommandList()->CopyBufferRegion(destination.GetD3D12Resource(), uint64(range.dstOffset) * stride,
			source.GetD3D12Resource(), sourceOffset, uint64(range.count) * stride);
		pList->m_nCommands += CLCOUNT_COPY;
		sourceOffset += uint64(range.count) * stride;
	}
	return true;
}
#endif
// End of Code Modification - BVH Batched Pose Uploads

// Code Modification - BVH Wide Nodes: Convert one published binary tree and pad it to the binary node count, so the
// wide copies of consecutive meshes keep the binary offsets and a batch still goes up in one copy.
static bool AppendWideBvhNodes(const I3DEngine::SSvoBvhBuffer& binary, std::vector<SvoBvhWide::SWideNode>& out)
{
	const uint32 count = binary.Count();
	std::vector<SvoBvhWide::SWideNode> converted;
	if (binary.stride != sizeof(SvoBvhWide::SBinaryNode)
	    || !SvoBvhWide::Convert(reinterpret_cast<const SvoBvhWide::SBinaryNode*>(binary.data.data()), count, converted)
	    || converted.size() > count)
		return false;
	out.insert(out.end(), converted.begin(), converted.end());
	out.resize(out.size() + (count - converted.size()), SvoBvhWide::SWideNode());
	return true;
}
// End of Code Modification - BVH Wide Nodes

void CSvoRenderer::UpdateBvhGpuScene()
{
	SSvoBvhGpuScene& gpu = m_bvhGpu;
	gpu.bReady = false;

	// Code Modification - Probe GI: Reuse the shared upload when the diffuse field is an active consumer.
	bool probeGIRequested = false;
#if CRY_PLATFORM_WINDOWS && (CRY_RENDERER_DIRECT3D == 110 || CRY_RENDERER_DIRECT3D == 120)
	probeGIRequested = m_texInfo.pProbeGILights != nullptr;
#endif
	if (!IsBvhReflectionRequested() && !probeGIRequested && !IsRayTracedAORequested() // Code Modification - RTAO: Another consumer of the upload.
	    && !CRenderer::IsWaterReflectionRayTraceRequested() // Code Modification - Water Reflections: The water Ray Trace mode is one more consumer.
	    && !IsRayTracedSunShadowRequested()) // Code Modification - RT Sun Shadows: One more consumer of the upload.
	// End of Code Modification - Probe GI
	{
		const bool hasScene = gpu.capacity[SSvoBvhGpuScene::eBuffer_Triangles] || gpu.atlasSize;
#if (CRY_RENDERER_DIRECT3D >= 120)
		// Code Modification - DX12 BVH Mode Transitions: Reuse upload buffers across rapid mode switches.
		// Expire them while the mode is idle so other modes recover the memory.
		static const bool retainUploads = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "bvhreflectionretainuploads") != nullptr;
		if (hasScene)
		{
			constexpr float uploadRetentionSeconds = 3.0f;
			if (retainUploads)
				gpu.uploadRetentionDeadline = gEnv->pTimer->GetAsyncCurTime() + uploadRetentionSeconds;
			ReleaseBvhGpuScene(retainUploads);
		}
		else if (gpu.uploadRetentionDeadline != 0.0f && gEnv->pTimer->GetAsyncCurTime() >= gpu.uploadRetentionDeadline)
		{
			gpu.uploadRetentionDeadline = 0.0f;
			ReleaseBvhGpuScene(false);
			static const bool logBackend = gEnv->pSystem->GetICmdLine()->FindArg(eCLAT_Pre, "bvhreflectionbackendlog") != nullptr;
			if (logBackend)
				CryLogAlways("DX12 BVH upload retention expired: releasing inactive upload buffers");
		}
		// End of Code Modification - DX12 BVH Mode Transitions
#else
		if (hasScene)
			ReleaseBvhGpuScene(false);
#endif
		return;
	}

#if (CRY_RENDERER_DIRECT3D >= 120)
	// Code Modification - DX12 BVH Mode Transitions: Active BVH use ends the idle interval.
	gpu.uploadRetentionDeadline = 0.0f;
#endif
	const I3DEngine::SSvoBvhGeometry* pGeometry = m_texInfo.pBvhGeometry;
	I3DEngine::SSvoBvhInstances* pInstances = m_texInfo.pBvhInstances;
	if (!pGeometry || !pInstances || !m_pPasses)
		return;

	// Code Modification - BVH CPU Profiling
	bool atlasesReady;
	{
		CRY_PROFILE_SECTION(PROFILE_RENDERER, "BVH Check Material Atlases");
		atlasesReady = CheckBvhMaterialAtlases();
	}
	if (!atlasesReady)
		return;
	// End of Code Modification - BVH CPU Profiling

#if (CRY_RENDERER_DIRECT3D >= 120)
	// Code Modification - BVH GPU Local Scene Buffers: Changing the memory type recreates the four buffers and sends
	// their contents again.
	const bool wantLocalBuffers = e_svoTI_BVH_GpuLocalBuffers != 0;
	if (gpu.localSceneBuffers != wantLocalBuffers)
	{
		for (const auto id : { SSvoBvhGpuScene::eBuffer_TlasNodes, SSvoBvhGpuScene::eBuffer_Instances,
		                       SSvoBvhGpuScene::eBuffer_Materials, SSvoBvhGpuScene::eBuffer_HitMaterialMaps })
		{
			gpu.buffers[id].Release();
			gpu.capacity[id] = 0;
		}
		gpu.uploadedMaterials.clear();
		gpu.uploadedHitMaps.clear();
		gpu.pInstances = nullptr;
		gpu.numTlasNodes = 0;
		gpu.localSceneBuffers = wantLocalBuffers;
	}
	// End of Code Modification - BVH GPU Local Scene Buffers
#endif

	// ---- Mesh buffers. A new layout, or one that outgrew the buffers, starts over with fresh room to grow.
	const uint32 numNodes = pGeometry->numNodes;
	const uint32 numCorners = pGeometry->numTriangles * 3;
	// Code Modification - BVH Wide Nodes: Switching the layout, or outgrowing the binary half, starts a new upload.
	const bool wantWideNodes = e_svoTI_BVH_WideNodes != 0
	// Code Modification - Probe GI Wide BVH: Probe GI rays also walk the wide copy, so upload it without RT reflections.
	    || CRendererCVars::CV_r_GIProbeWideBvh != 0;
	// End of Code Modification - Probe GI Wide BVH
	if (gpu.layoutGeneration != pGeometry->layoutGeneration
	    || numNodes > gpu.capacity[SSvoBvhGpuScene::eBuffer_BlasNodes]
	    || numCorners > gpu.capacity[SSvoBvhGpuScene::eBuffer_Triangles]
	    || gpu.wideNodes != wantWideNodes || (gpu.wideNodes && numNodes > gpu.wideBlasBase))
	// End of Code Modification - BVH Wide Nodes
	{
		// Code Modification - BVH Geometry Upload: Only the shader copy backend needs UAV views of the mesh buffers.
		uint32 flags = CDeviceObjectFactory::USAGE_STRUCTURED | CDeviceObjectFactory::BIND_SHADER_RESOURCE;
		#if (CRY_RENDERER_DIRECT3D < 120)
			flags |= CDeviceObjectFactory::BIND_UNORDERED_ACCESS;
		#endif
		// End of Code Modification - BVH Geometry Upload
		// A quarter of spare room: enough that meshes trickling in rarely force a new allocation, without doubling the
		// memory of a large set.
		const uint32 nodeCapacity = numNodes + numNodes / 4 + 4096;
		const uint32 cornerCapacity = numCorners + numCorners / 4 + 3 * 4096;

		// Code Modification - BVH Wide Nodes: The wide copy takes the second half of the node buffer.
		const uint32 nodeBufferSize = wantWideNodes ? nodeCapacity * 2 : nodeCapacity;
		gpu.buffers[SSvoBvhGpuScene::eBuffer_BlasNodes].Create(nodeBufferSize, 64, DXGI_FORMAT_UNKNOWN, flags, nullptr);
		// End of Code Modification - BVH Wide Nodes
		gpu.buffers[SSvoBvhGpuScene::eBuffer_Triangles].Create(cornerCapacity, 16, DXGI_FORMAT_UNKNOWN, flags, nullptr);
		gpu.buffers[SSvoBvhGpuScene::eBuffer_Attributes].Create(cornerCapacity, 8, DXGI_FORMAT_UNKNOWN, flags, nullptr);
		// Code Modification - BVH Buffer Allocation Failure: Retire the partial layout before any draw can see it.
		if (!gpu.buffers[SSvoBvhGpuScene::eBuffer_BlasNodes].IsAvailable()
			|| !gpu.buffers[SSvoBvhGpuScene::eBuffer_Triangles].IsAvailable()
			|| !gpu.buffers[SSvoBvhGpuScene::eBuffer_Attributes].IsAvailable())
		{
			ReleaseBvhGpuScene(false);
			return;
		}
		// End of Code Modification - BVH Buffer Allocation Failure
		// Code Modification - BVH Wide Nodes: Capacity covers both halves; the binary half ends at wideBlasBase.
		gpu.capacity[SSvoBvhGpuScene::eBuffer_BlasNodes] = nodeBufferSize;
		gpu.wideNodes = wantWideNodes;
		gpu.wideValid = wantWideNodes;
		gpu.wideBlasBase = wantWideNodes ? nodeCapacity : 0;
		gpu.wideTlasStart = 0;
		gpu.wideTlasCount = 0;
		// End of Code Modification - BVH Wide Nodes
		gpu.capacity[SSvoBvhGpuScene::eBuffer_Triangles] = cornerCapacity;
		gpu.capacity[SSvoBvhGpuScene::eBuffer_Attributes] = cornerCapacity;

		gpu.layoutGeneration = pGeometry->layoutGeneration;
		gpu.numUploadedMeshes = 0;
		// Code Modification - SVOGI Deformable Reflections: Reallocation invalidates every uploaded mesh payload.
		gpu.uploadedMeshData.clear();
		gpu.uploadedGeometryGeneration = 0;
		// End of Code Modification - SVOGI Deformable Reflections
		// The instances on the GPU pointed into the old buffers.
		gpu.pInstances = nullptr;
		gpu.numTlasNodes = 0;
	}

	// ---- Meshes not on the GPU yet, oldest first, up to this frame's byte budget. Their places are contiguous (the
	// layout only grows at its end), so one copy per buffer moves the whole batch.
	const uint32 numMeshes = uint32(pGeometry->meshes.size());
	if (gpu.numUploadedMeshes < numMeshes)
	{
		CRY_PROFILE_SECTION(PROFILE_RENDERER, "BVH Upload Meshes"); // Code Modification - BVH CPU Profiling
		// Code Modification - BVH Geometry Upload Continuity: A new layout, or buffers that had to grow, drop the instance
		// snapshot, and nothing was traced until every mesh was sent again at the per-frame budget: the reflection fell back
		// to the probes for those frames, which is what a camera cut (F1) or a quality preset that adds geometry showed. With
		// no snapshot on the GPU the whole set goes in this frame instead. This costs one longer frame at such a switch and a
		// staging buffer as large as the set; the budget still spreads meshes that arrive while a snapshot is traced.
		const size_t budget = gpu.pInstances ? size_t(max(e_svoTI_BVH_UploadKBPerFrame, 64)) * 1024 : ~size_t(0);
		// End of Code Modification - BVH Geometry Upload Continuity
		const uint32 first = gpu.numUploadedMeshes;
		uint32 last = first;
		size_t bytes = 0;
		std::vector<uint8> nodes, triangles, attributes;

		while (last < numMeshes)
		{
			const I3DEngine::SSvoBvhMeshData& data = *pGeometry->meshes[last].pData;
			// Code Modification - BVH Sway Positions Only: A swaying pose reads the attributes of its bind mesh.
			const I3DEngine::SSvoBvhBuffer& meshAttributes = data.GetAttributes();
			// End of Code Modification - BVH Sway Positions Only
			const size_t meshBytes = data.nodes.data.size() + data.triangles.data.size() + meshAttributes.data.size();
			// A single mesh may exceed the budget; it still has to go, alone.
			if (last > first && bytes + meshBytes > budget)
				break;
			nodes.insert(nodes.end(), data.nodes.data.begin(), data.nodes.data.end());
			triangles.insert(triangles.end(), data.triangles.data.begin(), data.triangles.data.end());
			attributes.insert(attributes.end(), meshAttributes.data.begin(), meshAttributes.data.end()); // Code Modification - BVH Sway Positions Only
			bytes += meshBytes;
			++last;
		}

		const I3DEngine::SSvoBvhMeshRange& firstRange = pGeometry->meshes[first];
		const bool bNodes = AppendBvhElements(m_pPasses->m_passBvhAppendNodes, "BvhAppendNodes", 0, SSvoBvhGpuScene::eBuffer_BlasNodes,
		                                      nodes.data(), uint32(nodes.size() / 64), 64, firstRange.nodeOffset);
		// Code Modification - BVH Wide Nodes: The same batch, converted, at the same offsets in the wide half.
		bool bWideNodes = true;
		if (gpu.wideNodes && gpu.wideValid)
		{
			std::vector<SvoBvhWide::SWideNode> wideNodes;
			for (uint32 i = first; i < last && gpu.wideValid; ++i)
				gpu.wideValid = AppendWideBvhNodes(pGeometry->meshes[i].pData->nodes, wideNodes);
			if (gpu.wideValid)
				bWideNodes = AppendBvhElements(m_pPasses->m_passBvhAppendNodes, "BvhAppendNodes", 0, SSvoBvhGpuScene::eBuffer_BlasNodes,
				                               wideNodes.data(), uint32(wideNodes.size()), 64, gpu.wideBlasBase + firstRange.nodeOffset);
		}
		// End of Code Modification - BVH Wide Nodes
		const bool bTriangles = AppendBvhElements(m_pPasses->m_passBvhAppendTriangles, "BvhAppendTriangles", 1, SSvoBvhGpuScene::eBuffer_Triangles,
		                                          triangles.data(), uint32(triangles.size() / 16), 16, firstRange.triOffset * 3);
		const bool bAttributes = AppendBvhElements(m_pPasses->m_passBvhAppendAttributes, "BvhAppendAttributes", 2, SSvoBvhGpuScene::eBuffer_Attributes,
		                                           attributes.data(), uint32(attributes.size() / 8), 8, firstRange.triOffset * 3);

		// The batch only counts when all three copies ran; otherwise the same meshes are sent again next frame. Copying a
		// batch twice is harmless, it writes the same data to the same places.
		if (bNodes && bTriangles && bAttributes && bWideNodes) // Code Modification - BVH Wide Nodes
		{
			gpu.numUploadedMeshes = last;
			// Code Modification - SVOGI Deformable Reflections: Record the exact pose sent in this batch.
			for (uint32 i = first; i < last; ++i)
				gpu.uploadedMeshData.push_back(pGeometry->meshes[i].pData);
			// End of Code Modification - SVOGI Deformable Reflections
		}
	}

	// Code Modification - SVOGI Deformable Reflections: Apply revised mesh ranges before publishing the matching TLAS.
	if (gpu.numUploadedMeshes == numMeshes && gpu.uploadedGeometryGeneration != pGeometry->generation)
	{
		CRY_PROFILE_SECTION(PROFILE_RENDERER, "BVH Upload Poses"); // Code Modification - BVH CPU Profiling
		// Code Modification - BVH Batched Pose Uploads: Collect the changed ranges here and copy them after the loop.
#if (CRY_RENDERER_DIRECT3D >= 120)
		const bool batchPoses = e_svoTI_BVH_BatchPoseUploads != 0;
		std::vector<SBvhUploadRange> nodeRanges, triangleRanges, attributeRanges, wideRanges;
		std::vector<std::vector<SvoBvhWide::SWideNode>> wideData;
		std::vector<uint32> changedMeshes;
#endif
		// End of Code Modification - BVH Batched Pose Uploads
		for (uint32 i = 0; i < numMeshes; ++i)
		{
			const I3DEngine::SSvoBvhMeshRange& range = pGeometry->meshes[i];
			if (gpu.uploadedMeshData[i] == range.pData)
				continue;
			const I3DEngine::SSvoBvhMeshData& data = *range.pData;
			// Code Modification - BVH Sway Positions Only: A new sway pose shares the attributes of the pose before it. Those
			// bytes are already at this mesh's offsets (meshes do not move within a layout), so only positions and nodes go.
			const bool bAttributesCurrent = e_svoTI_BVH_SwayPositionsOnly && gpu.uploadedMeshData[i]
				&& gpu.uploadedMeshData[i]->GetAttributeSource() == data.GetAttributeSource();
			const I3DEngine::SSvoBvhBuffer& meshAttributes = data.GetAttributes();
			// End of Code Modification - BVH Sway Positions Only
			// Code Modification - BVH Batched Pose Uploads
#if (CRY_RENDERER_DIRECT3D >= 120)
			if (batchPoses)
			{
				nodeRanges.push_back({ data.nodes.data.data(), data.nodes.Count(), range.nodeOffset });
				triangleRanges.push_back({ data.triangles.data.data(), data.triangles.Count(), range.triOffset * 3 });
				if (!bAttributesCurrent) // Code Modification - BVH Sway Positions Only
					attributeRanges.push_back({ meshAttributes.data.data(), meshAttributes.Count(), range.triOffset * 3 });
				if (gpu.wideNodes && gpu.wideValid)
				{
					CRY_PROFILE_SECTION(PROFILE_RENDERER, "BVH Upload Poses Wide Convert"); // Code Modification - BVH CPU Profiling
					wideData.emplace_back();
					gpu.wideValid = AppendWideBvhNodes(data.nodes, wideData.back());
					if (gpu.wideValid)
						wideRanges.push_back({ wideData.back().data(), uint32(wideData.back().size()), gpu.wideBlasBase + range.nodeOffset });
				}
				changedMeshes.push_back(i);
				continue;
			}
#endif
			// End of Code Modification - BVH Batched Pose Uploads
			if (!AppendBvhElements(m_pPasses->m_passBvhAppendNodes, "BvhAppendNodes", 0, SSvoBvhGpuScene::eBuffer_BlasNodes,
			                       data.nodes.data.data(), data.nodes.Count(), data.nodes.stride, range.nodeOffset)
			    || !AppendBvhElements(m_pPasses->m_passBvhAppendTriangles, "BvhAppendTriangles", 1, SSvoBvhGpuScene::eBuffer_Triangles,
			                          data.triangles.data.data(), data.triangles.Count(), data.triangles.stride, range.triOffset * 3)
			    // Code Modification - BVH Sway Positions Only: Attributes already current on the GPU are not sent again.
			    || (!bAttributesCurrent && !AppendBvhElements(m_pPasses->m_passBvhAppendAttributes, "BvhAppendAttributes", 2, SSvoBvhGpuScene::eBuffer_Attributes,
			                          meshAttributes.data.data(), meshAttributes.Count(), meshAttributes.stride, range.triOffset * 3)))
			    // End of Code Modification - BVH Sway Positions Only
			{
				// A partial upload must never be traced against the previous TLAS.
				gpu.pInstances = nullptr;
				gpu.numTlasNodes = 0;
				return;
			}
			// Code Modification - BVH Wide Nodes: A refitted pose replaces its wide copy too.
			if (gpu.wideNodes && gpu.wideValid)
			{
				std::vector<SvoBvhWide::SWideNode> wideNodes;
				gpu.wideValid = AppendWideBvhNodes(data.nodes, wideNodes);
				if (gpu.wideValid && !AppendBvhElements(m_pPasses->m_passBvhAppendNodes, "BvhAppendNodes", 0, SSvoBvhGpuScene::eBuffer_BlasNodes,
				                                        wideNodes.data(), uint32(wideNodes.size()), 64, gpu.wideBlasBase + range.nodeOffset))
				{
					gpu.pInstances = nullptr;
					gpu.numTlasNodes = 0;
					return;
				}
			}
			// End of Code Modification - BVH Wide Nodes

			gpu.uploadedMeshData[i] = range.pData;
		}
		// Code Modification - BVH Batched Pose Uploads: The meshes count as sent only after every copy is recorded.
#if (CRY_RENDERER_DIRECT3D >= 120)
		if (!changedMeshes.empty())
		{
			gpu.poseStagingSlot = (gpu.poseStagingSlot + 1) % SSvoBvhGpuScene::kPoseStagingRing; // Code Modification - BVH Pose Upload Ring
			CRY_PROFILE_SECTION(PROFILE_RENDERER, "BVH Upload Poses Copy"); // Code Modification - BVH CPU Profiling
			if (gpu.wideNodes && gpu.wideValid)
				nodeRanges.insert(nodeRanges.end(), wideRanges.begin(), wideRanges.end());
			if (!UploadBvhRanges(gpu, 0, SSvoBvhGpuScene::eBuffer_BlasNodes, nodeRanges, 64)
			    || !UploadBvhRanges(gpu, 1, SSvoBvhGpuScene::eBuffer_Triangles, triangleRanges, 16)
			    || !UploadBvhRanges(gpu, 2, SSvoBvhGpuScene::eBuffer_Attributes, attributeRanges, 8))
			{
				gpu.pInstances = nullptr;
				gpu.numTlasNodes = 0;
				return;
			}
			for (const uint32 i : changedMeshes)
				gpu.uploadedMeshData[i] = pGeometry->meshes[i].pData;
		}
#endif
		// End of Code Modification - BVH Batched Pose Uploads
		gpu.uploadedGeometryGeneration = pGeometry->generation;
	}
	// End of Code Modification - SVOGI Deformable Reflections

	// ---- Instances. A snapshot is taken over only when every mesh it can point at is on the GPU; until then the
	// previous one stays, and it stays valid because no mesh ever moves within a layout.
	if (pInstances->tlasNodes.Count() == 0)
	{
		gpu.pInstances = nullptr;
		gpu.numTlasNodes = 0;
	}
	else if (gpu.pInstances != pInstances && gpu.numUploadedMeshes == numMeshes && pInstances->geometryGeneration == pGeometry->generation)
	{
		CRY_PROFILE_SECTION(PROFILE_RENDERER, "BVH Upload Instances"); // Code Modification - BVH CPU Profiling
		// Code Modification - BVH Buffer Allocation Failure: A partial instance upload cannot be used with the previous snapshot.
		// Code Modification - BVH Wide Nodes: The wide TLAS follows the binary one in the same buffer.
		const I3DEngine::SSvoBvhBuffer* pTlasNodes = &pInstances->tlasNodes;
		I3DEngine::SSvoBvhBuffer tlasWithWide;
		gpu.wideTlasStart = 0;
		gpu.wideTlasCount = 0;
		if (gpu.wideNodes && gpu.wideValid)
		{
			std::vector<SvoBvhWide::SWideNode> wideTlas;
			if (pInstances->tlasNodes.stride == sizeof(SvoBvhWide::SBinaryNode)
			    && SvoBvhWide::Convert(reinterpret_cast<const SvoBvhWide::SBinaryNode*>(pInstances->tlasNodes.data.data()), pInstances->tlasNodes.Count(), wideTlas)
			    && !wideTlas.empty())
			{
				tlasWithWide.stride = pInstances->tlasNodes.stride;
				tlasWithWide.data = pInstances->tlasNodes.data;
				const uint8* pWide = reinterpret_cast<const uint8*>(wideTlas.data());
				tlasWithWide.data.insert(tlasWithWide.data.end(), pWide, pWide + wideTlas.size() * sizeof(SvoBvhWide::SWideNode));
				pTlasNodes = &tlasWithWide;
				gpu.wideTlasStart = pInstances->tlasNodes.Count();
				gpu.wideTlasCount = uint32(wideTlas.size());
			}
		}
		if (!UploadBvhBuffer(SSvoBvhGpuScene::eBuffer_TlasNodes, pTlasNodes->data.data(), pTlasNodes->Count(), pTlasNodes->stride)
			|| !UploadBvhBuffer(SSvoBvhGpuScene::eBuffer_Instances, pInstances->instances.data.data(), pInstances->instances.Count(), pInstances->instances.stride))
		// End of Code Modification - BVH Wide Nodes
		{
			gpu.pInstances = nullptr;
			gpu.numTlasNodes = 0;
			return;
		}
		// End of Code Modification - BVH Buffer Allocation Failure
		gpu.pInstances = pInstances;
		gpu.numTlasNodes = pInstances->tlasNodes.Count();
		// Code Modification - BVH Material Uploads: Instance updates can leave the resolved material table unchanged.
		// Keep its GPU copy for the byte comparison below, including when vegetation publishes a new pose.
	}

	if (!gpu.pInstances)
		return;

	// ---- Material records of the instances on the GPU. The 3D engine leaves the atlas slice open, because only the
	// renderer knows which textures are loaded and where they sit. Slices can move when the least recently used one is
	// replaced, so this runs every frame; it is a few hundred records.
	// Code Modification - BVH Hair Texture Coordinates: Resolve atlas slices using the shared material stride.
	using SMaterialRecord = I3DEngine::SSvoBvhMaterial;
	const I3DEngine::SSvoBvhInstances& active = *gpu.pInstances;
	const uint32 numMaterials = active.materials.Count();
	gpu.materials = active.materials.data;
	SMaterialRecord* pRecords = reinterpret_cast<SMaterialRecord*>(gpu.materials.data());

	// Alpha tested materials ask for their slices first: without its texture a cut out surface cannot be drawn
	// correctly at all, while an opaque one still has its average colour.
	for (int pass = 0; pass < 2; ++pass)
	{
		for (uint32 i = 0; i < numMaterials; ++i)
		{
			// Code Modification - SVOGI Triangle Reflections Terrain: Terrain records read their colour elsewhere.
			if (pRecords[i].emissiveAndSlice[3] < -1.5f)
				continue;
			// End of Code Modification - SVOGI Triangle Reflections Terrain
			const float alphaRef = pRecords[i].diffuseAndAlphaRef[3];
			const bool bAlphaTested = alphaRef > 0.0f && alphaRef <= 1.0f;
			if (bAlphaTested != (pass == 0))
				continue;

			const int sliceCode = GetBvhMaterialSliceCode(active.materialTextureIds[i]);
			pRecords[i].emissiveAndSlice[3] = float(sliceCode);
			if (sliceCode >= 0)
				continue;

			if (bAlphaTested)
			{
				// No texture, so no cut out shape. Treating the surface as solid would turn leaves and hair cards into
				// opaque plates; the ray ignores it instead, and the voxel reflection shows through until the texture
				// has its slice.
				pRecords[i].diffuseAndAlphaRef[3] = 2.0f;
			}
			// Code Modification - SVOGI Terrain Reflection Color: A missing detail slice falls back to the macro color and retains the authored tint.
			else if (pRecords[i].diffuseAndAlphaRef[3] >= -0.5f)
			{
				const Vec3& tint = active.materialFallbackTints[i];
				pRecords[i].diffuseAndAlphaRef[0] *= tint.x;
				pRecords[i].diffuseAndAlphaRef[1] *= tint.y;
				pRecords[i].diffuseAndAlphaRef[2] *= tint.z;
			}
		}
	}
	// Code Modification - BVH Hit Materials: Reserve base-color and alpha slices first, then request the extra maps.
	// Code Modification - RT Reflections Blend Layer Without Maps: With the maps off, the table carries only the colour layers: the blend
	// layer colour (layer-2 diffuse and mask) and the vertex colour flag (Code Modification - RT Reflections Vertex Colors). Every
	// other map stays -1, so the hit shaders keep the material constants for it and the atlas spends no slices on normal, gloss,
	// specular, emission, detail or translucency.
	const bool bBlendLayerOnly = !e_svoTI_BVH_HitMaterialMaps && (r_RT_Reflections_BlendLayer || r_RT_Reflections_VertexColors);
	if ((e_svoTI_BVH_HitMaterialMaps || bBlendLayerOnly) && active.hitMaterialMaps.size() == numMaterials)
	// End of Code Modification - RT Reflections Blend Layer Without Maps
	{
		std::vector<I3DEngine::SSvoBvhHitMaterialMaps> slices;
		slices.reserve(numMaterials);
		for (const auto& source : active.hitMaterialMaps)
		{
			const Vec4i& ids = source.maps;
			auto& resolved = slices.emplace_back(source);
			// Code Modification - RT Reflections Blend Layer Without Maps: No regular map, detail or translucency in the colour-only table.
			if (bBlendLayerOnly)
			{
				resolved.maps = Vec4i(-1, -1, -1, -1);
				resolved.detailMap = 0;
				resolved.transmittance = Vec4(0.0f, 0.0f, 0.0f, 0.0f);
				continue;
			}
			// End of Code Modification - RT Reflections Blend Layer Without Maps
			// Code Modification - BVH Emittance: An unresolved map must not behave like an unmasked emitter.
			const int emittanceSlice = GetBvhMaterialSliceCode(ids.w);
			resolved.maps = Vec4i(GetBvhMaterialSliceCode(ids.x), GetBvhMaterialSliceCode(ids.y),
				GetBvhMaterialSliceCode(ids.z), ids.w > 0 && emittanceSlice < 0 ? -2 : emittanceSlice);
			// End of Code Modification - BVH Emittance
		}
		// Code Modification - RT Reflections Blend Layer: Resolved after the regular maps and before detail, because the blend
		// layer covers more of the surface. Off (or no mask) uploads -1 everywhere, so the hit shaders skip all blend work; the
		// comparison below re-uploads when the setting changes.
		for (auto& resolved : slices)
		{
			const Vec4i ids = resolved.blendMaps;
			// Code Modification - RT Reflections Blend Layer Without Maps: Colour only: the layer-2 normal and gloss maps stay off like the
			// base layer's, and are left unresolved so they request no atlas slice.
			if (bBlendLayerOnly)
			{
				resolved.blendMaps = r_RT_Reflections_BlendLayer && ids.w > 0
					? Vec4i(GetBvhMaterialSliceCode(ids.x), -1, -1, GetBvhMaterialSliceCode(ids.w)) : Vec4i(-1, -1, -1, -1);
				continue;
			}
			// End of Code Modification - RT Reflections Blend Layer Without Maps
			resolved.blendMaps = r_RT_Reflections_BlendLayer && ids.w > 0
				? Vec4i(GetBvhMaterialSliceCode(ids.x), GetBvhMaterialSliceCode(ids.y), GetBvhMaterialSliceCode(ids.z), GetBvhMaterialSliceCode(ids.w))
				: Vec4i(-1, -1, -1, -1);
		}
		// End of Code Modification - RT Reflections Blend Layer
		// Code Modification - RT Reflections Vertex Colors: Off uploads no flag, so the hits keep the original albedo.
		if (!r_RT_Reflections_VertexColors)
		{
			for (auto& resolved : slices)
				resolved.blendTiling.z = 0.0f;
		}
		// End of Code Modification - RT Reflections Vertex Colors
		// Code Modification - BVH Hit Material Detail: Give the regular material maps priority over tiled details.
		for (auto& resolved : slices)
			resolved.detailMap = GetBvhMaterialSliceCode(resolved.detailMap);
		// End of Code Modification - BVH Hit Material Detail
		// Code Modification - RT Reflections Vegetation Translucency: Off uploads zero transmittance, so the hit shaders skip the
		// back light and its shadow ray; the comparison below re-uploads when the setting changes.
		if (!r_RT_Reflections_VegetationTranslucency)
		{
			for (auto& resolved : slices)
				resolved.transmittance = Vec4(0.0f, 0.0f, 0.0f, 0.0f);
		}
		// End of Code Modification - RT Reflections Vegetation Translucency
		if (!gpu.buffers[SSvoBvhGpuScene::eBuffer_HitMaterialMaps].IsAvailable()
			|| gpu.uploadedHitMaps.size() != slices.size()
			|| memcmp(gpu.uploadedHitMaps.data(), slices.data(), slices.size() * sizeof(slices[0])) != 0)
		{
			// Code Modification - BVH Buffer Allocation Failure: Retry before publishing the material map cache.
			if (!UploadBvhBuffer(SSvoBvhGpuScene::eBuffer_HitMaterialMaps, slices.data(), numMaterials, sizeof(slices[0])))
				return;
			gpu.uploadedHitMaps.swap(slices);
			// Code Modification - RT Reflections Blend Layer Without Maps: Without the maps, the material permutation runs only when a
			// blend layer is resolved or a material takes the vertex colour, so scenes without either keep the original path.
			gpu.uploadedHitMapsHaveBlend = std::any_of(gpu.uploadedHitMaps.begin(), gpu.uploadedHitMaps.end(),
				[](const I3DEngine::SSvoBvhHitMaterialMaps& record)
				{ return (record.blendMaps.w >= 0 && record.blendMaps.x >= 0) || record.blendTiling.z > 0.0f; });
			// End of Code Modification - RT Reflections Blend Layer Without Maps
		}
	}
	// End of Code Modification - BVH Hit Materials
	{
		CRY_PROFILE_SECTION(PROFILE_RENDERER, "BVH Upload Material Atlases"); // Code Modification - BVH CPU Profiling
		UploadBvhMaterialAtlases();
	}

	if (!gpu.buffers[SSvoBvhGpuScene::eBuffer_Materials].IsAvailable() || gpu.materials != gpu.uploadedMaterials)
	{
		// Code Modification - BVH Buffer Allocation Failure: Keep the pending materials for retry.
		if (!UploadBvhBuffer(SSvoBvhGpuScene::eBuffer_Materials, gpu.materials.data(), numMaterials, sizeof(SMaterialRecord)))
			return;
		gpu.uploadedMaterials = gpu.materials;
	}

	gpu.bReady = true;
}
// End of Code Modification - SVOGI Triangle Reflections GPU Scene

// Code Modification - SVOGI Triangle Reflections Material Atlas: Diffuse textures of the reflected materials, copied
// mip by mip into texture arrays the trace shaders can index by slice.
bool CSvoRenderer::CheckBvhMaterialAtlases()
{
	SSvoBvhGpuScene& gpu = m_bvhGpu;

	int size = 64;
	while (size < e_svoTI_BVH_MaterialTexRes && size < 2048)
		size *= 2;
	const int numSlices = clamp_tpl(e_svoTI_BVH_MaterialSlices, 1, 1023);

	if (gpu.atlasSize == size && gpu.atlases[0].pTexArray && int(gpu.atlases[0].items.size()) == numSlices)
		return true;

	// One uncompressed array, plus the scratch target every texture is prepared in. Both carry the full mip chain, so
	// all levels of a slice can be copied over in one go.
	SSvoBvhMaterialAtlas& atlas = gpu.atlases[0];
	stack_string name;
	name.Format("$SvoBvhMaterialAtlas_%d_%d", size, numSlices);
	atlas.pTexArray = CTexture::GetOrCreateTextureArray(name.c_str(), size, size, numSlices, CTexture::CalcNumMips(size, size), eTT_2DArray, FT_DONT_STREAM, eTF_R8G8B8A8);
	atlas.items.assign(numSlices, SSvoBvhMaterialAtlas::SItem());
	atlas.sliceOfTexture.clear(); // Code Modification - BVH Material Slice Map: The map mirrors the emptied slices.
	name.Format("$SvoBvhMaterialScratch_%d", size);
	gpu.pAtlasScratch = CTexture::GetOrCreateRenderTarget(name.c_str(), size, size, Clr_Unknown, eTT_2D, FT_DONT_STREAM | FT_FORCE_MIPS, eTF_R8G8B8A8);
	if (!atlas.pTexArray || (atlas.pTexArray->GetFlags() & FT_FAILED)
	    || !gpu.pAtlasScratch || (gpu.pAtlasScratch->GetFlags() & FT_FAILED)
	    || gpu.pAtlasScratch->GetNumMips() != atlas.pTexArray->GetNumMips())
	{
		gpu.atlasSize = 0;
		return false;
	}

	gpu.atlasSize = size;
	// Every slice assignment is gone with the old arrays.
	gpu.uploadedMaterials.clear();
	return true;
}

// Returns slice + array * 1024 + first copied mip * 4096 (see SvoBvhSampleMaterialAtlas), or -1 when the texture cannot
// be sampled from an atlas this frame.
int CSvoRenderer::GetBvhMaterialSliceCode(int textureId)
{
	SSvoBvhGpuScene& gpu = m_bvhGpu;
	SSvoBvhMaterialAtlas& atlas = gpu.atlases[0];

	// Any loaded 2D texture can be drawn into a slice, whatever its size, aspect or format.
	CTexture* pTexture = textureId > 0 ? CTexture::GetByID(textureId) : nullptr;
	if (!pTexture || !atlas.pTexArray || !pTexture->IsLoaded() || pTexture->GetTexType() != eTT_2D || !pTexture->GetDevTexture())
		return -1;

	const int frame = gRenDev->GetRenderFrameID();

	int slice = -1;
	int oldestSlice = -1;
	int oldestFrame = frame;
	// Code Modification - BVH Material Slice Map: A texture already in a slice is found without scanning all slices. A
	// miss runs the unchanged scan over the same LRU state, so the same slice is picked as before.
	const auto itMapped = atlas.sliceOfTexture.find(pTexture);
	if (itMapped != atlas.sliceOfTexture.end())
		slice = itMapped->second;
	else
	// End of Code Modification - BVH Material Slice Map
	for (int i = 0, n = int(atlas.items.size()); i < n; ++i)
	{
		if (atlas.items[i].pTexture == pTexture)
		{
			slice = i;
			break;
		}
		if (atlas.items[i].accessFrame < oldestFrame)
		{
			oldestFrame = atlas.items[i].accessFrame;
			oldestSlice = i;
		}
	}

	if (slice < 0)
	{
		// Every slice was used this frame: the texture waits, its material shows the average colour meanwhile.
		if (oldestSlice < 0)
			return -1;
		slice = oldestSlice;
		// Code Modification - BVH Material Slice Map: The evicted texture leaves the map, the new one takes its slice.
		if (atlas.items[slice].pTexture)
			atlas.sliceOfTexture.erase(atlas.items[slice].pTexture.get());
		atlas.sliceOfTexture[pTexture] = slice;
		// End of Code Modification - BVH Material Slice Map
		atlas.items[slice].pTexture = pTexture;
		atlas.items[slice].lowestTransferredMip = 100;
	}

	SSvoBvhMaterialAtlas::SItem& item = atlas.items[slice];
	item.accessFrame = frame;

	// Nothing drawn yet: the slice still holds the previous texture.
	if (item.lowestTransferredMip >= 100)
		return -1;

	return slice;
}

void CSvoRenderer::UploadBvhMaterialAtlases()
{
	SSvoBvhGpuScene& gpu = m_bvhGpu;
	SSvoBvhMaterialAtlas& atlas = gpu.atlases[0];
	if (!atlas.pTexArray || !gpu.pAtlasScratch || !CShaderMan::s_shPostEffects)
		return;

	const int frame = gRenDev->GetRenderFrameID();
	const int atlasSize = atlas.pTexArray->GetWidth();
	const int numMips = atlas.pTexArray->GetNumMips();
	// Each fill is a draw, a mip chain and a copy. A few per frame keep a newly entered area from stalling the frame;
	// the materials still waiting show their average colour for those frames.
	int fillsLeft = 4;

	for (uint32 slice = 0, numSlices = uint32(atlas.items.size()); slice < numSlices && fillsLeft > 0; ++slice)
	{
		SSvoBvhMaterialAtlas::SItem& item = atlas.items[slice];
		if (!item.pTexture || item.accessFrame != frame)
			continue;

		CTexture* pSource = item.pTexture;
		const int sourceSize = max(pSource->GetWidth(), pSource->GetHeight());
		const int8 availableMip = pSource->IsStreamed() ? pSource->StreamGetLoadedMip() : 0;

		// Ask the streamer for more only while the texture holds less detail than a slice can show.
		if (pSource->IsStreamed() && availableMip > 0 && (sourceSize >> availableMip) < atlasSize)
		{
			pSource->PrecacheAsynchronously(0.0f, FPR_STARTLOADING | FPR_HIGHPRIORITY, pSource->GetStreamRoundInfo(0).nRoundUpdateId + 1);
			pSource->PrecacheAsynchronously(0.0f, FPR_STARTLOADING | FPR_HIGHPRIORITY, pSource->GetStreamRoundInfo(1).nRoundUpdateId + 1);
		}

		// Fill a new slice, or one whose texture has since loaded a finer level the slice can still gain from.
		const bool bNeverFilled = item.lowestTransferredMip >= 100;
		if (!bNeverFilled)
		{
			const bool bNothingFiner = availableMip >= item.lowestTransferredMip;
			const bool bSliceAlreadyFull = (sourceSize >> item.lowestTransferredMip) >= atlasSize;
			if (bNothingFiner || bSliceAlreadyFull)
				continue;
		}

		// 1. Resize the texture into the scratch target. The default view of an sRGB texture converts to linear when
		//    it is read, so the slice ends up holding linear colour and the reflection shader uses it as it is.
		static CCryNameTSCRC techTexToTex("TextureToTexture");
		CSvoFullscreenPass& rp = m_pPasses->m_passBvhAtlasBlit;
		rp.SetPrimitiveFlags(CRenderPrimitive::eFlags_None);
		rp.SetPrimitiveType(CRenderPrimitive::ePrim_ProceduralTriangle);
		rp.SetRenderTarget(0, gpu.pAtlasScratch);
		// Code Modification - BVH Hit Materials: UNORM atlas slices must preserve the sign of signed normal maps.
		const ETEX_Format sourceFormat = pSource->GetDstFormat();
		const bool bSigned = sourceFormat == eTF_BC5S || sourceFormat == eTF_R8G8S || sourceFormat == eTF_R16G16S
			|| sourceFormat == eTF_R8G8B8A8S || sourceFormat == eTF_R16G16B16A16S;
		static CCryNameTSCRC techSignedToUnorm("TextureSignedXYToUnorm");
		rp.SetTechnique(CShaderMan::s_shPostEffects, bSigned ? techSignedToUnorm : techTexToTex, 0);
		rp.SetState(GS_NODEPTHTEST);
		rp.SetTextureSamplerPair(0, pSource, EDefaultSamplerStates::TrilinearClamp);
		rp.BeginConstantUpdate();
		// The draw does nothing while its shader is still compiling; the slice then stays unfilled and is tried again.
		if (!rp.Execute())
			continue;

		// Code Modification - BVH Gloss Mips: Use the authored filtering for the single-channel BC4
		// smoothness maps. Averaging the atlas base level again loses the source mip's contrast.
		CTexture* pAuthoredMipSource = sourceFormat == eTF_BC4U && pSource->GetNumMips() > 1 ? pSource : nullptr;
		m_pPasses->m_passBvhAtlasMips.Execute(gpu.pAtlasScratch, 0, pAuthoredMipSource);
		// End of Code Modification - BVH Gloss Mips

		// 3. Copy all levels into the slice. Same format and size on both sides, so this is a plain copy.
		const SResourceRegionMapping mapping =
		{
			{ 0, 0, 0, 0 },                                                         // src position
			{ 0, 0, 0, D3D11CalcSubresource(0, slice, numMips) },                   // dst position
			{ UINT(atlasSize), UINT(atlasSize), 1, UINT(numMips) },                 // size
			D3D11_COPY_NO_OVERWRITE_REVERT
		};
		GetDeviceObjectFactory().GetCoreCommandList().GetCopyInterface()->Copy(
			gpu.pAtlasScratch->GetDevTexture(),
			atlas.pTexArray->GetDevTexture(),
			mapping);

		item.lowestTransferredMip = availableMip;
		--fillsLeft;
	}
}
// End of Code Modification - SVOGI Triangle Reflections Material Atlas

// Code Modification - SVOGI Triangle Reflections Hardware Backend: Lets the ray tracing hardware of the GPU find the
// triangle. Everything around the search (rays, materials, lighting, composition) is shared with the software backend.
#if (CRY_RENDERER_DIRECT3D >= 120)
bool CSvoRenderer::InitBvhHardware()
{
	if (!m_bBvhHardwareInitTried)
	{
		m_bBvhHardwareInitTried = true;

		ID3D12Device* pDevice = GetDeviceObjectFactory().GetDX12Device()->GetD3D12Device();
		// Code Modification - RTAO: The ambient occlusion may have brought up the scene first; it is never initialized twice.
		if (!InitBvhHardwareScene())
		// End of Code Modification - RTAO
		{
			CryLogAlways("SVO triangle reflections: no inline ray queries on this device, using the software backend");
			return false;
		}

		// Compiled ahead of time as Shader Model 6.5; the shader system of the engine cannot produce it.
		CCryFile file;
		if (!file.Open("%ENGINE%/Shaders/HWScripts/SvoBvhHardwareTrace.cso", "rb"))
		{
			CryLogAlways("SVO triangle reflections: SvoBvhHardwareTrace.cso not found, using the software backend");
			return false;
		}
		std::vector<uint8> bytecode(file.GetLength());
		if (bytecode.empty() || file.ReadRaw(bytecode.data(), bytecode.size()) != bytecode.size())
			return false;

		if (!m_bvhHardwareTrace.Init(pDevice, bytecode.data(), bytecode.size()))
		{
			CryLogAlways("SVO triangle reflections: the hardware trace pipeline could not be created, using the software backend");
			return false; // Code Modification - DXR Warmup: Only query BLAS sizes for an available hardware pipeline.
		}

		// Code Modification - DXR Warmup: The first native BLAS size query can initialize the driver.
		// Use an actual uploaded mesh so the warmup matches the packer's layout and build flags.
		if (m_bvhGpu.numUploadedMeshes && !m_bBvhHardwareWarmupStarted) // Code Modification - RTAO: Once per device, whoever starts it.
		{
			m_bBvhHardwareWarmupStarted = true; // Code Modification - RTAO
			const auto& firstMesh = m_texInfo.pBvhGeometry->meshes[0];
			const SSvoBvhHardwareMesh mesh = { firstMesh.triOffset, firstMesh.numTriangles, m_bvhGpu.uploadedMeshData[0]->bDeformable };
			auto& triangles = m_bvhGpu.buffers[SSvoBvhGpuScene::eBuffer_Triangles];
			auto& resource = DX12_EXTRACT_BUFFER(triangles.GetDevBuffer()->GetBuffer())->GetDX12Resource();
			m_bvhHardwareScene.WarmUpPrebuild(mesh, resource.GetD3D12Resource());
		}
		// End of Code Modification - DXR Warmup
	}

	return m_bvhHardwareScene.IsSupported() && m_bvhHardwareTrace.IsReady();
}

// Code Modification - RTAO: The acceleration structure update of BvhHardwareTrace, moved here unchanged so the ambient
// occlusion can bring the structures up to date when no reflection traced this frame.
bool CSvoRenderer::UpdateBvhHardwareScene(ID3D12GraphicsCommandList* pCommandList, uint64 submissionFence, uint64 completedFence)
{
	SSvoBvhGpuScene& gpu = m_bvhGpu;
	auto bufferResource = [&](SSvoBvhGpuScene::EBuffer id) -> NCryDX12::CResource&
	{
		return DX12_EXTRACT_BUFFER(gpu.buffers[id].GetDevBuffer()->GetBuffer())->GetDX12Resource();
	};

	// Code Modification - BVH DXR Stability: Retire structures against the graphics queue timeline.
	m_bvhHardwareScene.BeginFrame(submissionFence, completedFence);
	// End of Code Modification - BVH DXR Stability
	// Code Modification - BVH DXR Refit Batching: Retire the optional allocation when serial refits are requested.
	if (!e_svoTI_BVH_DXRBatchRefits)
		m_bvhHardwareScene.DisableRefitBatching();
	// End of Code Modification - BVH DXR Refit Batching
	const I3DEngine::SSvoBvhGeometry* pGeometry = m_texInfo.pBvhGeometry;
	const D3D12_GPU_VIRTUAL_ADDRESS trianglesAddress = bufferResource(SSvoBvhGpuScene::eBuffer_Triangles).GetGPUVirtualAddress();

	if (m_bvhHardwareLayoutGeneration != gpu.layoutGeneration)
	{
		m_bvhHardwareScene.ResetGeometry();
		m_bvhHardwareLayoutGeneration = gpu.layoutGeneration;
		// Code Modification - SVOGI Deformable Reflections: Mesh revisions are specific to a packed layout.
		m_bvhHardwareGeometryGeneration = 0;
		m_bvhHardwareMeshData.clear();
		// End of Code Modification - SVOGI Deformable Reflections
		m_pBvhHardwareInstances = nullptr;
	}

	// Code Modification - SVOGI Deformable Reflections: Build arrivals and refit only uploaded meshes with a new pose.
	const uint32 firstNew = m_bvhHardwareScene.GetNumMeshes();
	if (firstNew < gpu.numUploadedMeshes || m_bvhHardwareGeometryGeneration != gpu.uploadedGeometryGeneration)
	{
		std::vector<SSvoBvhHardwareMesh> meshes(gpu.numUploadedMeshes);
		std::vector<uint32> changed;
		for (uint32 i = 0; i < gpu.numUploadedMeshes; ++i)
		{
			meshes[i].triOffset = pGeometry->meshes[i].triOffset;
			meshes[i].numTriangles = pGeometry->meshes[i].numTriangles;
			meshes[i].bDeformable = gpu.uploadedMeshData[i]->bDeformable;
			if (i < firstNew && m_bvhHardwareMeshData[i] != gpu.uploadedMeshData[i])
				changed.push_back(i);
		}

		if (firstNew < gpu.numUploadedMeshes)
		{
			// Code Modification - BVH GPU Profiling: Separate streamed mesh builds from pose refits.
			PROFILE_LABEL_SCOPE("TI_BVH_DXR_BLAS_BUILD");
			// End of Code Modification - BVH GPU Profiling
			if (!m_bvhHardwareScene.AppendGeometry(pCommandList, trianglesAddress, meshes.data(), uint32(meshes.size())))
				return false;
			m_bvhHardwareMeshData.insert(m_bvhHardwareMeshData.end(), gpu.uploadedMeshData.begin() + firstNew, gpu.uploadedMeshData.end());
			m_pBvhHardwareInstances = nullptr;
		}

		if (!changed.empty())
		{
			// Code Modification - BVH GPU Profiling: Track the cost of uploading a new pose to the acceleration structure.
			PROFILE_LABEL_SCOPE("TI_BVH_DXR_BLAS_REFIT");
			// End of Code Modification - BVH GPU Profiling
			// Code Modification - BVH DXR Refit Batching: Select the scratch strategy without affecting traced geometry.
			if (!m_bvhHardwareScene.UpdateGeometry(pCommandList, trianglesAddress, meshes.data(), changed.data(),
			                                      uint32(changed.size()), e_svoTI_BVH_DXRBatchRefits != 0))
			// End of Code Modification - BVH DXR Refit Batching
				return false;
			for (uint32 index : changed)
				m_bvhHardwareMeshData[index] = gpu.uploadedMeshData[index];
			m_pBvhHardwareInstances = nullptr;

			if (e_svoTI_BVH_Debug)
			{
				static bool loggedRefit = false;
				if (!loggedRefit)
				{
					loggedRefit = true;
					CryLogAlways("SVO triangle reflections: DXR refit updated %u deformable meshes", uint32(changed.size()));
				}
			}
		}
		m_bvhHardwareGeometryGeneration = gpu.uploadedGeometryGeneration;
	}
	// End of Code Modification - SVOGI Deformable Reflections

	if (m_pBvhHardwareInstances != gpu.pInstances)
	{
		// Code Modification - BVH GPU Profiling: Measure top-level rebuilds separately from mesh refits.
		PROFILE_LABEL_SCOPE("TI_BVH_DXR_TLAS_BUILD");
		// End of Code Modification - BVH GPU Profiling
		// Same order as the instance buffer, so InstanceID is the index the shading pass uses.
		struct SInstanceRecord
		{
			float  worldToObject[3][4];
			float  objectToWorld[3][4];
			uint32 nodeOffset, triOffset, instanceId, flags, materialOffset, meshIndex, pad1, pad2;
		};
		const uint32 numInstances = gpu.pInstances->instances.Count();
		const SInstanceRecord* pRecords = reinterpret_cast<const SInstanceRecord*>(gpu.pInstances->instances.data.data());
		std::vector<SSvoBvhHardwareInstance> instances(numInstances);
		bool bHasMergedVegetation = false; // Code Modification - RT Sun Shadows Merged Vegetation
		for (uint32 i = 0; i < numInstances; ++i)
		{
			memcpy(instances[i].objectToWorld, pRecords[i].objectToWorld, sizeof(instances[i].objectToWorld));
			instances[i].meshIndex = pRecords[i].meshIndex;
			instances[i].bAlphaTest = (pRecords[i].flags & 2u) != 0;
			// Code Modification - RTAO Instance Masks: Category bits written by CSvoBvhScene (ESvoBvhInstanceFlags 4, 8, 16).
			const uint32 flags = pRecords[i].flags;
			instances[i].instanceMask = (flags & 4u) ? eSvoBvhHardwareMask_Terrain : (flags & 8u) ? eSvoBvhHardwareMask_Vegetation
				: (flags & 16u) ? eSvoBvhHardwareMask_Dynamic : eSvoBvhHardwareMask_Static;
			// End of Code Modification - RTAO Instance Masks
			// Code Modification - RT Sun Shadows Merged Vegetation: Auto-merged vegetation (ESvoBvhInstanceFlags 32) gets its own mask
			// bit, and the scene remembers that it holds some, so the sun shadow composition keeps the map shadow for it.
			if (flags & 32u)
			{
				instances[i].instanceMask = eSvoBvhHardwareMask_MergedVegetation;
				bHasMergedVegetation = true;
			}
			// End of Code Modification - RT Sun Shadows Merged Vegetation
			// Code Modification - RT Player Body: The shadow only / reflection only tag replaces the category mask, so the ray masks
			// of the other passes cannot reach the instance through its Dynamic or Vegetation bit. The tag is never set together with
			// the auto-merged vegetation bit.
			if (flags & 64u)
				instances[i].instanceMask = eSvoBvhHardwareMask_ShadowOnly;
			else if (flags & 128u)
				instances[i].instanceMask = eSvoBvhHardwareMask_ReflectionOnly;
			// End of Code Modification - RT Player Body
		}
		if (!m_bvhHardwareScene.BuildInstances(pCommandList, instances.data(), numInstances, e_svoTI_BVH_DXRLocalInstanceDescs != 0, // Code Modification - BVH CPU Cost
			e_svoTI_BVH_DXRTlasUpdate != 0)) // Code Modification - DXR TLAS Update
			return false;
		m_pBvhHardwareInstances = gpu.pInstances;
		// Code Modification - RT Sun Shadows Merged Vegetation: Logged when it changes, so a test shows whether the fallback is active.
		if (m_bBvhHardwareHasMergedVegetation != bHasMergedVegetation)
			CryLogAlways("RT sun shadows: auto-merged vegetation %s the ray tracing scene (%u instances)", bHasMergedVegetation ? "in" : "not in", numInstances);
		m_bBvhHardwareHasMergedVegetation = bHasMergedVegetation;
		// End of Code Modification - RT Sun Shadows Merged Vegetation
	}

	m_bvhHardwareSceneFrame = gRenDev->GetRenderFrameID();
	return true;
}
// End of Code Modification - RTAO

// Code Modification - RTAO: The scene part of InitBvhHardware, without the reflection pipeline, so the ambient occlusion
// does not have to compile the reflection trace on the render thread.
bool CSvoRenderer::InitBvhHardwareScene()
{
	if (!m_bBvhHardwareSceneInitTried)
	{
		m_bBvhHardwareSceneInitTried = true;
		m_bvhHardwareScene.Init(GetDeviceObjectFactory().GetDX12Device()->GetD3D12Device(), e_svoTI_BVH_FastTraceStructures != 0); // Code Modification - RT Reflection Fast Trace Structures
	}
	if (!m_bvhHardwareScene.IsSupported())
		return false;

	// The first native size query can initialize the driver: start it in the background, IsPrebuildPending reports it.
	if (m_bvhGpu.numUploadedMeshes && !m_bBvhHardwareWarmupStarted && m_texInfo.pBvhGeometry)
	{
		m_bBvhHardwareWarmupStarted = true;
		const auto& firstMesh = m_texInfo.pBvhGeometry->meshes[0];
		const SSvoBvhHardwareMesh mesh = { firstMesh.triOffset, firstMesh.numTriangles, m_bvhGpu.uploadedMeshData[0]->bDeformable };
		auto& triangles = m_bvhGpu.buffers[SSvoBvhGpuScene::eBuffer_Triangles];
		auto& resource = DX12_EXTRACT_BUFFER(triangles.GetDevBuffer()->GetBuffer())->GetDX12Resource();
		m_bvhHardwareScene.WarmUpPrebuild(mesh, resource.GetD3D12Resource());
	}
	return true;
}
// End of Code Modification - RTAO

bool CSvoRenderer::BvhHardwareTrace(CTexture* pRayOrigin, CTexture* pRayDirection, CTexture* pHit, CTexture* pIds, const Vec3& vSunDirection)
{
	// Code Modification - BVH GPU Profiling: Keep acceleration structure work in the parent and measure ray queries separately.
	PROFILE_LABEL_SCOPE("TI_BVH_DXR_TRACE");
	SSvoBvhGpuScene& gpu = m_bvhGpu;

	CDeviceCommandListRef coreCommandList = GetDeviceObjectFactory().GetCoreCommandList();
	NCryDX12::CCommandList* pDX12CommandList = coreCommandList.GetDX12CommandList();
	ID3D12GraphicsCommandList* pCommandList = pDX12CommandList->GetD3D12CommandList();

	auto bufferResource = [&](SSvoBvhGpuScene::EBuffer id) -> NCryDX12::CResource&
	{
		return DX12_EXTRACT_BUFFER(gpu.buffers[id].GetDevBuffer()->GetBuffer())->GetDX12Resource();
	};
	auto textureResource = [](CTexture* pTexture) -> NCryDX12::CResource&
	{
		return DX12_EXTRACT_ICRYDX12RESOURCE(pTexture->GetDevTexture()->GetBaseTexture())->GetDX12Resource();
	};

	// Code Modification - BVH DXR Resource Lifetime: Native dispatch bypasses the engine's resource-set
	// binding, so register the reads and writes before buffers can be recycled on a resize or mode change.
	const D3D12_RESOURCE_STATES readState = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE;
	pDX12CommandList->TrackResourceSRVUsage(bufferResource(SSvoBvhGpuScene::eBuffer_Instances), readState);
	pDX12CommandList->TrackResourceSRVUsage(bufferResource(SSvoBvhGpuScene::eBuffer_Triangles), readState);
	pDX12CommandList->TrackResourceSRVUsage(bufferResource(SSvoBvhGpuScene::eBuffer_Attributes), readState);
	pDX12CommandList->TrackResourceSRVUsage(bufferResource(SSvoBvhGpuScene::eBuffer_Materials), readState);
	pDX12CommandList->TrackResourceSRVUsage(textureResource(pRayOrigin), readState);
	pDX12CommandList->TrackResourceSRVUsage(textureResource(pRayDirection), readState);
	for (SSvoBvhMaterialAtlas& atlas : gpu.atlases)
		pDX12CommandList->TrackResourceSRVUsage(textureResource(atlas.pTexArray), readState);
	pDX12CommandList->TrackResourceUsage(textureResource(pHit), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, CMDTYPE_ANY, CMDTYPE_WRITE);
	pDX12CommandList->TrackResourceUsage(textureResource(pIds), D3D12_RESOURCE_STATE_UNORDERED_ACCESS, CMDTYPE_ANY, CMDTYPE_WRITE);
	pDX12CommandList->PendingResourceBarriers();
	// End of Code Modification - BVH DXR Resource Lifetime

	// The acceleration structures follow the software buffers: same layout, same meshes, same instance snapshot.
	// Code Modification - BVH DXR Stability: The core command list submits on the graphics queue.
	const uint64 submissionFence = pDX12CommandList->GetCurrentFenceValue();
	const uint64 completedFence = GetDeviceObjectFactory().GetDX12Device()->GetScheduler().GetFenceManager().AdvanceCompletion(CMDQUEUE_GRAPHICS);
	// End of Code Modification - BVH DXR Stability
	// Code Modification - RTAO: Shared with the ambient occlusion rays, which reuse what this frame already built.
	if (!UpdateBvhHardwareScene(pCommandList, submissionFence, completedFence))
		return false;
	const D3D12_GPU_VIRTUAL_ADDRESS trianglesAddress = bufferResource(SSvoBvhGpuScene::eBuffer_Triangles).GetGPUVirtualAddress();
	// End of Code Modification - RTAO

	SSvoBvhHardwareTraceArgs args = {};
	args.sceneAddress = m_bvhHardwareScene.GetSceneAddress();
	args.instancesAddress = bufferResource(SSvoBvhGpuScene::eBuffer_Instances).GetGPUVirtualAddress();
	args.trianglesAddress = trianglesAddress;
	args.attributesAddress = bufferResource(SSvoBvhGpuScene::eBuffer_Attributes).GetGPUVirtualAddress();
	args.materialsAddress = bufferResource(SSvoBvhGpuScene::eBuffer_Materials).GetGPUVirtualAddress();
	args.pRayOrigin = textureResource(pRayOrigin).GetD3D12Resource();
	args.pRayDirection = textureResource(pRayDirection).GetD3D12Resource();
	for (int i = 0; i < SSvoBvhGpuScene::eAtlasCount; ++i)
	{
		args.pMaterialAtlas[i] = textureResource(gpu.atlases[i].pTexArray).GetD3D12Resource();
		args.materialAtlasFormat[i] = args.pMaterialAtlas[i]->GetDesc().Format;
	}
	args.pOutHit = textureResource(pHit).GetD3D12Resource();
	args.pOutIds = textureResource(pIds).GetD3D12Resource();
	args.sunDirection[0] = vSunDirection.x;
	args.sunDirection[1] = vSunDirection.y;
	args.sunDirection[2] = vSunDirection.z;
	args.bSunShadowRay = m_bTracingWaterReflection ? m_waterReflectionSettings.w > 0.5f : e_svoTI_BVH_SunShadowRay != 0; // Code Modification - Water Reflections: water family setting
	args.bSunShadowBackfaceSkip = e_svoTI_BVH_SunShadowBackfaceSkip != 0; // Code Modification - RT Reflection Sun Backface Skip
	args.bSunShadowFromSunSide = r_RT_Reflections_VegetationTranslucency != 0 && e_svoTI_BVH_HitMaterialMaps != 0; // Code Modification - RT Reflections Vegetation Translucency
	args.width = uint32(pHit->GetWidth());
	args.height = uint32(pHit->GetHeight());

	// Code Modification - BVH DXR Stability: Let the software backend run if all ranges are still in use.
	// Code Modification - BVH GPU Profiling: Measure the native dispatch apart from geometry updates and barriers.
	{
		PROFILE_LABEL_SCOPE("TI_BVH_DXR_QUERY");
		if (!m_bvhHardwareTrace.Execute(pCommandList, args, submissionFence, completedFence))
			return false;
	}
	// End of Code Modification - BVH GPU Profiling

	// The pass bound its own heap, root signature and pipeline behind the engine's back: hand the heaps back and make
	// the engine rebind the rest on its next draw.
	pDX12CommandList->SetResourceAndSamplerStateHeaps();
	coreCommandList.Reset();
	return true;
}
#endif
// End of Code Modification - SVOGI Triangle Reflections Hardware Backend

// Code Modification - Ray Tracing File Layout: Closes the FEATURE_SVO_GI guard opened at the top of this file.
#endif
// End of Code Modification - Ray Tracing File Layout
