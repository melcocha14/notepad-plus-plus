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


#include "localization.h"

#ifdef _WIN32
#include <windows.h>
#endif

#include <cstring>
#include <cwchar>
#include <memory>
#include <string>
#include <vector>

// Linux port: the headers wrapped in #ifdef _WIN32 below are the Windows
// GUI/config headers this translation unit used to pull in for the dialog- and
// menu-localization functions. Under the seam they are not compilable (they
// drag in WinControls, NppConstants.h's WM_USER, the marked CoInitializeEx in
// Common.h, NppParameters, ...). What the portable functions need is provided
// by localization.h's Linux block (string2wstring/wstring2string, CP_UTF8) and
// by the seam itself; see the individual #ifdef _WIN32 bodies and their #else
// Linux branches below.
#ifdef _WIN32
#include "Common.h"
#include "FindReplaceDlg.h"
#include "NppDarkMode.h"
#endif
#include "NppXml.h"
#ifdef _WIN32
#include "Parameters.h"
#include "UserDefineDialog.h"
#endif
// Portable: plain #define tables, no Windows SDK dependency.
#include "UserDefineResource.h"
#ifdef _WIN32
#include "Window.h"
#endif
#include "menuCmdID.h"
#ifdef _WIN32
#include "pluginsAdmin.h"
#include "preferenceDlg.h"
#endif
#include "resource.h"

#ifndef _WIN32
// ---------------------------------------------------------------------------
// Linux port: seam completion for the localization module.
//
// What is portable and what is not:
//   * Everything that only walks the native-lang XML (NppXml/pugixml) and
//     converts the result to std::wstring compiles and works on Linux:
//     init(), getSubMenuEntryName(), getNativeLangMenuString(),
//     getShortcutNameString(), both getLocalizedStrFromID() overloads,
//     getShortcutMapperLangStr(), searchDlgNode(), getDoSaveOrNotStrings(),
//     getMsgBoxLang(), getDlgLangMenuStr(), getCmdLangStr(),
//     getProjectPanelLangMenuStr(), getAttrNameStr(), getAttrNameByIdStr(),
//     getAlternativeNameFromTabContextMenu(), and the title-extraction part
//     of changeDlgLang(). That is the data the module owns; it is pinned by
//     port/tests/t_localization.cpp.
//   * Everything that touches a Win32 menu/dialog control (GetMenuString,
//     ModifyMenu, SetMenuItemInfo, GetSubMenu, GetMenuItemID, GetDlgItem,
//     SetWindowText, SendMessage with CB_*, GetClassNameW, GetWindowLongPtrW)
//     has no Linux replacement yet because no menu/dialog widget exists: the
//     Windows bodies stay byte-identical inside #ifdef _WIN32 and their Linux
//     branches are documented no-ops -- or, where an out-parameter or a
//     return value has a portable meaning, they do only the XML-observable
//     part. Nothing is invented: no fake menu text, no fake dialog text, no
//     fake message box.
//   * NppParameters/NppDarkMode and the dialog classes (FindReplaceDlg,
//     PreferenceDlg, PluginsAdminDlg, UserDefineDialog) are not includable
//     under the seam; the functions that would hand them translated strings
//     stay no-ops on Linux until the Parameters/GUI adoptions happen.
// ---------------------------------------------------------------------------
#include <algorithm>  // std::remove: the '&' cleanup, as in the Windows body
#include <strings.h>  // strcasecmp: POSIX replacement of the marked _stricmp

// Win32 result value the Windows body gets back from the message box. The
// seam deliberately does not define the IDC_* constants; this is the SDK
// value (IDCANCEL = 2), needed by the Linux branch of messageBox() below.
// Keep in sync when the seam starts to define it.
#ifndef IDCANCEL
#define IDCANCEL 2
#endif
#endif

static constexpr MenuPosition g_menuFolderPositions[]{
//==============================================
//	{L0,  L1, L2, id},
//==============================================
	{ 0,  -1, -1, "file" },
	{ 1,  -1, -1, "edit" },
	{ 2,  -1, -1, "search" },
	{ 3,  -1, -1, "view" },
	{ 4,  -1, -1, "encoding" },
	{ 5,  -1, -1, "language" },
	{ 6,  -1, -1, "settings" },
	{ 7,  -1, -1, "tools" },
	{ 8,  -1, -1, "macro" },
	{ 9,  -1, -1, "run" },
	{ 10, -1, -1, "Plugins" },
	{ 11, -1, -1, "Window" },

	{ 0,   2, -1, "file-openFolder" },
	{ 0,  13, -1, "file-closeMore" },
	{ 0,  22, -1, "file-recentFiles" },

	{ 1,  11, -1, "edit-insert" },
	{ 1,  12, -1, "edit-copyToClipboard" },
	{ 1,  13, -1, "edit-indent" },
	{ 1,  14, -1, "edit-convertCaseTo" },
	{ 1,  15, -1, "edit-lineOperations" },
	{ 1,  16, -1, "edit-comment" },
	{ 1,  17, -1, "edit-autoCompletion" },
	{ 1,  18, -1, "edit-eolConversion" },
	{ 1,  19, -1, "edit-blankOperations" },
	{ 1,  20, -1, "edit-pasteSpecial" },
	{ 1,  21, -1, "edit-onSelection" },
	{ 1,  23, -1, "edit-multiSelectALL" },
	{ 1,  24, -1, "edit-multiSelectNext" },
	{ 1,  33, -1, "edit-readonlyInNotepad++" },

	{ 2,  18, -1, "search-changeHistory" },
	{ 2,  20, -1, "search-markAll" },
	{ 2,  21, -1, "search-markOne" },
	{ 2,  22, -1, "search-unmarkAll" },
	{ 2,  23, -1, "search-jumpUp" },
	{ 2,  24, -1, "search-jumpDown" },
	{ 2,  25, -1, "search-copyStyledText" },
	{ 2,  27, -1, "search-bookmark" },

	{ 3,   5, -1, "view-currentFileIn" },
	{ 3,   7, -1, "view-showSymbol" },
	{ 3,   8, -1, "view-zoom" },
	{ 3,   9, -1, "view-moveCloneDocument" },
	{ 3,  10, -1, "view-tab" },
	{ 3,  19, -1, "view-collapseLevel" },
	{ 3,  20, -1, "view-uncollapseLevel" },
	{ 3,  24, -1, "view-project" },

	{ 4,   5, -1, "encoding-characterSets" },
	{ 4,   5,  0, "encoding-arabic" },
	{ 4,   5,  1, "encoding-baltic" },
	{ 4,   5,  2, "encoding-celtic" },
	{ 4,   5,  3, "encoding-cyrillic" },
	{ 4,   5,  4, "encoding-centralEuropean" },
	{ 4,   5,  5, "encoding-chinese" },
	{ 4,   5,  6, "encoding-easternEuropean" },
	{ 4,   5,  7, "encoding-greek" },
	{ 4,   5,  8, "encoding-hebrew" },
	{ 4,   5,  9, "encoding-japanese" },
	{ 4,   5, 10, "encoding-korean" },
	{ 4,   5, 11, "encoding-northEuropean" },
	{ 4,   5, 12, "encoding-thai" },
	{ 4,   5, 13, "encoding-turkish" },
	{ 4,   5, 14, "encoding-westernEuropean" },
	{ 4,   5, 15, "encoding-vietnamese" },

	{ 5,  25, -1, "language-userDefinedLanguage" },

	{ 6,   4, -1, "settings-import" },

	{ 7,   0, -1, "tools-md5" },
	{ 7,   1, -1, "tools-sha1" },
	{ 7,   2, -1, "tools-sha256" },
	{ 7,   3, -1, "tools-sha512" },

	{ 11,  0, -1, "window-sortby"},

	{ -1,  -1, -1, "" } // End of array
};

const MenuPosition& MenuPosition::getMenuPosition(const char* id)
{
	int nbSubMenuPos = sizeof(g_menuFolderPositions) / sizeof(MenuPosition);

	for (int i = 0; i < nbSubMenuPos; ++i)
	{
		if (strcmp(g_menuFolderPositions[i]._id, id) == 0)
			return g_menuFolderPositions[i];
	}
	return g_menuFolderPositions[nbSubMenuPos - 1];
}

void NativeLangSpeaker::init(NppXml::Document nativeLangDocRoot, bool loadIfEnglish)
{
	if (nativeLangDocRoot)
	{
		_nativeLang = NppXml::firstChildElement(nativeLangDocRoot, "NotepadPlus");
		if (_nativeLang)
		{
			_nativeLang = NppXml::firstChildElement(_nativeLang, "Native-Langue");
			if (_nativeLang)
			{
				const char* rtl = NppXml::attribute(_nativeLang, "RTL");
				if (rtl != nullptr)
				{
					_isRTL = (strcmp(rtl, "yes") == 0);
					if (_isRTL)
					{
						const char* editZoneRtl = NppXml::attribute(_nativeLang, "editZoneRTL");
						if (editZoneRtl)
							_isEditZoneRTL = !(strcmp(editZoneRtl, "no") == 0);
						else
							_isEditZoneRTL = true;
					}
					else
						_isEditZoneRTL = false;
				}
				else
				{
					_isRTL = false;
					_isEditZoneRTL = false;
				}

				// get original file name (defined by Notpad++) from the attribute
				_fileName = NppXml::attribute(_nativeLang, "filename");

#ifdef _WIN32
				if (!loadIfEnglish && _fileName && _stricmp("english.xml", _fileName) == 0)
#else
				// Linux port: _stricmp() is a marked Win32 CRT function; the two
				// compared strings are pure-ASCII file names, so the POSIX
				// case-insensitive strcasecmp() (same replacement EncodingMapper.cpp
				// uses) is faithful here.
				if (!loadIfEnglish && _fileName && strcasecmp("english.xml", _fileName) == 0)
#endif
				{
					_nativeLang = {};
				}
			}
		}
	}
}

std::wstring NativeLangSpeaker::getSubMenuEntryName(const char* nodeName) const
{
	if (!_nativeLang) return L"";
	NppXml::Element mainMenu = NppXml::firstChildElement(_nativeLang, "Menu");
	if (!mainMenu) return L"";
	mainMenu = NppXml::firstChildElement(mainMenu, "Main");
	if (!mainMenu) return L"";
	NppXml::Element entriesRoot = NppXml::firstChildElement(mainMenu, "SubEntries");
	if (!entriesRoot) return L"";

	for (NppXml::Element childNode = NppXml::firstChildElement(entriesRoot, "Item");
		childNode;
		childNode = NppXml::nextSiblingElement(childNode, "Item"))
	{
		const char* idName = NppXml::attribute(childNode, "subMenuId");
		if (idName)
		{
			const char* name = NppXml::attribute(childNode, "name");
			if (name && std::strcmp(idName, nodeName) == 0)
			{
				return string2wstring(name, _nativeLangEncoding);
			}
		}
	}
	return L"";
}

static void purifyMenuString(std::string& s)
{
	// Remove & for CJK localization
	size_t posAndCJK = s.find("(&", 0);
	if (posAndCJK != std::string::npos)
	{
		if (posAndCJK + 3 < s.length())
		{
			if (s[posAndCJK + 3] == ')')
				s.erase(posAndCJK, 4);
		}
	}

	// Remove & and transform && to & for all localizations
	for (int i = static_cast<int>(s.length()) - 1; i >= 0; --i)
	{
		if (s[i] == '&')
		{
			if (i - 1 >= 0 && s[static_cast<size_t>(i) - 1] == '&')
			{
				s.erase(i, 1);
				i -= 1;
			}
			else
			{
				s.erase(i, 1);
			}
		}
	}

	// Remove ellipsis...
	size_t len = s.length();
	if (len <= 3)
		return;
	size_t posEllipsis = len - 3;
	if (s.substr(posEllipsis) == "...")
		s.erase(posEllipsis, 3);

}

std::wstring NativeLangSpeaker::getNativeLangMenuString(int itemID, const std::wstring& inCaseOfFailureStr, bool removeMarkAnd) const
{
	if (!_nativeLang)
		return inCaseOfFailureStr;

	NppXml::Element node = NppXml::firstChildElement(_nativeLang, "Menu");
	if (!node) return inCaseOfFailureStr;

	node = NppXml::firstChildElement(node, "Main");
	if (!node) return inCaseOfFailureStr;

	node = NppXml::firstChildElement(node, "Commands");
	if (!node) return inCaseOfFailureStr;

	for (NppXml::Element childNode = NppXml::firstChildElement(node, "Item");
		childNode;
		childNode = NppXml::nextSiblingElement(childNode, "Item"))
	{
		if (const int id = NppXml::intAttribute(childNode, "id", 0); (id == itemID))
		{
			const char* name = NppXml::attribute(childNode, "name");
			if (name)
			{
				std::string nameStr = name;
				if (removeMarkAnd)
				{
					purifyMenuString(nameStr);
				}
				return string2wstring(nameStr, _nativeLangEncoding);
			}
		}
	}
	return inCaseOfFailureStr;
}

std::wstring NativeLangSpeaker::getShortcutNameString(int itemID) const
{
	if (!_nativeLang)
		return L"";

	NppXml::Element node = NppXml::firstChildElement(_nativeLang, "Dialog");
	if (!node) return L"";

	node = NppXml::firstChildElement(node, "ShortcutMapper");
	if (!node) return L"";

	node = NppXml::firstChildElement(node, "MainCommandNames");
	if (!node) return L"";

	for (NppXml::Element childNode = NppXml::firstChildElement(node, "Item");
		childNode;
		childNode = NppXml::nextSiblingElement(childNode, "Item"))
	{
		if (NppXml::intAttribute(childNode, "id", 0) == itemID)
		{
			const char* name = NppXml::attribute(childNode, "name");
			if (name)
			{
				return string2wstring(name, _nativeLangEncoding);
			}
		}
	}
	return L"";
}

std::string NativeLangSpeaker::getLocalizedStrFromID(const char* strID, const std::string& defaultString) const
{
	if (!_nativeLang)
		return defaultString;

	if (!strID)
		return defaultString;

	NppXml::Element node = NppXml::firstChildElement(_nativeLang, "MiscStrings");
	if (!node) return defaultString;

	node = NppXml::firstChildElement(node, strID);
	if (!node) return defaultString;

	const char* value = NppXml::attribute(node, "value");
	if (!value) return defaultString;

	return value;
}

std::wstring NativeLangSpeaker::getLocalizedStrFromID(const char* strID, const std::wstring& defaultString) const
{
	const std::string defaultStringA = wstring2string(defaultString, _nativeLangEncoding);
	return string2wstring(NativeLangSpeaker::getLocalizedStrFromID(strID, defaultStringA), _nativeLangEncoding);
}


// Get string from map.
// If string not found, get string from menu, then put it into map for the next use.
void NativeLangSpeaker::getMainMenuEntryName(std::wstring& dest, HMENU hMenu, const char* menuId, const wchar_t* defaultDest)
{
#ifdef _WIN32
	const auto iter = _shortcutMenuEntryNameMap.find(menuId);
	if (iter == _shortcutMenuEntryNameMap.end())
	{
		const MenuPosition& menuPos = MenuPosition::getMenuPosition(menuId);
		if (menuPos._x != -1 && menuPos._y == -1 && menuPos._z == -1)
		{
			wchar_t str[MAX_PATH]{};
			GetMenuString(hMenu, menuPos._x, str, MAX_PATH, MF_BYPOSITION);
			dest = str;
			dest.erase(std::remove(dest.begin(), dest.end(), '&'), dest.end());
			_shortcutMenuEntryNameMap[menuId] = dest;

		}
		else
		{
			if (strcmp(menuId, "about") == 0)
			{
				dest = getShortcutMapperLangStr("AboutCategory", defaultDest);
			}
			else
			{
				_shortcutMenuEntryNameMap[menuId] = defaultDest;
				dest = defaultDest;
			}
		}
	}
	else
	{
		dest = iter->second;
	}
#else
	// Linux port: the Windows body reads the (possibly translated) entry text
	// out of the live menu with GetMenuString() and then strips every '&'
	// from it. There is no menu widget on Linux yet, so the text is taken
	// from the same XML that changeMenuLang() feeds the menu from: the
	// <Menu><Main><Entries> <Item menuId="..."> entry. When the XML has no
	// such entry, the caller's defaultDest -- the English menu text the
	// Windows menu shows in that case -- is used instead. No fabricated
	// data: the name is either the translated one this module would have
	// written into the menu, or the English default the caller passes.
	(void)hMenu;

	const auto iter = _shortcutMenuEntryNameMap.find(menuId);
	if (iter == _shortcutMenuEntryNameMap.end())
	{
		const MenuPosition& menuPos = MenuPosition::getMenuPosition(menuId);
		if (menuPos._x != -1 && menuPos._y == -1 && menuPos._z == -1)
		{
			std::wstring entryName;
			if (_nativeLang)
			{
				NppXml::Element mainMenu = NppXml::firstChildElement(_nativeLang, "Menu");
				if (mainMenu)
				{
					mainMenu = NppXml::firstChildElement(mainMenu, "Main");
					NppXml::Element entriesRoot = NppXml::firstChildElement(mainMenu, "Entries");
					if (entriesRoot)
					{
						for (NppXml::Element childNode = NppXml::firstChildElement(entriesRoot, "Item");
							childNode;
							childNode = NppXml::nextSiblingElement(childNode, "Item"))
						{
							const char* idName = NppXml::attribute(childNode, "menuId");
							if (idName && std::strcmp(idName, menuId) == 0)
							{
								const char* name = NppXml::attribute(childNode, "name");
								if (name)
									entryName = string2wstring(name, _nativeLangEncoding);
								break;
							}
						}
					}
				}
			}
			if (entryName.empty())
				entryName = defaultDest;

			dest = entryName;
			dest.erase(std::remove(dest.begin(), dest.end(), '&'), dest.end());
			_shortcutMenuEntryNameMap[menuId] = dest;
		}
		else
		{
			if (strcmp(menuId, "about") == 0)
			{
				dest = getShortcutMapperLangStr("AboutCategory", defaultDest);
			}
			else
			{
				_shortcutMenuEntryNameMap[menuId] = defaultDest;
				dest = defaultDest;
			}
		}
	}
	else
	{
		dest = iter->second;
	}
#endif
}


void NativeLangSpeaker::changeMenuLang(HMENU menuHandle) const
{
#ifdef _WIN32
	if (nullptr == _nativeLang)
		return;

	NppXml::Element mainMenu = NppXml::firstChildElement(_nativeLang, "Menu");
	if (nullptr == mainMenu)
		return;

	mainMenu = NppXml::firstChildElement(mainMenu, "Main");
	if (nullptr == mainMenu)
		return;

	NppXml::Element entriesRoot = NppXml::firstChildElement(mainMenu, "Entries");
	if (nullptr == entriesRoot)
		return;

	WcharMbcsConvertor& wmc = WcharMbcsConvertor::getInstance();

	for (NppXml::Element childNode = NppXml::firstChildElement(entriesRoot, "Item");
		childNode;
		childNode = NppXml::nextSiblingElement(childNode, "Item"))
	{
		const char* menuIdStr = NppXml::attribute(childNode, "menuId");
		if (menuIdStr)
		{
			const MenuPosition& menuPos = MenuPosition::getMenuPosition(menuIdStr);
			if (menuPos._x != -1)
			{
				const char* name = NppXml::attribute(childNode, "name");
				if (!name) continue;
				const wchar_t* nameW = wmc.char2wchar(name, _nativeLangEncoding);
				::ModifyMenu(menuHandle, menuPos._x, MF_BYPOSITION, 0, nameW);
			}
		}
	}

	NppXml::Element menuCommandsRoot = NppXml::firstChildElement(mainMenu, "Commands");
	for (NppXml::Element childNode = NppXml::firstChildElement(menuCommandsRoot, "Item");
		childNode;
		childNode = NppXml::nextSiblingElement(childNode, "Item"))
	{
		const int id = NppXml::intAttribute(childNode, "id", 0);
		const char* name = NppXml::attribute(childNode, "name");
		if (!name) continue;

		const wchar_t* nameW = wmc.char2wchar(name, _nativeLangEncoding);

		// Change only the text, so the item keeps its check and enabled/greyed state
		MENUITEMINFO mii{};
		mii.cbSize = sizeof(mii);
		mii.fMask = MIIM_STRING;
		mii.dwTypeData = const_cast<wchar_t*>(nameW);
		::SetMenuItemInfo(menuHandle, id, FALSE, &mii);
	}

	NppXml::Element subEntriesRoot = NppXml::firstChildElement(mainMenu, "SubEntries");

	for (NppXml::Element childNode = NppXml::firstChildElement(subEntriesRoot, "Item");
		childNode;
		childNode = NppXml::nextSiblingElement(childNode, "Item"))
	{
		const char* subMenuIdStr = NppXml::attribute(childNode, "subMenuId");
		const char* name = NppXml::attribute(childNode, "name");

		if (!subMenuIdStr || !name)
			continue;

		const MenuPosition& menuPos = MenuPosition::getMenuPosition(subMenuIdStr);
		int x = menuPos._x;
		int y = menuPos._y;
		int z = menuPos._z;

		HMENU hSubMenu = ::GetSubMenu(menuHandle, x);
		if (!hSubMenu)
			continue;

		HMENU hSubMenu2 = ::GetSubMenu(hSubMenu, y);
		if (!hSubMenu2)
			continue;

		HMENU hMenu = hSubMenu;
		int pos = y;

		//const char *zStr = NppXml::attribute(element, "posZ", &z);
		if (z != -1)
		{
			HMENU hSubMenu3 = ::GetSubMenu(hSubMenu2, z);
			if (!hSubMenu3)
				continue;
			hMenu = hSubMenu2;
			pos = z;
		}

		const wchar_t* nameW = wmc.char2wchar(name, _nativeLangEncoding);
		::ModifyMenu(hMenu, pos, MF_BYPOSITION, 0, nameW);
	}
#else
	// Linux port: the Windows body rewrites the text of a real Win32 menu (ModifyMenu/SetMenuItemInfo/GetSubMenu). There is no menu widget on Linux yet, so there is nothing to translate and nothing to touch; returning without any side effect is the honest behaviour. When the GTK menu layer exists this function needs the same treatment as getMainMenuEntryName() (read the names from the native-lang XML this module owns).
	(void)menuHandle;
#endif
}


static constexpr int tabCmSubMenuEntryPos[]{
//   +-------------- The submenu entry item position on the top level of tab context menu
//   |
//   |       +------- Index order (CMDID: Context Menu submenu entry ID): in <TabBar> of english.xml - the number and the order of this array should be synchronized with <TabBar>
//   |       |
//   |       |
//   |       |
     1,   // 0  Close Multiple Tabs
     5,   // 1  Open into
    14,   // 2  Copy to Clipboard
    15,   // 3  Move Document
    16,   // 4  Apply Color to Tab
};


void NativeLangSpeaker::changeLangTabContextMenu(HMENU hCM) const
{
#ifdef _WIN32
	if (_nativeLang)
	{
		NppXml::Element tabBarMenu = NppXml::firstChildElement(_nativeLang, "Menu");
		if (tabBarMenu)
		{
			tabBarMenu = NppXml::firstChildElement(tabBarMenu, "TabBar");
			if (tabBarMenu)
			{
				WcharMbcsConvertor& wmc = WcharMbcsConvertor::getInstance();
				int nbSubEntry = sizeof(tabCmSubMenuEntryPos) / sizeof(int);

				for (NppXml::Element childNode = NppXml::firstChildElement(tabBarMenu, "Item");
					childNode;
					childNode = NppXml::nextSiblingElement(childNode, "Item"))
				{
					const int cmd = NppXml::intAttribute(childNode, "CMDID", -1);
					if (cmd < 0)
						continue;

					const char* pName = NppXml::attribute(childNode, "name");
					if (!pName) continue;
					const wchar_t* pNameW = wmc.char2wchar(pName, _nativeLangEncoding);

					if (cmd > nbSubEntry) // menu item CMD
					{
						::ModifyMenu(hCM, cmd, MF_BYCOMMAND, cmd, pNameW);

						// Here CMDID are default Tab Context Menu commands.
						// User can always add any command beyond the default commands in tabContextMenu.xml file.
						// But such command won't be translated.
					}
					else // sub-menu entry id.
					{
						// The customized sub-menu entry cannot be translated.
						// User can use his/her native language as value of attribute "FolderName" in tabContextMenu.xml file.
						if (!NppParameters::getInstance().hasCustomTabContextMenu())
						{
							int subEntryIndex = cmd;
							int subEntrypos = tabCmSubMenuEntryPos[subEntryIndex];
							::ModifyMenu(hCM, subEntrypos, MF_BYPOSITION, cmd, pNameW);
						}
					}
				}
			}
		}
	}
#else
	// Linux port: the Windows body rewrites the text of a real Win32 menu (ModifyMenu/SetMenuItemInfo/GetSubMenu). There is no menu widget on Linux yet, so there is nothing to translate and nothing to touch; returning without any side effect is the honest behaviour. When the GTK menu layer exists this function needs the same treatment as getMainMenuEntryName() (read the names from the native-lang XML this module owns).
	(void)hCM;
#endif
}

void NativeLangSpeaker::getAlternativeNameFromTabContextMenu(std::wstring& output, int cmdID, bool isAlternative, const std::wstring& defaultValue) const
{
	if (_nativeLang)
	{
		NppXml::Element tabBarMenu = NppXml::firstChildElement(_nativeLang, "Menu");
		if (tabBarMenu)
		{
			tabBarMenu = NppXml::firstChildElement(tabBarMenu, "TabBar");
			if (tabBarMenu)
			{
				for (NppXml::Element childNode = NppXml::firstChildElement(tabBarMenu, "Item");
					childNode;
					childNode = NppXml::nextSiblingElement(childNode, "Item"))
				{
					if (NppXml::intAttribute(childNode, "CMDID", -1) == cmdID)
					{
						const char* pName = NppXml::attribute(childNode, isAlternative ? "alternativeName" : "name");
						if (pName)
						{
#ifdef _WIN32
							WcharMbcsConvertor& wmc = WcharMbcsConvertor::getInstance();
							output = wmc.char2wchar(pName, _nativeLangEncoding);
#else
							// Linux port: WcharMbcsConvertor::char2wchar() lives in the
							// not-yet-portable Common.cpp; for a UTF-8 source the same
							// result comes from string2wstring() (Common.cpp's portable
							// branch).
							output = string2wstring(pName, _nativeLangEncoding);
#endif
							return;
						}
					}
				}
			}
		}
	}
	output = defaultValue;
}

void NativeLangSpeaker::changeLangTabDropContextMenu(HMENU hCM) const
{
#ifdef _WIN32
	const int POS_GO2VIEW = 0;
	const int POS_CLONE2VIEW = 1;

	if (_nativeLang)
	{
		const char* goToViewA = nullptr;
		const char* cloneToViewA = nullptr;

		NppXml::Element tabBarMenu = NppXml::firstChildElement(_nativeLang, "Menu");
		if (tabBarMenu)
			tabBarMenu = NppXml::firstChildElement(tabBarMenu, "TabBar");

		if (tabBarMenu)
		{
			for (NppXml::Element childNode = NppXml::firstChildElement(tabBarMenu, "Item");
				childNode;
				childNode = NppXml::nextSiblingElement(childNode, "Item"))
			{
				const int cmd = NppXml::intAttribute(childNode, "CMDID", -1);
				if (cmd == IDM_VIEW_GOTO_ANOTHER_VIEW)
					goToViewA = NppXml::attribute(childNode, "name");
				else if (cmd == IDM_VIEW_CLONE_TO_ANOTHER_VIEW)
					cloneToViewA = NppXml::attribute(childNode, "name");
			}
		}

		WcharMbcsConvertor& wmc = WcharMbcsConvertor::getInstance();
		if (goToViewA && goToViewA[0])
		{
			const wchar_t* goToViewG = wmc.char2wchar(goToViewA, _nativeLangEncoding);
			int cmdID = ::GetMenuItemID(hCM, POS_GO2VIEW);
			::ModifyMenu(hCM, POS_GO2VIEW, MF_BYPOSITION | MF_STRING, cmdID, goToViewG);
		}

		if (cloneToViewA && cloneToViewA[0])
		{
			const wchar_t* cloneToViewG = wmc.char2wchar(cloneToViewA, _nativeLangEncoding);
			int cmdID = ::GetMenuItemID(hCM, POS_CLONE2VIEW);
			::ModifyMenu(hCM, POS_CLONE2VIEW, MF_BYPOSITION | MF_STRING, cmdID, cloneToViewG);
		}
	}
#else
	// Linux port: the Windows body rewrites the text of a real Win32 menu (ModifyMenu/SetMenuItemInfo/GetSubMenu). There is no menu widget on Linux yet, so there is nothing to translate and nothing to touch; returning without any side effect is the honest behaviour. When the GTK menu layer exists this function needs the same treatment as getMainMenuEntryName() (read the names from the native-lang XML this module owns).
	(void)hCM;
#endif
}

void NativeLangSpeaker::changeLangTrayIconContexMenu(HMENU hCM) const
{
#ifdef _WIN32
	if (!_nativeLang) return;

	NppXml::Element tryIconMenu = NppXml::firstChildElement(_nativeLang, "Menu");
	if (!tryIconMenu) return;

	tryIconMenu = NppXml::firstChildElement(tryIconMenu, "TrayIcon");
	if (!tryIconMenu) return;

	WcharMbcsConvertor& wmc = WcharMbcsConvertor::getInstance();

	for (NppXml::Element childNode = NppXml::firstChildElement(tryIconMenu, "Item");
		childNode;
		childNode = NppXml::nextSiblingElement(childNode, "Item"))
	{
		const int id = NppXml::intAttribute(childNode, "id", -1); // id starts with <Item id="43101" name="Activate"/>
		const char* name = NppXml::attribute(childNode, "name");
		if (id >= 0 && (name && name[0]))
		{
			const wchar_t* nameW = wmc.char2wchar(name, _nativeLangEncoding);
			::ModifyMenu(hCM, id, MF_BYCOMMAND, id, nameW);
		}
	}
#else
	// Linux port: the Windows body rewrites the text of a real Win32 menu (ModifyMenu/SetMenuItemInfo/GetSubMenu). There is no menu widget on Linux yet, so there is nothing to translate and nothing to touch; returning without any side effect is the honest behaviour. When the GTK menu layer exists this function needs the same treatment as getMainMenuEntryName() (read the names from the native-lang XML this module owns).
	(void)hCM;
#endif
}

void NativeLangSpeaker::changeConfigLang(HWND hDlg) const
{
#ifdef _WIN32
	if (nullptr == _nativeLang)
		return;

	NppXml::Element styleConfDlgNode = NppXml::firstChildElement(_nativeLang, "Dialog");
	if (!styleConfDlgNode)
		return;

	styleConfDlgNode = NppXml::firstChildElement(styleConfDlgNode, "StyleConfig");
	if (!styleConfDlgNode) return;

	WcharMbcsConvertor& wmc = WcharMbcsConvertor::getInstance();

	// Set Title
	const char* titre = NppXml::attribute(styleConfDlgNode, "title");

	if ((titre && titre[0]) && hDlg)
	{
		const wchar_t* nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		::SetWindowText(hDlg, nameW);
	}
	for (NppXml::Element childNode = NppXml::firstChildElement(styleConfDlgNode, "Item");
		childNode;
		childNode = NppXml::nextSiblingElement(childNode, "Item"))
	{
		const int id = NppXml::intAttribute(childNode, "id", -1); // id starts with <Item id="2" name="Cancel"/>
		const char* name = NppXml::attribute(childNode, "name");
		if (id >= 0 && (name && name[0]))
		{
			HWND hItem = ::GetDlgItem(hDlg, id);
			if (hItem)
			{
				const wchar_t* nameW = wmc.char2wchar(name, _nativeLangEncoding);
				::SetWindowText(hItem, nameW);
				resizeCheckboxRadioBtn(hItem);
			}
		}
	}
	styleConfDlgNode = NppXml::firstChildElement(styleConfDlgNode, "SubDialog");

	for (NppXml::Element childNode = NppXml::firstChildElement(styleConfDlgNode, "Item");
		childNode;
		childNode = NppXml::nextSiblingElement(childNode, "Item"))
	{
		const int id = NppXml::intAttribute(childNode, "id", -1); // id starts with <Item id="2204" name="Bold"/>
		const char* name = NppXml::attribute(childNode, "name");
		if (id >= 0 && (name && name[0]))
		{
			HWND hItem = ::GetDlgItem(hDlg, id);
			if (hItem)
			{
				const wchar_t* nameW = wmc.char2wchar(name, _nativeLangEncoding);
				::SetWindowText(hItem, nameW);
				resizeCheckboxRadioBtn(hItem);
			}
		}
	}
#else
	// Linux port: the Windows body rewrites the text of a real Win32 dialog and its child controls (SetWindowText/GetDlgItem). No dialog window exists on Linux yet, so there is nothing to translate and nothing to touch; returning without any side effect is the honest behaviour.
	(void)hDlg;
#endif
}


void NativeLangSpeaker::changeStyleCtrlsLang(HWND hDlg, int* idArray, const char** translatedText)
{
#ifdef _WIN32
	static constexpr int iColorStyle = 0;
	static constexpr int iUnderline = 8;

	WcharMbcsConvertor& wmc = WcharMbcsConvertor::getInstance();

	HWND hItem = nullptr;
	for (int i = iColorStyle; i < (iUnderline + 1); ++i)
	{
		if (translatedText[i] && translatedText[i][0])
		{
			hItem = ::GetDlgItem(hDlg, idArray[i]);
			if (hItem)
			{
				const wchar_t* nameW = wmc.char2wchar(translatedText[i], _nativeLangEncoding);
				::SetWindowText(hItem, nameW);
			}
		}
	}
#else
	// Linux port: the Windows body rewrites the text of a real Win32 dialog and its child controls (SetWindowText/GetDlgItem). No dialog window exists on Linux yet, so there is nothing to translate and nothing to touch; returning without any side effect is the honest behaviour.
	(void)hDlg;
	(void)idArray;
	(void)translatedText;
#endif
}

void NativeLangSpeaker::changeUserDefineLangPopupDlg(HWND hDlg) const
{
#ifdef _WIN32
	if (!_nativeLang) return;

	NppXml::Element userDefineDlgNode = NppXml::firstChildElement(_nativeLang, "Dialog");
	if (!userDefineDlgNode) return;

	userDefineDlgNode = NppXml::firstChildElement(userDefineDlgNode, "UserDefine");
	if (!userDefineDlgNode) return;

	WcharMbcsConvertor& wmc = WcharMbcsConvertor::getInstance();

	NppXml::Element stylerDialogNode = NppXml::firstChildElement(userDefineDlgNode, "StylerDialog");
	if (!stylerDialogNode) return;

	const char* titre = NppXml::attribute(stylerDialogNode, "title");
	if (titre && titre[0])
	{
		const wchar_t* nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		::SetWindowText(hDlg, nameW);
	}
	for (NppXml::Element childNode = NppXml::firstChildElement(stylerDialogNode, "Item");
		childNode;
		childNode = NppXml::nextSiblingElement(childNode, "Item"))
	{
		const int id = NppXml::intAttribute(childNode, "id", -1); // id starts with <Item id="1" name="OK"/>
		const char* name = NppXml::attribute(childNode, "name");
		if (id >= 0 && (name && name[0]))
		{
			HWND hItem = ::GetDlgItem(hDlg, id);
			if (hItem)
			{
				const wchar_t* nameW = wmc.char2wchar(name, _nativeLangEncoding);
				::SetWindowText(hItem, nameW);
				resizeCheckboxRadioBtn(hItem);
			}
		}
	}
#else
	// Linux port: the Windows body rewrites the text of a real Win32 dialog and its child controls (SetWindowText/GetDlgItem). No dialog window exists on Linux yet, so there is nothing to translate and nothing to touch; returning without any side effect is the honest behaviour.
	(void)hDlg;
#endif
}

void NativeLangSpeaker::changeUserDefineLang(UserDefineDialog* userDefineDlg) const
{
#ifdef _WIN32
	if (!_nativeLang) return;

	NppXml::Element userDefineDlgNode = NppXml::firstChildElement(_nativeLang, "Dialog");
	if (!userDefineDlgNode) return;

	userDefineDlgNode = NppXml::firstChildElement(userDefineDlgNode, "UserDefine");
	if (!userDefineDlgNode) return;

	HWND hDlg = userDefineDlg->getHSelf();

	WcharMbcsConvertor& wmc = WcharMbcsConvertor::getInstance();

	// Set Title
	const char* titre = NppXml::attribute(userDefineDlgNode, "title");
	if (titre && titre[0])
	{
		const wchar_t* nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		::SetWindowText(hDlg, nameW);
	}

	for (NppXml::Element childNode = NppXml::firstChildElement(userDefineDlgNode, "Item");
		childNode;
		childNode = NppXml::nextSiblingElement(childNode, "Item"))
	{
		const int id = NppXml::intAttribute(childNode, "id", -1); // id starts with <Item id="20001" name="Dock"/>
		const char* name = NppXml::attribute(childNode, "name");
		if (id > 30 && (name && name[0]))
		{
			HWND hItem = ::GetDlgItem(hDlg, id);
			if (hItem)
			{
				if (id == IDC_DOCK_BUTTON && userDefineDlg->isDocked())
				{
					std::wstring undockStr = getAttrNameByIdStr(L"Undock", userDefineDlgNode, std::to_string(IDC_UNDOCK_BUTTON).c_str());
					::SetWindowText(hItem, undockStr.c_str());
				}
				else
				{
					const wchar_t* nameW = wmc.char2wchar(name, _nativeLangEncoding);
					::SetWindowText(hItem, nameW);
					resizeCheckboxRadioBtn(hItem);
				}
			}
		}
	}
	static constexpr int nbDlg = 4;
	HWND hDlgArrary[nbDlg]{};
	hDlgArrary[0] = userDefineDlg->getFolderHandle();
	hDlgArrary[1] = userDefineDlg->getKeywordsHandle();
	hDlgArrary[2] = userDefineDlg->getCommentHandle();
	hDlgArrary[3] = userDefineDlg->getSymbolHandle();

	static constexpr char nodeNameArray[nbDlg][16]{ "Folder", "Keywords", "Comment", "Operator" };

	for (int i = 0; i < nbDlg; ++i)
	{
		NppXml::Element node = NppXml::firstChildElement(userDefineDlgNode, nodeNameArray[i]);

		if (node)
		{
			// Set Title
			titre = NppXml::attribute(node, "title");
			if (titre && titre[0])
			{
				const wchar_t* nameW = wmc.char2wchar(titre, _nativeLangEncoding);
				userDefineDlg->setTabName(i, nameW);
			}
			for (NppXml::Element childNode = NppXml::firstChildElement(node, "Item");
				childNode;
				childNode = NppXml::nextSiblingElement(childNode, "Item"))
			{
				// "Folder" id starts with <Item id="21101" name="Default style"/>
				// "Keywords" id starts with <Item id="22101" name="1st Group"/>
				// "Comment" id starts with <Item id="23003" name="Line comment position"/>
				// "Operator" id starts with <Item id="24101" name="Operators style"/>
				const int id = NppXml::intAttribute(childNode, "id", -1);
				const char* name = NppXml::attribute(childNode, "name");
				if (id >= 0 && (name && name[0]))
				{
					HWND hItem = ::GetDlgItem(hDlgArrary[i], id);
					if (hItem)
					{
						const wchar_t* nameW = wmc.char2wchar(name, _nativeLangEncoding);
						::SetWindowText(hItem, nameW);
						resizeCheckboxRadioBtn(hItem);
					}
				}
			}
		}
	}

	userDefineDlg->redraw();
#else
	// Linux port: the Windows body rewrites the text of a real Win32 dialog and its child controls (SetWindowText/GetDlgItem). No dialog window exists on Linux yet, so there is nothing to translate and nothing to touch; returning without any side effect is the honest behaviour.
	(void)userDefineDlg;
#endif
}

void NativeLangSpeaker::changeFindReplaceDlgLang(FindReplaceDlg& findReplaceDlg)
{
#ifdef _WIN32
	if (_nativeLang)
	{
		NppXml::Element dlgNode = NppXml::firstChildElement(_nativeLang, "Dialog");
		if (dlgNode)
		{
			NppParameters& nppParam = NppParameters::getInstance();
			dlgNode = searchDlgNode(dlgNode, "Find");
			if (dlgNode)
			{
				const char* titre1 = NppXml::attribute(dlgNode, "titleFind");
				const char* titre2 = NppXml::attribute(dlgNode, "titleReplace");
				const char* titre3 = NppXml::attribute(dlgNode, "titleFindInFiles");
				const char* titre4 = NppXml::attribute(dlgNode, "titleFindInProjects");
				const char* titre5 = NppXml::attribute(dlgNode, "titleMark");


				if (titre1 && titre1[0])
				{
					nppParam.getFindDlgTabTitles()._find = string2wstring(titre1, _nativeLangEncoding);
					findReplaceDlg.changeTabName(FIND_DLG, nppParam.getFindDlgTabTitles()._find.c_str());
				}
				if (titre2 && titre2[0])
				{
					nppParam.getFindDlgTabTitles()._replace = string2wstring(titre2, _nativeLangEncoding);
					findReplaceDlg.changeTabName(REPLACE_DLG, nppParam.getFindDlgTabTitles()._replace.c_str());
				}
				if (titre3 && titre3[0])
				{
					nppParam.getFindDlgTabTitles()._findInFiles = string2wstring(titre3, _nativeLangEncoding);
					findReplaceDlg.changeTabName(FINDINFILES_DLG, nppParam.getFindDlgTabTitles()._findInFiles.c_str());
				}
				if (titre4 && titre4[0])
				{
					nppParam.getFindDlgTabTitles()._findInProjects = string2wstring(titre4, _nativeLangEncoding);
					findReplaceDlg.changeTabName(FINDINPROJECTS_DLG, nppParam.getFindDlgTabTitles()._findInProjects.c_str());
				}
				if (titre5 && titre5[0])
				{
					nppParam.getFindDlgTabTitles()._mark = string2wstring(titre5, _nativeLangEncoding);
					findReplaceDlg.changeTabName(MARK_DLG, nppParam.getFindDlgTabTitles()._mark.c_str());
				}
			}
		}
	}
	changeDlgLang(findReplaceDlg.getHSelf(), "Find");
#else
	// Linux port: the Windows body rewrites the text of a real Win32 dialog and its child controls (SetWindowText/GetDlgItem). No dialog window exists on Linux yet, so there is nothing to translate and nothing to touch; returning without any side effect is the honest behaviour. It would also hand the translated tab titles to NppParameters, which is not includable under the seam yet.
	(void)&findReplaceDlg;
#endif
}

void NativeLangSpeaker::changePluginsAdminDlgLang(PluginsAdminDlg& pluginsAdminDlg)
{
#ifdef _WIN32
	if (_nativeLang)
	{
		NppXml::Element dlgNode = NppXml::firstChildElement(_nativeLang, "Dialog");
		if (dlgNode)
		{
			dlgNode = searchDlgNode(dlgNode, "PluginsAdminDlg");
			if (dlgNode)
			{
				NppXml::Element ColumnPluginNode = NppXml::firstChildElement(dlgNode, "ColumnPlugin");
				if (ColumnPluginNode)
				{
					const char* name = NppXml::attribute(ColumnPluginNode, "name");
					if (name && name[0])
					{
						const std::wstring nameW = string2wstring(name, _nativeLangEncoding);
						pluginsAdminDlg.changeColumnName(COLUMN_PLUGIN, nameW.c_str());
					}
				}

				NppXml::Element ColumnVersionNode = NppXml::firstChildElement(dlgNode, "ColumnVersion");
				if (ColumnVersionNode)
				{
					const char* name = NppXml::attribute(ColumnVersionNode, "name");
					if (name && name[0])
					{
						const std::wstring nameW = string2wstring(name, _nativeLangEncoding);
						pluginsAdminDlg.changeColumnName(COLUMN_VERSION, nameW.c_str());
					}
				}

				const char* titre1 = NppXml::attribute(dlgNode, "titleAvailable");
				const char* titre2 = NppXml::attribute(dlgNode, "titleUpdates");
				const char* titre3 = NppXml::attribute(dlgNode, "titleInstalled");
				const char* titre4 = NppXml::attribute(dlgNode, "titleIncompatible");
				const char* titre5 = NppXml::attribute(dlgNode, "titleDisabled");

				if (titre1 && titre1[0])
				{
					std::wstring nameW = string2wstring(titre1, _nativeLangEncoding);
					pluginsAdminDlg.changeTabName(AVAILABLE_LIST, nameW.data());
				}
				if (titre2 && titre2[0])
				{
					std::wstring nameW = string2wstring(titre2, _nativeLangEncoding);
					pluginsAdminDlg.changeTabName(UPDATES_LIST, nameW.data());
				}
				if (titre3 && titre3[0])
				{
					std::wstring nameW = string2wstring(titre3, _nativeLangEncoding);
					pluginsAdminDlg.changeTabName(INSTALLED_LIST, nameW.data());
				}
				if (titre4 && titre4[0])
				{
					std::wstring nameW = string2wstring(titre4, _nativeLangEncoding);
					pluginsAdminDlg.changeTabName(INCOMPATIBLE_LIST, nameW.data());
				}
				if (titre5 && titre5[0])
				{
					std::wstring nameW = string2wstring(titre5, _nativeLangEncoding);
					pluginsAdminDlg.changeTabName(DISABLED_LIST, nameW.data());
				}
			}

			changeDlgLang(pluginsAdminDlg.getHSelf(), "PluginsAdminDlg");
		}
	}
#else
	// Linux port: the Windows body rewrites the text of a real Win32 dialog and its child controls (SetWindowText/GetDlgItem). No dialog window exists on Linux yet, so there is nothing to translate and nothing to touch; returning without any side effect is the honest behaviour.
	(void)&pluginsAdminDlg;
#endif
}

void NativeLangSpeaker::changePreferenceDlgLang(PreferenceDlg& preference) const
{
#ifdef _WIN32
	auto currentSel = preference.getListSelectedIndex();
	changeDlgLang(preference.getHSelf(), "Preference");

	WcharMbcsConvertor& wmc = WcharMbcsConvertor::getInstance();
	static constexpr size_t titreMaxSize = 128;
	char titre[titreMaxSize];
	changeDlgLang(preference._generalSubDlg.getHSelf(), "Global", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"Global", nameW);
	}

	changeDlgLang(preference._toolbarSubDlg.getHSelf(), "Toolbar", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"Toolbar", nameW);
	}

	changeDlgLang(preference._tabbarSubDlg.getHSelf(), "Tabbar", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"Tabbar", nameW);
	}

	changeDlgLang(preference._editingSubDlg.getHSelf(), "Scintillas", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"Scintillas", nameW);
	}

	changeDlgLang(preference._editing2SubDlg.getHSelf(), "Scintillas2", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"Scintillas2", nameW);
	}

	changeDlgLang(preference._darkModeSubDlg.getHSelf(), "DarkMode", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t* nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"DarkMode", nameW);
	}

	changeDlgLang(preference._marginsBorderEdgeSubDlg.getHSelf(), "MarginsBorderEdge", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"MarginsBorderEdge", nameW);
	}

	changeDlgLang(preference._newDocumentSubDlg.getHSelf(), "NewDoc", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"NewDoc", nameW);
	}

	changeDlgLang(preference._defaultDirectorySubDlg.getHSelf(), "DefaultDir", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"DefaultDir", nameW);
	}

	changeDlgLang(preference._recentFilesHistorySubDlg.getHSelf(), "RecentFilesHistory", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"RecentFilesHistory", nameW);
	}

	changeDlgLang(preference._fileAssocDlg.getHSelf(), "FileAssoc", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"FileAssoc", nameW);
	}

	changeDlgLang(preference._languageSubDlg.getHSelf(), "Language", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"Language", nameW);
	}

	changeDlgLang(preference._indentationSubDlg.getHSelf(), "Indentation", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"Indentation", nameW);
	}

	changeDlgLang(preference._highlightingSubDlg.getHSelf(), "Highlighting", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"Highlighting", nameW);
	}

	changeDlgLang(preference._printSubDlg.getHSelf(), "Print", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"Print", nameW);
	}

	changeDlgLang(preference._searchingSubDlg.getHSelf(), "Searching", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t* nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"Searching", nameW);
	}

	changeDlgLang(preference._miscSubDlg.getHSelf(), "MISC", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"MISC", nameW);
	}
	changeDlgLang(preference._backupSubDlg.getHSelf(), "Backup", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"Backup", nameW);
	}

	changeDlgLang(preference._autoCompletionSubDlg.getHSelf(), "AutoCompletion", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"AutoCompletion", nameW);
	}

	changeDlgLang(preference._multiInstanceSubDlg.getHSelf(), "MultiInstance", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"MultiInstance", nameW);
	}

	changeDlgLang(preference._delimiterSubDlg.getHSelf(), "Delimiter", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"Delimiter", nameW);
	}

	changeDlgLang(preference._performanceSubDlg.getHSelf(), "Performance", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"Performance", nameW);
	}

	changeDlgLang(preference._cloudAndLinkSubDlg.getHSelf(), "Cloud", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"Cloud", nameW);
	}

	changeDlgLang(preference._searchEngineSubDlg.getHSelf(), "SearchEngine", titre, titreMaxSize);
	if (titre[0] != '\0')
	{
		const wchar_t *nameW = wmc.char2wchar(titre, _nativeLangEncoding);
		preference.renameDialogTitle(L"SearchEngine", nameW);
	}

	preference._darkModeSubDlg.destroyResetMenu();

	preference.setListSelection(currentSel);
#else
	// Linux port: the Windows body rewrites the text of a real Win32 dialog and its child controls (SetWindowText/GetDlgItem). No dialog window exists on Linux yet, so there is nothing to translate and nothing to touch; returning without any side effect is the honest behaviour.
	(void)&preference;
#endif
}

std::wstring NativeLangSpeaker::getShortcutMapperLangStr(const char* nodeName, const wchar_t* defaultStr) const
{
	if (!_nativeLang) return defaultStr;

	NppXml::Element targetNode = NppXml::firstChildElement(_nativeLang, "Dialog");
	if (!targetNode) return defaultStr;

	targetNode = NppXml::firstChildElement(targetNode, "ShortcutMapper");
	if (!targetNode) return defaultStr;

	targetNode = NppXml::firstChildElement(targetNode, nodeName);
	if (!targetNode) return defaultStr;

	const char* name = NppXml::attribute(targetNode, "name");
	if (name && name[0])
	{
		return string2wstring(name, _nativeLangEncoding);
	}

	return defaultStr;
}


NppXml::Element NativeLangSpeaker::searchDlgNode(NppXml::Element node, const char* dlgTagName)
{
	NppXml::Element dlgNode = NppXml::firstChildElement(node, dlgTagName);
	if (dlgNode) return dlgNode;
	for (NppXml::Element childNode = NppXml::firstChildElement(node, nullptr);
		childNode;
		childNode = NppXml::nextSibling(childNode))
	{
		dlgNode = searchDlgNode(childNode, dlgTagName);
		if (dlgNode) return dlgNode;
	}
	return {};
}

bool NativeLangSpeaker::getDoSaveOrNotStrings(std::wstring& title, std::wstring& msg) const
{
	if (!_nativeLang) return false;

	NppXml::Element dlgNode = NppXml::firstChildElement(_nativeLang, "Dialog");
	if (!dlgNode) return false;

	dlgNode = searchDlgNode(dlgNode, "DoSaveOrNot");
	if (!dlgNode) return false;

	const char* title2set = NppXml::attribute(dlgNode, "title");
	if (!title2set || !title2set[0]) return false;

#ifdef _WIN32
	WcharMbcsConvertor& wmc = WcharMbcsConvertor::getInstance();
	const wchar_t* titleW = wmc.char2wchar(title2set, _nativeLangEncoding);
	title = titleW;
#else
	// Linux port: same conversion, done by string2wstring() (Common.cpp's
	// portable branch) instead of the not-yet-portable
	// WcharMbcsConvertor::char2wchar().
	title = string2wstring(title2set, _nativeLangEncoding);
#endif

	for (NppXml::Element childNode = NppXml::firstChildElement(dlgNode, "Item");
		childNode;
		childNode = NppXml::nextSiblingElement(childNode, "Item"))
	{
		const int id = NppXml::intAttribute(childNode, "id", -1); // id starts with <Item id="2" name="&amp;Cancel"/>
		const char* name = NppXml::attribute(childNode, "name");
		if (id >= 0 && (name && name[0]))
		{
			if (id == IDC_DOSAVEORNOTTEXT)
			{
#ifdef _WIN32
				const wchar_t* msgW = wmc.char2wchar(name, _nativeLangEncoding);
				msg = msgW;
#else
				msg = string2wstring(name, _nativeLangEncoding);
#endif

				return true;
			}
		}
	}
	return false;
}

bool NativeLangSpeaker::changeDlgLang(HWND hDlg, const char* dlgTagName, char* titleOut, size_t titleOutMaxSize, const char* titleOutTag) const
{
#ifdef _WIN32
	if (titleOut)
		titleOut[0] = '\0';

	if (!_nativeLang) return false;

	NppXml::Element dlgNode = NppXml::firstChildElement(_nativeLang, "Dialog");
	if (!dlgNode) return false;

	dlgNode = searchDlgNode(dlgNode, dlgTagName);
	if (!dlgNode) return false;

	WcharMbcsConvertor& wmc = WcharMbcsConvertor::getInstance();

	// Set Title
	const char* titleToset = NppXml::attribute(dlgNode, titleOutTag && titleOutTag[0] ? titleOutTag : "title");
	if ((titleToset && titleToset[0]) && hDlg)
	{
		const wchar_t* nameW = wmc.char2wchar(titleToset, _nativeLangEncoding);
		::SetWindowText(hDlg, nameW);

		if (titleOut && titleOutMaxSize)
			strncpy(titleOut, titleToset, titleOutMaxSize - 1);
	}

	// Set the text of child control
	for (NppXml::Element childNode = NppXml::firstChildElement(dlgNode, "Item");
		childNode;
		childNode = NppXml::nextSiblingElement(childNode, "Item"))
	{
		const int id = NppXml::intAttribute(childNode, "id", -1); // id starts with <Item id="1" name="depends on dialog"/>
		const char* name = NppXml::attribute(childNode, "name");
		if (id >= 0 && (name && name[0]))
		{
			HWND hItem = ::GetDlgItem(hDlg, id);
			if (hItem)
			{
				const wchar_t* nameW = wmc.char2wchar(name, _nativeLangEncoding);
				::SetWindowText(hItem, nameW);
				resizeCheckboxRadioBtn(hItem);
			}
		}
	}

	// Set the text of child control
	for (NppXml::Element childNode = NppXml::firstChildElement(dlgNode, "ComboBox");
		childNode;
		childNode = NppXml::nextSiblingElement(childNode, "ComboBox"))
	{
		std::vector<std::wstring> comboElms;
		const int id = NppXml::intAttribute(childNode, "id", -1);
		HWND hCombo = ::GetDlgItem(hDlg, id);
		if (!hCombo) return false;

		for (NppXml::Element gChildNode = NppXml::firstChildElement(childNode, "Element");
			gChildNode;
			gChildNode = NppXml::nextSiblingElement(gChildNode, "Element"))
		{
			const char* name = NppXml::attribute(gChildNode, "name");
			comboElms.push_back(string2wstring(name, _nativeLangEncoding));
		}

		size_t count = ::SendMessage(hCombo, CB_GETCOUNT, 0, 0);
		if (count == comboElms.size())
		{
			// get selected index
			auto selIndex = ::SendMessage(hCombo, CB_GETCURSEL, 0, 0);

			// remove all old items
			::SendMessage(hCombo, CB_RESETCONTENT, 0, 0);

			// add translated entries
			for (const auto& i : comboElms)
			{
				::SendMessage(hCombo, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(i.c_str()));
			}

			// restore selected index
			::SendMessage(hCombo, CB_SETCURSEL, selIndex, 0);
		}
	}
	return true;
#else
	// Linux port: the Windows body also rewrites the dialog window title
	// (SetWindowText) and the text of the dialog's child controls
	// (GetDlgItem/SetWindowText) and combo boxes (SendMessage/CB_*). No
	// dialog window exists on Linux yet, so those parts are skipped; the
	// portable observable -- the char buffer filled from the same "title"
	// attribute the Windows body also copies into titleOut -- is kept, with
	// the same guards.
	if (titleOut)
		titleOut[0] = '\0';

	if (!_nativeLang) return false;

	NppXml::Element dlgNode = NppXml::firstChildElement(_nativeLang, "Dialog");
	if (!dlgNode) return false;

	dlgNode = searchDlgNode(dlgNode, dlgTagName);
	if (!dlgNode) return false;

	// Set Title
	const char* titleToset = NppXml::attribute(dlgNode, titleOutTag && titleOutTag[0] ? titleOutTag : "title");
	if ((titleToset && titleToset[0]) && hDlg)
	{
		if (titleOut && titleOutMaxSize)
			strncpy(titleOut, titleToset, titleOutMaxSize - 1);
	}

	return true;
#endif
}

bool NativeLangSpeaker::getMsgBoxLang(const char* msgBoxTagName, std::wstring& title, std::wstring& message) const
{
	title = L"";
	message = L"";

	if (!_nativeLang) return false;

	NppXml::Element msgBoxNode = NppXml::firstChildElement(_nativeLang, "MessageBox");
	if (!msgBoxNode) return false;

	msgBoxNode = searchDlgNode(msgBoxNode, msgBoxTagName);
	if (!msgBoxNode) return false;

#ifdef _WIN32
	WcharMbcsConvertor& wmc = WcharMbcsConvertor::getInstance();
#endif

	// Set Title
	const char* titre = NppXml::attribute(msgBoxNode, "title");
	const char* msg = NppXml::attribute(msgBoxNode, "message");
	if ((titre && titre[0]) && (msg && msg[0]))
	{
#ifdef _WIN32
		title = wmc.char2wchar(titre, _nativeLangEncoding);
		message = wmc.char2wchar(msg, _nativeLangEncoding);
#else
		// Linux port: string2wstring() (Common.cpp's portable branch) instead
		// of the not-yet-portable WcharMbcsConvertor::char2wchar().
		title = string2wstring(titre, _nativeLangEncoding);
		message = string2wstring(msg, _nativeLangEncoding);
#endif
		return true;
	}
	return false;
}

std::wstring NativeLangSpeaker::getDlgLangMenuStr(const char* firstLevelNodeName, const char* secondLevelNodeName, int cmdID, const wchar_t* defaultStr) const
{
	if (!_nativeLang) return defaultStr;

	NppXml::Element targetNode = NppXml::firstChildElement(_nativeLang, firstLevelNodeName);
	if (!targetNode) return defaultStr;

	if (secondLevelNodeName && secondLevelNodeName[0])
	{
		targetNode = NppXml::firstChildElement(targetNode, secondLevelNodeName);
		if (!targetNode) return defaultStr;
	}

	targetNode = NppXml::firstChildElement(targetNode, "Menu");
	if (!targetNode) return defaultStr;

	const char* name = nullptr;
	for (NppXml::Element childNode = NppXml::firstChildElement(targetNode, "Item");
		childNode;
		childNode = NppXml::nextSiblingElement(childNode, "Item"))
	{
		// depends on which menu (Find smap button, FolderAsWorkspace menu)
		// smallest id starts with <Item id="1726" name="⇅ Swap Find with Replace"/>
		const int id = NppXml::intAttribute(childNode, "id", -1);
		if (id >= 0 && id == cmdID)
		{
			name = NppXml::attribute(childNode, "name");
			break;
		}
	}

	if (name && name[0])
	{
		return string2wstring(name, _nativeLangEncoding);
	}
	return defaultStr;
}

std::wstring NativeLangSpeaker::getCmdLangStr(const std::vector<const char*>& nodeNames, int cmdID, const wchar_t* defaultStr) const
{
	if (!_nativeLang) return defaultStr;
	NppXml::Element targetNode = NppXml::firstChildElement(_nativeLang, nodeNames.at(0));
	if (targetNode == nullptr)
		return defaultStr;

	auto it = nodeNames.begin();
	++it;

	for (auto end = nodeNames.end(); it != end; ++it)
	{
		targetNode = NppXml::firstChildElement(targetNode, *it);
		if (targetNode == nullptr)
			return defaultStr;
	}

	if (targetNode == nullptr)
		return defaultStr;

	const char* name = nullptr;
	for (NppXml::Element childNode = NppXml::firstChildElement(targetNode, "Item");
		childNode;
		childNode = NppXml::nextSiblingElement(childNode, "Item"))
	{
		// used by dark mode custom color reset button
		// id starts with <Item id="7102" name="Black"/>
		const int id = NppXml::intAttribute(childNode, "id", -1); 
		if (id >= 0 && id == cmdID)
		{
			name = NppXml::attribute(childNode, "name");
			break;
		}
	}

	if (name && name[0])
	{
		return string2wstring(name, _nativeLangEncoding);
	}
	return defaultStr;
}

std::wstring NativeLangSpeaker::getProjectPanelLangMenuStr(const char* nodeName, int cmdID, const wchar_t* defaultStr) const
{
	if (!_nativeLang) return defaultStr;

	NppXml::Element targetNode = NppXml::firstChildElement(_nativeLang, "ProjectManager");
	if (!targetNode) return defaultStr;

	targetNode = NppXml::firstChildElement(targetNode, "Menus");
	if (!targetNode) return defaultStr;

	targetNode = NppXml::firstChildElement(targetNode, nodeName);
	if (!targetNode) return defaultStr;

	const char* name = nullptr;
	for (NppXml::Element childNode = NppXml::firstChildElement(targetNode, "Item");
		childNode;
		childNode = NppXml::nextSiblingElement(childNode, "Item"))
	{
		const int id = NppXml::intAttribute(childNode, "id", -1); // id starts with <Item id="0" name="Workspace"/>
		if (id >= 0 && id == cmdID)
		{
			name = NppXml::attribute(childNode, "name");
			break;
		}
	}

	if (name && name[0])
	{
		return string2wstring(name, _nativeLangEncoding);
	}
	return defaultStr;
}

std::wstring NativeLangSpeaker::getAttrNameStr(const wchar_t* defaultStr, const char* nodeL1Name, const char* nodeL2Name, const char* nodeL3Name) const
{
	if (!_nativeLang) return defaultStr;

	NppXml::Element targetNode = NppXml::firstChildElement(_nativeLang, nodeL1Name);
	if (!targetNode) return defaultStr;
	if (nodeL2Name)
		targetNode = NppXml::firstChildElement(targetNode, nodeL2Name);

	if (!targetNode) return defaultStr;

	const char* name = NppXml::attribute(targetNode, nodeL3Name);
	if (name && name[0])
	{
		return string2wstring(name, _nativeLangEncoding);
	}
	return defaultStr;
}

std::wstring NativeLangSpeaker::getAttrNameByIdStr(const wchar_t* defaultStr, NppXml::Element targetNode, const char* nodeL1Value, const char* nodeL1Name, const char* nodeL2Name)
{
	if (!targetNode) return defaultStr;

	for (NppXml::Element childNode = NppXml::firstChildElement(targetNode, "Item");
		childNode;
		childNode = NppXml::nextSiblingElement(childNode, "Item"))
	{
		const char* id = NppXml::attribute(childNode, nodeL1Name);
		if (id && id[0] && !strcmp(id, nodeL1Value))
		{
			const char* name = NppXml::attribute(childNode, nodeL2Name);
			if (name && name[0])
			{
				return string2wstring(name, _nativeLangEncoding);
			}
		}
	}
	return defaultStr;
}

int NativeLangSpeaker::messageBox(const char* msgBoxTagName, HWND hWnd, const wchar_t* defaultMessage, const wchar_t* defaultTitle, int msgBoxType, int intInfo, const wchar_t* strInfo) const
{
#ifdef _WIN32
	if (NppParameters::getInstance().isEndSessionCritical())
		return IDCANCEL; // simulate Esc-key or Cancel-button as there should not be any big delay / code-flow block

	std::wstring msg;
	std::wstring title;
	if (!getMsgBoxLang(msgBoxTagName, title, msg))
	{
		title = defaultTitle;
		msg = defaultMessage;
	}
	title = stringReplace(title, L"$INT_REPLACE$", std::to_wstring(intInfo));
	msg = stringReplace(msg, L"$INT_REPLACE$", std::to_wstring(intInfo));
	if (strInfo)
	{
		title = stringReplace(title, L"$STR_REPLACE$", strInfo);
		msg = stringReplace(msg, L"$STR_REPLACE$", strInfo);
	}
	if (_isRTL)
	{
		msgBoxType |= MB_RTLREADING | MB_RIGHT;
	}

	if (title.empty() || title == L"0")
	{
		title = getLocalizedStrFromID("common-error", L"Error");
	}

	return NppDarkMode::darkMessageBoxW(hWnd, msg.c_str(), title.c_str(), msgBoxType);
#else
	// Linux port: there is no message box UI yet. The Windows body asks
	// NppParameters whether the session is ending (its critical state forces
	// IDCANCEL) and then shows the box through
	// NppDarkMode::darkMessageBoxW(); neither NppParameters nor any UI exists
	// under the seam. This branch therefore answers IDCANCEL -- the same
	// value the Windows body returns in its own "do not block the session"
	// case -- so callers treat it as "no answer / cancelled" and never as a
	// fabricated confirmation. The $INT_REPLACE$/$STR_REPLACE$ substitution
	// and the RTL flags become observable only once a UI exists; until then
	// they are not executed, not faked.
	(void)msgBoxTagName;
	(void)hWnd;
	(void)defaultMessage;
	(void)defaultTitle;
	(void)msgBoxType;
	(void)intInfo;
	(void)strInfo;

	return IDCANCEL;
#endif
}

// Default English localization during Notepad++ launch
// is handled in NppDarkMode::subclassButtonControl.
void NativeLangSpeaker::resizeCheckboxRadioBtn(HWND hWnd)
{
#ifdef _WIN32
	static constexpr size_t classNameLen = 32;
	wchar_t className[classNameLen]{};
	::GetClassNameW(hWnd, className, classNameLen);
	if (wcscmp(className, WC_BUTTON) == 0)
	{
		const auto nBtnStyle = ::GetWindowLongPtrW(hWnd, GWL_STYLE);
		switch (nBtnStyle & BS_TYPEMASK)
		{
			case BS_CHECKBOX:
			case BS_AUTOCHECKBOX:
			case BS_RADIOBUTTON:
			case BS_AUTORADIOBUTTON:
			{
				if ((nBtnStyle & BS_MULTILINE) != BS_MULTILINE)
				{
					::SendMessageW(hWnd, NppDarkMode::WM_SETBUTTONIDEALSIZE, 0, 0);
				}
				break;
			}

			default:
				break;
		}
	}
#else
	// Linux port: the Windows body reads the control's class name and style (GetClassNameW/GetWindowLongPtrW) to size dark-mode buttons. No window or button exists on Linux yet, so there is nothing to do.
	(void)hWnd;
#endif
}
