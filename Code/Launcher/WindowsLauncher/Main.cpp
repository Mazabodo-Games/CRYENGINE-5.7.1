// Copyright 2012-2021 Crytek GmbH / Crytek Group. All rights reserved.

#include "StdAfx.h"
#include "resource.h"

// Insert your headers here
#include <CryCore/Platform/CryWindows.h>
#include <ShellAPI.h> // requires <windows.h>
// Code Modification - Launcher Project Picker: Win32 file dialog and the libraries used by the picker window.
#include <commdlg.h>
#pragma comment(lib, "comdlg32.lib")
#pragma comment(lib, "advapi32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "gdi32.lib")
// End of Code Modification - Launcher Project Picker

// We need shell api for Current Root Extraction.
#include "shlwapi.h"
#pragma comment(lib, "shlwapi.lib")

#include <CryCore/Platform/CryLibrary.h>

#include <CrySystem/SystemInitParams.h>
// Code Modification - Engine Project List: Identity shared with Sandbox.
#include <CrySystem/EngineProjectListId.h>
// End of Code Modification - Engine Project List
#include <CrySystem/IConsole.h>
#include <CrySystem/File/ICryPak.h>

#include <CryCore/Platform/platform_impl.inl>
#include <CryString/CryWinStringUtils.h>
#include <CryString/StringUtils.h>

// Code Modification - Launcher Project Picker: Containers and file reading for the remembered project list.
#include <algorithm>
#include <cstdio>
#include <string>
#include <vector>
// End of Code Modification - Launcher Project Picker

// Advise notebook graphics drivers to prefer discrete GPU when no explicit application profile exists
extern "C"
{
	// nVidia
	__declspec(dllexport) DWORD NvOptimusEnablement = 0x00000001;
	// AMD
	__declspec(dllexport) int AmdPowerXpressRequestHighPerformance = 1;
}

// Code Modification - Launcher Project Picker: Ported from the custom 5.5.2 WindowsLauncher. When the launcher starts
// without a project, show a small window listing remembered projects plus a Browse button for any .cryproject.
// Release (shipping) builds never choose a project at startup; without -project or sys_project they keep the stock engine error.
#if !defined(_RELEASE)
namespace
{
// Code Modification - Engine Project List: Shared key used before each engine copy had its own list; read once
// to import the old list when this engine copy has no key yet.
const wchar_t* kLauncherSharedProjectRegistryKey = L"Software\\CRYENGINE\\GameLauncher57";
// End of Code Modification - Engine Project List
const wchar_t* kLauncherProjectRegistryValue = L"RecentProjects";
const wchar_t* kLauncherProjectPickerClassName = L"CryGameLauncherProjectPicker";
const int kLauncherProjectListId = 100;
const int kLauncherBrowseProjectButtonId = 101;
const int kLauncherLaunchProjectButtonId = 102;
const int kLauncherCancelProjectButtonId = 103;
const int kLauncherRemoveProjectButtonId = 104;
const int kLauncherClearProjectsButtonId = 105;
const size_t kLauncherMaxRecentProjects = 8;
// bin/win_x64 sits two levels under the engine root; one extra level covers custom output folders.
const int kLauncherMaxParentSearch = 4;

struct SLauncherProjectPickerState
{
	std::vector<std::wstring>* pRecentProjects = nullptr;
	wchar_t*                   szSelectedProject = nullptr;
	bool                       bAccepted = false;
	bool                       bFinished = false;
	HWND                       hListBox = nullptr;
};

// Matches a whole command-line switch. The executable path is part of GetCommandLineA(), so a folder such as
// "my-project" must not count: the switch has to start the line or follow whitespace/a quote and end at a separator.
bool LauncherCommandLineHasSwitch(const char* szCommandLine, const char* szSwitch)
{
	if (szCommandLine == nullptr)
	{
		return false;
	}

	const size_t switchLength = strlen(szSwitch);
	for (const char* szFound = CryStringUtils::stristr(szCommandLine, szSwitch); szFound != nullptr; szFound = CryStringUtils::stristr(szFound + 1, szSwitch))
	{
		const char before = szFound == szCommandLine ? ' ' : szFound[-1];
		const char after = szFound[switchLength];
		const bool bStartsSwitch = before == ' ' || before == '\t' || before == '"';
		const bool bEndsSwitch = after == '\0' || after == '=' || after == ' ' || after == '\t' || after == '"';
		if (bStartsSwitch && bEndsSwitch)
		{
			return true;
		}
	}
	return false;
}

bool LauncherCommandLineHasProject(const char* szCommandLine)
{
	// "-project_picker" does not match because '_' is not a separator.
	return LauncherCommandLineHasSwitch(szCommandLine, "-project");
}

bool LauncherGetExecutableDirectory(wchar_t (&szDirectory)[MAX_PATH])
{
	return GetModuleFileNameW(nullptr, szDirectory, MAX_PATH) != 0 && PathRemoveFileSpecW(szDirectory);
}

// True when an uncommented "sys_project=<value>" line exists. The Project Packager writes this line into the
// packaged system.cfg (the descriptor itself lives in config.pak), so such builds must not show the picker.
bool LauncherConfigDefinesProject(const wchar_t* szConfigPath)
{
	FILE* pConfigFile = nullptr;
	if (_wfopen_s(&pConfigFile, szConfigPath, L"rb") != 0 || pConfigFile == nullptr)
	{
		return false;
	}

	bool bDefinesProject = false;
	char szLine[1024];
	while (!bDefinesProject && fgets(szLine, sizeof(szLine), pConfigFile) != nullptr)
	{
		const char* szText = szLine;
		while (*szText == ' ' || *szText == '\t')
		{
			++szText;
		}
		if (_strnicmp(szText, "sys_project", 11) != 0)
		{
			continue;
		}

		szText += 11;
		while (*szText == ' ' || *szText == '\t')
		{
			++szText;
		}
		if (*szText != '=')
		{
			continue;
		}

		++szText;
		while (*szText == ' ' || *szText == '\t' || *szText == '"')
		{
			++szText;
		}
		bDefinesProject = *szText != '\0' && *szText != '\r' && *szText != '\n' && *szText != '"';
	}

	fclose(pConfigFile);
	return bDefinesProject;
}

// Keeps the stock ways of starting without -project: sys_project in system.cfg (packaged games) and the
// default sys_project value "game.cryproject" found on disk next to the engine root.
bool LauncherHasImplicitProject()
{
	wchar_t szDirectory[MAX_PATH] = {};
	if (!LauncherGetExecutableDirectory(szDirectory))
	{
		return false;
	}

	for (int parentSearch = 0; parentSearch < kLauncherMaxParentSearch; ++parentSearch)
	{
		wchar_t szConfigPath[MAX_PATH] = {};
		wcscpy_s(szConfigPath, szDirectory);
		if (PathAppendW(szConfigPath, L"system.cfg") && PathFileExistsW(szConfigPath) && LauncherConfigDefinesProject(szConfigPath))
		{
			return true;
		}

		wchar_t szProjectPath[MAX_PATH] = {};
		wcscpy_s(szProjectPath, szDirectory);
		if (PathAppendW(szProjectPath, L"game.cryproject") && PathFileExistsW(szProjectPath))
		{
			return true;
		}

		if (!PathRemoveFileSpecW(szDirectory))
		{
			break;
		}
	}
	return false;
}

// Code Modification - Engine Project List: The key is named after the engine root (the folder holding
// cryengine.cryengine), computed exactly like Sandbox's list folder, so every engine copy remembers its own projects.
const wchar_t* LauncherGetProjectRegistryKey()
{
	static std::wstring registryKey;
	if (registryKey.empty())
	{
		std::string engineRootUtf8;
		wchar_t szDirectory[MAX_PATH] = {};
		if (LauncherGetExecutableDirectory(szDirectory))
		{
			for (;;)
			{
				wchar_t szMarker[MAX_PATH] = {};
				wcscpy_s(szMarker, szDirectory);
				if (PathAppendW(szMarker, L"cryengine.cryengine") && PathFileExistsW(szMarker))
				{
					const int length = WideCharToMultiByte(CP_UTF8, 0, szDirectory, -1, nullptr, 0, nullptr, nullptr);
					if (length > 1)
					{
						engineRootUtf8.resize(static_cast<size_t>(length - 1));
						WideCharToMultiByte(CP_UTF8, 0, szDirectory, -1, &engineRootUtf8[0], length, nullptr, nullptr);
					}
					break;
				}
				// Stops once the drive root has been checked; a launcher outside any engine copy still gets a stable key.
				if (!PathRemoveFileSpecW(szDirectory))
				{
					break;
				}
			}
		}

		const std::string id = GetEngineProjectListId(engineRootUtf8.c_str());
		registryKey = L"Software\\CRYENGINE\\GameLauncher_" + std::wstring(id.begin(), id.end());
	}
	return registryKey.c_str();
}
// End of Code Modification - Engine Project List

bool LauncherIsCryProjectFile(const wchar_t* szProjectPath)
{
	return szProjectPath != nullptr && szProjectPath[0] != L'\0' && PathFileExistsW(szProjectPath) && PathMatchSpecW(szProjectPath, L"*.cryproject");
}

void LauncherLoadRecentProjects(std::vector<std::wstring>& recentProjects)
{
	HKEY hKey = nullptr;
	// Code Modification - Engine Project List: Every save creates the engine-owned key, even when the list is cleared,
	// so the shared key is read only on the very first run to import the old list once.
	if (RegOpenKeyExW(HKEY_CURRENT_USER, LauncherGetProjectRegistryKey(), 0, KEY_READ, &hKey) != ERROR_SUCCESS
	    && RegOpenKeyExW(HKEY_CURRENT_USER, kLauncherSharedProjectRegistryKey, 0, KEY_READ, &hKey) != ERROR_SUCCESS)
	{
		return;
	}
	// End of Code Modification - Engine Project List

	DWORD valueType = 0;
	DWORD valueSize = 0;
	if (RegQueryValueExW(hKey, kLauncherProjectRegistryValue, nullptr, &valueType, nullptr, &valueSize) == ERROR_SUCCESS && valueType == REG_MULTI_SZ && valueSize > sizeof(wchar_t))
	{
		// Two extra terminators keep the walk safe even if the stored value was not double-null terminated.
		std::vector<wchar_t> buffer(valueSize / sizeof(wchar_t) + 2, L'\0');
		if (RegQueryValueExW(hKey, kLauncherProjectRegistryValue, nullptr, nullptr, reinterpret_cast<LPBYTE>(buffer.data()), &valueSize) == ERROR_SUCCESS)
		{
			const wchar_t* szProject = buffer.data();
			while (szProject[0] != L'\0')
			{
				// Projects that were moved or deleted drop out of the list automatically.
				if (LauncherIsCryProjectFile(szProject))
				{
					recentProjects.push_back(szProject);
				}

				szProject += wcslen(szProject) + 1;
			}
		}
	}

	RegCloseKey(hKey);
}

// Shared by remembering a launch and by the Remove/Clear buttons so the stored format stays in one place.
void LauncherSaveRecentProjects(const std::vector<std::wstring>& recentProjects)
{
	HKEY hKey = nullptr;
	if (RegCreateKeyExW(HKEY_CURRENT_USER, LauncherGetProjectRegistryKey(), 0, nullptr, 0, KEY_SET_VALUE, nullptr, &hKey, nullptr) != ERROR_SUCCESS)
	{
		return;
	}

	if (recentProjects.empty())
	{
		// An empty REG_MULTI_SZ is not well defined (single vs. double terminator), so drop the value instead.
		RegDeleteValueW(hKey, kLauncherProjectRegistryValue);
	}
	else
	{
		std::vector<wchar_t> multiString;
		for (const std::wstring& project : recentProjects)
		{
			multiString.insert(multiString.end(), project.begin(), project.end());
			multiString.push_back(L'\0');
		}
		multiString.push_back(L'\0');
		RegSetValueExW(hKey, kLauncherProjectRegistryValue, 0, REG_MULTI_SZ, reinterpret_cast<const BYTE*>(multiString.data()), static_cast<DWORD>(multiString.size() * sizeof(wchar_t)));
	}

	RegCloseKey(hKey);
}

void LauncherRememberProject(const wchar_t* szProjectPath)
{
	if (!LauncherIsCryProjectFile(szProjectPath))
	{
		return;
	}

	std::vector<std::wstring> recentProjects;
	recentProjects.emplace_back(szProjectPath);

	std::vector<std::wstring> oldRecentProjects;
	LauncherLoadRecentProjects(oldRecentProjects);
	for (const std::wstring& oldProject : oldRecentProjects)
	{
		if (_wcsicmp(oldProject.c_str(), szProjectPath) != 0 && recentProjects.size() < kLauncherMaxRecentProjects)
		{
			recentProjects.push_back(oldProject);
		}
	}

	LauncherSaveRecentProjects(recentProjects);
}

bool LauncherAskUserForProject(HWND hOwner, wchar_t (&szProjectPath)[MAX_PATH])
{
	OPENFILENAMEW openFileName = {};
	openFileName.lStructSize = sizeof(openFileName);
	openFileName.hwndOwner = hOwner;
	openFileName.lpstrFilter = L"CRYENGINE Project (*.cryproject)\0*.cryproject\0All Files (*.*)\0*.*\0";
	openFileName.lpstrFile = szProjectPath;
	openFileName.nMaxFile = MAX_PATH;
	openFileName.lpstrTitle = L"Select a CRYENGINE project for GameLauncher";
	// OFN_NOCHANGEDIR: the engine resolves its root from the working directory later on.
	openFileName.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
	openFileName.lpstrDefExt = L"cryproject";

	// Start Browse next to the most recent project, or at the engine root, instead of the shell default (Documents).
	// Static because the dialog only reads the pointer while GetOpenFileNameW runs on this thread.
	static wchar_t szInitialDirectory[MAX_PATH] = {};
	szInitialDirectory[0] = L'\0';
	std::vector<std::wstring> recentProjects;
	LauncherLoadRecentProjects(recentProjects);
	if (!recentProjects.empty())
	{
		wcscpy_s(szInitialDirectory, recentProjects.front().c_str());
		PathRemoveFileSpecW(szInitialDirectory);
	}
	else if (LauncherGetExecutableDirectory(szInitialDirectory))
	{
		// bin/win_x64 -> engine root.
		PathRemoveFileSpecW(szInitialDirectory);
		PathRemoveFileSpecW(szInitialDirectory);
	}
	if (szInitialDirectory[0] != L'\0')
	{
		openFileName.lpstrInitialDir = szInitialDirectory;
	}

	return GetOpenFileNameW(&openFileName) == TRUE;
}

void LauncherSetDefaultFont(HWND hWnd)
{
	SendMessageW(hWnd, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
}

void LauncherFinishProjectPicker(HWND hWnd, SLauncherProjectPickerState* pState, bool bAccepted)
{
	if (pState != nullptr)
	{
		pState->bAccepted = bAccepted;
		pState->bFinished = true;
	}

	DestroyWindow(hWnd);
}

bool LauncherAcceptSelectedRecentProject(HWND hWnd, SLauncherProjectPickerState* pState)
{
	if (pState == nullptr || pState->pRecentProjects == nullptr || pState->hListBox == nullptr)
	{
		return false;
	}

	const LRESULT selectedIndex = SendMessageW(pState->hListBox, LB_GETCURSEL, 0, 0);
	if (selectedIndex == LB_ERR || static_cast<size_t>(selectedIndex) >= pState->pRecentProjects->size())
	{
		MessageBoxW(hWnd, L"Select a project from the list or use Browse.", L"GameLauncher Project", MB_ICONINFORMATION);
		return false;
	}

	wcscpy_s(pState->szSelectedProject, MAX_PATH, (*pState->pRecentProjects)[static_cast<size_t>(selectedIndex)].c_str());
	LauncherFinishProjectPicker(hWnd, pState, true);
	return true;
}

// Buttons that act on a list entry are disabled while the list is empty, so they never fail silently;
// Browse... and Cancel stay available and the window remains open.
void LauncherUpdateProjectButtons(HWND hWnd, SLauncherProjectPickerState* pState)
{
	const BOOL bHasProjects = pState != nullptr && pState->pRecentProjects != nullptr && !pState->pRecentProjects->empty();
	EnableWindow(GetDlgItem(hWnd, kLauncherRemoveProjectButtonId), bHasProjects);
	EnableWindow(GetDlgItem(hWnd, kLauncherClearProjectsButtonId), bHasProjects);
	EnableWindow(GetDlgItem(hWnd, kLauncherLaunchProjectButtonId), bHasProjects);
}

void LauncherRemoveSelectedRecentProject(HWND hWnd, SLauncherProjectPickerState* pState)
{
	if (pState == nullptr || pState->pRecentProjects == nullptr || pState->hListBox == nullptr)
	{
		return;
	}

	const LRESULT selectedIndex = SendMessageW(pState->hListBox, LB_GETCURSEL, 0, 0);
	if (selectedIndex == LB_ERR || static_cast<size_t>(selectedIndex) >= pState->pRecentProjects->size())
	{
		return;
	}

	// The listbox is unsorted, so its indices match the vector and both can be erased at the same position.
	pState->pRecentProjects->erase(pState->pRecentProjects->begin() + selectedIndex);
	SendMessageW(pState->hListBox, LB_DELETESTRING, static_cast<WPARAM>(selectedIndex), 0);
	LauncherSaveRecentProjects(*pState->pRecentProjects);

	// Keep a selection on the nearest entry so repeated Remove clicks keep working without re-selecting.
	if (!pState->pRecentProjects->empty())
	{
		const size_t nextIndex = (std::min)(static_cast<size_t>(selectedIndex), pState->pRecentProjects->size() - 1);
		SendMessageW(pState->hListBox, LB_SETCURSEL, static_cast<WPARAM>(nextIndex), 0);
	}
	LauncherUpdateProjectButtons(hWnd, pState);
}

LRESULT CALLBACK LauncherProjectPickerWndProc(HWND hWnd, UINT message, WPARAM wParam, LPARAM lParam)
{
	SLauncherProjectPickerState* pState = reinterpret_cast<SLauncherProjectPickerState*>(GetWindowLongPtrW(hWnd, GWLP_USERDATA));

	switch (message)
	{
	case WM_CREATE:
		{
			pState = reinterpret_cast<SLauncherProjectPickerState*>(reinterpret_cast<CREATESTRUCTW*>(lParam)->lpCreateParams);
			SetWindowLongPtrW(hWnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(pState));

			HWND hText = CreateWindowW(L"STATIC", L"GameLauncher was started without a -project argument. Select a remembered project or browse for another .cryproject.", WS_CHILD | WS_VISIBLE, 12, 12, 556, 34, hWnd, nullptr, nullptr, nullptr);
			LauncherSetDefaultFont(hText);

			pState->hListBox = CreateWindowExW(WS_EX_CLIENTEDGE, L"LISTBOX", L"", WS_CHILD | WS_VISIBLE | WS_TABSTOP | WS_VSCROLL | WS_HSCROLL | LBS_NOTIFY, 12, 52, 556, 150, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kLauncherProjectListId)), nullptr, nullptr);
			LauncherSetDefaultFont(pState->hListBox);

			for (const std::wstring& projectPath : *pState->pRecentProjects)
			{
				SendMessageW(pState->hListBox, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(projectPath.c_str()));
			}
			// Long project paths would otherwise be cut off without a way to read them.
			SendMessageW(pState->hListBox, LB_SETHORIZONTALEXTENT, 1600, 0);
			if (!pState->pRecentProjects->empty())
			{
				SendMessageW(pState->hListBox, LB_SETCURSEL, 0, 0);
			}

			HWND hBrowse = CreateWindowW(L"BUTTON", L"Browse...", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 12, 214, 100, 28, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kLauncherBrowseProjectButtonId)), nullptr, nullptr);
			HWND hLaunch = CreateWindowW(L"BUTTON", L"Launch", WS_CHILD | WS_VISIBLE | WS_TABSTOP | BS_DEFPUSHBUTTON, 356, 214, 100, 28, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kLauncherLaunchProjectButtonId)), nullptr, nullptr);
			HWND hCancel = CreateWindowW(L"BUTTON", L"Cancel", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 468, 214, 100, 28, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kLauncherCancelProjectButtonId)), nullptr, nullptr);
			HWND hRemove = CreateWindowW(L"BUTTON", L"Remove", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 120, 214, 100, 28, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kLauncherRemoveProjectButtonId)), nullptr, nullptr);
			HWND hClear = CreateWindowW(L"BUTTON", L"Clear list", WS_CHILD | WS_VISIBLE | WS_TABSTOP, 228, 214, 100, 28, hWnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(kLauncherClearProjectsButtonId)), nullptr, nullptr);
			LauncherSetDefaultFont(hBrowse);
			LauncherSetDefaultFont(hRemove);
			LauncherSetDefaultFont(hClear);
			LauncherSetDefaultFont(hLaunch);
			LauncherSetDefaultFont(hCancel);
			LauncherUpdateProjectButtons(hWnd, pState);
			return 0;
		}
	case WM_COMMAND:
		{
			const int controlId = LOWORD(wParam);
			const int notification = HIWORD(wParam);

			if (controlId == kLauncherBrowseProjectButtonId)
			{
				wchar_t szProjectPath[MAX_PATH] = {};
				if (LauncherAskUserForProject(hWnd, szProjectPath))
				{
					wcscpy_s(pState->szSelectedProject, MAX_PATH, szProjectPath);
					LauncherFinishProjectPicker(hWnd, pState, true);
				}
				return 0;
			}
			// IsDialogMessageW maps Enter to IDOK and Escape to IDCANCEL.
			if (controlId == kLauncherLaunchProjectButtonId || controlId == IDOK)
			{
				LauncherAcceptSelectedRecentProject(hWnd, pState);
				return 0;
			}
			if (controlId == kLauncherCancelProjectButtonId || controlId == IDCANCEL)
			{
				LauncherFinishProjectPicker(hWnd, pState, false);
				return 0;
			}
			if (controlId == kLauncherRemoveProjectButtonId)
			{
				LauncherRemoveSelectedRecentProject(hWnd, pState);
				return 0;
			}
			if (controlId == kLauncherClearProjectsButtonId)
			{
				if (pState != nullptr && pState->pRecentProjects != nullptr && !pState->pRecentProjects->empty()
					&& MessageBoxW(hWnd, L"Remove all remembered projects from the list?", L"GameLauncher Project", MB_YESNO | MB_ICONQUESTION) == IDYES)
				{
					pState->pRecentProjects->clear();
					SendMessageW(pState->hListBox, LB_RESETCONTENT, 0, 0);
					LauncherSaveRecentProjects(*pState->pRecentProjects);
					LauncherUpdateProjectButtons(hWnd, pState);
				}
				return 0;
			}
			if (controlId == kLauncherProjectListId && notification == LBN_DBLCLK)
			{
				LauncherAcceptSelectedRecentProject(hWnd, pState);
				return 0;
			}
			break;
		}
	case WM_CLOSE:
		LauncherFinishProjectPicker(hWnd, pState, false);
		return 0;
	}

	return DefWindowProcW(hWnd, message, wParam, lParam);
}

bool LauncherChooseProject(wchar_t (&szProjectPath)[MAX_PATH])
{
	std::vector<std::wstring> recentProjects;
	LauncherLoadRecentProjects(recentProjects);
	// The picker window is shown even with an empty list so the launcher always presents the same entry point;
	// only Browse... opens the system file dialog.

	WNDCLASSW windowClass = {};
	windowClass.lpfnWndProc = LauncherProjectPickerWndProc;
	windowClass.hInstance = GetModuleHandleW(nullptr);
	windowClass.lpszClassName = kLauncherProjectPickerClassName;
	windowClass.hCursor = LoadCursor(nullptr, IDC_ARROW);
	windowClass.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
	windowClass.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(IDI_ICON));
	RegisterClassW(&windowClass);

	SLauncherProjectPickerState pickerState;
	pickerState.pRecentProjects = &recentProjects;
	pickerState.szSelectedProject = szProjectPath;

	const int windowWidth = 600;
	const int windowHeight = 300;
	const int screenX = (GetSystemMetrics(SM_CXSCREEN) - windowWidth) / 2;
	const int screenY = (GetSystemMetrics(SM_CYSCREEN) - windowHeight) / 2;

	HWND hWindow = CreateWindowExW(WS_EX_DLGMODALFRAME, kLauncherProjectPickerClassName, L"GameLauncher Project", WS_CAPTION | WS_SYSMENU, screenX, screenY, windowWidth, windowHeight, nullptr, nullptr, GetModuleHandleW(nullptr), &pickerState);
	if (hWindow == nullptr)
	{
		return LauncherAskUserForProject(nullptr, szProjectPath);
	}

	ShowWindow(hWindow, SW_SHOW);
	UpdateWindow(hWindow);
	SetForegroundWindow(hWindow);

	MSG message = {};
	while (!pickerState.bFinished && GetMessageW(&message, nullptr, 0, 0) > 0)
	{
		if (!IsDialogMessageW(hWindow, &message))
		{
			TranslateMessage(&message);
			DispatchMessageW(&message);
		}
	}

	UnregisterClassW(kLauncherProjectPickerClassName, GetModuleHandleW(nullptr));
	return pickerState.bAccepted;
}

// Windows paths cannot contain '"', so wrapping the UTF-8 path in quotes is enough for paths with spaces.
void LauncherAppendProjectToCommandLine(string& commandLine, const wchar_t* szProjectPath)
{
	commandLine.append(" -project \"");
	commandLine.append(CryStringUtils::WStrToUTF8(szProjectPath));
	commandLine.append("\"");
}
}
#endif // !defined(_RELEASE)
// End of Code Modification - Launcher Project Picker

int APIENTRY WinMain(HINSTANCE hInstance, HINSTANCE hPrevInstance, LPSTR lpCmdLine, int nCmdShow)
{
	SSystemInitParams startupParams;
	startupParams.sLogFileName = "Game.log";

	// Note: lpCmdLine does not contain the filename.
	string cmdLine = CryStringUtils::ANSIToUTF8(GetCommandLineA());
	// Code Modification - Launcher Project Picker: Without -project the stock 5.7 runtime fails with "Attempting to start
	// the engine without a project" (e.g. F5 from Visual Studio on the engine solution). Ask for a .cryproject instead.
	// An explicit -project is never touched, and packaged games (sys_project in system.cfg or game.cryproject on disk)
	// keep starting directly. -project_picker forces the window even in those cases.
	// Release (shipping) builds never choose a project at startup; without -project or sys_project they keep the stock engine error.
#if !defined(_RELEASE)
	if (!LauncherCommandLineHasProject(cmdLine.c_str())
		&& (LauncherCommandLineHasSwitch(cmdLine.c_str(), "-project_picker") || !LauncherHasImplicitProject()))
	{
		wchar_t szProjectPath[MAX_PATH] = {};
		if (!LauncherChooseProject(szProjectPath))
		{
			return EXIT_FAILURE;
		}

		LauncherRememberProject(szProjectPath);
		LauncherAppendProjectToCommandLine(cmdLine, szProjectPath);
	}
#endif
	// End of Code Modification - Launcher Project Picker
	cry_strcpy(startupParams.szSystemCmdLine, cmdLine.c_str());

	return CryInitializeEngine(startupParams) ? EXIT_SUCCESS : EXIT_FAILURE;
}
