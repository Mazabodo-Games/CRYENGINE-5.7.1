// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - LOD Generator Python Commands: The "lodgen" module drives the LOD Generator from Sandbox
// Python and the editor command line, so generation, baking, batches and captures can run unattended.
#include "StdAfx.h"
#include "LODGeneratorWindow.h"
#include "LODGeneratorTasks.h"

#include <BoostPythonMacros.h>
#include <Cry3DEngine/CGF/CryHeaders.h>
#include <CrySystem/IConsole.h>
#include <IEditor.h>
#include <IViewportManager.h>
#include <RenderViewport.h>
#include <CryRenderer/IRenderer.h>

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QPointer>
#include <QRegularExpression>
#include <QTimer>

#include <functional>

namespace Private_LODGeneratorPython
{
// Commands return strings through this buffer; Python copies it before the next call.
string g_lastResult;

const char* ReturnText(const QString& text)
{
	g_lastResult = text.toUtf8().constData();
	return g_lastResult.c_str();
}

CLODGeneratorWindow* OpenWindow()
{
	if (CLODGeneratorWindow* pWindow = CLODGeneratorWindow::GetActiveInstance())
	{
		return pWindow;
	}
	GetIEditor()->CreateDockable("LOD Generator");
	return CLODGeneratorWindow::GetActiveInstance();
}

// Every command except status and cancel needs an idle tool; a running job is never re-entered.
CLODGeneratorWindow* GetIdleWindow(const char* szCommand)
{
	CLODGeneratorWindow* pWindow = OpenWindow();
	if (!pWindow)
	{
		CryWarning(VALIDATOR_MODULE_EDITOR, VALIDATOR_WARNING, "lodgen.%s: the LOD Generator could not be opened.", szCommand);
		return nullptr;
	}
	if (pWindow->IsBusy())
	{
		CryWarning(VALIDATOR_MODULE_EDITOR, VALIDATOR_WARNING, "lodgen.%s: the LOD Generator is busy; call lodgen.cancel() or wait.", szCommand);
		return nullptr;
	}
	return pWindow;
}

QStringList SplitPaths(const char* szPaths)
{
	return QString::fromUtf8(szPaths ? szPaths : "").split(QRegularExpression("[;\\n]"), QString::SkipEmptyParts);
}

bool PyOpen()
{
	return OpenWindow() != nullptr;
}

bool PyLoadSource(const char* szCgfPath)
{
	CLODGeneratorWindow* pWindow = GetIdleWindow("load_source");
	return pWindow && pWindow->LoadSourceFile(QString::fromUtf8(szCgfPath));
}

bool PyShowObject(const char* szCgfPathOrEmpty)
{
	CLODGeneratorWindow* pWindow = GetIdleWindow("show_object");
	if (!pWindow)
	{
		return false;
	}
	const QString path = QString::fromUtf8(szCgfPathOrEmpty ? szCgfPathOrEmpty : "").trimmed();
	return path.isEmpty() || path.compare("selected", Qt::CaseInsensitive) == 0
		? pWindow->LoadSelectedObject()
		: pWindow->LoadSourceFile(path);
}

bool PySetPreset(const char* szPreset)
{
	CLODGeneratorWindow* pWindow = GetIdleWindow("set_preset");
	return pWindow && pWindow->ApplyPreset(QString::fromUtf8(szPreset));
}

bool PySetSetting(const char* szKey, const char* szValue)
{
	CLODGeneratorWindow* pWindow = GetIdleWindow("set_setting");
	QString error;
	if (pWindow && !pWindow->SetSetting(QString::fromUtf8(szKey), QString::fromUtf8(szValue), error))
	{
		CryWarning(VALIDATOR_MODULE_EDITOR, VALIDATOR_WARNING, "lodgen.set_setting: %s", error.toUtf8().constData());
		return false;
	}
	return pWindow != nullptr;
}

bool PySetLodSetting(int lod, const char* szKey, const char* szValue)
{
	CLODGeneratorWindow* pWindow = GetIdleWindow("set_lod_setting");
	QString error;
	if (pWindow && !pWindow->SetLodSetting(lod, QString::fromUtf8(szKey), QString::fromUtf8(szValue), error))
	{
		CryWarning(VALIDATOR_MODULE_EDITOR, VALIDATOR_WARNING, "lodgen.set_lod_setting: %s", error.toUtf8().constData());
		return false;
	}
	return pWindow != nullptr;
}

bool PyPreview()
{
	CLODGeneratorWindow* pWindow = GetIdleWindow("preview");
	return pWindow && pWindow->RunPreviewChain();
}

bool PyGenerateAll()
{
	CLODGeneratorWindow* pWindow = GetIdleWindow("generate_all");
	return pWindow && pWindow->RunGenerateAll();
}

bool PyExport()
{
	CLODGeneratorWindow* pWindow = GetIdleWindow("export");
	return pWindow && pWindow->ExportGeneratedLods();
}

// The asynchronous variants return at once so a script can watch lodgen.status() or call lodgen.cancel().
bool StartAsync(const char* szCommand, const std::function<void(CLODGeneratorWindow*)>& action)
{
	CLODGeneratorWindow* pWindow = GetIdleWindow(szCommand);
	if (!pWindow)
	{
		return false;
	}
	QPointer<CLODGeneratorWindow> pGuardedWindow(pWindow);
	QTimer::singleShot(0, pWindow, [pGuardedWindow, action]()
	{
		if (pGuardedWindow && !pGuardedWindow->IsBusy())
		{
			action(pGuardedWindow);
		}
	});
	return true;
}

bool PyPreviewAsync()
{
	return StartAsync("preview_async", [](CLODGeneratorWindow* pWindow) { pWindow->RunPreviewChain(); });
}

bool PyGenerateAllAsync()
{
	return StartAsync("generate_all_async", [](CLODGeneratorWindow* pWindow) { pWindow->RunGenerateAll(); });
}

bool PyCancel()
{
	CLODGeneratorWindow* pWindow = CLODGeneratorWindow::GetActiveInstance();
	if (!pWindow || !pWindow->IsBusy())
	{
		return false;
	}
	pWindow->RequestCancel();
	return true;
}

const char* PyStatus()
{
	CLODGeneratorWindow* pWindow = CLODGeneratorWindow::GetActiveInstance();
	return ReturnText(pWindow ? pWindow->GetStatusJson() : QString("{\"open\":false}"));
}

bool PySelectLod(int lod)
{
	CLODGeneratorWindow* pWindow = GetIdleWindow("select_lod");
	return pWindow && pWindow->SelectLod(lod);
}

bool PyCapture(int lod, const char* szPngPath)
{
	CLODGeneratorWindow* pWindow = GetIdleWindow("capture");
	return pWindow && pWindow->CaptureLod(lod, QString::fromUtf8(szPngPath), 512, 512);
}

bool PyCaptureSized(int lod, const char* szPngPath, int width, int height)
{
	CLODGeneratorWindow* pWindow = GetIdleWindow("capture_sized");
	return pWindow && pWindow->CaptureLod(lod, QString::fromUtf8(szPngPath), width, height);
}

// Viewport LOD forcing reuses the engine's own e_LodMin/e_LodMax range. Both are clamped to one value and
// the previous range is restored by clear_force_lod, so the editor returns to its original state.
int g_savedLodMin = -1;
int g_savedLodMax = -1;

bool PyForceLod(int lod)
{
	ICVar* pLodMin = gEnv->pConsole->GetCVar("e_LodMin");
	ICVar* pLodMax = gEnv->pConsole->GetCVar("e_LodMax");
	if (!pLodMin || !pLodMax || lod < 0 || lod >= MAX_STATOBJ_LODS_NUM)
	{
		return false;
	}
	if (g_savedLodMin < 0)
	{
		g_savedLodMin = pLodMin->GetIVal();
		g_savedLodMax = pLodMax->GetIVal();
	}
	pLodMin->Set(lod);
	pLodMax->Set(lod);
	// Keep the LOD Generator preview on the same LOD when it is open and idle.
	CLODGeneratorWindow* pWindow = CLODGeneratorWindow::GetActiveInstance();
	if (pWindow && !pWindow->IsBusy())
	{
		pWindow->SelectLod(lod);
	}
	return true;
}

bool PyClearForceLod()
{
	ICVar* pLodMin = gEnv->pConsole->GetCVar("e_LodMin");
	ICVar* pLodMax = gEnv->pConsole->GetCVar("e_LodMax");
	if (!pLodMin || !pLodMax)
	{
		return false;
	}
	pLodMin->Set(g_savedLodMin >= 0 ? g_savedLodMin : 0);
	pLodMax->Set(g_savedLodMax >= 0 ? g_savedLodMax : MAX_STATOBJ_LODS_NUM - 1);
	g_savedLodMin = -1;
	g_savedLodMax = -1;
	return true;
}

bool PySetPreviewLighting(bool studio)
{
	CLODGeneratorWindow* pWindow = GetIdleWindow("set_preview_lighting");
	if (pWindow)
	{
		pWindow->SetPreviewStudioLighting(studio);
	}
	return pWindow != nullptr;
}

// The level viewport renders through the full pipeline with the level's sun, sky and exposure. Its presented
// back buffer is written through the renderer's own screenshot path, so the image is the renderer output and
// not a desktop grab; this works on a hidden or offscreen editor desktop.
bool PyCaptureViewport(const char* szImagePath)
{
	IViewportManager* pViewportManager = GetIEditor()->GetViewportManager();
	CRenderViewport* pViewport = pViewportManager ? dynamic_cast<CRenderViewport*>(pViewportManager->GetGameViewport()) : nullptr;
	if (!pViewport || !gEnv->pRenderer || !szImagePath || !szImagePath[0])
	{
		CryWarning(VALIDATOR_MODULE_EDITOR, VALIDATOR_WARNING, "lodgen.capture_viewport: no perspective viewport or path.");
		return false;
	}
	const QString imagePath = QDir::fromNativeSeparators(QString::fromUtf8(szImagePath));
	QDir().mkpath(QFileInfo(imagePath).absolutePath());
	QFile::remove(imagePath);
	return gEnv->pRenderer->ScreenShot(imagePath.toUtf8().constData(), pViewport->GetDisplayContextKey()) && QFileInfo::exists(imagePath);
}

int PyBatchAdd(const char* szPaths)
{
	CLODGeneratorWindow* pWindow = GetIdleWindow("batch_add");
	return pWindow ? pWindow->AddBatchPaths(SplitPaths(szPaths)) : 0;
}

int PyBatchAddFolder(const char* szFolder)
{
	CLODGeneratorWindow* pWindow = GetIdleWindow("batch_add_folder");
	return pWindow ? pWindow->AddBatchFolder(QString::fromUtf8(szFolder)) : 0;
}

bool PyBatchClear()
{
	CLODGeneratorWindow* pWindow = GetIdleWindow("batch_clear");
	if (pWindow)
	{
		pWindow->ClearBatch();
	}
	return pWindow != nullptr;
}

int PyBatchAssignPreset(const char* szPreset)
{
	CLODGeneratorWindow* pWindow = GetIdleWindow("batch_assign_preset");
	return pWindow ? pWindow->AssignBatchPreset(QString::fromUtf8(szPreset), false) : 0;
}

bool PyBatchRun()
{
	CLODGeneratorWindow* pWindow = GetIdleWindow("batch_run");
	return pWindow && pWindow->RunBatch(false);
}

bool PyBatchRunAsync()
{
	return StartAsync("batch_run_async", [](CLODGeneratorWindow* pWindow) { pWindow->RunBatch(false); });
}

bool PyBatchRetryFailed()
{
	CLODGeneratorWindow* pWindow = GetIdleWindow("batch_retry_failed");
	return pWindow && pWindow->RunBatch(true);
}

bool PyBatchPause(bool paused)
{
	CLODGeneratorWindow* pWindow = CLODGeneratorWindow::GetActiveInstance();
	if (!pWindow)
	{
		return false;
	}
	pWindow->SetBatchPaused(paused);
	return true;
}

bool PyBatchReport(const char* szReportPath)
{
	CLODGeneratorWindow* pWindow = GetIdleWindow("batch_report");
	return pWindow && pWindow->ExportBatchReport(QString::fromUtf8(szReportPath));
}
} // namespace Private_LODGeneratorPython

DECLARE_PYTHON_MODULE(lodgen);

REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyOpen, lodgen, open, "Opens the LOD Generator (or returns the open one).", "lodgen.open()");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyLoadSource, lodgen, load_source, "Loads a static CGF as LOD0 source (absolute or project-relative path).", "lodgen.load_source('objects/props/crate.cgf')");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyShowObject, lodgen, show_object, "Shows a CGF in the LOD Generator; an empty string or 'selected' uses the selected object.", "lodgen.show_object('selected')");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PySetPreset, lodgen, set_preset, "Applies a preset by name (Fast Preview, Balanced, Production, Hero Asset, Architecture, Rock / Organic, Vegetation, Aggressive Distant LOD, Voxel Remesh, Custom).", "lodgen.set_preset('Balanced')");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PySetSetting, lodgen, set_setting, "Sets one generation setting: method, lod_count, max_error, normal_weight, uv_weight, protect_borders, permissive, regularize, prune_components, transfer_normals, processing, atlas_padding, voxel_resolution, voxel_surface, voxel_merge, voxel_shell, voxel_smoothing, last_lod_mode (mesh, cloud, planes, impostor), billboard_planes, billboard_fidelity, billboard_cross, billboard_resolution, billboard_bands, impostor_coverage (horizontal, hemisphere, sphere), impostor_columns, impostor_rows.", "lodgen.set_setting('lod_count', '4')");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PySetLodSetting, lodgen, set_lod_setting, "Sets one LOD row value: ratio (percent), materials (0 = auto), resolution (0 = auto), texture_source (0 = bake LOD0, N = reuse LOD N).", "lodgen.set_lod_setting(2, 'materials', '1')");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyPreview, lodgen, preview, "Generates the preview LOD chain and returns when done. No files are written.", "lodgen.preview()");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyPreviewAsync, lodgen, preview_async, "Starts the preview chain and returns immediately.", "lodgen.preview_async()");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyGenerateAll, lodgen, generate_all, "Runs preview, bake (when enabled) and export; returns when done.", "lodgen.generate_all()");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyGenerateAllAsync, lodgen, generate_all_async, "Starts Generate All and returns immediately.", "lodgen.generate_all_async()");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyExport, lodgen, export, "Exports the generated LODs as name_lodN.cgf beside the source.", "lodgen.export()");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyCancel, lodgen, cancel, "Cancels the running preview, Generate All, bake or batch.", "lodgen.cancel()");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyStatus, lodgen, status, "Returns the tool state as JSON (busy, progress, message, error, source, lods, batch).", "json.loads(lodgen.status())");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PySelectLod, lodgen, select_lod, "Shows one LOD in the LOD Generator preview.", "lodgen.select_lod(2)");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyCapture, lodgen, capture, "Renders one LOD in the preview to a 512x512 PNG.", "lodgen.capture(1, 'C:/captures/lod1.png')");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyCaptureSized, lodgen, capture_sized, "Renders one LOD in the preview to a PNG of the given size.", "lodgen.capture_sized(1, 'C:/captures/lod1.png', 1024, 768)");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PySetPreviewLighting, lodgen, set_preview_lighting, "Switches the LOD Generator preview between the studio light rig (True) and the stock preview light (False).", "lodgen.set_preview_lighting(True)");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyCaptureViewport, lodgen, capture_viewport, "Writes the perspective level viewport (renderer output) to an image file (.png, .jpg or .tga).", "lodgen.capture_viewport('C:/captures/level_lod1.png')");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyForceLod, lodgen, force_lod, "Forces every static object in the viewports to one LOD through e_LodMin/e_LodMax.", "lodgen.force_lod(2)");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyClearForceLod, lodgen, clear_force_lod, "Restores the e_LodMin/e_LodMax range saved by force_lod.", "lodgen.clear_force_lod()");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyBatchAdd, lodgen, batch_add, "Adds CGFs to the batch queue; paths separated by ';'. Returns how many were added.", "lodgen.batch_add('a.cgf;b.cgf')");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyBatchAddFolder, lodgen, batch_add_folder, "Adds every source CGF under a folder (generated _lodN files are skipped).", "lodgen.batch_add_folder('E:/Project/Assets/objects/props')");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyBatchClear, lodgen, batch_clear, "Clears the batch queue.", "lodgen.batch_clear()");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyBatchAssignPreset, lodgen, batch_assign_preset, "Applies a preset and stores the resulting settings on every queued entry.", "lodgen.batch_assign_preset('Production')");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyBatchRun, lodgen, batch_run, "Processes every pending entry with Generate All; returns when done.", "lodgen.batch_run()");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyBatchRunAsync, lodgen, batch_run_async, "Starts the batch and returns immediately.", "lodgen.batch_run_async()");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyBatchRetryFailed, lodgen, batch_retry_failed, "Re-queues failed or cancelled entries and processes them.", "lodgen.batch_retry_failed()");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyBatchPause, lodgen, batch_pause, "Pauses (True) the batch after the current entry, or resumes it (False).", "lodgen.batch_pause(True)");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_LODGeneratorPython::PyBatchReport, lodgen, batch_report, "Writes the batch results as CSV.", "lodgen.batch_report('C:/reports/lod_batch.csv')");
// End of Code Modification - LOD Generator Python Commands
