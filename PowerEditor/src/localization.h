// This file is part of Notepad++ project
// Copyright (C)2021 Don HO <don.h@free.fr>

// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// at your option any later version.
//
// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
// GNU General Public License for more details.
//
// You should have received a copy of the GNU General Public License
// along with this program.  If not, see <https://www.gnu.org/licenses/>.


#pragma once

#include <windows.h>

#include <map>
#include <string>
#include <vector>

#include "NppXml.h"

#ifndef _WIN32
// Linux port: <windows.h> above resolves to the build seam
// (platform/compat/windows.h -> platform/npp_compat.h), which supplies the
// HWND/HMENU/MENUITEMINFO types the signatures below use but deliberately does
// not define the Win32 code-page constant. The Windows SDK value of CP_UTF8 is
// 65001; keep in sync when the seam starts to define it. The guarded #define
// follows the Utf8_16.h precedent for values the seam intentionally omits.
#ifndef CP_UTF8
#define CP_UTF8 65001
#endif

// KNOWN LIMIT: Common.h (which declares string2wstring/wstring2string in the
// Windows build) is not includable under the seam yet -- it needs CP_UTF8,
// COINIT_*/RPC_E_CHANGED_MODE and calls the marked CoInitializeEx/CoUninitialize.
// The two declarations below are copied from MISC/Common/Common.h:47-48 with the
// same spellings and default value, so this module compiles on its own. They are
// declarations only: the definitions stay in Common.cpp (their portable branches,
// commit 86c654829), so a future Linux link that includes Common.h too gains no
// duplicate symbols. Once Common.h becomes includable on Linux, drop this block
// in favour of including it.
std::wstring string2wstring(const std::string& rString, UINT codepage = CP_UTF8);
std::string wstring2string(const std::wstring& rwString, UINT codepage = CP_UTF8);
#endif

class FindReplaceDlg;
class PreferenceDlg;
class ShortcutMapper;
class UserDefineDialog;
class PluginsAdminDlg;

class MenuPosition
{
public:
	constexpr MenuPosition(int x, int y, int z, const char* id) noexcept
		: _x(x), _y(y), _z(z), _id(id)
	{}

	int _x = -1; // menu
	int _y = -1; // sub-menu
	int _z = -1; // sub-sub-menu

	static const MenuPosition& getMenuPosition(const char* id);

private:
	const char* _id = nullptr; // a unique string defined in localization XML file
};


class NativeLangSpeaker
{
public:
	void init(NppXml::Document nativeLangDocRoot, bool loadIfEnglish = false);
	void changeConfigLang(HWND hDlg) const;
	void changeLangTabContextMenu(HMENU hCM) const;
	void getAlternativeNameFromTabContextMenu(std::wstring& output, int cmdID, bool isAlternative, const std::wstring& defaultValue) const;
	static NppXml::Element searchDlgNode(NppXml::Element node, const char* dlgTagName);
	bool changeDlgLang(HWND hDlg, const char* dlgTagName, char* titleOut = nullptr, size_t titleOutMaxSize = 0, const char* titleOutTag = nullptr) const;
	void changeLangTabDropContextMenu(HMENU hCM) const;
	void changeLangTrayIconContexMenu(HMENU hCM) const;
	std::wstring getSubMenuEntryName(const char* nodeName) const;
	std::wstring getNativeLangMenuString(int itemID, const std::wstring& inCaseOfFailureStr = L"", bool removeMarkAnd = false) const;
	std::wstring getShortcutNameString(int itemID) const;

	void changeMenuLang(HMENU menuHandle) const;
	static void changeStyleCtrlsLang(HWND hDlg, int* idArray, const char** translatedText);
	void changeUserDefineLang(UserDefineDialog* userDefineDlg) const;
	void changeUserDefineLangPopupDlg(HWND hDlg) const;
	void changeFindReplaceDlgLang(FindReplaceDlg& findReplaceDlg);
	void changePreferenceDlgLang(PreferenceDlg& preference) const;
	void changePluginsAdminDlgLang(PluginsAdminDlg& pluginsAdminDlg);

	bool getDoSaveOrNotStrings(std::wstring& title, std::wstring& msg) const;

	bool isRTL() const {
		return _isRTL;
	}

	bool isEditZoneRTL() const {
		return _isEditZoneRTL;
	}

	const char* getFileName() const {
		return _fileName;
	}

	const NppXml::Element& getNativeLang() const {
		return _nativeLang;
	}

	static int getLangEncoding() {
		return _nativeLangEncoding;
	}

	bool getMsgBoxLang(const char* msgBoxTagName, std::wstring& title, std::wstring& message) const;
	std::wstring getShortcutMapperLangStr(const char *nodeName, const wchar_t* defaultStr) const;
	std::wstring getProjectPanelLangMenuStr(const char* nodeName, int cmdID, const wchar_t* defaultStr) const;
	std::wstring getDlgLangMenuStr(const char* firstLevelNodeName, const char* secondLevelNodeName, int cmdID, const wchar_t *defaultStr) const;
	std::wstring getCmdLangStr(const std::vector<const char*>& nodeNames, int cmdID, const wchar_t* defaultStr) const;
	std::wstring getAttrNameStr(const wchar_t* defaultStr, const char* nodeL1Name, const char* nodeL2Name, const char* nodeL3Name = "name") const;
	static std::wstring getAttrNameByIdStr(const wchar_t* defaultStr, NppXml::Element targetNode, const char* nodeL1Value, const char* nodeL1Name = "id", const char* nodeL2Name = "name");
	std::string getLocalizedStrFromID(const char* strID, const std::string& defaultString) const;
	std::wstring getLocalizedStrFromID(const char* strID, const std::wstring& defaultString) const;
	void getMainMenuEntryName(std::wstring& dest, HMENU hMenu, const char* menuId, const wchar_t* defaultDest);

	void resetShortcutMenuNameMap() {
		_shortcutMenuEntryNameMap.clear();
	}

	int messageBox(const char* msgBoxTagName, HWND hWnd, const wchar_t* defaultMessage, const wchar_t* defaultTitle, int msgBoxType, int intInfo = 0, const wchar_t* strInfo = nullptr) const;
private:
	NppXml::Element _nativeLang{};
	static constexpr int _nativeLangEncoding = CP_UTF8; // all Notepad++ xml files should be UTF8
	bool _isRTL = false; // for Notepad++ GUI
	bool _isEditZoneRTL = false; // for Scintilla
	const char* _fileName = nullptr;
	std::map<std::string, std::wstring> _shortcutMenuEntryNameMap;

	static void resizeCheckboxRadioBtn(HWND hWnd);
};
