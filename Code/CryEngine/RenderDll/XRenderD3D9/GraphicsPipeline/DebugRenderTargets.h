// Copyright 2017-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include "Common/GraphicsPipelineStage.h"
#include "Common/PrimitiveRenderPass.h"

class CDebugRenderTargetsStage : public CGraphicsPipelineStage
{
public:
	static const EGraphicsPipelineStage StageID = eStage_DebugRenderTargets;
	static const char*                  showRenderTargetHelp;

	CDebugRenderTargetsStage(CGraphicsPipeline& graphicsPipeline) : CGraphicsPipelineStage(graphicsPipeline) {}

	void Execute();

	void OnShowRenderTargetsCmd(SDebugRenderTargetInfo& debugInfo);
	// Code Modification - Water Volume Reflection Debug: Track the texture selected by the water surface pass.
	void SetWaterVolumeReflection(CCryNameTSCRC textureName) { m_waterVolumeReflectionTexture = textureName; }

private:

	struct SRenderTargetInfo
	{
		CCryNameTSCRC textureName = "";
		Vec4      channelWeight = Vec4(1.0f);
		bool      bFiltered     = false;
		bool      bRGBKEncoded  = false;
		bool      bAliased      = false;
		// Code Modification - Water Volume Reflection Debug: Resolve this alias against the current frame.
		bool      bWaterVolumeReflection = false;
		int       slice         = -1;
		int       mip           = -1;
	};

	void ResetRenderTargetList();
	void ExecuteShowTargets();
	// Code Modification - Water Volume Reflection Debug: The displayed source follows the water pass.
	CTexture* ResolveTarget(const SRenderTargetInfo& info) const;

private:
	CPrimitiveRenderPass           m_debugPass;
	std::vector<CRenderPrimitive>  m_debugPrimitives;
	int                            m_primitiveCount = 0;

	std::vector<SRenderTargetInfo> m_renderTargetList;
	// Code Modification - Water Volume Reflection Debug: A resource name avoids retaining obsolete captures.
	CCryNameTSCRC m_waterVolumeReflectionTexture = "";
	bool                           m_bShowList;
	int                            m_columnCount;
};