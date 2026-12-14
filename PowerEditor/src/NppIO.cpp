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


#ifdef _WIN32
#include <windows.h>

#include <shlobj.h>
#include <shlwapi.h>
#endif

#include <algorithm>
#include <cassert>
#include <cctype>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <cwchar>
#include <cwctype>
#include <string>
#include <unordered_set>
#include <vector>

#include <Scintilla.h>

// The headers both platforms share. On Linux every one of them is
// seam-compilable; the ones that are not stay in the _WIN32 block below, with
// the portable code served by exact-signature shadow declarations in the
// Linux port block (the same pattern the Buffer.cpp adoption uses).
#include "Buffer.h"
#include "Common.h"
#include "CustomFileDialog.h"
#include "Notepad_plus_msgs.h"
#include "menuCmdID.h"
#include "preference_rc.h"
#include "resource.h"
#include "trayIconControler.h"

#ifdef _WIN32
#include "DocTabView.h"
#include "Notepad_plus.h"
#include "Notepad_plus_Window.h"
#include "NppConstants.h"
#include "NppDarkMode.h"
#include "Parameters.h"
#include "ReadDirectoryChanges.h"
#include "ReadFileChanges.h"
#include "ScintillaEditView.h"
#include "UserDefineDialog.h"
#include "VerticalFileSwitcher.h"
#include "fileBrowser.h"
#include "functionListPanel.h"
#else
// =========================================================================
// Linux port block -- additions only; dropped once the headers it stands in
// for become compilable under the seam (see each note).
//
// The Windows block above pulls in the whole GUI-header chain (Notepad_plus.h
// -> every dialog header, Notepad_plus_Window.h, DocTabView.h ->
// ScintillaEditView.h -> its 7000-line header, UserDefineDialog.h ->
// ColourPicker/TabBar, VerticalFileSwitcher.h, fileBrowser.h -> TreeView,
// functionListPanel.h, Parameters.h -> WinControls/*, NppDarkMode.h,
// ReadDirectoryChanges.h/ReadFileChanges.h). Those headers are not compilable
// on Linux: their inline bodies use the WM_*/TCM_*/TB_*/LVS_*/TVS_* constants
// the seam deliberately leaves undefined and call seam-marked Win32
// functions. The logic of this translation unit (the whole Notepad_plus
// file-command layer: open/save/close, sessions, rename, monitoring) is
// written against that surface, so what it needs from the excluded headers
// is redeclared below with the exact spelling and signature of the original.
// The definitions stay in the original .cpp files, so no duplicate symbols
// arise; this translation unit is syntax-check-only until then (a link needs
// the real definitions, or the link doubles of port/tests/t_nppio.cpp).
//
// NppConstants.h cannot be included either, because of the KNOWN LIMIT
// recorded in Utf8_16.h: NppConstants.h and Utf8_16.h each define "enum
// UniMode", and Buffer.h (needed for Buffer/FileManager) brings Utf8_16.h, so
// the few constants this module needs are declared below with the same
// spellings and values, each marked with its origin.
// =========================================================================

// Linux port: the portable branches below need std::filesystem for the
// backup-file move/copy helpers.
#include <filesystem>

// ---- NppConstants.h constants, verbatim (same reason as Buffer.h's Linux
// block: NppConstants.h itself cannot be included here because of the enum
// UniMode collision with Utf8_16.h). Drop in favour of the real header when
// it becomes seam-compilable alongside Buffer.h. ---------------------------
#ifndef MODEVENTMASK_OFF
inline constexpr int MODEVENTMASK_OFF = 0;
#endif
#ifndef TAB_QUITONEMPTY
inline constexpr int TAB_QUITONEMPTY = 0x0200; // 0000 0010 0000 0000
#endif

// ScintillaEditView.h's marker constant (this module adds the bookmarks of a
// loaded session through SCI_MARKERADD).
#ifndef MARK_BOOKMARK
inline constexpr int MARK_BOOKMARK = 20;
#endif

// ---- Notepad_plus.h's WindowStatus enum, verbatim. Drop in favour of the
// real header when Notepad_plus.h becomes seam-compilable. -----------------
enum WindowStatus
{
	WindowMainActive = 0x01,
	WindowSubActive = 0x02,
	WindowBothActive = 0x03, // little helper shortcut
};

// ---- NppConstants.h enums, verbatim (see the block comment above). --------
enum ChangeDetect
{
	cdDisabled = 0x00,
	cdEnabled4AllFiles = 0x01,
	cdEnabled4CurrentFile = 0x02,
	cdAutoUpdate = 0x04,
	cdGo2end = 0x08
};

enum BackupFeature
{
	bak_none,
	bak_simple,
	bak_verbose
};

enum MultiInstSetting
{
	monoInst,
	multiInstOnSession,
	multiInst
};

// ---- Win32 value constants the portable branches compare against (SDK
// values; the seam deliberately leaves them undefined -- same precedent as
// Buffer.cpp's Linux block). ----------------------------------------------
#ifndef ERROR_SUCCESS
#define ERROR_SUCCESS 0L
#endif
#ifndef NO_ERROR
#define NO_ERROR 0L
#endif
#ifndef MB_OK
#define MB_OK 0x00000000L
#endif
#ifndef MB_OKCANCEL
#define MB_OKCANCEL 0x00000001L
#endif
#ifndef MB_YESNO
#define MB_YESNO 0x00000004L
#endif
#ifndef MB_YESNOCANCEL
#define MB_YESNOCANCEL 0x00000003L
#endif
#ifndef MB_APPLMODAL
#define MB_APPLMODAL 0x00000000L
#endif
#ifndef MB_ICONWARNING
#define MB_ICONWARNING 0x00000030L
#endif
#ifndef MB_ICONSTOP
#define MB_ICONSTOP 0x00000010L
#endif
#ifndef MB_ICONERROR
#define MB_ICONERROR 0x00000010L
#endif
#ifndef MB_ICONQUESTION
#define MB_ICONQUESTION 0x00000020L
#endif
#ifndef MB_ICONEXCLAMATION
#define MB_ICONEXCLAMATION 0x00000030L
#endif
#ifndef IDOK
#define IDOK 1
#endif
#ifndef IDCANCEL
#define IDCANCEL 2
#endif
#ifndef IDYES
#define IDYES 6
#endif
#ifndef IDNO
#define IDNO 7
#endif
#ifndef IDRETRY
#define IDRETRY 10
#endif
#ifndef IDIGNORE
#define IDIGNORE 5
#endif

// shellapi.h's tray-icon operation value (the seam leaves the NIM_* constants
// undefined; trayIconControler.h's REMOVE alias expands to it at the call
// sites below).
#ifndef NIM_DELETE
#define NIM_DELETE 2
#endif

// ---- Value and class types shadowing Parameters.h, ScintillaEditView.h,
// Notepad_plus.h, Notepad_plus_Window.h, UserDefineDialog.h,
// VerticalFileSwitcher.h, fileBrowser.h, functionListPanel.h and
// PluginsManager.h (see the block comment above for why those headers are
// not includable). Only the members this translation unit touches are
// declared, with the exact spelling and signature of the original, so the
// call sites below stay byte-identical to the Windows build. The shadows
// must be dropped in favour of the real headers once those become
// seam-compilable. ---------------------------------------------------------

// Parameters.h, verbatim.
struct LangMenuItem final
{
	LangType _langType = L_TEXT;
	int _cmdID = -1;
	std::wstring _langName;

	explicit LangMenuItem(LangType lt, int cmdID = 0, const std::wstring& langName = L"") noexcept
		: _langType(lt), _cmdID(cmdID), _langName(langName) {}

	bool operator<(const LangMenuItem& rhs) const
	{
		static const auto& loc = std::locale::classic();
		std::wstring lhs_lang(this->_langName.length(), L'\0'), rhs_lang(rhs._langName.length(), L'\0');
		std::transform(this->_langName.begin(), this->_langName.end(), lhs_lang.begin(), [](auto c) { return std::tolower(c, loc); });
		std::transform(rhs._langName.begin(), rhs._langName.end(), rhs_lang.begin(), [](auto c) { return std::tolower(c, loc); });
		return lhs_lang < rhs_lang;
	}
};

// Parameters.h, verbatim (Position comes from Buffer.h's Linux block).
struct sessionFileInfo : public Position
{
	sessionFileInfo(const wchar_t* fn, const wchar_t* ln, int encoding, bool userReadOnly, bool isPinned, bool isUntitleTabRenamed, const Position& pos, const wchar_t* backupFilePath, FILETIME originalFileLastModifTimestamp, const MapPosition& mapPos) noexcept
		: Position(pos), _fileName(fn ? fn : L""), _langName(ln ? ln : L"")
		, _encoding(encoding), _isUserReadOnly(userReadOnly), _isPinned(isPinned)
		, _isUntitledTabRenamed(isUntitleTabRenamed), _backupFilePath(backupFilePath ? backupFilePath : L"")
		, _originalFileLastModifTimestamp(originalFileLastModifTimestamp), _mapPos(mapPos)
	{}

	explicit sessionFileInfo(const std::wstring& fn) noexcept : _fileName(fn) {}

	std::wstring _fileName;
	std::wstring _langName;
	std::vector<size_t> _marks;
	std::vector<size_t> _foldStates;
	int _encoding = -1;
	bool _isUserReadOnly = false;
	bool _isMonitoring = false;
	int _individualTabColour = -1;
	bool _isRTL = false;
	bool _isWordWrap = false;
	bool _isPinned = false;
	bool _isUntitledTabRenamed = false;
	std::wstring _backupFilePath;
	FILETIME _originalFileLastModifTimestamp {};

	MapPosition _mapPos;
};

// Parameters.h, verbatim.
struct FileBrowserRootsInfo
{
	std::wstring _root;
	std::unordered_set<std::wstring> _expandedPaths;

	FileBrowserRootsInfo(const std::wstring& root) : _root(root) {}
};

// Parameters.h, verbatim.
struct Session
{
	size_t nbMainFiles() const { return _mainViewFiles.size(); }
	size_t nbSubFiles() const { return _subViewFiles.size(); }
	size_t _activeView = 0;
	size_t _activeMainIndex = 0;
	size_t _activeSubIndex = 0;
	bool _includeFileBrowser = false;
	std::wstring _fileBrowserSelectedItem;
	std::vector<sessionFileInfo> _mainViewFiles;
	std::vector<sessionFileInfo> _subViewFiles;
	std::vector<FileBrowserRootsInfo> _fileBrowserRoots;
};

// Parameters.h's LargeFileRestriction, verbatim (the members this module
// reads).
struct LargeFileRestriction final
{
	int64_t _largeFileSizeDefInByte = 0;
	bool _isEnabled = true;
	bool _deactivateWordWrap = true;
	bool _allowBraceMatch = false;
	bool _allowAutoCompletion = false;
	bool _allowSmartHilite = false;
	bool _allowClickableLink = false;
	bool _suppress2GBWarning = false;
};

// Parameters.h's NppGUI: only the members this translation unit touches, with
// the exact spellings and default values of the original (the definitions
// stay in Parameters.cpp).
struct NppGUI final
{
	int _tabStatus = 0;
	int _fileAutoDetection = cdEnabled4CurrentFile;
	bool _rememberLastSession = true;
	bool _keepSessionAbsentFileEntries = false;
	bool _isCmdlineNosessionActivated = false;
	bool _saveAllConfirm = true;
	bool _setSaveDlgExtFiltToAllTypes = false;
	std::vector<LangMenuItem> _excludedLangList;
	BackupFeature _backup = bak_none;
	bool _useDir = false;
	std::wstring _backupDir;
	std::wstring _definedSessionExt;
	std::wstring _definedWorkspaceExt;
	MultiInstSetting _multiInstSetting = monoInst;
	bool _isFullReadOnly = false;
	bool _isFullReadOnlySavingForbidden = false;
	bool _isSnapshotMode = true;
	LargeFileRestriction _largeFileRestriction;

	bool isSnapshotMode() const { return _isSnapshotMode && _rememberLastSession && !_isCmdlineNosessionActivated; }
};

// Parameters.h's ScintillaViewParams: only the members this module reads.
struct ScintillaViewParams
{
	bool _doWrapByDefault = false;
	bool _isChangeHistoryMarginEnabled = false;
	bool _isChangeHistoryIndicatorEnabled = false;
};

// Parameters.h's UserLangContainer: only the members this module reads.
class UserLangContainer final
{
public:
	const wchar_t* getName() const;
	const wchar_t* getExtention() const;

private:
	UserLangContainer() = default;
};

// Parameters.h's LexerStyler/LexerStylerArray: only the members this module
// reads.
class LexerStyler
{
public:
	const wchar_t* getLexerUserExt() const;
};

struct LexerStylerArray
{
	LexerStyler* getLexerStylerByName(const wchar_t* lexerName);
};

// localization.h's NativeLangSpeaker: only the members this module calls.
// localization.h itself cannot be included here: its local string2wstring
// declarations collide with Common.h's (recorded in localization.h).
class NativeLangSpeaker
{
public:
	std::wstring getNativeLangMenuString(int itemID, const std::wstring& inCaseOfFailureStr = L"", bool removeMarkAnd = false) const;
	bool getMsgBoxLang(const char* msgBoxTagName, std::wstring& title, std::wstring& message) const;
	std::wstring getLocalizedStrFromID(const char* strID, const std::wstring& defaultString) const;
	int messageBox(const char* msgBoxTagName, HWND hWnd, const wchar_t* defaultMessage, const wchar_t* defaultTitle, int msgBoxType, int intInfo = 0, const wchar_t* strInfo = nullptr) const;
	bool isRTL() const;
	bool isEditZoneRTL() const;
};

// NppDarkMode.h is not seam-compilable (WM_USER / LPCHOOSECOLORW); only the
// dark message box is used here.
namespace NppDarkMode
{
	int darkMessageBoxW(HWND hWnd, LPCWSTR lpText, LPCWSTR lpCaption, UINT uType);
}

// DocTabView.h (via TabBar.h): only the members this module calls.
class DocTabView
{
public:
	BufferID findBufferByName(const wchar_t* fullfilename);
	int getIndexByBuffer(BufferID id);
	BufferID getBufferByIndex(size_t index);
	static void setIndividualTabColour(BufferID bufferId, int colorId);
	size_t nbItem() const;
	int getCurrentTabIndex() const;
};

// ScintillaEditView.h: only the members this module calls. The SCI_*
// dispatcher is the real signature; Scintilla's GTK backend is built in this
// repo, so the SCI_* calls are not a Win32 dependency.
class ScintillaEditView
{
public:
	LRESULT execute(UINT Msg, WPARAM wParam = 0, LPARAM lParam = 0) const;
	std::wstring getLine(size_t lineNumber) const;
	void saveCurrentPos();
	void restoreCurrentPosPreStep();
	BufferID getCurrentBufferID() const;
	Buffer* getCurrentBuffer() const;
	void wrap(bool willBeWrapped = true);
	void changeTextDirection(bool isRTL);
	void syncFoldStateWith(const std::vector<size_t>& lineStateVectorNew);
};

// PluginsManager.h: only the broadcast notify this module calls.
class PluginsManager
{
public:
	void notify(const SCNotification* notification);
};

// lastRecentFileList.h: only the members this module calls.
class LastRecentFileList
{
public:
	void add(const wchar_t* fn);
	void remove(const wchar_t* fn);
	void remove(size_t index);
};

// UserDefineDialog.h's StringDlg (it lives there, not in lesDlgs.h): only the
// members this module calls.
class StringDlg
{
public:
	void init(HINSTANCE hInst, HWND parent, const wchar_t* title, const wchar_t* staticName, const wchar_t* text2Set, int txtLen = 0, const wchar_t* restrictedChars = nullptr, bool bGotoCenter = false);
	intptr_t doDialog();
};

// WinControls/Preference/preferenceDlg.h: only the member this module calls
// (setChecked is StaticDialog's, exact signature).
class PreferenceDlg
{
public:
	struct MiscSubDlg
	{
		void setChecked(int checkControlID, bool checkOrNot = true) const;
	};

	MiscSubDlg _miscSubDlg;
};

// VerticalFileSwitcher.h, ProjectPanel, fileBrowser.h, functionListPanel.h:
// only the members this module calls.
class VerticalFileSwitcher
{
public:
	int newItem(BufferID bufferID, int iView);
	int closeItem(BufferID bufferID, int iView);
	void reload();
};

class ProjectPanel
{
public:
};

class FileBrowser
{
public:
	bool isClosed() const;
	std::wstring getSelectedItemPath() const;
	std::vector<std::wstring> getExpandedPathsFromFaW() const;
	std::vector<std::wstring> getRoots() const;
};

class FunctionListPanel
{
public:
	bool isClosed() const;
	bool isVisible() const;
	void reload();
};

// Notepad_plus_Window.h: only the members this module calls (they are
// Window's, exact signatures).
class Notepad_plus_Window
{
public:
	HWND getHSelf() const;
	HINSTANCE getHinst() const;
	bool isPrelaunch() const;
};

// Notepad_plus.h: only the members this translation unit touches. The
// methods defined in NppIO.cpp are declared with the exact signatures of the
// original header (including the default arguments); the other members stay
// out-of-line definitions of their own .cpp files.
class MatchedFileNameProgress;

class Notepad_plus
{
public:
	// ---- Notepad_plus.h members, exact declarations ----
	BufferID doOpen(const std::wstring& fileName, bool isRecursive = false, bool isReadOnly = false, int encoding = -1, const wchar_t* backupFileName = NULL, FILETIME fileNameTimestamp = {});
	bool doReload(BufferID id, bool alert = true);
	bool doSave(BufferID, const wchar_t* filename, bool isSaveCopy = false);
	void doClose(BufferID, int whichOne, bool doDeleteBackup = false);

	void fileOpen();
	void fileNew();
	bool fileReload();
	bool fileClose(BufferID id = BUFFER_INVALID, int curView = -1);
	bool fileCloseAll(bool doDeleteBackup, bool isSnapshotMode = false);
	bool fileCloseAllButCurrent();
	void fileCloseAllButPinned();
	bool fileCloseAllGiven(const std::vector<BufferViewInfo>& krvecBuffer);
	bool fileCloseAllToLeft();
	bool fileCloseAllToRight();
	bool fileCloseAllUnchanged();
	bool fileSave(BufferID id = BUFFER_INVALID);
	bool fileSaveAllConfirm();
	bool fileSaveAll();
	bool fileSaveSpecific(const std::wstring& fileNameToSave);
	bool fileSaveAs(BufferID id = BUFFER_INVALID, bool isSaveCopy = false);
	bool fileDelete(BufferID id = BUFFER_INVALID);
	bool fileRename(BufferID id = BUFFER_INVALID);
	bool fileRenameUntitledPluginAPI(BufferID id, const wchar_t* tabNewName);
	bool useFirstLineAsTabName(BufferID id);
	void unPinnedForAllBuffers();
	bool isFileSession(const wchar_t* filename);
	bool isFileWorkspace(const wchar_t* filename);
	void saveSession(const Session& session);
	void saveCurrentSession();
	void getCurrentOpenedFiles(Session& session, bool includeUntitledDoc = false);
	bool fileLoadSession(const wchar_t* fn = nullptr);
	const wchar_t* fileSaveSession(size_t nbFile, wchar_t** fileNames, const wchar_t* sessionFile2save, bool includeFileBrowser = false);
	const wchar_t* fileSaveSession(size_t nbFile = 0, wchar_t** fileNames = nullptr);
	void loadLastSession();
	bool loadSession(Session& session, bool isSnapshotMode = false, const wchar_t* userCreatedSessionName = nullptr);
	size_t getNbDirtyBuffer(int view);
	std::wstring exts2Filters(const std::wstring& exts, int maxExtsLen = -1) const;
	int setFileOpenSaveDlgFilters(CustomFileDialog& fDlg, bool showAllExt, int langType = -1);
	void command(int id);

	bool switchToFile(BufferID buffer);
	int getHtmlXmlEncoding(const wchar_t* fileName) const;
	void showView(int whichOne);
	bool viewVisible(int whichOne);
	void hideView(int whichOne);
	bool bothActive() { return (_mainWindowStatus & WindowBothActive) == WindowBothActive; }
	int currentView() { return _activeView; }
	int otherView() { return (_activeView == MAIN_VIEW ? SUB_VIEW : MAIN_VIEW); }
	bool canHideView(int whichOne);
	bool isEmpty();
	int switchEditViewTo(int gid);
	void loadBufferIntoView(BufferID id, int whichOne, bool dontClose = false);
	bool activateBuffer(BufferID id, int whichOne, bool forceApplyHilite = false);
	int doSaveOrNot(const wchar_t* fn, bool isMulti = false);
	int doDeleteOrNot(const wchar_t* fn);
	int doSaveAll();
	void checkDocState();
	void checkSyncState();
	void checkModifiedDocument(bool bCheckOnlyCurrentBuffer);
	void getMatchedFileNames(const wchar_t* dir, size_t level, const std::vector<std::wstring>& patterns, std::vector<std::wstring>& fileNames, bool isRecursive, bool isInHiddenDir, MatchedFileNameProgress* progress = nullptr);
	void launchProjectPanel(int cmdID, ProjectPanel** pProjPanel, int panelID);
	void launchFileBrowser(const std::vector<std::wstring>& folders, const std::wstring& selectedItemPath, bool fromScratch = false, std::vector<FileBrowserRootsInfo>* pFileBrowserRoots = nullptr);
	std::wstring getLangDesc(LangType langType, bool getName = false);
	LangType menuID2LangType(int cmdID);
	int getLangFromMenuName(const wchar_t* langName);
	void monitoringStartOrStopAndUpdateUI(Buffer* pBuf, bool isStarting);
	void createMonitoringThread(Buffer* pBuf);
	void clearChangesHistory(int iView);
	bool removeBufferFromView(BufferID id, int whichOne);
	Buffer* getCurrentBuffer();

	static DWORD WINAPI monitorFileOnChange(void* params);
	struct MonitorInfo final
	{
		MonitorInfo(Buffer* buf, HWND nppHandle) : _buffer(buf), _nppHandle(nppHandle) {}
		Buffer* _buffer = nullptr;
		HWND _nppHandle = nullptr;
	};

	// ---- Notepad_plus.h data members this translation unit touches ----
	Notepad_plus_Window* _pPublicInterface = nullptr;
	DocTabView _mainDocTab;
	DocTabView _subDocTab;
	DocTabView* _pDocTab = nullptr;
	DocTabView* _pNonDocTab = nullptr;
	ScintillaEditView _subEditView;
	ScintillaEditView _mainEditView;
	ScintillaEditView* _pEditView = nullptr;
	PluginsManager _pluginsManager;
	NativeLangSpeaker _nativeLangSpeaker;
	LastRecentFileList _lastRecentFileList;
	PreferenceDlg _preference;
	trayIconControler* _pTrayIco = nullptr;
	VerticalFileSwitcher* _pDocumentListPanel = nullptr;
	ProjectPanel* _pProjectPanel_1 = nullptr;
	FileBrowser* _pFileBrowser = nullptr;
	FunctionListPanel* _pFuncList = nullptr;
	UCHAR _mainWindowStatus = 0;
	int _activeView = MAIN_VIEW;
	bool _isAttemptingCloseOnQuit = false;
	bool _linkTriggered = true;
	bool _isFolding = false;
	bool _isFileOpening = false;
	bool _isAdministrator = false;

private:
	Notepad_plus() = default;
};

// Parameters.h: only the members this module calls.
class NppParameters final
{
public:
	static NppParameters& getInstance();

	NppGUI& getNppGUI();
	const Session& getSession() const;
	bool loadSession(Session& session, const wchar_t* sessionFileName, const bool bSuppressErrorMsg = false);
	void writeSession(const Session& session, const wchar_t* fileName = nullptr);
	void setWorkSpaceFilePath(int i, const wchar_t* wsFile);
	void setLoadedSessionFilePath(const std::wstring& loadedSessionFilePath);
	bool isMonitoringMode() const;
	unsigned long getScintillaModEventMask() const;
	const ScintillaViewParams& getSVP() const;
	Lang* getLangFromIndex(size_t i) const;
	LexerStylerArray& getLStylerArray();
	size_t getNbUserLang() const;
	UserLangContainer* getULCFromIndex(size_t i);
	NativeLangSpeaker* getNativeLangSpeaker();
	bool theWarningHasBeenGiven() const;
	void setTheWarningHasBeenGiven(bool isEnabled);
	bool isPlaceHolderEnabled() const;
	bool isEndSessionCritical() const;
	void safeWow64EnableWow64FsRedirection(BOOL Wow64FsEnableRedirection);

private:
	NppParameters() = default;
};
#endif

#ifndef _WIN32
// Linux port block, part 2 -- portable helpers for the Win32 value idioms and
// path/string calls of this module. The Windows branches keep the original
// calls byte-identical; these only serve the #else branches (same layout as
// the Buffer.cpp adoption).
namespace // anonymous
{
	// wcscpy_s()/wcsncpy_s(..., _TRUNCATE): bounded copies that always
	// NUL-terminate and keep the valid prefix on truncation.
	[[maybe_unused]] void nppioCopyTrunc(wchar_t* dest, size_t destSize, const wchar_t* src, size_t count = static_cast<size_t>(-1))
	{
		if (!dest || destSize == 0)
			return;
		size_t srcLen = std::wcslen(src);
		if (count != static_cast<size_t>(-1) && count < srcLen)
			srcLen = count;
		if (srcLen >= destSize)
			srcLen = destSize - 1; // _TRUNCATE keeps the valid prefix
		std::wcsncpy(dest, src, srcLen);
		dest[srcLen] = L'\0';
	}

	// GetFullPathName(): resolves a relative path against the current working
	// directory without touching the disk (Windows does the same); the return
	// contract is the Win32 one (length in wchar_t of the copied string, the
	// required buffer size when the buffer is too small, 0 on failure).
	[[maybe_unused]] DWORD nppioGetFullPathName(const wchar_t* fileName, DWORD nBufferLength, wchar_t* buffer)
	{
		std::error_code ec;
		std::filesystem::path resolved = std::filesystem::absolute(std::filesystem::path(fileName), ec).lexically_normal();
		if (ec)
			resolved = std::filesystem::path(fileName);
		// POSIX paths are byte strings; the same UTF-8 decode used everywhere
		// else widens them (Common.h's string2wstring).
		std::wstring resolvedW = string2wstring(resolved.string(), CP_UTF8);
		if (resolvedW.size() + 1 > nBufferLength)
			return static_cast<DWORD>(resolvedW.size() + 1); // required size, buffer untouched
		std::wcsncpy(buffer, resolvedW.c_str(), resolvedW.size() + 1);
		return static_cast<DWORD>(resolvedW.size());
	}

	// GetLongPathName(): short (8.3) names are a FAT/Win32 concept; POSIX
	// paths have none, so the input is already the long form and the call is
	// the identity Windows performs for paths without short names (same rule
	// as the Buffer.cpp port).
	[[maybe_unused]] DWORD nppioGetLongPathName(const wchar_t* path, wchar_t* longPath, DWORD cchBuffer)
	{
		if (longPath != path)
			nppioCopyTrunc(longPath, cchBuffer, path);
		return static_cast<DWORD>(std::wcslen(path));
	}

	// GetModuleFileName(NULL, ...): the executable path of this process
	// (/proc/self/exe on Linux), answering the same "length in TCHARs"
	// contract; an overlong path is kept as a valid truncated prefix.
	[[maybe_unused]] DWORD nppioGetModuleFileName(wchar_t* buffer, DWORD nSize)
	{
		if (!buffer || nSize == 0)
			return 0;
		char exePath[4096]{};
		const ssize_t len = ::readlink("/proc/self/exe", exePath, sizeof(exePath) - 1);
		if (len <= 0)
			return 0;
		exePath[len] = '\0';
		const std::wstring exePathW = string2wstring(exePath, CP_UTF8);
		nppioCopyTrunc(buffer, nSize, exePathW.c_str());
		return static_cast<DWORD>(std::wcslen(buffer));
	}

	// PathFindFileName(): skips past the last path separator; both separators
	// are accepted because the port may still carry Windows-style paths
	// (Buffer.cpp's helper documents the same rule).
	[[maybe_unused]] wchar_t* nppioPathFindFileName(const wchar_t* path)
	{
		const wchar_t* lastSep = nullptr;
		for (const wchar_t* p = path; *p; ++p)
			if (*p == L'\\' || *p == L'/')
				lastSep = p;
		return const_cast<wchar_t*>(lastSep ? lastSep + 1 : path);
	}

	// PathFindExtension(): the dot of the last component, or the terminator.
	[[maybe_unused]] wchar_t* nppioPathFindExtension(const wchar_t* path)
	{
		const wchar_t* base = nppioPathFindFileName(path);
		const wchar_t* dot = nullptr;
		for (const wchar_t* p = base; *p; ++p)
			if (*p == L'.')
				dot = p;
		return const_cast<wchar_t*>(dot ? dot : path + std::wcslen(path));
	}

	// PathRemoveFileSpec(): over the in-place wchar_t buffer (the std::wstring
	// overload is Common.h's pathRemoveFileSpec, which this wraps and copies
	// back; the operation only shortens the path, so the buffer stays valid).
	[[maybe_unused]] void nppioPathRemoveFileSpec(wchar_t* path)
	{
		std::wstring dir = path;
		pathRemoveFileSpec(dir);
		nppioCopyTrunc(path, std::wcslen(path) + 1, dir.c_str());
	}

	// _wcsicmp(): case-insensitive compare in the current C locale's case
	// folding (POSIX wcscasecmp; same rule the Buffer.cpp port uses).
	[[maybe_unused]] int nppioWcsicmp(const wchar_t* a, const wchar_t* b)
	{
		return ::wcscasecmp(a, b);
	}

	// ReplaceFile() and MoveFileExW(..., MOVEFILE_REPLACE_EXISTING): both
	// leave the destination carrying the source's content. POSIX rename() is
	// exactly that atomic replace; a cross-device backup directory falls back
	// to copy + delete, which is what MOVEFILE_COPY_ALLOWED does on Windows.
	[[maybe_unused]] bool nppioReplaceOrMoveFile(const std::wstring& source, const std::wstring& destination)
	{
		std::error_code ec;
		std::filesystem::rename(std::filesystem::path(source), std::filesystem::path(destination), ec);
		if (!ec)
			return true;
		if (ec == std::errc::cross_device_link)
		{
			std::filesystem::copy_file(std::filesystem::path(source), std::filesystem::path(destination), std::filesystem::copy_options::overwrite_existing, ec);
			if (!ec)
			{
				std::filesystem::remove(std::filesystem::path(source), ec);
				return !ec;
			}
		}
		return false;
	}

	// CopyFileExW(..., COPY_FILE_NO_BUFFERING) at this module's call site: the
	// callback/cancel plumbing has no user there (the callback pointers are
	// null and the cancel flag is never set), so a plain overwrite copy
	// answers the same visible contract.
	[[maybe_unused]] bool nppioCopyFileEx(const std::wstring& source, const std::wstring& destination)
	{
		std::error_code ec;
		const bool copied = std::filesystem::copy_file(std::filesystem::path(source), std::filesystem::path(destination), std::filesystem::copy_options::overwrite_existing, ec);
		return copied && !ec;
	}

	// SHCreateDirectory(): creates all the missing intermediate directories
	// (SHCreateDirectory's documented behaviour).
	[[maybe_unused]] bool nppioCreateDirectoryTree(const std::wstring& dirPath)
	{
		std::error_code ec;
		std::filesystem::create_directories(std::filesystem::path(dirPath), ec);
		return !ec;
	}
} // anonymous namespace
#endif // _WIN32

using namespace std;

// https://docs.microsoft.com/en-us/windows/desktop/FileIO/naming-a-file
// Reserved characters:  < > : " / \ | ? * tab  
//  ("tab" is not in the official list, but it is good to avoid it)
const std::wstring filenameReservedChars = L"<>:\"/\\|\?*\t";

DWORD WINAPI Notepad_plus::monitorFileOnChange(void * params)
{
#ifdef _WIN32
	MonitorInfo *monitorInfo = static_cast<MonitorInfo *>(params);
	Buffer *buf = monitorInfo->_buffer;
	HWND h = monitorInfo->_nppHandle;

	const wchar_t* fullFileName = buf->getFullPathName();

	//The folder to watch :
	wchar_t folderToMonitor[MAX_PATH]{};
	wcscpy_s(folderToMonitor, fullFileName);

	::PathRemoveFileSpecW(folderToMonitor);
	
	const DWORD dwNotificationFlags = FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_FILE_NAME | FILE_NOTIFY_CHANGE_SIZE;

	// Create the monitor and add directory to watch.
	CReadDirectoryChanges dirChanges;
	dirChanges.AddDirectory(folderToMonitor, true, dwNotificationFlags);

	CReadFileChanges fileChanges;
	fileChanges.AddFile(fullFileName, FILE_NOTIFY_CHANGE_LAST_WRITE | FILE_NOTIFY_CHANGE_SIZE);

	HANDLE changeHandles[] = { buf->getMonitoringEvent(), dirChanges.GetWaitHandle() };

	bool toBeContinued = true;

	while (toBeContinued)
	{
		DWORD waitStatus = ::WaitForMultipleObjects(_countof(changeHandles), changeHandles, FALSE, 250);
		switch (waitStatus)
		{
			case WAIT_OBJECT_0 + 0:
			// Mutex was signaled. User removes this folder or file browser is closed
			{
				toBeContinued = false;
			}
			break;

			case WAIT_OBJECT_0 + 1:
			// We've received a notification in the queue.
			{
				bool bDoneOnce = false;
				DWORD dwAction = 0;
				wstring fn;
				// Process all available changes, ignore User actions
				while (dirChanges.Pop(dwAction, fn))
				{
					// Fix monitoring files which are under root problem
					size_t pos = fn.find(L"\\\\");
					if (pos == 2)
						fn.replace(pos, 2, L"\\");

					if (wcscmp(fullFileName, fn.c_str()) == 0)
					{
						if (dwAction == FILE_ACTION_MODIFIED)
						{
							if (!bDoneOnce)
							{
								::PostMessage(h, NPPM_INTERNAL_RELOADSCROLLTOEND, reinterpret_cast<WPARAM>(buf), 0);
								bDoneOnce = true;
								Sleep(250);	// Limit refresh rate
							}
						}
						else if ((dwAction == FILE_ACTION_REMOVED) || (dwAction == FILE_ACTION_RENAMED_OLD_NAME))
						{
							// File is deleted or renamed - quit monitoring thread and close file
							::PostMessage(h, NPPM_INTERNAL_STOPMONITORING, reinterpret_cast<WPARAM>(buf), 0);
						}
					}
				}
			}
			break;

			case WAIT_TIMEOUT:
			{
				if (fileChanges.DetectChanges())
					::PostMessage(h, NPPM_INTERNAL_RELOADSCROLLTOEND, reinterpret_cast<WPARAM>(buf), 0);
			}
			break;

			case WAIT_IO_COMPLETION:
				// Nothing to do.
			break;
		}
	}

	// Just for sample purposes. The destructor will
	// call Terminate() automatically.
	dirChanges.Terminate();
	fileChanges.Terminate();
	delete monitorInfo;
	return ERROR_SUCCESS;
#else
	// Linux port: no ReadDirectoryChanges/ReadFileChanges on this platform, and
	// the change-watcher decision is documented here rather than left implicit:
	// the notification target (PostMessage of NPPM_INTERNAL_RELOADSCROLLTOEND /
	// NPPM_INTERNAL_STOPMONITORING into the Notepad++ window proc) has no Linux
	// receiver yet -- the message-port shim is still to be built (PORT-PLAN.md,
	// platform/ "message port"), and the shutdown signal this loop waits on is
	// Buffer::getMonitoringEvent(), which Buffer.h's Linux port documents as a
	// null handle with "nothing to signal" until that same work lands. An
	// inotify watcher (PORT-PLAN.md, platform/ "file watch (inotify)") could be
	// built today, but it would detect real events and then have no honest way
	// to deliver them, so the watcher is NOT faked here: the thread body does
	// nothing, invents no file-change events, and exits -- the same answer
	// Windows gives when the directory watch cannot be created and every wait
	// times out with no notification queued. The MonitorInfo the caller
	// allocated is owned by this thread on Windows and is released here too.
	(void)params;
	return ERROR_SUCCESS;
#endif
}

static bool resolveLinkFile(std::wstring& linkFilePath)
{
	// upperize for the following comparison because the ends_with is case sensitive unlike the Windows OS filesystem
	std::wstring linkFilePathUp = linkFilePath;
	std::transform(linkFilePathUp.begin(), linkFilePathUp.end(), linkFilePathUp.begin(),
		[](wchar_t ch) { return std::towupper(ch); });
	if (!linkFilePathUp.ends_with(L".LNK"))
		return false; // we will not check the renamed shortcuts like "file.lnk.txt"

	bool isResolved = false;

#ifdef _WIN32
	IShellLink* psl = nullptr;
	wchar_t targetFilePath[MAX_PATH]{};
	WIN32_FIND_DATA wfd{};

	HRESULT hres = CoInitialize(NULL);
	if (SUCCEEDED(hres))
	{
		hres = CoCreateInstance(CLSID_ShellLink, NULL, CLSCTX_INPROC_SERVER, IID_IShellLink, reinterpret_cast<LPVOID*>(&psl));
		if (SUCCEEDED(hres))
		{
			IPersistFile* ppf = nullptr;
			hres = psl->QueryInterface(IID_IPersistFile, reinterpret_cast<void**>(&ppf));
			if (SUCCEEDED(hres))
			{
				// Load the shortcut. 
				hres = ppf->Load(linkFilePath.c_str(), STGM_READ);
				if (SUCCEEDED(hres) && hres != S_FALSE)
				{
					// Resolve the link. 
					hres = psl->Resolve(NULL, 0);
					if (SUCCEEDED(hres) && hres != S_FALSE)
					{
						// Get the path to the link target. 
						hres = psl->GetPath(targetFilePath, MAX_PATH, &wfd, SLGP_SHORTPATH);
						if (SUCCEEDED(hres) && hres != S_FALSE)
						{
							linkFilePath = targetFilePath;
							isResolved = true;
						}
					}
				}
				ppf->Release();
			}
			psl->Release();
		}
		CoUninitialize();
	}
#endif

#ifndef _WIN32
	// Linux port: .lnk shell shortcuts are a Windows-only concept and there is
	// no IShellLink to resolve with, so the honest answer is the one Windows
	// gives when the shortcut cannot be resolved: no resolution, the path is
	// left unchanged (isResolved stays false).
#endif

	return isResolved;
}

BufferID Notepad_plus::doOpen(const wstring& fileName, bool isRecursive, bool isReadOnly, int encoding, const wchar_t *backupFileName, FILETIME fileNameTimestamp)
{
	const rsize_t longFileNameBufferSize = MAX_PATH;
	if (fileName.size() >= longFileNameBufferSize - 1)
		return BUFFER_INVALID;

	wstring targetFileName = fileName;
	bool isResolvedLinkFileName = resolveLinkFile(targetFileName);

	bool isRawFileName;
	if (isResolvedLinkFileName)
		isRawFileName = false;
	else
		isRawFileName = isWin32NamespacePrefixedFileName(fileName);

	if (isUnsupportedFileName(isResolvedLinkFileName ? targetFileName : fileName))
	{
		// TODO:
		// for the raw filenames we can allow even the usually unsupported filenames in the future,
		// but not now as it is not fully supported by the Notepad++ COM IFileDialog based Open/SaveAs dialogs
		//if (isRawFileName)
		//{
		//	int answer = _nativeLangSpeaker.messageBox("OpenNonconformingWin32FileName",
		//		_pPublicInterface->getHSelf(),
		//		L"You are about to open a file with unusual filename:\n\"$STR_REPLACE$\"",
		//		L"Open Nonconforming Win32-Filename",
		//		MB_OKCANCEL | MB_ICONWARNING | MB_APPLMODAL,
		//		0,
		//		isResolvedLinkFileName ? targetFileName.c_str() : fileName.c_str());
		//	if (answer != IDOK)
		//		return BUFFER_INVALID; // aborted by user
		//}
		//else
		//{
			// unsupported, use the existing Notepad++ file dialog to report
			_nativeLangSpeaker.messageBox("OpenFileError",
				_pPublicInterface->getHSelf(),
				L"Cannot open file \"$STR_REPLACE$\".",
				L"ERROR",
				MB_OK,
				0,
				isResolvedLinkFileName ? targetFileName.c_str() : fileName.c_str());
			return BUFFER_INVALID;
		//}
	}

	//If [GetFullPathName] succeeds, the return value is the length, in TCHARs, of the string copied to lpBuffer, not including the terminating null character.
	//If the lpBuffer buffer is too small to contain the path, the return value [of GetFullPathName] is the size, in TCHARs, of the buffer that is required to hold the path and the terminating null character.
	//If [GetFullPathName] fails for any other reason, the return value is zero.

	NppParameters& nppParam = NppParameters::getInstance();
	wchar_t longFileName[longFileNameBufferSize] = { 0 };

	if (isRawFileName)
	{
		// use directly the raw file name, skip the GetFullPathName WINAPI and alike...)
#ifndef _WIN32
		// Linux port: wcsncpy_s(..., _TRUNCATE) is the bounded truncating
		// copy nppioCopyTrunc() answers for.
		nppioCopyTrunc(longFileName, sizeof(longFileName) / sizeof(longFileName[0]), fileName.c_str());
#else
		wcsncpy_s(longFileName, _countof(longFileName), fileName.c_str(), _TRUNCATE);
#endif
	}
	else
	{
#ifndef _WIN32
		// Linux port: nppioGetFullPathName() resolves the same way (relative
		// path against the current working directory, no disk access) and
		// answers the same length / required-buffer-size contract.
		const DWORD getFullPathNameResult = nppioGetFullPathName(targetFileName.c_str(), longFileNameBufferSize, longFileName);
#else
		const DWORD getFullPathNameResult = ::GetFullPathName(targetFileName.c_str(), longFileNameBufferSize, longFileName, NULL);
#endif
		if (getFullPathNameResult == 0)
		{
			return BUFFER_INVALID;
		}
		if (getFullPathNameResult > longFileNameBufferSize)
		{
			return BUFFER_INVALID;
		}
		assert(wcslen(longFileName) == getFullPathNameResult);

		if (wcschr(longFileName, '~'))
		{
			// ignore the returned value of function due to win64 redirection system
#ifndef _WIN32
			// Linux port: POSIX paths have no short (8.3) names, so the input is
			// already the long form and the call is the identity Windows
			// performs for paths without short names (Buffer.cpp rule).
			nppioGetLongPathName(longFileName, longFileName, longFileNameBufferSize);
#else
			::GetLongPathName(longFileName, longFileName, longFileNameBufferSize);
#endif
		}
	}

	bool isSnapshotMode = (backupFileName != NULL) && doesFileExist(backupFileName);
	bool longFileNameExists = doesFileExist(longFileName);
	if (isSnapshotMode && !longFileNameExists) // UNTITLED
	{
#ifndef _WIN32
		// Linux port: wcscpy_s() is the bounded always-terminating copy
		// nppioCopyTrunc() answers for.
		nppioCopyTrunc(longFileName, longFileNameBufferSize, targetFileName.c_str());
#else
		wcscpy_s(longFileName, targetFileName.c_str());
#endif
	}
    _lastRecentFileList.remove(longFileName);


	// "fileName" could be:
	// 1. full file path to open or create
	// 2. "new N" or whatever renamed from "new N" to switch to (if user double-clicks the found entries of untitled documents, which is the results of running commands "Find in current doc" & "Find in opened docs")
	// 3. a file name with relative path to open or create

	// Search case 1 & 2 firstly
	BufferID foundBufID = MainFileManager.getBufferFromName(targetFileName.c_str());

	// if case 1 & 2 not found, search case 3
	if (foundBufID == BUFFER_INVALID)
	{
		wstring fileName2Find;
		fileName2Find = longFileName;
		foundBufID = MainFileManager.getBufferFromName(fileName2Find.c_str());
	}

	// If we found the document, then we don't open the existing doc. We return the found buffer ID instead.
    if (foundBufID != BUFFER_INVALID && !isSnapshotMode)
    {
        if (_pTrayIco)
        {
            if (_pTrayIco->isInTray())
            {
#ifndef _WIN32
                // Linux port: the frame window and the tray icon live in the
                // GTK layer that is not ported yet; the tray-removal
                // bookkeeping runs, but the window-show and layout messages
                // have no receiver, so they are skipped instead of being sent
                // into the void.
                if (!_pPublicInterface->isPrelaunch())
                    _pTrayIco->doTrayIcon(REMOVE);
#else
                ::ShowWindow(_pPublicInterface->getHSelf(), SW_SHOW);
                if (!_pPublicInterface->isPrelaunch())
                    _pTrayIco->doTrayIcon(REMOVE);
                ::SendMessage(_pPublicInterface->getHSelf(), WM_SIZE, 0, 0);
#endif
            }
        }
        return foundBufID;
    }

    if (isFileSession(longFileName) && longFileNameExists)
    {
        fileLoadSession(longFileName);
        return BUFFER_INVALID;
    }

	if (isFileWorkspace(longFileName) && longFileNameExists)
	{
		nppParam.setWorkSpaceFilePath(0, longFileName);
		// This line switches to Project Panel 1 while starting up Npp
		// and after dragging a workspace file to Npp:
		launchProjectPanel(IDM_VIEW_PROJECT_PANEL_1, &_pProjectPanel_1, 0);
		return BUFFER_INVALID;
	}

#ifndef	_WIN64
    bool isWow64Off = false;
    if (!longFileNameExists)
    {
        nppParam.safeWow64EnableWow64FsRedirection(FALSE);
        isWow64Off = true;
    }
#endif

	bool globbing;
	if (isRawFileName)
		globbing = (wcsrchr(longFileName, wchar_t('*')) || (abs(longFileName - wcsrchr(longFileName, wchar_t('?'))) > 3));
	else
		globbing = (wcsrchr(longFileName, wchar_t('*')) || wcsrchr(longFileName, wchar_t('?')));

	if (!isSnapshotMode) // if not backup mode, or backupfile path is invalid
	{
		if (!doesPathExist(longFileName) && !globbing)
		{
			wstring longFileDir(longFileName);
			pathRemoveFileSpec(longFileDir);

			bool isCreateFileSuccessful = false;
			if (doesDirectoryExist(longFileDir.c_str()))
			{
				int res = _nativeLangSpeaker.messageBox("CreateNewFileOrNot",
					_pPublicInterface->getHSelf(),
					L"\"$STR_REPLACE$\" doesn't exist. Create it?",
					L"Create new file",
					MB_YESNO,
					0,
					longFileName);

				if (res == IDYES)
				{
					bool isOK = MainFileManager.createEmptyFile(longFileName);
					if (isOK)
					{
						isCreateFileSuccessful = true;
					}
					else
					{
						_nativeLangSpeaker.messageBox("CreateNewFileError",
							_pPublicInterface->getHSelf(),
							L"Cannot create the file \"$STR_REPLACE$\".",
							L"Create new file",
							MB_OK,
							0,
							longFileName);
					}
				}
			}
			else
			{
				wstring msg, title;
				if (!_nativeLangSpeaker.getMsgBoxLang("OpenFileNoFolderError", title, msg))
				{
					title = L"Cannot open file";
					msg = L"\"";
					msg += longFileName;
					msg += L"\" cannot be opened:\nFolder \"";
					msg += longFileDir;
					msg += L"\" doesn't exist.";
				}
				else
				{
					msg = stringReplace(msg, L"$STR_REPLACE1$", longFileName);
					msg = stringReplace(msg, L"$STR_REPLACE2$", longFileDir);
				}
				NppDarkMode::darkMessageBoxW(_pPublicInterface->getHSelf(), msg.c_str(), title.c_str(), MB_OK);
			}

			if (!isCreateFileSuccessful)
			{
#ifndef	_WIN64
				if (isWow64Off)
				{
					nppParam.safeWow64EnableWow64FsRedirection(TRUE);
					isWow64Off = false;
				}
#endif
				return BUFFER_INVALID;
			}
		}
	}

    // Notify plugins that current file is about to load
    // Plugins can should use this notification to filter SCN_MODIFIED
	SCNotification scnN{};
    scnN.nmhdr.code = NPPN_FILEBEFORELOAD;
    scnN.nmhdr.hwndFrom = _pPublicInterface->getHSelf();
    scnN.nmhdr.idFrom = 0;
    _pluginsManager.notify(&scnN);

    if (encoding == -1)
    {
		encoding = getHtmlXmlEncoding(longFileName);
    }

	BufferID buffer;
	if (isSnapshotMode)
	{
		buffer = MainFileManager.loadFile(longFileName, static_cast<Document>(NULL), encoding, backupFileName, fileNameTimestamp);

		if (buffer != BUFFER_INVALID)
		{
			// To notify plugins that a snapshot dirty file is loaded on startup
			SCNotification scnN2{};
			scnN2.nmhdr.hwndFrom = 0;
			scnN2.nmhdr.idFrom = (uptr_t)buffer;
			scnN2.nmhdr.code = NPPN_SNAPSHOTDIRTYFILELOADED;
			_pluginsManager.notify(&scnN2);

			buffer->setLoadedDirty(true);
		}
	}
	else
	{
		buffer = MainFileManager.loadFile(longFileName, static_cast<Document>(NULL), encoding);
		if (buffer != BUFFER_INVALID && nppParam.isMonitoringMode())
		{
			monitoringStartOrStopAndUpdateUI(buffer, true);
			createMonitoringThread(buffer);
		}
	}

    if (buffer != BUFFER_INVALID)
    {
        _isFileOpening = true;

        Buffer * buf = MainFileManager.getBufferByID(buffer);

        // if file is read only, we set the view read only
        if (isReadOnly)
            buf->setUserReadOnly(true);

        // Notify plugins that current file is about to open
        scnN.nmhdr.code = NPPN_FILEBEFOREOPEN;
        scnN.nmhdr.idFrom = (uptr_t)buffer;
        _pluginsManager.notify(&scnN);


        loadBufferIntoView(buffer, currentView());

        if (_pTrayIco)
        {
            if (_pTrayIco->isInTray())
            {
#ifndef _WIN32
                // Linux port: see the first tray-restore block above.
                if (!_pPublicInterface->isPrelaunch())
                    _pTrayIco->doTrayIcon(REMOVE);
#else
                ::ShowWindow(_pPublicInterface->getHSelf(), SW_SHOW);
                if (!_pPublicInterface->isPrelaunch())
                    _pTrayIco->doTrayIcon(REMOVE);
                ::SendMessage(_pPublicInterface->getHSelf(), WM_SIZE, 0, 0);
#endif
            }
        }
#ifndef _WIN32
        // Linux port: Common.h's pathRemoveFileSpec() over a temporary copy,
        // copied back because the array stays the storage of the path (the
        // operation only shortens it, so the buffer stays valid).
        nppioPathRemoveFileSpec(longFileName);
#else
        PathRemoveFileSpec(longFileName);
#endif
        _linkTriggered = true;
        _isFileOpening = false;

        // Notify plugins that current file is just opened
        scnN.nmhdr.code = NPPN_FILEOPENED;
        _pluginsManager.notify(&scnN);
        if (_pDocumentListPanel)
            _pDocumentListPanel->newItem(buf, currentView());
    }
    else
    {
        if (globbing || doesDirectoryExist(targetFileName.c_str()))
        {
            vector<wstring> fileNames;
            vector<wstring> patterns;
            if (globbing)
            {
                const wchar_t * substring = wcsrchr(targetFileName.c_str(), wchar_t('\\'));
				if (substring)
				{
					size_t pos = substring - targetFileName.c_str();

					patterns.push_back(substring + 1);
					wstring dir(targetFileName.c_str(), pos + 1); // use char * to evoke:
																   // string (const char* s, size_t n);
																   // and avoid to call (if pass string) :
																   // string (const string& str, size_t pos, size_t len = npos);

					getMatchedFileNames(dir.c_str(), 0, patterns, fileNames, isRecursive, false);
				}
            }
            else
            {
                wstring fileNameStr = targetFileName;
                if (targetFileName[targetFileName.size() - 1] != '\\')
                    fileNameStr += L"\\";

                patterns.push_back(L"*");
                getMatchedFileNames(fileNameStr.c_str(), 0, patterns, fileNames, true, false);
            }

            bool ok2Open = true;
            size_t nbFiles2Open = fileNames.size();

            if (nbFiles2Open > 200)
            {
                ok2Open = IDYES == _nativeLangSpeaker.messageBox("NbFileToOpenImportantWarning",
					_pPublicInterface->getHSelf(),
                    L"$INT_REPLACE$ files are about to be opened.\rAre you sure to open them?",
                    L"Amount of files to open is too large",
                    MB_YESNO|MB_APPLMODAL,
					static_cast<int>(nbFiles2Open));
            }

            if (ok2Open)
            {
                for (size_t i = 0 ; i < nbFiles2Open ; ++i)
                    doOpen(fileNames[i]);
            }
        }
        else
        {
			_nativeLangSpeaker.messageBox("OpenFileError",
				_pPublicInterface->getHSelf(),
				L"Cannot open file \"$STR_REPLACE$\".",
				L"ERROR",
				MB_OK,
				0,
				longFileName);

            _isFileOpening = false;

            scnN.nmhdr.code = NPPN_FILELOADFAILED;
            _pluginsManager.notify(&scnN);
        }
    }
#ifndef	_WIN64
    if (isWow64Off)
    {
        nppParam.safeWow64EnableWow64FsRedirection(TRUE);
        //isWow64Off = false;
    }
#endif
    return buffer;
}

bool Notepad_plus::doReload(BufferID id, bool alert)
{
	if (alert)
	{
		int answer = _nativeLangSpeaker.messageBox("DocReloadWarning",
			_pPublicInterface->getHSelf(),
			L"Are you sure you want to reload the current file and lose the changes made in Notepad++?",
			L"Reload",
			MB_YESNO | MB_ICONEXCLAMATION | MB_APPLMODAL);
		if (answer != IDYES)
			return false;
	}

	//In order to prevent Scintilla from restyling the entire document,
	//an empty Document is inserted during reload if needed.
	bool mainVisible = (_mainEditView.getCurrentBufferID() == id);
	bool subVisible = (_subEditView.getCurrentBufferID() == id);
	unsigned long MODEVENTMASK_ON = NppParameters::getInstance().getScintillaModEventMask();
	if (mainVisible)
	{
		_mainEditView.saveCurrentPos();
		_mainEditView.execute(SCI_SETMODEVENTMASK, MODEVENTMASK_OFF);
		_mainEditView.execute(SCI_SETDOCPOINTER, 0, 0);
		_mainEditView.execute(SCI_SETMODEVENTMASK, MODEVENTMASK_ON);
	}

	if (subVisible)
	{
		_subEditView.saveCurrentPos();
		_subEditView.execute(SCI_SETMODEVENTMASK, MODEVENTMASK_OFF);
		_subEditView.execute(SCI_SETDOCPOINTER, 0, 0);
		_subEditView.execute(SCI_SETMODEVENTMASK, MODEVENTMASK_ON);
	}

	if (!mainVisible && !subVisible)
	{
		return MainFileManager.reloadBufferDeferred(id);
	}

	bool res = MainFileManager.reloadBuffer(id);
	Buffer * pBuf = MainFileManager.getBufferByID(id);
	if (mainVisible)
	{
		_mainEditView.execute(SCI_SETMODEVENTMASK, MODEVENTMASK_OFF);
		_mainEditView.execute(SCI_SETDOCPOINTER, 0, pBuf->getDocument());
		_mainEditView.execute(SCI_SETMODEVENTMASK, MODEVENTMASK_ON);
		_mainEditView.restoreCurrentPosPreStep();
	}

	if (subVisible)
	{
		_subEditView.execute(SCI_SETMODEVENTMASK, MODEVENTMASK_OFF);
		_subEditView.execute(SCI_SETDOCPOINTER, 0, pBuf->getDocument());
		_subEditView.execute(SCI_SETMODEVENTMASK, MODEVENTMASK_ON);
		_subEditView.restoreCurrentPosPreStep();
	}

	const auto& svp = NppParameters::getInstance().getSVP();

	// Once reload is complete, activate buffer which will take care of
	// many settings such as update status bar, clickable link etc.
	if ( ((currentView() == MAIN_VIEW) && mainVisible) || ((currentView() == SUB_VIEW) && subVisible))
	{
		activateBuffer(id, currentView(), true);

		if (svp._isChangeHistoryMarginEnabled || svp._isChangeHistoryIndicatorEnabled)
			clearChangesHistory(currentView());
	}
	else
	{
		// handle also the less usual case when the reloaded buffer is not in the current active view

		int originalActiveView = currentView();
		BufferID originalActiveBufferID = nullptr;
		if (mainVisible)
		{
			originalActiveBufferID = _subEditView.getCurrentBufferID();
			activateBuffer(id, MAIN_VIEW, true);
		}
		else
		{
			originalActiveBufferID = _mainEditView.getCurrentBufferID();
			activateBuffer(id, SUB_VIEW, true);
		}
		activateBuffer(originalActiveBufferID, originalActiveView, true); // set back the original

		if (svp._isChangeHistoryMarginEnabled || svp._isChangeHistoryIndicatorEnabled)
			clearChangesHistory(otherView());
	}

	return res;
}

bool Notepad_plus::doSave(BufferID id, const wchar_t * filename, bool isCopy)
{
	const int index = MainFileManager.getBufferIndexByID(id);
	if (index == -1)
	{
		_nativeLangSpeaker.messageBox("BufferInvalidWarning",
			_pPublicInterface->getHSelf(),
			L"Cannot save: Buffer is invalid.",
			L"Save failed",
			MB_OK | MB_ICONWARNING);

		return false;
	}

	SCNotification scnN{};
	// Notify plugins that current file is about to be saved
	if (!isCopy)
	{

		scnN.nmhdr.code = NPPN_FILEBEFORESAVE;
		scnN.nmhdr.hwndFrom = _pPublicInterface->getHSelf();
		scnN.nmhdr.idFrom = (uptr_t)id;
		_pluginsManager.notify(&scnN);
	}

	SavingStatus res = MainFileManager.saveBuffer(id, filename, isCopy);

	if (!isCopy)
	{
		scnN.nmhdr.code = NPPN_FILESAVED;
		_pluginsManager.notify(&scnN);
	}

	if (res == SavingStatus::FullReadOnlySavingForbidden)
	{
		_nativeLangSpeaker.messageBox("FullReadOnlySavingForbidden",
			_pPublicInterface->getHSelf(),
			L"Cannot save file.\nThe Notepad++ full read-only saving forbidden mode prevented the file from being saved.",
			L"Save failed",
			MB_OK);
	}
	else if (res == SavingStatus::NotEnoughRoom)
	{
		_nativeLangSpeaker.messageBox("NotEnoughRoom4Saving",
			_pPublicInterface->getHSelf(),
			L"Failed to save file.\nIt seems there's not enough space on disk to save file. Your file is not saved.",
			L"Save failed",
			MB_OK);
	}
	else if (res == SavingStatus::SaveWritingFailed)
	{
		if (!(NppParameters::getInstance()).isEndSessionCritical()) // can we report to the user?
		{
#ifndef _WIN32
			// Linux port: there is no Win32 thread-error state to consult and
			// Buffer.cpp's portable save path does not surface errno yet, so
			// the call takes Common.cpp's "no error recorded" answer (an empty
			// string) rather than a fabricated system message.
			wstring errorMessage = GetLastErrorAsString();
#else
			wstring errorMessage = GetLastErrorAsString(::GetLastError());
#endif
			NppDarkMode::darkMessageBoxW(_pPublicInterface->getHSelf(), errorMessage.c_str(), L"Save failed", MB_OK | MB_ICONWARNING);
		}
	}
	else if (res == SavingStatus::SaveOpenFailed)
	{
		Buffer* buf = MainFileManager.getBufferByID(id);
		if (buf->isFromNetwork())
		{
			_nativeLangSpeaker.messageBox("FileLockedWarning",
				_pPublicInterface->getHSelf(),
				L"Please check whether the network where the file is located is connected.",
				L"Save failed",
				MB_OK | MB_ICONWARNING);
		}
		else
		{
			if (_isAdministrator)
			{
				// Already in admin mode? File is probably locked.
				_nativeLangSpeaker.messageBox("FileLockedWarning",
					_pPublicInterface->getHSelf(),
					L"Please check whether if this file is opened in another program.",
					L"Save failed",
					MB_OK | MB_ICONWARNING);
			}
			else
			{
				// try to open Notepad++ in admin mode
				const NppGUI& nppGui = NppParameters::getInstance().getNppGUI();
				bool isSnapshotMode = nppGui.isSnapshotMode();
				bool isAlwaysInMultiInstMode = nppGui._multiInstSetting == multiInst;
				if (isSnapshotMode && !isAlwaysInMultiInstMode) // if both rememberSession && backup mode are enabled and "Always In Multi-Instance Mode" option not activated:
				{                                               // Open the 2nd Notepad++ instance in Admin mode, then close the 1st instance.

					int openInAdminModeRes = _nativeLangSpeaker.messageBox("OpenInAdminMode",
						_pPublicInterface->getHSelf(),
						L"This file cannot be saved and it may be protected.\rDo you want to launch Notepad++ in Administrator mode?",
						L"Save failed",
						MB_YESNO);

					if (openInAdminModeRes == IDYES)
					{
#ifndef _WIN32
						// Linux port: re-launching Notepad++ through an elevation prompt is
						// the UAC/ShellExecute machinery, which has no Linux counterpart yet
						// (PORT-PLAN.md lists the portable spawn helper under platform/). The
						// elevation launch therefore does not happen, which is the path Windows
						// answers when ShellExecute fails: the same failure message box, and the
						// current instance keeps running.
						_nativeLangSpeaker.messageBox("OpenInAdminModeFailed",
							_pPublicInterface->getHSelf(),
							L"Notepad++ cannot be opened in Administrator mode.",
							L"Open in Administrator mode failed",
							MB_OK);
#else
						wchar_t nppFullPath[MAX_PATH]{};
						::GetModuleFileName(NULL, nppFullPath, MAX_PATH);

						wstring args = L"-multiInst";
						size_t shellExecRes = (size_t)::ShellExecute(_pPublicInterface->getHSelf(), L"runas", nppFullPath, args.c_str(), L".", SW_SHOW);

						// If the function succeeds, it returns a value greater than 32. If the function fails,
						// it returns an error value that indicates the cause of the failure.
						// https://msdn.microsoft.com/en-us/library/windows/desktop/bb762153%28v=vs.85%29.aspx

						if (shellExecRes <= 32)
						{
							_nativeLangSpeaker.messageBox("OpenInAdminModeFailed",
								_pPublicInterface->getHSelf(),
								L"Notepad++ cannot be opened in Administrator mode.",
								L"Open in Administrator mode failed",
								MB_OK);
						}
						else
						{
							::SendMessage(_pPublicInterface->getHSelf(), WM_CLOSE, 0, 0);
						}
#endif

					}
				}
				else // rememberSession && backup mode are not both enabled, or "Always In Multi-Instance Mode" option is ON:
				{    // Open only the file to save in Notepad++ of Administrator mode by keeping the current instance.

					int openInAdminModeRes = _nativeLangSpeaker.messageBox("OpenInAdminModeWithoutCloseCurrent",
						_pPublicInterface->getHSelf(),
						L"The file cannot be saved and it may be protected.\rDo you want to launch Notepad++ in Administrator mode?",
						L"Save failed",
						MB_YESNO);

					if (openInAdminModeRes == IDYES)
					{
#ifndef _WIN32
						// Linux port: see the first OpenInAdminMode block above; the
						// elevation launch does not happen, and the failure path is the
						// same message box Windows answers with.
						_nativeLangSpeaker.messageBox("OpenInAdminModeFailed",
							_pPublicInterface->getHSelf(),
							L"Notepad++ cannot be opened in Administrator mode.",
							L"Open in Administrator mode failed",
							MB_OK);
#else
						wchar_t nppFullPath[MAX_PATH]{};
						::GetModuleFileName(NULL, nppFullPath, MAX_PATH);

						//process the fileNamePath into LRF
						wstring fileNamePath = buf->getFullPathName();

						wstring args = L"-multiInst -nosession ";
						args += L"\"";
						args += fileNamePath;
						args += L"\"";
						size_t shellExecRes = (size_t)::ShellExecute(_pPublicInterface->getHSelf(), L"runas", nppFullPath, args.c_str(), L".", SW_SHOW);

						// If the function succeeds, it returns a value greater than 32. If the function fails,
						// it returns an error value that indicates the cause of the failure.
						// https://msdn.microsoft.com/en-us/library/windows/desktop/bb762153%28v=vs.85%29.aspx

						if (shellExecRes <= 32)
						{
							_nativeLangSpeaker.messageBox("OpenInAdminModeFailed",
								_pPublicInterface->getHSelf(),
								L"Notepad++ cannot be opened in Administrator mode.",
								L"Open in Administrator mode failed",
								MB_OK);
						}
#endif
					}
				}

			}
		}
	}

	if (res == SavingStatus::SaveOK && _pFuncList && (!_pFuncList->isClosed()) && _pFuncList->isVisible())
	{
		_pFuncList->reload();
	}

	return res == SavingStatus::SaveOK;
}

void Notepad_plus::doClose(BufferID id, int whichOne, bool doDeleteBackup)
{
	DocTabView *tabToClose = (whichOne == MAIN_VIEW)?&_mainDocTab:&_subDocTab;
	int i = tabToClose->getIndexByBuffer(id);
	if (i == -1)
		return;

	size_t numInitialOpenBuffers =
		((_mainWindowStatus & WindowMainActive) == WindowMainActive ? _mainDocTab.nbItem() : 0) +
		((_mainWindowStatus & WindowSubActive) == WindowSubActive ? _subDocTab.nbItem() : 0);

	if (doDeleteBackup)
		MainFileManager.deleteBufferBackup(id);

	Buffer * buf = MainFileManager.getBufferByID(id);

	// Notify plugins that current file is about to be closed
	SCNotification scnN{};
	scnN.nmhdr.code = NPPN_FILEBEFORECLOSE;
	scnN.nmhdr.hwndFrom = _pPublicInterface->getHSelf();
	scnN.nmhdr.idFrom = (uptr_t)id;
	_pluginsManager.notify(&scnN);

	// Add to recent file history only if file is removed from all the views
	// There might be cases when file is cloned/moved to view.
	// Don't add to recent list unless file is removed from all the views
	wstring fileFullPath;
	if (!buf->isUntitled())
	{
		const wchar_t *fn = buf->getFullPathName();
		bool fileExists = doesFileExist(fn);

#ifndef	_WIN64
		// For Notepad++ 32 bits, if the file doesn't exist, it could be redirected
		// So we turn Wow64 off
		NppParameters& nppParam = NppParameters::getInstance();
		bool isWow64Off = false;
		if (!fileExists)
		{
			nppParam.safeWow64EnableWow64FsRedirection(FALSE);
			isWow64Off = true;
			fileExists = doesFileExist(fn);
		}
#endif

		if (fileExists)
			fileFullPath = fn;

#ifndef	_WIN64
		// We enable Wow64 system, if it was disabled
		if (isWow64Off)
		{
			nppParam.safeWow64EnableWow64FsRedirection(TRUE);
			//isWow64Off = false;
		}
#endif
	}

	size_t nbDocs = whichOne==MAIN_VIEW?(_mainDocTab.nbItem()):(_subDocTab.nbItem());

	if (buf->isMonitoringOn())
	{
		// turn off monitoring
		monitoringStartOrStopAndUpdateUI(buf, false);
	}

	//Do all the works
	bool isBufRemoved = removeBufferFromView(id, whichOne);
	BufferID hiddenBufferID = BUFFER_INVALID;
	if (nbDocs == 1 && canHideView(whichOne))
	{	//close the view if both visible
		hideView(whichOne);

		// if the current activated buffer is in this view,
		// then get buffer ID to remove the entry from File Switcher Pannel
#ifndef _WIN32
		// Linux port: NPPM_GETBUFFERIDFROMPOS is dispatched into this process's own
		// window proc, whose handler (NppBigSwitch.cpp) has no Linux message port
		// yet. The handler's exact lookup ("buffer at index 0 of the view,
		// BUFFER_INVALID when the view is empty") runs here instead; drop this
		// branch for the message send when the message port exists.
		DocTabView* pHiddenView = (whichOne == MAIN_VIEW) ? &_mainDocTab : &_subDocTab;
		hiddenBufferID = (0 < pHiddenView->nbItem()) ? pHiddenView->getBufferByIndex(0) : BUFFER_INVALID;
#else
		hiddenBufferID = reinterpret_cast<BufferID>(::SendMessage(_pPublicInterface->getHSelf(), NPPM_GETBUFFERIDFROMPOS, 0, whichOne));
#endif
		if (!isBufRemoved && hiddenBufferID != BUFFER_INVALID && _pDocumentListPanel)
			_pDocumentListPanel->closeItem(hiddenBufferID, whichOne);
	}

	checkSyncState();

	// Notify plugins that current file is closed
	if (isBufRemoved)
	{
		scnN.nmhdr.code = NPPN_FILECLOSED;
		_pluginsManager.notify(&scnN);

		// The document could be cloned.
		// if the same buffer ID is not found then remove the entry from File Switcher Panel
		if (_pDocumentListPanel)
		{
			_pDocumentListPanel->closeItem(id, whichOne);

			if (hiddenBufferID != BUFFER_INVALID)
				_pDocumentListPanel->closeItem(hiddenBufferID, whichOne);
		}

		// Add to recent file only if file is removed and does not exist in any of the views
		BufferID buffID = MainFileManager.getBufferFromName(fileFullPath.c_str());
		if (buffID == BUFFER_INVALID && fileFullPath.length() > 0)
			_lastRecentFileList.add(fileFullPath.c_str());
	}
#ifndef _WIN32
	// Linux port: WM_SIZE is the layout-notification round-trip into the (not
	// yet ported) GTK window; there is no window to notify yet.
#else
	::SendMessage(_pPublicInterface->getHSelf(), WM_SIZE, 0, 0);
#endif

	if (NppParameters::getInstance().getNppGUI()._tabStatus & TAB_QUITONEMPTY)
	{
		// the user closed the last open tab
		if (numInitialOpenBuffers == 1 && isEmpty() && !_isAttemptingCloseOnQuit)
		{
			command(IDM_FILE_EXIT);
		}
	}

	return;
}

wstring Notepad_plus::exts2Filters(const wstring& exts, int maxExtsLen) const
{
	const wchar_t *extStr = exts.c_str();
	wchar_t aExt[MAX_PATH] = { '\0' };
	wstring filters(L"");

	int j = 0;
	bool stop = false;

	for (size_t i = 0, len = exts.length(); i < len && j < MAX_PATH - 1; ++i)
	{
		if (extStr[i] == ' ')
		{
			if (!stop)
			{
				aExt[j] = '\0';
				stop = true;

				if (aExt[0])
				{
					filters += L"*.";
					filters += aExt;
					filters += L";";
				}
				j = 0;

				if (maxExtsLen != -1 && i >= static_cast<size_t>(maxExtsLen))
				{
					filters += L" ... ";
					break;
				}
			}
		}
		else
		{
			aExt[j] = extStr[i];
			stop = false;
			++j;
		}
	}

	if (j > 0)
	{
		aExt[j] = '\0';
		if (aExt[0])
		{
			filters += L"*.";
			filters += aExt;
			filters += L";";
		}
	}

	// remove the last ';'
    filters = filters.substr(0, filters.length()-1);
	return filters;
}

int Notepad_plus::setFileOpenSaveDlgFilters(CustomFileDialog & fDlg, bool showAllExt, int langType)
{
	NppParameters& nppParam = NppParameters::getInstance();
	const NppGUI& nppGUI = nppParam.getNppGUI();

	int i = 0;
	Lang *l = NppParameters::getInstance().getLangFromIndex(i++);

    int ltIndex = 0;
    bool ltFound = false;
	while (l)
	{
#ifndef _WIN32
		// Linux port: Buffer.h's Lang stand-in has the fields, not Parameters.h's
		// accessors (same shadow-shape rule as the rest of the Linux block).
		LangType lid = l->_langID;
#else
		LangType lid = l->getLangID();
#endif

		bool inExcludedList = false;

		for (size_t j = 0, len = nppGUI._excludedLangList.size() ; j < len ; ++j)
		{
			if (lid == nppGUI._excludedLangList[j]._langType)
			{
				inExcludedList = true;
				break;
			}
		}

		if (!inExcludedList)
		{
#ifndef _WIN32
			// Linux port: Buffer.h's Lang stand-in exposes the field directly
			// (see the note at getLangID() above).
			const wchar_t *defList = l->_defaultExtList.c_str();
#else
			const wchar_t *defList = l->getDefaultExtList();
#endif
			const wchar_t *userList = NULL;

			LexerStylerArray &lsa = (NppParameters::getInstance()).getLStylerArray();
#ifndef _WIN32
			// Linux port: Buffer.h's Lang stand-in exposes the field directly
			// (see the note at getLangID() above).
			const wchar_t *lName = l->_langName.c_str();
#else
			const wchar_t *lName = l->getLangName();
#endif
			LexerStyler *pLS = lsa.getLexerStylerByName(lName);

			if (pLS)
				userList = pLS->getLexerUserExt();

			wstring list(L"");
			if (defList)
				list += defList;
			if (userList)
			{
				list += L" ";
				list += userList;
			}

			wstring stringFilters = exts2Filters(list, showAllExt ? -1 : 40);
			const wchar_t *filters = stringFilters.c_str();
			if (filters[0])
			{
				fDlg.setExtFilter(getLangDesc(lid, false).c_str(), filters);

                //
                // Get index of lang type to find
                //
                if (langType != -1 && !ltFound)
                {
                    ltFound = langType == lid;
                }

                if (langType != -1 && !ltFound)
                {
                    ++ltIndex;
                }
			}
		}
		l = (NppParameters::getInstance()).getLangFromIndex(i++);
	}
	
	const auto lt = static_cast<LangType>(langType);
	wstring fileUdlString(getLangDesc(lt, true));

	for (size_t u = 0; u < static_cast<size_t>(nppParam.getNbUserLang()); ++u)
	{
		const UserLangContainer* ulc = nppParam.getULCFromIndex(u);
		const wchar_t* extList = ulc->getExtention();
		const wchar_t* lName = ulc->getName();

		std::wstring list = extList;

		wstring stringFilters = exts2Filters(list, showAllExt ? -1 : 40);
		const wchar_t *filters = stringFilters.c_str();

		if (filters[0])
		{
			fDlg.setExtFilter(lName, filters);

			if (lt == L_USER)
			{
				wstring loopUdlString(L"udf - ");
				loopUdlString += lName;

				if (!ltFound)
				{
					ltFound = fileUdlString.compare(loopUdlString) == 0;
				}

				if (!ltFound)
				{
					++ltIndex;
				}
			}
		}
	}
	
	

    if (!ltFound)
        return -1;
    return ltIndex;
}


bool Notepad_plus::fileClose(BufferID id, int curView)
{
	BufferID bufferID = id;
	if (id == BUFFER_INVALID)
		bufferID = _pEditView->getCurrentBufferID();
	Buffer * buf = MainFileManager.getBufferByID(bufferID);

	int viewToClose = currentView();
	if (curView != -1)
		viewToClose = curView;

	// Determine if it's a cloned buffer
	DocTabView* nonCurrentTab = (viewToClose == MAIN_VIEW) ? &_subDocTab : &_mainDocTab;
	bool isCloned = nonCurrentTab->getIndexByBuffer(bufferID) != -1;

	if ((buf->isUntitled() && buf->docLength() == 0) || isCloned)
	{
		// Do nothing
	}
	else if (buf->isDirty())
	{
		const wchar_t* fileNamePath = buf->getFullPathName();
		int res = doSaveOrNot(fileNamePath);

		if (res == IDYES)
		{
			if (!fileSave(id)) // the cancel button of savedialog is pressed, aborts closing
				return false;
		}
		else if (res == IDCANCEL)
		{
			return false;	//cancel aborts closing
		}
		else
		{
			// else IDNO we continue
		}
	}

	bool isSnapshotMode = NppParameters::getInstance().getNppGUI().isSnapshotMode();
	bool doDeleteBackup = isSnapshotMode;
	if (isSnapshotMode && isCloned) // if Buffer is cloned then we don't delete backup file
		doDeleteBackup = false;

	doClose(bufferID, viewToClose, doDeleteBackup);
	return true;
}

void Notepad_plus::unPinnedForAllBuffers()
{
	for (size_t i = 0; i < _mainDocTab.nbItem(); ++i)
	{
		BufferID id = _mainDocTab.getBufferByIndex(i);
		Buffer* buf = MainFileManager.getBufferByID(id);
		buf->setPinned(false);
	}

	for (size_t i = 0; i < _subDocTab.nbItem(); ++i)
	{
		BufferID id = _subDocTab.getBufferByIndex(i);
		Buffer* buf = MainFileManager.getBufferByID(id);
		buf->setPinned(false);
	}
}

bool Notepad_plus::fileCloseAll(bool doDeleteBackup, bool isSnapshotMode)
{
	bool noSaveToAll = false;
	bool saveToAll = false;

	//closes all documents, makes the current view the only one visible

	//first check if we need to save any file
	//check in the both view
	std::unordered_set<BufferID> uniqueBuffers;

	for (size_t i = 0; i < _mainDocTab.nbItem() && !noSaveToAll; ++i)
	{
		BufferID id = _mainDocTab.getBufferByIndex(i);
		Buffer * buf = MainFileManager.getBufferByID(id);

		// Put all the BufferID from main view to hash table
		// hash table is used for fast searching
		uniqueBuffers.insert(id);

		if (buf->isUntitled() && buf->docLength() == 0)
		{
			// Do nothing
		}
		else if (buf->isDirty())
		{
			if (isSnapshotMode)
			{
				if (buf->getBackupFileName() == L"" || !doesFileExist(buf->getBackupFileName().c_str())) //backup file has been deleted from outside
				{
					// warning user and save it if user want it.
					activateBuffer(id, MAIN_VIEW);
					if (!activateBuffer(id, SUB_VIEW))
						switchEditViewTo(MAIN_VIEW);

					int res = _nativeLangSpeaker.messageBox("NoBackupDoSaveFile",
						_pPublicInterface->getHSelf(),
						L"Your backup file cannot be found (deleted from outside).\rSave it otherwise your data will be lost\rDo you want to save file \"$STR_REPLACE$\" ?",
						L"Save",
						MB_YESNOCANCEL | MB_ICONQUESTION | MB_APPLMODAL,
						0, // not used
						buf->getFullPathName());

					if (res == IDYES)
					{
						if (!fileSave(id))
							return false;	//abort entire procedure
					}
					else if (res == IDCANCEL)
					{
						return false;
					}
				}
			}
			else
			{
				activateBuffer(id, MAIN_VIEW);
				if (!activateBuffer(id, SUB_VIEW))
					switchEditViewTo(MAIN_VIEW);

				int res = -1;
				if (saveToAll)
				{
					res = IDYES;
				}
				else
				{
					size_t nbDirtyFiles = MainFileManager.getNbDirtyBuffers();
					res = doSaveOrNot(buf->getFullPathName(), nbDirtyFiles > 1);
				}

				if (res == IDYES)
				{
					if (!fileSave(id))
						return false;	//abort entire procedure
				}
				else if (res == IDCANCEL)
				{
					return false;
				}
				else if (res == IDIGNORE)
				{
					noSaveToAll = true;
				}
				else if (res == IDRETRY)
				{
					if (!fileSave(id))
						return false;	// Abort entire procedure.

					saveToAll = true;
				}
			}
		}
	}

	for (size_t i = 0; i < _subDocTab.nbItem() && !noSaveToAll; ++i)
	{
		BufferID id = _subDocTab.getBufferByIndex(i);
		Buffer * buf = MainFileManager.getBufferByID(id);

		// Is this buffer already included?
		if (uniqueBuffers.find(id) != uniqueBuffers.end())
			continue;

		if (buf->isUntitled() && buf->docLength() == 0)
		{
			// Do nothing
		}
		else if (buf->isDirty())
		{
			if (isSnapshotMode)
			{
				if (buf->getBackupFileName() == L"" || !doesFileExist(buf->getBackupFileName().c_str())) //backup file has been deleted from outside
				{
					// warning user and save it if user want it.
					activateBuffer(id, SUB_VIEW);
					switchEditViewTo(SUB_VIEW);

					int res = _nativeLangSpeaker.messageBox("NoBackupDoSaveFile",
						_pPublicInterface->getHSelf(),
						L"Your backup file cannot be found (deleted from outside).\rSave it otherwise your data will be lost\rDo you want to save file \"$STR_REPLACE$\" ?",
						L"Save",
						MB_YESNOCANCEL | MB_ICONQUESTION | MB_APPLMODAL,
						0, // not used
						buf->getFullPathName());

					if (res == IDYES)
					{
						if (!fileSave(id))
							return false;	//abort entire procedure
					}
					else if (res == IDCANCEL)
					{
						return false;
					}
				}
			}
			else
			{
				activateBuffer(id, SUB_VIEW);
				switchEditViewTo(SUB_VIEW);

				int res = -1;
				if (saveToAll)
				{
					res = IDYES;
				}
				else
				{
					size_t nbDirtyFiles = MainFileManager.getNbDirtyBuffers();
					res = doSaveOrNot(buf->getFullPathName(), nbDirtyFiles > 1);
				}

				if (res == IDYES)
				{
					if (!fileSave(id))
						return false;	//abort entire procedure
				}
				else if (res == IDCANCEL)
				{
					return false;
					//otherwise continue (IDNO)
				}
				else if (res == IDIGNORE)
				{
					noSaveToAll = true;
				}
				else if (res == IDRETRY)
				{
					if (!fileSave(id))
						return false;	// Abort entire procedure.

					saveToAll = true;
				}
			}
		}
	}

	//Then start closing, inactive view first so the active is left open
    if (bothActive())
    {
		//first close all docs in non-current view, which gets closed automatically
		//Set active tab to the last one closed.
		activateBuffer(_pNonDocTab->getBufferByIndex(0), otherView());
		for (auto i = static_cast<int>(_pNonDocTab->nbItem()) - 1; i >= 0; --i) //close all from right to left
		{
			doClose(_pNonDocTab->getBufferByIndex(i), otherView(), doDeleteBackup);
		}
    }

	activateBuffer(_pDocTab->getBufferByIndex(0), currentView());
	for (auto i = static_cast<int>(_pDocTab->nbItem()) - 1; i >= 0; --i)
	{	//close all from right to left
		doClose(_pDocTab->getBufferByIndex(i), currentView(), doDeleteBackup);
	}
	return true;
}

bool Notepad_plus::fileCloseAllGiven(const std::vector<BufferViewInfo>& fileInfos)
{
	// First check if we need to save any file.

	bool noSaveToAll = false;
	bool saveToAll = false;
	std::vector<BufferViewInfo> buffersToClose;

	// Count the number of dirty file
	size_t nbDirtyFiles = 0;
	for (const auto& i : fileInfos)
	{
		Buffer* buf = MainFileManager.getBufferByID(i._bufID);

		if (buf->isDirty())
			++nbDirtyFiles;
	}

	for (const auto& i : fileInfos)
	{
		Buffer* buf = MainFileManager.getBufferByID(i._bufID);

		if ((buf->isUntitled() && buf->docLength() == 0) || noSaveToAll || !buf->isDirty())
		{
			// Do nothing, these documents are already ready to close
			buffersToClose.push_back(i);
		}
		else if (buf->isDirty() && !noSaveToAll)
		{
			if (_activeView == MAIN_VIEW)
			{
				activateBuffer(i._bufID, MAIN_VIEW);
				if (!activateBuffer(i._bufID, SUB_VIEW))
					switchEditViewTo(MAIN_VIEW);
			}
			else
			{
				activateBuffer(i._bufID, SUB_VIEW);
				switchEditViewTo(SUB_VIEW);
			}

			/* Do you want to save
			*	IDYES		: Yes
			*	IDRETRY		: Yes to All
			*	IDNO		: No
			*	IDIGNORE	: No To All
			*	IDCANCEL	: Cancel Operation
			*/			

			int res = saveToAll ? IDYES : doSaveOrNot(buf->getFullPathName(), nbDirtyFiles > 1);

			if (res == IDYES || res == IDRETRY)
			{
				if (!fileSave(i._bufID))
					break;	// Abort entire procedure, but close whatever processed so far

				buffersToClose.push_back(i);

				if (res == IDRETRY)
					saveToAll = true;
			}
			else if (res == IDNO || res == IDIGNORE)
			{
				buffersToClose.push_back(i);

				if (res == IDIGNORE)
					noSaveToAll = true;
			}
			else if (res == IDCANCEL)
			{
				break;
			}
		}
	}

	// Now we close.
	bool isSnapshotMode = NppParameters::getInstance().getNppGUI().isSnapshotMode();
	for (const auto& i : buffersToClose)
	{
		doClose(i._bufID, i._iView, isSnapshotMode);
	}

	return true;
}

bool Notepad_plus::fileCloseAllToLeft()
{
	// Indexes must go from high to low to deal with the fact that when one index is closed, any remaining
	// indexes (smaller than the one just closed) will point to the wrong tab.
	std::vector<BufferViewInfo> bufsToClose;
	for (int i = _pDocTab->getCurrentTabIndex() - 1; i >= 0; i--)
	{
		bufsToClose.push_back(BufferViewInfo(_pDocTab->getBufferByIndex(i), currentView()));
	}
	return fileCloseAllGiven(bufsToClose);
}

bool Notepad_plus::fileCloseAllToRight()
{
	// Indexes must go from high to low to deal with the fact that when one index is closed, any remaining
	// indexes (smaller than the one just closed) will point to the wrong tab.
	const int iActive = _pDocTab->getCurrentTabIndex();
	std::vector<BufferViewInfo> bufsToClose;
	for (int i = int(_pDocTab->nbItem()) - 1; i > iActive; i--)
	{
		bufsToClose.push_back(BufferViewInfo(_pDocTab->getBufferByIndex(i), currentView()));
	}
	return fileCloseAllGiven(bufsToClose);
}

void Notepad_plus::fileCloseAllButPinned()
{
	std::vector<BufferViewInfo> bufsToClose;

	int iPinned = -1;
	for (int j = 0; j < int(_mainDocTab.nbItem()); ++j)
	{
		if (_mainDocTab.getBufferByIndex(j)->isPinned())
			iPinned++;
		else
			break;
	}
	
	for (int i = int(_mainDocTab.nbItem()) - 1; i > iPinned; i--)
	{
		bufsToClose.push_back(BufferViewInfo(_mainDocTab.getBufferByIndex(i), MAIN_VIEW));
	}


	iPinned = -1;
	for (int j = 0; j < int(_subDocTab.nbItem()); ++j)
	{
		if (_subDocTab.getBufferByIndex(j)->isPinned())
			iPinned++;
		else
			break;
	}
	for (int i = int(_subDocTab.nbItem()) - 1; i > iPinned; i--)
	{
		bufsToClose.push_back(BufferViewInfo(_subDocTab.getBufferByIndex(i), SUB_VIEW));
	}
	
	fileCloseAllGiven(bufsToClose);
}

bool Notepad_plus::fileCloseAllUnchanged()
{
	// Indexes must go from high to low to deal with the fact that when one index is closed, any remaining
	// indexes (smaller than the one just closed) will point to the wrong tab.
	std::vector<BufferViewInfo> bufsToClose;

	for (int i = int(_pDocTab->nbItem()) - 1; i >= 0; i--)
	{
		BufferID id = _pDocTab->getBufferByIndex(i);
		Buffer* buf = MainFileManager.getBufferByID(id);
		if ((buf->isUntitled() && buf->docLength() == 0) || !buf->isDirty())
		{
			bufsToClose.push_back(BufferViewInfo(_pDocTab->getBufferByIndex(i), currentView()));
		}
	}

	return fileCloseAllGiven(bufsToClose);
}

bool Notepad_plus::fileCloseAllButCurrent()
{
	BufferID current = _pEditView->getCurrentBufferID();
	const int activeViewID = currentView();
	int active = _pDocTab->getCurrentTabIndex();
	bool noSaveToAll = false;
	bool saveToAll = false;
	std::vector<unsigned int> mainSaveOpIndex, subSaveOpIndex;

	bool isSnapshotMode = NppParameters::getInstance().getNppGUI().isSnapshotMode();

	//closes all documents, makes the current view the only one visible

	//first check if we need to save any file
	for (size_t i = 0; i < _mainDocTab.nbItem() && !noSaveToAll; ++i)
	{
		BufferID id = _mainDocTab.getBufferByIndex(i);
		Buffer* buf = MainFileManager.getBufferByID(id);
		if (id == current)
			continue;

		if (buf->isUntitled() && buf->docLength() == 0)
		{
			// Do nothing
		}
		else if (buf->isDirty())
		{
			activateBuffer(id, MAIN_VIEW);
			if (!activateBuffer(id, SUB_VIEW))
				switchEditViewTo(MAIN_VIEW);

			int res = -1;
			if (saveToAll)
			{
				res = IDYES;
			}
			else
			{
				size_t nbDirtyFiles = MainFileManager.getNbDirtyBuffers();

				// if current file is dirty, if should be removed from dirty files to make nbDirtyFiles accurate
				Buffer* currentBuf = MainFileManager.getBufferByID(current);
				nbDirtyFiles -= currentBuf->isDirty() ? 1 : 0;

				res = doSaveOrNot(buf->getFullPathName(), nbDirtyFiles > 1);
			}

			if (res == IDYES)
			{
				bool isSaved = fileSave(id);
				if (isSaved)
					mainSaveOpIndex.push_back((unsigned int)i);
				else
					res = IDCANCEL;	//about to abort entire procedure
			}
			else if (res == IDNO)
			{
				mainSaveOpIndex.push_back((unsigned int)i);
			}
			else if (res == IDIGNORE)
			{
				noSaveToAll = true;
			}
			else if (res == IDRETRY)
			{
				if (!fileSave(id))
					return false;	// Abort entire procedure.

				saveToAll = true;
			}


			if (res == IDCANCEL)
			{
				for (auto j = static_cast<int>(mainSaveOpIndex.size()) - 1; j >= 0; --j) //close all from right to left
				{
					doClose(_mainDocTab.getBufferByIndex(mainSaveOpIndex[j]), MAIN_VIEW, isSnapshotMode);
				}

				return false;
			}

		}
	}

	for (size_t i = 0; i < _subDocTab.nbItem() && !noSaveToAll; ++i)
	{
		BufferID id = _subDocTab.getBufferByIndex(i);
		Buffer * buf = MainFileManager.getBufferByID(id);
		if (id == current)
			continue;

		if (buf->isUntitled() && buf->docLength() == 0)
		{
			// Do nothing
		}
		else if (buf->isDirty())
		{
			activateBuffer(id, SUB_VIEW);
			switchEditViewTo(SUB_VIEW);

			int res = -1;
			if (saveToAll)
			{
				res = IDYES;
			}
			else
			{
				size_t nbDirtyFiles = MainFileManager.getNbDirtyBuffers();

				// if current file is dirty, if should be removed from dirty files to make nbDirtyFiles accurate
				Buffer* currentBuf = MainFileManager.getBufferByID(current);
				nbDirtyFiles -= currentBuf->isDirty() ? 1 : 0;

				res = doSaveOrNot(buf->getFullPathName(), nbDirtyFiles > 1);
			}


			if (res == IDYES)
			{
				bool isSaved = fileSave(id);
				if (isSaved)
					subSaveOpIndex.push_back((unsigned int)i);
				else
					res = IDCANCEL;	//about to abort entire procedure
			}
			else if (res == IDNO)
			{
				subSaveOpIndex.push_back((unsigned int)i);
			}
			else if (res == IDIGNORE)
			{
				noSaveToAll = true;
			}
			else if (res == IDRETRY)
			{
				if (!fileSave(id))
					return false;	// Abort entire procedure.

				saveToAll = true;
			}

			
			if (res == IDCANCEL)
			{
				for (auto j = static_cast<int>(mainSaveOpIndex.size()) - 1; j >= 0; --j) //close all from right to left
				{
					doClose(_mainDocTab.getBufferByIndex(mainSaveOpIndex[j]), MAIN_VIEW, isSnapshotMode);
				}

				for (auto j = static_cast<int>(subSaveOpIndex.size()) - 1; j >= 0; --j) //close all from right to left
				{
					doClose(_subDocTab.getBufferByIndex(subSaveOpIndex[j]), SUB_VIEW, isSnapshotMode);
				}
				return false;
			}

		}
	}

	// We may have to restore previous view after saving new files
	switchEditViewTo(activeViewID);

	//Then start closing, inactive view first so the active is left open
    if (bothActive())
    {
		//first close all docs in non-current view, which gets closed automatically
		//Set active tab to the last one closed.
		const int viewNo = otherView();
		activateBuffer(_pNonDocTab->getBufferByIndex(0), viewNo);

		for (auto i = static_cast<int>(_pNonDocTab->nbItem()) - 1; i >= 0; --i) //close all from right to left
		{
			doClose(_pNonDocTab->getBufferByIndex(i), viewNo, isSnapshotMode);
		}
    }

	const int viewNo = currentView();
	size_t nbItems = _pDocTab->nbItem();
	activateBuffer(_pDocTab->getBufferByIndex(0), viewNo);
	
	// After activateBuffer() call, if file is deleted, user will decide to keep or not the tab
	// So here we check if the 1st tab is closed or not
	size_t newNbItems = _pDocTab->nbItem();

	if (nbItems > newNbItems) // the 1st tab has been removed
	{
		// active tab move 1 position forward
		active -= 1;
	}

	for (auto i = static_cast<int>(newNbItems) - 1; i >= 0; --i) //close all from right to left
	{
		if (i == active)	//don't close active index
		{
			continue;
		}
		doClose(_pDocTab->getBufferByIndex(i), viewNo, isSnapshotMode);
	}
	return true;
}

bool Notepad_plus::fileSave(BufferID bufferID)
{
	if (bufferID == BUFFER_INVALID)
		bufferID = _pEditView->getCurrentBufferID();

	Buffer * buf = MainFileManager.getBufferByID(bufferID);

	if (buf->isDirty())
	{
		if (buf->isReadOnly()) //cannot save if readonly in Notepad++ or in Windows
		{
			_nativeLangSpeaker.messageBox("ReadOnlyFileCannotBeSaved",
				_pPublicInterface->getHSelf(),
				L"\"$STR_REPLACE$\"\rThe file is read-only and cannot be saved.\rPlease remove read-only then save your file.",
				L"Save Failed - File is Read-Only",
				MB_OK | MB_ICONWARNING,
				0,
				buf->getFullPathName());
			
			return false;
		}

		if (buf->isUntitled())
		{
			return fileSaveAs(bufferID);
		}

		const NppGUI & nppgui = (NppParameters::getInstance()).getNppGUI();
		BackupFeature backup = nppgui._backup;

		if (backup != bak_none && !buf->isLargeFile())
		{
			const wchar_t *fn = buf->getFullPathName();
#ifndef _WIN32
			// Linux port: nppioPathFindFileName() (Buffer.cpp's helper shape)
			// answers the same "past the last path separator" pointer.
			wchar_t *name = nppioPathFindFileName(fn);
#else
			wchar_t *name = ::PathFindFileName(fn);
#endif
			wstring fn_bak;

			if (nppgui._useDir && !nppgui._backupDir.empty())
			{
				// Get the custom directory, make sure it has a trailing slash
				fn_bak = nppgui._backupDir;
#ifndef _WIN32
				// Linux port: the portable directory separator.
				if (fn_bak.back() != L'/')
					fn_bak += L"/";
#else
				if (fn_bak.back() != L'\\')
					fn_bak += L"\\";
#endif
			}
			else
			{
				// Get the current file's directory
				wstring path = fn;
				::pathRemoveFileSpec(path);
				fn_bak = path;
#ifndef _WIN32
				// Linux port: the portable directory separator.
				fn_bak += L"/";
#else
				fn_bak += L"\\";
#endif

				// If verbose, save it in a sub folder
				if (backup == bak_verbose)
				{
#ifndef _WIN32
					// Linux port: the portable directory separator.
					fn_bak += L"nppBackup/";
#else
					fn_bak += L"nppBackup\\";
#endif
				}
			}

			// Expand any environment variables
#ifndef _WIN32
			// Linux port: Common.cpp's expandEnv() expands %VAR% references from
			// the process environment with the same unknown-reference-stays-
			// verbatim rule as ExpandEnvironmentStrings().
			expandEnv(fn_bak);
#else
			wchar_t fn_bak_expanded[MAX_PATH] = { '\0' };
			::ExpandEnvironmentStrings(fn_bak.c_str(), fn_bak_expanded, MAX_PATH);
			fn_bak = fn_bak_expanded;
#endif

			// Make sure the directory exists
			if (!doesDirectoryExist(fn_bak.c_str()))
			{
#ifndef _WIN32
				// Linux port: nppioCreateDirectoryTree() answers
				// SHCreateDirectory's "create every missing intermediate
				// directory" contract.
				nppioCreateDirectoryTree(fn_bak.c_str());
#else
				SHCreateDirectory(NULL, fn_bak.c_str());
#endif
			}

			// Determine what to name the backed-up file
			if (backup == bak_simple)
			{
				fn_bak += name;
				fn_bak += L".bak";
			}
			else if (backup == bak_verbose)
			{
				time_t ltime = time(0);
				const struct tm* today;

				today = localtime(&ltime);
				if (today)
				{
					constexpr int temBufLen = 32;
					wchar_t tmpbuf[temBufLen]{};
					wcsftime(tmpbuf, temBufLen, L"%Y-%m-%d_%H%M%S", today);

					fn_bak += name;
					fn_bak += L".";
					fn_bak += tmpbuf;
					fn_bak += L".bak";
				}
			}

			BOOL doCancel = FALSE;
#ifndef _WIN32
			// Linux port: the backup copy is a plain overwrite copy (copy_file);
			// the CopyFileEx callback/cancel plumbing has no user at this call
			// site (both callback pointers are null and doCancel is never set).
			(void)doCancel;
			const bool isBackupCopySuccessful = nppioCopyFileEx(fn, fn_bak.c_str());
			if (!isBackupCopySuccessful)
#else
			if (!::CopyFileEx(fn, fn_bak.c_str(), nullptr, nullptr, &doCancel, COPY_FILE_NO_BUFFERING))
#endif
			{
				int res = _nativeLangSpeaker.messageBox("FileBackupFailed",
					_pPublicInterface->getHSelf(),
					L"The previous version of the file could not be saved into the backup directory at \"$STR_REPLACE$\".\r\rDo you want to save the current file anyway?",
					L"File Backup Failed",
					MB_YESNO | MB_ICONERROR,
					0,
					fn_bak.c_str());

				if (res == IDNO)
				{
					return false;
				}
			}
		}

		return doSave(bufferID, buf->getFullPathName(), false);
	}

	return false;
}

bool Notepad_plus::fileSaveSpecific(const wstring& fileNameToSave)
{
	BufferID idToSave = _mainDocTab.findBufferByName(fileNameToSave.c_str());
	if (idToSave == BUFFER_INVALID)
	{
		idToSave = _subDocTab.findBufferByName(fileNameToSave.c_str());
	}
    //do not use else syntax, id might be taken from sub doc tab, 
    //in which case fileSave needs to be executed also
	if (idToSave != BUFFER_INVALID)
	{
		fileSave(idToSave);
		checkDocState();
		return true;
	}
	else
	{
		return false;
	}
}

bool Notepad_plus::fileSaveAllConfirm()
{
	bool confirmed = false;

	if (NppParameters::getInstance().getNppGUI()._saveAllConfirm)
	{
		int answer = doSaveAll();

		if (answer == IDYES)
		{
			confirmed = true;
		}

		if (answer == IDRETRY)
		{
			NppParameters::getInstance().getNppGUI()._saveAllConfirm = false;
			//uncheck the "Enable save all confirm dialog" checkbox in Preference-> MISC settings
			_preference._miscSubDlg.setChecked(IDC_CHECK_SAVEALLCONFIRM, false);
			confirmed = true;
		}
	}
	else
	{
		confirmed = true;
	}

	return confirmed;
}

size_t Notepad_plus::getNbDirtyBuffer(int view)
{
	if (view != MAIN_VIEW && view != SUB_VIEW)
		return 0;
	DocTabView* pDocTabView = &_mainDocTab;
	if (view == SUB_VIEW)
		pDocTabView = &_subDocTab;

	size_t count = 0;
	for (size_t i = 0; i < pDocTabView->nbItem(); ++i)
	{
		BufferID id = pDocTabView->getBufferByIndex(i);
		Buffer* buf = MainFileManager.getBufferByID(id);

		if (buf->isDirty())
		{
			++count;
		}
	}
	return count;
}

bool Notepad_plus::fileSaveAll()
{
	size_t nbDirty = getNbDirtyBuffer(MAIN_VIEW) + getNbDirtyBuffer(SUB_VIEW);

	if (!nbDirty)
		return false;

	Buffer* curBuf = _pEditView->getCurrentBuffer();
	if (nbDirty == 1 && curBuf->isDirty())
	{
		fileSave(curBuf);
	}
	else if (fileSaveAllConfirm())
	{
		if (viewVisible(MAIN_VIEW))
		{
			for (size_t i = 0; i < _mainDocTab.nbItem(); ++i)
			{
				BufferID idToSave = _mainDocTab.getBufferByIndex(i);
				fileSave(idToSave);
			}
		}

		if (viewVisible(SUB_VIEW))
		{
			for (size_t i = 0; i < _subDocTab.nbItem(); ++i)
			{
				BufferID idToSave = _subDocTab.getBufferByIndex(i);
				fileSave(idToSave);
			}
		}
		checkDocState();
	}
	return true;
}

bool Notepad_plus::fileSaveAs(BufferID bufferID, bool isSaveCopy)
{
	if (bufferID == BUFFER_INVALID)
		bufferID = _pEditView->getCurrentBufferID();

	Buffer * buf = MainFileManager.getBufferByID(bufferID);

	wstring origPathname = buf->getFullPathName();
	bool wasUntitled = buf->isUntitled();

	CustomFileDialog fDlg(_pPublicInterface->getHSelf());

	fDlg.setExtFilter(L"All types", L".*");

	LangType langType = buf->getLangType();

	const bool defaultAllTypes = NppParameters::getInstance().getNppGUI()._setSaveDlgExtFiltToAllTypes;
	const int langTypeIndex = setFileOpenSaveDlgFilters(fDlg, false, langType);
	
	fDlg.setDefFileName(buf->getFileName());

	fDlg.setExtIndex(langTypeIndex + 1); // +1 for "All types"

	fDlg.setSaveAsCopy(isSaveCopy);

	wstring localizedTitle;
	if (isSaveCopy)
	{
		localizedTitle = _nativeLangSpeaker.getNativeLangMenuString(IDM_FILE_SAVECOPYAS, L"Save a Copy As", true);
	}
	else
	{
		localizedTitle = _nativeLangSpeaker.getNativeLangMenuString(IDM_FILE_SAVEAS, L"Save As", true);
	}
	fDlg.setTitle(localizedTitle.c_str());

	const wstring checkboxLabel = _nativeLangSpeaker.getLocalizedStrFromID("file-save-assign-type", L"&Append extension");
	fDlg.enableFileTypeCheckbox(checkboxLabel, !defaultAllTypes);

	// Disable file autodetection before opening save dialog to prevent use-after-delete bug.
	NppParameters& nppParam = NppParameters::getInstance();
	auto cdBefore = nppParam.getNppGUI()._fileAutoDetection;
	(nppParam.getNppGUI())._fileAutoDetection = cdDisabled;

	wstring fn = fDlg.doSaveDlg();

	// Remember the selected state
	(nppParam.getNppGUI())._setSaveDlgExtFiltToAllTypes = !fDlg.getFileTypeCheckboxValue();

	// Enable file autodetection again.
	(nppParam.getNppGUI())._fileAutoDetection = cdBefore;

	if (!fn.empty())
	{
		BufferID other = _pDocTab->findBufferByName(fn.c_str());
		if (other == BUFFER_INVALID)
			other = _pNonDocTab->findBufferByName(fn.c_str());

		if (other == BUFFER_INVALID // both (current and other) views don't contain the same file (path), "Save As" action is allowed.
			|| other->getID() == bufferID->getID()) // or if user saves the file by using "Save As" instead of "Save" (ie. in "Save As" dialog to chooses the same file), then it's still legit.
		{
			bool res = doSave(bufferID, fn.c_str(), isSaveCopy);
			//Changing lexer after save seems to work properly
			if (!wasUntitled && !isSaveCopy)
			{
				_lastRecentFileList.add(origPathname.c_str());
			}

			// If file is replaced then remove it from recent list
			if (res && !isSaveCopy)
			{
				_lastRecentFileList.remove(fn.c_str());
			}

			if (res && isSaveCopy && fDlg.getOpenTheCopyAfterSaveAsCopy())
			{
				BufferID bid = doOpen(fn);
				if (bid != BUFFER_INVALID)
				{
					switchToFile(bid);
				}
			}

			return res;
		}
		else		//cannot save, other view has buffer already open, activate it
		{
			_nativeLangSpeaker.messageBox("FileAlreadyOpenedInNpp",
				_pPublicInterface->getHSelf(),
				L"The file is already opened in Notepad++.",
				L"ERROR",
				MB_OK | MB_ICONSTOP);
			switchToFile(other);
			return false;
		}
	}
	else // cancel button is pressed
	{
		checkModifiedDocument(true);
		return false;
	}
}

bool Notepad_plus::fileRename(BufferID bufferID)
{
	if (bufferID == BUFFER_INVALID)
		bufferID = _pEditView->getCurrentBufferID();

	Buffer * buf = MainFileManager.getBufferByID(bufferID);

	SCNotification scnN{};
	scnN.nmhdr.code = NPPN_FILEBEFORERENAME;
	scnN.nmhdr.hwndFrom = _pPublicInterface->getHSelf();
	scnN.nmhdr.idFrom = (uptr_t)bufferID;

	bool success = false;
	wstring oldFileNamePath = buf->getFullPathName();
	bool isFileExisting = doesFileExist(oldFileNamePath.c_str());
	if (isFileExisting)
	{
		CustomFileDialog fDlg(_pPublicInterface->getHSelf());

		fDlg.setExtFilter(L"All types", L".*");
		setFileOpenSaveDlgFilters(fDlg, false);
		fDlg.setFolder(buf->getFullPathName());
		fDlg.setDefFileName(buf->getFileName());

		wstring localizedRename = _nativeLangSpeaker.getNativeLangMenuString(IDM_FILE_RENAME, L"Rename", true);
		fDlg.setTitle(localizedRename.c_str());

		std::wstring fn = fDlg.doSaveDlg();

		if (!fn.empty())
		{
			_pluginsManager.notify(&scnN);
			success = MainFileManager.moveFile(bufferID, fn.c_str());
			scnN.nmhdr.code = success ? NPPN_FILERENAMED : NPPN_FILERENAMECANCEL;
			_pluginsManager.notify(&scnN);
		}
	}
	else
	{
		// We are just going to rename the tab nothing else
		// So just rename the tab and rename the backup file too if applicable

		wstring staticName = _nativeLangSpeaker.getLocalizedStrFromID("tabrename-newname", L"New name");

		StringDlg strDlg;
		wstring title = _nativeLangSpeaker.getLocalizedStrFromID("tabrename-title", L"Rename Current Tab");
		strDlg.init(_pPublicInterface->getHinst(), _pPublicInterface->getHSelf(), title.c_str(), staticName.c_str(), buf->getFileName(), langNameLenMax - 1, filenameReservedChars.c_str(), true);

		wchar_t *tabNewName = reinterpret_cast<wchar_t *>(strDlg.doDialog());
		if (tabNewName)
		{
			if (oldFileNamePath == tabNewName) // No change but user clicks on OK
				return false;

			wstring tabNewNameStr = tabNewName;
			trim(tabNewNameStr); // No leading and trailing space allowed

			BufferID sameNamedBufferId = _pDocTab->findBufferByName(tabNewNameStr.c_str());
			if (sameNamedBufferId == BUFFER_INVALID)
			{
				sameNamedBufferId = _pNonDocTab->findBufferByName(tabNewNameStr.c_str());
			}
			
			if (sameNamedBufferId != BUFFER_INVALID)
			{
				_nativeLangSpeaker.messageBox("RenameTabTemporaryNameAlreadyInUse",
					_pPublicInterface->getHSelf(),
					L"The specified name is already in use on another tab.",
					L"Rename failed",
					MB_OK | MB_ICONSTOP);
			}
			else if (tabNewNameStr.empty())
			{
				_nativeLangSpeaker.messageBox("RenameTabTemporaryNameIsEmpty",
					_pPublicInterface->getHSelf(),
					L"The specified name cannot be empty, or it cannot contain only space(s) or TAB(s).",
					L"Rename failed",
					MB_OK | MB_ICONSTOP);
			}
			else // The change will be done here
			{
				_pluginsManager.notify(&scnN); // send NPPN_FILEBEFORERENAME

				buf->setFileName(tabNewNameStr.c_str());

				scnN.nmhdr.code = NPPN_FILERENAMED;
				_pluginsManager.notify(&scnN);

				success = true;
				buf->setUntitledTabRenamedStatus(true);

				bool isSnapshotMode = NppParameters::getInstance().getNppGUI().isSnapshotMode();
				if (isSnapshotMode)
				{
					wstring oldBackUpFileName = buf->getBackupFileName();
					if (oldBackUpFileName.empty())
						return success;

					wstring newBackUpFileName = oldBackUpFileName;
					newBackUpFileName.replace(newBackUpFileName.rfind(oldFileNamePath), oldFileNamePath.length(), tabNewNameStr);

#ifndef _WIN32
					// Linux port: ReplaceFile() and MoveFileExW(...,
					// MOVEFILE_REPLACE_EXISTING) both leave newBackUpFileName carrying
					// the old backup's content; POSIX rename() is exactly that atomic
					// replace, with a copy+delete fallback for cross-device backup
					// directories (nppioReplaceOrMoveFile).
					nppioReplaceOrMoveFile(oldBackUpFileName, newBackUpFileName);
#else
					if (doesFileExist(newBackUpFileName.c_str()))
						::ReplaceFile(newBackUpFileName.c_str(), oldBackUpFileName.c_str(), nullptr, REPLACEFILE_IGNORE_MERGE_ERRORS | REPLACEFILE_IGNORE_ACL_ERRORS, 0, 0);
					else
						::MoveFileEx(oldBackUpFileName.c_str(), newBackUpFileName.c_str(), MOVEFILE_REPLACE_EXISTING);
#endif

					buf->setBackupFileName(newBackUpFileName);
				}
			}
		}
	}

	return success;
}

// Make a temporary tab name from first line of document
bool Notepad_plus::useFirstLineAsTabName(BufferID bufferID)
{
	if (bufferID == BUFFER_INVALID)
		return false;
	Buffer* buffer = MainFileManager.getBufferByID(bufferID);

	wstring content1stLineTabName = _pEditView->getLine(0);
	buffer->normalizeTabName(content1stLineTabName);
	if (content1stLineTabName.empty())
		return false;

	// check whether there is any buffer with the same name
	BufferID sameNamedBufferId = _pDocTab->findBufferByName(content1stLineTabName.c_str());
	if (sameNamedBufferId == BUFFER_INVALID)
		sameNamedBufferId = _pNonDocTab->findBufferByName(content1stLineTabName.c_str());

	if (content1stLineTabName != buffer->getFileName() && sameNamedBufferId == BUFFER_INVALID)
	{
		// notify tab name changing
		SCNotification scnNotif{};
		scnNotif.nmhdr.code = NPPN_FILEBEFORERENAME;
		scnNotif.nmhdr.hwndFrom = _pPublicInterface->getHSelf();
		scnNotif.nmhdr.idFrom = (uptr_t)buffer->getID();
		_pluginsManager.notify(&scnNotif);

		// backup old file path
		wstring oldFileNamePath = buffer->getFullPathName();

		// set tab name
		buffer->setFileName(content1stLineTabName.c_str());

		// notify tab renamed
		scnNotif.nmhdr.code = NPPN_FILERENAMED;
		_pluginsManager.notify(&scnNotif);

		// for the backup system
		wstring oldBackUpFileName = buffer->getBackupFileName();
		bool isSnapshotMode = NppParameters::getInstance().getNppGUI().isSnapshotMode();
		if (isSnapshotMode && !oldBackUpFileName.empty())
		{
			wstring newBackUpFileName = oldBackUpFileName;
			newBackUpFileName.replace(newBackUpFileName.rfind(oldFileNamePath), oldFileNamePath.length(), content1stLineTabName);

#ifndef _WIN32
			// Linux port: see the backup-swap note in fileRename(); the same
			// ReplaceFile/MoveFileEx pair reduces to the same portable rename.
			nppioReplaceOrMoveFile(oldBackUpFileName, newBackUpFileName);
#else
			if (doesFileExist(newBackUpFileName.c_str()))
				::ReplaceFile(newBackUpFileName.c_str(), oldBackUpFileName.c_str(), nullptr, REPLACEFILE_IGNORE_MERGE_ERRORS | REPLACEFILE_IGNORE_ACL_ERRORS, 0, 0);
			else
				::MoveFileEx(oldBackUpFileName.c_str(), newBackUpFileName.c_str(), MOVEFILE_REPLACE_EXISTING);
#endif

			buffer->setBackupFileName(newBackUpFileName);
		}

		return true;
	}

	return false;
}

bool Notepad_plus::fileRenameUntitledPluginAPI(BufferID id, const wchar_t* tabNewName)
{
	if (tabNewName == nullptr) return false;

	BufferID bufferID = id;
	if (id == BUFFER_INVALID)
	{
		bufferID = _pEditView->getCurrentBufferID();
	}

	int bufferIndex = MainFileManager.getBufferIndexByID(bufferID);
	if (bufferIndex == -1) return false;

	Buffer* buf = MainFileManager.getBufferByIndex(bufferIndex);

	if (buf == nullptr || !buf->isUntitled()) return false;

	// We are just going to rename the tab nothing else
	// So just rename the tab and rename the backup file too if applicable

	std::wstring tabNewNameStr = tabNewName;

	trim(tabNewNameStr); // No leading and trailing space allowed

	if (tabNewNameStr.empty()) return false;

	if (tabNewNameStr.length() > langNameLenMax - 1) return false;

	if (tabNewNameStr.find_first_of(filenameReservedChars) != std::wstring::npos) return false;

	BufferID sameNamedBufferId = _pDocTab->findBufferByName(tabNewNameStr.c_str());
	if (sameNamedBufferId == BUFFER_INVALID)
	{
		sameNamedBufferId = _pNonDocTab->findBufferByName(tabNewNameStr.c_str());
	}

	if (sameNamedBufferId != BUFFER_INVALID) return false;


	SCNotification scnN{};
	scnN.nmhdr.code = NPPN_FILEBEFORERENAME;
	scnN.nmhdr.hwndFrom = _pPublicInterface->getHSelf();
	scnN.nmhdr.idFrom = (uptr_t)bufferID;
	_pluginsManager.notify(&scnN);

	wstring oldName = buf->getFullPathName();
	buf->setFileName(tabNewNameStr.c_str());

	scnN.nmhdr.code = NPPN_FILERENAMED;
	_pluginsManager.notify(&scnN);

	buf->setUntitledTabRenamedStatus(true);

	bool isSnapshotMode = NppParameters::getInstance().getNppGUI().isSnapshotMode();
	if (isSnapshotMode)
	{
		wstring oldBackUpFileName = buf->getBackupFileName();
		if (oldBackUpFileName.empty())
		{
			return true;
		}

		wstring newBackUpFileName = oldBackUpFileName;
		newBackUpFileName.replace(newBackUpFileName.rfind(oldName), oldName.length(), tabNewNameStr);

#ifndef _WIN32
		// Linux port: see the backup-swap note in fileRename(); the same
		// ReplaceFile/MoveFileEx pair reduces to the same portable rename.
		nppioReplaceOrMoveFile(oldBackUpFileName, newBackUpFileName);
#else
		if (doesFileExist(newBackUpFileName.c_str()))
			::ReplaceFile(newBackUpFileName.c_str(), oldBackUpFileName.c_str(), nullptr, REPLACEFILE_IGNORE_MERGE_ERRORS | REPLACEFILE_IGNORE_ACL_ERRORS, 0, 0);
		else
			::MoveFileEx(oldBackUpFileName.c_str(), newBackUpFileName.c_str(), MOVEFILE_REPLACE_EXISTING);
#endif

		buf->setBackupFileName(newBackUpFileName);
	}

	return true;
}

bool Notepad_plus::fileDelete(BufferID id)
{
	BufferID bufferID = id;
	if (id == BUFFER_INVALID)
		bufferID = _pEditView->getCurrentBufferID();

	Buffer * buf = MainFileManager.getBufferByID(bufferID);
	const wchar_t *fileNamePath = buf->getFullPathName();

	bool goAhead = (doDeleteOrNot(fileNamePath) == IDOK);

	if (goAhead)
	{
		SCNotification scnN{};
		scnN.nmhdr.code = NPPN_FILEBEFOREDELETE;
		scnN.nmhdr.hwndFrom = _pPublicInterface->getHSelf();
		scnN.nmhdr.idFrom = (uptr_t)bufferID;
		_pluginsManager.notify(&scnN);

		if (!MainFileManager.deleteFile(bufferID))
		{
			_nativeLangSpeaker.messageBox("DeleteFileFailed",
				_pPublicInterface->getHSelf(),
				L"Delete File failed",
				L"Delete File",
				MB_OK);

			scnN.nmhdr.code = NPPN_FILEDELETEFAILED;
			_pluginsManager.notify(&scnN);

			return false;
		}
		bool isSnapshotMode = NppParameters::getInstance().getNppGUI().isSnapshotMode();
		doClose(bufferID, MAIN_VIEW, isSnapshotMode);
		doClose(bufferID, SUB_VIEW, isSnapshotMode);

		scnN.nmhdr.code = NPPN_FILEDELETED;
		_pluginsManager.notify(&scnN);

		return true;
	}
	return false;
}

void Notepad_plus::fileOpen()
{
	CustomFileDialog fDlg(_pPublicInterface->getHSelf());
	wstring localizedTitle = _nativeLangSpeaker.getNativeLangMenuString(IDM_FILE_OPEN, L"Open", true);
	fDlg.setTitle(localizedTitle.c_str());
	fDlg.setExtFilter(L"All types", L".*");

	setFileOpenSaveDlgFilters(fDlg, true);

	BufferID lastOpened = BUFFER_INVALID;
	const auto& fns = fDlg.doOpenMultiFilesDlg();
	size_t sz = fns.size();
	for (size_t i = 0 ; i < sz ; ++i)
	{
		BufferID test = doOpen(fns.at(i).c_str());
		if (test != BUFFER_INVALID)
			lastOpened = test;
	}

	if (lastOpened != BUFFER_INVALID)
	{
		switchToFile(lastOpened);
	}
}


void Notepad_plus::fileNew()
{
	BufferID newBufID = MainFileManager.newEmptyDocument();
	if (newBufID != BUFFER_INVALID)
	{
		loadBufferIntoView(newBufID, currentView(), true); // true, because we want multiple new files if possible
		switchToFile(newBufID);
	}
}


bool Notepad_plus::fileReload()
{
	assert(_pEditView != nullptr);
	BufferID buf = _pEditView->getCurrentBufferID();
	return doReload(buf, buf->isDirty());
}


bool Notepad_plus::isFileSession(const wchar_t * filename)
{
	// if file2open matches the ext of user defined session file ext, then it'll be opened as a session
	const wchar_t *definedSessionExt = NppParameters::getInstance().getNppGUI()._definedSessionExt.c_str();
	if (*definedSessionExt != '\0')
	{
		wstring fncp = filename;
#ifndef _WIN32
		// Linux port: nppioPathFindExtension() (Buffer.cpp's helper shape)
		// answers the same "last dot of the last component" pointer.
		wchar_t *pExt = nppioPathFindExtension(fncp.c_str());
#else
		wchar_t *pExt = PathFindExtension(fncp.c_str());
#endif

		wstring usrSessionExt = L"";
		if (*definedSessionExt != '.')
		{
			usrSessionExt += L".";
		}
		usrSessionExt += definedSessionExt;

#ifndef _WIN32
		// Linux port: nppioWcsicmp() is wcscasecmp (Buffer.cpp rule).
		if (!nppioWcsicmp(pExt, usrSessionExt.c_str()))
#else
		if (!_wcsicmp(pExt, usrSessionExt.c_str()))
#endif
		{
			return true;
		}
	}
	return false;
}

bool Notepad_plus::isFileWorkspace(const wchar_t * filename)
{
	// if filename matches the ext of user defined workspace file ext, then it'll be opened as a workspace
	const wchar_t *definedWorkspaceExt = NppParameters::getInstance().getNppGUI()._definedWorkspaceExt.c_str();
	if (*definedWorkspaceExt != '\0')
	{
		wstring fncp = filename;
#ifndef _WIN32
		// Linux port: nppioPathFindExtension() (Buffer.cpp's helper shape)
		// answers the same "last dot of the last component" pointer.
		wchar_t *pExt = nppioPathFindExtension(fncp.c_str());
#else
		wchar_t *pExt = PathFindExtension(fncp.c_str());
#endif

		wstring usrWorkspaceExt = L"";
		if (*definedWorkspaceExt != '.')
		{
			usrWorkspaceExt += L".";
		}
		usrWorkspaceExt += definedWorkspaceExt;

#ifndef _WIN32
		// Linux port: nppioWcsicmp() is wcscasecmp (Buffer.cpp rule).
		if (!nppioWcsicmp(pExt, usrWorkspaceExt.c_str()))
#else
		if (!_wcsicmp(pExt, usrWorkspaceExt.c_str()))
#endif
		{
			return true;
		}
	}
	return false;
}

void Notepad_plus::loadLastSession()
{
	NppParameters& nppParams = NppParameters::getInstance();
	const NppGUI & nppGui = nppParams.getNppGUI();
	Session lastSession = nppParams.getSession();
	bool isSnapshotMode = nppGui.isSnapshotMode();
	_isFolding = true;
    loadSession(lastSession, isSnapshotMode);
	_isFolding = false;
}

bool Notepad_plus::loadSession(Session & session, bool isSnapshotMode, const wchar_t* userCreatedSessionName)
{
	NppParameters& nppParam = NppParameters::getInstance();
	const NppGUI& nppGUI = nppParam.getNppGUI();

	nppParam.setTheWarningHasBeenGiven(false);

	bool allSessionFilesLoaded = true;
	BufferID lastOpened = BUFFER_INVALID;
	//size_t i = 0;
	showView(MAIN_VIEW);
	switchEditViewTo(MAIN_VIEW);	//open files in main

	int mainIndex2Update = -1;

	// no session
	if (!session.nbMainFiles() && !session.nbSubFiles())
	{
		Buffer* buf = getCurrentBuffer();
		if (nppParam.getNativeLangSpeaker()->isRTL() && nppParam.getNativeLangSpeaker()->isEditZoneRTL())
			buf->setRTL(true);

		_mainEditView.changeTextDirection(buf->isRTL());
		return true;
	}

	for (size_t i = 0; i < session.nbMainFiles() ; )
	{
		const wchar_t *pFn = session._mainViewFiles[i]._fileName.c_str();

		if (isFileSession(pFn) || isFileWorkspace(pFn))
		{
			vector<sessionFileInfo>::iterator posIt = session._mainViewFiles.begin() + i;
			session._mainViewFiles.erase(posIt);
			continue;	//skip session files, not supporting recursive sessions or embedded workspace files
		}
#ifndef	_WIN64
		bool isWow64Off = false;
		if (!doesFileExist(pFn))
		{
			nppParam.safeWow64EnableWow64FsRedirection(FALSE);
			isWow64Off = true;
		}
#endif
		if (doesFileExist(pFn))
		{
			if (isSnapshotMode && !session._mainViewFiles[i]._backupFilePath.empty())
				lastOpened = doOpen(pFn, false, false, session._mainViewFiles[i]._encoding, session._mainViewFiles[i]._backupFilePath.c_str(), session._mainViewFiles[i]._originalFileLastModifTimestamp);
			else
				lastOpened = doOpen(pFn, false, false, session._mainViewFiles[i]._encoding);
		}
		else if (isSnapshotMode && doesFileExist(session._mainViewFiles[i]._backupFilePath.c_str()))
		{
			lastOpened = doOpen(pFn, false, false, session._mainViewFiles[i]._encoding, session._mainViewFiles[i]._backupFilePath.c_str(), session._mainViewFiles[i]._originalFileLastModifTimestamp);
		}
		else
		{
			BufferID foundBufID = MainFileManager.getBufferFromName(pFn);
			if (foundBufID == BUFFER_INVALID)
				lastOpened = nppGUI._keepSessionAbsentFileEntries ? MainFileManager.newPlaceholderDocument(pFn, MAIN_VIEW, userCreatedSessionName) : BUFFER_INVALID;
		}
#ifndef	_WIN64
		if (isWow64Off)
		{
			nppParam.safeWow64EnableWow64FsRedirection(TRUE);
			isWow64Off = false;
		}
#endif
		if (lastOpened != BUFFER_INVALID)
		{
			showView(MAIN_VIEW);
			const wchar_t* pLn = nullptr;
			LangType langTypeToSet = L_TEXT;
			Buffer* buf = MainFileManager.getBufferByID(lastOpened);

			if (!buf->isLargeFile())
			{
				pLn = session._mainViewFiles[i]._langName.c_str();

				int id = getLangFromMenuName(pLn);
				
				if (!id) // it could be due to the hidden language from the sub-menu "Languages"
				{
					for (size_t k = 0; k < nppGUI._excludedLangList.size(); ++k) // try to find it in exclude lang list
					{
						if (nppGUI._excludedLangList[k]._langName == pLn)
						{
							langTypeToSet = nppGUI._excludedLangList[k]._langType;
							break;
						}
					}
				}
				else if (id != IDM_LANG_USER)
					langTypeToSet = menuID2LangType(id);

				if (langTypeToSet == L_EXTERNAL)
					langTypeToSet = (LangType)(id - IDM_LANG_EXTERNAL + L_EXTERNAL);
			}
			

			if (session._mainViewFiles[i]._foldStates.size() > 0)
			{
				if (buf == _mainEditView.getCurrentBuffer()) // current document
					// Set folding state in the current document
					mainIndex2Update = static_cast<int>(i);
				else
					// Set fold states in the buffer
					buf->setHeaderLineState(session._mainViewFiles[i]._foldStates, &_mainEditView);
			}

			buf->setPosition(session._mainViewFiles[i], &_mainEditView);
			buf->setMapPosition(session._mainViewFiles[i]._mapPos);
			buf->setLangType(langTypeToSet, pLn);
			if (session._mainViewFiles[i]._encoding != -1)
				buf->setEncoding(session._mainViewFiles[i]._encoding);

			buf->setUserReadOnly(session._mainViewFiles[i]._isUserReadOnly || nppGUI._isFullReadOnly || nppGUI._isFullReadOnlySavingForbidden);

			buf->setPinned(session._mainViewFiles[i]._isPinned);

			buf->setUntitledTabRenamedStatus(session._mainViewFiles[i]._isUntitledTabRenamed);

			if (isSnapshotMode && !session._mainViewFiles[i]._backupFilePath.empty() && doesFileExist(session._mainViewFiles[i]._backupFilePath.c_str()))
				buf->setDirty(true);

			buf->setRTL(session._mainViewFiles[i]._isRTL);
			if (i == 0 && session._activeMainIndex == 0)
				_mainEditView.changeTextDirection(buf->isRTL());

			if (!buf->isLargeFile() || !nppGUI._largeFileRestriction._deactivateWordWrap) // a large file keeps word wrap off
				buf->setWordWrap(session._mainViewFiles[i]._isWordWrap);
			if (buf == _mainEditView.getCurrentBuffer()) // already shown
				_mainEditView.wrap(buf->isWordWrap());

			_mainDocTab.setIndividualTabColour(lastOpened, session._mainViewFiles[i]._individualTabColour);

			//Force in the document so we can add the markers
			//Don't use default methods because of performance
			Document prevDoc = _mainEditView.execute(SCI_GETDOCPOINTER);
			unsigned long MODEVENTMASK_ON = nppParam.getScintillaModEventMask();
			_mainEditView.execute(SCI_SETMODEVENTMASK, MODEVENTMASK_OFF);
			_mainEditView.execute(SCI_SETDOCPOINTER, 0, buf->getDocument());
			_mainEditView.execute(SCI_SETMODEVENTMASK, MODEVENTMASK_ON);
			for (size_t j = 0, len = session._mainViewFiles[i]._marks.size(); j < len ; ++j)
			{
				_mainEditView.execute(SCI_MARKERADD, session._mainViewFiles[i]._marks[j], MARK_BOOKMARK);
			}
			_mainEditView.execute(SCI_SETMODEVENTMASK, MODEVENTMASK_OFF);
			_mainEditView.execute(SCI_SETDOCPOINTER, 0, prevDoc);
			_mainEditView.execute(SCI_SETMODEVENTMASK, MODEVENTMASK_ON);
			++i;
		}
		else
		{
			vector<sessionFileInfo>::iterator posIt = session._mainViewFiles.begin() + i;
			session._mainViewFiles.erase(posIt);
			allSessionFilesLoaded = false;
		}
	}

	if (mainIndex2Update != -1)
	{
		_isFolding = true;
		_mainEditView.syncFoldStateWith(session._mainViewFiles[mainIndex2Update]._foldStates);
		_isFolding = false;
	}


	showView(SUB_VIEW);
	switchEditViewTo(SUB_VIEW);	//open files in sub
	int subIndex2Update = -1;

	bool shouldQueryMainViewForClones = (session.nbMainFiles() > 0); // only if it has real docs/tabs (a view has also its implicit doc/tab otherwise)

	for (size_t k = 0 ; k < session.nbSubFiles() ; )
	{
		const wchar_t *pFn = session._subViewFiles[k]._fileName.c_str();

		if (isFileSession(pFn) || isFileWorkspace(pFn))
		{
			vector<sessionFileInfo>::iterator posIt = session._subViewFiles.begin() + k;
			session._subViewFiles.erase(posIt);
			continue;	//skip session files, not supporting recursive sessions or embedded workspace files
		}
#ifndef	_WIN64
		bool isWow64Off = false;
		if (!doesFileExist(pFn))
		{
			nppParam.safeWow64EnableWow64FsRedirection(FALSE);
			isWow64Off = true;
		}
#endif
		if (doesFileExist(pFn) || (isSnapshotMode && doesFileExist(session._subViewFiles[k]._backupFilePath.c_str())))
		{
			//check if already open in main. If so, clone
			BufferID clonedBuf = BUFFER_INVALID;
			if (shouldQueryMainViewForClones)
				clonedBuf = _mainDocTab.findBufferByName(pFn);

			if (clonedBuf != BUFFER_INVALID)
			{
				loadBufferIntoView(clonedBuf, SUB_VIEW);
				lastOpened = clonedBuf;
			}
			else
			{
				if (isSnapshotMode && !session._subViewFiles[k]._backupFilePath.empty())
					lastOpened = doOpen(pFn, false, false, session._subViewFiles[k]._encoding, session._subViewFiles[k]._backupFilePath.c_str(), session._subViewFiles[k]._originalFileLastModifTimestamp);
				else
					lastOpened = doOpen(pFn, false, false, session._subViewFiles[k]._encoding);
			}
		}
		else
		{
			BufferID foundBufID = MainFileManager.getBufferFromName(pFn);
			if (foundBufID == BUFFER_INVALID)
				lastOpened = nppGUI._keepSessionAbsentFileEntries ? MainFileManager.newPlaceholderDocument(pFn, SUB_VIEW, userCreatedSessionName) : BUFFER_INVALID;
		}
#ifndef	_WIN64
		if (isWow64Off)
		{
			nppParam.safeWow64EnableWow64FsRedirection(TRUE);
			isWow64Off = false;
		}
#endif

		if (lastOpened != BUFFER_INVALID)
		{
			showView(SUB_VIEW);
			if (canHideView(MAIN_VIEW))
				hideView(MAIN_VIEW);
			const wchar_t *pLn = session._subViewFiles[k]._langName.c_str();
			int id = getLangFromMenuName(pLn);
			LangType typeToSet = L_TEXT;

			if (id != 0)
				typeToSet = menuID2LangType(id);
			if (typeToSet == L_EXTERNAL )
				typeToSet = static_cast<LangType>(id - IDM_LANG_EXTERNAL + L_EXTERNAL);

			Buffer * buf = MainFileManager.getBufferByID(lastOpened);

			// Set fold states
			if (session._subViewFiles[k]._foldStates.size() > 0)
			{
				if (buf == _subEditView.getCurrentBuffer()) // current document
					// Set folding state in the current document
					subIndex2Update = static_cast<int>(k);
				else
					// Set fold states in the buffer
					buf->setHeaderLineState(session._subViewFiles[k]._foldStates, &_subEditView);
			}

			buf->setPosition(session._subViewFiles[k], &_subEditView);
			buf->setMapPosition(session._subViewFiles[k]._mapPos);
			if (typeToSet == L_USER)
			{
#ifndef _WIN32
				// Linux port: lstrcmp() is case-sensitive wcscmp in disguise
				// (Buffer.cpp rule).
				if (!wcscmp(pLn, L"User Defined"))
#else
				if (!lstrcmp(pLn, L"User Defined"))
#endif
				{
					pLn = L"";	//default user defined
				}
			}
			buf->setLangType(typeToSet, pLn);
			buf->setEncoding(session._subViewFiles[k]._encoding);
			buf->setUserReadOnly(session._subViewFiles[k]._isUserReadOnly || nppGUI._isFullReadOnly || nppGUI._isFullReadOnlySavingForbidden);
			buf->setPinned(session._subViewFiles[k]._isPinned);

			buf->setUntitledTabRenamedStatus(session._subViewFiles[k]._isUntitledTabRenamed);

			if (isSnapshotMode && !session._subViewFiles[k]._backupFilePath.empty() && doesFileExist(session._subViewFiles[k]._backupFilePath.c_str()))
				buf->setDirty(true);

			buf->setRTL(session._subViewFiles[k]._isRTL);
			if (!buf->isLargeFile() || !nppGUI._largeFileRestriction._deactivateWordWrap) // a large file keeps word wrap off
				buf->setWordWrap(session._subViewFiles[k]._isWordWrap);
			if (buf == _subEditView.getCurrentBuffer()) // already shown
				_subEditView.wrap(buf->isWordWrap());

			_subDocTab.setIndividualTabColour(lastOpened, session._subViewFiles[k]._individualTabColour);

			//Force in the document so we can add the markers
			//Don't use default methods because of performance
			Document prevDoc = _subEditView.execute(SCI_GETDOCPOINTER);
			unsigned long MODEVENTMASK_ON = nppParam.getScintillaModEventMask();
			_subEditView.execute(SCI_SETMODEVENTMASK, MODEVENTMASK_OFF);
			_subEditView.execute(SCI_SETDOCPOINTER, 0, buf->getDocument());
			_subEditView.execute(SCI_SETMODEVENTMASK, MODEVENTMASK_ON);
			for (size_t j = 0, len = session._subViewFiles[k]._marks.size(); j < len ; ++j)
			{
				_subEditView.execute(SCI_MARKERADD, session._subViewFiles[k]._marks[j], MARK_BOOKMARK);
			}
			_subEditView.execute(SCI_SETMODEVENTMASK, MODEVENTMASK_OFF);
			_subEditView.execute(SCI_SETDOCPOINTER, 0, prevDoc);
			_subEditView.execute(SCI_SETMODEVENTMASK, MODEVENTMASK_ON);

			++k;
		}
		else
		{
			vector<sessionFileInfo>::iterator posIt = session._subViewFiles.begin() + k;
			session._subViewFiles.erase(posIt);
			allSessionFilesLoaded = false;
		}
	}
	if (subIndex2Update != -1)
	{
		_isFolding = true;
		_subEditView.syncFoldStateWith(session._subViewFiles[subIndex2Update]._foldStates);
		_isFolding = false;
	}

	_mainEditView.restoreCurrentPosPreStep();
	_subEditView.restoreCurrentPosPreStep();

	if (session._activeMainIndex < session._mainViewFiles.size())
	{
		const wchar_t* fileName = session._mainViewFiles[session._activeMainIndex]._fileName.c_str();
		BufferID buf = _mainDocTab.findBufferByName(fileName);
		if (buf != BUFFER_INVALID)
			activateBuffer(buf, MAIN_VIEW);
	}

	if (session._activeSubIndex < session._subViewFiles.size())
	{
		const wchar_t* fileName = session._subViewFiles[session._activeSubIndex]._fileName.c_str();
		BufferID buf = _subDocTab.findBufferByName(fileName);
		if (buf != BUFFER_INVALID)
			activateBuffer(buf, SUB_VIEW);
	}

	if ((session.nbSubFiles() > 0) && (session._activeView == MAIN_VIEW || session._activeView == SUB_VIEW))
		switchEditViewTo(static_cast<int>(session._activeView));
	else
		switchEditViewTo(MAIN_VIEW);

	if (canHideView(otherView()))
		hideView(otherView());
	else if (canHideView(currentView()))
		hideView(currentView());

	checkSyncState();

	if (_pDocumentListPanel)
		_pDocumentListPanel->reload();

	if (userCreatedSessionName && !session._fileBrowserRoots.empty())
	{
		// If the session is user's created session but not session.xml, we force to launch Folder as Workspace and add roots
		std::vector<std::wstring> dummy; // use nppParam.getFileBrowserRoots() instead

		launchFileBrowser(dummy, session._fileBrowserSelectedItem, true, &(session._fileBrowserRoots));
	}

	// Especially File status auto-detection set on "Enable for all opened files":  nppGUI._fileAutoDetection & cdEnabled4AllFiles
	// when "Remember inaccessible files from past session" is enabled:             nppGUI._keepSessionAbsentFileEntries
	// there are some (or 1) absent files:                                          nppParam.theWarningHasBeenGiven()
	// and user want to create the placeholders for these files:                    nppParam.isPlaceHolderEnabled()
	//
	// When above conditions are true, the created placeholders are not read-only, due to the lack of file-detection on them.
	if (nppGUI._keepSessionAbsentFileEntries && nppParam.theWarningHasBeenGiven() && nppParam.isPlaceHolderEnabled() && (nppGUI._fileAutoDetection & cdEnabled4AllFiles))
	{
		checkModifiedDocument(false); // so here we launch file-detection for all placeholders manually
	}

	return allSessionFilesLoaded;
}

bool Notepad_plus::fileLoadSession(const wchar_t *fn)
{
	bool result = false;
	wstring sessionFileName;
	if (fn == NULL)
	{
		CustomFileDialog fDlg(_pPublicInterface->getHSelf());
		const wchar_t *ext = NppParameters::getInstance().getNppGUI()._definedSessionExt.c_str();
		if (*ext != '\0')
		{
			wstring sessionExt = L"";
			if (*ext != '.')
				sessionExt += L".";
			sessionExt += ext;
			fDlg.setExtFilter(L"Session file", sessionExt.c_str());
			fDlg.setDefExt(ext);
		}
		fDlg.setExtFilter(L"All types", L".*");
		wstring localizedTitle = _nativeLangSpeaker.getNativeLangMenuString(IDM_FILE_LOADSESSION, L"Load Session", true);
		fDlg.setTitle(localizedTitle.c_str());
		sessionFileName = fDlg.doOpenSingleFileDlg();
	}
	else
	{
		if (doesFileExist(fn))
			sessionFileName = fn;
	}

	NppParameters& nppParam = NppParameters::getInstance();
	const NppGUI & nppGUI = nppParam.getNppGUI();
	if (!sessionFileName.empty())
	{
		bool isEmptyNpp = false;
		if (_mainDocTab.nbItem() == 1 && _subDocTab.nbItem() == 1)
		{
			Buffer * buf1 = MainFileManager.getBufferByID(_mainDocTab.getBufferByIndex(0));
			Buffer * buf2 = MainFileManager.getBufferByID(_subDocTab.getBufferByIndex(0));
			isEmptyNpp = (!buf1->isDirty() && buf1->isUntitled() && !buf2->isDirty() && buf2->isUntitled());
		}
		if (!isEmptyNpp && (nppGUI._multiInstSetting == multiInstOnSession || nppGUI._multiInstSetting == multiInst))
		{
#ifndef _WIN32
			// Linux port: relaunching Notepad++ for a session needs a process
			// spawn (and the executable path of this instance), which the seam has
			// no portable facility for yet (PORT-PLAN.md lists the spawn helper
			// under platform/). The launch therefore does not happen, and the
			// function answers what Windows answers when the launch fails:
			// result stays false and the session is not loaded here.
#else
			wchar_t nppFullPath[MAX_PATH]{};
			::GetModuleFileName(NULL, nppFullPath, MAX_PATH);

			wstring args = L"-multiInst -nosession -openSession ";
			args += L"\"";
			args += sessionFileName;
			args += L"\"";
			if (::ShellExecute(_pPublicInterface->getHSelf(), L"open", nppFullPath, args.c_str(), L".", SW_SHOW) > (HINSTANCE)32)
				result = true;
#endif
		}
		else
		{
			Session session2Load;

			if (nppParam.loadSession(session2Load, sessionFileName.c_str()))
			{
				const bool isSnapshotMode = false;
				result = loadSession(session2Load, isSnapshotMode, sessionFileName.c_str());

				if (isEmptyNpp && nppGUI._multiInstSetting == multiInstOnSession)
					nppParam.setLoadedSessionFilePath(sessionFileName);
			}
		}
	}

	return result;
}

const wchar_t * Notepad_plus::fileSaveSession(size_t nbFile, wchar_t ** fileNames, const wchar_t *sessionFile2save, bool includeFileBrowser)
{
	if (sessionFile2save &&
#ifndef _WIN32
		// Linux port: lstrlen() is wcslen() in disguise (Common.cpp rule).
		(std::wcslen(sessionFile2save) > 0))
#else
		(lstrlen(sessionFile2save) > 0))
#endif
	{
		Session currentSession;
		if ((nbFile) && (fileNames))
		{
			for (size_t i = 0 ; i < nbFile ; ++i)
			{
				if (doesFileExist(fileNames[i]))
				{
					sessionFileInfo sfi(fileNames[i]);
					sfi._isWordWrap = NppParameters::getInstance().getSVP()._doWrapByDefault; // default word wrap
					currentSession._mainViewFiles.push_back(sfi);
				}
			}
		}
		else
			getCurrentOpenedFiles(currentSession);

		currentSession._includeFileBrowser = includeFileBrowser;
		if (includeFileBrowser && _pFileBrowser && !_pFileBrowser->isClosed())
		{
			currentSession._fileBrowserSelectedItem = _pFileBrowser->getSelectedItemPath();

			std::vector<std::wstring> expandedPaths = _pFileBrowser->getExpandedPathsFromFaW();
			std::vector<std::wstring> roots = _pFileBrowser->getRoots();
			for (auto& rootFileName : roots)
			{
				FileBrowserRootsInfo rootInfo(rootFileName);

				for (const auto& i : expandedPaths)
				{
					std::wstring lowerExpandedPath = stringToLower(i);
					std::wstring lowerRoot = stringToLower(rootFileName);
					if (lowerExpandedPath.rfind(lowerRoot, 0) == 0)
					{
						rootInfo._expandedPaths.insert(i);
					}
				}
				currentSession._fileBrowserRoots.push_back(rootInfo);
			}
		}

		(NppParameters::getInstance()).writeSession(currentSession, sessionFile2save);
		return sessionFile2save;
	}
	return NULL;
}

const wchar_t * Notepad_plus::fileSaveSession(size_t nbFile, wchar_t ** fileNames)
{
	CustomFileDialog fDlg(_pPublicInterface->getHSelf());
	const wchar_t *ext = NppParameters::getInstance().getNppGUI()._definedSessionExt.c_str();

	if (*ext != '\0')
	{
		wstring sessionExt = L"";
		if (*ext != '.')
			sessionExt += L".";
		sessionExt += ext;
		fDlg.setExtFilter(L"Session file", sessionExt.c_str());
		fDlg.setDefExt(ext);
		fDlg.setExtIndex(0);		// 0 index for "custom extension types"
	}
	fDlg.setExtFilter(L"All types", L".*");
	const bool isCheckboxActive = _pFileBrowser && !_pFileBrowser->isClosed();
	const wstring checkboxLabel = _nativeLangSpeaker.getLocalizedStrFromID("session-save-folder-as-workspace", L"Save Folder as Workspace");
	fDlg.setCheckbox(checkboxLabel.c_str(), isCheckboxActive);
	wstring localizedTitle = _nativeLangSpeaker.getNativeLangMenuString(IDM_FILE_SAVESESSION, L"Save Session", true);
	fDlg.setTitle(localizedTitle.c_str());
	wstring sessionFileName = fDlg.doSaveDlg();

	if (!sessionFileName.empty())
		return fileSaveSession(nbFile, fileNames, sessionFileName.c_str(), fDlg.getCheckboxState());

	return NULL;
}


void Notepad_plus::saveSession(const Session & session)
{
	(NppParameters::getInstance()).writeSession(session);
}


void Notepad_plus::saveCurrentSession()
{
#ifndef _WIN32
	// Linux port: NPPM_INTERNAL_SAVECURRENTSESSION is dispatched into this
	// process's own window proc, whose handler (NppBigSwitch.cpp) has no Linux
	// message port yet. The handler's exact logic runs here instead, so the
	// session is still written instead of the message going nowhere; drop this
	// branch for the message send when the message port exists.
	NppParameters& nppParam = NppParameters::getInstance();
	const NppGUI& nppGui = nppParam.getNppGUI();
	if (nppGui._rememberLastSession && !nppGui._isCmdlineNosessionActivated)
	{
		Session currentSession;
		getCurrentOpenedFiles(currentSession, true);
		nppParam.writeSession(currentSession);
	}
#else
	::SendMessage(_pPublicInterface->getHSelf(), NPPM_INTERNAL_SAVECURRENTSESSION, 0, 0);
#endif
}

