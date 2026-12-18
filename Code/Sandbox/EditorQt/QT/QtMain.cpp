// Copyright 2014-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include <StdAfx.h>
#include <processenv.h>
#include "QMfcApp/qmfcapp.h"

#include "CryEdit.h"

//////////////////////////////////////////////////////////////////////////
#include <QWidget>
#include <QStyleFactory>
#include <QFile>
#include <QDir>
#include <QMainWindow>
#include <QLabel>
#include <QSettings>
#include <QFileSystemWatcher>
#include <QEvent>
#include <QMenuBar>
#include <QProxyStyle>
#include <QPropertyAnimation>
#include <QTimer>
//////////////////////////////////////////////////////////////////////////

#include "Util/BoostPythonHelpers.h"
#include "Serialization/PropertyTreeLegacy/PropertyTreeStyle.h"
#include "Serialization/PropertyTreeLegacy/PropertyTreeLegacy.h"
#include "QtMainFrame.h"
#include "SplashScreen.h"
#include "EditorStyleHelper.h"

#include "CryIcon.h"

#include "EditorStyleHelper.h"

#include "Controls/QuestionTimeoutDialog.h"
#include "SessionData.h"
#include "IEditorImpl.h"
#include "ProjectManagement/Utils.h"
#include <AssetSystem/AssetManager.h>

#include <CryCore/Platform/CryLibrary.h>
#include <CryString/CryPath.h>

static const char* styleSheetPath = "Editor/Styles/stylesheet.qss";

// Advise notebook graphics drivers to prefer discrete GPU when no explicit application profile exists
extern "C"
{
	// nVidia
	__declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;
	// AMD
	__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

extern CCryEditApp theApp;

CWinApp mfcApp;

static void QtLogToDebug(QtMsgType Type, const QMessageLogContext& Context, const QString& message)
{
	OutputDebugStringW(L"Qt: ");
	OutputDebugStringW(reinterpret_cast<const wchar_t*>(message.utf16()));
	OutputDebugStringW(L"\n");
}

void EnableXTDarkSkin()
{
	// Enable dark theme in XT Toolikit
	{
		XTPOffice2007Images()->SetHandle(PathUtil::Make(PathUtil::GetEnginePath(), "Editor\\Styles\\Office2007Black.dll").c_str());

		//CXTPPaintManager::SetCustomTheme(new CCrytekTheme());
		XTPSkinManager()->LoadSkin(PathUtil::Make(PathUtil::GetEnginePath(), "Editor\\Styles\\CryDark.cjstyles").c_str());
		// Apply skin, including metrics, coloring and frame
		XTPSkinManager()->SetApplyOptions(xtpSkinApplyMetrics | xtpSkinApplyColors | xtpSkinApplyMenus);

		// Apply skin to all new windows and threads
		XTPSkinManager()->SetAutoApplyNewWindows(TRUE);
		XTPSkinManager()->SetAutoApplyNewThreads(TRUE);

		// Apply skin to current thread and window
		XTPSkinManager()->EnableCurrentThread();
		//XTPSkinManager()->ApplyWindow(this->GetSafeHwnd());

		//bool test = XTPSkinManager()->IsColorFilterExists();
		// Redraw everything

		//m_bSkinLoaded = true;
	}
}

void LoadStyleSheet()
{
	QFile styleSheetFile(PathUtil::Make(PathUtil::GetEnginePath(), styleSheetPath).c_str());

	if (styleSheetFile.open(QFile::ReadOnly))
	{
		qApp->setStyleSheet(styleSheetFile.readAll());
		qApp->setPalette(GetStyleHelper()->palette());
	}
}

void UpdateStyleSheet(const QString& path)
{
	if (path != PathUtil::Make(PathUtil::GetEnginePath(), styleSheetPath).c_str())
		return;

	LoadStyleSheet();
}

void SetVisualStyle()
{
	//On windows, available styles (QStyleFactory::keys()) are :
	/*
	   Windows
	   WindowsXP
	   WindowsVista
	   Fusion
	 */

	class CIconProxyStyle : public QProxyStyle
	{
	public:
		CIconProxyStyle(QStyle* pStyle)
			: QProxyStyle(pStyle)
		{

		}

	public:
		QIcon standardIcon(StandardPixmap standardIcon, const QStyleOption* pOption = nullptr, const QWidget* pWidget = nullptr) const override
		{
			// check the standardIcon parameter for the icon type 
			if (standardIcon == QStyle::SP_ToolBarHorizontalExtensionButton)
			{
				return CryIcon("icons:common/general_dropdown_arrow.ico");
			}
			else if (standardIcon == QStyle::SP_ToolBarVerticalExtensionButton)
			{
				return CryIcon("icons:common/general_dropdown_arrow.ico");
			}
			return QProxyStyle::standardIcon(standardIcon, pOption, pWidget);
		}
	};

	CIconProxyStyle* pStyle = new CIconProxyStyle(QStyleFactory::create("Fusion"));
	qApp->setStyle(pStyle);

	LoadStyleSheet();

	PropertyTreeStyle treeStyle;
	treeStyle.packCheckboxes = false;
	treeStyle.horizontalLines = false;
	treeStyle.firstLevelIndent = 0.6f;
	treeStyle.scrollbarIndent = 0.0f;
	treeStyle.propertySplitter = true;
	treeStyle.doNotIndentSecondLevel = true;
	treeStyle.sliderSaturation = -1.85f;
	treeStyle.alignLabelsToRight = false;
	treeStyle.selectionRectangle = false;
	treeStyle.showSliderCursor = false;
	treeStyle.groupRectangle = true;

	PropertyTreeLegacy::setDefaultTreeStyle(treeStyle);

	EnableXTDarkSkin();

	CryIcon::SetDefaultTint(QIcon::Normal, GetStyleHelper()->iconTint());
	CryIcon::SetDefaultTint(QIcon::Disabled, GetStyleHelper()->disabledIconTint());
	CryIcon::SetDefaultTint(QIcon::Active, GetStyleHelper()->activeIconTint());
	CryIcon::SetDefaultTint(QIcon::Selected, GetStyleHelper()->iconTint());
}

class CWaitingForDebuggerDialog : public CQuestionTimeoutDialog
{
public:
	CWaitingForDebuggerDialog()
	{
		setWindowIcon(CryIcon("icons:editor_icon.ico"));
		SetupWarning(QObject::tr("Waiting for debugger"), QCoreApplication::applicationName());
	}
};

// Code Modification - Sandbox Background Launch: Keep non-modal tool windows behind the user's active application.
class CBackgroundStartupActivation
{
public:
	explicit CBackgroundStartupActivation(bool bEnabled)
	{
		if (bEnabled)
		{
			m_startupHook = SetWindowsHookExW(WH_CBT, FilterStartupActivation, nullptr, GetCurrentThreadId());
			// Code Modification - Sandbox Startup User Activation: A click on an editor window while it loads is the user asking for it.
			m_mouseHook = SetWindowsHookExW(WH_MOUSE, WatchStartupClicks, nullptr, GetCurrentThreadId());
			s_pInstance = this;
			// End of Code Modification - Sandbox Startup User Activation
		}
	}

	~CBackgroundStartupActivation()
	{
		FinishStartup();
	}

	void FinishStartup()
	{
		if (m_startupHook)
		{
			UnhookWindowsHookEx(m_startupHook);
			m_startupHook = nullptr;
		}
		// Code Modification - Sandbox Startup User Activation
		if (m_mouseHook)
		{
			UnhookWindowsHookEx(m_mouseHook);
			m_mouseHook = nullptr;
		}
		if (s_pInstance == this)
			s_pInstance = nullptr;
		// End of Code Modification - Sandbox Startup User Activation
	}

	// Code Modification - Sandbox Startup User Activation: Called once, on the GUI thread, when the user brings the editor forward
	// while it is still loading; main() ends the startup protection there and activates the main window. Returns false when there is
	// no main window yet, so a later click can try again.
	std::function<bool()> onUserActivation;
	// End of Code Modification - Sandbox Startup User Activation

private:
	// Code Modification - Sandbox Startup User Activation: The protection rejected every activation that was not a click inside the
	// window, and the main window refused clicks as well (WS_EX_NOACTIVATE), so the taskbar button, its thumbnail and Alt+Tab could
	// not bring the loading editor forward. A request is the user's when the user has just given input to the shell's switcher
	// (taskbar, thumbnail, Alt+Tab) or to the editor itself; activation the editor requests by itself still never steals the focus.
	static bool IsShellSwitcherWindow(HWND hwnd)
	{
		wchar_t className[64] = {};
		if (!hwnd || !::GetClassNameW(::GetAncestor(hwnd, GA_ROOT), className, CRY_ARRAY_COUNT(className)))
			return false;
		static const wchar_t* const shellSwitchers[] = { L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd", L"TaskListThumbnailWnd",
			L"XamlExplorerHostIslandWindow", L"MultitaskingViewFrame", L"ForegroundStaging", L"TaskSwitcherWnd",
			L"Windows.UI.Core.CoreWindow", L"Windows.UI.Input.InputSite.WindowClass" };
		for (const wchar_t* pSwitcher : shellSwitchers)
		{
			if (wcscmp(className, pSwitcher) == 0)
				return true;
		}
		return false;
	}

	static bool IsShellSwitchInProgress()
	{
		// Only after the user's own input: activation the editor asks for by itself while the user works elsewhere is refused.
		// Generous, because level loading can keep the editor away from its message loop for many seconds after the click; the
		// checks below still require the switcher, the editor or the switching keys to be where the user is.
		LASTINPUTINFO input = { sizeof(LASTINPUTINFO) };
		if (!::GetLastInputInfo(&input) || ::GetTickCount() - input.dwTime > 20000)
			return false;
		// Alt+Tab and Win+number switch with the keyboard.
		if ((::GetAsyncKeyState(VK_MENU) & 0x8000) || (::GetAsyncKeyState(VK_LWIN) & 0x8000) || (::GetAsyncKeyState(VK_RWIN) & 0x8000))
			return true;
		// By the time the editor's thread hears of the switch, the shell may already have handed the foreground over, so the
		// window under the cursor (the taskbar button, its thumbnail, or the editor itself) is checked as well as the foreground.
		if (IsShellSwitcherWindow(::GetForegroundWindow()))
			return true;
		POINT cursor;
		if (!::GetCursorPos(&cursor))
			return false;
		const HWND underCursor = ::WindowFromPoint(cursor);
		if (IsShellSwitcherWindow(underCursor))
			return true;
		DWORD processId = 0;
		::GetWindowThreadProcessId(::GetAncestor(underCursor, GA_ROOT), &processId);
		return underCursor && processId == ::GetCurrentProcessId();
	}

	// One line per activation request during startup, so a switch the editor refused can be traced in Editor.log.
	static void LogStartupActivation(HWND target, bool bAllowed)
	{
		if (!gEnv || !gEnv->pLog)
			return;
		LASTINPUTINFO input = { sizeof(LASTINPUTINFO) };
		::GetLastInputInfo(&input);
		POINT cursor = {};
		::GetCursorPos(&cursor);
		const HWND foreground = ::GetForegroundWindow();
		const HWND underCursor = ::WindowFromPoint(cursor);
		char foregroundClass[64] = {}, cursorClass[64] = {};
		::GetClassNameA(::GetAncestor(foreground, GA_ROOT), foregroundClass, CRY_ARRAY_COUNT(foregroundClass));
		::GetClassNameA(::GetAncestor(underCursor, GA_ROOT), cursorClass, CRY_ARRAY_COUNT(cursorClass));
		DWORD foregroundProcess = 0;
		::GetWindowThreadProcessId(foreground, &foregroundProcess);
		CryLogAlways("Sandbox startup activation %s: target=%p input age=%u ms foreground=%s%s cursor=%s alt=%d",
			bAllowed ? "allowed" : "refused", target, ::GetTickCount() - input.dwTime, foregroundClass,
			foregroundProcess == ::GetCurrentProcessId() ? " (editor)" : "", cursorClass, (::GetAsyncKeyState(VK_MENU) & 0x8000) ? 1 : 0);
	}

	static void RequestUserActivation()
	{
		if (!s_pInstance || !s_pInstance->onUserActivation || s_pInstance->m_userActivationQueued)
			return;
		s_pInstance->m_userActivationQueued = true;
		// Queued: the hooks run inside Windows' activation and input processing, where changing styles and hooks is unsafe.
		QTimer::singleShot(0, qApp, []()
		{
			if (s_pInstance && s_pInstance->onUserActivation && !s_pInstance->onUserActivation())
				s_pInstance->m_userActivationQueued = false;
		});
	}

	static LRESULT CALLBACK WatchStartupClicks(int code, WPARAM wParam, LPARAM lParam)
	{
		if (code == HC_ACTION)
		{
			switch (wParam)
			{
			case WM_LBUTTONDOWN: case WM_RBUTTONDOWN: case WM_MBUTTONDOWN:
			case WM_NCLBUTTONDOWN: case WM_NCRBUTTONDOWN: case WM_NCMBUTTONDOWN:
				RequestUserActivation();
				break;
			}
		}
		return CallNextHookEx(nullptr, code, wParam, lParam);
	}
	// End of Code Modification - Sandbox Startup User Activation

	static LRESULT CALLBACK FilterStartupActivation(int code, WPARAM wParam, LPARAM lParam)
	{
		// MFC and native renderer windows can activate without emitting a QWidget show event.
		// Code Modification - Sandbox Startup Focus: Reject programmatic activation while the startup hook is installed.
		if (code == HCBT_ACTIVATE && lParam && !reinterpret_cast<const CBTACTIVATESTRUCT*>(lParam)->fMouse)
		{
			// Code Modification - Sandbox Startup User Activation: Let the taskbar, its thumbnails and Alt+Tab through.
			const bool bUserSwitch = IsShellSwitchInProgress();
			LogStartupActivation(reinterpret_cast<HWND>(wParam), bUserSwitch);
			if (bUserSwitch)
			{
				RequestUserActivation();
				return CallNextHookEx(nullptr, code, wParam, lParam);
			}
			// End of Code Modification - Sandbox Startup User Activation
			return 1;
		}
		// End of Code Modification - Sandbox Startup Focus
		return CallNextHookEx(nullptr, code, wParam, lParam);
	}

	HHOOK m_startupHook = nullptr;
	// Code Modification - Sandbox Startup User Activation
	HHOOK m_mouseHook = nullptr;
	bool  m_userActivationQueued = false;
	static CBackgroundStartupActivation* s_pInstance;
	// End of Code Modification - Sandbox Startup User Activation
};
// Code Modification - Sandbox Startup User Activation
CBackgroundStartupActivation* CBackgroundStartupActivation::s_pInstance = nullptr;
// End of Code Modification - Sandbox Startup User Activation

class CBackgroundWindowFilter final : public QObject
{
	bool eventFilter(QObject* pObject, QEvent* pEvent) override
	{
		if (pEvent->type() == QEvent::Show && QApplication::applicationState() != Qt::ApplicationActive)
		{
			QWidget* const pWindow = qobject_cast<QWidget*>(pObject);
			// Code Modification - Sandbox Startup Focus: Level-loading progress dialogs also stay behind the foreground app.
			if (pWindow && pWindow->isWindow() && (!pWindow->isModal() || qApp->property("crySandboxStartupPending").toBool()))
			{
				pWindow->setAttribute(Qt::WA_ShowWithoutActivating);
				// Code Modification - Sandbox Startup Focus: Lower the window after its native show completes.
				QTimer::singleShot(0, pWindow, [pWindow]()
				{
					if (pWindow->isVisible() && QApplication::applicationState() != Qt::ApplicationActive)
						pWindow->lower();
				});
			}
		}
		return false;
	}

};
// End of Code Modification - Sandbox Background Launch

int main(int argc, char* argv[])
{
#ifdef _DEBUG
	_CrtSetReportMode(_CRT_ASSERT, _CRTDBG_MODE_DEBUG);
#endif

	QCoreApplication::setOrganizationName("Crytek");
	QCoreApplication::setOrganizationDomain("crytek.com");
	QCoreApplication::setApplicationName("CRYENGINE");//Not using Sandbox as this will be the name of the folder in AppData
	QSettings::setDefaultFormat(QSettings::IniFormat);

	// initialize MFC
	if (!AfxWinInit(CryGetCurrentModule(), NULL, GetCommandLineA(), 0))
	{
		return 1;
	}

	bool bDevMode = false;
	bool bBackgroundLaunch = false;
	int waitForSeconds = 0; // Time in seconds that editor waits on startup.
	// Qt initialization
	{
		QStringList arglist;
		arglist.reserve(argc);
		for (int i = 0; i < argc; i++)
			arglist.append(QString::fromLocal8Bit(argv[i]));

		// Code Modification - Sandbox Background Launch: Opt in so interactive launches retain their normal focus behavior.
		bBackgroundLaunch = arglist.contains("-background", Qt::CaseInsensitive);

		//Handles sleeping at the beginning of execution to wait for debugger, parameter is integer in seconds
		int waitIndex = arglist.indexOf("-waitfordebugger");
		if (waitIndex >= 0 && arglist.size() > ++waitIndex)
		{
			waitForSeconds = max(0, arglist[waitIndex].toInt());
		}

		int dpiIndex = arglist.indexOf("-nodpiscaling");
		if (dpiIndex == -1)
		{
			QMfcApp::setAttribute(Qt::AA_EnableHighDpiScaling);
		}

		// Force Qt to not create native widgets for children of native windows. If not set, every descendant of every window
		// will receive a window handle. Not setting this flag breaks resizing functionality of windows and has performance 
		// implications
		qApp->setAttribute(Qt::AA_DontCreateNativeWidgetSiblings);
	}

	QDir::setSearchPaths("icons", QStringList(":/icons"));

	QMfcApp::mfc_argc = argc;
	QMfcApp::mfc_argv = argv;
	QMfcApp qMfcApp(&mfcApp, QMfcApp::mfc_argc, QMfcApp::mfc_argv);
	// Code Modification - Sandbox Startup Options: Read the persisted policies before creating any editor windows.
	const bool fadeOnStartup = !bBackgroundLaunch && GetSandboxStartupCVar("ed_startupFade") != 0;
	const bool protectStartupFocus = bBackgroundLaunch || GetSandboxStartupCVar("ed_startupPreventFocusSteal") != 0;
	CBackgroundStartupActivation backgroundStartupActivation(protectStartupFocus);
	CBackgroundWindowFilter backgroundWindowFilter;
	qMfcApp.setProperty("crySandboxBackgroundLaunch", bBackgroundLaunch);
	qMfcApp.setProperty("crySandboxFadeOnStartup", fadeOnStartup);
	qMfcApp.setProperty("crySandboxProtectStartupFocus", protectStartupFocus);
	qMfcApp.setProperty("crySandboxStartupPending", true);
	if (protectStartupFocus)
		qMfcApp.installEventFilter(&backgroundWindowFilter);
	// End of Code Modification - Sandbox Startup Options
	// Code Modification - Sandbox Startup User Activation: When the user clicks the loading editor, its taskbar button, its thumbnail
	// or picks it with Alt+Tab, drop the startup protection at once and bring the editor forward: the main window, or the splash
	// while the main window does not exist yet. Clearing the property lets the main window, created later, open activatable.
	backgroundStartupActivation.onUserActivation = [&]() -> bool
	{
		QWidget* pMainWindow = nullptr;
		QWidget* pSplash = nullptr;
		for (QWidget* pWidget : QApplication::topLevelWidgets())
		{
			if (pWidget->objectName() == "mainWindow")
				pMainWindow = pWidget;
			else if (pWidget->isVisible() && pWidget->inherits("QSplashScreen"))
				pSplash = pWidget;
		}
		if (bBackgroundLaunch)
			return false;
		if (!pMainWindow)
		{
			if (!pSplash)
				return false;
			qMfcApp.setProperty("crySandboxProtectStartupFocus", false);
			backgroundStartupActivation.FinishStartup();
			qMfcApp.removeEventFilter(&backgroundWindowFilter);
			const HWND splashHwnd = reinterpret_cast<HWND>(pSplash->winId());
			::SetWindowLongPtrW(splashHwnd, GWL_EXSTYLE, ::GetWindowLongPtrW(splashHwnd, GWL_EXSTYLE) & ~WS_EX_NOACTIVATE);
			::SetWindowPos(splashHwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
			::SetForegroundWindow(splashHwnd);
			CryLogAlways("Sandbox startup activation: splash brought forward");
			return true;
		}
		qMfcApp.setProperty("crySandboxProtectStartupFocus", false);
		backgroundStartupActivation.FinishStartup();
		qMfcApp.removeEventFilter(&backgroundWindowFilter);
		const HWND hwnd = reinterpret_cast<HWND>(pMainWindow->winId());
		::SetWindowLongPtrW(hwnd, GWL_EXSTYLE, ::GetWindowLongPtrW(hwnd, GWL_EXSTYLE) & ~WS_EX_NOACTIVATE);
		pMainWindow->setAttribute(Qt::WA_ShowWithoutActivating, false);
		pMainWindow->raise();
		pMainWindow->activateWindow();
		const BOOL bForeground = ::SetForegroundWindow(hwnd);
		CryLogAlways("Sandbox startup activation: main window brought forward (foreground %s)", bForeground ? "granted" : "refused");
		return true;
	};
	// End of Code Modification - Sandbox Startup User Activation

	// Make sure to load stylesheets before creating the mainframe. If not, any Qt widgets created before the mainframe
	// might be created with erroneous style
	SetVisualStyle();

	if (waitForSeconds > 0)
	{
		CWaitingForDebuggerDialog timeoutDialog;
		timeoutDialog.Execute(waitForSeconds);
	}

	QPixmap pixmap(":/splash.png");
	SplashScreen splash(pixmap);
	// Code Modification - Sandbox Startup Focus: The progress splash is informational and never accepts focus.
	if (protectStartupFocus)
	{
		splash.setWindowFlag(Qt::WindowDoesNotAcceptFocus);
		splash.setAttribute(Qt::WA_ShowWithoutActivating);
	}
	// Code Modification - Sandbox Background Launch: The loading splash is unnecessary for scripted sessions.
	if (!bBackgroundLaunch)
		splash.show();
	qApp->processEvents();

	qInstallMessageHandler(QtLogToDebug);

	// MFC initialization
	mfcApp.InitApplication();
	mfcApp.InitInstance();

	if (!theApp.InitInstance())
	{
		theApp.ExitInstance();
		AfxWinTerm();
		return 0;
	}

	CRY_PROFILE_SECTION(PROFILE_LOADING_ONLY, "Sanbox::main() after initting app instance");

	WriteSessionData();

	CEditorMainFrame* mainFrame = new CEditorMainFrame(nullptr);

	// We must to [re]load style sheet after creating the main form to display the logo on the title bar.
	// Please see: #1350577. !XB (EditorQt) Restore logo by creating main frame before loading stylesheet.
	{
		CRY_PROFILE_SECTION(PROFILE_LOADING_ONLY, "SetVisualStyle()");
		SetVisualStyle();
	}

	QFileSystemWatcher* watcher = new QFileSystemWatcher();
	if (!watcher->addPath(PathUtil::Make(PathUtil::GetEnginePath(), styleSheetPath).c_str()))
	{
		delete watcher;
		watcher = nullptr;
		CryWarning(VALIDATOR_MODULE_EDITOR, VALIDATOR_ERROR, "Failed to add qss stylesheet to watcher");
	}
	else
	{
		QObject::connect(watcher, &QFileSystemWatcher::fileChanged, UpdateStyleSheet);
	}

	GetIEditorImpl()->EnableDevMode(bDevMode);

	mainFrame->PostLoad();

	theApp.PostInit();
	// Code Modification - Sandbox Startup Transition: Reveal the main window after the asset scan and restored level are ready.
	QTimer startupReady;
	QObject::connect(&startupReady, &QTimer::timeout, mainFrame, [&]()
	{
		const auto* assets = CAssetManager::GetInstance();
		if (assets && assets->IsScanning())
		{
			// Finalize background tasks even when the editor did not take focus.
			theApp.ForceNextIdleProcessing();
			return;
		}
		if (qMfcApp.property("crySandboxRestoringLevel").toBool())
			return;

		startupReady.stop();
		splash.close();

		// Code Modification - Sandbox Startup Options: Let native activation messages settle through the window transition.
		auto* window = mainFrame->window();
		const auto finishStartup = [&, window]()
		{
			qMfcApp.setProperty("crySandboxStartupPending", false);
			if (protectStartupFocus && !bBackgroundLaunch)
			{
				const HWND hwnd = reinterpret_cast<HWND>(window->winId());
				const LONG_PTR style = ::GetWindowLongPtrW(hwnd, GWL_EXSTYLE);
				::SetWindowLongPtrW(hwnd, GWL_EXSTYLE, style & ~WS_EX_NOACTIVATE);
				qMfcApp.removeEventFilter(&backgroundWindowFilter);
			}
			backgroundStartupActivation.FinishStartup();
		};

		if (fadeOnStartup)
		{
			auto* fade = new QPropertyAnimation(window, "windowOpacity", window);
			// Code Modification - Sandbox Startup Transition: Give the main window a gradual reveal after loading.
			fade->setDuration(2500);
			fade->setStartValue(0.0);
			fade->setEndValue(1.0);
			fade->setEasingCurve(QEasingCurve::OutCubic);
			QObject::connect(fade, &QPropertyAnimation::finished, window, finishStartup);
			fade->start(QAbstractAnimation::DeleteWhenStopped);
		}
		else
		{
			QTimer::singleShot(0, window, finishStartup);
		}
		// End of Code Modification - Sandbox Startup Options
	});
	startupReady.start(40);
	// End of Code Modification - Sandbox Startup Transition

	QMfcApp::run(&mfcApp);

	theApp.ExitInstance();

	if (watcher)
		delete watcher;

	if (CEditorMainFrame::m_pInstance)
		delete mainFrame;

	AfxWinTerm();

	return 0;
}
