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


#include "Common.h"

#ifndef _WIN32
// Portable UTF-8 <-> wide conversion (decision D6: wchar_t is UTF-32 on Linux).
#include "../../platform/npp_unicode.h"
#endif

#include <windows.h>

#include <commctrl.h>
#include <excpt.h>
#include <filesystem>
#include <shellapi.h>
#include <shlobj.h>
#include <shlwapi.h>

#ifndef _WIN32
// Linux port: the portable branches need <fstream> (std::ofstream in writeLog
// and writeFileContent) and <sys/stat.h> (stat, mode bits and struct timespec
// in getFileAttributesExWithTimeout and fileTimeToYMD).
#include <sys/stat.h>
#include <sys/types.h>
#include <fcntl.h>
#include <fstream>
#endif
#include <algorithm>
#include <cassert>
#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <exception>
#include <iterator>
#include <locale>
#include <memory>
#include <sstream>
#include <stdexcept>
#include <string>
#include <vector>
#include <array>

#ifdef _WIN32
// Windows-only headers. The headers below are not compilable under the Linux
// seam (they drag in NppConstants.h's WM_USER, the Parameters/Buffer/WinControls
// headers, DPIManagerV2's USER_DEFAULT_SCREEN_DPI, ...), and on Linux only the
// Windows bodies of the functions further down use them. The portable branches
// below need none of them: the seam, npp_unicode.h and the standard library
// cover everything portable. See the individual #ifdef _WIN32 bodies and their
// #else Linux branches.
#include "Buffer.h"
#include "CustomFileDialog.h"
#include "FileInterface.h"
#include "NppConstants.h"
#include "NppDarkMode.h"
#include "Parameters.h"
#include "Utf8.h"
#include "dpiManagerV2.h"
#endif
#include "sha-256.h" // portable (pure C, no Windows dependency)

using namespace std;

#ifndef _WIN32
// ---------------------------------------------------------------------------
// Linux port: seam completion for Common.cpp.
//
// What is portable and what is not:
//   * Pure string/path/number helpers (tokenizeString, pathAppend, trim,
//     Version parsing/comparison, the WcharMbcsConvertor converters and the
//     codepage-normalizing string2wstring/wstring2string) compile and work
//     as-is or through small mechanical edits (lstrlen -> wcslen).
//   * File-attribute and file-content helpers are re-implemented on
//     std::filesystem/POSIX (doesFileExist, getFileContent, writeLog,
//     the read-only flag toggles, disk-space and attribute queries). Their
//     timeout parameters are accepted but the "abort a hanging network call"
//     guarantee is not reproducible yet: the call runs synchronously and
//     isTimeoutReached is always reported false (the call did complete).
//   * Everything that talks to a window, the clipboard, the shell, the
//     registry, the certificate store or the monitor layout has no Linux
//     replacement yet: no GTK widget, no clipboard/daemon integration, no
//     UAC. The Windows bodies stay byte-identical inside #ifdef _WIN32 and
//     their Linux branches answer "did not happen / not confirmed": stubs
//     return the failure value the Windows code produces on failure (an
//     empty folder selection, a null tooltip, a false clipboard write, a
//     CLR_INVALID background color, ...), never a fabricated success.
// ---------------------------------------------------------------------------

// Win32 values the portable branches return or compare against. The seam
// deliberately leaves Win32 constants undefined so that their use stays a
// coupling signal; these are the few values the *portable* code needs, with
// their SDK values, so that callers comparing return codes keep working.
// Keep in sync when the seam starts to define them.
namespace
{
	constexpr DWORD INVALID_FILE_ATTRIBUTES_VALUE = 0xFFFFFFFFu; // SDK INVALID_FILE_ATTRIBUTES
	constexpr DWORD FILE_ATTRIBUTE_READONLY_VALUE = 0x1u;        // SDK FILE_ATTRIBUTE_READONLY
	constexpr DWORD FILE_ATTRIBUTE_DIRECTORY_VALUE = 0x10u;      // SDK FILE_ATTRIBUTE_DIRECTORY
	constexpr DWORD FILE_ATTRIBUTE_NORMAL_VALUE = 0x80u;         // SDK FILE_ATTRIBUTE_NORMAL
	constexpr DWORD ERROR_SUCCESS_VALUE = 0u;                    // SDK ERROR_SUCCESS
	constexpr DWORD ERROR_FILE_NOT_FOUND_VALUE = 2u;             // SDK ERROR_FILE_NOT_FOUND
	constexpr DWORD ERROR_ACCESS_DENIED_VALUE = 5u;              // SDK ERROR_ACCESS_DENIED
	constexpr DWORD ERROR_CANCELLED_VALUE = 1223u;               // SDK ERROR_CANCELLED (declined UAC prompt)
	constexpr DWORD ERROR_INVALID_PARAMETER_VALUE = 87u;         // SDK ERROR_INVALID_PARAMETER
	constexpr HRESULT E_FAIL_VALUE = static_cast<HRESULT>(0x80004005); // SDK E_FAIL
	constexpr COLORREF CLR_INVALID_VALUE = static_cast<COLORREF>(0xFFFFFFFFu); // SDK CLR_INVALID

	// SDK EXCEPTION_* values: filter() is a pure function of its arguments and
	// keeps the Windows decision table; nobody invokes it without SEH.
	constexpr unsigned int EXCEPTION_ACCESS_VIOLATION_VALUE = 0xC0000005;
	constexpr int EXCEPTION_EXECUTE_HANDLER_VALUE = 1;
	constexpr int EXCEPTION_CONTINUE_SEARCH_VALUE = 0;

	// Case-insensitive wildcard matcher reproducing the PathMatchSpec subset the
	// callers use: '*' (crosses path separators) and '?', case-insensitive, and
	// the DOS special case "*.*" which matches every file name, extension or not.
	bool wildcardMatchSpec(const wchar_t* spec, const wchar_t* text)
	{
		const wchar_t* star = nullptr;
		const wchar_t* starText = nullptr;
		const wchar_t* s = spec;
		const wchar_t* t = text;

		while (*t != L'\0')
		{
			if (*s == L'?')
			{
				++s;
				++t;
			}
			else if (*s == L'*')
			{
				star = s++;
				starText = t;
			}
			else if (std::towlower(*s) == std::towlower(*t))
			{
				++s;
				++t;
			}
			else if (star)
			{
				s = star + 1;
				t = ++starText;
			}
			else
			{
				return false;
			}
		}

		while (*s == L'*')
			++s;
		return *s == L'\0';
	}

	// PathMatchSpec on a semicolon-separated list matches any of the specs, and
	// "*.*" matches everything.
	bool pathMatchSpecPort(const wchar_t* fileName, const wchar_t* spec)
	{
		const wchar_t* begin = spec;
		for (;;)
		{
			const wchar_t* sep = std::wcschr(begin, L';');
			const size_t len = sep ? static_cast<size_t>(sep - begin) : std::wcslen(begin);
			if (len > 0)
			{
				std::wstring one(begin, len);
				if (one == L"*.*" || wildcardMatchSpec(one.c_str(), fileName))
					return true;
			}
			if (!sep)
				return false;
			begin = sep + 1;
		}
	}
}
#endif

void printInt(int int2print)
{
#ifndef _WIN32
	// Linux port: would print the number into a message box; no GUI exists
	// yet, so there is nowhere to print it and the debug aid does nothing.
	(void)int2print;
#else
	wchar_t str[32];
	wsprintf(str, L"%d", int2print);
	::MessageBox(NULL, str, L"", MB_OK);
#endif
}


void printStr(const wchar_t *str2print)
{
#ifndef _WIN32
	// Linux port: would print the string into a message box; no GUI exists
	// yet, so there is nowhere to print it and the debug aid does nothing.
	(void)str2print;
#else
	::MessageBox(NULL, str2print, L"", MB_OK);
#endif
}

wstring commafyInt(size_t n)
{
	std::wstringstream ss;
	ss.imbue(getSysLocale());
	ss << n;
	return ss.str();
}

std::string getFileContent(const wchar_t* file2read, bool* pbFailed)
{
	if (pbFailed)
		*pbFailed = false; // reset

	if (!doesFileExist(file2read))
	{
		if (pbFailed)
			*pbFailed = true;
		return "";
	}

#ifndef _WIN32
	// Linux port: _wfopen takes the path as a wide string; on Linux the path
	// is a byte string, so go through std::filesystem::path (UTF-8, decision
	// D6). The read loop below is shared.
	FILE* fp = std::fopen(std::filesystem::path(file2read).c_str(), "rb");
#else
	FILE* fp = _wfopen(file2read, L"rb");
#endif
	if (!fp)
	{
		if (pbFailed)
			*pbFailed = true;
		return "";
	}
	
	static constexpr size_t blockSize = 1024 * 4; // 4K is optimal chunk for memory, cache, disk or network
	char data[blockSize];
	std::string wholeFileContent;
	size_t lenFile = 0;
	try {
		do
		{
			lenFile = fread(data, 1, blockSize, fp);
			if (lenFile == 0) break;
			wholeFileContent.append(data, lenFile);
		} while (lenFile > 0);
	}
	catch ([[maybe_unused]] const std::bad_alloc& ex)
	{
		if (pbFailed)
			*pbFailed = true;
		std::string().swap(wholeFileContent); // to immediately release all the allocated memory
#ifndef _WIN32
		// Linux port: the Windows body reports the allocation failure in a
		// message box here; no dialog service exists yet, so the failure is
		// reported only through *pbFailed.
#else
		::MessageBoxW(NULL, L"std::bad_alloc exception caught!\n\nProbably not enough contiguous memory to complete the operation.",
			L"Notepad++ - getFileContent", MB_OK | MB_ICONWARNING | MB_APPLMODAL);
#endif
	}
	catch (...)
	{
		if (pbFailed)
			*pbFailed = true;
		std::string().swap(wholeFileContent); // to immediately release all the allocated memory
	}

	fclose(fp);
	return wholeFileContent;
}

// Linux port: on Windows only the #else body of relativeFilePathToFullFilePath()
// calls this helper; [[maybe_unused]] keeps the Linux build warning-free there.
[[maybe_unused]] static char getDriveLetter()
{
#ifndef _WIN32
	// Linux port: drive letters are a Windows/DOS concept; there is no
	// current-directory drive to return. The only caller (the Windows body of
	// relativeFilePathToFullFilePath) never reaches this on Linux.
	return '\0';
#else
	char drive = '\0';
	wchar_t current[MAX_PATH];

	::GetCurrentDirectory(MAX_PATH, current);
	int driveNbr = ::PathGetDriveNumber(current);
	if (driveNbr != -1)
		drive = 'A' + static_cast<char>(driveNbr);

	return drive;
#endif
}


wstring relativeFilePathToFullFilePath(const wchar_t *relativeFilePath)
{
#ifndef _WIN32
	// Linux port: GetFullPathName() resolves a relative path against the
	// current working directory; std::filesystem::absolute() does the same.
	// The Windows drive-letter special cases below ("\foo" -> "C:\foo", via
	// getDriveLetter()) have no meaning on Linux and are skipped.
	std::filesystem::path p(relativeFilePath);
	if (p.is_relative())
		return std::filesystem::absolute(p).wstring();
	return std::wstring(relativeFilePath);
#else
	wstring fullFilePathName;
	BOOL isRelative = ::PathIsRelative(relativeFilePath);

	if (isRelative)
	{
		wchar_t fullFileName[MAX_PATH];
		::GetFullPathName(relativeFilePath, MAX_PATH, fullFileName, NULL);
		fullFilePathName += fullFileName;
	}
	else
	{
		if ((relativeFilePath[0] == '\\' && relativeFilePath[1] != '\\') || relativeFilePath[0] == '/')
		{
			fullFilePathName += getDriveLetter();
			fullFilePathName += ':';
		}

		fullFilePathName += relativeFilePath;
	}

	return fullFilePathName;
#endif
}


void writeFileContent(const wchar_t *file2write, const char *content2write)
{
#ifndef _WIN32
	// Linux port: Win32_IO_File opens with CREATE_ALWAYS | GENERIC_WRITE
	// (see FileInterface.cpp); std::ofstream with trunc has the same visible
	// effect of replacing the file. Nothing is written when the file cannot
	// be opened, like on Windows; the error itself is not reported here.
	std::ofstream out(std::filesystem::path(file2write), std::ios_base::out | std::ios_base::binary | std::ios_base::trunc);
	if (out.is_open())
		out << content2write;
#else
	Win32_IO_File file(file2write);

	if (file.isOpened())
		file.writeStr(content2write);
#endif
}

DWORD writeFileContentEx(const wchar_t* file2write, const char* content2write, size_t length)
{
#ifndef _WIN32
	// Linux port: same replacement as writeFileContent() above, plus the
	// error code Win32_IO_File::getLastErrorCode() would carry. POSIX errno
	// values flow out instead of Win32 error codes; 0 (ERROR_SUCCESS) means
	// success, so a caller's "!= ERROR_SUCCESS" check stays correct.
	std::ofstream out(std::filesystem::path(file2write), std::ios_base::out | std::ios_base::binary | std::ios_base::trunc);
	if (out.is_open())
	{
		out.write(content2write, length);
		return out.good() ? ERROR_SUCCESS_VALUE : ERROR_ACCESS_DENIED_VALUE;
	}
	return ERROR_ACCESS_DENIED_VALUE;
#else
	Win32_IO_File file(file2write);

	if (file.isOpened())
		file.writeStr(content2write, length);

	return file.getLastErrorCode();
#endif
}


void writeLog(const wchar_t* logFileName, const char* log2write)
{
#ifndef _WIN32
	// Linux port: CreateFileW(OPEN_ALWAYS) + SetFilePointerEx(FILE_END) is
	// append mode; std::ofstream with app has the same visible effect and
	// silently writes nothing when the file cannot be opened, like Windows.
	std::ofstream logFile(std::filesystem::path(logFileName), std::ios_base::out | std::ios_base::app | std::ios_base::binary);
	if (!logFile.is_open())
		return;

	// GetLocalTime equivalent: the local wall-clock time into a SYSTEMTIME.
	SYSTEMTIME currentTime = {};
	{
		std::time_t now = std::time(nullptr);
		std::tm tmNow{};
		localtime_r(&now, &tmNow);
		currentTime.wYear = static_cast<WORD>(tmNow.tm_year + 1900);
		currentTime.wMonth = static_cast<WORD>(tmNow.tm_mon + 1);
		currentTime.wDay = static_cast<WORD>(tmNow.tm_mday);
		currentTime.wDayOfWeek = static_cast<WORD>(tmNow.tm_wday);
		currentTime.wHour = static_cast<WORD>(tmNow.tm_hour);
		currentTime.wMinute = static_cast<WORD>(tmNow.tm_min);
		currentTime.wSecond = static_cast<WORD>(tmNow.tm_sec);
	}
	wstring dateTimeStrW = getDateTimeStrFrom(L"yyyy-MM-dd HH:mm:ss", currentTime);
	string log2writeStr = wstring2string(dateTimeStrW, CP_UTF8);
	log2writeStr += "  ";
	log2writeStr += log2write;
	log2writeStr += "\n";

	logFile << log2writeStr;
#else
	const DWORD accessParam{ GENERIC_READ | GENERIC_WRITE };
	const DWORD shareParam{ FILE_SHARE_READ | FILE_SHARE_WRITE };
	const DWORD dispParam{ OPEN_ALWAYS }; // Open existing file for writing without destroying it or create new
	const DWORD attribParam{ FILE_ATTRIBUTE_NORMAL };
	HANDLE hFile = ::CreateFileW(logFileName, accessParam, shareParam, NULL, dispParam, attribParam, NULL);

	if (hFile != INVALID_HANDLE_VALUE)
	{
		LARGE_INTEGER offset{};
		offset.QuadPart = 0;
		::SetFilePointerEx(hFile, offset, NULL, FILE_END);

		SYSTEMTIME currentTime = {};
		::GetLocalTime(&currentTime);
		wstring dateTimeStrW = getDateTimeStrFrom(L"yyyy-MM-dd HH:mm:ss", currentTime);
		string log2writeStr = wstring2string(dateTimeStrW, CP_UTF8);
		log2writeStr += "  ";
		log2writeStr += log2write;
		log2writeStr += "\n";

		DWORD bytes_written = 0;
		::WriteFile(hFile, log2writeStr.c_str(), static_cast<DWORD>(log2writeStr.length()), &bytes_written, NULL);

		::FlushFileBuffers(hFile);
		::CloseHandle(hFile);
	}
#endif
}

void writeLog(const wchar_t* logFileName, const wchar_t* log2write)
{
#ifndef _WIN32
	// Linux port: the Windows body converts the wide text with CP_ACP, the
	// system ANSI code page. Linux has no ANSI code page; the port is UTF-8
	// end to end (decision D6), so the conversion goes through the default
	// (UTF-8) code page of wstring2string().
	string log2WriteA = wstring2string(log2write, CP_UTF8);
	return writeLog(logFileName, log2WriteA.c_str());
#else
	string log2WriteA = wstring2string(log2write, CP_ACP);
	return writeLog(logFileName, log2WriteA.c_str());
#endif
}

wstring folderBrowser(HWND parent, const wstring & title, int outputCtrlID, const wchar_t *defaultStr)
{
#ifndef _WIN32
	// Linux port: would read the current folder from the edit control
	// (GetDlgItemText), open the custom folder-picker dialog parented to
	// `parent` (CustomFileDialog::pickFolder) and write the picked folder
	// back to the control (SetDlgItemText). No dialog exists yet, so the
	// dialog is never shown; an empty wstring is what the Windows dialog
	// returns when the user cancels, which is the honest "nothing picked".
	(void)parent;
	(void)title;
	(void)outputCtrlID;
	(void)defaultStr;
	return wstring();
#else
	wstring folderName;
	CustomFileDialog dlg(parent);
	dlg.setTitle(title.c_str());

	// Get an initial directory from the edit control or from argument provided
	wchar_t directory[MAX_PATH] = {};
	if (outputCtrlID != 0)
		::GetDlgItemText(parent, outputCtrlID, directory, _countof(directory));
	directory[_countof(directory) - 1] = '\0';
	if (!directory[0] && defaultStr)
		dlg.setFolder(defaultStr);
	else if (directory[0])
		dlg.setFolder(directory);

	folderName = dlg.pickFolder();
	if (!folderName.empty())
	{
		// Send the result back to the edit control
		if (outputCtrlID != 0)
			::SetDlgItemText(parent, outputCtrlID, folderName.c_str());
	}
	return folderName;
#endif
}


wstring getFolderName(HWND parent, const wchar_t *defaultDir)
{
#ifndef _WIN32
	// Linux port: would open the folder-picker dialog (see folderBrowser()
	// above); no dialog exists yet, so nothing is picked.
	(void)parent;
	(void)defaultDir;
	return wstring();
#else
	return folderBrowser(parent, L"Select a folder", 0, defaultDir);
#endif
}


void ClientRectToScreenRect(HWND hWnd, RECT* rect)
{
#ifndef _WIN32
	// Linux port: would map the client-area rectangle to screen coordinates
	// through ClientToScreen. There is no window and no coordinate mapping
	// yet; the rectangle is left untouched rather than translated with
	// invented coordinates.
	(void)hWnd;
	(void)rect;
#else
	POINT		pt{};

	pt.x		 = rect->left;
	pt.y		 = rect->top;
	::ClientToScreen( hWnd, &pt );
	rect->left   = pt.x;
	rect->top    = pt.y;

	pt.x		 = rect->right;
	pt.y		 = rect->bottom;
	::ClientToScreen( hWnd, &pt );
	rect->right  = pt.x;
	rect->bottom = pt.y;
#endif
}


std::vector<wstring> tokenizeString(const wstring & tokenString, const char delim)
{
	//Vector is created on stack and copied on return
	std::vector<wstring> tokens;

    // Skip delimiters at beginning.
	wstring::size_type lastPos = tokenString.find_first_not_of(delim, 0);
    // Find first "non-delimiter".
    wstring::size_type pos     = tokenString.find_first_of(delim, lastPos);

    while (pos != std::string::npos || lastPos != std::string::npos)
    {
        // Found a token, add it to the vector.
        tokens.push_back(tokenString.substr(lastPos, pos - lastPos));
        // Skip delimiters.  Note the "not_of"
        lastPos = tokenString.find_first_not_of(delim, pos);
        // Find next "non-delimiter"
        pos = tokenString.find_first_of(delim, lastPos);
    }
	return tokens;
}


void ScreenRectToClientRect(HWND hWnd, RECT* rect)
{
#ifndef _WIN32
	// Linux port: would map the screen rectangle to client coordinates
	// through ScreenToClient; no window exists yet, see
	// ClientRectToScreenRect() above.
	(void)hWnd;
	(void)rect;
#else
	POINT		pt{};

	pt.x		 = rect->left;
	pt.y		 = rect->top;
	::ScreenToClient( hWnd, &pt );
	rect->left   = pt.x;
	rect->top    = pt.y;

	pt.x		 = rect->right;
	pt.y		 = rect->bottom;
	::ScreenToClient( hWnd, &pt );
	rect->right  = pt.x;
	rect->bottom = pt.y;
#endif
}


int filter(unsigned int code, struct _EXCEPTION_POINTERS *)
{
#ifndef _WIN32
	// Linux port: this is the structured-exception filter used by __except on
	// Windows. SEH does not exist on Linux, so nothing invokes it here; the
	// decision table below is the Windows one, expressed with the SDK values
	// (access violation -> handle, anything else -> keep searching).
	if (code == EXCEPTION_ACCESS_VIOLATION_VALUE)
		return EXCEPTION_EXECUTE_HANDLER_VALUE;
	return EXCEPTION_CONTINUE_SEARCH_VALUE;
#else
    if (code == EXCEPTION_ACCESS_VIOLATION)
        return EXCEPTION_EXECUTE_HANDLER;
    return EXCEPTION_CONTINUE_SEARCH;
#endif
}


bool isInList(const wchar_t* token, const wchar_t* list)
{
	if ((!token) || (!list))
		return false;

	static constexpr size_t wordLen = 64;
	const size_t listLen = std::wcslen(list);

	wchar_t word[wordLen] = { L'\0' };
	size_t i = 0;
	size_t j = 0;

	for (; i <= listLen; ++i)
	{
		if ((list[i] == L' ') || (list[i] == L'\0'))
		{
			if (j != 0)
			{
				word[j] = '\0';
				j = 0;

#ifndef _WIN32
				// Linux port: _wcsicmp() with the current C locale's case
				// folding (POSIX wcscasecmp) instead of the Win32 one.
				if (::wcscasecmp(token, word) == 0)
#else
				if (!::_wcsicmp(token, word))
#endif
					return true;
			}
		}
		else
		{
			word[j] = list[i];
			++j;

			if (j >= wordLen)
				return false;
		}
	}
	return false;
}


wstring purgeMenuItemString(const wchar_t * menuItemStr, bool keepAmpersand)
{
	static constexpr size_t cleanedNameLen = 64;
	wchar_t cleanedName[cleanedNameLen] = L"";
	size_t j = 0;
#ifndef _WIN32
	// Linux port: lstrlenW is strlenW in disguise; std::wcslen is the same
	// for a NUL-terminated wide string.
	size_t menuNameLen = std::wcslen(menuItemStr);
#else
	size_t menuNameLen = lstrlen(menuItemStr);
#endif
	if (menuNameLen >= cleanedNameLen)
		menuNameLen = cleanedNameLen - 1;

	for (size_t k = 0 ; k < menuNameLen ; ++k)
	{
		if (menuItemStr[k] == '\t')
		{
			cleanedName[k] = 0;
			break;
		}
		else
		{
			if (menuItemStr[k] == '&')
			{
				if (keepAmpersand)
					cleanedName[j++] = menuItemStr[k];
				//else skip
			}
			else
				cleanedName[j++] = menuItemStr[k];
		}
	}

	cleanedName[j] = 0;
	return cleanedName;
}


const wchar_t* WcharMbcsConvertor::char2wchar(const char* mbcs2Convert, size_t codepage, int lenMbcs, int* pLenWc, int* pBytesNotProcessed)
{
#ifndef _WIN32
	// Portable branch (Linux port, decision D6): every codepage argument is treated
	// as UTF-8, like the already-recabled string2wstring()/wstring2string() do. The
	// Windows contract is reproduced exactly, in particular the terminator-in-length
	// difference between a -1 and an explicit length, which getSizeW() exposes.
	// See port/converters-spec.md.
	// npp-port-converters BEGIN char2wchar-length
	(void)codepage;

	// Do not process NULL pointer
	if (!mbcs2Convert)
		return nullptr;

	// Do not process empty strings
	if (lenMbcs == 0 || (lenMbcs == -1 && mbcs2Convert[0] == 0))
	{
		_wideCharStr.empty();
		return _wideCharStr;
	}

	// The converted text, without the terminator. For a -1 length the terminator
	// counts into lenWc (MultiByteToWideChar(…, -1, …) counts it), for an explicit
	// length it goes to the extra slot sizeTo() provides.
	std::wstring converted;
	int bytesNotProcessed = 0;
	int lenWc = 0;

	if (lenMbcs == -1)
	{
		converted = npp::unicode::utf8ToWideCString(mbcs2Convert);
		lenWc = static_cast<int>(converted.size()) + 1;
	}
	else if (lenMbcs > 0)
	{
		// A multi-byte character cut at the end of the buffer is not converted now
		// and is reported in bytesNotProcessed, so callers always make progress.
		// Windows never reports the whole buffer as unprocessed (it converts an
		// only-character buffer with replacement instead), hence the guard.
		std::size_t notProcessed = 0;
		std::wstring candidate = npp::unicode::utf8ToWidePartial(mbcs2Convert, static_cast<std::size_t>(lenMbcs), &notProcessed);
		if (notProcessed < static_cast<std::size_t>(lenMbcs))
		{
			converted = candidate;
			lenWc = static_cast<int>(converted.size());
			bytesNotProcessed = static_cast<int>(notProcessed);
		}
		else
		{
			// The whole buffer is one incomplete character: convert it with
			// replacement (one U+FFFD) instead of reporting it.
			converted = npp::unicode::utf8ToWide(mbcs2Convert, static_cast<std::size_t>(lenMbcs));
			lenWc = static_cast<int>(converted.size());
		}
	}
	// Any other negative length is an invalid argument and converts nothing, like on Windows.

	if (lenWc > 0)
	{
		_wideCharStr.sizeTo(lenWc);
		wchar_t* const out = _wideCharStr;
		std::copy(converted.begin(), converted.end(), out);
		if (lenMbcs == -1)
			_wideCharStr[lenWc - 1] = '\0';
		else
			_wideCharStr[lenWc] = '\0';
	}
	else
		_wideCharStr.empty();

	if (pLenWc)
		*pLenWc = lenWc;
	if (pBytesNotProcessed)
		*pBytesNotProcessed = bytesNotProcessed;

	return _wideCharStr;
	// npp-port-converters END char2wchar-length
#else
	// Do not process NULL pointer
	if (!mbcs2Convert)
		return nullptr;

	// Do not process empty strings
	if (lenMbcs == 0 || (lenMbcs == -1 && mbcs2Convert[0] == 0))
	{
		_wideCharStr.empty();
		return _wideCharStr;
	}

	UINT cp = static_cast<UINT>(codepage);
	int bytesNotProcessed = 0;
	int lenWc = 0;

	// If length not specified, simply convert without checking
	if (lenMbcs == -1)
	{
		lenWc = MultiByteToWideChar(cp, 0, mbcs2Convert, lenMbcs, NULL, 0);
	}
	// Otherwise, test if we are cutting a multi-byte character at end of buffer
	else if (cp == CP_UTF8) // For UTF-8, we know how to test it
	{
		int indexOfLastChar = Utf8::characterStart(mbcs2Convert, lenMbcs - 1); // get index of last character
		if (indexOfLastChar != 0 && !Utf8::isValid(mbcs2Convert + indexOfLastChar, lenMbcs - indexOfLastChar)) // if it is not valid we do not process it right now (unless its the only character in string, to ensure that we always progress, e.g. that bytesNotProcessed < lenMbcs)
		{
			bytesNotProcessed = lenMbcs - indexOfLastChar;
		}
		lenWc = MultiByteToWideChar(cp, 0, mbcs2Convert, lenMbcs - bytesNotProcessed, NULL, 0);
	}
	else // For other encodings, ask system if there are any invalid characters; note that it will not correctly know if last character is cut when there are invalid characters inside the text
	{
		lenWc = MultiByteToWideChar(cp, MB_ERR_INVALID_CHARS, mbcs2Convert, lenMbcs, NULL, 0);
		if (lenWc == 0 && GetLastError() == ERROR_NO_UNICODE_TRANSLATION)
		{
			// Test without last byte
			if (lenMbcs > 1) lenWc = MultiByteToWideChar(cp, MB_ERR_INVALID_CHARS, mbcs2Convert, lenMbcs - 1, NULL, 0);
			if (lenWc == 0) // don't have to check that the error is still ERROR_NO_UNICODE_TRANSLATION, since only the length parameter changed
			{
				// TODO: should warn user about incorrect loading due to invalid characters
				// We still load the file, but the system will either strip or replace invalid characters (including the last character, if cut in half)
				lenWc = MultiByteToWideChar(cp, 0, mbcs2Convert, lenMbcs, NULL, 0);
			}
			else
			{
				// We found a valid text by removing one byte.
				bytesNotProcessed = 1;
			}
		}
		else if (lenWc == 0)
		{
			lenWc = MultiByteToWideChar(cp, 0, mbcs2Convert, lenMbcs, NULL, 0);
		}
	}

	if (lenWc > 0)
	{
		_wideCharStr.sizeTo(lenWc);
		MultiByteToWideChar(cp, 0, mbcs2Convert, lenMbcs - bytesNotProcessed, _wideCharStr, lenWc);
		if (lenMbcs == -1)
			_wideCharStr[lenWc - 1] = '\0';
		else
			_wideCharStr[lenWc] = '\0';
	}
	else
		_wideCharStr.empty();

	if (pLenWc)
		*pLenWc = lenWc;
	if (pBytesNotProcessed)
		*pBytesNotProcessed = bytesNotProcessed;

	return _wideCharStr;
#endif
}


// "mstart" and "mend" are pointers to indexes in mbcs2Convert,
// which are converted to the corresponding indexes in the returned wchar_t string.
const wchar_t* WcharMbcsConvertor::char2wchar(const char* mbcs2Convert, size_t codepage, intptr_t* mstart, intptr_t* mend, int mbcsLen)
{
#ifndef _WIN32
	// Portable branch (Linux port, decision D6). See port/converters-spec.md and
	// the comment in the char2wchar(…, lenMbcs, …) overload above. "mstart" and
	// "mend" are pointers to indexes in mbcs2Convert, which are converted to the
	// corresponding indexes in the returned wchar_t string.
	// npp-port-converters BEGIN char2wchar-offsets
	(void)codepage;

	// Do not process NULL pointer
	if (!mbcs2Convert) return nullptr;

	// Note: mbcsLen == 0 never reaches the conversion (the early return below
	// handles it), so the Windows ternary 'mbcsLen ? mbcsLen : -1' only ever
	// sees -1 or a positive length here.
	if (mbcsLen == 0 || (mbcsLen == -1 && mbcs2Convert[0] == 0))
	{
		_wideCharStr.empty();
		*mstart = 0;
		*mend = 0;
		return _wideCharStr;
	}

	std::wstring converted;
	int len = 0;

	if (mbcsLen == -1)
	{
		converted = npp::unicode::utf8ToWideCString(mbcs2Convert);
		len = static_cast<int>(converted.size()) + 1; // terminator included, like the -1 call
	}
	else if (mbcsLen > 0)
	{
		converted = npp::unicode::utf8ToWide(mbcs2Convert, static_cast<std::size_t>(mbcsLen));
		len = static_cast<int>(converted.size());
	}
	// Any other negative length is an invalid argument and converts nothing, like on Windows.

	if (len > 0)
	{
		_wideCharStr.sizeTo(len);
		wchar_t* const out = _wideCharStr;
		std::copy(converted.begin(), converted.end(), out);
		if (mbcsLen == -1)
			_wideCharStr[len - 1] = '\0';
		else
			_wideCharStr[len] = '\0';

		const intptr_t mbcsLen2 = mbcsLen ? mbcsLen : static_cast<intptr_t>(std::strlen(mbcs2Convert));
		// A negative offset is an invalid argument and maps to 0, like the failed
		// Windows call it replaces.
		const auto asIndex = [](intptr_t offset) -> std::size_t { return offset < 0 ? 0u : static_cast<std::size_t>(offset); };
		if (*mstart < mbcsLen2 && *mend <= mbcsLen2) // note the <= for *mend
		{
			*mstart = static_cast<intptr_t>(npp::unicode::utf8OffsetToWideOffset(mbcs2Convert, static_cast<std::size_t>(mbcsLen2), asIndex(*mstart)));
			*mend = static_cast<intptr_t>(npp::unicode::utf8OffsetToWideOffset(mbcs2Convert, static_cast<std::size_t>(mbcsLen2), asIndex(*mend)));
			if (*mstart >= len || *mend > len)
			{
				*mstart = 0;
				*mend = 0;
			}
		}
	}
	else
	{
		_wideCharStr.empty();
		*mstart = 0;
		*mend = 0;
	}
	return _wideCharStr;
	// npp-port-converters END char2wchar-offsets
#else
	// Do not process NULL pointer
	if (!mbcs2Convert) return NULL;

	if (mbcsLen == 0 || (mbcsLen == -1 && mbcs2Convert[0] == 0))
	{
		_wideCharStr.empty();
		*mstart = 0;
		*mend = 0;
		return _wideCharStr;
	}

	UINT cp = static_cast<UINT>(codepage);
	int len = MultiByteToWideChar(cp, 0, mbcs2Convert, mbcsLen ? mbcsLen : -1, NULL, 0);

	if (len > 0)
	{
		_wideCharStr.sizeTo(len);
		len = MultiByteToWideChar(cp, 0, mbcs2Convert, mbcsLen ? mbcsLen : -1, _wideCharStr, len);
		if (mbcsLen == -1) // added
			_wideCharStr[len - 1] = '\0';
		else
			_wideCharStr[len] = '\0';

		const intptr_t mbcsLen2 = mbcsLen ? mbcsLen : static_cast<intptr_t>(std::strlen(mbcs2Convert));
		if (*mstart < mbcsLen2 && *mend <= mbcsLen2)
		{
			*mstart = MultiByteToWideChar(cp, 0, mbcs2Convert, static_cast<int>(*mstart), _wideCharStr, 0);
			*mend = MultiByteToWideChar(cp, 0, mbcs2Convert, static_cast<int>(*mend), _wideCharStr, 0);
			if (*mstart >= len || *mend > len)
			{
				*mstart = 0;
				*mend = 0;
			}
		}
	}
	else
	{
		_wideCharStr.empty();
		*mstart = 0;
		*mend = 0;
	}
	return _wideCharStr;
#endif
}


const char* WcharMbcsConvertor::wchar2char(const wchar_t* wcharStr2Convert, size_t codepage, int lenWc, int* pLenMbcs)
{
#ifndef _WIN32
	// Portable branch (Linux port, decision D6): mirror of char2wchar(…, lenMbcs, …).
	// lenWc counts wide code units, which on Linux are code points (UTF-32), and
	// every codepage argument is treated as UTF-8. See port/converters-spec.md.
	// npp-port-converters BEGIN wchar2char-length
	(void)codepage;

	if (!wcharStr2Convert)
		return nullptr;

	if (lenWc == 0 || (lenWc == -1 && wcharStr2Convert[0] == 0))
	{
		_multiByteStr.empty();
		return _multiByteStr;
	}

	std::string converted;
	int lenMbcs = 0;

	if (lenWc == -1)
	{
		converted = npp::unicode::wideToUtf8CString(wcharStr2Convert);
		lenMbcs = static_cast<int>(converted.size()) + 1; // terminator included, like the -1 call
	}
	else if (lenWc > 0)
	{
		converted = npp::unicode::wideToUtf8(wcharStr2Convert, static_cast<std::size_t>(lenWc));
		lenMbcs = static_cast<int>(converted.size());
	}
	// Any other negative length is an invalid argument and converts nothing, like on Windows.

	if (lenMbcs > 0)
	{
		_multiByteStr.sizeTo(lenMbcs);
		char* const out = _multiByteStr;
		std::copy(converted.begin(), converted.end(), out);
		if (lenWc == -1)
			_multiByteStr[lenMbcs - 1] = '\0';
		else
			_multiByteStr[lenMbcs] = '\0';
	}
	else
		_multiByteStr.empty();

	if (pLenMbcs)
		*pLenMbcs = lenMbcs;
	return _multiByteStr;
	// npp-port-converters END wchar2char-length
#else
	if (!wcharStr2Convert)
		return nullptr;

	if (lenWc == 0 || (lenWc == -1 && wcharStr2Convert[0] == 0))
	{
		_multiByteStr.empty();
		return _multiByteStr;
	}

	UINT cp = static_cast<UINT>(codepage);
	int lenMbcs = WideCharToMultiByte(cp, 0, wcharStr2Convert, lenWc, NULL, 0, NULL, NULL);
	if (lenMbcs > 0)
	{
		_multiByteStr.sizeTo(lenMbcs);
		WideCharToMultiByte(cp, 0, wcharStr2Convert, lenWc, _multiByteStr, lenMbcs, NULL, NULL);
		if (lenWc == -1)
			_multiByteStr[lenMbcs - 1] = '\0';
		else
			_multiByteStr[lenMbcs] = '\0';
	}
	else
		_multiByteStr.empty();

	if (pLenMbcs)
		*pLenMbcs = lenMbcs;
	return _multiByteStr;
#endif
}


const char* WcharMbcsConvertor::wchar2char(const wchar_t* wcharStr2Convert, size_t codepage, intptr_t* mstart, intptr_t* mend, int wcharLenIn, int* lenOut)
{
#ifndef _WIN32
	// Portable branch (Linux port, decision D6): mirror of char2wchar(…, offsets…)
	// with one deliberate asymmetry kept: the mapping guard uses < for *mend here,
	// where the char2wchar() overload uses <=. See port/converters-spec.md.
	// npp-port-converters BEGIN wchar2char-offsets
	(void)codepage;

	if (!wcharStr2Convert)
		return nullptr;

	// wcharLenIn == 0 never reaches the conversion (the early return below
	// handles it), like on Windows.
	if (wcharLenIn == 0 || (wcharLenIn == -1 && wcharStr2Convert[0] == 0))
	{
		_multiByteStr.empty();
		*mstart = 0;
		*mend = 0;
		return _multiByteStr;
	}

	std::string converted;
	int len = 0;

	if (wcharLenIn == -1)
	{
		converted = npp::unicode::wideToUtf8CString(wcharStr2Convert);
		len = static_cast<int>(converted.size()) + 1; // terminator included, like the -1 call
	}
	else if (wcharLenIn > 0)
	{
		converted = npp::unicode::wideToUtf8(wcharStr2Convert, static_cast<std::size_t>(wcharLenIn));
		len = static_cast<int>(converted.size());
	}
	// Any other negative length is an invalid argument and converts nothing, like on Windows.

	if (len > 0)
	{
		_multiByteStr.sizeTo(len);
		char* const out = _multiByteStr;
		std::copy(converted.begin(), converted.end(), out);
		if (wcharLenIn == -1)
			_multiByteStr[len - 1] = '\0';
		else
			_multiByteStr[len] = '\0';

		const intptr_t wcharLenIn2 = wcharLenIn ? wcharLenIn : static_cast<intptr_t>(std::wcslen(wcharStr2Convert));
		const auto asIndex = [](intptr_t offset) -> std::size_t { return offset < 0 ? 0u : static_cast<std::size_t>(offset); };
		if (*mstart < wcharLenIn2 && *mend < wcharLenIn2) // note the < for *mend, unlike char2wchar()
		{
			*mstart = static_cast<intptr_t>(npp::unicode::wideOffsetToUtf8Offset(wcharStr2Convert, static_cast<std::size_t>(wcharLenIn2), asIndex(*mstart)));
			*mend = static_cast<intptr_t>(npp::unicode::wideOffsetToUtf8Offset(wcharStr2Convert, static_cast<std::size_t>(wcharLenIn2), asIndex(*mend)));
			if (*mstart >= len || *mend > len)
			{
				*mstart = 0;
				*mend = 0;
			}
		}
	}
	else
	{
		_multiByteStr.empty();
		*mstart = 0;
		*mend = 0;
	}

	if (lenOut)
		*lenOut = len;
	return _multiByteStr;
	// npp-port-converters END wchar2char-offsets
#else
	if (!wcharStr2Convert)
		return nullptr;

	if (wcharLenIn == 0 || (wcharLenIn == -1 && wcharStr2Convert[0] == 0))
	{
		_multiByteStr.empty();
		*mstart = 0;
		*mend = 0;
		return _multiByteStr;
	}

	UINT cp = static_cast<UINT>(codepage);

	int len = WideCharToMultiByte(cp, 0, wcharStr2Convert, wcharLenIn ? wcharLenIn : -1, NULL, 0, NULL, NULL);

	if (len > 0)
	{
		_multiByteStr.sizeTo(len);
		len = WideCharToMultiByte(cp, 0, wcharStr2Convert, wcharLenIn ? wcharLenIn : -1, _multiByteStr, len, NULL, NULL);
		if (wcharLenIn == -1)
			_multiByteStr[len - 1] = '\0';
		else
			_multiByteStr[len] = '\0';

		const intptr_t wcharLenIn2 = wcharLenIn ? wcharLenIn : static_cast<intptr_t>(std::wcslen(wcharStr2Convert));
		if (*mstart < wcharLenIn2 && *mend < wcharLenIn2)
		{
			*mstart = ::WideCharToMultiByte(cp, 0, wcharStr2Convert, static_cast<int>(*mstart), nullptr, 0, nullptr, nullptr);
			*mend = ::WideCharToMultiByte(cp, 0, wcharStr2Convert, static_cast<int>(*mend), nullptr, 0, nullptr, nullptr);
			if (*mstart >= len || *mend > len)
			{
				*mstart = 0;
				*mend = 0;
			}
		}
	}
	else
	{
		_multiByteStr.empty();
		*mstart = 0;
		*mend = 0;
	}

	if (lenOut)
		*lenOut = len;
	return _multiByteStr;
#endif
}


std::wstring string2wstring(const std::string& rString, UINT codepage)
{
#ifdef _WIN32
	// includes null terminator
	const int len = ::MultiByteToWideChar(codepage, 0, rString.c_str(), -1, nullptr, 0);
	if (len > 0)
	{
		auto str = std::wstring(len, L'\0');
		::MultiByteToWideChar(codepage, 0, rString.c_str(), -1, str.data(), len);
		str.resize(static_cast<size_t>(len) - 1); // remove extra null terminator
		return str;
	}
	return L"";
#else
	// The port is UTF-8 end to end. Linux has no ANSI code page, so every codepage
	// argument is treated as UTF-8; a Windows-written file in a legacy code page is
	// therefore decoded as UTF-8 and its invalid bytes become U+FFFD rather than
	// being silently reinterpreted. The result excludes the terminator, exactly like
	// the Windows branch above.
	(void)codepage;
	return npp::unicode::utf8ToWide(rString);
#endif
}

std::string wstring2string(const std::wstring& rwString, UINT codepage)
{
#ifdef _WIN32
	// includes null terminator
	const int len = ::WideCharToMultiByte(codepage, 0, rwString.c_str(), -1, nullptr, 0, nullptr, nullptr);
	if (len > 0)
	{
		auto str = std::string(len, '\0');
		::WideCharToMultiByte(codepage, 0, rwString.c_str(), -1, str.data(), len, nullptr, nullptr);
		str.resize(static_cast<size_t>(len) - 1); // remove extra null terminator
		return str;
	}
	return "";
#else
	// See the note in string2wstring(): UTF-8 only on Linux, terminator excluded,
	// which is what the Windows branch returns as well.
	(void)codepage;
	return npp::unicode::wideToUtf8(rwString);
#endif
}


// Escapes ampersands in file name to use it in menu
template <typename T>
wstring convertFileName(T beg, T end)
{
	wstring strTmp;

	for (T it = beg; it != end; ++it)
	{
		if (*it == '&') strTmp.push_back('&');
		strTmp.push_back(*it);
	}

	return strTmp;
}

// Build Recent File menu entries from given
wstring BuildMenuFileName(int filenameLen, unsigned int pos, const wstring &filename, bool ordinalNumber)
{
	wstring strTemp;

	if (ordinalNumber)
	{
		if (pos < 9)
		{
			strTemp.push_back('&');
			strTemp.push_back('1' + static_cast<wchar_t>(pos));
		}
		else if (pos == 9)
		{
			strTemp.append(L"1&0");
		}
		else
		{
			div_t splitDigits = div(pos + 1, 10);
			strTemp.append(std::to_wstring(splitDigits.quot));
			strTemp.push_back('&');
			strTemp.append(std::to_wstring(splitDigits.rem));
		}
		strTemp.append(L": ");
	}
	else
	{
		strTemp.push_back('&');
	}

	if (filenameLen > 0)
	{
		std::vector<wchar_t> vt(filenameLen + 1);
#ifndef _WIN32
		// Linux port: PathCompactPathEx() truncates the path to fit cch
		// characters (including the terminator) by replacing the middle with
		// "..."; the visible contract is reproduced below (fit within cch
		// chars, ellipsis in the middle, NUL-terminated). The exact
		// per-component algorithm of shlwapi is not reproduced.
		{
			const wchar_t* src = filename.c_str();
			const size_t cch = static_cast<size_t>(filenameLen) + 1;
			const size_t srcLen = std::wcslen(src);
			if (srcLen < cch)
			{
				std::wcsncpy(vt.data(), src, cch);
				if (srcLen < cch)
					vt[srcLen] = L'\0';
			}
			else if (cch <= 4)
			{
				// Not enough room for a useful prefix; Windows fills the
				// buffer with ellipsis up to the size available.
				const size_t dots = (cch == 0) ? 0 : cch - 1;
				for (size_t i = 0; i < dots; ++i)
					vt[i] = L'.';
				vt[dots] = L'\0';
			}
			else
			{
				const size_t keep = cch - 1 - 3; // chars besides the ellipsis
				const size_t front = (keep + 1) / 2;
				const size_t back = keep - front;
				std::wcsncpy(vt.data(), src, front);
				vt[front + 0] = L'.';
				vt[front + 1] = L'.';
				vt[front + 2] = L'.';
				std::wcsncpy(vt.data() + front + 3, src + srcLen - back, back);
				vt[cch - 1] = L'\0';
			}
		}
		strTemp.append(convertFileName(vt.begin(), vt.begin() + std::wcslen(vt.data())));
#else
		// W removed from PathCompactPathExW due to compiler errors for ANSI version.
		PathCompactPathEx(&vt[0], filename.c_str(), filenameLen + 1, 0);
		strTemp.append(convertFileName(vt.begin(), vt.begin() + lstrlen(&vt[0])));
#endif
	}
	else
	{
		// (filenameLen < 0)
		wstring::const_iterator it = filename.begin();

		if (filenameLen == 0)
#ifndef _WIN32
			// Linux port: PathFindFileName() skips past the last path
			// separator; both separators are accepted here because the port
			// may still carry Windows-style paths in configuration data.
			it += filename.find_last_of(L"\\/") == wstring::npos ? 0 : filename.find_last_of(L"\\/") + 1;
#else
			it += PathFindFileName(filename.c_str()) - filename.c_str();
#endif

		// MAX_PATH is still here to keep old trimming behaviour.
		if (filename.end() - it < MAX_PATH)
		{
			strTemp.append(convertFileName(it, filename.end()));
		}
		else
		{
			strTemp.append(convertFileName(it, it + MAX_PATH / 2 - 3));
			strTemp.append(L"...");
			strTemp.append(convertFileName(filename.end() - MAX_PATH / 2, filename.end()));
		}
	}

	return strTemp;
}


wstring pathRemoveFileSpec(wstring& path)
{
    wstring::size_type lastBackslash = path.find_last_of(L'\\');
    if (lastBackslash == wstring::npos)
    {
        if (path.size() >= 2 && path[1] == L':')  // "C:foo.bar" becomes "C:"
            path.erase(2);
        else
            path.erase();
    }
    else
    {
        if (lastBackslash == 2 && path[1] == L':' && path.size() >= 3)  // "C:\foo.exe" becomes "C:\"
            path.erase(3);
        else if (lastBackslash == 0 && path.size() > 1) // "\foo.exe" becomes "\"
            path.erase(1);
        else
            path.erase(lastBackslash);
    }
	return path;
}


wstring pathAppend(wstring& strDest, const wstring& str2append)
{
	if (strDest.empty() && str2append.empty()) // "" + ""
	{
		strDest = L"\\";
		return strDest;
	}

	if (strDest.empty() && !str2append.empty()) // "" + titi
	{
		strDest = str2append;
		return strDest;
	}

	if (strDest[strDest.length() - 1] == '\\' && (!str2append.empty() && str2append[0] == '\\')) // toto\ + \titi
	{
		strDest.erase(strDest.length() - 1, 1);
		strDest += str2append;
		return strDest;
	}

	if ((strDest[strDest.length() - 1] == '\\' && (!str2append.empty() && str2append[0] != '\\')) // toto\ + titi
		|| (strDest[strDest.length() - 1] != '\\' && (!str2append.empty() && str2append[0] == '\\'))) // toto + \titi
	{
		strDest += str2append;
		return strDest;
	}

	// toto + titi
	strDest += L"\\";
	strDest += str2append;

	return strDest;
}


COLORREF getCtrlBgColor(HWND hWnd)
{
#ifndef _WIN32
	// Linux port: would render the window's background into a memory bitmap
	// (WM_ERASEBKGND) and sample the pixel at (2, 2). No widget exists yet,
	// so the color cannot be determined; CLR_INVALID is what the Windows
	// body returns when the window/bitmap cannot be used.
	(void)hWnd;
	return CLR_INVALID_VALUE;
#else
	COLORREF crRet = CLR_INVALID;
	if (hWnd && IsWindow(hWnd))
	{
		RECT rc;
		if (GetClientRect(hWnd, &rc))
		{
			HDC hDC = GetDC(hWnd);
			if (hDC)
			{
				HDC hdcMem = CreateCompatibleDC(hDC);
				if (hdcMem)
				{
					HBITMAP hBmp = CreateCompatibleBitmap(hDC,
					rc.right, rc.bottom);
					if (hBmp)
					{
						HGDIOBJ hOld = SelectObject(hdcMem, hBmp);
						if (hOld)
						{
							if (SendMessage(hWnd, WM_ERASEBKGND, reinterpret_cast<WPARAM>(hdcMem), 0))
							{
								crRet = GetPixel(hdcMem, 2, 2); // 0, 0 is usually on the border
							}
							SelectObject(hdcMem, hOld);
						}
						DeleteObject(hBmp);
					}
					DeleteDC(hdcMem);
				}
				ReleaseDC(hWnd, hDC);
			}
		}
	}
	return crRet;
#endif
}


std::wstring stringToUpper(std::wstring strToConvert)
{
	std::transform(strToConvert.begin(), strToConvert.end(), strToConvert.begin(),
		[](auto ch) { return std::toupper(ch, getSysLocale()); });
	return strToConvert;
}

std::wstring stringToLower(std::wstring strToConvert)
{
	std::transform(strToConvert.begin(), strToConvert.end(), strToConvert.begin(),
		[](auto ch) { return std::tolower(ch, getSysLocale()); });
	return strToConvert;
}


wstring stringReplace(wstring subject, const wstring& search, const wstring& replace)
{
	size_t pos = 0;
	while ((pos = subject.find(search, pos)) != std::string::npos)
	{
		subject.replace(pos, search.length(), replace);
		pos += replace.length();
	}
	return subject;
}


void stringSplit(const wstring& input, const wstring& delimiter, std::vector<wstring>& output)
{
	size_t start = 0U;
	size_t end = input.find(delimiter);
	const size_t delimiterLength = delimiter.length();
	while (end != std::string::npos)
	{
		output.push_back(input.substr(start, end - start));
		start = end + delimiterLength;
		end = input.find(delimiter, start);
	}
	output.push_back(input.substr(start, end));
}


bool str2numberVector(wstring str2convert, std::vector<size_t>& numVect)
{
	numVect.clear();

	for (auto i : str2convert)
	{
		switch (i)
		{
		case ' ':
		case '0': case '1':	case '2': case '3':	case '4':
		case '5': case '6':	case '7': case '8':	case '9':
		{
			// correct. do nothing
		}
		break;

		default:
			return false;
		}
	}

	std::vector<wstring> v;
	stringSplit(str2convert, L" ", v);
	for (const auto& i : v)
	{
		// Don't treat empty string and the number greater than 9999
		if (!i.empty() && i.length() < 5)
		{
			numVect.push_back(std::stoi(i));
		}
	}
	return true;
}

void stringJoin(const std::vector<wstring>& strings, const wstring& separator, wstring& joinedString)
{
	size_t length = strings.size();
	for (size_t i = 0; i < length; ++i)
	{
		joinedString += strings.at(i);
		if (i != length - 1)
		{
			joinedString += separator;
		}
	}
}


wstring stringTakeWhileAdmissable(const wstring& input, const wstring& admissable)
{
	// Find first non-admissable character in "input", and remove everything after it.
	size_t idx = input.find_first_not_of(admissable);
	if (idx == std::string::npos)
	{
		return input;
	}
	else
	{
		return input.substr(0, idx);
	}
}


double stodLocale(const wstring& str, [[maybe_unused]] _locale_t loc, size_t* idx)
{
#ifndef _WIN32
	// Linux port: the Windows body parses with the passed _locale_t's numeric
	// rules (Sorters.h builds an en-US locale for it). Linux has no
	// _wcstod_l; the C locale's rules ('.' as the decimal point) are used.
	// Documented divergence until the locale seam exists -- the callers that
	// pass a real Windows _locale_t cannot pass one on Linux anyway.
	(void)loc;
	const wchar_t* ptr = str.c_str();
	errno = 0;
	wchar_t* eptr = nullptr;
	double ans = std::wcstod(ptr, &eptr);
	if (ptr == eptr)
		throw std::invalid_argument("invalid stod argument");
	if (errno == ERANGE)
		throw std::out_of_range("stod argument out of range");
	if (idx != NULL)
		*idx = static_cast<size_t>(eptr - ptr);
	return ans;
#else
	// Copied from the std::stod implementation but uses _wcstod_l instead of wcstod.
	const wchar_t* ptr = str.c_str();
	errno = 0;
	wchar_t* eptr;
#ifdef __MINGW32__
	double ans = ::wcstod(ptr, &eptr);
#else
	double ans = ::_wcstod_l(ptr, &eptr, loc);
#endif
	if (ptr == eptr)
		throw std::invalid_argument("invalid stod argument");
	if (errno == ERANGE)
		throw std::out_of_range("stod argument out of range");
	if (idx != NULL)
		*idx = static_cast<size_t>(eptr - ptr);
	return ans;
#endif
}

const std::locale& getSysLocale()
{
	static const auto systemLocale = []()
	{
		try {
			return std::locale("");
		}
		catch (const std::runtime_error&)
		{
			return std::locale::classic();
		}
	}();
	return systemLocale;
}

bool str2Clipboard(const wstring &str2cpy, HWND hwnd)
{
#ifndef _WIN32
	// Linux port: would place the text on the system clipboard as
	// CF_UNICODETEXT (GlobalAlloc/OpenClipboard/SetClipboardData/CloseClipboard).
	// No clipboard integration exists yet, so the copy did not happen and the
	// answer is the Windows one when any of those calls fails: false.
	(void)str2cpy;
	(void)hwnd;
	return false;
#else
	size_t len2Allocate = (str2cpy.size() + 1) * sizeof(wchar_t);
	HGLOBAL hglbCopy = ::GlobalAlloc(GMEM_MOVEABLE, len2Allocate);
	if (hglbCopy == NULL)
	{
		return false;
	}

	if (!::OpenClipboard(hwnd))
	{
		::GlobalFree(hglbCopy);
		return false;
	}

	if (!::EmptyClipboard())
	{
		::GlobalFree(hglbCopy);
		::CloseClipboard();
		return false;
	}

	// Lock the handle and copy the text to the buffer.
	auto* pStr = static_cast<wchar_t*>(::GlobalLock(hglbCopy));
	if (!pStr)
	{
		::GlobalFree(hglbCopy);
		::CloseClipboard();
		return false;
	}

	wcscpy_s(pStr, len2Allocate / sizeof(wchar_t), str2cpy.c_str());
	::GlobalUnlock(hglbCopy);
	// Place the handle on the clipboard.
	unsigned int clipBoardFormat = CF_UNICODETEXT;
	if (!::SetClipboardData(clipBoardFormat, hglbCopy))
	{
		::GlobalFree(hglbCopy);
		::CloseClipboard();
		return false;
	}

	if (!::CloseClipboard())
	{
		return false;
	}
	return true;
#endif
}

std::wstring strFromClipboard()
{
	std::wstring clipboardText;
#ifndef _WIN32
	// Linux port: would read the system clipboard (CF_UNICODETEXT). No
	// clipboard integration exists yet, so there is nothing to return -- the
	// same empty result the Windows body produces when the clipboard holds
	// no text. The EOL-trimming code below is shared and runs on whatever
	// this returns.
#else
	if (::OpenClipboard(NULL))
	{
		if (::IsClipboardFormatAvailable(CF_UNICODETEXT))
		{
			HANDLE hClipboardData = ::GetClipboardData(CF_UNICODETEXT);
			if (hClipboardData)
			{
				wchar_t* pWc = static_cast<wchar_t*>(::GlobalLock(hClipboardData));
				if (pWc)
				{
					clipboardText = pWc;
					::GlobalUnlock(hClipboardData);
				}
			}
		}
		::CloseClipboard();
	}
#endif

	// trim the EOL at the end of string if any
	// 1: X, \r, \n  => don't change
	if (clipboardText.length() < 2)
		return clipboardText;

	// 2: XX, \nX, \rX, X\r, X\n, \r\n, \r\r, \n\n, \n\r
	if (clipboardText.length() == 2)
	{
		if (clipboardText[1] != '\r' && clipboardText[1] != '\n') // XX, \nX, \rX  => don't change 
			return clipboardText;

		if (clipboardText[0] == '\r' && clipboardText[1] == '\n') // \r\n  => don't change
			return clipboardText;

		if (clipboardText[0] == '\r' && clipboardText[1] == '\r') // \r\r  => don't change
			return clipboardText;

		if (clipboardText[0] == '\n' && clipboardText[1] == '\n') // \n\n  => don't change
			return clipboardText;

		if (clipboardText[0] != '\r' && clipboardText[0] != '\n') // X\n, X\r  => remove \n or \r
		{
			wchar_t trimedResult[2]{};
			trimedResult[0] = clipboardText[0];
			trimedResult[1] = '\0';
			return trimedResult;
		}

		return clipboardText; // \n\r (unlikely happen, but if it does, keep them)
	}
	else // length >= 3    => Remove the EOL at the end of string
	{
		size_t posEol = clipboardText.length() - 2;
		if (clipboardText.substr(posEol) == L"\r\n")
			clipboardText.erase(posEol, 2);
		else if (clipboardText.substr(posEol + 1) == L"\r" || clipboardText.substr(posEol + 1) == L"\n")
			clipboardText.erase(posEol + 1, 1);
	}

	return clipboardText;
}

bool buf2Clipboard(const std::vector<Buffer*>& buffers, bool isFullPath, HWND hwnd)
{
#ifndef _WIN32
	// Linux port: would copy the open file names (Buffer::getFileName() /
	// getFullPathName()) to the clipboard, separated by CRLF. Neither the
	// clipboard (see str2Clipboard()) nor the Buffer class is adopted yet, so
	// the copy did not happen: false.
	(void)buffers;
	(void)isFullPath;
	(void)hwnd;
	return false;
#else
	const wstring crlf = L"\r\n";
	wstring selection;
	for (auto&& buf : buffers)
	{
		if (buf)
		{
			const wchar_t* fileName = isFullPath ? buf->getFullPathName() : buf->getFileName();
			if (fileName)
				selection += fileName;
		}

		if (!selection.empty() && !selection.ends_with(crlf))
			selection += crlf;
	}

	if (!selection.empty())
		return str2Clipboard(selection, hwnd);
	return false;
#endif
}

bool matchInList(const wchar_t *fileName, const std::vector<wstring> & patterns)
{
#ifndef _WIN32
	// Linux port: the PathMatchSpec subset the callers use is reproduced by
	// pathMatchSpecPort() above ('*'/'?', case-insensitive, ';'-separated
	// lists, the DOS special case "*.*").
	bool is_matched = false;
	for (size_t i = 0, len = patterns.size(); i < len; ++i)
	{
		if (patterns[i].length() > 1 && patterns[i][0] == '!')
		{
			if (pathMatchSpecPort(fileName, patterns[i].c_str() + 1))
				return false;

			continue;
		}

		if (pathMatchSpecPort(fileName, patterns[i].c_str()))
			is_matched = true;
	}
	return is_matched;
#else
	bool is_matched = false;
	for (size_t i = 0, len = patterns.size(); i < len; ++i)
	{
		if (patterns[i].length() > 1 && patterns[i][0] == '!')
		{
			if (PathMatchSpec(fileName, patterns[i].c_str() + 1))
				return false;

			continue;
		} 

		if (PathMatchSpec(fileName, patterns[i].c_str()))
			is_matched = true;
	}
	return is_matched;
#endif
}

bool matchInExcludeDirList(const wchar_t* dirName, const std::vector<wstring>& patterns, size_t level)
{
	for (size_t i = 0, len = patterns.size(); i < len; ++i)
	{
		size_t patterLen = patterns[i].length();

		if (patterLen > 3 && patterns[i][0] == '!' && patterns[i][1] == '+' && patterns[i][2] == '\\') // check for !+\folderPattern: for all levels - search this pattern recursively
		{
#ifndef _WIN32
			if (pathMatchSpecPort(dirName, patterns[i].c_str() + 3))
#else
			if (PathMatchSpec(dirName, patterns[i].c_str() + 3))
#endif
				return true;
		}
		else if (patterLen > 2 && patterns[i][0] == '!' && patterns[i][1] == '\\') // check for !\folderPattern: exclusive pattern for only the 1st level
		{
			if (level == 1)
#ifndef _WIN32
				if (pathMatchSpecPort(dirName, patterns[i].c_str() + 2))
#else
				if (PathMatchSpec(dirName, patterns[i].c_str() + 2))
#endif
					return true;
		}
	}
	return false;
}

bool allPatternsAreExclusion(const std::vector<wstring>& patterns)
{
	bool oneInclusionPatternFound = false;
	for (size_t i = 0, len = patterns.size(); i < len; ++i)
	{
		if (patterns[i][0] != '!')
		{
			oneInclusionPatternFound = true;
			break;
		}
	}
	return !oneInclusionPatternFound;
}

wstring GetLastErrorAsString(DWORD errorCode)
{
#ifndef _WIN32
	// Linux port: would ask the system for the text of the Win32 error code
	// (FormatMessageW). No mapping of Win32 error codes exists on Linux, so
	// the numeric fallback below is used -- the exact string the Windows body
	// builds when FormatMessageW fails, so callers always get something
	// meaningful rather than a fabricated system message. An empty string
	// still means "no error recorded" (the errorCode == 0 contract, which
	// on Windows also consults GetLastError; there is no thread-error state
	// to consult here).
	wstring errorMsg(L"");
	if (errorCode == 0)
		return errorMsg; // No error message has been recorded

	errorMsg += L"(Error code: ";
	errorMsg += std::to_wstring(errorCode);
	errorMsg += L")\r\n";
	return errorMsg;
#else
	wstring errorMsg(L"");
	// Get the error message, if any.
	// If both error codes (passed error n GetLastError) are 0, then return empty
	if (errorCode == 0)
		errorCode = GetLastError();
	if (errorCode == 0)
		return errorMsg; //No error message has been recorded

	LPWSTR messageBuffer = nullptr;
	DWORD isSuccessful = FormatMessageW(FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
		nullptr, errorCode, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT), reinterpret_cast<LPWSTR>(&messageBuffer), 0, nullptr);

	if (isSuccessful)
	{
		errorMsg += messageBuffer;
		LocalFree(messageBuffer);
	}
	else
	{
		errorMsg += L"(Error code: ";
		errorMsg += std::to_wstring(errorCode);
		errorMsg += L")\r\n";
	}

	return errorMsg;
#endif
}

#ifdef _WIN32
// Windows-only helpers of createToolTip() below; there is no tooltip widget
// on Linux, so nothing portable needs them.
static bool isHelpTipStaticTextCtrl(HWND hWnd)
{
	static constexpr int strLen = 8; // 8 is enough, WC_STATIC length is 7
	auto className = std::wstring(strLen, L'\0');
	className.resize(static_cast<size_t>(::GetClassNameW(hWnd, className.data(), strLen)));
	if (className != WC_STATIC)
	{
		return false;
	}

	const int ctrlStrLen = ::GetWindowTextLengthW(hWnd);
	if (ctrlStrLen == 0)
	{
		return false;
	}

	auto ctrlText = std::wstring(ctrlStrLen + 1, L'\0');
	ctrlText.resize(static_cast<size_t>(::GetWindowTextW(hWnd, ctrlText.data(), ctrlStrLen + 1)));
	if (ctrlText != L"(?)")
	{
		return false;
	}
	return true;
}

static LRESULT CALLBACK helpTipStaticTextCtrlParentClickProc(
	HWND hwnd,
	UINT Message,
	WPARAM wParam,
	LPARAM lParam,
	UINT_PTR uIdSubclass,
	DWORD_PTR dwRefData
)
{
	auto hTip = reinterpret_cast<HWND>(dwRefData);

	switch (Message)
	{
		case WM_NCDESTROY:
		{
			::RemoveWindowSubclass(hwnd, helpTipStaticTextCtrlParentClickProc, uIdSubclass);
			break;
		}

		case WM_COMMAND:
		{
			if (HIWORD(wParam) == STN_CLICKED
				&& lParam != 0
				&& uIdSubclass == static_cast<UINT_PTR>(lParam))
			{
				::SendMessage(hTip, TTM_POPUP, 0, 0);
			}
			break;
		}

		default:
			break;
	}

	return ::DefSubclassProc(hwnd, Message, wParam, lParam);
}
#endif // _WIN32

HWND createToolTip(int toolID, HWND hDlg, HINSTANCE hInst, wchar_t* pszText, bool isRTL)
{
#ifndef _WIN32
	// Linux port: would create the tooltip window (CreateWindowEx with
	// TOOLTIPS_CLASS), attach the tool via TTM_ADDTOOL, and on Linux also
	// subclass the parent for the click-to-show behavior. No tooltip widget
	// exists yet; the Windows body returns NULL when creation fails, and
	// that is the answer here too.
	(void)toolID;
	(void)hDlg;
	(void)hInst;
	(void)pszText;
	(void)isRTL;
	return nullptr;
#else
	if (!toolID || !hDlg || !pszText)
	{
		return NULL;
	}

	// Get the window of the tool.
	HWND hwndTool = GetDlgItem(hDlg, toolID);
	if (!hwndTool)
	{
		return NULL;
	}

	// Create the tooltip. g_hInst is the global instance handle.
	HWND hwndTip = CreateWindowEx(isRTL ? WS_EX_LAYOUTRTL : 0, TOOLTIPS_CLASS, NULL,
		WS_POPUP | TTS_ALWAYSTIP | TTS_BALLOON,
		CW_USEDEFAULT, CW_USEDEFAULT,
		CW_USEDEFAULT, CW_USEDEFAULT,
		hDlg, NULL,
		hInst, NULL);

	if (!hwndTip)
	{
		return NULL;
	}

	NppDarkMode::setDarkTooltips(hwndTip, NppDarkMode::ToolTipsType::tooltip);

	// Associate the tooltip with the tool.
	TOOLINFO toolInfo = {};
	toolInfo.cbSize = sizeof(toolInfo);
	toolInfo.hwnd = hDlg;
	toolInfo.uFlags = TTF_IDISHWND | TTF_SUBCLASS;
	toolInfo.uId = reinterpret_cast<UINT_PTR>(hwndTool);
	toolInfo.lpszText = pszText;
	if (!SendMessage(hwndTip, TTM_ADDTOOL, 0, reinterpret_cast<LPARAM>(&toolInfo)))
	{
		DestroyWindow(hwndTip);
		return NULL;
	}

	SendMessage(hwndTip, TTM_ACTIVATE, TRUE, 0);
	SendMessage(hwndTip, TTM_SETMAXTIPWIDTH, 0, 200);
	// Make tip stay 32 seconds (INT16_MAX - 1 is max allowed value)
	::SendMessage(hwndTip, TTM_SETDELAYTIME, TTDT_AUTOPOP, MAKELPARAM(INT16_MAX - 1, 0));

	if (isHelpTipStaticTextCtrl(hwndTool))
	{
		// Make tip for static text with "(?)" to appear almost immediately,
		// instead of default 500 ms delay.
		// "200" is used to avoid some "visual glitch" when moving mouse fast.
		::SendMessage(hwndTip, TTM_SETDELAYTIME, TTDT_INITIAL, MAKELPARAM(200, 0));

		// Subclass to make tooltip appear if user click on static text
		if (::GetWindowSubclass(hDlg, helpTipStaticTextCtrlParentClickProc, toolInfo.uId, nullptr) == FALSE)
		{
			::SetWindowSubclass(hDlg, helpTipStaticTextCtrlParentClickProc, toolInfo.uId, reinterpret_cast<DWORD_PTR>(hwndTip));
		}
	}

	return hwndTip;
#endif
}

HWND createToolTipRect(int toolID, HWND hWnd, HINSTANCE hInst, wchar_t* pszText, const RECT rc)
{
#ifndef _WIN32
	// Linux port: would create the rectangle-anchored tooltip window; no
	// tooltip widget exists yet (see createToolTip() above).
	(void)toolID;
	(void)hWnd;
	(void)hInst;
	(void)pszText;
	(void)rc;
	return nullptr;
#else
	if (!toolID || !hWnd || !pszText)
	{
		return NULL;
	}

	// Create the tooltip. g_hInst is the global instance handle.
	HWND hwndTip = CreateWindowEx(0, TOOLTIPS_CLASS, NULL,
		WS_POPUP | TTS_ALWAYSTIP | TTS_BALLOON,
		CW_USEDEFAULT, CW_USEDEFAULT,
		CW_USEDEFAULT, CW_USEDEFAULT,
		hWnd, NULL,
		hInst, NULL);

	if (!hwndTip)
	{
		return NULL;
	}

	// Associate the tooltip with the tool.
	TOOLINFO toolInfo = {};
	toolInfo.cbSize = sizeof(toolInfo);
	toolInfo.hwnd = hWnd;
	toolInfo.uFlags = TTF_SUBCLASS;
	toolInfo.uId = toolID;
	toolInfo.lpszText = pszText;
	toolInfo.rect = rc;
	if (!SendMessage(hwndTip, TTM_ADDTOOL, 0, reinterpret_cast<LPARAM>(&toolInfo)))
	{
		DestroyWindow(hwndTip);
		return NULL;
	}

	SendMessage(hwndTip, TTM_ACTIVATE, TRUE, 0);
	SendMessage(hwndTip, TTM_SETMAXTIPWIDTH, 0, 200);
	// Make tip stay 32 seconds and appear faster
	::SendMessage(hwndTip, TTM_SETDELAYTIME, TTDT_AUTOPOP, MAKELPARAM(INT16_MAX - 1, 0));
	::SendMessage(hwndTip, TTM_SETDELAYTIME, TTDT_INITIAL, MAKELPARAM(100, 0));

	return hwndTip;
#endif
}

bool isCertificateValidated(const wstring & fullFilePath, const wstring & subjectName2check)
{
#ifndef _WIN32
	// Linux port: would verify the Authenticode signature of the file
	// (CryptQueryObject/CryptMsgGetParam/CertFindCertificateInStore) against
	// `subjectName2check`. There is no Authenticode, no certificate store and
	// no WinVerifyTrust on Linux; the Windows body returns false when any
	// verification step fails, and "not validated" is what the callers must
	// assume here too.
	(void)fullFilePath;
	(void)subjectName2check;
	return false;
#else
	bool isOK = false;
	HCERTSTORE hStore = NULL;
	HCRYPTMSG hMsg = NULL;
	PCCERT_CONTEXT pCertContext = NULL;
	BOOL result = FALSE;
	DWORD dwEncoding = 0;
	DWORD dwContentType = 0;
	DWORD dwFormatType = 0;
	PCMSG_SIGNER_INFO pSignerInfo = NULL;
	DWORD dwSignerInfo = 0;
	CERT_INFO CertInfo{};
	LPWSTR szName = NULL;

	try {
		// Get message handle and store handle from the signed file.
		result = CryptQueryObject(CERT_QUERY_OBJECT_FILE,
			fullFilePath.c_str(),
			CERT_QUERY_CONTENT_FLAG_PKCS7_SIGNED_EMBED,
			CERT_QUERY_FORMAT_FLAG_BINARY,
			0,
			&dwEncoding,
			&dwContentType,
			&dwFormatType,
			&hStore,
			&hMsg,
			NULL);

		if (!result)
		{
			wstring errorMessage = L"Check certificate of " + fullFilePath + L" : ";
			errorMessage += GetLastErrorAsString(GetLastError());
			throw errorMessage;
		}

		// Get signer information size.
		result = CryptMsgGetParam(hMsg, CMSG_SIGNER_INFO_PARAM, 0, NULL, &dwSignerInfo);
		if (!result)
		{
			wstring errorMessage = L"CryptMsgGetParam first call: ";
			errorMessage += GetLastErrorAsString(GetLastError());
			throw errorMessage;
		}

		// Allocate memory for signer information.
		pSignerInfo = static_cast<PCMSG_SIGNER_INFO>(::LocalAlloc(LPTR, dwSignerInfo));
		if (!pSignerInfo)
		{
			wstring errorMessage = L"CryptMsgGetParam memory allocation problem: ";
			errorMessage += GetLastErrorAsString(GetLastError());
			throw errorMessage;
		}

		// Get Signer Information.
		result = ::CryptMsgGetParam(hMsg, CMSG_SIGNER_INFO_PARAM, 0, pSignerInfo, &dwSignerInfo);
		if (!result)
		{
			wstring errorMessage = L"CryptMsgGetParam: ";
			errorMessage += GetLastErrorAsString(GetLastError());
			throw errorMessage;
		}

		// Search for the signer certificate in the temporary 
		// certificate store.
		CertInfo.Issuer = pSignerInfo->Issuer;
		CertInfo.SerialNumber = pSignerInfo->SerialNumber;

		pCertContext = ::CertFindCertificateInStore(hStore, X509_ASN_ENCODING | PKCS_7_ASN_ENCODING, 0, CERT_FIND_SUBJECT_CERT, &CertInfo, nullptr);
		if (!pCertContext)
		{
			wstring errorMessage = L"Certificate context: ";
			errorMessage += GetLastErrorAsString(GetLastError());
			throw errorMessage;
		}

		DWORD dwData;

		// Get Subject name size.
		dwData = CertGetNameString(pCertContext, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, NULL, NULL, 0);
		if (dwData <= 1)
		{
			throw wstring(L"Certificate checking error: getting data size problem.");
		}

		// Allocate memory for subject name.
		szName = static_cast<LPWSTR>(::LocalAlloc(LPTR, dwData * sizeof(wchar_t)));
		if (!szName)
		{
			throw wstring(L"Certificate checking error: memory allocation problem.");
		}

		// Get subject name.
		if (CertGetNameString(pCertContext, CERT_NAME_SIMPLE_DISPLAY_TYPE, 0, NULL, szName, dwData) <= 1)
		{
			throw wstring(L"Cannot get certificate info.");
		}

		// check Subject name.
		wstring subjectName = szName;
		if (subjectName != subjectName2check)
		{
			throw wstring(L"Certificate checking error: the certificate is not matched.");
		}

		isOK = true;
	}
	catch (const wstring& s)
	{
		// display error message
		MessageBox(NULL, s.c_str(), L"Certificate checking", MB_OK);
	}
	catch (...)
	{
		// Unknown error
		wstring errorMessage = L"Unknown exception occurred. ";
		errorMessage += GetLastErrorAsString(GetLastError());
		MessageBox(NULL, errorMessage.c_str(), L"Certificate checking", MB_OK);
	}

	// Clean up.
	if (pSignerInfo != NULL) LocalFree(pSignerInfo);
	if (pCertContext != NULL) CertFreeCertificateContext(pCertContext);
	if (hStore != NULL) CertCloseStore(hStore, 0);
	if (hMsg != NULL) CryptMsgClose(hMsg);
	if (szName != NULL) LocalFree(szName);

	return isOK;
#endif
}

bool isAssoCommandExisting(LPCWSTR FullPathName)
{
#ifndef _WIN32
	// Linux port: would query the registry association for the file's
	// extension (AssocQueryString with ASSOCSTR_COMMAND) and check that the
	// command is not notepad++.exe itself. There is no association registry
	// on Linux; the Windows body returns false when the association query
	// fails, and "no association exists" is the honest answer here.
	(void)FullPathName;
	return false;
#else
	bool isAssoCmdExist = false;

	bool isFileExisting = doesFileExist(FullPathName);

	if (isFileExisting)
	{
		PWSTR ext = PathFindExtension(FullPathName);

		HRESULT hres;
		wchar_t buffer[MAX_PATH] = L"";
		DWORD bufferLen = MAX_PATH;

		// check if association exist
		hres = AssocQueryString(ASSOCF_VERIFY|ASSOCF_INIT_IGNOREUNKNOWN, ASSOCSTR_COMMAND, ext, NULL, buffer, &bufferLen);

		isAssoCmdExist = (hres == S_OK)                  // check if association exist and no error
			&& (wcsstr(buffer, L"notepad++.exe")) == NULL;   // check association with notepad++

	}
	return isAssoCmdExist;
#endif
}

bool deleteFileOrFolder(const wstring& f2delete)
{
#ifndef _WIN32
	// Linux port: would delete the file/folder through SHFileOperation with
	// FOF_ALLOWUNDO, i.e. move it to the Recycle Bin with no confirmation. A
	// permanent std::filesystem::remove_all() would change the semantics
	// (no undo) and report success where Windows would have used the trash,
	// so the deletion is not performed and "did not happen" (false) is
	// returned until a trash implementation exists.
	(void)f2delete;
	return false;
#else
	auto len = f2delete.length();
	auto actionFolder = std::make_unique<wchar_t[]>(len + 2);
	::wcscpy_s(actionFolder.get(), len + 2, f2delete.c_str());
	actionFolder[len] = 0;
	actionFolder[len + 1] = 0;

	SHFILEOPSTRUCT fileOpStruct{};
	fileOpStruct.hwnd = nullptr;
	fileOpStruct.pFrom = actionFolder.get();
	fileOpStruct.pTo = nullptr;
	fileOpStruct.wFunc = FO_DELETE;
	fileOpStruct.fFlags = FOF_NOCONFIRMATION | FOF_SILENT | FOF_ALLOWUNDO;
	fileOpStruct.fAnyOperationsAborted = false;
	fileOpStruct.hNameMappings = nullptr;
	fileOpStruct.lpszProgressTitle = nullptr;

	int res = SHFileOperation(&fileOpStruct);

	return (res == 0);
#endif
}

// Get a vector of full file paths in a given folder. File extension type filter should be *.*, *.xml, *.dll... according to the type of file you want to get.  
void getFilesInFolder(std::vector<wstring>& files, const wstring& extTypeFilter, const wstring& inFolder)
{
#ifndef _WIN32
	// Linux port: FindFirstFile/FindNextFile over "<inFolder>\\<extTypeFilter>"
	// becomes std::filesystem::directory_iterator plus the PathMatchSpec
	// subset matcher (pathMatchSpecPort) on the file name. The filter is
	// matched against the entry's file name, like the Windows mask does; the
	// full path is composed with the module's own pathAppend(), so the
	// composition is unchanged.
	std::error_code ec;
	for (const auto& entry : std::filesystem::directory_iterator(std::filesystem::path(inFolder), ec))
	{
		if (!entry.is_directory(ec))
		{
			const std::wstring entryName = entry.path().filename().wstring();
			if (pathMatchSpecPort(entryName.c_str(), extTypeFilter.c_str()))
			{
				wstring foundFullPath = inFolder;
				pathAppend(foundFullPath, entryName);
				files.push_back(foundFullPath);
			}
		}
	}
#else
	std::wstring filterPath = inFolder;
	pathAppend(filterPath, extTypeFilter);

	WIN32_FIND_DATA foundData;
	HANDLE hFindFile = ::FindFirstFile(filterPath.c_str(), &foundData);
	if (hFindFile != INVALID_HANDLE_VALUE)
	{
		do
		{
			if (!(foundData.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY))
			{
				wstring foundFullPath = inFolder;
				pathAppend(foundFullPath, foundData.cFileName);
				files.push_back(foundFullPath);
			}
		} while (::FindNextFile(hFindFile, &foundData));
		::FindClose(hFindFile);
	}
#endif
}

// remove any leading or trailing spaces from str
void trim(std::wstring& str)
{
	std::wstring::size_type pos = str.find_last_not_of(' ');

	if (pos != std::wstring::npos)
	{
		str.erase(pos + 1);
		pos = str.find_first_not_of(' ');
		if (pos != std::wstring::npos) str.erase(0, pos);
	}
	else str.erase(str.begin(), str.end());
}

int nbDigitsFromNbLines(size_t nbLines)
{
	int nbDigits = 0; // minimum number of digit should be 4
	if (nbLines < 10) nbDigits = 1;
	else if (nbLines < 100) nbDigits = 2;
	else if (nbLines < 1000) nbDigits = 3;
	else if (nbLines < 10000) nbDigits = 4;
	else if (nbLines < 100000) nbDigits = 5;
	else if (nbLines < 1000000) nbDigits = 6;
	else // rare case
	{
		nbDigits = 7;
		nbLines /= 10000000;

		while (nbLines)
		{
			nbLines /= 10;
			++nbDigits;
		}
	}
	return nbDigits;
}

namespace
{
	static constexpr wchar_t timeFmtEscapeChar = 0x1;
	static constexpr wchar_t middayFormat[] = L"tt";

	// Returns AM/PM string defined by the system locale for the specified time.
	// This string may be empty or customized.
	wstring getMiddayString(const wchar_t* localeName, const SYSTEMTIME& st)
	{
#ifndef _WIN32
		// Linux port: would ask the system locale for its AM/PM designators
		// (GetTimeFormatEx with the "tt" format). No locale data integration
		// exists yet; empty is the same answer the Windows body gives for a
		// locale without AM/PM designators (24-hour locales), and the shared
		// unescapeTimeFormat() then drops the 't' specifiers.
		(void)localeName;
		(void)st;
		return wstring();
#else
		std::wstring midday(MAX_PATH, L'\0');
		const int ret = ::GetTimeFormatEx(localeName, 0, &st, middayFormat, midday.data(), static_cast<int>(midday.size()));
		if (ret > 0)
			midday.resize(static_cast<size_t>(ret) - 1); // Remove the null-terminator.
		else
			midday.clear();
		return midday;
#endif
	}

	// Replaces conflicting time format specifiers by a special character.
	bool escapeTimeFormat(wstring& format)
	{
		bool modified = false;
		for (auto& ch : format)
		{
			if (ch == middayFormat[0])
			{
				ch = timeFmtEscapeChar;
				modified = true;
			}
		}
		return modified;
	}

	// Replaces special time format characters by actual AM/PM string.
	void unescapeTimeFormat(wstring& format, const wstring& midday)
	{
		if (midday.empty())
		{
			auto it = std::remove(format.begin(), format.end(), timeFmtEscapeChar);
			if (it != format.end())
				format.erase(it, format.end());
		}
		else
		{
			size_t i = 0;
			while ((i = format.find(timeFmtEscapeChar, i)) != wstring::npos)
			{
				if (i + 1 < format.size() && format[i + 1] == timeFmtEscapeChar)
				{
					// 'tt' => AM/PM
					format.erase(i, std::size(middayFormat) - 1);
					format.insert(i, midday);
				}
				else
				{
					// 't' => A/P
					format[i] = midday[0];
				}
			}
		}
	}
}

wstring getDateTimeStrFrom(const wstring& dateTimeFormat, const SYSTEMTIME& st)
{
#ifndef _WIN32
	// Linux port: the Windows body chains GetTimeFormatEx (h/m/s/t) and
	// GetDateFormatEx (d/y/g/M) over the same buffer. The tokens used by the
	// callers (yyyy, yy, M, MM, d, dd, H, HH, h, hh, m, mm, s, ss, t, tt) are
	// substituted directly here; unknown characters pass through unchanged.
	// Documented divergence: the output is not localized (no locale data
	// integration yet) and 'tt'/'t' collapse to nothing, like the Windows
	// body does for a 24-hour locale. The 't'-escaping helpers are shared.
	wstring newFormat = dateTimeFormat;
	const bool hasMiddayFormat = escapeTimeFormat(newFormat);
	(void)hasMiddayFormat;

	wstring result;
	result.reserve(newFormat.size());
	for (size_t i = 0; i < newFormat.size(); ++i)
	{
		const wchar_t ch = newFormat[i];
		const wchar_t next = (i + 1 < newFormat.size()) ? newFormat[i + 1] : L'\0';
		auto appendPadded = [&result](unsigned int value, size_t width)
		{
			const wstring digits = std::to_wstring(value);
			for (size_t p = digits.size(); p < width; ++p)
				result.push_back(L'0');
			result.append(digits);
		};

		switch (ch)
		{
			case L'y':
				if (newFormat.compare(i, 4, L"yyyy") == 0) { i += 3; appendPadded(st.wYear, 4); }
				else if (next == L'y') { ++i; appendPadded(st.wYear % 100, 2); }
				else appendPadded(st.wYear % 100, 2);
				break;
			case L'M':
				if (next == L'M') { ++i; appendPadded(st.wMonth, 2); }
				else appendPadded(st.wMonth, 1);
				break;
			case L'd':
				if (next == L'd') { ++i; appendPadded(st.wDay, 2); }
				else appendPadded(st.wDay, 1);
				break;
			case L'H':
				if (next == L'H') { ++i; appendPadded(st.wHour, 2); }
				else appendPadded(st.wHour, 1);
				break;
			case L'h':
			{
				const unsigned int h12 = (st.wHour % 12 == 0) ? 12 : st.wHour % 12;
				if (next == L'h') { ++i; appendPadded(h12, 2); }
				else appendPadded(h12, 1);
				break;
			}
			case L'm':
				if (next == L'm') { ++i; appendPadded(st.wMinute, 2); }
				else appendPadded(st.wMinute, 1);
				break;
			case L's':
				if (next == L's') { ++i; appendPadded(st.wSecond, 2); }
				else appendPadded(st.wSecond, 1);
				break;
			default:
				// The timeFmtEscapeChar (escaped 't') markers pass through and
				// are resolved below, exactly like in the Windows body.
				result.push_back(ch);
				break;
		}
	}

	// 4. Now format only the AM/PM string (empty here: no locale data yet).
	const wstring midday = getMiddayString(nullptr, st);
	unescapeTimeFormat(result, midday);
	return result;
#else
	const wchar_t* localeName = LOCALE_NAME_USER_DEFAULT;
	const DWORD flags = 0;

	static constexpr int bufferSize = MAX_PATH;
	wchar_t buffer[bufferSize] = {};
	int ret = 0;


	// 1. Escape 'tt' that means AM/PM or 't' that means A/P.
	// This is needed to avoid conflict with 'M' date format that stands for month.
	wstring newFormat = dateTimeFormat;
	const bool hasMiddayFormat = escapeTimeFormat(newFormat);

	// 2. Format the time (h/m/s/t/H).
	ret = GetTimeFormatEx(localeName, flags, &st, newFormat.c_str(), buffer, bufferSize);
	if (ret != 0)
	{
		// 3. Format the date (d/y/g/M). 
		// Now use the buffer as a format string to process the format specifiers not recognized by GetTimeFormatEx().
		ret = GetDateFormatEx(localeName, flags, &st, buffer, buffer, bufferSize, nullptr);
	}

	if (ret != 0)
	{
		if (hasMiddayFormat)
		{
			// 4. Now format only the AM/PM string.
			const wstring midday = getMiddayString(localeName, st);
			wstring result = buffer;
			unescapeTimeFormat(result, midday);
			return result;
		}
		return buffer;
	}

	return {};
#endif
}

// Don't forget to use DeleteObject(createdFont) before leaving the program
HFONT createFont(const wchar_t* fontName, int fontSize, bool isBold, HWND hDestParent)
{
#ifndef _WIN32
	// Linux port: would build a LOGFONT from the dialog font size stored in
	// NppParameters (getDlgFontSize), scale it with DPIManagerV2 for the
	// target window and create it with CreateFontIndirectW. None of the three
	// exist yet (no font subsystem, no DPI manager, no adopted Parameters);
	// the Windows body returns NULL when the font cannot be created, and so
	// does this branch.
	(void)fontName;
	(void)fontSize;
	(void)isBold;
	(void)hDestParent;
	return nullptr;
#else
	auto dlgFontSize = static_cast<WORD>(fontSize);
	if (dlgFontSize == 0)
	{
		dlgFontSize = NppParameters::getInstance().getDlgFontSize();
	}

	LOGFONT logFont{};
	const int fontSizeScaled = DPIManagerV2::scaleFontForFactor(dlgFontSize);
	logFont.lfHeight = DPIManagerV2::scaleFont(fontSizeScaled, hDestParent);
	if (isBold)
		logFont.lfWeight = FW_BOLD;

	::wcsncpy_s(logFont.lfFaceName, fontName, size_t{ LF_FACESIZE - 1 });

	return ::CreateFontIndirectW(&logFont);
#endif
}

bool removeReadOnlyFlagFromFileAttributes(const wchar_t* fileFullPath)
{
#ifndef _WIN32
	// Linux port: the FILE_ATTRIBUTE_READONLY flag is the owner/group/other
	// write permission in a POSIX filesystem. GetFileAttributes is a stat,
	// SetFileAttributes a chmod that adds the owner-write bit; on a failure
	// (missing file, or stat reports a directory) the Windows body returns
	// false, and so does this branch. Divergence: the Windows attribute is
	// file-global, here only the owner's write bit is restored.
	std::error_code ec;
	const std::filesystem::file_status status = std::filesystem::status(std::filesystem::path(fileFullPath), ec);
	if (ec || !std::filesystem::is_regular_file(status))
		return false;

	const std::filesystem::perms cur = status.permissions();
	if ((cur & std::filesystem::perms::owner_write) == std::filesystem::perms::none)
	{
		std::filesystem::permissions(std::filesystem::path(fileFullPath),
			std::filesystem::perms::owner_write, std::filesystem::perm_options::add, ec);
		if (ec)
			return false;
	}
	return true;
#else
	DWORD dwFileAttribs = ::GetFileAttributes(fileFullPath);

	if (dwFileAttribs == INVALID_FILE_ATTRIBUTES || (dwFileAttribs & FILE_ATTRIBUTE_DIRECTORY))
		return false;

	dwFileAttribs &= ~FILE_ATTRIBUTE_READONLY;
	return (::SetFileAttributes(fileFullPath, dwFileAttribs) != FALSE);
#endif
}
// return false when failed, otherwise true and then the isChangedToReadOnly output will be set
// accordingly to the changed file R/O-state
bool toggleReadOnlyFlagFromFileAttributes(const wchar_t* fileFullPath, bool& isChangedToReadOnly)
{
#ifndef _WIN32
	// Linux port: same FILE_ATTRIBUTE_READONLY <-> owner-write-bit mapping as
	// removeReadOnlyFlagFromFileAttributes() above, in both directions, with
	// the change reported through isChangedToReadOnly like the Windows body.
	// The UAC-elevated retry path below has no meaning on Linux (no UAC); a
	// chmod failure is reported as false.
	std::error_code ec;
	const std::filesystem::file_status status = std::filesystem::status(std::filesystem::path(fileFullPath), ec);
	if (ec || !std::filesystem::is_regular_file(status))
		return false;

	const std::filesystem::perms cur = status.permissions();
	const bool wasReadOnly = (cur & std::filesystem::perms::owner_write) == std::filesystem::perms::none;
	// owner_write is the bit that maps to/from FILE_ATTRIBUTE_READONLY; it is
	// added or removed, never a no-op replace.
	std::filesystem::permissions(std::filesystem::path(fileFullPath), std::filesystem::perms::owner_write,
		wasReadOnly ? std::filesystem::perm_options::add : std::filesystem::perm_options::remove, ec);
	if (ec)
		return false;

	isChangedToReadOnly = !wasReadOnly;
	return true;
#else
	DWORD dwFileAttribs = ::GetFileAttributes(fileFullPath);
	if (dwFileAttribs == INVALID_FILE_ATTRIBUTES || (dwFileAttribs & FILE_ATTRIBUTE_DIRECTORY))
		return false;

	if (dwFileAttribs & FILE_ATTRIBUTE_READONLY)
		dwFileAttribs &= ~FILE_ATTRIBUTE_READONLY;
	else
		dwFileAttribs |= FILE_ATTRIBUTE_READONLY;
	
	if (::SetFileAttributes(fileFullPath, dwFileAttribs))
	{
		isChangedToReadOnly = (dwFileAttribs & FILE_ATTRIBUTE_READONLY) != 0;
		return true;
	}
	else
	{
		if (::GetLastError() == ERROR_ACCESS_DENIED)
		{
			// try to set elevated
			// (notepad++.exe #UAC-SETFILEATTRIBUTES# attrib_flags_number_str dest_file_path)
			wstring strCmdLineParams = NPP_UAC_SETFILEATTRIBUTES_SIGN;
			strCmdLineParams += L" \"" + to_wstring(dwFileAttribs) + L"\" \"";
			strCmdLineParams += fileFullPath;
			strCmdLineParams += L"\"";
			DWORD dwNppUacOpError = invokeNppUacOp(strCmdLineParams);
			if (dwNppUacOpError == NO_ERROR)
			{
				isChangedToReadOnly = (dwFileAttribs & FILE_ATTRIBUTE_READONLY) != 0;
				return true;
			}
			else
			{
				::SetLastError(dwNppUacOpError); // set that as our current thread one for a possible reporting later
			}
		}
		return false;
	}
#endif
}

// "For file I/O, the "\\?\" prefix to a path string tells the Windows APIs to disable all string parsing
// and to send the string that follows it straight to the file system..."
// Ref: https://learn.microsoft.com/en-us/windows/win32/fileio/naming-a-file#win32-file-namespaces
bool isWin32NamespacePrefixedFileName(const wstring& fileName)
{
	// TODO:
	// ?! how to handle similar NT Object Manager path style prefix case \??\...
	// (the \??\ prefix instructs the NT Object Manager to search in the caller's local device directory for an alias...)

	// the following covers the \\?\... raw Win32-filenames or the \\?\UNC\... UNC equivalents
	// and also its *nix like forward slash equivalents
	return (fileName.starts_with(L"\\\\?\\") || fileName.starts_with(L"//?/"));
}

bool isWin32NamespacePrefixedFileName(const wchar_t* szFileName)
{
	const wstring fileName = szFileName;
	return isWin32NamespacePrefixedFileName(fileName);
}

bool isUnsupportedFileName(const wstring& fileName)
{
	bool isUnsupported = true;

	// until the Notepad++ (and its plugins) will not be prepared for filenames longer than the MAX_PATH,
	// we have to limit also the maximum supported length below
	if ((fileName.size() > 0) && (fileName.size() < MAX_PATH))
	{
		// possible raw filenames can contain space(s) or dot(s) at its end (e.g. "\\?\C:\file."), but the Notepad++ advanced
		// Open/SaveAs IFileOpenDialog/IFileSaveDialog COM-interface based dialogs currently do not handle this well
		// (but e.g. direct Notepad++ Ctrl+S works ok even with these filenames)
		// 
		// Exception for the standard filenames ending with the dot-char:
		// - when someone tries to open e.g. the 'C:\file.', we will accept that as this is the way how to work with filenames
		//   without an extension (some of the WINAPI calls used later trim that dot-char automatically ...)
		if (!(fileName.ends_with(L'.') && isWin32NamespacePrefixedFileName(fileName)) && !fileName.ends_with(L' '))
		{
			bool invalidASCIIChar = false;

			for (size_t pos = 0; pos < fileName.size(); ++pos)
			{
				wchar_t c = fileName.at(pos);
				if (c <= 31)
				{
					invalidASCIIChar = true;
				}
				else
				{
					// as this could be also a complete filename with path and there could be also a globbing used,
					// we tolerate here some other reserved Win32-filename chars: /, \, :, ?, *
					switch (c)
					{
						case '<':
						case '>':
						case '"':
						case '|':
							invalidASCIIChar = true;
							break;
					}
				}

				if (invalidASCIIChar)
					break;
			}

			if (!invalidASCIIChar)
			{
				// strip input string to a filename without a possible path and/or ending dot-char
				wstring fileNameOnly;
				if (fileName.ends_with(L'.'))
					fileNameOnly = fileName.substr(0, fileName.rfind(L"."));
				else
					fileNameOnly = fileName;

				size_t pos = fileNameOnly.find_last_of(L"\\");
				if (pos == std::string::npos)
					pos = fileNameOnly.find_last_of(L"/");
				if (pos != std::string::npos)
					fileNameOnly = fileNameOnly.substr(pos + 1);

				static constexpr size_t maxReservedNameSize = 4;
				if (fileNameOnly.length() > maxReservedNameSize)
					return false;

				// upperize because the std::find is case sensitive unlike the Windows OS filesystem
				static const auto& loc = std::locale::classic();
				std::transform(fileNameOnly.begin(), fileNameOnly.end(), fileNameOnly.begin(),
					[](auto ch) { return std::toupper(ch, loc); });

				const std::vector<std::wstring> reservedWin32NamespaceDeviceList {
				L"CON", L"PRN", L"AUX", L"NUL",
				L"COM1", L"COM2", L"COM3", L"COM4", L"COM5", L"COM6", L"COM7", L"COM8", L"COM9",
				L"LPT1", L"LPT2", L"LPT3", L"LPT4", L"LPT5", L"LPT6", L"LPT7", L"LPT8", L"LPT9"
				};

				// last check is for all the old reserved Windows OS filenames
				if (std::find(reservedWin32NamespaceDeviceList.begin(), reservedWin32NamespaceDeviceList.end(), fileNameOnly) == reservedWin32NamespaceDeviceList.end())
				{
					// ok, the current filename tested is not even on the blacklist
					isUnsupported = false;
				}
			}
		}
	}

	return isUnsupported;
}

bool isUnsupportedFileName(const wchar_t* szFileName)
{
	const std::wstring fileName = szFileName;
	return isUnsupportedFileName(fileName);
}

bool isUncPath(const std::wstring& path)
{
	// Linux port: _wcsnicmp() with the C locale (POSIX wcsncasecmp); the rest
	// of the function is pure string logic and shared.
	// Extended-length UNC: \\?\UNC\server\share\... or //?/UNC/server/share/...
	if (isWin32NamespacePrefixedFileName(path))
	{
		std::wstring rest = path.substr(4); // strip \\?\ or //?/
#ifndef _WIN32
		return (::wcsncasecmp(rest.c_str(), L"UNC\\", 4) == 0) || (::wcsncasecmp(rest.c_str(), L"UNC/", 4) == 0);
#else
		return (_wcsnicmp(rest.c_str(), L"UNC\\", 4) == 0) || (_wcsnicmp(rest.c_str(), L"UNC/", 4) == 0);
#endif
	}

	// Plain UNC: GetFullPathNameW (and CreateFileW/FindFirstFileW's internal normalization)
	// treats ANY pair of leading path separators - \\, //, \/, or /\ - as the start of a UNC path, not just matching pairs.
	// Match that behavior exactly rather than re-deriving it.
	auto isPathSep = [](wchar_t c) { return c == L'\\' || c == L'/'; };
	return path.size() >= 2 && isPathSep(path[0]) && isPathSep(path[1]);
}

bool isUncFileUrl(const std::wstring& url)
{
	// Linux port: the same case-insensitive comparisons through the C locale
	// (wcsncasecmp/wcscasecmp). The PathCreateFromUrlW sub-case is replaced by
	// the URL prefix strip: "file://" followed by a UNC-looking remainder
	// ("//host/share") is a UNC URL, anything else ("file:///C:/...") is a
	// local URL. Documented divergence: PathCreateFromUrlW also performs
	// percent-decoding, which is not reproduced here.
	// file://server/share/... -> leaks NTLM. file:///C:/... or file://localhost/... does not.
	// Scheme match must be case-insensitive
#ifndef _WIN32
	if (url.size() < 7 || ::wcsncasecmp(url.c_str(), L"file://", 7) != 0)
#else
	if (url.size() < 7 || _wcsnicmp(url.c_str(), L"file://", 7) != 0)
#endif
		return false;

	size_t hostStart = 7; // after "file://"

	// Use the first separator of EITHER kind: ShellExecuteW/URL resolution accept
	// backslashes here too (e.g. file://server\share\file.txt)
	size_t hostEnd = url.find_first_of(L"/\\", hostStart);
	std::wstring host = (hostEnd == std::wstring::npos) ? url.substr(hostStart) : url.substr(hostStart, hostEnd - hostStart);

	if (host.empty())
	{
		// it could be file:////host/sample.txt or file:///C:/sample.txt, which are both valid UNC paths.
#ifndef _WIN32
		// see the comment above: the converted path would be the URL without
		// the "file://" scheme, so isUncPath() decides on that.
		return isUncPath(url.substr(7));
#else
		if (url.length() <= MAX_PATH)
		{
			wchar_t path[MAX_PATH]{};
			DWORD pathLen = MAX_PATH;
			return SUCCEEDED(::PathCreateFromUrlW(url.c_str(), path, &pathLen, 0)) && isUncPath(path);
		}
		else // very long path
#endif
		{
#ifndef _WIN32
			if (::wcsncasecmp(url.c_str(), L"file:////", 9) != 0) // not a UNC path, just a very long local file path
#else
			if (_wcsnicmp(url.c_str(), L"file:////", 9) != 0) // not a UNC path, just a very long local file path
#endif
			{
				return false;
			}
			else
			{
				hostStart = 9; // after "file:////"
				size_t hostEnd = url.find_first_of(L"/\\", hostStart);
				host = (hostEnd == std::wstring::npos) ? url.substr(hostStart) : url.substr(hostStart, hostEnd - hostStart);
			}
		}
	}

	if (host == L".")
		return false;

#ifndef _WIN32
	if (::wcscasecmp(host.c_str(), L"localhost") == 0)
#else
	if (_wcsicmp(host.c_str(), L"localhost") == 0)
#endif
		return false;

	if (host == L"127.0.0.1" || host == L"::1" || host == L"[::1]")
		return false;

	// host like "C:" or "C|" (drive letter, sometimes seen w/o triple slash)
	if (host.size() == 2 && iswalpha(host[0]) && (host[1] == L':' || host[1] == L'|'))
		return false;

	return true;
}

Version::Version(const wstring& versionStr)
{
	try {
		auto ss = tokenizeString(versionStr, '.');

		if (ss.size() > 4)
		{
			std::wstring msg(L"\"");
			msg += versionStr;
			msg += L"\"";
			msg += L": Version parts are more than 4. The string to parse is not a valid version format. Let's make it default value in catch block.";
			throw msg;
		}

		int i = 0;
		std::vector<unsigned long*> v = { &_major, &_minor, &_patch, &_build };
		for (const auto& s : ss)
		{
			if (!isNumber(s))
			{
				std::wstring msg(L"\"");
				msg += versionStr;
				msg += L"\"";
				msg += L": One of version character is not number. The string to parse is not a valid version format. Let's make it default value in catch block.";
				throw msg;
			}
			*(v[i]) = std::stoi(s);

			++i;
		}
	}
#if !defined(NDEBUG) 
	catch (const std::wstring& s)
	{
		_major = 0;
		_minor = 0;
		_patch = 0;
		_build = 0;

		throw s;
	}
#endif
	catch (...)
	{
		_major = 0;
		_minor = 0;
		_patch = 0;
		_build = 0;
#if !defined(NDEBUG) 
		throw std::wstring(L"Unknown exception from \"Version::Version(const wstring& versionStr)\"");
#endif
	}
}


void Version::setVersionFrom(const wstring& filePath)
{
#ifndef _WIN32
	// Linux port: would read the VERSIONINFO resource of a PE file
	// (GetFileVersionInfoSize/GetFileVersionInfoW/VerQueryValueW). There is no
	// PE version-info parser on Linux; the version stays 0/0/0/0, which is
	// the "empty version" this class represents and what Windows callers see
	// when the file carries no version info at all.
	(void)filePath;
#else
	if (filePath.empty() || !doesFileExist(filePath.c_str()))
		return;

	DWORD uselessArg = 0; // this variable is for passing the ignored argument to the functions
	DWORD bufferSize = ::GetFileVersionInfoSize(filePath.c_str(), &uselessArg);

	if (bufferSize <= 0)
		return;

	auto buffer = std::make_unique<unsigned char[]>(bufferSize);
	::GetFileVersionInfoW(filePath.c_str(), 0, bufferSize, buffer.get());

	VS_FIXEDFILEINFO* lpFileInfo = nullptr;
	UINT cbFileInfo = 0;
	::VerQueryValueW(buffer.get(), L"\\", reinterpret_cast<LPVOID*>(&lpFileInfo), &cbFileInfo);
	if (cbFileInfo)
	{
		_major = (lpFileInfo->dwFileVersionMS & 0xFFFF0000) >> 16;
		_minor = lpFileInfo->dwFileVersionMS & 0x0000FFFF;
		_patch = (lpFileInfo->dwFileVersionLS & 0xFFFF0000) >> 16;
		_build = lpFileInfo->dwFileVersionLS & 0x0000FFFF;
	}
#endif
}

wstring Version::toString() const
{
	if (_build == 0 && _patch == 0 && _minor == 0 && _major == 0) // ""
	{
		return L"";
	}
	else if (_build == 0 && _patch == 0 && _minor == 0) // "major"
	{
		return std::to_wstring(_major);
	}
	else if (_build == 0 && _patch == 0) // "major.minor"
	{
		std::wstring v = std::to_wstring(_major);
		v += L".";
		v += std::to_wstring(_minor);
		return v;
	}
	else if (_build == 0) // "major.minor.patch"
	{
		std::wstring v = std::to_wstring(_major);
		v += L".";
		v += std::to_wstring(_minor);
		v += L".";
		v += std::to_wstring(_patch);
		return v;
	}

	// "major.minor.patch.build"
	std::wstring ver = std::to_wstring(_major);
	ver += L".";
	ver += std::to_wstring(_minor);
	ver += L".";
	ver += std::to_wstring(_patch);
	ver += L".";
	ver += std::to_wstring(_build);

	return ver;
}

int Version::compareTo(const Version& v2c) const
{
	if (_major > v2c._major)
		return 1;
	else if (_major < v2c._major)
		return -1;
	else // (_major == v2c._major)
	{
		if (_minor > v2c._minor)
			return 1;
		else if (_minor < v2c._minor)
			return -1;
		else // (_minor == v2c._minor)
		{
			if (_patch > v2c._patch)
				return 1;
			else if (_patch < v2c._patch)
				return -1;
			else // (_patch == v2c._patch)
			{
				if (_build > v2c._build)
					return 1;
				else if (_build < v2c._build)
					return -1;
				else // (_build == v2c._build)
				{
					return 0;
				}
			}
		}
	}
}

bool Version::isCompatibleTo(const Version& from, const Version& to) const
{
	// This method determines if Version object is in between "from" version and "to" version, it's useful for testing compatibility of application.
	// test in versions <from, to> example: 
	// 1. <0.0.0.0, 0.0.0.0>: both from to versions are empty, so it's 
	// 2. <6.9, 6.9>: plugin is compatible to only v6.9
	// 3. <4.2, 6.6.6>: from v4.2 (included) to v6.6.6 (included)
	// 4. <0.0.0.0, 8.2.1>: all version until v8.2.1 (included)
	// 5. <8.3, 0.0.0.0>: from v8.3 (included) to the latest version
	
	if (empty()) // if this version is empty, then no compatible to all version
		return false;

	if (from.empty() && to.empty()) // both versions "from" and "to" are empty: it's considered compatible, whatever this version is (match to 1)
	{
		return true;
	}

	if (from <= *this && to >= *this) // from_ver <= this_ver <= to_ver (match to 2, 3 and 4)
	{
		return true;
	}
		
	if (from <= *this && to.empty()) // from_ver <= this_ver (match to 5)
	{
		return true;
	}

	return false;
}

static constexpr DWORD DEFAULT_MILLISEC = 3000;

//----------------------------------------------------

#ifdef _WIN32
// Windows-only worker structures of the two *WithTimeout() functions below;
// they exist to run the query on a worker thread and kill it on timeout, and
// nothing portable needs them.
struct GetDiskFreeSpaceParamResult
{
	std::wstring _dirPath;
	ULARGE_INTEGER _freeBytesForUser {};
	BOOL _result = FALSE;
	bool _isTimeoutReached = true;

	explicit GetDiskFreeSpaceParamResult(const std::wstring& dirPath) noexcept : _dirPath(dirPath) {}
};

static DWORD WINAPI getDiskFreeSpaceExWorker(void* data)
{
	GetDiskFreeSpaceParamResult* inAndOut = static_cast<GetDiskFreeSpaceParamResult*>(data);
	inAndOut->_result = ::GetDiskFreeSpaceExW(inAndOut->_dirPath.c_str(), &(inAndOut->_freeBytesForUser), nullptr, nullptr);
	inAndOut->_isTimeoutReached = false;
	return ERROR_SUCCESS;
}
#endif // _WIN32

BOOL getDiskFreeSpaceWithTimeout(const wchar_t* dirPath, ULARGE_INTEGER* freeBytesForUser, DWORD milliSec2wait, bool* isTimeoutReached)
{
#ifndef _WIN32
	// Linux port: GetDiskFreeSpaceExW is statvfs in disguise;
	// std::filesystem::space() reports the bytes available to the user, which
	// is what the caller checks. Documented divergence: the Windows body runs
	// the query on a worker thread and abandons it after the timeout so that a
	// hanging network share cannot block the caller; the portable call runs
	// synchronously and always reports "not timed out" because it completed.
	(void)milliSec2wait;
	std::error_code ec;
	const std::filesystem::space_info info = std::filesystem::space(std::filesystem::path(dirPath), ec);
	if (ec)
		return FALSE;

	const unsigned long long available = static_cast<unsigned long long>(info.available);
	freeBytesForUser->LowPart = static_cast<DWORD>(available & 0xFFFFFFFFu);
	freeBytesForUser->HighPart = static_cast<DWORD>(available >> 32);
	if (isTimeoutReached != nullptr)
		*isTimeoutReached = false;
	return TRUE;
#else
	GetDiskFreeSpaceParamResult data(dirPath);

	HANDLE hThread = ::CreateThread(NULL, 0, getDiskFreeSpaceExWorker, &data, 0, NULL);
	if (!hThread)
	{
		return FALSE;
	}

	// wait for our worker thread to complete or terminate it when the required timeout has elapsed
	DWORD dwWaitStatus = ::WaitForSingleObject(hThread, milliSec2wait == 0 ? DEFAULT_MILLISEC : milliSec2wait);
	switch (dwWaitStatus)
	{
		case WAIT_OBJECT_0: // Ok, the state of our worker thread is signaled, so it finished itself in the timeout given		
			// - nothing else to do here, except the thread handle closing later
			break;

		case WAIT_TIMEOUT: // the timeout interval elapsed, but the worker's state is still non-signaled
		default: // any other dwWaitStatus is a BAD one here
			// WAIT_FAILED or WAIT_ABANDONED
			::TerminateThread(hThread, dwWaitStatus);
			break;
	}
	CloseHandle(hThread);

	*freeBytesForUser = data._freeBytesForUser;

	if (isTimeoutReached != nullptr)
		*isTimeoutReached = data._isTimeoutReached;

	return data._result;
#endif
}

bool isEnoughFreeDiskSpace(const wchar_t* dirPath, const ULARGE_INTEGER minBytesRequested, bool withTimeoutIO)
{
#ifndef _WIN32
	// Linux port: same query as above (directly, or through the timeout
	// wrapper). The seam's ULARGE_INTEGER carries the 64-bit value as
	// LowPart/HighPart (there is no QuadPart member), so the comparison is
	// made on the reconstructed value.
	const auto toU64 = [](const ULARGE_INTEGER& v) -> unsigned long long
	{
		return (static_cast<unsigned long long>(v.HighPart) << 32) | v.LowPart;
	};

	ULARGE_INTEGER freeBytesForUser{};
	if (withTimeoutIO)
	{
		if (!getDiskFreeSpaceWithTimeout(dirPath, &freeBytesForUser))
			return false; // cannot determine, rather return false here
	}
	else
	{
		std::error_code ec;
		const std::filesystem::space_info info = std::filesystem::space(std::filesystem::path(dirPath), ec);
		if (ec)
			return false; // cannot determine, rather return false here
		const unsigned long long available = static_cast<unsigned long long>(info.available);
		freeBytesForUser.LowPart = static_cast<DWORD>(available & 0xFFFFFFFFu);
		freeBytesForUser.HighPart = static_cast<DWORD>(available >> 32);
	}

	// beware that if a file already exists on disk and the checking here is for a "Save" but not for a "SaveAsDifferentFile" op,
	// the file current size on disk should also be taken into account (subtracted from) for the overall minBytesRequested param
	// since the file itself will be overwritten
	if (toU64(freeBytesForUser) < toU64(minBytesRequested))
		return false; // not enough
	else
		return true; // ok, enough
#else
	ULARGE_INTEGER freeBytesForUser{};
	if (withTimeoutIO)
	{
		if (!getDiskFreeSpaceWithTimeout(dirPath, &freeBytesForUser))
			return false; // cannot determine, rather return false here
	}
	else
	{
		if (!::GetDiskFreeSpaceExW(dirPath, &freeBytesForUser, nullptr, nullptr))
			return false; // cannot determine, rather return false here
	}

	// beware that if a file already exists on disk and the checking here is for a "Save" but not for a "SaveAsDifferentFile" op,
	// the file current size on disk should also be taken into account (subtracted from) for the overall minBytesRequested param
	// since the file itself will be overwritten
	if (freeBytesForUser.QuadPart < minBytesRequested.QuadPart)
		return false; // not enough
	else
		return true; // ok, enough
#endif
}



//----------------------------------------------------

#ifdef _WIN32
struct GetAttrExParamResult
{
	wstring _filePath;
	WIN32_FILE_ATTRIBUTE_DATA _attributes{};
	BOOL _result = FALSE;
	DWORD _error = NO_ERROR;
	bool _isTimeoutReached = true;

	explicit GetAttrExParamResult(const std::wstring& filePath) noexcept : _filePath(filePath) {
		_attributes.dwFileAttributes = INVALID_FILE_ATTRIBUTES;
	}
};

static DWORD WINAPI getFileAttributesExWorker(void* data)
{
	GetAttrExParamResult* inAndOut = static_cast<GetAttrExParamResult*>(data);
	::SetLastError(NO_ERROR);
	inAndOut->_result = ::GetFileAttributesExW(inAndOut->_filePath.c_str(), GetFileExInfoStandard, &(inAndOut->_attributes));
	if (!(inAndOut->_result))
		inAndOut->_error = ::GetLastError();
	inAndOut->_isTimeoutReached = false;
	return ERROR_SUCCESS;
}
#endif // _WIN32

BOOL getFileAttributesExWithTimeout(const wchar_t* filePath, WIN32_FILE_ATTRIBUTE_DATA* fileAttr,
	DWORD milliSec2wait, bool* isTimeoutReached, DWORD* pdwWin32ApiError)
{
#ifndef _WIN32
	// Linux port: GetFileAttributesExW is stat() in disguise. The attribute
	// bits map to the POSIX mode (directory / owner-write-bit for READONLY,
	// otherwise NORMAL), the size and the times come from the same stat;
	// the creation time does not exist on a POSIX filesystem and is left
	// zeroed (no data is invented). Documented divergence: like
	// getDiskFreeSpaceWithTimeout() above, the call is synchronous and the
	// timeout parameter is not effective; the error code is the POSIX errno
	// mapped to its usual Win32 counterpart (access denied / not found),
	// which is what callers compare against.
	(void)milliSec2wait;

	struct ::stat st{};
	if (::stat(std::filesystem::path(filePath).c_str(), &st) != 0)
	{
		fileAttr->dwFileAttributes = INVALID_FILE_ATTRIBUTES_VALUE;
		if (pdwWin32ApiError != nullptr)
			*pdwWin32ApiError = (errno == EACCES) ? ERROR_ACCESS_DENIED_VALUE : ERROR_FILE_NOT_FOUND_VALUE;
		if (isTimeoutReached != nullptr)
			*isTimeoutReached = false;
		return FALSE;
	}

	auto fileTimeFromTimespec = [](const struct ::timespec& ts) -> FILETIME
	{
		// 100-nanosecond intervals between 1601-01-01 and 1970-01-01.
		static constexpr unsigned long long epochDiff = 116444736000000000ULL;
		const unsigned long long t = epochDiff
			+ static_cast<unsigned long long>(ts.tv_sec) * 10000000ULL
			+ static_cast<unsigned long long>(ts.tv_nsec) / 100ULL;
		FILETIME ft{};
		ft.dwLowDateTime = static_cast<DWORD>(t & 0xFFFFFFFFu);
		ft.dwHighDateTime = static_cast<DWORD>(t >> 32);
		return ft;
	};

	fileAttr->dwFileAttributes = S_ISDIR(st.st_mode)
		? FILE_ATTRIBUTE_DIRECTORY_VALUE
		: FILE_ATTRIBUTE_NORMAL_VALUE;
	if (!S_ISDIR(st.st_mode) && !(st.st_mode & S_IWUSR))
		fileAttr->dwFileAttributes |= FILE_ATTRIBUTE_READONLY_VALUE;

	fileAttr->ftCreationTime.dwLowDateTime = 0; // no creation time on POSIX
	fileAttr->ftCreationTime.dwHighDateTime = 0;
	fileAttr->ftLastAccessTime = fileTimeFromTimespec(st.st_atim);
	fileAttr->ftLastWriteTime = fileTimeFromTimespec(st.st_mtim);
	fileAttr->nFileSizeHigh = static_cast<DWORD>(static_cast<unsigned long long>(st.st_size) >> 32);
	fileAttr->nFileSizeLow = static_cast<DWORD>(static_cast<unsigned long long>(st.st_size) & 0xFFFFFFFFu);

	if (isTimeoutReached != nullptr)
		*isTimeoutReached = false;
	if (pdwWin32ApiError != nullptr)
		*pdwWin32ApiError = ERROR_SUCCESS_VALUE;
	return TRUE;
#else
	GetAttrExParamResult data(filePath);

	HANDLE hThread = ::CreateThread(NULL, 0, getFileAttributesExWorker, &data, 0, NULL);
	if (!hThread)
	{
		return FALSE;
	}

	// wait for our worker thread to complete or terminate it when the required timeout has elapsed
	DWORD dwWaitStatus = ::WaitForSingleObject(hThread, milliSec2wait == 0 ? DEFAULT_MILLISEC : milliSec2wait);
	switch (dwWaitStatus)
	{
		case WAIT_OBJECT_0: // Ok, the state of our worker thread is signaled, so it finished itself in the timeout given		
			// - nothing else to do here, except the thread handle closing later
			break;

		case WAIT_TIMEOUT: // the timeout interval elapsed, but the worker's state is still non-signaled
		default: // any other dwWaitStatus is a BAD one here
			// WAIT_FAILED or WAIT_ABANDONED
			::TerminateThread(hThread, dwWaitStatus);
			break;
	}
	::CloseHandle(hThread);

	*fileAttr = data._attributes;

	if (isTimeoutReached != nullptr)
		*isTimeoutReached = data._isTimeoutReached;

	if (pdwWin32ApiError != nullptr)
		*pdwWin32ApiError = data._error;

	return data._result;
#endif
}

bool doesFileExist(const wchar_t* filePath, DWORD milliSec2wait, bool* isTimeoutReached)
{
#ifndef _WIN32
	// Linux port: same query through the portable getFileAttributesExWithTimeout()
	// above; the SDK constants appear here with their values (see the portable
	// constants block at the top of this file).
	WIN32_FILE_ATTRIBUTE_DATA attributes{};
	attributes.dwFileAttributes = INVALID_FILE_ATTRIBUTES_VALUE;
	getFileAttributesExWithTimeout(filePath, &attributes, milliSec2wait, isTimeoutReached);
	return (attributes.dwFileAttributes != INVALID_FILE_ATTRIBUTES_VALUE && !(attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY_VALUE));
#else
	WIN32_FILE_ATTRIBUTE_DATA attributes{};
	attributes.dwFileAttributes = INVALID_FILE_ATTRIBUTES;
	getFileAttributesExWithTimeout(filePath, &attributes, milliSec2wait, isTimeoutReached);
	return (attributes.dwFileAttributes != INVALID_FILE_ATTRIBUTES && !(attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY));
#endif
}

bool doesDirectoryExist(const wchar_t* dirPath, DWORD milliSec2wait, bool* isTimeoutReached)
{
#ifndef _WIN32
	// Linux port: same query through the portable getFileAttributesExWithTimeout().
	WIN32_FILE_ATTRIBUTE_DATA attributes{};
	attributes.dwFileAttributes = INVALID_FILE_ATTRIBUTES_VALUE;
	getFileAttributesExWithTimeout(dirPath, &attributes, milliSec2wait, isTimeoutReached);
	return (attributes.dwFileAttributes != INVALID_FILE_ATTRIBUTES_VALUE && (attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY_VALUE));
#else
	WIN32_FILE_ATTRIBUTE_DATA attributes{};
	attributes.dwFileAttributes = INVALID_FILE_ATTRIBUTES;
	getFileAttributesExWithTimeout(dirPath, &attributes, milliSec2wait, isTimeoutReached);
	return (attributes.dwFileAttributes != INVALID_FILE_ATTRIBUTES && (attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY));
#endif
}

bool doesPathExist(const wchar_t* path, DWORD milliSec2wait, bool* isTimeoutReached)
{
#ifndef _WIN32
	// Linux port: same query through the portable getFileAttributesExWithTimeout().
	WIN32_FILE_ATTRIBUTE_DATA attributes{};
	attributes.dwFileAttributes = INVALID_FILE_ATTRIBUTES_VALUE;
	getFileAttributesExWithTimeout(path, &attributes, milliSec2wait, isTimeoutReached);
	return (attributes.dwFileAttributes != INVALID_FILE_ATTRIBUTES_VALUE);
#else
	WIN32_FILE_ATTRIBUTE_DATA attributes{};
	attributes.dwFileAttributes = INVALID_FILE_ATTRIBUTES;
	getFileAttributesExWithTimeout(path, &attributes, milliSec2wait, isTimeoutReached);
	return (attributes.dwFileAttributes != INVALID_FILE_ATTRIBUTES);
#endif
}

#if defined(__GNUC__) && __GNUC__ > 8
#define WINAPI_LAMBDA_RETURN(return_t) -> return_t WINAPI
#elif defined(__GNUC__)
#define WINAPI_LAMBDA_RETURN(return_t) WINAPI -> return_t
#else
#define WINAPI_LAMBDA_RETURN(return_t) -> return_t
#endif

// check if the window rectangle intersects with any currently active monitor's working area
// (this func handles also possible extended monitors mode aka the MS Virtual Screen)
bool isWindowVisibleOnAnyMonitor(const RECT& rectWndIn)
{
#ifndef _WIN32
	// Linux port: would check the rectangle against the virtual screen and
	// against every monitor (GetSystemMetrics/IntersectRect/
	// EnumDisplayMonitors). No display-server integration exists yet, so
	// visibility cannot be confirmed; false is the honest "not confirmed
	// visible" answer (the Windows body also returns false when the window
	// lies outside every monitor).
	(void)rectWndIn;
	return false;
#else
	struct Param4InOut
	{
		const RECT& rectWndIn;
		bool isWndVisibleOut = false;
	};

	// callback func to check for intersection with each existing monitor
	auto callback = []([[maybe_unused]] HMONITOR hMon, [[maybe_unused]] HDC hdc, LPRECT lprcMon, LPARAM lpInOut) WINAPI_LAMBDA_RETURN(BOOL)
	{
		Param4InOut* paramInOut = reinterpret_cast<Param4InOut*>(lpInOut);
		RECT rectIntersection{};
		if (::IntersectRect(&rectIntersection, &(paramInOut->rectWndIn), lprcMon))
		{
			paramInOut->isWndVisibleOut = true; // the window is at least partially visible on this monitor
			return FALSE; // ok, stop the enumeration
		}
		return TRUE; // continue enumeration as no intersection yet
	};

	// get scaled Virtual Screen size (scaled coordinates are saved by the Notepad++ into config.xml)
	// - for unscaled, one has to 1st set the SetThreadDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2) & then use GetSystemMetricsForDpi with 96
	// - for getting the VS RECT, we cannot use here the SystemParametersInfo with SPI_GETWORKAREA!
	//   (while the SPI_SETWORKAREA is working with the VS coordinates the SPI_GETWORKAREA not...)
	RECT rectVirtualScreen{ ::GetSystemMetrics(SM_XVIRTUALSCREEN), ::GetSystemMetrics(SM_YVIRTUALSCREEN),
		::GetSystemMetrics(SM_CXVIRTUALSCREEN), ::GetSystemMetrics(SM_CYVIRTUALSCREEN) }; 

	// 1) Before checking for intersections with individual monitors, we verify if the window's rectangle
	//    is within the MS Virtual Screen area. If it is outside, this func exits with false early,
	//    as the window in question cannot be visible on any individual monitor present.
	RECT rectIntersection{};
	if (!::IntersectRect(&rectIntersection, &rectWndIn, &rectVirtualScreen))
	{
		// the window in question is completely outside the overall Virtual Screen bounds
		return false;
	}

	// 2) Using the EnumDisplayMonitors WINAPI to check each present monitor's visible area, we ensure that we are only looking
	//    at monitors that are part of the Virtual Screen but not at Virtual Space coordinates where is NOT a monitor present.
	Param4InOut param4InOut{ rectWndIn, false };
	::EnumDisplayMonitors(NULL, &rectVirtualScreen, callback, reinterpret_cast<LPARAM>(&param4InOut));
	return param4InOut.isWndVisibleOut;
#endif
}

#if defined(_MSC_VER)
#pragma warning(disable:4996) // 'GetVersionExW': was declared deprecated
#endif

bool isCoreWindows()
{
#ifndef _WIN32
	// Linux port: asks whether the OS is a Windows Server "Core" install
	// (GetVersionEx/GetProductInfo plus the registry). The question has no
	// meaning on Linux; the Windows body answers false for any non-Core
	// Windows, which is the only answer that exists here.
	return false;
#else
	bool isCoreWindows = false;

	// older Windows (Windows Server 2008 R2-) check 1st
	OSVERSIONINFOEXW osviex{};
	osviex.dwOSVersionInfoSize = sizeof(OSVERSIONINFOEXW);
	if (::GetVersionEx(reinterpret_cast<LPOSVERSIONINFOW>(&osviex)))
	{
		DWORD dwReturnedProductType = 0;
		if (::GetProductInfo(osviex.dwMajorVersion, osviex.dwMinorVersion, osviex.wServicePackMajor, osviex.wServicePackMinor, &dwReturnedProductType))
		{
			switch (dwReturnedProductType)
			{
				case PRODUCT_STANDARD_SERVER_CORE:
				case PRODUCT_STANDARD_A_SERVER_CORE:
				case PRODUCT_STANDARD_SERVER_CORE_V:
				case PRODUCT_STANDARD_SERVER_SOLUTIONS_CORE:
				case PRODUCT_SMALLBUSINESS_SERVER_PREMIUM_CORE:
				case PRODUCT_ENTERPRISE_SERVER_CORE:
				case PRODUCT_ENTERPRISE_SERVER_CORE_V:
				case PRODUCT_DATACENTER_SERVER_CORE:
				case PRODUCT_DATACENTER_A_SERVER_CORE:
				case PRODUCT_DATACENTER_SERVER_CORE_V:
				case PRODUCT_STORAGE_STANDARD_SERVER_CORE:
				case PRODUCT_STORAGE_WORKGROUP_SERVER_CORE:
				case PRODUCT_STORAGE_ENTERPRISE_SERVER_CORE:
				case PRODUCT_STORAGE_EXPRESS_SERVER_CORE:
				case PRODUCT_WEB_SERVER_CORE:
					isCoreWindows = true;
			}
		}
	}

	if (!isCoreWindows)
	{
		// in Core Server 2012+, the recommended way to determine is via the Registry
		HKEY hKey = nullptr;
		if (::RegOpenKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion",
			0, KEY_READ, &hKey) == ERROR_SUCCESS)
		{
			static constexpr size_t bufLen = 127;
			wchar_t wszBuf[bufLen + 1]{}; // +1 ... to be always NULL-terminated string
			DWORD dataSize = sizeof(wchar_t) * bufLen;
			if (::RegQueryValueExW(hKey, L"InstallationType", nullptr, nullptr, reinterpret_cast<LPBYTE>(&wszBuf), &dataSize) == ERROR_SUCCESS)
			{
				if (lstrcmpiW(wszBuf, L"Server Core") == 0)
					isCoreWindows = true;
			}
			::RegCloseKey(hKey);
			hKey = nullptr;
		}
	}

	return isCoreWindows;
#endif
}

bool ControlInfoTip::init(HINSTANCE hInst, HWND ctrl2attached, HWND ctrl2attachedParent, const wstring& tipStr, bool isRTL, unsigned int remainTimeMillisecond /* = 0 */, int maxWidth /* = 200 */)
{
#ifndef _WIN32
	// Linux port: would create the tooltip window, attach it to the control
	// (TTM_ADDTOOL, TTM_TRACK) and arm the hide timer. No tooltip widget
	// exists yet; false is the Windows body's answer when creation fails.
	(void)hInst;
	(void)ctrl2attached;
	(void)ctrl2attachedParent;
	(void)tipStr;
	(void)isRTL;
	(void)remainTimeMillisecond;
	(void)maxWidth;
	return false;
#else
	_hWndInfoTip = CreateWindowEx(isRTL ? WS_EX_LAYOUTRTL : 0, TOOLTIPS_CLASS, NULL,
		WS_POPUP | TTS_ALWAYSTIP | TTS_BALLOON,
		CW_USEDEFAULT, CW_USEDEFAULT,
		CW_USEDEFAULT, CW_USEDEFAULT,
		ctrl2attachedParent, NULL,
		hInst, NULL);

	if (!_hWndInfoTip)
		return false;

	_toolInfo.cbSize = sizeof(_toolInfo);
	_toolInfo.hwnd = ctrl2attachedParent;
	_toolInfo.uFlags = TTF_IDISHWND | TTF_TRACK;
	_toolInfo.uId = reinterpret_cast<UINT_PTR>(ctrl2attached);
	_toolInfo.lpszText = const_cast<PWSTR>(tipStr.data());

	if (::SendMessage(_hWndInfoTip, TTM_ADDTOOL, 0, reinterpret_cast<LPARAM>(&_toolInfo)) == FALSE)
	{
		::DestroyWindow(_hWndInfoTip);
		_hWndInfoTip = nullptr;
		return false;
	}

	SendMessage(_hWndInfoTip, TTM_SETMAXTIPWIDTH, 0, maxWidth);
	SendMessage(_hWndInfoTip, TTM_ACTIVATE, TRUE, 0);

	if (remainTimeMillisecond)
		SetTimer(ctrl2attachedParent, IDT_HIDE_TOOLTIP, remainTimeMillisecond, NULL);

	return true;
#endif
}

void ControlInfoTip::show(showPosition pos) const
{
#ifndef _WIN32
	// Linux port: would move and show the tracked tooltip window; no tooltip
	// was ever created (see init() above), and the guard below is the same
	// one the Windows body applies first.
	(void)pos;
	if (!isValid())	return;
#else
	if (!isValid())	return;

	RECT rcComboBox;
	GetWindowRect(reinterpret_cast<HWND>(_toolInfo.uId), &rcComboBox);

	int xPos = 0;

	if (pos == beginning)
		xPos = rcComboBox.left + 15;
	else if (pos == middle)
		xPos = rcComboBox.left + (rcComboBox.right - rcComboBox.left) / 2;
	else // (pos == end)
		xPos = rcComboBox.left + (rcComboBox.right - rcComboBox.left) - 15;

	int yPos = rcComboBox.top + 25;

	SendMessage(_hWndInfoTip, TTM_TRACKPOSITION, 0, MAKELPARAM(xPos, yPos));
	::SendMessage(_hWndInfoTip, TTM_TRACKACTIVATE, TRUE, reinterpret_cast<LPARAM>(&_toolInfo));
#endif
}

void ControlInfoTip::hide()
{
	if (_hWndInfoTip)
	{
#ifndef _WIN32
		// Linux port: no tooltip window exists (see init() above); the handle
		// stays null and the destructor's hide() call keeps working.
		_hWndInfoTip = nullptr;
#else
		::SendMessage(_hWndInfoTip, TTM_TRACKACTIVATE, FALSE, reinterpret_cast<LPARAM>(&_toolInfo));
		DestroyWindow(_hWndInfoTip);
		_hWndInfoTip = nullptr;
#endif
	}
}

#if defined(_MSC_VER)
#pragma warning(default:4996)
#endif

DWORD invokeNppUacOp(const std::wstring& strCmdLineParams)
{
	if ((strCmdLineParams.length() == 0) || (strCmdLineParams.length() > (UINT16_MAX / sizeof(WCHAR))))
	{
		// no cmdline or it exceeds the current max WinOS 32767 WCHARs
#ifndef _WIN32
		return ERROR_INVALID_PARAMETER_VALUE;
#else
		return ERROR_INVALID_PARAMETER;
#endif
	}

#ifndef _WIN32
	// Linux port: would re-launch Notepad++ itself through the UAC prompt
	// (ShellExecuteExW with the "runas" verb), wait for it and report its
	// exit code. There is no UAC on Linux, so the elevation was not
	// performed; ERROR_CANCELLED is the value Windows reports when the
	// elevation prompt is declined and no operation took place.
	(void)strCmdLineParams;
	return ERROR_CANCELLED_VALUE;
#else
	wchar_t wszNppFullPath[MAX_PATH]{};
	::SetLastError(NO_ERROR);
	if (!::GetModuleFileName(NULL, wszNppFullPath, MAX_PATH) || (::GetLastError() == ERROR_INSUFFICIENT_BUFFER))
	{
		return ::GetLastError();
	}

	SHELLEXECUTEINFOW sei{};
	sei.cbSize = sizeof(SHELLEXECUTEINFOW);
	sei.lpVerb = L"runas"; // UAC prompt
	sei.nShow = SW_SHOWNORMAL;
	sei.fMask = SEE_MASK_NOCLOSEPROCESS; // sei.hProcess member receives the launched process handle
	sei.lpFile = wszNppFullPath;
	sei.lpParameters = strCmdLineParams.c_str();
	if (!::ShellExecuteExW(&sei))
		return ::GetLastError();

	// wait for the elevated Notepad++ process to finish
	DWORD dwError = NO_ERROR;
	if (sei.hProcess) // beware - do not check here for the INVALID_HANDLE_VALUE (valid GetCurrentProcess() pseudohandle)
	{
		::WaitForSingleObject(sei.hProcess, INFINITE);
		::GetExitCodeProcess(sei.hProcess, &dwError);
		::CloseHandle(sei.hProcess);
	}

	return dwError;
#endif
}

bool fileTimeToYMD(const FILETIME& ft, int& yyyymmdd)
{
#ifndef _WIN32
	// Linux port: FILETIME is 100-nanosecond intervals since 1601-01-01;
	// converted to a POSIX time and formatted with the local timezone, which
	// is what SystemTimeToTzSpecificLocalTime does on Windows.
	static constexpr unsigned long long epochDiff = 116444736000000000ULL; // 1601 -> 1970, in 100ns units
	const unsigned long long t100ns = (static_cast<unsigned long long>(ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
	if (t100ns < epochDiff)
		return false; // before 1970: not representable as a POSIX time
	const ::time_t seconds = static_cast<::time_t>((t100ns - epochDiff) / 10000000ULL);
	::tm tmLocal{};
	if (!localtime_r(&seconds, &tmLocal))
		return false;

	yyyymmdd = ((tmLocal.tm_year + 1900) * 10000) + ((tmLocal.tm_mon + 1) * 100) + tmLocal.tm_mday;
	return true;
#else
	SYSTEMTIME stUtc;
	SYSTEMTIME stLocal;

	if (!FileTimeToSystemTime(&ft, &stUtc))
		return false;

	if (!SystemTimeToTzSpecificLocalTime(NULL, &stUtc, &stLocal))
		return false;

	yyyymmdd = (stLocal.wYear * 10000) + (stLocal.wMonth * 100) + stLocal.wDay;

	return true;
#endif
}

void expandEnv(wstring& path2Expand)
{
#ifndef _WIN32
	// Linux port: ExpandEnvironmentStringsW replaces %VAR% references with
	// the values of the process environment (leaving an unknown reference
	// as-is, which is the Windows behaviour). Notepad++ configuration
	// carries %VAR% references even when the paths themselves are native.
	wstring expanded;
	size_t i = 0;
	while (i < path2Expand.size())
	{
		const size_t start = path2Expand.find(L'%', i);
		if (start == wstring::npos)
			break; // no more references; the rest is literal
		const size_t end = path2Expand.find(L'%', start + 1);
		if (end == wstring::npos)
			break; // an unmatched '%' stays literal

		expanded.append(path2Expand, i, start - i);
		const wstring varName = path2Expand.substr(start + 1, end - start - 1);
		if (varName.empty() || varName.find(L'%') != wstring::npos)
		{
			// not a %VAR% reference after all; keep it verbatim
			expanded.append(path2Expand, start, end - start + 1);
		}
		else
		{
			const std::string narrowName(varName.begin(), varName.end()); // env names are ASCII
			const char* value = ::getenv(narrowName.c_str());
			if (value)
				expanded.append(string2wstring(value));
			else
				expanded.append(path2Expand, start, end - start + 1); // unknown reference stays as-is
		}
		i = end + 1;
	}
	expanded.append(path2Expand, i, path2Expand.size() - i);
	path2Expand = std::move(expanded);
#else
	wchar_t buffer[MAX_PATH] = { '\0' };
	// This returns the resulting string length or 0 in case of error.
	DWORD ret = ::ExpandEnvironmentStringsW(path2Expand.c_str(), buffer, static_cast<DWORD>(std::size(buffer)));
	if (ret != 0)
	{
		if (ret == static_cast<DWORD>(lstrlen(buffer) + 1))
		{
			path2Expand = buffer;
		}
		else
		{
			// Buffer was too small, try with a bigger buffer of the required size.
			std::vector<wchar_t> buffer2(ret, 0);
			ret = ::ExpandEnvironmentStringsW(path2Expand.c_str(), buffer2.data(), static_cast<DWORD>(buffer2.size()));
			assert(ret == static_cast<DWORD>(lstrlen(buffer2.data()) + 1));
			path2Expand = buffer2.data();
		}
	}
#endif
}

HRESULT openInExplorerAndSelect(const wchar_t* path)
{
#ifndef _WIN32
	// Linux port: the existence check below is real (doesPathExist is
	// portable); the reveal itself would go through SHParseDisplayName and
	// SHOpenFolderAndSelectItems after initializing COM. No shell
	// integration exists yet, so after a confirmed-existing path the answer
	// is E_FAIL -- the Windows body's answer when the shell call fails.
	if (!doesPathExist(path))
		return E_FAIL_VALUE; // the Windows HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND)

	ScopedCOMInit com;
	(void)com;
	return E_FAIL_VALUE;
#else
	if (!doesPathExist(path))
		return HRESULT_FROM_WIN32(ERROR_FILE_NOT_FOUND);

	ScopedCOMInit com;
	if (!com.isInitialized())
		return E_FAIL;

	ITEMIDLIST* pidl = nullptr;
	HRESULT hr = ::SHParseDisplayName(path, nullptr, &pidl, 0, nullptr);
	if (SUCCEEDED(hr))
	{
		hr = ::SHOpenFolderAndSelectItems(pidl, 0, nullptr, 0);
		::CoTaskMemFree(pidl);
	}
	return hr;
#endif
}

bool needsElevation4Access(const std::wstring& path2check, bool bWriteAccess)
{
#ifndef _WIN32
	// Linux port: would test whether opening the path with the requested
	// access fails with ERROR_ACCESS_DENIED, i.e. whether the operation needs
	// administrator rights, and Windows would then offer the UAC relaunch.
	// No elevation mechanism exists on Linux, so the "needs elevation" state
	// cannot be acted upon; the existence check runs (real, through the
	// portable getFileAttributesExWithTimeout) and the answer is false --
	// the "no elevation required" result, which lets callers proceed and
	// report a real access error if there is one.
	(void)bWriteAccess;

	WIN32_FILE_ATTRIBUTE_DATA attribs{};
	attribs.dwFileAttributes = INVALID_FILE_ATTRIBUTES_VALUE;
	const BOOL bGetAttribs = getFileAttributesExWithTimeout(path2check.c_str(), &attribs);
	if (!bGetAttribs || (attribs.dwFileAttributes == INVALID_FILE_ATTRIBUTES_VALUE))
	{
		// either the getFileAttributesExWithTimeout failed or the path2check (file or dir) does not exist
		return false;
	}
	return false;
#else
	namespace fs = std::filesystem;

	WIN32_FILE_ATTRIBUTE_DATA attribs{};
	attribs.dwFileAttributes = INVALID_FILE_ATTRIBUTES;
	BOOL bGetAttribs = getFileAttributesExWithTimeout(path2check.c_str(), &attribs);
	if (!bGetAttribs || (attribs.dwFileAttributes == INVALID_FILE_ATTRIBUTES))
	{
		// either the getFileAttributesExWithTimeout failed or the path2check (file or dir) does not exist
		return false;
	}

	fs::path testFile;
	bool fileExists = false;

	if (attribs.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
	{
		// path2check is an existing dir
		fs::path targetDir(path2check);
		bool foundDirFile = false;

		try {
			for (const auto& entry : fs::directory_iterator(targetDir))
			{
				if (entry.is_regular_file())
				{
					// found a file there to test on
					testFile = entry.path();
					fileExists = true;
					foundDirFile = true;
					break;
				}
			}
		}
		catch (const fs::filesystem_error& e)
		{
			if (e.code() == std::errc::permission_denied || e.code().value() == ERROR_ACCESS_DENIED)
			{
				if (!bWriteAccess)
					return true; // lack the READ permissions here for sure, needs elevation

				// for bWriteAccess == true, do nothing here (proceed directly to the tempfile write test below)
			}
			else
			{
				return false; // no meaning to continue checking (network drop, etc.)
			}
		}
		catch (...)
		{
			return false; // no meaning to continue checking (std::bad_alloc & others)
		}

		// fallback for an empty dir
		if (!foundDirFile)
		{
			if (!bWriteAccess)
				return false; // no elevation required (no exception case, we only want to check READ access and can read it - it's empty)

			// generate a pseudorandom tempfile to test WRITE access
			std::wstring tempFileName = L"test-" + std::to_wstring(::GetTickCount64()) + L".tmp";
			testFile = targetDir / tempFileName;
			fileExists = false;
		}
	}
	else
	{
		// path2check is an existing file
		testFile = path2check;
		fileExists = true;
	}

	// test the desired access rights
	HANDLE hFile = ::CreateFileW(testFile.c_str(), bWriteAccess ? GENERIC_WRITE : GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE,
		nullptr, fileExists ? OPEN_EXISTING : CREATE_NEW, fileExists ? FILE_ATTRIBUTE_NORMAL : FILE_FLAG_DELETE_ON_CLOSE, nullptr);
	if (hFile != INVALID_HANDLE_VALUE)
	{
		::CloseHandle(hFile);
		return false; // can open, no elevation required
	}

	if (::GetLastError() == ERROR_ACCESS_DENIED)
		return true; // elevation required

	// an elevation will not help us here (HW R/O, file-in-use locks, complex restrictive ACLs, etc.)
	return false;
#endif
}

bool nppCopyDataDigest(ULONG_PTR dwData, const void* data, DWORD cb, NppDigest& out)
{
	if (cb != 0 && data == nullptr)
		return false;

	// calc_sha_256 hashes one contiguous buffer, so build "tag | length | data" first
	const uint64_t tag = dwData;
	const uint32_t len = cb;

	std::vector<uint8_t> buf(sizeof(tag) + sizeof(len) + cb);
	memcpy(buf.data(), &tag, sizeof(tag));
	memcpy(buf.data() + sizeof(tag), &len, sizeof(len));
	if (cb != 0)
		memcpy(buf.data() + sizeof(tag) + sizeof(len), data, cb);

	calc_sha_256(out.data(), buf.data(), buf.size());

	return true;
}
