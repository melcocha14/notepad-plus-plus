// t_nppio.cpp - standalone harness for the portable path/filename helpers of
// PowerEditor/src/NppIO.cpp, adopted into the Linux build in phase P1
// (port/PORT-PLAN.md §4, exit criterion "NppIO compiles").
//
// This is the REAL module, not a shape copy: the test translation unit
// #includes PowerEditor/src/NppIO.cpp directly, so the production code below
// (including its file-local anonymous-namespace helpers) is exercised as
// compiled, with the -std=c++20 / seam flags the product uses.
//
// NppIO.cpp is not yet linkable as a whole: its Notepad_plus / DocTabView /
// ScintillaEditView / NppParameters class members are declared (shadow
// declarations inside its own Linux block, to be dropped when the real
// headers become seam-compilable) but not defined. The definitions at the
// bottom of this file are link doubles for exactly those not-yet-ported
// dependencies -- none of the tested paths reaches them at runtime, and every
// tested helper is pure production code:
//
//   * the path helpers (nppioPathFindFileName / nppioPathFindExtension /
//     nppioPathRemoveFileSpec / nppioGetFullPathName / nppioGetLongPathName /
//     nppioGetModuleFileName), each reproducing the visible Win32 contract
//     the Windows branch keeps;
//   * the bounded-copy helper (nppioCopyTrunc, the wcsncpy_s(_TRUNCATE) /
//     wcscpy_s stand-in);
//   * the case-insensitive compare (nppioWcsicmp, the _wcsicmp stand-in);
//   * the backup-file operations (nppioReplaceOrMoveFile for the
//     ReplaceFile/MoveFileEx pair, nppioCopyFileEx for CopyFileEx,
//     nppioCreateDirectoryTree for SHCreateDirectory).
//
// The GUI paths (window messages, the monitoring thread, the dialogs) have no
// Linux replacement yet by design; the seam makes any accidental Win32 call a
// compile error, and the doubles below are never called.
//
// Exit code 0 = every case passed, 1 = at least one case failed.

// The real module, with the flags it is measured with (see the Makefile rule:
// -std=c++20 and -I platform/compat so <windows.h> resolves to the seam).
#include "NppIO.cpp"

#include <unistd.h> // ::getcwd, ::mkdtemp

#include <cstdio>
#include <filesystem>
#include <string>

namespace
{
	int g_failures = 0;

	void expect(bool cond, const char* what)
	{
		if (!cond)
		{
			std::printf("FAIL %s\n", what);
			++g_failures;
		}
		else
		{
			std::printf("PASS %s\n", what);
		}
	}

	// A fresh scratch directory outside the repository for the file-operation
	// cases; the tests remove what they create.
	std::wstring makeScratchDir()
	{
		char tpl[] = "/tmp/nppio-test-XXXXXX";
		const char* path = ::mkdtemp(tpl);
		if (!path)
			return L"";
		return string2wstring(std::string(path), CP_UTF8);
	}
}

int main()
{
	// ------------------------------------------------------------------
	// nppioPathFindFileName(): skip past the last separator, both kinds.
	// ------------------------------------------------------------------
	expect(nppioPathFindFileName(L"C:\\dir\\sub\\file.txt") == std::wstring(L"file.txt"),
		"pathFindFileName: windows path -> filename");
	expect(nppioPathFindFileName(L"/usr/local/bin/gcc") == std::wstring(L"gcc"),
		"pathFindFileName: posix path -> filename");
	expect(nppioPathFindFileName(L"makefile") == std::wstring(L"makefile"),
		"pathFindFileName: no separator -> unchanged");
	expect(nppioPathFindFileName(L"dir/") == std::wstring(L""),
		"pathFindFileName: trailing separator -> empty");

	// ------------------------------------------------------------------
	// nppioPathFindExtension(): the dot of the last component only.
	// ------------------------------------------------------------------
	expect(nppioPathFindExtension(L"archive.tar.gz") == std::wstring(L".gz"),
		"pathFindExtension: last dot wins");
	expect(nppioPathFindExtension(L"C:\\my.dir\\file") == std::wstring(L""),
		"pathFindExtension: dot in a directory component ignored");
	expect(nppioPathFindExtension(L".profile") == std::wstring(L".profile"),
		"pathFindExtension: leading dot is the extension (Win32 rule)");
	expect(nppioPathFindExtension(L"makefile") == std::wstring(L""),
		"pathFindExtension: no dot -> terminator (empty extension)");

	// ------------------------------------------------------------------
	// nppioCopyTrunc(): wcscpy_s / wcsncpy_s(..., _TRUNCATE) semantics:
	// always NUL-terminated, keeps the valid prefix on truncation, honours
	// the count limit before the buffer limit.
	// ------------------------------------------------------------------
	{
		wchar_t buf[8]{};
		nppioCopyTrunc(buf, 8, L"short");
		expect(std::wstring(buf) == L"short", "copyTrunc: fits -> copied");
		nppioCopyTrunc(buf, 8, L"aVeryLongString");
		expect(std::wstring(buf) == L"aVeryLo", "copyTrunc: truncated -> valid prefix kept");
		expect(std::wcslen(buf) == 7, "copyTrunc: truncated -> NUL-terminated");

		wchar_t buf2[8]{};
		nppioCopyTrunc(buf2, 8, L"abcdefghij", 4);
		expect(std::wstring(buf2) == L"abcd", "copyTrunc: count limit before buffer limit");
	}

	// ------------------------------------------------------------------
	// nppioGetFullPathName(): relative path resolved against the cwd, length
	// in wchar_t returned, absolute input kept, too-small buffer answers the
	// required size and leaves the buffer untouched.
	// ------------------------------------------------------------------
	{
		wchar_t longName[MAX_PATH]{};
		const DWORD relLen = nppioGetFullPathName(L"sub/dir/file.txt", MAX_PATH, longName);
		expect(relLen > 0 && relLen < MAX_PATH, "getFullPathName: relative -> non-empty length");
		expect(std::wcslen(longName) == relLen, "getFullPathName: length is the copied length");

		char cwd[4096]{};
		expect(::getcwd(cwd, sizeof(cwd) - 1) != nullptr, "getFullPathName: getcwd works");
		const std::wstring expected = string2wstring(std::string(cwd), CP_UTF8) + L"/sub/dir/file.txt";
		expect(std::wstring(longName) == expected, "getFullPathName: relative -> resolved against the cwd");

		const DWORD absLen = nppioGetFullPathName(L"/etc/hosts", MAX_PATH, longName);
		expect(std::wstring(longName) == L"/etc/hosts" && absLen == 10,
			"getFullPathName: absolute -> unchanged");

		wchar_t small[4]{};
		const DWORD reqLen = nppioGetFullPathName(L"/etc/hosts", 4, small);
		expect(reqLen == 11, "getFullPathName: too-small buffer -> required size (path + NUL)");
	}

	// ------------------------------------------------------------------
	// nppioGetLongPathName(): identity on POSIX (no 8.3 names), including
	// the in-place call the doOpen branch makes.
	// ------------------------------------------------------------------
	{
		wchar_t buf[MAX_PATH]{};
		nppioGetLongPathName(L"/some/dir/file~1.txt", buf, MAX_PATH);
		expect(std::wstring(buf) == L"/some/dir/file~1.txt", "getLongPathName: copied through unchanged");

		std::wcscpy(buf, L"/other/path.txt");
		nppioGetLongPathName(buf, buf, MAX_PATH);
		expect(std::wstring(buf) == L"/other/path.txt", "getLongPathName: in-place -> identity");
	}

	// ------------------------------------------------------------------
	// nppioGetModuleFileName(): the executable path of this process.
	// ------------------------------------------------------------------
	{
		wchar_t exePath[MAX_PATH]{};
		const DWORD len = nppioGetModuleFileName(exePath, MAX_PATH);
		expect(len > 0, "getModuleFileName: non-empty path");
		expect(std::filesystem::exists(std::filesystem::path(wstring2string(exePath, CP_UTF8))),
			"getModuleFileName: the path exists (this test binary)");
	}

	// ------------------------------------------------------------------
	// nppioWcsicmp(): case-insensitive compare (wcscasecmp contract).
	// ------------------------------------------------------------------
	expect(nppioWcsicmp(L"SESSION", L"session") == 0, "wcsicmp: case-insensitive equal");
	expect(nppioWcsicmp(L"abc", L"abd") < 0, "wcsicmp: less");
	expect(nppioWcsicmp(L".XML", L".xml ") != 0, "wcsicmp: different lengths differ");

	// ------------------------------------------------------------------
	// nppioReplaceOrMoveFile(): the ReplaceFile/MoveFileEx pair reduces to
	// "source content ends at the destination path", replacing the
	// destination when it exists.
	// ------------------------------------------------------------------
	std::wstring scratchDir1;
	std::wstring scratchDir2;
	std::wstring scratchDir3;
	{
		const std::wstring dir = makeScratchDir();
		scratchDir1 = dir;
		expect(!dir.empty(), "scratch: temp directory created");

		const std::wstring source = dir + L"/old.bak";
		const std::wstring dest = dir + L"/new.bak";
		writeFileContent(source.c_str(), "old content");
		writeFileContent(dest.c_str(), "stale content that must be replaced");

		expect(nppioReplaceOrMoveFile(source, dest), "replaceOrMoveFile: rename succeeds");
		expect(!std::filesystem::exists(std::filesystem::path(wstring2string(source, CP_UTF8))),
			"replaceOrMoveFile: source is gone");
		expect(getFileContent(dest.c_str()) == "old content",
			"replaceOrMoveFile: destination carries the source's content");

		expect(!nppioReplaceOrMoveFile(dir + L"/missing.bak", dest),
			"replaceOrMoveFile: missing source -> false");
	}

	// ------------------------------------------------------------------
	// nppioCopyFileEx(): plain overwrite copy; false for a missing source.
	// ------------------------------------------------------------------
	{
		const std::wstring dir = makeScratchDir();
		scratchDir2 = dir;
		const std::wstring source = dir + L"/a.txt";
		const std::wstring dest = dir + L"/b.txt";
		writeFileContent(source.c_str(), "payload");

		expect(nppioCopyFileEx(source, dest), "copyFileEx: copy succeeds");
		expect(getFileContent(dest.c_str()) == "payload", "copyFileEx: content copied");

		writeFileContent(source.c_str(), "new payload");
		expect(nppioCopyFileEx(source, dest), "copyFileEx: overwrite copy succeeds");
		expect(getFileContent(dest.c_str()) == "new payload", "copyFileEx: destination overwritten");

		expect(!nppioCopyFileEx(dir + L"/missing.txt", dest), "copyFileEx: missing source -> false");
	}

	// ------------------------------------------------------------------
	// nppioCreateDirectoryTree(): SHCreateDirectory's contract.
	// ------------------------------------------------------------------
	{
		const std::wstring dir = makeScratchDir();
		scratchDir3 = dir;
		const std::wstring nested = dir + L"/nppBackup/sub/deeper";
		expect(nppioCreateDirectoryTree(nested), "createDirectoryTree: nested dirs created");
		expect(std::filesystem::is_directory(std::filesystem::path(wstring2string(nested, CP_UTF8))),
			"createDirectoryTree: the leaf directory exists");
		expect(nppioCreateDirectoryTree(nested), "createDirectoryTree: already existing -> true");
	}

	// Teardown: the tests remove the temp directories they created.
	for (const std::wstring* dir : { &scratchDir1, &scratchDir2, &scratchDir3 })
	{
		if (!dir->empty())
			std::filesystem::remove_all(std::filesystem::path(wstring2string(*dir, CP_UTF8)));
	}

	std::printf("%d failure(s)\n", g_failures);
	return g_failures == 0 ? 0 : 1;
}

// ---------------------------------------------------------------------------
// Link doubles for the not-yet-ported dependencies of NppIO.cpp (see the file
// comment). None of the tested paths reaches them; they only satisfy the
// link-time references the real translation unit carries.
// ---------------------------------------------------------------------------

// NppParameters (shadow declarations inside NppIO.cpp's Linux block)
NppParameters& NppParameters::getInstance() { static NppParameters inst; return inst; }
NppGUI& NppParameters::getNppGUI() { static NppGUI gui; return gui; }
const Session& NppParameters::getSession() const { static Session s; return s; }
bool NppParameters::loadSession(Session&, const wchar_t*, const bool) { return false; }
void NppParameters::writeSession(const Session&, const wchar_t*) {}
void NppParameters::setWorkSpaceFilePath(int, const wchar_t*) {}
void NppParameters::setLoadedSessionFilePath(const std::wstring&) {}
bool NppParameters::isMonitoringMode() const { return false; }
unsigned long NppParameters::getScintillaModEventMask() const { return 0; }
const ScintillaViewParams& NppParameters::getSVP() const { static ScintillaViewParams svp; return svp; }
Lang* NppParameters::getLangFromIndex(size_t) const { return nullptr; }
LexerStylerArray& NppParameters::getLStylerArray() { static LexerStylerArray lsa; return lsa; }
size_t NppParameters::getNbUserLang() const { return 0; }
UserLangContainer* NppParameters::getULCFromIndex(size_t) { return nullptr; }
NativeLangSpeaker* NppParameters::getNativeLangSpeaker() { return nullptr; }
bool NppParameters::theWarningHasBeenGiven() const { return false; }
void NppParameters::setTheWarningHasBeenGiven(bool) {}
bool NppParameters::isPlaceHolderEnabled() const { return false; }
bool NppParameters::isEndSessionCritical() const { return false; }
void NppParameters::safeWow64EnableWow64FsRedirection(BOOL) {}

// Notepad_plus members that are defined in other .cpp files
bool Notepad_plus::switchToFile(BufferID) { return false; }
void Notepad_plus::command(int) {}
int Notepad_plus::getHtmlXmlEncoding(const wchar_t*) const { return -1; }
void Notepad_plus::showView(int) {}
bool Notepad_plus::viewVisible(int) { return false; }
void Notepad_plus::hideView(int) {}
bool Notepad_plus::canHideView(int) { return false; }
bool Notepad_plus::isEmpty() { return false; }
int Notepad_plus::switchEditViewTo(int) { return 0; }
void Notepad_plus::loadBufferIntoView(BufferID, int, bool) {}
bool Notepad_plus::activateBuffer(BufferID, int, bool) { return false; }
int Notepad_plus::doSaveOrNot(const wchar_t*, bool) { return IDNO; }
int Notepad_plus::doDeleteOrNot(const wchar_t*) { return IDNO; }
int Notepad_plus::doSaveAll() { return IDNO; }
void Notepad_plus::checkDocState() {}
void Notepad_plus::checkSyncState() {}
void Notepad_plus::checkModifiedDocument(bool) {}
void Notepad_plus::getMatchedFileNames(const wchar_t*, size_t, const std::vector<std::wstring>&, std::vector<std::wstring>&, bool, bool, MatchedFileNameProgress*) {}
void Notepad_plus::launchProjectPanel(int, ProjectPanel**, int) {}
void Notepad_plus::launchFileBrowser(const std::vector<std::wstring>&, const std::wstring&, bool, std::vector<FileBrowserRootsInfo>*) {}
std::wstring Notepad_plus::getLangDesc(LangType, bool) { return L""; }
LangType Notepad_plus::menuID2LangType(int) { return L_TEXT; }
int Notepad_plus::getLangFromMenuName(const wchar_t*) { return 0; }
void Notepad_plus::monitoringStartOrStopAndUpdateUI(Buffer*, bool) {}
void Notepad_plus::createMonitoringThread(Buffer*) {}
void Notepad_plus::clearChangesHistory(int) {}
bool Notepad_plus::removeBufferFromView(BufferID, int) { return false; }
Buffer* Notepad_plus::getCurrentBuffer() { return nullptr; }
void Notepad_plus::getCurrentOpenedFiles(Session&, bool) {}

// Notepad_plus_Window (Window's members, shadowed in NppIO.cpp's Linux block)
HWND Notepad_plus_Window::getHSelf() const { return nullptr; }
HINSTANCE Notepad_plus_Window::getHinst() const { return nullptr; }
bool Notepad_plus_Window::isPrelaunch() const { return false; }

// DocTabView (TabBar's members + DocTabView's own)
BufferID DocTabView::findBufferByName(const wchar_t*) { return BUFFER_INVALID; }
int DocTabView::getIndexByBuffer(BufferID) { return -1; }
BufferID DocTabView::getBufferByIndex(size_t) { return BUFFER_INVALID; }
void DocTabView::setIndividualTabColour(BufferID, int) {}
size_t DocTabView::nbItem() const { return 0; }
int DocTabView::getCurrentTabIndex() const { return -1; }

// ScintillaEditView
LRESULT ScintillaEditView::execute(UINT, WPARAM, LPARAM) const { return 0; }
std::wstring ScintillaEditView::getLine(size_t) const { return L""; }
void ScintillaEditView::saveCurrentPos() {}
void ScintillaEditView::restoreCurrentPosPreStep() {}
BufferID ScintillaEditView::getCurrentBufferID() const { return BUFFER_INVALID; }
Buffer* ScintillaEditView::getCurrentBuffer() const { return nullptr; }
void ScintillaEditView::wrap(bool) {}
void ScintillaEditView::changeTextDirection(bool) {}
void ScintillaEditView::syncFoldStateWith(const std::vector<size_t>&) {}

// PluginsManager / LastRecentFileList / StringDlg / PreferenceDlg
void PluginsManager::notify(const SCNotification*) {}
void LastRecentFileList::add(const wchar_t*) {}
void LastRecentFileList::remove(const wchar_t*) {}
void LastRecentFileList::remove(size_t) {}
void StringDlg::init(HINSTANCE, HWND, const wchar_t*, const wchar_t*, const wchar_t*, int, const wchar_t*, bool) {}
intptr_t StringDlg::doDialog() { return 0; }
void PreferenceDlg::MiscSubDlg::setChecked(int, bool) const {}

// Panels (shadowed classes)
int VerticalFileSwitcher::newItem(BufferID, int) { return -1; }
int VerticalFileSwitcher::closeItem(BufferID, int) { return -1; }
void VerticalFileSwitcher::reload() {}
bool FileBrowser::isClosed() const { return true; }
std::wstring FileBrowser::getSelectedItemPath() const { return L""; }
std::vector<std::wstring> FileBrowser::getExpandedPathsFromFaW() const { return {}; }
std::vector<std::wstring> FileBrowser::getRoots() const { return {}; }
bool FunctionListPanel::isClosed() const { return true; }
bool FunctionListPanel::isVisible() const { return false; }
void FunctionListPanel::reload() {}

// Parameters.h-side shadows
const wchar_t* UserLangContainer::getName() const { return L""; }
const wchar_t* UserLangContainer::getExtention() const { return L""; }
const wchar_t* LexerStyler::getLexerUserExt() const { return L""; }
LexerStyler* LexerStylerArray::getLexerStylerByName(const wchar_t*) { return nullptr; }

// NativeLangSpeaker / NppDarkMode
std::wstring NativeLangSpeaker::getNativeLangMenuString(int, const std::wstring&, bool) const { return L""; }
bool NativeLangSpeaker::getMsgBoxLang(const char*, std::wstring&, std::wstring&) const { return false; }
std::wstring NativeLangSpeaker::getLocalizedStrFromID(const char*, const std::wstring&) const { return L""; }
int NativeLangSpeaker::messageBox(const char*, HWND, const wchar_t*, const wchar_t*, int, int, const wchar_t*) const { return IDCANCEL; }
bool NativeLangSpeaker::isRTL() const { return false; }
bool NativeLangSpeaker::isEditZoneRTL() const { return false; }
int NppDarkMode::darkMessageBoxW(HWND, LPCWSTR, LPCWSTR, UINT) { return IDOK; }

// trayIconControler (the real header, the real .cpp is not ported)
int trayIconControler::doTrayIcon(DWORD) { return INCORRECT_OPERATION; }

// CustomFileDialog (the real header, the real .cpp is not ported)
class CustomFileDialog::Impl {};
CustomFileDialog::CustomFileDialog(HWND) {}
CustomFileDialog::~CustomFileDialog() = default;
void CustomFileDialog::setTitle(const wchar_t*) {}
void CustomFileDialog::setExtFilter(const wchar_t*, const wchar_t*) {}
void CustomFileDialog::setDefExt(const wchar_t*) {}
void CustomFileDialog::setDefFileName(const wchar_t*) {}
void CustomFileDialog::setFolder(const wchar_t*) {}
void CustomFileDialog::setCheckbox(const wchar_t*, bool) {}
void CustomFileDialog::setExtIndex(int) {}
void CustomFileDialog::setSaveAsCopy(bool) {}
bool CustomFileDialog::getOpenTheCopyAfterSaveAsCopy() { return false; }
void CustomFileDialog::enableFileTypeCheckbox(const std::wstring&, bool) {}
bool CustomFileDialog::getFileTypeCheckboxValue() const { return false; }
std::wstring CustomFileDialog::doSaveDlg() { return L""; }
std::wstring CustomFileDialog::doOpenSingleFileDlg() { return L""; }
std::vector<std::wstring> CustomFileDialog::doOpenMultiFilesDlg() { return {}; }
bool CustomFileDialog::getCheckboxState() const { return false; }

// FileManager / Buffer (declared in Buffer.h, defined in Buffer.cpp; Buffer.cpp
// is NOT linked here because its own Linux block shadows the same class names
// with a different member set -- an ODR conflict -- so the members NppIO.cpp
// references get doubles instead)
FileManager::~FileManager() = default;
BufferID FileManager::loadFile(const wchar_t*, Document, int, const wchar_t*, FILETIME) { return BUFFER_INVALID; }
BufferID FileManager::getBufferFromName(const wchar_t*) { return BUFFER_INVALID; }
int FileManager::getBufferIndexByID(BufferID) { return -1; }
Buffer* FileManager::getBufferByIndex(size_t) { return nullptr; }
size_t FileManager::getNbDirtyBuffers() const { return 0; }
BufferID FileManager::newEmptyDocument() { return BUFFER_INVALID; }
BufferID FileManager::newPlaceholderDocument(const wchar_t*, int, const wchar_t*) { return BUFFER_INVALID; }
bool FileManager::reloadBuffer(BufferID) { return false; }
bool FileManager::reloadBufferDeferred(BufferID) { return false; }
SavingStatus FileManager::saveBuffer(BufferID, const wchar_t*, bool) { return SaveOpenFailed; }
bool FileManager::deleteBufferBackup(BufferID) { return false; }
bool FileManager::deleteFile(BufferID) { return false; }
bool FileManager::moveFile(BufferID, const wchar_t*) { return false; }
bool FileManager::createEmptyFile(const wchar_t*) { return false; }
size_t FileManager::docLength(Buffer*) const { return 0; }
void Buffer::setFileName(const wchar_t*) {}
void Buffer::normalizeTabName(std::wstring&) {}
void Buffer::setLangType(LangType, const wchar_t*) {}
void Buffer::setEncoding(int) {}
void Buffer::setDirty(bool) {}
void Buffer::setPosition(const Position&, const ScintillaEditView*) {}
void Buffer::setHeaderLineState(const std::vector<size_t>&, ScintillaEditView*) {}
void Buffer::setUserReadOnly(bool) {}
