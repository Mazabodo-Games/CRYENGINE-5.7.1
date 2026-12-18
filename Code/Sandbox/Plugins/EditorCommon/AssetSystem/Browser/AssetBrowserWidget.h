// Copyright 2019-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include "AssetBrowser.h"
#include "EditorCommonAPI.h"

class CAssetEditor;
class QCommandAction;
class QTimer;

// Code Modification - UI Menu Bar: Added EDITOR_COMMON_API so EditorEnvironment can subclass this.
class EDITOR_COMMON_API CAssetBrowserWidget : public CAssetBrowser
// End of Code Modification - UI Menu Bar
{
	Q_OBJECT
	Q_INTERFACES(IStateSerializable)
public:
	CAssetBrowserWidget(CAssetEditor* pOwner);

	virtual const char* GetEditorName() const override { return "Asset Browser Widget"; }
	virtual void        SetLayout(const QVariantMap& state) override;
	virtual QVariantMap GetLayout() const override;

	bool                IsSyncSelection() const;
	void                SetSyncSelection(bool syncSelection);

protected:
	virtual void UpdatePreview(const QModelIndex& currentIndex) override;
	virtual void OnActivated(CAsset* pAsset) override;

	virtual void showEvent(QShowEvent* pEvent) override;
	virtual void closeEvent(QCloseEvent* pEvent) override;

private:
	CAsset* GetCurrentAsset() const;
	void    OnAssetOpened();
	bool    OnSyncSelection();

private:
	CAssetEditor*           m_pAssetEditor = nullptr;
	QCommandAction*         m_pActionSyncSelection = nullptr;
	std::unique_ptr<QTimer> m_pSyncSelectionTimer;

};
