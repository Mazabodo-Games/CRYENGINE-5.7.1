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

protected:
	virtual void RenderObject(IMaterial* pMaterial, const SRenderingPassInfo& passInfo) override;

private:
	int m_selectedLod;
	_smart_ptr<IStatObj> m_generatedLods[MAX_STATOBJ_LODS_NUM];
};
// End of Code Modification - LOD Generator
