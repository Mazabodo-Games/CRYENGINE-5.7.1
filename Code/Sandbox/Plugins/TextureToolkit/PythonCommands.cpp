// Copyright 2026 Mazabodo. Custom addition to CRYENGINE 5.7.1, shared with the CRYENGINE community.
// Anyone interested is welcome to use and improve it.

// Code Modification - Texture Toolkit Python Commands: The "texturetoolkit" module runs every tool flow
// from Sandbox Python without a window or a dialog, so batches and tests can run unattended.
#include "StdAfx.h"
#include "ConvertPipeline.h"
#include "DdsExport.h"
#include "MaterialLinker.h"
#include "SourceCleanup.h"
#include "Tasks.h"
#include "ToolkitWindow.h"

#include <BoostPythonMacros.h>
#include <IEditor.h>

#include <QDir>
#include <QPixmap>
#include <QTabWidget>
#include <QEventLoop>
#include <QTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace Private_TextureToolkitPython
{
using namespace TextureToolkit;

// Options changed by set_option live for the editor session and are independent from the window.
SConvertOptions   g_convertOptions;
SLinkOptions      g_linkOptions;
SDdsExportOptions g_ddsOptions;
QString           g_lastError;

// Commands return strings through this buffer; Python copies it before the next call.
string g_lastResult;

const char* const kBusyMessage = "another job is running; call texturetoolkit.cancel() or wait.";

QString FromUtf8(const char* szText)
{
	return QString::fromUtf8(szText ? szText : "");
}

QString PathFromUtf8(const char* szPath)
{
	return QDir::fromNativeSeparators(FromUtf8(szPath).trimmed());
}

void Warn(const char* szCommand, const QString& message)
{
	g_lastError = message;
	CryWarning(VALIDATOR_MODULE_EDITOR, VALIDATOR_WARNING, "texturetoolkit.%s: %s", szCommand, message.toUtf8().constData());
}

const char* ReturnJson(const QJsonObject& object)
{
	g_lastResult = QJsonDocument(object).toJson(QJsonDocument::Compact).constData();
	return g_lastResult.c_str();
}

const char* ReturnError(const char* szCommand, const QString& message)
{
	Warn(szCommand, message);
	QJsonObject object;
	object["error"] = message;
	return ReturnJson(object);
}

bool PyOpen()
{
	if (CTextureToolkitWindow* pWindow = CTextureToolkitWindow::GetInstance())
	{
		pWindow->Raise();
		return true;
	}
	return GetIEditor()->CreateDockable("Texture Toolkit") != nullptr;
}

const char* RunConvert(const char* szCommand, const QString& source, const QString& destination, bool dryRun, const SConvertOptions& options)
{
	const CJobScope job;
	if (!job.IsOwner())
	{
		return ReturnError(szCommand, kBusyMessage);
	}
	g_lastError.clear();
	SConvertReport report;
	const bool completed = Tasks::RunInBackground([&]()
	{
		report = PlanFolder(source, destination, options);
		if (!dryRun && report.error.isEmpty() && !Tasks::IsCancelRequested())
		{
			report.dryRun = false;
			ExecutePlan(report, options);
		}
	});
	if (!completed)
	{
		report.error = "an unexpected error stopped the job.";
	}
	if (Tasks::IsCancelRequested())
	{
		report.cancelled = true;
	}
	SetLastReport(report);
	if (!report.error.isEmpty())
	{
		Warn(szCommand, report.error);
	}
	return ReturnJson(ReportToJson(report));
}

const char* PyScanFolder(const char* szFolder)
{
	return RunConvert("scan_folder", PathFromUtf8(szFolder), QString(), true, g_convertOptions);
}

const char* PyConvertFolder(const char* szSource, const char* szDestination, bool dryRun, bool removeSources)
{
	SConvertOptions options = g_convertOptions;
	// Permanent removal is only ever requested per call, never remembered.
	if (removeSources)
	{
		options.sourcePolicy = ESourcePolicy::Delete;
	}
	return RunConvert("convert_folder", PathFromUtf8(szSource), PathFromUtf8(szDestination), dryRun, options);
}

bool ParseBool(const QString& value, bool& result)
{
	if (value == "1" || value == "true" || value == "on")
	{
		result = true;
		return true;
	}
	if (value == "0" || value == "false" || value == "off")
	{
		result = false;
		return true;
	}
	return false;
}

bool ParseNumber(const QString& value, float minimum, float maximum, float& result)
{
	bool ok = false;
	const float number = value.toFloat(&ok);
	if (!ok || !(number >= minimum && number <= maximum))
	{
		return false;
	}
	result = number;
	return true;
}

bool ApplyOption(const QString& name, const QString& value)
{
	struct SBoolOption
	{
		const char* szName;
		bool*       pValue;
	};
	const SBoolOption boolOptions[] =
	{
		{ "recursive",                &g_convertOptions.recursive },
		{ "metal_rough",              &g_convertOptions.convertMetalRough },
		{ "linear_physical",          &g_convertOptions.linearPhysical },
		{ "multiply_ao",              &g_convertOptions.multiplyOcclusion },
		{ "opacity_in_albedo",        &g_convertOptions.opacityInAlbedoAlpha },
		{ "roughness_srgb",           &g_convertOptions.roughnessIsSrgb },
		{ "resize_mismatched",        &g_convertOptions.resizeMismatched },
		{ "normal_without_gloss_ddn", &g_convertOptions.normalWithoutGlossAsDdn },
		// Code Modification - Texture Toolkit Normal From Height
		{ "normal_from_height",       &g_convertOptions.normalFromHeight },
		// End of Code Modification - Texture Toolkit Normal From Height
		{ "rc_test",                  &g_convertOptions.testWithResourceCompiler },
		{ "accept_non_standard",      &g_linkOptions.acceptNonStandardNames },
		{ "adjust_material",          &g_linkOptions.adjustMaterialParameters },
		{ "height_feature",           &g_linkOptions.enableHeightFeature },
		{ "dds_overwrite",            &g_ddsOptions.overwrite }
	};
	for (const SBoolOption& option : boolOptions)
	{
		if (name == option.szName)
		{
			return ParseBool(value, *option.pValue);
		}
	}

	if (name == "naming" && (value == "library" || value == "engine"))
	{
		g_convertOptions.naming = value == "engine" ? ENaming::Engine : ENaming::Library;
		return true;
	}
	if (name == "flip_green")
	{
		if (value == "auto")
		{
			g_convertOptions.greenFlip = EGreenFlip::FromName;
			return true;
		}
		bool flip = false;
		if (!ParseBool(value, flip))
		{
			return false;
		}
		g_convertOptions.greenFlip = flip ? EGreenFlip::On : EGreenFlip::Off;
		return true;
	}
	if (name == "existing")
	{
		if (value != "skip" && value != "overwrite" && value != "rename")
		{
			return false;
		}
		g_convertOptions.existing = value == "overwrite" ? EExistingOutput::Overwrite
			: (value == "rename" ? EExistingOutput::Rename : EExistingOutput::Skip);
		return true;
	}
	// Deletion is deliberately absent: it is the remove_sources argument of convert_folder.
	if (name == "source_policy" && (value == "move" || value == "keep"))
	{
		g_convertOptions.sourcePolicy = value == "keep" ? ESourcePolicy::Keep : ESourcePolicy::MoveToSourceFolder;
		return true;
	}
	if (name == "dielectric_specular")
	{
		return ParseNumber(value, 0.0f, 255.0f, g_convertOptions.dielectricSpecular);
	}
	if (name == "dielectric_f0")
	{
		float f0 = 0.0f;
		if (!ParseNumber(value, 0.0f, 1.0f, f0))
		{
			return false;
		}
		// The option is stored as an sRGB 0..255 value, reflectance is given in linear light.
		const float srgb = f0 <= 0.0031308f ? f0 * 12.92f : 1.055f * powf(f0, 1.0f / 2.4f) - 0.055f;
		g_convertOptions.dielectricSpecular = srgb * 255.0f;
		return true;
	}
	if (name == "default_gloss")
	{
		return ParseNumber(value, 0.0f, 255.0f, g_convertOptions.defaultGloss);
	}
	// Code Modification - Texture Toolkit Normal From Height
	if (name == "normal_from_height_strength")
	{
		return ParseNumber(value, 0.0f, 100.0f, g_convertOptions.normalFromHeightStrength);
	}
	// End of Code Modification - Texture Toolkit Normal From Height
	if (name == "min_confidence")
	{
		return ParseNumber(value, 0.0f, 1.0f, g_linkOptions.minConfidence);
	}
	return false;
}

bool PySetOption(const char* szName, const char* szValue)
{
	const QString name = FromUtf8(szName).trimmed().toLower();
	const QString value = FromUtf8(szValue).trimmed().toLower();
	if (!ApplyOption(name, value))
	{
		Warn("set_option", "unknown option or invalid value: " + name + " = " + value);
		return false;
	}
	return true;
}

// Effective values of every set_option name, so an automated test can prove which settings produced a result.
const char* PyGetOptions()
{
	const SConvertOptions& convert = g_convertOptions;
	QJsonObject object;
	object["naming"] = convert.naming == ENaming::Engine ? "engine" : "library";
	object["recursive"] = convert.recursive;
	object["metal_rough"] = convert.convertMetalRough;
	object["linear_physical"] = convert.linearPhysical;
	object["dielectric_specular"] = convert.dielectricSpecular;
	object["multiply_ao"] = convert.multiplyOcclusion;
	object["opacity_in_albedo"] = convert.opacityInAlbedoAlpha;
	object["flip_green"] = convert.greenFlip == EGreenFlip::On ? "on" : (convert.greenFlip == EGreenFlip::FromName ? "auto" : "off");
	object["roughness_srgb"] = convert.roughnessIsSrgb;
	object["resize_mismatched"] = convert.resizeMismatched;
	object["default_gloss"] = convert.defaultGloss;
	object["normal_without_gloss_ddn"] = convert.normalWithoutGlossAsDdn;
	// Code Modification - Texture Toolkit Normal From Height
	object["normal_from_height"] = convert.normalFromHeight;
	object["normal_from_height_strength"] = convert.normalFromHeightStrength;
	// End of Code Modification - Texture Toolkit Normal From Height
	object["existing"] = convert.existing == EExistingOutput::Overwrite ? "overwrite" : (convert.existing == EExistingOutput::Rename ? "rename" : "skip");
	object["source_policy"] = convert.sourcePolicy == ESourcePolicy::Keep ? "keep" : "move";
	object["rc_test"] = convert.testWithResourceCompiler;
	object["accept_non_standard"] = g_linkOptions.acceptNonStandardNames;
	object["adjust_material"] = g_linkOptions.adjustMaterialParameters;
	object["height_feature"] = g_linkOptions.enableHeightFeature;
	object["min_confidence"] = g_linkOptions.minConfidence;
	object["dds_overwrite"] = g_ddsOptions.overwrite;
	return ReturnJson(object);
}

// Saves the tool window itself (never the desktop) so a test running on a hidden desktop can show the UI.
bool PyCaptureWindow(const char* szPath, int tab)
{
	CTextureToolkitWindow* pWindow = CTextureToolkitWindow::GetInstance();
	if (!pWindow)
	{
		Warn("capture_window", "the window is not open; call texturetoolkit.open() first.");
		return false;
	}
	QTabWidget* pTabs = pWindow->findChild<QTabWidget*>();
	if (pTabs && tab >= 0 && tab < pTabs->count())
	{
		pTabs->setCurrentIndex(tab);
	}
	// The window refreshes its enabled state on a timer; let it run so a finished job is not captured as busy.
	QEventLoop settle;
	QTimer::singleShot(400, &settle, &QEventLoop::quit);
	settle.exec();
	const QString path = PathFromUtf8(szPath);
	if (!pWindow->grab().save(path))
	{
		Warn("capture_window", "could not write " + path);
		return false;
	}
	return true;
}

const char* PyRestoreLast()
{
	const CJobScope job;
	if (!job.IsOwner())
	{
		return ReturnError("restore_last", kBusyMessage);
	}
	g_lastError.clear();
	QStringList restored;
	QString error;
	bool succeeded = false;
	const bool completed = Tasks::RunInBackground([&]()
	{
		succeeded = RestoreLastOperation(restored, error);
	});
	if (!completed)
	{
		error = "an unexpected error stopped the job.";
	}
	if (!error.isEmpty())
	{
		Warn("restore_last", error);
	}
	QJsonObject object;
	object["ok"] = completed && succeeded;
	object["restored"] = QJsonArray::fromStringList(restored);
	object["error"] = error;
	return ReturnJson(object);
}

const char* RunLink(const char* szCommand, const char* szMaterial, const char* szFolder, bool apply, float minConfidence)
{
	const CJobScope job;
	if (!job.IsOwner())
	{
		return ReturnError(szCommand, kBusyMessage);
	}
	g_lastError.clear();
	SLinkOptions options = g_linkOptions;
	options.searchFolder = PathFromUtf8(szFolder);
	options.minConfidence = minConfidence;

	SLinkResult result = ProposeLinks(PathFromUtf8(szMaterial), options);
	bool applied = false;
	QString applyError;
	if (apply && result.error.isEmpty())
	{
		applied = ApplyLinks(result, options, applyError);
		if (!applied && applyError.isEmpty())
		{
			applyError = "the material could not be changed.";
		}
	}
	const QString error = result.error.isEmpty() ? applyError : result.error;
	if (!error.isEmpty())
	{
		Warn(szCommand, error);
	}
	QJsonObject object = LinkResultToJson(result);
	object["applied"] = applied;
	object["apply_error"] = applyError;
	return ReturnJson(object);
}

const char* PyFindTextures(const char* szMaterial, const char* szFolder)
{
	return RunLink("find_textures", szMaterial, szFolder, false, g_linkOptions.minConfidence);
}

const char* PyLinkMaterial(const char* szMaterial, const char* szFolder, bool dryRun, float minConfidence)
{
	// A negative threshold means "not given": use the one set by set_option.
	return RunLink("link_material", szMaterial, szFolder, !dryRun, minConfidence < 0.0f ? g_linkOptions.minConfidence : minConfidence);
}

const char* PyDdsToTif(const char* szDds, const char* szOutputFolder, bool splitChannels)
{
	const CJobScope job;
	if (!job.IsOwner())
	{
		return ReturnError("dds_to_tif", kBusyMessage);
	}
	g_lastError.clear();
	SDdsExportOptions options = g_ddsOptions;
	options.outputFolder = PathFromUtf8(szOutputFolder);
	options.splitChannels = splitChannels;
	const SDdsExportResult result = ExportDds(PathFromUtf8(szDds), options);
	if (!result.error.isEmpty())
	{
		Warn("dds_to_tif", result.error);
	}
	return ReturnJson(DdsExportToJson(result));
}

const char* PyStatus()
{
	QJsonObject object;
	object["busy"] = Tasks::IsBusy();
	object["done"] = Tasks::GetProgressDone();
	object["total"] = Tasks::GetProgressTotal();
	object["message"] = Tasks::GetProgressMessage();
	object["cancel_requested"] = Tasks::IsCancelRequested();
	object["window_open"] = CTextureToolkitWindow::GetInstance() != nullptr;
	object["last_error"] = g_lastError;
	return ReturnJson(object);
}

bool PyCancel()
{
	if (!Tasks::IsBusy())
	{
		return false;
	}
	Tasks::RequestCancel();
	return true;
}

bool PyReport(const char* szPath)
{
	const SConvertReport& report = GetLastReport();
	if (report.sourceFolder.isEmpty())
	{
		Warn("report", "there is no scan or conversion to report yet.");
		return false;
	}
	QString error;
	if (!WriteReportCsv(report, PathFromUtf8(szPath), error))
	{
		Warn("report", error);
		return false;
	}
	return true;
}

// The shared registration macros cannot give arguments names or default values, so the commands with
// optional arguments are defined here with explicit keywords. They are scripting only.
void RegisterWithDefaults(const char* szName, const char* szDescription, const char* szExample, void (* define)())
{
	Private_CryPython::RegisterSandboxPythonCommand("texturetoolkit", szName, szDescription, szExample, [define]()
	{
		namespace bp = boost::python;
		bp::docstring_options docstringOptions(true, true, false);
		bp::object mainModule = bp::import("__main__");
		bp::scope mainScope = mainModule;
		bp::object module(bp::handle<>(bp::borrowed(PyImport_AddModule("sandbox.texturetoolkit"))));
		bp::scope moduleScope = module;
		define();
	});
}

const char* const kConvertDescription = "Converts a texture folder. An empty dst writes beside each source. dry_run only reports. remove_sources deletes the consumed sources after a verified backup.";
const char* const kLinkDescription = "Links textures to a material. An empty material means the current one. dry_run only proposes.";
const char* const kFindDescription = "Returns the texture proposal for each slot of a material without changing it.";
const char* const kDdsDescription = "Exports a DDS, also from a package, as editable TIF. An empty out_folder writes beside the DDS.";

void DefineConvertFolder()
{
	namespace bp = boost::python;
	bp::def("convert_folder", &PyConvertFolder,
	        (bp::arg("src"), bp::arg("dst") = "", bp::arg("dry_run") = true, bp::arg("remove_sources") = false),
	        kConvertDescription);
}

void DefineLinkMaterial()
{
	namespace bp = boost::python;
	bp::def("link_material", &PyLinkMaterial,
	        (bp::arg("material"), bp::arg("folder") = "", bp::arg("dry_run") = true, bp::arg("min_confidence") = -1.0f),
	        kLinkDescription);
}

void DefineFindTextures()
{
	namespace bp = boost::python;
	bp::def("find_textures", &PyFindTextures, (bp::arg("material"), bp::arg("folder") = ""), kFindDescription);
}

void DefineDdsToTif()
{
	namespace bp = boost::python;
	bp::def("dds_to_tif", &PyDdsToTif,
	        (bp::arg("dds"), bp::arg("out_folder") = "", bp::arg("split_channels") = false),
	        kDdsDescription);
}

void RegisterConvertFolder()
{
	RegisterWithDefaults("convert_folder", kConvertDescription, "texturetoolkit.convert_folder('D:/textures', '', dry_run=False)", DefineConvertFolder);
}

void RegisterLinkMaterial()
{
	RegisterWithDefaults("link_material", kLinkDescription, "texturetoolkit.link_material('objects/props/crate.mtl', '', dry_run=False)", DefineLinkMaterial);
}

void RegisterFindTextures()
{
	RegisterWithDefaults("find_textures", kFindDescription, "texturetoolkit.find_textures('objects/props/crate.mtl')", DefineFindTextures);
}

void RegisterDdsToTif()
{
	RegisterWithDefaults("dds_to_tif", kDdsDescription, "texturetoolkit.dds_to_tif('textures/rock_ddna.dds', 'D:/export', split_channels=True)", DefineDdsToTif);
}

const char* const kCaptureDescription = "Saves the open tool window to an image file. tab 0 = Converter, 1 = Link, 2 = DDS to TIF, -1 keeps the current one.";

void DefineCaptureWindow()
{
	namespace bp = boost::python;
	bp::def("capture_window", &PyCaptureWindow, (bp::arg("path"), bp::arg("tab") = -1), kCaptureDescription);
}

void RegisterCaptureWindow()
{
	RegisterWithDefaults("capture_window", kCaptureDescription, "texturetoolkit.capture_window('D:/captures/toolkit.png', 0)", DefineCaptureWindow);
}

CAutoRegisterPythonCommandHelper g_registerCaptureWindow(RegisterCaptureWindow);
CAutoRegisterPythonCommandHelper g_registerConvertFolder(RegisterConvertFolder);
CAutoRegisterPythonCommandHelper g_registerLinkMaterial(RegisterLinkMaterial);
CAutoRegisterPythonCommandHelper g_registerFindTextures(RegisterFindTextures);
CAutoRegisterPythonCommandHelper g_registerDdsToTif(RegisterDdsToTif);
} // namespace Private_TextureToolkitPython

DECLARE_PYTHON_MODULE(texturetoolkit);

REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_TextureToolkitPython::PyOpen, texturetoolkit, open, "Opens the Texture Toolkit window or raises the open one.", "texturetoolkit.open()");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_TextureToolkitPython::PyScanFolder, texturetoolkit, scan_folder, "Returns the texture sets, outputs and warnings of a folder as JSON. Writes nothing.", "json.loads(texturetoolkit.scan_folder('D:/textures'))");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_TextureToolkitPython::PySetOption, texturetoolkit, set_option, "Sets one option for the following commands.", "texturetoolkit.set_option('flip_green', 'auto')");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_TextureToolkitPython::PyGetOptions, texturetoolkit, get_options, "Returns the effective option values as JSON.", "json.loads(texturetoolkit.get_options())");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_TextureToolkitPython::PyRestoreLast, texturetoolkit, restore_last, "Puts back the files handled by the last conversion.", "texturetoolkit.restore_last()");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_TextureToolkitPython::PyStatus, texturetoolkit, status, "Returns the job state as JSON.", "json.loads(texturetoolkit.status())");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_TextureToolkitPython::PyCancel, texturetoolkit, cancel, "Cancels the running job at the next safe point.", "texturetoolkit.cancel()");
REGISTER_PYTHON_COMMAND_WITH_EXAMPLE(Private_TextureToolkitPython::PyReport, texturetoolkit, report, "Writes the last scan or conversion report as CSV.", "texturetoolkit.report('D:/report.csv')");
// End of Code Modification - Texture Toolkit Python Commands
