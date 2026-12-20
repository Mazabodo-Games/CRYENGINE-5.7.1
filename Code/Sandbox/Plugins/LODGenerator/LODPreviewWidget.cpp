// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - LOD Generator: Render the selected LOD while retaining the mature camera and render-context handling of QPreviewWidget.
#include "StdAfx.h"
#include "LODPreviewWidget.h"

#include <Cry3DEngine/IStatObj.h>
// Code Modification - LOD Generator Capture: Event flushing for the temporary capture size.
#include <QCoreApplication>
#include <QImage>
// End of Code Modification - LOD Generator Capture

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
	// Code Modification - LOD Generator Preview Lighting: Keep the stock light for the "off" state, then enable the rig.
	m_stockLights = m_lights;
	SetStudioLighting(true);
	// End of Code Modification - LOD Generator Preview Lighting
}

// Code Modification - LOD Generator Preview Lighting: The stock preview has one fixed sun at (100,100,100) and a
// weak ambient term, so with the default framing most visible faces are lit by ambient only and read almost black.
// The preview renders through the minimum forward pipeline, whose secondary-view shading uses exactly one sun plus
// one global environment cubemap (ForwardShading.cfi, %_RT_SECONDARY_VIEW); local point lights are not tiled there.
// The studio setup therefore owns both inputs, so the result is the same with or without an open level and under any
// environment or time-of-day preset:
// - a neutral white key sun (no warm tint) that follows the orbit camera from the upper left, like a product turntable;
// - a neutral studio cubemap (overhead softbox, key panel, fill and rim strips, grey cyclorama) submitted as the view's
//   environment probe, which provides the soft fill, the ambient and the reflections of glossy surfaces.
// Cost: one directional light and one 0.5 MB cubemap (plus its 6 KB irradiance) for the editor preview only.
// Both are BC6UH at 256 and 32 px, the formats the tiled-shading probe atlas requires; any other format is rejected
// with an error when the probe reaches the tiled light lists.
static const char* const kStudioProbeTexture = "%ENGINE%/EngineAssets/Textures/preview_studio_cm.dds";
static const char* const kStudioIrradianceTexture = "%ENGINE%/EngineAssets/Textures/preview_studio_cm_diff.dds";

void CLODPreviewWidget::SetStudioLighting(bool enable)
{
	m_studioLighting = enable;
	if (enable)
	{
		// The base widget submits m_lights before RenderObject; the camera-relative key is submitted from RenderObject.
		m_lights.clear();
		SetClearColor(QColor(78, 80, 83));
		if (!m_studioProbe.GetSpecularCubemap())
		{
			ITexture* pCubemap = gEnv->pRenderer->EF_LoadTexture(kStudioProbeTexture, FT_DONT_STREAM);
			if (pCubemap && pCubemap->IsTextureLoaded())
			{
				m_studioProbe.SetSpecularCubemap(pCubemap);
				ITexture* pIrradiance = gEnv->pRenderer->EF_LoadTexture(kStudioIrradianceTexture, FT_DONT_STREAM);
				if (!pIrradiance || !pIrradiance->IsTextureLoaded())
				{
					// Without the irradiance file the light still needs a diffuse slot; it releases both, so add a reference.
					SAFE_RELEASE(pIrradiance);
					pIrradiance = pCubemap;
					pIrradiance->AddRef();
				}
				m_studioProbe.SetDiffuseCubemap(pIrradiance);
			}
			else
			{
				SAFE_RELEASE(pCubemap);
				CryWarning(VALIDATOR_MODULE_EDITOR, VALIDATOR_WARNING, "LOD Generator: studio cubemap %s is missing; the preview falls back to the default probe.", kStudioProbeTexture);
			}
		}
	}
	else
	{
		m_lights = m_stockLights;
		SetClearColor(QColor(52, 55, 58));
	}
	update();
}

void CLODPreviewWidget::UpdateStudioLights()
{
	const Matrix34 cameraMatrix = m_camera.GetMatrix();
	const Vec3 right = cameraMatrix.GetColumn0().GetNormalizedSafe(Vec3(1, 0, 0));
	const Vec3 forward = cameraMatrix.GetColumn1().GetNormalizedSafe(Vec3(0, 1, 0));
	const Vec3 up = cameraMatrix.GetColumn2().GetNormalizedSafe(Vec3(0, 0, 1));

	// Key: neutral white sun from the upper left of the camera, so the visible faces get shaped light.
	SRenderLight& key = m_studioKeyLight;
	key = SRenderLight();
	key.m_Flags |= DLF_SUN | DLF_DIRECTIONAL;
	key.SetRadius(100000.0f);
	key.SetPosition(m_cameraTarget + (-forward * 0.7f + up * 0.6f - right * 0.45f).GetNormalized() * 10000.0f);
	key.SetLightColor(ColorF(1.8f, 1.8f, 1.8f, 1.0f));

	// Environment probe: only its cubemap is read by the secondary-view forward pass; the volume just has to cover the preview.
	m_studioProbe.m_Flags = DLF_DEFERRED_CUBEMAPS;
	m_studioProbe.SetPosition(m_cameraTarget);
	m_studioProbe.SetRadius(100000.0f, 0.0f);
	m_studioProbe.m_ProbeExtents = Vec3(100000.0f);
	m_studioProbe.SetLightColor(ColorF(1.0f, 1.0f, 1.0f, 1.0f));
	m_studioProbe.SetMatrix(Matrix34::CreateIdentity());
}
// End of Code Modification - LOD Generator Preview Lighting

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
	// Code Modification - LOD Generator Preview Lighting: Submit the camera-relative rig before the object.
	if (m_studioLighting)
	{
		UpdateStudioLights();
		GetRenderer()->EF_ADDDlight(&m_studioKeyLight, passInfo);
		if (m_studioProbe.GetSpecularCubemap())
		{
			GetRenderer()->EF_AddDeferredLight(m_studioProbe, 1.0f, passInfo);
		}
		// The cubemap carries the fill; keep the flat ambient term neutral and low so it does not wash out the shape.
		renderParams.AmbientColor = ColorF(0.08f, 0.08f, 0.08f, 1.0f);
	}
	// End of Code Modification - LOD Generator Preview Lighting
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
// Code Modification - LOD Generator Capture: QPreviewWidget::GetImage reads tightly packed RGB rows into a
// 4-byte aligned QImage, so the capture width is rounded to a multiple of four to keep rows aligned. The
// widget is resized only for the capture and restored afterwards; the camera framing is refitted.
QImage CLODPreviewWidget::CaptureImage(int width, int height)
{
	width = max(64, (width + 3) & ~3);
	height = max(64, height);
	const QSize previousMinimum = minimumSize();
	const QSize previousMaximum = maximumSize();
	setFixedSize(width, height);
	resize(width, height);
	QCoreApplication::processEvents();
	FitToScreen();
	// The first frame streams in textures requested by GetImage; the second one is the stable result.
	GetImage();
	QImage image = GetImage().copy();
	setMinimumSize(previousMinimum);
	setMaximumSize(previousMaximum);
	update();
	return image;
}
// End of Code Modification - LOD Generator Capture
// End of Code Modification - LOD Generator
