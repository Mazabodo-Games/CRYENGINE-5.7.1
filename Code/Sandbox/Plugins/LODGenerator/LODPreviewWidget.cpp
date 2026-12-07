// Code Modification - LOD Generator: Render the selected LOD while retaining the mature camera and render-context handling of QPreviewWidget.
#include "StdAfx.h"
#include "LODPreviewWidget.h"

#include <Cry3DEngine/IStatObj.h>

CLODPreviewWidget::CLODPreviewWidget(QWidget* pParent)
	: QPreviewWidget(QString(), pParent)
	, m_selectedLod(0)
{
	SetGrid(true);
	SetAxis(true);
	SetShowRenderInfo(false);
	SetClearColor(QColor(52, 55, 58));
	EnableMaterialPrecaching(true);
	EnableUpdate(true);
}

void CLODPreviewWidget::SetSelectedLod(int lod)
{
	// Code Modification - LOD Generator Preview Safety: Keep UI-provided LOD indices inside the fixed preview array.
	m_selectedLod = clamp_tpl(lod, 0, MAX_STATOBJ_LODS_NUM - 1);
	// End of Code Modification - LOD Generator Preview Safety
	update();
}

void CLODPreviewWidget::SetGeneratedLod(int lod, IStatObj* pObject)
{
	if (lod <= 0 || lod >= MAX_STATOBJ_LODS_NUM)
	{
		return;
	}

	m_generatedLods[lod] = pObject;
	update();
}

void CLODPreviewWidget::ClearGeneratedLods()
{
	for (int lod = 1; lod < MAX_STATOBJ_LODS_NUM; ++lod)
	{
		m_generatedLods[lod] = nullptr;
	}
	m_selectedLod = 0;
	update();
}

IStatObj* CLODPreviewWidget::GetGeneratedLod(int lod) const
{
	return lod > 0 && lod < MAX_STATOBJ_LODS_NUM ? m_generatedLods[lod].get() : nullptr;
}

IStatObj* CLODPreviewWidget::GetDisplayedObject() const
{
	IStatObj* pSource = GetSourceObject();
	if (!pSource || m_selectedLod <= 0)
	{
		return pSource;
	}

	// Code Modification - LOD Generator Preview Safety: Defend the render path even if selection state is corrupted externally.
	if (m_selectedLod >= MAX_STATOBJ_LODS_NUM)
	{
		return pSource;
	}
	// End of Code Modification - LOD Generator Preview Safety

	if (m_generatedLods[m_selectedLod])
	{
		return m_generatedLods[m_selectedLod];
	}

	return pSource->GetLodObject(m_selectedLod, false);
}

void CLODPreviewWidget::RenderObject(IMaterial* pMaterial, const SRenderingPassInfo& passInfo)
{
	IStatObj* pObject = GetDisplayedObject();
	if (!pObject)
	{
		return;
	}

	SRendParams renderParams;
	renderParams.dwFObjFlags = FOB_TRANS_MASK | FOB_NO_FOG;

	renderParams.AmbientColor = ColorF(
		m_ambientColor.redF() * m_ambientMultiplier,
		m_ambientColor.greenF() * m_ambientMultiplier,
		m_ambientColor.blueF() * m_ambientMultiplier,
		m_ambientColor.alphaF());
	// Code Modification - LOD Generator Per-LOD Preview Material: QPreviewWidget
	// supplies the source object's material to every render call. Generated LODs
	// may own a different baked atlas and UV layout, so overriding them with that
	// shared material makes correct output look cross-wired in the tool. Prefer the
	// selected LOD's authored material and retain the widget material as a fallback.
	IMaterial* pObjectMaterial = m_selectedLod > 0 ? pObject->GetMaterial() : nullptr;
	renderParams.pMaterial = pObjectMaterial ? pObjectMaterial : pMaterial;
	// End of Code Modification - LOD Generator Per-LOD Preview Material

	Matrix34 worldMatrix;
	worldMatrix.SetIdentity();
	renderParams.pMatrix = &worldMatrix;
	pObject->Render(renderParams, passInfo);
}
// End of Code Modification - LOD Generator
