// Copyright 2017-2021 Crytek GmbH / Crytek Group. All rights reserved.

#pragma once

#include "SubstanceCommon.h"
#include <EditorFramework/Editor.h>

namespace EditorSubstance
{
	namespace OutputEditor {
		class CSubstanceOutputEditorWidget;
	}

	class CProjectDefaultsPresetsEditor : public CDockableEditor
	{
		Q_OBJECT
	public:
		CProjectDefaultsPresetsEditor(QWidget* parent = nullptr);

		bool OnSave();
	protected:
		void RegisterActions();
		virtual const char* GetEditorName() const override { return "Substance Graph Default Mapping Editor"; }
		// Code Modification - UI Menu Bar: Override to enable classic QMenuBar.
		virtual void        Initialize() override;
		// End of Code Modification - UI Menu Bar
		bool TryClose();

		bool OnClose();

		virtual void closeEvent(QCloseEvent *) override;

		virtual bool CanQuit(std::vector<string>& unsavedChanges) override;

	private:
		OutputEditor::CSubstanceOutputEditorWidget* m_editorWidget;
		bool m_modified;
	};

}
