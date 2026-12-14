// t_parameters.cpp - standalone harness for the portable helpers of
// PowerEditor/src/Parameters.cpp and Parameters.h, adopted into the Linux
// build in phase P1 (port/PORT-PLAN.md, the last module of the exit set).
//
// This is the REAL module, not a shape copy: the test translation unit
// #includes PowerEditor/src/Parameters.cpp directly, so the production code
// below -- including the static file-local helpers of its Linux port block --
// is exercised as compiled, with the -std=c++20 / seam flags the product and
// the burndown measurement use.
//
// Parameters.cpp is not yet linkable as a whole: its NppParameters /
// LocalizationSwitcher / ... class members reference classes whose
// definitions live in not-yet-ported .cpp files (the shadow declarations of
// its Linux port block). The definitions at the bottom of this file are link
// doubles for exactly those not-yet-ported dependencies; every tested helper
// is pure production code:
//
//   * the bounded-copy helpers (StringCchCopyW / wcsncpy_s / wcscpy_s /
//     paramsCopyTrunc, the StringCch/wcsncpy_s(_TRUNCATE) stand-ins);
//   * the case-insensitive compares (_wcsicmp / _wcsnicmp / _stricmp);
//   * the path helpers (PathFindFileName / PathFindFileNameW /
//     PathRemoveExtension / PathRemoveFileSpec / PathCanonicalize /
//     GetFullPathNameW), each reproducing the visible Win32 contract the
//     Windows branch keeps;
//   * ExpandEnvironmentStrings / CompareStringOrdinal / GetACP;
//   * the file operations over real temp directories (CopyFile /
//     CreateDirectory / DeleteFile / ReplaceFile / MoveFileEx);
//   * the shortcut-file integrity pair (getMachineGUID + computeHMAC,
//     asserted against the RFC 4231 HMAC-SHA-256 vectors);
//   * the pure settings logic of the module proper: convertIntToFormatType,
//     cutString / cutStringBy (Parameters.cpp), and the header-inline
//     Date::toString, the HLS color conversions and the
//     CmdLineParamsDTO::FromCmdLineParams truncation (Parameters.h).
//
// The GUI paths (menus, dialogs, window queries) have no Linux replacement
// yet by design; the seam makes any accidental Win32 call a compile error,
// and the doubles below are never called.
//
// Exit code 0 = every case passed, 1 = at least one case failed.

// The real module, with the flags it is measured with (see the Makefile rule:
// -std=c++20 and -I platform/compat so <windows.h> resolves to the seam).
#include "Parameters.cpp"

#include <unistd.h> // ::getcwd, ::mkdtemp, ::getenv

#include <cstdio>
#include <filesystem>
#include <string>
#include <vector>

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
		char tpl[] = "/tmp/parameters-test-XXXXXX";
		const char* path = ::mkdtemp(tpl);
		if (!path)
			return L"";
		return string2wstring(std::string(path), CP_UTF8);
	}

	bool removeTree(const std::wstring& path)
	{
		std::error_code ec;
		std::filesystem::remove_all(std::filesystem::path(path), ec);
		return !ec;
	}

	std::string hexify(const std::string& raw)
	{
		static const char* digits = "0123456789abcdef";
		std::string out;
		out.reserve(raw.size() * 2);
		for (unsigned char c : raw)
		{
			out += digits[c >> 4];
			out += digits[c & 0x0F];
		}
		return out;
	}
}

int main()
{
	// ------------------------------------------------------------------
	// _wcsicmp / _wcsnicmp / _stricmp: case-insensitive compares.
	// ------------------------------------------------------------------
	expect(_wcsicmp(L"AbC", L"aBc") == 0, "_wcsicmp: equal ignoring case");
	expect((_wcsicmp(L"abc", L"abd") < 0), "_wcsicmp: orders the prefix");
	expect(_wcsnicmp(L"ABCDEFG", L"abcxxxx", 3) == 0, "_wcsnicmp: bounded prefix equal");
	expect(_wcsnicmp(L"ABCD", L"abcf", 4) != 0, "_wcsnicmp: differing within count");
	expect(_stricmp("SubType", "subtype") == 0, "_stricmp: equal ignoring case");

	// ------------------------------------------------------------------
	// PathFindFileName / PathFindFileNameW: both separators.
	// ------------------------------------------------------------------
	expect(PathFindFileNameW(L"C:\\dir\\sub\\file.txt") == std::wstring(L"file.txt"),
		"PathFindFileNameW: windows path -> filename");
	expect(PathFindFileNameW(L"/home/user/readme.md") == std::wstring(L"readme.md"),
		"PathFindFileNameW: posix path -> filename");
	expect(PathFindFileNameW(L"plain.txt") == std::wstring(L"plain.txt"),
		"PathFindFileNameW: no separator -> unchanged");
	expect(PathFindFileName(L"/a/b/c.cfg") == std::wstring(L"c.cfg"),
		"PathFindFileName: posix path -> filename");

	// ------------------------------------------------------------------
	// PathRemoveExtension: removes the last extension in place.
	// ------------------------------------------------------------------
	{
		wchar_t path[MAX_PATH] = L"/opt/app/config.xml";
		expect(PathRemoveExtension(path) == TRUE, "PathRemoveExtension: succeeds");
		expect(std::wstring(path) == L"/opt/app/config", "PathRemoveExtension: extension removed");

		wchar_t dotted[MAX_PATH] = L"/my.dir/file";
		PathRemoveExtension(dotted);
		expect(std::wstring(dotted) == L"/my.dir/file", "PathRemoveExtension: keeps dots in directories");
	}

	// ------------------------------------------------------------------
	// PathRemoveFileSpec: drops the last component in place.
	// ------------------------------------------------------------------
	{
		wchar_t path[MAX_PATH] = L"/usr/share/notepad++/config.xml";
		expect(PathRemoveFileSpec(path) == TRUE, "PathRemoveFileSpec: succeeds");
		expect(std::wstring(path) == L"/usr/share/notepad++", "PathRemoveFileSpec: file spec removed");

		wchar_t bare[MAX_PATH] = L"filename-only.txt";
		expect(PathRemoveFileSpec(bare) == FALSE, "PathRemoveFileSpec: nothing to remove -> FALSE");
	}

	// ------------------------------------------------------------------
	// PathCanonicalize: resolves "." and ".." lexically.
	// ------------------------------------------------------------------
	{
		wchar_t dst[MAX_PATH] = L"";
		expect(PathCanonicalize(dst, L"/a/b/../../c/d.txt") == TRUE, "PathCanonicalize: succeeds");
		expect(std::wstring(dst) == L"/c/d.txt", "PathCanonicalize: .. resolved lexically");
	}

	// ------------------------------------------------------------------
	// StringCchCopyW: bounded, always-terminating copy.
	// ------------------------------------------------------------------
	{
		wchar_t small[4] = L"";
		expect(StringCchCopyW(small, 4, L"abcdef") == STRSAFE_E_INSUFFICIENT_BUFFER,
			"StringCchCopyW: truncation answered STRSAFE_E_INSUFFICIENT_BUFFER");
		expect(std::wstring(small) == L"abc", "StringCchCopyW: keeps the valid prefix");

		wchar_t wide[16] = L"";
		expect(StringCchCopyW(wide, 16, L"hello") == S_OK, "StringCchCopyW: fits -> S_OK");
		expect(std::wstring(wide) == L"hello", "StringCchCopyW: content copied");
	}

	// ------------------------------------------------------------------
	// wcsncpy_s: bounded copy with the _TRUNCATE and count semantics.
	// ------------------------------------------------------------------
	{
		wchar_t dest[4] = L"";
		expect(wcsncpy_s(dest, 4, L"abcdef", _TRUNCATE) == 0, "wcsncpy_s(_TRUNCATE): succeeds");
		expect(std::wstring(dest) == L"abc", "wcsncpy_s(_TRUNCATE): keeps the valid prefix");

		wchar_t exact[4] = L"";
		expect(wcsncpy_s(exact, 4, L"abc", 3) == 0, "wcsncpy_s(count): exact count");
		expect(std::wstring(exact) == L"abc", "wcsncpy_s(count): content copied");
	}

	// wcscpy_s (the two-argument array form the load() path uses).
	{
		wchar_t dest[MAX_PATH] = L"";
		expect(wcscpy_s(dest, L"/usr/bin") == 0, "wcscpy_s(array): succeeds");
		expect(std::wstring(dest) == L"/usr/bin", "wcscpy_s(array): content copied");
	}

	// ------------------------------------------------------------------
	// GetFullPathNameW: resolves against the process working directory.
	// ------------------------------------------------------------------
	{
		char cwd[4096]{};
		expect(::getcwd(cwd, sizeof(cwd) - 1) != nullptr, "getcwd: scratch setup");
		const std::wstring cwdW = string2wstring(cwd, CP_UTF8);

		wchar_t buffer[MAX_PATH] = L"";
		const DWORD len = GetFullPathNameW(L"sub/file.xml", MAX_PATH, buffer, nullptr);
		expect(len == cwdW.size() + std::wstring(L"/sub/file.xml").size(),
			"GetFullPathNameW: length is the resolved path's");
		expect(std::wstring(buffer) == cwdW + L"/sub/file.xml",
			"GetFullPathNameW: relative path resolved against cwd");

		// Too small a buffer answers the required size and leaves the buffer
		// untouched (the Win32 contract).
		wchar_t tiny[2] = L"";
		const DWORD required = GetFullPathNameW(L"sub/file.xml", 2, tiny, nullptr);
		expect(required == cwdW.size() + std::wstring(L"/sub/file.xml").size() + 1,
			"GetFullPathNameW: required-size answer includes the terminator");
		expect(tiny[0] == L'\0', "GetFullPathNameW: buffer untouched on required-size");
	}

	// ------------------------------------------------------------------
	// ExpandEnvironmentStrings: %VAR% from the process environment.
	// ------------------------------------------------------------------
	{
		::setenv("NPP_PORT_TEST_DIR", "/tmp/npp-port-test", 1);
		wchar_t out[MAX_PATH] = L"";
		const DWORD n = ExpandEnvironmentStrings(L"dir=%NPP_PORT_TEST_DIR%;", out, MAX_PATH);
		expect(std::wstring(out) == L"dir=/tmp/npp-port-test;", "ExpandEnvironmentStrings: variable expanded");
		expect(n == std::wstring(out).size(), "ExpandEnvironmentStrings: length excludes the terminator");

		wchar_t literal[MAX_PATH] = L"";
		ExpandEnvironmentStrings(L"%NPP_PORT_TEST_UNDEFINED_VAR% stays", literal, MAX_PATH);
		expect(std::wstring(literal) == L"%NPP_PORT_TEST_UNDEFINED_VAR% stays",
			"ExpandEnvironmentStrings: unresolvable reference stays literal");

		wchar_t small[4] = L"";
		const DWORD needed = ExpandEnvironmentStrings(L"%NPP_PORT_TEST_DIR%", small, 4);
		expect(needed == std::wstring(L"/tmp/npp-port-test").size() + 1,
			"ExpandEnvironmentStrings: required-size answer");
	}

	// ------------------------------------------------------------------
	// CompareStringOrdinal: codepoint-ordinal comparison.
	// ------------------------------------------------------------------
	{
		expect(CompareStringOrdinal(L"abc", -1, L"abc", -1, FALSE) == CSTR_EQUAL,
			"CompareStringOrdinal: equal strings");
		expect(CompareStringOrdinal(L"abc", -1, L"abd", -1, FALSE) == CSTR_LESS_THAN,
			"CompareStringOrdinal: orders the prefix");
		expect(CompareStringOrdinal(L"ABC", -1, L"abc", -1, TRUE) == CSTR_EQUAL,
			"CompareStringOrdinal: case-insensitive equal");
		expect(CompareStringOrdinal(L"ABC", -1, L"abc", -1, FALSE) != CSTR_EQUAL,
			"CompareStringOrdinal: case-sensitive differs");
		expect(CompareStringOrdinal(L"abc", -1, L"abcd", -1, FALSE) == CSTR_LESS_THAN,
			"CompareStringOrdinal: shorter string is lesser on equal prefix");
	}

	// ------------------------------------------------------------------
	// GetACP: the system code-page table.
	// ------------------------------------------------------------------
	{
		// Whatever codeset the C locale reports, the answer must be a real
		// Windows code-page number (65001 for UTF-8, 0 only when unknown).
		const UINT acp = GetACP();
		expect(acp == 0 || acp == 65001 || (acp >= 1250 && acp <= 1257) || acp >= 20127,
			"GetACP: answers a Windows code page number");
	}

	// ------------------------------------------------------------------
	// File operations over a real scratch directory.
	// ------------------------------------------------------------------
	{
		const std::wstring dir = makeScratchDir();
		expect(!dir.empty(), "scratch directory created");

		// CreateDirectory: one level, FALSE when it exists.
		const std::wstring sub = dir + L"/created";
		expect(CreateDirectory(sub.c_str(), nullptr) == TRUE, "CreateDirectory: creates one level");
		expect(CreateDirectory(sub.c_str(), nullptr) == FALSE, "CreateDirectory: exists -> FALSE");
		expect(std::filesystem::exists(std::filesystem::path(sub)), "CreateDirectory: visible on disk");

		// CopyFile: overwrite honoured, failIfExists honoured.
		const std::wstring src = dir + L"/src.txt";
		const std::wstring dst = dir + L"/dst.txt";
		{
			std::FILE* f = std::fopen(wstring2string(src, CP_UTF8).c_str(), "wb");
			std::fputs("payload", f);
			std::fclose(f);
		}
		expect(CopyFile(src.c_str(), dst.c_str(), TRUE) == TRUE, "CopyFile: plain copy");
		expect(CopyFile(src.c_str(), dst.c_str(), TRUE) == FALSE, "CopyFile: failIfExists -> FALSE");
		expect(CopyFile(src.c_str(), dst.c_str(), FALSE) == TRUE, "CopyFile: overwrite allowed");

		// ReplaceFile: the replacement carries the replaced content, and a
		// named backup keeps the replaced content.
		const std::wstring repl = dir + L"/repl.txt";
		const std::wstring bak = dir + L"/replaced.bak";
		{
			std::FILE* f = std::fopen(wstring2string(repl, CP_UTF8).c_str(), "wb");
			std::fputs("new", f);
			std::fclose(f);
		}
		expect(ReplaceFile(dst.c_str(), repl.c_str(), bak.c_str(), REPLACEFILE_IGNORE_MERGE_ERRORS | REPLACEFILE_IGNORE_ACL_ERRORS, nullptr, nullptr) == TRUE,
			"ReplaceFile: replace with backup succeeds");
		{
			std::FILE* f = std::fopen(wstring2string(dst, CP_UTF8).c_str(), "rb");
			char buf[16]{};
			const size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
			std::fclose(f);
			buf[n] = '\0';
			expect(std::string(buf) == "new", "ReplaceFile: destination carries the replacement");
		}
		{
			std::FILE* f = std::fopen(wstring2string(bak, CP_UTF8).c_str(), "rb");
			char buf[16]{};
			const size_t n = std::fread(buf, 1, sizeof(buf) - 1, f);
			std::fclose(f);
			buf[n] = '\0';
			expect(std::string(buf) == "payload", "ReplaceFile: backup carries the replaced content");
		}

		// MoveFileEx: rename with the replace-existing contract.
		const std::wstring moved = dir + L"/moved.txt";
		expect(MoveFileEx(dst.c_str(), moved.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) == TRUE,
			"MoveFileEx: moves with replace-existing");
		expect(!std::filesystem::exists(std::filesystem::path(dst)), "MoveFileEx: source gone");

		// DeleteFile: removes, and a missing file is a failure.
		expect(DeleteFile(moved.c_str()) == TRUE, "DeleteFile: removes the file");
		expect(DeleteFile(moved.c_str()) == FALSE, "DeleteFile: missing file -> FALSE");

		expect(removeTree(dir), "scratch directory removed");
	}

	// ------------------------------------------------------------------
	// GetModuleFileName: /proc/self/exe.
	// ------------------------------------------------------------------
	{
		wchar_t exePath[MAX_PATH] = L"";
		const DWORD n = GetModuleFileName(nullptr, exePath, MAX_PATH);
		expect(n > 0, "GetModuleFileName: answers the executable path length");
		expect(std::filesystem::exists(std::filesystem::path(exePath)),
			"GetModuleFileName: path exists on disk");
	}

	// ------------------------------------------------------------------
	// GetMachineGUID + computeHMAC: the shortcut-file integrity pair,
	// asserted against the RFC 4231 HMAC-SHA-256 test vectors.
	// ------------------------------------------------------------------
	{
		// The machine identifier is the /etc/machine-id contract: whatever it
		// answers, it must never carry the file's trailing newline.
		const std::string guid = getMachineGUID();
		expect(guid.find_first_of("\r\n") == std::string::npos, "getMachineGUID: answer is trimmed");

		// RFC 4231 test case 1.
		expect(hexify(computeHMAC(std::string(20, '\x0b'), "Hi There")) ==
			"b0344c61d8db38535ca8afceaf0bf12b881dc200c9833da726e9376c2e32cff7",
			"computeHMAC: RFC 4231 test case 1");

		// RFC 4231 test case 2.
		expect(hexify(computeHMAC("Jefe", "what do ya want for nothing?")) ==
			"5bdcc146bf60754e6a042426089575c75a003f089d2739839dec58b964ec3843",
			"computeHMAC: RFC 4231 test case 2");

		// RFC 4231 test case 7: a key larger than the SHA-256 block size is
		// hashed first.
		expect(hexify(computeHMAC(std::string(131, '\xaa'),
			"Test Using Larger Than Block-Size Key - Hash Key First")) ==
			"60e431591ee0b67f0d8a26aacbf5b77f8e0bc6213728c5140546040f0ee37f54",
			"computeHMAC: RFC 4231 test case 7 (long key)");
	}

	// ------------------------------------------------------------------
	// The pure settings logic of the module proper.
	// ------------------------------------------------------------------
	{
		// convertIntToFormatType: 0/1/2 map to the EOL kinds, everything else
		// answers the given default.
		expect(convertIntToFormatType(0) == EolType::windows, "convertIntToFormatType: 0 -> windows");
		expect(convertIntToFormatType(1) == EolType::macos, "convertIntToFormatType: 1 -> macos");
		expect(convertIntToFormatType(2) == EolType::unix, "convertIntToFormatType: 2 -> unix");
		expect(convertIntToFormatType(7, EolType::osdefault) == EolType::osdefault,
			"convertIntToFormatType: invalid -> default");

		// cutString: whitespace split, empty tokens dropped.
		std::vector<std::wstring> tokens;
		cutString(L"  alpha  beta  ", tokens);
		expect(tokens.size() == 2 && tokens[0] == L"alpha" && tokens[1] == L"beta",
			"cutString: whitespace split without empty tokens");

		// cutStringBy: delimited split with the empty-token rule.
		std::vector<std::wstring> byComma;
		cutStringBy(L"a,,b", byComma, L',', false);
		expect(byComma.size() == 2 && byComma[0] == L"a" && byComma[1] == L"b",
			"cutStringBy: empty tokens skipped when not allowed");
		std::vector<std::wstring> byCommaEmpty;
		cutStringBy(L"a,,b", byCommaEmpty, L',', true);
		expect(byCommaEmpty.size() == 3, "cutStringBy: empty tokens kept when allowed");

		// Date::toString: the YYYYMMDD Notepad++ date format.
		Date date(2024, 1, 15);
		expect(date.toString() == "20240115", "Date::toString: YYYYMMDD format");

		// The HLS conversions of Parameters.h, on the GDI scale. The pair is
		// quantized (8-bit RGB -> 1/240 units -> 8-bit RGB), so a round-trip
		// can land 1 unit off a channel -- the same loss the Windows pair
		// has; the exact answers are asserted where the GDI scale is exact.
		{
			const COLORREF colors[] = { white, black, red, blue, RGB(120, 200, 90) };
			for (const COLORREF c : colors)
			{
				HLSColour hls(c);
				const COLORREF back = hls.toRGB();
				const auto withinOne = [](int a, int b) { int d = a - b; if (d < 0) d = -d; return d <= 1; };
				expect(withinOne(GetRValue(back), GetRValue(c)) &&
					withinOne(GetGValue(back), GetGValue(c)) &&
					withinOne(GetBValue(back), GetBValue(c)),
					"HLSColour: RGB -> HLS -> RGB round-trip within quantization");
			}
			// The documented GDI answers: red is hue 0, luminance 120,
			// saturation 240 (the HLSMAX=240 scale); blue is hue 160; black
			// and white are unsaturated.
			HLSColour redHls(red);
			expect(redHls._hue == 0 && redHls._lightness == 120 && redHls._saturation == 240,
				"HLSColour: red answers the GDI (0, 120, 240)");
			HLSColour blueHls(blue);
			expect(blueHls._hue == 160 && blueHls._lightness == 120 && blueHls._saturation == 240,
				"HLSColour: blue answers the GDI (160, 120, 240)");
			HLSColour blackHls(black);
			expect(blackHls._hue == 0 && blackHls._lightness == 0 && blackHls._saturation == 0,
				"HLSColour: black is unsaturated");
		}

		// CmdLineParamsDTO::FromCmdLineParams: the fixed buffers truncate
		// exactly at MAX_PATH - 1 / 2048 - 1 characters.
		{
			CmdLineParams params;
			params._udlName = std::wstring(MAX_PATH + 10, L'x');
			params._pluginMessage = std::wstring(2048 + 10, L'y');
			const CmdLineParamsDTO dto = CmdLineParamsDTO::FromCmdLineParams(params);
			expect(std::wstring(dto._udlName) == std::wstring(MAX_PATH - 1, L'x'),
				"FromCmdLineParams: _udlName truncated at MAX_PATH - 1");
			expect(std::wstring(dto._pluginMessage) == std::wstring(2047, L'y'),
				"FromCmdLineParams: _pluginMessage truncated at 2047");

			CmdLineParams shortParams;
			shortParams._udlName = L"user.xml";
			shortParams._pluginMessage = L"hello";
			const CmdLineParamsDTO shortDto = CmdLineParamsDTO::FromCmdLineParams(shortParams);
			expect(std::wstring(shortDto._udlName) == L"user.xml", "FromCmdLineParams: short name copied");
			expect(std::wstring(shortDto._pluginMessage) == L"hello", "FromCmdLineParams: short message copied");
		}
	}

	// ------------------------------------------------------------------
	std::printf("%d failure(s)\n", g_failures);
	return g_failures == 0 ? 0 : 1;
}

// ---------------------------------------------------------------------------
// Link doubles for the not-yet-ported dependencies of Parameters.cpp's Linux
// port block. None of the tested paths reaches them at runtime; they exist so
// the real module links as compiled. They must be dropped once the real
// definitions land in their own translation units.
// ---------------------------------------------------------------------------

// NppDarkMode.cpp: only the dark message box / enablement query the module's
// load-failure paths call.
namespace NppDarkMode
{
	int darkMessageBoxW(HWND, LPCWSTR, LPCWSTR, UINT) { return 0; }
	bool isEnabled() { return false; }
	void setAdvancedOptions() {}
}

// AboutDlg.cpp's NetworkPathWarningBox (the session-load network-path
// warning); the load path constructs it only when the exit flag is clear and
// the session carries a network path, which no test drives.
intptr_t NetworkPathWarningBox::doDialog(bool) { return 0; }

// Notepad_plus_Window.cpp: the window class name of the window lookups (their
// portable FindWindow answers nullptr before the name is used).
const wchar_t* Notepad_plus_Window::getClassName() { return L"Notepad++"; }

// ScintillaEditView.cpp's language-name table (getLangIDFromStr /
// getLangNameInfoFromNameID read it; those paths are not exercised here).
LanguageNameInfo ScintillaEditView::_langNameInfoArray[L_EXTERNAL + 1] = {};

// localization.cpp's native-lang speaker (the load-failure message paths).
std::wstring NativeLangSpeaker::getLocalizedStrFromID(const char*, const std::wstring& defaultString) const { return defaultString; }
bool NativeLangSpeaker::isRTL() const { return false; }
int NativeLangSpeaker::messageBox(const char*, HWND, const wchar_t*, const wchar_t*, int, int, const wchar_t*) const { return 0; }

// UserDefineDialog.cpp's global UDL mappers (the UDL feed paths).
GlobalMappers& globalMappper()
{
	static GlobalMappers gm;
	return gm;
}

// NppBigSwitch.cpp's exit flag (the session-load network-path warning reads
// it; no test drives that path).
std::atomic<bool> g_bNppExitFlag{ false };

// ContextMenu.cpp's MenuItemUnit wide-string constructor (the menu-item
// builders of DynamicMenu::emplace_back use it; its body copies the strings
// into the item, which the tested paths do the same way inline).
MenuItemUnit::MenuItemUnit(unsigned long cmdID, const wchar_t* itemName, const wchar_t* parentFolderName)
{
	_cmdID = cmdID;
	_itemName = itemName ? itemName : L"";
	_parentFolderName = parentFolderName ? parentFolderName : L"";
}

// shortcut.cpp's shortcut-class members (the module builds, mutates and
// serializes these objects; the bodies are the Windows dialog/walk logic,
// which no tested path reaches -- the doubles carry the state the tested
// serialization paths read).
void Shortcut::setName(const wchar_t* menuName, const wchar_t* shortcutName)
{
	if (menuName)
		std::wcsncpy(_menuName, menuName, menuItemStrLenMax - 1);
	_menuName[menuItemStrLenMax - 1] = L'\0';
	if (shortcutName)
	{
		std::wcsncpy(_name, shortcutName, menuItemStrLenMax - 1);
		_name[menuItemStrLenMax - 1] = L'\0';
	}
}

bool CommandShortcut::assign(const Shortcut& sct)
{
	// the real body assigns through the Shortcut base (CommandShortcut has no
	// operator= of its own); the id of the matched definition is not read by
	// any tested path.
	static_cast<Shortcut&>(*this) = sct;
	return true;
}

void CommandShortcut::setCategoryFromMenu(HMENU) {}

KeyCombo ScintillaKeyMap::getKeyComboByIndex(size_t index) const
{
	return (index < _keyCombos.size()) ? _keyCombos[index] : KeyCombo{};
}

void ScintillaKeyMap::setKeyComboByIndex(int index, KeyCombo combo)
{
	if (index >= 0 && static_cast<size_t>(index) < _keyCombos.size())
		_keyCombos[static_cast<size_t>(index)] = combo;
}

void ScintillaKeyMap::removeKeyComboByIndex(size_t index)
{
	if (index < _keyCombos.size())
	{
		_keyCombos.erase(_keyCombos.begin() + static_cast<std::ptrdiff_t>(index));
		_size = _keyCombos.size();
	}
}

int ScintillaKeyMap::addKeyCombo(KeyCombo combo)
{
	_keyCombos.push_back(combo);
	_size = _keyCombos.size();
	return 1;
}

size_t ScintillaKeyMap::getSize() const { return _size; }

// MISC/Common/verifySignedfile.cpp's security guard (the wingup/plugin-list
// signature check; Parameters.cpp constructs it in buildGupParams, which no
// tested path reaches).
SecurityGuard::SecurityGuard() {}

// NppDarkMode.cpp's default dark colors (the DarkModeConf default initializer
// reads them; every tested path uses its own colors).
namespace NppDarkMode
{
	Colors getDarkModeDefaultColors(ColorTone)
	{
		return Colors{};
	}
}
