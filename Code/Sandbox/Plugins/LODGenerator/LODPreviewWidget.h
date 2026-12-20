// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - LOD Generator: Extend the existing Sandbox preview so the author can inspect a specific static-object LOD.
#pragma once

#include <QT/Widgets/QPreviewWidget.h>
// Code Modification - LOD Generator: Use the engine's CGF companion limit directly.
#include <Cry3DEngine/CGF/CryHeaders.h>

class CLODPreviewWidget final : public QPreviewWidget
{
public:
	explicit CLODPreviewWidget(QWidget* pParent = nullptr);

	// Code Modification - LOD Generator: Expose the protected source object across the plugin boundary.
	IStatObj* GetSourceObject() const { return m_pObject; }

	void SetSelectedLod(int lod);
	int GetSelectedLod() const { return m_selectedLod; }
	void SetGeneratedLod(int lod, IStatObj* pObject);
	void ClearGeneratedLods();
	IStatObj* GetGeneratedLod(int lod) const;
	IStatObj* GetDisplayedObject() const;
	// Code Modification - LOD Generator Capture: Render the displayed LOD at an exact size for image comparison.
	QImage CaptureImage(int width, int height);
	// End of Code Modification - LOD Generator Capture
	// Code Modification - LOD Generator Preview Lighting: Camera-relative key light; false restores the stock fixed light.
	void SetStudioLighting(bool enable);
	bool IsStudioLighting() const { return m_studioLighting; }
	// End of Code Modification - LOD Generator Preview Lighting

protected:
	virtual void RenderObject(IMaterial* pMaterial, const SRenderingPassInfo& passInfo) override;

private:
	int m_selectedLod;
	_smart_ptr<IStatObj> m_generatedLods[MAX_STATOBJ_LODS_NUM];
	// Code Modification - LOD Generator Preview Lighting: The renderer keeps light pointers until the frame ends,
	// so the rig lives in members; the stock lights are kept to restore the original look.
	void UpdateStudioLights();
	bool                      m_studioLighting = true;
	std::vector<SRenderLight> m_stockLights;
	SRenderLight              m_studioKeyLight;
	SRenderLight              m_studioProbe; // Owns the studio cubemap reference.
	// End of Code Modification - LOD Generator Preview Lighting
};
// End of Code Modification - LOD Generator
