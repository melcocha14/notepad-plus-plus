// t_common.cpp - standalone harness for the shared helpers of
// PowerEditor/src/MISC/Common/Common.{h,cpp}, adopted into the Linux port in
// phase P1 (port/PORT-PLAN.md §4 P1).
//
// This is the REAL module, not a shape copy: the test links
// PowerEditor/src/MISC/Common/Common.cpp directly (plus the portable
// npp_unicode primitives it recables the converters through). Since the P1
// seam adoption that translation unit compiles on Linux at -std=c++20 with
// 0 errors / 0 npp-port markers, so every case below exercises the production
// code paths:
//
//   * the file helpers (doesFileExist/doesDirectoryExist/doesPathExist,
//     getFileContent, writeFileContent[Ex], writeLog) over std::filesystem
//     and POSIX stat, pinned through a temp directory;
//   * the pure string/path helpers that were portable all along
//     (pathRemoveFileSpec, pathAppend, tokenizeString, trim, ...) and the
//     ones whose Win32 calls were replaced (purgeMenuItemString's lstrlen,
//     isInList's _wcsicmp, BuildMenuFileName's PathCompactPathEx subset,
//     stodLocale's _wcstod_l);
//   * the PathMatchSpec subset re-implemented for matchInList[ExcludeDirList]
//     and getFilesInFolder ('*'/'?', case-insensitive, ';'-lists, "*.*");
//   * the attribute helpers (read-only flag <-> owner-write bit, file-time
//     conversion, %VAR% expansion, disk space);
//   * the honest stubs, which must answer the Windows-on-failure value and
//     change nothing: an empty folder pick, a null tooltip, a failed
//     clipboard write, CLR_INVALID, "(Error code: n)" -- and
//     deleteFileOrFolder(), which must return false AND leave the file.
//
// The GUI-only paths (CreateWindowEx, clipboard, SHFileOperation, ...) have no
// Linux replacement yet by design, so any accidental call there is a compile
// error under the seam and the stub branches here pin only their answers.
//
// Exit code 0 = every case passed, 1 = at least one case failed.

#include "Common.h"

#include <unistd.h> // ::getpid, ::access, ::getenv, ::setenv

#include <cerrno>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <ctime>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

int g_caseCount = 0;
int g_failureCount = 0;

void report(const char* name, bool ok, const std::string& observed)
{
    ++g_caseCount;
    if (ok)
        std::printf("PASS  %-40s %s\n", name, observed.c_str());
    else
    {
        ++g_failureCount;
        std::printf("FAIL  %-40s %s\n", name, observed.c_str());
    }
}

void reportTrue(const char* name, bool ok)
{
    report(name, ok, ok ? "true" : "false");
}

void reportEq(const char* name, const std::wstring& observed, const std::wstring& expected)
{
    report(name, observed == expected,
        "got \"" + std::string(observed.begin(), observed.end()) + "\"");
}

void reportEq(const char* name, const std::string& observed, const std::string& expected)
{
    report(name, observed == expected, "got \"" + observed + "\"");
}

class TempDir
{
public:
    TempDir()
    {
        _path = std::filesystem::temp_directory_path() /
            ("npp-t-common-" + std::to_string(::getpid()) + "-" + std::to_string(s_counter++));
        std::filesystem::create_directories(_path);
    }
    ~TempDir()
    {
        std::error_code ec;
        std::filesystem::permissions(_path, std::filesystem::perms::owner_all,
            std::filesystem::perm_options::replace, ec);
        for (const auto& entry : std::filesystem::directory_iterator(_path, ec))
            std::filesystem::permissions(entry.path(), std::filesystem::perms::owner_all,
                std::filesystem::perm_options::replace, ec);
        std::filesystem::remove_all(_path, ec);
    }
    TempDir(const TempDir&) = delete;
    TempDir& operator=(const TempDir&) = delete;

    std::filesystem::path path() const { return _path; }
    std::wstring file(const char* name) const { return (_path / name).wstring(); }
    std::string fileA(const char* name) const { return (_path / name).string(); }

private:
    static int s_counter;
    std::filesystem::path _path;
};

int TempDir::s_counter = 0;

}  // namespace

int main()
{
    // ------------------------------------------------------------------
    // File existence and file content
    // ------------------------------------------------------------------
    {
        TempDir dir;
        { std::ofstream f(dir.path() / "exists.txt", std::ios::binary); f << "hello"; }
        std::filesystem::create_directories(dir.path() / "subdir");

        reportTrue("doesFileExist(file)", doesFileExist(dir.file("exists.txt").c_str()));
        reportTrue("doesFileExist(missing)", !doesFileExist(dir.file("missing.txt").c_str()));
        reportTrue("doesFileExist(dir) is false", !doesFileExist(dir.file("subdir").c_str()));
        reportTrue("doesDirectoryExist(dir)", doesDirectoryExist(dir.file("subdir").c_str()));
        reportTrue("doesDirectoryExist(file) is false", !doesDirectoryExist(dir.file("exists.txt").c_str()));
        reportTrue("doesPathExist(dir)", doesPathExist(dir.file("subdir").c_str()));
        reportTrue("doesPathExist(file)", doesPathExist(dir.file("exists.txt").c_str()));
        reportTrue("doesPathExist(missing)", !doesPathExist(dir.file("missing.txt").c_str()));

        bool failed = true;
        const std::string content = getFileContent(dir.file("exists.txt").c_str(), &failed);
        reportEq("getFileContent round-trip", content, "hello");
        reportTrue("getFileContent no failure", !failed);

        failed = false;
        reportEq("getFileContent(missing) is empty", getFileContent(dir.file("missing.txt").c_str(), &failed), "");
        reportTrue("getFileContent(missing) fails", failed);

        failed = true;
        { std::ofstream f(dir.path() / "empty.txt", std::ios::binary); }
        reportEq("getFileContent(empty) is empty", getFileContent(dir.file("empty.txt").c_str(), &failed), "");
        reportTrue("getFileContent(empty) not failed", !failed);

        writeFileContent(dir.file("written.txt").c_str(), "abc");
        reportEq("writeFileContent round-trip", getFileContent(dir.file("written.txt").c_str()), "abc");

        const DWORD rc = writeFileContentEx(dir.file("writtenEx.txt").c_str(), "def", 3);
        reportTrue("writeFileContentEx success is ERROR_SUCCESS", rc == 0);
        reportEq("writeFileContentEx round-trip", getFileContent(dir.file("writtenEx.txt").c_str()), "def");
        reportTrue("writeFileContentEx(dir) fails", writeFileContentEx(dir.file("subdir").c_str(), "x", 1) != 0);

        writeLog(dir.file("log.txt").c_str(), "first entry");
        writeLog(dir.file("log.txt").c_str(), "second entry");
        const std::string log = getFileContent(dir.file("log.txt").c_str());
        reportTrue("writeLog appends both entries",
            log.find("first entry") != std::string::npos &&
            log.find("second entry") != std::string::npos);
    }

    // ------------------------------------------------------------------
    // Portable path and string helpers
    // ------------------------------------------------------------------
    {
        std::wstring p = L"C:\\dir\\foo.exe";
        reportEq("pathRemoveFileSpec keeps the drive", pathRemoveFileSpec(p), L"C:\\dir");

        p = L"toto";
        reportEq("pathAppend plain", pathAppend(p, L"titi"), L"toto\\titi");
        p = L"toto\\";
        reportEq("pathAppend dedups separator", pathAppend(p, L"titi"), L"toto\\titi");
        p = L"toto";
        reportEq("pathAppend accepts leading separator", pathAppend(p, L"\\titi"), L"toto\\titi");

        reportEq("tokenizeString", [&] {
            std::wstring out;
            for (const auto& t : tokenizeString(L"a bb ccc", ' '))
                out += (out.empty() ? L"" : L"|") + t;
            return out;
        }(), L"a|bb|ccc");

        std::wstring t = L"  padded  ";
        trim(t);
        reportEq("trim", t, L"padded");
        t = L"     ";
        trim(t);
        reportEq("trim of blanks is empty", t, L"");

        reportEq("stringReplace", stringReplace(L"a.b.c", L".", L"->"), L"a->b->c");

        {
            std::vector<std::wstring> parts;
            stringSplit(L"a::b::c", L"::", parts);
            std::wstring out;
            for (const auto& s : parts) out += (out.empty() ? L"" : L"|") + s;
            reportEq("stringSplit", out, L"a|b|c");
        }

        {
            std::vector<std::wstring> parts = { L"a", L"b" };
            std::wstring joined;
            stringJoin(parts, L"+", joined);
            reportEq("stringJoin", joined, L"a+b");
        }

        reportEq("stringTakeWhileAdmissable", stringTakeWhileAdmissable(L"1234a", L"0123456789"), L"1234");

        {
            std::vector<size_t> v;
            reportTrue("str2numberVector ok", str2numberVector(L"3 12", v) && v.size() == 2 && v[1] == 12);
            reportTrue("str2numberVector rejects letters", !str2numberVector(L"3 a", v));
        }

        reportEq("stringToUpper", stringToUpper(L"mixedCase"), L"MIXEDCASE");
        reportEq("stringToLower", stringToLower(L"MiXeD"), L"mixed");

        reportEq("stodLocale parses", std::to_string(stodLocale(L"3.5", nullptr)).substr(0, 3), "3.5");
        {
            size_t idx = 0;
            reportTrue("stodLocale reports consumed length",
                stodLocale(L"2.25rest", nullptr, &idx) == 2.25 && idx == 4);
        }

        reportTrue("isInList finds (case-insensitive)", isInList(L"abc", L"xyz ABC def"));
        reportTrue("isInList rejects", !isInList(L"ab", L"xyz ABC def"));
        reportTrue("isInList guards long words", !isInList(L"x", L"a")); // trivial sanity

        reportEq("purgeMenuItemString strips '&'", purgeMenuItemString(L"Ne&w"), L"New");
        reportEq("purgeMenuItemString keeps '&'", purgeMenuItemString(L"Ne&w", true), L"Ne&w");
        reportEq("purgeMenuItemString stops at tab", purgeMenuItemString(L"New\tCtrl+N"), L"New");

        {
            const std::wstring compact = BuildMenuFileName(12, 0, L"a/very/long/file/name/that/overflows", true);
            reportTrue("BuildMenuFileName compacted fits", compact.size() <= 12 + 4 /* ": " + '&' */);
        }
        {
            const std::wstring plain = BuildMenuFileName(-1, 0, L"short.txt", true);
            reportTrue("BuildMenuFileName keeps short name",
                plain.find(L"short.txt") != std::wstring::npos && plain[0] == L'&');
        }

        {
            const std::wstring abs = std::filesystem::absolute(std::filesystem::path("npp-t-common-rel-file")).wstring();
            const std::wstring full = relativeFilePathToFullFilePath(L"npp-t-common-rel-file");
            reportEq("relativeFilePathToFullFilePath resolves to cwd", full, abs);
        }

        // ------------------------------------------------------------------
        // The PathMatchSpec subset (matchInList and friends)
        // ------------------------------------------------------------------
        reportTrue("matchInList '*' case-insensitive",
            matchInList(L"photo.XML", { L"*.xml" }));
        reportTrue("matchInList '*.*' matches extensionless",
            matchInList(L"README", { L"*.*" }));
        reportTrue("matchInList '?'", matchInList(L"a1b", { L"a?b" }));
        reportTrue("matchInList exclusion wins",
            !matchInList(L"tool.exe", { L"*.exe", L"!tool.exe" }));
        reportTrue("matchInList exclusion of other names",
            matchInList(L"other.exe", { L"*.exe", L"!tool.exe" }));
        reportTrue("matchInList ';'-separated spec",
            matchInList(L"b.txt", { L"*.md;*.txt" }));

        reportTrue("matchInExcludeDirList level 1",
            matchInExcludeDirList(L"build", { L"!\\build" }, 1));
        reportTrue("matchInExcludeDirList level 2 not excluded",
            !matchInExcludeDirList(L"build", { L"!\\build" }, 2));
        reportTrue("matchInExcludeDirList '!+' matches every level",
            matchInExcludeDirList(L"build", { L"!+\\build" }, 3));

        reportTrue("allPatternsAreExclusion", allPatternsAreExclusion({ L"!*.exe", L"!a" }));
        reportTrue("allPatternsAreExclusion with inclusion", !allPatternsAreExclusion({ L"*.exe" }));

        // ------------------------------------------------------------------
        // getFilesInFolder
        // ------------------------------------------------------------------
        {
            TempDir dir;
            for (const char* n : { "a.xml", "b.txt", "c.XML" })
            {
                std::ofstream f(dir.path() / n, std::ios::binary);
                f << n;
            }
            std::filesystem::create_directories(dir.path() / "subdir");

            std::vector<std::wstring> files;
            getFilesInFolder(files, L"*.xml", dir.file("").c_str());
            std::sort(files.begin(), files.end());
            reportTrue("getFilesInFolder '*.xml' finds both xml (case-insensitive)",
                files.size() == 2 &&
                files[0].find(L"a.xml") != std::wstring::npos &&
                files[1].find(L"c.XML") != std::wstring::npos);

            files.clear();
            getFilesInFolder(files, L"*.*", dir.file("").c_str());
            reportTrue("getFilesInFolder '*.*' finds all files, no dirs", files.size() == 3);
        }

        // ------------------------------------------------------------------
        // Version
        // ------------------------------------------------------------------
        reportEq("Version round-trip", Version(L"6.9.2").toString(), L"6.9.2");
        reportEq("Version short round-trip", Version(L"7").toString(), L"7");
        reportEq("Version major.minor.patch.build", Version(L"1.2.3.4").toString(), L"1.2.3.4");
        {
            const Version v(L"6.9");
            reportTrue("Version compareTo", v.compareTo(Version(L"6.10")) == -1 && v.compareTo(Version(L"6.9")) == 0);
            reportTrue("Version isCompatibleTo closed range",
                v.isCompatibleTo(Version(L"6.8"), Version(L"6.10")) &&
                !v.isCompatibleTo(Version(L"7.0"), Version(L"8.0")));
        }
        {
            bool threw = false;
            try { Version(L"not.a.version"); } catch (const std::wstring&) { threw = true; } catch (...) { threw = true; }
            reportTrue("Version rejects garbage", threw);
        }

        // ------------------------------------------------------------------
        // Date/time formatting and FILETIME
        // ------------------------------------------------------------------
        {
            SYSTEMTIME st{};
            st.wYear = 2024; st.wMonth = 3; st.wDay = 5; st.wDayOfWeek = 2;
            st.wHour = 7; st.wMinute = 8; st.wSecond = 9; st.wMilliseconds = 123;

            reportEq("getDateTimeStrFrom common tokens",
                getDateTimeStrFrom(L"yyyy-MM-dd HH:mm:ss", st), L"2024-03-05 07:08:09");
            reportEq("getDateTimeStrFrom time-only",
                getDateTimeStrFrom(L"HH:mm", st), L"07:08");
            reportEq("getDateTimeStrFrom short date",
                getDateTimeStrFrom(L"M/d/yy", st), L"3/5/24");
            // The trailing space is the shared unescapeTimeFormat() contract:
            // with an empty midday designator it removes the escape markers
            // themselves, not the separator before them (a 24-hour Windows
            // locale produces the same shape).
            reportEq("getDateTimeStrFrom 'tt' drops (24h)",
                getDateTimeStrFrom(L"HH:mm:ss tt", st), L"07:08:09 ");
            reportEq("getDateTimeStrFrom single 't' drops",
                getDateTimeStrFrom(L"HH:mm t", st), L"07:08 ");

            // 2024-03-05 07:08:09 UTC as a Windows FILETIME
            ::tm tmUtc{};
            const ::time_t seconds = 1709617689; // == 2024-03-05 07:08:09 UTC
            (void)::gmtime_r(&seconds, &tmUtc);
            (void)tmUtc;
            FILETIME ft{};
            {
                const unsigned long long t100ns = 116444736000000000ULL +
                    static_cast<unsigned long long>(seconds) * 10000000ULL;
                ft.dwLowDateTime = static_cast<DWORD>(t100ns & 0xFFFFFFFFu);
                ft.dwHighDateTime = static_cast<DWORD>(t100ns >> 32);
            }
            // The Y/M/D part depends on the local timezone, so compute the
            // expectation the same way the implementation does.
            ::tm tmLocal{};
            ::localtime_r(&seconds, &tmLocal);
            const int expectedYmd = (tmLocal.tm_year + 1900) * 10000 + (tmLocal.tm_mon + 1) * 100 + tmLocal.tm_mday;
            int ymd = 0;
            reportTrue("fileTimeToYMD matches local calendar",
                fileTimeToYMD(ft, ymd) && ymd == expectedYmd);
        }

        // ------------------------------------------------------------------
        // Attributes, environment, disk space
        // ------------------------------------------------------------------
        {
            TempDir dir;
            const std::wstring ro = dir.file("readonly.txt");
            { std::ofstream f(dir.path() / "readonly.txt", std::ios::binary); f << "x"; }
            std::filesystem::permissions(dir.path() / "readonly.txt",
                std::filesystem::perms::owner_read, std::filesystem::perm_options::replace);

            reportTrue("removeReadOnlyFlagFromFileAttributes", removeReadOnlyFlagFromFileAttributes(ro.c_str()));
            reportTrue("file became writable", ::access(dir.fileA("readonly.txt").c_str(), W_OK) == 0);

            bool isChanged = true;
            reportTrue("toggle to read-only", toggleReadOnlyFlagFromFileAttributes(ro.c_str(), isChanged) && isChanged);
            reportTrue("file is read-only again", ::access(dir.fileA("readonly.txt").c_str(), W_OK) == -1);
            reportTrue("toggle to writable", toggleReadOnlyFlagFromFileAttributes(ro.c_str(), isChanged) && !isChanged);
            reportTrue("toggle on missing file fails", !toggleReadOnlyFlagFromFileAttributes(dir.file("nope.txt").c_str(), isChanged));
        }

        {
            ::setenv("NPP_T_COMMON_VAR", "value", 1);
            std::wstring s = L"%NPP_T_COMMON_VAR%\\sub";
            expandEnv(s);
            reportEq("expandEnv replaces known %VAR%", s, L"value\\sub");
            s = L"%NPP_T_COMMON_UNDEFINED%\\sub";
            expandEnv(s);
            reportEq("expandEnv keeps unknown %VAR%", s, L"%NPP_T_COMMON_UNDEFINED%\\sub");
            s = L"plain\\path";
            expandEnv(s);
            reportEq("expandEnv keeps plain path", s, L"plain\\path");
        }

        {
            bool timedOut = true;
            ULARGE_INTEGER freeBytes{};
            const std::wstring tmpPath = std::filesystem::temp_directory_path().wstring();
            reportTrue("getDiskFreeSpaceWithTimeout succeeds",
                getDiskFreeSpaceWithTimeout(tmpPath.c_str(), &freeBytes, 0, &timedOut) &&
                !timedOut);
            reportTrue("getDiskFreeSpaceWithTimeout reports bytes", freeBytes.LowPart != 0 || freeBytes.HighPart != 0);

            const std::wstring tmpDir = std::filesystem::temp_directory_path().wstring();
            ULARGE_INTEGER tiny{};  tiny.LowPart = 1;
            reportTrue("isEnoughFreeDiskSpace tiny", isEnoughFreeDiskSpace(tmpDir.c_str(), tiny, false));
            ULARGE_INTEGER huge{};  huge.HighPart = 0xFFFFFFFFu; huge.LowPart = 0xFFFFFFFFu;
            reportTrue("isEnoughFreeDiskSpace huge", !isEnoughFreeDiskSpace(tmpDir.c_str(), huge, false));
        }

        // ------------------------------------------------------------------
        // Honest stubs: the Windows-on-failure answers, and no state change
        // ------------------------------------------------------------------
        reportTrue("str2Clipboard stub fails", !str2Clipboard(L"text", nullptr));
        reportEq("strFromClipboard stub is empty", strFromClipboard(), L"");
        reportEq("folderBrowser stub is empty", folderBrowser(nullptr, L"title", 0, nullptr), L"");
        reportEq("getFolderName stub is empty", getFolderName(nullptr), L"");
        reportTrue("createToolTip stub is null", createToolTip(0, nullptr, nullptr, nullptr, false) == nullptr);
        reportTrue("createToolTipRect stub is null", createToolTipRect(0, nullptr, nullptr, nullptr, RECT{}) == nullptr);
        reportTrue("getCtrlBgColor stub is CLR_INVALID", getCtrlBgColor(nullptr) == 0xFFFFFFFFu);
        reportEq("GetLastErrorAsString(0) empty", GetLastErrorAsString(0), L"");
        reportEq("GetLastErrorAsString(5) numeric fallback", GetLastErrorAsString(5), L"(Error code: 5)\r\n");
        {
            TempDir dir;
            const std::wstring keep = dir.file("keep.txt");
            { std::ofstream f(dir.path() / "keep.txt", std::ios::binary); f << "x"; }
            reportTrue("deleteFileOrFolder stub does not delete",
                !deleteFileOrFolder(keep) && doesFileExist(keep.c_str()));
        }
        reportTrue("isCertificateValidated stub is false", !isCertificateValidated(L"x", L"y"));
        reportTrue("isAssoCommandExisting stub is false", !isAssoCommandExisting(L"x"));
        reportTrue("isWindowVisibleOnAnyMonitor stub is false", !isWindowVisibleOnAnyMonitor(RECT{}));
        reportTrue("isCoreWindows stub is false", !isCoreWindows());
        reportTrue("invokeNppUacOp empty arg", invokeNppUacOp(L"") == 87u /* ERROR_INVALID_PARAMETER */);

        // ------------------------------------------------------------------
        // UNC / namespace / filename rules (pure logic)
        // ------------------------------------------------------------------
        reportTrue("isUncPath plain UNC", isUncPath(L"\\\\server\\share"));
        reportTrue("isUncPath mixed separators", isUncPath(L"\\\\server/share"));
        reportTrue("isUncPath drive path is not UNC", !isUncPath(L"C:\\dir"));
        reportTrue("isUncPath extended UNC", isUncPath(L"\\\\?\\UNC\\server\\share"));
        reportTrue("isWin32NamespacePrefixedFileName \\\\?\\", isWin32NamespacePrefixedFileName(L"\\\\?\\C:\\f"));
        reportTrue("isWin32NamespacePrefixedFileName //?/", isWin32NamespacePrefixedFileName(L"//?/C:/f"));
        reportTrue("isWin32NamespacePrefixedFileName plain", !isWin32NamespacePrefixedFileName(L"C:\\f"));
        reportTrue("isUncFileUrl four slashes", isUncFileUrl(L"file:////host/share"));
        reportTrue("isUncFileUrl local drive", !isUncFileUrl(L"file:///C:/f"));
        reportTrue("isUncFileUrl localhost", !isUncFileUrl(L"file://localhost/f"));
        reportTrue("isUncFileUrl other scheme", !isUncFileUrl(L"http://host/f"));
        reportTrue("isUnsupportedFileName reserved device", isUnsupportedFileName(L"CON"));
        reportTrue("isUnsupportedFileName normal", !isUnsupportedFileName(L"report.txt"));
        reportTrue("isUnsupportedFileName reserved alone with ext", isUnsupportedFileName(L"aux."));
        reportTrue("isUnsupportedFileName reserved with path", isUnsupportedFileName(L"C:\\dir\\LPT9"));
        reportTrue("isUnsupportedFileName pipe char", isUnsupportedFileName(L"bad|name"));

        // ------------------------------------------------------------------
        // string2wstring / wstring2string (UTF-8 contract, astral char)
        // ------------------------------------------------------------------
        {
            const std::string utf8 = "a\xC3\xB1\xF0\x9F\x98\x80"; // 'a', U+00F1, U+1F600
            const std::wstring wide = string2wstring(utf8, CP_UTF8);
            reportEq("string2wstring astral round-trip", wide, L"a\xF1\x1F600");
            reportEq("wstring2string astral round-trip", wstring2string(wide, CP_UTF8), utf8);
        }
    }

    std::printf("\n%d cases, %d failures\n", g_caseCount, g_failureCount);
    return g_failureCount == 0 ? 0 : 1;
}
