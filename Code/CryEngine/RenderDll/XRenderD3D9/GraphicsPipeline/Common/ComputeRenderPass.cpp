// Copyright 2016-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "ComputeRenderPass.h"

CComputeRenderPass::CComputeRenderPass(EPassFlags flags)
	: m_flags(flags)
	, m_dirtyMask(eDirty_All)
	, m_pShader(nullptr)
	, m_rtMask(0)
	, m_dispatchSizeX(1)
	, m_dispatchSizeY(1)
	, m_dispatchSizeZ(1)
	, m_resourceDesc()
	, m_currentPsoUpdateCount(0)
	, m_bPendingConstantUpdate(false)
	, m_bCompiled(false)
{
	m_pResourceSet = GetDeviceObjectFactory().CreateResourceSet(CDeviceResourceSet::EFlags_ForceSetAllState);

	SetLabel("COMPUTE_PASS");
}

CComputeRenderPass::CComputeRenderPass(CGraphicsPipeline* pGraphicsPipeline, EPassFlags flags)
	: m_flags(flags)
	, m_dirtyMask(eDirty_All)
	, m_pShader(nullptr)
	, m_rtMask(0)
	, m_dispatchSizeX(1)
	, m_dispatchSizeY(1)
	, m_dispatchSizeZ(1)
	, m_resourceDesc()
	, m_currentPsoUpdateCount(0)
	, m_pGraphicsPipeline(pGraphicsPipeline)
	, m_bPendingConstantUpdate(false)
	, m_bCompiled(false)
{
	m_pResourceSet = GetDeviceObjectFactory().CreateResourceSet(CDeviceResourceSet::EFlags_ForceSetAllState);

	SetLabel("COMPUTE_PASS");
}

bool CComputeRenderPass::IsDirty() const
{
	// Merge local and remote dirty flags to test for changes
	EDirtyFlags dirtyMask = m_dirtyMask | (EDirtyFlags)m_resourceDesc.GetDirtyFlags();

	if (dirtyMask != eDirty_None)
		return true;

	if (m_currentPsoUpdateCount != m_pPipelineState->GetUpdateCount())
		return true;

	return false;
}

CComputeRenderPass::EDirtyFlags CComputeRenderPass::Compile()
{
	// Merge local and remote dirty flags to test for changes
	EDirtyFlags dirtyMask = m_dirtyMask | (EDirtyFlags)m_resourceDesc.GetDirtyFlags();

	if ((dirtyMask != eDirty_None) || (m_currentPsoUpdateCount != m_pPipelineState->GetUpdateCount()))
	{
		EDirtyFlags revertMask = dirtyMask;

		m_bCompiled = false;
		m_constantManager.EnableConstantUpdate(false);

		if (dirtyMask & (eDirty_Resources))
		{
			// Code Modification - Compute Pass Reuse: Reset releases the resource set until this pass is used again.
			if (!m_pResourceSet)
				m_pResourceSet = GetDeviceObjectFactory().CreateResourceSet(CDeviceResourceSet::EFlags_ForceSetAllState);
			if (!m_pResourceSet || !m_pResourceSet->Update(m_resourceDesc))
				return (EDirtyFlags)(m_dirtyMask |= revertMask);
			// End of Code Modification - Compute Pass Reuse
		}

		if (dirtyMask & (eDirty_Technique | eDirty_ResourceLayout))
		{
			m_constantManager.ReleaseShaderReflection();

			if (m_flags & eFlags_ReflectConstantBuffersFromShader)
			{
				m_constantManager.AllocateShaderReflection(m_pShader, m_techniqueName, m_rtMask, EShaderStage_Compute);
			}

			// Resource layout
			int bindSlot = 0;
			SDeviceResourceLayoutDesc resourceLayoutDesc;

			resourceLayoutDesc.SetResourceSet(bindSlot++, m_resourceDesc);
			for (auto& cb : m_constantManager.GetBuffers())
				resourceLayoutDesc.SetConstantBuffer(bindSlot++, cb.shaderSlot, cb.shaderStages);

			m_pResourceLayout = GetDeviceObjectFactory().CreateResourceLayout(resourceLayoutDesc);

			if (!m_pResourceLayout)
				return (EDirtyFlags)(m_dirtyMask |= revertMask);
		}

		if (dirtyMask & (eDirty_Technique | eDirty_ResourceLayout))
		{
			// Pipeline state
			CDeviceComputePSODesc psoDesc(m_pResourceLayout, m_pShader, m_techniqueName, m_rtMask, 0);
			m_pPipelineState = GetDeviceObjectFactory().CreateComputePSO(psoDesc);

			if (!m_pPipelineState || !m_pPipelineState->IsValid())
				return (EDirtyFlags)(m_dirtyMask |= revertMask);

			m_currentPsoUpdateCount = m_pPipelineState->GetUpdateCount();

			if (m_flags & eFlags_ReflectConstantBuffersFromShader)
				m_constantManager.InitShaderReflection(*m_pPipelineState);
		}

		m_constantManager.EnableConstantUpdate(true);
		m_bCompiled = true;

		m_dirtyMask = dirtyMask = eDirty_None;
	}

	return dirtyMask;
}

void CComputeRenderPass::BeginConstantUpdate()
{
	if (m_flags & eFlags_ReflectConstantBuffersFromShader)
	{
		Compile();

		// Shader reflection might not be initialized if a compile failed
		if (m_bCompiled)
		{
			m_constantManager.BeginNamedConstantUpdate();
		}

		m_bPendingConstantUpdate = true;
	}
}

void CComputeRenderPass::PrepareResourcesForUse(CDeviceCommandListRef RESTRICT_REFERENCE commandList)
{
	if (m_bPendingConstantUpdate)
	{
		// Shader reflection might not be initialized if a compile failed
		if (m_bCompiled)
		{
			// Unmap constant buffers and mark as bound
			CRY_ASSERT(m_pGraphicsPipeline);
			m_constantManager.EndNamedConstantUpdate(nullptr, m_pGraphicsPipeline->GetCurrentRenderView());

			CRY_ASSERT(!IsDirty()); // compute pass modified AFTER call to BeginConstantUpdate
		}

		m_bPendingConstantUpdate = false;
	}
	else
	{
		Compile();
	}

	if (m_dirtyMask == eDirty_None)
	{
		CDeviceComputeCommandInterface* pComputeInterface = commandList.GetComputeInterface();

		// Prepare resources
		int bindSlot = 0;
		pComputeInterface->PrepareResourcesForUse(bindSlot++, m_pResourceSet.get());

		auto& inlineConstantBuffers = m_constantManager.GetBuffers();
		for (auto& cb : inlineConstantBuffers)
			pComputeInterface->PrepareInlineConstantBufferForUse(bindSlot++, cb.pBuffer, cb.shaderSlot);
	}
}

void CComputeRenderPass::BeginRenderPass(CDeviceCommandListRef RESTRICT_REFERENCE commandList)
{
	// Note: Function has to be threadsafe since it can be called from several worker threads

#if defined(ENABLE_PROFILING_CODE)
	commandList.BeginProfilingSection();
#endif
}

void CComputeRenderPass::EndRenderPass(CDeviceCommandListRef RESTRICT_REFERENCE commandList)
{
	// Note: Function has to be threadsafe since it can be called from several worker threads

#if defined(ENABLE_PROFILING_CODE)
	m_profilingStats.Merge(commandList.EndProfilingSection());
#endif

	// Nothing to cleanup at the moment
}

void CComputeRenderPass::Dispatch(CDeviceCommandListRef RESTRICT_REFERENCE commandList, ::EShaderStage srvUsage)
{
	if (m_dirtyMask == eDirty_None)
	{
		CDeviceComputeCommandInterface* pComputeInterface = commandList.GetComputeInterface();
		auto& inlineConstantBuffers = m_constantManager.GetBuffers();

		// Draw to command list
		int bindSlot = 0;
		pComputeInterface->SetResourceLayout(m_pResourceLayout.get());
		pComputeInterface->SetPipelineState(m_pPipelineState.get());
		pComputeInterface->SetResources(bindSlot++, m_pResourceSet.get());

		for (auto& cb : inlineConstantBuffers)
			pComputeInterface->SetInlineConstantBuffer(bindSlot++, cb.pBuffer, cb.shaderSlot);

#if CRY_PLATFORM_WINDOWS && (CRY_RENDERER_DIRECT3D >= 120)
		// Code Modification - DX12 Dispatch Diagnostics: Attach the actual shader technique to DRED.
		using SetPixMarker = void(WINAPI*)(ID3D12GraphicsCommandList*, UINT64, PCSTR);
		static const SetPixMarker setPixMarker = []() -> SetPixMarker
		{
			wchar_t dllPath[4096];
			const DWORD length = GetEnvironmentVariableW(L"CRY_DRED_PIX_DLL", dllPath, CRY_ARRAY_COUNT(dllPath));
			if (!length || length >= CRY_ARRAY_COUNT(dllPath))
				return nullptr;
			const HMODULE module = LoadLibraryExW(dllPath, nullptr, LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR | LOAD_LIBRARY_SEARCH_SYSTEM32);
			const auto marker = module ? reinterpret_cast<SetPixMarker>(GetProcAddress(module, "PIXSetMarkerOnCommandList")) : nullptr;
			CryLogAlways("DX12 compute PIX markers: %s", marker ? "active" : "unavailable");
			return marker;
		}();
		if (setPixMarker)
		{
			const auto* technique = m_pShader ? m_pShader->mfFindTechnique(m_techniqueName) : nullptr;
			char label[256];
			cry_sprintf(label, "%s/%s [%u,%u,%u]", m_pShader ? m_pShader->GetName() : GetLabel(),
				technique ? technique->m_NameStr.c_str() : GetLabel(), m_dispatchSizeX, m_dispatchSizeY, m_dispatchSizeZ);
			setPixMarker(commandList.GetDX12CommandList()->GetD3D12CommandList(), 0xff5577ff, label);
		}
		// End of Code Modification - DX12 Dispatch Diagnostics
#endif

		pComputeInterface->Dispatch(m_dispatchSizeX, m_dispatchSizeY, m_dispatchSizeZ);
	}
}

void CComputeRenderPass::Execute(CDeviceCommandListRef RESTRICT_REFERENCE commandList, ::EShaderStage srvUsage)
{
	BeginRenderPass(commandList);
	Dispatch(commandList, srvUsage);
	EndRenderPass(commandList);
}

void CComputeRenderPass::Reset()
{
	m_flags = eFlags_None;
	m_dirtyMask = eDirty_All;

	m_bPendingConstantUpdate = true;
	m_bCompiled = false;

	m_pShader = nullptr;
	m_techniqueName.reset();
	m_rtMask = 0;

	m_dispatchSizeX = 0;
	m_dispatchSizeY = 0;
	m_dispatchSizeZ = 0;

	m_resourceDesc.ClearResources();
	m_pResourceSet.reset();
	m_pResourceLayout.reset();
	m_pPipelineState.reset();
	m_currentPsoUpdateCount = 0;

	m_constantManager.Reset();

	m_profilingStats.Reset();
}
