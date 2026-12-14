// t_buffer.cpp - standalone harness for the portable helpers of
// PowerEditor/src/ScintillaComponent/Buffer.{h,cpp}, adopted into the Linux
// port in phase P1 (port/PORT-PLAN.md §4).
//
// This is the REAL module, not a shape copy: the test translation unit
// #includes PowerEditor/src/ScintillaComponent/Buffer.cpp directly, so the
// production code below (including its file-local anonymous-namespace
// helpers) is exercised as compiled, with the -std=c++20 / seam flags the
// product uses.
//
// Buffer.cpp is not yet linkable as a whole: its Notepad_plus / ScintillaEditView /
// NppParameters class members are declared (shadow declarations inside its own
// Linux block, to be dropped when the real headers become seam-compilable) but
// not defined, and the uchardet / Lexilla C symbols come from libraries this
// harness does not build. The definitions at the bottom of this file are link
// doubles for exactly those not-yet-ported dependencies -- none of the tested
// paths reaches them at runtime, and every tested helper is pure production
// code:
//
//   * the path helpers (bufferPathFindFileName / bufferPathFindExtension /
//     bufferPathIsNetworkPath / bufferPathCompactPathEx / bufferGetFullPathName),
//     each reproducing the visible Win32 contract the Windows branch keeps;
//   * the value-idiom helpers (bufferCompareFileTime, bufferCopyTrunc,
//     bufferWtoi, bufferWcsicmp), i.e. CompareFileTime / wcsncpy_s(_TRUNCATE) /
//     _wtoi / _wcsicmp stand-ins;
//   * getEOLFormatForm(), the pre-existing EOL detector, shared by the load
//     paths on both platforms;
//   * encodeForUacSave(), the UAC-save encoder's mode table (raw copy, UTF-8
//     BOM, UTF-16 LE/BE with and without BOM);
//   * FileManager::createEmptyFile(), the real portable file creation over a
//     temp directory (including the failure answer for a read-only target).
//
// The GUI/editor paths (SCI_* dispatch, message boxes, the UAC file-mapping
// save) have no Linux replacement yet by design; the seam makes any accidental
// Win32 call a compile error, and the doubles below are never called.
//
// Exit code 0 = every case passed, 1 = at least one case failed.

// The real module, with the flags it is measured with (see the Makefile rule:
// -std=c++20 and -I platform/compat so <windows.h> resolves to the seam).
#include "Buffer.cpp"

#include <unistd.h> // ::getcwd, ::getpid, ::mkdtemp, ::access

#include <sys/stat.h> // ::stat, for the created-file size check

#include <cstdio>
#include <cstring>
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

}

int main()
{
	// ------------------------------------------------------------------
	// bufferPathFindFileName(): skip past the last separator, both kinds.
	// ------------------------------------------------------------------
	expect(bufferPathFindFileName(L"C:\\dir\\sub\\file.txt") == std::wstring(L"file.txt"),
		"pathFindFileName: windows path -> filename");
	expect(bufferPathFindFileName(L"/usr/local/bin/gcc") == std::wstring(L"gcc"),
		"pathFindFileName: posix path -> filename");
	expect(bufferPathFindFileName(L"makefile") == std::wstring(L"makefile"),
		"pathFindFileName: no separator -> unchanged");
	expect(bufferPathFindFileName(L"dir/") == std::wstring(L""),
		"pathFindFileName: trailing separator -> empty");

	// ------------------------------------------------------------------
	// bufferPathFindExtension(): the dot of the last component only.
	// ------------------------------------------------------------------
	expect(bufferPathFindExtension(L"archive.tar.gz") == std::wstring(L".gz"),
		"pathFindExtension: last dot wins");
	expect(bufferPathFindExtension(L"C:\\my.dir\\file") == std::wstring(L""),
		"pathFindExtension: dot in a directory component ignored");
	expect(bufferPathFindExtension(L".profile") == std::wstring(L".profile"),
		"pathFindExtension: leading dot is the extension (Win32 rule)");

	// ------------------------------------------------------------------
	// bufferPathIsNetworkPath(): the UNC subset (isUncPath).
	// ------------------------------------------------------------------
	expect(bufferPathIsNetworkPath(L"\\\\server\\share\\file.txt"),
		"pathIsNetworkPath: UNC -> true");
	expect(!bufferPathIsNetworkPath(L"/home/user/file.txt"),
		"pathIsNetworkPath: posix path -> false");
	expect(!bufferPathIsNetworkPath(L"C:\\tmp\\file.txt"),
		"pathIsNetworkPath: drive path -> false");

	// ------------------------------------------------------------------
	// bufferPathCompactPathEx(): fit cch chars incl. terminator, middle
	// ellipsis; short input copied; degenerate sizes filled with dots.
	// ------------------------------------------------------------------
	{
		wchar_t buf[MAX_PATH] = {};
		expect(bufferPathCompactPathEx(buf, L"short.txt", 16, 0) == TRUE, "compactPathEx: short -> TRUE");
		expect(std::wstring(buf) == L"short.txt", "compactPathEx: short -> copied unchanged");

		const wchar_t* longName = L"aVeryLongFileNameWithoutSpaces.txt";
		expect(bufferPathCompactPathEx(buf, longName, 12, 0) == TRUE, "compactPathEx: long -> TRUE");
		expect(std::wcslen(buf) == 11, "compactPathEx: long -> length is cch-1");
		expect(std::wcsstr(buf, L"...") != nullptr, "compactPathEx: long -> contains ellipsis");
		expect(buf[0] == L'a' && buf[10] == L't', "compactPathEx: keeps head and tail chars");

		expect(bufferPathCompactPathEx(buf, longName, 3, 0) == TRUE, "compactPathEx: cch=3 -> TRUE");
		expect(std::wstring(buf) == L"..", "compactPathEx: cch=3 -> two dots + terminator");
	}

	// ------------------------------------------------------------------
	// bufferCompareFileTime(): -1 / 0 / 1 by 64-bit value.
	// ------------------------------------------------------------------
	{
		FILETIME a{ 0, 1 };   // 2^32
		FILETIME b{ 1, 1 };   // 2^32 + 1
		FILETIME c{ 1, 1 };
		FILETIME d{ 0, 2 };   // 2^33
		expect(bufferCompareFileTime(&a, &b) == -1, "compareFileTime: earlier -> -1");
		expect(bufferCompareFileTime(&b, &a) == 1, "compareFileTime: later -> 1");
		expect(bufferCompareFileTime(&b, &c) == 0, "compareFileTime: equal -> 0");
		expect(bufferCompareFileTime(&a, &d) == -1, "compareFileTime: high part dominates");
	}

	// ------------------------------------------------------------------
	// bufferCopyTrunc(): wcsncpy_s(..., _TRUNCATE) semantics.
	// ------------------------------------------------------------------
	{
		wchar_t buf[8] = {};
		bufferCopyTrunc(buf, 8, L"longer than eight");
		expect(std::wcslen(buf) == 7, "copyTrunc: truncated to size-1");
		expect(buf[7] == L'\0', "copyTrunc: NUL-terminated");

		wchar_t buf2[8] = {};
		bufferCopyTrunc(buf2, 8, L"ab", 1);
		expect(std::wstring(buf2) == L"a", "copyTrunc: count-limited copy");

		wchar_t buf3[8] = {};
		bufferCopyTrunc(buf3, 8, L"ok");
		expect(std::wstring(buf3) == L"ok", "copyTrunc: plain copy");
	}

	// ------------------------------------------------------------------
	// bufferWtoi() / bufferWcsicmp(): _wtoi and _wcsicmp answers.
	// ------------------------------------------------------------------
	expect(bufferWtoi(L"42new") == 42, "wtoi: leading number parsed");
	expect(bufferWtoi(L"new 4") == 0, "wtoi: no leading number -> 0");
	expect(bufferWtoi(L"") == 0, "wtoi: empty -> 0");
	expect(bufferWcsicmp(L"MAKEFILE", L"makefile") == 0, "wcsicmp: case-insensitive equal");
	expect(bufferWcsicmp(L"makefileX", L"makefile") != 0, "wcsicmp: different lengths differ");

	// ------------------------------------------------------------------
	// bufferGetFullPathName(): relative resolved against the cwd,
	// absolute carried through normalization.
	// ------------------------------------------------------------------
	{
		char cwd[4096] = {};
		expect(::getcwd(cwd, sizeof(cwd)) != nullptr, "getFullPathName: cwd readable");
		std::wstring cwdW = string2wstring(cwd, CP_UTF8);

		wchar_t out[MAX_PATH] = {};
		bufferGetFullPathName(L"t_buffer_probe.txt", out, MAX_PATH);
		expect(std::wstring(out) == cwdW + L"/t_buffer_probe.txt",
			"getFullPathName: relative -> cwd + name");

		bufferGetFullPathName(L"/tmp/x/../y", out, MAX_PATH);
		expect(std::wstring(out) == L"/tmp/y", "getFullPathName: absolute -> lexically normal");
	}

	// ------------------------------------------------------------------
	// getEOLFormatForm(): the pre-existing detector both platforms share.
	// ------------------------------------------------------------------
	expect(getEOLFormatForm("a\r\nb", 4) == EolType::windows, "getEOLFormatForm: CRLF -> windows");
	expect(getEOLFormatForm("a\rb", 3) == EolType::macos, "getEOLFormatForm: CR -> macos");
	expect(getEOLFormatForm("a\nb", 3) == EolType::unix, "getEOLFormatForm: LF -> unix");
	expect(getEOLFormatForm("ab", 2) == EolType::osdefault, "getEOLFormatForm: none -> default");
	expect(getEOLFormatForm("a\r\nb", 4, EolType::unix) == EolType::windows, "getEOLFormatForm: match beats default");

	// ------------------------------------------------------------------
	// encodeForUacSave(): the mode table of the UAC-save encoder
	// (encoding == -1 branch: mode decides the byte layout).
	// ------------------------------------------------------------------
	{
		const std::string payload = "hi";

		expect(encodeForUacSave(payload.data(), payload.size(), uni8Bit, -1) == payload,
			"encodeForUacSave: uni8Bit -> raw copy");
		expect(encodeForUacSave(payload.data(), payload.size(), uniUTF8_NoBOM, -1) == payload,
			"encodeForUacSave: uniUTF8_NoBOM -> raw copy");
		expect(encodeForUacSave(payload.data(), payload.size(), uniUTF8, -1)
				== std::string("\xEF\xBB\xBF", 3) + payload,
			"encodeForUacSave: uniUTF8 -> BOM + content");
		// UTF-16LE with BOM: FF FE, then 'h' (0x68,0x00) and 'i' (0x69,0x00).
		expect(encodeForUacSave(payload.data(), payload.size(), uni16LE, -1)
				== std::string("\xFF\xFE\x68\x00\x69\x00", 6),
			"encodeForUacSave: uni16LE -> BOM + LE pairs");
		// UTF-16BE with BOM: FE FF, then 0x00,0x68 / 0x00,0x69.
		expect(encodeForUacSave(payload.data(), payload.size(), uni16BE, -1)
				== std::string("\xFE\xFF\x00\x68\x00\x69", 6),
			"encodeForUacSave: uni16BE -> BOM + BE pairs");
		// No-BOM 16-bit forms carry no BOM bytes.
		expect(encodeForUacSave(payload.data(), payload.size(), uni16LE_NoBOM, -1)
				== std::string("\x68\x00\x69\x00", 4),
			"encodeForUacSave: uni16LE_NoBOM -> LE pairs only");
		expect(encodeForUacSave(payload.data(), payload.size(), uni7Bit, -1) == payload,
			"encodeForUacSave: uni7Bit -> raw copy");
	}

	// ------------------------------------------------------------------
	// FileManager::createEmptyFile(): the real portable creation path,
	// over a temp directory; and the FALSE answer for an unwritable target.
	// ------------------------------------------------------------------
	{
		char tmpl[] = "/tmp/t_buffer_XXXXXX";
		char* dirName = ::mkdtemp(tmpl);
		expect(dirName != nullptr, "createEmptyFile: temp dir created");

		if (dirName)
		{
			std::wstring dirW = string2wstring(dirName, CP_UTF8);

			std::wstring target = dirW + L"/newfile.bin";
			expect(FileManager::getInstance().createEmptyFile(target.c_str()),
				"createEmptyFile: new file -> true");
			expect(::access(std::filesystem::path(target).string().c_str(), F_OK) == 0,
				"createEmptyFile: file exists after creation");
			struct ::stat st{};
			expect(::stat(std::filesystem::path(target).string().c_str(), &st) == 0 && st.st_size == 0,
				"createEmptyFile: created file is empty");

			// A directory in place of the file must not be reported as success
			// (Windows CreateFileW answers a sharing/opening failure there).
			std::wstring dirTarget = dirW + L"/adir";
			std::filesystem::create_directory(std::filesystem::path(dirTarget));
			expect(!FileManager::getInstance().createEmptyFile(dirTarget.c_str()),
				"createEmptyFile: target is a directory -> false");

			// Read-only existing file: cannot be truncated by this user -> false,
			// the Windows answer when CreateFileW fails with ACCESS_DENIED.
			std::wstring roTarget = dirW + L"/rofile";
			expect(FileManager::getInstance().createEmptyFile(roTarget.c_str()),
				"createEmptyFile: second file -> true");
			std::filesystem::permissions(std::filesystem::path(roTarget),
				std::filesystem::perms::owner_read, std::filesystem::perm_options::replace);
			expect(!FileManager::getInstance().createEmptyFile(roTarget.c_str()),
				"createEmptyFile: read-only target -> false");
			// restore so the tree removal below succeeds
			std::filesystem::permissions(std::filesystem::path(roTarget),
				std::filesystem::perms::owner_all, std::filesystem::perm_options::replace);

			std::error_code ec;
			std::filesystem::remove_all(std::filesystem::path(dirName), ec);
			expect(!ec, "createEmptyFile: temp dir removed");
		}
	}

	std::printf("\n%s\n", g_failures == 0 ? "ALL PASSED" : "FAILURES PRESENT");
	return g_failures == 0 ? 0 : 1;
}

// ---------------------------------------------------------------------------
// Link doubles for the not-yet-ported dependencies of Buffer.cpp (see the file
// comment). None of the tested paths reaches them; they only satisfy the
// link-time references the real translation unit carries.
// ---------------------------------------------------------------------------

// NppParameters (shadow declarations inside Buffer.cpp's Linux block)
NppParameters& NppParameters::getInstance() { static NppParameters inst; return inst; }
const NppGUI& NppParameters::getNppGUI() const { static NppGUI gui; return gui; }
const ScintillaViewParams& NppParameters::getSVP() const { static ScintillaViewParams svp; return svp; }
NativeLangSpeaker* NppParameters::getNativeLangSpeaker() { return nullptr; }
LangType NppParameters::getLangFromExt(const wchar_t*) { return L_TEXT; }
Lang* NppParameters::getLangFromIndex(size_t) const { return nullptr; }
const wchar_t* NppParameters::getUserDefinedLangNameFromExt(const wchar_t*, const wchar_t*) const { return nullptr; }
ExternalLangContainer* NppParameters::getELCFromIndex(int) { return nullptr; }
size_t NppParameters::getNbUserLang() const { return 0; }
UserLangContainer* NppParameters::getULCFromIndex(size_t) { return nullptr; }
const std::wstring& NppParameters::getUserPath() const { static std::wstring p; return p; }
int NppParameters::currentSystemCodepage() const { return -1; }
bool NppParameters::isCurrentSystemCodepageUTF8() const { return false; }
int NppParameters::defaultCodepage() const { return -1; }
UINT NppParameters::getNbTabCompactLabelLen() const { return 0; }
bool NppParameters::doNppLogNetworkDriveIssue() const { return false; }
bool NppParameters::isEndSessionCritical() const { return false; }
void NppParameters::safeWow64EnableWow64FsRedirection(BOOL) {}
bool NppParameters::theWarningHasBeenGiven() const { return false; }
void NppParameters::setTheWarningHasBeenGiven(bool) {}
bool NppParameters::isPlaceHolderEnabled() const { return false; }
void NppParameters::setPlaceHolderEnable(bool) {}

// Notepad_plus / ScintillaEditView / NativeLangSpeaker / UserLangContainer
Buffer* Notepad_plus::getCurrentBuffer() { return nullptr; }
bool Notepad_plus::viewVisible(int) { return false; }
int Notepad_plus::otherView() { return 0; }
ScintillaEditView* Notepad_plus::getInactiveScintView() { return nullptr; }
void Notepad_plus::notifyBufferChanged(Buffer*, int) {}
void Notepad_plus::saveCurrentSession() {}
void Notepad_plus::loadBufferIntoView(BufferID, int, bool) {}

LRESULT ScintillaEditView::execute(UINT, WPARAM, LPARAM) const { return 0; }
size_t ScintillaEditView::getCurrentDocLen() const { return 0; }
Buffer* ScintillaEditView::getCurrentBuffer() const { return nullptr; }
void ScintillaEditView::notifyHidelineMarkers(Buffer*, bool, size_t, bool) {}
HWND ScintillaEditView::getHSelf() const { return nullptr; }
bool ScintillaEditView::isVisible() const { return false; }
const ScintillaEditView::LanguageNameInfo ScintillaEditView::_langNameInfoArray[L_EXTERNAL + 1] = {};

std::wstring NativeLangSpeaker::getLocalizedStrFromID(const char*, const std::wstring& def) const { return def; }
int NativeLangSpeaker::messageBox(const char*, HWND, const wchar_t*, const wchar_t*, int, int, const wchar_t*) const { return IDCANCEL; }
bool NativeLangSpeaker::isRTL() const { return false; }
bool NativeLangSpeaker::isEditZoneRTL() const { return false; }

const wchar_t* UserLangContainer::getName() const { return L""; }

// uchardet C symbols (the library is not built for this harness)
extern "C" {
struct uchardet_fake { int dummy; };
typedef struct uchardet_fake* uchardet_t_dbl;
uchardet_t uchardet_new() { return nullptr; }
void uchardet_delete(uchardet_t) {}
int uchardet_handle_data(uchardet_t, const char*, size_t) { return 0; }
void uchardet_data_end(uchardet_t) {}
const char* uchardet_get_charset(uchardet_t) { return ""; }
}

// Lexilla's CreateLexer (the library is not built for this harness)
ILexer5* CreateLexer(const char*) { return nullptr; }
