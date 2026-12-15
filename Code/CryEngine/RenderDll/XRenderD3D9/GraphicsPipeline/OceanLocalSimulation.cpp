// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Ocean Local Simulation GPU: Whole file is new, see OceanLocalSimulation.h for the purpose.
#include "StdAfx.h"
#include "OceanLocalSimulation.h"

#include "XRenderD3D9/DriverD3D.h"

namespace
{
// Must match [numthreads] in OceanLocalSim.cfx.
const uint32 kThreadGroupSize = 8;
const uint32 kTextureFlags = FT_NOMIPS | FT_DONT_STREAM | FT_USAGE_UNORDERED_ACCESS;
}

COceanLocalSimulationGpu::~COceanLocalSimulationGpu()
{
	Release();
}

void COceanLocalSimulationGpu::Release()
{
	m_pPassInit.reset();
	m_pPassVelocity.reset();
	m_pPassHeight.reset();
	m_pPassRender.reset();
	m_pStateA = nullptr;
	m_pStateB = nullptr;
	m_pRender = nullptr;
	m_constants.Clear();
	m_pGraphicsPipeline = nullptr;
	m_generation = 0;
	m_lastFrameId = -1;
	m_bInitialized = false;
	m_bRendered = false;
}

bool COceanLocalSimulationGpu::PrepareTextures(int sizeX, int sizeY, bool& bRecreated)
{
	bRecreated = false;
	const auto prepare = [&](_smart_ptr<CTexture>& pTexture, const char* szName) -> bool
	{
		if (!pTexture)
			pTexture = CTexture::GetOrCreateTextureObjectPtr(szName, 0, 0, 0, eTT_2D, kTextureFlags, eTF_Unknown);
		if (!pTexture)
			return false;
		if (!CTexture::IsTextureExist(pTexture) || pTexture->GetWidth() != sizeX || pTexture->GetHeight() != sizeY)
		{
			pTexture->Create2DTexture(sizeX, sizeY, 1, kTextureFlags, nullptr, eTF_R32G32B32A32F);
			bRecreated = true;
		}
		return CTexture::IsTextureExist(pTexture) && !(pTexture->GetFlags() & FT_FAILED);
	};

	const bool bStateA = prepare(m_pStateA, "$OceanLocalSimStateA");
	const bool bStateB = prepare(m_pStateB, "$OceanLocalSimStateB");
	const bool bRender = prepare(m_pRender, "$OceanLocalSimRender");
	return bStateA && bStateB && bRender;
}

void COceanLocalSimulationGpu::CreatePasses(CGraphicsPipeline& graphicsPipeline)
{
	m_pGraphicsPipeline = &graphicsPipeline;
	CShader* pShader = gcpRendD3D.m_cEF.mfForName("OceanLocalSim", EF_SYSTEM, 0, 0);

	const auto create = [&](std::unique_ptr<CComputeRenderPass>& pPass, const char* szTechnique)
	{
		pPass.reset(new CComputeRenderPass(&graphicsPipeline));
		pPass->SetLabel(szTechnique);
		pPass->SetTechnique(pShader, CCryNameTSCRC(szTechnique), 0);
	};
	create(m_pPassInit, "OceanLocalSimInit");
	create(m_pPassVelocity, "OceanLocalSimVelocity");
	create(m_pPassHeight, "OceanLocalSimHeight");
	create(m_pPassRender, "OceanLocalSimRender");
	m_bInitialized = false;
}

bool COceanLocalSimulationGpu::Run(CComputeRenderPass& pass, CDeviceCommandListRef RESTRICT_REFERENCE commandList)
{
	pass.PrepareResourcesForUse(commandList);
	// A pass whose shader or resources are not ready skips its dispatch; the caller must not trust the result then.
	if (!pass.IsReadyToDispatch())
		return false;
	pass.Execute(commandList);
	return true;
}

CTexture* COceanLocalSimulationGpu::Update(const CREWaterOcean::SWaterOceanParam& param, CGraphicsPipeline& graphicsPipeline)
{
	// The 3D engine keeps the ground while the box exists; without it the simulation is gone.
	CTexture* pGround = param.localSimGroundTextureId > 0 ? CTexture::GetByID(param.localSimGroundTextureId) : nullptr;
	if (!pGround || !CTexture::IsTextureExist(pGround))
	{
		if (m_pStateA)
			Release();
		return nullptr;
	}

	CTexture* pBorder = param.localSimBorderTextureId > 0 ? CTexture::GetByID(param.localSimBorderTextureId) : nullptr;
	const int sizeX = int(param.localSimGrid.x + 0.5f);
	const int sizeY = int(param.localSimGrid.y + 0.5f);
	const bool bActive = param.localSimParams1.z > 0.0f && sizeX >= 2 && sizeY >= 2 && pBorder && CTexture::IsTextureExist(pBorder)
	                     && pGround->GetWidth() == sizeX && pGround->GetHeight() == sizeY;
	if (!bActive)
		return nullptr;

	// Reflections and other views of the same frame draw what the main view simulated.
	const int frameId = gRenDev->GetRenderFrameID();
	if (frameId == m_lastFrameId)
		return m_bRendered ? m_pRender.get() : nullptr;
	m_lastFrameId = frameId;
	m_bRendered = false;

	if (m_pGraphicsPipeline != &graphicsPipeline || !m_pPassInit)
		CreatePasses(graphicsPipeline);

	bool bRecreated = false;
	if (!PrepareTextures(sizeX, sizeY, bRecreated))
		return nullptr;
	if (bRecreated || param.localSimGeneration != m_generation)
		m_bInitialized = false;

	// Code Modification - Ocean Local Simulation Pause: A paused box (out of view or out of range) sends no substeps.
	// Its water cannot change, so the texture drawn last is still right: no constants, no passes, no dispatch at all.
	if (!m_bInitialized)
		m_bRenderValid = false;
	if (int(param.localSimGrid.z + 0.5f) <= 0 && m_bInitialized && m_bRenderValid)
	{
		m_bRendered = true;
		return m_pRender.get();
	}
	// End of Code Modification - Ocean Local Simulation Pause

	const int objectCount = clamp_tpl(param.localSimObjectCount, 0, int(CREWaterOcean::SWaterOceanParam::LocalSimMaxObjects));
	const float cellSize = param.localSimParams1.x;
	m_constants->grid = Vec4(float(sizeX), float(sizeY), cellSize, param.localSimGrid.w);
	m_constants->physics = param.localSimPhysics;
	m_constants->box = Vec4(param.localSimParams0.x, param.localSimParams0.y, sizeX * cellSize, sizeY * cellSize);
	// Code Modification - Ocean Local Simulation Source: The number of water sources goes in the unused z.
	const int sourceCount = clamp_tpl(param.localSimSourceCount, 0, int(CREWaterOcean::SWaterOceanParam::LocalSimMaxSources));
	m_constants->border = Vec4(float(pBorder->GetWidth()), float(pBorder->GetHeight()), float(sourceCount), float(objectCount));
	for (int i = 0; i < sourceCount; ++i)
		m_constants->sources[i] = param.localSimSources[i];
	// End of Code Modification - Ocean Local Simulation Source
	// Code Modification - Ocean Local Simulation Source Impact
	for (int i = 0; i < sourceCount; ++i)
		m_constants->sourceParams[i] = param.localSimSourceParams[i];
	// End of Code Modification - Ocean Local Simulation Source Impact
	m_constants->breaking = param.localSimBreaking; // Code Modification - Ocean Local Simulation Breaking
	// Code Modification - Ocean Local Simulation River
	m_constants->flow = param.localSimFlow;
	m_constants->inflow = param.localSimInflow;
	// End of Code Modification - Ocean Local Simulation River
	for (int i = 0; i < 2 * objectCount; ++i)
		m_constants->objects[i] = param.localSimObjects[i];
	if (m_constants.IsDeviceBufferAllocated())
		m_constants.CopyToDevice();
	else
		m_constants.CreateDeviceBuffer(); // Uploads the host copy as well.
	CConstantBuffer* pConstants = m_constants.GetDeviceConstantBuffer().get();

	const uint32 groupsX = (sizeX + kThreadGroupSize - 1) / kThreadGroupSize;
	const uint32 groupsY = (sizeY + kThreadGroupSize - 1) / kThreadGroupSize;

	// Ping-pong: the velocity pass reads A and writes B, the height pass reads B and writes A.
	m_pPassInit->SetTexture(1, pGround);
	m_pPassInit->SetOutputUAV(0, m_pStateA);
	m_pPassVelocity->SetTexture(0, m_pStateA);
	m_pPassVelocity->SetTexture(1, pGround);
	m_pPassVelocity->SetTexture(2, pBorder);
	m_pPassVelocity->SetOutputUAV(0, m_pStateB);
	m_pPassHeight->SetTexture(0, m_pStateB);
	m_pPassHeight->SetTexture(1, pGround);
	m_pPassHeight->SetTexture(2, pBorder);
	m_pPassHeight->SetOutputUAV(0, m_pStateA);
	m_pPassRender->SetTexture(0, m_pStateA);
	m_pPassRender->SetTexture(1, pGround);
	m_pPassRender->SetOutputUAV(0, m_pRender);
	for (CComputeRenderPass* pPass : { m_pPassInit.get(), m_pPassVelocity.get(), m_pPassHeight.get(), m_pPassRender.get() })
	{
		pPass->SetInlineConstantBuffer(8, pConstants);
		pPass->SetDispatchSize(groupsX, groupsY, 1);
	}

	PROFILE_LABEL_SCOPE("OCEAN_LOCAL_SIMULATION");
	CDeviceCommandListRef commandList = GetDeviceObjectFactory().GetCoreCommandList();

	if (!m_bInitialized)
	{
		if (!Run(*m_pPassInit, commandList))
			return nullptr;
		m_bInitialized = true;
		m_generation = param.localSimGeneration;
	}

	const int substeps = clamp_tpl(int(param.localSimGrid.z + 0.5f), 0, 64);
	for (int step = 0; step < substeps; ++step)
	{
		if (!Run(*m_pPassVelocity, commandList) || !Run(*m_pPassHeight, commandList))
			return nullptr;
	}

	if (!Run(*m_pPassRender, commandList))
		return nullptr;
	m_bRendered = true;
	m_bRenderValid = true; // Code Modification - Ocean Local Simulation Pause
	return m_pRender.get();
}

////////////////////////////////////////////////////////////////////////////////////////////////////

COceanLocalSimPatch::~COceanLocalSimPatch()
{
	Release();
}

void COceanLocalSimPatch::Release()
{
	if (m_vertexBuffer != ~0u)
		gRenDev->m_DevBufMan.Destroy(m_vertexBuffer);
	if (m_indexBuffer != ~0u)
		gRenDev->m_DevBufMan.Destroy(m_indexBuffer);
	m_vertexBuffer = ~0u;
	m_indexBuffer = ~0u;
	m_vertexStreams = nullptr;
	m_indexStream = nullptr;
	m_indexCount = 0;
	m_quads = 0;
}

bool COceanLocalSimPatch::Prepare(int quads, bool bTriangleList)
{
	quads = clamp_tpl(quads, 8, 1024);
	if (quads == m_quads && bTriangleList == m_bTriangleList && m_vertexStreams && m_indexStream)
		return true;
	Release();

	const int verticesPerSide = quads + 1;
	std::vector<SVF_P3F_C4B_T2F> vertices(verticesPerSide * verticesPerSide);
	for (int y = 0; y < verticesPerSide; ++y)
	{
		for (int x = 0; x < verticesPerSide; ++x)
		{
			SVF_P3F_C4B_T2F& vertex = vertices[y * verticesPerSide + x];
			const float u = float(x) / quads;
			const float v = float(y) / quads;
			vertex.xyz = Vec3(u, v, 0.0f);
			vertex.color.dcolor = 0;
			vertex.st = Vec2(u, -1.0f - v);
		}
	}

	// The ocean's pipeline states are built for the topology of the ocean mesh, so the patch follows it: a triangle list
	// (also the patch list of hardware tessellation) or one strip with degenerate triangles between the rows.
	std::vector<uint32> indices;
	if (bTriangleList)
	{
		indices.reserve(quads * quads * 6);
		for (int y = 0; y < quads; ++y)
		{
			for (int x = 0; x < quads; ++x)
			{
				const uint32 i0 = y * verticesPerSide + x;
				const uint32 i1 = i0 + 1;
				const uint32 i2 = i0 + verticesPerSide;
				const uint32 i3 = i2 + 1;
				indices.insert(indices.end(), { i0, i2, i1, i1, i2, i3 });
			}
		}
	}
	else
	{
		indices.reserve(quads * (2 * verticesPerSide + 2));
		for (int y = 0; y < quads; ++y)
		{
			if (y > 0)
				indices.push_back(y * verticesPerSide);
			for (int x = 0; x < verticesPerSide; ++x)
			{
				indices.push_back(y * verticesPerSide + x);
				indices.push_back((y + 1) * verticesPerSide + x);
			}
			if (y + 1 < quads)
				indices.push_back((y + 1) * verticesPerSide + quads);
		}
	}

	const uint32 vertexBytes = uint32(vertices.size() * sizeof(SVF_P3F_C4B_T2F));
	const uint32 indexBytes = uint32(indices.size() * sizeof(uint32));
	m_vertexBuffer = gRenDev->m_DevBufMan.Create(BBT_VERTEX_BUFFER, BU_STATIC, vertexBytes);
	m_indexBuffer = gRenDev->m_DevBufMan.Create(BBT_INDEX_BUFFER, BU_STATIC, indexBytes);
	if (m_vertexBuffer == ~0u || m_indexBuffer == ~0u)
	{
		Release();
		return false;
	}
	gRenDev->m_DevBufMan.UpdateBuffer(m_vertexBuffer, vertices.data(), vertexBytes);
	gRenDev->m_DevBufMan.UpdateBuffer(m_indexBuffer, indices.data(), indexBytes);

	SStreamInfo vertexStream;
	vertexStream.hStream = m_vertexBuffer;
	vertexStream.nStride = sizeof(SVF_P3F_C4B_T2F);
	vertexStream.nSlot = 0;
	SStreamInfo indexStream;
	indexStream.hStream = m_indexBuffer;
	indexStream.nStride = RenderIndexType::Index32;
	indexStream.nSlot = 0;
	m_vertexStreams = GetDeviceObjectFactory().CreateVertexStreamSet(1, &vertexStream);
	m_indexStream = GetDeviceObjectFactory().CreateIndexStreamSet(&indexStream);
	m_indexCount = uint32(indices.size());
	m_quads = quads;
	m_bTriangleList = bTriangleList;
	return m_vertexStreams && m_indexStream;
}
// End of Code Modification - Ocean Local Simulation GPU
